// ROCK-MATE — the shell's core tests (no JUCE, no audio): the parameter view of the engine's table, patterns and the
// matrix edit rule, the MIDI map, note names, the session and preset text, the preset menu and navigation, the STOCK
// presets and the DRAG MIDI file. Exit status 0 only if every check passed; the last line is the summary.
#include "ParamSpec.h"
#include "Patterns.h"
#include "MidiMap.h"
#include "StateCodec.h"
#include "PresetModel.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>

using namespace rm;
using namespace rm::shell;

static int g_checks = 0, g_fails = 0;
#define CHECK(cond, ...) do { ++g_checks; if (! (cond)) { ++g_fails; std::printf("FAIL %s:%d  %s  ", __FILE__, __LINE__, #cond); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static std::set<int> stepsOf(const Pattern& p, int v)
{
    std::set<int> s;
    for (int i = 0; i < p.length; ++i) if (hasHit(p, v, i)) s.insert(i + 1);
    return s;
}

static void testParams()
{
    std::set<std::string> ids;
    for (int id = 0; id < kNumParams; ++id) {
        const ParamInfo& p = paramInfo(id);
        CHECK(p.id != nullptr && std::strlen(p.id) > 0, "param %d has an id", id);
        CHECK(ids.insert(p.id).second, "param id %s is unique", p.id);
        CHECK(std::string(key(id)) == p.id, "key(%d)", id);
        CHECK(p.minPlain < p.maxPlain, "%s range", p.id);
        CHECK(p.defaultPlain >= p.minPlain && p.defaultPlain <= p.maxPlain, "%s default in range", p.id);
        // norm <-> plain round trips at the default and at the ends
        for (double pl : { p.minPlain, p.defaultPlain, p.maxPlain }) {
            const double n = plainToNorm(id, pl);
            CHECK(n >= 0.0 && n <= 1.0, "%s norm in 0..1", p.id);
            CHECK(std::fabs(normToPlain(id, n) - clampPlain(id, pl)) < 1e-9, "%s plain->norm->plain at %g", p.id, pl);
        }
        // the text of every value parses back to the same value (typed entry == host text)
        const int probes = isDiscrete(id) ? numSteps(id) : 11;
        for (int k = 0; k < probes; ++k) {
            const double pl = isDiscrete(id) ? p.minPlain + k : p.minPlain + (p.maxPlain - p.minPlain) * k / 10.0;
            const std::string t = plainText(id, pl);
            CHECK(! t.empty(), "%s text at %g", p.id, pl);
            double back = -1;
            const bool ok = parseText(id, t, back);
            CHECK(ok, "%s parses its own text '%s'", p.id, t.c_str());
            if (ok) CHECK(plainText(id, back) == t, "%s text round trip '%s' -> '%s'", p.id, t.c_str(), plainText(id, back).c_str());
        }
        // snapping
        if (isDiscrete(id)) {
            const float s = snapNorm(id, 0.37f);
            CHECK(std::fabs(double(s) - plainToNorm(id, normToPlain(id, s))) < 1e-7, "%s snapped norm is on a step", p.id);
        }
        CHECK(snapNorm(id, std::nanf("")) == float(defaultNorm(id)), "%s NaN -> default", p.id);
        // wheel steps stay in range and move
        const double up = stepPlain(id, p.minPlain, +1, false);
        CHECK(up > p.minPlain && up <= p.maxPlain, "%s wheel up from min", p.id);
        CHECK(stepPlain(id, p.maxPlain, +1, false) == p.maxPlain, "%s wheel stops at max", p.id);
    }
    CHECK(kNumParams == 22, "contract rev 3 has 22 parameters (got %d)", kNumParams);
    // master OS02: both quality selections start at the lowest setting; bypass off; SOLO off; SIXTEENTH
    CHECK(defaultPlain(kOsPlay) == 0.0 && defaultPlain(kOsRender) == 0.0, "OS defaults 1x / 1x");
    CHECK(plainText(kOsPlay, 0) == "1x" && plainText(kOsRender, 0) == "1x", "OS text 1x");
    CHECK(defaultPlain(kBypass) == 0.0 && defaultPlain(kSolo) == 0.0 && defaultPlain(kSoloRate) == 2.0, "bypass, solo, solo rate defaults");
    CHECK(defaultPlain(kRhythm) == 3.0 && defaultPlain(kBank) == 0.0 && defaultPlain(kRun) == 1.0, "D ROM RUN defaults");
    // rev 3: TEMPO 0 = SLOW, 100 = QUICK; VOLUME 0 = OFF
    double lo = 0, hi = 0;
    CHECK(std::sscanf(plainText(kTempo, 0).c_str(), "%lf", &lo) == 1 && std::sscanf(plainText(kTempo, 100).c_str(), "%lf", &hi) == 1 && hi > lo,
          "TEMPO rises clockwise (%s .. %s)", plainText(kTempo, 0).c_str(), plainText(kTempo, 100).c_str());
    CHECK(plainText(kVolume, 0).find("inf") != std::string::npos, "VOLUME 0 = OFF (%s)", plainText(kVolume, 0).c_str());
    CHECK(plainText(kVolume, 100) == "0.0 dB", "VOLUME 100 = 0 dB (%s)", plainText(kVolume, 100).c_str());
    // which parameters sessions and presets hold
    CHECK(! isSessionParam(kSolo) && isSessionParam(kBypass) && isSessionParam(kOsRender), "session parameters");
    CHECK(! isPresetParam(kRun) && ! isPresetParam(kClock) && ! isPresetParam(kSolo) && ! isPresetParam(kOsPlay)
          && ! isPresetParam(kOsRender) && ! isPresetParam(kBypass) && isPresetParam(kTempo) && isPresetParam(kSoloRate), "preset parameters");
}

