// ROCK-MATE editor — drum notation as the faceplate prints it (Faceplate.dc.html notate(); PANEL V2, approved).
//
// Four staff positions = four voices (research/PANEL_TRANSCRIPTION.md): HI-HAT above the staff (beamed 8ths in groups
// of eight steps, triplet 8ths in groups of three with a "3"), SNARE in the 3rd space and TOM in the 2nd space (stems
// up, one "up" layer), BASS DRUM in the bottom space (stems down); quarter rests for an empty beat of the up layer, 8th
// rests before a single off-beat 8th, flags, and the accents ">" over the backbeat voice (shown only while the pattern
// is the ROM's). Generalised for USER edits: a 16th position (odd step of a 4-per-beat beat) gives double beams or a
// double flag and no rest (rests are omitted where they would be ambiguous). Current-step notes are red only in the
// selected box, with a red playhead.
#pragma once
#include <juce_graphics/juce_graphics.h>
#include "EngineAPI.h"

namespace rm {
namespace ui {

constexpr float kBoxW = 176.f, kBoxH = 66.f;

struct StaveDraw {
    float bx = 0.f, by = 0.f;           // the box's top-left (inner coordinates)
    const Pattern* pattern = nullptr;
    char letter = 'A';
    bool selected = false;
    bool live = false;                  // draw the playhead and red current notes (selected box only)
    int currentStep = 0;
    bool accents = true;                // the ROM's accents (backbeat voice)
};

void drawStaveBox(juce::Graphics& g, const StaveDraw& s);
// where step i's note stands in a box at bx (inner coordinates; the notehead's centre). What changes from one step to the
// next lies within [x - 8, x + 10] of the old and the new step's x (playhead, red heads, stems, flags), full box height.
float staveStepX(float bx, const Pattern& p, int i);
// one of the three SOLO boxes: 0 quarter, 1 two 8ths, 2 four 16ths of SD + BD; red notes while held and selected
void drawSoloBox(juce::Graphics& g, int index, bool selected, bool held);

} // namespace ui
} // namespace rm
