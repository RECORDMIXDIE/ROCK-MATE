// ROCK-MATE — parameter table, normalized <-> plain, text and typed entry; voices and the pattern ROM (algo engineer).
// RECORDMIXDIE.
// Single source of the plain ranges, defaults and steps (EngineAPI.h rev 3). Plain C++17, no allocation, no locale
// dependence; safe on any thread. Text is ASCII except the ohm sign of the trimmer texts (UTF-8 "Ω", as on the panel
// mockup); typed entry accepts "Ω", "ohm", "k", "%" and plain numbers.
//
// Physical directions (ALGO_NOTES.md section 2):
//   TEMPO  plain 0 = SLOW .. 100 = QUICK, the even law (geometric step period; RmClock.h tempoLawR2, lead/user decision).
//   VOLUME plain 0 = OFF .. 100 = MAX.    The original turns clockwise toward OFF;  r_phys = 1 - plain/100.
//   trimmers: plain = clockwise wiper rotation 0..100 %; the text shows the IN-CIRCUIT resistance:
//     GAIN  CW = more collector load = more noise-amp gain      in circuit = pos x 10K
//     NOISE CW = more resistance in the junction feed           in circuit = pos x 10K
//     BDVOL CW = louder (less series resistance)                in circuit = (1 - pos) x 500K
//     BDLEN CW = longer decay (more resistance in the R/2 leg)  in circuit = pos x 500 ohm
//     BDPIT CW = higher pitch (less resistance in the R leg)    in circuit = (1 - pos) x 10K
//     HHVOL CW = louder (less series resistance)                in circuit = (1 - pos) x 100K
//     TEQK  CW = more resistance in the tempo leg (slower)      in circuit = pos x 100K
#include "EngineAPI.h"
#include "RmCircuitValues.h"
#include "RmClock.h"
#include "RmExtras.h"
#include "RmSupply.h"
#include <cmath>
#include <cstring>
#include <initializer_list>

