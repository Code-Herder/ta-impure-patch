# The render check (rendercheck)

## Summary

`tools/rendercheck/rendercheck.py` draws every unit a player can build, in every mod, on Impure's
renderer and on the engine's own (GDI, the ground truth), and compares the pictures. It is for
before a release and after any change to the unit pass. `python tools/rendercheck/rendercheck.py
run escalation` plays one mod, no name plays the six, `judge DIR` scores an earlier run's pictures
again. `DIR/report.html` shows what fails, worst first: the engine's picture, Impure's, and where
they differ. The exit status is 1 when a subject fails or a mod could not be judged.

**How it plays.** Each renderer's sheets (one scenario each, up to 28 screens) are shared among
`--parts` games, 3 by default, the same way for both renderers (`lane.share`: the dearest sheet first,
to the game least loaded), and `--jobs` games play at once, 8 by default, inside the run lock. A
picture is a camera move, one peek, a wait and the window's capture, all in the harness's own
process (tacli as a module, `lane.api`): in a test launch the DLL answers a peek and a scenario at
the next visit of its trigger family, 16 ms, instead of one visit in 15 and in 5.

**The picture is of the camera it was taken for.** The peek reads the camera and the engine's flip
count (`@flips`) at one flip F; the harness then waits until the renderer reports a later flip handed
to the display (`@shown`, `inc/tagpu_shown.h`). The window is not the game thread's state: Vulkan
presents a few frames behind the engine, through a swapchain of several images, so a capture taken
once the camera reads right can still show the previous screen. Vulkan counts a flip as shown once
the image it was presented from has been released by the presentation engine, which the fence of the
next acquire's submission proves; GDI once its copy of the primary has been flushed to the X server.
That much is ordered by construction. The X server's own processing of that hand-over, before
`import`'s read over another connection, is ordered by timing alone (the header says why it holds).

## What is compared

Each mod is played twice on a generated map: land of one palette green, sea of one palette blue,
perfectly flat, no features. The units stand at the same places, with the same random numbers
(`tagpu_seeds.on`), the world held at the same tick, Impure in Classic. The engine's **Shading
option is off in both** (`shading=off`, written into each lane's `impure.cfg`, and the lane refuses
to play if the store's push left bit 5 set): a structure's faces are compared unshaded, as the engine
remaps a lit face through `PALETTE.SHD` and Impure scales it. Ground shadows stay on, except in the
`frame` state's games (below; the lane refuses to play if the store's push left the shadow bits
`0x1C` other than its state wants). **Neither side
antialiases** (`antialias=off`, `ss=1`; the lane refuses to play if bit 1 is set or Impure read
another `ss`): the engine bakes a structure or a 3D wreck at 2× into a scratch filled with its key, palette
1, dark red, and halves it through its 8-bit blend table (`0x4B95A0`), so a hole averaged with a
texel beside it becomes a colour that is not the key, a red fringe, where Impure's supersampling blends with the ground in 32 bits. A heap, all
chips and holes, is fringed nearly everywhere. A structure
under construction is created as the engine's builder creates one, so its script's `Create` sees a
build in progress ([scenario format](../scenario-format.html)). `--floor` plays GDI against
GDI: **0 of 1771 stock subjects differ by one pixel** [MEASURED 2026-12-11], so whatever a run
shows is the renderers' own.

| state | what | pictures a unit |
|---|---|---|
| `idle` | standing | a mobile unit at headings 30, 120, 210 and 300, a structure at 0 |
| `build` | a structure under construction | 50 and 75 % |
| `frame` | a structure a quarter built, its wire alone, ground shadows off | 25 % |
| `hurt` | selected, at half health, with its bar | 1 |
| `wreck` | its wreck, and what that breaks into | 1 each |

A mobile unit under construction is not photographed: the engine draws one only in its factory.

