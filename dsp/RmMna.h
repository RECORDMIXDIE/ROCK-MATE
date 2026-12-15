// ROCK-MATE — small dense modified-nodal-analysis (MNA) solver for the reference engine (algo engineer).
// RECORDMIXDIE. C++17, header-only, no allocation: every array has a fixed compile-time capacity.
//
// Method (the SPICE method, sized for 4..10-node circuits):
//   * unknowns = node voltages; ground = 0 V; "known" nodes (the 9 V rail, the summing node of the previous sample, the
//     noise bus, the voice outputs ...) are external voltages written by the caller before each step.
//   * capacitors and inductors: trapezoidal companion models (A-stable, no numerical damping, so the Q of the bass-drum
//     loop and the TOM tank is not changed by the integrator). Optional frequency pre-warping per circuit (the companion
//     uses T_eff = 2/w * tan(w T / 2)) so the one frequency that matters most is exact at every sample rate.
//   * nonlinear devices (Ebers-Moll BJT, Shockley diode, avalanche junction, saturating inductor) are linearised at the
//     current Newton iterate; the linear system is solved by Gaussian elimination with partial pivoting; Newton is damped
//     so that no junction voltage moves by more than kMaxJunctionStep per iteration.
//   * DC operating point: capacitors open, inductors short, damped Newton, then gmin stepping if needed.
// Sign convention: everything is drawn as NPN / positive rail. The board's Ge PNP / negative-rail circuits are the
// mirror image (all voltages and currents negated), which behaves identically.
#pragma once
#include <cmath>
#include <complex>
#include <cstring>

namespace rm {
namespace mna {

constexpr int kGnd = -1;
constexpr int kRail = -2;                       // ext[0]
constexpr int extNode(int k) { return -2 - k; } // ext[k]
constexpr double kVt = 0.025852;                // thermal voltage, 300 K
constexpr double kMaxJunctionStep = 0.15;       // V per Newton iteration (damping)
constexpr double kGmin = 1.0e-12;               // S, from every node to ground (numerical floor, as in SPICE)
constexpr double kTransientTol = 1e-9;          // V, Newton tolerance of the transient step (the reference's value)

inline double limExp(double x, double& d)
{
    // exp(x) with a linear continuation above x = 60 (no overflow during Newton excursions)
    if (x > 60.0) { const double e = 1.1420073898156842e26; d = e; return e * (1.0 + (x - 60.0)); }
    if (x < -200.0) { d = 0.0; return 0.0; }
    const double e = std::exp(x); d = e; return e;
}

struct Res { int a = kGnd, b = kGnd; double R = 1.0; };
struct Cap { int a = kGnd, b = kGnd; double C = 0.0; double vPrev = 0.0, iPrev = 0.0, J = 0.0; };
// Inductor. nonlinear: i(lambda) = lambda/L0 * (1 + (lambda/lamSat)^2) (soft saturation of a small EI core).
struct Ind { int a = kGnd, b = kGnd; double L0 = 1.0; double lamSat = 0.0; double lam = 0.0, vPrev = 0.0, iPrev = 0.0; };
// NPN Ebers-Moll (transport form). Is, betaF, betaR.
struct Bjt { int c = kGnd, b = kGnd, e = kGnd; double Is = 1e-14, bf = 150.0, br = 2.0; double Ic = 0.0, Ib = 0.0; };
// Diode anode a -> cathode k: I = Is (exp(v/nVt) - 1)
struct Dio { int a = kGnd, k = kGnd; double Is = 1e-9, nVt = 1.5 * kVt; double I = 0.0; };
// Reverse-biased junction in avalanche breakdown between a (positive side) and k: I = I0 (exp((v - Vz)/nVz) - exp(-Vz/nVz))
struct Zen { int a = kGnd, k = kGnd; double I0 = 1e-4, Vz = 6.2, nVz = 0.08; double I = 0.0; };
// Current source: I flows out of node 'from' and into node 'into'.
struct Isrc { int into = kGnd, from = kGnd; double I = 0.0; };

template <int N, int NX = 6, int MR = 24, int MC = 10, int ML = 2, int MQ = 3, int MD = 2, int MZ = 1, int MI = 6, int KP = 2 * MQ + MD + MZ + ML>
struct Circuit {
    // ---- topology and values (filled by the owning block) ----
    Res res[MR]; int nRes = 0;
    Cap cap[MC]; int nCap = 0;
    Ind ind[ML]; int nInd = 0;
    Bjt bjt[MQ]; int nBjt = 0;
    Dio dio[MD]; int nDio = 0;
    Zen zen[MZ]; int nZen = 0;
    Isrc src[MI]; int nSrc = 0;
    // ---- state ----
    double v[N] = {};                 // node voltages
    double ext[NX] = {};              // known voltages, ext[0] = rail
    double T = 1.0 / 48000.0, Teff = 1.0 / 48000.0, warpHz = 0.0;
    int lastIterations = 0;
    long long nonConverged = 0;
    // ---- scratch ----
    double A[N][N]; double rhs[N]; double x[N];

    int addRes(int a, int b, double R) { res[nRes].a = a; res[nRes].b = b; res[nRes].R = R; return nRes++; }
    int addCap(int a, int b, double C) { cap[nCap] = Cap(); cap[nCap].a = a; cap[nCap].b = b; cap[nCap].C = C; return nCap++; }
    int addInd(int a, int b, double L0, double lamSat) { ind[nInd] = Ind(); ind[nInd].a = a; ind[nInd].b = b; ind[nInd].L0 = L0; ind[nInd].lamSat = lamSat; return nInd++; }
    int addBjt(int c, int b, int e, double Is, double bf, double br) { bjt[nBjt] = Bjt(); bjt[nBjt].c = c; bjt[nBjt].b = b; bjt[nBjt].e = e; bjt[nBjt].Is = Is; bjt[nBjt].bf = bf; bjt[nBjt].br = br; return nBjt++; }
    int addDio(int a, int k, double Is, double nVt) { dio[nDio] = Dio(); dio[nDio].a = a; dio[nDio].k = k; dio[nDio].Is = Is; dio[nDio].nVt = nVt; return nDio++; }
    int addZen(int a, int k, double I0, double Vz, double nVz) { zen[nZen] = Zen(); zen[nZen].a = a; zen[nZen].k = k; zen[nZen].I0 = I0; zen[nZen].Vz = Vz; zen[nZen].nVz = nVz; return nZen++; }
    int addSrc(int into, int from) { src[nSrc] = Isrc(); src[nSrc].into = into; src[nSrc].from = from; return nSrc++; }

    void setTimestep(double t, double warp = 0.0)
    {
        T = t; warpHz = warp;
        if (warp > 0.0) {
            const double w = 2.0 * 3.14159265358979323846 * warp;
            Teff = 2.0 / w * std::tan(w * t * 0.5);
        } else {
            Teff = t;
        }
    }

    double volt(int n) const { return n >= 0 ? v[n] : (n == kGnd ? 0.0 : ext[-2 - n]); }
    double voltX(int n) const { return n >= 0 ? x[n] : (n == kGnd ? 0.0 : ext[-2 - n]); }

    // ---- stamping helpers (A x = rhs; A x = currents leaving each node) ----
    void stampG(int a, int b, double g)
    {
        if (a >= 0) { A[a][a] += g; if (b >= 0) A[a][b] -= g; else rhs[a] += g * volt(b); }
        if (b >= 0) { A[b][b] += g; if (a >= 0) A[b][a] -= g; else rhs[b] += g * volt(a); }
    }
    void stampI(int into, int from, double I)   // independent current I from 'from' into 'into'
    {
        if (into >= 0) rhs[into] += I;
        if (from >= 0) rhs[from] -= I;
    }
    // device current I0 leaving node p, with partials d[k] w.r.t. the voltages of nodes nd[k] (linearised at v)
    template <int K>
    void stampDev(int p, double I0, const int (&nd)[K], const double (&d)[K])
    {
        if (p < 0) return;
        double c = I0;
        for (int k = 0; k < K; ++k) {
            c -= d[k] * volt(nd[k]);
            if (nd[k] >= 0) A[p][nd[k]] += d[k]; else rhs[p] -= d[k] * volt(nd[k]);
        }
        rhs[p] -= c;
    }

    void assemble(bool dc)
    {
        std::memset(A, 0, sizeof(A));
        std::memset(rhs, 0, sizeof(rhs));
        for (int i = 0; i < N; ++i) A[i][i] += kGmin;
        for (int i = 0; i < nRes; ++i) stampG(res[i].a, res[i].b, 1.0 / res[i].R);
        for (int i = 0; i < nCap; ++i) {
            Cap& c = cap[i];
            if (dc) continue;
            const double g = 2.0 * c.C / Teff;
            c.J = g * c.vPrev + c.iPrev;
            stampG(c.a, c.b, g);
            stampI(c.a, c.b, c.J);
        }
        for (int i = 0; i < nInd; ++i) {
            Ind& l = ind[i];
            if (dc) { stampG(l.a, l.b, 1.0e3); continue; }
            const double vab = volt(l.a) - volt(l.b);
            const double lam = l.lam + 0.5 * Teff * (vab + l.vPrev);
            double iL, didl;
            indCurve(l, lam, iL, didl);
            const double g = didl * 0.5 * Teff;
            const int nd[2] = { l.a, l.b };
            const double d[2] = { g, -g };
            stampDev(l.a, iL, nd, d);
            const double dn[2] = { -g, g };
            stampDev(l.b, -iL, nd, dn);
        }
        for (int i = 0; i < nBjt; ++i) {
            Bjt& q = bjt[i];
            const double vb = volt(q.b), vc = volt(q.c), ve = volt(q.e);
            double dF, dR;
            const double eF = limExp((vb - ve) / kVt, dF);
            const double eR = limExp((vb - vc) / kVt, dR);
            const double gF = q.Is / kVt * dF, gR = q.Is / kVt * dR;
            const double ict = q.Is * (eF - eR);
            const double ibe = q.Is / q.bf * (eF - 1.0);
            const double ibc = q.Is / q.br * (eR - 1.0);
            const double Ic = ict - ibc, Ib = ibe + ibc, Ie = Ic + Ib;
            // partials w.r.t. (vc, vb, ve)
            const double dIc_c = gR + gR / q.br, dIc_b = gF - gR - gR / q.br, dIc_e = -gF;
            const double dIb_c = -gR / q.br, dIb_b = gF / q.bf + gR / q.br, dIb_e = -gF / q.bf;
            const int nd[3] = { q.c, q.b, q.e };
            const double dc_[3] = { dIc_c, dIc_b, dIc_e };
            const double db_[3] = { dIb_c, dIb_b, dIb_e };
            const double de_[3] = { -(dIc_c + dIb_c), -(dIc_b + dIb_b), -(dIc_e + dIb_e) };
            stampDev(q.c, Ic, nd, dc_);
            stampDev(q.b, Ib, nd, db_);
            stampDev(q.e, -Ie, nd, de_);
        }
        for (int i = 0; i < nDio; ++i) {
            Dio& dd = dio[i];
            const double vd = volt(dd.a) - volt(dd.k);
            double de;
            const double e = limExp(vd / dd.nVt, de);
            const double I = dd.Is * (e - 1.0), g = dd.Is / dd.nVt * de;
            const int nd[2] = { dd.a, dd.k };
            const double d1[2] = { g, -g }, d2[2] = { -g, g };
            stampDev(dd.a, I, nd, d1);
            stampDev(dd.k, -I, nd, d2);
        }
        for (int i = 0; i < nZen; ++i) {
            Zen& z = zen[i];
            const double vz = volt(z.a) - volt(z.k);
            double de;
            const double e = limExp((vz - z.Vz) / z.nVz, de);
            const double I = z.I0 * (e - std::exp(-z.Vz / z.nVz)), g = z.I0 / z.nVz * de;
            const int nd[2] = { z.a, z.k };
            const double d1[2] = { g, -g }, d2[2] = { -g, g };
            stampDev(z.a, I, nd, d1);
            stampDev(z.k, -I, nd, d2);
        }
        for (int i = 0; i < nSrc; ++i) stampI(src[i].into, src[i].from, src[i].I);
    }

