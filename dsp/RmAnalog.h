// ROCK-MATE — the analog circuits of the reference model, each a small netlist solved by RmMna.h (algo engineer).
// RECORDMIXDIE. Values and grades: RmCircuitValues.h. Tolerances: RmUnit.h. All drawn NPN-equivalent.
//
//   BassDrum     twin-T (C, C, 2C = 4 x 0.22 uF) in the collector->base loop of a CE stage held below oscillation
//   NoiseSource  avalanche junction (NOISE trim sets its current) -> CE amplifier (GAIN trim in the collector load)
//                -> one noise bus feeding both gates through their coupling networks (correlated noise, S10)
//   Gate         HH / SD: trigger current charges an envelope cap that biases a degenerated gate transistor whose base
//                also receives the noise; collector -> RC shaping (HH: 2 x high-pass; SD: high-pass + low-pass)
//   Tom          class-A stage with an LC tank collector load (transformer winding with copper and core loss, soft
//                core saturation); the trigger kicks the base; negative swings are clamped by the transistor itself
//   OutputStage  the shared summing node (every voice through its series resistor; R_sum), coupling cap, CE gain stage
//                with split emitter (unbypassed + bypassed), emitter follower, output coupling, VOLUME pot, jack load
//
// Coupling between circuits (one Gauss-Seidel sweep per internal sample): each voice sees the summing node S of the
// previous sample through its series resistor; the output stage sees every voice output of the present sample. The
// gates see the noise coupling nodes of the present sample; the noise circuit sees the gate bases of the previous
// sample. All coupling resistors are >= 47K against node impedances of a few K, so the lag is negligible.
#pragma once
#include "RmCircuitValues.h"
#include "RmMna.h"
#include "RmUnit.h"
#include <algorithm>
#include <complex>

namespace rm {

using mna::kGnd;
using mna::kRail;
using mna::extNode;

// ---------------------------------------------------------------------------------------------------------------------
struct BassDrum {
    enum { nC, nA, nM, nB, nE, nEB, nO, kN };
    mna::Circuit<kN, 2, 24, 10, 2, 3, 2, 1, 6, 2> ck;   // CPU pass: exact port count (1 BJT)
    int rR1 = 0, rRg = 0, rOut = 0, rLoad = 0, iTrig = 0;
    double pitOhms = cv::kBdPit, lenOhms = cv::kBdLen, volOhms = cv::kBdVol;
    double r1 = cv::kBdR1, rg = cv::kBdRg, rout = cv::kBdRout;
    double calPit = 0.0, calLen = 0.0;   // hidden bench calibration of this unit (ohm added to the R leg / the R/2 leg)
    double rea = cv::kBdRea, calRea = 0.0;  // unbypassed emitter resistor and its bench offset (loop gain)
    int rRea = 0;

