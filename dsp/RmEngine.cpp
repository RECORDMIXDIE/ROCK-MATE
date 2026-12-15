// ROCK-MATE — engine, OPTIMISED build (CPU efficiency expert, 15 Dec 2026) of the reference engine (algo engineer).
// Implements EngineAPI.h rev 4. RECORDMIXDIE. Same model, equations, constants and behaviour as the frozen reference
// (cpu/reference/); every change is a numerically equivalent reformulation, logged with its cost and null test in
// cpu/CPU_REPORT.md and marked "CPU pass" in the code. What each block does, its equations and the provenance of every
// constant: ALGO_NOTES.md. Spec item -> code -> harness test: MAPPING.md. Departures: DEPARTURES.md.
//
// Signal and control flow per HOST sample n (interval (n-1, n] in host-sample time):
//   1. events at offset n (pads, SOLO note, rhythm select, start / stop / restart) and block-start parameter actions, at
//      time n, BEFORE the steps that fall on sample n (review pass 4);
//   2. sequencer: FREE astable advanced over the interval (closed-form crossings, sub-sample) or SYNC step boundaries
//      from the host ppq (sub-sample), or SYNC's internal clock while the host is stopped -> clock edges -> counter,
//      pattern hits, SOLO hits -> trigger edges scheduled at their exact times;
//   3. M internal samples (M = oversampling factor): supply -> trigger networks -> noise source -> SD/HH gates -> BD ->
//      TOM -> shared output stage (main) -> direct outs (CLEAN or VIA OUTPUT STAGE) -> rail load for the next sample;
//   4. decimation to the host rate, bypass fade, write, display accumulation.
// Real time: process() allocates nothing, takes no lock and makes no system call. Every array is a member.
#include "EngineAPI.h"
#include "RmAnalog.h"
#include "RmClock.h"
#include "RmExtras.h"
#include "RmOversampling.h"
#include "RmSupply.h"
#include "RmTrigger.h"
#include "RmUnit.h"
#include <atomic>
#include <cmath>
#include <cstring>
#include <cstdlib>
#include <type_traits>

namespace rm {

static_assert(std::is_standard_layout<Engine>::value, "test hooks rely on Engine being standard-layout");

namespace {

constexpr int kVoices = 4;
constexpr int kBD = 0, kSD = 1, kHH = 2, kTOM = 3;
// Control glides (review pass 1): each is a per-block linear ramp followed by two one-pole stages of this time constant
// (struct Glide); a full-range move takes about 4 x the constant to 90 %.
constexpr double kTrimGlideSec = 0.040;      // factory trimmers: a screwdriver turn (~150-200 ms)
constexpr double kTempoGlideSec = 0.010;     // TEMPO pot
constexpr double kVolumeGlideSec = 0.025;    // VOLUME pot
constexpr double kBatteryGlideSec = 0.700;   // battery charge: seconds
constexpr double kSupplySwitchSec = 1.000;   // ADAPTER <-> BATTERY crossfade
constexpr double kOpSegmentSec = 0.004;      // operating-point tracking: one DC solution every 4 ms while a control moves
constexpr double kBypassSec = 0.020;         // GN01 fade
constexpr double kDirectXfadeSec = 0.020;    // CLEAN <-> VIA crossfade
constexpr double kSwapFadeSec = 0.010;       // unit swap: fade out
constexpr double kSwapSettleSec = 0.300;     // unit swap: muted settle of the new unit in real time
constexpr double kSwapFadeInSec = 0.030;     // unit swap: fade in
constexpr double kSettleFullSec = 0.050;     // off-line settle, phase B at the full internal rate
constexpr double kViaRailSec = 2.0;          // VIA instances follow the supply's slow level, not the hits' rail dips
constexpr double kSettleSec = 0.6;           // off-line settle in prepare() / reset()
constexpr double kEnvRelease = 0.060;        // display envelope release (s)
// display envelope reference (FS units of the CLEAN-equivalent voice signal at VOLUME 100 %): 1.0 on the pad at this
// level. Chosen from the measured default-hit peaks (RESULTS.md) so a default hit lights the pad fully.
constexpr double kEnvRef[kVoices] = { 0.30, 0.20, 0.10, 0.20 };


inline double clampd(double x, double a, double b) { return x < a ? a : (x > b ? b : x); }

// Control glide (review pass 1). A value set once per host block becomes a linear ramp across that block (from the
// previous block's value), followed by two one-pole stages: block-rate automation reaches the circuits without steps
// (zipper images <= -80 dB at 512-sample blocks) and every move glides like the physical control. At rest cur == target.
struct Glide {
    double cur = 0.0, mid = 0.0, target = 0.0, rampTo = 0.0, rampStep = 0.0;
    int rampLeft = 0;
    void snap(double v) { cur = mid = target = rampTo = v; rampStep = 0.0; rampLeft = 0; }
    bool setBlockTarget(double v, int n)
    {
        if (v == rampTo) return false;
        rampTo = v; rampLeft = n > 0 ? n : 1; rampStep = (rampTo - target) / double(rampLeft);
        return true;
    }
    void step(double a)
    {
        if (rampLeft > 0) { if (--rampLeft == 0) target = rampTo; else target += rampStep; }
        mid += a * (target - mid); if (std::fabs(target - mid) < 1e-12) mid = target;
        cur += a * (mid - cur); if (std::fabs(mid - cur) < 1e-12) cur = mid;
    }
    bool moving() const { return rampLeft > 0 || mid != target || cur != mid; }
};

int osFactor(int idx) { return idx <= 0 ? 1 : (idx == 1 ? 2 : (idx == 2 ? 4 : 8)); }

} // namespace

// =====================================================================================================================
namespace detail {
struct EngineCore {
    // ---- configuration ----
    double fs = 48000.0;
    int maxBlock = 512;
    int M = 1, osIdx = 0;          // active oversampling
    double fsInt = 48000.0;
    bool prepared = false;
    int latency = 0;

    // ---- parameters ----
    double param[kNumParams];
    double lastRhythmParam = -1.0, lastRunParam = -1.0, lastClockParam = -1.0, lastSoloParam = -1.0;
    Unit unit;
    std::uint32_t seed = 0;

    // ---- blocks ----
    Supply sup;
    Astable clk;
    VoiceTrigger trig[kVoices];
    BassDrum bd;
    NoiseSource nz;
    Gate sd, hh;
    Tom tom;
    // direct-out isolation (fix round): each voice's linear shadow driven by the summing node S gives what S leaks into
    // the voice's output node; the direct outs (CLEAN and VIA) take the voice's output minus that leak (S at AC ground)
    BassDrum bdOp; Gate sdOp, hhOp; Tom tomOp;          // operating-point snapshots (devices linearised there)
    mna::Shadow<BassDrum::kN> shBd;
    mna::Shadow<Gate::kN> shSd, shHh;
    mna::Shadow<Tom::kN> shTom;
    // VIA: the same shadows driven by each VIA instance's own summing node, so a VIA instance gets its voice's output as
    // that voice would give it into that instance's node (its own loading by S), without the main S's other voices
    mna::Shadow<BassDrum::kN> svBd;
    mna::Shadow<Gate::kN> svSd, svHh;
    mna::Shadow<Tom::kN> svTom;
    double voIso[kVoices] = {};
    double vaOp = 9.0;              // audio rail at the snapshot
    double viaRail = 9.0;           // the VIA instances' rail: the audio rail's slow level (tau kViaRailSec)
    OutputStage out;
    ViaStage via[kVoices];
    OutputStage dcOut;             // output stage at its DC operating point (VIA instances start from here)
    Decimator dec[1 + kVoices];
    double ibuf[1 + kVoices][8];
    Interpolator nint;              // host-rate noise -> internal rate
    double nbuf[8] = {};
    double lastOut[1 + kVoices] = {};

    // ---- smoothed physical positions ----
    Glide trimPos[7];              // GAIN, NOISE, BDVOL, BDLEN, BDPIT, HHVOL, TEQK (0..1 clockwise)
    Glide tempoPlain, volFrac, charge;
    double aTrim = 0.0, aTempo = 0.0, aVol = 0.0, aBat = 0.0;   // glide coefficients at the host rate (prepare)

    // ---- operating-point tracking (review pass 1) --------------------------------------------------------------------
    // A control that moves a DC operating point (supply, battery charge, the trimmers in a DC path: NOISE, GAIN, BD PIT)
    // would push a step through every coupling capacitor: thumps of -30..-50 dBFS lasting seconds, which the master's
    // rule makes defects. The engine keeps the DC solution of the whole system for the controls in force (the ss*
    // scratch circuits and opCur) and moves the live state with it: live = DC solution + deviation; a control change
    // moves the DC solution (one solve every kOpSegmentSec, linear in between), the deviation (the sound: tails, noise,
    // the hits' own rail sag) is not touched. Nothing is done while the controls rest: the sound at rest is unchanged.
    BassDrum ssBd; NoiseSource ssNz; Gate ssSd, ssHh; Tom ssTom; OutputStage ssOut;
    struct OpVec { double x[48]; int n = 0; };
    OpVec opCur[7], opTgt[7], opStp[7];    // 0 noise, 1 SD, 2 HH, 3 BD, 4 TOM, 5 output stage, 6 supply
    int opLeft = 0;
    bool glideActive = false;              // some glide, the supply crossfade or a tracking segment is in progress
    double opCtl[10] = {};                 // the controls the last DC solution is for
    double opVaSnap = 0.0;                 // the tracked audio rail when the shadows were linearised
    double bypassGain = 1.0;
    double gainKeyB = -1.0, gainKeyS = -1.0, gainVal = 0.0;   // CPU pass: the fade gain's cosines, cached
    double vgKey = -1.0, vgKeyMax = -1.0, vgVal = 0.0;        // CPU pass: the VOLUME divider re 100 %, cached
    double directMix = 0.0;        // 0 CLEAN .. 1 VIA
    bool viaLive = false;

    // ---- coupling / load ----
    double sPrev = 0.0;            // summing node, previous internal sample
    double iLogic = 0.015, iAudio = 0.006;   // rail loads (reservoir / audio rail), previous internal sample
    double iQuiescent = 0.020;
    double zT = -1e5;              // CLEAN calibration (ohm): jack volts per ampere into S, VOLUME 100 %
    double volMaxGain = 1.0;

    // ---- sequencer ----
    bool running = false;
    bool runFlag = false;           // effective RUN (parameter or START/STOP events)
    int step = 0;
    bool anchorValid = false;
    double anchorPpq = 0.0, anchorSample = 0.0, anchorDq = 0.0;
    int rhythm = 3, bank = 0;
    bool freeMode = false;
    bool soloParam = false; int midiSolo = 0; bool soloHeld = false; int soloCount = 0;
    // SYNC
    bool havePrevPpq = false;
    double prevPpq = 0.0, prevDq = 0.0;
    double prevBarStart = 0.0; long long prevKey = -1;
    double intPhase = 0.0;          // internal clock (host stopped), in steps
    bool syncPlaying = false;

    // ---- user patterns (triple buffer, SPSC) ----
    Pattern ub[3][kNumRhythms];
    std::atomic<int> mid{ 1 };
    int front = 0, back = 2;

    // ---- display ----
    static constexpr int kWords = int((sizeof(DisplaySnapshot) + 7) / 8);
    std::atomic<std::uint32_t> seq{ 0 };
    std::atomic<std::uint64_t> words[kWords];
    std::uint64_t sampleClock = 0;
    std::uint64_t lastHit[kMaxVoices] = {};
    double env[kVoices] = {};

