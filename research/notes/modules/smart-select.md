# Smart select

A left box selects the army in it before anything else: the units that move and are not builders.
Only a box with no army in it selects its mobile builders, and only a box with neither its
buildings. A port of BAR's *SmartSelect* widget, with BAR's keys held at the release; while the
box is dragged, the units the release would leave selected are drawn selected. And a left
double-click on one of the player's units selects every unit of its type on screen, as in TADR
and BAR.

*A module note: it states the module as it is now. A landing that changes the module edits its section here in place; what the landing measured and what its review found go to the commit, its `landing-review:` note and the gate's plan note.*

Addresses are VAs for our pristine build (ImageBase `0x400000`, md5 `8e74a1dffa1f5988624c52048f5b20cd`). `main` = `*(void**)0x511DE8`. The engine side is in the engine map: the box release, `0x48C390`, the click on a unit `0x48C7F0` and the double-click's message in [input](../engine/input.html) (*The in-game mouse buttons*), the unit record's `+0x110` bits in [units](../engine/units.html), the FBI flags in [keys](../engine/keys.html) (*Unit FBI keys*).

## What it does (`tagpu_smartsel.c`, `tagpu_route.c`)

**The classes**, from each unit's own data, so a mod's units are classed with no list:

| class | the rule | what lands there |
|---|---|---|
| army | moves (not a building) and is not a builder | combat units of every kind, scouts, radar and jammer units, transports |
| builders | moves and is a builder (def `+0x241` bit 6) | constructors, the commander |
| buildings | `+0x110` bit 29, the engine's own "structure", set at creation from bmcode 0 | every building, a mod's nano tower included |

A plain box takes the first class it holds any unit of, army before builders before buildings.

**The keys held at the release** (they combine as in BAR):

