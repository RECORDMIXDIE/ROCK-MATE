// ROCK-MATE — trigger networks (spec 4.4, S6). Algo engineer, reference build. RECORDMIXDIE.
// Every hit is an EDGE on a counter / clock line into a 0.22 uF series cap with a 47K resistor to ground (the
// differentiator, tau = 10.3 ms unloaded). The node u of each network feeds a glass diode; the diodes of a voice's
// networks are OR-ed onto the voice's trigger bus, which has a 120K bus resistor to ground and feeds the voice input
// through Rin. The voice is excited by the resulting current pulse (its shape, its loading, its amplitude falling with
// the rail), never by an abstract impulse.
//
// Per network:   C du/dt = C de/dt - u/R - i_d(u)
//   e = line voltage: steps by +E at the hit edge and back by -E when the line returns (width W later).
//   i_d(u): diode (Shockley, Is, n) in series with the bus Thevenin load R_L = R_bus || Rin, V_L = v_in R_bus/(R_bus+Rin)
// Integration: the edge jumps are applied at their exact sub-sample time; between jumps, trapezoidal rule with a 1-D
// Newton on u (the diode current itself is solved by a nested 1-D Newton). The share of the diode current that reaches
// the voice is i_d R_bus/(R_bus + Rin); the static load of the bus on the voice input (Rin + R_bus to ground) is a real
// resistor inside the voice circuit.
// Three networks per voice (the board has ten networks for four or five buses): pattern hits, SOLO hits and pad hits
// rarely share one. Coincident edges on one voice merge into one edge. Approximation: when two networks of one voice
// conduct at once, each sees the bus as if alone (rare: only overlapping hits closer than ~3 ms).
#pragma once
#include "RmCircuitValues.h"
#include <cmath>

namespace rm {

struct TriggerNet {
    double C = cv::kTrgC, R = cv::kTrgR;
    double u = 0.0;               // node voltage (top of the 47K)
    double iD = 0.0;              // diode current (last)
    bool active = false;          // line in its hit state (a return edge is pending)
    double E = 0.0;               // jump applied at the edge (the return uses the same)
    double tEdge = -1.0;          // pending edge time (absolute host samples), < 0 = none
    double tReturn = -1.0;        // pending return time
    double vLin = 0.0;            // line level (for the line current)
    // CPU pass: the diode exponential's last argument and value (reverse branch; forward branch's nested Newton)
    struct ExpCache { double x = 0.0, e = 1.0; int n = -1; };
    ExpCache cRev, cFwd;
    double keyR = -1.0, keyC = -1.0, invR = 0.0, inv2C = 0.0;     // CPU pass: reciprocals of R and 2C
    bool rested = false;          // CPU pass (rest): the last step was the resting shortcut (|u1 - u| <= 1 nV)
    void recip() { if (R != keyR || C != keyC) { keyR = R; keyC = C; invR = 1.0 / R; inv2C = 1.0 / (2.0 * C); } }
};

struct VoiceTrigger {
    static constexpr int kNets = 3;
    TriggerNet net[kNets];
    double Rin = 100e3, Rbus = cv::kTrgRbus;
    double Is = cv::kTrgDiodeIs, nVt = cv::kTrgDiodeN * 0.025852;
    double iVoice = 0.0;          // current delivered into the voice input (A), last internal sample
    double lineCurrent = 0.0;     // current the lines supply into the networks (rail load), last internal sample
    double lastEdgeTime = -1e30;
    // CPU pass: constants of the bus (recomputed when Rin changes) -- multiplications by reciprocals replace the
    // reference's divisions in the per-sample path (round-off-level differences only)
    double keyRin = -1.0, cRL = 0.0, cRatio = 0.0, cInvNVt = 0.0, cIsNVt = 0.0, cRLIs = 0.0, cRLIsNVt = 0.0;
    void consts()
    {
        if (Rin == keyRin) return;
        keyRin = Rin;
        cRL = Rbus * Rin / (Rbus + Rin);
        cRatio = Rbus / (Rbus + Rin);
        cInvNVt = 1.0 / nVt; cIsNVt = Is / nVt;
        cRLIs = cRL * Is; cRLIsNVt = cRL * Is / nVt;
    }

    void reset()
    {
        for (auto& n : net) { const double C = n.C, R = n.R; n = TriggerNet(); n.C = C; n.R = R; }
        iVoice = lineCurrent = 0.0; lastEdgeTime = -1e30; linOn = false;
    }

