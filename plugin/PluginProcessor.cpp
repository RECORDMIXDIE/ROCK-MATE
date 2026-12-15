// ROCK-MATE — the plugin shell. See PluginProcessor.h.
#include "PluginProcessor.h"
#include "MidiMap.h"
#include <cmath>
#include <limits>

#ifndef RM_ENGINE_KIND
#define RM_ENGINE_KIND "UNKNOWN"
#endif
#ifndef RM_VERSION_STRING
#define RM_VERSION_STRING "0.0.0"
#endif

namespace rm {

using namespace shell;

juce::AudioProcessor::BusesProperties RockMateProcessor::makeBuses()
{
    BusesProperties b;
    b = b.withOutput("Main", juce::AudioChannelSet::stereo(), true);
    for (int v = 0; v < numVoices(); ++v)
        b = b.withOutput(juce::String::fromUTF8(voiceInfo(v).busName), juce::AudioChannelSet::stereo(), false);
    return b;
}

namespace {
void toEngineArray(const UserBank& bank, Pattern (&out)[kNumRhythms])
{
    for (int r = 0; r < kNumRhythms; ++r) out[r] = bank[size_t(r)];
}
} // namespace

RockMateProcessor::RockMateProcessor()
    : juce::AudioProcessor(makeBuses()), user(romCopies())
{
    for (int id = 0; id < kNumParams; ++id) {
        auto* p = new RmParameter(id);
        addParameter(p);
        params[size_t(id)] = p;
    }
    for (int v = 0; v < kMaxVoices; ++v) notes[size_t(v)].store(v < numVoices() ? voiceInfo(v).defaultMidiNote : -1);
    lastPushed.fill(-1.f);
    const int s = store.loadUiScale();
    if (s >= kMinUiScale && s <= kMaxUiScale) uiScale.store(s);
    stageToEngine();
    engine.setUnitSeed(seed.load());
    appliedSeed.store(seed.load());
    startTimerHz(20);
}

RockMateProcessor::~RockMateProcessor() { stopTimer(); }

const char* RockMateProcessor::engineKind() { return RM_ENGINE_KIND; }
const char* RockMateProcessor::versionString() { return RM_VERSION_STRING; }

// ---- buses ---------------------------------------------------------------------------------------------------------------
bool RockMateProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    if (! layouts.inputBuses.isEmpty()) {
        for (const auto& in : layouts.inputBuses) if (! in.isDisabled()) return false;
    }
    if (layouts.outputBuses.size() != 1 + numVoices()) return false;
    if (layouts.outputBuses[0] != juce::AudioChannelSet::stereo()) return false;
    for (int i = 1; i < layouts.outputBuses.size(); ++i) {
        const auto& set = layouts.outputBuses[i];
        if (! set.isDisabled() && set != juce::AudioChannelSet::stereo()) return false;
    }
    return true;
}

// ---- lifecycle ---------------------------------------------------------------------------------------------------------
void RockMateProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    // The engine is prepared once per sample rate, for blocks of up to max(host block, 4096) samples; process() runs it in
    // pieces of at most that size whatever the host hands over. So a host changing its buffer size (Live's preferences,
    // an offline render) never restarts the sound or re-settles the circuits: only a new sample rate does.
    const int block = juce::jmax(kMinPreparedBlock, samplesPerBlock);
    // Parameters and the unit go to the engine BEFORE prepare(): prepare() solves the circuits' operating point and
    // settles them off-line for the present parameters and unit, so a restored session (e.g. BATTERY at 30 %) starts
    // settled instead of gliding from the defaults (which thumped at about -40 dBFS). setUnitSeed() with an unchanged
    // seed is a no-op on a prepared engine; a changed seed before prepare() is applied at once.
    for (int id = 0; id < kNumParams; ++id) {
        lastPushed[size_t(id)] = params[size_t(id)]->norm();
        engine.setParam(id, normToPlain(id, double(lastPushed[size_t(id)])));
    }
    engine.setUnitSeed(seed.load());
    appliedSeed.store(seed.load());
    if (! prepared.load() || sampleRate != preparedRate.load()) {
        engine.prepare(sampleRate, block);
        scratch.assign(size_t((2 + 2 * kMaxVoices) * block), 0.f);
        scratchBlock = block;
    }
    forcePushAll = false;
    preparedRate.store(sampleRate);
    prepared.store(true);
    setLatencySamples(engine.latencySamplesForMode(isNonRealtime()));   // an offline render reports the RENDER setting's latency
}

