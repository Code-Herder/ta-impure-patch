#!/usr/bin/env python3
"""tacli tadr -- launch and drive a TADR game (the 3.9.02 exe with TADR's tdraw.dll, no Impure).

A TADR instance is an ordinary tacli instance (`tacli create`: its own symlinked game folder and
Wine prefix) with Impure taken out and TADR put in: the 3.9.02 TotalA.exe and tmusi.dll from the
compat fixtures, a tdraw.dll built with TADR_DEBUG_PIPE, TADR's recorder and totala.ini from a
TADR checkout, and tadrpipe.exe, the relay to TADR's debug pipe. The game runs in a Wine virtual
desktop, on the desktop or on a private Xvfb display (--headless).

Driving goes through TADR's own debug pipe (src/DDraw/DebugPipeServer.cpp, `\\\\.\\pipe\\tadr-debug`):
one line a command, one line a reply. Linux cannot open a Windows pipe, so `launch` starts a broker:
it runs `wine tadrpipe.exe` in the instance's prefix and serves the pipe on a Unix socket in the
instance folder, to any number of clients at once, one line at a time. The pipe takes one client for
the game's life, and the broker is that client.

    tacli tadr create NAME --tadr <checkout> [--config ota] [--dll PATH] [--relay PATH]
    tacli tadr launch NAME [--headless] [--map NAME] [--player N:ctl[:side[:color[:metal[:energy[:ally]]]]]]...
    tacli tadr skirmish NAME            # from the menu into the skirmish the registry describes
    tacli tadr pipe NAME COMMAND...     # one command line, its reply
    tacli tadr log NAME [--grep RE]
    tacli tadr status NAME
    tacli tadr stop NAME
"""
import argparse
import contextlib
import json
import os
import re
import selectors
import shutil
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
TACLI = HERE / "tacli"
FIXTURES = Path(os.environ.get("TA_COMPAT_CACHE", Path.home() / ".local/share/ta-compat")) / "fixtures"
TA_KEY = r"HKEY_CURRENT_USER\Software\Cavedog Entertainment\Total Annihilation"
# What each mod's game folder takes from the compat fixtures, the TADR config its DLL is built
# with, and where its game keeps the registry. OTA: the 3.9.02 exe, which imports TADR's DLLs.
# Total Mayhem: its folder as shipped (the stock exe, its Patch Loader dplayx.dll, which mounts
# mayhem.gp3 and moves the registry to Software\TotalM\Total Annihilation, and cnc-ddraw), TADR's DLLs
# our own. Escalation: its folder as shipped; its exe imports TADR as TAESC.dll and the recorder as
# eplayx.dll, reads taesc.ini (the name at 0x5098A3) and keeps the registry under Software\TA Esc.
# `dll` and `recorder` are the names the mod's exe imports TADR's two DLLs by; `welcome`, a box over the
# main menu at every start (Escalation's), which Enter closes; `packed_maps`, a game that lists only the
# maps in its archives (Escalation's), so the scenario's map goes into one of its own; `units_section`,
# the map section its parser (0x436C30) reads the units from: the string at 0x503920, which is also the
# unit folder's name, so a mod that renames the folder renames the section (Escalation's "unitsE").
# `options` is the file whose [Preferences] UnitLimit the game reads; `archive` the archive mounted
# ahead of the exe's own patterns (tavfs.Vfs), where the Patch Loader mounts one.
# `fixture` is one fixture or several, laid down in order, a later file replacing an earlier one of
# the same name (tacompat's overlay); `recorder_src` the recorder's name in the checkout's dist folder
# where it differs from the name the game loads it by.
# ProTA 4.8: its folder as shipped, like Mayhem's -- its Patch Loader dplayx.dll mounts ProTA.gp3,
# reads ProTA.ini and moves the registry to Software\ProTA. TA Zero Alpha 5: the compat setup's
# layers; its exe imports TADR as ZDRAW.dll and the recorder as ZPLAYX.dll, reads tazero.ini, keeps
# the registry under Software\TA Zero and names its unit folder, and so the map section, "ZUnits". Twilight 2.0b98: the drop-in, then the beta over it (its 0-byte
# archives hide the stock ones they name); the 3.9.02-shaped exe reads ta.ini. BTA: no BTA archive is
# on the reference setup, so this is TADR's bta build on the base game's data (OTA's folder), its
# recorder bplayx.dll loaded under the name the 3.9.02 exe imports, tplayx.dll.
MODS = {"ota":    {"fixture": "gammata-ota", "files": ("TotalA.exe", "tmusi.dll"), "config": "ota",
                   "regkey": TA_KEY, "ini": True, "options": "totala.ini", "archive": None,
                   "dll": "tdraw.dll", "recorder": "tplayx.dll"},
        "bta":    {"fixture": "gammata-ota", "files": ("TotalA.exe", "tmusi.dll"), "config": "bta",
                   "regkey": TA_KEY, "ini": True, "options": "totala.ini", "archive": None,
                   "dll": "tdraw.dll", "recorder": "tplayx.dll", "recorder_src": "bplayx.dll"},
        "prota":  {"fixture": "prota-4.8", "files": "*", "config": "prota",
                   "regkey": r"HKEY_CURRENT_USER\Software\ProTA\Total Annihilation", "ini": False,
                   "options": "ProTA.ini", "archive": "ProTA.gp3", "dll": "tdraw.dll", "recorder": "tplayx.dll"},
        "tazero": {"fixture": ("tademoz", "tazero-base", "tazero-alpha5", "tazero-taz31-120526",
                               "tazero-mappack", "tadr-2025.4.24-zero"), "files": "*", "config": "tazero",
                   "regkey": r"HKEY_CURRENT_USER\Software\TA Zero\Total Annihilation", "ini": False,
                   "options": "TAZero.ini", "archive": None, "dll": "zdraw.dll", "recorder": "zplayx.dll",
                   "units_section": "ZUnits"},
        "twilight": {"fixture": ("twilight-dropin-b91", "twilight-2.0b98"), "files": "*", "config": "twilight",
                     "regkey": TA_KEY, "ini": False, "options": "TA.ini", "archive": None,
                     "dll": "tdraw.dll", "recorder": "tplayx.dll"},
        "mayhem": {"fixture": "mayhem-11.3.0", "files": "*", "config": "mayhem",
                   "regkey": r"HKEY_CURRENT_USER\Software\TotalM\Total Annihilation", "ini": False,
                   "options": "mayhem.ini", "archive": "mayhem.gp3", "dll": "tdraw.dll", "recorder": "tplayx.dll"},
        "escalation": {"fixture": "escalation-gold-10.2.0", "files": "*", "config": "escalation",
                       "regkey": r"HKEY_CURRENT_USER\Software\TA Esc\Total Annihilation", "ini": False,
                       "options": "TAESC.ini", "archive": "TAESC.gp3", "dll": "TAESC.dll", "recorder": "eplayx.dll",
                       "welcome": True, "packed_maps": True, "units_section": "unitsE"}}
