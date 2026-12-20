#!/usr/bin/env python3
"""The exe's large-address bit through the Mods screen on Wine: Activate sets it, keeps the old file and restarts; a file check's revert is set again; a folder
that will not take the new file refuses with nothing changed; a bit-off entry puts the old file back.

    python3 tools/mods/modmem.py --display :N [--film FILE]

The verdicts read the exe on disk, its key, impure.cfg, the log and a skirmish played under the mod."""
import argparse
import json
import re
import struct
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tools/mods"), str(ROOT / "tools/modpack")]
import modpack as mp  # noqa: E402
import modsscreen as ms  # noqa: E402
import runlock  # noqa: E402

MOD, NAME = "escalation", "Escalation"
report, tacli = ms.report, ms.tacli


def fields(d):
    """(the bit, the stored checksum, the checksum these bytes have)."""
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    at, total = pe + 88, 0
    for i in range(0, len(d), 2):
        total += 0 if at <= i < at + 4 else d[i] | (d[i + 1] << 8 if i + 1 < len(d) else 0)
        total = (total & 0xFFFF) + (total >> 16)
    total = (total & 0xFFFF) + (total >> 16)
    return bool(d[pe + 22] & 0x20), struct.unpack_from("<I", d, at)[0], (total + len(d)) & 0xFFFFFFFF


def key(d):
    """A known exe's key, which ignores this bit and the checksum: the same rule as tagpu_modpak_file_key."""
    return mp.file_key(d, True)


def mods_page(g):
    tacli("ui", ms.instance(), "click", "MODS")
    return g.settled(lambda s: s["open"] and s["drawn"])


def activate(s):
    """The mod's Activate: on its row while another runs, and on the running mod's row while its exe and its `memory` disagree."""
    i = ms.row_of(s, NAME)
    return f"act:{i}" if i >= 0 and s["rows"][i]["act"] == ms.ACT_ACTIVATE else ""


def relaunch(g):
    tacli("stop", ms.instance(), check=False)
    g.launch()


