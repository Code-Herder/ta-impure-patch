# The Classic hard shadow

The Classic shadow on the Vulkan lane.

*A module note: it states the module as it is now. A landing that changes the module edits its section here in place; what the landing measured and what its review found go to the commit, its `landing-review:` note and the gate's plan note. Section numbers are those of the retired [GPU status](../gpu-status.md) page, which indexes them.*

Addresses are VAs for our pristine build (ImageBase `0x400000`, md5 `8e74a1dffa1f5988624c52048f5b20cd`). `main` = `*(void**)0x511DE8`, the `TAdynmemStruct`.

### 2.83 The Classic hard shadow, put back on the lane that draws — and the default

**What was wrong.** No unit and no structure cast a shadow on the shipped configuration, in any
mode. Measured 2026-09-22 at the play defaults (`pose-inventory`, Two Continents, 1024x768):
`classicpp.cfg=shadows=0`, `=1` and `=2` gave a **pixel-identical viewport** — 0 differing pixels
of 896x704 between 0 and 1, 13 between those and 2, and those 13 were one animating 4x4 spot.
The engine's own frame had the shadow at the same camera, and its option word was not the
problem: `main+0x37F06` read `0x000C003F`, so bit2 Shadow, bit3 TShadow and bit4 FShadow were all
set. Feature (tree) shadows drew throughout — that is `tagpu_feat.c`'s own path and was never
involved.

**Why.** Landing 11-2 deleted `tagpu_native.c`'s GL tail and the silhouette and slant draws went
with it; 11-5d then deleted the eight `tagpu_posedraw_*` entry points they had called, correctly
noting that they had no caller left. `tagpu_vk_unit.c` drew the BODY range and said so under
*WHAT IT DOES NOT DO*. So the gap was a consumer gap, not a producer one: the bake has carried a
SLANT range since G16 step 6 and the posed vertex shader has carried `uRange`, `uOffset` and the
fragment stage's `uShadow` the whole time. **No shader changed in this landing and no SPIR-V was
regenerated.**

**What it is now.** Three files, one decision each.

