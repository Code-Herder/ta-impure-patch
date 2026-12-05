#!/usr/bin/env python3
"""coarse.py -- ImpAI on the coarse world: build tools/impai/coarse/coarse_run against a brain, play one seat of a bar
game's scenario on it, or play two brains on the same games and print their economy figures side by side.

    tools/impai/coarse/coarse.py build [--brain BRAIN] [--patch FILE]
    tools/impai/coarse/coarse.py play SCENARIO.json [--brain BRAIN] [--patch FILE] [--seat S] [--until T] [--out DIR]
                                 [--gamedir DIR]
    tools/impai/coarse/coarse.py duo --base BRAIN [--base-patch FILE] --test BRAIN [--test-patch FILE]
                                 [--games ID,ID,...] [--from DIR]... [--until T] [--jobs N] [--out DIR] [--json]
    tools/impai/coarse/coarse.py versus --a BRAIN [--a-patch F] --b BRAIN [--b-patch F] [--games IDs|all] [--seeds K]
                                 [--seed0 N] [--until T] [--jobs N] [--out DIR] [--a-income X] [--b-income X]
                                 [--starts played|scenario] [--logs] [--quiet] [--decide S,H|off] [--decide-observe]
                                 [--in-order]
    tools/impai/coarse/coarse.py fights [--refs DIR] [--kinds K,...] [--seeds K] [--jobs N] [--out DIR]

BRAIN is `tree` (the working tree's, the default), a git ref, or a directory holding the brain's sources (a tree's
root, or a folder of impai_*.c, impai*.h and worldq.h); --patch applies a patch's hunks on the brain's files to it
(hunks on any other file are left out and named). A brain other than the tree's is built in its own folder under the
main checkout's .data/impai/coarse-sim/brains, keyed by its files' digest: the brain's files from BRAIN, every other
source (the lean world, the shared core, the file modules) from the working tree. The lean world is compiled against
the brain's own worldq.h and impai.h, so a brain whose headers the world cannot serve is refused by the compiler, and
the refusal names what differs from the tree's headers.

`play` reads the scenario a bar game was played from (tools/impai/bar.py writes `<id>.scenario.json` beside each
game): its map, the ImpAI seat's commander and start, the other seats' commanders, the storage. The map's values
are read from the install at run time with tools/tasim/classcheck.py's readers (the TNT, the OTA's schema 0, the
feature definitions, moveinfo) and handed to coarse_run in classmap.c's format; the start positions are the OTA's
StartPos specials. Nothing read from the install is written into the repository: the map's values are kept in the
main checkout's .data/impai/coarse-sim/cache (cached_map), the run's JSON and log go to --out.

`duo` plays each game with each brain (--from: the folders whose `*.scenario.json` are the games, by default the
champion's session games; --games picks among them by ID) and prints a line a game: the figures of DUO_FIGURES for
both brains and their difference. The games run on --jobs processes at once, held to places of the run lock
(tools/runlock.py, THE SIM POOL) when they are more than HANDFUL; while an engine run that arrived after the batch
holds its slots, the batch starts no game past the pool's size (THE YIELD). --out keeps each run's JSON and log and
duo.json, every figure of every game.

`versus` plays whole games between two brains: each game with brain a at the scenario's ImpAI seat and b at the
other, then swapped, so each brain plays each start and side (one build with one income on both sides plays each
seed once), for K seeds -- the world's every random draw from the seed, the setup's commander death its rule, the
end one seat left with units or --until -- and prints, a game and in all: wins a / wins b / no end, a's share of the
games that ended with its 95 % Wilson interval, the mean end GameTime, the PAIRS (a seed's game and its swap) won
twice by a, twice by b or split, and how many winners stood at the ImpAI seat. `--games all` plays every loadable
scenario whose seats each start with one unit, once a map and placement. Only the played records' starts are served
seated (`--starts played`, the default; `--starts scenario` seats every player record's, as the engine does, the
cleared human record's start among them). With COARSE_TRACE set in the environment each game also writes THE TRACE
(tools/impai/coarse/trace.py): the world's lines in `<game>.trace`, each brain's on its log (--logs), the lines a
recording gives through trace.py, so one measure reads both worlds. A game ends early when it is DECIDED (`--decide S,H`, by default DECIDE_DEFAULT; `off` plays to the true end):
one seat has held S of both seats' live value for H ticks, and wins at that GameTime; `--decide-observe` instead plays
to the true end and records when each rule of coarse_run's grid would have decided. The games are submitted longest
first by their walls in earlier runs (walls.json; `--in-order` keeps the listed order). `--a-income X` / `--b-income X` multiply that brain's production in every
economy pass (coarse_world.h, CSEAT.income): a handicap that needs no brain change, the judge's measure of what
`versus` can detect. Most pairs split, the position deciding, so `versus` also prints THE PAIRED SCORE (versus_pairs): a pair's
two games compared from the same seat -- a's result there against b's, a win against a loss outright, two wins or
two losses by how much sooner or later they came, and the seat's share of both seats' live value at fixed
GameTimes -- with the sign test over the pairs and the mean's bootstrap interval. Two brains whose worldq.h differ are refused by name: one world serves both. `fights` plays the calibration references' fights (tools/impai/predfit.py's reference set) with no
brain and prints the agreement with the engine's winners and margins.

THE BUILDS. The driver (coarse_run.c and the lean world, this folder's coarse_run-native.exe) is built from the tree
alone; each brain is a shared object, its sources and the seat runner (coarse_seat.c) compiled against its own
headers with every symbol hidden but coarse_seat_api, under .data/impai/coarse-sim/brains/<digest>/seat.so. The
driver loads each apart (coarse_seat.h), so two brains in one game share no symbol and no state. The build is native
gcc, the brain's sources with the Makefile's rounding rule (no contraction), ours with -Wall -Wextra -Werror, the
file modules as tools/tasim/native.py builds them; the executable ends in `.exe` so the tree's ignore rule covers it.
"""

import argparse
import concurrent.futures
import contextlib
import difflib
import fcntl
import hashlib
import json
import math
import os
import random
import re
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
TREE = HERE.parents[2]
DDRAW = TREE / "tagpu" / "ddraw"
TASIM = TREE / "tools" / "tasim"
EXE = HERE / "coarse_run-native.exe"

FILE_FLAGS = ["-std=c99", "-D_DEFAULT_SOURCE", "-Wall", "-Wno-format-truncation", "-Wno-restrict", "-O2", "-Iinc",
              "-Isrc"]
BRAIN = ["impai_know", "impai_tinfo", "impai_brain", "impai_econ", "impai_build", "impai_maps", "impai_mil",
         "impai_react", "impai_fight", "impai_fitparams"]
CORE = ["impai_table", "tasim_snap", "tagpu_placegeo", "tasim_roles", "tasim_sweep", "tagpu_sweepgeo", "tasim_class",
        "tasim_map", "tasim_keys", "tasim_fixed", "tasim_cobfire", "tagpu_cobvm", "tagpu_cob_safe"]
FILES = ["tagpu_vfs", "tagpu_hpi", "tagpu_tdf", "tagpu_buildmenu", "tagpu_guifile"]


def is_brain(name):
    """the brain's files in tagpu/ddraw/src: every impai_* source and header, impai.h and worldq.h"""
    return (name.startswith("impai") and name.endswith((".c", ".h"))) or name == "worldq.h"


class Refused(Exception):
    """a brain the lean world cannot be built against, with the reason"""


def main_dir():
    """the main checkout, from any worktree"""
    common = subprocess.run(["git", "rev-parse", "--git-common-dir"], cwd=TREE, capture_output=True, text=True)
    return (TREE / common.stdout.strip()).resolve().parent if common.returncode == 0 else TREE


def data_dir():
    """MAIN/.data/impai/coarse-sim: where every output and cache of this tool lives"""
    return main_dir() / ".data" / "impai" / "coarse-sim"


def _git(*args, binary=False):
    r = subprocess.run(["git", *args], cwd=TREE, capture_output=True, text=not binary)
    if r.returncode != 0:
        raise Refused(f"git {' '.join(args)}: {(r.stderr if not binary else r.stderr.decode()).strip()}")
    return r.stdout


def _patch_sections(text):
    """[(path, section text)] of a git or unified diff, one a file, the path as the diff's b/ side names it"""
    out, cur, path = [], [], None
    for line in text.splitlines(keepends=True):
        if line.startswith("diff --git "):
            if cur:
                out.append((path, "".join(cur)))
            cur, path = [line], line.split()[-1][2:]
        elif line.startswith("+++ ") and not line.startswith("+++ /dev/null"):
            path = line[4:].split("\t")[0].strip()
            path = path[2:] if path.startswith("b/") else path
            cur.append(line)
        else:
            cur.append(line)
    if cur:
        out.append((path, "".join(cur)))
    return out