    static void indCurve(const Ind& l, double lam, double& i, double& didl)
    {
        if (l.lamSat > 0.0) {
            const double r = lam / l.lamSat;
            i = lam / l.L0 * (1.0 + r * r);
            didl = (1.0 + 3.0 * r * r) / l.L0;
        } else {
            i = lam / l.L0; didl = 1.0 / l.L0;
        }
    }

    bool solveLinear()
    {
        // Gaussian elimination with partial pivoting on A x = rhs (A, rhs destroyed)
        for (int k = 0; k < N; ++k) {
            int p = k; double m = std::fabs(A[k][k]);
            for (int i = k + 1; i < N; ++i) { const double a = std::fabs(A[i][k]); if (a > m) { m = a; p = i; } }
            if (m < 1e-300) return false;
            if (p != k) {
                for (int j = 0; j < N; ++j) { const double t = A[k][j]; A[k][j] = A[p][j]; A[p][j] = t; }
                const double t = rhs[k]; rhs[k] = rhs[p]; rhs[p] = t;
            }
            const double inv = 1.0 / A[k][k];
            for (int i = k + 1; i < N; ++i) {
                const double f = A[i][k] * inv;
                if (f == 0.0) continue;
                for (int j = k + 1; j < N; ++j) A[i][j] -= f * A[k][j];
                rhs[i] -= f * rhs[k];
            }
        }
        for (int i = N - 1; i >= 0; --i) {
            double s = rhs[i];
            for (int j = i + 1; j < N; ++j) s -= A[i][j] * x[j];
            x[i] = s / A[i][i];
        }
        return true;
    }

    bool nonlinear() const { return nBjt > 0 || nDio > 0 || nZen > 0 || (nInd > 0 && ind[0].lamSat > 0.0); }

    // Largest junction-voltage change between the iterate v and the candidate x (for damping).
    // Largest junction-voltage step of a Newton update (the damping test). A BJT or diode junction that is deep in reverse
    // bias (v / (n Vt) < -40) at BOTH ends of the step is exactly linear there (e^x - 1 = -1 in double; conductance below
    // gmin): no exponential to overshoot, so it does not limit the step (review pass 1: at 192 kHz the noise current
    // drove the noise amplifier's base-emitter junction 5 V into reverse; 0.15 V per iteration needed > 60 iterations).
    // The converged solution is unchanged; the optimised engine's reduced Newton applies the same rule.
    double junctionStep() const
    {
        double m = 0.0;
        auto deep = [](double a, double b, double inv) { return a * inv < -40.0 && b * inv < -40.0; };
        for (int i = 0; i < nBjt; ++i) {
            const Bjt& q = bjt[i];
            const double e0 = volt(q.b) - volt(q.e), e1 = voltX(q.b) - voltX(q.e);
            const double c0 = volt(q.b) - volt(q.c), c1 = voltX(q.b) - voltX(q.c);
            const double d1 = deep(e0, e1, 1.0 / kVt) ? 0.0 : std::fabs(e1 - e0);
            const double d2 = deep(c0, c1, 1.0 / kVt) ? 0.0 : std::fabs(c1 - c0);
            if (d1 > m) m = d1;
            if (d2 > m) m = d2;
        }
        for (int i = 0; i < nDio; ++i) {
            const double a0 = volt(dio[i].a) - volt(dio[i].k), a1 = voltX(dio[i].a) - voltX(dio[i].k);
            const double d = deep(a0, a1, 1.0 / dio[i].nVt) ? 0.0 : std::fabs(a1 - a0);
            if (d > m) m = d;
        }
        for (int i = 0; i < nZen; ++i) { const double d = std::fabs((voltX(zen[i].a) - voltX(zen[i].k)) - (volt(zen[i].a) - volt(zen[i].k))); if (d > m) m = d; }
        return m;
    }

    // One Newton solve at the present timestep (dc = operating point). Returns true when converged.
    bool newton(bool dc, int maxIter, double tol)
    {
        const bool nl = nonlinear() || dc;
        double prevMd = 1e300;
        for (int it = 0; it < maxIter; ++it) {
            assemble(dc);
            if (! solveLinear()) { lastIterations = it + 1; return false; }
            double scale = 1.0;
            if (nl) {
                const double js = junctionStep();
                if (js > kMaxJunctionStep) scale = kMaxJunctionStep / js;
            }
            double md = 0.0;
            for (int i = 0; i < N; ++i) {
                const double d = (x[i] - v[i]) * scale;
                v[i] += d;
                if (std::fabs(d) > md) md = std::fabs(d);
            }
            if (! nl) { lastIterations = it + 1; return true; }
            if (md < tol && scale == 1.0) { lastIterations = it + 1; return true; }
            // round-off floor: a circuit with a large capacitor's companion conductance (e.g. the noise stage's 220 uF
            // supply filter at 4x) cannot resolve updates below ~1 nV; an update that no longer shrinks there is converged
            if (scale == 1.0 && md < 100.0 * tol && md >= 0.5 * prevMd) { lastIterations = it + 1; return true; }
            prevMd = md;
        }
        lastIterations = maxIter;
        return false;
    }

    // Commit the companion-model histories after a converged step.
    void commit()
    {
        for (int i = 0; i < nCap; ++i) {
            Cap& c = cap[i];
            const double vab = volt(c.a) - volt(c.b);
            const double g = 2.0 * c.C / Teff;
            c.iPrev = g * vab - c.J;
            c.vPrev = vab;
        }
        for (int i = 0; i < nInd; ++i) {
            Ind& l = ind[i];
            const double vab = volt(l.a) - volt(l.b);
            l.lam += 0.5 * Teff * (vab + l.vPrev);
            double iL, d;
            indCurve(l, l.lam, iL, d);
            l.iPrev = iL;
            l.vPrev = vab;
        }
        evalDevices();
    }

    void evalDevices()
    {
        for (int i = 0; i < nBjt; ++i) {
            Bjt& q = bjt[i];
            double d;
            const double eF = limExp((volt(q.b) - volt(q.e)) / kVt, d);
            const double eR = limExp((volt(q.b) - volt(q.c)) / kVt, d);
            q.Ic = q.Is * (eF - eR) - q.Is / q.br * (eR - 1.0);
            q.Ib = q.Is / q.bf * (eF - 1.0) + q.Is / q.br * (eR - 1.0);
        }
        for (int i = 0; i < nDio; ++i) { double d; dio[i].I = dio[i].Is * (limExp((volt(dio[i].a) - volt(dio[i].k)) / dio[i].nVt, d) - 1.0); }
        for (int i = 0; i < nZen; ++i) { double d; const Zen& z = zen[i]; zen[i].I = z.I0 * (limExp((volt(z.a) - volt(z.k) - z.Vz) / z.nVz, d) - std::exp(-z.Vz / z.nVz)); }
    }

    // One transient step of length T. Returns true when Newton converged.
    // CPU pass: the same damped Newton iteration, solved on the nonlinear ports only (fastNewton below); the dense
    // reference iteration (newton) remains the fallback and the DC solver.
    // CPU pass (rest): the state was written back from a LinRest; the predictor's history and the cached device
    // functions belong to the steps before the rest
    void restResume() { fHistN = 0; fLinOk = false; }

    bool step()
    {
        if (fastDirty || Teff != fKeyTeff) fastBuild();
        else if (fNPend > 0) applyPending();
        else if (fUpdates > 0) fastBuild();                 // the glide is over: exact factorisation again
        const bool fast = fastValid;
        const bool ok = fast ? fastNewton(60, kTransientTol) : newton(false, 60, kTransientTol);
        if (! ok) ++nonConverged;
        if (fast) commitFast(); else commit();
        return ok;
    }

    // ---- CPU pass (CPU efficiency expert): reduced Newton on the nonlinear ports -----------------------------------
    // The transient MNA system is  G x + Q j(u) = b,  u = P^T x + u_ext:  G = resistors + capacitor companions + gmin
    // (constant while the resistor values and T_eff are), j = the K junction / inductor functions (BJT: the Ebers-Moll
    // forward and reverse junction currents F = Is(e^(vbe/Vt) - 1), R = Is(e^(vbc/Vt) - 1); diode; avalanche junction;
    // saturating inductor), Q = how each function's current leaves the nodes (BJT: Ic = F - R(1 + 1/br),
    // Ib = F/bf + R/br, -Ie = -(F(1 + 1/bf) - R)), P = the port incidence. With H = G^-1 (factored when G changes),
    // Z = H Q, W = P^T Z, the reference's Newton step at the iterate v (linearised j_k + D_k (u - u_k)) is exactly
    //     (I + D_k W) c = j_k + D_k (u_lin - u_k),   x = x_lin - Z c,   x_lin = H b,  u_lin = P^T x_lin + u_ext,
    // the Schur complement of the reference's dense N x N solve onto the K ports. Same iterates in exact arithmetic,
    // same convergence tests (largest node step, from x); only the round-off differs. Cost per iteration: the live
    // ports' evaluations + a tiny solve + N per live port (was a dense N x N assembly and elimination).
    // Equivalences used (each changes results by round-off only):
    //   * a BJT / diode junction with x = v/(n Vt) < -40 contributes exactly -Is (e^x < 4.3e-18: e^x - 1 rounds to -1
    //     in double) and a conductance below 2e-30 S (absorbed by the 1e-12 S gmin of every node): it is not
    //     evaluated; when frozen at the start of a step it is folded into x_lin as a constant current and the Newton
    //     runs on the live ports only (restart on all ports if it leaves the region during the step). A junction frozen
    //     at both ends of an iteration is left out of the damping test (no exponential there to overshoot).
    //   * e^x is carried from the last evaluation of the same port: e^x = e^x0 * e^(x - x0) with a degree-6 Taylor
    //     polynomial for |x - x0| <= 1/64 (truncation < 5e-17 relative); a true exp at least every 64 products.
    //   * divisions by fixed values (1/R of rail resistors, 1/bf, 1/br, 1/L0, ...) are multiplications by cached
    //     reciprocals.
    static constexpr int KMc = KP;
    static constexpr int K1 = KMc > 0 ? KMc : 1;
    static constexpr int NE = N + 1 + NX;            // extended voltage vector: nodes, ground (0 V), known nodes
    static constexpr int xi(int n) { return n >= 0 ? n : N - 1 - n; }
    struct FastPort { int pos = kGnd, neg = kGnd, pi = 0, ni = 0; int kind = 0; int dev = 0; double c0 = 0.0, inv = 1.0, off = 0.0, a = 0.0, g = 0.0; };
    // kind 0 BJT F, 1 BJT R, 2 diode, 3 avalanche, 4 inductor. x = (u - off) * inv; f = a (e - c0); d = g e
    struct ExtTerm { int node = 0, ext = 0; double g = 0.0; };
    bool fastValid = false, fastDirty = true;
    int fK = 0, fNExt = 0;
    double fKeyTeff = -1.0;
    double fGcap[MC] = {};
    FastPort fPort[K1];
    ExtTerm fExt[MR + MC];
    double fW[K1][K1] = {};
    // column-major H^T and Z^T: x_lin and x accumulate column by column (axpy, vectorisable); G^T for the incremental
    // form of the linear solve
    double fHT[N][N] = {}, fZT[K1][N] = {}, fGT[N][N] = {};
    // incidence in the extended vector (branch-free assembly and commit)
    int fCapA[MC] = {}, fCapB[MC] = {}, fSrcIn[MI] = {}, fSrcFrom[MI] = {};
    double fLinC[K1] = {};          // device functions at the accepted solution (linearised; exact to round-off)
    bool fLinOk = false;
    // exponential carried per port across iterations and steps
    double fXe[K1] = {}, fEe[K1] = {}; int fEn[K1] = {};
    // early acceptance (one live port): |Z| column maxima; optional predictor (quadratic extrapolation of the port)
    double fZmax[K1] = {};
    bool fPredict = false;                       // set by the owning block for smooth one-port circuits (bass drum)
    double fHist[K1][3] = {}; int fHistN = 0;
    // reciprocals
    double fIbf[MQ] = {}, fIbr[MQ] = {}, fIL0[ML > 0 ? ML : 1] = {}, fILs[ML > 0 ? ML : 1] = {};
    // rail-current bookkeeping (railCurrent(): the reference's terms in the reference's order)
    int fRailRes[MR] = {}, fRailResOther[MR] = {}; double fRailInvR[MR] = {}; int fNRailRes = 0;

