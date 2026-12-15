// ROCK-MATE plugin shell — see PresetModel.h.
#include "PresetModel.h"
#include <algorithm>
#include <cctype>

namespace rm {
namespace shell {

namespace {
//                                rhythm tempo vol   GAIN NOISE BDVOL BDLEN BDPIT HHVOL TEQK  sup  bat dir vel
// Values checked against the OPTIMISED engine through its API (tools/measure_presets.cpp, 15 Dec 2026; numbers in
// docs/SHELL_NOTES.md section 8): each preset does what its name says on that engine. TEMPO values are multiples of
// 100/1024 % (exact as the host's float), chosen on the even law (TEMPO 0 = 68, 100 = 236 BPM clock at TEQK mid).
//                                rhythm  tempo        vol   GAIN NOISE BDVOL BDLEN BDPIT HHVOL TEQK  sup  bat dir vel
const StockPreset kStock[] = {
    { "Fresh Battery",            3, 45.703125,   75.0, { 50, 50, 50, 50, 50, 50, 50 }, 1, 100.0, 0, 0,
      "D ROCK BEAT at 120 BPM on a new 9 V battery (SUPPLY BATTERY, charge 100 %: about 8.8 V)." },
    { "Tired Battery",            5, 0.0,         75.0, { 50, 50, 50, 50, 50, 50, 50 }, 1, 25.0, 0, 0,
      "F SLOW BALLAD at the slowest clock on a run-down battery (charge 25 %: about 6.5 V): quieter, a shorter bass drum, a weaker snare." },
    { "Low Bass Drum",            1, 31.0546875,  75.0, { 50, 50, 60, 75, 0, 50, 50 }, 0, 85.0, 0, 0,
      "B DOWN BEAT at 100 BPM; BD PIT fully down, BD LEN 75 %, BD VOL 60 %: a lower, longer, louder bass drum." },
    { "Short Bass Drum",          2, 53.3203125,  75.0, { 50, 50, 55, 5, 60, 50, 50 }, 0, 85.0, 0, 0,
      "C JAZZ ROCK at 132 BPM; BD LEN 5 %, BD PIT 60 %: a short, slightly higher bass drum." },
    { "More Noise",               4, 58.10546875, 75.0, { 85, 100, 50, 50, 50, 60, 50 }, 0, 85.0, 0, 0,
      "E FOUR BEAT at 140 BPM; NOISE 100 %, GAIN 85 %, HH VOL 60 %: a louder hi-hat (about +4 dB) and a slightly louder snare." },
    { "Direct Outs via Amp",      0, 40.13671875, 75.0, { 50, 50, 50, 50, 50, 50, 50 }, 0, 85.0, 1, 1,
      "A SWING TROT at 112 BPM; DIRECT OUTS VIA OUTPUT STAGE and MIDI VELOCITY on, for multitrack recording." },
};
constexpr int kNumStock = int(sizeof(kStock) / sizeof(kStock[0]));

int lowerCompare(const std::string& a, const std::string& b)
{
    const size_t n = std::min(a.size(), b.size());
    for (size_t i = 0; i < n; ++i) {
        const int x = std::tolower(static_cast<unsigned char>(a[i])), y = std::tolower(static_cast<unsigned char>(b[i]));
        if (x != y) return x < y ? -1 : 1;
    }
    return a.size() == b.size() ? 0 : (a.size() < b.size() ? -1 : 1);
}
} // namespace

int numStockPresets() { return kNumStock; }
const StockPreset& stockPreset(int i) { return kStock[std::clamp(i, 0, kNumStock - 1)]; }

PresetValues stockPresetValues(int index)
{
    const StockPreset& s = stockPreset(index);
    PresetValues v;
    v.norm[kRhythm] = float(plainToNorm(kRhythm, s.rhythm));
    v.norm[kBank] = float(plainToNorm(kBank, 0));
    v.norm[kTempo] = float(plainToNorm(kTempo, s.tempo));
    v.norm[kVolume] = float(plainToNorm(kVolume, s.volume));
    for (int t = 0; t < 7; ++t) v.norm[kTrimGain + t] = float(plainToNorm(kTrimGain + t, s.trim[t]));
    v.norm[kSupply] = float(plainToNorm(kSupply, s.supply));
    v.norm[kBattery] = float(plainToNorm(kBattery, s.battery));
    v.norm[kDirectMode] = float(plainToNorm(kDirectMode, s.directMode));
    v.norm[kVelocity] = float(plainToNorm(kVelocity, s.velocity));
    return v;
}

int findStockPreset(const std::string& name)
{
    for (int i = 0; i < kNumStock; ++i) if (name == kStock[i].name) return i;
    return -1;
}

std::vector<std::string> sortUserNames(std::vector<std::string> names)
{
    std::stable_sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) {
        const int c = lowerCompare(a, b);
        return c != 0 ? c < 0 : a < b;
    });
    return names;
}

std::vector<MenuRow> buildPresetMenu(const std::vector<std::string>& user)
{
    std::vector<MenuRow> rows;
    rows.push_back({ MenuRow::Type::item, PresetRef(), "Default" });
    rows.push_back({ MenuRow::Type::heading, {}, "USER" });
    if (user.empty()) rows.push_back({ MenuRow::Type::emptyNote, {}, kEmptyUserNote });
    for (const auto& n : user) rows.push_back({ MenuRow::Type::item, { PresetKind::user, n }, n });
    rows.push_back({ MenuRow::Type::heading, {}, "STOCK" });
    for (int i = 0; i < kNumStock; ++i) rows.push_back({ MenuRow::Type::item, { PresetKind::stock, kStock[i].name }, kStock[i].name });
    return rows;
}

std::vector<PresetRef> navigationOrder(const std::vector<std::string>& user)
{
    std::vector<PresetRef> order;
    for (const auto& r : buildPresetMenu(user)) if (r.type == MenuRow::Type::item) order.push_back(r.ref);
    return order;
}

PresetRef stepPreset(const std::vector<PresetRef>& order, const PresetRef& current, int direction)
{
    if (order.empty()) return current;
    const auto it = std::find(order.begin(), order.end(), current);
    const int n = int(order.size());
    if (it == order.end()) return direction >= 0 ? order.front() : order.back();
    const int i = int(it - order.begin());
    return order[size_t(((i + (direction >= 0 ? 1 : -1)) % n + n) % n)];
}

std::string trimName(const std::string& name)
{
    std::string s;
    for (char c : name) s += (static_cast<unsigned char>(c) < 0x20) ? ' ' : c;
    const auto b = s.find_first_not_of(' ');
    if (b == std::string::npos) return {};
    const auto e = s.find_last_not_of(' ');
    s = s.substr(b, e - b + 1);
    if (s.size() > 48) s.resize(48);
    return s;
}

std::string presetFileStem(const std::string& name)
{
    std::string s;
    for (char c : trimName(name)) {
        const unsigned char u = static_cast<unsigned char>(c);
        s += (std::isalnum(u) || c == ' ' || c == '-' || c == '_' || u >= 0x80) ? c : '_';
    }
    if (s.empty() || s[0] == '.') s = "_" + s;
    return s;
}

} // namespace shell
} // namespace rm