    void build(const Unit& u, double trigLoad)
    {
        ck = decltype(ck)();
        const double cb = cv::kBdC * u(P_BD_CBATCH);
        r1 = cv::kBdR1 * u(P_BD_R1); rg = cv::kBdRg * u(P_BD_RG); rout = cv::kBdRout * u(P_BD_ROUT);
        pitOhms = cv::kBdPit * u(P_BD_PIT); lenOhms = cv::kBdLen * u(P_BD_LEN); volOhms = cv::kBdVol * u(P_BD_VOL);
        ck.addRes(kRail, nC, cv::kBdRc * u(P_BD_RC));
        rR1 = ck.addRes(nC, nA, r1 + 0.5 * pitOhms);
        ck.addRes(nA, nB, cv::kBdR2 * u(P_BD_R2));
        ck.addCap(nA, kGnd, cb * u(P_BD_C3A));
        ck.addCap(nA, kGnd, cb * u(P_BD_C3B));
        ck.addCap(nC, nM, cb * u(P_BD_C1));
        ck.addCap(nM, nB, cb * u(P_BD_C2));
        rRg = ck.addRes(nM, kGnd, rg + 0.5 * lenOhms);
        ck.addRes(nB, kGnd, cv::kBdRb * u(P_BD_RB));
        rLoad = ck.addRes(nB, kGnd, trigLoad);
        ck.addBjt(nC, nB, nE, cv::kBdIs, cv::kBdBeta * u(P_BD_BETA), 2.0);
        rea = cv::kBdRea * u(P_BD_REA);
        rRea = ck.addRes(nE, nEB, rea);
        ck.addRes(nEB, kGnd, cv::kBdRed * u(P_BD_RED));
        ck.addCap(nEB, kGnd, cv::kBdCe * u(P_BD_CE));
        ck.addCap(nC, nO, cv::kBdCo);
        rOut = ck.addRes(nO, extNode(1), rout + 0.5 * volOhms);
        iTrig = ck.addSrc(nB, kGnd);
        ck.v[nC] = 4.5; ck.v[nA] = 3.0; ck.v[nM] = 0.0; ck.v[nB] = 1.6; ck.v[nE] = 1.0; ck.v[nEB] = 0.95; ck.v[nO] = 0.0;
        ck.fPredict = true;        // CPU pass: smooth one-port circuit (RmMna.h fastNewton predictor)
    }
    // trim positions 0..1 (clockwise): BDPIT CW = higher pitch (less R in the leg); BDLEN CW = longer (more R in the
    // R/2 leg); BDVOL CW = louder (less series R). The bench calibration adds calPit / calLen (select-on-test offsets) and,
    // on units that would ring into oscillation at the BDLEN end, a resistor lenPar across the BDLEN element.
    double lenPar = 0.0;
    double lenLeg(double len) const
    {
        double r = len * lenOhms;
        if (lenPar > 0.0 && r > 0.0) r = r * lenPar / (r + lenPar);
        return r;
    }
    void setTrims(double pit, double len, double vol)
    {
        const double a = r1 + (1.0 - pit) * pitOhms + calPit, g = rg + lenLeg(len) + calLen;
        ck.setRes(rR1, a > 300.0 ? a : 300.0);
        ck.setRes(rRg, g > 10.0 ? g : 10.0);
        ck.setRes(rOut, rout + (1.0 - vol) * volOhms);
        const double e = rea + calRea;
        ck.setRes(rRea, e > 5.0 ? e : 5.0);
    }
    double seriesR() const { return ck.res[rOut].R; }
    double out() const { return ck.v[nO]; }
    double input() const { return ck.v[nB]; }
    // dominant pole of the loop at the trims (pit, len), the rail V, the present calibration; false if not found.
    // guess: start of the pole search (the previous pole when tracking a parameter change).
    bool pole(double pit, double len, double V, std::complex<double>& p,
              std::complex<double> guess = std::complex<double>(-15.0, 2.0 * 3.14159265358979323846 * 72.0))
    {
        setTrims(pit, len, 0.5);
        ck.ext[0] = V; ck.ext[1] = 0.0;
        ck.src[iTrig].I = 0.0;
        ck.solveDC();
        return ck.findPole(guess, nB, nC, p);
    }
};

// Bench calibration (lead decision, fix round): the factory trims were "set once at the bench". For a unit's parts:
//  1. offsets: select-on-test offsets of the BDPIT leg and the BDLEN leg that put the loop's dominant pole at the default
//     trim positions on the nominal unit's pole (frequency and damping) at the bench rail. 2-D Newton, finite-difference
//     Jacobian on (f - fn)/fn and (sigma - sigma_n)/|sigma_n|, pole search warm-started from the last pole, backtracking.
//  2. ceiling: if the loop would decay slower than kBdBenchT60Max (or oscillate) at the BDLEN end (BDPIT at either end,
//     at the highest audio rail any supply gives), a resistor across the BDLEN element (lenPar) is selected so the worst
//     corner decays with T60 = kBdBenchT60Max, and the offsets are solved again with it in place.
//     The offsets are BDPIT leg + BDLEN leg; where a unit's twin-T cannot reach the nominal damping with those (capacitor
//     mismatch), the bench also selects the unbypassed emitter resistor (loop gain).
// The user's trims then move from the calibrated point. The work is split (offsets; then the ceiling one bisection step at
// a time) so the engine can spread it over audio blocks during a unit swap; every piece is bounded.
constexpr double kBdBenchT60Max = 2.0;     // s: longest decay the bench lets the BDLEN end reach. ASSUMED (lead: bounded)
constexpr double kBdBenchVmax = 8.8;       // V: above the highest audio rail of any supply (adapter 8.71 V)
struct BdCalibration {
    double pit = 0.0, len = 0.0, rea = 0.0, par = 0.0;   // calPit, calLen, calRea, lenPar (ohm)
    bool converged = false;
    double f = 0.0, sigma = 0.0;              // pole at the default trims after calibration (Hz, 1/s)
    double worstSigma = 0.0;                  // worst corner at the BDLEN end (1/s), after the ceiling
    double fn = 0.0, sn = 0.0;                // nominal targets
    std::complex<double> last;                // last pole (search start)
};

// one 2-D Newton solve on two of the three offsets (which = 0: BDPIT leg + BDLEN leg, 1: BDPIT leg + emitter resistor)
inline bool bdBenchSolve(BassDrum& b, double V, BdCalibration& c, int which, double& r0, double& r1)
{
    static const double kPi2 = 2.0 * 3.14159265358979323846;
    std::complex<double> p = c.last;
    double* xs[3] = { &c.pit, &c.len, &c.rea };
    const int ia = 0, ib = which == 0 ? 1 : 2;
    auto set = [&](double a, double bb) { double v[3] = { c.pit, c.len, c.rea }; v[ia] = a; v[ib] = bb; b.calPit = v[0]; b.calLen = v[1]; b.calRea = v[2]; };
    auto resid = [&](double a, double bb, double& q0, double& q1, std::complex<double>& q, std::complex<double> g) {
        set(a, bb);
        if (! b.pole(0.5, 0.5, V, q, g) || q.imag() <= 0.0) return false;
        q0 = (q.imag() / kPi2 - c.fn) / c.fn;
        q1 = (q.real() - c.sn) / std::fabs(c.sn);
        return true;
    };
    double x0 = *xs[ia], x1 = *xs[ib];
    if (! resid(x0, x1, r0, r1, p, p)) return false;
    const double lo0 = 500.0 - b.r1, hi0 = 12e3;
    const double lo1 = which == 0 ? 20.0 - b.rg : 10.0 - b.rea, hi1 = which == 0 ? 1500.0 : 1000.0;
    const double h1 = which == 0 ? 1.0 : 0.5, m1 = which == 0 ? 300.0 : 100.0;
    for (int it = 0; it < 16 && (std::fabs(r0) > 2e-4 || std::fabs(r1) > 2e-3); ++it) {
        double a0, a1, b0, b1;
        std::complex<double> q;
        const double h0 = 50.0;
        if (! resid(x0 + h0, x1, a0, a1, q, p) || ! resid(x0, x1 + h1, b0, b1, q, p)) break;
        const double j00 = (a0 - r0) / h0, j10 = (a1 - r1) / h0, j01 = (b0 - r0) / h1, j11 = (b1 - r1) / h1;
        const double det = j00 * j11 - j01 * j10;
        if (std::fabs(det) < 1e-30) break;
        double d0 = -(j11 * r0 - j01 * r1) / det, d1 = -(-j10 * r0 + j00 * r1) / det;
        const double sc = std::max(1.0, std::max(std::fabs(d0) / 4000.0, std::fabs(d1) / m1));   // step limits (ohm)
        d0 /= sc; d1 /= sc;
        const double n0 = r0 * r0 + r1 * r1;
        bool moved = false;
        for (int bt = 0; bt < 6; ++bt) {                                  // backtracking
            const double y0 = std::min(hi0, std::max(lo0, x0 + d0)), y1 = std::min(hi1, std::max(lo1, x1 + d1));
            double s0, s1;
            if (resid(y0, y1, s0, s1, q, p) && s0 * s0 + s1 * s1 < n0) { x0 = y0; x1 = y1; r0 = s0; r1 = s1; p = q; moved = true; break; }
            d0 *= 0.5; d1 *= 0.5;
        }
        if (! moved) break;
    }
    *xs[ia] = x0; *xs[ib] = x1;
    set(x0, x1);
    c.f = p.imag() / kPi2; c.sigma = p.real(); c.last = p;
    return true;
}

// offsets: BDPIT leg + BDLEN leg first; where the unit's twin-T cannot reach the nominal damping with those (cap mismatch),
// the bench also selects the unbypassed emitter resistor (loop gain), BDLEN offset kept
inline bool bdBenchOffsets(BassDrum& b, double V, BdCalibration& c)
{
    b.lenPar = c.par;
    double r0 = 1.0, r1 = 1.0;
    std::complex<double> keep = c.last;
    if (! bdBenchSolve(b, V, c, 0, r0, r1)) {
        c.pit = 0.0; c.len = 0.0; c.rea = 0.0; c.last = std::complex<double>(-15.0, 2.0 * 3.14159265358979323846 * 72.0);
        if (! bdBenchSolve(b, V, c, 0, r0, r1)) { c.last = keep; return false; }
    }
    if (std::fabs(r0) > 2e-3 || std::fabs(r1) > 1e-2) bdBenchSolve(b, V, c, 1, r0, r1);
    c.converged = std::fabs(r0) < 0.005 && std::fabs(r1) < 0.02;
    return true;
}

// worst (largest) real part of the dominant pole at the BDLEN end, BDPIT 0 and 1, at kBdBenchVmax
inline double bdWorstEnd(BassDrum& b, const BdCalibration& c)
{
    double w = -1e9;
    std::complex<double> g = c.last;
    for (double pit : { 0.0, 1.0 }) {
        std::complex<double> q;
        std::complex<double> st = g;
        // walk from the default to the corner in a few steps (keeps the search on the dominant pole)
        bool ok = true;
        for (int k = 1; k <= 4 && ok; ++k) {
            const double t = 0.25 * k;
            ok = b.pole(0.5 + (pit - 0.5) * t, 0.5 + 0.5 * t, kBdBenchVmax, q, st);
            st = q;
        }
        w = std::max(w, ok ? q.real() : 1e9);
    }
    b.setTrims(0.5, 0.5, 0.5);
    return w;
}

// ceiling search state (resumable: one bisection step per call, so a unit swap can spread it over audio blocks)
struct BdCeiling {
    int stage = 0, it = 0;          // 0 = not started, 1 = searching, 2 = done
    double lo = 0.0, hi = 0.0;
    bool haveOk = false;
    BdCalibration ok, trial;
};

// One bounded step of the ceiling search; returns true when finished (c then holds the result).
inline bool bdBenchCeilingStep(BassDrum& b, double V, BdCalibration& c, BdCeiling& st)
{
    const double lim = -6.9078 / kBdBenchT60Max;
    if (st.stage == 2) return true;
    if (st.stage == 0) {
        b.lenPar = c.par; b.calPit = c.pit; b.calLen = c.len; b.calRea = c.rea;
        c.worstSigma = bdWorstEnd(b, c);
        if (c.worstSigma <= lim) { st.stage = 2; return true; }
        // bisection on log(lenPar): the worst corner's sigma falls as the resistor across BDLEN falls
        st.lo = std::log(20.0); st.hi = std::log(1e5); st.it = 0; st.haveOk = false; st.trial = c;
        st.stage = 1;
        return false;
    }
    const double m = 0.5 * (st.lo + st.hi);
    st.trial.par = std::exp(m);
    if (! bdBenchOffsets(b, V, st.trial)) st.lo = m;
    else {
        const double wm = bdWorstEnd(b, st.trial);
        if (wm > lim) st.hi = m;
        else { st.lo = m; st.ok = st.trial; st.ok.worstSigma = wm; st.haveOk = true; }
    }
    if (++st.it < 14 && st.hi - st.lo >= 0.02) return false;
    if (st.haveOk) c = st.ok;
    else { c.par = std::exp(st.lo); bdBenchOffsets(b, V, c); c.worstSigma = bdWorstEnd(b, c); }
    b.lenPar = c.par; b.calPit = c.pit; b.calLen = c.len; b.calRea = c.rea;
    st.stage = 2;
    return true;
}

inline void bdBenchCeiling(BassDrum& b, double V, BdCalibration& c)
{
    BdCeiling st;
    while (! bdBenchCeilingStep(b, V, c, st)) {}
}

inline BdCalibration bdBenchStart(double trigLoad, double V)
{
    BdCalibration c;
    BassDrum ref;
    ref.build(Unit(), trigLoad);
    std::complex<double> pn;
    if (ref.pole(0.5, 0.5, V, pn)) { c.fn = pn.imag() / (2.0 * 3.14159265358979323846); c.sn = pn.real(); c.last = pn; }
    return c;
}

inline BdCalibration calibrateBassDrum(const Unit& u, double trigLoad, double V)
{
    BdCalibration c = bdBenchStart(trigLoad, V);
    BassDrum b;
    b.build(u, trigLoad);
    if (c.fn <= 0.0 || ! bdBenchOffsets(b, V, c)) return c;
    bdBenchCeiling(b, V, c);
    return c;
}

// ---------------------------------------------------------------------------------------------------------------------
struct NoiseSource {
    enum { nZ, nB, nE, nEB, nC, nSD, nHH, nVn, kN };
    mna::Circuit<kN, 3, 24, 10, 2, 3, 2, 1, 6, 3> ck;   // CPU pass: exact port count (1 BJT + avalanche)
    int rZ = 0, rC = 0, iNoise = 0;
    double rs = cv::kNzRs, trimOhms = cv::kNzTrim, rc = cv::kNzRc, gainOhms = cv::kNzGain, excess = cv::kNzExcess;
    // xorshift128+ Gaussian (Box-Muller with a cached second value); deterministic from the unit seed
    std::uint64_t s0 = 1, s1 = 2; bool haveSpare = false; double spare = 0.0;

