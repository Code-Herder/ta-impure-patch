#!/usr/bin/env python3
"""Smart box select (tagpu_smartsel.c): a left box takes the army in it, else its mobile builders,
else its buildings; Shift adds everything in the box, Alt keeps the armed army, Z the types already
selected, Ctrl deselects what is in the box. And the double-click: every unit of the clicked
unit's type on screen, Shift adding them.

    smartsel_regression.py <instance> [--launch]

Plays on scenarios/smartsel-basic.json -- two Peewees and a Seer (army, the Seer unarmed), a
construction kbot, a solar collector and a light laser tower in one row, and a third Peewee pw3
north of the row and out of view -- with the world held
(tagpu_hold.on) and the play defaults. `--launch` holds the run lock (tools/runlock.py), launches
the instance on the scenario and stops it afterwards.

The cases, each a left drag across the named units at zoom 1, the selection read from each unit's
+0x110 bit 4 in one snapshot:
  (a) all six: the army, pw1 pw2 seer, and the panel the group's page;  (b) ck, solar, llt: the
  builder ck, and the panel its build page;  (c) solar, llt: both;
  (d) Alt, all six: the armed army pw1 pw2;  (e) pw1 selected, Shift, all six: all six, pw1 kept
  (stock's Shift toggles it off);  (f) all selected, Ctrl, pw1 pw2 seer: ck solar llt left;
  (g) pw1 selected, Z, all six: pw1 pw2;  (h) the in-game row SMARTSEL 0, all six: all six
  (stock's box), then the row back to 1 and (a) again. pw3 is outside every box.

The double-click, a left double-click at a unit's anchor (the `dblclick` token: press, release,
WM_LBUTTONDBLCLK, release):
  (k) nothing selected, pw1: pw1 pw2, and pw3, of the same type but out of view, left out;
  (k1) ck selected, Shift, pw2: ck pw1 pw2;  (k2) the in-game row SMARTSEL 0, pw1: pw1 pw2 still
  (the double-click has no switch), the row back to 1;  (k3) ck selected, Move armed (`m`), pw1:
  ck alone -- the first press placed the order, so the double-click is stock's.
And the 0x203 alone (the `dblpress` token: WM_LBUTTONDBLCLK and its release), after a click on pw1:
  (k4) a press on the side panel between, which the GUI pump takes: pw1 alone -- the 0x203's first
  press is the panel's, not pw1's;  (k5) nothing between: pw1 pw2.

The preview, each a drag held open across the six while the unit pass's heartbeat
(`native: vulkan lane handed over frame N: ... sel=drawn/selected`) reports the selection rects
it drew, then released:
  (p) nothing selected: three rects held open, the army's, and three selected after the release;
  (p1) all selected, Ctrl, pw1 pw2 seer: three rects held open, ck solar llt's.
"""
import argparse
import json
import re
import struct
import sys

from resource_regression import CHECK_FAILURES, TACLI, TREE, Check, cap_failure, hold_instance, tacli_api
from formation_regression import tacli

SCENARIO = TREE / "scenarios/smartsel-basic.json"
MAIN = "*0x511DE8"
UNIT_STRIDE = 0x118
NEED = {"ARMPW", "ARMSEER", "ARMCK", "ARMSOLAR", "ARMLLT"}
EYE = (1000, 6000)      # every unit of the row in view at 1024x768, zoom 1
HEIGHT = 55             # the plateau's height: a world point's screen row is z - 55 / 2
ROW_Z = 6300
PANEL = (64, 470)       # the side panel's (0,128 128x352) empty foot: the GUI pump takes a press there
ALL = ("pw1", "pw2", "seer", "ck", "solar", "llt")
READ = ALL + ("pw3",)   # every scenario unit: pw3 is in no box and out of view


