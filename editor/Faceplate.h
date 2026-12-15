// ROCK-MATE editor — the PANEL view, built on the machine's own faceplate (PANEL V2, approved 15 Dec 2026;
// ux/canvas/project/Faceplate.dc.html). Every element is its own component in the faceplate's inner coordinates:
//   FaceStatic        rules, wordmark, knob titles and scale words, the RHYTHM mane, START/STOP and SOLO captions, the
//                     SOLO line, footer captions, maker line (painted once, cached as an image: master PF03)
//   RhythmSelector    the RHYTHM dial (red pointer, animated), the A-F letter circles on their arc, the thick lines to
//                     the stave boxes; click a letter, click the dial to step, drag, wheel, arrow keys
//   StaveBox x 6      the notation of the pattern in force for each letter; click selects
//   ParamKnob x 2     TEMPO (SLOW..QUICK) and SW-VOL (OFF..MAX)
//   RoundButton x 2   START/STOP (red), SOLO (white; press and hold)
//   SoloRateBox x 3   quarter / 8ths / 16ths of SD + BD: click chooses SOLO RATE
//   MatrixBand        pads + diode matrix (16 or 12 columns) + OUT·MIDI column
//   footer            CLOCK, BANK, DRAG MIDI, the TEMPO readout, INSIDE THE TIN
//   header            RECORDMIXDIE, the preset bar, OS, bypass (Menus.h)
#pragma once
#include "Controls.h"
#include "Menus.h"
#include "Notation.h"
#include <array>
#include <memory>
#include <vector>

namespace rm {
namespace ui {

// Faceplate.dc.html geometry (inner coordinates)
namespace face {
const juce::Point<float> kDial { 328.f, 194.f };
const juce::Point<float> kTempo { 134.f, 200.f };
const juce::Point<float> kVolume { 522.f, 200.f };
const float kBox[6][2] = { { 52, 290 }, { 72, 370 }, { 112, 450 }, { 392, 450 }, { 432, 370 }, { 452, 290 } };
const float kLetter[6][2] = { { -76, 44 }, { -56, 78 }, { -20, 98 }, { 20, 98 }, { 56, 78 }, { 76, 44 } };
inline juce::Point<float> letterCentre(int r) { return { kDial.x + kLetter[r][0], kDial.y + kLetter[r][1] }; }
}

class FaceStatic : public juce::Component
{
public:
    FaceStatic();
    void paint(juce::Graphics& g) override;
};

class RhythmSelector : public Live, private juce::Timer
{
public:
    explicit RhythmSelector(Ctx& c);
    void update(const UiModel& m) override;
    void paint(juce::Graphics& g) override;
    bool hitTest(int x, int y) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override;
    bool keyPressed(const juce::KeyPress& k) override;
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }
    float pointerAngle() const { return shownAngle; }     // degrees, clock (tests)
    static float targetAngle(int rhythm);
private:
    void timerCallback() override;
    void select(int r);
    int letterAt(juce::Point<float> p) const;
    int rhythm = -1;
    float shownAngle = 0.f, fromAngle = 0.f, toAngle = 0.f;
    double animStart = 0.0;
    bool dragging = false;
    float dragY = 0.f;
    int dragStartRhythm = 0;
    SpriteCache sprites { 2 };         // everything but the pointer, per selection: the pointer's animation copies it
};

class StaveBox : public Live
{
public:
    StaveBox(Ctx& c, int rhythmIndex);
    void update(const UiModel& m) override;
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
private:
    const int r;
    Pattern pattern;
    bool selected = false, live = false, accents = true, valid = false;
    int step = -1;
    SpriteCache sprites { 20 };        // one image per (pattern, selection, step): a playing box is copied, not drawn
};

class RoundButton : public Live
{
public:
    enum class Kind { startStop, solo };
    RoundButton(Ctx& c, Kind k);
    void update(const UiModel& m) override;
    void paint(juce::Graphics& g) override;
    bool hitTest(int x, int y) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& k) override;
    bool keyStateChanged(bool isKeyDown) override;
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override;
private:
    const Kind kind;
    bool on = false, held = false;
    SpriteCache sprites { 4 };
};

