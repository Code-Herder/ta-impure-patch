# GPU posing for 3DO units — the G16 plan

**Status: in build.** Gate 0 (§0) and Gate A (§0b) are measured and passed, the level generation
(step 3) landed on 2026-09-08, and the per-type bake (step 4) is being built; the shader, the
gates that follow it and the deletion of the CPU emitters are not. §7 is the running score. The
rest of the page records the design grilled out on 2026-09-08 and the measurements taken while
planning.

The pass this replaces is `tagpu_native.c`'s unit emitter. Today it reads the engine's **posed
vertex buffer** `prim+0x22` and rebuilds a 14-float stream vertex per triangle corner, per unit,
per frame. The engine rewrites those buffers **in place, on the game thread, in two stages**
([engine map](exe-reverse-engineering.html), "The repose"), which is the pose race
[§2.9](gpu-status.html) detects and works around. G16 stops reading them: the geometry becomes a
static per-type vertex buffer and the pose becomes a per-piece matrix built from the engine's
**fields**, exactly as the replacement-mesh pass (`tagpu_hires_draw.c`, deleted by landing 11
D3) did since it was
written.

---

## 0. Gate 0 — SETTLED 2026-09-08. The oracle omitted pitch and roll.

**The answer: the residual was the omission, not the buffer. There is no lag component at all,
and G16 is unblocked.**

The question was whether the residual `tacob pose-check --all` reported on fast movers —
**4.1 / 7.0 / 48.4 / 77.2** world units on the tank, fighter, gunship and bomber against 0 on
the kbot, building and ship — was the vertex buffer lagging the fields (the standing
attribution) or the checker applying **yaw only** while the engine folds **all three** body
words at `0x45B0DB`.

**Measured twice, offline and live.**

*Offline, from evidence already in the tree.* Each tracked fixture records its base piece's rest
vertices (`node=`) beside the engine's posed ones (`vbuf=`), and the base piece composes as
`posed = R(turn + body)·v + (off + move)` — so Kabsch on those pairs recovers `R` exactly and a
ZXY extraction gives the triple. Supplying it takes **all eight classes to exactly 0.000**:

| class | unit | yaw only | with the recovered body | recovered body (pitch / heading / roll) |
|---|---|---|---|---|
| kbot | ARMPW | 0.000 | **0.000** | +0.00° / −82.86° / +0.00° |
| tank | ARMSTUMP | 4.110 | **0.000** | −12.34° / −90.00° / +0.00° |
| building | ARMWIN | 0.000 | **0.000** | +0.00° / −180.00° / +0.00° |
| fighter | ARMHAWK | 7.023 | **0.000** | +0.00° / +94.78° / −23.96° |
| gunship | ARMBRAWL | 48.373 | **0.000** | +0.00° / −19.85° / −50.38° |
| bomber | ARMTHUND | 77.188 | **0.000** | +0.00° / +88.59° / +0.02° |
| ship | CORBATS | 0.000 | **0.000** | +0.00° / −90.00° / +0.00° |
| sub | CORSUB | 0.002 | **0.000** | +0.00° / −84.38° / +0.00° |

The recovery validates itself: on **five of the eight** — kbot, tank, building, ship and sub —
the heading it recovers reproduces the fixture's recorded `yaw` to within 2 units, and the
recovery never sees `yaw`. The tank is the one that makes the point: its residual was 4.110, so
it is not one of the four that already read 0, and its heading still comes back exactly right
while its *pitch* comes back as the −12.34° the old checker was throwing away. A fit to noise
would not agree with a number it was never shown.

*Live, with the fixed instrument.* `pose_dump` now folds the cached triple and prints it. A
fresh capture of the tank and the bomber reads **`err=0.00` on every piece**, against 5.45 and
77.19 before, and the tank's recorded `body=(63290, 49152, 0)` is **exactly** the triple
recovered offline from its own fixture — the game reproducing a number solved for out of a file.

**Two things came out of it that were not the question.**

1. ***The cached triple is not always the live one.*** The tank read `body=` and `live=`
   identical. The bomber read cached `(0, 16128, 3)` against live `(0, 44767, 65508)` — a
   heading **28639 units (157°)** apart — and the drawn geometry follows the **cached** one.
   Which of the two moves, and why, is **not established**; the new `live=` field is what will
   say on the next capture. G16 is on the right side of it either way: `recon_begin` folds
   `Object3do+0x18/+0x1A/+0x1C`, which is what the compose folds.
2. **`hires_pose` had the bug the oracle had — FIXED 2026-09-09.** The replacement-mesh pass
   posed in model space and applied the heading alone as an outer rotation (`uYawEnc`), so a
   glTF unit was drawn without the terrain's tilt — right on level ground, wrong on a hillside,
   and wrong by 157° of heading on the bomber above. It now folds the whole cached triple
   through `pose_accum_body` like `recon_begin`, and the caller sends 0 for the shader's yaw
   whenever a pose was produced so the rotation is applied once. Measured against the same unit
   drawn natively on the `selbox-slope` hillside; the flat-ground and Kbot frames are
   byte-identical to the old build. `model-import.md`, "The body turn is all three words".

**What changed in the tree.** `pose_dump` folds all three cached words (so its `err=` is now the
same quantity `recon_err` reports) and prints `body=` and `live=`; `tacob`'s parser and
`pose_check` take `body=` when the fixture has it. **The tracked fixtures predate `body=`**, so
`pose-check` still reports their old residuals and labels them `legacy: yaw only`. Regenerating
them is `tools/cobtrace_fixtures.py`, which also regenerates `cobtrace.log` and needs
`tacob fit-world` re-run for the tank's `replay.json` — a separate gate (`tacob run --all`,
nine byte-identical replays), deliberately not done here.

---

## 0b. Gate A — PASSED 2026-09-08. Nothing reconstructs wrong, and the extremes are exact.

Gate 0 fixed the oracle on eight one-unit fixtures. **Gate A is the same oracle over a screen
inventory**: 69 units, both sides, all eight classes plus the two extremes of stock content —
`ARMSCORP` / `CORSCORP` (36 pieces, the most in the game) and `CORGANT` (574 vertices, 304 faces,
the most of either). It is the last thing before the GPU path is built on the reconstruction,
and it needed **no new code**: `recon_err` has always folded all three body words, so the whole
gate is `tagpu_posewatch.on`, a camera stop per cluster, and the `native:` line's own counters.

The fixture is `scenarios/pose-inventory.json`; the arm set, the four stops and the full numbers
are in `research/notes/evidence/posewatch/gate-a-2026-09-08.txt`.

| stop | units | guard | rest | norecon | errmax | units flagged (err ≥ 4) |
|---|---|---|---|---|---|---|
| ground, on hold | 28 | 4814 | 15084 | **0** | 61.97 | 5 |
| ground, walking | 29 | 4951 | 15114 | **0** | 61.97 | 6 |
| structures | 26 | 1850 | 25500 | **0** | 39.81 | 3 |
| **the extremes** | 12 | **0** | **0** | **0** | **0.00** | **0** |
| air | 35 | 3845 | 0 | **0** | 35.50 | 3 |

The naval classes are a second load on Anteer Strait (`scenarios/pose-inventory-sea.json`): both
submarines, four surface ships, the patrol boats and the tidal generators, on hold and then under
move orders — 4404 lines, all `dirty=1/1`, `norecon` 0, and **no ship and neither submarine
flagged at all**, moving or still.

**Three things it establishes.**

1. **No model failed to reconstruct.** `norecon` is 0 in every window across 82 unit types:
   `pose_accum_body` returned a whole piece tree every time. That is the number §3 says to take
   before the landing, and it is zero.
2. **No disagreement without the engine's own flag.** All **27142** `posewatch:` lines of the run
   read `dirty=1/1`; **not one read `dirty=0/0`**. That is precisely the signature `recon_watch`
   was written to catch — "a large err with the flag clear both times" would mean the guard's
   bracket is not the whole window — and it is absent. Every err over 4 model units is a buffer
   the engine was itself declaring stale or mid-rewrite.
3. **The extremes are exact.** The 36-piece trees and the 304-face model read **errmax 0.00**
   with zero guard trips and zero rest-equal reads. Piece count and face count are not where
   this breaks.

The residuals that *are* there are the two §2.9 already names: a walking unit reads 10–19 (a tick
of animation), an aircraft 24–35 with `rest=0` — its buffer is being actively composed and the
guard catches the rewrite.

