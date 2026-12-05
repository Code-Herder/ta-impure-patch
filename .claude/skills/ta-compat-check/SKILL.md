---
name: ta-compat-check
description: Test a ddraw.dll against the setups players actually run — TADR, the Community Patch Loader, Total Mayhem, ProTA, TA Zero, TA Twilight, Escalation, gammata's drop-in — on Wine (all at once) and on the Windows test box (one at a time), with tools/compat/tacompat.py. Use before pushing a release tag (required), after any change to the engine limits, a patch site, DllMain or the start-up checks, when a player reports a crash or error box with a mod or TADR installed, or when asked to test the DLL before publishing.
---

# Testing the DLL beside mods and TADR (tacompat)

`tools/compat/tacompat.py` builds each **setup** — the retail 3.1 game plus what a mod or patch
install puts next to it, plus the `ddraw.dll` under test — starts it, watches every window the
game opens, reads what each party logs, and compares the outcome with what the setup expects.
The routes, the outcomes and the engine facts behind them are in
the wiki's *Compatibility* section, `research/notes/compat/` (start at `overview.md`); read it before
changing a setup's expectation.

## The release rule

**Before a `v*` tag is pushed, the Wine suite runs on the release's DLL and nothing is
UNEXPECTED** (`CLAUDE.md` *Releases*). Run the Windows suite too when the owner allows the
SSH session; say in the hand-over which platforms ran. A known gap does not block a release;
an UNEXPECTED does, and so does a suite that could not run (exit 2).

**ImpAI plays in the release run once it is the default AI (from b8 on):**

```bash
tools/compat/tacompat.py wine --dll <release ddraw.dll> --impai 300 --mp-impai
```

Every setup where Impure runs then plays an ImpAI stage and gives each peer of its network game an
ImpAI seat. Each seat is held to the claim (by its last pulse it gave orders and completed a unit since its first, which counts the commander).
300 s clears the claim's 130 s floor with margin and keeps the stage shorter than the bare 900.

## The loop

```bash
tools/runlock.py make -- -C tagpu/ddraw              # the DLL under test (the default --dll)
tools/compat/tacompat.py list                        # setups, fixtures, what is missing
tools/compat/tacompat.py fetch                       # every fixture with a plain URL
tools/compat/tacompat.py wine                        # every setup that fits the GPU at once, battles and network games
                                                     # (waits for the machine's run lock, tools/runlock.py)
tools/compat/tacompat.py wine mayhem-11.3.0 prota-4.8   # a few, by name
tools/compat/tacompat.py wine --battle 0 --mp 0      # start-up only
tools/compat/tacompat.py wine mayhem-11.3.0 --mp 60  # a longer network game
tools/compat/tacompat.py wine --mp-jobs 1             # network games one at a time (default 6)
tools/compat/tacompat.py wine --mp-impai              # each peer adds a computer seat its ImpAI plays
tools/compat/tacompat.py wine --impai                 # also the ImpAI stage: 900 s of ImpAI against OTA AI
tools/compat/tacompat.py wine --impai-survey          # where ImpAI is available: the stage loaded, nothing played
tools/compat/tacompat.py wine --impai 120 --resume DIR   # go on with an interrupted run: only its unsettled setups
tools/compat/tacompat.py wine --dll path/to/ddraw.dll   # a release zip's DLL
tools/compat/tacompat.py windows                     # the Windows box, one setup at a time
tools/compat/tacompat.py windows --smoke 30          # also play an isolated in-game smoke
tools/compat/tacompat.py wine --keep                 # keep every setup's instances (default: only UNEXPECTED ones)
tools/compat/tacompat.py clean                       # remove the compat-* Wine instances a run left
tools/compat/tacompat.py selftest                    # the hook decode, the UI and side-panel judges; no game
```

