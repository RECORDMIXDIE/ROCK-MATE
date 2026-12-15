// ROCK-MATE editor — the reusable controls of both views (master UI04: every gesture usable).
//
// Coordinates. Both views are drawn in the approved mockups' own coordinates: the 760 x 760 artboard minus its 6 pt red
// border, i.e. an "inner" 748 x 748 space (Faceplate.dc.html's SVG space; Inside.dc.html's boxes minus 6). Every control
// is a juce::Component whose bounds are in that space and which paints in it (Live::absolute), so the mockups' numbers
// are used as they stand. The editor scales the whole tree with one transform.
#pragma once
#include <array>
#include <cstdint>
#include <cmath>
#include <vector>
#include "Model.h"
#include "Fonts.h"
#include "Theme.h"
#include <functional>

namespace rm {
namespace ui {

class Overlay;

// Services the controls need from the editor.
struct Ctx {
    RockMateProcessor& p;
    Overlay* overlay = nullptr;              // menus and typed entry (editor/Menus.h)
};

// A control that repaints itself from the model when what it shows has changed.
// Pre-rendered images of what animates (review pass 3, the editor's cost on CoreGraphics): an element whose look is a pure
// function of a small state (a stave box at a given step, a pad at a glow level, a matrix column) is drawn once per state
// and per physical scale into an image with its own drawing code, then copied. Drawing many vector shapes and strokes
// per frame is what CoreGraphics charges most for (and allocates for); an image copy at an integer device position is
// cheap. `area` is in the caller's paint coordinates and integer-aligned, so wherever the panel's device mapping is
// integral (760 and 1140 pt windows at 2x, 760 pt at 1x) the copy is pixel-for-pixel what direct drawing gives (within
// one 8-bit rounding of the blend). Least-recently-used entries are dropped beyond `capacity`. A hit allocates nothing.
class SpriteCache
{
public:
    explicit SpriteCache(size_t capacity) : cap(capacity) { entries.reserve(capacity); }
    template <typename Render>
    void draw(juce::Graphics& g, std::uint64_t key, juce::Rectangle<int> area, Render&& render)
    {
        if (area.isEmpty()) return;
        const float s = g.getInternalContext().getPhysicalPixelScaleFactor();
        Entry* e = nullptr;
        for (auto& x : entries) if (x.key == key && x.scale == s && x.area == area) { e = &x; break; }
        if (e == nullptr) {
            if (entries.size() >= cap) {
                auto lru = entries.begin();
                for (auto it = entries.begin(); it != entries.end(); ++it) if (it->used < lru->used) lru = it;
                entries.erase(lru);
            }
            juce::Image img(juce::Image::ARGB, juce::jmax(1, int(std::ceil(float(area.getWidth()) * s))),
                            juce::jmax(1, int(std::ceil(float(area.getHeight()) * s))), true);
            {
                juce::Graphics ig(img);
                ig.addTransform(juce::AffineTransform::translation(float(-area.getX()), float(-area.getY())).scaled(s));
                render(ig);
            }
            entries.push_back({ key, s, area, std::move(img), 0u });
            e = &entries.back();
        }
        e->used = ++clock;
        // a copy at the scale it was drawn: no resampling path, even where 1/s x s is off by a float rounding
        g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
        g.drawImageTransformed(e->image, juce::AffineTransform::scale(1.f / s).translated(float(area.getX()), float(area.getY())), false);
    }
    void clear() { entries.clear(); }
    size_t size() const { return entries.size(); }
private:
    struct Entry { std::uint64_t key; float scale; juce::Rectangle<int> area; juce::Image image; std::uint32_t used; };
    std::vector<Entry> entries;
    size_t cap;
    std::uint32_t clock = 0;
};

// a 64-bit key from a few small fields (FNV-1a)
struct SpriteKey {
    std::uint64_t h = 1469598103934665603ull;
    SpriteKey& add(std::uint64_t v) { for (int i = 0; i < 8; ++i) { h ^= (v >> (8 * i)) & 0xffu; h *= 1099511628211ull; } return *this; }
    operator std::uint64_t() const { return h; }
};

class Live : public juce::Component
{
public:
    explicit Live(Ctx& c) : ctx(c) {}
    virtual void update(const UiModel&) {}
protected:
    void absolute(juce::Graphics& g) const { g.addTransform(juce::AffineTransform::translation(float(-getX()), float(-getY()))); }
    juce::Point<float> inner(const juce::MouseEvent& e) const { return e.position + getPosition().toFloat(); }
    Ctx& ctx;
};

// A rotary parameter control. Gestures (docs/UX_CONTROLS.md): vertical drag (Shift = fine x 0.1), wheel (one notch =
// one wheel step), double-click = default, Cmd-click or Alt-click = typed entry at the control, arrow keys when focused
// (Shift = fine), Delete / Backspace = default. While hovered or dragged the value is shown beside the knob.
class ParamKnob : public Live
{
public:
    enum class Look { faceTempo, faceVolume, trimmer, battery };
    ParamKnob(Ctx& c, int paramId, Look look, juce::Point<float> centre, float radius);
    void update(const UiModel& m) override;
    void paint(juce::Graphics& g) override;
    bool hitTest(int x, int y) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override;
    void mouseEnter(const juce::MouseEvent&) override { hovered = true; repaint(); }
    void mouseExit(const juce::MouseEvent&) override { hovered = false; repaint(); }
    bool keyPressed(const juce::KeyPress& k) override;
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }
    // where the transient value readout goes (inner coordinates, centre of its line); empty = none
    void setReadoutAt(juce::Point<float> p, int align = 0) { readoutAt = p; readoutAlign = align; }
    void setDim(bool d) { if (dim != d) { dim = d; repaint(); } }
    int paramId() const { return id; }
    float value01() const { return norm; }

private:
    void startDrag(float y, bool fine);
    const int id;
    const Look look;
    const juce::Point<float> c;
    const float r;
    float norm = 0.f;
    juce::String text;
    std::array<double, 5> textKey {};      // what the readout depends on; the text is rebuilt only when it changes
    bool textValid = false;
    bool dragging = false, hovered = false, dim = false, fineMode = false;
    float dragY = 0.f, dragStartNorm = 0.f;
    juce::Point<float> readoutAt;
    int readoutAlign = 0;
};

// A row of mutually exclusive choices in one bordered box (CLOCK, BANK; the inside view's options). `selected` returns
// the index to highlight (-1 none), `pick` acts.
class SegmentedSwitch : public Live
{
public:
    SegmentedSwitch(Ctx& c, juce::StringArray labels, std::function<int(const UiModel&)> selected, std::function<void(int)> pick,
                    TextStyle style, float radius, std::vector<float> widths = {});
    void update(const UiModel& m) override;
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& k) override;
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }
private:
    juce::Rectangle<float> segment(int i) const;
    juce::StringArray labels;
    std::function<int(const UiModel&)> selectedFn;
    std::function<void(int)> pickFn;
    TextStyle style;
    float radius;
    std::vector<float> widths;       // explicit segment widths (the mockup's), else equal
    int sel = -2;
};

