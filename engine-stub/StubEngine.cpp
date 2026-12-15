// ROCK-MATE — ENGINE STUB (kind STUB). NOT THE INSTRUMENT'S SOUND.
//
// UX designer / shell owner, 15 Dec 2026. Implements rm::Engine of engine/EngineAPI.h rev. 3 completely at the
// interface level so that the shell, the editor, the tests and the macOS release route can be built before the algo
// engineer's reference engine exists:
//   - the sequencer: FREE (tempo from TEMPO, TEQK, the supply and the unit's tolerance) and HOST SYNC (step = floor(ppq *
//     stepsPerBeat), from the host's ppq), sample-accurate step edges, RUN, START (kEvRestart), SOLO (kSolo OR the MIDI
//     SOLO events: the fill's SD + BD on every clock step, HH and TOM keep the pattern, the counter is not reset; while
//     stopped SOLO runs the clock for the fill alone, the counter stays where it is), ROM / USER banks,
//     USER patterns staged lock-free from the message thread;
//   - triggers (matrix, MIDI, pads) through one trigger path; FIXED / VELOCITY;
//   - the display snapshot through a seqlock; the main out (both channels the same mono AMP signal); four direct outs
//     (CLEAN VOICE or VIA OUTPUT STAGE); BYPASS as a 10 ms click-free fade with the sequencer running on.
// The voices are DELIBERATELY TRIVIAL short sine / noise blips. A package built with this file is named
// ..._STUB_ENGINE_ROUTE_TEST.pkg and is NOT FOR THE USER.
// No allocation, locks or system calls in process(). Plain C++17, no JUCE.
#include "EngineAPI.h"
#include <atomic>
#include <cmath>
#include <cstring>

namespace rm {

double stubTempoBpm(double tempoPercent, double teqkPercent, double supplyVolts);   // RmParams.cpp
double stubBatteryVolts(double chargePercent);                                      // RmParams.cpp

namespace {
constexpr double kTwoPi = 6.283185307179586;

struct Blip {
    double phase = 0.0, freq = 0.0, env = 0.0, decay = 0.0, level = 0.0;
    bool noise = false;
    float hpState = 0.f;
};

std::uint32_t xorshift(std::uint32_t& s)
{
    s ^= s << 13; s ^= s >> 17; s ^= s << 5;
    return s;
}

float noiseSample(std::uint32_t& s) { return float(int32_t(xorshift(s))) * (1.0f / 2147483648.0f); }
} // namespace

struct Engine::Impl {
    double sr = 48000.0;
    int maxBlock = 512;
    double plain[kNumParams] {};

    // sequencer
    double freePhase = 0.0;          // FREE: position in steps (fractional) since the counter was reset
    long long lastStep = -1;         // the last step that was triggered (absolute count)
    int step = 0;                    // counter step of the pattern in force (0-based)
    bool wasRunning = false;
    bool hostWasPlaying = false;
    bool midiSolo = false;
    bool pendingRestartSilence = false;
    double soloPhase = 0.0;          // stopped + SOLO: the clock's own phase for the fill
    long long lastSoloTick = -1;
    int soloCount = 0;               // clock steps since SOLO was pressed (SOLO RATE counts from the press)

    // patterns: user patterns staged by the message thread (seqlock), copied on the audio thread
    Pattern user[kNumRhythms];
    Pattern staged[kNumRhythms];
    std::atomic<std::uint32_t> stagedSeq { 0 };
    std::uint32_t takenSeq = 0;

    // voices
    Blip voice[kMaxVoices];
    std::uint32_t noiseSeed = 0x9E3779B9u;
    std::uint32_t unitSeed = 417u;
    double tolTempo = 1.0, tolPitch = 1.0;

    // bypass fade
    double bypassGain = 1.0;

    // display: the snapshot and its seqlock counter (DisplaySnapshot::seq carries a copy for the reader)
    mutable DisplayChannel display;
    std::atomic<std::uint32_t> displaySeq { 0 };
    std::uint64_t sampleClock = 0;
    std::uint64_t lastHit[kMaxVoices] {};