class SoloRateBox : public Live
{
public:
    SoloRateBox(Ctx& c, int index);
    void update(const UiModel& m) override;
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
private:
    const int i;
    int sel = -1;
    bool held = false;
    SpriteCache sprites { 4 };
};

class MatrixBand : public Live
{
public:
    explicit MatrixBand(Ctx& c);
    void update(const UiModel& m) override;
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    juce::Rectangle<float> cellRect(int voice, int step) const;   // inner coordinates (tests)
    juce::Rectangle<float> padRect(int voice) const;
    int columns() const { return n; }
    // the strip under the rows (lead decision, 15 Dec 2026): the notice after a ROM click that showed USER edits, and
    // RESET <letter> TO ROM (click, then click again within 3 s to confirm; then UNDO for 8 s). Right-click on the band
    // arms the reset too.
    juce::String noticeText() const { return notice; }
    juce::String resetText() const;                                 // what the reset control shows now ("" = hidden)
    juce::Rectangle<float> resetRect() const { return resetHit; }   // inner coordinates (tests)
    void clickReset();
private:
    float rowY(int v) const { return 530.f + 26.f * float(v); }
    juce::Rectangle<int> columnArea(int s) const;      // the integer box holding one column's four cells (sprite area)
    void drawColumn(juce::Graphics& g, int s, bool isCur) const;
    SpriteCache columnSprites { 40 };        // per column and state (current or not; its hits)
    std::array<juce::uint32, 7> stripState() const;
    Pattern pattern;
    int n = 16, b = 4, cur = -1;
    int notes[kMaxVoices] {};
    std::array<juce::String, kMaxVoices> outTexts;                // built when they change, not per paint
    bool initialised = false;
    int letter = 3, bank = 0;
    bool userEdited = false, undoAvailable = false;
    juce::String notice;
    juce::uint32 noticeUntil = 0, armedUntil = 0, undoUntil = 0;
    void refreshStrip();                                // the strip's text and hit area, when its state changes
    juce::String stripText;
    std::array<juce::uint32, 7> lastStrip {};          // what the strip shows depends on (no strings built per tick)
    bool stripValid = false;
    mutable juce::Rectangle<float> resetHit;
};

// A matrix pad (BASS SNARE HI-HAT TOM): glows with the engine's own envelope of its voice (UI06). Its own opaque component
// with the panel's plain ground baked into its images (nothing of the static face lies under the pads), so a glow frame
// paints the pad alone: JUCE skips the static layer and the matrix under an opaque sibling. Clicks pass through to the
// matrix band, which strikes the voice.
class PadView : public Live
{
public:
    PadView(Ctx& c, int voice);
    void update(const UiModel& m) override;
    void paint(juce::Graphics& g) override;
    static juce::Rectangle<float> padRect(int voice) { return { 30.f, 530.f + 26.f * float(voice), 74.f, 22.f }; }
    float glowLevel() const { return glow; }
private:
    const int v;
    float glow = 0.f;
    std::uint32_t ticks = 0;
    juce::String name;
    SpriteCache sprites { 26 };        // per glow level (1/24 steps)
};

class TempoReadout : public Live
{
public:
    explicit TempoReadout(Ctx& c) : Live(c) { setInterceptsMouseClicks(false, false); }
    void update(const UiModel& m) override;
    void paint(juce::Graphics& g) override;
    static juce::String textFor(const UiModel& m);
private:
    juce::String text;
    std::array<double, 6> key {};          // the text's inputs: rebuilt only when they change
    bool valid = false;
};

class PanelView : public juce::Component
{
public:
    PanelView(Ctx& c, std::function<void()> openInside);
    void update(const UiModel& m);
    PresetBar& presetBar() { return *preset; }
    MatrixBand& matrix() { return *band; }
    RhythmSelector& selector() { return *rhythm; }
    std::vector<Live*> liveControls() const { return lives; }
private:
    template <typename T, typename... A> T* add(A&&... a);
    Ctx& ctx;
    std::unique_ptr<FaceStatic> stat;
    std::vector<std::unique_ptr<Live>> owned;
    std::vector<Live*> lives;
    PresetBar* preset = nullptr;
    MatrixBand* band = nullptr;
    RhythmSelector* rhythm = nullptr;
};

} // namespace ui
} // namespace rm