- **The UI layer is judged on every setup**, from its own log lines (`gui_health`): a run whose
  layer gave up following the game (`fresh starts have not made …` — it composites nothing, a
  black screen) or asked for a fresh start past the start-up's own (`an op names a surface this
  store never seeded`, `the presented surface has no twin here`) is UNEXPECTED, and so is any
  `copy-freed` on the last `GUI pixels:` line — a UI copy lost because its source was freed
  first. The line's other causes are the layer's known work list, reported and not judged.
- **The side panel after a deselect**, on every battle stage before the scenario: `ctrl+c`
  selects the commander, a click on the ground deselects it (right, then left if the engine's
  panel did not change — the right-click layout), and the side panel below the minimap on screen
  (`import`) is compared with the engine's surface (`tacli shot`), once a shot taken after the
  input and two `GUI flips=` heartbeats of the UI layer (one every 600 presented frames) say the
  screen has presented the engine's answer. More than 5 % different is
  UNEXPECTED; a deselect that changed under 20 % of the engine's own strip fails as not
  exercised. The captures stay in the instance's `gamedir/hudcheck/`, the numbers in
  `summary.json` under the battle's `hud`. These two are the only checks that look at pixels.
- **The device's refusals are judged on every peer**, by name: a pass that lost its memory is
  UNEXPECTED even when every pixel check passes, since a dead HUD leaves the side panel right. A run
  takes slots by what the GPU has free (`device memory:` in its output, `GameSlots`, 1000 MiB a game,
  a network game two), so a suite never meets one by itself: one here is the renderer's footprint
  growing or something else on the GPU. Check `nvidia-smi` for another session's games first.
- **Verdicts.** `meets goal` (Impure active, none of TADR's code run); `known gap` (matches
  the setup's `today`, the behaviour accepted until the takeover reaches it); `UNEXPECTED`
  (neither). Exit 1 on any UNEXPECTED, with `--strict` on a known gap too; exit 2 when nothing
  could run.
- **Outcomes**: `impure-active` (menu reached, frame packets published), `impure-inactive`
  (loaded, drew nothing), `impure-not-loaded`, `impure-refused` (Impure's own box, exit 0xC1,
  `log\startup-failure.txt`), `tadr-refused` ("TADR engine-limit error"), `loader-refused`,
  `crash` (a crash report or crash box before the menu), `battle-crash` (after the menu, while
  the skirmish loads or fights), `other-box`, `exited`, `no-result`.
- **No verdict is decided by the wall clock.** `--battle`, `--mp` and `--watch` are SECONDS of
  game time, counted as SECONDS × 30 ticks of GameTime (the network game: the host's) or, at the
  menu, of presented frames, so a loaded machine makes a run longer, never its verdict different.
  A wall bound only gives up on a game that stopped: 120 s of GameTime (or of frames) standing
  still, 60 s for a one-frame answer, 300 s for a screen of the menus or the battle room to come
  up. The start-up watch ends at the process gone, the first box, or the menu watched for
  `--watch` × 30 presented frames; a game Impure is not in has no frames to count and is watched
  for `--watch` s of its main thread's CPU time once its window is up (120 s of it standing still
  end it too), and every watch gives up after 30 min, deciding nothing. A run is classified on its
  first box and the `ErrorLog.txt` file: a second box is not seen.
- **The battle stage** (Wine only, on by default, 60 s of game time): every setup without a lever that
  reaches the main menu clicks through to a skirmish and applies its battle scenario — `scenarios/200v200.json`
  unless the setup's `scenarios` names another — on the map that scenario's `setup.map` names, saved as
  `SkirmishMap` before the game starts (Two Continents but for `tazero-wildhunt`'s 6P Wild Hunt).
  Collisions between two patchers show where the limits are *used*, not at start-up: Impure
  v0.2.3 beside Total Mayhem 11.3.0 reached the menu and crashed on the first skirmish load, which
  a start-up-only run passes. **The units must be seen, not only made**: after the scenario, the
  newest `units: alive=N` header in `tagpu.log` (the frame packet — what Impure draws and
  `tacli roster` lists) must hold nine in ten of the units the applier made. A game whose units
  exist but that Impure cannot see passes everything else. The header read is the first logged
  after the applier's `scenario: applied=` line, so it is of a frame that holds the units.
  **The terrain must be drawn**: a battle fails when the terrain pass refused its tile atlas
  (`vk: terr: a WxH tile atlas is outside what this pass carries - nothing drawn`) or no
  `vk: census` after the applier counts the terrain — a black viewport under units that still draw.
- **Every player has a commander**, before the battle's scenario clears the map and on each
  peer of the network game: `tacli units` reports the engine's seats in the game (`players`,
  from its player records) and its living commanders (the FBI `commander` bit), and every
  seat must hold one. The lists are empty until the level is in play (`in_play`).
- **The mod's own content** (`content` in a setup): at the menu, the unit types it names — ones
  only that mod defines — must be in the engine's table of loaded types (`tacli units`, a walk of
  the table in memory). A loader that never started leaves stock TA beside the mod's files.
- **No sound, but a device**: every game the suite starts is kept off PulseAudio and its ALSA
  driver opens a null device (`tools/compat/asound-null.conf`); with no device at all TA:ESC stops
  at "No sound driver is available for use.". No file of the setup is changed for it.
- **The network stage** (Wine only, on by default, 30 s): every player's setup whose
  single-player run shows Impure running also plays a two-player game — a second instance of the
  same folder (`compat-<setup>-<tag>-j`), hosted and joined through the game's own battle room
  over Windows' DirectPlay, each side applying its half of `scenarios/compat-mp-host.json` /
  `compat-mp-join.json`. Queued beside the single-player runs, `--mp-jobs` (6) at once, each
  on a DirectPlay port of its own leased from 61000 up (`tools/dpport.py`, above the kernel's
  ephemeral range): the name server's port is machine-wide, so one port per game is what keeps
  them apart, across runs as well. The report's column reads
  `mp ok`, `mp FAILED`, `no mp` or `-` (not played). `--mp-impai` writes `netai=impai` on both
  peers, adds one computer seat on each (named `ImpAI:Economy` by the battle room's first step) and also
  judges both peers' ImpAI seat lines, each naming the other's seat ImpAI's, and each peer's seat by
  its last pulse: it gave orders and completed a unit since its first pulse (the game plays at least 130 s for it).
- **The ImpAI stage** (Wine only, off by default; `--impai [SECONDS]`, 900 bare): a third copy of
  each player's setup that runs Impure plays ImpAI on record 1 against OTA AI on record 2 at Hard,
  the human on record 0 with no unit, and is judged by ImpAI's own lines (its seat, its level-end
  lines, no `could not`, no refused turn, and by its last pulse it gave orders and completed a unit since its first;
  at least 130 s for that pulse). The seats go under the registry root the game itself
  reads (its memory at `0x509EB8`; a root the stage had not seated costs one restart), and a
  skirmish on another map, other seats or another Difficulty fails by name. The single-player
  battle saves and checks its map the same way: a battle on another map fails by name. ImpAI unavailable fails unless the setup says
  `"impai": "unavailable"`; content past its tables (`impai: fight none: … do not fit the tables`,
  `impai: menus past their tables`) fails by its line whatever the setup says. `--impai-survey`
  loads the same skirmish and reads the level init's lines with nothing played; `--impai-seat ota` runs the harness
  on two stock seats. Column: `ai
  ok`, `ai FAILED`, `ai n/a`, `-`. The note: [the suite](../../../research/notes/compat/suite.md),
  *The ImpAI stage*.
- **Whether TADR ran** (`tadr_ran`), on every peer, from two kinds of evidence:
  - **the game folder**: `tdrawlog.txt` at all (tdraw started), or `log\TA Demo Recorder Log
    -<date>.txt` at all — the recorder creates one only when it starts from inside a DirectPlay
    export, and a `DLL.DirectPlay…` line in it names which. **This half can never prove the
    negative**: the recorder's other way in is the jump its `DllMain` splices over the exe's entry
    point, and it writes no log at all.
  - **the running game's own code** (`exe_hooks`): the exe's executable sections read out of the
    live process and compared with `TotalA.exe` on disk, each run of changed bytes decoded for the
    address an **instruction** in it leads to — four bytes that merely hold an address are reported
    as held and never counted — and that address tested against every module loaded from the game
    folder.
    A target in a module whose file carries `TADemo-MKChat` is TADR's code having run. A target in
    any other DLL of the folder is the mod's own byte and is reported, never counted — the Patch
    Loader rewrites three of the exe's import thunks into calls to the mod's `win32.dll`.
  - **A goal of `tadr_ran: false` is not met by a read that did not happen.** No process to read,
    the exe mapped away from its `ImageBase`, `ptrace_scope` refusing: the row says so and reads
    UNEXPECTED, the same rule as *a run is only evidence if the watcher saw it*.
  - On Windows `win-watch.ps1` does the reading and judges nothing — it dumps the changed runs and
    the module table for the same decoder.
- **Results** go to `$TACOMPAT_CACHE/results/<stamp>-<platform>[-<tag>]/` (default cache
  `~/.local/share/ta-compat`, outside every repository because results carry absolute
  paths): `summary.txt`, and per setup the tdrawlog, `tagpu.log`, `ErrorLog.txt`,
  `startup-failure.txt`, the Wine log and a picture of the first box. A Wine run reads each stage
  the moment it ends (its runs-viewer step ends with it) and writes each setup's folder the moment
  the setup's last stage ends, its result last as `verdict.json` (written aside and renamed over),
  so a run cut short keeps every setup that finished; `run.json` holds what the run plays and the
  DLL's hash. **`wine --resume DIR`** goes on with an interrupted run in that folder: a setup with
  a `verdict.json` is read back, every other one — interrupted in any stage — is played whole.
  Give it the same arguments: a resume with another DLL, or other play arguments (`--watch`,
  `--battle`, `--mp`, `--mp-impai`, `--impai`, `--impai-survey`, `--impai-seat`, `--refuse`), is
  refused. The managed rows are compared with their drop-in rows again at the report, so the two
  may come from different sittings.

## Fixtures

`tools/compat/fixtures.json` names every third-party file by md5; nothing third-party is in
the repository. A fixture with a `url` downloads with `fetch`. One marked `manual` sits behind
a browser check (Cloudflare on tauniverse.com): download it in Chrome through the
claude-in-chrome tools (the owner allows it for fixtures), then
`tacompat.py fetch --import NAME=~/Downloads/<file>` — the import checks every member's md5.

**A mod as players install it is what TA Forever installs.** Its API lists every featured mod's
packages, in order, with the folder rule for each: `curl -s
'https://api.taforever.com/data/featuredMod?page%5Bsize%5D=100'`, attribute `installPackage`.
They sit on plain URLs with no browser check, and the mod's git branch at
`git.taforever.com/ta-forever/<technicalName>.git` pins the current exe and archives by LFS hash
— compare those with the packages' before trusting a zip. One fixture per package, and the setup
layers them in TAF's order (`tazero-alpha5`, `twilight-2.0b98`).

## Anti-virus

Impure rewrites the host exe's code in memory (265 sites, plus detour trampolines) and, since T1c,
eight bytes over a TADR DLL's PE entry point — a write into a foreign module's image, which is the
one new shape, and `PAGE_READWRITE` rather than `PAGE_EXECUTE_READWRITE` for that reason.
**Defender detects none of it** (MEASURED 2026-09-27, three full 16-setup runs, Defender with
`RealTimeProtectionEnabled`, `AntivirusEnabled`, `AMServiceEnabled` and `BehaviorMonitorEnabled`
all true: **0** detection events in `Microsoft-Windows-Windows Defender/Operational` and 0 in
`Get-MpThreatDetection`; no event of any id names `TotalA.exe`, `ddraw.dll` or a TADR DLL).
Read that log after a Windows session that changes how the DLL writes memory, and say in the
hand-over what it said. **Filter by id or you will read noise as a finding**: the detections are
1006–1009, 1015 and 1116–1119; id 5007 is a configuration change, 1150/1151 the hourly health
report, and id 2050 a sample upload — every 2050 on that box so far is an `amsistream-…`, i.e. the
harness's own PowerShell over SSH being sent to Microsoft for analysis, which is worth knowing
before putting anything private in a script. `win-watch.ps1`'s
`OpenProcess`/`ReadProcessMemory` is harness code and is never shipped.

## Windows

The box and its key are in `$TACOMPAT_CACHE/windows.json` (`--ssh`, `--key`, `--game` set it
once). **Ask the owner before each Windows session**: it is their desktop, and the game
windows appear on its screen. The runner refuses while any `TotalA.exe` runs, copies the
player's folder once (read only), then per setup rebuilds a work folder **at a path Windows has
never started the exe from** (the last one renamed, then mirrored), starts the game and a
window watcher (`tools/compat/win-watch.ps1`) as scheduled tasks in the logged-on session, and
stops the game before reading its logs. One setup at a time, by design. `--smoke SECONDS`
adds an in-game test for every Impure-active setup in a second unique folder, using tacli's
remote registry isolation. It checks commanders and mod content, applies the battle scenario,
requires the rendered roster to change, and runs the same window/code watcher during play.
It checks UI health and crash/refusal logs, then removes its own remote instance. Windows
multiplayer and the Wine suite's pixel-diff HUD gate are not part of this smoke.
The refusal rows (`pass-refused`, `pass-full`, their `-ends` twins, `pass-card-full`) run only under it and refuse
the lane in that battle; a setup with a lever plays no smoke. `pass-card-full` fills the test machine's GPU with
`vkfill`, and never runs on Wine, whose GPU is also the desktop's. Every row also judges test mode's attach line
(`store_misses`).

## The managed rows

`managed_setups` in `tacompat.py` derives them from `mods/*.json`, so a new mod has them without a line in
`setups.json`. They need the packages: `tools/modpack/modpack.py packages` (`~/.local/share/ta-compat/modpack/`).

- `managed-fetched-prota`: as `managed-<id>`, with the package downloaded by the DLL under test from a server in the suite and
  swapped in at the row's own start. The installer's bad cases are `tools/modpack/installtest.py`, which needs no game.
- `managed-<id>`: the mod installed into a clean stock folder and chosen by `mod=`. It runs beside its
  drop-in row, which is added if you name only this one, and its network game's other player is that drop-in folder. It
  fails if the types, FBI keys, a level's tables, or the two peers' `CRC_all` differ, or if no value was there to compare
  (`CRC_all` is 0 until a lobby's handshake fills it), or if the log names no refused loose unit file. It needs the fight and the
  network game, so `--battle 0` or `--mp 0` fails it.
- `matrix-<id>-on-<base>`: the mod in a folder another mod's drop-in install left. Ask with the name `matrix`,
  usually `--battle 0 --mp 0`: 20 rows in about 3 minutes. Not in the default list.
- `managed-refuses-<why>`: the box must name the reason and `mod=` must be gone from `impure.cfg`.

`tacompat.py windows` leaves all of them out: its path has no install.

A row with `memory: 4gb` has the exe's large-address bit set by hand, as Activate sets it for such a mod and leaves it on afterwards. `laa-<setup>` is retail,
each mod's drop-in and each managed mod with the bit, on Wine only (`tacompat.py windows` leaves them out). A managed mod that fails its row gets `"memory": "bit-off"` in its
`mods/<id>.json` until it is fixed, which also drops the row. Retail and a drop-in have no such mark: they run with the bit once a mod has set it, so a failure there blocks the release.
Escalation's managed row is its own: without the bit that mod runs out of memory loading.

## Adding a setup

A player's report names files: identify each by image size and md5 against the fixtures and
the TADR release list (the note's *Identifying a player's setup*). Add missing files as a
fixture (`files`: name → md5), then a setup in `tools/compat/setups.json`:

- `add`: fixtures in order; `files` is a list, `"*"` for all, or `{"name in folder": "name in
  fixture"}`; later entries replace earlier ones.
- `goal`: `{"outcome": "impure-active", "tadr_ran": false}` for every player's setup. Add
  `"tadr_started": true` only where TADR's own `DllMain` is what loads Impure (an exe importing
  `TDRAW`/`TAESC`): there it has written its first line to `tdrawlog.txt` before Impure exists, and
  that allowance covers that line and nothing else — an engine patch installed, a recorder log or
  any site of the game's code leading into TADR still fails the setup.
- `today`: what it does now, when that is not the goal; `today_windows` overrides fields on
  Windows. Also `tdrawlog`, `failure`, `loaded`, `not_loaded` to pin the evidence.
- `registry_roots`: where a Patch Loader moved the game's registry key (`RegistryPath=`), so the
  battle's map lands there too.
- `content`: `{"units": [...]}`, three unit types only this mod defines (list the mod's archives'
  `units*/*.fbi` against retail's) — every setup that ships a mod's own content carries one.
- `no_network_game`: why a setup plays none, in words and from a run; its column reads `no mp`.
  `tazero-wildhunt` carries it: its folder's network game is `tazero-alpha5`'s.
- `scenarios`: the setup's own `battle`, `host` and `join` scenarios. The battle's `setup.map` is
  the skirmish's map, so a setup that needs a map of its own (`tazero-wildhunt`: 6P Wild Hunt, a
  fixture of its own) names a battle scenario on it; the network game is on Two Continents.
- `levers`: files put in the game folder — a name for an empty switch file, or
  `{"file": name, "text": contents}` for a setting. A setup with one checks a mechanism,
  not a player's folder, and plays no battle and no network game: `gui-stress` writes `reseedstress=120` into
  `tagpu_gui.on`, so the UI layer asks itself for a fresh start every 120 presents, and passes
  only if the layer never asks for one of its own, never gives up, and its indexed fallback for a
  restored sprite is seen to run (`gui_stress` in its goal is the minimum number of fresh starts); `mayhem-11.3.0-net` turns the takeover off
  (`tagpu_takeover.off`) so the safety net has TADR to catch, and its goal is the net's refusal;
  `retail+tadr1-recorder` turns it off so the recorder runs before Impure's guarded COB patch
  installation. Its goal is `impure-refused`, `tadr_ran: true`, with the failure naming
  `0x00480770 COB bounded unit getters`: the foreign getter detour must not be overwritten.
  This is a positive safety control, not a supported way to run both implementations together.

Run the new setup before writing its `today` — write down what it did, not what you expect.
**The commit that makes a setup meet its goal deletes its `today`.**

## Traps

- **Two `tacompat.py wine` runs at once keep apart by construction**: each instance carries the
  run's tag (`compat-<setup>-<tag>`, `<tag>` = `s<NN>`, the lowest run-lock slot the run holds)
  and each network game a leased port, and the run lock admits them by their declared games
  (`min(-j, setups) + 2 × min(--mp-jobs, network setups)`), cut to the games its share of the GPU
  budget holds: a run plays no more games at once than its `games()` (`GameSlots`, and a seat per
  game), each under the `compat` cap (`tools/runlock-suites.cfg`), so two runs together stay inside
  the device's memory (`tools/runlock-vram.cfg`). A network game's two peers need their two seats
  at once: a run granted fewer than two games plays no network game, and each reads `could not
  run` by name instead of a joiner waiting forever for the host's seat.
- **A setup's instances go when it settles** (`drop_instances`): once its last stage has ended, its
  `compat-<setup>-<tag>` instance and its `-j` and `-a` ones are removed, unless its verdict is UNEXPECTED
  or the run is `--keep` -- those stay for diagnosis, until a run of the same name replaces them or
  `tacompat.py clean`. `clean` takes the whole run lock, so it never removes a running run's instance.
- **A run tests the DLL as it was when the run started**: it is copied once, and every instance,
  joiner and upload is made from that copy, whose hash the report names. Rebuilding during a run
  is safe; it tests nothing new until the next run.
- Every `tacli create` gives its prefix copies of the template's registry hives, never links,
  so `--prep-jobs` (8) are made at once and each copy is whole (tacli-design.md, *Every prefix owns
  its registry hives*). A prefix with an empty DirectPlay list or no RpcSs service had a cut hive;
  `create` refuses while an older prefix still links the template's.
- **A network game that never starts**: read `mp-sockets.txt` (every game socket, with its
  prefix) and the two `mp-*-wine.log` in the setup's results. Re-run the setup with
  `TACOMPAT_WINEDEBUG=+winsock` to trace the sockets — DirectPlay's DLLs are native, so Wine's
  own dplay channels never fire.
- The DLL refuses a `tacli-state` folder without the `-xtacli-test` token (registry test
  mode), so the runner renames it; the mods' exes are not launched through `tacli launch`.
- A Patch Loader that moves the registry (`RegistryPath=TotalM`, `ProTA`) starts with a fresh
  key whose default map the mod may lack: a "Maps\… .TNT" box. `registry_roots` fixes it.
- The main window is told from a box by size (≥ 560x400); a mod's window title can be plain
  "Total Annihilation".
- Wine's message-box traces carry no text: classify by window title and by the logs.
- **A first launch is not a later one on Windows.** The first start of an exe from a new path
  gets the compatibility engine's hook on the exe's `DirectDrawCreate` slot (`apphelp.dll`); the
  next does not. A fixed work folder tests only later launches — which is how v0.3 refused every
  fresh Total Mayhem install while the suite passed. To reproduce by hand, copy the folder to a
  new path and start it once.
- On Windows, SSH cannot see the desktop's windows (every title reads empty); the watcher
  must run as an interactive scheduled task. The game holds `log\tagpu.log` open until it is
  stopped.
- **A run is only evidence if the watcher saw it.** A Windows run whose watcher never wrote its
  `done` line is `no-result`, never a guess from the logs: a retail setup still "meets the
  goal" on frames drawn alone, so a dead watcher hides behind the controls. Read a setup's
  `watch.jsonl` when a result surprises you.
- The watcher runs under the **32-bit** PowerShell (`SysWOW64`): a 64-bit one lists only the
  exe among a 32-bit game's modules. Windows PowerShell 5 writes its UTF-8 files with a
  byte-order mark, which the runner strips when it reads them.
- **The watcher has no window** (`conhost --headless`, `watch_task`). PowerShell's
  `-WindowStyle Hidden` still makes a console, and a console created after the game's window
  takes the foreground: the game is then never the focused window, and the intro movie, which
  plays only while `GetFocus()` is the game's window (`0x47C3A4`), stands still. That reads
  `impure-inactive` on every setup whose start-up is slow enough to lose the race — the retail
  exe beside TADR's files, whose takeover does the most work before the window [INFERRED]. A run that stops at the movie
  with nothing but `gui: movie` in `tagpu.log` is this, not a hang: check which window holds
  the foreground before suspecting the DLL.
- **A demo file proves nothing about the recorder**: the 2006 one wrote none in a network game
  while it ran. Its log is the evidence — and only of the DirectPlay way in, never of the
  entry-point one, which leaves the game folder untouched. Reading the process is what covers that.
- **Where a DLL lands in memory differs between Wine and Windows, and only an instruction is
  evidence.** Windows mapped the 2006 recorder at `0x020C0000` and Mayhem's at `0x00910000`;
  Impure's own jump displacements are about `0x020F0000` and its own `mov esi,[esi+0x92]` begins
  `8B 96 92 00` = `0x0092968B`. Judged as addresses, those refused two installs over 35 of our own
  patch sites, on Windows only. Hence: a verdict rests on `E8`/`E9`/`FF 15`/`FF 25`/`push;ret`/
  `mov;jmp`, and a held value is counted and left alone, in the DLL and in `decode_run` alike.
  **A finding whose site is one of Impure's own patch addresses (the `enginefix`/`limits` lines in
  `tagpu.log`, give or take one byte for the opcode) is a decode bug, not TADR** — check that
  before believing a refusal.
- **A refusal naming a DLL of the game folder may be the mod's own byte, not TADR's.** Impure
  refuses only for a target inside a module carrying TADR's marker; a `takeover:` log line ending
  `(not TADR: the mod's own)` is working as intended. If a legitimate mod DLL ever *does* refuse,
  the marker test is what to look at, never a widening of the rule.
- **Each run owns its X server process.** Automatic displays use Xvfb's `-displayfd` allocation
  and ready acknowledgement; an explicit display is accepted only if the process started by
  this invocation owns it. A failed claim must not adopt another run's server. Cleanup waits
  for its owned process and never removes a lock by display number. Suite preparation,
  single-player and multiplayer launches all use automatic reservation; checking for a vacant
  socket earlier cannot reserve a number against another test driver.
  The readiness reply is newline-framed: pipe reads may split its number from the newline,
  so the reader accumulates within its byte bound before judging ownership.
- **"stopped moving at #n on the way to #m" from `tacli ui select` is usually a dropped batch, not a
  separator.** A rapid batch of arrow presses is partly dropped by design and a busy game can
  swallow one whole; Total Mayhem's 106-row map list stopped at #35 on one run and #59 on another,
  both of them drops. `ui select` now needs three no-progress rounds before it calls it a wall, so a
  real separator still fails and a drop recovers. A failure at the *same* index every time is the
  structural one.
- **The joiner's session list fills when SELGAME opens and on UPDATE, never by itself**: a host
  still busy with its map load is missing from it. The runner presses UPDATE every five seconds
  while JOIN is grey, as a player would, for up to 300 s (Total Mayhem needed it one run in three;
  Escalation's host was still grey after six presses).
- **A mod's front end is not stock's, and a screen still coming up is not a failure.** Both walks
  retry a click while the answer is "no active gui" or a gadget that is not there yet, and the
  single-player walk stops early when a click lands on `ARMMAIN`/`CORMAIN`: Escalation's Skirmish
  button goes straight into a game, so there is no Start to press.
- `DPlayHelpWndClass` is DirectPlay's own 1x1 helper window, opened with a session: not a box.
- **DirectPlay's NAT helpers stay refused** (`dpnhpast,dpnhupnp=d` in `DPLAY_OVERRIDES`). With
  them in, a mod's joiner in a parallel run sometimes listed no session while the host's own name
  server held the port; the report names the port's holders if a join ever finds none again
  ([networking-lobbies](../../../research/notes/networking-lobbies.md) item 4).
- **A host frozen at CREATE NEW GAME** (the click on Next never returns, no frame after it) was
  seen twice on 2026-09-27 while two `TotalA.exe` of another session were stuck on the machine —
  `<defunct>` in `ps`, with live threads — and not in the eight games after they were killed.
  The cause is not established; look for such a process before blaming the change (the port
  check sees only listeners), and kill one only with the owner's leave.

## Maintaining this skill

State the present; replace rather than annotate; the story of a run belongs in the note or
the commit. A new setup or outcome is documented in the note and here in the same commit.