    // A resistor that changes while the factorisation is valid is applied as a rank-1 (Sherman-Morrison) update at the
    // next step (N^2 + N K work instead of an N^3 refactorisation per sample during a trim / VOLUME glide); the exact
    // factorisation is rebuilt when the glide ends and at least every kMaxUpdates updates (bounded round-off drift).
    static constexpr int kMaxPend = 8, kMaxUpdates = 256;
    struct Pend { int i = 0; double g0 = 0.0, g1 = 0.0; };
    Pend fPend[kMaxPend]; int fNPend = 0, fUpdates = 0;
    int fResExt[MR] = {}, fResRail[MR] = {};          // resistor -> its fExt slot / rail slot (-1: none)
    void setRes(int i, double R)
    {
        if (res[i].R == R) return;
        if (fastValid && ! fastDirty && fNPend < kMaxPend && fUpdates + fNPend < kMaxUpdates) {
            fPend[fNPend].i = i; fPend[fNPend].g0 = 1.0 / res[i].R; fPend[fNPend].g1 = 1.0 / R; ++fNPend;
        } else fastDirty = true;
        res[i].R = R;
    }
    void applyPending()
    {
        for (int k = 0; k < fNPend; ++k) {
            const Pend& pd = fPend[k];
            const int a = res[pd.i].a, bb = res[pd.i].b;
            const double dg = pd.g1 - pd.g0;
            if (fResExt[pd.i] >= 0) fExt[fResExt[pd.i]].g = pd.g1;
            if (fResRail[pd.i] >= 0) fRailInvR[fResRail[pd.i]] = pd.g1;
            if (a < 0 && bb < 0) continue;
            double cu[N], ru[N], zu[K1];
            for (int i = 0; i < N; ++i) {
                cu[i] = (a >= 0 ? fHT[a][i] : 0.0) - (bb >= 0 ? fHT[bb][i] : 0.0);     // H u (column)
                ru[i] = (a >= 0 ? fHT[i][a] : 0.0) - (bb >= 0 ? fHT[i][bb] : 0.0);     // u^T H (row)
            }
            for (int m = 0; m < KMc; ++m) zu[m] = (a >= 0 ? fZT[m][a] : 0.0) - (bb >= 0 ? fZT[m][bb] : 0.0);
            const double r = (a >= 0 ? cu[a] : 0.0) - (bb >= 0 ? cu[bb] : 0.0);
            const double den = 1.0 + dg * r;
            if (! (std::fabs(den) > 1e-12)) { fastDirty = true; fNPend = 0; return; }
            const double alpha = dg / den;
            if (a >= 0) fGT[a][a] += dg;
            if (bb >= 0) fGT[bb][bb] += dg;
            if (a >= 0 && bb >= 0) { fGT[a][bb] -= dg; fGT[bb][a] -= dg; }
            for (int j = 0; j < N; ++j) { const double f = alpha * ru[j]; double* h = fHT[j]; for (int i = 0; i < N; ++i) h[i] -= cu[i] * f; }
            for (int m = 0; m < KMc; ++m) { const double f = alpha * zu[m]; double* z = fZT[m]; for (int i = 0; i < N; ++i) z[i] -= cu[i] * f; }
        }
        for (int a = 0; a < K1; ++a)
            for (int m = 0; m < K1; ++m)
                fW[a][m] = (fPort[a].pos >= 0 ? fZT[m][fPort[a].pos] : 0.0) - (fPort[a].neg >= 0 ? fZT[m][fPort[a].neg] : 0.0);
        zmaxUpdate();
        fUpdates += fNPend;
        fNPend = 0;
    }
    void zmaxUpdate() { for (int m = 0; m < KMc; ++m) { double z = 0.0; for (int i = 0; i < N; ++i) { const double a = std::fabs(fZT[m][i]); z = a > z ? a : z; } fZmax[m] = z; } }

    void fastBuild()
    {
        fastValid = false; fastDirty = false; fKeyTeff = Teff; fNPend = 0; fUpdates = 0;
        for (int i = 0; i < MR; ++i) { fResExt[i] = -1; fResRail[i] = -1; }
        double G[N][N];
        for (int i = 0; i < N; ++i) { for (int j = 0; j < N; ++j) G[i][j] = 0.0; G[i][i] = kGmin; }
        fNExt = 0;
        auto addG = [&](int a, int b, double g) {
            if (a >= 0) { G[a][a] += g; if (b >= 0) G[a][b] -= g; else if (b != kGnd) { fExt[fNExt].node = a; fExt[fNExt].ext = -2 - b; fExt[fNExt].g = g; ++fNExt; } }
            if (b >= 0) { G[b][b] += g; if (a >= 0) G[b][a] -= g; else if (a != kGnd) { fExt[fNExt].node = b; fExt[fNExt].ext = -2 - a; fExt[fNExt].g = g; ++fNExt; } }
        };
        for (int i = 0; i < nRes; ++i) { const int e0 = fNExt; addG(res[i].a, res[i].b, 1.0 / res[i].R); if (fNExt > e0) fResExt[i] = e0; }
        for (int i = 0; i < nCap; ++i) { fGcap[i] = 2.0 * cap[i].C / Teff; addG(cap[i].a, cap[i].b, fGcap[i]); }
        fNRailRes = 0;
        for (int i = 0; i < nRes; ++i) {
            if (res[i].a == kRail) { fResRail[i] = fNRailRes; fRailRes[fNRailRes] = i; fRailResOther[fNRailRes] = xi(res[i].b); fRailInvR[fNRailRes] = 1.0 / res[i].R; ++fNRailRes; }
            else if (res[i].b == kRail) { fResRail[i] = fNRailRes; fRailRes[fNRailRes] = i; fRailResOther[fNRailRes] = xi(res[i].a); fRailInvR[fNRailRes] = 1.0 / res[i].R; ++fNRailRes; }
        }
        for (int i = 0; i < nCap; ++i) { fCapA[i] = xi(cap[i].a); fCapB[i] = xi(cap[i].b); }
        for (int i = 0; i < nSrc; ++i) { fSrcIn[i] = xi(src[i].into); fSrcFrom[i] = xi(src[i].from); }
        for (int i = 0; i < nBjt; ++i) { fIbf[i] = 1.0 / bjt[i].bf; fIbr[i] = 1.0 / bjt[i].br; }
        for (int i = 0; i < nInd; ++i) { fIL0[i] = 1.0 / ind[i].L0; fILs[i] = ind[i].lamSat > 0.0 ? 1.0 / ind[i].lamSat : 0.0; }
        // ports and Q
        const int nPorts = 2 * nBjt + nDio + nZen + nInd;
        if (nPorts != KMc) return;                                   // capacity mismatch: the reference iteration is used
        double Q[N][K1];
        for (int i = 0; i < N; ++i) for (int m = 0; m < K1; ++m) Q[i][m] = 0.0;
        int K = 0;
        auto qAdd = [&](int node, int m, double w) { if (node >= 0) Q[node][m] += w; };
        auto port = [&](int pos, int neg, int kind, int dev) -> FastPort& {
            FastPort& p = fPort[K];
            const bool keep = p.pos == pos && p.neg == neg && p.kind == kind && p.dev == dev;
            p.pos = pos; p.neg = neg; p.pi = xi(pos); p.ni = xi(neg); p.kind = kind; p.dev = dev;
            if (! keep) fEn[K] = -1;
            return p;
        };
        for (int i = 0; i < nBjt; ++i) {
            const Bjt& q = bjt[i];
            FastPort& pf = port(q.b, q.e, 0, i); pf.inv = 1.0 / kVt; pf.off = 0.0; pf.a = q.Is; pf.g = q.Is / kVt; pf.c0 = 1.0;
            qAdd(q.c, K, 1.0); qAdd(q.b, K, 1.0 / q.bf); qAdd(q.e, K, -(1.0 + 1.0 / q.bf)); ++K;
            FastPort& pr = port(q.b, q.c, 1, i); pr.inv = 1.0 / kVt; pr.off = 0.0; pr.a = q.Is; pr.g = q.Is / kVt; pr.c0 = 1.0;
            qAdd(q.c, K, -(1.0 + 1.0 / q.br)); qAdd(q.b, K, 1.0 / q.br); qAdd(q.e, K, 1.0); ++K;
        }
        for (int i = 0; i < nDio; ++i) {
            FastPort& p = port(dio[i].a, dio[i].k, 2, i); p.inv = 1.0 / dio[i].nVt; p.off = 0.0; p.a = dio[i].Is; p.g = dio[i].Is / dio[i].nVt; p.c0 = 1.0;
            qAdd(dio[i].a, K, 1.0); qAdd(dio[i].k, K, -1.0); ++K;
        }
        for (int i = 0; i < nZen; ++i) {
            FastPort& p = port(zen[i].a, zen[i].k, 3, i); p.inv = 1.0 / zen[i].nVz; p.off = zen[i].Vz;
            p.a = zen[i].I0; p.g = zen[i].I0 / zen[i].nVz; p.c0 = std::exp(-zen[i].Vz / zen[i].nVz);
            qAdd(zen[i].a, K, 1.0); qAdd(zen[i].k, K, -1.0); ++K;
        }
        for (int i = 0; i < nInd; ++i) {
            port(ind[i].a, ind[i].b, 4, i);
            qAdd(ind[i].a, K, 1.0); qAdd(ind[i].b, K, -1.0); ++K;
        }
        fK = K;
        for (int i = 0; i < N; ++i) for (int j = 0; j < N; ++j) fGT[j][i] = G[i][j];
        // H = G^-1 (Gauss-Jordan, partial pivoting) on the symmetrically equilibrated S G S, S = diag(1/sqrt(G_ii))
        double sc[N];
        for (int i = 0; i < N; ++i) sc[i] = 1.0 / std::sqrt(G[i][i]);
        for (int i = 0; i < N; ++i) for (int j = 0; j < N; ++j) G[i][j] *= sc[i] * sc[j];
        double B[N][N];
        for (int i = 0; i < N; ++i) for (int j = 0; j < N; ++j) B[i][j] = i == j ? 1.0 : 0.0;
        for (int k = 0; k < N; ++k) {
            int pv = k; double m = std::fabs(G[k][k]);
            for (int i = k + 1; i < N; ++i) if (std::fabs(G[i][k]) > m) { m = std::fabs(G[i][k]); pv = i; }
            if (m < 1e-300) return;
            if (pv != k) for (int j = 0; j < N; ++j) { const double t = G[k][j]; G[k][j] = G[pv][j]; G[pv][j] = t; const double u = B[k][j]; B[k][j] = B[pv][j]; B[pv][j] = u; }
            const double inv = 1.0 / G[k][k];
            for (int j = 0; j < N; ++j) { G[k][j] *= inv; B[k][j] *= inv; }
            for (int i = 0; i < N; ++i) {
                if (i == k || G[i][k] == 0.0) continue;
                const double f = G[i][k];
                for (int j = 0; j < N; ++j) { G[i][j] -= f * G[k][j]; B[i][j] -= f * B[k][j]; }
            }
        }
        for (int i = 0; i < N; ++i) for (int j = 0; j < N; ++j) B[i][j] *= sc[i] * sc[j];
        for (int i = 0; i < N; ++i) for (int j = 0; j < N; ++j) fHT[j][i] = B[i][j];
        double Zr[N][K1];
        for (int i = 0; i < N; ++i)
            for (int m = 0; m < K1; ++m) {
                double sm = 0.0;
                for (int j = 0; j < N; ++j) sm += B[i][j] * Q[j][m];
                Zr[i][m] = sm; fZT[m][i] = sm;
            }
        for (int a = 0; a < K1; ++a)
            for (int m = 0; m < K1; ++m)
                fW[a][m] = (fPort[a].pos >= 0 ? Zr[fPort[a].pos][m] : 0.0) - (fPort[a].neg >= 0 ? Zr[fPort[a].neg][m] : 0.0);
        zmaxUpdate();
        fastValid = true;
    }