DPLAY_OVERRIDES = "dplayx,dpmodemx,dpnet,dpwsockx=n,b;dpnhpast,dpnhupnp=d"   # the folder's first (a Patch Loader), Wine's behind it
PLAYER_KEYS = ("Controller", "Side", "Color", "Metal", "Energy", "AllyGroup")
IMPURE_FILES = ("ddraw.dll", "impure.cfg")
MAIN_PTR = 0x511DE8                  # the engine's main struct pointer (TAmainStruct_PtrPtr)
IN_GAME = 3                          # TADR's TAProcessEnum: TALobby 1, TALoading 2, TAInGame 3, TAExiting 4
S_KEY = "0x53"                       # S: the main menu's Single Player, then Skirmish, then Start
# The SKIRMISH screen's toggles decide the game, not the registry's Skirmish* values, and the screen
# comes up as the last game left it. A click advances a toggle one stage; its stage is read live.
TOGGLES = {"location":   ("StartLocation", ("fixed", "random")),
           "commander":  ("CommanderDeath", ("ends", "continues")),
           "mapping":    ("Mapping",     ("unmapped", "mapped")),
           "los":        ("LineOfSight", ("permanent", "true", "circular")),
           "difficulty": ("Difficulty",  ("easy", "medium", "hard"))}
# The active screen's gadgets (research/notes/gui-gadgets.md): main+0x519 GUIInfo, +0x18 the active
# GUI, +0x04 its records, pack(1) and 0x15B apart; record 0 is the panel, its +0xB6 the gadget count.
OFF_ACTIVE_GUI = 0x519 + 0x18
GADGET_STRIDE = 0x15B
G_NAME, G_X, G_Y, G_W, G_H, G_STAGE, G_COUNT = 0x02, 0x13, 0x15, 0x17, 0x19, 0x137, 0xB6
OFF_LOSTYPE = 0x14281      # u16 main+: bit 0 unmapped (exploration fog), bit 1 LOS restricts, bit 2 true (ray fan)
OFF_DIFFICULTY = 0x37EEE   # u32 main+: 0 easy, 1 medium, 2 hard
LOSTYPE_BITS = {"permanent": 0x4, "true": 0x6, "circular": 0x0}


def die(msg):
    print(f"tacli tadr: {msg}", file=sys.stderr)
    sys.exit(2)


def main_checkout() -> Path:
    common = subprocess.run(["git", "rev-parse", "--path-format=absolute", "--git-common-dir"],
                            cwd=HERE, capture_output=True, text=True, check=True).stdout.strip()
    return Path(common).parent


INSTANCES = main_checkout() / "tagpu" / "instances"


class Inst:
    def __init__(self, name):
        self.name = name
        self.dir = INSTANCES / name
        self.gamedir = self.dir / "gamedir"
        self.prefix = self.dir / "prefix"
        self.meta_path = self.dir / "instance.json"
        self.run_path = self.dir / "tadr-run.json"
        self.sock = self.dir / "tadr-pipe.sock"

    def meta(self):
        try:
            return json.loads(self.meta_path.read_text())
        except FileNotFoundError:
            die(f"no such instance {self.name!r}")

    def save_meta(self, meta):
        tmp = self.meta_path.with_name(f".instance.json.{os.getpid()}")
        tmp.write_text(json.dumps(meta, indent=2))
        tmp.replace(self.meta_path)

    def tadr(self):
        t = self.meta().get("tadr")
        if not t:
            die(f"{self.name} is not a TADR instance (tacli tadr create)")
        return t

    def env(self, display=None):
        # The folder's own ddraw and DirectPlay DLLs ahead of Wine's (a mod's Patch Loader is its
        # dplayx.dll), and sound to the null ALSA device, as the compat suite runs its games.
        e = dict(os.environ, WINEPREFIX=str(self.prefix), WINEDEBUG="-all",
                 WINEDLLOVERRIDES=f"ddraw=n,b;{DPLAY_OVERRIDES};winepulse.drv=d",
                 ALSA_CONFIG_PATH=str(HERE / "compat" / "asound-null.conf"))
        if display:
            e["DISPLAY"] = display
        return e

    def run_state(self):
        try:
            return json.loads(self.run_path.read_text())
        except (FileNotFoundError, ValueError):
            return {}


def alive(pid, needle):
    """The process `pid` is running and its command line contains `needle` (a pid alone may be reused)."""
    try:
        return needle in Path(f"/proc/{pid}/cmdline").read_bytes().replace(b"\0", b" ").decode(errors="replace")
    except (OSError, TypeError):
        return False


