"""Corroded layout E as an impure construction: cogs sunk into the letters, ribbed hoses between
them, tendrils with spines and hooked tips growing off the edges, pustule clusters, a toothed
maw crack through one letter, and an eye in the largest cog's hub.

Order: letters + plate -> cogs recessed through the strokes -> maw crack -> corrosion pits
-> white growth (tendrils, hoses, pustules, teeth) merged with what it touches -> black cuts
(root veins, pores, pupil).
"""
import json, math, random, sys
from shapely.geometry import Polygon, Point, LineString
from shapely.ops import unary_union
from shapely import affinity
import wordmark as wm
import layouts
from styles import base, polys, cut_all, jag, PLATE_Y, PLATE_H


def gear(cx, cy, r, teeth, hub=0.22, depth=0.2):
    pts = []
    da = 2 * math.pi / teeth
    for i in range(teeth):
        a0 = da * i
        for f, rr in ((0.0, r * (1 - depth)), (0.2, r * (1 - depth)), (0.3, r), (0.6, r), (0.7, r * (1 - depth))):
            a = a0 + f * da
            pts.append((cx + rr * math.cos(a), cy + rr * math.sin(a)))
    g = Polygon(pts).difference(Point(cx, cy).buffer(r * hub, 16))
    ring = Point(cx, cy).buffer(r * 0.68, 32).difference(Point(cx, cy).buffer(r * hub + 2.0, 16))
    n = 4 if r >= 12 else 3
    for k in range(n):
        a = 2 * math.pi * k / n
        wedge = Polygon([(cx, cy),
                         (cx + 3 * r * math.cos(a + 0.26), cy + 3 * r * math.sin(a + 0.26)),
                         (cx + 3 * r * math.cos(a + 2 * math.pi / n - 0.26), cy + 3 * r * math.sin(a + 2 * math.pi / n - 0.26))])
        g = g.difference(ring.intersection(wedge))
    return g


def patch_text(w):
    L, tw = layouts.patch_word(28, 26)
    return unary_union(layouts.place(L, (w - tw) / 2, PLATE_Y + (PLATE_H - 28) / 2))


def clear_of(cx, cy, placed, margin):
    return all(math.hypot(cx - a, cy - b) > r + margin for a, b, r in placed)


def place_cogs(shapes, rng, spots, keep_clear, placed):
    """Big cogs sunk through the strokes: a round recess cut from the shape, the gear laid in it."""
    whole = unary_union(shapes)
    inner = whole.buffer(-7)
    x0, y0, x1, y1 = whole.bounds
    recess, adds, centres = [], [], []
    for r, teeth in spots:
        for _ in range(3000):
            cx, cy = rng.uniform(x0, x1), rng.uniform(y0, y1)
            c = Point(cx, cy)
            if not inner.contains(c):
                continue
            if keep_clear is not None and keep_clear.distance(c) < r + 4:
                continue
            if not all(math.hypot(cx - a, cy - b) > r + rr + 10 for a, b, rr in placed):
                continue
            recess.append(c.buffer(r + 1.6, 32))
            adds.append(affinity.rotate(gear(cx, cy, r, teeth), rng.uniform(0, 360), origin=(cx, cy)))
            placed.append((cx, cy, r))
            centres.append((cx, cy, r))
            break
    return recess, adds, centres


def corrode(items, rng, w):
    edge = unary_union([g.boundary for g in items])
    bites, L = [], edge.length
    for _ in range(260):
        p = edge.interpolate(rng.uniform(0, L))
        bites.append(Point(p.x + rng.uniform(-1, 1), p.y + rng.uniform(-1, 1)).buffer(rng.choice([0.8, 1.2, 1.6, 2.4, 3.4])))
    for _ in range(45):
        bites.append(Point(rng.uniform(0, w), rng.uniform(0, PLATE_Y + PLATE_H)).buffer(rng.uniform(0.7, 2.2)))
    cracks = [jag((rng.uniform(0, w), rng.uniform(5, 95)), (rng.uniform(0, w), rng.uniform(5, 95)), rng, amp=2).buffer(0.8)
              for _ in range(3)]
    return cut_all(items, unary_union(bites + cracks), min_area=1.5)


def walk(x, y, a, rng, steps, step=(4, 7), turn=0.45, curl=0.0):
    pts = [(x, y)]
    for _ in range(steps):
        L = rng.uniform(*step)
        x, y = x + L * math.cos(a), y + L * math.sin(a)
        pts.append((x, y))
        a += rng.uniform(-turn, turn) + curl
    return pts


def taper(pts, w0, w1):
    n = len(pts) - 1
    return unary_union([LineString(pts[i:i + 2]).buffer(w0 + (w1 - w0) * i / max(1, n - 1), cap_style="round")
                        for i in range(n)])