    // ---- test ----
    test::Injection inj;
    double injPh1 = 0.0, injPh2 = 0.0, injT = 0.0;
    float* probeBuf[test::kNumProbes] = {};
    int probeCap[test::kNumProbes] = {}, probeN[test::kNumProbes] = {}, probeVoice[test::kNumProbes] = {};
    int lastFiredNet[kVoices] = {};
    long long nonConv = 0;
    int maxIter = 0;
    double padWidthSec = cv::kTrgPadWidth;
    bool seedApplied = false;
    // unit swap (setUnitSeed while prepared): 0 idle, 1 fading out, 2 settling muted, 3 fading in
    int swapPhase = 0; bool swapRequested = false; std::uint32_t pendingSeed = 0, stageSeed = 0; double swapGain = 1.0; long swapCount = 0;
    int latencyTable[4] = { 0, 0, 0, 0 };
    bool lastNonRealtime = false;
    double tALast = 0.03;           // duration of the FREE clock's last half A (step phase)

    EngineCore()
    {
        for (int i = 0; i < kNumParams; ++i) param[i] = paramInfo(i).defaultPlain;
        for (auto& w : words) w.store(0, std::memory_order_relaxed);
        for (int b = 0; b < 3; ++b) for (int r = 0; r < kNumRhythms; ++r) ub[b][r] = romPattern(r);
        for (auto& a : ibuf) for (double& x : a) x = 0.0;
    }

    // -----------------------------------------------------------------------------------------------------------------
    const Pattern& pattern() const { return bank == 1 ? ub[front][rhythm] : romPattern(rhythm); }
    static int modulusFor(int len) { return len <= 16 ? 16 : 32; }

    double trimTarget(int k) const { return clampd(param[kTrimGain + k] * 0.01, 0.0, 1.0); }

    double volumeFraction(double plain) const { return taperA(plain * 0.01); }   // audio law in the level direction

    // the whole model's component values for this unit
    void buildCircuits()
    {
        trimsDirty = true;
        const double rins[kVoices] = { cv::kBdRin, cv::kSD.Rin, cv::kHH.Rin, cv::kTomRin };
        for (int v = 0; v < kVoices; ++v) {
            trig[v].Rin = rins[v];
            for (auto& n : trig[v].net) { n.C = cv::kTrgC * unit(P_TRG_C0 + v); n.R = cv::kTrgR * unit(P_TRG_R0 + v); }
        }
        bd.build(unit, trig[kBD].staticLoad());
        nz.build(unit);
        sd.build(cv::kSD, false, unit, trig[kSD].staticLoad());
        hh.build(cv::kHH, true, unit, trig[kHH].staticLoad());
        tom.build(unit, trig[kTOM].staticLoad());
        const double sr[4] = { bd.seriesR(), sd.seriesR(), hh.seriesR(), tom.seriesR() };
        out.build(unit, sr);
        for (int v = 0; v < kVoices; ++v) via[v].build(unit, sr, v);
        clk.R1 = cv::kClkR1 * unit(P_CLK_R1);
        clk.CA = cv::kClkC * unit(P_CLK_CA);
        clk.CB = cv::kClkC * unit(P_CLK_CB);
        clk.RL = cv::kClkRL * unit(P_CLK_RL);
        clk.IcboA = cv::kClkIcbo * unit(P_CLK_ICBO_A);
        clk.IcboB = cv::kClkIcbo * unit(P_CLK_ICBO_B);
        nz.seed(seed);
    }

    void setTimesteps()
    {
        const double T = 1.0 / fsInt;
        bd.ck.setTimestep(T);
        nz.ck.setTimestep(T);
        sd.ck.setTimestep(T, cv::kSD.warpHz);
        hh.ck.setTimestep(T, cv::kHH.warpHz);
        tom.ck.setTimestep(T, cv::kTomWarpHz);
        out.ck.setTimestep(T);
        for (auto& o : via) o.ck.setTimestep(T);
    }

    // side-B resistance of the astable: 47K + TEQK + the bench offset + the TEMPO law (cached: recomputed only when the
    // smoothed TEMPO / TEQK positions or the unit move)
    double r2CacheP = -1.0, r2CacheT = -1.0, r2CacheCal = 1e30, r2Cache = 300e3;
    TempoLawCache tempoLaw;          // CPU pass: endpoints and warm start of the TEMPO law (RmClock.h tempoLawR2Fast)
    double clockBase(double teqkPos) const
    {
        const double b = cv::kClkR47 * unit(P_CLK_R47) + cv::kClkTeqk * unit(P_CLK_TEQK) * teqkPos + calTeqk;
        return b > 5e3 ? b : 5e3;
    }
    double clockR2(double tempoP, double teqkPos)
    {
        if (tempoP != r2CacheP || teqkPos != r2CacheT || calTeqk != r2CacheCal) {
            r2Cache = tempoLawR2Fast(clk, tempoP, clockBase(teqkPos), cv::kClkPot * unit(P_CLK_POT) * potScale, tempoLaw);   // CPU pass
            r2CacheP = tempoP; r2CacheT = teqkPos; r2CacheCal = calTeqk;
        }
        return r2Cache;
    }
    // Bench calibration of this unit (lead decision, fix round; RmAnalog.h / RmClock.h): BD offsets (+ BDLEN ceiling) onto
    // the nominal unit's pole at the default trims, TEQK offset (+ TEMPO pot selection) onto the nominal unit's tempo.
    // Computed for `stageUnit` in two bounded steps (benchStepA, benchStepB) so a unit swap can spread them over two
    // audio blocks; applied by benchApply().
    Unit stageUnit;
    BdCalibration bdCal, bdStage;
    TempoCalibration tempoCal, tempoStage;
    BassDrum bdBench;
    double calTeqk = 0.0, potScale = 1.0;
    void benchStepA()
    {
        bdBench.build(stageUnit, trig[kBD].staticLoad());
        bdStage = bdNominal;
        bdCeil = BdCeiling();
        if (bdStage.fn > 0.0) bdBenchOffsets(bdBench, cv::kBenchAudioRail, bdStage);
        Astable a;
        a.R1 = cv::kClkR1 * stageUnit(P_CLK_R1); a.CA = cv::kClkC * stageUnit(P_CLK_CA); a.CB = cv::kClkC * stageUnit(P_CLK_CB);
        a.RL = cv::kClkRL * stageUnit(P_CLK_RL); a.IcboA = cv::kClkIcbo * stageUnit(P_CLK_ICBO_A); a.IcboB = cv::kClkIcbo * stageUnit(P_CLK_ICBO_B);
        tempoStage = tempoBench(a, cv::kClkR47 * stageUnit(P_CLK_R47), cv::kClkTeqk * stageUnit(P_CLK_TEQK), cv::kClkPot * stageUnit(P_CLK_POT),
                                paramInfo(kTrimTeqk).defaultPlain * 0.01, paramInfo(kTempo).defaultPlain);
    }
    BdCeiling bdCeil;
    bool benchStepB()               // one bounded step; true when finished
    {
        if (bdStage.fn <= 0.0) return true;
        return bdBenchCeilingStep(bdBench, cv::kBenchAudioRail, bdStage, bdCeil);
    }
    void benchApply()
    {
        bdCal = bdStage; tempoCal = tempoStage;
        bd.calPit = bdCal.pit; bd.calLen = bdCal.len; bd.calRea = bdCal.rea; bd.lenPar = bdCal.par;
        calTeqk = tempoCal.cal; potScale = tempoCal.potScale;
        r2CacheP = -1.0;
    }
    BdCalibration bdNominal;          // the nominal unit's pole (computed once per prepare)

    static double counterCurrent(double V)
    {
        // CPU pass: divisions by the fixed resistors as multiplications by their reciprocals (round-off only)
        static constexpr double kInvRL = 1.0 / cv::kCntRL, kInvRxRL = 1.0 / (cv::kCntRx + cv::kCntRL);
        return 4.0 * (V - cv::kClkVsat) * kInvRL + 4.0 * (V - 0.2) * kInvRxRL;
    }

    bool trimsDirty = true;          // CPU pass: force one application (after a rebuild of the circuits)
    void applyTrimsToCircuits()
    {
        restKick = true;                                  // rest: a resistance changed (wakes / blocks the rest)
        nz.setTrims(trimPos[0].cur, trimPos[1].cur);
        bd.setTrims(trimPos[4].cur, trimPos[3].cur, trimPos[2].cur);
        hh.setVolume(trimPos[5].cur);
        const double sr[4] = { bd.seriesR(), sd.seriesR(), hh.seriesR(), tom.seriesR() };
        // VIA instance v: the silent voices k != v stay connected to its summing node through their series resistor and
        // their own output network, represented by its mid-band output resistance (kViaZout), so the node is loaded as in
        // the main stage
        for (int k = 0; k < 4; ++k) { out.setSeries(k, sr[k]); for (auto& o : via) o.setSeries(k, sr[k]); }
        const double a = volFrac.cur;
        out.setVolumeFraction(a);
        for (auto& o : via) o.setVolumeFraction(a);
        clk.R2 = clockR2(tempoPlain.cur, trimPos[6].cur);
        // CPU pass: per-voice factors of the CLEAN direct outs and the display envelopes (the reference divided per sample)
        for (int v = 0; v < kVoices; ++v) invSeriesR[v] = 1.0 / out.ck.res[out.rV[v]].R;
    }
    double invSeriesR[kVoices] = { 0.0, 0.0, 0.0, 0.0 };

    double logicCurrent(double V) const { return clk.railCurrent(V) + counterCurrent(V); }   // on the reservoir
    double audioCurrent() const                                                                  // on the audio rail
    {
        return (vRest[kBD] ? lrBd.railCurrent() : bd.ck.railCurrent()) + nz.ck.railCurrent()
             + (vRest[kSD] ? lrSd.railCurrent() : sd.ck.railCurrent()) + (vRest[kHH] ? lrHh.railCurrent() : hh.ck.railCurrent())
             + (vRest[kTOM] ? lrTom.railCurrent() : tom.ck.railCurrent()) + (outRest ? lrOut.railCurrent() : out.ck.railCurrent());
    }

    void setRail(double V)
    {
        bd.ck.ext[0] = V; nz.ck.ext[0] = V; sd.ck.ext[0] = V; hh.ck.ext[0] = V; tom.ck.ext[0] = V; out.ck.ext[0] = V;
        for (auto& o : via) o.ck.ext[0] = V;
    }

    // DC operating point of every circuit at rail V (caps open), coupling nodes consistent.
    void solveAllDC(double V)
    {
        setRail(V);
        for (auto* c : { &bd.ck.ext[1], &tom.ck.ext[1], &sd.ck.ext[1], &hh.ck.ext[1] }) *c = 0.0;
        nz.ck.src[nz.iNoise].I = 0.0;
        out.ck.src[out.iInj].I = 0.0;
        // the idle trigger networks' static leakage current is part of the operating point (RmTrigger.h rest())
        for (int tp = 0; tp < 2; ++tp) {
            const double vin[kVoices] = { bd.input(), sd.input(), hh.input(), tom.input() };
            for (int v = 0; v < kVoices; ++v) trig[v].rest(vin[v]);
            bd.ck.src[bd.iTrig].I = trig[kBD].iVoice; sd.ck.src[sd.iTrig].I = trig[kSD].iVoice;
            hh.ck.src[hh.iTrig].I = trig[kHH].iVoice; tom.ck.src[tom.iTrig].I = trig[kTOM].iVoice;
            for (int pass = 0; pass < 2; ++pass) {
                nz.ck.ext[1] = sd.emitter(); nz.ck.ext[2] = hh.emitter();
                nz.ck.solveDC();
                sd.ck.ext[2] = nz.ck.v[NoiseSource::nSD]; hh.ck.ext[2] = nz.ck.v[NoiseSource::nHH];
                sd.ck.solveDC(); hh.ck.solveDC();
            }
            bd.ck.solveDC();
            tom.ck.solveDC();
        }
        out.ck.ext[1] = bd.out(); out.ck.ext[2] = sd.out(); out.ck.ext[3] = hh.out(); out.ck.ext[4] = tom.out();
        out.ck.solveDC();
    }