    Impl()
    {
        for (int i = 0; i < kNumParams; ++i) plain[i] = paramInfo(i).defaultPlain;
        for (int r = 0; r < kNumRhythms; ++r) { user[r] = romPattern(r); staged[r] = romPattern(r); }
        setSeed(417u);
    }

    void setSeed(std::uint32_t s)
    {
        unitSeed = s == 0 ? 1u : s;
        std::uint32_t x = unitSeed * 2654435761u + 1u;
        const double a = double(xorshift(x) % 2001u) / 1000.0 - 1.0;   // -1..1
        const double b = double(xorshift(x) % 2001u) / 1000.0 - 1.0;
        tolTempo = 1.0 + 0.02 * a;      // +-2 % clock tolerance (stub placeholder)
        tolPitch = 1.0 + 0.03 * b;      // +-3 % BD pitch tolerance (stub placeholder)
    }

    double supplyVolts() const
    {
        return plain[kSupply] >= 0.5 ? stubBatteryVolts(plain[kBattery]) : 9.0;
    }

    double freeBpm() const
    {
        return stubTempoBpm(plain[kTempo], plain[kTrimTeqk], supplyVolts()) * tolTempo;
    }

    const Pattern& patternInForce() const
    {
        const int r = int(plain[kRhythm] + 0.5);
        return plain[kBank] >= 0.5 ? user[r < 0 ? 0 : (r > 5 ? 5 : r)] : romPattern(r);
    }

    bool soloOn() const { return plain[kSolo] >= 0.5 || midiSolo; }

    void takeStagedPatterns()
    {
        const std::uint32_t s1 = stagedSeq.load(std::memory_order_acquire);
        if (s1 == takenSeq || (s1 & 1u) != 0u) return;
        Pattern tmp[kNumRhythms];
        std::memcpy(static_cast<void*>(tmp), static_cast<const void*>(staged), sizeof(tmp));
        std::atomic_thread_fence(std::memory_order_acquire);
        if (stagedSeq.load(std::memory_order_relaxed) != s1) return;   // written meanwhile: next block
        for (int r = 0; r < kNumRhythms; ++r) {
            user[r] = tmp[r];
            if (user[r].length < 1) user[r].length = 1;
            if (user[r].length > kMaxSteps) user[r].length = kMaxSteps;
            if (user[r].stepsPerBeat < 1) user[r].stepsPerBeat = 1;
        }
        takenSeq = s1;
    }

    void trigger(int v, float velocity)
    {
        if (v < 0 || v >= numVoices()) return;
        Blip& b = voice[v];
        const bool fixed = plain[kVelocity] < 0.5;
        const double vel = fixed ? 1.0 : double(velocity < 0.f ? 0.f : (velocity > 1.f ? 1.f : velocity));
        const double trimLevel = [&] {
            switch (v) {
                case 0: return 0.25 + 0.75 * plain[kTrimBdVol] / 100.0;
                case 2: return 0.25 + 0.75 * plain[kTrimHhVol] / 100.0;
                default: return 0.8;
            }
        }();
        const double noiseLevel = (0.3 + 0.7 * plain[kTrimNoise] / 100.0) * (0.5 + plain[kTrimGain] / 100.0);
        switch (v) {
            case 0:   // BASS: a decaying sine, BD PIT 50..150 Hz, BD LEN 60..400 ms
                b.noise = false;
                b.freq = 50.0 * std::pow(3.0, plain[kTrimBdPit] / 100.0) * tolPitch;
                b.decay = 0.06 + 0.34 * plain[kTrimBdLen] / 100.0;
                b.level = 0.9 * trimLevel;
                b.phase = 0.0;
                break;
            case 1:   // SNARE: noise, 80 ms
                b.noise = true; b.decay = 0.08; b.level = 0.5 * noiseLevel * trimLevel; break;
            case 2:   // HI-HAT: differentiated noise, 30 ms
                b.noise = true; b.decay = 0.03; b.level = 0.45 * noiseLevel * trimLevel; break;
            default:  // TOM: a 180 Hz sine, 150 ms
                b.noise = false; b.freq = 180.0 * tolPitch; b.decay = 0.15; b.level = 0.6; b.phase = 0.0; break;
        }
        b.level *= vel;
        b.env = 1.0;
    }

