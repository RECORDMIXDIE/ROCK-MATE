// ROCK-MATE plugin shell — see StateCodec.h.
#include "StateCodec.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sstream>

namespace rm {
namespace shell {

// ---- key/value text ----------------------------------------------------------------------------------------------------
void KeyValues::set(const std::string& key, const std::string& value)
{
    for (auto& kv : items_) if (kv.first == key) { kv.second = value; return; }
    items_.emplace_back(key, value);
}
bool KeyValues::has(const std::string& key) const
{
    for (const auto& kv : items_) if (kv.first == key) return true;
    return false;
}
std::string KeyValues::get(const std::string& key, const std::string& fallback) const
{
    for (const auto& kv : items_) if (kv.first == key) return kv.second;
    return fallback;
}

namespace {
std::string clean(const std::string& s)       // one line, no control characters
{
    std::string o;
    for (char c : s) o += (static_cast<unsigned char>(c) < 0x20) ? ' ' : c;
    return o;
}
} // namespace

std::string encodeKeyValues(const std::string& magic, int version, const KeyValues& kv)
{
    std::string out = magic + " " + std::to_string(version) + "\n";
    for (const auto& item : kv.items()) out += clean(item.first) + "=" + clean(item.second) + "\n";
    return out;
}

bool decodeKeyValues(const std::string& text, const std::string& magic, int& versionOut, KeyValues& kvOut)
{
    std::istringstream in(text);
    std::string line;
    if (! std::getline(in, line)) return false;
    if (! line.empty() && line.back() == '\r') line.pop_back();
    if (line.compare(0, magic.size() + 1, magic + " ") != 0) return false;
    int v = 0;
    if (! parseIntStrict(line.substr(magic.size() + 1), v) || v < 1) return false;
    versionOut = v;
    while (std::getline(in, line)) {
        if (! line.empty() && line.back() == '\r') line.pop_back();
        const auto eq = line.find('=');
        if (eq == std::string::npos || eq == 0) continue;                 // damaged line: skipped
        kvOut.set(line.substr(0, eq), line.substr(eq + 1));
    }
    return true;
}

std::string u32ToHex(std::uint32_t v)
{
    char b[9];
    std::snprintf(b, sizeof(b), "%08x", v);
    return b;
}

bool hexToU32(const std::string& hex, std::uint32_t& out)
{
    if (hex.empty() || hex.size() > 8) return false;
    std::uint32_t v = 0;
    for (char c : hex) {
        int d = -1;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        if (d < 0) return false;
        v = (v << 4) | std::uint32_t(d);
    }
    out = v;
    return true;
}

std::string floatToBits(float f)
{
    std::uint32_t u = 0;
    std::memcpy(&u, &f, 4);
    return u32ToHex(u);
}

bool bitsToFloat(const std::string& hex, float& out)
{
    std::uint32_t u = 0;
    if (hex.size() != 8 || ! hexToU32(hex, u)) return false;
    float f = 0.f;
    std::memcpy(&f, &u, 4);
    if (! std::isfinite(f)) return false;
    out = f;
    return true;
}

bool parseIntStrict(const std::string& s, int& out)
{
    if (s.empty() || s.size() > 10) return false;
    size_t i = 0;
    bool neg = false;
    if (s[0] == '-') { neg = true; i = 1; if (s.size() == 1) return false; }
    long long v = 0;
    for (; i < s.size(); ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
        v = v * 10 + (s[i] - '0');
    }
    out = int(neg ? -v : v);
    return true;
}

// ---- values --------------------------------------------------------------------------------------------------------------
PresetValues::PresetValues() : patterns(romCopies())
{
    for (int i = 0; i < kNumParams; ++i) norm[i] = float(defaultNorm(i));
}

bool PresetValues::paramsEqual(const PresetValues& o) const
{
    for (int i = 0; i < kNumParams; ++i)
        if (isPresetParam(i) && norm[i] != o.norm[i]) return false;
    return true;
}

SessionState::SessionState() : user(romCopies())
{
    for (int i = 0; i < kNumParams; ++i) norm[i] = float(defaultNorm(i));
}

namespace {
const char* letter(int r) { static const char* const l[] = { "A", "B", "C", "D", "E", "F" }; return l[r]; }

void writeParams(KeyValues& kv, const std::string& prefix, const float* norm, bool (*which)(int))
{
    for (int i = 0; i < kNumParams; ++i) {
        if (! which(i)) continue;
        kv.set(prefix + key(i), floatToBits(norm[i]));
        kv.set(prefix + key(i) + ".text", normText(i, double(norm[i])));
    }
}

void readParams(const KeyValues& kv, const std::string& prefix, float* norm, bool (*which)(int))
{
    for (int i = 0; i < kNumParams; ++i) {
        if (! which(i)) continue;
        float f = 0.f;
        if (bitsToFloat(kv.get(prefix + key(i)), f) && f >= 0.f && f <= 1.f) norm[i] = snapNorm(i, f);
    }
}

bool sessionParam(int id) { return isSessionParam(id); }
bool presetParam(int id) { return isPresetParam(id); }

std::string hexBytes(const std::uint8_t* b, int n)
{
    static const char* d = "0123456789abcdef";
    std::string s;
    for (int i = 0; i < n; ++i) { s += d[b[i] >> 4]; s += d[b[i] & 15]; }
    return s;
}

bool unhexBytes(const std::string& s, std::uint8_t* b, int n)
{
    if (int(s.size()) != 2 * n) return false;
    for (int i = 0; i < n; ++i) {
        std::uint32_t v = 0;
        if (! hexToU32(s.substr(size_t(2 * i), 2), v)) return false;
        b[i] = std::uint8_t(v);
    }
    return true;
}
} // namespace

void writePatterns(KeyValues& kv, const std::string& prefix, const UserBank& bank)
{
    for (int r = 0; r < kNumRhythms; ++r) {
        const Pattern p = sanitized(bank[size_t(r)]);
        const std::string k = prefix + "." + letter(r);
        kv.set(k + ".length", std::to_string(int(p.length)));
        kv.set(k + ".spb", std::to_string(int(p.stepsPerBeat)));
        for (int v = 0; v < numVoices() && v < kMaxVoices; ++v) {
            kv.set(k + "." + voiceInfo(v).id, u32ToHex(p.hits[v]));
            bool anyLevel = false;
            for (int s = 0; s < kMaxSteps; ++s) anyLevel = anyLevel || p.level[v][s] != 0;
            if (anyLevel) kv.set(k + "." + voiceInfo(v).id + ".level", hexBytes(p.level[v], kMaxSteps));
        }
    }
}

bool readPatterns(const KeyValues& kv, const std::string& prefix, UserBank& bank)
{
    bool any = false;
    for (int r = 0; r < kNumRhythms; ++r) {
        const std::string k = prefix + "." + letter(r);
        Pattern p = bank[size_t(r)];
        bool found = false;
        int n = 0;
        if (parseIntStrict(kv.get(k + ".length"), n) && n >= 1 && n <= kMaxSteps) { p.length = std::uint8_t(n); found = true; }
        if (parseIntStrict(kv.get(k + ".spb"), n) && n >= 1 && n <= 8) { p.stepsPerBeat = std::uint8_t(n); found = true; }
        for (int v = 0; v < numVoices() && v < kMaxVoices; ++v) {
            std::uint32_t h = 0;
            if (hexToU32(kv.get(k + "." + voiceInfo(v).id), h)) { p.hits[v] = h; found = true; }
            std::uint8_t lv[kMaxSteps];
            if (unhexBytes(kv.get(k + "." + voiceInfo(v).id + ".level"), lv, kMaxSteps)) std::memcpy(p.level[v], lv, kMaxSteps);
        }
        if (found) { bank[size_t(r)] = sanitized(p); any = true; }
    }
    return any;
}

// ---- session ---------------------------------------------------------------------------------------------------------------
std::string encodeSession(const SessionState& s)
{
    KeyValues kv;
    writeParams(kv, "param.", s.norm, &sessionParam);
    writePatterns(kv, "user", s.user);
    for (int v = 0; v < numVoices() && v < kMaxVoices; ++v) {
        kv.set(std::string("midi.") + voiceInfo(v).id, std::to_string(s.midi.voiceNote[v]));
        kv.set(std::string("midi.") + voiceInfo(v).id + ".text", noteName(s.midi.voiceNote[v]));
    }
    kv.set("unit.seed", u32ToHex(s.seed));
    kv.set("ui.view", s.view == View::inside ? "inside" : "panel");
    kv.set("ui.scale", std::to_string(s.uiScale));
    kv.set("preset.kind", s.preset.kind == PresetKind::user ? "user" : (s.preset.kind == PresetKind::stock ? "stock" : "default"));
    kv.set("preset.name", s.preset.name);
    writeParams(kv, "preset.param.", s.presetValues.norm, &presetParam);
    return encodeKeyValues(kSessionMagic, kSessionVersion, kv);
}

bool decodeSession(const std::string& text, SessionState& out)
{
    KeyValues kv;
    int version = 0;
    if (! decodeKeyValues(text, kSessionMagic, version, kv)) return false;
    SessionState s = out;
    readParams(kv, "param.", s.norm, &sessionParam);
    s.norm[kSolo] = float(defaultNorm(kSolo));
    readPatterns(kv, "user", s.user);
    for (int v = 0; v < numVoices() && v < kMaxVoices; ++v) {
        int n = 0;
        if (parseIntStrict(kv.get(std::string("midi.") + voiceInfo(v).id), n) && n >= 0 && n <= 127) s.midi.voiceNote[v] = n;
    }
    std::uint32_t seed = 0;
    if (hexToU32(kv.get("unit.seed"), seed) && seed != 0) { s.seed = seed; s.hasSeed = true; }
    const std::string view = kv.get("ui.view");
    if (view == "inside" || view == "panel") { s.view = view == "inside" ? View::inside : View::panel; s.hasView = true; }
    int scale = 0;
    if (parseIntStrict(kv.get("ui.scale"), scale) && scale >= kMinUiScale && scale <= kMaxUiScale) { s.uiScale = scale; s.hasUiScale = true; }
    const std::string kind = kv.get("preset.kind");
    if (kind == "user" || kind == "stock" || kind == "default") {
        s.preset.kind = kind == "user" ? PresetKind::user : (kind == "stock" ? PresetKind::stock : PresetKind::factoryDefault);
        s.preset.name = kv.get("preset.name", s.preset.kind == PresetKind::factoryDefault ? "Default" : "");
        if (s.preset.name.empty()) s.preset = PresetRef();
    }
    readParams(kv, "preset.param.", s.presetValues.norm, &presetParam);
    out = s;
    (void) version;
    return true;
}

// ---- preset files ------------------------------------------------------------------------------------------------------------
std::string encodePreset(const std::string& name, const PresetValues& v)
{
    KeyValues kv;
    kv.set("name", name);
    writeParams(kv, "param.", v.norm, &presetParam);
    if (v.hasPatterns) writePatterns(kv, "user", v.patterns);
    if (v.hasSeed) kv.set("unit.seed", u32ToHex(v.seed));
    return encodeKeyValues(kPresetMagic, kPresetVersion, kv);
}

bool decodePreset(const std::string& text, std::string& nameOut, PresetValues& out)
{
    KeyValues kv;
    int version = 0;
    if (! decodeKeyValues(text, kPresetMagic, version, kv)) return false;
    PresetValues v;
    readParams(kv, "param.", v.norm, &presetParam);
    v.hasPatterns = readPatterns(kv, "user", v.patterns);
    std::uint32_t seed = 0;
    if (hexToU32(kv.get("unit.seed"), seed) && seed != 0) { v.hasSeed = true; v.seed = seed; }
    nameOut = kv.get("name");
    out = v;
    return true;
}

} // namespace shell
} // namespace rm