static void testVoicesAndPatterns()
{
    CHECK(numVoices() == 4, "four voices");
    const char* ids[] = { "BD", "SD", "HH", "TOM" };
    const int notes[] = { 36, 38, 42, 41 };
    for (int v = 0; v < 4; ++v) {
        CHECK(std::string(voiceInfo(v).id) == ids[v], "voice %d id %s", v, voiceInfo(v).id);
        CHECK(voiceInfo(v).defaultMidiNote == notes[v], "voice %d default note", v);
    }
    CHECK(voiceInfo(3).assumedIdentity && ! voiceInfo(0).assumedIdentity, "TOM's identity is marked assumed");
    CHECK(! romPatternsAreProvisional(), "rev 2+: ROM patterns are panel-read");
    // the panel-read table (research/PANEL_TRANSCRIPTION.md)
    CHECK(stepsOf(romPattern(3), 0) == std::set<int>({ 1, 7, 9, 15 }), "D BD");
    CHECK(stepsOf(romPattern(3), 3) == std::set<int>({ 5, 7, 13 }), "D TOM");
    CHECK(stepsOf(romPattern(0), 1) == std::set<int>({ 5, 13 }), "A SD");
    CHECK(romPattern(5).length == 12 && romPattern(5).stepsPerBeat == 3, "F is 12 steps, 3 per beat");
    CHECK(stepsOf(romPattern(5), 0) == std::set<int>({ 1, 6, 7, 12 }), "F BD");
    CHECK(stepsOf(fillPattern(), 0).size() == 16 && stepsOf(fillPattern(), 1).size() == 16 && stepsOf(fillPattern(), 2).empty(), "fill = SD + BD");

    UserBank u = romCopies();
    for (int r = 0; r < kNumRhythms; ++r) CHECK(! isEdited(u, r), "USER %c starts as a copy of ROM", 'A' + r);
    // ROM bank, USER D still a ROM copy: copy, toggle, switch to USER
    MatrixClick c = applyMatrixClick(u, 0, 3, false, 0, 1);
    CHECK(c == MatrixClick::copiedFromRom && switchesToUser(c) && changesPattern(c), "an unedited ROM click copies and switches");
    CHECK(hasHit(u[3], 0, 1) && isEdited(u, 3), "the toggled cell is in USER D");
    // USER bank: the cell toggles, the bank stays
    c = applyMatrixClick(u, 1, 3, false, 2, 0);
    CHECK(c == MatrixClick::editedUser && ! switchesToUser(c), "a USER click edits USER D");
    const Pattern edited = u[3];
    // ROM bank while USER D holds edits: NOT applied; show USER instead (lead decision)
    c = applyMatrixClick(u, 0, 3, false, 0, 5);
    CHECK(c == MatrixClick::showUserEdits && switchesToUser(c) && ! changesPattern(c), "a ROM click with USER edits shows USER");
    CHECK(samePattern(u[3], edited), "the artist's USER D is untouched");
    // toggling back to the ROM state makes USER D a plain copy again: a ROM click then copies
    applyMatrixClick(u, 1, 3, false, 2, 0);
    applyMatrixClick(u, 1, 3, false, 0, 1);
    CHECK(! isEdited(u, 3), "USER D equals ROM again");
    CHECK(applyMatrixClick(u, 0, 3, false, 0, 1) == MatrixClick::copiedFromRom, "then a ROM click copies again");
    // SOLO held: no edit
    Pattern before = u[3];
    CHECK(applyMatrixClick(u, 1, 3, true, 0, 4) == MatrixClick::none && samePattern(before, u[3]), "no edit while SOLO is held");
    // F: 12 columns, step 13 does not exist
    CHECK(applyMatrixClick(u, 1, 5, false, 0, 12) == MatrixClick::none, "no column 13 on F");
    CHECK(applyMatrixClick(u, 0, 5, false, 0, 12) == MatrixClick::none, "no column 13 on ROM F either");
    CHECK(metaText(romPattern(5), false) == "12/8 \xC2\xB7 12 steps", "F meta");
    CHECK(metaText(romPattern(3), false) == "4/4 \xC2\xB7 16 steps", "D meta");
    Pattern bad; bad.length = 40; bad.stepsPerBeat = 0; bad.hits[0] = 0xFFFFFFFFu;
    const Pattern s = sanitized(bad);
    CHECK(s.length == kMaxSteps && s.stepsPerBeat == 1, "sanitized ranges");
}

