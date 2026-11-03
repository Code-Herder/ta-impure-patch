"""Layout E as one coherent impure construction, built from named parts.

Power path: the I is a boiler -> ribbed steam hose -> cylinder in the M's lower void -> piston
rod, crosshead and connecting rod -> crank gear -> a gear train meshing through M, the M-P gap,
the P's lower void and the P's right stroke -> a flywheel cradled in the U. One organism: a heart
mass under the R's bowl, veins along the R and E strokes and along the plate, a sac under the
plate's right end, tendrils rooted at the vein ends, pustules where flesh meets metal.

Every part is a Part with its own geometry, z-order and metadata (gear centre, teeth, angle and
speed ratio; hose, vein and tendril paths), so the parts can be exported one by one. The flat
silhouette composes them in z-order with a thin black outline cut from whatever lies beneath.
"""
import json, math, random, sys
from shapely.geometry import Polygon, Point, LineString, box
from shapely.ops import unary_union
from shapely import affinity
import wordmark as wm
from styles import base, polys, jag
from mech import patch_text, walk, taper, spines, PLATE_Y, PLATE_H

OUT = 0.9            # outline width between layered parts
THIN = 0.35          # separation between meshing teeth
MODULE = 2.6         # gear module: pitch radius = teeth * MODULE / 2; chunky teeth


class Part:
    def __init__(self, name, kind, z, geom, holes=None, meta=None, metal=False, cut=False, fuse=False):
        self.name, self.kind, self.z, self.geom = name, kind, z, geom
        self.holes = holes if holes is not None else []
        self.meta = meta or {}
        self.metal = metal
        self.cut = cut                      # a groove: subtracted from what lies beneath
        self.fuse = fuse                    # grown out of what lies beneath: no outline between them
        self.protect = None                 # what the cut must leave alone: a mesh partner's teeth
        self.pocket = None                  # a round black pocket cut instead of the outline, if any
        self.outline = OUT                  # the outline's width: heavier on the wheels

    def shape(self):
        g = self.geom
        return g.difference(unary_union(self.holes)) if self.holes else g


def compose(acc, part, cut=False, fuse=False, protect=None, pocket=None, outline=None):
    if cut:
        return acc.difference(part)
    if fuse:
        return acc.union(part)
    if acc is None:
        return part
    hole = pocket if pocket is not None else part.buffer(OUT if outline is None else outline)
    if protect is not None:                 # a mesh partner already drawn keeps its teeth
        hole = hole.difference(protect)
    return acc.difference(hole).union(part)


def teeth_zone(cx, cy, n):
    """The annulus a gear's teeth occupy, with a little margin."""
    r = n * MODULE / 2
    return Point(cx, cy).buffer(r + MODULE + OUT + 0.6, 64).difference(Point(cx, cy).buffer(r - 1.25 * MODULE - OUT - 0.6, 64))


# --- mechanism ----------------------------------------------------------------

def gear(cx, cy, n, theta, hub=True, windows=True):
    """Spur gear, module MODULE: pitch radius n*MODULE/2, addendum MODULE, dedendum 1.25*MODULE.
    A solid face with a hub hole, a boss ring, and round windows unless it carries a crank pin."""
    r, p = n * MODULE / 2, 2 * math.pi / n
    ro, ri = r + MODULE, r - 1.25 * MODULE
    pts = []
    for k in range(n):
        a = theta + k * p
        for f, rr in ((-0.5, ri), (-0.22, ri), (-0.10, ro), (0.10, ro), (0.22, ri)):
            pts.append((cx + rr * math.cos(a + f * p), cy + rr * math.sin(a + f * p)))
    g = Polygon(pts)
    if hub:
        g = g.difference(Point(cx, cy).buffer(max(2.0, r * 0.17), 16))
        g = g.difference(Point(cx, cy).buffer(r * 0.34, 24).difference(Point(cx, cy).buffer(r * 0.34 - 0.8, 24)))
        if windows and r >= 9:
            nw = 4 if r >= 12 else 3
            for k in range(nw):
                a0 = theta + 2 * math.pi * k / nw + math.pi / nw
                g = g.difference(Point(cx + r * 0.62 * math.cos(a0), cy + r * 0.62 * math.sin(a0)).buffer(r * 0.13, 12))
    return g


def mesh(prev, n, target):
    """The gear of n teeth meshing with prev=(cx, cy, n, theta), placed toward target at exact
    mesh distance, its teeth phased into prev's gaps."""
    cx, cy, n0, th0 = prev
    phi = math.atan2(target[1] - cy, target[0] - cx)
    d = (n0 + n) * MODULE / 2
    x, y = cx + d * math.cos(phi), cy + d * math.sin(phi)
    p0, p1 = 2 * math.pi / n0, 2 * math.pi / n
    u0 = ((phi - th0) / p0) % 1.0
    u1 = (0.5 - u0) % 1.0
    return (x, y, n, phi + math.pi - u1 * p1)


def flywheel(cx, cy, n, theta):
    g = gear(cx, cy, n, theta, hub=False)
    r = n * MODULE / 2
    inner = Point(cx, cy).buffer(r - 4.5, 48).difference(Point(cx, cy).buffer(4.0, 16))
    for k in range(6):
        a = 2 * math.pi * k / 6
        inner = inner.difference(LineString([(cx, cy), (cx + r * math.cos(a), cy + r * math.sin(a))]).buffer(1.8))
    return g.difference(inner)


def rrect(x0, y0, x1, y1, r):
    return box(x0, y0, x1, y1).buffer(-r).buffer(r, 8)


