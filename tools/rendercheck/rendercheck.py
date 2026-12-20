#!/usr/bin/env python3
"""Every unit a player can build in every mod, drawn by Impure and by the engine itself, compared.

    rendercheck.py run [stock mayhem prota twilight escalation tazero] [--states idle,build,hurt,wreck]
                       [--dll FILE] [--out DIR] [--jobs N] [--parts N] [--accept] [--floor]
    rendercheck.py judge DIR [--accept]         the pictures of an earlier run again

Run before each release. Each mod is played twice on a generated flat map (ground.py), once on the
engine's renderer (GDI), which is the ground truth, and once on Impure's, in Classic: the same units at the
same places, the same random numbers (tagpu_seeds.on), the world held at the same tick. Each renderer's
sheets are shared among `--parts` games (lane.share), the same way for both, and `--jobs` games play at
once. The states:
  idle   standing, a mobile unit at four headings
  build  a building under construction, 50 and 75 % built
  frame  a building a quarter built, its wire alone, in games with the ground shadows off
         (sheets.SHADOWLESS says why)
  hurt   selected, at half health, with its health bar
  wreck  the wreck it leaves, and what that breaks into
A subject's picture is everything in its box that is not the flat ground. Its two scores are the part of it
drawn by one renderer with nothing of the other's within a pixel (the outline), and the part drawn by both
in colours nothing like each other (the colour). It fails over judge.OUTLINE or judge.COLOUR and past
judge.FEW pixels, or, when accepted/<mod>.tsv holds scores of it over those, when it is worse than them by
judge.SLACK. `--accept` writes that file from this run: look at the report first, for what is accepted is
not reported again. A screen fails past judge.STRAY pixels drawn where nothing stands by one renderer alone.

`--floor` plays the engine's renderer against itself, which says what two runs alone differ by.
Writes DIR/report.html and DIR/results.tsv; the exit status is 1 when a subject fails.
"""
import argparse
import concurrent.futures
import csv
import datetime
import json
import sys
import threading
from pathlib import Path

HERE = Path(__file__).resolve().parent
TREE = HERE.parents[1]
sys.path[:0] = [str(HERE), str(TREE / "tools/wiki"), str(TREE / "tools/compat"), str(TREE / "tools")]

import judge        # noqa: E402
import lane         # noqa: E402
import report       # noqa: E402
import roster       # noqa: E402
import runlock      # noqa: E402
import sheets       # noqa: E402
import tacompat     # noqa: E402

SAY = threading.Lock()


def say(text):
    with SAY:
        print(f"rendercheck: {text}", flush=True)


def plans(mods, states):
    """({mod: {state: [sheet]}}, {mod: the unit type a game of it starts with})"""
    out, first = {}, {}
    for mod in mods:
        units, wrecks, unplaced = roster.read(mod)
        out[mod] = {s: sheets.sheets(sheets.subjects(s, units, wrecks)) for s in states}
        first[mod] = next((u for u in units if u.commander), units[0]).name
        n = sum(len(x) for ss in out[mod].values() for x in ss)
        say(f"{mod}: {len(units)} units, {len(wrecks)} wrecks, {n} subjects"
            + "".join(f"; {len(some)} left out, {why}: {', '.join(some)}" for why in sorted(set(unplaced.values()))
                      for some in [sorted(n for n, w in unplaced.items() if w == why)]))
    return out, first


def played(mod, plan, out, left, right):
    """Every sheet of the mod's plan photographed by both renderers' games."""
    want = {(state, k) for state, some in plan.items() for k in range(len(some))}
    return all(want <= judge.records(out / mod / w).keys() for w in (left, right))


