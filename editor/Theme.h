// ROCK-MATE editor — the approved palette (ux/canvas/project/*.dc.html; BRIEF "Look"): white on black, the red tin border,
// red accents. Locked (master UI01, UI03): change only with the user's approval.
#pragma once
#include <juce_graphics/juce_graphics.h>

namespace rm {
namespace ui {
namespace colour {
const juce::Colour ground   { 0xff0a0a0a };   // the panel
const juce::Colour white    { 0xfff2f1ee };   // text, knobs, lit diodes
const juce::Colour grey     { 0xffa3a19c };   // labels
const juce::Colour dim      { 0xff3a3a38 };   // borders, unlit ticks
const juce::Colour tin      { 0xffc8232b };   // the tin border, pads lit, SOLO held
const juce::Colour red      { 0xffe5383b };   // red text, current step, playhead, lamps
const juce::Colour knobFace { 0xff141413 };
const juce::Colour trimFace { 0xff161615 };
const juce::Colour staffLine{ 0xff5a5955 };   // staff lines, dashed borders, arrows
const juce::Colour beatLine { 0xff242422 };
const juce::Colour legend   { 0xff76746f };
const juce::Colour boxLine  { 0xff2a2a28 };   // the staff box, unlit diodes, lamp off
const juce::Colour rule     { 0xff1e1e1d };   // the rules around the control row
const juce::Colour cellA    { 0xff0d0d0c };   // matrix cells, beats 1 and 3
const juce::Colour cellB    { 0xff121211 };   // matrix cells, beats 2 and 4
const juce::Colour cellLine { 0xff1a1a19 };
const juce::Colour cellCur  { 0xff1f1c1b };   // the current step's cells
const juce::Colour cellCurLine { 0xff4a2523 };
const juce::Colour board    { 0xff0c0c0b };   // the P48B board on the inside view
const juce::Colour dash     { 0xff2e2e2c };
const juce::Colour menuBg   { 0xff121211 };   // styled menus (MN01: extend their box)
const juce::Colour hover    { 0xff1c1c1b };
} // namespace colour

// The tin: black beyond its rounded corners, the 6 pt red border (30 pt corner radius), the #0A0A0A panel inside (24 pt).
// `tinOrigin` is the tin's top-left corner in the caller's coordinates: the window's Tin paints it at (0, 0); the opaque
// static layers of both views paint it at (-6, -6), so that they cover the panel completely, corners included, and the
// layers under them are not painted at all (JUCE skips what an opaque child covers).
inline void paintTin(juce::Graphics& g, juce::Point<float> tinOrigin)
{
    g.fillAll(juce::Colours::black);
    const juce::Rectangle<float> b(tinOrigin.x, tinOrigin.y, 760.f, 760.f);
    g.setColour(colour::tin);
    g.fillRoundedRectangle(b, 30.f);
    g.setColour(colour::ground);
    g.fillRoundedRectangle(b.reduced(6.f), 24.f);
}
} // namespace ui
} // namespace rm