def bezier(p0, p1, sag, n=32):
    (x0, y0), (x1, y1) = p0, p1
    d = math.hypot(x1 - x0, y1 - y0)
    nx, ny = -(y1 - y0) / d, (x1 - x0) / d
    cx, cy = (x0 + x1) / 2 + nx * sag, (y0 + y1) / 2 + ny * sag
    return [((1 - t) ** 2 * x0 + 2 * (1 - t) * t * cx + t * t * x1,
             (1 - t) ** 2 * y0 + 2 * (1 - t) * t * cy + t * t * y1) for t in [i / n for i in range(n + 1)]]


def ribbed(pts, w=3.2, pitch=4.4):
    line = LineString(pts)
    body = line.buffer(w, cap_style="flat")
    bands, s = [], 2.0
    while s < line.length - 1:
        q, q2 = line.interpolate(s), line.interpolate(min(line.length, s + 0.1))
        tx, ty = q2.x - q.x, q2.y - q.y
        L = math.hypot(tx, ty) or 1
        tx, ty = tx / L, ty / L
        bands.append(LineString([(q.x - ty * (w + 2), q.y + tx * (w + 2)),
                                 (q.x + ty * (w + 2), q.y - tx * (w + 2))]).buffer(0.6, cap_style="flat"))
        s += pitch
    return body, bands


def puff(cx, cy, r, rng):
    cs = [Point(cx, cy).buffer(r, 20)]
    for k in range(4):
        a = math.pi + k * math.pi / 3 + rng.uniform(-0.2, 0.2)       # bumps on the upper half
        cs.append(Point(cx + r * 0.7 * math.cos(a), cy + r * 0.7 * math.sin(a)).buffer(r * rng.uniform(0.45, 0.7), 16))
    return unary_union(cs)


def gauge(cx, cy, r, needle_deg):
    face = Point(cx, cy).buffer(r, 32)
    cuts = [Point(cx, cy).buffer(r - 2.2, 32).difference(Point(cx, cy).buffer(r - 3.2, 32))]
    for k in range(7):
        a = math.radians(200 + k * 20)
        cuts.append(LineString([(cx + (r - 3.5) * math.cos(a), cy + (r - 3.5) * math.sin(a)),
                                (cx + (r - 5.5) * math.cos(a), cy + (r - 5.5) * math.sin(a))]).buffer(0.5))
    a = math.radians(needle_deg)
    cuts.append(LineString([(cx - 2 * math.cos(a), cy - 2 * math.sin(a)),
                            (cx + (r - 4) * math.cos(a), cy + (r - 4) * math.sin(a))]).buffer(0.7))
    cuts.append(Point(cx, cy).buffer(1.4, 12))
    return face, cuts


def mesh_at(prev, n, pos):
    """The gear of n teeth at a fixed position, phased into prev's gaps (pos is at mesh distance)."""
    cx, cy, n0, th0 = prev
    phi = math.atan2(pos[1] - cy, pos[0] - cx)
    p0, p1 = 2 * math.pi / n0, 2 * math.pi / n
    u0 = ((phi - th0) / p0) % 1.0
    u1 = (0.5 - u0) % 1.0
    return (pos[0], pos[1], n, phi + math.pi - u1 * p1)


def circle_meet(c1, r1, c2, r2, pick="upper"):
    """A point at distance r1 from c1 and r2 from c2: a wheel meshing two others."""
    d = math.hypot(c2[0] - c1[0], c2[1] - c1[1])
    a = (r1 * r1 - r2 * r2 + d * d) / (2 * d)
    h = math.sqrt(max(0.0, r1 * r1 - a * a))
    ux, uy = (c2[0] - c1[0]) / d, (c2[1] - c1[1]) / d
    bx, by = c1[0] + a * ux, c1[1] + a * uy
    cand = [(bx - h * uy, by + h * ux), (bx + h * uy, by - h * ux)]
    key = {"upper": lambda p: p[1], "lower": lambda p: -p[1], "left": lambda p: p[0], "right": lambda p: -p[0]}[pick]
    return min(cand, key=key)


def toothed_wheel(cx, cy, n, theta, rim=6.0):
    """A flywheel toothed on the outside: a wide rim inside the teeth, six spokes and a hub."""
    g = gear(cx, cy, n, theta, hub=False)
    r_root = n * MODULE / 2 - 1.25 * MODULE
    g = g.difference(Point(cx, cy).buffer(r_root - rim, 96))
    spokes = [LineString([(cx, cy), (cx + r_root * math.cos(a), cy + r_root * math.sin(a))]).buffer(1.5)
              for a in [theta + 2 * math.pi * k / 6 for k in range(6)]]
    hub = Point(cx, cy).buffer(5.0, 24)
    return unary_union([g, hub] + spokes).difference(Point(cx, cy).buffer(2.2, 16))


def collar(p, t, w, L):
    """A rectangle L long centred on p along tangent t, w wide: a ferrule, a gland, a coupling."""
    n = math.hypot(*t) or 1
    tx, ty = t[0] / n, t[1] / n
    nx, ny = -ty, tx
    return Polygon([(p[0] - tx * L / 2 - nx * w / 2, p[1] - ty * L / 2 - ny * w / 2),
                    (p[0] + tx * L / 2 - nx * w / 2, p[1] + ty * L / 2 - ny * w / 2),
                    (p[0] + tx * L / 2 + nx * w / 2, p[1] + ty * L / 2 + ny * w / 2),
                    (p[0] - tx * L / 2 + nx * w / 2, p[1] - ty * L / 2 + ny * w / 2)])


def pipe(pts, w):
    return LineString(pts).buffer(w, cap_style="flat", join_style="round")