    void fireStep(int s, std::uint64_t atClock, bool patternToo)
    {
        const Pattern& p = patternInForce();
        const Pattern& fill = fillPattern();
        const bool solo = soloOn();
        const int len = p.length > 0 ? p.length : 16;
        const int fl = fill.length > 0 ? fill.length : 16;
        static const int kDiv[3] = { 4, 2, 1 };                              // SOLO RATE: quarter, eighth, sixteenth
        const int ri = int(plain[kSoloRate] + 0.5);
        const bool soloFires = solo && (soloCount % kDiv[ri < 0 ? 0 : (ri > 2 ? 2 : ri)]) == 0;   // counted from the press
        if (solo) ++soloCount;
        for (int v = 0; v < numVoices(); ++v) {
            bool hit = patternToo && ((p.hits[v] >> (s % len)) & 1u) != 0u;
            if (soloFires) hit = hit || ((fill.hits[v] >> (s % fl)) & 1u) != 0u;   // the fill ADDS (SD + BD)
            if (hit) { trigger(v, 1.0f); lastHit[v] = atClock; }
        }
    }

    float renderVoice(int v, float noiseShared)
    {
        Blip& b = voice[v];
        if (b.env < 1.0e-5) { b.env = 0.0; return 0.f; }
        float x = 0.f;
        if (b.noise) {
            x = noiseShared;
            if (v == 2) { const float d = x - b.hpState; b.hpState = x; x = d * 0.7f; }
        } else {
            x = float(std::sin(b.phase));
            b.phase += kTwoPi * b.freq / sr;
            if (b.phase > kTwoPi) b.phase -= kTwoPi;
        }
        const float out = float(b.level * b.env) * x;
        b.env *= std::exp(-1.0 / (b.decay * sr));
        return out;
    }

    static float stage(float x) { return float(std::tanh(double(x) * 1.2) / 1.2); }   // the shared "output stage" (stub)

