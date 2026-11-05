"""Build the animation rig from the sprite sheet alone.

python sheet_rig.py <sheet.png> <sheet.json> <parts.json> <xform.json> <outdir> [K]

Every sprite is warped from the sheet straight to its place in the logo at K times the 1376 x 768
frame (sheet px -> construction units -> rig px) and cut by its own vector silhouette rasterised at
rig scale, with a dark rim baked around it. Nothing comes from the original render: the static sprites
are composited into bg.png, transparent wherever no sprite covers, the moving ones become layers with the same
drivers as before (rig.json, read by anim.html and animate.py), and the steam puffs are drawn
procedurally since the sheet has none.
"""
import json, math, os, sys
import numpy as np
import cv2
from PIL import Image, ImageDraw
from shapely.geometry import Polygon
from shapely.ops import unary_union

SHEET, SHEET_JSON, PARTS, XFORM, OUT = sys.argv[1:6]
K = float(sys.argv[6]) if len(sys.argv) > 6 else 2.0
CUTS = os.path.dirname(SHEET_JSON)      # cut_<name>.png of the sprites placed by a fit (sheet_cut_new.py)
os.makedirs(f"{OUT}/layers", exist_ok=True)
X = json.load(open(XFORM))
A, BX, BY = X["a"] * K, X["bx"] * K, X["by"] * K
W, H = int(round(X["render_w"] * K)), int(round(X["render_h"] * K))
SS = 2
BACKDROP = np.array([5, 5, 7], np.float32)
sheet = np.asarray(Image.open(SHEET).convert("RGB")).astype(np.float32)
smeta = json.load(open(SHEET_JSON))
s_scale = smeta["scale"]
parts = {p["name"]: p for p in json.load(open(PARTS))}
yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)


def shp(n):
    return unary_union([Polygon(e, h) for e, h in parts[n]["geom"]])


def px(x, y):
    return (x * A + BX, y * A + BY)


def raster(g):
    im = Image.new("L", (W * SS, H * SS), 0)
    d = ImageDraw.Draw(im)
    for q in (g.geoms if hasattr(g, "geoms") else [g]):
        if q.is_empty or not hasattr(q, "exterior"):
            continue
        d.polygon([(x * A * SS + BX * SS, y * A * SS + BY * SS) for x, y in q.exterior.coords], fill=255)
        for h in q.interiors:
            d.polygon([(x * A * SS + BX * SS, y * A * SS + BY * SS) for x, y in h.coords], fill=0)
    return np.asarray(im.resize((W, H), Image.LANCZOS)).astype(np.float32) / 255


def group_geom(name):
    return unary_union([shp(m) for m in smeta["sprites"][name]["members"]])


def placed(name, shift=(0.0, 0.0)):
    """The sheet's sprite warped into the full rig frame, optionally moved by `shift` units."""
    s = smeta["sprites"][name]
    cx, cy = s["cell"][0], s["cell"][1]
    ox, oy = s["origin"]
    f = A / s_scale
    M = np.float32([[f, 0, (ox + shift[0] - cx / s_scale) * A + BX],
                    [0, f, (oy + shift[1] - cy / s_scale) * A + BY]])
    return cv2.warpAffine(sheet, M, (W, H), flags=cv2.INTER_AREA if f < 1 else cv2.INTER_CUBIC,
                          borderMode=cv2.BORDER_CONSTANT, borderValue=0)


def with_rim(rgb, alpha, rim_units=1.0, rim_alpha=0.85):
    """Bake a dark rim around a sprite: the separation line the construction draws between parts."""
    r = max(1, int(round(rim_units * A)))
    rim = cv2.dilate((alpha > 0.5).astype(np.uint8), cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (2 * r + 1,) * 2)).astype(np.float32)
    rim = cv2.GaussianBlur(rim, (0, 0), 0.6 * K) * rim_alpha
    a = np.maximum(alpha, rim)
    c = rgb * (alpha / np.maximum(a, 1e-4))[..., None]          # rim pixels are black, sprite pixels keep their colour
    return c, a


layers = []