class SmartSel(Check):
    def __init__(self, name):
        super().__init__(name, NEED)
        self.ids = self.identify()
        self.units = self.ids
        got = self.call("log", "--grep", "route: armed", "--tail", 1, "--json")["lines"]
        assert got and "box 0x49944C" in got[-1], f"the install: {got[-1] if got else 'no line this run'}"
        self.eye(*EYE)

    def identify(self):
        """Each scenario unit's engine index: the owner-0 unit of its type nearest its scenario
        position (the world is held, so none has moved)."""
        units = json.loads(SCENARIO.read_text())["units"]
        roster = [u for u in self.call("roster", "--json")["units"] if u["owner"] == 0]
        ids = {}
        for u in units:
            cands = [r["engine_index"] for r in roster
                     if r["type"].upper() == u["type"] and r["engine_index"] not in ids.values()]
            assert cands, f"no {u['type']} in the roster for {u['id']}"

            def dist(idx, want=u["pos"]):
                b = self.bytes(f"0x{self.base + idx * UNIT_STRIDE + 0x6a:x}:xc")
                x, _, z = struct.unpack("<iii", b)
                return ((x >> 16) - want[0]) ** 2 + ((z >> 16) - want[1]) ** 2
            ids[u["id"]] = min(cands, key=dist)
        return ids

    def screen_at(self, x, z):
        ex, ez = self.values(f"{MAIN}+0x1431f", f"{MAIN}+0x14323")
        return x - ex + 128, z - HEIGHT // 2 - ez + 32

    def selection(self):
        got = self.snapshot(*(f"0x{self.address(u) + 0x110:x}" for u in READ))
        return {u for u, v in zip(READ, got) if int(v.split()[0]) & 0x10}

    def box(self, first, last, mods=(), margin=60):
        """A left drag from `margin` wu west of `first` to `margin` wu east of `last`, 50 wu
        either side of the row (a box, not a click, whatever its width: 100 wu tall), `mods` held
        from before the press to after the release."""
        x0 = json_pos(first)[0] - margin
        x1 = json_pos(last)[0] + margin
        a, b = self.screen_at(x0, ROW_Z - 50), self.screen_at(x1, ROW_Z + 50)
        tokens = [f"down:{m}" for m in mods] + [f"pmove:{a[0]},{a[1]}", "down:lbutton",
                  f"pmove:{(a[0] + b[0]) // 2},{(a[1] + b[1]) // 2}", f"pmove:{b[0]},{b[1]}",
                  "up:lbutton"] + [f"up:{m}" for m in reversed(mods)]
        self.keys(*tokens)

    def double(self, uid, mods=()):
        """A left double-click at the unit's anchor, `mods` held from before the first press to
        after the last release."""
        x, y = self.screen_at(*json_pos(uid))
        self.keys(*[f"down:{m}" for m in mods], f"pmove:{x},{y}", "dblclick",
                  *[f"up:{m}" for m in reversed(mods)])

    def lone_second_press(self, uid, between=()):
        """A click at the unit's anchor, the tokens `between`, then the 0x203 alone at the anchor."""
        x, y = self.screen_at(*json_pos(uid))
        self.keys(f"pmove:{x},{y}", "click", *between, f"pmove:{x},{y}", "dblpress")

    def held_box(self, first, last, mods=()):
        """box() without its release: the drag left open at its far corner, `mods` held."""
        x0 = json_pos(first)[0] - 60
        x1 = json_pos(last)[0] + 60
        a, b = self.screen_at(x0, ROW_Z - 50), self.screen_at(x1, ROW_Z + 50)
        self.keys(*[f"down:{m}" for m in mods], f"pmove:{a[0]},{a[1]}", "down:lbutton",
                  f"pmove:{(a[0] + b[0]) // 2},{(a[1] + b[1]) // 2}", f"pmove:{b[0]},{b[1]}")

    def let_go(self, mods=()):
        self.keys("up:lbutton", *[f"up:{m}" for m in reversed(mods)])

    def heartbeat(self):
        """The unit pass's last heartbeat: (frame, rects drawn, units drawn selected), or None."""
        got = self.call("log", "--grep", "handed over frame", "--tail", 1, "--json")["lines"]
        m = re.search(r"frame (\d+):.* sel=(\d+)/(\d+)", got[-1]) if got else None
        return (int(m[1]), int(m[2]), int(m[3])) if m else None

    def rects(self, case, want):
        """The selection rects of a heartbeat drawn after this call: `want` of them, each a unit
        drawn selected. A heartbeat comes every 300 frames, so the first one past the frame of the
        call's own is a frame drawn after the input that came before it; before the first one
        (frame 300), any heartbeat is."""
        now = self.heartbeat() or (0, 0, 0)
        hb = self.until(lambda: (h := self.heartbeat()) and h[0] > now[0] and h,
                        f"({case}) no heartbeat after frame {now[0]}: is the Vulkan lane drawing?")
        self.once(hb[1] == hb[2] == want, f"({case}) {hb[1]} rects drawn for {hb[2]} units, want {want}")
        print(f"smartsel ({case}): {hb[1]} rects")

    def page(self, case, want):
        """The page router's answer to the box (main+0x37EBE bit 4, 0x41B2E0): the top GUI."""
        self.until(lambda: self.call("ui", "--json")["gui"].upper().startswith(want),
                   f"({case}) the panel is {self.call('ui', '--json')['gui']}, want {want}*")

    def expect(self, case, want):
        got = self.selection()
        self.once(got == set(want), f"({case}) the selection is {sorted(got)}, want {sorted(want)}")
        print(f"smartsel ({case}): {sorted(got)}")


_POS = {}


def json_pos(uid):
    if not _POS:
        _POS.update({u["id"]: u["pos"] for u in json.loads(SCENARIO.read_text())["units"]})
    return _POS[uid]


