# Build scatter: a builder's own units leave its build site

A building can be placed on ground the player's own units stand on, idle or busy. When the builder
arrives and the engine refuses the site because of them, they are moved off it, each to the nearest
place it can reach and stand on, a busy one keeping its order, and the build starts; until the frame
covers the ground, the site and a cell round it are closed to the player's other units. The plan, with the owner's decisions and the landings
still to come, is [the plan](../build-scatter-plan.html).

*A module note: it states the module as it is now. A landing that changes the module edits its section here in place; what the landing measured and what its review found go to the commit, its `landing-review:` note and the gate's plan note.*

Addresses are VAs for our pristine build (ImageBase `0x400000`, md5 `8e74a1dffa1f5988624c52048f5b20cd`). The engine side is in the engine map: the refused branch, its counter and who can stand in the way in [orders](../engine/orders.html), *MobileBuild's blocked site*; the yard test and its occupant compare in the same page's `0x47D2E0` row; the controller's default order under *The controller*. The sites are in the [hook map](hook-map.html), *A builder's blocked site*.

## What it does (`tagpu_scatter.c`, `tagpu_scattergeo.c`)

**The engine's rule.** MobileBuild tests its site when the builder has arrived, with no unit ignored:
any unit on a cell the structure stamps refuses it. The builder says "Waiting for target area to
clear", tests again every 30 ticks and abandons the order at the twelfth refusal. The build cursor
asks the same test, so stock refuses the placement in the first place.

**Whose builders.** A seat a local human controls (its record's controller byte `+0x73` is 1). An AI's seat, stock's or ImpAI's, builds and gives up as stock, and so does every seat on a
puppet.

**Who is moved.** A unit standing on the refused site that is the builder's owner's, a finished
ground mover that nothing carries (the one rule `standing`, which the tick and the cursor both
apply). An **idle** one is given a move; a busy one is dealt with by *Busy units*, below. Idle means:
its order list is empty, or headed by the node the
order controller makes from its type's default order (the head carries `0x4000` and its action is the
def's byte `+0x230`), or holds a lone Park, or holds **a lone move the engine has failed** while the
unit has stood on one cell for 120 ticks. That last one is the bunch: units sent together to one point
that the first arrivals stand on keep their move for good, the engine starting it over every 30 to
59 ticks and marking the node `0x800000` ([orders](../engine/orders.html), the Move_Ground row). The
mark is never cleared, so the 120 ticks are what tells the bunch from a unit under way: two of the
engine's longest waits before it starts the move over, with no cell changed. Nothing else is moved
and the builder waits and gives up on it as stock: a structure, an aircraft, a frame being built, a
passenger, another player's unit (an ally's included), a wreck or any other feature.

