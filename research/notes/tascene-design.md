# tascene — a browser lab for rendering ideas, on real game assets

*Outcome of the `/grill-me` interview, 2026-09-03. Goal: put a real TA map with real units on
screen in a browser in seconds, so a rendering idea can be tried, compared against the game's
own frame, and — when it wins — moved into `tagpu` as the same GLSL it was prototyped in.
Companion references: `file-formats.md` §1/§3/§5/§6 (the formats), `terrain-depth.md` §1–§2
(what the engine builds from a TNT and how it draws it), `model-export.md` (the `ta3do`
pipeline this reuses), `scenario-format.md` (the situation files it consumes),
`undither.md` (the restorer), `roadmap.md` (where a winning prototype goes).*

Facts tagged `[VERIFIED]` were measured this session against the stock archives; the numbers
are quoted so they can be re-checked. `[CLAIMED]` = asserted but not yet run.

---

## The one-paragraph summary

`tools/tascene` compiles a **scenario JSON** — the same file `tacli scenario load` runs in the
real game — into a **scene pack**: the map's tile atlas, tile index map, heightmap, feature
anchors and unit meshes, all read straight out of the game's own archives with no game running
and nothing unpacked to disk. `tools/tascene-view.html` draws that pack in WebGL2 in one of two
lanes: the **parity lane** uses **`tagpu`'s own shaders**, extracted from the C sources at
export time so they cannot drift, and is diffable against a real game frame; the **exploration
lane** uses the page's own lab shaders for relief, restored colour and a real sun, and makes no
parity claim. Every setting is a URL query parameter, so a look is a link, the same string
drives a headless screenshot, and `?a=…&b=…&wipe=…` puts two looks in one frame at identical
pixel coordinates. `tascene ab` runs both sides of the same scenario — engine and browser — and
diffs them.

## Two lanes, and the reason there are two

The lab has one job the game cannot do (try a look) and one job that keeps it honest (prove the
export is correct). They pull in opposite directions, so they are separate modes, not a blend.

| | **Parity lane** | **Exploration lane** |
|---|---|---|
| terrain | flat quads on the engine's grid | heightfield relief from `mapattr` |
| textures | the game's **base atlases**: every R8 index of the pack expanded to its palette colour, alpha 0 at a frame's own key (`tagpu_pal_expand` over its key plane) | undithered RGB |
| shading | the engine's `PALETTE.SHD` rows as **RGB multipliers**, one per row, fitted to the table exactly as `tagpu_render3do.c`'s `shade_k_build` fits them (`shadeK` in the viewer); unlit, and the fog's grey is the RGB mean | N·L sun over real normals |
| camera | oblique, shear 0.5 | oblique, shear 0.5 (the same one — relief needs no new camera) |
| claim it can make | **pixel-diffable against the game** | "this is what it could look like" |

The parity lane is the **calibration**. A subtly wrong tile stride, height scale or sort key
produces a picture that looks entirely plausible — this codebase's characteristic failure —
and the diff against a real `glshot` is the only oracle that catches it offline. So it lands
first, and the exploration lane is built on ground already proven.

## Decisions locked

| Branch | Decision |
|---|---|
| Purpose | **Port-faithful lab, not an art sandbox.** A shader that wins in the browser is a diff to `tagpu_glsl.h`, not a reimplementation. GLSL 330 core → GLSL ES 300 is `#version` plus three `precision` lines; nothing else in the existing shaders changes. |
| Scene source | **Offline, from a scenario JSON.** No game needed, deterministic, checked in — and the *same* file runs in the real game, which is what makes the A/B free. A live snapshot writer may fill the fields offline leaves null (COB poses, the fog grid) later, into the same pack schema. |
| Terrain | **Both flat and relief**, one uniform apart. Flat reproduces `0x483FA0`'s grid blit and is diffable; relief displaces a vertex per 16-px cell from the heightmap. |
| Camera | **The engine's oblique projection is the default and the only mode carrying parity claims.** TA's `screenY = worldZ − h/2` is a *shear of 0.5*, not a rotation (a rotated ortho would need `cos θ = 1` and `sin θ = 0.5` at once) — so a heightfield under that same shear stays consistent with every engine rule: units still anchor at `worldZ − h/2`, features still sort by 16-px row. A free orbit to inspect geometry was proposed and is **not built** — landing 2 did not need one, because the heightfield renders under the same shear. |
| Textures | **Dithered and undithered are a viewer toggle**, and they are two whole shading philosophies, not two files: the dithered parity lane keeps the engine's art and its shade rows and stays diffable; undithered lights with a real sun. Since G20c both run in full colour, because the game's Classic does ([renderers](renderers.html) §1): the parity lane samples the base atlas and multiplies by the row's `k`, and no index or shade LUT reaches its shaders. The exploration lane keeps its own R8 inputs beside the restored RGB (its `restore=` switch and the edge colour read them). |
| Units | **Stock 3DO bind pose + the `gamedir/hires/<name>` replacement slot**, switchable per unit type — so the lab is also the authoring loop for G11's replacement pipeline. `ta3do`'s `Create`-`HIDE` scan keeps muzzle flares out, as in `render`. **No COB VM**: a second interpreter to keep correct, when the deferred live-snapshot path would give real poses far more cheaply. |
| Shader sharing | **One-way extraction at export time.** `tascene` parses `static const char* VS/FS =` out of `tagpu_terr.c` / `tagpu_native.c` / `tagpu_feat.c`, expands the `TAGPU_GLSL_*` macros from `tagpu_glsl.h`, swaps the version header, and writes real `.glsl` into the pack. `tagpu` stays authoritative and the browser is provably never stale. Lab-only shaders live outside the pack, checked in; `pack/` is generated and gitignored. |
| Tool layout | **New `tools/tascene`, importing `tools/ta3do` via `SourceFileLoader`** — the idiom `tools/test_ta3do.py` already uses. `ta3do` keeps its name and its meaning (one model, standard views); `tascene` owns maps, scenes and the lab. No refactor of a tested 1824-line tool. |
| Options | **Every knob is a URL query parameter** (the `ta3do-view.html` house idiom, including `?shot=1` → hide UI, one frame, stamp `document.title`). A look is a link; the headless shooter takes the same string. **The wipe** — `?a=<query>&b=<query>&wipe=<0..1>`: two looks rendered into two offscreens, and the canvas split between them at `wipe`, so two parameter sets are read **at identical pixel coordinates**. Drag the divider when serving; pass a fixed `wipe=` to `shot`. Named looks live in a checked-in `tools/tascene-presets.json`, staged next to the viewer. **Both landed in landing 2.** |
| Pack encoding | **Raw `.bin` for anything whose bytes are semantic; PNG only for display RGB.** Browsers colour-manage and premultiply PNGs — in the parity lane the atlas texel *is* a palette index, so an image decode path would silently rewrite the data and the diff would measure nothing. Raw blobs go straight to `texImage2D`, byte-exact by construction. |
| Map extent | **Whole map, no windowing or streaming.** Worst stock case (Two Continents) is a 2176×2720 R8 atlas, a 336×400 `u16` tilemap, a 672×800 R8 heightmap and ~5000 feature anchors; the relief mesh is 537k verts. Trivial for WebGL2. |
| A/B | **One verb drives both sides.** `tascene ab <scenario>` loads the scenario in a real instance, holds the eye, `glshot`s, reads the live eye/viewport back through `roster`, builds the pack with those exact numbers, shoots the browser at the same resolution, diffs, and writes an `sbs.py` panel plus a mismatched-pixel count. It degrades to build+shot with no instance running. A comparison that only happens when someone remembers is a comparison that does not happen. |
| v1 | **Parity lane first**, exploration second. See "Landing plan". |

---

## What a `.TNT` gives us — the whole scene, offline  [VERIFIED]

The on-disk layout was only `[CLAIMED]` in `file-formats.md` §6 before this session. It is now
verified; the field table lives there (§6). What matters for the lab:

| Block | Granularity | What the lab does with it |
|---|---|---|
| `PTRmapdata` | `u16` per **32-px** cell, row-major, stride `Width/2` | one quad per cell, indexing the tile atlas — the flat lane |
| `PTRmapattr` | 4 B per **16-px** cell, row-major, stride `Width` | **byte 0 = height 0–255** (relief, and the `−h/2` anchor); **bytes 1–2 = `u16` feature index**, `0xFFFF` = none |
| `PTRtilegfx` | `tiles` × 1024 B | the 32×32 8-bpp tiles → one R8 atlas, 64 per row, on `tagpu_terr.c`'s cells — **its 34-texel `CELL_PITCH` and guard border**, see "The seam that came back". The DLL's atlas lays the same cells 256 a row (`tagpu_terr.h`), so the two differ only in where a tile sits, which `restorediff` reads per tile |
| `PTRtileanim` | `tileanims` × 132 B (`i32` + name) | **the feature name table** the `mapattr` index resolves against — `Tree1`, `RockMetal2`, `DryRuin10` |
| `PTRminimap` | `i32 w`, `i32 h`, then `w·h` 8-bpp | the map picture (`TED_GENERATED_PIC`) |
| `sealevel` | byte | the waterline |

The feature chain closes entirely offline:
`mapattr` index → TNT name table (`Tree1`) → `features/green/trees.tdf` `[Tree1]` →
`filename=trees; seqname=leaf1; seqnameshad=leafshad; height=40`. That `height` is precisely
G13a's tall-vs-flat sort test (`Height < 10` = flat band), so trees, rocks, their shadows *and
their sort class* all come out of the export with no game running.

The engine's lighting tables are on disk too, so the parity lane needs no live game to shade:
`palettes/palette.shd` is **8192 B = the real 32×256 shade table** (row 15 is the near-identity
neutral row, 232/256 entries) — the same table `tagpu_render3do.c` prefers to read live from
`*(TAProgram+0xC4)`. `palette.alp` (256×256 blend) and `palette.lht` (32×256 light) are there
as well, which puts feature shadows and the LHT flash within reach at true parity.

### How that was established  [VERIFIED, this session]

- **Layout, 275/275 stock maps.** Every block offset predicted from the previous block's size
  and the header's counts, with no slack: `mapattr = 64 + pad16(mapdata)`,
  `tilegfx = mapattr + W·H·4`, `tileanim = tilegfx + tiles·1024`,
  `minimap = tileanim + tileanims·132`, `filesize = minimap + 8 + w·h`. All 275 exact; all are
  version `0x2000`.
- **Row order and stride, cross-validated between two independent blocks.** Correlating tile
  brightness (from `mapdata`) against `height > sealevel` (from `mapattr`) gives **−0.484** on
  Two Continents with the correct strides versus **−0.018** transposed — a 27× discrimination —
  and **+0.606** on Gods of War. Maps with `sealevel` 0–1 (Painted Desert, A Gentle Time) score
  0.000 because every cell is land: the test is *undefined* there, not failing. A separate check
  against the stored minimap agrees where it has power (Painted Desert **+0.885** row-major vs
  **+0.015** transposed); it is uninformative on ocean-dominated maps, whose average-colour
  thumbnails are too uniform to correlate.
- **Heights are real relief.** Two Continents 0→189 with `sealevel` 75; Painted Desert 0→140 but
  mostly 1–4 with `sealevel` 0 — which independently corroborates G13a's finding that Painted
  Desert has no tall features.
- **Undithering terrain per-tile is safe.** A tile undithered *in isolation* differs from the
  same tile undithered inside a 3×3 patch of its real map neighbours by **2.03/255 mean on the
  edge ring, 0.45/255 interior, max 7** — invisible. So no neighbour-context machinery and no
  whole-map assembly: undither the tiles.
- **And it is cheap.** 19 ms/tile through the `learned` preset ⇒ the largest stock map's 5062
  tiles in **~1.6 min**, cached per (map, preset).

---

## The pack

Generated, disposable. One directory per scene; this is what `build` writes.

