// ROCK-MATE editor — see Menus.h.
#include "Menus.h"

namespace rm {
namespace ui {

namespace {
const TextStyle kBoxStyle { Face::label, 10.5f, 0.14f, true };     // the preset box (Faceplate.dc.html: .lbl 10.5px)
const TextStyle kOsStyle { Face::label, 10.f, 0.14f, true };
const TextStyle kHeadStyle { Face::label, 8.5f, 0.14f, true };
juce::String os(int i) { return juce::String(1 << i) + juce::String::fromUTF8("\xC3\x97"); }   // "1×"
} // namespace

// ---- Overlay -------------------------------------------------------------------------------------------------------------------
Overlay::Overlay(Ctx& c) : Live(c)
{
    setWantsKeyboardFocus(true);
    setVisible(false);
}

Overlay::~Overlay() { editor.reset(); }

void Overlay::dismiss()
{
    if (editor != nullptr) { editor->removeListener(this); removeChildComponent(editor.get()); editor.reset(); }
    mode = Mode::closed;
    rows.clear();
    focus = -1;
    nameCommit = nullptr;
    setVisible(false);
}

void Overlay::openMenu(Mode m, juce::Rectangle<float> box, std::vector<Row> r)
{
    dismiss();
    mode = m;
    anchor = box;
    rows = std::move(r);
    contentHeight = 4.f;
    for (const auto& row : rows) contentHeight += rowHeight(row);
    const float below = float(getHeight()) - box.getBottom() - 12.f;
    panel = { box.getX(), box.getBottom(), box.getWidth(), juce::jmin(contentHeight + 4.f, below) };
    scroll = 0.f;
    focus = -1;
    for (int i = 0; i < int(rows.size()); ++i) if (rows[size_t(i)].current) focus = i;
    setVisible(true);
    toFront(true);
    grabKeyboardFocus();
    repaint();
}

void Overlay::openPresetMenu(juce::Rectangle<float> box)
{
    std::vector<Row> r;
    const auto cur = ctx.p.currentPreset();
    for (const auto& m : ctx.p.presetMenu()) {
        Row row;
        row.label = juce::String::fromUTF8(m.label.c_str());
        if (m.type == shell::MenuRow::Type::heading) row.kind = Row::heading;
        else if (m.type == shell::MenuRow::Type::emptyNote) row.kind = Row::note;
        else {
            row.current = m.ref == cur;
            const auto ref = m.ref;
            row.act = [this, ref] { ctx.p.loadPreset(ref); };
        }
        r.push_back(row);
    }
    openMenu(Mode::presetMenu, box, std::move(r));
}

void Overlay::openOsMenu(juce::Rectangle<float> box)
{
    std::vector<Row> r;
    auto section = [&](const char* head, int id, int count) {
        Row h; h.kind = Row::heading; h.label = head; r.push_back(h);
        for (int i = 0; i < count; ++i) {
            Row row;
            row.label = os(i);
            row.current = ctx.p.getIndex(id) == i;
            row.act = [this, id, i] { ctx.p.setPlainAsGesture(id, double(i)); };
            r.push_back(row);
        }
    };
    section("LIVE", kOsPlay, 3);
    section("RENDER", kOsRender, 4);
    openMenu(Mode::osMenu, box, std::move(r));
}

void Overlay::openTypedEntry(juce::Rectangle<float> area, int paramId)
{
    dismiss();
    mode = Mode::typedEntry;
    entryParam = paramId;
    editor = std::make_unique<juce::TextEditor>();
    editor->setFont(Fonts::get().font(Face::mono, 11.f));
    editor->setJustification(juce::Justification::centred);
    editor->setColour(juce::TextEditor::backgroundColourId, colour::ground);
    editor->setColour(juce::TextEditor::textColourId, colour::white);
    editor->setColour(juce::TextEditor::outlineColourId, colour::red);
    editor->setColour(juce::TextEditor::focusedOutlineColourId, colour::red);
    editor->setColour(juce::TextEditor::highlightColourId, colour::tin.withAlpha(0.5f));
    editor->setColour(juce::CaretComponent::caretColourId, colour::white);
    editor->setBorder(juce::BorderSize<int>(1));
    editor->setIndents(4, 3);
    editor->setText(ctx.p.entryText(paramId), false);
    editor->selectAll();
    editor->setBounds(area.getSmallestIntegerContainer());
    editor->addListener(this);
    addAndMakeVisible(*editor);
    setVisible(true);
    toFront(false);
    editor->grabKeyboardFocus();
}

void Overlay::openNameEntry(juce::Rectangle<float> box, const juce::String& initial, std::function<void(const juce::String&)> commit)
{
    dismiss();
    mode = Mode::nameEntry;
    nameCommit = std::move(commit);
    editor = std::make_unique<juce::TextEditor>();
    editor->setFont(Fonts::get().font(Face::label, 10.5f));
    editor->setColour(juce::TextEditor::backgroundColourId, colour::ground);
    editor->setColour(juce::TextEditor::textColourId, colour::white);
    editor->setColour(juce::TextEditor::outlineColourId, colour::red);
    editor->setColour(juce::TextEditor::focusedOutlineColourId, colour::red);
    editor->setColour(juce::TextEditor::highlightColourId, colour::tin.withAlpha(0.5f));
    editor->setColour(juce::CaretComponent::caretColourId, colour::white);
    editor->setIndents(8, 6);
    editor->setInputRestrictions(48);
    editor->setText(initial, false);
    editor->selectAll();
    editor->setBounds(box.getSmallestIntegerContainer());
    editor->addListener(this);
    addAndMakeVisible(*editor);
    setVisible(true);
    toFront(false);
    editor->grabKeyboardFocus();
}

void Overlay::textEditorReturnKeyPressed(juce::TextEditor& te)
{
    const juce::String t = te.getText();
    if (mode == Mode::typedEntry) {
        if (ctx.p.applyTypedText(entryParam, t)) dismiss();
        else { te.setColour(juce::TextEditor::outlineColourId, colour::grey); te.selectAll(); }   // not usable: stays open
    } else if (mode == Mode::nameEntry) {
        auto commit = nameCommit;
        dismiss();
        if (commit) commit(t);
    }
}

void Overlay::textEditorFocusLost(juce::TextEditor&)
{
    // an entry closes when it loses focus (a click elsewhere); nothing is applied
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<Overlay>(this)] {
        if (safe != nullptr && safe->editor != nullptr && ! safe->editor->hasKeyboardFocus(true)) safe->dismiss();
    });
}

