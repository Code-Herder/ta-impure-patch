#!/usr/bin/env python3
"""compare.py -- an engine game and the coarse world's play of it side by side: the seat's construction starts in
order, and its incomes at the sampled GameTimes.

    tools/impai/coarse/compare.py ENGINE.json SIM.json [--n N] [--json]

ENGINE.json is engine_timeline.py's print, SIM.json coarse.py play's. A recording's type ID is the worldq type + 1
(engine_timeline.py); its first two starts, the commander's creates, are left out, as is every start of the seat's
commander type. A pair is the i-th start of each; `same` says whether the types agree and the ratio of the ticks.
The first start whose types differ is the opening's parting. Exit 0.
"""

import argparse
import json
import sys


def main(argv):
    p = argparse.ArgumentParser()
    p.add_argument("engine")
    p.add_argument("sim")
    p.add_argument("--n", type=int, default=15)
    p.add_argument("--json", action="store_true")
    a = p.parse_args(argv)
    e = json.load(open(a.engine))
    s = json.load(open(a.sim))
    names = s["names"]
    cmd = names[e["starts"][0]["tid"] - 1] if e["starts"] else None
    es = [(x["t"], names[x["tid"] - 1]) for x in e["starts"] if names[x["tid"] - 1] != cmd]
    ss = [(x["t"], x["type"]) for x in s["events"] if x["ev"] == "start" and x["type"] != cmd]
    rows, parted = [], None
    for i in range(max(min(a.n, len(es)), min(a.n, len(ss)))):
        ev = es[i] if i < len(es) else (None, "-")
        sv = ss[i] if i < len(ss) else (None, "-")
        same = ev[1] == sv[1]
        if not same and parted is None:
            parted = i
        rows.append({"i": i + 1, "engine": ev[1], "engine_t": ev[0], "sim": sv[1], "sim_t": sv[0], "same": same,
                     "ratio": round(sv[0] / ev[0], 3) if same and ev[0] and sv[0] else None})
    inc = []
    for t, v in sorted(e.get("income", {}).items(), key=lambda kv: int(kv[0])):
        sm = next((x for x in s["samples"] if x["t"] == int(t)), None)
        inc.append({"t": int(t), "engine_m": round(v["metal_in"], 3), "sim_m": sm and round(sm["metal_in"], 3),
                    "engine_e": round(v["energy_in"], 3), "sim_e": sm and round(sm["energy_in"], 3)})
    if a.json:
        json.dump({"starts": rows, "parted": parted, "income": inc}, sys.stdout, indent=1)
        print()
        return 0
    print(f"{'#':>3} {'engine':<10} {'t':>6}   {'sim':<10} {'t':>6}  ratio")
    for r in rows:
        mark = "" if r["same"] else "  <-- parted" if r["i"] - 1 == parted else "  x"
        print(f"{r['i']:>3} {r['engine']:<10} {r['engine_t'] or '':>6}   {r['sim']:<10} {r['sim_t'] or '':>6}  "
              f"{r['ratio'] if r['ratio'] is not None else '':<6}{mark}")
    print(f"{'t':>6}  {'metal engine':>12} {'sim':>8}  {'energy engine':>13} {'sim':>8}")
    for r in inc:
        print(f"{r['t']:>6}  {r['engine_m']:>12} {r['sim_m'] if r['sim_m'] is not None else '-':>8}  "
              f"{r['engine_e']:>13} {r['sim_e'] if r['sim_e'] is not None else '-':>8}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