static void testMidi()
{
    MidiMap m;
    CHECK(m.voiceNote[0] == 36 && m.voiceNote[1] == 38 && m.voiceNote[2] == 42 && m.voiceNote[3] == 41, "default map");
    CHECK(classifyNote(m, 36).role == NoteRole::voices && classifyNote(m, 36).voiceMask == 1u, "C1 strikes BD");
    for (int r = 0; r < 6; ++r) CHECK(classifyNote(m, 24 + r).role == NoteRole::rhythm && classifyNote(m, 24 + r).rhythm == r, "note %d selects %c", 24 + r, 'A' + r);
    CHECK(classifyNote(m, 30).role == NoteRole::solo, "F#0 = SOLO");
    CHECK(classifyNote(m, 31).role == NoteRole::startStop, "G0 = START/STOP");
    CHECK(classifyNote(m, 60).role == NoteRole::none, "C3 does nothing");
    m.voiceNote[3] = 30;
    CHECK(classifyNote(m, 30).role == NoteRole::voices && classifyNote(m, 30).voiceMask == 8u, "a voice learned onto 30 wins over SOLO");
    m.voiceNote[2] = 36;
    CHECK(classifyNote(m, 36).voiceMask == 5u, "two voices on one note: both strike");
    CHECK(noteName(36) == "C1" && noteName(24) == "C0" && noteName(42) == "F#1" && noteName(41) == "F1" && noteName(60) == "C3" && noteName(0) == "C-2",
          "note names (60 = C3)");
}