    void build(const Unit& u)
    {
        ck = decltype(ck)();
        rs = cv::kNzRs * u(P_NZ_RS); trimOhms = cv::kNzTrim * u(P_NZ_TRIM); rc = cv::kNzRc * u(P_NZ_RC);
        gainOhms = cv::kNzGain * u(P_NZ_GAIN); excess = cv::kNzExcess * u(P_NZ_EXCESS);
        // local decoupling of the noise stage (its own signal current kept off the shared audio rail). ASSUMED
        ck.addRes(kRail, nVn, cv::kNzDecR);
        ck.addCap(nVn, kGnd, cv::kNzDecC);
        rZ = ck.addRes(nVn, nZ, rs + 0.5 * trimOhms);
        ck.addZen(nZ, kGnd, cv::kNzI0, cv::kNzVz * u(P_NZ_VZ), cv::kNzNVz);
        iNoise = ck.addSrc(nZ, kGnd);
        ck.addCap(nZ, nB, cv::kNzCc);
        ck.addRes(nVn, nB, cv::kNzRb1 * u(P_NZ_RB1));
        ck.addRes(nB, kGnd, cv::kNzRb2 * u(P_NZ_RB2));
        ck.addBjt(nC, nB, nE, cv::kNzIs, cv::kNzBeta * u(P_NZ_BETA), 2.0);
        ck.addRes(nE, nEB, cv::kNzRea);
        ck.addRes(nEB, kGnd, cv::kNzRed);
        ck.addCap(nEB, kGnd, cv::kNzCe);
        rC = ck.addRes(nVn, nC, rc + 0.5 * gainOhms);
        ck.addCap(nC, kGnd, 680e-12);           // collector shunt (Miller + wiring) ~ 30 kHz bandwidth. ASSUMED
        ck.addCap(nC, nSD, cv::kNzCn);
        ck.addRes(nSD, extNode(1), cv::kNzRn);
        ck.addCap(nC, nHH, cv::kNzCn);
        ck.addRes(nHH, extNode(2), cv::kNzRn);
        ck.v[nZ] = 6.0; ck.v[nB] = 1.6; ck.v[nE] = 1.0; ck.v[nEB] = 0.97; ck.v[nC] = 6.0; ck.v[nVn] = 8.3;
    }
    // NOISE: CW = more resistance in the junction feed (less current); GAIN: CW = more collector load = more gain
    void setTrims(double gain, double noise)
    {
        ck.setRes(rZ, rs + noise * trimOhms);
        ck.setRes(rC, rc + gain * gainOhms);
    }
    void seed(std::uint32_t unitSeed)
    {
        s0 = 0x853C49E6748FEA9BULL ^ (std::uint64_t(unitSeed) * 0x9E3779B97F4A7C15ULL);
        s1 = 0xDA3E39CB94B95BDBULL + std::uint64_t(unitSeed);
        if (s0 == 0 && s1 == 0) s1 = 1;
        for (int i = 0; i < 16; ++i) next();
        haveSpare = false;
    }
    std::uint64_t next()
    {
        std::uint64_t x = s0; const std::uint64_t y = s1;
        s0 = y; x ^= x << 23; s1 = x ^ y ^ (x >> 17) ^ (y >> 26);
        return s1 + y;
    }
    double gauss()
    {
        if (haveSpare) { haveSpare = false; return spare; }
        const double u1 = (double((next() >> 11) + 1)) / 9007199254740994.0;
        const double u2 = (double(next() >> 11)) / 9007199254740992.0;
        const double r = std::sqrt(-2.0 * std::log(u1));
        spare = r * std::sin(6.283185307179586 * u2); haveSpare = true;
        return r * std::cos(6.283185307179586 * u2);
    }
    // shot noise of the avalanche current: one-sided PSD 2 q I K, band-limited to the HOST Nyquist frequency (unit = a
    // unit-variance sample of the host-rate noise, interpolated to the internal rate); variance = PSD * fsHost / 2
    void drawNoise(double fsHost, double unit)
    {
        double I = ck.zen[0].I;
        if (I < 0.0) I = 0.0;
        const double sigma = std::sqrt(2.0 * 1.602176634e-19 * I * excess * fsHost * 0.5);
        ck.src[iNoise].I = sigma * unit;
    }
    double bus() const { return ck.v[nC]; }
};

// ---------------------------------------------------------------------------------------------------------------------
struct Gate {
    enum { nEnv, nB, nE, nC, nH1, nH2, kN };
    mna::Circuit<kN, 3, 24, 10, 2, 3, 2, 1, 6, 2> ck;   // CPU pass: exact port count (1 BJT)
    bool isHH = true;
    int rOut = 0, iTrig = 0;
    double rout = 47e3, volOhms = 0.0;

