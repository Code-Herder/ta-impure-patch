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
remaps a lit face through `PALETTE.SHD` and Impure scales it. Ground shadows stay on. A structure
under construction is created as the engine's builder creates one, so its script's `Create` sees a
build in progress ([scenario format](../scenario-format.html)). `--floor` plays GDI against
GDI: **0 of 1771 stock subjects differ by one pixel** [MEASURED 2026-12-11], so whatever a run
shows is the renderers' own.

| state | what | pictures a unit |
|---|---|---|
| `idle` | standing | a mobile unit at headings 30, 120, 210 and 300, a structure at 0 |
| `build` | a structure under construction | 25, 50 and 75 % |
| `hurt` | selected, at half health, with its bar | 1 |
| `wreck` | its wreck, and what that breaks into | 1 each |

A mobile unit under construction is not photographed: the engine draws one only in its factory.

**Which units.** Each side's commander and everything its build menus lead to, as the in-game
wiki's tech tree walks them (`roster.buildable`). The rest are listed by the run and left out:
types with no menu (some have no script, and making one ends the game, [cob](../engine/cob.html)),
and those only an AI builds, which a player does meet.

**The scores**, of everything in a subject's box that is not flat ground:

- *outline*: the part only one renderer drew, with nothing of the other's within a pixel. Limit 1 %.
- *colour*: the part both drew in colours nothing like each other (60 of 255 in a channel, against
  every pixel within one). Limit 8 %, **a placeholder**: what the two renderers' texture sampling
  alone costs is not settled.

A subject both renderers draw nothing of is noted, not failed (a dragon's tooth becomes a map
feature when it is made), and so is a picture that reaches its box's edge. More than 20 pixels where
nothing stands fail the screen. `--accept` writes a run's scores over the limits to
`tools/rendercheck/accepted/<mod>.tsv`, and a later run fails only what got worse: read the report
first. None is accepted yet.

## What the pilot found

Stock and Escalation, 2026-12-12, shading off, in 348 s with `--jobs 8 --parts 3` on the
reference setup; failing subjects of those photographed:

| | `idle` | `build` | `hurt` | `wreck` |
|---|---|---|---|---|
| stock | 3 of 707 | 52 of 357 | 4 of 266 | 66 of 361 |
| Escalation | 23 of 1555 | 67 of 593 | 198 of 536 | 20 of 732 |

The differences seen, none of them fixed:

- **A building a quarter built**: the engine draws fewer of the wire's lines than Impure, which
  draws them all. Every `build` failure but two is at 25 %; 50 and 75 % pass.
- **The selection box is missing** once 256 unit types have been selected in one game
  (`selbox_aabb`'s table, `tagpu_native.c`): most of Escalation's `hurt` failures, all on the sheet
  of 466 units, and beyond what a game reaches.
- **A stock wreck's colour**: 63 of stock's 66 `wreck` failures, by about 9 %. Not traced; the
  Shading option is off in both, so it is not the faces' lighting the option controls.
- **A wreck's rubble** differs in single texture pixels; Escalation's `corhlt_dead1` has a face the
  engine paints black and Impure leaves out.
- Cause not looked for: the colour of some structures (ARMZIG, ARMFORGE, CORVAULT, CORECS,
  Escalation's ALL_L2 and ALL_L3), parts the engine cuts off (ARMNUKEBOMBER's wing tips,
  Escalation's), and CORSPY.

## Limits

- No motion, no weapons, no shields, no factory at work, no Classic++, no fog, no slope: four
  still states on flat ground.
- A game that crashes or is refused its GPU memory loses its whole mod; the run says so and exits 1.
