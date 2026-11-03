"""Vector sprite sheet: python sprite_sheet.py <parts.json> <outdir> [size]

Every letter and part of the construction, white on black, at ONE shared scale (the largest that
packs into a size x size square), so every sprite has the same detail density. Writes
sheet.png (clean, for the model), sheet_labelled.png (for review) and sheet.json (each sprite's
cell, scale and construction origin, so a render of the sheet cuts back into sprites)."""
import json, sys
from PIL import Image, ImageDraw
from shapely.geometry import Polygon
from shapely.ops import unary_union

parts_f, out = sys.argv[1:3]
SIZE = int(sys.argv[3]) if len(sys.argv) > 3 else 2048
parts = {p["name"]: p for p in json.load(open(parts_f))}
GROUPS = [
    ("letter_I", ["letter_I"]), ("letter_M", ["letter_M"]), ("letter_P", ["letter_P"]),
    ("letter_U", ["letter_U"]), ("letter_R", ["letter_R"]), ("letter_E", ["letter_E"]),
    ("plate", ["plate"]),
    ("boiler_top", ["boiler_dome", "boiler_vent"]),
    ("gauge", ["gauge_flange", "gauge_pipe", "gauge_union", "gauge"]),
    ("steam_hose", ["boiler_outlet", "steam_hose", "steam_hose_ferrule_0", "steam_hose_ferrule_1"]),
    ("cylinder", ["cylinder", "gland"]),
    ("piston_rod", ["piston_rod"]), ("crosshead", ["crosshead"]), ("conrod", ["conrod"]), ("crank_pin", ["crank_pin"]),
    ("crank_rod", ["crank_rod", "rod_knuckle"]),
    ("flywheel", ["flywheel"]),
    ("gear_crank", ["gear_crank"]), ("gear_m_stroke", ["gear_m_stroke"]), ("gear_p_stem", ["gear_p_stem"]),
    ("gear_p_void", ["gear_p_void"]), ("gear_p_bowl", ["gear_p_bowl"]), ("gear_p_stroke", ["gear_p_stroke"]),
    ("gear_pinion", ["gear_pinion"]),
    ("heart", ["heart"]),
    ("sac", ["sac", "sac_peak", "sac_arm", "sac_root", "drip_0", "drip_1", "drip_2", "drip_root", "droplet", "sac_arm_knob"]),
    ("knot", ["knot", "knot_root_0", "knot_root_1", "knot_root_1b", "knot_root_2", "knot_pustules"]),
    ("tendril_to_flywheel", ["tendril_to_flywheel"]), ("tendril_over_e", ["tendril_over_e"]),
]
grooves = unary_union([unary_union([Polygon(e, h) for e, h in parts[n]["geom"]])
                       for n in parts if parts[n]["cut"]])
shapes = []
for name, members in GROUPS:
    g = unary_union([unary_union([Polygon(e, h) for e, h in parts[m]["geom"]]) for m in members])
    if name in ("sac", "letter_R", "letter_E", "plate"):
        g = g.difference(grooves)      # contour lines and veins cut in, as the construction draws them
    shapes.append((name, g))

GAP, MARGIN = 6.0, 4.0                 # construction units between cells / around each sprite


def pack(scale):
    """Shelf-pack the sprites, tallest first; return placements or None if they overflow."""
    order = sorted(shapes, key=lambda s: -(s[1].bounds[3] - s[1].bounds[1]))
    x = y = shelf = 0.0
    place = {}
    for name, g in order:
        x0, y0, x1, y1 = g.bounds
        w, h = (x1 - x0 + 2 * MARGIN) * scale, (y1 - y0 + 2 * MARGIN) * scale
        if x + w > SIZE:
            x, y, shelf = 0.0, y + shelf + GAP * scale, 0.0
        if w > SIZE or y + h > SIZE:
            return None
        place[name] = (x, y, w, h)
        x += w + GAP * scale
        shelf = max(shelf, h)
    return place


lo, hi = 0.5, 20.0
for _ in range(40):
    mid = (lo + hi) / 2
    (lo, hi) = (mid, hi) if pack(mid) else (lo, mid)
scale = lo
place = pack(scale)
SS = 3
im = Image.new("L", (SIZE * SS, SIZE * SS), 0)
d = ImageDraw.Draw(im)
meta = {"size": SIZE, "scale": scale, "sprites": {}}
for name, g in shapes:
    px, py, w, h = place[name]
    x0, y0, _, _ = g.bounds
    T = lambda pts: [((x - x0 + MARGIN) * scale * SS + px * SS, (y - y0 + MARGIN) * scale * SS + py * SS) for x, y in pts]
    for q in (g.geoms if hasattr(g, "geoms") else [g]):
        d.polygon(T(q.exterior.coords), fill=255)
        for hh in q.interiors:
            d.polygon(T(hh.coords), fill=0)
    meta["sprites"][name] = {"cell": [round(px), round(py), round(w), round(h)], "origin": [x0 - MARGIN, y0 - MARGIN],
                             "members": dict(GROUPS)[name]}
sheet = im.resize((SIZE, SIZE), Image.LANCZOS).convert("RGB")
sheet.save(f"{out}/sheet.png")
lab = sheet.copy(); dl = ImageDraw.Draw(lab)
for name, s in meta["sprites"].items():
    x, y, w, h = s["cell"]
    dl.rectangle([x, y, x + w, y + h], outline=(70, 110, 200), width=2)
    dl.text((x + 4, y + 3), name, fill=(255, 200, 40))
lab.save(f"{out}/sheet_labelled.png")
json.dump(meta, open(f"{out}/sheet.json", "w"), indent=1)
used = max(s["cell"][1] + s["cell"][3] for s in meta["sprites"].values())
print(f"scale {scale:.2f} px/unit (letters {100*scale:.0f} px tall), {len(shapes)} sprites, height used {used}/{SIZE}")
