// ROCK-MATE — per-unit component tolerances ("UNIT №", Engine::setUnitSeed). Algo engineer, reference build.
// RECORDMIXDIE. Seed 0 = the nominal unit (every multiplier exactly 1). Any other seed draws one multiplier per part,
// deterministically (splitmix64 of seed and part index): the same seed gives the same unit on every machine.
// Tolerance classes (1960s Japanese parts, ASSUMED): carbon film resistors +-5 %, film/dipped caps +-10 % (the four BD
// caps share one reel: a common draw +-10 % plus +-1 % mismatch), electrolytics +-20 %, trimmer/pot element +-20 %,
// transistor hFE log-uniform x0.65..x1.55 (within one hFE group), Ge leakage log-uniform x0.5..x2, avalanche voltage
// +-3 %, transformer inductance +-10 %, core loss +-20 %. Truncated Gaussian, sigma = tol / 2.5, clipped at +-tol.
#pragma once
#include <cmath>
#include <cstdint>

namespace rm {

enum PartId : int {
    P_CLK_CA = 0, P_CLK_CB, P_CLK_R1, P_CLK_R47, P_CLK_TEQK, P_CLK_POT, P_CLK_RL, P_CLK_ICBO_A, P_CLK_ICBO_B,
    P_TRG_C0, P_TRG_C1, P_TRG_C2, P_TRG_C3, P_TRG_R0, P_TRG_R1, P_TRG_R2, P_TRG_R3,
    P_BD_CBATCH, P_BD_C1, P_BD_C2, P_BD_C3A, P_BD_C3B, P_BD_R1, P_BD_R2, P_BD_RG, P_BD_PIT, P_BD_LEN, P_BD_RC, P_BD_RB,
    P_BD_REA, P_BD_RED, P_BD_CE, P_BD_BETA, P_BD_VOL, P_BD_ROUT,
    P_NZ_VZ, P_NZ_EXCESS, P_NZ_RS, P_NZ_TRIM, P_NZ_RB1, P_NZ_RB2, P_NZ_RC, P_NZ_GAIN, P_NZ_BETA,
    P_HH_CENV, P_HH_RENV, P_HH_C1, P_HH_C2, P_HH_R1, P_HH_R2, P_HH_BETA, P_HH_VOL,
    P_SD_CENV, P_SD_RENV, P_SD_C1, P_SD_C2, P_SD_R1, P_SD_R2, P_SD_BETA,
    P_TOM_L, P_TOM_RW, P_TOM_RCORE, P_TOM_C, P_TOM_BETA, P_TOM_RB2,
    P_OUT_CIN, P_OUT_RB1, P_OUT_RB2, P_OUT_RC, P_OUT_BETA1, P_OUT_BETA2, P_OUT_CE, P_OUT_REA,
    P_VOL_POT,
    kNumParts
};

enum class Tol : std::uint8_t { R5, C10, CBatchMismatch, Elec20, Trim20, Beta, Icbo, Vz3, L10, Loss20 };

inline Tol partClass(int id)
{
    switch (id) {
        case P_CLK_CA: case P_CLK_CB: case P_TRG_C0: case P_TRG_C1: case P_TRG_C2: case P_TRG_C3: case P_BD_CBATCH:
        case P_HH_C1: case P_HH_C2: case P_SD_C1: case P_SD_C2: case P_TOM_C: case P_OUT_CIN: return Tol::C10;
        case P_BD_C1: case P_BD_C2: case P_BD_C3A: case P_BD_C3B: return Tol::CBatchMismatch;
        case P_BD_CE: case P_HH_CENV: case P_SD_CENV: case P_OUT_CE: return Tol::Elec20;
        case P_CLK_TEQK: case P_CLK_POT: case P_BD_PIT: case P_BD_LEN: case P_BD_VOL: case P_NZ_TRIM: case P_NZ_GAIN:
        case P_HH_VOL: case P_VOL_POT: return Tol::Trim20;
        case P_BD_BETA: case P_NZ_BETA: case P_HH_BETA: case P_SD_BETA: case P_TOM_BETA: case P_OUT_BETA1: case P_OUT_BETA2:
            return Tol::Beta;
        case P_CLK_ICBO_A: case P_CLK_ICBO_B: case P_NZ_EXCESS: return Tol::Icbo;
        case P_NZ_VZ: return Tol::Vz3;
        case P_TOM_L: return Tol::L10;
        case P_TOM_RCORE: return Tol::Loss20;
        default: return Tol::R5;
    }
}

struct Unit {
    std::uint32_t seed = 0;
    double m[kNumParts];
    Unit() { for (int i = 0; i < kNumParts; ++i) m[i] = 1.0; }
    double operator()(int id) const { return m[id]; }

    static std::uint64_t mix(std::uint64_t z)
    {
        z += 0x9E3779B97F4A7C15ULL;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }
    static double uni(std::uint64_t h) { return (double((h >> 11) + 1)) / 9007199254740994.0; }   // (0, 1)

    void draw(std::uint32_t s)
    {
        seed = s;
        if (s == 0) { for (int i = 0; i < kNumParts; ++i) m[i] = 1.0; return; }
        for (int i = 0; i < kNumParts; ++i) {
            const std::uint64_t h1 = mix((std::uint64_t(s) << 20) ^ std::uint64_t(i * 2 + 1));
            const std::uint64_t h2 = mix(h1 ^ 0xD1B54A32D192ED03ULL);
            const double u1 = uni(h1), u2 = uni(h2);
            const double g = std::sqrt(-2.0 * std::log(u1)) * std::cos(6.283185307179586 * u2);   // N(0,1)
            auto trunc = [&](double tol) { double x = g * tol / 2.5; if (x > tol) x = tol; if (x < -tol) x = -tol; return 1.0 + x; };
            switch (partClass(i)) {
                case Tol::R5: m[i] = trunc(0.05); break;
                case Tol::C10: m[i] = trunc(0.10); break;
                case Tol::CBatchMismatch: m[i] = trunc(0.01); break;
                case Tol::Elec20: m[i] = trunc(0.20); break;
                case Tol::Trim20: m[i] = trunc(0.20); break;
                case Tol::Beta: m[i] = std::exp(std::log(1.55) * (2.0 * u1 - 1.0)); break;
                case Tol::Icbo: m[i] = std::exp(std::log(2.0) * (2.0 * u1 - 1.0)); break;
                case Tol::Vz3: m[i] = trunc(0.03); break;
                case Tol::L10: m[i] = trunc(0.10); break;
                case Tol::Loss20: m[i] = trunc(0.20); break;
            }
        }
    }
};

} // namespace rm
