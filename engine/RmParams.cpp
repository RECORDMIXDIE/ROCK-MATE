// ROCK-MATE — parameter table, voices and pattern ROM of the ENGINE STUB (engine-stub/, kind STUB).
//
// UX designer / shell owner, 15 Dec 2026. Implements the table half of engine/EngineAPI.h rev. 3 so that the shell, the
// editor and the release route can be built and tested before the algo engineer's reference engine exists. Every number
// here that is not in the contract or the research spec is a PLACEHOLDER chosen for the stub; the reference engine's own
// RmParams.cpp replaces this file (scripts/assemble_from_workspace.sh) and is the single source of ranges, defaults and
// value text from then on.
//
// Sources: EngineAPI.h rev. 3 (ids, choices, defaults it names, voice 4 = TOM, SOLO = SD + BD, SOLO RATE; TEMPO 0 = SLOW,
// VOLUME 0 = OFF), research/RESEARCH_SPEC.md
// S3/S4 (tempo span from TEQK, 66-234 BPM placeholder), research/PANEL_TRANSCRIPTION.md (the six rhythms, PANEL-READ),
// components.json (trimmer values).
// Plain C++17, no JUCE, no allocation.
#include "EngineAPI.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <string>

namespace rm {

// ---- voices -----------------------------------------------------------------------------------------------------------
namespace {
const VoiceInfo kVoices[] = {
    { "BD",   "BASS",   "BD",   36, false },
    { "SD",   "SNARE",  "SD",   38, false },
    { "HH",   "HI-HAT", "HH",   42, false },
    { "TOM",  "TOM",    "TOM",  41, true  },   // rev 2: staff position S3 (panel notation); circuit = H-LC hypothesis
};
constexpr int kStubVoices = 4;
} // namespace

int numVoices() { return kStubVoices; }
const VoiceInfo& voiceInfo(int v) { return kVoices[(v < 0 || v >= kStubVoices) ? 0 : v]; }

// ---- patterns: contract rev. 2, PANEL-READ (research/PANEL_TRANSCRIPTION.md; the faceplate's own staves) ---------------
namespace {
constexpr int BD = 0, SD = 1, HH = 2, TM = 3;

std::uint32_t steps(std::initializer_list<int> oneBased)
{
    std::uint32_t m = 0;
    for (int s : oneBased) m |= (1u << (s - 1));
    return m;
}

Pattern make(int length, int perBeat, std::uint32_t bd, std::uint32_t sd, std::uint32_t hh, std::uint32_t tom)
{
    Pattern p;
    p.length = std::uint8_t(length);
    p.stepsPerBeat = std::uint8_t(perBeat);
    p.hits[BD] = bd; p.hits[SD] = sd; p.hits[HH] = hh; p.hits[TM] = tom;
    return p;
}

struct Rom {
    Pattern r[kNumRhythms];
    Pattern fill;
    Rom()
    {
        const std::uint32_t eighths = steps({ 1, 3, 5, 7, 9, 11, 13, 15 });
        // The printed accents (">") fall on the backbeat voice's hits; they are notation, not applied (lead decision).
        r[0] = make(16, 4, steps({ 1, 5, 9, 13 }), steps({ 5, 13 }), 0, 0);                         // A SWING TROT
        r[1] = make(16, 4, steps({ 1, 7, 9, 15 }), 0, eighths, steps({ 5, 13 }));                   // B DOWN BEAT
        r[2] = make(16, 4, steps({ 1, 7, 9, 15 }), 0, eighths, steps({ 5, 11 }));                   // C JAZZ ROCK
        r[3] = make(16, 4, steps({ 1, 7, 9, 15 }), 0, eighths, steps({ 5, 7, 13 }));                // D ROCK BEAT
        r[4] = make(16, 4, steps({ 1, 5, 9, 13 }), 0, eighths, steps({ 1, 5, 9, 13 }));             // E FOUR BEAT
        r[5] = make(12, 3, steps({ 1, 6, 7, 12 }), 0, 0xFFFu, steps({ 4, 10 }));                    // F SLOW BALLAD, triplets
        // SOLO: SD + BD on every clock step while held (rev 2); HH and TOM of the pattern continue.
        fill = make(16, 4, 0xFFFFu, 0xFFFFu, 0, 0);
    }
};
const Rom& rom() { static const Rom r; return r; }

const char* const kRhythmNames[kNumRhythms] = { "SWING TROT", "DOWN BEAT", "JAZZ ROCK", "ROCK BEAT", "FOUR BEAT", "SLOW BALLAD" };
} // namespace

const char* rhythmName(int r) { return kRhythmNames[(r < 0 || r >= kNumRhythms) ? 0 : r]; }
const Pattern& romPattern(int r) { return rom().r[(r < 0 || r >= kNumRhythms) ? 0 : r]; }
const Pattern& fillPattern() { return rom().fill; }
bool romPatternsAreProvisional() { return false; }   // rev 2: transcribed from the faceplate staves

// ---- parameters -------------------------------------------------------------------------------------------------------
namespace {
const ParamInfo kParams[kNumParams] = {
    { "rhythm",      "RHYTHM",         0.0,   5.0,   3.0,  6 },
    { "bank",        "BANK",           0.0,   1.0,   0.0,  2 },
    { "run",         "START/STOP",     0.0,   1.0,   1.0,  2 },
    { "clock",       "CLOCK",          0.0,   1.0,   0.0,  2 },
    { "tempo",       "TEMPO",          0.0, 100.0,  47.0,  0 },
    { "volume",      "VOLUME",         0.0, 100.0,  72.0,  0 },
    { "solo",        "SOLO",           0.0,   1.0,   0.0,  2 },
    { "solo_rate",   "SOLO RATE",      0.0,   2.0,   2.0,  3 },
    { "trim_gain",   "GAIN",           0.0, 100.0,  50.0,  0 },
    { "trim_noise",  "NOISE",          0.0, 100.0,  50.0,  0 },
    { "trim_bdvol",  "BD VOL",         0.0, 100.0,  50.0,  0 },
    { "trim_bdlen",  "BD LEN",         0.0, 100.0,  50.0,  0 },
    { "trim_bdpit",  "BD PIT",         0.0, 100.0,  50.0,  0 },
    { "trim_hhvol",  "HH VOL",         0.0, 100.0,  50.0,  0 },
    { "trim_teqk",   "TEQK",           0.0, 100.0,  50.0,  0 },
    { "supply",      "SUPPLY",         0.0,   1.0,   0.0,  2 },
    { "battery",     "BATTERY CHARGE", 0.0, 100.0,  85.0,  0 },
    { "direct_mode", "DIRECT OUTS",    0.0,   1.0,   0.0,  2 },
    { "velocity",    "MIDI VELOCITY",  0.0,   1.0,   0.0,  2 },
    { "os_play",     "OS LIVE",        0.0,   2.0,   0.0,  3 },
    { "os_render",   "OS RENDER",      0.0,   3.0,   0.0,  4 },
    { "bypass",      "BYPASS",         0.0,   1.0,   0.0,  2 },
};

// The P48B trimmers' full resistance (components.json; research spec section 5).
double trimMaxOhms(int id)
{
    switch (id) {
        case kTrimGain:  return 10000.0;
        case kTrimNoise: return 10000.0;
        case kTrimBdVol: return 500000.0;
        case kTrimBdLen: return 500.0;
        case kTrimBdPit: return 10000.0;
        case kTrimHhVol: return 100000.0;
        case kTrimTeqk:  return 100000.0;
        default: return 0.0;
    }
}

bool isTrim(int id) { return id >= kTrimGain && id <= kTrimTeqk; }

// "5.0k", "250k", "250Ω" (the mockup's ohm() rule); the maximum without decimals: "10k", "500k", "500Ω".
void ohmText(double ohms, bool isMax, char* out, int n)
{
    if (ohms >= 1000.0) {
        const double k = ohms / 1000.0;
        if (isMax || ohms >= 100000.0) std::snprintf(out, size_t(n), "%.0fk", k);
        else std::snprintf(out, size_t(n), "%.1fk", k);
    } else {
        std::snprintf(out, size_t(n), "%.0f\xCE\xA9", std::round(ohms));   // U+03A9 OHM (Greek capital omega)
    }
}

const char* const kChoice[kNumParams][4] = {
    { nullptr },                                       // rhythm: built from the letter and the name
    { "ROM", "USER" },
    { "STOP", "RUN" },
    { "HOST SYNC", "FREE" },
    { nullptr }, { nullptr },
    { "OFF", "HELD" },
    { "QUARTER", "EIGHTH", "SIXTEENTH" },
    { nullptr }, { nullptr }, { nullptr }, { nullptr }, { nullptr }, { nullptr }, { nullptr },
    { "9 V ADAPTER", "BATTERY" },
    { nullptr },
    { "CLEAN VOICE", "VIA OUTPUT STAGE" },
    { "FIXED (ORIGINAL)", "VELOCITY" },
    { "1x", "2x", "4x" },
    { "1x", "2x", "4x", "8x" },
    { "OFF", "ON" },
};

std::string upper(const char* s)
{
    std::string o;
    for (; *s != 0; ++s) o += char(std::toupper(static_cast<unsigned char>(*s)));
    return o;
}

std::string trimmed(const char* s)
{
    std::string t(s);
    const auto b = t.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    const auto e = t.find_last_not_of(" \t\r\n");
    return t.substr(b, e - b + 1);
}

bool parseNumber(const std::string& s, double& out)
{
    if (s.empty()) return false;
    char* end = nullptr;
    const double v = std::strtod(s.c_str(), &end);
    if (end == s.c_str() || ! std::isfinite(v)) return false;
    out = v;
    return true;
}

double clampD(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
} // namespace

const ParamInfo& paramInfo(int id) { return kParams[(id < 0 || id >= kNumParams) ? 0 : id]; }

double normalizedToPlain(int id, double n)
{
    const ParamInfo& p = paramInfo(id);
    n = clampD(std::isfinite(n) ? n : 0.0, 0.0, 1.0);
    const double v = p.minPlain + n * (p.maxPlain - p.minPlain);
    if (p.numSteps > 0) return std::round(v);
    return v;
}

double plainToNormalized(int id, double plain)
{
    const ParamInfo& p = paramInfo(id);
    if (! std::isfinite(plain)) plain = p.defaultPlain;
    plain = clampD(plain, p.minPlain, p.maxPlain);
    if (p.numSteps > 0) plain = std::round(plain);
    return (plain - p.minPlain) / (p.maxPlain - p.minPlain);
}

// Stub laws (placeholders; the reference engine's table replaces them):
//   TEMPO: research spec S3/S4: span (R1 + R2max) / (R1 + R2min) with R1 = 100k, R2 = 47k + TEQK + pot (0..500k);
//          fastest 234 BPM at TEQK mid (C = 0.47 uF placeholder); equal rotation = equal tempo ratio (C-taper rheostat).
//   VOLUME: an audio-taper pot approximated as gain = rotation^2 (0 dB at 100 %).
//   BATTERY: 6.4 V (flat) .. 9.0 V (fresh), linear in charge.
double stubTempoBpm(double tempoPercent, double teqkPercent, double supplyVolts);
double stubTempoBpm(double tempoPercent, double teqkPercent, double supplyVolts)
{
    const double t = clampD(tempoPercent, 0.0, 100.0) / 100.0;
    const double teqk = 100000.0 * clampD(teqkPercent, 0.0, 100.0) / 100.0;
    const double rMin = 100000.0 + 47000.0 + teqk;              // pot at 0 ohm: fastest
    const double rMax = rMin + 500000.0;                        // pot at 500k: slowest
    const double c = 0.47e-6;
    const double periodFast = 0.693 * c * rMin;                 // seconds per clock = per 16th
    const double periodSlow = 0.693 * c * rMax;
    const double period = periodSlow * std::pow(periodFast / periodSlow, t);
    const double sag = std::pow(clampD(supplyVolts, 5.0, 9.6) / 9.0, 0.35);   // a lower rail runs the clock slower (stub)
    return 60.0 / (4.0 * period) * sag;
}

double stubBatteryVolts(double chargePercent);
double stubBatteryVolts(double chargePercent) { return 6.4 + 2.6 * clampD(chargePercent, 0.0, 100.0) / 100.0; }

int plainToText(int id, double plain, char* buf, int bufSize)
{
    if (buf == nullptr || bufSize <= 0) return 0;
    const ParamInfo& p = paramInfo(id);
    if (! std::isfinite(plain)) plain = p.defaultPlain;
    plain = clampD(plain, p.minPlain, p.maxPlain);
    int n = 0;
    if (id == kRhythm) {
        const int r = int(std::round(plain));
        n = std::snprintf(buf, size_t(bufSize), "%c %s", char('A' + r), rhythmName(r));
    } else if (p.numSteps > 0 && kChoice[id][0] != nullptr) {
        n = std::snprintf(buf, size_t(bufSize), "%s", kChoice[id][int(std::round(plain))]);
    } else if (id == kTempo) {
        n = std::snprintf(buf, size_t(bufSize), "%.1f BPM", stubTempoBpm(plain, 50.0, 9.0));
    } else if (id == kVolume) {
        if (plain <= 0.0) n = std::snprintf(buf, size_t(bufSize), "-inf dB");
        else n = std::snprintf(buf, size_t(bufSize), "%.1f dB", 40.0 * std::log10(plain / 100.0));
    } else if (isTrim(id)) {
        char a[24], b[24];
        ohmText(trimMaxOhms(id) * plain / 100.0, false, a, int(sizeof(a)));
        ohmText(trimMaxOhms(id), true, b, int(sizeof(b)));
        n = std::snprintf(buf, size_t(bufSize), "%s / %s", a, b);
    } else if (id == kBattery) {
        n = std::snprintf(buf, size_t(bufSize), "%.2f V", stubBatteryVolts(plain));
    } else {
        n = std::snprintf(buf, size_t(bufSize), "%.1f %%", plain);
    }
    if (n < 0) { buf[0] = 0; return 0; }
    return n >= bufSize ? bufSize - 1 : n;
}

bool textToPlain(int id, const char* text, double& plainOut)
{
    if (text == nullptr) return false;
    const ParamInfo& p = paramInfo(id);
    const std::string t = trimmed(text);
    if (t.empty()) return false;
    const std::string u = upper(t.c_str());
    if (id == kRhythm) {
        if (u.size() >= 1 && u[0] >= 'A' && u[0] <= 'F' && (u.size() == 1 || u[1] == ' ' || u[1] == '-' || u[1] == '.')) {
            plainOut = double(u[0] - 'A');
            return true;
        }
        for (int r = 0; r < kNumRhythms; ++r)
            if (u == rhythmName(r) || u.find(rhythmName(r)) != std::string::npos) { plainOut = r; return true; }
        double v = 0;
        if (parseNumber(u, v)) { plainOut = clampD(std::round(v), 0.0, 5.0); return true; }
        return false;
    }
    if (p.numSteps > 0 && kChoice[id][0] != nullptr) {
        for (int i = 0; i < p.numSteps; ++i) {
            const std::string c = upper(kChoice[id][i]);
            if (u == c || (u.size() >= 2 && c.compare(0, u.size(), u) == 0)) { plainOut = p.minPlain + i; return true; }
        }
        if (p.numSteps == 2 && (u == "1" || u == "ON" || u == "TRUE" || u == "YES")) { plainOut = 1.0; return true; }
        if (p.numSteps == 2 && (u == "0" || u == "OFF" || u == "FALSE" || u == "NO")) { plainOut = 0.0; return true; }
        if (id == kOsPlay || id == kOsRender) {
            double v = 0;
            if (parseNumber(u, v)) {
                for (int i = 0; i < p.numSteps; ++i)
                    if (std::fabs(v - double(1 << i)) < 0.01) { plainOut = i; return true; }
            }
        }
        return false;
    }
    double v = 0;
    if (id == kVolume) {
        if (u.rfind("-INF", 0) == 0) { plainOut = 0.0; return true; }
        if (! parseNumber(u, v)) return false;
        if (u.find("DB") != std::string::npos || v <= 0.0) {       // decibels (a bare 0 or negative number is dB too)
            plainOut = clampD(100.0 * std::pow(10.0, v / 40.0), 0.0, 100.0);
            return true;
        }
        plainOut = clampD(v, 0.0, 100.0);
        return true;
    }
    if (id == kTempo && u.find("BPM") != std::string::npos) {
        if (! parseNumber(u, v)) return false;
        // invert the stub law at TEQK mid, 9 V
        const double lo = stubTempoBpm(0.0, 50.0, 9.0), hi = stubTempoBpm(100.0, 50.0, 9.0);
        v = clampD(v, lo, hi);
        plainOut = 100.0 * std::log(v / lo) / std::log(hi / lo);
        return true;
    }
    if (id == kBattery && u.find('V') != std::string::npos && u.find('%') == std::string::npos) {
        if (! parseNumber(u, v)) return false;
        plainOut = clampD((v - 6.4) / 2.6 * 100.0, 0.0, 100.0);
        return true;
    }
    if (isTrim(id) && (u.find('K') != std::string::npos || u.find("\xCE\xA9") != std::string::npos || u.find("OHM") != std::string::npos)) {
        if (! parseNumber(u, v)) return false;
        if (u.find('K') != std::string::npos) v *= 1000.0;
        plainOut = clampD(100.0 * v / trimMaxOhms(id), 0.0, 100.0);
        return true;
    }
    if (! parseNumber(u, v)) return false;
    plainOut = clampD(v, p.minPlain, p.maxPlain);
    return true;
}

} // namespace rm
