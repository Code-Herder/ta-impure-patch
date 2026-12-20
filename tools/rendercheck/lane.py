"""One game of the render check: a mod on one renderer, held in lockstep, photographed sheet by sheet."""
import json
import re
import shutil
import subprocess
import threading
import time
from pathlib import Path

import ground
import roster
import sheets
import tacompat
from formation_regression import tacli
from resource_regression import Check, tacli_api

UNIT_STRIDE = 0x118
PEEKS = 100                     # places read at once
SHEET_S = 1 / 26                # a held tick's wall time, at gamespeed 10 (measured 2026-12-11: 150 in 5.7 s)

_API, _API_LOCK = None, threading.Lock()


def api():
    """tacli as a module, loaded once: a picture asks it about five things, and a process each would
    start Python each time (0.17 s, measured 2026-12-11)."""
    global _API
    with _API_LOCK:
        if _API is None:
            _API = tacli_api()
        return _API


class Game(Check):
    def __init__(self, name):
        super().__init__(name, set())
        self.hold()

    aim = (832, 508)            # the camera's middle from its corner, until a move says otherwise

    def call(self, command, *args):
        """`peek` in this process, as `tacli peek` does it (tacli's _peek); every other verb as tacli's."""
        if command != "peek":
            return super().call(command, *args)
        specs = [a for a in args if a != "--json"]
        try:
            rows = api()._peek(self.instance, specs, 10.0)
        except SystemExit:
            raise AssertionError(f"peek {' '.join(specs)}: tacli refused (its stderr says why)") from None
        assert len(rows) == len(specs), f"peek answered {len(rows)} of {len(specs)} specs"
        return {"name": self.name, "peeks": rows}

    def apply(self, doc, path):
        """The scenario on the held level, kept at `path`; what the engine made of it, as `tacli scenario
        apply --json` answers, validated against the instance's cached catalogue when it has one, as that
        verb validates (tacli's cmd_scenario_apply)."""
        path.write_text(json.dumps(doc))
        try:
            catalogue = self.name if api()._cat_load(self.instance) else None
            exp = api()._scn_compile(str(path), None, catalogue)
            return api()._scn_apply_run(self.instance, exp, 180.0, catalogue)
        except SystemExit:
            raise AssertionError(f"scenario apply {path.name}: tacli refused (its stderr says why)") from None

    def look(self, x, y, path):
        """The camera's corner at (x, y), by a scenario that does nothing else (the camera's hold,
        tagpu_eye.txt, is read by Impure's renderer alone), and on the window: the camera and the
        engine's flip count are read at one flip F, every frame drawn after it is drawn from that
        camera, and the renderer counts a flip as shown only once its picture has been handed to the
        X server (tagpu_shown.h), so a picture taken once F + 1 is shown is of this camera. The
        server's own processing of that hand-over is the one step ordered by timing (tagpu_shown.h)."""
        for _ in range(2):
            self.apply(sheets.look(x + self.aim[0], y + self.aim[1]), path)
            *at, flip = (int(v.split()[0]) for v in
                         self.snapshot("*0x511DE8+0x1431f", "*0x511DE8+0x14323", "@flips"))
            if at == [x, y]:
                self.until(lambda: self.values("@shown")[0] > flip or None,
                           f"the window did not show a flip after {flip}")
                return
            self.aim = (self.aim[0] + x - at[0], self.aim[1] + y - at[1])
        raise AssertionError(f"the camera is at {at}, not at {(x, y)}")

    def places(self, slots):
        """{engine index: (x, height, z) in 16.16, with the unit's state word}"""
        out = {}
        for k in range(0, len(slots), PEEKS):
            some = slots[k:k + PEEKS]
            got = self.snapshot(*(f"0x{self.base + i * UNIT_STRIDE + off:x}:{n}" for i in some
                                  for off, n in ((0x6A, "xc"), (0x110, "4"))))
            for i, at, state in zip(some, got[::2], got[1::2]):
                out[i] = (at, state.split()[0])
        return out

    window = None

    def picture(self, path):
        if self.window is None:
            me = next(i for i in json.loads(tacli("ls", "--json")) if i["name"] == self.name)
            self.window = (me["display"], str(me["window"][0]))
        r = subprocess.run(["import", "-display", self.window[0], "-window", self.window[1], str(path)],
                           capture_output=True, text=True, timeout=60)
        assert r.returncode == 0, f"import: {r.stderr.strip()}"