```
pack/
  scene.json               manifest: map, view, palette calibration, depth keys,
                           feature defs + instance count (`features.map`: how
                           many of them are the map's own), unit meshes + instances
  terrain/atlas.r8.bin     2176 x (ceil(tiles/64)*34) palette indices, 64 tiles/row,
                           34-texel CELL_PITCH with a replicated guard border
  terrain/tilemap.u16.bin  u16 tile index per 32-px cell, stride w16/2
  terrain/height.r8.bin    one byte per 16-px cell, straight from mapattr
  palette/pal.bin          256 x RGBA      palette/shd.bin  32 x 256 shade table
  features/atlas.r8.bin    every GAF sprite the map's features name, shelf-packed
  features/instances.bin   u16 col, u16 row, u16 def -- one per anchor, the map's
                           own and then the scenario's GAF features at pos>>4
  units/atlas.r8.bin       the 3DO textures, shelf-packed with a replicated
                           4-texel border per frame, allocations aligned to 4
                           (`pad` in the manifest) so the restored copy can be
                           mipmapped to level 2 without bleeding a neighbour
  units/<type>.bin         bind-pose mesh: x,y,z, u,v, flatColour, colourKey --
                           scenario units AND its 3DO features (every wreck is
                           `object=<name>_dead` in features/*.tdf): same
                           models, same path, the instance tagged `feature`
  shaders/terrain.*        extracted from tagpu_terr.c
  shaders/sprite.*         extracted from tagpu_feat.c
  shaders/unit.*           extracted from tagpu_native.c
  orders/atlas.r8.bin      every sequence of anims/cursors.gaf -- the order
                           markers' art -- 1024 wide, one transparent texel
                           around each frame; `orders.seqs` in the manifest
                           names each frame's rect, hotspot and ticks

  --undither only, for the exploration lane, same layout as the R8 beside it:
  terrain/atlas.rgba.bin   features/atlas.rgba.bin   units/atlas.rgba.bin
```

A **unit instance** in `scene.json` carries `type`, `pos`, `facing`, `id`, and since
2026-09-04 three more read from the unit's FBI at build time (`tascene`'s `unit_facts`):

- **`shadow`** — does the engine draw it a shadow at all: `noshadow` clears it for everyone,
  `canhover` / `floater` for a mobile unit only (the structure branch never tests them —
  `shadows-cloak.md` §3), and not for a mobile `digger`, whose branch tests neither. Defaults to TRUE when the FBI cannot be read or has no `BMcode`
  (every stock unit has one), so a modded structure with a missing field would get a
  silhouette where the engine gives it the slant — the safe default for the common case,
  wrong for a rare one, and stated rather than hidden. A 3DO **feature** always reads true, with
  `slant`: the engine draws a wreck as a structure. The lab does not know the sea there, so a
  wreck below it casts where the game draws none.
- **`slant`** (since G14j, 2026-09-07) — a structure: the engine's cached slant projection in
  place of the silhouette. `BMcode` gives mobile-vs-structure and stands in for the engine's
  runtime `0x20000000` structure bit (checked on the fixtures: ARMSOLAR and ARMMEX read 0,
  ARMCOM and ARMPW read 1); a `digger` structure takes the silhouette, as the engine sends it
  down that branch. The casters are a second mesh per model, `units/<name>.slant.bin`
  (model-space x,y,z triangles, `meshes[].slant`): every face of every piece the script
  neither hides nor marks `dont-cache` at Create (`ta3do.script_dontcache` — CORWIN's `cradle`
  and `fan`, ARMMEX's `arms`), whatever its material, face 0 skipped when the piece has a
  selection primitive — the engine raster's own rules (`0x45A610`,
  [exe-reverse-engineering](exe-reverse-engineering.html) §"The slant builders"). The viewer
  projects them `(x + y/4, −z − y/4)` from the yawed coordinates snapped to whole units the
  engine's way, flat (the unit shader's flat path, so no texture key), appends the range after
  the body's, and `silhouettes()` blends it once per pixel through the stencil at +5 px as it
  does a mobile unit's body; `drawUnits` draws the bodies range by range so the casters never
  render as geometry. A pack built before G14j carries no caster mesh and its structures draw
  no shadow, as before. Measured on `scenarios/shadow-lab.json` (`shadow-struct` plus an ARMLAB on the shore), the lab's own
  `unitshadow=0|1` pair against the game's Shadows toggle at the same eye: the Kbot lab's rim is
  the engine's three strips, 692 px against the game's 1094 and the stock engine's 997 (the
  lab's rest-pose body is 2 px narrower on the right and shorter at the top than the engine's
  live one — no script posing here); the solar, extractors and wind generator stand in poses
  the lab does not have, so their rims were not compared ([roadmap](roadmap.html) G14j).
- **`agl`** — how far off the ground it sits, the FBI's own `CruiseAlt` for anything `canfly`
  and 0 otherwise. The lab has no flight dynamics, so an aircraft is at ground + CruiseAlt;
  in the game it bobs a little above that (a Freedom Fighter measured 198–240 over ground
  67–84 against a CruiseAlt of 110).
- **`alt`** — present only when the scenario gave an explicit `height`. It is an ABSOLUTE
  altitude, and the viewer subtracts the ground it actually has under the unit, so the builder
  never has to read the height map.
- **`orders`** — the scenario unit's `orders` list (`cmd` with `to` or `target`), copied as it
  is. The viewer draws it as a shift-queue; see *The order markers* below.

`serve` and `shot` also stage two **checked-in** files into the pack directory so
the page can fetch them same-origin: `tascene-view.html` itself and
`tascene-presets.json`. Neither is pack content — `pack/` is generated and
disposable, and nothing there may be the only copy of anything.

Raw `.bin` for everything whose bytes are data, as decided: the atlases go
straight to `texImage2D` with no image decode path, so nothing colour-manages
or premultiplies a palette index.

## Using it

### The two-minute recipe

```bash
tools/tascene build scenarios/tascene-parity.json -o /tmp/pack   # ~7 s, no game needed
tools/tascene serve /tmp/pack --port 8899                        # then open the URL it prints
```

`serve` prints `http://127.0.0.1:<port>/tascene-view.html`. In the page: **drag** or the
**arrow keys** pan the eye (shift = 256 px steps), and the bar along the bottom reports the
map, the live eye, the grid the engine's algorithm produced, the sub-tile scroll fraction,
the visible cell count, off-map cells, features and unit triangles.

### The verbs

