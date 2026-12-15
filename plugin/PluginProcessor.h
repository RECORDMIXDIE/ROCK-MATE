// ROCK-MATE — the plugin shell around the engine (engine/EngineAPI.h rev. 2).
//
// A VST3 INSTRUMENT (Instrument|Drum): MIDI in, no audio input, a main stereo output "Main" (the machine's one mono AMP
// output on both channels) and four stereo direct outs named after rm::voiceInfo(v).busName (BD, SD, HH, TOM), disabled
// by default (a host enables the ones it routes; docs/SHELL_NOTES.md "Buses"). The shell owns the host parameters, MIDI
// (docs/MIDI.md), host transport -> rm::HostInfo, the session state, presets, the MIDI map and learn, the unit seed and
// the in-interface bypass, and contains no signal processing of its own.
//
// THE EDITOR'S API is the "for the editor" section. Everything there is for the MESSAGE THREAD unless marked "any thread".
// The editor never calls the engine.
//
// Threads. The engine is called from the audio thread (processBlock), or while the host guarantees no block runs
// (prepareToPlay, releaseResources). The message thread hands over through atomics (parameter values, the MIDI map, the
// unit seed, the learn request) and a lock-free queue (pad hits, START restarts); USER patterns go to the engine through
// its own staging (Engine::stageUserPatterns, called on the message thread). processBlock allocates, locks and logs
// nothing.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "EngineAPI.h"
#include "Identity.h"
#include "RmParameter.h"
#include "PresetModel.h"
#include "PresetStore.h"
#include "SpscQueue.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace rm {

class RockMateProcessor;
juce::AudioProcessorEditor* createEditor(RockMateProcessor& processor);   // editor/PluginEditor.cpp

class RockMateProcessor final : public juce::AudioProcessor, private juce::Timer
{
public:
    RockMateProcessor();
    ~RockMateProcessor() override;

    // ---- juce::AudioProcessor -------------------------------------------------------------------------------------------
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void setNonRealtime(bool nonRealtime) noexcept override;
    void reset() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorParameter* getBypassParameter() const override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return kProductName; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;          // +infinity: FREE mode sounds with no input at all

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return kProductName; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // =====================================================================================================================
    // ---- for the editor (message thread unless marked) ------------------------------------------------------------------
    // Parameters. Reads: any thread. Writes are host gestures: a drag is beginGesture / setNorm|setPlain / endGesture;
    // one-off edits use ...AsGesture. Do not attach juce listeners to these parameters (host automation arrives on the
    // audio thread): poll from a timer.
    RmParameter& param(int id) noexcept { return *params[size_t(id)]; }
    const RmParameter& param(int id) const noexcept { return *params[size_t(id)]; }
    float  getNorm(int id) const noexcept { return param(id).norm(); }
    double getPlain(int id) const noexcept { return param(id).plain(); }
    int    getIndex(int id) const noexcept { return param(id).index(); }
    void beginGesture(int id);
    void setNorm(int id, float normalised);
    void setPlain(int id, double plainValue);
    void endGesture(int id);
    void setPlainAsGesture(int id, double plainValue);
    void resetToDefaultAsGesture(int id);
    juce::String valueText(int id) const;
    juce::String entryText(int id) const;
    bool applyTypedText(int id, const juce::String& text);   // false (nothing changes) if not usable

    bool isBypassed() const noexcept { return param(kBypass).on(); }
    void setBypassed(bool b) { setPlainAsGesture(kBypass, b ? 1.0 : 0.0); }

    // The transport of the machine. START/STOP toggles RUN. The panel's press takes effect at the START of the next
    // block (kEvStart: the counter to step 1 there; kEvStop: halts there); a MIDI START/STOP note takes effect at its own
    // sample (contract rev. 4). The event is queued BEFORE the parameter changes, so the engine never sees the parameter
    // flip without its event.
    void toggleRun();
    void setSoloHeld(bool held);                            // the panel's SOLO button: the SOLO parameter, momentary
    bool soloHeld() const noexcept { return getIndex(kSolo) == 1 || midiSolo.load(); }   // any thread: panel OR MIDI note
    void padHit(int voice, float velocity = 1.0f);          // strikes the voice at the next block (lock-free queue)

    // Patterns (the USER bank, staged to the engine on every change).
    shell::UserBank userPatterns() const;
    void setUserPatterns(const shell::UserBank& bank);
    bool isUserEdited(int rhythm) const;
    // A matrix click (shell::applyMatrixClick): edits USER, or copies an unedited ROM rhythm into USER, or, when USER
    // <letter> already holds edits, applies nothing and switches the bank to USER so they are shown. The result says which.
    shell::MatrixClick matrixClick(int voice, int step);
    // RESET TO ROM for one USER letter, undoable: the previous USER pattern is kept until the next reset or undo.
    bool resetUserToRom(int rhythm);                         // false if USER <letter> already equals ROM
    bool canUndoReset() const;
    int  undoResetRhythm() const;                            // the letter an undo would restore, -1 none
    bool undoResetUserToRom();
    Pattern displayPattern(bool solo) const;         // what the staff and the matrix show