| key | the box |
|---|---|
| Shift | adds every unit in the box to the selection, no class rule; never deselects (stock's Shift toggles) |
| Alt | the army's units with a weapon only -- any slot, the extra weapons' 4 and up included (`tagpu_weapons_type_weapon`; the engine's armed bit covers weapon1..3 alone) |
| Z | only units of a type already in the selection, read before the box changes it |
| Ctrl | deselects every unit of the player's in the box; no class rule, and Alt and Z do not narrow it |

Shift with Alt adds the armed army; Shift with Z adds the matching types. **Space is not a key
here**: held, it shows the stock Kills/Losses box and slides the scoreboard out for as long as it
is down (`0x4C1B80(0x20)` polled at `0x4689F5` and `0x494944`), so a drag would carry it.

A single click, Ctrl+Z, the Ctrl+digit groups and the select-all keys are stock's:
none of them goes through `0x48C390`. A double-click is the module's (below).

## How it works

**One redirect.** The box release calls `0x48C390` once, at `0x49944C`; `tagpu_route.c` re-points
that call to `box_handler`, which asks `tagpu_smartsel_box` and calls `0x48C390` itself when the
answer is -1: the option off, or no world view (out of play, or the watched seat is a replay
puppet, which `tagpu_route_world` refuses). Off, the box is stock's byte for byte, Shift's toggle
included. The redirect is installed only over the retail function: the call must decode to
`0x48C390` and the function's 0x305 bytes, entry to `ret 4`, must carry the retail exe's CRC-32, so
an exe whose box another patch has changed keeps its own (the log says which).

**The engine's function with the take changed.** `tagpu_smartsel_box` is `0x48C390` in C: the same
four tests per unit (selectable, fully built, not give-locked, carried by nothing or by an air
pad), the same box compare, the same count, the same marks for the `n` key, the same page-router
request and the same sound (one unit's reply, or "SelectMultipleUnits"). What differs is which
units the box writes, and that its write is an OR (a clear under Ctrl) where stock's Shift toggles.
So the panel shows the page a stock box would leave for the same selection, and every reader of
the selected bit -- orders, the selection rects, formation move, Quick Build, the reclaim sweep,
the recorder -- sees an ordinary selection.

**The box without the eye.** The engine projects the box's corners and each unit's anchor into
view units and adds the eye to both sides of each compare; the module compares world x with world
x and `z − altitude/2` with the same of the corners, which is the same test.

**Bounds.** The world view bounds the unit array, the player's block and the def array against the
engine's counts. A unit's def pointer and its carrier pointer are bounded to a record of their
array before they are read through; a carrier that is not a slot fails the test where the engine
would read it. HotUnits' count is held below the slot count -- the list is allocated at 10 × MaxUnits entries, one fewer than the slots (`0x485568..0x485596`) -- and each slot number to the array.

**Keys.** Shift and Ctrl come from the release's mouse record (`+8`, `MK_SHIFT` and `MK_CONTROL`);
Alt and Z from `fake_GetAsyncKeyState`, which answers injected input through the shield.

## The preview (`tagpu_smartsel.c`, `tagpu_packet_pub.c`, `tagpu_native.c`)

**While a box is dragged, the selected look follows what the release would leave**, keys and all:
a plain box over a mixed group marks its army alone, a Ctrl box unmarks what it covers, and the
mark moves with the cursor and the keys.

**The game thread decides, the packet carries it.** The frame packet's publisher
(`tagpu_packet_pub.c`, on the game thread) calls `tagpu_smartsel_preview_frame` once per draw,
before its units walk. It answers only when the release in front of it would run smart select:
the router installed the redirect (`tagpu_route_ok`, so an exe whose box is not the retail
function gets no preview), and the same tests, read from the main block, that the release
decision `0x499348..0x499441` makes -- no minimap drag (`+0x2CC6` bit `0x10`), no view mode owning
the mouse (the DWORD `+0x2CDF`), nothing armed (`+0x2CC3` = 1), a box open (`+0x2CC6` bit `0x08`),
and past the click window: the press stamp `+0x2CB6` plus `0x19` reached by the clock `0x4B6340`, or
the corners `+0x2C92`/`+0x2C9E` 32 or more apart in x or z. Then it runs the box's own setup and
rule over every slot, with Shift and Ctrl read the way Alt and Z are (the release's mouse record
does not exist yet), and keeps one bit a slot. Each unit's packet entry gets `bsel`: `IN`, `OUT`,
or `NONE` when no box would run; a slot outside the controlled player's block is `OUT` for a
plain box (it clears the rest of the selection) and `NONE` under Shift or Ctrl. A box that would
leave no takeable unit selected answers 0, and the release then deselects every slot (`0x48BD00`
after the test at `0x499451`), so then every slot is `OUT`. The clock reads `*0x51FBD0` with no test
of its own; the preview tests it first, and asks the option's files last, so a frame with no box
open touches no file. The renderer
(`tagpu_native.c` `shown_selected`) draws the selection rect and the strategic icon's selected
frame from `bsel` when it is not `NONE`, from bit 4 otherwise.

**It writes nothing of the engine's**, and it adds no cross-thread read: the main block and the
unit array are read on the game thread, as the release reads them, and the answer reaches the
render thread inside the packet the exchange already hands over. The bit array is sized for the
largest slot count the unit limit allows (`10 × TAGPU_LIM_UNITS + 1`); a world view with more
slots gets no preview.

## The double-click (`tagpu_smartsel.c`, `tagpu_route.c`)

**A left double-click on one of the player's units selects every unit of its type on screen**;
with Shift held it adds them to the selection. On screen is the engine's HotUnits list, the units
the last draw culled into view; Ctrl+Z, stock's, takes the type across the map. It has no switch:
`smartselect=` governs the box alone.

**Stock receives the double-click and drops it.** TA's window class has `CS_DBLCLKS` (style 8,
stored at `0x4B5B89`), so Windows sends the second press as `WM_LBUTTONDBLCLK`, which reaches the
in-play handler as a record with message `0x203`. The `0x203` opens no box -- in mode 1 only a
`0x201` does (`0x4994A0`, whose `jne` goes to the frame `0x4995B8`) -- and in every other mode the
route sends anything but a `0x201` to the frame (`0x4993C5`).

**The first press decides.** Windows sends a `0x203` only in place of the press that follows a
press and its release, so the window's press before it is the double-click's first, and only that
press tells what the gesture was: with an order armed (Guard, Move, Repair, Reclaim) the press itself is
the click, which places the order and, without Shift, sets the mode back to 1 (`0x4990AE`), so the
`0x203` that follows arrives in mode 1 under `cursorselect` like a selecting one. The module keeps
the first press's verdict: the slot it was over when it came with nothing armed (`main+0x2CC3` =
1), on the world view with no box open (`main+0x2CC6` bit 1 set, bit 3 clear) and under
`cursorselect` (`main+0x2CBE` = `0x0F`) -- a press that opens the box whose short, still release is
the click `0x48C7F0` on the hovered unit -- else none.

**Which press is the first: the mouse ring's tags.** Not every press reaches the handler: the GUI
pump pops a press inside its panel, an Impure control (the sprocket, the share tick, the HUD, the
drawing board, the reclaim popup) consumes one before the engine sees it, a full ring drops one,
and the handler is not run for a minimap hold or a view mode. So the verdict is kept with the
press's identity, which the router reads off the game thread's own order (`tagpu_route.c`, *THE
RING'S TAGS*): `tagpu_shield_wndproc`, which `fake_WndProc` calls first for every message, counts
the window's presses, real and injected; the ring's one push `0x4B5F51`, redirected, gives each
record the ring takes a new id in a tag of its slot, and a `0x203` the id of its first press when
the last press the ring took was a `0x201` under the window's previous press; IdleTick's peek
`0x49999C` and pop `0x4999C4`, redirected, name the record the handler is then called with
([input](../engine/input.html), *Which record IdleTick hands the in-play handler*). A `0x203` acts
only on the verdict of the press it names, so a press the stub never saw -- whoever took it --
cannot lend its verdict to a later one. A `0x203` acts once: the handler can be handed the same
record twice, and the verdict is the first sighting's (by the second, the press has opened the box,
`0x4994B4`). The double-click needs all three ring calls installed: an exe whose bytes at any of
them differ keeps stock's double-click, which does nothing. A slow first press that became a box is not told apart: Windows pairs two presses
only inside the double-click time, normally shorter than the click window's 25 ticks.

**Where it runs.** The router's stub on the right-press branch `0x49939B`, which every record
reaches but a minimap hold's (`0x499350`) and a view mode's (`0x49938F`), asks
`tagpu_formation_right` first and, when that answers 0, `tagpu_smartsel_button`, which notes a
left press's verdict and takes a `0x203` only when its own record would select the same unit the
first press was over: the same mode, region and cursor tests, which hold for a record on the world
view in mode 1 because the handler's head ran the hover query and the cursor chooser for it, and
the hovered slot `main+0x2CBA` one of the controlled player's units that passes the box's four
tests. Taking it sends the record to the frame, where stock would have sent it. A replay's puppet
seat is refused, as for the box.

**`0x48C7F0` widened to the type.** What it writes is what the engine's click on a unit writes:
without Shift every slot's bits 4, 6 and 7 cleared and `0x491D70(0)`; then bit 4 on the clicked
unit and on every HotUnits slot of the controlled player whose def pointer is the clicked unit's
and which passes the four tests; the shown unit zeroed, the marks rebuilt from HotUnits as after a
box, and the page router's request set, so the panel shows the page the selection calls for. The
sound is the selection's -- the one unit's reply, or "SelectMultipleUnits" -- and only when the
double-click selected a unit the click had not, so a type with one unit in view stays silent
after the click's own reply. HotUnits' slots and count are bounded as the box's marks bound them.

**Driving it.** Injected clicks do not pair: tacli's `dblclick` token (`tagpu_input.c`) posts what
Windows sends -- press, release, `WM_LBUTTONDBLCLK`, release -- through the shield, which hands the
`0x203` to the engine, to the wiki as a press and to the share tick, and not to the
render-options sprocket, as the real path does. `dblpress` posts the `0x203` and its release
alone: a double-click whose first press something else took.

## Not simulation

The selected bit is the viewer's own: `replay-layout.tsv` drops `+0x110` bit 4 and the marks, and
the recorder keeps the selection as a presentation stream (RK_SELECT). The box and the double-click send nothing: the
sound's second argument is 0, and `0x47F0C0` sends only when it is non-zero. A replay's puppet seat
gets stock's box.

## The setting

`smartselect=` in `impure.cfg`, `on` by default, and the in-game panel's *Smart select* row; its
levers `tagpu_smartsel.on`/`.off` win over the key, and under `tagpu_defaults.off` the store is
ignored and the box is stock's ([settings](settings.html)). Read at each release. The
double-click has no switch: neither the key nor the levers reach it.

## Tested by

`tools/smartsel_regression.py <instance> --launch` on `scenarios/smartsel-basic.json`: a row of
two Peewees, a Seer, a construction kbot, a solar collector and a light laser tower on Comet
Catcher's plateau, the world held. Each case is a left drag at zoom 1, and the selection is read
from every unit's bit 4 in one snapshot: the army (the unarmed Seer included) and the group page;
the builder and its build page; the buildings; Alt's armed army; Shift's add with the earlier
selection kept; Ctrl's deselect; Z's types; the row off (stock's box, all six) and on again. The
preview's cases hold a drag open across the six and read the selection rects the unit pass drew
from its heartbeat (`native: vulkan lane handed over frame N: ... sel=drawn/selected`): with
nothing selected the army's three rects held open and three units selected after the release, and
with everything selected a Ctrl box over the army leaving the other three's rects. The
double-click's cases, each a `dblclick` at a unit's anchor: with nothing selected, pw1 takes the
two Peewees in view and leaves pw3, a third Peewee 650 world units north of the row and out of
view; with the builder selected, a Shift double-click on pw2 adds the two Peewees; with the
*Smart select* row off, the double-click still takes them; with the builder selected and Move
armed (`m`), a double-click on pw1 places the order and leaves the builder alone selected. Then
the `0x203` alone (`dblpress`) after a click on pw1: with a press on the side panel between,
which the GUI pump takes, pw1 stays alone selected (the `0x203`'s first press is the panel's);
with nothing between, it takes the two Peewees. With the id check removed, the first of those
takes the two Peewees (a negative control, run once).

## In the in-game wiki

The wiki stage's box is the same rule (`tagpu_wikisim.c`, *THE BOX IS SMART SELECT'S*), so a
demo's box selects as the game does, and the stage marks a dragged box's catch as the preview
does. The stage classes a unit by the figures its other rules read -- WorkerTime for a builder,
MaxVelocity for a building -- and Alt reads the unit's `armed` figure, set when any of its weapon
slots names a weapon ([ingame-wiki](../ingame-wiki.html), the data format). The *Smart Select* entry
(`tools/wiki/gen-smartselect.mjs`, under *Quality of Life* › *Selecting*) plays a plain box, a box
with no army, one of buildings, Shift, Ctrl and Z; Alt has no demo, as the ten casts hold no
unarmed army type for one to leave out.

## Gaps

- The preview changes the selected look alone. The weapon range rings, the build panel and an
  order given during the drag follow the selection as it is until the release.
- Under the GDI oracle the engine draws its own selection marks, and there is no preview.
- A Z box with nothing selected takes nothing, as BAR's does: there are no types to match.
- The in-game wiki's stage has no double-click, and its *Smart Select* entry does not show one.
- The double-click is driven through the injected path alone: the hardware path (Windows pairing
  two presses into `WM_LBUTTONDBLCLK` for TA's class) reaches the same record and was not driven,
  since the tests never move the desktop's pointer. Interface Type 0 was not driven either.