def crop_rgba(rgb, alpha, name, margin=2):
    ys, xs = np.where(alpha > 0.003)
    y0, y1 = max(ys.min() - margin, 0), min(ys.max() + margin + 1, H)
    x0, x1 = max(xs.min() - margin, 0), min(xs.max() + margin + 1, W)
    a = (np.clip(alpha[y0:y1, x0:x1], 0, 1) * 255).astype(np.uint8)
    c = np.clip(rgb[y0:y1, x0:x1], 0, 255).astype(np.uint8)
    Image.fromarray(np.dstack([c, a]), "RGBA").save(f"{OUT}/layers/{name}.png")
    return {"name": name, "file": f"layers/{name}.png", "x": int(x0), "y": int(y0), "w": int(x1 - x0), "h": int(y1 - y0)}


def add(name, rgb, alpha, driver, **extra):
    rec = crop_rgba(rgb, alpha, name)
    rec["driver"] = driver
    rec.update(extra)
    layers.append(rec)
    return rec


def sprite(name, geom=None, rim=1.0, shift=(0.0, 0.0)):
    g = geom if geom is not None else group_geom(name)
    if shift != (0.0, 0.0):
        from shapely.affinity import translate
        g = translate(g, *shift)
    rgb = placed(name, shift)
    alpha = raster(g.buffer(0.15, 8))
    return with_rim(rgb, alpha, rim) if rim else (rgb, alpha)


# --- the plate: flat backdrop + every static sprite, in drawing order ----------------------------

bg = np.broadcast_to(BACKDROP, (H, W, 3)).copy()
bg_cover = np.zeros((H, W), np.float32)                     # how much of each plate pixel the sprites cover


def on_plate(rgb, a):
    global bg, bg_cover
    bg = bg * (1 - a[..., None]) + rgb * a[..., None]
    bg_cover = bg_cover * (1 - a) + a


STATIC = ["letter_I", "letter_M", "letter_P", "letter_U", "letter_R", "letter_E", "plate",
          "boiler_top", "gauge", "steam_hose", "cylinder"]
static_layers = []
for n in STATIC:
    rgb, a = sprite(n)
    on_plate(rgb, a)
    rec = crop_rgba(rgb, a, f"re_{n}")
    rec.update(driver={"type": "static"}, view="rerendered")
    static_layers.append(rec)


def placed_fit(name, angle_deg=0.0):
    """A sprite cut by its painted silhouette, warped into the rig frame by its fit: the cut's
    pivot pixel lands on the fit's construction point, rotated by angle_deg."""
    f = smeta["sprites"][name]["fit"]
    im = np.asarray(Image.open(f"{CUTS}/cut_{name}.png").convert("RGBA")).astype(np.float32)
    sc = f["units_per_px"] * A
    px_, py_ = f["pivot_px"]
    tx, ty = f["to"][0] * A + BX, f["to"][1] * A + BY
    c, s_ = math.cos(math.radians(angle_deg)) * sc, math.sin(math.radians(angle_deg)) * sc
    M = np.float32([[c, -s_, tx - (c * px_ - s_ * py_)], [s_, c, ty - (s_ * px_ + c * py_)]])
    w = cv2.warpAffine(im, M, (W, H), flags=cv2.INTER_AREA if sc < 1 else cv2.INTER_CUBIC, borderValue=0)
    return w[..., :3], w[..., 3] / 255


fitted = {n for n, s in smeta["sprites"].items() if "fit" in s}
if "gauge_face" in fitted:
    # the dial without its painted needle covers the old dial; the needle becomes a layer
    rgb, a = placed_fit("gauge_face")
    on_plate(rgb, a)
    rec = crop_rgba(rgb, a, "re_gauge_face")
    rec.update(driver={"type": "static"}, view="rerendered")
    static_layers.append(rec)
if os.path.exists(f"{CUTS}/eye_patch.json"):
    # the plate around the badge eye, repainted with the eye grown through it (eye_patch.py + a masked
    # edit): laid onto the plate through the edit's ring mask, so the eye's opening stays the frames'
    ep = json.load(open(f"{CUTS}/eye_patch.json"))
    patch = np.asarray(Image.open(f"{CUTS}/eye_patch_1k.png").convert("RGB")).astype(np.float32)
    pm = np.asarray(Image.open(f"{CUTS}/eye_patch_mask.png").convert("L").resize((patch.shape[1], patch.shape[0]))).astype(np.float32) / 255
    pm = cv2.GaussianBlur(cv2.dilate(pm, np.ones((9, 9), np.uint8)), (0, 0), 6)
    bx0, by0, bx1, by1 = ep["box"]
    sx, sy = (bx1 - bx0) * A / patch.shape[1], (by1 - by0) * A / patch.shape[0]
    M = np.float32([[sx, 0, bx0 * A + BX], [0, sy, by0 * A + BY]])
    rgb = cv2.warpAffine(patch, M, (W, H), flags=cv2.INTER_AREA)
    a = cv2.warpAffine(pm, M, (W, H), flags=cv2.INTER_AREA)
    on_plate(rgb, a)
    rec = crop_rgba(rgb, a, "re_eye_patch")
    rec.update(driver={"type": "static"}, view="rerendered")
    static_layers.append(rec)