static void testSession()
{
    SessionState a;
    for (int id = 0; id < kNumParams; ++id) a.norm[id] = snapNorm(id, float(0.13 + 0.037 * id));
    applyMatrixClick(a.user, 0, 5, false, 3, 2);
    a.user[1].level[0][6] = 90;
    a.midi.voiceNote[2] = 44;
    a.seed = 1234;
    a.view = View::inside;
    a.uiScale = 120;
    a.preset = { PresetKind::user, "My = Groove" };
    a.presetValues.norm[kTempo] = 0.25f;
    const std::string t = encodeSession(a);
    CHECK(t.rfind("ROCKMATESTATE 1\n", 0) == 0, "header");
    SessionState b;
    CHECK(decodeSession(t, b), "decodes");
    for (int id = 0; id < kNumParams; ++id)
        if (isSessionParam(id)) CHECK(a.norm[id] == b.norm[id], "param %s recalled exactly", key(id));
    CHECK(b.norm[kSolo] == float(defaultNorm(kSolo)), "SOLO is never recalled held");
    for (int r = 0; r < kNumRhythms; ++r) CHECK(samePattern(a.user[size_t(r)], b.user[size_t(r)]), "USER %c recalled", 'A' + r);
    CHECK(b.user[1].level[0][6] == 90, "levels recalled");
    CHECK(a.midi == b.midi, "MIDI map recalled");
    CHECK(b.hasSeed && b.seed == 1234, "seed recalled");
    CHECK(b.hasView && b.view == View::inside, "view recalled");
    CHECK(b.hasUiScale && b.uiScale == 120, "scale recalled");
    CHECK(b.preset == a.preset, "preset ref recalled (name with '=')");
    CHECK(b.presetValues.norm[kTempo] == 0.25f, "preset values recalled");
    CHECK(encodeSession(b) == t, "save -> load -> save is identical");

    SessionState c;
    CHECK(! decodeSession("JIVASTATE 1\nparam.tempo=3f000000\n", c), "a foreign state is refused");
    CHECK(! decodeSession("", c), "empty refused");
    SessionState d;
    CHECK(decodeSession("ROCKMATESTATE 7\nparam.tempo=zzzz\nnonsense\nparam.volume=3f000000\nui.scale=999\nunknown.key=1\nuser.D.BD=00000001\n", d),
          "a later version with damaged lines still loads");
    CHECK(d.norm[kTempo] == float(defaultNorm(kTempo)), "damaged value keeps the default");
    CHECK(d.norm[kVolume] == 0.5f, "good value read");
    CHECK(! d.hasUiScale, "out-of-range scale ignored");
    CHECK(stepsOf(d.user[3], 0) == std::set<int>({ 1 }), "partial pattern keys");
}

static void testPresets()
{
    PresetValues v = stockPresetValues(1);
    v.hasPatterns = true;
    v.patterns = romCopies();
    setHit(v.patterns[0], 3, 3, true);
    v.hasSeed = true;
    v.seed = 77;
    std::string name;
    PresetValues w;
    CHECK(decodePreset(encodePreset("Tired =", v), name, w), "preset decodes");
    CHECK(name == "Tired =" && w.paramsEqual(v) && w.hasPatterns && samePattern(w.patterns[0], v.patterns[0]) && w.hasSeed && w.seed == 77, "preset round trip");
    PresetValues x;
    CHECK(decodePreset(encodePreset("S", stockPresetValues(0)), name, x) && ! x.hasPatterns && ! x.hasSeed, "a stock preset carries no patterns and no seed");

    const auto empty = buildPresetMenu({});
    CHECK(empty.size() == size_t(4 + numStockPresets()), "menu rows with no user presets");
    CHECK(empty[0].type == MenuRow::Type::item && empty[0].ref.kind == PresetKind::factoryDefault, "Default first");
    CHECK(empty[1].type == MenuRow::Type::heading && empty[1].label == "USER", "USER heading");
    CHECK(empty[2].type == MenuRow::Type::emptyNote, "empty USER note");
    CHECK(empty[3].type == MenuRow::Type::heading && empty[3].label == "STOCK", "STOCK heading");
    for (size_t i = 4; i < empty.size(); ++i) CHECK(empty[i].ref.kind == PresetKind::stock && empty[i].label != "Default", "STOCK rows, no Default");
    const auto users = sortUserNames({ "beta", "Alpha", "Fresh Battery", "gamma" });
    CHECK(users[0] == "Alpha" && users[1] == "beta" && users[2] == "Fresh Battery", "user names A-Z ignoring case");
    const auto order = navigationOrder(users);
    CHECK(order.size() == size_t(1 + 4 + numStockPresets()), "navigation order size");
    CHECK(order[1].kind == PresetKind::user && order[1].name == "Alpha", "USER after Default");
    CHECK(order[5].kind == PresetKind::stock, "STOCK after USER");
    int sameName = 0;
    for (const auto& r : order) if (r.name == "Fresh Battery") ++sameName;
    CHECK(sameName == 2, "a user preset named like a stock one stays separate");
    CHECK(stepPreset(order, order.back(), +1) == order.front(), "next wraps to Default");
    CHECK(stepPreset(order, order.front(), -1) == order.back(), "previous wraps to the last STOCK");
    CHECK(stepPreset(order, { PresetKind::user, "gone" }, +1) == order.front(), "unknown current: next = first");
    CHECK(numStockPresets() >= 4 && numStockPresets() <= 6, "4-6 stock presets");
    std::set<std::string> distinct;
    for (int i = 0; i < numStockPresets(); ++i) {
        const PresetValues s = stockPresetValues(i);
        std::string sig;
        for (int id = 0; id < kNumParams; ++id) if (isPresetParam(id)) sig += floatToBits(s.norm[id]);
        CHECK(distinct.insert(sig).second, "stock preset %d differs from the others", i);
        CHECK(findStockPreset(stockPreset(i).name) == i, "find stock %d", i);
    }
    CHECK(trimName("  a\tb  ") == "a b", "trim");
    CHECK(presetFileStem("a/b:c") == "a_b_c" && presetFileStem(".x")[0] == '_', "file stem");
}