int Overlay::rowAt(juce::Point<float> p) const
{
    if (! panel.contains(p)) return -1;
    float y = panel.getY() + 2.f - scroll;
    for (int i = 0; i < int(rows.size()); ++i) {
        const float h = rowHeight(rows[size_t(i)]);
        if (p.y >= y && p.y < y + h) return rows[size_t(i)].kind == Row::item ? i : -1;
        y += h;
    }
    return -1;
}

void Overlay::activate(int r)
{
    if (r < 0 || r >= int(rows.size()) || rows[size_t(r)].kind != Row::item) return;
    auto act = rows[size_t(r)].act;
    dismiss();
    if (act) act();
}

void Overlay::paint(juce::Graphics& g)
{
    if (mode != Mode::presetMenu && mode != Mode::osMenu) return;
    // the box and its menu as one outline (MN01)
    const juce::Rectangle<float> whole(anchor.getX(), anchor.getY(), anchor.getWidth(), panel.getBottom() - anchor.getY());
    g.setColour(colour::ground);
    g.fillRoundedRectangle(whole, 5.f);
    g.setColour(colour::dim);
    g.drawRoundedRectangle(whole.reduced(0.5f), 5.f, 1.f);
    g.drawLine(anchor.getX() + 6.f, anchor.getBottom(), anchor.getRight() - 6.f, anchor.getBottom(), 1.f);
    // the box's own content, unchanged, so the open menu reads as the box extended
    const auto& f = Fonts::get();
    if (mode == Mode::presetMenu) {
        g.setColour(colour::white);
        f.drawInBox(g, kBoxStyle, ctx.p.currentPresetName(), anchor.withTrimmedLeft(10.f), -1);
        g.setColour(colour::grey);
        drawCaret(g, { anchor.getRight() - 12.5f, anchor.getCentreY() }, false, 8.f);                              // up while open
    } else {
        g.setColour(colour::white);
        f.drawInBox(g, kOsStyle, OsButton::label(ctx.p.getIndex(kOsPlay), ctx.p.getIndex(kOsRender)), anchor, 0);
    }
    juce::Graphics::ScopedSaveState ss(g);
    g.reduceClipRegion(panel.reduced(1.f).toNearestInt());
    float y = panel.getY() + 2.f - scroll;
    const TextStyle itemStyle = mode == Mode::presetMenu ? kBoxStyle : kOsStyle;
    for (int i = 0; i < int(rows.size()); ++i) {
        const Row& r = rows[size_t(i)];
        const float h = rowHeight(r);
        const juce::Rectangle<float> rr(panel.getX() + 1.f, y, panel.getWidth() - 2.f, h);
        if (r.kind == Row::heading) {
            g.setColour(colour::boxLine);
            g.fillRect(rr.getX() + 6.f, rr.getY() + 3.f, rr.getWidth() - 12.f, 1.f);
            g.setColour(colour::grey);
            f.drawInBox(g, kHeadStyle, r.label, rr.withTrimmedLeft(8.f).withTrimmedTop(4.f), -1);
        } else if (r.kind == Row::note) {
            g.setColour(colour::legend);
            const auto lines = juce::StringArray::fromLines(r.label);
            for (int k = 0; k < lines.size(); ++k)
                f.drawInBox(g, kHeadStyle, lines[k], { rr.getX() + 8.f, rr.getY() + 2.f + 13.f * float(k), rr.getWidth() - 8.f, 13.f }, -1);
        } else {
            if (i == focus) { g.setColour(colour::hover); g.fillRect(rr.reduced(2.f, 1.f)); }
            if (r.current) { g.setColour(colour::red); g.fillRect(rr.getX() + 3.f, rr.getCentreY() - 3.f, 2.f, 6.f); }
            g.setColour(r.current ? colour::red : colour::white);
            f.drawInBox(g, itemStyle, r.label, rr.withTrimmedLeft(8.f), -1);
        }
        y += h;
    }
    if (contentHeight > panel.getHeight()) {   // a scroll indicator
        const float frac = panel.getHeight() / contentHeight;
        const float th = panel.getHeight() * frac, ty = panel.getY() + (panel.getHeight() - th) * (scroll / (contentHeight - panel.getHeight()));
        g.setColour(colour::dim);
        g.fillRoundedRectangle(panel.getRight() - 4.f, ty + 2.f, 2.f, th - 4.f, 1.f);
    }
}

