// ROCK-MATE — tests of the real AudioProcessor and editor, without a host (Linux, X11 under xvfb-run; macOS natively).
//
//   rm_wrapper_tests                       every check; exit status 0 only if all passed; the last line is the summary
//   rm_wrapper_tests --snapshots <dir>     also paints the editor's states to PNG at 100 % and 200 % (master MN04)
//
// What is checked: identity and buses (Live's multi-out handling: main stereo on, four stereo direct outs off by default,
// enable-able); the host parameters; the sequencer through the shell (SYNC: steps land on the host's 16th grid to the
// sample; the output does not depend on the block size; the shell feeds the engine exactly what a directly driven
// engine gets); MIDI note-ons at their sample offsets (voice, rhythm select, SOLO, START/STOP), MIDI learn; a matrix
// edit reaching the engine; bypass (parameter and processBlockBypassed) fading to exact silence while the counter keeps
// going; zero allocations in processBlock; the session state round trip; presets on disk (order, save, load, the
// unsaved mark); DRAG MIDI's file; the editor (size, aspect, views, controls and gestures, menus, typed entry).
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <atomic>
#include <algorithm>
#include <thread>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <dlfcn.h>

using namespace rm;

// ---- allocation counter (counts only while armed on the current thread) ----------------------------------------------
static thread_local bool g_countAllocs = false;
static std::atomic<int> g_allocs { 0 };
void* operator new(std::size_t n)
{
    if (g_countAllocs) g_allocs.fetch_add(1);
    if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void* operator new(std::size_t n, const std::nothrow_t&) noexcept      // the nothrow forms too (std::stable_sort uses
{                                                                        // them; under ASan its own would pair with our free)
    if (g_countAllocs) g_allocs.fetch_add(1);
    return std::malloc(n == 0 ? 1 : n);
}
void* operator new[](std::size_t n, const std::nothrow_t& t) noexcept { return operator new(n, t); }
void operator delete(void* p, const std::nothrow_t&) noexcept { std::free(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { std::free(p); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

static int g_checks = 0, g_fails = 0;
#define CHECK(cond, ...) do { ++g_checks; if (! (cond)) { ++g_fails; std::printf("FAIL %s:%d  %s  ", __FILE__, __LINE__, #cond); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

struct FakePlayHead : juce::AudioPlayHead {
    double ppq = 0.0, bpm = 120.0;
    bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i;
        i.setIsPlaying(playing);
        i.setBpm(bpm);
        i.setPpqPosition(ppq);
        i.setPpqPositionOfLastBarStart(std::floor(ppq / 4.0) * 4.0);
        i.setTimeSignature(TimeSignature { 4, 4 });
        return i;
    }
};

static constexpr double kSr = 48000.0;
static double g_sr = kSr;          // the rate render() advances the play head at (the sample-rate checks change it)

// Silence and onsets as an engine with a physical idle floor allows (the reference engine idles near -111 dBFS rms,
// <= -90 dBFS peak): "silent" = peak at or below -90 dBFS; "onset" = the first sample above -60 dBFS. Bypass after its
// fade stays EXACT zero.
static constexpr float kSilentPeak = 3.1623e-5f;   // -90 dBFS
static constexpr float kOnset = 1.0e-3f;           // -60 dBFS
static float peakDb(const juce::AudioBuffer<float>& b, int ch, int start, int n)
{
    return 20.f * std::log10(juce::jmax(1.0e-12f, b.getMagnitude(ch, start, n)));
}
static bool silent(const juce::AudioBuffer<float>& b, int ch, int start, int n) { return b.getMagnitude(ch, start, n) <= kSilentPeak; }
static int onset(const juce::AudioBuffer<float>& b, int ch, int from = 0)
{
    for (int i = from; i < b.getNumSamples(); ++i) if (std::fabs(b.getSample(ch, i)) > kOnset) return i;
    return -1;
}

static void enableAllBuses(RockMateProcessor& p)
{
    auto layout = p.getBusesLayout();
    for (int i = 1; i < layout.outputBuses.size(); ++i) layout.outputBuses.getReference(i) = juce::AudioChannelSet::stereo();
    CHECK(p.setBusesLayout(layout), "enable the four direct outs");
}

static void setParam(RockMateProcessor& p, int id, double plain) { p.param(id).setValueNotifyingHost(float(shell::plainToNorm(id, plain))); }

// renders `total` samples in blocks of `block`, the play head advancing; MIDI events (absolute sample -> message)
static juce::AudioBuffer<float> render(RockMateProcessor& p, FakePlayHead& ph, int total, int block,
                                       const std::vector<std::pair<int, juce::MidiMessage>>& midi = {}, bool bypassedCall = false,
                                       int* allocsOut = nullptr)
{
    const int ch = p.getTotalNumOutputChannels();
    juce::AudioBuffer<float> out(ch, total);
    juce::AudioBuffer<float> buf(ch, block);
    int done = 0;
    while (done < total) {
        const int n = juce::jmin(block, total - done);
        buf.setSize(ch, n, false, false, true);
        buf.clear();
        juce::MidiBuffer mb;
        for (const auto& e : midi) if (e.first >= done && e.first < done + n) mb.addEvent(e.second, e.first - done);
        g_allocs.store(0);
        g_countAllocs = true;
        if (bypassedCall) p.processBlockBypassed(buf, mb); else p.processBlock(buf, mb);
        g_countAllocs = false;
        if (allocsOut != nullptr) *allocsOut += g_allocs.load();
        for (int c = 0; c < ch; ++c) out.copyFrom(c, done, buf, c, 0, n);
        ph.ppq += double(n) * ph.bpm / 60.0 / g_sr;
        done += n;
    }
    return out;
}

static std::unique_ptr<RockMateProcessor> makePrepared(FakePlayHead& ph, bool allBuses, int block = 512)
{
    auto p = std::make_unique<RockMateProcessor>();
    if (allBuses) enableAllBuses(*p);
    p->setPlayHead(&ph);
    p->setRateAndBufferSizeDetails(kSr, block);
    p->prepareToPlay(kSr, block);
    return p;
}

// ---- identity, buses, parameters ------------------------------------------------------------------------------------------
static void testIdentity()
{
    RockMateProcessor p;
    CHECK(p.getName() == "ROCK-MATE", "name");
    CHECK(juce::String(kVendorName) == "RECORDMIXDIE" && juce::String(kVst3Category) == "Instrument|Drum", "identity constants");
    CHECK(p.acceptsMidi() && ! p.producesMidi() && ! p.isMidiEffect(), "MIDI in only");
    CHECK(p.getBusCount(true) == 0, "no input bus");
    CHECK(p.getBusCount(false) == 5, "five output buses");
    CHECK(p.getBus(false, 0)->getName() == "Main" && p.getBus(false, 0)->isEnabled() && p.getChannelCountOfBus(false, 0) == 2, "Main stereo, on");
    const char* names[] = { "BD", "SD", "HH", "TOM" };
    for (int v = 0; v < 4; ++v) {
        auto* b = p.getBus(false, 1 + v);
        CHECK(b->getName() == names[v], "bus %d named %s (got %s)", 1 + v, names[v], b->getName().toRawUTF8());
        CHECK(! b->isEnabled(), "direct out %s off by default", names[v]);
        CHECK(b->getDefaultLayout() == juce::AudioChannelSet::stereo(), "direct out %s is stereo when enabled", names[v]);
    }
    CHECK(p.getTotalNumOutputChannels() == 2, "two channels by default");
    auto layout = p.getBusesLayout();
    layout.outputBuses.getReference(0) = juce::AudioChannelSet::mono();
    CHECK(! p.checkBusesLayoutSupported(layout), "a mono main out is refused");
    layout = p.getBusesLayout();
    layout.outputBuses.getReference(2) = juce::AudioChannelSet::stereo();
    CHECK(p.checkBusesLayoutSupported(layout), "one direct out on, the others off");
    layout.outputBuses.getReference(3) = juce::AudioChannelSet::create5point1();
    CHECK(! p.checkBusesLayoutSupported(layout), "a 5.1 direct out is refused");
    enableAllBuses(p);
    CHECK(p.getTotalNumOutputChannels() == 10, "ten channels with every direct out");

    CHECK(p.getParameters().size() == kNumParams, "%d host parameters", p.getParameters().size());
    for (int id = 0; id < kNumParams; ++id) {
        auto* prm = dynamic_cast<juce::AudioProcessorParameterWithID*>(p.getParameters()[id]);
        CHECK(prm != nullptr && prm->paramID == shell::key(id), "parameter %d id %s", id, shell::key(id));
        CHECK(prm != nullptr && prm->isAutomatable(), "%s automatable", shell::key(id));
    }
    CHECK(p.getBypassParameter() == &p.param(kBypass), "the host's bypass is the BYPASS parameter");
    CHECK(std::isinf(p.getTailLengthSeconds()), "infinite tail (FREE mode sounds with no input)");
    CHECK(juce::String(RockMateProcessor::engineKind()) == "STUB" || juce::String(RockMateProcessor::engineKind()) == "REFERENCE"
          || juce::String(RockMateProcessor::engineKind()) == "OPTIMISED", "engine kind %s", RockMateProcessor::engineKind());
}

// ---- the sequencer through the shell ---------------------------------------------------------------------------------------
static void testSequencer()
{
    // SYNC, 120 BPM, 48 kHz: one 16th = 6000 samples. ROM D: BD on steps 1 7 9 15 -> samples 0, 36000, 48000, 84000.
    for (int block : { 512, 509, 64, 2048 }) {
        FakePlayHead ph;
        auto p = makePrepared(ph, true, block);
        int allocs = 0;
        render(*p, ph, 36000 + 7, block, {}, false, &allocs);
        DisplaySnapshot d;
        p->readDisplay(d);
        CHECK(d.lastHit[0] == 36000u, "block %d: BD of step 7 at sample 36000 (got %llu)", block, (unsigned long long) d.lastHit[0]);
        CHECK(d.step == 6 && d.running, "block %d: counter at step 7", block);
        CHECK(allocs == 0, "block %d: processBlock allocates nothing (%d)", block, allocs);
        render(*p, ph, 48000 - 36007 + 3, block);
        p->readDisplay(d);
        CHECK(d.lastHit[0] == 48000u, "block %d: BD of step 9 at 48000 (%llu)", block, (unsigned long long) d.lastHit[0]);
        CHECK(d.lastHit[2] == 48000u, "block %d: HH of step 9 at 48000", block);
    }
    // the user works at 88.2 kHz and above: the 16th grid lands on its sample at every common rate (step 7 = 0.75 s at 120 BPM)
    for (double sr : { 44100.0, 88200.0, 96000.0, 176400.0, 192000.0 }) {
        g_sr = sr;
        FakePlayHead ph;
        auto q = std::make_unique<RockMateProcessor>();
        q->setPlayHead(&ph);
        q->setRateAndBufferSizeDetails(sr, 512);
        q->prepareToPlay(sr, 512);
        const int at = int(0.75 * sr);
        int allocs = 0;
        const auto r = render(*q, ph, at + 600, 512, {}, false, &allocs);
        DisplaySnapshot d;
        q->readDisplay(d);
        CHECK(d.lastHit[0] == std::uint64_t(at), "%.1f kHz: BD of step 7 at sample %d (got %llu)", sr / 1000.0, at, (unsigned long long) d.lastHit[0]);
        CHECK(allocs == 0 && r.getMagnitude(0, 0, r.getNumSamples()) > 0.01f, "%.1f kHz: sounds, no allocation", sr / 1000.0);
        g_sr = kSr;
    }
    // block-size independence of the whole output (main and the four direct outs)
    FakePlayHead a, b;
    auto pa = makePrepared(a, true, 512), pb = makePrepared(b, true, 509);
    const auto ra = render(*pa, a, 96000, 512), rb = render(*pb, b, 96000, 509);
    float diff = 0.f;
    for (int c = 0; c < ra.getNumChannels(); ++c)
        for (int i = 0; i < ra.getNumSamples(); ++i) diff = juce::jmax(diff, std::fabs(ra.getSample(c, i) - rb.getSample(c, i)));
    CHECK(diff == 0.f, "512- and 509-sample blocks give bit-identical output on all 10 channels (max diff %g)", double(diff));
    float peakMain = 0.f, peakBD = 0.f;
    for (int i = 0; i < ra.getNumSamples(); ++i) { peakMain = juce::jmax(peakMain, std::fabs(ra.getSample(0, i))); peakBD = juce::jmax(peakBD, std::fabs(ra.getSample(2, i))); }
    CHECK(peakMain > 0.01f && peakBD > 0.01f, "main and the BD direct out sound (%g, %g)", double(peakMain), double(peakBD));
    float lr = 0.f;
    for (int i = 0; i < ra.getNumSamples(); ++i) lr = juce::jmax(lr, std::fabs(ra.getSample(0, i) - ra.getSample(1, i)));
    CHECK(lr == 0.f, "the main out carries the mono AMP signal on both channels");

    // the shell feeds the engine what a directly driven engine gets (no MIDI): bit-identical
    {
        FakePlayHead ph;
        auto p = makePrepared(ph, false, 480);
        const auto viaShell = render(*p, ph, 48000, 480);
        Engine e;   // the shell's order: parameters and unit first, then prepare()
        for (int id = 0; id < kNumParams; ++id) e.setParam(id, shell::defaultPlain(id));
        e.setUnitSeed(shell::kDefaultSeed);
        e.prepare(kSr, 480);
        Pattern user[kNumRhythms];
        for (int r = 0; r < kNumRhythms; ++r) user[r] = romPattern(r);
        e.stageUserPatterns(user);
        std::vector<float> L(480), R(480);
        float maxd = 0.f;
        double ppq = 0.0;
        for (int blk = 0; blk < 100; ++blk) {
            HostInfo h; h.playing = true; h.ppqValid = true; h.bpm = 120.0; h.ppqAtBlockStart = ppq; h.barStartPpq = std::floor(ppq / 4.0) * 4.0;
            float* m[2] = { L.data(), R.data() };
            e.process(h, nullptr, 0, m, nullptr, 480);
            for (int i = 0; i < 480; ++i) maxd = juce::jmax(maxd, std::fabs(L[size_t(i)] - viaShell.getSample(0, blk * 480 + i)));
            ppq += 480.0 * 120.0 / 60.0 / kSr;
        }
        CHECK(maxd == 0.f, "the shell's output equals a directly driven engine's (max diff %g)", double(maxd));
    }
    // host stopped in SYNC: silence after the tails; FREE plays on its own clock
    {
        FakePlayHead ph;
        ph.playing = false;
        auto p = makePrepared(ph, false);
        const auto r = render(*p, ph, 24000, 512);
        CHECK(silent(r, 0, 0, 24000), "SYNC with the host stopped is silent (peak %.1f dBFS)", double(peakDb(r, 0, 0, 24000)));
        setParam(*p, kClock, 1.0);
        const auto r2 = render(*p, ph, 24000, 512);
        CHECK(r2.getMagnitude(0, 0, 24000) > 0.01f, "FREE plays with the host stopped");
        DisplaySnapshot d;
        p->readDisplay(d);
        CHECK(d.freeBpm > 30.f && d.freeBpm < 400.f, "a modelled FREE tempo (%g BPM)", double(d.freeBpm));
    }
}

// ---- MIDI -------------------------------------------------------------------------------------------------------------------------
static void testMidi()
{
    FakePlayHead ph;
    ph.playing = false;
    auto p = makePrepared(ph, true);
    setParam(*p, kClock, 1.0);
    setParam(*p, kRun, 0.0);                     // stopped: only MIDI sounds
    const auto r = render(*p, ph, 1024, 512, { { 100, juce::MidiMessage::noteOn(1, 36, (juce::uint8) 100) } });
    const auto log = p->lastEventsForTests();
    juce::ignoreUnused(log);
    CHECK(silent(r, 2, 0, 100), "the BD direct out is silent before the note (peak %.1f dBFS)", double(peakDb(r, 2, 0, 100)));
    const int first = onset(r, 2);
    CHECK(first >= 100 && first <= 148, "C1 at sample 100 strikes BD there: onset (> -60 dBFS) within 1 ms (got %d)", first);
    for (int c : { 4, 6, 8 }) CHECK(silent(r, c, 0, 1024), "only the BD direct out sounds (channel %d: %.1f dBFS)", c, double(peakDb(r, c, 0, 1024)));
    // the events handed to the engine carry the offsets
    render(*p, ph, 512, 512, { { 37, juce::MidiMessage::noteOn(1, 42, 0.5f) }, { 300, juce::MidiMessage::noteOn(10, 38, 1.0f) } });
    auto ev = p->lastEventsForTests();
    CHECK(ev.count == 2 && ev.events[0].type == kEvTrigger && ev.events[0].voice == 2 && ev.events[0].offset == 37
          && std::fabs(ev.events[0].value - 0.5f) < 0.01f, "F#1 -> HH trigger at 37, velocity 0.5");
    CHECK(ev.count == 2 && ev.events[1].voice == 1 && ev.events[1].offset == 300, "D1 on channel 10 -> SD at 300 (omni)");
    // rhythm select, SOLO, START/STOP
    render(*p, ph, 512, 512, { { 10, juce::MidiMessage::noteOn(1, 26, 1.0f) } });
    ev = p->lastEventsForTests();
    CHECK(ev.count == 1 && ev.events[0].type == kEvSelectRhythm && ev.events[0].voice == 2 && ev.events[0].offset == 10, "D0 selects C at 10");
    CHECK(p->getIndex(kRhythm) == 2, "the RHYTHM parameter follows (C)");
    render(*p, ph, 512, 512, { { 5, juce::MidiMessage::noteOn(1, 30, 1.0f) }, { 400, juce::MidiMessage::noteOff(1, 30) } });
    ev = p->lastEventsForTests();
    CHECK(ev.count == 2 && ev.events[0].type == kEvSoloOn && ev.events[1].type == kEvSoloOff && ev.events[1].offset == 400, "F#0 holds SOLO");
    render(*p, ph, 512, 512, { { 5, juce::MidiMessage::noteOn(1, 30, 1.0f) } });
    CHECK(p->soloHeld(), "the MIDI SOLO note is seen by the panel");
    render(*p, ph, 512, 512, { { 5, juce::MidiMessage::allNotesOff(1) } });
    CHECK(! p->soloHeld(), "All Notes Off releases it");
    CHECK(p->getIndex(kRun) == 0, "stopped before START");
    render(*p, ph, 512, 512, { { 64, juce::MidiMessage::noteOn(1, 31, 1.0f) } });
    ev = p->lastEventsForTests();
    CHECK(p->getIndex(kRun) == 1 && ev.count == 1 && ev.events[0].type == kEvStart && ev.events[0].offset == 64, "G0 starts at 64 (kEvStart)");
    render(*p, ph, 512, 512, { { 64, juce::MidiMessage::noteOn(1, 31, 1.0f) } });
    ev = p->lastEventsForTests();
    CHECK(p->getIndex(kRun) == 0 && ev.count == 1 && ev.events[0].type == kEvStop && ev.events[0].offset == 64, "G0 again stops at 64 (kEvStop)");
    // learn
    p->startLearn(3);
    CHECK(p->learningVoice() == 3, "learning TOM");
    render(*p, ph, 512, 512, { { 0, juce::MidiMessage::noteOn(1, 50, 1.0f) } });
    CHECK(p->voiceNote(3) == 50 && p->learningVoice() == -1, "the next note-on is TOM's note (%d)", p->voiceNote(3));
    ev = p->lastEventsForTests();
    CHECK(ev.count == 0, "the learned note-on itself does not strike");
    render(*p, ph, 512, 512, { { 12, juce::MidiMessage::noteOn(1, 50, 1.0f) } });
    ev = p->lastEventsForTests();
    CHECK(ev.count == 1 && ev.events[0].voice == 3 && ev.events[0].offset == 12, "D2 now strikes TOM");
    p->setVoiceNote(3, 41);
    // pad from the panel: next block, offset 0
    p->padHit(1);
    render(*p, ph, 512, 512);
    ev = p->lastEventsForTests();
    CHECK(ev.count == 1 && ev.events[0].type == kEvTrigger && ev.events[0].voice == 1 && ev.events[0].offset == 0, "a pad strikes SD");
    // velocity: FIXED ignores it, VELOCITY scales
    auto peakOf = [&](float vel) {
        auto q = makePrepared(ph, true);
        setParam(*q, kClock, 1.0); setParam(*q, kRun, 0.0);
        setParam(*q, kVelocity, 1.0);
        return render(*q, ph, 2048, 512, { { 0, juce::MidiMessage::noteOn(1, 36, vel) } }).getMagnitude(2, 0, 2048);
    };
    CHECK(peakOf(0.25f) < 0.5f * peakOf(1.0f), "VELOCITY: a soft note is quieter");
}

// ---- START / STOP at their samples (contract rev. 4) ---------------------------------------------------------------------------
static std::uint64_t clockNow(RockMateProcessor& p) { DisplaySnapshot d; p.readDisplay(d); return d.sampleClock; }

static void testStartStop()
{
    // HOST SYNC, 120 BPM: ROM D has BD + HH on step 7 = sample 36000 and on step 9 = 48000.
    for (int bs : { 509, 77, 1031, 512 }) {
        const int k = 36000 / bs, blockEnd = (k + 1) * bs;
        if (blockEnd - 1 <= 36000) continue;                       // no room after the hit in its own block
        const int stopAt = 36000 + (blockEnd - 1 - 36000) / 2 + ((blockEnd - 1 - 36000) / 2 % 2 == 0 ? 1 : 0);
        FakePlayHead ph;
        auto p = makePrepared(ph, false, bs);
        render(*p, ph, blockEnd, bs, { { juce::jmin(stopAt, blockEnd - 1), juce::MidiMessage::noteOn(1, 31, 1.0f) } });
        DisplaySnapshot d;
        p->readDisplay(d);
        CHECK(d.lastHit[0] == 36000u && d.lastHit[2] == 36000u, "block %d: a MIDI STOP at %d keeps the hit at 36000 in the same block (BD %llu)",
              bs, stopAt, (unsigned long long) d.lastHit[0]);
        CHECK(! d.running && p->getIndex(kRun) == 0, "block %d: stopped", bs);
        render(*p, ph, 24000, bs);
        p->readDisplay(d);
        CHECK(d.lastHit[0] == 36000u && d.lastHit[2] == 36000u, "block %d: nothing after the STOP (step 9 at 48000 does not sound)", bs);
    }
    // a MIDI STOP just before a hit in the same block suppresses it
    {
        FakePlayHead ph;
        auto p = makePrepared(ph, false, 509);
        const int k = 36000 / 509;
        render(*p, ph, (k + 1) * 509, 509, { { 35995, juce::MidiMessage::noteOn(1, 31, 1.0f) } });
        DisplaySnapshot d;
        p->readDisplay(d);
        CHECK(k * 509 <= 35995 && d.lastHit[0] < 36000u, "a STOP at 35995 silences the hit due at 36000 (BD %llu)", (unsigned long long) d.lastHit[0]);
    }
    // a MIDI START at an odd offset in FREE: step 1 (BD in ROM D) sounds at that sample, silence before it
    for (int bs : { 509, 77, 1031 }) {
        FakePlayHead ph;
        ph.playing = false;
        auto p = makePrepared(ph, false, bs);
        setParam(*p, kClock, 1.0);
        setParam(*p, kRun, 0.0);
        render(*p, ph, ((24000 + bs - 1) / bs) * bs, bs);              // stopped, settled (0.5 s, whole blocks)
        const std::uint64_t base = clockNow(*p);
        const int startAt = bs * 3 + (bs / 2 | 1);                      // an odd offset in the fourth block
        const auto r = render(*p, ph, bs * 8, bs, { { startAt, juce::MidiMessage::noteOn(1, 31, 1.0f) } });
        DisplaySnapshot d;
        p->readDisplay(d);
        CHECK(d.lastHit[0] == base + std::uint64_t(startAt), "block %d: MIDI START at +%d fires step 1 there (BD at +%lld)", bs, startAt,
              (long long) (d.lastHit[0] - base));
        CHECK(silent(r, 0, 0, startAt), "block %d: silent before the START (%.1f dBFS)", bs, double(peakDb(r, 0, 0, startAt)));
        const int on = onset(r, 0, startAt);
        CHECK(on >= startAt && on <= startAt + 96, "block %d: the main out sounds from the START (onset +%d)", bs, on - startAt);
    }
    // the panel's START / STOP: at the start of the next block
    {
        FakePlayHead ph;
        ph.playing = false;
        auto p = makePrepared(ph, false, 509);
        setParam(*p, kClock, 1.0);
        render(*p, ph, 509 * 20, 509);
        p->toggleRun();                                                // STOP
        render(*p, ph, 509, 509);
        auto ev = p->lastEventsForTests();
        DisplaySnapshot d;
        p->readDisplay(d);
        CHECK(ev.count == 1 && ev.events[0].type == kEvStop && ev.events[0].offset == 0 && ! d.running, "panel STOP: kEvStop at the block start");
        render(*p, ph, 509 * 10, 509);
        const std::uint64_t base = clockNow(*p);
        p->toggleRun();                                                // START
        render(*p, ph, 509, 509);
        ev = p->lastEventsForTests();
        p->readDisplay(d);
        CHECK(ev.count == 1 && ev.events[0].type == kEvStart && ev.events[0].offset == 0 && d.running, "panel START: kEvStart at the block start");
        CHECK(d.lastHit[0] == base, "panel START: step 1 at the block's first sample (BD at +%lld)", (long long) (d.lastHit[0] - base));
    }
}

// ---- patterns, bypass ------------------------------------------------------------------------------------------------------------
// ---- buffer growth: a host changing its buffer size never restarts the sound; a new sample rate re-prepares ----------
static void testBufferGrowth()
{
    FakePlayHead a, b;
    auto pa = makePrepared(a, true, 512), pb = makePrepared(b, true, 512);
    const int n1 = 512 * 40;
    render(*pa, a, n1, 512);
    render(*pb, b, n1, 512);
    // A: the host grows its buffer to 2048, then to 8192 (past the prepared 4096: run in two pieces), then shrinks to 256;
    // B keeps 512 throughout. Same sound to the bit on all 10 channels means nothing restarted or re-settled.
    const int n2 = 2048 * 12, n3 = 8192 * 3, n4 = 256 * 40, total = n2 + n3 + n4;
    juce::AudioBuffer<float> ra(pa->getTotalNumOutputChannels(), total);
    int allocs = 0;
    pa->setRateAndBufferSizeDetails(kSr, 2048);
    pa->prepareToPlay(kSr, 2048);
    auto r2 = render(*pa, a, n2, 2048, {}, false, &allocs);
    pa->setRateAndBufferSizeDetails(kSr, 8192);
    pa->prepareToPlay(kSr, 8192);
    auto r3 = render(*pa, a, n3, 8192, {}, false, &allocs);
    pa->setRateAndBufferSizeDetails(kSr, 256);
    pa->prepareToPlay(kSr, 256);
    auto r4 = render(*pa, a, n4, 256, {}, false, &allocs);
    for (int c = 0; c < ra.getNumChannels(); ++c) {
        ra.copyFrom(c, 0, r2, c, 0, n2);
        ra.copyFrom(c, n2, r3, c, 0, n3);
        ra.copyFrom(c, n2 + n3, r4, c, 0, n4);
    }
    const auto rb = render(*pb, b, total, 512);
    float diff = 0.f;
    for (int c = 0; c < ra.getNumChannels(); ++c)
        for (int i = 0; i < total; ++i) diff = juce::jmax(diff, std::fabs(ra.getSample(c, i) - rb.getSample(c, i)));
    CHECK(diff == 0.f, "buffer 512 -> 2048 -> 8192 -> 256: bit-identical to 512 throughout on all 10 channels (max diff %g)", double(diff));
    CHECK(rb.getMagnitude(0, 0, total) > kOnset, "the comparison is of a playing pattern");
    CHECK(clockNow(*pa) == std::uint64_t(n1 + total), "the counter's clock ran on through the buffer changes (%llu)", (unsigned long long) clockNow(*pa));
    CHECK(allocs == 0, "no allocation in processBlock after the buffer grew (%d)", allocs);
    // a new sample rate does re-prepare (the circuits are re-solved for it): the engine's clock starts again
    pa->setRateAndBufferSizeDetails(96000.0, 512);
    pa->prepareToPlay(96000.0, 512);
    g_sr = 96000.0;
    render(*pa, a, 9600, 512);
    g_sr = kSr;
    CHECK(clockNow(*pa) == 9600u, "a sample-rate change re-prepares the engine (clock %llu)", (unsigned long long) clockNow(*pa));
}

static void testEditAndBypass()
{
    FakePlayHead ph;
    auto p = makePrepared(ph, true);
    CHECK(p->getIndex(kBank) == 0 && ! p->isUserEdited(3), "ROM D, USER D unedited");
    p->matrixClick(0, 1);                    // BD on step 2 of ROM D: copied into USER D, bank -> USER
    CHECK(p->getIndex(kBank) == 1 && p->isUserEdited(3), "the edit moved to USER D");
    CHECK(shell::hasHit(p->userPatterns()[3], 0, 1), "USER D has BD on step 2");
    render(*p, ph, 6000 + 3, 512);
    DisplaySnapshot d;
    p->readDisplay(d);
    CHECK(d.lastHit[0] == 6000u && d.bank == 1, "the engine plays the edit: BD at step 2 = sample 6000 (%llu)", (unsigned long long) d.lastHit[0]);
    setParam(*p, kSolo, 1.0);
    const auto before = p->userPatterns()[3];
    CHECK(p->matrixClick(0, 3) == shell::MatrixClick::none, "no edit while SOLO is held");
    CHECK(shell::samePattern(before, p->userPatterns()[3]), "USER D unchanged");
    setParam(*p, kSolo, 0.0);
    // lead decision: a ROM click while USER D holds edits applies nothing and shows USER D
    setParam(*p, kBank, 0.0);
    const auto edits = p->userPatterns()[3];
    CHECK(p->matrixClick(2, 4) == shell::MatrixClick::showUserEdits, "ROM click with USER edits: show them");
    CHECK(shell::samePattern(edits, p->userPatterns()[3]) && p->getIndex(kBank) == 1, "the edits are kept and shown (bank USER)");
    // RESET TO ROM, undoable
    CHECK(p->resetUserToRom(3) && ! p->isUserEdited(3) && p->undoResetRhythm() == 3, "RESET D TO ROM");
    CHECK(! p->resetUserToRom(3), "a second reset has nothing to do");
    CHECK(p->undoResetUserToRom() && shell::samePattern(edits, p->userPatterns()[3]) && ! p->canUndoReset(), "UNDO restores USER D");
    p->resetUserToRom(3);
    setParam(*p, kBank, 0.0);
    CHECK(p->matrixClick(0, 5) == shell::MatrixClick::copiedFromRom, "after a reset a ROM click copies again");
    CHECK(! p->canUndoReset(), "a newer edit drops the stale undo");
    p->matrixClick(0, 5);                    // back to the ROM state
    p->matrixClick(0, 1);                    // the step-2 edit again, for what follows

    // bypass: a 10 ms fade to exact silence; the counter carries on
    setParam(*p, kClock, 1.0);
    render(*p, ph, 4800, 512);
    setParam(*p, kBypass, 1.0);
    const auto r = render(*p, ph, 9600, 512);
    CHECK(r.getMagnitude(0, 960, 9600 - 960) == 0.f, "bypassed: exact silence after the fade");
    for (int c = 2; c < 10; ++c) CHECK(r.getMagnitude(c, 960, 9600 - 960) == 0.f, "bypassed: direct out channel %d silent", c);
    float step = 0.f;
    for (int i = 1; i < 960; ++i) step = juce::jmax(step, std::fabs(r.getSample(0, i) - r.getSample(0, i - 1)));
    CHECK(step < 0.2f, "no click into bypass (largest step %g)", double(step));
    DisplaySnapshot d1, d2;
    p->readDisplay(d1);
    render(*p, ph, 24000, 512);
    p->readDisplay(d2);
    CHECK(d2.bypassed && d2.step != d1.step, "the counter keeps going while bypassed");
    setParam(*p, kBypass, 0.0);
    CHECK(render(*p, ph, 48000, 512).getMagnitude(0, 0, 48000) > 0.01f, "sound returns");
    // the host's bypass call
    const auto rb = render(*p, ph, 9600, 512, {}, true);
    CHECK(rb.getMagnitude(0, 960, 9600 - 960) == 0.f, "processBlockBypassed fades to silence too");
    CHECK(p->getIndex(kBypass) == 0, "processBlockBypassed does not change the parameter");
}

// ---- state --------------------------------------------------------------------------------------------------------------------------
static juce::String stateText(RockMateProcessor& p)
{
    juce::MemoryBlock mb;
    p.getStateInformation(mb);
    return mb.toString();
}

static void testState()
{
    RockMateProcessor a;
    setParam(a, kTempo, 63.0);
    setParam(a, kTrimBdPit, 21.0);
    setParam(a, kOsRender, 2.0);
    setParam(a, kClock, 1.0);
    a.matrixClick(3, 2);
    setParam(a, kSolo, 1.0);
    a.setVoiceNote(2, 44);
    a.setUnitSeed(2024);
    a.setView(shell::View::inside);
    const juce::String t = stateText(a);
    CHECK(t.startsWith("ROCKMATESTATE 1\n"), "state header");
    RockMateProcessor b;
    b.setStateInformation(t.toRawUTF8(), int(t.getNumBytesAsUTF8()));
    for (int id = 0; id < kNumParams; ++id)
        if (shell::isSessionParam(id)) CHECK(a.getNorm(id) == b.getNorm(id), "%s recalled", shell::key(id));
    CHECK(b.getIndex(kSolo) == 0, "SOLO is not recalled held");
    CHECK(b.getIndex(kOsRender) == 2, "an explicit RENDER quality is kept (OS03)");
    CHECK(shell::samePattern(a.userPatterns()[3], b.userPatterns()[3]) && b.isUserEdited(3), "USER D recalled");
    CHECK(b.voiceNote(2) == 44 && b.unitSeed() == 2024u && b.view() == shell::View::inside, "MIDI map, unit, view recalled");
    setParam(a, kSolo, 0.0);
    const juce::String t2 = stateText(b);
    CHECK(t2 == stateText(a), "save -> load -> save is identical");
    // repeated recall, and a foreign state changes nothing
    RockMateProcessor c;
    c.setStateInformation(t2.toRawUTF8(), int(t2.getNumBytesAsUTF8()));
    c.setStateInformation(t2.toRawUTF8(), int(t2.getNumBytesAsUTF8()));
    CHECK(stateText(c) == t2, "recalled twice: the same");
    const char* foreign = "JIVASTATE 1\nparam.tempo=3f000000\n";
    c.setStateInformation(foreign, int(std::strlen(foreign)));
    CHECK(stateText(c) == t2, "a foreign state changes nothing");
    // a fresh instance's defaults (OS02)
    RockMateProcessor d;
    CHECK(d.getIndex(kOsPlay) == 0 && d.getIndex(kOsRender) == 0 && d.getIndex(kBypass) == 0, "new instance: 1x / 1x, not bypassed");
}

// ---- presets ------------------------------------------------------------------------------------------------------------------------
static void testPresets(const juce::File& dir)
{
    PresetStore::setDefaultDirectoryForTests(dir);
    RockMateProcessor p;
    p.presetStore().setDirectory(dir);
    auto menu = p.presetMenu();
    CHECK(menu.size() == size_t(4 + shell::numStockPresets()) && menu[2].type == shell::MenuRow::Type::emptyNote, "Default, USER (empty), STOCK");
    CHECK(p.currentPresetName() == "Default" && ! p.presetHasUnsavedChanges(), "Default, unmodified");
    CHECK(p.stepPreset(+1) && p.currentPreset().kind == shell::PresetKind::stock, "next from Default: the first STOCK (USER is empty)");
    const auto stock0 = p.currentPreset();
    setParam(p, kTrimNoise, 90.0);
    CHECK(p.presetHasUnsavedChanges(), "a change marks the preset modified");
    p.matrixClick(0, 3);
    const auto saved = p.saveUserPreset("  Live Set  ");
    CHECK(saved.ok && saved.message == "SAVED" && saved.name == "Live Set", "save: %s", saved.message.toRawUTF8());
    CHECK(dir.getChildFile("Live Set.rockmatepreset").existsAsFile(), "the file is on disk");
    CHECK(p.currentPreset().kind == shell::PresetKind::user && ! p.presetHasUnsavedChanges(), "the saved preset is selected, unmodified");
    const auto userBank = p.userPatterns();
    // a stock preset leaves the USER patterns and the unit alone
    p.setUnitSeed(99);
    CHECK(p.loadPreset(stock0), "load the stock preset again");
    CHECK(shell::samePattern(p.userPatterns()[3], userBank[3]) && p.unitSeed() == 99u, "STOCK keeps patterns and unit");
    // the user preset brings its patterns, unit and NOISE back
    p.setUserPatterns(shell::romCopies());
    CHECK(p.loadPreset({ shell::PresetKind::user, "Live Set" }), "load the user preset");
    CHECK(shell::samePattern(p.userPatterns()[3], userBank[3]) && p.unitSeed() == shell::kDefaultSeed
          && std::fabs(p.getPlain(kTrimNoise) - 90.0) < 0.01, "USER restores patterns, unit and parameters");
    // a preset never touches the transport or the session's quality choices
    setParam(p, kOsPlay, 1.0);
    setParam(p, kBypass, 1.0);
    p.loadPreset({});
    CHECK(p.getIndex(kOsPlay) == 1 && p.getIndex(kBypass) == 1, "Default leaves OS and bypass alone");
    setParam(p, kBypass, 0.0);
    // order: Default -> USER -> STOCK, wrapping
    p.loadPreset({});
    p.stepPreset(+1);
    CHECK(p.currentPreset().name == "Live Set", "next from Default: the USER preset");
    p.loadPreset({});
    p.stepPreset(-1);
    CHECK(p.currentPreset().kind == shell::PresetKind::stock && p.currentPreset().name == shell::stockPreset(shell::numStockPresets() - 1).name,
          "previous from Default wraps to the last STOCK");
    // the name of a stock preset is allowed for a user preset, and both stay
    CHECK(p.saveUserPreset(shell::stockPreset(0).name).ok, "a user preset named like a stock one");
    int count = 0;
    for (const auto& r : p.presetMenu()) if (r.label == shell::stockPreset(0).name) ++count;
    CHECK(count == 2, "both are listed");
    const auto bad = p.saveUserPreset("   ");
    CHECK(! bad.ok && bad.message == "NOT SAVED: EMPTY NAME", "an empty name is refused visibly");
    // DRAG MIDI
    const auto f = p.writeMidiClipFile();
    CHECK(f.existsAsFile() && f.getFileExtension() == ".mid" && f.getSize() > 30, "DRAG MIDI writes a .mid file (%s)", f.getFullPathName().toRawUTF8());
    PresetStore::setDefaultDirectoryForTests({});
}

// ---- editor --------------------------------------------------------------------------------------------------------------------------
static juce::MouseEvent mouseAt(juce::Component& c, juce::Point<float> local, juce::ModifierKeys mods = {})
{
    auto src = juce::Desktop::getInstance().getMainMouseSource();
    return juce::MouseEvent(src, local, mods, 1.0f, 0.f, 0.f, 0.f, 0.f, &c, &c, juce::Time::getCurrentTime(), local,
                            juce::Time::getCurrentTime(), 1, false);
}

template <typename T> static T* findChild(juce::Component& root, std::function<bool(T&)> pred = nullptr)
{
    for (auto* c : root.getChildren()) {
        if (auto* t = dynamic_cast<T*>(c)) if (! pred || pred(*t)) return t;
        if (auto* r = findChild<T>(*c, pred)) return r;
    }
    return nullptr;
}

// TextEditor delivers Return to its listeners through the message queue
static void pump() { juce::MessageManager::getInstance()->runDispatchLoopUntil(60); }

static void clickInner(juce::Component& c, juce::Point<float> innerPt, juce::ModifierKeys mods = {})
{
    const auto local = innerPt - c.getPosition().toFloat();
    c.mouseDown(mouseAt(c, local, mods));
    c.mouseUp(mouseAt(c, local, mods));
}

// ---- the stave box's step strips: from one step to the next, the box changes only within [x - 8, x + 10] of the old and the
// new step (what StaveBox repaints); every ROM rhythm and seeded random USER patterns (16ths, flags, triplets), at 2x
static void testStaveStrips()
{
    constexpr float S = 2.f;
    const float bx = ui::face::kBox[3][0], by = ui::face::kBox[3][1];
    const juce::Rectangle<int> area(int(bx) - 26, int(by) - 16, int(ui::kBoxW) + 30, int(ui::kBoxH) + 20);
    auto render = [&](const Pattern& p, int step) {
        juce::Image img(juce::Image::ARGB, int(float(area.getWidth()) * S), int(float(area.getHeight()) * S), true, juce::SoftwareImageType());
        juce::Graphics g(img);
        g.addTransform(juce::AffineTransform::translation(float(-area.getX()), float(-area.getY())).scaled(S));
        ui::StaveDraw d;
        d.bx = bx; d.by = by; d.pattern = &p; d.letter = 'D'; d.selected = true; d.live = true; d.currentStep = step; d.accents = true;
        ui::drawStaveBox(g, d);
        return img;
    };
    std::vector<Pattern> pats;
    for (int r = 0; r < kNumRhythms; ++r) pats.push_back(romPattern(r));
    juce::Random rnd(4242);
    for (int k = 0; k < 24; ++k) {
        Pattern p = romPattern(k % kNumRhythms);
        for (int v = 0; v < numVoices(); ++v) p.hits[v] = std::uint32_t(rnd.nextInt()) & ((1u << p.length) - 1u);
        pats.push_back(p);
    }
    int outside = 0, pairs = 0;
    for (const auto& p : pats) {
        const int n = int(p.length);
        std::vector<juce::Image> imgs;
        for (int i = 0; i < n; ++i) imgs.push_back(render(p, i));
        for (int i = 0; i < n; ++i) {
            const int j = (i + 1) % n;
            const float xa = ui::staveStepX(bx, p, i), xb = ui::staveStepX(bx, p, j);
            const juce::Image::BitmapData da(imgs[size_t(i)], juce::Image::BitmapData::readOnly), db(imgs[size_t(j)], juce::Image::BitmapData::readOnly);
            for (int y = 0; y < da.height; ++y)
                for (int x = 0; x < da.width; ++x) {
                    if (da.getPixelColour(x, y) == db.getPixelColour(x, y)) continue;
                    const float px = float(area.getX()) + (float(x) + 0.5f) / S;
                    const bool inA = px >= xa - 8.f && px <= xa + 10.f, inB = px >= xb - 8.f && px <= xb + 10.f;
                    if (! inA && ! inB) ++outside;
                }
            ++pairs;
        }
    }
    CHECK(outside == 0, "stave box: step to step changes stay in the two repainted strips (%d stray pixels over %d step pairs)", outside, pairs);
}

static void testEditor(const juce::File& dir)
{
    PresetStore::setDefaultDirectoryForTests(dir);
    FakePlayHead ph;
    auto p = makePrepared(ph, false);
    p->presetStore().setDirectory(dir);
    p->setUiScalePercent(100);
    std::unique_ptr<juce::AudioProcessorEditor> base(p->createEditor());
    auto* ed = dynamic_cast<RockMateEditor*>(base.get());
    CHECK(ed != nullptr, "the editor");
    if (ed == nullptr) return;
    CHECK(ed->getWidth() == 760 && ed->getHeight() == 760, "760 x 760 at 100 %%");
    CHECK(ed->isResizable() && ed->getConstrainer() != nullptr && ed->getConstrainer()->getFixedAspectRatio() == 1.0, "resizable, 1:1");
    CHECK(ed->getConstrainer()->getMinimumWidth() == 600 && ed->getConstrainer()->getMaximumWidth() == 1140, "600 .. 1140 px");
    ed->setSize(1140, 1140);
    CHECK(std::fabs(ed->scale() - 1.5f) < 1e-6f, "scale follows the size");
    ed->setSize(760, 760);
    render(*p, ph, 6000 * 4 + 100, 512);
    ed->tick();
    auto& inner = ed->innerArea();

    // RHYTHM: a letter, the dial, the wheel; the pointer animates to the letter
    auto& sel = ed->panel().selector();
    clickInner(sel, ui::face::letterCentre(0));
    CHECK(p->getIndex(kRhythm) == 0, "clicking A selects A");
    ed->tick();
    CHECK(std::fabs(ui::RhythmSelector::targetAngle(0) - std::atan2(-76.f, -44.f) * 180.f / 3.14159265f) < 1e-3f, "A's pointer angle");
    clickInner(sel, ui::face::kDial);
    CHECK(p->getIndex(kRhythm) == 1, "clicking the dial steps to B");
    sel.mouseWheelMove(mouseAt(sel, ui::face::kDial - sel.getPosition().toFloat()), juce::MouseWheelDetails { 0.f, 0.5f, false, false, false });
    CHECK(p->getIndex(kRhythm) == 2, "the wheel steps to C");
    // a stave box selects its rhythm
    auto* boxF = findChild<ui::StaveBox>(inner, [](ui::StaveBox& b) { return b.getTitle() == "Rhythm F"; });
    CHECK(boxF != nullptr, "stave box F");
    if (boxF != nullptr) { clickInner(*boxF, { 452.f + 80.f, 290.f + 30.f }); CHECK(p->getIndex(kRhythm) == 5, "clicking box F selects F"); }
    ed->tick();
    CHECK(ed->panel().matrix().columns() == 12, "F: the matrix has 12 columns");
    p->setPlainAsGesture(kRhythm, 3);
    ed->tick();
    CHECK(ed->panel().matrix().columns() == 16, "D: 16 columns");

    // TEMPO: drag up raises it, Shift is finer, double-click resets, the wheel steps, Cmd-click opens typed entry
    auto* tempo = findChild<ui::ParamKnob>(inner, [](ui::ParamKnob& k) { return k.paramId() == kTempo; });
    CHECK(tempo != nullptr, "TEMPO knob");
    if (tempo != nullptr) {
        const auto c = ui::face::kTempo - tempo->getPosition().toFloat();
        const double v0 = p->getPlain(kTempo);
        tempo->mouseDown(mouseAt(*tempo, c));
        tempo->mouseDrag(mouseAt(*tempo, c - juce::Point<float>(0.f, 16.f)));
        tempo->mouseUp(mouseAt(*tempo, c - juce::Point<float>(0.f, 16.f)));
        CHECK(std::fabs(p->getPlain(kTempo) - (v0 + 10.0)) < 0.05, "16 pt up = 10 %% (%g -> %g)", v0, p->getPlain(kTempo));
        const double v1 = p->getPlain(kTempo);
        tempo->mouseDown(mouseAt(*tempo, c, juce::ModifierKeys::shiftModifier));
        tempo->mouseDrag(mouseAt(*tempo, c - juce::Point<float>(0.f, 16.f), juce::ModifierKeys::shiftModifier));
        tempo->mouseUp(mouseAt(*tempo, c, juce::ModifierKeys::shiftModifier));
        CHECK(std::fabs(p->getPlain(kTempo) - (v1 + 1.0)) < 0.05, "Shift: 16 pt = 1 %%");
        tempo->mouseDoubleClick(mouseAt(*tempo, c));
        CHECK(std::fabs(p->getPlain(kTempo) - shell::defaultPlain(kTempo)) < 1e-4, "double-click resets");
        tempo->mouseWheelMove(mouseAt(*tempo, c), juce::MouseWheelDetails { 0.f, 0.3f, false, false, false });
        CHECK(std::fabs(p->getPlain(kTempo) - (shell::defaultPlain(kTempo) + 1.0)) < 1e-4, "a wheel notch = 1 %%");
        tempo->mouseDown(mouseAt(*tempo, c, juce::ModifierKeys::commandModifier));
        CHECK(ed->overlay().currentMode() == ui::Overlay::Mode::typedEntry, "Cmd-click: typed entry at the control");
        auto* te = findChild<juce::TextEditor>(ed->overlay());
        if (te != nullptr) {
            te->setText("80 %");
            te->keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
            pump();
        }
        CHECK(std::fabs(p->getPlain(kTempo) - 80.0) < 1e-4 && ! ed->overlay().isOpen(), "typed 80 %% applied (%g)", p->getPlain(kTempo));
    }
    // SOLO press and hold; START/STOP; SOLO RATE boxes
    auto* solo = findChild<ui::RoundButton>(inner, [](ui::RoundButton& b) { return b.getTitle() == "SOLO"; });
    auto* start = findChild<ui::RoundButton>(inner, [](ui::RoundButton& b) { return b.getTitle() == "START STOP"; });
    if (solo != nullptr && start != nullptr) {
        solo->mouseDown(mouseAt(*solo, { 26.f, 26.f }));
        CHECK(p->getIndex(kSolo) == 1, "SOLO held while pressed");
        solo->mouseUp(mouseAt(*solo, { 26.f, 26.f }));
        CHECK(p->getIndex(kSolo) == 0, "SOLO released");
        const int run0 = p->getIndex(kRun);
        start->mouseDown(mouseAt(*start, { 26.f, 26.f }));
        CHECK(p->getIndex(kRun) != run0, "START/STOP toggles RUN");
        start->mouseDown(mouseAt(*start, { 26.f, 26.f }));
    } else CHECK(false, "SOLO and START buttons exist");
    auto* rate0 = findChild<ui::SoloRateBox>(inner, [](ui::SoloRateBox& b) { return b.getTitle().endsWith("QUARTER"); });
    if (rate0 != nullptr) { clickInner(*rate0, { 664.f, 300.f }); CHECK(p->getIndex(kSoloRate) == 0, "the quarter box sets SOLO RATE"); }
    p->setPlainAsGesture(kSoloRate, 2);
    // matrix cell and pad
    auto& band = ed->panel().matrix();
    clickInner(band, band.cellRect(3, 2).getCentre());
    CHECK(p->getIndex(kBank) == 1 && shell::hasHit(p->userPatterns()[3], 3, 2), "a matrix click edits USER D, TOM step 3");
    clickInner(band, band.padRect(1).getCentre());
    render(*p, ph, 512, 512);
    CHECK(p->lastEventsForTests().count >= 1, "a pad strikes");
    // a ROM click while USER D holds edits: nothing applied, USER shown, the band says so (lead decision)
    p->setPlainAsGesture(kBank, 0);
    ed->tick();
    const auto keep = p->userPatterns()[3];
    clickInner(band, band.cellRect(0, 5).getCentre());
    CHECK(shell::samePattern(keep, p->userPatterns()[3]) && p->getIndex(kBank) == 1, "the panel keeps USER D's edits and shows USER");
    CHECK(band.noticeText().startsWith("USER D HOLDS YOUR EDITS"), "the band's notice (%s)", band.noticeText().toRawUTF8());
    ed->tick();
    CHECK(band.resetText() == "RESET D TO ROM", "the reset control is offered (%s)", band.resetText().toRawUTF8());
    band.createComponentSnapshot(band.getLocalBounds());          // paint, so the control's hit area exists
    clickInner(band, band.resetRect().getCentre());
    CHECK(p->isUserEdited(3) && band.resetText() == "CLICK AGAIN TO RESET D", "one click only arms it (%s)", band.resetText().toRawUTF8());
    band.createComponentSnapshot(band.getLocalBounds());
    clickInner(band, band.resetRect().getCentre());
    CHECK(! p->isUserEdited(3), "the second click resets USER D to ROM");
    ed->tick();
    CHECK(band.resetText().endsWith("UNDO"), "UNDO is offered (%s)", band.resetText().toRawUTF8());
    band.clickReset();
    CHECK(shell::samePattern(keep, p->userPatterns()[3]), "UNDO restores the edits");
    ed->tick();
    // right-click arms it too
    band.mouseDown(mouseAt(band, band.cellRect(1, 1).getCentre() - band.getPosition().toFloat(), juce::ModifierKeys::rightButtonModifier));
    CHECK(band.resetText() == "CLICK AGAIN TO RESET D", "right-click on the band arms RESET");
    // footer: CLOCK, BANK, INSIDE THE TIN and back
    auto* clock = findChild<ui::SegmentedSwitch>(inner);
    if (clock != nullptr) {
        clock->mouseDown(mouseAt(*clock, { 100.f, 12.f }));
        CHECK(p->getIndex(kClock) == 1, "FREE");
        clock->mouseDown(mouseAt(*clock, { 20.f, 12.f }));
        CHECK(p->getIndex(kClock) == 0, "HOST SYNC");
    }
    ed->showView(shell::View::inside);
    CHECK(ed->inside().isVisible() && ! ed->panel().isVisible() && p->view() == shell::View::inside, "INSIDE THE TIN");
    auto* trim = findChild<ui::ParamKnob>(ed->inside(), [](ui::ParamKnob& k) { return k.paramId() == kTrimBdLen; });
    if (trim != nullptr) {
        const auto c = juce::Point<float>(ui::inside::trimCentreX(3), ui::inside::kTrimCentreY) - trim->getPosition().toFloat();
        trim->mouseDown(mouseAt(*trim, c));
        trim->mouseDrag(mouseAt(*trim, c - juce::Point<float>(0.f, 20.f)));
        trim->mouseUp(mouseAt(*trim, c));
        CHECK(std::fabs(p->getPlain(kTrimBdLen) - 60.0) < 0.05, "trimmer: 20 pt = 10 %% (%g)", p->getPlain(kTrimBdLen));
    }
    auto* learn = findChild<ui::LearnButton>(ed->inside());
    if (learn != nullptr) {
        ed->tick();
        learn->mouseDown(mouseAt(*learn, { 90.f, 11.f }));
        CHECK(p->learningVoice() == 0, "a note button starts learning");
        ed->tick();
        learn->mouseDown(mouseAt(*learn, { 90.f, 11.f }));
        CHECK(p->learningVoice() == -1, "clicked again: cancelled");
    }
    const auto seed0 = p->unitSeed();
    auto* newUnit = findChild<ui::TextControl>(ed->inside(), [](ui::TextControl& t) { return t.getWidth() > 70 && t.getHeight() == 30; });
    if (newUnit != nullptr) { newUnit->mouseDown(mouseAt(*newUnit, { 10.f, 10.f })); newUnit->mouseUp(mouseAt(*newUnit, { 10.f, 10.f })); }
    CHECK(p->unitSeed() != seed0, "NEW UNIT draws a new seed");
    ed->tick();
    CHECK(ed->inside().signalPath().lamps()[1] == true, "COUNTER lamp lit while running");
    ed->showView(shell::View::panel);
    // menus: open, keyboard, Escape, outside click; selection loads
    auto& bar = ed->panel().presetBar();
    clickInner(bar, bar.nameBox().getCentre());
    CHECK(ed->overlay().currentMode() == ui::Overlay::Mode::presetMenu, "the preset menu opens");
    CHECK(ed->overlay().menuBounds().getX() == bar.nameBox().getX() && ed->overlay().menuBounds().getY() == bar.nameBox().getBottom(),
          "it extends its own box (same left edge, from its bottom edge)");
    ed->overlay().keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
    CHECK(! ed->overlay().isOpen(), "Escape dismisses");
    clickInner(bar, bar.nameBox().getCentre());
    ed->overlay().mouseDown(mouseAt(ed->overlay(), { 100.f, 400.f }));
    CHECK(! ed->overlay().isOpen(), "an outside click dismisses");
    clickInner(bar, bar.nameBox().getCentre());
    ed->overlay().keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    ed->overlay().keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
    CHECK(p->currentPreset().kind == shell::PresetKind::stock, "Down + Return loads the next entry (%s)", p->currentPresetName().toRawUTF8());
    auto* osb = findChild<ui::OsButton>(inner);
    if (osb != nullptr) {
        osb->mouseDown(mouseAt(*osb, { 10.f, 10.f }));
        CHECK(ed->overlay().currentMode() == ui::Overlay::Mode::osMenu && ed->overlay().numRows() == 9, "the OS menu: LIVE 1x 2x 4x, RENDER 1x 2x 4x 8x");
        ed->overlay().dismiss();
    }
    auto* byp = findChild<ui::BypassButton>(inner);
    if (byp != nullptr) {
        byp->mouseDown(mouseAt(*byp, { 10.f, 10.f }));
        CHECK(p->isBypassed(), "the panel's bypass sets BYPASS");
        byp->mouseDown(mouseAt(*byp, { 10.f, 10.f }));
        CHECK(! p->isBypassed(), "and clears it");
    }
    // save from the floppy: the name field, Return, the visible confirmation
    bar.startSave();
    CHECK(ed->overlay().currentMode() == ui::Overlay::Mode::nameEntry, "the floppy opens the name field in the box");
    if (auto* te = findChild<juce::TextEditor>(ed->overlay())) { te->setText("Groove 7"); te->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)); pump(); }
    CHECK(p->lastSaveResult().ok && p->currentPresetName() == "Groove 7", "saved from the panel");
    base.reset();
    PresetStore::setDefaultDirectoryForTests({});
}

// ---- snapshots ---------------------------------------------------------------------------------------------------------------------------
static void snapshots(const juce::File& out, const juce::File& dir)
{
    PresetStore::setDefaultDirectoryForTests(dir);
    out.createDirectory();
    juce::PNGImageFormat png;
    auto save = [&](RockMateEditor& ed, const juce::String& name) {
        ed.tick();
        for (float s : { 1.0f, 2.0f }) {
            const auto img = ed.createComponentSnapshot(ed.getLocalBounds(), true, s);
            const auto f = out.getChildFile(name + "_" + juce::String(int(s * 100)) + ".png");
            f.deleteFile();
            juce::FileOutputStream os(f);
            if (os.openedOk()) png.writeImageToStream(img, os);
            CHECK(f.existsAsFile() && img.getWidth() == int(760 * s), "snapshot %s", f.getFileName().toRawUTF8());
        }
    };
    auto fresh = [&](FakePlayHead& ph) {
        auto p = makePrepared(ph, false);
        p->presetStore().setDirectory(dir);
        p->setUiScalePercent(100);
        return p;
    };
    {   // the default panel, playing: D ROCK BEAT at step 7
        FakePlayHead ph;
        auto p = fresh(ph);
        render(*p, ph, 6000 * 6 + 200, 512);
        std::unique_ptr<juce::AudioProcessorEditor> e(p->createEditor());
        auto& ed = *dynamic_cast<RockMateEditor*>(e.get());
        save(ed, "panel_default");
        // playing with SOLO held
        p->setSoloHeld(true);
        render(*p, ph, 6000 * 2, 512);
        save(ed, "panel_solo_held");
        p->setSoloHeld(false);
        render(*p, ph, 512, 512);
        // the matrix edited: USER D
        p->matrixClick(0, 3);
        p->matrixClick(3, 10);
        render(*p, ph, 6000 * 3, 512);
        save(ed, "panel_user_edited");
        // a ROM click while USER D holds edits: USER shown, the notice, RESET D TO ROM offered
        p->setPlainAsGesture(kBank, 0);
        ed.tick();
        auto& band = ed.panel().matrix();
        clickInner(band, band.cellRect(2, 2).getCentre());
        save(ed, "panel_user_edits_shown");
        // F SLOW BALLAD: triplets, 12 columns
        p->setPlainAsGesture(kBank, 0);
        p->setPlainAsGesture(kRhythm, 5);
        render(*p, ph, 6000 * 4, 512);
        save(ed, "panel_F_triplets");
        p->setPlainAsGesture(kRhythm, 3);
        // menus open
        ed.overlay().openPresetMenu(ed.panel().presetBar().nameBox());
        ed.overlay().setFocusRow(3);
        save(ed, "menu_preset_open");
        ed.overlay().dismiss();
        if (auto* osb = findChild<ui::OsButton>(ed.innerArea())) ed.overlay().openOsMenu(osb->getBounds().toFloat());
        save(ed, "menu_os_open");
        ed.overlay().dismiss();
        // bypassed
        p->setBypassed(true);
        render(*p, ph, 4800, 512);
        save(ed, "panel_bypassed");
        p->setBypassed(false);
        // the inside view
        ed.showView(shell::View::inside);
        render(*p, ph, 6000 * 2 + 100, 512);
        save(ed, "inside_default");
    }
    PresetStore::setDefaultDirectoryForTests({});
}

// ---- editor cost: what the editor's 60 Hz tick and its repaints cost, playing and idle, at 1x and 2x ---------------------
// The editor sits in a parent whose CachedComponentImage collects every area the editor invalidates (as a window's peer
// would). Each frame of 1/60 s: the audio for that time is rendered, the editor's tick (poll + update) runs, and the
// collected dirty region is painted into an image at the display scale (1x; 2x = a Retina backing store), clipped to that
// region as a peer paints it. Linux: JUCE's software renderer (what the Linux peer uses). macOS: a NativeImageType image,
// i.e. CoreGraphics (what the Mac's window uses; this measures the drawing, not the window server's compositing).
struct DirtyCatcher final : juce::CachedComponentImage {
    juce::RectangleList<int> dirty;
    juce::Rectangle<int> all;
    void paint(juce::Graphics&) override {}
    bool invalidateAll() override { dirty.add(all); return true; }
    bool invalidate(const juce::Rectangle<int>& r) override { dirty.add(r.getIntersection(all)); return true; }
    void releaseResources() override {}
};

// Wraps the renderer and counts what the editor asks it to do, per painted frame: vector shapes (fills, strokes, lines),
// text runs, image copies and saved states. Clip tests are answered as JUCE's CoreGraphics context answers them (does the
// clip's BOUNDING BOX touch the area?), so the components visited, and the work counted, are what a Mac's window does;
// the pixels are still clipped exactly by the renderer underneath.
struct CountingContext final : juce::LowLevelGraphicsContext {
    juce::LowLevelGraphicsContext& in;
    long vector = 0, text = 0, images = 0, saves = 0;
    explicit CountingContext(juce::LowLevelGraphicsContext& i) : in(i) {}
    bool isVectorDevice() const override { return in.isVectorDevice(); }
    void setOrigin(juce::Point<int> p) override { in.setOrigin(p); }
    void addTransform(const juce::AffineTransform& t) override { in.addTransform(t); }
    float getPhysicalPixelScaleFactor() const override { return in.getPhysicalPixelScaleFactor(); }
    bool clipToRectangle(const juce::Rectangle<int>& r) override { return in.clipToRectangle(r); }
    bool clipToRectangleList(const juce::RectangleList<int>& r) override { return in.clipToRectangleList(r); }
    void excludeClipRectangle(const juce::Rectangle<int>& r) override { in.excludeClipRectangle(r); }
    void clipToPath(const juce::Path& p, const juce::AffineTransform& t) override { in.clipToPath(p, t); }
    void clipToImageAlpha(const juce::Image& i, const juce::AffineTransform& t) override { in.clipToImageAlpha(i, t); }
    bool clipRegionIntersects(const juce::Rectangle<int>& r) override { return in.getClipBounds().intersects(r); }
    juce::Rectangle<int> getClipBounds() const override { return in.getClipBounds(); }
    bool isClipEmpty() const override { return in.isClipEmpty(); }
    void saveState() override { ++saves; in.saveState(); }
    void restoreState() override { in.restoreState(); }
    void beginTransparencyLayer(float o) override { in.beginTransparencyLayer(o); }
    void endTransparencyLayer() override { in.endTransparencyLayer(); }
    void setFill(const juce::FillType& f) override { in.setFill(f); }
    void setOpacity(float o) override { in.setOpacity(o); }
    void setInterpolationQuality(juce::Graphics::ResamplingQuality q) override { in.setInterpolationQuality(q); }
    void fillAll() override { ++vector; in.fillAll(); }
    void fillRect(const juce::Rectangle<int>& r, bool replace) override { ++vector; in.fillRect(r, replace); }
    void fillRect(const juce::Rectangle<float>& r) override { ++vector; in.fillRect(r); }
    void fillRectList(const juce::RectangleList<float>& r) override { ++vector; in.fillRectList(r); }
    void fillPath(const juce::Path& p, const juce::AffineTransform& t) override { ++vector; in.fillPath(p, t); }
    void drawRect(const juce::Rectangle<float>& r, float w) override { ++vector; in.drawRect(r, w); }
    void strokePath(const juce::Path& p, const juce::PathStrokeType& s, const juce::AffineTransform& t) override { ++vector; in.strokePath(p, s, t); }
    void drawImage(const juce::Image& i, const juce::AffineTransform& t) override { ++images; in.drawImage(i, t); }
    void drawLine(const juce::Line<float>& l) override { ++vector; in.drawLine(l); }
    void drawLineWithThickness(const juce::Line<float>& l, float w) override { ++vector; in.drawLineWithThickness(l, w); }
    void setFont(const juce::Font& f) override { in.setFont(f); }
    const juce::Font& getFont() override { return in.getFont(); }
    void drawGlyphs(juce::Span<const juce::uint16> g, juce::Span<const juce::Point<float>> p, const juce::AffineTransform& t) override { ++text; in.drawGlyphs(g, p, t); }
    std::unique_ptr<juce::ImageType> getPreferredImageTypeForTemporaryImages() const override { return in.getPreferredImageTypeForTemporaryImages(); }
    void drawRoundedRectangle(const juce::Rectangle<float>& r, float c, float w) override { ++vector; in.drawRoundedRectangle(r, c, w); }
    void fillRoundedRectangle(const juce::Rectangle<float>& r, float c) override { ++vector; in.fillRoundedRectangle(r, c); }
    void drawEllipse(const juce::Rectangle<float>& r, float w) override { ++vector; in.drawEllipse(r, w); }
    void fillEllipse(const juce::Rectangle<float>& r) override { ++vector; in.fillEllipse(r); }
    uint64_t getFrameId() const override { return in.getFrameId(); }
};

struct CostRow {
    juce::String name;
    int frames = 0, painted = 0;
    double tickMsSum = 0, paintMsSum = 0, paintMax = 0, dirtyPx = 0, p95 = 0;
    long tickAllocs = 0, paintAllocs = 0;
    long vector = 0, text = 0, images = 0, saves = 0;
};

static juce::String costLine(const CostRow& r, double seconds)
{
    char buf[400];
    const double meanPaint = r.painted > 0 ? r.paintMsSum / r.painted : 0.0;
    const double pf = r.painted > 0 ? double(r.painted) : 1.0;
    std::snprintf(buf, sizeof(buf), "%-34s %5d/%-4d %8.0f  %7.3f %7.3f %7.3f   %7.2f  %6.2f   %6.2f %%   %5.1f %5.1f   %6.1f %5.1f %5.1f %5.1f",
                  r.name.toRawUTF8(), r.painted, r.frames, r.painted > 0 ? r.dirtyPx / r.painted : 0.0, meanPaint, r.p95, r.paintMax,
                  r.paintMsSum / seconds, r.tickMsSum / seconds, (r.paintMsSum + r.tickMsSum) / seconds / 10.0,
                  r.frames > 0 ? double(r.tickAllocs) / r.frames : 0.0, r.painted > 0 ? double(r.paintAllocs) / r.painted : 0.0,
                  double(r.vector) / pf, double(r.text) / pf, double(r.images) / pf, double(r.saves) / pf);
    return buf;
}

static double msSince(juce::int64 t0)
{
    return juce::Time::highResolutionTicksToSeconds(juce::Time::getHighResolutionTicks() - t0) * 1000.0;
}

static void editorCost(const juce::File& outFile, const juce::File& dir, const juce::String& only = {})
{
    PresetStore::setDefaultDirectoryForTests(dir);
    constexpr int kFrames = 600;                       // 10 s at 60 Hz
    constexpr int kWarm = 60;
    const double seconds = double(kFrames) / 60.0;
    juce::StringArray lines;
   #if JUCE_MAC
    lines.add("renderer: CoreGraphics (NativeImageType bitmap context)");
   #else
    lines.add("renderer: JUCE software renderer (what the Linux peer uses)");
   #endif
    lines.add("each scenario: 600 frames of 1/60 s (10 s) after 60 warm-up frames; D ROCK BEAT, HOST SYNC 120 BPM; 48 kHz, 400-sample blocks");
    lines.add("window pt x display scale | frames painted/total | dirty px per painted frame (pt^2) | paint ms per painted frame: mean p95 max | paint ms/s | tick ms/s | one core % | allocations per tick, per painted frame | per painted frame: vector shapes, text runs, image copies, saved states (clip tests answered as CoreGraphics answers them: by the clip's bounding box)");
    auto run = [&](const juce::String& name, int pt, float scale, bool playing, bool inside, bool solo) {
        if (only.isNotEmpty() && ! name.contains(only)) return;
        FakePlayHead ph;
        ph.playing = playing;
        auto p = makePrepared(ph, false, 400);
        p->presetStore().setDirectory(dir);
        p->setUiScalePercent(100);
        juce::Component host;
        std::unique_ptr<juce::AudioProcessorEditor> base(p->createEditor());
        auto& ed = *dynamic_cast<RockMateEditor*>(base.get());
        // the harness drives the ticks: no message loop runs here, so the editor's own timer never fires
        ed.setSize(pt, pt);
        host.setSize(pt, pt);
        host.addAndMakeVisible(ed);
        host.setVisible(true);
        auto* catcher = new DirtyCatcher();
        catcher->all = host.getLocalBounds();
        host.setCachedComponentImage(catcher);
        if (inside) ed.showView(shell::View::inside);
        if (solo) p->setSoloHeld(true);
        const int W = int(std::lround(float(pt) * scale));
        juce::Image img(juce::Image::ARGB, W, W, true, juce::NativeImageType());
        CostRow r;
        r.name = name;
        std::vector<double> paints;
        for (int f = 0; f < kFrames + kWarm; ++f) {
            render(*p, ph, 800, 400);
            g_allocs.store(0);
            g_countAllocs = true;
            const auto t0 = juce::Time::getHighResolutionTicks();
            ed.timerTick();
            const double tickMs = msSince(t0);
            g_countAllocs = false;
            const int tickAllocs = g_allocs.load();
            juce::RectangleList<int> dirty;
            dirty.swapWith(catcher->dirty);
            dirty.consolidate();
            double paintMs = 0.0;
            int paintAllocs = 0;
            if (! dirty.isEmpty()) {
                g_allocs.store(0);
                g_countAllocs = true;
                const auto t1 = juce::Time::getHighResolutionTicks();
                {
                    // as a peer does: the dirty rectangles clip the context in device pixels, then the display scale
                    juce::RectangleList<int> device;
                    for (const auto& rc : dirty) device.add((rc.toFloat() * scale).getSmallestIntegerContainer());
                    auto inner = img.createLowLevelContext();
                    CountingContext counting(*inner);
                    juce::Graphics g(counting);
                    g.reduceClipRegion(device);
                    g.addTransform(juce::AffineTransform::scale(scale));
                    ed.paintEntireComponent(g, true);
                    if (f >= kWarm) { r.vector += counting.vector; r.text += counting.text; r.images += counting.images; r.saves += counting.saves; }
                }
                paintMs = msSince(t1);
                g_countAllocs = false;
                paintAllocs = g_allocs.load();
            }
            if (f < kWarm) continue;
            ++r.frames;
            r.tickMsSum += tickMs;
            r.tickAllocs += tickAllocs;
            if (! dirty.isEmpty()) {
                ++r.painted;
                r.paintMsSum += paintMs;
                r.paintMax = juce::jmax(r.paintMax, paintMs);
                r.paintAllocs += paintAllocs;
                double a = 0;
                for (const auto& rc : dirty) a += double(rc.getWidth()) * rc.getHeight();
                r.dirtyPx += a;
                paints.push_back(paintMs);
            }
        }
        if (! paints.empty()) {
            std::sort(paints.begin(), paints.end());
            r.p95 = paints[size_t(std::min(paints.size() - 1, size_t(0.95 * double(paints.size()))))];
        }
        lines.add(costLine(r, seconds));
        // a full repaint (opening the window, a resize, a view switch): the mean of 20
        if (name.startsWith("PANEL") && playing && ! solo) {
            double sum = 0;
            for (int k = 0; k < 20; ++k) {
                const auto t1 = juce::Time::getHighResolutionTicks();
                { juce::Graphics g(img); g.addTransform(juce::AffineTransform::scale(scale)); ed.paintEntireComponent(g, true); }
                sum += msSince(t1);
            }
            char buf[200];
            std::snprintf(buf, sizeof(buf), "%-34s full repaint of the window: %.2f ms (mean of 20)", (name + " (full)").toRawUTF8(), sum / 20.0);
            lines.add(buf);
        }
        host.removeChildComponent(&ed);
        base.reset();
        p.reset();
    };
    for (const auto& sz : { std::pair<int, float>(760, 1.f), { 760, 2.f }, { 1140, 2.f } }) {
        const juce::String tag = juce::String(sz.first) + " pt x" + juce::String(int(sz.second));
        run("PANEL idle (stopped) " + tag, sz.first, sz.second, false, false, false);
        run("PANEL playing " + tag, sz.first, sz.second, true, false, false);
        run("PANEL playing, SOLO held " + tag, sz.first, sz.second, true, false, true);
        run("INSIDE playing " + tag, sz.first, sz.second, true, true, false);
    }
    PresetStore::setDefaultDirectoryForTests({});
    const juce::String text = lines.joinIntoString("\n") + "\n";
    std::printf("%s", text.toRawUTF8());
    if (outFile != juce::File()) outFile.replaceWithText(text);
}

// ---- stress: create / process on an audio thread / open editor (on and off the desktop) / use / close / destroy ---------
// Built with -fsanitize=address,undefined this is the lifetime check of the editor's timers and async calls, the overlay,
// the drag-MIDI file, the display reader and the font singleton against a running audio thread.
static void stress(int iterations, const juce::File& dir)
{
    PresetStore::setDefaultDirectoryForTests(dir);
    for (int it = 0; it < iterations; ++it) {
        FakePlayHead ph;
        auto p = makePrepared(ph, (it % 2) == 0, 256);
        p->presetStore().setDirectory(dir);
        if ((it % 3) == 1) setParam(*p, kClock, 1.0);
        std::atomic<bool> running { true };
        std::thread audio([&] {
            juce::AudioBuffer<float> buf(p->getTotalNumOutputChannels(), 256);
            juce::MidiBuffer mb;
            int n = 0;
            while (running.load()) {
                buf.clear();
                mb.clear();
                if ((++n % 37) == 0) mb.addEvent(juce::MidiMessage::noteOn(1, 36 + (n % 7), 0.8f), n % 256);
                if ((n % 101) == 0) mb.addEvent(juce::MidiMessage::noteOn(1, 31, 1.0f), 17);
                p->processBlock(buf, mb);
                ph.ppq += 256.0 * ph.bpm / 60.0 / kSr;
                std::this_thread::sleep_for(std::chrono::microseconds(200));
            }
        });
        for (int round = 0; round < 2; ++round) {
            std::unique_ptr<juce::AudioProcessorEditor> base(p->createEditor());
            auto* ed = dynamic_cast<RockMateEditor*>(base.get());
            if ((it + round) % 2 == 0) { ed->addToDesktop(0); ed->setVisible(true); }       // a real window (peer) too
            pump();
            ed->overlay().openPresetMenu(ed->panel().presetBar().nameBox());
            pump();
            ed->overlay().dismiss();
            ed->panel().matrix().clickReset();
            p->matrixClick(it % 4, (it * 3) % 16);
            p->writeMidiClipFile();
            p->padHit(it % 4);
            ed->showView(shell::View::inside);
            p->newUnit();
            pump();
            ed->overlay().openTypedEntry({ 100.f, 100.f, 90.f, 20.f }, kTempo);
            juce::MemoryBlock mb;
            p->getStateInformation(mb);
            p->setStateInformation(mb.getData(), int(mb.getSize()));
            ed->showView(shell::View::panel);
            ed->setSize(600 + (it * 37) % 540, 600 + (it * 37) % 540);
            pump();
            base.reset();                                     // the editor closes while audio runs
        }
        pump();
        running.store(false);
        audio.join();
        p.reset();
        pump();
    }
    PresetStore::setDefaultDirectoryForTests({});
    std::printf("stress: %d create / edit / close / destroy cycles done\n", iterations);
}

// A plug-in host installs its own X error handler (JUCE installs one only in a standalone app); this console test
// has none, so Xlib's default would exit at the first asynchronous X error. Log and ignore, as a host does.
struct XErrorEventMirror { int type; void* display; unsigned long resourceid, serial; unsigned char error_code, request_code, minor_code; };
static std::atomic<int> g_xErrors { 0 };
static int logXError(void*, XErrorEventMirror* e)
{
    if (g_xErrors.fetch_add(1) < 8) std::printf("X error ignored (as a host does): code %d, request %d\n", int(e->error_code), int(e->request_code));
    return 0;
}
static void installHostLikeXErrorHandler()
{
    using Handler = int (*)(void*, XErrorEventMirror*);
    if (void* x11 = dlopen("libX11.so.6", RTLD_LAZY))
        if (auto set = reinterpret_cast<Handler (*)(Handler)>(dlsym(x11, "XSetErrorHandler")))
            set(logXError);
}

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("rm_wrapper_tests_" + juce::String(juce::Random::getSystemRandom().nextInt64()));
    tmp.createDirectory();
    PresetStore::setDefaultDirectoryForTests(tmp.getChildFile("default"));
    if (argc >= 2 && juce::String(argv[1]) == "--editor-cost") {      // the editor's paint cost (information)
        editorCost(argc >= 3 && juce::String(argv[2]) != "-" ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]) : juce::File(),
                   tmp.getChildFile("cost"), argc >= 4 ? juce::String(argv[3]) : juce::String());
        tmp.deleteRecursively();
        return 0;
    }
    if (argc >= 3 && juce::String(argv[1]) == "--stress") {           // the lifetime stress loop alone
        installHostLikeXErrorHandler();
        stress(juce::String(argv[2]).getIntValue(), tmp.getChildFile("stress"));
        tmp.deleteRecursively();
        std::printf("rm_wrapper_tests: stress only (%d X errors ignored)\n", g_xErrors.load());
        return 0;
    }
    testIdentity();
    testSequencer();
    testMidi();
    testStartStop();
    testBufferGrowth();
    testEditAndBypass();
    testState();
    testPresets(tmp.getChildFile("presets"));
    testStaveStrips();
    testEditor(tmp.getChildFile("editor"));
    if (argc >= 3 && juce::String(argv[1]) == "--snapshots") snapshots(juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]), tmp.getChildFile("snap"));
    tmp.deleteRecursively();
    std::printf("rm_wrapper_tests: %d checks, %d failed%s\n", g_checks, g_fails, g_fails == 0 ? " (PASS)" : " (FAIL)");
    return g_fails == 0 ? 0 : 1;
}