def prepare(mod, renderer, dll, display, part, shadows):
    inst = tacompat.prepare_wine(roster.setup_of(mod), dll, display, ("-rg" if renderer == "gdi" else "-ri") + str(part))
    lease = tacompat.as_test_instance(inst)
    gamedir = Path(inst["gamedir"])
    ground.install(gamedir)
    (gamedir / "tagpu_hold.on").write_text("")
    (gamedir / "tagpu_seeds.on").write_text("")
    (gamedir / "tagpu_zoom.txt").write_text("1.0")
    # Classic is the art the engine draws
    (gamedir / "tagpu_classicpp.off").write_text("")
    if renderer.startswith("gdi"):
        (gamedir / "tagpu_gdi.on").write_text("")
    # Impure's own rings round what is selected and its build time over a unit under construction, which the
    # engine has not; and the engine's Shading option off in both lanes, so a structure's faces are compared
    # unshaded: the engine remaps a lit face's colour through PALETTE.SHD and ours scales it, which differs on
    # the rows a face turned from the light wraps to (renderers.md, the Units row). The ground shadows stay on.
    # And no antialiasing on either side, one sample a pixel: the engine's own (`antialias`) halves a 2x bake
    # through its 8-bit blend table from a background of palette 1, which fringes every texel beside a hole in
    # red, and Impure's (`ss`) blends in 32 bits with the ground beneath (render-check.md, What is compared).
    # The ground shadows are the engine's option too, off in the games of sheets.SHADOWLESS.
    with (gamedir / "impure.cfg").open("a") as f:
        f.write("\nranges=off\nrangesensor=off\nsensorview=off\nbuildtime=off\nshading=off\nantialias=off\nss=1\n"
                f"shadows={'hard' if shadows else 'off'}\n")
    tacli("registry", inst["name"], "damagebars=1")
    return inst["name"], gamedir, lease


def games(plan, parts):
    """[(tag, plan, shadows, part, parts)]: the games a renderer plays a mod's plan in, `parts` of them for the
    states with the ground shadows and as many as those without have sheets, `parts` at most
    (sheets.SHADOWLESS); each game plays share(plan, part, parts), and `tag` names its files and instance."""
    out = []
    for shadows, tag in ((True, ""), (False, "n")):
        some = {s: v for s, v in plan.items() if (s not in sheets.SHADOWLESS) == shadows}
        n = min(parts, sum(len(v) for v in some.values()))
        out += [(f"{tag}{p}", some, shadows, p, n) for p in range(n)]
    return out


def share(plan, part, parts):
    """The sheets game `part` of `parts` plays, [(state, k, sheet)] in the plan's order. Each sheet goes to the
    game least loaded so far, the dearest first, its cost its pictures at about a second each and its ticks; the
    same for every renderer, so the two games that photograph a sheet play the same sheets before it."""
    todo = [(state, k, placed) for state, some in plan.items() for k, placed in enumerate(some)]
    cost = lambda t: len({p.screen for p in t[2]}) + (sheets.CLEARED + sheets.SETTLE[t[0]]) * SHEET_S
    load, mine = [0.0] * parts, set()
    for i in sorted(range(len(todo)), key=lambda i: (-cost(todo[i]), i)):
        least = min(range(parts), key=lambda q: (load[q], q))
        load[least] += cost(todo[i])
        if least == part:
            mine.add(i)
    return [t for i, t in enumerate(todo) if i in mine]


