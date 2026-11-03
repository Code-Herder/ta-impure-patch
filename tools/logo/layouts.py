"""IMPURE on top, PATCH underneath: several layouts, one contact sheet.

IMPURE is fractured first with the seed-11 generator, so it is the same shape in every option.
"""
import json, random, sys
from shapely.geometry import box, Polygon
from shapely.ops import unary_union
from shapely import affinity
import wordmark as wm
from wordmark import word, fracture, H, S

SEED = 11


def impure():
    rng = random.Random(SEED)
    main, w = word("IMPURE", 9)
    pieces, _ = fracture(main, w, rng, shear_y=70, n_slash=2, drop=5)
    return pieces, w


def patch_word(h, gap, stroke=1.25):
    return word("PATCH", gap, h=h, s=S * stroke)


def place(letters, x, y):
    return [affinity.translate(g, x, y) for g in letters]


def crack_small(letters, width, x0, y0, h, seed, drop=1.5):
    rng = random.Random(seed)
    p, _ = fracture(letters, width, rng, shear_y=y0 + h * 0.72, n_slash=1, drop=drop, x0=x0)
    return p


def opt_left(w):
    h = 34; L, tw = patch_word(h, 10)
    return crack_small(place(L, 2, 126), tw, 2, 126, h, 1)


def opt_right(w):
    h = 34; L, tw = patch_word(h, 10)
    x = w - tw - 2
    return crack_small(place(L, x, 126), tw, x, 126, h, 2)


def opt_span(w):
    h = 38
    _, tw0 = patch_word(h, 0)
    gap = (w - tw0) / 4                       # five letters tracked out to IMPURE's width
    L, tw = patch_word(h, gap)
    return crack_small(place(L, 0, 126), tw, 0, 126, h, 3)


def opt_second(w):
    h = 58; L, tw = word("PATCH", 9, h=h, s=S * 1.05)
    x = (w - tw) / 2; y = 124
    rng = random.Random(7)
    p, _ = fracture(place(L, x, y), tw, rng, shear_y=y + h * 0.7, n_slash=2, drop=3, x0=x)
    return p


def opt_rules(w):
    h = 30; L, tw = patch_word(h, 12)
    x = (w - tw) / 2; y = 128
    bar_h = 8; pad = 16
    bars = [box(0, y + h / 2 - bar_h / 2, x - pad, y + h / 2 + bar_h / 2),
            box(x + tw + pad, y + h / 2 - bar_h / 2, w, y + h / 2 + bar_h / 2)]
    rng = random.Random(4)
    b, _ = fracture(bars, w, rng, shear_y=y + 400, n_slash=1, drop=0, seg=45)
    return crack_small(place(L, x, y), tw, x, y, h, 4) + b


def knockout_plate(x, y, pw, ph, h, gap, seed):
    L, tw = patch_word(h, gap)
    lx = x + (pw - tw) / 2; ly = y + (ph - h) / 2
    letters = unary_union(place(L, lx, ly))
    plate = box(x, y, x + pw, y + ph)
    plate = wm.chamfer(wm.chamfer(plate, "tl", ph * 0.3), "br", ph * 0.3)
    plate = plate.difference(letters)
    rng = random.Random(seed)
    p, _ = fracture([plate], pw, rng, shear_y=y + ph * 4, n_slash=1, drop=0, seg=60, x0=x)
    return p


def opt_plate(w):
    return knockout_plate(0, 124, w, 44, 28, 26, 5)


def opt_tag(w):
    pw = 250
    return knockout_plate(w - pw, 124, pw, 40, 26, 10, 6)


OPTIONS = [
    ("A", "Small, left-aligned", opt_left),
    ("B", "Small, right-aligned under URE", opt_right),
    ("C", "Tracked to IMPURE's full width", opt_span),
    ("D", "Centred between two cracked rules", opt_rules),
    ("E", "Knocked out of a full-width plate", opt_plate),
    ("F", "Knocked out of a short tag, right", opt_tag),
    ("G", "Second line, centred, same fracture", opt_second),
]

if __name__ == "__main__":
    out = sys.argv[1]
    top, w = impure()
    for key, label, fn in OPTIONS:
        pieces = top + fn(w)
        json.dump({"pieces": [[list(p.exterior.coords), [list(i.coords) for i in p.interiors]]
                              for p in pieces if p.geom_type == "Polygon"]},
                  open(f"{out}/layout_{key}.json", "w"))
        open(f"{out}/layout_{key}.svg", "w").write(wm.to_svg(pieces))
        print(key, label, len(pieces))