    void build(const cv::GateValues& g, bool hh, const Unit& u, double trigLoad)
    {
        ck = decltype(ck)();
        isHH = hh;
        const double cenv = g.Cenv * u(hh ? P_HH_CENV : P_SD_CENV), renv = g.Renv * u(hh ? P_HH_RENV : P_SD_RENV);
        const double c1 = g.C1 * u(hh ? P_HH_C1 : P_SD_C1), c2 = g.C2 * u(hh ? P_HH_C2 : P_SD_C2);
        const double r1 = g.R1 * u(hh ? P_HH_R1 : P_SD_R1), r2 = g.R2 * u(hh ? P_HH_R2 : P_SD_R2);
        ck.addCap(nEnv, kGnd, cenv);
        ck.addRes(nEnv, kGnd, renv);
        ck.addRes(nEnv, kGnd, trigLoad);
        ck.addRes(nEnv, nB, g.Reb);
        ck.addRes(nB, kGnd, g.Rb);
        ck.addCap(nB, kGnd, g.Cb);
        ck.addBjt(nC, nB, nE, cv::kGateIs, cv::kGateBeta * u(hh ? P_HH_BETA : P_SD_BETA), 2.0);
        ck.addRes(nE, kGnd, g.Re);
        ck.addRes(extNode(2), nE, cv::kNzRn);                       // noise in, at the emitter
        ck.addRes(kRail, nC, g.Rc);
        ck.addCap(nC, nH1, c1);
        ck.addRes(nH1, kGnd, r1);
        if (hh) { ck.addCap(nH1, nH2, c2); ck.addRes(nH2, kGnd, r2); }
        else    { ck.addRes(nH1, nH2, r2); ck.addCap(nH2, kGnd, c2); }
        rout = g.Rout;
        volOhms = hh ? cv::kHhVol * u(P_HH_VOL) : 0.0;
        rOut = ck.addRes(nH2, extNode(1), rout + 0.5 * volOhms);
        iTrig = ck.addSrc(nEnv, kGnd);
        ck.v[nC] = 9.0;
    }
    void setVolume(double pos) { ck.setRes(rOut, rout + (1.0 - pos) * volOhms); }   // HHVOL CW = louder
    double seriesR() const { return ck.res[rOut].R; }
    double out() const { return ck.v[nH2]; }
    double input() const { return ck.v[nEnv]; }
    double base() const { return ck.v[nB]; }
    double emitter() const { return ck.v[nE]; }
};

// ---------------------------------------------------------------------------------------------------------------------
struct Tom {
    enum { nB, nE, nC, nX, nO, kN };
    mna::Circuit<kN, 2, 24, 10, 2, 3, 2, 1, 6, 3> ck;   // CPU pass: exact port count (1 BJT + inductor)
    int rOut = 0, iTrig = 0;