**What it found that was not the question.** A handful of **structures** read byte-equal to their
own rest vertex arrays *permanently* — `rest=` runs at tens of piece-reads per frame while
`guard=` names only three to six units — with the pose flag set on both sides of every read. So
their err is the model's own size for the whole session and `posefix` draws them from the
reconstruction every frame rather than occasionally. Identified by peeking
`Object3do+0x0C → unit+0x92 →` the def's name: "Gaat Gun", "Sentinel", "Solar Collector" (both
sides), "Vulcan", "Scorpion", "Wind Generator", and one aircraft, "Hurricane". **Why the engine
leaves those buffers at rest is not established.** It does not touch Gate A — the rest-equality
detector catches every one and the reconstruction is what gets drawn — and G16 stops reading that
buffer at all, so it becomes moot rather than fixed.

---

## 1. What moves, and what it is replaced by

Four places read `prim+0x22`. **All of them move** (owner's call, 2026-09-08):

| reader | what it draws | after G16 |
|---|---|---|
| `emit_geom` → `emit_node` | unit and wreck bodies; the silhouette shadow and the Classic++ depth pass re-draw the same vertex range | GPU-posed from the type's buffer |
| `emit_slant` | a structure's cached ground-projection shadow | GPU-posed, with the engine's integer snap in the shader |
| `emit_wire` | the nanoframe wireframe | GPU-posed, `GL_LINES` from the same buffer |
| `recon_err` / `pose_dump` | the oracle — not drawn | `recon_err` was deleted with the emitters in step 8; **`pose_dump` is the only thing that reads the buffer now**, and it is a one-shot debug trigger, not part of a frame |

`emit_fx_model` is **not** in scope: it rotates raw model vertices for effects models and never
touches an `Object3do`.

## 2. The decisions

Marked **[owner]** where the human chose in the 2026-09-08 grilling, **[mine]** where the
interview was cut short and the call was left to me — those are the ones to overturn first.

| # | decision | |
|---|---|---|
| 1 | All four readers, one landing | [owner] |
| 2 | The pose is read on the **render thread from the fields**, not snapshotted on the game thread | [owner] |
| 3 | **No per-unit fallback and no per-unit refusal** — there is one renderer, and it degrades *inside* a unit rather than dropping it | [owner] |
| 4 | Cache **split**: static geometry per type, material stream per (type, owner, atlas generation) | [owner] |
| 5 | A **level generation** owned by `tagpu_reclaim`; `s_aabb`, `s_sbox` and `s_pmap` adopt it in the same landing | [owner] |
| 6 | Two isolated gates with honest tolerances, not "0 differing pixels" | [owner] |
| 7 | **No fixed piece cap.** The pose goes in a std140 **UBO** sized for a few hundred pieces, and `HPOSE` with it | [owner] |
| 8 | The flat SHD shade is computed **in the vertex shader** from a baked rest normal | [mine] |
| 9 | A **posed twin** of the native program (and of the shadow depth VS), not a mode switch in the existing one | [mine] |
| 10 | One geometry buffer per type carrying **three ranges** — body triangles, slant triangles, wire lines | [mine] |

### Why the render thread, and what residual it leaves

The pose fields are written by the game thread — `0x480C90` (a COB `move`) and `0x480D22` (a COB
`turn`) — with no interlock either way. Reading them from the render thread can therefore mix
pieces across a tick boundary: leg A at tick *N*, leg B at tick *N+1*. The words are aligned 16-
and 32-bit, so there is no torn word, and **the rest-pose class is gone by construction** —
nothing we read is ever `rep movs`'d from a rest array. The residual is bounded by one tick of one
piece, which is strictly smaller than what the pass draws *today*, where the engine's buffer lags
the fields by a whole tick for the entire unit.

A game-thread snapshot would remove even that, at the cost of a new detour and a **second**
per-unit lifetime to guard. Not worth it for an artifact nobody can see.

## 3. Lifetime — the delete pattern, and the one thing it does not cover

The per-unit half needs no new machinery, and the guarded surface gets **smaller**:

| read | allocation | guarded by |
|---|---|---|
| `o3+0x00/+0x08/+0x18/+0x1E`, every `prim` field (`P_FLAGS`, `P_TURN`, `P_POS`, `P_NODE`) | inside the `Object3do` | `tagpu_reclaim` — `FreeObjectState 0x45AAA0` deferred until the render thread has completed the pass; the gather-time `o3` re-read against `unit+0x9E`; `ptr_ok` / `IsBadReadPtr` |
| `prim+0x22`, the posed buffer — **no longer read** | a separate `MEM_Free` at `0x45AAB2`, freed *before* the object at `0x45AAF6` | (was the same, one block earlier) |
| `node+0x04/+0x10/+0x24/+0x2C/+0x30`, faces, indices | the **model template**, shared by every unit of a type | nothing today — see below |

So G16 drops a dereference rather than adding one, and the pose fields live in the allocation the
destructor frees **last**.

**What is new is the template.** Today the template is read afresh every frame (faces, indices),
so a stale pointer is a one-frame read. G16 **caches** a GL buffer built from it, which turns the
same stale pointer into a wrong model drawn for the rest of the session. Three existing caches
already have this shape and no invalidation at all: `s_aabb` and `s_sbox` (keyed by node pointer)
and `s_pmap` (keyed by mesh + node pointer).

**The fix, for all of them:** a level generation.

- `tagpu_reclaim` already owns the level teardown `0x491B60` and wraps it on both sides: a pre-hook
  that runs on the game thread **before** the cascade frees anything, holding the render thread off
  for the duration, and a post-hook after it returns. It bumps an interlocked counter in the
  **post** hook and exposes `tagpu_reclaim_level_gen()`. *(This page said "pre-hook" while the
  plan was being written; the landing review caught that a bump there is re-read by a pass already
  past the overlay's teardown gate, which would refill the caches from templates about to be
  freed — [thread-safe destruction](thread-safe-destruction.html) §6a carries the reasoning.)*
- Every cache entry is stamped with the generation it was built under. The render thread drops
  and `glDelete`s mismatched entries — **GL deletion never happens on the game thread**.
- The bake itself runs inside the overlay-driver pass, which `teardown_active()` already gates,
  so the template read is covered by the existing handshake with no new state.

**Four things invalidate a baked buffer**, not one:

| trigger | why | detected by |
|---|---|---|
| level teardown | node pointers can be recycled by the next level | `tagpu_reclaim_level_gen()` |
| GL context loss | every GL id dies | `tagpu_native_glreset()` |
| **atlas reset** | `tagpu_gaf_atlas_reset` runs when the shelf fills (`a->full`) — **every UV changes** | a generation on `TAGPU_GAFATLAS` |
| **owner** | `face_texframe` picks `tab + owner*0x18` for team-colour faces | part of the cache key |

### One renderer: degrade inside the unit, never drop it

**There is no per-unit fallback path and no per-unit refusal.** A game does not ship a second
renderer against the possibility that its first one fails, and neither do we. Every condition
that looked like a per-unit failure in the first draft of this plan is either a *data* condition
with a local answer or a *pass-level* condition that already has one:

| condition | what it actually is | the response |
|---|---|---|
| a piece's parent link does not resolve | the piece tree, not the renderer | leave **that piece** at rest. `pose_accum_body` already sets `done[i] = 0` and `hires_pose` already uploads the identity for an undone piece — the unit draws, with one piece unposed |
| a face's indices or texture do not read | already handled per face today (`continue` in `emit_node`) | skip **that face** at bake time |
| more pieces than the pose storage holds | our own array size, not the engine's | removed — decision 7 |
| GL objects cannot be made, no atlas | the **pass** cannot run at all | existing behaviour: the pass is not armed and hands the draw back to the engine, exactly as `tagpu_r3d_ready()` already gates it |

What is left to log is not a refusal but an **anomaly**: once per model, at bake time, when the
tree walk finds something that should not exist. One line per model, not per unit per frame, plus
a counter in the `native:` line.

⚠ **`[CORRECTED 2026-09-08, by building it]` This paragraph used to name three things as the
anomaly — "a piece whose parent never resolves, a face with neither a texture nor a colour, a node
whose vertex array does not read". Measured over the 67 distinct models of the pose inventory,
they are not one kind of thing:**

| what the walk finds | over 67 stock models | so it is |
|---|---|---|
| a face with **neither a texture nor a colour** | **every model has some** — 238 faces, 3402 of 124814 baked vertices (2.7 %) | ordinary content. The engine's own rasteriser skips them too, and the slant raster *fills* them (the footprint quad). A **count**, `nomat=` |
| a face outside the emitters' `3 ≤ fvc ≤ 32` | 30 faces, in 14 of the 67 | ordinary content. A count, `odd=` |
| a piece whose **node or vertex array does not read** | **0** | an anomaly, `anom=` |
| a piece whose **parent link never resolves** | **0** | an anomaly, `anom=` |

Reporting the four as one number logged 1486 anomalies on a scene that has none. The first two
are statistics and are logged only under the lever's `log` token; the last two get a line whether
or not logging was asked for, because nothing in stock content produces either. That the parent
walk never fails is the same fact Gate A read from the other end: `norecon` was 0 there too.

The instrument to measure how often
any of it happens **before** the landing already exists: `tagpu_poserecon.on` forces the
reconstruction for every unit on every frame, and `s_poseNorecon` counts the walks that failed.

### Step 8's two decisions — SETTLED 2026-09-09, before the code

Step 8 deletes the CPU emitters, so every condition that today *falls back* to one has to become
something else. These are the two questions the deletion could not be written without.

#### A. The refusal ledger

The rule is §3's: **degrade inside the unit, never drop it.** Applied to every place the gather or
`posed_pose` can refuse today, with the invariant that makes each answer safe by construction
rather than by luck:

| refusal today | what it actually is | after step 8 | the invariant |
|---|---|---|---|
| `npd >= pduCap` | our per-frame array | **cannot happen.** `pdu` is grown to the gather's count and every unit takes exactly one slot, so `npd < nu <= pduCap`; a failed grow refuses the hand-over | a counting bound, established at the loop that fills it |
| the pose arena is full | our arena | **degrade: that unit draws AT REST for that frame** — right geometry, right material, right position, fog, shadow and depth. **Not only "animation frozen"**: the shared block gives every one of the 256 piece slots an identity matrix and `pvis = 3`, and body visibility is normally carried by an ALL-ZERO matrix, so under the degradation the pieces the unit is *not* showing (flares, muzzle pieces, anything HIDden) are drawn too, and non-`cached` pieces cast a slant shadow. Right unit, wrong pose — visibly, not just statically | the rest block is **one shared static identity block**, so the degradation consumes no arena and cannot itself fail |
| a piece's parent link never resolves (`!done[i]`) | the piece tree, not the renderer | **degrade: THAT PIECE at rest**, the rest of the unit posed. `hires_pose` has always done exactly this | identity is a valid matrix for any piece; the unit's other pieces are unaffected |
| `nparts != g->nparts` | a cache-identity re-read | **redundant.** `tagpu_posebake_unit` already matches the cache entry on `nparts`, so equality holds at every call site. It becomes the loop bound it always was | established by the lookup, one call earlier |
| `o3` / a node pointer does not read | a **lifetime** question | the lifetime is the argument, and it already exists: the gather re-reads `o3` against `unit+0x9E`, and `tagpu_reclaim` defers `FreeObjectState 0x45AAA0` and the model-template frees until the render thread has completed the pass. `ptr_ok` stays as a cheap filter on a VALUE; **the `IsBadReadPtr` is not the safety argument and is not written as though it were** | [thread-safe destruction](thread-safe-destruction.html); CLAUDE.md's standing debt |
| the type will not bake — over `TAGPU_PBMAXPIECE` (256) pieces, or past `PB_MAXVERT` (262144) vertices | **content past a bound**, not a renderer failure | **the unit draws nothing, and it is logged once per model.** This is the one honest drop, and it is named as one rather than dressed up | the bounds are 1.7× and 3× the largest thing the compatibility suite's mods ask for (150 pieces and 87 568 vertices, Escalation's CORMS; stock's largest is 36 pieces), and a bake that refuses is *remembered*, so the log is one line per model and not one per frame |
| the material walk disagrees with the geometry walk | an internal invariant violation | unchanged — refuse and log. If it ever fires, the split is broken and a buffer that lies is worse than a missing unit | `mat_bake`'s own `c.nv != g->nvert` |

**The one thing that is genuinely lost** is the ability to draw a >256-piece or >262144-vertex model
at all. No model of stock or of the compatibility suite's mods passes either, and the alternative — keeping a
whole second renderer against content that does not exist — is what decision 3 exists to refuse.

#### B. When the pass cannot arm at all

`tagpu_posedraw_ready()` returns 0 on a missing GL entry point, a shader that will not compile or
link, or `GL_MAX_UNIFORM_BLOCK_SIZE` under `PD_BLOCK` (14 336). Today those units go to the CPU
emitter. After the deletion there is nothing to go to — and handing them back to the engine is not
free either, because `owndraw`'s detours are installed at DLL attach and already skip the engine's
unit rasterisers, so **"draw nothing" is the default failure**: every unit in the game invisible.

**The decision: `owndraw` does not skip a unit's rasterise until the pass that replaces it has
published that it works.** Not a retained CPU path — the engine's own rasteriser is the fallback,
which is what §3's table already says for a pass-level condition, and what `tagpu_r3d_ready()`
already gates.

This is available because **`tagpu_owndraw_classify` is a per-call runtime decision, not a static
patch.** The detour is installed once at attach, but whether it returns 1 is decided per unit per
call — that is the same mechanism `fx.on=passive` uses to hand the draw back live. So the
classifier gains one gate: it reads a readiness word the posed pass publishes.

**Why it is safe by construction, and not by timing.** `s_state` is a single aligned `int`, written
only on the render thread, and it moves `0 → 1` (ready) or `0 → 2` (refused) after the programs
have compiled and the buffers exist; `tagpu_posedraw_glreset()` puts it back to `0` **before** the
new context is used. The classifier, on the game thread, only ever reads it. A single aligned word
written once and read elsewhere yields the old value or the new one, never a torn one — so the
question is only which direction a stale read fails in:

- reading **stale "not ready"** when the pass has just become ready → the engine draws a unit we
  also draw. That is a **double draw** for at most the frames between the pass arming and the
  classifier's next call, and it is the near-invisible one the notes already describe (the engine's
  8bpp under our RGB). Harmless.
