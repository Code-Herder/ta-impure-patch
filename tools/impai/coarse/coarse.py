#!/usr/bin/env python3
"""coarse.py -- ImpAI on the coarse world: build tools/impai/coarse/coarse_run against a brain, play one seat of a bar
game's scenario on it, or play two brains on the same games and print their economy figures side by side.

    tools/impai/coarse/coarse.py build [--brain BRAIN] [--patch FILE]
    tools/impai/coarse/coarse.py play SCENARIO.json [--brain BRAIN] [--patch FILE] [--seat S] [--until T] [--out DIR]
                                 [--gamedir DIR]
    tools/impai/coarse/coarse.py duo --base BRAIN [--base-patch FILE] --test BRAIN [--test-patch FILE]
                                 [--games ID,ID,...] [--from DIR]... [--until T] [--jobs N] [--out DIR] [--json]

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
both brains and their difference. The games run on --jobs processes at once, held to slots of the run lock
(tools/runlock.py, OFFLINE WORK) when they are more than HANDFUL. --out keeps each run's JSON and log and
duo.json, every figure of every game.

The build is native gcc, the brain's sources with the Makefile's rounding rule (no contraction), ours with
-Wall -Wextra -Werror, the file modules as tools/tasim/native.py builds them. The executable ends in `.exe` so the
tree's ignore rule covers it.
"""

import argparse
import concurrent.futures
import difflib
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile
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
OURS = [HERE / "coarse_run.c", HERE / "coarse_world.c"]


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


def _compile(root, exe):
    """coarse_run built from the sources under `root` (a folder laid out as tagpu/ddraw: src/, inc/) into `exe`"""
    inc = ["-Iinc", "-Isrc", f"-I{TASIM}", f"-I{HERE}"]
    strict = ["-std=c99", "-D_DEFAULT_SOURCE", "-Wall", "-Wextra", "-Werror", "-O2", *inc]
    with tempfile.TemporaryDirectory() as tmp:
        objs = []

        def cc(flags, src):
            o = Path(tmp) / (Path(src).stem + ".o")
            r = subprocess.run(["gcc", *flags, "-c", "-o", str(o), str(src)], cwd=root, capture_output=True, text=True)
            if r.returncode != 0:
                raise subprocess.CalledProcessError(r.returncode, f"gcc {src}", r.stdout, r.stderr)
            objs.append(str(o))

        cc(["-std=c99", "-O2", "-Iinc", "-Isrc"], "src/lodepng.c")
        for s in FILES:
            cc(FILE_FLAGS, f"src/{s}.c")
        for s in BRAIN:
            cc([*strict, "-ffp-contract=off"], f"src/{s}.c")
        for s in CORE:
            cc(strict, f"src/{s}.c")
        cc(strict, TASIM / "tasim_load.c")
        for s in OURS:
            cc(strict, s)
        subprocess.run(["gcc", "-o", str(exe), *objs, "-lm"], cwd=root, check=True)


def _world_sources():
    """the sources every build takes from the working tree, whatever the brain"""
    srcs = [DDRAW / "src" / f"{s}.c" for s in CORE + FILES if not is_brain(s)] + OURS + [
        HERE / "coarse_world.h", TASIM / "tasim_run.c", TASIM / "tasim_load.c"]
    return srcs + [f for f in (DDRAW / "src").glob("*.h") if not is_brain(f.name)]


def _fresh(exe, srcs):
    return exe.exists() and all(exe.stat().st_mtime >= s.stat().st_mtime for s in srcs)


def build(brain=None, patch=None):
    """the coarse_run executable for a brain (brain_files' `spec`, `patch`): the tree's own in this folder, any other
    in its folder under data_dir()/brains. Refused when the brain's files cannot be had or the lean world does not
    compile against them."""
    if brain in (None, "tree") and not patch:
        srcs = _world_sources() + [f for f in (DDRAW / "src").iterdir() if is_brain(f.name)]
        if not _fresh(EXE, srcs):
            print(f"coarse: building {EXE.name}", file=sys.stderr, flush=True)
            _compile(DDRAW, EXE)
        return EXE
    label, files = brain_files(brain, patch)
    missing = [f"{s}.c" for s in BRAIN + CORE if is_brain(s) and f"{s}.c" not in files]
    if missing:
        raise Refused(f"{label}: no {', '.join(missing)}")
    key = hashlib.sha256(b"".join(n.encode() + b"\0" + files[n] + b"\0" for n in sorted(files))).hexdigest()[:16]
    root = data_dir() / "brains" / key
    exe = root / "coarse_run.exe"
    if _fresh(exe, _world_sources()):
        return exe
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
        _compile(root, exe)
    except subprocess.CalledProcessError as e:
        errs = [x for x in (e.stderr or "").splitlines() if "error" in x][:6]
        raise Refused(f"the lean world cannot serve {label}: "
                      + ("; ".join(diffs) if diffs else "its headers equal the tree's")
                      + f"; {e.cmd} says: " + " / ".join(errs)) from None
    return exe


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
    return data_dir() / "cache"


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


