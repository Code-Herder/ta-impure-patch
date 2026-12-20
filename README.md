<p align="center">
  <a href="https://visualta.tauniverse.com/impure/"><img src="research/notes/assets/readme/banner.webp" alt="Impure Patch, over a Total Annihilation base" width="100%"></a>
</p>

<h1 align="center">Impure Patch for Total Annihilation</h1>

<p align="center">
  <a href="https://github.com/Code-Herder/ta-impure-patch/releases/latest"><b>Download</b></a> ·
  <a href="https://visualta.tauniverse.com/impure/">Website</a> ·
  <a href="https://youtu.be/MZCJUIns_6I">Short film</a> ·
  <a href="https://github.com/Code-Herder/ta-impure-patch/issues">Report a problem</a>
</p>

My concept for this project was: what if I did the most ridiculously over-the-top patch for Total Annihilation and retrofitted a modern 3D engine into the original game as a patch?

It's a single `ddraw.dll` that patches the 1997 game in memory each time it starts. It's still the original game underneath.

| Zoom in on one base… | …or out to the whole map |
|:---:|:---:|
| <img src="research/notes/assets/readme/zoom-near.webp" alt="A base seen up close, with its shadows"> | <img src="research/notes/assets/readme/zoom-far.webp" alt="The whole map, with every unit drawn as an icon"> |

## Install

