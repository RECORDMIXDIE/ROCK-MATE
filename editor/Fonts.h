// ROCK-MATE editor — the embedded faces and CSS-like text placement (the approved mockup is HTML/CSS).
//
// Faces: eleven static instances of Archivo (tools/make_font_instances.py) and IBM Plex Mono Regular, embedded as
// BinaryData. A TextStyle is a face, a CSS font-size in panel points and a CSS letter-spacing in em. Text is placed the
// way the browser places a single line with line-height "normal": the line box is (ascent + descent) x size high
// (Archivo 0.878 + 0.210, Plex Mono 1.025 + 0.275, from the files' hhea / OS/2 typo metrics), and letter-spacing is added
// after every glyph (also the last, as CSS does).
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <map>

namespace rm {
namespace ui {

enum class Face { thin = 0, medium, semi, bold, heavy, label, cond7, name7, name8, title, wordmark, mono, count };

struct TextStyle {
    Face face = Face::label;
    float size = 10.f;           // CSS px = panel points
    float tracking = 0.f;        // CSS letter-spacing, em
    bool upper = false;          // CSS text-transform: uppercase
};

// The mockup's recurring styles
namespace style {
inline TextStyle lbl(float size = 10.f) { return { Face::label, size, 0.14f, true }; }   // .lbl
inline TextStyle mono(float size)      { return { Face::mono, size, 0.f, false }; }
}

// The typefaces live in a JUCE DeletedAtShutdown singleton: released when JUCE shuts down (the VST3 module's exit, or
// a ScopedJuceInitialiser_GUI ending), never by a C++ static destructor after JUCE's own font machinery is gone.
class Fonts : private juce::DeletedAtShutdown
{
public:
    static const Fonts& get();                      // message thread
    ~Fonts() override;
    JUCE_DECLARE_SINGLETON_INLINE(Fonts, false)
    juce::Font font(Face f, float size) const;
    float ascent(const TextStyle& s) const;
    float descent(const TextStyle& s) const;
    float lineHeight(const TextStyle& s) const { return ascent(s) + descent(s); }
    float width(const TextStyle& s, const juce::String& text) const;      // with tracking after every glyph
    // x: left edge (align -1), centre (0) or right edge (+1) of the advance box; baseline in panel points
    void draw(juce::Graphics& g, const TextStyle& s, const juce::String& text, float x, float baseline, int align = -1) const;
    // one line placed in a box as CSS centres a line box vertically (flex align-items:center), aligned horizontally
    void drawInBox(juce::Graphics& g, const TextStyle& s, const juce::String& text, juce::Rectangle<float> box,
                   int align = 0) const;
    float baselineInBox(const TextStyle& s, juce::Rectangle<float> box) const;

    Fonts();
private:
    std::array<juce::Typeface::Ptr, size_t(Face::count)> faces;
    std::array<float, size_t(Face::count)> asc {}, desc {};
    // Shaped runs, keyed by what was asked (the raw text, before case), with the tracking already applied, so a draw
    // is a lookup and one translated draw: no key string, no case conversion and no copy of the run per call.
    struct Key {
        int face; float size, tracking; bool upper; juce::String text;
        bool operator<(const Key& o) const
        {
            if (face != o.face) return face < o.face;
            if (size != o.size) return size < o.size;
            if (tracking != o.tracking) return tracking < o.tracking;
            if (upper != o.upper) return upper < o.upper;
            return text.compare(o.text) < 0;
        }
    };
    struct Run { juce::GlyphArrangement glyphs; float width = 0.f; };
    const Run* run(const TextStyle& s, const juce::String& raw) const;
    mutable std::map<Key, Run> cache;
};

juce::String applyCase(const TextStyle& s, const juce::String& text);

} // namespace ui
} // namespace rm