    template <class CK> static void opCapture(const CK& c, OpVec& o)
    {
        const int nn = int(sizeof(c.v) / sizeof(c.v[0]));
        int k = 0;
        for (int i = 0; i < nn; ++i) o.x[k++] = c.v[i];
        for (int i = 0; i < c.nCap; ++i) o.x[k++] = c.cap[i].vPrev;
        for (int i = 0; i < c.nInd; ++i) { o.x[k++] = c.ind[i].lam; o.x[k++] = c.ind[i].iPrev; }
        o.n = k;
    }
    // add d (laid out as opCapture of a circuit with `nodes` nodes and `caps` capacitors) to the first nodes / caps of c
    template <class CK> static void opAdd(CK& c, const OpVec& d, int nodes, int caps, bool inds)
    {
        int k = 0;
        for (int i = 0; i < nodes; ++i) c.v[i] += d.x[k++];
        for (int i = 0; i < caps; ++i) c.cap[i].vPrev += d.x[k++];
        if (inds) for (int i = 0; i < c.nInd; ++i) { c.ind[i].lam += d.x[k++]; c.ind[i].iPrev += d.x[k++]; }
    }
    template <class CK> static void opAddAll(CK& c, const OpVec& d) { opAdd(c, d, int(sizeof(c.v) / sizeof(c.v[0])), c.nCap, true); }
    // logic load for the DC solution: counter + the astable's mean (on-collector, base drives); the recovery pulses and
    // the clock's phase are left out (only differences between DC solutions are used)
    double logicSteady(double V) const
    {
        return counterCurrent(V) + (V - cv::kClkVsat) / clk.RL + 0.5 * (V - cv::kClkVbeOn) * (1.0 / clk.R1 + 1.0 / clk.R2);
    }
    void ssDcChain(double V)
    {
        ssBd.ck.ext[0] = V; ssNz.ck.ext[0] = V; ssSd.ck.ext[0] = V; ssHh.ck.ext[0] = V; ssTom.ck.ext[0] = V; ssOut.ck.ext[0] = V;
        ssBd.ck.ext[1] = 0.0; ssSd.ck.ext[1] = 0.0; ssHh.ck.ext[1] = 0.0; ssTom.ck.ext[1] = 0.0;
        ssNz.ck.src[ssNz.iNoise].I = 0.0;
        ssOut.ck.src[ssOut.iInj].I = 0.0;
        for (int pass = 0; pass < 2; ++pass) {
            ssNz.ck.ext[1] = ssSd.emitter(); ssNz.ck.ext[2] = ssHh.emitter();
            ssNz.ck.solveDC();
            ssSd.ck.ext[2] = ssNz.ck.v[NoiseSource::nSD]; ssHh.ck.ext[2] = ssNz.ck.v[NoiseSource::nHH];
            ssSd.ck.solveDC(); ssHh.ck.solveDC();
        }
        ssBd.ck.solveDC();
        ssTom.ck.solveDC();
        ssOut.ck.ext[1] = ssBd.out(); ssOut.ck.ext[2] = ssSd.out(); ssOut.ck.ext[3] = ssHh.out(); ssOut.ck.ext[4] = ssTom.out();
        ssOut.ck.solveDC();
    }
    // the DC solution of the whole system (circuits + supply) for the given controls -> opTgt
    void ssSolve(const double* ctl)
    {
        ssNz.setTrims(ctl[0], ctl[1]);
        ssBd.setTrims(ctl[4], ctl[3], ctl[2]);
        ssHh.setVolume(ctl[5]);
        const double sr[4] = { ssBd.seriesR(), ssSd.seriesR(), ssHh.seriesR(), ssTom.seriesR() };
        for (int k = 0; k < 4; ++k) ssOut.setSeries(k, sr[k]);
        ssOut.setVolumeFraction(ctl[7]);
        Supply s = sup;
        s.mix = ctl[9]; s.charge = ctl[8];
        double Va = opCur[6].n > 0 ? opCur[6].x[3] : sup.va, Vr = opCur[6].n > 0 ? opCur[6].x[2] : sup.rail;
        for (int it = 0; it < 8; ++it) {
            ssDcChain(Va);
            const double ia = ssBd.ck.railCurrent() + ssNz.ck.railCurrent() + ssSd.ck.railCurrent() + ssHh.ck.railCurrent()
                            + ssTom.ck.railCurrent() + ssOut.ck.railCurrent();
            s.settle(logicSteady(Vr), ia);
            const bool done = std::fabs(s.va - Va) < 1e-10 && std::fabs(s.rail - Vr) < 1e-10;
            Va = s.va; Vr = s.rail;
            if (done) break;
        }
        opCapture(ssNz.ck, opTgt[0]); opCapture(ssSd.ck, opTgt[1]); opCapture(ssHh.ck, opTgt[2]);
        opCapture(ssBd.ck, opTgt[3]); opCapture(ssTom.ck, opTgt[4]); opCapture(ssOut.ck, opTgt[5]);
        OpVec& u = opTgt[6];
        u.x[0] = s.vcap; u.x[1] = s.vp; u.x[2] = s.rail; u.x[3] = s.va; u.x[4] = s.isrc; u.n = 5;
    }
    void opControls(const Glide* tp, const Glide& vf, const Glide& ch, double mix, double* ctl) const
    {
        for (int k = 0; k < 7; ++k) ctl[k] = tp[k].cur;
        ctl[7] = vf.cur; ctl[8] = ch.cur; ctl[9] = mix;
    }
    bool opMoving() const
    {
        if (sup.mix != sup.mixTarget || volFrac.moving() || charge.moving()) return true;
        for (const auto& g : trimPos) if (g.moving()) return true;
        return false;
    }
    // start a tracking segment of L host samples towards the DC solution at the controls L samples ahead
    void opStart(int L)
    {
        Glide tp[7]; for (int k = 0; k < 7; ++k) tp[k] = trimPos[k];
        Glide vf = volFrac, ch = charge;
        double mix = sup.mix;
        const double mixStep = 1.0 / (kSupplySwitchSec * fs);
        for (int i = 0; i < L; ++i) {
            for (auto& g : tp) g.step(aTrim);
            vf.step(aVol); ch.step(aBat);
            if (mix < sup.mixTarget) { mix += mixStep; if (mix > sup.mixTarget) mix = sup.mixTarget; }
            else if (mix > sup.mixTarget) { mix -= mixStep; if (mix < sup.mixTarget) mix = sup.mixTarget; }
        }
        double ctl[10];
        opControls(tp, vf, ch, mix, ctl);
        double dmax = 0.0;
        for (int k = 0; k < 10; ++k) dmax = std::max(dmax, std::fabs(ctl[k] - opCtl[k]));
        if (dmax < 1e-10) { opLeft = 0; return; }
        for (int k = 0; k < 10; ++k) opCtl[k] = ctl[k];
        ssSolve(ctl);
        const double inv = 1.0 / double(L);
        for (int c = 0; c < 7; ++c) {
            opStp[c].n = opTgt[c].n;
            for (int i = 0; i < opTgt[c].n; ++i) opStp[c].x[i] = (opTgt[c].x[i] - opCur[c].x[i]) * inv;
        }
        opLeft = L;
    }
    // one host sample of the segment: the live state moves with the DC solution
    void opApply()
    {
        opAddAll(nz.ck, opStp[0]); opAddAll(sd.ck, opStp[1]); opAddAll(hh.ck, opStp[2]);
        opAddAll(bd.ck, opStp[3]); opAddAll(tom.ck, opStp[4]); opAddAll(out.ck, opStp[5]);
        const int outNodes = int(sizeof(out.ck.v) / sizeof(out.ck.v[0]));
        for (auto& o : via) opAdd(o.ck, opStp[5], outNodes, out.ck.nCap, false);
        const double* d = opStp[6].x;
        sup.vcap += d[0]; sup.vp += d[1]; sup.rail += d[2]; sup.va += d[3]; sup.isrc += d[4];
        viaRail += d[3];
        if (--opLeft == 0) { for (int c = 0; c < 7; ++c) opCur[c] = opTgt[c]; }
        else for (int c = 0; c < 7; ++c) for (int i = 0; i < opStp[c].n; ++i) opCur[c].x[i] += opStp[c].x[i];
    }
    // after reset: the scratch circuits from the live ones at their DC point, the tracked solution for the controls in force
    void opInit()
    {
        ssBd = bd; ssNz = nz; ssSd = sd; ssHh = hh; ssTom = tom; ssOut = out;
        for (auto& o : opCur) o.n = 0;
        opControls(trimPos, volFrac, charge, sup.mix, opCtl);
        ssSolve(opCtl);
        for (int c = 0; c < 7; ++c) opCur[c] = opTgt[c];
        opLeft = 0;
    }

    // reset(): every circuit at its DC operating point for the present supply, counter at step 0, tails cleared.
    void resetState(bool sequencerToo = true, bool benchStaged = false)
    {
        restClear();
        for (int k = 0; k < 7; ++k) trimPos[k].snap(trimTarget(k));
        tempoPlain.snap(param[kTempo]);
        volFrac.snap(volumeFraction(param[kVolume]));
        charge.snap(param[kBattery] * 0.01);
        sup.mix = sup.mixTarget = param[kSupply] >= 0.5 ? 1.0 : 0.0;
        sup.charge = charge.cur;
        for (auto& t : trig) t.reset();
        buildCircuits();
        if (! benchStaged) { stageUnit = unit; benchStepA(); while (! benchStepB()) {} }
        benchApply();
        setTimesteps();
        applyTrimsToCircuits();
        clk.restart(cv::kRailNominal);
        // operating point at the reference condition -> the adapter's open-circuit voltage (reservoir = 9.00 V at rest)
        double Vr = cv::kRailNominal, Va = cv::kRailNominal, ia = 0.0, il = 0.0;
        for (int it = 0; it < 5; ++it) {
            solveAllDC(Va);
            ia = audioCurrent();
            il = logicCurrent(Vr);
            const double vn = Vr - cv::kDecR * ia;
            if (std::fabs(vn - Va) < 1e-7) break;
            Va = vn;
        }
        sup.adapterVoc = cv::kRailNominal + cv::kAdapterR * (ia + il);
        // the present supply (battery: iterate the operating point against the sagging rail)
        for (int it = 0; it < 6; ++it) {
            double voc, rs, rp;
            sup.sourceThevenin(voc, rs, rp);
            const double vr = voc - (rs + rp) * (ia + il), va = vr - cv::kDecR * ia;
            if (std::fabs(vr - Vr) < 1e-7 && std::fabs(va - Va) < 1e-7) break;
            Vr = vr; Va = va;
            solveAllDC(Va);
            ia = audioCurrent();
            il = logicCurrent(Vr);
        }
        sup.settle(il, ia);
        iLogic = il; iAudio = ia;
        iQuiescent = ia + il;
        setRail(sup.va);
        opInit();
        clk.restart(sup.rail);
        dcOut = out;
        for (auto& o : via) o.copyState(dcOut);
        viaLive = false;
        sPrev = out.sum();
        for (auto& d : dec) d.clear();
        for (auto& l : lastOut) l = 0.0;
        // sequencer (a unit swap keeps it: the counter and the transport are not part of the parts list)
        if (sequencerToo) {
            running = false; runFlag = false; step = 0; soloCount = 0; midiSolo = 0;
            havePrevPpq = false; anchorValid = false; prevKey = -1; intPhase = 0.0; syncPlaying = false;
            lastClockParam = -1.0; lastRhythmParam = -1.0;
        } else {
            clk.restart(sup.rail);
        }
        for (double& e : env) e = 0.0;
        injPh1 = injPh2 = injT = 0.0;
        bypassGain = param[kBypass] >= 0.5 ? 0.0 : 1.0;
        directMix = param[kDirectMode] >= 0.5 ? 1.0 : 0.0;
    }