1. Download the zip from the [latest release](https://github.com/Code-Herder/ta-impure-patch/releases/latest).
2. Unzip every file next to `TotalA.exe`. If you play a mod, use the mod's folder and leave its own files as they are, TADR's included.
3. Start the game as usual. The settings are in **Options ▸ Visuals** in the main menu, and behind the cog at the top right during a game.

**You need** your own copy of Total Annihilation 3.1 (Steam and GOG both sell it) and a graphics card with Vulkan 1.0. It runs on Windows, and on Linux under Wine with `WINEDLLOVERRIDES="ddraw=n,b"`.

**In multiplayer, everyone needs the same version** of the patch and the same unit files.

**Your game's files stay as they are**, with one exception: activating Escalation from the MODS button lets `TotalA.exe` use 4 GB of memory, and keeps the original beside it as `TotalA.exe.pre-4gb`. To remove the patch, delete its `ddraw.dll`.

The `README.txt` in the zip covers every option, the files the patch writes, and how to turn single features off.

## What you get

### A new renderer

- **Vulkan instead of the 1997 software renderer**, at your monitor's own resolution, widescreen and 4K included.
- **Zoom on the mouse wheel**, holding the ground under the pointer. Ctrl+wheel back jumps to the whole map, where units become icons.
- **Classic++**: the game's art restored to full colour, with lighting and cast shadows. Prefer the original look? It's one option away.
- **The interface scales with your screen**, and the cursor, text and minimap stay sharp.

### Replays you can play

<img src="research/notes/assets/readme/replay.webp" alt="A replay, with its timeline and player controls">

- **Every game is recorded**, skirmish and multiplayer. It records the simulation itself, not the network traffic, so you can jump to any moment.
- **Take over a replay**: pick a player and play on from that point.
- **Rewind a skirmish** while you're playing it, then carry on from an earlier moment.
- **Watch it your way**: one player's view or the whole map, their camera, cursor and chat, bookmarks, and charts of every economy and army.

### Quality of life

| | |
|:---:|:---:|
| <img src="research/notes/assets/readme/smartsel.webp" alt="A selection box over a base"><br>**Smart box select** takes your army and leaves the base alone | <img src="research/notes/assets/readme/formation.webp" alt="Tanks spread out along a curved line"><br>**Formation move** spreads units along the line you draw |
| <img src="research/notes/assets/readme/reclaim.webp" alt="Builders reclaiming a field of wrecks"><br>**Reclaim sweep** shares a field of wrecks between your builders | <img src="research/notes/assets/readme/wiki.webp" alt="The Commander's page in the in-game wiki"><br>**In-game wiki** with the tech tree, every unit and playable tutorials |

- **Building**: lines, blocks and rings in one drag, extractors that snap to the best spot, Quick Build and upgrades with one order, and the time left on everything under construction.
- **Seeing**: range rings, radar and sonar coverage, and radar contacts at every zoom.
- **Allies**: shared sight, even with an AI ally. Their metal and energy on screen, resources sent with a click, and a board to draw on the map together.
- **Builders** that clear their own site and stay out of a factory's way.

### A tougher computer player

**ImpAI** is the default opponent in skirmish. It plays by the same rules as you, without cheating, in an economy or a rush style. The original AI is still there to pick.

### Bigger games

- Up to **1500 units a player**, where the original stops at 500.
- **Pathfinding on several CPU cores**, and much cheaper targeting and unit scripts, so huge battles keep moving.
- Fixes for many of the original game's own bugs and crashes.

## Mods

| Mod | With Impure |
|---|---|
| Total Mayhem, ProTA, TA: Escalation | Install them from the **MODS** button in the main menu, or put Impure in the folder you already have |
| TA Zero, TA Twilight | Put Impure in the mod's folder |
| gammata's drop-in package | Not supported yet |

TADR's own code doesn't run while Impure is installed. Impure brings its own replays, whole-map view, limits and fixes instead, and reads the unit and weapon keys TADR added for mods.

**If you make mods**, Impure also gives you:

- **Up to 16 weapons per unit**, where the original stops at 3. Name them `Weapon4` to `Weapon16` in the unit's file, with matching scripts. [How it works](research/notes/extra-weapons.md).
- Room for 16,384 unit types and 4,096 weapons.
- The extra script values TADR added for units.

## The tools

A large share of the work never ships. It's the tooling that lets me, or a coding agent, change a 1997 game and check the result without clicking through its menus. It lives in `tools/`.

| Tool | What it does |
|---|---|
| [`tacli`](docs/tacli.md) | Drives the game from the command line: starts it, works its menus, gives units orders, reads what's on the map, and plays several games side by side, multiplayer included |
| [Scenarios](research/notes/scenario-format.md) | JSON files that describe a situation: the map, the sides, the units, the camera. One command takes the game from its menus straight into it |
| [`tacob`](research/notes/tacob-design.md) | An editor for unit scripts: compiles BOS to COB, decompiles it back, and runs the script on the unit's model without starting the game |
| [`ta3do`](research/notes/model-export.md), `ta3domod` | Export the game's models to glTF and render them, and edit a `.3do` directly |
| `hpipack` | Packs files into the game's archives (`.hpi`, `.ufo`, `.ccx`, `.gp3`) |
| [`tascene`](research/notes/tascene-design.md) | Draws a real map and its units in the browser with the patch's own shaders, to try a look without starting the game |
| [`unditherer`](unditherer/README.md) | Restores the game's 256-colour art to full colour. Classic++ uses its models |
| [`tacompat`](research/notes/compat/suite.md) | Plays the patch beside TADR and every supported mod, alone and in network games, before each release |

## The wiki

[`research/notes/`](research/notes/) is everything learned about the game's engine along the way: where things are in `TotalA.exe`, how they work, the file formats, and how each part of the patch hooks in. Good places to start:

- [The engine, one page per subsystem](research/notes/engine/)
- [The patch, one page per module](research/notes/modules/)
- [The game's file formats](research/notes/file-formats.md)

To read it as a searchable site, install Python's `markdown` package, run `python3 research/build_wiki.py`, and open `research/site/index.html`.

## Building it

The DLL is cross-compiled on Linux. On Debian or Ubuntu:

```bash
sudo apt install gcc-mingw-w64-i686 make zip python3 zstd
make -C tagpu/ddraw -j"$(nproc)"     # tagpu/ddraw/ddraw.dll
tagpu/release/package.sh             # the release zip, in dist/
```

GitHub Actions runs the same two commands on every push to `main`, and a `v*` tag publishes the zip as a release.

## Licence and credits

MIT, see [`LICENSE`](LICENSE). It covers the original work in this repository only.

Total Annihilation is the work of Cavedog Entertainment. This repository ships no part of the game. The patch is built on [cnc-ddraw](https://github.com/FunkyFr3sh/cnc-ddraw) by FunkyFr3sh and on Microsoft Detours.
