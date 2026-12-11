#!/usr/bin/env python3
"""Units inside a transport are not drawn, and the transport is: every transport of Total
Annihilation: Escalation against the engine's own picture. And the mod's largest models are drawn.

    transport_regression.py <instance> [--dll FILE] [--shots DIR]

Plays scenarios/transport-escalation.json twice with the world held (tagpu_hold.on), on the
instance's tacli display: once on the engine's renderer (tagpu_gdi.on), which is the ground truth,
and once on Impure's, in Classic (classicpp.off), the art the engine draws. Every read is made at
the same two ticks of each:
  (l) LOADED, at tick LOAD_T, the transports on hold fire (the mod's load toggle): each carries
      something, and everything it carries is in its hold (unit +0x86 the transport, +0x110 bit
      0x20000);
  (u) UNLOADED, UNLOAD_T ticks after the fire-order button moved them all to return fire: nothing
      is carried.
At the middle of each transport, where what it carries would show, the pictures are compared: the
part of the HULL box whose colour has none within FAR, a pixel either way, on the other picture.
  - (u) is at most BODY: the transport's own model is drawn, and nothing over it.
  - (l) is at most HOLD more than (u): carrying changes nothing.
MEASURED 2026-12-11: (u) 0 to 10 %, (l) at most 1.3 points more; a build that draws the held units
13 to 30 points more, and one that leaves out a lifter's body 45 % and up at (u).

Then scenarios/escalation-large-models.json on Impure's renderer: (m) the unit pass's heartbeat
poses every unit it gathers, and no model is refused by the bake.

`--dll` plays Impure's half on another build (a build before the change, to see it fail); `--shots`
keeps the pictures and a comparison of every transport, the engine's beside Impure's and their
difference. The instance must be stopped, and is best one made for this: it is given the mod if it
has none (tools/modpack/modpack.py install), a large-address copy of the exe, and keeps the build
played last. Its levers and its active mod are put back.
"""
import argparse
import json
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

from resource_regression import CHECK_FAILURES, TREE, Check, cap_failure, hold_instance, tacli_api
from formation_regression import tacli

SCENARIO = TREE / "scenarios/transport-escalation.json"
UNITS = json.loads(SCENARIO.read_text())["units"]
CARGO = {"ARMPW", "ARMSH"}
MODELS = TREE / "scenarios/escalation-large-models.json"
LARGE = {u["type"] for u in json.loads(MODELS.read_text())["units"] if u["owner"] == 0}
# each transport's type, and half the edge of its picture in --shots, pixels
TRANSPORTS = {u["type"]: 64 for u in UNITS if u["owner"] == 0 and u["type"] not in CARGO}
TRANSPORTS.update(ARMATLAS=40, CORVALK=40, ARMLIFT=100, CORLIFT=120)
IDS = {u["type"]: u["id"] for u in UNITS}
UNIT_STRIDE = 0x118
HELD = 0x20000                  # +0x110: in the carrier's hold
LOAD_T, UNLOAD_T = 450, 450     # ticks
HULL = 16                       # half the edge of the box compared, pixels
FAR = 60                        # of 255, in the channel that differs most
BODY, HOLD = 0.20, 0.05         # parts of the box


