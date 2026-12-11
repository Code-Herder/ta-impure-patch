# The render check (rendercheck)

## Summary

`tools/rendercheck/rendercheck.py` draws every unit a player can build, in every mod, on Impure's
renderer and on the engine's own (GDI, the ground truth), and compares the pictures. It is for
before a release and after any change to the unit pass. `python tools/rendercheck/rendercheck.py
run escalation` plays one mod, no name plays the six, `judge DIR` scores an earlier run's pictures
again. `DIR/report.html` shows what fails, worst first: the engine's picture, Impure's, and where
they differ. The exit status is 1 when a subject fails or a mod could not be judged.

## What is compared

Each mod is played twice on a generated map: land of one palette green, sea of one palette blue,
perfectly flat, no features. The units stand at the same places, with the same random numbers
(`tagpu_seeds.on`), the world held at the same tick, Impure in Classic. `--floor` plays GDI against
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

Stock and Escalation, 2026-12-11; failing subjects of those photographed:

| | `idle` | `build` | `hurt` | `wreck` |
|---|---|---|---|---|
| stock | 15 of 707 | 268 of 357 | 22 of 266 | 136 of 361 |
| Escalation | 32 of 1555 | 484 of 593 | 272 of 536 | 201 of 732 |

The differences seen, none of them fixed:

- **A building under construction**: the engine casts its shadow and draws fewer of the wire's
  lines; Impure casts none and draws them all.
- **The selection box is missing** once 256 unit types have been selected in one game
  (`selbox_aabb`'s table, `tagpu_native.c`): most of Escalation's `hurt` failures, and beyond what a
  game reaches.
- **A wreck's rubble** differs in single texture pixels; Escalation's `corhlt_dead1` has a face the
  engine paints black and Impure leaves out.
- Cause not looked for: the colour of some structures (CORFRAD, ARMFORGE, ARMZIG, CORSOLAR, ARMASON),
  parts the engine cuts off (CORAMPH's foot, ARMNUKEBOMBER's wing tips, both Escalation's), and the
  glow round Escalation's commanders, larger and smoother on Impure.

## Limits

- No motion, no weapons, no shields, no factory at work, no Classic++, no fog, no slope: four
  still states on flat ground.
- A game that crashes or is refused its GPU memory loses its whole mod; the run says so and exits 1.
