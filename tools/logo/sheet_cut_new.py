"""Cut the added sprites out of the painted sheet by their PAINTED silhouette and fit them to the logo.

python sheet_cut_new.py <painted sheet> <sheet_v2.json> <parts.json> <xform.json> <bg.png> <outdir>

The model paints a bezel outside the gauge disc and flesh around the eye's almond, so the vector
outline would cut those off: each sprite is keyed off the flat black instead (largest component,
holes filled so the pupil stays), then fitted - the gauge face's bezel to the gauge radius, the
needle's hub to the gauge centre with its tip on the tick ring, the eye frames by their cell's own mapping (one placement for
all three, so they swap as frames). The fit goes into sheet_v2.json."""
import json, math, sys
import numpy as np, cv2
from PIL import Image, ImageDraw
from scipy.ndimage import binary_fill_holes

SHEET, META, PARTS, XFORM, BG, OUT = sys.argv[1:7]
r = np.asarray(Image.open(SHEET).convert("RGB").resize((2048, 2048))).astype(np.float32)
m = json.load(open(META))
names = ["gauge_face", "gauge_needle", "eye_open", "eye_half", "eye_closed"]
cut = {}
for n in names:
    x, y, w, h = m["sprites"][n]["cell"]
    x0, y0, x1, y1 = x - 20, y - 20, x + w + 20, y + h + 20
    sub = r[y0:y1, x0:x1]
    lum = sub.max(2)
    solid = binary_fill_holes(cv2.morphologyEx((lum > 22).astype(np.uint8), cv2.MORPH_OPEN, np.ones((3, 3), np.uint8)) > 0)
    _, lab, st, _ = cv2.connectedComponentsWithStats(solid.astype(np.uint8))
    solid = lab == 1 + np.argmax(st[1:, cv2.CC_STAT_AREA])
    edge = np.clip((lum - 10) / 25, 0, 1)
    a = np.where(cv2.erode(solid.astype(np.uint8), np.ones((5, 5), np.uint8)) > 0, 1.0, edge * solid)
    a = cv2.GaussianBlur(a.astype(np.float32), (0, 0), 0.6)
    cut[n] = dict(rgba=np.dstack([sub, a * 255]).astype(np.uint8), box=(x0, y0), solid=solid)
    Image.fromarray(cut[n]["rgba"], "RGBA").save(f"{OUT}/cut_{n}.png")

P = {p["name"]: p for p in json.load(open(PARTS))}
gc, gr = P["gauge"]["meta"]["centre"], P["gauge"]["meta"]["r"]
(cx, cy), rad = cv2.minEnclosingCircle(np.argwhere(cut["gauge_face"]["solid"])[:, ::-1].astype(np.float32))
fits = {"gauge_face": {"pivot_px": [cx, cy], "to": gc, "units_per_px": (gr + 0.6) / rad}}
s = cut["gauge_needle"]["solid"]
wid = s.sum(1)
hub_y = int(np.argmax(wid))
# the needle reaches the tick ring: 0.63 of the bezel's outer radius, inside the glass (which ends near 0.72)
tip_y = int(np.where(s.any(1))[0].min())
fits["gauge_needle"] = {"pivot_px": [float(np.where(s[hub_y])[0].mean()), hub_y], "to": gc,
                        "units_per_px": 0.63 * (gr + 0.6) / (hub_y - tip_y)}
for n in names[2:]:
    sp = m["sprites"][n]
    fits[n] = {"pivot_px": [sp["cell"][0] - cut[n]["box"][0], sp["cell"][1] - cut[n]["box"][1]], "to": sp["origin"],
               "units_per_px": 1 / sp["scale"]}
for n in names:
    m["sprites"][n]["fit"] = fits[n]
    m["sprites"][n]["cut_box"] = list(cut[n]["box"])
json.dump(m, open(META, "w"), indent=1, default=float)

tiles = [Image.fromarray(cut[n]["rgba"], "RGBA") for n in names]
W = sum(t.width for t in tiles) + 30 * (len(tiles) + 1)
H = max(t.height for t in tiles) + 70
cb = Image.new("RGB", (W, H))
d = ImageDraw.Draw(cb)
for yy in range(0, H, 16):
    for xx in range(0, W, 16):
        d.rectangle([xx, yy, xx + 15, yy + 15], fill=(70, 70, 78) if (xx // 16 + yy // 16) % 2 else (44, 44, 50))
xx = 30
for n, t in zip(names, tiles):
    cb.paste(t, (xx, 20), t)
    d.text((xx + 4, H - 36), n, fill=(255, 200, 40))
    xx += t.width + 30
cb.save(f"{OUT}/cutouts_new.png")

X = json.load(open(XFORM))
A, BX, BY = X["a"] * 2, X["bx"] * 2, X["by"] * 2
bg = Image.open(BG).convert("RGBA")


def place(n, deg=0.0):
    f = fits[n]
    sc = f["units_per_px"] * A
    px, py = f["pivot_px"]
    tx, ty = f["to"][0] * A + BX, f["to"][1] * A + BY
    c, s_ = math.cos(math.radians(deg)) * sc, math.sin(math.radians(deg)) * sc
    M = np.float32([[c, -s_, tx - (c * px - s_ * py)], [s_, c, ty - (s_ * px + c * py)]])
    w = cv2.warpAffine(cut[n]["rgba"].astype(np.float32), M, bg.size, flags=cv2.INTER_AREA, borderValue=0)
    return Image.fromarray(np.clip(w, 0, 255).astype(np.uint8), "RGBA")


out = bg
for n, deg in (("gauge_face", 0), ("gauge_needle", 60), ("eye_open", 0)):
    out = Image.alpha_composite(out, place(n, deg))
out = out.convert("RGB")
gx, gy = gc[0] * A + BX, gc[1] * A + BY
ex, ey = m["sprites"]["eye_open"]["origin"]
out.crop((int(gx) - 250, int(gy) - 150, int(gx) + 250, int(gy) + 150)).save(f"{OUT}/place_gauge.png")
out.crop((int(ex * A + BX) - 250, int(ey * A + BY) - 120, int(ex * A + BX) + 330, int(ey * A + BY) + 200)).save(f"{OUT}/place_eye.png")
print(json.dumps(fits, default=float))
