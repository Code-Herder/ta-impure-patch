#!/usr/bin/env python3
"""trace.py -- one game of either world as the same lines, so that a measure reads the engine and the coarse world
the same way.

    tools/impai/coarse/trace.py engine REC.imprec [--out FILE] [--to T] [--tree DIR]...
        a recording's trace, by default beside it as <name>.trace; the seats of p, tj and ts are the ImpAI seats of the
        bar.py result beside it (<name>.json), else every seat with a unit

THE TRACE. Seven kinds of line, a tick first:

    b T SEAT SLOT TYPE X Z                  a unit born: a frame started, or a unit placed (X Z its point, px)
    f T SEAT SLOT TYPE                      its frame finished
    d T SEAT SLOT TYPE X Z KILLER_SEAT      a unit gone, at its last point (-1: no killing seat known)
    p T SEAT M E MMAX EMAX MI EI CX CZ      every 30 ticks, each ImpAI seat's stores, storage, incomes (the last
                                            economy pass's) and its commander's point (-1 -1: none)
    u T SEAT SLOT X Z                       every 60 ticks, each unit of an ImpAI seat that moved since its last
    tj T SEAT SLOT KIND CX CZ               a job's kind or cell changed (IMPAI_JOB: kind IMPAI_JOB_*, the cell)
    ts T SEAT SQ TASK N TX TZ FLAGS TARGET  a squad's task, members, point (32-px block), flags or target changed

The coarse world writes them itself: coarse_run's --trace FILE (coarse.py versus passes `<game>.trace` when
COARSE_TRACE is set) holds b, f, d, p and u; each seat's log holds its brain's tj and ts (coarse_seat.c, THE BRAIN'S
TRACE). A recording gives the same lines here: b and d from its unit stream (think.py's extract) with the unit's
point at the tick it is born and the tick before it is gone (tarec), f at the first tick a frame born after the start
holds 0.0 as its build fraction left (unit +0x104, engine/units.md), p from the player records every 30 ticks
(+0x98 metal, +0x8C energy, +0xA8 / +0xA4 their storage, +0x9C / +0x90 the incomes), tj and ts from the brain's
s_job and s_mil rows (think.py's changes, every row of the seat's). A recording's tick holds what the step before it
wrote (think.py, A TICK): every line here is stamped with the GameTime whose step wrote it, the recording's tick
less one, as the coarse world stamps its own. That matters for p: the economy pass writes the stores in the step of
GameTime 0 mod 30 (MEASURED on engine-r2's Painted Desert ca-1: every change of +0x8C and +0x98 to GameTime 3000
showed at a tick 1 mod 30), so a sample taken at the recording's tick 0 mod 30 holds the pass of 29 ticks before,
where the coarse world's holds the pass just made, and a brain that ends a reclaim on the store it reads would look
late in one world only.

`load(trace, logs)` reads a game's lines into a GAME: {"b": [...], "d": [...], "p": {seat: [...]},
"tj": {seat: [...]}, "ts": {seat: [...]}} of tuples in the line's order (the tick first, SEAT left out where the dict
is keyed by it)."""

import argparse
import struct
import sys
from pathlib import Path

TREE = Path(__file__).resolve().parents[3]


def _num(x):
    try:
        return int(x)
    except ValueError:
        return float(x)


def load(trace, logs=()):
    g = {"b": [], "f": [], "d": [], "p": {}, "tj": {}, "ts": {}, "u": {}}
    for path in [trace, *logs]:
        for line in open(path, errors="replace"):
            k, _, rest = line.partition(" ")
            if k not in g:
                continue
            f = rest.split()
            if k in ("b", "f", "d"):
                g[k].append(tuple([int(f[0]), int(f[1]), int(f[2]), f[3]] + [int(x) for x in f[4:]]))
            else:
                g[k].setdefault(int(f[1]), []).append(tuple([_num(f[0])] + [_num(x) for x in f[2:]]))
    for k in ("p", "tj", "ts", "u"):
        for v in g[k].values():
            v.sort(key=lambda r: r[0])
    for k in ("b", "f", "d"):
        g[k].sort(key=lambda r: r[0])
    return g


