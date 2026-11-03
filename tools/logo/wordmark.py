"""Fractured blocky wordmark for IMPURE, built from geometry (no font).

Letters are unions of rectangles and quads on a 100-unit cap height; the word is cut
by thin slashes and a jagged shear line, and the pieces below the shear drop and tilt.
Writes an SVG (vector master), a mask PNG and a crack-line list for the colour variants.
"""
import json, math, random, sys
from shapely.geometry import Polygon, box, LineString, MultiPolygon
from shapely.ops import unary_union
from shapely import affinity

H, S = 100.0, 20.0          # cap height, stroke


def chamfer(poly, corner, c):
    x0, y0, x1, y1 = poly.bounds
    tri = {"tl": [(x0, y0), (x0 + c, y0), (x0, y0 + c)],
           "tr": [(x1, y0), (x1 - c, y0), (x1, y0 + c)],
           "bl": [(x0, y1), (x0 + c, y1), (x0, y1 - c)],
           "br": [(x1, y1), (x1 - c, y1), (x1, y1 - c)]}[corner]
    return poly.difference(Polygon(tri))


def bowl(w, h, s):
    outer = box(0, 0, w, h)
    inner = box(s, s, w - s, h - s * 0.85)
    return chamfer(outer.difference(inner), "tr", s * 0.9)


def letter(ch, h=H, s=S):
    if ch == "I":
        return box(0, 0, s * 1.05, h), s * 1.05
    if ch == "M":
        w = 118
        d = s * 1.05
        g = unary_union([box(0, 0, s, h), box(w - s, 0, w, h),
                         Polygon([(0, 0), (d, 0), (w / 2 + d / 2, 64), (w / 2 - d / 2, 64)]),
                         Polygon([(w, 0), (w - d, 0), (w / 2 - d / 2, 64), (w / 2 + d / 2, 64)])])
        return g, w
    if ch == "P":
        w = 78
        return unary_union([box(0, 0, s, h), bowl(w, 58, s)]), w
    if ch == "U":
        w = 82
        g = unary_union([box(0, 0, s, h), box(w - s, 0, w, h), box(0, h - s, w, h)])
        return chamfer(g, "bl", s * 0.9), w
    if ch == "R":
        w = 84
        leg = Polygon([(w * 0.28, 44), (w * 0.28 + s * 1.15, 44), (w, h), (w - s * 1.2, h)])
        return unary_union([box(0, 0, s, h), bowl(w - 6, 58, s), leg]), w
    if ch == "E":
        w = 74
        g = unary_union([box(0, 0, s, h), box(0, 0, w, s), box(0, h - s, w, h),
                         box(0, h / 2 - s / 2, w * 0.8, h / 2 + s / 2)])
        return chamfer(g, "tl", s * 0.7), w
    if ch == "A":
        w = 80
        g = unary_union([box(0, 0, s, h), box(w - s, 0, w, h), box(0, 0, w, s),
                         box(0, h * 0.5 - s / 2, w, h * 0.5 + s / 2)])
        return chamfer(g, "tl", s * 1.1), w
    if ch == "T":
        w = 78
        return unary_union([box(0, 0, w, s), box(w / 2 - s / 2, 0, w / 2 + s / 2, h)]), w
    if ch == "C":
        w = 76
        g = unary_union([box(0, 0, s, h), box(0, 0, w, s), box(0, h - s, w, h)])
        return chamfer(chamfer(g, "tl", s * 0.9), "bl", s * 0.9), w
    if ch == "H":
        w = 80
        return unary_union([box(0, 0, s, h), box(w - s, 0, w, h),
                            box(0, h / 2 - s / 2, w, h / 2 + s / 2)]), w
    raise KeyError(ch)


def word(text, gap, h=H, s=S):
    x, out = 0.0, []
    for ch in text:
        g, w = letter(ch, H, s)
        if h != H:
            g = affinity.scale(g, h / H, h / H, origin=(0, 0))
            w *= h / H
        out.append(affinity.translate(g, x, 0))
        x += w + gap
    return out, x - gap


