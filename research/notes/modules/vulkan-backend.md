# The Vulkan backend

The lane, the shader pipeline, float depth, lines, hardware portability, vsync, presentation lifetime and the mip chains' reducer.

*A module note: it states the module as it is now. A landing that changes the module edits its section here in place; what the landing measured and what its review found go to the commit, its `landing-review:` note and the gate's plan note. Section numbers are those of the retired [GPU status](../gpu-status.md) page, which indexes them.*

Addresses are VAs for our pristine build (ImageBase `0x400000`, md5 `8e74a1dffa1f5988624c52048f5b20cd`). `main` = `*(void**)0x511DE8`, the `TAdynmemStruct`.

### 2.24 The Vulkan lane (`tagpu_vk.c`, **off unless armed**, `tagpu_vk.on`) — Phase G, G19a + G19b

*(This was numbered 2.20 until 2026-09-15, which §2.20 — landing 4b's fog grids — already was; §2.21c's "the static fixture of §2.20" means that one.)*

**It touches no engine address, and it must never need to.** `tagpu_vk.c` is not on
`thread-split.allow` and every value it uses arrives as an argument from `ogl_render` — which is
Phase G standing constraint 1 ([roadmap](../roadmap.html)) and the line that decides whether the
renderer can ever be lifted into another process. So it has no row in the hook map above.

**Where it sits in the frame.** One call, in `ogl_render` immediately before the GL swap:

```c
if (!tagpu_vk_frame(g_ddraw.hwnd, g_ddraw.render.width, g_ddraw.render.height, g_config.vsync))
    SwapBuffers(g_ogl.hdc);
```

It returns 1 only when Vulkan presented the frame itself, and the GL swap is then skipped — two
backends must not both present in one frame. With `tagpu_vk.on` absent it returns 0 on a cached
lever read (250 ms, as elsewhere in the fork) before touching anything.

**Route D: Vulkan has its own window** — and the other two routes are not fallbacks, they are
broken on system wine. The measurement, the route table and the reason the API's "yes" could not
be trusted are in [roadmap](../roadmap.html) Phase G, *Coexistence*. What the module does with it:
an owned top-level popup over the game window's client rect, `WS_EX_NOACTIVATE |
WS_EX_TOOLWINDOW` so it never takes focus or enters the taskbar, `HTTRANSPARENT` so a click falls
through to the game window, created / moved / destroyed **on the window thread** (posted
`WM_TAGPU_VK`, and `WM_WINDOWPOSCHANGED` on the owner is what keeps it in place — event-driven,
so the render thread polls no geometry). The observer in `wndproc.c` claims no message.

**The five-state machine is the whole of the thread safety**, and it is an ordering rather than a
lock:

| state | who may touch the Vulkan objects |
|---|---|
| `ST_OFF` | nobody; nothing exists |
| `ST_STARTING` | the worker that took the lane, alone (a bring-up, or the enumeration) |
| `ST_READY` | the render thread, alone |
| `ST_FAILED` | nobody; the objects are already gone |
| `ST_ZOMBIE` | **the abandoned worker, alone** — it is still the sole owner of everything it built, which is what lets it put its own objects back and hand the lane on |

(That last row said "nobody" until the second review pass, and believing it is
what put a `DestroyWindow` in `tagpu_vk_render_stop`'s tail underneath a
zombie worker's live surface.)

`OFF → STARTING` is an `InterlockedCompareExchange` taken *before* a worker is created, so two
frames cannot start two workers **and the enumeration worker takes the same grant** — that last
clause is the landing review's, and without it the two workers overlapped and shared `s_mod`,
`s_gipa` and the whole instance-level dispatch table, which belongs to an instance. `STARTING →
READY` is a **compare-exchange** the worker does after every field is written (also the review's:
an unconditional store could stamp `READY` over an `ST_ZOMBIE` set behind its back). `READY → OFF`
is the render thread's alone. So no two threads touch `s_vk` — **and, since the enumeration is
inside the same grant, no two touch the dispatch table either.**

**The bring-up is on a worker thread and that is not a preference.** `vkCreateInstance` loads the
ICD, so it *is* a `LoadLibrary`, and [field notes](../field-notes.html)'s rule — load from your own
thread, never from `DllMain` or mid-present, through `real_LoadLibraryA` — was paid for once
already by the companion-DLL design.

**`ST_ZOMBIE` is a worker winding down, and NOTHING WAITS FOR IT.** An earlier shape had
`tagpu_vk_render_stop` wait five seconds for a worker still in `ST_STARTING`, then abandon and
leak its objects. The review killed both halves. The game thread waits `INFINITE` on the render
thread across a mode change (`dd.c`) and the render thread was waiting on the worker, so a mode
change that caught a bring-up in flight stalled the **lockstep world** for as long as the
bring-up had left — 371–451 ms, routinely — and because the window thread *is* the game thread
here, a winevulkan call that reached the window with an inter-thread send would have closed the
cycle game → render → worker → window with only that timeout to break it. Load-bearing, which the
note claimed it was not.

Now `render_stop` marks the lane `ST_ZOMBIE` and returns at once. `ST_ZOMBIE` means *a worker is
finishing and nobody else may touch anything* — so the worker, which is still the sole owner of
everything it built, puts its own objects back, destroys its own window and hands the lane to
`ST_OFF`. Nothing waits, nothing leaks, and the lane can be brought up again afterwards instead
of staying down for the session.

**The window belongs to the lane while it is up or coming up, and to nobody otherwise.** That is
one function, `vkw_release_unless_worker`, and it exempts exactly `ST_STARTING` and `ST_ZOMBIE`
— the two states in which a worker may hold a surface on the window and takes it down itself.
The rule was spelled out at four call sites with three different guards until the second review
pass, and two of them were wrong: `render_stop` destroyed the window under a zombie worker's
surface, and an armed lane whose bring-up **failed** kept a shown, never-painted popup over the
client area for the rest of the session.

**The residual at `WM_DESTROY` is wider than it was, and this is the statement of it.** While
`render_stop` waited for its worker, stopping the render thread implied the worker was done, so
the handler was a backstop that found nothing up. It no longer implies that: an ordinary
shutdown or mode change can run `DestroyWindow` on the game thread while an abandoned worker is
still putting a surface on the window — and Windows destroys an owned popup with its owner
whatever we do. Acquire then returns `VK_ERROR_SURFACE_LOST_KHR`, which the lane now treats as
fatal, so the outcome is a lane that comes down rather than one that spins. The orders that
would close it are a cross-thread block (the deadlock this module is arranged to avoid) or a
window outliving its owner (which Windows does not allow), so it is named rather than fixed.

**What the lane costs, measured in game** (640×480, 1024×768 and 1920×1080, shell → game →
shell): the Vulkan window tracks the client rect **exactly** (bbox identical to `xwininfo`'s, 2
073 600 of 1920×1080 px magenta), bring-up is **371–451 ms** on the worker, peak committed grows
**+5.3 to +6.5 MB**, and the **largest free VA block does not move at all** (247.4 MB before and
after) — which is the number that matters in a 32-bit process, because TA's allocator fails by
failing rather than by saying anything.

**The levers.**

| file | what |
|---|---|
| `tagpu_vk.on` | arms the lane. Optional token `color=r,g,b` moves the clear colour off the default black (`color=255,0,255` is the bring-up magenta, the "is the lane on screen?" sentinel) |
| `tagpu_vk.off` | turns the WHOLE module off, the GPU enumeration included — the control for an A/B against a pre-G19 DLL, and it beats `.on` |
| `tagpu_vk.gpus` | written by the enumeration worker: one line per device, `<flag> <name>`, where the flag is 1 for `DISCRETE_GPU` and 0 otherwise. The menu reads it at the NEXT attach |
| `impure.cfg` `gpu=` | the player's choice, by NAME so adding or removing a card cannot silently re-point it. The settings store's key ([renderers](../renderers.html) §2.10b); `tagpu_vk.cfg` held it until 2026-09-23 and a first run renames an old one to `.migrated` |

**G19b's row is in §2.12's front-end table.** Two bounds are worth repeating because both were
found by building it. A device name is canonicalised and truncated on the way in — it comes from
the driver and lands inside a generated `.GUI` where a pipe and a semicolon are syntax. And the
list is capped at **eight** devices, which is **ours and not the engine's**: it said four, on
[GUI gadgets](../gui-gadgets.html) 10.2's claim that a stage button cannot carry more stages than
`commongui.stagebuttnN` has art for, and this landing's review disproved both. `0x4A8003` clamps
the art index before the name is built, so a row past four stages draws the four-bar plate and
works — and the shipped `UI scale` row has carried six since G18f. Past the fourth device the
plate's bar count saturates while the caption stays right, which is the half that says which
card. The caption is clipped to the **120×20 plate** whatever width the gadget
carries ([GUI gadgets](../gui-gadgets.html) 10.2), which is why `build_gpu_text` drops the longest
leading run of whole words every listed device shares rather than trying to widen the row.

### 2.25 The shader pipeline (`tools/spirv-gen.py`, `tools/spirv-check.sh`, `tagpu/ddraw/inc/spirv/`) — Phase G, G19c

**The GLSL does not move, and that is the design rather than an economy.** The fork's shaders live
as C string literals inside the pass that owns them, next to the comment that explains the maths.
A Vulkan lane carrying its own edition of them would be a second copy of twenty-one programs that
nothing forces to agree, and Phase G's whole method is that the GL lane is the ORACLE for the
Vulkan one — two shaders that disagree cannot be each other's oracle. So `tools/spirv-gen.py`
reads them back out, transforms them and compiles them:

```
the C string --(cc -E)--> GL 3.3 GLSL --(transform)--> Vulkan GLSL --(glslang)--> SPIR-V
                                                                   --> uint32_t[] C header
```

**Through the C PREPROCESSOR, not a regex.** `tagpu_terr.c`'s vertex shader splices
`TAGPU_EDGE_NUDGE` into the middle of a line, so the extraction has to expand macros exactly as
the compiler does. `$(CC) -E` is what does it — and its `# <line> "<file>"` markers have to be
skipped, because the quoted FILE NAME in one of them is otherwise spliced into the middle of a
shader, which compiles and then draws something wrong.

**A variant is one shader with one define**, inserted after its version line (`VARIANTS`): the
C source keeps one text, which `tools/tascene` copies the same way for the wiki mockup
(`SHADER_SET`, a `(symbol, define)` pair). `tagpu_native::WFS` is `tagpu_native::FS` with
`TAGPU_HEIGHT_DEPTH`, for the nanoframe wire's three stencil draws: it writes `gl_FragDepth`,
which the body's fragment stage must not pay for, since a stage that writes its depth loses
the early depth test.

**The invariant, checked on every run rather than argued.** Strip the global-scope `in` / `out` /
`uniform` declarations out of a shader and out of its translation, and the two must be
**byte-identical** — every function, every constant, every line of every body. That residual is
**75 % of the source text** (27 687 of 36 744 bytes over the thirty-four). The transform may touch
declarations and the two built-in renames below, and the build fails if it ever touches anything
else. Verified not to be vacuous: a one-character edit inside a body is caught.

**The transform, in full.**

