// ROCK-MATE editor — see Faceplate.h. Geometry, colours and drawing follow Faceplate.dc.html line for line.
#include "Faceplate.h"
#include <cmath>

namespace rm {
namespace ui {

namespace {
constexpr float kPi = 3.14159265358979f;
const juce::Colour kMane { 0xff8a8883 };
const juce::Colour kMaker { 0xff76746f };

juce::Point<float> polar(juce::Point<float> c, float radius, float degrees)
{
    const float a = degrees * kPi / 180.f;
    return { c.x + radius * std::sin(a), c.y - radius * std::cos(a) };
}

juce::Point<float> shrink(juce::Point<float> a, juce::Point<float> b, float r)
{
    const float d = a.getDistanceFrom(b);
    return d <= 0.f ? a : a + (b - a) * (r / d);
}

void svgText(juce::Graphics& g, Face f, float size, float lsPx, const juce::String& t, float x, float y, juce::Colour c, int align = 0)
{
    g.setColour(c);
    Fonts::get().draw(g, TextStyle { f, size, lsPx / size, false }, t, x, y, align);
}

// the stave box's top corner where the thick line from its letter lands
juce::Point<float> boxAnchor(int r)
{
    const float bx = face::kBox[r][0], by = face::kBox[r][1];
    return { r < 3 ? bx + kBoxW - 24.f : bx + 24.f, by };
}

void drawFaceKnobBody(juce::Graphics& g, juce::Point<float> c, float r)
{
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
}
} // namespace

// ---- FaceStatic ------------------------------------------------------------------------------------------------------------------
FaceStatic::FaceStatic()
{
    setInterceptsMouseClicks(false, false);
    setBufferedToImage(true);          // painted once per scale (master PF03)
    setOpaque(true);                   // with the tin under it: an opaque cached copy, and nothing painted beneath it
}

void FaceStatic::paint(juce::Graphics& g)
{
    paintTin(g, { -6.f, -6.f });
    const juce::Colour W = colour::white;
    // rules (the faceplate's two black bars, here white)
    g.setColour(W);
    g.fillRect(24.f, 104.f - 1.5f, 700.f, 3.f);
    g.fillRect(24.f, 110.f - 0.4f, 700.f, 0.8f);
    g.fillRect(24.f, 520.f - 1.5f, 700.f, 3.f);
    g.fillRect(24.f, 654.f - 0.4f, 700.f, 0.8f);
    svgText(g, Face::thin, 52.f, 1.f, "ROCK-MATE", 328.f, 92.f, colour::red);
    svgText(g, Face::medium, 12.f, 1.5f, "RHYTHM MACHINE", 640.f, 92.f, W);
    svgText(g, Face::heavy, 15.f, 0.5f, "TEMPO", 134.f, 134.f, W);
    svgText(g, Face::heavy, 15.f, 0.5f, "RHYTHM", 328.f, 134.f, W);
    svgText(g, Face::heavy, 15.f, 0.5f, juce::String::fromUTF8("SW\xC2\xB7VOL"), 522.f, 134.f, W);
    svgText(g, Face::semi, 8.f, 1.f, "SLOW", 92.f, 150.f, colour::grey);
    svgText(g, Face::semi, 8.f, 1.f, "QUICK", 178.f, 150.f, colour::grey);
    svgText(g, Face::semi, 8.f, 1.f, "OFF", 482.f, 150.f, colour::grey);
    svgText(g, Face::semi, 8.f, 1.f, "MAX", 562.f, 150.f, colour::grey);
    // the RHYTHM mane
    g.setColour(kMane);
    for (int i = 0; i <= 12; ++i) {
        const float an = -60.f + float(i) * 10.f;
        g.drawLine({ polar(face::kDial, 50.f, an), polar(face::kDial, 64.f, an) }, 1.f);
    }
    // the thin arc of lines joining the letter circles
    g.setColour(colour::staffLine);
    for (int i = 0; i < 5; ++i) {
        const auto a = shrink(face::letterCentre(i), face::letterCentre(i + 1), 10.f);
        const auto z = shrink(face::letterCentre(i + 1), face::letterCentre(i), 10.f);
        g.drawLine({ a, z }, 1.f);
    }
    svgText(g, Face::bold, 10.f, 1.f, "START", 664.f, 130.f, W);
    svgText(g, Face::bold, 10.f, 1.f, "STOP", 664.f, 142.f, W);
    svgText(g, Face::bold, 10.f, 1.f, "SOLO", 664.f, 264.f, W);
    g.setColour(W);
    for (auto q : { std::pair<float, float>(272.f, 284.f), { 334.f, 348.f }, { 398.f, 412.f } })
        g.fillRect(664.f - 1.5f, q.first, 3.f, q.second - q.first);
    // header and footer captions
    const auto& f = Fonts::get();
    g.setColour(colour::grey);
    f.drawInBox(g, style::lbl(9.f), "RECORDMIXDIE", { 24.f, 21.f, 200.f, 10.f }, -1);
    f.drawInBox(g, style::lbl(10.f), "clock", { 30.f, 670.5f, 40.f, 11.f }, -1);
    f.drawInBox(g, style::lbl(10.f), "bank", { 226.8f, 670.5f, 40.f, 11.f }, -1);
    g.setColour(kMaker);
    f.drawInBox(g, style::lbl(8.5f), juce::String::fromUTF8("RECORDMIXDIE \xC2\xB7 after the P48B rhythm machine \xC2\xB7 Tokyo 1966"),
                { 0.f, 708.f, 748.f, 9.f }, 0);
}

// ---- RhythmSelector ----------------------------------------------------------------------------------------------------------------
RhythmSelector::RhythmSelector(Ctx& c) : Live(c)
{
    setBounds(200, 128, 282, 326);
    setWantsKeyboardFocus(true);
    setTitle("RHYTHM");
}

float RhythmSelector::targetAngle(int r)
{
    const float lx = face::kLetter[r][0], ly = face::kLetter[r][1];
    return std::atan2(lx, -ly) * 180.f / kPi;
}

void RhythmSelector::update(const UiModel& m)
{
    if (m.rhythm == rhythm) return;
    const bool first = rhythm < 0;
    rhythm = m.rhythm;
    fromAngle = shownAngle;
    toAngle = targetAngle(rhythm);
    if (first) { shownAngle = toAngle; repaint(); return; }
    animStart = juce::Time::getMillisecondCounterHiRes();
    startTimerHz(60);
    repaint();
}

void RhythmSelector::timerCallback()
{
    const double t = juce::jlimit(0.0, 1.0, (juce::Time::getMillisecondCounterHiRes() - animStart) / 140.0);
    const float e = float(1.0 - std::pow(1.0 - t, 3.0));           // ease out
    shownAngle = fromAngle + (toAngle - fromAngle) * e;
    if (t >= 1.0) { shownAngle = toAngle; stopTimer(); }
    repaint(juce::Rectangle<int>(int(face::kDial.x) - 48 - getX(), int(face::kDial.y) - 48 - getY(), 96, 96));
}

void RhythmSelector::paint(juce::Graphics& g)
{
    absolute(g);
    const bool focused = hasKeyboardFocus(false);
    // everything but the pointer, from an image per selection (the pointer touches only the dial's body, drawn before it,
    // so drawing it over the image gives what direct drawing gives)
    sprites.draw(g, SpriteKey().add(std::uint64_t(rhythm + 1)).add(focused), getBounds(), [this, focused](juce::Graphics& ig) {
        // thick lines from each letter to its stave box (selected: white, 3 pt)
        for (int i = 0; i < 6; ++i) {
            const bool sel = i == rhythm;
            const auto c = face::letterCentre(i);
            const auto t = boxAnchor(i);
            ig.setColour(sel ? colour::white : kMane);
            ig.drawLine({ shrink(c, t, 10.f), t }, sel ? 3.f : 2.2f);
        }
        // the dial: body without a white pointer
        drawFaceKnobBody(ig, face::kDial, 46.f);
        // letter circles
        for (int i = 0; i < 6; ++i) {
            const bool sel = i == rhythm;
            const auto c = face::letterCentre(i);
            ig.setColour(sel ? colour::tin : colour::ground);
            ig.fillEllipse(c.x - 10.f, c.y - 10.f, 20.f, 20.f);
            ig.setColour(sel ? colour::tin : colour::white);
            ig.drawEllipse(c.x - 10.f, c.y - 10.f, 20.f, 20.f, 1.4f);
            svgText(ig, Face::bold, 11.f, 0.f, juce::String::charToString(juce::juce_wchar('A' + i)), c.x, c.y + 4.f, juce::Colours::white);
        }
        if (focused) drawFocusRing(ig, { face::kDial.x - 50.f, face::kDial.y - 50.f, 100.f, 100.f }, 50.f);
    });
    // the red pointer at the selected letter (animated)
    if (g.clipRegionIntersects(juce::Rectangle<int>(int(face::kDial.x) - 46, int(face::kDial.y) - 46, 92, 92))) {
        juce::Path ptr;
        ptr.startNewSubPath(polar(face::kDial, 26.f, shownAngle));
        ptr.lineTo(polar(face::kDial, 43.f, shownAngle));
        g.setColour(colour::red);
        g.strokePath(ptr, juce::PathStrokeType(3.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}

int RhythmSelector::letterAt(juce::Point<float> p) const
{
    for (int i = 0; i < 6; ++i) if (p.getDistanceFrom(face::letterCentre(i)) <= 12.f) return i;
    return -1;
}

bool RhythmSelector::hitTest(int x, int y)
{
    const juce::Point<float> p(float(x + getX()), float(y + getY()));
    return letterAt(p) >= 0 || p.getDistanceFrom(face::kDial) <= 48.f;
}

void RhythmSelector::select(int r) { ctx.p.setPlainAsGesture(kRhythm, double(juce::jlimit(0, 5, r))); }

void RhythmSelector::mouseDown(const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    const int l = letterAt(inner(e));
    if (l >= 0) { select(l); return; }
    dragging = true;
    dragY = inner(e).y;
    dragStartRhythm = ctx.p.getIndex(kRhythm);
}

void RhythmSelector::mouseDrag(const juce::MouseEvent& e)
{
    if (! dragging) return;
    const int steps = int(std::floor((dragY - inner(e).y) / 24.f + 0.5f));     // 24 pt per position
    const int r = juce::jlimit(0, 5, dragStartRhythm + steps);
    if (r != ctx.p.getIndex(kRhythm)) select(r);
}

void RhythmSelector::mouseUp(const juce::MouseEvent& e)
{
    if (! dragging) return;
    dragging = false;
    if (e.getDistanceFromDragStart() < 3 && ! e.mouseWasDraggedSinceMouseDown())
        select((ctx.p.getIndex(kRhythm) + 1) % 6);                                // a click on the dial steps
}

void RhythmSelector::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    const float d = std::fabs(w.deltaY) > std::fabs(w.deltaX) ? w.deltaY : -w.deltaX;
    if (d == 0.f) return;
    select(ctx.p.getIndex(kRhythm) + (((d > 0.f) != w.isReversed) ? 1 : -1));
}

bool RhythmSelector::keyPressed(const juce::KeyPress& k)
{
    if (k.isKeyCode(juce::KeyPress::rightKey) || k.isKeyCode(juce::KeyPress::upKey)) { select(ctx.p.getIndex(kRhythm) + 1); return true; }
    if (k.isKeyCode(juce::KeyPress::leftKey) || k.isKeyCode(juce::KeyPress::downKey)) { select(ctx.p.getIndex(kRhythm) - 1); return true; }
    const auto ch = juce::CharacterFunctions::toUpperCase(k.getTextCharacter());
    if (ch >= 'A' && ch <= 'F') { select(int(ch - 'A')); return true; }
    return false;
}

// ---- StaveBox ----------------------------------------------------------------------------------------------------------------------
StaveBox::StaveBox(Ctx& c, int rhythmIndex) : Live(c), r(rhythmIndex)
{
    const float bx = face::kBox[r][0], by = face::kBox[r][1];
    setBounds(juce::Rectangle<float>(bx - 26.f, by - 16.f, kBoxW + 30.f, kBoxH + 20.f).getSmallestIntegerContainer());
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setTitle(juce::String("Rhythm ") + char('A' + r));
}

void StaveBox::update(const UiModel& m)
{
    const Pattern& p = m.patternFor(r);
    const bool sel = m.rhythm == r;
    const bool lv = sel && m.live;
    const int st = lv ? m.d.step : -1;
    const bool acc = m.showAccents(r);
    if (! valid || ! shell::samePattern(p, pattern) || sel != selected || lv != live || acc != accents) {
        pattern = p;
        selected = sel;
        live = lv;
        step = st;
        accents = acc;
        valid = true;
        repaint();
    } else if (st != step) {
        // only the playhead and the red notes move: repaint the old and the new step's strips, not the whole box
        const int n = juce::jlimit(1, kMaxSteps, int(pattern.length));
        for (int i : { step, st }) {
            if (i < 0 || i >= n) continue;
            const float x = staveStepX(face::kBox[r][0], pattern, i);
            repaint(juce::Rectangle<float>(x - 8.f, float(getY()), 18.f, float(getHeight()))
                        .translated(float(-getX()), float(-getY())).getSmallestIntegerContainer());
        }
        step = st;
    }
}

void StaveBox::paint(juce::Graphics& g)
{
    absolute(g);
    StaveDraw s;
    s.bx = face::kBox[r][0];
    s.by = face::kBox[r][1];
    s.pattern = &pattern;
    s.letter = char('A' + r);
    s.selected = selected;
    s.live = live;
    s.currentStep = step;
    s.accents = accents;
    SpriteKey k;
    k.add(pattern.length).add(pattern.stepsPerBeat).add(selected).add(live).add(std::uint64_t(step + 1)).add(accents);
    for (int v = 0; v < kMaxVoices; ++v) k.add(pattern.hits[v]);
    sprites.draw(g, k, getBounds(), [&s](juce::Graphics& ig) { drawStaveBox(ig, s); });
}

void StaveBox::mouseDown(const juce::MouseEvent&) { ctx.p.setPlainAsGesture(kRhythm, double(r)); }

// ---- RoundButton -------------------------------------------------------------------------------------------------------------------
RoundButton::RoundButton(Ctx& c, Kind k) : Live(c), kind(k)
{
    setBounds(kind == Kind::startStop ? juce::Rectangle<int>(638, 144, 52, 52) : juce::Rectangle<int>(638, 200, 52, 52));
    setWantsKeyboardFocus(true);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setTitle(kind == Kind::startStop ? "START STOP" : "SOLO");
}

void RoundButton::update(const UiModel& m)
{
    const bool o = kind == Kind::startStop ? m.idx(kRun) == 1 : m.solo;
    if (o != on) { on = o; repaint(); }
}

bool RoundButton::hitTest(int x, int y)
{
    return juce::Point<float>(float(x), float(y)).getDistanceFrom({ 26.f, 26.f }) <= 22.f;
}

void RoundButton::paint(juce::Graphics& g)
{
    absolute(g);
    const bool focused = hasKeyboardFocus(false);
    const auto key = SpriteKey().add(std::uint64_t(kind == Kind::startStop)).add(on).add(focused);
    sprites.draw(g, key, getBounds(), [this, focused](juce::Graphics& ig) {
        const juce::Rectangle<float> b = kind == Kind::startStop ? juce::Rectangle<float>(644.f, 150.f, 40.f, 40.f)
                                                                  : juce::Rectangle<float>(644.f, 206.f, 40.f, 40.f);
        if (kind == Kind::startStop) {
            ig.setColour(on ? juce::Colour(0xffd22630) : juce::Colour(0xff7a1a1e));
            ig.fillEllipse(b);
            ig.setColour(juce::Colour(0xff2a0a0b));
            ig.drawEllipse(b, 2.f);
        } else {
            if (on) {   // a red glow around the held SOLO
                for (int i = 3; i >= 1; --i) {
                    ig.setColour(colour::red.withAlpha(0.12f * float(4 - i)));
                    ig.drawEllipse(b.expanded(2.f * float(i)), 2.f);
                }
            }
            ig.setColour(on ? juce::Colours::white : juce::Colour(0xffdad8d2));
            ig.fillEllipse(b);
            ig.setColour(on ? colour::red : juce::Colour(0xff55534f));
            ig.drawEllipse(b, on ? 3.f : 2.f);
        }
        if (focused) drawFocusRing(ig, b.expanded(4.f), 24.f);
    });
}

void RoundButton::mouseDown(const juce::MouseEvent&)
{
    if (kind == Kind::startStop) ctx.p.toggleRun();
    else { held = true; ctx.p.setSoloHeld(true); }
}

void RoundButton::mouseUp(const juce::MouseEvent&)
{
    if (kind == Kind::solo && held) { held = false; ctx.p.setSoloHeld(false); }
}

bool RoundButton::keyPressed(const juce::KeyPress& k)
{
    if (! (k.isKeyCode(juce::KeyPress::spaceKey) || k.isKeyCode(juce::KeyPress::returnKey))) return false;
    if (kind == Kind::startStop) ctx.p.toggleRun();
    else if (! held) { held = true; ctx.p.setSoloHeld(true); }
    return true;
}

bool RoundButton::keyStateChanged(bool isKeyDown)
{
    if (kind == Kind::solo && held && ! isKeyDown && ! juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::spaceKey)
        && ! juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::returnKey)) {
        held = false;
        ctx.p.setSoloHeld(false);
        return true;
    }
    return false;
}

void RoundButton::focusLost(FocusChangeType)
{
    if (kind == Kind::solo && held) { held = false; ctx.p.setSoloHeld(false); }
    repaint();
}

// ---- SoloRateBox --------------------------------------------------------------------------------------------------------------------
SoloRateBox::SoloRateBox(Ctx& c, int index) : Live(c), i(index)
{
    setBounds(632, 282 + 64 * i, 64, 54);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setTitle(juce::String("SOLO RATE ") + (i == 0 ? "QUARTER" : (i == 1 ? "EIGHTH" : "SIXTEENTH")));
}

void SoloRateBox::update(const UiModel& m)
{
    const int s = m.idx(kSoloRate);
    if (s != sel || m.solo != held) { sel = s; held = m.solo; repaint(); }
}

void SoloRateBox::paint(juce::Graphics& g)
{
    absolute(g);
    const bool selected = sel == i;
    const bool h = held;
    sprites.draw(g, SpriteKey().add(selected).add(h), getBounds(), [this, selected, h](juce::Graphics& ig) { drawSoloBox(ig, i, selected, h); });
}

void SoloRateBox::mouseDown(const juce::MouseEvent&) { ctx.p.setPlainAsGesture(kSoloRate, double(i)); }

// ---- MatrixBand ---------------------------------------------------------------------------------------------------------------------
MatrixBand::MatrixBand(Ctx& c) : Live(c)
{
    setBounds(30, 530, 688, 120);           // the four rows (530..630) and the strip under them (636..648)
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setTitle("DIODE MATRIX");
}

juce::Rectangle<float> MatrixBand::padRect(int v) const { return PadView::padRect(v); }

juce::Rectangle<float> MatrixBand::cellRect(int v, int s) const
{
    const float w = (546.f - 2.f * float(n - 1)) / float(n);
    return { 112.f + float(s) * (w + 2.f), rowY(v), w, 22.f };
}

void MatrixBand::update(const UiModel& m)
{
    const Pattern& p = m.solo ? m.patternFor(m.rhythm) : m.patternFor(m.rhythm);   // the matrix edits ROM/USER, never the fill
    const int c = m.live ? m.d.step : -1;
    bool all = ! initialised || ! shell::samePattern(p, pattern);
    for (int v = 0; v < numVoices(); ++v) all = all || m.notes[v] != notes[v];
    if (all) {
        pattern = p;
        n = juce::jlimit(1, kMaxSteps, int(p.length));
        b = juce::jmax(1, int(p.stepsPerBeat));
        for (int v = 0; v < numVoices(); ++v) {
            notes[v] = m.notes[v];
            outTexts[size_t(v)] = juce::String::fromUTF8("\xE2\x86\x92") + juce::String(v + 2) + " " + juce::String(shell::noteName(notes[v]));
        }
        initialised = true;
        cur = c;
        repaint();
    } else if (c != cur) {
        for (int s : { cur, c })
            if (s >= 0 && s < n) repaint(columnArea(s).translated(-30, -530));
        cur = c;
    }
    letter = m.rhythm;
    bank = m.bank;
    userEdited = m.edited[m.rhythm];
    const int ur = ctx.p.undoResetRhythm();
    const auto now = juce::Time::getMillisecondCounter();
    undoAvailable = ur == m.rhythm && now < undoUntil;
    if (notice.isNotEmpty() && now >= noticeUntil) notice.clear();
    const auto st = stripState();
    if (! stripValid || st != lastStrip) refreshStrip();
}

juce::Rectangle<int> MatrixBand::columnArea(int s) const
{
    // the four cells of a column draw within their own rectangles (the stroke is inset by half its width), so their
    // smallest integer container holds the column and stays clear of the neighbours (2 pt gaps)
    return cellRect(0, s).getUnion(cellRect(numVoices() - 1, s)).getSmallestIntegerContainer();
}

void MatrixBand::drawColumn(juce::Graphics& g, int s, bool isCur) const
{
    for (int v = 0; v < numVoices(); ++v) {
        const auto cr = cellRect(v, s);
        g.setColour(isCur ? colour::cellCur : ((s / b) % 2 != 0 ? colour::cellB : colour::cellA));
        g.fillRoundedRectangle(cr, 3.f);
        g.setColour(isCur ? colour::cellCurLine : colour::cellLine);
        g.drawRoundedRectangle(cr.reduced(0.5f), 3.f, 1.f);
        const bool on = shell::hasHit(pattern, v, s);
        drawDiode(g, cr, on ? (isCur ? colour::red : colour::white) : colour::boxLine, 14.f, 8.f);
    }
}

void MatrixBand::paint(juce::Graphics& g)
{
    absolute(g);
    // Only what the clip touches is drawn, and the columns from images (per column and state): a step repaints two
    // columns; see SpriteCache.
    const auto& f = Fonts::get();
    for (int v = 0; v < numVoices(); ++v) {      // (the pads are their own components: PadView)
        const juce::Rectangle<float> outBox(666.f, rowY(v) + 4.5f, 52.f, 13.f);
        if (g.clipRegionIntersects(outBox.expanded(1.f).getSmallestIntegerContainer())) {
            g.setColour(colour::grey);
            f.drawInBox(g, style::mono(9.5f), outTexts[size_t(v)], outBox, 1);
        }
    }
    for (int s = 0; s < n; ++s) {
        const auto ca = columnArea(s);
        if (! g.clipRegionIntersects(ca)) continue;
        const bool isCur = s == cur;
        SpriteKey k;
        k.add(std::uint64_t(s)).add(std::uint64_t(n)).add(std::uint64_t(b)).add(isCur);
        for (int v = 0; v < numVoices(); ++v) k.add(shell::hasHit(pattern, v, s));
        columnSprites.draw(g, k, ca, [this, s, isCur](juce::Graphics& ig) { drawColumn(ig, s, isCur); });
    }
    // the strip: notice (left, red) and the reset / undo control (right); its hit area is kept whatever the clip
    const TextStyle strip = style::lbl(9.f);
    const bool stripVisible = g.clipRegionIntersects(juce::Rectangle<int>(112, 634, 606, 16));
    if (notice.isNotEmpty() && stripVisible) {
        g.setColour(colour::red);
        f.drawInBox(g, strip, notice, { 112.f, 636.f, 400.f, 11.f }, -1);
    }
    if (stripText.isNotEmpty() && stripVisible) {
        const float w = f.width(strip, stripText);
        const juce::Rectangle<float> r(718.f - w, 636.f, w, 11.f);
        const bool armed = juce::Time::getMillisecondCounter() < armedUntil;
        g.setColour(armed ? colour::red : (undoAvailable ? colour::white : colour::grey));
        f.drawInBox(g, strip, stripText, r, -1);
        g.setColour(armed || undoAvailable ? colour::tin : colour::dim);
        g.fillRect(r.getX(), r.getBottom() + 1.f, w - strip.tracking * strip.size, 1.f);
    }
}

void MatrixBand::refreshStrip()
{
    lastStrip = stripState();
    stripValid = true;
    stripText = resetText();
    resetHit = {};
    if (stripText.isNotEmpty()) {
        const float w = Fonts::get().width(style::lbl(9.f), stripText);
        resetHit = juce::Rectangle<float>(718.f - w, 636.f, w, 11.f).expanded(4.f, 4.f);
    }
    repaint(0, 104, getWidth(), 16);
}

juce::String MatrixBand::resetText() const
{
    const juce::String l = juce::String::charToString(juce::juce_wchar('A' + letter));
    if (undoAvailable) return "USER " + l + juce::String::fromUTF8(" RESET TO ROM \xC2\xB7 UNDO");
    if (bank != 1 || ! userEdited) return {};
    if (juce::Time::getMillisecondCounter() < armedUntil) return "CLICK AGAIN TO RESET " + l;
    return "RESET " + l + " TO ROM";
}

std::array<juce::uint32, 7> MatrixBand::stripState() const
{
    // everything resetText() and the notice depend on
    const bool armed = juce::Time::getMillisecondCounter() < armedUntil;
    return { notice.isNotEmpty() ? noticeUntil : 0u, juce::uint32(undoAvailable), juce::uint32(letter), juce::uint32(bank),
             juce::uint32(userEdited), juce::uint32(armed), juce::uint32(notice.hashCode()) };
}

void MatrixBand::clickReset()
{
    const auto now = juce::Time::getMillisecondCounter();
    if (undoAvailable) {                                   // UNDO
        ctx.p.undoResetUserToRom();
        undoUntil = 0;
        undoAvailable = false;
    } else if (bank == 1 && userEdited) {
        if (now < armedUntil) {                            // confirmed
            armedUntil = 0;
            if (ctx.p.resetUserToRom(letter)) { undoUntil = now + 8000u; undoAvailable = true; userEdited = false; }
        } else {
            armedUntil = now + 3000u;                      // armed: click again within 3 s
        }
    }
    refreshStrip();
}

void MatrixBand::mouseDown(const juce::MouseEvent& e)
{
    const auto p = inner(e);
    if (! resetHit.isEmpty() && resetHit.contains(p)) { clickReset(); return; }
    if (e.mods.isPopupMenu()) {                            // right-click: arm the reset of the current USER letter
        if (bank == 1 && userEdited && juce::Time::getMillisecondCounter() >= armedUntil) clickReset();
        return;
    }
    for (int v = 0; v < numVoices(); ++v) {
        if (padRect(v).contains(p)) { ctx.p.padHit(v, 1.0f); return; }
        for (int s = 0; s < n; ++s)
            if (cellRect(v, s).contains(p)) {
                const auto r = ctx.p.matrixClick(v, s);
                if (r == shell::MatrixClick::showUserEdits) {
                    notice = "USER " + juce::String::charToString(juce::juce_wchar('A' + ctx.p.getIndex(kRhythm)))
                           + juce::String::fromUTF8(" HOLDS YOUR EDITS \xE2\x80\x94 SHOWN");
                    noticeUntil = juce::Time::getMillisecondCounter() + 3500u;
                    refreshStrip();
                }
                return;
            }
    }
}

// ---- PadView --------------------------------------------------------------------------------------------------------------------------
PadView::PadView(Ctx& c, int voice) : Live(c), v(voice), name(juce::String::fromUTF8(voiceInfo(voice).panelName))
{
    setBounds(padRect(v).expanded(1.f).getSmallestIntegerContainer());
    setOpaque(true);
    setInterceptsMouseClicks(false, false);
}

void PadView::update(const UiModel& m)
{
    // the engine's own envelope of the voice (UI06: truthful), quantised to 1/24 to avoid idle repaints; a strike shows at
    // once, the decay is followed at 30 Hz (every other tick of the editor's timer)
    ++ticks;
    const float e = m.engineRan ? juce::jlimit(0.f, 1.f, m.d.envelope[v] * 1.6f) : 0.f;
    const float q = std::round(e * 24.f) / 24.f;
    if (q > glow || (q < glow && (! m.fromTimer || (ticks & 1u) == 0u))) { glow = q; repaint(); }
}

void PadView::paint(juce::Graphics& g)
{
    absolute(g);
    const float gl = glow;
    sprites.draw(g, SpriteKey().add(std::uint64_t(std::lround(gl * 24.f))), getBounds(), [this, gl](juce::Graphics& ig) {
        ig.setColour(colour::ground);                       // the panel under the pad (opaque component)
        ig.fillRect(getBounds());
        const auto pr = padRect(v);
        ig.setColour(colour::ground.interpolatedWith(colour::tin, gl));
        ig.fillRoundedRectangle(pr.reduced(0.5f), 5.f);
        ig.setColour(colour::dim.interpolatedWith(colour::tin, gl));
        ig.drawRoundedRectangle(pr.reduced(0.5f), 5.f, 1.f);
        ig.setColour(gl > 0.5f ? juce::Colours::white : colour::white);
        Fonts::get().drawInBox(ig, TextStyle { Face::cond7, 10.f, 0.1f, true }, name, pr, 0);
    });
}

// ---- TempoReadout ----------------------------------------------------------------------------------------------------------------
juce::String TempoReadout::textFor(const UiModel& m)
{
    if (m.idx(kClock) == 0) return "TEMPO HOST " + juce::String(m.hostBpm, 1);
    // the beat's tempo: the clock is one step; a beat is stepsPerBeat steps (F: 3, so the beat is clock x 4/3 of a 16th's)
    const Pattern& p = m.patternFor(m.rhythm);
    double clockQuarterBpm = m.engineRan && m.d.freeBpm > 1.f ? double(m.d.freeBpm) : 0.0;
    if (clockQuarterBpm <= 0.0) {
        double v = 0.0;
        if (std::sscanf(shell::plainText(kTempo, m.plain(kTempo)).c_str(), "%lf", &v) == 1) clockQuarterBpm = v;
    }
    const double beat = clockQuarterBpm * 4.0 / double(juce::jmax(1, int(p.stepsPerBeat)));
    return "TEMPO " + juce::String(beat, 1) + " BPM";
}

void TempoReadout::update(const UiModel& m)
{
    // keyed on the figure as shown (0.1 BPM), not on the modelled tempo's tiny movements
    const bool host = m.idx(kClock) == 0;
    const double spb = double(juce::jmax(1, int(m.patternFor(m.rhythm).stepsPerBeat)));
    const std::array<double, 6> k { host ? 0.0 : 1.0, host ? std::round(m.hostBpm * 10.0) : 0.0,
                                    ! host && m.engineRan && m.d.freeBpm > 1.f ? std::round(double(m.d.freeBpm) * 40.0 / spb) : -1.0,
                                    host ? 0.0 : double(m.norm[kTempo]), spb, 0.0 };
    if (valid && k == key) return;
    key = k;
    valid = true;
    const auto t = textFor(m);
    if (t != text) { text = t; repaint(); }
}

void TempoReadout::paint(juce::Graphics& g)
{
    g.setColour(colour::grey);
    Fonts::get().drawInBox(g, style::mono(10.f), text, getLocalBounds().toFloat(), -1);
}

// ---- PanelView -------------------------------------------------------------------------------------------------------------------
template <typename T, typename... A>
T* PanelView::add(A&&... a)
{
    auto u = std::make_unique<T>(std::forward<A>(a)...);
    T* raw = u.get();
    addAndMakeVisible(*raw);
    lives.push_back(raw);
    owned.push_back(std::move(u));
    return raw;
}

PanelView::PanelView(Ctx& c, std::function<void()> openInside) : ctx(c)
{
    setSize(748, 748);
    setInterceptsMouseClicks(false, true);
    stat = std::make_unique<FaceStatic>();
    stat->setBounds(0, 0, 748, 748);
    addAndMakeVisible(*stat);
    for (int r = 0; r < 6; ++r) add<StaveBox>(ctx, r);
    rhythm = add<RhythmSelector>(ctx);
    auto* tempo = add<ParamKnob>(ctx, kTempo, ParamKnob::Look::faceTempo, face::kTempo, 40.f);
    tempo->setReadoutAt({ 134.f, 272.f });
    auto* vol = add<ParamKnob>(ctx, kVolume, ParamKnob::Look::faceVolume, face::kVolume, 40.f);
    vol->setReadoutAt({ 522.f, 272.f });
    add<RoundButton>(ctx, RoundButton::Kind::startStop);
    add<RoundButton>(ctx, RoundButton::Kind::solo);
    for (int i = 0; i < 3; ++i) add<SoloRateBox>(ctx, i);
    band = add<MatrixBand>(ctx);
    for (int v = 0; v < numVoices(); ++v) add<PadView>(ctx, v);      // over the band (opaque; clicks pass to the band)
    // footer
    const TextStyle seg = style::lbl(10.f);
    auto* clock = add<SegmentedSwitch>(ctx, juce::StringArray { "HOST SYNC", "FREE" },
                                       [](const UiModel& m) { return m.idx(kClock); },
                                       [this](int i) { ctx.p.setPlainAsGesture(kClock, double(i)); }, seg, 6.f,
                                       std::vector<float> { 75.94f, 44.28f });
    clock->setBounds(juce::Rectangle<float>(70.39f, 664.f, 122.22f, 24.f).toNearestInt());
    auto* bank = add<SegmentedSwitch>(ctx, juce::StringArray { "ROM", "USER" },
                                      [](const UiModel& m) { return m.idx(kBank); },
                                      [this](int i) { ctx.p.setPlainAsGesture(kBank, double(i)); }, seg, 6.f,
                                      std::vector<float> { 41.08f, 45.27f });
    bank->setBounds(juce::Rectangle<float>(260.73f, 664.f, 88.34f, 24.f).toNearestInt());
    auto* drag = add<TextControl>(ctx, "DRAG MIDI", TextControl::Look::dashedBox, nullptr, seg);
    drag->setBounds(juce::Rectangle<float>(383.27f, 664.f, 90.72f, 24.f).toNearestInt());
    drag->setTitle("DRAG MIDI: drag the pattern to a track as a one-bar MIDI clip");
    drag->onDragOut = [this, drag] {
        const juce::File f = ctx.p.writeMidiClipFile();
        if (f.existsAsFile())
            juce::DragAndDropContainer::performExternalDragDropOfFiles({ f.getFullPathName() }, false, drag);
    };
    add<TempoReadout>(ctx)->setBounds(juce::Rectangle<float>(508.17f, 669.5f, 112.f, 13.f).toNearestInt());
    auto* link = add<TextControl>(ctx, juce::String::fromUTF8("INSIDE THE TIN \xE2\x80\xBA"), TextControl::Look::link,
                                  std::move(openInside), seg);
    link->setBounds(juce::Rectangle<float>(632.36f, 669.f, 85.64f, 14.f).toNearestInt());
    // header
    preset = add<PresetBar>(ctx, juce::Rectangle<float>(376.36f, 14.f, 238.f, 24.f));
    add<OsButton>(ctx)->setBounds(juce::Rectangle<float>(620.36f, 14.f, 69.64f, 24.f).toNearestInt());
    add<BypassButton>(ctx)->setBounds(696, 14, 28, 24);
}

void PanelView::update(const UiModel& m)
{
    for (auto* l : lives) l->update(m);
}

} // namespace ui
} // namespace rm
