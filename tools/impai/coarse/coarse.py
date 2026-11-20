#!/usr/bin/env python3
"""coarse.py -- ImpAI on the coarse world: build tools/impai/coarse/coarse_run, and play one seat of a bar game's
scenario on it.

    tools/impai/coarse/coarse.py build
    tools/impai/coarse/coarse.py play SCENARIO.json [--seat S] [--until T] [--out DIR] [--gamedir DIR]

`play` reads the scenario a bar game was played from (tools/impai/bar.py writes `<id>.scenario.json` beside each
game): its map, the ImpAI seat's commander and start, the other seats' commanders, the storage. The map's values
are read from the install at run time with tools/tasim/classcheck.py's readers (the TNT, the OTA's schema 0, the
feature definitions, moveinfo) and handed to coarse_run in classmap.c's format; the start positions are the OTA's
StartPos specials. Nothing read from the install is written into the repository: the map's values are kept in the
main checkout's .data/impai/coarse-sim/cache (cached_map), the run's JSON and log go to --out.

The build is native gcc, the brain's sources with the Makefile's rounding rule (no contraction), ours with
-Wall -Wextra -Werror, the file modules as tools/tasim/native.py builds them. The executable ends in `.exe` so the
tree's ignore rule covers it.
"""

import argparse
import hashlib
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
TREE = HERE.parents[2]
DDRAW = TREE / "tagpu" / "ddraw"
TASIM = TREE / "tools" / "tasim"
EXE = HERE / "coarse_run-native.exe"

STRICT = ["-std=c99", "-D_DEFAULT_SOURCE", "-Wall", "-Wextra", "-Werror", "-O2", "-Iinc", "-Isrc",
          f"-I{TASIM}", f"-I{HERE}"]
FILE_FLAGS = ["-std=c99", "-D_DEFAULT_SOURCE", "-Wall", "-Wno-format-truncation", "-Wno-restrict", "-O2", "-Iinc",
              "-Isrc"]
BRAIN = ["impai_know", "impai_tinfo", "impai_brain", "impai_econ", "impai_build", "impai_maps", "impai_mil",
         "impai_react", "impai_fight", "impai_fitparams"]
CORE = ["impai_table", "tasim_snap", "tagpu_placegeo", "tasim_roles", "tasim_sweep", "tagpu_sweepgeo", "tasim_class",
        "tasim_map", "tasim_keys", "tasim_fixed", "tasim_cobfire", "tagpu_cobvm", "tagpu_cob_safe"]
FILES = ["tagpu_vfs", "tagpu_hpi", "tagpu_tdf", "tagpu_buildmenu", "tagpu_guifile"]
OURS = [HERE / "coarse_run.c", HERE / "coarse_world.c"]


def build():
    srcs = [DDRAW / "src" / f"{s}.c" for s in BRAIN + CORE + FILES] + OURS + [HERE / "coarse_world.h",
                                                                            TASIM / "tasim_run.c", TASIM / "tasim_load.c"]
    srcs += list((DDRAW / "src").glob("*.h"))
    if EXE.exists() and all(EXE.stat().st_mtime >= s.stat().st_mtime for s in srcs):
        return EXE
    print(f"coarse: building {EXE.name}", file=sys.stderr, flush=True)
    with tempfile.TemporaryDirectory() as tmp:
        objs = []

        def cc(flags, src):
            o = Path(tmp) / (Path(src).stem + ".o")
            subprocess.run(["gcc", *flags, "-c", "-o", str(o), str(src)], cwd=DDRAW, check=True)
            objs.append(str(o))

        cc(["-std=c99", "-O2", "-Iinc", "-Isrc"], "src/lodepng.c")
        for s in FILES:
            cc(FILE_FLAGS, f"src/{s}.c")
        for s in BRAIN:
            cc([*STRICT, "-ffp-contract=off"], f"src/{s}.c")
        for s in CORE:
            cc(STRICT, f"src/{s}.c")
        cc(STRICT, TASIM / "tasim_load.c")
        for s in OURS:
            cc(STRICT, s)
        subprocess.run(["gcc", "-o", str(EXE), *objs, "-lm"], cwd=DDRAW, check=True)
    return EXE


def _first(sections, name):
    return next((s for s in sections if s["_name"].lower() == name.lower()), None)


WIND_DIVISOR = 5000     # main+0x37EC8, written only by the level load 0x4918ED (engine/map.md, The wind)


def wind_mean(lo, hi):
    """tagpu_worldq.c's wind_mean on the map's keys: each draw's speed is uniform on [lo, hi - 1] (lo alone when the
    range is under 2), the ratio a pass pays a windgenerator by min(speed, 5000) / 5000; the mean of that ratio,
    held to 0..1"""
    lim = 1 << 20
    lo, hi = max(-lim, min(lim, lo)), max(-lim, min(lim, hi))
    d = WIND_DIVISOR
    a, b = lo, (hi - 1 if hi - lo >= 2 else lo)
    n = b - a + 1
    if b <= d:
        total = (a + b) * n // 2
    elif a >= d:
        total = d * n
    else:
        total = (a + d) * (d - a + 1) // 2 + d * (b - d)
    m = total / (n * d)
    return 0.0 if m <= 0 else 1.0 if m >= 1 else m


