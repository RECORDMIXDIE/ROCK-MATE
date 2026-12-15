// ROCK-MATE editor — see Notation.h. A port of Faceplate.dc.html notate(), with the generalisation the lead asked for.
#include "Notation.h"
#include "Fonts.h"
#include "Theme.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace rm {
namespace ui {

namespace {
const juce::Colour kStaff { 0xff8a8883 };
const juce::Colour kBoxSel { 0xff121211 };

bool hit(const Pattern& p, int v, int i) { return v < numVoices() && i >= 0 && i < p.length && ((p.hits[v] >> i) & 1u) != 0u; }

void head(juce::Graphics& g, float x, float y, juce::Colour c)
{
    juce::Path e;
    e.addEllipse(-3.3f, -2.4f, 6.6f, 4.8f);
    g.setColour(c);
    g.fillPath(e, juce::AffineTransform::rotation(-20.f * 3.14159265f / 180.f).translated(x, y));
}

void line(juce::Graphics& g, float x1, float y1, float x2, float y2, juce::Colour c, float w)
{
    g.setColour(c);
    g.drawLine(x1, y1, x2, y2, w);
}

void beam(juce::Graphics& g, float xa, float xz, float y, float h, juce::Colour c)
{
    g.setColour(c);
    g.fillRect(juce::Rectangle<float>(juce::jmin(xa, xz), juce::jmin(y, y + h), std::fabs(xz - xa), std::fabs(h)));
}

void stroke(juce::Graphics& g, const juce::Path& p, juce::Colour c, float w)
{
    g.setColour(c);
    g.strokePath(p, juce::PathStrokeType(w));
}

void flag(juce::Graphics& g, float sx, float sy, bool up, juce::Colour c)
{
    juce::Path p;
    p.startNewSubPath(sx, sy);
    if (up) p.cubicTo(sx + 2, sy + 3, sx + 5, sy + 4, sx + 4, sy + 9);
    else p.cubicTo(sx + 2, sy - 3, sx + 5, sy - 4, sx + 4, sy - 9);
    stroke(g, p, c, 1.2f);
}

void text(juce::Graphics& g, Face f, float size, const juce::String& t, float x, float baseline, juce::Colour c, float lsPx = 0.f)
{
    g.setColour(c);
    Fonts::get().draw(g, TextStyle { f, size, size > 0.f ? lsPx / size : 0.f, false }, t, x, baseline, 0);
}
} // namespace

float staveStepX(float bx, const Pattern& p, int i)
{
    const float x0 = bx + 40.f, x1 = bx + kBoxW - 10.f;
    const int n = juce::jlimit(1, kMaxSteps, int(p.length));
    const int b = juce::jlimit(1, 8, int(p.stepsPerBeat));
    const int beats = (n + b - 1) / b;
    const float beat = (x1 - x0) / float(beats);
    return x0 + 3.f + float(i) * beat / float(b);
}

void drawStaveBox(juce::Graphics& g, const StaveDraw& s)
{
    if (s.pattern == nullptr) return;
    const Pattern& p = *s.pattern;
    const float bx = s.bx, by = s.by;
    const float top = by + 20.f, sp = 6.6f;
    const float x1 = bx + kBoxW - 10.f;
    const int n = juce::jlimit(1, kMaxSteps, int(p.length));
    const int b = juce::jlimit(1, 8, int(p.stepsPerBeat));
    const int beats = (n + b - 1) / b;
    const juce::Colour W = colour::white, RED = colour::red;
    auto col = [&](int i) { return (s.selected && s.live && i == s.currentStep) ? RED : W; };
    auto X = [&](int i) { return staveStepX(bx, p, i); };

    // box
    const juce::Rectangle<float> box(bx, by, kBoxW, kBoxH);
    g.setColour(s.selected ? kBoxSel : colour::ground);
    g.fillRoundedRectangle(box, 7.f);
    g.setColour(s.selected ? W : colour::staffLine);
    g.drawRoundedRectangle(box, 7.f, s.selected ? 2.f : 1.2f);
    // staff, bar line, bass clef
    for (int i = 0; i < 5; ++i) line(g, bx + 8.f, top + float(i) * sp, x1 + 4.f, top + float(i) * sp, kStaff, 0.9f);
    line(g, x1 + 4.f, top, x1 + 4.f, top + 4.f * sp, W, 1.4f);
    {
        juce::Path clef;
        const float cx = bx + 21.f, cy = top + sp * 1.2f;
        clef.startNewSubPath(cx, cy);
        clef.cubicTo(cx - 6, cy - 5, cx - 12, cy, cx - 9, cy + 5);
        clef.cubicTo(cx - 7, cy + 8, cx - 3, cy + 7, cx - 3, cy + 4);
        clef.startNewSubPath(cx, cy);
        clef.cubicTo(cx + 4, cy + 4, cx + 2, cy + 12, cx - 8, cy + 17);
        stroke(g, clef, W, 1.6f);
        g.setColour(W);
        g.fillEllipse(bx + 26.f - 1.1f, top + sp * 0.6f - 1.1f, 2.2f, 2.2f);
        g.fillEllipse(bx + 26.f - 1.1f, top + sp * 1.6f - 1.1f, 2.2f, 2.2f);
    }
    const float yS0 = top - sp * 0.5f, yS2 = top + sp * 1.5f, yS3 = top + sp * 2.5f, yS4 = top + sp * 3.5f;
    constexpr int BD = 0, SD = 1, HH = 2, TOM = 3;

    // hi-hat: above the staff, stems up to a beam per 8 steps (per beat for triplets)
    {
        const int grp = b == 3 ? 3 : 8;
        const float beamY = top - sp * 3.2f;
        for (int g0 = 0; g0 < n; g0 += grp) {
            std::vector<int> a;
            for (int i = g0; i < juce::jmin(n, g0 + grp); ++i) if (hit(p, HH, i)) a.push_back(i);
            if (a.empty()) continue;
            bool sixteenth = false;
            for (int i : a) {
                const float x = X(i);
                head(g, x, yS0, col(i));
                line(g, x + 3.f, yS0, x + 3.f, beamY, col(i), 1.f);
                if (b == 4 && (i % 2) == 1) sixteenth = true;
            }
            if (a.size() > 1) {
                beam(g, X(a.front()) + 3.f, X(a.back()) + 3.f, beamY, 2.4f, W);
                if (sixteenth) beam(g, X(a.front()) + 3.f, X(a.back()) + 3.f, beamY + 4.f, 2.4f, W);
            } else {
                flag(g, X(a[0]) + 3.f, beamY, true, col(a[0]));
                if (sixteenth) flag(g, X(a[0]) + 3.f, beamY + 4.f, true, col(a[0]));
            }
            if (b == 3) text(g, Face::bold, 7.f, "3", (X(a.front()) + X(a.back())) * 0.5f + 3.f, beamY - 3.f, W);
        }
    }

    // a voice layer per beat: the up layer = SD (3rd space) and TOM (2nd space) as one chord voice; BD down
    auto layer = [&](bool up) {
        for (int bt = 0; bt < beats; ++bt) {
            std::vector<int> xs;
            bool anySD = false;
            for (int k = 0; k < b; ++k) {
                const int i = bt * b + k;
                if (i >= n) break;
                const bool h = up ? (hit(p, SD, i) || hit(p, TOM, i)) : hit(p, BD, i);
                if (h) { xs.push_back(i); anySD = anySD || hit(p, SD, i); }
            }
            const float bx0 = X(bt * b);
            if (xs.empty()) {
                if (up) {   // quarter rest
                    juce::Path r;
                    const float x = bx0;
                    r.startNewSubPath(x - 1.f, top + sp * 0.9f);
                    r.lineTo(x + 2.f, top + sp * 0.9f + 3.f);
                    r.lineTo(x - 1.f, top + sp * 0.9f + 6.f);
                    r.lineTo(x + 2.f, top + sp * 0.9f + 9.5f);
                    const float ex = x + 2.f, ey = top + sp * 0.9f + 9.5f;
                    r.cubicTo(ex - 3.f, ey - 1.f, ex - 4.f, ey + 1.f, ex - 1.f, ey + 3.f);
                    stroke(g, r, W, 1.3f);
                }
                continue;
            }
            // stem ends: the up layer's from the snare's height when a snare is in the beat, else the tom's
            const float upTop = (anySD ? yS2 : yS3) - 15.f;
            bool sixteenth = false;
            for (int i : xs) {
                const float x = X(i);
                if (up) {
                    const bool sd = hit(p, SD, i), tm = hit(p, TOM, i);
                    if (sd) head(g, x, yS2, col(i));
                    if (tm) head(g, x, yS3, col(i));
                    line(g, x + 3.f, tm ? yS3 : yS2, x + 3.f, upTop, col(i), 1.f);
                } else {
                    head(g, x, yS4, col(i));
                    line(g, x - 3.f, yS4, x - 3.f, yS4 + 16.f, col(i), 1.f);
                }
                if (b == 4 && (i % b) % 2 == 1) sixteenth = true;
            }
            const float sy = up ? upTop : yS4 + 16.f;
            if (xs.size() == 1 && xs[0] % b != 0) {
                const int pos = xs[0] % b;
                const float x = X(xs[0]);
                const float sx = up ? x + 3.f : x - 3.f;
                if (! sixteenth) {
                    // 8th rests before a single off-beat 8th (the mockup's rule); none before a 16th (ambiguous)
                    const int nr = b == 3 ? pos : (pos + 1) / 2;
                    const int stp = b == 3 ? 1 : 2;
                    for (int k = 0; k < nr; ++k) {
                        const float rx = X(bt * b + k * stp) + 1.f, ry = up ? top + sp * 2.2f : top + sp * 3.2f;
                        juce::Path r;
                        r.startNewSubPath(rx - 2.f, ry - 2.f);
                        r.cubicTo(rx - 1.f, ry - 0.5f, rx + 1.f, ry - 0.5f, rx + 2.f, ry - 2.f);
                        r.lineTo(rx - 1.f, ry + 5.f);
                        stroke(g, r, W, 1.2f);
                    }
                }
                flag(g, sx, sy, up, col(xs[0]));
                if (sixteenth) flag(g, sx, up ? sy + 4.f : sy - 4.f, up, col(xs[0]));
                if (b == 3) text(g, Face::bold, 7.f, "3", x - 4.f, up ? upTop - 3.f : yS4 + 25.f, W);
            } else if (xs.size() > 1) {
                const float a = X(xs.front()), z = X(xs.back());
                const float off = up ? 3.f : -3.f;
                beam(g, a + off, z + off, sy, up ? 2.4f : -2.4f, W);
                if (sixteenth) beam(g, a + off, z + off, up ? sy + 4.f : sy - 4.f, up ? 2.4f : -2.4f, W);
            }
        }
    };
    layer(true);
    layer(false);

    // accents over the backbeat voice (the ROM's notation: SD if the pattern has snare hits, else TOM)
    if (s.accents) {
        bool anySD = false, anyHH = false;
        for (int i = 0; i < n; ++i) { anySD = anySD || hit(p, SD, i); anyHH = anyHH || hit(p, HH, i); }
        const int v = anySD ? SD : TOM;
        if (anyHH || anySD)
            for (int i = 0; i < n; ++i) {
                if (! hit(p, v, i)) continue;
                const float x = X(i) + 3.f;
                juce::Path a;
                a.startNewSubPath(x - 3.f, top - sp * 4.6f);
                a.lineTo(x + 3.f, top - sp * 4.6f + 1.6f);
                a.lineTo(x - 3.f, top - sp * 4.6f + 3.2f);
                stroke(g, a, W, 1.f);
            }
    }
    if (s.selected && s.live) {
        g.setColour(RED);
        const float x = X(juce::jlimit(0, n - 1, s.currentStep)) + 0.5f;
        juce::Path ph;
        ph.startNewSubPath(x, top - sp * 5.f);
        ph.lineTo(x, top + sp * 6.5f);
        g.strokePath(ph, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    text(g, Face::heavy, 17.f, juce::String::charToString(juce::juce_wchar(s.letter)), bx - 14.f, by + kBoxH / 2.f + 6.f,
         s.selected ? RED : W);
}

void drawSoloBox(juce::Graphics& g, int index, bool selected, bool held)
{
    const float y = 284.f + float(index) * 64.f, bx = 634.f;
    const juce::Rectangle<float> box(bx, y, 60.f, 50.f);
    g.setColour(colour::ground);
    g.fillRoundedRectangle(box, 6.f);
    g.setColour(selected ? colour::white : colour::staffLine);
    g.drawRoundedRectangle(box, 6.f, selected ? 2.f : 1.2f);
    const float top = y + 14.f, sp = 5.2f;
    for (int j = 0; j < 5; ++j) line(g, bx + 6.f, top + float(j) * sp, bx + 54.f, top + float(j) * sp, kStaff, 0.8f);
    std::vector<float> xs;
    if (index == 0) xs = { bx + 30.f };
    else if (index == 1) xs = { bx + 26.f, bx + 40.f };
    else xs = { bx + 22.f, bx + 30.f, bx + 38.f, bx + 46.f };
    const float ys = top + sp * 1.5f, yb = top + sp * 3.5f;
    const juce::Colour c = (held && selected) ? colour::red : colour::white;
    for (float x : xs) {
        head(g, x, ys, c);
        head(g, x, yb, c);
        line(g, x + 3.f, ys, x + 3.f, ys - 12.f, c, 1.f);
        line(g, x - 3.f, yb, x - 3.f, yb + 12.f, c, 1.f);
    }
    if (xs.size() > 1) {
        beam(g, xs.front() + 3.f, xs.back() + 3.f, ys - 12.f, 2.f, colour::white);
        beam(g, xs.front() - 3.f, xs.back() - 3.f, yb + 12.f, -2.f, colour::white);
    }
    if (xs.size() > 2) {
        beam(g, xs.front() + 3.f, xs.back() + 3.f, ys - 8.5f, 2.f, colour::white);
        beam(g, xs.front() - 3.f, xs.back() - 3.f, yb + 8.5f, -2.f, colour::white);
    }
}

} // namespace ui
} // namespace rm
