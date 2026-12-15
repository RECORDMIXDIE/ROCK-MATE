// ROCK-MATE plugin shell — the shell's view of the contract's parameter table (engine/EngineAPI.h, engine/RmParams.cpp).
//
// Ranges, defaults, steps, value text and typed entry are the engine's (rm::paramInfo, normalizedToPlain,
// plainToNormalized, plainToText, textToPlain): the host, the panel and the engine use the same functions. This file adds
// the host's normalised float, clamping and snapping, the step of a wheel notch / arrow key, the drag travel, and which
// parameters a session and a preset hold. Plain C++17, no JUCE.
#pragma once
#include "EngineAPI.h"
#include <string>

namespace rm {
namespace shell {

const char* key(int id);              // stable string ID (host parameter ID, state key). Never change after a release.
const char* hostName(int id);         // the name a host shows

bool   isDiscrete(int id);
bool   isBoolean(int id);
int    numSteps(int id);              // discrete positions; 0 for continuous
int    stepIndex(int id, double plain);

double clampPlain(int id, double plain);
double normToPlain(int id, double norm);
double plainToNorm(int id, double plain);
float  snapNorm(int id, float norm);  // clamp to 0..1 (NaN -> default); discrete parameters land exactly on their steps
double defaultPlain(int id);
double defaultNorm(int id);

std::string plainText(int id, double plain);
std::string normText(int id, double norm);
bool parseText(int id, const std::string& text, double& plainOut);   // typed entry (rm::textToPlain), clamped
std::string entryText(int id, double plain);                         // what a typed-entry field starts with

// One wheel notch / arrow key (UX_CONTROLS.md): % controls 1 % (fine 0.1 %); choices one position (no wrap).
double stepPlain(int id, double plain, int direction, bool fine);
// Vertical drag travel in panel points for the whole range (UX_CONTROLS.md): knobs 160 pt, trimmers 200 pt (mockup).
double dragTravel(int id);

// Which parameters the SESSION restores: all but SOLO (momentary: a reopened session never starts with SOLO held).
constexpr bool isSessionParam(int id) { return id >= 0 && id < kNumParams && id != kSolo; }
// Which parameters a PRESET holds: the sound and the rhythm, not the transport or the session's quality choices:
// not RUN, CLOCK, SOLO, OS PLAY, OS RENDER or BYPASS (docs/SHELL_NOTES.md "Presets").
constexpr bool isPresetParam(int id)
{
    return id >= 0 && id < kNumParams && id != kRun && id != kClock && id != kSolo && id != kOsPlay && id != kOsRender
        && id != kBypass;
}

} // namespace shell
} // namespace rm