    // MIDI map and learn (docs/MIDI.md). any thread for reads.
    int  voiceNote(int voice) const noexcept;
    void setVoiceNote(int voice, int note);
    void startLearn(int voice);                             // the next note-on is taken for this voice
    void cancelLearn();
    int  learningVoice() const noexcept { return learnVoice.load(); }
    shell::MidiMap midiMap() const;

    // The unit (component tolerances of this instance): any thread for reads.
    std::uint32_t unitSeed() const noexcept { return seed.load(); }
    void setUnitSeed(std::uint32_t s);
    void newUnit();                                         // a fresh random seed (NEW UNIT)

    // Display feed (EngineAPI.h): lock-free, never blocks the audio thread. Holds defaults before the first block.
    void readDisplay(DisplaySnapshot& out) const { engine.readDisplay(out); }
    bool engineHasRunOnce() const noexcept { return engineRan.load(); }
    double currentSampleRate() const noexcept { return preparedRate.load(); }
    double hostBpm() const noexcept { return lastHostBpm.load(); }

    // Views and interface size (percent of 760 x 760, shell::kMinUiScale..kMaxUiScale).
    shell::View view() const noexcept { return shell::View(viewIndex.load()); }
    void setView(shell::View v) { viewIndex.store(int(v)); }
    int  getUiScalePercent() const { return uiScale.load(); }
    void setUiScalePercent(int percent);
    std::uint32_t stateLoadSerial() const noexcept { return stateLoads.load(); }

    // Presets (master PS01-PS03).
    std::vector<shell::MenuRow> presetMenu() const;
    shell::PresetRef currentPreset() const;
    juce::String currentPresetName() const;
    bool presetHasUnsavedChanges() const;
    bool loadPreset(const shell::PresetRef& ref);
    bool stepPreset(int direction);
    bool userPresetExists(const juce::String& name) const;
    juce::String suggestedUserPresetName() const;
    struct SaveResult { bool ok = false; juce::String name, message; std::uint32_t serial = 0; };
    SaveResult saveUserPreset(const juce::String& name);
    SaveResult lastSaveResult() const;
    PresetStore& presetStore() noexcept { return store; }

    // DRAG MIDI: writes the pattern in force (ROM or USER of the selected letter) as a 1-bar .mid file in the temporary
    // folder and returns it (notes = the voices' MIDI notes). An empty File if it could not be written.
    juce::File writeMidiClipFile() const;

    static const char* engineKind();
    static const char* versionString();

    // Tests: the events handed to the engine in the last block (offset, type, voice).
    struct EventLog { int count = 0; Event events[64]; };
    EventLog lastEventsForTests() const;

private:
    static BusesProperties makeBuses();
    void timerCallback() override;                           // host notification of MIDI-driven changes, latency
    void process(juce::AudioBuffer<float>&, juce::MidiBuffer&, bool hostBypass) noexcept;
    void pushParameters(bool hostBypass) noexcept;
    shell::PresetValues currentPresetValues() const;
    void applyPresetValues(const shell::PresetValues& v);
    void stageToEngine();

    std::array<RmParameter*, kNumParams> params {};
    Engine engine;

    // audio thread
    std::array<float, kNumParams> lastPushed {};
    bool forcePushAll = true;
    std::vector<float> scratch;                              // 2 + 2 * kMaxVoices channels x maxBlock (prepareToPlay)
    static constexpr int kMinPreparedBlock = 4096;      // the engine's prepared block: max(host block, this)
    int scratchBlock = 0;
    static constexpr int kMaxEvents = 512;
    Event events[kMaxEvents] {};
    std::atomic<std::uint32_t> appliedSeed { 0 };
    std::atomic<int> latencyNow { 0 };

    struct UiCommand { enum Type : std::uint8_t { pad, start, stop } type = pad; std::uint8_t voice = 0; float value = 1.f; };
    SpscQueue<UiCommand, 256> uiQueue;

    std::atomic<bool> prepared { false }, engineRan { false };
    std::atomic<double> preparedRate { 0.0 }, lastHostBpm { 120.0 };
    std::atomic<bool> hostNeedsRhythm { false }, hostNeedsRun { false };
    std::atomic<bool> midiSolo { false };                    // the MIDI SOLO note is held (audio thread writes)

    std::array<std::atomic<int>, kMaxVoices> notes;          // the MIDI map (any thread)
    std::atomic<int> learnVoice { -1 };
    std::atomic<std::uint32_t> seed { shell::kDefaultSeed };
    std::atomic<int> viewIndex { 0 }, uiScale { 100 };
    std::atomic<std::uint32_t> stateLoads { 0 };

    mutable juce::SpinLock eventLogLock;
    EventLog eventLog;

    // message thread (guarded: some hosts call the state functions on other threads)
    mutable juce::CriticalSection lock;
    shell::UserBank user;
    PresetStore store;
    shell::PresetRef presetRef;
    mutable std::string presetNameKey;                  // currentPresetName()'s cache (the editor asks 60 times a second)
    mutable juce::String presetNameText;
    shell::PresetValues presetValues;
    SaveResult lastSave;
    int undoRhythm = -1;                                     // RESET TO ROM undo: the letter and its previous USER pattern
    Pattern undoPattern;
    bool soloGesture = false;                                // the panel's SOLO gesture is open (message thread)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RockMateProcessor)
};

} // namespace rm