// a minimal SMF reader: note-ons per note, end tick, time signature
struct Smf { bool ok = false; std::map<int, std::set<int>> on; int endTick = 0, tsNum = 0, tsDenPow = 0, tpq = 0; };
static Smf readSmf(const std::vector<std::uint8_t>& f)
{
    Smf s;
    if (f.size() < 22 || std::memcmp(f.data(), "MThd", 4) != 0 || std::memcmp(f.data() + 14, "MTrk", 4) != 0) return s;
    s.tpq = (f[12] << 8) | f[13];
    const size_t len = (size_t(f[18]) << 24) | (size_t(f[19]) << 16) | (size_t(f[20]) << 8) | f[21];
    if (22 + len != f.size()) return s;
    size_t i = 22;
    int tick = 0;
    auto vl = [&]() { int v = 0; while (i < f.size()) { const int b = f[i++]; v = (v << 7) | (b & 0x7F); if (! (b & 0x80)) break; } return v; };
    while (i < f.size()) {
        tick += vl();
        const int st = f[i++];
        if (st == 0xFF) {
            const int type = f[i++];
            const int n = vl();
            if (type == 0x58) { s.tsNum = f[i]; s.tsDenPow = f[i + 1]; }
            if (type == 0x2F) { s.endTick = tick; s.ok = true; break; }
            i += size_t(n);
        } else if ((st & 0xF0) == 0x90) { s.on[f[i]].insert(tick); i += 2; }
        else if ((st & 0xF0) == 0x80) { i += 2; }
        else return s;
    }
    return s;
}

static void testMidiClip()
{
    const int notes[] = { 36, 38, 42, 41 };
    const Smf d = readSmf(midiClip(romPattern(3), notes, 4, 120.0, "ROCK-MATE D ROCK BEAT"));
    CHECK(d.ok && d.tpq == 96, "D clip parses");
    CHECK(d.endTick == 384, "D clip is one 4/4 bar (%d ticks)", d.endTick);
    CHECK(d.on.at(36) == std::set<int>({ 0, 144, 192, 336 }), "D clip BD on steps 1 7 9 15");
    CHECK(d.on.at(41).size() == 3 && d.on.at(42).size() == 8 && d.on.count(38) == 0, "D clip TOM, HH, no SD");
    CHECK(d.tsNum == 4 && d.tsDenPow == 2, "4/4");
    const Smf f = readSmf(midiClip(romPattern(5), notes, 4, 90.0, "F"));
    CHECK(f.ok && f.endTick == 384 && f.tsNum == 12 && f.tsDenPow == 3, "F clip: 12/8, one bar of 12 triplet 8ths");
    CHECK(f.on.at(36) == std::set<int>({ 0, 160, 192, 352 }), "F clip BD on steps 1 6 7 12");
}

int main()
{
    testParams();
    testVoicesAndPatterns();
    testMidi();
    testSession();
    testPresets();
    testMidiClip();
    std::printf("rm_shell_tests: %d checks, %d failed%s\n", g_checks, g_fails, g_fails == 0 ? " (PASS)" : " (FAIL)");
    return g_fails == 0 ? 0 : 1;
}