def bezier_c(p0, c, p1, n=40):
    return [((1 - t) ** 2 * p0[0] + 2 * (1 - t) * t * c[0] + t * t * p1[0],
             (1 - t) ** 2 * p0[1] + 2 * (1 - t) * t * c[1] + t * t * p1[1]) for t in [i / n for i in range(n + 1)]]


def bezier_cubic(p0, c0, c1, p1, n=48):
    out = []
    for t in [i / n for i in range(n + 1)]:
        u = 1 - t
        out.append((u ** 3 * p0[0] + 3 * u * u * t * c0[0] + 3 * u * t * t * c1[0] + t ** 3 * p1[0],
                    u ** 3 * p0[1] + 3 * u * u * t * c0[1] + 3 * u * t * t * c1[1] + t ** 3 * p1[1]))
    return out


def tangent(pts, at_end):
    (x0, y0), (x1, y1) = (pts[-2], pts[-1]) if at_end else (pts[0], pts[1])
    return (x1 - x0, y1 - y0)


def mechanism(letters, plate, rng):
    I, M, P, U, R, E = [g.bounds for g in letters]
    parts = []
    HOSE_W = 3.2

    def hosed(name, pts, z=20):
        body, bands = ribbed(pts, w=HOSE_W)
        parts.append(Part(name, "hose", z, body, holes=bands, meta={"path": pts, "w": HOSE_W, "pitch": 4.4}))
        parts.append(Part(name + "_ferrule_0", "fitting", z + 1, collar(pts[0], tangent(pts, False), HOSE_W * 2 + 2.6, 4.2), metal=True))
        parts.append(Part(name + "_ferrule_1", "fitting", z + 1, collar(pts[-1], tangent(pts, True), HOSE_W * 2 + 2.6, 4.2), metal=True))

    # the I is the boiler: plate bands, a dome, a vent with steam, a flanged outlet, a pipe to the gauge
    ix0, iy0, ix1, iy1 = I
    icx = (ix0 + ix1) / 2
    parts.append(Part("boiler_dome", "dome", 10,
                      Point(icx, iy0).buffer((ix1 - ix0) / 2 + 1.5, 24).intersection(box(ix0 - 3, iy0 - 20, ix1 + 3, iy0)),
                      metal=True))
    parts.append(Part("boiler_vent", "pipe", 11, unary_union([box(icx - 1.8, iy0 - 22, icx + 1.8, iy0 - 8),
                                                              box(icx - 4, iy0 - 24, icx + 4, iy0 - 21)]), metal=True))
    for k, (dx, dy, r) in enumerate(((3, -32, 3.6), (9, -43, 5.0), (18, -56, 6.8))):
        parts.append(Part(f"steam_vent_{k}", "puff", 60, puff(icx + dx, iy0 + dy, r, rng),
                          meta={"source": "boiler_vent", "order": k}))
    y = iy0 + 42
    parts.append(Part("boiler_outlet", "fitting", 12,
                      unary_union([box(ix1 - 1, y - 2, ix1 + 4, y + 2), box(ix1 + 3, y - 4.5, ix1 + 5.2, y + 4.5)]), metal=True))
    gcx, gcy = icx + 24, PLATE_Y + PLATE_H / 2
    parts.append(Part("gauge_flange", "fitting", 11, box(icx - 4.5, iy1 - 0.5, icx + 4.5, iy1 + 2.5), metal=True))
    parts.append(Part("gauge_pipe", "pipe", 11, pipe([(icx, iy1 + 1), (icx, gcy), (gcx - 10, gcy)], 2.2),
                      meta={"path": [[icx, iy1 + 1], [icx, gcy], [gcx - 10, gcy]], "w": 2.2}, metal=True))
    uy_ = (iy1 + PLATE_Y) / 2 + 2
    parts.append(Part("gauge_union", "fitting", 12, box(icx - 3.6, uy_ - 3, icx + 3.6, uy_ + 3), metal=True))
    face, gcuts = gauge(gcx, gcy, 12, 240)
    parts.append(Part("gauge", "gauge", 13, face, holes=gcuts, meta={"centre": [gcx, gcy], "r": 12, "needle_deg": 240},
                      metal=True))

    # the cylinder in the M's lower void: the hose leaves the outlet level, bends down and drops
    # onto the flanged inlet on the cylinder's top; the exhaust stub at the other end puffs
    mx0, my0, mx1, my1 = M
    s = 20
    void_x0, void_x1 = mx0 + s, mx1 - s
    axis_y = my1 - 18
    cyl_x0, cyl_x1 = void_x0, void_x0 + 26
    inlet_x, inlet_top = cyl_x0 + 7, axis_y - 15
    outlet = (ix1 + 5.2, iy0 + 42)
    hose_end = (inlet_x, inlet_top - 1.5)
    hosed("steam_hose", bezier_cubic(outlet, (outlet[0] + 22, outlet[1]), (inlet_x, hose_end[1] - 20), hose_end))
    parts.append(Part("cylinder", "cylinder", 21,
                      unary_union([rrect(cyl_x0, axis_y - 7, cyl_x1, axis_y + 7, 2.5),
                                   box(cyl_x0 - 1, axis_y - 9, cyl_x0 + 3, axis_y + 9),
                                   box(cyl_x1 - 3, axis_y - 9, cyl_x1 + 1, axis_y + 9),
                                   box(cyl_x1 - 6.5, axis_y - 13, cyl_x1 - 3.5, axis_y - 8),
                                   box(inlet_x - 2.2, inlet_top, inlet_x + 2.2, axis_y - 6),
                                   box(inlet_x - 3.6, inlet_top, inlet_x + 3.6, inlet_top + 2.4)]),
                      holes=[box(cyl_x0 + 6, axis_y - 7.5, cyl_x0 + 7.2, axis_y + 7.5)],
                      meta={"axis_y": axis_y, "x": [cyl_x0, cyl_x1], "inlet": [inlet_x, inlet_top]}, metal=True))
    parts.append(Part("exhaust_0", "puff", 60, puff(cyl_x1 - 5, axis_y - 17, 3.0, rng), meta={"source": "cylinder"}))
    parts.append(Part("exhaust_1", "puff", 60, puff(cyl_x1 - 2, axis_y - 24, 2.2, rng), meta={"source": "cylinder"}))

    g1 = (void_x1 - 14, my1 - 18, 11, 0.0)
    crank_r, conrod_L, crank_a = 10.5, 22.0, math.radians(150)
    pin = (g1[0] + crank_r * math.cos(crank_a), g1[1] + crank_r * math.sin(crank_a))
    cross_x = pin[0] - math.sqrt(conrod_L ** 2 - (pin[1] - axis_y) ** 2)
    parts.append(Part("piston_rod", "rod", 22, box(cyl_x1, axis_y - 1.3, cross_x, axis_y + 1.3),
                      meta={"axis_y": axis_y, "x": [cyl_x1, cross_x]}, metal=True))
    parts.append(Part("gland", "fitting", 23, box(cyl_x1 - 0.5, axis_y - 4, cyl_x1 + 3, axis_y + 4), metal=True))

    # the train: a lower row of four rising along the base of M and P, an upper row of three rising
    # to the right across the P, the last pinion sitting over the rim of a smooth flywheel at the
    # P-U junction. Every wheel is placed toward where it should sit and snapped to mesh; the
    # first of the upper row meets both its neighbours.
    px0, py0, px1, py1 = P
    ux0, uy0, ux1, uy1 = U
    rx0, ry0, rx1, ry1 = R
    fw_c, fw_n = ((px1 + ux0) / 2 + 8.5, 47.0), 21
    fw_r = fw_n * MODULE / 2 + MODULE                  # outer radius over the teeth
    phi7 = math.radians(-130)                          # the pinion sits on top of the wheel, upper left
    d7 = (fw_n + 8) * MODULE / 2
    pos7 = (fw_c[0] + d7 * math.cos(phi7), fw_c[1] + d7 * math.sin(phi7))
    d67 = (9 + 8) * MODULE / 2
    v = (200 - pos7[0], 34 - pos7[1])
    L = math.hypot(*v)
    pos6 = (pos7[0] + d67 * v[0] / L, pos7[1] + d67 * v[1] / L)
    gears = [("gear_crank", g1)]
    for name, n, target in [("gear_m_stroke", 10, (mx1 - 8, 73)),
                            ("gear_p_stem", 10, ((mx1 + px0) / 2 + 4, 69)),
                            ("gear_p_void", 13, (px0 + 43, 75))]:
        gears.append((name, mesh(gears[-1][1], n, target)))
    g4 = gears[-1][1]
    pos5 = circle_meet((g4[0], g4[1]), (13 + 9) * MODULE / 2, pos6, (9 + 9) * MODULE / 2, pick="left")
    gears.append(("gear_p_bowl", mesh_at(g4, 9, pos5)))
    gears.append(("gear_p_stroke", mesh_at(gears[-1][1], 9, pos6)))
    gears.append(("gear_pinion", mesh_at(gears[-1][1], 8, pos7)))
    omega, prev_n = 1.0, None
    for name, (cx, cy, n, th) in gears:
        if prev_n is not None:
            omega = -omega * prev_n / n
        prev_n = n
        parts.append(Part(name, "gear", 30, gear(cx, cy, n, th, windows=name != "gear_crank"),
                          meta={"centre": [cx, cy], "teeth": n, "theta": th, "pitch_r": n * MODULE / 2, "omega": omega},
                          metal=True))
    fw = mesh_at(gears[-1][1], fw_n, fw_c)
    fw_omega = -omega * 8 / fw_n
    parts.append(Part("flywheel", "wheel", 29, toothed_wheel(fw_c[0], fw_c[1], fw_n, fw[3]),
                      meta={"centre": list(fw_c), "r": fw_r, "teeth": fw_n, "theta": fw[3], "pitch_r": fw_n * MODULE / 2,
                            "driven_by": "gear_pinion", "omega": fw_omega}, metal=True))
    # meshing pairs keep each other's teeth clear of the outline cut
    # every wheel carries a heavy black outline, cut into the letters behind it but never into a
    # meshing partner's teeth, so the letters show through and the interleaving reads as black gaps
    chain = [(name, (cx, cy, n)) for name, (cx, cy, n, th) in gears] + [("flywheel", (fw_c[0], fw_c[1], fw_n))]
    partners = {}
    for (a, _), (b, _) in zip(chain, chain[1:]):
        partners.setdefault(a, []).append(b)
        partners.setdefault(b, []).append(a)
    byname = dict((p.name, p) for p in parts)
    for name, (cx, cy, n) in chain:
        byname[name].outline = 1.6
        byname[name].protect = unary_union([byname[q].geom for q in partners[name]])
    for (a, _), (b, _) in zip(chain, chain[1:]):
        ga, gb = byname[a].geom, byname[b].geom
        ov, gap = ga.intersection(gb).area, ga.distance(gb)
        flag = "WARNING " if ov > 0.05 or gap < 0.5 else ""
        print(f"  {flag}mesh {a:14s} / {b:14s} overlap {ov:.2f}  clearance {gap:.2f}")
    parts.append(Part("crosshead", "block", 40, box(cross_x - 3, axis_y - 3.5, cross_x + 3, axis_y + 3.5),
                      meta={"axis_y": axis_y, "x": cross_x}, metal=True))
    parts.append(Part("conrod", "rod", 41, LineString([(cross_x, axis_y), pin]).buffer(2.0, cap_style="round"),
                      meta={"from": [cross_x, axis_y], "to": list(pin), "length": conrod_L}, metal=True))
    parts.append(Part("crank_pin", "pin", 42, Point(*pin).buffer(1.5, 12),
                      meta={"gear": "gear_crank", "radius": crank_r, "angle": crank_a}, metal=True))

    # the crank rod: a pin on the flywheel's rim, a rod with a big-end bearing from it across the U
    # and the R into the heart, a knuckle in the gap
    heart = (rx0 + 38, ry1 - 22)
    rod_end = (heart[0] - 4, heart[1] - 2)
    pin_a, pin_r = math.radians(-20), fw_n * MODULE / 2 - 1.25 * MODULE - 3.0     # on the rim band, inside the teeth
    fpin = (fw_c[0] + pin_r * math.cos(pin_a), fw_c[1] + pin_r * math.sin(pin_a))
    rod = unary_union([pipe([fpin, rod_end], 2.4), Point(*fpin).buffer(3.8, 16)])
    parts.append(Part("crank_rod", "rod", 31, rod, holes=[Point(*fpin).buffer(1.3, 12)],
                      meta={"pin": list(fpin), "pin_radius": pin_r, "pin_angle": pin_a, "to": list(rod_end), "w": 2.4},
                      metal=True))
    t = ((ux1 + rx0) / 2 - fpin[0]) / (rod_end[0] - fpin[0])
    cp = (fpin[0] + t * (rod_end[0] - fpin[0]), fpin[1] + t * (rod_end[1] - fpin[1]))
    parts.append(Part("rod_knuckle", "fitting", 32, collar(cp, (rod_end[0] - fpin[0], rod_end[1] - fpin[1]), 8, 7),
                      metal=True))
    return parts, fw_c, fw_r