def main():
    a = argparse.ArgumentParser()
    a.add_argument("--display", required=True)
    a.add_argument("--film")
    args = a.parse_args()
    runlock.hold(ROOT, "modmem", 1, ms.resources(args.display))
    film = None
    try:
        g = ms.Game(args.display)
        exe = next(p for p in g.dir.iterdir() if p.name.lower() == "totala.exe")
        kept, tmp, old = (exe.with_name(exe.name + s) for s in (".pre-4gb", ".4gb.tmp", ".4gb-old"))
        original = exe.read_bytes()
        exe.unlink()                # the bit off, whatever an earlier run of this test left in the instance
        exe.write_bytes(original)
        report(not fields(original)[0], "the folder's exe starts with the bit off")
        ms.install_by_hand(g, MOD)
        version = next(e["version"] for e in json.loads((ROOT / "mods/catalog.json").read_text())["mods"] if e["id"] == MOD)
        (g.dir / "mods" / MOD / "installed.txt").write_text(version)    # the marker an install writes
        if args.film:
            film = subprocess.Popen(["ffmpeg", "-y", "-v", "error", "-f", "x11grab", "-framerate", "15", "-video_size", "1280x720", "-i", args.display,
                                     "-c:v", "libx264", "-pix_fmt", "yuv420p", args.film], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        g.launch()

        # Activate on an exe without the bit
        s = mods_page(g)
        s = g.settled(lambda s: s["scan_done"] and ms.row_of(s, NAME) >= 0, 60)
        report(activate(s), f"Manage lists the mod with Activate: {[(r['name'], r['act']) for r in s['rows']]}")
        g.shot("mem-chosen")
        g.click_ending(activate(s))
        report(g.menu(180), "the game comes back at the main menu after Activate")
        now = exe.read_bytes()
        bit, stored, real = fields(now)
        report(bit, "Activate set the large-address bit")
        report(stored == real and stored != 0, f"the header's checksum fits the file: stored {stored:#x}, computed {real:#x}")
        report(kept.read_bytes() == original, "the old file is kept, byte for byte, as .pre-4gb")
        report(key(now) == key(original), "the exe's key does not see the change")
        changed = [i for i in range(len(now)) if now[i] != original[i]]
        pe = struct.unpack_from("<I", original, 0x3C)[0]
        report(all(i == pe + 22 or pe + 88 <= i < pe + 92 for i in changed), f"only the bit and the checksum differ: {len(changed)} bytes")
        report(not tmp.exists(), "no working file is left beside it")
        report(f"mod={MOD}" in (g.dir / "impure.cfg").read_bytes().decode(errors="replace"), "impure.cfg names the mod")
        log = g.logs()
        report("modmem: the exe's large-address bit is on" in log, "the log says so")
        report(f"modload: {MOD}" in log, "the mod is running")
        tops = re.findall(r"modmem: this process's address space ends at (0x[0-9a-f]+)", log)
        report(tops and int(tops[-1], 16) > 0x80000000, f"the process that came back has the room: {tops[-1:]}")

        # the mod in a game, with the bit: the address space it needs, used
        for gadget in ("SINGLE", "Skirmish", "Start"):
            for _ in range(30):
                if tacli("ui", ms.instance(), "click", gadget, timeout=60, check=False).returncode == 0:
                    break
                time.sleep(2)
        entered = tacli("wait", ms.instance(), "alive=[1-9]", "--timeout", "180", timeout=200, check=False).returncode == 0
        time.sleep(6)
        g.shot("mem-game")
        report(entered, "a skirmish under the mod starts")
        tacli("stop", ms.instance(), check=False)

        # a file check puts the old exe back: the next Activate sets it again
        exe.unlink()
        exe.write_bytes(original)
        g.launch()
        s = mods_page(g)
        key_ = activate(s)
        report(key_, f"with the old exe back the running mod's row offers Activate: {[(r['name'], r['act']) for r in s['rows']]}")
        report("Activate on it settles it" in g.logs(), "the log names the difference")

        # a folder that refuses the new file: nothing changes, and the screen says so
        kept.write_bytes(b"another file")
        tmp.mkdir()
        g.click(key_)
        s = g.settled(lambda s: "could not be replaced" in s["note"], 10)
        g.shot("mem-refused")
        report("could not be replaced" in s["note"], f"Activate refuses and says why: {s['note']!r}")
        report(exe.read_bytes() == original and kept.read_bytes() == b"another file", "the exe and the kept file are as they were")
        tmp.rmdir()
        # the first rename refused as well: a folder in the way of the name it moves to. The note is already there, so the log says this click was answered
        old.mkdir()
        (old / "x").write_text("")
        before = g.logs().count("could not be replaced")
        g.click(key_)
        end = time.time() + 10
        while g.logs().count("could not be replaced") == before and time.time() < end:
            time.sleep(0.2)
        report(g.logs().count("could not be replaced") > before, "the refused rename's click was answered")
        report(exe.read_bytes() == original and kept.read_bytes() == b"another file", "a refused rename changes nothing")
        (old / "x").unlink()
        old.rmdir()
        # no file holds the exe's name, as when a rollback fails: the note says where it is, on an Activate and at an open
        running = exe.read_bytes()
        exe.rename(old)
        g.click(key_)
        s = g.settled(lambda s: "TotalA.exe.4gb-old" in s["note"], 10)
        report("TotalA.exe.4gb-old" in s["note"], f"with the exe gone Activate names the file: {s['note']!r}")
        g.click("back")
        g.settled(lambda s: not s["open"], 10)
        tacli("ui", ms.instance(), "click", "MODS")
        time.sleep(1)
        gui = json.loads(tacli("ui", ms.instance(), "--json").stdout).get("gui", "")
        report(gui.upper().startswith("MSGBOX") and "mods: The game's exe is missing" in g.logs(), f"and so does the MODS button, in the engine's box: {gui}")
        tacli("ui", ms.instance(), "click", "OK")
        report(g.menu(10), "OK closes the box")
        old.rename(exe)
        report(exe.read_bytes() == running, "a rename puts it back")
        s = mods_page(g)
        report(activate(s), "with the exe back the screen opens and offers Activate")
        kept.chmod(0o444)   # a read-only name in the way of the last rename
        g.click_ending(activate(s))
        report(g.menu(180), "with the folder free the game comes back")
        report(fields(exe.read_bytes())[0], "the next Activate set the bit again")
        report(kept.read_bytes() == original, "and the old file replaces what was kept, read-only as it was")

        # an entry marked bit-off: Activate puts the kept file back
        catalog = json.loads((ROOT / "mods/catalog.json").read_text())
        next(e for e in catalog["mods"] if e["id"] == MOD)["memory"] = "bit-off"
        report(mp.check_catalog(catalog) == [], "the test catalog passes the schema")
        (g.dir / "tagpu_modcatalog.on").write_text(json.dumps(catalog))
        relaunch(g)
        s = mods_page(g)
        report(activate(s), "a bit-off mod with the bit on offers Activate")
        g.click_ending(activate(s))
        report(g.menu(180), "the game comes back")
        report(exe.read_bytes() == original, "a bit-off entry's Activate puts the old exe back, byte for byte")
        report(not kept.exists(), "the kept file went back, none left beside it")
        relaunch(g)
        report(not old.exists(), "the next start removes the file set aside")

        # the same with no copy to put back: the bit is cleared in place
        d = bytearray(original)
        pe = struct.unpack_from("<I", d, 0x3C)[0]
        d[pe + 22] |= 0x20
        tacli("stop", ms.instance(), check=False)
        exe.unlink()
        exe.write_bytes(d)
        g.launch()
        s = mods_page(g)
        g.click_ending(activate(s))
        report(g.menu(180), "the game comes back with no copy to restore")
        now = exe.read_bytes()
        report(not fields(now)[0] and key(now) == key(original), "with no copy kept the bit is cleared and the key holds")
        report(fields(now)[1] == fields(now)[2], "and its checksum fits")

        # the last rename refused: the exe is right, and the log says no copy was kept
        tacli("stop", ms.instance(), check=False)
        (g.dir / "tagpu_modcatalog.on").unlink()
        kept.mkdir()
        (kept / "x").write_text("")
        g.launch()
        s = mods_page(g)
        g.click_ending(activate(s))
        report(g.menu(180), "the game comes back with the old file not kept")
        report(fields(exe.read_bytes())[0], "the bit is on all the same")
        report("the old exe could not be kept" in g.logs(), "the log says no copy was kept")
        relaunch(g)
        report(not old.exists(), "and the next start removes the file set aside")
    finally:
        tacli("stop", ms.instance(), check=False)
        if film:
            film.terminate()
            film.wait(timeout=20)
    ms.cap_report()
    print(f"modmem: {ms.fails} failed")
    sys.exit(1 if ms.fails else 0)


if __name__ == "__main__":
    main()
