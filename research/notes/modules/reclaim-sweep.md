# The reclaim sweep

A ring of RECLAIM orders from one drag: of features, or of the player's own structures.

*A module note: it states the module as it is now. A landing that changes the module edits its section here in place; what the landing measured and what its review found go to the commit, its `landing-review:` note and the gate's plan note. Section numbers are those of the retired [GPU status](../gpu-status.md) page, which indexes them.*

Addresses are VAs for our pristine build (ImageBase `0x400000`, md5 `8e74a1dffa1f5988624c52048f5b20cd`). `main` = `*(void**)0x511DE8`, the `TAdynmemStruct`.

### 2.110 The reclaim sweep (`tagpu_sweep.c`, `tasim_sweep.c`, `tagpu_sweepgeo.c`, `tagpu_route.c`) — 2026-10-28

With RECLAIM armed (cursor mode `main+0x2CC3` = 12, which only the RECLAIM branch of the orders
menu writes) on the Vulkan lane, a left drag on the ground draws a ring; its release orders the
selected reclaimers to take the targets of the chosen kind inside it — METAL (a feature def with
metal, `+0xF0` > 0), ENERGY (`+0xEC` > 0), ALL (any reclaimable feature; the popup names it
**M + E**) or STRUCTURES (the player's own structures, and no feature) — split nearest-first and
balanced by queued work
(`tagpu_sweepgeo.c`, engine-free, checked by `tests/sweeptest.py` against a port of the mockup's
split). Which features a ring takes, the reclaimers' split inputs and the commit's removals and
appends are `tasim_sweep.c`'s rules over `WORLDQ` (`worldq.h`): the game reads and orders through the
engine's view (`tagpu_worldq.c`), the in-game wiki's simulation through the core's
(`tasim_worldq.c`), so a reclaim demo plays the game's rule. **STRUCTURES takes units, never a
feature, and the three feature kinds never a unit** (`tasim_sweep.c`, *A STRUCTURE THE RING TAKES*):
the seat's own live units (the view's unit op answers no other) whose type has no move class
(`WQ_DEF_ECON.building`, def `+0x22F` 0), finished or a nanoframe, not a selected reclaimer (a nano
tower given the order is not its own target), whose position is in the ring. Each is ordered as the
resolver's mode 12 answers a reclaimer for it as the **target unit** at its own position —
`RECLAIMUNIT`, or `VTOL_RECLAIMUNIT` for a reclaimer that flies — and a feature's answer there, or a
refusal, counts `mismatch=`. A structure's target carries `cell = −1 − slot`, which no anchor is, so
the removals and the no-twice rule match a unit reclaim by its target slot as they match a feature's
by its cell. Its time in the split is the unit reclaim's own: `0x438650`'s step at the selected
reclaimers' mean workertime, a hit every 16 ticks, `ceil(health / step)` hits (the veteran factor and
the target's armour left out: the model only balances the split); a queued unit reclaim adds that to
its builder's load. Its readout metal is what the reclaim credits, its metal cost times the part
built (`WQ_UNIT.built`, 1 − `+0x104`; [sim](../engine/sim.html), row 17), and no energy. The core's
world (the wiki) has no unit reclaim order, so a STRUCTURES commit there is refused. **ImpAI reclaims by the same rules**
(`impai_build.c`, THE RECLAIM; [ImpAI in the engine](impai.html), *The brain*): it takes its candidates
from `tasim_sweep_targets` with `SWEEP_IN.seat_sight` set, which replaces the click's mapped test
(`mapped_point`, the viewed player's bit) by what the feature draw shows the seat (`tasim_feature_drawn`:
every feature on explored ground, a `nodrawundergray` def only to its owner or in sight; [map](../engine/map.html),
*What the feature draw shows a player*), a feature on unexplored ground never taken, since ImpAI orders `RECLAIM`
by name, never asks the resolver and may know only what the game would show its player; it builds the target of a remembered feature with `tasim_sweep_target_of`; and it scores them by the
split's model, a reclaimer's inputs (`tasim_sweep_builder`) and its ticks to a feature
(`tasim_sweep_ticks`), the same two functions `builder_inputs` sums its load with. So both files run
in the simulation and are `engine-free sim` in `thread-split.allow`, with their features `sweep_rules`
and `sweep_geo`. **The split's inputs compute on SSE2 in
the game**, as in the wiki: each reclaimer's distances, its travel `(dd − reach) / speed` and its
running load (`tasim_sweep.c` `builder_inputs`, through `tasim_sweep_ticks`) and the split itself (`tagpu_sweepgeo.c`) are doubles,
and the `Makefile` builds every `tasim_*.c` and `tagpu_sweepgeo.c` with SSE2 in the DLL as the wiki's
hosts are built. Only one arithmetic on both sides makes the game and the wiki split a ring alike: x87
keeps 80-bit intermediates and rounds them wherever a value is spilled, so the same C built for it can
order two near-equal sums the other way. The game's split therefore differs from an x87 computation
only where two builders' loads or two targets' distances tie to within that rounding; it is, with the
snap's exact tie-break (`tasim_snap.c`, *THE DISTANCE IS EXACT*), one of the two places the game's
arithmetic follows the shared rule's rather than x87's ([the shared core's decisions](../impai/decisions.html)).
**Without Shift** the ring takes off, through the exact-removal root `0x439F80`, every node
a stock replace would (no `+0x42` bit 2) except a reclaim-family node on one of the ring's own
targets, which stays where it is; then it appends the rest, none twice, and the order disarms.
**With Shift** every order stays, the ring appends, reclaim stays armed and releasing Shift
disarms. A press and release under 7 screen px of travel is stock's click on that record, byte for
byte (it replaces the orders). A feature of the other kind shows the engine's "nothing" cursor and
a click on it orders nothing; under STRUCTURES every feature is of the other kind, and a click on a
structure is stock's unit reclaim. Right press or Esc while a drag's left press is held ends the drag
and keeps the order armed -- held as the window procedure passed the buttons, so a release
already on its way to the engine still commits; otherwise both are stock's (disarm). While armed, a popup off the RECLAIM gadget's row
picks the kind (four rows: METAL, ENERGY, M + E, STRUCTURES), the gadget's quickkey cycles it in
that order, and a tag beside the cursor names it (M, E, M + E, S); the kind is kept as
`reclaimkind=` in `impure.cfg`, STRUCTURES included. Under STRUCTURES the ring, its brackets and the
hovered structure's are orange (palette 198), the player's own buildings being what it takes. The sweep draws no queue markers of its own: what a ring
queued shows through the engine's order markers (`tagpu_order.c`) under Shift, as every queued
order does. On GDI reclaim stays stock. The engine side: the engine map's *The reclaim sweep's
engine side*.

| Seam | Mechanism |
|---|---|
| `0x4993BF` (`tagpu_route.c`) | **The router's 12-byte click-route stub**, which this module shares with the placement (§2.109) and the [formation move](formation.html): written at attach after all 22 bytes `0x4993BF..0x4993D4` match; `pushad`, `route_button(record copy, message)`, `popad`, the three ways of §2.109. `route_button` dispatches on `main+0x2CC3`: 14 → `tagpu_place_button`, 12 → `tagpu_sweep_button`, 2 → `tagpu_formation_button`, every other mode 0 (stock). In mode 12 a press on the ground (region bit 1) is consumed and is the ring's centre (`main+0x2CAA` of that record); the release past the threshold commits (1), below it is stock's click (2) |
| `0x499200` (`tagpu_route.c`) | **Before-observer on the in-play handler's entry** (stolen `A1 E8 1D 51 00 83 EC 18`), shared: it calls `tagpu_place_entry`, `tagpu_sweep_entry` and `tagpu_formation_entry`, each of which ends its own gesture when the record is handled in another mode, or (the sweep) when it is a move without the button that is not the press's stale move |
| `0x499297` (`tagpu_route.c`) | **The cursor chooser's call, re-pointed**: its `E8 rel32` (after `push eax` `50` at `0x499296`) is matched as `50 E8 84 3F FF FF`, decoded to `0x48D220`, and its rel32 rewritten to `cursor_handler`, a stdcall wrapper of one dword that calls `0x48D220` itself and hand the answer to `tagpu_sweep_cursor`, which returns it unchanged outside mode 12. In mode 12 it moves the drag's edge, returns `0x13` over the popup, and returns `0x13` for a feature the resolver would reclaim that is not of the chosen kind — the value the handler stores in `main+0x2CBE` and stock's click reads in the same call. The chooser's other call, `0x491D36`, lies in `0x491CC0`, which nothing calls, and is left alone. Nothing else in the tree writes the call |
| `0x43F0E0` | The order resolver, mode 12: asked once a cursor record, with no target unit, for the feature under the pointer when the kind is not ALL (whether a click would take it), never by the ring's enumeration, which applies the same rule itself, and once per builder before each order (the order byte is the builder's own: `RECLAIM`, `VTOL_RECLAIM`, `RESURRECT` for a feature; for a structure, asked with it as the target unit, `RECLAIMUNIT` or `VTOL_RECLAIMUNIT`). A refusal, or a structure's position answered with a feature's order, counts `mismatch=`, the self-check of the ring's enumeration |
| `0x43ADC0`, `0x439F80` | The commit, inside the click routing where stock's click calls its own root: removals first (without Shift), each node re-found by a fresh bounded walk and removed through `0x439F80` only while it still carries the action, position and flags the first walk read (else `stale=`), in descending place; then every target appended with `0x43ADC0(action, 1, unit, target, pos, 0, 0)` -- `target` NULL for a feature, the structure's unit for a structure, `pos` its position -- while the builder's list holds fewer than 1024 nodes (`listcap=` counts a builder that filled up). `0x43AFC0` is not used: with Shift it toggles off a same-action node within 16 units |
| `0x4958C0` | Stock's click tail, called after a commit that issued or removed anything, with Shift as its argument: bit 5 of `main+0x2CC6` with Shift, else mode 1, bit 5 cleared and STOP's radio reset (which drops RECLAIM's armed plate). It has no caller in the image; `main+0x531` and its `+4` are tested first because it reads them unchecked |
| `0x408090`, `0x485070`, `0x438760`, the feature grid | Read through the engine's view: the mapped test and the ground height per candidate feature. `0x408090` tests `1 << main+0x2A43`, the viewed player's bit, whatever record it is given, and the resolver's mode 12 tests the same bit for any unit, so the view asks it for the viewed seat and for the controlled one (`main+0x2A42`, the sweep's seat), whose commit that resolver judges by that bit; for any other seat it answers unmapped. The three family names (`0x5016C4`, `0x501B68`, `0x5052F0`) and a unit's two (`RECLAIMUNIT` `0x501B5C`, `VTOL_RECLAIMUNIT` `0x501B48`) once a view is opened -- a cursor record, a packet fill, a commit; and the grid `*(main+0x14287)` with its W×H, defs and count read and bounded every call (the hop's anchor bounded too, per axis, which the engine's own lookup does not) |
| `tagpu_shield.c` key and button paths | `WM_CHAR` (real, injected through `deliver_key`, and `WM_TAGPU_CHAR`) → `tagpu_sweep_char`: Esc during a drag ends it, the RECLAIM gadget's quickkey (matched as the engine matches it, through `tolower`/`toupper`) cycles the kind while armed and goes no further — the engine would toggle RECLAIM off. Not while a modal screen, the chat or a textfield owns the keyboard (`main+0x37EBE & 0x865`, `main+0x2BEE & 0xE0`, `main+0x57D`). Buttons (real while the shield lets them through, injected through `deliver_engine`) → `tagpu_sweep_mouse`: a right press during a drag, and a left press on the popup as it was last drawn, are taken with their releases before the engine has a record of them (the right press's engine path `0x4993AC` is the recorder's). Focus loss → `tagpu_sweep_cancel`. Game thread |
| `tagpu_packet_pub.c` → `PK_SWEEP`, `PK_SWEEPITEM` | At most one header (flags RING / POPUP / HOVER / ARMED, the kind, the hot row, the art style, the popup's and the tongue's screen rects, the ring's centre and radius, the readout's counts and sums, four palette indices: the kind's -- 224 METAL, 208 ENERGY, the GUI green `gui[0x0A]` for ALL, 198 orange for STRUCTURES --, the ring's, the GUI green but under STRUCTURES orange, the text and black; under STRUCTURES `nwreck` counts the structures) and its items (20 B each: up to 256 ring points, up to 1024 bracketed targets, the hovered feature or, under STRUCTURES, the hovered structure, the unit the hover query left in `main+0x2CBA` when the ring's rule takes it), copied by value. The acquire bounds every field (`tagpu_packet.c`); an item table rides only beside its header; a cut sets `TAGPU_PK_TRUNC_SWEEP` (`0x2000000`) |
| `tagpu_mark.c` `gather_sweep` (Vulkan) | The marker pass draws the ring (dashed 6/4), the brackets (the feature's drawn sprite, one px outside it; a 3-D wreck by its footprint and height; a structure by its footprint round its position, from the far edge or its model's top -- the type's `TAGPU_PK_UTYPE.top_px` -- to the near edge) and the readout (`[KIND]`, with ALL as `[M + E]`, counts -- `N STRUCTURES` under STRUCTURES --, `+M METAL +E ENERGY`, or `NO … HERE`) in the cursor layer with fog off: 3 device px of colour with 1 px of black each side at any zoom, HUD scale and supersampling; the readout's glyphs on the game-pixel grid, so a line centred on an odd width or drawn at a fractional zoom stays whole (`text_quad`). Counter `mark: … sweep=N swover=V` under `tagpu_mark.on=log` |
| `tagpu_gui_surf.c` `sharp_sweep` (render thread) | The sharp layer draws the popup (plate, tongue, four rows) and the cursor's kind tag from Impure's art (`art/ui/<style>/sweep-*`, put into the UI atlas on first use) before the cursor, at the packet's rects times the layer's scale; the tag at the cursor's device point + (13, 20) × `cursorscale=`. A style without its own entries falls back to retail |
| `TAGPU_CMD_SWEEP` in the command record | **Render thread writes, game thread applies.** `sharp_sweep` records what it drew (`drawn`, `pass`, the popup's rect and the four rows' rects, game-frame screen px with the HUD scale applied); `tagpu_zoom_frame_end` copies it into the record (`tagpu_gui_sweep_cmd`); the game thread takes it where the record is applied, before every in-play draw (`tagpu_packet_pub.c` → `tagpu_sweep_take`), bounds each rect and keeps it as `s_drawn`. A LEVEL: a later record replaces it; a record whose sharp layer did not run (`pass` 0) keeps the last. The popup's clicks and the cursor's `0x13` over it are tested against `s_drawn` only, the popup the player saw |

**The popup's anchor.** The RECLAIM gadget is found again on every use by the engine's own rule:
the first button (id 1) of the top screen `[[main+0x531]+4]`, records 1..count (count bounded to
512), whose name contains `RECLAIM` (`0x49FE60`'s and the arming's substring test). The popup
(124×93 at x 129, a row a kind) is centred on the gadget's absolute rect (`ControlsAry[0]`'s
`+0x13/+0x15` plus the gadget's), clamped into the world band, and is magnified about the origin by
the HUD's q8 as the panel is. It is shown only when the gadget is active, not greyed, and lies on
the panel the player sees; otherwise there is no popup and no quickkey cycling, and the ring and
the filter work with the remembered kind. One line `sweep: anchor gadget=… rect=… popup=… q8=…`
when it changes (retail at 1024×768 with the HUD scale off, the line `sweep_regression.py popup`
expects; MEASURED 2026-12-17: `ARMRECLAIM rect=5,300,54,30 popup=129,269,253,362`).

**Threads and lifetimes.** Everything but the sharp layer's drawing is game-thread state, read and
written inside the in-play handler, the window procedure and the publisher; the render thread sees
copies (the packet) and hands back values (the command record). The unit array, the player block,
slots and def indices are bounded by `tagpu_route_world` (the placement's view, moved to the
router); the rules see the lists only as values the engine's view copies, its walk bounded (16384)
and stopped at a node another unit owns; builders are held as slots and the view re-derives each
before every root call; no node pointer survives `0x439F80`. The
feature grid and defs live from LoadMap to the teardown, both on this thread. A puppet seat refuses
every hook. `thread-split.allow` lists `tagpu_route.c` and `tagpu_sweep.c` as `publisher
presentation` (the owner's decision, as for the placement).

**Replay.** Presentation only: no simulation state is declared, and a commit's effects are order
nodes the recorder keeps. A click under the threshold goes through `0x4995B3` and is recorded as
stock's; a ring records no click. The module plays no sound; stock's arming plays `specialorders`
(`0x419F9D`) on the recording machine only, so the test group `sweep-basic`
(`scenarios/sweep-basic.json`, `tools/sweep_regression.py replay`) arms reclaim at most twice and
needs no `replay-absent.tsv` row: a METAL ring, then, Shift held through both, a STRUCTURES ring over
the scene's two solars and an ENERGY ring whose split reads the unit reclaims queued before it, so the
recording carries the solars' reclaim to their end.

**Open:** a 3-D wreck's bracket is its footprint and height, not its projected model; the popup's
art is a stand-in (`tools/sweepart.py`), owner art pending; the prototype's STRUCTURES readout
(`.data/reclaim-buildings-prototype`, the owner's variant A) counts each type and the income the ring
loses, and the game's says only `N STRUCTURES` and the metal; the in-game wiki's popup keeps three
kinds and names the third ALL; the route dots of a queued reclaim
follow stock's rule (the hovered or GUI-shown unit only), the reclaim cursors show for every
selected builder under Shift; the bottom bar still names a feature of the other kind under the
pointer (`main+0x2CBC` is left alone); GDI has no sweep. The mod HUDs' RECLAIM buttons (Escalation,
Total Mayhem, ProTA, TA Zero, Twilight: `(7,479)` in the file, `(7,607)` on screen, from a scan of
the setups' `.gui` files, 2026-10-26) are covered by the anchor rule but were not run in game; on a 600-high screen a 640-tall panel puts RECLAIM off
the surface, so no popup there [INFERRED from the rule, not run].