def map_values(vfs, name):
    """(classmap.c's input text for map `name`, its StartPos specials as [(x, z)] by index, its wind and tide)"""
    sys.path.insert(0, str(TASIM))
    import classcheck
    import tavfs
    inp = classcheck.map_inputs(vfs, name, 0)
    fsecs = classcheck.feature_sections(vfs)
    defs, placed = classcheck.resolve_defs(inp["names"], inp["schema"], fsecs)
    text = classcheck.driver_input(inp, defs, placed, classcheck.class_sections(vfs))
    ota = vfs.open(f"maps/{name}.ota")
    gh = _first(tavfs.tdf_sections(ota[0]), "GlobalHeader")
    sch = _first(gh["sub"], "Schema 0")
    starts = {}
    spec = _first(sch["sub"], "specials") if sch else None
    for rec in (spec["sub"] if spec else []):
        k = rec["keys"]
        what = k.get("specialwhat", "")
        if what.lower().startswith("startpos"):
            try:
                starts[int(what[8:])] = (classcheck.atol(k.get("xpos", "0")), classcheck.atol(k.get("zpos", "0")))
            except ValueError:
                pass
    g = gh["keys"]
    wind = wind_mean(classcheck.atol(g.get("minwindspeed", "0")), classcheck.atol(g.get("maxwindspeed", "0")))
    tide = float(classcheck.atol(g.get("tidalstrength", "0")))
    return text, [starts[i] for i in sorted(starts)], wind, tide


def cache_dir():
    """MAIN/.data/impai/coarse-sim/cache: the main checkout's data folder, from any worktree"""
    common = subprocess.run(["git", "rev-parse", "--git-common-dir"], cwd=TREE, capture_output=True, text=True)
    main = (TREE / common.stdout.strip()).resolve().parent if common.returncode == 0 else TREE
    return main / ".data" / "impai" / "coarse-sim" / "cache"


def cached_map(root, prof, name, open_vfs):
    """(the map's values file, its starts, wind and tide) for map `name` of the install at `root`, read once and kept
    under cache_dir() by the SHA-256 of the install's profile and the map's name: reading a map through tavfs costs
    seconds a game, the coarse world's run a fraction of one. What is kept is read from the install at run time and
    stays outside the repository."""
    key = hashlib.sha256(Path(prof).read_bytes() + b"\0" + str(root).encode() + b"\0" + name.encode()).hexdigest()[:24]
    d = cache_dir()
    mapfile, meta = d / f"map-{key}.txt", d / f"map-{key}.json"
    try:
        m = json.loads(meta.read_text())
        if mapfile.exists():
            return mapfile, [tuple(x) for x in m["starts"]], m["wind"], m["tide"]
    except (OSError, ValueError, KeyError):
        pass
    text, starts, wind, tide = map_values(open_vfs(), name)
    d.mkdir(parents=True, exist_ok=True)
    part = mapfile.with_name(f"{mapfile.name}.{os.getpid()}.part")
    part.write_text(text)
    os.replace(part, mapfile)
    part = meta.with_name(f"{meta.name}.{os.getpid()}.part")
    part.write_text(json.dumps({"map": name, "starts": starts, "wind": wind, "tide": tide}))
    os.replace(part, meta)
    return mapfile, starts, wind, tide


def play(a):
    sys.path.insert(0, str(TASIM))
    sys.path.insert(0, str(TREE / "tools" / "wiki"))
    import native
    import tavfs
    exe = build()
    scen = json.loads(Path(a.scenario).read_text())
    setup = scen["setup"]
    seat = a.seat
    if seat is None:
        seat = next(p["slot"] for p in setup["players"] if p.get("controller") == "impai")
    me = next(u for u in scen["units"] if u["owner"] == seat)
    them = [u for u in scen["units"] if u["owner"] != seat]
    store = next((p.get("storage") for p in setup["players"] if p["slot"] == seat), None) or {}
    root, prof = native.profile_file(a.gamedir)
    try:
        mapfile, starts, wind, tide = cached_map(root, prof, setup["map"],
                                                 lambda: tavfs.Vfs(root) if hasattr(tavfs, "Vfs") else tavfs.open_vfs(root))
        out = Path(a.out)
        out.mkdir(parents=True, exist_ok=True)
        args = [str(exe), "--profile", str(prof), "--map", str(mapfile), "--seat", str(seat),
                "--unit", me["type"], str(me["pos"][0]), str(me["pos"][1]), "--until", str(a.until),
                "--wind", f"{wind:.6f}", "--tide", f"{tide:.6f}",
                "--storage", str(store.get("metal", 1000)), str(store.get("energy", 1000)),
                "--log", str(out / f"{a.name}.log")]
        for u in them[:1]:
            args += ["--enemy", str(u["owner"]), u["type"], str(u["pos"][0]), str(u["pos"][1])]
        # WHO STANDS AT EACH START, tagpu_worldq.c's start_seated: a new skirmish with fixed starts seats record r at
        # start r for every player record, whether or not its commander was kept, and leaves the rest empty (-1);
        # random starts let any record stand anywhere (0)
        fixed = str(setup.get("starts", "fixed")).lower() == "fixed"
        slots = {p["slot"] for p in setup["players"]}
        for idx, (x, z) in enumerate(starts):
            seated = (idx + 1 if idx in slots else -1) if fixed else 0
            args += ["--start", str(x), str(z), str(seated)]
        r = subprocess.run(args, capture_output=True, text=True)
    finally:
        prof.unlink()
    sys.stderr.write(r.stderr)
    if r.returncode != 0:
        return r.returncode
    (out / f"{a.name}.json").write_text(r.stdout)
    sys.stdout.write(r.stdout)
    return 0


def main(argv):
    p = argparse.ArgumentParser(prog="coarse.py")
    sub = p.add_subparsers(dest="cmd", required=True)
    sub.add_parser("build")
    pl = sub.add_parser("play")
    pl.add_argument("scenario")
    pl.add_argument("--seat", type=int)
    pl.add_argument("--until", type=int, default=12000)
    pl.add_argument("--out", required=True)
    pl.add_argument("--name", default="game")
    pl.add_argument("--gamedir")
    a = p.parse_args(argv)
    if a.cmd == "build":
        print(build())
        return 0
    return play(a)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