namespace rm {

namespace {

// default TEMPO: 120 BPM on the even law (unit 0, 9.0 V, TEQK mid) is plain 45.715 %; the stored default is the nearest
// value whose normalised form 468/1024 is exact in a float (the shell keeps normalised values as floats, and a SYNC render
// must not depend on that rounding): 45.703125 % = 119.98 BPM ("120.0 BPM").
constexpr double kTempoDefault = 45.703125;

//  id              name            min   max   default         steps
const ParamInfo kInfo[kNumParams] = {
    { "rhythm",      "RHYTHM",       0.0,  5.0,  3.0,            6 },
    { "bank",        "BANK",         0.0,  1.0,  0.0,            2 },
    { "run",         "START/STOP",   0.0,  1.0,  1.0,            2 },
    { "clock",       "CLOCK",        0.0,  1.0,  0.0,            2 },
    { "tempo",       "TEMPO",        0.0,  100.0, kTempoDefault, 0 },
    { "volume",      "VOLUME",       0.0,  100.0, 75.0,          0 },
    { "solo",        "SOLO",         0.0,  1.0,  0.0,            2 },
    { "solo_rate",   "SOLO RATE",    0.0,  2.0,  2.0,            3 },
    { "trim_gain",   "GAIN",         0.0,  100.0, 50.0,          0 },
    { "trim_noise",  "NOISE",        0.0,  100.0, 50.0,          0 },
    { "trim_bdvol",  "BD VOL",       0.0,  100.0, 50.0,          0 },
    { "trim_bdlen",  "BD LEN",       0.0,  100.0, 50.0,          0 },
    { "trim_bdpit",  "BD PIT",       0.0,  100.0, 50.0,          0 },
    { "trim_hhvol",  "HH VOL",       0.0,  100.0, 50.0,          0 },
    { "trim_teqk",   "TEQK",         0.0,  100.0, 50.0,          0 },
    { "supply",      "SUPPLY",       0.0,  1.0,  0.0,            2 },
    { "battery",     "BATTERY CHARGE", 0.0, 100.0, 85.0,          0 },
    { "direct_mode", "DIRECT OUTS",  0.0,  1.0,  0.0,            2 },
    { "velocity",    "MIDI VELOCITY", 0.0, 1.0,  0.0,            2 },
    { "os_play",     "OS LIVE",      0.0,  2.0,  0.0,            3 },
    { "os_render",   "OS RENDER",    0.0,  3.0,  0.0,            4 },
    { "bypass",      "BYPASS",       0.0,  1.0,  0.0,            2 },
};

const char* const kRhythmText[6] = { "A SWING TROT", "B DOWN BEAT", "C JAZZ ROCK", "D ROCK BEAT", "E FOUR BEAT", "F SLOW BALLAD" };
const char* const kBankText[2] = { "ROM", "USER" };
const char* const kRunText[2] = { "STOP", "RUN" };
const char* const kClockText[2] = { "HOST SYNC", "FREE" };
const char* const kOnOff[2] = { "OFF", "ON" };
const char* const kSoloText[2] = { "OFF", "HELD" };
const char* const kSoloRateText[3] = { "QUARTER", "EIGHTH", "SIXTEENTH" };
const char* const kSupplyText[2] = { "9 V ADAPTER", "BATTERY" };
const char* const kDirectText[2] = { "CLEAN VOICE", "VIA OUTPUT STAGE" };
const char* const kVelText[2] = { "FIXED (ORIGINAL)", "VELOCITY" };
const char* const kOsText[4] = { "1x", "2x", "4x", "8x" };

bool validId(int id) { return id >= 0 && id < kNumParams; }
bool isTrim(int id) { return id >= kTrimGain && id <= kTrimTeqk; }

double clampRange(int id, double v)
{
    const ParamInfo& p = kInfo[id];
    if (! (v == v)) return p.defaultPlain;
    return v < p.minPlain ? p.minPlain : (v > p.maxPlain ? p.maxPlain : v);
}

// in-circuit resistance of a trimmer and its total (nominal parts)
void trimOhms(int id, double plain, double& r, double& total)
{
    const double pos = clampRange(id, plain) * 0.01;
    switch (id) {
        case kTrimGain:  total = cv::kNzGain;  r = pos * total; break;
        case kTrimNoise: total = cv::kNzTrim;  r = pos * total; break;
        case kTrimBdVol: total = cv::kBdVol;   r = (1.0 - pos) * total; break;
        case kTrimBdLen: total = cv::kBdLen;   r = pos * total; break;
        case kTrimBdPit: total = cv::kBdPit;   r = (1.0 - pos) * total; break;
        case kTrimHhVol: total = cv::kHhVol;   r = (1.0 - pos) * total; break;
        default:         total = cv::kClkTeqk; r = pos * total; break;
    }
}
double trimPlainFromOhms(int id, double r)
{
    double r0, total;
    trimOhms(id, 0.0, r0, total);
    double pos = r / total;
    if (id == kTrimBdVol || id == kTrimBdPit || id == kTrimHhVol) pos = 1.0 - pos;
    return pos * 100.0;
}

double batteryVolts(double plain) { return Supply::batteryTerminal(plain * 0.01, cv::kTextLoadA); }

// ---- writer (fixed buffer, always NUL-terminated) ----
struct Out {
    char* buf; int size; int len = 0;
    Out(char* b, int s) : buf(b), size(s) { if (buf != nullptr && size > 0) buf[0] = '\0'; }
    void add(const char* s)
    {
        if (buf == nullptr || size <= 0 || s == nullptr) return;
        for (; *s != '\0' && len < size - 1; ++s) buf[len++] = *s;
        buf[len] = '\0';
    }
    void num(double v, int decimals, bool forceSign = false)
    {
        if (! (v == v)) { add("0"); return; }
        bool neg = v < 0.0;
        double a = neg ? -v : v;
        double scale = 1.0;
        for (int i = 0; i < decimals; ++i) scale *= 10.0;
        if (a > 9.0e14) a = 9.0e14;
        unsigned long long n = (unsigned long long)std::floor(a * scale + 0.5);
        if (n == 0) neg = false;
        char tmp[40]; int t = 0, produced = 0;
        do {
            tmp[t++] = char('0' + int(n % 10ULL)); n /= 10ULL; ++produced;
            if (produced == decimals && decimals > 0) tmp[t++] = '.';
        } while (n != 0ULL || produced <= decimals);
        char sign[2] = { 0, 0 };
        if (neg) sign[0] = '-'; else if (forceSign) sign[0] = '+';
        add(sign);
        char rev[44]; int k = 0;
        while (t > 0) rev[k++] = tmp[--t];
        rev[k] = '\0';
        add(rev);
    }
    // "5.0k", "250k", "250Ω"; a trimmer's total without decimals: "10k", "500k", "500Ω" (the mockup's rule)
    void ohms(double r, bool total = false)
    {
        if (r >= 1000.0) { num(r / 1000.0, (total || r >= 100000.0) ? 0 : 1); add("k"); }
        else { num(r, 0); add("\xCE\xA9"); }
    }
};

// ---- parsing ----
char lower(char c) { return (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c; }
void normalise(const char* text, char* out, int outSize)
{
    int n = 0;
    if (outSize <= 0) return;
    if (text != nullptr) {
        for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text); *p != 0 && n < outSize - 4; ++p) {
            if (p[0] == 0xE2 && p[1] == 0x88 && p[2] == 0x92) { out[n++] = '-'; p += 2; continue; }        // U+2212
            if (p[0] == 0xE2 && p[1] == 0x88 && p[2] == 0x9E) { out[n++] = 'i'; out[n++] = 'n'; out[n++] = 'f'; p += 2; continue; }
            if (p[0] == 0xCE && p[1] == 0xA9) { out[n++] = 'o'; p += 1; continue; }                     // U+03A9 ohm
            if (p[0] == 0xE2 && p[1] == 0x84 && p[2] == 0xA6) { out[n++] = 'o'; p += 2; continue; }        // U+2126 ohm
            if (*p >= 0x80) continue;
            if (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') continue;
            out[n++] = lower(char(*p));
        }
    }
    out[n] = '\0';
}
bool startsWith(const char* s, const char* p) { return std::strncmp(s, p, std::strlen(p)) == 0; }
bool contains(const char* s, const char* t) { return std::strstr(s, t) != nullptr; }
bool firstNumber(const char* s, double& out, int* end = nullptr)
{
    const int n = int(std::strlen(s));
    for (int i = 0; i < n; ++i) {
        const bool digit = s[i] >= '0' && s[i] <= '9';
        const bool dot = (s[i] == '.' || s[i] == ',') && i + 1 < n && s[i + 1] >= '0' && s[i + 1] <= '9';
        if (! digit && ! dot) continue;
        const bool neg = i > 0 && s[i - 1] == '-';
        double v = 0.0; int k = i;
        while (k < n && s[k] >= '0' && s[k] <= '9') { v = v * 10.0 + double(s[k] - '0'); ++k; }
        if (k < n && (s[k] == '.' || s[k] == ',')) {
            ++k; double place = 0.1;
            while (k < n && s[k] >= '0' && s[k] <= '9') { v += place * double(s[k] - '0'); place *= 0.1; ++k; }
        }
        out = neg ? -v : v;
        if (end != nullptr) *end = k;
        return true;
    }
    return false;
}
bool parseChoice(const char* s, const char* const* names, int count, double& out)
{
    char nm[64];
    for (int i = 0; i < count; ++i) {
        normalise(names[i], nm, 64);
        if (std::strcmp(s, nm) == 0 || (std::strlen(s) >= 2 && startsWith(nm, s))) { out = double(i); return true; }
    }
    double v;
    if (firstNumber(s, v)) { const int i = int(std::floor(v + 0.5)); if (i >= 0 && i < count) { out = double(i); return true; } }
    return false;
}
bool parseOnOff(const char* s, double& out)
{
    if (startsWith(s, "on") || startsWith(s, "true") || startsWith(s, "yes") || startsWith(s, "byp") || startsWith(s, "run") || startsWith(s, "start") || startsWith(s, "held") || startsWith(s, "he")) { out = 1.0; return true; }
    if (startsWith(s, "off") || startsWith(s, "false") || startsWith(s, "no") || startsWith(s, "active") || startsWith(s, "stop")) { out = 0.0; return true; }
    double v;
    if (firstNumber(s, v)) { out = v >= 0.5 ? 1.0 : 0.0; return true; }
    return false;
}

// monotone inversion by bisection of f over plain 0..100
template <class F> double invert(F f, double target, bool increasing)
{
    double lo = 0.0, hi = 100.0;
    for (int i = 0; i < 60; ++i) {
        const double m = 0.5 * (lo + hi);
        const double v = f(m);
        if ((v < target) == increasing) lo = m; else hi = m;
    }
    return 0.5 * (lo + hi);
}

} // namespace

// =====================================================================================================================
double tempoBpmNominal(double tempoPlain, double teqkPlain, double railVolts)
{
    Astable a;
    a.R2 = tempoLawR2(a, tempoPlain, cv::kClkR47 + teqkOhms(teqkPlain), cv::kClkPot);
    const double T = a.period(railVolts);
    return T > 0.0 && T < 1e20 ? 60.0 / (4.0 * T) : 0.0;
}

double volumeGainNominal(double volumePlain)
{
    auto div = [](double a) {
        const double endBot = cv::kPotEnd * (a < 1e-3 ? a * 1e3 : 1.0);
        const double rt = cv::kVolPot * (1.0 - a) + cv::kPotEnd, rb = cv::kVolPot * a + endBot + 1e-3;
        const double rl = rb * cv::kJackLoad / (rb + cv::kJackLoad);
        return rl / (rt + rl);
    };
    return div(taperA(volumePlain * 0.01)) / div(1.0);
}

const ParamInfo& paramInfo(int id)
{
    static const ParamInfo kNone = { "", "", 0.0, 1.0, 0.0, 0 };
    return validId(id) ? kInfo[id] : kNone;
}

double normalizedToPlain(int id, double n)
{
    if (! validId(id)) return 0.0;
    const ParamInfo& p = kInfo[id];
    if (! (n == n)) return p.defaultPlain;
    n = n < 0.0 ? 0.0 : (n > 1.0 ? 1.0 : n);
    if (p.numSteps > 1) return p.minPlain + std::floor(n * double(p.numSteps - 1) + 0.5) * (p.maxPlain - p.minPlain) / double(p.numSteps - 1);
    return p.minPlain + n * (p.maxPlain - p.minPlain);
}

double plainToNormalized(int id, double plain)
{
    if (! validId(id)) return 0.0;
    const ParamInfo& p = kInfo[id];
    plain = clampRange(id, plain);
    if (p.numSteps > 1) plain = p.minPlain + std::floor((plain - p.minPlain) / (p.maxPlain - p.minPlain) * double(p.numSteps - 1) + 0.5) * (p.maxPlain - p.minPlain) / double(p.numSteps - 1);
    return (plain - p.minPlain) / (p.maxPlain - p.minPlain);
}

int plainToText(int id, double plain, char* buf, int bufSize)
{
    Out o(buf, bufSize);
    if (! validId(id)) return o.len;
    plain = clampRange(id, plain);
    const int idx = int(std::floor(plain + 0.5));
    switch (id) {
        case kRhythm: o.add(kRhythmText[idx]); break;
        case kBank: o.add(kBankText[idx]); break;
        case kRun: o.add(kRunText[idx]); break;
        case kClock: o.add(kClockText[idx]); break;
        case kTempo: o.num(tempoBpmNominal(plain, kInfo[kTrimTeqk].defaultPlain, cv::kRailNominal), 1); o.add(" BPM"); break;
        case kVolume: {
            const double g = volumeGainNominal(plain);
            if (g < 1e-6) o.add("-inf dB");
            else { o.num(20.0 * std::log10(g), 1); o.add(" dB"); }
            break;
        }
        case kSolo: o.add(kSoloText[idx]); break;
        case kSoloRate: o.add(kSoloRateText[idx]); break;
        case kSupply: o.add(kSupplyText[idx]); break;
        case kBattery: o.num(batteryVolts(plain), 2); o.add(" V"); break;
        case kDirectMode: o.add(kDirectText[idx]); break;
        case kVelocity: o.add(kVelText[idx]); break;
        case kOsPlay: case kOsRender: o.add(kOsText[idx]); break;
        case kBypass: o.add(kOnOff[idx]); break;
        default:
            if (isTrim(id)) { double r, total; trimOhms(id, plain, r, total); o.ohms(r); o.add(" / "); o.ohms(total, true); }
            break;
    }
    return o.len;
}

bool textToPlain(int id, const char* text, double& plainOut)
{
    if (! validId(id) || text == nullptr) return false;
    char s[96];
    normalise(text, s, 96);
    if (s[0] == '\0') return false;
    double v = 0.0;
    switch (id) {
        case kRhythm: {
            const char* names[6] = { "swingtrot", "downbeat", "jazzrock", "rockbeat", "fourbeat", "slowballad" };
            for (int i = 0; i < 6; ++i) if (contains(s, names[i])) { plainOut = double(i); return true; }
            if (s[0] >= 'a' && s[0] <= 'f' && (s[1] == '\0' || s[1] < 'a' || s[1] > 'z')) { plainOut = double(s[0] - 'a'); return true; }
            if (firstNumber(s, v)) { const int i = int(std::floor(v + 0.5)); if (i >= 1 && i <= 6) { plainOut = double(i - 1); return true; } }
            return false;
        }
        case kBank: return parseChoice(s, kBankText, 2, plainOut);
        case kRun: return parseOnOff(s, plainOut);
        case kClock:
            if (contains(s, "sync") || contains(s, "host")) { plainOut = 0.0; return true; }
            if (contains(s, "free")) { plainOut = 1.0; return true; }
            return parseChoice(s, kClockText, 2, plainOut);
        case kTempo: {
            if (! firstNumber(s, v)) return false;
            if (contains(s, "%")) { plainOut = clampRange(id, v); return true; }
            const double teqk = kInfo[kTrimTeqk].defaultPlain;
            plainOut = invert([&](double p) { return tempoBpmNominal(p, teqk, cv::kRailNominal); }, v, true);
            return true;
        }
        case kVolume: {
            if (contains(s, "inf") || contains(s, "off")) { plainOut = 0.0; return true; }
            if (contains(s, "max")) { plainOut = 100.0; return true; }
            if (! firstNumber(s, v)) return false;
            if (contains(s, "%")) { plainOut = clampRange(id, v); return true; }
            if (v > 0.0) v = 0.0;
            plainOut = invert([](double p) { const double g = volumeGainNominal(p); return g > 1e-9 ? 20.0 * std::log10(g) : -200.0; }, v, true);
            return true;
        }
        case kSolo: return parseOnOff(s, plainOut);
        case kSoloRate:
            if (contains(s, "16") || contains(s, "six")) { plainOut = 2.0; return true; }
            if (contains(s, "8") || contains(s, "eig")) { plainOut = 1.0; return true; }
            if (contains(s, "4") || contains(s, "qua")) { plainOut = 0.0; return true; }
            return parseChoice(s, kSoloRateText, 3, plainOut);
        case kSupply:
            if (contains(s, "adap") || contains(s, "9v")) { plainOut = 0.0; return true; }
            if (contains(s, "bat")) { plainOut = 1.0; return true; }
            return parseChoice(s, kSupplyText, 2, plainOut);
        case kBattery: {
            if (! firstNumber(s, v)) return false;
            if (contains(s, "%")) { plainOut = clampRange(id, v); return true; }
            plainOut = invert([](double p) { return batteryVolts(p); }, v, true);
            return true;
        }
        case kDirectMode:
            if (contains(s, "clean")) { plainOut = 0.0; return true; }
            if (contains(s, "via") || contains(s, "stage")) { plainOut = 1.0; return true; }
            return parseChoice(s, kDirectText, 2, plainOut);
        case kVelocity:
            if (contains(s, "fix") || contains(s, "orig")) { plainOut = 0.0; return true; }
            if (contains(s, "vel")) { plainOut = 1.0; return true; }
            return parseChoice(s, kVelText, 2, plainOut);
        case kOsPlay: case kOsRender: {
            if (! firstNumber(s, v)) return false;
            const int f = int(std::floor(v + 0.5));
            const int idx = f >= 8 ? 3 : (f >= 4 ? 2 : (f >= 2 ? 1 : 0));
            plainOut = clampRange(id, double(idx));
            return true;
        }
        case kBypass: return parseOnOff(s, plainOut);
        default: break;
    }
    if (isTrim(id)) {
        int end = 0;
        if (! firstNumber(s, v, &end)) return false;
        if (contains(s, "%")) { plainOut = clampRange(id, v); return true; }
        double mult = 1.0;
        if (s[end] == 'k') mult = 1000.0;
        else if (s[end] == 'm' && s[end + 1] != 'e') mult = 1.0e6;
        plainOut = clampRange(id, trimPlainFromOhms(id, v * mult));
        return true;
    }
    return false;
}

} // namespace rm