void Overlay::mouseDown(const juce::MouseEvent& e)
{
    if (mode == Mode::typedEntry || mode == Mode::nameEntry) { dismiss(); return; }   // a click outside the field
    if (anchor.contains(e.position)) { dismiss(); return; }                             // the box again closes it
    const int r = rowAt(e.position);
    if (r >= 0) activate(r);
    else if (! panel.contains(e.position)) dismiss();                                   // outside: dismiss (MN03)
}

void Overlay::mouseMove(const juce::MouseEvent& e)
{
    const int r = rowAt(e.position);
    if (r != focus && r >= 0) { focus = r; repaint(); }
}

void Overlay::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    if (contentHeight <= panel.getHeight()) return;
    scroll = juce::jlimit(0.f, contentHeight - panel.getHeight(), scroll - w.deltaY * 60.f);
    repaint();
}

bool Overlay::keyPressed(const juce::KeyPress& k)
{
    if (k.isKeyCode(juce::KeyPress::escapeKey)) { dismiss(); return true; }
    if (mode != Mode::presetMenu && mode != Mode::osMenu) return false;
    auto move = [&](int d) {
        int i = focus;
        for (int n = 0; n < int(rows.size()); ++n) {
            i = (i + d + int(rows.size())) % int(rows.size());
            if (rows[size_t(i)].kind == Row::item) { focus = i; break; }
        }
        // keep the focused row in view
        float y = 2.f;
        for (int j = 0; j < focus; ++j) y += rowHeight(rows[size_t(j)]);
        if (y - scroll < 0.f) scroll = y;
        if (y + 22.f - scroll > panel.getHeight()) scroll = y + 22.f - panel.getHeight();
        repaint();
    };
    if (k.isKeyCode(juce::KeyPress::downKey)) { move(+1); return true; }
    if (k.isKeyCode(juce::KeyPress::upKey)) { move(-1); return true; }
    if (k.isKeyCode(juce::KeyPress::returnKey) || k.isKeyCode(juce::KeyPress::spaceKey)) { activate(focus); return true; }
    return true;
}

