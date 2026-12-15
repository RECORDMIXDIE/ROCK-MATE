// ROCK-MATE — every component value of the reference model in one place (algo engineer).
// RECORDMIXDIE. Grades (research/RESEARCH_SPEC.md): BOARD-READ value read from the P48B silkscreen; INFERRED role inferred
// from placement; PANEL-READ from the faceplate; ASSUMED engineering placeholder chosen by the algo engineer (with the
// reason). "NPN-equivalent": the Ge PNP / negative-rail circuits are drawn mirrored (same behaviour).
// To retarget a voice when evidence arrives, change only this file (and re-run the harness).
#pragma once

namespace rm {
namespace cv {

// ---- supply (S: 4.1 of the spec; Gate 0: ADAPTER = reference condition) --------------------------------------------
constexpr double kRailNominal   = 9.0;      // V. Reference condition: steady 9.0 V at the quiescent load (brief)
constexpr double kAdapterR      = 4.7;      // ohm source resistance of the adapter. ASSUMED ("modest")
constexpr double kResC          = 220e-6;   // F main reservoir. BOARD-READ partial ("2?0", lower left), INFERRED role
constexpr double kResEsr        = 0.3;      // ohm ESR of that 1960s electrolytic. ASSUMED
// The audio section (voices, noise source, output stage) runs from a decoupled branch of the rail: R_dec from the
// reservoir into C_dec (the large electrolytics in the voice/output column). The clock and counter stay on the reservoir.
// Chosen so the astable's recovery pulses reach the AMP output at or below -96 dBFS peak in FREE + STOP on the adapter
// (lead/user decision "barely there"). ASSUMED values.
constexpr double kDecR          = 68.0;     // ohm. ASSUMED
constexpr double kDecC          = 1000e-6;  // F. ASSUMED
constexpr double kBenchAudioRail = 8.6;     // V: the audio rail of the nominal unit on the adapter at rest, the condition at
                                            // which each unit's trims are 'set at the bench' (measured from the model)
// 006P zinc-carbon battery (1966 product: carbon-zinc, not alkaline). ASSUMED curves grounded in Leclanche cell physics:
//   cell OCV(s) = 1.05 + 0.50 s^0.8 - 0.15 exp(-s/0.06)  (1.55 V fresh, 0.90 V at the end), six cells
//   R_int(s)   = 18 ohm (1 + 4 exp(-s/0.12)) (1 + 0.6 (1 - s))  (18 ohm fresh, ~145 ohm flat)
//   polarisation: R_p = 0.5 R_int in parallel with C_p, tau_p = 3 s (sag under a dense pattern, recovery when it stops)
constexpr double kBatCells      = 6.0;
constexpr double kBatR0         = 18.0;
constexpr double kBatPolFrac    = 0.5;
constexpr double kBatPolTau     = 3.0;
constexpr double kTextLoadA     = 0.020;    // A: load used only for the kBattery text (terminal volts at ~quiescent load)

// ---- clock: 2-transistor Ge PNP astable (spec 4.2, S3-S5) ----------------------------------------------------------
constexpr double kClkR1         = 100e3;    // fixed base resistor, side A. BOARD-READ "100K" below the clock pair, INFERRED role
constexpr double kClkR47        = 47e3;     // series resistor in side B. BOARD-READ "47K" beside TEQK
constexpr double kClkTeqk       = 100e3;    // TEQK trim. BOARD-READ
constexpr double kClkPot        = 500e3;    // TEMPO pot, C taper (Japanese C = reverse log). BOARD-READ "500KΩC"
constexpr double kPotEnd        = 300.0;    // residual end resistance of a carbon pot. ASSUMED
constexpr double kPotTaperK     = 3.4689;   // A(x) = (e^kx - 1)/(e^k - 1), A(0.5) = 0.15 (JIS A); C(x) = 1 - A(1 - x)
constexpr double kClkRL         = 4.7e3;    // collector loads. BOARD-READ "4.7", "4.7" below the pair
constexpr double kClkC          = 0.47e-6;  // timing capacitors (brown film, unreadable). ASSUMED: puts the free range at
                                            // TEQK mid near the spec's placeholder 66-234 BPM (S4)
constexpr double kClkVbeOn      = 0.18;     // V, Ge turn-on threshold. ASSUMED (alloy Ge)
constexpr double kClkVsat       = 0.10;     // V, Ge saturation. ASSUMED
constexpr double kClkIcbo       = 1.0e-6;   // A, 2SB175-class leakage at 25 C. ASSUMED (datasheet class: a few uA max)
// counter: 4 Ge bistables, 3.3K collector loads, 22K cross-coupling (BOARD-READ); current draw only
constexpr double kCntRL         = 3.3e3;
constexpr double kCntRx         = 22e3;

// ---- trigger networks (spec 4.4, S6) --------------------------------------------------------------------------------
constexpr double kTrgC          = 0.22e-6;  // BOARD-READ ".22" x10
constexpr double kTrgR          = 47e3;     // BOARD-READ "47K" x10  -> tau = 10.34 ms (unloaded)
constexpr double kTrgRbus       = 120e3;    // bus resistor. BOARD-READ "120K" x5 (first digit partly hidden), INFERRED role
constexpr double kTrgDiodeIs    = 2.0e-7;   // glass Ge signal diode (1S34-class), ~0.3 V at 1 mA. ASSUMED
constexpr double kTrgDiodeN     = 1.6;
constexpr double kTrgVsat       = 0.10;     // counter line low level (Ge saturation). ASSUMED
constexpr double kTrgPadWidth   = 0.020;    // s: line width of a MIDI/pad trigger (the line returns after this). ASSUMED

// ---- bass drum (spec 4.6, S7-S9): twin-T in the collector-to-base loop of a CE stage --------------------------------
constexpr double kBdC           = 0.22e-6;  // BOARD-READ ".22" x4 (C, C, 2C = two in parallel)
constexpr double kBdR1          = 6.8e3;    // fixed part of the R leg holding BDPIT. ASSUMED (3.3K is on the board)
constexpr double kBdPit         = 10e3;     // BDPIT trim. BOARD-READ
constexpr double kBdR2          = 62e3;     // second R leg. ASSUMED (tuned: f0 at mid)
constexpr double kBdRg          = 390.0;    // fixed part of the R/2 leg holding BDLEN. ASSUMED (tuned: T60 range)
constexpr double kBdLen         = 500.0;    // BDLEN trim. BOARD-READ "500Ω"
constexpr double kBdRc          = 4.7e3;    // BOARD-READ "4.7K" in the BD area, INFERRED role
constexpr double kBdRb          = 47e3;     // base to ground. ASSUMED
constexpr double kBdRea         = 100.0;    // unbypassed emitter. ASSUMED
constexpr double kBdRed         = 1.0e3;    // bypassed emitter. BOARD-READ "1K" in the BD area, INFERRED role
constexpr double kBdCe          = 47e-6;    // ASSUMED
constexpr double kBdCo          = 1.0e-6;   // output coupling. ASSUMED
constexpr double kBdRout        = 10e3;     // fixed resistor in series with BDVOL. BOARD-READ "?0K" under BDVOL (10K read)
constexpr double kBdVol         = 500e3;    // BDVOL trim, series rheostat into the mix. BOARD-READ
constexpr double kBdRin         = 220e3;    // trigger bus -> base. ASSUMED
constexpr double kBdBeta        = 150.0, kBdIs = 1e-14;   // epoxy Si NPN. ASSUMED

// ---- noise source + amplifier (spec 4.5, S10) ---------------------------------------------------------------------
constexpr double kNzRs          = 2.2e3;    // fixed part of the junction feed. BOARD-READ "2.2K" under NOISE
constexpr double kNzTrim        = 10e3;     // NOISE trim. BOARD-READ
constexpr double kNzVz          = 6.2;      // V, reverse BE breakdown of a small Si planar junction. ASSUMED
constexpr double kNzI0          = 100e-6;   // A at Vz. ASSUMED
constexpr double kNzNVz         = 0.08;     // V, softness of the avalanche knee. ASSUMED
constexpr double kNzExcess      = 4.0e9;    // avalanche excess noise factor K: current-noise PSD = 2 q I K. ASSUMED (calibrated
                                            // so the noise bus is ~0.3-0.5 V rms at the default trims)
constexpr double kNzCc          = 0.1e-6;   // junction -> amp coupling. ASSUMED
constexpr double kNzRb1         = 100e3;    // BOARD-READ "100K" (centre column)
constexpr double kNzRb2         = 22e3;     // BOARD-READ "22K"
constexpr double kNzRea         = 47.0;     // light degeneration. ASSUMED
constexpr double kNzRed         = 2.2e3;    // ASSUMED
constexpr double kNzCe          = 47e-6;    // ASSUMED
constexpr double kNzRc          = 2.2e3;    // fixed part of the collector load holding GAIN. ASSUMED
constexpr double kNzGain        = 10e3;     // GAIN trim in the collector load. BOARD-READ value, INFERRED role (noise-amp gain)
constexpr double kNzBeta        = 200.0, kNzIs = 5e-15;   // TO-18 Si NPN. ASSUMED
constexpr double kNzCn          = 0.047e-6; // bus -> gate coupling caps. ASSUMED
constexpr double kNzDecR        = 220.0;    // local decoupling of the noise stage from the audio rail. ASSUMED
constexpr double kNzDecC        = 220e-6;   // (keeps its signal current off the shared rail: the voices' idle floor). ASSUMED
constexpr double kNzRn          = 4.7e3;    // bus -> gate (emitter) coupling resistors. ASSUMED

// ---- gates (HH S11, SD S12) ---------------------------------------------------------------------------------------
// The trigger charges an envelope cap (charge sharing with the 0.22 uF differentiator sets the peak); the cap biases the
// gate transistor's base through Reb (Rb to ground); the shared noise is injected into the EMITTER through Rn: the
// injected current divides between Re and the transistor (fraction Re/(Re + re), re = Vt/Ic), so the noise reaching the
// collector fades smoothly as the envelope (Ic) decays and closes when the transistor cuts off. The envelope itself
// also appears at the collector (the gate "thump"), largely removed by the shaping network. All values ASSUMED.
struct GateValues {
    double Cenv, Renv, Reb, Rb, Cb, Re, Rc, Rin;  // Cb: base bypass (AC ground for the emitter-injected noise)
    // shaping network after the collector
    double C1, R1, C2, R2;   // HH: two RC high-pass sections (C1,R1),(C2,R2). SD: HP (C1,R1) then LP (R2 series, C2 shunt)
    double Rout;             // fixed series resistor into the mix
    double warpHz;           // frequency kept exact by the integrator at every sample rate
};
// The base is current-driven (large Reb from the envelope cap, no base resistor) and Re is small, so Ic follows the
// envelope linearly and the noise fraction Re/(Re + Vt/Ic) ~ Ic Re/Vt follows Ic: the noise amplitude decays with the
// envelope cap (tau = C_env x (Rin + R_bus) || R_env) until the base can no longer be driven (envelope ~0.55 V).
// HH: decay placeholder 15-30 ms (S11); HP corner ~6 kHz (spec 4.7).
constexpr GateValues kHH = { 0.33e-6, 10e6, 1.0e6, 1e9, 4.7e-9, 100.0, 10e3, 2.2e3,
                             2.2e-9, 12e3, 2.2e-9, 12e3, 4.7e3, 6000.0 };
constexpr double kHhVol         = 100e3;    // HHVOL trim, series rheostat. BOARD-READ
// SD: decay placeholder 40-80 ms (S12); band-pass ~0.8-3.5 kHz. Noise only: no tonal body (no board evidence).
constexpr GateValues kSD = { 1.0e-6, 10e6, 220e3, 1e9, 10e-9, 100.0, 6.8e3, 2.2e3,
                             22e-9, 4.7e3, 4.7e-9, 10e3, 15e3, 1500.0 };
constexpr double kGateBeta      = 150.0, kGateIs = 1e-14;

// ---- TOM (rev 2: staff position S3; circuit = H-LC hypothesis, ASSUMED): class-A stage with an LC tank collector load,
// the tank inductor = the board's small EI transformer winding. f0 placeholder ~170-180 Hz, T60 ~200-400 ms.
constexpr double kTomL          = 1.2;      // H, winding inductance (small EI core). ASSUMED
constexpr double kTomIsat       = 10e-3;    // A, current at which the core's flux curve has doubled its current. ASSUMED
constexpr double kTomRw         = 40.0;     // ohm, winding copper. ASSUMED
constexpr double kTomRcore      = 100e3;    // ohm, core loss (parallel). ASSUMED
constexpr double kTomC          = 0.68e-6;  // F, tank capacitance (two caps in the oval footprint). ASSUMED
constexpr double kTomRb1        = 100e3, kTomRb2 = 15e3;  // bias divider. ASSUMED
constexpr double kTomRe         = 560.0;    // ASSUMED
constexpr double kTomCo         = 0.1e-6;   // ASSUMED
constexpr double kTomRout       = 330e3;    // ASSUMED
constexpr double kTomRin        = 47e3;     // ASSUMED (sets the kick: default hit near the clamp, louder hits clamp)
constexpr double kTomBeta       = 150.0, kTomIs = 1e-14;
constexpr double kTomWarpHz     = 175.0;

// ---- mix and shared output stage (spec 4.8, S14-S16). No transformer (S15). ----------------------------------------
constexpr double kMixRsum       = 470e3;    // summing node to ground. ASSUMED
constexpr double kOutCin        = 0.068e-6; // input coupling -> high-pass ~25-35 Hz with the node impedance (S16). ASSUMED
constexpr double kOutRb1        = 470e3, kOutRb2 = 100e3; // bias divider (high impedance: the 500K/100K series trims imply a
                                                          // high-impedance summing node). ASSUMED
constexpr double kOutRea        = 470.0;    // unbypassed emitter. ASSUMED
constexpr double kOutReb        = 1.0e3;    // bypassed emitter. BOARD-READ "1K" (left column), INFERRED role
constexpr double kOutCe         = 47e-6;    // ASSUMED
constexpr double kOutRc         = 6.8e3;    // ASSUMED
constexpr double kOutRe2        = 3.3e3;    // emitter follower load. BOARD-READ "3.3K" (left column), INFERRED role
constexpr double kOutCout       = 10e-6;    // ASSUMED
constexpr double kOutBeta       = 200.0, kOutIs = 5e-15;  // TO-18 Si NPN pair. ASSUMED
constexpr double kVolPot        = 500e3;    // SW-VOL: value unknown (spec 3). ASSUMED 500K audio law
constexpr double kJackLoad      = 1.0e6;    // the AMP input the jack drives. ASSUMED
constexpr double kAmpCin        = 0.1e-6;   // that amplifier's input coupling cap (1.6 Hz with 1 MOhm). ASSUMED
constexpr double kInjR          = 47e3;     // test hook: injected voltage is applied through this (as a current source)

// ---- digital calibration (HA01) -------------------------------------------------------------------------------------
constexpr double kVoltsFullScale = 4.0;     // 1.0 FS = 4.0 V at the AMP jack (the stage's clean swing is about +-4 V)

} // namespace cv
} // namespace rm