# --- organism -----------------------------------------------------------------

def vessel(x, y, target, rng, steps, wobble=0.9, noise=0.45, steer=0.35):
    """A wavy path steered toward target: a vein, not a wire."""
    a = math.atan2(target[1] - y, target[0] - x)
    pts, ph = [(x, y)], rng.uniform(0, 6.3)
    for i in range(steps):
        want = math.atan2(target[1] - y, target[0] - x)
        da = (want - a + math.pi) % (2 * math.pi) - math.pi
        a += steer * da + rng.uniform(-noise, noise) + wobble * math.sin(ph + i * 1.3) * 0.5
        L = rng.uniform(4, 7)
        x, y = x + L * math.cos(a), y + L * math.sin(a)
        pts.append((x, y))
    return pts


def vein_shape(pts, rng, w0=3.0, w1=1.2):
    parts = [taper(pts, w0, w1)]
    for i in range(2, len(pts) - 2, 3):                      # short branches off the vessel
        if rng.random() < 0.6:
            (x0, y0), (x1, y1) = pts[i], pts[i + 1]
            a = math.atan2(y1 - y0, x1 - x0) + rng.choice([-1, 1]) * rng.uniform(0.8, 1.4)
            b = walk(x0, y0, a, rng, rng.randint(2, 4), step=(3, 5), turn=0.5)
            parts.append(taper(b, (w0 + w1) / 2 * 0.6, 0.5))
    return unary_union(parts)


