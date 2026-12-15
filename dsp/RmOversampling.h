// ROCK-MATE — oversampling (master OS01-OS06). Algo engineer, reference build. RECORDMIXDIE.
// The whole analog model runs at M x the host rate (M = 1, 2, 4, 8). Nothing is upsampled: triggers are generated at
// the internal rate from their exact edge times, the noise is drawn at the host rate and interpolated (Interpolator below:
// same density and same variance per sample at every OS), and the supply/clock are continuous-time models. Only the
// outputs are decimated.
// Decimator: cascade of 2x polyphase IIR half-band filters (two all-pass paths; elliptic design of the
// Valimaki/Laurent de Soras form, coefficients computed at prepare()). Near-linear phase in the audio band, no added
// latency beyond a fraction of a host sample (measured and reported by latencySamples()).
//   stage next to the host rate: transition band from 20 kHz (or 0.4 fs above 50 kHz), >= 100 dB stopband
//   earlier stages: wide transition (only what would fold into the final passband must be stopped), >= 100 dB
#pragma once
#include <cmath>
#include <complex>

namespace rm {

struct HalfbandDesign {
    static void transitionParam(double tbw, double& k, double& q)
    {
        k = std::tan((1.0 - tbw * 2.0) * 3.14159265358979323846 / 4.0);
        k *= k;
        const double kk = std::pow(1.0 - k * k, 0.25);
        const double e = 0.5 * (1.0 - kk) / (1.0 + kk);
        const double e2 = e * e, e4 = e2 * e2;
        q = e * (1.0 + e4 * (2.0 + e4 * (15.0 + 150.0 * e4)));
    }
    static double accNum(double q, int order, int c)
    {
        double acc = 0.0, j = 1.0;
        for (int i = 0; i < 200; ++i) {
            const double t = std::pow(q, double(i * (i + 1))) * std::sin(double((i * 2 + 1) * c) * 3.14159265358979323846 / order) * j;
            acc += t; j = -j;
            if (std::fabs(t) < 1e-100) break;
        }
        return acc;
    }
    static double accDen(double q, int order, int c)
    {
        double acc = 0.0, j = -1.0;
        for (int i = 1; i < 200; ++i) {
            const double t = std::pow(q, double(i * i)) * std::cos(double(i * 2 * c) * 3.14159265358979323846 / order) * j;
            acc += t; j = -j;
            if (std::fabs(t) < 1e-100) break;
        }
        return acc;
    }
    static void coefs(double* out, int n, double tbw)
    {
        double k, q;
        transitionParam(tbw, k, q);
        const int order = n * 2 + 1;
        for (int i = 0; i < n; ++i) {
            const int c = i + 1;
            const double num = accNum(q, order, c) * std::pow(q, 0.25);
            const double den = accDen(q, order, c) + 0.5;
            const double ww = num / den, wwsq = ww * ww;
            const double x = std::sqrt((1.0 - wwsq * k) * (1.0 - wwsq / k)) / (1.0 + wwsq);
            out[i] = (1.0 - x) / (1.0 + x);
        }
    }
};

struct Halfband {
    static constexpr int kMax = 12;
    int n = 0;
    double c[kMax] = {}, x[kMax] = {}, y[kMax] = {};
    void design(int nc, double tbw) { n = nc; HalfbandDesign::coefs(c, n, tbw); clear(); }
    void clear() { for (int i = 0; i < kMax; ++i) { x[i] = 0.0; y[i] = 0.0; } }
    // in0 = earlier sample, in1 = later sample
    double process(double in0, double in1)
    {
        double s0 = in1, s1 = in0;
        for (int k = 0; k < n; k += 2) {
            const double t0 = (s0 - y[k]) * c[k] + x[k];
            x[k] = s0; y[k] = t0; s0 = t0;
            if (k + 1 < n) {
                const double t1 = (s1 - y[k + 1]) * c[k + 1] + x[k + 1];
                x[k + 1] = s1; y[k + 1] = t1; s1 = t1;
            }
        }
        double o = 0.5 * (s0 + s1);
        if (std::fabs(o) < 1e-30) o = 0.0;
        for (int k = 0; k < n; ++k) { if (std::fabs(x[k]) < 1e-30) x[k] = 0.0; if (std::fabs(y[k]) < 1e-30) y[k] = 0.0; }
        return o;
    }
    // interpolation by 2: one low-rate sample in, two high-rate samples out (a = the earlier one). y[2n] = A0 x[n],
    // y[2n+1] = A1 x[n] (the two all-pass paths of 2 H(z)); for a white input the variance per output sample equals the
    // input's (all-pass paths), and the in-band density is unchanged.
    void split(double in, double& a, double& b)
    {
        double s0 = in, s1 = in;
        for (int k = 0; k < n; k += 2) {
            const double t0 = (s0 - y[k]) * c[k] + x[k];
            x[k] = s0; y[k] = t0; s0 = t0;
            if (k + 1 < n) {
                const double t1 = (s1 - y[k + 1]) * c[k + 1] + x[k + 1];
                x[k + 1] = s1; y[k + 1] = t1; s1 = t1;
            }
        }
        a = s0; b = s1;
    }
    // prime the state with a constant input level (no step when the cascade is (re)configured mid-stream)
    void prime(double level) { for (int i = 0; i < 64; ++i) process(level, level); }
    // complex response at normalised frequency w (radians per HIGH-rate sample)
    std::complex<double> response(double w) const
    {
        const std::complex<double> z2 = std::polar(1.0, -2.0 * w), z1 = std::polar(1.0, -w);
        std::complex<double> a0(1.0, 0.0), a1(1.0, 0.0);
        for (int k = 0; k < n; ++k) {
            const std::complex<double> ap = (c[k] + z2) / (1.0 + c[k] * z2);
            if ((k & 1) == 0) a0 *= ap; else a1 *= ap;
        }
        return 0.5 * (a0 + z1 * a1);
    }
};

struct Decimator {
    int stages = 0;                 // log2(M)
    Halfband hb[3];                 // hb[0] = next to the internal rate ... hb[stages-1] = next to the host rate
    void configure(int M, double hostRate)
    {
        stages = M >= 8 ? 3 : (M >= 4 ? 2 : (M >= 2 ? 1 : 0));
        for (int s = 0; s < stages; ++s) {
            const int fromHost = stages - s;            // 1 = the stage that outputs the host rate
            if (fromHost == 1) {
                double tbw = 0.25 - 20000.0 / (2.0 * hostRate);
                if (tbw < 0.02) tbw = 0.02;
                if (tbw > 0.10) tbw = 0.10;
                const int nc = tbw < 0.03 ? 10 : (tbw < 0.07 ? 8 : 6);
                hb[s].design(nc, tbw);
            } else if (fromHost == 2) {
                hb[s].design(6, 0.11);
            } else {
                hb[s].design(4, 0.18);
            }
        }
    }
    void clear() { for (auto& h : hb) h.clear(); }
    void prime(double level) { for (int s = 0; s < stages; ++s) hb[s].prime(level); }
    // in: M samples (oldest first); returns one host-rate sample. buf is overwritten.
    double process(double* buf, int M)
    {
        int n = M;
        for (int s = 0; s < stages; ++s) {
            for (int i = 0; i < n / 2; ++i) buf[i] = hb[s].process(buf[2 * i], buf[2 * i + 1]);
            n /= 2;
        }
        return buf[0];
    }
    // group delay (host samples) at frequency f (Hz) of the whole cascade, computed from the transfer functions
    double groupDelay(double f, double hostRate, int M) const
    {
        if (stages == 0) return 0.0;
        double gd = 0.0;
        for (int s = 0; s < stages; ++s) {
            const double rate = hostRate * double(M >> s);          // input rate of stage s
            const double w = 2.0 * 3.14159265358979323846 * f / rate;
            const double dw = 1e-5;
            const double p1 = std::arg(hb[s].response(w - dw)), p2 = std::arg(hb[s].response(w + dw));
            double dp = p2 - p1;
            while (dp > 3.14159265358979323846) dp -= 2.0 * 3.14159265358979323846;
            while (dp < -3.14159265358979323846) dp += 2.0 * 3.14159265358979323846;
            gd += (-dp / (2.0 * dw)) * hostRate / rate;              // samples at that rate -> host samples
        }
        return gd;
    }
};

// Interpolator for the noise excitation (item 3 of the fix round): the noise is drawn at the HOST rate and brought to the
// internal rate by the mirror image of the decimator cascade, so the noise that loads the circuit has the same in-band
// density AND the same variance per sample at every OS setting (the bias points it shifts no longer depend on OS).
struct Interpolator {
    int stages = 0;
    Halfband hb[3];                 // hb[0] = next to the host rate
    void configure(int M, double hostRate)
    {
        Decimator d;
        d.configure(M, hostRate);
        stages = d.stages;
        for (int s = 0; s < stages; ++s) { hb[s] = d.hb[stages - 1 - s]; hb[s].clear(); }
    }
    void clear() { for (auto& h : hb) h.clear(); }
    // one host-rate sample in -> M internal samples out (oldest first)
    void process(double in, double* out, int M)
    {
        double a[8], b[8];
        a[0] = in;
        int n = 1;
        for (int s = 0; s < stages && n < M; ++s) {
            for (int i = 0; i < n; ++i) hb[s].split(a[i], b[2 * i], b[2 * i + 1]);
            n *= 2;
            for (int i = 0; i < n; ++i) a[i] = b[i];
        }
        for (int i = 0; i < M; ++i) out[i] = a[i < n ? i : n - 1];
    }
};


} // namespace rm