def game_pids(inst: Inst):
    """TotalA.exe processes of this instance's prefix."""
    pids = []
    want = f"WINEPREFIX={inst.prefix}".encode()
    for p in Path("/proc").iterdir():
        if not p.name.isdigit():
            continue
        try:
            if want not in (p / "environ").read_bytes().split(b"\0"):
                continue
            if b"TotalA.exe" in (p / "cmdline").read_bytes():
                pids.append(int(p.name))
        except OSError:
            continue
    return pids


def place(gamedir: Path, name: str, src: Path):
    """`src` copied to `name` in the game folder. Whatever is there is removed first, by name and
    without case: game folder entries are links into the retail install, and a copy onto one would
    write through it."""
    if not src.is_file():
        die(f"missing {src}")
    for e in gamedir.iterdir():
        if e.name.lower() == name.lower():
            e.unlink()
    shutil.copy2(src, gamedir / name)


def place_dir(gamedir: Path, name: str, src: Path):
    """The folder `src` laid into the game folder's folder `name`, file by file with `place`. A link of
    that name (into the retail install) is removed and a real folder made in its place."""
    hit = next((e for e in gamedir.iterdir() if e.name.lower() == name.lower()), None)
    if hit is not None and (hit.is_symlink() or not hit.is_dir()):
        hit.unlink()
        hit = None
    dst = hit or gamedir / name
    dst.mkdir(exist_ok=True)
    for e in src.iterdir():
        (place_dir if e.is_dir() else place)(dst, e.name, e)


def reg_import(inst: Inst, lines):
    """REGEDIT4 lines imported into the instance's prefix in one Wine call."""
    with tempfile.NamedTemporaryFile("w", suffix=".reg", dir=inst.dir, delete=False, newline="\r\n") as f:
        f.write("REGEDIT4\n\n" + "\n".join(lines) + "\n")
        path = f.name
    try:
        subprocess.run(["wine", "regedit", "/S", path], env=inst.env(), check=True, capture_output=True)
    finally:
        os.unlink(path)


def default_paths(checkout: Path, config: str, mod: dict):
    dd = checkout / "src" / "DDraw"
    return {"dll": dd / "Public" / f"{config}-tadr_debug_pipe" / "tdraw.dll",
            "relay": dd / "Release" / "tadrpipe" / "tadrpipe.exe",
            "recorder": checkout / "src" / "Recorder" / "dist" / config / mod.get("recorder_src", mod["recorder"]),
            "ini": dd / "totala.ini"}


GAME_DRIVE = "t:"   # no device behind it (no "t::"), so Wine reads its label and serial from the folder


def map_game_drive(inst: Inst):
    """The game folder as drive T:, with a volume label and serial. Started from Z:\\ (Wine's /), a
    volume query fails ("Read access denied for device Z:\\"), and TADR's recorder throws on that
    failure (Delphi exception 0EEDFADE in tplayx.dll, MEASURED 2026-11-23 under Total Mayhem)."""
    dev = inst.prefix / "dosdevices"
    if (dev / (GAME_DRIVE + ":")).exists():
        die(f"{GAME_DRIVE} is a device in {inst.name}'s prefix; pick another GAME_DRIVE")
    link = dev / GAME_DRIVE
    if link.is_symlink() or link.exists():
        link.unlink()
    link.symlink_to(inst.gamedir)
    (inst.gamedir / ".windows-serial").write_text("7ad40001\n")
    (inst.gamedir / ".windows-label").write_text("TADR\n")


def deploy(inst: Inst, t: dict):
    """The TADR files into the game folder: the DLL and the relay are copied fresh at every launch,
    so a rebuild is picked up and never changes a game already running."""
    g = inst.gamedir
    place(g, MODS[t.get("mod", "ota")]["dll"], Path(t["dll"]))
    place(g, "tadrpipe.exe", Path(t["relay"]))


# ------------------------------------------------------------------------------------------ create

def cmd_create(a):
    checkout = Path(a.tadr).resolve()
    if not (checkout / "src" / "DDraw" / "DebugPipeServer.cpp").is_file():
        die(f"{checkout} is not a TADR checkout")
    mod = MODS[a.mod]
    config = a.config or mod["config"]
    paths = default_paths(checkout, config, mod)
    if a.dll:
        paths["dll"] = Path(a.dll).resolve()
    if a.relay:
        paths["relay"] = Path(a.relay).resolve()
    argv = [str(TACLI), "create", a.name, "--res", "1024x768", "--no-shield"] + (["--force"] if a.force else [])
    r = subprocess.run(argv, capture_output=True, text=True)
    if r.returncode:
        die((r.stderr or r.stdout).strip())
    inst = Inst(a.name)
    g = inst.gamedir
    for name in IMPURE_FILES:
        (g / name).unlink(missing_ok=True)
    for e in list(g.iterdir()):
        if e.name.startswith("tagpu_"):
            e.unlink()
    store = g / "tacli-state"          # Impure's registry store; TADR reads the prefix's registry
    if store.is_dir():
        shutil.rmtree(store)
    ours = (mod["dll"].lower(), mod["recorder"].lower(), "tadrpipe.exe")
    fixtures = mod["fixture"] if isinstance(mod["fixture"], tuple) else (mod["fixture"],)
    for fixture in fixtures:
        src = FIXTURES / fixture
        if not src.is_dir():
            die(f"missing fixture {src}")
        names = mod["files"] if mod["files"] != "*" else sorted(e.name for e in src.iterdir())
        for name in names:
            if name.lower() not in ours:
                (place_dir if (src / name).is_dir() else place)(g, name, src / name)
    place(g, mod["recorder"], paths["recorder"])
    if mod["ini"]:
        ini = paths["ini"].read_text(errors="replace")
        ini = re.sub(r"(?m)^\[Preferences\][^\n]*\n", lambda m: m.group(0) + "NoDirectSound=1;\nUseWindowsSound=0;\n", ini, count=1)
        for e in g.iterdir():
            if e.name.lower() == "totala.ini":
                e.unlink()
        (g / "totala.ini").write_text(ini)
    map_game_drive(inst)
    t = {"checkout": str(checkout), "mod": a.mod, "config": config, "regkey": mod["regkey"],
         "dll": str(paths["dll"]), "relay": str(paths["relay"])}
    deploy(inst, t)
    # A virtual desktop keeps every display-mode change inside one window, on the desktop or not.
    reg_import(inst, [r"[HKEY_CURRENT_USER\Software\Wine\Explorer]", '"Desktop"="tadr"',
                      r"[HKEY_CURRENT_USER\Software\Wine\Explorer\Desktops]", '"tadr"="1280x1024"',
                      f"[{t['regkey']}]", '"PlayMovie"=dword:00000000',
                      # the game's own mode: a seeded one the virtual desktop cannot give falls back to 640x480
                      '"DisplaymodeWidth"=dword:00000400', '"DisplaymodeHeight"=dword:00000300'])
    meta = inst.meta()
    meta["tadr"] = t
    inst.save_meta(meta)
    print(json.dumps({"name": a.name, "gamedir": str(g), **t}, indent=2) if a.json
          else f"created TADR instance {a.name} ({a.mod}, {config}, {paths['dll']})")