- reading **stale "ready"** when the pass cannot draw → the unsafe outcome, and it **cannot
  happen**: the word is only ever set to 1 *after* readiness has been established, and is cleared
  to 0 before a context change invalidates it. There is no ordering in which it says 1 first.

So the failure is safe by *direction*, which is a property of the write order and not of how fast
either thread runs. This is strictly better than today as well: today a `s_state == 1` that a
context loss has invalidated draws nothing for those frames, because the gather has already taken
the posed branch.

#### The budget — 10 players × 1000 units

`[OWNER, 2026-09-09]` a patch raising the unit limit to **1000 per player across 10 players** is
coming, so step 8's degradations are designed against 10 000 units rather than against 200. What
each bound does when it is reached, at that scale:

| bound | today | what it limits | at 10 000 units |
|---|---|---|---|
| `MAXNV` / `s_vtrunc` | 49152 verts | the shared CPU vertex stream | **gone for units** — and it was already truncating at 281 units on screen (§4 step 7), which is the whole reason the CPU path is both slower and drawing less |
| the pose arena | grown each frame to the gathered pieces (`tagpu_native.c`) | poses buffered per frame | exact: the bake keys its entry on the unit's own `nparts`, so the sum is what the loop can ask for; only a failed allocation reaches the rest-pose degradation above |
| the unit gather | grown each frame to `n_units + n_wrecks` | units gathered per frame — **on screen only**, not alive | cannot drop a unit: a failed grow refuses the hand-over whole ([GPU status](gpu-status.html) §2.86) |
| `PB_MAXMAT` | 30 721 (keep 1 024) | `(type, owner, atlas gen)` material streams | cannot be reached: the size is the frame's bound (every unit, wreck and ghost the packet carries), and no entry a frame has asked for is evicted during it; from the keep on a new entry recycles an older one, so a level holds its busiest frame's entries |
| `PB_MAXGEOM` | 30 721 (keep 512) | models baked at once | the same bound; a wreck's model and a ghost take entries of their own ([A′1](tadr-port/content-ids.md)) |

**Only `MAXNV` is step 8's.** The rest are sized for 1500 units a player × 10 players by
[GPU status](gpu-status.html) §2.86, which also removed the gather's silent drop.

## 4. The architecture

### Per type, built once (the geometry buffer)