    // CLEAN direct calibration: small-signal transimpedance of the main stage from S to the jack at 1 kHz, VOLUME 100 %,
    // default trims, measured on a scratch copy (not real time).
    void calibrateClean()
    {
        // the stage's small-signal transimpedance from S to the AMP input at 1 kHz, VOLUME 100 %, default trims, at the
        // settled operating point (complex nodal solve on a scratch copy; bounded, allocation-free)
        // (the voice branches as their series resistors to AC ground: the match holds best across the voices' bands; the
        // true branch impedances would raise the 1 kHz figure by 2.9 dB and put HH +3.2 dB over the main)
        const std::complex<double> jw(0.0, 2.0 * 3.14159265358979323846 * 1000.0);
        OutputStage s = dcOut;
        s.setVolumeFraction(1.0);
        zT = s.ck.transfer(jw, OutputStage::nS, OutputStage::nAmp).real();
        volMaxGain = volumeDivider(1.0);
    }

    double volumeDivider(double a) const
    {
        const double endBot = cv::kPotEnd * (a < 1e-3 ? a * 1e3 : 1.0);
        const double rt = out.potOhms * (1.0 - a) + cv::kPotEnd, rb = out.potOhms * a + endBot + 1e-3;
        const double rl = rb * cv::kJackLoad / (rb + cv::kJackLoad);
        return rl / (rt + rl);
    }

    void configureRate(int idx, bool keepState)
    {
        restClear();
        osIdx = idx;
        M = osFactor(idx);
        fsInt = fs * M;
        setTimesteps();
        for (int k = 0; k < 1 + kVoices; ++k) {
            dec[k].configure(M, fs);
            if (keepState) dec[k].prime(lastOut[k]); else dec[k].clear();
        }
        nint.configure(M, fs);
        latency = int(std::floor(dec[0].groupDelay(1000.0, fs, M) + 0.5));
    }

    // -----------------------------------------------------------------------------------------------------------------
    // hits
    double lineWidthSamples() const
    {
        if (freeMode) return clk.halfPeriod(0, sup.rail, 0.05) * fs;          // the clock line's low half (side A)
        return 0.5 * stepSamples();
    }
    double hostBpm = 120.0;
    double stepSamples() const
    {
        const int spb = pattern().stepsPerBeat > 0 ? pattern().stepsPerBeat : 4;
        return 60.0 * fs / (hostBpm * double(spb));
    }

    void fire(std::uint32_t voices, double t, double w, double ampScale = 1.0)
    {
        const double E = (sup.rail - cv::kTrgVsat) * ampScale;
        for (int v = 0; v < kVoices; ++v) {
            if (! (voices & (1u << v))) continue;
            trig[v].schedule(t, E, w);
            lastHit[v] = std::uint64_t(std::ceil(t - 1e-9) < 0.0 ? 0.0 : std::ceil(t - 1e-9));
        }
    }

    std::uint32_t stepVoices(const Pattern& p, int s) const
    {
        std::uint32_t m = 0;
        if (s < 0 || s >= p.length) return 0;
        for (int v = 0; v < kVoices; ++v) if (p.hits[v] & (1u << s)) m |= (1u << v);
        return m;
    }

    // a clock edge at absolute time t; syncStep >= 0 = the host-derived step (SYNC)
    // SYNC grid at quarter-note position ppq for pattern p: the step's key (bar + step), index, boundary ppq, position
    void syncGrid(const Pattern& p, double ppq, double barAnchor, double barLen, long long& key, int& pstep, double& boundary,
                  double& inBar) const
    {
        const int spb = p.stepsPerBeat > 0 ? p.stepsPerBeat : 4;
        const double rel = ppq - barAnchor;
        const double barIdx = std::floor(rel / barLen + 1e-9);
        const double barStart = barAnchor + barIdx * barLen;
        inBar = (ppq - barStart) * double(spb);
        const long long sIn = (long long)std::floor(inBar + 1e-7);
        key = (long long)std::llround(barStart * 4096.0) * 64 + sIn;
        pstep = int(sIn % (long long)(p.length > 0 ? p.length : 16));
        boundary = barStart + double(sIn) / double(spb);
    }
    const Pattern* keyPattern = nullptr;     // the pattern prevKey was computed on

    void clockEdge(double t, int syncStep)
    {
        std::uint32_t voices = 0;
        const Pattern& p = pattern();
        if (running) {
            if (syncStep >= 0) step = syncStep;
            else {
                int nx = step + 1;
                if (nx == int(p.length)) nx = 0;
                if (nx >= modulusFor(p.length)) nx = 0;
                step = nx;
            }
            voices |= stepVoices(p, step);
        }
        if (soloHeld) {
            const int div = param[kSoloRate] < 0.5 ? 4 : (param[kSoloRate] < 1.5 ? 2 : 1);
            if (soloCount % div == 0) voices |= (1u << kBD) | (1u << kSD);
            ++soloCount;
        }
        if (voices) fire(voices, t, lineWidthSamples());
    }

    // ---- rest (CPU pass, review pass 2) -----------------------------------------------------------------------------
    // A circuit at rest is stepped by its exact small-signal model (mna::LinRest) instead of its Newton solve.
    //   Voice v rests when: no trigger edge pending and every line idle, its trigger networks on their resting step for
    //   kRestQuietSec, no control moving (glide, operating-point tracking, a resistor written), and every junction of
    //   the voice (and the diode of each of its trigger networks) within the range where the linearisation's neglected
    //   term stays below kRestErrI (at entry with a margin of 2, then after every step). The model is built at the
    //   voice's DC operating point for the inputs of the entry step (a copy, solveDC) and driven by the deviations of
    //   every input: the summing node S, the audio rail, the noise at a gate's emitter, the trigger networks' current
    //   (the networks themselves stepped by their own linearisation, VoiceTrigger::restStep).
    //   The output stage rests (same rule) while all four voices rest, a VIA stage while its voice rests.
    //   Wake (state written back into the circuit, Newton from that step on): a trigger edge or line, a control
    //   movement, a port leaving its range, the output stage's / VIA stage's voices waking, the test injection, VIA
    //   off, a reset, an OS change, prepare(). Decided per internal sample from the engine's state only: block
    //   boundaries play no part.
    // Never at rest: the noise source (it is never quiet; its state carries ~300 ms of memory, so it cannot be skipped
    // and rejoined exactly), the supply, the clock, counter and sequencer, the shadows (direct-out isolation).
#ifndef RM_CPU_REST
#define RM_CPU_REST 1                                     // build switch for A/B measurements only (the product: 1)
#endif
#ifndef RM_REST_ERRI
#define RM_REST_ERRI 2.0e-11
#endif
    static constexpr double kRestErrI = RM_REST_ERRI;     // A: largest neglected junction / inductor current term
    static constexpr double kRestErrITrig = 1.0e-15;      // A: the same for the trigger diodes (into the voice input)
    static constexpr double kRestEnterMargin = 0.5;       // entry: every port within half its range
    static constexpr double kRestQuietSec = 0.010;        // the voice's trigger networks resting this long before a probe
    static constexpr double kRestRetrySec = 0.050;        // a failed probe is retried after this
    mna::LinRest<BassDrum::kN, 2> lrBd;
    mna::LinRest<Gate::kN, 3> lrSd, lrHh;
    mna::LinRest<Tom::kN, 2> lrTom;
    mna::LinRest<OutputStage::kN, 5> lrOut;               // the output stage, when all four voices rest
    mna::LinRest<ViaStage::kN, 2> lrVia[kVoices];         // a VIA stage, when its voice rests (VIA directs on)
    bool vRest[kVoices] = {}, outRest = false, viaRest[kVoices] = {};
    int vQuiet[kVoices] = {}, vWait[kVoices] = {}, restCount = 0, outWait = 0, viaWait[kVoices] = {};
    bool restAllowed = RM_CPU_REST != 0;
    bool restKick = false;                                // a circuit value changed since the last internal sample
    long long restHeldSamples = 0, restEntries = 0, restWakes = 0, restProbes = 0;   // statistics (tests): voice-samples

    template <class Vc, class L>
    bool restProbeVoice(const Vc& voice, L& lr, bool gate, int v, int inNode)
    {
        ++restProbes;
        if (! trig[v].restBuild(voice.ck.v[inNode], 1.0 / fsInt, kRestErrITrig, kRestEnterMargin)) return false;
        Vc c = voice;
        if (! c.ck.solveDC()) return false;
        const int drv[3] = { mna::extNode(1), mna::kRail, mna::extNode(2) };
        if (! lr.build(c.ck, drv, gate ? 3 : 2, voice.iTrig, kRestErrI)) return false;
        lr.initFrom(voice.ck);
        if (! lr.portsOk(kRestEnterMargin)) return false;
        trig[v].linOn = true;
        return true;
    }
    bool restProbeOut()
    {
        ++restProbes;
        OutputStage c = out;
        if (! c.ck.solveDC()) return false;
        const int drv[5] = { mna::kRail, mna::extNode(1), mna::extNode(2), mna::extNode(3), mna::extNode(4) };
        if (! lrOut.build(c.ck, drv, 5, -1, kRestErrI)) return false;
        lrOut.initFrom(out.ck);
        return lrOut.portsOk(kRestEnterMargin);
    }
    void restWake(int v)
    {
        if (! vRest[v]) return;
        trig[v].restWriteBack();
        switch (v) {
            case kBD: lrBd.writeBack(bd.ck); break;
            case kSD: lrSd.writeBack(sd.ck); break;
            case kHH: lrHh.writeBack(hh.ck); break;
            default: lrTom.writeBack(tom.ck); break;
        }
        vRest[v] = false; vQuiet[v] = 0; vWait[v] = 0; --restCount; ++restWakes;
    }
    void restWakeOut()
    {
        if (! outRest) return;
        lrOut.writeBack(out.ck);
        outRest = false; outWait = 0; ++restWakes;
    }
    bool restProbeVia(int v)
    {
        ++restProbes;
        ViaStage c = via[v];
        if (! c.ck.solveDC()) return false;
        const int drv[2] = { mna::kRail, mna::extNode(1 + v) };
        if (! lrVia[v].build(c.ck, drv, 2, -1, kRestErrI)) return false;
        lrVia[v].initFrom(via[v].ck);
        return lrVia[v].portsOk(kRestEnterMargin);
    }
    void restWakeVia(int v)
    {
        if (! viaRest[v]) return;
        lrVia[v].writeBack(via[v].ck);
        viaRest[v] = false; viaWait[v] = 0; ++restWakes;
    }
    void restWakeAll() { restWakeOut(); for (int v = 0; v < kVoices; ++v) { restWakeVia(v); restWake(v); } }
    void restClear()
    {
        restWakeAll();
        for (int v = 0; v < kVoices; ++v) { vQuiet[v] = 0; vWait[v] = 0; viaWait[v] = 0; }
        outWait = 0; restKick = false;
    }
    double outJack() const { return outRest ? lrOut.nodeAbs(OutputStage::nAmp) : out.jack(); }
    double outSum() const { return outRest ? lrOut.nodeAbs(OutputStage::nS) : out.sum(); }
    double viaSum(int v) const { return viaRest[v] ? lrVia[v].nodeAbs(ViaStage::nS) : via[v].sum(); }
    // the voices' outputs / nodes as the circuits would have them (tests, probes)
    double voiceNode(int v, int n) const
    {
        switch (v) {
            case kBD: return vRest[v] ? lrBd.nodeAbs(n) : bd.ck.v[n];
            case kSD: return vRest[v] ? lrSd.nodeAbs(n) : sd.ck.v[n];
            case kHH: return vRest[v] ? lrHh.nodeAbs(n) : hh.ck.v[n];
            default: return vRest[v] ? lrTom.nodeAbs(n) : tom.ck.v[n];
        }
    }
    double voiceOut(int v) const
    {
        static const int outN[kVoices] = { BassDrum::nO, Gate::nH2, Gate::nH2, Tom::nO };
        return voiceNode(v, outN[v]);
    }
    // after an internal sample: resting voices leave when a port left its range; quiet voices are probed and enter
    void restAfterStep(int m, bool viaOn)
    {
        const bool kicked = restKick;
        restKick = false;
        for (int v = 0; v < kVoices; ++v) {
            if (! vRest[v]) continue;
            ++restHeldSamples;
            bool ok = trig[v].restOk();
            if (ok) switch (v) {
                case kBD: ok = lrBd.portsOk(); break;
                case kSD: ok = lrSd.portsOk(); break;
                case kHH: ok = lrHh.portsOk(); break;
                default: ok = lrTom.portsOk(); break;
            }
            if (! ok) { restWake(v); vWait[v] = int(kRestRetrySec * fsInt); }
        }
        if (outRest) {
            ++restHeldSamples;
            if (! lrOut.portsOk()) { restWakeOut(); outWait = int(kRestRetrySec * fsInt); }
        }
        for (int v = 0; v < kVoices; ++v)
            if (viaRest[v]) {
                ++restHeldSamples;
                if (! lrVia[v].portsOk()) { restWakeVia(v); viaWait[v] = int(kRestRetrySec * fsInt); }
            }
        if (! restAllowed || m < 0 || kicked || glideActive || opLeft != 0) {
            for (int v = 0; v < kVoices; ++v) vQuiet[v] = 0;
            return;
        }
        for (int v = 0; v < kVoices; ++v) {
            if (vRest[v]) continue;
            if (! trig[v].atRest()) { vQuiet[v] = 0; continue; }
            if (vQuiet[v] < int(kRestQuietSec * fsInt)) { ++vQuiet[v]; continue; }
            if (vWait[v] > 0) { --vWait[v]; continue; }
            bool ok = false;
            switch (v) {
                case kBD: ok = restProbeVoice(bd, lrBd, false, v, BassDrum::nB); break;
                case kSD: ok = restProbeVoice(sd, lrSd, true, v, Gate::nEnv); break;
                case kHH: ok = restProbeVoice(hh, lrHh, true, v, Gate::nEnv); break;
                default: ok = restProbeVoice(tom, lrTom, false, v, Tom::nB); break;
            }
            if (ok) { vRest[v] = true; ++restCount; ++restEntries; }
            else vWait[v] = int(kRestRetrySec * fsInt);
        }
        // the output stage: when every voice rests and no test injection runs
        if (! outRest && restCount == kVoices && inj.a1 == 0.0 && inj.a2 == 0.0) {
            if (outWait > 0) --outWait;
            else if (restProbeOut()) { outRest = true; ++restEntries; }
            else outWait = int(kRestRetrySec * fsInt);
        }
        // a VIA stage: when its voice rests (VIA directs running)
        if (viaOn && viaLive)
            for (int v = 0; v < kVoices; ++v) {
                if (viaRest[v] || ! vRest[v]) continue;
                if (viaWait[v] > 0) --viaWait[v];
                else if (restProbeVia(v)) { viaRest[v] = true; ++restEntries; }
                else viaWait[v] = int(kRestRetrySec * fsInt);
            }
    }