# ------------------------------------------------------------------------------------------ launch

def player_lines(specs):
    out = []
    for spec in specs:
        parts = spec.split(":")
        if not (2 <= len(parts) <= len(PLAYER_KEYS) + 1 and all(p == "" or p.isdigit() for p in parts)):
            die(f"--player {spec!r}: say N:controller[:side[:color[:metal[:energy[:allygroup]]]]], numbers only")
        for i, v in enumerate(parts[1:]):
            if v != "":
                out.append(f'"Player{parts[0]}{PLAYER_KEYS[i]}"=dword:{int(v):08x}')
    return out


def start_xvfb():
    sys.path.insert(0, str(HERE / "compat"))
    import tacompat  # the run harness's private display: Xvfb owns its number before we use it
    p = tacompat.start_xvfb()
    return p.pid, f":{p.tacompat_display}"


def cmd_launch(a):
    inst = Inst(a.name)
    t = inst.tadr()
    if game_pids(inst):
        die(f"{a.name} is running (tacli tadr stop {a.name})")
    if a.dll:
        t["dll"] = str(Path(a.dll).resolve())
        meta = inst.meta()
        meta["tadr"] = t
        inst.save_meta(meta)
    deploy(inst, t)
    lines = []
    if a.map or a.speed is not None:
        lines += [f"[{t.get('regkey', TA_KEY)}]"]
    if a.map:
        lines += [f'"SkirmishMap"="{a.map}"']
    if a.speed is not None:
        lines += [f'"gamespeed"=dword:{a.speed + 10:08x}']
    if a.player:
        lines += [f"[{t.get('regkey', TA_KEY)}\\Skirmish]"] + player_lines(a.player)
    if lines:
        reg_import(inst, lines)
    for f in ("tdrawlog.txt", "ErrorLog.txt"):
        (inst.gamedir / f).unlink(missing_ok=True)
    inst.sock.unlink(missing_ok=True)
    state = {"started": time.strftime("%Y-%m-%d %H:%M:%S")}
    if a.headless:
        state["xvfb"], display = start_xvfb()
    else:
        display = inst.meta().get("display") or os.environ.get("DISPLAY", ":0")
    state["display"] = display
    if not (inst.prefix / "dosdevices" / GAME_DRIVE).is_symlink():
        map_game_drive(inst)
    drive = GAME_DRIVE.upper() + "\\"
    game = subprocess.Popen(["wine", "start", "/d", drive, "/b", "/wait", drive + "TotalA.exe"],
                            cwd=inst.gamedir, env=inst.env(display),
                            stdin=subprocess.DEVNULL, stdout=open(inst.dir / "tadr-wine.log", "w"),
                            stderr=subprocess.STDOUT, start_new_session=True)
    state["wine"] = game.pid
    broker = subprocess.Popen([sys.executable, str(Path(__file__).resolve()), "_broker", a.name, display],
                              stdin=subprocess.DEVNULL, stdout=open(inst.dir / "tadr-broker.log", "w"),
                              stderr=subprocess.STDOUT, start_new_session=True)
    state["broker"] = broker.pid
    inst.run_path.write_text(json.dumps(state, indent=2))
    deadline = time.monotonic() + a.timeout
    while not inst.sock.exists():
        if broker.poll() is not None or time.monotonic() > deadline:
            log = (inst.dir / "tadr-broker.log").read_text(errors="replace").strip()
            _stop(inst)
            die(f"{a.name}: the debug pipe did not come up ({log or 'no broker output'})")
        time.sleep(0.25)
    print(json.dumps(state, indent=2) if a.json else f"launched {a.name} on {display}; pipe ready")


# ------------------------------------------------------------------------------------------ broker

# tadrpipe.exe reads its input with fgets into 4096 bytes: a longer line would reach the game as two
# commands with two replies, and every later reply would answer the wrong request
RELAY_LINE = 4095


@contextlib.contextmanager
def socket_name(path: Path):
    """A name for the Unix socket at `path` that bind and connect accept: a socket path holds 107 bytes,
    which an instance folder passes from a name of 26 characters, so the socket is named through a
    descriptor of its folder, whatever the folder's length."""
    fd = os.open(path.parent, os.O_PATH | os.O_DIRECTORY)
    try:
        yield f"/proc/self/fd/{fd}/{path.name}"
    finally:
        os.close(fd)


