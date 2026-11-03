"""Layout E (IMPURE over a full-width plate with PATCH knocked out), in several crack styles.

Each style takes the same unbroken base geometry and returns the broken pieces.
"""
import json, math, random, sys
from shapely.geometry import box, Polygon, LineString, Point, MultiPolygon, GeometryCollection
from shapely.ops import unary_union
from shapely import affinity
import wordmark as wm
from wordmark import word, fracture, H, S
import layouts

PLATE_Y, PLATE_H = 118, 44


def polys(g):
    if g.is_empty:
        return []
    if isinstance(g, Polygon):
        return [g]
    if isinstance(g, (MultiPolygon, GeometryCollection)):
        return [p for q in g.geoms for p in polys(q)]
    return []


def base(plate_y=PLATE_Y):
    letters, w = word("IMPURE", 9)
    L, tw = layouts.patch_word(28, 26)
    lx, ly = (w - tw) / 2, plate_y + (PLATE_H - 28) / 2
    plate = box(0, plate_y, w, plate_y + PLATE_H)
    plate = wm.chamfer(wm.chamfer(plate, "tl", PLATE_H * 0.3), "br", PLATE_H * 0.3)
    plate = plate.difference(unary_union(layouts.place(L, lx, ly)))
    return letters, plate, w


def cut_all(items, cut, min_area=4):
    out = []
    for g in items:
        out += [p for p in polys(g.difference(cut)) if p.area >= min_area]
    return out


def jag(p0, p1, rng, step=(10, 22), amp=4):
    """A jagged polyline from p0 to p1."""
    (x0, y0), (x1, y1) = p0, p1
    L = math.hypot(x1 - x0, y1 - y0)
    nx, ny = -(y1 - y0) / L, (x1 - x0) / L
    pts, t = [p0], 0.0
    while True:
        t += rng.uniform(*step) / L
        if t >= 1:
            break
        o = rng.uniform(-amp, amp)
        pts.append((x0 + (x1 - x0) * t + nx * o, y0 + (y1 - y0) * t + ny * o))
    pts.append(p1)
    return LineString(pts)


# --- styles -------------------------------------------------------------------

def s_slash():
    """Round 1's cracks: slashes per letter, lower third fallen."""
    top, w = layouts.impure()
    return top + layouts.knockout_plate(0, 124, w, 44, 28, 26, 5)


def s_split():
    """One clean horizontal shear; everything under it slides right."""
    letters, plate, w = base()
    rng = random.Random(2)
    shear = jag((-10, 62), (w + 10, 66), rng, step=(30, 60), amp=3)
    cut = shear.buffer(2.2, cap_style="flat")
    out = []
    for p in cut_all(letters, cut):
        if p.centroid.y > 64:
            p = affinity.translate(affinity.rotate(p, -1.2, origin=(w / 2, 64)), 9, 3)
        out.append(p)
    return out + [affinity.translate(plate, 9, 5)]


def s_impact():
    """A strike between P and U: radial cracks, rings, shards pushed outward."""
    letters, plate, w = base()
    rng = random.Random(5)
    cx, cy = 262, 46
    lines = []
    for i in range(14):
        a = 2 * math.pi * i / 14 + rng.uniform(-0.15, 0.15)
        r = rng.uniform(140, 320)
        lines.append(jag((cx, cy), (cx + r * math.cos(a), cy + r * math.sin(a)), rng, amp=3))
    for R in (22, 52, 95):
        pts = []
        for i in range(25):
            a = 2 * math.pi * i / 24
            rr = R * rng.uniform(0.88, 1.12)
            pts.append((cx + rr * math.cos(a), cy + rr * math.sin(a)))
        lines.append(LineString(pts))
    cut = unary_union([l.buffer(1.5 if i < 14 else 1.1, cap_style="flat") for i, l in enumerate(lines)])
    out = []
    for p in cut_all(letters + [plate], cut):
        c = p.centroid
        d = math.hypot(c.x - cx, c.y - cy) + 1
        push = 9 * math.exp(-d / 70)
        ux, uy = (c.x - cx) / d, (c.y - cy) / d
        p = affinity.rotate(p, rng.uniform(-1, 1) * push * 0.8, origin=c)
        out.append(affinity.translate(p, ux * push, uy * push))
    return out


def s_glitch():
    """Signal corruption: horizontal slices, some slid sideways."""
    letters, plate, w = base()
    rng = random.Random(3)
    items = letters + [plate]
    out, y = [], -2
    while y < PLATE_Y + PLATE_H + 2:
        h = rng.choice([4, 6, 9, 14, 20, 26])
        dx = 0 if rng.random() < 0.4 else rng.choice([-1, 1]) * rng.uniform(4, 18)
        band = box(-50, y, w + 50, y + h - (1.0 if dx else 0))
        for g in items:
            out += [affinity.translate(p, dx, 0) for p in polys(g.intersection(band)) if p.area > 2]
        y += h
    return out


def s_rift():
    """One rift through the whole lockup; the halves pulled apart, a few branches."""
    letters, plate, w = base()
    rng = random.Random(4)
    main = jag((w * 0.36, -20), (w * 0.62, PLATE_Y + PLATE_H + 20), rng, step=(8, 16), amp=7)
    br = []
    for t in (0.25, 0.45, 0.7):
        p = main.interpolate(t, normalized=True)
        a = math.radians(rng.choice([-1, 1]) * rng.uniform(15, 40) + rng.choice([0, 180]))
        r = rng.uniform(40, 90)
        br.append(jag((p.x, p.y), (p.x + r * math.cos(a), p.y + r * math.sin(a)), rng, amp=2.5))
    cut = unary_union([main.buffer(3.2, cap_style="flat")] + [b.buffer(1.1, cap_style="flat") for b in br])
    out = []
    for p in cut_all(letters + [plate], cut):
        c = p.centroid
        q = main.interpolate(main.project(c))
        right = (c.x - q.x) > 0
        p = affinity.translate(p, 6 if right else -5, 3 if right else -2)
        out.append(p)
    return out