    static double expTaylor(double dx)        // e^dx for |dx| <= 1/64, degree 6 (truncation < 5e-17 relative), Estrin form
    {
        const double d2 = dx * dx;
        return ((1.0 + dx) + d2 * (0.5 + dx * (1.0 / 6.0))) + (d2 * d2) * ((1.0 / 24.0 + dx * (1.0 / 120.0)) + d2 * (1.0 / 720.0));
    }
    void indEval(int k, double lam, double& i, double& didl) const     // indCurve with cached reciprocals
    {
        if (ind[k].lamSat > 0.0) {
            const double r = lam * fILs[k];
            i = lam * fIL0[k] * (1.0 + r * r);
            didl = (1.0 + 3.0 * r * r) * fIL0[k];
        } else { i = lam * fIL0[k]; didl = fIL0[k]; }
    }

    // port function and derivative at u (the reference's device equations, limExp semantics, carried exponential)
    void portEvalFast(int m, double u, double& f, double& d)
    {
        const FastPort& p = fPort[m];
        if (p.kind == 4) {
            const Ind& l = ind[p.dev];
            const double lam = l.lam + 0.5 * Teff * (u + l.vPrev);
            double iL, didl;
            indEval(p.dev, lam, iL, didl);
            f = iL; d = didl * 0.5 * Teff;
            return;
        }
        const double xx = (u - p.off) * p.inv;
        if (p.kind != 3 && xx < -40.0) { f = -p.a; d = 0.0; return; }
        if (xx > 60.0) { double de; const double lin = limExp(xx, de); f = p.a * (lin - p.c0); d = p.g * de; fEn[m] = -1; return; }
        double e;
        const double dx = xx - fXe[m];
        if (fEn[m] >= 0 && fEn[m] < 64 && dx <= 0.015625 && dx >= -0.015625) { e = fEe[m] * expTaylor(dx); ++fEn[m]; }
        else if (xx <= 0.015625 && xx >= -0.015625) { e = expTaylor(xx); fEn[m] = 0; }
        else { e = std::exp(xx); fEn[m] = 0; }
        fXe[m] = xx; fEe[m] = e;
        f = p.a * (e - p.c0); d = p.g * e;
    }
    bool freezable(int m, double u) const
    {
        const FastPort& p = fPort[m];
        return p.kind <= 2 && (u - p.off) * p.inv < -40.0;
    }

    // Transient Newton on the live ports (see above).
    bool fastNewton(int maxIter, double tol)
    {
        fLinOk = false;
        double vx[NE], xx[NE], b[NE];
        for (int i = 0; i < N; ++i) vx[i] = v[i];
        vx[N] = 0.0;
        for (int k = 0; k < NX; ++k) vx[N + 1 + k] = ext[k];
        for (int i = N; i < NE; ++i) xx[i] = vx[i];
        for (int i = 0; i < NE; ++i) b[i] = 0.0;
        for (int i = 0; i < nCap; ++i) {
            Cap& c = cap[i];
            c.J = fGcap[i] * c.vPrev + c.iPrev;
            b[fCapA[i]] += c.J;
            b[fCapB[i]] -= c.J;
        }
        for (int i = 0; i < nSrc; ++i) { b[fSrcIn[i]] += src[i].I; b[fSrcFrom[i]] -= src[i].I; }
        for (int i = 0; i < fNExt; ++i) b[fExt[i].node] += fExt[i].g * ext[fExt[i].ext];
        // linear part in incremental form: x_lin = v + H (b - G v). The capacitor history currents in b are large at high
        // internal rates (2C/T up to ~340 S at 768 kHz); H's entries carry absolute errors ~ eps |H|, which multiplied by
        // b gave a slow offset (-124 dBFS at the jack at 768 kHz); the residual b - G v is small and keeps the solve at
        // the reference's own round-off floor (measured: -162 dBFS, as the reference against itself).
        double xl[N], rr[N];
        for (int i = 0; i < N; ++i) { rr[i] = b[i]; xl[i] = 0.0; }
        for (int j = 0; j < N; ++j) { const double vj = v[j]; const double* g = fGT[j]; for (int i = 0; i < N; ++i) rr[i] -= g[i] * vj; }
        for (int j = 0; j < N; ++j) { const double bj = rr[j]; const double* h = fHT[j]; for (int i = 0; i < N; ++i) xl[i] += h[i] * bj; }
        for (int i = 0; i < N; ++i) xl[i] += v[i];
        double xl0[N];
        for (int i = 0; i < N; ++i) xl0[i] = xl[i];
        // frozen set at the start
        int act[K1], frz[K1]; int na = 0, nf = 0;
        for (int m = 0; m < KMc; ++m) {
            if (freezable(m, vx[fPort[m].pi] - vx[fPort[m].ni])) frz[nf++] = m; else act[na++] = m;
        }
        for (int k = 0; k < nf; ++k) { const int m = frz[k]; const double cm = fPort[m].a; const double* z = fZT[m]; for (int i = 0; i < N; ++i) xl[i] += z[i] * cm; }
        // u_lin of the live ports (x_lin with the known-node tail)
        double ul[K1];
        for (int k = 0; k < na; ++k) {
            const FastPort& p = fPort[act[k]];
            ul[k] = (p.pi < N ? xl[p.pi] : vx[p.pi]) - (p.ni < N ? xl[p.ni] : vx[p.ni]);
        }
        double prevMd = 1e300;
        double c[K1];
        // predictor (one live port, smooth circuits): linearise the first iteration at the quadratic extrapolation of the
        // port's last three accepted voltages; only the starting point of the iteration changes
        bool pred = fPredict && (na == 1 || na == 2) && fHistN >= 3;
        double mInvNorm = 0.0;                        // ||M^-1||_inf of the last 2 x 2 solve (early acceptance)
        for (int it = 0; it < maxIter; ++it) {
            double f[K1], d[K1], uk[K1], M[K1][K1], r[K1];
            for (int k = 0; k < na; ++k) {
                const int m = act[k];
                uk[k] = vx[fPort[m].pi] - vx[fPort[m].ni];
                if (pred && it == 0) uk[k] = 3.0 * fHist[m][0] - 3.0 * fHist[m][1] + fHist[m][2];
                portEvalFast(m, uk[k], f[k], d[k]);
            }
            for (int k = 0; k < nf; ++k) {
                const int m = frz[k];
                if (! freezable(m, vx[fPort[m].pi] - vx[fPort[m].ni])) {     // left the frozen region: all ports
                    return fastNewtonAll(maxIter, tol, xl0);
                }
            }
            if (na == 1) {
                const double m00 = 1.0 + d[0] * fW[act[0]][act[0]];
                if (std::fabs(m00) < 1e-300) { lastIterations = it + 1; return false; }
                c[0] = (f[0] + d[0] * (ul[0] - uk[0])) / m00;
            } else if (na == 2) {
                const int a0 = act[0], a1 = act[1];
                double m00 = 1.0 + d[0] * fW[a0][a0], m01 = d[0] * fW[a0][a1], m10 = d[1] * fW[a1][a0], m11 = 1.0 + d[1] * fW[a1][a1];
                double r0 = f[0] + d[0] * (ul[0] - uk[0]), r1 = f[1] + d[1] * (ul[1] - uk[1]);
                bool sw = false;
                if (std::fabs(m10) > std::fabs(m00)) {           // partial pivoting
                    double t = m00; m00 = m10; m10 = t; t = m01; m01 = m11; m11 = t; t = r0; r0 = r1; r1 = t; sw = true;
                }
                (void)sw;
                const double det = m00 * m11 - m01 * m10;
                if (! (std::fabs(det) > 1e-300)) { lastIterations = it + 1; return false; }
                { const double ra = std::fabs(m00) + std::fabs(m01), rb = std::fabs(m10) + std::fabs(m11); mInvNorm = (ra > rb ? ra : rb) / std::fabs(det); }
                const double idet = 1.0 / det;                   // 2 x 2 by cofactors (rows pivoted): one division
                c[1] = (m00 * r1 - m10 * r0) * idet;
                c[0] = (m11 * r0 - m01 * r1) * idet;
            } else if (na > 0) {
                for (int a = 0; a < na; ++a) {
                    for (int k = 0; k < na; ++k) M[a][k] = d[a] * fW[act[a]][act[k]];
                    M[a][a] += 1.0;
                    r[a] = f[a] + d[a] * (ul[a] - uk[a]);
                }
                if (! solveSmallN(M, r, c, na)) { lastIterations = it + 1; return false; }
            }
            for (int i = 0; i < N; ++i) xx[i] = xl[i];
            for (int k = 0; k < na; ++k) { const double* z = fZT[act[k]]; const double ck = c[k]; for (int i = 0; i < N; ++i) xx[i] -= z[i] * ck; }
            double js = 0.0;
            for (int m = 0; m < KMc; ++m) {
                const FastPort& p = fPort[m];
                if (p.kind == 4) continue;
                double u0 = vx[p.pi] - vx[p.ni];
                const double u1 = xx[p.pi] - xx[p.ni];
                if (pred && it == 0) { for (int k = 0; k < na; ++k) if (m == act[k]) u0 = uk[k]; }   // predicted: step from the linearisation point
                if (freezable(m, u0) && freezable(m, u1)) continue;
                const double dj = std::fabs(u1 - u0);
                if (dj > js) js = dj;
            }
            if (pred && it == 0 && js > kMaxJunctionStep) { pred = false; continue; }   // poor prediction: iterate from v
            const double scale = js > kMaxJunctionStep ? kMaxJunctionStep / js : 1.0;
            double md = 0.0;
            for (int i = 0; i < N; ++i) {
                const double dd = (xx[i] - vx[i]) * scale;
                vx[i] += dd;
                const double ad = std::fabs(dd);
                md = ad > md ? ad : md;
            }
            bool done = (md < tol && scale == 1.0) || (scale == 1.0 && md < 100.0 * tol && md >= 0.5 * prevMd);
            // Early acceptance (one or two live ports, undamped). The next Newton correction is bounded by
            //   na = 1: |dx_next| <= zmax |rho| / (1 + d W);   na = 2: |dx_next| <= (zmax0 + zmax1) 2 ||M^-1|| max|rho|
            // (factor 2: M at the new point vs this one), with the second-order residual of each port
            //   exponential: |rho| <= 1/2 d inv e^(max(0, dx)) du^2;   inductor: |rho| <= 1/2 |d2i/dlam2|max (T/2)^2 du^2
            // (du = this iteration's port step from its linearisation point). Below tol/10, the reference's next
            // iteration would move every node by less than 1e-10 V and stop: accept now.
            if (! done && scale == 1.0 && (na == 1 || na == 2)) {
                double rho = 0.0; bool ok = true;
                for (int k = 0; k < na && ok; ++k) {
                    const int m = act[k];
                    const FastPort& p = fPort[m];
                    const double du = (xx[p.pi] - xx[p.ni]) - uk[k];
                    double rk;
                    if (p.kind == 4) {
                        const Ind& l = ind[p.dev];
                        const double h = 0.5 * Teff;
                        const double lam = std::fabs(l.lam + h * (uk[k] + l.vPrev)) + h * std::fabs(du);
                        rk = 0.5 * 6.0 * lam * fIL0[p.dev] * fILs[p.dev] * fILs[p.dev] * h * h * du * du;
                    } else {
                        const double dxv = du * p.inv;
                        if (! (dxv < 0.5 && dxv > -0.5)) { ok = false; break; }
                        const double grow = dxv > 0.0 ? 1.0 + dxv + dxv * dxv : 1.0;
                        rk = 0.5 * d[k] * p.inv * grow * du * du;
                    }
                    rho = rk > rho ? rk : rho;
                }
                if (ok) {
                    double bound;
                    if (na == 1) bound = fW[act[0]][act[0]] >= 0.0 ? fZmax[act[0]] * rho : 1e300;
                    else bound = (fZmax[act[0]] + fZmax[act[1]]) * 2.0 * mInvNorm * rho;
                    if (bound < 0.1 * tol) done = true;
                }
            }
            if (done) {
                for (int i = 0; i < N; ++i) { v[i] = vx[i]; x[i] = xx[i]; }
                if (fPredict) for (int k = 0; k < na; ++k) { const int m = act[k]; fHist[m][2] = fHist[m][1]; fHist[m][1] = fHist[m][0]; fHist[m][0] = xx[fPort[m].pi] - xx[fPort[m].ni]; }
                if (fPredict && fHistN < 3) ++fHistN;
                for (int k = 0; k < na; ++k) fLinC[act[k]] = c[k];
                for (int k = 0; k < nf; ++k) fLinC[frz[k]] = -fPort[frz[k]].a;
                fLinOk = true;
                lastIterations = it + 1;
                return true;
            }
            prevMd = md;
        }
        for (int i = 0; i < N; ++i) { v[i] = vx[i]; x[i] = xx[i]; }
        lastIterations = maxIter;
        return false;
    }

