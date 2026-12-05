# The unit update: speed plan

What the simulation's per-unit work costs in a large battle, the options for making it cheaper, and
the order they are taken in. The picture of the loop and of its memory, today and under each option,
is the authored page [Unit update redesign](unit-update-redesign.html). The zoomed-out frame's own
list is [Zoomed-out speed](zoom-out-speed-plan.md); its item 6 is where this plan starts.

## What a unit's turn is

The unit tick `0x48AD30` walks each seat's block of unit records in slot order, 0x118 bytes a record,
and gives every live unit its whole turn before the next one starts ([map](engine/map.md), *The unit
tick's turns*):

| step | where | what it reads beyond the record |
|---|---|---|
| upkeep `0x437910` | `0x48ADC4` | wind, for a generator |
| aiming and firing `0x49E1A0` | `0x48ADDA`, seats of type 1 and 2 | the target's record, the unit's scripts for a piece position |
| the script slice | `0x48ADDF` | the unit's script state (Impure's VM) |
| countdowns, the 30-tick and 8-tick checks | `0x48ADF0` on | nothing |
| the order runs `0x43B7C0`, `0x43BAD0` | `0x48AF98`, `0x48AF9E`, seats of type 1 and 2 | the order object `*(unit+0x5C)`; an idle unit's Standby order asks for the enemies in range |
| the movement pass `0x43DD20` | `0x48AFAA`, a unit with a mover | the mover `*(unit+0)`, the plot grid's blocking words |
| the position fit `0x48A870` | `0x48AFB0` | plot-cell heights |
| the pending-death reaper | `0x48AFD1` | the unit's script, the wreck |

A seat's type is its controller, record `+0x73`: 1 a person here, 2 a computer player here, 3 a
remote player, whose units get the turn without orders or movement.

The turn order is a rule of the game: an earlier slot wins a contested footprint cell, a unit made
during a turn gets its own turn in the same tick, and every draw of the one random stream
`0x4B6C30` is made in turn order.

## What it costs

