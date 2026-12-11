# Build time

Over everything being built, the time it has left: "ETA 00:13". Beyond All Reason's build ETA, at
two thirds of its size in its screenshots and in TA's own colours. How much is built is the engine's own
health bar under the unit, which rises with the build.

*A module note: it states the module as it is now. A landing that changes the module edits its section here in place; what the landing measured and what its review found go to the commit, its `landing-review:` note and the gate's plan note.*

Addresses are VAs for our pristine build (ImageBase `0x400000`, md5 `8e74a1dffa1f5988624c52048f5b20cd`).

## What it shows (`tagpu_buildtime.c`)

| the build | the text |
|---|---|
| its fraction is falling | "ETA mm:ss", the label grey and the time green |
| under 2 s of game time (`CUTOFF`, 60 ticks) old with no time yet | none |
| older, and no time can be told: nobody works on it, or it is being reclaimed | "ETA ???", all grey |
| its fraction is rising, the engine's unbuild of an abandoned frame | "Decaying mm:ss" until it is gone, blinking red and white |

The player's own builds and the allies'; an enemy's has nothing. A build the fog hides, one in a
plant whose model has given way to its icon, and one held by a transport have nothing.

**Reclaiming a half-built unit takes its health and leaves its fraction** (MEASURED 2026-12-11: an
ARMSOLAR at 27 % reclaimed by an ARMCK, its fraction still until the frame was gone), so it reads "???".

## The time

`unit+0x104` is the fraction of the build remaining, carried by the frame packet
(`TAGPU_PK_UNIT.nano`). The rate is measured over the last 60 ticks, at least 12 of them, and the
time is what is left over the rate. So helpers, a stall and the game's speed need no rule of their
own. Progress that starts again is timed from its start. A second more than is shown is shown only
once the estimate is well into it, so a wavering estimate does not flicker.

**A remote ally's fraction is another machine's.** It arrives by the engine's round robin in
255ths, seconds apart ([network](../engine/network.html)), so only its changes are samples, over
900 ticks, and its build has no readout until its fraction has been seen to change. An allied AI
is simulated here and is timed as the player's own (`sim_here`, the player record's controller
byte `+0x73`). The packet's `allies` mask is the local player's alliance row, the player record's
`+0x108` ([units](../engine/units.html)).

A build is followed by its unit id and forgotten when it leaves the packet, when its id comes back
as another type or owner or at a lower fraction built, when the level changes, and when the tick
goes back (a replay sought).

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
top bar's grey and the time's the health bar's green, value for value. The blink was not captured.

**Threads.** The render thread alone, reading the frame packet alone. `tagpu_buildtime_frame` runs
in the native pass; the HUD pass takes the items later in the same frame,
and only for the frame counter they were made for. At most 1024 builds are followed and 128
readouts drawn; past either, a build has none.

## The setting

*Build time left* on the Controls tab of the in-game panel, under *Building*
([settings](settings.html) §2.12); `buildtime=` in `impure.cfg`, on by default, read every frame.
Off, builds have the stock health bar. Off under `tagpu_defaults.off`.

## What is not covered

- **Wrecks.** BAR also shows a bar and a time over a wreck being reclaimed or resurrected.
- **Allies over the network** have not been run: the pace is from the round robin's description.
- The estimate says nothing of the units still queued in a plant.
- The in-game wiki's stage shows no readout.
