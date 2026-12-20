#!/usr/bin/env python3
"""tareplay -- the demo recorder's replay harness: each fixture recorded live, then checked on
puppets (research/notes/tadr-port/demo-recorder-completeness.md, *The harness*).

    tools/replay/tareplay.py run FIXTURE... [-j N] [--dll PATH] [--stock-dll PATH] [--keep]
                                            [--cover] [--out DIR | --resume DIR] [--gdi]
    tools/replay/tareplay.py list
    tools/replay/tareplay.py landing [--base main] [--check] [-j N] [--resume DIR]
                                                                      the landing tier
    tools/replay/tareplay.py broad [--release DLL] [-j N] [--resume DIR]
                                                                      the broad tier
    tools/replay/tareplay.py features [--check DIR]                   the SIM_FEATURE regions
    tools/replay/tareplay.py measure SCENARIO... [--end T] [-j N]     what each one reaches
    tools/replay/tareplay.py takeover FIXTURE [--player P] [--at T]   L, K and F alone

`landing` runs the fixtures the changed SIM_FEATURE regions name (every fixture when the
recorder's own files change) on the coverage build, plays the two-player game on both coverage
builds when the recorder, its multiplayer half or ImpAI's network play changed (the last in its
ImpAI form, multiplayer_group), checks that they reached every changed
function and records a `replay-roundtrip:` note on the commit it graded; `--check` exits 0 when
such a note covers HEAD. `broad` runs every fixture and fixtures.json's `broad` entries and names
what the tier never exercised.

`--resume DIR` goes on with a run of `run`, `landing` or `broad` an earlier sitting left in DIR,
stopped or cut short: each test group (and each two-player group) whose PASS or FAIL DIR holds
under this sitting's key is read back, a FAIL as a FAIL, and every other one is played whole
(*resuming a run*, above the Run class). The summary, the coverage check and the note read the
union; the note names the groups kept. A DIR that does not exist yet is made, and the first
sitting in it plays every group; a DIR that cannot be a folder, and a worktree with changes, are
refused before anything is selected.

`run --gdi` plays every lane with GDI (GDI_LEVER) and takes no GPU token, so the AI's fixtures
can be played while the GPU is reserved: the record, the puppets, the round trips and the seeks
of one run share the renderer, so no comparison it makes crosses two. The summary's first line
names the renderer. `landing` and `broad` play the players' renderer.

FIXTURE is a name in tools/replay/fixtures.json, or `all`. For each fixture four GameTimes are
drawn (one more for each round trip a broad entry's `trips` asks for beyond three), each T = 1 (mod 30)
-- the radar pass's step, where a seek's contact bits in any view but the recording's own, which
its own pass makes, agree at once unless something the pass read changed later in its step (O14);
a playing, a seek or a skirmish takeover in the recording's viewed player takes them from the
recording and agrees at every T -- between 301 and 0.8 x its end, from
a generator seeded by the fixture's name and HEAD, and
printed: T1 the first, T2..T4 the round trips, Tlast = T4.
An entry's `last_min` requires Tlast to reach a named completion checkpoint; it keeps late
construction events inside the live/puppet comparison on every commit's random seed. Its `first`
and `last_max` keep every point clear of its human's interface work -- a chat line typed, a
console command -- which writes the recording machine's interface state (the chat line's length,
the key ring) and nothing a puppet writes, so the images gate fails it inside [T1, Tlast]
whatever the seed: `first` puts every point after the work, `last_max` every point at or before
a GameTime ahead of the next.
Four processes, each a game of its own:

    L  live      the fixture recorded, dumps l<T1> and l<Tlast>
    P  playing   `replay play` in the recording's viewed player's perspective, dumps p<T1> and
                 p<Tlast>
    R  round     the same, dump r<T1>, `roundtrip rt<T> at <T>` for T2..T4 (frame dumps
                 rt<T>-a and rt<T>-b around a rebuild in place) and a dump rt<T>c at T + 300
    Q  seek      `replay seek T1 --recording` in a fresh process, dump q<T1>

and a fifth where fixtures.json gives the fixture `"watch": true`:

    W  watch     the playing a player starts and drives (watch_lane): from the main menu's
                 REPLAYS, Watch refuses three edited copies of the recording (another layout
                 hash; another globals hash; a map no archive has, which the Start refuses), then
                 plays it; the replay
                 HUD's speed, the in-game Options' OK with the store's gamespeed unchanged, its
                 play to pause, the trigger `hud seek T1` (the HUD's own seek entry), a row's
                 Sight and Sight again, twice, with clock and camera unchanged and the resource
                 bar's rates the viewed record's after each, Follow, Follow again and Jump, the
                 Cursors switch off and on, dump w<T1>, play to resume, Leave and Yes
                 back to the browser, and a second Watch -- every HUD control clicked in device
                 space where the game drew it (`tacli hud`)

and every check fails by name: the recording's end block, `tarec check` and `tarec lossy-check`
(L records the exact stream beside the lossy one, EXACT_LEVER); L's dumps `tarec compare
--exact`; P's, R's, Q's and W's capture dumps `tarec compare --puppet`, with --seek for the dumps
a seek precedes (q, rt<T>c, w); each round trip's line has residue 0 and `tarec compare-dumps
--seek rt<T>-a rt<T>-b` is EQUAL; W's steps each hold what they
claim; L's counts against P's `tarec compare-counts`, with --cob-exact where fixtures.json gives
the fixture `"cob": "exact"` (counts_options). Passing dumps are deleted unless --keep, and so is each
worker's tareplay-<k> instance once its lanes end, unless one of them failed or could not run
(Worker.close). A fixture with `"decline": true` launches every process with DECLINE_LEVER in its game folder, so its recording holds blocks the writer's codec
declined on a schedule, each read back like any other, and the stream codec's check fails when it
holds none.

A fixture fixtures.json gives a `takeover` runs two processes more, K after L and F after K:

    K  takeover  `replay takeover` of L's recording at T = T2, or the entry's `at`, as player P
                 (the recording's controlled player unless the entry names one) in a fresh
                 process, which records
                 timeline 1 into the same file; T is the refresh at or before the point drawn (a
                 skirmish takeover starts there, tarec.takeover_at), which REFRESH_LEVER's grid
                 makes the point itself: the window, its boxes and ErrorLog.txt watched,
                 the entry's `order` and `type` given, a dump k<T+dump>, the level ended
    F  boundary  `replay seek T-300 --timeline 1` of K's file in a fresh process, which plays
                 across the fork at T, dump f<T+300> (or at T+dump when that comes first)

and the entry's `checks`, each failing by name: judge, line, orders, ai, fork and victory
(TAKEOVER_CHECKS states each one's claim).

A fixture fixtures.json gives `"nodraw": true` plays every lane on GDI, and L under THE SHADOW
(SHADOW_LEVER; tagpu_nodraw.c), NO DRAW and the pose check: on every drawn in-play frame the
repose's selection an undrawn frame would make is compared with the units the draw itself passes
to DrawUnit, and beside no-draw every other frame L would skip draws. No-draw never runs on a
puppet, so the puppets play the recording without either. One check, failing by name: the shadow
in, frames compared with units drawn in them, none differing, and frames not drawn
(shadow_verdict).

Each worker owns one tacli instance, tareplay-<k>, pinned to an Xvfb it reserves by -displayfd,
for the whole run, and holds an exclusive lock on INSTANCES/tareplay-<k>.lock for as long: a k
another run holds is skipped, so two runs never touch each other's games. Nothing is ever stopped
by name or pattern, only by tacli on an instance this run holds, or by the PID it started.
SIGTERM or SIGINT stops the run (THE STOP): no new game starts, every worker's game and Xvfb are
stopped at once, and each worker stops them again once its own last call has returned, so the run
ends within the bounds of the calls in flight. The workers play the games, -j of them at
most; the checks run beside them on an offline pool, a fixture's as soon as its last lane ends
and the forks and rewind lanes' while those lanes play on (*the offline work*), and the summary
lists every check in the order it was asked for. Exit 0: every check passed; 1: a named
failure; 2: something could not run (and nothing failed by name).

The output folder (default ~/.local/share/ta-replay/runs/<time>, or $TAREPLAY_OUT) is outside the
repository: its logs carry absolute paths. While the run lasts its tarec-cache/ folder holds the
recordings' decoded blocks for every tarec call of the run (TAREC_CACHE, reccache.py).

Tick-driven runs default to internal game speed 20 (2x normal); --game-speed 10 selects normal
speed. The owned instance's private settings are written while stopped, before each launch.
Cost fixtures and W's speed/settings UI test use normal speed; network/timing suites have their
own speed policy.

--turbo K (default 1, 0 for none) is the DLL's test-only pacing (tagpu_replay.c, THE TURBO): K
ticks every frame from the trigger's `turbo on`, which a lane sends while its level is held, once
its dumps and round trips are armed and acknowledged. K = 1 is the batch a player at normal speed
gets: the step's once-a-batch tail makes the batching part of the result, and a fixed K makes it
the same on every run. It runs on L, P, R, F, K, X and U; not on Q, which plays one tick, nor W,
whose ticks pass only between its interface steps; never on a cost fixture, which measures the
game's own pacing (turbo_lane).

THE LAUNCH'S HOLD. The same lanes, a cost fixture's L among them, launch with the DLL's test hold
(tagpu_hold.on; tagpu_replay.c,
THE LAUNCH'S HOLD; held_lane): the level is held after its first step -- a skirmish at GameTime 1,
its scenario applied on the held frames; a playing at its first step; a seek or a takeover at
T-1 -- until the lane's `resume`, so nothing a lane arms can pass before its answer. From there a
lane acts at GameTimes, not at what a poll of the clock finds (run_to): the DLL pauses the level
at the frame visit after step T (`pause at T`), and the lane acts on the held level and resumes
it. So an L step lands on its own tick -- keys, a chat line, an order or a scenario given while
held -- as do the twin (Tlast + 30) and the end scenario (at the fixture's end); K's takeover judge
reads the units JUDGE_TICKS after T, its order and chat line are given there, and it ends at its
dump's GameTime; U's spans are ticks. A `run` step, a script that drives the game, is handed the
level held at its tick with the turbo on, advances it by exact ticks itself
(resource_regression.py, IN LOCKSTEP) and hands it back held. A step whose GameTime a script ran
past could not run, named.

No check is decided by the wall clock. A wait on a fact is bounded by ACK_S for a one-frame answer
and, while the level runs, by STALL_S of GameTime standing still (Stall): each catches a hung or
dead game, never an outcome. A peek the running game has not answered is no progress, not a
failure: a seek's rebuild, a fork crossing's among them, holds the game thread for one frame. A
wait for the level's end, given on a held tick T, is bounded at GameTime T + LEVEL_END_TICKS, where
the engine's end test has ended it (Log.wait_end); a fixture whose scenarios leave that test
disarmed is refused before a game (objective_left_off). A
seek's cost is checked on its work, never its time: the iterations it read, the units it made and
the blocks it decoded, each against the file (W1 to W3, work_verdict).

Every game gets the test render profile (TEST_RENDER): a present cap,
supersampling 1x and the Classic++ look keys off; the engine's own draw and its shadow switch
stay as a player has them.
"""
import argparse
import atexit
import fcntl
import functools
import datetime
import hashlib
import itertools
import json
import os
import queue
import random
import re
import select
import shutil
import signal
import struct
import subprocess
import sys
import threading
import time
import zlib
from concurrent.futures import Future, ThreadPoolExecutor, wait
from importlib.machinery import SourceFileLoader
from importlib.util import module_from_spec, spec_from_loader
from pathlib import Path

HERE = Path(__file__).resolve().parent
TREE = HERE.parents[1]
TACLI = TREE / "tools" / "tacli"
TAREC = HERE / "tarec.py"
SCENARIOS = TREE / "scenarios"
END_SCENARIO = SCENARIOS / "replay-end.json"
STOCK_FIXTURE = "stock-limits"          # the fixture that plays the stock-limits build
sys.path.insert(0, str(TREE / "tools"))
import talog  # noqa: E402
import stall  # noqa: E402  the bound of a wait on a running level (tools/stall.py)
import tarun  # noqa: E402  what the run is doing, for the runs viewer (tools/tarun.py)
import runlock  # noqa: E402  the machine's run lock, by declared lanes (tools/runlock.py)
import dllkey  # noqa: E402  a built DLL's hash less its link time (tools/dllkey.py)
sys.path.insert(0, str(HERE))
import tarec  # noqa: E402
import reccache  # noqa: E402
import tafeat  # noqa: E402

# Load once before workers start; reuse tacli's own prefix-based process identity check.
_CLI_SPEC = spec_from_loader("_tareplay_cli", SourceFileLoader("_tareplay_cli", str(TACLI)))
_CLI_API = module_from_spec(_CLI_SPEC)
sys.modules[_CLI_SPEC.name] = _CLI_API
_CLI_SPEC.loader.exec_module(_CLI_API)

PREFIX = "tareplay-"
UNIT_LIMIT = 500
TEST_GAME_SPEED = 20
NORMAL_GAME_SPEED = 10
TURBO = 1                       # the k --turbo defaults to: normal speed's batch, every frame
# THE TEST RENDER PROFILE: no check reads a pixel, so a test game presents at PRESENT_CAP frames a
# second (fps_limiter.c, test_present_cap) and draws without supersampling or the Classic++ look
# keys (tagpu_settings.h); `shadows`, the engine's own switch, is left as a player has it
TEST_RENDER = {"style": "custom", "assets": "0", "light": "0", "shadowres": "512", "ss": "1"}
PRESENT_CAP = 20
# A fixture fixtures.json gives `"decline": true` launches with this lever in its game folder: the
# writer's codec declines stream blocks 2, 7, 12, ... (tagpu_recorder.h, tagpu_rec_lever_init),
# and the recording must count declined blocks (codec_check)
DECLINE_LEVER = "tagpu_rec.decline"
# L and K launch with EXACT_LEVER in their game folder: the writer follows each stream block with
# the exact records it filtered (RB_EXACT), against which `tarec compare --exact` reads their dumps
# and `tarec lossy-check` the lossy stream (tagpu_reclossy.c). A fixture with a `takeover` launches
# every process with REFRESH_LEVER holding TAKEOVER_REFRESH: a skirmish takeover starts at the
# refresh at or before the GameTime asked (tagpu_replay.c, tk_bound), and every point the harness
# draws is 1 (mod 30), so on that grid the takeover, the forks and the rewind's fork start where
# they ask
EXACT_LEVER = "tagpu_rec.exact"
# A Worker with `gdi` set launches with this lever in its game folder: the GDI backend, the engine's
# own stock draw path, and no Vulkan device (tagpu_cfg.c, dd.c). The AI tools' games render so by
# default, take no GPU tokens and are compared only with other GDI games: on a Vulkan launch the game
# thread does not run engine draws that GDI runs (the unit composite, removed at attach by
# tagpu_owndraw.c; the features and effects, removed by tagpu_featown.c and tagpu_fxown.c), and that those
# draws write no simulation
# state is argued per site, not checked (research/notes/modules/impai.md)
GDI_LEVER = "tagpu_gdi.on"
# A Worker with `nodraw` set launches with this lever too: NO DRAW (tagpu_nodraw.c), a test's GDI pacing,
# accepted only beside GDI_LEVER and a turbo k. While the turbo runs, a frame whose batch was the turbo's and
# whose scoreboard could not write its rank skips DrawGameScreen and runs DrawUnit's repose of the units the
# draw would reach and what a test reads: the render-options tick, the trigger family, ImpAI's digests, the
# map's features, the publish and the roster. Screenshots and `tacli ui` then see the last drawn frame, so of
# tareplay's own lanes only a `nodraw` fixture's L sets it (THE SHADOW).
NODRAW_LEVER = "tagpu_nodraw.on"
# the launch's answer to it (tagpu_nodraw.c, tagpu_nodraw_levers and tagpu_nodraw_guard), from line 0
NODRAW_ACK = r"nodraw: (on at 0x4969CD.*|UNAVAILABLE.*|tagpu_nodraw\.on refused.*)"
# its account at each level's end (tagpu_nodraw.c, tagpu_nodraw_level_end)
NODRAW_ACCOUNT = re.compile(r"nodraw: from GameTime (\d+) to (\d+), (\d+) running frames not drawn, "
                            r"(\d+) drawn for the scoreboard, (\d+) drawn otherwise")
# THE SHADOW (tagpu_nodraw.c), on L of a fixture with `nodraw`, whose lanes all play on GDI: on every drawn
# in-play frame the repose's selection is compared with the units the draw itself passes to DrawUnit, and
# beside NO DRAW every other frame it would skip draws, so L runs undrawn frames and checks drawn ones. Its
# answer, its differences by name, its progress every 600 frames compared and its account at each level's
# end. L launches with POSE_LEVER too, the pose check's period: its lines are read by nodraweq.py, logged here
# so the group reaches the check's code.
SHADOW_LEVER = "tagpu_ndshadow.on"
POSE_LEVER = "tagpu_posecheck.on"
# The temporary sight records' cap, a test lever (tagpu_patches.c, fix_sight_cap): a simulation lever the
# recording's header names, which only the packed calibration lane sets, after `place` (tools/tasim/engrun.py,
# THE PACKED LANE). Every placement and close removes it, so no fixture's game runs under a cap it did not ask for.
SIGHTCAP_LEVER = "tagpu_sightcap.on"
# The harness's fixed seeds (tagpu_patches.c, A HARNESS'S RANDOM STREAMS): every Worker launch writes it, so every
# level a harness plays starts from fixed random states and a clearing apply seeds them from its wire's seed; the
# DLL honours it in a test launch only. A player's launch, `tacli launch --defaults` and the compatibility
# suite never write it and keep stock's seeds. close() removes it, so a launch by hand between runs plays as usual.
SEEDS_LEVER = "tagpu_seeds.on"
SHADOW_ACK = r"nodraw: (shadow on at 0x469A00.*|shadow UNAVAILABLE.*|tagpu_ndshadow\.on refused.*)"
SHADOW_COUNT = re.compile(r"nodraw: shadow (?:at|from) GameTime \d+(?: to \d+)?, (\d+) frames compared, "
                          r"(\d+) differed, (\d+) not checked, (\d+) units drawn in them")
SHADOW_DIFFERS = "nodraw: shadow DIFFERS"
REFRESH_LEVER = "tagpu_rec.refresh"
TAKEOVER_REFRESH = 30
GAMETIME = "*0x511DE8+0x38A47:4"
COB_STOP = "A unit script cannot continue safely"
TRIGGER = "tagpu_replay.trigger"
ROUND_TRIPS = 3
TAKEOVER_SPAN = 1800            # K's dump and the takeover's checks, this many ticks after T
TAKEOVER_BACK = 300             # F's seek, this many ticks before T, and its dump after it
TAKEOVER_CHECKS = {
    "judge": "the window alive with no box and no ErrorLog.txt, and at least 90 % of the units "
             "the takeover made seen JUDGE_TICKS after T",
    "line": "the takeover's line and its seek's work: no create refused, the reader started "
            "where the file says (W1), every live unit made and none left (W2), and the blocks "
            "it decoded the file's own from there (W3)",
    "orders": "the entry's `order` unit of P's moves more than 64 wu when ordered",
    "ai": "every AI seat issues fresh planner orders that reach normal dispatch during an "
          "armed TAKEOVER_SPAN window, and at least 25 % of the AI seats' mobile units move more than "
          "8 wu; construction is reported only",
    "fork": "compare-fork EQUAL, the original's bytes untouched, both timelines check, "
            "timeline 1 complete, K's dump EQUAL to timeline 1's exact stream, F's to its "
            "stream, and timeline 1's lossy-check",
    "victory": "timeline 1 ends complete with P's seat won, within TAKEOVER_SPAN of T",
}
CONTINUE = 300                  # the dump after a round trip, this many ticks on
TWIN_AFTER = 30                 # an L lane's twin, held this many ticks after Tlast
ACK_S = 60                      # a one-frame answer: an arm, a dump's line, a peek, a screen
STALL_S = 120                   # GameTime standing still this long while the level runs: a hung game
# THE LEVEL'S END. A level whose end was given while it was held at GameTime T -- the end scenario
# clearing every unit, a takeover's `+iwin` -- is torn down by GameTime T + LEVEL_END_TICKS, so a
# wait for its end is bounded there in game ticks (Log.wait_end), however slow the machine.
# DISASSEMBLED 2026-11-13 from pristine/TotalA.exe.pristine:
# - the end tests run on the controlled player's pass of the players phase 0x464F80, the tick
#   GameTime reaches its record's +0xF0, which then takes 30 more (0x46507D..0x465092): the first
#   pass after T falls at T+1..T+30;
# - a test that answers 1 (defeat 0x490360 at 0x46516D, victory 0x490230 at 0x46586F) steps the
#   countdown main+0x39239, -1 from the level's entry (0x498199): below 0 it is set to 4 (ebp,
#   0x464F99) and the pass ends (0x46518B, 0x46588D); else it is decremented, and the pass that
#   takes it below 0 sets the stop bit 2 of main+0x3923B (0x465833 by way of 0x465643 in a
#   skirmish, 0x4658B4) -- the sixth pass, 150 ticks after the first, so T+151..T+180. +IWin sets
#   the bit at once (0x416A22);
# - the in-play handler tears the level down on that bit (0x4995FC) and a frame runs at most 5
#   ticks (the scheduler's clamp 0x4953F5; the turbo's k is 1 to 5), so the level ends at most 4
#   ticks past the pass that set it.
# MEASURED 2026-11-13, a landing gate's 79 L lanes, the end scenario at T: the recorder ended at
# T+180 in 78 and T+165 in one. The margin is one more pass: it holds the frame's ticks past the
# setting pass, and a countdown misread by one pass would move the end by exactly one pass.
LEVEL_END_TICKS = 180 + 30
# A level's teardown 0x491B60, logged at its entry on the game thread (tagpu_reclaim.c,
# reclaim_teardown_pre, and the recorder's end inside it) before the shell's clock 0x44A696 can
# move GameTime again (engine/network.md, GameTime's five writers)
LEVEL_ENDED = re.compile(r"reclaim: level teardown|recorder: ended after")
SEEK_LEAD = 123                 # the reader's lead before a seek's target (tagpu_replay.c, EYE_LEAD)
JUDGE_TICKS = 240               # the takeover judge's sample, this many ticks after T: its old 4 s
                                # at speed 20
NULL_VIEWS = tuple(f"lnv{i}" for i in range(12)) + ("lnselection",)
LAUNCH_TIMEOUT = 400


def null_views(fix):
    return NULL_VIEWS + tuple(f"lnselection{i}" for i in range(len(fix.get("viewer_more", []))))


def main_checkout() -> Path:
    """tacli's instances live in the main checkout, whichever tree this tool runs from."""
    if os.environ.get("TACLI_ROOT"):
        return Path(os.environ["TACLI_ROOT"]).expanduser().resolve()
    try:
        common = subprocess.run(["git", "-C", str(TREE), "rev-parse", "--path-format=absolute",
                                 "--git-common-dir"], capture_output=True, text=True,
                                check=True).stdout.strip()
        return Path(common).parent
    except (subprocess.CalledProcessError, OSError):
        return TREE


INSTANCES = main_checkout() / "tagpu" / "instances"
PRINT = threading.Lock()
STOP = threading.Event()        # set by THE STOP: every wait gives up, no job starts
J = tarun.NULL                  # the run's journal once its games start (run_threads)

# THE STOP. SIGINT and SIGTERM end a run of games, in this order: STOP is set, so every wait gives up
# and no job starts; every live worker's game is stopped through its instance and its Xvfb by the
# Popen that started it (Worker.halt); and each worker thread, once its own call in flight has
# returned, stops them again (Worker.close). That last stop is what holds the claim: a worker's
# calls run one after another, so the game a launch in flight starts exists before its worker's
# close looks for it. The halt only makes the stop prompt. A game's keeper ends with its game
# (runlock.py, THE KEEPER), so neither stop names a keeper.
#
# The signal handler does nothing (SignalStop). Python runs a handler on the main thread between two
# bytecodes, wherever that thread is, and a signal that comes during a handler runs a second one
# inside it: a handler that takes a lock the main thread may hold -- PRINT inside say(), STOP's own
# condition -- can wait for itself forever, and one that writes can fail on a closed pipe. Either
# leaves STOP unset when the handler sets it after its line, and every worker plays on: a landing
# gate under `timeout -s INT` logged its `stopping:` line and then nothing for 6.5 min, nine games
# still running and two lanes still dumping (MEASURED 2026-11-14, the gate's console and dump times)
# [INFERRED: which of the two held the handler up]. So the C side's wakeup byte wakes a thread of
# its own, which sets STOP before anything else and runs the rest with ordinary locks.
#
# tacli runs in a session of its own (tacli()): a signal sent to the run's process group -- Ctrl-C at
# the terminal, `timeout` -- reaches this process alone, never a launch midway, whose keeper would
# then start a game nobody waits for. Once STOP is set, a new tacli call starts only to stop a game.
STOP_SIGNALS = (signal.SIGINT, signal.SIGTERM)
LIVE = {}                       # {id: worker} whose games THE STOP halts, under LIVE_LOCK
LIVE_LOCK = threading.Lock()


def say(*a):
    with PRINT:
        print(time.strftime("%H:%M:%S"), *a, flush=True)


class CouldNotRun(Exception):
    """The run could not reach the claim it checks: exit 2, not a failure of the change."""


class Failed(Exception):
    """A named failure of the change (exit 1)."""


def stopping():
    if STOP.is_set():
        raise CouldNotRun("the run was stopped")


def nap(s):
    """A sleep that a stopped run cuts short."""
    if STOP.wait(s):
        raise CouldNotRun("the run was stopped")


def _noted(signum, frame):
    """THE STOP's handler: nothing. The signal's wakeup byte is the whole message (SignalStop)."""


class SignalStop:
    """SIGINT and SIGTERM turned into a call of `on_signal(signal)` on a thread of its own (THE STOP).
    The C handler writes each signal's number to a pipe (signal.set_wakeup_fd) and the Python handler
    does nothing, so nothing runs on the interrupted main thread. The wakeup descriptor is set before
    the handlers, so no signal finds the handler without the byte. Made on the main thread, as both
    calls must be; close() puts back what it found."""

    def __init__(self, on_signal):
        self.r, self.w = os.pipe()
        os.set_blocking(self.w, False)      # the C handler must never block on a full pipe
        self.fd_before = signal.set_wakeup_fd(self.w, warn_on_full_buffer=False)
        self.before = {s: signal.signal(s, _noted) for s in STOP_SIGNALS}
        self.thread = threading.Thread(target=self._watch, args=(on_signal,), name="tareplay-stop",
                                       daemon=True)
        self.thread.start()

    def _watch(self, on_signal):
        while True:
            try:
                got = os.read(self.r, 64)
            except OSError:
                return
            if not got:
                return                      # close(): the write end is gone
            for b in got:
                if b in STOP_SIGNALS:
                    on_signal(signal.Signals(b))

    def close(self):
        for s, h in self.before.items():
            signal.signal(s, h)
        signal.set_wakeup_fd(self.fd_before)
        os.close(self.w)
        self.thread.join()
        os.close(self.r)


_SIGNALS = None                         # the process's SignalStop, from its first run_threads on


def watch_signals():
    """THE STOP armed for the rest of the process, once: a run's report after its games still stops
    by STOP rather than by an exception on the main thread."""
    global _SIGNALS
    if _SIGNALS is None:
        _SIGNALS = SignalStop(stop_run)


def unwatch_signals():
    """The handlers and the wakeup descriptor put back (for a test)."""
    global _SIGNALS
    if _SIGNALS is not None:
        _SIGNALS.close()
        _SIGNALS = None


def stop_run(signum):
    """THE STOP, on the signal's own thread: STOP first, so no failure of what follows can leave a
    worker playing on, then the line, then every live worker's game and Xvfb, all at once."""
    if STOP.is_set():
        return
    STOP.set()
    try:
        say(f"stopping on {signal.Signals(signum).name}: no new game starts; every worker's game "
            f"and Xvfb are stopped now")
    except OSError:
        pass                            # a closed output costs the line, never the stop
    with LIVE_LOCK:
        live = list(LIVE.values())
    halts = [threading.Thread(target=w.halt, name=f"halt-{w.name}", daemon=True) for w in live]
    for t in halts:
        t.start()
    for t in halts:
        t.join()


# ---- Xvfb and the instance ------------------------------------------------------------------

def xvfb_reply(fd):
    answer = b""
    deadline = time.monotonic() + 10
    while len(answer) < 32 and b"\n" not in answer:
        remaining = deadline - time.monotonic()
        if remaining <= 0 or not select.select([fd], [], [], remaining)[0]:
            break
        chunk = os.read(fd, 32 - len(answer))
        if not chunk:
            break
        answer += chunk
    return answer


DISPLAYS = range(300, 400)       # the test servers' range, clear of a desktop's own displays
TAKEN = threading.Lock()


def start_xvfb():
    """A server owned only once its -displayfd pipe confirms the number it bound, in :300..:399,
    skipping any number with a socket or a lock: a socket alone is not an acknowledgement, and a
    lost race leaves the number to its winner.

    -noreset: THE DISPLAY NEVER REGENERATES, so it accepts every client that connects. A default
    X server resets when its last client leaves, and a client that connects during the reset is
    dropped -- and a worker's display is left with no client between every two games, when the
    harness's lone xdpyinfo/xdotool calls come and go just as the launch's Wine processes
    connect. Wine then has no display driver: the game's CreateWindowExA fails ("no driver could
    be loaded"), and it ends with code 0 before a window (TA's "Environment Initialization
    Failed" path, 0x4B5C44). MEASURED 2026-11-12 (.data/impai/runs/launch): raw clients
    connecting while others leave, 302 of 1200 dropped by a default server, 0 of 1200 with
    -noreset; 12 instances launched 30 times each beside three such clients a display, 17 of 360
    launches ended that way on default servers (every server alive, Wine's "no driver" each
    time), 0 of 360 with -noreset. A reset also leaks one render-node descriptor in the server
    (401 after 400 lone clients)."""
    with TAKEN:
        for n in DISPLAYS:
            if Path(f"/tmp/.X11-unix/X{n}").exists() or Path(f"/tmp/.X{n}-lock").exists():
                continue
            rfd, wfd = os.pipe()
            p = subprocess.Popen(["Xvfb", f":{n}", "-displayfd", str(wfd), "-screen", "0",
                                  "1280x1024x24", "-nolisten", "tcp", "-noreset"],
                                 pass_fds=(wfd,),
                                 stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                                 start_new_session=True)
            os.close(wfd)
            try:
                answer = xvfb_reply(rfd)
            finally:
                os.close(rfd)
            if re.fullmatch(rb"\d+\n", answer) and int(answer) == n and p.poll() is None:
                p.display = f":{n}"
                return p
            stop_xvfb(p)
    raise CouldNotRun("no free X display between :300 and :399")


def stop_xvfb(p):
    p.terminate()
    try:
        p.wait(10)
    except subprocess.TimeoutExpired:
        p.kill()
        p.wait()


# tacli's own wait on an input batch is bounded at its KEYS_STALL_S + KEYS_ABANDON_S (90 s): it
# abandons a stalled batch itself, which lets its keys up. A caller's timeout under that kills
# tacli first and leaves the batch standing, so every input call keeps at least this.
INPUT_TIMEOUT = 150


def tacli(*args, timeout=180):
    """(exit code, output) of one tacli command, run in a session of its own and refused once the
    run is stopped unless it stops a game (THE STOP)."""
    if STOP.is_set() and args[0] != "stop":
        raise CouldNotRun("the run was stopped")
    r = subprocess.run([sys.executable, str(TACLI), *map(str, args)], capture_output=True,
                       text=True, timeout=timeout, start_new_session=True)
    return r.returncode, r.stdout + r.stderr


def last(text):
    lines = text.strip().splitlines()
    return lines[-1] if lines else ""



def fixture_speed(fix, default):
    """A fixture's game speed: normal for a cost fixture."""
    return NORMAL_GAME_SPEED if fix.get("cost") else default


def held_lane(fix, proc):
    """Whether a lane launches held (THE LAUNCH'S HOLD): every lane that waits on ticks, each of
    its GameTimes held (run_to) or armed in the DLL; not Q, which plays one tick, nor W, whose ticks
    pass only between its interface steps. A cost fixture's L is held too: the hold stops the level
    at its ticks and changes no step's size, and its pacing is the game's own (turbo_lane)."""
    return proc in "LPRFKXU"


def turbo_lane(fix, proc, k):
    """A lane's turbo k, 0 for none: the held lanes', except a cost fixture's, which measures the
    game's own pacing."""
    return k if k and not fix.get("cost") and held_lane(fix, proc) else 0


class Worker:
    """One tacli instance on one Xvfb, for the whole run.

    THE CAP'S REFUSALS. `caps` reads every line the games in the instance's folder log, from
    watch_caps() on, for refusals of the GPU memory cap (talog.CapWatch): it is read at each
    launch (place), each collection and each stop, so a game's lines after its last wait are read
    once the game has ended, whichever lane launched it and however often. Run.job watches each
    lane and fails it by name (cap_failure); every other tool that plays on a Worker asks
    cap_failure once its games have ended. A Log's waits fail a game at the line itself."""

    caps = None
    keep = False                        # close() leaves the instance for diagnosis (THE INSTANCE'S END)
    nodraw = False                      # the next launch skips its undrawn frames' draw (NODRAW_LEVER)
    shadow = False                      # ... checks its drawn frames' repose selection (SHADOW_LEVER)
    posecheck = False                   # ... logs its pose checks (POSE_LEVER)

    def __init__(self, out, game_speed=TEST_GAME_SPEED):
        if game_speed not in (NORMAL_GAME_SPEED, TEST_GAME_SPEED):
            raise CouldNotRun("test game speed must be 10 or 20")
        self.game_speed = game_speed
        self.turbo = 0
        self.held = False               # the next launch holds its level (THE LAUNCH'S HOLD)
        self.exact = False              # the next launch records the exact stream (EXACT_LEVER)
        self.gdi = False                # the next launch renders with GDI (GDI_LEVER)
        self.lane = None                # (fixture, lane) while a job plays, for the journal
        self.lock = None
        self.last_collection = None
        for k in range(1, 100):
            INSTANCES.mkdir(parents=True, exist_ok=True)
            f = open(INSTANCES / f"{PREFIX}{k}.lock", "w")
            try:
                fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except OSError:
                f.close()
                continue
            self.lock, self.name = f, f"{PREFIX}{k}"
            break
        if not self.lock:
            raise CouldNotRun("every tareplay-<k> instance is held by another run")
        self.out = out
        self.display_lock = threading.Lock()    # the Xvfb's one stop (stop_display)
        try:
            self.xvfb = start_xvfb()
        except BaseException:
            self.lock.close()
            raise
        self.gamedir = INSTANCES / self.name / "gamedir"
        try:
            if (INSTANCES / self.name).is_dir():
                rc, o = tacli("rm", self.name, "--force", timeout=120)
                if rc:
                    raise CouldNotRun(f"tacli rm {self.name}: {last(o)}")
            rc, o = tacli("create", self.name, "--display", self.xvfb.display, "--slot", "0",
                          timeout=300)
            if rc:
                raise CouldNotRun(f"tacli create {self.name}: {last(o)}")
            # keep 2: the prune keeps one recording besides the new one, which prune_step's
            # expectations count on (tagpu_recfile.h, THE PRUNE)
            tacli("arm", self.name, "recorder.on=keep 2")
        except BaseException:
            stop_xvfb(self.xvfb)
            self.lock.close()
            raise
        say(f"{self.name} on Xvfb {self.xvfb.display} (pid {self.xvfb.pid})")
        self.watch_caps()

    def watch_caps(self):
        """The cap's refusals read from now on (THE CAP'S REFUSALS), none read before."""
        self.caps = talog.CapWatch(self.gamedir)

    def sweep_caps(self):
        if self.caps is not None:
            self.caps.sweep()

    def cap_failure(self) -> "str | None":
        """The failure the cap's refusals since watch_caps() name, the games' last lines read; None
        when there is none."""
        return self.caps.failure() if self.caps is not None else None

    def close(self):
        """The instance stopped and left unheld. THE INSTANCE'S END: it is removed unless `keep` -- a lane on it
        failed or could not run, or the run is --keep -- since the results already hold what a passing lane
        leaves (collect); a kept one has no test lever left in its folder, so a launch by hand between runs
        plays as usual, whatever the run's games armed (ImpAI's levels and the income lever among them). The
        cap's refusals are read first: cap_failure() is asked after close(), and reads the folder's log."""
        tacli("stop", self.name, "--hard", timeout=120)
        self.hold_lever(False)
        for lever in (GDI_LEVER, NODRAW_LEVER, SHADOW_LEVER, POSE_LEVER, SIGHTCAP_LEVER, SEEDS_LEVER):
            (self.gamedir / lever).unlink(missing_ok=True)
        clear_impai_levers(self.gamedir)
        self.stop_display()
        try:
            if not self.keep:
                self.sweep_caps()
                rc, o = tacli("rm", self.name, "--force", timeout=300)
                if rc:
                    say(f"{self.name}: the instance stays: {last(o)}")
        finally:
            self.lock.close()

    def halt(self):
        """THE STOP's halt, from the signal's thread while this worker's own thread may sit in a call:
        the game stopped through the instance this run holds, then the Xvfb by the Popen that started
        it. The worker's thread stops both again in close() once its call has returned."""
        try:
            rc, detail = tacli("stop", self.name, "--hard", timeout=120)
            if rc:
                say(f"{self.name}: the stop: {last(detail)}")
        except (subprocess.TimeoutExpired, OSError) as e:
            say(f"{self.name}: the stop: {e}")
        finally:
            self.stop_display()

    def stop_display(self):
        """The Xvfb stopped and reaped once, whichever of halt() and close() comes first: the lock
        makes the second find it reaped, so it never signals a pid the first has let go."""
        with self.display_lock:
            stop_xvfb(self.xvfb)

    def stop(self, hard=False):
        if hard:
            rc, detail = tacli("stop", self.name, "--hard", timeout=120)
            if rc or self.running():
                raise CouldNotRun(f"failed game cleanup: {last(detail)}; instance still held")
            self.last_collection = None
            self.sweep_caps()
            return
        if self.last_collection:
            self.quit()
        else:
            tacli("stop", self.name, timeout=120)
        # Exit flushes coverage after its workers finish. Collect that final bitmap and log,
        # rather than the one taken while those workers were still running.
        if self.last_collection:
            rd = self.gamedir / "replays"
            for f in rd.glob("cover-*.bin") if rd.is_dir() else []:
                shutil.copy2(f, self.last_collection / f.name)
            (self.last_collection / "tagpu.log").write_text(talog.run_text(self.gamedir))
        self.sweep_caps()

    @functools.cached_property
    def instance(self):
        """tacli's Instance of this worker's instance, one for the run: it knows the game it has
        found by pid and start time and verifies both at every answer (tacli Instance.pid), so a
        relaunched game is found again and each call in between costs no process listing."""
        return _CLI_API.Instance(self.name)

    def running(self):
        return self.instance.running()

    def quit(self):
        """The game's exit hook joins its file workers; SIGTERM bypasses it."""
        if not self.running():
            return
        gui = json.loads(ui(self, "--json"))["gui"].upper()
        if gui == "ENDMSN.GUI":
            ui(self, "click", "MainMenu")
            ui_on(self, "MAINMENU.GUI", 30)
            gui = "MAINMENU.GUI"
        elif gui == "REPLAYS.GUI":
            ui(self, "click", "BACK")
            ui_on(self, "MAINMENU.GUI", 30)
            gui = "MAINMENU.GUI"
        if gui == "MAINMENU.GUI":
            rc, text = tacli("ui", self.name, "click", "EXIT", "--timeout", 5, timeout=INPUT_TIMEOUT)
            if rc and self.running():
                raise CouldNotRun(f"the main menu's exit: {last(text)}")
        elif gui in ("ARMMAIN2.GUI", "CORMAIN2.GUI", "ARMOPT.GUI"):
            if gui != "ARMOPT.GUI":
                rc, text = tacli("keys", self.name, "tab", timeout=INPUT_TIMEOUT)
                if rc:
                    raise CouldNotRun(f"the exit's options: {last(text)}")
            ui(self, "click", "EXIT")
            ui(self, "click", "EXITGAME")
            ui_on(self, "YESORNO.GUI", 30)
            # the Yes ends the process, which can take the key's release with it: the batch then
            # fails with the game gone, which is this step's success
            rc, text = tacli("keys", self.name, "y", timeout=INPUT_TIMEOUT)
            if rc and self.running():
                raise CouldNotRun(f"the exit's Yes: {last(text)}")
        else:
            raise CouldNotRun(f"no graceful exit route from {gui}")
        deadline = time.time() + 30
        while self.running():
            if time.time() >= deadline:
                raise CouldNotRun("the game did not finish its exit in 30 s")
            nap(0.2)

    def place(self, fix, dll):
        """The DLL and this fixture's content in the game folder, before a launch: every fixture's
        content files removed first, so one fixture's units never reach another's game."""
        self.sweep_caps()               # the game before this launch, read before it rotates on
        self.last_collection = None
        if self.nodraw and not (self.gdi and self.turbo):
            raise CouldNotRun("no-draw needs GDI and a turbo k (the DLL refuses tagpu_nodraw.on without them)")
        speed = fixture_speed(fix, self.game_speed)
        rc, text = tacli("registry", self.name, f"gamespeed={speed}", "--json")
        if rc:
            raise CouldNotRun(f"test game speed: {last(text)}")
        rows = json.loads(text[text.index("{"):])["values"]
        if len(rows) != 1 or rows[0]["value"] != speed or rows[0]["type"] != 4:
            raise CouldNotRun(f"test game speed was not stored as a dword: {last(text)}")
        say(f"{self.name}: game speed {speed} ({speed / NORMAL_GAME_SPEED:g}x target)"
            + (f", turbo k={self.turbo}" if self.turbo else "") + (", held" if self.held else "")
            + (", GDI" if self.gdi else "") + (", no draw" if self.nodraw else ""))
        turbo = self.gamedir / "tagpu_turbo.on"
        if self.turbo:
            turbo.write_text(f"{self.turbo}\n")
        else:
            turbo.unlink(missing_ok=True)
        self.hold_lever(self.held)
        decline = self.gamedir / DECLINE_LEVER
        if fix.get("decline"):
            decline.write_text("")
        else:
            decline.unlink(missing_ok=True)
        exact = self.gamedir / EXACT_LEVER
        if self.exact:
            exact.write_text("")
        else:
            exact.unlink(missing_ok=True)
        gdi = self.gamedir / GDI_LEVER
        gdi.unlink(missing_ok=True)     # unlinked first: a link the instance holds is never written through
        if self.gdi:
            gdi.write_text("")
        seeds = self.gamedir / SEEDS_LEVER
        seeds.unlink(missing_ok=True)   # as the GDI lever's
        seeds.write_text("")
        for lever, on, text in ((NODRAW_LEVER, self.nodraw, ""), (SHADOW_LEVER, self.shadow, ""),
                                (POSE_LEVER, self.posecheck, "300")):
            (self.gamedir / lever).unlink(missing_ok=True)  # as the GDI lever's
            if on:
                (self.gamedir / lever).write_text(text)
        refresh = self.gamedir / REFRESH_LEVER
        if fix.get("takeover"):
            refresh.write_text(f"{TAKEOVER_REFRESH}\n")
        else:
            refresh.unlink(missing_ok=True)
        self.test_render()
        shutil.copy2(dll, self.gamedir / "ddraw.dll")
        rd = self.gamedir / "replays"
        for f in rd.glob("*") if rd.is_dir() else []:
            f.unlink()
        for other in fixtures().values():
            for name in (other.get("content") or {}).get("files", []):
                (self.gamedir / name).unlink(missing_ok=True)
        clear_impai_levers(self.gamedir)
        (self.gamedir / SIGHTCAP_LEVER).unlink(missing_ok=True)
        # A cached catalogue belongs to the previous fixture's installed
        # content. The next launch must resolve its units against its own game.
        _CLI_API._cat_path(_CLI_API.Instance(self.name)).unlink(missing_ok=True)
        content = fix.get("content")
        if content:
            argv = [a.replace("{gamedir}", str(self.gamedir)) for a in content["run"]]
            if argv[0].endswith(".py"):
                argv = [sys.executable, str(TREE / argv[0])] + argv[1:]
            r = subprocess.run(argv, capture_output=True, text=True, timeout=300)
            if r.returncode:
                raise CouldNotRun(f"content {' '.join(content['run'])}: {last(r.stdout + r.stderr)}")

    def hold_lever(self, on):
        """tagpu_hold.on, read at the next launch's attach (THE LAUNCH'S HOLD)."""
        hold = self.gamedir / "tagpu_hold.on"
        if on:
            hold.write_text("")
        else:
            hold.unlink(missing_ok=True)

    def test_render(self):
        """The test render profile (TEST_RENDER) in the instance's store, with no placement
        spacing (a test group's gestures lay touching sites) and no reclaim kind (a test group's
        sweep starts at ALL), every other line kept, and the present cap's lever."""
        store = self.gamedir / "impure.cfg"
        lines = store.read_text().splitlines() if store.exists() else []
        keep = [ln for ln in lines
                if ln.partition("=")[0].strip().lower() not in (*TEST_RENDER, "placespacing", "reclaimkind")]
        store.write_text("\n".join(keep + [f"{k}={v}" for k, v in TEST_RENDER.items()]) + "\n")
        (self.gamedir / "tagpu_presentcap.on").write_text(f"{PRESENT_CAP}\n")

    def gametime(self, wait=ACK_S):
        """GameTime, read on the game thread at its next frame visit, `wait` seconds at most."""
        rc, o = tacli("peek", self.name, GAMETIME, "--json", "--timeout", wait,
                      timeout=wait + ACK_S)
        if rc:
            raise CouldNotRun(f"tacli peek: {last(o)}")
        g = int(str(json.loads(o[o.index("{"):])["peeks"][0]["value"]).split()[0])
        if self.lane:
            J.progress(*self.lane, g)
        return g

    def trigger(self, text):
        """Written whole and renamed into place: the frame visit never reads half a line."""
        trig = self.gamedir / TRIGGER
        tmp = trig.with_name(trig.name + ".tmp")
        tmp.write_text(text + "\n")
        os.replace(tmp, trig)

    def collect(self, into: Path, recordings=False):
        """The dumps (and with `recordings` the recordings) and this run's log."""
        into.mkdir(parents=True, exist_ok=True)
        self.last_collection = into
        rd = self.gamedir / "replays"
        if rd.is_dir():
            for f in (list(rd.glob("dump-*.bin")) + list(rd.glob("cover-*.bin")) +
                      (list(rd.glob("*.imprec")) if recordings else [])):
                shutil.copy2(f, into / f.name)
        (into / "tagpu.log").write_text(talog.run_text(self.gamedir))
        self.sweep_caps()


def crash_report(path: Path) -> str:
    """TA's ErrorLog.txt in one line: where the exception was and what it read or wrote."""
    try:
        text = path.read_text(errors="replace")
    except OSError:
        return "ErrorLog.txt (unreadable)"
    keep = [ln.strip() for ln in text.splitlines()
            if re.match(r"\s*(module |Access violation|ExceptionCode|Instruction pointer)", ln)]
    return "; ".join(keep[:4]) or text.strip().splitlines()[0][:200]


class Log:
    """The instance's log from a launch on, across rotation; a COB stop ends the process, and a
    crash ends every wait at once (`alive`)."""

    ALIVE_EVERY = 2.0      # s between the process checks of a wait: each asks tacli
    # s between two reads of the log in a wait. It decides how soon a wait sees its line, never
    # which line: a wait reads the lines the game wrote, in order, from its start, and returns the
    # first that matches (wait, wait_running), so a faster read sees the same line sooner. A held
    # game answers each trigger at its next frame visit (the DLL reads the trigger at most every
    # TRIGGER_MS = 10 ms, tagpu_replay.c), and a hold is five such waits, so at 0.4 s a hold cost
    # about 2 s of a bar game's wall time (MEASURED 2026-11-13, the bar's dry run: 204 holds of
    # about 2.06 s). A read costs one open of the current file (talog.Cursor._same_file), so 50
    # a second across every lane of a run stays negligible. Bounds stay in seconds: a wait's
    # timeout and Stall's STALL_S are wall time, whatever the nap.
    NAP_S = 0.02

    def __init__(self, w: Worker):
        self.w = w
        self.cursor = talog.Cursor(w.gamedir)
        self.part = ""
        self.lines = []
        self.errorlog = w.gamedir / "ErrorLog.txt"
        self.errorlog_was = self.errorlog.stat().st_mtime if self.errorlog.exists() else None
        self.seen_running = False
        self.checked = 0.0
        self.turbo = False      # `turbo on` holds on this level (turbo_engage)
        self.nodraw_on = False  # the launch acknowledged NODRAW_LEVER (nodraw_ack)
        # NO DRAW's account, summed over the launch's levels (NODRAW_ACCOUNT): {from, to, skipped, board,
        # drawn}, or None while no level has ended with one
        self.nodraw = None
        self.held = False       # a pause of hold_at's holds the level now
        self.pending = None     # the GameTime hold_at armed and the level has not reached yet
        self.hold_from = 0      # where in `lines` to look for its pause
        self.at = None          # the GameTime the level was last held at

    def alive(self):
        """Raise Failed when the game has crashed since this log began: TA wrote ErrorLog.txt
        (its exception handler, which can leave the process up behind a box), or the process
        that was running is gone. A wait would otherwise sit out its whole timeout -- up to
        half an hour -- on a game that cannot answer."""
        if self.crashed():
            self.read()
            raise Failed(f"the game crashed: {crash_report(self.errorlog)}")
        if self.exited():
            self.read()
            raise Failed("the game's process exited during a wait"
                         + (f": {self.lines[-1].strip()}" if self.lines else ""))

    def gone(self):
        """Whether the game can answer nothing more, as alive() would fail it, without raising:
        the end of a Stall's retire."""
        return self.crashed() or self.exited()

    def crashed(self):
        return self.errorlog.exists() and self.errorlog.stat().st_mtime != self.errorlog_was

    def exited(self):
        """The process that was running is gone; asked of tacli at most every ALIVE_EVERY."""
        now = time.time()
        if now - self.checked < self.ALIVE_EVERY:
            return False
        self.checked = now
        if self.w.running():
            self.seen_running = True
            return False
        return self.seen_running

    def read(self):
        got = (self.part + self.cursor.text(advance=True)).split("\n")
        self.part = got.pop()
        self.lines += got
        for ln in got:
            m = NODRAW_ACCOUNT.search(ln)
            if m:
                self.nodraw = nodraw_add(self.nodraw, m)
            if COB_STOP in ln:
                raise Failed(f"COB STOP: {ln.strip()}")
            # a refusal of the GPU memory cap fails the game: the cap is too small for it. The
            # lines after a game's last wait are read by its worker's watch (Worker.caps)
            refused = talog.cap_failure(ln)
            if refused:
                raise Failed(refused)
        return got

    def wait(self, rx, timeout, start=0):
        """The first line from index `start` on that matches, or None after `timeout` s."""
        rx = re.compile(rx)
        end = time.time() + timeout
        while True:
            for ln in self.lines[start:]:
                if rx.search(ln):
                    return ln
            start = len(self.lines)
            if time.time() >= end:
                return None
            nap(self.NAP_S)
            self.read()
            if not any(rx.search(ln) for ln in self.lines[start:]):
                self.alive()

    def wait_running(self, rx, start=0, poll=None, end_by=None):
        """The first line from index `start` on that matches, on a level that runs toward it: no
        deadline but a stall (Stall), so a loaded machine only makes it later. `poll` is called
        at every look, for a lane that watches the window meanwhile. `end_by`, (G, what): the
        level must end by GameTime G (wait_end), and fails by name when a peek reads a later one
        and the log, read after the peek's answer, shows no teardown. The peek's read, the shell
        clock that moves GameTime after a teardown and the teardown's line are all the game
        thread's, so a teardown before the read is logged before its answer: a GameTime past G
        with no teardown in the log is a level still running there. The line alone decides what
        the wait returns: the stall's reads are asked only once the wait has gone Stall.EVERY
        without it, never block a look, and one still in flight at the line is retired before the
        wait returns (tools/stall.py)."""
        rx = re.compile(rx)
        bound = Stall(self)
        while True:
            for ln in self.lines[start:]:
                if rx.search(ln):
                    bound.retire()
                    return ln
                if end_by and LEVEL_ENDED.search(ln):
                    end_by = None
            start = len(self.lines)
            if poll:
                poll()
            g = bound.check()
            if end_by and g is not None and g > end_by[0]:
                self.read()
                if not any(rx.search(ln) or LEVEL_ENDED.search(ln) for ln in self.lines[start:]):
                    raise Failed(f"the level did not end by GameTime {end_by[0]} after {end_by[1]}:"
                                 f" a peek read GameTime {g}")
                continue
            nap(self.NAP_S)
            self.read()
            if not any(rx.search(ln) for ln in self.lines[start:]):
                self.alive()

    def wait_end(self, rx, start=0, poll=None, after="the end scenario"):
        """`rx` from index `start` on, on a level whose end -- `after` -- was given while it was
        held at `self.at`: it must end by GameTime self.at + LEVEL_END_TICKS."""
        return self.wait_running(rx, start, poll, (self.at + LEVEL_END_TICKS, after))


class Stall(stall.Stall):
    """The bound of a wait on a running level (tools/stall.py) on a Log's game: STALL_S of
    GameTime standing still could not run, and the log's own test of a game that can answer
    nothing more ends a retire. Each GameTime it reads is the lane's progress in the journal."""

    def __init__(self, log):
        super().__init__(log.w.gamedir, STALL_S, CouldNotRun, log.gone, nap, Log.NAP_S)
        self.lane = log.w.lane

    def check(self):
        g = super().check()
        if g is not None and self.lane:
            J.progress(*self.lane, g)
        return g


# ---- the fixtures and the GameTimes ---------------------------------------------------------

def sources_mtime():
    """The newest modification time of what a build of the DLL reads: its sources, headers and
    the generators' lists. A run on an older DLL would grade another build."""
    d = TREE / "tagpu" / "ddraw"
    files = [f for sub in ("src", "inc") for f in (d / sub).rglob("*")
             if f.suffix in (".c", ".h") and f.name != "git.h"]   # make writes git.h at every parse
    files += [d / "replay-globals.tsv", d / "replay-layout.tsv"] + list(d.glob("*.allow"))
    return max(f.stat().st_mtime for f in files)


def fixtures():
    return json.loads((HERE / "fixtures.json").read_text())["fixtures"]


def clear_impai_levers(gamedir):
    """Every ImpAI test lever in a game folder removed, whoever wrote it: the DLL reads them at attach
    (tagpu/ddraw/src/tagpu_impai.c, THE LEVERS), so one left behind -- by a tool that plays on a worker
    and is no fixture, tools/impai/l1_run.py -- would run its checks or its budgets in the next game, and
    a fixture's own content (check_lever.py) writes them again after this. A link is removed as a link,
    never written through."""
    for lever in Path(gamedir).glob("tagpu_impai*.on"):
        lever.unlink(missing_ok=True)


REARM_SCENARIO = "replay-objective-on.json"


def scenario_objective(name):
    """The `objective` a scenario under scenarios/ sets: "on", "off" or None."""
    try:
        doc = json.loads((SCENARIOS / name).read_text())
    except (OSError, ValueError) as e:
        raise CouldNotRun(f"scenario {name}: {e}")
    return (doc.get("setup") or {}).get("objective")


def objective_left_off(name, fix):
    """Why the fixture's level would never end, or None. A lane's level ends by the engine's end
    test, which the end scenario's clear fires (LEVEL_END_TICKS); a scenario that sets `objective`
    off disarms it (tagpu_scenario.c, apply_objective), and a level with the test disarmed runs on
    with no unit at all. So the last scenario a lane applies that names the objective must arm it.
    In the order they apply: the load; the `apply` steps at or before `end`, by GameTime (`steps`,
    and U's `rewind_steps`); U's `rewind_paused`, whose GameTime the lane chooses, so it is taken
    as last when it disarms and never as the one that arms; then the end scenario. A `type` or
    `run` step that disarms it -- the console's Kill does (0x4164EF) -- is not read here; the end's
    bound in game ticks (Log.wait_end) names that one when it runs."""
    steps = [(T, a) for T, kind, a in fix.get("steps", []) + fix.get("rewind_steps", [])
             if kind == "apply" and T <= fix["end"]]
    order = [fix["load"]] + [a for _, a in sorted(steps, key=lambda st: st[0])]
    if fix.get("rewind_paused") and scenario_objective(fix["rewind_paused"]) == "off":
        order.append(fix["rewind_paused"])
    order.append(END_SCENARIO.name)
    off = None
    for sc in order:
        state = scenario_objective(sc)
        if state == "off":
            off = sc
        elif state == "on":
            off = None
    if off:
        return (f"{name}: {off} sets `objective` off and no step at or before its end "
                f"({fix['end']}) nor {END_SCENARIO.name} sets it on again, so its level would "
                f"never end: apply {REARM_SCENARIO} as a step at its end")
    return None


def refuse_unended(fixes):
    """Before a game: CouldNotRun naming every fixture of `fixes`, {name: fixture}, whose level
    would never end (objective_left_off)."""
    unended = [why for why in (objective_left_off(n, f) for n, f in fixes.items()) if why]
    if unended:
        raise CouldNotRun("; ".join(unended))


def broad_fixtures():
    """The broad tier's own entries, which no landing runs: a fixture with `trips` round trips,
    and `cost` games recorded live for the recorder's cost and the file's size alone."""
    return json.loads((HERE / "fixtures.json").read_text())["broad"]


def procs(fix):
    """The processes a fixture runs: L, P, R and Q; K and F where fixtures.json gives it a
    takeover; W where it asks for the browser's Watch."""
    return (("L", "P", "R", "Q") + (("K", "F") if fix.get("takeover") else ()) +
            (("W",) if fix.get("watch") else ()) + (("X",) if fix.get("forks") else ()) +
            (("U",) if fix.get("rewind") else ()))


def head():
    r = subprocess.run(["git", "-C", str(TREE), "rev-parse", "HEAD"], capture_output=True,
                       text=True)
    return r.stdout.strip() or "no-head"


def gametimes(name, end, h, trips=3, first=301, last_min=None, last_max=None):
    """T1 and `trips` round trips: T = 1 (mod 30) between `first` and 0.8 x end, with room for
    the dump after a round trip, sorted, from a generator seeded by the fixture and HEAD. A
    fixture's `first` puts every point after its human's interface work and its `last_max` every
    point at or before a GameTime ahead of later work (the images gate reads the recording
    machine's interface state as unlisted state, the null twin classifying only what a viewer
    does without changing the game); they move where the checks run, not what they check. Its
    `last_min` makes the last point reach a named completion checkpoint."""
    if first % 30 != 1:
        raise CouldNotRun(f"{name}: first {first} is not 1 (mod 30)")
    hi = min(int(0.8 * end), end - CONTINUE - 30)
    if last_max is not None:
        hi = min(hi, last_max)
    pool = list(range(first, hi + 1, 30))
    if len(pool) < trips + 1:
        raise CouldNotRun(f"{name}: end {end} leaves fewer than {trips + 1} GameTimes")
    rng = random.Random(int(hashlib.sha1((name + h).encode()).hexdigest()[:8], 16))
    times = sorted(rng.sample(pool, trips + 1))
    if last_min is not None:
        eligible = [t for t in pool if t >= last_min]
        if not eligible:
            raise CouldNotRun(f"{name}: end {end} leaves no GameTime at or after {last_min}")
        if times[-1] < last_min:
            times[-1] = rng.choice(eligible)
    return times


# ---- the four processes ---------------------------------------------------------------------

def arm(w, log, line, ok_rx, bad_rx, what):
    """The trigger line, then its answer: `ok_rx`, or a refusal of this very item."""
    n = len(log.lines)
    w.trigger(line)
    bad = bad_rx + rf"|{re.escape(TRIGGER)}: not understood"
    got = log.wait(f"{ok_rx}|{bad}", ACK_S, n)
    if not got or re.search(bad, got):
        raise CouldNotRun(f"{what}: {got.strip() if got else f'no answer in {ACK_S} s'}")


def turbo_engage(w, log):
    """With a turbo lane's k, `turbo on` -- after the launch acknowledged that k (tagpu_replay.c,
    THE TURBO), on the held level, after the lane's own arms: its ticks start with the `resume`.
    A no-draw lane's acknowledgement is required with it (nodraw_ack), so every path that engages
    the turbo has it."""
    if not w.turbo or log.turbo:
        return
    got = log.wait(r"turbo: (k=\d+ (at 0x49692D|UNAVAILABLE)|tagpu_turbo\.on refused.*)", ACK_S, 0)
    if not got or f"turbo: k={w.turbo} at 0x49692D" not in got:
        raise CouldNotRun(f"turbo k={w.turbo}: "
                          + (got.strip() if got else "the launch did not acknowledge its k"))
    arm(w, log, "turbo on", rf"turbo: on at GameTime \d+ \(k={w.turbo}\)", r"turbo: on refused",
        "turbo on")
    log.turbo = True
    nodraw_ack(w, log)


def nodraw_ack(w, log):
    """A no-draw lane's launch acknowledged NODRAW_LEVER: CouldNotRun unless its answer is `nodraw: on
    at 0x4969CD`, since a lane that draws every frame runs, only slower, and would say nothing."""
    if not w.nodraw or log.nodraw_on:
        return
    got = log.wait(NODRAW_ACK, ACK_S, 0)
    if not got or "nodraw: on at 0x4969CD" not in got:
        raise CouldNotRun("no-draw: " + (got.strip() if got else
                                         "the launch did not acknowledge tagpu_nodraw.on"))
    log.nodraw_on = True


def nodraw_add(acc, m):
    """NO DRAW's account `acc` (Log.nodraw, or None) with one more level's line, `m` a NODRAW_ACCOUNT
    match: the counts summed, `from` the first level's, `to` the last's."""
    g0, g1, skipped, board, drawn = (int(x) for x in m.groups())
    if acc is None:
        return {"from": g0, "to": g1, "skipped": skipped, "board": board, "drawn": drawn}
    return {"from": acc["from"], "to": g1, "skipped": acc["skipped"] + skipped,
            "board": acc["board"] + board, "drawn": acc["drawn"] + drawn}


def nodraw_share(acc) -> "float | None":
    """The undrawn share of a NO DRAW account: frames not drawn over every frame the mark armed (paused,
    held and in-game-screen frames are not armed, and draw by design); None for no account or none armed."""
    if not acc:
        return None
    n = acc["skipped"] + acc["board"] + acc["drawn"]
    return acc["skipped"] / n if n else None


HOLD_RX = r"pause: paused at GameTime (\d+) \(the launch's hold\)"


def held_start(w, log):
    """The level as THE LAUNCH'S HOLD left it (tagpu_replay.c): held, its GameTime the hold's or,
    when a seek or a takeover ran on the held frames since, the one it set. Returns it. The hold's
    line is logged at the frame visit after the first step, which every launch verb waits for or
    passes before it returns."""
    got = log.wait(rf"{HOLD_RX}|hold: (tagpu_hold\.on refused|the launch's hold UNAVAILABLE).*",
                   ACK_S, 0)
    if not got or "paused at" not in got:
        raise CouldNotRun(f"the launch's hold: {got.strip() if got else f'no line in {ACK_S} s'}")
    if not peek(w, PAUSE_WORD) & 1:
        raise CouldNotRun(f"the launch's hold: the pause bit is clear ({got.strip()})")
    log.held, log.pending, log.at = True, None, w.gametime()
    if w.lane:
        J.progress(*w.lane, log.at)
    return log.at


def hold_at(w, log, T):
    """`pause at T` armed on the held level, past where it is held (tagpu_replay.c, THE PAUSE AT
    T): the level is paused at the frame visit after step T. Returns T."""
    n = len(log.lines)
    w.trigger(f"pause at {T}")
    got = log.wait(rf"pause: (armed for GameTime {T}\b|at {T} refused: .*)", ACK_S, n)
    if not got or "armed for" not in got:
        raise CouldNotRun(f"pause at {T}: {got.strip() if got else f'no answer in {ACK_S} s'}")
    log.pending, log.hold_from = T, n
    return T


def wait_paused(w, log, T, poll=None):
    """Until the pause at T is taken: a crash, a stalled level or one that ends first stops it, as
    does `poll` (called at every look, for a lane that watches the window meanwhile)."""
    got = log.wait_running(rf"pause: (paused at GameTime {T}\s*$|at {T} not taken.*)",
                           log.hold_from, poll)
    if "paused at" not in got:
        raise CouldNotRun(f"pause at {T}: {got.strip()}")
    log.pending, log.held, log.at = None, True, T
    if w.lane:
        J.progress(*w.lane, T)


def resume(w, log):
    arm(w, log, "resume", r"pause: resumed at GameTime \d+", r"resume: refused: .*", "resume")
    log.held = False


def adopt_held(w, log, what):
    """The level a script handed back, held where it left it: the pause bit set (the hold keeper
    keeps a taken pause until `resume`) and its GameTime read on the held level."""
    if not peek(w, PAUSE_WORD) & 1:
        raise CouldNotRun(f"{what}: the level was handed back running")
    log.held, log.pending, log.at = True, None, w.gametime()
    if w.lane:
        J.progress(*w.lane, log.at)


def run_to(w, log, G, steps, poll=None):
    """The held level driven to GameTime G and held there, each step of `steps` ((T, kind, arg),
    sorted, popped as run) with T <= G run while the level is held at its T, so it lands on that
    tick whatever the pacing. A `run` step, a script, is handed the level held at its T with the
    turbo on, and hands it back held where it advanced it to; a later step whose T that passed
    could not run. The turbo goes on (a turbo lane) before the first resume. Returns the GameTime
    held."""
    while True:
        if not log.held:
            raise CouldNotRun("run_to: the level is not held")
        while steps and steps[0][0] <= log.at:
            T, kind, arg = steps.pop(0)
            if T < log.at:
                raise CouldNotRun(f"the step `{kind}` at GameTime {T} had passed: the level is "
                                  f"held at {log.at}")
            if kind == "run":
                turbo_engage(w, log)
                step(w, kind, arg)
                adopt_held(w, log, f"the script {' '.join(arg)}")
            else:
                step(w, kind, arg, log)
        if log.at >= G:
            return log.at
        T = min(steps[0][0], G) if steps else G
        hold_at(w, log, T)
        turbo_engage(w, log)
        resume(w, log)
        wait_paused(w, log, T, poll)


def arm_dump(w, log, name, T):
    arm(w, log, f"dump {name} at {T}", rf"recorder: dump {name} armed for GameTime {T}",
        _CLI_API.dump_refused_rx(name), f"dump {name} at {T}")


def cover_ask(w, log, name):
    """The coverage build's functions that ran so far, as replays/cover-<name>.bin; the DLL writes
    the file again at the level's end, with what ran after (tagpu_cover_flush)."""
    arm(w, log, f"cover {name}", rf"cover: replays\\cover-{name}\.bin: \d+ functions",
        rf"cover: .*{name}.*(refused|could not|NOT written)", f"cover {name}")


HUD_ROW_RX = re.compile(r"(\d+):(\d+)@(\d+)\.\.(\d+)/([LD])/c(\d+)(\*?)$")
HUD_STATE_RX = {
    "timelines": re.compile(r"replay: (.+?): hud state timelines (.*); axis (\d+)\.\.(\d+); span "
                            r"(\d+)\.\.(\d+); watched (\d+)\s*$"),
    "cache": re.compile(r"replay: (.+?): hud state cache serial (\d+)\s*$"),
    "rewind": re.compile(r"replay: (.+?): hud state rewind (\w+) available ([01]) span "
                         r"(\d+)\.\.(\d+) G (\d+) T (\d+)\s*$"),
    "result": re.compile(r"replay: (.+?): hud state result (\d+) (\w+) op (-?\d+) "
                         r"(ok|refused): (.*?)\s*$"),
}


def hud_state_parse(lines):
    """The four lines of the trigger's `hud state` (tagpu_replay.c, the trigger) as a dict, or
    None when one is missing: `name`; `timelines`, a row dict each (id, parent, fork_at, last,
    live, controlled, on_chain), [] for `none`; `axis` and `span` as (first, last); `watched`;
    `cache`, the timelines' serial; `rewind` (state, available, span, G, T); `result` (serial,
    kind, op, ok, why). The last of each line counts."""
    got = {}
    for ln in lines:
        for key, rx in HUD_STATE_RX.items():
            m = rx.search(ln)
            if m:
                got[key] = m
    if len(got) != len(HUD_STATE_RX):
        return None
    t, r, q = got["timelines"], got["rewind"], got["result"]
    rows = []
    if t[2] != "none":
        for text in t[2].split(" "):
            m = HUD_ROW_RX.match(text)
            if not m:
                return None
            rows.append({"id": int(m[1]), "parent": int(m[2]), "fork_at": int(m[3]),
                         "last": int(m[4]), "live": m[5] == "L", "controlled": int(m[6]),
                         "on_chain": m[7] == "*"})
    return {"name": t[1], "timelines": rows, "axis": (int(t[3]), int(t[4])),
            "span": (int(t[5]), int(t[6])), "watched": int(t[7]), "cache": int(got["cache"][2]),
            "rewind": {"state": r[2], "available": r[3] == "1", "span": (int(r[4]), int(r[5])),
                       "G": int(r[6]), "T": int(r[7])},
            "result": {"serial": int(q[2]), "kind": q[3], "op": int(q[4]), "ok": q[5] == "ok",
                       "why": q[6]}}


def hud_state(w, log):
    """What the HUD's recorder calls answer now (tagpu_replay.h, THE HUD'S RECORDER CALLS),
    through the trigger's `hud state`: hud_state_parse's dict. The result line is the last of the
    four the frame visit logs."""
    n = len(log.lines)
    w.trigger("hud state")
    if not log.wait(r"hud state result ", ACK_S, n):
        raise CouldNotRun(f"hud state: no answer in {ACK_S} s")
    got = hud_state_parse(log.lines[n:])
    if got is None:
        raise Failed(f"hud state: lines not understood: {log.lines[n:]}")
    return got


# The lines that end a playing (tagpu_replay.c, iteration_read and sk_back): past one the level
# runs on with its units stopped, so a stall never comes, and the DLL answers no GameTime armed
# beyond it.
PLAYING_STOPPED = (r"replay: .* (played to its end at|cannot be read on from|cannot be read back "
                   r"to) GameTime \d+")


def after_line(lines, line, start):
    """The index just past `line`, which a wait returned from `lines` at `start` or later: where
    a wait for what follows it begins."""
    return lines.index(line, start) + 1


def wait_playing(log, rx, what, start):
    """The first line from `start` on that matches `rx`, on a playing that runs toward it, or the
    playing's end before it: the line that ends the playing is the bound of a wait for a GameTime
    armed on it. A recording that ends first could not run the check; one that cannot be read on
    fails it."""
    got = log.wait_running(rf"(?:{rx})|{PLAYING_STOPPED}", start)
    if re.search(rx, got):
        return got
    line = got[got.index("replay:"):].strip()
    if "played to its end" in got:
        raise CouldNotRun(f"{what}: the recording ended before it: {line}")
    raise Failed(f"{what}: the playing stopped before it: {line}")


def wait_dumps(log, names, running=False, playing=None):
    """Every named dump taken, or the first that will not be: on a level that runs toward them
    (`running`), bounded by a stall alone, and on a playing begun at the log's line `playing` by
    its end as well (wait_playing); else already taken, each line a frame's answer."""
    for name in names:
        written = _CLI_API.dump_written_rx(name)
        rx = f"{written}|{_CLI_API.dump_refused_rx(name)}"
        if running and playing is not None:
            got = wait_playing(log, rx, f"dump {name}", playing)
        else:
            got = log.wait_running(rx) if running else log.wait(rx, ACK_S)
        if not got or not re.search(written, got):
            raise CouldNotRun(f"dump {name}: {got.strip() if got else f'not taken in {ACK_S} s'}")


def resolve(arg, roster):
    if isinstance(arg, list):
        kind, rank = arg
        units = [u for u in roster if u["type"].upper() == kind and u["engine_index"]]
        if rank >= len(units):
            raise CouldNotRun(f"order: no {kind} of rank {rank} ({len(units)} in the roster)")
        return str(units[rank]["engine_index"])
    return str(arg)


def step(w, kind, arg, log=None):
    """One fixture step on the held level. Each returns once the game has acknowledged it: an
    apply or an order by the applier's line, keys by the engine's consumption of the events."""
    if kind == "apply":
        rc, o = tacli("scenario", "apply", w.name, SCENARIOS / arg, timeout=300)
        if rc:
            raise CouldNotRun(f"apply {arg}: {last(o)}")
    elif kind == "keys":
        rc, o = tacli("keys", w.name, *arg, timeout=INPUT_TIMEOUT)
        if rc:
            raise CouldNotRun(f"keys {arg}: {last(o)}")
    elif kind == "type":
        # the chat line: one return opens it, the characters, return sends it. Each call returns
        # once the engine has consumed its events, so the opening return is handled before a
        # character is posted. A space goes as the `space` key: `char: ` is no token the input
        # layer types (tacli, _ui_text_tokens). The sending return is the chat GUI's TALK
        # submission (0x493BF0), which calls a `+` line's typed command 0x417B50 and the message's
        # 0x463E50 before it returns (DISASSEMBLED, the engine map); that the consumption the call
        # waits for is that dispatch is [INFERRED]. So the line has acted when it returns.
        for tokens in (["return"], ["space" if c == " " else f"char:{c}" for c in arg],
                       ["return"]):
            rc, o = tacli("keys", w.name, *tokens, timeout=INPUT_TIMEOUT)
            if rc:
                raise CouldNotRun(f"type {arg!r}: tacli keys {' '.join(tokens)}: {last(o)}")
    elif kind == "order":
        # the units by rank in a roster logged after every step before this one was acknowledged
        # (roster_after), never the newest dump, which a fast level can have logged before the
        # scenario's units existed; `tacli order` returns once the applier says the order was
        # issued, on the held level
        if log is None:
            raise CouldNotRun("order: a step that names units needs the lane's log")
        log.read()
        kind_, rank = arg["unit"]
        roster = roster_after(log, len(log.lines), f"order {kind_} {rank}")
        unit = resolve([kind_, rank], roster)
        argv = [resolve(a, roster) for a in arg["args"]]
        rc, o = tacli("order", w.name, argv[0], *argv[1:], "--unit", unit, "--expect", kind_,
                      timeout=ACK_S)
        if rc:
            raise CouldNotRun(f"order {kind_} {rank} {' '.join(argv)}: {last(o)}")
    elif kind == "run":
        # A fixture's assertions use the same native input path as a player.
        # They fail the live lane before state equality could bless a no-op. No wall bound: a
        # script advances the level by ticks it asks for, and each of its waits is bounded by
        # its own answer (resource_regression.py, IN LOCKSTEP), so a loaded machine makes it
        # slower and a hung game fails it.
        argv = [a.replace("{instance}", w.name).replace("{gamedir}", str(w.gamedir))
                for a in arg]
        if argv[0].endswith(".py"):
            argv = [sys.executable, str(TREE / argv[0])] + argv[1:]
        r = subprocess.run(argv, cwd=TREE, capture_output=True, text=True)
        if r.returncode:
            raise Failed(f"fixture assertion {' '.join(arg)}: {last(r.stdout + r.stderr)}")
        say(last(r.stdout))
    else:
        raise CouldNotRun(f"a step of kind {kind!r}")


def keys(w, *tokens):
    """`tacli keys`, which returns once the engine has consumed every event; a failure is the
    run's, named."""
    rc, o = tacli("keys", w.name, *tokens, timeout=INPUT_TIMEOUT)
    if rc:
        raise CouldNotRun(f"tacli keys {' '.join(tokens)}: {last(o)}")


def twin(w, log, fix):
    """The null twin (tarec images-gate), on the level the lane holds: frame dump ln1; then what
    the viewer does without changing the game -- the arrow keys each held until the eye moves, one
    wheel notch in and out at the map's centre, the cursor over the map and over the panel, the
    in-game menu (Tab) opened -- and frame dump ln2. GameTime must not move between them. The
    menu's OK then closes it; the hold keeper (tagpu_replay.c) keeps the level held through it,
    so the twin ends held where it began."""
    g1 = w.gametime()
    n = len(log.lines)
    w.trigger("dump ln1 now")
    if not log.wait(_CLI_API.dump_written_rx("ln1"), ACK_S, n):
        raise CouldNotRun(f"the twin: frame dump ln1 not taken in {ACK_S} s")
    # Sample clicks, cursor positions and camera positions while the world is
    # paused: returning to the same eye or coordinate would hide these viewer
    # writes from a two-image observation. A click is two entries of the
    # mouse-button ring, its press and its release, so whole clicks move the
    # read index by even steps only and never sample its low bit. The ring's
    # indices and the GUI's copy of the event do not rest on this sampling:
    # they are `leave` rows of replay-globals.tsv (mousehead, mousetail,
    # guimsg, guidblclick, guipopwparam).
    tacli("arm", w.name, "menu.open")
    try:
        rc, o = tacli("ui", w.name, "wait", "--gui", "RENDER.GUI", "--timeout", ACK_S,
                      timeout=ACK_S + 30)
        if rc:
            raise CouldNotRun(f"the twin: Impure options did not open: {last(o)}")
        rc, o = tacli("ui", w.name, "--json")
        if rc:
            raise CouldNotRun(f"the twin: Impure options could not be read: {last(o)}")
        gui = json.loads(o)
        labels = [g for g in gui["gadgets"] if g["type"] == "label" and g["active"]]
        if not labels:
            raise CouldNotRun("the twin: Impure options has no inert labels to sample")
        width, height = gui["surface"]
        rc, o = tacli("peek", w.name, "*0x511DE8+0x1422b", "*0x511DE8+0x1422f",
                      "--json", "--timeout", ACK_S, timeout=2 * ACK_S)
        if rc:
            raise CouldNotRun(f"the twin: map dimensions: {last(o)}")
        map_width, map_height = [int(p["value"].split()[0]) for p in json.loads(o)["peeks"]]
        points = ((0, 0), ((1 << (width.bit_length() - 1)) - 1,
                           (1 << (height.bit_length() - 1)) - 1), (width - 1, height - 1))
        for i, name in enumerate(NULL_VIEWS[:-1]):
            x, y = labels[i % len(labels)]["click"]
            keys(w, f"pclick:{x},{y}")
            # Click injection returns the pointer to screen centre. A separate
            # move and its native GUI echo establish the coordinate in this view:
            # the GUI pump copies the event when it runs, before the move is
            # acknowledged (tagpu_input.c), so one read after the call is the echo.
            x, y = points[i % len(points)]
            keys(w, f"pmove:{x},{y}")
            rc, o = tacli("peek", w.name, "*0x511DE8+0x555", "*0x511DE8+0x559",
                          "*0x511DE8+0x565", "--json", "--timeout", ACK_S, timeout=2 * ACK_S)
            if rc:
                raise CouldNotRun(f"the twin: native mouse echo: {last(o)}")
            event = [int(p["value"].split()[0]) for p in json.loads(o)["peeks"]]
            if event != [x, y, 0x200]:
                raise CouldNotRun(f"the twin: mouse event {event} after pmove:{x},{y}, "
                                  f"wanted {[x, y, 0x200]}")
            # The engine clamps these eyes to the map. The views are observations,
            # not assertions about the camera's permitted range.
            tacli("eye", w.name, i * map_width // (len(NULL_VIEWS) - 2),
                  i * map_height // (len(NULL_VIEWS) - 2))
            n = len(log.lines)
            w.trigger(f"dump {name} now")
            if not log.wait(_CLI_API.dump_written_rx(name), ACK_S, n):
                raise CouldNotRun(f"the twin: frame dump {name} not taken")
            if w.gametime() != g1:
                raise CouldNotRun("the twin: GameTime moved during the viewer samples")
    finally:
        # disarmed on every way out: an armed panel opens in every later game on this instance,
        # and no exit route leaves RENDER.GUI
        tacli("arm", w.name, "menu.open=off")
    selections = [("lnselection", fix.get("viewer"))] + [
        (f"lnselection{i}", command) for i, command in enumerate(fix.get("viewer_more", []))]
    for name, command in selections:
        if command:
            step(w, "run", command)
        n = len(log.lines)
        w.trigger(f"dump {name} now")
        if not log.wait(_CLI_API.dump_written_rx(name), ACK_S, n):
            raise CouldNotRun("the twin: selection frame dump not taken")
        if w.gametime() != g1:
            raise CouldNotRun("the twin: GameTime moved during the selection view")
    # The arrows, each held across frames: `tacli keys` returns once the engine has consumed a
    # batch, and the next batch is taken at a later trigger tick, so the scroll poll 0x41CE90
    # (called at 0x496976, on held frames too) sees each key down. Whether the camera then moves
    # is not the twin's to ask: the poll's step is ScrollSpeed (main+0x1434D) times main+0x38A3F,
    # the 30-Hz ticks the scheduler 0x495230 last measured between two frames (0x495243), and a
    # held frame skips the scheduler (0x496926), so a level paused after a frame shorter than a
    # 30-Hz tick keeps 0 and no arrow scrolls it (DISASSEMBLED; MEASURED 2026-10-09: c2-weapon-keys
    # held at 301 under the turbo read 0 there and its eye stood still, without the turbo 1 and
    # it scrolled). The camera's positions are the views' above. The wheel's tween (250 ms) is
    # time the view moves in, and a shorter one only adds presentation bits
    for key in ("up", "down", "left", "right"):
        keys(w, f"down:{key}")
        keys(w, f"up:{key}")
    keys(w, "pmove:512,384")
    keys(w, "wheel:+1")
    nap(0.8)
    keys(w, "wheel:-1")
    nap(0.8)
    keys(w, "pmove:700,500")
    keys(w, "pmove:60,300")
    # the in-game menu is Tab (ARMOPT.GUI): ln2 is taken with it open; Esc does nothing
    keys(w, "tab")
    rc, o = tacli("ui", w.name, "wait", "--gui", "ARMOPT.GUI", "--timeout", ACK_S,
                  timeout=ACK_S + 30)
    if rc:
        raise CouldNotRun(f"the twin: the in-game menu did not open: {last(o)}")
    n = len(log.lines)
    w.trigger("dump ln2 now")
    if not log.wait(_CLI_API.dump_written_rx("ln2"), ACK_S, n):
        raise CouldNotRun(f"the twin: frame dump ln2 not taken in {ACK_S} s")
    if w.gametime() != g1:
        raise CouldNotRun("the twin: GameTime moved between its dumps")
    rc, o = tacli("ui", w.name, "click", "OK", timeout=INPUT_TIMEOUT)
    if rc:
        raise CouldNotRun(f"the twin: the in-game menu's OK: {last(o)}")
    # closed: the screen under it is the world's, or a selected unit's build menu over it
    until_fact(w, lambda: json.loads(ui(w, "--json"))["gui"].upper() != "ARMOPT.GUI",
               "the twin: the in-game menu did not close")
    adopt_held(w, log, "the twin's OK")
    if log.at != g1:
        raise CouldNotRun(f"the twin: the menu's OK let the level run from {g1} to {log.at}")


def until_fact(w, fact, message):
    """Until `fact()` holds on a game that answers: a frame's answer, ACK_S at most."""
    end = time.monotonic() + ACK_S
    while not fact():
        if time.monotonic() >= end:
            raise CouldNotRun(f"{message} in {ACK_S} s")
        nap(0.1)


def live(w, fx, Ts, out):
    """L: the fixture recorded, dumps l<T1> and l<Tlast>; returns the recording's path. The level
    starts held at GameTime 1 with its scenario applied (THE LAUNCH'S HOLD)."""
    fix = fx["fix"]
    w.place(fix, fx["dll"])
    if fix.get("preflight"):
        # a native assertion with launches of its own, paced by the game and its own Pause key:
        # they run unheld, and the recording's launch after them is held again
        w.hold_lever(False)
        step(w, "run", fix["preflight"])
        w.hold_lever(w.held)
    los = [] if fix.get("los") == "file" else ["--los", str(fix.get("los", 0))]
    log = Log(w)
    rc, o = tacli("scenario", "load", w.name, SCENARIOS / fix["load"], "--defaults", *los,
                  "--restart", "--keep-dll", "--unit-limit", str(fix.get("unit_limit", UNIT_LIMIT)),
                  timeout=LAUNCH_TIMEOUT)
    if rc:
        raise CouldNotRun(f"scenario load {fix['load']}: {last(o)}")
    got = log.wait(r"recorder: (recording|not recording|FAILED)", ACK_S)
    if not got or "recorder: recording" not in got:
        raise CouldNotRun(f"the recorder: {got.strip() if got else f'no line in {ACK_S} s'}")
    held_start(w, log)
    steps = sorted(fix.get("steps", []), key=lambda st: st[0])
    names = [f"l{Ts[0]}", f"l{Ts[-1]}"] if Ts else []
    for name, T in zip(names, (Ts[0], Ts[-1]) if Ts else ()):
        arm_dump(w, log, name, T)
    if Ts:
        run_to(w, log, Ts[-1] + TWIN_AFTER, steps)
        wait_dumps(log, names)
        twin(w, log, fix)
    run_to(w, log, fix["end"], steps)
    if fx["cover"]:
        cover_ask(w, log, "L")
    n = len(log.lines)
    rc, o = tacli("scenario", "apply", w.name, END_SCENARIO, timeout=300)
    if rc:
        raise CouldNotRun(f"apply {END_SCENARIO.name}: {last(o)}")
    resume(w, log)
    for rx in (r"recorder: ended after", r"recorder: writer: .* closed"):
        log.wait_end(rx, n)
    wait_dumps(log, names)
    w.collect(out, recordings=True)
    w.stop()
    recs = sorted(out.glob("*.imprec"))
    if not recs:
        raise CouldNotRun("no .imprec in the live run's replays folder")
    rec = out / f"{fx['name']}.imprec"
    recs[-1].rename(rec)
    return rec


def play(w, fx, rec, out, proc, arms, dumps, roundtrips=()):
    """P or R: `replay play` from the start, held at its first step, the dumps and round trips
    armed, then resumed and each waited for; with no dump at all (measure), the recording played
    to its end."""
    w.place(fx["fix"], fx["dll"])
    log = Log(w)
    rc, o = tacli("replay", "play", w.name, rec, "--defaults", "--restart", "--keep-dll",
                  "--perspective", fx["viewed"], timeout=LAUNCH_TIMEOUT)
    if rc:
        raise CouldNotRun(f"replay play: {last(o)}")
    if w.held:
        held_start(w, log)
    for name, T in arms:
        arm_dump(w, log, name, T)
    for name, T in roundtrips:
        arm(w, log, f"roundtrip {name} at {T}", rf"round trip {name} armed for GameTime {T}",
            rf"round trip {name}( at {T})? refused", f"roundtrip {name} at {T}")
    n = len(log.lines)
    turbo_engage(w, log)
    if log.held:
        resume(w, log)
    lines = {}
    for name, T in roundtrips:
        got = wait_playing(log, rf"round trip {name} at {T}(: | not run)",
                           f"round trip {name} at {T}", n)
        if " not run" in got or "seek refused" in got:
            raise CouldNotRun(f"round trip {name}: {got.strip()}")
        lines[name] = got[got.index("replay:"):].strip()
    wait_dumps(log, dumps, running=True, playing=n)
    if not dumps:
        got = log.wait_running(r"replay: .* (played to its end|cannot be read on|not playing)")
        if "played to its end" not in got:
            raise CouldNotRun(f"the playing: {got.strip()}")
    if fx["cover"]:
        cover_ask(w, log, proc)
    w.collect(out)
    w.stop()
    return lines


def fresh(w, fx, rec, out, T):
    """Q: a fresh process that plays the recording from T, dump q<T>."""
    w.place(fx["fix"], fx["dll"])
    log = Log(w)
    rc, o = tacli("replay", "seek", w.name, T, "--recording", rec, "--dump", f"q{T}",
                  "--defaults", "--restart", "--keep-dll", "--perspective", fx["viewed"],
                  "--timeout", ACK_S, timeout=LAUNCH_TIMEOUT + ACK_S)
    if not rc and fx["cover"]:
        log.read()
        cover_ask(w, log, "Q")
    w.collect(out)
    w.stop()
    if rc:
        raise CouldNotRun(f"replay seek {T} --recording: {last(o)}")


def compat():
    """tacompat's window helpers, the ones the compatibility suite judges a game by"""
    sys.path.insert(0, str(TREE / "tools" / "compat"))
    import tacompat  # noqa: E402
    return tacompat


def tk_point(fx, h, player=None, at=None):
    """(T, P) of a fixture's takeover: `at`, else the entry's `at`, else T2; the entry's player,
    the recording's controlled player for "controlled", or `player`."""
    fix = fx["fix"]
    tk = fix["takeover"]
    if "at" in tk:
        a = tk["at"]
        if not isinstance(a, int) or isinstance(a, bool) or not fix.get("first", 301) <= a < fix["end"]:
            raise CouldNotRun(f"{fx['name']}: the takeover's `at` {a!r} is not a GameTime in "
                              f"[{fix.get('first', 301)}, {fix['end']})")
    T = at if at is not None else tk.get("at", fx["Ts"][1])
    P = player if player is not None else tk["player"]
    if P == "controlled":
        P = h["options"]["controlled"]
    return T, int(P)


def takeover_k(w, fx, out):
    """K: L's recording taken over at T as player P in a fresh process; the game after T is
    timeline 1 of the same file. The playing is held at its first step and the takeover runs on
    a held frame, so the level is held at T-1 when the line comes (THE LAUNCH'S HOLD), and the
    fork's recording starts with the first resume. Returns what the takeover's checks read."""
    tc = compat()
    fix, tk = fx["fix"], fx["fix"]["takeover"]
    T, P = fx["tk_T"], fx["tk_P"]
    span = tk.get("dump", TAKEOVER_SPAN)
    res = {"T": T, "P": P, "boxes": [], "errorlog": False, "gone": False}
    w.place(fix, fx["dll"])
    (w.gamedir / "ErrorLog.txt").unlink(missing_ok=True)
    log = Log(w)
    # the dump is armed on the playing before the takeover, so an entry whose level ends soon
    # after T (`dump`) takes it before the end
    dump = f"k{T + span}"
    # the seats `seatai` adds to those ImpAI played in the recording, which start fresh
    # (tagpu_impai.c, seat_fresh); none unless the entry names some
    seatai = ("--seatai", ",".join(map(str, tk["seatai"]))) if tk.get("seatai") else ()
    rc, o = tacli("replay", "takeover", w.name, fx["rec"], "--at", T, "--player", P,
                  "--dump", dump, "--dump-at", T + span, *seatai,
                  "--defaults", "--restart", "--keep-dll", "--timeout", ACK_S, "--json",
                  timeout=LAUNCH_TIMEOUT + ACK_S)
    try:
        got = json.loads(o[o.index("{"):])
    except ValueError:
        raise CouldNotRun(f"replay takeover: {last(o)}")
    if rc or not got.get("taken") or not got.get("held"):
        why = got.get("line") or got.get("not_recorded") or got.get("timeout") or last(o)
        raise CouldNotRun(f"replay takeover: {why}")
    res.update(got)
    display = int(w.xvfb.display.lstrip(":"))
    seen = set()
    t0 = time.time()

    def watch():
        """the window, its boxes and ErrorLog.txt, at every wait from the takeover's line on"""
        tc.new_boxes(display, seen, res["boxes"], t0)
        if (w.gamedir / "ErrorLog.txt").exists():
            res["errorlog"] = True
        if not any(tc.main_window(*x) for x in tc.x_windows(display)):
            res["gone"] = True
            raise Failed("K: the game's window went away")

    try:
        held = held_start(w, log)
        if held != T - 1:
            raise CouldNotRun(f"K: the takeover's level is held at GameTime {held}, not {T - 1}")
        if "ai" in tk.get("checks", []):
            import tarewind
            start, stop = T, T + TAKEOVER_SPAN
            tarewind.arm_ai(sys.modules[__name__], w, log, "takeover", start, stop)
            res["ai_window"] = [start, stop]
        if fx["cover"]:
            cover_ask(w, log, "K")
        # what Impure draws JUDGE_TICKS after T, against what the takeover made (judge): the
        # first roster header the held level publishes
        held = run_to(w, log, T + JUDGE_TICKS, [], watch)
        # the fork's first capture, the first step after the resume, came before this hold
        rx = (r"recorder: recording timeline \d+ of .* from GameTime \d+ \(parent \d+\)"
              r"|recorder: (?:FAILED )?timeline \d+ of .* is not recorded: .*")
        rec = log.wait(rx, ACK_S)
        if not rec or "is not recorded" in rec:
            raise CouldNotRun(f"K: {rec.strip() if rec else 'no recording line for the fork'}")
        res["recording"] = rec[rec.index("recorder:"):].strip()
        n = len(log.lines)
        alive = log.wait(r"^units: alive=(\d+)", ACK_S, n)
        res["alive_seen"] = int(re.search(r"alive=(\d+)", alive).group(1)) if alive else None
        res["judged_at"] = held
        if tk.get("switches"):
            rc, o = tacli("switches", w.name, *[f"{k}={'on' if v else 'off'}"
                                                for k, v in tk["switches"].items()],
                          timeout=ACK_S)
            if rc:
                raise CouldNotRun(f"switches: {last(o)}")
        if tk.get("type"):
            step(w, "type", tk["type"])
        if tk.get("order"):
            res["ordered"] = tk_order(w, P, tk["order"], takeover_roster(log, held, P))
        # a takeover that checks the victory ends by its own chat line (the entry's `type`); any
        # other, by the end scenario at its dump's GameTime and the AI window's end, as L ends
        if "victory" in tk.get("checks", []):
            # the chat line can end the level on the held frames themselves (MEASURED
            # 2026-10-08: `+iwin` did), so the resume is asked for and not waited on, and taken
            # back if no level was left to read it
            n = 0
            ender = f"its chat line {tk['type']!r}"
            log.read()
            if not any(re.search(r"recorder: ended after", ln) for ln in log.lines):
                w.trigger("resume")
            log.held = False
            log.wait_end(r"recorder: writer: .* closed", 0, watch, ender)
            (w.gamedir / TRIGGER).unlink(missing_ok=True)
        else:
            run_to(w, log, max(T + span, res.get("ai_window", [0, 0])[1], held), [], watch)
            n = len(log.lines)
            ender = "the end scenario"
            rc, o = tacli("scenario", "apply", w.name, END_SCENARIO, timeout=300)
            if rc:
                raise CouldNotRun(f"apply {END_SCENARIO.name}: {last(o)}")
            resume(w, log)
        log.wait_end(r"recorder: writer: .* closed", n, watch, ender)
    except Failed:
        if not res["gone"]:
            raise
    w.collect(out, recordings=True)
    w.stop()
    recs = sorted(out.glob("*.imprec"))
    if not recs:
        raise CouldNotRun("no .imprec in K's replays folder")
    res["file"] = str(recs[-1])
    return res


ROSTER_ROW = re.compile(r"^\s+u\d+\s+")
ROSTER_UNIT = re.compile(r"^\s+u\d+\s+(\S+)\s+own=(\d+)\s+idx=(-?\d+)\s+"
                         r"world=\((-?\d+),(-?\d+),-?\d+\)")


def roster_after(log, start, what):
    """The units of the first whole roster dump that begins at line `start` of the log or later.
    roster_log (tagpu_packet_pub.c) writes a dump as one block on the game thread, right after the
    fill it lists, then the `units:` header; the dumps come every 5 s of wall time, held or not. A
    block that begins at `start` or later was written after every line before `start`, so its fill
    came after every game-thread line there: on a held level it lists the units as the steps those
    lines acknowledged left them. A block that began before `start` is skipped whole."""
    end = time.monotonic() + ACK_S
    i = start
    while True:
        row = log.wait(ROSTER_ROW.pattern, max(0.0, end - time.monotonic()), i)
        if not row:
            raise CouldNotRun(f"{what}: no roster dump began in {ACK_S} s")
        r = log.lines.index(row, i)
        header = log.wait(r"^units: alive=", max(0.0, end - time.monotonic()), r + 1)
        if not header:
            raise CouldNotRun(f"{what}: the roster dump begun at line {r} has no header")
        h = log.lines.index(header, r + 1)
        if r > 0 and ROSTER_ROW.match(log.lines[r - 1]):
            i = h + 1
            continue
        roster = []
        for line in log.lines[r:h]:
            m = ROSTER_UNIT.match(line)
            if m:
                roster.append({"type": m[1], "owner": int(m[2]), "engine_index": int(m[3]),
                               "world": [int(m[4]), int(m[5])]})
        return roster


def takeover_roster(log, G, P):
    """The first whole roster the level logs once it is held at G, after the takeover, never the
    loader's nor one from before the hold."""
    mark = log.wait(rf"pause: paused at GameTime {G}\s*$", ACK_S)
    if not mark:
        raise CouldNotRun(f"order: the level was not held at GameTime {G}")
    return roster_after(log, log.lines.index(mark) + 1, "order after the takeover")


def tk_order(w, P, order, roster):
    """The `order` unit of P's (type, rank) moved 300 wu east: its slot and the GameTime the held
    level stands at when the order is given, from which the `orders` check reads the timeline
    300 ticks (10 s) on."""
    kind, rank = order
    units = [u for u in roster if u["owner"] == P and u["type"].upper() == kind and
             u["engine_index"]]
    if len(units) <= rank:
        raise CouldNotRun(f"order: no {kind} of rank {rank} among player {P}'s units")
    u = units[rank]
    x, z = u["world"]
    g = w.gametime()
    rc, o = tacli("order", w.name, "move", "pos", x + 300, z, "--unit", u["engine_index"],
                  "--expect", kind, timeout=ACK_S)
    if rc:
        raise CouldNotRun(f"order move {kind}: {last(o)}")
    return {"slot": u["engine_index"], "at": g}


def takeover_f(w, fx, out):
    """F: K's file played from T-300 in timeline 1 in a fresh process, held at T-301 after its
    seek, across the fork at T, to the dump f<T+300>."""
    T, P, tl = fx["tk_T"], fx["tk_P"], fx["tk"]["timeline"]
    at = T + min(TAKEOVER_BACK, fx["fix"]["takeover"].get("dump", TAKEOVER_SPAN))
    w.place(fx["fix"], fx["dll"])
    log = Log(w)
    rc, o = tacli("replay", "seek", w.name, T - TAKEOVER_BACK, "--recording", fx["tk"]["file"],
                  "--timeline", tl, "--defaults", "--restart", "--keep-dll", "--perspective", P,
                  "--timeout", ACK_S, timeout=LAUNCH_TIMEOUT + ACK_S)
    if rc:
        w.collect(out)
        w.stop()
        raise CouldNotRun(f"replay seek {T - TAKEOVER_BACK} --timeline {tl}: {last(o)}")
    held_start(w, log)
    arm_dump(w, log, f"f{at}", at)
    n = len(log.lines)
    turbo_engage(w, log)
    resume(w, log)
    wait_dumps(log, [f"f{at}"], running=True, playing=n)
    if fx["cover"]:
        cover_ask(w, log, "F")
    w.collect(out)
    w.stop()
    return at


# ---- W: the browser's Watch and the replay HUD ---------------------------------------------

def header_rewrite(rec, dst, rebuild):
    """A copy of the recording `rec` at `dst` whose first header block's payload is
    rebuild(its payload), the block stored again with both its CRCs. A header block is always
    stored (tagpu_recfmt.h)."""
    data = Path(rec).read_bytes()
    if data[:8] != tarec.REC_MAGIC:
        raise CouldNotRun(f"{rec}: not a recording")
    head = data[8:40]
    magic, kind, flags, first, upto, _raw, packed, _crc_body, _crc_head = \
        struct.unpack("<IHHIIIIII", head)
    if magic != tarec.REC_BLOCK_MAGIC or kind != tarec.RB_HEADER:
        raise CouldNotRun(f"{rec}: no header block")
    if flags != tarec.RBF_STORED:
        raise CouldNotRun(f"{rec}: a header block with flags {flags:#x}, not stored")
    body = rebuild(bytes(data[40:40 + packed]))
    head = struct.pack("<IHHIIIII", magic, kind, flags, first, upto, len(body), len(body),
                       zlib.crc32(body))
    head += struct.pack("<I", zlib.crc32(head))
    Path(dst).write_bytes(data[:8] + head + body + data[40 + packed:])


def header_copy(rec, dst, edits):
    """A copy of the recording `rec` at `dst` whose first header block's entry of each tag of
    `edits` holds edits[tag](its bytes), of the same length: a file the reader opens, which the
    replay's own checks then judge."""
    def rebuild(raw):
        payload = bytearray(raw)
        at, found = 0, set()
        while at + 4 <= len(payload):
            t, n = struct.unpack_from("<HH", payload, at)
            if t in edits:
                new = edits[t](bytes(payload[at + 4:at + 4 + n]))
                if len(new) != n:
                    raise CouldNotRun(f"{rec}: an edit of header entry {t} changed its length")
                payload[at + 4:at + 4 + n] = new
                found.add(t)
            at += (4 + n + 3) & ~3
        if set(edits) - found:
            raise CouldNotRun(f"{rec}: no header entry {min(set(edits) - found)}")
        return bytes(payload)
    header_rewrite(rec, dst, rebuild)


def format24_copy(rec, dst, seconds):
    """A copy of the recording `rec` at `dst` with a header in format 24's shape: RT_FORMAT 24
    and RT_WALLCLOCK the start alone, a FILETIME of `seconds` since 1970 (UTC) in 8 bytes, the
    other entries as they are. This build reads it as a recording of another format with no
    recorded start (tagpu_recfmt.h)."""
    def rebuild(raw):
        out, seen = bytearray(), set()
        for t, b in tarec.entries(raw):
            if t == tarec.RT_FORMAT:
                b = struct.pack("<I", 24)
            elif t == tarec.RT_WALLCLOCK:
                b = started_at(seconds)(b)[:8]
            seen.add(t)
            out += struct.pack("<HH", t, len(b)) + b + b"\0" * (-len(b) % 4)
        if {tarec.RT_FORMAT, tarec.RT_WALLCLOCK} - seen:
            raise CouldNotRun(f"{rec}: a header without RT_FORMAT or RT_WALLCLOCK")
        return bytes(out)
    header_rewrite(rec, dst, rebuild)


def started_at(seconds):
    """An edit of RT_WALLCLOCK: the start at `seconds` since 1970 (UTC), the offset from UTC
    kept (tagpu_recfmt.h)."""
    def edit(b):
        return struct.pack("<Q", int((seconds + 11644473600) * 10 ** 7)) + b[8:]
    return edit


def other_hash(b):
    """A list's SHA-256 in hex (RT_LAYOUT, RT_GLOBALS), one digit changed: another list's."""
    s = bytearray(b)
    s[0] = ord("1") if s[0] != ord("1") else ord("2")
    return bytes(s)


def no_such_map(b):
    """The skirmish settings' map, every character of its name replaced: a map no archive has."""
    return bytes(ord("Q") if c else 0 for c in b)


SPEED_CEIL = "*0x511DE8+0x38A4B:2"     # the game speed's ceiling, which the settings save stores
SPEED_LIVE = "*0x511DE8+0x38A4D:2"
PAUSE_WORD = "*0x511DE8+0x38A51:2"     # bit 0: paused
TERRAIN = "The terrain for the selected map does not exist."    # the Start's own refusal


def peek(w, spec):
    rc, o = tacli("peek", w.name, spec, "--json", "--timeout", ACK_S, timeout=2 * ACK_S)
    if rc:
        raise CouldNotRun(f"tacli peek {spec}: {last(o)}")
    return int(str(json.loads(o[o.index("{"):])["peeks"][0]["value"]).split()[0])


def store_speed(w):
    """The game speed the player's settings hold in the instance's registry store, which the
    store rewrites on every change (tagpu_regstore.h)."""
    f = w.gamedir / "tacli-state" / "registry.txt"
    for ln in f.read_text(errors="replace").splitlines() if f.exists() else []:
        parts = ln.split("\t")
        if len(parts) == 4 and parts[1] == "gamespeed":
            return int(parts[3])
    raise CouldNotRun(f"no gamespeed in {f}")


def ui(w, *args, timeout=60):
    rc, o = tacli("ui", w.name, *args, timeout=timeout + 30)
    if rc:
        raise CouldNotRun(f"tacli ui {' '.join(map(str, args))}: {last(o)}")
    return o


def ui_on(w, gui, timeout):
    ui(w, "wait", "--gui", gui, "--timeout", timeout, timeout=timeout)


def in_world(w, timeout):
    """The base in-game screen on top again, no menu over the world."""
    deadline = time.time() + timeout
    while True:
        gui = json.loads(ui(w, "--json"))["gui"].upper()
        if gui in ("ARMMAIN2.GUI", "CORMAIN2.GUI"):
            return
        if time.time() >= deadline:
            raise CouldNotRun(f"the world: {gui} still on top after {timeout} s")
        nap(0.2)


def hud(w, *args, timeout=60):
    """`tacli hud`: the replay HUD's controls, clicked in device space where the game drew them."""
    rc, o = tacli("hud", w.name, *args, "--timeout", timeout,
               timeout=timeout + INPUT_TIMEOUT)
    if rc:
        raise CouldNotRun(f"tacli hud {' '.join(map(str, args))}: {last(o)}")
    return o


def browser_watch(w, log, row, name):
    """Row `row` of the Replays browser selected and Watch pressed; the line that judged it:
    `replay: playing <name>` or `replay: not playing <name>: <why>`. The browser names the file
    it took, which must be `name`'s: the rows are newest first, as `watch_lane` dated them."""
    n = len(log.lines)
    ui(w, "select", "RECS", f"#{row}")
    ui(w, "click", "WATCH")
    took = log.wait(r"replays: Watch \S+", ACK_S, n)
    if not took or not took.rstrip().endswith(f" {name}.imprec"):
        raise CouldNotRun(f"the browser's row {row} is not {name}.imprec: "
                          f"{took.strip() if took else f'no Watch line in {ACK_S} s'}")
    got = log.wait(rf"replay: (playing|not playing) {re.escape(name)}:", 240, n)
    if not got:
        raise CouldNotRun(f"Watch {name}: no verdict in 240 s")
    return got[got.index("replay:"):].strip()


def index_lines(rd):
    """replays\\index.dat's lines by file name (tagpu_replays.c, the index's format), the first
    line of a name as the DLL keeps it."""
    f = rd / "index.dat"
    lines = f.read_text(errors="replace").splitlines()[1:] if f.exists() else []
    out = {}
    for ln in lines:
        if "\t" in ln:
            out.setdefault(ln.split("\t", 1)[0], ln)
    return out


GONE_LINES = 1100     # more than the browser's ENT_MAX (1024, tagpu_replays.c)


def root_key(path):
    """recr_root_key's key as index.dat writes it: the root header block's crc_body and crc_head,
    the block right after the 8-byte magic, at bytes 32..40 (tagpu_recfmt.h, RecBlock)."""
    return "%08X%08X" % struct.unpack_from("<II", Path(path).read_bytes()[:40], 32)


def index_line(rd, name):
    """The index's head line, and `name`'s line split and its marks field (None for none): name
    size key started format start last end fav played map nseats seat... marks (tagpu_replays.c,
    the index)."""
    f = rd / "index.dat"
    head = f.read_text(errors="replace").split("\n", 1)[0] if f.exists() else ""
    c = index_lines(rd).get(name, "").split("\t")
    at = 12 + int(c[11]) if len(c) > 11 and c[11].isdigit() else len(c)
    return head, c, c[at] if at < len(c) else None


def keyed_line(rd, name, T, what):
    """The index's line of `name`, Failed unless the index is version 3's and the line carries
    its file's root key, the favourite and the one bookmark at T (index_line). Returns a
    summary."""
    head, c, marks = index_line(rd, name)
    ln = "\t".join(c)
    key = root_key(rd / name)
    if head != "IMPURE-REPLAYS-INDEX\t3" or len(c) < 13 or c[2] != key or c[8] != "1" or \
            marks != str(T):
        raise Failed(f"{what}: index {head!r}, line {ln!r}; expected key {key}, the favourite and "
                     f"the bookmark {T}")
    return f"key {key}, size {c[1]}, favourite, bookmark {marks}"


def watch_button(w):
    """The Replays browser's Watch button's state as `tacli ui` shows it: ok or grayed."""
    m = re.search(r"\bbutton\s+WATCH\s+\S+\s+(\S+)", ui(w))
    if not m:
        raise CouldNotRun("no WATCH button on the screen")
    return m.group(1)


BAR_MEMO = 0x37E3F                     # DrawGameScreen's resource-bar memo in main (0x468FC6)
# the memo's four rates and the player record's fields the draw re-reads them from, through the
# getters 0x464AB0, 0x464AC0, 0x464AF0, 0x464B00 (0x468F8D..0x468FBF)
BAR_RATES = ((5, 0x90), (9, 0x94), (0x11, 0x9C), (0x15, 0xA0))


def player_field(seat, off, size):
    """A peek spec for player record `seat`'s field: main+0x1B63, 0x14B a record (0x468E4B)."""
    return f"*0x511DE8+{0x1B63 + 0x14B * seat + off:#x}:{size}"


def bar_memo(w):
    """The four rates the resource-bar memo holds, as dwords, in BAR_RATES' order."""
    return tuple(peek(w, f"*0x511DE8+{BAR_MEMO + m:#x}:4") for m, _ in BAR_RATES)


def bar_rates(w, seat):
    """The resource bar of record `seat` once a draw has made it: Failed unless a frame drew it
    within ACK_S or unless the memo's four rates are the record's, bit for bit; returns the
    record's four rates as dwords. Byte 0 of the memo is the viewed record's +0x146 (0x468E6C)
    and only a draw of that record's bar writes it (0x468FEC); the previous view's record holds
    another, so its arrival is the ordering, not a delay. Paused, neither side moves after."""
    slot = peek(w, player_field(seat, 0x146, 1))
    end = time.monotonic() + ACK_S
    while peek(w, f"*0x511DE8+{BAR_MEMO:#x}:1") != slot:
        if time.monotonic() >= end:
            raise Failed(f"the HUD's Sight: no frame drew the bar of seat {seat} in {ACK_S} s")
        nap(0.2)
    shown = bar_memo(w)
    want = tuple(peek(w, player_field(seat, r, 4)) for _, r in BAR_RATES)
    if shown != want:
        raise Failed(f"the bar shows other rates under Sight on seat {seat}: "
                     f"{' '.join('%08X' % v for v in shown)} against "
                     f"{' '.join('%08X' % v for v in want)}")
    return want


def watch_hud(w, log, rec):
    """The replay HUD's row actions and switches, clicked in device space while paused: Sight on
    the first row and again (the full map), twice, with the clock and the camera unchanged and
    the resource bar's rates the viewed record's after each (bar_rates; the second visit to a
    record at the same paused GameTime is the one the engine would not re-read, and after the
    seek watch_lane makes, neither is the first); Follow, Follow again (the free camera) and Jump
    on the row of the seat the recording's human commanded (the perspective streams carry that
    seat's camera); the Cursors switch off and on. A row's buttons show while the pointer is over
    the row, which `tacli hud` hovers first. Returns two rows: the rows and switches, and the
    resource bar, which could not run when the seat's four rates equal the full map's -- a bar
    that kept the other record's rates would then pass. A visit discriminates when the memo held
    other rates than the viewed record's before its click: with the two records' rates unequal,
    the second, third and fourth visits always do (the memo held the other record's, checked bit
    for bit), and the first does when the rates the memo kept from before the seek differ from
    the seat's."""
    seats = tarec.header_only(rec)["players"]
    if not seats:
        raise CouldNotRun("the HUD's rows: no recorded seats")
    viewed = "*0x511DE8+0x2A43:1"
    viewer, tick = peek(w, viewed), w.gametime()
    eye_specs = ("*0x511DE8+0x1431F:4", "*0x511DE8+0x14323:4")
    eye = tuple(peek(w, s) for s in eye_specs)

    def device(what, key, want):
        n = len(log.lines)
        hud(w, "click", key)
        got = log.wait(want, ACK_S, n)
        if not got:
            raise Failed(f"the HUD's {what}: no line matching {want!r} in {ACK_S} s")
        return got.strip()

    # the rows are the recording header's seats in order (tagpu_replay_players)
    s0 = seats[0]["index"]
    rates, telling = {}, []
    for k, seat in enumerate((s0, viewer, s0, viewer), 1):
        held = bar_memo(w)
        n = len(log.lines)
        hud(w, "click", "sight:0")
        got = log.wait(rf"replay: sight is seat {seat} at GameTime {tick};|"
                       rf"replay: sight change to seat {seat} refused:", ACK_S, n)
        if not got or "refused:" in got or peek(w, viewed) != seat:
            raise Failed(f"the HUD's Sight: {got.strip() if got else 'no Sight reply'}")
        if w.gametime() != tick or tuple(peek(w, s) for s in eye_specs) != eye:
            raise Failed("the HUD's Sight changed the paused clock or camera")
        rates[seat] = bar_rates(w, seat)
        if held != rates[seat]:
            telling.append(f"{k} (record {seat})")

    h = tarec.header_only(rec)
    own = (h.get("options") or {}).get("controlled")
    row = next((k for k, p in enumerate(seats) if p["index"] == own), None)
    if row is None:
        raise CouldNotRun(f"the HUD's rows: the controlled seat {own} has no row")
    lines = [device("Follow", f"follow:{row}", rf"replay: [^:]+: follow seat {own}, epoch \d+"),
             device("Follow again", f"follow:{row}", r"replay: [^:]+: .*free cam"),
             device("Jump", f"jump:{row}", rf"replay: [^:]+: jump to seat {own}, epoch \d+"),
             device("Cursors off", "cursors", r"replay: overlay cursors off"),
             device("Cursors on", "cursors", r"replay: overlay cursors on")]
    if w.gametime() != tick:
        raise Failed(f"the HUD's rows: Follow, Jump or a switch moved the paused clock from {tick} "
                     f"to {w.gametime()}")
    rows = [("W: the HUD's rows and switches", PASS, f"Sight {s0}, {viewer}, {s0}, {viewer}; "
             f"GameTime {tick} and camera {eye} unchanged; " + "; ".join(lines))]
    bar = "W: the resource bar under Sight"
    if rates[s0] == rates[viewer]:
        rows.append((bar, UNRUN, f"seat {s0}'s four rates equal record {viewer}'s "
                     f"({' '.join('%08X' % v for v in rates[s0])}), so a bar that kept the other "
                     f"record's rates would pass"))
    else:
        rows.append((bar, PASS, f"the viewed record's rates at each of the four visits; those "
                     f"whose memo held other rates before the click, which discriminate: "
                     f"{', '.join(telling)}"))
    return rows


def hud_show(w):
    """The replay HUD's dump of the frame on screen, as `tacli hud show --json` gives it."""
    o = hud(w, "show", "--json")
    return json.loads(o[o.index("{"):])


def until_pick(w, state, what):
    """The HUD's dump once its picker (`pick`: 0 closed, 1 asked or seeking, 2 open) is in
    `state`: the picker moves at the fill, a frame or a seek after the click."""
    end = time.monotonic() + ACK_S
    while True:
        d = hud_show(w)
        if d["state"]["pick"]["state"] == state:
            return d
        if time.monotonic() >= end:
            raise Failed(f"{what}: the picker is {d['state']['pick']} after {ACK_S} s, not in "
                         f"state {state}")
        nap(0.2)


def lines_in_order(log, n, rxs, what):
    """Each of `rxs` matched by a line from `n` on, in that order; Failed naming the first missing."""
    log.read()
    k = n
    for rx in rxs:
        while k < len(log.lines) and not re.search(rx, log.lines[k]):
            k += 1
        if k == len(log.lines):
            raise Failed(f"{what}: no line matching {rx!r} in order after the click")
        k += 1


def watch_takeover(w, log, rec, stem, T, out, cover):
    """V-1B on the HUD's route (owner decision 1-B, snap back): the playback paused 15 ticks past a
    refresh R0, Take over seeks it back to R0 and opens the picker there, with a clickable row for
    exactly the players who still have a unit -- the rule the takeover refuses by -- and the row of
    the seat the recording's human commanded takes over at R0 itself, with no rounding, and the
    live game runs from there by itself: no key is pressed until the test's pause at R0 + 300,
    armed before the click. Then the game ends; offline the fork's first iteration is R0 and
    equals its parent's chain there (compare-fork). First, past the fixture's end scenario
    (replay-end.json: every unit gone but one AI's), the picker at a refresh RD must dim exactly
    the seats with no unit, some of them, and the takeover itself must refuse one of those at RD
    by the same word. The coverage is asked for on the fork's level, so it holds the HUD's
    takeover. Returns its checks."""
    res = []
    seg0 = tarec.file_segments(rec)[0][0]
    first = seg0["first"]
    try:
        # the fixtures record a refresh every 30 ticks: R0 is within 30 of T + 300
        R0 = tarec.refresh_at(str(rec), 0, T + 300)
    except tarec.Unreadable as e:
        raise CouldNotRun(f"the HUD's takeover: the refresh at or before {T + 300}: {e}")
    X = R0 + 15
    if X >= seg0["last"]:
        raise CouldNotRun(f"the HUD's takeover: {X} is past the recording's end {seg0['last']}")
    hud(w, "click", "play")
    try:
        until_fact(w, lambda: peek(w, PAUSE_WORD) & 1, "the HUD's pause")
    except CouldNotRun as e:
        raise Failed(str(e))
    res.append(defeated_seats(w, log, rec, stem, seg0))
    n = len(log.lines)
    w.trigger(f"hud seek {X}")
    got = log.wait(rf"replay: {re.escape(stem)}: at GameTime {X}, sought from", ACK_S, n)
    if not got:
        raise CouldNotRun(f"the HUD's seek to {X}: no line in {ACK_S} s")

    # the snap back: the picker asks, its plan rounds to R0, the playback is sought there
    n = len(log.lines)
    hud(w, "click", "takeover")
    d = until_pick(w, 2, "Take over")
    lines_in_order(log, n, [rf"replay: {re.escape(stem)}: seek to {R0} asked by the HUD",
                            rf"replay: {re.escape(stem)}: at GameTime {R0}, sought from"],
                   "Take over's snap back")
    st, keys = d["state"], {h["key"] for h in d["hits"]["at"]}
    if st["pick"]["R"] != R0:
        raise Failed(f"Take over at {X - 1}: the picker starts at {st['pick']['R']}, not the "
                     f"refresh {R0}")
    if abs(st["t"] - (R0 - 1 - first) / 30) > 1e-3:
        raise Failed(f"the picker opened with the playhead at {st['t']:.3f} s, not R0 - 1's "
                     f"{(R0 - 1 - first) / 30:.3f} s")
    rows = [(k, p["units"]) for k, p in enumerate(st["seats"])]
    wrong = [k for k, u in rows if (f"takeas:{k}" in keys) != (u != 0)]
    if wrong:
        raise Failed(f"the picker's rows {wrong}: clickable is not 'has a unit' at R0 "
                     f"(units {[u for _, u in rows]})")
    out_rows = [k for k, u in rows if u == 0]
    res.append(("W: Take over snaps back to the refresh", PASS,
                f"paused at {X - 1}, the picker opened at R0 {R0} after the HUD's seek; "
                f"{len(rows) - len(out_rows)} rows clickable, {len(out_rows)} out of the game "
                f"{out_rows} not"))

    # the controlled seat's row: the takeover at R0 itself
    seats = tarec.header_only(rec)["players"]
    own = (tarec.header_only(rec).get("options") or {}).get("controlled")
    row = next((k for k, p in enumerate(seats) if p["index"] == own), None)
    if row is None:
        raise CouldNotRun(f"the picker: the controlled seat {own} has no row")
    # the takeover ends the playing's pause and the live game runs to the test's pause at
    # R0 + 300, armed before the click: the picker holds the playback paused at R0 - 1, and
    # armed after it the running game could pass R0 + 300 first
    hold_at(w, log, R0 + 300)
    n = len(log.lines)
    hud(w, "click", f"takeas:{row}")
    got = log.wait(rf"replay: {re.escape(stem)}: taken over at GameTime {R0} as player {own}\b.*"
                   rf"timeline (\d+) \(parent 0\) is recorded from GameTime {R0}\b"
                   rf"|replay: {re.escape(stem)}: takeover (at \d+ )?refused:", ACK_S, n)
    if not got or ": taken over at GameTime" not in got:
        raise Failed(f"the picker's takeover: {got.strip() if got else f'no line in {ACK_S} s'}")
    if not got.rstrip().endswith("; the playing's pause ended"):
        raise Failed(f"the takeover left the game held: {got.strip()}")
    tl = int(re.search(r"timeline (\d+) \(parent 0\)", got).group(1))
    lines_in_order(log, n, [rf"a takeover as player {own} at GameTime {R0} waits"], "the picker's takeover")
    if any("takes over at" in ln for ln in log.lines[n:]):
        raise Failed("the picker's takeover was rounded: it asked for a GameTime that is not R0")
    res.append(("W: the picker takes over at R0", PASS, got[got.index("replay:"):].strip()))

    # 300 ticks of the fork with no input: a level the takeover left paused stands at R0 - 1 for
    # good, so the read after a stall is a fact, not a race
    try:
        wait_paused(w, log, R0 + 300)
    except CouldNotRun:
        if peek(w, PAUSE_WORD) & 1 and w.gametime() == R0 - 1:
            raise Failed(f"the takeover left the live game paused at R0 - 1 = {R0 - 1}")
        raise
    lines_in_order(log, n, [rf"replay: {re.escape(stem)}: taken over at GameTime {R0} ",
                            rf"recorder: recording timeline {tl} of .* from GameTime {R0} "
                            rf"\(parent 0\)",
                            rf"pause: paused at GameTime {R0 + 300}\s*$"],
                   "the live game after the takeover")
    res.append(("W: the live game runs from the takeover", PASS,
                f"from R0 {R0} to {R0 + 300} with no input; recording from {R0}"))
    if cover:
        cover_ask(w, log, "W")
    n = len(log.lines)
    rc, o = tacli("scenario", "apply", w.name, END_SCENARIO, timeout=300)
    if rc:
        raise CouldNotRun(f"apply {END_SCENARIO.name}: {last(o)}")
    resume(w, log)
    log.wait_end(r"recorder: writer: .* closed", n)
    if not log.wait(rf"replay: forks .*\b{re.escape(stem)}\.imprec: (done|refused):", 120, n):
        raise CouldNotRun("the fork's level did not complete its file maintenance")
    # the skirmish ends on its results screen; its MainMenu builds the main menu, over which the
    # browser the recording was watched from opens again (tagpu_replay.c, menu_built) and logs
    # its init's last line: the quit's Back is sent after it
    ui_on(w, "ENDMSN.GUI", 120)
    n = len(log.lines)
    ui(w, "click", "MainMenu")
    if not log.wait(r"replays: opened - ", 120, n):
        raise CouldNotRun("the fork's results screen did not return to the Replays browser")
    ui_on(w, "REPLAYS.GUI", ACK_S)
    out.mkdir(parents=True, exist_ok=True)
    copy = out / "W-takeover.imprec"
    shutil.copy2(fork_file(w, log), copy)
    seg = next((s for s in tarec.file_segments(copy)[0] if s["id"] == tl), None)
    if not seg or seg["fork_at"] != R0:
        raise Failed(f"the picker's fork {tl}: fork_at {seg['fork_at'] if seg else 'none'}, not R0 {R0}")
    rc, o = tarec_run("compare-fork", copy, tl)
    if rc:
        raise Failed(f"the picker's fork {tl}: compare-fork: {last(o)}")
    res.append(("W: the picker's fork", PASS, f"timeline {tl} from R0 {R0}; compare-fork: {last(o)}"))
    return res


def defeated_seats(w, log, rec, stem, seg0):
    """W's picker where seats are out of the game: paused, the playback sought 5 past the last
    refresh RD of the recording, which the end scenario has left with one AI's unit; Take over
    snaps back to RD and its clickable rows are exactly the seats with a unit, some seats having
    none; then the trigger's takeover of the first seat with none, at RD itself, is refused for
    having no unit there, the word tk_bound reads (+0x144) and the column's `out` with it. Leaves
    the playback paused with the picker closed. Returns its check."""
    try:
        RD = tarec.refresh_at(str(rec), 0, seg0["last"] - 30)
    except tarec.Unreadable as e:
        raise CouldNotRun(f"the defeated seats: the refresh at or before {seg0['last'] - 30}: {e}")
    n = len(log.lines)
    w.trigger(f"hud seek {RD + 5}")
    if not log.wait(rf"replay: {re.escape(stem)}: at GameTime {RD + 5}, sought from", ACK_S, n):
        raise CouldNotRun(f"the HUD's seek to {RD + 5}: no line in {ACK_S} s")
    hud(w, "click", "takeover")
    d = until_pick(w, 2, "Take over past the end scenario")
    st, keys = d["state"], {h["key"] for h in d["hits"]["at"]}
    if st["pick"]["R"] != RD:
        raise Failed(f"Take over at {RD + 4}: the picker starts at {st['pick']['R']}, not {RD}")
    units = [p["units"] for p in st["seats"]]
    wrong = [k for k, u in enumerate(units) if (f"takeas:{k}" in keys) != (u != 0)]
    if wrong:
        raise Failed(f"the picker's rows {wrong} at {RD}: clickable is not 'has a unit' (units {units})")
    out = [k for k, u in enumerate(units) if u == 0]
    if not out or len(out) == len(units):
        raise CouldNotRun(f"the defeated seats: at {RD} the units are {units}, not some seats out")
    hud(w, "click", "takeover")
    until_pick(w, 0, "Take over closed past the end scenario")
    P = tarec.header_only(rec)["players"][out[0]]["index"]
    n = len(log.lines)
    w.trigger(f"takeover {P} at {RD}")
    got = log.wait(rf"replay: {re.escape(stem)}: (takeover (at \d+ )?refused:|taken over at)", ACK_S, n)
    want = f"player {P} has no unit at GameTime {RD}"
    if not got or want not in got:
        raise Failed(f"the takeover of row {out[0]}, out at {RD}: "
                     f"{got.strip() if got else f'no line in {ACK_S} s'}; expected '{want}'")
    return ("W: the picker dims the seats the takeover refuses", PASS,
            f"at RD {RD}: rows {out} out (units {units}), not clickable; the takeover of player {P} "
            f"refused: {want}")


def forks_picker(w, log, T5, P):
    """X's picker on "playing 5", held at T5 (its next iteration T5 + 1 is fork 5's second, a
    refresh): Take over opens at once with no seek; its eviction is the dry run's; closed again;
    then from T5 - 1, whose next iteration T5 is the fork's first, which no takeover starts at, the
    plan snaps one tick forward and the picker opens at T5 + 1 after the seek there. Leaves the
    playing held at T5 with the picker closed. Returns its check."""
    n = len(log.lines)
    hud(w, "click", "takeover")
    d = until_pick(w, 2, "X's Take over")
    log.read()
    if any(re.search(r"seek to \d+ asked by the HUD", ln) for ln in log.lines[n:]):
        raise Failed("X's Take over at a refresh sought: R is the next iteration, no seek runs")
    st = d["state"]
    if st["pick"]["R"] != T5 + 1:
        raise Failed(f"X's Take over: the picker starts at {st['pick']['R']}, not {T5 + 1}")
    n = len(log.lines)
    w.trigger(f"takeover {P} at {T5 + 1} dry-run")
    got = log.wait(r"replay: .*: (fork would delete (no timeline|timeline (\d+))|fork prediction refused: .*)",
                   ACK_S, n)
    if not got or "would delete" not in got:
        raise Failed(f"X's dry run: {got.strip() if got else f'no line in {ACK_S} s'}")
    m = re.search(r"would delete timeline (\d+)", got)
    E = int(m.group(1)) if m else None
    ids = [f["id"] for f in st["forks"]]
    want_replace = ids.index(E) if E in ids else -1
    if st["pick"]["evict"] != E or st["replace"] != want_replace:
        raise Failed(f"X's picker: evict {st['pick']['evict']} replace {st['replace']}; the dry run "
                     f"deletes {E}, lane {want_replace} of {ids}")
    hud(w, "click", "takeover")
    until_pick(w, 0, "X's Take over closed")

    # the forward snap: T5 is the fork's first iteration
    n = len(log.lines)
    w.trigger(f"hud seek {T5}")
    if not log.wait(rf"replay: .*: at GameTime {T5}, sought from", ACK_S, n):
        raise CouldNotRun(f"X's seek to {T5}: no line in {ACK_S} s")
    n = len(log.lines)
    hud(w, "click", "takeover")
    d = until_pick(w, 2, "X's Take over at a first iteration")
    lines_in_order(log, n, [rf"replay: .*: seek to {T5 + 1} asked by the HUD",
                            rf"replay: .*: at GameTime {T5 + 1}, sought from"], "X's forward snap")
    if d["state"]["pick"]["R"] != T5 + 1:
        raise Failed(f"X's forward snap: the picker starts at {d['state']['pick']['R']}, not {T5 + 1}")
    hud(w, "click", "takeover")
    until_pick(w, 0, "X's Take over closed")
    return ("forks: the HUD's picker", PASS,
            f"at T5 {T5}: opened at {T5 + 1} with no seek, evicting {E} as the dry run does "
            f"(lane {want_replace}); from {T5 - 1}: snapped forward to {T5 + 1}")


def watch_lane(w, fx, rec, out, T):
    """W: the playback started as a player starts it, through the Replays browser's Watch, and
    driven through the replay HUD: a version-1 index converted at the browser's open, its line's
    favourite and bookmark kept with the file's root key, three copies of the recording refused, the
    data refusals marked and the missing map's not, then the recording watched, its speed changed
    on the HUD, the in-game Options' OK (the settings save), a pause, the HUD's seek to T with dump w<T>, the
    resume, Leave with the marks still on the line, and a second Watch from the browser it
    returns to.
    Returns its own checks, (name, verdict, detail) each; a claim that does not hold is Failed."""
    fix, stem, res = fx["fix"], fx["name"], []
    w.stop()
    w.place(fix, fx["dll"])
    rd = w.gamedir / "replays"
    rd.mkdir(exist_ok=True)
    copies = [(f"{stem}-layout", tarec.RT_LAYOUT, other_hash,
               "it was recorded with another exclusion file (replay-layout.tsv)"),
              (f"{stem}-globals", tarec.RT_GLOBALS, other_hash,
               "it was recorded with another positive list (replay-globals.tsv)"),
              (f"{stem}-map", tarec.RT_SETTINGS_MAP, no_such_map, TERRAIN)]
    # the browser lists newest first by the recorded start, as the prune orders (tagpu_replays.c,
    # THE ORDER): the copies first, in this order, the recording itself last
    now = time.time()
    for k, (name, tag, edit, _) in enumerate(copies):
        header_copy(rec, rd / f"{name}.imprec",
                    {tag: edit, tarec.RT_WALLCLOCK: started_at(now - 60 * k)})
    header_copy(rec, rd / f"{stem}.imprec",
                {tarec.RT_WALLCLOCK: started_at(now - 60 * len(copies))})
    # THE CONVERSION (tagpu_replays.c): a version-1 index (name size format start last end fav
    # played map nseats marks) of GONE_LINES lines for files that are not there, then the
    # recording's, at its file's size, a favourite with a bookmark at T: past the browser's
    # ENT_MAX, so THE TABLE must hold every line for the recording's to keep both, and the others
    # go at the first write, their files proven gone. No mark of an earlier run's copies.
    gone = "".join(f"gone-{i:04d}.imprec\t100\t0\t0\t0\t0\t1\t0\t-\t0\t\n"
                   for i in range(GONE_LINES))
    (rd / "index.dat").write_text("IMPURE-REPLAYS-INDEX\t1\n" + gone +
                                  f"{stem}.imprec\t{(rd / f'{stem}.imprec').stat().st_size}"
                                  f"\t0\t0\t0\t0\t1\t0\t-\t0\t{T}\n", newline="\n")
    log = Log(w)
    rc, o = tacli("launch", w.name, "--defaults", "--keep-dll", timeout=LAUNCH_TIMEOUT)
    if rc:
        raise CouldNotRun(f"tacli launch: {last(o)}")
    ui_on(w, "MAINMENU.GUI", 120)
    ui(w, "click", "REPLAYS")
    ui_on(w, "REPLAYS.GUI", ACK_S)
    left = [n for n in index_lines(rd) if n.startswith("gone-")]
    if left:
        raise Failed(f"the conversion: {len(left)} lines of files that are not there kept")
    res.append(("W: a version-1 index converted", PASS,
                f"line {GONE_LINES + 1}: " + keyed_line(rd, f"{stem}.imprec", T, "the conversion")
                + f"; the {GONE_LINES} lines of absent files gone"))

    # the refusals: the header's check (watch_refuse), then the Start's own, past the undoable
    # steps (watch_undo); each notice answered, back to the browser
    for row, (name, _, _, why) in enumerate(copies):
        got = browser_watch(w, log, row, name)
        if got != f"replay: not playing {name}: {why}":
            raise Failed(f"Watch {name}: {got} (expected the refusal: {why})")
        ui_on(w, "MSGBOX.GUI", ACK_S)
        ui(w, "click", "OK")
        ui_on(w, "REPLAYS.GUI", ACK_S)
        res.append((f"W: Watch refuses {name}", PASS, got))

    # the marks the refusals left (tagpu_replays.c, THE LOCK): the other exclusion file and the
    # other positive list are data refusals, marked in the index with their codes
    # (TAGPU_REPLAY_REFUSED_LAYOUT 4, _GLOBALS 5) and Watch grey on their rows; a missing map
    # never marks
    idx = index_lines(rd)
    for row, (name, tag, _, _) in enumerate(copies):
        line = idx.get(f"{name}.imprec", "")
        mark = re.search(r"\tL\t(\d+)\t", line)
        ui(w, "select", "RECS", f"#{row}")
        state = watch_button(w)
        want = {tarec.RT_LAYOUT: "4", tarec.RT_GLOBALS: "5"}.get(tag)
        if want and (not mark or mark.group(1) != want or state != "grayed"):
            raise Failed(f"{name}: the refusal left mark {mark.group(1) if mark else 'none'} "
                         f"and Watch {state}; expected mark {want} and Watch grayed")
        if not want and (mark or state != "ok"):
            raise Failed(f"{name}: a missing map left mark {mark.group(1) if mark else 'none'} "
                         f"and Watch {state}; expected none and Watch ok")
        res.append((f"W: {name} {'marked' if want else 'not marked'}", PASS,
                    f"index mark {mark.group(1) if mark else 'none'}, Watch {state}"))

    stored, ceil0 = store_speed(w), peek(w, SPEED_CEIL)
    got = browser_watch(w, log, len(copies), stem)
    if not got.startswith(f"replay: playing {stem}:"):
        raise Failed(f"Watch {stem}: {got}")
    hud(w, "wait", timeout=ACK_S)
    res.append((f"W: Watch plays {stem}", PASS, got))

    # the HUD's speed, then the settings save with it changed: the store keeps the player's. The
    # live speed reaches the ceiling by the scheduler's throttle, frames after the click
    # (0x495465..0x49547B), so it is waited for
    hud(w, "click", "speed")
    speeds = []

    def raised():
        speeds[:] = [peek(w, SPEED_CEIL), peek(w, SPEED_LIVE)]
        return speeds[0] != ceil0 and speeds[1] == speeds[0]
    try:
        until_fact(w, raised, "the HUD's speed")
    except CouldNotRun:
        raise Failed(f"the HUD's speed: {ceil0} became ceiling {speeds[0]}, live {speeds[1]}")
    ceil1, live1 = speeds
    if ceil1 not in (5, 10, 20, 40, 80):
        raise Failed(f"the HUD's speed: {ceil0} became ceiling {ceil1}, live {live1}")
    rc, o = tacli("keys", w.name, "tab", timeout=INPUT_TIMEOUT)
    if rc:
        raise CouldNotRun(f"tacli keys tab: {last(o)}")
    ui_on(w, "ARMOPT.GUI", ACK_S)
    ui(w, "click", "PREFS")
    ui_on(w, "PREFS.GUI", ACK_S)
    ui(w, "click", "PREV")
    ui_on(w, "ARMOPT.GUI", ACK_S)
    after, ceil2 = store_speed(w), peek(w, SPEED_CEIL)
    if after != stored or ceil2 != ceil1:
        raise Failed(f"the settings save during the playing: the store's gamespeed {stored} -> "
                     f"{after}, the ceiling {ceil1} -> {ceil2}")
    ui(w, "click", "OK")
    in_world(w, ACK_S)
    res.append(("W: the HUD's speed and the settings save", PASS,
                f"speed {ceil0} -> {ceil1} on the HUD; the save stored gamespeed {after}, the "
                f"player's, and left the playing at {ceil2}"))

    # pause, the HUD's seek to T with its dump, resume. The pause bit is the HUD's answer; then
    # two peeks, each answered at a later flip than the last, find GameTime standing
    hud(w, "click", "play")
    try:
        until_fact(w, lambda: peek(w, PAUSE_WORD) & 1, "the HUD's pause")
    except CouldNotRun as e:
        raise Failed(str(e))
    g1 = w.gametime()
    if w.gametime() != g1 or not peek(w, PAUSE_WORD) & 1:
        raise Failed(f"the HUD's pause: the pause word or GameTime moved (at {g1})")
    n = len(log.lines)
    w.trigger(f"hud seek {T}")
    got = log.wait(rf"replay: {re.escape(stem)}: (at GameTime {T}, sought from|seek to {T} "
                   rf"refused)|a seek to {T} from the HUD refused", ACK_S, n)
    if not got or "sought from" not in got:
        raise Failed(f"the HUD's seek to {T}: {got.strip() if got else f'no line in {ACK_S} s'}")
    # the seek begins the playing the dump waits on: an end line before its answer is the
    # playing it replaced
    sought = after_line(log.lines, got, n)
    res += watch_hud(w, log, rec)
    arm_dump(w, log, f"w{T}", T)
    hud(w, "click", "play")
    wait_dumps(log, [f"w{T}"], running=True, playing=sought)
    if peek(w, PAUSE_WORD) & 1:
        raise Failed("the HUD's resume: the pause word still set")
    res.append(("W: the HUD's pause, seek and resume", PASS, got[got.index("replay:"):].strip()))

    # Leave: the teardown puts the player's speed back, and the browser returns
    n = len(log.lines)
    hud(w, "click", "leave")
    ui_on(w, "YESORNO.GUI", ACK_S)
    ui(w, "click", "CHOICE1")
    if not log.wait(rf"replay: {re.escape(stem)} at its level's end", 120, n):
        raise CouldNotRun("Leave: no level's end line in 120 s")
    ui_on(w, "REPLAYS.GUI", 120)
    back, ceil3 = store_speed(w), peek(w, SPEED_CEIL)
    if back != stored or ceil3 != ceil0:
        raise Failed(f"after Leave: the store's gamespeed {back}, the ceiling {ceil3}; the "
                     f"player's were {stored} and {ceil0}")
    res.append(("W: Leave", PASS, f"the browser back; gamespeed {back} stored, the ceiling "
                                  f"{ceil3}, the player's"))
    # the playing's end appends its timeline table (the touch), and the marks follow the key
    res.append(("W: the marks after the playing", PASS,
                keyed_line(rd, f"{stem}.imprec", T, "the marks after the playing")))

    # a second Watch from the browser Leave returned to; its level writes the coverage, which
    # holds the first level's teardown too (the bitmap is the process's)
    # All three files pass the mod filter. scan moves their existing index entries into list
    # order and index_save preserves it. A playing-end touch can move the watched file's row.
    listed = list(index_lines(rd))
    if set(listed) != {f"{stem}.imprec", *(f"{c[0]}.imprec" for c in copies)}:
        raise CouldNotRun("the returned browser's index does not contain its three recordings")
    got = browser_watch(w, log, listed.index(f"{stem}.imprec"), stem)
    if not got.startswith(f"replay: playing {stem}:"):
        raise Failed(f"the second Watch: {got}")
    hud(w, "wait", timeout=ACK_S)
    res += watch_takeover(w, log, rec, stem, T, out, fx["cover"])
    w.collect(out)
    w.stop()
    return res


def forks_lane(w, fx, out):
    """L's recording, four root forks, an LRU touch, a fork of a fork, parent deletion,
    chain playback/export, and deletion of the highest ID followed by another fork. The first root
    fork and the fork of a fork are asked for inside their parent's first refresh interval, so
    each starts at its parent's second iteration (tagpu_replay.c, takeover_point). The tarec
    checks of each step run on the offline pool while the lane plays its next steps (Ordered):
    the lane's results and its first failure are the ones it would have met in order."""
    results = Ordered()
    with results:
        forks_steps(w, fx, out, results)
        got = results.results()
    shutil.rmtree(out / "checked", ignore_errors=True)    # kept where a check did not pass
    return got


def check_or_fail(why, *args):
    """A tarec check that stops the forks lane: Failed(`why`: its last line) unless it exits 0."""
    rc, text = tarec_run(*args)
    if rc:
        raise Failed(f"{why}: {last(text)}")
    return []


def prune_step(w, fx, out, forked):
    """THE PRUNE (tagpu_recfile.h) on a recorded launch of the fixture's scenario, under the
    instance's `keep 2` (Worker): replays\\ seeded, the recorded starts (RT_WALLCLOCK) oldest
    last, with two plain copies of L's recording, a favourite one whose line's key is unknown (as
    THE CONVERSION leaves it), one bookmarked on a line of its own key, a recording with live forks
    (`forked`, the lane's own), one in format 24's shape (format24_copy) and a file that is not a
    recording; the second plain copy's line a favourite under the favourite copy's key, another
    recording's. The last two seeds have no start this build reads, so they sort after the dated
    five, the format-24 one first by name. The files' last-write times run the other way, so a
    prune that ordered by them would keep the non-recording as the newest and delete the first
    plain copy. Besides the new recording the newest is kept; of the rest the second plain copy and
    the format-24 one go, and the favourite, the bookmarked one, the forked one and the
    non-recording stay. Returns its check."""
    w.place(fx["fix"], fx["dll"])
    rd = w.gamedir / "replays"
    rd.mkdir(exist_ok=True)
    rec, now = Path(fx["rec"]), time.time()
    seeds = ("plain-a", "plain-b", "starred", "marked", "forked", "older", "not-a-recording")
    for k, name in enumerate(seeds):
        dst = rd / f"0000 {name}.imprec"
        start = {tarec.RT_WALLCLOCK: started_at(now - 600 * (k + 1))}
        if name == "forked":
            header_copy(forked, dst, start)
        elif name == "older":
            format24_copy(rec, dst, now - 600 * (k + 1))
        elif name == "not-a-recording":
            dst.write_bytes(b"not a recording")
        else:
            header_copy(rec, dst, start)
        os.utime(dst, (now - 600 * (len(seeds) - k),) * 2)
    # index lines: name size key started format start last end fav played map nseats marks
    # (tagpu_replays.c, the index). Each copy's recorded start is its own, so each has its own
    # root key (root_key): the starred one's line has its key unknown, a favourite; the marked
    # one's its own key, a bookmark; plain-b's the starred one's key, a favourite of another file

    def line(name, k, fav, marks):
        return (f"0000 {name}.imprec\t{(rd / f'0000 {name}.imprec').stat().st_size}\t{k}\t-"
                f"\t0\t0\t0\t0\t{fav}\t0\t-\t0\t{marks}\n")
    marked, other = root_key(rd / "0000 marked.imprec"), root_key(rd / "0000 starred.imprec")
    if other == root_key(rd / "0000 plain-b.imprec"):
        raise CouldNotRun("prune: the starred and plain-b copies share a root key")
    (rd / "index.dat").write_text("IMPURE-REPLAYS-INDEX\t3\n" + line("starred", "-", 1, "") +
                                  line("marked", marked, 0, "301") + line("plain-b", other, 1, ""),
                                  newline="\n")
    log = Log(w)
    rc, text = tacli("scenario", "load", w.name, SCENARIOS / fx["fix"]["load"], "--defaults",
                     "--restart", "--keep-dll", "--json", timeout=300)
    if rc:
        raise CouldNotRun(f"prune: load: {last(text)}")
    got = log.wait(r"recorder: prune at .*", ACK_S)
    # THE PATH LOCK (tagpu_recfile.h): a request on a recording the prune has deleted -- an
    # export here, a touch at a playing's end alike -- takes that recording's lock, finds no
    # recording and leaves no lock behind
    request = f"{random.getrandbits(128):032x}"
    w.trigger(f'forks @{request} "0000 plain-b" export 0 "pruned-export"')
    # recr_manage's refusal alone, which comes after the lock; the queue's own ("file worker
    # unavailable") takes none
    asked = log.wait(rf"replay: forks replays\\0000 plain-b\.imprec: refused: maintenance skipped: "
                     rf"cannot write replays\\0000 plain-b\.imprec \(2\) \[request={request}\]",
                     ACK_S)
    locks = sorted(p.name for p in rd.glob("*.lock")
                   if p.name in ("0000 plain-b.imprec.lock", "0000 older.imprec.lock",
                                 "pruned-export.imprec.lock"))
    if fx["cover"]:
        cover_ask(w, log, "prune")
    left = sorted(p.name for p in rd.glob("0000 *.imprec"))
    w.collect(out / "prune")
    w.stop()
    # 7 besides the new one; plain-a the newest kept; of the other 6, plain-b and older deleted,
    # starred, marked and forked kept, not-a-recording unreadable
    want = ("7 older recordings, the newest 1 kept; of the rest, 2 deleted, 3 kept (forked or "
            "marked), 0 in use, 1 unreadable")
    kept = sorted(f"0000 {n}.imprec"
                  for n in ("plain-a", "starred", "marked", "forked", "not-a-recording"))
    if not got or want not in got or left != kept:
        raise Failed(f"prune: {got.strip() if got else f'no prune line in {ACK_S} s'}; left {left}")
    if not asked or locks:
        raise Failed(f"prune: the export of the pruned plain-b: "
                     f"{asked.strip() if asked else f'no refusal in {ACK_S} s'}; locks left {locks}")
    return ("forks: the prune", PASS, f"{want}; left {', '.join(left)}; the export of the pruned "
            f"plain-b refused, no lock left of a deleted recording")


def fork_file(w, log):
    """The file a takeover's fork is recorded into, as the recorder's line names it relative to
    the game's folder: the line comes at the fork's first capture, the first step after a
    resume."""
    got = log.wait(r"recorder: recording timeline \d+ of .* from GameTime \d+ \(parent \d+\)",
                   ACK_S)
    if not got:
        raise CouldNotRun("no recording line for the fork")
    m = re.search(r"recorder: recording timeline \d+ of (.*) from GameTime", got)
    return w.gamedir / m.group(1).replace("\\", "/")


def x2_switch(w, fx, out, x2, P, base, results, copies):
    """X2, THE SWITCH (tagpu_replay.c) in one playing of `x2`, a copy of the forks lane's file
    whose live timelines are 0, 2, 4 and 5: from timeline 5 to 2 by a seek, whose world a round
    trip rebuilds in place; from 2 to 4 at a GameTime before both forks, re-chained with no seek;
    the eviction the in-level stamps decide, which the file's own would not; the re-chained
    reader's world past 2's fork, and 4's boundary crossed on it; a refused switch, which moves
    nothing; timeline 2 exported; the watched timeline 4 deleted, a switch to 0 first; a bookmark
    set on 2 and listed on 4 and on 0, its index line keyed by the file's root key; and the level's
    end, one touch of every timeline it played. Every step the replay HUD offers is driven through
    it, by the fork lanes (tagpu_hudinput.c, THE LANES): the switches by a lane's click, the export
    by its Export, the deletion by Delete's two clicks; the refused switch to 1, which no lane
    lists, stays a trigger. After each switch by a lane the markers' walker walks the new chain
    (tagpu_hudmarks.c, the polled join). `base` is a GameTime of the original before 2 and 4 fork.
    The tarec checks go on `results`' offline pool, reading copies taken at once (`copies`)."""
    segs, stop = tarec.file_segments(x2)
    live = sorted(s["id"] for s in segs if s["state"] == 1)
    if stop or live != [0, 2, 4, 5]:
        raise CouldNotRun(f"X2: the file's live timelines are {live}, not [0, 2, 4, 5]"
                          + (f" ({stop})" if stop else ""))
    at = {s["id"]: s for s in segs}
    F2, F4, T5 = at[2]["fork_at"], at[4]["fork_at"], at[5]["fork_at"]
    if not base < F2 < F4:
        raise CouldNotRun(f"X2: GameTime {base} is not before both forks ({F2}, {F4})")
    used = {s["id"]: s["last_used"] for s in segs}
    name = x2.stem
    say(f"forks: X2 on {name}, from timeline 5 at {T5 + 1}")
    w.stop()
    w.place(fx["fix"], fx["dll"])
    # an index line an earlier run left for this name keeps its bookmarks when the file is the
    # same copy, root key and all, and would hand step 9 one: the line goes while the game is down
    idx = w.gamedir / "replays" / "index.dat"
    if idx.exists():
        lines = idx.read_text(errors="replace").splitlines(keepends=True)
        idx.write_text("".join(ln for ln in lines if not ln.startswith(x2.name + "\t")))
    log = Log(w)
    rc, text = tacli("replay", "seek", w.name, T5 + 1, "--recording", x2, "--timeline", 5,
                     "--defaults", "--restart", "--keep-dll", "--perspective", P, "--timeout",
                     ACK_S, timeout=LAUNCH_TIMEOUT + ACK_S)
    if rc:
        raise Failed(f"X2: play timeline 5: {last(text)}")
    held_start(w, log)
    start = segs[0]["header"]["start"]

    def hud_until(fact, what):
        """The HUD's dump once `fact(dump)` holds: the input acts on a click at the next fill,
        and the dump is a later frame's."""
        end = time.monotonic() + ACK_S
        while True:
            d = hud_show(w)
            if fact(d):
                return d
            if time.monotonic() >= end:
                raise Failed(f"X2: {what}: not so after {ACK_S} s: {d['state'].get('forks')}, "
                             f"timeline {d['state'].get('timeline')}, armed {d['state'].get('armed')}")
            nap(0.2)

    def lane(tid):
        """The index of timeline tid's lane in the frame on screen."""
        ids = [f["id"] for f in hud_show(w)["state"]["forks"]]
        if tid not in ids:
            raise Failed(f"X2: no lane for timeline {tid}: the lanes are {ids}")
        return ids.index(tid)

    def markers_back(n, what):
        """The walker of the new chain, started once the old one is joined: its line, then its
        commander deaths and defeats in the dump when it found any."""
        got = log.wait(r"hud: markers: (?!.*\(stopped: )", ACK_S, n)
        if not got:
            raise Failed(f"X2: {what}: the markers' walker did not walk the new chain in {ACK_S} s")
        m = re.search(r"hud: markers: (\d+) commander deaths.*?(\d+) defeats", got)
        if not m:
            raise Failed(f"X2: {what}: the markers' walker: {got.strip()}")
        if int(m[1]) + int(m[2]):
            hud_until(lambda d: any(k["kind"] != "bookmark" for k in d["state"]["markers"]),
                      f"{what}: the markers drawn again")
        return f"{m[1]} deaths, {m[2]} defeats"

    def switch(tid, key=None):
        """Timeline tid asked for -- by a click on the HUD's control `key` (`lane:k`, or `main`,
        the watched lane's Back to main recording), else by the trigger's `timeline tid` -- and
        the switch's line: (the line, the log index before the ask)."""
        n = len(log.lines)
        if key is None:
            w.trigger(f"timeline {tid}")
        else:
            hud(w, "click", key)
        got = log.wait(rf"replay: .*: watching timeline {tid} (at GameTime|from GameTime|"
                       rf"refused)", ACK_S, n)
        if not got:
            raise Failed(f"X2: no answer to timeline {tid}'s "
                         f"{'trigger' if key is None else key} in {ACK_S} s")
        return got, n

    # the lanes opened by the Forks bay: by branch point 2, 5 and 4, 5 a fork of 2, each lane the
    # file's segment, 5 watched; every lane's three controls clickable, and the watched one's Back
    # to main recording
    hud(w, "click", "lanes")
    d = hud_until(lambda d: d["state"]["lanesOpen"], "the Forks bay opened")
    lanes = d["state"]["forks"]
    want = [(t, at[t]["parent"], (at[t]["fork_at"] - start) / 30, (at[t]["last"] - start) / 30)
            for t in (2, 5, 4)]
    if [(f["id"], f["parent"]) for f in lanes] != [(t, q) for t, q, _, _ in want] or \
            any(abs(f["from"] - a) > 1e-3 or abs(f["end"] - b) > 1e-3
                for f, (_, _, a, b) in zip(lanes, want)):
        raise Failed(f"X2: the lanes {lanes}; the file's (id, parent, from, end) {want}")
    if d["state"]["timeline"] != 1:
        raise Failed(f"X2: the watched lane is {d['state']['timeline']}, not 5's, 1")
    keys_on = {h["key"] for h in d["hits"]["at"]}
    lost = [f"{a}:{k}" for k in range(3) for a in ("lane", "export", "delete")
            if f"{a}:{k}" not in keys_on] + [k for k in ("main",) if k not in keys_on]
    if lost:
        raise Failed(f"X2: the lanes' controls {lost} are not in the hit map")
    walks = []

    def watched(tid, chain):
        st = hud_state(w, log)
        on = [r["id"] for r in st["timelines"] if r["on_chain"]]
        if st["watched"] != tid or on != chain:
            raise Failed(f"X2: hud state watches {st['watched']} on {on}, not {tid} on {chain}")
        return st

    def bookmarks(where):
        """The HUD's bookmark markers as `tacli hud show` lists them: their times, from the
        span's first iteration, which every timeline of the file shares (the root's)."""
        d = json.loads(hud(w, "show", "--json", timeout=ACK_S))
        return [m["t"] for m in d["state"]["markers"] if m["kind"] == "bookmark"]

    def dump_now(dname):
        arm(w, log, f"dump {dname} now", _CLI_API.dump_written_rx(dname),
            _CLI_API.dump_refused_rx(dname), f"dump {dname} now")
        return copies(f"X2 {dname}", w.gamedir / "replays" / f"dump-{dname}.bin")[0]

    # 2. the seek path, 5 -> 2: GameTime T5 + 1 is in 5's own segment, which 2's chain lacks
    got, n = switch(2, f"lane:{lane(2)}")
    want = f"watching timeline 2 at GameTime {T5 + 1} (sought from {T5} in "
    if want not in got or not log.wait(rf"replay: .*: at GameTime {T5 + 1}, sought from GameTime "
                                       rf"{T5} in ", 0, n):
        raise Failed(f"X2: 5 -> 2: {got.strip()}; wanted the seek's line, then `{want}`")
    walks.append(f"2: {markers_back(n, '5 -> 2')}")
    arm(w, log, f"roundtrip x2a at {T5 + 31}", rf"round trip x2a armed for GameTime {T5 + 31}",
        r"round trip x2a( at \d+)? refused", "X2: roundtrip x2a")
    run_to(w, log, T5 + 31, [])
    rt = log.wait(rf"round trip x2a at {T5 + 31}(: | not run)", ACK_S)
    if not rt or " not run" in rt or "seek refused" in rt:
        raise Failed(f"X2: round trip x2a: {rt.strip() if rt else 'no line'}")
    a, b = copies("X2 x2a", w.gamedir / "replays" / "dump-x2a-a.bin",
                  w.gamedir / "replays" / "dump-x2a-b.bin")
    results.later(check_or_fail, "X2: the playing after the switch to 2 against its rebuild "
                  "in place", "compare-dumps", "--seek", x2, a, b)
    watched(2, [0, 2])
    # 3. the instant path, 2 -> 4: before both forks the history is 0's alone, which 4's chain
    # shares
    n = len(log.lines)
    w.trigger(f"hud seek {base}")
    if not log.wait(rf"replay: .*: at GameTime {base}, sought from ", ACK_S, n):
        raise Failed(f"X2: the HUD's seek to {base}: no seek line")
    # 9. the bookmark, before both forks, where every timeline's chain holds it: index.dat keys
    # it by the file's name and root key (tagpu_replays.c), so each switch's new walk reads it
    # back (tagpu_hudmarks.c, walk_start), and so does step 7's, whose deletion grows the file
    n = len(log.lines)
    hud(w, "click", "bookmark", timeout=ACK_S)
    got = log.wait(rf"replays: bookmark at \d+ in {re.escape(x2.name)} (\(\d+ now\)|refused: )",
                   ACK_S, n)
    if not got or "refused" in got:
        raise Failed(f"X2: the HUD's bookmark: {got.strip() if got else 'no line'}")
    BT = int(re.search(r"bookmark at (\d+)", got).group(1))
    marked = bookmarks("on 2")
    if len(marked) != 1:
        raise Failed(f"X2: the HUD lists bookmarks at {marked} s on 2; wanted the one at "
                     f"GameTime {BT}")
    got, n = switch(4, f"lane:{lane(4)}")
    want = f"watching timeline 4 from GameTime {base - 1} (shared history: no rebuild)"
    if want not in got or log.wait(r"replay: .*: at GameTime \d+, sought from ", 0, n):
        raise Failed(f"X2: 2 -> 4: {got.strip()}; wanted `{want}` and no seek")
    walks.append(f"4: {markers_back(n, '2 -> 4')}")
    watched(4, [0, 4])
    # the watched lane clicked keeps it and asks nothing. THE FENCE is the click's own input batch:
    # tacli aims by a state dump of its own and then writes the click as one batch; the HUD acts on
    # the release while the shield delivers it (tagpu_hudinput_button, lane_act), where a refused
    # or queued switch is logged (tagpu_replay_watch_timeline), and the game logs the batch's
    # `done` only at a later trigger tick, once that release is consumed (tagpu_input.c, advance).
    # So every line the click made lies between the first batch taken after the aiming dump and
    # that batch's `done`.
    def line_at(rx, start, what):
        if not log.wait(rx, ACK_S, start):
            raise Failed(f"X2: the watched lane's click: no {what} in {ACK_S} s")
        return next(i for i in range(start, len(log.lines)) if re.search(rx, log.lines[i]))
    n = len(log.lines)
    hud(w, "click", f"lane:{lane(4)}")
    aim = line_at(r"hud: state dumped to ", n, "aiming dump")
    taken = line_at(r"input: batch [0-9A-Fa-f]+ taken", aim, "input batch")
    batch = re.search(r"input: batch ([0-9A-Fa-f]+) taken", log.lines[taken]).group(1)
    fence = line_at(rf"input: batch {batch} done\b", taken, f"`done` for its batch {batch}")
    asked = [ln.strip() for ln in log.lines[taken:fence] if re.search(r"replay: .*: watching timeline", ln)]
    if asked:
        raise Failed(f"X2: the watched lane's click asked for a switch: {asked}")
    watched(4, [0, 4])
    # Back to main recording goes back to the replay, and the lane clicked again watches 4 once more
    got, n = switch(0, "main")
    if "refused" in got:
        raise Failed(f"X2: Back to main recording: {got.strip()}")
    walks.append(f"0: {markers_back(n, '4 -> 0')}")
    hud_until(lambda d: d["state"]["timeline"] == -1, "back to the replay")
    got, n = switch(4, f"lane:{lane(4)}")
    if "refused" in got:
        raise Failed(f"X2: 0 -> 4: {got.strip()}")
    walks.append(f"4: {markers_back(n, '0 -> 4')}")
    watched(4, [0, 4])
    if bookmarks("on 4") != marked:
        raise Failed(f"X2: the HUD lists bookmarks at {bookmarks('on 4')} s on 4; on 2 {marked}")
    # 4. the eviction: the file's last-used order puts 2 (touched by the lane's playing of 2)
    # before 5 (made after it); the level's stamps, in the order the timelines were left -- 5 at
    # step 2, 2 at step 3, then 4 and 0 by the lanes -- put 5 first, 4 being the one watched
    if not used[2] < used[5]:
        raise CouldNotRun(f"X2: the file's last-used times do not put 2 before 5: {used}")
    n = len(log.lines)
    w.trigger(f"takeover {P} at {base + 30} dry-run")
    said = log.wait(r"replay: .*: (fork would delete (no timeline|timeline \d+)|fork "
                    r"prediction refused: |takeover refused: )", ACK_S, n)
    if not said or "fork would delete timeline 5" not in said:
        raise Failed(f"X2: the prediction after watching 5 then 2: "
                     f"{said.strip() if said else 'no answer'}; wanted timeline 5")
    # 5. the re-chained reader's own world, past 2's fork, where the chain it left would have
    # crossed into 2, and then 4's boundary, crossed by it
    if not F2 + 30 < F4:
        raise CouldNotRun(f"X2: GameTime {F2 + 30} is not before 4's fork at {F4}")
    arm_dump(w, log, "x2b0", F2 + 30)
    arm_dump(w, log, "x2b", F4 + 30)
    run_to(w, log, F4 + 30, [])
    wait_dumps(log, ["x2b0", "x2b"])
    d0, d = copies("X2 x2b", w.gamedir / "replays" / "dump-x2b0.bin",
                   w.gamedir / "replays" / "dump-x2b.bin")
    results.later(check_or_fail, "X2: timeline 4 before its fork, played by the re-chained "
                  "reader", "compare", "--puppet", "--seek", x2, d0, "--timeline", 4)
    results.later(check_or_fail, "X2: timeline 4 past its fork on the re-chained reader",
                  "compare", "--puppet", "--seek", x2, d, "--timeline", 4)
    # 6. a refused switch moves nothing: 1 was evicted and compacted away
    c = dump_now("x2c")
    got, _ = switch(1)
    if "refused: timeline 1 is absent or deleted" not in got:
        raise Failed(f"X2: the switch to 1: {got.strip()}")
    d = dump_now("x2d")
    results.later(check_or_fail, "X2: a refused switch", "compare-dumps", x2, c, d)
    # the export of 2 by its lane's Export: replays\<name>-F2.imprec, the chain [0, 2]; taken out
    # of the instance's replays\ at once, since the later steps count that folder
    n = len(log.lines)
    hud(w, "click", f"export:{lane(2)}")
    done = log.wait(r"the HUD's fork request (?:\d+ done|\d+ refused|refused|\d+):", 180, n)
    if not done or " done: " not in done:
        raise Failed(f"X2: the lane's export of 2: {done.strip() if done else 'no outcome'}")
    if not log.wait(r'hud: toast "F2 saved as a replay of its own"', ACK_S, n):
        raise Failed("X2: the lane's export of 2: no toast `F2 saved as a replay of its own`")
    exported = w.gamedir / "replays" / f"{name}-F2.imprec"
    copy, = copies("X2 export", exported)
    exported.unlink()
    esegs, estop = tarec.file_segments(copy)
    if estop or [s["id"] for s in esegs] != [0, 2]:
        raise Failed(f"X2: the lane's export holds {[s['id'] for s in esegs]}, not the chain [0, 2]"
                     + (f" ({estop})" if estop else ""))
    # the export keeps its chain's prefix as a deleted segment: the live one is the fork's
    for s in (s for s in esegs if s["state"] == 1):
        results.later(check_or_fail, f"X2: the lane's export, timeline {s['id']}", "check", copy,
                      "--timeline", s["id"])
    # 7. the watched timeline deleted by its lane's Delete, the first click arming it: a switch to
    # 0 first, past 4's fork a seek, then the deletion and its outcome
    k4 = lane(4)
    n = len(log.lines)
    hud(w, "click", f"delete:{k4}")
    if not log.wait(r'hud: toast "Click again to delete F4"', ACK_S, n):
        raise Failed("X2: Delete's first click: no toast `Click again to delete F4`")
    hud_until(lambda d: d["state"]["armed"] == k4, "Delete armed")
    n = n_del = len(log.lines)
    hud(w, "click", f"delete:{k4}")
    order = (r"replay: .*: watching timeline 0 (at GameTime \d+ \(sought|refused)",
             r"replay: forks .*: (done|refused): .*timeline 4",
             r"replay: .*: the HUD's fork request (\d+ )?(done|refused)")
    seen = []
    for rx in order:
        got = log.wait(rx, 180, n)
        if not got or "refused" in got:
            raise Failed(f"X2: the watched timeline's deletion: "
                         f"{got.strip() if got else f'no line for {rx}'}")
        seen.append(got)
        n = log.lines.index(got, n) + 1
    if "done: deleted timeline 4" not in seen[1]:
        raise Failed(f"X2: the worker's line: {seen[1].strip()}")
    st = watched(0, [0])
    left = sorted(r["id"] for r in st["timelines"] if r["live"])
    if left != [0, 2, 5]:
        raise Failed(f"X2: hud state's live timelines after the deletion: {left}")
    walks.append(f"0: {markers_back(n_del, 'the deletion of 4')}")
    d = hud_until(lambda d: [f["id"] for f in d["state"]["forks"]] == [2, 5], "the lanes after the deletion")
    if d["state"]["timeline"] != -1 or d["state"]["armed"] != -1:
        raise Failed(f"X2: after the deletion the watched lane is {d['state']['timeline']} and the "
                     f"armed one {d['state']['armed']}, not -1 and -1")
    if bookmarks("on 0") != marked:
        raise Failed(f"X2: the HUD lists bookmarks at {bookmarks('on 0')} s on 0 after the "
                     f"deletion; on 2 {marked}")
    # 8. the level's end: one touch, the last timeline first, then the others as they were left;
    # 4 is deleted and skipped
    if fx["cover"]:
        cover_ask(w, log, "X2")
    n = len(log.lines)
    keys(w, "tab")
    ui(w, "click", "EXIT")
    ui(w, "click", "MAINMENU")
    keys(w, "y")
    if not log.wait(r"replay: .* at its level's end", 120, n):
        raise CouldNotRun("X2: playback did not leave")
    got = log.wait(r"replay: forks .*: (done|refused): touched timeline", 120, n)
    if not got or "done: touched timelines 0, 5, 2;" not in got:
        raise Failed(f"X2: the level's touch: {got.strip() if got else 'no line'}; wanted "
                     f"timelines 0, 5, 2")
    after, = copies("X2 touched", w.gamedir / "replays" / x2.name)
    segs, stop = tarec.file_segments(after)
    now = {s["id"]: s["last_used"] for s in segs if s["state"] == 1}
    if stop or sorted(now) != [0, 2, 5] or any(now[t] <= used[t] for t in (0, 2, 5)):
        raise Failed(f"X2: last-used after the touch {now}, before {used}"
                     + (f" ({stop})" if stop else ""))
    head, c, marks = index_line(w.gamedir / "replays", x2.name)
    key = root_key(after)
    if head != "IMPURE-REPLAYS-INDEX\t3" or len(c) < 13 or c[2] != key or marks != str(BT):
        raise Failed(f"X2: index {head!r}, line {chr(9).join(c)!r}; expected key {key} and the "
                     f"bookmark {BT}")
    w.collect(out / "X2")
    w.stop()
    results.add(("forks: X2, watching another timeline in place", PASS,
                 f"by the lanes: 5 -> 2 sought at {T5 + 1}; 2 -> 4 re-chained at {base - 1}, kept by its "
                 f"lane, back to 0 by Back to main recording and to 4; the stamps evict 5; 4 at {F2 + 30} and past {F4}; 1 refused; 2 "
                 f"exported; delete 4 by way of 0; the bookmark at {BT} listed on 2, 4 and 0, keyed "
                 f"{key}; touched 0, 5, 2; walks {'; '.join(walks)}"))


def forks_steps(w, fx, out, results):
    import hashlib
    out.mkdir(parents=True, exist_ok=True)
    source = out / "forks.imprec"
    shutil.copy2(fx["rec"], source)
    original, _ = tarec.file_segments(source)
    lo, hi = original[0]["range"]
    original_hash = hashlib.sha256(source.read_bytes()[lo:hi]).hexdigest()
    P = tarec.header_only(source)["options"]["controlled"]
    base = max(601, fx["Ts"][0] + 120)
    if base + 900 >= fx["fix"]["end"]:
        base = 301

    def copies(label, *paths):
        """What a check handed over reads: copies taken now, in out/checked/<label>/, of files
        the lane goes on to change (`source`) or to delete (the game's replays folder)."""
        d = out / "checked" / re.sub(r"\W+", "-", label)
        d.mkdir(parents=True, exist_ok=True)
        for p in paths:
            shutil.copy2(p, d / Path(p).name)
        return [d / Path(p).name for p in paths]

    def check_file(path, label):
        segs, stop = tarec.file_segments(path)
        if stop:
            raise Failed(f"{label}: {stop}")
        live = [s for s in segs if s["state"] == 1]
        if len([s for s in live if s["id"]]) > 3:
            raise Failed(f"{label}: more than three live forks")
        copy, = copies(label, path)
        for s in live:
            results.later(check_or_fail, f"{label}: timeline {s['id']}", "check", copy,
                          "--timeline", s["id"])
        if path == source:
            lo, hi = segs[0]["range"]
            if hashlib.sha256(path.read_bytes()[lo:hi]).hexdigest() != original_hash:
                raise Failed(f"{label}: original blocks changed")
        results.add((f"forks: {label}", PASS,
                     f"live {[s['id'] for s in live]}, physical {[s['id'] for s in segs]}"))
        return segs

    def finish_play(log, tl):
        n = len(log.lines)
        keys(w, "tab")
        ui(w, "click", "EXIT")
        ui(w, "click", "MAINMENU")
        keys(w, "y")
        if not log.wait(r"replay: .* at its level's end", 120, n):
            raise CouldNotRun("forks: playback did not leave")
        if not log.wait(rf"replay: forks .*: done: touched timeline {tl}", 120, n):
            raise Failed(f"forks: timeline {tl}'s playing did not touch its last-used time")

    def fork(tid, T, parent=0):
        """Timeline `tid` taken over from `parent` at T, which starts at T or the refresh at or
        before it (tarec.takeover_at): that GameTime, which the fork names as its fork_at."""
        try:
            R = tarec.takeover_at(str(source), parent, T)
        except tarec.Unreadable as e:
            raise CouldNotRun(f"forks: K{tid}: the takeover's start for {T}: {e}")
        say(f"forks: K{tid} from {parent} at {T}" + (f", starting at {R}" if R != T else ""))
        T = R
        w.place(fx["fix"], fx["dll"])
        log = Log(w)
        read = copies(f"K{tid} read", source)[0]
        rc, text = tacli("replay", "takeover", w.name, source, "--timeline", parent,
                         "--at", T, "--player", P, "--dump", f"fork{tid}", "--dump-at", T + 450,
                         "--defaults", "--restart", "--keep-dll", "--json", "--timeout", ACK_S,
                         timeout=LAUNCH_TIMEOUT + ACK_S)
        if rc:
            raise Failed(f"forks: K{tid}: {last(text)}")
        got = json.loads(text[text.index("{"):])
        if got.get("timeline") != tid:
            raise Failed(f"forks: K{tid} allocated {got.get('timeline')}")
        if got.get("at") != T:
            raise Failed(f"forks: K{tid} taken over at {got.get('at')}, not at the refresh {T}")
        # held at T-1 by the takeover, then at the dump's GameTime, so the fork ends there
        held_start(w, log)
        run_to(w, log, T + 450, [])
        if fx["cover"]:
            cover_ask(w, log, f"K{tid}")
        wait_dumps(log, [f"fork{tid}"])
        n = len(log.lines)
        rc, text = tacli("scenario", "apply", w.name, END_SCENARIO, timeout=300)
        if not rc:
            resume(w, log)
        if rc or not log.wait_end(r"recorder: writer: .* closed", n):
            raise CouldNotRun(f"forks: K{tid} did not end: {last(text)}")
        if not log.wait(r"replay: forks .*: (done|refused):", 120, n):
            raise CouldNotRun(f"forks: K{tid} did not complete maintenance")
        w.collect(out / f"K{tid}", recordings=True)
        w.stop()
        results.later(work_check, f"forks: K{tid}'s takeover", out / f"K{tid}" / "tagpu.log",
                      read, parent, True)
        shutil.copy2(fork_file(w, log), source)
        check_file(source, f"K{tid}")
        return T

    def start_play(tl, T, label):
        """The file played from T in timeline tl, held at T-1 after its seek; its seeks' work is
        checked against a copy of the file as it was read, under `label`."""
        say(f"forks: playing {tl} from {T}")
        w.place(fx["fix"], fx["dll"])
        log = Log(w)
        read = copies(f"{label} read", source)[0]
        rc, text = tacli("replay", "seek", w.name, T, "--recording", source,
                         "--timeline", tl, "--defaults", "--restart", "--keep-dll",
                         "--perspective", P, "--timeout", ACK_S, timeout=LAUNCH_TIMEOUT + ACK_S)
        if rc:
            raise Failed(f"forks: play timeline {tl}: {last(text)}")
        held_start(w, log)
        if fx["cover"]:
            cover_ask(w, log, f"X{tl}")
        plays.append((label, read, tl))
        return log

    def plays_checked(sub):
        """The seeks of the playings started since the last collection, each against its file,
        from the log collected into `sub`."""
        for label, read, tl in plays:
            results.later(work_check, f"forks: {label}'s seeks", out / sub / "tagpu.log", read,
                          tl, False)
        plays.clear()

    plays = []

    def hud_route(log, tl):
        """The HUD's recorder calls on the playing of timeline `tl` (tagpu_replay.h, THE HUD'S
        RECORDER CALLS): `hud state` against the file the game reads, then the HUD's fork route --
        the deletion of timeline 1, which fork 4 evicted, refused by the file worker, an export of
        timeline 4 done, and the two outcomes in turn. The deletion of the playing timeline is a
        switch first (THE SWITCH), which X2 plays."""
        game = w.gamedir / "replays" / "forks.imprec"
        copy, = copies("hud state", game)
        segs, stop = tarec.file_segments(copy)
        if stop:
            raise Failed(f"forks: hud state: the file: {stop}")
        st = hud_state(w, log)
        want = [(s["id"], s["parent"], s["fork_at"], s["last"] or 0, s["state"] == 1)
                for s in segs]
        rows = st["timelines"]
        got = [(r["id"], r["parent"], r["fork_at"], r["last"], r["live"]) for r in rows]
        if got != want:
            raise Failed(f"forks: hud state timelines {got}, the file's {want}")
        # a fork's header names the seat it was played as: the takeover's player
        seats = {r["id"]: r["controlled"] for r in rows if r["id"]}
        if any(c != P for c in seats.values()):
            raise Failed(f"forks: hud state: the forks' controlled seats {seats}, not {P}")
        start = segs[0]["header"]["start"]
        last = max(s["last"] for s in segs if s["state"] == 1 and s["last"] is not None)
        if st["axis"] != (start, last):
            raise Failed(f"forks: hud state axis {st['axis']}, the file's ({start}, {last})")
        chain = [s["id"] for s in tarec.chain(segs, tl)]
        played = next(s for s in segs if s["id"] == tl)
        if st["span"] != (start, played["last"]):
            raise Failed(f"forks: hud state span {st['span']}, timeline {tl}'s chain "
                         f"({start}, {played['last']})")
        if st["watched"] != tl or [r["id"] for r in rows if r["on_chain"]] != chain:
            raise Failed(f"forks: hud state watches {st['watched']} on "
                         f"{[r['id'] for r in rows if r['on_chain']]}, not {tl} on {chain}")
        # the in-game prediction is the plan's (tagpu_replay_takeover_plan), against the file's
        T = played["last"]
        try:
            R = tarec.takeover_at(str(copy), tl, T)
            evict = tarec.fork_prediction(segs, tl, R)
            want = "fork would delete " + ("no timeline" if evict is None else f"timeline {evict}")
        except tarec.Unreadable as e:
            # a start that is a timeline's first iteration: the DLL refuses it, naming the same
            # next GameTime (takeover_point)
            nxt = re.search(r"the first GameTime one can is (\d+)", str(e))
            if not nxt:
                raise CouldNotRun(f"forks: the takeover at {T} of timeline {tl}: {e}")
            R, want = None, f"fork prediction refused: .*the first GameTime one can is {nxt[1]}"
        n = len(log.lines)
        w.trigger(f"takeover {P} at {T} dry-run")
        said = log.wait(r"replay: .*: (fork would delete (no timeline|timeline \d+)|fork "
                        r"prediction refused: |takeover refused: )", ACK_S, n)
        rounded = R is None or R == T or \
            log.wait(rf"a takeover asked for at GameTime {T} takes over at {R}, ", 0, n)
        if not said or not re.search(want, said) or not rounded:
            raise Failed(f"forks: the in-game prediction at {T}: "
                         f"{said.strip() if said else 'no answer'}; the file's: {want} from {R}")
        # a refused seek's outcome, the HUD's toast: GameTime 0 is outside every recording
        n = len(log.lines)
        w.trigger("seek 0")
        if not log.wait(r"replay: .*: seek to 0 refused: ", ACK_S, n):
            raise Failed("forks: a seek to GameTime 0 was not refused")
        sought = hud_state(w, log)["result"]
        if (sought["kind"], sought["ok"]) != ("seek", False) or \
                sought["serial"] != st["result"]["serial"] + 1:
            raise Failed(f"forks: hud state result {sought} after a refused seek, from serial "
                         f"{st['result']['serial']}")
        if any(s["id"] == 1 and s["state"] == 1 for s in segs):
            raise CouldNotRun("forks: hud state: timeline 1 is live, not evicted by fork 4")
        n = len(log.lines)
        w.trigger("hud fork delete 1")
        if not log.wait(r"the HUD's fork request \d+ refused: timeline 1 is absent or deleted",
                        ACK_S, n) or \
                not log.wait(r"replay: forks .*: refused: timeline 1 is absent or deleted", ACK_S, n):
            raise Failed("forks: the HUD's deletion of the evicted timeline 1 was not refused by "
                         "the file worker")
        n = len(log.lines)
        w.trigger('hud fork export 4 "hudexport4"')
        done = log.wait(r"the HUD's fork request (?:\d+ done|\d+ refused|refused|\d+):", 180, n)
        if not done or " done: " not in done:
            raise Failed(f"forks: the HUD's export: {done.strip() if done else 'no outcome'}")
        if not log.wait(r"replay: forks .*: done: .* \[request=-\]", ACK_S, n):
            raise Failed("forks: the HUD's export: no line from the file worker")
        exported = w.gamedir / "replays" / "hudexport4.imprec"
        ids = [s["id"] for s in check_file(exported, "the HUD's export")]
        if ids != [0, 4]:
            raise Failed(f"forks: the HUD's export holds {ids}, not the chain [0, 4]")
        # the later steps count the replays folder: check_file has copied it
        exported.unlink()
        again = hud_state(w, log)["result"]
        if (again["kind"], again["op"], again["ok"]) != ("fork", 2, True) or \
                again["serial"] != sought["serial"] + 2:
            raise Failed(f"forks: hud state result {again} after the HUD's refused deletion and "
                         f"its export, from serial {sought['serial']}")
        results.add(("forks: the HUD's recorder calls", PASS,
                     f"timelines {got} (serial {st['cache']}), axis {st['axis']}, chain {chain}; "
                     f"{want} at {T}; seek 0 refused; delete 1 refused, export 4 done; serial "
                     f"{st['result']['serial']} -> {again['serial']}"))

    def command(action, tid, export=None, expect=True):
        say(f"forks: {action} {tid}" + (f" to {export}" if export else "") + ("" if expect else ", which is refused"))
        rec = w.gamedir / "replays" / "forks.imprec"
        argv = ["replay", "forks", w.name, rec, action, tid]
        if export:
            argv.append(export)
        rc, text = tacli(*argv, "--json", timeout=180)
        if (rc == 0) != expect:
            raise Failed(f"forks {action} {tid}: {last(text)}")
        if not expect and "refused" not in text and '"done": false' not in text:
            raise Failed(f"forks {action} {tid}: refusal not named: {last(text)}")
        return text

    # the original's first interval: the takeover starts at its second iteration
    first = original[0]["first"]
    if fork(1, first + 15) != first + 1:
        raise Failed(f"forks: K1 asked for at {first + 15} did not start at {first + 1}")
    for tid in (2, 3):
        fork(tid, base + (tid - 1) * 300)
    before = next(s["last_used"] for s in tarec.file_segments(source)[0] if s["id"] == 2)
    log = start_play(2, base + 310, "playing 2")
    finish_play(log, 2)
    w.collect(out / "touch")
    w.stop()
    plays_checked("touch")
    shutil.copy2(w.gamedir / "replays" / "forks.imprec", source)
    used = next(s["last_used"] for s in tarec.file_segments(source)[0] if s["id"] == 2)
    if used <= before:
        raise Failed("forks: playing did not advance last-used time")
    rc, text = tacli("replay", "takeover", w.name, source, "--at", base + 900,
                     "--player", P, "--dry-run", "--json")
    if rc or json.loads(text[text.index("{"):])["would_delete"] != 1:
        raise Failed(f"forks: dry-run did not predict ID 1: {text}")
    fork(4, base + 900)
    if any(s["id"] == 1 for s in tarec.file_segments(source)[0]):
        raise Failed("forks: LRU 1 was not removed by compaction")
    # timeline 2's first interval: the fork of a fork starts at its parent's second iteration
    fork2 = next(s["fork_at"] for s in tarec.file_segments(source)[0] if s["id"] == 2)
    T5 = fork(5, fork2 + 10, 2)
    if T5 != fork2 + 1:
        raise Failed(f"forks: K5 asked for at {fork2 + 10} did not start at {fork2 + 1}")
    # X2 plays a copy, so the steps after it find the file they expect
    x2 = out / "x2.imprec"
    shutil.copy2(source, x2)
    x2_switch(w, fx, out, x2, P, base, results, copies)
    log = start_play(5, T5 + 1, "playing 5")
    hud_route(log, 5)
    results.add(forks_picker(w, log, T5, P))
    # Timeline IDs are local to their file: a playing protects only that recording.
    other = w.gamedir / "replays" / "other.imprec"
    shutil.copy2(source, other)
    rc, text = tacli("replay", "forks", w.name, other, "delete", 5, "--json", timeout=180)
    if rc:
        raise Failed(f"forks: deletion in a different recording: {last(text)}")
    other_segs = check_file(other, "deleted ID 5 in a different recording")
    if any(s["id"] == 5 and s["state"] == 1 for s in other_segs):
        raise Failed("forks: other recording's timeline 5 stayed live")
    playing = tarec.file_segments(w.gamedir / "replays" / "forks.imprec")[0]
    if not any(s["id"] == 5 and s["state"] == 1 for s in playing):
        raise Failed("forks: another recording's deletion changed the current playing")
    command("delete", 5, expect=False)                # the playing is protected
    finish_play(log, 5)
    oldsize = (w.gamedir / "replays" / "forks.imprec").stat().st_size
    command("delete", 2)
    shutil.copy2(w.gamedir / "replays" / "forks.imprec", source)
    segs = check_file(source, "deleted parent")
    ancestor = next(s for s in segs if s["id"] == 2)
    if ancestor["state"] != 2 or ancestor["end_reason"] != 12 or ancestor["last"] < T5 - 1:
        raise Failed("forks: parent prefix was not preserved and pruned")
    if source.stat().st_size >= oldsize:
        raise Failed("forks: parent deletion reclaimed no bytes")
    w.collect(out / "delete")
    w.stop()
    plays_checked("delete")
    log = start_play(5, base - 120, "the chain's playing")
    arm_dump(w, log, "chain5", T5 + 300)
    n = len(log.lines)
    turbo_engage(w, log)
    resume(w, log)
    wait_dumps(log, ["chain5"], running=True, playing=n)
    rec, dump = copies("chain5", source, w.gamedir / "replays" / "dump-chain5.bin")
    results.later(check_or_fail, "forks: descendant across two boundaries", "compare", "--puppet",
                  "--seek", rec, dump, "--timeline", 5)
    finish_play(log, 5)
    command("export", 5, "export5")
    command("export", 5, "export5", expect=False)     # an existing export is never overwritten
    # the export held its output's lock, which stays beside the recording it made
    # (tagpu_recfile.h, THE PATH LOCK), and the refused one's temporary file went with its
    # failure (tagpu_recreader.c, file_compact)
    if not (w.gamedir / "replays" / "export5.imprec.lock").exists():
        raise Failed("forks: the export's output has no lock beside it")
    if (w.gamedir / "replays" / "export5.imprec.tmp").exists():
        raise Failed("forks: the refused export left its temporary file")
    exported = out / "export5.imprec"
    shutil.copy2(w.gamedir / "replays" / "export5.imprec", exported)
    segs = check_file(exported, "exported chain")
    if [s["id"] for s in segs] != [0, 2, 5]:
        raise Failed("forks: export holds something besides the chosen chain")
    w.collect(out / "chain")
    w.stop()
    plays_checked("chain")
    saved = source
    source = exported
    log = start_play(5, base - 120, "the export's playing")
    arm_dump(w, log, "export5", T5 + 300)
    n = len(log.lines)
    turbo_engage(w, log)
    resume(w, log)
    wait_dumps(log, ["export5"], running=True, playing=n)
    dump, = copies("export5", w.gamedir / "replays" / "dump-export5.bin")
    results.later(check_or_fail, "forks: exported chain playback", "compare", "--puppet",
                  "--seek", exported, dump, "--timeline", 5)
    w.collect(out / "export-play")
    w.stop()
    plays_checked("export-play")
    source = saved
    # Removing the highest allocated segment must not permit that ID to be allocated again.
    w.place(fx["fix"], fx["dll"])
    rc, text = tacli("launch", w.name, "--defaults", "--keep-dll", timeout=120)
    if rc:
        raise CouldNotRun(f"forks: shell: {last(text)}")
    (w.gamedir / "replays").mkdir(exist_ok=True)
    shutil.copy2(source, w.gamedir / "replays" / "forks.imprec")
    command("delete", 5)
    shutil.copy2(w.gamedir / "replays" / "forks.imprec", source)
    w.collect(out / "highest")
    w.stop()
    fork(6, base + 600)
    results.add(("forks: two-boundary and exported puppet dumps", PASS,
                 "both EQUAL; highest deleted ID 5 followed by ID 6"))
    results.add(prune_step(w, fx, out, source))
    # A read-only directory is a real writer refusal, without a DLL fault-injection lever.
    w.place(fx["fix"], fx["dll"])
    rd = w.gamedir / "replays"
    rd.mkdir(exist_ok=True)
    mode = rd.stat().st_mode & 0o7777
    log = Log(w)
    try:
        rd.chmod(mode & ~0o222)
        rc, text = tacli("scenario", "load", w.name, SCENARIOS / fx["fix"]["load"],
                         "--defaults", "--restart", "--keep-dll", "--json", timeout=300)
        if rc:
            raise CouldNotRun(f"writer-refused load: {last(text)}")
        failed = log.wait(r"recorder: writer: .* is abandoned at its last complete block",
                          ACK_S)
        if not failed or any(rd.glob("*.imprec")):
            raise Failed("writer-refused: the unwritable directory did not refuse recording")
    finally:
        rd.chmod(mode)
    if fx["cover"]:
        cover_ask(w, log, "writefail")
    # the game goes on past the tick the writer was abandoned at: resumed from its hold, its
    # GameTime passes the one read once the abandon was logged
    held_start(w, log)
    abandoned = log.at
    resume(w, log)
    bound = Stall(log)
    while (g := w.gametime()) <= abandoned:
        try:
            bound.saw(g)
        except CouldNotRun as e:
            raise Failed(f"writer-refused: the game did not continue: {e}")
        nap(0.5)
    w.collect(out / "writer-refused")
    w.stop()
    results.add(("forks: unwritable recording and graceful exit", PASS,
                 "writer refused; game continued; exit completed before collection"))


# ---- the offline work -----------------------------------------------------------------------
#
# A check reads files the games wrote and plays no game, so it runs on the offline pool and never
# in a worker's slot: a lane hands its checks over and goes on to its next game, and a fixture's
# report starts as soon as its last lane ends, while other fixtures' games still run. The pool's
# tasks run on slots of the run lock: the run's hold asks for offline_workers beside its game
# lanes, in the same admission, and the pool runs no more at once than it was granted
# (runlock.workers; tools/runlock.py, OFFLINE WORK).
#
# THE GAME SLOTS GO TO THE CHECKS ONCE NO GAME WILL TAKE THEM. Every group's last lane comes at the
# run's tail (LANE_ORDER puts every Q after every P), so most of the checks are asked for as the
# games end, when the hold's game_slots() a game slot would otherwise sit idle. MEASURED 2026-11-13:
# a landing gate of 74 groups wrote its verdicts one about every 7 s for 10.5 min after its last
# game, on the 4 workers its hold granted beside 12 game lanes; one group's 28 tarec calls take
# 22 s one after another (stock-impai-fight, 0.4 to 2.4 s a call). A game slot that no lane
# and no two-player group will take again (GameSlots, THE LENDING) is handed to the pool for good,
# game_slots() workers a slot (OfflinePool.widen), so the pool never runs on more slots than the run
# holds and a game never waits for a check.
#
# NO DEADLOCK, by what runs where: a task on the pool is a leaf -- a tarec process, or a function
# that reads files -- and never waits for other pool work. Only the workers and the report
# threads wait, and neither runs on the pool.
#
# A CHECK READS WHAT IT WOULD HAVE READ where it was asked for: what a lane hands over reads only
# files nothing writes after the handing over -- a lane's collected dumps and recordings, which
# no later step touches, or a copy of a file the lane goes on to change (forks_lane's `copies`).
#
# THE SAME VERDICTS IN THE SAME ORDER (Ordered): results are read back in the order they were
# asked for, and the first exception in that order is the one raised, before any exception the
# lane met later in its own steps.

_POOL = None
_POOL_LOCK = threading.Lock()


class OfflinePool:
    """The offline pool: each task submitted runs on a thread once it holds one worker of `gate`,
    a runlock.Workers over the slots the run holds for offline work, whose grant widen() raises as
    game slots come free for good (THE GAME SLOTS GO TO THE CHECKS). The gate lets tasks in in the
    order they ask; the threads past its grant wait on it, idle. The slots are the run's own,
    taken by its hold(workers=), so the gate holds no file of the lock, and no widening takes the
    grant past `most`, the slots the run holds."""

    def __init__(self, threads, granted, most=None):
        self.threads, self.most = threads, granted if most is None else most
        self.gate = runlock.Workers(granted)
        self.ex = ThreadPoolExecutor(max_workers=threads, thread_name_prefix="offline",
                                     initializer=yield_to_games)

    def submit(self, fn, *args):
        return self.ex.submit(self._gated, fn, args)

    def _gated(self, fn, args):
        with self.gate.share():
            return fn(*args)

    def widen(self, workers):
        """`workers` more tasks at once, on slots the run holds and no game will use again; never
        past `most`."""
        k = min(workers, self.most - self.gate.n)
        if k > 0:
            self.gate.widen(k)

    def shutdown(self, wait=True):
        self.ex.shutdown(wait=wait)


def offline(games=1):
    """The offline pool, sized by its first caller for `games` games at once (run_threads): it
    runs offline_workers(games) at once, cut inside a run to the workers the run lock granted it,
    and may be widened to the slots the run holds -- its workers and game_slots() for each of its
    games(), never past runlock.slots(): in a run that declared no workers, workers() is its
    games' slots, and nothing is left to widen into. It has a thread for each, cut to the memory
    there is for them (offline_memory)."""
    global _POOL
    with _POOL_LOCK:
        if _POOL is None:
            n = offline_workers(games)
            if runlock.holding():
                granted = min(n, runlock.workers())
                most = max(granted, min(granted + runlock.game_slots() * runlock.games(),
                                        runlock.slots()))
                _POOL = OfflinePool(max(granted, min(most, offline_memory(most))), granted, most)
            else:
                _POOL = OfflinePool(n, n)
        return _POOL


def yield_to_games():
    """A pool thread, and every tarec process it starts, gives the CPU to the games first: their
    timed checks (rewind's 2000 ms, a takeover's `ms`) measure the game, not the checks beside it.
    Linux keeps a nice value per thread, and a child starts with its thread's (MEASURED
    2026-10-08: a child of a thread set to 10 reads 10, one of the main thread 0)."""
    try:
        os.setpriority(os.PRIO_PROCESS, 0, 10)
    except (AttributeError, OSError):
        pass


def offline_memory(default):
    """The tarec processes the memory available holds, one a GiB: a tarec process holds 0.3 to
    0.7 GB (`check` and `compare-fork` on a battle, MEASURED 2026-10-08); `default` when
    /proc/meminfo cannot be read."""
    try:
        with open("/proc/meminfo") as f:
            return next(int(ln.split()[1]) for ln in f if ln.startswith("MemAvailable:")) >> 20
    except (OSError, StopIteration, ValueError):
        return default


def offline_workers(games):
    """The checks a run of `games` game lanes asks to run at once, each a slot of the run lock:
    one a game lane, since a lane hands its checks over as it ends [INFERRED from the queue's
    shape, not measured], and no more than offline_memory, and at least two."""
    return max(2, min(games, offline_memory(games)))


class Ordered:
    """Results in the order they were asked for, some still running on the offline pool. `add`
    takes results now; `later(fn, *args)` runs fn on the pool, a leaf returning a list of results;
    `start` runs one whose value an item reads; `then(fn)` calls fn when results() reaches it, in
    the caller's thread, after every item before it -- it may wait for pool work it holds and
    write the caller's state. results() waits for all the pool work, then gives every item's
    results in order or raises the first exception in that order, the same on every call. As a
    context it settles before an exception of the caller's own leaves, so a failure asked for
    earlier is the one the caller stops at."""

    def __init__(self):
        self.items, self.futures, self.outcome = [], [], None

    def add(self, *results):
        self.items.append(lambda: list(results))

    def start(self, fn, *args):
        """fn(*args) on the pool, a leaf, waited for by results() but no item of its own."""
        f = offline().submit(fn, *args)
        self.futures.append(f)
        return f

    def later(self, fn, *args):
        f = self.start(fn, *args)
        self.items.append(f.result)
        return f

    def then(self, fn):
        self.items.append(fn)

    def results(self):
        if self.outcome is None:
            wait(self.futures)
            out = []
            try:
                for item in self.items:
                    out += item()
            except BaseException as e:
                self.outcome = (out, e)
                raise
            self.outcome = (out, None)
        out, e = self.outcome
        if e is not None:
            raise e
        return list(out)

    def settled(self):
        """The results before the first exception, which this does not raise."""
        try:
            self.results()
        except BaseException:
            pass
        return list(self.outcome[0])

    def __enter__(self):
        return self

    def __exit__(self, kind, e, tb):
        if kind is not None:
            self.results()
        return False


# ---- the checks -----------------------------------------------------------------------------

def tarec_run(*args):
    r = subprocess.run([sys.executable, str(TAREC), *map(str, args)], capture_output=True,
                       text=True)
    return r.returncode, r.stdout + r.stderr


PASS, FAIL, UNRUN = "pass", "FAIL", "could not run"


def counts_options(fix):
    """What the L-against-P counts comparison adds for a fixture: --cob-exact where it gives
    `"cob": "exact"`, so the VM's START and CALL children by script name are compared exactly. No
    other comparison takes it: R's round trips and Q's fresh seek start every COB from its Create
    (tagpu_replay.c, THE SEEK), and are compared on their images."""
    cob = fix.get("cob")
    if cob is None:
        return []
    if cob != "exact":
        raise CouldNotRun(f'"cob": {cob!r}: the one value is "exact"')
    return ["--cob-exact"]


def codec_check(info, decline=False):
    """The live recording's stream codec, from `tarec info`'s output: a stream block whose check
    decode differed (the end block's RT_CODEC_MISMATCH) is a codec bug, which the writer wrote as
    records and the gate fails by name; so is a recording with no sectioned stream block, whose
    codec never ran (a writer without memory for the codec writes every block as records, and its
    end block then counts nothing). The blocks the encoder declined are reported; with `decline`
    (the fixture's DECLINE_LEVER) a recording that declined none fails, since its fallback never
    ran."""
    m = re.search(r"the writer's codec: (\d+|absent) blocks declined, (\d+|absent) mismatched",
                  info)
    if not m:
        return ("the stream codec", UNRUN, "no end block")
    declined, mismatched = m.groups()
    if mismatched == "absent":
        return ("the stream codec", FAIL, "the end block carries no RT_CODEC_MISMATCH")
    if int(mismatched):
        return ("the stream codec", FAIL, f"the stream codec did not decode back in {mismatched} "
                                          f"blocks ({declined} declined)")
    s = re.search(r"stream blocks: (\d+), (\d+) sectioned", info)
    if not s:
        return ("the stream codec", UNRUN, "no count of the sectioned stream blocks")
    blocks, sectioned = map(int, s.groups())
    if not sectioned:
        return ("the stream codec", FAIL, f"none of the {blocks} stream blocks is sectioned: the "
                                          f"codec never ran ({declined} declined)")
    if decline and declined in ("0", "absent"):
        return ("the stream codec", FAIL, f"{DECLINE_LEVER} declined no block: the fallback "
                                          f"never ran ({sectioned} of {blocks} sectioned)")
    return ("the stream codec", PASS, f"0 mismatched, {declined} declined, {sectioned} of {blocks} "
                                      f"stream blocks sectioned")


def checks(fx):
    """Every check of the processes that ran, as an Ordered of (name, verdict, detail), each
    tarec call already started on the offline pool. A dump tarec cannot read (its exit 2) could
    not run; only a comparison that ran and differed is a FAIL. A compared dump goes to
    fx["passed"] or fx["held"] as its result is read back, in order."""
    rec, Ts, out, ran = fx["rec"], fx["Ts"], fx["out"], fx["procs"]
    res = Ordered()
    res.add(*fx.get("xres", []), *fx.get("ures", []))

    def info():
        rc, o = tarec_run("info", rec)
        m = re.search(r"ended: (.*)", o)
        end = m.group(1) if m else "no end block"
        clean = (m and "complete" in end and " 0 id rows outside" in end and
                 " 0 nano sprays uncredited" in end)
        return [("the end block", PASS if clean else FAIL if m else UNRUN, end),
                codec_check(o, fx["fix"].get("decline", False))]
    res.later(info)
    res.later(tarec_verdict, "tarec check", "check", rec)

    def compare(label, *args, files=()):
        missing = [f for f in files if not Path(f).exists()]
        if missing:
            res.add((label, UNRUN, f"no {', '.join(Path(f).name for f in missing)}"))
            return
        got = res.later(tarec_verdict, label, *args)

        def file_dumps():
            fx["passed" if got.result()[0][1] == PASS else "held"].extend(files)
            return []
        res.then(file_dumps)

    for n in (f"l{Ts[0]}", f"l{Ts[-1]}"):
        d = out / "L" / f"dump-{n}.bin"
        compare(f"L {n}", "compare", "--exact", rec, d, files=[d])
    res.later(tarec_verdict, "tarec lossy-check", "lossy-check", rec)
    later = {T: [U for U in Ts[1:] if U > T and U <= T + CONTINUE] for T in Ts[1:]}
    for proc, names in (("P", [(f"p{Ts[0]}", ""), (f"p{Ts[-1]}", "")]),
                        ("R", [(f"r{Ts[0]}", "")] +
                              [(f"rt{T}c", f" (after the round trips at {' and '.join(map(str, [T] + later[T]))})")
                               for T in Ts[1:]]),
                        ("Q", [(f"q{Ts[0]}", "")])):
        if ran.get(proc) != "ran":
            continue
        for n, note in names:
            d = out / proc / f"dump-{n}.bin"
            # a seek's dump: THE OCCUPANCY RULE for the cells a seek stamps (tarec.occupancy)
            seek = ("--seek",) if proc == "Q" or n.startswith("rt") else ()
            compare(f"{proc} {n}{note}", "compare", "--puppet", *seek, rec, d, files=[d])
    l1, lT = out / "L" / f"dump-l{Ts[0]}.bin", out / "L" / f"dump-l{Ts[-1]}.bin"
    p1, pT = out / "P" / f"dump-p{Ts[0]}.bin", out / "P" / f"dump-p{Ts[-1]}.bin"
    n1, n2 = out / "L" / "dump-ln1.bin", out / "L" / "dump-ln2.bin"
    r1, q1 = out / "R" / f"dump-r{Ts[0]}.bin", out / "Q" / f"dump-q{Ts[0]}.bin"
    if ran.get("P") == "ran":
        compare(f"counts, L against P over [{Ts[0]}, {Ts[-1]})", "compare-counts", rec, l1, lT,
                p1, pT, *counts_options(fx["fix"]), files=[l1, lT, p1, pT])
    if all(ran.get(k) == "ran" for k in "PRQ"):
        views = [out / "L" / f"dump-{n}.bin" for n in null_views(fx["fix"])]
        for view in views + [n2]:
            compare(f"the paused twin's simulation: {view.stem}", "compare-dumps", rec,
                    n1, view, files=[n1, view])
        compare(f"the images gate at {Ts[0]}", "images-gate",
                rec, l1, lT, n1, n2, p1, pT, r1, q1,
                *views, files=[l1, lT, n1, n2, p1, pT, r1, q1, *views])
    for proc, d in (("L", lT), ("P", pT)):
        if ran.get(proc) == "ran":
            compare(f"{proc} {d.stem[5:]}: the address scan", "scan", rec, d, files=[d])
    for proc, d in (("R", out / "R" / f"dump-rt{Ts[-1]}c.bin"), ("Q", q1)):
        if ran.get(proc) != "ran":
            continue
        if not d.exists():
            res.add((f"{proc}: COB engine writes on a puppet", UNRUN, f"no {d.name}"),
                    (f"{proc}: native owner-only starts on a puppet", UNRUN, f"no {d.name}"),
                    (f"{proc}: native owner's queries on a puppet", UNRUN, f"no {d.name}"))
            continue
        res.later(puppet_counts, proc, rec, d)
    if ran.get("L") == "ran":
        res.later(yard_dropped_check, out / "L" / "tagpu.log")
    for proc, how in ran.items():
        if how == "ran":
            res.later(unordered_check, proc, out / proc / "tagpu.log")
            res.later(predictor_check, proc, out / proc / "tagpu.log", proc == "L" and bool(fx.get("predicts")))
    if fx.get("naval") and ran.get("L") == "ran":
        res.later(naval_check, "L", out / "L" / "tagpu.log")
    for proc in ("P", "R", "Q"):
        if ran.get(proc) == "ran":
            res.later(yard_check, proc, out / proc / "tagpu.log")
            res.later(contest_check, proc, out / proc / "tagpu.log", rec)
    for proc in ("R", "Q"):
        if ran.get(proc) == "ran":
            # Q's one seek is a fresh process's: a seek asked for before a playing's first step
            # waits for it (tagpu_replay.c, seat), which reads the root's first iteration
            res.later(work_check, f"{proc}: the seeks' work", out / proc / "tagpu.log", rec, 0,
                      False, proc == "Q")
    if ran.get("R") == "ran":
        for T in Ts[1:]:
            line = fx["rt"].get(f"rt{T}", "")
            m = re.search(r"(\d+) tables poisoned, residue (\d+)", line)
            ok = bool(m) and int(m.group(1)) > 0 and m.group(2) == "0"
            res.add((f"round trip {T}: the poison check", PASS if ok else FAIL if m else UNRUN,
                     line or "no line"))
            a, b = out / "R" / f"dump-rt{T}-a.bin", out / "R" / f"dump-rt{T}-b.bin"
            compare(f"round trip {T}: A against B", "compare-dumps", "--seek", rec, a, b,
                    files=[a, b])
    if fx["fix"].get("nodraw") and ran.get("L") == "ran":
        res.later(shadow_check, "L", out / "L" / "tagpu.log", True)
    if ran.get("W") == "ran":
        res.add(*fx["wres"])
        d = out / "W" / f"dump-w{Ts[0]}.bin"
        compare(f"W w{Ts[0]} (the HUD's seek, in a playing Watch started)", "compare",
                "--puppet", "--seek", rec, d, files=[d])
    return res


def shadow_verdict(label, text, undrawn):
    """[(label, verdict, detail)] of THE SHADOW over one lane's log `text`: PASS when the launch put the
    shadow in, it compared frames with units in them and none differed; FAIL on a difference, each
    named, or, on the lane that runs NO DRAW beside it (`undrawn`), when no frame went undrawn; could
    not run when it was not in or compared no unit. Each level counts as its account line, or as its
    last progress line when the log ends before the account."""
    ack = re.search(SHADOW_ACK, text)
    if not ack or "shadow on at" not in ack.group(0):
        return [(label, UNRUN, ack.group(0).strip() if ack else "the launch did not answer tagpu_ndshadow.on")]
    differs = [ln.strip() for ln in text.splitlines() if SHADOW_DIFFERS in ln]
    total = [0, 0, 0, 0]
    level = [0, 0, 0, 0]
    for ln in text.splitlines():
        m = SHADOW_COUNT.search(ln)
        if not m:
            continue
        got = [int(x) for x in m.groups()]
        if "shadow from GameTime" in ln:
            total = [t + g for t, g in zip(total, got)]
            level = [0, 0, 0, 0]
        else:
            level = got
    compared, differed, unchecked, units = (t + g for t, g in zip(total, level))
    detail = f"{compared} frames compared, {differed} differed, {unchecked} not checked, {units} units drawn in them"
    if undrawn:
        accounts = [NODRAW_ACCOUNT.search(ln) for ln in text.splitlines()]
        skipped = sum(int(m.group(3)) for m in accounts if m)
        detail += f"; {skipped} frames not drawn"
    if differed or differs:
        return [(label, FAIL, detail + "\n" + "\n".join(differs[:8]))]
    if undrawn and not skipped:
        return [(label, FAIL, detail + ": no frame went undrawn beside the shadow")]
    if not units:
        return [(label, UNRUN, detail)]
    return [(label, PASS, detail)]


def shadow_check(proc, log_path, undrawn):
    label = f"{proc}: the shadow, the repose's selection against the draw's"
    try:
        text = log_path.read_text(errors="replace")
    except OSError as e:
        return [(label, UNRUN, f"no log: {e}")]
    return shadow_verdict(label, text, undrawn)


def tarec_verdict(label, *args):
    """[(label, verdict, detail)] of one tarec check: PASS and its last line on exit 0, FAIL on
    1, could not run on anything else, with its whole output."""
    rc, o = tarec_run(*args)
    return [(label, PASS if rc == 0 else FAIL if rc == 1 else UNRUN,
             last(o) if rc == 0 else o.strip())]


WORK_RX = re.compile(
    r"replay: (?P<name>[^:]+): the seek to (?P<T>\d+)'s work: (?P<I>\d+) iterations read to "
    r"GameTime (?P<R>\d+) from (?P<kind>the snapshot|the first iteration) at GameTime "
    r"(?P<S>\d+); the blocks: (?P<B>\d+) decoded \((?P<Bb>\d+) for the base\), (?P<Bp>\d+) bytes "
    r"read, (?P<Bu>\d+) unpacked; the image: (?P<N>\d+) units live, (?P<M>\d+) made, (?P<F>\d+) refused, "
    r"(?P<K>\d+) killed, (?P<A>\d+) left alive; cpu (?P<C>\d+) ms \(user (?P<U>\d+), kernel "
    r"(?P<Kt>\d+)\) of the game thread, (?P<W>\d+) ms wall")


def work_lines(text):
    """Every seek's work line of a log (tagpu_replay.c, sk_work_log), its numbers as ints."""
    return [{k: v if k in ("name", "kind") else int(v) for k, v in m.groupdict().items()}
            for m in WORK_RX.finditer(text)]


def work_verdict(w, rec, timeline, takeover=False, fresh=False):
    """What one seek's work line `w` breaks, [] for nothing; tarec.Unreadable when the file says
    nothing of its target.
    W1, exact: the reader built from where the file says it must (tarec.seek_start, the reader's
    own choice from the file's index), and read no more iterations than from there to its target,
    R - S + 1.
    W2, exact: every unit of the image made or refused (M + F == N: one create each), none left
    alive by the kills (A == 0), and none refused by a takeover, a return to now or a fork.
    W3, exact: the reader decoded the blocks the file holds from there to its target, each once --
    their count, their bytes in the file and unpacked (tarec.seek_blocks) -- with its base's
    block only from a snapshot; with `fresh`, the first seek of a playing in a fresh process past
    its first step, the base is the file's to say too, not the line's (tarec.seek_blocks, base
    None). The seek's cost is its work: W1 to W3 bound every quantity of it
    that a change could multiply, and none is a time, so no load moves a verdict. The game
    thread's CPU time is reported only (tagpu_replay.c, THE SEEK'S WORK): it grows with
    contention for the core."""
    S, snap = tarec.seek_start(rec, timeline, w["R"], SEEK_LEAD)
    kind = "the snapshot" if snap else "the first iteration"
    bad = []
    if (w["S"], w["kind"]) != (S, kind):
        bad.append(f"W1: built from {w['kind']} at {w['S']}, where the file's is {kind} at {S}")
    if w["I"] > w["R"] - w["S"] + 1:
        bad.append(f"W1: {w['I']} iterations read from {w['S']} to {w['R']}")
    if w["M"] + w["F"] != w["N"]:
        bad.append(f"W2: {w['M']} made and {w['F']} refused of {w['N']} units")
    if w["A"]:
        bad.append(f"W2: {w['A']} units left alive by the kills")
    if takeover and w["F"]:
        bad.append(f"W2: {w['F']} creates refused")
    if w["Bb"] and not snap:
        bad.append("W3: a base read for a seek from the first iteration")
    n, packed, raw, base = tarec.seek_blocks(rec, timeline, w["R"], SEEK_LEAD,
                                             None if fresh else w["Bb"])
    if fresh and w["Bb"] != base:
        bad.append(f"W3: {w['Bb']} blocks for the base where a fresh process reads {base}")
    if (w["B"], w["Bp"], w["Bu"]) != (n, packed, raw):
        bad.append(f"W3: {w['B']} blocks decoded, {w['Bp']} bytes read and {w['Bu']} unpacked "
                   f"from {w['S']} to {w['R']}, where the file holds {n}, {packed} and {raw}")
    return bad


def work_summary(w):
    return (f"{w['T']} from {'snapshot' if w['kind'] == 'the snapshot' else 'iteration'} "
            f"{w['S']}, {w['I']} read, {w['B']} blocks, {w['N']} units, cpu {w['C']} ms "
            f"({w['W']} wall)")


def work_check(label, log_path, rec, timeline, takeover, fresh=False):
    """[(label, verdict, detail)]: W1 to W3 of every seek's work line in a lane's log, each
    against the file and timeline it read; with `fresh`, the log's first seek is a fresh
    process's (work_verdict); could not run when the log holds none."""
    try:
        lines = work_lines(Path(log_path).read_text(errors="replace"))
        bad = [f"the seek to {w['T']}: {b}" for i, w in enumerate(lines)
               for b in work_verdict(w, rec, timeline, takeover, fresh and not i)]
    except (OSError, tarec.Unreadable) as e:
        return [(label, UNRUN, str(e))]
    if not lines:
        return [(label, UNRUN, f"no seek's work line in {log_path}")]
    return [(label, FAIL if bad else PASS,
             "; ".join(bad) or f"{len(lines)} seeks: " + "; ".join(map(work_summary, lines)))]


YARD_COUNTS = re.compile(r"(\d+) yards checked at their create, (\d+) differed, (\d+) not checked")


def yard_verdict(label, text):
    """[(label, verdict, detail)]: the yards a recorded create opened, against the ones the
    playing's creates left (tagpu_replay.c, yard_check), from every counts line of a lane's log:
    a difference, or a yard a create that was not made left unchecked, fails; could not run when
    the log holds no counts line."""
    rows = [tuple(map(int, m.groups())) for m in YARD_COUNTS.finditer(text)]
    if not rows:
        return [(label, UNRUN, "no counts line with the yards a create opened")]
    checked, differed, unchecked = rows[-1]
    bad = [f"{d} differed, {u} not checked" for _, d, u in rows if d or u]
    return [(label, FAIL if bad else PASS,
             "; ".join(bad) if bad else f"{checked} checked at their create, all as recorded")]


YARD_DROPPED = re.compile(r"recorder: (\d+) yard events kept out of the file by THE YARD RULE")


def yard_dropped_verdict(label, text):
    """[(label, verdict, detail)]: the yard events the recorder kept out of the file because THE
    YARD RULE would refuse them (tagpu_recorder.c, ev_yard), from every recording's end line of a
    lane's log: any fails, since the engine makes none; could not run with no such line."""
    counts = [int(m.group(1)) for m in YARD_DROPPED.finditer(text)]
    if not counts:
        return [(label, UNRUN, "no recording's end line with the yard events kept out")]
    bad = [n for n in counts if n]
    return [(label, FAIL if bad else PASS,
             f"{sum(bad)} yard events kept out of {len(counts)} recordings" if bad
             else f"none kept out of {len(counts)} recordings")]


UNORDERED = re.compile(r"recorder: (\d+) footprint calls a playing cannot put in their order")

MIL_END = re.compile(r"impai: mil seat=(\d+) level=\S+ .*?\bpredictions=(\d+) refused_predictions=(\d+)")


def predictor_verdict(label, text, need):
    """[(label, verdict, detail)]: the fight predictor's answers in a lane's log, from each ImpAI
    seat's level-end military line (tagpu_impai.c, `impai: mil seat=<i> level=`). The fight content
    is built from the engine's own types at every level init (tagpu_impai.c, impai_fight_build), so
    a prediction refused there is a defect -- content that failed to build, or a side the content
    cannot hold -- and any fails. `need`, the fixture's `predicts`: at least one prediction made, so
    a test group meant to play the predictor cannot pass on its refusal path or without a fight.
    No line: could not run when `need`, else nothing to judge (the lane played no ImpAI seat)."""
    seats = [(int(a), int(b), int(c)) for a, b, c in MIL_END.findall(text)]
    if not seats:
        return [(label, UNRUN, "no ImpAI military's level-end line")] if need else []
    made = sum(n for _, n, _ in seats)
    refused = sum(r for _, _, r in seats)
    detail = ", ".join(f"seat {i}: {n} predictions, {r} refused" for i, n, r in seats)
    if refused:
        return [(label, FAIL, detail)]
    if need and not made:
        return [(label, FAIL, f"{detail}: the test group made no prediction")]
    return [(label, PASS, detail)]


def predictor_check(proc, log_path, need):
    """Any lane that played an ImpAI seat live: L, and a takeover's."""
    label = f"{proc}: the fight predictor's answers"
    try:
        text = Path(log_path).read_text(errors="replace")
    except OSError as e:
        return [(label, UNRUN, str(e))] if need else []
    return predictor_verdict(label, text, need)


NAVAL_MIL = re.compile(r"impai: mil seat=(\d+) level=\S+ .*?\bnaval=(-?\d+)\b")
NAVAL_ECO = re.compile(r"impai: eco seat=(\d+) .*?\bsea_plants=(\d+)\b")


def naval_verdict(label, text):
    """[(label, verdict, detail)]: whether the live lane played ImpAI's naval rule, from each seat's
    level-end lines (tagpu_impai.c): PASS when some seat judged the map naval (`impai: mil ... naval=1`)
    and ordered a sea plant (`impai: eco ... sea_plants>=1`), FAIL otherwise, UNRUN with no military
    line. A test group meant to play the rule must not pass on a game where the rule never fired."""
    naval = {int(s): int(n) for s, n in NAVAL_MIL.findall(text)}
    if not naval:
        return [(label, UNRUN, "no ImpAI military's level-end line")]
    plants = {int(s): int(n) for s, n in NAVAL_ECO.findall(text)}
    detail = ", ".join(f"seat {s}: naval={n} sea_plants={plants.get(s, 0)}" for s, n in sorted(naval.items()))
    ok = any(n == 1 and plants.get(s, 0) >= 1 for s, n in naval.items())
    return [(label, PASS if ok else FAIL, detail)]


def naval_check(proc, log_path):
    """The live lane of a test group whose fixture says `naval`."""
    label = f"{proc}: the naval rule played"
    try:
        text = Path(log_path).read_text(errors="replace")
    except OSError as e:
        return [(label, UNRUN, str(e))]
    return naval_verdict(label, text)


def unordered_verdict(label, text):
    """[(label, verdict, detail)]: the footprint and chain calls the recorder could not give a
    place a playing makes them at (tagpu_recfmt.h, THE CONTEST ORDER: a call from a site the
    recorder's list does not hold, a turn out of slot order, a Teleport move of a unit that is not
    alive), from every recording's end line of a lane's log: any fails, since a playing of such a
    recording can decide a contested cell otherwise; could not run with no such line."""
    counts = [int(m.group(1)) for m in UNORDERED.finditer(text)]
    if not counts:
        return [(label, UNRUN, "no recording's end line with the footprint calls no playing can "
                               "order")]
    bad = [n for n in counts if n]
    return [(label, FAIL if bad else PASS,
             f"{sum(bad)} footprint calls no playing can order in {len(counts)} recordings" if bad
             else f"none in {len(counts)} recordings")]


def unordered_check(proc, log_path):
    """L's log, which records; and any other lane's that recorded too (a takeover's), by its
    recorder's end line."""
    label = f"{proc}: the footprint calls no playing can order"
    try:
        text = Path(log_path).read_text(errors="replace")
    except OSError as e:
        return [(label, UNRUN, str(e))] if proc == "L" else []
    if proc != "L" and not UNORDERED.search(text):
        return []
    return unordered_verdict(label, text)


CONTEST_PLAY = re.compile(r"replay: .*?: (\d+) steps played in the contest order, \d+ units placed "
                          r"at their turn, (\d+) steps whose events the contest order could not "
                          r"hold \(THE CONTEST ORDER\); \d+ Teleport moves played, (\d+) refused")
# the same counts_log's first line, which comes just before its contest line
PLAYED_STEPS = re.compile(r"replay: .* GameTime \d+: (\d+) iterations applied .*?\d+ carry links "
                          r"made, (\d+) refused")


def contest_verdict(label, text, held):
    """[(label, verdict, detail)]: the playing's side of THE CONTEST ORDER (tagpu_replay.c), from
    every playing's counts in a lane's log: a step whose events the order could not hold (its store
    out of room, or its own pass refusing what the reader took), a Teleport move refused, a
    carry link refused, or on a recording whose playing holds its cells (`held`: a skirmish one
    with RECL_CELLS) a step applied that was neither played in the order nor counted out of it,
    fails -- each leaves a contest the recording machine decided to the host's order. Could not
    run: no contest line; a contest line without its counts line before
    it, whose carry links no verdict would then read; or, on a recording whose playing holds its
    cells (`held`: a skirmish one with RECL_CELLS), a playing that applied steps and played none
    in the order, which never engaged it."""
    rows, played = list(CONTEST_PLAY.finditer(text)), list(PLAYED_STEPS.finditer(text))
    if not rows:
        return [(label, UNRUN, "no playing's line with the contest order's counts")]
    if len(played) != len(rows):
        return [(label, UNRUN, f"{len(rows)} contest lines and {len(played)} counts lines with "
                               f"the carry links: not one each")]
    ordered = sum(int(m.group(1)) for m in rows)
    full = sum(int(m.group(2)) for m in rows)
    unmoved = sum(int(m.group(3)) for m in rows)
    links = sum(int(m.group(2)) for m in played)
    # on a recording that holds its cells every step the playing applies is played in the order
    # or counted as held out of it (tagpu_replay.c, co_engage): a step counted as neither went
    # around it
    around = 0
    if held:
        for p, r in zip(played, rows):
            steps, done = int(p.group(1)), int(r.group(1)) + int(r.group(2))
            if steps and not done:
                return [(label, UNRUN, f"a playing applied {steps} steps and played none in the "
                                       f"contest order on a recording that holds its cells")]
            around += abs(steps - done)
    bad = [f"{n} {what}" for n, what in ((full, "steps the contest order could not hold"),
                                         (around, "steps applied that the contest order neither "
                                                  "played nor counted"),
                                         (unmoved, "Teleport moves refused"),
                                         (links, "carry links refused")) if n]
    return [(label, FAIL if bad else PASS,
             "; ".join(bad) if bad else f"{ordered} steps played in the order, every step held, "
                                        f"no move or link refused, {len(rows)} playings")]


def contest_check(proc, log_path, rec):
    label = f"{proc}: the contest order played"
    try:
        text = Path(log_path).read_text(errors="replace")
        h = tarec.header_only(rec)
    except (OSError, tarec.Unreadable) as e:
        return [(label, UNRUN, str(e))]
    return contest_verdict(label, text, "multiplayer" not in h and tarec.holds_cells(h))


def yard_check(proc, log_path):
    try:
        text = Path(log_path).read_text(errors="replace")
    except OSError as e:
        return [(f"{proc}: the yards a create opened", UNRUN, str(e))]
    return yard_verdict(f"{proc}: the yards a create opened", text)


def yard_dropped_check(log_path):
    label = "L: the yard events THE YARD RULE kept out of the file"
    try:
        text = Path(log_path).read_text(errors="replace")
    except OSError as e:
        return [(label, UNRUN, str(e))]
    return yard_dropped_verdict(label, text)


def puppet_counts(proc, rec, d):
    """The three engine checks of a puppet's dump, from `tarec counts`: no COB write, no owner-only
    start and no owner's query the puppet's engine made itself."""
    rc, o = tarec_run("counts", rec, d)
    res = []
    for what, label in (("COB engine writes", "COB write"),
                        ("native owner-only starts", "owner-only start"),
                        ("native owner's queries", "owner's query")):
        hits = [ln.strip() for ln in o.splitlines() if label in ln and not ln.endswith(": 0")]
        res.append((f"{proc}: {what} on a puppet", UNRUN if rc else FAIL if hits else PASS,
                    o.strip() if rc else "; ".join(hits) if hits else f"none ({d.name})"))
    return res


def mobile(img):
    """the unit has a mover: its image's first dword is 1 then (replay-layout.tsv, `mover`)"""
    return struct.unpack_from("<I", img, 0)[0] == 1


def tk_ai(path, tl, T, stop):
    """In timeline `tl` over [T, stop]: its AI seats, those of them that made a unit, and the
    fraction of the AI seats' mobile units alive at T that moved more than 8 wu (None when there
    are none) with their count."""
    h, bl, _ = tarec.load(path, timeline=tl)
    seg = [s for s in tarec.file_segments(path)[0] if s["id"] == tl][0]
    ai = {p["index"] for p in seg["header"]["players"] if p["controller"] == 2}
    w0 = tarec.stream_to(h, bl, want=T)
    start = {slot: struct.unpack_from("<iii", img, 0x6A)
             for slot, img in w0.units.items() if img[0xFF] in ai and mobile(img)}
    moved, made, fresh = set(), set(), set()

    def on_record(w, kind, b):
        if kind == tarec.RK_EV_CREATE and w.tick is not None and w.tick >= T:
            fresh.add(struct.unpack_from("<I", b)[0] - 1)
        if kind is not None or w.tick is None or w.tick < T:
            return
        for slot in list(fresh):
            if slot in w.units:
                made.add(w.units[slot][0xFF])
                fresh.discard(slot)
        for slot, (x, _, z) in start.items():
            img = w.units.get(slot)
            if slot in moved or img is None:
                continue
            x1, _, z1 = struct.unpack_from("<iii", img, 0x6A)
            if ((x1 - x) ** 2 + (z1 - z) ** 2) ** 0.5 > 8 * 65536:
                moved.add(slot)
    tarec.stream_to(h, bl, want=stop, on_record=on_record)
    return ai, made & ai, (len(moved) / len(start) if start else None), len(start)


def tk_moved(path, tl, ordered):
    """How far the ordered unit is, in timeline `tl`, at the GameTime read before its order and
    300 ticks (10 s) later, in wu: (distance, None), or (None, why)."""
    slot, g = ordered["slot"], ordered["at"]
    h, bl, _ = tarec.load(path, timeline=tl)
    seen = {}

    def on_record(w, kind, b):
        # kind None comes before a TICK, with the world still the iteration before it
        if kind is None and w.tick == g and slot in w.units:
            seen[g] = struct.unpack_from("<iii", w.units[slot], 0x6A)

    w = tarec.stream_to(h, bl, want=g + 300, on_record=on_record)
    if w.tick == g + 300 and slot in w.units:
        seen[g + 300] = struct.unpack_from("<iii", w.units[slot], 0x6A)
    if len(seen) < 2:
        return None, f"unit {slot} is not in timeline {tl} at GameTime {g} and {g + 300}"
    (x0, _, z0), (x1, _, z1) = seen[g], seen[g + 300]
    return ((x1 - x0) ** 2 + (z1 - z0) ** 2) ** 0.5 / 65536, None


def tk_checks(fx):
    """The takeover's checks, as the entry's `checks` lists them: an Ordered of (name, verdict,
    detail), each check's reading of the file already started on the offline pool."""
    tk, ran, out = fx["fix"]["takeover"], fx["procs"], fx["out"]
    want = tk.get("checks", [])
    k = fx.get("tk") or {}
    res = Ordered()

    def unrun(name, why):
        res.add((f"takeover {name}", UNRUN, why))

    if ran.get("K") != "ran":
        for name in want:
            unrun(name, "K did not run")
        return res
    T, P, path, tl = k["T"], k["P"], k["file"], k["timeline"]
    if "judge" in want:
        seen, made = k.get("alive_seen"), k.get("made", 0)
        bad = ([f"{len(k['boxes'])} boxes: {', '.join(b['title'] for b in k['boxes'])}"]
               if k["boxes"] else []) + (["ErrorLog.txt"] if k["errorlog"] else []) + \
              (["the window went away"] if k["gone"] else [])
        if seen is None:
            res.add(("takeover judge", UNRUN if not bad else FAIL,
                     "; ".join(bad + ["no `units: alive=` line"])))
        else:
            if seen < 0.9 * made:
                bad.append(f"{seen} units seen of the {made} made")
            res.add(("takeover judge", FAIL if bad else PASS,
                     "; ".join(bad) or f"{seen} units seen at GameTime {k.get('judged_at')} of "
                                       f"the {made} made"))
    if "line" in want:
        def line():
            rc, o = tarec_run("segments", path)
            size = re.search(rf"timeline {tl}: bytes (\d+) to (\d+)", o)
            log = (out / "K" / "tagpu.log").read_text(errors="replace")
            first = re.search(r"recorder: \d+ iterations captured: the first in (\d+) us", log)
            work = next((w for w in work_lines(log) if w["T"] == T), None)
            if work is None:
                return [("takeover line", UNRUN, f"no work line for the seek to {T} in K's log")]
            try:
                bad = work_verdict(work, fx["rec"], 0, True)
            except tarec.Unreadable as e:
                return [("takeover line", UNRUN, str(e))]
            if k["units_refused"]:
                bad.append(f"{k['units_refused']} creates refused")
            return [("takeover line", FAIL if bad else PASS,
                     "; ".join(bad) or
                     f"cpu {work['C']} ms of the game thread, {k['ms']} ms wall (passability {k['passability_ms']}, AI "
                     f"{k['ai_ms']}); {work_summary(work)}; the fork's first iteration "
                     f"{first.group(1) + ' us' if first else 'not in the log'}, its segment "
                     f"{int(size.group(2)) - int(size.group(1)) if size else '?'} bytes; "
                     f"{k['line']}")]
        res.later(line)
    if "orders" in want:
        def orders():
            try:
                d, why = (tk_moved(path, tl, k["ordered"]) if k.get("ordered") else
                          (None, "no order"))
            except tarec.Unreadable as e:
                d, why = None, str(e)
            return [("takeover orders", UNRUN if d is None else PASS if d > 64 else FAIL,
                     why if d is None else
                     f"unit {k['ordered']['slot']} moved {d:.0f} wu from GameTime "
                     f"{k['ordered']['at']} to {k['ordered']['at'] + 300}")]
        res.later(orders)
    if "ai" in want:
        def ai_check():
            import tarewind
            try:
                if "ai_window" not in k:
                    raise tarec.Unreadable("no armed AI activity window")
                start, stop = k["ai_window"]
                ai, made, frac, n = tk_ai(path, tl, start, stop - 1)
                lines = (out / "K" / "tagpu.log").read_text(errors="replace").splitlines()
                active, detail = tarewind.ai_activity(lines, "takeover", start, stop, ai)
                if frac is None:
                    raise tarec.Unreadable(f"the AI seats hold no mobile unit at GameTime {start}")
                return [("takeover ai", PASS if active and frac >= .25 else FAIL,
                         f"{detail}; {frac:.0%} of {n} mobile units moved; "
                         f"construction observed for seats {sorted(made)} (reported only)")]
            except tarec.Unreadable as e:
                return [("takeover ai", UNRUN, str(e))]
        res.later(ai_check)
    if ran.get("F") == "ran":
        res.later(work_check, "F: the seeks' work", out / "F" / "tagpu.log", path, tl, False, True)
    if "fork" in want:
        compare_fork = res.start(tarec_run, "compare-fork", path, tl)
        segments = res.start(tarec_run, "segments", path)
        timelines = [(t, res.start(tarec_run, "check", path, "--timeline", t)) for t in (0, tl)]
        dumps = []
        lossy = res.start(tarec_run, "lossy-check", path, "--timeline", tl)
        for proc, d, how in (("K", out / "K" / f"dump-k{T + tk.get('dump', TAKEOVER_SPAN)}.bin",
                              ("--exact",)),
                             ("F", out / "F" / f"dump-f{fx.get('tk_f', 0)}.bin",
                              ("--puppet", "--seek"))):
            dumps.append((proc, d, d.exists() and
                          res.start(tarec_run, "compare", *how, "--timeline", tl, path, d)))

        def fork():
            parts, bad, unread = [], [], []
            rc, o = compare_fork.result()
            (parts if rc == 0 else bad if rc == 1 else unread).append(f"compare-fork: {o.strip()}")
            rc, o = segments.result()
            m = re.search(r"original sha256 ([0-9a-f]+)", o)
            mine = hashlib.sha256(Path(fx["rec"]).read_bytes()).hexdigest()
            if not m:
                unread.append(f"segments: {o.strip()}")
            elif m.group(1) != mine:
                bad.append("the original's bytes changed")
            else:
                parts.append("the original untouched")
            for t, f in timelines:
                rc, o = f.result()
                (parts if rc == 0 else bad if rc == 1 else unread).append(
                    f"check --timeline {t}: {last(o) if rc == 0 else o.strip()}")
            rc, o = lossy.result()
            (parts if rc == 0 else bad if rc == 1 else unread).append(
                f"lossy-check --timeline {tl}: {last(o) if rc == 0 else o.strip()}")
            try:
                seg = [s for s in tarec.file_segments(path)[0] if s["id"] == tl][0]
                ends = [b for b in seg["blocks"] if b[0] == tarec.RB_END]
                e = tarec.end(ends[0][3]) if ends else None
                if not e or e.get(tarec.RT_END_REASON) != 1 or e["corrections"]:
                    bad.append(f"timeline {tl} ends "
                               + ("with no end block" if not e else
                                  f"{tarec.END_REASONS.get(e.get(tarec.RT_END_REASON))}, "
                                  f"{len(e['corrections'])} corrections"))
            except tarec.Unreadable as ex:
                unread.append(str(ex))
            for proc, d, f in dumps:
                if not f:
                    unread.append(f"no {proc} dump {d.name}")
                    continue
                rc, o = f.result()
                (parts if rc == 0 else bad if rc == 1 else unread).append(
                    f"{proc} {d.stem[5:]}: {last(o) if rc == 0 else o.strip()}")
            return [("takeover fork", FAIL if bad else UNRUN if unread else PASS,
                     "; ".join(bad + unread + parts))]
        res.then(fork)
    if "victory" in want:
        try:
            seg = [s for s in tarec.file_segments(path)[0] if s["id"] == tl][0]
            ends = [b for b in seg["blocks"] if b[0] == tarec.RB_END]
            e = tarec.end(ends[0][3]) if ends else {}
            won = [r for st, r, _, _ in e.get("seats", []) if st == P]
            ok = (e.get(tarec.RT_END_REASON) == 1 and won == [1] and
                  seg["last"] is not None and seg["last"] <= T + TAKEOVER_SPAN)
            res.add(("takeover victory", PASS if ok else FAIL,
                     f"timeline {tl} to GameTime {seg['last']}: "
                     f"{tarec.END_REASONS.get(e.get(tarec.RT_END_REASON), 'no end block')}; "
                     f"player {P} {tarec.RESULTS.get(won[0], won[0]) if won else 'has no result'}"))
        except tarec.Unreadable as ex:
            res.add(("takeover victory", UNRUN, str(ex)))
    return res


# ---- the run --------------------------------------------------------------------------------

def build_dll(stock, cover):
    """The DLL a run uses and the make line that builds it."""
    d = TREE / "tagpu" / "ddraw"
    name = ("ddraw-stocklimits" if stock else "ddraw") + ("-cover" if cover else "") + ".dll"
    make = ("make -C tagpu/ddraw" + (" LIMITS=stock" if stock else "") +
            (" COVER=1" if cover else ""))
    return d / name, make


def chosen_dll(name, args, stock, cover):
    """The DLL `name` runs: the one the command gave, present and current; else the build's,
    built from the tree first when it is missing or older than its sources -- through the run
    lock (tools/runlock.py make), before any game of the run starts, so no game plays a DLL the
    build is replacing."""
    dll, make = build_dll(stock, cover)
    given = args.stock_dll if stock else args.dll
    make = make.split()[1:]
    line = "tools/runlock.py make -- " + " ".join(make)
    if given:
        dll = Path(given).resolve()
        if not dll.exists():
            raise CouldNotRun(f"{name}: no DLL at {dll}")
        if dll.stat().st_mtime < sources_mtime():
            raise CouldNotRun(f"{name}: the DLL given, {dll}, is older than the tree's sources")
        return dll
    if not dll.exists() or dll.stat().st_mtime < sources_mtime():
        say(f"{name}: {dll.name} is {'missing' if not dll.exists() else 'older than its sources'}: "
            f"building it ({line})")
        r = subprocess.run([sys.executable, str(TREE / "tools" / "runlock.py"), "make", "--", *make],
                           cwd=TREE, capture_output=True, text=True)
        if r.returncode != 0 or not dll.exists() or dll.stat().st_mtime < sources_mtime():
            tail = (r.stdout + r.stderr).strip().splitlines()[-5:]
            raise CouldNotRun(f"{name}: {line} failed ({r.returncode}): " + " | ".join(tail))
    return dll.resolve()


# The order a free worker takes queued lanes in: the long ones first -- X, U and K start the
# longest chains a fixture has, and none can start before its fixture's L ends -- then L, then
# the short ones, which fill the run's end. It orders the games only; a lane's own steps and
# every check are the same whatever runs beside it.
LANE_ORDER = "XUKLWRPFQ"


def first_lanes(fxs):
    """The order the fixtures' L lanes are queued in: those whose L starts a long chain (X, U or
    K follows it) first, then the longer games."""
    return sorted(fxs, key=lambda n: (not set("XUK") & set(fxs[n]["want"]), -fxs[n]["fix"]["end"]))


# ---- resuming a run -------------------------------------------------------------------------
#
# A run writes each test group's result into the group's folder the moment its report settles:
# `<group>/verdict.json`, written to a temporary name, flushed and renamed over (tacompat.py's
# pattern), so a group the run did not finish has none. `run`, `landing` and `broad` given
# `--resume DIR` play in DIR again: a group whose verdict file holds a PASS or a FAIL under the
# key this sitting computes is read back -- its summary lines, its checks' verdicts, its recording
# and its coverage files -- and every other group is played whole in an empty folder, its earlier
# one kept beside it as `<group>.earlier` (set_aside): a lane that could not run left its game's
# log there, the only record of why, since the instance's own log is overwritten by later games.
# A FAIL is kept as a FAIL: a resume never plays a failed group again. The landing's two-player
# groups are kept the same way (Run.kept_multiplayer). The verdict file is written after the
# result is stored in this sitting (keep_verdict): a file that cannot be written is said by name,
# the sitting's summary still holds the result, and only a resume loses it, by playing the group
# again.
#
# THE KEY is everything a group's result depends on that its folder does not hold: the tree (HEAD,
# with a worktree git sees no change in; a sitting on a dirty tree is never resumed), the hashes of
# the DLL files the run can load (the default build, the coverage build, the stock-limits coverage
# build, and any the command or a group names) less the time each was linked, which `make` changes
# at every run (tools/dllkey.py: every other byte is the same for the same tree, so a rebuild
# between sittings keeps the key), the fixture's entry and its scenario files'
# hashes, the renderer, the game speed and the turbo, the lanes it plays, whether its dumps are
# kept (broad reads them) and the GameTimes seeded from HEAD (gametimes). A kept result whose key
# differs is refused, naming each field that differs, and its group played again; so is one whose
# coverage files are not the ones it recorded. Every result the summary, the note and the
# coverage check read therefore holds under this sitting's key.
#
# WHAT A STOP LEAVES. A verdict is written only when its report settles with STOP clear. A lane a
# stop cuts short ends could not run -- a game the stop ended under it included (Run.job) -- so its
# group's report settles after STOP is set and writes nothing; and a stop moves a result only
# towards could-not-run or FAIL, never to a PASS. A SIGTERM reaches this process alone, so by
# construction no result a stop touched is kept. A signal to the run's process group (a Ctrl-C at
# the terminal, `timeout`) also reaches its tarec checks, though never its tacli calls, which run in
# sessions of their own (THE STOP): a report that settles between a check's end and this process's
# stop thread setting STOP keeps the FAIL the signal made. The summary names that FAIL, and a run
# without --resume clears it.

VERDICT = "verdict.json"


def write_atomic(path: Path, text: str):
    """`text` at `path` whole or not at all: written beside it, flushed to the disk, renamed over."""
    tmp = path.with_name(path.name + ".tmp")
    with open(tmp, "w") as f:
        f.write(text)
        f.flush()
        os.fsync(f.fileno())
    os.replace(tmp, path)


def keep_verdict(name, path: Path, doc):
    """The verdict file of group `name`, `doc()` written whole at `path` (write_atomic). A file that
    cannot be written, or a result that cannot be put in one, is said by name and kept nowhere: the
    result itself is already stored, and a resumed run plays the group again."""
    try:
        write_atomic(path, json.dumps(doc(), indent=1) + "\n")
    except (OSError, TypeError, ValueError) as e:
        say(f"{name}: its verdict file {path} was not written ({type(e).__name__}: {e}); the "
            f"result stands, and a resumed run plays the group again")


def file_md5(path) -> "str | None":
    """The file's MD5, None when there is no such file."""
    h = hashlib.md5()
    try:
        with open(path, "rb") as f:
            for chunk in iter(lambda: f.read(1 << 20), b""):
                h.update(chunk)
    except FileNotFoundError:
        return None
    return h.hexdigest()


def tree_name(path) -> str:
    """`path` relative to the tree when it is inside it, else absolute: what a key names a file by."""
    p = Path(path).resolve()
    try:
        return str(p.relative_to(TREE))
    except ValueError:
        return str(p)


def tree_key() -> "str | None":
    """HEAD when git sees no change in the worktree, tracked or untracked; None otherwise, since a
    result graded on uncommitted work names no tree another sitting could match."""
    r = subprocess.run(["git", "-C", str(TREE), "status", "--porcelain"], capture_output=True,
                       text=True)
    if r.returncode or r.stdout.strip():
        return None
    return head()


def resume_refusal(resume: str) -> "str | None":
    """Why `--resume DIR` cannot go on, or None, with DIR made when it does not exist yet: a first
    sitting with --resume starts fresh in it. main() asks before a command selects anything, so a
    refusal costs no selection (a landing's plan takes minutes)."""
    if tree_key() is None:
        return (f"--resume {resume}: the worktree has uncommitted or untracked changes: a resumed "
                f"run keeps results keyed by HEAD, so commit first")
    try:
        Path(resume).expanduser().resolve().mkdir(parents=True, exist_ok=True)
    except OSError as e:
        return f"--resume {resume}: not a folder this run can play in ({e.strerror})"
    return None


def run_dlls(args, played=()) -> dict:
    """{name: hash} of the DLL files a run can load: the default build, its coverage build, the
    stock-limits coverage build, the ones the command gave, and `played`, those its groups play.
    Each is hashed less its link time (dllkey.digest), so a `make` between sittings of an
    unchanged tree keeps the key."""
    paths = [build_dll(False, False)[0], build_dll(False, True)[0], build_dll(True, True)[0]]
    paths += [Path(p) for p in (getattr(args, "dll", None), getattr(args, "stock_dll", None)) if p]
    return {tree_name(p): dllkey.digest(p) for p in [*paths, *played]}


def scenario_files(fix) -> dict:
    """{name: MD5} of every scenario file a fixture's lanes apply: each string of its entry that
    names a file under scenarios/, the end scenario and the objective's re-arm."""
    names = {END_SCENARIO.name, REARM_SCENARIO}

    def walk(v):
        if isinstance(v, str):
            if v.endswith(".json") and (SCENARIOS / v).is_file():
                names.add(v)
        elif isinstance(v, dict):
            for x in v.values():
                walk(x)
        elif isinstance(v, list):
            for x in v:
                walk(x)
    walk(fix)
    return {n: file_md5(SCENARIOS / n) for n in sorted(names)}


def cover_files(d: Path) -> dict:
    """{path under `d`: MD5} of every coverage file in a group's folder."""
    return {str(f.relative_to(d)): file_md5(f) for f in sorted(d.rglob("cover-*.bin"))}


def key_differs(then: dict, now: dict) -> list:
    """The fields of two keys that differ, by name; a field that is a table names its entries."""
    out = []
    for k in sorted(set(then) | set(now)):
        a, b = then.get(k), now.get(k)
        if a == b:
            continue
        if isinstance(a, dict) and isinstance(b, dict):
            out += [f"{k} {s}" for s in sorted(set(a) | set(b)) if a.get(s) != b.get(s)]
        else:
            out.append(k)
    return out


def set_aside(d: Path):
    """A group folder a resume plays again, renamed to `<name>.earlier` (replacing an older one)
    rather than deleted, when it holds anything: *resuming a run*."""
    if d.is_dir() and any(d.iterdir()):
        earlier = d.with_name(d.name + ".earlier")
        shutil.rmtree(earlier, ignore_errors=True)
        d.rename(earlier)
    else:
        shutil.rmtree(d, ignore_errors=True)


def read_kept(d: Path, key: dict) -> "tuple[dict | None, str | None]":
    """(the verdict file in `d`, None) when it is kept under `key`; (None, why) when it is refused;
    (None, None) when there is none."""
    f = d / VERDICT
    if not f.is_file():
        return None, None
    try:
        doc = json.loads(f.read_text())
    except (OSError, ValueError) as e:
        return None, f"{VERDICT} unreadable: {e}"
    if doc.get("result") not in ("pass", "fail"):
        return None, f"its result is {doc.get('result')!r}"
    differ = key_differs(doc.get("key") or {}, key)
    if differ:
        return None, f"its key differs: {', '.join(differ)}"
    if cover_files(d) != doc.get("covers"):
        return None, "its coverage files are not the ones it recorded"
    return doc, None


class Run:
    """`fixes` the fixtures by name (fixtures.json's, or measure's scenarios); `measure` runs L
    and P only, with no dump and no check, for the coverage files.

    A fixture's report (fixture_report: its checks, then its lines of the summary) starts on the
    report threads when its last lane ends -- `left` counts the lanes queued or running, and a
    lane queues the lanes that follow it before it ends -- so the checks of one fixture overlap
    the games of the others.

    With `args.resume` the run plays in a folder an earlier sitting left: a group with a kept
    result there (read_kept, *resuming a run*) is not queued, and its report is the kept one."""

    gdi = False

    def __init__(self, names, args, out, fixes=None, measure=False, takeover=None):
        fixes = fixes or fixtures()
        refuse_unended({n: fixes[n] for n in names})
        self.q = queue.PriorityQueue()
        self.seq = itertools.count()
        self.lock = threading.Lock()
        self.pending = 0
        self.left = {}
        self.reports = {}
        self.keys = {}
        self.kept = []
        self.resuming = bool(getattr(args, "resume", None))
        self.tree = tree_key()
        if self.resuming and self.tree is None:
            raise CouldNotRun("the worktree has uncommitted or untracked changes: a resumed run "
                              "keeps results keyed by HEAD, so commit first")
        self.report_pool = ThreadPoolExecutor(max_workers=max(1, len(names)),
                                              thread_name_prefix="report")
        self.fx = {}
        self.out = out
        self.measure = measure
        self.keep = bool(getattr(args, "keep", False))
        # the passing lanes' instances kept too: --keep, which the broad tier's kept dumps do not imply
        self.keep_instances = bool(getattr(args, "keep_instances", self.keep))
        self.game_speed = getattr(args, "game_speed", TEST_GAME_SPEED)
        self.turbo = getattr(args, "turbo", 0)
        self.kind = getattr(args, "cmd", "run")
        self.what = getattr(args, "what", "tareplay")
        # `run --gdi`: every lane of the run renders with GDI (GDI_LEVER) and the run takes no GPU
        # token. Its record, puppets, round trips and seeks then share one renderer, so each
        # comparison the run makes stays within it; `landing` and `broad` have no such option and
        # play the players' renderer
        self.gdi = bool(getattr(args, "gdi", False))
        # what the estimate keys a lane's past times by: the pacing, the build's kind, the renderer
        self.variant = (f"gs{self.game_speed}-turbo{self.turbo}"
                        f"{'-cover' if getattr(args, 'cover', False) else ''}"
                        f"{'-gdi' if self.gdi else ''}")
        h = head()
        for name in names:
            fix = fixes[name]
            counts_options(fix)
            stock = fix.get("dll") == "stock"
            # a cost game measures the build a player runs, never the instrumented one
            cover = bool(getattr(args, "cover", False)) and not fix.get("cost")
            dll = chosen_dll(name, args, stock, cover)
            Ts = gametimes(name, fix["end"], h, fix.get("trips", 3), fix.get("first", 301),
                           fix.get("last_min"), fix.get("last_max"))
            # `takeover`, (player, at) of `tareplay.py takeover`: L, K and F alone
            want = (("L", "K", "F") if takeover else ("L", "P") if measure else
                    ("L",) if fix.get("cost") else procs(fix))
            self.fx[name] = {"name": name, "fix": fix, "dll": dll, "Ts": Ts, "out": out / name,
                             "problems": [], "rt": {}, "passed": [], "held": [],
                             "procs": {}, "cover": cover, "measure": measure,
                             "game_speed": fixture_speed(fix, self.game_speed),
                             "turbo": [(p, turbo_lane(fix, p, self.turbo)) for p in want
                                       if turbo_lane(fix, p, self.turbo)],
                             "map": dll.with_suffix(".map"), "want": want,
                             "tk_ask": takeover or (None, None)}
            if measure:
                say(f"{name}: recorded to GameTime {fix['end']} and played")
            elif fix.get("cost"):
                say(f"{name}: recorded to GameTime {fix['end']} for its cost and size")
            else:
                say(f"{name}: T1 {Ts[0]}, round trips {' '.join(map(str, Ts[1:]))}, "
                    f"Tlast {Ts[-1]}")
        self.dlls = run_dlls(args, [fx["dll"] for fx in self.fx.values()])
        # measure's groups have no report, so they have no key and nothing of theirs is kept
        for name, fx in self.fx.items() if not measure else ():
            self.keys[name] = self.group_key(fx)
            if not self.resuming:
                (fx["out"] / VERDICT).unlink(missing_ok=True)
                continue
            doc, why = read_kept(fx["out"], self.keys[name])
            if why:
                say(f"{name}: the kept result is refused, {why}; played again")
            if doc:
                self.adopt(name, doc)
            else:
                set_aside(fx["out"])
        for name in first_lanes(self.fx):
            if name not in self.kept:
                self.put(name, "L")

    def group_key(self, fx):
        """The key a group's result is kept under (*resuming a run*)."""
        return {"tree": self.tree, "dlls": self.dlls, "dll": tree_name(fx["dll"]),
                "fixture": fx["fix"], "scenarios": scenario_files(fx["fix"]),
                "renderer": "gdi" if self.gdi else "players", "game_speed": self.game_speed,
                "fixture_speed": fx["game_speed"], "turbo": self.turbo,
                "lanes": "".join(fx["want"]), "keep": self.keep, "gametimes": fx["Ts"]}

    def adopt(self, name, doc):
        """A group's kept result as its report: its summary lines, and the fields the commands
        read after the report (its verdicts, its lanes, its recording)."""
        fx = self.fx[name]
        fx["verdicts"] = [tuple(v) for v in doc["verdicts"]]
        fx["procs"], fx["problems"] = doc["procs"], [tuple(p) for p in doc["problems"]]
        if doc.get("rec"):
            fx["rec"] = fx["out"] / doc["rec"]
        lines = [ln.replace(doc["out"], str(fx["out"])) for ln in doc["lines"]]
        got = Future()
        got.set_result((lines, doc["failed"], doc["unrun"]))
        self.reports[name] = got
        self.kept.append(name)
        say(f"{name}: kept from the earlier sitting: {doc['result']}")

    def settle(self, name):
        """The group's report, and its verdict file when it settles as a PASS or a FAIL with the
        run not stopping (*resuming a run*, WHAT A STOP LEAVES). The report is the result: a
        verdict file that cannot be written is said by name and costs only the resume, which then
        plays the group again."""
        fx = self.fx[name]
        got = journaled_report(fx, self.keep)
        lines, failed, unrun = got
        key = self.keys.get(name)
        if key is not None and not STOP.is_set() and (failed or not unrun):
            rec = fx.get("rec")
            keep_verdict(name, fx["out"] / VERDICT, lambda: {
                "key": key, "result": "fail" if failed else "pass", "out": str(fx["out"]),
                "lines": lines, "failed": failed, "unrun": unrun,
                "verdicts": fx.get("verdicts", []), "procs": fx["procs"],
                "problems": fx["problems"],
                "rec": str(Path(rec).relative_to(fx["out"])) if rec else None,
                "covers": cover_files(fx["out"])})
        return got

    def multiplayer_key(self, build, dll):
        """The key a two-player group's result is kept under: its tools' own settings are the
        tree's, and its form (`mp_impai`) the landing's."""
        return {"tree": self.tree, "dlls": self.dlls, "dll": tree_name(dll),
                "group": mp_item(build), "impai": getattr(self, "mp_impai", False)}

    def kept_multiplayer(self, dlls):
        """{build: (reach, problems)} of the two-player groups of {build: DLL} a resumed run keeps;
        every other group's folder set aside (set_aside), to be played whole."""
        kept = {}
        for build, dll in dlls.items():
            d = self.out / mp_item(build)
            doc, why = None, None
            if self.resuming:
                doc, why = read_kept(d, self.multiplayer_key(build, dll))
            if why:
                say(f"{mp_item(build)}: the kept result is refused, {why}; played again")
            if doc:
                kept[build] = ({tuple(k) for k in doc["reach"]}, doc["problems"])
                self.kept.append(mp_item(build))
                say(f"{mp_item(build)}: kept from the earlier sitting: {doc['result']}")
            else:
                set_aside(d)
        return kept

    def settle_multiplayer(self, build, dll, reach, problems):
        """A two-player group's verdict file, written as Run.settle writes a test group's, once
        its result is in `mp_results`."""
        if STOP.is_set():
            return
        d = self.out / mp_item(build)
        keep_verdict(mp_item(build), d / VERDICT, lambda: {
            "key": self.multiplayer_key(build, dll), "result": "fail" if problems else "pass",
            "reach": sorted(map(list, reach)), "problems": problems,
            "covers": cover_files(d)})

    def put(self, name, proc):
        with self.lock:
            self.pending += 1
            self.left[name] = self.left.get(name, 0) + 1
        self.q.put((LANE_ORDER.index(proc), next(self.seq), name, proc))

    def done(self, name):
        """A lane has ended and given its slot back. `pending` reaching 0 is for good: a lane
        queues the lanes that follow it (put) before its own done, and nothing else queues one
        after the run starts, so the run's game slots then go to the checks (GameSlots.lanes_end)."""
        with self.lock:
            self.pending -= 1
            self.left[name] -= 1
            last = self.left[name] == 0
            over = self.pending == 0
        if last and not self.measure:
            self.report_of(name)
        if over:
            self.slots.lanes_end()

    def report_of(self, name):
        """The future of the fixture's report, started once: when its last lane ends, or by
        report() for a fixture a stopped run left with lanes never run."""
        with self.lock:
            if name not in self.reports:
                self.reports[name] = self.report_pool.submit(self.settle, name)
            return self.reports[name]

    def job(self, w, name, proc):
        """One process. Anything that stops it short of its claim -- a tool's timeout, an
        unexpected answer, a stopped run -- is recorded as could not run, never lost."""
        fx = self.fx[name]
        Ts, out = fx["Ts"], fx["out"] / proc
        t0 = time.time()
        say(f"{name} {proc}: start on {w.name}")
        w.lane = (name, proc)
        J.start(name, proc, instance=w.name, display=str(w.xvfb.display),
                gt_target=lane_target(fx, proc))
        w.watch_caps()
        try:
            stopping()
            w.game_speed = NORMAL_GAME_SPEED if proc == "W" else self.game_speed
            w.turbo = turbo_lane(fx["fix"], proc, self.turbo)
            w.held = held_lane(fx["fix"], proc)
            w.exact = proc in ("L", "K")
            # a `nodraw` fixture plays every lane on GDI, the renderer no-draw runs on, and L,
            # the owner's game, under the shadow, no-draw and the pose check (THE SHADOW)
            nd = bool(fx["fix"].get("nodraw"))
            w.gdi = self.gdi or nd
            w.nodraw = w.posecheck = w.shadow = nd and proc == "L"
            if proc == "L":
                cost = bool(fx["fix"].get("cost"))
                fx["rec"] = live(w, fx, None if fx["measure"] or cost else Ts, out)
                h = tarec.header_only(str(fx["rec"]))
                fx["viewed"] = h["options"]["viewed"]
                if not fx["measure"]:
                    # the decode cache filled while the next lanes play (reccache.py): every
                    # check of the report, and the K and X lanes' files after L's, read it
                    fx["warm"] = offline().submit(tarec_run, "info", fx["rec"])
                if "K" in fx["want"]:
                    T, fx["tk_P"] = tk_point(fx, h, *fx["tk_ask"])
                    try:
                        fx["tk_T"] = tarec.takeover_at(str(fx["rec"]), 0, T)
                    except tarec.Unreadable as e:
                        raise CouldNotRun(f"the takeover's start for {T}: {e}")
                    if fx["tk_T"] != T:
                        say(f"{name}: the takeover asked for at {T} starts at {fx['tk_T']}")
                for p in fx["want"][1:]:
                    if p != "F":                # F follows K, which it reads
                        self.put(name, p)
            elif proc == "P" and fx["measure"]:
                play(w, fx, fx["rec"], out, "P", [], [])
            elif proc == "P":
                play(w, fx, fx["rec"], out, "P", [(f"p{Ts[0]}", Ts[0]), (f"p{Ts[-1]}", Ts[-1])],
                     [f"p{Ts[0]}", f"p{Ts[-1]}"])
            elif proc == "R":
                arms = [(f"r{Ts[0]}", Ts[0])] + [(f"rt{T}c", T + CONTINUE) for T in Ts[1:]]
                fx["rt"] = play(w, fx, fx["rec"], out, "R", arms, [n for n, _ in arms],
                                [(f"rt{T}", T) for T in Ts[1:]])
            elif proc == "K":
                fx["tk"] = takeover_k(w, fx, out)
                self.put(name, "F")
            elif proc == "F":
                fx["tk_f"] = takeover_f(w, fx, out)
            elif proc == "X":
                fx["xres"] = forks_lane(w, fx, out)
            elif proc == "U":
                fx["ures"] = rewind_lane(w, fx, out)
            elif proc == "W":
                fx["wres"] = watch_lane(w, fx, fx["rec"], out, Ts[0])
            else:
                fresh(w, fx, fx["rec"], out, Ts[0])
            # every game of the lane has ended (each lane stops its last): a refusal of the GPU
            # memory cap anywhere in them fails the lane by name, and its checks still run
            refused = w.cap_failure()
            if refused:
                w.keep = True
                fx["problems"].append((proc, "FAILED", refused))
                say(f"{name} {proc}: FAILED: {refused}")
            fx["procs"][proc] = "ran"
            w.lane = None
            J.finish(name, proc, "fail" if refused else "done", refused)
        except Exception as e:
            # THE STOP ends the games under the lanes, which then read as games that exited: a
            # stopped run's lane could not run, never a failure of the change (WHAT A STOP LEAVES)
            kind = "FAILED" if isinstance(e, Failed) and not STOP.is_set() else "could not run"
            why = str(e) if isinstance(e, (CouldNotRun, Failed)) else f"{type(e).__name__}: {e}"
            fx["procs"][proc] = kind
            fx["problems"].append((proc, kind, why))
            say(f"{name} {proc}: {kind}: {why}")
            w.lane = None
            w.keep = True
            J.finish(name, proc, "fail" if kind == "FAILED" else "unrun", why.splitlines()[0])
            # the lanes this one queues on success never start: L queues all the others, K its F
            J.never(name, fx["want"][1:] if proc == "L" else ["F"] if proc == "K" else [],
                    f"{proc} did not finish")
            try:
                w.collect(out)
            except Exception:
                pass
            # A guard stop blocks the game thread, so its GUI cannot perform a
            # graceful exit. The next job may reuse this worker only after the
            # owned process has ended, even when collecting artifacts failed.
            try:
                w.stop(hard=True)
            except Exception as cleanup:
                self.cap_problem(w, fx, name, proc, why)
                why = f"failed game cleanup: {cleanup}"
                fx["problems"].append((proc, "could not run", why))
                say(f"{name} {proc}: {why}; retiring {w.name}")
                return False
            self.cap_problem(w, fx, name, proc, why)
        say(f"{name} {proc}: {time.time() - t0:.0f} s")

    def cap_problem(self, w, fx, name, proc, why):
        """A failed lane's refusals of the GPU memory cap, a problem of their own unless its
        failure already is one: a pass that lost its memory is often why the lane failed."""
        try:
            refused = w.cap_failure()
        except OSError as e:
            fx["problems"].append((proc, "could not run", f"the log could not be read for the GPU "
                                                           f"memory cap's refusals: {e}"))
            return
        if refused and not why.startswith(talog.CAP_FAILED):
            fx["problems"].append((proc, "FAILED", refused))
            say(f"{name} {proc}: FAILED: {refused}")

    def worker(self):
        try:
            w = Worker(self.out)
        except Exception as e:
            say(f"a worker did not start: {e}")
            return
        w.keep = self.keep_instances
        with LIVE_LOCK:
            LIVE[id(w)] = w
        try:
            while not STOP.is_set():
                try:
                    _, _, name, proc = self.q.get(timeout=2)
                except queue.Empty:
                    with self.lock:
                        if self.pending == 0:
                            return
                    continue
                # a stopped run's take returns no slot, and the job then ends could not run at
                # its first stopping() without starting a game
                held = self.slots.take(1, lane=True)
                retired = False
                try:
                    retired = self.job(w, name, proc) is False
                    if retired:
                        return
                finally:
                    # a worker retires when its cleanup could not end its game, which may still
                    # be on the GPU: its slot stays taken for the rest of the run (GameSlots.retire)
                    if retired:
                        self.slots.retire(held)
                    else:
                        self.slots.give(held)
                    self.done(name)
        finally:
            try:
                w.close()
            finally:
                with LIVE_LOCK:
                    LIVE.pop(id(w), None)

    def multiplayer_lane(self, build):
        """The landing's two-player group of `build` beside the test groups' lanes: two of the
        run's game slots (GameSlots) for the host and the joiner, one of them given back when the
        game ends and the other kept for its playing. Its result goes to `mp_results`, and its
        verdict file is written (settle_multiplayer); a stopped run plays nothing more."""
        dll = self.multiplayer[build]
        try:
            held = self.slots.take(2, lane=False)
        except ValueError as e:
            self.mp_results[build] = (set(), [f"MULTIPLAYER {build}: could not run: {e}"])
            return

        def game_over():
            nonlocal held
            if held == 2:
                self.slots.give(1)
                held = 1
        try:
            if STOP.is_set():
                return
            try:
                reach, trouble = multiplayer_group(build, dll, self.out, self.keep, game_over,
                                                   getattr(self, "mp_impai", False))
            except Exception as e:
                self.mp_results[build] = (set(), [f"MULTIPLAYER {build}: could not run: "
                                                  f"{type(e).__name__}: {e}"])
                return
            self.mp_results[build] = (reach, trouble)
            self.settle_multiplayer(build, dll, reach, trouble)
        finally:
            self.slots.give(held)


class GameSlots:
    """The games a run plays at once, shared by its workers' lanes and the landing's two-player
    groups: never more than runlock.games(), the grant the run lock gave.

    A lane waiting for a slot goes before a two-player group, which takes its two only when two
    are free and no lane waits. So the groups play on the slots the lanes leave idle -- the run's
    tail, where its last long lanes play on alone -- and hold a waiting lane back no longer than
    their own games; and neither starves: a group's two come free once the queue is empty.

    The slots and the run lock's game seats agree: both number games(), and every game a slot
    holder launches takes one seat (runlock.py, THE GAME SEATS), so the holders of all the slots
    hold no more seats than there are. A group's peers wait for each other in the battle room, so
    it needs both its seats at once: it takes its two slots together, and a run granted fewer than
    two games plays no group at all (run_threads refuses them by name before a game starts), since
    the joiner's launch would wait for the seat the host holds while the host waits for the joiner.

    A slot whose game may still be running is never given back (`retire`): a worker whose cleanup
    could not end its game leaves that game holding GPU memory and a seat, so the run plays one
    game fewer at once from then on, and a taker that asks more than is left is refused rather
    than waiting for slots that will never come free.

    A taker never waits past a stop: `take` then returns 0 slots.

    THE LENDING. Once the lanes are over (lanes_end: no lane is queued or running, and none will
    be) a free slot that no two-player group still has to take is handed to the offline pool for
    good: `spare(k)` is called with the k slots, which leave `total` and `free` and count in
    `lent`. The `groups` that have not yet asked keep two free slots each, so a group finds its
    two as it would have; a retired slot is never lent, since its game may still run. So no slot
    is both a game's and the pool's, and no game waits for a check."""

    def __init__(self, total, groups=0, spare=lambda k: None):
        self.total, self.free, self.lanes_waiting = total, total, 0
        self.groups, self.spare, self.lent, self.lanes_over = groups, spare, 0, False
        self.cv = threading.Condition()

    def take(self, n, lane):
        """`n` slots once they are free (a lane's before a group's), how many were taken. More
        than the run has, or has left once slots are retired, would wait forever, and is refused
        (ValueError)."""
        lend = 0
        try:
            with self.cv:
                self.lanes_waiting += lane
                try:
                    while not (self.free >= n and (lane or not self.lanes_waiting)):
                        if n > self.total:
                            raise ValueError(f"{n} game slots asked of a run of {self.total}")
                        if STOP.is_set():
                            return 0
                        self.cv.wait(1)
                    self.free -= n
                    return n
                finally:
                    self.lanes_waiting -= lane
                    if not lane:
                        # a group asks once: taken, refused or stopped, it reserves nothing more
                        self.groups -= 1
                    self.cv.notify_all()
                    lend = self._lendable()
        finally:
            if lend:
                self.spare(lend)

    def give(self, n):
        with self.cv:
            self.free += n
            self.cv.notify_all()
            lend = self._lendable()
        if lend:
            self.spare(lend)

    def retire(self, n):
        """`n` taken slots kept for the rest of the run: their games may still be running."""
        with self.cv:
            self.total -= n
            self.cv.notify_all()

    def lanes_end(self):
        """No lane will take a slot again (Run.done): the free slots past the groups' go to the
        pool, and every slot given back from now on."""
        with self.cv:
            self.lanes_over = True
            lend = self._lendable()
        if lend:
            self.spare(lend)

    def _lendable(self):
        """The slots lent now (THE LENDING), taken out of `total` and `free`; the caller holds cv
        and calls spare() with them once it has let go of it."""
        if not self.lanes_over:
            return 0
        k = self.free - 2 * max(0, self.groups)
        if k <= 0:
            return 0
        self.free -= k
        self.total -= k
        self.lent += k
        return k


def cost_line(fx):
    """The recorder's own account of a cost game, reported and never failed (OQ5): its capture
    cost per iteration and the file's size, extrapolated to an hour of game time."""
    log = (fx["out"] / "L" / "tagpu.log").read_text(errors="replace")
    cap = re.search(r"recorder: (\d+) iterations captured: the first in \d+ us, the rest in "
                    r"(\d+) us on average and (\d+) us at most", log)
    size = re.search(r"recorder: writer: .* closed: (\d+) iterations .* stream (\d+) KB of records "
                     r"written as (\d+) KB", log)
    if not cap or not size:
        return "COST: the recorder's capture or close line is missing from L's log"
    n, raw, kb = int(size.group(1)), int(size.group(2)), int(size.group(3))
    if not n:
        return "COST: the recording closed with no iteration"
    hour = 30 * 3600 / n
    return (f"COST: {cap.group(1)} iterations, {cap.group(2)} us an iteration on average, "
            f"{cap.group(3)} us at most; {kb / 1024:.1f} MB ({raw / 1024:.1f} MB of records), "
            f"{kb / 1024 * hour:.0f} MB an hour of game time at that rate")


def fixture_report(fx, keep):
    """One fixture's part of the summary: (lines, failed, unrun) -- its lanes' problems and every
    check of the lanes that ran -- with its passing dumps deleted unless `keep`. It runs once the
    fixture's lanes have all ended (Run.done), so nothing else writes fx while it reads it."""
    if fx.get("warm"):
        fx["warm"].result()             # the cache filled once, not by every check at once
    failed = unrun = False
    cost = bool(fx["fix"].get("cost"))
    lines = [f"== {fx['name']}: " + ("the cost game" if cost else
                                      f"T {' '.join(map(str, fx['Ts']))}") +
             f"; game speed {fx['game_speed']} ({fx['game_speed'] / NORMAL_GAME_SPEED:g}x "
             f"target; W uses 10); "
             + (f"turbo={fx['turbo'][0][1]} on {' '.join(p for p, _ in fx['turbo'])}; "
                if fx["turbo"] else "turbo=0; ")
             + f"{fx['out']}"]
    for proc, kind, why in fx["problems"]:
        lines.append(f"   {proc} {kind.upper()}: {why}")
        failed |= kind == "FAILED"
        unrun |= kind != "FAILED"
    if cost:
        if fx["procs"].get("L") == "ran":
            lines.append("   " + cost_line(fx))
            label, verdict, detail = codec_check(tarec_run("info", fx["rec"])[1])
            fx["verdicts"] = [(label, verdict, detail)]
            lines.append(f"   {verdict:4}  {label}: {detail}")
            failed |= verdict == FAIL
            unrun |= verdict == UNRUN
        elif "L" not in fx["procs"]:
            lines.append("   L NEVER RAN")
            unrun = True
        return lines, failed, unrun
    for proc in fx["want"]:
        if proc not in fx["procs"]:
            lines.append(f"   {proc} NEVER RAN")
            unrun = True
    if fx["procs"].get("L") != "ran":
        return lines, failed, unrun
    planned = [checks(fx)] + ([tk_checks(fx)] if "K" in fx["want"] else [])
    fx["verdicts"] = [r for p in planned for r in p.results()]
    for label, verdict, detail in fx["verdicts"]:
        lines.append(f"   {verdict:4}  {label}: "
                     + (detail.splitlines()[0] if verdict == PASS
                        else detail.replace("\n", "\n         ")))
        failed |= verdict == FAIL
        unrun |= verdict == UNRUN
    for T in fx["Ts"][1:]:
        if f"rt{T}" in fx["rt"]:
            lines.append(f"         {fx['rt'][f'rt{T}']}")
    if not keep:
        # a dump any check did not pass on stays, whatever else passed on it
        for f in set(map(str, fx["passed"])) - set(map(str, fx["held"])):
            Path(f).unlink(missing_ok=True)
    return lines, failed, unrun


def journaled_report(fx, keep):
    """fixture_report, its checks told to the journal: how many passed, and every one that did
    not by its label and the first line of its detail."""
    J.start(fx["name"], "checks")
    try:
        got = fixture_report(fx, keep)
    except Exception as e:
        J.finish(fx["name"], "checks", "unrun", f"{type(e).__name__}: {e}")
        raise
    v = fx.get("verdicts", [])

    def named(verdict):
        return [f"{label}: {detail.splitlines()[0] if detail else ''}"[:160]
                for label, vd, detail in v if vd == verdict]
    fails, unrun = named(FAIL), named(UNRUN)
    J.checks(fx["name"], sum(vd == PASS for _, vd, _ in v), fails, unrun)
    J.finish(fx["name"], "checks", "fail" if fails else "unrun" if unrun or not v else "pass")
    return got


def lane_target(fx, proc):
    """The GameTime a lane plays to, where one GameTime says how far it has come: None for the
    lanes whose course is not a run up the clock (K, F, X, U, W)."""
    Ts = fx.get("Ts")
    if proc == "L" or (proc == "P" and fx["measure"]):
        return fx["fix"]["end"]
    if not Ts:
        return None
    return {"P": Ts[-1], "R": Ts[-1] + CONTINUE, "Q": Ts[0]}.get(proc)


def renderer_line(run) -> str:
    """The summary's first line: the renderer every lane of the run played on."""
    if run.gdi:
        return "renderer: GDI (--gdi), every lane; no comparison here crosses renderers"
    return "renderer: the players' (the default)"


def report(run):
    """The summary, fixture by fixture in the run's order, each from its report (Run.report_of);
    a resumed run names the groups it kept after the renderer."""
    failed = unrun = False
    lines = [renderer_line(run)]
    if run.kept:
        lines.append(f"resumed: kept from the earlier sitting: {' '.join(run.kept)}")
    for name in run.fx:
        got, f, u = run.report_of(name).result()
        lines += got
        failed |= f
        unrun |= u
    text = "\n".join(lines).replace(f"{run.out}/", "") + "\n"
    print(text, end="")
    (run.out / "summary.txt").write_text(text)
    return 1 if failed else 2 if unrun else 0


def cmd_run(args):
    names = list(fixtures()) if args.fixtures == ["all"] else args.fixtures
    unknown = [n for n in names if n not in fixtures()]
    if unknown:
        print(f"tareplay: no fixture {', '.join(unknown)} (tareplay.py list)", file=sys.stderr)
        return 2
    out = out_dir(args)
    say(f"tareplay: {len(names)} fixtures, {args.j} at once, into {out}")
    try:
        run = Run(names, args, out)
    except CouldNotRun as e:
        print(f"tareplay: {e}", file=sys.stderr)
        return 2
    run.j = args.j
    run_threads(run)
    status = report(run)
    if STOP.is_set():
        return status or 2
    return status


def queued_lanes(run):
    """The lanes `run` plays: every lane of each group it does not keep from an earlier sitting."""
    return sum(len(fx["want"]) for name, fx in run.fx.items() if name not in run.kept)


def game_lanes(run):
    """The games `run` plays at once, the lanes it declares to the run lock: its workers, and no
    more than the lanes it queues; and when it plays two-player groups, at least the host and the
    joiner of each, which play at once on the slots the lanes leave (GameSlots)."""
    return max(min(run.j, queued_lanes(run)), 2 * len(getattr(run, "multiplayer", ())))


def run_threads(run):
    """The run's workers and its two-player groups (`run.multiplayer`, {build: DLL}) to their end,
    under the machine's run lock (tools/runlock.py), which is taken first and held until the
    process ends; SIGINT or SIGTERM stops every worker's game at once (THE STOP). The workers play a
    game each and the groups two, every game on a slot of GameSlots: never more than -j workers,
    nor more games at once than the run lock's games(), its GPU tokens. The hold asks beside the
    lanes for the offline pool's workers, and the pool runs no more than it was granted, and
    game_slots() more for each game slot no game will take again (GameSlots, THE LENDING)."""
    global J
    lanes = game_lanes(run)
    runlock.hold(TREE, run.what, lanes, gpu=not run.gdi, suite="replay", workers=offline_workers(lanes))
    run.j = min(run.j, runlock.games(), queued_lanes(run))
    run.mp_results = {}
    why = runlock.together(2, "the two-player game") if getattr(run, "multiplayer", None) else None
    if why:
        say(f"multiplayer: could not run: {why}")
        run.mp_results = {b: (set(), [f"MULTIPLAYER {b}: could not run: {why}"])
                          for b in run.multiplayer}
        run.multiplayer = {}
    pool = offline(run.j)
    run.slots = GameSlots(runlock.games(), groups=len(getattr(run, "multiplayer", ())),
                          spare=lambda k: pool.widen(runlock.game_slots() * k))
    if not run.pending:
        run.slots.lanes_end()           # every group kept: no lane will ever take a slot
    J = journal(run)
    threads = [threading.Thread(target=run.worker) for _ in range(run.j)]
    threads += [threading.Thread(target=run.multiplayer_lane, args=(b,))
                for b in getattr(run, "multiplayer", ())]
    watch_signals()
    for t in threads:
        t.start()
    while any(t.is_alive() for t in threads):
        time.sleep(1)


def journal(run):
    """The run planned for the journal: each fixture's lanes on -j game workers in the order a
    free worker takes them (LANE_ORDER, then the fixtures' L order), each after the lane it reads,
    and its checks after them all on the offline pool, which never waits for a game."""
    rank = {n: k for k, n in enumerate(first_lanes(run.fx))}
    items = []
    for name, fx in run.fx.items():
        if name in run.kept:
            continue
        steps = [{"id": p, "pool": "game", "order": LANE_ORDER.index(p) * 1000 + rank[name],
                  "after": [] if p == "L" else ["K"] if p == "F" else ["L"]}
                 for p in fx["want"]]
        if not run.measure:
            steps.append({"id": "checks", "pool": "offline", "order": 10 ** 6,
                          "after": list(fx["want"])})
        items.append((name, steps))
    for build in getattr(run, "multiplayer", ()):
        items.append((mp_item(build), [{"id": "game", "pool": "game", "order": 10 ** 5},
                                       {"id": "play", "pool": "game", "order": 10 ** 5,
                                        "after": ["game"]},
                                       {"id": "checks", "pool": "offline", "order": 10 ** 6,
                                        "after": ["play"]}]))
    names = list(run.fx)
    title = (f"tareplay {run.kind} " + (" ".join(names) if len(names) <= 3 else
                                        f"({len(names)} fixtures)") + f" -j {run.j}")
    return tarun.begin("tareplay", items, kind=run.kind, title=title, gate=True,
                       pools={"game": run.j, "offline": 0}, variant=run.variant,
                       summary=str(run.out / "summary.txt"))


def out_dir(args):
    base = Path(os.environ.get("TAREPLAY_OUT") or
                Path.home() / ".local" / "share" / "ta-replay" / "runs")
    resume = getattr(args, "resume", None)
    if resume:
        out = Path(resume).expanduser()
    else:
        out = Path(args.out) if args.out else base / datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
    out = out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    # every tarec this run starts, in this process or a child, shares one decode cache, which no
    # other run reads and which goes when the run does (reccache.py)
    cache = out / "tarec-cache"
    os.environ[reccache.ENV] = str(cache)
    atexit.register(shutil.rmtree, cache, ignore_errors=True)
    # a tarec process runs one thread of numpy and numba work: their default pools spin beside it
    # for nothing (MEASURED 2026-10-08: `check` on a forks file 10.4 s wall either way, 13.8 s of
    # CPU by default and 10.2 s with one thread), CPU the games and the other checks then lack
    for var in ("OMP_NUM_THREADS", "OPENBLAS_NUM_THREADS", "MKL_NUM_THREADS", "NUMBA_NUM_THREADS"):
        os.environ.setdefault(var, "1")
    return out


# the recorder's own instrumented sources (the Makefile's COVERED beside the sim files)
RECORDER_COVERED = {"src/tagpu_recorder.c", "src/tagpu_recwriter.c", "src/tagpu_recreader.c",
                    "src/tagpu_replay.c", "src/tagpu_recfile.c", "src/tagpu_reccodec.c",
                    "src/tagpu_reclossy.c",
                    "src/tagpu_recframe_cells.c", "src/tagpu_recframe_orders.c",
                    "src/tagpu_recframe_events.c", "src/tagpu_recframe_state.c"}


def covered_sources():
    """The instrumented sources (the Makefile's COVERED): the sim files and the recorder's own."""
    d = TREE / "tagpu" / "ddraw"
    return set(tafeat.sim_files(d)) | RECORDER_COVERED


def reached_of(run):
    """({fixture: {(source, function)}}, problems) from every process's coverage files, each read
    against the map of the build it ran; a file or map that cannot be read is a problem, by name."""
    srcs = covered_sources()
    out, problems = {}, []
    maps = {}
    for name, fx in run.fx.items():
        covers = sorted(fx["out"].rglob("cover-*.bin"))
        if not covers:
            continue
        try:
            m = maps.setdefault(str(fx["map"]), tafeat.read_map(fx["map"]))
            out[name] = {k for k in tafeat.reached(m, covers) if k[0] in srcs}
        except (OSError, ValueError) as e:
            problems.append(f"UNREAD {name}: {e}")
    return out, problems


def cmd_measure(args):
    """Each scenario as a fixture, L and P only, on the coverage builds: which functions of the
    instrumented files it reaches (reached.json), for declaring the features (S3c-3, step 3)."""
    fixes = {}
    known = fixtures()
    for sc in args.scenarios:
        stem = Path(sc).stem
        if stem in known:                   # a fixture runs as itself, to its own end
            fixes[stem] = known[stem]
            continue
        if not (SCENARIOS / f"{stem}.json").exists():
            print(f"tareplay: no scenario {stem}.json", file=sys.stderr)
            return 2
        fixes[stem] = {"load": f"{stem}.json", "end": args.end}
    out = out_dir(args)
    args.cover = True
    say(f"tareplay measure: {len(fixes)} scenarios to GameTime {args.end}, {args.j} at once, "
        f"into {out}")
    try:
        run = Run(list(fixes), args, out, fixes=fixes, measure=True)
    except CouldNotRun as e:
        print(f"tareplay: {e}", file=sys.stderr)
        return 2
    run.j = args.j
    run_threads(run)
    got, unread = reached_of(run)
    for u in unread:
        say(u)
    (out / "reached.json").write_text(json.dumps(
        {k: sorted(f"{s}:{f}" for s, f in v) for k, v in got.items()}, indent=1) + "\n")
    lines = []
    for name, fx in run.fx.items():
        state = " ".join(f"{p} {fx['procs'].get(p, 'never ran')}" for p in ("L", "P"))
        lines.append(f"{name}: {state}; {len(got.get(name, ()))} functions reached")
        for proc, kind, why in fx["problems"]:
            lines.append(f"   {proc} {kind}: {why}")
    text = "\n".join(lines) + "\n"
    print(text, end="")
    (out / "summary.txt").write_text(text)
    return 0 if all(len(fx["procs"]) == 2 and set(fx["procs"].values()) == {"ran"}
                    for fx in run.fx.values()) else 2


# ---- the landing tier and the broad tier ----------------------------------------------------

DD = "tagpu/ddraw/"
RECORDER_OWN = {DD + "src/tagpu_recorder.c", DD + "src/tagpu_recwriter.c",
                DD + "src/tagpu_recreader.c", DD + "src/tagpu_replay.c", DD + "src/tagpu_recfile.c",
                DD + "inc/tagpu_recfile.h",
                DD + "inc/tagpu_recorder.h", DD + "inc/tagpu_recfmt.h", DD + "inc/tagpu_recreader.h",
                DD + "inc/tagpu_recdiff.h",
                DD + "inc/tagpu_replay.h", DD + "inc/tagpu_replay_globals.h",
                DD + "inc/tagpu_replay_layout.h", DD + "replay-globals.tsv",
                DD + "replay-layout.tsv", DD + "replay-absent.tsv",
                DD + "src/tagpu_reccodec.c", DD + "inc/tagpu_reccodec.h", DD + "inc/tagpu_reclanes.h",
                DD + "inc/tagpu_recframe.h", DD + "src/tagpu_recframe_cells.c",
                DD + "src/tagpu_recframe_orders.c", DD + "src/tagpu_recframe_events.c",
                DD + "src/tagpu_recframe_state.c",
                DD + "src/tagpu_reclossy.c", DD + "inc/tagpu_reclossy.h", DD + "inc/tagpu_rechold.h",
                DD + "replay-hold.tsv",
                DD + "replay-lanes.tsv", DD + "src/zstd.c",
                "tools/replay-globals-gen.py", "tools/replay-layout-gen.py", "tools/replay-lanes-gen.py",
                "tools/replay-hold-gen.py",
                "tools/replay-layout-check.sh", "tools/tacli"}
# the multiplayer recorder: its units have their own test programs, and only the two-player game
# runs them in the DLL; a coverage build does not instrument them (the Makefile's COVERED), so the
# game answers for them, and reach is not asked of their functions
RECMP_PATH = re.compile(re.escape(DD) + r"(src|inc)/tagpu_recmp\w*\.[ch]")
# ImpAI's own files and the battle room's ImpAI step: no test group plays ImpAI in a network game, so a
# change to them plays the two-player game with both hosted AIs ImpAI's and takes its recording over
# with every AI seat ImpAI's (multiplayer_group's ImpAI form)
IMPAI_MP_PATH = re.compile(re.escape(DD) + r"src/(impai_\w+|tagpu_impai|tagpu_skirmish)\.[ch]")
FIXTURES_JSON = "tools/replay/fixtures.json"
NOTE = "replay-roundtrip:"


def git(*a, check=True):
    r = subprocess.run(["git", "-C", str(TREE), *a], capture_output=True, text=True)
    if check and r.returncode:
        raise CouldNotRun(f"git {' '.join(a)}: {r.stderr.strip()}")
    return r.stdout


def sim_paths():
    return {DD + f for f in tafeat.sim_files()}


def includes_of(sim):
    """The headers a sim file's object was built from, by its .d file (any build's)."""
    d = TREE / "tagpu" / "ddraw"
    stem = sim[len(DD):-2]
    for suffix in (".d", ".cover.d", ".stock.d", ".stock.cover.d"):
        f = d / (stem + suffix)
        if f.exists():
            words = f.read_text().replace("\\\n", " ").split()
            return {DD + w for w in words if w.endswith(".h") and not w.endswith(":")}
    return set()


def merge_base(base):
    """The commit `git diff base...HEAD` takes its old side from."""
    return git("merge-base", base, "HEAD").strip() or base


def content_users(path):
    """The fixtures whose content command runs the tool at `path`."""
    return {n for n, f in fixtures().items()
            if (f.get("content") or {}).get("run", [""])[0] == path}


def fixture_users(scenario):
    """The fixtures whose load or applied steps name `scenario`."""
    out = set()
    for name, fix in fixtures().items():
        steps = fix.get("steps", []) + fix.get("rewind_steps", [])
        named = {fix["load"]} | {a for _, k, a in steps if k == "apply"}
        if fix.get("rewind_paused"):
            named.add(fix["rewind_paused"])
        if scenario in named:
            out.add(name)
    return out


def recorder_wide(path):
    """A change every test group answers for: the recorder's own files and the harness."""
    return path in RECORDER_OWN or path.startswith("tools/replay/") or \
        path == "scenarios/replay-end.json"


def wants_impai_multiplayer(paths):
    """Whether the landing's two-player game is the ImpAI form (multiplayer_group, `impai`): a change to
    ImpAI's files or the battle room's ImpAI step (IMPAI_MP_PATH)."""
    return any(IMPAI_MP_PATH.fullmatch(p) for p in paths)


def wants_multiplayer(paths):
    """Whether the landing plays the two-player game (multiplayer_group): a change to the recorder,
    to its multiplayer half or to ImpAI's network play, which no test group runs."""
    return any(recorder_wide(p) or RECMP_PATH.fullmatch(p) for p in paths) or wants_impai_multiplayer(paths)


def gated(paths, base):
    """(fixtures, sim files to read by region, recorder files to read by function, sim files a
    changed header reaches (every feature of each), why): what the changed paths make the landing
    run."""
    sims = sim_paths()
    every = set(fixtures())
    fx, by_region, by_function, whole, why = set(), set(), set(), set(), []
    headers = {s: includes_of(s) for s in sims}
    for p in sorted(paths):
        users = {n for n, f in fixtures().items() if p in f.get("sources", [])}
        if users:
            fx |= users
            why.append(f"{p}: the input regression of {' '.join(sorted(users))}")
        if p in sims:
            by_region.add(p)
        elif p == FIXTURES_JSON:
            old = json.loads(git("show", f"{merge_base(base)}:{p}", check=False)
                             or '{"fixtures": {}}')
            old = old.get("fixtures", {})
            new = fixtures()
            changed = {k for k in set(old) | set(new) if old.get(k) != new.get(k)} & set(new)
            fx |= changed
            why.append(f"{p}: the entries {' '.join(sorted(changed)) or 'none left'}")
        elif recorder_wide(p):
            fx |= every
            # only the DLL's instrumented sources: a coverage build compiles no test program, so
            # no fixture could reach one of its functions (the test programs run in their
            # suites), and it instruments no vendored file (zstd.c)
            if p.startswith(DD) and p[len(DD):] in RECORDER_COVERED:
                by_function.add(p)
            why.append(f"{p}: the recorder's own, every fixture")
        elif p.startswith("scenarios/") and fixture_users(Path(p).name):
            users = fixture_users(Path(p).name)
            fx |= users
            why.append(f"{p}: the scenario of {' '.join(sorted(users))}")
        elif content_users(p):
            fx |= content_users(p)
            why.append(f"{p}: the content of {' '.join(sorted(content_users(p)))}")
        elif any(p in hs for hs in headers.values()):
            # a header whose change is in comments or whitespace alone compiles to the same objects:
            # it selects nothing (changed_lines, which every other path's lines go through too)
            if (TREE / p).exists() and not changed_lines(p, base):
                why.append(f"{p}: only its comments or whitespace changed, so it selects nothing")
                continue
            for sim, hs in headers.items():
                if p in hs:
                    whole.add(sim)
                    why.append(f"{p}: included by {sim}, every feature of it")
    return fx, by_region, by_function, whole, why


def changed_lines(path, base):
    """The new-side lines of `path` that changed, not only in comments or whitespace: a changed
    #define, string or character literal is a changed line. The old side is the merge-base, as
    `git diff base...HEAD`'s is."""
    old = git("show", f"{merge_base(base)}:{path}", check=False)
    new = (TREE / path).read_text()
    ob = tafeat.blank_comments(old).split("\n")
    nb = tafeat.blank_comments(new).split("\n")
    out = set()
    diff = git("diff", "-U0", f"{base}...HEAD", "--", path)
    for m in re.finditer(r"^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@", diff, re.M):
        a, b = int(m.group(1)), int(m.group(2) if m.group(2) is not None else 1)
        c, d = int(m.group(3)), int(m.group(4) if m.group(4) is not None else 1)
        old_code = "".join("".join(ob[a - 1:a - 1 + b]).split())
        new_code = "".join("".join(nb[c - 1:c - 1 + d]).split())
        if old_code == new_code:
            continue
        out |= set(range(c, c + d)) if d else {max(c, 1)}
    return out


# A sim file's SIM_FEATURE needs tagpu_simreg.h above it, so a new file's include lines precede
# its first feature; tafeat.features_of counts no preprocessor line as code either. Only a new
# file's: in a file the base has, a changed include can swap one header for another whose macros
# differ, and that is a changed line like any other (skip_include).
INCLUDE_RX = re.compile(r"\s*#\s*include\b")


def skip_include(line, new_file):
    """a changed line the walk passes over: an include line of a file the base does not have"""
    return new_file and bool(INCLUDE_RX.match(line))


def landing_plan(base):
    """What the landing must reach: (fixtures, functions {(src, fn): (feature, builds)}, regions
    {key: ([(src, fn)...], builds, what)}, problems, why, gated) -- `builds` the builds that compile
    the changed lines (tafeat.builds), each of which must reach the function or one of the region's
    functions; `gated` whether any changed path is gated at all.

    A region is a feature's changed file-scope lines, keyed by the feature's name, or a whole sim
    file, keyed `<file>:prelude` when a line above its first SIM_FEATURE changed and
    `<file>:headers` when a header it includes did. A whole file selects every feature of it and
    asks for one of its functions on each build that has one. A feature or a whole file that holds
    no function, a table alone, selects its fixtures and is no region: nothing of it can be
    reached. No key holds a space: the note's `features=` is read by splitting on spaces."""
    paths = [p for p in git("diff", "--name-only", f"{base}...HEAD").split() if p]
    fx, by_region, by_function, whole, why = gated(paths, base)
    feats, problems = tafeat.all_features()
    funcs, regions, data_only = {}, {}, set()
    texts = {p[len(DD):]: (TREE / p).read_text()
             for p in sim_paths() | {DD + r for r in RECORDER_COVERED} if (TREE / p).exists()}

    def simulated(rel):
        """the builds whose simulation can run `rel` (tafeat.sim_builds), said in `why` when that
        is fewer than both"""
        bs = tafeat.sim_builds(rel, texts) if rel in texts else tafeat.BOTH
        said = (f"{DD}{rel}: an engine-free file the simulation names only on the "
                f"{'+'.join(sorted(bs))} build, so no other build is asked to reach it")
        if bs != tafeat.BOTH and said not in why:
            why.append(said)
        return bs

    def whole_file(rel, text, key, bs, what):
        """Every feature of `rel`, and a function of it reached on each build of `bs` that
        compiles one (a test program's functions are in no build)."""
        for f in feats:
            if f["file"] == rel:
                fx.update(f["fixtures"])
        fns = tafeat.functions(text)
        bl = tafeat.builds(text)
        bs = bs & simulated(rel)
        if fns:
            bs = bs & frozenset().union(*(bl[f[1]] for f in fns))
        if not bs:
            return
        if "stock" in bs:
            fx.add(STOCK_FIXTURE)
        if not fns:                     # a table alone: its features' test groups are what it asks
            if key not in data_only:
                data_only.add(key)
                why.append(f"{DD}{key}: the file holds no function, so its test groups run and "
                           f"no function is asked to be reached")
            return
        old = regions.get(key, ([(rel, f[0]) for f in fns], frozenset(), what))
        regions[key] = (old[0], old[1] | bs, what)

    for path in sorted(by_region | by_function):
        if not (TREE / path).exists():
            continue
        rel = path[len(DD):]
        text = (TREE / path).read_text()
        fns = tafeat.functions(text)
        bl = tafeat.builds(text)
        marks = tafeat.untested(text)
        quiet = tafeat.comment_or_directive_lines(text)
        sim_bs = simulated(rel)
        prelude = frozenset()
        src = text.split("\n")
        new_file = subprocess.run(["git", "-C", str(TREE), "cat-file", "-e",
                                   f"{merge_base(base)}:{path}"],
                                  capture_output=True).returncode != 0
        for ln in sorted(changed_lines(path, base)):
            if skip_include(src[ln - 1] if ln <= len(src) else "", new_file):
                continue
            fn = next((f for f in fns if f[1] <= ln <= f[2]), None)
            marked = fn is not None and fn[0] in marks
            if marked:
                said = f"{path}: {fn[0]} is SIM_UNTESTED ({marks[fn[0]]}): asked no reach"
                if said not in why:
                    why.append(said)
            b = (bl[ln] if ln < len(bl) else tafeat.BOTH) & sim_bs
            if not b:                   # a test program's line (tafeat.TEST_ONLY), or a build whose
                                        # simulation never runs the file: no game runs it there
                continue
            if "stock" in b:
                fx.add(STOCK_FIXTURE)
            if path in by_region:
                feat = tafeat.feature_at(feats, rel, ln)
                if not feat:
                    if ln in quiet:
                        prelude |= b
                    else:
                        problems.append(f"UNFEATURED {path}:{ln}: above the file's first "
                                        f"SIM_FEATURE, where only a comment, a preprocessor line "
                                        f"or a blank may stand")
                    continue
                fx |= set(feat["fixtures"])
                if marked:
                    continue
                if fn:
                    old = funcs.get((rel, fn[0]), (feat["name"], frozenset()))
                    funcs[(rel, fn[0])] = (feat["name"], old[1] | b)
                else:
                    held = [(rel, f[0]) for f in fns if feat["line"] <= f[1] <= feat["end"]]
                    if not held:
                        # a feature of data alone, impai_fitparams.c's coefficients: no function of
                        # it can run, so its test groups are what it asks; the code that reads the
                        # data is another feature's, asked to be reached when that code changes
                        if feat["name"] not in data_only:
                            data_only.add(feat["name"])
                            why.append(f"{path}: feature {feat['name']} holds no function, so its "
                                       f"test groups run and no function is asked to be reached")
                        continue
                    old = regions.get(feat["name"], (held, frozenset(), "a changed file-scope "
                                                     "line, and no function of its region"))
                    regions[feat["name"]] = (old[0], old[1] | b, old[2])
            elif fn and not marked:
                old = funcs.get((rel, fn[0]), ("the recorder's own", frozenset()))
                funcs[(rel, fn[0])] = (old[0], old[1] | b)
        if prelude:
            whole_file(rel, text, f"{rel}:prelude", prelude,
                       "a changed line above its first SIM_FEATURE, and no function of the file")
    for path in sorted(whole):
        if (TREE / path).exists():
            whole_file(path[len(DD):], (TREE / path).read_text(), f"{path[len(DD):]}:headers",
                       tafeat.BOTH, "a changed header it includes, and no function of the file")
    return fx, funcs, regions, problems, why, bool(fx or by_region or by_function or whole)


def reached_by_build(per, fixes):
    """{build: {(source, function)}} from {test group: what it reached}: each group's reach counts
    on the build its entry names -- `"dll": "stock"` the stock-limits build, else the default --
    since a line only the stock-limits build compiles is reached only by a group that ran it, and
    a line only the default build compiles only by one that did not."""
    return {b: set().union(*(v for n, v in per.items()
                             if (fixes[n].get("dll") == "stock") == (b == "stock")))
            for b in ("raised", "stock")}


def uncovered(funcs, regions, got, fx, multiplayer, mp_failed=frozenset()):
    """(problems, reached, total): each changed function and each region of landing_plan not
    reached on every build it names, by name, against `got` (reached_by_build).

    A two-player game that failed on a build (`mp_failed`) left that build's reach incomplete, so
    a function missing only on such builds is not UNCOVERED: it is listed under the failed game,
    one line a build, beside the game's own failure, which already fails the landing."""
    def missing(keys, bs):
        return {b for b in bs if not any(k in got[b] for k in keys)}

    def reached(keys, bs):
        return not missing(keys, bs)
    problems, unknown = [], {}
    for (src, fn), (feat, bs) in sorted(funcs.items()):
        gone = missing([(src, fn)], bs)
        if gone and gone <= mp_failed:
            for b in gone:
                unknown.setdefault(b, []).append(f"{src}:{fn}")
        elif gone:
            problems.append(f"UNCOVERED {src}:{fn} (feature {feat}; builds {'+'.join(sorted(bs))}; "
                            f"fixtures {' '.join(sorted(fx)) or 'none'}"
                            f"{'; and the two-player game' if multiplayer else ''})")
    for key, (fns, bs, what) in sorted(regions.items()):
        gone = missing(fns, bs)
        if gone and gone <= mp_failed:
            for b in gone:
                unknown.setdefault(b, []).append(key)
        elif gone:
            problems.append(f"UNCOVERED {key}: {what} ran in the build{'s' if len(bs) > 1 else ''} "
                            f"{'+'.join(sorted(bs))}")
    for b, names in sorted(unknown.items()):
        problems.append(f"UNREACHED BEHIND THE FAILED TWO-PLAYER GAME {b}: {len(names)} reached by no "
                        f"test group, and the game that might have reached them did not finish: "
                        f"{' '.join(names)}")
    k = sum(1 for key, (_, bs) in funcs.items() if reached([key], bs)) + sum(
        1 for fns, bs, _ in regions.values() if reached(fns, bs))
    return problems, k, len(funcs) + len(regions)


# The builds the two-player game plays on, both at once and beside the test groups' lanes, inside
# the gate's run lock (Run.multiplayer_lane, GameSlots). They share nothing they write: each game
# leases its own DirectPlay port (recmp_create_begin_test.py, tools/dpport.py), its host and joiner
# are instances named with the run's tag and the build's letter (--label, MP_LABELS), each on an X
# server it reserves by -displayfd, its playing takes a tareplay-<k> instance by its exclusive lock
# (Worker), and each group writes only its own folder, multiplayer-<build>.
MP_BUILDS = ("raised", "stock")
# one letter a build, each its own: the instance's name is its player's nickname, which holds ten
# characters (recmp_create_begin_test.instance_names)
MP_LABELS = {"raised": "r", "stock": "s"}
# the ImpAI form's takeover: the host's human, record 0, takes the recording over, and the joiner's human
# and both hosted AIs, the records 1 to 3 recmp_create_begin_test.py seats, become ImpAI's
MP_SEATAI = "1,2,3"


def mp_item(build):
    return f"multiplayer-{build}"


def mp_step(argv, log_path):
    """One tool of the group to its end, its output in `log_path`. A stopped run interrupts it, so
    its own clean-up stops its games. Its exit code; every wait in those tools has its own bound."""
    with open(log_path, "w") as log:
        p = subprocess.Popen([sys.executable, *map(str, argv)], stdout=log,
                             stderr=subprocess.STDOUT, cwd=TREE)
        told = False
        while p.poll() is None:
            if STOP.is_set() and not told:
                p.send_signal(signal.SIGINT)
                told = True
            time.sleep(1)
    return p.returncode


def mp_takeover_at(rec):
    """The GameTime the ImpAI form takes the two-player recording over at: the middle of its first
    timeline, a multiplayer segment, where a takeover starts at T itself (tarec.takeover_at)."""
    seg = tarec.chain(tarec.segments(tarec.blocks(rec)[0]), 0)
    return (seg[0]["first"] + seg[-1]["last"]) // 2


def multiplayer_group(build, dll, out, keep, game_over=lambda: None, impai=False):
    """The two-player game on one coverage build: recorded by two humans, allied both ways, and two
    AIs, each human's opponent, with chat, a selection and a click, and a drawing-board line and pin
    from each human, so the allies' ribbon reads each human's economy from the contribution channel
    and each peer applies the other's marks (recmp_create_begin_test.py, whose own checks fail
    it), `tarec check` on its recording, and the recording played to its end with one seek back,
    600 to 200, so a multiplayer seek composes again (recmp_play_test.py).
    Each tool reads its games' whole logs once they have stopped and fails on a refusal of the GPU
    memory cap, which it names on its last line, the line a failed step reports.
    The ImpAI form (`impai`) plays both hosted AIs as ImpAI's (`--impai`) and then takes the recording
    over as the host's human at mp_takeover_at with every computer seat ImpAI's (MP_SEATAI): the
    takeover's AI check and its ImpAI seat check (recmp_play_test.py --takeover --seatai), a fourth
    process whose coverage counts too.
    ({(source, function)} the processes ran, problems). A failed step ends the group, named: it
    is never read as "not reached". `game_over` is called once the game's two peers have ended and
    the playing, one game, has not started."""
    item = mp_item(build)
    d = out / item
    d.mkdir(parents=True)
    srcs = covered_sources()

    def failed(step, why, log=None):
        J.finish(item, step, "fail", why[:160])
        return set(), [f"MULTIPLAYER {build}: {why}" + (f" (see {log})" if log else "")]

    def tail(log):
        lines = [ln for ln in log.read_text(errors="replace").splitlines() if ln.strip()]
        return lines[-1] if lines else "no output"

    say(f"{item}: the game")
    J.start(item, "game")
    log = d / "game.log"
    game = d / "game"
    rc = mp_step([HERE / "recmp_create_begin_test.py", "--out", game, "--dll", dll,
                  "--chat", "--select", "--marks", "--allies", "--label", MP_LABELS[build],
                  *(("--impai",) if impai else ())], log)
    if rc:
        return failed("game", f"the game failed: {tail(log)}", log)
    J.finish(item, "game", "pass")
    game_over()
    rec = game / "native.imprec"
    say(f"{item}: the playing")
    J.start(item, "play")
    log = d / "play.log"
    rc = mp_step([HERE / "recmp_play_test.py", rec, "--out", d / "play", "--dll", dll, "--to-end",
                  "--seek", "600:200", "--cover", "play"], log)
    if rc:
        return failed("play", f"the playing failed: {tail(log)}", log)
    J.finish(item, "play", "pass")
    if impai:
        try:
            T = mp_takeover_at(rec)
        except (OSError, ValueError, tarec.Unreadable) as e:
            return failed("takeover", f"the takeover's GameTime: {e}")
        say(f"{item}: the takeover at {T}")
        J.start(item, "takeover")
        log = d / "takeover.log"
        rc = mp_step([HERE / "recmp_play_test.py", rec, "--out", d / "takeover", "--dll", dll,
                      "--takeover", f"{T}:0", "--seatai", MP_SEATAI, "--cover", "takeover"], log)
        if rc:
            return failed("takeover", f"the takeover failed: {tail(log)}", log)
        J.finish(item, "takeover", "pass")
    J.start(item, "checks")
    rc, text = tarec_run("check", rec)
    if rc:
        return failed("checks", f"tarec check: {last(text)}")
    covers = sorted(game.glob("cover-*.bin")) + sorted((d / "play").glob("cover-*.bin"))
    if impai:
        covers += sorted((d / "takeover").glob("cover-*.bin"))
    if len(covers) != (4 if impai else 3):
        return failed("checks", f"{len(covers)} coverage files of the host, joiner, playing"
                      f"{' and takeover' if impai else ''}")
    try:
        reach = {k for k in tafeat.reached(tafeat.read_map(dll.with_suffix(".map")), covers)
                 if k[0] in srcs}
    except (OSError, ValueError) as e:
        return failed("checks", f"the coverage: {e}")
    J.finish(item, "checks", "pass")
    if not keep:
        for f in (game / "tested-ddraw.dll", game / "tested-ddraw.map", rec,
                  d / "play" / rec.name, d / "takeover" / rec.name, d / "takeover" / f"fork-{rec.name}"):
            f.unlink(missing_ok=True)
    return reach, []


def calibration_stale(base):
    """The calibration references this landing made stale (tools/tasim/calib.py stale): counted
    and reported, never re-measured here -- a re-measure is hours, `calib.py engine --stale`, on
    the owner's schedule. None when the count could not be taken, which is said."""
    r = subprocess.run([sys.executable, str(TREE / "tools" / "tasim" / "calib.py"), "stale",
                        "--since", base, "--json"], capture_output=True, text=True, timeout=300)
    try:
        got = json.loads(r.stdout)
    except json.JSONDecodeError:
        got = {"error": last(r.stdout + r.stderr) or f"exit {r.returncode}"}
    if r.returncode or "error" in got:
        say(f"calibration: the stale count could not be taken: {got.get('error')}")
        return None
    n = len(got["stale"])
    say(f"calibration: {n} reference{'s' if n != 1 else ''} made stale by this landing"
        + "".join(f"\n  {sid}: {'; '.join(why)}" for sid, why in sorted(got["stale"].items())))
    return n


def cmd_landing(args):
    base = args.base
    if args.check:
        return landing_check(base)
    dirty = [ln[3:] for ln in git("status", "--porcelain", "--", "tagpu/ddraw", "tools",
                                   "scenarios").splitlines() if ln[:2].strip()]
    if dirty:
        print(f"tareplay landing: uncommitted changes ({' '.join(dirty[:6])}"
              f"{' ...' if len(dirty) > 6 else ''}): the landing grades HEAD, so commit first",
              file=sys.stderr)
        return 2
    # the commit graded, taken now: the note goes on it even if HEAD moves while the games run
    graded = git("rev-parse", "HEAD").strip()
    dll = git("describe", "--always", "--dirty").strip()
    fx, funcs, regions, problems, why, gated_any = landing_plan(base)
    for w_ in why:
        say(w_)
    changed = git("diff", "--name-only", f"{base}...HEAD").split()
    multiplayer, mp_impai = wants_multiplayer(changed), wants_impai_multiplayer(changed)
    if tafeat.MULTIPLAYER in fx:            # a changed feature that only a network game runs
        fx.discard(tafeat.MULTIPLAYER)
        multiplayer = True
        say("tareplay landing: a changed feature names the two-player game")
    if not (gated_any or multiplayer):
        print("tareplay landing: nothing gated changed")
        return 0
    say(f"tareplay landing: fixtures {' '.join(sorted(fx)) or 'none'}; {len(funcs)} changed "
        f"functions; {len(regions)} regions")
    stale = calibration_stale(base) if gated_any else 0
    status = 0
    run = None
    if fx or multiplayer:
        args.cover = True
        out = out_dir(args)
        try:
            mp_dlls = {b: chosen_dll(mp_item(b), args, b == "stock", True)
                       for b in MP_BUILDS} if multiplayer else {}
            run = Run(sorted(fx), args, out)
        except CouldNotRun as e:
            print(f"tareplay: {e}", file=sys.stderr)
            return 2
        run.j = args.j
        run.mp_impai = mp_impai
        mp_kept = run.kept_multiplayer(mp_dlls)
        run.multiplayer = {b: d for b, d in mp_dlls.items() if b not in mp_kept}
        run_threads(run)
        status = report(run)
        if STOP.is_set():
            return status or 2
    per, unread = reached_of(run) if run else ({}, [])
    problems += unread
    got = reached_by_build(per, {n: run.fx[n]["fix"] for n in per})
    # the two-player groups played beside the test groups (Run.multiplayer_lane), or kept
    mp_failed = set()
    for b in (mp_dlls if run else ()):
        reach, trouble = mp_kept.get(b) or run.mp_results[b]
        got[b] |= reach
        problems += trouble
        if trouble:
            mp_failed.add(b)

    missed, k, total = uncovered(funcs, regions, got, fx, multiplayer, frozenset(mp_failed))
    problems += missed
    for p in problems:
        print(f"tareplay landing: {p}")
    J.note(problems=problems)
    if status == 0 and not problems:
        sha = graded[:8]
        seeds = " ".join(f"{n}:{run.fx[n]['Ts'][0]}" for n in sorted(fx)) if run else ""
        feats = sorted({f for f, _ in funcs.values()} | set(regions))
        note = (f"{NOTE} dll={dll} range={base}..{sha} features={','.join(feats) or '-'} "
                f"fixtures={','.join(sorted(fx)) or '-'} seeds={seeds.replace(' ', ',') or '-'} "
                f"multiplayer={','.join(MP_BUILDS) if multiplayer else '-'}{'+impai' if mp_impai else ''} "
                f"reached={k}/{total} game_speed={args.game_speed} turbo={args.turbo} "
                f"calibration_stale={'-' if stale is None else stale} "
                f"kept={','.join(run.kept) if run and run.kept else '-'} "
                f"result=pass date={datetime.date.today().isoformat()}")
        git("notes", "append", "-m", note, graded)
        print(f"tareplay landing: pass, noted on {sha}: {note}")
        return 0
    return status or 1


# the note results that meet the gate: the harness's pass, and the owner's acceptance of a run whose
# every lane passed but whose named UNCOVERED they chose to land (CLAUDE.md, "landing it anyway is the
# owner's decision"), which the landing writes by hand with the run and the names in the note
NOTE_MET = {"pass", "uncovered-accepted-by-owner"}


def landing_check(base):
    """0 when a passing note sits on a commit R of base..HEAD and R..HEAD changes no gated
    file; 1 otherwise, saying why."""
    paths = [p for p in git("diff", "--name-only", f"{base}...HEAD").split() if p]
    fx, by_region, by_function, whole, _ = gated(paths, base)
    if not (fx or by_region or by_function or whole or wants_multiplayer(paths)):
        print("tareplay landing --check: nothing gated changed")
        return 0
    for c in git("rev-list", f"{base}..HEAD").split():
        note = git("notes", "show", c, check=False)
        results = {m.group(1) for ln in note.splitlines() if ln.startswith(NOTE)
                   for m in [re.search(r" result=(\S+)", ln)] if m}
        if results & NOTE_MET:
            later = [p for p in git("diff", "--name-only", c, "HEAD").split() if p]
            hit = [p for p in later if any(gated([p], c)[:4]) or wants_multiplayer([p])]
            if hit:
                print(f"tareplay landing --check: the note on {c[:8]} predates gated changes: "
                      f"{' '.join(sorted(hit))}")
                return 1
            verdict = "pass" if "pass" in results else "met on the owner's word"
            print(f"tareplay landing --check: {verdict} ({c[:8]})")
            return 0
    print("tareplay landing --check: no passing replay-roundtrip note in "
          f"{base}..HEAD; run tools/replay/tareplay.py landing")
    return 1


def cmd_broad(args):
    """Every fixture and the broad tier's own entries (fixtures.json's `broad`: limits-tier1 with
    twenty round trips, a ten-minute four-AI game for the cost and the size), then what the tier
    never exercised: a feature none of its fixtures reached, a root or sink site no run counted, a
    recorded table no recording changed between T1 and Tlast."""
    fixes = {**fixtures(), **broad_fixtures()}
    names = list(fixes)
    args.cover = not args.release
    if args.release:
        args.dll = args.release
    out = out_dir(args)
    args.keep = True
    args.keep_instances = False
    try:
        run = Run(names, args, out, fixes=fixes)
    except CouldNotRun as e:
        print(f"tareplay: {e}", file=sys.stderr)
        return 2
    run.j = args.j
    run_threads(run)
    status = report(run)
    if STOP.is_set():
        return status or 2
    lines = []
    if not args.release:
        got, unread = reached_of(run)
        lines += unread
        feats, _ = tafeat.all_features()
        for f in feats:
            reached_fns = set().union(*(got.get(x, set()) for x in f["fixtures"]))
            fns = [(f["file"], fn[0]) for fn in
                   tafeat.functions((TREE / DD / f["file"]).read_text())
                   if f["line"] <= fn[1] <= f["end"]]
            if fns and not any(k in reached_fns for k in fns):
                lines.append(f"UNCOVERED feature {f['name']} ({f['file']}:{f['line']}): none of "
                             f"{' '.join(f['fixtures'])} reached it"
                             + (" (the two-player game is the landing's; this tier does not play it)"
                                if tafeat.MULTIPLAYER in f["fixtures"] else ""))
    sites, changed, tables = set(), set(), None
    for name, fx in run.fx.items():
        Ts = fx["Ts"]
        if fx["fix"].get("cost"):
            continue
        a, b = fx["out"] / "L" / f"dump-l{Ts[0]}.bin", fx["out"] / "L" / f"dump-l{Ts[-1]}.bin"
        if not (a.exists() and b.exists() and fx.get("rec")):
            continue
        h = tarec.header_only(str(fx["rec"]))
        _, c, _, _ = tarec.counts_of(str(b), h)
        sites |= {k[0] for k, n in c.items() if n}
        _, wa = tarec.dump_world(str(a), h)
        _, wb = tarec.dump_world(str(b), h)
        tables = tables or {ix: t["name"] for ix, t in h["tables"].items()}
        changed |= {ix for ix in wa.tables if wa.tables[ix] != wb.tables.get(ix)}
    for site in sorted(set(tarec.COUNT_ROOTS) | set(tarec.COUNT_SINKS)):
        if site not in sites:
            lines.append(f"UNCOVERED site 0x{site:06X}: no fixture counted it")
    for ix, nm in sorted((tables or {}).items()):
        if ix not in changed:
            lines.append(f"UNCOVERED table {nm}: no recording changed it between T1 and Tlast")
    text = "\n".join(lines) + ("\n" if lines else "")
    J.note(problems=lines)
    print(text or "tareplay broad: every feature, site and table exercised\n", end="")
    (out / "broad.txt").write_text(text)
    return status or (1 if lines else 0)


def cmd_features(args):
    if args.check:
        return tafeat.check(Path(args.check))
    feats, problems = tafeat.all_features()
    for f in feats:
        print(f"{f['file']}:{f['line']}-{f['end']}  {f['name']}  {f['puppet'][11:].lower()}  "
              f"{' '.join(f['fixtures'])}")
    for p in problems:
        print(p)
    return 1 if problems else 0


def cmd_takeover(args):
    """L, K and F alone, for one fixture with a takeover"""
    fix = fixtures().get(args.fixture)
    if not fix or not fix.get("takeover"):
        print(f"tareplay: {args.fixture} is no fixture with a takeover (tareplay.py list)",
              file=sys.stderr)
        return 2
    out = out_dir(args)
    say(f"tareplay takeover: {args.fixture}, into {out}")
    try:
        run = Run([args.fixture], args, out, takeover=(args.player, args.at))
    except CouldNotRun as e:
        print(f"tareplay: {e}", file=sys.stderr)
        return 2
    run.j = args.j
    run_threads(run)
    status = report(run)
    if STOP.is_set():
        return status or 2
    return status


def x2_alone(w, fx, out, rec):
    """X2 on a copy of `rec`, a forks lane's x2.imprec, for the debugging loop: the seat the
    lane's forks were played as from its header, and a GameTime of the original 300 before 2's
    fork as the lane's `base`."""
    out.mkdir(parents=True, exist_ok=True)
    x2 = out / "x2.imprec"
    shutil.copy2(rec, x2)
    segs, _ = tarec.file_segments(x2)
    at = {s["id"]: s for s in segs}
    if 2 not in at:
        raise CouldNotRun(f"{rec} has no timeline 2: not a forks lane's x2.imprec")
    base = max(at[0]["first"] + 31, at[2]["fork_at"] - 300)

    def copies(label, *paths):
        d = out / "checked" / re.sub(r"\W+", "-", label)
        d.mkdir(parents=True, exist_ok=True)
        for p in paths:
            shutil.copy2(p, d / Path(p).name)
        return [d / Path(p).name for p in paths]

    results = Ordered()
    with results:
        try:
            x2_switch(w, fx, out, x2, tarec.header_only(x2)["options"]["controlled"], base,
                      results, copies)
        except (CouldNotRun, Failed):
            w.collect(out / "X2")           # the failed game's log, for the loop's next look
            raise
        return results.results()


def cmd_forks(args):
    fix = fixtures().get(args.fixture)
    if not fix or not fix.get("takeover"):
        raise CouldNotRun("forks needs a takeover fixture")
    refuse_unended({args.fixture: fix})
    out = out_dir(args)
    # one Worker, one game at a time, and the checks it hands over
    runlock.hold(TREE, args.what, 1, suite="replay", workers=offline_workers(1))
    w = Worker(out, args.game_speed)
    dll, make = build_dll(fix.get("dll") == "stock", args.cover)
    status, why = 2, ""
    try:
        if not dll.exists() or dll.stat().st_mtime < sources_mtime():
            raise CouldNotRun(f"build {make} first")
        fx = {"name": args.fixture, "fix": fix, "dll": dll.resolve(), "cover": args.cover,
              "Ts": gametimes(args.fixture, fix["end"], head(), 3, fix.get("first", 301),
                            fix.get("last_min"), fix.get("last_max"))}
        if args.x2_only:
            w.turbo, w.held = turbo_lane(fix, "X", args.turbo), held_lane(fix, "X")
            res = x2_alone(w, fx, out / "X", Path(args.x2_only))
        else:
            w.turbo, w.held = turbo_lane(fix, "L", args.turbo), held_lane(fix, "L")
            fx["rec"] = live(w, fx, None, out / "L")
            w.turbo, w.held = turbo_lane(fix, "X", args.turbo), held_lane(fix, "X")
            res = forks_lane(w, fx, out / "X")
        for name, verdict, detail in res:
            say(name, verdict, detail)
        status = 0
    except (CouldNotRun, Failed) as e:
        say("forks:", str(e))
        status, why = 1 if isinstance(e, Failed) else 2, str(e)
        w.keep = True
    finally:
        w.close()
    return ended_by_cap(w, "forks", status, why)


def ended_by_cap(w, what, status, why=""):
    """The exit status of command `what`, which played on worker `w`, once its games have ended:
    1, said by name, when the GPU memory cap refused any of them an allocation (Worker, THE CAP'S
    REFUSALS) and `why`, the command's own failure, does not already say so; else `status`."""
    refused = w.cap_failure()
    if refused and not why.startswith(talog.CAP_FAILED):
        say(f"{what}: FAILED: {refused}")
        return 1
    return status


def rewind_lane(w, fx, out):
    import tarewind
    battle = fixtures()["battle"]
    # Fresh builders give each AI units available for decisions. The fixture supplies
    # no construction orders; the observer attributes new orders to the AI itself.
    fix = {**battle, "steps": battle["steps"] + fx["fix"].get("rewind_steps", [])}
    lane = {**fx, "fix": fix}
    return tarewind.run(sys.modules[__name__], w, lane, out)


def cmd_rewind(args):
    if args.fixture != "battle":
        raise CouldNotRun("rewind's L/P/Q fixture is battle")
    refuse_unended({"battle": fixtures()["battle"]})
    out = out_dir(args)
    dll, make = build_dll(args.stock, args.cover)
    if not dll.exists() or dll.stat().st_mtime < sources_mtime():
        raise CouldNotRun(f"build {make} first")
    # one Worker, one game at a time, and the checks it hands over
    runlock.hold(TREE, args.what, 1, suite="replay", workers=offline_workers(1))
    w = Worker(out, args.game_speed)
    status, why = 2, ""
    try:
        fx = {"name": "battle", "fix": fixtures()["battle"], "dll": dll.resolve(),
              "cover": args.cover}
        w.turbo, w.held = turbo_lane(fx["fix"], "U", args.turbo), held_lane(fx["fix"], "U")
        res = rewind_lane(w, fx, out)
        text = "\n".join(f"{verdict} {name}: {detail}" for name, verdict, detail in res)
        (out / "summary.txt").write_text(text + "\n")
        status = (1 if any(v == FAIL for _, v, _ in res) else
                  2 if any(v == UNRUN for _, v, _ in res) else 0)
    except (CouldNotRun, Failed) as e:
        say("rewind:", str(e))
        status, why = 1 if isinstance(e, Failed) else 2, str(e)
        w.keep = True
        w.collect(out / "failure", recordings=True)
        w.stop()
    finally:
        w.close()
    return ended_by_cap(w, "rewind", status, why)


def cmd_list(args):
    for name, fix in fixtures().items():
        print(f"{name:16} {fix['load']}, end at GameTime {fix['end']}"
              + (", the stock-limits build" if fix.get("dll") == "stock" else "")
              + (", a takeover" if fix.get("takeover") else "")
              + (", L under the shadow and no-draw" if fix.get("nodraw") else ""))
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0],
                                 formatter_class=argparse.RawDescriptionHelpFormatter,
                                 epilog=__doc__.split("\n", 2)[2])
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run", help="record each fixture and check it on puppets")
    r.add_argument("fixtures", nargs="+", help="fixture names, or `all`")
    r.add_argument("-j", type=int, default=12, help="games at once (default 12)")
    r.add_argument("--dll", help="the build under test (default the tree's, its coverage twin "
                                 "with --cover)")
    r.add_argument("--stock-dll", help="the stock-limits build, for a fixture that names it")
    r.add_argument("--cover", action="store_true",
                   help="the coverage builds; each process writes its cover-<proc>.bin")
    r.add_argument("--keep", action="store_true", help="keep the passing dumps and every lane's instance")
    r.add_argument("--out", help="the run's folder")
    r.add_argument("--gdi", action="store_true",
                   help="every lane renders with GDI and the run takes no GPU token: the AI's test "
                        "groups played while the GPU is reserved; the landing gate plays the "
                        "players' renderer")
    r.set_defaults(func=cmd_run)
    ls = sub.add_parser("list", help="the fixtures")
    ls.set_defaults(func=cmd_list)
    m = sub.add_parser("measure", help="scenarios recorded and played on the coverage builds: "
                                       "the functions each reaches")
    m.add_argument("scenarios", nargs="+", help="fixture names, or scenario names in scenarios/")
    m.add_argument("-j", type=int, default=12, help="games at once (default 12)")
    m.add_argument("--end", type=int, default=1800, help="GameTime each is recorded to")
    m.add_argument("--out", help="the run's folder")
    m.set_defaults(func=cmd_measure, dll=None, stock_dll=None, keep=True)
    la = sub.add_parser("landing", help="the landing tier: the changed features' fixtures on the "
                                        "coverage builds, and their reach")
    la.add_argument("--base", default="main",
                    help="what the change is measured against: origin/main at /git_publish")
    la.add_argument("--check", action="store_true",
                    help="exit 0 when a passing replay-roundtrip note covers HEAD")
    la.add_argument("-j", type=int, default=12, help="games at once (default 12)")
    la.add_argument("--keep", action="store_true", help="keep the passing dumps and every lane's instance")
    la.add_argument("--out", help="the run's folder")
    la.set_defaults(func=cmd_landing, dll=None, stock_dll=None)
    br = sub.add_parser("broad", help="the broad tier: every fixture, and what none exercised")
    br.add_argument("--release", metavar="DLL", help="this release DLL, without reach")
    br.add_argument("-j", type=int, default=12, help="games at once (default 12)")
    br.add_argument("--out", help="the run's folder")
    br.set_defaults(func=cmd_broad, dll=None, stock_dll=None)
    tk = sub.add_parser("takeover", help="L, K and F alone: a fixture recorded, taken over, and "
                                         "its fork played across the boundary")
    tk.add_argument("fixture", help="a fixture with a `takeover` entry")
    tk.add_argument("--player", type=int, help="the player to take over (default the entry's)")
    tk.add_argument("--at", type=int,
                    help="the GameTime to take over at (default the entry's `at`, else T2)")
    tk.add_argument("-j", type=int, default=2, help="games at once (default 2)")
    tk.add_argument("--cover", action="store_true", help="the coverage builds")
    tk.add_argument("--keep", action="store_true", help="keep the passing dumps and every lane's instance")
    tk.add_argument("--out", help="the run's folder")
    tk.set_defaults(func=cmd_takeover, dll=None, stock_dll=None)
    fk = sub.add_parser("forks", help="fork limit, LRU, shared prefixes, compaction and export")
    fk.add_argument("fixture")
    fk.add_argument("--cover", action="store_true")
    fk.add_argument("--out")
    fk.add_argument("--x2-only", metavar="FILE",
                    help="X2 alone, on a copy of FILE, the x2.imprec a forks run left: the "
                         "debugging loop's entry, never a gate's")
    fk.set_defaults(func=cmd_forks, dll=None, stock_dll=None)
    rw = sub.add_parser("rewind", help="live battle rewound, restored, forked and played on P/Q")
    rw.add_argument("fixture", choices=["battle"])
    rw.add_argument("--stock", action="store_true", help="the same battle on stock limits")
    rw.add_argument("--cover", action="store_true")
    rw.add_argument("--out")
    rw.set_defaults(func=cmd_rewind)
    fe = sub.add_parser("features", help="the SIM_FEATURE regions of the sim files")
    fe.add_argument("--check", metavar="DIR", help="the link's check of tagpu/ddraw: exit 0 "
                                                   "clean, 1 a named problem, 2 could not run")
    fe.set_defaults(func=cmd_features)
    for parser in (r, la, br):
        parser.add_argument("--resume", metavar="DIR",
                            help="go on with the run an earlier sitting left in DIR: each test "
                                 "group whose PASS or FAIL it kept under this sitting's key is "
                                 "read back, every other one played (*resuming a run*); a "
                                 "DIR that does not exist yet is made and the run starts fresh")
    for parser in (r, m, la, br, tk, fk, rw):
        parser.add_argument("--game-speed", type=int, choices=(10, 20), default=TEST_GAME_SPEED,
                            help="internal TA speed: 20 = 2x (default), 10 = normal; cost "
                                 "fixtures and W's speed UI test use 10")
    for parser in (r, la, br, tk, fk, rw):
        parser.add_argument("--turbo", type=int, choices=range(6), default=TURBO, metavar="K",
                            help=f"ticks a frame on the turbo lanes once armed, 1..5, 0 for none "
                                 f"(default {TURBO}; tagpu_replay.c, THE TURBO)")
    a = ap.parse_args(argv)
    if a.cmd in ("run", "measure", "landing", "broad", "takeover") and not 1 <= a.j <= 16:
        ap.error("-j is 1..16")
    if getattr(a, "resume", None):
        if a.out:
            ap.error("--resume DIR plays in DIR: no --out with it")
        why = resume_refusal(a.resume)
        if why:
            ap.error(why)
    # the subcommands that read recordings need numpy, numba and zstandard (tarec.py through
    # reccodec.py); `features` and `list` run under the build's bare python3, and so does
    # `landing --check`, which reads git notes only
    if a.cmd not in ("features", "list") and not (a.cmd == "landing" and a.check):
        import devpy
        devpy.ensure()
    # every command that plays games takes the machine's run lock where its games start
    # (run_threads, cmd_forks, cmd_rewind), once it knows how many it plays at once
    a.what = "tareplay " + " ".join(sys.argv[1:] if argv is None else argv)
    rc = 2                              # a CouldNotRun or anything unforeseen: it could not run
    try:
        rc = a.func(a)
    finally:
        J.end("stopped" if STOP.is_set() else {0: "pass", 1: "fail"}.get(rc, "unrun"))
    return rc


if __name__ == "__main__":
    sys.exit(main())
