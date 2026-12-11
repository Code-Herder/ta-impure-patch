# Build scatter: building where your own units stand (plan)

A building can be placed on ground the player's own units stand on, and when the builder gets there
they move out of its way. Inspired by TADR's *construction kickout*, and built on a different
footing: a manager that owns the moves it gives, in the manner of [the factory guard's
coordinator](factory-guard-plan.html). The module as built is [build scatter](modules/build-scatter.html).

## What TADR does, and what this does differently

TADR's `ConstructionKickout`
([source](https://github.com/tanvanman/TADR/blob/dcff5ddeb6bd1030e3f452c0f16e5f005850f62f/src/DDraw/ConstructionKickout.cpp))
hooks the same refused branch of MobileBuild, `0x403CD0`, and its VTOL twin `0x41400D`. Inside the
builder's order handler it finds the local player's units on the footprint and rewrites the order
list of each -- all but a unit moving to a point off the footprint, and a builder working alone on
a young frame -- to a move in a direction drawn from `rand()` (or to the side of its attack target),
out to a distance scaled by the footprint. It doubles the abandon's count (`0x403D05`, `0x414046`, 10 → 20)
for every builder, lets the cursor through with a sentinel written into the cursor's `push 0`
(`0x4198C3`) and a hook on the yard test's occupant compare `0x47D554`, and colours the square by
rewriting a code byte of the draw (`0x469E7F`) from inside the test.

| TADR | here |
|---|---|
| order lists rewritten from inside the builder's running order handler, while the controller walks a list ([the port's evidence](tadr-port/sim-fixes-evidence.html) records a crash of TADR's own that this re-entry caused: a cancelled build order's destructor ran its handler inside the outer one) | the handler's stub writes the module's own table; the moves are given after the unit tick, through the root a click uses |
| a unit attacking, guarding or building on the footprint is moved, its order replaced | idle units only (decision 1) |
| a random direction: not repeatable, and the place may be taken, unreachable or another site | the nearest place the unit's class can reach and stand on, clear of structures, sites and the places given to the others; no random draw, so a recording replays it |
| a move the player gives onto the footprint is replaced at the builder's next test | a row per move, by value; a player's order frees the row and runs to its end, and the unit is moved again only once it stands idle on a refused site |
| the abandon delayed for every builder, blocked by anything | a refusal does not count only while units are in fact getting off the site |
| a code byte rewritten per test for the colour | a byte in the frame packet |

## The owner's decisions (2026-11-19)

