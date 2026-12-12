"""One game of the render check: a mod on one renderer, held in lockstep, photographed sheet by sheet."""
import json
import re
import shutil
import subprocess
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


class Game(Check):
    def __init__(self, name):
        super().__init__(name, set())
        self.hold()

    aim = (832, 508)            # the camera's middle from its corner, until a move says otherwise

    def apply(self, doc, path):
        """The scenario on the held level, kept at `path`; what the engine made of it."""
        path.write_text(json.dumps(doc))
        r = subprocess.run(["python3", str(tacompat.TACLI), "scenario", "apply", self.name, str(path), "--json",
                            "--timeout", "180"], capture_output=True, text=True, timeout=240)
        try:
            return json.loads(r.stdout)
        except ValueError:
            raise AssertionError(f"scenario apply: {(r.stdout + r.stderr).strip()[-400:]}") from None

    def look(self, x, y, path):
        """The camera's corner at (x, y), by a scenario that does nothing else: the camera's hold
        (tagpu_eye.txt) is read by Impure's renderer alone."""
        for _ in range(2):
            self.apply(sheets.look(x + self.aim[0], y + self.aim[1]), path)
            self.settle()
            at = self.values("*0x511DE8+0x1431f", "*0x511DE8+0x14323")
            if at == [x, y]:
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

    def settle(self):
        """Two later frames presented."""
        for _ in range(3):
            self.values(f"0x{self.base:x}")

    def picture(self, path):
        me = next(i for i in json.loads(tacli("ls", "--json")) if i["name"] == self.name)
        r = subprocess.run(["import", "-display", me["display"], "-window", str(me["window"][0]), str(path)],
                           capture_output=True, text=True, timeout=60)
        assert r.returncode == 0, f"import: {r.stderr.strip()}"


def prepare(mod, renderer, dll, display):
    inst = tacompat.prepare_wine(roster.setup_of(mod), dll, display, "-rg" if renderer == "gdi" else "-ri")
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
    with (gamedir / "impure.cfg").open("a") as f:
        f.write("\nranges=off\nrangesensor=off\nsensorview=off\nbuildtime=off\nshading=off\n")
    tacli("registry", inst["name"], "damagebars=1")
    return inst["name"], gamedir, lease


def play(mod, renderer, dll, plan, out, say):
    """Plays `plan` ({state: [sheet]}), the pictures and sheets.json under out/<mod>/<renderer>."""
    where = out / mod / renderer
    where.mkdir(parents=True, exist_ok=True)
    xv = tacompat.start_xvfb(screen="1920x1200x24")
    name = lease = None
    try:
        name, gamedir, lease = prepare(mod, renderer, dll, xv.tacompat_display)
        first = next(p.subject.thing for ss in plan.values() for s in ss for p in s if p.subject.unit is not None)
        base = {"format": "ta-scenario/1", "seed": 1, "setup": sheets.SETUP,
                "units": [{"type": first.name, "owner": 0, "pos": list(ground.STARTS[0])}]}
        (where / "base.json").write_text(json.dumps(base))
        t0 = time.monotonic()
        tacli("scenario", "load", name, where / "base.json", "--defaults", "--keep-dll", timeout=900)
        say(f"{mod} {renderer}: up in {time.monotonic() - t0:.0f} s")
        # the Shading bit as the store pushed it: a setup whose store does not own the engine's options would
        # compare shaded lanes without a word
        pushed = re.findall(r"engine options from the store: .*?optword=0x([0-9A-Fa-f]{4})",
                            tacli("log", name, "-g", "engine options from the store"))
        assert pushed and not int(pushed[-1], 16) & 0x20, \
            f"{mod} {renderer}: the engine's Shading option is not off (pushed: {pushed or 'nothing'})"
        game = Game(name)
        game.keys("pmove:1910,1070")
        record = []
        for state, todo in plan.items():
            for k, placed in enumerate(todo):
                record.append(sheet(game, state, k, placed, where))
                say(f"{mod} {renderer}: {state} {k + 1}/{len(todo)}: {len(placed)} subjects, "
                    f"{len(record[-1]['screens'])} pictures")
        (where / "sheets.json").write_text(json.dumps(record))
        refused = game.call("log", "--grep", "posebake: (REFUSED|.*ANOMALY)", "--tail", 50)
        (where / "refused.txt").write_text(refused if "posebake" in refused else "")
    finally:
        if name:
            subprocess.run(["python3", str(tacompat.TACLI), "stop", name], capture_output=True, timeout=300)
            shutil.copytree(gamedir / "log", where / "log", dirs_exist_ok=True)
            if (gamedir / "ErrorLog.txt").exists():
                shutil.copy(gamedir / "ErrorLog.txt", where)
            tacli("rm", name, "--force")
        if lease:
            lease.close()
        tacompat.stop_xvfb(xv)


def sheet(game, state, k, placed, where):
    path = where / f"{state}-{k}.json"
    game.apply(sheets.EMPTY, where / "empty.json")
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
        game.look(*sheets.eye(*screen), where / "look.json")
        name = f"{state}-{k}-{'sea' if screen[0] else 'land'}{screen[1]}.png"
        game.picture(where / name)
        shots[name] = [i for i, p in enumerate(placed) if p.screen == screen]
    return {"state": state, "sheet": k, "screens": shots, "errors": res.get("errors") or [],
            "tick": game.tick, "places": {h: at[i] for h, i in slots.items()}, "made": sorted(made)}
