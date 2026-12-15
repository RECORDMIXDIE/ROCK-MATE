#!/usr/bin/env python3
"""ROCK-MATE: renders the approved mockup (ux/canvas/project/Main.dc.html, Inside.dc.html) in headless Chrome with the
plugin's own font files, at 1x and 2x, and writes every element's box and text style as JSON (for the editor's layout
and for comparing the editor's snapshots with the mockup).

    python3 -I tools/render_mockup.py <mockup folder> <Archivo variable .ttf> <IBMPlexMono-Regular.ttf> <out folder>

States rendered (window.__STATE merged into the mockup component's state):
    face_*                   Faceplate.dc.html (PANEL V2, approved 15 Dec 2026): default, step 7, SOLO held, USER D
                             edited, bypassed, F selected
    panel_default            Main.dc.html (Draft 1, superseded by the faceplate panel) as approved then
    panel_step4              the same at step 5 (index 4)
    panel_solo               SOLO held, step 6
    panel_edited             USER D edited (a step toggled), bank USER
    panel_bypassed           bypass on
    inside_default           Inside.dc.html as approved
Needs: playwright (Python) with Chrome at /usr/bin/google-chrome.
"""
import json
import re
import sys
from pathlib import Path

from playwright.sync_api import sync_playwright

HERE = Path(__file__).resolve().parent

STATES = {
    "face_default": ("Faceplate.dc.html", {"step": 0}),
    "face_step6": ("Faceplate.dc.html", {"step": 6}),
    "face_solo": ("Faceplate.dc.html", {"step": 4, "solo": True}),
    "face_edited": ("Faceplate.dc.html", {"step": 2, "bank": "USER",
                    "edits": {"USERD": {"BD": [0, 6, 8, 14, 10], "SD": [], "HH": [0, 2, 4, 6, 8, 10, 12, 14], "TOM": [4, 6, 12]}}}),
    "face_bypassed": ("Faceplate.dc.html", {"step": 0, "bypass": True}),
    "face_F": ("Faceplate.dc.html", {"step": 3, "r": "F"}),
    "panel_default": ("Main.dc.html", {"step": 0}),
    "panel_step4": ("Main.dc.html", {"step": 4}),
    "panel_solo": ("Main.dc.html", {"step": 5, "solo": True}),
    "panel_edited": ("Main.dc.html", {"step": 2, "bank": "USER",
                                      "edits": {"USERD": {"BD": [0, 6, 8, 14], "SD": [4, 12], "HH": [0, 2, 4, 6, 8, 10, 12, 14], "V4": []}}}),
    "panel_bypassed": ("Main.dc.html", {"step": 0, "bypass": True}),
    "inside_default": ("Inside.dc.html", {"tick": 10}),
}

MEASURE_JS = """
() => {
  const root = document.getElementById('artboard');
  const r0 = root.getBoundingClientRect();
  const out = [];
  const walk = (el, depth) => {
    const r = el.getBoundingClientRect();
    const cs = getComputedStyle(el);
    let own = '';
    el.childNodes.forEach(n => { if (n.nodeType === 3) own += n.nodeValue; });
    own = own.trim();
    out.push({ tag: el.localName, depth, text: own,
      x: +(r.left - r0.left).toFixed(2), y: +(r.top - r0.top).toFixed(2), w: +r.width.toFixed(2), h: +r.height.toFixed(2),
      font: cs.fontFamily, size: cs.fontSize, weight: cs.fontWeight, stretch: cs.fontStretch, spacing: cs.letterSpacing,
      color: cs.color, bg: cs.backgroundColor, border: cs.borderTopWidth + ' ' + cs.borderTopStyle + ' ' + cs.borderTopColor,
      radius: cs.borderTopLeftRadius, transform: cs.transform, lineHeight: cs.lineHeight });
    Array.from(el.children).forEach(c => walk(c, depth + 1));
  };
  walk(root, 0);
  return out;
}
"""


def main() -> None:
    if len(sys.argv) != 5:
        print(__doc__)
        sys.exit(2)
    mock, archivo, plex, out = (Path(a).resolve() for a in sys.argv[1:])
    out.mkdir(parents=True, exist_ok=True)
    shim = (HERE / "mockup_shim.js").read_text()
    fonts_css = f"""
@font-face {{ font-family: Archivo; src: url('file://{archivo}'); font-stretch: 62% 125%; font-weight: 100 900; }}
@font-face {{ font-family: 'IBM Plex Mono'; src: url('file://{plex}'); font-weight: 400; }}
html,body{{margin:0;padding:0;background:#000}}
"""
    with sync_playwright() as p:
        browser = p.chromium.launch(executable_path="/usr/bin/google-chrome", args=["--allow-file-access-from-files", "--font-render-hinting=none"])
        for name, (file, state) in STATES.items():
            src = (mock / file).read_text()
            src = re.sub(r'<link [^>]*fonts\.googleapis[^>]*>', '', src)      # the plugin's own font files only
            src = src.replace('<script src="./support.js"></script>', f"<style>{fonts_css}</style><script>{shim}</script>")
            page_file = out / f"_{name}.html"
            page_file.write_text(src.replace("<body>", "<body><script>window.__STATE=" + json.dumps(state) + ";</script>", 1))
            for scale in (1, 2):
                ctx = browser.new_context(viewport={"width": 800, "height": 800}, device_scale_factor=scale)
                page = ctx.new_page()
                page.goto(page_file.as_uri())
                page.evaluate("() => window.__renderDc()")
                page.evaluate("() => document.fonts.ready")
                page.wait_for_timeout(150)
                page.locator("#artboard").screenshot(path=str(out / f"mock_{name}_{scale * 100}.png"))
                if scale == 1:
                    (out / f"mock_{name}.json").write_text(json.dumps(page.evaluate(MEASURE_JS), indent=1))
                ctx.close()
            page_file.unlink()
            print("rendered", name)
        browser.close()


if __name__ == "__main__":
    main()