void RockMateProcessor::releaseResources() {}   // the engine stays prepared: a reactivated plugin carries on

void RockMateProcessor::setNonRealtime(bool nonRealtime) noexcept
{
    // Hosts switch to offline rendering before (or after) prepareToPlay: report the latency of the oversampling setting
    // that mode will use, so a render with a higher OS RENDER is compensated from its first sample.
    juce::AudioProcessor::setNonRealtime(nonRealtime);
    if (prepared.load()) setLatencySamples(engine.latencySamplesForMode(nonRealtime));
}

void RockMateProcessor::reset() {}              // a host transport stop must not restart the counter (SYNC follows ppq)

double RockMateProcessor::getTailLengthSeconds() const { return std::numeric_limits<double>::infinity(); }

juce::AudioProcessorParameter* RockMateProcessor::getBypassParameter() const { return params[size_t(kBypass)]; }

juce::AudioProcessorEditor* RockMateProcessor::createEditor() { return rm::createEditor(*this); }

// ---- audio ---------------------------------------------------------------------------------------------------------------
void RockMateProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) { process(buffer, midi, false); }
void RockMateProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) { process(buffer, midi, true); }

void RockMateProcessor::pushParameters(bool hostBypass) noexcept
{
    for (int id = 0; id < kNumParams; ++id) {
        const float n = params[size_t(id)]->norm();
        if (forcePushAll || n != lastPushed[size_t(id)]) {
            engine.setParam(id, normToPlain(id, double(n)));
            lastPushed[size_t(id)] = n;
        }
    }
    forcePushAll = false;
    if (hostBypass) {
        engine.setParam(kBypass, 1.0);
        lastPushed[size_t(kBypass)] = -1.f;          // pushed again from the parameter at the next ordinary block
    }
}