def mass(cx, cy, r, rng, n=12):
    return unary_union([Point(cx + rng.uniform(-r * 0.6, r * 0.6), cy + rng.uniform(-r * 0.5, r * 0.5))
                        .buffer(rng.uniform(r * 0.35, r * 0.7), 16) for _ in range(n)])


def sag_mass(cx, cy, r, rng, n=12):
    """A mass hanging off an edge at cy: its lobes larger and lower, like a swelling under gravity."""
    cs = []
    for _ in range(n):
        t = rng.uniform(0, 1)
        cs.append(Point(cx + rng.uniform(-r * 0.7, r * 0.7) * (0.6 + 0.6 * t), cy + r * (0.9 * t - 0.15))
                  .buffer(r * (0.3 + 0.4 * t), 16))
    return unary_union(cs)


def pear_sac(nx, py, rng):
    """A fleshy sac hanging under the plate's bottom edge at (nx, py): a neck widening through
    two shoulders into a round bulb, lumpy, smoothed. Returns the shape, the bulb's centre and radius."""
    bc, R = (nx + 2, py + 31), 23.0
    g = unary_union([Point(*bc).buffer(R, 48),
                     Point(nx - 7, py + 17).buffer(15, 32),
                     Point(nx + 10, py + 15).buffer(12, 32),
                     Polygon([(nx - 9, py - 2), (nx + 7, py - 2), (nx + 15, py + 16), (nx - 18, py + 18)])])
    for _ in range(8):
        a, d = rng.uniform(0, 2 * math.pi), R * rng.uniform(0.6, 0.95)
        g = g.union(Point(bc[0] + d * math.cos(a), bc[1] + d * math.sin(a)).buffer(rng.uniform(4, 8), 16))
    return g.buffer(3.5, 24).buffer(-3.5, 24), bc, R


def chaikin(pts, it=3):
    """Chaikin's corner cutting on a closed ring: a smooth blob from a few outline points."""
    for _ in range(it):
        out = []
        for i in range(len(pts)):
            p, q = pts[i], pts[(i + 1) % len(pts)]
            out.append((0.75 * p[0] + 0.25 * q[0], 0.75 * p[1] + 0.25 * q[1]))
            out.append((0.25 * p[0] + 0.75 * q[0], 0.25 * p[1] + 0.75 * q[1]))
        pts = out
    return pts