| file | its half |
|---|---|
| `tagpu_native.c` | **the policy**. `pk->gfx_opt` (the frame packet's copy of `main+0x37F06`) and the Classic++ `shadows=` key decide, per unit, one of `TAGPU_PDSH_NONE` / `_SIL` / `_SLANT`, plus `shOffY = gy - ay`, the shift onto the ground line under the unit |
| `tagpu_posedraw.c` | **the range**. `pd_record` turns the kind into a `first`/`count` — the BODY range for a silhouette, the bake's SLANT range for a structure — and hands it over. A ghost casts nothing |
| `tagpu_vk_unit.c` | **the draw**. A third record stage, before the bodies, and two pipelines. A unit's shadow draw binds the unit's one `Unit` block; the stage knows it is the hard shadow from `uPass` ([units](units.html), *A unit's block, and the frame's*) |

**The engine's option word is read from the packet, not across the threads.** `pk->gfx_opt` is
`RDU8(ta, OFF_GFXOPT)` in the publisher, on the game thread, exactly as the marker pass reads
`damagebars` (bit0) out of the same byte. Bit2 gates both kinds; bit3 gates the SILHOUETTE alone,
because the engine tests it only on the completed-unit branch (`0x459324`) and never on the
structure one -- nor on path B's digger branch, below. Bit4 is the feature pass's and is untouched.

**A moving `digger` casts its silhouette whatever `canhover` and `floater` say.** On path B the
blit tests `digger` first (`0x4594D0`) and its inline branch (`0x4594D8..0x45951D`) draws the
silhouette with the ground clip `0x7D` alone: no TShadow bit, no `canhover`/`floater` test, no
waterline erase. `tagpu_native.c` marks such a unit `digSil` -- shadow under bit2 and `!noshadow`,
drawn without bit3, its shadow cut at `digT` and never at `waterT`. It is how a mod gives its
hovercraft a shadow: every hovercraft of Escalation (51 types) and TA Zero (23) sets `digger=1`,
and its documentation says so ("All hovercraft now cast shadows on land"). **On land only**: their
scripts' `setSFXoccupy` marks every piece `dont-cache` at water states 1 and 2 and `cache` again
at any other, and a dont-cache piece casts no hard shadow (below), so an Escalation hovercraft on
the water casts none. The digger branch itself has no water test: stock ARMSH with `digger=1`
added, whose script never dont-caches, casts on the water (onto the seabed) and across the shore
too. MEASURED 2026-12-10 on Two Continents, GDI against Vulkan, each frame diffed against the same
unit with `NoShadow=1` at the same spot: Escalation's Anaconda (its FBI, script and model) darkens
251 px on land and 1 on the water on GDI, and the ARMSH clones (`digger=1`, and `digger=1` +
`Upright=1`) cast on land, water and shore on both; ARMSH casts none on either. Over water the
engine's shadow is teal and ours navy at the same darkness: the engine blends through the palette
table `PALETTE.ALP`, we blend 50 % black ([shadows and cloak](../shadows-cloak.html) §1), as for
every shadow on water.

**A dont-cache piece casts no hard shadow, of either kind.** The slant takes `(P_FLAGS & 3) == 3`
pieces (`0x45A610`); the silhouette `0x45A470` is cut from the composite, which the builder bakes
from the cached pieces alone for a finished unit (its filter `0x459963`, mode 1; an unfinished
unit's composite bakes them all, `0x459971..0x459985`), and the dont-cache pieces are drawn
live after the shadow is blitted (path A `0x4593D4..0x4593FF` after `0x459353`, path B
`0x45962F..0x459641` after `0x4595E9`). The unit vertex shader (`tagpu_posedraw.c`) applies the
same `vis >= 3` test to both kinds in the shadow pass, so a wind generator's mast, a walking unit's
dont-cache limbs and a hovercraft whose script dont-caches it on the water cast nothing, here as on
GDI. **Not covered:** an unfinished unit's silhouette, which the engine casts from its dont-cache
pieces too; ours drops them (it draws no shadow at all for a unit the nanoframe pass shows, which
is the play default, so only `nano.off` shows the difference). And the wiki's browser mockup (`tascene-render.js`, `silhouettes`) still casts a
silhouette from every visible piece, so it differs from the DLL for a mobile unit whose `Create()`
dont-caches a visible piece.

**Path B on Vulkan comes from the engine's rule, not from its composite.** Which path a unit takes
is whether its composite has a depth plane (`0x45927E`), and a Vulkan launch never builds a
composite: DllMain removes the draw `0x458810`, and every call of the builder `0x4586A0`
(`0x45890C`, `0x45936E`, `0x4595FC`, `0x459670`) is in that draw or in the blit `0x459200` it
calls, whose only other caller `0x458430` has no caller [DISASSEMBLED 2026-12-10]. So the publisher (`tagpu_packet_pub.c`) sets
`TAGPU_PK_U_DEPTHPLANE` from the composite when there is one (GDI) and otherwise from the
builder's own choice (`0x4586A0`, `0x4586D6..0x4586F0`): unit `+0x114` bit 0 -- the type's
`zbuffer` key, copied at create -- or a build fraction that is not 0.0. The digger branch, the
waterline tint and erase and the digger clip of the body all hang on it; before this rule none of
them ran on Vulkan. A carried unit takes neither from its own flag: the engine blits the parent's
shadow before it walks the cargo (path A `0x459319`/`0x459353` before `0x459415`, path B `0x4595E9`
before `0x459646`) and clips the merged sprite by the parent's waterline and digger test after it
(`0x4596EB..`), so the native pass gives cargo no shadow and the parent's thresholds, moved into
the cargo's frame by the two altitudes' difference and the two depth bases' (`0x32`, `0x7D` for a
digger: a cargo pixel is merged on its own base, the threshold is built on the parent's,
`0x45971C..0x459722`). A finished unit's path is its type's, as on GDI: the finish `0x41B8D0` clears the composite
(`0x41B923`) and the next draw rebuilds it from the finished state [DISASSEMBLED 2026-12-12].
Accepted, not modelled: a finish `0x41B8D0` refuses (the builder's type has no build list,
`0x41B8F1..0x41B8FF`), after which GDI keeps the nanoframe's plane and draws path B; and a
finished mobile unit without `ZBuffer`, which GDI draws piece by piece with no composite and so
no shadow (`0x45895A..0x4589AA`) until `Object3do+4` is next cleared, where the native pass casts
one. The animated faces' class has the same two gaps ([units](units.html)).

**Two pipelines, because one 50 % blend per silhouette PIXEL is not one per surface.** This is the
GL twin's stencil dance restored: mark the silhouette into the stencil with colour writes off,
then blend where the mark is with the op that ZEROES it, so a second fragment on that pixel fails
`EQUAL 1`. Both draws see the same depth buffer with depth writes off, so they cover exactly the
same fragments and no mark outlives the unit that made it — and two DIFFERENT units' shadows still
stack, as the engine's two separate blits do. Without it a building's slant compounds wherever two
faces project onto the same ground.

**So the seam's depth attachment carries a stencil plane now.** `tagpu_vk_world.c` already named
the stencil aspect in its view and cleared it (its own comment: *"a view of them must name it, or
the framebuffer is refused"*); `tagpu_vk.c` did the opposite, on a comment claiming a view with
both aspects "cannot be used as a plain depth attachment on every driver". The world module is
right and the seam now matches it: aspect mask, `stencilLoadOp = CLEAR`, `depthStencil.stencil =
0` in the clear value. `TAGPU_VKPASS.stencilok` says whether the chosen depth format has the plane
at all, and a device without one gets **no hard shadow** rather than an unmasked one. Same shape
as `flipok` and `lineok`. Both formats the seam takes carry the plane (§2.91), so it is 1 wherever
there is a depth format.

**`shadows=` now defaults to HARD (2), and that is a consequence rather than a preference.** SOFT
was the default and has drawn nothing since landing 11 D2 deleted `tagpu_shadow.c`: that module
was the only producer of `TAGPU_SHADOWHAND`, so `tagpu_vk_shadow_prepare` returns 0 on every frame
and the consumers' refusals are gated on the same `shadowOn` that goes to 0 with it. Both halves
went dark together and nothing said so. **The soft map is still unported** — reviving it is
writing the producer (the light basis, the map extent, the heightfield caster mesh), which is a
feature landing of its own.

**The render-options row follows.** `Shadows` is `Off|Hard` — two stages, not three. Offering
`Soft` would be offering `Off` under another name. `shadows=1` in a hand-written cfg is still
read; it draws nothing and the row then shows `Off`, which is what the player is getting.
`Shadow quality` (`shadowres=`) sizes that map and nothing else, so it is greyed unconditionally
instead of being left looking live.

**No gate stands between the engine's slant and ours.** A Vulkan launch removes the engine's unit
draw at `0x45AE73` ([units](units.html), *The engine draws no unit on a Vulkan launch*), so its
cached structure shadow is never blitted and every slant on the screen is `tagpu_vk_unit.c`'s.
Under `tagpu_gdi.on` the engine draws every shadow as stock and none of ours.

**Measured, 2026-09-22, `pose-inventory` at the play defaults, 1024x768, paused.**

| measurement | number |
|---|---|
| `shadows=0` vs `=2`, structures camera (`eye 3100 1200`) | **2 571 px** of 630 784 (was 0) |
| `shadows=0` vs `=1` | 39 px — the soft map still draws nothing |
| `shadows=0` vs `=2`, ground camera (`eye 1716 806`, 24 units on screen) | **4 261 px** |
| the darkening, both cameras | median **0.509** of the bare terrain, single-moded (1 619 of 2 571 samples at 0.51) — the mask works; the GL twin's unmasked version was bimodal at 0.25 and 0.50 |
| against the ENGINE's own frame, one ARM solar collector on grass | our shadow's bounding box is the engine's within **1 px** on all four sides, its centroid within **1.4 px**, IoU 0.72 under one darkness classifier applied to both |
| against the engine, the eight largest mobile-unit shadows | centroid within **1 px** in x and y on every one |
| GPU frame time (`ftime.on`, `--maxfps 0`, paused, interleaved 2/0/2/0) | p50 **0.155–0.157 ms** with, **0.150 ms** without — about **6 us** |
| the whole change with `shadows=0`, against the parent build | **0 / 11 px**, which is the fixture's own cross-run floor (old vs old 0, new vs new 11) |

**The engine's Options → Visuals `Shadows` checkbox clears three bits, not one.** Measured on a
live game: `main+0x37F06` goes `0x000C003F` → `0x000C0023`, so bit2 Shadow, bit3 TShadow **and**
bit4 FShadow move together. With it off, `shadows=0` and `shadows=2` differ by **11 px** — we draw
none either, which is the whole of the requirement that the player's own toggle wins.

**Not covered.** An aircraft's shadow is drawn — visibly on the ground below a hovering airframe,
which is `shOffY` working — but it was **not** compared against the engine: the air cluster's
units are airborne on one launch and landed on the next, so the two frames are not the same
situation and the pair proves nothing. The GL twin's own rule is restored unchanged; nothing about
it was re-measured here.
