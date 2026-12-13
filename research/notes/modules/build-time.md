# Build time

Over everything being built, the time it has left: "ETA 00:13"; and over what the player's
constructors are reclaiming or resurrecting, the time until it is done. Beyond All Reason's build
ETA, at two thirds of its size in its screenshots and in TA's own colours. How much is built is
the engine's own health bar under the unit, which rises with the build.

*A module note: it states the module as it is now. A landing that changes the module edits its section here in place; what the landing measured and what its review found go to the commit, its `landing-review:` note and the gate's plan note.*

Addresses are VAs for our pristine build (ImageBase `0x400000`, md5 `8e74a1dffa1f5988624c52048f5b20cd`).

## What it shows (`tagpu_buildtime.c`)

| the build | the text |
|---|---|
| its fraction is falling | "ETA mm:ss", the label grey and the time green |
| under 2 s of game time (`CUTOFF`, 60 ticks) old with no time yet | none |
| older, and no time can be told: nobody works on it | "ETA ???", all grey |
| its fraction is rising, the engine's unbuild of an abandoned frame | "Decaying mm:ss" until it is gone, blinking red and white |
| a wreck, a rock or a tree one of the player's constructors is reclaiming, or a wreck it is resurrecting | "ETA mm:ss" over the feature |
| a unit, built or half built, one of the player's constructors is reclaiming | "ETA mm:ss" over the unit, in place of a build's readout |

Every mm:ss is real time at the game speed set: the estimate, in ticks, over the ticks the engine
runs a second, 3 × the live speed `main+0x38A4D` (the packet's `game_speed`) and at most 150, its
scheduler's clamp (`real_seconds`; [sim](../engine/sim.html), *The engine's rates*). At speed 20 a
build with a minute of game time left reads 00:30, and the readout jumps when the speed changes.

The player's own builds and the allies'; an enemy's has nothing. A build the fog hides, one in a
plant whose model has given way to its icon, and one held by a transport have nothing.

## The time

`unit+0x104` is the fraction of the build remaining, carried by the frame packet
(`TAGPU_PK_UNIT.nano`). While the build advances steadily the rate is measured over the last 60
ticks, at least 12 of them, and the time is what is left over the rate, so a helper and the
game's speed need no rule of their own. Progress that starts again is timed from the first
sample that shows it. A second more than is shown is shown only once the estimate is well into
it, so a wavering estimate does not flicker.

**A build the economy cannot pay for advances in runs of whole seconds.** A builder asks its own
ledger for each tick's cost, and the ask is refused while the ledger owes anything; debts are
paid only at its owner's economy pass, once a second, the debts first and then what was granted,
each the same fraction of what there is, and a ledger owes what its share left unpaid
([weapons](../engine/weapons.html), *The ledger*). So a stalled player's consumers are paid a
whole second together and then refused whole seconds until the income has paid the debt off: the
build goes at its full rate or not at all, and no two seconds' rate tells its time. MEASURED
2026-12-11, an ARMCK's ARMVP under a heavy stall: 30 ticks of progress, then 180 or 210 of none,
start to start 210 ticks eleven times in thirteen and 240 twice; under a mild one, runs and rests
of one and two seconds. Its time is counted in such cycles (`estimate`):

- a run starts at the first sample that shows progress after 15 ticks without; from the run
  starts of the last two minutes, the cycle is their mean distance and what one cycle builds their
  mean progress, and the time is the rest of the newest run, then whole cycles from the newest
  start, the last one paid only as far as it needs (`cycles_left`). A run's rate is the highest
  its window reached in it;
- the build's first run, and the run a stall ended in, are steady progress that lasted as long as
  what was stored, so the cycles are measured from the run after them;
- the measure starts again from the newest cycles when they are another economy's (more income,
  another consumer, a helper): when the last four cycles' rate differs from the whole span's by
  more than a second over their span and a twentieth, or when a run goes more than 15 % faster or
  slower than the one before it (a run goes at what its builders build, so a helper come or gone);
- a run that outlasts every one before it by two seconds is no stall's, and the build is timed by
  that run alone; a build resting for twice its longest cycle and two seconds has stopped;