void RockMateProcessor::process(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi, bool hostBypass) noexcept
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    if (! prepared.load() || scratchBlock <= 0) { buffer.clear(); return; }

    // the MIDI map as it is now (the message thread or a learn may change it between blocks)
    MidiMap map;
    for (int v = 0; v < kMaxVoices; ++v) map.voiceNote[v] = notes[size_t(v)].load(std::memory_order_relaxed);

    int ne = 0;
    auto add = [&](int offset, EventType type, int voice, float value) {
        if (ne < kMaxEvents) events[ne++] = Event { offset, type, std::uint8_t(voice), value };
    };
    UiCommand cmd;
    while (uiQueue.pop(cmd)) {
        if (cmd.type == UiCommand::pad) add(0, kEvTrigger, cmd.voice, cmd.value);
        else add(0, cmd.type == UiCommand::start ? kEvStart : kEvStop, 0, 0.f);   // the panel's START / STOP: block start
    }
    for (const auto meta : midi) {
        const auto msg = meta.getMessage();
        const int off = juce::jlimit(0, juce::jmax(0, n - 1), meta.samplePosition);
        if (msg.isNoteOn()) {
            const int note = msg.getNoteNumber();
            const int lv = learnVoice.load(std::memory_order_relaxed);
            if (lv >= 0 && lv < numVoices()) {                       // MIDI learn takes this note (docs/MIDI.md)
                notes[size_t(lv)].store(note);
                map.voiceNote[lv] = note;
                learnVoice.store(-1);
                continue;
            }
            const NoteAction a = classifyNote(map, note);
            switch (a.role) {
                case NoteRole::voices:
                    for (int v = 0; v < numVoices(); ++v)
                        if ((a.voiceMask >> v) & 1u) add(off, kEvTrigger, v, msg.getFloatVelocity());
                    break;
                case NoteRole::rhythm:
                    add(off, kEvSelectRhythm, a.rhythm, 0.f);
                    params[size_t(kRhythm)]->setFromAudioThread(float(plainToNorm(kRhythm, a.rhythm)));
                    hostNeedsRhythm.store(true);
                    break;
                case NoteRole::solo:
                    add(off, kEvSoloOn, 0, 0.f);
                    midiSolo.store(true);
                    break;
                case NoteRole::startStop: {
                    const bool wasRunning = params[size_t(kRun)]->on();
                    params[size_t(kRun)]->setFromAudioThread(wasRunning ? 0.f : 1.f);
                    hostNeedsRun.store(true);
                    add(off, wasRunning ? kEvStop : kEvStart, 0, 0.f);      // rev. 4: at the note's own sample
                    break;
                }
                case NoteRole::none: break;
            }
        } else if (msg.isNoteOff()) {
            if (classifyNote(map, msg.getNoteNumber()).role == NoteRole::solo) { add(off, kEvSoloOff, 0, 0.f); midiSolo.store(false); }
        } else if (msg.isAllNotesOff() || msg.isAllSoundOff()) {
            add(off, kEvSoloOff, 0, 0.f);
            midiSolo.store(false);
        }
    }

    // host transport
    HostInfo host;
    host.nonRealtime = isNonRealtime();
    if (auto* ph = getPlayHead()) {
        if (const auto pos = ph->getPosition()) {
            host.playing = pos->getIsPlaying();
            if (const auto bpm = pos->getBpm()) host.bpm = *bpm;
            if (const auto ppq = pos->getPpqPosition()) { host.ppqValid = true; host.ppqAtBlockStart = *ppq; }
            if (const auto bar = pos->getPpqPositionOfLastBarStart()) host.barStartPpq = *bar;
            if (const auto ts = pos->getTimeSignature()) { host.timeSigNum = ts->numerator; host.timeSigDen = ts->denominator; }
        }
    }
    if (! (host.bpm > 0.0) || ! std::isfinite(host.bpm)) host.bpm = 120.0;
    lastHostBpm.store(host.bpm, std::memory_order_relaxed);

    // unit seed handed over by the message thread (EngineAPI.h: setUnitSeed; see docs/SHELL_NOTES.md, contract request 2)
    const std::uint32_t s = seed.load(std::memory_order_relaxed);
    if (s != appliedSeed.load(std::memory_order_relaxed)) { engine.setUnitSeed(s); appliedSeed.store(s); }

    pushParameters(hostBypass);

    // channel pointers: main (0, 1) and the four direct outs; buses the host has disabled write into scratch
    const int total = buffer.getNumChannels();
    float* const* data = buffer.getArrayOfWritePointers();
    std::array<float*, 2> mainPtr {};
    std::array<float*, 2 * kMaxVoices> directPtr {};
    bool anyDirect = false;
    for (int c = 0; c < 2; ++c) {
        const int idx = getChannelIndexInProcessBlockBuffer(false, 0, c);
        mainPtr[size_t(c)] = (idx >= 0 && idx < total) ? data[idx] : nullptr;
    }
    for (int v = 0; v < numVoices(); ++v) {
        const auto* bus = getBus(false, 1 + v);
        const bool on = bus != nullptr && bus->isEnabled() && bus->getNumberOfChannels() == 2;
        for (int c = 0; c < 2; ++c) {
            const int idx = on ? getChannelIndexInProcessBlockBuffer(false, 1 + v, c) : -1;
            directPtr[size_t(2 * v + c)] = (idx >= 0 && idx < total) ? data[idx] : nullptr;
            if (directPtr[size_t(2 * v + c)] != nullptr) anyDirect = true;
        }
    }

    // run the engine in pieces no longer than the prepared block (a host may hand over more than it announced)
    int done = 0, ev0 = 0;
    while (done < n) {
        const int len = juce::jmin(scratchBlock, n - done);
        float* mp[2];
        float* dp[2 * kMaxVoices];
        for (int c = 0; c < 2; ++c)
            mp[c] = mainPtr[size_t(c)] != nullptr ? mainPtr[size_t(c)] + done : scratch.data() + size_t(c * scratchBlock);
        for (int k = 0; k < 2 * kMaxVoices; ++k)
            dp[k] = directPtr[size_t(k)] != nullptr ? directPtr[size_t(k)] + done : scratch.data() + size_t((2 + k) * scratchBlock);
        int ev1 = ev0;
        while (ev1 < ne && events[ev1].offset < done + len) { events[ev1].offset -= done; ++ev1; }
        HostInfo h = host;
        h.ppqAtBlockStart = host.ppqAtBlockStart + double(done) * host.bpm / 60.0 / juce::jmax(1.0, preparedRate.load());
        engine.process(h, events + ev0, ev1 - ev0, mp, anyDirect ? dp : nullptr, len);
        for (int e = ev0; e < ev1; ++e) events[e].offset += done;
        ev0 = ev1;
        done += len;
    }
    for (int k = 0; k < total; ++k) {          // channels of no bus we write (never expected) are silent
        bool used = false;
        for (auto* p : mainPtr) used = used || p == data[k];
        for (auto* p : directPtr) used = used || p == data[k];
        if (! used) juce::FloatVectorOperations::clear(data[k], n);
    }
    engineRan.store(true);

    const juce::SpinLock::ScopedTryLockType tl(eventLogLock);
    if (tl.isLocked()) {
        eventLog.count = juce::jmin(ne, 64);
        for (int e = 0; e < eventLog.count; ++e) eventLog.events[e] = events[e];
    }
    latencyNow.store(engine.latencySamples(), std::memory_order_relaxed);
}

