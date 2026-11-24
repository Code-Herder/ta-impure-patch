#!/usr/bin/env python3
"""early.py -- the opening's judge: read a `coarse.py versus` run folder and print each brain's early figures.

    tools/impai/coarse/early.py DIR [--at T,T,...] [--by-map]

Each game's JSON carries THE EARLY RECORD (coarse_run.c): every 300 ticks each played seat's kills by the victim's
kind, its finished extractors, its income and its finished armed mobiles' metal cost (and its stores, its extractors,
energy buildings and factories alive, and its commander's reclaim at full storage, which this judge does not print). A game `<id>.s<seed>.ab.json`
has brain a at the scenario's ImpAI seat and b at the other; `.ba.` the swap. For each GameTime of --at (default 5400,
9000, 13500, 18000: 3, 5, 7.5 and 10 minutes) it prints, for a and for b, the means over the games of: extractors, metal
income, army metal, enemy extractors killed, enemy energy buildings killed, enemy builders killed, enemy army killed,
own extractors lost; then the games each brain won, and the mean of a's share of both seats' live value at 9000 and
18000 (the value series, every 3000 ticks). --by-map prints the same a map.
"""

import argparse
import json
import re
import sys
from collections import defaultdict
from pathlib import Path

NAME = re.compile(r"^(?P<game>.+)\.s(?P<seed>\d+)\.(?P<order>ab|ba)\.json$")
FIGS = ("ext", "mi", "army_m", "k_mex", "k_energy", "k_builder", "k_army", "lost_mex")


def row_at(series, t):
    best = None
    for r in series:
        if r["t"] <= t:
            best = r
    return best


def figures(doc, mine, theirs, t):
    m, o = row_at(doc["early"].get(str(mine), []), t), row_at(doc["early"].get(str(theirs), []), t)
    if m is None or o is None:
        return None
    return {"ext": m["ext"], "mi": m["mi"], "army_m": m["army_m"], "k_mex": m["kills"]["mex"],
            "k_energy": m["kills"]["energy"], "k_builder": m["kills"]["builder"], "k_army": m["kills"]["army"],
            "lost_mex": o["kills"]["mex"]}


def share(doc, mine, theirs, t):
    v = doc.get("value", {})
    k = t // v.get("every", 3000) - 1
    a, b = v.get(str(mine), []), v.get(str(theirs), [])
    if k < 0 or k >= len(a) or k >= len(b) or a[k] + b[k] <= 0:
        return None
    return a[k] / (a[k] + b[k])


def seats_of(doc, order):
    """{"a": seat, "b": seat}: the seats the game's JSON names for each brain (`brains`, coarse.py versus). A record
    without it is refused: which seat played which brain is not in the seats' numbers -- the scenario's ImpAI seat
    may be either one's lower seat"""
    if "brains" not in doc:
        return None
    return {k: int(v) for k, v in doc["brains"].items()}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("dir", type=Path)
    ap.add_argument("--at", default="5400,9000,13500,18000")
    ap.add_argument("--by-map", action="store_true")
    a = ap.parse_args()
    ts = [int(x) for x in a.at.split(",")]
    groups = defaultdict(list)
    for f in sorted(a.dir.glob("*.json")):
        m = NAME.match(f.name)
        if not m:
            continue
        doc = json.loads(f.read_text())
        if "early" not in doc:
            continue
        seat = seats_of(doc, m["order"])
        if seat is None:
            print(f"early: {f.name} names no brains' seats (a run before coarse.py recorded them): left out",
                  file=sys.stderr)
            continue
        rec = {"game": m["game"], "win": {b: doc["game"]["winner"] == seat[b] for b in "ab"},
               "end": doc["game"].get("end")}
        for b in "ab":
            other = seat["b" if b == "a" else "a"]
            rec[b] = {t: figures(doc, seat[b], other, t) for t in ts}
            rec[b]["share"] = {t: share(doc, seat[b], other, t) for t in (9000, 18000)}
        key = re.sub(r"-(ac|ca|aa|cc)(-\d+)?$", "", m["game"]) if a.by_map else "all"
        groups[key].append(rec)
    if not groups:
        print(f"early: no game with an early record in {a.dir}", file=sys.stderr)
        return 2
    for key, recs in sorted(groups.items()):
        print(f"== {key}: {len(recs)} games; wins a {sum(r['win']['a'] for r in recs)} "
              f"b {sum(r['win']['b'] for r in recs)}")
        for t in ts:
            line = [f"  t={t:5d} ({t / 1800:4.1f} min)"]
            for b in "ab":
                rows = [r[b][t] for r in recs if r[b][t]]
                if not rows:
                    continue
                mean = {k: sum(x[k] for x in rows) / len(rows) for k in FIGS}
                line.append(f"{b}: ext {mean['ext']:4.1f} mi {mean['mi']:5.1f} army {mean['army_m']:6.0f} "
                            f"kill mex {mean['k_mex']:4.1f} en {mean['k_energy']:4.1f} "
                            f"bld {mean['k_builder']:3.1f} army {mean['k_army']:4.1f} lostmex {mean['lost_mex']:4.1f}")
            print("  |  ".join(line))
        for t in (9000, 18000):
            v = [r["a"]["share"][t] for r in recs if r["a"]["share"][t] is not None]
            if v:
                print(f"  a's value share at {t}: {sum(v) / len(v):.3f} ({len(v)} games)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