    // Schedule a hit at absolute time t (host samples) with jump E (volts) and line width w (host samples).
    void schedule(double t, double E, double w)
    {
        if (E <= 0.0) return;
        if (std::fabs(t - lastEdgeTime) < 1e-6) return;            // coincident: one edge
        int pick = -1;
        double oldest = 1e300;
        for (int k = 0; k < kNets; ++k) {
            TriggerNet& n = net[k];
            if (! n.active && n.tEdge < 0.0) { pick = k; break; }
            const double tr = n.tEdge >= 0.0 ? n.tEdge + w : n.tReturn;
            if (tr < oldest) { oldest = tr; pick = k; }
        }
        TriggerNet& n = net[pick];
        if (n.active || n.tEdge >= 0.0) {
            // all lines busy: the oldest line returns early, at t (the new edge on it then adds nothing new)
            n.tReturn = t;
            return;
        }
        n.tEdge = t; n.E = E; n.tReturn = t + w;
        lastEdgeTime = t;
    }

    // e^x for the diode (CPU pass). Within 1/64 of the cached argument: e^x = e^x0 * T6(x - x0) with the degree-6 Taylor
    // polynomial (truncation < 5e-17 relative); a true std::exp at least every 64 chained products bounds the round-off
    // drift to a few units in the last place; |x| <= 1/64 without a cache: T6(x) itself (the idle SD / HH networks sit at
    // |x| ~ 1e-9). Every value equals std::exp(x) to round-off.
    static double taylor6(double x)              // Estrin form (shorter dependency chain)
    {
        const double x2 = x * x;
        return ((1.0 + x) + x2 * (0.5 + x * (1.0 / 6.0))) + (x2 * x2) * ((1.0 / 24.0 + x * (1.0 / 120.0)) + x2 * (1.0 / 720.0));
    }
    static double expCached(double x, TriggerNet::ExpCache& c)
    {
        const double dx = x - c.x;
        if (c.n >= 0 && c.n < 64 && dx <= 0.015625 && dx >= -0.015625) { c.e *= taylor6(dx); c.x = x; ++c.n; return c.e; }
        c.e = (x <= 0.015625 && x >= -0.015625) ? taylor6(x) : std::exp(x);
        c.x = x; c.n = 0;
        return c.e;
    }

    // diode in series with R_L from u to V_L: current and di/du (nested Newton on the diode voltage)
    void diode(double u, double VL, double RL, double& i, double& didu, TriggerNet& n) const
    {
        const double v = u - VL;
        double vd = v < 0.3 ? v : 0.3;
        if (v < 0.0) {
            // reverse: R_L * Is is negligible next to v
            const double e = expCached(v * cInvNVt, n.cRev);
            i = Is * (e - 1.0);
            didu = cIsNVt * e;
            return;
        }
        (void)RL;
        for (int k = 0; k < 40; ++k) {
            const double e = expCached(vd * cInvNVt, n.cFwd);
            const double f = vd + cRLIs * (e - 1.0) - v;
            const double fp = 1.0 + cRLIsNVt * e;
            double d = f / fp;
            if (d > 0.1) d = 0.1;
            if (d < -0.1) d = -0.1;
            vd -= d;
            if (std::fabs(d) < 1e-12) break;
        }
        const double e = expCached(vd * cInvNVt, n.cFwd);
        i = Is * (e - 1.0);
        didu = 1.0 / (cRL + nVt / (i + Is));
    }
    // the reference's diode() (rest(): not real time)
    void diode(double u, double VL, double RL, double& i, double& didu) const
    {
        const double v = u - VL;
        double vd = v < 0.3 ? v : 0.3;
        if (v < 0.0) {
            const double e = std::exp(v / nVt);
            i = Is * (e - 1.0);
            didu = Is / nVt * e;
            return;
        }
        for (int k = 0; k < 40; ++k) {
            const double e = std::exp(vd / nVt);
            const double f = vd + RL * Is * (e - 1.0) - v;
            const double fp = 1.0 + RL * Is / nVt * e;
            double d = f / fp;
            if (d > 0.1) d = 0.1;
            if (d < -0.1) d = -0.1;
            vd -= d;
            if (std::fabs(d) < 1e-12) break;
        }
        const double e = std::exp(vd / nVt);
        i = Is * (e - 1.0);
        didu = 1.0 / (RL + nVt / (i + Is));
    }

