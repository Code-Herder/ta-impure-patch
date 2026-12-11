"""The units and wrecks of a mod, read from its own files as the engine reads them: what the render check
places, where, and how much room each takes."""
import struct
import tempfile
from pathlib import Path

import gfx
import ground
import sidepacks
import tacompat
import tavfs
from sheets import Thing

DEEP = ground.SEA // 2           # how far below a floating thing's place the sea bed's are drawn, pixels
MODS = sidepacks.SETUPS         # {mod: the compatibility suite's game folder of it}


def setup_of(mod):
    return next(s for s in tacompat.SETUPS if s["name"] == MODS[mod])


def _num(keys, name):
    try:
        return float((keys.get(name) or "0").strip() or 0)
    except ValueError:
        return 0.0


def _reach(eng, obj):
    """The room a model takes around its anchor on the picture, pixels: its reach across the ground, and half
    its height for the engine's oblique view and again for its shadow. None with no model."""
    hit = eng.load(eng.dirs["objects3d"], obj, "3DO")
    if hit is None:
        return None
    flat = high = 0.0

    def walk(piece, x, y, z):
        nonlocal flat, high
        x, y, z = x + piece.offset[0], y + piece.offset[1], z + piece.offset[2]
        for vx, vy, vz in piece.vertices:
            flat = max(flat, ((x + vx) ** 2 + (z + vz) ** 2) ** 0.5)
            high = max(high, abs(y + vy))
        for c in piece.children:
            walk(c, x, y, z)
    try:
        walk(gfx.ta3do.parse_3do(hit[0]), 0, 0, 0)
    except (struct.error, ValueError, IndexError, RecursionError):
        return None
    return int(flat + high / 2) + 12


def buildable(eng):
    """The units a player can have, lowered: each side's commander and everything its build menus lead to, the
    in-game wiki's tech tree (research/notes/ingame-wiki.md, *The tech tree entry*)."""
    report, cache, out = [], {}, set()
    units, downloads = gfx.unit_index(eng, report), gfx.read_downloads(eng, report)
    for s in gfx.read_sides(eng, report):
        root = s["commander"].lower()
        if root in units:
            out.update(gfx.side_walk(root, lambda t: [x for x in gfx.menu_of(eng, units, downloads, t, s["prefix"],
                                                                             cache) if x in units])[0])
    return out


def read(mod):
    """(every unit a player can build, the wrecks they leave, the other units and why each is left out)"""
    rec = sidepacks.RECORDS.get(mod, {})
    units, wrecks, out = [], {}, {}
    with tempfile.TemporaryDirectory(prefix="rendercheck-") as tmp:
        tree = Path(tmp) / "game"
        tacompat.setup_tree(setup_of(mod), tavfs.find_install(None), tree)
        eng = gfx.Engine(tree, tacompat.child(tree, tavfs.EXE_NAME), rec.get("folders"), rec.get("archive"))
        feats = eng.vfs.features()
        built, seen = buildable(eng), set()
        for path, where in eng.vfs.enumerate(eng.dirs["units"], "*.fbi", False):
            try:
                secs = tavfs.tdf_sections(eng.vfs.read_from(path, where))
            except (tavfs.TdfError, struct.error, OSError):
                continue
            u = next((s["keys"] for s in secs if s["_name"].lower() == "unitinfo"), None)
            name = (u or {}).get("unitname", "").strip().upper()
            if not name or name in seen:
                continue
            seen.add(name)
            if name.lower() not in built:
                out[name] = "no build menu leads to it"
                continue
            reach = _reach(eng, (u.get("objectname") or name).strip())
            if reach is None:
                out[name] = "no model"
                continue
            reach = max(reach, int(8 * max(_num(u, "footprintx"), _num(u, "footprintz"))) + 12)
            sea = _num(u, "minwaterdepth") > 0
            reach += DEEP * sea
            mobile = (u.get("bmcode") or "1").strip() != "0"
            units.append(Thing(name, reach, sea, mobile, bool(_num(u, "commander"))))
            # what it leaves: its corpse, what that breaks into, and so on
            f = (u.get("corpse") or "").strip().lower()
            while f in feats and (f, sea) not in wrecks:
                body = feats[f][0]
                get = lambda k: next((v for a, v in body.items() if a.lower() == k and isinstance(v, str)), "")
                r = _reach(eng, get("object").strip()) if get("object").strip() else None
                foot = int(8 * max(_num({"k": get("footprintx")}, "k"), _num({"k": get("footprintz")}, "k"))) + 16
                wrecks[f, sea] = Thing(f, max(r or 48, foot) + DEEP * sea, sea, False, False)
                f = get("featuredead").strip().lower()
    return units, sorted(wrecks.values(), key=lambda t: (t.sea, t.name)), out