// A text button: a label in a box (DRAG MIDI dashed; NEW UNIT white border) or an underlined link (INSIDE THE TIN).
class TextControl : public Live
{
public:
    enum class Look { dashedBox, whiteBox, link };
    TextControl(Ctx& c, juce::String label, Look look, std::function<void()> click, TextStyle style);
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseEnter(const juce::MouseEvent&) override { hovered = true; repaint(); }
    void mouseExit(const juce::MouseEvent&) override { hovered = false; repaint(); }
    bool keyPressed(const juce::KeyPress& k) override;
    std::function<void()> onDragOut;  // DRAG MIDI: called once when a drag leaves the control
    void setLabel(const juce::String& s) { if (s != label) { label = s; repaint(); } }
private:
    juce::String label;
    Look look;
    std::function<void()> click;
    TextStyle style;
    bool hovered = false, dragStarted = false;
};

// helpers
void drawDiode(juce::Graphics& g, juce::Rectangle<float> cell, juce::Colour fill, float w, float h);   // the matrix glyph
juce::Path powerIcon(juce::Rectangle<float> box);
juce::Path floppyIcon(juce::Rectangle<float> box);
void drawFocusRing(juce::Graphics& g, juce::Rectangle<float> r, float radius);
void drawCaret(juce::Graphics& g, juce::Point<float> centre, bool down, float size = 6.f);   // the menu box's triangle

} // namespace ui
} // namespace rm