def spines(pts, w0, w1, rng, side):
    """Small thorns along one side of a tapered path, over its thick two thirds."""
    out = []
    n = len(pts) - 1
    for i in range(1, int(n * 0.66)):
        (x0, y0), (x1, y1) = pts[i], pts[i + 1]
        L = math.hypot(x1 - x0, y1 - y0) or 1
        tx, ty = (x1 - x0) / L, (y1 - y0) / L
        nx, ny = -ty * side, tx * side
        w = w0 + (w1 - w0) * i / max(1, n - 1)
        mx, my = (x0 + x1) / 2, (y0 + y1) / 2
        h = w * 1.4 + 1.2
        out.append(Polygon([(mx - tx * 1.1, my - ty * 1.1), (mx + tx * 1.1, my + ty * 1.1),
                            (mx + nx * (w + h) - tx * 0.6, my + ny * (w + h) - ty * 0.6)]))
    return out


def outward(whole, p):
    for k in range(8):
        a = 2 * math.pi * k / 8
        if not whole.contains(Point(p.x + 3 * math.cos(a), p.y + 3 * math.sin(a))):
            return a
    return None


def grow_tendrils(shapes, rng, n, avoid, placed):
    whole = unary_union(shapes)
    edge = whole.boundary
    out, roots = [], []
    for _ in range(800):
        if len(out) >= n:
            break
        p = edge.interpolate(rng.uniform(0, edge.length))
        if not clear_of(p.x, p.y, placed, 8):
            continue
        a = outward(whole, p)
        if a is None:
            continue
        a += rng.uniform(-0.4, 0.4)
        curl = rng.choice([-1, 1]) * rng.uniform(0.06, 0.2)
        pts = walk(p.x, p.y, a, rng, rng.randint(10, 18), curl=curl)
        parts = [taper(pts, 4.4, 1.1)] + spines(pts, 4.4, 1.1, rng, 1 if curl < 0 else -1)
        # hooked tip: a tight curl off the last point
        lx, ly = pts[-1]
        la = math.atan2(ly - pts[-2][1], lx - pts[-2][0])
        parts.append(taper(walk(lx, ly, la, rng, 4, step=(2.5, 3.5), turn=0.1, curl=-curl * 4.5), 1.1, 0.45))
        if rng.random() < 0.7:
            m = pts[len(pts) // 2]
            bpts = walk(m[0], m[1], a + rng.choice([-1, 1]) * rng.uniform(0.7, 1.3), rng, rng.randint(4, 8))
            parts.append(taper(bpts, 2.2, 0.6))
            parts += spines(bpts, 2.2, 0.6, rng, 1)
        t = unary_union(parts)
        if avoid is not None and t.intersects(avoid):
            continue
        out.append(t)
        roots.append((p.x, p.y, a))
    return out, roots


def hoses(shapes, rng, n, avoid, placed):
    """Ribbed hoses: a smooth arc between two points on the letters, cut by bands every few units."""
    whole = unary_union(shapes)
    edge = whole.boundary
    out = []
    for _ in range(400):
        if len(out) >= n:
            break
        p0 = edge.interpolate(rng.uniform(0, edge.length))
        p1 = edge.interpolate(rng.uniform(0, edge.length))
        d = math.hypot(p1.x - p0.x, p1.y - p0.y)
        if not 40 < d < 130:
            continue
        if not (clear_of(p0.x, p0.y, placed, 6) and clear_of(p1.x, p1.y, placed, 6)):
            continue
        mx, my = (p0.x + p1.x) / 2, (p0.y + p1.y) / 2
        nx, ny = -(p1.y - p0.y) / d, (p1.x - p0.x) / d
        sag = rng.choice([-1, 1]) * rng.uniform(0.25, 0.5) * d
        cx, cy = mx + nx * sag, my + ny * sag
        pts = [((1 - t) ** 2 * p0.x + 2 * (1 - t) * t * cx + t * t * p1.x,
                (1 - t) ** 2 * p0.y + 2 * (1 - t) * t * cy + t * t * p1.y) for t in [i / 24 for i in range(25)]]
        line = LineString(pts)
        if avoid is not None and line.distance(avoid) < 4:
            continue
        body = line.buffer(3.2, cap_style="round")
        bands, s = [], 2.0
        while s < line.length:
            q = line.interpolate(s)
            q2 = line.interpolate(min(line.length, s + 0.1))
            tx, ty = q2.x - q.x, q2.y - q.y
            L = math.hypot(tx, ty) or 1
            tx, ty = tx / L, ty / L
            bands.append(LineString([(q.x - ty * 5, q.y + tx * 5), (q.x + ty * 5, q.y - tx * 5)]).buffer(0.6, cap_style="flat"))
            s += 4.4
        out.append(body.difference(unary_union(bands)))
    return out


def pustules(shapes, rng, n, avoid, placed):
    """Clusters of blisters bulging out of an edge, each with a dark pore."""
    whole = unary_union(shapes)
    edge = whole.boundary
    white, pores = [], []
    for _ in range(400):
        if len(white) >= n:
            break
        p = edge.interpolate(rng.uniform(0, edge.length))
        if not clear_of(p.x, p.y, placed, 8):
            continue
        a = outward(whole, p)
        if a is None:
            continue
        cx, cy = p.x + 3.5 * math.cos(a), p.y + 3.5 * math.sin(a)
        blobs, holes = [], []
        for _ in range(rng.randint(6, 10)):
            bx, by = cx + rng.uniform(-6, 6), cy + rng.uniform(-6, 6)
            r = rng.uniform(1.8, 4.6)
            blobs.append(Point(bx, by).buffer(r, 16))
            if r > 2.6:
                holes.append(Point(bx, by).buffer(r * 0.32, 12))
        g = unary_union(blobs)
        if avoid is not None and g.intersects(avoid):
            continue
        white.append(g)
        pores += holes
    return white, pores


def maw(shapes, rng, placed, keep_clear):
    """A wide crack through one stroke, both lips lined with teeth."""
    whole = unary_union(shapes)
    inner = whole.buffer(-7)
    x0, y0, x1, y1 = whole.bounds
    for _ in range(3000):
        cx, cy = rng.uniform(x0, x1), rng.uniform(y0, y1)
        c = Point(cx, cy)
        if not inner.contains(c) or not clear_of(cx, cy, placed, 22):
            continue
        if keep_clear is not None and keep_clear.distance(c) < 20:
            continue
        a = math.radians(rng.uniform(-12, 12))
        L = 24
        line = jag((cx - L * math.cos(a), cy - L * math.sin(a)), (cx + L * math.cos(a), cy + L * math.sin(a)),
                   rng, step=(6, 10), amp=1.2)
        gap = 3.0
        cut = line.buffer(gap, cap_style="round")
        teeth = []
        s, k = 3.0, 0
        while s < line.length - 3:
            q = line.interpolate(s)
            q2 = line.interpolate(min(line.length, s + 0.1))
            tx, ty = q2.x - q.x, q2.y - q.y
            n_ = math.hypot(tx, ty) or 1
            tx, ty = tx / n_, ty / n_
            side = 1 if k % 2 == 0 else -1
            nx, ny = -ty * side, tx * side
            bx, by = q.x + nx * gap, q.y + ny * gap             # base on the lip
            h = rng.uniform(2.0, 2.6)
            teeth.append(Polygon([(bx - tx * 1.2, by - ty * 1.2), (bx + tx * 1.2, by + ty * 1.2),
                                  (bx - nx * h, by - ny * h)]))
            s += 2.4
            k += 1
        placed.append((cx, cy, 14))
        return cut, [t.intersection(cut) for t in teeth]
    return None, []


def eye(cx, cy, r):
    """An iris in a cog's hub: a white disc with a vertical slit pupil."""
    iris = Point(cx, cy).buffer(r * 0.22 - 0.5, 24)
    pupil = affinity.scale(Point(cx, cy).buffer(1.0, 16), 0.9, r * 0.22 - 1.3, origin=(cx, cy))
    return iris, pupil


def root_veins(roots, rng):
    segs = []
    for x, y, a in roots:
        a = a + math.pi + rng.uniform(-0.5, 0.5)
        pts = walk(x, y, a, rng, rng.randint(3, 6), step=(3, 6), turn=0.6)
        segs.append(taper(pts, 1.4, 0.6))
    return unary_union(segs) if segs else None


def build(seed=6):
    rng = random.Random(seed)
    letters, plate, w = base()
    text = patch_text(w)
    placed = []
    rec_l, add_l, cen_l = place_cogs(letters, rng, [(14, 14), (12, 12), (11, 11), (13, 13), (10, 10)], None, placed)
    rec_p, add_p, _ = place_cogs([plate], rng, [(13, 13), (11, 11)], text, placed)
    maw_cut, teeth = maw(letters, rng, placed, None)
    body = cut_all(letters + [plate], unary_union(rec_l + rec_p + ([maw_cut] if maw_cut else [])), min_area=1.5)

    tends, roots = grow_tendrils(letters + [plate], rng, 7, text, placed)
    hs = hoses(letters, rng, 3, text, placed)
    pw, pores = pustules(letters + [plate], rng, 4, text, placed)
    veins = root_veins(roots, rng)
    big = max(cen_l, key=lambda c: c[2])
    iris, pupil = eye(*big)

    body = corrode(body, random.Random(6), w)
    pieces = polys(unary_union(body + add_l + add_p + tends + hs + pw + teeth + [iris]))
    black = [pupil] + pores + ([veins] if veins is not None else [])
    return cut_all(pieces, unary_union(black), min_area=1.0)


if __name__ == "__main__":
    out = sys.argv[1]
    seed = int(sys.argv[2]) if len(sys.argv) > 2 else 6
    pieces = build(seed)
    json.dump({"pieces": [[list(p.exterior.coords), [list(i.coords) for i in p.interiors]] for p in pieces]},
              open(f"{out}.json", "w"))
    open(f"{out}.svg", "w").write(wm.to_svg(pieces))
    print(out, len(pieces), "pieces")