def wiggle(pts, amp):
    """An open path with each segment bent: two inner points pushed to alternate sides."""
    out, side = [pts[0]], 1
    for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
        dx, dy = x1 - x0, y1 - y0
        L = math.hypot(dx, dy) or 1.0
        nx, ny = -dy / L, dx / L
        out.append((x0 + dx / 3 + nx * amp * side, y0 + dy / 3 + ny * amp * side))
        out.append((x0 + 2 * dx / 3 - nx * amp * side, y0 + 2 * dy / 3 - ny * amp * side))
        out.append((x1, y1))
        side = -side
    return out


def holes_x_max(g):
    polys_ = [g] if g.geom_type == "Polygon" else list(g.geoms)
    return max(x for p in polys_ for ring in p.interiors for x, _ in ring.coords)


def drip(x, y, r, length):
    return unary_union([Point(x, y + length).buffer(r, 16),
                        Polygon([(x - r * 0.9, y + length), (x + r * 0.9, y + length), (x, y)])])


def pustule_cluster(cx, cy, rng, n=7, spread=5.5):
    blobs, pores = [], []
    for _ in range(n):
        bx, by = cx + rng.uniform(-spread, spread), cy + rng.uniform(-spread, spread)
        r = rng.uniform(1.7, 4.2)
        blobs.append(Point(bx, by).buffer(r, 16))
        if r > 2.5:
            pores.append(Point(bx, by).buffer(r * 0.32, 12))
    return unary_union(blobs), pores


def tendril_from(x, y, a, rng, steps, curl, w0=4.4, w1=1.1):
    pts = walk(x, y, a, rng, steps, curl=curl)
    parts = [taper(pts, w0, w1)] + spines(pts, w0, w1, rng, 1 if curl < 0 else -1)[::3]
    lx, ly = pts[-1]
    la = math.atan2(ly - pts[-2][1], lx - pts[-2][0])
    tip = walk(lx, ly, la, rng, 4, step=(2.5, 3.5), turn=0.1, curl=-curl * 4.5)
    parts.append(taper(tip, w1, 0.45))
    return unary_union(parts), pts + tip[1:]


def tendril_along(pts, rng, curl, w0=4.4, w1=1.1):
    parts = [taper(pts, w0, w1)] + spines(pts, w0, w1, rng, 1 if curl < 0 else -1)[::3]
    lx, ly = pts[-1]
    la = math.atan2(ly - pts[-2][1], lx - pts[-2][0])
    tip = walk(lx, ly, la, rng, 4, step=(2.5, 3.5), turn=0.1, curl=-curl * 4.5)
    parts.append(taper(tip, w1, 0.45))
    return unary_union(parts), pts + tip[1:]


