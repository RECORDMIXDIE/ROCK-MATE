// ROCK-MATE editor — the INSIDE THE TIN view (approved: ux/canvas/project/Inside.dc.html) with the research changes:
// voice 4 = TOM (assumed identity, footnoted), the trimmers' role captions, the OUTPUT box "shared amp · 9 V".
//   InsideStatic   everything that never changes (cached image)
//   ParamKnob x 7  the P48B factory trimmers; ValueText under each (the wiper resistance, from the engine's table)
//   SignalPath     CLOCK -> COUNTER -> MATRIX -> VOICES -> OUTPUT, lamps driven by the engine's display snapshot
//   SegmentedSwitch x 4   SUPPLY, DIRECT OUTS, MIDI VELOCITY, OVERSAMPLING (play / render pairs)
//   LearnButton x 4       the voices' MIDI notes: click, then play a key
//   BATTERY CHARGE knob + volts, UNIT No. + NEW UNIT, ‹ CLOSE THE LID
#pragma once
#include <array>
#include "Controls.h"
#include <memory>
#include <vector>

namespace rm {
namespace ui {

class InsideStatic : public juce::Component
{
public:
    InsideStatic();
    void paint(juce::Graphics& g) override;
};

class ValueText : public Live
{
public:
    ValueText(Ctx& c, std::function<juce::String(const UiModel&)> text, TextStyle s, juce::Colour colour, int align);
    void update(const UiModel& m) override;
    void paint(juce::Graphics& g) override;
private:
    std::function<juce::String(const UiModel&)> fn;
    TextStyle style;
    juce::Colour col;
    int align;
    juce::String text;
    // what the texts read (parameters, the unit, the modelled rail): the text is rebuilt only when one of them changes
    std::array<float, kNumParams> keyNorm {};
    std::uint32_t keySeed = 0;
    float keyVolts = -1.f;
    bool keyRan = false, keyValid = false;
};

class SignalPath : public Live
{
public:
    explicit SignalPath(Ctx& c);
    void update(const UiModel& m) override;
    void paint(juce::Graphics& g) override;
    std::array<bool, 5> lamps() const { return lamp; }   // tests
private:
    std::array<bool, 5> lamp {};
    int shownStep = -2, shownLength = -2;
    static juce::Rectangle<float> lampDot(int i);      // inner coordinates
    static juce::Rectangle<float> counterBox();
    SpriteCache lampSprites { 10 }, counterSprites { 18 };
    juce::String counter;
};

class LearnButton : public Live
{
public:
    LearnButton(Ctx& c, int voice);
    void update(const UiModel& m) override;
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& k) override;
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }
private:
    juce::Rectangle<float> button() const;
    const int v;
    int note = -1;
    bool listening = false;
};

class InsideView : public juce::Component
{
public:
    InsideView(Ctx& c, std::function<void()> closeLid);
    void update(const UiModel& m);
    std::vector<Live*> liveControls() const { return lives; }
    SignalPath& signalPath() { return *path; }
private:
    template <typename T, typename... A> T* add(A&&... a);
    Ctx& ctx;
    std::unique_ptr<InsideStatic> stat;
    std::vector<std::unique_ptr<Live>> owned;
    std::vector<Live*> lives;
    SignalPath* path = nullptr;
};

// Inside.dc.html layout (inner coordinates = the artboard's minus the 6 pt border)
namespace inside {
inline float trimCentreX(int i) { return 43.f + float(i) * 95.43f + 44.71f; }
constexpr float kTrimCentreY = 144.f;
const char* const kTrimRole[7] = { "noise amp gain", "noise source", "bass drum level", "bass drum decay", "bass drum pitch",
                                   "hi-hat level", "tempo range" };
inline float cardX(int v) { return 24.f + float(v) * 177.f; }
constexpr float kCardY = 534.41f;
}

} // namespace ui
} // namespace rm