    // One internal sample of the whole analog model (supply, triggers, noise, gates, BD, TOM, output stage, direct outs);
    // writes ibuf[*][m] when m >= 0.
    void analogStep(double T, double noiseUnit, double t0, double t1, double secPerHost, bool wantDirect, bool viaOn, double vg, int m)
    {
        const double V = sup.step(T, iLogic, iAudio, 1.0 / kSupplySwitchSec);
        setRail(sup.va);
        const double V_a = sup.va;
        viaRail += (V_a - viaRail) * (T / kViaRailSec);
        for (auto& o : via) o.ck.ext[0] = viaRail;
        // rest: a resting voice wakes before its triggers advance (edge pending) or when a control moves
        if (restCount > 0) {
            const bool all = restKick || glideActive || opLeft != 0;
            for (int v = 0; v < kVoices; ++v) if (vRest[v] && (all || trig[v].anyPending())) restWake(v);
            if (outRest && (all || restCount < kVoices || inj.a1 != 0.0 || inj.a2 != 0.0)) restWakeOut();
            for (int v = 0; v < kVoices; ++v) if (viaRest[v] && (all || ! vRest[v] || ! viaOn)) restWakeVia(v);
        }
        // triggers (a resting voice's networks: their small-signal step, its input node from its small-signal model)
        if (vRest[kBD]) trig[kBD].restStep(lrBd.nodeAbs(BassDrum::nB)); else trig[kBD].advance(t0, t1, secPerHost, bd.input());
        if (vRest[kSD]) trig[kSD].restStep(lrSd.nodeAbs(Gate::nEnv)); else trig[kSD].advance(t0, t1, secPerHost, sd.input());
        if (vRest[kHH]) trig[kHH].restStep(lrHh.nodeAbs(Gate::nEnv)); else trig[kHH].advance(t0, t1, secPerHost, hh.input());
        if (vRest[kTOM]) trig[kTOM].restStep(lrTom.nodeAbs(Tom::nB)); else trig[kTOM].advance(t0, t1, secPerHost, tom.input());
        // noise source
        nz.ck.ext[1] = vRest[kSD] ? lrSd.nodeAbs(Gate::nE) : sd.emitter();
        nz.ck.ext[2] = vRest[kHH] ? lrHh.nodeAbs(Gate::nE) : hh.emitter();
        nz.drawNoise(fs, noiseUnit);
        nz.ck.step();
        // gates
        sd.ck.ext[1] = sPrev; sd.ck.ext[2] = nz.ck.v[NoiseSource::nSD];
        if (vRest[kSD]) { const double du[3] = { sPrev - lrSd.extOp[0], V_a - lrSd.extOp[1], sd.ck.ext[2] - lrSd.extOp[2] }; lrSd.step(du, trig[kSD].iVoice); }
        else { sd.ck.src[sd.iTrig].I = trig[kSD].iVoice; sd.ck.step(); }
        hh.ck.ext[1] = sPrev; hh.ck.ext[2] = nz.ck.v[NoiseSource::nHH];
        if (vRest[kHH]) { const double du[3] = { sPrev - lrHh.extOp[0], V_a - lrHh.extOp[1], hh.ck.ext[2] - lrHh.extOp[2] }; lrHh.step(du, trig[kHH].iVoice); }
        else { hh.ck.src[hh.iTrig].I = trig[kHH].iVoice; hh.ck.step(); }
        // BD, TOM
        bd.ck.ext[1] = sPrev;
        if (vRest[kBD]) { const double du[2] = { sPrev - lrBd.extOp[0], V_a - lrBd.extOp[1] }; lrBd.step(du, trig[kBD].iVoice); }
        else { bd.ck.src[bd.iTrig].I = trig[kBD].iVoice; bd.ck.step(); }
        tom.ck.ext[1] = sPrev;
        if (vRest[kTOM]) { const double du[2] = { sPrev - lrTom.extOp[0], V_a - lrTom.extOp[1] }; lrTom.step(du, trig[kTOM].iVoice); }
        else { tom.ck.src[tom.iTrig].I = trig[kTOM].iVoice; tom.ck.step(); }
        // shared output stage
        const double vo[kVoices] = { vRest[kBD] ? lrBd.nodeAbs(BassDrum::nO) : bd.out(), vRest[kSD] ? lrSd.nodeAbs(Gate::nH2) : sd.out(),
                                     vRest[kHH] ? lrHh.nodeAbs(Gate::nH2) : hh.out(), vRest[kTOM] ? lrTom.nodeAbs(Tom::nO) : tom.out() };
        for (int v = 0; v < kVoices; ++v) out.ck.ext[1 + v] = vo[v];
        // what S (as the voices saw it) leaked into each voice's output node; the direct outs use the rest
        const double dRail = V_a - vaOp - (opCur[6].x[3] - opVaSnap);     // the hits' rail movement, not the tracked one
        shBd.stepFast(sPrev, dRail); shSd.stepFast(sPrev, dRail); shHh.stepFast(sPrev, dRail); shTom.stepFast(sPrev, dRail);
        voIso[0] = vo[0] - shBd.node(BassDrum::nO);
        voIso[1] = vo[1] - shSd.node(Gate::nH2);
        voIso[2] = vo[2] - shHh.node(Gate::nH2);
        voIso[3] = vo[3] - shTom.node(Tom::nO);
        double viaOwn[kVoices] = {};
        if (wantDirect && viaOn) {
            // each VIA instance's node of the previous sample, as each voice's own S
            svBd.stepFast(viaSum(0), 0.0); svSd.stepFast(viaSum(1), 0.0); svHh.stepFast(viaSum(2), 0.0); svTom.stepFast(viaSum(3), 0.0);
            viaOwn[0] = svBd.node(BassDrum::nO); viaOwn[1] = svSd.node(Gate::nH2);
            viaOwn[2] = svHh.node(Gate::nH2); viaOwn[3] = svTom.node(Tom::nO);
        }
        double iInj = 0.0;
        if (inj.a1 != 0.0 || inj.a2 != 0.0) {
            double f1 = inj.f1;
            if (inj.sweepSeconds > 0.0 && inj.f1End > 0.0) f1 = inj.f1 * std::pow(inj.f1End / inj.f1, clampd(injT / inj.sweepSeconds, 0.0, 1.0));
            injPh1 += f1 * T; injPh1 -= std::floor(injPh1);
            injPh2 += inj.f2 * T; injPh2 -= std::floor(injPh2);
            injT += T;
            iInj = (inj.a1 * std::sin(6.283185307179586 * injPh1) + inj.a2 * std::sin(6.283185307179586 * injPh2)) / cv::kInjR;
        }
        out.ck.src[out.iInj].I = iInj;
        if (outRest) {
            const double du[5] = { V_a - lrOut.extOp[0], vo[0] - lrOut.extOp[1], vo[1] - lrOut.extOp[2], vo[2] - lrOut.extOp[3], vo[3] - lrOut.extOp[4] };
            lrOut.step(du, 0.0);
        } else out.ck.step();
        if (m >= 0) ibuf[0][m] = outJack() / cv::kVoltsFullScale;
        // direct outs
        if (wantDirect) {
            for (int v = 0; v < kVoices; ++v) {
                double clean = 0.0, viaV = 0.0;
                if (directMix < 1.0) clean = voIso[v] * invSeriesR[v] * zT * vg * (1.0 / cv::kVoltsFullScale);   // CPU pass: reciprocals
                if (viaOn) {
                    ViaStage& o = via[v];
                    o.ck.ext[1 + v] = voIso[v] + viaOwn[v];
                    o.ck.src[o.iInj].I = 0.0;
                    if (viaRest[v]) {
                        const double du[2] = { viaRail - lrVia[v].extOp[0], o.ck.ext[1 + v] - lrVia[v].extOp[1] };
                        lrVia[v].step(du, 0.0);
                        viaV = lrVia[v].nodeAbs(ViaStage::nAmp) / cv::kVoltsFullScale;
                    } else {
                        o.ck.step();
                        viaV = o.jack() / cv::kVoltsFullScale;
                    }
                }
                if (m >= 0) ibuf[1 + v][m] = (1.0 - directMix) * clean + directMix * viaV;
            }
        }
        // rail load for the next internal sample
        double il = logicCurrent(V);
        for (const auto& t : trig) il += t.lineCurrent;
        iLogic = il;
        iAudio = audioCurrent();
        sPrev = outSum();
        restAfterStep(m, wantDirect && viaOn);
    }

