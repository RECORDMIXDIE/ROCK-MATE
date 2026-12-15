// ROCK-MATE — FREE clock: two-transistor Ge PNP astable multivibrator (spec 4.2, S3-S5). Algo engineer, reference build.
// RECORDMIXDIE. Drawn NPN-equivalent. Side A: base resistor R1 = 100K (fixed), timing cap C_A from B's collector.
// Side B: base resistor R2 = 47K + TEQK + TEMPO pot, timing cap C_B from A's collector. Collector loads RL = 4.7K.
//
// Each half period is solved in closed form, not counted in samples:
//   the base of the transistor that has just turned off jumps to  v0 = Vbe_on - (v_c,other - Vsat)
//   (v_c,other = the other collector's level when it switched, including its incomplete recovery through RL C);
//   it then charges toward  Vt = V + Icbo R_B  (Ge leakage adds to the charging current) with tau = R_B C:
//        v(t) = Vt - (Vt - v0) exp(-t / tau)
//   and the transistor turns on when v reaches Vbe_on:  t* = tau ln((Vt - v0) / (Vt - Vbe_on)).
// The state (which half, base voltage, time in half) is advanced by exactly dt per host sample with the CURRENT rail
// voltage and resistances, and a crossing inside the sample is reported with its sub-sample fraction. So a TEMPO move
// mid-step changes the remaining time correctly, the rail sag acts on the period in real time, and the phase never
// accumulates rounding error from the sample grid. Deterministic; no random jitter.
// One clock period = one counter step (= one 16th, S2). The step edge is the moment B turns on (end of half B).
// Supply dependence is weak and physical: with no leakage ln((2V-0.28)/(V-0.18)) moves by ~0.1 %/V; leakage adds
// Icbo R_B / V, so a sagging rail and the slow end of the pot move the period by about 1 %.
#pragma once
#include "RmCircuitValues.h"
#include <cmath>

namespace rm {

struct Astable {
    // parts (unit tolerances applied by the engine)
    double R1 = cv::kClkR1, CA = cv::kClkC, CB = cv::kClkC, RL = cv::kClkRL, IcboA = cv::kClkIcbo, IcboB = cv::kClkIcbo;
    double R2 = 300e3;              // side B base resistance (set every host sample)
    // state
    int half = 0;                   // 0: A off (charging through R1); 1: B off (charging through R2)
    double vb = -8.0;               // base voltage of the off transistor
    double tInHalf = 0.0;           // seconds since the last switch
    double lastHalf0 = 0.03;        // duration of the last completed half A (for the display's step phase)
    mutable double cRecT = -1.0, cRecTau = -1.0, cRecExp = 0.0;   // railCurrent's recovery exponential (CPU pass cache)
    mutable double cRL = -1.0, cROn = -1.0, cROff = -1.0, cIRL = 0.0, cIOn = 0.0, cIOff = 0.0;

    double tauRec(int h) const { return RL * (h == 0 ? CB : CA); }   // recovering collector during half h

    // base voltage of the transistor that turns off at the end of a half that lasted tPrev, at rail V
    double startLevel(double V, int newHalf, double tPrev) const
    {
        // the transistor that turns ON is the one that was off during the previous half; its collector had been
        // recovering during the half before... the collector that falls is the one of the transistor turning on; it had
        // been off for tPrev and recovered toward V - RL*Icbo through RL into the timing cap of the side now turning off.
        const double icbo = newHalf == 0 ? IcboB : IcboA;      // leakage of the transistor turning on (its off level)
        const double vOff = V - RL * icbo;
        const double vc = vOff - (vOff - cv::kClkVsat) * std::exp(-tPrev / tauRec(1 - newHalf));
        return cv::kClkVbeOn - (vc - cv::kClkVsat);
    }

    void restart(double V)          // START: as if B had just turned on after a long half (full recovery)
    {
        half = 0; tInHalf = 0.0;
        vb = startLevel(V, 0, 1.0);
    }