def organism(letters, plate, rng, fw_c, fw_r):
    I, M, P, U, R, E = [g.bounds for g in letters]
    rx0, ry0, rx1, ry1 = R
    ex0, ey0, ex1, ey1 = E
    parts = []

    heart = (rx0 + 38, ry1 - 22)
    pb = PLATE_Y + PLATE_H                                  # the plate's bottom edge
    hx = holes_x_max(plate)                                 # the H's right edge
    neck = (hx + 52, pb)                                    # the sac's peak, where it hangs from the plate
    knot = (neck[0] + 54, pb - 3)                           # the small root knot to its right
    # veins run under the metal as grooves, from the heart through the R, the E and the plate
    veins = {
        "vein_r_stem": vessel(heart[0] - 8, heart[1] - 6, (rx0 + 10, ry0 + 8), rng, 15),
        "vein_r_bowl": vessel(heart[0] + 4, heart[1] - 12, (rx1 - 12, ry0 + 14), rng, 12),
        "vein_to_e": vessel(heart[0] + 10, heart[1] + 4, (ex0 + 10, ey1 - 10), rng, 10),
        "vein_e_bar": vessel(ex0 + 10, ey1 - 10, (ex0 + 56, ey0 + 50), rng, 12),
        "vein_e_top": vessel(ex0 + 10, ey0 + 50, (ex1 - 10, ey0 + 8), rng, 12),
        "vein_to_plate": vessel(heart[0], heart[1] + 8, (heart[0] + 2, PLATE_Y + 10), rng, 6, wobble=0.5),
        "vein_plate": vessel(heart[0] + 2, PLATE_Y + 10, (neck[0] - 12, pb - 18), rng, 12),
    }
    for name, pts in veins.items():
        parts.append(Part(name, "groove", 69, vein_shape(pts, rng, w0=1.9, w1=0.8), meta={"path": pts, "w": [1.9, 0.8]},
                          cut=True))
    parts.append(Part("heart", "mass", 70, mass(heart[0], heart[1], 17, rng), meta={"centre": list(heart)}))
    # the sac, after the engraved render: a wide bag of flesh hanging under the plate right of
    # the H, attached by a peak that rises over the plate's face; a thick arm from its left
    # shoulder reaching up over the plate to a knobbed tip, a root tube running left under the
    # plate, a big cheek bulging on the right, the lobes drawn as contour lines, drips below
    SQUASH = 0.6                                            # the bag is flattened: everything below the plate scaled
    P_ = lambda u, v: (neck[0] + u, pb + (v * SQUASH if v > 0 else v))
    bag = [(-21, -6), (35, -6), (37.4, 7), (42.5, 16.4), (43, 25.7), (40, 36), (33.6, 44.4), (23.4, 51),
           (11.2, 52.3), (-3.7, 50.5), (-15.9, 45.3), (-25.2, 36), (-29, 25.7), (-28.5, 14.5), (-25.2, 7), (-22.5, 1)]
    body = Polygon(chaikin([P_(u, v) for u, v in bag], 3))
    peak = Polygon([P_(u, v) for u, v in ((-7.5, 2), (-5.5, -5), (-3, -10.5), (-1, -12.5), (1, -11), (3.5, -5), (5.6, 2))])
    peak = peak.buffer(1.0, 8).buffer(-1.0, 8)
    arm_pts = [P_(u, v) for u, v in ((-20, 8), (-26, 1), (-32, -6), (-38, -12))]
    root_pts = [P_(u, v) for u, v in ((-22, 10), (-34, 12.5), (-46, 11), (-56, 7.5), (-64, 3), (-69, -0.5))]
    arm, root = taper(arm_pts, 9.0, 5.5), taper(root_pts, 6.5, 2.4)
    parts.append(Part("sac_peak", "mass", 71, peak, meta={"apex": list(P_(-1, -12.5))}, fuse=True))   # drawn by its contour lines
    parts.append(Part("sac_arm", "tendril", 71, arm, meta={"path": arm_pts, "w": [9.0, 5.5]}))
    parts.append(Part("sac_root", "tendril", 71, root, meta={"path": root_pts, "w": [6.5, 2.4]}))
    blobs, kp = pustule_cluster(*P_(-39, -13), rng, n=6, spread=3.2)
    parts.append(Part("sac_arm_knob", "pustules", 74, blobs, holes=kp, meta={"centre": list(P_(-39, -13))}))
    pores = [Point(*P_(u, v)).buffer(r, 12) for u, v, r in
             ((-1, 10, 0.9), (14, 20, 1.0), (15.5, 25, 1.2), (18.5, 23, 0.8), (-11, 22, 1.0), (6, 37, 0.9), (20, 33, 0.8), (-6, 16, 0.7))]
    parts.append(Part("sac", "mass", 72, body, holes=pores,
                      meta={"neck": list(neck), "outline": [list(P_(u, v)) for u, v in bag]}, fuse=True))
    contours = {
        "sac_peak_right": [(-1, -13), (1, -11), (3.5, -5), (5.6, 0), (9, 3), (16, 6.5), (24, 12), (29, 20), (30.5, 30),
                           (27.5, 40), (21.5, 47), (14.5, 51)],
        "sac_cheek_ridge": [(27, 8), (33, 13), (37, 20)],
        "sac_peak_left": [(-1, -13), (-3, -10.5), (-5.5, -5), (-7.5, 0), (-7, 6), (-5, 12)],
        "sac_left_fold": [(-16.8, 9.8), (-12, 20), (-15, 28.5), (-12, 38), (-7.5, 43.5)],
        "sac_mouth": [(-3, 27), (0, 30), (4, 31), (8, 30), (11, 27)],
        "sac_dimple": [(-12.5, 23), (-10.5, 26), (-12.5, 29)],
    }
    for name, uv in contours.items():
        pts = [P_(u, v) for u, v in uv]
        parts.append(Part(name, "groove", 72.5, taper(pts, 1.3, 0.7), meta={"path": pts}, cut=True))
    edge = pipe([P_(-18, 0.3), P_(32, 0.3)], 0.9).difference(peak.union(arm))      # the plate's edge, behind the peak and the arm
    parts.append(Part("sac_edge", "groove", 72.5, edge, cut=True))
    spray = unary_union([Point(*P_(u, v)).buffer(r, 8) for u, v, r in
                         ((-4, -14.5, 0.6), (-1, -16.5, 0.5), (2.5, -15, 0.6), (-7, -11.5, 0.5), (6, -12.5, 0.5), (-2, -19, 0.4))])
    parts.append(Part("sac_spray", "groove", 72.5, spray, cut=True))
    for name, (u, v), r, L in (("drip_0", (-17.8, 42), 1.3, 6), ("drip_1", (16.8, 50), 1.9, 11),
                               ("drip_2", (41, 30), 1.2, 5), ("drip_root", (-38, 14), 1.4, 8)):
        parts.append(Part(name, "drip", 72, drip(*P_(u, v), r, L), meta={"source": "sac"}, fuse=True))
    parts.append(Part("droplet", "drip", 72, Point(*P_(42, 46)).buffer(1.4, 12), meta={"source": "sac"}, fuse=True))

    # the knot to its right: a lump on the plate's lower edge, pustules on its shoulder, roots
    # growing up the plate as outlined tubes
    kx, ky = knot
    knot_g = mass(kx, ky, 10, rng, n=10)
    parts.append(Part("knot", "mass", 72, knot_g, meta={"centre": list(knot)}))
    blobs, kp = pustule_cluster(kx - 9, ky - 7, rng, n=6, spread=3.0)
    parts.append(Part("knot_pustules", "pustules", 74, blobs, holes=kp, meta={"centre": [kx - 9, ky - 7]}))
    roots = {
        "knot_root_0": ([(kx - 2, ky - 6), (kx - 5, ky - 16), (kx - 8, ky - 26), (kx - 12, ky - 36)], 3.4, 1.4),
        "knot_root_1": ([(kx + 4, ky - 5), (kx + 10, ky - 14), (kx + 18, ky - 22), (kx + 22, ky - 32)], 3.4, 1.4),
        "knot_root_1b": ([(kx + 10, ky - 14), (kx + 16, ky - 12), (kx + 23, ky - 15)], 2.0, 1.0),
        "knot_root_2": ([(kx + 6, ky - 1), (kx + 14, ky - 5), (kx + 23, ky - 7)], 2.8, 1.2),
    }
    for name, (pts, w0, w1) in roots.items():
        pts = wiggle(pts, 0.7)
        p = Part(name, "tendril", 72.2, taper(pts, w0, w1), meta={"path": pts, "w": [w0, w1]})
        p.protect = knot_g                                  # grows out of the knot: no outline between them
        parts.append(p)

    # one tendril from the heart steered across the U onto the flywheel's rim
    grip = (fw_c[0] + fw_r * 0.9, fw_c[1] + fw_r * 0.5)
    pts = vessel(heart[0] - 14, heart[1] + 4, grip, rng, 22, wobble=1.1, noise=0.3, steer=0.3)
    shape, pts = tendril_along(pts, rng, curl=-0.1, w0=4.6)
    parts.append(Part("tendril_to_flywheel", "tendril", 73, shape, meta={"path": pts, "w": [4.6, 1.1], "grips": "flywheel"}))
    tendrils = [
        ("tendril_over_e", (heart[0] + 14, heart[1] - 4), math.radians(-25), 14, -0.12, 4.2),  # up over the E's bars
    ]
    for name, (x, y), a, steps, curl, w0 in tendrils:
        shape, pts = tendril_from(x, y, a, rng, steps, curl, w0=w0)
        parts.append(Part(name, "tendril", 73, shape, meta={"path": pts, "w": [w0, 1.1]}))
    # pustules where a vein reaches the surface
    spots = [veins["vein_r_stem"][-1], veins["vein_r_bowl"][-1], veins["vein_e_top"][-1],
             (heart[0] + 14, heart[1] - 14)]
    for k, (cx, cy) in enumerate(spots):
        blobs, pores = pustule_cluster(cx, cy, rng)
        parts.append(Part(f"pustules_{k}", "pustules", 74, blobs, holes=pores, meta={"centre": [cx, cy]}))
    return parts