# the plate is saved without its backdrop: the colour each pixel has before the backdrop shows through,
# and how much of it there is, so the logo can sit on any colour or image. `bg` stays composited on the
# backdrop only for what is measured from it below (the veins' chroma)
shown = bg_cover[..., None]
plate_rgb = (bg - BACKDROP * (1 - shown)) / np.maximum(shown, 1e-4) * (bg_cover > 0)[..., None]
Image.fromarray(np.dstack([np.clip(plate_rgb, 0, 255), bg_cover * 255]).round().astype(np.uint8), "RGBA").save(f"{OUT}/bg.png")
extra_layers = []
if "gauge_needle" in fitted:
    rgb, a = placed_fit("gauge_needle")
    gcp = px(*parts["gauge"]["meta"]["centre"])
    # angles clockwise from straight up; the dial runs -135..+135 with its red zone from about +55
    extra_layers.append(add("gauge_needle", rgb, a, {"type": "needle", "pivot": list(gcp), "mid": 40.0, "amp": 28.0,
                                                     "sync": "pressure", "tremble": 1.6, "tremble_hz": 7.0},
                            rerendered=True))
EYES = ["eye_open", "eye_half", "eye_closed"]
if all(n in fitted for n in EYES):
    # blink: half -> closed -> half, at fixed times in an 8 s period (one GIF loop), one of them double
    blink = {"type": "blink", "period": 8.0, "times": [1.3, 4.4, 4.75], "seq": [[0.05, 1], [0.17, 2], [0.24, 1]]}
    # the frames show only the eye's opening (soft-edged), so the blink happens inside the merged rim
    opening = Polygon(smeta["sprites"]["eye_open"]["outline"])
    inside = raster(opening.buffer(0.3, 16))
    soft_edge = cv2.GaussianBlur(raster(opening.buffer(0.9, 16)), (0, 0), 0.5 * A)
    for i, n in enumerate(EYES):
        rgb, a = placed_fit(n)
        a = a * np.maximum(inside, soft_edge)
        extra_layers.append(add(n, rgb, a, {**blink, "show": i}, rerendered=True))

# --- the rotors ---------------------------------------------------------------------------------

ROTORS = [n for n in parts if n.startswith("gear_")] + ["flywheel"]
for n in ROTORS:
    m = parts[n]["meta"]
    rgb, a = sprite(n, rim=0.7)
    add(n, rgb, a, {"type": "spin", "centre": list(px(*m["centre"])), "omega": m["omega"]}, rerendered=True)

# --- the crank rod: pin half telescopes through the knuckle, heart half swings -------------------

m = parts["crank_rod"]["meta"]
pin0, to = m["pin"], m["to"]
dx, dy = to[0] - pin0[0], to[1] - pin0[1]
L0 = math.hypot(dx, dy)
ux, uy = dx / L0, dy / L0
knuckle = shp("rod_knuckle")
kc = knuckle.centroid
kd = (kc.x - pin0[0]) * ux + (kc.y - pin0[1]) * uy
k0 = min((x - pin0[0]) * ux + (y - pin0[1]) * uy for x, y in knuckle.exterior.coords)
far = 1000
# everything on the pin's side of the knuckle, the rounded end behind the pin included: this half
# follows the pin, and what it leaves out swings with the heart half at the rest length
behind = 10.0
half_pin = Polygon([(pin0[0] - behind * ux - far * uy, pin0[1] - behind * uy + far * ux),
                    (pin0[0] - behind * ux + far * uy, pin0[1] - behind * uy - far * ux),
                    (pin0[0] + far * uy + k0 * ux, pin0[1] - far * ux + k0 * uy),
                    (pin0[0] - far * uy + k0 * ux, pin0[1] + far * ux + k0 * uy)])
