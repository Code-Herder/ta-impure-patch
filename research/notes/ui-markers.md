# UI markers — selection rects, health bars, order & build-queue markers

*Static map of every engine-drawn per-unit marker in `DrawGameScreen 0x468CF0`:
who draws it, from what state, and exactly where it lands in the frame order —
so the native GL scene pass knows what its unit overdraw covers and what it must
re-draw itself. All addresses are VAs for our pristine build (ImageBase
`0x400000`, md5 `8e74a1dffa1f5988624c52048f5b20cd`); disassembly via
`objdump -d -M intel`, decompiler output from a scratch copy of
`tools/ghidra-projects/TA.gpr`. Frame anchors are from `terrain-depth.md` §3.*

Evidence tags as in `terrain-depth.md`: **[BINARY-VERIFIED]** = instructions/
decompiler output read for this build this session. **[CORPUS]** = TADR/`tamem.h`
name cross-checked against our bytes. **[INFERRED]** = my reading, not yet
runtime-confirmed. `main` = `*(void**)0x511DE8` (the `TAdynmemStruct`).

> **Status after G13p (2026-09-05): TAKEN, PORTED WHOLE, and the capture is gone (§6.4).**
> Every marker on this page is ours,
> and the engine's 8bpp surface inside the viewport is **99.98 % key with nothing left
> on it but the mouse cursor** (measured, 112 px of 630 784). `tagpu_markown.c` +
> `tagpu_mark.c` + `tagpu_order.c`; what follows is still the RE this page always was, and
> it is what those three modules were written from — but read §6 first for which half of it
> we reproduce and which half we let the engine draw for us.
>
> The gate was not "draw markers", it was **free view zoom**. These were the last
> engine pixels anchored to a WORLD position; everything else in the frame is either
> ours or genuinely screen-space (side panel, minimap, top bar, chat, dialogs), which
> must stay at 1:1 at any zoom. A marker left engine-drawn is a marker frozen at the
> unzoomed projection — invisible at 1×, a ghost at anything else.
>
> **On the Vulkan lane the selection rectangle is drawn by the marker pass** (since
> 2026-09-23), depth-tested so it keeps its place in the unit sweep, and pixel-exact against
> the engine's own Bresenham at any supersample — §1, *On the Vulkan lane*. Between landing
> 11-3 of the vulkan-only plan and then, nothing drew it and a selected unit showed no rect.

---

## Summary — the six things to know

1. **Only the selection rectangle interleaves with unit pixels.** It is drawn
   per-unit *immediately before that unit's `DrawUnit`* inside both sweeps
   (ground `0x4699EB`, airborne `0x469B8A`). Every other marker — health bars,
   group digits, order/waypoint/build-queue markers, range circles, the build
   cursor, the band box — draws **after all units** (between hook 8 `0x469BD7`
   and hook 9 `0x469D2C`, or after fog). [BINARY-VERIFIED]
2. The selection marker is a **vector rectangle, not a sprite**: the unit's 3DO
   model XZ bounding box at its lowest Y, **rotated by the unit's heading**, four
   `DrawLine 0x4BE950` calls in GUI colour 0xA (green). Gated on `main+0x37F2F`
   bit2 — console command **`SelBoxes`**, default ON (`or …,4` @ `0x430E84`).
3. **Health bars** (`DrawHealthBars 0x46A430`, sole caller `0x469CB9`): a
   35×5 px `DrawBar` rect 10 px below the unit's projected feet, for **every
   HotUnit owned by the watched player** — no damage or selection condition —
   gated only on `main+0x37F06` bit0 = the registry option **`damagebars`**.
   Enemy units never get engine bars. Group digits (`unit+0xAC`, drawn as text)
   live in the same block.
4. **Order/build-queue markers draw only while SHIFT is held** (hotkey id `0xF9`
   → `GetAsyncKeyState(VK_SHIFT)` via `KeyboardHotkeySampler 0x4C1B80`), plus
   always for the unit under the mouse cursor / camera-tracked unit. The walker
   `0x48CC30` → `0x439B30` iterates each unit's order list; a per-order-type mask
   (`*(0x512344)`, stride 0x19, `+0xC`) picks up to five drawers: build-site
   rect, marching dotted route line, target circle, target sprite, range
   circles. All of it lands **after units, before fog** (fog darkens it).
5. **The build-cursor footprint rect and the drag band box draw after fog**
   (`0x469EC5/0x469F1E`, `DrawTranspRectangle 0x4BF8C0` ×2, double outline) —
   they are never fog-darkened and always survive anything drawn in the world
   section.
6. For the native pass: if our GL unit overdraw replaces the engine's unit sweeps
   *in place* (between terrain and hook 8, per `terrain-depth.md` §6.5), every
   marker except the selection rectangle survives untouched. **Only the selection
   rectangle must be re-drawn by us** (or re-ordered); §5 has the full table.

---

## 1. The selection rectangle — `DrawUnitSelectBoxRect 0x46A530`

**Convention:** stdcall(OFFSCREEN* ctx, UnitStruct* unit), `ret 8` @ `0x46A605`.
[BINARY-VERIFIED]

**Exact call sites (the only two in the binary — full-image scan):**

| VA | Sweep | Condition |
|---|---|---|
| `0x4699EB` | ground row sweep (§3.3 of terrain-depth) | `(unit->stateMask&3)==1 && drawUnits && (stateMask&0x10)` — then `0x469A00 DrawUnit` follows if `unit+0x9A` (model) non-null |
| `0x469B8A` | airborne/non-ground sweep | `(stateMask&3)!=1 && (stateMask&0x10)` — then `0x469BA3 DrawUnit`; whole block gated on `drawUnits` at `0x469B0B` |

