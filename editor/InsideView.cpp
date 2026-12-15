// ROCK-MATE editor — see InsideView.h. Boxes from Inside.dc.html as rendered (docs/snapshots/mockup_reference).
#include "InsideView.h"
#include <cmath>

namespace rm {
namespace ui {

namespace {
const TextStyle kTitle { Face::wordmark, 22.f, 0.02f, true };
const TextStyle kName8 { Face::name8, 12.f, 0.1f, true };
const TextStyle kTrimName { Face::name8, 12.f, 0.08f, true };
const TextStyle kName7 { Face::name7, 12.f, 0.1f, true };
const TextStyle kChain { Face::cond7, 11.f, 0.1f, true };
const TextStyle kP48 { Face::title, 13.f, 0.14f, true };
const juce::Colour kScrew { 0xff5a5955 };

struct ChainBox { const char* name; const char* sub; float x, w; };
const ChainBox kChainBoxes[5] = {
    { "CLOCK", "osc \xC2\xB7 tempo pot", 49.f, 95.98f },
    { "COUNTER", "step 1 / 16", 181.f, 95.98f },
    { "MATRIX", "diodes \xC2\xB7 A\xE2\x80\x93\x46", 313.f, 95.98f },
    { "VOICES", "BD \xC2\xB7 SD \xC2\xB7 HH \xC2\xB7 TOM", 445.f, 95.98f },
    { "OUTPUT", "shared amp \xC2\xB7 9 V", 577.f, 122.f },
};
constexpr float kChainMidY = 301.41f;

// words wrapped to a width (CSS normal wrapping at spaces)
juce::StringArray wrap(const TextStyle& s, const juce::String& text, float width)
{
    juce::StringArray lines;
    juce::String cur;
    for (const auto& w : juce::StringArray::fromTokens(text, " ", "")) {
        const juce::String t = cur.isEmpty() ? w : cur + " " + w;
        if (cur.isNotEmpty() && Fonts::get().width(s, t) > width) { lines.add(cur); cur = w; }
        else cur = t;
    }
    if (cur.isNotEmpty()) lines.add(cur);
    return lines;
}

float chainHeight(int i)
{
    const auto& b = kChainBoxes[i];
    return wrap(style::mono(9.5f), juce::String::fromUTF8(b.sub), b.w - 18.f).size() > 1 ? 60.f : 47.f;
}

juce::String unitText(std::uint32_t s)
{
    return juce::String::fromUTF8("UNIT \xE2\x84\x96 ") + juce::String(int(s % 10000u)).paddedLeft('0', 4);
}
} // namespace

// ---- static layer -------------------------------------------------------------------------------------------------------------------
InsideStatic::InsideStatic()
{
    setInterceptsMouseClicks(false, false);
    setBufferedToImage(true);
    setOpaque(true);                   // with the tin under it (see FaceStatic)
}

void InsideStatic::paint(juce::Graphics& g)
{
    paintTin(g, { -6.f, -6.f });
    const auto& f = Fonts::get();
    const juce::Colour W = colour::white;
    g.setColour(W);
    f.draw(g, kTitle, "INSIDE THE TIN", 24.f, 20.f + (22.f - f.lineHeight(kTitle)) * 0.5f + f.ascent(kTitle), -1);
    g.setColour(colour::grey);
    f.drawInBox(g, style::lbl(9.f), juce::String::fromUTF8("ROCK-MATE \xC2\xB7 board P48B \xC2\xB7 factory trimmers and signal path"),
                { 24.f, 46.f, 400.f, 10.f }, -1);
    // the board
    const juce::Rectangle<float> board(24.f, 70.f, 700.f, 276.41f);
    g.setColour(colour::board);
    g.fillRoundedRectangle(board, 14.f);
    g.setColour(W);
    g.drawRoundedRectangle(board.reduced(0.75f), 14.f, 1.5f);
    g.setColour(kScrew);
    g.drawEllipse(33.75f, 79.75f, 8.5f, 8.5f, 1.5f);
    g.drawEllipse(705.75f, 79.75f, 8.5f, 8.5f, 1.5f);
    g.setColour(W);
    f.drawInBox(g, kP48, "P48B", { 55.f, 87.f, 60.f, 14.f }, -1);
    g.setColour(colour::grey);
    f.drawInBox(g, style::lbl(10.f), juce::String::fromUTF8("factory trimmers \xC2\xB7 set once at the bench"), { 400.f, 89.f, 293.f, 11.f }, 1);
    // trimmer names and roles
    for (int i = 0; i < 7; ++i) {
        const float cx = inside::trimCentreX(i);
        g.setColour(W);
        f.drawInBox(g, kTrimName, juce::String::fromUTF8(shell::hostName(kTrimGain + i)), { cx - 45.f, 179.f, 90.f, 14.f }, 0);
        g.setColour(colour::grey);
        const auto lines = wrap(style::lbl(8.5f), inside::kTrimRole[i], 89.42f);
        for (int k = 0; k < lines.size(); ++k)
            f.drawInBox(g, style::lbl(8.5f), lines[k], { cx - 45.f, 218.f + 11.475f * float(k), 90.f, 11.475f }, 0);
    }
    // the signal path's frame: dashed rule, boxes, names, arrows (lamps and the counter are live)
    {
        juce::Path rule;
        rule.startNewSubPath(43.f, 266.91f);
        rule.lineTo(705.f, 266.91f);
        const float dashes[] = { 3.f, 3.f };
        juce::PathStrokeType(1.f).createDashedStroke(rule, rule, dashes, 2);
        g.setColour(colour::dash);
        g.fillPath(rule);
    }
    for (int i = 0; i < 5; ++i) {
        const auto& b = kChainBoxes[i];
        const float h = chainHeight(i);
        const juce::Rectangle<float> r(b.x, kChainMidY - h * 0.5f, b.w, h);
        g.setColour(colour::dim);
        g.drawRoundedRectangle(r.reduced(0.5f), 6.f, 1.f);
        g.setColour(W);
        f.drawInBox(g, kChain, b.name, { r.getX() + 9.f, r.getY() + 9.f, 60.f, 12.f }, -1);
        if (i != 1) {
            g.setColour(colour::grey);
            const auto lines = wrap(style::mono(9.5f), juce::String::fromUTF8(b.sub), b.w - 18.f);
            for (int k = 0; k < lines.size(); ++k)
                f.drawInBox(g, style::mono(9.5f), lines[k], { r.getX() + 9.f, r.getY() + 26.f + 13.f * float(k), b.w - 18.f, 13.f }, -1);
        }
        if (i < 4) {
            g.setColour(colour::staffLine);
            f.drawInBox(g, TextStyle { Face::medium, 16.f, 0.f, false }, juce::String::fromUTF8("\xE2\x86\x92"),
                        { b.x + b.w + 5.f, 292.91f, 16.02f, 17.f }, 0);
        }
    }
    // RECORDMIXDIE extensions
    g.setColour(colour::tin);
    g.fillRect(24.f, 364.91f, 22.f, 2.f);
    const juce::String ext = "RECORDMIXDIE extensions", notOrig = "not on the original";
    g.setColour(W);
    f.drawInBox(g, style::lbl(10.f), ext, { 56.f, 360.41f, 200.f, 11.f }, -1);
    g.setColour(colour::grey);
    f.drawInBox(g, style::lbl(10.f), notOrig, { 500.f, 360.41f, 224.f, 11.f }, 1);
    g.setColour(colour::boxLine);
    const float rx0 = 56.f + f.width(style::lbl(10.f), ext) + 10.f, rx1 = 724.f - f.width(style::lbl(10.f), notOrig) - 10.f;
    g.fillRect(rx0, 365.41f, rx1 - rx0, 1.f);
    const char* names[4] = { "SUPPLY", "DIRECT OUTS", "MIDI VELOCITY", "OVERSAMPLING" };
    const char* hints[4] = { "what feeds the 9 V rail", "per-voice buses 2\xE2\x80\x93\x35", "original has fixed levels",
                             "play / render \xC2\xB7 default 1\xC3\x97" };
    for (int k = 0; k < 4; ++k) {
        const float x = (k % 2) == 0 ? 24.f : 385.f, y = (k / 2) == 0 ? 385.41f : 448.41f;
        g.setColour(W);
        f.drawInBox(g, kName7, names[k], { x, y, 200.f, 14.f }, -1);
        g.setColour(colour::grey);
        f.drawInBox(g, style::lbl(8.5f), juce::String::fromUTF8(hints[k]), { x + 100.f, y + 4.f, 239.f, 9.f }, 1);
    }
    // MIDI IN · DIRECT OUTS
    g.setColour(W);
    f.drawInBox(g, kName7, juce::String::fromUTF8("MIDI IN \xC2\xB7 DIRECT OUTS"), { 24.f, 513.41f, 300.f, 14.f }, -1);
    g.setColour(colour::grey);
    f.drawInBox(g, style::lbl(8.5f), "click a note, then play a key to learn", { 400.f, 517.41f, 324.f, 9.f }, 1);
    bool anyAssumed = false;
    for (int v = 0; v < numVoices() && v < 4; ++v) {
        const float x = inside::cardX(v), y = inside::kCardY;
        g.setColour(colour::dim);
        g.drawRoundedRectangle(juce::Rectangle<float>(x, y, 169.f, 80.f).reduced(0.5f), 8.f, 1.f);
        g.setColour(W);
        juce::String nm = juce::String::fromUTF8(voiceInfo(v).panelName);
        if (voiceInfo(v).assumedIdentity) { nm << " *"; anyAssumed = true; }
        f.drawInBox(g, kName8, nm, { x + 11.f, y + 9.f, 147.f, 14.f }, -1);
        g.setColour(colour::grey);
        f.drawInBox(g, style::lbl(8.5f), "MIDI", { x + 11.f, y + 35.5f, 40.f, 9.f }, -1);
        f.drawInBox(g, style::lbl(8.5f), "OUT", { x + 11.f, y + 59.5f, 40.f, 9.f }, -1);
        g.setColour(W);
        f.drawInBox(g, style::mono(10.5f), juce::String::fromUTF8("BUS ") + juce::String(v + 2) + juce::String::fromUTF8(" \xC2\xB7 ") + voiceInfo(v).busName,
                    { x + 60.f, y + 57.f, 98.f, 14.f }, 1);
    }
    if (anyAssumed) {
        g.setColour(colour::grey);
        f.drawInBox(g, style::lbl(8.5f), "* TOM: identity inferred from the panel notation; circuit assumed (tuned LC voice)",
                    { 24.f, 622.f, 700.f, 9.f }, -1);
    }
    // the bottom row's fixed words
    g.setColour(W);
    f.drawInBox(g, kName7, "BATTERY CHARGE", { 88.f, 681.5f, 200.f, 14.f }, -1);
    g.setColour(colour::grey);
    f.drawInBox(g, style::lbl(8.5f), "sags supply: clock, bias, headroom", { 88.f, 717.5f, 250.f, 9.f }, -1);
    f.drawInBox(g, style::lbl(8.5f), "component tolerances of this instance", { 400.f, 708.5f, 235.8f, 9.f }, 1);
}

// ---- ValueText ---------------------------------------------------------------------------------------------------------------------
ValueText::ValueText(Ctx& c, std::function<juce::String(const UiModel&)> t, TextStyle s, juce::Colour cl, int a)
    : Live(c), fn(std::move(t)), style(s), col(cl), align(a)
{
    setInterceptsMouseClicks(false, false);
}

void ValueText::update(const UiModel& m)
{
    const float volts = std::round(m.d.supplyVolts * 100.f);           // the rail as shown (0.01 V)
    const bool same = keyValid && keySeed == m.seed && keyRan == m.engineRan && keyVolts == volts
                      && std::equal(keyNorm.begin(), keyNorm.end(), m.norm);
    if (same) return;
    std::copy(m.norm, m.norm + kNumParams, keyNorm.begin());
    keySeed = m.seed;
    keyRan = m.engineRan;
    keyVolts = volts;
    keyValid = true;
    const auto t = fn(m);
    if (t != text) { text = t; repaint(); }
}

void ValueText::paint(juce::Graphics& g)
{
    g.setColour(col);
    Fonts::get().drawInBox(g, style, text, getLocalBounds().toFloat(), align);
}

// ---- SignalPath ---------------------------------------------------------------------------------------------------------------------
SignalPath::SignalPath(Ctx& c) : Live(c)
{
    setInterceptsMouseClicks(false, false);
    setBounds(43, 268, 664, 68);
}

void SignalPath::update(const UiModel& m)
{
    // truthful lamps (UI06): CLOCK = the clock's ÷2 stage (alternates every clock period) while the clock runs;
    // COUNTER = the counter is running; MATRIX = a matrix or MIDI trigger within the last 60 ms; VOICES = any voice's
    // envelope above 5 %; OUTPUT = the main out's block peak above -36 dBFS.
    std::array<bool, 5> l {};
    if (m.engineRan) {
        const bool clockRuns = m.d.running || m.solo;
        const double sr = juce::jmax(1.0, ctx.p.currentSampleRate());
        bool recent = false;
        float env = 0.f;
        for (int v = 0; v < numVoices(); ++v) {
            if (m.d.lastHit[v] != 0 && m.d.sampleClock >= m.d.lastHit[v] && double(m.d.sampleClock - m.d.lastHit[v]) < 0.06 * sr) recent = true;
            env = juce::jmax(env, m.d.envelope[v]);
        }
        l[0] = clockRuns && (m.d.step % 2 == 0);
        l[1] = m.d.running;
        l[2] = recent;
        l[3] = env > 0.05f;
        l[4] = m.d.outPeakDb > -36.f;
    }
    // repaint only what changed: a lamp (with its halo), the step counter
    const auto local = [this](juce::Rectangle<float> r) { return r.translated(float(-getX()), float(-getY())).getSmallestIntegerContainer(); };
    if (m.d.step != shownStep || int(m.d.length) != shownLength) {
        shownStep = m.d.step;
        shownLength = int(m.d.length);
        counter = "step " + juce::String(m.d.step + 1) + " / " + juce::String(m.d.length);
        repaint(local(counterBox()));
    }
    for (int i = 0; i < 5; ++i)
        if (l[size_t(i)] != lamp[size_t(i)]) repaint(local(lampDot(i).expanded(4.f)));
    lamp = l;
}

juce::Rectangle<float> SignalPath::lampDot(int i)
{
    const auto& b = kChainBoxes[i];
    const float top = kChainMidY - chainHeight(i) * 0.5f;
    return { b.x + b.w - 9.f - 7.f, top + 11.5f, 7.f, 7.f };
}

juce::Rectangle<float> SignalPath::counterBox()
{
    const auto& b = kChainBoxes[1];
    const float top = kChainMidY - chainHeight(1) * 0.5f;
    return { b.x + 9.f, top + 26.f, b.w - 18.f, 13.f };
}

void SignalPath::paint(juce::Graphics& g)
{
    absolute(g);
    // the lamps and the step counter from images (per lamp and state; per step), see SpriteCache
    for (int i = 0; i < 5; ++i) {
        const juce::Rectangle<float> dot = lampDot(i);
        const auto area = dot.expanded(4.f).getSmallestIntegerContainer();
        if (! g.clipRegionIntersects(area)) continue;
        const bool lit = lamp[size_t(i)];
        lampSprites.draw(g, SpriteKey().add(std::uint64_t(i)).add(lit), area, [dot, lit](juce::Graphics& ig) {
            if (lit) {
                ig.setColour(colour::red.withAlpha(0.35f));
                ig.fillEllipse(dot.expanded(3.f));
            }
            ig.setColour(lit ? colour::red : colour::boxLine);
            ig.fillEllipse(dot);
        });
    }
    const auto box = counterBox();
    const auto area = box.getSmallestIntegerContainer();
    if (g.clipRegionIntersects(area))
        counterSprites.draw(g, SpriteKey().add(std::uint64_t(shownStep + 2)).add(std::uint64_t(shownLength + 2)), area,
                            [this, box](juce::Graphics& ig) {
                                ig.setColour(colour::grey);
                                Fonts::get().drawInBox(ig, style::mono(9.5f), counter, box, -1);
                            });
}

// ---- LearnButton --------------------------------------------------------------------------------------------------------------------
LearnButton::LearnButton(Ctx& c, int voice) : Live(c), v(voice)
{
    setBounds(juce::Rectangle<float>(inside::cardX(v) + 60.f, inside::kCardY + 29.f, 98.f, 22.f).toNearestInt());
    setWantsKeyboardFocus(true);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setTitle(juce::String("MIDI note for ") + voiceInfo(v).panelName);
}

juce::Rectangle<float> LearnButton::button() const
{
    const TextStyle s = style::mono(10.5f);
    const juce::String t = listening ? juce::String::fromUTF8("LISTENING\xE2\x80\xA6") : juce::String(shell::noteName(note));
    const float w = Fonts::get().width(s, t) + 16.f;
    const auto b = getLocalBounds().toFloat();
    return { b.getRight() - w, b.getY(), w, b.getHeight() };
}

void LearnButton::update(const UiModel& m)
{
    const bool l = m.learnVoice == v;
    if (m.notes[v] != note || l != listening) { note = m.notes[v]; listening = l; repaint(); }
}

void LearnButton::paint(juce::Graphics& g)
{
    const auto b = button();
    if (listening) {
        g.setColour(colour::tin);
        g.fillRoundedRectangle(b, 4.f);
        g.setColour(juce::Colours::white);
        Fonts::get().drawInBox(g, style::mono(10.5f), juce::String::fromUTF8("LISTENING\xE2\x80\xA6"), b, 0);
    } else {
        g.setColour(colour::dim);
        g.drawRoundedRectangle(b.reduced(0.5f), 4.f, 1.f);
        g.setColour(colour::white);
        Fonts::get().drawInBox(g, style::mono(10.5f), juce::String(shell::noteName(note)), b, 0);
    }
    if (hasKeyboardFocus(false)) drawFocusRing(g, b.expanded(2.f), 5.f);
}

void LearnButton::mouseDown(const juce::MouseEvent& e)
{
    if (! button().contains(e.position)) return;
    if (listening) ctx.p.cancelLearn();
    else ctx.p.startLearn(v);
}

bool LearnButton::keyPressed(const juce::KeyPress& k)
{
    if (k.isKeyCode(juce::KeyPress::escapeKey) && listening) { ctx.p.cancelLearn(); return true; }
    if (k.isKeyCode(juce::KeyPress::returnKey) || k.isKeyCode(juce::KeyPress::spaceKey)) {
        if (listening) ctx.p.cancelLearn(); else ctx.p.startLearn(v);
        return true;
    }
    if (k.isKeyCode(juce::KeyPress::upKey)) { ctx.p.setVoiceNote(v, juce::jmin(127, note + 1)); return true; }
    if (k.isKeyCode(juce::KeyPress::downKey)) { ctx.p.setVoiceNote(v, juce::jmax(0, note - 1)); return true; }
    return false;
}

// ---- InsideView ---------------------------------------------------------------------------------------------------------------------
template <typename T, typename... A>
T* InsideView::add(A&&... a)
{
    auto u = std::make_unique<T>(std::forward<A>(a)...);
    T* raw = u.get();
    addAndMakeVisible(*raw);
    lives.push_back(raw);
    owned.push_back(std::move(u));
    return raw;
}

InsideView::InsideView(Ctx& c, std::function<void()> closeLid) : ctx(c)
{
    setSize(748, 748);
    setInterceptsMouseClicks(false, true);
    stat = std::make_unique<InsideStatic>();
    stat->setBounds(0, 0, 748, 748);
    addAndMakeVisible(*stat);
    auto* link = add<TextControl>(ctx, juce::String::fromUTF8("\xE2\x80\xB9 CLOSE THE LID"), TextControl::Look::link, std::move(closeLid),
                                  style::lbl(10.f));
    link->setBounds(juce::Rectangle<float>(640.56f, 42.f, 83.44f, 14.f).toNearestInt());
    for (int i = 0; i < 7; ++i) {
        const float cx = inside::trimCentreX(i);
        auto* k = add<ParamKnob>(ctx, kTrimGain + i, ParamKnob::Look::trimmer, juce::Point<float>(cx, inside::kTrimCentreY), 24.f);
        juce::ignoreUnused(k);
        const int id = kTrimGain + i;
        add<ValueText>(ctx, [this, id](const UiModel&) { return ctx.p.valueText(id); }, style::mono(10.f), colour::grey, 0)
            ->setBounds(juce::Rectangle<float>(cx - 47.f, 199.f, 94.f, 13.f).toNearestInt());
    }
    path = add<SignalPath>(ctx);
    const TextStyle seg = style::lbl(10.f);
    auto option = [&](int k, juce::StringArray labels, std::function<int(const UiModel&)> sel, std::function<void(int)> pick) {
        const float x = (k % 2) == 0 ? 24.f : 385.f, y = ((k / 2) == 0 ? 385.41f : 448.41f) + 21.f;
        add<SegmentedSwitch>(ctx, std::move(labels), std::move(sel), std::move(pick), seg, 6.f)
            ->setBounds(juce::Rectangle<float>(x, y, 339.f, 30.f).toNearestInt());
    };
    option(0, { "9 V ADAPTER", "BATTERY" }, [](const UiModel& m) { return m.idx(kSupply); },
           [this](int i) { ctx.p.setPlainAsGesture(kSupply, i); });
    option(1, { "CLEAN VOICE", "VIA OUTPUT STAGE" }, [](const UiModel& m) { return m.idx(kDirectMode); },
           [this](int i) { ctx.p.setPlainAsGesture(kDirectMode, i); });
    option(2, { "FIXED (ORIGINAL)", "VELOCITY" }, [](const UiModel& m) { return m.idx(kVelocity); },
           [this](int i) { ctx.p.setPlainAsGesture(kVelocity, i); });
    // OVERSAMPLING: the approved play / render pairs; a pair chosen elsewhere (the OS menu) that is none of these
    // highlights nothing, and the OS box in the panel's header shows the exact values (OS06)
    static const int pairs[3][2] = { { 0, 0 }, { 1, 2 }, { 2, 3 } };
    option(3, { juce::String::fromUTF8("1\xC3\x97 \xC2\xB7 1\xC3\x97"), juce::String::fromUTF8("2\xC3\x97 \xC2\xB7 4\xC3\x97"),
                juce::String::fromUTF8("4\xC3\x97 \xC2\xB7 8\xC3\x97") },
           [](const UiModel& m) {
               for (int i = 0; i < 3; ++i) if (m.idx(kOsPlay) == pairs[i][0] && m.idx(kOsRender) == pairs[i][1]) return i;
               return -1;
           },
           [this](int i) { ctx.p.setPlainAsGesture(kOsPlay, pairs[i][0]); ctx.p.setPlainAsGesture(kOsRender, pairs[i][1]); });
    for (int v = 0; v < numVoices() && v < 4; ++v) add<LearnButton>(ctx, v);
    // the bottom row
    add<ParamKnob>(ctx, kBattery, ParamKnob::Look::battery, juce::Point<float>(50.f, 704.f), 24.f);
    add<ValueText>(ctx, [this](const UiModel& m) {
        if (m.idx(kSupply) == 0) return juce::String::fromUTF8("9.0 V \xC2\xB7 adapter");
        const double charge = m.plain(kBattery);
        const juce::String state = charge > 70.0 ? "fresh" : (charge > 35.0 ? "used" : "tired");
        const juce::String volts = m.engineRan ? juce::String(double(m.d.supplyVolts), 2) + " V" : ctx.p.valueText(kBattery);
        return volts + juce::String::fromUTF8(" \xC2\xB7 ") + state;
    }, style::mono(11.f), colour::white, -1)->setBounds(88, 699, 200, 15);
    add<ValueText>(ctx, [](const UiModel& m) { return unitText(m.seed); }, kName7, colour::white, 1)
        ->setBounds(juce::Rectangle<float>(435.8f, 690.5f, 200.f, 14.f).toNearestInt());
    add<TextControl>(ctx, "NEW UNIT", TextControl::Look::whiteBox, [this] { ctx.p.newUnit(); }, style::lbl(10.f))
        ->setBounds(juce::Rectangle<float>(647.8f, 689.f, 76.2f, 30.f).toNearestInt());
}

void InsideView::update(const UiModel& m)
{
    for (auto* l : lives) l->update(m);
}

} // namespace ui
} // namespace rm