rod = shp("crank_rod")
fw_c = parts["flywheel"]["meta"]["centre"]
rod_rgb = placed("crank_rod")
# the pin half carries on past the knuckle, so the rod never leaves it when the wheel pulls it out:
# one clean cross-section of the shaft, 2 units short of the knuckle's paint, extruded along the axis
rmax = math.hypot(to[0] - fw_c[0], to[1] - fw_c[1]) + m["pin_radius"]
ext = rmax - L0 + 4.0
cx_, cy_ = (xx - BX) / A, (yy - BY) / A
t_ = -(cx_ - pin0[0]) * uy + (cy_ - pin0[1]) * ux
s_src = k0 - 2.0
sxm = ((pin0[0] + s_src * ux - t_ * uy) * A + BX).astype(np.float32)
sym = ((pin0[1] + s_src * uy + t_ * ux) * A + BY).astype(np.float32)
tiled = cv2.remap(rod_rgb, sxm, sym, cv2.INTER_LINEAR)
hw = m["w"]                # the construction's pipe() takes a half width
ext_g = Polygon([(pin0[0] + (k0 - 1) * ux - hw * uy, pin0[1] + (k0 - 1) * uy + hw * ux),
                 (pin0[0] + (k0 - 1) * ux + hw * uy, pin0[1] + (k0 - 1) * uy - hw * ux),
                 (pin0[0] + (kd + ext) * ux + hw * uy, pin0[1] + (kd + ext) * uy - hw * ux),
                 (pin0[0] + (kd + ext) * ux - hw * uy, pin0[1] + (kd + ext) * uy + hw * ux)])
ext_a = raster(ext_g)
pin_rgb = np.where((ext_a > 0.01)[..., None], tiled, rod_rgb)
pin_a = np.maximum(raster(rod.buffer(0.15, 8).intersection(half_pin)), ext_a)
pin_rgb, pin_a = with_rim(pin_rgb, pin_a, 0.7)
P = px(*to)
fw_drv = {"wheel": list(px(*fw_c)), "pin_r": m["pin_radius"] * A, "pin_a0": m["pin_angle"],
          "omega": parts["flywheel"]["meta"]["omega"]}
add("crank_rod_pin", pin_rgb, pin_a, {"type": "rod_pin", "pivot": list(P), "axis": [ux, uy], "L0": L0 * A, **fw_drv}, rerendered=True)
heart_half = rod.buffer(0.15, 8).difference(half_pin).union(knuckle.buffer(0.15, 8))
rgb, a = with_rim(rod_rgb, raster(heart_half), 0.7)
rod_heart = {"type": "rod_heart", "pivot": list(P), "a0": math.atan2(pin0[1] - to[1], pin0[0] - to[0]), **fw_drv}
add("crank_rod_heart", rgb, a, rod_heart, rerendered=True)
rgb, a = sprite("tendril_to_flywheel")
add("tendril_fw", rgb, a, rod_heart, rerendered=True)

# --- the piston train --------------------------------------------------------------------------

cm = parts["conrod"]["meta"]
pm = dict(parts["crank_pin"]["meta"])
R_ANIM = 7.0               # the 22-unit conrod with the construction's 10.5-unit crank runs the crosshead into the gear
gc = parts["gear_crank"]["meta"]["centre"]
axis_y = parts["cylinder"]["meta"]["axis_y"]
slider = {"gear": list(px(*gc)), "r": R_ANIM * A, "a0": pm["angle"], "L": cm["length"] * A,
          "axis_y": px(0, axis_y)[1], "x0": px(cm["from"][0], 0)[0]}
prod = shp("piston_rod")
stroke = 2 * R_ANIM + 2
b = prod.bounds
rod_rgb = placed("piston_rod")
x_s0, x_s1 = px(b[0] + 1.0, 0)[0], px(b[0] + 4.0, 0)[0]
sxm = (x_s0 + np.mod(xx - x_s0, x_s1 - x_s0)).astype(np.float32)
tiled = cv2.remap(rod_rgb, sxm, yy, cv2.INTER_LINEAR)
ext_a = raster(Polygon([(b[0] - stroke, b[1]), (b[0] + 0.5, b[1]), (b[0] + 0.5, b[3]), (b[0] - stroke, b[3])]))
rgb = np.where((ext_a > 0.01)[..., None], tiled, rod_rgb)
rgb, a = with_rim(rgb, np.maximum(raster(prod.buffer(0.15, 8)), ext_a), 0.5)
add("piston_rod", rgb, a, {"type": "slider", **slider}, rerendered=True)
rgb, a = sprite("cylinder")
add("cylinder_cap", rgb, a, {"type": "static"}, rerendered=True)
rgb, a = sprite("crosshead")
add("crosshead", rgb, a, {"type": "slider", **slider}, rerendered=True)
rgb, a = sprite("conrod")
add("conrod", rgb, a, {"type": "conrod", **slider, "from": list(px(*cm["from"])),
                       "ang0": math.atan2(cm["to"][1] - cm["from"][1], cm["to"][0] - cm["from"][0])}, rerendered=True)
