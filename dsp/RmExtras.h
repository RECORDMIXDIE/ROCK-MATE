// ROCK-MATE — additive helpers outside the contract (algo engineer). RECORDMIXDIE.
// Nothing here is required by the shell. rm::test is for the harness only (measurement hooks); production code never
// calls it. The hooks reach the engine's private state through the standard-layout rule (Engine holds exactly one
// pointer), checked by a static_assert in RmEngine.cpp.
#pragma once
#include "EngineAPI.h"
#include <cstdint>

namespace rm {

// Display-only accent marks printed on the staves (bit = step). Not applied to the sound (rev 2 lead decision).
std::uint32_t romAccentMask(int r);

// The modelled free tempo (16th-based quarter-note BPM) for a TEMPO and a TEQK position, at a rail voltage, for the
// nominal unit (seed 0). plainToText(kTempo) uses 9.0 V and TEQK at its default; the live value (supply, TEQK and the
// unit's tolerances) is DisplaySnapshot::freeBpm.
double tempoBpmNominal(double tempoPlain, double teqkPlain, double railVolts);
// VOLUME pot: gain re 100 % (linear), for the plain value 0..100 (nominal pot and jack load).
double volumeGainNominal(double volumePlain);

namespace test {

// A signal injected into the summing node of the MAIN output stage only, as a current source equal to the given voltage
// behind cv::kInjR (47K) without loading the node. a1 sin(2 pi f1 t) (+ a2 sin(2 pi f2 t)); if sweepSeconds > 0, f1
// sweeps exponentially from f1 to f1End over that time. Amplitudes in volts. Generated at the internal rate.
struct Injection { double a1 = 0.0, f1 = 1000.0, f1End = 0.0, sweepSeconds = 0.0, a2 = 0.0, f2 = 0.0; };
void setInjection(Engine& e, const Injection& inj);

enum Probe : int {
    kPrTrigU = 0,     // voice v: node u of the trigger network that fired last (V)
    kPrTrigI,         // voice v: trigger current into the voice input (A)
    kPrNoiseSD,       // noise at the SD gate's coupling node (pre-filter, V)
    kPrNoiseHH,       // noise at the HH gate's coupling node (pre-filter, V)
    kPrRail,          // supply rail (V)
    kPrSum,           // summing node S (V)
    kPrVoiceOut,      // voice v output node behind its series resistor (V)
    kPrStep,          // counter step
    kPrClockHalf,     // FREE astable half (0/1)
    kPrTomTank,       // voltage across the TOM tank (V)
    kPrBdCollector,   // BD collector (V)
    kNumProbes
};
// One value per host sample is appended to buf (up to capacity) while attached. Pass nullptr to detach.
void attachProbe(Engine& e, int probe, int voice, float* buf, int capacity);
int  probeCount(const Engine& e, int probe);

double freeClockPeriod(const Engine& e);       // modelled period of the FREE clock now (s)
int    counterState(const Engine& e);          // the counter: bit k = Q(k+1)
long long nonConverged(const Engine& e);       // Newton steps that hit the iteration limit (all circuits)
void   restStats(const Engine& e, long long out[4]);   // CPU pass: rest held internal samples, entries, wakes, probes
int    maxNewtonIterations(const Engine& e);   // largest iteration count seen since prepare/reset
double cleanTransimpedance(const Engine& e);   // calibration of the CLEAN direct outs (ohm, signed)
double railQuiescent(const Engine& e);         // total quiescent current at the last reset (A)
// Any node voltage / transistor collector current of a circuit: circuit 0 BD, 1 SD, 2 HH, 3 TOM, 4 noise, 5 output.
double nodeVoltage(const Engine& e, int circuit, int node);
// Line width of MIDI/pad triggers (default cv::kTrgPadWidth = 20 ms); the harness lengthens it to see the network tail.
void setPadLineWidth(Engine& e, double seconds);
double collectorCurrent(const Engine& e, int circuit, int bjt);

} // namespace test
} // namespace rm