1. **The first landing moves idle units only**: a unit whose order list is empty or holds the
   engine's own stand-by. There the move is exactly a player's click on an idle unit. A unit passing
   over the site leaves by itself; a unit standing on it under an order is a later landing.
   *Widened 2026-11-20 after the owner's first game* (a bunch of Jeffys read red): a unit standing
   still (120 ticks, two of the engine's retries) under a lone move the engine has failed counts as
   idle too. Stated to the owner as a
   widening of this decision when it was made.
2. **Placing under your own units is in**, with the **yellow square** for a site that will be cleared.
3. **Builders seated by the factory guard on a queued site are re-seated by the guard**: the scatter
   manager marks its site as taken ground for the guard's planner, so one manager orders a unit,
   never two.
4. **A player's order always wins.** A row owns the one move it gave, never the unit: an order
   given by hand to a unit that is moving off -- further out, or back onto the site -- replaces that
   move and ends the row. A unit that then stands idle on a site its builder is still refused on is
   moved again. *(The second sentence is the implementer's reading of "handled gracefully"; the
   alternative, leaving a hand-placed unit alone until the builder gives up, was stated and not
   chosen.)*
5. **A unit that dies while moving off, a builder that dies while waiting and a wreck left on the
   site are test cases, not hopes.** Rows name units by slot and birth and keep no address; every
   use is re-validated; the test group plays all three.
6. **Safe by construction**: no order list is touched from inside an order handler.

## The owner's decisions for landing 3 (2026-12-10)

Asked after the owner found the square red over a site where only their own units stood: any busy
unit on it refused the cursor.

7. **Every own ground unit on the site leaves the square yellow**, idle or busy. A busy unit must not
   stop a player from queuing a building. (Aircraft are not in this decision and stay a gap.)
8. **A busy unit is handled by what it is doing:**
   - **Working on a one-time job -- a builder building a structure, or helping a structure's frame --
     is waited for**: it is not moved, and its builder waits while that work goes on. *Implementer's
     reading, to state to the owner:* reclaiming, repairing and capturing are one-time work too, and
     the wait lasts while the work progresses (the frame's fraction rising), so a build that stalls
     for want of resources is abandoned as stock.
   - **Assisting a factory is moved aside**: a plant's production may never end. It keeps its guard
     of the plant.
   - **Any other busy unit steps aside and keeps its order**: a move is put in front of its list, as
     the engine puts a Paralyze in front (`0x489E49..0x489E97`), and its own order runs again once it
     has stepped off.
   - A unit crossing the site under a move of its own is left to leave, as today.
9. **The keep-out zone**: the site and a one-cell border, closed to the owner's other units **only
   while the scatter is active and the builder is ready to build** -- the builder has reached its site
   and been refused, and the scatter has moved or stepped aside one of the owner's units there. It
   closes when the frame stamps the ground, when the builder gives up or takes another order, or when
   the site's row lapses (`SITE_TTL`). The builder and the units assisting it may cross it when there
   is no way round. A site with nothing to scatter has no zone, so pathing elsewhere is stock.

### What the engine gives landing 3 (scouted 2026-12-10)

The scout's facts file is archived outside the repository (`.data/build-scatter-busy/scout-pathing.md`
in the main checkout); every fact below goes into the engine map with its landing.

- **Two gates keep a mover off ground, and the zone needs both.** The path search in play is
  Impure's (`ts_pf_search`, `tasim_path.c`); its cell read takes the movement class's map and a
  per-search patch rectangle (`TS_PFPATCH`, filled by `patch_of` in `tagpu_pathfind.c`), so a zone cell
  can read closed (code 0) for the owner's other units and open at a cost (code 1, +30 a step) for the
  builder and its helpers. The step test is the relink `0x43D6D0`'s call of the yard test
  `0x47DB70` at `0x43D912`, once a tick per unit whose footprint cell changes, with the unit in `esi`
  and the mover in `ebp`; a refusal holds the unit on its cell. The planner alone is not enough: a
  blocked mover re-plans only 60 ticks after its last search.
- **Nothing reserves a site before its frame.** MobileBuild's states 0 and 1 write only the node and
  the builder's goal; the frame's create `0x485F50` (called at `0x403D5B`) stamps slot A at
  `0x48610F`, in the same handler call as the test that passed, so a zone that holds until the stamp
  leaves no gap.
- **A put-first move costs the order under it its goal.** `0x43ACB0` leaves the old head untouched and
  the controller runs it at its saved state when the move ends, but the move's state 0 sets a new goal
  (`0x438930` → `0x44F2A0`), which posts `0x80` to the node whose goal it replaced (`0x44F2C6`). Guard,
  attack and stand-by take their order up cleanly; a lone move starts over 30 to 59 ticks later and a
  Shift-queued one is dropped; Patrol skips one point; **MobileBuild walking, HelpBuild and Reclaim
  take up their work from where they stand, with no range test** -- which decision 8 keeps out of the
  step-aside class by waiting for finite work and by taking a factory helper's HelpBuild node off before
  its guard is stepped aside, so the guard puts it back from within reach.
- **Where the builder stands**: MobileBuild's approach ends with the builder's footprint touching the
  site's; units helping a frame stand in an annulus around its centre out to their build distance;
  a guard of the builder, before the frame, near a point `(fx + target fx + 2)·16` from it.

## Landings

| | what | state |
|---|---|---|
| 1 | Idle units are moved off a refused site; the cursor accepts a site under them and draws it yellow; the test groups | built 2026-11-20 |
| 2 | The factory guard's seated builders on a site (decision 3), and scatter destinations kept off the guard's lanes and seats | built 2026-11-20 |
| 3a | The keep-out zone (decision 9): the site and a one-cell border closed to the owner's other units while its builder is refused there and the scatter has moved a unit off it | built 2026-12-10 |
| 3b | Units standing on the site under an order (decisions 7 and 8): the cursor yellow over every own ground unit, finite work waited for, a factory's helper and every other busy unit stepped aside with its order kept | built 2026-12-10 |

3a went first: without the zone, a unit that steps aside with its order kept is free to walk
straight back, and the zone already serves landing 1's idle moves.

## Landing 3 as built

The mechanism is the module note's (*Busy units*, *The keep-out zone*). What was decided while
building it:

- **The zone's plan gate is the search's own cell read**, not a write to the class maps: the maps
  are a cache any re-mark recomputes, and they serve every unit of a class. A query carries the open
  zones as rectangles (`TS_PFZONES`, 32 at most) and the cell read takes the least code; the
  scheduler fills them where it fills the patch, with the game thread waiting for its helpers.
- **The step gate is the relink's call `0x43D912`, redirected**: the only per-unit test of a step.
  The zone's own (the builder, a guard of the builder) are never refused there; in the search they
  pay the bad cell's +30 a step, so they cross only when the way round is longer.
- **The zone closes on the builder's head**, checked each step: no longer that product's MobileBuild
  at a point on the site, or a structure on the site's centre cell (the frame, stamped in the same
  call as the test that passed). A row that lapses closes it too.