    // Advance by dt at rail V. Writes the times (seconds from the start of dt) of step edges (end of half B) into
    // edges[] (at most maxEdges) and returns their number. halfEdges (optional) gets every switch.
    int advance(double dt, double V, double* edges, int maxEdges)
    {
        int n = 0;
        double done = 0.0;
        for (int guard = 0; guard < 8; ++guard) {
            const double rb = half == 0 ? R1 : R2;
            const double c = half == 0 ? CA : CB;
            const double icbo = half == 0 ? IcboA : IcboB;
            const double tau = rb * c;
            const double vt = V + icbo * rb;
            const double rem = dt - done;
            double tStar = 1e30;
            if (vb >= cv::kClkVbeOn) tStar = 0.0;
            else if (vt > cv::kClkVbeOn) tStar = tau * std::log((vt - vb) / (vt - cv::kClkVbeOn));
            if (tStar <= rem) {
                done += tStar;
                const double tPrev = tInHalf + tStar;
                if (half == 0) lastHalf0 = tPrev;
                if (half == 1 && n < maxEdges) edges[n++] = done;
                half = 1 - half;
                vb = startLevel(V, half, tPrev);
                tInHalf = 0.0;
            } else {
                vb = vt - (vt - vb) * std::exp(-rem / tau);
                tInHalf += rem;
                break;
            }
        }
        return n;
    }

    // Steady-state half and full periods at rail V (for the display, the text and the line width).
    double halfPeriod(int h, double V, double tPrevHalf) const
    {
        const double rb = h == 0 ? R1 : R2;
        const double c = h == 0 ? CA : CB;
        const double icbo = h == 0 ? IcboA : IcboB;
        const double vt = V + icbo * rb;
        const double v0 = startLevel(V, h, tPrevHalf);
        if (vt <= cv::kClkVbeOn) return 1e30;
        return rb * c * std::log((vt - v0) / (vt - cv::kClkVbeOn));
    }
    double period(double V) const
    {
        double t0 = 0.05, t1 = 0.05;
        for (int i = 0; i < 3; ++i) { t0 = halfPeriod(0, V, t1); t1 = halfPeriod(1, V, t0); }
        return t0 + t1;
    }