So the marker is painted **under the unit's own sprite and under everything
drawn later** (later rows' units, tall features, projectiles, aircraft). Both
selected ground and selected airborne units get it; the airborne one draws after
all ground content but still before that aircraft's own sprite.

**Body** [BINARY-VERIFIED, decompiled]:

```c
void DrawUnitSelectBoxRect(ctx, unit) {
    if (!(main->b37F2F & 4)) return;               // "SelBoxes" toggle, default ON
    model = MODEL_PTRS[unit->UnitID];              // *(main+0x14377)[u16 at unit+0xA6]
    FUN_004CB650(model, &min, &max, 0);            // whole-3DO-tree AABB, 16.16 model space
    pts[4] = { (min.x,min.y,min.z), (max.x,min.y,min.z),
               (max.x,min.y,max.z), (min.x,min.y,max.z) };   // flat rect at LOWEST model Y
    pos = { unit->XPos(0x6A) - eyeX<<16, unit->YPos(0x6E), unit->ZPos(0x72) - eyeY<<16 };
    FUN_00467A50(ctx, &pos, pts, &unit->rot /*+0x64, 3 angles*/);
}
```

- `0x4CB650` → `0x4CB6A0`: a `Model3DONode` walker (child `node+0x30` / sibling
  `node+0x2C`, vertex array `node+0x24`, count `node+0x04`, piece offset
  `node+0x10/14/18` accumulated into the child's) — but **not the whole model's
  bounding box**, and not the unit def's footprint either. Three things decide
  what actually goes in, all read off the disassembly 2026-09-08
  [BINARY-VERIFIED]:
    - `0x4CB650` **seeds both min and max with `{0,0,0}`** (`0x4CB65D`..`0x4CB675`),
      so the model origin is always inside the box;
    - the walker **skips any node with fewer than three vertices**
      (`0x4CB6D9` `cmp $2,eax; jle`) — the same threshold that makes a piece
      undrawable at `0x45AF1B`;
    - and it recurses into the child and the sibling **only when its fourth
      argument is non-zero** (`0x4CB780` `test ebp,ebp; je`). The select box
      passes **0** (`push $0` @`0x46A55A`), so the walk never leaves the root.

  So the rect is the **root piece's own vertices, offset by its own
  `+0x10/14/18`, unioned with the origin** — a Stumpy's hull, not its barrel.
  *[CORRECTED 2026-09-08: this said "the whole model's bounding box", and the
  native pass believed it. Measured against the engine's own rect at 1x, the
  whole-tree box is ~11 px taller with the bottom edges aligned.]*
- `0x467A50` (stdcall ×4, `ret 0x10`): rotates each corner by the unit's
  rotation via `0x4B6CC0(corner, out, &unit->rot)` (scratch buffers
  `*(main+0x14383)` rotated vecs, `*(main+0x14387)` screen points), projects with
  the standard rule — `sx = (rot.x+pos.x)>>16 + 0x80`,
  `sy = (pos.z − rot.z)>>16 − ((rot.y+pos.y)>>16)/2 + 0x20` — and draws the
  4-line loop `p0→p1→p2→p3→p0` with `DrawLine 0x4BE950`. [BINARY-VERIFIED]
  **Each term is truncated on its own, and the halving is a `sar 1` on the
  already-truncated height** (`0x467AB5`), so `floor(a) − floor(floor(b)/2)` —
  folding the two into one float expression is a pixel out on some edges.
  `pos` is `{XPos(+0x6A) − eyeX<<16, YPos(+0x6E) — the altitude, ZPos(+0x72) −
  eyeY<<16}`, and the four corners come back through the scratch buffers, which
  is what makes them peekable: `*(main+0x14383)` holds the four rotated vectors
  (16.16, three dwords each) and `*(main+0x14387)` the four screen points
  (two ints each) of **the last box drawn** — the cheapest oracle there is for
  a redraw of it.
- **Colour:** one byte, `main+0xDD5` = GUI palette colour **index 0xA** (the
  same entry the healthy health-bar fill uses — green).
  `GetGuiPaletteColor(ta,i) = *(u8*)(ta+0xDCB+i)` per `composite-buffer.md`.
- **Gate:** `main+0x37F2F` bit2. `0x37F2F` is a word of display/debug toggles
  flipped by internal console commands; the bit-2 toggler `0x416E00` is bound to
  the command name **"SelBoxes"** (`.data 0x50216C`, table entry `0x502100`),
  and game init sets the bit (`or byte[main+0x37F2F],4` @ `0x430E84`) so boxes
  are on by default. (Same word: bit3="TreeDeath" `0x416E30`, bit4="NoShake";
  TADR calls the word `SoftwareDebugMode`.) [BINARY-VERIFIED]

No other marker is attached to selection inside the sweeps — the "circle" of TA
is really this rotated square.

### Our redraw of it — what it took to land on the engine's pixels

`tagpu_native.c` re-draws this rect (the only marker interleaved with the unit
draws, so the engine's own is under our pixels). **[MEASURED 2026-09-08]**, all
of it against the engine's own box: `mark.on=noselbox` hands the rect back while
everything else stays ours, so both boxes land in the **same** `glshot` and a
moving unit compares cleanly. Fixtures `scenarios/selbox-facings.json` (three
tanks at facings 45, 135 and **200** — the 200 is the one that shows a wrong
rotation *sense*, since ±45 and ±135 are the same diamond) and
`scenarios/selbox-slope.json` (the same three at 200 across a hillside, where
the tilt words are large). Four things had to match, and each was a real
difference:

- **The rotation sense.** The corners take `0x4B6CC0`'s triple: `(x,y)` by the
  word at `+0x00` of the angle triple, then `(y,z)` by `+0x04`, then `(x,z)` by
  `+0x02` (read off `0x4B6CD6`/`0x4B6CF6`/`0x4B6D1B` — the *argument* order, not
  the `PrimitiveStruct` field order), each step `a' = a·cos − b·sin`. Passed
  `&unit->rot`, that is `Rz(+0x64)` on `(x,y)`, `Rx(+0x68)` on `(y,z)`,
  `Ry(+0x66)` on `(x,z)`. **The transposed form is a rotation by −heading**: the
  rect turns *against* the unit, which is what this loop did until 2026-09-08.
  At heading 20° (`facing 200`) our screen edges were 19.5°/111.8° where the
  engine's were 159.2°/68.2° — an error of exactly 2×heading, invisible at any
  multiple of 45° and unmistakable everywhere else.
- **The tilt words are live.** `+0x64` and `+0x68` carry the terrain's bank and
  pitch: 0 and ±1.8° on the flat, but **17.4° of bank and −22.1° of pitch** on
  one Two Continents hillside and −30.7° of pitch on the next tank along.
  Heading alone put 15–36 % of the engine's box pixels on ours there against
  41–51 % for the full triple.
- **The bounds are the ROOT PIECE plus the origin**, per the corrected §1 above,
  not `aabb_walk`'s whole-tree box (which stays what it is — the shadow pass's
  model height measures against the lab). With the right bounds every pixel of
  ours came within 1.41 px of the engine's own quad, from 58–62 % within 1 px
  and up to 12 px out before.
- **And the line has to be a line.** The engine's is four Bresenham runs
  (`0x4BE950`), one fully coloured pixel per major-axis step. Ours was a GL
  hairline in a 2x supersampled buffer — **the driver clamps aliased line width
  to 1, measured: `glLineWidth(ss*3)` draws pixel-identically to
  `glLineWidth(ss)`** — so it resolved to a half-lit smear: our box read
  (66,136,56) and dimmer where the engine's is a flat (83,223,79). It is now
  drawn into the **1x FBO right after the box-downsample**, where a GL line is
  the engine's own rule, with the supersampled depth blitted down so it still
  sits under its own unit (`gpu-status.md` §2.2). 100 % of our box pixels are
  then exactly (83,223,79), and the engine's own box differs from ours on 5–18
  pixels of ~110 — every one of them either a Bresenham step landing on the
  other neighbour, or a pixel where ours is correctly hidden behind the unit
  and the A/B's engine box (composited over our whole world) is not.

### Drawing it as geometry instead — `tagpu_selgeom.on` (2026-09-11)

> **THE LEVER IS GONE; THE MEASUREMENTS ARE WHY THIS SECTION STAYS.** `tagpu_selgeom.on` and
> the `selAt1x` detour it toggled were both halves of the GL unit pass, deleted with it in the
> vulkan-only plan's landing 11-3. Nothing below is a knob any more. It is kept because the
> numbers are the only record of what a one-pixel rect costs under each strategy. The Vulkan
> lane inherited neither strategy: it draws the rect a third way, in the next section.

The 1x detour above only exists because a GL line's width is not ours to set. It
needs a buffer at the game's own resolution to draw into, so under
`tagpu_devres.on` — where the composite reads the supersampled buffer and there
is no resolve — the condition goes false and the rect falls back to the main
pass at `ss`, one supersample wide, ~0.75 of a device pixel at `k = 1.5`. That
is the single reason `devres` is opt-in.

`tagpu_selgeom.on` emits each edge as **two triangles** instead: a band of `w`
game pixels (`w=<n>`, default 1; `wdev=<n>` states it in device pixels and
converts by `k = vp_w / gw`), so the width is a number we choose and no driver
capability is asked for. Three construction facts, each of which was a real
difference measured against the shipped path:

- **The band is expanded along the edge's MINOR axis, not its perpendicular.**
  Bresenham's rule is one pixel per major-axis step, so its perpendicular
  thickness is cos θ of a pixel — a 45° edge is 1/√2 across. A true-perpendicular
  band of width 1 is 1 pixel across everywhere and therefore covers up to √2
  pixels per step on a diagonal: a fatter line than the engine's, and one that
  cannot reproduce the existing frame. A minor-axis band reproduces the rule at
  any width and any scale.
- **The end caps run along the segment**, extended by the half-width so the
  corner pixel — a sample lying exactly on the cap, since every corner is a pixel
  centre — is inside the quad rather than on its edge. Extending along the major
  axis *alone* tilts the two long edges to slope `dy/(dx + 2·hw)` and walks the
  band's centre line up to half a pixel off the segment in the middle of a long
  edge. That was worth **39 of the ~110 pixels** of the facing-200 box.
- **The band is nudged back 1/256 of a pixel along its minor axis.** Wherever the
  band's centre passes exactly through a pixel corner, both long edges land
  exactly on pixel centres, and whether such a sample is covered is left to the
  implementation: the reference setup's rasteriser resolves it towards the larger
  coordinate, GL's own line rasteriser rounds the same tie towards the smaller.
  Under a nudge smaller than any honest margin (about 1/80 of a pixel on a box
  this size) and larger than a subpixel step, only the arithmetic decides.
  Measured on the sweep below: **6** differing pixels without it, **0** with it,
  6 again at 1/64 and **77** at 1/16, where the nudge starts moving samples that
  were never ties.

**THE GATE — bit-identical at 1:1** [MEASURED 2026-09-11], sixteen ARMSTUMPs at
sixteen facings all selected at once, 1024×768, both halves of each A/B taken
inside **one run** with the trigger flipped live (so the sim state, the camera
and the DLL are held) and after two fresh `native:` lines:

| state | md5 of the frame | differing px |
|---|---|---|
| `ss = 2` with the resolve (`selAt1x`) | `d30931e371388f3e6373fa692a860b0d` | **0** |
| `ss = 1` (main pass) | `c061e864da4b4556a5f085949fe9fa07` | **0** |
| zoom 0.5 | `7ad1b2ea409c6ee945619d7dcfd7fa48` | **0** |
| zoom 2.0 | `d71cbd92c617d8cc99f241c9ce75f056` | **0** |
| `selbox-slope`, `ss = 2` | `10b14e51fd828641ed6b057635d25451` | **0** |
| `selbox-facings`, `ss = 2` / `ss = 1` | `c0ebd5bf…` / `29d4be02…` | **0** |

And the shipped path was checked against the binary that predates the change, not
just against the same binary with the trigger off: the DLL built from the parent
commit draws the sweep as `d30931e371388f3e6373fa692a860b0d` at `ss = 2` and
`c061e864da4b4556a5f085949fe9fa07` at `ss = 1` — the same two md5s, so the
frame a player sees is byte-for-byte what it was. (Both fixtures reach a **0-px
noise floor** and reproduce their md5 across relaunches, which is what makes
these comparable at all; the pointer is parked and its rect excluded, because
the cursor sprite animates wherever it sits.)

**What it buys, at `devres` `k = 1.5`** (1024×768 in a 1536×1152 client; the
rect's coverage estimated per device pixel against a third shot with nothing
selected, so the background is known):

| | GL lines at `ss` (today) | geometry at `ss` |
|---|---|---|
| peak coverage of any rect pixel | 0.928 | **1.000** |
| pixels at ≥ 0.9 coverage | 5 | **1019** |
| pixels at ≥ 0.75 | 541 | 1574 |
| total coverage laid down | 2410 | 3507 |

**`selAt1x` is still owed at `ss = 2`.** `selgeom main` turns the 1x detour off
so the main pass at `ss` can be measured against it: **1320 differing pixels** on
the same sweep at `k = 1`. A one-game-pixel band in a 2× buffer covers 2–4 of a
game pixel's four samples depending on where the slant falls, so the resolve
gives a correctly-weighted but *antialiased* rect — brighter than the old
hairline (which got 1–2 of 4) and not the engine's flat colour. Reproducing
Bresenham through a box filter needs the geometry quantised to whole game
pixels, which this does not do; until then the 1x detour is what makes `ss = 2`
exact, and deleting it would move the parity md5.

**Still ours and not the engine's:** with the pass supersampled — the default —
the rect draws *after* the marker layer rather than before it, so where a box
edge crosses a health bar our line wins where the engine's bar would. (The
fallback site, taken under `tagpu_ss.off` or without `glBlitFramebuffer`, still
draws it first, under the bars as the engine does. The two sites therefore layer
differently, which is a second reason the supersampled one is the one to trust.) The bars sit inside the box on every stock unit
measured, so nothing was seen crossing; the real fix is the same one the rect
just had — the marker layer is supersampled too, and every line and glyph in it
is softer than the engine's for exactly the same reason.

### On the Vulkan lane — the marker pass, a depth test, and the engine's Bresenham (2026-09-23)

**The rect had been missing from the screen since the clean cut.** It lived only inside the GL
unit draw that landing 11-3 deleted; the engine went on drawing its own box, but into a surface
that reaches no screen (gpu-status §2.81), so a selected unit showed nothing. It is back, and
the division of labour is the order markers':

- **`tagpu_native.c` `selbox_emit` computes it**, in the unit hand-over loop, because that is
  where the unit's depth key is decided. The geometry is the GL pass's, unchanged: the root
  piece's bounds unioned with the origin (`selbox_aabb`, cached in a table indexed by model id and
  sized to `udef_count`, so every unit type has a slot, and dropped on the level edge in
  `cache_gen_check`), the full angle triple in `0x4B6CC0`'s order, the
  term-by-term truncating projection of `0x467A50`, corners on the engine pixels' centres, which
  every line's one endpoint rule then carries through the zoom (`tagpu_line.h`). It is emitted
  **ahead of every `continue`** in that loop, since `0x46A530` has no
  model test and draws a box for a unit whose body we could not bake.
- **`tagpu_mark.c` owns it**: `tagpu_mark_emit_selbox` refuses unless the pass is armed, not
  `passive` and not `noselbox` — the same conditions `mark_selbox` is told. The rects are the
  **first** draw of the marker list and the only **depth-tested** one.
- **`tagpu_vk_mark.c` draws it** with the marker pass's line program (`LVS`/`LFS`) in its own
  depth-tested, depth-writing pipeline, `s_pipeLineZ`, in a record of its own
  (`tagpu_vk_mark_record_rects`) between the units and the effects; every other marker line takes
  `s_pipeLine`, at the top of the frame.

**Why depth, and which key.** The engine draws each rect immediately before its own unit, so
it is under that unit and every later row and over everything earlier. The unit pass's depth
keys already encode exactly that order, so the rect is drawn after the units with the test on
(`LESS`) at the GL pass's key, `enc − 0.5` — the body's keys run `enc ± 1.8`, so
the part of the unit standing above its base hides the rect, and a row is 4 keys.

