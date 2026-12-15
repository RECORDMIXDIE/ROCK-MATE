// ROCK-MATE editor — the preset bar, the OS and bypass boxes, and the overlay that holds the styled menus and the typed
// entry fields (master PS01-PS03, OS06, GN01, MN01-MN04, UI04).
//
// MN01: a menu extends its own box: the same border, corner radius, label face, size, capitals and tracking; the box
// and the menu are drawn as one outline. MN02: anchored to the real control in the panel's own coordinates (so it
// follows the editor's scale), opens downward, scrolls when longer than the space below. MN03: the current choice in
// red, hover / keyboard focus highlighted, Up / Down / Return, Escape and an outside click dismiss.
#pragma once
#include "Controls.h"

namespace rm {
namespace ui {

class Overlay : public Live, private juce::TextEditor::Listener
{
public:
    explicit Overlay(Ctx& c);
    ~Overlay() override;
    void openPresetMenu(juce::Rectangle<float> box);
    void openOsMenu(juce::Rectangle<float> box);
    void openTypedEntry(juce::Rectangle<float> area, int paramId);
    void openNameEntry(juce::Rectangle<float> box, const juce::String& initial, std::function<void(const juce::String&)> commit);
    void dismiss();
    bool isOpen() const { return mode != Mode::closed; }
    enum class Mode { closed, presetMenu, osMenu, typedEntry, nameEntry };
    Mode currentMode() const { return mode; }
    int numRows() const { return int(rows.size()); }
    juce::Rectangle<float> menuBounds() const { return panel; }
    void setFocusRow(int r) { focus = r; repaint(); }          // tests and keyboard

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override;
    bool keyPressed(const juce::KeyPress& k) override;
    bool hitTest(int, int) override { return mode != Mode::closed; }

private:
    struct Row { enum Kind { item, heading, note } kind = item; juce::String label; bool current = false; std::function<void()> act; };
    void openMenu(Mode m, juce::Rectangle<float> box, std::vector<Row> r);
    int rowAt(juce::Point<float> p) const;
    float rowHeight(const Row& r) const { return r.kind == Row::item ? 22.f : (r.kind == Row::heading ? 18.f : 30.f); }
    void activate(int r);
    void textEditorReturnKeyPressed(juce::TextEditor&) override;
    void textEditorEscapeKeyPressed(juce::TextEditor&) override { dismiss(); }
    void textEditorFocusLost(juce::TextEditor&) override;

    Mode mode = Mode::closed;
    juce::Rectangle<float> anchor, panel;
    std::vector<Row> rows;
    int focus = -1;
    float scroll = 0.f, contentHeight = 0.f;
    int entryParam = -1;
    std::function<void(const juce::String&)> nameCommit;
    std::unique_ptr<juce::TextEditor> editor;
};

// ‹ [ PRESET NAME * ▾ ] ›  [floppy]  — one bar (PS01), Default / USER / STOCK; arrows walk that order (PS03).
class PresetBar : public Live
{
public:
    PresetBar(Ctx& c, juce::Rectangle<float> bounds);
    void update(const UiModel& m) override;
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& k) override;
    juce::Rectangle<float> nameBox() const;   // inner coordinates
    void startSave();
    void showMessage(const juce::String& text, bool ok);   // "SAVED" for 1.6 s, the floppy inverted
private:
    juce::Rectangle<float> prev() const, next() const, name() const, disk() const;   // local
    juce::String presetName;
    bool modified = false;
    juce::String message;
    bool messageOk = true;
    juce::uint32 messageUntil = 0;
};

class OsButton : public Live
{
public:
    explicit OsButton(Ctx& c);
    void update(const UiModel& m) override;
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& k) override;
    static juce::String label(int play, int render);   // "OS 1× · 1×"
private:
    int play = -1, render = -1;
};

class BypassButton : public Live
{
public:
    explicit BypassButton(Ctx& c);
    void update(const UiModel& m) override;
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& k) override;
private:
    int on = -1;
};

} // namespace ui
} // namespace rm