    void publish(const Pattern& p)
    {
        DisplaySnapshot& d = display.buf;
        const std::uint32_t s = displaySeq.load(std::memory_order_relaxed) + 1u;
        displaySeq.store(s, std::memory_order_relaxed);          // odd: writing
        std::atomic_thread_fence(std::memory_order_release);
        d.seq = s;
        d.step = step;
        d.length = soloOn() ? (fillPattern().length > 0 ? fillPattern().length : 16) : p.length;
        d.stepsPerBeat = p.stepsPerBeat;
        d.rhythm = int(plain[kRhythm] + 0.5);
        d.bank = plain[kBank] >= 0.5 ? 1 : 0;
        d.soloActive = soloOn();
        d.running = wasRunning;
        d.bypassed = plain[kBypass] >= 0.5;
        d.sampleClock = sampleClock;
        for (int v = 0; v < kMaxVoices; ++v) {
            d.lastHit[v] = lastHit[v];
            d.envelope[v] = v < numVoices() ? float(voice[v].env) : 0.f;
        }
        d.freeBpm = float(freeBpm());
        d.supplyVolts = float(supplyVolts());
        d.seq = s + 1u;
        std::atomic_thread_fence(std::memory_order_release);
        displaySeq.store(s + 1u, std::memory_order_release);     // even: done
    }
};

Engine::Engine() : impl(new Impl) {}
Engine::~Engine() { delete impl; }

void Engine::prepare(double sampleRate, int maxBlock)
{
    impl->sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    impl->maxBlock = maxBlock > 0 ? maxBlock : 512;
    reset();
}

void Engine::reset()
{
    for (auto& b : impl->voice) b = Blip();
    impl->freePhase = 0.0;
    impl->lastStep = -1;
    impl->step = 0;
    impl->wasRunning = false;
    impl->hostWasPlaying = false;
    impl->bypassGain = impl->plain[kBypass] >= 0.5 ? 0.0 : 1.0;
}

void Engine::setParam(int id, double plainValue)
{
    if (id < 0 || id >= kNumParams) return;
    const ParamInfo& p = paramInfo(id);
    if (! std::isfinite(plainValue)) plainValue = p.defaultPlain;
    plainValue = plainValue < p.minPlain ? p.minPlain : (plainValue > p.maxPlain ? p.maxPlain : plainValue);
    impl->plain[id] = plainValue;
}

void Engine::setUnitSeed(std::uint32_t seed) { impl->setSeed(seed); }

void Engine::stageUserPatterns(const Pattern (&user)[kNumRhythms])
{
    std::atomic<std::uint32_t>& seq = impl->stagedSeq;
    const std::uint32_t s = seq.load(std::memory_order_relaxed);
    seq.store(s + 1u, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    std::memcpy(static_cast<void*>(impl->staged), static_cast<const void*>(user), sizeof(impl->staged));
    std::atomic_thread_fence(std::memory_order_release);
    seq.store(s + 2u, std::memory_order_release);
}

void Engine::process(const HostInfo& host, const Event* events, int numEvents,
                     float* const* main, float* const* direct, int numSamples)
{
    Impl& m = *impl;
    m.takeStagedPatterns();
    const int nv = numVoices();
    const bool sync = m.plain[kClock] < 0.5;
    const bool run = m.plain[kRun] >= 0.5;
    const bool running = sync ? (run && host.playing && host.ppqValid) : run;

    // a stop->run edge in FREE starts the counter at step 1 (S19, assumed), at sample 0 unless a restart event says when
    bool restartPendingInBlock = false;
    for (int e = 0; e < numEvents; ++e) if (events[e].type == kEvRestart) restartPendingInBlock = true;
    if (! sync && running && ! m.wasRunning) {
        m.freePhase = 0.0;
        m.lastStep = -1;
        m.pendingRestartSilence = restartPendingInBlock;   // MIDI START: wait for the event's offset
    }
    if (sync && running && (! m.hostWasPlaying)) m.lastStep = -1;
    m.wasRunning = running;
    m.hostWasPlaying = sync && host.playing;

    const double bypassTarget = m.plain[kBypass] >= 0.5 ? 0.0 : 1.0;
    const double bypassStep = 1.0 / (0.010 * m.sr);
    const double volGain = (m.plain[kVolume] / 100.0) * (m.plain[kVolume] / 100.0);
    const bool viaStage = m.plain[kDirectMode] >= 0.5;

    const double stepsPerSecondFree = m.freeBpm() / 60.0 * 4.0;   // one clock period = one 16th (S2)
    const double ppqPerSample = host.bpm / 60.0 / m.sr;

    int ev = 0;
    for (int n = 0; n < numSamples; ++n) {
        // events at this sample
        while (ev < numEvents && events[ev].offset <= n) {
            const Event& e = events[ev++];
            switch (e.type) {
                case kEvTrigger:
                    if (e.voice < nv) { m.trigger(e.voice, e.value); m.lastHit[e.voice] = m.sampleClock; }
                    break;
                case kEvSoloOn:  m.midiSolo = true; break;
                case kEvSoloOff: m.midiSolo = false; break;
                case kEvSelectRhythm: if (e.voice < kNumRhythms) m.plain[kRhythm] = e.voice; break;
                case kEvRestart:
                    m.freePhase = 0.0; m.lastStep = -1; m.pendingRestartSilence = false;
                    break;
            }
        }
        // sequencer
        const Pattern& p = m.patternInForce();
        const int len = p.length > 0 ? p.length : 16;
        const int spb = p.stepsPerBeat > 0 ? p.stepsPerBeat : 4;
        if (running && ! m.pendingRestartSilence) {
            long long absStep = 0;
            if (sync) {
                const double ppq = host.ppqAtBlockStart + double(n) * ppqPerSample;
                absStep = (long long) std::floor(ppq * double(spb) + 1.0e-9);
            } else {
                absStep = (long long) std::floor(m.freePhase + 1.0e-12);
                m.freePhase += stepsPerSecondFree / m.sr;      // one clock period = one step, whatever the meter
            }
            if (absStep != m.lastStep) {
                m.lastStep = absStep;
                const int s = int(((absStep % len) + len) % len);
                m.step = s;
                m.fireStep(s, m.sampleClock, true);
            }
        } else if (! running && m.soloOn()) {
            // stopped, SOLO held: the clock runs for the fill alone (rev 2); the counter keeps its place
            const double rate = sync ? (host.bpm > 0.0 ? host.bpm : 120.0) / 60.0 * 4.0 : stepsPerSecondFree;
            const long long tick = (long long) std::floor(m.soloPhase + 1.0e-12);
            m.soloPhase += rate / m.sr;
            if (tick != m.lastSoloTick) { m.lastSoloTick = tick; m.fireStep(m.step, m.sampleClock, false); }
        }
        if (! m.soloOn() || running) { m.soloPhase = 0.0; m.lastSoloTick = -1; }
        if (! m.soloOn()) m.soloCount = 0;
        // voices
        const float shared = noiseSample(m.noiseSeed);     // one noise generator for every noise voice (S10)
        float sum = 0.f;
        for (int v = 0; v < nv; ++v) {
            const float x = m.renderVoice(v, shared);
            sum += x;
            if (direct != nullptr) {
                const float d = (viaStage ? Impl::stage(x) * float(volGain) : x) * float(m.bypassGain);
                direct[2 * v][n] = d;
                direct[2 * v + 1][n] = d;
            }
        }
        // bypass fade (click-free, the sequencer keeps its place)
        if (m.bypassGain < bypassTarget) m.bypassGain = std::fmin(bypassTarget, m.bypassGain + bypassStep);
        else if (m.bypassGain > bypassTarget) m.bypassGain = std::fmax(bypassTarget, m.bypassGain - bypassStep);
        const float out = Impl::stage(sum) * float(volGain * m.bypassGain);
        main[0][n] = out;
        main[1][n] = out;
        ++m.sampleClock;
    }
    // remaining events beyond the block (offsets >= numSamples) are applied at the end
    while (ev < numEvents) {
        const Event& e = events[ev++];
        if (e.type == kEvSoloOn) m.midiSolo = true;
        else if (e.type == kEvSoloOff) m.midiSolo = false;
        else if (e.type == kEvTrigger && e.voice < nv) { m.trigger(e.voice, e.value); m.lastHit[e.voice] = m.sampleClock; }
    }
    m.publish(m.patternInForce());
}

int Engine::latencySamples() const { return 0; }          // the stub does not oversample: no filter delay
int Engine::latencySamplesForMode(bool) const { return 0; }   // rev 5
double Engine::tailSeconds() const { return 0.5; }

void Engine::readDisplay(DisplaySnapshot& out) const
{
    const DisplaySnapshot& d = impl->display.buf;
    const std::atomic<std::uint32_t>& seq = impl->displaySeq;
    for (int attempt = 0; attempt < 64; ++attempt) {
        const std::uint32_t s1 = seq.load(std::memory_order_acquire);
        if ((s1 & 1u) != 0u) continue;
        std::memcpy(static_cast<void*>(&out), static_cast<const void*>(&d), sizeof(DisplaySnapshot));
        std::atomic_thread_fence(std::memory_order_acquire);
        if (seq.load(std::memory_order_relaxed) == s1) { out.seq = s1; return; }
    }
    // the writer is mid-block on every attempt (cannot happen for long): keep the last copy the caller had
}

} // namespace rm