| | |
|---|---|
| `#version 330 core` → `#version 450` | |
| non-opaque uniforms → one **unnamed** `std140` block | unnamed, so every reference in the body still reads `uGame` and no body line changes. The block's std140 offsets are computed and written into the generated header beside the code, because the C side has to fill that buffer and the offsets are the contract |
| samplers and named blocks → a `binding` | |
| **bindings are allocated BY STAGE, not per program** | vertex: 0 = the globals block, 1.. named blocks, 8.. samplers; fragment: 32, 33.., 40.. . `QVS` is the vertex stage of six programs, so a per-program allocation would need the same source compiled six times and two programs could then disagree about what binding 3 is. The gap means a vertex and a fragment stage can never collide whatever either declares |
| varyings → explicit locations, **decided by the vertex stage** | each vertex `out` takes locations in declaration order; a fragment `in` of the same name takes the number ITS vertex stage gave it, so a fragment stage that declares a subset, or in another order, still matches. A fragment input with no matching vertex output is an error here rather than a link failure in a driver |
| fragment outputs → locations in declaration order | which is the order `glDrawBuffers` addresses them in under GL |
| `gl_VertexID` / `gl_InstanceID` → `gl_VertexIndex` / `gl_InstanceIndex` | the same value wherever a shader reads it: `firstVertex` is 0 in every draw whose shader reads `gl_VertexID` (`tools/spirv-gen.py` item 7; checked for the marker and effects line draws, whose `LVS` reads it), and `firstInstance` is 0 in the one draw whose shader reads `gl_InstanceID`, the terrain's (`tagpu_vk_terr.c`, the cell's index). The line draws (`tagpu_vk_mark.c`, `tagpu_vk_fx.c`) pass a nonzero `firstInstance`, which only moves the fetch of their per-instance attributes; a shader of theirs that read `gl_InstanceID` would be offset by it under Vulkan |

**What it deliberately does NOT do**, because each is pipeline state and a source edit would make
the shader disagree with its own GL oracle: the **Y flip** (a negative viewport height — G19d),
the **depth range** (GL maps clip z [−1, 1] to [0, 1], Vulkan takes [0, 1] directly, and every
shader here already writes a z in [0, 1], so under GL the near half of that range is thrown away
and under Vulkan it is not — a pass that depth-tests must account for it), and **`gl_FragCoord`'s
origin** (lower left under GL, upper left under Vulkan; a flipped viewport puts it back).

**The count: 34 shader sources in 21 programs, not 37.** The roadmap's 37 was a `grep -c '#version
330 core'`, and three of those hits are not shaders — a comment in `tagpu_terr.c`, a comment in
`tagpu_restore_glsl.h`, and the `_snprintf` in `tagpu_restoreglsl.c` that builds a runtime prefix.
Twenty-one programs over thirty-four sources because six of them share `QVS` and two share
`tagpu_native`'s fragment stage. **39 649 SPIR-V words** in eleven headers, 546 KB of text.

**The one cross-module pairing is a real check.** `tagpu_posedraw`'s vertex stage is linked with
`tagpu_native`'s fragment stage (`tagpu_native_unit_fs()`), so that fragment shader's varying
locations are computed from two different vertex stages and the generator fails if they disagree.
They agree.

**Where the translation runs: NOT in the build.** The roadmap's gate asked for build-time
translation and named this as the fallback; it is the better answer rather than a retreat. The
build has four entry points — `tagpu/ddraw/Makefile`, the CI job that runs it, `build.cmd` and the
MSVC project — and only the first two are ours. A GLSL compiler in the build breaks the other two
outright and puts a 30 MB toolchain between a contributor and a DLL, to translate text that
changes when a shader changes, which is to say almost never. So the SPIR-V is generated on a desk
and committed as text (`uint32_t[]` C headers, so `.publish-allow` has nothing to refuse).

**What stops committed generated code from rotting**, which is the only real objection to it.
Every header carries, per shader, **three** hashes: the SHA-256 of the Vulkan GLSL it was compiled
from, the SHA-256 of the **words themselves**, and the hash of the tool's own transform.
`tools/spirv-check.sh` — a prerequisite of `ddraw.dll` in the Makefile, in the same place and for
the same reason as `thread-split-check.sh` — re-runs the extraction and the transform (the C
preprocessor and python3, **never glslang**), compares all three, and then syntax-compiles each
header standalone because most of these arrays are not `#include`d anywhere yet. **2.0 s**, and
both halves are verified: one character changed in a shader fails the build naming that shader,
and so does one word changed inside a committed array.

**The words hash is the landing review's.** The gate covered only the GLSL, so a hand-edited,
truncated or badly-merged array passed `--check`, passed `-fsyntax-only`, and would have shipped.
What is still *not* asserted — and cannot be without the compiler — is that these words are what
glslang would emit today from that GLSL; the compiler is pinned by version and by hash instead.
**python3 is a build dependency of the Makefile** because of this check, and the CI job names it
explicitly rather than relying on the runner image having it.

**Four bounds the generator did not state and now does**, all from the review, none reachable by
today's shaders and not one of which would have announced itself:

| | |
|---|---|
| a census of the `"#version` literals in each preprocessed source against the shaders extracted from it | a shader written in a shape the extractor cannot read is an ERROR, not a silent omission — and it would have escaped the "a shader no program uses" guard as well |
| a refusal past **seven** named uniform blocks in one stage | the eighth would run into that stage's sampler bindings, and two descriptors at one binding is a validation error nobody here runs a layer to see |
| a fragment input must agree with its vertex output in **type, array size and interpolation qualifier**, not only in name | otherwise it is a pipeline-creation failure on a device rather than an error here |
| the brace depth kept honest on the rewriting path | a line carrying both a declaration and a brace would have made the rest of the shader look like global scope |

**glslang is pinned by version AND by hash** in `tools/glslang-vendor.json` (16.6.0), fetched by
`tools/glslang-fetch.sh` into gitignored `tools/glslang/` — a dev-loop tool, the same shape as
`tools/ghidra/` and `tools/vendor/`.

