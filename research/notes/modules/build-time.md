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

The player's own builds and the allies'; an enemy's has nothing. A build the fog hides, one in a
plant whose model has given way to its icon, and one held by a transport have nothing.

## The time

`unit+0x104` is the fraction of the build remaining, carried by the frame packet
(`TAGPU_PK_UNIT.nano`). The rate is measured over the last 60 ticks, at least 12 of them, and the
time is what is left over the rate. So helpers, a stall and the game's speed need no rule of their
own. Progress that starts again is timed from its start. A second more than is shown is shown only
once the estimate is well into it, so a wavering estimate does not flicker.

**A remote ally's fraction is another machine's.** Its owner sends one unit's full state a tick,
the slot `GameTime % MaxUnits` of its block ([network](../engine/network.html), *What the round
robin means for a copy*), so the copy here changes once every MaxUnits ticks, 50 s at 1500 units,
and is still between; the fraction is sent as a byte and taken back from it (`sent`). Each turn is one sample, dated on the owner's clock: the packet
carries the slots of a block, each player's first slot and the GameTime of each player's last
stream message (`block_slots`, `block_first`, `stream_time`), and the turn a copy holds is the
last tick below that GameTime whose slot is the copy's (`refresh`). A copy that appears while
the local peer watches gives one more sample, nothing built at the tick it appeared. A time is told
once two samples stand 450 ticks and 4/255 of the build apart: a constructor is about 2 s into
its order before a frame's first progress, which a shorter span counts as rate (MEASURED
2026-12-11: 18 % too long a time from a span of 11 s). The time then counts down on the owner's
clock between turns. Before that the build has no readout, and it reads "???" after a round with
no change. A stream message that is lost reads as one round still and the next at twice the rate.
MEASURED 2026-12-11, two allied peers on loopback, an ARMVP the host's ARMCK built in 164 s under
a metal stall, both screens captured every 0.8 s: at 500 units the joiner's time was 2 s long at
most from 45 s into the build to its end, and 8 to 14 s long on 126 to 148 s before that, while
the sample at the copy's appearance was one of the two; at 1500 units, no readout before the
first turn, then until the second 4 s long on 79 to 122 s when the first came 50 s after the copy
appeared and 18 to 19 s long on 112 to 147 s when it came 21 s after, and within a second from
the second turn to the end in both.

**What times a build is whether its copy is exact every tick** (the packet's `sim_here`): a
local human's or AI's units, by the player record's controller byte `+0x73`, so an allied AI is
timed as the player's own; and in a replay the seats that were local where the segment was
recorded (`tagpu_puppet_local`), whose units the recording carries tick for tick. A seat that was
remote there has the recorder's copies and no clock of its owner's — a puppet seat's `+0x18` is
the replay's own stamp — so its builds have no readout in a replay. MEASURED 2026-12-11, the two
peers' recordings of one game played back from each recorder's seat: the host's own plant read
"ETA 02:28" falling in the host's file, and had no readout in the joiner's. The packet's `allies`
mask is the local player's alliance row, the player record's `+0x108`
([units](../engine/units.html)).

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
jobs and the stream figures are values the game thread put in it. `tagpu_buildtime_frame` runs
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
  player's and its allies', and that view watches none. Nor has a seat that was remote where the
  replay was recorded.
- **An aircraft's readout stands on the aircraft**: it hovers over what it reclaims.
- A remote ally's time was measured with two peers on loopback, at 500 and 1500 units; a lost
  stream message, and a first turn less than 450 ticks after the copy appeared, were not run.
- **A remote ally's first time is long by the constructor's opening over the span it is told
  from** — 12 % from a span of 21 s, more from a shorter one — and drops to the true time at the
  second turn; and a build shorter than a round may have no readout at all, the one turn it gets
  being less than 450 ticks after it appeared. When the owner's constructor starts its progress
  is not in what the copy carries.
- The estimate says nothing of the units still queued in a plant.
- The in-game wiki's stage shows no readout.