RockMateProcessor::EventLog RockMateProcessor::lastEventsForTests() const
{
    const juce::SpinLock::ScopedLockType sl(eventLogLock);
    return eventLog;
}

void RockMateProcessor::timerCallback()
{
    if (hostNeedsRhythm.exchange(false)) params[size_t(kRhythm)]->setValueNotifyingHost(params[size_t(kRhythm)]->getValue());
    if (hostNeedsRun.exchange(false)) params[size_t(kRun)]->setValueNotifyingHost(params[size_t(kRun)]->getValue());
    const int lat = latencyNow.load();
    if (lat >= 0 && lat != getLatencySamples()) setLatencySamples(lat);
}

// ---- parameters from the panel -----------------------------------------------------------------------------------------
void RockMateProcessor::beginGesture(int id) { param(id).beginChangeGesture(); }
void RockMateProcessor::endGesture(int id) { param(id).endChangeGesture(); }
void RockMateProcessor::setNorm(int id, float normalised) { param(id).setValueNotifyingHost(snapNorm(id, normalised)); }
void RockMateProcessor::setPlain(int id, double plainValue) { setNorm(id, float(plainToNorm(id, plainValue))); }

void RockMateProcessor::setPlainAsGesture(int id, double plainValue)
{
    beginGesture(id);
    setPlain(id, plainValue);
    endGesture(id);
}

void RockMateProcessor::resetToDefaultAsGesture(int id) { setPlainAsGesture(id, defaultPlain(id)); }
juce::String RockMateProcessor::valueText(int id) const { return juce::String::fromUTF8(plainText(id, getPlain(id)).c_str()); }
juce::String RockMateProcessor::entryText(int id) const { return juce::String::fromUTF8(shell::entryText(id, getPlain(id)).c_str()); }

bool RockMateProcessor::applyTypedText(int id, const juce::String& text)
{
    double p = 0.0;
    if (! parseText(id, text.toStdString(), p)) return false;
    setPlainAsGesture(id, p);
    return true;
}

// ---- transport, pads ---------------------------------------------------------------------------------------------------
void RockMateProcessor::toggleRun()
{
    const bool running = getIndex(kRun) == 1;
    // the event first, then the parameter: whichever block sees the parameter flip has already been handed the event
    uiQueue.push(UiCommand { running ? UiCommand::stop : UiCommand::start, 0, 0.f });
    setPlainAsGesture(kRun, running ? 0.0 : 1.0);
}

