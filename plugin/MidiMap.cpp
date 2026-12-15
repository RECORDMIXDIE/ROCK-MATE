// ROCK-MATE plugin shell — see MidiMap.h.
#include "MidiMap.h"

namespace rm {
namespace shell {

MidiMap::MidiMap() { reset(); }

void MidiMap::reset()
{
    for (int v = 0; v < kMaxVoices; ++v) voiceNote[v] = v < numVoices() ? voiceInfo(v).defaultMidiNote : -1;
}

bool MidiMap::operator==(const MidiMap& o) const
{
    for (int v = 0; v < kMaxVoices; ++v) if (voiceNote[v] != o.voiceNote[v]) return false;
    return true;
}

NoteAction classifyNote(const MidiMap& m, int note)
{
    NoteAction a;
    if (note < 0 || note > 127) return a;
    for (int v = 0; v < numVoices() && v < kMaxVoices; ++v)
        if (m.voiceNote[v] == note) a.voiceMask |= (1u << v);
    if (a.voiceMask != 0) { a.role = NoteRole::voices; return a; }
    if (note >= kRhythmSelectBase && note < kRhythmSelectBase + kNumRhythms) {
        a.role = NoteRole::rhythm;
        a.rhythm = note - kRhythmSelectBase;
    } else if (note == kSoloNote) {
        a.role = NoteRole::solo;
    } else if (note == kStartStopNote) {
        a.role = NoteRole::startStop;
    }
    return a;
}

} // namespace shell
} // namespace rm