| | |
|---|---|
| `build <scenario.json> -o <dir>` | compile a pack from the archives. `--map` / `--res` override `setup.map` / `setup.res`; `--eye X,Y` sets the viewport's top-left in world units (default: derived from the scenario's `camera`); `--no-features` and `--no-units` cut the pack down — `--no-features` is also how you get a terrain-only diff; **`--undither [PRESET]`** also packs restored true-colour atlases for the exploration lane (`--undither-python`, `--cache-dir`); `--json` for agents |
| `serve <pack>` | the lab on loopback. `--port` (default: an ephemeral one) |
| `shot <pack> -o <png>` | one deterministic headless frame. `--opts '<query>'` passes the viewer parameters below; `--timeout`, `--budget` (Chrome's `--virtual-time-budget`, ms); `--json` |
| `artlight` | **is the map art already painted lit?** `--map <name>` or `--all`; `--steep` (default 0.25 ≈ 14°), `--elevation` (default 53.1, the engine's own), `--json` for the whole azimuth curve. Needs no pack and no game — it reads the TNT. See "Does the art already contain the hill" below |
| `restorediff <pack> <dump.rgba>` | the terrain twin the DLL dumps under `tagpu_restoredump.on` (`tagpu_restore_terr_vk.rgba`, the terrain pass's per-tile atlas: 34-pitch cells, as many a row as the device allowed, which the `# atlas W H` line of the `.idx` beside the dump names) diffed against the pack's `terrain/atlas.rgba.bin` (its own `cols`, 64) tile by tile, each read where its own atlas puts it, with the Q2 bar; a dump with no `.idx`, or whose size is not the tile count's in the DLL's layout — another map, a neighbourhood atlas, or one page of a map the DLL pages (a device under 8704 with more tiles than its square: each page's job dumps its own `tagpu_restore_terr<p>_vk.rgba`, which this does not join) — is refused by name ([renderers](renderers.html) §4c). Exit 1 on failure |
| `uidiff <prefix>` | G15e's Q2 diff for the **UI** atlas's restored twin ([GL UI renderer](gui-renderer.html) §14). There is no UI pack and no sequence-name registry, so the reference is the dump's own cells: each entry's index plane is cut from the `.r8` and restored offline through the same cached wrapper `build --undither` uses, which makes the coverage total. Applies the same two-band bar as `featdiff`. Reads the presented palette from `<prefix>.pal` when `uiwalk --restore` left one there (`--palette` overrides, `palette.pal` is the fallback) — **assuming `palette.pal` is wrong on any instance whose Gamma is not 12**. Restores each cell with the **tileability flag the dump carries** rather than re-deriving one, and counts the entries whose flag the live palette would not produce. `--min-edge` (default 12) is the atlas's own restore floor: those entries were never queued, and are reported, not diffed. `--sheet` writes the worst frames as indexed \| ours \| offline \| difference ×8 |
| `featdiff <pack> <prefix>` | the in-game proof for a GAF atlas's restored twin, written for dumps with an R8 source: the world passes now dump their RGBA base atlas as `.base` and no `.r8`, so `featdiff` and `unitdiff` find nothing to read there, and `tools/restore-dumpcheck.py` (below) is their check. The dump format it was written for: `tagpu_restoredump.on` makes the DLL write `tagpu_restore_feat.{r8,rgba,idx}` (and `_fx`) once the queue drains — the source atlas, the twin and a line per entry `x y w h key wrap` — and this finds each entry's frame in the pack (same size, identical indices) and applies the two-band bar, plus alpha 0 on the key and the 1-texel border a copy of the edge. `--radius` (default 12, the model's depth). Entries the pack does not carry (effects: the pack has no weapon or build sprites) are counted, not diffed; exit 1 on failure or when nothing matched |
| `ab <scenario.json>` | drive both sides and diff. `--name` the instance (default `tascene`), `--no-launch` to use one already running, `--eye X,Y` to pin the camera, `--los`/`--mapping` for the SKIRMISH fog toggles (defaults `0`/`1` = no fog), `--settle` seconds to wait for a roster with units and a real eye, `--opts`, `--launch-timeout`, `--json` |

**The game's own dumps, every job, no pack: `tools/restore-dumpcheck.py <gamedir>`.** Under
`tagpu_restoredump.on` each restorer job writes `tagpu_restore_<tag>_vk.*`: the source (`.base`,
RGBA, for the world passes; `.r8` for the UI's), `.pal`, the twin (`.rgba`, or `.mips` with the
unit chain) and `.idx` — `# atlas W H`, then one line per painted frame, `dx dy w h key wrap
border padR padB`. The script restores every listed frame again from the dumped source with the
unditherer's torch model in strict fp32 (TF32 off), with the DLL's colour-key stand-in rather than
TELEA, and applies D11's bar ([The fp32 compute restorer](compute-restorer.html)): at most one
level on under 0.01 % of opaque bytes, `(0, 0, 0, 0)` at every keyed texel, the border and slack
ring a copy of the edge, and each mip level the exact box average of the one above. `--tag` picks
jobs, `--model` the weights, `--json`; exit 0 pass, 1 fail, 2 nothing checked.

### Viewer query parameters

The page's whole state is the query string — that is the point: a look is a link, and `shot
--opts` takes the same string.

| Parameter | Meaning |
|---|---|
| `shot=1` | hide the UI, render exactly one frame, then set `document.title` to `tascene-ready` so a screenshotter knows it is done |
| `pass=<list>` | comma-separated passes to draw: `terrain`, `features`, `units`. Default: every pass the pack carries. `pass=terrain` is the terrain-only render the parity split uses |
| `eye=<x,y>` | override the pack's eye (viewport top-left, world units) |
| `ss=<n>` | supersample factor for the offscreen. **Default 2, the game's own**: `tagpu_native.c` renders its native unit FBO at 2× and box-downsamples (`tagpu_ss.off` turns it off), so at `ss=1` the unit textures alias where the game's do not — the kbot lab's roof shimmered in both lanes until the default followed the game. The composite is an exact n×n `texelFetch` box for any n (a single bilinear tap, which it was, is only a box at n = 2). Terrain and sprites are 1:1 texel-to-pixel and are **0 differing pixels** at any factor; on the base fixture `ss=2` changes 12 883 parity pixels, all units, and in the exploration lane 19 939 more by ±2, the per-pixel lambert averaged over its sub-samples |
| `feat=<what>` | features: `both` (default), `body`, `shadow`. A debug split, because "is the shadow drawing at all" is not eye-answerable — it was 152 133 differing pixels, i.e. yes |
| `unitshadow=<b>` | The silhouette drop shadow, default on. **Mostly Classic**, but not only: it also gates the silhouette the Classic++ lane borrows under `airshadow=drop`. A debug split like `feat=`, and the one way to reproduce the pre-2026-09-04 Classic baseline — `unitshadow=0` returns both recorded md5s byte for byte, which is what made the re-baseline checkable rather than asserted. **That equivalence holds for a scene with no aircraft and no `height`**: unit altitude is applied in `buildUnits` regardless of this flag, so a scene with either would differ in the bodies too. `tascene-parity.json` has neither |
| `airshadow=<how>` | **CLASSIC++ only.** What an AIRBORNE caster does: `len` (default — `shadowlen`'s rule extended to the altitude, throw `a + b·(agl + model height)`), `physical` (cast from the true altitude; the shadow detaches and reads as a cloud), `drop` (do not cast — draw the Classic silhouette instead, as the engine does). At the 40° shadow sun a Thunder at CruiseAlt 200 throws 211 px right and 91 px up of itself, which is why the knob exists — [renderers](renderers.html) §2.2 |
| `preset=<name>` | a named look from `tascene-presets.json`; anything else you spell out wins over it. A preset may not name another preset |
| `a=<query>` `b=<query>` `wipe=<0..1>` | **the wipe** — see below |
| `lane=<lane>` | **`classic`** or **`classicpp`** — the renderers' names since 2026-09-03. **Nothing named shows both**: a bare page, or one with only `eye`/`zoom`/`ss`, is the wipe with Classic left and Classic++ right; under `shot=1` a bare query is Classic alone, because `tascene shot pack` with no options is the parity ritual's baseline and a shot measures. The names: *Classic* is what tagpu draws today, *Classic++* the lab renderer at its defaults; `parity` / `explore` are accepted and are what the code and this note call the lanes, because "the lane with a parity claim" is the property that matters here. `classic++` cannot be spelled in a query string (a `+` is a space). Naming any Classic++ parameter selects it on its own; naming one *and* `lane=classic` is an error rather than a silent winner, because the renderers do not blend |
| `zoom=<z>` | (global) view zoom, `0.25`–`8`, default 1 — `tagpu_zoom.c`'s range. The viewport shows `vw/z × vh/z` world units centred where the zoom-1 view is centred; the eye stays the zoom-1 top-left, as in the game. Every builder sweeps the zoomed extent and places vertices at scale 1, and the shaders scale about the viewport corner by `uZoom` — tagpu's own transform with its centre moved to the corner, the same picture — so **zoom 1 is byte-identical** (ritual md5s unchanged, `lane=classicpp&zoom=1` = 0 differing pixels). The wheel changes it live with the game's notch and tween, and moves the eye by the camera below. Only zoom 1 carries a parity claim: tagpu resamples differently at other zooms and no A/B has been run there |
| (the camera) | (global) **one camera, the game's, which is BAR's** (Beyond All Reason, on the Recoil engine) for pan and zoom — `tagpu_zoom.c`, [BAR camera port](bar-camera-port.html) Part 1. There is no knob. **The clamp** is Recoil's `SpringController` `Update()`: the ground point at the screen centre is clamped to the map, and the map ends where stock's view ends, at the engine's scroll extent (the tile map less 32 px wide and 128 px tall, `w16·16 − 32` × `h16·16 − 128` here), so `eye ∈ [−W/2, extent − W/2]` and the map's edge reaches the middle of the screen at every zoom (`tagpu_zoom.c`'s `camera_range`). **Zooming in** holds the world point under the pointer; **zooming out** pulls straight back and the centre holds (`CamSpringZoomOutFromMousePos` is off in BAR). **The notch** is 14 % of the camera's distance `1/z` (BAR's `ScrollWheelSpeed` −20 × `SpringController`'s 0.007), so ×1.163 in and ×0.877 out — in-then-out does not come back — with the target clamped to 0.25..8 and one within a thousandth of 1 snapped to 1. **The tween** is Recoil's default `CamTransitionMode` 0: the drawn camera goes from wherever it is to the new pose over `CameraTransition(0.25)` along `1 − (1 − t)^4`, an ease-out; the lab lerps centre and `1/zoom`, which is the 3D camera's position here, so a zoom along the pointer's ray holds its point throughout, and a notch mid-tween starts a new tween from the drawn pose toward the previous target times the notch. **Drag and the arrow keys are divided by the zoom**, so the world moves by the pointer's own distance at every zoom; grabbing the map mid-zoom lands the zoom first. Checked by driving the wheel headless (playwright-cli, a `WheelEvent` on the canvas): from `eye=3000,3000` one notch in at `(900,600)` lands on `(3045,3030)` at 1.163, the game's own figure; two notches out move no eye; the arrow keys stop at the map corner `(−448,−352)`, a notch out there moves nothing and a notch in at `(900,650)` gives `(−396,−310)`, as the game's arithmetic does; one notch in reaches 1/0.86 on frame 15 of a fake 60 Hz clock with 24 % of it on frame 1 (headless SwiftShader renders a few frames a second at game resolution, whatever the canvas) |
| `edge=<what>` | **past the map's edge**, both lanes: `black` (default, the game's) or `mirror` — BAR's Map Edge Extension (on by default there: the map reflected past each edge from the 1024² minimap texture, 30 % luma, bending away and fading) in TA's own terms. The same tiles texel for texel — a cell reflects across every edge it is past, as a triangle wave, and swapping a quad's two `u` (or `v`) flips its texels exactly — in the fog of war's grey (the engine's grey table is `(R+G+B)/3` then the nearest palette colour, `0x4BAD30`; Classic++ takes the plain RGB mean, as `TAGPU_GLSL_FOG_GREY_RGB` does), dimmed, and fading smoothly to black, **in full colour in both lanes**. Classic takes each texel's palette colour — exactly the colour it draws — and darkens that; the mirror is not something the engine draws, so there is no palette to stay inside, and an 8-bit fade has to either band or dither. Both were tried (2026-09-23): a 4×4 ordered dither across four bands read as a screen-door grid over the mirror, and without it the palette's darkening — a nearest-colour search landed on olive and brown, the palette having almost no dark neutral greys, and even the engine's own shade table (`PALETTE.SHD`, row 0 black, row 15 neutral) left about fifteen contour bands over open water. TA never dithers when it darkens, and a dither is what Classic++ exists to take out, so the dither is opt-in. The grey is the RGB mean, as `TAGPU_GLSL_FOG_GREY_RGB` takes it, not snapped to the palette the way the engine's own fog grey (`0x4BAD30`) is. Rendered this way the Classic mirror is Classic++'s tone over the original, still dithered, texels. Unlit — mirrored art is lit from wherever the reflection sent the painted light. **The map's own features are mirrored with it** — the TNT's anchors, the first `features.map` of the instance list, never a scenario's: each off-map cell takes the anchor of the cell it reflects (skipping the last row and column, which the engine's sweep never draws), the sprite flipped across a side edge and upright across the top and bottom, in the same tone. **The map ends at the engine's area**, as the game's does (`edgeArea`, the game's `tagpu_edge_area`): the scroll extent in 32-px tiles, at most the tile map's own count. The ground and the features fold there, the strip between it and the tile map — art no stock view showed, the editor's blank tile on 9 stock maps — is drawn as the reflection, and under `edge=black` the ground and the features' sweep stop at the area's cells. **A feature is the map's by where it is DRAWN**: under the mirror the map's own sweep drops one drawn past the area, and the mirror's sources are exactly the ones it keeps, taken band by band (the map, turned over, the right way round) with each row asked of its own band and of a neighbour within 8 rows, since a feature is drawn under 8 rows above its anchor. Three rules make it read as the terrain's: a **y reflection mirrors where the source is DRAWN**, so the half-height is added rather than taken off (the tile art has the height baked in; taken off, a tree on a hill lands the hill's height short of the art it stood on); **a side copy stays off the map**, the shader discarding inside the map's rectangle, where its overhang would lay a reflected tree over the tree it reflects; and **a copy above or below is drawn whole or not at all** — one whose shadow or body would reach across the map's border is dropped (`crosses`). Units stay on the map. Measured against the game on Assault on Suburbia's bottom edge (2026-10-25): the two mirrors differ by more than 8 levels at 0.04 % of the pixels. The map's own sprites run `tagpu_feat.c`'s fragment stage with its `uMapPx` (the area) and `uClip` (the mirror) set as the game sets them (`tascene-render.js` `classicSprites.use`); unset, `uMapPx` is (0, 0) and the black-edge cut discards every one. The mirror's sweep starts from a **floor** of the zoomed window's corner, not the engine's toward-zero division the parity grid keeps: this window starts past the top or left edge, where toward zero starts the sweep a cell late and leaves up to 31 px of the view's leading edge undrawn (192 screen px at 8×). Knobs: **`edgedim`** (brightness at the edge, 0.5), **`edgegrey`** (0 = the colour, 1 = the fog's grey; 0.75), **`edgefade`** (world px to black, 1536), **`edgesteps`** (bands, 0 = smooth), **`edgedither`** (0; 1 = the 4×4 ordered dither across the bands). With `edgesteps=4&edgedither=1` Classic++ reproduces the first version byte for byte. `edge=black` is byte-identical to the viewer before the knob: the parity baseline, `lane=classicpp` and a zoomed-out frame past the edge all keep their md5 |

### Exploration-lane parameters

These exist only in `lane=explore`, and they are what landing 2 added.

| Parameter | Meaning |
|---|---|
| `relief=<k>` | displacement scale, **default 0** (`dd5e739`): the art stays exactly where it is painted and is still lit by the real gradient. **1 = the engine's own `h/2`**, which misregisters the art — the tiles are already the oblique projection of the hill, so displacing them applies it twice; measured on Two Continents it moves the terrain 41–94 px off the engine's frame while the features do not move at all. Kept as the double-count experiment |
| `datum=<h>` | the height a non-zero `relief` pivots about (`8b73f50`): a cell moves by `relief·(h − datum)/2`, so a cell at the datum stays where the engine paints it. Default the map's own sealevel, which removes the constant part of the slide (66 px of it on Two Continents) and cannot remove the part that varies with the terrain — which is why `relief` itself defaults to 0 |
| `sun=<az,el>` | the **terrain's** sun in degrees, or `off` (which turns all three suns off). Default `324.5,53.1`, **north-west, the side the tile art is painted from** (artlight). Earlier notes called this "`tagpu_render3do.c:250`'s own model light re-expressed"; it is that light **mirrored north-south** — `SH_L = {-0.35, 0.80, -0.49}` lives in 3DO model space, whose z points north, and taken into map space (x east, y up, z south) it is `unitsun` below. The mistake was harmless for a year because it happened to agree with the art. **Level ground always takes exactly 1.0** — see "Level ground takes exactly 1.0" under landing 2 |
| `unitsun=<az,el>` | the **units'** sun, default `215.5,53.1` = `SH_L` in map space (round-trips to within 0.0013 per component): south-west, the camera light, fronts lit — how the engine's LUT shades a unit, minus the 32-row quantisation. Unit normals are dotted in map space (3DO z flipped), so `unitsun` and `sun` mean the same compass and setting both equal gives one physical sun |
| `shadowsun=<az,el>` | the **shadows'** sun, default `225,40`. The engine's own slant projection as a parallel light is `225,70.53` — `shadows-cloak.md` has it binary-verified as `gx = x + y/4, gy = −z − y/4`, direction `(−1, 4, 1)/√18`, every shadow leaning **up-right** by a quarter of the caster's height — and the default keeps that lean but lowers the elevation so a shadow is 1.2× the height instead of 0.35×. TA's buildings are low: the kbot lab is **11.3 units tall over a 95-unit footprint** (`base` piece; the nano arms reach 14.7), so the engine's slant gives it a 3-px rim, 60° gave 6 px and still read as nothing, 40° gives 13 px and reads. Measured against `shadows=0` on the base fixture: 60° → 6 311 shadowed px of which 1 813 darker than 0.7× lit; 40° → 11 785 / 4 684; 40° with `penumbra=0.05` → 9 266 / 4 808 (fewer washed-out pixels, more dark ones). The engine's shading light and its shadow light differ in elevation and azimuth; the lab reproduces both rather than one of them. `shadowsun=225,70.53` is the engine's exactly; `215.5,53.1` makes the shadow fall away from the light the unit is shaded by |
| `amb=<a>` | ambient floor, default `0.35`, **relative to level ground**: the shading is `(amb + (1−amb)·max(N·L, 0)) / (amb + (1−amb)·sin(el))` for terrain, unit faces and feature sprites alike, so a face turned fully away from the sun takes `0.40` at the defaults |
| `slope=<k>` | exaggerate the heightfield's gradient before normalising, default 1 |
| `filter=<f>` | how the exploration lane samples the **restored unit textures**. `linear` = trilinear (bilinear + mipmaps, levels 0–2) with `aniso` taps — what the game's own hires path did (`tagpu_hires.c`, `GL_LINEAR_MIPMAP_LINEAR`; that file was
deleted by the vulkan-only plan's landing 11 D3, so the citation is to git, not the tree); `nearest` = one texel, the stock look. **Default `linear` when the pack's unit atlas is padded** (`pad` ≥ 4 in the manifest, every `build` since 2026-09-03), `nearest` otherwise; `filter=linear` on an unpadded pack fails loudly because its mips would bleed. Indexed colour is always nearest — an index cannot be averaged. Measured on the base fixture: 13 740 pixels differ from `nearest`, all units |
| `aniso=<n>` | anisotropic taps for `filter=linear`, default 4. TA's projection `(x, −z − y/2)` foreshortens every vertical face 2:1, which trilinear alone over-blurs along that axis. 0 or 1 = off. The status bar reports what the GPU allows (`none` = unsupported); the headless shooter honours it too — `aniso=4` vs `aniso=0` is 10 099 differing pixels there, and the live RTX 4070 reports 16× |
| `shadows=<b>` | cast shadows from the sun, default 1 (off whenever the sun is). One depth-only pass per side over every 3DO — units, wrecks, buildings — and by default the heightfield, orthographic along the sun into a `DEPTH_COMPONENT24` map, read back by terrain and unit fragments through `sampler2DShadow` (bilinear compare) with a 16-tap Poisson kernel. Self-shadowing and unit-on-unit come with it. Sprites neither cast nor receive: a billboard has no geometry, and a tree's shadow is in its own frames. The two shadow samplers are set even when off — left at unit 0 they would be two sampler *types* on one unit and GL drops the whole draw, which cost one blank afternoon |
| `penumbra=<k>` | PCSS-lite: the receiver's own texel and the 16 Poisson taps over a 24-unit search radius find the average blocker (**since G14i, 2026-09-06** — 8 ring taps 12–28 texels out missed a kbot's head outright; [renderers](renderers.html) §2.12), and the kernel radius is `k` × the receiver–blocker distance, at least half a texel. Default **0.05** — TA's casters are 11–60 units tall, so 0.25 was all penumbra (median shadow 0.876 of lit; at 0.1 the core reached 0.405 and the median 0.737) and 0.1 still washed out a low building's rim. 0 = hard |
| `shadowlen=<a>,<b>` | how long a 3DO's shadow is, in world units: **`a + b × the model's height`**, default `14,0.25` — a Flash (8.5 tall) gets 16, the kbot lab (11.3) 17, a Peewee (26.4) 20.6, the laser tower (46.7) 25.7. The base term is what a *low* unit shows: at `10,0.25` a Flash's 12-unit shadow shaded as many pixels as a Peewee's (260 vs 153–247 in a 60-px window) but its 28-wide body hid nearly all of it. A parallel light makes length proportional to height, and the 40° that makes TA's low buildings read gave the kbots three times too much (31 px on a Peewee); the engine does not project mobile units at all — a flat 5-px drop of the silhouette. Implemented as a per-caster vertical scale `sv = (a + b·h) / (h·cot el)` on the unit's shadow-space position, which both the depth pass and the unit's own shadow lookup use, so a unit stays consistent with itself; only the ground sees the real world, and hills are unscaled. `off` = physical, and `shadowlen=off` reproduces the plain 40° frame to the pixel. Measured per caster (shadow-on/off pixels in a 140-px window): Peewee 793 → 413, laser tower 1 158 → 567, extractor 795 → 333, lab 2 110 → 1 452 |
| `shade=<s>` | the fraction of the *direct* light a shadow removes, default 1: full shadow is the ambient floor, `amb/level` = 0.40 at the defaults. The ambient term is never shadowed |
| `terrainshadow=<b>` | the heightfield casts too, **default 1 here and 0 in the game since 2026-09-09** — a deliberate divergence: the ground casting on itself is the defect of [renderers](renderers.html) §2.7b, the game defaults it off because no bias-shaped fix survived costing, and the lab keeps it on because it is the fixture that fix will be measured in. Originally: The art has slope shading but no cast shadows, so this adds and does not double-count the way relief did; on Two Continents' 53° sun it amounts to 786 pixels |
| `shadowres=<n>` | depth map size, default 2048. The light frame is the game's ([renderers](renderers.html) §2.7, `tagpu_shadow.c`'s `frame()` before GL was deleted): the texel is `base·2^k`, `base` the 1× viewport's light-space extent with its 192-unit caster margins and the fixed `[0, 511]` height range over `shadowres`, `k` the smallest octave whose map covers the zoomed window; below 1× the map doubles to 4096 before the texel does; the origin is floored onto the texel lattice. **1.28 world units per texel on the 1920×1080 frame** (MEASURED 2026-09-23, the status bar's `map … texel …`). So a pan moves the window over a fixed lattice — a 1 px pan changes 0–17 pixels by one level, where the per-frame refit it replaced changed ~2 500 by up to 39, every shadow edge crawling — and a zoom changes the lattice only at an octave boundary: once, at 0.418×, in a 12-notch ease from 1× to 0.32× |
| `castsplit=<b>` | **mirror the GAME's caster/receiver split**, default **1** (added 2026-09-09). The game's terrain gather emits screen-space quads with no height in them, so its fragment shader rebuilds the world point and the normal from the height grid per fragment (`tagpu_terr.c`'s `taTerrW`/`taTerrN`, and the analytic-derivative `taShadowAt`), while the *caster* was a separate world-space mesh built from the same bytes (`build_hills` — deleted from the game 2026-09-23, so the game builds no terrain caster now and the lab keeps the split as a copy of the old one). One surface, described twice. `castsplit=1` does both here — a `build_hills`-shaped indexed mesh over the whole map, cast in place of `ltVAO`, and the game's own reconstruction in the receiver, both copied from the C source. `castsplit=0` is the older single buffer, cast and shaded, and is **byte-identical to what the lab drew before the knob** (verified, 0 px). It exists because it was the leading theory for the ground-acne defect and **the measurement killed it**: 0.001 of std and 780 of 786 432 px between the two modes ([renderers](renderers.html) §2.7b) |
| `bfloor=<w>` | **DIAGNOSTIC — the acne oracle.** Floor the constant shadow bias at `w` world units, default 0 (off). At `bfloor=24` every shadow a real caster throws survives and every one the bias failed to cover is gone, so `acne = std(term) − std(term at bfloor=24)`. Needed because the raw shadow term on open water is dominated by *legitimate* trench shadow: 1.669 raw against 0.224 of acne on the lab's own water frame |
| `pbias=<k>` | bias the receiver's OWN texel by `k` times its plane's depth change across one texel — `k · length(dzduv) · uShScale.z`, taken before the tap clamp. The shipped bias uses `nl` instead, which is 1–3 texels whatever the receiver's real gradient is. Default 0 (off). The nearest thing to a fix measured so far: acne 1.50 → 0.91 at `k=4`, but 12 % of the real shadow goes with it |
| `mindist=<w>` | ignore blockers nearer than `w` world units. A bias-invented blocker should sit a fraction of a unit above the receiver where a real caster's is tens of units up, so this ought to separate them — **and it does not**: 7.66 → 7.48 at 8 units, which says the false blocker is far in depth, not near. Kept for the null result. Default 0 (off) |
| `castsmooth=<n>` | low-pass the CASTER's heights over a (2n+1)-cell box, default 0 (off). The obvious "make the caster depict what the flat art depicts" move, and **it makes the acne much worse** — 7.66 → 20.26 at n=3, because caster and receiver must stay the same surface to the world unit. Kept for the null result: it rules out every fix that reshapes the caster |
| `bslack=<k>` | `k` world units of extra depth allowance per world unit of blocker-search tap offset — `d < z + dot(o, dzduv) − k·|o|`. The receiver-plane bias is a *linear* extrapolation and the search runs a fixed 24 world units; this is the candidate fix for what that leaves uncovered on a curved receiver, in the lab so the game and the lab can be swept with the same knob. 0 = off (default) |
| `debug=shadow` | (global) show side A's depth map instead of the frame, near = bright |
| `undither=<b>` | `1` = the pack's restored atlases, `0` = the palette indices. **Default: restored when the pack carries them** (`build --undither`), indexed otherwise — so the lane's defaults still reduce to parity on an indexed pack, and show the colour a restored pack was built for. `undither=1` on a pack built without `--undither` says so instead of drawing something plausible |

### The renderer buttons

The status bar carries two toggles, **Classic** and **Classic++**, both on by default.
One selected shows that renderer alone; both selected shows the wipe with its divider. They rewrite the
query and reload: the live eye, `zoom`, `ss` and `debug` carry over, the wipe position
is kept, and a renderer already on screen keeps every parameter its side has — a new
one comes in at its defaults. The last renderer on cannot be switched off. Under
`shot=1` there is no bar and no button. `tascene-presets.json` has `classic` and
`classicpp` for the same two looks; `engine` stays as the older name of `classic`.

### The wipe

`?a=<query>&b=<query>&wipe=<0..1>` renders **two whole looks into two offscreens**
and splits the canvas between them at `wipe`, so two parameter sets are read at
**identical pixel coordinates** — which is the only way to see a 3 % change in a
picture nobody has a reference for. A side's value with no `=` in it names a
preset. `shot` takes the same string; when serving, drag the divider.

```bash
# what the restorer buys, on the same pixels
tools/tascene shot pack -o w.png --opts 'a=engine&b=restored&wipe=0.5'
# the double count: art lit by the real gradient, against art ALSO displaced
tools/tascene shot pack -o d.png --opts 'a=slope&b=relief-sun&wipe=0.5'
```

`eye`, `ss` and `shot` are global to the frame — a wipe with two eyes would not
be a wipe. Everything else is per side: the top-level query is the base and each
side's own query overrides it, so `?eye=X,Y&a=engine&b=relief` shares the camera
and differs only in the look.

### The order markers  [BUILT 2026-10-27, worktree-waypoint_gfx]

**Why it is here.** When the order pass was ported (G13o, [UI markers](ui-markers.html) §6),
`tagpu_order.c` drew a 2.4-px disc for each route dot and a crosshair for each waypoint sprite
instead of the engine's art. The lab put the engine's own art back, on a real map, so how it
looks at each zoom could be judged before the DLL changed. The DLL now draws the art by the
lab's defaults ([UI markers](ui-markers.html) §6.5); what differs is under *The DLL* below.

**What it draws, and by which rule.** `build` packs every sequence of `anims/cursors.gaf` (22,
`orders/atlas.r8.bin`), and each scenario unit's `orders` list rides its instance.
`scenarios/tascene-orders.json` is the fixture: tascene-base with a Peewee's move–move–patrol,
a second Peewee's long leg over the hill, a Flash's attack on the ground, and a construction
kbot that reclaims a wreck and then guards the lab. The overlay is the engine's walk
(`0x439B30`, [UI markers](ui-markers.html) §3.2) with nothing changed but the size:

- `pos` starts at the unit (on the terrain, or `agl` above it, as the unit pass puts it), and
  every order whose descriptor mask has bit 1 or 3 draws its `cursor_ary` sprite at its target
  and moves `pos` there. The mask and cursor per scenario `cmd` come from the descriptor table
  ([engine map](exe-reverse-engineering.html), "What each order type draws"); which record a
  `cmd` issues for a ground unit is [INFERRED] from the names. So an **attack draws its sprite
  and no dots**.
- A bit-1 order on the **hovered** unit also draws the route dots from `pos` to the target
  (`0x4394E0`): a `pathicon` frame every 48 world units of the straight 3-D line, the first at
  the distance the dots have marched since the order was issued, wrapped to the spacing. A
  merely selected unit gets the sprites only. `orddots=all` (the default) hovers every unit,
  `active` only the one being ordered.
- **The line moves at one speed at every zoom.** The engine's rule is a dot every 48 world
  units, marching `(age % 30) · 48 / 30`. Stock TA has no zoom, so there world units are screen
  pixels. A zoomed view has to pick one, and the eye reads the line's speed as how many dots
  pass a point each second, which is speed over spacing: both have to be constant on screen.
  Kept in world units, the dots ran faster the further you zoomed in (192 px/s at 4×). With
  only the speed on screen, they ran faster the further you zoomed out, because at 0.25× they
  stood 12 px apart and four passed each second.
- **Spacing fixed on screen slides the dots over the map during a zoom.** `ordspace=screen`
  lays the dots 48 px apart from each leg's start, with a march counted in screen pixels
  (`marchPx`). It gives one dot a second at every zoom (MEASURED, frozen `performance.now`
  advanced 250 ms: 12.6, 11.7, 12.1 px at 0.25×, 1×, 3×, and 1.28, 0.99, 1.01 dots a second).
  But a zoom stretches the map about the cursor while each dot keeps its screen distance from
  the leg's start, so the dots slip back along the line toward the start, the farther ones the
  most; on a long leg the slip outruns the march and the line seems to run backward. Pinned to
  the map and fixed on screen cannot both hold through a continuous zoom.
- **So the default, `ordspace=lod`, pins the dots to the map and fades them in and out over
  time when the zoom changes their spacing level**, as map renderers do for a dashed line. All
  levels share one lattice: at level `j` the dots stand `48 · 2^j` world units apart, every other
  one also a dot of level `j + 1`. The zoom picks the level, `−log2 zoom` rounded, held until the
  zoom is 0.65 of a level past it so a zoom resting on a boundary does not flicker, which puts the
  dots 31–75 px apart on screen. A dot belongs to the coarsest level it is on (the trailing zeros
  of its index on the finest level drawn) and is drawn at that level's opacity, which walks toward
  1 for the zoom's level and coarser and 0 for finer, at `1/ordfade` per millisecond of wall clock
  (`lodStep`, `ordfade` 300 ms). So when a zoom changes the level, the dots it adds fade in to
  full and the ones it drops fade out to nothing, and **at rest every dot is fully opaque or
  gone**. A shot lands on the targets at once. At zoom 1 the level is 0, every dot 48 apart: the
  engine's line. The march is in world units, 1.6 a tick divided by the zoom (`ordMarch`),
  accumulated rather than computed from the clock, so a zoom changes only how fast it goes.
  MEASURED: the dots of a 1× frame carried through the zoom to 1.3× land within 0.4 px (median,
  1.0 at the 90th percentile, 33 dots) of the 1.3× frame's dots, against 9.8 px (19.5) under
  `screen`; the dots move 11.7, 11.7 and 12.1 px per 250 ms at 0.5×, 1× and 2×. OBSERVED with a
  frozen `performance.now` stepped 60 ms at a time in the live page: four notches out from 1×
  (to 0.59×, level 0 → 1) fade every other dot out by +300 ms and leave the rest fully opaque;
  five notches back in fade the new dots in, full by +480 ms. (An earlier version faded by the
  zoom's fraction of a level, which left the in-between dots part-visible for as long as the
  zoom rested between levels.) `world` and `octave` share the world march; `octave` changes
  level at the same rounding without the fade or the hold, so its dots pop. Each side keeps its
  own marches and opacities, and an order queued by hand records the marches as they stood when
  it was issued.
- The sprite shows frame `(gameTime / (2 · frame 0's ticks)) % count` (`0x439740`) at
  `ordalpha` 0.7, more solid than `PALETTE.ALP`'s half-and-half mix (measured, engine map),
  which `orders-engine` keeps. The dots are drawn at `orddotalpha`, 1 as the engine copies
  them. Both are sliders in the status bar. `ordanim=cursor`
  instead steps each frame after its own ticks, the mouse cursor's rule, twice as fast for
  `cursormove`.
- The clock is 30 ticks a second, in whole ticks (`ordtick=int`) as the engine steps, or
  `smooth`. A shot reads `ordtime=` (default 0), so it is deterministic.

**Where it draws.** Onto the canvas after the composite, at canvas resolution, scissored to the
viewport and to each side's half of the wipe, so the two renderers and any two looks wipe
against each other like everything else. Every display frame re-presents the composite with
the markers over it; the world is redrawn only when the camera moves. Not drawn: the fog that
darkens the engine's markers, and the health bars that paint over them — the lab has neither.

**The knobs** (per side; the status bar toggles them live on every side and writes them back
into the address bar):

| Knob | Values (default first) | What it does |
|---|---|---|
| `ordstyle` | `gaf` · `off` | the engine's art; nothing |
| `ordsize` | `screen` · `world` · `int` · `clamp` | canvas pixels per texel: 1, the art at its own size at every zoom; the zoom (the engine's pixel magnified with the world); the zoom rounded, at least 1; the zoom held in `ordmin..ordmax` (1..2) |
| `ordfilter` | `nearest` · `sharp` · `linear` | `sharp` keeps each texel flat and blends only the screen pixel across a texel edge |
| `ordspace` | `lod` · `screen` · `world` · `octave` | the dot spacing: pinned to the map at 48·2^k world units for the zoom's level k, the dots a level change adds or drops fading in or out over `ordfade` ms; 48 screen px from each leg's start; 48 world units; 48·2^k world units with k the nearest level, no fade. The dots move 48 px/s under all four |
| `ordanim` | `engine` · `cursor` | the sprite's frame rule, above |
| `ordtick` | `int` · `smooth` | whole ticks or a continuous clock |
| `orddots` | `all` · `active` | which units draw their route dots |
| `ordalpha` | 0.7 | the sprite's opacity (a slider). The engine's ALP blend is 0.5; 0.7 is the owner's choice for the look (2026-10-27), `orders-engine` keeps 0.5 |
| `orddotalpha` | 1 | the route dots' opacity (a slider) |
| `ordfade` | 300 | ms for a dot to fade fully in or out when `ordspace=lod` changes level |

`orders=<unit>:<cmd>@<x>,<z>;<cmd>#<handle>|…` replaces the scenario's queues and `ordunit=`
names the unit being ordered. Serving, **shift-click** queues the order picked in the status bar
at the ground point under the pointer and **ctrl-click** picks the unit within 48 world units;
undo and clear are buttons. Each queue edit is written back into the URL, so a hand-built queue
is a link.

**What the zooms showed** [OBSERVED 2026-10-27, contact sheets of the engine's art at
`world` size and spacing, at `clamp`/`sharp`/`octave`, and the procedural markers the DLL then drew, on `tascene-orders.json` at 0.25×, 0.5×, 1×, 1.5×, 2×, 3×, 4×,
one fixed game tick]:

- **The engine's rule does not survive a zoom.** Scaled with the world, `pathicon` is a 3-px
  speck at 0.25× and a 44-px block at 4×, where the dots stand 192 px apart and one fits on
  screen. At 1× it is the engine's frame.
- **The defaults hold the line steady under a zoom**: `ordsize=screen` and `ordspace=lod` draw
  the art at its own size (the arrow 11 px, the move star 27–35 px), pinned to the map, moving
  48 px a second, at every zoom, which is the engine's picture at 1×.
  `orders-tuned` is that look. Any size rule that follows the zoom (`world`, `int`, `clamp`)
  makes the markers grow and shrink while the wheel turns, which reads as the line changing
  rather than the camera moving.
- **`clamp` 1..2 with `sharp`** reads at every zoom too, the arrows 11–22 px, but grows with a
  zoom in. With `octave` spacing instead, the dots stand 34–68 px apart on screen
  and crossing an octave adds or drops every other dot and moves none (each octave's dots are a
  subset of the finer one's, the march being one continuous distance); the pass rate then
  swings between 0.7 and 1.4 dots a second. At 0.25× the waypoint stars are large against the
  shrunken world; `ordmin` below 1 is the knob for that.
- **`sharp` is what makes a non-whole scale look like pixel art**: at 1.5× `nearest` draws the
  arrow's arms one and two pixels wide by turns, `sharp` evens them, `linear` blurs them. At
  whole scales `sharp` and `nearest` are the same picture.
- **`world` size with `octave` spacing does not mix**: at 3× the 33-px arrows sit 36 px apart.
  Size and spacing want the same rule.

**Checked against the game** [MEASURED 2026-10-27, the GDI backend, engine map "What each order
type draws"]: the waypoint sprite is ALP-blended over the ground pixel for pixel, the route dots
are opaque, and the sprite's frame is the drawer's `gameTime / (2·period)` rule. Those are the
three things `ordalpha=0.5` and `ordanim=engine` assume. The capture also showed the factory
case does not apply here: a right-click with a Kbot Lab selected (Interface Type 1) queued no
order at all, so a factory's rally markers were not captured.

**The DLL** ([UI markers](ui-markers.html) §6.5 is the mechanism). On the Vulkan lane
`tagpu_order.c` draws this section's defaults out of an atlas of the same `cursors.gaf`
frames: `ordsize=screen` (one texel a screen pixel, the corner on the device grid),
`ordspace=lod` with the same constants (`48 · 2^j`, the 0.65 hold, the 300 ms fade, eight levels
either side of the zoom's), `ordanim=engine`, the sprite at opacity 0.70 and the dots opaque.
Where it differs from the lab:

- **Every leg marches from the same anchor, 0.** The lab, like the engine, starts a leg's dots
  at the distance marched since its order was issued. The DLL keeps one march for the whole
  route line, so every leg's dots stand at the same phase from its start. A dot's FRAME still
  counts from the order's age (`(age / frame 0's ticks) % count`, then one frame a dot), which on
  stock data, where `pathicon` is one frame, changes nothing.
- **The march counts game ticks.** It adds `1.6 / zoom` world units for each game tick seen since
  the last frame, 1.6 screen pixels a tick at every zoom, and only for a step of 1 to 30 ticks: a
  step back or a longer one moves nothing. So a paused game freezes the dots and the game speed
  scales them; the 48 px a second is at 30 ticks a second. The fade between levels runs on the
  wall clock, as in the lab.
- **The sprite is an alpha blend, not `PALETTE.ALP`.** 0.70 of the frame's palette colour over
  what is drawn, in full colour, chosen 2026-10-27 to read more solidly than the engine's 50/50
  table; the DLL has no 0.5 setting.

**Gaps.** The lab's frame has not been pixel-diffed against a game frame at the same eye.
The ALP palette lookup is approximated in full colour (a plain 50 % mix), and so are the
sub-pixel sprite placement and the per-tick integer projection. Under `ordspace=lod` a dot
fades by opacity alone, at its own size; a pathicon with more than one frame would step its
frame by the fine level's dot index, so a dot's frame can change at a level — in the DLL as
here. The DLL's march speed has not been measured in game: it is the arithmetic the lab measured
above, not a capture.

### The presets  (`tools/tascene-presets.json`)

| Name | What it is for |
|---|---|
| `engine` | the parity lane — the only look carrying a pixel claim |
| `slope` | art not displaced, lit by the real gradient: the double-count **control** |
| `relief` | displaced at the engine's `h/2`, unlit: the geometry alone |
| `relief-sun` | both — where the art's baked-in shading double-counts |
| `half-relief` | `relief=0.5`, the middle of that axis |
| `restored` | the undithered atlases and nothing else changed |
| `restored-relief` | everything the exploration lane has |
| `orders-engine` | Classic with the engine's order art scaled with the world, a dot every 48 world units |
| `orders-tuned` | the engine's order art at its own size, its dots pinned to the map and fading across zoom levels, 48 px a second |

`serve` and `shot` reuse `ta3do`'s existing `Viewer` (`ThreadingHTTPServer`) and `shoot`
(`--headless=new` Chrome on a private X display, ANGLE/SwiftShader) rather than growing a
second copy.

### One rule for anyone editing the viewer

**No backtick in a shader comment.** The shaders are JS template literals, so a stray `` ` ``
inside one — a comment naming a variable the way prose does — closes the literal and the page
dies at parse time. The symptom is the worst kind: `tascene shot` still exits 0 and still writes
a PNG, because the shooter's error check reads the page's own error banner and the page never
got far enough to render one. The frame is simply blank. Cost one debugging cycle on
2026-09-09. The check to run after editing the viewer is `node --check` on the page's
`<script type="module">` block saved as an `.mjs` file: it catches the stray backtick in a second.
Running the block instead of checking it stops at `ReferenceError: location is not defined`, which
also means the syntax is fine.


**The coordinate convention is tagpu's, deliberately.** The extracted vertex shader maps game
`py` 0 to NDC −1, so the offscreen's row 0 is the game frame's *top* row and `gl_FragCoord.xy`
*is* the game-frame pixel — which is what the fog and scaffold rules in `tagpu_glsl.h` assume.
The page renders into an FBO exactly as tagpu does and flips only in the final composite to the
canvas. Do not "fix" the flip in the vertex shader: it would silently invert every screen-space
rule the shaders carry.

**The canvas lands on device pixels 1:1, or at an integer multiple.** `image-rendering:
pixelated` through a non-integer `devicePixelRatio` duplicates every Nth row and column, and
*which* ones shifts as the content pans — a shimmer on any fine texture that the game, drawing
1:1, never shows. Measured 2026-09-03 at ratio 1.1 (display scaling or browser zoom): 1024
backing px drawn onto 1126 device px, and the kbot lab's roof crawled on the page and not in the
game. The page sizes the canvas to `GW·k/dpr` CSS px with `k = ⌊dpr⌋`, refits on resize, and
scales pointer drags to canvas pixels so a pan is still a whole pixel; the status bar's `device`
field shows the mapping. The headless shooter runs at ratio 1, so no baseline moved.

**A lost WebGL context reloads the page.** Every GL object dies with the context and the page
builds them once, so the canvas asks for the context back (`preventDefault` on
`webglcontextlost`) and reloads on `webglcontextrestored`, three loads running at most. Measured
2026-09-23: the first page of a fresh headless Chromium on ANGLE-Vulkan loses its context
~0.4 s into loading, every later page is fine, and the symptom was the banner *offscreen
framebuffer incomplete* (status `0x8cdd`, from the dead context) — the same on the viewer from
before these changes. The SwiftShader shooter never loses it, so no shot showed it.

**Nothing proportional to the view is rebuilt per frame if it can be kept.** The wheel eases, so
one notch is thirteen to fifteen frames, and at 0.3× the view is 20 000 tiles. The Classic++
terrain is therefore kept in chunks of 16×16 tiles, nine shared vertices a tile, built the first
time each comes into view and positioned by `uShift`, with the depth key's row resolved in the
shader (`uKey`) because `rowBase()` moves with the eye; the grid normals are computed once per
`slope`. Re-emitting the view every frame had cost ~25 ms a frame at 0.3× (MEASURED 2026-09-23,
headless Chromium on the reference setup's GPU): 30–84 ms zoom frames, where the chunks give a
worst frame of 18 ms through a 12-notch zoom-out from 1× to 0.32×. The chunks render
byte-identically to the per-frame mesh with shadows off, relief and datum included. The Classic
lane's `buildTerrain`, the features and the mirror are still re-emitted per frame; they cost
about a millisecond between them.

---

## Gaps this design does not close  [state them, don't paper over them]

- ~~**Animated water.**~~ **Closed by measurement, 2026-09-05 — there is no animation to
  reproduce.** This gap used to say the engine cycles palette entries for water and that offline
  water would be static until we found which ones. Measured in the running game on two maps:
  no viewport pixel and no palette byte changes over open water, at normal speed or at +10
  ([terrain & depth](terrain-depth.html) §7). The lab's static water is **correct**, not a
  limitation.
- **No posed units.** Bind pose only. Anything about walking, aiming, recoil or sub-pixel motion
  cannot be judged in the lab as designed.
- **No fog.** G13c proved the fog shape is the engine's view-anchored corner-mask grid and
  is *not* derivable from the LOS/MAPPED source maps, so an offline pack cannot reproduce it.
  The parity diff must therefore be taken on a scene with fog off, or the fogged region masked.
- ~~**The art already contains the hill.**~~ **Measured in landing 2 — see "Does the art
  already contain the hill" below.** It does, the amount is per-map, and each map's artist
  chose a different sun. The gap is now a number rather than a worry.
- ~~**The Classic lane draws no terrain on current `main`**~~ **Closed 2026-09-23.**
  `tagpu_terr.c`'s vertex shader, which the pack extracts, is instanced with no instance buffer —
  `aCorner` per vertex (`TAGPU_TERR_QUAD`, the engine's six-corner order), one instance per cell
  of the swept grid, which the shader turns into its map cell (`uTile0` plus `(i % uCols,
  i / uCols)`) and reads that cell's tile out of the tile map, an R16UI texture (`uTileMap`);
  `uArea`, `uMirror` and `uAtlasN` say which cells draw nothing — and the viewer once fed the old
  six-float vertex, so no cell landed (65.8 % of the viewport black). `tools/tascene-render.js`
  `classicTerrain` now feeds exactly what the game does: the tile map on texture unit 7 (sent when
  the array changes), a one-texel R32UI on unit 8 for the neighbourhood keys (the lab has no
  restored atlas, so `uNbhd` is 0 and it is never read), the mirror off, and `cols × rows`
  instances. Checked against the lane's own twin on the per-instance-record feed the tile map
  replaced: `pass=terrain` in Classic against Classic++ unlit and indexed
  (`undither=0&amb=1&shadows=0&sun=off`) was **0 differing pixels** at 1×, 0.5× and 2× — two
  independent paths over one atlas. On the tile-map feed, `tools/wiki/scenecheck.mjs` pairs the
  cells the gather hands the GPU at each wiki stage's camera — read back out of the grid and the
  texture it uploaded, each drawn as the vertex stage derives it — with `tagpu_wikiscene.c`'s; the
  twin comparison has not been repeated on it, and neither feed has been measured against the
  game (`tascene ab`).
- **Minimap letterboxing convention** (how a non-square map maps into the stored picture) was
  not determined — the corner pixel is map content, not padding, on all three maps sampled.
- **Hires `.glb` parsing** leans on three.js's `GLTFLoader` in parse-only mode (read the
  attribute arrays, draw with our own code). Arbitrary exporter output may exceed what that
  path handles; the constrained subset `ta3do` itself writes is the tested case. [CLAIMED]

## Landing plan

1. **Landing 1 — the parity lane.** ● **done, A/B'd** (2026-09-03) — numbers below.
2. **Landing 2 — the exploration lane.** ● **done** (2026-09-03) — relief
   displacement, undithered atlases with the restorer cache, N·L sun, the wipe,
   `presets.json`. Numbers below.
3. **Then, and only then**, a winning prototype becomes a roadmap gate with its
   GLSL carried over verbatim. **Not started**, and landing 2 does not nominate
   one: what it produced is a measurement (below) that says a single sun cannot
   be right for both the terrain art and the units on most maps.

### What landing 1 actually built

`tools/tascene` (build / serve / shot / ab) and `tools/tascene-view.html`:

- **TNT and TDF parsers**, the TNT one self-checking every block offset against
  the header's counts on load — the same arithmetic that verified the format, so
  a misread file is an error and not a plausible-looking picture.
- **Terrain pass** reproducing `tagpu_terr.c`'s emit loop line for line,
  including the engine's truncating `sar 5` and its `ceil` column count.
- **Feature pass** reproducing `tagpu_feat.c`'s sweep rect, its projection
  (`+128/+32` baked in, `−(h00+h01+h10+h11)>>3` for the half-height shift), its
  flat/tall depth-key split, and its shadow-with-depth-writes-off rule.
- **Unit pass**: 3DO bind pose with `Create`-hidden pieces dropped, the
  quad-corner UV rule, per-face shading through the engine's real `PALETTE.SHD`
  with `tagpu_render3do.c`'s own neutral/direction calibration (measured: neutral
  row **15**, direction **+1**).
- **Shader extraction** from the three C sources, macros expanded, `#version`
  swapped. All three passes run tagpu's GLSL, not a copy of it.
- **`tascene ab`** — drives `tacli scenario load` / `eye` / `roster` / `glshot`,
  rebuilds the pack at the live eye and resolution, shoots the browser headless
  and diffs inside the viewport rect.
- **`scenarios/tascene-parity.json`** — the fog-off fixture (`--los 0
  --mapping 1`), fixed camera, two still units, nothing that moves or burns.
- **`scenarios/tascene-base.json`** — the *lighting* fixture (2026-09-03): a
  small ARM base on the open grass at eye (5888, 11840), chosen by scanning the
  map for the land-only 64×48-cell window with the fewest feature anchors (35;
  the flat east candidate had 40 and no relief). A hill at the top-left of the
  frame for slopes, a kbot lab, two extractors, a laser tower, Peewees and
  Flashes at facings that are not multiples of 90, and wrecks on the hill's
  foot. `build` only placed the map's own features until this fixture needed
  wrecks: a scenario feature with a GAF `seqname` now joins the anchor list,
  and one whose def names a 3DO `object` rides the unit mesh path posed by its
  facing — the engine draws it with the same 3DO renderer. Its depth key is
  the features' band, `tall0 + rel · rowStep` (`emitUnits` keys any `feature`
  instance so), as the native pass sorts a wreck (`encBase` 3); not A/B'd
  against the game.

Cross-checks that passed without a game running: the unit exporter produces
**189 triangles for ARMCOM, the same count `ta3do render` reports**, and the
gold shoulder panel that looked like a bug is in `ta3do`'s own quarter view too.

### The A/B, measured  [VERIFIED 2026-09-03]

`tascene ab scenarios/tascene-parity.json` against a live instance on Two
Continents at 1024×768, engine eye **(2320,720)** read back from the roster,
`--los 0 --mapping 1` (no fog). Engine GL framebuffer vs the browser, inside the
896×704 viewport rect:

| Region | Pixels | Differing | |
|---|---|---|---|
| whole viewport | 630 784 | 75 672 | 12.00 %, mean abs **0.91/255** |
| **where we drew only terrain** | 354 744 | **284** | **0.080 %** |
| where we drew a sprite or unit | 276 040 | 75 388 | 27.31 % |

**88.00 % of the whole viewport is bit-exact**, and only 964 pixels (0.15 %)
differ by more than 40 on any channel.

The terrain residue is not terrain. **232 of those 284 pixels (81.7 %) are the
mouse cursor** at (512,384), which the engine draws into the frame and we do
not; the other 52 are scattered single pixels on feature-sprite edges. So the
terrain pass reproduces `0x483FA0` at **52 / 354 744 = 0.015 %** — consistent
with G13b's own "0 differing pixels" for the same blit.

The sprite residue is **one known divergence, inherited rather than introduced**:
tree *bodies* are pixel-identical, and the difference is the shadow. The engine
remaps shadow pixels in palette space through `PALETTE.ALP`; we do tagpu's
`frag = vec4(rgb * 0.5, 0.5)` premultiplied blend, so it is smooth where the
engine dithers. G13a already recorded exactly this gap for tagpu's own feature
pass. `palettes/palette.alp` is on disk (256×256) and shipping it in the pack
would close it — not attempted here.

Two unit-level gaps the A/B exposed, neither a placement error:

- **The anchor is exact.** Computed screen anchor (512, 384) equals the engine's
  own `roster screen=(512,384)`, and the TNT height at that cell (**96**) equals
  the engine's runtime height — so the heightmap read and the
  `worldZ − h/2` projection are both right.
- **Our commander is visibly brighter than the engine's.** Team colour is a
  **GAF frame table**, not a palette-band remap: a multi-frame entry carries one
  *separately painted* frame per player and the engine draws `frame[player colour]`
  (file-formats.md §3, live-verified). tascene takes frame 0 for every entry.
  The suspect is named there: **ARMCOM's torso takes its owner colour from
  `glow` — 8 frames, in `armbldg.gaf`** — and `glow` is exactly the entry whose
  yellow faces this build already had trouble with. Frame 0 *is* player 0's ramp
  and the fixture's commander is owner 0, so this should agree; it visibly does
  not. **Named mechanism, unmeasured cause** — a per-frame histogram of `glow`
  against the engine's pixels would settle it.
- **Team colour is a certain gap for other players' units**: frame 0 for
  everyone means an owner-1 unit wears owner 0's colours. `ta3do` takes frame 0
  too, so this is shared, not a tascene regression.
- **Yaw is still unverified.** The fixture places the commander at facing 90; a
  facing-45 fixture is what would actually settle `facing + 180`.

### Three bugs the build found, all worth keeping written down

- **Intra-model depth is not optional.** `tagpu_native.c` gives every vertex
  `encBase + clamp((2y − z)/256, ±1.8)` — "squeezed into the ±2 gap between row
  keys" — and the world position per *vertex*, not per unit. With one depth key
  for a whole unit, GL_LESS keeps whatever drew first and the commander's yellow
  `GLOW` torso panels drew over its own front. It looked like a texture or
  palette bug and was neither.
- **The shader extractor's `\s+` crossed newlines**, so the header guard
  `#define TAGPU_GLSL_H` (empty body) swallowed the macro after it and that
  macro silently ceased to exist. It surfaced as a hard "unknown macro" error
  only because expansion refuses to guess — which is why it refuses.
- **The extractor only knew `TAGPU_GLSL_*`**, and shader bodies also use plain
  value macros from the same header. Merging main brought in the tile-seam fix,
  whose terrain VS reads `- vec2(" TAGPU_EDGE_NUDGE ")`; the extractor dropped
  the token and emitted `vec2()`, which does not compile. **This is the
  extract-don't-copy decision paying for itself on its first merge** — a
  hand-maintained copy would simply have gone on rendering the old shader, and
  the browser would have quietly stopped matching what tagpu ships.

And a fourth, found by the A/B rather than by the build: **`ab` trusted a zero
eye.** `tacli scenario load` returns when the applier has answered, but the
overlay logs its roster block on its own cadence, so the newest `units:` line can
still be the one from boot — whose eye is `(0,0)`. The first run built the browser
frame at eye (0,0), diffed it against a real game frame and reported a
meaningless **94.63 %**. That number looked like a result. `ab` now polls until
the roster has both a non-zero eye and units, and dies saying so if it never
settles.

### Still open on landing 1

The A/B **has** been run — the numbers are above. What it left open:

- **Feature shadows** use an RGB blend where the engine uses the `PALETTE.ALP`
  palette-space remap, which is the whole of the sprite residue. This is tagpu's
  existing gap (G13a), not a new one, but tascene could close it first —
  `palettes/palette.alp` is on disk, 256×256.
- **Owner colour**: frame 0 for every entry, so any unit not owned by player 0
  wears player 0's ramp.
- **Yaw is unverified**: the fixture is at facing 90, which looks plausible from
  every angle. A facing-45 fixture settles `facing + 180`.
- **The mouse cursor is counted against us** — it is engine-drawn and we do not
  draw it, and it is 232 of the 284 terrain-classified differing pixels. The diff
  should mask it, or the fixture should park the pointer outside the viewport.
- **No tests for `tascene`** (`ta3do` and `tacli` both have suites).

### What landing 2 actually built

The exploration lane, in `tools/tascene-view.html`'s own **lab shaders** — kept
outside the pack and checked in, as the shader-sharing decision requires, and
written to stay portable back into `tagpu_glsl.h` if one wins (same uniform
names, same premultiplied output).

- **Relief.** The same 32-px tile grid, each cell split into **four 16-px
  quads** so every `mapattr` height gets a vertex and the tile's UVs are
  quartered with it. Nothing about the art's mapping changes — only where its
  corners land. `relief` scales the displacement; the normals are central
  differences over the heightfield and are real at every `relief`, which is what
  makes `relief=0` a *control* rather than an off switch.
- **Undithered atlases.** `build --undither[=PRESET]` packs restored
  true-colour atlases for terrain, features and units beside the R8 ones. Per
  tile, with no neighbour context — that is the 2.03/255 edge-ring measurement
  above cashed in.
- **The N·L sun**, one direction and one rule (`LAB_LIGHT`) for terrain, unit
  faces and feature sprites, evaluated **per pixel** in the fragment shader
  wherever there is a normal to evaluate it on — which is where a local light
  (a laser, an explosion) will join it, as a term that varies across one face.
  A 3DO's faces are flat, so its per-pixel value equals the old per-face one
  (byte-identical with the sun off); a smooth model would only put a different
  normal on each vertex. A sprite is a billboard with no normal of its own, so
  it takes **the ground's lambert at its own anchor cell** (`lambertAt`, the
  rule's JS twin): a tree on a shaded slope sits in the shade instead of on
  top of it.
- **Level ground takes exactly 1.0.** The art is already lit (`artlight`,
  below), so the lambert is divided by what a level normal receives —
  `amb + (1−amb)·sin(el)` = 0.870 at the defaults — and the sun only modulates
  by the tilt from level. Before this the lane rendered every level cell at
  0.870, a second sun on top of the artist's, and read 13 % dark against
  parity in any wipe. Measured on the hilly viewport at eye (4864, 11392): with
  `slope=0`, so that every normal is level, the lane is now **0 differing
  pixels** against parity where it was 626 776 of 630 784; at the default sun
  its mean brightness is **0.988×** parity's, from 0.859× (the residual is the
  tilt itself — a tilted normal's N·L averages a little under level's). Unit
  faces take the same factor: their shade is the old one × 1.1505 (median over
  325 unit pixels; predicted 1/0.870 = 1.1494).
- **Cast shadows** (2026-09-03), a depth map along `shadowsun` with a
  PCF/PCSS-lite read-back inside `LAB_LIGHT`. The first cut cast them from
  the terrain's north-west sun, down-right — physically consistent and wrong:
  the engine leans every shadow **up-right** (`shadowsun`, above), which is the
  look, so the lab now runs the engine's three suns. At the defaults on the
  base fixture **5 586 pixels** change against `shadows=0` — short shadows, a
  quarter of the height, mostly under the caster; a Peewee's visible sliver
  sits +4 px right of its feet. From the north-west sun they were 10 259, the
  unit casters alone 9 101 with a fully dark core (p10 of shadowed/lit =
  0.405) and a soft edge (median 0.737), hard (`penumbra=0`) 6 966 at median
  0.556.
- **The shadow found a missing wall.** With the engine's slant the kbot lab
  showed a hard dark block exactly the pad's width below the pad, soft or
  hard, where the engine capture shows the pad's south wall. The wall was
  drawn and then lost: the exploration lane's terrain carried **per-row
  depth keys** (`labD.terrain + rel·rowStep`, step 4) so that a relief-lifted
  southern cell could cover a northern unit, while a unit's vertices all carry
  its anchor row's key ±1.8 — so every terrain row south of the anchor sat in
  front of the parts of the unit reaching into it, and a building six rows
  deep lost its south wall to the grass. Invisible until the roof's shadow
  fell on that grass. At `relief=0` nothing rises, so the terrain now takes
  parity's one flat band and the per-row keys only when relief is on; the
  `relief` preset is unchanged. Parity itself never had the problem, which is
  why the wall is in every engine capture. What the engine actually does with
  a **mobile** unit's shadow, for the record (`shadows-cloak.md`): the unit's
  own silhouette, blackened, blitted **5 px to the right** at ground height —
  not a projection at all; only structures and wrecks get the slant. The lab
  projects everything; `shadowsun=270,79` leans a 26-unit Peewee's shadow
  about 5 px due right if that drop-shadow look is wanted.
  The **receiver-plane depth bias** is what makes the heightfield usable as a
  caster: the blocker search's own upslope texels were 57 920 pixels of haze on
  the hill before it and are 786 after. Every receiver's world point is the
  one it *depicts*, not where it is drawn — the art at grid row G shows world
  `Z = G + h/2`, so a unit drawn at `wz − wy/2` casts at its own feet. Wrecks
  cast and receive through the unit path. Not yet: sprites as receivers, and
  a second cascade for zoom-out.
- **The wipe and the presets**, described under "Using it".

### The exploration lane, calibrated against the parity lane  [VERIFIED 2026-09-03]

Two lanes in one page is exactly the arrangement where one quietly starts
changing the other, so both directions were measured rather than assumed.

- **The parity lane did not move.** The same pack shot before and after the
  rewrite is **byte-identical** (`md5 60adadd4334a9ab7e1027cd1090e0175`). That
  md5 is the `ss=1` frame; since the default became `ss=2` (2026-09-03) the
  default frame is `md5 4549242d3e8ff29dfd52f3c42be0dbb8`, and `ss=1` still
  gives the old one — the box composite at n = 1 is the old single tap.
  **Padding the unit atlas moved it by 11 pixels, deliberately** (later the
  same day): `ss=1` is now `md5 9c9ab215099e581288b24cc47d41f9be` and the
  default `md5 6f7ad6b122591d6db2a2b028938be5b3`. All 11 are on the commander
  and all 11 were `(0,0,0)` before — fragments whose collapsed n-gon UVs land
  exactly on the frame's far edge, which `NEAREST` resolved to the empty atlas
  texel past the frame and now resolves to the frame's replicated edge, as the
  engine's rasteriser clamps. The viewer alone leaves the old pack at
  `60adadd4…` exactly; the pack layout is the whole difference.
- **The exploration lane reduces to it.** At `relief=0&sun=off` — the whole lab
  path: 16-px mesh, quartered UVs, lab shaders, lab depth keys — the frame is
  **0 differing pixels out of 630 784** against the parity lane, terrain and
  feature sprites together, on the hilly viewport at eye (4864, 11392). So a
  difference seen in the exploration lane is the relief or the light, and never
  the re-tessellation. With the sun **on** and `slope=0` it is also 0 differing
  pixels, which is the level-ground normalisation being exact.

Two lane differences remain by construction, both located rather than guessed:

- **Flat-feature depth, 315 px (0.050 %) on the parity fixture.** The parity
  lane gives every flat feature a key in one global 0.40–0.50 band, so a rock is
  behind every tall feature whatever row it stands on; under a **per-row
  heightfield** that band would sit behind the ground itself, so the lab keys
  flat features per row like everything else. The 315 differing pixels are all
  rocks that the engine's band hides behind trees anchored further away.
  Isolated by shooting the buckets separately: **bodies 315, shadows 0**, and
  unchanged when the tall-feature column term is put back to the parity 1.5 —
  so it is the flat key and nothing else.
- **Units, the remaining 365 px at the fixture eye.** The lab unit shader reads
  vertex slot 3 as a **lambert** where tagpu's reads it as a `PALETTE.SHD` row /
  31 — same buffer, same stride, one float re-meant. That is the whole
  difference between the two shading philosophies, and it is the decision
  ("undithered drops the LUT") made visible.

### The restorer's reference was TF32 until 2026-09-05

The pack's `atlas.rgba.bin` is the reference the game's restorer is diffed against, and until
2026-09-05 it was computed by torch on CUDA with cuDNN's **default TF32 convolutions**. That is
invisible in PSNR and visible in bytes: the first fp32 GLSL run differed from it on 0.63 % of
interior bytes, all by one level — the same 0.006-level figure §2.5 of [renderers](renderers.html)
had recorded for DirectML against the same pack, so the ONNX path had been measured against TF32
too. `unditherer/infer.py` now pins `allow_tf32 = False` for both cuDNN and matmul, and the
undither cache's magic went `TSU1 → TSU2` so every cached frame was recomputed (5,154 frames,
a couple of minutes on the 4070). Against the strict reference the GLSL restorer differs on
0.0012 % (179 bytes of 15.5 M, max 1 level) on the GPU and 0.0011 % on SwiftShader.

### The colour key in the lab  [MEASURED 2026-09-05]

*The lab's `restore=glsl` lane was removed on 2026-09-27 with the game's fragment backend; the
colour-key stand-in it settled is the game's compute FILL today ([The fp32 compute
restorer](compute-restorer.html)). This is the record of what it measured.*

`restore=glsl` also restores the pack's feature atlas (51 keyed, non-square frames on Two
Continents' fixture) through the very shaders the DLL runs, and it is where the lazy GAF restore's
two open questions were answered before the engine half was written: the batcher that mixes sizes
in one batch (the lab's `batchFrames` is the DLL's `form_batch`, class ladder and slot grid
included — four batches here, one of them a 5×5 grid) and the colour-key stand-in. Against the
pack's TELEA-inpainted reference the far band — opaque texels beyond the model's depth of any
keyed texel — is **exact (max 0)**, and the near band differs by a **mean of 0.41 levels, 92 % of
bytes within 1, one byte at 23**; the numbers, the picture and the bar decided for it are in
[renderers](renderers.html) §4c. The bench pays 22 ms of GPU for the features against 1.15 s for
the tiles. `restore=glsl` puts the viewer's unit-0…5 bindings back as it found them, which the
first version did not (its slot tables sat on the fog units, its key table on the feature atlas).

### The restorer, cached  [VERIFIED 2026-09-03]

Two Continents, `learned` preset: **5 154 frames** (5 062 tiles + the feature
and unit textures) in **55 s cold**. The cache is keyed by the frame's own
**content** — `sha256(preset ‖ w ‖ h ‖ transparent ‖ pixels ‖ palette)` — not by
`(map, preset)`: tiles recur between maps and between builds, and a content key
cannot go stale. Warm, the same build takes **7.3 s**, which is what a build
with no `--undither` at all costs, and the atlas is **byte-identical** to the
cold one. Writes are `tmp` + `replace`, so two builds can share one cache.

### Does the art already contain the hill?  [VERIFIED 2026-09-03]

The question the exploration lane exists to answer, and it now has a number.
Method — and it is a verb, `tascene artlight --map <name>` (or `--all`), ~2 s a
map: for every 16-px cell steeper than ~14° (`--steep 0.25`), correlate the
**mean Rec.709 luminance of the tile quadrant painted there** against the
**N·L that quadrant's own gradient would receive**, sweeping the sun's azimuth
in 15° steps at the engine's elevation of 53.1°. A directional signal shows up
as the **amplitude** of the resulting sinusoid; a material confound — steep
cells simply being painted with darker rock — shifts its **offset** instead, so
the two are separable.

Four maps as worked examples:

| Map | steep cells | peak | trough | amplitude | offset | r at the engine's own sun |
|---|---|---|---|---|---|---|
| Two Continents | 82 481 | **+0.173** @ az 240 | −0.161 @ az 60 | 0.334 | +0.006 | **+0.014** |
| Gods of War | 13 907 | **+0.213** @ az 285 | −0.227 @ az 120 | 0.440 | −0.007 | +0.177 |
| Painted Desert | 70 958 | **+0.517** @ az 270 | −0.324 @ az 90 | 0.841 | +0.097 | +0.359 |
| Metal Heck | 7 700 | **+0.666** @ az 315 | −0.555 @ az 135 | 1.221 | +0.056 | **+0.659** |

### …across all 275 stock maps  [VERIFIED 2026-09-03]

`tascene artlight --all --json`, ~11 min. 275 maps read, **273** with at least
2 000 steep cells (the other two are effectively flat and were dropped).

| | median | p10 | p90 | max |
|---|---|---|---|---|
| **amplitude** — the directional signal | **0.501** | 0.255 | 1.011 | 1.385 |
| **&#124;offset&#124;** — the material confound | **0.060** | — | 0.148 | 0.300 |
| **r at the engine's own sun** (az 324.5) | **+0.191** | +0.018 | +0.457 | — |

**The art is lit — on nearly every map.** Only **8 of 273** have an amplitude
below 0.15, and the confound stays an order of magnitude smaller than the signal
throughout, so this is a direction and not steep cells simply being painted with
darker rock.

**But not from where the engine thinks.** The amplitude-weighted circular mean
of the peak azimuths is **277.5°** (concentration R = 0.79) — the screen-left,
about **47° counter-clockwise of the engine's own unit light at 324.5°** — and
only **61 of 273 maps (22 %)** peak within 22.5° of it. The mode is az 240
(47 maps) and **252 of 273 (92 %)** peak somewhere in the 225–345 arc, so TED
artists agree the sun is up and to the left, and disagree about the rest.

Three things follow, and they are the useful output of landing 2:

1. **`relief=1` plus a sun double-counts, by an amount that is a property of the
   map**, not of the renderer. At the engine's own sun: **40 maps score r ≥
   +0.4** (the art already carries most of that light — Metal Heck is one),
   **75 score ≤ +0.1** (almost none — Two Continents is one, at +0.014), and
   **23 go negative**, i.e. their art is lit from the other side and a sun there
   fights the painting rather than reinforcing it.
2. **A single sun cannot be right for both layers on most maps.** The units are
   lit from az 324.5 by the engine itself, and the terrain art disagrees on
   78 % of stock maps. Any "add lighting" gate has to pick which layer to
   respect, or relight the terrain art rather than multiply it — and if it
   picks per map, `artlight`'s peak azimuth is the number to pick with.
3. **"Relief looks wrong" was the right thing to leave open.** It is not one
   answer. The honest knob is `relief`, and `half-relief` exists because the
   answer is somewhere on that axis and not at either end.

The correlation is a **screen, not a proof**: brightness varies for reasons
other than light, and r ≈ 0.19 explains ~4 % of the variance on the median map.
What it establishes is the *direction*, its *strength ordering* and the fact
that the disagreement with the engine's light is systematic rather than
anecdotal — which is what the lane needed.

### The seam that came back  [VERIFIED 2026-09-03]

Reported from the live page: *"explore version has blue bars between tiles."* It
was the tile seam, and the diagnosis is worth keeping because it is a good
example of a lane inheriting a bug the other lane cannot see.

`tagpu_terr.c` fixed this in G13h with a **guard rail**: cells sit
`CELL_PITCH = 34` apart and the border texel is a *copy* of the cell's edge
row/column, so a fragment centre landing exactly on a quad's far edge — which
interpolates `v` to exactly `v1`, and `GL_NEAREST` resolves to
`floor(v1·H)` = the first texel of the **next** cell, an unrelated tile 64 cells
later in the atlas — reads the right colour instead. **tascene's pack was still
building the pre-guard flush 32-pitch atlas.**

The parity lane never showed it: its quads are integer-aligned, so no fragment
centre ever lands on a cell edge. **The exploration lane displaces y by
`relief·h/2`, which is a half-pixel whenever the height is odd**, and the
hairlines came straight back — visible as blue only where the wrong cell
happened to be water, which is why they read as "blue bars".

Measured by rebuilding the pack with the guard and diffing the two, which is
exact: the guard changes nothing *except* the samples that used to fall off the
cell, so the difference **is** the seam set.

| eye | `relief=0` | `relief=1` | `relief=1` + `undither=1` |
|---|---|---|---|
| 4864,11392 | **0** | 13 660 px / 704 rows | 16 070 px |
| 2560,10496 | **0** | 4 142 px / 698 rows | 6 657 px |
| 640,1408 | **0** | 7 819 px / 695 rows | 10 931 px |
| 4736,7168 | **0** | 6 371 px / 701 rows | 9 830 px |
| 2256,768 (the fixture) | **0** | 14 858 px / 605 rows | 17 773 px |

Two things that table says, and neither was obvious from the symptom:

- **It was never one line.** Thousands of pixels across ~700 of the 704 rows, at
  every `y mod 16` phase. A displaced heightfield puts *every* quad row at some
  fractional offset, so the visible blue hairlines were only the subset where
  the neighbouring cell was water.
- **`relief=0` is 0 px on every eye**, which is `tagpu_terr.c`'s own claim
  ("the quad still spans 32 texels, so sampling at 1:1 is bit-identical to the
  un-padded atlas") holding in the lab. That is also why the parity fixture shot
  is still `md5 60adadd4…` after the change (at `ss=1`; the calibration
  section carries the two later re-baselines, `ss=2` and the padded unit
  atlas), and why the exploration lane still reduces to the
  parity lane at 0 differing pixels of 630 784.

The extracted fragment shader's own comment had been asserting the guard all
along — *"a fragment landing exactly on the far edge reads the cell's replicated
guard texel rather than the next cell (CELL_PITCH)"* — while the pack it was
sampling did not provide one. **Extracting the shader does not extract the
invariants it depends on**, and this is the second time that has bitten (the
first was `TAGPU_EDGE_NUDGE` going missing after a merge). Worth a check on any
future pack-format change: the C source is authoritative for the *data layout*
too, not only for the GLSL.

### Still open on landing 2

- **Landing 1's list above is untouched** — none of it was in landing 2's scope,
  and `tascene` still has **no tests** while `ta3do` and `tacli` both have suites.
- **No smoothing.** The undithered atlases are sampled `NEAREST`, like the
  indexed ones. The `CELL_PITCH` guard is a *one*-texel replicated border, which
  is what `NEAREST` needs and not what `LINEAR` needs — bilinear would still
  blend toward the neighbouring cell over the outer half-texel. A `filter=linear`
  knob wants a wider border, or explicit UV clamping in the shader.
  Deliberately not attempted here rather than shipped looking broken.
- **The exploration lane runs at zoom 1 by construction.** The lab shaders drop
  `uZoom`/`uZoomC`; the parity lane keeps them because tagpu's shaders have them.
- **Water is still static** in both lanes, for the reason in "Gaps" above.
- **The double-count measurement is a screen, not a proof** (see its own
  caveat). It now covers all 275 stock maps, but it says nothing about *what to
  do*: relighting painted art means removing the light already in it, and
  nothing here estimates that.
- **Nothing has been carried back into `tagpu`.** Landing 3 in the plan is
  deliberately not started, and landing 2's own finding — that the terrain art
  and the units disagree about where the sun is on three of the four maps
  sampled — is an argument for choosing carefully rather than for shipping the
  sun as it stands.