**Busy units** (`busy_kind`), by the head of the unit's list, matched by the engine's own order names
(`0x438760` on `Move_Ground`, `MobileBuild`, `HelpBuild`, …, so a mod's renumbered table reads right):

- **left alone**: under a move that has changed its cell within 180 ticks and that the engine has not
  failed (it is leaving or crossing, and the hold covers it), paralyzed (it ends by itself), or on a
  build of its own with no frame yet (below);
- **waited for**: one-time work -- a build of its own on its frame (MobileBuild with a frame), a help
  on a frame (HelpBuild), a reclaim of a feature or a unit, a repair, a capture. A step aside would not stop it: the engine
  resumes such an order from wherever the unit then stands, with no range test ([orders](../engine/orders.html),
  *A node put in front*), so it would go on working beside the site. The builder waits for it to
  finish, however long that takes (*The hold*). A builder of its own with no frame yet -- walking,
  waiting for its stance, or refused on its own site -- is left alone: it starts or gives up by the
  engine's rule, so two builders each refused on the other's site never wait for each other;
- **moved out of a plant's help**: a HelpBuild whose next node is a guard (Follow_Ground) of a
  structure is a builder helping a factory, which may never finish. The help is taken off (`0x439F80`,
  the node named by value) and the unit is stepped aside as below; once off, its guard puts a new help
  in front, from within reach and outside the closed ground;
- **stepped aside**: everything else -- a guard, a patrol, an attack from where it stands, a standby,
  a move the engine has failed but that is not idle by the rule above. A move to the place the search
  found is put in front of its list (WORLDQ's `WQ_CMD_FIRST`: `0x4B4F10`, `0x43A0C0`, `0x43ACB0`, as
  the engine's damage path puts a Paralyze in front), and when it ends the unit's own order is its head
  again. A guard and an attack resume as they were; a patrol skips one point (the engine sends the
  interrupted Patrol node to the list's end); a Shift-queued move loses the point it was walking to
  (the engine frees a Move_Ground with a successor that a new goal interrupted).

**The keep-out zone** (`zone_holds`, `tagpu_scatter_zones`, `step_test`). A site whose plan moved any
unit is closed, with a one-cell rim, to the owner's other ground units while its builder is ready to
build there: the site row is live, the builder's head is still the MobileBuild of that product at a
point on the site, and no structure stands on the site's centre cell -- the frame closes the zone, as
it then holds the ground itself. It is what keeps a stepped-aside guard or patrol, or a unit whose way
crosses the site, from walking straight back in. Two gates read it, both for the owner's units only:

- **the plan**: every path search of such a unit (the [pathfinder](pathfinder.html)'s job) carries the
  open zones as rectangles of the map's codes: closed (0) for most, *bad* (1, the search's +30 a step)
  for the zone's own -- the builder, and a unit whose head targets the builder (a guard of it, which
  helps the frame once there is one) -- so they cross it only when there is no way round. A zone the
  unit already stands in is left out of its search;
- **the step**: the relink's test `0x43D912` is redirected to `step_test`, which runs stock's test
  `0x47DB70` and then refuses a footprint that would enter an open zone from outside it, unless the
  unit is the zone's own. The engine holds a refused unit on its cell, as for a cell another unit
  stands on, and it searches again within 60 ticks with the zone in its way.

MEASURED 2026-12-10 (`zonetest`, GDI, a wreck keeping site A refused, an ARMPW patrolling across it):
the patroller's straight line runs through cells z 472-473; with the zone open it went round the zone
(x 56..62, z 469..475) on every pass, through z 476-479 or 464-467. With the plan's gate switched
off for the test, the step gate alone held it at 62,474, refusing every step.

**The factory guard's builders.** A builder the [factory guard](factory-guard.html) seats is never
ordered here: a unit has one manager. A site row is taken ground for the guard's own search, so at
the builder's next visit, within the guard's 30-tick sleep, the guard gives up a seat or wait spot
the site covers and walks the builder to another. The cursor therefore accepts a site under such a
builder (`tagpu_guard_seats`: a row of that incarnation whose builder still guards its live plant),
the plan counts it apart (`guard=` in the log) and the hold holds while it changes cell -- and,
whether it moves or not, while another order runs in front of its guard. That is above all the
HelpBuild the guard itself puts there: a seated builder helping its plant is visited again when the
product is done, and the builder waits for it, within the hold's bound of 20 refusals. No unit is
sent to a lane, a seat or a wait spot of the guard's: `tagpu_guard_mark` marks them taken.

**Where the engine is touched, and where the orders are given.** Two stubs sit on the refused branch,
`0x403CD0` in MobileBuild and `0x41400D` in its VTOL twin. They run inside the builder's order
handler and write only the module's own tables and that node's retry counter. The keep-out zone's
step gate is a redirected call, `0x43D912`, in the relink of the unit that steps. Order lists are
changed in one place, `tagpu_scatter_tick`, which the players phase calls each simulation step after
the unit tick has returned (`tagpu_allysight.c`, `players_phase`): no order handler is on the stack
and no list is being walked. An idle unit's move is given there through the root a player's click
uses, `0x43ADC0` with no Shift; a busy unit's is put in front (`WQ_CMD_FIRST`) after a plant's help is
removed (`WQ_CMD_REMOVE`, `0x439F80`); all by the engine's WORLDQ `order` op, which checks the unit's incarnation, its
owner and that the seat is a local one. What the engine then does to the unit's list is what it does
at every click.

**The plan of one refusal** (`plan`). The box is the site grown by 12 cells on every side, clipped
to the map. Three rasters are filled from it: *wall*, every cell a structure holds; *taken*, those,
every structure's whole footprint (a yard's open cells are held by no unit in the map), every site
the module knows, every place a row has already sent a unit to and the factory guard's lanes, seats
and wait spots; *occ*, the mover standing on each
cell. The site's units are taken in the order its cells hold them, row-major, up to 64 a refusal. For
each, a breadth-first search (`sg_way_off`, four-connected, neighbours north, west, east, south) runs
from the unit's own place over the places its footprint fits, its movement class can stand on
(WORLDQ's `passable` map) and no wall cell is under, to the first place whose footprint covers no
taken cell and no cell another unit stands on. The unit is ordered to that footprint's centre and
the place is marked taken before the next unit's search. A unit with no such place in the box is
left, and counts as `noway` in the log.

**A row owns one order, never a unit.** Each move is kept as a row: the unit by slot and birth, the
move by its action byte and point, the site and the place. Every step a row is checked: it stays
only while that slot holds that incarnation, alive and its owner's, and the head of its list is
still that move by value. Anything else frees the row and nothing is done to the unit. So:

- a player's order to a moved unit wins at once, whatever it is: it replaces the head, and the row
  goes at the next step;
- a unit that dies while walking, or whose slot is taken by another unit, frees its row the same
  way; no address is kept, so there is nothing to dangle;
- a unit ordered back onto the site by hand is left alone while that order runs; when it has ended
  and the unit stands idle on a site the builder is still refused on, it is moved again;
- the row of a unit that has arrived goes when the engine frees the finished move;
- a moved unit that has not changed cell for 180 ticks is *stuck*: at the next refusal of a site it
  stands on its row is dropped and it is judged again, and planned for another place when the engine
  has failed its move (the place it did not reach stays marked for that plan).

**The hold.** The stock abandon counts refusals, not time, so units still walking off would use the
builder's patience up. While a unit the module moved is on the site and has changed cell within 180
ticks, or another of the owner's units is crossing the site under a move, or one the factory guard
seats is walking off it, and has changed cell within 180 ticks, the stub takes one off the counter before stock adds one: the refusal does not
count. The counter never goes below 1, so the first refusal's reply is said once. A site with
nothing moving on it counts as stock and is abandoned as stock. **The hold is bounded**: a site's
row counts the refusals it has held and holds at most 20, whatever keeps moving on the site -- a
rally route across it, a unit shuttling -- and a row made for an order whose counter is already past
1 holds none, so a builder gives up at the latest on the 32nd refusal of an order, stock's twelfth
plus the 20. **A wait has no bound of ours**: while a unit *Busy units* waits for stands on the site
at the job the previous held refusal waited for -- the same unit and incarnation, the same action, and
the same target unit (a frame, a unit reclaimed, repaired or captured), or with none the same point (a
feature reclaimed) -- the refusal is held and not counted, for as long as the job lasts. Not the node's
`+0x36`, which a feature's reclaim and a capture count their work down or up in at every working call.
A build, a reclaim or a capture ends by the engine's rule; a build stalled for want of resources keeps
its builder waiting with it (*Gaps*). A new job's first held refusal counts one toward the 20, and
once they are spent a new job is not waited for: a unit taking job after job on the site -- a
patrolling builder repairing one unit after another -- is waited for 20 jobs, then the builder gives up
as stock. A row re-made for an order past its first refusal holds once, enough to wait for the job in
front of it, and costs the order one counted refusal each time it is made (a row's first refusal is
never held).
MEASURED 2026-12-10: a solar placed over an ARMCK helping an ARMFUS frame from inside the site
(GDI, game speed 20) was first refused at GameTime 1089; at 14 791 the builder still held its
MobileBuild with its counter at 2 and the helper its HelpBuild; the helper stopped by hand, the plan
at 16 539 moved it and the solar was built. And a reclaim, whose node counts its work down: an ARMCK
reclaiming an ARMFUS wreck from inside the site was first refused at 1209, the builder's counter stayed
at 2 or 3 while the reclaim ran, and the plan at 2709 moved the idle ARMCK and the solar was built --
about 50 refusals, past the 32 a counted wait would have allowed. And a build of the unit's own: an
ARMCK building an ARMLAB from the site's top row was first refused at 2602 and moved at 4972, the lab
done, about 79 refusals later.

**A site's row** is kept per builder (slot and birth): the product, the first cell, the step of the
last refusal and whether the next one is held. It is dropped 61 steps after the last refusal, or when
the builder is no longer that live incarnation.

## The cursor (`tagpu_scatter_site_test`, `tagpu_patches.c` `build_site_test`)

The build cursor's call of the yard test `0x4198C6` goes through `build_site_test`. It asks stock
first. Refused, it asks once more with bit 16 of the test's *ignore* argument set and the placing
seat in bits 17 to 20; a stub on the test's occupant compare `0x47D554` then passes a cell whose unit
`standing` accepts for that seat, busy or idle, or that the factory guard seats. Every other test of the site -- the map's edge, the mapped
ground, structures, features, slope, water -- is stock's, in the same call. The queued-site rule
(*a queued site is taken ground*, [engine patches](engine-patches.html)) is applied to the answer
either way. The bits ride in the call's own argument, which the test reads as a word at the compare
and nowhere else before its tail overwrites the low byte, so nothing is kept between calls. When the
second question is refused too, the test's two scratch words are put back as the first call left
them: the stock AI's site search reads them as the last test anywhere left them.

A site accepted this way is ordered as any other. The builder's own test ignores nobody, so it
refuses the site on arrival, and that refusal is what moves the units: the cursor promises only what
the tick will do, by the same rule.

**The builder itself.** A selected builder with nothing to do is an idle unit, so the cursor accepts
a site it stands on. No move is given for it: MobileBuild's own approach walks the builder off its
site before the test (MEASURED 2026-11-20, an ARMCK and a solar collector placed on it: the builder
ends 50 px north of the site's centre, the solar is built and no refusal is logged).

**The square.** The frame packet carries `site_moves`, the cursor's last answer, and the marker pass
(`tagpu_mark.c`) draws the build square in the GUI palette's yellow instead of its green when it is
set. The several-buildings gestures ([placement](placement.html)) judge each site with the same test,
so they accept such sites too; their previews keep their own colours, where yellow already means
"this click removes a queued build".

## State, replay and threads

Sites and rows are `SIM_STATE` tables (`SIM_ROWS`, 32 sites and 256 rows), the level's widest yard
is `SIM_CONTENT`, the stubs `SIM_CODE`; the cursor's last answer is display state of the local
machine (`SIM_PRIVATE`). A row stores a slot, a birth, an action byte, cells and a 16.16 point: no
address. The moves are orders through an engine root, so a recording carries them as it carries a
click's. **On a puppet nothing of the module runs**: the stubs, the tick and the cursor's second
question return at once under `tagpu_puppet_on()`, and the recorder is the only writer of the tables.

The feature declares itself `SIM_PUPPET_OWNER` with the test groups `build-scatter`,
`build-scatter-guard`, `build-scatter-air` and `build-scatter-busy`, each with its `stock-` twin (the same game on the
stock-limits build). The first's game
(`scenarios/build-scatter.json`, Two Continents): two ARMCK place a solar collector each over four
idle ARMPW through the build panel and native clicks; one moved unit is ordered away by hand and one
back onto the site; every unit is removed while the second site's four are walking and their builder
waits (`build-scatter-clear.json`); and on a third site a wreck is dropped after the cursor accepted
it (`build-scatter-wreck.json`). `tools/replay/scatter_check.py` asserts on the live game, at two
held GameTimes, that all four were moved off each site, that the unit ordered back in was moved
again, that the unit ordered away went where the player sent it, that the first solar stands, and
that the wreck's site was abandoned with its four units off it. Site B's four are a bunch: sent
together to its centre at the start, so that the cursor's yes and the plan's four moves there rest on
the failed-move rule. The guard's game (`scenarios/build-scatter-guard.json`): an ARMCOM guards an
ARMVP and is seated beside it, an ARMCK is ordered to build a solar collector on that seat, and the
plant is given a construction vehicle, which the commander helps; `scatter_check.py guarded` asserts
that the site's plan counted one unit of the guard's and moved none, that the guard logged the seat
given up more than 330 ticks after the first refusal (past a stock builder's patience, so the
refusals were held), that the solar stands and that the commander stands off it. The air builder's game
(`scenarios/build-scatter-air.json`): an ARMCA places a solar collector over four idle ARMPW, which
is the one game that runs the VTOL twin's stub; `scatter_check.py air` asserts that the site's plan
names the ARMCA as its builder and moved all four, that the solar stands on the site and that the
four stand off it. The busy game (`scenarios/build-scatter-busy.json`): site A holds an ARMPW patrolling
across it, an idle ARMPW and an ARMCK helping a solar collector's frame just north of it, and another
ARMPW guards the idle one from beside the site; `scatter_check.py busy` asserts that the first plan
counted three, moved two -- one of them stepped aside -- and waited for one, that a later plan moved
the helper once its frame was done, that both solars stand, and that an ARMPW's head is Patrol again.

The geometry is engine-free (`tagpu_scattergeo.c`, listed `engine-free sim`) and has a native
self-test under ASan and UBSan: `python3 tagpu/ddraw/tests/scattertest.py`.

**Bounds.** A unit pointer a stub is handed is tested to be a record of the unit array before a byte
of it is read; its owner must be a seat a WORLDQ view opens for; the product's def must be a record
of the def array and a structure; the cell must hold the footprint on the map; every slot read from
a map cell is bounded by the slot count; the step gate bounds its slot by the array's slot count before
it reads the unit. **Threads.** The tables are cleared and the yard read on the loader thread at the
level's PLAYERS call; the stubs, the tick, the step gate and the cursor run on the game thread. The
pathfinder's helper threads read the site rows and the searching unit's head through
`tagpu_scatter_zones` while the game thread waits in the scheduler for its jobs, so nothing writes them
meanwhile ([pathfinder](pathfinder.html), *The helpers*).

**Install.** At attach, and only when allied sight has redirected the players phase that calls the
tick (`tagpu_allysight_steps`): without a tick the cursor would accept sites nothing clears. Then
`0x403CD0`, without which nothing is installed; `0x41400D`, the cursor's `0x47D554` and the step gate's
`0x43D912` each on their own bytes. Without the step gate no zone is opened.

**Log.** `scatter: installed: the blocked site 0x403CD0 0x41400D` and `scatter: installed: the
cursor's site 0x47D554` and `scatter: installed: the keep-out zone's step gate 0x43D912` at attach; a site that is not the retail bytes is named in its line, and
`scatter: NOT installed: …` says why nothing is. One line a plan that moved something, and one for a
site's first plan whatever it did: `scatter: GameTime N: site builder=<slot> type=<def>
cell=<x>,<z> <w>x<h> on=<units on it> moved= (failed= stepped=) waited= noway= busy= other= full= guard=`,
`failed` the moved units that were idle by a failed move, `stepped` the busy ones stepped aside,
`waited` the busy ones left to finish their work, `busy` those left alone and `guard` the units left to
the factory guard.

There is no setting: the module is installed in every game.

## Gaps

- **A stepped-aside patrol skips a point, and a Shift-queued move loses one** (*Busy units*): the
  engine's own handling of an interrupted Patrol and Move_Ground node.
- **A unit that takes job after job on the site** is waited for 20 jobs, then given up on as stock.
- **A job that never ends keeps the builder waiting with it**: a build stalled for want of resources,
  and a repair that does not outpace its target's damage -- or by a builder whose workertime is under
  30, whose repair step adds nothing (`0x4055EF..0x405607`, [weapons](../engine/weapons.html)). The
  player sees both waiting and can order either.
- **The keep-out zone is not seen by a unit already searching**: a path planned before the zone opened
  is walked until the step gate stops the unit at the zone's edge, and it re-plans within 60 ticks.
- **A guard builder the guard cannot place off the site stays.** With no seat and no free place
  within 8 cells its wait spot is where it stands, and the builder gives up as stock.
- **A seated builder helping a product that takes longer than the hold** -- 20 held refusals, about
  600 ticks past the stock 330 -- is still on the site when the builder gives up.
- **Aircraft are not moved**, landed ones included.
- **A destination can lie on another builder's queued site.** Only sites already refused, built
  structures and other rows' places are kept clear; the unit is moved again when that site's
  builder arrives.
- **A unit boxed in** -- no free place within 12 cells of the site that it can reach -- stays, and
  the builder gives up as stock.
- **The search knows the movement class's map and the units in the box**, not a wreck or a tree
  that appeared since the level's load: a unit sent past one stops, is planned once more for
  another place after 180 ticks, and keeps its last move when that fails too, as after a click on a
  place it cannot reach.
- **A unit on a long way that the engine has failed once**, and that then stands 120 ticks on one
  cell of a site being refused -- jammed in traffic there -- is taken for a bunched unit and moved
  off: it loses the rest of its way.
- **AI seats are not served.**
- **The several-buildings previews show such a site green**, not yellow.
- **The GDI renderer draws the engine's own square**, green.
- **No per-mod switch.**