**Why before the effects, with its depth written.** `DrawGameScreen` draws a ground unit's rect
in its row sweep (`0x4699EB`) — after particle layers 0..4 (`0x469849..0x469970`), before layers
5 and 6 (`0x469AFD`, `0x469B18`), the explosion pass (`0x420B00` from `0x469B2C`) and layer 7
(`0x469B38`) — and an aircraft's in the air sweep (`0x469B8A`), before layers 8 and 9
([effects](effects.html) §7.5's layer table; DISASSEMBLED 2026-12-13). The effects pass keys
layers 0..4 under every unit row, layers 5..7 and the projectiles and explosions above every
ground row and under the air band, and layers 8..9 above the air band, so the rect's written
key puts every effect on the engine's side of it. What that shows: an explosion's flash over a
ground unit lightens its rect through the light table, as the engine's does — the green rect
(palette 83,223,79, the glow's own brightest band) turns white. MEASURED 2026-12-13 on the
reference setup, Escalation's ARMCOM eight ticks into its arrival flash: 60 of the rect's pixels
on the glow are (255,255,255) on both renderers; drawn after the effects they were the
untouched green. The keys share the unit pass's one limit: the top row's rect (key 0.5) is
under feature smoke (layer 4, key 0.60), as the lower part of that row's bodies is — a row 16
above the view the sweep expands to, so not one that shows. Two later draws meet the rect
differently from when it was drawn last: the range rings, untested and drawn after the effects,
cross over it where the two meet, and a translucent build ghost (tested, not written) blends over
a rect keyed behind it and is refused on the pixels of one keyed in front. The marker
vertex carries clip z for this (`MVST` 8; 0 on every other marker, whose draws test nothing).
**Checked against the stock game**, where the engine draws trees too: a tree in a later row
covers the rect's front tip in both, and a tree in a nearer row covers the rect's far half in
both. The same fixture with the test off drew the tip over the tree — wrong.

**Why a program of its own: the line has to be the same line on every GPU.** A line primitive's
pixels are the GPU's — even Vulkan's Bresenham mode lets an implementation deviate by one unit —
so the rect is drawn the way **every** line on this lane is since G21b
([Hardware portability](hardware-portability.html) decision 4: one rule, smooth when
supersampled, the engine's line at `ss = 1`):

- **a line is an instanced record drawn as a band of two triangles** (`tagpu_glsl.h` `taBand`):
  the segment between the two end pixels' centres, widened 2 game pixels to each side and carried
  2 past each end. A lit pixel lies within 1.21 game px of the segment across it and 1.06 past
  an end at every `ss`, so the band holds every sample of every lit pixel with 0.79 to spare
  (`tools/line-band-check.py` checks it by brute force). No line primitive and no device line
  feature is involved;
- **the endpoints are integers, decided on the CPU** by `tagpu_line.h`'s one rule — the
  LINE-GRID pixel (the world target's own, `ss` to a game pixel) `floor(ss·Z(p))` of the engine
  pixel's centre — so a zero-length edge (a root piece with fewer than three vertices) is a line
  whose two ends are one pixel, which the walk plots once, as `0x4CC83B`'s column fill does;
- **`LFS` decides membership per line-grid pixel**, in integers: `taLinePx` maps the fragment's
  target pixel onto the line grid (the identity on the offscreen target) and `taOnLine` keeps it
  only when that pixel is one `DrawLine`'s walk plots between the two ends (the rule is in
  exe-reverse-engineering.md at `0x4CC7AB`: endpoints ordered by x, minor offset
  `(2·minor·i + major) / (2·major)`), thickened to `ss` pixels across the minor axis, each end
  an `ss` × `ss` block — the engine pixel's own, so the rect's corners close;
- **the grid `uGrid` is written at record time from the target's real extent** (line grid, `ss`,
  target w and h), not from the supersample factor alone: on a frame whose offscreen target
  refused, the world goes into the swapchain image at whatever scale that is, and a wrong scale
  would move the rect's pixels rather than blur them.

**At `ss = 2` the rect is smooth, by the owner's ruling (2026-09-25).** Its steps are target
pixels, half a game pixel each. Where the window is the target's size it shows pixel for pixel.
Where the window is the game frame's size the box-filter composite averages each 2 × 2 block, so
a diagonal resolves to partial colour — the first cut (the plain line pipeline at `ss` width)
measured **28 of 290 rect pixels at full colour** there, against 173 of 181 for the
whole-game-pixel rect this rule replaced; the one-rule rect was not measured on the window.

**Measured under the whole-game-pixel rule, `selbox-facings`, 1024×768, `ss = 2`, one run**
(selected minus deselected, on
the engine's reference surface and on the window): **176 pixels identical** to the engine's
own box, **5** of ours the engine does not have, and of our 181 pixels **173 are exactly
(83,223,79)** — the other 8 all lie on a hull's silhouette, where the body's own supersampled
edge shares the game pixel with the rect. The engine-only pixels are where our frame has a nearer tree (the reference has
no trees — `feat.on` owns them) or a health bar over the line. At zoom 0.62 and 1.95 the rects
track their units (looked at, not diffed), and at 1.95 the line is one screen pixel wide and at
full colour. On `500v500` with 400 selected: `sel=401
selover=0`, 60 fps.

**What is not the engine's.** Where our frame's trees and the reference disagree, the stock game
is the oracle and agreed with the depth test on the two cases looked at; it was not swept. At
the viewport edge the rect's lines are DrawLine's: `put_line` puts each edge's integer ends
through `tagpu_line_clip` — `0x4BEA20` against the viewport, then `0x4CC650` against the surface
— so an edge crossing it is walked from the end the engine's clip moves (exe-reverse-engineering.md,
`0x4BEA20`; measured 0 px against the oracle and matching the engine's frame on the one changed
line of an edge view, gpu-status.md §2.93). The rect needs no device line feature; it
is not drawn only where its depth-tested pipeline will not build, which drops the rects and not
the rest of the marker layer, and says so once in the log.

**The engine's own box is not suppressed** (`s_selComplete` stays 0). It lands only in the
golden source, where it is the reference this rect is measured against, so taking it out would
buy nothing on the screen and cost the comparison. `mark.on=noselbox` therefore means *no rect
on the window*, with the engine's box still in `tacli shot`.

### The hand-back, and the two bugs it hid [MEASURED 2026-09-09]

`markown`'s suppression is per unit — `mark_selbox` skips `0x46A530` for a unit
`tagpu_native_owns_unit` claims — but it is **also** gated on the last frame having
drawn every box it owed (`tagpu_native_selbox_complete()`), because a suppressed box we
then failed to draw leaves a selected unit unmarked. When that flag is 0 the engine
draws the **whole set** again, all of it at the unzoomed `0x467A50` projection above.

Two things about that were wrong, and a 500 v 500 meeting engagement with the whole
army selected at 0.42× (`scenarios/500v500.json`) shows both:

- **The "owed" count was not exact, so one dying unit handed back ~460 rects.** The
  native loop skipped a unit whose model object had moved since the gather (`dead`, the
  re-read) or whose `ModelId` is 0, while `nsel` had already counted it — so `selDrawn
  != nsel` and the flag dropped. Neither of those is a box anybody draws: a freed unit
  is not in the engine's own sweep. **[CORRECTED 2026-09-10: the ModelId-0 half of that was
  wrong.** `0x46A530` has NO ModelId test — its only early-out is the `SelBoxes` flag at
  `0x46A544`, and it indexes `MODEL_PTRS[ModelId]` at `0x46A56B` and bounds it through
  `0x4CB650` unconditionally [BINARY-VERIFIED]. So the engine *does* draw a box for a unit we
  cannot bound, and suppressing it while our own loop skipped the unit left that unit unmarked
  **every** frame. The fix is one predicate: `tagpu_native_owns_unit` now refuses an
  unresolvable model, so the gather never admits such a unit, markown never suppresses its box,
  and the engine draws all of it. `dead` remains a deliberate one-frame trade, not "owed
  nothing" — see the comment at the test.**
  They are counted separately now (`selNone`), and over a four-minute run of the fixture
  the hand-back count went **5 → 0** while `reread=` stayed non-zero throughout. The
  `native:` line grows ` SELHANDBACK=<n> last=<drawn>/<owed>` when it does still happen —
  BADMODELID's rule, printed only when it has caught something.
- **A hand-back frame was not self-correcting at zoom < 1, it was permanent.** With
  `vpwide` live the engine's viewport rect is widened, and until 2026-09-09 the clip
  guard clamped it to the SURFACE only — so those ~460 boxes, drawn where the *unzoomed*
  projection puts them (up to 1.4 screens out at 0.42×), landed on the **side panel and
  the top and bottom strips**. Our key fill erases the true viewport and nothing repaints
  the panel, so they stayed for the session and accumulated: 5768 stray green pixels on
  the panel in one four-minute run, and 24 487 after an in-game menu open/close. The clip
  guard now clamps to the true viewport as well, which is stock's own bound there
  (`gpu-status.md` §2.3b): same fixture, same five hand-backs, **31** stray pixels — the
  minimap's view rect, i.e. none.

The two fixes are independent on purpose. The clip bound is what makes the corruption
impossible whatever draws; the exact "owed" count is what stops the frame happening.
**What is left, and is intended:** a genuine shortfall — the gather cap, the vertex
budget, an unreadable model AABB — still hands the whole set back for one frame, and at
zoom ≠ 1 that frame shows the engine's boxes scattered inside the viewport before the
next key fill erases them. That is the documented trade (a one-frame ghost against a
missing marker); it is now bounded to the viewport, and `SELHANDBACK` names it.

---

## 2. The health-bar block — hook 8 `0x469BD7` → hook 9 `0x469D2C`

Runs **after** the airborne sweep (`0x469BA3`), projectiles and sfx — i.e. over
every world sprite — and **before** fog `0x469D8E` (bars get fog-darkened at
cell granularity like everything else under the overlay). Block layout
[BINARY-VERIFIED]:

```
0x469BD7  hook 8: 0x471F90(ctx, 8)
0x469BDC  push 0xF9; 0x469BE1 call KeyboardHotkeySampler 0x4C1B80
          → keycode 0xF9 dispatches to the VK_SHIFT probe (index byte 05 @0x4C1D45,
            jump entry 0x4C1BB5 = GetAsyncKeyState(0x10))     ← SHIFT held?
0x469BFC  if held: call 0x48CC30(&ctx, main+0x142F3)          ← ORDER MARKERS (§3)
          (note: NOT gated on drawUnits — runs even when the unit block is skipped)
0x469C01  if (!drawUnits) goto 0x469D38  -- PAST hook 9, which is therefore
          NOT reached on such a frame. Only one of DrawGameScreen's four callers
          passes drawUnits=0: 0x4962C2, TA's movie recorder ("%s\MOVIE%03i",
          function 0x495E88, `xor ebx,ebx` @0x495EA1). 0x495C74 and 0x495E64
          pass a literal 1; 0x4969CC's ebx is set to 1 @0x4967CF. [BINARY-VERIFIED]
0x469C01  if (drawUnits) for each HotUnit (u16 indices at *(main+0x1435F),
          count main+0x14367; unit = *(main+0x14357) + idx*0x118):
  0x469C4A   if (!(main+0x37F06 & 1) && unit->0xAC == 0) continue;
  0x469C63   sx = (s16)unit->0x6C − eyeX + 0x80
             sy = (s16)unit->0x74 − eyeY − ((s16)unit->0x70 >> 1) + 0x20   // feet, alt-corrected
  0x469C97   if (!(main+0x37F06 & 1)) continue;               // "damagebars" master gate
  0x469CA6   if (unit->Owner(0x96)->id(+0x146) == [esp+0x70])   // = main+0x2A43,
             //   NOT the main+0x2A42 the order driver uses — see the appendix
  0x469CB9       DrawHealthBars(ctx, unit, sx, sy + 0xA);     // bar centre 10px below feet
  0x469CC9   if (same owner && unit->0xAC != 0)
  0x469CF9       DrawTextCustomFont(ctx, {'0'+unit->0xAC, 0}, sx, sy + 0xE, -1);  // group digit
0x469D2C  hook 9: 0x471F90(ctx, 9)
```

### 2.1 `DrawHealthBars 0x46A430` [BINARY-VERIFIED]

**Convention:** stdcall(OFFSCREEN* ctx, UnitStruct* unit, int x, int y),
`ret 0x10`. Single caller in the whole image: `0x469CB9`.

```c
if (unit->Health /*s16 +0x108*/ <= 0) return;
RECT r = { x-0x11, y-2, x+0x11, y+2 };            // 35 x 5 px (DrawBar is edge-INCLUSIVE)
DrawBar(ctx, &r, guiCol[0]);                       // backing: GUI colour 0 (black)
r = { x-0x10, y-1, x-0x10 + Health*32/maxHP, y+1 };// fill: up to 33 x 3 px
// maxHP read as u32 at UnitDef+0x1FA (tamem: u16 nMaxHP + u16 data8) [CORPUS]
DrawBar(ctx, &r, Health > 2*maxHP/3 ? guiCol[0xA]  // green
              : Health >   maxHP/3 ? guiCol[0xE]   // yellow
              :                      guiCol[0xC]); // red
```

- `DrawBar 0x4BF6F0` = stdcall(OFFSCREEN*, RECT*, u8 colour) [CORPUS — TADR
  `ReloadBars.cpp` uses this exact signature]; clips to the context
  (`0x4BF620`) then `rep stos` fill in `0x4CCDEA`, **width = right−left+1,
  rows = bottom−top+1** (both edges inclusive). [BINARY-VERIFIED]
- **When a bar shows:** watched player's unit + on the HotUnits list (screen
  cull) + `Health > 0` + option bit. **Not** selection-gated, **not**
  damage-gated — full-HP units show a full green bar. Airborne units are in
  HotUnits like everyone else → **yes, aircraft get bars** (at
  feet-minus-alt/2 projection, i.e. under the sprite at its screen position).
  Enemy/allied units of other players: never.
- **Option:** `main+0x37F06` bit0 (the word `shadows-cloak.md` maps as TADR
  "GameOptionMask", whose bits 1..8 are AntiAlias/Shadow/…): bit0 is loaded from
  the registry value **`"damagebars"`** (`.data 0x504670`, read under key
  "Total Annihilation" at `0x42FD42`; if the value is missing the bit is forced
  0), and toggled live by a GUI handler at `0x496058`. [BINARY-VERIFIED]

### 2.2 Group digits [BINARY-VERIFIED draw, INFERRED semantics]

`unit+0xAC` (byte, inside tamem's `data9` blob) is the squad tag — 0 = none.
Drawn as a 1-character string `'0'+value` via `DrawTextCustomFont 0x4C14F0` at
`(sx, sy+0x0E)`, four rows below the bar's `sy+0x0A`, same owner + damagebars
gates as the bar but **no health test** (the bar's leaf returns early on a dead
unit; the digit is drawn from the caller). (The squad-assign
handler cluster at `0x4960xx` references sound/GUI id "SelectSquad"
`0x50951C`.) No other per-unit decal exists in the block.

**The tag is tested as a DWORD** and only then used as a byte — `mov ecx,[edi+0xac];
test ecx,ecx` at both `0x469C55` and `0x469CD1` [BINARY-VERIFIED 2026-09-05] — so a
unit whose `0xAD..0xAF` are non-zero shows a `'0'`. Reproduced rather than tidied.

**Ours since G13p** (§6.4): the `0x469CF9` call site is skipped and `tagpu_mark.c`
draws the digit from `tagpu_text.c`'s atlas, in the same loop as the bar.

---

## 3. Order, waypoint & build-queue markers — the SHIFT pass

### 3.1 Driver `0x48CC30` [BINARY-VERIFIED, decompiled]

stdcall(OFFSCREEN* ctx, void* viewStruct=main+0x142F3), `ret 8`, sole caller
`0x469BFC` (SHIFT-gated, see §2 layout). The **viewStruct** is the small camera
block at `main+0x142F3`: `+0` = `CameraToUnit` (UnitStruct*, tamem name), `+0x2C`
= eyeX (`main+0x1431F`), `+0x30` = eyeY (`main+0x14323`).

Walks **the watched player's unit range** (`PlayerStruct(main+0x1B63 +
watched(main+0x2A42)·0x14B)`: first unit ptr `+0x67`, last `+0x6B`, step 0x118).
For each unit with `stateMask & 0x10000000` (alive [CORPUS tamem]) and not
`& 0x4000` [INFERRED: excluded state, likely loaded/hidden]:

| Unit is… | mask | flag |
|---|---|---|
| the `CameraToUnit`, or its `UnitInGameIndex(+0xA8)` equals `main+0x37E9C` (tracked) or `main+0x2CBA` (unit under mouse cursor) | `0x1F` (all five drawers) | 1 |
| selected (`stateMask & 0x10`) | `0x1F` | 0 |
| anything else, **iff** one of the three special units above has `UnitDef+0x156` (`CANBUILD_ptr`) non-null — i.e. a *builder* is hovered/tracked | `0x01` (build spots only) | 1 |

→ `0x439B30(unit, mask, ctx, viewStruct, flag)`.

That last row is the "hover a constructor, see *everyone's* claimed build
sites" rule. Factory rally points and queued factory orders are just entries in
the factory's order list, so they come out of the same pass.

### 3.2 Walker `0x439B30` [BINARY-VERIFIED, decompiled]

`ret 0x14`. Chains a position `pos` initialised to the unit's own position
(`unit+0x6A/0x6E/0x72`, 16.16), then walks the order list: head `unit+0x5C`,
next link `node+0x4A`. Per node, order type byte `node+0x4` indexes the script/
order handler table `*(0x512344)` (TADR `COBScriptHandler_Begin`), **stride
0x19**; `entry+0xC` (u32) is the order type's marker-capability mask, ANDed with
the caller mask:

| bit | drawer | draws |
|---|---|---|
| 0 | `0x438C00` (`ADDR_DrawBuildSpotQueue`, TADR label) | queued build-site footprint rect |
| 1 | `0x4394E0` | target sprite (delegates to bit-3 drawer) **plus**, only when `flag==1`, the marching dotted route line |
| 2 | `0x4399F0` | circle around the order target |
| 3 | `0x439740` | animated sprite at the order target |
| 4 | `0x4390A0` | range circles — once per unit (guard flag) |

Each drawer receives `(ctx, viewStruct, node, &pos, flag)` and **writes the
order's target into `pos`**, so consecutive orders chain unit → wp1 → wp2 …

**`pos` is RESTORED to the node's entry value before bits 0..3, and NOT before bit 4**
[BINARY-VERIFIED 2026-09-04]. The walker keeps the node-entry position in `edi`/`ebp`/`ebx`
(reloaded from `pos` at `0x439CCB..0x439CD3`, at the *end* of each node) and writes it back
with the three stores `mov [esp+0x24],edi` / `[esp+0x28],ebp` / `[esp+0x2c],ebx` immediately
ahead of the calls at `0x439BAC`, `0x439BF2`, `0x439C37` and `0x439C7D` — and there is no
such triple ahead of `0x439CBE`. So every one of bits 0..3 starts from the same point, the
chain advances by whichever of them ran LAST (bit 3 if present, else bit 2, else bit 1's
delegation to bit 3, else bit 0), and the range-circle drawer sees whatever they left.
G13o's trace checks exactly this against the engine and it holds over 16 650 records.

The walker also **reuses its own `unit` argument slot as the bit-4 guard byte** (cleared at
`0x439B47`, set at `0x439CC3`), which is why that guard is per unit rather than per node.

Order-node fields used [BINARY-VERIFIED]: `+0x4` type, `+0xE` owning unit,
`+0x16` target UnitStruct* (0 = ground target), `+0x22/0x26/0x2A` target x/y/z
(16.16), `+0x32/0x34` cached last-seen target x/z (int16), `+0x36` build target
unit-type id, `+0x42` flags (bit `0x200000` = "last-seen cached"), `+0x46`
order-issue game time.

### 3.3 The five drawers

Which order types reach which drawer, and with which cursor, is the descriptor table in
[the engine map](exe-reverse-engineering.html) ("What each order type draws"): no stock order
sets bit 2, and an attack draws its sprite without route dots. On the Vulkan lane
`tagpu_order.c` draws the route dots and the waypoint sprite as the engine's own `cursors.gaf`
frames at every zoom (§6.5); the browser lab draws the same art with knobs for every rule a zoom
forces a choice on ([tascene](tascene-design.html), *The order markers*).

**Build-site rect `0x438C00`** [BINARY-VERIFIED]: for build orders
(`node+0x36` = target type): corners = target pos ± UnitDef footprint extents
(dwords at UnitDef `+0x15E/+0x162/+0x166/+0x16A/+0x172` — the load-time world
half-extents around tamem's `__X_Width`/`Z_Width`), projected with the target
tile's stored height (`P0`'s altitude is used for both corners, and
`UnitDef+0x16E` — `P1`'s — is never read). Draws **8 `DrawLine` segments in two colours**,
and the ten-tick animation **SWEEPS THE FOUR EDGES INWARD — it does not grow an inner
rect** [CORRECTED 2026-09-04 against `0x438CB7..0x438D3D`; this said "an inner rect that
*grows*"]. With `t = gameTime(main+0x38A47) − node->issueTime` clamped
`((unsigned)t >= 10) ? 10 : t` — **unsigned, so a negative age reads as FINISHED rather than
as not-started** — and `dxg = (x1−x0)·t/10`, `dzg = (z1−z0)·t/10`, the animated positions
`xg0 = x0+dxg` and `xg1 = x1−dxg`
sit on the rect's own edges at `t=0` and have swapped to the *opposite* edges exactly
(`xg0 = x1`, `xg1 = x0`) at `t=10`. Four lines are drawn in colour A one pixel outside those
positions and spanning one pixel past the corners, four in colour B exactly on them — so at
`t=10` it is the colour-B pair that lands on the opposite edges and the colour-A pair one
pixel inside them. Colour pair by whether the issuing unit
(`node+0xE`) is currently selected: selected → GUI[3] + GUI[0xA]; not →
GUI[1] + GUI[9]. Chains `pos` to the site.

**Route dots `0x4394E0`** [BINARY-VERIFIED]: calls the bit-3 drawer first, then
iff `flag==1` (hovered/tracked unit only — merely-selected units do NOT get
route lines) draws the segment `pos → target` as GAF frames of the **`pathicon`
sequence (`*(main+0x148D3)`, tamem name)** via `CopyGafToContext 0x4B7F90`,
one every **0x30 (48) world px**, phase advancing 48 px per 30 ticks and frame
index cycling — the classic marching dotted order line.

**Target circle `0x4399F0`** [BINARY-VERIFIED]: 16 chords (`TurnZLookup
0x4B7123`/`TurnXLookup 0x4B70EF`, angle step 0x1000 of 0x10000) around the
target, radius = target unit's size field (`UnitDef+0x178`, upper half of
tamem `data_10` [INFERRED name]) or 0x20 for ground targets, colour GUI[0xC]
(red), flat at the target's altitude-corrected screen pos. The y radius is
`(int)(R × 0.89)` — the double at `0x4FD2C0`; both lookups are **cdecl**. Chains `pos` to
the centre.

**Target sprite `0x439740`** [BINARY-VERIFIED]: resolves the target position —
live target unit if `UnitInPlayerLOS 0x465AC0(owner->player, target)`, else the
cached last-seen `node+0x32/0x34` — then alpha-blits
(`AlphaCompsteBuf2OFFScreen 0x4B8500`) an **animated cursor GAF**: sequence
`cursor_ary[entry+0x10]` (`*(main+0x1487F + idx*4)`, tamem `cursor_ary[0x15]`),
frame = `(gameTime / (2·seq.period)) % seq.count`. This is the pulsing
cross/crosshair at move/attack/patrol targets. Also (debug, `main+0x391BF`
only) per-weapon AoE and `coverage` (`w+0xE0`) labelled circles.

**Range circles `0x4390A0`** [BINARY-VERIFIED]: normal play draws only
(a) the **cloak radius** (`mincloakdistance` def+0x208) around cloaked units
(`unit+0x10E & 4`) in GUI[0xF], and (b) for kamikaze units
(`UnitTypeMask_0(def+0x241) & 0x10000000`, `ExplodeAs` def+0x220): a
**pulsing circle** (radius animates with `gameTime%60` up to the weapon AoE/2,
`weapon+0xD6`) plus the `kamikazedistance`(def+0x218)/sight circle, GUI[0xC].
With the **`ShowRanges` console toggle** (`xor dword[main+0x391BF],1` @
`0x4194C5`, command name `.data 0x5022DC`) it instead draws *labelled* circles
for sight/radar/sonar/jammers/builddistance/maneuver/kamikaze (GUI[0xE]) and
weapon1-3 ranges (flashing GUI[4]/GUI[0xC] on `gameTime&1`), labels via
`DrawTextCustomFont`.

`DrawRangeCircle 0x438EA0` (symbol) is the shared circle rasteriser,
`ret 0x1C` = `(ctx, view, POS16_16* centre, radius, colour, char* label, labelSlot)`:
`(int)(radius × 2π × 0.125)` segments of `DrawLine` — the doubles at `0x4FD2B0` and
`0x4FD2B8`, i.e. one segment per 8 world units of circumference — each endpoint's altitude
raised to `max(centreY, GetPosHeight 0x485070(&p))` before the usual `− alt/2` projection, so
**circles follow the terrain**, with an optional label at the vertex whose index is
`labelSlot × 3`. `GetPosHeight` is `stdcall(POS16_16*)`, `ret 4`, reads only the two high
words `[p+2]`/`[p+0xA]`, and is a pure read of the height grid at `main+0x14287` — no writes,
no state, which is why a render thread may call it. `DrawLine 0x4BE950` is
`stdcall(ctx, x0, y0, x1, y1, colour)`, fixed by the build rect's eight call sites.

**Frame position of all of §3: after every unit and projectile, before fog** —
the engine's order markers are fog-darkened where they cross unlit cells, and
they overdraw health bars' screen area only where they happen to land later in
the block (they draw *before* the health-bar loop: markers first at `0x469BFC`,
bars after at `0x469CB9`, so **bars paint over order lines**). [BINARY-VERIFIED]

---

## 4. After fog — build cursor footprint & band box

`terrain-depth.md`'s frame map said "build-cursor rect … after fog"; confirmed,
with the exact mechanism [BINARY-VERIFIED]:

```
0x469D8E  fog 0x4848E0(ctx)                      (drawUnits-gated)
0x469DC2  gate: (main+0x2CC6 & 8)                        ← rect forced on (drag/band state)
          OR (main+0x2CC3 == 0xE                          ← mouse cursor mode 14 = build
              && IsPositionInRect 0x4B6720(main+0x37E27 viewport, mouse main+0x2C76/0x2C7A))
0x469E13  rect from world globals: x1=main+0x2C92, z1=main+0x2C9A (−h1/2, h1=main+0x2C96),
          x2=main+0x2C9E, z2=main+0x2CA6 (−h2/2, h2=main+0x2CA2); standard +0x80/+0x20 projection
0x469EC5  DrawTranspRectangle 0x4BF8C0(ctx, &rect, colour)          — outer
0x469F1E  DrawTranspRectangle(ctx, &rect inset by 1px, colour2)     — inner
```

Colours: build mode (`0x2CC3==0xE`) → both rects GUI[`(main+0x2CC6 & 0x40) ?
0xA : 4`] — bit6 = placement valid → green, else colour 4 (blocked). Other gate
(bit3 of `0x2CC6`) → outer GUI[0xF] (white), inner GUI[0] (black) — the
white/black double outline of the **drag band box** [mechanics BINARY-VERIFIED;
band-box identification confirmed live 2026-09-04 — a held-button drag sets
`main+0x2CC6` to 0x4E, bit3 included, and paints exactly this outline].
`DrawTranspRectangle 0x4BF8C0` draws the 4 edges through **one** writer, the
store-only Bresenham `0x4CC7AB`: top and right reach it directly (`0x4BFC93`,
`0x4BFCF5` clip through `0x4BEA20` first), bottom and left through
`DrawLine 0x4BE950`, which does the same two calls internally. [CORRECTED
2026-09-04 — this said "two edges through the transparent line variant"; there
is no variant, only one more frame on two of the four. Full argument lists and
the surface bound that clips them: `exe-reverse-engineering.md`,
"the post-fog build cursor and band box".]

The rest of the post-fog tail is HUD, not world markers: spectate vcall
`0x469D80`, dialogs (`GetGameingType 0x435100` state 2/3 → `0x4C69C0` +
`DrawPopupF4Dialog 0x4948E0`), `DrawPopupButtomDialog 0x4689C0`,
`kDrawBps 0x468380` (gated `main+0x391C3`), `DrawChatText 0x464060`
(drawUnits-gated), the clock/frame debug text (`main+0x3923B` bit1,
`DrawTextCustomFont` at fixed x=0x83/0xBC, GUI colour 0xF), then the nine
`0x46B900` calls at `0x46A330..0x46A3B8` — **the debug profiler bars** (gated `main+0x38DD5`,
labels `Network`/`Units`/`Logic`/`Render Static`/…), *not* the side panel or the minimap as
this passage said until 2026-09-07: the side panel is `0x46A303 → 0x4AB170`, the minimap
`0x46961F → 0x466B00`, both mapped in [the engine map](exe-reverse-engineering.html) "The UI
surfaces and their writers" — then the `LIGHTBAR` slide `0x45FFB0`, the cursor `0x4C2870`
and the present `0x46A3DB`. No further unit-anchored decals exist. [BINARY-VERIFIED call
survey; corrected by objdump 2026-09-07]

---

## 5. SYNTHESIS — what our GL overdraw covers, what we must re-draw

Premise (from `terrain-depth.md` §6.5): our native pass replaces the world
content **between the terrain call and hook 8** and lets the engine keep drawing
everything from `0x469BD7` on. Under that split:

| Marker | Drawn at | Frame position | State to redraw from | Verdict |
|---|---|---|---|---|
| Selection rect | `0x4699EB`/`0x469B8A` → `0x46A530` | **interleaved** — before each unit, inside both sweeps | `stateMask&0x10` @unit+0x110; pos +0x6A/6E/72; rot +0x64; model AABB via `MODEL_PTRS[unit+0xA6]` (or our own mesh bounds); gate `main+0x37F2F`&4; colour GUI[0xA] | **must be re-drawn by us** (engine's is under our unit pixels and under wrong neighbours) |
| Health bar | `0x469CB9` → `0x46A430` | after all units, before fog | HotUnits list; Health u+0x108, maxHP def+0x1FA; owner u+0x96→+0x146 == **main+0x2A43** (via `[esp+0x70]`, stored at `0x469689`) —
not `main+0x2A42`, which is what the order driver uses; option `main+0x37F06`&1; colours GUI[0,0xA,0xE,0xC]; pos = feet −alt/2 +(0,10) | **survives** our overdraw |
| Group digit | `0x469CF9` | same block | u+0xAC byte; same gates; text at feet+(0,14) | **survives** |
| Order route dots | `0x4394E0` (SHIFT pass) | after units, before fog (fog-darkened; bars paint over) | SHIFT key; order list u+0x5C (§3.2 fields); `pathicon` GAF main+0x148D3; hover ids main+0x2CBA/0x37E9C/CameraToUnit main+0x142F3 | **survives** |
| Order target sprite | `0x439740` | same | cursor GAF `main+0x1487F+idx·4`, idx = `(*(0x512344))[type·0x19+0x10]`; LOS cache node+0x32/42 | **survives** |
| Target circle | `0x4399F0` | same | target def+0x178 radius; GUI[0xC]; terrain heights (GetPosHeight) | **survives** |
| Build-site rect (queued) | `0x438C00` | same | node+0x36 type → footprint def+0x15E..0x172; issue time node+0x46; builder-selected colour switch | **survives** |
| Range circles (cloak/kamikaze/ShowRanges) | `0x4390A0` | same | def ranges 0x202..0x218, weapons; toggles main+0x391BF | **survives** |
| Build cursor footprint | `0x469EC5` | **after fog** | mode main+0x2CC3==0xE, valid bit main+0x2CC6&0x40, rect main+0x2C92..0x2CA6 | **must be re-drawn by us** [CORRECTED 2026-09-04 — see §6.3; "survives" was true at 1× and false at every zoom < 1] |
| Band box (drag) | `0x469F1E` path | after fog | main+0x2CC6&8 + same rect globals | **must be re-drawn by us** (same block, same reason) |
| Chat/clock/HUD/minimap | `0x469FCB`+ | after fog | — | **survives** |

Caveats for the native pass:

1. **If we instead composite at present time** (after `0x46A3DB`-side blits or
   in cnc-ddraw), *everything above* is under our unit pixels and the verdicts
   flip to "must re-draw" for every row above the build cursor. The in-place
   split is what keeps this table cheap.
2. Re-drawing the selection rect natively is ~40 lines, and every one of the
   four quantities in it is the engine's, not a near-enough of ours (§1 *Our
   redraw*): the 4 corners at min-Y come from the **root piece's own vertices
   unioned with the origin**, not our whole-tree mesh AABB; they rotate by the
   unit's whole angle triple at `+0x64` in `0x4B6CC0`'s order (the heading alone
   is a few pixels out on any slope, and the transposed rotation turns the box
   the wrong way); the projection is
   `sx = floor(wx − eyeX + rot.x) + 128`,
   `sy = floor(wz − eyeY − rot.z) − floor(floor(rot.y + alt)/2) + 32` — **each
   term truncated on its own, and the height halved after truncating**, which is
   a pixel's difference from `floor(wz − alt/2 − eyeY + 32 − …)`; 1-px lines,
   colour = `GetGuiPaletteColor(main, 0xA)` resolved through the game palette.
   Honour `main+0x37F2F` bit2 so `SelBoxes` still works.
   *[CORRECTED 2026-09-08: this said "our own mesh AABB" and gave the folded
   projection; both were what the native pass did, and both were wrong.]*
3. If we want engine-parity layering, our redrawn select box must sit **under
   its own unit's pixels** and under later-row content — i.e. give it the same
   row-sort depth key as its unit minus an epsilon, not "always on top".
4. The SHIFT-order pass writes into the same colour offscreen *after* our
   content; nothing needs suppressing. But should we later take over fog, note
   the order markers are *expected* to be fog-darkened (they draw before
   `0x4848E0`), while the build cursor is not.
5. The health bar's `maxHP` divide reads a **dword** at def+0x1FA (tamem splits
   it as u16 nMaxHP + u16 data8) — replicate the dword read for parity with
   odd mods.

---

## 6. G13d — how we took them (2026-09-02)

Two mechanisms, because the markers split cleanly in two.

**Health bars are RE-DRAWN** (`tagpu_mark.c`), and `DrawHealthBars 0x46A430` is
detoured away. They cannot be captured, because the engine's loop walks **HotUnits —
a list culled to the UNZOOMED viewport** — so a captured bar layer would stop at the
1× rect and leave the outer ring of a zoomed-out view bare. Our walk is over the unit
array with the zoom's own effective rect, which is the same set at zoom ≥ 1 and a
superset below it. The arithmetic of §2.1 is reproduced exactly, including the
**unsigned** `(Health<<5)/maxHP` divide and the `maxHP/3` thirds; the colours go
through `gui[i] = *(u8*)(main+0xDCB+i)` rather than being used as palette indices.

> That last point caught a live bug in `tagpu_native.c`: its native selection rect had
> been emitting palette index **10** where the engine emits `gui[0xA]` = **233**. It
> drew the box in a dark colour and nobody saw it, because the engine was still
> painting its own green one over the top. Suppressing the engine's is what exposed it.

**Everything else WAS CAPTURED AND REPLAYED**, and the capture is a pointer swap and
nothing else: the OFFSCREEN is a stack local in `DrawGameScreen`, so pointing its pixel base
(+0x0C) at our own buffer for the length of a block redirects every clipped blit inside it.
The argument for capturing rather than porting was that the order-marker pass is five drawers
over a linked list, with an animated build rect, a marching dot phase, a last-seen LOS cache
and `ShowRanges`' text labels — a lot of arithmetic to get subtly wrong — against which a
capture is exact by construction, text included.

**G13o ended that for the order markers** (§6.3) and **G13p for the text** (§6.4). The
pre-fog window — window A — is gone: its last engine primitive was the group digit, and that
is ours now, so the window is never opened and the 64 KB identity blend LUT that existed only
to protect the target sprite inside it went with it. What survives is the POST-fog window,
opened by nothing in normal play. It was kept so `mark.on=nocursor` could put the engine's own
build cursor **through our frame** for an A/B; **that is no longer what it does** — the clean cut
deleted the composite and `markown`'s capture with it (2026-09-20,
[gpu-status](gpu-status.html) §2.81), so `nocursor` now only means "our pass does not draw the
build cursor" and the engine's lands in the reference surface like the rest of its frame. The
A/B is a diff of the two buffers now, not of one.

> **KNOWN CRASH, PRE-EXISTING AND UNFIXED: `mark.on=nocursor` plus a world click kills the
> game.** Found 2026-09-20 while verifying an unrelated finding. It faults on the GAME thread,
> reading a page boundary inside a system module. **It reproduces on `main`'s own DLL** —
> md5-confirmed against the instance's copy, with the lever file absent — three runs, three
> crashes, so it is neither the clean cut's nor any recent landing's. Root cause not found and
> not looked for. Do not use `nocursor` in a session that clicks the world; nothing else is
> known to trip it. What was decisive throughout is not the
arithmetic but the bound — §6.1's gap is not something a wider buffer can close.

| Marker | Ours how | Engine side |
|---|---|---|
| Health bar | re-drawn from unit state | `0x46A430` prologue detour |
| Group digit | **re-drawn** as one glyph out of our own text atlas (G13p, §6.4) | the `0x469CF9` `DrawTextCustomFont` call SKIPPED |
| ShowRanges labels | **re-drawn** the same way, at the engine's own point on each circle | ride the skipped order driver |
| Order markers, route dots, target sprite/circle, build-site rect, range circles | **re-drawn** at native resolution from a game-thread snapshot of the order lists (G13o, §6.3) | the driver call `0x469BFC` SKIPPED |
| Build-cursor footprint, drag band box | **re-drawn** from the six rect globals (G13n) | the two `0x4BF8C0` call sites redirected and the engine's pair SKIPPED |
| Selection rect | already native since G12b | `0x4699EB`/`0x469B8A` redirected through a **per-unit** test — a unit `tagpu_native_owns_unit` does not own keeps the engine's |

**There were two capture windows, because fog divides the block.** Window A was hook 8
`0x469BD7` → hook 9 `0x469D2C`, drawn with the fog rule applied (the engine's block runs
*before* `0x4848E0` and is darkened by it); window B is the two `DrawTranspRectangle` calls,
drawn with fog off, because the engine never darkens the build cursor. **Window A is gone as
of G13p** and window B is opened by nothing in normal play — only `mark.on=nocursor` opened it,
so the engine's own build cursor could be put through our frame for an A/B. **The capture itself
is deleted since 2026-09-20** (§2.81): the token survives and still stops our pass drawing the
cursor, but nothing of the engine's is copied anywhere. Everything from
here to §6.1 is therefore the history of a mechanism we no longer run, kept because the
addresses and the blend argument in it are still the map.

The draw order our pass keeps is the engine's own order inside the block: order markers and
their `ShowRanges` labels (`0x469BFC`), then the health bars over them (`0x469CB9`), then the
group digit over those (`0x469CF9`), and the build cursor last of all, after fog.

Fourteen call-site redirects and one prologue detour. **No collision with the other passes**:
the redirects *call* `0x471F90` and `0x4BF8C0`, so whatever `fxown` and `terrown`
installed on those still runs.

**What the capture buffer holds under a blend.** Exactly one primitive in either window
reads the destination: the order pass's target sprite. Ours is key-filled, which is what
it already read out of the engine's frame today, because `terrown` fills the viewport with
that same key. **`DrawTranspRectangle 0x4BF8C0` does not** — it is named for its hollow
centre, not for translucency, and its four clipped edge runs only ever store, never load
[CORRECTED 2026-09-03: earlier text here called its "transparent edges" blend-reading].
The drag band box rendering as a clean white outline rather than washing out like the star
is the visible confirmation.

**That was originally called harmless, and it was not** [CORRECTED 2026-09-03]. What
those primitives *read* is unchanged; what they *write* is a function of it. The target
sprite (`0x439740`, the pulsing star at a move/attack waypoint) alpha-composites through
`AlphaCompsteBuf2OFFScreen 0x4B8500`, whose inner loop at `0x4CBF99..0x4CBFAC` is
`out = tab[(src << 8) | dst]` with the LUT pointer at `*(*(u32*)0x51FBD0 + 0xC0)`
(`0x4B6220` is just `mov eax,ds:0x51FBD0; ret`). [BINARY-VERIFIED] With `dst` = the key,
that is a blend against palette 254 — bright cyan — so the star rendered **teal** where
stock TA renders it olive over grass. Measured in a 32x32 box on the sprite: **17.6 % of its
pixels cyan-family before, 0 % after** (an earlier "14 % -> 1 %" in this branch used a
palette-index set that also caught tree-canopy greens; this colour-based measure is the one).

**The fix was an identity LUT around the drawer.** `tab[(s<<8)|d] = s` for every pair makes
the composite a plain copy, so the sprite lands in our buffer as its own palette indices.
**Retired with window A in G13p** — the star is ours now and the engine's has no buffer of
ours to read, so it composites against the engine's own frame exactly as stock does. Under
`passive` and `trace`, where the engine draws into its key-filled surface and we composite
that surface, the star is teal again; that is a debug mode's business.

> **Do NOT install this at hook 8 and restore it at hook 9.** The first revision did, on
> the reasoning that a *global* can safely be put back a frame late, and that is wrong —
> see the paragraph below for why the slot cannot hold a pointer of ours across a frame at
> all. The star is drawn at `0x469BFC`, which is *before* the `0x469C03` drawUnits early
> exit, so an abandoned frame really does reach the sprite with the swap live.

What else drew in the window could not reach the LUT, with one data-gated caveat: the rects
and circles are `DrawLine`, the group digit's `DrawTextCustomFont 0x4C14F0` blits through
`0x4CCF60`, and the health bars are ours. The route dots go through `CopyGafToContext
0x4B7F90`, which is *usually* a masked copy — but `0x4B7FF7` reads the sub-frame byte at
`+0xB` and routes anything non-zero into `AlphaCompsteBuf2OFFScreen 0x4B8500` itself
[BINARY-VERIFIED]. Stock `pathicon` frames do not carry it, which is why the dots come
through solid; a mod or a different build whose frames do would reproduce the same
teal-against-the-key bug on the dots, outside the bracketed call. That is a property of
the GAF data, not of the code, so it is worth knowing rather than asserting away.

**The swap is bracketed around the drawer's two call sites, not the frame, and that is
load-bearing.** `[globals+0xC0]` owns a 64 KB heap buffer: `0x4BA5C0` allocates it through
TA's allocator, `0x4BA5F0` frees it from the graphics teardown, and `0x4BAAD0` (`rep movsd`
of 0x4000 dwords) plus `0x4BA750` refill it when `palettes\PALETTE.ALP` loads per game.
[BINARY-VERIFIED] A pointer of ours left there across a frame would therefore be
overwritten by a table reload — silently un-fixing the star *and* leaving the engine's real
table stale for every other blend — or handed to TA's free at teardown. `0x439740` has
exactly two direct `E8` callers (`0x439516` in `0x4394E0`, `0x439C7D` in `0x439B30`), so
wrapping them scopes the swap to a call that always returns and no engine alloc/free/reload
can observe it. Its address IS also in a table — 19 times in `.rdata`, as the `+8` field of
the 25-byte order-descriptor records behind `*(u32*)0x512344` — but **that field is never
read in this build**: the dispatcher only ever loads `+0`, `+4`, `+0xC`, `+0x10`, `+0x14`
and `+0x15`. So the two wrappers are the whole path today, and if that slot were ever
brought into use both would be bypassed silently. [BINARY-VERIFIED]

### 6.1 Cost, and the one honest gap

Window A is not opened at all unless something can draw in it: the engine's own SHIFT
hotkey (`KeyboardHotkeySampler(0xF9)`, called through the engine's function so a
different keymap cannot make us disagree with it) or a watched HotUnit carrying a
squad tag with `damagebars` on. With `damagebars` off — the default when the registry
value is missing — the common frame costs nothing at all.

**The gap: the captured layers are clipped to the offscreen.** The engine's drawers clip
to the OFFSCREEN, so at zoom < 1 order markers and group digits stop while the world carries
on past them. Health bars, which are the always-on markers, do not have this limit because
they are re-drawn.

**G13f moved that edge but did not remove it.** `vpwide` widens the engine's addressable
viewport rect, and the same rect is what `DrawGameScreen` copies into the offscreen's clip
— so with `vpwide.on` armed the capture reaches the **surface** bound rather than the 1×
viewport (at 0.5× on a 1024×768 frame, screen `[288,863]×[192,575]` instead of
`[352,799]×[208,559]`; confirmed with a waypoint at `s=(318,542)` that used to be clipped).
`layer_begin` asks for the addressable rect for exactly this reason, and the intersection
with the context clip is what keeps it inside our scratch. [The **right** edge of that G13f
figure does not follow from the mapping and is probably a slip: the surface's engine column
1023 maps to `(1023 − 576)·0.5 + 576 = 799`, not 863, about the same centre the left edge's
288 is exact for. Re-derived and re-measured at 0.467× in G13n as `[307,785]×[205,563]`,
which does match. Not re-taken at 0.5×.]

**And there are two bounds, the clip rect and the surface — `ctx+0x00`/`ctx+0x04`**
[MEASURED 2026-09-04; the order DISASSEMBLED 2026-09-25]. Every DrawLine and
`DrawTranspRectangle` line first passes `0x4BEA20`, which clips its ends to the clip rect at
`+0x1C..+0x28` (exe-reverse-engineering.md, `0x4BEA20`); the line writer `0x4CC7AB` then opens
by calling `0x4CC650`, which reads the context's WIDTH and HEIGHT and rejects or clips the line
to `[0,w)×[0,h)` whatever that rect says. Widening the clip rect therefore cannot carry a line
past the surface. So the wider-buffer idea this note used to
propose — give the window its own buffer and own `CTX_PITCH` and the clip fields — would
also have to lie about `+0x00`/`+0x04`, and every drawer in the window would then be
rasterising against a geometry the *engine's* frame does not have. That is why the fix for
window B was not a bigger buffer.

**G13n closes window B by re-drawing it instead.** The build cursor and the band box are one
rectangle from six world globals and one flat GUI colour (§4), so `tagpu_mark.c` derives them
and the engine's two `DrawTranspRectangle` calls are skipped outright. Measured before the
change, 1024×768 at 0.467×: pointer at screen (880,400) → engine point (1228,418), mode 14,
rect globals populated, **nothing drawn**; at (170,250) → engine point (−294,97), same. After
it, both draw. Parity checked as a pixel diff against the captured path with the same frame:
**zero differing pixels** at 1× and at 2.144× outside the animated minimap and cursor sprite,
for the green footprint, the blocked-red footprint and the white/black band box.

**Window A was still bounded, and G13o closes the order half of it by porting** (§6.3).
Widening the buffer was the alternative and it is not one: it runs into both the
`+0x00`/`+0x04` bound above — every drawer in the window would then be rasterising against a
geometry the *engine's* frame does not have — and the cost, since the window opens ~83× per
presented frame (§6.2) and its key fill would scale as 1/z² against that multiplier.

**G13p closes window A** (§6.4). Its last engine primitive was the group digit — which needs
`damagebars` AND a squad tag (`0x469C50` lets a unit through on either, but `0x469C97` then
skips the whole unit when `damagebars` is clear), so a default install opened the window on no
frame at all — and that digit is now drawn out of our own text atlas. Nothing the engine draws
lands in a buffer of ours any more.

**And the text bound is not the same one as the line drawers'.** `DrawTextCustomFont 0x4C14F0`
does not clip a string, it **rejects** it: `0x4C6AE0` copies the context's clip rect and
`0x4B6750` is a full-CONTAINMENT test, so a string whose measured box is not entirely inside
that rect is not drawn at all. [BINARY-VERIFIED 2026-09-05] A digit or a label in the outer
ring at zoom < 1 therefore did not stop short, it disappeared — which is what the A/B shows.

**The input half of the same boundary IS closed.** G13e named it — the engine can only
*name* screen positions inside its own viewport, and a click outside it does nothing at all
(measured) — and G13f closes it: with `vpwide.on` a click in the ring selects and orders
like any other ([GPU status](gpu-status.html) §2.3b, §3.1). Without that arm the pre-G13f
behaviour stands and a ring click is *dropped* rather than landed on the wrong world point
(`tagpu_zoom.h`).

### 6.2 The capture runs ~83× per presented frame [MEASURED 2026-09-03]

The game thread and the GL thread are not in step, and they are not even close. With the
stack armed, almost everything in `DrawGameScreen` is skipped — terrain, units, features,
effects and fog are all ours — so the engine's frame is cheap and free-runs, while ours is
the slow half. Counted on a live skirmish at 1024×768: **9 300–10 200 hook 8 → hook 9
blocks per 120 presented frames, i.e. 78-85 captures for every frame the player sees.**
`cnc-ddraw` presents from its own thread (`ogl_render_main`), which leaves the primary
surface's critical section long before `tagpu_overlay_draw` runs, so the read is concurrent
with the game thread by design.

Two consequences, both measured with SHIFT held:

- **The publication must only ever be REPLACED, never emptied first.** `mark_hook8` used
  to `layer_clear` on the way in and republish at hook 9; that hole is open for the length
  of one capture, and at 80 captures a frame the GL thread landed in it **13 times in 120
  presents (~11 %)** — an order overlay that visibly flickered on and off the whole time
  SHIFT was down. Deciding "nothing this frame" *before* the capture and leaving the last
  publication standing otherwise takes it to **0 in 840**.
- **Two buffers are enough, and that was checked rather than assumed.** The writer
  alternates slots, so the buffer the GL thread is uploading is only reclaimed two
  publications later. Instrumented for the case where the slot about to be key-filled is
  the one the reader still holds: **0 in ~50 000 publications at 1024×768**. It is the
  `glTexSubImage2D` finishing inside two of the engine's blocks that makes that true, so it
  is the number to re-take if the layer ever grows much faster than the block does.

The post-fog window (build cursor, band box) had the same shape with one twist: its "there
was nothing to draw" is only knowable *in arrears*, because no `DrawTranspRectangle` came.
It was therefore decided at the **next** frame's hook 8, about the frame that just ended —
a one-block ghost where the older code had a hole most of a frame wide. Two residuals came
with that: the block in which a drag ended still carried its last rect, and the second of
the two calls continued into the buffer the first had published, so a present between them
showed the outer outline without the inner. **G13n removes all of it** — the window is never
opened, because both its primitives are re-drawn (§6.1) — and the machinery is kept only for
`passive`, where the engine draws its own again.

---

### 6.3 G13o — the order block, ported (2026-09-04)

`tagpu_order.c`. The engine's driver call at `0x469BFC` is redirected to a stub that runs on
the **game thread**, applies §3.1's selection rules itself, walks each chosen unit's order
list exactly as §3.2 does, copies what the drawers need into an arena and returns without
letting the engine draw. The present thread only ever walks the arena.

**Why the game thread.** The order list is a linked list whose nodes the sim frees
(`unit+0x5C`, `node+0x4A`), unlike the unit array, which is stable storage a render thread
may read at any time. A present-thread walk can follow a pointer into a recycled block (still
mapped, still readable, now someone else's data — `IsBadReadPtr` does not catch that), into a
cycle, or into a freed page. The snapshot runs at the instant the engine's own driver did,
with its own arguments in hand.

**The one sim-side write is reproduced, deliberately.** The target sprite `0x439740` writes
its last-seen cache (`node+0x32/0x34`, flag `0x200000`) whenever it takes the live branch —
and that cache is what stops a waypoint marker following a target the player can no longer
see. A port that drops it leaks the target's live position.

**Native resolution for the lines, on purpose.** Real arcs at a segment count chosen for the
zoom rather than sixteen chords, and one SCREEN pixel of line width at any zoom (`DrawLine`'s walk
on the zoomed frame's grid, `tagpu_line.h`). The route dots and the waypoint sprite are the
engine's own frames, drawn one texel a screen pixel at every zoom (§6.5).

**Publication.** Two arenas, the index stored last, only ever replaced. Two are NOT enough on
their own here: the block republishes ~83× per presented frame (§6.2) and building a frame's
marker geometry does not outrun that — measured, a seven-record arena was lapped part way
through and three markers went missing from the frame. The gather therefore takes a private
`memcpy` of the records in use and walks that, re-taken once if the published index moves
under it.

**The gate is a node-list diff, not a pixel diff.** Native resolution means the frames
deliberately differ, so `order.on=trace` runs both sides in one pass: our snapshot logs its
node list, and four more call-site redirects inside the walker (`0x439BAC`, `0x439BF2`,
`0x439C37`, `0x439CBE`, plus the two `0x439740` sites `markown` already owned) log the
engine's. **16 650 records over 1 665 complete blocks, 10 distinct nodes, both driver flags
and four distinct capability masks: zero disagreements** on the node set, the dispatched mask
bits, the flag, or the chained `pos` — including bit 4's not-restored rule. (Seven further
blocks were sliced short by the log reader, never by the engine: in each the engine's list
was a truncated prefix of ours and `eng-only` was empty.)

**And the visual pass**, 1024×768, a construction vehicle with six queued build sites and a
route: at **1×** ours and the engine's put the site rects on the same corners in the same
colours and the dots on the same points at the same spacing; at **0.25×** with four sites
queued out in the ring, the engine draws none of them and no route at all while ours draws
every one, out to the map's north-west corner and the east edge; at **2×** the lines are
hairlines one screen pixel wide rather than magnified 1997 pixels.

**Not closed by G13o**: `ShowRanges`' text LABELS (the circles are there), the group digit,
and window A's remaining life for that digit. All three are text, and text is L2 — §6.4.

### 6.4 G13p — the text, and the end of the capture (2026-09-05)

`tagpu_text.c`. The two remaining engine-drawn world-anchored things in the frame were both
strings: the group digit at `0x469CF9` and the labels `DrawRangeCircle 0x438EA0` writes beside
each `ShowRanges` circle. Both are now ours, and window A is retired with them.

**No font was reverse-engineered.** `DrawTextCustomFont 0x4C14F0` blits through
`0x4CCF60(base, pitch, font, str, x, y, fg, bg, transparent)`, **cdecl, nine arguments, taking
its destination directly** — the first two are its own OFFSCREEN's `+0x0C` and `+0x08`
(`0x4C173E`/`0x4C1738`). No context, no clip rect, no bound of any kind: it writes exactly
`sum(widths) × font[0]` pixels wherever it is pointed. So we point it at a buffer of ours and
TA rasterises its own glyphs into it. Called with `(fg,bg,transparent) = (255,0,0)` the store
`if (colour != transparent)` keeps only the set bits, which makes the result a **1-bit coverage
mask** rather than a coloured sprite — the atlas is colour-free, so one raster serves the same
string in any colour and a colour change costs nothing. (An earlier draft of this section said
the weapon-range labels *need* that because theirs flashes every game tick. They do not:
`0x438EA0` hands the flashing colour to the LINE drawer only, and the label goes to
`DrawTextCustomFont`, whose foreground is `[globals+0x208]` — set once at `0x4696E7` and
untouched inside the block, which is what §"The text globals" of the engine map says. The
design stands; that reason for it did not.) Field
map and evidence: `exe-reverse-engineering.md` §"The in-game bitmap font".

**The font and the colour are latched on the GAME thread, at hook 8.** `SetFont 0x4C1420`
runs many times a frame, so a present-thread read of `[globals+0x204]` gets the side panel's
font as often as the game's; between hook 8 and `0x469CF9` nothing calls `0x4C1420` or
`0x4C13A0` (full-image scan of both call-site sets), so one latch is exactly what the digit
and the labels would have drawn with. `[globals+0x208]` is their colour — `gui[0xF]`, set at
`0x4696E7`.

**Constant SCREEN size, snapped to the game-pixel grid.** A bitmap glyph magnified with the zoom
is the 1997 art this pass exists to stop — two pixels tall at 0.25×, blocky at 4× — so the
quad is sized by `1/zoom`, as the order art is (§6.5). And it is snapped: the vertex shader
applies the zoom, so the snap (`snap_game_px`) takes the post-zoom position, rounds it onto a
whole game pixel, the grid the resolve keeps, and hands back the point that transforms to it
(under `devres`, where nothing resolves, the target pixel). Without that the anchor arrives
fractional from the marker pass's own `project()` and each 1-px stroke is resolved across two game
pixels — **measured at 1×, ss=2: 66 pure-white pixels in "build distance" against the engine's
183; 209 against 205 snapped to the target grid.** A target-grid snap still leaves half a game
pixel at other zooms: **on the reclaim sweep's readout, 72.8 % of glyph pixels blended at
1024×768 over six zooms and 70.8 % at 3840×2160 over four, against 1.0 % and 1.2 % on the game
pixel.**

**The label's anchor is the engine's.** `0x438EA0` remembers the second endpoint of the
segment whose index is `labelSlot·3` and draws the string at `y + 4`; the slots are a running
count for the nine def ranges and a literal 0/1/2 for the three weapon ranges
(`exe-reverse-engineering.md` §`0x4390A0`). Our circle is a smooth arc rather than the
engine's chords, so the anchor is computed from the engine's own angle
`(slot·3 + 1)·(0x10000/N)` and placed on OUR circle.

**And the range circles are round again.** Reading `0x438EA0` for that anchor showed it hands
one `radius<<16` to both `TurnXLookup` and `TurnZLookup`: the 0.89 at `0x4FD2C0` is the TARGET
circle `0x4399F0`'s, applied to its y radius only. G13o squashed both drawers and drew every
range circle 11 % flat.

**The gates, all live at 1024×768, ss=2, `shadow-struct`, a squad-tagged commander with
`ShowRanges` on:**

- **The group digit is PIXEL-IDENTICAL to the engine's at 1×** — 0 differing pixels in a
  45×30 box around it, 19 bright pixels each way, ours against the engine's own with
  `mark.on=nodigits`.
- **At 0.25× ours draws it out in the ring and the engine draws nothing** (16 bright pixels
  against the engine's 10, and those ten are the health bar): the unit's 1× projection is
  screen x=1672, i.e. x=850 at that zoom, well outside the `[432,688]` band the screen-sized
  offscreen leaves addressable.
- **The eight labels land on the engine's own pixels** — `"weapon1 range"` 209 bright against
  its 205, same position, same glyphs — and at 2× the text stays one screen size while the
  circles thin to hairlines.
- `order.on=trace` still logs both node lists in agreement, and `mark.on=nocursor` still
  opens the post-fog capture.

**Not closed by G13p**: nothing world-anchored is left engine-drawn. What remains engine-side
inside the viewport is the mouse cursor sprite, which is screen-space and correct at 1:1 at
any zoom.

### 6.5 The engine's cursor art, at every zoom (2026-10-27)

`tagpu_order.c` (`art_build`, `draw_sprite`, `draw_dots`, `route_step`), `tagpu_mark.c`
(`tagpu_mark_emit_art`), `tagpu_vk_mark.c`. The route dots and the waypoint sprite are the
engine's own `anims/cursors.gaf` frames — `pathicon` (`cursor_ary[21]`, `main+0x148D3`) and
`cursor_ary[idx]` (`main+0x1487F`, `idx` = the order descriptor's `+0x10`) — laid out for a
zoom the engine never had. How each rule was chosen, with the lab's measurements:
[tascene](tascene-design.html), *The order markers*.

**The art is decoded once, on the game thread, into an atlas of ours.** At the first
`tagpu_order_snapshot` (inside the `0x469BFC` marker block) that finds `pathicon`, `art_build`
decodes every frame of `cursor_ary[1..21]` with `tagpu_gaf_decode_cov` into a 512×512 R8 atlas,
one palette index a texel. A texel a frame does not draw holds a **key**: the lowest index no
drawn texel of any frame uses (if all 256 are used, no frame is kept). The frame table per
sequence holds the atlas rect, the hotspot (GAF frame `+0x04`/`+0x06`) and the duration, the
u16 of the sequence table's second dword (`seq + 0x28 + 8i + 4`, as `0x4B8B30` reads it). A
sequence of more than 64 frames, a frame wider or taller than 64, or one past the atlas's room
is left out from that frame on, and the log line counts it. Every byte is written before
`InterlockedExchange` publishes the atlas, and nothing writes it again — the cursor table is
filled once by its loader (`0x429C84`), so the first decode is the session's art. **No engine
pointer crosses to the render thread for the art**: the record carries the descriptor's cursor
index, and the render thread looks the frames up in our table. **MEASURED 2026-10-27, retail:**
`order: art 238 frame(s) of the cursor table, 0 left out, key 0, rows to 321 of 512`.

**The sprite** is frame `(gameTime / (2 · frame 0's ticks)) % count`, `0x439740`'s rule, drawn
at **opacity 0.70**. The engine blits it through `PALETTE.ALP`, a 50/50 mix of art and ground
(engine map, "The waypoint sprite is translucent"); 0.70 is a look chosen 2026-10-27, more solid
so a waypoint reads at a glance over busy ground. **The dots** are opaque at rest, as the
engine's are. Both are **one texel a screen pixel at every zoom** — the engine's picture at 1×,
never a magnified sprite — with the frame's corner put on a whole game pixel by pre-image
(`snap_game_px`, the text's rule, §6.4).

**The route line** (flag == 1 records only, the engine's rule):

- **Pinned to the map on one lattice.** At level `j` the dots stand `48 · 2^j` world units
  apart, and every other dot of level `j` is a dot of level `j + 1`. The zoom selects level
  `round(−log2 zoom)`, then holds it until the zoom is 0.65 of a level past it. A dot belongs to
  the coarsest level it is on — the trailing zero bits of its index on the finest level drawn —
  and takes that level's opacity, which walks to 1 (the zoom's level and coarser) or 0 (finer)
  over 300 ms of wall clock (`QueryPerformanceCounter`). So a zoom moves no dot, the dots a
  change of level adds or drops fade in or out, and at rest every dot is opaque or gone. At 1×
  the level is 0: the engine's 48-unit spacing.
- **The march** adds `1.6 / zoom` world units for each game tick since the last frame, for a
  step of 1 to 30 ticks only (a step back or a longer one is a load or a seek and moves nothing):
  1.6 screen pixels a tick at every zoom, which at 1× is the engine's 48 per 30 ticks. It counts
  game ticks, so a pause freezes the dots and the game speed scales them.
- **Every leg marches from the same anchor, 0.** The engine starts each leg's dots at its own
  order's age, `(age % 30) · 48 / 30`; ours share one march for the whole line, so the dots of
  two legs stand at the same phase from their starts where the engine's would not. A dot's frame
  still counts from the order's age, `(age / frame 0's ticks) % count`, one frame further each
  dot along the finest level drawn — which on retail data changes nothing, `pathicon` being one
  frame.

**In the marker pass** the art is its own bucket (`MAXORDA` 36 000 vertices, six a frame), drawn
as **one blended triangle draw** (`TAGPU_MK_TEX_ART`, `TAGPU_MKDRAW.blend`) before the order
lines, so every line lies over the art. The engine interleaves them per record in mask-bit order
(`0x439B30` tests 0x1 at `0x439B87`, 0x2 at `0x439BCC`, 0x4 at `0x439C12`, 0x8 at `0x439C57`:
build rect, dots, target circle, sprite), so its target circle lies under its own sprite and a
later record's lines over an earlier one's art; one draw cannot reproduce that, and art under
lines hides the least of a waypoint. The dots are walked only over the part of a leg that
projects into the viewport (`leg_on_screen`), so `MAXDOT` (512) bounds the dots drawn rather than
the lattice points from the leg's start, which at 8× zoom (a 6-unit step) would end 3 072 world
units in. A raw (uncompressed) cursor frame is keyed on its colour key at decode, as the blitter
keys it; every retail cursor frame is RLE. Every other draw
of the pass is opaque. The fragment shader's textured, non-text path outputs alpha = the vertex
colour slot, which the art's vertices fill with the opacity, and keys out the art's own key
(`uKey = artKey` for that draw); every other path writes alpha 1. On Vulkan the atlas is a third
descriptor set (`s_setA`, `IMG_ART`), uploaded once per slot because it never changes, and the
draw binds `s_pipeTriA`: `s_pipeTri` with `SRC_ALPHA` / `ONE_MINUS_SRC_ALPHA` on colour and the
target's alpha kept (`ZERO` / `ONE`). The heartbeat counts art quads as `ordart=`.

**OBSERVED 2026-10-27**, Vulkan on Xvfb with the reference setup's GPU, 1024×768, `ss` 2, an
ARMCK given three queued moves, paused: the sprites and the dots draw; four wheel notches out
fade every other dot away within about 300 ms while the rest stay opaque, and the sprites keep
their size; wheeling back in fades them in.

**Not closed:** the march speed in game was not measured (the capture's timing was too coarse);
it is the arithmetic the lab measured at 11.7–12.1 px per 250 ms at 0.5×–2×. Not run on GDI
(unchanged: the engine draws its own markers there) or on Windows. The draw order differs from
the engine's where a record's target circle or build rect meets art (above). The replay gate ran
the resource test groups, whose input `tagpu_mark.c` is: all passed.

## Appendix — addresses & offsets

### Functions

| VA | Role | Convention |
|---|---|---|
| `0x46A530` | **DrawUnitSelectBoxRect** (rotated model-AABB rect) | stdcall(ctx,unit), ret 8 @`0x46A605` |
| `0x467A50` | rotate+project 4 corners, draw 4 lines | stdcall(ctx,&pos,&pts4,&rot), ret 0x10 |
| `0x4CB650`→`0x4CB6A0` | 3DO tree AABB (min/max, 16.16) | (model,&min,&max,flag) |
| `0x4B6CC0` | rotate vector by unit rotation | (corner,out,&rot) |
| `0x46A430` | **DrawHealthBars** (one unit's bar) — sole caller `0x469CB9` | stdcall(ctx,unit,x,y), ret 0x10 |
| `0x4BF6F0` | **DrawBar** — clipped solid fill, edges inclusive (worker `0x4CCDEA`) | stdcall(ctx,RECT*,u8), [CORPUS TADR] |
| `0x4C14F0` | DrawTextCustomFont (group digit, labels, clock). **Rejects** a string whose box is not wholly inside the ctx clip rect (`0x4C6AE0` + `0x4B6750`); `ctx` may be NULL | stdcall(ctx,str,x,y,maxW), ret 0x14 |
| `0x4CCF60` | the glyph blitter — **takes base and pitch directly**, no ctx, no clip, no bound | **cdecl**(base,pitch,font,str,x,y,fg,bg,transparent) |
| `0x4C6AE0` | `OFFSCREEN::GetClipRect` — 4 dwords from `this+0x1C` | thiscall(RECT*), ret 4 |
| `0x4B6750` | RECT **containment** (inner wholly inside outer), not intersection | stdcall(RECT*,RECT*), ret 8 |
| `0x4C1420` / `0x4C13A0` / `0x4C13D0` | SetFont → `[globals+0x204]`; SetTextColors(fg,bg) → `+0x208`/`+0x20C`, each skipped on −1; SetTextTransparentColor → `+0x210` | — |
| `0x4C1B80` | KeyboardHotkeySampler — id `0xF9` → GetAsyncKeyState(VK_SHIFT) | (keyId), ret 4 |
| `0x48CC30` | order-marker driver (per player unit, mask/flag rules §3.1) — sole caller `0x469BFC` | stdcall(ctx,&main+0x142F3), ret 8 |
| `0x439B30` | order-list walker, dispatch by mask `(*(0x512344))[type*0x19+0xC]`; restores `pos` before bits 0..3 and not before bit 4 | (unit,mask,ctx,view,flag), ret 0x14 |
| `0x438C00` | build-site rect (TADR `ADDR_DrawBuildSpotQueue`) | ret 0x14 |
| `0x4394E0` | route dots (pathicon GAF, flag-gated) + target sprite | ret 0x14 |
| `0x4399F0` | target circle (16 chords, GUI[0xC]); **the only drawer that squashes** — y radius × the 0.89 at `0x4FD2C0` | ret 0x14 |
| `0x439740` | animated target sprite (`cursor_ary` GAF, alpha blit) + debug AoE circles | ret 0x14 |
| `0x4390A0` | per-unit range circles (cloak/kamikaze; all with ShowRanges) | — |
| `0x438EA0` | **DrawRangeCircle** (symbol) — terrain-following segmented circle + label; `(int)(r×2π×0.125)` segments, **no squash** (one radius to both lookups), label at the second endpoint of segment `slot×3`, drawn at `y+4` | (ctx,view,centre,radius,colour,label,slot), ret 0x1C |
| `0x465AC0` | UnitInPlayerLOS | stdcall(player, unit), ret 8 |
| `0x485070` | GetPosHeight — pure read of `main+0x14287`, high words `[p+2]`/`[p+0xA]` only | stdcall(POS16_16*), ret 4 |
| `0x4B70EF`/`0x4B7123` | TurnXLookup / TurnZLookup — TurnX is the **sine** and TurnZ the **cosine**, off one table at `0x509F00` (512 × s16, `8192 = 1.0`), TurnZ adding a quarter turn to the index | **cdecl** — the callers `add esp,8` |
| `0x4FD2B0` / `0x4FD2B8` / `0x4FD2C0` | the three doubles: 2π, 0.125, 0.89 (the target circle's y/x radius ratio) | `.rdata` |
| `0x4BF8C0` | **DrawTranspRectangle** — hollow rect (build cursor / band box) | (ctx,RECT*,colour) |
| `0x4BE950` | DrawLine; `0x4CC7AB` DrawLine2 | stdcall(ctx,x0,y0,x1,y1,colour) |
| `0x416E00` | "SelBoxes" toggle (bit2 of main+0x37F2F); default set @`0x430E84` | — |
| `0x4194C5` | "ShowRanges" toggle (`xor dword[main+0x391BF],1`) | — |
| `0x42FD42` | load registry "damagebars" → main+0x37F06 bit0; live toggle `0x496058` | — |

### DrawGameScreen call sites (markers)

`0x4699EB` select box (ground) · `0x469B8A` select box (air) · `0x469BD7` hook 8
· `0x469BE1` SHIFT probe · `0x469BFC` order markers · `0x469CB9` health bar ·
`0x469CF9` group digit · `0x469D2C` hook 9 · `0x469D8E` fog · `0x469EC5`/
`0x469F1E` build-cursor/band-box rects · `0x469FCB` chat · `0x46A04A`/`0x46A061`
clock text.

### Data

| Where | What |
|---|---|
| `main+0xDCB` | GUI colour byte array (`GetGuiPaletteColor`); indices used: 0 backing/black, 1&9 build-spot (unselected), 3&0xA build-spot (selected), 4 build-blocked/flash, 0xA select box+healthy+build-OK, 0xC low-HP/target/kamikaze, 0xE mid-HP/ShowRanges, 0xF cloak/band-box/text |
| `main+0x142F3` | camera block: +0 `CameraToUnit`, +0x2C eyeX, +0x30 eyeY [CORPUS] |
| `main+0x14357` | unit array base (stride 0x118); `0x1435F/0x14367` HotUnits (u16 ids) / count |
| `main+0x14377` | `MODEL_PTRS` — Model3DONode* per unit type [CORPUS] |
| `main+0x1439B` | UnitDef array base (stride 0x249) |
| `main+0x1487F` | `cursor_ary[0x15]` GAF sequences (order-target sprites, and every mouse cursor) [CORPUS]; the index → name table is in `exe-reverse-engineering.md` §"The cursor chain" |
| `main+0x148D3` | `pathicon` GAF sequence (route dots) [CORPUS] |
| `main+0x2A42` / `+0x2A43` | two player-id bytes, written independently at `0x416B25`/`0x416B38`. **The order driver `0x48CC30` picks its player range from `+0x2A42` (`0x48CC3B`); the health-bar and group-digit loop compares owners against `+0x2A43` (`0x46967D` → `[esp+0x70]`).** Which is "watched" and which "local" is [INFERRED] and this project's notes contradict each other — `effects.md`, `features.md` and `line-of-sight.md` call `+0x2A43` local, `exe-reverse-engineering.md`'s structures table calls `+0x2A42` local. Use the address the loop you are porting uses |
| `main+0x2C76` | mouse pos (POINT). **SCREEN space, not world** — measured 2026-09-03: an injected pointer at screen (400,300) reads back 400 / 300, and `0x498DA0` is what converts it to the world point at `main+0x2CAA`. (An earlier line here said world-space; that was wrong.) `0x2CBA` unit-under-cursor id; `0x2CBC` **feature**-under-cursor id (`0xFFFF` = none); `0x2CBE` the cursor index currently installed; `0x37E9C` tracked-unit id [INFERRED names] |
| `main+0x2C92..0x2CA6` | build/band rect: x1,h1,z1,x2,h2,z2 (world) |
| `main+0x2CC3` | current order byte (0xE = build; 1 = contextual, 2 Move, 3 Attack, 7 Guard, 8 Repair, 9 Patrol, 12 Reclaim, 13 Capture — measured); `0x2CC6` flags: bit0 pointer on the minimap, bit1 pointer on the world viewport, bit2 either, bit3 rect-forced, bit6 placement-valid |
| `main+0x37F06` | GameOptionMask: **bit0 = damagebars**; (bit1 AA … per shadows-cloak.md) |
| `main+0x37F2F` | display/debug word: **bit2 = SelBoxes** (default on), bit3 TreeDeath, bit4 NoShake |
| `main+0x38A47` | GameTime (marker animation clock) |
| `main+0x391BF` | ShowRanges toggle |
| `0x512344` | → order/script handler table, **end at `0x512348`, capacity `0x51234C`** (ctor `0x438450`, dtor `0x438480`), stride 0x19: +0x8 the target-sprite drawer's own address (never read), +0xC marker mask (bits per §3.2), +0x10 cursor_ary index, +0x15 `char*` name (`_stricmp 0x4F8A70`, case-insensitive, at `0x4387A9`) |
| `PlayerStruct+0x67/+0x6B` | first/last unit ptr (order-marker walk, and the selected-unit walk in `CorretCursor_InGame 0x48D220`); `+0x146` player id |
| UnitStruct | +0x5C order list head; +0x64 rotation; +0x6A/6E/72 pos (16.16); +0x92 UnitType; +0x96 owner PlayerStruct*; +0xA6 UnitID (type); +0xA8 UnitInGameIndex; +0xAC squad digit; +0x108 Health (s16); +0x10E cloak flags; +0x110 stateMask (0x10 selected, 0x10000000 alive) |
| UnitDefStruct | +0x156 CANBUILD_ptr; +0x15E..0x172 footprint extents; +0x178 size (circle radius); +0x1FA maxHP (read as u32); +0x202..0x218 ranges; +0x220 ExplodeAs; +0x241 UnitTypeMask_0 (bit28 kamikaze [INFERRED]) |
| Order node | +0x4 type; +0xE unit; +0x16 target unit; +0x22/26/2A target pos; +0x32/34 last-seen; +0x36 build type; +0x42 flags (0x200000 cached); +0x46 issue time; +0x4A next |