void RockMateProcessor::setSoloHeld(bool held)
{
    if (held == soloGesture) return;
    soloGesture = held;
    if (held) { beginGesture(kSolo); setPlain(kSolo, 1.0); }
    else { setPlain(kSolo, 0.0); endGesture(kSolo); }
}

void RockMateProcessor::padHit(int voice, float velocity)
{
    if (voice < 0 || voice >= numVoices()) return;
    uiQueue.push(UiCommand { UiCommand::pad, std::uint8_t(voice), juce::jlimit(0.f, 1.f, velocity) });
}

// ---- patterns ----------------------------------------------------------------------------------------------------------
void RockMateProcessor::stageToEngine()
{
    Pattern arr[kNumRhythms];
    {
        const juce::ScopedLock sl(lock);
        toEngineArray(user, arr);
    }
    engine.stageUserPatterns(arr);
}

UserBank RockMateProcessor::userPatterns() const
{
    const juce::ScopedLock sl(lock);
    return user;
}

void RockMateProcessor::setUserPatterns(const UserBank& bank)
{
    {
        const juce::ScopedLock sl(lock);
        for (int r = 0; r < kNumRhythms; ++r) user[size_t(r)] = sanitized(bank[size_t(r)]);
        undoRhythm = -1;
    }
    stageToEngine();
}

bool RockMateProcessor::isUserEdited(int rhythm) const
{
    const juce::ScopedLock sl(lock);
    return isEdited(user, rhythm);
}

MatrixClick RockMateProcessor::matrixClick(int voice, int step)
{
    const bool solo = soloHeld();
    MatrixClick result = MatrixClick::none;
    {
        const juce::ScopedLock sl(lock);
        result = applyMatrixClick(user, getIndex(kBank), getIndex(kRhythm), solo, voice, step);
        if (changesPattern(result) && undoRhythm == getIndex(kRhythm)) undoRhythm = -1;   // a newer edit: no stale undo
    }
    if (changesPattern(result)) stageToEngine();
    if (switchesToUser(result)) setPlainAsGesture(kBank, 1.0);
    return result;
}

bool RockMateProcessor::resetUserToRom(int rhythm)
{
    if (rhythm < 0 || rhythm >= kNumRhythms) return false;
    {
        const juce::ScopedLock sl(lock);
        if (! isEdited(user, rhythm)) return false;
        undoRhythm = rhythm;
        undoPattern = user[size_t(rhythm)];
        user[size_t(rhythm)] = sanitized(romPattern(rhythm));
    }
    stageToEngine();
    return true;
}

bool RockMateProcessor::canUndoReset() const { return undoResetRhythm() >= 0; }

int RockMateProcessor::undoResetRhythm() const
{
    const juce::ScopedLock sl(lock);
    return undoRhythm;
}

bool RockMateProcessor::undoResetUserToRom()
{
    {
        const juce::ScopedLock sl(lock);
        if (undoRhythm < 0) return false;
        user[size_t(undoRhythm)] = undoPattern;
        undoRhythm = -1;
    }
    stageToEngine();
    return true;
}

Pattern RockMateProcessor::displayPattern(bool solo) const
{
    const juce::ScopedLock sl(lock);
    return patternInForce(user, getIndex(kBank), getIndex(kRhythm), solo);
}

// ---- MIDI map ----------------------------------------------------------------------------------------------------------
int RockMateProcessor::voiceNote(int voice) const noexcept
{
    return (voice >= 0 && voice < kMaxVoices) ? notes[size_t(voice)].load() : -1;
}

void RockMateProcessor::setVoiceNote(int voice, int note)
{
    if (voice < 0 || voice >= numVoices() || note < 0 || note > 127) return;
    notes[size_t(voice)].store(note);
}

void RockMateProcessor::startLearn(int voice) { learnVoice.store((voice >= 0 && voice < numVoices()) ? voice : -1); }
void RockMateProcessor::cancelLearn() { learnVoice.store(-1); }

