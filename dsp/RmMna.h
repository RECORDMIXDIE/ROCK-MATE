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

template <int N, int NX = 6, int MR = 24, int MC = 10, int ML = 2, int MQ = 3, int MD = 2, int MZ = 1, int MI = 6>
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
    double junctionStep() const
    {
        double m = 0.0;
        for (int i = 0; i < nBjt; ++i) {
            const Bjt& q = bjt[i];
            const double d1 = std::fabs((voltX(q.b) - voltX(q.e)) - (volt(q.b) - volt(q.e)));
            const double d2 = std::fabs((voltX(q.b) - voltX(q.c)) - (volt(q.b) - volt(q.c)));
            if (d1 > m) m = d1;
            if (d2 > m) m = d2;
        }
        for (int i = 0; i < nDio; ++i) { const double d = std::fabs((voltX(dio[i].a) - voltX(dio[i].k)) - (volt(dio[i].a) - volt(dio[i].k))); if (d > m) m = d; }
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
    bool step()
    {
        const bool ok = newton(false, 60, 1e-9);
        if (! ok) ++nonConverged;
        commit();
        return ok;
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
        for (int i = 0; i < nRes; ++i) {
            if (res[i].a == kRail) I += (Vr - volt(res[i].b)) / res[i].R;
            else if (res[i].b == kRail) I += (Vr - volt(res[i].a)) / res[i].R;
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
        valid = true;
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

} // namespace mna
} // namespace rm
