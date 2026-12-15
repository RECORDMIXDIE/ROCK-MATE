// ROCK-MATE plugin shell — see Patterns.h.
#include "Patterns.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace rm {
namespace shell {

namespace {
std::uint32_t lengthMask(int length)
{
    return length >= 32 ? 0xFFFFFFFFu : ((1u << length) - 1u);
}
} // namespace

Pattern sanitized(const Pattern& in)
{
    Pattern p = in;
    if (p.length < 1) p.length = 1;
    if (p.length > kMaxSteps) p.length = kMaxSteps;
    if (p.stepsPerBeat < 1) p.stepsPerBeat = 1;
    if (p.stepsPerBeat > 8) p.stepsPerBeat = 8;
    const std::uint32_t m = lengthMask(p.length);
    for (int v = 0; v < kMaxVoices; ++v) {
        p.hits[v] = v < numVoices() ? (p.hits[v] & m) : 0u;
        for (int s = 0; s < kMaxSteps; ++s)
            if (v >= numVoices() || s >= p.length) p.level[v][s] = 0;
    }
    return p;
}

bool samePattern(const Pattern& a0, const Pattern& b0)
{
    const Pattern a = sanitized(a0), b = sanitized(b0);
    if (a.length != b.length || a.stepsPerBeat != b.stepsPerBeat) return false;
    for (int v = 0; v < kMaxVoices; ++v) {
        if (a.hits[v] != b.hits[v]) return false;
        if (std::memcmp(a.level[v], b.level[v], sizeof(a.level[v])) != 0) return false;
    }
    return true;
}

UserBank romCopies()
{
    UserBank u;
    for (int r = 0; r < kNumRhythms; ++r) u[size_t(r)] = sanitized(romPattern(r));
    return u;
}

bool isEdited(const UserBank& user, int rhythm)
{
    if (rhythm < 0 || rhythm >= kNumRhythms) return false;
    return ! samePattern(user[size_t(rhythm)], romPattern(rhythm));
}

bool hasHit(const Pattern& p, int voice, int step)
{
    if (voice < 0 || voice >= kMaxVoices || step < 0 || step >= p.length || step >= kMaxSteps) return false;
    return ((p.hits[voice] >> step) & 1u) != 0u;
}

void setHit(Pattern& p, int voice, int step, bool on)
{
    if (voice < 0 || voice >= kMaxVoices || step < 0 || step >= p.length || step >= kMaxSteps) return;
    if (on) p.hits[voice] |= (1u << step);
    else { p.hits[voice] &= ~(1u << step); p.level[voice][step] = 0; }
}

void toggleHit(Pattern& p, int voice, int step) { setHit(p, voice, step, ! hasHit(p, voice, step)); }

MatrixClick applyMatrixClick(UserBank& user, int bank, int rhythm, bool soloHeld, int voice, int step)
{
    if (soloHeld || rhythm < 0 || rhythm >= kNumRhythms || voice < 0 || voice >= numVoices()) return MatrixClick::none;
    Pattern& target = user[size_t(rhythm)];
    if (bank == 0) {
        if (isEdited(user, rhythm)) return MatrixClick::showUserEdits;     // never overwrite the artist's edits
        const Pattern rom = sanitized(romPattern(rhythm));
        if (step < 0 || step >= rom.length) return MatrixClick::none;
        target = rom;
        toggleHit(target, voice, step);
        return MatrixClick::copiedFromRom;
    }
    if (step < 0 || step >= target.length) return MatrixClick::none;
    toggleHit(target, voice, step);
    return MatrixClick::editedUser;
}

const Pattern& patternInForce(const UserBank& user, int bank, int rhythm, bool solo)
{
    if (solo) return fillPattern();
    const int r = std::clamp(rhythm, 0, kNumRhythms - 1);
    return bank == 1 ? user[size_t(r)] : romPattern(r);
}

void timeSignature(const Pattern& p, int& top, int& bottom)
{
    if (p.stepsPerBeat == 3 && p.length == 12) { top = 12; bottom = 8; return; }
    if (p.stepsPerBeat == 4 && p.length == 16) { top = 4; bottom = 4; return; }
    const int beats = std::max(1, (p.length + p.stepsPerBeat - 1) / std::max<int>(1, p.stepsPerBeat));
    top = beats; bottom = 4;
}

std::string metaText(const Pattern& p, bool solo)
{
    if (solo) return "held \xC2\xB7 16ths";
    int top = 4, bottom = 4;
    timeSignature(p, top, bottom);
    return std::to_string(top) + "/" + std::to_string(bottom) + " \xC2\xB7 " + std::to_string(int(p.length)) + " steps";
}

std::string noteName(int note)
{
    static const char* const names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    if (note < 0 || note > 127) return "-";
    return std::string(names[note % 12]) + std::to_string(note / 12 - 2);
}

std::vector<std::uint8_t> midiClip(const Pattern& p0, const int* voiceNotes, int nv, double bpm, const std::string& trackName)
{
    const Pattern p = sanitized(p0);
    constexpr int kTpq = 96;
    const int ticksPerStep = kTpq / std::max<int>(1, p.stepsPerBeat);      // 24 for 16ths, 32 for triplet 8ths
    const int gate = std::max(1, ticksPerStep * 3 / 4);
    struct Ev { int tick; int order; std::uint8_t status, d1, d2; };
    std::vector<Ev> evs;
    for (int s = 0; s < p.length; ++s)
        for (int v = 0; v < nv && v < kMaxVoices; ++v) {
            if (! hasHit(p, v, s)) continue;
            const int note = std::clamp(voiceNotes[v], 0, 127);
            const int lvl = p.level[v][s];
            const int vel = lvl == 0 ? 100 : std::clamp(lvl, 1, 127);
            evs.push_back({ s * ticksPerStep, 1, 0x90, std::uint8_t(note), std::uint8_t(vel) });
            evs.push_back({ s * ticksPerStep + gate, 0, 0x80, std::uint8_t(note), 0 });
        }
    std::stable_sort(evs.begin(), evs.end(), [](const Ev& a, const Ev& b) { return a.tick != b.tick ? a.tick < b.tick : a.order < b.order; });

    std::vector<std::uint8_t> trk;
    auto varlen = [&trk](std::uint32_t v) {
        std::uint8_t buf[5]; int n = 0;
        buf[n++] = std::uint8_t(v & 0x7F);
        while ((v >>= 7) != 0) buf[n++] = std::uint8_t(0x80 | (v & 0x7F));
        while (n > 0) trk.push_back(buf[--n]);
    };
    // track name
    varlen(0); trk.push_back(0xFF); trk.push_back(0x03);
    const std::string name = trackName.substr(0, 120);
    varlen(std::uint32_t(name.size()));
    trk.insert(trk.end(), name.begin(), name.end());
    // tempo
    const double b = (std::isfinite(bpm) && bpm > 1.0) ? bpm : 120.0;
    const std::uint32_t usPerQ = std::uint32_t(std::lround(60000000.0 / b));
    varlen(0); trk.push_back(0xFF); trk.push_back(0x51); trk.push_back(0x03);
    trk.push_back(std::uint8_t(usPerQ >> 16)); trk.push_back(std::uint8_t(usPerQ >> 8)); trk.push_back(std::uint8_t(usPerQ));
    // time signature
    int top = 4, bottom = 4;
    timeSignature(p, top, bottom);
    varlen(0); trk.push_back(0xFF); trk.push_back(0x58); trk.push_back(0x04);
    trk.push_back(std::uint8_t(top)); trk.push_back(std::uint8_t(bottom == 8 ? 3 : 2)); trk.push_back(24); trk.push_back(8);
    int last = 0;
    for (const Ev& e : evs) {
        varlen(std::uint32_t(e.tick - last));
        last = e.tick;
        trk.push_back(std::uint8_t(e.status | 9));            // channel 10 (drums)
        trk.push_back(e.d1); trk.push_back(e.d2);
    }
    const int end = p.length * ticksPerStep;                  // exactly one cycle long
    varlen(std::uint32_t(std::max(0, end - last)));
    trk.push_back(0xFF); trk.push_back(0x2F); trk.push_back(0x00);

    std::vector<std::uint8_t> f = { 'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 0, kTpq };
    f.insert(f.end(), { 'M', 'T', 'r', 'k' });
    const std::uint32_t n = std::uint32_t(trk.size());
    f.push_back(std::uint8_t(n >> 24)); f.push_back(std::uint8_t(n >> 16)); f.push_back(std::uint8_t(n >> 8)); f.push_back(std::uint8_t(n));
    f.insert(f.end(), trk.begin(), trk.end());
    return f;
}

} // namespace shell
} // namespace rm