def _vfs_opener(root):
    sys.path.insert(0, str(TREE / "tools" / "wiki"))
    import tavfs
    return lambda: tavfs.Vfs(root) if hasattr(tavfs, "Vfs") else tavfs.open_vfs(root)


def game_args(exe, root, prof, scenario, until, log, seat=None):
    """coarse_run's command line for one seat of a scenario (play's reading of it, above)"""
    scen = json.loads(Path(scenario).read_text())
    setup = scen["setup"]
    if seat is None:
        seat = next(p["slot"] for p in setup["players"] if p.get("controller") == "impai")
    me = next(u for u in scen["units"] if u["owner"] == seat)
    them = [u for u in scen["units"] if u["owner"] != seat]
    store = next((p.get("storage") for p in setup["players"] if p["slot"] == seat), None) or {}
    mapfile, starts, wind, tide = cached_map(root, prof, setup["map"], _vfs_opener(root))
    args = [str(exe), "--profile", str(prof), "--map", str(mapfile), "--seat", str(seat),
            "--unit", me["type"], str(me["pos"][0]), str(me["pos"][1]), "--until", str(until),
            "--wind", f"{wind:.6f}", "--tide", f"{tide:.6f}",
            "--storage", str(store.get("metal", 1000)), str(store.get("energy", 1000)), "--log", str(log)]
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
    return args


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
        r = subprocess.run(game_args(exe, root, prof, a.scenario, a.until, out / f"{a.name}.log", a.seat),
                           capture_output=True, text=True)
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
HANDFUL = 4                 # more processes at once than this take slots of the run lock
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
            r = subprocess.run(game_args(exes[side], root, prof, found[g], a.until, log), capture_output=True,
                               text=True)
            if r.returncode != 0:
                return job, None, r.stderr.strip().splitlines()[-1:] or [f"exit {r.returncode}"]
            (out / f"{g}.{side}.json").write_text(r.stdout)
            return job, json.loads(r.stdout), None

        n = max(1, min(a.jobs, len(jobs)))
        results = {}
        if n > HANDFUL:
            sys.path.insert(0, str(TREE / "tools"))
            import runlock
            with runlock.offline(TREE, f"coarse duo, {len(jobs)} runs", n) as phase:
                n = phase.n
                with concurrent.futures.ThreadPoolExecutor(n) as pool:
                    for job, run, err in pool.map(one, jobs):
                        results[job] = (run, err)
        else:
            with concurrent.futures.ThreadPoolExecutor(n) as pool:
                for job, run, err in pool.map(one, jobs):
                    results[job] = (run, err)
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
    print(f"duo: {len(table)} games, {len(jobs)} runs on {n} processes, {wall:.1f} s; base {a.base}"
          + (f" + {a.base_patch}" if a.base_patch else "") + f", test {a.test}"
          + (f" + {a.test_patch}" if a.test_patch else "") + f"; until {a.until}; runs in {out}")
    (out / "duo.json").write_text(json.dumps({"base": a.base, "base_patch": a.base_patch, "test": a.test,
                                              "test_patch": a.test_patch, "until": a.until, "wall_s": wall,
                                              "games": table, "skipped": skipped}, indent=1))
    if a.json:
        print(json.dumps(table))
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
    d = sub.add_parser("duo")
    d.add_argument("--base", required=True)
    d.add_argument("--base-patch")
    d.add_argument("--test", required=True)
    d.add_argument("--test-patch")
    d.add_argument("--games")
    d.add_argument("--from", dest="from_", action="append", type=Path)
    d.add_argument("--until", type=int, default=40000)
    d.add_argument("--jobs", type=int, default=4)
    d.add_argument("--out")
    d.add_argument("--json", action="store_true")
    d.add_argument("--gamedir")
    a = p.parse_args(argv)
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