- **before four cycles are measured, another of the owner's builds that has them says the share**
  (the paid part of its cycles, from the one with the most that has not stopped: one economy pays
  all of an owner's builds in the same seconds), **and without one the owner's economy**: per resource asked for
  beyond its income, the stored amount over the shortfall is how long the full rate lasts, and the
  income over the spending is the share of seconds paid once it has gone (`economy`). The spending
  counts every ask, refused ones too (the same section), so it is
  the demand whatever is paid. It is summed over the passes the build sees while it moves in a run before it stalled, every
  frame whether it is in view or not, from the second pass (the first is from before it asked for
  anything): a rest's pass pays a stalled player's metal makers nothing, so its income says less than the
  economy makes. The packet carries each player's stored, income and spending (`econ`): a player
  simulated here from its record (`+0x8C`..`+0xA0`), a remote ally from the channel's image of its
  record.

**A remote ally's build is timed from its owner's own record.** Its peer publishes its units
over the recorder's contribution channel every tick they change ([recorder](recorder.html)), so
the packet lists each of its builds with the owner's fraction (`told`, from
`tagpu_rec_mp_built`) and the owner's tick of the newest packet applied from that peer
(`told_time`, `tagpu_rec_mp_heard`), and the build is timed as one simulated here is, on that
clock. The engine's own copy of a remote unit is whole only once a round of the owner's block
([network](../engine/network.html), *What the round robin means for a copy*), so a remote build
the channel does not tell of has no time.