    // operating-point snapshot of the voices and fresh shadows (after reset / settle; the voices are at rest)
    void snapshotVoices()
    {
        bdOp = bd; sdOp = sd; hhOp = hh; tomOp = tom;
        vaOp = sup.va; viaRail = sup.va;
        opVaSnap = opCur[6].x[3];
        shBd.valid = shSd.valid = shHh.valid = shTom.valid = false;
        refreshShadows();
        shBd.clear(); shSd.clear(); shHh.clear(); shTom.clear();
    }
    // rebuild a shadow when its voice's resistors (trims) or time step (OS) changed; companion states are kept
    void refreshShadows()
    {
        if (shBd.stale(bd.ck)) shBd.build(bdOp.ck, bd.ck, mna::extNode(1), mna::kRail);
        if (shSd.stale(sd.ck)) shSd.build(sdOp.ck, sd.ck, mna::extNode(1), mna::kRail);
        if (shHh.stale(hh.ck)) shHh.build(hhOp.ck, hh.ck, mna::extNode(1), mna::kRail);
        if (shTom.stale(tom.ck)) shTom.build(tomOp.ck, tom.ck, mna::extNode(1), mna::kRail);
    }

    // Off-line settle (prepare / reset; not real time): run the analog model with no hits so the noise-loaded bias points,
    // the coupling capacitors and the supply reach their running state; then the stage state is the one the VIA instances
    // and the CLEAN calibration start from.
    //   phase A: `seconds` at the internal rate divided by a power of two down to <= 96 kHz (never below the host rate),
    //            the noise drawn white at that rate with the host-rate variance per sample (the variance is what moves the
    //            bias points; the state is continuous-time, the companions are re-stamped for the real rate afterwards);
    //   phase B: kSettleFullSec at the real internal rate with the noise interpolator and the decimators running.
    void settleOffline(double seconds)
    {
        const bool allowed = restAllowed;
        restAllowed = false; restClear();
        int k = 1;
        while (fsInt / double(k) > 96000.0 + 1.0 && k < M) k *= 2;
        const double rate = fsInt / double(k), Ta = 1.0 / rate;
        bd.ck.setTimestep(Ta); nz.ck.setTimestep(Ta); sd.ck.setTimestep(Ta, cv::kSD.warpHz); hh.ck.setTimestep(Ta, cv::kHH.warpHz);
        tom.ck.setTimestep(Ta, cv::kTomWarpHz); out.ck.setTimestep(Ta);
        const long n = long(seconds * rate);
        for (long i = 0; i < n; ++i) analogStep(Ta, nz.gauss(), -2.0, -1.0, 1.0 / fs, false, false, 1.0, -1);
        setTimesteps();
        const double T = 1.0 / fsInt;
        const long nb = long(kSettleFullSec * fs);
        for (long j = 0; j < nb; ++j) {
            nint.process(nz.gauss(), nbuf, M);
            for (int m = 0; m < M; ++m) analogStep(T, nbuf[m], -2.0, -1.0, 1.0 / fs, true, false, 1.0, m);
            for (int v = 0; v < 1 + kVoices; ++v) lastOut[v] = dec[v].process(ibuf[v], M);
        }
        snapshotVoices();
        dcOut = out;
        for (auto& o : via) o.copyState(out);
        viaLive = false;
        restAllowed = allowed;
    }

    void startFree(double t)      // START (FREE): counter to step 1, clock phase restarted, step 1 sounds now
    {
        step = 0;
        clk.restart(sup.rail);
        if (running) fire(stepVoices(pattern(), 0), t, lineWidthSamples());
    }

    void setSolo(bool held)
    {
        if (held && ! soloHeld) soloCount = 0;
        soloHeld = held;
    }