def cmd_broker(a):
    """The pipe's one client for the game's life, serving it on a Unix socket to any number of clients
    at once: a client sends lines, each gets its reply line. The relay answers one line at a time, so
    lines from different clients are relayed in the order they arrive, each whole. Ends when the relay
    ends (the game is gone)."""
    inst = Inst(a.name)
    relay = subprocess.Popen(["wine", "tadrpipe.exe", "120"], cwd=inst.gamedir, env=inst.env(a.display),
                             text=True, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    first = relay.stdout.readline().strip()
    if first != "OK connected":
        print(f"relay: {first or relay.stdout.read().strip()}", flush=True)
        return 2
    print("relay connected", flush=True)
    srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    tmp = inst.sock.with_name(f".s{os.getpid()}")
    tmp.unlink(missing_ok=True)
    with socket_name(tmp) as name:
        srv.bind(name)
    srv.listen(8)
    tmp.replace(inst.sock)            # the socket appears only once it accepts
    sel = selectors.DefaultSelector()
    sel.register(srv, selectors.EVENT_READ)
    pending = {}                      # a client: the bytes it has sent past its last whole line
    try:
        while relay.poll() is None:
            for key, _ in sel.select(timeout=1.0):
                if key.fileobj is srv:
                    conn, _ = srv.accept()
                    sel.register(conn, selectors.EVENT_READ)
                    pending[conn] = b""
                    continue
                conn = key.fileobj
                try:
                    data = conn.recv(65536)
                except OSError:
                    data = b""
                if not data:
                    sel.unregister(conn)
                    conn.close()
                    del pending[conn]
                    continue
                pending[conn] += data
                while b"\n" in pending[conn]:
                    line, pending[conn] = pending[conn].split(b"\n", 1)
                    if len(line) >= RELAY_LINE:
                        conn.sendall(f"ERR line too long: the relay reads {RELAY_LINE - 1} bytes a line\n".encode())
                        continue
                    line = line.decode(errors="replace").strip()
                    if not line:
                        continue
                    relay.stdin.write(line + "\n")
                    relay.stdin.flush()
                    reply = relay.stdout.readline()
                    if not reply:
                        conn.sendall(b"ERR the game's pipe closed\n")
                        return 3
                    try:
                        conn.sendall(reply.encode())
                    except OSError:
                        break                 # the client left; its next recv closes it
    finally:
        for conn in list(pending):
            conn.close()
        inst.sock.unlink(missing_ok=True)
        srv.close()
    return 0


class Pipe:
    def __init__(self, inst: Inst, timeout: float | None = None):
        """`timeout`: seconds a reply may take before socket.timeout (an OSError); none by default,
        as a command may wait on the game"""
        if not inst.sock.exists():
            die(f"{inst.name}: no pipe (not launched, or the game has ended)")
        self.s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.s.settimeout(timeout)
        with socket_name(inst.sock) as name:
            self.s.connect(name)
        self.f = self.s.makefile("rw", newline="\n")

    def ask(self, line: str) -> str:
        self.f.write(line + "\n")
        self.f.flush()
        reply = self.f.readline()
        if not reply:
            die("the pipe closed")
        return reply.rstrip("\n")

    def progress(self) -> int:
        reply = self.ask("get_progress")
        m = re.fullmatch(r"OK (-?\d+)", reply)
        if not m:
            die(f"get_progress: {reply}")
        return int(m.group(1))


def cmd_pipe(a):
    p = Pipe(Inst(a.name))
    reply = p.ask(" ".join(a.command))
    print(reply)
    return 0 if reply.startswith("OK") else 1


class Unreadable(Exception):
    """The game's memory at that address is not mapped (yet): a screen still being built."""


def read_bytes(p: Pipe, addr: int, n: int) -> bytes:
    reply = p.ask(f"dump_bytes 0x{addr:X} {n}")
    if reply == "ERR unreadable":
        raise Unreadable(f"0x{addr:X}")
    if not reply.startswith("OK "):
        die(f"dump_bytes 0x{addr:X}: {reply}")
    return bytes.fromhex("".join(reply.split()[1:]))


def read_u32(p: Pipe, addr: int, n: int = 4) -> int:
    return int.from_bytes(read_bytes(p, addr, n), "little")


def find_gadget(p: Pipe, name: str):
    """The active screen's gadget called `name`: (record address, centre x, centre y), or None --
    also while the screen is still being built and its records are not readable yet."""
    try:
        return _find_gadget(p, name)
    except Unreadable:
        return None


def _find_gadget(p: Pipe, name: str):
    gui = read_u32(p, read_u32(p, MAIN_PTR) + OFF_ACTIVE_GUI)
    if not gui:
        return None
    recs = read_u32(p, gui + 4)
    count = read_u32(p, recs + G_COUNT, 2)
    for i in range(1, min(count, 256) + 1):
        rec = recs + i * GADGET_STRIDE
        if read_bytes(p, rec + G_NAME, 16).split(b"\0")[0].decode("latin-1").lower() == name.lower():
            x, y, w, h = (int.from_bytes(read_bytes(p, rec + o, 2), "little", signed=True)
                          for o in (G_X, G_Y, G_W, G_H))
            return rec, x + w // 2, y + h // 2
    return None


def set_toggle(p: Pipe, name: str, stages, want: str):
    rec, x, y = find_gadget(p, name) or die(f"no {name} gadget on this screen")
    for _ in range(len(stages)):
        if stages[read_u32(p, rec + G_STAGE, 1)] == want:
            return
        p.ask(f"click {x} {y}")
        time.sleep(0.5)
    die(f"{name} would not go to {want}")


def cmd_skirmish(a):
    """From the main menu into the skirmish: S (Single Player), S (Skirmish), the toggles asked for
    clicked on the SKIRMISH screen, S (Start), each posted to the game's window so the game thread
    handles it. Posted, not upstream's drive_to_game: that one calls the engine's key handler from a
    thread of its own, which faults under Wine. Once in game the engine's own values are read back,
    and a toggle that did not land fails the command by name."""
    inst = Inst(a.name)
    p = Pipe(inst)
    if p.progress() == IN_GAME:
        die(f"{a.name} is already in a game")
    want = {k: getattr(a, k) for k in TOGGLES if getattr(a, k)}
    deadline = time.monotonic() + a.timeout
    while p.ask("get_progress") and not p.ask(f"post_key 0x00").startswith("OK"):
        if time.monotonic() > deadline:      # the window exists once TADR's hook has it
            die(f"{a.name}: the game's window did not come up in {a.timeout}s")
        time.sleep(1)
    time.sleep(a.step)
    if MODS[inst.tadr().get("mod", "ota")].get("welcome"):
        p.ask("post_key 0x0D")
        time.sleep(a.step)
    for screen in ("Skirmish", "Start"):      # a gadget only the next screen has
        p.ask(f"post_key {S_KEY}")
        while not find_gadget(p, screen):
            if time.monotonic() > deadline:
                die(f"{a.name}: the menu did not reach the screen with {screen}")
            time.sleep(0.5)
    for k, v in want.items():
        set_toggle(p, TOGGLES[k][0], TOGGLES[k][1], v)
    p.ask(f"post_key {S_KEY}")
    while p.progress() != IN_GAME:
        if time.monotonic() > deadline:
            die(f"{a.name}: not in a game after {a.timeout}s")
        time.sleep(1)
    main = read_u32(p, MAIN_PTR)
    los = read_u32(p, main + OFF_LOSTYPE, 2)
    diff = read_u32(p, main + OFF_DIFFICULTY)
    got = {"mapping": TOGGLES["mapping"][1][1 - (los & 1)],   # bit 0 set: exploration fog, "Unmapped"
           "los": next((n for n, b in LOSTYPE_BITS.items() if b == los & 6), f"bits {los & 6:#x}"),
           "difficulty": TOGGLES["difficulty"][1][diff] if diff < 3 else str(diff)}
    wrong = [f"{k} is {got[k]}, not {v}" for k, v in want.items() if k in got and got[k] != v]
    if wrong:
        die(f"{a.name}: in game, but " + "; ".join(wrong))
    print("in game: " + ", ".join(f"{k} {v}" for k, v in got.items()))


# ---------------------------------------------------------------------------------------- scenario

SCENARIO_MAP = "TADR Scenario"   # the one map variant an instance holds; each load replaces it


def tacli_scenarios():
    """tacli itself, for its scenario validator and expander: a scenario file means the same thing
    to both tools (research/notes/scenario-format.md)."""
    import importlib.util
    from importlib.machinery import SourceFileLoader
    loader = SourceFileLoader("tacli_scenarios", str(TACLI))
    module = importlib.util.module_from_spec(importlib.util.spec_from_loader(loader.name, loader))
    loader.exec_module(module)
    return module


def schema_bodies(ota: str):
    """(start, end) of each [Schema N] block's body, braces matched: end is its closing brace."""
    for m in re.finditer(r"(?i)\[schema\s+\d+\]\s*\{", ota):
        depth, i = 1, m.end()
        while depth:
            j = min((k for k in (ota.find("{", i), ota.find("}", i)) if k >= 0), default=-1)
            if j < 0:
                die("the map's .ota has an unclosed [Schema] block")
            depth += 1 if ota[j] == "{" else -1
            i = j + 1
        yield m.end(), i - 1


def units_section(units, name="units") -> str:
    """TADR's map-spawn [units] (tdraw.txt): Player is the start position, 1..10, so with fixed
    starts a scenario's seat N is Player N+1. XPos/ZPos are world units; TADR takes the height
    from the map."""
    rows = "".join(f"\t\t\t[unit{i}]\n\t\t\t\t{{\n\t\t\t\tUnitname={u['type']};\n\t\t\t\tIdent=;\n"
                   f"\t\t\t\tXPos={u['pos'][0]};\n\t\t\t\tYPos=0;\n\t\t\t\tZPos={u['pos'][1]};\n"
                   f"\t\t\t\tPlayer={u['owner'] + 1};\n\t\t\t\tHealthPercentage=100;\n\t\t\t\t}}\n"
                   for i, u in enumerate(units))
    return f"\t\t[{name}]\n\t\t\t{{\n{rows}\t\t\t}}\n"


def set_unit_limit(path: Path, limit: int):
    """[Preferences] UnitLimit in the mod's options file, replaced where it is, added where not."""
    text = path.read_text(errors="replace") if path.exists() else "[Preferences]\r\n"
    line = f"UnitLimit = {limit};"
    new, n = re.subn(r"(?im)^[ \t]*UnitLimit[ \t]*=[^;\r\n]*;", line, text)
    if not n:
        new, n = re.subn(r"(?im)^\[Preferences\][^\n]*\n", lambda m: m.group(0) + line + "\r\n", text, count=1)
    if not n:
        die(f"{path.name} has no [Preferences] section for the unit limit")
    path.unlink(missing_ok=True)     # never write through a link
    path.write_text(new)


def not_carried(exp) -> list:
    """What the scenario says that TADR's [units] cannot: said aloud, never dropped silently."""
    units = exp["units"]
    out = [f"{n} {what}" for what, n in (
        ("nanoframes (spawned complete)", sum(u["nanoframe"] is not None for u in units)),
        ("facings", sum(u["facing"] is not None for u in units)),
        ("healths", sum(u["health"] is not None for u in units)),
        ("kill counts", sum(bool(u["kills"]) for u in units)),
        ("stances or fire orders", sum(u["stance"] is not None or u["fire"] is not None for u in units)),
        ("stockpiles", sum(u["stock"] is not None for u in units)),
        ("cloaks", sum(bool(u["cloaked"]) for u in units)),
        ("order lists", sum(bool(u["orders"]) for u in units)),
        ("features", len(exp["features"]))) if n]
    s = exp["setup"]
    out += [k for k in ("objective", "switches") if s.get(k)] + (["camera"] if exp["camera"] else [])
    return out


def spawn_counts(inst: Inst) -> dict:
    """{player: (spawned, no slot)} from this launch's [MultiplayerSchemaUnits] lines."""
    log = (inst.gamedir / "tdrawlog.txt").read_text(errors="replace")
    log = log[log.rfind("[DebugPipe] server started"):]
    return {int(m[1]): (int(m[2]), int(m[3])) for m in re.finditer(
        r"\[MultiplayerSchemaUnits\] player (\d+): (\d+) units spawned, (\d+) with no free slot", log)}


def cmd_scenario(a):
    """A scenario file (tacli's format) played under TADR: its units become the [units] of a copy
    of its map, spawned by TADR's map-spawn feature for each seat at the level start, in place of
    the commander the game would start with. Seats, their count and the unit limit are written as
    the file says; the skirmish starts with fixed positions, which is what makes seat N the [units]
    Player N+1; and the units each seat got are checked against the file."""
    inst = Inst(a.name)
    t = inst.tadr()
    mod = MODS[t.get("mod", "ota")]
    if game_pids(inst):
        die(f"{a.name} is running (tacli tadr stop {a.name})")
    tc = tacli_scenarios()
    exp = tc._scn_compile(a.scenario, launching=True)
    s = exp["setup"]
    if not s["map"] or not s["players"]:
        die(f"{exp['name']}: a scenario for TADR names its map and its players")
    if s["starts"] == "random":
        die(f"{exp['name']}: starts random -- TADR's [units] are per start position, so seats start fixed")
    g = inst.gamedir
    if a.map_archive:
        place(g, Path(a.map_archive).name, Path(a.map_archive).expanduser().resolve())
    sys.path.insert(0, str(HERE / "wiki"))
    from tavfs import Vfs
    vfs = Vfs(g, archive=mod["archive"])
    ota, tnt = (vfs.open(f"maps\\{s['map']}.{ext}") for ext in ("ota", "tnt"))
    if not ota or not tnt:
        die(f"no map {s['map']!r} in {a.name} (--map-archive names the archive it is in)")
    ota = ota[0].decode("latin-1")
    seats = max(p["slot"] for p in s["players"]) + 1
    starts = len(set(re.findall(r"(?i)StartPos(\d+)", ota)))
    if starts < seats:
        die(f"{s['map']} has {starts} start positions; the scenario seats {seats}")
    section = units_section(exp["units"], mod.get("units_section", "units")).replace("\n", "\r\n")      # the map file is CRLF
    bodies = list(schema_bodies(ota))
    own = re.compile(rf"(?i)\[(units|{re.escape(mod.get('units_section', 'units'))})\]")
    if not bodies or any(own.search(ota[b:e]) for b, e in bodies):
        die(f"{s['map']}: no [Schema] block, or one with [units] of its own already")
    for b, e in reversed(bodies):
        ota = ota[:e] + section + ota[e:]
    (g / "maps").mkdir(exist_ok=True)
    for ext, data in (("ota", ota.encode("latin-1")), ("tnt", tnt[0])):
        f = g / "maps" / f"{SCENARIO_MAP}.{ext}"
        f.unlink(missing_ok=True)
        f.write_bytes(data)
    if mod.get("packed_maps"):
        sys.path.insert(0, str(HERE))
        import hpipack
        tree = {}
        for ext in ("ota", "tnt"):
            hpipack.insert(tree, f"maps/{SCENARIO_MAP}.{ext}", (g / "maps" / f"{SCENARIO_MAP}.{ext}").read_bytes())
        ufo = g / "tadr-scenario.ufo"
        ufo.unlink(missing_ok=True)
        ufo.write_bytes(hpipack.build(tree))
    if s["unit_limit"] is not None:
        set_unit_limit(g / mod["options"], s["unit_limit"])
    reg_import(inst, [f"[{t['regkey']}]", f'"NumSkirmishPlayers"=dword:{seats:08x}'])
    cmd_launch(argparse.Namespace(name=a.name, headless=a.headless, dll=None, map=SCENARIO_MAP,
                                  speed=a.speed, player=tc._scn_player_flags(s), timeout=120, json=False))
    on = lambda v, yes, no: None if v is None else (yes if v else no)   # noqa: E731
    cmd_skirmish(argparse.Namespace(
        name=a.name, timeout=a.timeout, step=3.0, location="fixed", los=s["los"],
        mapping=on(s["mapping"] if s["mapping"] is not None else True, "mapped", "unmapped"),
        difficulty=s["difficulty"], commander=on(s["commander_death"], "ends", "continues")))
    want = {p["slot"]: sum(u["owner"] == p["slot"] for u in exp["units"]) for p in s["players"]}
    got = spawn_counts(inst)
    rows = [(seat, n, *got.get(seat, (0, 0))) for seat, n in sorted(want.items()) if n]
    print(f"{exp['name']}: {exp['counts']['units']} units on {s['map']}")
    for seat, n, spawned, noslot in rows:
        print(f"  seat {seat}: {spawned} of {n} spawned" + (f", {noslot} with no free slot" if noslot else ""))
    skipped = not_carried(exp)
    if skipped:
        print("not carried by TADR's [units]: " + ", ".join(skipped))
    short = [r for r in rows if r[2] != r[1]]
    if short:
        die(f"{len(short)} seat(s) did not get the units the scenario gives them")


def cmd_quit(a):
    """End the game the way quitting does (the pipe's exit_game), so every module's Shutdown()
    writes its last lines, then clean up what launch started. No reply comes: the pipe closes."""
    inst = Inst(a.name)
    p = Pipe(inst)
    p.f.write("exit_game\n")
    p.f.flush()
    deadline = time.monotonic() + a.timeout
    while game_pids(inst) and time.monotonic() < deadline:
        time.sleep(0.5)
    ended = not game_pids(inst)
    _stop(inst)
    if not ended:
        die(f"{a.name}: the game did not exit within {a.timeout}s; stopped it")
    print(f"quit {a.name}")


def cmd_log(a):
    log = Inst(a.name).gamedir / "tdrawlog.txt"
    if not log.exists():
        die("no tdrawlog.txt yet")
    pat = re.compile(a.grep) if a.grep else None
    lines = [l.rstrip() for l in log.read_text(errors="replace").splitlines()]
    lines = [l for l in lines if not pat or pat.search(l)]
    print("\n".join(lines[-a.tail:] if a.tail else lines))


def cmd_status(a):
    inst = Inst(a.name)
    st = inst.run_state()
    res = {"name": a.name, "running": bool(game_pids(inst)), "pipe": inst.sock.exists(), **st}
    if res["pipe"]:
        res["progress"] = Pipe(inst).progress()
    print(json.dumps(res, indent=2))


def _stop(inst: Inst):
    st = inst.run_state()
    subprocess.run(["wineserver", "-k"], env=inst.env(), capture_output=True)
    if alive(st.get("broker"), "_broker"):
        os.kill(st["broker"], 15)
    if alive(st.get("xvfb"), "Xvfb"):
        os.kill(st["xvfb"], 15)
    inst.sock.unlink(missing_ok=True)


def cmd_stop(a):
    inst = Inst(a.name)
    inst.tadr()
    _stop(inst)
    print(f"stopped {a.name}")


def build_parser():
    p = argparse.ArgumentParser(prog="tacli tadr", description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="verb", required=True)
    c = sub.add_parser("create", help="a TADR instance (tacli create, Impure out, TADR in)")
    c.add_argument("name")
    c.add_argument("--tadr", required=True, help="a TADR checkout")
    c.add_argument("--mod", choices=sorted(MODS), default="ota", help="the game the folder holds (default ota)")
    c.add_argument("--config", help="TADR config the DLL is built with (default: the mod's)")
    c.add_argument("--dll", help="tdraw.dll to run (default: the checkout's <config>-tadr_debug_pipe build)")
    c.add_argument("--relay", help="tadrpipe.exe (default: the checkout's Release/tadrpipe build)")
    c.add_argument("--force", action="store_true")
    c.add_argument("--json", action="store_true")
    c.set_defaults(func=cmd_create)
    l = sub.add_parser("launch", help="start the game and its pipe broker")
    l.add_argument("name")
    l.add_argument("--headless", action="store_true", help="on a private Xvfb display")
    l.add_argument("--dll", help="run this tdraw.dll from now on")
    l.add_argument("--map", help="the skirmish map (SkirmishMap)")
    l.add_argument("--speed", type=int, choices=range(-10, 11), metavar="-10..10",
                   help="game speed, as the game shows it (registry gamespeed = speed + 10)")
    l.add_argument("--player", action="append", metavar="N:ctl[:side[:color[:metal[:energy[:ally]]]]]",
                   help="a skirmish seat (controller 0 off, 1 human, 2 AI; ally 5 = none); repeatable")
    l.add_argument("--timeout", type=float, default=120, help="seconds for the pipe to come up")
    l.add_argument("--json", action="store_true")
    l.set_defaults(func=cmd_launch)
    b = sub.add_parser("_broker")
    b.add_argument("name")
    b.add_argument("display")
    b.set_defaults(func=cmd_broker)
    s = sub.add_parser("skirmish", help="from the menu into the configured skirmish")
    s.add_argument("name")
    s.add_argument("--timeout", type=float, default=120)
    s.add_argument("--step", type=float, default=3.0, help="seconds between menu keys")
    for k, (_, stages) in TOGGLES.items():
        s.add_argument(f"--{k}", choices=stages, help=f"the SKIRMISH screen's {TOGGLES[k][0]} toggle")
    s.set_defaults(func=cmd_skirmish)
    n = sub.add_parser("scenario", help="play a scenario file: its units through TADR's map spawn")
    n.add_argument("name")
    n.add_argument("scenario", help="scenarios/<name>.json by name, or a path")
    n.add_argument("--map-archive", help="an archive holding the scenario's map, put in the game folder first")
    n.add_argument("--headless", action="store_true", help="on a private Xvfb display")
    n.add_argument("--speed", type=int, choices=range(-10, 11), metavar="-10..10", help="game speed")
    n.add_argument("--timeout", type=float, default=900, help="seconds from launch to in game")
    n.set_defaults(func=cmd_scenario)
    q = sub.add_parser("pipe", help="send one debug-pipe command, print its reply")
    q.add_argument("name")
    q.add_argument("command", nargs="+")
    q.set_defaults(func=cmd_pipe)
    g = sub.add_parser("log", help="tdrawlog.txt")
    g.add_argument("name")
    g.add_argument("--grep")
    g.add_argument("--tail", type=int, default=0)
    g.set_defaults(func=cmd_log)
    t = sub.add_parser("status")
    t.add_argument("name")
    t.set_defaults(func=cmd_status)
    x = sub.add_parser("quit", help="end the game cleanly (exit_game), so Shutdown() logs are written")
    x.add_argument("name")
    x.add_argument("--timeout", type=float, default=30)
    x.set_defaults(func=cmd_quit)
    k = sub.add_parser("stop", help="kill the game (no Shutdown() logs)")
    k.add_argument("name")
    k.set_defaults(func=cmd_stop)
    return p


def main(argv=None):
    a = build_parser().parse_args(argv)
    return a.func(a) or 0


if __name__ == "__main__":
    sys.exit(main())