    // All ports live (a frozen junction left its region during the step): the reduced Newton without folding, from
    // the step's start (v unchanged so far: fastNewton works on a copy).
    bool fastNewtonAll(int maxIter, double tol, const double (&xl)[N])
    {
        double ul[K1];
        for (int m = 0; m < KMc; ++m) ul[m] = voltOf(fPort[m].pos, xl) - voltOf(fPort[m].neg, xl);
        double prevMd = 1e300;
        for (int it = 0; it < maxIter; ++it) {
            double f[K1], d[K1], uk[K1], M[K1][K1], r[K1], c[K1];
            for (int m = 0; m < KMc; ++m) {
                uk[m] = volt(fPort[m].pos) - volt(fPort[m].neg);
                portEvalFast(m, uk[m], f[m], d[m]);
            }
            for (int a = 0; a < KMc; ++a) {
                for (int m = 0; m < KMc; ++m) M[a][m] = d[a] * fW[a][m];
                M[a][a] += 1.0;
                r[a] = f[a] + d[a] * (ul[a] - uk[a]);
            }
            if (! solveSmallN(M, r, c, KMc)) { lastIterations = it + 1; return false; }
            for (int i = 0; i < N; ++i) x[i] = xl[i];
            for (int m = 0; m < KMc; ++m) { const double* z = fZT[m]; const double cm = c[m]; for (int i = 0; i < N; ++i) x[i] -= z[i] * cm; }
            double js = 0.0;
            for (int m = 0; m < KMc; ++m) {
                if (fPort[m].kind == 4) continue;
                const double u1 = voltX(fPort[m].pos) - voltX(fPort[m].neg);
                if (freezable(m, uk[m]) && freezable(m, u1)) continue;
                const double dj = std::fabs(u1 - uk[m]);
                if (dj > js) js = dj;
            }
            const double scale = js > kMaxJunctionStep ? kMaxJunctionStep / js : 1.0;
            double md = 0.0;
            for (int i = 0; i < N; ++i) {
                const double dd = (x[i] - v[i]) * scale;
                v[i] += dd;
                if (std::fabs(dd) > md) md = std::fabs(dd);
            }
            const bool done = (md < tol && scale == 1.0) || (scale == 1.0 && md < 100.0 * tol && md >= 0.5 * prevMd);
            if (done) {
                for (int m = 0; m < KMc; ++m) fLinC[m] = c[m];
                fLinOk = true;
                lastIterations = it + 1;
                return true;
            }
            prevMd = md;
        }
        lastIterations = maxIter;
        return false;
    }
    double voltOf(int n, const double* xs) const { return n >= 0 ? xs[n] : (n == kGnd ? 0.0 : ext[-2 - n]); }

    template <int K>
    static bool solveSmallN(double (&M)[K][K], double (&r)[K], double (&c)[K], int n)
    {
        for (int k = 0; k < n; ++k) {
            int p = k; double m = std::fabs(M[k][k]);
            for (int i = k + 1; i < n; ++i) { const double a = std::fabs(M[i][k]); if (a > m) { m = a; p = i; } }
            if (m < 1e-300) return false;
            if (p != k) {
                for (int j = 0; j < n; ++j) { const double t = M[k][j]; M[k][j] = M[p][j]; M[p][j] = t; }
                const double t = r[k]; r[k] = r[p]; r[p] = t;
            }
            const double inv = 1.0 / M[k][k];
            for (int i = k + 1; i < n; ++i) {
                const double f = M[i][k] * inv;
                if (f == 0.0) continue;
                for (int j = k + 1; j < n; ++j) M[i][j] -= f * M[k][j];
                r[i] -= f * r[k];
            }
        }
        for (int i = n - 1; i >= 0; --i) {
            double sm = r[i];
            for (int j = i + 1; j < n; ++j) sm -= M[i][j] * c[j];
            c[i] = sm / M[i][i];
        }
        return true;
    }

    // device currents at the accepted solution from the converged step's linearisation (exact to round-off: the last
    // update is below ~100 nV, so the neglected second-order term is < 1e-11 of the junction current)
    void devicesFromLin()
    {
        for (int m = 0; m < fK; ++m) {
            const FastPort& p = fPort[m];
            switch (p.kind) {
                case 0: { Bjt& q = bjt[p.dev]; const double F = fLinC[m], R = fLinC[m + 1]; q.Ic = (F - R) - R * fIbr[p.dev]; q.Ib = F * fIbf[p.dev] + R * fIbr[p.dev]; break; }
                case 2: dio[p.dev].I = fLinC[m]; break;
                case 3: zen[p.dev].I = fLinC[m]; break;
                default: break;
            }
        }
    }

    // commit for the fast path (same updates as commit(); extended-vector addressing, cached reciprocals)
    void commitFast()
    {
        double vx[NE];
        for (int i = 0; i < N; ++i) vx[i] = v[i];
        vx[N] = 0.0;
        for (int k = 0; k < NX; ++k) vx[N + 1 + k] = ext[k];
        for (int i = 0; i < nCap; ++i) {
            Cap& c = cap[i];
            const double vab = vx[fCapA[i]] - vx[fCapB[i]];
            c.iPrev = fGcap[i] * vab - c.J;
            c.vPrev = vab;
        }
        for (int i = 0; i < nInd; ++i) {
            Ind& l = ind[i];
            const double vab = volt(l.a) - volt(l.b);
            l.lam += 0.5 * Teff * (vab + l.vPrev);
            double iL, d;
            indEval(i, l.lam, iL, d);
            l.iPrev = iL;
            l.vPrev = vab;
        }
        if (fLinOk) { devicesFromLin(); fLinOk = false; }
        else evalDevices();
    }

    // DC operating point from the current v[] as the initial guess; then initialises every companion state.
    bool solveDC()
    {
        bool ok = newton(true, 400, 1e-10);
        if (! ok) {
            // gmin stepping: a conductance from every node to ground, reduced decade by decade
            double save[N];
            for (int i = 0; i < N; ++i) save[i] = v[i];
            ok = true;
            for (double g = 1e-2; g >= 1e-13 && ok; g *= 0.1) {
                for (int it = 0; it < 400; ++it) {
                    assemble(true);
                    for (int i = 0; i < N; ++i) A[i][i] += g;
                    if (! solveLinear()) { ok = false; break; }
                    const double js = junctionStep();
                    const double scale = js > kMaxJunctionStep ? kMaxJunctionStep / js : 1.0;
                    double md = 0.0;
                    for (int i = 0; i < N; ++i) { const double d = (x[i] - v[i]) * scale; v[i] += d; md = std::fabs(d) > md ? std::fabs(d) : md; }
                    if (md < 1e-10 && scale == 1.0) break;
                }
            }
            if (ok) ok = newton(true, 400, 1e-10);
            if (! ok) for (int i = 0; i < N; ++i) v[i] = save[i];
        }
        for (int i = 0; i < nCap; ++i) { cap[i].vPrev = volt(cap[i].a) - volt(cap[i].b); cap[i].iPrev = 0.0; }
        for (int i = 0; i < nInd; ++i) {
            Ind& l = ind[i];
            const double iL = (volt(l.a) - volt(l.b)) * 1.0e3;
            // invert the curve: lambda with i(lambda) = iL
            double lam = iL * l.L0;
            for (int k = 0; k < 40; ++k) { double ii, d; indCurve(l, lam, ii, d); lam -= (ii - iL) / d; }
            l.lam = lam; l.iPrev = iL; l.vPrev = 0.0;
        }
        evalDevices();
        return ok;
    }

    // Current drawn from the rail node (ext[0]) by every element connected to it, after commit().
    double railCurrent() const
    {
        double I = 0.0;
        const double Vr = ext[0];
        if (fastValid && ! fastDirty && fNPend == 0) {
            for (int k = 0; k < fNRailRes; ++k) {
                const int o = fRailResOther[k];
                const double vo = o < N ? v[o] : (o == N ? 0.0 : ext[o - N - 1]);
                I += (Vr - vo) * fRailInvR[k];
            }
        } else {
            for (int i = 0; i < nRes; ++i) {
                if (res[i].a == kRail) I += (Vr - volt(res[i].b)) / res[i].R;
                else if (res[i].b == kRail) I += (Vr - volt(res[i].a)) / res[i].R;
            }
        }
        for (int i = 0; i < nCap; ++i) { if (cap[i].a == kRail) I += cap[i].iPrev; else if (cap[i].b == kRail) I -= cap[i].iPrev; }
        for (int i = 0; i < nInd; ++i) { if (ind[i].a == kRail) I += ind[i].iPrev; else if (ind[i].b == kRail) I -= ind[i].iPrev; }
        for (int i = 0; i < nBjt; ++i) {
            if (bjt[i].c == kRail) I += bjt[i].Ic;
            if (bjt[i].b == kRail) I += bjt[i].Ib;
            if (bjt[i].e == kRail) I -= bjt[i].Ic + bjt[i].Ib;
        }
        for (int i = 0; i < nSrc; ++i) if (src[i].from == kRail) I += src[i].I;
        return I;
    }

    // ---- small-signal analysis at the present operating point (v[], device states) --------------------------------
    // H(s) = voltage at node `outN` per ampere injected into node `in`, with every known node at AC ground (optionally an
    // extra admittance `shunt` from `shuntNode` to ground). Capacitors
    // admit sC, inductors 1/(s L_inc) (incremental inductance at the present flux), devices their present conductances.
    std::complex<double> transfer(std::complex<double> sv, int in, int outN, int shuntNode = -1,
                                  std::complex<double> shunt = std::complex<double>(0.0, 0.0)) const
    {
        using cd = std::complex<double>;
        cd Y[N][N]; cd b[N]; cd xs[N];
        for (int i = 0; i < N; ++i) { b[i] = 0.0; for (int j = 0; j < N; ++j) Y[i][j] = 0.0; Y[i][i] = kGmin; }
        auto g2 = [&](int a, int c, cd g) {
            if (a >= 0) { Y[a][a] += g; if (c >= 0) Y[a][c] -= g; }
            if (c >= 0) { Y[c][c] += g; if (a >= 0) Y[c][a] -= g; }
        };
        auto dev = [&](int p, int q, double g) { if (p >= 0 && q >= 0) Y[p][q] += g; };
        for (int i = 0; i < nRes; ++i) g2(res[i].a, res[i].b, 1.0 / res[i].R);
        for (int i = 0; i < nCap; ++i) g2(cap[i].a, cap[i].b, sv * cap[i].C);
        for (int i = 0; i < nInd; ++i) {
            double ii, didl;
            indCurve(ind[i], ind[i].lam, ii, didl);
            g2(ind[i].a, ind[i].b, didl / sv);
        }
        for (int i = 0; i < nBjt; ++i) {
            const Bjt& q = bjt[i];
            double dF, dR;
            limExp((volt(q.b) - volt(q.e)) / kVt, dF);
            limExp((volt(q.b) - volt(q.c)) / kVt, dR);
            const double gF = q.Is / kVt * dF, gR = q.Is / kVt * dR;
            const int nd[3] = { q.c, q.b, q.e };
            const double dc_[3] = { gR + gR / q.br, gF - gR - gR / q.br, -gF };
            const double db_[3] = { -gR / q.br, gF / q.bf + gR / q.br, -gF / q.bf };
            for (int k = 0; k < 3; ++k) {
                dev(q.c, nd[k], dc_[k]);
                dev(q.b, nd[k], db_[k]);
                dev(q.e, nd[k], -(dc_[k] + db_[k]));
            }
        }
        for (int i = 0; i < nDio; ++i) {
            double d; limExp((volt(dio[i].a) - volt(dio[i].k)) / dio[i].nVt, d);
            g2(dio[i].a, dio[i].k, dio[i].Is / dio[i].nVt * d);
        }
        for (int i = 0; i < nZen; ++i) {
            double d; limExp((volt(zen[i].a) - volt(zen[i].k) - zen[i].Vz) / zen[i].nVz, d);
            g2(zen[i].a, zen[i].k, zen[i].I0 / zen[i].nVz * d);
        }
        if (shuntNode >= 0) Y[shuntNode][shuntNode] += shunt;     // extra admittance to ground (e.g. a branch correction)
        if (in >= 0) b[in] = 1.0;
        for (int k = 0; k < N; ++k) {
            int pv = k; double m = std::abs(Y[k][k]);
            for (int i = k + 1; i < N; ++i) if (std::abs(Y[i][k]) > m) { m = std::abs(Y[i][k]); pv = i; }
            if (m < 1e-300) return cd(0.0, 0.0);
            if (pv != k) { for (int j = 0; j < N; ++j) std::swap(Y[k][j], Y[pv][j]); std::swap(b[k], b[pv]); }
            for (int i = k + 1; i < N; ++i) {
                const cd f = Y[i][k] / Y[k][k];
                if (f == cd(0.0, 0.0)) continue;
                for (int j = k + 1; j < N; ++j) Y[i][j] -= f * Y[k][j];
                b[i] -= f * b[k];
            }
        }
        for (int i = N - 1; i >= 0; --i) {
            cd acc = b[i];
            for (int j = i + 1; j < N; ++j) acc -= Y[i][j] * xs[j];
            xs[i] = acc / Y[i][i];
        }
        return outN >= 0 ? xs[outN] : cd(0.0, 0.0);
    }