    void build(const Unit& u, double trigLoad)
    {
        ck = decltype(ck)();
        const double L = cv::kTomL * u(P_TOM_L);
        ck.addRes(kRail, nB, cv::kTomRb1);
        ck.addRes(nB, kGnd, cv::kTomRb2 * u(P_TOM_RB2));
        ck.addRes(nB, kGnd, trigLoad);
        ck.addBjt(nC, nB, nE, cv::kTomIs, cv::kTomBeta * u(P_TOM_BETA), 2.0);
        ck.addRes(nE, kGnd, cv::kTomRe);
        ck.addInd(kRail, nX, L, 0.5 * cv::kTomIsat * L);
        ck.addRes(nX, nC, cv::kTomRw * u(P_TOM_RW));
        ck.addCap(kRail, nC, cv::kTomC * u(P_TOM_C));
        ck.addRes(kRail, nC, cv::kTomRcore * u(P_TOM_RCORE));
        ck.addCap(nC, nO, cv::kTomCo);
        rOut = ck.addRes(nO, extNode(1), cv::kTomRout);
        iTrig = ck.addSrc(nB, kGnd);
        ck.v[nB] = 1.15; ck.v[nE] = 0.55; ck.v[nC] = 8.95; ck.v[nX] = 8.99; ck.v[nO] = 0.0;
        ck.fPredict = true;        // CPU pass: smooth circuit (RmMna.h fastNewton predictor)
    }
    double seriesR() const { return ck.res[rOut].R; }
    double out() const { return ck.v[nO]; }
    double input() const { return ck.v[nB]; }
    double tank() const { return ck.ext[0] - ck.v[nC]; }
};

// ---------------------------------------------------------------------------------------------------------------------
// The shared output stage. NN = 9: the main stage (every voice output is a known node). NN = 13: a VIA OUTPUT STAGE
// instance for one voice: that voice's output is a known node; each silent voice stays connected to the summing node
// through its series resistor and a first-order replica of its own output network (R || C to AC ground, kReplica*), so the
// node is loaded as in the main stage, frequency dependence included.
struct ReplicaLoad { double R, C; };
// BD: collector load 4.7K through 1 uF; SD: low-pass shunt 4.7 nF with 10K + 4.7K behind it; HH: second high-pass
// section 12K with the first section behind 2.2 nF (~1 nF equivalent); TOM: 0.1 uF into the tank (AC ground off
// resonance, 1K residual). Approximations (ALGO_NOTES 3.9).
constexpr ReplicaLoad kReplica[4] = { { 4.7e3, 0.0 }, { 14.7e3, 4.7e-9 }, { 12e3, 1.0e-9 }, { 1.0e3, 0.0 } };

template <int NN>
struct OutputStageT {
    enum { nS, nB1, nE1, nE1b, nC1, nE2, nOut, nJack, nAmp, nRep0, kN = NN };
    mna::Circuit<NN, 5, 24, 10, 2, 3, 2, 1, 6, 4> ck;   // CPU pass: exact port count (2 BJTs)          // ext: 0 rail, 1..4 voice outputs BD, SD, HH, TOM
    int rV[4] = {}, rTop = 0, rBot = 0, iInj = 0;
    double potOhms = cv::kVolPot;