def brain_files(spec, patch=None):
    """(a label, {file name: bytes}) of the brain named by `spec` -- `tree`, a git ref or a directory -- with `patch`'s
    hunks on brain files applied; the hunks on other files are left out and named on stderr"""
    src = DDRAW / "src"
    if spec in (None, "tree"):
        label, files = "tree", {f.name: f.read_bytes() for f in src.iterdir() if is_brain(f.name)}
    elif Path(spec).is_dir():
        d = Path(spec)
        d = d / "tagpu" / "ddraw" / "src" if (d / "tagpu" / "ddraw" / "src").is_dir() else d
        label, files = f"dir {spec}", {f.name: f.read_bytes() for f in d.iterdir() if is_brain(f.name)}
        if "impai.h" not in files:
            raise Refused(f"{spec}: no impai.h in {d}")
    else:
        sha = _git("rev-parse", "--verify", "--quiet", f"{spec}^{{commit}}").strip()
        names = _git("ls-tree", "--name-only", sha, "tagpu/ddraw/src/").split()
        label = f"{spec} ({sha[:8]})" if spec[:8] != sha[:8] else sha[:8]
        files = {Path(n).name: _git("show", f"{sha}:{n}", binary=True) for n in names if is_brain(Path(n).name)}
    if patch:
        text = Path(patch).read_text()
        keep, left = [], []
        for path, sec in _patch_sections(text):
            (keep if path.startswith("tagpu/ddraw/src/") and is_brain(Path(path).name) else left).append(sec)
        if left:
            print(f"coarse: {Path(patch).name}: not applied, not the brain's: "
                  + ", ".join(p for p, _ in _patch_sections(text) if not (p.startswith("tagpu/ddraw/src/")
                                                                       and is_brain(Path(p).name))),
                  file=sys.stderr)
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp) / "tagpu" / "ddraw" / "src"
            d.mkdir(parents=True)
            for n, b in files.items():
                (d / n).write_bytes(b)
            r = subprocess.run(["patch", "-p1", "-s", "--no-backup-if-mismatch", "-d", tmp], input="".join(keep),
                               capture_output=True, text=True)
            if r.returncode != 0:
                raise Refused(f"{patch} does not apply to {label}: {(r.stdout + r.stderr).strip()}")
            files = {f.name: f.read_bytes() for f in d.iterdir() if is_brain(f.name)}
        label += f" + {Path(patch).name}"
    return label, files


def _code_lines(b):
    """a header's lines with its comments and blank lines removed: what the compiler reads"""
    t = re.sub(r"/\*.*?\*/", " ", b.decode(errors="replace"), flags=re.S)
    t = re.sub(r"//[^\n]*", "", t)
    return [" ".join(x.split()) for x in t.splitlines() if x.strip()]


def header_diffs(files):
    """[text] for each of worldq.h and impai.h that differs from the tree's: its changed lines, and the code lines among
    them (comments left out)"""
    out = []
    for h in ("worldq.h", "impai.h"):
        mine, theirs = (DDRAW / "src" / h).read_bytes(), files.get(h)
        if theirs is None:
            out.append(f"{h} missing")
            continue
        if mine == theirs:
            continue
        diff = list(difflib.unified_diff(theirs.decode(errors="replace").splitlines(),
                                         mine.decode(errors="replace").splitlines(), lineterm="", n=0))
        changed = sum(1 for x in diff if x[:1] in "+-" and not x.startswith(("+++", "---")))
        code = [x for x in difflib.unified_diff(_code_lines(theirs), _code_lines(mine), lineterm="", n=0)
                if x[:1] in "+-" and not x.startswith(("+++", "---"))]
        out.append(f"{h}: {changed} lines differ from the tree's, {len(code)} of them code (+ the tree's, - the brain's)"
                   + (": " + " | ".join(code[:12]) + (" | ..." if len(code) > 12 else "") if code else ""))
    return out


HOST = [HERE / "coarse_run.c", HERE / "coarse_world.c"]
SEAT = HERE / "coarse_seat.c"
HANDFUL = 4                 # more processes at once than this take places of the sim pool


def _cc_all(root, jobs, tmp):
    """the objects of `jobs` [(flags, source)], compiled in `root` into `tmp`, HANDFUL at a time"""
    def cc(job):
        flags, src = job
        o = Path(tmp) / (Path(src).stem + ".o")
        r = subprocess.run(["gcc", *flags, "-c", "-o", str(o), str(src)], cwd=root, capture_output=True, text=True)
        if r.returncode != 0:
            raise subprocess.CalledProcessError(r.returncode, f"gcc {src}", r.stdout, r.stderr)
        return str(o)
    with concurrent.futures.ThreadPoolExecutor(HANDFUL) as pool:
        return list(pool.map(cc, jobs))


def _compile_host(exe):
    """the driver -- the lean world, the shared core it calls and the install's loader, no brain -- from the tree"""
    inc = ["-Iinc", "-Isrc", f"-I{TASIM}", f"-I{HERE}"]
    strict = ["-std=c99", "-D_DEFAULT_SOURCE", "-Wall", "-Wextra", "-Werror", "-O2", *inc]
    with tempfile.TemporaryDirectory() as tmp:
        jobs = [(["-std=c99", "-O2", "-Iinc", "-Isrc"], "src/lodepng.c")]
        jobs += [(FILE_FLAGS, f"src/{s}.c") for s in FILES]
        jobs += [(strict, f"src/{s}.c") for s in CORE + ["tasim_dmg"] if not is_brain(s)]
        jobs += [(strict, TASIM / "tasim_load.c")] + [(strict, s) for s in HOST]
        objs = _cc_all(DDRAW, jobs, tmp)
        subprocess.run(["gcc", "-o", str(exe), *objs, "-ldl", "-lm"], cwd=DDRAW, check=True)


def _compile_seat(root, so):
    """a brain build's shared object from the sources under `root` (tagpu/ddraw's layout): the brain, the seat runner
    and the shared core it calls, position-independent, every symbol hidden but coarse_seat_api, bound to itself"""
    inc = ["-Iinc", "-Isrc", f"-I{TASIM}", f"-I{HERE}"]
    pic = ["-fPIC", "-fvisibility=hidden"]
    strict = ["-std=c99", "-D_DEFAULT_SOURCE", "-Wall", "-Wextra", "-Werror", "-O2", *pic, *inc]
    with tempfile.TemporaryDirectory() as tmp:
        jobs = [(["-std=c99", "-O2", *pic, "-Iinc", "-Isrc"], "src/lodepng.c")]
        jobs += [([*FILE_FLAGS, *pic], f"src/{s}.c") for s in FILES]
        jobs += [([*strict, "-ffp-contract=off"], f"src/{s}.c") for s in BRAIN]
        jobs += [(strict, f"src/{s}.c") for s in CORE]
        jobs += [(strict, TASIM / "tasim_load.c"), (strict, SEAT)]
        objs = _cc_all(root, jobs, tmp)
        part = so.with_name(so.name + f".{os.getpid()}.part")
        subprocess.run(["gcc", "-shared", "-Wl,-Bsymbolic", "-o", str(part), *objs, "-lm"], cwd=root, check=True)
        os.replace(part, so)


def _world_sources():
    """the sources every build takes from the working tree, whatever the brain"""
    srcs = [DDRAW / "src" / f"{s}.c" for s in CORE + FILES + ["tasim_dmg"] if not is_brain(s)] + HOST + [
        SEAT, HERE / "coarse_world.h", HERE / "coarse_seat.h", TASIM / "tasim_run.c", TASIM / "tasim_load.c"]
    return srcs + [f for f in (DDRAW / "src").glob("*.h") if not is_brain(f.name)]


def _fresh(exe, srcs):
    return exe.exists() and all(exe.stat().st_mtime >= s.stat().st_mtime for s in srcs)


def host():
    """the driver executable, built from the tree when a source is newer"""
    if not _fresh(EXE, _world_sources() + [DDRAW / "src" / "worldq.h"]):
        print(f"coarse: building {EXE.name}", file=sys.stderr, flush=True)
        _compile_host(EXE)
    return EXE


def worldq_refusal(label, files):
    """None, or why the driver cannot serve a brain whose worldq.h is not the tree's"""
    mine = (DDRAW / "src" / "worldq.h").read_bytes()
    theirs = files.get("worldq.h")
    if theirs is None:
        return f"{label} has no worldq.h"
    # a brain whose header lacks or adds a define and nothing else (worldq_added) is served: the define names a value
    # the world serves the same whether the brain names it or not
    if theirs != mine and worldq_added(theirs, mine) is None:
        d = header_diffs({"worldq.h": theirs, "impai.h": (DDRAW / "src" / "impai.h").read_bytes()})
        return f"{label}'s worldq.h differs from the driver's (the tree's): " + "; ".join(d)
    return None