# the pin sits on the animation's 7-unit crank circle at phase 0
a0 = pm["angle"]
shift = ((R_ANIM - pm["radius"]) * math.cos(a0), (R_ANIM - pm["radius"]) * math.sin(a0))
rgb, a = sprite("crank_pin", shift=shift)
add("crank_pin", rgb, a, {"type": "orbit", "centre": list(px(*gc)), "r": R_ANIM * A, "a0": a0, "omega": 1.0}, rerendered=True)

# --- the organism -------------------------------------------------------------------------------

# knot tendril meshes: segments per tendril, the fraction of its length at the base left on the body,
# and how far (units) the baked dark rim and its blur reach past a silhouette
N_SEG, BASE, RIM_REACH = 14, 0.12, 2.0


def strand_geometry(root, parent=None, reach=RIM_REACH, cap_base=False):
    """A knot tendril as a strip mesh's rest pose, in rig px: its path resampled to N_SEG equal
    segments (the tip pushed out past the painted cap), the half-width at each sample (the path's
    width plus `reach`: the baked dark rim and its blur, and any thorns), and for a branch the parent
    sample it grows from. With cap_base the strip also starts behind the path, over a free end's cap."""
    m = parts[root]["meta"]
    pts = np.array(m["path"], float)
    d = pts[-1] - pts[-2]
    pts = np.vstack([pts, pts[-1] + d / np.hypot(*d) * (m["w"][1] / 2 + reach)])
    if cap_base:
        # a free base end has a painted cap behind the path's start: push the strip back over it
        d0 = pts[0] - pts[1]
        pts = np.vstack([pts[0] + d0 / np.hypot(*d0) * (m["w"][0] / 2 + reach), pts])
    seg = np.hypot(*np.diff(pts, axis=0).T)
    s = np.concatenate([[0], np.cumsum(seg)])
    u = np.linspace(0, s[-1], N_SEG + 1)
    res = np.stack([np.interp(u, s, pts[:, 0]), np.interp(u, s, pts[:, 1])], 1)
    w0, w1 = m["w"]
    hw = (w0 + (w1 - w0) * u / s[-1]) / 2 + reach
    g = {"name": root, "path": [list(px(*q)) for q in res], "hw": list(hw * A)}
    if parent is not None:
        pp = np.array(parent["path"])
        g["parent"] = parent["name"]
        g["attach"] = int(np.argmin(np.hypot(*(pp - np.array(px(*res[0]))).T)))
    return g


def strip(g, u0=0.0, u1=1.0):
    """The rest-pose strip of a strand between fractions u0 and u1 of its length, as a polygon in rig px."""
    P, hw = np.array(g["path"]), np.array(g["hw"])
    k0, k1 = int(round(u0 * N_SEG)), int(round(u1 * N_SEG)) + 1
    d = np.gradient(P, axis=0)
    n = np.stack([-d[:, 1], d[:, 0]], 1) / np.hypot(*d.T)[:, None]
    L, R = P + n * hw[:, None], P - n * hw[:, None]
    return np.vstack([L[k0:k1], R[k0:k1][::-1]])


def poly_mask(poly):
    im = Image.new("L", (W * SS, H * SS), 0)
    ImageDraw.Draw(im).polygon([(x * SS, y * SS) for x, y in poly], fill=255)
    return np.asarray(im.resize((W, H), Image.LANCZOS)).astype(np.float32) / 255


