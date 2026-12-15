// ROCK-MATE editor — see Controls.h.
#include "Controls.h"
#include "Menus.h"
#include <cmath>

namespace rm {
namespace ui {

namespace {
constexpr float kPi = 3.14159265358979f;
juce::Point<float> polar(juce::Point<float> c, float radius, float degrees)
{
    const float a = degrees * kPi / 180.f;
    return { c.x + radius * std::sin(a), c.y - radius * std::cos(a) };
}
} // namespace

void drawFocusRing(juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    g.setColour(colour::red.withAlpha(0.7f));
    juce::Path p;
    p.addRoundedRectangle(r, radius);
    const float dashes[] = { 2.f, 2.f };
    juce::PathStrokeType(1.f).createDashedStroke(p, p, dashes, 2);
    g.fillPath(p);
}

void drawCaret(juce::Graphics& g, juce::Point<float> c, bool down, float size)
{
    juce::Path t;
    const float w = size * 0.5f, h = size * 0.45f;
    if (down) t.addTriangle(c.x - w, c.y - h * 0.5f, c.x + w, c.y - h * 0.5f, c.x, c.y + h * 0.5f);
    else t.addTriangle(c.x - w, c.y + h * 0.5f, c.x + w, c.y + h * 0.5f, c.x, c.y - h * 0.5f);
    g.fillPath(t);
}

void drawDiode(juce::Graphics& g, juce::Rectangle<float> cell, juce::Colour fill, float w, float h)
{
    // the mockup's SVG glyph (viewBox 0 0 18 10) drawn at w x h, centred in the cell
    const float sx = w / 18.f, sy = h / 10.f;
    const float x0 = cell.getCentreX() - w * 0.5f, y0 = cell.getCentreY() - h * 0.5f;
    auto P = [&](float x, float y) { return juce::Point<float>(x0 + x * sx, y0 + y * sy); };
    g.setColour(fill);
    g.drawLine({ P(0, 5), P(3, 5) }, 1.2f * sy);
    g.drawLine({ P(14, 5), P(18, 5) }, 1.2f * sy);
    juce::Path tri;
    tri.addTriangle(P(3, 1), P(12, 5), P(3, 9));
    g.fillPath(tri);
    g.fillRect(juce::Rectangle<float>(P(12, 1), P(14, 9)));
}

juce::Path powerIcon(juce::Rectangle<float> b)
{
    // viewBox 0 0 14 14: M4 3.2 A5 5 0 1 0 10 3.2 M7 1 v6
    juce::Path p;
    const float s = b.getWidth() / 14.f;
    const juce::Point<float> c(b.getX() + 7 * s, b.getY() + 7.2f * s);
    p.addCentredArc(c.x, c.y, 5 * s, 5 * s, 0.f, 0.6435f, 2.f * kPi - 0.6435f, true);
    p.startNewSubPath(b.getX() + 7 * s, b.getY() + 1 * s);
    p.lineTo(b.getX() + 7 * s, b.getY() + 7 * s);
    return p;
}

juce::Path floppyIcon(juce::Rectangle<float> b)
{
    juce::Path p;
    const float s = b.getWidth() / 14.f;
    auto X = [&](float x) { return b.getX() + x * s; };
    auto Y = [&](float y) { return b.getY() + y * s; };
    p.startNewSubPath(X(1.5f), Y(1.5f));
    p.lineTo(X(10.5f), Y(1.5f));
    p.lineTo(X(12.5f), Y(3.5f));
    p.lineTo(X(12.5f), Y(12.5f));
    p.lineTo(X(1.5f), Y(12.5f));
    p.closeSubPath();
    p.addRectangle(X(3.5f), Y(8.f), 7 * s, 4.5f * s);
    return p;
}

// ---- ParamKnob -------------------------------------------------------------------------------------------------------------
ParamKnob::ParamKnob(Ctx& cx, int paramId, Look l, juce::Point<float> centre, float radius)
    : Live(cx), id(paramId), look(l), c(centre), r(radius)
{
    const float ext = (look == Look::faceTempo || look == Look::faceVolume) ? 62.f : radius + 7.f;
    setBounds(juce::Rectangle<float>(c.x - ext, c.y - ext, 2 * ext, 2 * ext).getSmallestIntegerContainer());
    setWantsKeyboardFocus(true);
    setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    setTitle(juce::String::fromUTF8(shell::hostName(id)));
}

void ParamKnob::update(const UiModel& m)
{
    const float n = m.norm[id];
    // the readout's inputs: the value; for TEMPO also the clock mode, the host's tempo, the engine's modelled tempo and
    // the steps per beat. The text (a formatted string) is rebuilt only when one of them changes.
    std::array<double, 5> key { double(n), 0.0, 0.0, 0.0, 0.0 };
    int spb = 1;
    if (id == kTempo) {
        spb = juce::jmax(1, int(m.patternFor(m.rhythm).stepsPerBeat));
        // keyed on the figure as shown (0.1 BPM): the modelled tempo moves by tiny amounts as the rail carries the load
        const bool host = m.idx(kClock) == 0;
        const double shown = host ? std::round(m.hostBpm * 10.0)
                                  : (m.engineRan && m.d.freeBpm > 1.f ? std::round(double(m.d.freeBpm) * 40.0 / double(spb)) : -1.0);
        key = { double(n), host ? 0.0 : 1.0, shown, double(spb), 0.0 };
    }
    if (! textValid || key != textKey) {
        textKey = key;
        textValid = true;
        juce::String t = ctx.p.valueText(id);
        if (id == kTempo) {
            // HOST SYNC: the host's tempo (the knob rests); FREE: the engine's live modelled tempo, as the beat's tempo
            // (the clock is one step; F's beat is 3 steps, so it reads x 4/3), the same figure as the footer
            if (m.idx(kClock) == 0) t = "HOST " + juce::String(m.hostBpm, 1);
            else if (m.engineRan && m.d.freeBpm > 1.f) t = juce::String(double(m.d.freeBpm) * 4.0 / double(spb), 1) + " BPM";
        }
        if (n != norm || t != text) { norm = n; text = t; repaint(); }
    }
    if (id == kBattery) setDim(m.idx(kSupply) == 0);
}

bool ParamKnob::hitTest(int x, int y)
{
    const float hr = (look == Look::faceTempo || look == Look::faceVolume) ? 44.f : r + 3.f;
    return juce::Point<float>(float(x + getX()), float(y + getY())).getDistanceFrom(c) <= hr;
}

void ParamKnob::paint(juce::Graphics& g)
{
    absolute(g);
    const float v = norm;
    if (look == Look::faceTempo) {
        // wedges widening toward SLOW (the reverse-log pot), lit up to the value (Faceplate.dc.html)
        float a = -135.f;
        for (int i = 0; i < 18; ++i) {
            const float w = 4.f + float(17 - i) * 0.95f;
            const float a1 = a + w * 0.55f;
            juce::Path wedge;
            wedge.startNewSubPath(polar(c, 46.f, a));
            wedge.lineTo(polar(c, 60.f, a));
            wedge.lineTo(polar(c, 60.f, a1));
            wedge.lineTo(polar(c, 46.f, a1));
            wedge.closeSubPath();
            g.setColour(float(i) / 17.f <= v + 0.02f ? colour::white : colour::dim);
            g.fillPath(wedge);
            a += w;
            if (a > 135.f) break;
        }
    } else if (look == Look::faceVolume) {
        for (int i = 0; i <= 40; ++i) {
            const float an = -135.f + float(i) * 6.75f;
            g.setColour(float(i) / 40.f <= v + 0.01f ? colour::white : colour::dim);
            g.drawLine({ polar(c, 47.f, an), polar(c, 57.f, an) }, 0.9f);
        }
        juce::Path arc;
        arc.addCentredArc(c.x, c.y, 60.f, 60.f, 0.f, -135.f * kPi / 180.f, 135.f * kPi / 180.f, true);
        g.setColour(colour::white);
        g.strokePath(arc, juce::PathStrokeType(2.5f));
    }
    if (look == Look::faceTempo || look == Look::faceVolume) {
        // knurled skirt ring + dark top + white pointer
        g.setColour(colour::trimFace);
        g.fillEllipse(c.x - r, c.y - r, 2 * r, 2 * r);
        g.setColour(colour::white);
        g.drawEllipse(c.x - r, c.y - r, 2 * r, 2 * r, 2.f);
        g.setColour(juce::Colour(0xff4a4945));
        for (int i = 0; i < 36; ++i) g.drawLine({ polar(c, r - 5.f, float(i) * 10.f), polar(c, r - 1.5f, float(i) * 10.f) }, 1.f);
        g.setColour(juce::Colour(0xff0e0e0d));
        g.fillEllipse(c.x - r + 8, c.y - r + 8, 2 * r - 16, 2 * r - 16);
        g.setColour(colour::dash);
        g.drawEllipse(c.x - r + 8, c.y - r + 8, 2 * r - 16, 2 * r - 16, 1.f);
        g.setColour(colour::white);
        const float an = -135.f + v * 270.f;
        juce::Path ptr;
        ptr.startNewSubPath(polar(c, r - 20.f, an));
        ptr.lineTo(polar(c, r - 3.f, an));
        g.strokePath(ptr, juce::PathStrokeType(2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    } else {
        // the inside view's trimmers and BATTERY CHARGE (Inside.dc.html): 48 pt disc, 2 pt white border, a slot
        g.setColour(colour::trimFace);
        g.fillEllipse(c.x - r, c.y - r, 2 * r, 2 * r);
        g.setColour(colour::white);
        g.drawEllipse(c.x - r + 1, c.y - r + 1, 2 * r - 2, 2 * r - 2, 2.f);
        if (look == Look::trimmer) {
            g.setColour(colour::tin);                                  // the factory setting mark (12 o'clock)
            g.fillRect(c.x - 1.f, c.y - r - 5.f, 2.f, 5.f);
        }
        const float an = (-135.f + v * 270.f) * kPi / 180.f;
        juce::Path slot;
        if (look == Look::trimmer) slot.addRoundedRectangle(-2.f, -18.f, 4.f, 36.f, 2.f);
        else slot.addRoundedRectangle(-2.f, -18.f, 4.f, 18.f, 2.f);
        g.setColour(dim ? colour::dim : colour::white);
        g.fillPath(slot, juce::AffineTransform::rotation(an).translated(c.x, c.y));
    }
    if (hasKeyboardFocus(false)) drawFocusRing(g, juce::Rectangle<float>(c.x - r - 3, c.y - r - 3, 2 * r + 6, 2 * r + 6), r + 3);
    if ((hovered || dragging) && ! readoutAt.isOrigin()) {
        const TextStyle s = style::mono(10.f);
        const float w = Fonts::get().width(s, text) + 10.f;
        const float x = readoutAlign < 0 ? readoutAt.x : (readoutAlign == 0 ? readoutAt.x - w * 0.5f : readoutAt.x - w);
        const juce::Rectangle<float> box(x, readoutAt.y - 8.f, w, 16.f);
        g.setColour(colour::ground);
        g.fillRoundedRectangle(box, 3.f);
        g.setColour(colour::dim);
        g.drawRoundedRectangle(box.reduced(0.5f), 3.f, 1.f);
        g.setColour(colour::white);
        Fonts::get().drawInBox(g, s, text, box, 0);
    }
}

void ParamKnob::startDrag(float y, bool fine)
{
    dragY = y;
    dragStartNorm = norm;
    fineMode = fine;
}

void ParamKnob::mouseDown(const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    if (e.mods.isCommandDown() || e.mods.isAltDown()) {
        if (ctx.overlay != nullptr) ctx.overlay->openTypedEntry(juce::Rectangle<float>(c.x - 46.f, c.y - 10.f, 92.f, 20.f), id);
        return;
    }
    if (e.mods.isPopupMenu()) return;
    norm = ctx.p.getNorm(id);
    ctx.p.beginGesture(id);
    dragging = true;
    startDrag(inner(e).y, e.mods.isShiftDown());
    repaint();
}

void ParamKnob::mouseDrag(const juce::MouseEvent& e)
{
    if (! dragging) return;
    const float y = inner(e).y;
    const bool fine = e.mods.isShiftDown();
    if (fine != fineMode) startDrag(y, fine);                       // re-anchor: no jump when Shift changes
    const float travel = float(shell::dragTravel(id)) * (fine ? 10.f : 1.f);
    const float n = juce::jlimit(0.f, 1.f, dragStartNorm + (dragY - y) / travel);
    ctx.p.setNorm(id, n);
    norm = ctx.p.getNorm(id);
    text = ctx.p.valueText(id);
    repaint();
}

void ParamKnob::mouseUp(const juce::MouseEvent&)
{
    if (! dragging) return;
    dragging = false;
    ctx.p.endGesture(id);
    repaint();
}

void ParamKnob::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (e.mods.isCommandDown() || e.mods.isAltDown()) return;
    ctx.p.resetToDefaultAsGesture(id);
}

void ParamKnob::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const float d = std::fabs(w.deltaY) > std::fabs(w.deltaX) ? w.deltaY : -w.deltaX;
    if (d == 0.f) return;
    const int dir = (d > 0.f) != w.isReversed ? 1 : -1;
    ctx.p.setPlainAsGesture(id, shell::stepPlain(id, ctx.p.getPlain(id), dir, e.mods.isShiftDown()));
}

bool ParamKnob::keyPressed(const juce::KeyPress& k)
{
    const bool fine = k.getModifiers().isShiftDown();
    if (k.isKeyCode(juce::KeyPress::upKey) || k.isKeyCode(juce::KeyPress::rightKey)) {
        ctx.p.setPlainAsGesture(id, shell::stepPlain(id, ctx.p.getPlain(id), +1, fine)); return true;
    }
    if (k.isKeyCode(juce::KeyPress::downKey) || k.isKeyCode(juce::KeyPress::leftKey)) {
        ctx.p.setPlainAsGesture(id, shell::stepPlain(id, ctx.p.getPlain(id), -1, fine)); return true;
    }
    if (k.isKeyCode(juce::KeyPress::deleteKey) || k.isKeyCode(juce::KeyPress::backspaceKey)) { ctx.p.resetToDefaultAsGesture(id); return true; }
    if (k.isKeyCode(juce::KeyPress::returnKey) && ctx.overlay != nullptr) {
        ctx.overlay->openTypedEntry(juce::Rectangle<float>(c.x - 46.f, c.y - 10.f, 92.f, 20.f), id); return true;
    }
    return false;
}

// ---- SegmentedSwitch ----------------------------------------------------------------------------------------------------------
SegmentedSwitch::SegmentedSwitch(Ctx& cx, juce::StringArray l, std::function<int(const UiModel&)> s, std::function<void(int)> p,
                                 TextStyle st, float rad, std::vector<float> w)
    : Live(cx), labels(std::move(l)), selectedFn(std::move(s)), pickFn(std::move(p)), style(st), radius(rad), widths(std::move(w))
{
    setWantsKeyboardFocus(true);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void SegmentedSwitch::update(const UiModel& m)
{
    const int s = selectedFn(m);
    if (s != sel) { sel = s; repaint(); }
}

juce::Rectangle<float> SegmentedSwitch::segment(int i) const
{
    const auto inside = getLocalBounds().toFloat().reduced(1.f);
    if (widths.size() == size_t(labels.size())) {
        float x = inside.getX();
        for (int k = 0; k < i; ++k) x += widths[size_t(k)];
        return { x, inside.getY(), widths[size_t(i)], inside.getHeight() };
    }
    const float w = inside.getWidth() / float(labels.size());
    return { inside.getX() + w * float(i), inside.getY(), w, inside.getHeight() };
}

void SegmentedSwitch::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    juce::Path clip;
    clip.addRoundedRectangle(b.reduced(1.f), juce::jmax(0.f, radius - 1.f));
    for (int i = 0; i < labels.size(); ++i) {
        const auto s = segment(i);
        if (i == sel) {
            juce::Graphics::ScopedSaveState ss(g);
            g.reduceClipRegion(clip);
            g.setColour(colour::white);
            g.fillRect(s);
        }
        g.setColour(i == sel ? colour::ground : colour::grey);
        Fonts::get().drawInBox(g, style, labels[i], s, 0);
    }
    g.setColour(colour::dim);
    g.drawRoundedRectangle(b.reduced(0.5f), radius, 1.f);
    if (hasKeyboardFocus(false)) drawFocusRing(g, b.expanded(2.f), radius + 2.f);
}

void SegmentedSwitch::mouseDown(const juce::MouseEvent& e)
{
    for (int i = 0; i < labels.size(); ++i)
        if (segment(i).contains(e.position)) { pickFn(i); return; }
}

bool SegmentedSwitch::keyPressed(const juce::KeyPress& k)
{
    const int n = labels.size();
    if (k.isKeyCode(juce::KeyPress::leftKey)) { pickFn(juce::jmax(0, (sel < 0 ? 0 : sel) - 1)); return true; }
    if (k.isKeyCode(juce::KeyPress::rightKey)) { pickFn(juce::jmin(n - 1, (sel < 0 ? -1 : sel) + 1)); return true; }
    if (k.isKeyCode(juce::KeyPress::spaceKey) || k.isKeyCode(juce::KeyPress::returnKey)) { pickFn(((sel < 0 ? -1 : sel) + 1) % n); return true; }
    return false;
}

// ---- TextControl --------------------------------------------------------------------------------------------------------------
TextControl::TextControl(Ctx& cx, juce::String l, Look lk, std::function<void()> ck, TextStyle st)
    : Live(cx), label(std::move(l)), look(lk), click(std::move(ck)), style(st)
{
    setWantsKeyboardFocus(true);
    setMouseCursor(look == Look::dashedBox && click == nullptr ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::PointingHandCursor);
}

void TextControl::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    const auto& f = Fonts::get();
    if (look == Look::link) {
        g.setColour(hovered ? colour::red : colour::white);
        f.drawInBox(g, style, label, b.withTrimmedBottom(3.f), -1);
        g.setColour(colour::tin);
        g.fillRect(b.getX(), b.getBottom() - 1.f, b.getWidth(), 1.f);
    } else if (look == Look::dashedBox) {
        juce::Path p;
        p.addRoundedRectangle(b.reduced(0.5f), 6.f);
        const float dashes[] = { 3.f, 3.f };
        juce::PathStrokeType(1.f).createDashedStroke(p, p, dashes, 2);
        g.setColour(hovered ? colour::grey : colour::staffLine);
        g.fillPath(p);
        // the arrow icon (viewBox 0 0 12 12: M2 10 L10 2 M5 2 h5 v5) and the label after a 6 pt gap
        const float tw = f.width(style, label);
        const float x0 = b.getCentreX() - (10.f + 6.f + tw) * 0.5f;
        const float iy = b.getCentreY() - 5.f;
        juce::Path arrow;
        const float s = 10.f / 12.f;
        arrow.startNewSubPath(x0 + 2 * s, iy + 10 * s); arrow.lineTo(x0 + 10 * s, iy + 2 * s);
        arrow.startNewSubPath(x0 + 5 * s, iy + 2 * s); arrow.lineTo(x0 + 10 * s, iy + 2 * s); arrow.lineTo(x0 + 10 * s, iy + 7 * s);
        g.setColour(colour::white);
        g.strokePath(arrow, juce::PathStrokeType(1.4f * s));
        f.draw(g, style, label, x0 + 16.f, f.baselineInBox(style, b), -1);
    } else {
        g.setColour(hovered ? colour::hover : colour::ground);
        g.fillRoundedRectangle(b.reduced(0.5f), 6.f);
        g.setColour(colour::white);
        g.drawRoundedRectangle(b.reduced(0.5f), 6.f, 1.f);
        f.drawInBox(g, style, label, b, 0);
    }
    if (hasKeyboardFocus(false)) drawFocusRing(g, b.expanded(2.f), 7.f);
}

void TextControl::mouseDown(const juce::MouseEvent&) { dragStarted = false; }

void TextControl::mouseDrag(const juce::MouseEvent& e)
{
    if (onDragOut && ! dragStarted && e.getDistanceFromDragStart() > 4) { dragStarted = true; onDragOut(); }
}

void TextControl::mouseUp(const juce::MouseEvent& e)
{
    if (! dragStarted && click && getLocalBounds().contains(e.getPosition())) click();
    dragStarted = false;
}

bool TextControl::keyPressed(const juce::KeyPress& k)
{
    if ((k.isKeyCode(juce::KeyPress::returnKey) || k.isKeyCode(juce::KeyPress::spaceKey)) && click) { click(); return true; }
    return false;
}

} // namespace ui
} // namespace rm