def build(brain=None, patch=None):
    """(the driver, the brain build's shared object) for a brain (brain_files' `spec`, `patch`), the build in its
    folder under data_dir()/brains keyed by the brain files' digest. Refused when the brain's files cannot be had,
    its worldq.h is not the driver's, or the seat runner does not compile against its headers."""
    label, files = brain_files(brain, patch)
    missing = [f"{s}.c" for s in BRAIN + CORE if is_brain(s) and f"{s}.c" not in files]
    if missing:
        raise Refused(f"{label}: no {', '.join(missing)}")
    why = worldq_refusal(label, files)
    if why:
        raise Refused(why)
    exe = host()
    key = hashlib.sha256(b"".join(n.encode() + b"\0" + files[n] + b"\0" for n in sorted(files))).hexdigest()[:16]
    root = data_dir() / "brains" / key
    so = root / "seat.so"
    if _fresh(so, _world_sources()):
        return exe, so
    # the folder is tagpu/ddraw's layout: the tree's src/ by link, the brain's files in place of its own, so a quoted
    # include of a brain header from any source finds the brain's
    src = root / "src"
    src.mkdir(parents=True, exist_ok=True)
    for f in src.iterdir():
        f.unlink()
    for f in (DDRAW / "src").iterdir():
        if not is_brain(f.name):
            (src / f.name).symlink_to(f)
    for n, b in files.items():
        (src / n).write_bytes(b)
    if (root / "inc").is_symlink() or (root / "inc").exists():
        (root / "inc").unlink()
    (root / "inc").symlink_to(DDRAW / "inc")
    (root / "brain.txt").write_text(label + "\n")
    diffs = header_diffs(files)
    print(f"coarse: building {label} in {root}" + "".join(f"\n  {d}" for d in diffs), file=sys.stderr, flush=True)
    try:
        _compile_seat(root, so)
    except subprocess.CalledProcessError as e:
        errs = [x for x in (e.stderr or "").splitlines() if "error" in x][:6]
        raise Refused(f"the seat runner cannot serve {label}: "
                      + ("; ".join(diffs) if diffs else "its headers equal the tree's")
                      + f"; {e.cmd} says: " + " / ".join(errs)) from None
    return exe, so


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
    lo, hi = classcheck.atol(g.get("minwindspeed", "0")), classcheck.atol(g.get("maxwindspeed", "0"))
    tide = float(classcheck.atol(g.get("tidalstrength", "0")))
    return text, [starts[i] for i in sorted(starts)], wind_mean(lo, hi), tide, (lo, hi)


def cache_dir():
    """MAIN/.data/impai/coarse-sim/cache: the main checkout's data folder, from any worktree"""
    return data_dir() / "cache"


def cached_map(root, prof, name, open_vfs, full=False):
    """(the map's values file, its starts, wind and tide; with `full` its wind range too) for map `name` of the
    install at `root`, read once and kept
    under cache_dir() by the SHA-256 of the install's profile and the map's name: reading a map through tavfs costs
    seconds a game, the coarse world's run a fraction of one. What is kept is read from the install at run time and
    stays outside the repository."""
    key = hashlib.sha256(Path(prof).read_bytes() + b"\0" + str(root).encode() + b"\0" + name.encode()).hexdigest()[:24]
    d = cache_dir()
    mapfile, meta = d / f"map-{key}.txt", d / f"map-{key}.json"
    try:
        m = json.loads(meta.read_text())
        if mapfile.exists() and "wind_range" in m:
            got = mapfile, [tuple(x) for x in m["starts"]], m["wind"], m["tide"]
            return got + (tuple(m["wind_range"]),) if full else got
    except (OSError, ValueError, KeyError):
        pass
    text, starts, wind, tide, wr = map_values(open_vfs(), name)
    d.mkdir(parents=True, exist_ok=True)
    part = mapfile.with_name(f"{mapfile.name}.{os.getpid()}.part")
    part.write_text(text)
    os.replace(part, mapfile)
    part = meta.with_name(f"{meta.name}.{os.getpid()}.part")
    part.write_text(json.dumps({"map": name, "starts": starts, "wind": wind, "tide": tide, "wind_range": wr}))
    os.replace(part, meta)
    return (mapfile, starts, wind, tide, wr) if full else (mapfile, starts, wind, tide)


def _vfs_opener(root):
    sys.path.insert(0, str(TREE / "tools" / "wiki"))
    import tavfs
    return lambda: tavfs.Vfs(root) if hasattr(tavfs, "Vfs") else tavfs.open_vfs(root)


def game_args(exe, root, prof, scenario, until, log, seat=None, seats=None, seed=None, played_starts=False):
    """coarse_run's command line for a scenario: `seats` {seat: (shared object, log)} names the seats a brain plays
    (every other seat with a unit stands with no brain), else `seat` (the scenario's ImpAI seat by default) alone
    is played, by `exe`'s pair's shared object and `log`. With `seed` the world draws the wind on the engine's
    clock and every shot from it, and the setup's commander death is the game's rule. With `played_starts` only the records that
    have a unit stand at their starts: the start of a record whose commander the scenario cleared is served empty,
    where the engine (and so `play` and `duo`) serves it seated."""
    scen = json.loads(Path(scenario).read_text())
    setup = scen["setup"]
    if seat is None:
        seat = next(p["slot"] for p in setup["players"] if p.get("controller") == "impai")
    driver, so = exe
    if seats is None:
        seats = {seat: (so, log)}
    store = next((p.get("storage") for p in setup["players"] if p["slot"] == seat), None) or {}
    mapfile, starts, wind, tide, wr = cached_map(root, prof, setup["map"], _vfs_opener(root), full=True)
    args = [str(driver), "--profile", str(prof), "--map", str(mapfile), "--until", str(until),
            "--wind", f"{wind:.6f}", "--tide", f"{tide:.6f}",
            "--storage", str(store.get("metal", 1000)), str(store.get("energy", 1000)), "--timeline", str(seat)]
    played = set()
    for u in scen["units"]:
        if u["owner"] in played:
            continue
        played.add(u["owner"])
        so_, lg = seats.get(u["owner"], ("-", "-"))
        args += ["--player", str(u["owner"]), str(so_), u["type"], str(u["pos"][0]), str(u["pos"][1]), str(lg)]
    if seed is not None:
        args += ["--seed", str(seed), "--wind-range", str(wr[0]), str(wr[1])]
        if setup.get("commander_death"):
            args.append("--commander-death")
    # WHO STANDS AT EACH START, tagpu_worldq.c's start_seated: a new skirmish with fixed starts seats record r at
    # start r for every player record, whether or not its commander was kept, and leaves the rest empty (-1);
    # random starts let any record stand anywhere (0)
    fixed = str(setup.get("starts", "fixed")).lower() == "fixed"
    slots = {p["slot"] for p in setup["players"]}
    if played_starts:
        slots &= {u["owner"] for u in scen["units"]}
    for idx, (x, z) in enumerate(starts):
        seated = (idx + 1 if idx in slots else -1) if fixed else 0
        args += ["--start", str(x), str(z), str(seated)]
    return args


# THE DECISION's rule for versus by default. VALIDATED on 360 games played to their true end (the mirror set, b's
# income 0.9 and b9ee439d against 39562add, 8 seeds; MAIN/.data/impai/coarse-sim/s7/grid.txt): it decides 57 % of
# them, its winner is the true winner in all 202 that ended, and it calls 3 of the 38 that reach the cap, each on a lead
# of 0.66-0.76 of the value at the cap. A lower S calls stalemates: two of the seven maps start a seat at 0.56 of the
# value, their commanders' costs differing, so 0.60 is barely a lead there.
DECIDE_DEFAULT = "0.65,900"


def decide_args(a):
    """coarse_run's decision options from --decide S,H and --decide-observe (coarse_run.c, THE DECISION); --decide
    off or none plays to the true end"""
    d = getattr(a, "decide", None)
    out = ["--decide", d] if d and d != "off" else []
    return out + (["--decide-observe"] if getattr(a, "decide_observe", False) else [])


def play(a):
    sys.path.insert(0, str(TASIM))
    import native
    try:
        exe = build(a.brain, a.patch)
    except Refused as e:
        print(f"coarse: refused: {e}", file=sys.stderr)
        return 2
    root, prof = native.profile_file(a.gamedir)
    out = Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    try:
        r = subprocess.run(game_args(exe, root, prof, a.scenario, a.until, out / f"{a.name}.log", a.seat)
                           + decide_args(a), capture_output=True, text=True)
    finally:
        prof.unlink()
    sys.stderr.write(r.stderr)
    if r.returncode != 0:
        return r.returncode
    (out / f"{a.name}.json").write_text(r.stdout)
    sys.stdout.write(r.stdout)
    return 0


# ---- duo: two brains on the same games ----------------------------------------------------------------------------