    // -----------------------------------------------------------------------------------------------------------------
    void process(const HostInfo& host, const Event* events, int numEvents, float* const* main, float* const* direct, int numSamples);
    void publishDisplay(double peak);
    void probe(int id, double value)
    {
        if (probeBuf[id] != nullptr && probeN[id] < probeCap[id]) probeBuf[id][probeN[id]++] = float(value);
    }
};

} // namespace detail

struct Engine::Impl : detail::EngineCore {};
using detail::EngineCore;

// =====================================================================================================================
void EngineCore::process(const HostInfo& host, const Event* events, int numEvents, float* const* mainOut,
                           float* const* direct, int numSamples)
{
    if (! prepared || numSamples <= 0) { publishDisplay(-120.0); return; }
    // unit change requested by setUnitSeed() (rev 4, real-time safe, staged): fade out, swap the parts and solve the new
    // operating point (bounded), run muted while the new unit settles, fade in. See ALGO_NOTES 3.13.
    if (swapRequested && swapPhase == 0) { swapPhase = 1; swapRequested = false; }
    // staged work of a unit swap, one bounded step per block while the output is muted (the old parts keep running):
    // 5 = BD offsets + tempo calibration of the new parts, 6 = BD ceiling (one bisection step per block, <= 15 blocks),
    // 7 = the new parts, their operating point and the CLEAN calibration; then 2 = muted settle in real time
    if (swapPhase == 5) { benchStepA(); swapPhase = 6; }
    else if (swapPhase == 6) { if (benchStepB()) swapPhase = 7; }
    else if (swapPhase == 7) {
        unit = stageUnit;
        seed = stageSeed;
        resetState(false, true);
        configureRate(osIdx, false);
        snapshotVoices();
        calibrateClean();
        swapPhase = 2;
        swapCount = long(kSwapSettleSec * fs);
    }
    lastNonRealtime = host.nonRealtime;

    // ---- block start: user patterns (SPSC triple buffer) ----
    if (mid.load(std::memory_order_acquire) & 4) {
        const int prev = mid.exchange(front, std::memory_order_acq_rel);
        front = prev & 3;
        for (auto& p : ub[front]) {
            if (p.length < 1) p.length = 1;
            if (p.length > kMaxSteps) p.length = kMaxSteps;
            if (p.stepsPerBeat < 1 || p.stepsPerBeat > 8) p.stepsPerBeat = 4;
        }
    }

    // ---- oversampling for this block (OS01: playback vs render) ----
    const int wantIdx = host.nonRealtime ? int(param[kOsRender] + 0.5) : int(param[kOsPlay] + 0.5);
    if (wantIdx != osIdx) configureRate(wantIdx, true);
    refreshShadows();                                   // trims / OS moved since the last block: re-linearise

    hostBpm = host.bpm > 1.0 ? host.bpm : 120.0;
    const double dq = hostBpm / (60.0 * fs);                // quarter notes per host sample
    const bool hostRolling = host.playing && host.ppqValid;

    // ---- block-start parameter actions (time = sample 0) ----
    if (param[kRhythm] != lastRhythmParam) {            // only on change: a MIDI select (event) is not undone by a stale value
        lastRhythmParam = param[kRhythm];
        rhythm = int(clampd(param[kRhythm], 0.0, 5.0) + 0.5);
    }
    bank = param[kBank] >= 0.5 ? 1 : 0;
    const bool runP = param[kRun] >= 0.5;
    const bool wantFree = param[kClock] >= 0.5;
    // START / STOP arriving as events in this block (rev 4 kEvStart / kEvStop; the shell's kEvRestart with a RUN flip):
    // the RUN parameter's change then takes effect at the event's offset, not at sample 0 ("silent before it").
    bool startEvent = false, stopEvent = false;
    for (int i = 0; i < numEvents; ++i) {
        if (events[i].type == kEvStart || events[i].type == kEvRestart) startEvent = true;
        if (events[i].type == kEvStop) stopEvent = true;
    }
    bool startAtZero = false;
    const bool enteredFree = wantFree && (! freeMode || lastClockParam < 0.0);
    if (wantFree != freeMode || lastClockParam < 0.0) { havePrevPpq = false; anchorValid = false; }
    freeMode = wantFree;
    lastClockParam = param[kClock];
    if (runP != runFlag) {
        if (runP && ! startEvent) { runFlag = true; if (freeMode) startAtZero = true; }
        else if (! runP && ! stopEvent) runFlag = false;
    } else if (enteredFree && runFlag) {
        startAtZero = true;                                   // entering FREE with RUN on = START
    }
    const bool soloP = param[kSolo] >= 0.5;
    if (soloP != soloParam) soloParam = soloP;
    const bool directVia = param[kDirectMode] >= 0.5;
    const bool velMode = param[kVelocity] >= 0.5;
    sup.mixTarget = param[kSupply] >= 0.5 ? 1.0 : 0.0;
    {
        bool changed = false;
        for (int k = 0; k < 7; ++k) changed |= trimPos[k].setBlockTarget(trimTarget(k), numSamples);
        tempoPlain.setBlockTarget(param[kTempo], numSamples);
        changed |= volFrac.setBlockTarget(volumeFraction(param[kVolume]), numSamples);
        changed |= charge.setBlockTarget(param[kBattery] * 0.01, numSamples);
        if (changed || tempoPlain.moving() || sup.mix != sup.mixTarget) glideActive = true;
    }
    const double bypassTarget = param[kBypass] >= 0.5 ? 0.0 : 1.0;

    const double bypassStep = 1.0 / (kBypassSec * fs);
    const double directStep = 1.0 / (kDirectXfadeSec * fs);
    const double envRel = std::exp(-1.0 / (kEnvRelease * fs));
    const double T = 1.0 / fsInt;
    const double invM = 1.0 / double(M);
    const double secPerHost = 1.0 / fs;
    const double absBase = double(sampleClock);
    const bool wantDirect = direct != nullptr;

    // bar length (quarter notes) and bar anchor for SYNC
    double barLen = host.timeSigDen > 0 ? double(host.timeSigNum) * 4.0 / double(host.timeSigDen) : 4.0;
    if (! (barLen > 0.0)) barLen = 4.0;
    double barAnchor = host.barStartPpq;
    if (! (barAnchor <= host.ppqAtBlockStart + 1e-9) || host.ppqAtBlockStart - barAnchor > barLen * 64.0)
        barAnchor = std::floor(host.ppqAtBlockStart / barLen) * barLen;

    // host transport (SYNC): the ppq of every sample is taken from an anchor (ppq, absolute sample, tempo) that is kept
    // while the host's transport is contiguous, so the step edges do not depend on how the host cuts its blocks.
    if (! freeMode && hostRolling) {
        bool contiguous = false;
        if (anchorValid) {
            const double expected = anchorPpq + (absBase - anchorSample) * anchorDq;
            contiguous = std::fabs(host.ppqAtBlockStart - expected) <= 0.5 * dq + 1e-9;
            if (contiguous && std::fabs(dq - anchorDq) > 1e-12 * dq) {      // tempo change: re-anchor at the expected ppq
                anchorPpq = expected; anchorSample = absBase; anchorDq = dq;
            }
        }
        if (! contiguous) {
            anchorPpq = host.ppqAtBlockStart; anchorSample = absBase; anchorDq = dq; anchorValid = true;
            havePrevPpq = false;                                              // jump, loop or start
        }
    } else {
        anchorValid = false;
        havePrevPpq = false;
    }
    double peak = 0.0;
    int ev = 0;
    double edgesBuf[8];

    for (int n = 0; n < numSamples; ++n) {
        const double tN = absBase + double(n);           // time of host sample n (end of its interval)

        // ---- smoothed physical positions ----
        // CPU pass: the circuits' resistances are re-applied only when a smoothed position moved (applying unchanged
        // positions writes the same values: bit-identical); resetState() and the swap apply them themselves
        // operating-point tracking (review pass 1), then the glided physical positions
        bool moved = false;
        if (glideActive) {                                // nothing to do while every control rests
            if (restCount > 0) restWakeAll();             // rest: the tracking below moves the circuits' states
            if (opLeft == 0 && opMoving()) opStart(std::max(1, int(kOpSegmentSec * fs)));
            if (opLeft > 0) opApply();
            for (auto& s : trimPos) { const double o = s.cur; s.step(aTrim); moved |= s.cur != o; }
            { const double o = tempoPlain.cur; tempoPlain.step(aTempo); moved |= tempoPlain.cur != o; }
            { const double o = volFrac.cur; volFrac.step(aVol); moved |= volFrac.cur != o; }
            charge.step(aBat);
            glideActive = opLeft > 0 || opMoving() || tempoPlain.moving();
        }
        sup.charge = charge.cur;
        if (moved || trimsDirty) { applyTrimsToCircuits(); trimsDirty = false; }

        // ---- 1. events at offset n and block-start actions (time tN) ----
        // Review pass 4: the events at offset n are applied BEFORE the sequencer evaluates the steps that fall on
        // sample n (its interval (n-1, n]): a START / STOP / SOLO note / rhythm select on a step boundary sample governs
        // the step at that sample, as one sample earlier does. A pad (kEvTrigger) strikes at n as before.
        running = freeMode ? runFlag : (runFlag && hostRolling);
        bool restarted = false;                          // FREE clock restarted at n: its phase starts at n
        if (n == 0 && startAtZero) { startFree(tN); restarted = true; }
        while (ev < numEvents && events[ev].offset <= n) {
            const Event& e = events[ev++];
            switch (e.type) {
                case kEvTrigger:
                    if (e.voice < kVoices) {
                        const double vel = velMode ? clampd(double(e.value), 0.0, 1.0) : 1.0;
                        if (vel > 0.0) fire(1u << e.voice, tN, padWidthSec * fs, vel);
                    }
                    break;
                case kEvSoloOn: ++midiSolo; break;
                case kEvSoloOff: if (midiSolo > 0) --midiSolo; break;
                case kEvSelectRhythm: if (e.voice < kNumRhythms) rhythm = e.voice; break;
                case kEvRestart:
                case kEvStart:
                    if (e.type == kEvStart || runP) runFlag = true;
                    running = freeMode ? runFlag : (runFlag && hostRolling);
                    if (freeMode) { startFree(tN); restarted = true; }
                    break;
                case kEvStop:
                    runFlag = false;
                    running = false;
                    break;
                default: break;
            }
        }
        setSolo(soloParam || midiSolo > 0);
        if (step >= pattern().length && ! freeMode) step = step % (pattern().length > 0 ? pattern().length : 16);

        // ---- 2. sequencer over (n-1, n] ----
        if (freeMode) {
            if (! restarted) {
                const int ne = clk.advance(secPerHost, sup.rail, edgesBuf, 8);
                for (int k = 0; k < ne; ++k) clockEdge(tN - 1.0 + edgesBuf[k] * fs, -1);
            }
        } else if (hostRolling) {
            const Pattern& p = pattern();
            const double ppq = anchorPpq + (tN - anchorSample) * anchorDq;
            long long key; int pstep; double boundary, inBar;
            syncGrid(p, ppq, barAnchor, barLen, key, pstep, boundary, inBar);
            if (havePrevPpq) {
                if (&p != keyPattern) {
                    // another rhythm (or USER bank) since the last sample: compare on the new rhythm's grid, so a change of
                    // steps per beat is not a boundary of its own
                    long long k0; int s0; double b0, i0;
                    syncGrid(p, prevPpq, barAnchor, barLen, k0, s0, b0, i0);
                    prevKey = k0;
                }
                if (key != prevKey) {
                    double frac = (boundary - prevPpq) / dq;
                    frac = clampd(frac, 1e-9, 1.0);
                    clockEdge(tN - 1.0 + frac, pstep);
                }
            } else {
                // just started, or a jump / loop: sound the step only when we land on (within one sample of) its boundary
                const double since = (ppq - boundary) / dq;
                if (since < 1.0 - 1e-9) clockEdge(tN - since, pstep);
                else if (running) step = pstep;
            }
            prevKey = key; keyPattern = &p; prevPpq = ppq; prevDq = dq; havePrevPpq = true;
            intPhase = inBar;
        } else {
            // SYNC, host stopped: internal clock at the host tempo, free phase (SOLO works while stopped)
            const Pattern& p = pattern();
            const double inc = dq * double(p.stepsPerBeat > 0 ? p.stepsPerBeat : 4);
            const double before = intPhase;
            intPhase += inc;
            if (std::floor(intPhase) != std::floor(before)) {
                const double frac = (std::floor(intPhase) - before) / inc;
                clockEdge(tN - 1.0 + clampd(frac, 1e-9, 1.0), -1);
            }
            if (intPhase > 1e6) intPhase -= 1e6;
        }

        // ---- 3. internal samples ----
        const bool viaOn = wantDirect && (directVia || directMix > 0.0);
        if (viaOn && ! viaLive) {
            restWakeOut();                                   // rest: the VIA stages start from the output stage's state
            for (auto& o : via) o.copyState(out);
            svBd = shBd; svSd = shSd; svHh = shHh; svTom = shTom;   // the VIA nodes start where the main node is
            viaLive = true;
        }
        if (viaOn) {
            if (svBd.stale(bd.ck)) svBd.build(bdOp.ck, bd.ck, mna::extNode(1), mna::kRail);
            if (svSd.stale(sd.ck)) svSd.build(sdOp.ck, sd.ck, mna::extNode(1), mna::kRail);
            if (svHh.stale(hh.ck)) svHh.build(hhOp.ck, hh.ck, mna::extNode(1), mna::kRail);
            if (svTom.stale(tom.ck)) svTom.build(tomOp.ck, tom.ck, mna::extNode(1), mna::kRail);
        }
        if (! viaOn) viaLive = false;
        if (volFrac.cur != vgKey || volMaxGain != vgKeyMax) { vgKey = volFrac.cur; vgKeyMax = volMaxGain; vgVal = volumeDivider(volFrac.cur) / volMaxGain; }
        const double vg = vgVal;                                 // CPU pass: cached on its exact arguments
        nint.process(nz.gauss(), nbuf, M);
        for (int m = 0; m < M; ++m) {
            const double t0 = tN - 1.0 + double(m) * invM, t1 = t0 + invM;
            analogStep(T, nbuf[m], t0, t1, secPerHost, wantDirect, viaOn, vg, m);
        }

        // ---- 4. decimate, bypass, write ----
        double y = dec[0].process(ibuf[0], M);
        lastOut[0] = y;
        if (bypassGain < bypassTarget) { bypassGain += bypassStep; if (bypassGain > bypassTarget) bypassGain = bypassTarget; }
        else if (bypassGain > bypassTarget) { bypassGain -= bypassStep; if (bypassGain < bypassTarget) bypassGain = bypassTarget; }
        // unit swap state machine (per host sample)
        if (swapPhase == 1) {
            swapGain -= 1.0 / (kSwapFadeSec * fs);
            if (swapGain <= 0.0) {
                swapGain = 0.0;
                stageUnit.draw(pendingSeed);
                stageSeed = pendingSeed;
                swapPhase = 5;                    // bench calibration of the new parts: next blocks (block start)
            }
        } else if (swapPhase == 2) {
            if (--swapCount <= 0) swapPhase = 3;
        } else if (swapPhase == 3) {
            swapGain += 1.0 / (kSwapFadeInSec * fs);
            if (swapGain >= 1.0) { swapGain = 1.0; swapPhase = 0; }
        }
        if (bypassGain != gainKeyB || swapGain != gainKeyS) {              // CPU pass: cached on its exact arguments
            gainKeyB = bypassGain; gainKeyS = swapGain;
            gainVal = (0.5 - 0.5 * std::cos(3.14159265358979323846 * bypassGain)) * (0.5 - 0.5 * std::cos(3.14159265358979323846 * swapGain));
        }
        double g = gainVal;
        if (g <= 0.0) g = 0.0;                                                          // exact zeros after the fades
        const float yo = g == 0.0 ? 0.0f : float(y * g);
        if (mainOut != nullptr) {
            if (mainOut[0] != nullptr) mainOut[0][n] = yo;
            if (mainOut[1] != nullptr) mainOut[1][n] = yo;
        }
        if (std::fabs(double(yo)) > peak) peak = std::fabs(double(yo));
        if (wantDirect) {
            for (int v = 0; v < kVoices; ++v) {
                const double d = dec[1 + v].process(ibuf[1 + v], M);
                lastOut[1 + v] = d;
                const float dv = g == 0.0 ? 0.0f : float(d * g);
                if (direct[2 * v] != nullptr) direct[2 * v][n] = dv;
                if (direct[2 * v + 1] != nullptr) direct[2 * v + 1][n] = dv;
            }
        }
        if (directVia) { directMix += directStep; if (directMix > 1.0) directMix = 1.0; }
        else { directMix -= directStep; if (directMix < 0.0) directMix = 0.0; }

        // ---- display envelopes and probes ----
        {
            for (int v = 0; v < kVoices; ++v) {
                const double x = std::fabs(voIso[v] * invSeriesR[v] * zT * (1.0 / cv::kVoltsFullScale)) * (1.0 / kEnvRef[v]);   // CPU pass
                env[v] = x > env[v] ? x : env[v] * envRel;
            }
            if (probeBuf[test::kPrTrigU] != nullptr) {
                const VoiceTrigger& tr = trig[probeVoice[test::kPrTrigU]];
                double u = tr.uNow(0);
                for (int j = 1; j < VoiceTrigger::kNets; ++j) if (std::fabs(tr.uNow(j)) > std::fabs(u)) u = tr.uNow(j);
                probe(test::kPrTrigU, u);
            }
            if (probeBuf[test::kPrTrigI] != nullptr) probe(test::kPrTrigI, trig[probeVoice[test::kPrTrigI]].iVoice);
            probe(test::kPrNoiseSD, nz.ck.v[NoiseSource::nSD]);
            probe(test::kPrNoiseHH, nz.ck.v[NoiseSource::nHH]);
            probe(test::kPrRail, sup.rail);
            probe(test::kPrSum, outSum());
            if (probeBuf[test::kPrVoiceOut] != nullptr) {
                probe(test::kPrVoiceOut, voiceOut(probeVoice[test::kPrVoiceOut]));
            }
            probe(test::kPrStep, double(step));
            probe(test::kPrClockHalf, double(clk.half));
            probe(test::kPrTomTank, tom.ck.ext[0] - voiceNode(kTOM, Tom::nC));
            probe(test::kPrBdCollector, voiceNode(kBD, BassDrum::nC));
        }
    }
    // events beyond the block (malformed offsets) are applied at the end
    while (ev < numEvents) {
        const Event& e = events[ev++];
        if (e.type == kEvSoloOn) ++midiSolo;
        else if (e.type == kEvSoloOff && midiSolo > 0) --midiSolo;
        else if (e.type == kEvSelectRhythm && e.voice < kNumRhythms) rhythm = e.voice;
    }
    if (direct == nullptr) viaLive = false;
    sampleClock += std::uint64_t(numSamples);
    nonConv = bd.ck.nonConverged + nz.ck.nonConverged + sd.ck.nonConverged + hh.ck.nonConverged + tom.ck.nonConverged + out.ck.nonConverged;
    publishDisplay(peak);
}

void EngineCore::publishDisplay(double peak)
{
    DisplaySnapshot s;
    s.step = step;
    if (freeMode) {
        const double per = clk.period(sup.rail);
        const double since = clk.half == 0 ? clk.tInHalf : clk.lastHalf0 + clk.tInHalf;
        s.stepPhase = float(per > 0.0 && per < 1e20 ? clampd(since / per, 0.0, 1.0) : 0.0);
    } else {
        s.stepPhase = float(clampd(intPhase - std::floor(intPhase), 0.0, 1.0));
    }
    const Pattern& p = pattern();
    s.length = p.length; s.stepsPerBeat = p.stepsPerBeat;
    s.rhythm = rhythm; s.bank = bank;
    s.soloActive = soloHeld; s.running = running; s.bypassed = param[kBypass] >= 0.5;
    s.sampleClock = sampleClock;
    for (int v = 0; v < kMaxVoices; ++v) s.lastHit[v] = lastHit[v];
    for (int v = 0; v < kVoices; ++v) s.envelope[v] = float(clampd(env[v], 0.0, 1.0));
    const double per = clk.period(sup.rail);
    s.freeBpm = float(per > 0.0 && per < 1e20 ? 60.0 / (4.0 * per) : 0.0);
    s.supplyVolts = float(sup.rail);
    s.outPeakDb = float(peak > 1e-6 ? 20.0 * std::log10(peak) : -120.0);
    if (s.outPeakDb < -120.f) s.outPeakDb = -120.f;
    std::uint64_t tmp[kWords] = {};
    std::memcpy(tmp, &s, sizeof(s));
    const std::uint32_t q = seq.load(std::memory_order_relaxed);
    seq.store(q + 1, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    for (int i = 0; i < kWords; ++i) words[i].store(tmp[i], std::memory_order_relaxed);
    seq.store(q + 2, std::memory_order_release);
}

// =====================================================================================================================
Engine::Engine() : impl(new Impl()) {}
Engine::~Engine() { delete impl; }

void Engine::prepare(double sampleRate, int maxBlock)
{
    // Not real time. Solves every circuit's operating point for the present parameters and unit, then settles the model
    // off-line (kSettleSec) so the first block starts at the running idle state (no start-up transient).
    Impl& I = *impl;
    I.fs = sampleRate > 1000.0 ? sampleRate : 48000.0;
    I.aTrim = 1.0 - std::exp(-1.0 / (kTrimGlideSec * I.fs));
    I.aTempo = 1.0 - std::exp(-1.0 / (kTempoGlideSec * I.fs));
    I.aVol = 1.0 - std::exp(-1.0 / (kVolumeGlideSec * I.fs));
    I.aBat = 1.0 - std::exp(-1.0 / (kBatteryGlideSec * I.fs));
    I.maxBlock = maxBlock > 0 ? maxBlock : 512;
    I.sampleClock = 0;
    for (auto& h : I.lastHit) h = 0;
    for (int k = 0; k < 4; ++k) {                       // latency of each oversampling setting at this rate
        Decimator d;
        d.configure(osFactor(k), I.fs);
        I.latencyTable[k] = int(std::floor(d.groupDelay(1000.0, I.fs, osFactor(k)) + 0.5));
    }
    if (I.swapRequested || I.swapPhase != 0) { I.unit.draw(I.pendingSeed); I.seed = I.pendingSeed; }
    I.swapRequested = false; I.swapPhase = 0; I.swapGain = 1.0;
    I.bdNominal = bdBenchStart(cv::kBdRin + cv::kTrgRbus, cv::kBenchAudioRail);
    I.osIdx = int(I.param[kOsPlay] + 0.5);
    I.M = osFactor(I.osIdx);
    I.fsInt = I.fs * I.M;
    I.resetState();
    I.configureRate(I.osIdx, false);
    I.settleOffline(kSettleSec);
    I.calibrateClean();
    I.prepared = true;
    I.publishDisplay(-120.0);
}

void Engine::reset()
{
    // Not real time (as prepare): clears voices, tails and the counter, keeps parameters, settles off-line.
    Impl& I = *impl;
    if (! I.prepared) return;
    if (I.swapRequested || I.swapPhase != 0) { I.unit.draw(I.pendingSeed); I.seed = I.pendingSeed; }   // a staged swap completes now
    I.swapRequested = false; I.swapPhase = 0; I.swapGain = 1.0;
    I.resetState();
    I.configureRate(I.osIdx, false);
    I.settleOffline(kSettleSec);
    I.calibrateClean();
}

void Engine::setParam(int id, double plain)
{
    if (id < 0 || id >= kNumParams) return;
    const ParamInfo& p = paramInfo(id);
    if (! (plain == plain)) plain = p.defaultPlain;
    plain = clampd(plain, p.minPlain, p.maxPlain);
    if (p.numSteps > 1) plain = std::floor(plain + 0.5);
    impl->param[id] = plain;
}

void Engine::setUnitSeed(std::uint32_t seed)
{
    // Real-time safe (rev 4): no allocation, no lock. Before prepare() the parts are drawn at once. While prepared the swap
    // is staged in process(): 10 ms fade out; the new parts' bench calibration one bounded step per block (the old parts
    // keep running muted); the new circuits and their operating point in one block; 300 ms muted settle in real time;
    // 30 ms fade in. The counter, RUN and the transport are kept; tails are cut (a new unit). reset() / prepare()
    // complete a pending swap at once.
    Impl& I = *impl;
    if (! I.prepared) {
        I.seed = seed; I.pendingSeed = seed;
        I.unit.draw(seed);
        I.seedApplied = true;
        return;
    }
    if (seed == (I.swapPhase != 0 || I.swapRequested ? I.pendingSeed : I.seed)) return;
    I.pendingSeed = seed;
    if (I.swapPhase == 0) I.swapRequested = true;
    else if (I.swapPhase >= 2) { I.swapPhase = 1; }     // a newer seed during a swap: swap again
}

void Engine::stageUserPatterns(const Pattern (&user)[kNumRhythms])
{
    Impl& I = *impl;
    for (int r = 0; r < kNumRhythms; ++r) I.ub[I.back][r] = user[r];
    const int prev = I.mid.exchange(I.back | 4, std::memory_order_acq_rel);
    I.back = prev & 3;
}

void Engine::process(const HostInfo& host, const Event* events, int numEvents, float* const* main, float* const* direct, int numSamples)
{
    impl->process(host, events, numEvents, main, direct, numSamples);
}

int Engine::latencySamples() const
{
    const Impl& I = *impl;
    const int idx = I.lastNonRealtime ? int(I.param[kOsRender] + 0.5) : int(I.param[kOsPlay] + 0.5);
    return I.latencyTable[idx < 0 ? 0 : (idx > 3 ? 3 : idx)];
}
// [rev 5] the latency of the OS setting that the given mode uses (kOsRender offline, kOsPlay in real time), from the per-
// setting table computed in prepare(): valid right after prepare() and after setParam(kOsPlay / kOsRender), before any
// block has run in that mode. Reads two doubles and a table entry: real-time safe.
int Engine::latencySamplesForMode(bool nonRealtime) const
{
    const Impl& I = *impl;
    const int idx = nonRealtime ? int(I.param[kOsRender] + 0.5) : int(I.param[kOsPlay] + 0.5);
    return I.latencyTable[idx < 0 ? 0 : (idx > 3 ? 3 : idx)];
}
double Engine::tailSeconds() const { return 2.0; }

void Engine::readDisplay(DisplaySnapshot& out) const
{
    const Impl& I = *impl;
    std::uint64_t tmp[EngineCore::kWords];
    for (int attempt = 0; attempt < 1000; ++attempt) {
        const std::uint32_t a = I.seq.load(std::memory_order_acquire);
        if (a & 1u) continue;
        for (int i = 0; i < EngineCore::kWords; ++i) tmp[i] = I.words[i].load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (I.seq.load(std::memory_order_relaxed) == a) {
            std::memcpy(&out, tmp, sizeof(out));
            out.seq = a;
            return;
        }
    }
    std::memcpy(&out, tmp, sizeof(out));
}

// =====================================================================================================================
namespace {
// Engine is standard-layout with one pointer member (static_assert above); its value is the Impl*, whose first and only
// base is EngineCore (pointer-interconvertible).
EngineCore* implOf(const Engine& e) { void* p = nullptr; std::memcpy(&p, &e, sizeof(p)); return static_cast<EngineCore*>(p); }
}

namespace test {
void setInjection(Engine& e, const Injection& inj) { EngineCore* I = implOf(e); I->inj = inj; I->injPh1 = I->injPh2 = I->injT = 0.0; }
void attachProbe(Engine& e, int probe, int voice, float* buf, int capacity)
{
    if (probe < 0 || probe >= kNumProbes) return;
    EngineCore* I = implOf(e);
    I->probeBuf[probe] = buf; I->probeCap[probe] = capacity; I->probeN[probe] = 0;
    I->probeVoice[probe] = voice < 0 ? 0 : (voice > 3 ? 3 : voice);
}
int probeCount(const Engine& e, int probe) { return (probe >= 0 && probe < kNumProbes) ? implOf(e)->probeN[probe] : 0; }
double freeClockPeriod(const Engine& e) { const EngineCore* I = implOf(e); return I->clk.period(I->sup.rail); }
int counterState(const Engine& e) { return implOf(e)->step & 15; }
long long nonConverged(const Engine& e) { return implOf(e)->nonConv; }
void restStats(const Engine& e, long long out[4])
{
    const auto* I = implOf(e);
    out[0] = I->restHeldSamples; out[1] = I->restEntries; out[2] = I->restWakes; out[3] = I->restProbes;
}
int maxNewtonIterations(const Engine& e)
{
    const EngineCore* I = implOf(e);
    int m = I->bd.ck.lastIterations;
    for (int x : { I->nz.ck.lastIterations, I->sd.ck.lastIterations, I->hh.ck.lastIterations, I->tom.ck.lastIterations, I->out.ck.lastIterations })
        m = x > m ? x : m;
    return m;
}
double cleanTransimpedance(const Engine& e) { return implOf(e)->zT; }
double railQuiescent(const Engine& e) { return implOf(e)->iQuiescent; }
void setPadLineWidth(Engine& e, double seconds) { implOf(e)->padWidthSec = seconds; }
double nodeVoltage(const Engine& e, int c, int n)
{
    const EngineCore* I = implOf(e);
    switch (c) {
        case 0: return n >= 0 ? I->voiceNode(0, n) : I->bd.ck.volt(n);
        case 1: return n >= 0 ? I->voiceNode(1, n) : I->sd.ck.volt(n);
        case 2: return n >= 0 ? I->voiceNode(2, n) : I->hh.ck.volt(n);
        case 3: return n >= 0 ? I->voiceNode(3, n) : I->tom.ck.volt(n);
        case 4: return I->nz.ck.volt(n); default: return (n >= 0 && I->outRest) ? I->lrOut.nodeAbs(n) : I->out.ck.volt(n);
    }
}
double collectorCurrent(const Engine& e, int c, int q)
{
    const EngineCore* I = implOf(e);
    switch (c) {
        // a resting voice: its devices at the state its small-signal model has now (tests only)
        case 0: { if (! I->vRest[0]) return I->bd.ck.bjt[q].Ic; auto cc = I->bd; I->lrBd.writeBack(cc.ck); return cc.ck.bjt[q].Ic; }
        case 1: { if (! I->vRest[1]) return I->sd.ck.bjt[q].Ic; auto cc = I->sd; I->lrSd.writeBack(cc.ck); return cc.ck.bjt[q].Ic; }
        case 2: { if (! I->vRest[2]) return I->hh.ck.bjt[q].Ic; auto cc = I->hh; I->lrHh.writeBack(cc.ck); return cc.ck.bjt[q].Ic; }
        case 3: { if (! I->vRest[3]) return I->tom.ck.bjt[q].Ic; auto cc = I->tom; I->lrTom.writeBack(cc.ck); return cc.ck.bjt[q].Ic; }
        case 4: return I->nz.ck.bjt[q].Ic;
        default: { if (! I->outRest) return I->out.ck.bjt[q].Ic; auto cc = I->out; I->lrOut.writeBack(cc.ck); return cc.ck.bjt[q].Ic; }
    }
}
} // namespace test

} // namespace rm
