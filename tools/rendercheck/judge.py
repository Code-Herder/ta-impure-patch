"""The render check's scores: each subject's picture on Impure's renderer against the engine's own."""
import csv
import json
from pathlib import Path

import numpy as np
from PIL import Image

import sheets

HERE = Path(__file__).resolve().parent
ACCEPTED = HERE / "accepted"
OUTLINE, COLOUR = 0.01, 0.08    # the most of a picture that may differ, unless accepted
SLACK = 0.005                   # past an accepted score before it counts as worse
# pixels a score over its limit must also pass: on a box a few pixels across, one pixel is a percent. The
# pixel noise of the 2026-12-12 runs reaches 4 (small heaps); the fewest a real difference had was 9 (a wire)
FEW = 6
STRAY = 20                      # pixels drawn by one renderer alone where nothing stands that pass
BARE = 8                        # of 255: nearer the ground's colour than this is ground
FAR = 60                        # of 255, in the channel that differs most: another colour


def grow(mask):
    out = mask.copy()
    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1):
            out |= np.roll(mask, (dy, dx), (0, 1))
    return out


def apart(a, b):
    """Where `a` has a colour that `b` has none like within a pixel."""
    best = np.full(a.shape[:2], 256)
    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1):
            best = np.minimum(best, np.abs(a - np.roll(b, (dy, dx), (0, 1))).max(axis=2))
    return best > FAR


def ground_of(picture):
    """The flat ground's colour: the commonest of the picture's."""
    flat = (picture[::4, ::4] * np.array([65536, 256, 1])).sum(axis=2).ravel()
    v = np.bincount(flat).argmax()
    return np.array([v >> 16, v >> 8 & 255, v & 255])


def score(a, b, bg_a, bg_b):
    """(outline, colour, what differs, whether it reaches its box's edge) of one subject's two boxes."""
    sa, sb = np.abs(a - bg_a).max(axis=2) > BARE, np.abs(b - bg_b).max(axis=2) > BARE
    both = sa & sb
    whole = int((sa | sb).sum())
    if not whole:
        return None
    line = (sa & ~grow(sb)) | (sb & ~grow(sa))
    far = (apart(a, b) | apart(b, a)) & both
    edge = any(m[0].any() or m[-1].any() or m[:, 0].any() or m[:, -1].any() for m in (sa, sb))
    # drawn by one renderer alone leaves no common part to score the colour of
    return line.sum() / whole, far.sum() / max(int(both.sum()), 1), (line, far), edge


def strays(picture, bg, boxes):
    """Where the world is neither ground, nor in a subject's box, nor where the game is known to write
    (sheets.WRITTEN): something else is drawn there, and may be drawn over a subject too."""
    x0, y0, x1, y1 = sheets.VIEW
    mask = np.zeros(picture.shape[:2], bool)
    mask[y0:y1, x0:x1] = np.abs(picture[y0:y1, x0:x1] - bg).max(axis=2) > BARE
    for k in sheets.WRITTEN:
        mask[y0 + k[1]:y0 + k[3], x0 + k[0]:x0 + k[2]] = False
    for x, y, r in boxes:
        mask[y - r:y + r, x - r:x + r] = False
    return mask


def accepted(mod):
    path = ACCEPTED / f"{mod}.tsv"
    if not path.exists():
        return {}
    with path.open() as f:
        return {tuple(r[:3]): (float(r[3]), float(r[4])) for r in csv.reader(f, delimiter="\t") if len(r) == 5}


def accept(mod, rows):
    """What the run measured above the limits, as the scores the mod's later runs are held to. A key the run
    did not photograph keeps its row."""
    keep = accepted(mod)
    for r in rows:
        key = (r["name"], r["state"], r["variant"])
        keep.pop(key, None)
        if r["outline"] is not None and verdict(key, r["outline"], r["colour"], {}, r["pixels"]):
            keep[key] = (r["outline"], r["colour"])
    ACCEPTED.mkdir(exist_ok=True)
    with (ACCEPTED / f"{mod}.tsv").open("w", newline="") as f:
        csv.writer(f, delimiter="\t", lineterminator="\n").writerows(
            [*k, f"{o:.4f}", f"{c:.4f}"] for k, (o, c) in sorted(keep.items()))