    // The pole of H(s) nearest to the start value: secant iteration on 1/H(s) in the complex plane. Returns false when it
    // does not converge. A pole with positive real part is an unstable (self-oscillating) operating point.
    bool findPole(std::complex<double> s0, int in, int outN, std::complex<double>& pole) const
    {
        using cd = std::complex<double>;
        cd sa = s0, sb = s0 * cd(1.02, 0.0) + cd(-0.05 * std::abs(s0), 0.0);
        cd ga = 1.0 / transfer(sa, in, outN), gb = 1.0 / transfer(sb, in, outN);
        for (int it = 0; it < 60; ++it) {
            const cd den = gb - ga;
            if (std::abs(den) < 1e-300) break;
            cd sn = sb - gb * (sb - sa) / den;
            const double step = std::abs(sn - sb), lim = 0.3 * std::abs(sb) + 1.0;
            if (step > lim) sn = sb + (sn - sb) * (lim / step);
            sa = sb; ga = gb; sb = sn;
            gb = 1.0 / transfer(sb, in, outN);
            if (std::abs(sb - sa) < 1e-9 * std::abs(sb) + 1e-9) { pole = sb; return true; }
        }
        pole = sb;
        return false;
    }

    // Copy the full dynamic state (node voltages and companion histories) from another instance of the same topology.
    void copyStateFrom(const Circuit& o)
    {
        for (int i = 0; i < N; ++i) v[i] = o.v[i];
        for (int i = 0; i < nCap && i < o.nCap; ++i) { cap[i].vPrev = o.cap[i].vPrev; cap[i].iPrev = o.cap[i].iPrev; }
        for (int i = 0; i < nInd && i < o.nInd; ++i) { ind[i].lam = o.ind[i].lam; ind[i].vPrev = o.ind[i].vPrev; ind[i].iPrev = o.ind[i].iPrev; }
        evalDevices();
    }
};

// ---------------------------------------------------------------------------------------------------------------------
// Linear shadow of a circuit (fix round: direct-out isolation). The circuit linearised at a stored operating point
// (devices -> their small-signal conductances there, inductors -> incremental inductance, independent sources off),
// integrated with the same trapezoidal companions and the same T_eff, driven only by the AC parts of TWO external nodes
// (the summing node S and the rail). By superposition the circuit's response = its response with those nodes held at
// their operating-point voltages + the shadow's response, so `node(k)` is what S and the rail's movement put into node k
// and can be subtracted. Exact for the linear part of the circuit (a quiet voice's passive output network); rebuilt when
// the circuit's resistors or time step change.
template <int N>
struct Shadow {
    static constexpr int MR = 32, MC = 16, ML = 4;      // capacities (>= any circuit of this engine)
    struct C2 { int a = kGnd, b = kGnd; double g = 0.0, vPrev = 0.0, iPrev = 0.0; };
    struct L2 { int a = kGnd, b = kGnd; double g = 0.0, vPrev = 0.0, iPrev = 0.0; };
    struct R2 { int a = kGnd, b = kGnd; double g = 0.0; };
    double Ai[N][N] = {};
    C2 caps[MC]; int nc = 0;
    L2 inds[ML]; int nl = 0;
    R2 drv[MR]; int nd = 0;             // resistors with one end on a driven node
    double v[N] = {};
    double x0 = 0.0, x1 = 0.0;          // driven nodes' AC voltages (present step)
    int drive0 = kGnd, drive1 = kGnd;
    double teff = 0.0;
    double resKey[MR] = {}; int nResKey = 0;
    bool valid = false;

    double volt(int n) const { return n >= 0 ? v[n] : (n == drive0 ? x0 : (n == drive1 ? x1 : 0.0)); }
    bool driven(int n) const { return n < 0 && (n == drive0 || n == drive1); }

    // Does the circuit's resistor set or time step differ from what the shadow was built for?
    template <class C>
    bool stale(const C& c) const
    {
        if (! valid || c.Teff != teff || c.nRes != nResKey || c.nRes > MR || c.nCap > MC || c.nInd > ML) return true;
        for (int i = 0; i < c.nRes; ++i) if (c.res[i].R != resKey[i]) return true;
        return false;
    }

    // op: the circuit at its operating point (devices linearised there); live: the circuit whose resistor values and
    // time step are in force. Keeps the companion states (a rebuild during a trim gesture does not restart the shadow).
    template <class C>
    void build(const C& op, const C& live, int driveA, int driveB)
    {
        if (live.nRes > MR || op.nCap > MC || op.nInd > ML) { valid = false; return; }
        drive0 = driveA; drive1 = driveB;
        teff = live.Teff;
        nResKey = live.nRes;
        for (int i = 0; i < live.nRes; ++i) resKey[i] = live.res[i].R;
        double A[N][N];
        for (int i = 0; i < N; ++i) { for (int j = 0; j < N; ++j) A[i][j] = 0.0; A[i][i] = kGmin; }
        auto g2 = [&](int a, int b, double g) {
            if (a >= 0) { A[a][a] += g; if (b >= 0) A[a][b] -= g; }
            if (b >= 0) { A[b][b] += g; if (a >= 0) A[b][a] -= g; }
        };
        nd = 0;
        for (int i = 0; i < live.nRes; ++i) {
            const Res& r = live.res[i];
            g2(r.a, r.b, 1.0 / r.R);
            if ((driven(r.a) && r.b >= 0) || (driven(r.b) && r.a >= 0)) { drv[nd].a = r.a; drv[nd].b = r.b; drv[nd].g = 1.0 / r.R; ++nd; }
        }
        const int oldNc = nc, oldNl = nl;
        nc = 0;
        for (int i = 0; i < op.nCap; ++i) {
            C2& k = caps[nc];
            const bool keep = nc < oldNc && k.a == op.cap[i].a && k.b == op.cap[i].b;
            k.a = op.cap[i].a; k.b = op.cap[i].b; k.g = 2.0 * op.cap[i].C / teff;
            if (! keep) { k.vPrev = 0.0; k.iPrev = 0.0; }
            g2(k.a, k.b, k.g);
            ++nc;
        }
        nl = 0;
        for (int i = 0; i < op.nInd; ++i) {
            double ii, didl;
            op.indCurve(op.ind[i], op.ind[i].lam, ii, didl);
            L2& k = inds[nl];
            const bool keep = nl < oldNl && k.a == op.ind[i].a && k.b == op.ind[i].b;
            k.a = op.ind[i].a; k.b = op.ind[i].b; k.g = didl * 0.5 * teff;
            if (! keep) { k.vPrev = 0.0; k.iPrev = 0.0; }
            g2(k.a, k.b, k.g);
            ++nl;
        }
        auto dev = [&](int p, int q, double g) { if (p >= 0 && q >= 0) A[p][q] += g; };
        for (int i = 0; i < op.nBjt; ++i) {
            const Bjt& q = op.bjt[i];
            double dF, dR;
            limExp((op.volt(q.b) - op.volt(q.e)) / kVt, dF);
            limExp((op.volt(q.b) - op.volt(q.c)) / kVt, dR);
            const double gF = q.Is / kVt * dF, gR = q.Is / kVt * dR;
            const int ndn[3] = { q.c, q.b, q.e };
            const double dc_[3] = { gR + gR / q.br, gF - gR - gR / q.br, -gF };
            const double db_[3] = { -gR / q.br, gF / q.bf + gR / q.br, -gF / q.bf };
            for (int k = 0; k < 3; ++k) { dev(q.c, ndn[k], dc_[k]); dev(q.b, ndn[k], db_[k]); dev(q.e, ndn[k], -(dc_[k] + db_[k])); }
        }
        for (int i = 0; i < op.nDio; ++i) {
            double d; limExp((op.volt(op.dio[i].a) - op.volt(op.dio[i].k)) / op.dio[i].nVt, d);
            g2(op.dio[i].a, op.dio[i].k, op.dio[i].Is / op.dio[i].nVt * d);
        }
        for (int i = 0; i < op.nZen; ++i) {
            double d; limExp((op.volt(op.zen[i].a) - op.volt(op.zen[i].k) - op.zen[i].Vz) / op.zen[i].nVz, d);
            g2(op.zen[i].a, op.zen[i].k, op.zen[i].I0 / op.zen[i].nVz * d);
        }
        // Gauss-Jordan inverse with partial pivoting
        double B[N][N];
        for (int i = 0; i < N; ++i) for (int j = 0; j < N; ++j) B[i][j] = i == j ? 1.0 : 0.0;
        for (int k = 0; k < N; ++k) {
            int pv = k; double m = std::fabs(A[k][k]);
            for (int i = k + 1; i < N; ++i) if (std::fabs(A[i][k]) > m) { m = std::fabs(A[i][k]); pv = i; }
            if (m < 1e-300) { valid = false; return; }
            if (pv != k) for (int j = 0; j < N; ++j) { std::swap(A[k][j], A[pv][j]); std::swap(B[k][j], B[pv][j]); }
            const double inv = 1.0 / A[k][k];
            for (int j = 0; j < N; ++j) { A[k][j] *= inv; B[k][j] *= inv; }
            for (int i = 0; i < N; ++i) {
                if (i == k || A[i][k] == 0.0) continue;
                const double f = A[i][k];
                for (int j = 0; j < N; ++j) { A[i][j] -= f * A[k][j]; B[i][j] -= f * B[k][j]; }
            }
        }
        for (int i = 0; i < N; ++i) for (int j = 0; j < N; ++j) Ai[i][j] = B[i][j];
        // CPU pass: column-major inverse, responses to unit drives, extended-vector indices (stepFast)
        for (int i = 0; i < N; ++i) for (int j = 0; j < N; ++j) AiT[j][i] = B[i][j];
        double u0[N] = {}, u1[N] = {};
        auto unit = [&](int drivenEnd, int other, double g) { if (other >= 0) { if (drivenEnd == drive0) u0[other] += g; else if (drivenEnd == drive1) u1[other] += g; } };
        for (int i = 0; i < nd; ++i) { if (drv[i].a >= 0) unit(drv[i].b, drv[i].a, drv[i].g); else unit(drv[i].a, drv[i].b, drv[i].g); }
        for (int i = 0; i < nc; ++i) { if (driven(caps[i].a)) unit(caps[i].a, caps[i].b, caps[i].g); if (driven(caps[i].b)) unit(caps[i].b, caps[i].a, caps[i].g); }
        for (int i = 0; i < nl; ++i) { if (driven(inds[i].a)) unit(inds[i].a, inds[i].b, inds[i].g); if (driven(inds[i].b)) unit(inds[i].b, inds[i].a, inds[i].g); }
        for (int i = 0; i < N; ++i) { double s0 = 0.0, s1 = 0.0; for (int j = 0; j < N; ++j) { s0 += Ai[i][j] * u0[j]; s1 += Ai[i][j] * u1[j]; } D0[i] = s0; D1[i] = s1; }
        auto ex = [&](int n) { return n >= 0 ? n : (n == drive0 ? N + 1 : (n == drive1 ? N + 2 : N)); };
        for (int i = 0; i < nc; ++i) { ca[i] = ex(caps[i].a); cb[i] = ex(caps[i].b); }
        for (int i = 0; i < nl; ++i) { la[i] = ex(inds[i].a); lb[i] = ex(inds[i].b); }
        valid = true;
    }

