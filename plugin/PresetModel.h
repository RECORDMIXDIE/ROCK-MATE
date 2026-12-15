// ROCK-MATE plugin shell — preset order, navigation and the STOCK presets (master PS01-PS03). Plain C++17, no JUCE.
#pragma once
#include "StateCodec.h"
#include <string>
#include <vector>

namespace rm {
namespace shell {

// STOCK presets: starting points made from the real controls only (rhythm, tempo, the P48B trimmers, the supply, the
// direct-out mode, the velocity switch). Plain names. They never carry USER patterns or a unit seed, so loading one
// leaves the artist's patterns and UNIT No. alone. Nobody on the team has listened to them: the values set what the
// name says on the stub's laws and must be re-checked against the reference engine (docs/SHELL_NOTES.md).
struct StockPreset {
    const char* name;
    int rhythm;                    // 0..5 = A..F
    double tempo, volume;          // %
    double trim[7];                // GAIN, NOISE, BD VOL, BD LEN, BD PIT, HH VOL, TEQK (%)
    int supply;                    // 0 adapter, 1 battery
    double battery;                // %
    int directMode;                // 0 CLEAN VOICE, 1 VIA OUTPUT STAGE
    int velocity;                  // 0 FIXED, 1 VELOCITY
    const char* note;              // what it sets
};

int numStockPresets();
const StockPreset& stockPreset(int index);
PresetValues stockPresetValues(int index);
int findStockPreset(const std::string& name);        // -1 if none

std::vector<std::string> sortUserNames(std::vector<std::string> names);   // A-Z ignoring ASCII case, stable

struct MenuRow {
    enum class Type { item, heading, emptyNote };
    Type type = Type::item;
    PresetRef ref;
    std::string label;
};

// Default; heading USER; the user's presets A-Z, or one unselectable note; heading STOCK; the stock presets in order.
// Default is never repeated inside STOCK (master PS01).
std::vector<MenuRow> buildPresetMenu(const std::vector<std::string>& sortedUserNames);
constexpr const char* kEmptyUserNote = "NONE SAVED YET\nSAVE WITH THE DISK ICON";   // two lines on the panel

std::vector<PresetRef> navigationOrder(const std::vector<std::string>& sortedUserNames);   // Default -> USER -> STOCK
PresetRef stepPreset(const std::vector<PresetRef>& order, const PresetRef& current, int direction);   // wraps

std::string presetFileStem(const std::string& name);
std::string trimName(const std::string& name);

} // namespace shell
} // namespace rm