def finish(plan, out, take, left, right):
    rows = [r for mod in plan if played(mod, plan[mod], out, left, right)
            for r in judge.judge(mod, plan[mod], out, left, right)]
    missing = [mod for mod in plan if mod not in {r["mod"] for r in rows}]
    with (out / "results.tsv").open("w", newline="") as f:
        w = csv.DictWriter(f, ["mod", "name", "state", "variant", "outline", "colour", "fail", "note", "picture"],
                           delimiter="\t", extrasaction="ignore")
        w.writeheader()
        w.writerows(rows)
    report.write(out, rows, left, right)
    bad = [r for r in rows if r["fail"]]
    for mod in plan:
        mine = [r for r in rows if r["mod"] == mod]
        for state in plan[mod]:
            of = [r for r in mine if r["state"] == state]
            say(f"{mod} {state}: {len(of)} subjects, {sum(1 for r in of if r['fail'])} fail")
    if take:
        for mod in plan:
            judge.accept(mod, [r for r in rows if r["mod"] == mod])
        say("accepted: the scores of this run are what the next is held to")
    for mod in missing:
        say(f"{mod}: NOT JUDGED, a game of it did not finish")
    say(f"{len(rows)} subjects, {len(bad)} fail; {out / 'report.html'}")
    return 1 if bad or missing else 0


def cmd_run(a):
    mods = a.mods or list(roster.MODS)
    states = a.states.split(",")
    plan, first = plans(mods, states)
    left, right = ("gdi", "gdi2") if a.floor else ("gdi", "impure")
    lanes = [(m, r, g) for m in mods for g in lane.games(plan[m], a.parts) for r in (left, right)]
    runlock.hold(TREE, f"rendercheck {' '.join(mods)}", min(a.jobs, len(lanes)), suite="render")
    dll = tacompat.snapshot_dll(a.dll)
    for mod in mods:
        (a.out / mod).mkdir(exist_ok=True)
        (a.out / mod / "plan.json").write_text(json.dumps(plan[mod]))
    failed = []
    with concurrent.futures.ThreadPoolExecutor(min(a.jobs, len(lanes), runlock.games() or a.jobs)) as pool:
        todo = {pool.submit(lane.play, m, r, dll, some, first[m], a.out, say, p, n, shadows, tag): (m, r, tag)
                for m, r, (tag, some, shadows, p, n) in lanes}
        for f in concurrent.futures.as_completed(todo):
            e = f.exception()
            if e is not None:
                failed.append(todo[f])
                m, r, tag = todo[f]
                say(f"{m} {r} game {tag}: FAILED: {type(e).__name__}: {e}")
    return finish(plan, a.out, a.accept, left, right) or (1 if failed else 0)


def cmd_judge(a):
    mods = [m for m in roster.MODS if (a.out / m / "plan.json").exists()]
    plan = {m: sheets.restored(json.loads((a.out / m / "plan.json").read_text())) for m in mods}
    floor = (a.out / mods[0] / "gdi2").is_dir()
    return finish(plan, a.out, a.accept, "gdi", "gdi2" if floor else "impure")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run")
    r.add_argument("mods", nargs="*", choices=[[], *roster.MODS])
    r.add_argument("--states", default=",".join(sheets.STATES))
    r.add_argument("--dll", type=Path, default=TREE / "tagpu/ddraw/ddraw.dll")
    r.add_argument("--out", type=Path)
    r.add_argument("--jobs", type=int, default=8)
    r.add_argument("--parts", type=int, default=3)
    r.add_argument("--accept", action="store_true")
    r.add_argument("--floor", action="store_true")
    r.set_defaults(fn=cmd_run)
    j = sub.add_parser("judge")
    j.add_argument("out", type=Path)
    j.add_argument("--accept", action="store_true")
    j.set_defaults(fn=cmd_judge)
    a = p.parse_args()
    if a.out is None:
        a.out = tacompat.main_checkout() / ".data/rendercheck" / datetime.datetime.now().strftime("%Y-%m-%d-%H%M%S")
    a.out = a.out.resolve()
    a.out.mkdir(parents=True, exist_ok=True)
    return a.fn(a)


if __name__ == "__main__":
    sys.exit(main())