    // CPU pass: the same step as step(): v = Ai (history currents) + Ai (drive terms), with the drive terms
    // precomputed as responses to unit drives (D0, D1) and the history terms applied column by column (round-off only).
    double AiT[N][N] = {}, D0[N] = {}, D1[N] = {};
    int ca[MC] = {}, cb[MC] = {}, la[ML] = {}, lb[ML] = {};
    void stepFast(double a, double b)
    {
        if (! valid) return;
        x0 = a; x1 = b;
        double vn[N];
        for (int i = 0; i < N; ++i) vn[i] = D0[i] * a + D1[i] * b;
        double Jc[MC], Jl[ML];
        for (int i = 0; i < nc; ++i) {
            const C2& c = caps[i];
            const double J = c.g * c.vPrev + c.iPrev;
            Jc[i] = J;
            if (ca[i] < N) { const double* col = AiT[ca[i]]; for (int k = 0; k < N; ++k) vn[k] += col[k] * J; }
            if (cb[i] < N) { const double* col = AiT[cb[i]]; for (int k = 0; k < N; ++k) vn[k] -= col[k] * J; }
        }
        for (int i = 0; i < nl; ++i) {
            const L2& l = inds[i];
            const double J = l.iPrev + l.g * l.vPrev;
            Jl[i] = J;
            if (la[i] < N) { const double* col = AiT[la[i]]; for (int k = 0; k < N; ++k) vn[k] -= col[k] * J; }
            if (lb[i] < N) { const double* col = AiT[lb[i]]; for (int k = 0; k < N; ++k) vn[k] += col[k] * J; }
        }
        double e[N + 3];
        for (int i = 0; i < N; ++i) { v[i] = vn[i]; e[i] = vn[i]; }
        e[N] = 0.0; e[N + 1] = a; e[N + 2] = b;
        for (int i = 0; i < nc; ++i) {
            C2& c = caps[i];
            const double vab = e[ca[i]] - e[cb[i]];
            c.iPrev = c.g * vab - Jc[i];
            c.vPrev = vab;
        }
        for (int i = 0; i < nl; ++i) {
            L2& l = inds[i];
            const double vab = e[la[i]] - e[lb[i]];
            l.iPrev = l.g * vab + Jl[i];
            l.vPrev = vab;
        }
    }

    // one step with the driven nodes at AC voltages a (drive 0) and b (drive 1), same instant as the circuit's step
    void step(double a, double b)
    {
        if (! valid) return;
        x0 = a; x1 = b;
        double rhs[N] = {};
        for (int i = 0; i < nd; ++i) {
            const R2& r = drv[i];
            if (r.a >= 0) rhs[r.a] += r.g * volt(r.b); else rhs[r.b] += r.g * volt(r.a);
        }
        for (int i = 0; i < nc; ++i) {
            C2& c = caps[i];
            const double J = c.g * c.vPrev + c.iPrev;
            if (c.a >= 0) rhs[c.a] += J;
            if (c.b >= 0) rhs[c.b] -= J;
            if (driven(c.a) && c.b >= 0) rhs[c.b] += c.g * volt(c.a);
            if (driven(c.b) && c.a >= 0) rhs[c.a] += c.g * volt(c.b);
            c.iPrev = J;                    // temporarily holds J (finished in the commit below)
        }
        for (int i = 0; i < nl; ++i) {
            L2& l = inds[i];
            const double J = l.iPrev + l.g * l.vPrev;
            if (l.a >= 0) rhs[l.a] -= J;
            if (l.b >= 0) rhs[l.b] += J;
            if (driven(l.a) && l.b >= 0) rhs[l.b] += l.g * volt(l.a);
            if (driven(l.b) && l.a >= 0) rhs[l.a] += l.g * volt(l.b);
            l.iPrev = J;
        }
        double nv[N];
        for (int i = 0; i < N; ++i) { double acc = 0.0; for (int j = 0; j < N; ++j) acc += Ai[i][j] * rhs[j]; nv[i] = acc; }
        for (int i = 0; i < N; ++i) v[i] = nv[i];
        for (int i = 0; i < nc; ++i) {
            C2& c = caps[i];
            const double vab = volt(c.a) - volt(c.b);
            c.iPrev = c.g * vab - c.iPrev;
            c.vPrev = vab;
        }
        for (int i = 0; i < nl; ++i) {
            L2& l = inds[i];
            const double vab = volt(l.a) - volt(l.b);
            l.iPrev = l.g * vab + l.iPrev;
            l.vPrev = vab;
        }
    }
    void clear()
    {
        for (int i = 0; i < N; ++i) v[i] = 0.0;
        for (int i = 0; i < nc; ++i) { caps[i].vPrev = 0.0; caps[i].iPrev = 0.0; }
        for (int i = 0; i < nl; ++i) { inds[i].vPrev = 0.0; inds[i].iPrev = 0.0; }
        x0 = x1 = 0.0;
    }
    double node(int k) const { return k >= 0 ? v[k] : 0.0; }
};

// ---- CPU pass, review pass 2: a resting circuit's small-signal model ---------------------------------------------------
// A circuit at rest (no trigger, controls still, every junction within a few hundred nV of its DC operating point) moves
// only by its inputs' small deviations (the audio rail, the summing node S, the noise at a gate's emitter) and by the
// decay of what is left of its last transient. To first order that motion is the circuit linearised at its operating
// point: the same nodes, the same trapezoidal companions, the devices' Jacobians at the point. LinRest steps exactly that
// (deviations from the point; same companion recursion as the circuit's) and gives the state back to the circuit
// (writeBack) when the circuit wakes, so the circuit resumes where its linearisation is.
// The neglected term: a junction's current error is Is e^(x_op) (e^dx - 1 - dx), dx = du / nVt, the inductor's the
// cubic term of its flux curve. Every step checks each port against the deviation at which that error reaches errI
// (portOk): the circuit wakes before it is reached. Resistors, capacitors and the drives are exact at any amplitude.
#ifndef RM_LINREST_FAIL
#define RM_LINREST_FAIL(n, k, d, lim)
#endif
template <int N, int KD = 3>
struct LinRest {
    static constexpr int MC = 16, ML = 4, MP = 8;
    struct C2 { int a = kGnd, b = kGnd; double g = 0.0, vPrev = 0.0, iPrev = 0.0; };
    struct L2 { int a = kGnd, b = kGnd; double g = 0.0, vPrev = 0.0, iPrev = 0.0, didl = 1.0; };
    struct Port { int p = N, q = N; double lim = 0.0, scale = 1.0; };   // extended node indices; |dv| * scale <= lim
    double AiT[N][N] = {};
    double D[KD][N] = {};
    double DI[N] = {};                                       // node response to a unit deviation of the driven current source
    int srcIdx = -1; double srcOp = 0.0;
    C2 caps[MC]; int nc = 0;
    L2 inds[ML]; int nl = 0;
    Port port[MP]; int np = 0;
    int ca[MC] = {}, cb[MC] = {}, la[ML] = {}, lb[ML] = {};
    int drive[KD] = {}; int nDrive = 0;
    double v[N] = {};                                        // node deviations from the operating point
    double e[N + 1 + KD] = {};                               // extended deviations of the last step (nodes, 0, drives)
    double vOp[N] = {}, capOp[MC] = {}, indIOp[ML] = {}, indLamOp[ML] = {}, extOp[KD] = {};
    // rail current: I = railOp + sum railW[k] e[railI[k]] + the deviations of the rail capacitors' and inductors' currents
    double railOp = 0.0, railW[N + 1 + KD] = {}; int railI[N + 1 + KD] = {}, nRailW = 0;
    int railCap[MC] = {}, nRailCap = 0, railInd[ML] = {}, nRailInd = 0; double railCapSign[MC] = {}, railIndSign[ML] = {};
    bool valid = false;

    int ex(int n) const
    {
        if (n >= 0) return n;
        for (int k = 0; k < nDrive; ++k) if (n == drive[k]) return N + 1 + k;
        return N;                                            // ground, or a known node that does not move (no drive)
    }
    double nodeAbs(int n) const { return vOp[n] + v[n]; }
    static double junctionLimit(double c, double errI)       // |dx| with c (e^dx - 1 - dx) <= errI for both signs of dx
    {
        if (! (c > 0.0)) return 1e300;
        const double r = errI / c;
        const double a = r <= 1.0 ? 0.75 * std::sqrt(r) : 0.0;   // s <= 0.75: e^s - 1 - s <= (s^2 / 2) e^s < 0.6 r
        const double b = std::log1p(r);                       // e^b - 1 - b = r - log(1 + r) < r
        return a > b ? a : b;
    }