    // Rail current of the astable at time tInHalf into the present half (A).
    double railCurrent(double V) const
    {
        const double rOn = half == 0 ? R2 : R1;     // base resistor of the transistor that is on
        const double rOff = half == 0 ? R1 : R2;
        const double tr = tauRec(half);
        if (tInHalf != cRecT || tr != cRecTau) { cRecT = tInHalf; cRecTau = tr; cRecExp = std::exp(-tInHalf / tr); }   // CPU pass: cached (exact)
        if (RL != cRL || rOn != cROn || rOff != cROff) { cRL = RL; cROn = rOn; cROff = rOff; cIRL = 1.0 / RL; cIOn = 1.0 / rOn; cIOff = 1.0 / rOff; }
        const double ion = (V - cv::kClkVsat) * cIRL;                // CPU pass: cached reciprocals (round-off only)
        const double irec = (V - cv::kClkVsat - cv::kClkVbeOn) * cIRL * cRecExp;
        return ion + irec + (V - cv::kClkVbeOn) * cIOn + (V - vb) * cIOff;
    }
};

// TEMPO law (lead/user decision "Even", rev 4 round 2): a virtual pot whose resistance makes the NOMINAL step period
// geometric along the plain value between the endpoints the physical 500K pot reaches: R_pot = R_end at plain 100 (QUICK)
// and 500K + R_end at plain 0 (SLOW). The period is evaluated at the reference rail (9.0 V) with the live TEQK, the unit's
// parts and its bench offset; the rail's own effect on the running astable stays physical (period at the live rail).
//   T(p) = T_slow (T_fast / T_slow)^(p/100),  R2(p) = the side-B resistance whose period at 9.0 V is T(p) (bisection).
// The earlier physical C-curve law is kept below (taperA, tempoPotOhms) for the record (DEPARTURES D7).
inline double taperA(double x)
{
    x = x < 0.0 ? 0.0 : (x > 1.0 ? 1.0 : x);
    return (std::exp(cv::kPotTaperK * x) - 1.0) / (std::exp(cv::kPotTaperK) - 1.0);
}
inline double tempoPotOhms(double plain, double potTol = 1.0)   // the physical C-curve rheostat (superseded)
{
    return cv::kClkPot * potTol * (1.0 - taperA(plain * 0.01)) + cv::kPotEnd;
}
inline double teqkOhms(double plain, double tol = 1.0) { return cv::kClkTeqk * tol * (plain * 0.01); }   // CW = more R

inline double astablePeriodFor(Astable a, double R2, double V) { a.R2 = R2; return a.period(V); }

// side-B resistance for the plain TEMPO value; base = 47K + TEQK (+ bench offset), potOhms = the pot element's value
inline double tempoLawR2(const Astable& a, double plain, double base, double potOhms, double Vref = cv::kRailNominal)
{
    const double rMin = base + cv::kPotEnd, rMax = base + potOhms + cv::kPotEnd;
    const double tf = astablePeriodFor(a, rMin, Vref), ts = astablePeriodFor(a, rMax, Vref);
    double x = plain * 0.01;
    x = x < 0.0 ? 0.0 : (x > 1.0 ? 1.0 : x);
    if (x <= 0.0) return rMax;
    if (x >= 1.0) return rMin;
    const double target = ts * std::pow(tf / ts, x);
    double lo = rMin, hi = rMax;
    for (int i = 0; i < 60; ++i) {
        const double m = 0.5 * (lo + hi);
        if (astablePeriodFor(a, m, Vref) < target) lo = m; else hi = m;
    }
    return 0.5 * (lo + hi);
}

// CPU pass (CPU efficiency expert): the same law solved faster for the real-time path (EngineCore::clockR2). The
// reference bisects 60 times (62 period evaluations, ~740 log/exp per host sample while TEMPO or TEQK glides). Here:
// the endpoint periods are cached on their exact arguments; the root of T(R) = target is found by a bracketed secant
// (Illinois safeguard) warm-started from the previous host sample's root and slope, to the last few units in the last
// place of R (the bisection's own resolution: the computed T is monotone only to round-off). Typically 2-3 period
// evaluations per host sample during a glide.
struct TempoLawCache {
    double kR1 = -1, kCA = -1, kCB = -1, kRL = -1, kIa = -1, kIb = -1, kBase = -1, kPot = -1, kV = -1;
    double tf = 0, ts = 0, rMin = 0, rMax = 0;
    bool haveLast = false; double lastR = 0, lastT = 0, lastSlope = 0;
};
inline double tempoLawR2Fast(const Astable& a, double plain, double base, double potOhms, TempoLawCache& c,
                             double Vref = cv::kRailNominal)
{
    if (a.R1 != c.kR1 || a.CA != c.kCA || a.CB != c.kCB || a.RL != c.kRL || a.IcboA != c.kIa || a.IcboB != c.kIb
        || base != c.kBase || potOhms != c.kPot || Vref != c.kV) {
        c.kR1 = a.R1; c.kCA = a.CA; c.kCB = a.CB; c.kRL = a.RL; c.kIa = a.IcboA; c.kIb = a.IcboB; c.kBase = base; c.kPot = potOhms; c.kV = Vref;
        c.rMin = base + cv::kPotEnd; c.rMax = base + potOhms + cv::kPotEnd;
        c.tf = astablePeriodFor(a, c.rMin, Vref); c.ts = astablePeriodFor(a, c.rMax, Vref);
        // the last root stays the starting guess (TEQK glides move the endpoints every host sample); it is clamped into
        // the new bracket, so only the number of evaluations depends on it
    }
    double x = plain * 0.01;
    x = x < 0.0 ? 0.0 : (x > 1.0 ? 1.0 : x);
    if (x <= 0.0) return c.rMax;
    if (x >= 1.0) return c.rMin;
    const double target = c.ts * std::pow(c.tf / c.ts, x);
    double lo = c.rMin, hi = c.rMax, flo = c.tf - target, fhi = c.ts - target;
    if (! (flo < 0.0 && fhi > 0.0)) {                        // degenerate bracket: the reference's bisection
        double l = c.rMin, h = c.rMax;
        for (int i = 0; i < 60; ++i) { const double m = 0.5 * (l + h); if (astablePeriodFor(a, m, Vref) < target) l = m; else h = m; }
        return 0.5 * (l + h);
    }
    double r = c.haveLast ? c.lastR + (target - c.lastT) / c.lastSlope : lo + (hi - lo) * (-flo) / (fhi - flo);
    if (! (r > lo && r < hi)) r = 0.5 * (lo + hi);
    double rPrev = 0.0, fPrev = 0.0, slope = c.haveLast ? c.lastSlope : (fhi - flo) / (hi - lo);
    bool havePrev = false;
    int side = 0;
    double result = r;
    for (int it = 0; it < 60; ++it) {
        const double f = astablePeriodFor(a, r, Vref) - target;
        if (f == 0.0) { result = r; break; }
        if (f < 0.0) { lo = r; flo = f; if (side == -1) fhi *= 0.5; side = -1; }
        else { hi = r; fhi = f; if (side == 1) flo *= 0.5; side = 1; }
        const double tolR = 4.0 * 2.220446049250313e-16 * r;
        if (havePrev && std::fabs(r - rPrev) > 64.0 * tolR && f != fPrev) slope = (f - fPrev) / (r - rPrev);   // secant slope
        double rn = r - f / slope;
        if (! (rn > lo && rn < hi)) rn = (lo * fhi - hi * flo) / (fhi - flo);    // Illinois inside the bracket
        if (! (rn > lo && rn < hi)) rn = 0.5 * (lo + hi);
        result = rn;
        if (std::fabs(rn - r) <= tolR || hi - lo <= tolR) break;
        rPrev = r; fPrev = f; havePrev = true;
        r = rn;
    }
    if (slope > 0.0) { c.haveLast = true; c.lastR = result; c.lastT = target; c.lastSlope = slope; }
    return result;
}

// Tempo bench calibration (lead decision, fix round). With the even law the period at plain x is ts^(1-x) tf^x (ts, tf =
// the periods at the SLOW and QUICK ends, at Vref). 1. A select-on-test offset in series with TEQK (cal) puts the period
// at the default TEMPO and TEQK on the nominal unit's. 2. If the unit's TEMPO pot then gives a span ts/tf outside the
// bench window (nominal x/÷ (1 + kTempoSpanWindow)), the pot is "selected": its effective element value is scaled to the
// window edge and the offset solved again. Regula falsi (Illinois), bounded iterations.
constexpr double kTempoSpanWindow = 0.12;   // ASSUMED bench acceptance window for the TEMPO range
struct TempoCalibration { double cal = 0.0, potScale = 1.0, span = 0.0, spanNominal = 0.0; bool potSelected = false; };

template <class F>
inline double illinois(F f, double lo, double hi, int iters, double tol)
{
    double flo = f(lo), fhi = f(hi);
    if (flo * fhi > 0.0) return std::fabs(flo) < std::fabs(fhi) ? lo : hi;
    int side = 0;
    double x = lo;
    for (int i = 0; i < iters; ++i) {
        x = (lo * fhi - hi * flo) / (fhi - flo);
        const double fx = f(x);
        if (std::fabs(fx) < tol) break;
        if (fx * fhi > 0.0) { hi = x; fhi = fx; if (side == -1) flo *= 0.5; side = -1; }
        else { lo = x; flo = fx; if (side == 1) fhi *= 0.5; side = 1; }
    }
    return x;
}

inline TempoCalibration tempoBench(const Astable& a, double r47, double teqkOhms, double potOhms, double tDef, double pDef,
                                   double Vref = cv::kRailNominal)
{
    TempoCalibration c;
    const double x = pDef * 0.01;
    auto ends = [&](const Astable& as, double base, double pot, double& ts, double& tf) {
        ts = astablePeriodFor(as, base + pot + cv::kPotEnd, Vref);
        tf = astablePeriodFor(as, base + cv::kPotEnd, Vref);
    };
    Astable nom;
    double tsN, tfN;
    ends(nom, cv::kClkR47 + cv::kClkTeqk * tDef, cv::kClkPot, tsN, tfN);
    const double lnPdN = (1.0 - x) * std::log(tsN) + x * std::log(tfN);
    c.spanNominal = tsN / tfN;
    const double base0 = r47 + teqkOhms * tDef, calLo = 5e3 - base0, calHi = 150e3;
    auto solveCal = [&](double pot) {
        return illinois([&](double cal) {
            double ts, tf;
            ends(a, base0 + cal, pot, ts, tf);
            return (1.0 - x) * std::log(ts) + x * std::log(tf) - lnPdN;
        }, calLo, calHi, 40, 1e-12);
    };
    auto spanFor = [&](double pot, double cal) { double ts, tf; ends(a, base0 + cal, pot, ts, tf); return ts / tf; };
    c.cal = solveCal(potOhms);
    c.span = spanFor(potOhms, c.cal);
    const double lo = c.spanNominal / (1.0 + kTempoSpanWindow), hi = c.spanNominal * (1.0 + kTempoSpanWindow);
    if (c.span < lo || c.span > hi) {
        const double target = c.span < lo ? lo : hi;
        c.potScale = illinois([&](double k) { return std::log(spanFor(potOhms * k, solveCal(potOhms * k)) / target); }, 0.4, 2.5, 30, 1e-10);
        c.cal = solveCal(potOhms * c.potScale);
        c.span = spanFor(potOhms * c.potScale, c.cal);
        c.potSelected = true;
    }
    return c;
}

} // namespace rm
