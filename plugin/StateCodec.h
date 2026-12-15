// ROCK-MATE plugin shell — versioned session state and preset text (master ST01-ST03). Plain C++17, no JUCE.
//
// A state is a short UTF-8 text: a header line "<MAGIC> <version>" followed by "key=value" lines. Unknown keys are
// ignored and missing keys keep the caller's defaults, so a state written by a build with fewer or more keys still loads.
// Parameter values are the exact bit pattern of the normalised float the host sees (recall is exact); ".text" lines are
// for people and are never read back. A damaged line is skipped; a damaged or out-of-range value keeps the default; a
// text that is not a ROCK-MATE state changes nothing.
//
// The SESSION holds (ST01): every parameter except SOLO (momentary); the six USER patterns; the MIDI map; the unit's
// seed (UNIT No.: the component tolerances of this instance); the open view (PANEL / INSIDE THE TIN); the interface
// scale; which preset the bar shows and that preset's stored parameter values (for the unsaved-changes mark).
// Not saved: the counter position, SOLO, sounding voices (a reopened session starts at step 1, ST04).
// A PRESET holds shell::isPresetParam() parameters; a USER preset also holds the six USER patterns and the unit seed
// (docs/SHELL_NOTES.md "Presets").
#pragma once
#include "ParamSpec.h"
#include "Patterns.h"
#include "MidiMap.h"
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace rm {
namespace shell {

class KeyValues {
public:
    void set(const std::string& key, const std::string& value);
    bool has(const std::string& key) const;
    std::string get(const std::string& key, const std::string& fallback = {}) const;
    const std::vector<std::pair<std::string, std::string>>& items() const { return items_; }
private:
    std::vector<std::pair<std::string, std::string>> items_;
};

std::string encodeKeyValues(const std::string& magic, int version, const KeyValues& kv);
bool decodeKeyValues(const std::string& text, const std::string& magic, int& versionOut, KeyValues& kvOut);

std::string u32ToHex(std::uint32_t v);
bool hexToU32(const std::string& hex, std::uint32_t& out);
std::string floatToBits(float v);
bool bitsToFloat(const std::string& hex, float& out);       // false if malformed or not finite
bool parseIntStrict(const std::string& s, int& out);

enum class PresetKind { factoryDefault = 0, user = 1, stock = 2 };

struct PresetRef {
    PresetKind  kind = PresetKind::factoryDefault;
    std::string name = "Default";
    bool operator==(const PresetRef& o) const { return kind == o.kind && name == o.name; }
    bool operator!=(const PresetRef& o) const { return ! (*this == o); }
};

struct PresetValues {
    float norm[kNumParams];           // isPresetParam() entries are preset data; the others stay at defaults
    bool hasPatterns = false;         // USER presets: the six USER patterns
    UserBank patterns;
    bool hasSeed = false;             // USER presets: the unit seed
    std::uint32_t seed = 0;
    PresetValues();                   // the contract defaults, no patterns, no seed
    bool paramsEqual(const PresetValues& o) const;   // preset parameters only
};

constexpr int kSessionVersion = 1;
constexpr const char* kSessionMagic = "ROCKMATESTATE";
constexpr int kMinUiScale = 79, kMaxUiScale = 150;  // 600 .. 1140 px of the 760 x 760 panel
constexpr std::uint32_t kDefaultSeed = 417u;        // UNIT No. 0417 (the approved mockup's)

enum class View { panel = 0, inside = 1 };

struct SessionState {
    float norm[kNumParams];
    UserBank user;
    MidiMap midi;
    bool hasSeed = false;
    std::uint32_t seed = kDefaultSeed;
    bool hasView = false;
    View view = View::panel;
    bool hasUiScale = false;
    int uiScale = 100;
    PresetRef preset;
    PresetValues presetValues;
    SessionState();                   // contract defaults, ROM copies in USER, default MIDI map
};

std::string encodeSession(const SessionState& s);
bool decodeSession(const std::string& text, SessionState& out);     // false (out untouched) if not a ROCK-MATE state

constexpr int kPresetVersion = 1;
constexpr const char* kPresetMagic = "ROCKMATEPRESET";
std::string encodePreset(const std::string& name, const PresetValues& v);
bool decodePreset(const std::string& text, std::string& nameOut, PresetValues& out);

// pattern lines shared by sessions and presets: "<prefix>.<L>.length", ".spb", ".<voiceId>" (8 hex), ".<voiceId>.level"
void writePatterns(KeyValues& kv, const std::string& prefix, const UserBank& bank);
bool readPatterns(const KeyValues& kv, const std::string& prefix, UserBank& bank);   // true if any pattern key was found

} // namespace shell
} // namespace rm