def play(mod, renderer, dll, plan, first, out, say, part=0, parts=1, shadows=True, tag=None):
    """Plays game `part` of `parts` of `plan` ({state: [sheet]}), started with one unit of type `first` and the
    ground shadows on or off: its share's pictures, and sheets-<tag>.json, under out/<mod>/<renderer>. `tag`
    names the game's files and instance, `part` by default."""
    where = out / mod / renderer
    where.mkdir(parents=True, exist_ok=True)
    mine = share(plan, part, parts)
    part = tag if tag is not None else part
    who = f"{mod} {renderer} game {part}"
    xv = tacompat.start_xvfb(screen="1920x1200x24")
    name = lease = None
    try:
        name, gamedir, lease = prepare(mod, renderer, dll, xv.tacompat_display, part, shadows)
        base = {"format": "ta-scenario/1", "seed": 1, "setup": sheets.SETUP,
                "units": [{"type": first, "owner": 0, "pos": list(ground.STARTS[0])}]}
        (where / f"base-{part}.json").write_text(json.dumps(base))
        t0 = time.monotonic()
        tacli("scenario", "load", name, where / f"base-{part}.json", "--defaults", "--keep-dll", timeout=900)
        say(f"{who}: up in {time.monotonic() - t0:.0f} s, {len(mine)} sheets")
        # the Shading, Anti-alias and shadow bits as the store pushed them, and the supersampling the store read:
        # a setup whose store does not own the engine's options would compare shaded, antialiased or wrongly
        # shadowed lanes without a word
        pushed = re.findall(r"engine options from the store: .*?optword=0x([0-9A-Fa-f]{4})",
                            tacli("log", name, "-g", "engine options from the store"))
        assert pushed and not int(pushed[-1], 16) & 0x22, \
            f"{who}: the engine's Shading or Anti-alias option is not off (pushed: {pushed or 'nothing'})"
        assert int(pushed[-1], 16) & 0x1C == (0x1C if shadows else 0), \
            f"{who}: the engine's shadow bits are not {'on' if shadows else 'off'} (pushed: {pushed[-1]})"
        read = re.findall(r"settings: impure\.cfg: .*? ss=(\d+) ", tacli("log", name, "-g", "settings: impure.cfg"))
        assert read and read[-1] == "1", f"{who}: Impure's supersampling is not 1 (read: {read or 'nothing'})"
        game = Game(name)
        game.keys("pmove:1910,1070")
        record = []
        for state, k, placed in mine:
            record.append(sheet(game, state, k, placed, where, part))
            say(f"{who}: {state} {k + 1}/{len(plan[state])}: {len(placed)} subjects, "
                f"{len(record[-1]['screens'])} pictures")
        (where / f"sheets-{part}.json").write_text(json.dumps(record))
        refused = game.call("log", "--grep", "posebake: (REFUSED|.*ANOMALY)", "--tail", 50)
        (where / f"refused-{part}.txt").write_text(refused if "posebake" in refused else "")
    finally:
        if name:
            subprocess.run(["python3", str(tacompat.TACLI), "stop", name], capture_output=True, timeout=300)
            # a game that never started has no log, and the error that stopped it is the one to report
            if (gamedir / "log").is_dir():
                shutil.copytree(gamedir / "log", where / f"log-{part}", dirs_exist_ok=True)
            if (gamedir / "ErrorLog.txt").exists():
                shutil.copy(gamedir / "ErrorLog.txt", where / f"ErrorLog-{part}.txt")
            tacli("rm", name, "--force")
        if lease:
            lease.close()
        tacompat.stop_xvfb(xv)


def sheet(game, state, k, placed, where, part):
    path = where / f"{state}-{k}.json"
    game.apply(sheets.EMPTY, where / f"empty-{part}.json")
    game.advance(sheets.CLEARED)
    res = game.apply(sheets.scenario(placed), path)
    game.advance(sheets.SETTLE[state])
    if state == "hurt":
        game.keys("ctrl+a")
    made = {h: r for kind in ("units", "features") for h, r in (res.get(kind) or {}).items()}
    slots = {h: r["engine_index"] for h, r in made.items() if h[0] == "u" and r.get("engine_index")}
    at = game.places(sorted(slots.values()))
    shots = {}
    for screen in sorted({p.screen for p in placed}):
        game.look(*sheets.eye(*screen), where / f"look-{part}.json")
        name = f"{state}-{k}-{'sea' if screen[0] else 'land'}{screen[1]}.png"
        game.picture(where / name)
        shots[name] = [i for i, p in enumerate(placed) if p.screen == screen]
    return {"state": state, "sheet": k, "screens": shots, "errors": res.get("errors") or [],
            "tick": game.tick, "places": {h: at[i] for h, i in slots.items()}, "made": sorted(made)}