One walk of the `Model3DONode` tree produces, per vertex: the **rest position**, the **rest
normal** of the vertex (the mean of its faces'), the **piece index**, a quad's four corner normals
(twelve SNORM16, so the fragment stage can blend the four corners' shade rows), the face-corner slot (the fan mapping an *n*-gon's
corner onto a quad's UVs, `slot[t] * 4 / fvc`), and a degeneracy flag. Three ranges are laid
down in the same buffer:

```
[ body triangles ][ slant triangles ][ wire lines ]
```

- **body** — every face that `emit_node` would emit, with the quad rule applied, and face 0 kept
  whatever `N_SELPRIM` says — the engine's body bake skips it (`0x459AA2`), and which face the
  loader leaves there is open ([engine map](exe-reverse-engineering.html), *The rasterisers paint
  only faces that run clockwise on screen*);
- **slant** — every face except face 0 when `N_SELPRIM != -1`, flat, following `0x45A610`'s
  rules rather than the body rasteriser's;
- **wire** — each drawable face as a closed polygon outline.

Keyed by `(template root, level generation)`. Static: it survives an atlas reset and a team change.

### Per (type, owner, atlas generation) — the material stream

`uv`, the colour-key flag, the flat colour, a **skip** flag, and for a convex textured quad its
own frame: the corner's point in it, the fourth corner `(a,b)` and the frame's atlas rect, from
which the fragment stage maps the quad per pixel (`tagpu_posebake.h` lists the thirteen floats;
[GPU status](gpu-status.html) §2.99). The frame is a fact about the geometry, but only a textured
face needs it and the rect is material, so it rides the material stream and the geometry stride
stays as it is. A face with no resolved texture
*and* no flat colour is skipped by the engine's rasteriser too — today that changes the vertex
*count*; here the face is baked anyway and the skip flag collapses its triangles in the vertex
shader, exactly as a HIDden piece's all-zero matrix already does. **The two buffers therefore
always have the same vertex count**, which is what makes them independently rebuildable.

### Per unit, per frame

`pose_accum_body(o3, h, bt)` — the same call `recon_begin` makes — gives one 4×3 per piece with
the body turn folded into the base piece. One `glDrawArrays` per unit from the type's buffer,
with the per-unit uniforms the pass **already** sets (fog word, cloak alpha, waterline, digger,
nano state, caster triple).

**The pose goes in a std140 UBO, and there is no piece cap.** `TAGPU_HMAXPIECE 48` and `HPOSE`'s
`nd[64]` / `acc[64][12]` are *our* array sizes — nothing in the engine bounds a model's piece
count, and a fixed-size GLSL uniform array is the only reason a bound was ever needed. GL 3.1+
guarantees `GL_MAX_UNIFORM_BLOCK_SIZE` ≥ 16 KB, which is 1024 `vec4` — **341 pieces** at three
`vec4` each. Sizing the block and `HPOSE` to a few hundred puts the bound an order of magnitude
above the largest stock model (36) and above any plausible mod, so it stops being something the
design has to reason about. A hidden piece still arrives as an all-zero matrix, which collapses
its triangles onto the model origin.

**`pose_accum_body`'s parent-link walk must be cached per type.** It rebuilds parent links by
scanning the node list for each sibling of each node — fine on today's rare trip frames, not fine
at 200 units a frame. The topology (parent array, accumulated rest offsets) is a property of the
template and belongs in the geometry cache entry; what stays per unit per frame is the matrix
build — `[MEASURED]` at most 36 pieces on any stock model.

### The shader

The vertex shader takes over what `emit_node` does on the CPU: the piece transform, the engine's
projection (`sx = ax + x`, `sy = ay + (−z − y/2)`), the depth key
`encBase + clamp((2y − z)/256, ±1.8)`, the world x/z the fog samples, the model height the
waterline clips on, and the **shade**.

The shade is the interesting one. Every face of a 3DO belongs to **one** piece, so its normal
transforms rigidly with that piece's matrix, and so does the mean of a vertex's face normals. The
bake averages them at rest (`piece_vnormals`, the engine's own per-vertex mean, [engine
map](exe-reverse-engineering.html) *The unit shade*), and the vertex stage rotates the result, dots it
with the engine's light and truncates it onto the 32-row SHD ramp, for a structure under the Shading
option and for nothing else ([GPU status](gpu-status.html) §2.106). A textured quad's four corners' rows
are blended over the quad's own frame in the fragment stage, as the engine's edge walk spreads them,
where two triangles would each take a plane through three. **One thing that is NOT exact:**
the engine takes its normals from the posed vertices, which the compose has rounded into 16.16 at
every axis and every level of the tree, while the bake takes them from the rest vertices. A product
`5 · N·L` within rounding of an integer can land a whole SHD row off. The Classic++ outward normal
comes off the same vector. **[mine]** — the alternative is a per-face CPU shade uploaded per unit per
frame, which keeps a streaming buffer the design is trying to lose.

`emit_slant`'s snap stays the engine's: `xi = v[0] >> 16`, `q = yi >> 2`, on the posed 16.16
value. 16.16 values are exactly representable in float32 while `|model unit| < 256`
(256 × 65536 = 2²⁴), so the chain reproduces — see §5 for what it still cannot promise.

**A posed twin of the program, not a mode switch [mine].** The existing native program's
attributes arrive *already in frame-pixel space* and are shared with the selection lines and the
effects models, which stay CPU-built. A uniform switch would leave one path reading attributes
the other VAO does not bind. The shadow depth pass needs the same treatment — `tagpu_hires_depth`
is the precedent for both.

### What stops being true

- **`s_emitTop`** (the posed model top, the shadow's height rule) is currently taken from the
  posed vertices. It becomes a CPU computation from each piece's **rest AABB** through its pose
  matrix — 8 corners × ≤36 pieces. Units with a unit record already prefer `model_aabb`, so this
  only feeds wrecks.
- **`MAXNV` / `s_vtrunc`** stop applying to units: the geometry no longer passes through the
  shared 49152-vertex stream, so a 200-unit frame can no longer truncate. That is a win, and it
  is a behaviour change worth stating.
- **The pose guard, the rest-equality detector and `posewatch`** are only reachable through the
  CPU emitters. Decision 3 removes those emitters, so they went with them — **in the last commit on
  the branch, after Gate B had run**, because Gate B needed the CPU path as its oracle. *[DONE
  2026-09-09, step 8.]*

### Built 2026-09-08 — step 4, and what it measured

`tagpu_posebake.c` / `.h`, driven from `tagpu_native_frame` beside the `emit_geom` it will
replace, behind **`tagpu_posebake.on`** (tokens `log`, `check`). **Nothing draws from these
buffers yet** — the posed program is step 5 — so the lever is off in play and the `native:` line
is byte-identical to main's without it.

**One walk, not three.** `emit_node`, `emit_slant_at` and `emit_wire` each walk the same tree with
slightly different rules, so the bake has a single `pb_walk` that both bakes and the predictor
drive, parameterised by range. A rule that lives in one place cannot drift between the geometry
buffer and the material stream — which is exactly what the "same vertex count" invariant needs.
`mat_bake` refuses and logs if the two walks ever disagree, rather than uploading a stream that
lies about which vertex it belongs to.

**The invariant is checked, not asserted.** With `check` in the lever the bake is held to the
emitter that just ran on the same unit in the same frame, on two independent quantities:

- the **body vertex count** `emit_geom` produced, against `tagpu_posebake_predict_body` — the
  bake's body range minus this unit's invisible pieces and minus the faces the material stream
  collapsed;
- the **accumulated rest offsets** the bake walked off the template, against `s_recon.rest[]`,
  which `pose_accum_body` rebuilds per unit per frame — equality to within 1/65536.

Over the whole pose inventory, four camera stops: **0 mismatches on either**, `anom=0`,
`refused=0`, 67 of 67 types baked. The largest bake is **6090 vertices** — `33 piece(s) -> 6090
vert (body 1830, slant 1824, wire 2436)`. *[CORRECTED by the landing review: this first quoted the
6090 total against a different model's breakdown (1218/1212/1616, which sums to 4046) and named it
`CORGANT`, which the log does not say — the bake lines carry a root pointer, not a type name.]*

**What it deviates from §3–§4, and why.**

| | |
|---|---|
| the anomaly counter is **four** counters | see the correction in §3: three of the four things §3 called anomalies are ordinary content |
| the cache is **128 types / 256 material streams** | 64 was reached and started evicting on a 69-unit screen. At ~2000 vertices per model that is ~8 MB + ~10 MB of static VBO, against the **2.75 MB re-uploaded every frame** today |
| `TAGPU_HMAXPIECE` (48) is **left alone**; the new bound is `TAGPU_PBMAXPIECE` (256) | decision 7 is about *our* array sizes. 48 is the replacement-mesh program's **uniform array** size, and raising that one to 256 would be 768 `vec4` of non-block uniforms — a different constraint, and not this step's. `HPOSE`, `pose_accum_body`'s parent array and the emitters' `nparts` guards all move to 256, and the three `HPOSE`s become statics rather than 17 kB stack locals |
| the topology is **cached but not yet consumed** | §4 requires the parent walk to stop running per unit per frame; the entry now holds `parent[]` and `restOff[]`, and the caller that uses them instead of `pose_accum_body`'s own walk is step 5. Until then the `check` token uses the duplication as an oracle |

**Three of the four invalidations are exercised; one is not.** The **atlas generation** and the
**owner** are in the key, so ordinary play exercises them — a wrong one simply misses. The **GL
generation** was watched on an exit to the shell, which re-creates the context: `posebake: dropped
53 geometry (taking 53 material with them) and 0 material in its own right — level 0, GL 2, atlas
4`. (That line reports the cascade separately because a material stream is only meaningful against
the geometry it was walked beside, so dropping a geometry entry takes its streams with it; without
the split the line read "0 material" on a reset that had just dropped every stream there was.) The
**level generation** was not measured *at the time*: the game did not survive a level teardown with
`tagpu_reclaim` armed (§6b of [thread-safe destruction](thread-safe-destruction.html)), and with
`reclaim.off` the generation never moves at all because the hook that bumps it is not installed.
**That blocker is gone since 2026-09-09** — deferring the model-template frees makes a teardown
survivable, and two full game → shell → game cycles were measured working (the route is the
`ta-drive` skill's `reclaim.off` bullet). So this check is **runnable now and simply has not been
run**: it no longer *rests* on step 3's verification of the identical mechanism in `cache_gen_check`,
it is owed a run of its own.

### Built 2026-09-09 — step 5, the posed program, and what it measured

`tagpu_posedraw.c` / `.h` behind **`tagpu_posedraw.on`**, off in play. This is the pass that finally
draws from step 4's buffers: a unit is one `glDrawArrays` out of its type's geometry and material
VBOs with its whole pose in a uniform block, and **no vertices are built for it on the CPU at all**.

**A twin, not a mode switch**, as §4 requires. Its VERTEX stage is the port of `emit_node`; its
FRAGMENT stage is the native pass's own, handed over by `tagpu_native_unit_fs()` rather than copied,
so the two programs cannot drift in the half step 5 does not touch. (Since 2026-09-23 that accessor
is gone: `tools/spirv-gen.py`'s `pose_unit` row pairs this vertex stage with `tagpu_native::FS`.) The shadow-depth twin is that
same vertex shader with an empty fragment shader and `uDepthPass = 1` — which is what
`tagpu_shadow.c`'s own `VS_U`/`FS_NONE` pair does for the CPU stream, so a colour-keyed texel casts
a shadow on both paths rather than one of them discarding it.

**The pose is a std140 block: `vec4 uRow[3*256]` plus a packed `vec4 uPieceFlag[64]` — 13 312
bytes**, inside the 16 KB GL 3.1 guarantees with headroom rather than sitting exactly on it. The
guarantee is checked, not assumed: `GL_MAX_UNIFORM_BLOCK_SIZE` is read at build time (**65 536** on
the reference setup) and the pass refuses to arm below 13 312, leaving every unit to the CPU emitter
instead of drawing them all wrong. The per-piece `shaded` bit needs that second array because all
twelve floats of the 4x3 are the matrix, and it cannot live in the per-type bake: it is
`emit_geom_at`'s `pieceShaded`, which is per UNIT (a COB can clear the flag).
*[The Vulkan pass carries the pose differently: one readonly storage buffer per frame slot holds
every unit's rows, flags and visibility, and each unit's base indices into it are uniforms, so the
only per-unit bound is the device's `maxStorageBufferRange` against one unit at the piece ceiling —
[GPU status](gpu-status.html) §2.86.]*

**Step 5 consumes the cached topology.** `posed_pose` (`tagpu_native.c`) builds the matrices off the
bake entry's `parent[]` instead of re-walking the node tree per unit per frame — the duplication §4
asked to have removed. Its arithmetic is deliberately still `pose_accum_body`'s, operation for
operation, because until step 8 that duplication was what `posebake.on=check` used as its oracle.
*[Since step 8 it is not load-bearing: `check` is gone with the emitter it compared against, so the
two could be reconciled — its own decision, with its own risk, and not step 8's.]* It
**refuses rather than mis-placing** a unit — a piece count that is not the baked model's, a node that
does not read, a piece whose parent link never resolved, the frame's pose arena full — the same bar
`recon_begin` sets, and the caller then falls back to the CPU emitter. A refusal is **counted, not
silent**: the `native:` line carries `posed=<units>/<tris>` and grows ` skip=<n>` when any unit fell
back.

**`s_emitTop` changed source**, as §4 said it must. Each piece's BODY-range rest AABB is baked
(`pmn`/`pmx`/`pbody` on the geometry entry) and the model top is those 8 corners through the piece's
pose matrix. Two deviations, stated rather than hidden: an AABB carried through a rotation *bounds*
the posed points rather than hitting them, so the top is an **over-estimate**; and it covers every
body face, including the ones whose material the stream collapses, which `emit_node` skipped before
it ever looked at their y. It feeds the shadow height of **wrecks** only — a unit with a record
prefers `model_aabb`.
**Gone since 2026-09-23:** `tagpu_posedraw_top` and the per-piece AABB it read had no caller once
the Vulkan lane took the units, so both were deleted.

**The Classic silhouette shadow is routed through the posed program too.** It reuses the body
geometry, so a posed unit would otherwise silently lose its shadow whenever Classic++ is off. Its
*slant* is not posed (step 6), so a structure is still drawn from `sfirst` by the CPU loop and
skipped by the posed one.

**MEASURED 2026-09-09**, 1024x768, `ss=2`, the sim **paused** so the poses are frozen.
*[SUPERSEDED by step 6, below: the pixel numbers in this table were the shader NOT snapping the
posed vertex onto the engine's 16.16 grid, which step 6 fixed for every range. Re-measured on the
same fixtures they are 0. The counts and the byte figures stand.]*

| scene | result |
|---|---|
| `pose-inventory`, ground stop, 28 units | **27 posed**, `skip=0`. The 28th is skipped before the branch on **both** paths — the diffs below are what prove the two draw the same set |
| the same, posed program vs CPU emitter | **2 differing pixels of 786 432**, max channel delta 7 — two isolated single pixels, on different rows |
| the same, **`poserecon.on` on both sides** — Gate B's protocol, the same pose through both paths so the diff isolates the port | **1 differing pixel of 786 432**, max channel delta 7 |
| `200v200`, 209 units gathered, **111 posed / 12 879 triangles**, `poserecon` both sides | **0 differing pixels of 786 432** |
| the CPU vertex stream on that scene | **33 279 verts -> 132** (the remainder is slant, wire and effects — none of them ported yet) |

So the port is a **single-pixel edge flip on one fixture and byte-identical on the other**: the shape
§5 predicts from the 2e-5 model-unit residual, and **not** the "whole face one SHD row off" tell that
would send decision 8 back for rework. That is Gate B's bar met on two scenes. What makes it a
*preliminary* reading rather than the gate itself is that neither scene exercises slant or wire,
which are step 6.

**The frame-time criterion is NOT met, and is not measurable from these runs.** At 209 units both paths
hold **58.5 fps** and are indistinguishable. `tools/tacli` rewrites `maxfps=60` into the instance's `ddraw.ini` on any launch that passes `--res` — as every one of these did — and the DLL reads it at attach, so an edit made beforehand is overwritten, which is what actually happened here. including on the two runs labelled "uncapped" at the time. **`maxfps=0` IS the unlimited setting**: `fpsl_init` maps a NEGATIVE value onto the display refresh (60 here) and only `0` falls through every branch leaving `tick_length` at 0. So the number is obtainable — it needs the value to survive the launch, not a different value. The honest statement of what was measured is the byte count
above, not a frame time. Whoever takes the real number needs the cap lifted at launch — and the
"before" half is **not perishable**, because both paths live in one build behind the lever until
step 8.

### Built 2026-09-09 — step 6, the slant and the wire, and what it measured

The bake has held all three ranges since step 4 and step 5 drew one of them. Step 6 wires the
other two — which is `emit_slant` and `emit_wire` off the CPU — as `uRange` in the posed vertex
shader plus two draws that use it. `first[]`/`count[]` and the VAO were already there; what
needed more than an offset is below.

**THE SNAP IS THE STEP, and it turned out to be the body's too.** `emit_slant_at` floors the
posed 16.16 value (`xi = v[0] >> 16`, `q = (v[1] >> 16) >> 2`, `nzi = (-v[2]) >> 16`), so §5's
1–2 LSB become a whole screen unit whenever a coordinate sits within 2/65536 of an integer. The
shader therefore rounds onto the grid before flooring — `floor(m * 65536 + 0.5) / 65536`, which
is `recon_prim`'s own rounding.

It was then obvious, and measured, that this is not a property of the slant at all: **the engine
holds every posed vertex as three 16.16 integers and every CPU emitter reads them back as
`v[i] / 65536.0f`**, so a float compose that stops short of the grid sits up to half an LSB from a
value that is exactly representable. Step 5's shader stopped short, and that — not the shade
quantisation, not the degeneracy test — is what its 1–2 stray pixels were. The snap now runs for
**every** range, before anything reads the vertex, and on `shadow-lab` it took the port from 17
differing pixels to **0**. *[The step-5 section above is corrected accordingly. The claim that a
float32 shader "cannot close" §5's residual is still true of the residual against the ENGINE; it
was never true of the residual against the RECONSTRUCTION, which is what Gate B measures.]*

**What needed more than a `first`/`count`.**

| | |
|---|---|
| the slant's per-piece rule | `(P_FLAGS & 3) == 3` — visible AND `cached`, which a COB's dont-cache clears (a CORE wind generator's mast and rotor; engine map, "Bit1 is the piece's `cached` flag"). It cannot ride the all-zero matrix body visibility uses, because such a piece still draws in the BODY range and needs its matrix there. So the block gains a **visibility word** per piece — 0 not drawn, 1 drawn, 3 drawn and casting — beside `shaded`: **14 336 bytes**, still inside GL 3.1's guaranteed 16 384, and the pass still refuses to arm below what it needs |
| the wire's per-piece rule | `P_FLAGS & 1`, the body's own — but **not by the body's mechanism**. An all-zero matrix collapses a triangle to zero AREA, which cannot produce a fragment; it collapses a line to zero LENGTH, which the rasterisation rules do not promise away. One bright pixel per hidden edge would land exactly on the unit's origin, so the wire reads the same word rather than resting on driver behaviour |
| the wire's colour | the nanoframe's animated blue is per UNIT while the material stream is per type and owner, so it arrives as a uniform on the flat path, key left at −1 as `emit_wire` writes it |
| the wire's depth | `+0.15` in the shader, `emit_wire`'s own one-notch-nearer bias |
| the waterline and digger | `_slant_set` pins both at −1e9 itself rather than taking them from the caller: the erases belong to the COMPLETED branch, never the structure branch, which is the G14j fix and a property of the range, not a choice |

The emit loops skip a posed unit and the draws pick it up, with the same stencil dance, the same
5 px offset, the same ground shift and the same line width. `nslant`/`nwire` in the `native:` line
still count the unit whichever path drew it, and `posed=` grows ` slant=U/Ttri` and ` wire=U/Lln`
when a scene has them.

**MEASURED 2026-09-09**, 1024x768, `ss=2`, the sim **paused**, the pointer parked off the units,
one build, twelve scenes. Each row is the lever on against the lever off; `recon` is
`tagpu_poserecon.on` on **both** sides, which is Gate B's protocol and isolates the port, and
`engine` is the lever off reading the engine's own posed buffer, which is what ships.

| scene | posed | slant | wire | port alone (recon) | vs the engine's buffer |
|---|---|---|---|---|---|
| `pose-inventory` ground `1716 806` | 27 / 3936 tri | 4 / 610 tri | — | **0** | 1, 1 |
| `pose-inventory` structures `2716 806` | 26 / 5849 | 23 / 4663 | — | **0** | 1, 1 |
| `pose-inventory` extremes `3616 806` | 12 / 3336 | 8 / 2126 | — | **1** | 1, 1 |
| `pose-inventory` air `2216 1606` | 17 / 2777 | 4 / 826 | — | **0** | 0, 6 |
| `200v200` | 128 / 13 219 | — | — | **0** | 4, 0 |
| `sfx-smoke` | 7 / 1094 | 1 / 76 | 2 / 822 ln | **0** | 8 |
| a nanoframe sweep (3–90 %, six classes) | 9 / 1547 | 2 / 237 | 6 / 2199 ln | **0** | 0 |
| `shadow-struct` | 5 / 709 | 4 / 500 | — | **0** | 43 |
| `shadow-lab` | 6 / 923 | 5 / 712 | — | **0** | 1 |
| `shadow-mix` | 4 / 531 | 1 / 76 | — | **0** | 0 |
| `shadow-air` | 7 / 859 | 1 / 76 | — | **0** | 2 |
| `shadow-air-fx` | 8 / 899 | 4 / 386 | — | **0** | 0 |

of 786 432 pixels, and every differing pixel in the table is an isolated single pixel — no run
longer than four, no filled region, so nothing in it is the "whole face one SHD row off" tell that
would send decision 8 back.

**The left-hand column is stable and the right-hand one is not.** The first five rows were taken
twice, on two builds whose only difference is a C comment: the port column reproduced **exactly**
(0, 0, 1, 0, 0) and the engine column moved (1/1/1/0/4 then 1/1/1/6/0), which is why it is quoted as
two readings. That is not noise in the measurement — it is the thing the column measures. A scenario
load leaves the animating pieces at whatever angle the tick reached, and the reconstruction's
residual against the engine's buffer flips a coverage sample only where an edge happens to sit on
one, so the count depends on the pose the shot caught. The port column does not move, because for a
GIVEN pose the two paths now compute the same vertex.

**The right-hand column is NOT the port, and it was measured rather than assumed.** Running the
CPU emitter against itself — `poserecon.on` versus off, the posed pass out of the picture
entirely — reproduces that column exactly, row for row: ground 1, structures 1, `200v200` 4,
`sfx-smoke` 8, `shadow-struct` **43**, `shadow-lab` 1, `shadow-air` 2. It is the reconstruction's
own residual against the engine's posed buffer, it is in the shipping build today (the guard falls
back to the reconstruction on a torn read), and the posed pass adds nothing to it. That
reproduction was taken on the **same** shots as the table row, which is why it matches to the pixel
where a re-load does not. The one
exception is the extremes stop, whose single pixel (delta 46, at 688,305) is present with the
reconstruction on both sides and is therefore the port's own — one isolated coverage flip on the
heaviest geometry in stock content.

**`shadow-struct`'s 43 is the CORE wind generator, and it moves run to run.** The 43 pixels sit in
a 16 x 19 box on `CORWIN`'s blades: thin, high-contrast, nearly edge-on quads whose silhouette runs
close to parallel with the pixel grid, so the smallest positional difference flips a stretch of
coverage samples at once and the delta is the blade-against-ground contrast (114) rather than the
size of the error. The rotor is at a different angle every load, which is why the same fixture read
17 on one pass and 43 on another. It is the sharpest thing in the fixture set for this residual and
the reason to read the two columns separately.

**Gate B: PASSED.** Its bar was "single-digit pixels, every one a single-pixel edge flip,
characterised and written down". The port reads **0 on eleven of twelve scenes and 1 on the
twelfth**, over four camera stops of the pose inventory, 200 units, both new ranges and all five
G14j fixtures.

**Gate D: PASSED at a stated tolerance.** On the five G14j structure-shadow fixtures the posed
slant is **byte-identical** to the CPU slant for the same pose (0 pixels, five of five). Against
the engine's own posed vertices the tolerance is **43 pixels of 786 432 (0.0055 %), all isolated,
none of them the port's** — and the same 43 appear with the posed pass turned off, so the number
bounds the reconstruction, which is what the shipping guard already falls back to. What is NOT
claimed: byte-exactness against the engine, which §5 withdrew and which the reconstruction cannot
deliver.

**What step 6 does not close.** Gate C (the 62 s walk) is step 7 and has not run. The 200-unit
frame time is still unmeasured and still needs the frame cap to survive the launch. The bake's
level-generation invalidation is still owed its run. The selection lines and the effects models
are still CPU-built, and are not part of this gate. *[Step 7 closed the first two — below.]*

### Run 2026-09-09 — step 7, Gate C, and the 200-unit frame time

**Gate C asks something different on this branch, and the result has to say so.** The pose race is
the render thread reading `prim+0x22` while the game thread rewrites it. The posed path **never
reads `prim+0x22` at all** — `posed_pose` builds its matrices from the pose FIELDS — so the
original window is gone by construction and the interesting reading is `guard=`, which is **0 for
every frame of both gate runs** where the CPU control refused 22 reads over the same 62 s. What
the pixels are testing is the residual §4 names: `posed_pose` reads those fields on the render
thread with no interlock, so a torn *field* read is the failure mode still available. It produced
nothing visible.

**The protocol as run.** Two Continents, one ARMCOM, static camera at `tacli eye <i> 1818 850`,
zoom 2×, **1920×1080**, 62 s, the transient detector ("differs from both neighbours while the
neighbours agree") over the **world band only** — the viewport less its top 120 px, because the
frame's top carries the engine's message log. Scheduling pressure throughout: the game
`taskset -acp 0` plus three spinners pinned to the same core, released afterwards. The fixture is
`scenarios/walk-gatec.json` and the driver was `tools/gatec.sh` (gone with the control it armed,
step 8 below); before this run there was no walk
fixture at all and the G13 legs were driven by hand, which is why their geometry could not be
reproduced (see the caveat below).

| run | path | > 350 | > 500 | > 1000 | worst | `guard=` |
|---|---|---|---|---|---|---|
| control | the CPU emitters and the guard — what ships today | 15 | 1 | **0** | 520 px | **22** |
| gate 1 | the posed program | 14 | 1 | **0** | 558 px | **0** |
| gate 2 | the posed program | 17 | **0** | **0** | 466 px | **0** |
| racing | `tagpu_posefix.off` — the guard measuring nothing, engine buffer drawn | 16 | 0 | **0** | 484 px | — |

of 3720 frames each, over a 1792×896 band.

**The rig bit, and that was measured rather than assumed.** A 0/0 on every row would otherwise be
consistent with the pressure never applying any. Two independent readings say it did: the control
run's guard refused **22** reads in 62 s, and a fifth run of the same fixture under the same
pressure with `tagpu_posewatch.on` armed caught the rewrite window **four times** — `err` 25.60,
33.42, 34.16 and 38.63 model units, which is the ARMCOM's own size (34) and §2.9's signature for a
buffer caught between the reset and the compose — plus **one rest-equality catch**, the state that
actually draws a collapsed unit. So the window the guard exists for was open four times a minute
during these runs, and the posed path drew through all of it without reading it.

⚠ **The `> 500 → 0` half of the bar is NOT discriminating on this fixture, and saying otherwise
would be dishonest.** The walk's own ceiling here is 520 px (CPU) and 558 px (posed) — above the
bar on the path that ships. That is the fixture, not a regression: §2.9's own note is that the low
band "is the walk itself", and the G13 fixture's leg geometry was never written down, so this
reconstruction of it is more energetic than the original (whose walk topped at 475–492). **Every
ranked frame was opened**, as the protocol requires: each one's transient sits in a single dense
cluster on the commander's own screen column (x ≈ 876–978 against a model centred at 996), and
each is a leg swing or a yaw at the 30 Hz sim rate presented at 60 Hz — the body orientation is
intact in the odd frame out, which the rest-pose draw's signature is not. **The band only a wrong
pose reaches — `> 1000`, the original artifact measured 1403 px — is 0 on all four runs.**

**Gate C: PASSED**, on the `> 1000` bar and on `guard=`, with the `> 500` bar recorded as
non-discriminating on this fixture and every ranked frame opened.

**The 200-unit frame time, at last.** The obstacle was never the DLL: `tools/tacli` rewrote
`maxfps=60` into the instance's `ddraw.ini` on any launch passing `--res` (all of these) and the DLL read it at
attach, so both paths reported 58.5 fps because both had hit the cap. `--maxfps` is now a sticky
launch knob (`0` is the unlimited setting — a *negative* value means the display refresh). 200v200
on Two Continents, 1920×1080, the sim **paused** with `tab` so units stop dying under the
measurement, 281 units and 76 wrecks on screen, fps read off the overlay's `units:` line arrivals:

| path | fps, two runs | frame time |
|---|---|---|
| the CPU emitters | 184.0 / 180.0 | 5.43 / 5.56 ms |
| the posed program | 313.0 / 306.9 | 3.19 / 3.26 ms |

**1.70×**, and the comparison flatters the CPU path: its line reads `49152 verts
VERTEX-BUDGET-HIT`, so at this unit count it is **truncating geometry** — drawing less than the
scene asks for and still costing 2.3 ms a frame more. The posed line reads `verts=0
posed=250/30067tri` with no `skip=` at all, so nothing fell back. That is §4's "`MAXNV` /
`s_vtrunc` stop applying to units" turning into a measured number rather than a claim.

### Built 2026-09-09 — step 8, the deletion, and what it is safe by

**898 lines out, 294 in.** `emit_geom`, `emit_geom_at`, `emit_slant`, `emit_slant_at`, `emit_wire`
and `rest_if_moved` are gone; so are the pose-race guard, the rest-equality detector, the
reconstruction (`recon_begin` / `recon_prim` / `recon_err` / `recon_watch`, `s_recon*`), `posewatch`
and its anchor filmstrip, the levers `tagpu_posefix.off` / `tagpu_posewatch.on` /
`tagpu_poserecon.on` / `tagpu_posedraw.on`, and the `native:` fields `posefix=` `guard=` `rest=`
`norecon=` `errmax=`. `tagpu_posebake`'s `check` token went with them — its two quantities were
`emit_geom`'s vertex count and `pose_accum_body`'s rest offsets, and the emitter that produced the
first no longer exists.

**Nothing reads `prim+0x22` any more**, which is the whole point: the race is not detected and
worked around, it has no mechanism. §3's table said the guarded surface would get *smaller*, and it
did — the second allocation, freed one block earlier than the object, is simply not read.

**What survived, and why.** `emit_node` stayed for the effects models, which called it through
`emit_fx_model`, until G20e drew those from the engine's own rasterisers and deleted both
([GPU status](gpu-status.html) §2.89);
`pose_accum_body` stays (`hires_pose` and `pose_dump`); the shared stream stays for the selection
lines and the effects models. `MAXNV` / `s_vtrunc` no longer apply to units, and `s_emitTop` is gone
outright — it was written inside `emit_node` and read only by the emitter path.

**The refusal ledger, as built.** Decisions A and B above were settled first and the code follows
them. Two of the refusals turned out not to exist: `npd >= MAXU` cannot happen (`npd <= nu <= MAXU`
by the loop that fills it) and `nparts != g->nparts` re-read what the cache lookup had already
matched on. The pose arena is sized from `MAXU` rather than a magic 64. *[Since
[GPU status](gpu-status.html) §2.86 the list and the arena both grow to the frame; `MAXU` is gone.]*

**The one gap the build found in its own ledger.** The bake refusing was written up as "logged once
per model" — but that log only exists under `tagpu_posebake.on`, so in an ordinary run an undrawable
model was a unit missing from the screen with *nothing at all* in the log. It is now counted as
`nobake=` unconditionally. Two more counters came out of the same reasoning: `rest=` and `unpl=` for
the two degradations, and `q=` — units queued against units drawn — because since this commit a
queued unit the draw dropped is a missing one.

⚠ **The arena degradation looks exactly like the artifact §0 describes**: a unit at its unrotated
rest orientation. That is not a coincidence — it is the same picture, arrived at deliberately. The
difference that matters is that it is bounded (past an arena sized for 2048 units at 48 pieces),
counted, and cannot cascade, where the artifact was a race. If `rest=` is ever non-zero in play, the
arena is the thing to raise.

**Two bugs the verification caught, both in code this step wrote.**

- The frame bail-out tested `nv == 0 && nhi == 0 && …` and would have returned having drawn
  **nothing** on a frame of units only. An ordinary unit contributes no vertices now, exactly as a
  hires one already did not, so `npd` belongs in that test. The comment beside it had *already*
  explained why `nhi` was added, which is the kind of note that pays for itself.
- Decision B's log line announced "units are drawn by the engine" during the one-frame startup
  transient before the pass arms — which reads as a broken driver. It now fires only once the pass
  has **tried and failed**, which is a different state from "has not run yet".

**MEASURED 2026-09-09, before against after, at the same sim tick.**

| scene | result |
|---|---|
| `one-unit` (relaunch noise floor measured **0** first) | **0 differing px** |
| four static structures, the slant range | **0 differing px**; `posed=4/588tri slant=4/580tri` on both |
| `sfx-smoke`, the wire range | counters identical (`posed=7/1094tri slant=1/76tri wire=2/822ln`); pixels not comparable — the fixture's own smoke floor is 35 894 px against a 35 760 px diff |
| `pose-inventory` ground stop, the CPU emitters against step 8 | **33 px**, every unit drawn |
| `200v200`, 249 units | no degradations, no crash |
| the arena degradation, forced with a 48-slot arena | `rest=6900`, the **same unit and triangle counts**, every unit drawn at rest, nothing dropped |

**A cross-build A/B needs a zero noise floor, and most fixtures do not have one.** Swapping the DLL
means relaunching, and a relaunch re-runs the sim, so an animating piece is at a different angle:
`shadow-struct` diffs **9616 px against itself** and `shadow-lab` 10 466. What works is pausing at a
fixed sim tick, diffing the world viewport only, and choosing a fixture with nothing animating. A
battle cannot be paired at all — two loads of `200v200` diverge to different survivors, which is why
`scenarios/crowd-static.json` exists.

**AND THE VISIBLE WIN, which was not what this step set out to produce.** §4 has said since step 4
that `MAXNV` / `s_vtrunc` stop applying to units and called it "a behaviour change worth stating".
`crowd-static` states it: 256 units of 16 types, one owner, no orders. The CPU emitters log
`49152 verts VERTEX-BUDGET-HIT` and **the bottom rows of the block are health bars with no models** —
the shared stream ran out mid-gather and every unit after it got an empty range. The posed path
draws all 256 (`posed=240/32288tri slant=96/13120tri`, plus 16 hires ARMPWs; 96 slant is the six
structure types x 16), because per-type GL buffers have no shared budget to exhaust. It wanted
~136k vertices where the stream holds 49 152.

**A diagnosis this cost, worth not repeating: `posed=` reading lower than the unit count is usually
the HIRES pass.** A gamedir with `hires/armpw.glb` in it draws every Peewee through the
replacement-mesh renderer, which counts in `unit(s)` and not in `posed=`. Check `ls <gamedir>/hires/`
before suspecting a miss; `q=` is the field that would actually say one had happened.

**What step 8 does not close.** The residual §2 names is untouched and is now the whole renderer's:
`posed_pose` reads the pose fields on the render thread with no interlock, so a unit can be drawn
with its pieces mixed across one tick. Gate C looked for it and found nothing visible; it is not
proved absent. The **anchor** is the other half and has never been checked — the unit's 16.16
position is three dwords read without an interlock.

## 5. What cannot be byte-exact, and the gates that follow

The engine's arithmetic is fixed point with rounding at every step. `0x4B7173` returns the pair
**untouched on a zero angle word**, otherwise computes `p0' = p0·cos − p1·sin`,
`p1' = p1·cos + p0·sin` in x87 and stores back with a bare **`fistp` — round to nearest, into
16.16 integers**. `0x45B150` applies that per piece, in place, per level of the tree. `tacob`
reproduces it with Python doubles and `round()` and gets worst **0** on the kbot, the building and
the ship.

Our reconstruction composes float matrices and rounds **once**, which is where the 2e-5
model-unit residual comes from: it lands on a neighbouring 16.16 grid point, one or two LSB out.
**A float32 vertex shader cannot close that** — reproducing `fistp`-per-level needs the products
in double. So the roadmap's "0 differing pixels across the screen inventory" is not attainable as
written. *[SHARPENED 2026-09-09 by step 6: this is a statement about the residual against the
ENGINE, and only that. The residual against the RECONSTRUCTION is closable and is closed — the
posed vertex is rounded onto the engine's own 16.16 grid before anything reads it, which is what
`recon_prim` does, so the two agree exactly. Measured: 0 differing pixels on eleven of twelve
scenes. What is left in a frame is the reconstruction's residual, which the CPU path has too.]* It bites in two very different places:

- **bodies** — 2 LSB is 3e-5 px; it flips a coverage sample only when an edge lands within 3e-5
  of it. Order one pixel per frame across a 1080p frame of units.
- **`emit_slant`** — the snap is an arithmetic **floor**, so 2 LSB flips a whole screen unit
  whenever a coordinate sits within 2/65536 of an integer, and that moves a shadow edge a full
  pixel. This is exactly where G14j won byte-exact structure-shadow parity.

**The gates, split so a failure names itself:**

| gate | what it compares | units | how |
|---|---|---|---|
| **A** | the reconstruction vs the engine's buffer | model units | `posewatch` `err=` over a screen inventory — the existing oracle, once Gate 0 has fixed it. **PASSED 2026-09-08, §0b** |
| **B** | the CPU reconstruction vs the GPU port | pixels | a **paused** scene, `tagpu_poserecon.on` rendering the same pose through the old path; the diff isolates the port alone. **PASSED 2026-09-09**, §4 step 6: 0 differing pixels on eleven of twelve scenes and 1 on the twelfth |
| **C** | the flicker regression | pixels | the 62 s walk protocol. **PASSED 2026-09-09**, §4 step 7: `> 1000` **0** on all four runs and `guard=` **0** for both gate runs, against a control that refused 22 reads and an oracle that caught the window 4 times in the same 62 s. The `> 500` half of the bar reads 1/0 and is recorded as non-discriminating — this fixture's own walk reaches 520 px on the path that ships |
| **D** | structure-shadow parity | pixels | the G14j fixtures, at a **stated tolerance** rather than "byte-exact". **PASSED 2026-09-09**, §4 step 6: byte-identical to the CPU slant for the same pose on all five, and 43 px of 786 432 against the engine's own vertices — a bound on the RECONSTRUCTION, reproduced with the posed pass off |

Bar for B: single-digit pixels, every one a single-pixel edge flip, characterised and written
down. A shade quantisation flip would show as a whole face one SHD row off, not an edge — if B
shows that, decision 8 is the thing to revisit.

Gate B must run on a **paused** scene: on a moving unit the engine's buffer lags the fields by a
tick, so the two paths are drawing different moments and the diff means nothing.

## 6. Measurements taken while planning

`[MEASURED 2026-09-08]` over all 608 stock `objects3d/*.3do`, read through `tools/ta3do`'s
archive reader (nothing extracted, nothing written):

| | |
|---|---|
| models | 608 |
| most pieces in one model | **36** — `armscorp`, `corscorp` |
| models over 48 pieces / over 64 | **0** / 0 |
| most vertices / faces in one model | 574 / 304 (`corgant`) |

The point of the number is not that 48 would have been safe. It is that the largest thing stock
content asks for is **36**, an order of magnitude under what a UBO holds — so the bound is
arbitrary and belongs nowhere in the design (decision 7). It also sizes the buffers: a 36-piece
model at 3 `vec4` is 432 uniform components, and the biggest geometry bake in the game is
`corgant`'s 304 faces.

## 7. Order of work

1. **Gate 0** — the pitch/roll measurement. Nothing else starts until it answers.
2. The oracle fix it implies (fixtures carry all three body words; `pose_check` passes them),
   and the note corrections.
3. `tagpu_reclaim_level_gen()`, adopted by `s_aabb`, `s_sbox`, `s_pmap` — **built 2026-09-08.**
   Verified on a real teardown: `reclaim: level teardown (gen 1)` followed by `native: level 0 ->
   1, dropping the template caches: aabb=1 selbox=1 pmap=0`. **The second half could not be tested
   AT THE TIME**, because the game did not survive a level teardown while `tagpu_reclaim` was armed
   — a pre-existing freeze found doing exactly this, [thread-safe destruction](thread-safe-destruction.html)
   §6b. **That freeze is fixed since 2026-09-09** (the model-template frees are deferred too, and two
   full game → shell → game cycles were measured working), so "the caches repopulate correctly on the
   next level" is still asserted from the code rather than measured — but it is now **owed a run**,
   not blocked from one.
3b. **Gate A** — the reconstruction over a screen inventory rather than eight fixtures.
   **Run 2026-09-08 and PASSED**, §0b: `norecon` 0 across 82 types, 27142 watch lines all
   `dirty=1/1` and none `dirty=0/0`, and the 36-piece and 304-face extremes at errmax 0.00.
4. The per-type bake and its cache; the material stream; the bake-time anomaly log.
5. **BUILT 2026-09-09** — `tagpu_posedraw.c` behind `tagpu_posedraw.on`; §4's step-5 section
   carries the numbers. The posed program and its shadow-depth twin; bodies only, behind a lever, both paths present
   — the CPU emitters lived **only** as Gate B's oracle from here to step 8, which deleted them.
6. **BUILT AND RUN 2026-09-09** — slant and wire through the posed program, then Gate B and
   Gate D; §4's step-6 section carries the table. Both **PASSED**. The step that mattered was
   snapping the posed vertex onto the engine's 16.16 grid, which is the representation every CPU
   emitter reads back, and which step 5's shader had not done.
7. **RUN 2026-09-09 — PASSED**; §4's step-7 section carries the protocol, the four-run table and
   the two caveats. `scenarios/walk-gatec.json` and `tools/gatec.sh` were the fixture and the
   driver (the driver armed the control's CPU emitters and summed the guard's `guard=` and
   `rest=` lines, which step 8 deleted, so it is gone from the tree; the fixture and the detector,
   `tools/gatec_detect.py`, remain), which did not exist before: the G13 legs were driven by hand and their geometry was
   never recorded, which is why the `> 500` band could not be reproduced as calibrated. The
   **200-unit frame time** was taken in the same session, because step 8 deletes its "before"
   half — **1.70×**, and the CPU side truncating while it lost.
8. **BUILT 2026-09-09 — the last commit.** The CPU emitters, the guard, the rest-equality
   detector, the reconstruction, `posewatch` and every lever that only they answered to are gone;
   §4's step-8 section carries the ledger as built, the two bugs the verification caught and the
   before/after table. Decisions A and B were settled in the note first, as §3 requires.
