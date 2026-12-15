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
};

struct VoiceTrigger {
    static constexpr int kNets = 3;
    TriggerNet net[kNets];
    double Rin = 100e3, Rbus = cv::kTrgRbus;
    double Is = cv::kTrgDiodeIs, nVt = cv::kTrgDiodeN * 0.025852;
    double iVoice = 0.0;          // current delivered into the voice input (A), last internal sample
    double lineCurrent = 0.0;     // current the lines supply into the networks (rail load), last internal sample
    double lastEdgeTime = -1e30;

    void reset()
    {
        for (auto& n : net) { const double C = n.C, R = n.R; n = TriggerNet(); n.C = C; n.R = R; }
        iVoice = lineCurrent = 0.0; lastEdgeTime = -1e30;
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

    // diode in series with R_L from u to V_L: current and di/du (nested Newton on the diode voltage)
    void diode(double u, double VL, double RL, double& i, double& didu) const
    {
        const double v = u - VL;
        double vd = v < 0.3 ? v : 0.3;
        if (v < 0.0) {
            // reverse: R_L * Is is negligible next to v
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

    // trapezoidal step of one network over dt seconds with the line constant
    void integrate(TriggerNet& n, double dt, double VL, double RL) const
    {
        if (dt <= 0.0) return;
        double i0, d0;
        diode(n.u, VL, RL, i0, d0);
        const double g0 = n.u / n.R + i0;
        const double k = dt / (2.0 * n.C);
        double u1 = n.u - 2.0 * k * g0;                              // explicit predictor
        for (int it = 0; it < 30; ++it) {
            double i1, d1;
            diode(u1, VL, RL, i1, d1);
            const double F = u1 - n.u + k * (g0 + u1 / n.R + i1);
            const double Fp = 1.0 + k * (1.0 / n.R + d1);
            const double du = F / Fp;
            u1 -= du;
            if (std::fabs(du) < 1e-10) break;
        }
        n.u = u1;
    }

    // Advance every network over the internal interval (t0, t1] (absolute host samples; secPerUnit converts to s).
    // vIn = voice input node voltage (previous sample).
    void advance(double t0, double t1, double secPerUnit, double vIn)
    {
        const double RL = Rbus * Rin / (Rbus + Rin);
        const double VL = vIn * Rbus / (Rbus + Rin);
        double iSum = 0.0, lineI = 0.0;
        for (auto& n : net) {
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
            integrate(n, (t1 - t) * secPerUnit, VL, RL);
            double i, d;
            diode(n.u, VL, RL, i, d);
            n.iD = i;
            iSum += i;
            lineI += std::fabs(n.u / n.R + i);
        }
        iVoice = iSum * Rbus / (Rbus + Rin);
        lineCurrent = lineI;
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