# --- assembly -----------------------------------------------------------------

def corrode(geom, rng, n_bites, n_pin):
    edge = geom.boundary
    bites, L = [], edge.length
    for _ in range(n_bites):
        p = edge.interpolate(rng.uniform(0, L))
        bites.append(Point(p.x + rng.uniform(-1, 1), p.y + rng.uniform(-1, 1)).buffer(rng.choice([0.7, 1.0, 1.4, 2.0, 2.8])))
    x0, y0, x1, y1 = geom.bounds
    for _ in range(n_pin):
        bites.append(Point(rng.uniform(x0, x1), rng.uniform(y0, y1)).buffer(rng.uniform(0.6, 1.8)))
    return geom.difference(unary_union(bites))


def build(seed=6):
    rng = random.Random(seed)
    letters, plate, w = base()
    names = "IMPURE"
    parts = []
    crng = random.Random(6)
    ix0, iy0, ix1, iy1 = letters[0].bounds
    for ch, g in zip(names, letters):
        holes = []
        if ch == "I":                                       # boiler plate bands
            holes = [box(ix0 - 1, y, ix1 + 1, y + 1.3) for y in (iy0 + 24, iy0 + 50, iy0 + 76)]
        parts.append(Part(f"letter_{ch}", "letter", 0, corrode(g, crng, 60, 8), holes=holes, metal=True))
    parts.append(Part("plate", "plate", 0, corrode(plate, crng, 120, 14), metal=True))
    mparts, fw_c, fw_r = mechanism(letters, plate, rng)
    parts += mparts
    parts += organism(letters, plate, rng, fw_c, fw_r)
    parts.sort(key=lambda p: p.z)
    acc = None
    for p in parts:
        acc = compose(acc, p.shape(), cut=p.cut, fuse=p.fuse, protect=p.protect, pocket=p.pocket, outline=p.outline)
    return parts, [q for q in polys(acc) if q.area >= 1.0]


def coords(g):
    return [[list(p.exterior.coords), [list(i.coords) for i in p.interiors]] for p in polys(g)]


if __name__ == "__main__":
    out = sys.argv[1]
    seed = int(sys.argv[2]) if len(sys.argv) > 2 else 6
    parts, pieces = build(seed)
    json.dump({"pieces": [[list(p.exterior.coords), [list(i.coords) for i in p.interiors]] for p in pieces]},
              open(f"{out}.json", "w"))
    open(f"{out}.svg", "w").write(wm.to_svg(pieces))
    json.dump([{"name": p.name, "kind": p.kind, "z": p.z, "metal": p.metal, "cut": p.cut, "fuse": p.fuse, "meta": p.meta,
                "geom": coords(p.shape())} for p in parts], open(f"{out}_parts.json", "w"))
    # one <g> per part, for picking parts apart later
    u = unary_union(pieces)
    x0, y0, x1, y1 = u.bounds
    pad = 20
    gs = []
    for p in parts:
        d = []
        for q in polys(p.shape()):
            for ring in [q.exterior, *q.interiors]:
                d.append("M" + " L".join(f"{x - x0 + pad:.2f},{y - y0 + pad:.2f}" for x, y in ring.coords) + "Z")
        gs.append(f'<g id="{p.name}" data-kind="{p.kind}" data-z="{p.z}"><path fill="#fff" fill-rule="evenodd" d="{"".join(d)}"/></g>')
    open(f"{out}_parts.svg", "w").write(
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {x1 - x0 + 2 * pad:.1f} {y1 - y0 + 2 * pad:.1f}">'
        + "".join(gs) + "</svg>")
    print(out, len(parts), "parts,", len(pieces), "pieces")
    for p in parts:
        if p.kind in ("gear", "wheel"):
            c = p.meta["centre"]
            print(f"  {p.name:14s} centre ({c[0]:6.1f},{c[1]:5.1f}) teeth {p.meta.get('teeth', '-'):>2} omega {p.meta['omega']:+.3f}")
