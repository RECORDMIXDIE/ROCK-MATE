// ROCK-MATE editor — what the panel shows, polled from the processor on the editor's timer (message thread).
// The editor never reads the engine directly: parameters come from the host parameters' atomics, the live state from the
// engine's display snapshot (EngineAPI.h DisplaySnapshot, seqlock), patterns and presets from the shell.
#pragma once
#include "PluginProcessor.h"
#include "Patterns.h"

namespace rm {
namespace ui {

struct UiModel {
    float norm[kNumParams] {};
    DisplaySnapshot d;
    bool engineRan = false;
    bool live = false;                       // the counter is running and not bypassed (the playhead is shown)
    bool solo = false;                       // SOLO held (the parameter or the MIDI note)
    int rhythm = 3, bank = 0;
    shell::UserBank user;
    bool edited[kNumRhythms] {};
    int notes[kMaxVoices] {};
    int learnVoice = -1;
    std::uint32_t seed = 0;
    double hostBpm = 120.0;
    juce::String presetName;
    bool presetModified = false;
    std::uint32_t saveSerial = 0;
    bool fromTimer = false;                  // the editor's 60 Hz timer (decorative decays may skip a tick), not a direct call

    int idx(int id) const { return shell::stepIndex(id, shell::normToPlain(id, double(norm[id]))); }
    double plain(int id) const { return shell::normToPlain(id, double(norm[id])); }
    // the pattern in force for letter r: USER r on the USER bank, else ROM r
    const Pattern& patternFor(int r) const { return bank == 1 ? user[size_t(r)] : romPattern(r); }
    // the ROM's accents are shown only while the pattern IS the ROM's (lead decision: ROM accents only)
    bool showAccents(int r) const { return bank == 0 || ! edited[r]; }
    static UiModel poll(const RockMateProcessor& p);
};

inline UiModel UiModel::poll(const RockMateProcessor& p)
{
    UiModel m;
    for (int id = 0; id < kNumParams; ++id) m.norm[id] = p.getNorm(id);
    p.readDisplay(m.d);
    m.engineRan = p.engineHasRunOnce();
    m.rhythm = m.idx(kRhythm);
    m.bank = m.idx(kBank);
    m.solo = p.soloHeld();                                  // the panel's SOLO or the MIDI SOLO note, without the display's lag
    m.live = m.engineRan && m.d.running && ! m.d.bypassed && m.idx(kBypass) == 0;
    m.user = p.userPatterns();
    for (int r = 0; r < kNumRhythms; ++r) m.edited[r] = shell::isEdited(m.user, r);
    for (int v = 0; v < kMaxVoices; ++v) m.notes[v] = p.voiceNote(v);
    m.learnVoice = p.learningVoice();
    m.seed = p.unitSeed();
    m.hostBpm = p.hostBpm();
    m.presetName = p.currentPresetName();
    m.presetModified = p.presetHasUnsavedChanges();
    m.saveSerial = p.lastSaveResult().serial;
    return m;
}

} // namespace ui
} // namespace rm
