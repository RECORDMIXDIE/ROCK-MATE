#!/usr/bin/env python3
"""ROCK-MATE: makes the static Archivo instances the panel embeds, from the variable font (google/fonts ofl/archivo).

    python3 -I tools/make_font_instances.py <Archivo[wdth,wght].ttf> <out folder>

The approved mockup (ux/canvas/project/*.dc.html) sets Archivo with CSS font-stretch and font-weight. JUCE draws one
static face per typeface, so each (width, weight) pair the mockup uses becomes one instance, subset to the characters a
panel can show (Basic Latin, Latin-1, general punctuation, arrows, the ohm sign, the numero sign, the minus and infinity).
Archivo's licence (SIL OFL 1.1) names no Reserved Font Name, so instancing, subsetting and renaming are permitted; the
licence text travels with the plugin (resources/fonts/licences/OFL-archivo.txt). IBM Plex Mono (Reserved Font Name
"Plex") is embedded UNMODIFIED and is not touched by this script.
"""
import sys
from pathlib import Path

from fontTools.ttLib import TTFont
from fontTools.varLib import instancer
from fontTools import subset

# name: (wdth %, wght, what the mockup uses it for)
INSTANCES = {
    # the faceplate panel (Faceplate.dc.html, approved 15 Dec 2026): SVG text in Archivo at normal width
    "Thin":     (100, 300, "ROCK-MATE wordmark (weight 300, 52 px)"),
    "Medium":   (100, 500, "RHYTHM MACHINE (weight 500)"),
    "Semi":     (100, 600, "SLOW / QUICK / OFF / MAX scale words (weight 600)"),
    "Bold":     (100, 700, "letters A-F, START / STOP / SOLO, triplet 3 (weight 700)"),
    "Heavy":    (100, 800, "knob titles TEMPO / RHYTHM / SW-VOL, stave-box letters (weight 800)"),
    # CSS .lbl and the controls (font-stretch 75-85 %), the INSIDE THE TIN view (Inside.dc.html)
    "Label":    (75, 600,  ".lbl labels (font-stretch 75%, weight 600, uppercase, tracking .14em)"),
    "Cond7":    (80, 700,  "pads, signal-path names (font-stretch 80%, weight 700)"),
    "Name7":    (85, 700,  "option names on the inside view (font-stretch 85%, weight 700)"),
    "Name8":    (85, 800,  "trimmer and route card names (font-stretch 85%, weight 800)"),
    "Title":    (110, 800, "P48B on the inside view (font-stretch 110%, weight 800)"),
    "Wordmark": (125, 850, "INSIDE THE TIN title (font-stretch 125%, weight 850)"),
}

UNICODES = (list(range(0x20, 0x7F)) + list(range(0xA0, 0x100)) +
            [0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026, 0x2039, 0x203A,
             0x2116, 0x2190, 0x2191, 0x2192, 0x2193, 0x2212, 0x221E, 0x03A9, 0x2126, 0x00D7, 0x00B7])


def make(src: Path, out_dir: Path) -> None:
    out_dir.mkdir(parents=True, exist_ok=True)
    for name, (wdth, wght, use) in INSTANCES.items():
        vf = TTFont(str(src))
        static = instancer.instantiateVariableFont(vf, {"wdth": wdth, "wght": wght}, updateFontNames=False)
        opts = subset.Options()
        opts.layout_features = ["kern", "liga", "calt", "case", "tnum", "pnum", "lnum"]
        opts.name_IDs = ["*"]
        opts.notdef_outline = True
        opts.glyph_names = False
        opts.hinting = False
        sub = subset.Subsetter(opts)
        sub.populate(unicodes=UNICODES)
        sub.subset(static)
        family = f"Archivo RM {name}"
        ps = f"ArchivoRM-{name}"
        nt = static["name"]
        for rec in list(nt.names):
            if rec.nameID in (16, 17, 21, 22, 25):
                nt.removeNames(nameID=rec.nameID)
        for pid, eid, lid in ((3, 1, 0x409), (1, 0, 0)):
            nt.setName(family, 1, pid, eid, lid)
            nt.setName("Regular", 2, pid, eid, lid)
            nt.setName(f"{family} Regular; static instance wdth {wdth} wght {wght} of Archivo (ROCK-MATE)", 3, pid, eid, lid)
            nt.setName(family, 4, pid, eid, lid)
            nt.setName(ps, 6, pid, eid, lid)
        if "STAT" in static:
            del static["STAT"]
        static["OS/2"].usWeightClass = max(1, min(1000, int(round(wght))))
        path = out_dir / f"ArchivoRM-{name}.ttf"
        static.save(str(path))
        print(f"{path.name}: wdth {wdth} wght {wght}, {path.stat().st_size} bytes, {len(static.getGlyphOrder())} glyphs  ({use})")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        print(__doc__)
        sys.exit(2)
    make(Path(sys.argv[1]), Path(sys.argv[2]))
