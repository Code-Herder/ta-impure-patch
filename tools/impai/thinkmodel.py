"""thinkmodel.py -- the units' 3D models as the thought viewer draws them (thinkview.html, THE MODELS).

One entry a unit type, read from the recording's own archives (thinkmap.Source) by the engine's names: the type's
`units/<name>.fbi`, its `Objectname` (else the name) naming `objects3d/<name>.3do`, and `scripts/<name>.cob`, whose
Create() hides some pieces -- a muzzle flash, a nanolathe's spray point --, which the model leaves out, as a unit
that has just been made shows. The pose is the rest pose: no piece is moved or turned by a script.

A face is a flat colour: a textured face the mean colour of its texture's first frame, its transparent index left
out (the texture bank is `textures/*.gaf` but logos.gaf, the first GAF holding the name wins, as the engine's binder
0x42A140); a face whose name only logos.gaf holds is a TEAM face, drawn in its owner's player colour; an untextured
face its palette colour. A face that paints nothing in the engine -- no texture and a colour outside 2..254 -- and
the selection face are left out.

The entry, compact for the page's data:
    {"v": [x, y, z, ...] every vertex in quarter px, the pieces' offsets added, in the file's axes (y up; the
     model faces +z, and the engine's heading 0x8000 draws it so),
     "f": [n, colour, i1 .. in, n, colour, ...] every face, its colour an index into "c",
     "c": [[r, g, b] or null for a team face, ...],
     "r": the model's radius in the ground's plane, px}
Everything here is derived from the game's archives, so it lives only in the viewer's cache, never in the
repository (CLAUDE.md, *Nothing from the original game, ever*)."""

import struct

QUARTER = 4                 # vertex coordinates are kept in quarter px


def _frame_colour(blob: bytes, off: int, ta3do, pal) -> tuple:
    f = ta3do.gaf_frame(blob, off)
    r = g = b = n = 0
    for p in f.pixels:
        if p == f.transparent:
            continue
        c = pal[p]
        r += c[0]
        g += c[1]
        b += c[2]
        n += 1
    return (r // n, g // n, b // n) if n else None


class Bank:
    """The texture bank of one recording's archives: a face's name to its colour, or "team"."""

    def __init__(self, src, ta3do, pal):
        self.ta3do, self.pal, self.where, self.cache = ta3do, pal, {}, {}
        for path, read in src.enumerate("textures", ".gaf"):
            if path.endswith("/logos.gaf"):
                continue
            try:
                blob = read()
                for name, off in ta3do.gaf_entries(blob).items():
                    self.where.setdefault(name, (blob, off))
            except Exception:                                   # noqa: BLE001 -- a GAF the reader refuses binds nothing
                continue
        self.logos = set()
        try:
            blob, _w = src.open("textures/logos.gaf")
            self.logos = set(ta3do.gaf_entries(blob))
        except Exception:                                       # noqa: BLE001
            pass

    def colour(self, name: str):
        key = name.upper()
        if key not in self.cache:
            hit = self.where.get(key)
            got = None
            if hit:
                try:
                    got = _frame_colour(hit[0], hit[1], self.ta3do, self.pal)
                except Exception:                               # noqa: BLE001
                    got = None
            elif key in self.logos:
                got = "team"
            self.cache[key] = got
        return self.cache[key]


def unit_model(src, name: str, bank: Bank, ta3do, pal):
    """The entry of unit type `name`, or None when the archives do not give its model."""
    try:
        fbi, _w = src.open(f"units/{name}.fbi")
        keys = src.tavfs.tascene.parse_tdf(fbi.decode("latin-1")).get("unitinfo") or {}
        obj = str(keys.get("objectname") or name).strip() or name
    except Exception:                                           # noqa: BLE001
        return None
    try:
        cob, _w = src.open(f"scripts/{name}.cob")
        hidden = {h.lower() for h in ta3do.hidden_at_create(cob)}
    except Exception:                                           # noqa: BLE001
        hidden = set()
    return object_model(src, obj, bank, ta3do, pal, hidden)


def object_model(src, obj: str, bank: Bank, ta3do, pal, hidden=frozenset()):
    """The entry of `objects3d/<obj>.3do` with the pieces `hidden` left out, or None when the archives do not give
    it: a unit's model, or a 3DO feature's (a wreck, a heap: its section's `object`)."""
    try:
        blob, _w = src.open(f"objects3d/{obj}.3do")
        root = ta3do.parse_3do(blob)
    except Exception:                                           # noqa: BLE001
        return None
    verts, faces, colours, index = [], [], [], {}
    r2 = 0.0

    def colour_of(prim):
        if prim.texture:
            c = bank.colour(prim.texture)
            if c == "team":
                return None
            if c is not None:
                return list(c)
            return list(pal[0xD1])
        return list(pal[prim.color & 0xFF])

    def walk(piece, ox, oy, oz):
        nonlocal r2
        px, py, pz = ox + piece.offset[0], oy + piece.offset[1], oz + piece.offset[2]
        if piece.name.lower() not in hidden:
            base = len(verts) // 3
            for v in piece.vertices:
                x, y, z = px + v[0], py + v[1], pz + v[2]
                verts.extend((round(x * QUARTER), round(y * QUARTER), round(z * QUARTER)))
                r2 = max(r2, x * x + z * z)
            for k, prim in enumerate(piece.primitives):
                if prim.is_selection or k == piece.sel_prim or len(prim.indices) < 3:
                    continue
                if any(i >= len(piece.vertices) for i in prim.indices):
                    continue
                if not prim.texture and not 1 < prim.color < 255:
                    continue
                c = colour_of(prim)
                key = None if c is None else tuple(c)
                if key not in index:
                    index[key] = len(colours)
                    colours.append(c)
                faces.extend([len(prim.indices), index[key]] + [base + i for i in prim.indices])
        for child in piece.children:
            walk(child, px, py, pz)

    walk(root, 0.0, 0.0, 0.0)
    if not faces:
        return None
    return {"v": verts, "f": faces, "c": colours, "r": round(r2 ** 0.5, 1)}


def models(src, names: dict, objects=None) -> dict:
    """{type index as text: its entry} of the types `names` ({index: UnitName}) the archives give a model for, and
    {"f" + a feature's lowercase name: its entry} of `objects` ({feature's lowercase name: its `object`}), the 3DO
    features."""
    import thinkmap
    ta3do = src.tavfs.ta3do
    try:
        blob, _w = src.open("palettes/palette.pal")
        pal = thinkmap.palette(blob)
    except Exception:                                           # noqa: BLE001
        return {}
    bank = Bank(src, ta3do, pal)
    out = {}
    for i, name in names.items():
        m = unit_model(src, name, bank, ta3do, pal)
        if m:
            out[str(i)] = m
    for name, obj in (objects or {}).items():
        m = object_model(src, obj, bank, ta3do, pal)
        if m:
            out["f" + name] = m
    return out


def _selftest():
    assert struct.calcsize("<h") == 2


if __name__ == "__main__":
    _selftest()
