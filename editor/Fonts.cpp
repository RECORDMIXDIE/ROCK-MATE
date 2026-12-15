// ROCK-MATE editor — see Fonts.h.
#include "Fonts.h"
#include "RmUiData.h"
#include <cstdio>

namespace rm {
namespace ui {

namespace {
const char* const kFiles[] = {
    "ArchivoRM-Thin.ttf", "ArchivoRM-Medium.ttf", "ArchivoRM-Semi.ttf", "ArchivoRM-Bold.ttf", "ArchivoRM-Heavy.ttf",
    "ArchivoRM-Label.ttf", "ArchivoRM-Cond7.ttf", "ArchivoRM-Name7.ttf", "ArchivoRM-Name8.ttf", "ArchivoRM-Title.ttf",
    "ArchivoRM-Wordmark.ttf", "IBMPlexMono-Regular.ttf" };
constexpr size_t kMaxCache = 600;
} // namespace

const Fonts& Fonts::get() { return *getInstance(); }

Fonts::~Fonts()
{
    clearSingletonInstance();
    cache.clear();          // shaped runs hold fonts (and so the typefaces): release them before the faces
    for (auto& f : faces) f = nullptr;
}

Fonts::Fonts()
{
    for (size_t i = 0; i < size_t(Face::count); ++i) {
        const bool mono = i == size_t(Face::mono);
        asc[i] = mono ? 1.025f : 0.878f;
        desc[i] = mono ? 0.275f : 0.210f;
        for (int r = 0; r < RmUiData::namedResourceListSize; ++r) {
            const char* name = RmUiData::namedResourceList[r];
            const char* orig = RmUiData::getNamedResourceOriginalFilename(name);
            if (orig == nullptr || juce::String(orig) != kFiles[i]) continue;
            int size = 0;
            const char* data = RmUiData::getNamedResource(name, size);
            faces[i] = juce::Typeface::createSystemTypefaceFor(data, static_cast<size_t>(size));
        }
        jassert(faces[i] != nullptr);
    }
}

juce::Font Fonts::font(Face f, float size) const
{
    const auto& tf = faces[size_t(f)];
    if (tf == nullptr) return juce::Font(juce::FontOptions().withPointHeight(size));
    return juce::Font(juce::FontOptions(tf).withPointHeight(size));
}

float Fonts::ascent(const TextStyle& s) const { return asc[size_t(s.face)] * s.size; }
float Fonts::descent(const TextStyle& s) const { return desc[size_t(s.face)] * s.size; }

juce::String applyCase(const TextStyle& s, const juce::String& text)
{
    juce::String t = s.upper ? text.toUpperCase() : text;
    // IBM Plex Mono has the OHM SIGN (U+2126) but not GREEK CAPITAL OMEGA (U+03A9), which the engine's trimmer text uses
    if (s.face == Face::mono) t = t.replaceCharacter(juce::juce_wchar(0x03A9), juce::juce_wchar(0x2126));
    return t;
}

const Fonts::Run* Fonts::run(const TextStyle& s, const juce::String& raw) const
{
    if (raw.isEmpty()) return nullptr;
    const Key key { int(s.face), s.size, s.tracking, s.upper, raw };
    auto it = cache.find(key);
    if (it == cache.end()) {
        const juce::String text = applyCase(s, raw);
        if (cache.size() > kMaxCache) cache.clear();
        Run r;
        r.glyphs.addLineOfText(font(s.face, s.size), text, 0.f, 0.f);
        const float t = s.tracking * s.size;
        float right = 0.f;
        for (int i = 0; i < r.glyphs.getNumGlyphs(); ++i) {
            right = juce::jmax(right, r.glyphs.getGlyph(i).getRight());
            r.glyphs.getGlyph(i).moveBy(t * float(i), 0.f);              // CSS letter-spacing after every glyph
        }
        r.width = right + t * float(r.glyphs.getNumGlyphs());
        it = cache.emplace(key, std::move(r)).first;
    }
    return &it->second;
}

float Fonts::width(const TextStyle& s, const juce::String& raw) const
{
    const Run* r = run(s, raw);
    return r != nullptr ? r->width : 0.f;
}

void Fonts::draw(juce::Graphics& g, const TextStyle& s, const juce::String& raw, float x, float baseline, int align) const
{
    const Run* r = run(s, raw);
    if (r == nullptr || r->glyphs.getNumGlyphs() == 0) return;
    const float x0 = align < 0 ? x : (align == 0 ? x - r->width * 0.5f : x - r->width);
    r->glyphs.draw(g, juce::AffineTransform::translation(x0, baseline));
}

float Fonts::baselineInBox(const TextStyle& s, juce::Rectangle<float> box) const
{
    return box.getY() + (box.getHeight() - lineHeight(s)) * 0.5f + ascent(s);
}

void Fonts::drawInBox(juce::Graphics& g, const TextStyle& s, const juce::String& text, juce::Rectangle<float> box, int align) const
{
    const float x = align < 0 ? box.getX() : (align == 0 ? box.getCentreX() : box.getRight());
    draw(g, s, text, x, baselineInBox(s, box), align);
}

} // namespace ui
} // namespace rm