def run(c):
    c.keys("esc")
    c.box("pw1", "llt")
    c.expect("a", ("pw1", "pw2", "seer"))
    c.page("a", "ARMGEN")
    c.keys("esc")
    c.box("ck", "llt")
    c.expect("b", ("ck",))
    c.page("b", "ARMCK")
    c.keys("esc")
    c.box("solar", "llt")
    c.expect("c", ("solar", "llt"))
    c.keys("esc")
    c.box("pw1", "llt", mods=("alt",))
    c.expect("d", ("pw1", "pw2"))
    c.keys("esc")
    c.box("pw1", "pw1", margin=20)
    c.expect("e0", ("pw1",))
    c.box("pw1", "llt", mods=("shift",))
    c.expect("e", ALL)
    c.box("pw1", "seer", mods=("ctrl",))
    c.expect("f", ("ck", "solar", "llt"))
    c.keys("esc")
    c.box("pw1", "pw1", margin=20)
    c.box("pw1", "llt", mods=("z",))
    c.expect("g", ("pw1", "pw2"))
    c.keys("esc")
    c.menu(SMARTSEL=0)
    c.box("pw1", "llt")
    c.expect("h", ALL)
    c.keys("esc")
    c.menu(SMARTSEL=1)
    c.box("pw1", "llt")
    c.expect("h1", ("pw1", "pw2", "seer"))
    c.keys("esc")
    c.held_box("pw1", "llt")
    c.expect("p-", ())
    c.rects("p", 3)
    c.let_go()
    c.expect("p", ("pw1", "pw2", "seer"))
    c.rects("p+", 3)
    c.box("pw1", "llt", mods=("shift",))
    c.held_box("pw1", "seer", mods=("ctrl",))
    c.expect("p1-", ALL)
    c.rects("p1", 3)
    c.let_go(mods=("ctrl",))
    c.expect("p1", ("ck", "solar", "llt"))
    c.keys("esc")
    c.double("pw1")
    c.expect("k", ("pw1", "pw2"))
    c.keys("esc")
    c.box("ck", "ck", margin=20)
    c.expect("k1-", ("ck",))
    c.double("pw2", mods=("shift",))
    c.expect("k1", ("ck", "pw1", "pw2"))
    c.keys("esc")
    c.menu(SMARTSEL=0)
    c.double("pw1")
    c.expect("k2", ("pw1", "pw2"))
    c.menu(SMARTSEL=1)
    c.keys("esc")
    c.box("ck", "ck", margin=20)
    c.keys("m")
    c.double("pw1")
    c.expect("k3", ("ck",))
    c.keys("esc")
    c.lone_second_press("pw1", between=(f"pmove:{PANEL[0]},{PANEL[1]}", "click"))
    c.expect("k4", ("pw1",))
    c.keys("esc")
    c.lone_second_press("pw1")
    c.expect("k5", ("pw1", "pw2"))
    c.keys("esc")


def take_smartsel_key(gamedir):
    """The instance's store without its `smartselect=` lines, which are returned: the run starts
    from the default, (h) writes the key through the menu, and stop() puts the owner's back."""
    store = gamedir / "impure.cfg"
    if not store.exists():
        return []
    lines = store.read_text().splitlines(keepends=True)
    key = [ln for ln in lines if ln.strip().lower().startswith("smartselect=")]
    store.write_text("".join(ln for ln in lines if ln not in key))
    return key


def launched(instance):
    """The instance on the scenario, held, smart select at its default; the callable that stops it
    and gives back the hold lever, the `.off` lever and the store's key as they were."""
    hold_instance(f"smartsel_regression on {instance}", instance)
    gamedir = tacli_api().Instance(instance).gamedir
    hold, off = gamedir / "tagpu_hold.on", gamedir / "tagpu_smartsel.off"
    had_hold = hold.exists()
    old_off = off.read_bytes() if off.exists() else None
    hold.write_text("")
    off.unlink(missing_ok=True)
    old_key = take_smartsel_key(gamedir)
    tacli("scenario", "load", instance, SCENARIO, "--defaults", timeout=900)

    def stop():
        try:
            tacli("stop", instance, timeout=300)
        finally:
            take_smartsel_key(gamedir)
            if old_key:
                store = gamedir / "impure.cfg"
                text = store.read_text() if store.exists() else ""
                store.write_text(text + ("" if not text or text.endswith("\n") else "\n")
                                 + "".join(old_key))
            if old_off is not None:
                off.write_bytes(old_off)
            if not had_hold:
                hold.unlink(missing_ok=True)
    return stop


def main():
    p = argparse.ArgumentParser(description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("instance")
    p.add_argument("--launch", action="store_true",
                   help="launch the instance on smartsel-basic.json first (run lock)")
    a = p.parse_args()
    stop = None
    try:
        if a.launch:
            stop = launched(a.instance)
        c = SmartSel(a.instance)
        try:
            run(c)
        finally:
            c.release()
    except CHECK_FAILURES as e:
        print(f"smartsel regression FAILED: {e}", file=sys.stderr)
        return 1
    finally:
        if stop:
            stop()
    refused = cap_failure(a.instance) if stop else None
    if refused:
        print(f"smartsel regression FAILED: {refused}", file=sys.stderr)
        return 1
    print("smartsel regression: all cases pass")
    return 0


if __name__ == "__main__":
    sys.exit(main())