MARKS = (10000, 20000, 30000, 40000)
WINDOWS = ((18000, 24000), (24000, 36000), (36000, 42000))
DEFAULT_FROM = Path("runs") / "session" / "base-b2626062817f" / "base"     # under MAIN/.data/impai
# the IMPAI_C_* categories figures() reads (impai.h)
C_ENERGY, C_FACTORY = 3, 5


def _at(samples, t, key):
    """a sample's value at GameTime t: the last sample at or before it, None before the first"""
    best = None
    for x in samples:
        if x["t"] <= t:
            best = x
    return None if best is None else best[key]


def figures(run, until):
    """the economy figures of one coarse_run JSON (DUO_FIGURES)"""
    ev, defs, sam = run["events"], run["defs"], run["samples"]
    cat = lambda n: defs.get(n, {}).get("cat", -1)
    starts = [e for e in ev if e["ev"] == "start"]
    done = [e for e in ev if e["ev"] == "done"]
    f = {"starts": [(e["t"], e["type"]) for e in starts]}
    plant_starts = [e["t"] for e in starts if cat(e["type"]) == C_FACTORY]
    plant_done = [e["t"] for e in done if cat(e["type"]) == C_FACTORY]
    f["first_plant"] = plant_starts[0] if plant_starts else None
    f["plants"] = len(plant_done)
    for m in MARKS:
        if m > until:
            continue
        k = m // 1000
        f[f"units{k}"] = sum(1 for e in done if e["t"] <= m)
        f[f"army{k}"] = round(sum(defs[e["type"]]["m"] for e in done if e["t"] <= m and defs[e["type"]]["armed"]))
        f[f"mi{k}"] = _at(sam, m, "metal_in")
        f[f"ei{k}"] = _at(sam, m, "energy_in")
        f[f"mw{k}"] = round(_at(sam, m, "metal_wasted") or 0)
        f[f"ew{k}"] = round(_at(sam, m, "energy_wasted") or 0)
        f[f"egen{k}"] = sum(1 for e in starts if e["t"] <= m and cat(e["type"]) == C_ENERGY)
    for lo, hi in WINDOWS:
        if hi > until:
            continue
        k = f"{lo // 1000}-{hi // 1000}k"
        made = (_at(sam, hi, "energy_total") or 0) - (_at(sam, lo, "energy_total") or 0)
        waste = (_at(sam, hi, "energy_wasted") or 0) - (_at(sam, lo, "energy_wasted") or 0)
        f[f"ewaste {k}"] = f"{waste:.0f}/{made:.0f}"
        f[f"ewaste_frac {k}"] = round(waste / made, 2) if made > 0 else None
        f[f"army_done {k}"] = sum(1 for e in done if lo < e["t"] <= hi and defs[e["type"]]["armed"])
    # the big energy buildings: those of the seat's energy types whose gain is at least ten times its smallest's
    gains = [defs[e["type"]]["egain"] for e in starts if cat(e["type"]) == C_ENERGY and defs[e["type"]]["egain"] > 0]
    big = 10 * min(gains) if gains else None
    f["big_energy"] = [e["t"] for e in starts if big and cat(e["type"]) == C_ENERGY and defs[e["type"]]["egain"] >= big]
    # THE FACTORY HOLD: after the first plant stands, the longest stretch in which no factory begins a product
    prods = sorted(e["t"] for e in starts if cat(e["by"]) == C_FACTORY)
    if plant_done:
        t0 = plant_done[0]
        edges = [t0] + [t for t in prods if t >= t0] + [until]
        gaps = [(b - a, a) for a, b in zip(edges, edges[1:])]
        f["hold"], f["hold_at"] = max(gaps)
    else:
        f["hold"], f["hold_at"] = None, None
    f["products"] = len(prods)
    return f


def parting(a, b):
    """(index, base's (t, type), test's (t, type)) of the first construction start whose type differs, None when the
    two lists agree to the end of both"""
    for i in range(max(len(a), len(b))):
        x = a[i] if i < len(a) else (None, "-")
        y = b[i] if i < len(b) else (None, "-")
        if x[1] != y[1]:
            return i, x, y
    return None


def decision_lines(path):
    """the `why` and `plant` lines of a run's log, in order"""
    try:
        return [x.rstrip("\n") for x in open(path) if x.startswith(("impai: why ", "impai: plant "))]
    except OSError:
        return []


def line_parting(a, b):
    for i in range(max(len(a), len(b))):
        x = a[i] if i < len(a) else "-"
        y = b[i] if i < len(b) else "-"
        if x != y:
            m = re.search(r" t(?:=|ime=)(\d+)", x) or re.search(r" t(?:=|ime=)(\d+)", y)
            return {"i": i, "t": int(m.group(1)) if m else None, "base": x[:200], "test": y[:200]}
    return None


# the figures a duo line prints, in order: (key, label)
DUO_FIGURES = [("first_plant", "plant"), ("units20", "u20"), ("units40", "u40"), ("army20", "army20"),
               ("army30", "army30"), ("army40", "army40"), ("mi20", "mi20"), ("mi40", "mi40"), ("ei20", "ei20"),
               ("ei40", "ei40"), ("mw40", "mw40"), ("ew40", "ew40"), ("egen40", "egen40"), ("hold", "hold"),
               ("plants", "plants")]


def _num(v):
    return f"{v:.1f}" if isinstance(v, float) else str(v)


def _diff(a, b):
    if isinstance(a, (int, float)) and isinstance(b, (int, float)):
        d = b - a
        return f"{d:+.1f}" if isinstance(d, float) else f"{d:+d}"
    return "="


def scenarios(dirs):
    """{game ID: scenario path} of the folders, the first folder's game first"""
    found = {}
    for d in dirs:
        for f in sorted(Path(d).glob("*.scenario.json")):
            if f.name.endswith(".end.scenario.json"):
                continue
            found.setdefault(f.name[:-len(".scenario.json")], f)
    return found


def loadable(scenario):
    """None, or why play cannot load the scenario"""
    try:
        scen = json.loads(Path(scenario).read_text())
        setup = scen["setup"]
        if setup.get("setup") or setup.get("mod"):
            return f"a mod's setup ({setup.get('setup') or setup.get('mod')}): out of scope"
        seat = next((p["slot"] for p in setup["players"] if p.get("controller") == "impai"), None)
        if seat is None:
            return "no ImpAI seat"
        mine = [u for u in scen["units"] if u["owner"] == seat]
        if not mine:
            return "the ImpAI seat has no unit"
        if len(mine) > 1:
            return f"the ImpAI seat starts with {len(mine)} units; play spawns its first alone"
    except (OSError, ValueError, KeyError) as e:
        return f"unreadable: {e}"
    return None


def duo(a):
    sys.path.insert(0, str(TASIM))
    import native
    try:
        exes = {"base": build(a.base, a.base_patch), "test": build(a.test, a.test_patch)}
    except Refused as e:
        print(f"coarse: refused: {e}", file=sys.stderr)
        return 2
    dirs = a.from_ or [main_dir() / ".data" / "impai" / DEFAULT_FROM]
    found = scenarios(dirs)
    ids = a.games.split(",") if a.games else list(found)
    games, skipped = [], []
    for g in ids:
        if g not in found:
            skipped.append((g, "no such scenario in " + ", ".join(str(d) for d in dirs)))
            continue
        why = loadable(found[g])
        if why and not why.startswith("the ImpAI seat starts with"):
            skipped.append((g, why))
            continue
        if why:
            print(f"coarse: {g}: {why}", file=sys.stderr)
        games.append(g)
    out = Path(a.out) if a.out else data_dir() / "runs" / f"duo-{os.getpid()}"
    out.mkdir(parents=True, exist_ok=True)
    root, prof = native.profile_file(a.gamedir)
    t0 = time.monotonic()
    try:
        # the maps first, one at a time: a map not yet in the cache is read once, not by two workers at once
        for g in list(games):
            try:
                cached_map(root, prof, json.loads(found[g].read_text())["setup"]["map"], _vfs_opener(root))
            except Exception as e:      # the install's reader refuses the map: the game cannot be loaded
                skipped.append((g, f"the map does not load: {e}"))
                games.remove(g)
        jobs = [(g, side) for g in games for side in ("base", "test")]

        def one(job):
            g, side = job
            log = out / f"{g}.{side}.log"
            with game() as argv:
                r = subprocess.run(argv(game_args(exes[side], root, prof, found[g], a.until, log)),
                                   capture_output=True, text=True)
            if r.returncode != 0:
                return job, None, r.stderr.strip().splitlines()[-1:] or [f"exit {r.returncode}"]
            (out / f"{g}.{side}.json").write_text(r.stdout)
            return job, json.loads(r.stdout), None

        got, n, busy = _pool(a.jobs, f"coarse duo, {len(jobs)} runs", one, jobs, a.min_jobs)
        results = {job: (run, err) for job, run, err in got}
    finally:
        prof.unlink()
    wall = time.monotonic() - t0
    table = {}
    for g in games:
        (rb, eb), (rt, et) = results[(g, "base")], results[(g, "test")]
        if rb is None or rt is None:
            skipped.append((g, f"a run failed: {eb or et}"))
            continue
        fb, ft = figures(rb, a.until), figures(rt, a.until)
        part = parting(fb["starts"], ft["starts"])
        lp = line_parting(decision_lines(out / f"{g}.base.log"), decision_lines(out / f"{g}.test.log"))
        table[g] = {"base": fb, "test": ft, "parting": part, "line_parting": lp}
        cells = [f"part {('#%d %s/%s %s/%s' % (part[0] + 1, part[1][0], part[2][0], part[1][1], part[2][1])) if part else 'none'}"]
        cells.append(f"lines {lp['t'] if lp else 'none'}")
        for key, label in DUO_FIGURES:
            if key in fb:
                cells.append(f"{label} {_num(fb[key])}/{_num(ft[key])} ({_diff(fb[key], ft[key])})")
        print(f"{g:34s} " + "  ".join(cells), flush=True)
    for g, why in skipped:
        print(f"{g:34s} not played: {why}")
    print(f"duo: {len(table)} games, {len(jobs)} runs, {pool_says(n, busy, wall)}, {wall:.1f} s; base {a.base}"
          + (f" + {a.base_patch}" if a.base_patch else "") + f", test {a.test}"
          + (f" + {a.test_patch}" if a.test_patch else "") + f"; until {a.until}; runs in {out}")
    (out / "duo.json").write_text(json.dumps({"base": a.base, "base_patch": a.base_patch, "test": a.test,
                                              "test_patch": a.test_patch, "until": a.until, "wall_s": wall,
                                              "games": table, "skipped": skipped}, indent=1))
    if a.json:
        print(json.dumps(table))
    return 0