    void build(const Unit& u, const double (&seriesR)[4], int viaVoice = -1)
    {
        ck = decltype(ck)();
        const bool replicas = viaVoice >= 0 && NN >= 13;
        for (int k = 0; k < 4; ++k) rV[k] = ck.addRes(nS, (replicas && k != viaVoice) ? int(nRep0) + k : extNode(1 + k), seriesR[k]);
        ck.addRes(nS, kGnd, cv::kMixRsum);
        ck.addCap(nS, nB1, cv::kOutCin * u(P_OUT_CIN));
        ck.addRes(kRail, nB1, cv::kOutRb1 * u(P_OUT_RB1));
        ck.addRes(nB1, kGnd, cv::kOutRb2 * u(P_OUT_RB2));
        ck.addBjt(nC1, nB1, nE1, cv::kOutIs, cv::kOutBeta * u(P_OUT_BETA1), 2.0);
        ck.addRes(nE1, nE1b, cv::kOutRea * u(P_OUT_REA));
        ck.addRes(nE1b, kGnd, cv::kOutReb);
        ck.addCap(nE1b, kGnd, cv::kOutCe * u(P_OUT_CE));
        ck.addRes(kRail, nC1, cv::kOutRc * u(P_OUT_RC));
        ck.addBjt(kRail, nC1, nE2, cv::kOutIs, cv::kOutBeta * u(P_OUT_BETA2), 2.0);
        ck.addRes(nE2, kGnd, cv::kOutRe2);
        ck.addCap(nE2, nOut, cv::kOutCout);
        potOhms = cv::kVolPot * u(P_VOL_POT);
        rTop = ck.addRes(nOut, nJack, cv::kPotEnd);
        rBot = ck.addRes(nJack, kGnd, potOhms);
        ck.addCap(nJack, nAmp, cv::kAmpCin);           // the AMP input the jack drives: coupling cap into 1 MOhm
        ck.addRes(nAmp, kGnd, cv::kJackLoad);
        iInj = ck.addSrc(nS, kGnd);
        if (replicas)
            for (int k = 0; k < 4; ++k) {
                if (k == viaVoice) continue;
                ck.addRes(int(nRep0) + k, kGnd, kReplica[k].R);
                if (kReplica[k].C > 0.0) ck.addCap(int(nRep0) + k, kGnd, kReplica[k].C);
            }
        ck.v[nS] = 0.0; ck.v[nB1] = 1.5; ck.v[nE1] = 0.9; ck.v[nE1b] = 0.6; ck.v[nC1] = 5.0; ck.v[nE2] = 4.4; ck.v[nOut] = 0.0; ck.v[nJack] = 0.0; ck.v[nAmp] = 0.0;
        ck.fPredict = true;        // CPU pass: predictor (RmMna.h fastNewton)
    }
    // VOLUME: a = the wiper's fraction of the element from the ground end (taper applied by the caller)
    void setVolumeFraction(double a)
    {
        // the wiper's end resistance vanishes as it reaches the OFF stop (the SW-VOL contact): a = 0 is silence
        const double endBot = cv::kPotEnd * (a < 1e-3 ? a * 1e3 : 1.0);
        ck.setRes(rTop, potOhms * (1.0 - a) + cv::kPotEnd);
        ck.setRes(rBot, potOhms * a + endBot + 1e-3);
    }
    void setSeries(int k, double R) { ck.setRes(rV[k], R); }
    // copy the stage's own state (nodes 0..8 and its first four capacitors) from another instance; replica nodes rest at 0
    template <int M> void copyState(const OutputStageT<M>& o)
    {
        for (int i = 0; i < 9; ++i) ck.v[i] = o.ck.v[i];
        for (int i = 9; i < NN; ++i) ck.v[i] = 0.0;
        for (int i = 0; i < 4; ++i) { ck.cap[i].vPrev = o.ck.cap[i].vPrev; ck.cap[i].iPrev = o.ck.cap[i].iPrev; }
        for (int i = 4; i < ck.nCap; ++i) { ck.cap[i].vPrev = 0.0; ck.cap[i].iPrev = 0.0; }
        ck.evalDevices();
    }
    double jack() const { return ck.v[nAmp]; }      // what the amplifier input sees (the plugin's output)
    double sum() const { return ck.v[nS]; }
};
using OutputStage = OutputStageT<9>;
using ViaStage = OutputStageT<13>;

} // namespace rm
