#!/usr/bin/env python3
"""engine_timeline.py -- the engine side of a coarse-world comparison: an ImpAI seat's construction starts and
economy from a recorded game, in the shape coarse_run prints.

    tools/impai/coarse/engine_timeline.py REC.imprec LOG [--seat S] [--until T]

A start is a unit's birth in the recording's unit stream (think.py's extract): the frame's create, the tick its
slot first holds the type; the commander is the seat's first unit and is left out. Completions are not in the
stream; the pulse lines' `built=` counts them once a game minute. The economy is the log's `impai: pulse` lines:
TotalMetalProduced and TotalEnergyProduced every 1800 ticks, whose differences over a minute are the mean income
a pass. The incomes at the GameTimes --at names are the seat's player record as the recording holds it at the end of
that tick (+0x9C the metal and +0x90 the energy the last economy pass produced). Prints JSON.
"""

import argparse
import json
import re
import struct
import sys
from pathlib import Path

TREE = Path(__file__).resolve().parents[3]


def incomes(rec, seat, ticks):
    """{tick: {metal_in, energy_in}} of the seat's player record at the end of each tick"""
    sys.path.insert(0, str(TREE / "tools" / "replay"))
    import tarec
    h, bl, _stop = tarec.load(str(rec))
    want, got = set(ticks), {}

    def on_record(w, kind, _b):
        if kind is None and w.tick in want and w.tick not in got:
            p = w.players[seat]
            got[w.tick] = {"metal_in": struct.unpack_from("<f", p, 0x9C)[0],
                           "energy_in": struct.unpack_from("<f", p, 0x90)[0]}
    tarec.stream_to(h, bl, want=max(ticks) + 1 if ticks else 0, on_record=on_record)
    return {str(t): got[t] for t in sorted(got)}


def main(argv):
    p = argparse.ArgumentParser()
    p.add_argument("rec")
    p.add_argument("log")
    p.add_argument("--seat", type=int, default=1)
    p.add_argument("--until", type=int, default=12000)
    p.add_argument("--at", default="3000,6000,9000,12000")
    a = p.parse_args(argv)
    sys.path.insert(0, str(TREE / "tools" / "impai"))
    import think
    ex = think.extract(Path(a.rec))
    starts, first = [], None
    for t, slot, typ, born in zip(ex.uticks, ex.uslots, ex.utypes, ex.uborn):
        if not born or ex.seat_of(slot) != a.seat or t > a.until:
            continue
        if first is None:
            first = slot
        starts.append({"t": int(t), "slot": int(slot), "tid": int(typ)})
    pulses = []
    for line in Path(a.log).read_text(errors="replace").splitlines():
        m = re.search(r"impai: pulse seat=(\d+) t=(\d+) built=(\d+) .*metal=([\d.]+) energy=([\d.]+)", line)
        if m and int(m.group(1)) == a.seat:
            pulses.append({"t": int(m.group(2)), "built": int(m.group(3)), "metal_total": float(m.group(4)),
                           "energy_total": float(m.group(5))})
    json.dump({"starts": starts, "pulses": pulses, "income": incomes(Path(a.rec), a.seat,
                                                                       [int(t) for t in a.at.split(",") if t])},
              sys.stdout, indent=1)
    print()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
