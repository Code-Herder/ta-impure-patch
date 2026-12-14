#!/usr/bin/env python3
"""Top-down unit sprites for the prototype, rendered from the installed game by tools/ta3do.

    <venv python> tools/perpetual/proto/tools/make_sprites.py [unit ...]

Writes renders/sprites/<unit>.png (RGBA, nose up) beside the prototype. `renders/` is ignored by
git: the sprites are pictures of the game's own models and stay on the machine that made them.
The prototype draws plain shapes for any unit whose sprite is missing.

ta3do writes opaque PNGs, so each unit is rendered on black and on white and the alpha is the
difference between the two: exact at the antialiased edge, with no colour-key fringe.
The two backgrounds are passed by name: a "#rrggbb" would end the viewer page's query string.
"""
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image

PROTO = Path(__file__).resolve().parents[1]
REPO = PROTO.parents[2]
TA3DO = REPO / "tools" / "ta3do"
OUT = PROTO / "renders" / "sprites"
SIZE = 160

# Every sprite the unit table (src/data/units.js) names.
DEFAULT_UNITS = ["armcom", "armpw", "corthud", "corak", "corstorm", "armmex",
                 "armrock", "armflash", "armstump", "armsh", "armanac",
                 "armpeep", "armthund", "armbrawl",
                 "corllt", "corhlt", "armsolar"]


def render(unit: str, background: str, into: Path) -> np.ndarray:
    subprocess.run(
        [str(TA3DO), "render", unit, "-o", str(into), "--views", "top", "--ortho",
         "--size", str(SIZE), "--margin", "0.03", "--background", background],
        check=True, stdout=subprocess.DEVNULL)
    return np.asarray(Image.open(into / f"{unit}-top.png").convert("RGB"), dtype=np.float32)


def background(unit: str, name: str, value: int, into: Path) -> np.ndarray:
    """The unit on one background, rendered again when the picture's corners are not that
    colour: now and then the viewer is caught before it has painted its background."""
    for _ in range(5):
        pixels = render(unit, name, into)
        if all(np.all(pixels[y, x] == value) for y in (0, -1) for x in (0, -1)):
            return pixels
    sys.exit(f"{unit}: the {name} background never came out {name}")


def sprite(unit: str) -> Image.Image:
    with tempfile.TemporaryDirectory() as tmp:
        black = background(unit, "black", 0, Path(tmp) / "k")
        white = background(unit, "white", 255, Path(tmp) / "w")
    alpha = np.clip(1.0 - (white - black).mean(axis=2) / 255.0, 0.0, 1.0)
    colour = np.where(alpha[..., None] > 0.004, black / np.maximum(alpha[..., None], 0.004), 0.0)
    rgba = np.dstack([np.clip(colour, 0, 255), alpha * 255.0]).astype(np.uint8)
    return Image.fromarray(rgba, "RGBA")


def main() -> None:
    units = sys.argv[1:] or DEFAULT_UNITS
    OUT.mkdir(parents=True, exist_ok=True)
    for unit in units:
        sprite(unit).save(OUT / f"{unit}.png")
        print(f"{unit}: {OUT.relative_to(REPO) / (unit + '.png')}")


if __name__ == "__main__":
    main()
