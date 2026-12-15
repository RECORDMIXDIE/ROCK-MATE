// ROCK-MATE editor — see PluginEditor.h.
#include "PluginEditor.h"

namespace rm {

juce::AudioProcessorEditor* createEditor(RockMateProcessor& p) { return new RockMateEditor(p); }

void RockMateEditor::Tin::paint(juce::Graphics& g)
{
    // the red tin; inside the border only where no opaque static layer covers it (JUCE clips those regions away)
    ui::paintTin(g, { 0.f, 0.f });
}

void RockMateEditor::Look::drawCornerResizer(juce::Graphics& g, int w, int h, bool isMouseOver, bool isMouseDragging)
{
    const float s = juce::jmin(float(w), float(h));
    g.setColour(ui::colour::ground.withAlpha(isMouseOver || isMouseDragging ? 0.9f : 0.55f));
    for (int i = 1; i <= 3; ++i) {
        const float d = s * 0.22f * float(i);
        g.drawLine(float(w) - d, float(h) - 2.f, float(w) - 2.f, float(h) - d, 1.2f);
    }
}

RockMateEditor::RockMateEditor(RockMateProcessor& p)
    : juce::AudioProcessorEditor(p), proc(p), ctx { p, nullptr }
{
    setOpaque(true);
    setLookAndFeel(&look);
    tin.setBounds(0, 0, kBase, kBase);
    tin.setInterceptsMouseClicks(false, true);
    addAndMakeVisible(tin);
    innerComp = std::make_unique<juce::Component>();
    innerComp->setBounds(6, 6, kBase - 12, kBase - 12);
    innerComp->setInterceptsMouseClicks(false, true);
    tin.addAndMakeVisible(*innerComp);
    overlayLayer = std::make_unique<ui::Overlay>(ctx);
    overlayLayer->setBounds(0, 0, kBase - 12, kBase - 12);
    ctx.overlay = overlayLayer.get();
    panelView = std::make_unique<ui::PanelView>(ctx, [this] { showView(shell::View::inside); });
    panelView->setBounds(0, 0, kBase - 12, kBase - 12);
    insideView = std::make_unique<ui::InsideView>(ctx, [this] { showView(shell::View::panel); });
    insideView->setBounds(0, 0, kBase - 12, kBase - 12);
    innerComp->addChildComponent(*panelView);
    innerComp->addChildComponent(*insideView);
    innerComp->addChildComponent(*overlayLayer);
    showView(proc.view());
    seenStateLoads = proc.stateLoadSerial();

    setResizable(true, true);
    setResizeLimits(600, 600, 1140, 1140);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio(1.0);
    // A size saved on a larger screen must not open taller than this screen (the resize corner would be out of reach):
    // the opening size is limited to 90 % of the main display's usable height (never below the 600 px minimum).
    int maxPx = 1140;
    if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        maxPx = juce::jlimit(600, 1140, int(d->userArea.getHeight() * 0.9));
    const int px = juce::jlimit(600, maxPx, int(std::lround(double(proc.getUiScalePercent()) * kBase / 100.0)));
    setSize(px, px);
    setWantsKeyboardFocus(true);
    setTitle("ROCK-MATE");
    tick();
    startTimerHz(60);
}

RockMateEditor::~RockMateEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
    if (pendingScale > 0) proc.setUiScalePercent(pendingScale);
}

void RockMateEditor::paint(juce::Graphics& g) { g.fillAll(juce::Colours::black); }

void RockMateEditor::resized()
{
    const float s = scale();
    tin.setTransform(juce::AffineTransform::scale(s));
    if (! resizingFromState) {
        pendingScale = juce::jlimit(shell::kMinUiScale, shell::kMaxUiScale, int(std::lround(double(getWidth()) * 100.0 / kBase)));
        pendingScaleAt = juce::Time::getMillisecondCounterHiRes();
    }
}

void RockMateEditor::showView(shell::View v)
{
    overlayLayer->dismiss();
    view = v;
    proc.setView(v);
    panelView->setVisible(v == shell::View::panel);
    insideView->setVisible(v == shell::View::inside);
    tick();
}

void RockMateEditor::tick(bool fromTimer)
{
    // a session or preset loaded while open: follow its view and size
    if (proc.stateLoadSerial() != seenStateLoads) {
        seenStateLoads = proc.stateLoadSerial();
        if (proc.view() != view) showView(proc.view());
        const int px = juce::jlimit(600, 1140, int(std::lround(double(proc.getUiScalePercent()) * kBase / 100.0)));
        if (px != getWidth()) { resizingFromState = true; setSize(px, px); resizingFromState = false; }
    }
    // the chosen size is kept per user once the resize has settled (no file write per drag event)
    if (pendingScale > 0 && juce::Time::getMillisecondCounterHiRes() - pendingScaleAt > 400.0) {
        proc.setUiScalePercent(pendingScale);
        pendingScale = 0;
    }
    ui::UiModel m = ui::UiModel::poll(proc);
    m.fromTimer = fromTimer;
    if (view == shell::View::panel) panelView->update(m);
    else insideView->update(m);
    if (overlayLayer->isOpen()) overlayLayer->update(m);
}

} // namespace rm