def engine(rec, to=None, trees=(), seats=None):
    """the trace's lines of a recording, in tick order: p, tj and ts of `seats` (every seat with a unit by default)"""
    sys.path[:0] = [str(TREE / "tools" / "impai"), str(TREE / "tools" / "replay")]
    import think
    import tarec
    ex = think.extract(Path(rec))
    names = think.type_names(ex)
    name = lambda ty: names[ty - 1] if 0 < ty <= len(names) else str(ty)
    end = ex.end if to is None else min(to, ex.end)
    seats = sorted(seats or {ex.seat_of(s) for s in ex.uslots if ex.seat_of(s) is not None})
    units = [(int(t), int(s), int(ty), b) for t, s, ty, b in zip(ex.uticks, ex.uslots, ex.utypes, ex.uborn)
             if t <= end and ex.seat_of(s) is not None]
    born_at, gone_before = {}, {}
    for t, s, ty, b in units:
        (born_at if b else gone_before).setdefault(t if b else max(t - 1, 0), []).append(s)
    pos, typ, coms, out, making, moved = {}, {}, {}, [], {}, {}
    ui = [0]

    def on(w, kind, _body):
        if kind is not None or w.tick is None:
            return
        t = w.tick
        g = t - 1                       # the GameTime whose step this tick holds
        while ui[0] < len(units) and units[ui[0]][0] <= t:
            _t, s, ty, b = units[ui[0]]
            if b:
                typ[s] = ty
                if name(ty).upper().endswith("COM"):
                    coms[ex.seat_of(s)] = s
                if _t > 10:
                    making[s] = ty
            else:
                making.pop(s, None)
            ui[0] += 1
        for s in list(making):
            img = w.units.get(s)
            if img is not None and struct.unpack_from("<f", img, 0x104)[0] == 0.0:
                out.append((g, 0.5, f"f {g} {ex.seat_of(s)} {s} {name(making.pop(s))}"))
        for s in born_at.get(t, []) + gone_before.get(t, []):
            ok, p = w.unit_of(s)
            if ok:
                pos[(s, t)] = (p[0] >> 16, p[2] >> 16)
        if g % 60 == 0:
            for s, img in w.units.items():
                seat = ex.seat_of(s)
                if seat not in seats:
                    continue
                x, _y, z = struct.unpack_from("<iii", bytes(img), 0x6A)
                x, z = x >> 16, z >> 16
                if moved.get(s) != (x, z):
                    moved[s] = (x, z)
                    out.append((g, 2.5, f"u {g} {seat} {s} {x} {z}"))
        if g % 30 == 0:
            for seat in seats:
                pr = w.players[seat]
                f = lambda o: struct.unpack_from("<f", pr, o)[0]
                cx = cz = -1
                c = coms.get(seat)
                if c is not None:
                    ok, p = w.unit_of(c)
                    if ok:
                        cx, cz = p[0] >> 16, p[2] >> 16
                out.append((g, 2, f"p {g} {seat} {f(0x98):.1f} {f(0x8C):.1f} {f(0xA8):.0f} {f(0xA4):.0f} "
                                  f"{f(0x9C):.3f} {f(0x90):.3f} {cx} {cz}"))
    h, bl, _ = tarec.load(str(rec))
    tarec.stream_to(h, bl, want=end + 1, on_record=on)
    held = {}
    for t, s, ty, b in units:
        g = max(t - 1, 0)
        if b:
            held[s] = ty
            x, z = pos.get((s, t), (-1, -1))
            out.append((g, 0, f"b {g} {ex.seat_of(s)} {s} {name(ty)} {x} {z}"))
        else:
            x, z = pos.get((s, max(t - 1, 0)), (-1, -1))
            out.append((g, 1, f"d {g} {ex.seat_of(s)} {s} {name(held.pop(s, 0))} {x} {z} -1"))
    lays = think.layouts([str(TREE), *trees])
    lay = think.fit(ex, lays)
    for seat in seats:
        _s, ev = think.changes(ex, think.select(ex, lay, seat, ["job[*].kind", "job[*].cx", "job[*].cz"]), None, end)
        # one line a row and tick, the row's values after the tick's writes
        last = {}
        for t, _part, row, f, _old, raw in ev:
            last.setdefault((t, row), {})[f.name] = f.value(raw)
        state = {}
        for (t, row) in sorted(last):
            st = state.setdefault(row, {"kind": 0, "cx": 0, "cz": 0})
            st.update(last[(t, row)])
            out.append((t - 1, 3, f"tj {t - 1} {seat} {row} {st['kind']} {st['cx']} {st['cz']}"))
        _s, ev = think.changes(ex, think.select(ex, lay, seat, ["mil.sq[*].task", "mil.sq[*].n", "mil.sq[*].tx",
                                                                "mil.sq[*].tz", "mil.sq[*].flags",
                                                                "mil.sq[*].target"]), None, end)
        last = {}
        for t, _part, _row, f, _old, raw in ev:
            k, member = f.name.split("].")
            last.setdefault((t, int(k[3:])), {})[member] = f.value(raw)
        state = {}
        for (t, k) in sorted(last):
            st = state.setdefault(k, {"task": 0, "n": 0, "tx": 0, "tz": 0, "flags": 0, "target": 0})
            st.update(last[(t, k)])
            out.append((t - 1, 4, f"ts {t - 1} {seat} {k} {st['task']} {st['n']} {st['tx']} {st['tz']} {st['flags']} "
                                  f"{st['target']}"))
    out.sort(key=lambda r: (r[0], r[1]))
    return [line for _t, _k, line in out]


def main(argv):
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    e = sub.add_parser("engine")
    e.add_argument("rec", type=Path)
    e.add_argument("--out", type=Path, default=None)
    e.add_argument("--to", type=int, default=None)
    e.add_argument("--tree", action="append", default=[])
    a = ap.parse_args(argv)
    game = a.rec.with_name(a.rec.name.replace(".imprec", ".json"))
    seats = None
    if game.exists():           # a bar.py game's result: its ImpAI seats
        import json
        doc = json.loads(game.read_text())
        seats = [doc["seats"][k]["seat"] for k in doc.get("seats", {}) if "seat" in doc["seats"][k]] or None
    lines = engine(a.rec, a.to, a.tree, seats)
    out = a.out or a.rec.with_suffix(".trace")
    out.write_text("\n".join(lines) + "\n")
    print(f"trace: {len(lines)} lines in {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