MidiMap RockMateProcessor::midiMap() const
{
    MidiMap m;
    for (int v = 0; v < kMaxVoices; ++v) m.voiceNote[v] = notes[size_t(v)].load();
    return m;
}

// ---- unit ----------------------------------------------------------------------------------------------------------------
void RockMateProcessor::setUnitSeed(std::uint32_t s) { seed.store(s == 0 ? 1u : s); }

void RockMateProcessor::newUnit()
{
    std::uint32_t s = seed.load();
    for (int i = 0; i < 8 && s == seed.load(); ++i) s = std::uint32_t(juce::Random::getSystemRandom().nextInt(9999) + 1);
    setUnitSeed(s);
}

void RockMateProcessor::setUiScalePercent(int percent)
{
    const int p = juce::jlimit(kMinUiScale, kMaxUiScale, percent);
    uiScale.store(p);
    store.saveUiScale(p);
}

// ---- state -----------------------------------------------------------------------------------------------------------------
void RockMateProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    SessionState s;
    for (int id = 0; id < kNumParams; ++id) s.norm[id] = params[size_t(id)]->norm();
    s.midi = midiMap();
    s.seed = seed.load();
    s.view = view();
    s.uiScale = uiScale.load();
    {
        const juce::ScopedLock sl(lock);
        s.user = user;
        s.preset = presetRef;
        s.presetValues = presetValues;
    }
    const std::string text = encodeSession(s);
    destData.replaceAll(text.data(), text.size());
}

void RockMateProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0) return;
    const std::string text(static_cast<const char*>(data), size_t(sizeInBytes));
    SessionState s;
    if (! decodeSession(text, s)) return;
    for (int id = 0; id < kNumParams; ++id)
        if (isSessionParam(id)) params[size_t(id)]->setValueNotifyingHost(s.norm[id]);
    if (soloGesture) { endGesture(kSolo); soloGesture = false; }
    params[size_t(kSolo)]->setValueNotifyingHost(float(defaultNorm(kSolo)));
    for (int v = 0; v < kMaxVoices; ++v) notes[size_t(v)].store(s.midi.voiceNote[v]);
    learnVoice.store(-1);
    if (s.hasSeed) setUnitSeed(s.seed);
    if (s.hasView) setView(s.view);
    if (s.hasUiScale) uiScale.store(s.uiScale);
    {
        const juce::ScopedLock sl(lock);
        user = s.user;
        undoRhythm = -1;
        presetRef = s.preset;
        presetValues = s.presetValues;
    }
    stageToEngine();
    stateLoads.fetch_add(1);
}

// ---- presets ---------------------------------------------------------------------------------------------------------------
PresetValues RockMateProcessor::currentPresetValues() const
{
    PresetValues v;
    for (int id = 0; id < kNumParams; ++id) if (isPresetParam(id)) v.norm[id] = params[size_t(id)]->norm();
    return v;
}

std::vector<MenuRow> RockMateProcessor::presetMenu() const { return buildPresetMenu(store.names()); }

PresetRef RockMateProcessor::currentPreset() const
{
    const juce::ScopedLock sl(lock);
    return presetRef;
}

juce::String RockMateProcessor::currentPresetName() const
{
    const juce::ScopedLock sl(lock);
    if (presetNameText.isEmpty() || presetRef.name != presetNameKey) {      // rebuilt only when the name changes
        presetNameKey = presetRef.name;
        presetNameText = juce::String::fromUTF8(presetRef.name.c_str());
    }
    return presetNameText;
}

bool RockMateProcessor::presetHasUnsavedChanges() const
{
    PresetValues now = currentPresetValues();
    const juce::ScopedLock sl(lock);
    if (! now.paramsEqual(presetValues)) return true;
    if (presetValues.hasSeed && presetValues.seed != seed.load()) return true;
    if (presetValues.hasPatterns)
        for (int r = 0; r < kNumRhythms; ++r)
            if (! samePattern(presetValues.patterns[size_t(r)], user[size_t(r)])) return true;
    return false;
}