for n, drv in (("heart", {"type": "pulse", "centre": list(px(*parts["heart"]["meta"]["centre"])), "amp": 0.03, "sync": "crank", "phase": 0.0}),
               ("knot", {"type": "pulse", "centre": list(px(*parts["knot"]["meta"]["centre"])), "amp": 0.04, "period": 2.6, "phase": 1.3})):
    rgb, a = sprite(n)
    body = np.ones_like(a)
    if n == "knot":
        # the knot's tendrils become strip meshes skinned on their paths; each pixel of the sprite goes to
        # the tendril whose centreline is nearest, except a tendril's first BASE of length, which stays on
        # the body (the mesh barely moves there, so the joint does not open)
        g1 = strand_geometry("knot_root_1")
        strands = [strand_geometry("knot_root_0"), g1, strand_geometry("knot_root_1b", g1), strand_geometry("knot_root_2")]
        dist, own = [], []
        for g in strands:
            line = np.full((H, W), 255, np.uint8)
            cv2.polylines(line, [np.round(np.array(g["path"])).astype(np.int32)], False, 0, 1)
            dist.append(cv2.distanceTransform(line, cv2.DIST_L2, 5))
            own.append(poly_mask(strip(g)))
        nearest = np.argmin(np.stack(dist), 0)
        for k, g in enumerate(strands):
            # a branch's base rides on its parent, so all of it is the branch's
            base = poly_mask(strip(g, 0.0, 0.0 if "parent" in g else BASE))
            mine = own[k] * (nearest == k) * (1 - base)
            # along its sides the body loses a little more than the strand takes, or the anti-aliased
            # strip edge leaves the faint tail of the rim behind as a ghost line on the plate; across
            # the base the two meet exactly, or the joint opens
            grow = lambda m: cv2.dilate(m, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (9, 9)))
            body -= np.maximum(mine, grow(mine) * (1 - grow(base)))
            # every tendril curls the same way, counter-clockwise, over to the left like a breaking wave
            g["curl_sign"] = -1.0
            # one phase for all: they bend in parallel, so neighbours keep their spacing (STRAND_CLEAR)
            g["phase"] = 0.0
            add(f"knot_strand_{k}", rgb, a * mine,
                {"type": "strand", "follow": "knot", "strand": g, "period": 8.0, "sway_deg": 5.0, "curl_deg": 22.0,
                 **({"parent_strand": g1} if "parent" in g else {})}, rerendered=True)
        body = np.clip(body, 0, 1)
    add(n, rgb, a * body, drv, rerendered=True)
    raw = placed(n)
    chroma = raw.max(axis=2) - raw.min(axis=2)
    ga = raster(group_geom(n)) * np.clip((chroma - 40) / 70, 0, 1) * body
    add(f"{n}_glow", raw, ga, {"type": "glow", "alpha": 0.45, "follow": n,
                                **({"sync": "crank", "phase": 0.0} if n == "heart" else {"period": drv["period"], "phase": drv["phase"]})})
# the thorny tendril between the R and the E: a strip mesh on its path, anchored at its thick lower end
# under the heart tissue; rigid along its first half, its outer half curls into its own bend and unrolls
g = strand_geometry("tendril_over_e", reach=8.0, cap_base=True)
rgb, a = sprite("tendril_over_e")
P = np.array(g["path"])
turn = np.diff(np.unwrap(np.arctan2(*np.diff(P, axis=0).T[::-1])))
g["curl_sign"], g["phase"] = float(np.sign(turn.sum()) or 1.0), 1.3
outside = (a * (1 - poly_mask(strip(g)))).sum() / a.sum()
print(f"tendril_over_e: {100 * outside:.2f}% of its pixels fall outside its strip")
add("tendril_e", rgb, a, {"type": "strand", "strand": g, "period": 8.0, "sway_deg": 0.0, "curl_deg": 75.0,
                          "free_from": 0.5}, rerendered=True)
# veins painted into the R, E and plate: glow pulses taken from the plate
chroma = bg.max(axis=2) - bg.min(axis=2)
veins = unary_union([shp(n) for n in parts if n.startswith("vein_")]).buffer(1.6, 8)
add("veins", bg, raster(veins) * np.clip((chroma - 40) / 70, 0, 1), {"type": "glow", "sync": "crank", "phase": -0.6, "alpha": 0.55})

# --- steam: procedural puffs (the sheet has no steam) ------------------------------------------