    // op: a copy of the circuit at its DC operating point for the present inputs (solveDC); drv: the driven known nodes;
    // src: the driven current source (the trigger networks' current into the voice), -1: none
    template <class C>
    bool build(const C& op, const int* drv, int nd, int src, double errI)
    {
        valid = false;
        if (op.nCap > MC || op.nInd > ML || nd > KD) return false;
        srcIdx = src; srcOp = src >= 0 ? op.src[src].I : 0.0;
        nDrive = nd;
        for (int k = 0; k < nd; ++k) { drive[k] = drv[k]; extOp[k] = op.volt(drv[k]); }
        double A[N][N], U[KD][N];
        for (int i = 0; i < N; ++i) { for (int j = 0; j < N; ++j) A[i][j] = 0.0; A[i][i] = kGmin; }
        for (int k = 0; k < KD; ++k) for (int i = 0; i < N; ++i) U[k][i] = 0.0;
        auto g2 = [&](int a, int b, double g) {
            if (a >= 0) { A[a][a] += g; if (b >= 0) A[a][b] -= g; }
            if (b >= 0) { A[b][b] += g; if (a >= 0) A[b][a] -= g; }
            const int xa = ex(a), xb = ex(b);
            if (xa > N && b >= 0) U[xa - N - 1][b] += g;
            if (xb > N && a >= 0) U[xb - N - 1][a] += g;
        };
        for (int i = 0; i < op.nRes; ++i) g2(op.res[i].a, op.res[i].b, 1.0 / op.res[i].R);
        nc = 0;
        for (int i = 0; i < op.nCap; ++i) {
            C2& k = caps[nc];
            k.a = op.cap[i].a; k.b = op.cap[i].b; k.g = 2.0 * op.cap[i].C / op.Teff; k.vPrev = 0.0; k.iPrev = 0.0;
            capOp[nc] = op.cap[i].vPrev;
            g2(k.a, k.b, k.g);
            ca[nc] = ex(k.a); cb[nc] = ex(k.b);
            ++nc;
        }
        nl = 0;
        for (int i = 0; i < op.nInd; ++i) {
            double ii, didl;
            op.indCurve(op.ind[i], op.ind[i].lam, ii, didl);
            L2& k = inds[nl];
            k.a = op.ind[i].a; k.b = op.ind[i].b; k.g = didl * 0.5 * op.Teff; k.didl = didl; k.vPrev = 0.0; k.iPrev = 0.0;
            indIOp[nl] = op.ind[i].iPrev; indLamOp[nl] = op.ind[i].lam;
            g2(k.a, k.b, k.g);
            la[nl] = ex(k.a); lb[nl] = ex(k.b);
            ++nl;
        }
        auto dev = [&](int p, int q, double g) {
            if (p < 0) return;
            if (q >= 0) A[p][q] += g;
            else { const int xq = ex(q); if (xq > N) U[xq - N - 1][p] -= g; }
        };
        np = 0;
        bool ok = true;
        auto addPort = [&](int p, int q, double c, double nVt) {
            if (np >= MP) { ok = false; return; }
            port[np].p = ex(p); port[np].q = ex(q); port[np].scale = 1.0 / nVt; port[np].lim = junctionLimit(c, errI); ++np;
        };
        for (int i = 0; i < op.nBjt; ++i) {
            const Bjt& q = op.bjt[i];
            double dF, dR;
            limExp((op.volt(q.b) - op.volt(q.e)) / kVt, dF);
            limExp((op.volt(q.b) - op.volt(q.c)) / kVt, dR);
            const double gF = q.Is / kVt * dF, gR = q.Is / kVt * dR;
            const int ndn[3] = { q.c, q.b, q.e };
            const double dc_[3] = { gR + gR / q.br, gF - gR - gR / q.br, -gF };
            const double db_[3] = { -gR / q.br, gF / q.bf + gR / q.br, -gF / q.bf };
            for (int k = 0; k < 3; ++k) { dev(q.c, ndn[k], dc_[k]); dev(q.b, ndn[k], db_[k]); dev(q.e, ndn[k], -(dc_[k] + db_[k])); }
            // error currents: F term (1 + 1/bf) Is e^x into the emitter, R term (1 + 1/br) Is e^x into the collector
            addPort(q.b, q.e, q.Is * dF * (1.0 + 1.0 / q.bf), kVt);
            addPort(q.b, q.c, q.Is * dR * (1.0 + 1.0 / q.br), kVt);
        }
        for (int i = 0; i < op.nDio; ++i) {
            double d; limExp((op.volt(op.dio[i].a) - op.volt(op.dio[i].k)) / op.dio[i].nVt, d);
            g2(op.dio[i].a, op.dio[i].k, op.dio[i].Is / op.dio[i].nVt * d);
            addPort(op.dio[i].a, op.dio[i].k, op.dio[i].Is * d, op.dio[i].nVt);
        }
        for (int i = 0; i < op.nZen; ++i) {
            double d; limExp((op.volt(op.zen[i].a) - op.volt(op.zen[i].k) - op.zen[i].Vz) / op.zen[i].nVz, d);
            g2(op.zen[i].a, op.zen[i].k, op.zen[i].I0 / op.zen[i].nVz * d);
            addPort(op.zen[i].a, op.zen[i].k, op.zen[i].I0 * d, op.zen[i].nVz);
        }
        for (int i = 0; i < nl && ok; ++i) {
            // saturating inductor i = lam/L0 (1 + (lam/ls)^2): error of the linear step (3 lam0 d^2 + d^3) / (L0 ls^2);
            // guarded on the current deviation d_i = didl d_lam (port on the current: p = q = N, scale = 1)
            const Ind& l = op.ind[i];
            if (np >= MP) { ok = false; break; }
            double lim = 1e300;
            if (l.lamSat > 0.0) {
                const double k3 = 1.0 / (l.L0 * l.lamSat * l.lamSat), l0 = std::fabs(indLamOp[i]);
                const double d2 = l0 > 0.0 ? std::sqrt(errI / (6.0 * k3 * l0)) : 1e300, d3 = std::cbrt(errI / (2.0 * k3));
                lim = (d2 < d3 ? d2 : d3) * inds[i].didl;
            }
            port[np].p = -1 - i; port[np].q = N; port[np].scale = 1.0; port[np].lim = lim; ++np;
        }
        if (! ok) return false;
        // Gauss-Jordan inverse with partial pivoting (as Shadow)
        double B[N][N];
        for (int i = 0; i < N; ++i) for (int j = 0; j < N; ++j) B[i][j] = i == j ? 1.0 : 0.0;
        for (int k = 0; k < N; ++k) {
            int pv = k; double m = std::fabs(A[k][k]);
            for (int i = k + 1; i < N; ++i) if (std::fabs(A[i][k]) > m) { m = std::fabs(A[i][k]); pv = i; }
            if (m < 1e-300) return false;
            if (pv != k) for (int j = 0; j < N; ++j) { std::swap(A[k][j], A[pv][j]); std::swap(B[k][j], B[pv][j]); }
            const double inv = 1.0 / A[k][k];
            for (int j = 0; j < N; ++j) { A[k][j] *= inv; B[k][j] *= inv; }
            for (int i = 0; i < N; ++i) {
                if (i == k || A[i][k] == 0.0) continue;
                const double f = A[i][k];
                for (int j = 0; j < N; ++j) { A[i][j] -= f * A[k][j]; B[i][j] -= f * B[k][j]; }
            }
        }
        for (int i = 0; i < N; ++i) for (int j = 0; j < N; ++j) AiT[j][i] = B[i][j];
        for (int k = 0; k < KD; ++k)
            for (int i = 0; i < N; ++i) { double s = 0.0; for (int j = 0; j < N; ++j) s += B[i][j] * U[k][j]; D[k][i] = s; }
        for (int i = 0; i < N; ++i) {
            double s = 0.0;
            if (src >= 0) { if (op.src[src].into >= 0) s += B[i][op.src[src].into]; if (op.src[src].from >= 0) s -= B[i][op.src[src].from]; }
            DI[i] = s;
        }
        for (int i = 0; i < N; ++i) vOp[i] = op.v[i];
        // rail current (as Circuit::railCurrent): resistors to the rail, rail capacitors / inductors, BJT pins on the rail
        railOp = op.railCurrent();
        double w[N + 1 + KD];
        for (int i = 0; i < N + 1 + KD; ++i) w[i] = 0.0;
        const int xr = ex(kRail);
        for (int i = 0; i < op.nRes; ++i) {
            const Res& r = op.res[i];
            int o = kGnd;
            if (r.a == kRail) o = r.b; else if (r.b == kRail) o = r.a; else continue;
            w[xr] += 1.0 / r.R; w[ex(o)] -= 1.0 / r.R;
        }
        for (int i = 0; i < op.nBjt; ++i) {
            // a BJT pin on the rail: its linearised current (partials as in the stamps above)
            const Bjt& q = op.bjt[i];
            if (q.c != kRail && q.b != kRail && q.e != kRail) continue;
            double dF, dR;
            limExp((op.volt(q.b) - op.volt(q.e)) / kVt, dF);
            limExp((op.volt(q.b) - op.volt(q.c)) / kVt, dR);
            const double gF = q.Is / kVt * dF, gR = q.Is / kVt * dR;
            const int ndn[3] = { q.c, q.b, q.e };
            const double dc_[3] = { gR + gR / q.br, gF - gR - gR / q.br, -gF };
            const double db_[3] = { -gR / q.br, gF / q.bf + gR / q.br, -gF / q.bf };
            for (int k = 0; k < 3; ++k) {
                if (q.c == kRail) w[ex(ndn[k])] += dc_[k];
                if (q.b == kRail) w[ex(ndn[k])] += db_[k];
                if (q.e == kRail) w[ex(ndn[k])] -= dc_[k] + db_[k];
            }
        }
        w[N] = 0.0;
        nRailW = 0;
        for (int i = 0; i < N + 1 + KD; ++i) if (w[i] != 0.0) { railI[nRailW] = i; railW[nRailW] = w[i]; ++nRailW; }
        nRailCap = 0;
        for (int i = 0; i < nc; ++i) {
            if (caps[i].a == kRail) { railCap[nRailCap] = i; railCapSign[nRailCap++] = 1.0; }
            else if (caps[i].b == kRail) { railCap[nRailCap] = i; railCapSign[nRailCap++] = -1.0; }
        }
        nRailInd = 0;
        for (int i = 0; i < nl; ++i) {
            if (inds[i].a == kRail) { railInd[nRailInd] = i; railIndSign[nRailInd++] = 1.0; }
            else if (inds[i].b == kRail) { railInd[nRailInd] = i; railIndSign[nRailInd++] = -1.0; }
        }
        valid = true;
        return true;
    }
    // the deviations of the live circuit from the operating point (the circuit's state of this step)
    template <class C>
    void initFrom(const C& live)
    {
        for (int i = 0; i < N; ++i) { v[i] = live.v[i] - vOp[i]; e[i] = v[i]; }
        e[N] = 0.0;
        for (int k = 0; k < nDrive; ++k) e[N + 1 + k] = live.volt(drive[k]) - extOp[k];
        for (int i = 0; i < nc; ++i) { caps[i].vPrev = live.cap[i].vPrev - capOp[i]; caps[i].iPrev = live.cap[i].iPrev; }
        for (int i = 0; i < nl; ++i) { inds[i].vPrev = live.ind[i].vPrev; inds[i].iPrev = live.ind[i].iPrev - indIOp[i]; }
    }
    // one step with the drives at the deviations du and the source at I (same instant as the circuit's step)
    void step(const double* du, double I)
    {
        double vn[N];
        const double dI = I - srcOp;
        for (int i = 0; i < N; ++i) vn[i] = DI[i] * dI;
        for (int k = 0; k < nDrive; ++k) { const double a = du[k]; const double* d = D[k]; for (int i = 0; i < N; ++i) vn[i] += d[i] * a; }
        double Jc[MC], Jl[ML];
        for (int i = 0; i < nc; ++i) {
            const C2& c = caps[i];
            const double J = c.g * c.vPrev + c.iPrev;
            Jc[i] = J;
            if (ca[i] < N) { const double* col = AiT[ca[i]]; for (int k = 0; k < N; ++k) vn[k] += col[k] * J; }
            if (cb[i] < N) { const double* col = AiT[cb[i]]; for (int k = 0; k < N; ++k) vn[k] -= col[k] * J; }
        }
        for (int i = 0; i < nl; ++i) {
            const L2& l = inds[i];
            const double J = l.iPrev + l.g * l.vPrev;
            Jl[i] = J;
            if (la[i] < N) { const double* col = AiT[la[i]]; for (int k = 0; k < N; ++k) vn[k] -= col[k] * J; }
            if (lb[i] < N) { const double* col = AiT[lb[i]]; for (int k = 0; k < N; ++k) vn[k] += col[k] * J; }
        }
        for (int i = 0; i < N; ++i) { v[i] = vn[i]; e[i] = vn[i]; }
        e[N] = 0.0;
        for (int k = 0; k < nDrive; ++k) e[N + 1 + k] = du[k];
        for (int i = 0; i < nc; ++i) {
            C2& c = caps[i];
            const double vab = e[ca[i]] - e[cb[i]];
            c.iPrev = c.g * vab - Jc[i];
            c.vPrev = vab;
        }
        for (int i = 0; i < nl; ++i) {
            L2& l = inds[i];
            const double vab = e[la[i]] - e[lb[i]];
            l.iPrev = l.g * vab + Jl[i];
            l.vPrev = vab;
        }
    }
    // every port inside its linear range (margin: a fraction of the limit)
    bool portsOk(double margin = 1.0) const
    {
        for (int k = 0; k < np; ++k) {
            const Port& p = port[k];
            const double d = p.p < 0 ? inds[-1 - p.p].iPrev : (e[p.p] - e[p.q]) * p.scale;
            if (! (std::fabs(d) <= p.lim * margin)) { RM_LINREST_FAIL(N, k, d, p.lim * margin); return false; }
        }
        return true;
    }
    double railCurrent() const
    {
        double I = railOp;
        for (int k = 0; k < nRailW; ++k) I += railW[k] * e[railI[k]];
        for (int k = 0; k < nRailCap; ++k) I += railCapSign[k] * caps[railCap[k]].iPrev;
        for (int k = 0; k < nRailInd; ++k) I += railIndSign[k] * inds[railInd[k]].iPrev;
        return I;
    }
    // the state back into the circuit (node voltages, companion states, inductor flux, device currents)
    template <class C>
    void writeBack(C& live) const
    {
        for (int i = 0; i < N; ++i) live.v[i] = vOp[i] + v[i];
        for (int i = 0; i < nc; ++i) { live.cap[i].vPrev = capOp[i] + caps[i].vPrev; live.cap[i].iPrev = caps[i].iPrev; }
        for (int i = 0; i < nl; ++i) {
            Ind& l = live.ind[i];
            l.vPrev = inds[i].vPrev;
            const double iL = indIOp[i] + inds[i].iPrev;
            double lam = indLamOp[i] + inds[i].iPrev / inds[i].didl;
            for (int k = 0; k < 8; ++k) { double ii, d; C::indCurve(l, lam, ii, d); const double st = (ii - iL) / d; lam -= st; if (std::fabs(st) <= 1e-15 * (std::fabs(lam) + 1e-30)) break; }
            l.lam = lam; l.iPrev = iL;
        }
        live.evalDevices();
        live.restResume();
    }
};

} // namespace mna
} // namespace rm