// ---- PresetBar -----------------------------------------------------------------------------------------------------------------
PresetBar::PresetBar(Ctx& c, juce::Rectangle<float> b) : Live(c)
{
    setBounds(b.getSmallestIntegerContainer());
    setWantsKeyboardFocus(true);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

// Faceplate.dc.html: ‹ 22 x 24, gap 6, name 150 x 24, gap 6, › 22 x 24, gap 6, floppy 26 x 24
juce::Rectangle<float> PresetBar::prev() const { return { 0.f, 0.f, 22.f, 24.f }; }
juce::Rectangle<float> PresetBar::name() const { return { 28.f, 0.f, 150.f, 24.f }; }
juce::Rectangle<float> PresetBar::next() const { return { 184.f, 0.f, 22.f, 24.f }; }
juce::Rectangle<float> PresetBar::disk() const { return { 212.f, 0.f, 26.f, 24.f }; }
juce::Rectangle<float> PresetBar::nameBox() const { return name().translated(float(getX()), float(getY())); }

void PresetBar::update(const UiModel& m)
{
    const bool expired = message.isNotEmpty() && juce::Time::getMillisecondCounter() > messageUntil;
    if (m.presetName != presetName || m.presetModified != modified || expired) {
        presetName = m.presetName;
        modified = m.presetModified;
        if (expired) message.clear();
        repaint();
    }
}

void PresetBar::showMessage(const juce::String& text, bool ok)
{
    message = text;
    messageOk = ok;
    messageUntil = juce::Time::getMillisecondCounter() + (ok ? 1600u : 3000u);
    repaint();
}

void PresetBar::startSave()
{
    if (ctx.overlay == nullptr) return;
    ctx.overlay->openNameEntry(nameBox(), ctx.p.suggestedUserPresetName(), [this](const juce::String& n) {
        const auto r = ctx.p.saveUserPreset(n);
        showMessage(r.message, r.ok);
    });
}

void PresetBar::paint(juce::Graphics& g)
{
    const auto& f = Fonts::get();
    auto box = [&](juce::Rectangle<float> r, bool filled) {
        g.setColour(filled ? colour::white : colour::ground);
        g.fillRoundedRectangle(r.reduced(0.5f), 5.f);
        g.setColour(filled ? colour::white : colour::dim);
        g.drawRoundedRectangle(r.reduced(0.5f), 5.f, 1.f);
    };
    const TextStyle arrow { Face::medium, 16.f, 0.f, false };
    box(prev(), false);
    box(next(), false);
    g.setColour(colour::grey);
    f.drawInBox(g, arrow, juce::String::fromUTF8("\xE2\x80\xB9"), prev(), 0);
    f.drawInBox(g, arrow, juce::String::fromUTF8("\xE2\x80\xBA"), next(), 0);
    box(name(), false);
    if (message.isNotEmpty()) {
        g.setColour(messageOk ? colour::white : colour::red);
        f.drawInBox(g, kBoxStyle, message, name().withTrimmedLeft(10.f), -1);
    } else {
        g.setColour(colour::white);
        juce::String label = presetName;
        f.drawInBox(g, kBoxStyle, label, name().withTrimmedLeft(10.f), -1);
        if (modified) {
            g.setColour(colour::red);
            f.draw(g, kBoxStyle, "*", name().getX() + 10.f + f.width(kBoxStyle, label) + 1.f, f.baselineInBox(kBoxStyle, name()), -1);
        }
    }
    g.setColour(colour::grey);
    drawCaret(g, { name().getRight() - 12.5f, name().getCentreY() }, true, 8.f);
    const bool saved = message.isNotEmpty() && messageOk;
    box(disk(), saved);
    const auto icon = floppyIcon(juce::Rectangle<float>(13.f, 13.f).withCentre(disk().getCentre()));
    g.setColour(saved ? colour::ground : colour::white);
    g.strokePath(icon, juce::PathStrokeType(1.2f * 13.f / 14.f));
    const float s = 13.f / 14.f;
    const auto ib = juce::Rectangle<float>(13.f, 13.f).withCentre(disk().getCentre());
    g.fillRect(ib.getX() + 4.f * s, ib.getY() + 1.5f * s, 5.f * s, 3.5f * s);
    if (hasKeyboardFocus(false)) drawFocusRing(g, name().expanded(2.f), 6.f);
}

void PresetBar::mouseDown(const juce::MouseEvent& e)
{
    if (prev().contains(e.position)) ctx.p.stepPreset(-1);
    else if (next().contains(e.position)) ctx.p.stepPreset(+1);
    else if (name().contains(e.position) && ctx.overlay != nullptr) ctx.overlay->openPresetMenu(nameBox());
    else if (disk().contains(e.position)) startSave();
}

bool PresetBar::keyPressed(const juce::KeyPress& k)
{
    if (k.isKeyCode(juce::KeyPress::leftKey)) { ctx.p.stepPreset(-1); return true; }
    if (k.isKeyCode(juce::KeyPress::rightKey)) { ctx.p.stepPreset(+1); return true; }
    if ((k.isKeyCode(juce::KeyPress::returnKey) || k.isKeyCode(juce::KeyPress::downKey)) && ctx.overlay != nullptr) {
        ctx.overlay->openPresetMenu(nameBox()); return true;
    }
    return false;
}

// ---- OS, bypass ---------------------------------------------------------------------------------------------------------------
OsButton::OsButton(Ctx& c) : Live(c)
{
    setWantsKeyboardFocus(true);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

juce::String OsButton::label(int p, int r) { return "OS " + os(p) + juce::String::fromUTF8(" \xC2\xB7 ") + os(r); }

void OsButton::update(const UiModel& m)
{
    if (m.idx(kOsPlay) != play || m.idx(kOsRender) != render) { play = m.idx(kOsPlay); render = m.idx(kOsRender); repaint(); }
}

void OsButton::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setColour(colour::dim);
    g.drawRoundedRectangle(b.reduced(0.5f), 5.f, 1.f);
    g.setColour(colour::white);
    Fonts::get().drawInBox(g, kOsStyle, label(juce::jmax(0, play), juce::jmax(0, render)), b, 0);
    if (hasKeyboardFocus(false)) drawFocusRing(g, b.expanded(2.f), 6.f);
}

void OsButton::mouseDown(const juce::MouseEvent&)
{
    if (ctx.overlay != nullptr) ctx.overlay->openOsMenu(getBounds().toFloat());
}

bool OsButton::keyPressed(const juce::KeyPress& k)
{
    if ((k.isKeyCode(juce::KeyPress::returnKey) || k.isKeyCode(juce::KeyPress::downKey)) && ctx.overlay != nullptr) {
        ctx.overlay->openOsMenu(getBounds().toFloat()); return true;
    }
    return false;
}

BypassButton::BypassButton(Ctx& c) : Live(c)
{
    setWantsKeyboardFocus(true);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setTitle("Bypass");
}

void BypassButton::update(const UiModel& m)
{
    if (m.idx(kBypass) != on) { on = m.idx(kBypass); repaint(); }
}

void BypassButton::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setColour(on == 1 ? colour::tin : colour::dim);
    g.drawRoundedRectangle(b.reduced(0.5f), 5.f, 1.f);
    g.setColour(on == 1 ? colour::red : colour::white);
    g.strokePath(powerIcon(juce::Rectangle<float>(12.f, 12.f).withCentre(b.getCentre())),
                 juce::PathStrokeType(1.6f * 12.f / 14.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    if (hasKeyboardFocus(false)) drawFocusRing(g, b.expanded(2.f), 6.f);
}

void BypassButton::mouseDown(const juce::MouseEvent&) { ctx.p.setBypassed(! ctx.p.isBypassed()); }

bool BypassButton::keyPressed(const juce::KeyPress& k)
{
    if (k.isKeyCode(juce::KeyPress::returnKey) || k.isKeyCode(juce::KeyPress::spaceKey)) { ctx.p.setBypassed(! ctx.p.isBypassed()); return true; }
    return false;
}

} // namespace ui
} // namespace rm
