"""Prepare the masked edit that merges the badge eye into the plate.

python eye_patch.py <rigdir> <sheet_v2.json> <xform.json> <outdir>

Crops the rig's plate with the open eye on it around the eye, enlarges it to about 1376 px wide,
and writes the edit source and a ring mask: the eye's painted silhouette grown by RING units, minus
its opening (the almond, grown 1 unit), which stays as it is. eye_patch.json records the crop box
in construction units, so the edited patch maps back onto the plate."""
import json, sys
import numpy as np, cv2
from PIL import Image, ImageDraw

RIG, META, XFORM, OUT = sys.argv[1:5]
rig = json.load(open(f"{RIG}/rig.json"))
meta = json.load(open(META))
A = rig["scale"]
X = json.load(open(XFORM))
K = A / X["a"]
BX, BY = X["bx"] * K, X["by"] * K
RING = 7.0
eye = next(l for l in rig["layers"] if l["name"] == "eye_open")
outline = meta["sprites"]["eye_open"]["outline"]
xs, ys = [p[0] for p in outline], [p[1] for p in outline]
cx, cy = (min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2
box = [cx - 38, cy - 24, cx + 38, cy + 24]                       # construction units
x0, y0, x1, y1 = [int(round(v)) for v in (box[0] * A + BX, box[1] * A + BY, box[2] * A + BX, box[3] * A + BY)]
bg = np.asarray(Image.open(f"{RIG}/bg.png").convert("RGB")).astype(np.float32)
im = np.asarray(Image.open(f"{RIG}/{eye['file']}").convert("RGBA")).astype(np.float32)
comp = bg.copy()
ex, ey, ew, eh = eye["x"], eye["y"], eye["w"], eye["h"]
a = im[..., 3:4] / 255
comp[ey:ey + eh, ex:ex + ew] = comp[ey:ey + eh, ex:ex + ew] * (1 - a) + im[..., :3] * a
crop = comp[y0:y1, x0:x1]
Z = 1376 / crop.shape[1]
big = cv2.resize(crop, (1376, int(round(crop.shape[0] * Z))), interpolation=cv2.INTER_CUBIC)
Image.fromarray(np.clip(big, 0, 255).astype(np.uint8)).save(f"{OUT}/eye_patch_source.png")
# ring mask in the enlarged crop's pixels
sil = np.zeros(bg.shape[:2], np.uint8)
sil[ey:ey + eh, ex:ex + ew] = (im[..., 3] > 60).astype(np.uint8)
sil = sil[y0:y1, x0:x1]
sil = cv2.resize(sil, (big.shape[1], big.shape[0]), interpolation=cv2.INTER_NEAREST)
r = int(RING * A * Z)
grown = cv2.dilate(sil, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (2 * r + 1,) * 2))
op = Image.new("L", (big.shape[1], big.shape[0]), 0)
ImageDraw.Draw(op).polygon([((px * A + BX - x0) * Z, (py * A + BY - y0) * Z) for px, py in outline], fill=1)
op = cv2.dilate(np.asarray(op), cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (int(2 * A * Z) + 1,) * 2))
# the plate's vein groove forks below and right of the eye: take its two legs into the merge too, short of
# the plate's bottom bevel
legs = Image.new("L", (big.shape[1], big.shape[0]), 0)
lx0, ly0, lx1, ly1 = cx + 4, cy + 4, cx + 27, box[3] - 3.3
ImageDraw.Draw(legs).rectangle([((v - box[0]) * A * Z) for v in (lx0,)] + [((ly0 - box[1]) * A * Z)] +
                               [((lx1 - box[0]) * A * Z), ((ly1 - box[1]) * A * Z)], fill=1)
mask = ((grown > 0) | (np.asarray(legs) > 0)) & ~(op > 0)
Image.fromarray((mask * 255).astype(np.uint8)).save(f"{OUT}/eye_patch_mask.png")
prev = big.copy()
prev[mask] = prev[mask] * 0.5 + np.array([255, 60, 60]) * 0.5
Image.fromarray(np.clip(prev, 0, 255).astype(np.uint8)).save(f"{OUT}/eye_patch_mask_preview.png")
json.dump({"box": box, "ring": RING, "size": [big.shape[1], big.shape[0]]}, open(f"{OUT}/eye_patch.json", "w"), indent=1)
print("crop", crop.shape[1], "x", crop.shape[0], "-> enlarged", big.shape[1], "x", big.shape[0], "zoom %.2f" % Z)
