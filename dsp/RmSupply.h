// ROCK-MATE — 9 V supply model (algo engineer, reference build). RECORDMIXDIE.
// One rail feeds the clock, the counter, the trigger lines, every voice and the output stage (MD03, HA04).
//   source (Thevenin: Voc, Rs) --+-- ESR -- C_res (220 uF reservoir) --- rail ---> load current I(t)
//   battery only: a polarisation branch (R_p || C_p, tau 3 s) in series with the source
// ADAPTER (reference condition): Voc chosen so that the rail is 9.00 V at the quiescent load, Rs = 4.7 ohm.
// BATTERY: 006P zinc-carbon, charge-dependent open-circuit voltage and internal resistance (RmCircuitValues.h).
// The load current is the sum of every block's rail current from the previous internal sample (one-sample lag; the
// reservoir time constant is >= 1 ms, i.e. >= 44 samples at the lowest rate).
// Switching ADAPTER <-> BATTERY crossfades the source over 50 ms (make-before-break): no step on the rail.
#pragma once
#include "RmCircuitValues.h"
#include <cmath>

namespace rm {

struct Supply {
    // ---- battery physics (ASSUMED curves, see RmCircuitValues.h) ----
    static double cellOcv(double s)
    {
        s = s < 0.0 ? 0.0 : (s > 1.0 ? 1.0 : s);
        return 1.05 + 0.50 * std::pow(s, 0.8) - 0.15 * std::exp(-s / 0.06);
    }
    static double batteryOcv(double s) { return cv::kBatCells * cellOcv(s); }
    static double batteryR(double s)
    {
        s = s < 0.0 ? 0.0 : (s > 1.0 ? 1.0 : s);
        return cv::kBatR0 * (1.0 + 4.0 * std::exp(-s / 0.12)) * (1.0 + 0.6 * (1.0 - s));
    }
    // Terminal voltage at a given load (text of kBattery uses cv::kTextLoadA).
    static double batteryTerminal(double s, double loadA) { return batteryOcv(s) - (1.0 + cv::kBatPolFrac) * batteryR(s) * loadA; }

    // ---- state ----
    double adapterVoc = 9.1;      // set by the engine from the quiescent current
    double mix = 0.0;             // 0 adapter .. 1 battery (crossfade position)
    double mixTarget = 0.0;
    double charge = 0.85;         // smoothed battery charge 0..1
    double vcap = 9.0, vp = 0.0, rail = 9.0, isrc = 0.0;
    double va = 9.0;              // the decoupled audio rail (R_dec into C_dec)

    // CPU pass: the battery curves and the step's exponentials are cached on their exact arguments (bit-identical: the
    // same expressions, evaluated only when an argument changes; per internal sample they almost never do)
    mutable double cCharge = -1.0, cVb = 0.0, cRb = 0.0;
    double cDt = -1.0, cTau = -1.0, cExpTau = 0.0, cExpTp = 0.0, cExp005 = 0.0, cExpDec = 0.0;
    void sourceThevenin(double& voc, double& rs, double& rp) const
    {
        if (charge != cCharge) { cVb = batteryOcv(charge); cRb = batteryR(charge); cCharge = charge; }
        const double vb = cVb, rb = cRb;
        voc = (1.0 - mix) * adapterVoc + mix * vb;
        rs = (1.0 - mix) * cv::kAdapterR + mix * rb;
        rp = mix * cv::kBatPolFrac * rb;
    }

    // Equilibrium at constant loads (used by reset()): logic on the reservoir, audio behind R_dec.
    void settle(double Ilogic, double Iaudio)
    {
        double voc, rs, rp;
        sourceThevenin(voc, rs, rp);
        const double Iload = Ilogic + Iaudio;
        vp = rp * Iload;
        isrc = Iload;
        vcap = voc - vp - rs * Iload;
        rail = vcap;
        va = rail - cv::kDecR * Iaudio;
    }

    // Advance by dt seconds with the given load current. Returns the rail voltage at the end of the step.
    // Iaudio is drawn from the decoupled audio rail va; the reservoir supplies the logic and the decoupling resistor.
    double step(double dt, double Ilogic, double Iaudio, double mixRatePerSec)
    {
        const double Iload = Ilogic + (rail - va) / cv::kDecR;
        if (mix < mixTarget) { mix += mixRatePerSec * dt; if (mix > mixTarget) mix = mixTarget; }
        else if (mix > mixTarget) { mix -= mixRatePerSec * dt; if (mix < mixTarget) mix = mixTarget; }
        double voc, rs, rp;
        sourceThevenin(voc, rs, rp);
        const double R = rs + cv::kResEsr;
        // reservoir: C dvcap/dt = (voc - vp - vcap + ESR*I)/R - I  -> first order, exact exponential step
        const double target = voc - vp - rs * Iload;
        const double tau = R * cv::kResC;
        if (dt != cDt) { cDt = dt; cTau = -1.0; cExpTp = std::exp(-dt / cv::kBatPolTau); cExp005 = std::exp(-dt / 0.05); cExpDec = std::exp(-dt / (cv::kDecR * cv::kDecC)); }
        if (tau != cTau) { cTau = tau; cExpTau = std::exp(-dt / tau); }
        vcap = target + (vcap - target) * cExpTau;
        isrc = (voc - vp - vcap + cv::kResEsr * Iload) / R;
        rail = vcap + cv::kResEsr * (isrc - Iload);
        // polarisation branch (battery): C_p dvp/dt = isrc - vp/R_p, tau_p fixed
        if (rp > 1e-9) {
            const double vinf = isrc * rp;
            vp = vinf + (vp - vinf) * cExpTp;               // exp(-dt / tp), tp = kBatPolTau
        } else {
            vp *= cExp005;
        }
        // audio rail: C_dec dva/dt = (rail - va)/R_dec - Iaudio, exact exponential step with the new rail
        const double ta = rail - cv::kDecR * Iaudio;
        va = ta + (va - ta) * cExpDec;
        return rail;
    }
};

} // namespace rm
