// ROCK-MATE editor — the window: the red tin (760 x 760 points, scaled as one), the PANEL and INSIDE THE TIN views, the
// overlay for menus and typed entry, and one 60 Hz timer that polls the processor (master PF03: when the editor is
// closed there is no display work at all; while open, only what changed is repainted, and the static layers are cached).
#pragma once
#include "Faceplate.h"
#include "InsideView.h"

namespace rm {

class RockMateEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit RockMateEditor(RockMateProcessor& p);
    ~RockMateEditor() override;
    void paint(juce::Graphics& g) override;
    void resized() override;

    static constexpr int kBase = 760;
    void showView(shell::View v);
    shell::View currentView() const { return view; }
    void tick() { tick(false); }                   // one poll + update showing the current state at once (tests)
    void timerTick() { tick(true); }               // exactly what the 60 Hz timer does (decorative decays at 30 Hz)
    ui::PanelView& panel() { return *panelView; }
    ui::InsideView& inside() { return *insideView; }
    ui::Overlay& overlay() { return *overlayLayer; }
    juce::Component& innerArea() { return *innerComp; }
    float scale() const { return float(getWidth()) / float(kBase); }

private:
    struct Tin : juce::Component {
        void paint(juce::Graphics& g) override;
    };
    // the resize grip drawn as three short engraved lines on the red border (it belongs to the tin, master UI05)
    struct Look : juce::LookAndFeel_V4 {
        void drawCornerResizer(juce::Graphics& g, int w, int h, bool isMouseOver, bool isMouseDragging) override;
    };
    Look look;
    void timerCallback() override { tick(true); }
    void tick(bool fromTimer);

    RockMateProcessor& proc;
    ui::Ctx ctx;
    Tin tin;
    std::unique_ptr<juce::Component> innerComp;
    std::unique_ptr<ui::PanelView> panelView;
    std::unique_ptr<ui::InsideView> insideView;
    std::unique_ptr<ui::Overlay> overlayLayer;
    shell::View view = shell::View::panel;
    std::uint32_t seenStateLoads = 0;
    int pendingScale = 0;
    double pendingScaleAt = 0.0;
    bool resizingFromState = false;
};

} // namespace rm