def fracture(letters, width, rng, shear_y, n_slash, drop, seg=None, x0=0.0):
    """Cut every letter, drop the pieces under the shear line. Returns pieces + crack lines."""
    cracks = []
    # jagged shear line across the word
    pts, x = [], x0 - 10
    while x < x0 + width + 10:
        pts.append((x, shear_y + rng.uniform(-7, 7)))
        x += rng.uniform(14, 30)
    shear = LineString(pts)
    cracks.append(list(shear.coords))
    cuts = [shear.buffer(1.8, cap_style="flat")]
    top, bot = min(y for g in letters for y in g.bounds[1::2]), max(y for g in letters for y in g.bounds[1::2])
    hh = bot - top
    spots = []
    for g in letters:
        gx0, _, gx1, _ = g.bounds
        nseg = max(1, round((gx1 - gx0) / (seg or 1e9)))     # long shapes get cracks along their length
        for i in range(nseg):
            bx0 = gx0 + (gx1 - gx0) * i / nseg
            bx1 = gx0 + (gx1 - gx0) * (i + 1) / nseg
            for k in range(n_slash):
                spots.append(((bx0 + bx1) / 2 + rng.uniform(-8, 8) * hh / H,
                              top + hh * rng.uniform(0.2, 0.55) if k == 0 else top + hh * rng.uniform(0.82, 0.92),
                              (bx1 - bx0) * rng.uniform(0.45, 0.75), k))
    for cx, cy, L, k in spots:
        a = math.radians(rng.choice([-1, 1]) * (rng.uniform(10, 32) if k == 0 else rng.uniform(2, 9)))
        ln = LineString([(cx - L * math.cos(a), cy - L * math.sin(a)),
                         (cx + L * math.cos(a), cy + L * math.sin(a))])
        cracks.append(list(ln.coords))
        cuts.append(ln.buffer(rng.uniform(1.2, 2.0) * hh / H, cap_style="flat"))
    cut = unary_union(cuts)
    pieces = []
    for g in letters:
        parts = g.difference(cut)
        parts = list(parts.geoms) if isinstance(parts, MultiPolygon) else [parts]
        for p in parts:
            if p.area < 6:
                continue
            c = p.centroid
            sy = shear.interpolate(shear.project(c)).y
            if c.y > sy:
                dy = rng.uniform(drop * 0.5, drop) * (1.6 if c.y > sy + hh * 0.15 else 1.0)
                p = affinity.rotate(p, rng.uniform(-3.5, 3.5), origin=c)
                p = affinity.translate(p, rng.uniform(-1.5, 1.5), dy)
            else:
                j = hh / H
                p = affinity.rotate(p, rng.uniform(-1.2, 1.2), origin=c)
                p = affinity.translate(p, rng.uniform(-1.0, 1.0) * j, rng.uniform(-0.6, 0.9) * j)
            pieces.append(p)
    return pieces, cracks


def build(seed=7, tagline=True):
    rng = random.Random(seed)
    main, w = word("IMPURE", 9)
    pieces, cracks = fracture(main, w, rng, shear_y=70, n_slash=2, drop=5)
    if tagline:
        th = 34
        tl, tw = word("PATCH", 10, h=th, s=S * 1.25)
        tl = [affinity.translate(g, 2, -th - 22) for g in tl]
        tp, tc = fracture(tl, tw, rng, shear_y=-22 - th * 0.28, n_slash=1, drop=1.5)
        # the shear for the tagline runs at its own height
        pieces += tp
        cracks += tc
    return pieces, cracks


def to_svg(pieces, pad=20, fill="#fff", bg=None):
    u = unary_union(pieces)
    x0, y0, x1, y1 = u.bounds
    W, Hh = x1 - x0 + 2 * pad, y1 - y0 + 2 * pad
    d = []
    for p in pieces:
        for ring in [p.exterior, *p.interiors]:
            c = [(x - x0 + pad, y - y0 + pad) for x, y in ring.coords]
            d.append("M" + " L".join(f"{x:.2f},{y:.2f}" for x, y in c) + "Z")
    bgr = f'<rect width="100%" height="100%" fill="{bg}"/>' if bg else ""
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W:.1f} {Hh:.1f}">{bgr}'
            f'<path fill="{fill}" fill-rule="evenodd" d="{"".join(d)}"/></svg>')


if __name__ == "__main__":
    seed = int(sys.argv[1]) if len(sys.argv) > 1 else 7
    out = sys.argv[2] if len(sys.argv) > 2 else "wm"
    pieces, cracks = build(seed)
    open(out + ".svg", "w").write(to_svg(pieces))
    json.dump({"pieces": [[list(p.exterior.coords), [list(i.coords) for i in p.interiors]]
                          for p in pieces], "cracks": cracks},
              open(out + ".json", "w"))
    print(out, len(pieces), "pieces")