def verdict(key, outline, colour, held, pixels):
    """What fails of a subject's scores; `pixels` the counts of its two, (outline, colour)."""
    o, c = held.get(key, (OUTLINE - SLACK, COLOUR - SLACK))
    why = [f"outline {100 * outline:.1f} %"] if outline > max(OUTLINE, o + SLACK) and pixels[0] > FEW else []
    return why + ([f"colour {100 * colour:.1f} %"] if colour > max(COLOUR, c + SLACK) and pixels[1] > FEW else [])


def records(where):
    """{(state, sheet): record} of every game of one renderer: lane.play's sheets-<part>.json."""
    return {(r["state"], r["sheet"]): r for f in sorted(where.glob("sheets-*.json"))
            for r in json.loads(f.read_text())}


def judge(mod, plan, out, left="gdi", right="impure"):
    """A row a subject; the pictures of those that fail under out/<mod>/tiles."""
    tiles = out / mod / "tiles"
    tiles.mkdir(exist_ok=True)
    held = accepted(mod)
    rows = []
    read = lambda w, n: np.asarray(Image.open(out / mod / w / n).convert("RGB")).astype(int)
    recs = {w: records(out / mod / w) for w in (left, right)}
    for state, todo in plan.items():
        for k, placed in enumerate(todo):
            ra, rb = recs[left][state, k], recs[right][state, k]
            for name, idx in ra["screens"].items():
                a, b = read(left, name), read(right, name)
                bg_a, bg_b = ground_of(a), ground_of(b)
                boxes = [(placed[i].x, placed[i].y, placed[i].r) for i in idx]
                # what both draw, a pixel apart at most, is no difference between them
                sa, sb = strays(a, bg_a, boxes), strays(b, bg_b, boxes)
                for w, mine, other in ((left, sa, sb), (right, sb, sa)):
                    n = int((mine & ~grow(other)).sum())
                    if n > STRAY:
                        rows.append(dict(mod=mod, name=name, state=state, variant=w, outline=None, colour=None,
                                         note="", fail=f"{n} pixels drawn where nothing stands and the other renderer draws nothing", picture=name))
                for i in idx:
                    p, s = placed[i], placed[i].subject
                    h = ("u" if s.unit is not None else "f") + str(i)
                    key = (s.thing.name, s.state, s.variant)
                    row = dict(mod=mod, name=key[0], state=key[1], variant=key[2], outline=None, colour=None,
                               note="", fail="", picture=name)
                    rows.append(row)
                    if h not in ra["made"] or h not in rb["made"]:
                        row["note"] = row["fail"] = "the engine did not make it"
                        continue
                    if ra["places"].get(h) != rb["places"].get(h):
                        row["fail"] = row["note"] = "stands or moves differently in the two games"
                        continue
                    box = np.s_[p.y - p.r:p.y + p.r, p.x - p.r:p.x + p.r]
                    got = score(a[box], b[box], bg_a, bg_b)
                    if got is None:
                        row["note"] = "nothing drawn by either"
                        continue
                    row["outline"], row["colour"], (line, far), edge = got
                    row["pixels"] = int(line.sum()), int(far.sum())
                    row["note"] = "reaches the edge of its box" if edge else ""
                    row["fail"] = ", ".join(verdict(key, row["outline"], row["colour"], held, row["pixels"]))
                    if row["fail"]:
                        diff = np.zeros_like(a[box])
                        diff[line], diff[far] = (255, 60, 60), (255, 220, 0)
                        w = 2 * p.r
                        tile = Image.new("RGB", (3 * w + 8, w))
                        for n, part in enumerate((a[box], b[box], diff)):
                            tile.paste(Image.fromarray(part.astype(np.uint8)), (n * (w + 4), 0))
                        row["tile"] = f"{state}-{k}-{i}.png"
                        tile.save(tiles / row["tile"])
    return rows