def cloud(r, seed, colour=(205, 236, 236)):
    """A soft puff of radius r px: overlapping gaussian lobes broken up by low-frequency noise."""
    rng = np.random.default_rng(seed)
    n = int(r * 3)
    yy_, xx_ = np.mgrid[0:n, 0:n].astype(np.float32)
    a = np.zeros((n, n), np.float32)
    for _ in range(7):
        cx, cy = n / 2 + rng.normal(0, r * 0.35), n / 2 + rng.normal(0, r * 0.3)
        rr = r * rng.uniform(0.45, 0.75)
        a += np.exp(-((xx_ - cx) ** 2 + (yy_ - cy) ** 2) / (2 * rr ** 2))
    noise = cv2.GaussianBlur(rng.random((n, n)).astype(np.float32), (0, 0), r * 0.18)
    noise = (noise - noise.min()) / (noise.max() - noise.min() + 1e-6)
    a = np.clip(a / a.max() * (0.65 + 0.7 * noise) - 0.15, 0, 1) ** 1.3
    shade = 0.82 + 0.18 * (1 - yy_ / n)                     # a little lighter on top
    rgb = np.dstack([np.full((n, n), c, np.float32) * shade for c in colour])
    return rgb, a


sprites = {}


def puff_sprite(name, r, seed):
    rgb, a = cloud(r, seed)
    Image.fromarray(np.dstack([np.clip(rgb, 0, 255).astype(np.uint8), (a * 255).astype(np.uint8)]), "RGBA").save(f"{OUT}/layers/{name}.png")
    n = a.shape[0]
    sprites[name] = {"name": name, "file": f"layers/{name}.png", "x": 0, "y": 0, "w": n, "h": n, "cx": n / 2, "cy": n / 2,
                     "driver": {"type": "sprite"}}
    return name


puffs = [puff_sprite(f"puff_{i}", (4.5 + 0.8 * i) * A, 11 + i) for i in range(4)]
ex = [puff_sprite(f"exhaust_{i}", (1.8 + 0.4 * i) * A, 31 + i) for i in range(2)]
vb = shp("boiler_vent").bounds
cb = shp("cylinder").bounds
cyl_x1 = parts["cylinder"]["meta"]["x"][1]
emitters = [{"name": "vent", "sprites": puffs, "origin": list(px((vb[0] + vb[2]) / 2, vb[1])), "dir": [0.0, -1.0],
             "speed": 12 * A, "life": 5.0, "rate": 2.5, "thicken": "pressure", "grow": [0.55, 2.4], "fade_in": 0.3, "fade_out": 0.5,
             "sway": 3.4 * A, "alpha": 0.85},
            {"name": "exhaust", "sprites": ex, "origin": list(px(cyl_x1 - 4, cb[1] + 1)), "dir": [0.0, -1.0],
             "speed": 10 * A, "life": 1.6, "rate": 0.0, "grow": [0.6, 1.8], "fade_in": 0.15, "fade_out": 0.5,
             "sway": 1.1 * A, "alpha": 0.75, "sync": "stroke"}]

order = static_layers + extra_layers + [l for l in layers if l["name"] == "tendril_e"] + \
        [l for l in layers if l["name"] in ROTORS] + \
        [l for l in layers if l["name"] in ("crank_rod_pin", "crank_rod_heart", "tendril_fw", "piston_rod", "cylinder_cap",
                                             "crosshead", "conrod", "crank_pin", "heart", "knot")] + \
        [l for l in layers if l["driver"]["type"] == "strand" and l["name"] != "tendril_e"] + \
        [l for l in layers if l["driver"]["type"] == "glow"]
# boiler pressure, shared by the gauge needle and the chimney: it builds over the first `rise` of
# each crank turn and falls back over the rest; the chimney's puffs are denser and bigger with it
PRESSURE = {"phase0": 0.0, "rise": 0.75}
# wind to the right on all steam: speed (rig px/s) times 1 + the sum of slow sines [amp, period s,
# phase]; the periods divide 8 s, so a looping GIF of two crank turns repeats exactly, and the
# amplitudes sum below 1, so the wind never turns round
WIND = {"speed": 20 * A, "var": [[0.55, 8.0, 0.0], [0.25, 8.0 / 3, 1.7]], "catch": 0.7}
rig = {"w": W, "h": H, "pressure": PRESSURE, "wind": WIND, "bg": "bg.png", "backdrop": "#%02x%02x%02x" % tuple(int(c) for c in BACKDROP), "scale": A, "source": "sprite sheet only",
       "layers": order, "sprites": sprites, "emitters": emitters, "crank_hz": 0.25}
json.dump(rig, open(f"{OUT}/rig.json", "w"), indent=1)
print(len(order), "layers,", len(sprites), "steam sprites,", f"{W}x{H}")