    // trapezoidal step of one network over dt seconds with the line constant. CPU pass: returns the diode current at
    // the new u (iOut) from the last Newton iteration's linearisation i1 - d1 du (|du| < 1e-10 V there: the neglected
    // term is < 1e-19 of i), which the reference evaluated again with a fresh diode() call.
    void integrate(TriggerNet& n, double dt, double VL, double RL, double* iOut = nullptr) const
    {
        if (dt <= 0.0) { if (iOut) { double i, d; diode(n.u, VL, RL, i, d, n); *iOut = i; } return; }
        double i0, d0;
        diode(n.u, VL, RL, i0, d0, n);
        const double g0 = n.u * n.invR + i0;
        const double k = dt * n.inv2C;
        double u1 = n.u - 2.0 * k * g0;                              // explicit predictor
        // CPU pass, one-step shortcut. The reference takes Newton iterations on u1 (diode evaluated at u1) until
        // |du| < 1e-10 V. Its first iteration equals the linearisation at u (i1 = i0 + d0 (u1 - u), d1 = d0) up to the
        // diode's second-order term |rho| <= 1/2 |i''|max (u1 - u)^2, which moves u1 by at most k |rho| / Fp:
        //   * resting network (|u1 - u| <= 1 nV): |i''| < Is/nVt^2 = 1.2e-4 A/V^2 -> < 1e-22 A (round-off);
        //   * reverse-biased diode at both ends (decaying network): |i''| = d0/nVt e^(max(0, dx)); the shortcut is
        //     taken when k |rho| < 1e-12 V (100x below the reference's own tolerance on this iteration) and the
        //     linearised correction is below 1e-8 V (its next correction is then second order: negligible).
        if (iOut != nullptr) {
            const double dv = u1 - n.u;
            bool lin = dv <= 1e-9 && dv >= -1e-9;
            if (! lin && n.u - VL < 0.0 && u1 - VL < 0.0) {
                const double dxv = dv * cInvNVt;
                if (dxv < 0.5 && dxv > -0.5) {
                    const double grow = dxv > 0.0 ? 1.0 + dxv + dxv * dxv : 1.0;
                    lin = k * 0.5 * d0 * cInvNVt * grow * dv * dv < 1e-12;
                }
            }
            if (lin) {
                const double i1 = i0 + d0 * dv;
                const double F = u1 - n.u + k * (g0 + u1 * n.invR + i1);
                const double du = F / (1.0 + k * (n.invR + d0));
                const bool atRest = dv <= 1e-9 && dv >= -1e-9;
                const double lim = atRest ? 1e-11 : 1e-8;
                if (du < lim && du > -lim) {
                    n.u = u1 - du;
                    *iOut = i1 - d0 * du;
                    n.rested = atRest;
                    return;
                }
            }
        }
        n.rested = false;
        double iLast = i0, dLast = 0.0, duLast = 0.0;
        bool lin = false;
        for (int it = 0; it < 30; ++it) {
            double i1, d1;
            diode(u1, VL, RL, i1, d1, n);
            const double F = u1 - n.u + k * (g0 + u1 * n.invR + i1);
            const double Fp = 1.0 + k * (n.invR + d1);
            const double du = F / Fp;
            u1 -= du;
            iLast = i1; dLast = d1; duLast = du;
            if (std::fabs(du) < 1e-10) { lin = true; break; }
        }
        n.u = u1;
        if (iOut) {
            if (lin) *iOut = iLast - dLast * duLast;
            else { double i, d; diode(n.u, VL, RL, i, d, n); *iOut = i; }
        }
    }