MEASURED 2026-12-04 with `tools/taprof` (the `ta-profile` skill), stacks on, the 13 500-unit battle
(`tools/battle13k.py`'s scenario) at 1080p in the scenario's own view, one game on each machine, two
60 s captures: *busy* from about 12 700 units alive falling to about 8 000, *later* from there to
7 000 (the reference setup) and 7 600 (Windows). The reference setup under Wine, and the Windows test machine. ms a tick:

| | reference, busy | reference, later | Windows, busy | Windows, later |
|---|---|---|---|---|
| the game thread | 20.4 | 15.1 | 39.1 | 33.3 |
| the step `0x495490` | 13.3 | 9.2 | 33.2 | 22.1 |
| **the unit tick** | **9.4** | **6.6** | **18.7** | **11.7** |
| the players phase `0x464F80` | 2.9 | 2.2 | 11.9 | 9.4 |
| ticks a second | 30 | 30 | 25.6 | 30 |

The unit tick by step, ms a tick:

| step | reference, busy | reference, later | Windows, busy | Windows, later |
|---|---|---|---|---|
| the movement pass | 2.85 | 1.74 | 3.90 | 2.02 |
| the script slice | 2.42 | 2.18 | 5.56 | 3.85 |
| aiming and firing | 1.60 | 0.55 | 3.08 | 0.94 |
| the position fit | 0.67 | 0.42 | 0.92 | 0.55 |
| an idle unit's target search | 0.38 | 0.51 | 1.04 | 1.63 |
| deaths | 0.33 | 0.07 | 0.93 | 0.18 |
| the rest | 1.16 | 1.08 | 3.3 | 2.5 |

About 0.9 µs a live unit a tick on the reference setup, about twice that on the Windows machine.

The functions that stand out across the whole game thread (self time, ms a tick, busy / later):

| function | reference | Windows | where |
|---|---|---|---|
| the candidates in range, `cand_walk` | 2.3 / 1.9 | 8.4 / 7.3 | the players phase's weapon target scan `0x4089A0` (7.1 / 5.6 on Windows), the unit tick's idle target search (1.2 / 1.7) |
| the blocked rectangle `0x47DFC0` | 1.25 / 0.62 | 2.9 / 1.1 | the movement pass, the pathfinder |
| code outside every module, in the unit tick | 1.6 / 0.9 | 1.4 / 0.9 | on the reference setup 1.3 of the busy 1.6 is the generated paths `hyp_fast` and the piece rotation `0x4B70E0` call, at a handful of instructions; which instructions is not established |

What the captures do not say: 35 to 39 % of the reference captures' samples lie outside the step by
the stack walk; most of that is the frame's own work, but some is simulation work the walk could not
place (0.95 ms a tick of `cand_walk`, busy), so the phase totals are lower bounds; the
script slice is reached through a stub and shows as `unit_slice` under the step with no unit-tick
frame, and is counted in the unit tick here; one game a machine, and the battle does not play the
same twice. The captures and the scripts that made them are local, in the main checkout's
`.data/prof/2026-12-04-unit-tick/`.

The battle has all ten seats on one machine, so the weapon target scan runs for ten seats a tick. A
skirmish against nine computer players looks like this; in a network game a machine scans for its
own seats only.

## The options

Five, in two classes. The first four leave every result as it is; the fifth changes the game's
rules and needs every player on the same build.

1. **Active sets.** A unit that is idle and standing still skips the order runs, the movement pass
   and the position fit; an order, a hit, a push or a due timer wakes it. Exact only where a skipped
   step is proven to write nothing and draw nothing for that unit. Impure's script VM already does
   this for scripts. Not measured: how many units of a battle are idle.
2. **Slot-ordered pools.** Movers and order objects allocated in slot order, so the walk reads them
   in sequence. One copy of the data; the work is the lifetime, every create and free through the
   pool. Movers are made once a unit; order objects are made and freed all the time.
3. **Hot-field mirrors.** A packed copy of the fields a step reads. Heights alone are 1 byte a cell,
   0.71 MB for the battle's map against the grid's 9.7 MB, and laid out in 8x8 blocks a small square
   around a unit is one to four cache lines. Every engine write to a mirrored field has to reach the
   copy, so heights, which the notes show written at load only, are the easy case and the blocking
   word is the hard one.
4. **The frame's work off the game thread.** The piece-pose rotation and the hover pick are not
   simulation and run on its thread.
5. **Serial phases.** All aims, then all scripts, then all orders, then all movement. It needs
   random numbers that do not depend on order (a hash of seed, tick, unit, purpose and draw index in
   place of the one stream) and an effects queue applied in slot order; the recorder and the coarse
   simulator follow the new order. A phase reads a snapshot, so a packed array for it is built once a
   tick with no writer to hook, and a phase's units can be visited in any order, by map position for
   one. It is the step before running a phase on several cores.

An entity-component layout is where 1 to 3 and 5 lead and cannot be adopted whole: the engine reads
the unit record at fixed offsets everywhere, so the components are side arrays keyed by slot. State
Impure owns is a component with one copy; a copy of an engine field is a mirror with the rule above.

Splitting the units by seat or by map region and running the groups on several cores needs the same
port of the engine's movement and order code as phases do and gives less: a network game has one
seat a machine, and a large battle is one clump.

## The target search first

`cand_walk` (`tagpu_weapons.c`, in place of the engine's `0x40AD80`) answers which enemies a seat
sees within a radius of a point: it walks the whole of the seat's list of seen enemies and reads x
`+0x6A`, z `+0x72` and, for one in range, the status `+0x110` of each. The caller draws the random
stream over the list, so its members and their order are simulation state. It is the largest single
function on both machines, and on the Windows machine it is what takes the busy battle under 30
ticks a second.

**What it is asked** (MEASURED 2026-12-05, the same battle on the reference setup, counted in the
function over 3 750 ticks, 12 700 units alive falling to 6 700):

| | the weapon scan (players phase) | an idle unit's search (unit tick) |
|---|---|---|
| requests a tick | 150 to 190 (100 in the first 150 ticks) | 133 in the first 300 ticks, then 10 to 48 |
| units a request walks | 11 000 falling to 5 300 | the same lists |
| distance tests a tick | 0.8 to 1.8 million | 1.5 million in the first 300 ticks, then 0.1 to 0.25 million |
| tests that find a unit in range | 0.7 % falling to 0.01 % | the same order |
| requests that return nothing | 37 % rising to 92 % | 26 % rising to 97 % |
| mean radius, world units | 490 to 610 | 310 to 410 |

A scan call makes 16 to 19 requests on average, 60 at most, all over one seat's list; 8 to 13 % of
a scan's requests repeat the point of the one before. The battle's map is 20 512 by 9 344 world
units, so a request's circle covers about half a percent of it.

**The scan's columns** (built, `tagpu_weapons.c`): nothing the weapon scan `0x4089A0` reaches moves a
unit or changes a seat's list ([orders](engine/orders.md), *Everything one call reaches*), so inside
one scan call the first request reads the whole-unit x and z of every listed unit into two columns of
16-bit words, and that request and the later ones pass over the units the columns rule out, eight a
step, and test the rest from their records as before. The list is the engine's: under
`tagpu_candverify.on` 791 062 requests of the battle were made by the engine's own function as well,
and none differed.
An idle unit's search is outside a scan call, where units move between two requests, and walks the
records as before.

MEASURED 2026-12-05 against the 2026-12-04 captures above, the same battle, windows and machines, one
game each (ms a tick, busy / later):

| | reference, before | reference, columns | Windows, before | Windows, columns |
|---|---|---|---|---|
| the candidates in range, self time | 2.3 / 1.9 | 0.74 / 0.68 | 8.4 / 7.3 | 2.0 / 2.0 |
| the players phase | 2.9 / 2.2 | 2.0 / 1.6 | 11.9 / 9.4 | 5.5 / 4.2 |
| the step | 13.3 / 9.2 | 12.1 / 8.0 | 33.2 / 22.1 | 24.9 / 15.5 |
| the game thread | 20.4 / 15.1 | 18.5 / 13.3 | 39.1 / 33.3 | 35.1 / 33.3 |
| ticks a second | 30 / 30 | 30 / 30 | 25.6 / 30 | 28.5 / 30 |

The Windows machine's game thread is busy all of both windows, with frames when not with ticks, so
its ms a tick is the wall time and reads 33.3 wherever the game holds 30 ticks a second; the step's
row is the cost there. What is left of the function, 0.6 ms a tick on the reference setup and 1.6 to
1.7 on Windows, is the idle search's walks of the records and the ten readings of the columns a tick.

Two ways to take it further:

- **The idle search**: its requests come from the unit tick, between other units' moves, so columns
  for it have to be kept current at every store of a position: the placement `0x43D6D0`, the
  set-position `0x48A9F0`, the `0x2C` receiver, the create and the saved game's restore
  ([units](engine/units.md), *What moves a unit*), and Impure's own writers of unit records. That
  is a mirror of an engine field, with new engine sites and a rule for the recorder's restores.
- **A grid** that names the enemies near the point, checked against current positions and put back
  in list order: over 99 % of the tests are of units outside the circle, and most requests return
  nothing. It needs the same current positions as the idle search does.

## After it

The idle count (option 1's size), the mover pool, the heights mirror in blocks, then the frame's
work. Serial phases are taken up only if what is left after those still asks for it.
