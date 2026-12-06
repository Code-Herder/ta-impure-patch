# Smart select

A left box selects the army in it before anything else: the units that move and are not builders.
Only a box with no army in it selects its mobile builders, and only a box with neither its
buildings. A port of BAR's *SmartSelect* widget, with BAR's keys held at the release.

*A module note: it states the module as it is now. A landing that changes the module edits its section here in place; what the landing measured and what its review found go to the commit, its `landing-review:` note and the gate's plan note.*

Addresses are VAs for our pristine build (ImageBase `0x400000`, md5 `8e74a1dffa1f5988624c52048f5b20cd`). `main` = `*(void**)0x511DE8`. The engine side is in the engine map: the box release and `0x48C390` in [input](../engine/input.html) (*The in-game mouse buttons*), the unit record's `+0x110` bits in [units](../engine/units.html), the FBI flags in [keys](../engine/keys.html) (*Unit FBI keys*).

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
none of them goes through `0x48C390`.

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

## Not simulation

The selected bit is the viewer's own: `replay-layout.tsv` drops `+0x110` bit 4 and the marks, and
the recorder keeps the selection as a presentation stream (RK_SELECT). The box sends nothing: the
sound's second argument is 0, and `0x47F0C0` sends only when it is non-zero. A replay's puppet seat
gets stock's box.

## The setting

`smartselect=` in `impure.cfg`, `on` by default, and the in-game panel's *Smart select* row; its
levers `tagpu_smartsel.on`/`.off` win over the key, and under `tagpu_defaults.off` the store is
ignored and the box is stock's ([settings](settings.html)). Read at each release.

## Tested by

`tools/smartsel_regression.py <instance> --launch` on `scenarios/smartsel-basic.json`: a row of
two Peewees, a Seer, a construction kbot, a solar collector and a light laser tower on Comet
Catcher's plateau, the world held. Each case is a left drag at zoom 1, and the selection is read
from every unit's bit 4 in one snapshot: the army (the unarmed Seer included) and the group page;
the builder and its build page; the buildings; Alt's armed army; Shift's add with the earlier
selection kept; Ctrl's deselect; Z's types; the row off (stock's box, all six) and on again.

## Gaps

- The keys are read at the release. BAR reads them as the box is dragged and shows what the
  release would take; the band box here does not preview the filter.
- A Z box with nothing selected takes nothing, as BAR's does: there are no types to match.