    // Advance every network over the internal interval (t0, t1] (absolute host samples; secPerUnit converts to s).
    // vIn = voice input node voltage (previous sample).
    // CPU pass: a network with no edge or return inside the interval whose node u is bitwise equal to that of a network
    // already advanced over the same plain interval gets that network's result (identical inputs -> identical outputs;
    // the idle networks of a voice are usually equal: they rest at the same point).
    void advance(double t0, double t1, double secPerUnit, double vIn)
    {
        consts();
        const double RL = cRL;
        const double VL = vIn * cRatio;
        double iSum = 0.0, lineI = 0.0;
        double plainIn[kNets], plainOut[kNets], plainI[kNets], plainR[kNets], plainC[kNets];
        bool plainRested[kNets] = {};
        int nPlain = 0;
        for (auto& n : net) {
            const bool plain = ! (n.tEdge >= 0.0 && n.tEdge <= t1) && ! (n.active && n.tReturn <= t1);
            double i = 0.0;
            n.recip();
            if (plain) {
                int hit = -1;
                for (int k = 0; k < nPlain; ++k)
                    if (plainIn[k] == n.u && plainR[k] == n.R && plainC[k] == n.C) { hit = k; break; }
                if (hit >= 0) { n.u = plainOut[hit]; i = plainI[hit]; n.rested = plainRested[hit]; }
                else {
                    plainIn[nPlain] = n.u; plainR[nPlain] = n.R; plainC[nPlain] = n.C;
                    integrate(n, (t1 - t0) * secPerUnit, VL, RL, &i);
                    plainOut[nPlain] = n.u; plainI[nPlain] = i; plainRested[nPlain] = n.rested; ++nPlain;
                }
            } else {
                double t = t0;
                for (int guard = 0; guard < 4; ++guard) {
                    // next jump inside (t, t1]
                    double tj = 1e300; int kind = 0;
                    if (n.tEdge >= 0.0 && n.tEdge <= t1 && n.tEdge < tj) { tj = n.tEdge; kind = 1; }
                    if (n.active && n.tReturn <= t1 && n.tReturn < tj) { tj = n.tReturn; kind = 2; }
                    if (kind == 0) break;
                    if (tj < t) tj = t;
                    integrate(n, (tj - t) * secPerUnit, VL, RL);
                    t = tj;
                    if (kind == 1) { n.u += n.E; n.vLin = n.E; n.active = true; n.tEdge = -1.0; }
                    else { n.u -= n.E; n.vLin = 0.0; n.active = false; }
                }
                integrate(n, (t1 - t) * secPerUnit, VL, RL, &i);
                n.rested = false;
            }
            n.iD = i;
            iSum += i;
            lineI += std::fabs(n.u * n.invR + i);
        }
        iVoice = iSum * cRatio;
        lineCurrent = lineI;
    }

    // CPU pass (rest): no edge pending, no line in its hit state, every network took the resting step last time
    bool atRest() const
    {
        for (const auto& n : net) if (n.tEdge >= 0.0 || n.active || ! n.rested) return false;
        return true;
    }
    bool anyPending() const
    {
        for (const auto& n : net) if (n.tEdge >= 0.0 || n.active) return true;
        return false;
    }

