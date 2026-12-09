# The in-game wiki: Impure's features, shown and tried in the game

## Status

**Designed 2026-10-25; the browser mockup is the first build, and the DLL has the wiki's core.**
The owner wants a wiki inside the game that explains Impure's own features with examples a player
can watch and try. The decisions below came out of a design interview with the owner on
2026-10-25; each is recorded with its reason. The DLL carries the tree and the entries, runs the
simplified simulation in C, which the mockup runs too (one simulation, three builds), lays the window out
in C, equal to the mockup's boxes, lines and baselines, and builds the stage's picture as the
replay HUD's ops, equal to the mockup's canvas call for op. On the Vulkan lane the game draws the
wiki button and opens the window over the game, takes every input while it is open and pauses
single player; the window holds the page -- the tree, the demo list, the entry's column -- and the
stage with the selected demo playing, driven by the page's controls, the wheel and the scrollbars,
or Try it yourself, the demo's scene handed to the player
([the plan](ingame-wiki-plan.html), landings 2 to 5). The stage's ground is the game's own: the
description's tiles, its deposits and vents and the engine's fog, drawn by Impure's own terrain and
feature passes; its units are the game's models, drawn by Impure's own unit pass, facing where they
walk or work, buildings rising in the nanoframe, translucent ghosts at the cursor and the gesture's
sites; a type the running game does not have stays the whitebox's box ([the 3D stage's
plan](ingame-wiki-3d-stage-plan.html), landings 6g and 6h). Under each supported mod the stage
draws the mod's own files, read in the running game's order ([below](#the-3d-stage-under-the-mods),
landing 6i). Beside the map the stage shows the running mod's left sidebar, its minimap and the
page the engine would show, and its build menu is the only one: a scripted build is the cursor's
trip to the button, and in Try it yourself the player presses it
([below](#the-left-sidebar-on-the-stage)). Every demo plays the player's own side in the running
mod: its units, their figures and their display names are that side's own, picked from the mod's
files by one rule that names no mod, and the demo plays, and its captions name, the buttons of the
player's Interface Type ([below](#the-per-mod-tutorials)). The owner's decisions for the sidebar
and the tutorials are [below](#the-sidebar-and-the-per-mod-tutorials-the-owners-decisions). The
units run their own COB scripts in the simulation, through one C host on our own COB VM: a
builder works only once its script has taken its build stance, the Quick Build demos wait for
the work to be done, the stage draws the poses the scripts set, in the game and in the mockup,
and a builder at work sprays the engine's nano particles from the piece its script names; the
units and the sidebar say what the engine would say -- select, ok, arrived, build, the button
sounds -- through a DirectSound object of the wiki's own, at the player's volume
([the COB plan](ingame-wiki-cob-plan.html), L3a, L3b, L4a and L5 built; [below](#the-units-scripts),
[*The units' sounds*](#the-units-sounds)). **A game entry** (`"frame": "game"`) shows a small game
instead of a demo: its page is the theatre layout, its stage the whole game frame -- the running
mod's top and bottom bars in its own art, the left sidebar as a watcher sees it, the map with both
seats' units, and the replay HUD at 100 % -- and its demos press the replay HUD's controls on a
replay of a game the wiki's own simulation plays, with scripted kills, wrecks, the death sound and
the engine's economy; Try it yourself hands those controls to the player. The first, **Watching a
game**, is built in both the mockup and the game. The second, **Rewind a skirmish**, is a *live*
game entry: its demos play a live skirmish with the top bar's rewind button and the strip, the
past re-simulated beside the held live game and Play from here forking it by the recorder's own
rules; it is built in both the mockup and the game, Try it yourself taking the world of the live
frame as well as its HUD. The third, **Take over a replay**, is a *takeover* game entry: a replay
with the replay HUD's Take over -- the picker, the Forks bay and its lanes, Save as a replay,
Delete, the fourth fork's eviction -- whose takeover turns the replay into Rewind's live game as
the seat taken, any seat, each seat having its own cursor; it is built in both
the mockup and the game. The fourth, **Players and the camera**, is a *players* game entry: a
replay on a screen smaller than its map, with the replay HUD's players column -- Jump and Follow
moving the camera to a seat's recorded view, Sight showing one seat's fog, sight and radar
contacts, the overlays' switches and the stats window -- and every recorded seat's cursor, clicks
and selection drawn over every replay view; it plays in both the mockup and the game
([below](#the-game-frame-on-the-stage-the-replay-entries);
[the replay entries' plan](ingame-wiki-replay-plan.html)).

| What | Where |
|---|---|
| The tree of categories and entries | `art/wiki/tree.json` |
| One entry: its text, its mods, its demos | `art/wiki/entries/<id>.json` |
| The mockup, which reads only those files | `tools/wiki/mockup/` (`index.html`, `wiki.js`, `wiki.css`, `simhost.js`, `text.js`, `stage.js`; for a game entry also `replay.js`, `frame.js`, `bar.js` and `tools/hudart/mockup/hud.js`; under `gfx=game` also `scene.js`, `gfx.js` and `tools/tascene-render.js`) |
| The window's art kit | `art/wiki/kit/` (`kit.json` and `parts/`), in `art/hud/kit.json`'s format, fitted by `tools/hudart/fit.py --set wiki` from the parts as cut in `art/wiki-full/kit/` |
| The stage's fallback cursor icons, the controls' glyphs and the tree's marks | `cursor_*.png`, `i_play`, `i_pause`, `i_replay`, `i_open`, `i_shut` and `i_dot` in the kit, written by `tools/wiki/cursors.sh` from `stage.js` `cursorShape` and `tools/wiki/mockup/glyphs.js` |
| The window's layout numbers and its text roles | `art/wiki/layout.json`, which `wiki.js` sets as custom properties of the frame (`--w-` and the number's path) for `wiki.css`, and which the DLL reads |
| The stage in 3D, as the game will draw it | `tools/wiki/gfx.py` resolves each stage description and each entry's units from the local install into the gitignored `tools/wiki/mockup/gfx/`; under `gfx=game`, `scene.js` turns each view into model records and the fog grid, and `gfx.js` renders them with `tools/tascene-render.js` (tagpu's own shaders, which the tascene lab shares) |
| The stage's ground as references: which tile of which map in each square, which feature on which cell | `art/wiki/stage/<entry>.<scene>.json`, one per scene of an entry, written and checked against the local install by `tools/wiki/stagemap.py` (`tiles`, `build`, `check`) through `tools/wiki/tavfs.py`, the engine's file precedence in Python; packed into `WIKIPAK` with the entries |
| The demos' generators; the headless check of every demo | `tools/wiki/gen-quickbuild.mjs`, `tools/wiki/gen-buildshapes.mjs`; `tools/wiki/simcheck.mjs` |
| The data in the DLL | `art/wiki/` (`tree.json`, `layout.json`, the entries) packed by `tools/hudpak.py --set wiki` into the resource `WIKIPAK`; read by `tagpu/ddraw/src/tagpu_wikidata.c` (through `tagpu_pak.c`, the archive reader the HUD shares) |
| The window's layout in the DLL | `tagpu/ddraw/src/tagpu_wikilay.c`: pure, the HUD stack's ops, text and hit boxes for a page state (`WIKIPAGE`), built from the widgets of `tagpu_uikit.c` (the browser's rounding, wrapped text, scrolling panels, rows, buttons, badges, the hit map) |
| The kit in the mockup | `tools/uikit/uikit.js` and `uikit.css`: loading a kit, painting its parts on the page's `[data-part]` boxes, setting the layout's numbers and text roles as CSS. `wiki.js` calls them |
| The layout check, C against the mockup | `python3 tools/wiki/wikilaycheck.py`, with `tools/wiki/wikilaycheck.c` |
| The simulation in the DLL | the wiki's front end `tagpu/ddraw/src/tagpu_wikisim.c` (the entry points, the UI it emulates, scripted input, selection, the scene and the casting) over the shared simulation core, `tagpu/ddraw/src/tasim_*.c` and `tasim.h` ([the shared core](impai/shared-core.html)) |
| A game entry's replay, frame and bars | the replay layer `replay.js` / `tagpu/ddraw/src/tagpu_wikireplay.c`, a live entry's rewind, a takeover entry's Take over and a players entry's camera, Sight, switches and samples included, its fork rules the recorder's own `tagpu/ddraw/inc/tagpu_recrules.h`; the frame (the frame's views, the frame record, the stage HUD's state, the cursor, Leave's question, Try it's presses) `frame.js` / `tagpu_wikiframe.c`; the two bars in the mod's art `bar.js` / `tagpu_wikibar.c` ([below](#the-game-frame-on-the-stage-the-replay-entries)) |
| Their checks, C against the mockup | `node tools/wiki/barcheck.mjs` (with `tagpu/ddraw/tests/wikibartest.c`), `node tools/wiki/framecheck.mjs` (with `tagpu/ddraw/tests/wikiframetest.c`); `simparity.mjs`'s game and replay passes; `node tools/wiki/castcheck.mjs` (the castings' sight figures and sight tables); `wikilaycheck.py`'s theatre cases; `python3 tagpu/ddraw/tests/huddrawtest.py` (`HOP_TRI` and the chart slots); in the game `wiki_regression.py <instance> watch`, `rewind`, `takeover` and `players` and `mods`' steps w6, w7 and w8 |
| The simulation in the mockup | `tools/wiki/mockup/simhost.js`, the drop-in over the C host (`tagpu/ddraw/tests/wikihost.c`, `wikitest serve`), through `tools/wiki/serve.py`'s `POST /sim` in the page and `tools/wiki/hostchan.cjs` under node; the three builds from `tools/wiki/wikibuild.mjs` |
| The parity check, the three builds and the replay layer | `node tools/wiki/simparity.mjs [-j N] [--shard K/N] [--record DIR] [--against DIR]`, with `tagpu/ddraw/tests/wikitest.c`; the work items dealt by `build/simparity-costs.json`; `--hash` prints each demo's final state hash from the host |
| The stage in the DLL | `tagpu/ddraw/src/tagpu_wikistage.c`: a view copied by value, built into HUD ops, each tagged with its range; `tagpu_wikiscene.c`: the ground's cells, feature quads and fog grid; `tagpu_wikiworld.c`: the 3D stage's producer for the wiki's copies of the world passes — [GPU status](gpu-status.html) §2.12d |
| The 3D ground's check, C against the mockup | `node tools/wiki/scenecheck.mjs`, with `tagpu/ddraw/tests/wikiscenetest.c`; in the game, `tools/wiki/stage3dcheck.py` over `wiki_regression.py stage3d`'s captures, waiting on the page's own signals (`settled()` in `wiki.js` and `gfx.js`) and never on a time; `python3 tools/test_stage3dcheck.py` holds that walk offline |
| The stage's check, C against `stage.js` | `node tools/wiki/stagecheck.mjs`, with `tagpu/ddraw/tests/wikistagetest.c` |
| The units' poses | in the DLL `tagpu_wikistage.c` `tagpu_wikistage_pose` (the pose pool, game thread) and `tagpu_wikiworld.c` `pose_compose` (render thread) over `tagpu_posemath.h`; in the mockup `tools/wiki/mockup/pose.js`; `tools/wiki/posecheck.py` holds `pose.js` to tacob's composition |
| The sidebar's fallback layouts | `art/wiki/side/fixture.json` (480 rows) and `fixture-tall.json` (768 rows), synthetic |
| The sidebar in the mockup | `tools/wiki/mockup/side.js` (the column's composer); the simulation (the layout's check, the router, the buttons and the build trip: `tagpu_wikidata.c`, `tagpu_wikisim.c`); each installed mod's pack under the gitignored `tools/wiki/mockup/gfx/side/<mod>/`, written by `tools/wiki/sidepacks.py` through `gfx.py --side-only` |
| The sidebar in the DLL | `tagpu_wikiasset.c` (`tagpu_wikiside_load`, the reading) over `tagpu_guifile.c` (the .GUI files by position); `tagpu_wikiside.c` (the composer); the router and the buttons in `tagpu_wikisim.c`, the column's ops in `tagpu_wikistage.c` |
| Each side's casting, by the cast rule | `tools/wiki/gfx.py` (`side_casting`, into each pack's `side.json` by `tools/wiki/sidepacks.py`, which checks the stock identity); in the DLL `tagpu_wikiasset.c` (`tagpu_wikiside_load`) |
| The castings' sight figures and the sight tables, checked | `node tools/wiki/castcheck.mjs` (the game frame's *The checks*: a players entry's) |
| The fixture's castings | `tools/wiki/casting-fixture.json`: `identity` (the entries' own types and figures), `shifted` (invented figures, a 3 × 3 builder and a 4 × 4 geothermal plant with four interior G cells), `unbound` (`identity` without the wall) |
| The text filled for the side and the interface | `tools/wiki/mockup/text.js`; in the DLL `tagpu/ddraw/src/tagpu_wikitext.c`; `node tools/wiki/textparity.mjs [--wine]` holds the two equal |
| Every check that plays no game, in one run | `tools/wiki_regression.py - offline` |
| The whole gate, at once | `tools/wiki_regression.py - gate --shots DIR [-j N] [--resume] [--keep]`: the offline checks on slots of the run lock of their own, from the moment the queue grants them, and every game lane (each single-player mode on its own instance `wikigate-<tag>-<mode>`, private registry and private X server, each setup of `mods`) under one hold of the run lock, one step a lane in the runs viewer, each lane's log in DIR ([the plan](wiki-gate-plan.md)) |
| The sidebar's checks | `node tools/wiki/sidecheck.mjs` (with `tagpu/ddraw/tests/wikisidetest.c`); `python3 tools/wiki/assetcheck.py --side`; `tools/wiki/sidedump.mjs` (a pack's column for a state, as a PNG) and `tools/wiki/sideview.mjs` (the simulation at a game dump's state) |
| The window in the game | `tagpu_wiki.c` (input, pause, the page's state and the demo's simulation; game thread), `tagpu_wikistate.c` (`tagpu_wikilay.c` and `tagpu_wikistage.c` on the record) and `tagpu_vk_hud.c` (drawing; render thread) — [GPU status](gpu-status.html) §2.12c |
| The game test of the window | `tools/wiki_regression.py <instance> sp|page|demos|try|recorded|asset|stage3d|units|cursor|watch|rewind|takeover|players --launch`, `tools/wiki_regression.py <name> mp`, `tools/wiki_regression.py all mods --shots DIR` (the 3D stage under each supported setup: [below](#the-3d-stage-under-the-mods)); `demos --shots DIR` grabs each entry's demo mid-play beside the mockup's; `stage3d --shots DIR` captures the 3D stage through the trigger `tagpu_wiki.shot` and compares it with the mockup's; `units --shots DIR` does the same with the units, then the facing, the `nounit=` lever, the stage at rest over the frame count (`tagpu_wiki3d.count`: no work, its render-thread time said) and a reclaim in the game; `try` replays two demos through Try it yourself's stage as device input and holds the game's simulation to `simparity.mjs --try` |
| The units' scripts | `tagpu/ddraw/src/tagpu_wikicob.c`, the host on `tagpu_cobvm.c`, which the simulation calls in-process, in the DLL and in the mockup's host alike; the scripts read from the gfx packs (`tests/wikicobfile.h` `cob_packs`); `tools/wiki/serve.py`'s `POST /cob` serves the host alone, for `tools/test_cobvm.py` and `tools/wiki/cobcorpus.py` |
| The nano spray | the particles in the simulation (`tasim_fx.c`, `tagpu_wikisim.h` *THE NANO SPRAY*), the piece's origin from the host (`tagpu_wikicob_query`, `tagpu_wikicob_origin`); drawn by `tagpu_wikistage.c` and `stage.js` ([the COB plan](ingame-wiki-cob-plan.html), *The spray*) |
| The sound | the events in the simulation (`tasim_fx.c`, `tagpu_wikisim.h` *THE SOUND*); in the DLL the WAVs read on the 3D load's thread (`tagpu_wikiasset.c` `sound_load`, parsed by `tagpu/ddraw/src/tagpu_wav.c`) and played by `tagpu/ddraw/src/tagpu_wikisound.c`; in the mockup `tools/wiki/mockup/sound.js` over the pack's `sounds.json` and WAVs, which `gfx.py` copies from the install into the gitignored `tools/wiki/mockup/gfx/` ([below](#the-units-sounds)) |
| The sound's checks | `python3 tagpu/ddraw/tests/wavtest.py` (the WAV parser on hostile files, and against `gfx.py` `wav_pcm` on every pack WAV); `assetcheck.py`'s `sound` element; `simparity.mjs` (hash item 10) and `simcheck.mjs`'s sound rule |
| Serving it | `python3 tools/wiki/serve.py`: the repository with `Cache-Control: no-cache`, the simulation host at `POST /sim` (and the COB host alone at `POST /cob`); then `http://127.0.0.1:8000/tools/wiki/mockup/` |
| The tech tree entry | `art/wiki/entries/techtree.json` (`"frame": "techtree"`); in the mockup `tools/wiki/mockup/techtree.js` (the model, the layout, the drawing, the hit test), `unitview.js` (the unit's model in 3D) and `wiki.js` (the stage's input and the unit's panel); the data, each mod's `gfx/side/<mod>/techtree/`, written by `tools/wiki/gfx.py` `tech_pack` through `sidepacks.py` ([below](#the-tech-tree-entry)) |
| This page | the decisions, the data format and the simulation's contract |

Nine entries. First, at the top level and above every category, **Tech tree**: the running mod's
build tree, browsed on the stage with each unit's panel; the unit's 3D view is the mockup's alone so far
([below](#the-tech-tree-entry)). Under Quality of Life: in Building, **Quick Build: Resource Extractors** and
**Build Lines, Grids and Rings** (the Shift-drag placement family); in Reclaiming, **Reclaim
Sweep**; in Camera, **Mega map and strategic icons**, a text entry
([below](#a-text-entry-mega-map-and-strategic-icons)). Under **Replays**, a top-level category after it, the four replay entries in this order:
**Watching a game**, **Take over a replay**, **Rewind a skirmish** and **Players and the camera**
([the replay entries' plan](ingame-wiki-replay-plan.html)).

## The decisions

### The mockup specifies the layout and the drawing; the C specifies the simulation

- **A permanent browser mockup, maintained like the replay HUD's** (`tools/hudart/mockup/`). It is
  not a throwaway: it is where the wiki is designed and changed first.
- **It is the specification of the wiki's layout and drawing.** The DLL copies it: the same
  layout, the same data, the same drawing. Nothing goes into the game that the mockup does not
  show. **The simulation is the DLL's own C**, and the C core and its notes are its
  specification: the mockup plays every demo through that C, run as a host process
  (`tools/wiki/mockup/simhost.js`, *The simulation's contract*, below), so there is one
  simulation and nothing to keep equal to it. The replay layer, the frame, the text and the
  stage's drawing stay JavaScript twins of their C, which `simparity.mjs`, `framecheck.mjs`,
  `textparity.mjs`, `stagecheck.mjs`, `sidecheck.mjs` and `scenecheck.mjs` hold equal, as
  `laycheck.py` holds the HUD's layouts.
- **Try it yourself is a simplified simulation in the game too.** A second hidden game instance,
  or swapping the running game out for a practice scene and back, were considered and declined
  (2026-10-25): the simplified simulation is enough, and the mockup, which runs the same C, is
  then exact. It calls the real shapes, `tagpu_placegeo.c`'s `place_shape` and `place_ring`,
  which read nothing but their arguments, and the game's own rules: the snap scorer and Quick
  Build's choice (`tasim_snap.c`), the placement gesture's (`tasim_place.c`) and the reclaim
  sweep's (`tasim_sweep.c`), which the front end (`tagpu_wikisim.c`) calls through the core's
  `WORLDQ` (`tasim_worldq.c`) as the game's UI (`tagpu_resource.c`, `tagpu_place.c`,
  `tagpu_sweep.c`) calls them through the engine's (`tagpu_worldq.c`). What the front end keeps
  of its own is the input around them -- the cursor site, the press and the release, the keys, the
  sweep's popup -- each naming the function of `tagpu_resource.c`, `tagpu_place.c` or
  `tagpu_sweep.c` it mirrors.

### Content is data

- **The tree** is `art/wiki/tree.json`: categories that nest to any depth, their leaves entries.
- **An entry** is `art/wiki/entries/<id>.json`: title, subtitle, text, the mods that lock the
  feature off, its unit figures and its demos.
- **A demo is a scene and an input timeline, nothing more.** The inputs (cursor moves, keys and
  buttons down and up, waits) are played through the same simulation as Try it yourself, which
  draws whatever follows from them. A demo therefore cannot show something the rules would not do,
  and a demo and Try it yourself cannot disagree. The one scripted extra is a caption, written at
  a given tick.
- `art/wiki/` mirrors `art/hud/`, and the DLL embeds it the same way: `tools/hudpak.py --set wiki`
  packs `tree.json`, `entries/*.json`, `kit/kit.json` and `kit/parts/*.png` into the resource
  `WIKIPAK`.

### The window

- **Opened by a button at the top right of the game**, in the row of Impure's own buttons: from
  left to right, **wiki**, rewind, gear. The gear is Impure's options sprocket, 28 × 28 bar pixels
  at x = W−44..W−16 of the 32-pixel top bar (`tagpu_menu.c` `trigger_rect`); the rewind button is
  the replay HUD's, 28 × 28 at W−75..W−47, 3 pixels left of it (`art/hud/layout.json` `live.entry`),
  shown only in a live, recorded, single-player skirmish on Vulkan. The wiki button is 28 × 28,
  3 pixels left of the rewind button; where the rewind button is absent it takes that slot, next to
  the gear.
- **About 90 % of the game screen**, centred, and it follows the screen's resolution and aspect.
  The share is a setting of the mockup (`size=`), to be tuned.
- **Single player pauses while it is open; multiplayer keeps running.**
- **It takes all input while open.** A click on the margin of game around it does nothing to the
  game. In multiplayer the game keeps moving behind it and the top bar keeps counting, so the
  player can see time passing, but cannot order until it is closed.
- **Closed by Esc, its X, or the wiki button.** No hotkey opens it yet: most free keys collide with
  TA's or a mod's bindings.

### The page

```
┌ Wiki ────────────────────────────────────────────────────────── [X] ┐
│ Tree        │ Demos            │ Quick Build: Resource Extractors     │
│ ▾ Quality…  │ 1 Snap onto the  │ subtitle                             │
│   ▾ Building│   deposit        │ (● Turned off in this mod)           │
│     • Quick │ 2 Hold Alt …     │ ┌──────────── stage ───────────────┐ │
│       Build │ 3 Click a deposit│ │                                  │ │
│             │ …                │ └──────────────────────────────────┘ │
│             │ 11 Fog           │ caption                              │
│             │                  │ keys: [Shift] + [Right-click]        │
│             │                  │ ▶ ⟲  1× 2×   [Try it yourself]       │
│             │                  │ About: the entry's text, scrolled    │
└─────────────┴──────────────────┴──────────────────────────────────────┘
```

- **The tree** on the left; selecting an entry opens **its demo list** as a second column.
- **The stage** fills the rest, with the demo's caption under it, a strip of the keys and buttons
  held at that moment, and the controls: play/pause, replay, 1× and 2×, Try it yourself.
- **A demo plays when it is selected**, and holds its last frame when it ends; replay plays it
  again.
- **Try it yourself takes over the stage from the selected demo's scene**: the same map, units
  and fog, with the script stopped and the controls handed to the player. Back to demo returns.
- **The entry's text** scrolls below the controls.
- **An entry with no demos is a text entry** and lays out as its title, subtitle, badge and text,
  the text taking the stage's room; the demos column says No demos (`wiki.js` `#entry.text`,
  `tagpu_wikilay.c` `entry_col`). No `stage`, `play`, `replay`, `x1`, `x2` or `try` hit is drawn,
  so the frame record's stage rect stays zero and nothing looks up a stage for it.
- **An entry with `"frame": "game"` takes the theatre layout instead**: the tree stays in its
  column, `columns[0]` wide and the body's whole height, always on screen, and is the only way to
  pick an entry or a demo. Such an entry's row in the tree, on every page, carries the open or shut
  mark instead of the dot; open, it heads its demos, keyed `demo:i`, one indent deeper and without
  their numbers, and the selected row is the demo. Beside the tree, the layout's gap between, the
  stage's bezel takes what is left; under it one row -- the row's badge when locked, the demo's
  title clipped to what is left, then play, replay, 1×, 2×, Try it and About (the entry's title,
  subtitle, badge and scrolling text, in a panel over the stage's right, `theatre.about` % of the
  bezel's width); then the caption, both as wide as the bezel. Picking an entry closes About. No
  keys strip and no demos column. `art/wiki/layout.json` `theatre` holds `about` (38) and
  `stage_min` (240 units, the stage's least height, which the load-time check refuses below); in the
  DLL `tagpu_wikilay.c` builds it (`WIKIPAGE.about`, every op of the panel `HOPF_TOP` and built
  last, so the hit map holds them first), and `tagpu_wikilay_check` builds every game entry's
  theatre with About open and scrolled to its limit, the tree at its limit, Try it held, and locked
  with either label of Try it, the widest row there is, which it refuses wider than the bezel.
- **Columns** take fixed shares of the window and scale with it; long names wrap.
- **A mod that turns the feature off**: a red circle with "Turned off in this mod" on the entry's
  page, and the same mark on its row in the tree. Its demos still play.
- **A demo stopped at a build the mod's sidebar cannot reach** shows the same badge on the page
  while it holds (`wiki.js` `off = locked(entry()) || v.locked`; in the DLL `WIKIPAGE.sim_locked`,
  set from the view's `locked`). The tree's mark stays the data's alone. `wikilaycheck.py` holds
  it to the mockup (`1080-tazero-buildshapes-locked`).

### The art

**The window is drawn from one kit, `art/wiki/kit/`, chosen 2026-10-25** from three looks painted
in the replay HUD's style (`research/notes/hud-art.md`): **slim**'s window, panels, bezel, buttons,
keycaps, badge, close and wiki buttons (thin worn rims round dark screen faces), with **plate**'s
two row parts — a framed steel row, and for the selected row its lit, raised twin. Each part is a
nine-slice drawn by the replay HUD's rules; their specs are `tools/hudart/specs/parts_wiki_slim.py`
and, for the rows, `parts_wiki_plate.py`. Every text role takes a style of `art/hud/layout.json`
in the replay HUD's faces (`art/hud/fonts/`); `art/wiki/layout.json` `roles` names each role's
style, and its other numbers place what the kit leaves room for (`geom`), the columns, rows,
strips, controls and panels. The parts as cut, about 10 px a unit, are filed in
`art/wiki-full/kit/`; `tools/hudart/fit.py --set wiki` fits them into `art/wiki/kit/` at what the
game draws at most: 3 device pixels a unit for the window's parts (a 2160-row screen) and 4.5 for
the button's (the top bar at 4K and a 150 % HUD), 0.59 MB of parts against 2.75 as cut.

### The stage

A whitebox of the game's own view, so a demo reads as what the player will see:

- the map as a flat grid of TA's footprint cells (16 world units), seen from above; metal as
  darker cells shaded by value, a geothermal vent as a marked circle, grey fog and black
  unexplored ground as overlays;
- units and buildings as grey boxes at their footprint size with a team-coloured edge and their
  unit name (`ARMCK`, `ARMMEX`); the selected ones in the game's selection box;
- the cursor, the green or red placement ghost, queued build squares, order lines, and
  construction as a fill;
- a placement gesture's sites as TA's build square in the site's colour (green placed, red refused,
  yellow takes a queued order off) over a translucent ghost of the building, as the game's Vulkan
  path draws a ghost at each site, with the site's place among the orders the release adds small in
  its corner (the game draws no number; the mockup does, so the queue order can be read);
- the running mod's left sidebar beside the map, its minimap and the page the engine would show
  ([below](#the-left-sidebar-on-the-stage));
- the nano spray, when the units run their scripts: each particle a dot of 2 × 2 game pixels in
  the retail palette's green ramp (`0xA1..0xA7`), above the units, only where its fog cell is
  clear ([below](#the-units-scripts)).

**How it is drawn.** `tools/wiki/mockup/stage.js` draws one view of the simulation into a 2D canvas; it
runs in the page, where `wiki.js` calls it, and under node. The DLL's `tagpu_wikistage.c` builds the
same picture as the replay HUD's ops, and `tools/wiki/stagecheck.mjs` pairs the two call for op on
every demo, so a change to the stage is made in `stage.js` first. Everything it draws has an op to
be:

- rectangles, a rectangle's stroke, straight strokes (dashed by the canvas's dash rule), circles and
  their strokes;
- text in one face of the replay HUD, the `toast` style's Oswald 700 with no letter-spacing, each
  line centred on its point. A name longer than 1.5 times its box shrinks until it fits, as the HUD
  fits its text;
- the cursor: the game's own, a frame of the player's `anims\cursors.GAF` (below). Where those
  frames did not resolve, one of three kit icons (`cursor_arrow`, `cursor_move`, `cursor_build`)
  instead, drawn at screen size centred on the pointer. `tools/wiki/cursors.sh` rasterises the
  icons once, in Chromium, from `stage.js`'s own `cursorShape`, so the mockup and the game draw the
  same pixels.

**The cursor is the game's.** Each of the view's three shapes shows the cursor the game shows in
that situation, measured in the game (2026-10-27, the installed index `main+0x2CBE` read back on
Show Down at 1024x768, Interface Type 1): nothing of the player's mobile selected, `cursornormal`
(index 19); a mobile unit selected, `cursormove` (14), animating; a building armed from the build
menu, `cursornormal` again, at every point of the map. The build cursor `0x4197D0` installs no
cursor: in mode `0x0E` over the map `0x499200` calls it in place of the picker, so the cursor stays
the one the click on the menu installed. Quick Build's ghost changes the packet alone
(`tagpu_resource.c`), so over a deposit the cursor is the selection's: `cursormove`, MEASURED
2026-10-28 with an ARMCK selected over a deposit and over a vent, index 14 at Interface Type 0 on
retail and at type 1 in Twilight. The sims' shape follows: the build-menu mode, else a mobile unit of the player's selected,
else none (`cursor_shape` in both); Quick Build's ghost no longer makes it a build cursor.

- **The art** is the 3D asset load's (`tagpu_wikiasset.c` `cursors_load`): `<anims>\cursors.GAF`
  by the engine's path rule (`0x429700("cursors")`, language variant first), `cursornormal`,
  `cursormove` and `cursorreclamate` found as `0x4B8D40` finds a name and copied in the engine's form into the arena,
  which is immutable once published and never freed; WIKI3D `cursor[WIKI_CURSOR_N]` by shape, and a `cursors`
  element in the report (GAF, source, each sequence's frames). A mod that renames `anims` is
  followed. The render thread decodes the frames through the presented palette, as the sharp layer
  resolves the player's cursor, into a sprite sheet of 32 cells of 64x64 RGBA (`tagpu_wikistate.c`
  `sprites_bind`), again when that palette moves; each frame is bounded by the cell and the count
  by the sheet, and a shape whose frames do not fit or did not resolve keeps its kit icon. The HUD
  pass holds the sheet as one more texture (`HUD_TEX_SPRITE`, `tagpu_vk_hud.c`), sent whole when
  its generation moves, its sprites hidden in a frame that names a generation the device does not
  hold.
- **The size and place** are the player's cursor's (`tagpu_gui_surf.c` `sharp_cursor`): one device
  pixel an art pixel times `cursorscale=` of `tagpu_gui.on` (1 by default; `tagpu_gui_cursor_scale`),
  whatever the screen, the map's scale or the HUD scale, the frame's signed hotspot subtracted from
  the pointer's device pixel: `w = (int)(w_art * k + 0.5)`, `x0 = x - (int)(hx * k)`. The op is
  `HOP_PART` with `HOPF_SPRITE`; `stage.js` draws the same cell with `drawImage`'s nine arguments,
  unsmoothed.
- **The animation** is the engine's (`tagpu_wikistage_cursor_frame`, `stage.js` `cursorFrame`):
  `SetUICursor 0x4AB400` starts a sequence at frame 0 when it installs one, and the UI's update
  `0x4AB5D0` counts each frame's ticks down on a 30 Hz clock (`0x4B6340`), looping when the
  sequence's byte `+2` says so, else drawing nothing past the end. The engine installs a cursor
  only when its index differs from the installed one (`0x499254`, `0x4992A9` compare `main+0x2CBE`
  first, DISASSEMBLED), so arming a building over the arrow, both `cursornormal`, runs the arrow's
  animation on; both sims restart it only when the shape's sequence changes. The stage counts the
  simulation's ticks since the sequence began (`cursor_since` in both sims and their views): a
  scripted input's change begins on its own tick, and a change the player makes in Try it, between
  two ticks, on the tick the sim stands at, the one the next view shows. So at 2x the move cursor
  pulses twice as fast, with the demo. In the game the cursor runs on that wall clock
  (`0x4B6340` is GetTickCount × the 30 Hz rate / 1000), so it keeps pulsing while the game is paused
  and ignores the game speed; the stage's runs on simulation ticks, so it stands still while a demo
  is paused or has ended.

`stagecheck.mjs` draws every frame twice, with the kit's icons and with stand-ins carrying
`cursors.gaf`'s own sizes, hotspots and ticks and a third, negative-hotspot sequence that does not
loop, each size at its own `cursorscale` (1, 1.5, 2); every frame whose tick / 30 is odd leaves the
cursor out, as Try it does off the stage, and each frame's `WIKISTAGEOPS.cursor` must name a cursor
op exactly when `stage.js` drew one. `assetcheck.py` holds the `cursors` element
to its Python reference and to `gfx.py --resolve-json`. `gfx.py` writes the mockup's copy,
`gfx/cursors.json` and the sheet `gfx/cursors.rgba`, gitignored with the rest of `gfx/`, and the
mockup draws them in either look.

The map is fitted into the stage with a pad of 6 units (`stage.js` `fit`, `tagpu_wikistage_fit`):
the one function the game's render thread draws with and its game thread will turn a click into a
world point with.

The mockup's `gfx=game` draws the same stage in 3D, as the game does: a render of the map at zoom 1
in the game's own shaders, from the local install, composited into the map's rect between the
stage's op ranges (*In game: what each element is drawn with*, below), each edge of that rect
snapped to the device pixel as the game's composite is. The layout and the simulation do not change
for it. `?layers=terrain,features,units` draws only the named layers (`stage3dcheck.py` renders the
features alone to class the game's pixels).

### The units and their figures

**Stock TA, ARM side**: ARMCK (construction kbot), ARMACK (advanced construction kbot), ARMMEX,
ARMMOHO, ARMGEO, and ARMPW as a unit that cannot build. In the stock build lists ARMCK builds
ARMMEX and ARMGEO, and ARMACK builds ARMMOHO but neither of the others (`sidedata.tdf`
`[CANBUILD]`; MEASURED 2026-10-25 from the retail archives).

| Unit | Footprint | Extracts / makes | BuildTime | WorkerTime | BuildDistance | MaxVelocity |
|---|---|---|---|---|---|---|
| ARMCK | 2 × 2 | | 5597 | 80 | 40 | 0.8 |
| ARMACK | 2 × 2 | | 13432 | 160 | 60 | 0.6 |
| ARMMEX | 3 × 3 | ExtractsMetal 0.001 | 1800 | | | |
| ARMMOHO | 5 × 5 | ExtractsMetal 0.003 | 35750 | | | |
| ARMGEO | 4 × 4 | EnergyMake 250 | 13078 | | | |
| ARMPW | 2 × 2 | | 1452 | | | 1.8 |

"The strongest option" compares the definitions' own figures, ExtractsMetal for an extractor and
EnergyMake for a geothermal plant, strictly greater winning and a tie going to definition order
(`tagpu_resource.c` `strength`, `quick_choice`). What a finished extractor then makes is
ExtractsMetal × Σ over its footprint cells of (the cell's metal + 1) (`0x437840`, DISASSEMBLED
2026-10-25); the wiki does not show income.
A geothermal plant needs one of its footprint cells (yard `G`) on a feature with `geothermal=1`,
a 1 × 1 vent (the site test `0x47D2E0`). Their footprints, extraction, geothermal
output, build times, worker times, speeds, build distances and build lists are read once from the
stock unit files and written into `quickbuild.json` as plain numbers, with the unit they came
from. No game file is copied. These authored types and figures are what a demo plays on the
fixture, with no sidebar, or under a mod whose layout is refused. On the running mod's own layout
each unit is its cast's type in the player's side instead, with that mod's figures
([below](#the-per-mod-tutorials)).

### The sidebar and the per-mod tutorials: the owner's decisions

Decisions 1 to 12 (2026-10-27) made [the left sidebar on the stage](#the-left-sidebar-on-the-stage);
13 to 26 (2026-10-27 and 28) made [the per-mod tutorials](#the-per-mod-tutorials). Both are built
as stated except where a line says otherwise.

1. **The sidebar is inside the stage, at the map's scale**: a slice of the game's screen, the
   running mod's left sidebar then the map, one game pixel each. A demo that shows it gets a wider
   stage; the map's framing is unchanged.
2. **The wiki's own build column is retired**; the mod's sidebar is the only build menu. It is a
   per-demo flag, on when the scene gives the player a constructor, and Try it shows it whenever
   the player has one on the stage. *As built*: a **mobile** builder (MaxVelocity > 0,
   WorkerTime > 0).
3. **A click on a build button shows the game's pressed frame**, held about half a second in a
   demo, and pressed while the button is down in Try it.
4. **A demo names the unit, never a position**: its build is resolved against the mod's pages for
   the selected builder, through PREV/NEXT when needed; a builder that cannot build it shows the
   "Turned off in this mod" state.
5. **One picture rule for every mod, never a list of mod names**: the page's GAF frame, else the
   unit's download picture, else `unitpics\<UNIT>.PCX`, else a labelled button, checked against
   each compatibility setup's own sidebar in game (all six match, *The checks* below).
6. **The minimap comes with it**: the demo's map, the unit dots, the camera box; live in Try it,
   never clickable.
7. **In Try it the build buttons, PREV/NEXT, ORDERS/BUILD and STOP work**; every other order button
   is greyed until an entry needs it.
8. **HUD scale is ignored**: the stage keeps TA's native proportions.
9. **The stage maps are 40 × 30 cells, and with the sidebar a map grows to the column** (the owner,
   2026-10-29: "extend map to fit the sidebar of the mod always"): downward, by whole 32-unit tiles,
   until it is at least as tall as the column, so no band lies under it. Retail's 480-row column
   keeps 40 × 30; every compatibility setup's 768-row one makes it 40 × 48. The rule is
   `tagpu_wiki_map_rows` (`tagpu_wikisim.c` *THE MAP*).
10. **A scripted `build` with the sidebar plays out** as the cursor's trip to the button and back;
    every demo was re-timed once by hand, and the data's ticks are exactly what plays.
11. **Build buttons the entry does not define are greyed.**
12. **A demo whose build has no equivalent in the mod stops at that tick under the entry's badge**,
    and only when the mod truly has none (decision 13).
13. **Each mod gets a tutorial that works in it**, built from the mod's own equivalents of the units
    the entry uses, wherever the feature is on.
14. **Equivalents come from a general rule over each unit's own data**: no list of mod names, no
    override files; the in-game check shows what the rule picked per mod. *As amended by 20.*
15. **The mod's own figures**: footprint, extraction, build time, speed and build distance from the
    mod's unit files.
16. **Text names roles** (`{builder}`, `{mex}`), filled with the unit's in-game display name in the
    running mod, never its internal name.
17. **The tutorial uses the player's own side in the current game**; the mockup has a side
    selector.
18. **The wiki follows the player's Interface Type** (`main+0x37EFA`) in demos and in Try it: demos
    name actions (select, order, cancel), mapped to the player's buttons, and captions name the
    button the player uses; the mockup has an interface selector.
19. **Keys follow the player's key bindings where they can be rebound**; game speed is not followed
    (the wiki keeps its own 1× and 2×). *Closed by 21.*
20. **The rule ranks by tech level, then the mod's own menu order** (amending 14's alphabetical
    tie-break, which picked wrong units in the stock game itself), and "of the demo's movement
    class" is dropped: no unit field tells movement class across mods.
21. **Decision 19 is closed: nothing is rebindable.** TA's keys are a table in the executable
    (`0x495EB7..0x495ECD`), `impure.cfg` has no binding, and the mods' key settings are TADR's,
    whose code never runs beside Impure. Key names live in one table on each side (`KEYCAP` in
    `wiki.js`, `tagpu_wikidata_key_name`), so a rebinding feature would change one place.
22. **In a replay the tutorial follows the controlled player's side**, the one the engine's own
    sidebar follows.
23. **Quick Build picks from the build menu the player sees**, not the engine's AI build list
    (CANBUILD), as its own simulation landing: it is on `main` (`b01f816f..240ed6be`) and merged
    here, so Quick Build and the casting read the same menu (a live check had shown Twilight's
    Quick Build offering the AI's extractor).
24. **A demo of a feature the mod turns off plays under the badge, and its claims are not checked
    there**: a named rule over the entry's own turned-off list, never a list of mods in the check.
25. **A scene that a mod makes false is redesigned, not narrowed**: Build Lines' ring around a
    queued build was reworked so every claim holds for every builder.
26. **One demo length for every mod**: the geothermal demo's tail is 465 ticks, set by the slowest
    plant (Twilight's CORE), and the stock game holds the finished plant longer.

**Settled from the engine, not asked**: the page shown follows the engine's router (nothing
selected: MAIN2; exactly one unit, a builder: its pages; anything else: GEN); a build arms when
its button is released inside it; a constructor's queued build carries no `+N`; MAIN2's KILLS,
LOSSES and TOTALUNITS labels have no writer; the side's art is the controlled player's side's.

## The mockup's controls

A strip above the stage, outside the game frame:

| Control | Values | URL switch |
|---|---|---|
| Resolution | 1920×1080, 2560×1440, 3840×2160, 3440×1440, 1280×1024, 1024×768, fit to the browser | `res=3840x2160` / `res=fit` |
| Window size | share of the screen, default 90 % | `size=90` |
| Mode | single player (pauses) or multiplayer (keeps running) | `mode=sp` / `mode=mp` |
| Detected mod | Stock, Total Mayhem, ProTA, Twilight, Escalation, TA Zero, unknown | `mod=escalation` |
| Side | the side the tutorial plays, among the sidebar layout's sides; with the mod's own pack as the layout the demo plays that side's casting | `side=CORE` (by name, without case; the layout's first side when it names none) |
| Interface | the Interface Type: right-click (1, the default) or left-click (0) | `iface=1` / `iface=0` |
| Open, entry, demo | the wiki open on an entry and a demo | `open&entry=quickbuild&demo=3` |
| Try it | Try it yourself on that demo's scene | `try` |
| Theatre | the theatre layout, which every entry with `"frame": "game"` takes (Watching; [the replay plan](ingame-wiki-replay-plan.md), decision 6), forced on whichever entry is open: the tree with the entry's demos under it beside the stage, under the stage one row of the demo's title, the controls and About, then the caption. A page entry forced so keeps its own stage | `theatre` |
| About | the theatre's About panel (the entry's title, subtitle, badge and text, over the stage's right `theatre.about` %) | `about` |
| Rewind button | shown (a live recorded skirmish) or absent | `rewind=1` / `rewind=0` |
| Skin | the kit, or the flat whitebox | `skin=kit` / `skin=whitebox` |
| Sidebar | the detected mod's pack (the fixture where it has none), the fixture, the 768-row fixture, or none | `sidebar=mod` / `fixture` / `tall` / `off` |
| Graphics | the stage's whitebox, or the stage in 3D from `gfx/`, supersampled `ss` times (default 2) | `gfx=whitebox` / `gfx=game`, `ss=2` |

Behind the window: the replay HUD mockup's backdrop (`research/notes/assets/hud-art/backdrop.png`),
scaled to the resolution, under a whitebox of Impure's top bar: metal and energy on the left, and
the wiki, record/replay and gear buttons at the right.

## In game: what each element is drawn with

The stage is a whitebox of the game's view. In the game, each of its elements is drawn by the
asset and the Impure code below. On Vulkan, the engine's own 8-bpp frame never reaches the screen
(`tagpu_native.c`, the comment above the unit ownership test; `tagpu_vk.c`, above
`world_records`), so every element is Impure's redraw. The engine draws it only on GDI. The world
passes record in this order: terrain, features, units, effects, build ghosts, markers
(`tagpu_vk.c` `world_records`). The UI comes after them, and the cursor last. Every reference was
read in the source on 2026-10-25. The engine addresses are those the source and the notes cite;
they were not re-disassembled for this table.

| Stage element | Game asset | Impure code that draws it in game | `gfx=game` in the mockup |
|---|---|---|---|
| Ground | The map's TNT tiles: the tile set `*(main+0x14283)`, 32 × 32 8-bpp, and the tile map `*(main+0x1428B)`, one u16 per 32-pixel cell | `tagpu_terr.c` `ensure_atlas` (the R8 atlas, at most 256 tiles a row as the device allows, 34-texel pitch, `tagpu_terr.h`) and `tagpu_terr_gather`; `tagpu_vk_terr.c` `tagpu_vk_terr_record`. `tagpu_terrown.c` `terr_fill` suppresses the engine's blit `0x483FA0`. | The stage description's tiles (`art/wiki/stage/<entry>.<scene>.json`), in the same atlas form, through tagpu's terrain shader (`tascene-render.js` `classicTerrain`) |
| Metal deposit | A map **feature** with `metal=` and footprint 3 × 3: on lush maps `lushmetal1..3` (`metals.gaf`, `seqname` frame 0); on greenworld maps the rocks `RockMetal2`, `RockMetal1`, `RockMetal`, `RockMetal3` of `features\green\metal.tdf` (`metal=` 86, 127, 187, 223; `rocks.gaf`), which the stage draws. The metal a mex reads is the feature-grid byte `+7`, which `0x422040` writes from the definition; the sprite is only the picture. | The feature pass, which has no metal case: `tagpu_feat.c` `tagpu_feat_gather` → `draw_feature`; `tagpu_vk_feat.c` `tagpu_vk_feat_record`. `tagpu_featown.c` skips the engine leaf `0x46A610`. | The description's deposit feature, frame 0 of its sequence at its GAF hotspot, through tagpu's sprite shader (`classicSprites`) |
| Geothermal vent | A map feature with `geothermal=1`, footprint 1 × 1: on lush maps `lushvent01..03` (`lushvents.gaf`, `geovent0N`); on greenworld maps `GreenVent01..10` and `Geothermal` (`greenvents.gaf`), which the stage draws | The feature pass, as for metal | The description's vent feature, as for metal |
| Grey fog, unexplored ground | The engine's fog grid, built by `0x4843C0` from the line-of-sight counters and the mapped bits | No separate pass. Each world pass applies `tagpu_glsl.h`: `TAGPU_GLSL_FOG_TERRAIN` paints unexplored ground palette index 0 (black), `TAGPU_GLSL_FOG_GREY_RGB` turns a fogged pixel into its R+G+B mean, and `TAGPU_GLSL_FOG_DISCARD` hides units and effects outside sight. The grid is rebuilt by `tagpu_terrown.c` `terr_fogtick` and, zoomed out, by `tagpu_fogwide.c`. | The view's fog cells in the engine's grid form (`scene.js` `fogGrid`: one entry a 32-unit block, two corner masks), on terrain and features. Units and ghosts take none ([the 3D stage's plan](ingame-wiki-3d-stage-plan.html), section 7). When the ground falls back, the whitebox's fog overlays |
| Units and buildings | Each unit's 3DO, posed by its COB script. Faces are textured with GAF frames; a team-coloured face takes frame *k* = the player's logo colour. | The pose is copied by `tagpu_packet_pub.c` `fill_pieces` and composed by `tagpu_native.c` `posed_pose`. `tagpu_posebake.c` `tagpu_posebake_unit` bakes it, `tagpu_posedraw.c` `tagpu_posedraw_unit` hands it over, and `tagpu_vk_unit.c` `tagpu_vk_unit_record` draws it. Team colour: `tagpu_packet_pub.c` `player_logo` reads PlayerInfo `+0x96`; `tagpu_render3do.c` `face_texframe` takes that frame of a team-coloured face's sequence. | The 3DO as the engine holds it (in each node with a selection primitive, that face swapped to 0 and skipped, the rest sorted by mean Y), posed by its script as the game's stage poses it (`pose.js`), or at rest with what Create() hides left out for a unit no script poses and every ghost, its faces bound by the engine's rules with the owner's logo frame, back faces culled as the game's body pipeline culls them, through tagpu's unit shader (`classicUnits`). A mobile unit faces the way the simulation says; a structure faces TA's default heading `0x8000`. The Classic shadows first: a mobile unit's silhouette, a structure's slant |
| Selection | The engine's box `0x46A530`, in GUI colour `0x0A` | `tagpu_native.c` `selbox_emit` → `tagpu_mark.c` `tagpu_mark_emit_selbox` → `tagpu_vk_mark.c` `tagpu_vk_mark_record`. `tagpu_markown.c` `mark_selbox` redirects the engine's box. | The whitebox brackets, over the image (R2) |
| Placement ghost | The armed building's 3DO, `build_unit_id` at `main+0x2CC4`, at rest, heading `0x8000`, alpha 0.40 | `tagpu_native.c` `ghost_record` → `ghost_one` (alpha set in `ghost_armed`) → `tagpu_vk_unit.c` `tagpu_vk_unit_record_ghosts`. The square under it is the next row's. | The building's model, untinted, alpha 0.40, depth writes off, after every unit; its green or red square over the image |
| The build square, and a gesture's sites | Outlines in the GUI colour table at `main+0xDCB`. `0x0A` is green, `0x04` red (refused), `0x0E` yellow (takes a queued order off). These are table indices, not palette indices: stock reads them as palette `0xE9`, `0xD5` and `0xC2` (`terrain-depth.md`, the live read on Two Continents). | `tagpu_mark.c` `gather_cursor` (the single square, coloured by `region_flags` bit 6) and `gather_place` (one square per site), both through `square_emit`. The site colours are `tagpu_place.h` `PLACE_OK`, `PLACE_BLOCKED` and `PLACE_TOGGLE`, assigned by `tagpu_place.c` `classify`. `ghost_record` adds a ghost at each site. | A ghost at each site, whatever its colour, as in the game; the squares and the order numbers over the image |
| Queued build squares | The engine's queued-build outline `0x438C00`, drawn while Shift is held | `tagpu_order.c` `draw_build`, a port with the engine's ten-tick sweep, gathered into the marker pass. `ghost_record` adds a translucent 3DO on each queued site not yet started. | A ghost on each queued site not yet started; the whitebox's dashed squares, in the owner's colour, over the image |
| Order lines | TA draws no lines. It draws marching `pathicon` route dots, a waypoint sprite, target circles and range circles. | `tagpu_order.c` `draw_dots`, `draw_sprite` (the engine's own frames, one texel a screen pixel, out of `tagpu_order_art`'s atlas), `draw_circle`, `draw_ranges` | The whitebox's dashed lines, over the image |
| Construction progress | The unit's build fraction: unit `+0x104`, the fraction remaining, staged as the engine's nano frame (`0x458D30` / `0x458DD0`) | `tagpu_render3do.c` `tagpu_r3d_nano_state` stages it; the unit shader in `tagpu_native.c` applies it, and the wire is `tagpu_posedraw.c` `pd_record`. A unit being reclaimed is not a nanoframe: the engine's reclaim lowers its hit points and leaves `+0x104` alone (`exe-reverse-engineering.md`, *A reclaimed unit is never a nanoframe*). | `tagpu_r3d_nano_state` ported line for line (`scene.js` `nanoState`) into the same shader, then the wire, every face's outline, after every body. A unit being reclaimed is drawn finished, as the game draws it |
| Nano spray | The engine's nano particles (vtable `0x4FD5B8`, layer 6), palette `0xA1..0xA7`, each a `DrawBar` of 2 × 2 pixels (`0x473A00`; `exe-reverse-engineering.md`, *The nano particle*) | In the game `tagpu_packet_pub.c` gathers them (`PK_PART` kind 5) and `tagpu_sfx.c` / `tagpu_fx.c` draw each as a 2 × 2 quad. On the stage the wiki's own particles (`tagpu_wikisim.c`) are drawn by `tagpu_wikistage.c` as 2 × 2 game-pixel rects in the retail palette's RGB, over the image | The same rects (`stage.js`), over the image, in both looks |
| Cursor | `anims/cursors.gaf`, chosen by the engine's picker `0x43E490` into `main+0x2CBE` from `cursor_ary` (`exe-reverse-engineering.md`, the cursor table): `cursornormal`, `cursormove`, `cursorselect`, … | `tagpu_gui_surf.c` `tagpu_gui_cursor_frame` takes the frame from the packet; `sharp_cursor` draws it last in the UI's sharp layer. | The same frames from the player's `cursors.gaf` (`cursornormal` for the arrow and build placement, `cursormove` animating with a mobile unit selected, `cursorreclamate` with reclaim armed), at the same size and hotspot, over the image (R2); the kit's icons where they did not resolve |
| The left sidebar | The engine's own column: PANELSIDE, the minimap, the routed .GUI screen and its gadgets' GAF frames (the engine map's *The left sidebar*) | `tagpu_wikiside.c` composes the column the engine would show into `HUD_TEX_SIDE`, drawn by one `HOP_SIDE` op in the HUD pass (`tagpu_vk_hud.c`; [GPU status](gpu-status.html) §2.12c) | `side.js` `compose`, the same composer, from the mod's pack |
| Keys strip | None: the game has no such strip | Only the wiki draws one, under its own stage: `tagpu_wikilay.c` lays out the keycaps of the keys the demo's view holds, drawn by the replay HUD's stack (`tagpu_huddraw.c`, `tagpu_hudtext.c`, `tagpu_vk_hud.c`). | Unchanged |

**The three op ranges.** Everything `stage.js` draws belongs to one range ([the 3D stage's
plan](ingame-wiki-3d-stage-plan.html), section 3): **R0** under the image, the stage's
background; **R1** the whole whitebox stage; **R2** the overlays over the image: order lines,
queued squares, selection brackets, the sites' and the ghost's squares and the sites' order
numbers, the drag box, the cursor, the readouts, and the whitebox box and label of any unit, site
or ghost whose model did not resolve. A frame whose 3D image is complete draws R0, the image and
R2; any other frame draws R0 and R1, the whitebox, whole. In the mockup, complete means every
record of the frame was emitted and the GL context reported no error and was not lost; in the game,
that the wiki's world target and every pass the frame expects (the terrain, and the features when
the stage has any) prepared on that frame, decided once before the HUD's pass builds the wiki
(`tagpu_vk.c`, [GPU status](gpu-status.html) §2.12d). **The
ground falls back whole**: when any tile or feature of the description failed to resolve, the
image carries neither terrain nor features, and R1's ground and fog are drawn under it. **Units
fall back per type**: a type without a model keeps its whitebox box in R2. `stage.js` names each
call's range (`o.layer`), and `tools/wiki/stagecheck.mjs` pairs R0 and R2, over three stand-in
images (every model resolved, none, the ground fallen back), with R1's own C ops kept by the same
rule.

**The generator.** `tools/wiki/gfx.py` writes `tools/wiki/mockup/gfx/`, which is gitignored:
everything in it is derived from the game's files. Run it with the shared venv
(`.venv-undither/bin/python tools/wiki/gfx.py`); it takes `--gamedir`, else `TA3DO_GAMEDIR`,
else Steam's default library, and `--exe`, the executable whose directory names it reads. It
resolves by the engine's rules through `tools/wiki/tavfs.py` (loose files first, then the first
archive in the engine's mount order; an enumeration lists each path once, from its first source),
with `tools/ta3do`'s HPI, palette, GAF and 3DO readers and `tools/tascene`'s TNT and feature
readers:

- **The ground**: each source map's tile count and each referenced tile's FNV-1a hash compared
  with the description; each feature section found in the first `features\*.tdf` that holds it,
  with its GAF and sequence. Any miss and the entry's pack carries no ground.
- **The units**: `units\<UnitName>.FBI`; its `Objectname`, else the UnitName, names
  `objects3d\<name>.3DO`; `scripts\<UnitName>.COB` gives Create()'s hides, and is written beside
  the mesh as `units/<type>.cob` with its posed model's order and visible flags (the mesh's
  `script`; `posed_order`), for the units' scripts. Every piece's faces are written, Create()'s
  hides included, since a script can show what Create() hid: `units/<type>.pieces.bin` gives each
  vertex its piece (u16: the body's vertices, then the slant's, then the wire's) and the mesh's
  `pieces` table each piece's parent, cumulative rest offset in the file's axes, and whether
  Create() hides it or marks it dont-cache, both in the posed order (the walk's order for a type
  without a script). A face binds to the
  first GAF of the texture bank (`textures\*.GAF` without `logos.GAF`) that has its name, else to
  `logos.GAF`, as a team face when the entry has exactly 10 frames, else to flat colour `0xD1`.
  One mesh is written per owner the entry's scenes use, with the slant casters and the wire's
  edges.
- **The directory names** (`units`, `objects3d`, `scripts`, `textures`, `logos`, `anims`,
  `features`, `palettes`) are read out of the executable at their addresses, so a mod that renames
  one is followed; every open tries the `-english` variant of its folder first.
- **The output**: one tascene-format pack an entry, `gfx/<entry>/scene.json` and its binaries;
  `gfx/palette/` (PALETTE.PAL and the SHD table); `gfx/shaders/` (tagpu's GLSL, extracted from the
  repository's C sources); and `gfx/index.json` with the whole resolution report, which
  `--resolve-json` also writes to a file.
- **Colour**: palette colour throughout. No restorer runs: the stage is Classic.

**The renderer.** `tools/wiki/mockup/gfx.js` renders each frame into an offscreen WebGL2 target of
the map at zoom 1, 16 × `ss` pixels a cell, in the world passes' order: terrain, features (shadow
first), the units' Classic shadows, their bodies, the nanoframes' wire, then the ghost stage. Its
code is the tascene lab's parity lane, factored into `tools/tascene-render.js`, which
`tools/tascene-view.html` loads too; the lab's shots are md5-identical across the factoring.
`stage.js` draws the target into the map's rect, bilinear. Without `gfx/index.json`, `gfx=game`
stays on the whitebox and the controls strip says "game graphics: run tools/wiki/gfx.py".

**The units' poses.** The stage draws each unit in the pose its script sets
([below](#the-units-scripts)): a kbot's legs walk, a constructor opens and aims its nanolathe, an
extractor's arms turn. A unit that runs no script (none loaded, its type quarantined) and every
ghost draw the rest pose with what Create() hides left out. In the mockup `pose.js` composes the
host's posed model over the pack's piece table as `tagpu_wikiworld.c` `pose_compose` does, in
float32 step for step, and `gfx.js` culls the bodies' and the shadows' back faces as the game's
body pipeline does (`tagpu_vk_unit.c`), so a turned piece shows the face the game shows.

**The nano spray.** In the game it is the engine's particles (`PK_PART` kind 5, drawn by
`tagpu_fx.c`); on the stage it is the wiki's own particles, simulated as the
engine simulates them and drawn by the stage's ops, not by the 3D world passes: one 2 × 2
game-pixel dot each, at the pixel the engine's leaf `0x473A00` puts it on, in the op range over
the image, so above the units as the engine's layer 6 is. `stage.js` draws the same in both looks
([the COB plan](ingame-wiki-cob-plan.html), *The spray*).

## Try it yourself in the game

Try it yourself is `wiki.js`'s, on the game thread (`tagpu_wiki.c`, *Try it yourself*); the
specification is the mockup's handlers, and [the plan](ingame-wiki-plan.html), landing 5, says
where the plan's first version and the mockup differed.

- **The simulation** is `tagpu_wikisim_init` on the selected demo's scene (the drop-in's `create`, with no
  timeline, its units running their scripts as a demo's do): never done, the controls' play and replay acting on it as on a demo. Its button swaps the
  stage between Try it and the demo; picking an entry or a demo leaves Try it.
- **Input**, from the messages the window already takes while it is open, so the engine sees no
  more and no less than with the demo on the stage:
  - the pointer over the stage becomes `input({move})` through `tagpu_wikistage_fit` on the last
    drawn frame's canvas (its `stage` control) and unit, clamped to the map: the world point comes
    from the frame the player saw;
  - a left or right press on the stage gives a move there and then the button's down; a release
    anywhere gives its up;
  - Shift, Alt and Ctrl give a down and an up; Z and X with Alt down give a down every time, an
    auto-repeat included.
- **Nothing is left held.** What went down and not up is one ordered set; a close or a focus loss
  sends every member's up in that order; leaving Try it, a replay or a new selection empties it
  with the simulation it belonged to. A real press released off the window is let go at the first
  real move that carries its button up.
- **The build menu is the stage's sidebar.** Nothing in Try it gives `input({build})`: a press on
  the column is a press like any other, and the simulation's sidebar rules arm the building, page,
  switch tabs or stop ([below](#the-left-sidebar-on-the-stage)). The pointer is clamped to the
  stage's content rect, the column with the map, rather than to the map alone.
- **The cursor**: exactly one on screen. In Try it the stage draws the simulation's cursor only
  while the player's pointer is over its canvas (`tagpu_wikistage_build`'s `cursor`, `stage.js`'s
  `o.cursor`), and the player's is hidden only in a frame whose stage cursor was drawn: the HUD pass
  reports whether the op the build named (`WIKISTAGEOPS.cursor`) was given instances that were not
  hidden for a sprite sheet the device does not hold yet (`tagpu_wikistate_drawn`), so a sequence
  that ended, a sheet waiting for staging or an instance cap that was full leaves the player's own.
  The pointer's place, the build and the pass are one frame's (`tagpu_wikistate_cursor`). The
  mockup does the same: the stage's cursor while the pointer is over the canvas, and `#stage.try`
  (`cursor: none`) only in a frame that drew it. A demo draws its scripted cursor wherever the
  pointer is.
- **The test**: `wiki_regression.py <instance> try --launch` gives `snap` and `line`'s inputs as
  device input on the stage, compares the paused simulation's state hash with the host fed the
  inputs the game logged (`simparity.mjs --try`), and checks the releases on Back to demo and on
  close. A demo's `build` is armed as a player arms it: PREV or NEXT the nearer way round, then
  the building's button, each a release inside. It then pages, switches tabs and presses STOP on
  the sidebar, and reads every step back from the host fed the logged inputs
  (`sideview.mjs --dump`). `wikilaycheck.py` holds Try it's page to the mockup's (three Try it
  cases).

## The 3D stage under the mods

**What each supported setup shows** (MEASURED on the reference setup, Wine, each setup of
`tools/compat/setups.json` built as the compatibility suite builds it, on a private Xvfb with the
RTX presenting, ss 2; `tools/wiki_regression.py all mods --shots DIR`, one setup at a time under the
run lock, about a minute each; the units 2026-10-27, the ground 2026-10-28). Each run: a skirmish on
Two Continents, the wiki opened, its asset report `tagpu_wiki3d.json` read, Quick Build demo 3 at
tick 180, Quick Build demo 10 (*Metal maps*, the `metal` scene) at tick 100 and Build Lines demo 2
at tick 100 captured through `tagpu_wiki.shot` with the whole display grabbed beside each, a whole
300-frame line of each stage, and the display polled for any window that is not the game's own, an
`ErrorLog.txt` and the process at every step. The stage resolves through the engine's own
mount list in the engine's order (the plan's section 5), so the archive named is the one the
running game reads that file from.

| Setup | First archive; units folder | Ground: the TNTs; the features' TDFs and frames | Units: FBI and COB; 3DO; textures | Fell back | Error boxes | Pass |
|---|---|---|---|---|---|---|
| retail | `rev31.gp3`; `units` | `totala2.hpi` (Evad River Confluence, Over Crude Water); TDFs `totala1.hpi`, frames `btdata.ccx` | `rev31.gp3`; `totala1.hpi`; `rev31.gp3` | nothing | none | yes |
| Escalation (`escalation`) | `taesc.gp3`; `unitsE` | the same TNTs; TDFs `taesc.gp3`, frames `btdata.ccx`, the deposits' TDF and frames `taesc.gp3` | `taesc.gp3` for all nine; `taesc.gp3` for all nine (every shape its own); `btdata.ccx`, the team faces `taesc.gp3`, one animated face of ARMGEO `txesc.ufo` | nothing | none | yes |
| Total Mayhem (`mayhem-11.3.0`) | `mayhem.gp3`; `units` | the same TNTs; TDFs `mayhem.gp3`, frames `btdata.ccx` | `mayhem.gp3`; `mayhem.gp3` but ARMLLT and ARMSOLAR, `totala1.hpi` (Mayhem ships their FBIs, not their models); `mayhem.gp3` | nothing | none | yes |
| ProTA (`prota-4.8`) | `prota.gp3`; `units` | the same TNTs; TDFs `prota.gp3`, frames `btdata.ccx`, the smudges' TDF and frames `prota.gp3` | `prota.gp3` for all nine, file and model alike; `prota.gp3` | nothing | none | yes |
| TA Zero (`tazero-alpha5`) | `taz31.gp3`; `ZUnits` | the same TNTs; TDFs `taz31.gp3` and `totala1.hpi`, frames `btdata.ccx` | none: `ZUnits\` holds none of the nine (its 270 FBIs are TA Zero's own sides) | all nine types are the whitebox's boxes; the ground is 3D | none | yes |
| Twilight (`twilight-2.0b98`) | its own `rev31.gp3`; `units` | the same TNTs; TDFs `totala1.hpi`, frames `rev31.gp3`; the deposits' TDF and frames `ta_features_2013.ccx` | `rev31.gp3`; `totala1.hpi` but ARMLLT, `rev31.gp3` (the stock shape); `rev31.gp3` | nothing | none | yes |

- **Every setup drew all three stages' ground in 3D on 300 of 300 frames**, the image whole: the ground
  in 3D on the five setups whose units resolved, and under TA Zero the ground in 3D with every unit
  a box over it (R2), as the plan's section 3 says a type the running game does not have is drawn.
- **The units are the mod's own.** Every unit model a mod ships is the one drawn: Escalation's nine
  (every shape hash differs from stock's; its ARMMOHO is visibly larger, the plan's risk 9), Mayhem's
  seven, and ProTA's nine, four of them a different shape from stock's. Create()'s hides follow the
  mod's scripts: Escalation hides a `shield` piece on five types, Mayhem hides the turrets, sleeves and
  barrels of its armed extractors and geothermal (ARMMEX, ARMMOHO, ARMGEO).
- **Against retail's captures at the same tick**: Twilight's are identical, pixel for pixel (its
  models and textures are retail's). Escalation's differ in 13 203 and 435 of 983 040 pixels,
  ProTA's in 25 286 and 17 663, Mayhem's in 27 671 and 14 902, all over units, and under Mayhem
  also over the deposits' highlights: the same frame of the same `btdata.ccx`, drawn in another
  colour of the same ramp. The stage takes the engine's live palette table
  (`tagpu_pal_engine`), and `palettes\PALETTE.PAL` resolves to the same `totala1.hpi` entry in all
  six setups, so Mayhem's running game holds another table for that ramp [INFERRED: the table was
  not read].
- **The load**: 42 ms retail (31 archives, an arena of 249 124 bytes), 71 ms Escalation (38,
  295 825), 57 ms Mayhem (32, 369 453), 80 ms ProTA (31, 286 563), 107 ms TA Zero (33, 19 392),
  152 ms Twilight (27, 253 711). The render thread's stage, over a line of a stage already built:
  the producer 0.062 to 0.074 ms and the passes 0.013 to 0.037 ms a frame on average under every
  setup; the line that spans the change of entry averages up to 0.064 ms in the passes, one frame
  of it 2.9 to 4.2 ms (the new stage built).
- **Not measured**: Windows; a network game under a mod; any setup at another resolution. The
  figures are the stock game's whatever the mod (see *Gaps*), so under TA Zero the demos are
  whitebox units on the game's ground.

## The left sidebar on the stage

**The stage is a slice of the game's screen.** It shows the running mod's left sidebar, 128 game
pixels wide, then the map, at one game pixel a world unit each, whatever the HUD scale. The
column is:

- the minimap's 128 × 128 square: the demo's map, the units' dots in their owners' colours and
  the camera box, which is the picture's border because the stage shows the whole map. It is
  never clickable (the owner's decision 6).
- under it, the page the engine's router would show for the selection.

Its build buttons, PREV and NEXT, the ORDERS and BUILD tabs and STOP work as the game's do.
Every other order button is drawn greyed. The owner's decisions are 1 to 12
[above](#the-sidebar-and-the-per-mod-tutorials-the-owners-decisions). The engine facts are the engine map's [*The
left sidebar: its pages, its buttons and who takes a
press*](engine/ui.html#the-left-sidebar-its-pages-its-buttons-and-who-takes-a-press-disassembled-measured-2026-10-27).

### Which layout, and when a demo shows it

- **The layout is the running mod's**, read from its files by the engine's rules (*What the DLL
  reads*, below; in the mockup, the detected mod's pack). A mod's layout that is absent or
  refused is replaced by the fixture, `art/wiki/side/fixture.json` (*The data format*, below).
  With no layout at all there is no sidebar.
- **A demo shows the sidebar** when its `sidebar` says so. By default it shows it when the scene
  gives the player a mobile builder (owner 0, MaxVelocity > 0, WorkerTime > 0), which is every
  one of the 21 demos.
- **Try it yourself shows it** whenever the demo's scene gives the player one, whatever the demo
  said.
- **The sidebar is on or off for a simulation's whole life**, and the simulation keeps the layout
  it started with.
- **In the DLL a demo waits for the loader's answer** (`tagpu_wiki.c` `layout_now`). It starts on
  the mod's layout once the asset loader has published it (`WIKISIDE_READY`), and on the
  fixture once the loader has refused it or could not start. Until then the stage says
  "loading…" and no demo starts, so none ever runs on a layout that arrives later. The parity
  check and the capture trigger wait for the same answer.
- **A simulation's refusal** (a layout, the context, the entry's binding to the casting, a scene
  structure the casting's footprint no longer fits, the resolved script's data rule, memory) is
  shown on the stage in its own words, up to 127 bytes (`TAGPU_WIKI_MSG`), as the mockup shows its
  `simErr`.
- **The demo plays the player's side and Interface Type.** At every packet fill, on the game
  thread in game, `tagpu_packet_pub.c` reads the controlled player's side, byte `+0x95` of the
  PlayerInfo of the record `main+0x1B63 + 0x14B·byte[main+0x2A42]` -- the record the engine's
  sidebar router reads (0x41AD1C..0x41AD66), the viewer's in a replay -- and `main+0x37EFA == 1`,
  and hands both to `tagpu_wiki_fill` by value. The wiki maps the side through the published
  block's `side_of_engine`: a mapped side plays on the mod's layout with that side's casting; an
  unmapped one, or none, plays the fixture with no casting. A fill given another pair restarts the
  open window's demo, so no demo plays past one fill on a stale side or interface.
- **The text is filled on the render thread, as it is read.** The caption is filled on the game
  thread with the running demo's words; the title, subtitle, paragraphs, demo titles and tree
  leaves are filled by `tagpu_wikilay.c` from the record's two values -- the layout side whose
  casting names the units, and the Interface Type -- over the wiki's data and the published
  casting. Both are immutable and never freed, and the fill is a pure function of them, so the
  render thread reads nothing the game thread writes, and the record carries two small values
  rather than a copy of every text in the window.

### The rules

`tagpu_wikisim.c` and the core's `tasim_*.c` hold them. Every rule below is the engine's, cited in
the code.

- **Where the cursor is.** Left of x = 0 is the column. Then comes the map, closed at its far
  edges. Below a map shorter than the column is the dead band. The map's rules read the cursor
  clamped onto the map, so a box dragged onto the column selects up to the map's edge.
- **The router.**
    - Nothing of the player's selected: the side's MAIN2.
    - Exactly one selected unit whose type has pages: its numbered page while its bit 22 is set,
      else its orders page.
    - Anything else, two builders of one type included: the side's GEN.

    Each unit carries bit 22 (`bp`) and its page. A unit of a type with pages starts at page 1
    with the bit set. The simulation routes after every input and every tick.

- **Gadget states**: −1 not drawn, 0 normal, 1 pressed or the current tab, 2 greyed.
    - The tabs follow bit 22.
    - Every order button but STOP is greyed (decision 7).
    - STOP is live while some selected unit of the player's has `canstop`.
    - A build button is live only when the entry defines its unit and the shown builder's build
      list holds it (decision 11).
- **A press on the column goes to the sidebar only inside the routed screen's rect**, as the
  engine's GUI takes a press only inside its window.
    - **Which button takes it.** Where buttons overlap, the last release-acting button in file
      order takes the press, and the first tab holding the point wins over every button. A greyed
      or hidden gadget takes nothing.
    - **When it acts.** A button acts on the release inside it, from either mouse button. A tab
      acts on its press.
    - **PREV and NEXT** step the shown unit's page, wrapping within 1..n, and set bit 22.
    - **ORDERS and BUILD** clear and set bit 22.
    - **A build button** arms its building, keeping the Shift-placement bit.
    - **STOP** disarms, keeps the Shift-placement bit, and empties every selected unit's orders.
- **A press off the screen and off the map** lands on the minimap, the column's rows outside the
  screen, or the band.
    - A right press there cancels an armed building and orders nothing.
    - An armed left press there places the building once, at the cursor clamped onto the map, and
      Shift keeps it armed. In the game the point is the view's edge; the stage shows the map where
      the game shows the view.
    - The band has no engine equivalent, and the same clamp is the nearest rule.
    - The minimap stays inert.
- **Off the map, the gesture's evaluation stands.** Its preview and its release are the shape the
  map last showed, as the build cursor `0x4197D0` runs only over the viewport.
- **The build trip.** A scripted demo with the sidebar plays `{ "build": T }` at tick t as the
  cursor's trip to T's button. The inputs are generated when tick t is fed, and they take the
  exact path a player's clicks take in Try it:
    - a glide to the pager, then the pager presses the nearer way round, a tie going to NEXT;
    - a glide to the button;
    - the button's press at t + 45 and its release at t + 60, which arms T;
    - a glide back, ending at t + 90.

    The trip takes `WIKI_TRIP` = 90 ticks whatever the page or the mod, so the armed mode and
    everything else in the world are the same in every mod at every tick; only the cursor and the
    sidebar differ. Row k of `WIKI_TRIP_ROWS` is the trip through k pager presses, k ≤ 3. The glide
    is exact in both languages: step i of n from a to b is
    `a + trunc((b − a) · i²(3n − 2i) / n³)`, each axis.

- **A build the layout cannot reach** stops the demo at that tick. The view's `locked` names the
  type, and the stage holds the frame under the entry's "Turned off in this mod" badge
  (decision 12). In TA Zero, whose sidebar has no page for the stock ARMCK, a demo stops at its
  first build: tick 0 or 20 in Build Lines, tick 20 in the three Quick Build demos that arm one.
- **Try it never sends `build`.** The player presses the sidebar. A simulation made with
  `create`, simcheck's rule cases among them, keeps `build` as an instant arm.
- **Two placement rules hold with the sidebar off as well**, deliberately and in both
  simulations: arming a building (`arm`) keeps the Shift-placement bit (`shift_placed`) and keeps
  the gesture when the type armed is the same one, as the engine's arm at `0x41AB89`/`0x41AB9C`
  leaves `main+0x2CC6` and `tagpu_place.c` ends a gesture only on another type; and the stage
  shows an evaluation only while the building it was made for is still armed (`placed`, as
  `tagpu_place.c`'s `current()`). So a demo without the sidebar is not the earlier simulation plus
  the view's `locked` field: these two rules change what it does too.

### How it is drawn

- **The content rect.** With the sidebar, the stage's content is x ∈ [−128, map width) and
  z ∈ [0, the taller of the map and the column), in world units, which is the map: the simulation
  grows the map to the column (decision 9). The page's fit of a press takes the map's rows from the
  same `tagpu_wiki_map_rows` as the simulation, with the drawn frame's column.
- **The fit.** `tagpu_wikistage_fit(w, h, side_h, …)` fits that rect with the pad of 6 units. It
  is the one function the render thread draws with and the game thread turns a click into a stage
  point with. Without the sidebar it is the map's fit to the bit.
- **Where the column's ops go.** They are a range of their own, `side` (`WIKISTAGE_IN_SIDE`;
  `stage.js` `o.layer('side')`). The range is drawn after R0 and under the image, and it never
  overlaps the map's rect.
- **The whitebox column** is ops:
    - a solid for the column, then the minimap's well;
    - the minimap's cells in the ground's shades and its fog;
    - a dot per unit and the camera box;
    - the routed screen's panel;
    - per drawn gadget, a solid, a ring and its label.

    A greyed button is one group at opacity 0.45 (`WIKI_MAXGRP`, one a gadget, which the HUD pass's
    group bound holds at compile time). A pressed button takes the pressed colour, with its label
    moved one game pixel right and down. The colours are `stage.js` `SIDE_WB`, mirrored in
    `tagpu_wikistage.c`.

- **The game look**, used when the view runs on the mod's own layout, is one `HOP_SIDE` op. It
  draws the column `tagpu_wikiside.c` composed into `HUD_TEX_SIDE`, sampled nearest, with a
  whitebox button over each gadget whose picture is a label. A view on the fixture draws the
  whitebox column, since the mod's pictures belong to the mod's gadgets.
- **The composer** (`side.js` `compose`, `tagpu_wikiside.c` line for line) works in palette
  indices, then through the mod's palette into RGBA. In order:
    - palette index 0 over the whole column, as the engine clears its sidebar;
    - PANELSIDE at (0, 0);
    - the minimap: its base picture under the fog, the dots (`radlogo` frame by owner, and
      `radlogohigh` over the unit under the cursor), then the box;
    - the routed screen's panel, then each drawn gadget's frame for its state. A greyed gadget is
      tinted as the engine tints it, and a held one-frame button draws no picture, as the engine
      draws none.
- **The minimap's extent is the stage map**, where the engine uses its scroll extent, which would
  cut the stage's bottom rows off. Each stage's base picture is generated as `0x466780` generates
  one, shrunk 2:1 through the mod's `PALETTE.ALP`.

### What the DLL reads

`tagpu_wikiside_load` (`tagpu_wikiasset.c`) runs on the asset loader's thread before the 3D load.
It reads every file by the engine's path rule, the language's folder first, with a 0-byte file
counting as missing:

- `<units>\*.FBI`: `UnitName`, `canstop`, the display name and the cast rule's fields (*The
  per-mod tutorials*, below), the first file listed winning for a UnitName (`0x488B10`);
- `<gamedata>\sidedata.TDF`: each side's `name`, `nameprefix`, `intgaf` and `commander`;
- `<download>\*.TDF`, read by position;
- each side's MAIN2 and GEN, and the pages and orders page of each type the side's casting
  names, read with that side's own prefix, with their download fill (every side with MAIN2 and
  GEN is a layout side; the sidebar is refused only when no side has them);
- the pictures by decision 5's rule:
    - for an order, tab or pager: `<anims>\<SCREEN>.GAF`, then commongui, then commongui's
      generic picture;
    - for a build button: the page's own picture by the engine's rule, then
      `<anims>\<UNIT>_gadget.GAF`, then `<unitpics>\<UNIT>.PCX`, else a labelled button;
- each layout side's PANELSIDE;
- `fx.GAF`'s dots;
- the palette, its `.ALP` and `.SHD`, and `guipal`.

Mayhem's and ProTA's build pictures come by that rule from their own `commongui.GAF`, under the
gadget's name (the engine's second lookup, after the screen's own GAF), not from `unitpics` PCX
files their DLLs draw; and TA Zero's pages are templates its `ZBuildMenu` `_h` files fill by the
stock download rule (the engine map's *The left sidebar*). MEASURED from the packs `gfx.py`
resolves.

A GAF is read only in the 64 KiB archive pages its lookups touch: Escalation's `fx.GAF` is 82 MB
(`TAGPU_HPI_READMAX` bounds a read's range, not the file).

- **The .GUI files are read by position.** `tagpu_guifile.c` is the engine's own grammar,
  sections in file order, because retail pages repeat section names, which `tagpu_tdf` would
  merge.
- **The result is one immutable block.** The layout passes `tagpu_wikilayout_check`, every frame
  rect lies inside the sheet, and one interlocked store publishes the block, which is never
  freed (`tagpu_wikiside_get`; [GPU status](gpu-status.html) §2.12c).
- **The log line** is `wikiside: loaded in N ms - S screens, T types, R rows, a H-row sheet`. The
  trigger `tagpu_wiki3d.dump` also writes the sidebar's report, `tagpu_wikiside.json`.

**Where it departs from the engine**, as `gfx.py` does (the two are compared with each other, not
with the engine):

- **A build button with only commongui's generic picture** skips that picture and keeps the
  .GUI's rect, where the engine would shrink a 64 × 64 slot to a 96 × 20 `BUTTONS0` frame.
- **A download entry whose `BUTTON + 4` is no gadget of its page** is skipped and reported. The
  engine has no bound there.
- **A type with more than 7 numbered pages** keeps none, and the router shows GEN for it.
- **The format strings** (`%s%d.GUI`, `%sDL`, `_gadget`, …) are the retail executable's. A mod
  that patched one would not be followed.

### The checks

The offline checks were MEASURED 2026-10-28 on this tree, the game's on 2026-10-27, before each
side had its own types.

- **`simparity.mjs`** plays every demo through the simulation's three builds at once with the
  fixture's sidebar, with `fixture-tall.json`'s 768-row column and with none, each in the eight
  contexts of *The simulation's contract* (below), with the units' scripts and without, then every
  game, replay, fork, column and sweep case and the rule cases, the refusal cases (the `sidebar`
  flag, the trip's data rule, every bound of the layout on both sides of it, the context, the
  binding and the scene's fit), the castings and layouts read back, the malformed-data cases and
  the trip's constants. MEASURED 2026-11-11: 5928 plays, 509 cases, 955 refusal cases, 27 castings
  and layouts and 21 malformed-data cases alike in the three builds, and all 11 408 recorded plays
  equal to the S2 record.
- **`stagecheck.mjs`** pairs the stage's ops with `stage.js`'s calls, the `side` range and the
  greyed buttons' groups included: 6550 frames, the fixture at three sizes, the tall fixture at
  1920 × 1080, no sidebar at three sizes, and, when a gfx pack holds the units' scripts, the
  fixture at the first size with them (the host reading the packs through `tests/wikicobfile.h`): 447 frames, the nano spray in 53 of them, 8325 particles.
  With a sidebar it draws the whitebox column, the game look's image with its minimap, and the
  image without it, over a stand-in image.
- **`sidecheck.mjs`** compares the two composers byte for byte (with
  `tagpu/ddraw/tests/wikisidetest.c`), every side of every pack at both Interface Types with its
  casting: 8 packs and 18 740 frames. Two packs are synthetic, generated from a fixed seed to take
  every branch of the composer. The other six are the compat setups' own packs, present locally.
- **`assetcheck.py --side`** compares the DLL's loader (`wikiassettest side`) with `gfx.py
  --side-only` per compat setup: the layout, every picture's source and frames, PANELSIDE, the
  dots, the minimap's tables and bases, the greyed tint and the sheet byte for byte, and per side
  its PANELSIDE, its types and its casting, the display names under `--language` and the 3D
  load's unit types. `fuzz-side` damages synthetic files. All six setups equal.
- **The composed column against the game.** `tools/wiki/sidedump.mjs` composes a pack's column
  for a named state as a PNG, and it equals the game's own sidebar pixel for pixel in all six
  setups, in every captured state but the cursor, the minimap's content and TA Zero's run-time
  states. The positional reader agrees with an emulation of the engine's parser on all 1581
  .GUI files of the six setups.
- **The game's demos** (`wiki_regression.py demos`, (d1)) play the 21 demos on the sidebar layout
  a demo would start on, every hash equal to `simparity.mjs --hash --layout` on the layout the
  check wrote (2026-10-27). `tagpu_wiki.check` now plays them for every side of that layout, with
  the side's casting on the mod's layout, at both Interface Types, and logs
  `<entry>/<demo>/<side>/<iface> <hash>`, which `simparity.mjs --hash --side S --iface I` prints,
  then `end`; the lane reads that output from a file, never a pipe, and refuses one without its
  `end` (`simparity_hash`: under the gate's load a pipe once gave the players lane 365 of its 3795
  records with exit 0). (d1) and (b2) compare every key, with `--pack` the side pack of the game's layout when it is the
  mod's, and fail on a context played on one side only, a different hash or a demo refused on one
  side only. (d4)'s mockup beside the game runs in the game look on the stock pack's sidebar.
- **Try it in the game** (`wiki_regression.py try`) arms each demo's builds through the stage's
  sidebar, as described [above](#try-it-yourself-in-the-game). In (t2c), with Try it paused, NEXT
  and PREV page the ARMCK, ORDERS shows the side's GEN and BUILD its page again, a click on the map
  places the building the demo left armed, the sidebar arms it again, and STOP disarms it and
  empties the orders. Input stands between two ticks, so the order STOP clears is the click's, by
  construction: the demo's own orders are worked off at a pace set by the tick wall time let Try
  it reach, which under the gate's load once left none. Every step is read back from the host fed
  the logged inputs, once its hash equals the game's (`sideview.mjs --dump`).
- **Every mod in the game** (`wiki_regression.py all mods`) plays one game a compatibility setup
  on a private 2560 × 1440 display:
    - **(b1)** the setup's own sidebar, cropped from the engine's frame below the minimap, against
      `sidedump.mjs` on the setup's pack, greyed as the engine's snapshot of the screen has it:
      with nothing selected, and with an ARMCK placed and selected where the pack gives it pages;
    - **(b2)** the layout every demo starts on is the mod's, `tagpu_wiki.layout.json` equal to the
      pack's, and all 21 hashes equal to `simparity.mjs --hash --layout` of that file;
    - **(b3)** Quick Build demo 1 held at tick 10: the presented frame's column, each client pixel
      mapped back to the texel its nearest sampling shows, against the composer on the pack for
      the same view (`sideview.mjs --play --compose`);
    - **(b4)** Build Lines demo 1 played: where the mod's sidebar cannot reach its first build it
      holds at that tick under the badge, and elsewhere it plays past it.

  (b1) and (b3) make one chain: the stage equals the composer on the pack and the wiki's state,
  and the composer on the pack and the engine's state equals the engine's own sidebar. MEASURED
  2026-10-27 under Wine: all six setups passed (retail, Escalation, Total Mayhem 11.3.0, ProTA
  4.8, TA Zero alpha 5, Twilight 2.0b98), 0 pixels differing in every comparison. (b4) held TA
  Zero's demo at its lock, tick 20, and played past it in the other five.

**The game's files for the checks.**

- `tagpu_wiki.check` writes the layout it plays on to `tagpu_wiki.layout.json`, in the layout
  schema, or `null` for none. It logs `wiki check: the sidebar layout is the mod's / the fixture
  / none ...; the units' scripts are on / off, their sounds on / off` and waits, as a demo does,
  for the loader's answer and the 3D load's. After a demo's hash it logs each quarantined type's
  note (`<TYPE>'s script is quarantined - <note>`) and a demo a wait stopped (`stopped: a wait ran
  past its max`); `wiki_regression.py` passes `--scripts` to `simparity.mjs --hash` -- which gives
  the simulation the units' scripts and their sounds together, as the game's one 3D load does -- when the
  log says both are on, and fails when the line does not say or says they differ.
- The state dump `tagpu_wiki.json` gains three fields: `side_h`, the running simulation's
  column rows, 0 without one; `layout_src`, one of `"mod"`, `"fixture"`, `"none"`, or `""`
  with no simulation; and `layout`, the layout itself, which `simparity.mjs --try` and
  `sideview.mjs --dump` replay. Its `ctx` carries `cob`, whether the simulation runs its units'
  scripts, which `simparity.mjs --try` then takes from the gfx packs and `sideview.mjs --scripts
  DIR` from a folder. `tools/wiki/sideview.mjs` plays the simulation to a dump's state and
  prints its view (`--dump`), or plays a demo to a tick and composes its column (`--play
  --compose`).
- Layout names are written as their UTF-8 bytes, as the loader counts them.

## The per-mod tutorials

**Every demo plays the player's side of the running mod, in the player's Interface Type.** An
entry names each of its units by a **cast** -- `builder`, `advbuilder`, `mex`, `moho`, `geo`,
`walker`, `tower`, `wall`, `solar` -- and a side's **casting** answers every cast with one of that
side's own types: its FBI figures, its G cells and its in-game display name. The text names units
and mouse buttons by tokens, filled with the casting's names and the player's buttons. The owner's
decisions are 13 to 26 [above](#the-sidebar-and-the-per-mod-tutorials-the-owners-decisions); the
engine facts are the engine map's *The wiki's per-mod tutorials* and *What each Interface Type does
with a press* ([engine map](exe-reverse-engineering.html)).

### The cast rule

It names no mod, lists no unit and reads no unit's `Side=`; `gfx.py` (`side_casting`) and
`tagpu_wikiasset.c` run it per layout side, the sides of sidedata that have MAIN2 and GEN, in the
engine's order.

- **The walk.** Breadth-first from the side's `commander` (sidedata's `[SIDEk]`, matched without
  case) through each type's **menu**: the units of its build buttons on its numbered pages as the
  sidebar reads them for that side (the page probe, else `<prefix>DL` with the download fill; the
  greyed pass; the 15- and 31-character name cuts and the role order of `0x41AA00`), in (page,
  gadget) order, hidden and greyed buttons left out, each unit once. The order in which units are
  first met ranks them by tech level (their depth from the commander) first and by the mod's own
  menu order second, which is total, so no tie is left to break.
- **The predicates**, over each FBI as the engine parses it (integers as `atoi`, figures as `strtod`
  of the first number, a missing key 0, `BMcode` included):
    - *mobile*: BMcode ≠ 0 and MaxVelocity > 0; *structure*: BMcode 0 and both footprint sides > 0;
    - *builder*: Builder bit 0 and WorkerTime > 0; *land*: no CanFly, and MinWaterDepth absent or
      ≤ 0;
    - *extractor*: a structure with ExtractsMetal > 0; *geothermal*: a structure, not an
      extractor, whose yard holds a G cell; *plain*: a land structure that is neither and not a
      builder.

| cast | the pick |
|---|---|
| builder | the first unit met, the commander excluded, that is a mobile land builder whose menu holds a land extractor |
| mex | the land extractor on the builder's menu with the greatest ExtractsMetal; equal, the earlier on the menu |
| geo | the land geothermal plant on the builder's menu with the greatest EnergyMake − EnergyUse; equal, the earlier |
| advbuilder | the first unit met, the builder excluded, that is a mobile land builder whose menu holds a land extractor stronger than the mex |
| moho | the strongest land extractor on the advbuilder's menu that is stronger than the mex |
| walker | the first mobile land non-builder on the menu of the first unit met whose menu holds the builder |
| tower | the first plain structure on the builder's menu with a Weapon1 |
| wall | the first plain structure on the builder's menu with no Weapon1 and TEDClass `FORT` (without case) |
| solar | the first plain structure on the builder's menu with EnergyMake − EnergyUse > 0 (a solar collector's energy is a negative EnergyUse: retail ARMSOLAR's is −20) |
| commander | the walk's root itself: the side's sidedata `commander`, when its FBI exists, it is mobile and its footprint is 1 to 16 cells a side. It is the tenth cast, after solar (`WIKI_CAST_COMMANDER` 9), so every earlier cast keeps its index and every casting's `builds` bits their meaning; no other cast can take it, since the others come off menus and the walk excludes its root |

- **Every cast's unit is distinct**: one unit in two casts would bind two of an entry's defs to one
  type, which the binder refuses for every demo of the entry. Tower, wall and solar are drawn from
  one list, the builder's plain structures, and each skips a unit an earlier cast took, in that
  order: a tower that makes energy is the tower, not the solar too. The other casts' tests already
  exclude one another, and a last pass in the casts' order unbinds a pick that still repeats an
  earlier cast's, with the reason, so the casts are distinct whatever the tests. No pick of the six
  setups changed (`assetcheck.py`'s synthetic install has the collision).
- **Every cast carries the economy's figures** as well as the world's: the FBI's BuildCostMetal,
  BuildCostEnergy, EnergyUse (signed), MetalMake, MetalStorage and EnergyStorage, each finite. Only
  a game reads them, so only a game holds them to the economy's bounds -- each at least 0 but
  EnergyUse, whose magnitude is below 10^7 -- and **leaves a cast outside them unbound**, stopping
  under the badge as for any unbound cast (`tagpu_wikidata_cast_economy`);
  a page entry plays the same cast whatever its economy, so a mod's builder, extractor or solar
  with such a figure still plays Quick Build and the other page entries (`simcheck.mjs` plays every
  page demo and Watching with every cast's economy outside the bounds; `simparity.mjs` plays
  that game in the three builds). And **its corpse**: the feature section
  its FBI's `corpse` names, found as the 3D loader finds a feature and read into the features
  table's record, or none when the FBI names none, the section is missing or the record breaks a
  feature's bounds. A game binds a cast's corpse as its type's wreck (*A game*, below).
- A cast the rule cannot fill, or whose type's footprint is not 1 to 16 cells a side
  (`WIKI_FP_MAX`, the width of a G row's mask), is **unbound**, and the loader's report says why.
- **What pins it: the stock identity.** On the stock game it gives ARM exactly the types and
  figures the entries author, cast for cast, name and build list included, and CORE their
  counterparts (`sidepacks.py` `stock_identity`, run on every stock pack).

**The picks** (MEASURED offline 2026-10-28, `gfx.py --side-only` over the six compatibility
setups; the C loader's are the same, `assetcheck.py --side`). No cast is unbound in any of the 13
sides, and no strength is tied anywhere. The commander, sidedata's own, is left out of the table.

| setup / side | builder | advbuilder | mex | moho | geo | walker | tower | wall | solar |
|---|---|---|---|---|---|---|---|---|---|
| stock ARM | ARMCK | ARMACK | ARMMEX | ARMMOHO | ARMGEO | ARMPW | ARMLLT | ARMDRAG | ARMSOLAR |
| stock CORE | CORCK | CORACK | CORMEX | CORMOHO | CORGEO | CORAK | CORLLT | CORDRAG | CORSOLAR |
| Mayhem, ProTA: ARM / CORE | as stock | | | | | | | | |
| Twilight ARM | ARMCK | ARMACK | ARMAMEX | ARMMOHO_TWILIGHT | ARMGEO | ARMFLEA (1 × 1) | ARMLLT | ARMDRAG | ARMSOLAR |
| Twilight CORE | CORCK | CORACK | COREXP | CORMEXP | CORGEO | CORAK | CORLLT | CORDRAG | CORSOLAR |
| Escalation ARM | ARMCK | ARMACK | ARMMEX | ARMMOHO | ARMGEO | ARMMARK | ARMLLT | ARMDRAG | ARMSOLAR |
| Escalation CORE | CORCK | CORACK | CORMEX | CORMOHO | CORGEO | CORVOYR | CORLLT | CORDRAG | CORSOLAR |
| TA Zero GOK | GoKT1ConHover (3 × 3) | GoKT2ConHover (4 × 4) | GoKT1Mex | GoKT2Mex | GoKT1Geo (5 × 5) | GoKT1ScoutHover (3 × 3) | GoKT1PDTurret | GoKT1PD | GoKT1PGen (3 × 3) |
| TA Zero ARM | ArmT1FEKbot | ArmT2ConTank (4 × 4) | ArmT1Mex | ArmT2Mex | ArmT1Geo (5 × 5) | ArmT1ReconHover | ArmT1PDTurret | ArmT1PD | ArmT1Solar |
| TA Zero CORE | CoreT1ConTank (3 × 3) | CoreT2ConTank (4 × 4) | CoreT1Mex | CoreT2Mex | CoreT1Geo (5 × 5) | CoreT1ScoutBike | CoreT1PDTurret | CoreT1PD | CoreT1PGen (3 × 3) |

A footprint in brackets differs from stock ARM's. The towers and walls are 2 × 2 everywhere, so
Build Lines' counts keep their premise. Picks that read oddly but break no demo: TA Zero ARM's
advbuilder is a tank (its T2 tank factory comes first on the commander's menu); Twilight's mex is
its stealth extractor, the strongest on the menu; Escalation's walkers are radar kbots; TA Zero's
walkers are scouts, its GOK builder a hover and its CORE builder a tank (neither side has a T1
kbot builder); TA Zero's geothermal plants make no EnergyMake (Quick Build is off there).

### Casts, tokens and actions in the data

- **Every unit of an entry names its cast** (`"cast": "builder"`), and no two units of one entry
  name the same one; both loaders refuse otherwise. The authored types and figures stay: they are
  stock ARM's, which the rule reproduces.
- **Tokens.** In an entry's title, subtitle and paragraphs, its demos' titles and every caption:
    - `{builder}` … `{solar}` (lower case only): the bound cast's display name (its type when the
      name is empty); with no casting or an unbound cast, the name of the entry's unit with that
      cast, else its key;
    - `{order}` / `{Order}`: `right-click` / `Right-click` at Interface Type 1, `left-click` /
      `Left-click` at any other value; `{select}` / `{Select}`: `click` / `Click`;
      `{cancel}` / `{Cancel}`: `right-click` / `Right-click`; key names are written as they are.

  A token is a `{` and everything to the next `}`. Both loaders refuse an entry with a `{` and no
  `}`, `{}`, a name that is neither a cast nor a button word, a capitalised cast or a cast no unit
  of the entry has, so a typo fails the build and never the player. The fill is presentation only:
  the simulation and its hash keep the raw text, so a hash depends on neither the language nor the
  side's names. One pure function fills, `text.js` `fillText` and `tagpu_wikitext_fill`, cut at a
  UTF-8 character as the stage's copy cuts.
- **The caption's bound.** A filled caption has 511 bytes and its terminator (`WIKI_CAPTION_MAX`,
  the stage record's and the page's field), and both loaders refuse an entry one of whose captions
  could fill past it with any casting at either type: its own bytes with a button token at its
  longer word and a cast token at the longer of 93 bytes, a casting name's bound, and the entry's
  own name for that cast (`text.js` `captionWorst`, `tagpu_wikidata.c` `caption_worst`). So no
  caption is ever cut; the longest bound today is 350 bytes. `textparity.mjs` fills every caption
  with every pack's casting and a casting of 93-byte names and checks each fits, and
  `tagpu_wikilay_check` builds the page with each casting it is given and with the worst ones
  (*Gaps* says what it checks of the caption's strip).
- **Actions.** A demo's press names what it does: `select` (the left button at both types),
  `order` (the right button at type 1, the left at type 0), `cancel` (the right button at both);
  `lmb` and `rmb` stay for presses that are one button at both types (a placement, a sidebar
  press). The simulation resolves the actions once, at creation, into its own copy of the script,
  and then holds it to **the data rule**: a press of a button already held, or a release of one
  that is up, refuses the demo with the input's tick. `simcheck.mjs` plays every demo at both
  types, so an authored overlap fails there and never reaches a player.

### The two interface types in the simulations

**The click window**, the same at both types (`tagpu_wikisim.c` `CLICK_TIME`, `CLICK_BOX`): a left release on the map is a click when its press is under 25 ticks
old and the release point under 32 world units from the press point on each axis; any other release
is a box. That is the engine's test at
`0x4993E9..0x499441`: the press is stamped with the clock `0x4B6340` (MEASURED at 30 units a second,
so 25 units are 25 ticks) and the world point's x and z words, and the release compares the last
point before it with the press's, so a wobble that comes back is a click. The 4 world units past
which the stage draws the box only decide the drawing. Try it counts the window in the stage's
ticks too, as every rule of the simulation is counted (it reads no clock), so at 2× it is half the
engine's 833 ms, and on a paused stage a hold never runs out.

Type 1 is the rows the stage played before. At type 0 (`tagpu_wikisim.c` `left_click`, `right_press0`), with nothing armed on the map:

- **a left click** -- the release of a press that went down on the map, inside the click window --
  is Quick Build's choice first, exactly as type 1's right click gives it (Impure's gate is on the
  left click at type 0, `tagpu_resource.c`); else over a unit of the player's, an unfinished
  building with a builder selected is assisted and any other unit selected; else the selected
  mobile units move, and with none nothing happens. The order lands **at the release**, where type
  1's right press orders at the press.
- **a right press** deselects every unit; with Ctrl it does nothing, since the engine's Ctrl +
  right press hands the mouse to a view mode (`0x41CC60`) and the stage has no camera to move.

Everything armed, every sidebar press, box drags and the minimap are the same at both types; an
armed right press disarms at both. The engine's type-0 rows were MEASURED in game on 2026-10-28 (the
engine map has the numbers): the move at the release, Quick Build on a deposit and a vent, the
assist on an unfinished building with cursor 6, the right press's deselect. [INFERRED]: an
unfinished building of the player's with no builder selected is selected.

### The bound entry: the casting's figures and G cells

- **With a casting the simulation plays its own copy of the entry** (`tagpu_wikisim.c`
  *THE BOUND ENTRY*): each def of a bound cast takes the casting's type, display name, footprint,
  BuildTime, WorkerTime, BuildDistance, MaxVelocity, ExtractsMetal, EnergyMake, `canstop` and G
  cells, and a build list by cast (def j is on it when def j's cast is on the cast's menu). A def
  of an unbound cast keeps the authored one. Indices do not move, so the scene and the inputs name
  the same defs, and the copy lives and dies with the simulation.
- **A context is refused** -- shown on the stage in its own words -- when the Interface Type is not
  0 or 1, the side is not one of the layout's, a unit has no cast, two units share one, two defs
  bind one type, or a scene structure's bound footprint leaves the placeable interior (cells 1 to
  w − 2) or overlaps one placed before it ("`<id>`'s `<type>` does not fit the scene"). No context
  of the six setups is refused.
- **Only G cells take a vent.** A geothermal plant needs a vent under one of its yard's G cells,
  and the vent it anchors to is the one under a G cell, as the engine's site test `0x47D2E0` and
  Impure's `geo_anchor` read it. Retail's plants are G throughout, so no stock hash moved; every
  other setup's plant has G only inside its yard (MEASURED in Mayhem in game: a vent under an outer
  cell refused, under a G cell placed).
- **Display names**: the FBI's `<language>name` when the key exists, else `name`, its first 31
  bytes (the engine's `def+0x00` is 0x20 bytes), converted from Windows-1252 to UTF-8 (a byte with
  no character there becomes `?`), the UnitName when that is empty; at most 93 bytes, 94 with the
  terminator (`WIKI_TITLE_MAX`). The language is the game's own, `0x51FB50` (a command-line
  argument that is no option, else the registry's value, else English), copied on the game thread
  (`gfx.py` takes `--language`, English by default). MEASURED in game with `language=french`: the
  engine's names are the French keys with their trailing blanks gone and their accents in
  Windows-1252.

### Locks, and the claims a turned-off feature does not check

- **A demo locks** -- holds its frame under the entry's "Turned off in this mod" badge -- at the
  first of: a scene unit of an unbound cast (tick 0), a `build` of an unbound cast (its tick), a
  build the layout cannot reach (its tick). The first lock wins, the tick finishes, and the lock
  holds with the sidebar off too. A Try it whose scene holds a unit of an unbound cast is locked
  at tick 0, input ignored, and Back to demo works. In the six setups no cast is unbound, so no
  demo locks for one.
- **An entry the mod turns off** (its own `lockedIn`: Quick Build in Escalation, TA Zero and an
  unidentified mod) plays under the badge, its demos to their end. `simcheck.mjs --pack` plays
  them and does **not** check their claims there, saying so ("locked: claims not checked") and
  naming the entries (decision 24): the badge already says the demo does not apply, and the rule
  reads the entry's own list, never a list of mods. TA Zero makes two of Quick Build's claims false
  (its cancel, and geothermal plants that make no energy).
- **A scene a mod makes false is redesigned** (decision 25). Build Lines' ring around a queued
  build brings its own builder into the map's top left and stands the far solar collector in the
  bottom right, 615 world units away, so every side's builder is still walking at the ring click
  (tick 336; TA Zero's builders start the far one at 349 and 357). Quick Build's helpers demo walks
  its walker toward the far corner and adds the two constructors to it with a Shift box round them
  alone (a plain box would take the walker alone, the army), so a walker of up to 2.8 world units a
  tick keeps walking at both types. The geothermal demo's tail is 465 ticks, set by Twilight
  CORE's plant (decision 26).

### The side, the Interface Type and the text in the game

The game thread reads the controlled player's side and `main+0x37EFA == 1` at every packet fill
and plays the demo on them; the render thread fills the page's text from the record's two values
(*Which layout, and when a demo shows it*, above, has the rule; [GPU status](gpu-status.html)
§2.12c the sites).

- **The side is the engine sidebar's**: PlayerInfo `+0x95` of the record `main+0x2A42` names. In a
  replay that is the viewer's record, 10, whose side byte was the recorded player's in both
  replays measured (decision 22). A side byte that maps to no layout side plays the fixture with no
  casting, so a wrong byte shows another side's tutorial and reads nothing outside the published
  block.
- **A change of side or Interface Type restarts the open window's demo** at the next fill, and the
  log says `wiki: the player's side is S and the interface type I`.
- **Why the text is filled on the render thread**: the title, subtitle, paragraphs, demo titles
  and tree leaves are read by the layout (`tagpu_wikilay_build`) on the render thread. Filling them
  there is a pure function of the wiki's data and the published casting, both immutable and never
  freed, and of two values the record carries by value, so the render thread reads nothing the
  game thread writes, and the record carries two small values rather than every text of the window
  filled. The caption alone is filled on the game thread, where the stage's view is copied.

### The checks

All MEASURED 2026-10-28 on this tree (native gcc with AddressSanitizer and UndefinedBehaviorSanitizer
unless said).

- **`simcheck.mjs`** plays every demo with the fixture in eight contexts (the authored types, and
  the `identity`, `shifted` and `unbound` castings, each at types 1 and 0), and each again with the
  units' scripts (`+scripts`; under `--pack` each mod's own stage scripts first): 21 of 21 pass in each,
  `identity` held to the authored play frame for frame, and `unbound` stopping under the badge
  where its wall is built (five Build Lines demos at tick 0, the ring around a queued build at 206).
  **`--pack`** plays each mod's pack in every side at both types: stock, Mayhem, ProTA and Twilight
  21 of 21 in every side; Escalation and TA Zero Build Lines' 10 of 10 in every side, and Quick
  Build's 11 played with their claims unchecked.
- **`simparity.mjs`**: 1008 demo plays (21 demos × the fixture, the tall fixture and no sidebar ×
  the eight contexts × with and without the units' scripts), 47 rule cases, 180 refusal cases, 24
  castings and layouts read back and 21 malformed-data cases, all equal.
- **`textparity.mjs`**: 18 castings at Interface Type 1, 0, 2 and −1 over both entries and 24 edge
  strings, 12 600 fills and 27 656 cut fills, equal byte for byte.
- **`assetcheck.py --side`**: the DLL's loader equal to `gfx.py --side-only` in all six setups,
  the castings (2 sides × 9 casts bound in five setups, 3 × 9 in TA Zero), the per-side types and
  PANELSIDE, the display names and the 3D load's unit types included; the sidebar loads in 244 to
  436 ms in that sanitised native build.
- **The game** (2026-10-28, retail as CORE under Wine): the log said `the player's side is 1 and
  the interface type 1`; the Quick Build demo's caption read "Construction Kbot selected. Pick the
  Metal Extractor in the build menu." over CORCK's figures; `tagpu_wiki.check` played 84 demos (2
  sides × 2 types × 21), none refused, and all 84 hashes equal `simparity.mjs --hash --pack` on the
  stock pack, compared afterwards from the log. After a typed `+iface 0` the log said `the interface type 0`
  and the click demo's caption read "Left-click builds it." where it had read "Right-click".
  With the units' scripts (`wiki_regression.py <instance> wikicob demos --launch`, a private Xvfb
  at 1920 × 1080): `wiki check: 84 demos played, 0 did not start, in 89 ms`, the scripts on, all 84
  hashes equal `simparity.mjs --hash --scripts`.
- **`tools/wiki_regression.py - offline`** runs `simcheck` (plain, `--null-layout` and `--pack` for
  each pack present), `simparity` (its three builds, the Wine one among them), `textparity`
  natively and `--wine`, `sidecheck`, `stagecheck`, `scenecheck` and `wikilaycheck.py
  --check-only`, sharded as the gate shards them and side by side on the slots of the run lock
  they are granted (`--offline-jobs`, by default the whole budget, fewer when fewer are free;
  each check holds its weight, below), the Wine ones in the checks' own Wine prefix (below).
  `assetcheck.py --side` and `wikilaycheck.py` are run on their own.
- **`tools/wiki_regression.py - gate --shots DIR`** runs those offline checks on slots of the run
  lock of their own (`tools/runlock.py`, OFFLINE WORK): at most `--offline-jobs`, by default the
  slots the game lanes leave of the budget (two to a lane, at least four: 16 at `-j 6`), and at
  least the heaviest check's weight, as many as are free when the queue reaches them. Each check
  holds its weight while it runs (`offline_weight`): three for a `simparity` shard, whose tee keeps
  its three builds' hosts busy at once, one for every other check, which is node and at most one
  child it waits for. A machine at a load of 81 on 32 threads, the wiki's offline checks some 8
  cores of it, ran every run at about 40 % of its speed (MEASURED 2026-11-13), which is why they
  count. It runs them sharded, `stagecheck` first as four shards (`stagecheck.mjs --shard K/4`: every fourth of its 16 passes,
  each shard playing and measuring only the sidebars its passes draw); the `simparity` run as 10 shards
  (`simparity.mjs --shard K/10`: its work items dealt longest first by the costs its last full run
  wrote to `build/simparity-costs.json`, each shard keeping its three hosts busy) and each `simcheck` run
  as four (`simcheck.mjs --shard K/4`: every fourth context, the rule cases on shard 1), and,
  on `-j` workers (6 by default), each of `sp`, `page`, `demos`, `try`, `asset`, `stage3d`,
  `units`, `cursor`, `watch` and `rewind` with `--launch` on its own instance `wikigate-<tag>-<mode>` (`<tag>` the
  run's, `tools/runlock.py` TAGS), made afresh on its
  own private 1920 × 1080 X server, and `mods` for each of its six setups (each on its own
  `prepare_wine` instance, as `mp`'s two peers are). A lane that passes removes its instances when it
  ends; one that fails or could not run keeps them for diagnosis, and `--keep` keeps every one: each lane the same
  command as a serial run, a process of the script, its log `DIR/<mode>.log` or
  `DIR/mods-<setup>.log`. The game lanes start longest first, by the median of each lane's last five
  finished times in the runs journal (`game_lane_order`; a lane with none first): `players`, the
  longest at a median of 23 min, starts with the first, and at the medians of 2026-11-13 the game
  lanes end some 2.5 min sooner at `-j 6` than in the modes' listed order. The order changes when a
  lane starts, never what it finds: each lane is its own process on its own tagged instance and X
  server, writing only its own log, shots folder and verdict file. **The gate takes the run lock
  twice, the offline checks' slots first and then the game lanes'.** The offline checks play no
  game and read nothing a game lane writes, so they wait for no game lane: they start as soon as the
  queue grants their slots, and their hold is let go when the last of them ends, whatever the game
  lanes are waiting for meanwhile (each check's process inherits the hold and keeps it until it
  exits). The gate then waits for the game lanes' hold (the log says so, and `runlock:` names the
  holder), holds it from its first game lane's start to its last one's end, so its games play
  together and no other run's among them, and releases it with offline checks perhaps still
  running. It declares its game lanes, `-j` and no more
  than it has, a Vulkan lane's slots (`tools/runlock-lanes.cfg`) and a game's GPU memory each at the `wiki` suite's cap, and plays no more at once than its `games()`;
  a refusal of that cap fails the lane that logs it; its instances carry its tag and the `mp` lane leases its DirectPlay
  port (`tools/dpport.py`), so another gate, in another worktree, plays beside it on its own. While
  another run holds part of the budget the offline checks run beside that run's games on what it
  leaves, as they run beside the gate's own. Each game lane's process inherits the lock's descriptor and holds the
  lock itself until it exits (`runlock.fds`, `runlock.release`), so the lock cannot go while one
  plays, however the gate ends. One gate runs in a worktree at a time (`wikigate.lock` in the
  worktree's git directory), since one worktree's offline checks build into the same files.
  Every game lane's prefix has registry hives of its own (`tacli create` copies them), so lanes at
  once share no hive. The
  checks that run a Wine build (`textparity --wine`, and every `simparity` shard through its `wine`
  build and `hostchan.cjs`) run in a prefix that shares no file with any other: `wikigate-wine` in
  the repository's common git directory, one for every worktree, made by `wineboot -i` the first
  time any of them needs it and never deleted. One program gives it, `tools/wiki/wineprefix.py`:
  `wiki_regression.py` imports it, and the node checks ask it through `wikibuild.mjs`'s `wineEnv`,
  run by the gate, by `- offline` or directly alike. Wine makes every file of the prefix from its own
  install and reads no other prefix, so nothing the checks run writes through to the template's
  hives, and making it needs no lock; it is made under a name of the making process and renamed into
  place once its wineserver has exited, so a prefix found there is whole, and two makers at once both
  finish with the second discarding its own. A `WINEPREFIX` given to them is checked instead: the
  template itself, or a prefix whose hives are the template's inode (a clone made before
  `tacli` copied the hives), is refused and the check cannot run (exit 2). The checks need nothing more
  of a prefix: their programs are i686 console programs linked `-static`, with no game file, no
  DirectPlay and no registry key of tacli's, and several of them share its one wineserver. It took
  17 to 23 s to make and holds 1.3 GB (MEASURED 2026-11-11, Wine 9.0). The
  game lanes' instances and X servers are made under the lock, as their names are every
  worktree's. The gate owns its lanes' processes and never exits while one runs: on any way out,
  Ctrl-C and SIGTERM included, it starts no more and ends each live one (SIGINT, which runs its
  clean-up, then SIGKILL after 120 s). No check in it is decided by the
  wall clock: the frames are counted at rest (`tagpu_wiki3d.count`), the demo's pace is judged on
  its own clock, its pauses land on their ticks (`tagpu_wiki.pause`), and a stage's cost is its
  work, its milliseconds only said. MEASURED 2026-10-30 at `-j 6` on the reference setup: the whole
  gate, 36 lanes, in 347 s, against some 105 minutes one after another ([the plan](wiki-gate-plan.md)).
  `tools/test_wiki_regression.py` checks the schedule on a throwaway lock with stand-in lanes, the
  lane order, and the resume, no game run.
- **`gate --shots DIR --resume`** goes on with a gate cut short: every lane writes its verdict into
  `DIR/verdicts/<kind>-<lane>.json` the moment it ends (written beside and renamed over), and a
  resumed gate reads back each lane kept there as a pass or a fail under this sitting's key and plays
  the rest, each from an emptied log and shots folder; a fail stays a fail, a check that could not
  run (exit 2) is played again. A gate without `--resume` starts with no verdict file. The key is
  HEAD with a worktree git sees no change in (a dirty tree is never resumed), `ddraw.dll`'s hash
  less the three fields its link writes the time into (`tools/dllkey.py`: two builds of an
  unchanged tree differ in nothing else, so a `make` between sittings keeps the key), every file under `tools/wiki/mockup/gfx/` (the graphics and side packs, outside the tree), the
  hash of `build/simparity-costs.json` (it decides what each `simparity` shard checks), the game
  screen and the lane's name; a key that differs is refused naming each field, and the lane played
  again. **What the key does not hold:** the retail install, Wine and the offline checks' prefix
  (`wikigate-wine`) are not hashed, and are taken to be the same for both sittings. A lane's verdict
  is written only with the gate not stopping: every lane runs in a session of its own, so a stop
  reaches the gate alone, and the gate marks itself stopping before it signals any lane, so no
  result a stop touched is kept.

## The first entry: Quick Build: Resource Extractors

The feature is [Resource snapping and Quick Build](tadr-port/resource-snapping.md). BAR's names
for the same ideas are *Quick Build Extractor* (its widget) and *Upgrade T1 » T2*. Its demos, named here in stock ARM's units, as the fixture plays them; on a mod's own layout each
unit is its side's cast, and "the order click" is the right click at Interface Type 1 and the left
click at type 0:

| # | Demo | What the player sees |
|---|---|---|
| 1 | Snap onto the deposit | an ARMMEX placed from the build menu near a deposit lands on it (search radius 3) |
| 2 | Hold Alt to place exactly | with Alt held the ghost stays where the cursor is |
| 3 | Right-click a deposit to build (Left-click at type 0) | with a constructor selected, hovering a deposit shows the ghost; the order click builds, no build menu |
| 4 | The best extractor that fits | ARMCK and ARMACK selected: ARMMOHO where it fits; on a deposit too small for it, ARMMEX |
| 5 | Queue several with Shift | Shift + the order click, deposit after deposit; the mode stays on |
| 6 | Cancel a queued one | Shift + the order click on its site again |
| 7 | Helpers assist | in a mixed selection, the builders that cannot make it guard the ones that can |
| 8 | Upgrade your extractor | the order click on a finished ARMMEX with ARMACK selected: reclaimed, then ARMMOHO built |
| 9 | Geothermal vents | the same click on a vent builds ARMGEO |
| 10 | Metal maps | on a metal map, metal ground everywhere, the order click is a move (its own scene, `metal`) |
| 11 | Fog | an unexplored deposit does not snap; one under grey fog does |

Every demo ends on its work done: after its last input it waits until no unit of the player's
holds a build or a reclaim order (at most 1800 ticks), then plays 60 more; *The best extractor
that fits* also waits between its two clicks, and *Metal maps* waits for its constructor to arrive
(`gen-quickbuild.mjs` `until`, `TAIL`, `WAIT_MAX`). *Metal maps* plays on the entry's `metal` scene,
a 40 × 30 map of metal ground everywhere at Over Crude Water's SurfaceMetal of 255, and shows only
that the order click there is a move; that a deposit with plain ground round it is one is every
other demo's. The ring and helpers demos
need their unit still walking at a click instead; a path round something only lengthens a walk, so
that holds.

**Mods that lock it off:** Escalation, TA Zero and an unidentified mod (the resource profiles,
`resource-snapping.md` *Scope and defaults*). Stock, Total Mayhem, ProTA and Twilight allow it.

## The second entry: Build Lines, Grids and Rings

The feature is [several buildings in one gesture](tadr-port/quality-of-life.md) (*Placing several
buildings in one gesture*, *What Impure does*), `tagpu_place.c` with its shapes in
`tagpu_placegeo.c`. Only what the game does today is shown: Build Split, which is not built, is
not.

| # | Demo | What the player sees |
|---|---|---|
| 1 | Click and Shift-click | a plain click places one ARMLLT and disarms; Shift-clicks queue two more and stay armed; letting go of Shift disarms |
| 2 | Line | Shift+drag lays seven ARMLLT at a shallow angle, each site snapped; letting go of Shift disarms. Then a second drag with Shift released before the button: the preview goes, nothing is ordered, ARMLLT stays armed |
| 3 | Straight line | Shift+Ctrl+drag: ten sites held to the press's row while the cursor wanders off it; the three over the ARMSOLAR are red and skipped |
| 4 | Filled rectangle | Shift+Alt+drag: a 4 × 3 block of ARMDRAG numbered in serpentine order, then built in that order |
| 5 | Hollow rectangle | Shift+Alt+Ctrl+drag from bottom right to top left: fourteen ARMDRAG round the edge, from beside the press back to it |
| 6 | Spacing | a Shift-drag line of seven ARMDRAG; Alt+Z twice mid-drag spreads it to five, then four, at once; released; armed again the next line starts spread, and Alt+X twice brings it back to seven |
| 7 | Ring around a building | Shift+Ctrl over the ARMSOLAR previews twelve ARMDRAG round it; a press and release orders them |
| 8 | Ring around a queued build | the demo's own ARMCK, top left, queues two ARMSOLAR by Shift-click, the far one in the bottom right and then a near one; it is still walking to the first when Shift+Ctrl over the second, still only a queued square, rings it |
| 9 | Placing it again removes it | a row of five ARMLLT; dragging back over three shows them yellow and the release takes them off, adding nothing; a Shift-click on a fourth takes it off too |
| 10 | Change the shape mid-drag | one drag: a line, Alt makes it a filled rectangle, Ctrl hollow, and the release orders the hollow one; a second drag is cancelled by a right press, which also disarms |

**Mods that lock it off:** none. `tagpu_place_init` (`dllmain.c`) arms it whatever the mod, and no
resource profile reads it.

**The units**, stock ARM, read from the retail unit files as for Quick Build (rev31.gp3's copy,
the one loaded):

| Unit | Footprint | BuildTime | Role |
|---|---|---|---|
| ARMCK | 2 × 2 | 5597 | the one selected builder (WorkerTime 80, BuildDistance 40, MaxVelocity 0.8) |
| ARMLLT | 2 × 2 | 4662 | lines and the toggle |
| ARMDRAG | 2 × 2 | 520 | rectangles, walls, spacing and rings |
| ARMSOLAR | 5 × 5 | 2495 | the finished building to ring and to be refused over, and the queued one to ring |

Every demo has exactly one ARMCK selected: the stock interface arms a building only with one unit
selected (`quality-of-life.md` *Who builds*). The entry's `pace` is 24: an ARMLLT takes ARMCK
2.4 s on the stage (58 s in the game), an ARMDRAG 0.27 s. The demos end on the shape and its
first pieces, not the whole queue: with its script ARMCK folds and unfolds its nanolathe between
two queued pieces, about 268 ticks a piece, so a whole line would run for minutes. *Click and
Shift-click* and *Filled rectangle* wait until two pieces are finished and *Ring around a
building* until one is (`until: "built"`), then play 60 ticks; the others end a fixed tail after
their last input, since their claims read only the shape and the queue.

## The third entry: Reclaim Sweep

The feature is the reclaim sweep ([gpu-status §2.110](gpu-status.html), `tagpu_sweep.c`, the
split in `tagpu_sweepgeo.c`). Its plan, the owner's decisions and the landing state are in
[the reclaim entry's plan](ingame-wiki-reclaim-plan.html). Both simulations play it and both
stages draw it: the features on the ground (and out of the game look's image once reclaimed), the
sweep's brackets, ring, readout and popup, the kind's tag at the cursor and the game's
`cursorreclamate`; E reaches RECLAIM from Try it yourself as from the game's keyboard.

| # | Demo | What the player sees |
|---|---|---|
| 1 | E and a click | one ARMCK: reclaim armed, a click on the lone rock orders it and puts reclaim away, as stock's click does; the rock is reclaimed and gone |
| 2 | Pick the kind | E steps METAL → ENERGY → ALL, the popup's lit bar and the cursor's tag following; a click on the popup's METAL row picks it |
| 3 | A METAL ring | two ARMCK, METAL, on the `field` scene: the ring over a battle's wrecks brackets them and leaves the three trees among them; the release shares the wrecks out, nearest first |
| 4 | An ENERGY ring | over the grove: only the trees are bracketed, the two rocks stay |
| 5 | Shift queues another ring | on `field`, two rings with Shift held: the second ring's targets go after the first's, reclaim stays armed, and letting go of Shift puts it away |
| 6 | Without Shift it replaces | on `field`, ARMCK has a route of three moves queued; a ring without Shift replaces them with the wrecks |
| 7 | Cancel | the cancel action mid-drag ends the ring and keeps reclaim armed; a ring over plain ground orders nothing and stays armed; a cancel outside a drag puts reclaim away |

**Mods that lock it off:** none.

**What E reaches.** Retail puts RECLAIM on the ORDERS pages alone (`ARMGEN`, `CORGEN`), and a key
reaches only the shown screen's buttons, so E arms reclaim only while ORDERS is up; Escalation,
Total Mayhem, ProTA, TA Zero and Twilight put RECLAIM on every build page, so E works from any of
them. A demo therefore arms reclaim by the `reclaim` trip, which goes through ORDERS when the page
shown has no RECLAIM, and presses E only once reclaim is armed.

**The units and features.** ARMCK as in the other entries, with `canreclamate` 1. The features are
greenworld's own, every figure as `features\green\rocks.tdf` and `trees.tdf` state it, which
`stagemap.py check` holds the entry to:

| Feature | Footprint | Metal | Energy | Height |
|---|---|---|---|---|
| rock2 | 3 × 3 | 100 | | 20 |
| rock4 | 2 × 2 | 75 | | 20 |
| rock05 | 2 × 2 | 50 | | 20 |
| rock07 | 1 × 1 | 50 | | 10 |
| rock08 | 1 × 1 | 25 | | 10 |
| tree1 .. tree5 | 1 × 1 | | 250 | 40 |

The `field` scene's wrecks are 3D features (each section names its model, `object=`), every figure
as `features\corpses\arm_corpses.tdf`, `core_corpses.tdf`, `arm_heaps.tdf` and `core_heaps.tdf`
state it, all 2 × 2:

| Feature | Model | Metal | Height | Blocks |
|---|---|---|---|---|
| armpw_dead | armpw_dead | 42 | 40 | yes |
| armham_dead | armham_dead | 121 | 40 | yes |
| armllt_dead | armllt_dead | 210 | 20 | yes |
| corak_dead | corak_dead | 45 | 20 | yes |
| corck_dead | corck_dead | 104 | 20 | yes |
| corthud_dead | corthud_dead | 118 | 20 | yes |
| armpw_heap | 2x2f | 21 | 4 | no |
| armllt_heap | 2x2b | 105 | 4 | no |
| corak_heap | 2x2c | 22 | 4 | no |

The rocks and trees all block units; every feature is reclaimable. A rock takes ARMCK `2 ⌈⌊15 + metal/2⌋ / 2⌉` ticks once it
touches it (52 for rock4, 66 for rock2), a tree 140: the countdown is not scaled by WorkerTime
(`exe-reverse-engineering.md`, the Reclaim handler `0x404AD0`).

## The fourth entry: Smart Select

The feature is [smart select](modules/smart-select.html) (`tagpu_smartsel.c`), under *Quality of
Life* › *Selecting*; its generator is `tools/wiki/gen-smartselect.mjs`. The `green` scene stands,
left to right, three ARMPW, two ARMCK, an ARMLLT and an ARMSOLAR, nothing selected; each demo
holds one box open long enough to read its marks before the release.

| # | Demo | What the player sees |
|---|---|---|
| 1 | The army first | a box over everything marks and selects the three ARMPW alone |
| 2 | No army: the builders | a box from the ARMCK on selects the two ARMCK, not the buildings |
| 3 | Only buildings | a box over the ARMLLT and the ARMSOLAR selects both |
| 4 | Shift adds everything | the ARMPW selected, a Shift box over everything adds the other four |
| 5 | Ctrl deselects | everything selected, a Ctrl box over the ARMPW leaves the other four |
| 6 | Z: the same types | one ARMCK selected, a Z box over everything selects both ARMCK |

**Mods that lock it off:** none. Alt has no demo: the ten casts hold no unarmed army type for an
Alt box to leave out, so the text states it. `simcheck.mjs` checks each demo's selection held open
before the release, after it and at the end, in every casting and at both types.

## A text entry: Mega map and strategic icons

The entry describes the mega map and the strategic icons ([mega map plan](mega-map-plan.html),
[camera zoom](modules/camera-zoom.html) §2.3m, [strategic icons](modules/icons.html)) in seven
paragraphs and has no demos: the stage cannot show either.

**The stage has no camera level.** Every frame of it is at zoom 1, the eye moves only in a players
entry (*The frame*, below), the 2D ops' world transform has no level term, and the 3D stage
renders the whole map at zoom 1 and composites it at the stage's fit. No wheel reaches the
simulation: the wiki's `wheel()` scrolls the panel under the pointer.

**The icon rule shows no icon on any map the wiki holds.** `inc/tagpu_icon_rule.h` gives
`d' ≈ (gh/z)/(4970·mult)`: a class turns into an icon only once the frame spans about 4970·mult
world px top to bottom, about 3 980 px for COMBAT (mult 0.80) and 8 090 px for COMMANDER (1.628) at
the default `icondist`, whatever the screen's resolution or UI scale. A wiki map's ground is at most
48 rows (768 px, `WIKI_GROUND_ROWS`), so its floor is 0.25, and a game frame is 480 to 768 game px
tall, so at the floor it spans at most about 1 900 to 3 100 world px. MEASURED 2026-11-03, the
header compiled with gcc on the reference setup, defaults (scale 100, dist 100, fade 33), R = 20 px, alpha
0..255:

| frame, level | COMMANDER | FACTORY | BUILDING | AIRCONS | AIRCOMBAT/AIR | CONS | COMBAT | hidden |
|---|---|---|---|---|---|---|---|---|
| wiki 1152×768, z 0.25 | 0 | 0 | 0 | 0 | 109 | 0 | 109 | none |
| wiki 1152×544, z 0.25 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | none |
| wiki 1152×768, z 0.25, `icondist=50` | 109 | 217 | 255 | 255 | 255 | 255 | 255 | none |
| game 1920×1080, z 0.25 | 0 | 0 | 183 | 99 | 240 | 183 | 255 | none |
| game 1920×1080, z 0.05 | 255 | 255 | 255 | 255 | 255 | 255 | 255 | all |
| game 3840×2160, z 0.25 | 255 | 255 | 255 | 255 | 255 | 255 | 255 | all |

So the game's rule shows at most a faint COMBAT/AIR icon over its model on a wiki map, and hides no
model; a demo cannot show what the rules would not do. The bound is the map's world size and the
frame's game size, not the frame kind: maps of 250 to 500 cells would be needed.

**What a stage would need (a gap, not built).** A page entry with a `screen` and a scene `camera`;
a wheel input (`{ "at", "wheel", "mega" }`) in the simulation; the zoom's rule (the notch factor,
the per-notch target, the anchor terms, the ease, the floor, the centre range) shared between
`tagpu_zoom.c` and the simulation as a pure header, with simparity hashing the camera; every
stage op through the level; the minimap's camera box at 1/z; Try it's wheel over the stage; and the
3D stage at a level. That shows the wheel gesture on a small map; it still shows no icon.

## The game frame on the stage: the replay entries

An entry with `"frame": "game"` teaches the replay system: the stage shows a whole game screen, and
its demos press the replay HUD's controls on a replay of a small game. Design, decisions and the
landings: [the replay entries' plan](ingame-wiki-replay-plan.html). Its data rules are in
[*The data format*](#the-data-format), its game in [*A game*](#a-game-seats-kills-wrecks-and-the-economy).

**Watching a game** (`art/wiki/entries/watching.json`, under Replays) is the first. One game,
a minute long (`end` 1800), on a 64 × 30 field (`art/wiki/stage/watching.field.json`, the
green recipe, one 3 × 3 deposit): seat 0, Ada, with a commander and a construction kbot, builds a
solar collector and an extractor; seat 1, Bram, has a commander and a walker sent on two moves, killed at
game ticks 1200 (the walker) and 1500 (the commander), so the replay's markers are Bram's
commander's death and his defeat, both at 1500. Seven demos press its controls: play and pause,
the speeds, back and forward 10 s, the track pressed then dragged, the markers (a seek to the
death and to before it), a bookmark added and removed, and Leave's question answered No.

**Rewind a skirmish** (`art/wiki/entries/rewind.json`, under Replays after Watching) is a **live**
entry (`"live": true`): Watching's field, units and seats, every demo's game 2700 ticks long and
played with the sidebar, but for *Undo a death*. The viewer is seat 0, the player, and the demos
press the live HUD -- the top bar's rewind button and the strip it opens under the bar -- on a
live skirmish. Five demos: the button (the strip opened, the game held still, Back to now); back
in steps and a seek in the past; Play from here (the snap back to 0:20, the second click, the
fork); undo a death (the builder and the commander killed at 860 and 900 in the original, and a
fork from 601 where both live); and forks of forks (a fork from 301, then a rewind inside it and
a fork of it from 601).

**Take over a replay** (`art/wiki/entries/takeover.json`, under Replays between Watching and
Rewind) is a **takeover** entry (`"takeover": true`): Rewind's field (`art/wiki/stage/takeover.field.json`,
the same ground), units and seats, every game 2700 ticks long with the sidebar false, and both
seats acting in the recording through their own cursors -- Ada (seat 0) has her commander build a
solar collector and her builder an extractor, then sends the commander out; Bram (seat 1) moves his
commander twice and sends his walker, after its scene orders, towards Ada's solar -- with Ada's
builder and commander killed at 1500. The viewer watches it with the replay HUD and presses
its Take over set. Four demos: Take over (the snap back to R 301, the picker, Bram's row taking the
game over while Ada's recorded inputs play on); the Forks bay and its lanes (one kept fork, F1,
switched to and left with Back to main recording); Save as a replay and Delete (two kept forks, F2
saved, F1 deleted, F2 deleted while watched); and the fourth fork (three kept forks, Take over at
1100 snapping to 901 with the warning that it replaces F2, Ada's row taking over).

**Players and the camera** (`art/wiki/entries/players.json`, under Replays after Rewind) is a
**players** entry (`"players": true`): a replay on a field of 96 × 48 cells
(`art/wiki/stage/players.field.json`, the green recipe, one 3 × 3 deposit) watched through a
screen of 64 × 30 cells, so the camera has somewhere to go. Three seats: Ada (seat 0, ARM, team 0)
with a commander c0 and a construction kbot b0, Bram (seat 1, CORE, team 1) with a commander c1 and
a walker w1, Cleo (seat 2, ARM, team 0) with a commander c2 and a solar collector s2; each seat's
camera is recorded data. Every demo's game is 1800 ticks with the sidebar false: Ada's b0 builds a
solar at 10 and c0 goes east at 300, her camera gliding after it; Cleo's c2 builds a solar at 100
and queues an extractor on the deposit and a second solar; Bram's cursor appears at 120, w1 goes
west at 200 with his camera gliding from 220, and c1 sets out at 900, its camera with it; w1 is
killed at 1100 by Ada and s2 at 1500 by Bram. Five demos press its players column: **Jump** (Bram's
row, then Ada's), **Follow** (Bram's row, then again for Free cam), **Sight** (a seek to 930, Sight
on Bram through w1's death and a radar contact, then the full map again), **the overlays**
(Cursors, Clicks and Selections each switched off, then Cursors on) and **the stats window**
(opened, army, kills, split by teams, closed).

### The replay and its seek

`replay.js` and its port `tagpu_wikireplay.c` hold the viewer's clock and the HUD's state and own
the game simulations; the simulation knows nothing of the HUD.

- **Two clocks.** The game script plays on game ticks in a game simulation; the viewer's script
  plays on demo ticks, one a step, and moves the game only through the controls: paused, a speed
  (½× to 8×, starting at 1×), a seek. The controls act as the game's replay HUD does: play, speed,
  back and forward 10 s, the track and its drag, a bookmark (a press within 3 s of one removes
  it), Leave and its question (Leave holds the game while it asks; No restores the pause it had).
- **The walker.** Before the replay shows, a second game simulation plays the script to its end,
  `WIKI_REPLAY_WALK` ticks a step, and marks each commander death and each defeat from the seats'
  counters: the markers cover the whole game, ahead of the playhead, as the game's do.
- **A seek re-simulates** (decision 11): forward, the game plays on; back, it is freed (the pointer
  cleared first) and made again from tick 0. A step runs at most
  max(`WIKI_REPLAY_SEEK`, `WIKI_REPLAY_WALK`, 8) game ticks whatever the script or the presses, so
  a step's cost has a ceiling by construction. A seek's end marks every sound it re-simulated as
  heard (`quiet`), so none plays at once.
- **Paced by cost** (`tagpu_wiki.c` `replay_steps`, `wiki.js` likewise): each page fill runs whole
  steps while the sum of their `tagpu_wikireplay_cost` stays within `WIKI_REPLAY_FILL`, always at
  least one; the rest stay owed. The cost is never fewer than the ticks the step runs: the ticks the
  state says, or the most a step runs when the viewer's trip acts on the step's clock tick, since
  that press may start a seek the step plays. The replay is deterministic in demo ticks, so pacing
  changes how many a fill runs, never what any does. A fill runs at most max(`WIKI_REPLAY_FILL`,
  the most one step runs) game ticks, 64; its time is that many ticks at the dearest tick's cost,
  which is the scene's to keep low: one A* search that expands the whole grid, a unit sent to a point
  no node stands it on, costs about 160 ordinary ticks (MEASURED 2026-11-01, the i686 build under
  Wine: 153..192 us against 0.9 us). **SEEK, WALK and FILL are 64**, set from the
  tick's measured cost: Escalation's ticks are the dearest (its commanders' scripts scan every unit
  id to `MAX_ID` every 2.5 to 5 s), and 64 holds its worst fill at 1.75 ms natively while a seek to
  the end of Watching (1800 game ticks) takes 29 steps, about a second at 1×, and one to
  `WIKI_GAME_END_MAX` 85 steps, under three seconds (`tagpu_wikireplay.h`; the plan's *The
  measured costs*).
- **The held view.** While a seek runs the stage keeps the last world drawn and the HUD shows the
  playhead at the target; the view is copied (and filtered to the frame's view, *The frame*
  below) only while no seek runs.
- **Try it yourself** hands the HUD's controls to the player (`WIKI_PLAY_TRY`): their presses on
  the stage's HUD act at once, and Leave, then Yes ends the replay `left`, with the caption that in
  the game this goes back to the Replays browser (`WIKIFRAME_LEFT`) and Try it offered again
  (decision 23).
- **The replay's hash** (`tagpu_wikireplay_hash`) covers the clocks, the transport, the viewer's
  cursor, the bookmarks, the toast, the question, the walk and its markers and the game's
  `tagpu_wikisim_hash`, then, only in a live replay, the live block (below), so a replay's hash
  takes no byte more; `simparity.mjs` compares it and both views demo tick by demo tick, and its
  press trace replays Try it's presses, ending on Leave then Yes.

### A live entry: the rewind on a live skirmish

A live entry's demos and Try it play the replay layer's **live mode** (`replay.js`,
`tagpu_wikireplay.c`, LIVE in its header): the game's own live rewind, state for state, its waits
removed. The states are `tagpu_replay.c`'s IDLE, OPEN and PAST (its FLUSH and ENDING are
instantaneous here); every verb, clamp, the arm and the toasts are `tagpu_hudinput.c`'s. Nothing of
it runs for a replay entry.

- **The live game L** (`game`), in refuse mode, is the original timeline played live: one game tick a
  demo step while the rewind is idle, up to the game's end, which every timeline holds at. There is no
  walker. **Open** (the rewind button) holds L still at G, its tick; the span is 1 to G − 1, and an
  open whose span is empty is refused ("Rewind refused"). A close from Open changes nothing, as the
  game's close without a seek rebuilds nothing.
- **The past** is a second simulation **P** (`past`), re-simulated from tick 0 along the selected
  timeline's chain -- its ancestors' segments, then its own: at each chain member's first tick R its
  fork operation, and between two ticks the entries that member logged for the next one, each
  through the call that applied it live, so P's world is the timeline's **by construction**. A seek
  to T shows the world of T − 1 (`rew` and `fwd` 300 ticks, the track clamped to the span); back of
  P's tick P is freed and made again, forward it plays on, at most `WIKI_REPLAY_SEEK` ticks a step.
  L is never stepped or written while the past is shown.
- **Play from here** plans at the tick after the world shown, with the recorder's own code from
  `tagpu/ddraw/inc/tagpu_recrules.h`: the chain member holding it; R the last tick of that member's
  segment up to it that the recorder's writer flags a refresh (`reclossy_is_refresh`,
  `REC_REFRESH_TICKS` 300: on the original 1, 2, 301, 601, …), refused at the member's own first
  ("Cannot play from m:ss"); the fork it would evict by `rec_fork_evict` (at most `REC_FORK_LIMIT`,
  3, live forks; never the original or the selected one; the least recently used, a timeline's last
  use being the demo tick it was made on; the earliest on a tie; refused when the set cannot be
  bounded). At a refresh with nothing to evict it forks at once; else the first click snaps the past
  back to R and arms ("Click again to play from m:ss", with ", replacing F<n>" when it evicts), and
  the second forks.
- **The fork**: P's `tagpu_wikisim_fork(R, part, mode)` -- in a scripted demo the part of the next
  id, whose `from` and `parent` must be the plan's or the replay fails; in Try it no part, in stall
  mode, the economy's stall mode's first caller -- which drops the recorded future, applies the
  release and installs the part as the new script; then L is freed, P
  takes its place, and the new timeline is selected ("Playing from m:ss").
- **The timelines** are at most `RECR_TIMELINES` (64) rows -- id, parent, R, last, live, last use,
  mode, part, log -- in creation order, ids never reused, the plan refusing the one past them. An
  evicted timeline is marked deleted, and its part and log are freed once no live timeline's chain
  reads it (`sweep`).
- **Back to now** (and a close in the past, the same rebuild in the game): P freed, then **the
  release** on L, logged on the selected timeline at G + 1 like an input, so every re-simulation
  applies it again at the same point. The release (`tagpu_wikisim_release`, `sim.release`) is what
  the game's rebuild leaves of seat 0's input: held keys, buttons, a drag, a gesture and a gadget
  capture let go without acting [INFERRED: the hardware's, which no recording carries]; nothing
  selected and nothing armed, the column routed to MAIN2 (MEASURED, the plan's *What the game's live
  rewind leaves*); the spacing and the sweep's kind kept; and every generated trip input not yet fed
  dropped, so a release costs the game at most the one order in hand. The fork calls the same
  release. The live data rule (*The data format*) keeps each build's and each reclaim's select on
  the order's own tick, which a release between two ticks cannot split, and refuses a pick, whose
  popup a release closes.
- **Try it's world input after a fork** (`tagpu_wikireplay_input`, `R.input`) is **logged first**
  and then applied, so every fork can be made again exactly: only after a fork; every kind while the
  rewind is idle, a move alone while it is open, none in the past; and only while the logs can hold
  it (`WIKI_REPLAY_LOG`, 65 536 entries over every kept log, `WIKI_REPLAY_LOG_KEEP` of them held back
  for the ups and the release). Leaving idle lets go of every key the world holds into L, logged.
  Both pages feed it the same way (`wiki.js` `liveWorld`, `liveFlush`; `tagpu_wiki.c` `live_world`,
  `live_flush`): a point is on the world when the topmost control under it is the stage itself and
  it falls, through the drawn frame's fit, on the column or the map (`tagpu_wikiframe_on_world`);
  a move is held as the pointer's last world point and sent once, before each replay step and
  before each press; a press on the world replaces the held move with its own point, sends it, then
  its down; keys and buttons go after the held move. The DLL sends an up to a live Try-it replay
  whatever frame is drawn (`try_up_on`), so no key it took down stays held in it.
- **One cursor**: in a scripted live demo, while the viewer's trip or its glide back runs and the
  rewind is idle, L may feed the human seat (seat 0, or the seat a takeover took) no input; a step
  that does sets `clash` and ends the replay.
- **The top bar's memo**, one a replay, as DrawGameScreen's at `main+0x37E3F`
  ([render.md](engine/render.html), *The memo's layout*): each step eases the stored values toward
  the shown world's human seat (a step of an eighth, at least 1, held to the storage), and once, when its
  DisplayTimer is below the tick shown, raises it by 30 and samples the four rates. A seek's end, Back
  to now and a fork set the DisplayTimer to the tick shown, as the game's do, so in Open and the past
  the rates are the ones sampled before the open. Floats are f32 in both twins.
- **The live block of the hash**: the rewind's state, G, the tick shown, the arm, the track's last
  seek, `clash`, the logs' count, the selected timeline and every timeline's fields, the toast's
  evicted fork, the glide back, `full`, the memo's floats as their bits and the DisplayTimer, and
  last P's `tagpu_wikisim_hash` or 0, 0.

### A takeover entry: Take over a replay

A takeover entry's demos and Try it play a replay with the replay HUD's Take over (`replay.js`,
`tagpu_wikireplay.c`, TAKE OVER in its header): the game's own Take over state for state, its
waits removed -- `tagpu_hudinput.c`'s `pick_act`, `pick_fill`, `lane_act` and `lane_fill`, the
switch and the deletion of `tagpu_replay.c`, the toasts' strings. Nothing of it runs for another
entry: Watching's Try it draws the Take over button and the Forks bay and presses neither
(the owner's answer QD).

- **Watch mode** plays the selected timeline's chain: the original, or a fork the file holds --
  the demo's `kept`, or one a deletion left -- from its R, each member's fork operation applied as
  the game reaches its R (`chain_step`), to the chain's last. The kept forks are rows of the file
  from the start: live, `used` 0, in refuse mode; one whose seat has no unit at its R − 1 fails the
  replay. The walker walks the selected chain; the track fills to the R of the chain's member whose
  parent is the original, else to the end, and the time's second clock is the chain's last.
- **The picker**: Take over pauses the playback and asks. The plan is Play from here's (the
  recorder's refresh grid and `rec_fork_evict`, *A live entry*, above) at the playhead plus one, at
  most the chain's last, once more one tick on when that is a segment's first ("Cannot take over at
  m:ss" when neither plans); the playback is sought back to R − 1 and the picker opens there, a row a seat, a seat with no unit dimmed and taking nothing, and at the
  fork limit the warning naming the fork it would replace. It closes when the playback runs or the
  playhead leaves R − 1, when Take over is pressed again, when rew, fwd, play or the track are, and
  when the selected timeline changes; a deletion plans it again at R, keeping it with the new
  eviction or closing it.
- **The Forks bay** toggles the lanes while the file holds a fork. **A lane** switches the selected
  timeline: **re-chained** when the chain members the game has crossed (R at most its tick) are the
  same on both chains -- the world at that tick was made by the same fork operations and the
  game's script is the last such member's, so it is the new chain's world by construction and the
  game is kept -- else **sought**, the game made again and played along the new chain to the
  playhead clamped to it. The timeline left is stamped as used. Either way the walker starts again
  on the new chain, its markers blank until it has walked, **in the background**: a step runs the
  game's part first and gives the walker what is left of `WIKI_REPLAY_WALK`, so a step still runs
  at most max(`WIKI_REPLAY_SEEK`, `WIKI_REPLAY_WALK`, 8) game ticks, plus one fork operation per
  chain member crossed. **Back to main recording** switches to the original.
- **Save as a replay** writes a fork once ("F<id> saved as a replay of its own"; a second is
  "Cannot save F<id>", as the game's export refuses to overwrite). **Delete** arms ("Click again to
  delete F<id>") and deletes at the second press ("F<id> deleted"); the watched fork is left first
  for the nearest live timeline up its chain, and the bay closes with the last fork. A lane, Back
  to main recording or the lanes closing clear the arm.
- **The takeover**: a row of the open picker takes that seat, h, over. The part of the next fork's
  id (its `from`, `parent` and `seat` must be the plan's, or the replay fails; Try it's none, in
  stall mode) is forked at R as seat h (`tagpu_wikisim_fork`, *A game*, below), the walker is freed,
  the evicted fork deleted and the new fork selected, and the replay goes into **live mode**:
  Rewind's live game (*A live entry*, above) with seat h the human wherever Rewind reads seat 0 --
  its inputs, logs, releases, cursor and top bar ("Taking over NAME at m:ss"). The top bar's memo
  is carried from watch mode's zeros and eases toward seat h's values; the DisplayTimer is set to
  R − 1, so the step that plays R samples seat h's rates.
- **Try it** presses the same controls on the stage's HUD; before the takeover only the HUD acts,
  and after it the live HUD and the world take seat h's input (`tagpu_wikireplay_input`).
- **The hash** gains, a takeover replay's only, the mode, the human seat, the picker and its plan,
  the rows' serial, the lanes, the armed fork, the background walk, the warning, the saved forks,
  every timeline with its seat, and the walker's tick, so no other replay's hash takes a byte more.
  The cursor's `watched` is presentation and is not hashed.

### A players entry: Players and the camera

A players entry's demos and Try it play a replay with the replay HUD's players column
(`replay.js`, `tagpu_wikireplay.c`, PLAYERS in its header): the viewer's state of the game's
`tagpu_hudinput.c` row actions and `tagpu_replay.c`'s Follow, Sight and overlays, zero and unhashed
in every other replay. The Players set acts only in a players replay: `tagpu_wikireplay_press`
takes it nowhere else and the loader refuses it in any other entry's script, as Watching's Try it
keeps Take over inert.

- **The camera** (the owner's answer OQ-A): the replay starts on eye (0, 0), the map's top-left
  corner, with no Follow, as the game's replay does (MEASURED M0-P3: held at the playing's first
  step the eye read (0, 0) and stayed there to GameTime 300 with no input). **Jump** puts it once on
  the seat's recorded camera, **Follow** keeps it there (pressed again, Free cam; another seat's
  Follow replaces it), and nothing else moves it: the stage has no edge or key scroll and its
  minimap is not clickable. A seat's camera is the scene's `camera` and its `{camera, over}` glides,
  interpolated as the recorder's `persp_sample` interpolates its samples (`tagpu_wikidata_seat_cam`); Jump and Follow on a seat with none toast "Camera was not recorded". A seek
  leaves the camera alone and a Follow goes on from the new tick.
- **Each step's tail**, after the game's part, paused or not, at the shown tick (the held world's
  while a seek is pending): first the camera (Jump before Follow); then, with no seek pending, a
  seek's end -- every record's DisplayTimer set to the tick and the click ring's start
  `click_from` with it -- and a Sight request, each making the pass; then the top bar.
- **Sight** is a request, applied by the next tail with no seek pending, as the game's frame visit
  runs `sight_change` only then. A change applies **the bar timer's phase rule** of the game's
  Sight (`tagpu_replay.c` `bar_rates_due`, copied as `rates_due`): the newly viewed record's
  DisplayTimer, when at or above the tick, is lowered to the last deadline of its own 30-tick phase
  below the tick (0 when the phase has none), so the tail re-reads that record's rates once and
  leaves its timer in its phase. Each tail eases the top bar's memo toward the viewed seat's
  stored values (all 0 under the full map) and, while the viewed record's DisplayTimer is below the
  tick, raises it by 30 and re-reads the four rates; under Sight the bar is the seat's numbers in
  its side's art, `top_side` (decisions 13 and 15).
- **The pass** (the minimap's fog and contacts): made at a Sight change and at a seek's end by the
  tail, and by the game's part on every played tick that reaches the viewed record's 30-tick
  deadline (`WIKI_REPLAY_PASS`), at that tick's world, as the engine's players phase checks
  `+0xF0` every tick and runs the radar pass and fog composite when it is due: the viewed seat's lit
  grid as one fog bit a block, and the ids of the units its contacts mark (*A game*, below:
  `sightLit` and `sightContacts`); empty under the full map. The deadline is the next multiple of
  30 above the last pass's tick, 30 before any: the engine's `+0xF0` is always the next multiple of
  30 above GameTime (`0x497C10` sets 30, each due tick adds 30), a seek sets the viewed record's to
  that (`sk_deadlines`) and a Sight change leaves it, so it is derived from the pass's tick rather
  than kept (`pass_due`, `passDue`). At 2× to 8×, a step's 2 to 8 ticks, the pass is still made at
  every multiple of 30 though no shown tick lands on one. The phase is that of a record made at
  GameTime 0 with its pass at the multiples of 30, as M0-P measured one [INFERRED: a record's phase
  follows its init's GameTime].
- **The switches** Cursors, Clicks, Selections and Chat, all on at a replay's start; the team rows'
  folds; the stats window's state (closed, measure units, split by player at every start, as the
  game opens each replay); `click_from`. The teams chip splits by team only while the teams are
  told apart (two teams or more, one of two seats or more, the HUD's `headed`): otherwise the HUD
  draws it disabled, with no hot box, so the game takes no press on it, and the replay's press does
  nothing either (`teams_headed`, `HEADED`).
- **The samples**: the walker takes every seat's seven measures -- metal and energy income, the
  excess, units, the army value, kills and losses -- at its first tick and every 30 GameTime after,
  at most `WIKI_STAT_PTS` (181) a seat, the period the game's walker's `30 · max(1, ceil(span /
  (30 · 511)))`, 30 for every wiki game; f32 as the game's (`tagpu_wikireplay_stat`, `R.stat`).
- **The hash** gains, a players replay's only, the camera, Follow and the Jump asked, Sight and the
  Sight asked, the switches, the folds, the stats window, `click_from`, the shown tick and the seek's
  end due, the memo as f32 bits and the five DisplayTimers, the pass (its tick, its blocks, its fog
  bytes and its contacts' ids), the samples' count, base and period, and every sample's f32 bits.
  `click_from` is set at every replay's seek end, a live replay's included, but hashed only here.

### The frame

`frame.js` and its port `tagpu_wikiframe.c`; `stage.js`'s and `tagpu_wikistage.c`'s frame mode
draws it.

- **A game screen of the map's own size**: Wg = 128 + 16 w and Hg = max(16 h + 64, the column's
  rows) game pixels -- the column at x 0..127, the top bar on rows 0..31 and the bottom bar on the
  last 32 right of the column, the map at the viewport's top left (the camera at 0, 0, zoom 1),
  fitted from the column's left edge and the top bar's top. The data rule above keeps it 4:3 or
  wider, so the replay HUD fits. The whole canvas is the screen's black first, so the room the fit
  leaves round a frame on the theatre's stage is a letterbox.
- **A players entry's screen** (`frame.js` `size(M, sideH, screen)`, `tagpu_wikiframe_size`): the
  frame of its `screen` (sw × sh cells) instead, Wg = 128 + 16 sw and Hg = max(16 sh + 64, the
  column's rows), and **the viewport** 16 sw × (Hg − 64) world units, never deeper than the map (its
  data rule). **The eye** is the replay's camera less half the viewport, clamped into
  [0, map − viewport] as the engine's eye clamp `0x41C3C0` clamps it, the extent the map's
  ([input.md](engine/input.html)). The world is drawn through the eye, the ground culled to the
  cells the viewport meets and every world op scissored to the viewport; the 3D image is the whole
  map placed at the eye, and its composite is scissored to the viewport too
  (`tagpu_wikistage_image`'s clip, which `tagpu_wikiworld.c` hands to the world target,
  `TAGPU_WORLDTGT.clip`). The minimap's camera box is `0x466B70`'s rule from the eye and the
  viewport (`tagpu_wikiside_camera_box`, `side.js` `cameraBox`), the picture's border at eye 0 with
  the whole map in view, as on every other entry. Without a screen the eye is (0, 0) and the
  viewport the map, so every other entry's frame is the same by construction. The frame is
  always at zoom 1.
- **The overlays** (the owner's answer OQ-B), in every replay view: `watch` carries every recorded
  seat's cursor (from its first move, while it is over the map), its clicks of age n + 1 − t from 0
  to 14 at or after `click_from` (t the click's tick, n the tick shown, the game's 15-tick show),
  and its owner's selection (`osel`, a unit selected by its own seat); `past` (Rewind's, and Take
  over's after its takeover) the human seat's alone, the arrow and the rectangle the game's past
  draws round the recorded commander (MEASURED 2026-11-01, M0-P4: Cursors removed the arrow alone,
  Selections the rectangle alone). Each kind is switched by the replay's Cursors, Clicks and
  Selections, which act only on a players entry, so they are all on everywhere else. They are drawn
  last in the world, inside the viewport's clip: the selections as the stage's brackets in the
  owner seat's colour (the game draws the engine's selection rectangle in that colour), the click
  rings oldest first, 16 segments one frame pixel wide with a radius of 4 + 12 (15 − age) / 15 frame
  pixels, then the cursors' arrows in seat order, the game's `OV_ARROW` as five filled triangles
  (`HOP_TRI`) in the seat's colour and its seven edges in the side's GUI black
  (`tagpu_mark.c`'s shapes, in frame pixels scaled by the fit). A seat's colour is its logo frame's
  middle pixel (`seatColour`).
- **Sight** (a players replay's `watch` view, seat s, the tick n shown): the map's fog is the
  seat's lit grid (*A game*, below) at n, each 16-unit cell its 32-unit block's -- clear where the
  count is not 0, grey where it is, no black (the skirmish's True LOS); the units drawn are seat s's
  and any other one with a footprint corner (x ± 8 fx, z ± 8 fz) on a lit block, a stand-in for
  `0x465AC0`'s four model-box points [INFERRED: a unit may show a block earlier or later than in the
  game at a sight's edge]. A radar contact is not drawn on the map, as the game draws none (MEASURED
  2026-11-01, M0-P5, Vulkan and GDI alike). The minimap carries the last pass's fog bits and
  **dots**: seat s's units and every unit the pass's contacts name that is still live, at its place
  now, in its owner's colour -- the dots move every tick while the bits keep the pass's, as
  `0x466DC0` rebuilds the dots every tick and the radar pass runs on the record's deadline. A seat
  sees only its own units' sight: an ally shares no sight, drawing or radar (MEASURED 2026-11-01,
  M0-P6: allied seats 0 and 2, no lit block of either's grid round the other's commander, which was
  not drawn and carried no contact bit).
- **The frame's view** of the game shown (`tagpu_wikiframe_view`, `frame.js` `view`), by mode:
    - `watch`, a replay entry's, **the watcher's**: no fog (the full-map reveal a replay's watcher
      gets), and none of seat 0's cursor, ghost, sites, lines, drag, sweep, held keys or selection --
      the viewer is not seat 0; the column is the controlled seat's side's MAIN2 with nothing
      selected, whatever the game script's sidebar says, its gadgets in the states a fresh simulation
      gives them (`tagpu_wikiframe_idle_side`, pinned against the simulation's fresh states by `framecheck.mjs`).
    - `player`, a live entry's while the rewind is idle or open: **the player's own screen**, the live
      simulation's view as it made it -- seat 0's fog, column, selection, sites, lines and sweep --
      since the game's open keeps them all (MEASURED, the plan's *What the game's live rewind
      leaves*); the armed building's ghost only while the simulation's cursor is the one drawn.
    - `past`, while the past is shown: the past simulation's world and **its fog**, seat 0's at the
      tick shown, under **the live simulation's column**, which the game keeps from the open
      (`tagpu_wikistage_side` copies it into the past view), with no unit under the cursor; nothing
      selected and nothing armed, so no ghost, sites, cursor, lines, drag, sweep or keys (MEASURED,
      the same).
  A takeover entry's frame is `watch` until its takeover and then `player` or `past` as seat h,
  the seat taken: the copy is of seat h's view (`tagpu_wikisim_view_as`), and the selection drawn
  is seat h's alone, since a unit's selected flag is set only by its owner's seat and the view
  carries every seat's.
- **The two bars in the mod's own art** (`bar.js`, its port `tagpu_wikibar.c`), composed by the
  engine's rules in palette indices then through the mod's palette ([ui.md](engine/ui.html), *The
  resource bar tiles in a loop*): PANELTOP at x 129 and PANELBOT tiles after it, the `32xlogos`
  badge (its colour held below the frame count, which the engine does not bound), the inclusive
  fills and 3-column ticks, the ten strings in the side's font with the engine's K and `%.1f` rules
  and its whole-string clip, and the bottom bar's PANELBOT tiles; column 0 from PANELSIDE's column
  128. In a replay the viewed record is the viewer's, so every number is 0 (decision 13), but under
  a players replay's Sight, where it is the seat's: the replay's memo, its stored values eased
  toward the seat's, its rates the last re-read (*A players entry*, above); in a live
  frame the numbers are the replay's memo and the shown human seat's storages and stored values
  (*A live entry*, above), and the bars are composed again when one changes. **The two sides**
  (decision 15 as the game draws a takeover of the other side, MEASURED 2026-11-01): the top bar --
  PANELTOP, the PANELBOT tiles after it, the rects, the colours, the font and the badge's place --
  is in the art of the record's `top_side`, and the bottom bar and PANELSIDE's column are the
  load's side's; the badge's frame is the human seat's colour. `top_side` is the human seat's side
  in a takeover's live game and the viewed seat's under a players replay's Sight
  (`tagpu_wikiframe_seat_side`: seat 0 the load's side, any other seat the first layout side other
  than the load's, the one that casts the rival units) and the load's side in every other record:
  under Sight on Bram the top bar is CORE's while the column stays ARM's, as the game draws it
  (MEASURED 2026-11-01, M0-P2: CORE's badge, labels and bars, 0 of 45 056 column pixels changed). The art is the side
  pack's (`gfx.py`: `art.bar` per layout side, `art.logos`, `art.gui`), and in the DLL the sidebar
  loader's (`tagpu_wikiside_load`: frame 0 of PANELTOP and PANELBOT, `[SIDEn]`'s fifteen rects,
  `energycolor`, `metalcolor` and font, `<fonts>\<font>.<fnt_ext>`, the badge frames, the GUI
  colour table; the names `fonts`, `FNT` and `32xlogos` read out of the running process,
  `tagpu_replays.c`), each value bounded as `gfx.py` and `side.js` bound it; a side that fails one
  has no bar, with a report line. Impure's wiki and config emblems are drawn over the top bar as in
  the game: the wiki's in the rewind button's slot (`layout.json` `button.right[1]`) on a replay's
  frame, which has no rewind, and left of it (`right[0]`) on a live frame, whose rewind button is the
  stage HUD's (`tagpu_wikilay_button`, the game's own top bar's rule).
- **The stage HUD**: the replay HUD built by `tagpu_hudlay_build` from a `HUDSTATE` the frame
  record makes (`tagpu_wikiframe_hudstate`): a screen of the frame's size at 100 % (the HUD unit
  the frame's height / 720), the column and both bars as the engine frame, every switch on and
  nothing folded as a fresh Watch, each seat a team of one, no sight, no follow, no forks, the
  stats window closed, the record's held control and toast. **A players record** sets its players
  column as `tagpu_hudstate.c` sets the game's from the packet: Sight and Follow drawn pressed on
  their seats, the switches from its bits (Stats from the window's state), the folded team rows,
  the teams from each seat's `team` in seat order (the game joins mutual alliances in that order,
  and a team's seats are mutually allied), whether each seat's camera was recorded, and the stats
  window at the layout's place (the stage has no drag) with its measure, its split and its groups --
  a seat each, or a team each when the split is by teams and the layout is headed, summed in f32 --
  built by `tagpu_hudlay_stat_groups`, the one function the game's stats window now calls too, its
  JS twin in `frame.js`. The open window's chart is drawn in **the stage HUD's own chart slot**,
  slot 1 (`tagpu_huddraw_chart(1, …)`, `HUD_TEX_CHART_WIKI`), never the replay HUD's slot 0, so a
  frame drawing both stats windows draws each from its own image. A row's Jump, Sight and Follow
  are drawn only on the row under the pointer, as the game's are. A live record makes **the live HUD** instead, as `tagpu_hudstate.c`
  `present_live` does: the rewind button, and while the rewind is not idle the strip, its track on
  the span from the first tick to G and its playhead at the tick shown, Play from here drawn down
  while armed, never playing; the five live toasts in the game's words. **A takeover's watching**
  sets the Take over set as `tagpu_hudstate.c` sets the game's from the packet: the track from
  tick 0 on the end's axis, its fill to `fill_to`, the time's second clock the chain's last; the
  forks in seconds named by their seats, the watched one, the armed Delete and, while the picker is
  open, the one it would replace; the picker while open, with the fork limit's warning; the Take
  over button down while the picker is asked, sought or open; the lanes as open as the record says.
  A seat is out, its row dimmed and its picker row refused, while it has no unit, the game's rule.
  Its six toasts are the game's strings. **Leave's question** at
  YESORNO's own rectangles, centred on the frame [INFERRED: the placement; the rects MEASURED from
  the retail file].
- **The viewer's cursor** is the game's arrow at the player's cursor scale, gliding in control
  space to each control's drawn box centre (the track at its tick along the playhead's run) on the
  viewer's clock (`tagpu_wikiframe_point`, `_glide`). **On a live frame there is one cursor**: the
  simulation's own, its shape and animation at its world point, while the rewind is idle and no trip
  runs; a trip starts from it (`@game`), and a press that leaves the rewind idle glides back to it,
  resolved among the HUD's controls as drawn at that press (`tagpu_wikiframe_pressed`). **The
  Take over set's indexed keys** -- a picker row `takeas:<seat>`, a lane's `lane:<k>`,
  `export:<k>` and `delete:<k>`, k its place in the record's fork list -- resolve among the record's
  forks; a return glide from a picker row is resolved on the HUD with the picker open (with
  placeholder forks enough to draw the limit's warning when the takeover's picker drew it), and a
  trip to or from Back to main recording on the lanes as drawn at its press, open with the fork it
  watched (`watched`): watching a lane is what draws that control and widens the lane. **The Players
  set's indexed keys** -- a row's `jump:<seat>`, `sight:<seat>` and `follow:<seat>`, a team
  header's `fold:<team>`, a chip's `chip:<name>` -- resolve as drawn: a row's buttons on the HUD
  laid out with the pointer on that row's centre (`tagpu_wikiframe_row_point`), since the HUD draws
  the hover strip only there and each button lies inside its row; a trip to or from the stats
  window's close on the HUD with the window open. In Try it
  the player's pointer is the one cursor (decision 27); once a fork is played and the past is not
  shown, the simulation's follows it over the world and is the one drawn there, its shape and
  animation at the pointer, the armed building's ghost with it. Whether the pointer is on the world
  is decided once, on the game thread (`TAGPU_PK_WIKI.try_world`, *Across the threads*), for both
  the ghost and the cursor. That answer comes through an earlier frame's map while the cursor is
  placed on this frame's canvas, so the render thread also drops the ghost in any frame that does
  not draw the simulation's cursor (`frame_hud`): no frame shows the ghost without the cursor, or
  both cursors.
- **The frame record** (`WIKIFRAMEREC`, 4600 bytes): what the stage HUD and the bars need, by value
  -- on, playing, the question, the seats (name, colour, lost, out, the units and eight economy
  figures each), the side and the badge's colour, the speed, Try it, the playhead and end, the
  markers then the bookmarks, the held control, the toast and the viewer's cursor's trip; and,
  zero but on a live frame, `live`, the rewind's state, the arm, `simcur` (the cursor drawn is the
  simulation's), the first tick, G, the tick shown, the span's last, the arm's R, the top bar's ten
  numbers (f32) and the human seat's cursor (its world point, shape and age); and, zero but in a
  takeover entry's record, `tk`, the picker (closed, asked or sought, open), the lanes open, the
  human seat (−1 while watching), the fork limit, whether the takeover's picker drew the warning,
  the watched chain's last and `fill_to`, the picker's R and the fork it evicts, up to three forks
  by (R, id) with their seat and their watched, chain and armed flags, and `top_side`; and, zero but
  in a players entry's record, `pl`, Sight's and Follow's seats, the switches, the folded team rows,
  the stats window's state (open, split, measure), each seat's team, whether each seat's camera was
  recorded, the samples' count, period and base, and `series`, every seat's samples of the window's
  measure as f32 (2 896 of the record's bytes), the measure the game's `TAGPU_PK_HUDSTAT` carries.
  The cursor's trip carries `watched`, the timeline watched at its press. The render thread bounds
  each of them (`tagpu_wikiframe_bound`: a fork with an id outside 1..`RECR_TIMELINES` − 1 dropped,
  a seat outside the record's seats named "Unknown seat", `top_side` kept below the layout's sides
  only in a takeover's live game and under a players record's Sight; Sight and Follow held to the
  record's seats, the measure to the seven, the samples to `WIKI_STAT_PTS`, each sample through the
  stats window's finite test; a record that is not `tk`, or not `pl`, with that whole block 0).

### Across the threads

- **The game thread** (`tagpu_wiki.c` `page_fill`) plays a frame:game entry's demo as a replay in
  the page demo's place, steps it as above, copies the held view, fills the record after the fill's
  last step (`tagpu_wikiframe_record`: the game's view points into the simulation's arrays, which
  the next step may free; the record holds values only), drains the sound past the view's `quiet`,
  and carries the record in `TAGPU_PK_WIKI` after the stage (`frame`; the area 177 904 bytes with
  it, the view `WIKISTAGEVIEW` 167 816 of them with a replay's overlays -- the eye and viewport,
  each unit's `osel`, the cursors, the clicks with their ages -- and Sight's minimap dots and pass
  fog bits, the record 4 600, the head 5 488, sizeof on the DLL's compiler), with the theatre's `about` and
  `leave_held` and the replay's serial `rep_serial` in the head, a count the game thread
  increments whenever it makes or frees the replay. The reader takes `frame` only from an area of the whole size
  (`tagpu_pk_wiki_frame`). In Try it on a live frame it also answers, once a fill, whether the
  pointer lies on the frame's world (`try_world`: the record's `simcur` and `stage_world` on the
  pointer through the hit map it last read) -- the one answer both the view's ghost and the drawn
  cursor follow; the byte sits in padding, so the area did not grow.
- **The render thread** (`tagpu_wikistate.c`) copies the record and bounds its copy before anything
  reads it (`tagpu_wikiframe_bound`: every count, flag, tick, side, colour, float and string); lays
  the stage HUD out twice on **its own** `HUDSTATE` and `HUDOPS` (statics of this file, never the
  replay HUD's, which are in use when the wiki is open over a replay, and whose hits enter the
  wiki's map only, so the stage can never drive the real replay) -- once for the boxes, once with
  the hint at the viewer's point or the player's pointer, and, with `try_world`, the simulation's
  cursor at the pointer, its shape and age from the record; composes the bars only when what they are
  composed of changes (the published side art, the side, the colour, the frame's size, a number
  of the record's `bar`: on a live frame the economy moves those about once a tick), bumping a
  generation `tagpu_vk_hud.c` sends whole as `HUD_TEX_BAR` (`HOP_BAR` ops); splits the frame's TOP
  range (the question, the cursor) out; and builds the hit map topmost first: the page's top layer
  (About or the tech tree's unit panel), the question, the stage HUD cut to the canvas, the page. Each hit carries
  its source (`WIKIHIT_PAGE`, `_HUD`, `_DIALOG`), since `play` is both the page's and the HUD's;
  `TAGPU_CMD_WIKIHITS` is 448 + 128 + 4 (the record 19 924 bytes; the page's 448 hold every chip
  the unit panel can show, `tagpu_wikilay.c`'s bound), with the stage HUD's playhead run
  as drawn, the end it stood for, on a live strip the span it stood for (`hud_first`, `hud_G`:
  first to max(G, first), the record's; 0, 0 on any other frame), on a takeover's watching frame
  with the lanes open **the lanes it drew** (`nlane`, `lane_id[3]`: the fork each lane showed, in
  their `lane:<k>` order, from `tagpu_wikiframe_lanes` of the bounded record the stage HUD was
  built from, as `tagpu_hudstate.c` fills the game's `lane_id`; 0 on any other frame), on a game
  frame **the image's rect and clip** (`img[4]`, `clip[4]`: the rect the world target is composited
  into and the viewport it is scissored to, client pixels, from `tagpu_wikistage_image` of the view
  and stage drawn; values read by the state dump alone), and the
  `rep_serial` of the packet that frame was drawn from -- all written in one
  `tagpu_wikistate_drawn` from the one packet drawn.
- **The HUD pass** (`tagpu_vk_hud.c`) draws the wiki's layer as seven lists in paint order
  (`WIKILISTS`), one partition of the instance range (`tagpu_huddraw_partition`: main batches
  first), and the bar texture. **Two chart slots** (`HUD_CHART_SLOTS`): `HUDOPLIST.chart_slot`
  picks the image a list's `HOP_CHART` reads, 0 the replay HUD's `HUD_TEX_CHART`, 1 the wiki stage
  HUD's `HUD_TEX_CHART_WIKI`; each slot has its own RGBA32F image (157 KB), bands and generation,
  is sent whole when its generation moves, and hides its own instances while the device holds an
  older generation, so a slot waiting for room leaves the other drawing. `HOP_TRI`, the overlays'
  filled triangle (three points, every field data; the HUD shader's `HUDM_TRI` covers a pixel by
  the box filter across each edge), draws nothing for a point that is not finite or a triangle with
  no area. **The world target's scissor** (`TAGPU_WORLDTGT.clip`, `cx..ch`) is intersected with
  the block's own in `tagpu_vk_world_record`, never widening it, in 64 bits; the game's world zeroes
  it, and the wiki's stage sets a game frame's viewport (only a players frame's map is larger than
  it; every other frame's lies inside) and none on a page demo.
- **The stats window's chart** reaches the render thread through the packet alone: the game thread
  writes every seat's samples of the window's measure into the record's `series`; the render thread
  bounds its copy, lays the stage HUD out from it and prepares chart slot 1 from that HUD. Try it's
  Players controls are HUD hits through the existing press machine and command record. Nothing new
  crosses the threads: values only, no lock, handshake or lifetime of their own.
- **Try it's presses** go through the press machine (`tagpu_wikiframe_press_*`, the game's HUD
  rules): a button acts at its release on the same control, the track seeks at the press, while
  held and at the release, a right press is taken and does nothing, and with the question open its
  Yes and No act at their release and a press outside it is No. A press, a drag and a release act
  only while the hit map is the running replay's -- a game frame of this entry drawn from a packet
  of this replay (`frame_current`: the map's `rep_serial` equals the game thread's) -- and a
  release on any other map lets the held control go without acting, so a click on the frame of a
  replay already replaced (another demo's Try it started under it) is never scaled by that
  replay's end. The track's tick (`track_tick`) is the pointer on the run the render thread last
  drew, clamped to the run, then rounded on the span that frame drew it for: a replay's 0 to
  `hud_end`, as the game's HUD maps a click (`tagpu_hudinput.c` `seek_at`), or, when the running
  replay is live, `hud_first` to max(`hud_G`, `hud_first`), as `live_seek_at` maps one.
  **The ordering**: the run, the span and `rep_serial` are written together by the render thread
  and reach the game thread whole, by value, in the command record `tagpu_wiki_take` copies, which
  is the only way in -- no lock or handshake of its own; every caller first asks `frame_current`.
  **The bound**: the run and the span are the render thread's data and only turn a pixel into a
  tick -- `tagpu_wiki_take` zeroes a span with `hud_first` below 0, `hud_G` below `hud_first` or
  above `WIKI_GAME_END_MAX` -- and `tagpu_wikireplay_press` clamps the tick to the game again,
  a live one to the rewind's own span (from `WIKI_REPLAY_FIRST` + 1 to its last), whose G may be a
  later open's than the frame drawn; so a run a frame old within the same replay costs a seek to a
  slightly different tick, never one outside the demo.
- **A lane's control** takes the fork its lane showed (`tagpu_wiki.c` `drawn_lanes`). **The
  ordering**: the lanes are written with the run and `rep_serial` in the one
  `tagpu_wikistate_drawn`, all from the bounded record of the one packet drawn, and reach the game
  thread whole, by value, in the command record `tagpu_wiki_take` copies; every caller first asks
  `frame_current`, so they are the drawn frame's lanes of the replay running now. No new lock,
  handshake or lifetime. **The bound**: `tagpu_wiki_take` holds `nlane` to the three forks and each
  id to 1..`RECR_TIMELINES` − 1 (−1 past `nlane`), and `drawn_lanes` keeps an id only while it names
  a live fork of the running takeover replay, so a list a frame old -- a deletion since -- costs a
  lane's press that does nothing, never a press on a fork that is gone. **That rests on ids never
  being reused within a replay**: a fork's id is its row's index, handed out in order by `ntl++`
  (`tagpu_wikireplay.c` `part_of` with `fork_at` and `take_over`, and the kept forks at init), no
  row is taken back, and a deleted or evicted row keeps `live` 0 for good; a new replay moves
  `rep_serial` (`sim_free`, `start`), which `frame_current` refuses. So a stale id names its own
  dead row, never the fork that took its place in the bay; reusing rows would break this guard.
  And the press machine lets
  a lane's control act at its release only when the lanes then drawn name the same fork at the same
  place (`tagpu_hudinput.c` `held_lane`, the game's rule), so a list that changed between the press
  and the release never sends it to the fork that moved into that place. The replay ignores an id
  that is not a live fork once more (`lane_act`).
- **Try it's world on a live frame** (`tagpu_wiki.c`): a move or a press in Try it goes first to
  `stage_world`, which hands a game frame to `live_world` -- the topmost hit under the point must
  be the page's `stage`, so no stage HUD control, no part of Leave's question and nothing of the
  page lies over it, the point fitted through that hit and
  the frame's unit with `tagpu_wikistage_fit` (the function both threads fit a frame with), and on
  the column or the map. Only while the frame drawn is the running live replay's in Try it
  (`live_try`: `frame_current`); a watching frame takes none -- Watching's, and a takeover entry's
  while it is watching, before its takeover -- its viewer playing no seat. The
  point goes through `try_send`: a move is held (`s_liveMove`) and `live_flush` sends it before
  each replay step (`replay_steps`) and before each press (`try_press`, `replay_press`), and every
  input reaches the replay through `tagpu_wikireplay_input`, never the simulation directly; a press
  that misses the world falls through to the frame's controls. After a HUD press that leaves the
  rewind not idle the page holds no key or button down, the open or Back to now's release having
  let go of every one L held (as `wiki.js` `pressOut`), and a fork's time is logged (`wiki: the rewind forked F<id> at <R> in <ms> ms`,
  or for a takeover `wiki: the takeover forked F<id> at <R> as seat <h> in <ms> ms`). On a takeover
  entry the world is the human seat's: a watching frame, before the takeover, takes no world input
  (its viewer plays no seat), and after it the live frame's world, the ghost and `try_world`
  follow seat h.

### The checks

- **`node tools/wiki/barcheck.mjs`**: `tagpu_wikibar.c` equal to `bar.js` byte for byte over every
  side of two synthetic packs and the six compatibility packs at widths 640 to 2176, colours 0, 4,
  the last and one past, and eleven number sets (the K, ties, levels, NaN and infinity), refusals
  alike; `bar.js` against a capture of the game's frame (`--js`), and `--compose`, the picture the
  game lane's steps w6, w7 and w8 compare (all numbers 0, or with NUM a live frame record's `bar`,
  each taken as its f32, and with TOP the top bar in that layout side's art, a takeover's
  `top_side`); and the two sides: on every pack with two sides with bars, every side's bars with
  the top bar in each other side's art, its top bar equal to that side's own and its bottom bar to
  the load's.
- **`node tools/wiki/framecheck.mjs`**: `frame.js` and `tagpu_wikiframe.c` equal over every
  Watching demo in `simparity.mjs`'s 24 script-free contexts (the record, the HUD state through
  `tools/hudart/hudstatejson.c`, the cursor's point), the glide, press and seat-colour tables, the
  bound and partition self-test, and `idleSide` pinned against a fresh simulation on every screen
  of every layout.
- **`simparity.mjs`**: the game pass, the stall case and the game refusal cases; the replay pass
  (both hashes, both views and the orders per demo tick), the press trace and the constants;
  `--hash` for game entries, `--frame` for the frame record -- of the world shown, a live
  replay's past simulation while the past is shown, with `pending` when a seek is under way. **`simcheck.mjs`** plays every replay
  and checks its end, the walk and its markers, the seek against a fresh game, `starved` and
  `bad_kill`. **`stagecheck.mjs`** pairs the frame mode's ops (bars, emblems, clip, TOP), a live
  entry's frames in each view mode with the live emblem and the simulation's cursor shapes
  included.
- **A live entry's checks.** `simparity.mjs` adds the fork pass (each distinct game forked at every
  refresh R up to 1201, with an empty part and a synthetic one, both economy modes, then played on;
  the release alone; a fork of a fork; the run-time refusals), the column pass (DZ's arithmetic: a
  trip to every build and a click on every gadget with the sidebar forced on), the live replays'
  hashes demo tick by demo tick, LIVE_TRACE (a Try-it trace of every live press and of world input
  in the forks, to an eviction), the release sweep's ends played through the host, and refusal
  cases for `live`, the two control sets and every fork-part rule. `simcheck.mjs` plays each live
  demo in live mode in every context and checks its claims -- each seek shows the selected chain
  played straight to its tick, each fork starts on the world of its armed R − 1 with seat 0
  holding nothing, each Back to now lets go and L goes on as its chain played straight with the
  release, L held still while the rewind is not idle, no `clash` -- then each demo's own; and the
  release sweep (the plan's *Rewind, as built*). `framecheck.mjs` adds a live Try-it trace through
  every live verb and toast and the live press pairs.
- **A takeover entry's checks.** `simparity.mjs` adds the seat pass (a two-seat game on Watching's
  field played to 1600 with each seat viewed, forks at every refresh up to 1201 taking either seat
  with an empty and a synthetic part in both modes, a seat holding the left button across the fork,
  one seat's release), the seat rule's refusal cases and the seated fork's, with every existing
  entry's hash line unmoved; the takeover fixture (`tools/wiki/takeover-fixture.mjs`) and Take over's own
  demos through both twins, demo tick by demo tick; two Try-it press traces on the last demo, to a
  takeover at the limit; and the refusal cases of `takeover`, `kept`, a part's `seat` and the Take
  over controls, accepted or refused by the loader. `simcheck.mjs` checks every
  takeover demo on the kept, switch, snap, takeover and walker claims, then, from the takeover, on
  Rewind's live claims as the seat taken, and TAKEOVER_CLAIMS each demo's own: the picker's R, its
  rows and the warning; the toasts; the timelines after each switch, deletion and takeover; the
  top bar after a takeover (the taken seat's memo, eased from 0, against a fresh fork of the parent
  chain stepped beside it); the taken seat's recorded future gone and the other seat's played on;
  the markers each chain's walk gives. `framecheck.mjs` plays the takeover fixture and a takeover
  Try it (the bay, a lane, Save, Delete, Take over and a row), the self-test's hostile takeover
  records and the press machine's lane rules, and holds every scripted key resolving.
  `stagecheck.mjs` cycles a takeover entry's frames through the three view modes as seat
  (k / 3) mod the seats.
- **A players entry's checks.** `castcheck.mjs` holds the castings' sight figures and the layouts'
  sight tables to the game: the fixture's stock table to the scout's statistics of the file and to
  M0-P1's lit sets and counts, every stored stock table to the file's symmetry, `sightLit` of each
  measured type alone on a flat map to its lit set on the sheared row and to nothing within h / 2
  of the north edge, the four measured model heights, and each pack's stored indices to exactly the
  ones its types reach. `simparity.mjs` adds the players fixture (`tools/wiki/players-fixture.mjs`)
  and a players scratch entry (Bram's camera not recorded) in the game and replay passes, each players
  game tick's sight per seat (lit digest, count, contacts) in both twins, PLAYERS_TRACE (Try it's
  Follow and Sight twice, a Sight asked during a seek, each switch, the chips, the folds, the door's
  refusals, Leave and Yes), the death vision's bound by a script and by a fork part (Watching's game with 24 more of Bram's
  units killed 20 at 50, 2 at 60, 1 at 111 and 1 at 112: both twins keep the 20 and the one at 112),
  the sight table's bounds both ways and the players refusal cases. `simcheck.mjs`'s PLAYERS_CLAIMS
  check each demo on the replay's players state and the game's world, in every context and both
  Interface Types: the eye each clock, the camera toast with Bram's camera removed, each player's
  units in the viewport while the camera is theirs; Sight's span, the seek setting every
  DisplayTimer, Bram's rates at each re-read and the memo easing from 0, w1's death lighting its
  213 blocks through d + 60 and only Bram's live units from d + 61; each switch flipping its overlay
  alone, Bram's click ringed at ages 1..14; the stats window's state and 61 samples, each equal to
  the game played straight to its tick; no lit block reaching 256. **The two claims bound by the
  figures** (the owner's answer OQ-F) are checked only where the casting's figures make them
  observable, read from the figures themselves, never from a list of mods: "some unit of Ada's or
  Cleo's is outside Bram's sight on a clock under it" (observable in all six packs), and "a pass
  after the death vision marks c0 a contact on no lit block", skipped in TA Twilight (ARM and CORE)
  and TA Zero (GOK, ARM and CORE), whose commanders see 600 to 650 on a field 1 536 wide or carry
  radar equal to sight; a skip prints SKIP under its demo's line with the context and the figures
  (each type's radar, sonar and sight) and the replays' tally lists it. Observability is decided
  without the code under test: the first from `sightLit` alone, which `castcheck.mjs` holds to
  M0-P1, the second from c0 on no lit block and closer than max(radar, sonar) to one of Bram's
  live, finished, activated radar or sonar units at a pass deadline the demo shows under Sight,
  in the game played straight, never from `sightContacts`. So a regression that loses the contact
  fails the claim instead of skipping it, and where the claim is skipped `sightContacts` making c0
  a contact fails too. The sight demo also plays at 2×, 4× and 8× from an odd tick with Sight on
  Bram, and at 4× and 8× the pass must be made at every multiple of 30 with his lit grid of that
  tick. `framecheck.mjs` holds the
  players record, HUD state, view and draw in both frames (the eye, Sight's fog, units and dots,
  the overlays), `stagecheck.mjs` the players frames' ops (the culled ground, the clip, the image
  rect and its scissor, the minimap's box and dots, `HOP_TRI`, the rings and brackets) and the
  overlays on every other entry's watch and past frames, and `tests/huddrawtest.py` (native,
  ASan+UBSan) `HOP_TRI`'s instance and refusals and the chart slots kept apart.
- **`python3 tools/wiki/wikilaycheck.py`**: six theatre cases on Watching (1024 × 768 at tick 60,
  1920 × 1080 with About scrolled, 1280 × 720 alone and with Replays folded, 4K with Try it held at 2×, 3440 ×
  1440 paused on Leave's question) and six on Rewind (idle, the strip open, the glide back from
  Back to now, the past, Play from here armed, a fork played on) and six on Take over (the button
  down while the picker is sought, the picker open, the lanes under Escalation at 2560 × 1440, a
  Delete armed at 1024 × 768, the limit's warning under TA Zero at 4K, a takeover's live game),
  each with the stage HUD laid out from the mockup's own frame
  record as the game does and paired with the mockup's: the frame's size, the canvas, every shown
  control, the emblems and the question in device pixels, the cursor within 10⁻⁶ px.
- **In the game**, `tools/wiki_regression.py <instance> watch`: (v1) the theatre's and the stage
  HUD's controls in the hit map; (v2) the frame record and the replay hash at each press of every
  demo against `simparity.mjs --hash --frame`; (v3) with `--shots`, the column and both bars equal
  to the mockup's pixel for pixel at four demos, Leave's question measured beside the mockup's
  where the record has it open; (v4) Try it's presses end to end through device clicks; (v5) the
  costs from a fresh open, the replay paused once the walk is over so the seek alone moves it. `mods`' step **w6** holds each setup's two bars to
  `barcheck.mjs --compose`'s picture on its pack, and **w7** the same of Rewind's first demo early
  on, a live frame whose bars show the record's numbers.
- **In the game**, `tools/wiki_regression.py <instance> rewind`, every tick read from
  `art/wiki/entries/rewind.json` or from `simparity.mjs`'s records of it: (r1) the tree's Rewind
  drawn as a live game frame, the live HUD's rewind button hit within a pixel of frame pixels
  Wg − 75 .. Wg − 48, rows 2..29, and no replay control; (r2) demos `steps` and `chain` paused at
  the first, middle and last tick of each rewind state with no seek running, the record (its live
  block, bar and cursor f32 for f32) and the replay's hash equal `replay.js`'s; (r3) with
  `--shots`, the open strip, the armed second click, the fork's first ticks and the bar's numbers
  grabbed beside the mockup's, the column and both bars pixel-equal; (r4) Try it through device
  clicks -- the strip, rew, a track drag on the drawn span, Play from here twice forking F1, then
  the world: a builder selected, a building armed on its column and placed where its ghost is
  green, standing; Back to now from the open strip keeping the selection and the armed building,
  from the past releasing both, logged on F1; GameTime and the engine's key ring unmoved; (r5) the
  longest seek, the page's cost on the game thread and the render thread's stage HUD and bars cost
  ([the plan](ingame-wiki-replay-plan.html), *The measured costs*). The wiki's state dump
  (`tagpu_wiki.json`) carries what it reads: the frame record's live fields, `try_world`,
  `hud_span`, and under `replay.live` (`live_json`) the rewind, the arm, the timelines, the past
  simulation and the world shown -- its tick, armed type, units with their selection and build,
  sites, economy mode, held keys and column.
- **In the game**, `tools/wiki_regression.py <instance> takeover`, every tick read from
  `art/wiki/entries/takeover.json` or from `simparity.mjs`'s records of it: (t1) demo `lanes`'s
  watching frame, the replay HUD's Take over button and Forks bay hit at the game's geometry (the
  button as wide as the transport plate and its layout height above it, the bay between the plate
  and the track, level with it) and none of the live HUD's controls; (t2) demos `lanes` and `evict`
  paused at ticks spread over each state they reach with no seek running -- watching, the lanes
  open, the picker open, live after the takeover -- the record (its Take over block among its
  fields) and the replay's hash equal `replay.js`'s; (t3) with `--shots`, `evict`'s open picker at
  the limit, `lanes` with F1 watched and `takeover` after Bram is taken grabbed beside the mockup's,
  the column and both bars pixel-equal, the last one's top bar in the taken seat's side's art, and
  its bars put beside a capture of the game's own takeover of the other side for the eye; (t4) Try
  it on `evict`'s data through device clicks -- the bay's three lanes, a lane and Back to main
  recording, Save twice (the second refused), Take over at the limit with its warning, Bram's row,
  then the world as Bram: a click on Ada's commander selecting nothing, one on his own selecting
  it, a click on the ground ordering it there; a Delete armed and made, the watched fork deleted
  through its parent; GameTime and the key ring unmoved; (t5) the longest seek, sought switch and
  snap, the page's cost on the game thread, the takeover's time and the render thread's stage HUD
  cost ([the plan](ingame-wiki-replay-plan.html), *The measured costs*). `mods`' step **w8** holds
  Take over's first demo after Bram is taken: its top bar in his side's art (`bar.js` given the
  record's `top_side`), its bottom bar the load's, the numbers his. The dump adds the frame record's
  Take over block and the cursor's `watched`, `replay.tk` (the view's takeover block in
  `replay.js`'s names), `replay.live`'s human seat and each timeline's seat, the live world as the
  human seat sees it, and `hud_lanes`.
- **In the game**, `tools/wiki_regression.py <instance> players`, every tick read from
  `art/wiki/entries/players.json` or from `simparity.mjs`'s records of it: (p1) the tree's Players
  drawn as a watching frame with a camera -- the frame the entry's screen gives, its world rect the
  viewport, the image's clip equal to it and the image the whole map at the eye (the dump's
  `frame_img` and `frame_clip`), the replay HUD's controls, the Players set's switches and every
  seat's row inside the frame; (p2) every demo paused at each trip's press, each tick a press acts
  and the first, middle and last tick of each players state: the record, its players block and
  every sample f32 for f32, the frame's view (the eye, the cursors, the clicks, the units drawn with
  their overlay selection, the fog, the minimap's pass) and the replay's hash equal `replay.js`'s;
  (p3) with `--shots`, the states the records name held and grabbed beside the mockup's -- Jump,
  Follow and Free cam, Sight on Bram through w1's death vision and Ada's commander as a radar dot,
  every overlay on and each switch, each act of the stats window -- the column and both bars
  pixel-equal, the top bar in the viewed seat's side's art under Sight, the radar dot's frame also
  set beside M0-P2's top bar and M0-P5's minimap for the eye; the open stats window's drop shadow
  lies over the column's right edge, so it is left out with the window and measured with it; (p4) on
  Watching's Try it every Players control and Take over held and let go with nothing changed, then
  Try it on `jump`'s data through device clicks: Jump on Bram's and Ada's rows, Follow and Follow
  again, paused Sight on Bram, Ada and Bram (the bar's rates each viewed seat's at once), the full
  map, each switch, stats, a chip, the team split, close; GameTime and the key ring unmoved; (p5)
  reopened, Try it on `sight`'s data sought to its end with Sight on and the stats window open: the
  seek, the page's cost on the game thread and the render thread's stage HUD cost. The page lane's
  fold counts the Players row. The dump adds a players record's block (Sight, Follow, the switches,
  the folds, the stats window, the samples), the players view (`view_json`) and `frame_img` /
  `frame_clip`; `simparity.mjs --frame` prints the same view beside each players record.

## The tech tree entry

**What it is.** *Tech tree*, the wiki's first entry, shows everything the player's side of the running mod can
build, from its commander up: each builder and factory a card, under it everything it can build,
a line from each card back to whatever builds it. A unit picked -- a card, an icon on
one, a chip in a panel -- lights the walk to it from the commander, what it builds and what else
builds it, and opens its panel. Nothing in it is authored per mod: the tree is the mod's own files,
read by the rules the sidebar is read by.

**The owner's decisions, 2026-11-16.** Four layouts were prototyped over the real data -- a
research tree, a focus view (built by / the unit / builds), the game's build menus as columns, and
a tier atlas -- and the research tree was chosen. It is an entry of its own named *Tech tree*, the
first row of the wiki's tree, at the top level rather than under a category (the owner's word,
2026-11-16, after a first placement under a *Units* category). It takes the theatre: the wiki's tree in its column, the
build tree on the whole stage, the unit's panel over the bezel's right where About opens (the two
never show together). The tree opens fitted, as large as the stage's uncovered width allows, and
stays fitted while the stage or a panel changes its room until the player drags or zooms. Two
cards of one column are never closer than a few pixels. The unit's model turns under a **free orbit
camera**, chosen over the engine's own fixed projection although the game's unit pass cannot draw
it (a gap, below). The prototype is on this branch's history (`tools/wiki/techtree-prototype/`,
`0d3a22a2..3b92ed28`).

**The data** is each mod's pack, `gfx/side/<mod>/techtree/`, which `gfx.py` `tech_pack` writes
beside the sidebar pack (`sidepacks.py` runs it for each compatibility setup): `tree.json`, every
side of `sidedata.tdf` whose `commander` the units folder has -- its walk (`side_walk` over
`menu_of`, the build menus exactly as the sidebar reads them with that side's prefix, the cast
rule's walk taken to its end) and each builder's menu -- and each unit's FBI figures; `pics/`, each
unit's picture: its build button's on the first menu of the walk that holds it, by the sidebar's
own rule (`gadget_picture`: the page's bank or commongui by the button's name, then the unit's
download picture, then `<unitpics>\<UnitName>.PCX`), and the PCX alone for a unit on no button
(the commander) -- Escalation's mine PCXs are a single colour (MEASURED 2026-11-16: every pixel of
`unitpicE\XMINE5.PCX` is index 0) and its mines are pictured by the spy's page bank instead;
`scene.json` and `units/`,
every unit's model and COB script (`write_units`, owner 0) for the panel's view and the COB host;
`pal.bin`. A weapon's name, range and damage come from the first `weapons\*.tdf` section of its
name. The pack reads the folder the game reads: the executable's own name for it, `Weapons` at
`0x50392C` (its pattern `Weapons\*.tdf` at `0x503934`), as the setup's exe holds it and as its loader
patches it (`sidepacks.py` RECORDS): Escalation's exe holds `weaponE` and TA Zero's `ZWeapon`;
Total Mayhem's loader writes `WeaponM`, ProTA's `weaponP`. MEASURED 2026-12-08, weapons resolved by
name of those the units name: stock 163 of 163, Total Mayhem 427 of 431, ProTA 181 of 181, TA
Twilight 354 of 354, Escalation 572 of 576, TA Zero 239 of 239. The game's load reads the same
name: `tagpu_replays_asset_names` takes it from `0x50392C` into `names.weapons` (the engine opens the
folder through it at `0x42A98B` and `0x42E39B`), and `tagpu_wikiasset.c` `weapon_each` and
`tech_weapon_each` enumerate that, so `assetcheck.py --side` pairs every setup's weapons with the
pack's. The pack's row also carries
each weapon's every TDF key and its damage against particular units, the slot it sits in, the
unit's death explosions, its bad-target and no-chase categories, its closed armour, and `aims`:
whether its script has `AimPrimary`, `AimSecondary`, `AimTertiary` (the Weapons section's inputs). MEASURED 2026-11-16: stock 132 + 134 units, ProTA 149 + 149, Total Mayhem 237 + 236,
TA Twilight 248 + 257, TA Escalation 274 + 271, TA Zero 66 + 72 + 72, every unit with its model
and a picture of more than one colour.

**The rules** (`techtree.js` `model`), which the pack does not hold, so the game's port applies the
same ones:

- **A slot that never fires is a marker, not a weapon** (`weapons.js` `read`, `inert`). A turret or
  vertical-launch slot fires only once its aim script has returned nonzero, and a unit whose script
  has no aim script for that slot never fires from it. DISASSEMBLED 2026-12-09:
  - AutoAim starts `AimPrimary` / `AimSecondary` / `AimTertiary` by slot, from the table at
    `0x509688`, through `0x4B0A70` (`0x49E31C`).
  - The turret fire `0x49D580` and the vlaunch fire `0x49DB70` return without firing while the
    slot's aim result `+8` is 0 (`0x49D596`, `0x49DB7B`).
  - The callback `0x481490` sets it only for a nonzero value.
  - A name the script's table lacks (an exact byte compare, `0x4B0A8E..0x4B0AB4`) is refused and
    answered 0 (`0x4B0B11..0x4B0B1D`).
  - Impure keeps all of that: its COB host refuses index -1 and calls the completion with 0
    (`tagpu_cobvm.c` `alloc`, `tagpu_cobvm_start`), and its AutoAim for units of more than three
    weapons starts slots 0–2 by the same names through `0x4B0A70` (`tagpu_weapons.c`).
  - In the six setups' exes the aim path (`0x49E1A0..0x49E560`, the two fires' heads, the callback,
    the start and the lookup, `0x4B19B0` RETURN, the name table) is byte-identical to retail, and
    no loader patches it. Escalation's fire choice `0x49E010` differs: it tests vlaunch before
    turret, both aim-gated.

  Mods use such slots to make the game show a radius: an interceptor's coverage circle (Escalation's
  *Range Ring*, TA Zero's *Minimap Umbrella*), or a dummy weapon on a radar or jammer. MEASURED
  2026-12-09 over the packs' units: stock 0 marker slots, Total Mayhem 17, ProTA 8 (*Null Weapon*),
  TA Twilight 9, Escalation 80 (49 Range Rings), TA Zero 34 (all Umbrellas). Every stockpiled
  interceptor, the anti-nukes, sits in slot 0 with `AimPrimary` and stays a weapon. The rule claims nothing of a slot whose aim script exists (whether it ever returns
  nonzero is the script's flow), of a line-of-sight or dropped weapon (no aim script runs), of a
  unit with no script, or of Impure's slots past the third.

- **The walk.** A unit's `first` is the builder the walk reached it from: the first in walk order
  whose menu holds it. What a builder is the first to reach are its `unlocks`. Its `parents` are
  every builder of the side whose menu holds it.
- **An upgrade** (or an ability) is what a builder makes that never stands on the field as a unit:
  a non-structure that is 0 × 0, or born cloaked, stealthed and hiding its damage. MEASURED
  2026-11-16 over the six setups: 19 in Escalation (a tower's, a geothermal plant's, a fusion
  plant's upgrade built onto it; *Level 2* and *Level 3 Unit Upgrade* from the advanced labs;
  *Activate Maximum Intel*, *Activate Commander Hack*), 7 in Total Mayhem (the moho mines' and
  geothermal plants' upgrades, the EMP missile), none elsewhere, and no mine among them (a mine is
  born cloaked, 1 × 1, and does not hide its damage). An upgrade is never a card or a child of
  one: it shows on its builder, dashed purple, and in its panel.
- **A kind**, for the panel's groups: the commander; a factory (a structure with a menu) or a
  builder (a mobile unit with a menu), a menu counted without its upgrades, so a tower whose menu
  is its own upgrade is a defense; economy (a structure that extracts or makes a resource, armed
  or not, or stores one), defense (armed), support; land, air, sea; upgrade.
- **The tier**: the category's `LEVELn` where the mod writes one, else one more than the builders
  crossed on the walk from the commander, at most 4.
- **The cards** are the commander and every builder and factory; a card's parent is the nearest
  card up the `first` chain. **A card's icons** (`cardIcons`) are its whole menu, its builds in
  menu order then its upgrades: every unit it can build, cards and units another builder reached
  first included, so one card answers what its builder can build: a constructor's card shows the
  buildings the commander reaches first too. The footer still counts what it is the first to reach (`N new`) and
  the rest (`also built elsewhere`). **Upgradable** is a unit with upgrades, or whose description says it
  is (Escalation writes "(Upgradable)" on units its labs' upgrades act on); an upgrade never is.

**The layout** (`layout`). A card is 118 units wide, its columns 150 apart, its height a function
of its icon count alone -- a 30-unit header (the build picture, the title, the description and the
kind, each one line, clipped), the icons 13 units square, 8 a row, a 9-unit footer -- so the layout
is exact before anything is drawn. A tidy tree: each childless card takes the next row, a parent is
centred over its children but never above the cursor, and one cursor runs down the whole tree,
every card starting at or below it and moving it past its own bottom plus `GAP` (6 units). That is
the invariant: two cards of one column are at least `GAP` apart, whatever the fonts.

**The look** is the research tree's prototype's (the throwaway `tools/wiki/techtree-prototype/`,
last at commit `3b92ed28`), its CSS pixels halved (its card 236 px to our 118 units): a card with
2-unit rounded corners, a soft shadow (`0 1u 3u #0008`), a half-unit rim and a black line under the
header, the selected card a one-unit halo outside its rim; an edge the cubic from the parent's
right edge to the child's left at the headers' middles, its handles at the midpoint's x (an
S-curve), an "also built by" edge dashed; the stage a dot grid every 16 window units, fixed to the
canvas while the tree pans and zooms over it. Each shape is one op the HUD shader draws per pixel:
a rounded rectangle is a `HOP_SOLID` with its corner radius (`HOP_RADIUS`; the `RRECT` mode), the
shadow a `HOPF_DROP` box with the same radius -- the sharp box blurred and kept outside the
rounded one, a little heavier at the corners than the canvas's blur of the rounded shape; an
edge is one `HOP_CURVE`, a strip the vertex stage lays along the cubic in `HUD_CURVE_SEG` (24)
pieces and the fragment stage strokes with butt ends and, for an "also built by" edge, dashes 2
units on and 2 off from its start, as the canvas's `setLineDash` does, at any zoom; and the dot
grid is one `HOP_GRID` over the canvas. So the tree's ops are bounded by its cards and edges,
whatever the zoom or the window: `techcheck`'s budget case, every card at the game's stage size
and the most zoom (so every line of text is drawn) with every link, the commander picked and the
unit on the most cards picked (each of its icons ringed), is 2 848 ops and 5 182 bytes
of text at most (TA Twilight, MEASURED 2026-12-08), of the stage's 16 384 ops, and the device's
copy of it (`tagpu_vk_hud.c` `TREE_MAXINST`, `TREE_MAXBATCH`) at most 7 761 quads of 16 384 and
268 batches of 1 024 (Escalation), counted by `tagpu_huddraw.c`'s rules -- a ring four quads, a
text one a code point, any other op one; a fill joins the run before it -- and failed past either. A dimmed card
(opacity 0.28, the prototype's) has its frame drawn in opaque colours mixed with the stage, so its
overlapping shapes fade as one layer; an edge under a dimmed card is hidden rather than seen
through it, and its pictures and text are drawn at the opacity, so a picture over its black
square is a little darker than the prototype's. The pan is a whole-pixel shift of the tree drawn at
its zoom (a point rounded at the zoom, the camera's offset rounded on its own) and every card is
drawn whatever the pan, so the tree's ops change only with the zoom, the pick, All links and the
canvas; the game keeps their instances on the device and moves them by the pan
([the plan](hud-on-device-plan.html), D2). The faces are the HUD's (the
prototype's description and footer were the browser's system face), so those two lines read
narrower than the prototype's.

Every rectangle's corners are rounded to canvas pixels and a line one pixel wide sits on a pixel's
centre, so rims stay one crisp line at any zoom; a picture is drawn nearest-neighbour at its own
size or larger and filtered at high quality smaller; a text line under 6 canvas pixels is left out
rather than drawn as a smear, so a zoomed-out tree shows pictures, rims and icons alone. In the
mockup the stage's canvas is the chosen resolution's pixels, so `res=1920x1080` on a 4K screen is
shown stretched and soft; `res=` the screen's own shows what the game would draw.

**The panel.** The unit's picture, name, description and flags; its model in 3D (`unitview.js`):
the pack's mesh posed by the unit's own COB script through the wiki's COB host (`serve.py`, the C
the DLL's wiki runs), lit by face, turning until dragged (a drag turns the Turn button off). It
draws as the game's unit pass does: back faces culled (the engine paints only a face that runs
clockwise on its screen; in the pack's model space that is a face wound counter-clockwise seen from
outside, MEASURED 2026-11-16 in 262 of stock's 266 models), and a textured quad mapped per pixel
through the inverse bilinear map of `tagpu_native.c` `taQuadST` from the pack's quad stream, not as
two triangles; the actions its FBI allows, each the
engine's own call -- Walk (`StartMoving`, `MoveRate1` / `StopMoving`), Aim (`AimPrimary` with a
heading stepped every 45 ticks), Fire (`FirePrimary`, `Shot1`), Build (`StartBuilding` /
`StopBuilding`), On / off (the state setter), Take off -- and Reset. An upgrade has no body of its
own (Escalation's ARMHLT_UPGRADE shows only its empty base once Create has run, MEASURED
2026-11-16; its abilities have no faces at all), so the panel shows the builder it is built onto and
says so. Then its figures and its Weapons, the walk to it, who builds it, its upgrades and what it
builds, by kind; each a chip that picks its unit and brings its card to the stage's middle.

**The Weapons section** (`weapons.js`) is a card for each slot that fires: its slot (`W1`..`W3`)
and name; four big figures -- Damage (Stun, in seconds, for a paralyser; Covers, its coverage, for
an interceptor), DPS (damage × burst ÷ reload, none for an interceptor or a paralyser), Range and
Reload; its traits, each a key of its own TDF section (*Intercepts missiles*, *Paralyses*, *Manual
fire*, *Stockpiled*, *Anti-air*, *Vertical launch*, *Homing*, ...; *Fixed aim* when it has no
turret, *Burst ×N*); what a shot costs; the categories it holds fire on (the FBI's
`BadTargetCategory` and the slot's own); its details folded under *+ More* (reload, burst, area,
edge damage, speed, turn rate, flight time, aim tolerance, inaccuracy, spray, the chance to start
fires); and the damage it deals to particular units, from its `[DAMAGE]` section: a damage four or
more units share is a row of its own -- the figure, its ratio to the default, how many units, the
first six chips and how many more -- and the rest one row of chips, each labelled with its damage. A
unit of another side is a faded chip that picks nothing. Then the unit's markers (below) and its
explosions: ExplodeAs, SelfDestructAs, and the share of damage it takes closed (DamageModifier).
Every card is folded again when another unit is picked. The figures are read as the engine reads
a TDF number (`strtod`); an angle is in the engine's 65536 to a turn [INFERRED for tolerance,
accuracy and sprayangle]. The
walk's chips are joined by `»`, and a chip's label too long for it is cut to the most characters
that fit with three periods (`chipCut`): the HUD faces have neither `›` nor `…` (nor the card's
clip, which cuts with three periods too).

**In the game.** `tagpu_wikidata.c` reads `"frame": "techtree"` (`WIKIENTRY.techtree`) as a page entry
with no demos, refusing one with demos (`tagpu_wikidata_entry`), and the window gives it the
theatre (`tagpu_wikilay.c` `theatre`) with the tree's row: the tree's title (*ARM · 132 units · 22
builders and factories*, wiki.js `drawTech`) and Fit, −, +, All links and About (`tech_controls`),
the demo controls left out. The plan and what is left: [the plan](ingame-wiki-techtree-plan.html).

- **The data** is read from the running mod by the wiki's loader thread after the 3D arena
  (`tagpu_wikitech_load`, `tagpu_wikiasset.c`) and published immutable, never freed
  (`tagpu_wikitech_get`, the sidebar's publication). `of_engine` maps the engine's side index,
  which is the side's in `sidedata.tdf`, to the tree's side; a side the load refused maps to -1 and
  the first side is shown, as wiki.js `techSide` falls back.
- **The models** of every unit of the tree are read after it by the same thread, into an arena of
  their own (`tagpu_wikitech3d_load`, `tagpu_wikitech3d_get`): each unit's FBI, model, script,
  hides and posed order, and the textures its faces name, as the 3D load reads a stage's unit
  types, `unit[i]` the tree's unit `i`. A model with a piece past the bake's bounds (4 096
  vertices, 512 faces: `tagpu_posebake.c`, which the game's unit pass applies) is refused whole.
  MEASURED 2026-11-17 by `wikiassettest tech3d`: stock 266 units in 6.2 MB and 152 ms, ProTA 298
  in 7.4 MB, TA Twilight 486 in 12.5 MB, TA Zero 210 in 13.2 MB, Total Mayhem 473 in 14.2 MB,
  TA Escalation 532 of 536 in 26.7 MB and 542 ms (ARMLIFT, CORLIFT, ARMWALK and ARMZIG refused by
  the bound); `assetcheck.py --side` pairs the models and scripts with the pack's by name.
- **The model, the layout, the fit and the hit test** are `tagpu_wikitech.c`, **the drawing**
  `tagpu_wikitechdraw.c`: pure ports of `techtree.js`. Each thread makes its own tree from the
  published block, the game thread (`tagpu_wiki.c`) to hit-test and the render thread
  (`tagpu_wikistate.c`) to draw, so neither reads the other's.
- **The view is the game thread's**: the pick, fitted or not, the camera, All links
  (`TAGPU_PK_WIKI` `tech_*`). The render thread bounds each as data, fits the tree to the canvas
  less what About or the unit's panel covers (`WIKIFRAME.cover`), and posts back the camera it drew, the zoom's floor
  and the canvas in client pixels (`TAGPU_CMD_WIKI` `tech_*`); every drag, notch and click is read
  against those, the tree the player saw. A left press on the stage that moves 4 client pixels is
  a drag, the camera following the pointer; one that does not is a click, which picks the card or
  icon under it, or nothing. A wheel notch zooms by e^0.15 (wiki.js's `exp(-deltaY · 0.0015)` at
  Chrome's 100 a notch) about the pointer, between the floor -- the fitted zoom or a fifth of 1:1,
  the smaller -- and four times 1:1. Fit fits again; − and + zoom ×0.8 and ×1.25 about the
  uncovered canvas's centre; About clears the pick.
- **The text** is in three plain styles of `art/hud/layout.json`, `tech_title` (Oswald 500),
  `tech_body` (Barlow Condensed 600) and `tech_label` (Oswald 500), measured by
  `tagpu_hudtext_width`; the mockup draws its cards in the same faces (`wiki.js` `techFont`), so
  the one-line clips fall where the game's do, each cut with three periods.
- **The unit's panel** is the page's (`tagpu_wikilay.c` `unit_panel`), in About's place and the
  page's top layer, never with About, and built after the window's controls so that nothing it
  holds can take their room in the frame's bounds. Its box (and About's) is at most
  `theatre.about_max` units wide (400, the mockup's `max-width`), so a row holds at most 12
  chips at any aspect and the page's hits (`WIKI_MAXHOT`, 448) hold every control a frame can
  show; `wikilaycheck.py --check-only` builds every unit's panel of every setup, at every scroll
  and on screens from 4:3 to 48:9 and 4K, every weapon card unfolded, and measures the most a frame
  took (MEASURED 2026-12-09, 17 754 frames: 95 hits, 508 ops of 4096, 159 runs of 2048, 2128 text
  bytes of 32 768, 37 opacity groups of 128). A press on its padding, which has no
  control, is not the tree's (`tech_down` takes only the uncovered canvas). The figures are set
  as `toFixed` sets them, from the double's exact value (`js_fixed`), and the amounts as
  `toLocaleString('en')`. The render thread hands the layout its own tree and the
  pick bounded by its walk (`WIKIPAGE.tech`, `tech_sel`), and the layout sets wiki.js
  `techPanel`'s column -- the header, the view's rect and its actions, the figures' grid, the
  Weapons section (`unit_weapons`), the walk, the builders, the upgrades and the builds by kind -- scrolling as one panel
  (`scroll:unit`, the fourth `TAGPU_WIKI_NSCROLL`). Its pictures are `HOP_PIC` ops of the tree's
  sheet on the page's list (`ui_pic`); a chip's label is in its own style, `unit_chip` (the body
  text's face at 0.85 of its size, role `chip`). A chip (`unit:<order>`) picks its unit and
  centres its card in the uncovered canvas at no less than 1:1 (`tech_pick_chip`), read on the
  side the frame drew; the close button (`uclose`) closes it, and it opens at its top again. The
  view's rect (`uview`) is the dark ground the 3D view will draw in, and the actions
  (`act:<label>`) are laid out and inert: both are T4's.
- **The Weapons section in the game** is `weapons.js` rule for rule (`tagpu_wikilay.c` `wp_read`,
  `wp_card`, `unit_weapons`), from the tech load's weapons (`WIKITECH.weap`, each a unit's slot or
  death by its section: the figures, the trait bits `WTW_*` in `TRAITS` order, the damage list
  `vs`) and the unit's `aims`, `badtarget`, `armour` and `death`. Its texts are three roles of
  their own beside `text` (art/wiki/layout.json: `weapon`, the card's slot and name; `figure` and
  `figure_label`, the big figures), and its figures are formatted as `weapons.js` formats them:
  `toFixed` from the double's exact value, `toLocaleString('en')`'s commas, thousands as `k`, a
  missing figure U+2212 (the faces have no en dash). A card's *+ More* (`wfold:<slot>`) toggles its
  bit in the game thread's `s_tmore`, which a new pick clears; the packet carries it
  (`TAGPU_PK_WIKI.tech_more`) to the page (`WIKIPAGE.tech_more`). A chip of the damage list is the
  panel's chip (`chip_of`) of any unit of the tree, picking its unit when it is on the side's walk,
  else faded and inert. A frame holds 128 opacity groups (`HUD_MAXGRP`), so every faded element
  opens its group only where the panel's clip shows it (`fade_begin`), and the elements of one row
  that do not overlap -- the flags, a list's names, a row's chips of another side -- share one.
- **The pictures** are a sheet of their own (`HUD_TEX_TECH`, 2048 × 2048 RGBA8): the side's
  pictures, then those of the other sides' units its weapons' damage lists name (the Weapons
  section's faded chips), each set through the tree's palette, its colour key transparent,
  shelf-packed tallest first, the side's own packed before the others' so a sheet too full for
  them all leaves out only the others', with
  their edge texels repeated one texel out, so a filtered draw clamps at a picture's edge as
  `drawImage` does. `HOP_PIC` draws one nearest, or filtered (the glyphs' sampler, no mips) when it
  is drawn smaller than itself. The sheet is larger than a frame slot's staging (2 MB), so
  `tagpu_vk_hud.c` sends a new one in bands of whole rows, as many as the staging holds, and hides
  its pictures until the last band is on the device. MEASURED 2026-11-17 over the six setups'
  trees: Escalation's sides use 916 of the 2048 rows (274 and 271 pictures, four bands), Total
  Mayhem's 656 and 592, TA Twilight's 560, stock's and ProTA's 362, TA Zero's 230. With the
  other sides' units the damage lists name, packed the same way from the packs' picture sizes
  (2026-12-09): Escalation 1436 and 1830 (CORE's 271 own and 253 others), Total Mayhem 1182 and
  1118, TA Twilight 1054, ProTA 692, stock 658 and 526, TA Zero 526; no picture left off.
- **The checks.** `tools/wiki/techcheck.mjs` pairs the drawing and the hit test with
  `techtree.js` call for op over every setup's pack (four cameras and selections a side, every
  card's centre, corner and first icon), measured in the game's faces; `assetcheck.py --side`
  pairs the data with `gfx.py`'s pack and the model and layout with `techtree.js`;
  `wikilaycheck.py`'s tech tree cases pair the window, ten of them with a unit's panel open (a
  commander, a factory, an Escalation upgrade and the tower it upgrades, a TA Zero flier, a Total
  Mayhem ship scrolled to its end, an Escalation builder at 21:9, and three Weapons sections: the
  Annihilator's card unfolded with its Range Ring marker, its explosions and its armour, the EMP
  launcher's stun and its damage list, the Core Tron's list of units of either side at 4:3): every
  box, line, picture and control, the panel's tree made
  from the same pack (`tests/techpack.h`); `wiki_regression.py techtree` plays it in the game:
  the open on the tree, fitted, a click that picks, a drag, a notch about the pointer and a click
  on the zoomed tree, the panel a pick opens with a chip, the wheel and its close, Fit, All links
  and About narrowing the fit, and the commander's first weapon card unfolded by its More and
  folded again by the close; and `tools/wiki/treecheck.py` holds the lane's two shots of the
  fitted tree, with and without every link, to the mockup's canvas at the same camera, pixel for
  pixel -- the shader's rounded boxes, curves, dashes and grid against Chrome's paths. MEASURED
  2026-11-17 at 1920 x 1080, stock: 0.76 and 0.80 levels apart on average, 0.4 % of the canvas more
  than 48 apart, most of it the cards' shrunken pictures and the text.

- **The unit's view** is the game thread's (`tagpu_wiki.c`, THE TECH TREE'S UNIT VIEW): the
  panel's unit -- an upgrade's first builder -- runs its own COB script on a host of its own, made
  from the published models once their answer is known (`tagpu_wikitech3d_get`) and again at
  Reset, a slice a tick at 30 ticks a second; the actions are `unitview.js`'s calls on it, each
  toggled one drawn pressed (`WIKIPAGE.tech_act`); a drag on the view turns the orbit camera and
  stops Turn, a notch moves it in; the packet carries what the view shows (`tv_*`: the unit, the
  host's serial, the toggles, the camera, the script's pose). `wiki_regression.py techtree` (tt8)
  plays it: the commander's 15 pieces posed, Walk moving them, Reset, a drag and a notch.

- **The unit's picture** is the render thread's, drawn by a pipeline of its own, because the
  game's unit pass draws only the engine's fixed projection: `tagpu_wikiview.c` bakes the body's
  model with the wiki's bake, poses it by the packet's pieces (the stage's composition, facing the
  identity) or at rest, and lays its triangles out in the engine's held axes -- the mockup's posed
  space, into which `unitview.js` takes its rest pose too -- and `tagpu_vk_wikiview.c` draws them
  under `unitview.js`'s camera into a target twice the view's size each way, then composites it
  into the view, scissored to the panel, under the page's note (the page's top layer is drawn in
  two around it). The program is the mockup's: perspective of 0.9 radians, depth tested, back
  faces culled, a textured quad mapped per pixel (`taQuadST`), the colour lit by the face's own
  normal (0.45 + 0.65 n·L). The atlas is the wiki's unit atlas, of which the view keeps its own
  copy: the stage's unit pass uploads only on frames that draw a stage, and this entry has none.
  The note is `unitview.js`'s: loading, the hint while the script runs, the rest pose with no
  script, no model, and nothing to draw when the pose hides every piece with faces. (tt8) checks
  the commander's picture is drawn (`wikiview:`'s vertices) and grabs it with `--shots`; (tt9)
  grabs ARMCV's and ARMSOLAR's with Turn off, and `tools/wiki/viewcheck.py` holds each to the
  mockup's at the same camera -- the silhouettes at least 0.90 of their union, the colour at most
  20 apart. The camera is fitted on the rest pose less the faces the bake collapses, which the
  mockup's pack does not hold.

## The data format

### `art/wiki/tree.json`

```json
{ "format": 1,
  "tree": [ { "title": "Quality of Life", "children": [
              { "title": "Building", "children": [ { "entry": "quickbuild" } ] } ] } ] }
```

A node is a category (`title`, `children`) or a leaf (`entry`, the id of `entries/<id>.json`).

### `art/wiki/entries/<id>.json`

```json
{ "format": 2, "id": "quickbuild",
  "title": "Quick Build: Resource Extractors",
  "subtitle": "…",
  "text": ["paragraph", "…"],
  "lockedIn": ["escalation", "tazero", "unknown"],
  "units": { "ARMMEX": { "cast": "mex", "footprint": [3, 3], "extracts": 0.001, "…": "…", "from": "ARMMEX.fbi" } },
  "scenes": { "green": { "…": "the map a demo starts from" }, "metal": { "…": "another" } },
  "demos": [ { "id": "snap", "title": "Snap onto the deposit",
               "scene": { "…": "additions to the scene it plays on" },
               "inputs": [ { "at": 0, "move": [120, 80] }, { "at": 30, "down": "order" },
                           { "at": 32, "up": "order" }, { "at": 30, "caption": "{order} the {mex}…" } ],
               "end": 240 } ] }
```

- **`"frame"`** is absent (a page entry), `"game"` (a game entry, below) or `"techtree"`: the tech
  tree entry, a page entry with no demos whose stage is the running mod's build tree. A text entry
  carries no `frame` but that one, and a tech tree entry with demos is refused
  (`tagpu_wikidata.c` `tagpu_wikidata_entry`).
- **Time is in simulation ticks**, 30 a second, so a demo plays the same at any frame rate and the
  game's version can be compared tick by tick.
- **Positions are world units** (a cell is 16), the game's own.
- **Keys and buttons**: `shift`, `alt`, `ctrl`, `z`, `x`, `lmb`, `rmb`, and the actions `select`,
  `order` and `cancel`, which the simulation turns into a button by the Interface Type (*Casts,
  tokens and actions in the data*, above). A `z` or `x` down steps again while the key is held, as
  an auto-repeat does.
- **A unit's `cast`** is one of the ten casts, required, and no two units of an entry share one --
  in a game entry, no two of one side: the rival's types and the player's are two sets.
  `"vent": true` makes every footprint cell a G cell; an optional `"g": [[dx, dz], …]` lists the
  G cells when they are fewer (no entry needs it). A unit with G cells and a footprint past 16
  cells a side is refused.
- **Text** -- the title, subtitle, paragraphs, demo titles and captions -- names units by cast
  tokens and buttons by `{order}`, `{select}` and `{cancel}` (above); any other `{…}` is refused.
- **`{ "build": "ARMMEX" }`** arms a building (the manual placement mode). With the sidebar on it
  is the cursor's trip to the button (*The rules*, above), and the loader refuses a
  demo that breaks the trip's data rule (`tagpu_wikidata_trips`): the build names a type; nothing but a caption stands in its trip,
  the ticks (t, t + 90), nor after it in tick t; the demo lasts the whole trip; and the left button
  is up when it starts. Without the sidebar it arms at once, and `{ "build": null }` leaves the
  mode.
- **A wait, `{ "at": t, "until": "idle", "max": m }`**, holds the demo's clock at `t` until no unit
  of the player's holds a build or a reclaim order, at most `m` ticks (an integer, 1 to 3600);
  past that the demo stops, stalled, and the check names it. **`"until": "arrived"`** holds it
  instead until no unit of the player's holds a move order: each reached its place or stopped
  close by it. A demo waits on the state its next input needs rather than timing that input to a
  walk, whose length the units and buildings in the way decide ([below](#how-units-move)).
  **`"until": "built"`**, the demo's k-th such wait, holds once k buildings of the player's have
  been finished in the demo -- a count, so a building finished before the wait counts too, and a
  fast mod's builder never leaves a wait with nothing left to finish. The states are
  `WIKI_UNTIL_IDLE` 1, `WIKI_UNTIL_ARRIVED` 2 and `WIKI_UNTIL_BUILT` 3. A wait
  carries no other key, and no other input shares its tick; the loader refuses a demo that
  breaks either. Every later input, trip and the demo's `end` count the clock's ticks, which stand
  still during a wait (*The units' scripts*, below).
- **A demo's `sidebar`**, a boolean, is optional: absent, the sidebar is shown when the scene gives
  the player a mobile builder. No demo sets it today.
- **A unit's `canstop`** (a boolean, or a number whose integer part's bit 0 counts) is the FBI key; absent, it is 0, as the
  engine's FBI reader defaults it. The entries give it to ARMCK, ARMACK, ARMPW and ARMLLT.
- **A unit's `armed`** (a boolean, or a number whose integer part's bit 0 counts; a casting's must
  be an integer) is 1 when any weapon slot of the unit's FBI names a weapon -- `weapon1` to
  `weapon16`, the engine's three and Impure's extra ones -- and is read by the stage's Alt box
  alone; absent, it is 0. The entries give it to ARMPW, ARMLLT, ARMCOM, CORAK and CORCOM, and the
  castings carry it for every cast (`gfx.py` `unit_record`, `tagpu_wikiasset.c` `fbi_armed`,
  `casting-fixture.json`). [INFERRED] that a named slot is a weapon the unit fires: a slot naming
  a weapon no `weapons\*.tdf` defines is counted too.
- **A unit's `activatewhenbuilt`** (a boolean, or a number whose integer part's bit 0 counts; a
  casting's must be an integer) is the FBI key, def `+0x241` bit 18; absent, it is 0. A structure
  finished, or made whole in a scene, with it set is switched on: its script's `Activate` runs
  (`0x41B9A6`, `0x48612F`). The entries give it to ARMMEX, ARMMOHO, ARMGEO and ARMSOLAR, and the
  castings carry it for every cast (`gfx.py`, `tagpu_wikiasset.c`, `casting-fixture.json`).
- **The scenes**: an entry's `scenes` names one or more, in order, and a demo plays on the one its
  `"on"` names, the first when it names none (Quick Build's *Metal maps* is `"on": "metal"`); Try
  it yourself starts from the demo's scene. A name is 1 to 16 of `a`–`z` and `0`–`9`, a letter
  first, and is the stage's: each scene has its own ground,
  `art/wiki/stage/<entry>.<scene>.json` (below). Every scene's map is the
  first one's size, so the stage keeps one size from demo to demo; the loader refuses an entry
  that breaks a rule of this bullet, a demo `on` no scene of the entry, and an entry that is not
  format 2 (`tagpu_wikidata_entry`).
- **A scene**: the map's size in cells, its `surfaceMetal`, its metal as rectangles of a value,
  its vents, its fog rectangles (`grey` or `black`), the units (type, owner, position, finished or
  not, and optionally move orders and a `facing`), which are selected, its `features` and the
  reclaim sweep's `kind` (`metal`, `energy` or `all`, the last when absent).
- **An entry's `features`** names the feature types its scenes place, each with its `footprint`
  (1 to 16 cells a side), `metal`, `energy` (0 to 10^7, 0 when absent), `height`, `blocking`,
  `reclaimable` and the TDF it was read from; **a scene's `features`** places them, each
  `{ "id", "name", "at": [cx, cz] }` at its anchor cell, at most 256; the simulation refuses one
  off the map, on another feature or under a structure (`tagpu_wikidata.c` `scene_feat` and the scene's
  layout in `tagpu_wikisim_init`), and `stagemap.py check` refuses one on a deposit's patch, whose feature the stage
  draws there, and a demo that adds one, since the stage's ground is the scene's. A blocking
  feature is a body the units walk round and a site refuses.
- **`{ "reclaim": true }`** arms reclaim through RECLAIM, the cursor's trip to the button as a
  build's is (`tagpu_wikisim.c` `plan_reclaim`, the ORDERS tab first when the page shown has no RECLAIM),
  with the build trip's data rule; without the sidebar it arms at once. **`{ "pick": "metal" }`**
  clicks the popup's row of that kind, a trip of `PICK` 60 ticks there and back with its own data
  rule; without the sidebar it sets the kind at once. **`{ "down": "e" }`** presses E. `"facing": [x, z]` is
  any vector with a length, normalised on load; without it a unit faces `(0, 1)`, and a building
  faces `(0, 1)` whatever it gives.
- **A text entry** is a page entry whose `demos` is absent or an empty list: its page is its title,
  subtitle, badge and text and no stage ([*The page*](#the-page)). It carries no `frame`, `scenes`,
  `units`, `features` or `pace`, since the asset loader and the pack builders read every entry's
  scenes and units; a `demos` present and not a list refuses any entry. The loader refuses with these
  words (`tagpu_wikidata_entry`): `has demos that are not a list`,
  `is a text entry with a frame`, `… with scenes`, `… with units`, `… with features`,
  `… with a pace`. The DLL's loader reads only a text entry's strings, so its `scenes`, `demo`, defs
  and features stay empty, and `nscene == 0` is the bound the stage-side readers test.
- **A game entry**, `"frame": "game"` (any other value refuses the entry), is played as a replay
  of a small game on the theatre's whole game frame ([below](#the-game-frame-on-the-stage-the-replay-entries)).
  The loader (`tagpu_wikidata.c`) refuses one that breaks
  these rules:
    - **no `pace`**;
    - **every scene carries `seats`**: 1 to 4 (`WIKI_SEATS`) objects `{name, metal, energy}`, the
      seat its index, the name 1 to 31 bytes with no `{` (HUDSEAT's name field), metal and energy
      the starting storage, integers 200 to 10 000 as the skirmish settings allow; every unit's
      `owner` (0 when absent) is one of them. A page entry's scenes and every demo's scene carry no
      `seats`;
    - **a unit may carry `rival`** (it is the opponent's: cast by the opponent's casting, the first
      layout side of the running mod other than the player's, `WIKISIMCTX.rival`) and **`corpse`**
      (a row of the entry's `features`, its wreck) only in a game entry; any entry's unit may carry
      the economy's figures (`buildCostMetal`, `buildCostEnergy`, `metalMake`, `metalStorage`,
      `energyStorage`, each finite and at least 0, and `energyUse` below 10^7 in magnitude);
    - **each demo carries `game`**, the recording's game script: `{ "end": n, "inputs": [...],
      "sidebar": bool }`, `end` an integer 1 to 5400 (`WIKI_GAME_END_MAX`, three minutes), and no
      demo-level `sidebar`; a page entry's demo carries no `game`. The game script's inputs are
      the existing kinds on **game time**, with no caption and no wait (nothing may hold game
      time), an optional `"seat"`, the seat whose cursor the input moves (0 when absent), and
      **`{ "at": t, "kill": "<id>" }`**, alone on its input but for an optional **`"by"`** (the
      killer, a seat of the scene: the stats' kills),
      naming a unit of the merged scene by its explicit id, each at most once, at most 64 kills
      (`WIKI_GAME_KILLS`), at or before `end`;
    - **a demo's own `inputs` are the viewer's**, on **demo time**: captions, `{ "until":
      "seeked", "max": m }` (the clock held until a seek has ended, at most m ticks, alone on its
      tick), and `{ "hud": "<control>" }`, a press of the replay HUD's `play`, `speed`, `rew`,
      `fwd`, `bookmark`, `leave`, `leave:no` or `track` (a live entry's, the live HUD's: below)
      -- the track with `"to"` (a game tick, 0 to
      the game's end) and optionally `"drag"` and `"over"` together, a drag to that tick over that
      many ticks (a takeover entry's also the Take over set: below). `leave:yes` is the player's,
      never a demo's. Each press is the viewer's cursor's
      trip to the control, pressed at `HUD_DOWN` and released at `HUD_UP` (the popup pick's trip
      without its glide back), and no press or wait stands inside another press's trip;
    - **in the merged scene** no feature's id (`f<k + 1>` when it has none) is a unit's explicit id,
      since a unit's wreck takes its id, and the features and the kills together are at most
      `WIKI_FEATS_MAX`, the table a wreck joins;
    - **the first scene makes a frame the replay HUD fits**, 3 Wg ≥ 4 Hg (960 units): Wg is
      128 + 16 w and Hg is taken at its largest, the map grown beside the deepest column there can
      be (`WIKI_SIDE_ROWS`) and both bars, so the bound holds beside every layout's column
      (`tagpu_wikidata_frame_fits`; at 48 rows or fewer it needs 62 cells).
      Watching's scene is 64 × 30;
    - **the seat rule** (`tagpu_wikidata.c` `seat_ok`): a game input's,
      a fork part's and a kept fork's `seat` is an integer, one of the scene's seats, and **a seat
      other than 0 only in a game whose `sidebar` is false**: the column -- its router, gadgets,
      capture and trips -- is seat 0's, and an absent sidebar may be on (an over-approximation;
      `tagpu_wikisim_init` refuses a column beside another seat's input as well). "…seat N: the
      column is seat 0's, so a game whose sidebar is not false gives no other seat an input". Each
      seat's mouse buttons are held to the press-and-release rule on their own (`resolve`,
      `tagpu_wikidata_buttons`: a press of a button the seat holds, or a release of one it does not,
      refuses with the tick and the seat).
- **A live entry**, `"live": true` on a game entry, plays its demos as a live skirmish with the
  rewind ([above](#a-live-entry-the-rewind-on-a-live-skirmish)); `false` or none is a replay entry.
  `live` on any other entry, or as anything but a boolean, refuses the entry. A live demo's
  `game.inputs` are the original timeline's, seat 0's recorded play and the kills, fed live while
  the rewind is idle. The loader (`tagpu_wikidata.c`)
  refuses a live entry that breaks these rules:
    - **the controls**: a live entry's viewer presses the live HUD's `rewind`, `rew`, `fwd`, `track`,
      `live_play` or `live_now` (`LIVE_CONTROLS`, `tagpu_wikidata_hud_presses`), a replay entry's
      the replay HUD's eight; a control of the other set is refused ("…no control a live demo
      presses", "…a replay demo presses"). The enum, `tagpu_wikidata.c`'s names and `WIKI_HUD_*` in
      one order: 0 `play`, 1 `speed`, 2 `rew`, 3 `fwd`, 4 `track`, 5 `bookmark`, 6 `leave`, 7
      `leave:no`, **8 `rewind`, 9 `live_play`, 10 `live_now`**, then the Take over set (below), 11 to
      17, then the Players set (below), 18 to 27; `WIKI_NHUD` is 28, and the player's alone in Try
      it follow it: `leave:yes` 28 and a team row's `fold` 29. `rew`, `fwd` and `track` are shared and act as the live HUD's on a
      live entry; `track`'s `to` is a game tick, which the replay clamps to the rewind's span.
    - **a demo's `forks`**, a live or a takeover entry's demo's only: a list of at most 8 parts
      (`WIKI_DEMO_FORKS`), each `{ "id", "from", "parent", "inputs" }` with an optional `"seat"`
      (the seat its fork is played as, 0 when absent, by the seat rule), the game inputs the
      viewer's fork of that id goes on with. `id` an integer 1 to `RECR_TIMELINES` − 1 (63, the
      recorder's own bound, `tagpu/ddraw/inc/tagpu_recrules.h`), no two parts of one id; `from` an
      integer 2 to `game.end` (no fork starts at the original's first tick); `parent` 0 to `id` − 1
      (a parent is made before its child: ids only grow); `inputs` game inputs as the game script's
      (no caption or wait, any seat by the seat rule, a kill `{at, kill}` alone naming a unit of the merged scene,
      once in the part, at most 64), each at `from` to `game.end`; and the scene's features with
      every kill of the game script and of every part within `WIKI_FEATS_MAX`. At run time a fork
      the viewer makes with no part of its id, or whose R, parent or seat is not its part's `from`,
      `parent` or `seat`, fails the replay, and so does a part the fork refuses (`tagpu_wikisim_fork`): one
      whose merged script presses a button a seat holds or lets go of one it does not -- the taken
      seat starting from nothing held, every other seat from what it holds at R − 1 -- or breaks the
      trip's rule.
    - **the live data rule**: each build naming a type and each reclaim, in a live entry's game
      script and in every part of a live or a takeover entry, has on its own tick and before it --
      by tick, then file order, and within one input its move, then its press, then its release --
      the click of its own seat that selects its builder or reclaimer: a move, then `select`
      pressed, then `select` released; and no input is a `pick`
      (`tagpu_wikidata.c` `live_orders`). The refusal names the demo,
      the fork part and the tick. **Why**: the release can come between any two ticks, empties the
      selection an order is given from and disarms reclaim; it runs only between two ticks, so it
      cannot fall between a click and an order on one tick. A pick cannot share its reclaim's tick:
      the popup it clicks opens only when the reclaim's trip clicks RECLAIM, and the trips' rule
      keeps every other input out of that trip, so a release could always close the popup first.
      Whether the click lands on a builder or a reclaimer is the world's, which `simcheck.mjs`'s
      release sweep plays out.
- **A takeover entry**, `"takeover": true` on a game entry, plays its demos as a replay with the
  replay HUD's Take over ([above](#a-takeover-entry-take-over-a-replay)); `takeover` on any other
  entry, as anything but a boolean, or beside `"live": true` or `"players": true` refuses the entry
  ("…is a replay, a live game, a takeover's replay or a players' replay, never two"). The loader
  refuses a takeover entry that breaks these rules:
    - **every demo's game has `"sidebar": false`** (the owner's answer QA: the column is seat 0's,
      and a takeover may take any seat), so a taken seat never meets a column that is not its own;
    - **the controls**: a takeover entry's viewer presses the replay HUD's, the live HUD's and the
      **Take over set**: 11 `takeover` (Take over), 12 `takeas` (a picker row, with `"seat"`, an
      integer, one of the scene's seats), 13 `lanes` (the Forks bay), 14 `lane`, 15 `main` (Back to
      main recording), 16 `export` (a lane's Save as a replay) and 17 `delete` (its Delete), `lane`,
      `export` and `delete` with `"fork"`, an integer 1 to `RECR_TIMELINES` − 1, and the others with
      no key but `at` and `hud` (`tagpu_wikidata_hud_takeover`). A
      press of one on any other entry is refused. Which ones act depends on the mode at run time:
      the replay HUD's while watching, the live HUD's after the takeover;
    - **a demo's `kept`**, a takeover entry's demo's only: the forks the recording's file holds
      when the demo starts, as they were played, a list of at most `REC_FORK_LIMIT` (3), each
      exactly `{ "id", "from", "parent", "seat", "end", "inputs" }`: `id` k + 1 at index k;
      `parent` 0 to `id` − 1; `from` after the parent's first tick (the original's 1, a kept
      parent's `from`) and at most its `end` (the original's the game's), and a refresh of the
      parent's segment walked from that first (`tagpu_wikidata_refresh_at`, `reclossy_is_refresh`),
      since a fork starts only there; `seat` by the seat rule; `end` from `from` to the game's end;
      `inputs` game inputs at `from` to `end`; the scene's features with every kill of the game
      script, of every part and of every kept fork within `WIKI_FEATS_MAX`. The kept forks are the
      first rows after the original, so the fork the viewer makes next takes the part whose id is
      one past them. At run time a kept fork whose seat has no unit at its R − 1 fails the replay.
- **A players entry**, `"players": true` on a game entry, plays its demos as a replay with the
  replay HUD's players column and a camera ([above](#a-players-entry-players-and-the-camera));
  `players` on any other entry, or as anything but a boolean, refuses the entry, and so does it
  beside `live` or `takeover`. The loader (`tagpu_wikidata.c`) refuses a players entry that breaks these rules:
    - **`"screen": [sw, sh]`**, required on a players entry and refused on any other: the game
      screen its recordings were made on, two even integers 2 to 128 (whole 32-unit tiles), at most
      the map's size, with the map's rows at least the viewport's beside the deepest column, and the
      4:3 bound taken on the screen instead of the map (`tagpu_wikidata_screen_fits`: Wg = 128 +
      16 sw, Hg = max(16 sh + 64, the deepest column's rows)). **The map's `w` and `h` are even**:
      the sight grid is (w / 2) × (h / 2) blocks, halved truncating, so an odd map would leave its
      last column or row with no block;
    - **every demo's game has `"sidebar": false`**: every seat acts;
    - **a seat's `"camera": [x, z]`** (its view's centre at the first tick, integer world units,
      the view inside the map at the screen) and **`"team"`** (0 to 3, absent its own index; the
      seats of a team are allied to each other), both a players entry's only; a seat with no camera
      is one whose camera was not recorded;
    - **a camera input `{ "at": t, "seat": k, "camera": [x, z], "over": n }`**, a players entry's
      only, alone on its input but for `seat`: seat k's view glides from where it is at t to (x, z),
      reaching it at t + n (`over` 0 to `WIKI_GAME_END_MAX`, absent 0), each axis
      `a + trunc((b − a)(u − t) / n)` at tick u. Refused on a seat with no camera, with the view
      outside the map, after `end`, or before the end of the seat's previous glide. Neither
      simulation reads a camera input, and it counts for no input seat;
    - **THE VIEW RULE**: for every seat with a camera, at every tick from its first move to `end`,
      its cursor -- the point of its last move -- lies in its camera's view at that tick
      ("…seat N's cursor at tick T is outside its camera's view"). Every tick, not every move,
      because a camera may glide under a resting pointer, and the game records a cursor on the world
      only on its player's screen;
    - **the deaths**: at most 20 kills of one seat's units within any 62 consecutive ticks
      (`WIKI_PLAYERS_DEATHS`, `WIKI_PLAYERS_DEATH_SPAN`; "…seat N loses more than 20 units within 62
      ticks from tick T"), so the engine's cap of 20 live temporary sight records never binds an
      authored script (*A game*, below; [map.md](engine/map.html), *The temporary sight records*);
    - **the sight floor**: every type the entry defines has `sightDistance` 32 or more, since the
      engine reads before its table at radius index 0 ([map.md](engine/map.html), *The sight table
      and the stamp*). In a game over a layout's table (`tagpu_wikidata_sight_ok`), a cast a casting binds below 32 or at a radius index the table does not store is
      left unbound, and an entry's own type at an index the table does not store refuses the game;
      with no table nothing is refused and Sight lights every block;
    - **the controls**: a players entry's viewer presses the replay HUD's eight and the **Players
      set**: 18 `jump`, 19 `sight`, 20 `follow` (each with `"seat"`, one of the scene's), 21
      `cursors`, 22 `clicks`, 23 `selections`, 24 `chat`, 25 `stats`, 26 `close`, and 27 `chip` (with
      `"chip"`: `player`, `team`, or one of `art/hud/layout.json`'s window measures `metal`,
      `energy`, `units`, `army`, `kills`, `losses`, `excess`) (`tagpu_wikidata_hud_players`). A press of the set on any other entry is refused ("…a players' replay's
      control").
- **A type's sight figures**: an entry's unit may carry **`sightDistance`**, **`radarDistance`**
  and **`sonarDistance`** (the FBI's, def `+0x202`, `+0x204`, `+0x206`, each a signed word,
  −32768 to 32767) and **`modelHeight`** (def `+0x170`, 0 to 255: the integer part of the model's
  height, `0x4CB5F0`), each absent 0; the castings carry all four for every cast (`gfx.py`
  `side_casting` and `model_height`, `tagpu_wikiasset.c` `fbi_word` and `height_chain`,
  `tools/wiki/casting-fixture.json`), and only a players game reads them. The other replay entries'
  types and the fixture's identity and unbound castings carry the stock figures too, so a players
  game on them binds every cast (without them every identity cast fell below the floor).
- **The ground's grid**: the map's size and every fog rectangle are whole tiles, even numbers of
  cells, because the stage's ground is drawn in the map's 32-unit tiles and its fog in the engine's
  32-unit blocks. A scene has no broad metal rectangle (one that touches both opposite edges of the
  map on an axis): no ground draws one, and a metal map is a scene of its own whose `surfaceMetal` is
  its ground. A demo adds no metal, vent or fog: the stage's ground is the scene's. `stagemap.py
  check` refuses all three.

### `art/wiki/stage/<entry>.<scene>.json`

The stage's ground for one scene of an entry, by reference to the player's own files; written by
`tools/wiki/stagemap.py build`, never by hand.

```json
{ "format": 2, "entry": "quickbuild", "scene": "green",
  "cells": [40, 48],
  "sources": [ { "map": "maps\\evad river confluence.tnt", "tiles": 3098 } ],
  "tileset": [ [0, 0, "fd32b023"], [0, 1, "b69db994"], "…" ],
  "tilemap": [ 0, 1, 2, 3, 0, 1, 2, 3, "…" ],
  "features": [ { "name": "rockmetal3", "cell": [14, 16] },
                { "name": "greenvent01", "cell": [28, 9] },
                { "name": "smudge04", "cell": [5, 7] }, "…" ] }
```

- **`cells`** is the ground: the scene's columns and always 48 rows (`GROUND_ROWS`, the 768-row
  deepest column over 16), whatever the scene's rows; **`tilemap`** is `cells / 2` tiles a side,
  row-major, each an index into `tileset`. A stage's map takes the ground's top rows -- the scene's,
  or as many as it grew to beside the column -- and a feature whose footprint ends below the map's
  last row is not on that map (`gfx.js` `Stage`, `tagpu_wikiscene_ground`).
- **A `tileset` row** is `[source, tile index in that TNT, FNV-1a 32 of the tile's 1024 bytes]`,
  and a **source**'s `tiles` is its TNT's tile count. The map path is the engine's (`\` between
  components, compared without case). The hash and the count are identity checks: a map of the same
  name with other tiles is refused, never drawn as a patchwork.
- **A feature** is a TDF section name at its anchor cell, the footprint's top-left cell, as the TNT
  and LoadFeature `0x4224B0` place it; its definition comes from the first `features\*.tdf` that
  holds the section.
- **Nothing of the game is in it**: indices, names, counts and hashes only. A file opened, a tile
  read and a section found all follow the engine's precedence: loose first, then the first archive
  in mount order, the first pattern read out of the player's executable (`tools/wiki/tavfs.py`;
  [the 3D stage's plan](ingame-wiki-3d-stage-plan.html), section 5).
- **`stagemap.py build`** derives it from the scene and the recipe its name picks (the script's
  `RECIPES`: a scene's name is its world's, so `green` is greenworld in every entry). Both recipes
  draw only the base game's files. **`green`**, which both entries use:
  - **the ground is a map editor section**, greenflat01 (Cavedog's flat grass, one 4 × 4-tile
    block that joins itself edge to edge), laid from the map's top-left corner and repeated. The
    section is read from `worlds.hpi`, which the engine mounts as any `*.HPI` and no map loads, so
    each of its tiles is referenced by its index in Evad River Confluence (`totala2.hpi`), which
    holds all sixteen byte for byte. Only the author's install needs `worlds.hpi`;
  - **each deposit is the greenworld rock whose `metal=` is the deposit's value**, so the picture is
    the value: every deposit is one 3 × 3 rectangle of 86, 127, 187 or 223, the four rocks of
    `features\green\metal.tdf` (the world's water ores, in `watermetal.tdf`, repeat those values);
  - **each vent is a greenworld vent**, a different one for each;
  - **decoration breaks the section's repeat**: one smudge or scar of greenworld (they block nothing
    and hold no metal, so the simulation has nothing to learn about them) per 8 × 8 cells where one
    fits, 2 cells clear of every deposit and vent, placed by a xorshift seeded with the stage's name
    so every build writes the same file. The scene's rows are decorated first and alone, then the
    rows below them with a seed of their own, so a stage that does not grow shows exactly what the
    scene alone would.

  **`metal`**, Quick Build's *Metal maps*:
  - **the ground is a crop of a metal map**, the 40 × 48 cells of Over Crude Water (`totala2.hpi`)
    from cell (420, 370), inside its central plaza: 81 different tiles, every vertex its cells draw
    with at the plate's height of 139 (no 40 × 64 window near it is flat at that height, one reason
    the deepest column is 768 rows: [the reclaim plan](ingame-wiki-reclaim-plan.html), *Gaps open*), and no feature of the map anchored where its footprint could reach into the
    window. The build refuses a crop that is not flat or that a feature reaches, so no picture of the
    map's own expects a feature or a slope the stage does not have;
  - **decoration**: the metal world's pipe holes (`features\metal\pipes.tdf`, `totala1.hpi`: the
    ground marks a reclaimed pipe leaves, blocking nothing), one per 16 × 16 cells where one fits,
    six on this stage.

  `stagemap.py tiles <map>` lists a map's flat, featureless, tileable tiles and draws a contact
  sheet into the gitignored `tools/wiki/mockup/gfx/`.
- **`stagemap.py check`** exits 0 when every scene's description resolves on the local install —
  every map with its tile count, every tile with its hash, every feature section — fits its scene
  (each deposit's feature footprint is its metal rectangle and its `metal=` the rectangle's value,
  each vent a vent feature on its cell, every other feature one that blocks nothing, no two
  footprints overlapping, every feature inside the map, the grid of the bullet above), and is what
  `build` writes now; 1 naming each failure, 2 when it finds no install or executable.
- **A miss in the game** — no such map, another tile count, another hash, no such section — makes
  the whole ground fall back to the whitebox ([the plan](ingame-wiki-3d-stage-plan.html),
  section 3), never part of it.

### `art/wiki/side/<name>.json`: a sidebar layout

The layout the simulation and the stage run on: a fixture here, or the running mod's, which the
DLL's loader and `gfx.py --side-only` write in the same schema. `tagpu_wikilayout_check` (`tagpu_wikidata.c`) states it
and checks it, so a
layout breaking any of them is refused whole and no index read out of it addresses past the
`WIKILAYOUT` tables.

```json
{ "format": 1, "note": "…", "width": 128, "height": 480,
  "sides": [ { "name": "ARM", "prefix": "ARM", "main2": "ARMMAIN2", "gen": "ARMGEN",
               "types": { "ARMCK": { "pages": ["ARMCK1", "ARMCK2", "ARMCK3", "ARMCK4"], "orders": null } } } ],
  "screens": { "ARMCK1": { "y": 128, "w": 128, "h": 352, "gadgets": [
                 { "name": "ARMMEX", "role": "build", "unit": "ARMMEX", "rect": [4, 32, 60, 60] },
                 { "name": "ARMPREV", "role": "prev", "rect": [4, 228, 58, 20] } ] } } }
```

- **`width`** is 128, the engine's panel. **`height`** is the column's rows, the larger of 480
  (PANELSIDE) and the lowest screen's end.
- **A screen** has its row `y` in the column and its `w` (1..128) and `h`, ending by row 768,
  the composed column's texture.
- **A gadget** has a non-empty `name`, a `role` and a `rect` inside its screen, in the screen's
  pixels, and optionally `grey` and `hidden`, booleans, and `key`, its quickkey (1 to 255): the
  `quickkey=` of the button's own section in its .GUI, after the `[COMMON]` block (`ARMGEN.GUI`'s
  ARMRECLAIM has 101, `e`). The roles are `orders`, `buildtab`,
  `build`, `prev`, `next`, `stop` and `order`, as `0x41AA00` tells them apart by name. A build
  button's `unit` is its type, or `null` (greyed) when its name is no type.
- **`sides`** lists 1 to 8 sides, each with a name, its prefix, its MAIN2 and GEN screens and its
  `types`. The simulation plays the side its context names; nothing in the layout says which side
  is the player's.
- **A side's `types`** holds only the types with a page that its casting names, each with at most
  7 numbered page screens and its orders page or `null`, and at least one of the two; its pages
  are read with that side's prefix, so one type may have other pages in another side. At most 64
  over all the sides. A type's name is upper case, as the build buttons spell it (the engine
  compares names without case, `0x488B10`).
- **A mod's pack** (`gfx/side/<mod>/side.json`, gitignored) carries, beside the layout, `casting`,
  index-aligned with `sides`: per side its `commander` and `casts`, each cast's type, title,
  footprint, figures, `canstop`, `vent` and `g`, and `builds` naming casts, or `null` when unbound,
  and the rule's `report` (why each pick); and `art.panelside`, a list a side.
- **`sight`**, `{ "numtables": N, "tables": [ { "idx": i, "cells": [[dc, dr, n], …] }, … ] }`: the
  mod's `gamedata\los.tdf` as the engine's loader stores it, reduced to **count grids** -- for each
  stored radius index, every (column, row) offset of the table's four images of its lines, with the
  number of ray points on it ([map.md](engine/map.html), *The sight table and the stamp*). On the
  stage's flat ground every point passes the height test (MEASURED M0-P1), so a count grid loses
  nothing. **Only the indices the setup's types reach are stored** (the owner's answer OQ-E,
  2026-11-02), sparse by index: min(trunc(sight / 32), numtables − 1) for every cast the layout's
  castings bind and every type a players entry of the tree defines, each at least 32 (`gfx.py`
  `sight_table` and `entry_sights`, `tagpu_wikiasset.c` `sight_read`; `los.tdf` read up to 8 MB,
  `CAP_LOS`). The bounds, which a producer holds or keeps no table: `numtables` 2 to 32767 (the
  engine's signed word; 1 would give every unit index 0), at most 32 stored indices
  (`WIKI_SIGHT_IDX`), strictly increasing within 1 .. numtables − 1, every offset within 63 blocks,
  each count 1 to 255, at most 32 768 cells in all (`WIKI_SIGHT_CELLS`), cells in order by row then
  column, each once. MEASURED 2026-11-02 over the six setups (castcheck): stock 9 tables, indices 3,
  6, 7, 8, 560 cells (the fixtures carry it, `sidepacks.py`); Mayhem 64, 3 6 7 8 9 11, 1 200; ProTA
  90, 3 6 7 8 9 11, 1 200; Twilight 94, 3 6 7 12 15 18 20 21 26 31 38, 15 212; Escalation 90, 4 6 7
  10 12 14, 1 800; TA Zero 63, 2 3 12 14 15 17 18, 3 900. Every setup keeps its table. A layout with
  no table (`numtables` 0: the file missing or breaking a bound, with a report line) lights every
  block under Sight.
- **The bounds**: at most 48 screens and 64 gadgets a screen. A name, with its terminator, fits 32
  bytes in UTF-8. A layout that names a screen that is not in `screens` is refused. `note` and any
  key not named here are ignored.

## The simulation's contract

**The specification is the C.** `tagpu/ddraw/src/tagpu_wikisim.c` over the shared simulation core
(`tasim_*.c`, [the shared core](impai/shared-core.html)), the loader `tagpu_wikidata.c` and the
COB host `tagpu_wikicob.c` are the wiki's simulation, and their headers and this section state
it. The DLL runs it on the game thread; the mockup and the node checks run the same sources as a
host process and ask it through one JSON protocol, so there is one simulation and no twin of it.

- **The host** is `tagpu/ddraw/tests/wikihost.c`, run as `wikitest serve`: one JSON request a line
  in, exactly one answer line out, an error being an answer (`{"error": why}`). Its ops make and
  play sims and read them back: `entry`, `layout`, `casting`, `packs` (the gfx packs the units'
  scripts and sounds come from, read by `tests/wikicobfile.h`), `new`, `input`, `step` (up to 4096
  ticks a request, with each tick's hash or `gameNow` when asked), `view`, `orders`, `hash`,
  `now`, `poses`, `notes`, `fork`, `release`, `free`, the sight's `table`, `sight` and `sighttable`, the
  loader's `text`, `scene`, `seatcam` and `fits`, the constants' `hello`, and `batch`.
  `wikihost.c`'s header is the protocol; its handles are bounded (32 of each kind, 64 sims, the
  least recently used freed past that), and `free` of a sim it no longer holds answers `{}`.
  Every line read is answered, an empty one, one holding a NUL and one past 16 MB as errors, so a
  caller waiting for an answer always gets one. **The instance:** a new host process numbers its
  handles from 1 again, so each host is started with an id of 128 random bits (`serve --instance`,
  which `hello` answers); the drop-in stamps every call with the id of the host its handles came
  from and a host refuses another id's call before it reads a handle, so a handle is never read
  by a host that did not give it -- serve.py starts a new host after one ends. **The packs' root:**
  serve.py's host reads pack files under `tools/wiki/mockup/gfx/` only (`serve --packs-root`),
  each resolved, links included, before it is read. `wikitest trace FILE` plays a file of
  requests through the same loop. `node tools/wiki/hostcheck.mjs` holds these promises offline:
  bad lines, garbage calls on live sims, the tables' evictions through the drop-in, a host
  replaced under the drop-in, and a host killed mid-answer through `hostchan.cjs` and serve.py.
- **The three builds** come from one recipe, `tools/wiki/wikibuild.mjs`, cached under
  `build/wikihost/` by a hash of what decides the executable (the compiler's `--version`, the
  flags, the SSE2 set, the recipe itself, and every source and every header `-MM` names for them),
  taken again after compiling so that a file edited meanwhile publishes nothing: `host` (gcc -O2,
  no `-march`, so no fused multiply-add), the mockup's; `asan` (AddressSanitizer and
  UndefinedBehaviorSanitizer, `float-cast-overflow` included); and `wine` (the DLL's
  `i686-w64-mingw32-gcc` with the Makefile's SSE2 flags, run under Wine), the arithmetic the game
  runs.
- **The drop-in**, `tools/wiki/mockup/simhost.js`, is the mockup's `WikiSim`: the page's calls
  become synchronous `POST /sim` requests that `tools/wiki/serve.py` relays to one `host` child
  (HTTP/1.1, kept alive, Nagle off), and node's become requests on
  `tools/wiki/hostchan.cjs`'s FIFO channel (MEASURED 2026-11-11: 15.5 µs a round trip to `host`,
  24.4 µs to `asan`; `/sim` kept alive 231 µs). A host that ends mid-answer reads as ended on
  both: `hostchan.cjs` takes any line that ends in its shell's dead marker for the end, and
  serve.py a read without its newline. Objects are sent once and named by handle after;
  the queries made between a sim's last two changes ride on the next change's answer, so a page
  that steps and draws makes one request a tick; `replay.js` runs its seeks and walks as batches
  of ticks up to the next fork (`steps`).
- **The parity** is one source in three builds. `node tools/wiki/simparity.mjs` plays every demo of
  every entry, every game, replay, fork, column, seat and sweep case and `simcheck.mjs`'s rule
  cases through the drop-in on `hostchan.cjs`'s tee of the three builds: every request goes to
  all three, and any answer that differs in its text is a difference, its first differing field
  named. Each play reads the view, every unit's orders and the state hash on every tick. The C
  replay layer (`tagpu_wikireplay.c`) is still twinned by `replay.js`, and `simparity.mjs` compares
  them demo tick by demo tick, with the recorder's rules and the constants. Every demo plays with
  the fixture's sidebar, the 768-row fixture's and none, each in eight contexts: the entry's own
  types and the `identity`, `shifted` and `unbound` castings of `tools/wiki/casting-fixture.json`,
  each at Interface Type 1 and 0, and each of those with the units' scripts and sounds and
  without when a gfx pack under `tools/wiki/mockup/gfx/` holds them. `--record DIR` keeps every
  play's per-tick hashes and `--against DIR` holds a later tree to them; the S2 record
  (`.data/impai/s2-baseline/`, 11 408 plays) was taken on the tree where `sim.js` and the C still
  ran side by side and agreed, and the host's plays equal it.

- **The context.** `tagpu_wikisim_init(…, const WIKISIMCTX* ctx, …)` takes the layout's side the
  player plays, that side's casting or none (the entry's own types), the opponent's casting
  (`rival`, read by a game entry's rival types only: *A game*, below), the Interface Type, where
  the units' scripts come from or none (`ctx->cob`, a `WIKICOBSRC`, read during init only; *The
  units' scripts*, below), and where their sounds come from or none (`ctx->snd`, a `WIKISNDSRC`: a
  type's sounds.tdf category and variant counts, read during init only; *The units' sounds*,
  below). The drop-in's `WikiSim.play(entry, demo, layout, ctx)`, `create` and `game` take it as
  `{side, casting, rival, iface, packs, scripts, sounds}`, `packs` the gfx pack folders the host
  reads both sources from and `scripts` or `sounds` false to leave one out. An absent context
  (NULL in C) is side 0, no
  casting, type 1, the interface the demos are authored in, and neither scripts nor sound. LIFETIME: the casting and the layout must outlive the simulation; in the DLL both
  lie in the published WIKISIDE block, immutable and never freed. The bound entry, the resolved
  script and the type-0 rows are [above](#the-per-mod-tutorials).
- **The hash's first step** is the tick, `done`, the side (−1 without a sidebar) and the Interface
  Type; `locked` is hashed with the sidebar off too. The captions enter it raw. Its last is the
  demo's clock, the wait, `stalled`, then 1 and the scripts' host's own hash, or 0 alone without a
  host (`tagpu_wikisim.h`, item 8), and then the nano spray: the particle count and each
  particle's x, y, z, its step, its end and its colour, in the order made, then `part_cut` and the
  waiting second bursts, each its two boxes, its due tick and its key (item 9); last, the sound:
  1 and each kind's next time, the last reply's time, the queue (each entry's kind, tick, unit,
  type and priority), the events made and the last 32 of them (tick, kind, name, category,
  variant), or 0 alone without a source (item 10).

- **Bit for bit, by construction, in every build.** The simulation visits units in creation order,
  uses no clock and no randomness, and computes on doubles with + − × ÷ and sqrt only, each rounded
  once, so the three builds agree to the bit. The DLL compiles `tagpu_wikisim.c` and the core's
  `tasim_*.c`, and `tagpu_wikidata.c`, which normalises the scenes' facings, for SSE2 (`-msse2
  -mfpmath=sse`, the stack realigned, as the game's threads align it to 4 bytes), so the wiki's
  simulation needs an SSE2 processor: built for x87, whose intermediates keep 80 bits, 1196 of the
  9298 frames differed in a last bit from the same simulation on doubles (MEASURED 2026-10-25), and
  1804 of 3720 facings normalised as the loader does (MEASURED 2026-10-26; none built for SSE2).
  The host builds take no `-march`, which would let gcc fuse a multiply and an add.
- **The heading is a vector, not an angle.** Each unit faces along a unit vector `(hx, hz)`, which
  the view carries and the state hash takes after its position. An angle would need `atan2`,
  which no standard rounds correctly, so its last bit differs between C libraries and JavaScript
  engines; the vector needs only ÷ and sqrt. Nothing draws it yet: the stage's whitebox
  (`stage.js`, `tagpu_wikistage.c`) ignores it, and `tagpu_wikistage_copy`'s by-value view does
  not carry it until the 3D stage's units do. Units turn at once, with no turn rate (the owner's
  answer of 2026-10-26, [the 3D stage's plan](ingame-wiki-3d-stage-plan.html) question 9):
  - a walk step faces along the step, `dx / d`, `dz / d`, the numbers the step itself moves by,
    and a turned step along its turn, that vector rotated by `Math.SQRT1_2` (the correctly
    rounded double the C literal names too); the tick a unit arrives, with no step, keeps the last
    one's facing;
  - a builder in range of what it builds or reclaims, its own order or a guarded unit's, faces
    that building's centre every tick it works (unchanged if it stands on the centre);
  - a building faces `(0, 1)`, toward the viewer, a scene's `facing` included: TA's default
    heading `0x8000` is the centre of the spawn's `0x8000 − BuildAngle/2 + rand(BuildAngle)`
    (`0x485A40`, cited in `tagpu_native.c` `ghost_one`), and the simulation has no randomness;
  - a mobile scene unit takes its `facing`, normalised, or `(0, 1)`.
- **Engine-free, and owned by its caller.** It reads no engine memory and names no engine address,
  so `thread-split.allow` has no line for it. Every piece of its state lives in the `WIKISIM` its
  caller owns and on the heap it owns, so a later landing runs it on whichever thread owns the
  window. The shapes and the take-off rule (`place_take_offs_one`) are `tagpu_placegeo.c`'s, and
  the resource, placement and sweep rules `tasim_snap.c`'s, `tasim_place.c`'s and
  `tasim_sweep.c`'s, all called as the game calls them, the rules through the core's `WORLDQ`
  where the game's go through the engine's; where the front end mirrors the input around them in
  `tagpu_resource.c`, `tagpu_place.c` or `tagpu_sweep.c`, it names the function it mirrors above
  each.
  The take-off rule compares 16.16 positions, as the game's order nodes hold them; the C converts
  its doubles exactly, and clamps an order position to ±8192 world units, which changes no answer
  because a site the rule compares is never refused and so lies inside the map (a
  `_Static_assert` holds the bound).
- **Bounded by construction.** Every append to a unit's orders goes through one function that
  refuses past 1024 (`PLACE_LIST_CAP`, `tagpu_placegeo.h`, the game's own cap on a list): a
  gesture's commit, a Shift move, a Shift Quick Build, a Shift assist, a scene's own orders. A
  click's orders go in whole or not at all, so an upgrade's reclaim never goes in without its
  build. The loader refuses a map wider or taller than 128 cells (`WIKI_MAP_MAX`), which bounds
  every per-cell array and the map a packet will carry by value. `simcheck.mjs` checks the cap as
  a rule case. The planner's scratch is sized at
  init from the map: W × H bytes for the held cells, W × H nodes of state, cost and parent, and a
  heap of 8 × W × H + 4 entries -- a node is pushed once from a seed and at most once from each of
  its eight neighbours, since a neighbour relaxes it only when popped, once -- about 2.3 MB at
  128 × 128 and 0.2 MB on the 40 × 30 stage maps.
- **Its calls** (`tagpu_wikisim.h`): `tagpu_wikisim_init` from an entry and a demo, scripted (the
  demo plays, the drop-in's `play`) or not (Try it yourself on the demo's scene, `create`);
  `tagpu_wikisim_input`; `tagpu_wikisim_step`, one tick; `tagpu_wikisim_view`, what the host's
  `view` writes field for field; `tagpu_wikisim_orders`; `tagpu_wikisim_hash`, a 64-bit FNV-1a over
  what the view and the orders show, in the order and encoding the header states, so that the
  in-game check can compare one number per demo with `simparity.mjs --hash`. It reads the
  `WIKISIM` and changes nothing; the view's derived fields (queued sites, order lines, the cursor's
  shape, order numbers, footprints, the pace) follow from the hashed ones and are left out.
- **The data** (`tagpu_wikidata.h`): the tree in preorder and each entry as C structs, read with
  the DLL's JSON reader from `WIKIPAK`. The loader refuses a file it cannot read whole: a unit
  type the entry does not define, a key it does not name, a rectangle or a map size that is not an
  integer, a missing footprint, a BuildTime that is not positive, a `facing` that is not two
  numbers or whose length is not a positive finite double (zero, or a square that underflows or
  overflows). Every other absent figure reads as 0. It also refuses a map larger than 128 × 128
  cells (`WIKI_MAP_MAX`).
- **Refusals, not exceptions.** A scene that selects a unit it does not have makes
  `tagpu_wikisim_init` refuse it; an allocation that fails leaves out what it would have added and
  sets `oom`. Cells beyond ±2²⁰ (positions far off any map) are held there, and a gesture's cells
  to the int16 `place_shape` takes; every test refuses such a cell.
- **The construction log** that `simcheck.mjs`'s checks read (`sim.log`: `started`, `finished`,
  `reclaimed`, `killed`, `corpse`, `nocorpse`) is the host's, not the simulation's: after every
  call that changes a sim, `wikihost.c` compares its units and features with the last state it saw
  and logs the difference (`wikihost.c`'s header states the rule). The DLL keeps no log.

**What it implements, from the feature's own rules** (`resource-snapping.md`): the game's rule
itself, `tasim_snap.c` (`tasim_snap_snapped`, `tasim_snap_quick`, `tasim_snap_commit`), called
through the core's `WORLDQ` with the input `tagpu_resource.c` gives it in the game (`quick_choice`'s
gates, the raw point, Shift). "The order click" is
the right click at Interface Type 1 and the left click at type 0 (*The two interface types in the
simulations*, above):

- **Manual snapping** (a build-menu extractor or geothermal plant): candidates within a square
  radius of 3 cells; a mex scores the footprint cells whose metal is strictly above
  `surfaceMetal`, only on explored ground; the highest score wins and a tie goes to the candidate
  nearest the raw cursor (`candidate + 0.5`); a second search of radius max(footprint) around the
  winner must pick the same place, or the placement stays where the cursor is. A geothermal plant
  snaps to the nearest legal place on a vent. Occupied deposits stay targets (the ghost is red).
  Alt bypasses snapping.
- **Quick Build** (no build-menu mode, at least one selected builder able to build a resource
  building): hovering empty ground over a distinct deposit or a vent shows the ghost of the
  strongest option the selection can build that fits; the order click orders it, replacing the
  participating builders' orders, and Shift + the order click appends. The mode stays on.
  Selected builders that cannot build it guard those that can. Units that cannot build keep their
  orders.
- **A queued site**: hovering it shows its ghost; Shift + the order click removes the selected builders'
  matching plans; a plain repeat click changes nothing.
- **Upgrade**: hovering a finished extractor the player owns, with a selection that can build a
  strictly stronger one that fits, shows that one; the click orders a reclaim, then the build.
- **Metal maps**: uniform metal ground is not a deposit (the order click there is a move); a
  distinct richer patch is.
- **Fog**: unexplored (black) cells do not count; grey-fogged ones do.
- **Selection**: left-click a unit, left-drag a box; a left release is a click only inside the
  click window (under 25 ticks and under 32 world units on each axis), else a box; at type 1 a
  left click on empty ground deselects, at type 0 a right press does. The box is smart select's
  (`tagpu_wikisim.c`, *THE BOX IS SMART SELECT'S*; [smart select](modules/smart-select.html)): of
  the acting seat's finished units in it, the army (moves, no WorkerTime) before the mobile
  builders before the buildings; Shift adds the whole catch, Alt keeps the armed army, Z the types
  already selected, Ctrl deselects. While a box that would run is dragged, the view marks each unit
  as the release would leave it.
- **Orders**: the order click with nothing to build is a move, or the assist over an unfinished
  building of the player's.

**The placement gesture**: the game's rule itself, `tasim_place.c` (`tasim_place_builders`,
`tasim_place_snapshot`, `tasim_place_classify`, `tasim_place_queued_at`, `tasim_place_commit`),
called through the core's `WORLDQ` with `tagpu_placegeo.c`'s `place_shape`, `place_ring` and
take-off rule; the front end mirrors `tagpu_place.c`'s input around it (the cursor site,
`ring_target`, `evaluate`, `tagpu_place_button` as the press and the release):

- **The cursor site** is the build cursor's (`0x4197D0`): a footprint of f cells centred on world x
  starts at cell floor((x − 8f + 8) / 16), half up, after manual snapping for a resource building.
- **A plain click** in the build-menu mode places one at the cursor site and disarms. **A left
  press with Shift** starts a gesture at the cursor site instead of placing.
- **The preview** (`evaluate`) reads Shift, Ctrl and Alt live. Without Shift nothing previews;
  Shift + Ctrl over a ring target is a ring, before any drag shape, mid-drag included; otherwise,
  while a gesture lives, the shape from the press site to the cursor site: a line, Ctrl held to
  its axis, Alt a filled rectangle in serpentine order, Alt + Ctrl a hollow one. At most 256 sites
  (`PLACE_MAX_SITES`), cut to 4096 orders over the selected builders. With no shape the
  engine's single square stands.
- **A ring target** is the unit under the cursor, any unit, else a selected builder's build order
  whose footprint holds the cursor's cell, first in selection order then queue order. A ring is
  `place_ring`'s: no spacing; its sites that would take an order off are left out.
- **The take-off rule** (`take_offs`, one call of `place_take_offs_one` per selected builder)
  settles what each site does, and both the preview's colours and the release read it. Per selected builder, each queued build order is taken off by at most
  one site, judged against the queue as it stood before the gesture: first every site not red
  takes the build order at its own position, then each site that took none takes the first build
  order within 16 world units of its centre on both axes (`0x43AFC0`'s predicate, inclusive; any
  building) that no site has taken — both passes in the shape's order, orders in queue order. A
  ring takes nothing off: its sites with a build order of some selected builder within 16 world
  units are left out.
- **A site's colour**: red where the site test refuses it; yellow where it takes an order off
  from some selected builder; green otherwise.
- **The release with Shift held** commits. A one-site gesture ending at the cursor site is the
  stock Shift-click itself: the first build order within 16 world units is taken off instead of
  adding one, otherwise the site is appended. Any other gesture is classified afresh by the same
  rule, then per selected builder: the orders the rule gave a site are taken off, and each of
  those sites adds nothing for that builder; the rest that are not red are appended in the
  shape's order while the queue is shorter than 1024 orders (every other append stops there
  too). Every selected builder gets them,
  its build list not consulted, as `0x419670` orders.
- **Shift released before the button** drops the gesture, orders nothing and keeps the building
  armed. A placement or a commit that changed a queue sets the Shift-placement bit (`main+0x2CC6`
  bit 5), and **Shift released afterwards disarms**, as after a stock Shift-click (`0x4992D8`).
  **A right press** disarms and ends the gesture.
- **Spacing** (`tagpu_place.c` `tagpu_place_key`, `spacing_step`, `spacing_of`): with a building
  armed and Alt down, Z adds one empty cell between neighbours and X takes one away, clamped to
  0..16, kept per building type by its unit name (the game saves it in `impure.cfg` as
  `placespacing=`; the sim keeps it for its life); every Z or X down steps, an auto-repeat
  included, and the next evaluation shows it, mid-drag too. The pitch is footprint + spacing cells;
  the ring takes none. The page's "Spacing: N" readout is the mockup's: the game shows the spacing
  only in the sites it lays.

**What it simplifies, on purpose and in both places:**

- units walk by the wiki's own movement rule ([below](#how-units-move)), not the engine's
  pathfinder: bodies are footprint boxes, a path is A* over the map's cells, nobody is pushed, and
  units turn at once, with no turn rate;
- construction fills at the builders' total worker time over the building's build time, with no
  resource cost and no economy; a reclaim takes as long as building it would;
- construction and reclaim run at the entry's `pace` (`"pace": {"build": N}`), N times faster
  than the game, which the stage says: an ARMMOHO takes one ARMACK about 223 s
  (BuildTime 35,750 / WorkerTime 160), too long to watch. The units' scripts run at game speed,
  so their animations, and a build's wait for the builder's stance, take their game time;
- no terrain height, slopes, enemies or other orders;
- the engine's own site test (`0x47D2E0`) as: inside the map's interior cells, clear of
  structures, a geothermal plant with a vent under it; a mobile unit never blocks a site, where
  the engine's test refuses one standing on it;
- the gesture: Shift released after a placement disarms at once, where the engine disarms at the
  first mouse record that finds Shift up; order nodes flagged `0x40000`, which
  the engine's toggle matches but does not remove, do not exist in the sim; the one-site Shift-click
  orders only builders whose build list has the building, where the engine orders every selected
  builder (the same under stock input, which arms a building for one unit only).

**The demos are generated**: `node tools/wiki/gen-quickbuild.mjs` and
`node tools/wiki/gen-buildshapes.mjs` write `art/wiki/entries/<id>.json` (their cursor paths are
hundreds of small moves), and `node tools/wiki/simcheck.mjs` plays every demo headless and checks
its claim on the simulation's state, plus the rules no demo shows; `simparity.mjs` then holds the
simulation's three builds to one another on the same demos and rules.

**What it draws** (its view): the cells, metal, vents and fog; the units with their selection,
progress and facing (`hx`, `hz`, not drawn yet); the ghost and its colour; the queued sites; the order lines; the cursor, its shape and the tick the shape began;
the keys held; the caption; a gesture's sites (`sites`: centre, footprint, `state` `place`,
`refused` or `remove`, and `order`, the site's place among the orders the release adds), its
`shape`, and the armed building's `spacing`; the demo's `clock`, `waiting` (the state a wait holds
it for, or none), `stalled`, and `cob`, the scripts' host's hash as two 32-bit halves; and the
nano spray's live particles, `parts` (each `[x, y, z, step x, y, z, end, colour]`, 16.16 world
units, x, altitude, z; `npart` and `part` in C) and `partsCut` (`part_cut`: a bound dropped one);
and `sound`, null without a source: `next` (each kind's next time), `last`, `queue`, `total` and
`events` (the last 32, oldest first; `snd_next`, `snd_last`, `sndq`, `snd_total`, `snd` in C).

### How units move

The owner's request of 2026-10-28: units do not walk over each other or through builders. The
owner chose a rule of the wiki's own over a port of the engine's mover and pathfinder (`0x43DD20`,
`0x40E9E0`, unmapped), and that a unit whose place is taken stops close by rather than pushing.
`tasim_move.c` *MOVEMENT* is the rule.

- **Bodies.** A mobile unit's body is its footprint's box about its centre (`fx × 8` either side,
  so ARMCK is 32 × 32); a structure's is its footprint, finished or a nanoframe; and a builder
  within build distance of a site it has not started yet holds the site as a **claim**, a body of
  no unit. Bodies overlap only with area in common: touching is not overlapping.
- **The step rule**, which every position change obeys: a step may not make its unit overlap a
  body it does not overlap already, nor take its body off the map. So no step ever puts two bodies
  together, and a unit that something was put over (a scene, a structure started on it) can still
  walk out. `simcheck.mjs` holds every demo, in every context, to no overlap on any tick.
- **Straight while clear.** A unit walks straight at its target, exactly as it did before this
  rule (the same arithmetic, so a walk with nothing in its way is unchanged), while the straight
  line is clear of every **still** body: a structure, a claim, or a unit that did not step on the
  last tick. The test is the segment against each body grown by the walker's half sides, which is
  exactly where the sliding box would overlap it. A walking unit does not block the line: a step
  one refuses tries 45° left, 45° right, 90° left, 90° right, and failing all five the unit waits
  the tick.
- **Otherwise the planner**: A* over the map's cells, a node standing the unit's body on whole
  cells, free when no body covers it (walking units included, at their present place: a guard
  that steps one tick in two would otherwise flicker on and off every path past it). A side costs
  16, a corner `16√2` and needs both sides beside it free. It starts from the nodes whose cells the
  unit's body touches already (one on a node, up to four between nodes), each at its distance,
  and ends at the first node popped that meets the goal; the heap orders by f, then push order,
  a total order both heaps pop alike. The goal is the target's range (a point: within one cell;
  a site: build distance; a guarded unit: 48), or touching the target's own body.
- **Legs.** A path is walked one node at a time. The unit keeps its leg until it stands on the
  node (the last step lands on it exactly), a body covers the node, the straight step is refused
  or a turn was taken, or its order or the kind of its target changes (a guard whose leader moves
  to a new job keeps its leg to the next node); only then does it plan again. Replanning
  every tick dithered: from between two nodes the nearer can lie behind (seen on *The best
  extractor that fits*, a constructor rocking between two nodes for 1500 ticks). A leg crosses no
  structure cell: it starts on a node or within a cell of it on each axis, so the box sweeps only
  cells the unit's body or the node's covers already.
- **Stuck, and close by.** When no node is nearer the target than where the unit stands, it is
  **stuck**: a move ends there (two units sent to one place: the first takes it, the second stops
  beside it), and a build, reclaim or guard waits, planning again each tick, so a helper at a
  crowded site stands close by until a place frees.
- **Arrival at a target body.** A unit is in range when within its range of the target, or
  touching the target's own body, or when the target itself refuses its straight step. A site is
  a body to the unit heading for it, started or not, so that step stops at its edge: a builder
  whose BuildDistance is shorter than its own half width still reaches its site rather than
  walking onto it. A **claim** follows the same arrival: the builder's centre within its
  BuildDistance of the site, or its body within one step (MaxVelocity) of it, which covers
  touching and a refused step. A builder that arrived without claiming would never send what
  stands on the site away, and its build would wait for good. For every builder whose
  BuildDistance is at least its half width plus a step, the second test adds nothing.
- **A site is cleared before it starts.** A builder in range does not start a building while any
  unit's body overlaps the site. A unit on a structure or a claim (the claimant included, when it
  was ordered to build where it stands) spends its turn stepping straight away from the body's
  centre -- the first it overlaps of the units' bodies in creation order, then the claims in their
  claimants' order -- along `(0, 1)` from the centre itself.
- **A scene's mobile unit starts clear.** A casting's bigger units can overlap an authored scene
  (TA Zero's GOK hovers are 3 × 3 and 4 × 4 where stock's kbots are 2 × 2, 48 units apart). Such
  a unit stands at the nearest centre a whole number of cells from its authored one, at most 8
  either way, nearest by distance, then z, then x, whose body is on the map and clear of the
  scene's structures and of the mobile units before it in the scene; with none it stands where
  authored and walks out. It is settled before any unit enters, since entering starts the unit's
  script, which may read where it stands. A stock scene never moves.
- **What the rule does not do.** Nobody pushes: an idle unit in a path is walked round, never moved
  aside (but off a claim). A unit boxed in on a claimed site, every step refused, holds that build
  until something moves. A crowd going opposite ways through a one-unit gap can take many ticks of
  turns. Paths are eight-direction: diagonal runs look stepped, since nothing smooths them. None
  of these is seen in a demo.

### The units' scripts

Each unit runs its own COB script, on our own VM, in the simulation
([the COB plan](ingame-wiki-cob-plan.html), *The wiki host*, which has the engine's calls and the
addresses behind them). The host is one engine-free C file, `tagpu_wikicob.c`, on `tagpu_cobvm.c`
under Impure's rules: the wiki's simulation (`tasim_cob.c` and its callers) calls it in-process,
in the DLL and in the mockup's host alike, and folds the host's state hash into its own.

- **The tick**: the inputs, then every unit's script slice (`DoScriptsNow(1)`), then the units'
  work, then the engine's calls of each unit's turn, unit by unit in creation order -- the
  engine's order of a unit's turn, slice before orders before movement.
- **The scripts gate the work.** A builder in range credits nothing on a work until its script
  has set INBUILDSTANCE since the work began; after that the stance is not read again until the
  work changes, as the engine reads it only at the work's start (`0x438700`). A structure finished, or made whole, whose FBI has `activatewhenbuilt` is switched
  on. Without a host, or for a type whose script the host refused (quarantined), every gate reads
  open and the unit plays at the figures' pace alone.
- **The calls**: `Create` at a unit's appearance, and an extractor's `SetSpeed` with the metal
  under it; `StartBuilding` and `StopBuilding` when a builder's work target changes, and
  `StopBuilding` at once when the player takes its order away; `StartMoving` with `MoveRate1` and
  `StopMoving` when a mobile unit starts and stops walking; `Activate` for a structure switched
  on, and `Activate` or `Deactivate` when a script changes its own ACTIVATION.
- **Where the scripts come from**: in the DLL, the 3D asset load's (`WIKI3DUNIT` `script`, with
  the posed model's order and visible flags); in the mockup, the gfx pack the stage draws
  (`gfx.py` writes `units/<type>.cob`). **No demo, Try it or check starts before the 3D load has
  answered** (`tagpu_wiki3d_answer`, `tagpu_wiki.c` `scripts_now`), so a demo's units have their
  scripts from tick 0 or never; a load that failed plays them all without.
- **The demo's clock.** A wait (*The data format*) stops the clock the demo's inputs are written in
  while the simulation's tick runs on, so a demo can end on its work done whatever the side's
  builder: every Quick Build demo ends on `until idle` and 60 more ticks. The scripts run at game
  speed while builds run at the entry's `pace`, so a build stance or a nanolathe folding between
  two queued pieces takes its game time: stock's ARMCK takes about 268 ticks a queued piece, and
  the Build Lines demos whose claims read finished pieces wait for them (`until: "built"`).
- **The poses.** What a unit's script poses is drawn, not simulated: the poses are outside the
  view and the state hash. In the DLL the page fill copies each unit's posed model (each
  primitive's MOVE, TURN and flags) after the view's copy into the stage record's pose pool,
  `WIKISTAGEPIECE pose[WIKISTAGE_POSE]` (4096 primitives over all the units, `pose_at` and
  `pose_n` a unit; `tagpu_wikistage_pose`); a unit with more than `WIKISTAGE_PIECES` (256) or past
  the pool draws at rest and sets `WIKISTAGE_TRUNC_POSE`. In the mockup the host's `poses` op
  answers each view unit's primitives as `tagpu_wikistage_pose` gives the stage (base64, aligned
  with `view().units`, null for a unit no script poses), and the drop-in's `poses()` parses them;
  `gfx.js` `frame(entry, v, tick, dir, poses)` draws them ([the COB plan](ingame-wiki-cob-plan.html),
  *Drawing*).
- **The spray** is simulated, unlike the poses: a builder whose work is credited this tick asks
  its script's `QueryNanoPiece` (run-now, once a spray: it can write the script's statics) and
  sprays from that piece's origin into the structure's box, every tick for a build and every
  second tick for a reclaim, in reverse; two bursts of five particles an emission, each at about
  4 world units a tick (`len >> 18` steps), its colour cycling `0xA1..0xA7`. The particles are in the view and the
  state hash (item 9), bounded at 1024 live and 256 waiting bursts, drawn from the wiki's own
  stateless generator and never from the host's `rand`. The host answers the query and the
  piece's origin (`tagpu_wikicob_query`, `tagpu_wikicob_origin`, from the model's shape the type
  now carries: offsets, parents and the model's height, which the host reads from the pack's
  `scene.json` as `gfx.py` writes it (`model_shape`) -- a pack written before it gives every piece
  the unit's own point. In the DLL the page fill copies the
  particles into the stage record, `WIKISTAGEPART part[WIKISTAGE_PARTS]` (x, y, z, colour; the
  sim's 1024), and sets `WIKISTAGE_TRUNC_SPRAY` (`0x400`) when the simulation dropped one. Without
  the scripts nothing sprays ([the COB plan](ingame-wiki-cob-plan.html), *The spray*, which has
  the engine's addresses and the gaps).
- **The page** gives the host the gfx pack the stage draws from (`ctx.packs`); with no pack built
  the units play at rest. A quarantined type's note goes to the console. Run the mockup with
  `serve.py`: without it there is no simulation.
- **What it costs**: the host's slice over a demo's units is about 70 µs; with the scripts the page
  cost the game thread at most 0.281 ms in a frame over 1253 frames, and *Queue several with
  Shift* plays 1054 ticks where it played 570 (MEASURED 2026-10-28).

### The units' sounds

The units and the stage's sidebar say what the engine would say, and what they say is simulation
state ([the COB plan](ingame-wiki-cob-plan.html), *Sound*, which has the engine's rules and
addresses and the gaps).

- **The events.** Both simulations make a reply on the engine's triggers (select, ok, arrived,
  cant, build, unitcomplete, working, activate, deactivate) through the engine's notice rules --
  a per-kind cooldown, one of a kind queued, eight entries by priority, one reply with sound every
  30 ticks -- and a named sound, played at once, for the sidebar's buttons and a placement
  (`ordersbutton`, `buildbutton`, `addbuild`, `nextbuildmenu`, `immediateorders`, `oktobuild`,
  `notoktobuild`, `SelectMultipleUnits`). A reply's variant comes from the wiki's own stateless
  generator. The events, the cooldowns, the last reply's time and the queue are item 10 of the
  state hash, so `simparity.mjs` holds the builds to them; an event is ids only (tick, kind, name,
  category, variant), with no position: the engine plays neither kind of sound at a point.
- **The source** is the 3D load's, with the scripts, both or neither (`tagpu_wiki.c`
  `scripts_now`): each unit type's sounds.tdf category and its variant count per kind
  (`WIKISNDTYPE`). In the mockup it is the stage pack's `scene.json`, a mesh's `"sound"`, which the
  host reads (`tests/wikicobfile.h` `cob_packs`) with the scripts; the page plays the WAVs its
  stage root's `sounds.json` names. MEASURED 2026-11-11: the two agree, category and counts, for
  all 615 types of the 63 stage packs.
- **Played on the game thread** after each fill's steps (`tagpu_wiki.c` `sound_drain`), through
  `tagpu_wikisound.c`: the wiki's own DirectSound object and its clips' buffers, made off the game
  thread (on the 3D load's thread, or at an open once the settings no longer mute, on a thread of
  their own) and kept for the process, the close only stopping the voices; the player's settings
  applied at each play (fxvol and Sound Mode 0 and NoDirectSound silence it, as the engine's;
  UseWindowsSound silences it too, the wiki's own choice, where the engine plays through
  `PlaySoundA`; a reply also needs speechfx and unitchat), the engine's −585 a play and nothing
  for fxvol, which reaches the wiki's buffers as the process's wave volume [INFERRED]. The page's own controls say `Options`, outside the
  simulation. In the mockup `sound.js` plays the same events through WebAudio at the engine's
  default settings.
- **The WAVs** are the player's install's, read on the 3D load's thread and kept only as PCM by
  `tagpu_wav.c`; `gfx.py` copies the ones a pack needs into the gitignored
  `tools/wiki/mockup/gfx/` (`<pack>/sounds/<n>.wav`, named by `sounds.json`). None is committed:
  `.gitignore` has no `*.wav` rule outside the packs, and the pre-commit hook's content check is
  what refuses a game WAV elsewhere.
- **The checks**: `tagpu/ddraw/tests/wavtest.py` (the parser under AddressSanitizer and
  UndefinedBehaviorSanitizer on hostile files and every truncation, and against `gfx.py`
  `wav_pcm` on every pack WAV); `assetcheck.py`'s `sound` element (the native load's categories,
  counts, WAVs and button sounds against the Python reference); `simparity.mjs` with the sound in
  the hash and `simcheck.mjs`'s rule *the player's clicks say select, SelectMultipleUnits,
  notoktobuild and oktobuild, one reply a second*.

### A game: seats, kills, wrecks and the economy

A game entry's demo is played by a **game simulation**: `tagpu_wikisim_init(…, WIKI_PLAY_GAME or
WIKI_PLAY_GAME_STALL, …)` (the drop-in's `WikiSim.game(entry, demo, layout, ctx, mode)`), on the
demo's game script and its `end`. A page entry plays only as a page demo and a game entry only as
a game, so no page demo reaches a line of what follows and no page demo's hash moved when it was
built. Every rule here is the engine's, DISASSEMBLED and written into the engine map in the entry
of the function it imitates; the code cites each address where it applies it.

- **The seats** are the scene's `seats`; a unit's `owner` is its seat. Seat 0 is the recording's
  player; a seat's units bind to the player's casting, and a unit marked `rival` to the opponent's
  (`WIKISIMCTX.rival`, the first layout side of the running mod other than the player's; with one
  side, the rival keeps the entry's own type). Each seat counts, as the engine's player record
  does, its units alive, a nanoframe included (`+0x144`), the commanders it lost (`+0x106`), `out`
  once that count goes from above 0 to 0, and `cmd_lost` once its commander died, which takes the
  seat's base storage out of its storages (`+0x149` bit 0). The replay's markers are read from
  these counters, never from the script.
- **Each input seat has its own cursor** (decision 16): a game simulation holds an input state for
  each of its input seats -- a takeover entry's every seat of its scene, any other game's the seats
  its script and fork parts name, a page simulation one -- with the cursor, held keys and buttons,
  where each button went down, the drag, the armed building, the placement gesture, the spacing
  and the reclaim sweep. Every input rule reads **the acting seat**'s (`tagpu_wikisim.h`, THE
  ORDERING: `act` is 0 between calls; an input, a fed script input, a view and the step's per-seat
  tail act as their seat and put it back, and nothing the input rules call re-enters input or the
  view). A seat's selection is its own units' selection flags, and a deselect touches only the
  acting seat's units. The column is seat 0's (the seat rule, *The data format*). The view
  (`tagpu_wikisim_view_as`, `sim.view(seat)`) gives a seat's cursor, ghost, sites, drag, lines,
  sweep, keys, spacing and cursor shape, and every seat's raw selection flags.
- **The fork takes a seat** (`tagpu_wikisim_fork(s, R, seat, part, n, mode)`, `sim.fork(R, part,
  mode, seat)`): between two ticks at R − 1, the inputs not yet fed are split -- the taken seat's
  and every kill dropped, every other seat's carried -- and the new script is the carried inputs
  and the part's, merged by tick, the carried first on a tie; the held-button rule is checked per
  seat over it (the taken seat from nothing held, every other seat from what it holds at R − 1)
  before anything is written; the taken seat alone is released (`tagpu_wikisim_release(s, seat)`;
  seat 0's release also drops the trips not yet fed and routes the column to MAIN2), and becomes the
  viewed seat, whose units' notices play. With seat 0 and a script of seat 0 alone nothing is
  carried, and the fork is the part alone.
- **A kill**, `{at, kill, by}`, runs between two ticks, before its tick's inputs' work. The victim's
  seat counts a loss whatever killed it (`+0xFE`, ungated at `0x4868C1`), and `by`, a seat of the
  game other than the victim's, counts a kill when the victim was finished (`+0xFC`, the
  destructor's gate: a killer, `+0x104` 0 and another player; [memory.md](engine/memory.html)); no
  `by` counts the loss alone. A finished unit
  leaves its wreck and makes its death sound; an unfinished one neither (the engine stores corpse
  type 0 for it and skips the explosion: [memory.md](engine/memory.html), the destructor). A
  commander counts as its seat's loss. A builder whose **running** build is the unfinished structure
  killed loses that order and says cant, as MobileBuild answers the target's death with
  "Construction terminated" and result 8; its queued builds of the site stay [INFERRED]. **The
  invariant, an ordering**: between two ticks the only references to a unit are the unit list and
  the sidebar's shown unit (work and jobs are made anew each tick, orders, the spray and the sounds
  name units by id), and a kill runs between ticks, so removing it from both leaves nothing that
  reads it; its script goes with it, and a script's handle is never given again. A kill naming no
  unit sets `bad_kill`, which `simcheck.mjs` fails.
- **The wreck** is the type's `corpse` feature, placed by the destructor's rules
  (`0x486360`/`0x423C50`, [map.md](engine/map.html), its row): at a mobile unit's footprint cell by the
  engine's own rounding, at a structure's site; none when that cell is off the map or the wreck's
  footprint passes the map's far edge (equal accepted); every feature with a cell under it is
  destroyed whole, so no two features overlap, and units under it are not read. It takes the
  unit's id. With a casting, a bound type's wreck is its cast's corpse (*The cast rule*, above).
  The stage draws it by the reclaim entry's wreck path; no explosion art.
- **The death sound**: one event, at once, for a unit of any seat (`WIKI_SND_DEATH`, past the
  kinds, the type's index as its name and the cell under its centre as its variant), made whether
  or not the type has a WAV. The player plays the type's death WAV -- its ExplodeAs weapon's
  `soundhit`, found as the FBI loader finds ExplodeAs (`tagpu_wikiasset.c` `death_load`, `gfx.py`
  `death_wav`, `assetcheck.py` comparing the two) -- when the viewed seat's fog at that cell is not
  black, with no owner test: the engine's `0x47F300` gate ([units.md](engine/units.html), *The death
  explosion*). The type is the event's index into the simulation's own entry, bound to its
  casting (`tagpu_wiki.c` `death_play`, `sound.js` `death`, the sim's `types`), and the cell is the
  view's one fog, the viewed seat's. It plays through the wiki's mixer under the named sound's
  settings and with no priority, speechfx or unitchat test, as `0x47F300` tests none, at the
  engine's −585 for a point inside the view: the stage shows its whole map. Sound Mode 3D's
  placement of the sound by its point is not repeated. `simcheck.mjs` checks that each kill of a
  finished unit resolves to its type's death WAV, and the game's `wiki sound:` line counts the
  demo's deaths, those in the black and those played.
- **The economy** is the engine's, per unit and per seat ([weapons.md](engine/weapons.html), *The
  ledger*): each unit's ledger (energy and metal produced, requested, granted and debt); a build
  credited this tick asks the **builder's** ledger for its increment's share of the built type's
  build costs and makes no progress, and sprays nothing, when refused; and the pass `0x401360` on
  ticks 1, 30, 60, … for every seat in seat order after the units' work: a structure that is
  active requests its EnergyUse or produces its negation, an extractor whose energy was granted
  produces ExtractsMetal × its SetSpeed, a mobile unit active or moving requests or produces its EnergyUse,
  a finished unit produces its EnergyMake and MetalMake and adds its storages; then the seat's
  sums, the debts paid first and then the grants, the excess over the storage wasted, and the
  settle in the engine's order of operations. **Where it departs** [INFERRED]: activation is a
  finished unit whose FBI says ActivateWhenBuilt, and moving is the step this tick; a seat's units
  are summed in creation order where the engine walks its slots, which it reuses, so only the
  sums' rounding can differ; MakesMetal, wind, tide, cloak, the AI's scaling, the transfers and the reclaim payouts are not modelled (no
  cast takes such a unit, no seat is an AI). **Two modes** (the plan's decision 18): `refuse`
  (`WIKI_PLAY_GAME`), an authored script, stops `starved` at the first pass that cannot pay a
  grant, which `simcheck.mjs` fails, so no authored demo's timing is ever the economy's; `stall`
  (`WIKI_PLAY_GAME_STALL`), for a seat the player plays, carries the unpaid grant as the unit's
  debt as the engine's builds stall at zero. Both are held equal by `simparity.mjs`'s game pass and
  stall case; `stall` is the mode of a fork Try it makes, by Play from here or by a takeover, and
  every authored timeline -- the original, a kept fork, a demo's fork part -- is `refuse`.
- **The deaths** (for the replay's death vision): each kill records `{tick, owner, type, x, z}`, the
  unit at the kill, never removed (a seek back makes them again with the simulation), at most
  `WIKI_FEATS_MAX` -- and **only while the engine's temporary sight record add would keep it**: a
  kill of a seat that already has 20 deaths live (tick + 60 at or past the tick before) is not
  recorded, whatever the script or a fork part kills, as the add refuses a 21st live record
  ([map.md](engine/map.html), *The temporary sight records*: one list for the game, the viewed
  player's deaths alone, so the bound is the seat's in effect).
- **The clicks**: a ring of the 64 most recent `{tick, seat, x, z}`, at the seat's map cursor,
  recorded before the action runs for each of the engine's click actions -- the left click's
  (`0x4993C5..0x4993D0` on the press, `0x499435..0x499441` on a short release: here a placement at
  a press, the sweep's press, a release's click, a placement off the map) and every right press on
  the map (`0x499100`) [INFERRED: a right press over the column is the GUI's and records none; no
  players game has a column]. Each input seat's **`moved`** turns on at its first move, from which
  the game records its cursor. Neither is hashed: they decide nothing, and `simparity.mjs`
  compares the views, which carry them.
- **A seat's lit grid** (`tagpu_wikisim_sight_lit`, the host's `sight`): the engine's line of
  sight on the stage, one byte a 32-unit block on the (w / 2) × (h / 2) grid. Every live unit of the
  seat alone -- a nanoframe from its make; an ally shares no sight -- stamps as the engine's emitter
  does: the stage's ground and sea level are both 0, so the emit raises the altitude to 1 and the
  height is h = min(255, modelHeight + 1), the column `floor(x) >> 5` and the row
  `(floor(z) − (h >> 1)) >> 5`, arithmetic shifts; a column or row off the grid stamps nothing at all,
  so a unit within h / 2 of the north edge lights nothing, as in the game; else its own block +1 and
  every offset of its radius index's count grid on the grid + its count. Then each death of the seat
  with the tick shown at most its tick + 60, at its place with its type's figures (the expiry's
  boundary, a step being one tick). The counters wrap at 256 as the engine's do; `simcheck.mjs`
  holds every players demo under it (the entry's stamps bound a block by 22). The rule and its
  measurement: [map.md](engine/map.html), *The sight table and the stamp*.
- **A seat's contacts** (`tagpu_wikisim_contacts`, the host's `sight` with `contacts`), the radar pass's bit
  8 or 9 on another seat's unit: on a lit block, or with d² < max(radar, sonar)² of a live, finished
  unit of the seat whose type `activates` and has a radar or a sonar, d² = (dx·dx >> 32) +
  (dz·dz >> 32) on the 16.16 positions in 64 bits -- the engine's two tests at altitude 0, where the
  sea level is, so both hold at once ([recorder.md](engine/recorder.html), `0x467440`'s row). The
  wiki has no on/off, so a finished ActivateWhenBuilt unit counts and no other; jamming and stealth
  are not modelled (no wiki cast has either).
- **The army value** (`tagpu_wikisim_army`, `gameNow`'s `army`), the stats window's measure: the
  sum, in f32, of `buildCostMetal` over the seat's finished units of a mobile type that is not the
  commander cast -- the game's `tagpu_replay_army_values` (a type with BMcode 1 that is not a
  commander, at its metal cost). `gameNow`'s seats also carry each seat's bar, incomes, waste,
  kills and losses.
- **The hash's item 12**, a game simulation's only: the seats (units, lost, out, `cmd_lost`, the
  ten economy figures, kills and losses), the mode, `starved`, `bad_kill`, the kills made, then
  every unit's ledger. Nothing at all in any other simulation, so no page demo's hash changed.
  **Item 13**, a game's with more than one input seat only: the input seats' count and the viewed
  seat, then each seat 1..`nin` − 1's ghost, sites, cursor, keys, armed type, spacing and drag,
  and its reclaim armed, kind and ring. A game of one input seat views seat 0 and hashes as before.
  **Item 14**, a game's only and last: the deaths, their count then each one.
- **What the bars and the players column read**: each seat's stored, storage, income and spending
  (`WIKIFRAMESEAT`); the viewed record at full map is the viewer's, whose numbers are all 0, so the
  stage's top bar reads 0 as the game's does (the plan's decision 13), and under a players replay's
  Sight it is the viewed seat's, through the replay's memo (*A players entry*, above).

## Gaps

- **Four of Escalation's units would show no model in the tech tree's view**: ARMLIFT, CORLIFT,
  ARMWALK and ARMZIG each have a piece past the bake's 512 faces, which the models' load refuses
  whole, as the game's own unit pass leaves the piece out.
- **The tech tree's unit has no 3D view in the game.** The tree is read from the running mod and
  drawn, panned, zoomed and picked on, and a pick opens the unit's panel, as the mockup's do; the
  panel's view and its actions are the mockup's alone ([*The tech tree entry*](#the-tech-tree-entry)). In the mockup, the tree of a
  mod with no pack (`unknown`, or a setup `sidepacks.py` has not run) says so on the stage; in the
  game a mod whose tree the load refused says so (the log says why).
- **The replay entries are landed.** Watching, Rewind a skirmish, Take over a replay and
  Players and the camera play in both the mockup and the game ([the plan](ingame-wiki-replay-plan.html),
  *Players, as built*); what they leave open is the plan's *Open* and the roadmap row's *Not covered yet*.
- **What Rewind does not yet hold.** The game lane, `rewind`, plays it on the base game
  only; under the five mods of the compatibility suite the `mods` lane holds its live bars (w7)
  and nothing else of the entry. Not measured in the game, so [INFERRED] where the wiki copies it: the open and the past with the
  pointer on the strip, and the keys and buttons held through a fork or Back to now. The arrow and
  the selection rectangle the game draws round the recorded commander in the past are drawn as
  the past's overlays (MEASURED 2026-11-01, M0-P4).
- **What Players and the camera does not yet hold.** The game lane, `players`, plays it on the
  base game only, and the `mods` lane has no step of it. **Health bars are drawn in no entry**, this one included (the owner's answer:
  a gap of every entry, not of Players). **The radar-only claim is skipped** in TA Twilight and
  TA Zero, whose figures make it unobservable on the entry's field (OQ-F; the hidden-units claim
  holds in all six setups). **The bar's rates after a paused seek, a paused takeover and Back to
  now** stay at their last re-read until the next one, as the replay does not re-read them there;
  left for a later landing (the owner's answer). **Left out on purpose or [INFERRED]**: the
  replay's playback delay, Follow's engine ends (the camera is the recorded seat's, never pushed
  by the viewer), a drag of the camera or the stats window, chat (its switch has nothing to show),
  altitude in the sight stamp (the stage's ground is flat, so h is the model height alone),
  jamming and stealth, the radar dots' blink, the AI groups' digit under Sight
  ([render.md](engine/render.html)), and the footprint corners standing in for `0x465AC0`'s
  model-box points [INFERRED]. Two engine defect candidates the wiki keeps out by its data rules
  rather than reproduces: radius index 0 reads before the table, and the byte counters wrap
  past about 37 stacked units ([map.md](engine/map.html), *The sight table and the stamp*); a
  unit within h / 2 of the north edge lights nothing, as in the game.
- **What Take over does not yet hold.** The game lane, `takeover`, plays it on the base game only;
  under the five mods the `mods` lane holds the taken seat's two bars (w8) and nothing else of the
  entry. **A taken seat has no column of its own** (the owner's answer QA): a takeover entry has no
  sidebar, and a seat other than 0 has inputs only in a game whose sidebar is false, so in Try it a
  player who takes over orders on the map and cannot arm a building. **The top bar's ease after a
  takeover** is [INFERRED]: the wiki carries the memo from watching's zeros and eases from 0, while
  the game's per-frame values after its takeover are not resolved (the plan's *Take over, as
  built*). **Left out on purpose**: the computer players the game seats after a takeover (here the
  other seats play on as recorded, decision 8), the viewed seat's contact bits the game's takeover
  changes, a watch-again step after the eviction (QC), and the refusals no wiki state reaches (the
  file worker's queue and tickets, `Cannot watch F<n>`, `Cannot delete F<n>`, `Take over refused`,
  `Cannot go back to m:ss`). Watching's Try it keeps its Take over button and Forks bay inert (QD).
- **Leave's question and the watcher's column are not held to a real Watch.** The question's
  rects are YESORNO's own, its place on the frame [INFERRED]; the column at full map is the side
  the level loaded with nothing selected, [INFERRED] from the code -- no capture of a real Watch's
  panel or question exists yet. The bottom bar is the bare strip: a hovered unit's readout on it
  is not drawn (decision 24).
- **Escalation's ticks are dearer.** Its commanders' scripts scan every unit id up to `MAX_ID`
  (`WIKICOB_UNITS`, 1024) every 2.5 to 5 s, so about one tick in 55 costs 0.7 to 1.4 ms natively.
  The pacing bounds a fill by its ticks' cost; answering `MAX_ID` with the highest id the
  simulation has spawned would cut the scan, and is an open question for the owner (the plan's
  *The measured costs*).
- **No wiki on GDI** (the owner's decision, 2026-10-25): the button and the window are drawn by the
  Vulkan HUD pass only, as the rewind button is, so on GDI the wiki cannot open.
- **The demo restarts at every open.** The plan frees the simulation at a close and makes it at an
  open, so a reopened window plays the selected demo from its start, or is in Try it yourself on a
  fresh scene, where the mockup, which keeps its simulation, carries on.
- **Try it yourself's Alt is the key events'.** Alt+Z and Alt+X step while the last Alt key event
  the window had was a press, as the browser's `altKey` reads the keyboard. An Alt let go while the
  window had no focus reads down until Alt is next pressed and released.
- **Try it yourself on the real input path is the owner's hand-over.** The test drives the stage
  through the shield's injected device path; the real messages share every rule but the lost
  release (a real move with the button up), which no test runs, and neither the focus loss's
  release nor Try it in a network game or a replay has a test.
- **The wheel's step and a track's page are the DLL's.** The mockup leaves both to the browser: the
  game scrolls 48 units a notch (three of the tree's rows) and a press on a track off its thumb
  pages by seven eighths of the panel, as Chrome does.
- **The stage's budget holds the data's map, not the largest.** The map's cells, grid and fog are
  two ops whatever the map: `HOP_CELLS`, drawn per pixel from an image of the cells' shades and
  fog (`tagpu_wikistage_cells`, sent when a texel changes), cell k from the device pixel
  `round(X(k))` to the next cell's, the last one pixel past the map, in the mockup as in the game
  ([the plan](hud-on-device-plan.html), D3). The whitebox minimap is still one op a cell, its fog
  and its dots: at most 2 × 1200 + 128 for a 40 × 30 map, and the sidebar's buttons about 200,
  against `WIKI_MAXOP` 16384. stagecheck's busiest frame over a third of its passes is 8 439 ops
  (MEASURED 2026-11-17). A square map past about 80 cells a side, fogged everywhere, has a
  whitebox minimap that drops ops and edges the stage in red.
- **The controls' glyphs and the tree's marks are kit icons, pending the owner.** No HUD face has
  play, pause, replay, the folds' triangles or the entry's dot, so both the mockup and the game
  draw them as icons rasterised from `glyphs.js`, in the kit icons' pale fill and black edge; the
  play and replay buttons are therefore their least width (`controls.min`, 24 units), where the
  browser's fallback glyphs made them 37.1 and 29.3 units wide at 1920 × 1080. The other fix, the
  glyphs added to a HUD face, is the owner's to choose; the icons are one commit.
- **Chrome sets a face at a size of whole sixty-fourths of a pixel**, by a rule not identified:
  9.0667 px is set at 579/64 and 9.07 at 580/64 (MEASURED 2026-10-25 against stb_truetype's
  widths, which equal Chrome's at those sizes to the sixty-fourth). Where a font size is not a whole
  number of sixty-fourths -- every style at 1024 × 768, and the chips' 6.8 units at every
  resolution -- the mockup's lines are up to 0.2 % narrower than the game's, and a line that just
  fits in the mockup can wrap one word earlier in the game. `wikilaycheck.py` gives the C layout
  the browser's set size and compares the rules on it. The game sets every face at its own size.
- **The drawn icons must be in the kit as cut.** `fit.py --set wiki` rewrites `art/wiki/kit/` from
  `art/wiki-full/kit/` and drops parts that are not there, so `tools/wiki/cursors.sh` is run on
  `art/wiki-full/kit` and the fit carries its icons over.
- **The resource, placement and sweep rules are the game's.** The front end calls
  `tasim_snap.c`, `tasim_place.c` and `tasim_sweep.c` through the core's `WORLDQ`
  (`tasim_worldq.c`), and the game's UI calls the same functions through the engine's
  (`tagpu_worldq.c`), so a change to a rule reaches both ([the shared core](impai/shared-core.html)).
  What is still mirrored is the input around them -- the cursor site, the press and the release,
  the keys, the sweep's popup -- which `tagpu_wikisim.c` follows from `tagpu_resource.c`,
  `tagpu_place.c` and `tagpu_sweep.c` by hand, each function naming the one it mirrors; nothing
  checks that copy against the game's.
- **No build gate runs the parity checks.** They need node, gcc, the i686 MinGW compiler and Wine; `make`
  compiles and links the simulation and the stage but runs neither check. The game's own build is
  checked by `wiki_regression.py demos`, whose `tagpu_wiki.check` hashes must equal
  `simparity.mjs --hash`. `stagecheck.mjs` builds
  the stage natively (x86-64, SSE); the DLL compiles it for SSE2, but no check runs the i686 build.
- **The units' scripts are checked on the entries' units only.** `simcheck.mjs --pack` plays the
  six setups' stage units with their own scripts, none quarantined; `tools/wiki/cobcorpus.py` runs
  every compatibility setup's whole script corpus through the host and refuses one type, ZZZ (the
  COB plan, *Gaps open*), and `posecheck.py` holds the drawn poses to
  tacob's composition on the stock pack's types only. GET answers what the flat stage has: piece and unit heights 0, a piece's position the
  unit's, XZ_ATAN without the unit's heading.
- **The nano spray has not been compared with the game's.** Its arithmetic is the engine's,
  disassembled, and the two stages draw it alike (`stagecheck.mjs`), but no capture of the same
  build in a game has been set beside it. It takes the retail palette's colours under every mod,
  tests its sight on the wiki's 16-unit fog cell rather than the engine's 32-unit tile, and turns
  the nano point by the facing in a second rounding step; only the units' scripts make it, and a
  gfx pack written before the model's shape sprays every piece from the unit's own point (the COB
  plan, *Gaps open*). `emit-sfx` is not drawn (the COB plan's L4b).
- **The per-mod tutorials have been played in one setup in game.** Retail as CORE at both
  Interface Types (*The per-mod tutorials*, *The checks*); the six setups at both types, each
  demo's `<entry>/<demo>/<side>/<iface>` hash from `tagpu_wiki.check` against
  `simparity.mjs --hash --pack`, with pictures for the owner, have not been run, and neither has the
  mods check (b1)–(b4) since each side got its own types.
- **The sidebar's load time with the cast rule is not measured in game.** The budget is
  `wikiside: loaded in N ms` under 1500 ms on the reference setup in Twilight and TA Zero, the
  largest walks. Offline, in `assetcheck.py`'s sanitised native build, the six setups load in 244
  to 436 ms.
- **A restart with the window open has not been seen live.** A fill given another side or
  Interface Type restarts the open window's demo, but a player cannot change either while the wiki
  holds input: the typed command and the options screen both need the window closed. What has been
  seen is the next open after a change, playing the new type.
- **A caption of names longer than any setup's can pass its strip.** Its bytes always fit (the
  caption's bound, above), but the strip has a fixed height (27 units, `layout.json` `strips`) and
  shows a caption's first lines:
  `tagpu_wikilay_check` requires every caption to show whole with the entries' own names and with
  every pack's casting (`wikilaycheck.py --check-only`), and builds the worst castings for the
  page's ops only. The game's own check runs before the side loads, so it checks no casting.
- **Twilight's Quick Build has not been measured again since it reads the build menu.** MEASURED
  2026-10-28 in Twilight as ARM at type 1 with an ARMCK selected, while Quick Build still read the
  AI list, CANBUILD: a click on a deposit ordered AAIMEXX, the AI list's extractor, where the
  casting's mex is ARMAMEX, and a click on a vent gave a move. Quick Build now reads each
  constructor's build menu, the one the casting reads (decision 23), so the click is the
  casting's ARMAMEX [INFERRED]; the in-game run over the six setups is still open.
- **The code page is inferred.** The display names are converted as Windows-1252; the French bytes
  measured are the same letters in Latin-1. No game run has shown the wiki's own text in another
  language; `assetcheck.py --language` compares the two loaders' names offline.
- **The replay's side rests on two replays.** `main+0x2A42` is 10 in a replay and record 10's side
  byte was the recorded player's in both measured; that the replay always seats it so is
  [INFERRED].
- **Type 0's untested rows.** An unfinished building of the player's clicked with no builder
  selected is selected in the simulation [INFERRED: its cursor was not measured]; the engine's
  Ctrl + right press (`0x41CC60`, a view mode) is not modelled, and `main+0x2CDF` was never seen at
  1 in game; no scene has a unit of another player, so the engine's attack cursor over one never
  arises.
- **The mixed interface value is shown as left-click.** The typed command `IFace` stores any
  integer and the registry load's clamp is signed, so `main+0x37EFA` can hold a value outside 0
  and 1. The engine's four `== 1` readers then take the type-0 branch and its two `!= 0` readers
  (the right press 0x499162, a release 0x499352) the type-1 branch; the wiki plays the left-click
  interface for any value but 1.
- **The sidebar's paths not run in the game.** The fixture's fallback (a mod's layout refused, or
  the asset loader unable to start) and the "loading…" wait are covered by reading the code and
  by the loader's native fuzz (`assetcheck.py fuzz-side`), and held to the mockup by
  `simparity.mjs` and `stagecheck.mjs`. No compatibility setup triggers them and no test lever
  does, so the game has not been seen taking them.
- **What the mods check does not read from the engine.** The pressed state (b1) gives the ARMCK's
  page (the BUILD tab and ARMMOVEORD drawn pressed) is copied from the captures' comparison, not read
  from the engine's snapshot. (b4) finds the badge by its red disc in the frame; the dump carries
  no badge field.
- **The mods check's coverage.** At 2560 × 1440 a 768-row column is drawn at 0.85 to 0.89 client
  pixels a game pixel, so (b3) samples 71 to 79 % of its texels (retail's 480 rows, at 1.43, all
  of them). Every texel needs a display of about 4K.
- **What the composed column does not show.** It matches the game's captures except for the
  cursor over the column, which no capture compared; the minimap's content, which is the stage
  map's and not the game's; and TA Zero's run-time states.
- **The folder names are followed, the format strings and the archive pattern are not.** A mod
  that patched `%s%d.GUI`, `%sDL` or `_gadget` would not be followed; none of the six setups
  does. The archive pattern Mayhem's and ProTA's loaders rewrite (`0x5028CC`) was not read live.
- **No hotkey** opens the wiki.
- **The spacing readout is the mockup's**: the game has no on-screen spacing value.
- **Build Split is not shown**: it is not built.
- **`gfx=game` keeps the whitebox's markers over the image.** The order lines stay dashed lines
  (the game draws route dots and a waypoint sprite), the queued squares are always shown (the
  game shows them only while Shift is held), and the sites' order numbers are in dark ink over the
  ghosts.
- **The arrow cursor is drawn by no demo.** Every demo keeps a mobile unit selected or a building
  armed, so `cursornormal` is seen in game as the build cursor only; the arrow shows the same
  sequence. The stage's other cursor situations (selecting, reclaiming, attacking) are not modelled.
- **What draws the geothermal steam plume is not established**: a feature animation or the
  engine's particles. `gfx=game` shows the vent's frame 0, without a plume.
- **`gfx=game` departs from the game in known ways**: a textured face of other than four vertices
  takes the lab's corner collapse (the engine textures four-vertex faces); an animated texture shows
  frame 0; the Gamma curve is not applied; the Shading option is taken as on, the game's default.
  Its units follow the game's own rules (`gfx.js`, `tascene-render.js` `emitUnits` with
  `engineShade`): the model turned by the record's yaw after the loader's half turn, a posed unit
  composed by `pose.js`, back faces culled for the bodies and the shadows, a structure and
  every ghost on the engine's lit rows from its vertex normals (`gfx.py` `vertex_normals`), any
  other unit on the neutral row, a textured quad mapped and shaded over its own frame, an
  untextured face with no flat colour (an index outside 2..254) neither drawn nor outlined but
  still casting its slant, as the game's bake skips it (`tagpu_render3do.c` `face_colour`; the
  wrecks carry dozens of such faces), and the nanoframe's wire on the line grid thickened to `ss`. `stage3dcheck.py` compares the whole image
  with the game's own: see the 3D stage's plan, landing 6h, for what it measured, and the COB
  plan's *L3b's gate* for the image with the poses.
- **A 3D feature (a wreck, a heap: its section names a model) is drawn through the unit pass**,
  in the game and in `gfx=game` alike: `gfx.py` packs its model as a mesh beside the units and
  lists the stage's `features3d`, and `scene.js` `wrecks` and `tagpu_wikiscene_models` make a
  record for each one the view has not reclaimed, between the units and the ghosts -- at its
  footprint's centre, unturned, owner 0, on the neutral row, with no shadow, in the features'
  depth band `3 + 4·row`, as `SpawnFeatureOnMap 0x423C50` places a map's and the native husk
  gather draws it. A model that does not resolve falls the stage's ground back whole. The
  whitebox draws one as its footprint in the wreck's grey. Reclaim's `field` stage is the one that
  names them ([the reclaim entry's plan](ingame-wiki-reclaim-plan.html), L4).

## Open issues in the placement code

Porting `tagpu_place.c` and `tagpu_placegeo.c` into the wiki's simulation turned up three behaviours of the
game's placement worth stating; the first is the specified rule, kept, and the second is fixed. They were found by reading
and porting the code (the port matches `tagpu_placegeo.c` on 20 000 random cases); none has been
reproduced in game yet. The sim mirrors the code as it is, so the Build Lines entry's demos route
round them; when the code changes, `tagpu_wikisim.c` and the demos follow it.

1. **A Shift+Ctrl line drag turns into a ring over a unit or a queued build — by design.**
   `evaluate()` asks `ring_target()` first on every evaluation while Shift and Ctrl are held, so a
   line (or, with Alt, a hollow rectangle) whose cursor crosses any unit or queued build previews
   a ring round it, and a release there orders the ring. That is the specified rule: the design
   (`bar-placement-design.md` §2.2, "ring wins over line/rect when Shift + Ctrl and a target is
   under the cursor, as in Recoil"), the approved lab mockup and Recoil's `GuiHandler`, which
   takes the ring target from the live mouse ray, all do the same. Demo 3 routes its cursor round
   the solar collector for that reason. The owner chose to keep it (2026-10-25): the shape is
   decided live, as in BAR, not at the press.
2. **The yellow preview promised more than the release did — fixed in the game.** Dragging back
   over a queued row of 1 × 1 sites took off every one only when the drag started on the row:
   with 10, 11 and 12 queued, a drag from 9 to 12 previewed four yellow sites, and the release
   removed three, queued a fresh building at the last and placed nothing at 9. `tagpu_place.c`
   `take_offs` now settles every site's action once, and the preview's colours and the commit
   both read it: per builder each queued order is taken off by at most one site, first every site
   taking the order at its own position, then each site still without one the first order within
   16 world units that no site has taken, both passes in the shape's order and orders in queue
   order; a site that takes one is yellow, every other site not red is appended, and the ring is
   unchanged. The same drag now previews 9 green and 10 to 12 yellow, and the release takes the
   three off and queues one at 9, from either end. The fix is on the branch
   `worktree-agent-ac37d55e26a5e56f3` and reaches `main` with that branch's landing; the wiki's simulation
   already follows it, and `simcheck.mjs` checks this case as a rule.
3. **A hollow rectangle is ordered from beside the press round to the press.** Its first site is
   the one next to the pressed corner and its last is the pressed corner itself. Nothing breaks;
   it is undocumented, and stays as it is.