**What times a build is whether its copy is exact every tick** (the packet's `sim_here`): a
local human's or AI's units, by the player record's controller byte `+0x73`, so an allied AI is
timed as the player's own; and in a replay the seats that were local where the segment was
recorded (`tagpu_puppet_local`), and in a multiplayer replay every seat, whose units the
owner-authority materialiser applies from each owner's own images at the tick the recording peer
applied them (`tagpu_puppet_owner_timed`). The packet's `allies` mask is the local player's alliance row, the
player record's `+0x108` ([units](../engine/units.html)).

**How close it is.** MEASURED 2026-12-12, two allied peers on loopback at 1500 units and game speed
2x, the host's ARMCK building, each peer's estimate logged before rounding every 6 ticks against the
tick the build ended; the joiner's readout timed from the channel. "Off" is the estimate less the
time truly left:

| the build | first 10 s | 10 to 60 s | after | last minute |
|---|---|---|---|---|
| an ARMSOLAR, 44 s, paid in full | within 0.2 s on both | | | |
| an ARMVP, 171 s, a mild stall (a fusion plant, two metal makers) | within 1.5 s | −1.6 to +4.1 s | within 1.1 s | within 1.2 s |
| an ARMVP, 768 s, a heavy stall: one paid second in seven or eight | 2.4 to 5.8 s short | −5.8 to +27 s | −5.8 to +9.5 s | within 0.7 s |
| two ARMVPs by two ARMCKs, the second ordered 60 s after the first | within 2 s, but for the second build's first rest (below) | −2.1 to +3.1 s | within 1.2 s | within 1.2 s |

99 to 100 % of the readings of every one of these were within the larger of 2 s and 3 % of the time
left; the heavy stall's +27 s is the time its first four measured cycles give, 9 s after its
fifth run started and +10 s from then. **A build started inside a stall can read up to a third long for its
first rest**: its first run's rate is what its first window saw, part of a paid second, and the
second build above read 57 s long on the host (19 s on the joiner) for 3 s, until its next run
measured the full rate. **A change of economy or of builders shows once it has happened, not
before.** Three metal makers and a fusion plant added 60 s into the mild stall slowed the build
(the makers' energy): the time before was the economy's then, 35 s short of the end that came, and
within 2 s from about 10 s after. A second ARMCK sent to help 60 s in: the one builder's time
before, 48 s long, and within 1 s from about 10 s after it began to help.

A build is followed by its unit id and forgotten when it leaves the packet, when its id comes back
as another type or owner or at a lower fraction built, when the level changes, and when the tick
goes back (a replay sought).

## Reclaim and resurrection

**The time is the engine's own count, not a measured rate.** On the game thread, in the packet's
fill, `tagpu_sweep_jobs` (`tagpu_sweep.c`) reads the head order of each of the controlled
player's units and keeps those one of the five handlers is working on: Reclaim, VTOL_Reclaim and
Resurrect on a feature, ReclaimUnit and VTOL_ReclaimUnit on a unit
([orders](../engine/orders.html), *The reclaim family's counts*). A feature's time is its
countdown and the node's wake tick, the soonest of its workers'. A unit's is the tick at which
the hits to come reach its hit points: each reclaimer lands its step every 16 ticks, scaled as
the engine's hit sender scales it (the type's damage modifier, the target's veterancy level),
and up to 8 reclaimers on one unit are counted. The packet carries at most 32 jobs
(`TAGPU_PK_JOB`): the ticks left and, for a feature, where its readout stands; for a unit, its
slot.

A constructor on its way has no job: the readout appears when the work starts. Only a unit of
the controlled player's own is timed: another player's hit points here are a copy. A repair or a
build order on the target at the same time is not weighed: the time is what the reclaimers alone
would take. MEASURED 2026-12-11 on Two Continents against the game's own clock, each capture
1.2 to 5 s apart: for each of the five orders the readout agreed with the tick the wreck went,
the unit was made or the unit died, to the capture (the figures are in
[orders](../engine/orders.html)); an ARMSOLAR frame at 60 % under an ARMCK's reclaim read "ETA
00:13" between GameTime 231 and 253 and had 27 hit points left, four hits of 8, between 512 and
596.

## Where it stands

The text's middle is over the unit's anchor and its foot a few pixels above the model's top edge,
`TAGPU_PK_UTYPE.top_px`: the greatest `y/2 − z` over the type's vertices, the engine's projection
(`0x467A50`) at the heading a structure stands at, `0x8000` ([render](../engine/render.html)).
Pieces the type's script hides in `Create()` are left out (`tagpu_datakeys_create_mask`, the build
ghost's rule): a turret's muzzle flashes stand well above it. Computed once a level on the game
thread (`model_top`, `tagpu_packet_pub.c`).

**A build in a plant takes the plant's anchor and top**, so the text clears the building and the
unit inside is seen. The plant is the structure whose cargo chain the build is on: a plant attaches
what it builds to its pad.

**A feature's readout stands over the rect the reclaim sweep's bracket frames** (`box_item`,
[reclaim sweep](reclaim-sweep.html)): the middle of its top edge.

**Sizes** are in pixels of a 2160-line world target, scaled with it, so half at 1080p: the text 17
to 29 with the zoom. It fades out below 0.9 px a world unit and are gone at 0.6. The HUD scale
does not change them: they are the world's.

## Drawing

The HUD pass's base layer, under the panels (`tagpu_huddraw_readouts`, `tagpu_vk_hud.c`). The
text is Poppins Medium, as in BAR: a subset face of 3 KB in `art/hud/fonts/` under the Open Font
License, packed in the DLL. Its glyphs are distance fields (`HUDM_SDF`), one a glyph in the HUD's
atlas whatever the size, so a zoom rasterises nothing.

**The digits are tabular** (`readout_pens`): the face's figures are proportional, its "1" 0.350 em
wide and its "4" 0.647, so each digit stands in the middle of a cell as wide as the widest and a
centred time keeps its place from one second to the next. MEASURED 2026-12-11 at 3840 x 2160 and
zoom 4: over 13 captures of one build counting 02:02 down to 01:58 the label's and the time's left
edges stay on one pixel column each.

**The colours are the top bar's and the health bar's**, entries of the engine's GUI table
(`main+0xDCB`, the packet's `gui_col`) through the palette the screen is shown with
(`tagpu_pal_live`), so they follow the gamma and a mod's palette: the label entry 7, the grey of
the top bar's "Wind :" (`#ABABAB` on the stock palette); the time entry 10, the green of its value
and of a whole health bar (`#53DF4F`); "Decaying" entries 12 and 15, an emptying bar's red
(`#FF4700`) and white. MEASURED 2026-12-11 in a capture at 3840 x 2160: the label's pixels are the
top bar's grey and the time's the health bar's green, value for value.

**Threads.** The readouts are the render thread's alone, reading the frame packet alone; the
jobs, the told builds and the players' economies are values the game thread put in it. `tagpu_buildtime_frame` runs
in the native pass; the HUD pass takes the items later in the same frame,
and only for the frame counter they were made for. At most 1024 builds are followed and 128
readouts drawn; past either, a build has none.

## The setting

*Build time left* on the Controls tab of the in-game panel, under *Building*
([settings](settings.html) §2.12); `buildtime=` in `impure.cfg`, on by default, read every frame.
Off, no readout is drawn. Off under `tagpu_defaults.off`.

## What is not covered

- **An ally's reclaim or resurrection** has no readout: its orders are on its owner's peer, and
  an allied AI's, which are here, are not read. Nor has the reclaim of another player's unit. A
  replay shows none either: the seat it watches is a puppet, whose orders are not run.
- **A replay's whole-battlefield view has no readout at all**: the readouts are the watched
  player's and its allies', and that view watches none.
- **An aircraft's readout stands on the aircraft**: it hovers over what it reclaims.
- A remote ally's time was measured with two peers on loopback; a peer far away, and one whose
  channel delivery stalls, were not run. An ally's build past the packet's 256 told builds has no
  time.
- **A multiplayer replay times a seat that was remote when it was recorded on the replay's clock**,
  as the recording peer applied its images: a delivery gap of half a second or more in the recorded
  game reads there as a rest, and the time follows it as a stall's.
- **A stall's first cycles are told by the owner's economy** when no other build of its has
  measured cycles, as its last passes before the stall said: a consumer that starts or stops in them, or an income the stall itself cuts (a metal maker
  refused its energy), is not in it until four cycles are measured.
- **A build started inside a stall reads long for its first rest**, by up to a third: its run's
  rate is a part of a paid second until its next run.
- The estimate says nothing of the units still queued in a plant.
- The in-game wiki's stage shows no readout.