**Why `frame` has no ground shadow.** A quarter built, the engine has erased the whole model, and it
still cuts the whole model's outline out of the structure's ground shadow ([engine
render](../engine/render.html), *A unit under construction casts its whole model's shadow*). The
engine places a model's corners floored to whole pixels, each term apart (`sy = floor(-vz) -
(floor(vy) >> 1)`, [build-state](../build-state.html) §5); Impure places them where they project. So
a flat edge can stand a row apart: on a finished model that row is a colour difference within the
limit, and on an erased one it is a row of shadow on bare ground, an outline difference. MEASURED
on the 17 stock buildings that failed a quarter built with the shadow on: 533 of their 847
differing pixels were that shadow. Impure keeps the exact positions, so the state that shows only
the wire is photographed without the shadow, and `build` at 50 and 75 % keeps it. The states with
the shadow and those without play in games of their own (`lane.games`): the option is the
engine's, set when a game starts.

**Which units.** Each side's commander and everything its build menus lead to, as the in-game
wiki's tech tree walks them (`roster.buildable`). The rest are listed by the run and left out:
types with no menu (some have no script, and making one ends the game, [cob](../engine/cob.html)),
and those only an AI builds, which a player does meet.

**The scores**, of everything in a subject's box that is not flat ground:

- *outline*: the part only one renderer drew, with nothing of the other's within a pixel. Limit 1 %.
- *colour*: the part both drew in colours nothing like each other (60 of 255 in a channel, against
  every pixel within one). Limit 8 %, **a placeholder**: what the two renderers' texture sampling
  alone costs is not settled.

A score over its limit fails only past `judge.FEW` pixels as well (6): on a box a few pixels across,
one pixel is a percent. In the 2026-12-12 runs the outline of a difference with no cause reached 4
pixels (small heaps) and the fewest a real one had was 9 (a wire's line).

A subject both renderers draw nothing of is noted, not failed (a dragon's tooth becomes a map
feature when it is made), and so is a picture that reaches its box's edge. Where nothing stands, a
screen fails past 20 pixels that one renderer draws with nothing of the other's within a pixel:
what both draw there is no difference between them. `--accept` writes a run's scores over the limits to
`tools/rendercheck/accepted/<mod>.tsv`, and a later run fails only what got worse: read the report
first. None is accepted yet.

## What the pilot found

Stock and Escalation, 2026-12-12, shading and antialiasing off, `--jobs 8 --parts 3` on the
reference setup (stock alone in 224 s); Escalation's `idle` and `hurt` again on 2026-12-13, after
new units' COB statics start at zero, and both mods' `hurt` and `wreck` after explosion flashes
went through the engine's light table, and both mods' `build` and `frame` once the quarter-built
pictures had a state of their own and the wire's hiding compared whole heights (stock's `idle`
and `wreck` again then, unchanged); failing subjects of those photographed:

| | `idle` | `build` | `frame` | `hurt` | `wreck` |
|---|---|---|---|---|---|
| stock | 0 of 707 | 0 of 238 | 12 of 119 | 0 of 266 | 0 of 361 |
| Escalation | 0 of 1553 | 0 of 394 | 26 of 197 | 0 of 536 | 2 of 732 |

The differences seen:

- **A building a quarter built** (`frame`, 2026-12-13): wire pixels one renderer draws and the
  other does not, every failure an outline score between 1 and 6 %. The wire's hiding compares
  the engine's whole heights ([build state](../build-state.html) §8), which took ARMAP's centre
  line, CORSILO's and CORFMD's away (stock's wire pixels drawn by Impure alone 401 → 294 over the
  failing subjects, those drawn by the engine alone 89 → 98). What is left is of two kinds: rows
  where an edge and the face behind it stand within one height of each other and the engine's
  integer walk and Impure's sampled one part differently — CORGANT's inner tubes, dotted in the
  engine, are dotted at other rows here — and two whole lines on ARMALAB (72 pixels) that the
  engine hides and Impure draws, whose cause is not found: setting the face lowering to nothing
  leaves them. The same lines stand at 50 and 75 % as colour differences within the limit.
- **Two Escalation heaps** (`corspy_heap`, `armflea_heap`): colour 8.3 %, ten single texture pixels
  of a heap about 120 across; stock's same heaps score 7.4 % and pass.
- **A glow round four Escalation units in `hurt`** (ARMCOM, CORCOM, XOMNI, XHACK; 14 to 29 % of
  outline), dithered on GDI and smooth on Impure, until explosion flashes went through the
  engine's light table ([effects](../effects.html) §7.5). It is the flash of an explosion at the
  unit's creation — the commanders' Create script explodes `flip` three times, XOMNI and XHACK
  self-destruct at once — which `hurt` photographs eight ticks in and `idle` after it has gone.
  Now 0.00 % outline on all four. Where the flash covers a selected unit, GDI draws the selection
  box over it and Impure under it (colour 1.5 % on ARMCOM, a pass).
- **ARMFSCAR's and ARMNUKEBOMBER's wings** opened in one renderer's picture and not the other's
  until new units' COB statics were zeroed ([cob](../modules/cob-compat.html)): their first
  SmokeUnit pass branched on a dead unit's leftover statics. Both now rest folded in both.
- **Not reachable here**: two cases where a unit's composite differs from GDI after a builder
  finishes it, accepted ([units](../modules/units.html), *animated faces*). The check never
  finishes a build.

## Limits

- No motion, no weapons, no shields, no factory at work, no Classic++, no fog, no slope: four
  still states on flat ground.
- A game that crashes or is refused its GPU memory loses its whole mod; the run says so and exits 1.