- **The wait lasts as long as the job.** Decision 8's reading waited while the frame's fraction
  rose; the build waits instead while the same unit works at the same job (unit, action, and target
  or point -- not the node's `+0x36`, which a reclaim and a capture count their work in), with no
  bound of ours: every such job ends by the engine's rule, and a build
  stalled for resources keeps its builder waiting with it (the owner's choice, 2026-12-10, after a
  first cut bounded the wait at 120 refusals, which a large building outlasts). Only a run of
  different jobs is bounded, 20 jobs, for a patrolling builder that repairs one unit after another.
  A build of its own is waited for only on its frame: two builders each refused on the other's
  site would otherwise wait for each other for good.
- **The step aside is the engine's put-first**, through a new WORLDQ verb (`WQ_CMD_FIRST`) that
  makes the damage path's three calls; the coarse simulator's world refuses it (it has no busy units
  to step aside).
- **A factory helper is told by its next node**: a HelpBuild whose successor is a Follow_Ground of a
  structure. The help is removed by value and the move put in front of the guard.

### MEASURED 2026-12-10 (landing 3)

- **The zone** (`zonetest`, GDI; the wreck of `build-scatter-wreck.json` keeping site A, first cell
  57,470, refused; an ARMPW patrolling from x 700 to 1250 across it at z 7560, cells 472-473): with
  the zone open the patroller went round the zone's cells x 56..62, z 469..475 on every pass from
  tick 409, through z 476-479 or 464-467. With the search's gate switched off for the test the step
  gate alone held it at 62,474, refusing every step.
- **Busy units** (`scenarios/build-scatter-busy.json`): the first plan, at GameTime 775, counted
  three on the site, moved two -- the idle ARMPW and the patroller, stepped aside -- and waited for
  the ARMCK helping the frame north of it; at 1435, the frame done, a second plan moved the ARMCK.
  Both solars stood and the patroller's head was Patrol again. The test group passed all its checks
  on the harness, with the three earlier groups.
- **A factory helper** (an ARMCK guarding an ARMLAB that was making ARMPW, the factory guard
  switched off for the test so the plain engine guard ran): a solar ordered over the helper's cell
  logged `moved=1 (failed=0 stepped=1)`; the solar was built and the ARMCK's head was HelpBuild
  again, from the plant's other side.

- **The long wait** (an ARMCK helping an ARMFUS frame from inside the site, game speed 20): the
  solar's first refusal at GameTime 1089, the builder still waiting at 14 791 with its counter at 2;
  the helper stopped by hand, the next plan moved it and the solar was built. A reclaim of an
  ARMFUS wreck from inside the site: first refusal at 1209, the reclaimer moved at 2709 once idle,
  the solar built. An ARMCK building an ARMLAB from the site's top row: refused at 2602, moved at 4972
  with the lab done.

### Not closed by landing 3

The module note's *Gaps* -- a stepped-aside patrol skips a point and a Shift-queued move loses one;
work longer than the wait; a search planned before the zone opened -- and: no zone or busy-unit run in
a network game; the factory helper case has no test group (it needs the factory guard switched off,
which no scenario can do).

## Landing 1 as built

The mechanism is the module note's. What was decided while building it:

- **The tick site is the players phase**, the call at `0x49555F` that allied sight already owns
  (`players_phase`): after the step's unit tick, projectiles and explosions, on the game thread,
  once a step. A click's orders are made between two steps on the same thread
  ([orders](engine/orders.html), *Calling the order roots from the AI's tick*, states the same
  ordering for the AI's planners).
- **Idle is the head's bit and its action together.** `0x4000` alone also marks the attack an idle
  unit's reaction put in front of its stand-by, and a Paralyze; a plain move would cancel the fight.
  The action must be the def's default order `+0x230`, which the controller makes the node from.
- **The cursor's flag rides in the yard test's own argument.** The test reads its *ignore* argument
  as a word at one compare; bit 16 marks the cursor's second question and bits 17 to 20 carry the
  placing seat. Nothing is stored between calls, so nothing can be left set. The seat cannot be read
  from the test's player argument at the compare: MEASURED, the first build read it there and the
  cursor stayed red, because the test has reused that stack slot by then (`0x47D392`, `0x47D3DF`,
  `0x47D49D`).
- **The abandon is held by taking one off the retry counter**, not by a longer limit: a builder
  whose site is blocked by something that will not move gives up exactly as stock.
- **Human seats only.** The stubs would serve any local seat; an AI's are left out so that the stock
  AI's base-building, and every game ImpAI is tuned and tested on, stay as they are. Serving ImpAI's
  seats is a decision for its own plan.
- **The builder walks off its own site.** The cursor accepts a site under the selected idle
  builder; MobileBuild's approach moves it off before the test and no refusal is seen (MEASURED,
  below).
- **The hold has a bound**, 20 held refusals an order, so that no traffic across a site can keep a
  builder waiting for ever (the landing review's finding: the first cut rested on units stopping).
- **Nothing installs without its tick.** The tick's one caller is allied sight's players phase; the
  module asks for it first, so the cursor never accepts a site nothing would clear (the review's).
- **The stock-limits build runs the feature too** (unit births are known there), so the twin test
  group plays the same steps and the same assertions.

### MEASURED 2026-11-19/20

`scenarios/build-scatter.json`, Two Continents, 1024x768, the reference setup. By hand at game speed
10 and through `tools/replay/tareplay.py run build-scatter stock-build-scatter` at game speed 20;
GameTimes are the harness's, identical on the raised and the stock-limits build.

- **The cursor.** A solar collector over four idle ARMPW: stock's answer 0, `main+0x2CC6` reads
  `0x46` (bit 6 set) with the module, and the Vulkan square is yellow there, green on free ground
  and red over a tree (a window capture of each).
- **Site A.** Ordered at GameTime 140, the ARMCK is refused first at 332: `site builder=2 type=112
  cell=57,470 5x5 on=4 moved=4 (failed=0) noway=0 busy=0 other=0 full=0`. The four end on four
  different places round the site and the solar is built.
- **A player's orders** (steps at 333 and 334). The ARMPW sent to (1000, 7300) stands there at 990.
  The ARMPW sent back to the site's centre is left alone at the refusal of 362 and moved again at
  392: `on=1 moved=1`.
- **Site B, the bunch.** Its four ARMPW are sent to its centre at 121 to 124; the cursor accepts
  the site at 420 and the builder is refused at 982: `on=4 moved=4 (failed=4)`, all four idle by the
  failed move. At 992 every unit of the game is removed while the four walk and the builder waits:
  no fault, and the next site's plan is unaffected.
- **The wreck.** A third site is accepted by the cursor at 1042 and a wreck dropped on its middle at
  1052. The builder is refused at 1234, its four units are moved (`moved=4`) and stand off the site,
  no solar exists at 1802 and the builder's order list is headed by its default order: abandoned as
  stock.
- **The builder's own site.** A solar placed on the selected ARMCK (`main+0x2CC6` `0x46`): the
  builder walks 50 px off, the solar is built, no `scatter:` line.
- **The bunch** (the owner's game, 2026-11-20, GameTime 21 093 to 23 983). Ten ARMFAV sent together
  to one point: eight on Standby, two still holding the lone move with `0x800000`, unmoved for
  12 000 ticks; the square over them was red with the first build, since those two were busy by the
  first rule.
- **A unit that cannot leave.** In a hand run the wreck was dropped over one of the units: that unit
  stayed, its row stopped holding the builder after 180 ticks, and the builder gave up. No fault.
- **An air builder** (2026-11-21, `scenarios/build-scatter-air.json`, the test groups
  `build-scatter-air` and `stock-build-scatter-air`). An ARMCA at the camera centre is given the
  solar on site A's cells at GameTime 140, the cursor accepting it over the four idle ARMPW, and is
  refused at 312 in VTOL_MobileBuild's branch `0x41400D`: `site builder=2 type=112 cell=57,470 5x5
  on=4 moved=4 (failed=0)`. At 700 the solar stands on the site and the four off it. The same
  GameTime on the stock-limits build. The landing's replay gate asked for it: no other game reached
  the twin's stub.
- **Replay.** Both test groups pass: the record, the puppets, three round trips and the seek each,
  with no COB or native write on a puppet.
- `python3 tagpu/ddraw/tests/scattertest.py`: `ok (0 failed)`.

## Landing 2 as built

Decision 3 says one manager orders a unit. So the two modules exchange ground, never units:

- **The guard reads build scatter's site rows** (`tagpu_scatter_covers`, `tagpu_scatter_mark`): a
  seat a refused site covers is given up at the builder's next visit, and the site is taken ground
  for the seat search and the wait spot, as are the places build scatter's units are walking to. No signature or re-plan is involved: the test is one call
  in the visit, per builder.
- **Build scatter reads the guard's rows** (`tagpu_guard_seats`, `tagpu_guard_mark`): the cursor
  accepts a site under a seated builder, the plan leaves it alone and counts it (`guard=`), the hold
  holds while it walks, and no moved unit is sent to a lane, a seat or a wait spot.
- **A builder that is helping is waited for.** The guard's visit is its handler's, and a seated
  builder helping its plant has a HelpBuild in front of its guard until the product is done. The
  hold therefore also holds while a builder the guard seats has another order in front of its guard,
  moving or not, within the bound of 20 refusals.
- **A waiting builder on a site walks to its spot itself.** The guard's wait goal is reached within
  two cells, which can leave the builder on the site; from a site the goal is the place.
- **Its own test groups.** The guard's case first rode in `build-scatter` as a fourth phase and the
  record-against-puppet counts failed there: a third build placement in one window put three of the
  local player's `oktobuild` sounds (`0x47F1A0` called at `0x498FA4`) and three of the build menu's
  `addbuild` (called at `0x41ABA3`) past the harness's band of two. The band was left as it is and the case got its own
  pair, `build-scatter-guard` and `stock-build-scatter-guard`.

### MEASURED 2026-11-20 (landing 2)

`scenarios/build-scatter-guard.json` on the raised build. The ARMCOM is seated at cell 59,472, north
of the ARMVP. The solar is ordered at GameTime 720 on the site of first cell 57,470 and the plant is
given an ARMCV at 810, which the commander helps from its seat (a HelpBuild in front of its guard).
The ARMCK is refused at 912: `on=1 moved=0 … guard=1`. The vehicle is done at 1301, 389 ticks later
and 59 past the refusal a stock builder abandons on; the guard's visit then logs `site builder=2
plant=3 seat=59,472 given up tick=1301`, seats the commander at 62,473 and folds its arm
(`off-seat`), and the solar stands at 1900 with the commander off it. With a Flash in the vehicle's
place the seat is given up 137 ticks after the refusal, and with nothing in production 11 ticks
after it.

Two things the test's first tries taught:

- **A scenario's plant makes nothing on some ground.** At (1204, 7618) the ARMVP took the order
  (BuildingBuild at its head, states 1 and 2) and no frame ever appeared; at (964, 7650) it builds
  [INFERRED: ground the engine would not have let the plant, or its product, stand on]. The seats
  and the site were right in both places.
- **A refused placement leaves the build cursor armed**, and the harness's paused twin then differs
  in the site test's scratch (`sitebyte`, `sitesum`): the stock cursor writes it every frame.

### Not closed by landing 1

The module note's *Gaps*, and: no run in a network game (the orders are local and no order crosses
the wire, as for a click, but no two-player game was played).