class Transports(Check):
    def __init__(self, name):
        super().__init__(name, set(TRANSPORTS) | CARGO)
        roster = [u for u in self.call("roster", "--json")["units"] if u["owner"] == 0]
        self.type = {u["engine_index"]: u["type"].upper() for u in roster}
        self.hold()

    def carried(self):
        """{a carried unit's index: (its carrier's type, whether it is in the hold)}"""
        cargo = [i for i, t in self.type.items() if t in CARGO]
        at = lambda i, off: f"0x{self.base + i * UNIT_STRIDE + off:x}"
        got = self.snapshot(*(at(i, off) for i in cargo for off in (0x86, 0x110)))
        got = [int(v.split()[0]) for v in got]
        return {i: (self.type[(up - self.base) // UNIT_STRIDE], bool(state & HELD))
                for i, up, state in zip(cargo, got[::2], got[1::2]) if up}

    def picture(self, path):
        """The window, the pointer out of the way and the frames of two later flips presented."""
        self.keys("pmove:1900,1060")
        for _ in range(4):
            self.values(f"0x{self.base:x}")
        me = next(i for i in json.loads(tacli("ls", "--json")) if i["name"] == self.name)
        r = subprocess.run(["import", "-display", me["display"], "-window", str(me["window"][0]), str(path)],
                           capture_output=True, text=True, timeout=60)
        assert r.returncode == 0, f"import: {r.stderr.strip()}"

    def anchors(self):
        """{each transport's type: its anchor on the window}"""
        return {t: self.screen(t) for t in TRANSPORTS}

    def play(self, out, what):
        """The two states' pictures and anchors."""
        self.advance(LOAD_T)
        got = self.carried()
        print(f"transport: {what}: at tick {self.tick}, carried: " + ", ".join(
            f"{IDS[t]} {sum(1 for c, _ in got.values() if c == t)}" for t in TRANSPORTS))
        empty = [t for t in TRANSPORTS if t not in [c for c, _ in got.values()]]
        assert not empty, f"{what}: nothing was loaded by {empty}"
        shown = [c for c, held in got.values() if not held]
        assert not shown, f"{what}: cargo outside the hold of {shown}"
        self.picture(out / f"{what}-loaded.png")
        loaded = self.anchors()
        self.keys("ctrl+a")
        self.call("ui", "click", "ARMFIREORD")
        self.keys("esc")
        self.advance(UNLOAD_T)
        left = sorted({c for c, _ in self.carried().values()})
        assert not left, f"{what}: still carrying at tick {self.tick}: {left}"
        self.picture(out / f"{what}-unloaded.png")
        return {"loaded": loaded, "unloaded": self.anchors()}


def active_mod(gamedir, line):
    """impure.cfg's `mod=` line made `line` (None: no mod); answers the one it had."""
    cfg = gamedir / "impure.cfg"
    lines = cfg.read_text().splitlines() if cfg.exists() else []
    had = next((ln for ln in lines if ln.startswith("mod=")), None)
    if had != line:
        lines = ([line] if line else []) + [ln for ln in lines if not ln.startswith("mod=")]
        cfg.write_text("\n".join(lines) + "\n")
    return had


def give_mod(gamedir):
    """Escalation in the instance, as the mod manager installs and activates it."""
    if not (gamedir / "mods/escalation/escalation.hpi").exists():
        subprocess.run([sys.executable, str(TREE / "tools/modpack/modpack.py"), "install", "escalation",
                        str(gamedir), "--link"], check=True, capture_output=True, timeout=600)
    # the mod needs more than 2 GB of address space: the large-address bit, on a copy of the exe
    # (a link's target is the player's own)
    exe = gamedir / "TotalA.exe"
    d = bytearray(exe.read_bytes())
    at = struct.unpack_from("<I", d, 0x3C)[0] + 22
    flags = struct.unpack_from("<H", d, at)[0]
    if not flags & 0x20:
        struct.pack_into("<H", d, at, flags | 0x20)
        exe.unlink()
        exe.write_bytes(d)
        exe.chmod(0o755)


class Models(Check):
    def __init__(self, name):
        super().__init__(name, LARGE)
        self.hold()

    def play(self, out, what):
        """(m)"""
        # the bakes and their pictures fill over frames, so the heartbeat that counts is one after
        seen = [None]

        def drawn():
            self.read()
            got = [re.search(r"native: vulkan lane handed over frame .* units=(\d+) posed=(\d+)", ln) for ln in self.log]
            got = [(int(m[1]), int(m[2])) for m in got if m and int(m[1]) >= len(LARGE)]
            seen[0] = got[-1] if got else None
            return seen[0] and seen[0][0] == seen[0][1]
        try:
            self.until(drawn, "")
        except AssertionError:
            assert seen[0], f"no heartbeat of the unit pass gathers {len(LARGE)} units"
        units, posed = seen[0]
        refused = self.call("log", "--grep", "posebake: (REFUSED|.*ANOMALY)", "--tail", 50, "--json")["lines"]
        print(f"transport: the {len(LARGE)} largest models: {posed} of {units} units drawn")
        return ([f"(m) {posed} of {units} units drawn"] if posed != units else []) + [f"(m) {ln}" for ln in refused]


def played(instance, gamedir, what, out, dll, scenario=SCENARIO, case=Transports):
    (gamedir / "tagpu_gdi.on").unlink(missing_ok=True)
    if what == "gdi":
        (gamedir / "tagpu_gdi.on").write_text("")
    shutil.copy2(dll, gamedir / "ddraw.dll")
    tacli("scenario", "load", instance, scenario, "--defaults", "--keep-dll", timeout=900)
    try:
        c = case(instance)
        try:
            return c.play(out, what)
        finally:
            c.release()
    finally:
        tacli("stop", instance, timeout=300)


def apart(a, b):
    """Where picture `a` has a colour that `b` has none like within a pixel."""
    best = np.full(a.shape[:2], 256)
    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1):
            best = np.minimum(best, np.abs(a - np.roll(b, (dy, dx), (0, 1))).max(axis=2))
    return best > FAR


def compare(out, at):
    """Each transport's hull on the two pictures; the failures."""
    part, bad = {}, []
    for state in ("unloaded", "loaded"):
        a, b = (np.asarray(Image.open(out / f"{w}-{state}.png").convert("RGB")).astype(int) for w in ("gdi", "impure"))
        assert a.shape == b.shape, f"{state}: the pictures are {a.shape} and {b.shape}"
        far = apart(a, b) | apart(b, a)
        for t, r in TRANSPORTS.items():
            x, y = at["gdi"][state][t]
            assert at["impure"][state][t] == (x, y), (
                f"{IDS[t]} ({t}) {state}: at {(x, y)} on the engine's renderer, {at['impure'][state][t]} on Impure's")
            assert HULL <= x < a.shape[1] - HULL and HULL <= y < a.shape[0] - HULL, f"{IDS[t]}: out of view at {(x, y)}"
            part[t, state] = far[y - HULL:y + HULL, x - HULL:x + HULL].mean()
            box = (max(x - r, 0), max(y - r, 0), x + r, y + r)
            tiles = [Image.fromarray(p.astype(np.uint8)).crop(box) for p in (a, b, far[:, :, None].repeat(3, 2) * 255)]
            sheet = Image.new("RGB", (6 * r + 8, 2 * r + 14))
            ImageDraw.Draw(sheet).text((2, 1), f"{IDS[t]} {state}: engine, impure, differ", fill="white")
            for k, tile in enumerate(tiles):
                sheet.paste(tile, (k * (2 * r + 4), 14))
            sheet.save(out / f"{state}-{IDS[t]}.png")
    for t in TRANSPORTS:
        u, more = part[t, "unloaded"], part[t, "loaded"] - part[t, "unloaded"]
        why = [f"{100 * u:.1f} % of its hull differs from the engine's, empty"] if u > BODY else []
        why += [f"{100 * more:.1f} points more of its hull differ when it carries"] if more > HOLD else []
        print(f"transport: {IDS[t]:10s} {t:9s} empty {100 * u:5.1f} %  carrying {100 * more:+5.1f}"
              + ("  <-- FAIL" if why else ""))
        bad += [f"{IDS[t]} ({t}): {w}" for w in why]
    return bad


def run(a, out):
    gamedir = tacli_api().Instance(a.instance).gamedir
    hold_instance(f"transport_regression on {a.instance}", a.instance)
    # before a file of it is written: the build is copied over the DLL a running game has mapped
    me = next(i for i in json.loads(tacli("ls", "--json")) if i["name"] == a.instance)
    assert not me["running"], f"{a.instance} is running: stop it first (tacli stop {a.instance})"
    give_mod(gamedir)
    mod = active_mod(gamedir, "mod=escalation")
    levers = {n: (gamedir / n).read_bytes() if (gamedir / n).exists() else None
              for n in ("tagpu_hold.on", "tagpu_gdi.on", "tagpu_classicpp.off", "tagpu_classicpp.on")}
    try:
        (gamedir / "tagpu_hold.on").write_text("")
        (gamedir / "tagpu_classicpp.off").write_text("")
        (gamedir / "tagpu_classicpp.on").unlink(missing_ok=True)
        built = TREE / "tagpu/ddraw/ddraw.dll"
        bad = played(a.instance, gamedir, "impure", out, a.dll or built, MODELS, Models)
        at = {"gdi": played(a.instance, gamedir, "gdi", out, built),
              "impure": played(a.instance, gamedir, "impure", out, a.dll or built)}
    finally:
        for n, had in levers.items():
            (gamedir / n).unlink(missing_ok=True)
            if had is not None:
                (gamedir / n).write_bytes(had)
        active_mod(gamedir, mod)
    bad += compare(out, at)
    refused = cap_failure(a.instance)
    return bad + ([refused] if refused else [])


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("instance")
    p.add_argument("--dll", type=Path, help="the build Impure's half is played on, in place of this tree's")
    p.add_argument("--shots", type=Path, help="keep the pictures here")
    a = p.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        out = a.shots or Path(tmp)
        out.mkdir(parents=True, exist_ok=True)
        try:
            bad = run(a, out)
        except CHECK_FAILURES as e:
            bad = [str(e)]
    for why in bad:
        print(f"transport regression FAILED: {why}", file=sys.stderr)
    if not bad:
        print(f"transport regression: {len(TRANSPORTS)} transports, loaded and unloaded, as the engine draws them; "
              f"the {len(LARGE)} largest models drawn")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