void RockMateProcessor::applyPresetValues(const PresetValues& v)
{
    for (int id = 0; id < kNumParams; ++id)
        if (isPresetParam(id)) {
            auto& p = *params[size_t(id)];
            if (p.norm() != v.norm[id]) { p.beginChangeGesture(); p.setValueNotifyingHost(v.norm[id]); p.endChangeGesture(); }
        }
    if (v.hasPatterns) setUserPatterns(v.patterns);
    if (v.hasSeed) setUnitSeed(v.seed);
}

bool RockMateProcessor::loadPreset(const PresetRef& ref)
{
    PresetValues v;
    if (ref.kind == PresetKind::stock) {
        const int i = findStockPreset(ref.name);
        if (i < 0) return false;
        v = stockPresetValues(i);
    } else if (ref.kind == PresetKind::user) {
        if (! store.load(ref.name, v)) return false;
    }
    applyPresetValues(v);
    const juce::ScopedLock sl(lock);
    presetRef = ref;
    presetValues = v;
    return true;
}

bool RockMateProcessor::stepPreset(int direction)
{
    const auto order = navigationOrder(store.names());
    return loadPreset(shell::stepPreset(order, currentPreset(), direction));
}

bool RockMateProcessor::userPresetExists(const juce::String& name) const { return store.exists(name.toStdString()); }

juce::String RockMateProcessor::suggestedUserPresetName() const
{
    const PresetRef cur = currentPreset();
    if (cur.kind == PresetKind::user) return juce::String::fromUTF8(cur.name.c_str());
    for (int i = 1; i < 1000; ++i) {
        const juce::String n = "User " + juce::String(i);
        if (! store.exists(n.toStdString())) return n;
    }
    return "User";
}

RockMateProcessor::SaveResult RockMateProcessor::saveUserPreset(const juce::String& rawName)
{
    SaveResult r;
    const std::string name = trimName(rawName.toStdString());
    PresetValues v = currentPresetValues();
    v.hasPatterns = true;
    v.patterns = userPatterns();
    v.hasSeed = true;
    v.seed = seed.load();
    juce::String reason;
    r.ok = store.save(name, v, reason);
    r.name = juce::String::fromUTF8(name.c_str());
    r.message = r.ok ? juce::String("SAVED") : reason;
    const juce::ScopedLock sl(lock);
    r.serial = lastSave.serial + 1;
    if (r.ok) { presetRef = PresetRef { PresetKind::user, name }; presetValues = v; }
    lastSave = r;
    return r;
}

RockMateProcessor::SaveResult RockMateProcessor::lastSaveResult() const
{
    const juce::ScopedLock sl(lock);
    return lastSave;
}

// ---- DRAG MIDI -------------------------------------------------------------------------------------------------------------
juce::File RockMateProcessor::writeMidiClipFile() const
{
    const Pattern p = displayPattern(false);
    int vn[kMaxVoices];
    for (int v = 0; v < kMaxVoices; ++v) vn[v] = notes[size_t(v)].load();
    DisplaySnapshot d;
    readDisplay(d);
    const double bpm = getIndex(kClock) == 0 ? lastHostBpm.load() : (d.freeBpm > 1.f ? double(d.freeBpm) : 120.0);
    const int r = getIndex(kRhythm);
    const bool userBank = getIndex(kBank) == 1;
    const std::string label = std::string("ROCK-MATE ") + char('A' + r) + " " + rhythmName(r) + (userBank ? " USER" : "");
    const auto bytes = midiClip(p, vn, numVoices(), bpm, label);
    auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("ROCK-MATE MIDI");
    if (! dir.isDirectory() && dir.createDirectory().failed()) return {};
    auto file = dir.getChildFile(juce::String::fromUTF8(label.c_str()) + ".mid");
    if (! file.replaceWithData(bytes.data(), bytes.size())) return {};
    return file;
}

} // namespace rm

// JUCE's plugin entry point
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new rm::RockMateProcessor(); }