def s_corrode():
    """Eaten through: pitted edges and holes, two hairline cracks."""
    letters, plate, w = base()
    rng = random.Random(6)
    items = letters + [plate]
    edge = unary_union([g.boundary for g in items])
    bites = []
    L = edge.length
    for _ in range(260):
        p = edge.interpolate(rng.uniform(0, L))
        bites.append(Point(p.x + rng.uniform(-1, 1), p.y + rng.uniform(-1, 1)).buffer(rng.choice([0.8, 1.2, 1.6, 2.4, 3.4])))
    for _ in range(45):
        bites.append(Point(rng.uniform(0, w), rng.uniform(0, PLATE_Y + PLATE_H)).buffer(rng.uniform(0.7, 2.2)))
    cracks = [jag((rng.uniform(0, w), rng.uniform(5, 95)), (rng.uniform(0, w), rng.uniform(5, 95)), rng, amp=2).buffer(0.8)
              for _ in range(3)]
    return cut_all(items, unary_union(bites + cracks), min_area=1.5)


def s_disintegrate():
    """The right end breaks into square fragments that drift off."""
    letters, plate, w = base()
    rng = random.Random(9)
    x_start = w * 0.55
    out = []
    cell = 7.0
    for g in letters + [plate]:
        keep = g.intersection(box(-50, -50, x_start, 400))
        out += [p for p in polys(keep)]
        rest = g.intersection(box(x_start, -50, w + 50, 400))
        if rest.is_empty:
            continue
        x0, y0, x1, y1 = rest.bounds
        y = y0
        while y < y1:
            x = x0
            while x < x1:
                t = (x - x_start) / (w - x_start)                # 0 at the start of the drift, 1 at the end
                k = rng.random() * t ** 1.6 if rng.random() < 0.25 + 0.75 * t else 0.0
                g_ = 0.0 if k < 0.04 else 0.9
                for p in polys(rest.intersection(box(x, y, x + cell - g_, y + cell - g_))):
                    if p.area < 2 or rng.random() < t ** 2 * 0.8:
                        continue
                    p = affinity.scale(p, 1 - 0.45 * k, 1 - 0.45 * k)
                    out.append(affinity.translate(p, 40 * k, -16 * k * rng.uniform(0.2, 1)))
                x += cell
            y += cell
    return out


def s_veins():
    """Branching cracks spreading from two points, like an infection."""
    letters, plate, w = base()
    rng = random.Random(12)
    segs = []

    def grow(x, y, a, width, depth):
        n = rng.randint(2, 5)
        for _ in range(n):
            L = rng.uniform(6, 14)
            nx, ny = x + L * math.cos(a), y + L * math.sin(a)
            segs.append(LineString([(x, y), (nx, ny)]).buffer(max(width, 0.7), cap_style="round"))
            x, y = nx, ny
            a += rng.uniform(-0.5, 0.5)
            if depth < 3 and rng.random() < 0.4:
                grow(x, y, a + rng.choice([-1, 1]) * rng.uniform(0.5, 1.1), width * 0.7, depth + 1)
        if depth < 2:
            grow(x, y, a + rng.uniform(-0.4, 0.4), width * 0.75, depth + 1)

    for sx, sy in ((150, 78), (420, 30), (300, 140)):
        for k in range(4):
            grow(sx, sy, 2 * math.pi * k / 4 + rng.uniform(-0.3, 0.3), 1.6, 0)
    return cut_all(letters + [plate], unary_union(segs), min_area=2)


STYLES = [
    ("slash", "Slashes + fallen third", "Round 1's cracks, kept as the baseline.", s_slash),
    ("split", "Clean split", "One shear through the word; everything below slides right. Survives at icon size.", s_split),
    ("impact", "Impact", "A strike between P and U: radial cracks, rings, shards pushed outward.", s_impact),
    ("rift", "Rift", "One jagged rift through word and plate, the halves pulled apart, three branches.", s_rift),
    ("veins", "Veins", "Branching cracks spreading from two points, like an infection.", s_veins),
    ("corrode", "Corroded", "Eaten through: pitted edges, pinholes, hairline cracks. Impure as contamination.", s_corrode),
    ("glitch", "Glitch slices", "Horizontal slices knocked sideways, a corrupted signal. Impure as a patch.", s_glitch),
    ("disintegrate", "Disintegrate", "The right end breaks into square fragments that drift off.", s_disintegrate),
]

if __name__ == "__main__":
    out = sys.argv[1]
    meta = []
    for key, name, desc, fn in STYLES:
        pieces = [q for p in fn() for q in polys(p)]
        json.dump({"pieces": [[list(p.exterior.coords), [list(i.coords) for i in p.interiors]] for p in pieces]},
                  open(f"{out}/style_{key}.json", "w"))
        open(f"{out}/style_{key}.svg", "w").write(wm.to_svg(pieces))
        meta.append({"key": key, "name": name, "desc": desc})
        print(key, len(pieces))
    json.dump(meta, open(f"{out}/styles.json", "w"), indent=1)
