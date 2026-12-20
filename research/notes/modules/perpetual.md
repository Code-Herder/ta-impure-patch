# The main menu's Perpetual Obliteration widget

A plate in the upper right corner of the shell's main menu: the *Perpetual Obliteration Online*
title, an ENTER button that glows under the pointer and darkens while held, and a status line
with a lamp that reads online or offline. It is drawn only when `tagpu_perpetual.on` is beside
`TotalA.exe`; without the file nothing is drawn and no input is taken.

*A module note: it states the module as it is now. A landing that changes the module edits its section here in place; what the landing measured and what its review found go to the commit, its `landing-review:` note and the plan.*

## What it does not do yet

- **ENTER has no action.** A release inside the button logs `perpetual: ENTER` and nothing else.
- **The status is the lever's token.** `online` in the file makes the line read
  `SERVER ONLINE // ACTIVE WORLD MAP`, anything else `SERVER OFFLINE // DISCONNECTED`. No server
  is contacted.
- **The placement is measured for the retail main menu.** With the lever present the widget is
  drawn over any setup's `MAINMENU.GUI`, at the same place.
- **It needs the UI layer's composite** (the Vulkan lane with `gui.on`): the fact that a frame is
  the main menu's travels with that composite.

## The files

| file | thread | what |
|---|---|---|
| `src/tagpu_perplay.c` | render | the layout: the plate, the button's two state pictures and the status line's picture as HUD ops, and the button's hot rect; pure, no engine memory |
| `src/tagpu_perpetual.c` | both | the lever, the press and release rule (game thread), the held flag and the button's box (one lock) |
| `src/tagpu_wikistate.c`, `menu_present` | render | builds the page into the wiki layer of the HUD pass on a frame whose composite is the main menu's |
| `src/tagpu_gui_hook.c`, `shell_menu_on_top` | game | whether the main menu is the top screen, taken at the flip |
| `art/wiki-full/kit/parts/perpetual_*.png` | | the painted parts, `whole` entries of the wiki kit (`tools/hudart/fit.py --set wiki` fits them into `art/wiki/kit`) |

## Which frames draw it

The widget lies over the main menu's picture and over no other screen's, by an ordering rather
than a test at draw time. At each flip the game thread records in the flip's own marker whether
the flip showed the main menu: not an in-play flip, not a movie's flip, and the engine's top screen
named `MAINMENU.GUI` (the comparison `GUICONTROL_IsOnTop` `0x4AB060` makes: 16 bytes of the top
screen's first record's name, without regard to case). The marker crosses in the flip's `PK_FRAME`, the render thread's
drain keeps it with the twins it has drained up to that flip, and it reaches the HUD pass in the
hand-over of the composite drawn this frame (`TAGPU_GUIHAND::shellMenu`,
`tagpu_gui_shell_menu`). `menu_present` lays the widget out on that word and nothing else, after
the Mods screen, which lies over the menu and hides the widget while it is open. The word is the
hand-over's as published; the pass may still not draw that composite (it is behind after a start,
or its build failed). So the pass records the widget, and posts its button, only on a frame whose
composite it has recorded (`tagpu_vk.c`, `tagpu_wikistate_menu`): no main menu's picture, no
widget.

MEASURED 2026-12-08 on the reference setup, 60 fps lossless window recordings of a 1280x960
window scanned frame by frame: main menu to `SINGLE.GUI` and back, the Mods screen opened, the
INTRO movie played from the menu. The widget is present on every frame that shows the menu and
absent from every frame of another screen and of the movie.

The composite's own transitions show under the widget as they show under the rest of the menu:
on the one frame where the menu is still presented under the movie's palette, and while the menu
is presented again after the movie before its colour is restored. Seen once and not reproduced
in three further plays, with the lever present and absent: the menu's flips after a movie
composited black for 40 frames, with the widget drawn over the black. That was before the widget
was held to a recorded composite; whether those frames recorded one, black, was not established.

## Input

The button's box is the hot rect of the frame last presented, in client pixels, posted by the
render thread when the pass draws the widget and withdrawn by the first present whose frame does
not, and by a frame the overlay sits out (`tagpu_overlay.off`, a level's teardown). A left press is the button's when, on the game thread at the press: the lever is present,
the press carries a client point (a device token or the real mouse), the main menu is the engine's
top screen, the Mods screen is closed, and the point is inside the box. The press and its release
are then kept from the engine. The release acts when the same holds at the release; a release
elsewhere ends the hold with no action. A release that never reaches the widget (the Mods screen
opened by its key during the hold takes it) leaves the button drawn held until the next press, or for a real press the next real move
with the button up, either of which ends the hold; the next press's release is
then the engine's own. Hover is the render thread's own: the last client point
against the hot rect's snapped edges, the same edges the hit map carries.

Two values cross the threads under one lock (`tagpu_perpetual.c`): game to render, whether the
button is held; render to game, the box or none.

## Layout and art

Lengths are HUD units, viewport height / 720, so 1.5 units a shell pixel on the 640x480 menu.
The plate is 250.5 units wide (its painting 1325 x 906, 5.29 painted pixels a unit) with 11.7
units between it and the viewport's top and right edges. On the painting the button's frame,
which a press must land in, is (320, 546) 815 x 217: the lugs at its sides are not the button.
A state's picture, lugs and glow included, is 1023 x 314 at (215, 497). The status line's
picture, 747 x 84, lies at (339, 759) in the recess under the button.

The parts are cut from the kit sheet by the sheet's own alpha (its glow and lamps are
translucent in the file): the plate, the three button states, and the two status lines, each a
lamp with its lettering.

**A change of state moves nothing, by two things.** The sheet's three states are one painting at
one size, but not a whole number of pixels apart: by the median over lettering, screws, rims and
lugs the hover lies 0.64 of a painted pixel above where whole-pixel registration puts it, the
pressed state 0.08. The cut registers each on the default to that fraction and writes all three
on one canvas (`perpetual_enter`, `perpetual_enter_hover`, `perpetual_enter_down`). And the
layout draws whichever state it is in one box: the draw snaps a picture's four edges to device
pixels, so three pictures in one box share their edges at every screen size, where a default
baked into the plate would lie on the plate's snapped edges and the others on their own.
The plate's own painted button, the same painting 1.013 times larger, stays under them; the
canvas is scaled by that factor and placed where the default registers on it.

MEASURED 2026-12-09 on the reference setup, window grabs at 3840x2160 and 1600x1200, each state
against the default by its lettering and screws: within 0.15 device pixel at both sizes. The
left and right rims of the face differ between the sheet's states by up to a painted pixel,
which is the painting.

`perpetual_status_on` and `perpetual_status_off` share one canvas, so the lamp does not move.

## Driving it

`tools/tacli arm <i> perpetual.on=online` (or `perpetual.on` for offline) before the launch, on
an instance with the UI layer (`--defaults`). The button takes device tokens: `dmove:`, `ddown:`,
`dup:`, `dclick:` (`references/levers.md` of the ta-drive skill has its position).

## The mode behind the button

Nothing of the mode is in the DLL. Its rules are tried in a browser prototype,
`tools/perpetual/proto`: plain ES modules with no build step, served by its `run.sh`, one file a
rule under `src/sim/systems`, the numbers in `src/config.js`, and scripted checks under `test/`
that play the rules without a page. Its `README.md` is the map: the rules it has, where each
lives, and what it leaves out. The unit pictures it draws are rendered from an install's models
into `renders/`, which is ignored; without them it draws plain shapes.