// =====================================================================================================================
// Voices, rhythm names, the six ROM rhythms and the SOLO fill (kept in this file: the shell's table tests link only
// RmParams.cpp, as with the stub).
// SOURCE: the ROCKMATE faceplate staves, transcribed by the lead (research/PANEL_TRANSCRIPTION.md, grade PANEL-READ).
// Staff positions -> voices: above the staff = HH, 3rd space = SD, 2nd space = TOM, bottom space = BD (standard drum
// notation; the instrument per position is INFERRED). Steps below are 1-indexed as on the panel; bit (step - 1).
// The data is in ONE table (kRom) so it can be corrected in one place.
// Accents (">") printed on the staves fall exactly on the backbeat voice's hits. They are kept in kAccent for the
// editor (display only) and are NOT applied: no evidence of an accent circuit (lead decision, rev 2). Pattern::level
// stays 0 (matrix default strength) for every ROM step.
namespace rm {

namespace {

const VoiceInfo kVoices[4] = {
    { "BD",  "BASS",   "BD",  36, false },
    { "SD",  "SNARE",  "SD",  38, false },
    { "HH",  "HI-HAT", "HH",  42, false },
    { "TOM", "TOM",    "TOM", 41, true },    // staff position S3 (PANEL-READ); identity INFERRED; circuit = H-LC hypothesis
};
const VoiceInfo kNoVoice = { "", "", "", 0, false };

const char* const kNames[kNumRhythms] = { "SWING TROT", "DOWN BEAT", "JAZZ ROCK", "ROCK BEAT", "FOUR BEAT", "SLOW BALLAD" };

constexpr std::uint32_t bits(std::initializer_list<int> steps1)
{
    std::uint32_t b = 0;
    for (int s : steps1) b |= (1u << (s - 1));
    return b;
}

struct RomRow { std::uint8_t length, stepsPerBeat; std::uint32_t bd, sd, hh, tom, accent; };

// ---- THE TABLE (PANEL-READ, rev 2) ---------------------------------------------------------------------------------
//                       len spb  BD                          SD             HH                                        TOM                 accents (display only)
const RomRow kRom[kNumRhythms] = {
    /* A SWING TROT  */ { 16, 4, bits({ 1, 5, 9, 13 }),     bits({ 5, 13 }), 0u,                                     0u,                 bits({ 5, 13 }) },
    /* B DOWN BEAT   */ { 16, 4, bits({ 1, 7, 9, 15 }),     0u,              bits({ 1, 3, 5, 7, 9, 11, 13, 15 }),    bits({ 5, 13 }),    bits({ 5, 13 }) },
    /* C JAZZ ROCK   */ { 16, 4, bits({ 1, 7, 9, 15 }),     0u,              bits({ 1, 3, 5, 7, 9, 11, 13, 15 }),    bits({ 5, 11 }),    bits({ 5, 11 }) },
    /* D ROCK BEAT   */ { 16, 4, bits({ 1, 7, 9, 15 }),     0u,              bits({ 1, 3, 5, 7, 9, 11, 13, 15 }),    bits({ 5, 7, 13 }), bits({ 5, 7, 13 }) },
    /* E FOUR BEAT   */ { 16, 4, bits({ 1, 5, 9, 13 }),     0u,              bits({ 1, 3, 5, 7, 9, 11, 13, 15 }),    bits({ 1, 5, 9, 13 }), bits({ 1, 5, 9, 13 }) },
    /* F SLOW BALLAD */ { 12, 3, bits({ 1, 6, 7, 12 }),     0u,              bits({ 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 }), bits({ 4, 10 }), bits({ 4, 10 }) },
};

struct Tables {
    Pattern rom[kNumRhythms];
    Pattern fill;
    Tables()
    {
        for (int r = 0; r < kNumRhythms; ++r) {
            Pattern& p = rom[r];
            p.length = kRom[r].length;
            p.stepsPerBeat = kRom[r].stepsPerBeat;
            p.hits[0] = kRom[r].bd; p.hits[1] = kRom[r].sd; p.hits[2] = kRom[r].hh; p.hits[3] = kRom[r].tom;
        }
        // SOLO (rev 2, PANEL-READ): SD + BD on every clock while held; HH and TOM of the pattern continue.
        fill.length = 16; fill.stepsPerBeat = 4;
        fill.hits[0] = 0xFFFFFFFFu; fill.hits[1] = 0xFFFFFFFFu;
    }
};
const Tables& tables() { static const Tables t; return t; }

} // namespace

int numVoices() { return 4; }
const VoiceInfo& voiceInfo(int v) { return (v >= 0 && v < 4) ? kVoices[v] : kNoVoice; }
const char* rhythmName(int r) { return (r >= 0 && r < kNumRhythms) ? kNames[r] : ""; }
const Pattern& romPattern(int r) { return tables().rom[(r >= 0 && r < kNumRhythms) ? r : 0]; }
const Pattern& fillPattern() { return tables().fill; }
bool romPatternsAreProvisional() { return false; }

// Display-only accent marks of the printed staves (bit = step); not part of the contract.
std::uint32_t romAccentMask(int r) { return (r >= 0 && r < kNumRhythms) ? kRom[r].accent : 0u; }

} // namespace rm