# ---- versus: two brains in whole games -----------------------------------------------------------------------------

VERSUS_GAMES = "bar-hota-coreprime-cc-1,bar-hota-redtriangle-ac-1,bar-hota-plainspasses-ac-1"


BATCH = 30          # a batch of more jobs than this asks the sim pool for at least MIN_BATCH_SLOTS places
MIN_BATCH_SLOTS = 8


def min_jobs(asked, most, njobs):
    """the fewest places a pool accepts from the sim pool: `asked` (--min-jobs) when given, else half of `most`, and at
    least MIN_BATCH_SLOTS for a batch over BATCH jobs -- a grant is fixed at admission and never grows, so a batch that
    took one free slot would run serially to its end; it waits in the lock's queue for a useful grant instead"""
    least = asked if asked is not None else max(most // 2, MIN_BATCH_SLOTS if njobs > BATCH else 1)
    return max(1, min(least, most))


@contextlib.contextmanager
def _plain_turn():
    yield lambda cmd: [str(c) for c in cmd]


# The batch this process plays its games in: each game's turn on it, and the seconds its games have played. One batch
# plays at a time, so one holder serves every job's thread.
_batch = {"turn": _plain_turn, "busy": 0.0, "lock": threading.Lock()}


@contextlib.contextmanager
def game():
    """one game's turn in the batch: waits while an engine run that arrived after the batch leaves it no place to start
    the game on (runlock.Workers.game, THE YIELD), then yields argv(cmd), the game's one process as the batch starts
    it -- under the sim pool's memory bound and counted as playing for its life. Outside a pooled batch it waits for
    nothing and yields the command as it is. The seconds inside the `with` are the game's own (pool_says)."""
    with _batch["turn"]() as argv:
        t = time.monotonic()
        try:
            yield argv
        finally:
            with _batch["lock"]:
                _batch["busy"] += time.monotonic() - t


def _pool(n, what, fn, jobs, least=None, admitted=None):
    """fn over jobs on threads, held to places of the run lock's sim pool (runlock.sim_pool, THE SIM POOL: outside
    the 28 slots, idle priority, each game started inside game()) past HANDFUL, asking for at most n and at least
    min_jobs(least, ...): (the results in the jobs' order, the places granted, the sum of the games' own wall seconds)
    -- that sum over the batch's wall is its effective cores, which shows a starved grant or a batch yielding to an
    engine run. `admitted`, a list, gets the monotonic time the places were granted, so the batch's wall can leave out
    its wait in the queue."""
    n = max(1, min(n, len(jobs)))
    admitted = admitted if admitted is not None else []
    _batch["busy"] = 0.0
    if n > HANDFUL:
        sys.path.insert(0, str(TREE / "tools"))
        import runlock
        with runlock.sim_pool(TREE, what, n, min_jobs(least, n, len(jobs))) as phase:
            admitted.append(time.monotonic())
            plain, _batch["turn"] = _batch["turn"], phase.game
            try:
                with concurrent.futures.ThreadPoolExecutor(phase.n) as pool:
                    return list(pool.map(fn, jobs)), phase.n, _batch["busy"]
            finally:
                _batch["turn"] = plain
    admitted.append(time.monotonic())
    with concurrent.futures.ThreadPoolExecutor(n) as pool:
        return list(pool.map(fn, jobs)), n, _batch["busy"]


def pool_says(n, busy, wall):
    """the summary line's account of the pool: the places granted and the effective cores"""
    return f"{n} places granted, {busy / wall if wall > 0 else 0:.1f} effective cores"


def wilson(k, n, z=1.96):
    """the 95 % Wilson interval of k successes in n trials, (lo, hi); (0, 1) for none"""
    if n <= 0:
        return 0.0, 1.0
    p = k / n
    c = (p + z * z / (2 * n)) / (1 + z * z / n)
    h = z * ((p * (1 - p) / n + z * z / (4 * n * n)) ** 0.5) / (1 + z * z / n)
    return max(0.0, c - h), min(1.0, c + h)


def versus_table(rows):
    """the figures of a set of versus games: wins of a and b, no end, a's share of the games that ended and its
    interval, the mean end, and the PAIRS -- a seed's game and its swap -- won by a twice, by b twice, or split"""
    wa = sum(1 for r in rows if r["winner"] == "a")
    wb = sum(1 for r in rows if r["winner"] == "b")
    ends = [r["end"] for r in rows if r["end"]]
    lo, hi = wilson(wa, wa + wb)
    pairs = {}
    for r in rows:
        pairs.setdefault((r["game"], r["seed"]), []).append(r["winner"])
    both = [v for v in pairs.values() if len(v) == 2]
    return {"a": wa, "b": wb, "none": len(rows) - wa - wb, "n": len(rows),
            "share_a": wa / (wa + wb) if wa + wb else None, "ci": (lo, hi),
            "end": sum(ends) / len(ends) if ends else None,
            "pairs_a": sum(1 for v in both if v == ["a", "a"]), "pairs_b": sum(1 for v in both if v == ["b", "b"]),
            "pairs_split": sum(1 for v in both if sorted(v, key=str) != ["a", "a"] and sorted(v, key=str) != ["b", "b"]),
            "at_imp": sum(1 for r in rows if r["winner"] and r["winner_at_imp"]),
            "at_other": sum(1 for r in rows if r["winner"] and not r["winner_at_imp"])}


SCORE_TIMES = (15000, 30000, 45000)     # the GameTimes the value shares are compared at
SCORE_BOOT = 2000                       # the bootstrap's resamples, drawn from a fixed seed

# LONGEST GAMES FIRST: a batch's wall is its longest game's when that game starts last, so versus submits its games by
# their expected wall, longest first. The expectation is the median of each game's last WALLS_KEEP walls under the same
# decision rule (walls.json in data_dir(), written by versus as each game finishes), else the game's map area at the
# median seconds a cell of the games that have walls.
WALLS_KEEP = 24
_walls_lock = threading.Lock()


def walls_file():
    return data_dir() / "walls.json"


def _walls_read():
    try:
        return json.loads(walls_file().read_text())
    except (OSError, ValueError):
        return {}


def wall_key(game, decide):
    return f"{game}|{decide if decide and decide != 'off' else 'full'}"


def record_wall(game, decide, wall):
    """adds one game's wall seconds to walls.json, under a file lock so that two batches at once both keep theirs"""
    f = walls_file()
    with _walls_lock, open(f.with_name(f.name + ".lock"), "w") as lk:
        fcntl.flock(lk, fcntl.LOCK_EX)
        t = _walls_read()
        k = wall_key(game, decide)
        t[k] = (t.get(k, []) + [round(wall, 2)])[-WALLS_KEEP:]
        part = f.with_name(f"{f.name}.{os.getpid()}.part")
        part.write_text(json.dumps(t, indent=0, sort_keys=True))
        os.replace(part, f)


def map_cells(mapfile):
    """the map's area in the values file's cells (its first line, `map W H ...`)"""
    with open(mapfile) as f:
        head = f.readline().split()
    return int(head[1]) * int(head[2]) if len(head) > 2 and head[0] == "map" else 0


def expected_walls(games, decide, cells):
    """{game: expected wall seconds} (LONGEST GAMES FIRST); `cells` {game: map area}"""
    t = _walls_read()
    med = lambda xs: sorted(xs)[len(xs) // 2]
    known = {g: med(t[wall_key(g, decide)]) for g in games if t.get(wall_key(g, decide))}
    rates = [known[g] / cells[g] for g in known if cells.get(g)]
    rate = med(rates) if rates else 1.0
    return {g: known.get(g, cells.get(g, 0) * rate) for g in games}


def _result(won, lost, end, cap):
    """one side's result in one game: a win at GameTime T is 1 - T / 2cap, a loss minus that, no end 0 -- a sooner
    win and a later loss score higher. A DECIDED game's T is the GameTime its lead had been held long enough, sooner
    than the kill would have come, so two decided wins at one seat compare how soon each lead was clear."""
    if won:
        return 1 - end / (2 * cap)
    if lost:
        return -(1 - end / (2 * cap))
    return 0.0


def _value_share(r, seat, other, t):
    """seat's share of the two seats' live value at GameTime t (the run's value series); from the game's end on, 1
    for the winner and 0 for the loser; None where the series does not reach t"""
    if r["end"] and t >= r["end"]:
        w = r["winner_seat"]
        return 1.0 if w == seat else 0.0 if w == other else 0.5
    v = r.get("value") or {}
    k = t // v.get("every", 1) - 1
    a, b = v.get(str(seat), []), v.get(str(other), [])
    if k < 0 or k >= len(a) or k >= len(b) or a[k] + b[k] <= 0:
        return None
    return a[k] / (a[k] + b[k])


def versus_pairs(rows, cap):
    """THE PAIRED SCORE: for each pair -- a seed's game with a at the scenario's ImpAI seat and its swap with b there
    -- brain a's result against brain b's FROM THE SAME POSITION: `end`, the difference of _result (a win against a
    loss counts outright, about 1.4; two wins or two losses at that seat by how much sooner or later the game ended,
    the difference of the end GameTimes over 2cap), and at each SCORE_TIMES the difference of the seat's value
    share. The other position gives the same differences: each game is zero-sum, so a's result there is minus b's at
    the ImpAI seat in the same game. A pair is therefore one sample; {(game, seed): {"end": d, t: d or None}}"""
    by = {}
    for r in rows:
        by.setdefault((r["game"], r["seed"]), {})[r["swap"]] = r
    out = {}
    for key, two in by.items():
        if 0 not in two or 1 not in two:
            continue
        ab, ba = two[0], two[1]
        imp, oth = ab["seat_a"], ab["seat_b"]
        s = {"end": _result(ab["winner"] == "a", ab["winner"] == "b", ab["end"] or cap, cap) -
                    _result(ba["winner"] == "b", ba["winner"] == "a", ba["end"] or cap, cap)}
        for t in SCORE_TIMES:
            x, y = _value_share(ab, imp, oth, t), _value_share(ba, imp, oth, t)
            s[t] = None if x is None or y is None else x - y
        out[key] = s
    return out


def sign_p(pos, neg):
    """the exact two-sided sign test's p of pos against neg (ties left out)"""
    n = pos + neg
    if not n:
        return 1.0
    return min(1.0, 2 * sum(math.comb(n, i) for i in range(min(pos, neg) + 1)) / 2 ** n)


def paired_summary(xs):
    """n, the signs, the sign test's p, the mean and its 95 % percentile bootstrap interval over the pairs"""
    xs = [x for x in xs if x is not None]
    if not xs:
        return None
    n = len(xs)
    pos, neg = sum(1 for x in xs if x > 1e-12), sum(1 for x in xs if x < -1e-12)
    rnd = random.Random(1)
    ms = sorted(sum(rnd.choice(xs) for _ in range(n)) / n for _ in range(SCORE_BOOT))
    return {"n": n, "pos": pos, "neg": neg, "p": sign_p(pos, neg), "mean": sum(xs) / n,
            "ci": (ms[int(0.025 * SCORE_BOOT)], ms[int(0.975 * SCORE_BOOT) - 1])}


def score_line(label, s):
    if not s:
        return f"{label}: -"
    return (f"{label}: pairs {s['n']}, a better {s['pos']} / b better {s['neg']} (sign test p {s['p']:.3f}); mean "
            f"{s['mean']:+.3f} [{s['ci'][0]:+.3f}, {s['ci'][1]:+.3f}]")


def versus_line(label, f):
    share = "-" if f["share_a"] is None else f"{100 * f['share_a']:.0f} % [{100 * f['ci'][0]:.0f}, {100 * f['ci'][1]:.0f}]"
    end = "-" if f["end"] is None else f"{f['end']:.0f}"
    return (f"{label}: wins a {f['a']} / b {f['b']} / no end {f['none']} of {f['n']}; a's share {share}; mean end "
            f"{end}; pairs a-a {f['pairs_a']} b-b {f['pairs_b']} split {f['pairs_split']}; winner at the ImpAI seat "
            f"{f['at_imp']}, at the other {f['at_other']}")


def versus_all(found):
    """the games `--games all` plays: every scenario that loads whose seats each start with one unit (an exploit
    scenario's several units would be played as its first alone), one of each that places the same units on the same
    map (a mapped and an unmapped twin are one game here: the world serves every block explored)"""
    games, seen = [], set()
    for g in sorted(found):
        if loadable(found[g]) is not None:
            continue
        scen = json.loads(found[g].read_text())
        owners = [u["owner"] for u in scen["units"]]
        if len(owners) != len(set(owners)) or len(owners) < 2:
            continue
        key = (scen["setup"]["map"], tuple(sorted((u["owner"], u["type"], *u["pos"]) for u in scen["units"])))
        if key not in seen:
            seen.add(key)
            games.append(g)
    return games


def _interface_lines(text):
    """a header's lines with its comments and blank space removed"""
    if isinstance(text, bytes):
        text = text.decode("utf-8", "replace")
    text = re.sub(r"/\*.*?\*/", " ", text or "", flags=re.S)
    text = re.sub(r"//[^\n]*", " ", text)
    return [" ".join(x.split()) for x in text.splitlines() if x.strip()]


def worldq_added(a, b):
    """whether one world serves two brains' worldq.h: [] when they are the same but for comments, the names of the
    defines that one of them adds when that is all that differs -- a name for a value the world already serves the
    same to both -- and None otherwise (a type, an op or a shared define's value differs)"""
    la, lb = _interface_lines(a), _interface_lines(b)
    if la == lb:
        return []
    names = []
    for tag, i1, i2, j1, j2 in difflib.SequenceMatcher(a=la, b=lb, autojunk=False).get_opcodes():
        if tag == "equal":
            continue
        if tag not in ("insert", "delete"):
            return None
        for x in la[i1:i2] + lb[j1:j2]:
            if not x.startswith("#define "):
                return None
            names.append(x.split()[1])
    return names


def versus(a):
    """each game played with brain a at the scenario's ImpAI seat and brain b at the other, then the sides swapped,
    for each of --seeds seeds: the wins of each, the games with no end by --until, the mean end GameTime"""
    sys.path.insert(0, str(TASIM))
    import native
    if a.decide_observe:
        a.decide = "off"            # the observed rules are read off games played to their true end
    try:
        _la, fa = brain_files(a.a, a.a_patch)
        _lb, fb = brain_files(a.b, a.b_patch)
        added = worldq_added(fa.get("worldq.h"), fb.get("worldq.h"))
        if added is None:
            raise Refused(f"the two brains' worldq.h differ ({_la}, {_lb}): one world cannot serve both")
        if added:
            print(f"coarse: the brains' worldq.h differ only by comments and by defines one alone names "
                  f"({', '.join(added)}): one world serves both", file=sys.stderr)
        (driver, so_a), (_d, so_b) = build(a.a, a.a_patch), build(a.b, a.b_patch)
    except Refused as e:
        print(f"coarse: refused: {e}", file=sys.stderr)
        return 2
    dirs = a.from_ or [main_dir() / ".data" / "impai" / DEFAULT_FROM]
    found = scenarios(dirs)
    if a.games == "all":
        games = versus_all(found)
    else:
        games = [g for g in (a.games or VERSUS_GAMES).split(",") if g in found]
    out = Path(a.out) if a.out else data_dir() / "runs" / f"versus-{os.getpid()}"
    out.mkdir(parents=True, exist_ok=True)
    root, prof = native.profile_file(a.gamedir)
    t0 = time.monotonic()
    try:
        cells = {}
        for g in games:
            mf = cached_map(root, prof, json.loads(found[g].read_text())["setup"]["map"], _vfs_opener(root), full=True)[0]
            cells[g] = map_cells(mf)
        # THE SWAP: a game and the same game with a and b trading seats, so each brain plays each start and side.
        # One build on both sides with one income plays the same game swapped, so the swap is left out.
        same = so_a == so_b and a.a_income == a.b_income
        jobs = [(g, seed, swap) for g in games for seed in range(a.seed0, a.seed0 + a.seeds)
                for swap in ((0,) if same else (0, 1))]
        order = {j: i for i, j in enumerate(jobs)}
        if not a.in_order:
            exp = expected_walls(games, a.decide, cells)
            jobs.sort(key=lambda j: -exp[j[0]])

        def one(job):
            g, seed, swap = job
            scen = json.loads(found[g].read_text())
            owners = []
            for u in scen["units"]:
                if u["owner"] not in owners:
                    owners.append(u["owner"])
            imp = next(p["slot"] for p in scen["setup"]["players"] if p.get("controller") == "impai")
            other = next(o for o in owners if o != imp)
            sa, sb = (imp, other) if not swap else (other, imp)
            name = f"{g}.s{seed}.{'ab' if not swap else 'ba'}"
            logs = a.logs
            seats = {sa: (so_a, out / f"{name}.a.log" if logs else "-"), sb: (so_b, out / f"{name}.b.log" if logs else "-")}
            args = game_args((driver, so_a), root, prof, found[g], a.until, None, seat=sa, seats=seats, seed=seed,
                             played_starts=a.starts == "played")
            for s, x in ((sa, a.a_income), (sb, a.b_income)):
                if x != 1.0:
                    args += ["--income", str(s), repr(x)]
            args += decide_args(a)
            if os.environ.get("COARSE_TRACE"):
                # THE TRACE (tools/impai/coarse/trace.py): the world's lines here, the brains' on their logs
                args += ["--trace", str(out / f"{name}.trace")]
            with game() as argv:
                t = time.monotonic()
                r = subprocess.run(argv(args), capture_output=True, text=True)
                took = time.monotonic() - t
            if r.returncode != 0:
                return job, None, (r.stderr.strip().splitlines() or [f"exit {r.returncode}"])[-1]
            record_wall(g, a.decide, took)
            if logs and r.stderr:
                (out / f"{name}.err").write_text(r.stderr)
            run = json.loads(r.stdout)
            run.pop("events", None)
            run.pop("samples", None)
            run["brains"] = {"a": sa, "b": sb}
            (out / f"{name}.json").write_text(json.dumps(run))
            gm = run["game"]
            side = {sa: "a", sb: "b"}
            return job, {"game": g, "seed": seed, "swap": swap, "seat_a": sa, "seat_b": sb,
                         "winner": side.get(gm["winner"]), "winner_at_imp": gm["winner"] == imp,
                         "end": gm["end"], "reason": gm["reason"], "winner_seat": gm["winner"],
                         "decided": gm.get("decided") or None, "observed": gm.get("decide_observed"),
                         "ticks": gm["ticks"], "value": run.get("value"),
                         "first_contact": gm["first_contact"] or None, "seats": gm["seats"],
                         "wall_s": run["timing"]["wall_s"], "ticks_per_s": run["timing"]["ticks_per_s"]}, None

        admitted = []
        results, n, busy = _pool(a.jobs, f"coarse versus, {len(jobs)} games", one, jobs, a.min_jobs, admitted)
        results.sort(key=lambda x: order[x[0]])
    finally:
        prof.unlink()
    done = time.monotonic()
    wall, queued = done - admitted[0], admitted[0] - t0
    rows = []
    for job, res, err in results:
        g, seed, swap = job
        if res is None:
            print(f"{g} seed {seed} {'ba' if swap else 'ab'}: failed: {err}")
            continue
        rows.append(res)
        if a.quiet:
            continue
        sa, sb = str(res["seat_a"]), str(res["seat_b"])
        za, zb = res["seats"].get(sa, {}), res["seats"].get(sb, {})
        print(f"{g:30s} seed {seed} a@{sa} b@{sb}: winner {res['winner'] or '-'} end {res['end']} ({res['reason']}) "
              f"contact {res['first_contact']}  lost a {za.get('lost')} b {zb.get('lost')}  built a {za.get('built')} "
              f"b {zb.get('built')}  {res['wall_s']:.1f} s {res['ticks_per_s']:.0f} t/s", flush=True)
    tag = lambda x, p: f" + {p}" if p else ""
    inc = lambda x: f" x{x:g} income" if x != 1.0 else ""
    for g in games:
        sub = [r for r in rows if r["game"] == g]
        if len(games) > 1 and sub:
            print(versus_line(f"  {g}", versus_table(sub)))
    total = versus_table(rows)
    print(versus_line(f"versus: a {a.a}{tag(a.a, a.a_patch)}{inc(a.a_income)} | b {a.b}{tag(a.b, a.b_patch)}"
                      f"{inc(a.b_income)}", total))
    pairs = versus_pairs(rows, a.until)
    score = {"end": paired_summary([x["end"] for x in pairs.values()])}
    score.update({t: paired_summary([x[t] for x in pairs.values()]) for t in SCORE_TIMES})
    if pairs:
        print(score_line("  score, the end", score["end"]))
        for t in SCORE_TIMES:
            print(score_line(f"  score, value share at {t}", score[t]))
    print(f"  {len(jobs)} games, {pool_says(n, busy, wall)}, {wall:.1f} s from admission ({queued:.1f} s before it: "
          f"the build, the maps and the run lock's queue); runs in {out}")
    (out / "versus.json").write_text(json.dumps({"a": a.a, "a_patch": a.a_patch, "a_income": a.a_income, "b": a.b,
                                                 "b_patch": a.b_patch, "b_income": a.b_income, "starts": a.starts,
                                                 "until": a.until, "decide": a.decide, "wall_s": wall, "queued_s": queued,
                                                 "slots": n, "busy_s": busy, "table": total,
                                                 "score": {str(k): v for k, v in score.items()}, "games": rows},
                                                indent=1))
    return 0


# ---- fights: the engine's recorded fights played in the coarse world ---------------------------------------------

def fights(a):
    """every winner-graded calibration reference whose scenario file is there, its two groups placed as the scenario
    places them, each unit ordered to attack its scenario target, no brain; --seeds games each. Against the engine's
    runs: the winner (A's share of wins) and the margin, metrics.py's HV(t_e)/HV(0) of A less B's, with value =
    metal + energy / R from the reference's own values."""
    sys.path.insert(0, str(TASIM))
    import calibref
    import native
    refs = Path(a.refs) if a.refs else calibref.refs_dir()
    driver = host()
    out = Path(a.out) if a.out else data_dir() / "runs" / f"fights-{os.getpid()}"
    out.mkdir(parents=True, exist_ok=True)
    todo, skipped = [], []
    for d in sorted(p for p in refs.iterdir() if p.is_dir()):
        files = sorted(d.glob("*.json"), key=lambda f: f.stat().st_mtime)
        if not files:
            continue
        ref = json.loads(files[-1].read_text())
        scn = ref.get("scenario") or {}
        if "winner" not in (scn.get("calib") or {}).get("metrics", []):
            continue
        if a.kinds and not any(d.name.startswith(k) for k in a.kinds.split(",")):
            continue
        f = Path(scn.get("file", ""))
        runs = [r for r in ref.get("runs", []) if r.get("start_check") == "ok" and isinstance(r.get("metrics"), dict)
                and "winner" in r["metrics"]]
        if not f.exists() or not runs:
            skipped.append((d.name, "no scenario file or no usable run"))
            continue
        todo.append((d.name, f, ref, runs))
    root, prof = native.profile_file(a.gamedir)
    try:
        maps = {}
        for name, f, ref, runs in list(todo):
            m = (ref.get("setup") or {}).get("map")
            if m not in maps:
                try:
                    maps[m] = cached_map(root, prof, m, _vfs_opener(root))[0]
                except Exception as e:
                    maps[m] = None
                    print(f"coarse: map {m} does not load: {e}", file=sys.stderr)
            if not maps[m]:
                todo.remove((name, f, ref, runs))
                skipped.append((name, f"map {m} does not load"))

        def one(job):
            name, f, ref, runs, seed = job
            doc = json.loads(f.read_text())
            ids = [u["id"] for u in doc["units"]]
            spec = out / f"{name}.fight"
            lines = []
            for u in doc["units"]:
                tgt = next((o.get("target") for o in u.get("orders", []) if o.get("cmd") == "attack"), None)
                lines.append(f"unit {u['owner']} {u['type']} {u['pos'][0]} {u['pos'][1]} "
                             f"{ids.index(tgt) if tgt in ids else -1}")
            spec.write_text("\n".join(lines) + "\n")
            limit = int(doc.get("calib", {}).get("limit") or ref["scenario"]["calib"].get("limit") or 5400)
            with game() as argv:
                r = subprocess.run(argv([str(driver), "--profile", str(prof), "--map", str(maps[ref["setup"]["map"]]),
                                         "--fight", str(spec), "--until", str(limit), "--seed", str(seed)]),
                                   capture_output=True, text=True)
            if r.returncode != 0:
                return job, None, (r.stderr.strip().splitlines() or ["?"])[-1]
            return job, json.loads(r.stdout), None

        jobs = [(n_, f, ref, runs, seed) for n_, f, ref, runs in todo for seed in range(a.seeds)]
        t0 = time.monotonic()
        results, n, busy = _pool(a.jobs, f"coarse fights, {len(jobs)} games", one, jobs, a.min_jobs)
        wall = time.monotonic() - t0
    finally:
        prof.unlink()
    by = {}
    for (name, f, ref, runs, seed), run, err in results:
        if run is None:
            skipped.append((name, err))
            continue
        vals = ref.get("values") or {}
        R = vals.get("R") or 60.0
        types = vals.get("types") or {}

        def value(t):
            row = types.get(t.upper())
            return row["metal"] + row["energy"] / R if row else 1.0
        doc = json.loads(f.read_text())
        hv0 = {0: 0.0, 1: 0.0}
        for u in doc["units"]:
            hv0[u["owner"]] = hv0.get(u["owner"], 0.0) + value(u["type"])
        hv = {0: 0.0, 1: 0.0}
        for u in run["fight"]:
            hv[u["owner"]] = hv.get(u["owner"], 0.0) + value(u["type"]) * u["frac"]
        ra, rb = hv[0] / hv0[0], hv[1] / hv0[1]
        win = "A" if ra > rb else "B" if rb > ra else "draw"
        by.setdefault(name, {"ref": ref, "runs": runs, "sim": []})["sim"].append(
            {"seed": run["game"]["seed"], "winner": win, "margin": ra - rb, "survivors": ra if win == "A" else rb,
             "end": run["game"]["end"], "shots": sum(z["shots"] for z in run["game"]["seats"].values()),
             "hits": sum(z["hits"] for z in run["game"]["seats"].values())})
    table, agree, n_judged, merr, serr, nserr = [], 0, 0, [], [], 0
    for name, x in sorted(by.items()):
        runs = x["runs"]
        W = sum(1.0 if r["metrics"]["winner"] == "A" else 0.5 if r["metrics"]["winner"] == "draw" else 0.0
                for r in runs) / len(runs)
        ms = [r["metrics"]["margin"] for r in runs if isinstance(r["metrics"].get("margin"), (int, float))]
        M = sum(ms) / len(ms) if ms else None
        sv = [r["metrics"]["survivors"] for r in runs if isinstance(r["metrics"].get("survivors"), (int, float))]
        Sv = sum(sv) / len(sv) if sv else None
        sim = x["sim"]
        Ws = sum(1.0 if s_["winner"] == "A" else 0.5 if s_["winner"] == "draw" else 0.0 for s_ in sim) / len(sim)
        Ms = sum(s_["margin"] for s_ in sim) / len(sim)
        Ss = sum(s_["survivors"] for s_ in sim) / len(sim)
        ok = None
        if W != 0.5 and Ws != 0.5:
            ok = (W > 0.5) == (Ws > 0.5)
            n_judged += 1
            agree += ok
        if M is not None:
            merr.append(abs(Ms - M))
        if ok and Sv is not None:
            serr.append(abs(Ss - Sv))
        table.append({"id": name, "W": W, "W_sim": Ws, "M": M, "M_sim": Ms, "S": Sv, "S_sim": Ss, "agree": ok,
                      "sim": sim})
        print(f"{name:52s} W {W:.2f}/{Ws:.2f}  M {M if M is None else round(M, 2)}/{Ms:.2f}  "
              f"S {Sv if Sv is None else round(Sv, 2)}/{Ss:.2f}  {'' if ok is None else 'agree' if ok else 'DISAGREE'}")
    kinds = {}
    for t in table:
        k = t["id"].split("-", 1)[0]
        kk = kinds.setdefault(k, [0, 0, []])
        if t["agree"] is not None:
            kk[0] += t["agree"]
            kk[1] += 1
        if t["M"] is not None:
            kk[2].append(abs(t["M_sim"] - t["M"]))
    for k, (ag, nj, me) in sorted(kinds.items()):
        print(f"  {k:10s} winner agrees {ag}/{nj}  margin |error| mean {sum(me) / len(me) if me else float('nan'):.3f}")
    print(f"fights: {len(table)} played x {a.seeds} seeds, winner agrees {agree}/{n_judged} "
          f"({100.0 * agree / max(1, n_judged):.0f} %), margin |error| mean {sum(merr) / max(1, len(merr)):.3f} "
          f"median {sorted(merr)[len(merr) // 2] if merr else float('nan'):.3f}, survivors |error| where the winner "
          f"agrees mean {sum(serr) / max(1, len(serr)):.3f} ({len(serr)}); {len(skipped)} not played; "
          f"{pool_says(n, busy, wall)}, {wall:.1f} s; runs in {out}")
    for nm, why in skipped[:20]:
        print(f"  not played: {nm}: {why}")
    (out / "fights.json").write_text(json.dumps({"seeds": a.seeds, "fights": [{k: v for k, v in t.items()}
                                                                               for t in table], "skipped": skipped},
                                                indent=1))
    return 0


def main(argv):
    p = argparse.ArgumentParser(prog="coarse.py")
    sub = p.add_subparsers(dest="cmd", required=True)
    b = sub.add_parser("build")
    b.add_argument("--brain")
    b.add_argument("--patch")
    pl = sub.add_parser("play")
    pl.add_argument("scenario")
    pl.add_argument("--brain")
    pl.add_argument("--patch")
    pl.add_argument("--seat", type=int)
    pl.add_argument("--until", type=int, default=12000)
    pl.add_argument("--out", required=True)
    pl.add_argument("--name", default="game")
    pl.add_argument("--gamedir")
    pl.add_argument("--decide", help="S,H: end the game once one of its two seats has held S of their live value H ticks")
    pl.add_argument("--decide-observe", action="store_true")
    d = sub.add_parser("duo")
    d.add_argument("--base", required=True)
    d.add_argument("--base-patch")
    d.add_argument("--test", required=True)
    d.add_argument("--test-patch")
    d.add_argument("--games")
    d.add_argument("--from", dest="from_", action="append", type=Path)
    d.add_argument("--until", type=int, default=40000)
    d.add_argument("--jobs", type=int, default=4)
    d.add_argument("--min-jobs", type=int, default=None,
                   help="the fewest run-lock slots to start on (default half of --jobs, at least 8 past 30 jobs)")
    d.add_argument("--out")
    d.add_argument("--json", action="store_true")
    d.add_argument("--gamedir")
    v = sub.add_parser("versus")
    v.add_argument("--a", required=True)
    v.add_argument("--a-patch")
    v.add_argument("--b", required=True)
    v.add_argument("--b-patch")
    v.add_argument("--games")
    v.add_argument("--from", dest="from_", action="append", type=Path)
    v.add_argument("--seeds", type=int, default=1)
    v.add_argument("--seed0", type=int, default=1)
    v.add_argument("--until", type=int, default=90000)
    v.add_argument("--jobs", type=int, default=4)
    v.add_argument("--min-jobs", type=int, default=None,
                   help="the fewest run-lock slots to start on (default half of --jobs, at least 8 past 30 jobs)")
    v.add_argument("--out")
    v.add_argument("--gamedir")
    v.add_argument("--a-income", type=float, default=1.0)
    v.add_argument("--b-income", type=float, default=1.0)
    v.add_argument("--starts", choices=("played", "scenario"), default="played")
    v.add_argument("--logs", action="store_true")
    v.add_argument("--quiet", action="store_true")
    v.add_argument("--decide", default=DECIDE_DEFAULT,
                   help=f"S,H: end a game once one seat has held S of both seats' live value H ticks (default "
                        f"{DECIDE_DEFAULT}; `off` plays every game to its true end)")
    v.add_argument("--in-order", action="store_true", help="submit the games in their listed order, not longest first")
    v.add_argument("--decide-observe", action="store_true",
                   help="play to the true end, recording when each rule of coarse_run's grid would have decided")
    f = sub.add_parser("fights")
    f.add_argument("--refs")
    f.add_argument("--kinds")
    f.add_argument("--seeds", type=int, default=5)
    f.add_argument("--jobs", type=int, default=4)
    f.add_argument("--min-jobs", type=int, default=None,
                   help="the fewest run-lock slots to start on (default half of --jobs, at least 8 past 30 jobs)")
    f.add_argument("--out")
    f.add_argument("--gamedir")
    a = p.parse_args(argv)
    if a.cmd == "versus":
        return versus(a)
    if a.cmd == "fights":
        return fights(a)
    if a.cmd == "build":
        try:
            print(build(a.brain, a.patch))
        except Refused as e:
            print(f"coarse: refused: {e}", file=sys.stderr)
            return 2
        return 0
    return play(a) if a.cmd == "play" else duo(a)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
