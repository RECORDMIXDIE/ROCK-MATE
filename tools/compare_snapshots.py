#!/usr/bin/env python3
"""ROCK-MATE: compares the editor's snapshots with Chrome's render of the approved mockups (tools/render_mockup.py).

    python3 -I tools/compare_snapshots.py <snapshots dir> <mockup render dir> [<out dir>]

For each pair below it prints the share of pixels whose largest channel difference exceeds 40/255 and, per 40-pt band
of the panel, how many such pixels there are; with an out dir it writes the pair side by side and the difference mask.
State differences between a pair (the mockup's own default values) are expected and show up as differences.
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image

PAIRS = [
    ("panel_default_100.png", "mock_face_step6_100.png"),     # D ROCK BEAT, step 7, playing
    ("panel_F_triplets_100.png", "mock_face_F_100.png"),
    ("inside_default_100.png", "mock_inside_default_100.png"),
]


def main() -> None:
    if len(sys.argv) < 3:
        print(__doc__)
        sys.exit(2)
    snaps, mocks = Path(sys.argv[1]), Path(sys.argv[2])
    out = Path(sys.argv[3]) if len(sys.argv) > 3 else None
    if out:
        out.mkdir(parents=True, exist_ok=True)
    for ours, ref in PAIRS:
        a, b = snaps / ours, mocks / ref
        if not a.exists() or not b.exists():
            print(f"{ours}: missing ({a.exists()=}, {b.exists()=})")
            continue
        x = np.asarray(Image.open(a).convert("RGB"), dtype=np.int16)
        y = np.asarray(Image.open(b).convert("RGB"), dtype=np.int16)
        if x.shape != y.shape:
            print(f"{ours}: size {x.shape} vs {y.shape}")
            continue
        mask = np.abs(x - y).max(axis=2) > 40
        print(f"{ours} vs {ref}: {100.0 * mask.mean():.2f} % of pixels differ by more than 40/255")
        print("   by 40-pt band:", " ".join(str(int(mask[i:i + 40].sum())) for i in range(0, mask.shape[0], 40)))
        if out:
            side = Image.new("RGB", (x.shape[1] * 2, x.shape[0]))
            side.paste(Image.open(b).convert("RGB"), (0, 0))
            side.paste(Image.open(a).convert("RGB"), (x.shape[1], 0))
            side.save(out / f"side_{ours}")
            Image.fromarray((mask * 255).astype("uint8")).save(out / f"diff_{ours}")


if __name__ == "__main__":
    main()