**The compute shaders are not among the thirty-four and are not translated.** Two headers hold
them as macros written in Vulkan GLSL, one row each in `COMPUTE_HDRS` (its name under `src/`, its
macro prefix and the shaders it must hold): `tagpu_restore_comp.h` (`TAGPU_RESTORE_`: FILL, CONV,
OUT, MIP — the restorer's, [modules/restorer](restorer.html) §2.102) and `tagpu_chain_comp.h`
(`TAGPU_CHAIN_`: REDUCE — the mip chains' reducer, below). No C file includes either; the generator
is their only reader. A shader is assembled as `#version 450`, the variant's `#define` lines, the
header's `<PREFIX>COMMON_CS` and its own macro, and glslang does the preprocessing. Its Vulkan text
is its source, so the residual check has nothing to compare; the three hashes and `spirv-check.sh`
cover it as they cover the rest. The restorer's CONV is compiled once per layer shape, the shapes
read out of the shipped weight files (`restore_shapes`), so a model with a shape no variant covers
fails the build until the headers are regenerated; the reducer has no variants. Each header emits
one more `inc/spirv/*.spv.h` beside the eleven above.

### 2.91 Float depth, the world and the sun-shadow map (`tagpu_vk.c`, `tagpu_vk_shadow.c`, `tagpu_posedraw.c`, `tagpu_shadow_glsl.h`) — G21a

The plan is [hardware portability](../hardware-portability.html) §3 G21a. This section replaces the
24-bit rule of §2.29 ("the format is 24-bit fixed point or there is none"), the X8_D24 fallback and
`zclipok` of §2.83, and the depth clip control of §2.32.

**The world's depth format** (`vk_depth_format`) is `D32_SFLOAT_S8_UINT`, else
`D24_UNORM_S8_UINT`. The Vulkan specification makes every conformant device offer one of the two
as a depth-stencil attachment, so the world passes arm on every GPU; `UNDEFINED` is left for a
device that offers neither, and the passes that test depth then refuse as before. Both carry a
stencil plane, so `stencilok` is 1 wherever there is a format and the units' Classic hard shadow
(§2.83) never loses its mask to the fallback. The seam logs the one it chose, once per device:
`vk: depth format: D32_SFLOAT_S8_UINT (130)` on the reference setup (`D24_UNORM_S8_UINT (129)` on
main). The world target, the seam's own attachment and the passes' `up` lines follow it unchanged.

**Why float draws the same picture** [SOURCE: `tagpu_vk.c` above `vk_depth_format`; checked
numerically]. Every world pass writes a clip z in [0, 1] and the viewport maps it onto [0.5, 1]
(§2.28). A float32 `f` in (0.5, 1] is `j·2⁻²⁴` for an integer `j` in (2²³, 2²⁴], and D24's
conversion takes `f·(2²⁴ − 1) = j − f`, which lies in [`j − 1`, `j − ½`): its two neighbouring
integers are `j − 1` and `j`. Rounding to nearest or toward zero returns `j − 1` for every such
float (checked over all 2²³ of them): one D24 value per float, in the same order. So on such a
device a depth test between two float32 fragment depths gives the same answer on either
attachment: equal keys tie on both and keys a float apart are apart on both. Vulkan's
float-to-normalized conversion lets a device return either neighbour. Whichever it returns, a
larger float never gets a smaller D24 value, so no test reverses; the most such a device could do
is tie two adjacent floats, and the reference setup ties none it draws [INFERRED from the 0 px
below].

**The range is (0.5, 1], not [0.5, 1]**: rounded to nearest, 0.5 and the float above it
(`0.5 + 2⁻²⁴`) convert to the same value, 2²³. No tested depth comes near 0.5. The highest key a
depth-tested draw carries is `airKey + 5` (`encLayer[9]`) and `depthScale` is `airKey + 8`
(`tagpu_native.c`), so every tested clip z is at least `3/depthScale` and every stored depth at
least `0.5 + 1.5/depthScale`: some 28 000 float steps above 0.5 at the 0.25× scale of about 890.
The marker draws that write clip z 0 have the depth test off (the selection rects, which test,
carry the unit pass's keys). The plan expected changes where two keys lie within one
24-bit step, and named the neighbouring flat features of one row (§2.90) as the known class. That
class does not change: the flats that tie in D24 tie as floats, and the flats a step apart are a
step apart in both. **The format changes a pixel only on a rasteriser that computes a D24
target's depth other than as a float32** [INFERRED]; that the reference setup's does not is
[INFERRED from the 0 px below].

**The sun-shadow map** (`tagpu_vk_shadow_format`) prefers `D32_SFLOAT`, then
`X8_D24_UNORM_PACK32`, then `D24_UNORM_S8_UINT`, taking a candidate with the depth-attachment,
sampled and LINEAR-filter bits before one without LINEAR. The consumers' compare samplers and the
unit pass's 1×1 stand-in follow it (§2.32). On the reference setup it is `D32_SFLOAT` with LINEAR:
the unit pass logs `compare sampler LINEAR`. The texel is 4 bytes either way, so the map's size is
unchanged (16 MB a slot at `shadowres=2048`).

**Its projection.** The light matrix fills [−1, 1] in z, and Vulkan clips to [0, w]. Both caster
vertex stages — the heightfield's `VS_H` (`tagpu_shadow_glsl.h`) and the unit pass's
`uDepthPass == 1` path (`tagpu_posedraw.c` `VS`) — now end with
`gl_Position.z = (gl_Position.z + gl_Position.w) * 0.5`. The clip test `0 ≤ z′ ≤ w` is then the
matrix's own `−w ≤ z ≤ w`, and the stored depth is `(z/w + 1)/2`. That is the value
`negativeOneToOne` with `minDepth 0 / maxDepth 1` stored before, and the value `taShadowAt` compares
against (`p.z * 0.5 + 0.5`). So `VK_EXT_depth_clip_control` is no longer asked for: the extension
rung, its retry and its log line are gone from device creation, `TAGPU_VKPASS::zclipok` is gone,
and neither caster pipeline chains `VkPipelineViewportDepthClipControlCreateInfoEXT`. The
other rungs of the extension ladder are untouched.

**The depth bias, re-checked against float** [SOURCE]. Neither caster pipeline has a rasteriser
bias: `depthBiasEnable` is false in both, so a float attachment's exponent-scaled constant bias
does not arise. The bias is the receiver's, in `taShadowAt`: the normal offset
`W + n·uShScale.x·1.5` in world units, and `z − (1 + 2(1 − n·l))·uShScale.x / uShScale.y`, one to
three texels' worth of depth, in the stored [0, 1] units. The remap stores the same value in the
same units as before, and its depth slope is the one `negativeOneToOne` gave, half the matrix's
clip-z slope, so none of those constants moves (old → new: unchanged). What the format could
change is the step under the bias. D32_SFLOAT's step is 2⁻²⁴ in [0.5, 1) and finer below;
X8_D24's is 2⁻²⁴ everywhere. So float is never coarser, and the bias is far above either.
**None of this runs.** Nothing publishes `TAGPU_SHADOWHAND` and `TAGPU_PDHAND.depthOn` has no
producer (§2.83), so neither caster pipeline is built in this build. The remap is checked in the
translated GLSL (`tools/spirv-gen.py --dump`) and by the arithmetic above, not in a picture. The
map's format is exercised: every launch asks for it, for the consumers' samplers and the stand-in.

**MEASURED 2026-09-25 — the A/B against main.** The reference setup's discrete GPU on a private
Xvfb display, 1024 × 768, `ss=2` (world captures 2048 × 1536, 3 145 728 px), `tagpu_defaults.off`.
Main at `c225c3c` against the branch, both clean builds (`.text` 0xDE3E4 and 0xDE124). The forest
runs used two instances in parallel, one taking main then the branch and the other the branch then
main, so each build ran on both; every other fixture took main, branch, main, branch on one
instance. Every capture was taken twice a few seconds apart
(the static check). Classic, then Classic++ armed live in the same launch (the restorer's lines
quiet first), at 1× and 0.877× (`tagpu_zoom.txt`).

**Each world pass alone** (`.ab`: the pass under test drawing, every other pass `.on=off`, against
the black clear). Changed pixels, main against the branch, of 3 145 728:

| fixture | pass | Classic 1× | Classic 0.877× | Classic++ 1× | Classic++ 0.877× | drawn px (Classic 1×) |
|---|---|---|---|---|---|---|
| `feat-forest` | terrain | 0 | 0 | 0 | 0 | 2 522 876 |
| `feat-forest` | features | 0 | 0 | 0 | 0 | 529 096 |
| `feat-forest` | units | 0 | 0 | 0 | 0 | 36 247 |
| `marker-mix` | markers | 0 | 0 | 0 | 0 | 1 080 |

Each 0 holds for all four pairings (run 1 against run 1, run 2 against run 2, and both crossed);
the static check is 0 everywhere and each build's own run-to-run floor is 0. The forest view is
the flat-tie class's own ground: the feature heartbeat counts 118 anchors in the rect, 31 of them
flat. The markers' fixture drew health bars only (the selection's boxes did not show in it).

Two fixtures could not be paused on one frame twice, and read as noise, not as a result:
`fx-rockets` (a live fight, paused once a projectile exists) differs 1 379–13 108 px between the
builds against a floor of 4 167–12 588 within each build, and the units of `shadow-lab` 17 109–
30 866 against 12 609–28 333. An effects-only capture could not show the format in any case: the
effects pass tests depth and writes none, and alone against the clear every fragment passes on
either attachment. Where effects meet the world's depth, the argument above is the whole case.

**The whole frame, presented** (`import -window`, 1024 × 768 = 786 432 px), with terrain,
features, units and the shipped `shadows=hard` — the units' Classic silhouette through the
stencil, the structures' slant: `selbox-facings` at two stops (tanks on grass, whose silhouettes
fall on the grass; a solar collector on water) and `static-terrain` at a light laser tower on
land. 0 px at every stop, both presets, both zooms, for all four pairings; static 0, floor 0.

**The classes.** None: with every repeatable count at 0, there is no change to classify against
the engine's frame, closer or further.

**Frame time and memory** (MEASURED 2026-09-25, the same GPU): 1920 × 1080, `ss=2`, the play arm
set on `feat-forest`, paused, `maxfps` uncapped; `ftime.on`, four reports of 256 frames a preset,
two launches a build taken main, branch, main, branch. Other sessions' game instances shared the
GPU throughout, so each report moves by more than the builds differ:

| preset | main p50 | branch p50 | main p99 | branch p99 |
|---|---|---|---|---|
| Classic | 1.82 ms (0.73–1.91) | 1.77 ms (1.54–1.99) | 4.57 ms (3.50–7.44) | 4.60 ms (3.92–6.00) |
| Classic++ | 2.06 ms (0.41–2.19) | 2.02 ms (1.67–2.29) | 5.15 ms (4.00–6.10) | 4.88 ms (3.77–10.38) |

The median of eight reports, the range in brackets. No change in frame time is measurable.

**The float format costs memory.** The process holds 599 MiB of video memory on the branch
against 478 MiB on main, in every one of the eight readings (`nvidia-smi`, per process): 121 MiB
more at 1920 × 1080. The world target at `ss=2` is 3840 × 2160 in three frame slots, 24.9 M
pixels, plus the seam's attachment at the swapchain's size; 121 MiB over those is about four
more bytes a pixel, so the driver lays `D32_SFLOAT_S8_UINT` out at eight bytes a pixel where
`D24_UNORM_S8_UINT` takes four [INFERRED from the total]. It scales with the target: a 3840 ×
2160 game at `ss=2` holds about 127 MiB more for its world target, which is one depth image for
every frame slot (it was one a slot when this was measured, three times that). Since the two
formats draw the same picture (above), what float buys is the one format on every GPU, and the
price is this memory where D24 exists.

**Not covered.** The sun-shadow map's picture (no producer, above). A device that offers only
`D24_UNORM_S8_UINT`, where nothing changes from main. Any rasteriser but the reference setup's
under the float format; G21d takes the Windows card. The validation layer, still.

**Risky spots for a review.** `vk_depth_format`'s order and the log line; the device-creation
ladder with the depth-clip rung gone (`dexts[3]` and its bound, the pNext chain now carrying only
the line struct); `tagpu_vk_shadow_format`'s two-pass choice and what `*linearOk` means after it;
the remap in both caster vertex stages and the regenerated `tagpu_posedraw.spv.h` and
`tagpu_shadow.spv.h` (the body program shares `VS`, so its words moved too; its A/B above is the
check that its picture did not); `stencilok` now 1 wherever `dfmt` is set.

### 2.93 Every line is DrawLine's walk on the world target — G21b (`tagpu_line.h`, `tagpu_glsl.h`, the marker, effects and unit passes)

**What it is.** Every line the Vulkan lane draws is `DrawLine 0x4CC7AB`'s walk on the LINE GRID
— the world target's own pixels, `ss` to a game pixel — thickened to `w = ss` pixels across its
minor axis, each end a `w` × `w` block, decided in integer arithmetic in the fragment stage. One rule for every preset:
smooth when supersampled, and at `ss = 1` the engine's own line by construction. That covers the
order markers' target and range circles, queued build sites, selection rects, lasers and lightning.
The nanoframe wire takes the same ends but its own engine rule, `0x4C0820`'s rows, walked on the
game-pixel grid with each pixel a whole `ss` × `ss` block, over a wider band (`tagpu_glsl.h`
`taOnRows`, `taWireBandR`; [build-state](../build-state.html) §7). The owner's decision and the gate's numbers are in
[Hardware portability](../hardware-portability.html), decision 4 and the G21b block; this section is
the map of what implements it.

| where | what |
|---|---|
| `tagpu_line.h` `tagpu_line_px` | the one endpoint rule: line-grid pixel `floor(ss·Z(p))`, `Z(p) = (p − c)·zoom + c`; `p = k + 0.5` where the engine draws that line from integers, the fractional position otherwise. An end outside the caller's bound is not drawn and is counted (`far=` in the pass's log line): `TAGPU_LINE_FAR` (2^29) for a line that is clipped next, `TAGPU_LINE_MAXC` (16383) for the wire |
| `tagpu_line.h` `tagpu_line_rect` | the viewport's clip rect on the line grid: `{ss·vpL, ss·vpT, ss·(vpL + vw) − 1, ss·(vpT + vh) − 1}`, every game pixel's `ss` × `ss` block inside it |
| `tagpu_line.h` `tagpu_line_clip` | DrawLine `0x4BE950`'s clip on the integer line-grid ends, in its order: `0x4BEA20` against that rect (inclusive), then `0x4CC650` against the line grid's surface (`ss` times the game's). Called where the marker (`put_line`) and effects (`emit_line`) records are built; its ends lie on the surface, which is what keeps them inside the fragment test's ±16383. 64-bit products; the loop of the second half is bounded at four passes (never more than one needed); a surface over 16384 is refused |
| `tagpu_line.h` `tagpu_line_centre` | a record's end: the line-grid pixel's centre in game units, `(T + 0.5) / ss`, so every vertex stage keeps its game-frame mapping |
| `tagpu_line.h` `tagpu_line_grid` | `uGrid` = (line-grid w \| `ss` << 16, line-grid h, target w, target h), from the game frame, `ss` and the extent the pass records into; a grid over 16384 or an `ss` out of range gives `ss = w = 0`, which keeps no fragment |
| `tagpu_glsl.h` `TAGPU_GLSL_BAND_FN` | `taBand`: six vertices a record over two triangles, the segment between the end centres widened 2 game px each side and carried 2 past each end; `t` along the segment for per-end attributes |
| `tagpu_glsl.h` `TAGPU_GLSL_LINE_FN` | `taLinePx` (the target pixel's line-grid pixel, `((2t+1)·lw)/(2·tw)`, the identity on the offscreen target), `taLineEnd` (an end's pixel back from its centre, `floor(c·ss)`), `taOnLine` (`0x4CC7AB`'s walk in closed form, unsigned products, thickened to `w`: kept when within the walk's major range widened by the same window, `[lower − w/2, upper − w/2 + w − 1]`, and within `[r − w/2, r − w/2 + w − 1]` across the minor axis of the walk's pixel `r` at the major position clamped to the walk — so each end is a `w` × `w` block, an engine pixel's end exactly its game pixel's block), `taLineKeeps` (the three) |
| `tagpu_mark.c` `LVS`/`LFS`; `tagpu_vk_mark.c` `s_pipeLine`, `s_pipeLineZ` | marker lines as instanced records (`MVST` stride, instance rate); the selection rects are the depth-tested pipeline's; `uGrid` at 32 of the 48-byte fragment block, written at record time |
| `tagpu_line.h` `tagpu_line_nudge` | an end moved by whole game pixels of the ZOOMED frame, `n·ss` line-grid pixels, after `tagpu_line_px` has placed it; re-bounded to `TAGPU_LINE_FAR` after the move. For a line the engine draws a fixed pixel beside another, whose offset belongs to the screen: an end nudged by one and its neighbour differ by exactly `ss` = `w`, so the two bands abut at every zoom, and at 1× `floor(ss·(k + 0.5)) − ss = floor(ss·(k − 0.5))` is the engine's own offset |
| `tagpu_order.c` `draw_build` | `0x438C00`'s eight lines in integers, in its order (exe-reverse-engineering.md). The colour-B lines are the engine's ends; the colour-A lines are those same ends nudged by the engine's `±1` in zoomed game pixels (`tagpu_mark_emit_line`'s `nudge`), where the engine takes it in 1× pixels. Taken in the 1× frame, that pixel is `zoom` screen pixels, and the pair drew `zoom − 1` pixels apart at a zoom-in (3 px at 4×; at a fractional wheel level the gap differs from edge to edge with each end's own rounding) and on one pixel at a zoom-out. MEASURED 2026-09-25 on `marker-mix` with a queued ARMSOLAR, `ss = 2`, 1024×768: the frame at 1× byte-identical to the build before (0 px in the viewport); at 0.5, 0.8, 1.5, 2, 2.37, 3 and 4 the two lines one contiguous run across every edge, where the build before had a gap of 1–3 px from 2× up |
| `tagpu_fx.c` `LVS`/`LFS`; `tagpu_vk_fx.c` | the `LINES` bucket holds one record a line at the bucket stride, drawn `vkCmdDraw(6, n, 0, first)`; `uGrid` at 64 of the 80-byte fragment block, `ss` from the hand-over |
| `tagpu_posedraw.c` `WVS`; `tagpu_vk_unit.c` `wire_layout`, `wire_anchor`, `wire_ref` | the wire posed on the device, one instance an edge out of the unit's own geometry stream bound at instance rate, two vertices a step (the ends' positions and pieces and the face's area); an edge of a face wound against the screen dropped: the body's 16.16 rounding and projection, key + 0.15, each end put on the line grid as `uWireKi + floor(uWireKf + q·uLineS)` — the anchor's `ss·Z(anchor)` split in double once a unit, every step after it `precise` and rounded once (units.md, *The nanoframe wire*); `WVS` mixes the per-end key, height and world point along `t`; `uGrid` at 208 of `tagpu_native::FS`'s 240-byte block, `uDepthScale` and `uHideR` at 224 and 228 (the height test's, `tagpu_native::WFS`). `wire_ref` places the same ends on the CPU for the A/B frame's list alone |
| `tagpu_native.c` FS | `vLineOn`/`vLine`: the line test for the wire (`taRowKeeps`); 0 from `VS` and `FXVS`; `uPass` 3 (`TAGPU_GLSL_PASS_MASK`) writes nothing but the stencil and keeps the key test |
| `tagpu_vk_unit.c` `build_nano_pipelines` | a nanoframe's whole model in the stencil: bit 2 cuts its footprint out of its slant, bit 4 hides its wire's back lines (mark, model, draw, all three writing their key from the engine's whole heights: `tagpu_native::WFS`), bit 8 keeps its body to the nearest surface (erased-above fragments, keyed texels included, mark; the body where clear; the same fragments clear), one unit at a time; each group dropped when its pipelines are refused, named on the `unit: up` line |

**The invariant, and why each part holds by construction.** The pixel decision takes only
integers: two line-grid ends decided once on the CPU, the fragment's own integer target pixel,
and the extent the pass records into. The band only has to COVER: a lit pixel lies within 1.21
game px of the segment across it and 1.06 past an end at every `w = ss`, against a band of 2
(`tools/line-band-check.py`: the closed form equals a step-by-step walk plus thickening at
`w` = 1, 2, 3 and 4, on every shape with one end at the origin and the other in a box of 24,
12, 10 and 8 px respectively, and on long lines to ±16383; the least margin found is 0.882 game
px, 0.75 required). Float error in placing the band corners cannot reach that
margin, and the unsigned products cannot overflow inside the bound. A clipped line is inside
that bound by construction — `tagpu_line_clip` returns ends on the surface and refuses a surface
over 16384 — so a segment with one end far off at a deep zoom is clipped and drawn, not refused
whole; only the wire, which is not clipped, is held to ±16383 itself.

**At `ss = 1` it is the engine's line.** The line grid is the game grid, `floor(1·Z(p))` is the
game pixel, the rect is the viewport's, `taLinePx` is the identity, `w = 1` and the thickening
keeps the walk's own pixel only — every step reduces to the game-grid walk with the clip, with
no second path (`tagpu_line.h`, AT ss = 1). Measured 0 px against the game-grid oracle at an
edge view with 6 lines clipped and 6 rejected (hardware-portability.md, G21b).

**The clip.** Every line kind the lane redraws from the engine's DrawLine (selection rect
`0x467A50`, build site `0x438C00`, the target and range circles' chords, the lasers) passes
DrawLine `0x4BE950`, which runs `0x4BEA20` and then `0x4CC7AB` (whose first act is `0x4CC650`).
A line crossing the viewport edge is walked from where `0x4BEA20` moved its end, and that walk
differs from the unclipped one along the whole visible part — on 50 000 random short
edge-crossing lines, ten pixels a line on average. `tagpu_line_clip` reproduces both halves on
the line grid; the rect is `main+0x37E27`'s {128, 32, W − 1, H − 33} with each game pixel widened to its `ss` × `ss` block, {`ss`·128, `ss`·32, `ss`·W − 1, `ss`·(H − 32) − 1}
(`tagpu_line_rect`), held to the surface as `vpwide` holds the engine's. At `ss = 1` that is the
engine's clip exactly; at `ss = 2` it is the same routine on a grid twice as fine, so a clipped
end lands on a target pixel rather than a game pixel. `tools/line-band-check.py` compiles the C
function with the host gcc and checks it against its own transcription of the two routines on
90 000 lines (same verdict and same ends on all; 44 338 moved, 40 527 rejected). The wire is not
clipped: the engine draws it with the polygon edge walk `0x4C0820`, which clips scanlines, so its
visible pixels stay where the unclipped line puts them.

**The device.** No line primitive is drawn, so the device is created without
`VK_EXT_line_rasterization` and without `wideLines`; `lineok`, `wideok`, `maxLineWidth`,
`vkCmdSetLineWidth` and `tagpu_vk_world_scale` are gone, and nothing logs a line refusal. Every
pipeline keeps `lineWidth = 1.0`, which the specification requires without `wideLines`. With
G21a's depth clip control also gone, the device asks for two optional extensions:
`VK_KHR_maintenance1`, and `VK_EXT_fragment_shader_interlock` with its pixel-interlock feature
chained in and `shaderStorageImageReadWithoutFormat`/`WriteWithoutFormat`, which only the effects
pass's ALP blend uses ([effects](../effects.html) §7.5, *The ALP blend*) and which is asked for
only where the device lists the extension and both features. Each has its rung on the retry
ladder: a device that refuses the interlock is created again without it, and the log names the
blend's path (`vk: the effects' ALP blend: …`). The interlock is asked for only where the instance
has `VK_KHR_get_physical_device_properties2` (enabled when the loader offers it, for the memory
budget's query), which a 1.0 instance needs to take a device extension's feature structure; the
feature is asked for, not queried, and a refusal is the answer. Where the device also offers
`VK_KHR_format_feature_flags2`, the world target's colour format must report reading and writing a
storage image without a format (`VK_FORMAT_FEATURE_2_STORAGE_READ_WITHOUT_FORMAT_BIT` and its write
twin), or the blend falls back (`tagpu_vk_world.c`).

**The A/B's line list.** A frame claimed by `tagpu_mark.ab`, `tagpu_fx.ab` or `tagpu_posedraw.ab`
also writes `tagpu_<pass>_lines.txt` — `# <pass> <grid w> <grid h> <w>`, then `ax ay bx by col`
a line, the ends as integer LINE-GRID pixels. The marker and effects lists carry the clip rect as
well (`# <pass> <grid w> <grid h> <w> <L> <T> <R> <B>`, line-grid pixels) and the ends BEFORE
the clip, collected where each record is built (`TAGPU_LINE_AB`); the wire's list is its ends as
`tagpu_vk_unit.c` `wire_ref` places them on the CPU, by the float operations `WVS` performs on the
device, so the oracle holds the device's ends to a reference computed apart from them. `tools/line-oracle.py CAPTURE LINES` compares a capture holding only lines with its own
walk of that list, clipping first — with `line-band-check.py`'s transcription, not the C —
thickening to `w`, and dropping what lies outside the rect, as the viewport scissor does. It
refuses a capture that is not the line grid rather than resampling it.

**Gaps.** The line-only capture the gate used came from a diagnostic build; the shipped build has
no switch for it. The oracle models the wire's rows (`rows`, for the `posedraw` list), not which of
them the unit's own model hides, and the rows have not been re-run against a capture. The clip at 8× was measured under the
game-pixel rule the branch had before and not re-run under this one.

### 2.94 The Windows gate: every pass on an AMD GCN card, and the restorer's unsigned limits (`tagpu_restore_core.c`, `tagpu_vk_restore.c`) — G21d

The plan is [hardware portability](../hardware-portability.html) §3 G21d. It ran on the Windows test
setup (an AMD Radeon R9 200-series card on its Windows driver, 1920 × 1080) through a `tacli`
remote instance (§2.92), with main carrying G21a–c, and beside the reference setup on a private
1920 × 1080 Xvfb display. Both ran the same DLL at `ss=2`.

**What the card does now [MEASURED 2026-09-25].** The log names `vk: depth format:
D32_SFLOAT_S8_UINT (130)`; the world target, terrain, features, units (`hard shadows on
(stencil-masked), nanoframe wire on`) and markers come up on it; and with the play arm set on
`feat-forest` the census reads `6 pass(es) drew … (terr=1 feat=1 unit=1 fx=1 mark=1 scaf=0 gui=1
fps=0)`. G21b's device asks for no line extension, and none is logged missing. GPU frame time
(`ftime.on`, paused, `maxfps` uncapped, four reports of 256 frames each): Classic p50 1.68 ms,
p99 1.84 ms; Classic++ p50 2.64 ms, p99 2.66 ms. The Classic++ terrain restore ran 5 062 frames
in 10.6 s of wall time and 7.0 s of GPU time at NK=8.

**The one refusal the run found, and its fix [SOURCE].** Before the fix the log read
`restorevk: uniform block -1 < one k-block (9472)`, and the terrain, feature, unit and effects
lanes each logged that they draw their base atlas: Classic++ restored nothing on that card. The driver reports
`maxUniformBufferRange` as `UINT32_MAX` (the restorer's own line prints it as `4194303 KB`). The
Vulkan backend passed it to `tagpu_rcore_pick_nk` through an `(int)` cast, where it became -1,
less than one k-block. `tagpu_rcore_pick_nk` now takes both limits as `unsigned`, as Vulkan
reports them, and clamps the quotient to `TAGPU_R_MAXNK` before narrowing it; the call passes
them uncast. Below 2³¹ the arithmetic is unchanged, so no device that restored before picks a
different NK. The other device limits read into an `int` are bounded first:
`tagpu_vk_max_storage_range` caps `maxStorageBufferRange` at `INT_MAX`, and
`tagpu_vk_max_image_dim` returns 0 ("no device yet") for a dimension above it. After the fix, the card's log holds no
refusal line.

**Its pictures against the reference setup [MEASURED].** These are the `.ab` world captures of
G21a's fixtures and two of G21b's, at 1× in both presets, one pass at a time, 3840 × 2160 target
pixels. They ran with `--los 0 --mapping 1` on both machines, because a remote test folder's
store carries the player's own skirmish values. Every capture was taken twice, and each
machine's own run-to-run floor is 0 everywhere, so every count below is a difference between
the two GPUs:

| capture | differ (of drawn) | > 8 levels | > 32 | largest |
|---|---|---|---|---|
| terrain, Classic | 0 of 7 282 264 | 0 | 0 | 0 |
| features, Classic | 12 of 926 348 | 0 | 0 | 1 |
| markers (health bars), both presets | 0 of 1 080 | 0 | 0 | 0 |
| terrain, Classic++ | 180 359 (2.5 %) | 474 | 0 | 29 |
| features, Classic++ | 216 876 (23 %) | 89 864 | 4 320 | 64 |
| units, both presets | 1 207 (2.4 %) | 280 | 158 | 240 |

- **Units**: 12 pixels are drawn on one GPU only; the 158 over 32 levels fall in 50 spots of at
  most 33 pixels, single rows and short runs along polygon edges. The two rasterisers round a
  triangle's edge differently. The Classic++ row matches the Classic one because on each machine
  the two presets' unit captures are identical (0 px): the unit pass drew its base atlas. On the
  AMD card its log gives the reason — the restored twin was published for 1.0× anisotropic
  (`classicpp.cfg=aniso=1`, the A/B's setting) after its sampler was built for 4.0×, and a
  sampler is not rebuilt mid-frame; the reference setup's log of that run was not kept.
- **Classic++ terrain** is the same picture: mean 0.03 levels over the drawn pixels, 99th
  percentile 1, differences along texel edges.
- **Classic++ features** hold the one visible difference: on the AMD card the restored trees
  carry a few off-hue specks (dim magenta, red, blue) near trunks and edges. 2 388 pixels
  change hue by more than 32; the mean is 2.2 levels and the 99th percentile 27. The restorer
  itself caused them: the card's driver dropped the render-pass dependencies between its
  passes. §2.95 has the diagnosis and the fix; with it, this capture differs by one level at
  most.
- **The nanoframe ladder** (G21b's wire): 13 of 74 931 pixels are drawn on one GPU only, so the
  line rule draws the same shape on both. Colours differ by up to 180 because the build colour
  pulses with game time and the two games paused at different ticks.
- **Timing, not the GPU**: `shadow-lab`'s units (the dish and turrets stand at other angles),
  `fx-lasers` and `fx-rockets` are live and paused at different ticks. The reference setup's
  rockets had not fired when it paused, so `fx-rockets` has a Windows capture only.
- The effects captures need `fx.on=nomodels`: the effects' 3D models are drawn by the unit pass,
  and a one-pass capture refuses a frame two passes drew into.

**Not covered.** The hard shadows' picture: they are drawn (logged, stencil-masked), but a
one-pass capture has black under them, and there is no presented-frame capture on a remote
instance. The 0.877× zoom, since a remote instance cannot write `tagpu_zoom.txt`. The validation
layer on either machine. (Restored units across the two GPUs are measured in §2.95.)

### 2.95 The restorer's passes and a driver that drops their render-pass dependencies (`tagpu_vk_restore.c` `end_pass`) — G21d

**What was wrong.** On the Windows test setup's AMD card (§2.94), Classic++ damaged restored,
keyed art. The owner saw it in the UI first: the Impure menu's gear icon, colour smears on the
main menu's buttons, and the team colours. The feature pass showed off-hue specks on trees. All
three lanes are keyed, and all three go through the same restorer passes.

**How it was isolated [MEASURED 2026-09-25].** The captures used `restoredump.on` on
`feat-forest`, with Classic++ armed before launch and the game paused. The dumps are byte
dumps of the feature lane's base atlas and its restored twin, taken on both machines.

- **The input is identical.** The base atlas is the same bytes on both machines.
- **The output is not.** The restored twin differs in 2 807 texels (up to 179 levels), in 6 of
  its 24 frames.
- **The damage follows the slot grid.** A per-frame map of the batches (frame → batch → slot)
  puts every damaged frame in a block of its batch's slot grid, mostly the grid's bottom row.
  That row is the part of the full-viewport draw that the GPU rasterises last. Frames in the
  other slots of the same batches are byte-identical to the reference setup's.
- **The block edges are sharp.** In one 37 × 60 frame, rows 31–48 are wrong and every other
  row is exact. A fault inside the network would spread one texel per layer, so the damage
  enters at the last layers.
- **It is a hazard, not arithmetic.** The damaged texels are the same set in every run, but
  their values change: two runs of the same build differ from each other in 544 of them.

Each variant below was run on the card and compared with the reference setup:

| variant on the AMD card | texels unlike the reference setup |
|---|---|
| as shipped (NK 8) | 2 807 |
| NK 4 | 2 461 |
| NK 1 (179 render passes a batch, against NK 8's 25) | 3 605 |
| slicing budget 100 ms (no batch split across frames) | 2 807, the same texels |
| fp16 activations (against the reference setup's fp16 run) | 5 595 |
| `LOAD` instead of `DONT_CARE` on the activation attachments | 2 807 |
| a full pipeline barrier after every restorer render pass | **0** |

On the reference setup, a 0.5 ms budget, which splits every batch across frames, changes
nothing (0 texels).

**The cause and the fix [SOURCE + MEASURED].** Every restorer pass states its ordering as
subpass dependencies (`rp_deps`):

- **incoming:** `EXTERNAL → 0`, from fragment-shader reads, colour writes and transfers, to
  colour writes;
- **outgoing:** `0 → EXTERNAL`, from colour writes, to fragment-shader reads, colour writes and
  transfers.

By the spec, that orders FILL → CONV × depth → OUT → the consumer's sample. The card's driver
does not honour it for these passes.

What sets FILL and CONV apart from the rest of the backend is that their attachments never
change layout. The activations stay `GENERAL` at both ends and inside the subpass, while OUT and
the mip pass transition their attachments. That this is why the driver skips the dependencies
is **[INFERRED]**. Whether the driver honours the backend's other passes,
which do transition, is not isolated either: none of §2.94's captures shows a hazard in them,
and the owner's review of those captures found none.

`end_pass` now ends every render pass in the file (FILL, CONV, OUT and the mip chain). It
records the same ordering again as a `vkCmdPipelineBarrier`:

- **source:** `COLOR_ATTACHMENT_OUTPUT | FRAGMENT_SHADER`, access colour write;
- **destination:** `FRAGMENT_SHADER | COLOR_ATTACHMENT_OUTPUT | TRANSFER`, access shader read,
  colour read and write, and transfer read and write.

A pipeline barrier's scopes are the whole queue in submission order, so the barrier covers:

- the next pass's sample (RAW);
- the next pass's write of the same attachment (WAW);
- a later pass writing what this one sampled (WAR, through the fragment-shader source stage);
- `dump_step`'s copy.

The subpass dependencies stay. They are what the spec requires, and the OUT and mip passes'
layout transitions hang on them. `dst_ready`'s last barrier before a job's first OUT names
OUT's own stage and accesses (colour-attachment output, read and write) as well as the
consumer's sample, so the cleared destination does not rely on OUT's incoming dependency
either.

**With the fix [MEASURED 2026-09-25, the same scenes on both machines].**

- **Features.** The restored twin is byte-identical to the reference setup's at NK 8 and at
  NK 1. The reference setup's own output is unchanged by the barrier (0 texels).
- **The rendered feature pass.** Its `.ab` capture differs from the reference setup's in
  22 672 of 927 200 pixels, by one level at most. Before the fix: 217 004 pixels, 6 252 of them
  past 32 levels, up to 84. The one-level residue is the twin's filtering, which Classic
  features show too (§2.94).
- **Units** (`nanoframe-ladder`, `native.on=all wrecks`, 60 frames restored). The base atlas is
  identical on both machines. The restored twin plus its mip chain (22 MB) differs in 11
  bytes: four texels of level 0 by one level, plus the border copies and mip texels built from
  them. This is float rounding between the two GPUs.
- **GUI.** The UI atlas fills lazily and packs in a different order on each machine, so its
  texels are compared by content. A texel is matched to one in the other atlas whose 25 × 25
  source window — the network's receptive field — has the same indices.
  - Of 99 268 matched texels, 98 730 are identical, 336 differ by one level, and 202 by two to
    six.
  - The bug's damage ran to 216 levels, in blocks.
  - The small residue lies where a matching window can still differ: the frame's rect decides
    the zero padding, and the colour-key fill searches the whole frame **[INFERRED]**.

**The cost.** On the reference setup, the four feature batches of the first restore take
8 slices both before and after the fix. On the AMD card they take 16 slices of the 12 ms budget
(246 ms of wall time). That is paid once per atlas fill, and a settled scene restores nothing.

**Not covered.**
- A before/after of the shell menus' own pictures. The owner's report is the before; the
  after is theirs to look at.
- Other AMD cards and driver versions.
- The validation layer on either machine.

### 2.96 Vsync, and a swapchain rebuild that keeps the passes (`tagpu_vk.c` `vk_resize`, `fps_limiter.c`)

The option and the frame limiter's one cap are [renderers](../renderers.html) §2.10c. The lane's
side:

**The present mode follows the store every frame.** `render_vk.c` hands `tagpu_settings_vsync()`
to `tagpu_vk_frame`, which marks the swapchain for a rebuild when the answer changes. On:
FIFO. Off: IMMEDIATE when the surface offers it, else FIFO. The present modes on offer
[MEASURED]: the reference setup's 4070 under wine FIFO, FIFO_RELAXED, IMMEDIATE and
FIFO_LATEST_READY (roadmap, Phase G); the Windows AMD card IMMEDIATE and FIFO only (2026-09-25,
the machine's own `vulkaninfo` 1.1.106, driver 2.0.91, API 1.1.108, through a 256×256 test
window from a non-interactive session). Neither offers MAILBOX.

**The AMD card's FIFO does not wait for the blank [MEASURED 2026-09-25].** At 59 Hz, uncapped, in
play at 1920 × 1080 with two swapchain images: FIFO presented about 300 frames a second and
IMMEDIATE about 400 (`ftime.on`'s 300-frame reports, timed on the machine itself). That is why
the limiter keeps a backstop above the refresh rate with vsync on; with it, 59.9–60.0 fps.

**A rebuild that changes nothing a pass holds keeps the passes.** `vk_resize` used to drop every
pass and the restorer on any rebuild, because a new swapchain may come back with a different
image count and the passes size their per-slot arrays by `s_pass.slots`. A pass holds no
swapchain object: it is handed a slot and the extent at record time, and builds against
`s_pass.rp`, whose format is the swapchain's. So when the image count, the extent and the format
all come back as they were, `vk_resize` keeps the passes (`passes_down` otherwise). The device
wait before the rebuild means none of it is in use. That covers the vsync toggle, where only the
present mode moves, and an out-of-date surface at the same size. A resize still drops them.

**The UI pass is the one that stays up across `passes_down`**, since its twins are the only copy
of what the shell has drawn. It gives its two restore jobs back first
(`tagpu_vk_gui_restore_drop`, before `tagpu_vk_restore_down`), because the restorer forgets its
job table on the way down and a job pointer kept across it would alias the next pass's.
`tagpu_vk_restore_down` frees and logs any job an owner leaves standing. On Linux a window resize
goes through the fork's mode set, which brings the whole lane down instead, so this path runs on
a live extent change such as a Windows drag. It was measured with a forced rebuild: [GUI
renderer](../gui-renderer.html) §27.4.

Measured: on the AMD card the toggle logs `swapchain rebuilt in place (2 images 1920x1080) - the
passes kept`, and no second `restorevk: terr: job started` follows; on the reference setup, the
owner's toggle off and back on at 3840 × 2160 fullscreen logged the same, both ways. Before, the
toggle restarted the Classic++ restore, 26.6 s of terrain job at 50–52 fps with the unrestored
art on screen. On Xvfb (1024 × 768, Classic++, three images), a window grab is byte-identical before
and after an off and an on toggle.

### A pass refused its memory (`tagpu_vk.c`'s seam, `render_vk.c`)

A driver that will not give a pass its memory says so once, and asking again every frame would stall
every frame, so a refusal is settled once. How depends on what the picture loses.

| the pass | what its refusal does | when it comes back |
|---|---|---|
| `gui`, `terr`, `unit`, `feat` | the frame would have no UI, ground, units or features, so the seam returns `-2` at the top of the next frame: `vk_down`, `ST_FAILED`, and `render_vk.c` retries | at once, on the rebuilt lane. `VK_RETRY_BUDGET` (3 per render thread) then ends the session: `vk: the lane cannot draw - the session ends`, a box saying so, and the process terminated (`vk_give_up`). **A device asked for by name gives way to Auto first** (`tagpu_vk_gpu_fall_back`), for the session and with a fresh budget, whether it failed at its bring-up or spent its retries; the stored choice stays, and Auto failing ends the session, so a name buys one more round and no more. Nothing hands a Vulkan session to GDI; GDI is `tagpu_gdi.on`'s, at launch. `VK_RETRY_EARNED_FRAMES` (18 000 presented frames since the last failure, five minutes at 60 Hz) earns the spent retries back, so the budget bounds a lane that keeps failing and not the failures of a long session |
| `fx`, `shadow`, `mark`, `scaffold` | the seam drains the device, tears that pass down and it stays off | the next `vk_down`, or a swapchain rebuild that changes the extent, image count or format |
| `world`'s target | the world draws on the swapchain image at 1×, with its own Gamma path | the same |
| the HUD and the wiki | `tagpu_hudstate_refuse` | the same (`tagpu_vk_hud_down` forgives), and a cause that remains refuses again |
| the wiki stage's `terr`, `unit`, `feat`, `world` | the seam drains the device and that copy stays off: the page has no 3D image, and the game is not touched | the same |
| `surf` | the seam drains the device and it stays off: nothing samples it | never in that process |

So every frame is a whole picture on one of two renderers, minus at most the passes in the lower
rows. A `build` of a pass in the first row that fails is the same refusal: a driver that cannot make
the pipeline has no picture to offer. The seam asks the device whether it is lost before the teardown
(`LL_ASK`), so a device the restorer lost is blamed on the restorer and not rebuilt into losing it again. The restorer's own refusals are not refusals of this kind: an
atlas that does not fit falls back to tiny or per tile, and a twin that is not there draws the base
atlas.

**What a refusal logs.** The unit pass names the request that was refused — `vk: unit: the refused
request: <call> of N KB answered R`, or that it was no buffer's — and the lane logs the address
space as `VirtualQuery` tells it, at bring-up and at each refusal (`tagpu_vk_va_map_log`): `vk: VA map
<when>: of … MB, free … MB in N block(s), reserved and uncommitted …, committed … private + …
mapped + … of loaded modules`, then the largest free blocks and the largest reserved runs by base. Read
the request first: a refusal with free space left is a different fault from one with none. The
first refusal met in a ten-seat battle was one staging buffer of 1.04 GB, a request no 32-bit
process grants, not a full address space ([units](units.html), *Vertex streams*). **On Wine the
free figure is not the free space**: MEASURED 2026-11-19 on the reference setup (Wine 9), a
process whose line read `free 24 MB` went on to commit 700 MB more, because `VirtualQuery` there
reports as free only what lies below `0x20000000` at start and shows the rest as reserved while
the host has it unmapped. The host's own map of the process (`/proc/<pid>/maps`) is the figure
there; on Windows the same line read 1 326 MB free at start.

`vk_down` gives back everything the process holds on the device, which is the only memory the lane
can answer for. A GPU that something else has filled stays full: the retries then spend their
budget in about a second and the session ends with the box.

**What the lane's return costs the UI.** The store starts empty, and the producer re-seeds it
empty, since composed pixels do not cross. What the engine redraws comes back at once; the chrome,
the panel's emblem and the resource block are owed by the reset. A surface nothing draws into again
has nothing to carry when it is copied out of: [The engine's UI](engine-ui.md) §2.104 has the orders
panel's save-under, which owes the emblem. A dialog over the world costs nothing: the viewport's clear on
each game flip takes what its dead save-under would have left. MEASURED 2026-11-07 on the `pass-refused`
row: `HELP.GUI` open across the reset, 18.2 % of the view changed by opening it and 0.0 % left after it
closed.

`tagpu_passrefuse.on` refuses the UI pass in a live game, once or with `keep` every time; the compat
suite's `pass-refused` (the lane comes back) and `pass-refused-ends` (every rebuild refused: the line, the
box, the process gone) rows drive it in a battle. `tagpu_vkfull.on` is the driver's
own no: it sits on the device's `vkAllocateMemory` and on what `gdpa` hands the passes, and refuses with
`VK_ERROR_OUT_OF_DEVICE_MEMORY` after the file's K allocations (the file is consumed), every one with
`keep`, or only while the wiki's stage is being prepared with `wiki`. The `pass-full`, `pass-full-ends` and
`wiki-stage-refused` rows use it, so the rebuilt lane's real road has been run: an allocation refused on
it costs another retry, and the spent retries end the session. MEASURED 2026-11-07: one refusal, the line
after 18 000 presented frames (478 s under Xvfb), then three more refusals and the lane still up. Filling the card is how the
real refusal was first met: 18 games at about 900 MiB each reached 11 824 of 12 282 MiB on an RTX 4070
(MEASURED 2026-11-06, 4 setups of 32 with no UI, 2 on the next run, each from a real refusal). One game
alone peaks at 917-921 MiB, before and after the mod manager's landings.

**A card another process has filled.** `tools/compat/vkfill.c` holds a card's device-local memory until the
driver refuses it, and `pass-card-full` plays a battle beside it. WDDM gives a process its own account: on the
Windows test setup's AMD R9 200 (MEASURED 2026-11-07), `vkfill` held 2816 of 2816 MiB with `VK_ERROR_OUT_OF_DEVICE_MEMORY`
on the next chunk, and the lever's rebuild beside it came `up in 93 ms` with every pass built. So there a full card
pages and refuses nothing. **Not run:** the rebuilt lane against a driver that does refuse across processes, as NVIDIA's
did on the reference setup (the real refusal in the table's first paragraph, before this seam). That GPU also
drives the desktop, so the suite never fills it (`fill_device` rows run on Windows only), and the levers stand in.

**A rebuild does not move the camera.** The rebuild's frames draw nothing, and the world's claim on the
camera's range past the map's edge lasts only while the terrain skip does ([map edge](map-edge.md)). So
from the start of any rebuild, a failure's or the one a changed GPU row or window lifetime asks for, until a
frame reaches the screen or `LIVE_HELD_FRAMES` (600) have passed, the world stays live and the skip stays
(`tagpu_zoom_lane_retrying`, `tagpu_zoom_live_held`). MEASURED
2026-11-07: with the eye at x −206 under the mirror, no `terrain restored` line and the same eye across the
rebuild; without the hold the eye went to 0 on the one draw the skip lapsed, and stayed there. That was
measured on a failure's rebuild. The other two cannot start one in a battle: the GPU row is on the front-end's
Visuals screen alone and is greyed with one device (the reference setup and the Windows test setup each have one), and the game
window lasts the session. With no world live the hold is zero.

### The GPU memory cap (`tagpu_vk.c`'s door, `inc/tagpu_vkcap.h`, `gpumem=`)

A harness game holds no more device memory than its run's share of the run lock's GPU budget was
sized on, by construction. Every game launched inside a run-lock hold with GPU memory carries the
cap that hold published in its `impure.cfg` as `gpumem=<MiB>` (`runlock.write_gpumem`, called by
tacli's launch and by every harness that starts `wine TotalA.exe` itself: tacompat's `start_game`),
and the line is removed for any other launch: by hand, in a run without GPU memory, or in a hold of
older runlock code that published no cap. The cap is the run's suite's (`tools/runlock-suites.cfg`:
replay, compat, wiki), or the play defaults' `cap_mib` of the lock's `runslots/vram.cfg` for a run
that names none (`tools/runlock.py`, *THE GPU MEMORY*). A refusal of the cap fails the game by name
in every suite and every tool that takes GPU memory with a hold of its own: on the lines its waits
read, and on the game's whole log once the game has stopped, across its launches and the log's
rotations (`talog.cap_failure`, `talog.CapWatch`; tareplay's `Worker`, `resource_regression`'s
`hold_instance`, tacompat's stages and the network tools' peers each read it). A cap too small for a
suite shows as a failure, never as a quietly different result. The one gap is a command run under
`runlock.py run`: nothing but the command itself reads its games for refusals. The store reads it under `tagpu_defaults.off` too
(`tagpu_settings_gpumem`); no menu row writes it, a player's store has none, and a `--shipped`
launch hands it away with the rest of the harness keys -- which is why tacli refuses `--shipped`
inside a run with GPU memory, where its game would take a seat uncapped. A run nested in one that
took no GPU memory and wanting its games on the GPU is refused too (`runlock.NotCarried`): its games
would take no seat and carry no cap. **With no cap nothing changes**: the door
hands every allocation and free to the driver as it came, taking no lock and asking no ledger.
`cap_arm` latches that road for the device (`s_capDirect`, `tagpu_vkcap_direct`) before the
device's first allocation, on the bring-up worker; the worker's interlocked move of the lane to
`ST_READY` orders it before every allocation the render thread makes, and it is set back only
after `vkDestroyDevice`, so an allocation and its free always take the same road.

**The bound.** The cap lives at the same door as `tagpu_vkfull.on`: every pass resolves
`vkAllocateMemory` and `vkFreeMemory` through `gdpa`, the lane its own as well, so every allocation of
the device passes it. `cap_arm` latches the cap when the device is made, before its first
allocation, with the set of memory types on a `DEVICE_LOCAL` heap; only those are charged, so
on a discrete GPU the host-visible staging is not. Where every heap is `DEVICE_LOCAL` — llvmpipe,
and a unified-memory GPU that reports one heap [INFERRED: the driver's choice, not read here] —
every allocation counts, staging included: the bound is then conservative, a game refused sooner
than its device memory alone would have it. The code makes no exception for them. Each
charge is the size rounded up to 64 KiB, recorded by handle in a table of at most 4096, and an
allocation that would take the sum past the cap, or find the table full, is answered
`VK_ERROR_OUT_OF_DEVICE_MEMORY` without reaching the driver. The test and the record are made under
one lock held across the driver's call, and a free takes its entry off under the same lock, so the
sum of the device's live device-local allocations is never above the cap. `cap_disarm` drops the
ledger with the device. `tests/vkcaptest.py` checks the arithmetic against a model through a random
walk of allocations and frees, and that every figure that is no cap takes the direct road.

**What the bound does not cover**: what the driver holds outside `vkAllocateMemory` — the swapchain's
images, pipelines, descriptor and command pools — and what the 64 KiB charge misses where the driver's
pages are larger. The run lock adds `driver_mib` for it; a game at the main menu held 19 MiB in all
(MEASURED 2026-11-12, `nvidia-smi` per process), its own allocations included.

**What a game's device memory is**, read from the passes' sources: nothing but the terrain's
neighbourhood atlas and its restored chain is sized against free memory. Those two ask D10's rule
(`tagpu_vk_restore_fits`: half of what the driver says is free), and under a cap free is at most the
cap's headroom, so they yield first and the terrain restores per tile ([the restorer](restorer.html)
§2.103) instead of the door refusing an image a pass needs. Everything else is sized by what the game
loaded or by the window, each with a bound of its own and none tied to free memory:

| consumer | sized by | bound |
|---|---|---|
| the swapchain's depth, the world target (`tagpu_vk_world.c`) | the window, `ss`²; the world target is ONE colour + depth pair for every frame slot (its render pass's entry dependency orders each frame's writes after the earlier frames' reads, and a resize drains the device first); on a device with the pixel interlock the colour is also a storage image, which the effects pass reads and writes between the world's two halves ([effects](../effects.html) §7.5, *The ALP blend*); colour 4 B and `D32_SFLOAT_S8_UINT` about 8 B a pixel, about 380 MiB for a 3840 × 2160 game at `ss=2` | `WORLD_MAXDIM` 8192 |
| the sun-shadow map | `shadowres`², one a slot (16 MB a slot at 2048) | `RES_MAX` 4096 |
| the unit, feature and effects base atlases, their restored twins and mip chains | the art the level uses | 2048² RGBA8 a page (`TAGPU_GAF_DIMMAX`); the feature chains 2 × 11.2 MB |
| the terrain's base atlas, height grid, tile map and keys | the map | `ATLAS_MAXDIM` 16384, `HEIGHT_MAXDIM` 4096, `TILEMAP_MAXDIM` 2048 |
| the terrain's per-tile restored atlas and chain | the map | as its base atlas; the chain 29.5 % of it |
| **the terrain's neighbourhood atlas and its chain** | **the map, and admitted against free memory** | 16384² RGBA8 = 1 GiB and 302 MiB; 192 MB and 57 MiB on Two Continents |
| the UI atlas, its 32 surface twins, the pictures' pair | the engine's UI | `ATLAS_MAXDIM`/`SURF_MAXDIM` 8192 (`tagpu_vk_gui.c`); the pictures 2 × 2048 × 1536 |
| the restorer's activations and weights | fixed | about 70 MB and 1.5 MB on the reference setup |
| the HUD's glyph atlas and instances, the fog, the range rings, markers, staging | fixed or per slot | each pass's constants; staging is host memory on a discrete GPU (charged where every heap is `DEVICE_LOCAL`, above), 2 MiB a slot (`TAGPU_VK_STAGE_CAP`) |

So a game's total is not bounded by free memory alone, as the run lock's notes used to have it — it
is bounded by these constants, which sum far past any GPU, and in practice by what the level and the
window ask for. MEASURED per process (`nvidia-smi`): 308–338 MiB for `tareplay`'s test render (ss 1,
no restorer, 2026-11-12) and 917–935 MiB for a 200v200 battle on the play defaults with the
neighbourhood atlas in (2026-11-06).

**What a capped game does.** The neighbourhood atlas falls back to per tile, the log saying `does not
fit: … left under the … MB cap (impure.cfg gpumem=)`. An allocation refused at the door is logged
(`vk: gpumem: the cap refuses …`) and takes the road a full device takes (*A pass refused its memory*,
above): a pass of the first row costs the lane a retry and in the end the session, any other
stays off. Every suite fails the game that logs one, by name -- tareplay (`Log.read`), the wiki
gate (each mode, its mods and mp lanes), the compatibility suite (`tacompat.py` `DEVICE_REFUSED`)
and `tools/vramproof.py` -- since it means the cap is too small for that game. The
log also says the cap applied (`this device's allocations are capped at …`), each new 16 MiB high
water, and at teardown the peak, the most allocations held and the refusals.

**What the cap changes that a test compares.** Nothing a replay compares: it is the renderer's
memory and no simulation state. A picture can change in two ways only: the terrain restored per tile
where it would have restored by neighbourhood — within one level of the neighbourhood restore at the
tile edges, the difference §2.103 removed — and a pass the door refused. Tests that compare pictures
run through their own launches; any of them inside a hold gets the cap like every other.

**The cap's size, measured.** `tools/vramproof.py` at a cap of 768 MiB on the play defaults
(MEASURED 2026-11-13, eight `200v200` games at once, then four `500v500`): the 200v200 games peaked
at 654 MiB in the ledger and 612 per process, with no refusal; every 500v500 game had one allocation
refused, of 63.75 or 31.875 MiB with 741–754 MiB held, during the terrain's per-tile restore, and the
largest process held 46 MiB more than its ledger's peak. The device's use rose 13–15 MiB a game more
than the games' processes held. `tools/runlock-vram.cfg` sizes the cap at 920 MiB, `driver_mib` at 64
and the margin at 32 from those figures and argues each there.

**The proof at 920** (MEASURED 2026-11-13, `vramproof.py` again, every game capped at 920 MiB and
none refused an allocation): nine `200v200` games at once all restored the terrain by neighbourhood
(457–524 MiB of headroom when the terrain asked, at least twice the atlas's 192 MB), the ledger at
most 881 MiB and a process at most 906 of the 984 MiB bound, 7516 MiB for the nine processes
together and 8984 for the whole device, desktop included; four `500v500` games restored per tile
(302–305 MiB of headroom), the ledger at most 894 MiB, a process at most 941, and a process at most
47 MiB over its ledger's peak, inside `driver_mib`'s 64. A larger cap changes what a game asks for --
the 200v200 games take the neighbourhood atlas at 920 and did not at 768 -- so a cap's peak is the
game's measurement at that cap, never one carried over from another, and a scenario heavier than
these two is unproven until `vramproof.py` plays it. The budget's figures every run uses are the
lock's own copy of the file, `runslots/vram.cfg`, so runs of different commits share one budget
(`tools/runlock.py`, *THE BUDGET BELONGS TO THE LOCK, NOT TO A TREE*). The ledger's table size and
charge granule are [INFERRED] from the passes' bounds and NVIDIA's page size, not counted.

**A suite's cap.** 920 is the play defaults' figure, and a run that names no suite runs under it. A
suite names its own cap (`tools/runlock-suites.cfg`: replay, compat, wiki), and each of its games
then takes that cap plus `driver_mib` and the margin of the budget: runs of different caps share
the budget, which is counted in 32 MiB units. Each suite's figure is its measured peak plus a
stated margin. The replay suite's, 384, is measured (2026-11-13: a ledger peak of 320 MiB in every
game, 345 per process, no refusal; the two-player groups not yet played); its games take 480 MiB
each, so on the reference setup the memory holds 19 and the slots 14 at once. Compat's and the
wiki gate's 1536 are NOT YET MEASURED -- at 920 the cap refused allocations of 40-64 MiB at 877-915
MiB held in 36 of 68 compat games, and the wiki gate's players and units lanes at 912 -- and are a
provisional bound to measure under, 5 games at once there.

**Measuring a suite** is `vramproof.py watch --cap N -- <the suite's command>`, run outside every run.
The watched command takes the run lock itself; `--cap N` sets `RUNLOCK_CAP_MIB=N` in its environment,
which the lock sizes the run's GPU memory on and publishes as the run's cap, so every game it launches
runs at N (`write_gpumem` refuses a launch whose run was admitted under another cap) and a suite
measured under a cap above its peak is not cut at the cap being measured; no tracked file changes.
The samples count the watched run's games alone -- the run whose holder is the command or a process
below it, and of its games those whose process holds one of its seats -- so a suite playing beside
it adds nothing to its figures, the games together included. What a measurement needs besides
(`vramproof.py watch --help`): the suite's own setup in the worktree it runs from -- for the wiki
gate the art derived from the game's files, which a fresh worktree lacks, so `tools/wiki/gfx.py` and
then `tools/wiki/sidepacks.py` (each through `.venv-undither/bin/python`) run first, or the gate's
game lanes fail on the missing packs and the measurement has fewer games than the gate plays -- and
a cap above what the suite holds, since a refusal in the report means the cap was reached.

**When a game's memory is free again.** A game's seat, which bounds the games a run has on the GPU,
is held by the game's keeper (`runlock.start_game`) until every process the game started has been
reaped and the prefix's wineserver has ended, not by the game's own descriptor, whose release is in no
order with the device's (`tools/runlock.py`, *A SEAT IS LET GO AFTER ITS GAME*); a game whose run
died holds up every run that wants GPU memory until it ends (*A DEAD RUN'S GAMES*). THE GAP: the
bound rests on a game's device memory being free once its processes are reaped, and the driver does
not establish that. NVIDIA's kernel interface (the reference setup's 595.99.02, `nv.c`) frees a
GPU device file's clients in its release only when its open has completed and the system power
lock can be read; with a signal pending in the dying thread and either of those not so, it defers
the close to its kernel thread `nv_queue`, after the reap. The control device frees its clients in
the release; what the driver's core does then is in its binary, unread. `margin_mib` does not cover
a deferred close: it is what the device holds for a game outside every process.

### 2.107 Presentation follows the window lifetime (`tagpu_window.c`, `render_vk.c`, `tagpu_vk.c`) — 2026-10-04

The engine's logical mode recreation releases DirectDraw at `0x4B5061`, then asks to resize
its surviving HWND at `0x4B55D7`, before the replacement device exists. The old resize policy
lost its owner when `dd_Release` cleared `g_ddraw`; Vulkan also destroyed its device/surface at
every renderer exit. Those produced the borderless desktop flash and restart gap. The engine
map's *DirectDraw recreation and the borderless handoff* establishes the calls and fields;
[fullscreen-handoff](../fullscreen-handoff.html) records the baseline and fixed captures.

| Seam | Mechanism and ownership |
|---|---|
| Engine SetWindowPos / MoveWindow IAT hooks | A property identifies the owned actual window even with no DirectDraw object; engine calls cannot shrink it in that interval. Real proxy mode calls still position it. No new byte patch |
| dd_SetCooperativeLevel / final Release | Register the persistent comctl32 destruction subclass before installing the proxy procedure. Final Release restores its dispatcher, stops and joins the renderer, and resets DirectDraw as before |
| Ready Vulkan renderer exit / replacement | Retain device, surface, swapchain, last image and pass objects only for the same live window lifetime. The existing join transfers sole CPU ownership; existing per-image fences order GPU reuse |
| WM_DESTROY | Publish the departing generation, remove the lifetime ID, join an active renderer, then hard-stop only with no remaining renderer handle and a still-matching bound lifetime. Another window's destruction cannot claim it; HWND recycling gets a new ID |
| Failed or incomplete lane; GPU choice or actual window change | Full cleanup remains; ST_STARTING abandonment does not wait for its worker. Real extent and present-mode changes retain their swapchain rebuild path |

**MEASURED**, Wine on isolated Xvfb, 1280×1024 borderless, logical 1024×768, Classic++, Vsync:
repeated Two Continents shell/game transitions and final Greenhaven entry expose no desktop
pixels and have no handoff window/surface-child recreation. The initial device comes up once,
and actual main-menu Exit tears it down. Fullscreen/windowed toggles rebuild the swapchain on
Wine; on Windows they do not (below).
The real Win32 subclass test passes restoration, scoped teardown, join ordering, thread
ownership, replacement-object/no-renderer cleanup and 256 new lifetime IDs. A deterministic
test of the production observer/predicate reproduces the old delayed-notification failure and
passes with the generation marker. Normal and stock-limits builds pass.

**Still open:** brief blank frames (0.117 s at end of loading in the Greenhaven
capture), live compositor timing and Windows presentation. **MEASURED 2026-12-03, Windows 10 on
the AMD R9 200 test card, TA Zero on 6P Wild Hunt, 1024×768 logical, fullscreen 1920×1080:** a
toggle to windowed (`WM_TOGGLE_FULLSCREEN`), resizes to 1280×800 and 1600×900 and a 30-step drag
rebuild NO swapchain — the log has one `vk: swapchain:` line for the session, 1920×1080 — and
the windowed frame is drawn shrunk into the client's top-left with the top bar across its middle;
the same on the base commit `c7e47077`, so it predates the terrain bands. Minimize and restore
pause the render thread and resume it (`render thread paused - ready presentation retained`)
with nothing rebuilt. In each of three runs one window event made `vkAcquireNextImageKHR` return
`VK_TIMEOUT` (2), which takes the lane down and brings it back up (3.5 s), at a different event
each run. A desktop capture of a fullscreen game while a console window has the focus reads black
and is no evidence; `PrintWindow(…, PW_RENDERFULLCONTENT)` reads the game's own frame. Cold start and failed
or invalidated lanes still initialize a device. No engine/simulation state is written here.

### The mip chains' reducer (`tagpu_vk_chain.c`, `src/tagpu_chain_comp.h`, `inc/tagpu_chain.h`, `src/tagpu_chain_ref.c`)

**What it is.** One compute pipeline that writes a source atlas's per-tile mip chains from its
level 0 on the device, for the terrain and the feature passes. The format, the level rule and the
lookups are the passes' ([terrain & depth](../terrain-depth.html) §7.1, [features](../features.html)
§5). The reduction is the GPU's because the restored atlases exist only on the device, and
`vkCmdBlitImage` would round per driver and cross tiles. It runs on the render thread and reads no
engine state, so it is not on `thread-split.allow`. It is compiled a second time for the wiki's
stage (`SCENE_SRCS`; `tagpu_scene.h` renames it `tagpu_vkw_chain_*`), and each instance has its own
pipeline, so the two teardowns are independent.

**The contract** (`tagpu_vk_chain.h`).

- `tagpu_vk_chain_up` builds the pipeline once a device: 1 when the seam's queue family has
  COMPUTE and `R8G8B8A8_UNORM` is a storage image (the specification requires it; it is asked
  anyway). A 0 is said once, `vk: chains off: <reason> - the far zoom draws the atlases at level 0`,
  and every consumer then draws at level 0. Each pass asks at its own build, because the answer
  sizes its descriptor pool.
- **The consumer owns everything but the pipeline**: the chain images (5 levels, RGBA8,
  SAMPLED | STORAGE | TRANSFER_SRC | TRANSFER_DST — TRANSFER_DST for the clear, TRANSFER_SRC for the
  oracle's copy — and `GENERAL` for life: written as storage, sampled and copied as `GENERAL`, one
  layout and nothing to track), two sets a slot (base and restored) from its own pool with
  `tagpu_vk_chain_dsl()`, written in the slot's `prepare` before their first use in that command
  buffer, and a host-visible reducer buffer a slot: the four counters' 16 bytes, and in the
  terrain's the engine's table as 256 words at `CNT_PALOFF` 256 after them (`CNT_BYTES`, 1 280
  bytes; 256 because the specification caps `minStorageBufferOffsetAlignment` at 256).
- **The set's bindings**: 0 the atlas's level 0, `SHADER_READ_ONLY_OPTIMAL`; 1..5 one storage view a
  chain level; 6 the counters, four uints, the check mode's two pairs; 7 table form 1's source
  rects, two uints a cell, or table form 2's 256 palette words. The terrain's base chain names its
  palette words at 7, its restored chain the counters, which the plain grid form never reads.
- `tagpu_vk_chain_record` records one reduction: **range** mode (cells `first .. first+count−1`,
  row-major over `cols`, one dispatch of up to 1 024 workgroups along x), **list** mode (`count`
  cells `x | y << 16`, 24 a push), table form 1 (range mode only: each cell's source rect and
  valid size from binding 7; the feature frames), table form 2 (the grid's cells over an R8 atlas
  of palette indices, each texel's colour `Src.r[k]`, `R | G << 8 | B << 16`, alpha 255 — the entry
  `tagpu_pal_expand` gives index `k`; the terrain's base atlas), and `check` 1 or 2 to compare
  instead of write. `tagpu_vk_chain_clear`
  empties a chain, all five levels of every layer, and `tagpu_vk_chain_begin` takes a fresh
  chain out of `UNDEFINED` over every layer too. A dispatch reduces one layer: the set names a
  2D view of one source layer and storage views of that layer's levels, which is how the
  terrain's paged chains reduce a page a dispatch ([terrain & depth](../terrain-depth.html) §7.1).
- The seam calls `tagpu_vk_chain_down` and `tagpu_vkw_chain_down` after every pass's `_down`: a
  set may not be written once its layout is gone. Both calls run on the live device behind the
  seam's `vkDeviceWaitIdle`, and the next device is asked again.

**The shader** (`TAGPU_CHAIN_REDUCE_CS`, 8 × 8 invocations, one workgroup a cell; push constants
128 bytes, Vulkan's guaranteed minimum: `first, count, list, cols, pitch, border, check, table,
cell[24]`). Each invocation reads its 4 × 4 block of level 0, writes its four level-1 texels and its
level-2 texel, and leaves its level-2 sums in shared memory; invocations x, y < 4 write level 3 from
those, x, y < 2 level 4 and (0, 0) level 5, a barrier between. A sum of sums is the sum over the
union, so every level is the level-0 bytes reduced once. The sums are exact uints and the divisions
integer, never float: a driver may divide floats through the reciprocal, and the restorer measured
a float floor-divide off by one on an AMD driver. A texel reads back as `round(v·255)` and is
written as `(k + 0.25)/255`, which stores `k` under a truncating and a rounding conversion alike.

- **The bound.** A workgroup reads only its own cell's 32 × 32 interior — in the table form only
  the `tw × th` of it its tile covers, so no texel of another frame or of a frame's border — and
  writes only its own cell's block at each level, so no tile is mixed with another and no two
  workgroups write one texel. In table form 2 the word it reads is `round(r · 255)` of an R8 texel,
  at most 255, inside the 256 words the caller binds. A workgroup past `count` returns whole; `wg` is uniform across it, so
  every `barrier()` stays in uniform control flow. A level texel whose block holds no valid texel
  is written 0, and nothing samples it.
- **The C mirror** is `tagpu_chain_ref`, edit both or neither. `tools/replay/chain_test.py` builds it
  with `tools/replay/chain_test.c` natively and holds it to an emulation of the shader's own order
  of work on random tiles (opaque, transparent, keyed, clipped), with the two lookups and the level
  rule.

**The GPU ordering** (the comment above `tagpu_vk_chain_begin`). Everything is on the seam's one
queue, in the frame's command buffer, before `vkCmdBeginRenderPass`, inside a world pass's
`prepare`: after the fog upload, and before the restorer's slice, which the seam records last of
`prepare`.

- **`begin`**: one global memory barrier, TRANSFER | COMPUTE | FRAGMENT (TRANSFER_WRITE |
  SHADER_WRITE) → TRANSFER | COMPUTE (TRANSFER_WRITE | SHADER_READ | SHADER_WRITE), plus
  `UNDEFINED` → `GENERAL` for each chain never laid out. A barrier's first scope is every command
  submitted earlier on the queue, so it orders: the base atlas's banded upload, and an in-frame copy
  or a repack's move earlier in this buffer, whose last barrier leaves the image for FRAGMENT, which
  this one's first scope includes (RAW on the source); every earlier OUT of the restorer into a
  restored atlas or the feature twin (RAW); every earlier draw that sampled a chain (WAR); every
  earlier reduction, clear and oracle copy of a chain (WAW, and WAR for the copy).
- **A clear** sits between barriers of its own: COMPUTE | FRAGMENT | TRANSFER → TRANSFER before it,
  TRANSFER_WRITE → COMPUTE and FRAGMENT after it, in `GENERAL`.
- **No barrier between one frame's dispatches**: they write disjoint cells and read only the
  atlases' level 0, which nothing writes between them.
- **`end`**: COMPUTE (SHADER_WRITE) → FRAGMENT | COMPUTE (SHADER_READ | SHADER_WRITE). It makes the
  chains visible to the frame's draw. Its COMPUTE destination is the execution dependency that
  orders the reductions' reads of a restored atlas before the restorer's OUT later in the frame
  (WAR). Its FRAGMENT destination is what orders the reductions' reads of a base atlas or the
  feature twin before a later re-upload (`tagpu_vk_stage.c` `barrier_in`) or a later repack's move
  (`move_record`), both of whose barriers wait on FRAGMENT: **that WAR rests on chaining**, because
  a compute stage is not logically earlier than FRAGMENT, and without `end`'s FRAGMENT destination
  those barriers would not cover it.
- **The feature pass's source rects** are a shared buffer copied before `begin` behind barriers of
  its own: COMPUTE | TRANSFER → TRANSFER before the copy (every earlier reduction's read of it and
  copy into it), TRANSFER → COMPUTE after it (`fchain_upload`). Its per-slot tables are sampled,
  never reduced.
- **The oracle**: `tagpu_vk_chain_check_begin` follows the counters' `vkCmdFillBuffer` and this
  frame's `end`, making the fill and every chain write visible to the check dispatches and the
  copies; `tagpu_vk_chain_check_end` makes the counters and the copies visible to the host at the
  slot's next `prepare`, and repeats `end`'s two execution dependencies for the check's own reads
  of the atlases.

**The oracle** (`tagpu_chaincheck.on`). The seam reads the lever every 120 frames
(`tagpu_vk_chaincheck_armed`, `tagpu_vk.c`), so the wiki's instances, pointed at
`tagpu_wikiworld.c`'s 0, never run it. Each pass runs it every 120 frames on a slot whose previous
check has been read, of a chain current once the frame's work is recorded:

- **GPU self-consistency**: a check-mode dispatch over every cell compares what the chain holds
  with what the reduction would write and counts the mismatched texels, with the cells seen beside
  them — pair 1 the base chain, pair 2 the restored (terrain) or twin (features) chain. It catches a
  stale chain: a missed key, a missed clear, a map change.
- **The GPU's arithmetic against C**: 16 base cells, `c_j = j · cells / 16`, every level, are copied
  out (21 824 bytes, a host-visible buffer that exists only while the lever does) and compared with
  `tagpu_chain_ref` over the hand-over's level-0 bytes expanded through its palette
  (`tagpu_pal_expand`), as the features' upload and the terrain's table form 2 expand them — only
  while the atlas, the palette and, for the features, the allocation are still the ones reduced
  from (`skipped` otherwise).
- The lines and what must read 0: the `ta-drive` skill's `references/levers.md`, *The heartbeats*.
  The restored chain mirrors the restored atlas's level 0 on every frame the atlas is a picture,
  across a restore job made again on the same request too (`tagpu_chain_rest_step`: the chain is
  kept until the new job's first OUT clears level 0, and that paint is reduced whole), so the
  terrain's `rest gpu-differ` reads 0 across a restart; the check covers the kept window.

**Cost.**

- **Device-local memory**: a terrain chain is 29.5 % of an RGBA8 atlas on its grid (341 texels a
  1 156-texel cell): 7.0 MB for Two Continents' base, 89 MB for 6P Wild Hunt's 65,029 tiles, about
  57 MiB for Two Continents' neighbourhood atlas, the restored one asked of the restorer's memory
  rule (D10) before it is made. The feature chains are fixed: 2 × 11.2 MB, plus a
  64 KB source-rect buffer and a 64 KB table a slot.
- **Mapped memory**: a host-visible reducer buffer a slot in each pass that has the chains up
  (16 bytes in the feature pass, 1 280 in the terrain's), mapped for the slot's life, and the
  oracle's 21 824-byte copy a slot only while the lever exists. The terrain writes its table words
  in the slot's `prepare`, after the slot's fence, so no submitted reduction still reads them. The feature table and rects go through the slot's existing bounded
  staging (`tagpu_vk_stage_take`), so they add no mapping.
- **Heap and statics**: the terrain's place → key map (`s_nbAt`, 4 B a key, 175 KB on Two
  Continents' 43 658 keys) and its list of cells for a slice's pushes; the feature allocation's two
  64 KB static tables, in each of the two instances.
- **GPU time**: a whole reduction reads each cell's 1 024 level-0 texels once; the base chain is
  reduced once per map and palette move, the neighbourhood ledger only the keys a slice painted,
  the feature chains in the frames a map's features are first seen and while the twin is painted.
  Not measured yet: the `vk: VA` line, the render-thread frame time and the reductions' GPU time
  (the mega map plan's open checks).
