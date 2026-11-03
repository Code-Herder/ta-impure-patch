"""Add sprites to the sprite sheet's empty band: python sheet_add.py <parts.json> <sheet.json> <render.png> <outdir>

The gauge face (dial without its needle), the needle (pointing up, pivot recorded) and the badge's
eye in three frames (open, half, closed: one outline, so a blink is a frame swap). New sprites are
drawn at ZOOM times the sheet scale so the model has room for detail; sheet_v2.json records each
sprite's own scale. Writes the white-on-black layout of the new sprites, the edit source (the
render with those silhouettes pasted in), the edit mask and a labelled preview."""
import json, math, sys
import numpy as np
from PIL import Image, ImageDraw
from shapely.geometry import Polygon, Point
from shapely.affinity import rotate, translate
from shapely.ops import unary_union

PARTS, SHEET_JSON, RENDER, OUT = sys.argv[1:5]
ZOOM = 2.5
parts = {p["name"]: p for p in json.load(open(PARTS))}
meta = json.load(open(SHEET_JSON))
S = meta["scale"] * ZOOM
gm = parts["gauge"]["meta"]
gc, gr = gm["centre"], gm["r"]

# the dial's outer disc (the construction's gauge has its needle and ticks cut in as holes)
face = Polygon(Polygon(parts["gauge"]["geom"][0][0]).exterior)
# needle pointing up from the gauge centre: hub, tapered blade, short tail
L, tail = 0.82 * gr, 0.22 * gr
blade = Polygon([(gc[0] - 0.75, gc[1]), (gc[0] - 0.12, gc[1] - L), (gc[0] + 0.12, gc[1] - L), (gc[0] + 0.75, gc[1]),
                 (gc[0] + 0.45, gc[1] + tail), (gc[0] - 0.45, gc[1] + tail)])
needle = unary_union([blade, Point(gc).buffer(1.5, 24)])
# the badge eye: an almond, its outer corner lower, like the original render's
EYE_C, EYE_W, EYE_H, EYE_TILT = (392.5, 142.0), 34.0, 19.0, 10.0
pts = []
for i in range(81):
    u = -1 + 2 * i / 80
    pts.append((EYE_C[0] + u * EYE_W / 2, EYE_C[1] - 0.62 * EYE_H * (1 - u * u) ** 0.75))
for i in range(80, -1, -1):
    u = -1 + 2 * i / 80
    pts.append((EYE_C[0] + u * EYE_W / 2, EYE_C[1] + 0.38 * EYE_H * (1 - u * u) ** 0.9))
eye = rotate(Polygon(pts), EYE_TILT, origin=EYE_C)

NEW = [("gauge_face", face, {"members": ["gauge"], "pivot": gc}),
       ("gauge_needle", needle, {"members": [], "pivot": gc, "rest_deg": -90}),
       ("eye_open", eye, {"members": [], "frame": 0, "outline": list(eye.exterior.coords)}),
       ("eye_half", eye, {"members": [], "frame": 1, "outline": list(eye.exterior.coords)}),
       ("eye_closed", eye, {"members": [], "frame": 2, "outline": list(eye.exterior.coords)})]
SIZE = meta["size"]
top = max(s["cell"][1] + s["cell"][3] for s in meta["sprites"].values()) + 60
MARGIN, GAP = 3.0, 50
x = 40
SS = 3
lay = Image.new("L", (SIZE * SS, SIZE * SS), 0)
d = ImageDraw.Draw(lay)
cells = {}
for name, g, extra in NEW:
    x0, y0, x1, y1 = g.bounds
    w, h = (x1 - x0 + 2 * MARGIN) * S, (y1 - y0 + 2 * MARGIN) * S
    px, py = x, top
    T = lambda pts: [((a - x0 + MARGIN) * S * SS + px * SS, (b - y0 + MARGIN) * S * SS + py * SS) for a, b in pts]
    for q in (g.geoms if hasattr(g, "geoms") else [g]):
        d.polygon(T(q.exterior.coords), fill=255)
        for hh in q.interiors:
            d.polygon(T(hh.coords), fill=0)
    cells[name] = (px, py, w, h)
    meta["sprites"][name] = {"cell": [round(px), round(py), round(w), round(h)], "origin": [x0 - MARGIN, y0 - MARGIN],
                             "scale": S, **extra}
    x += w + GAP
assert x < SIZE and top + max(c[3] for c in cells.values()) < SIZE, "new sprites overflow the sheet"
lay = np.asarray(lay.resize((SIZE, SIZE), Image.LANCZOS))
Image.fromarray(lay).convert("RGB").save(f"{OUT}/layout_new.png")
src = np.asarray(Image.open(RENDER).convert("RGB").resize((SIZE, SIZE))).astype(np.float32)
a = lay[..., None].astype(np.float32) / 255
Image.fromarray((src * (1 - a) + 255 * a).astype(np.uint8)).save(f"{OUT}/edit_source.png")
mask = Image.new("L", (SIZE, SIZE), 0)
dm = ImageDraw.Draw(mask)
for px, py, w, h in cells.values():
    dm.rectangle([px - 20, py - 20, px + w + 20, py + h + 20], fill=255)
mask.save(f"{OUT}/mask_new.png")
prev = Image.open(f"{OUT}/edit_source.png").copy()
dp = ImageDraw.Draw(prev)
for n, (px, py, w, h) in cells.items():
    dp.rectangle([px, py, px + w, py + h], outline=(70, 110, 200), width=2)
    dp.text((px + 4, py + 3), n, fill=(255, 200, 40))
prev.save(f"{OUT}/sheet_v2_labelled.png")
json.dump(meta, open(f"{OUT}/sheet_v2.json", "w"), indent=1)
print({n: [round(v) for v in c] for n, c in cells.items()})
