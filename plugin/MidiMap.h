// ROCK-MATE plugin shell — what an incoming MIDI note does (docs/MIDI.md). Plain C++17, no JUCE, no allocation.
//
//   voice notes      one per voice, default rm::voiceInfo(v).defaultMidiNote (BD 36 C1, TONE 37 C#1, SD 38 D1,
//                    HH 42 F#1); learnable on the INSIDE THE TIN view; saved with the session. A note-on strikes the voice.
//   rhythm select    24..29 (C0..F0) -> A..F (note-on)
//   SOLO             30 (F#0): held while the note is held (note-on / note-off)
//   START/STOP       31 (G0): each note-on toggles RUN; a start restarts the pattern from step 1 at the note's sample
// Voice notes win over the control notes: a voice learned onto 24..31 triggers the voice and the control does not act.
// Two voices may share a note (one key strikes both). Channels are ignored (omni).
#pragma once
#include "EngineAPI.h"

namespace rm {
namespace shell {

constexpr int kRhythmSelectBase = 24;     // C0 = A ... F0 = F
constexpr int kSoloNote = 30;             // F#0
constexpr int kStartStopNote = 31;        // G0

struct MidiMap {
    int voiceNote[kMaxVoices];
    MidiMap();                            // the contract's defaults
    void reset();
    bool operator==(const MidiMap& o) const;
    bool operator!=(const MidiMap& o) const { return ! (*this == o); }
};

enum class NoteRole { none, voices, rhythm, solo, startStop };

struct NoteAction {
    NoteRole role = NoteRole::none;
    unsigned voiceMask = 0;               // voices to strike (role voices)
    int rhythm = -1;                      // 0..5 (role rhythm)
};

NoteAction classifyNote(const MidiMap& m, int note);

} // namespace shell
} // namespace rm
