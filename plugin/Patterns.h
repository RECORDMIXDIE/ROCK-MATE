// ROCK-MATE plugin shell — patterns as the panel and the session see them: the USER bank, editing, the pattern in force,
// the staff's description, and the 1-bar MIDI clip that DRAG MIDI hands to the host. Plain C++17, no JUCE.
#pragma once
#include "EngineAPI.h"
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace rm {
namespace shell {

using UserBank = std::array<Pattern, kNumRhythms>;

bool samePattern(const Pattern& a, const Pattern& b);         // length, stepsPerBeat, every voice's hits and levels
UserBank romCopies();                                         // the USER bank of a new instance: copies of the ROM
bool isEdited(const UserBank& user, int rhythm);              // USER <letter> differs from ROM <letter>
Pattern sanitized(const Pattern& p);                          // length 1..kMaxSteps, stepsPerBeat 1..8, no bits past length

bool hasHit(const Pattern& p, int voice, int step);
void setHit(Pattern& p, int voice, int step, bool on);
void toggleHit(Pattern& p, int voice, int step);

// What a matrix click does (lead decision, 15 Dec 2026: protects the artist's work). USER slots start as copies of ROM.
//  - bank USER: the cell of USER <letter> toggles                                              -> editedUser
//  - bank ROM, USER <letter> still equals ROM <letter>: copy, toggle there, switch to USER     -> copiedFromRom
//  - bank ROM, USER <letter> already differs from ROM: the click is NOT applied; the bank switches to USER so the artist
//    sees the edits there (the panel says so)                                                 -> showUserEdits
//  - SOLO held (the fill is not editable), an invalid voice or a step past the pattern: nothing -> none
enum class MatrixClick { none, editedUser, copiedFromRom, showUserEdits };
MatrixClick applyMatrixClick(UserBank& user, int bank, int rhythm, bool soloHeld, int voice, int step);
inline bool switchesToUser(MatrixClick c) { return c == MatrixClick::copiedFromRom || c == MatrixClick::showUserEdits; }
inline bool changesPattern(MatrixClick c) { return c == MatrixClick::editedUser || c == MatrixClick::copiedFromRom; }

// The pattern in force for the panel: the fill while SOLO is held, else ROM or USER of the selected letter.
const Pattern& patternInForce(const UserBank& user, int bank, int rhythm, bool solo);

// "4/4 · 16 steps", "12/8 · 12 steps", "held · 16ths" (the staff's meta line; UTF-8 middle dot)
std::string metaText(const Pattern& p, bool solo);
void timeSignature(const Pattern& p, int& top, int& bottom); // 4/4, or 12/8 for 12 steps of 3 per beat, else n/4

// Note names in the convention the brief and Ableton Live use (60 = C3, so 36 = C1, 24 = C0): "C1", "F#1", "C-2".
std::string noteName(int note);

// A Standard MIDI File (format 0, 96 ticks per quarter) holding one cycle of the pattern: one note per hit, the note of
// each voice from `voiceNotes`, velocity 100 (or the pattern's level), a step = 1 / stepsPerBeat quarter note, each note
// held for 75 % of a step; the track is named `trackName`; tempo meta = `bpm`; time signature from timeSignature().
std::vector<std::uint8_t> midiClip(const Pattern& p, const int* voiceNotes, int numVoicesInPattern, double bpm,
                                   const std::string& trackName);

} // namespace shell
} // namespace rm