    // CPU pass (rest, review pass 2): the networks of a resting voice (no line moving), each diode linearised where it
    // rests, i = e + d v (v = u - V_L), exact to second order in the diode's deviation:
    //   * deep in reverse (the BD / TOM inputs hold V_L near a volt): one branch, at the network's own point v0;
    //   * at the zero crossing (the gates' inputs rest near 0 V): the model's two branches meet there with different
    //     slopes (reverse Is/nVt; forward, the bus resistance in series, 1/(R_L + nVt/Is)); each is linearised at 0 and
    //     each step takes the branch of v at the step's start, as integrate()'s shortcut does (its slope for the step).
    // The trapezoidal step of C du/dt = -u/R - i (V_L of the step constant) is then
    //   u1 = (u (1 - k a) - 2 k e + 2 k d V_L) / (1 + k a),  a = 1/R + d,  i = e + d (u1 - V_L).
    // restOk() keeps v within lim of its centre (neglected term Is e^x0 (e^dx - 1 - dx) below errI, the branch kept);
    // restWriteBack() gives the networks their state when the voice wakes. A forward-biased network never rests.
    struct Branch { double e = 0.0, d = 0.0, cu = 0.0, cc = 0.0, cv = 0.0; };
    struct NetLin { double u = 0.0, i = 0.0, vc = 0.0, lim = 0.0; Branch br[2]; };   // br[0] reverse, br[1] forward
    NetLin rlin[kNets];
    double linVL = 0.0;
    bool linOn = false;                                   // the networks' state is in rlin (the voice rests)
    double uNow(int j) const { return linOn ? rlin[j].u : net[j].u; }
    static double junctionLimit(double c, double errI)    // |dx| with c (e^dx - 1 - dx) <= errI, either sign
    {
        if (! (c > 0.0)) return 1e300;
        const double r = errI / c;
        const double x1 = r <= 1.0 ? 0.75 * std::sqrt(r) : 0.0, x2 = std::log1p(r);
        return x1 > x2 ? x1 : x2;
    }
    // false: some network not in a state this model covers (forward bias, or between the two regions)
    bool restBuild(double vIn, double dt, double errI, double margin)
    {
        consts();
        const double VL = vIn * cRatio;
        const double limKink = junctionLimit(Is, errI) * nVt;
        for (int j = 0; j < kNets; ++j) {
            TriggerNet& n = net[j];
            NetLin& L = rlin[j];
            n.recip();
            const double v0 = n.u - VL;
            const double k = dt * n.inv2C;
            if (std::fabs(v0) <= limKink * margin) {
                L.vc = 0.0; L.lim = limKink;
                L.br[0].e = 0.0; L.br[0].d = Is * cInvNVt;
                L.br[1].e = 0.0; L.br[1].d = 1.0 / (cRL + nVt / Is);
            } else if (v0 < 0.0) {
                const double ex = std::exp(v0 * cInvNVt);
                const double d = Is * cInvNVt * ex, i0 = Is * (ex - 1.0);
                double lim = junctionLimit(Is * ex, errI) * nVt;
                if (lim > 0.5 * -v0) lim = 0.5 * -v0;
                if (! (-v0 > limKink * margin * 4.0)) return false;   // too close to the crossing for one branch
                L.vc = v0; L.lim = lim;
                L.br[0].e = i0 - d * v0; L.br[0].d = d;
                L.br[1] = L.br[0];
            } else return false;
            for (auto& b : L.br) {
                const double a = n.invR + b.d, den = 1.0 / (1.0 + k * a);
                b.cu = (1.0 - k * a) * den; b.cc = -2.0 * k * b.e * den; b.cv = 2.0 * k * b.d * den;
            }
            if (! (std::fabs(v0 - L.vc) <= L.lim * margin)) return false;
            L.u = n.u; L.i = n.iD;
        }
        linVL = VL;
        return true;
    }
    void restStep(double vIn)
    {
        const double VL = vIn * cRatio;
        linVL = VL;
        double iSum = 0.0, lineI = 0.0;
        for (int j = 0; j < kNets; ++j) {
            NetLin& L = rlin[j];
            const Branch& b = L.br[L.u - VL < 0.0 ? 0 : 1];
            L.u = b.cu * L.u + b.cc + b.cv * VL;
            L.i = b.e + b.d * (L.u - VL);
            iSum += L.i;
            lineI += std::fabs(L.u * net[j].invR + L.i);
        }
        iVoice = iSum * cRatio;
        lineCurrent = lineI;
    }
    bool restOk() const
    {
        for (const auto& L : rlin) if (! (std::fabs(L.u - linVL - L.vc) <= L.lim)) return false;
        return true;
    }
    void restWriteBack()
    {
        linOn = false;
        for (int j = 0; j < kNets; ++j) { net[j].u = rlin[j].u; net[j].iD = rlin[j].i; net[j].rested = true; }
    }

    // Rest state with every line idle: each network at u/R + i_d(u) = 0. The Ge diodes' reverse leakage (about Is each)
    // charges u to ~ R Is and draws a static current out of the voice input; the DC operating point includes it, so a
    // circuit started there does not drift (vIn = the voice input's DC voltage).
    void rest(double vIn)
    {
        const double RL = Rbus * Rin / (Rbus + Rin);
        const double VL = vIn * Rbus / (Rbus + Rin);
        double iSum = 0.0;
        for (auto& n : net) {
            double u = n.R * Is, i = 0.0, d = 0.0;
            for (int k = 0; k < 60; ++k) {
                diode(u, VL, RL, i, d);
                const double du = (u / n.R + i) / (1.0 / n.R + d);
                u -= du;
                if (std::fabs(du) < 1e-13) break;
            }
            diode(u, VL, RL, i, d);
            n.u = u; n.iD = i;
            iSum += i;
        }
        iVoice = iSum * Rbus / (Rbus + Rin);
        lineCurrent = 0.0;
    }

    double staticLoad() const { return Rin + Rbus; }    // resistor from the voice input to ground (inside the voice)
};

} // namespace rm
