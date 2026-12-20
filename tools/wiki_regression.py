#!/usr/bin/env python3
"""The in-game wiki in the game (tagpu_wiki.c; research/notes/ingame-wiki-plan.md, landings 2 to 5):
its button, its window, the input it takes while open, the pause it holds in single player, the
page's controls and the demos playing on the stage.

    wiki_regression.py <instance> sp --launch         a single-player skirmish, not recorded
    wiki_regression.py <instance> page --launch       the page's controls, single player
    wiki_regression.py <instance> demos --launch      the demos: parity, clock, controls, captures
    wiki_regression.py <instance> try --launch        Try it yourself, driven through the stage
    wiki_regression.py <instance> recorded --launch   a live recorded skirmish: the rewind button
    wiki_regression.py <instance> asset --launch      the 3D asset load, against the native one
    wiki_regression.py <instance> stage3d --launch --shots DIR
                                                      the stage's ground in 3D, against the mockup
    wiki_regression.py <instance> units --launch --shots DIR
                                                      the stage's units in 3D, against the mockup,
                                                      and a reclaim in the game
    wiki_regression.py <instance> cursor --launch --shots DIR
                                                      the stage's cursor, the game's own sprite,
                                                      against the mockup and the player's cursor
    wiki_regression.py <instance> watch --launch [--shots DIR]
                                                      Watching, a frame:game entry: its replay, the stage
                                                      HUD and Try it's presses on it
    wiki_regression.py <instance> rewind --launch [--shots DIR]
                                                      Rewind a skirmish, a live entry: its live frame, the
                                                      records, and Try it's rewind, fork and world input
    wiki_regression.py <instance> takeover --launch [--shots DIR]
                                                      Take over a replay, a takeover entry: its frame, the
                                                      records, and Try it's lanes, takeover and world input
    wiki_regression.py <instance> players --launch [--shots DIR]
                                                      Players and the camera, a players entry: its frame with a
                                                      camera, the records and the view, and Try it's Players set
    wiki_regression.py <instance> techtree --launch [--shots DIR]
                                                      the Tech tree: the tree drawn, picked on, panned,
                                                      zoomed, fitted, All links and About
    wiki_regression.py <name> mp                     a two-player network game on Wine, started by
                                                      tools/compat/tacompat.py's launcher
    wiki_regression.py all|<setup>[,<setup>...] mods --shots DIR
                                                      the 3D stage and the sidebar under each
                                                      setup of the compatibility suite, one game
                                                      a setup
    wiki_regression.py - offline [--offline-jobs N]   the offline checks, no game: OFFLINE_CHECKS,
                                                      on the slots of the run lock they are granted
    wiki_regression.py - gate --shots DIR [-j N] [--resume]
                                                      all of it at once, every lane a process: the
                                                      offline checks on slots of the run lock of
                                                      their own, from the moment they are granted,
                                                      and under one hold of the run lock, taken when
                                                      it is free, each single-player mode on its own
                                                      instance and X server and each setup of mods,
                                                      the longest first (gate); --resume goes on
                                                      with the gate an earlier sitting left in DIR,
                                                      its kept lanes read back (RESUMING A GATE)

`sp` and `recorded` play scenarios/place-basic.json at --res (default 1920x1080) with the launch's
hold (tagpu_hold.on), held at GameTime 120 and then let run, under the run lock (tools/runlock.py).
The shield is armed, so every device injection (`dmove:`, `dclick:`, `drclick:`, `ddown:`/`dup:`)
walks the shield's injected path, the one tagpu_wiki_mouse sits on. `mp` builds the compatibility
suite's two retail instances on their own DirectPlay port and holds the lock as well.

What the game says is read from the wiki's own state dump (tagpu_wiki.dump -> tagpu_wiki.json: open,
the pause, the hit map of the last frame drawn, the engine screen and the viewport), its log lines
(`wiki: open at ...`, `wiki: closed (...)`), and engine memory through `tacli peek`: GameTime
main+0x38A47, the pause bit main+0x38A51 bit 0, the eye main+0x1431F/+0x14323, the key ring's
indices 0x51F48E/0x51F492, a unit's selection bit (+0x110 & 0x10) and its orders (Check.orders).

THE MARGIN is the world between the window (90 % of the screen, centred) and the screen's edge. The
ARMCK is brought into it with the camera, and every margin point is used twice: closed, as the
control that shows a click there selects, deselects and orders; open, where the same click must do
nothing.

sp, in order:
  (a) closed: the button sits in the rewind button's slot (no recording), 28 bar pixels square,
      its right edge 47 bar pixels from the screen's; device clicks on the ARMCK and on bare ground
      in the margin select and deselect it, and a right click there orders it;
  (b) a device click on the button opens the window: the dump says open and paused, GameTime
      stands still over 2 s, the pause bit is set;
  (c) left and right device clicks on the margin, over the selected ARMCK and over bare ground,
      leave the selection and its orders unchanged;
  (d) an arrow held 1 s and a device move held 1 s on the screen's last column leave the eye where
      it was; the Pause key leaves the game paused; the key ring's two indices stay equal;
  (e) the Esc press leaves the window open, its release closes it; the pause bit is clear and
      GameTime runs; an arrow held 1 s now moves the eye (the control for (d));
  (f) reopened, a press on the close button released over the ARMCK closes it and leaves the
      selection as it was;
  (h) a right button pressed on the margin before the open and released while it is open: the
      press reaches the engine, and so does the release (the batch's `engine` count, the shield
      delivering it at the frozen point), with the window still open and the frozen point unmoved;
  (i) a real double-click on the close button (xdotool on the instance's own X server, the four
      messages sent at once) closes the window with nothing owed, and the log says the second
      press, which meets the hit map that drew the window open, was taken;
  (g) reopened on a world the test's own hold keeps paused (the wiki holds the pause it finds and
      will give nothing back: `pause_was`), the level is ended with scenarios/replay-end.json: the
      log says the window closed at the level's end, and an injected key reaches the engine's key
      ring at the results screen.

--shot PATH grabs the presented frame with the window open, at (b) and in page at (p2) and (p8), for the
owner: the whole window by its id on the instance's display (`import -window`, the ta-capture
skill's window grab).
page, on the same launch as sp:
  (p1) the open picks the tree's first entry, the Tech tree, drawn with no demo; Quick Build picked from the
       tree starts its first demo, playing, and every control is drawn;
  (p2) Build Lines picked selects it, demo:1 its second demo, afresh;
  (p3) the Building category's fold folds it (Building's entry rows not drawn) and unfolds it;
  (p4) two wheel notches down over the text scroll it two steps, one up one back, each held to
       the limit the drawn frame posted;
  (p5) the text's thumb dragged 12 px scrolls it by the travel the drawn frame gave it;
  (p7) four real wheel notches sent at once through the instance's X server (xdotool), which the
       window procedure pumps between two frames, scroll the text four steps, not one -- run where
       the text scrolls past two notches; (p4), (p5) and (p7) are not run where it does not scroll;
  (p6) Esc closes and frees the demo; reopened, the selection stands and the demo starts afresh;
  (p8) reopened, the Camera category's entry selects Mega map and strategic icons, a text entry: no
       demo, no sim and no stage, none of the stage's controls drawn, and its text panel taller than
       buildshapes' at (p2) on the same screen (the dump with it selected is the run of the dump's
       `map` guard); with --shot, a second grab beside the first.
demos, on the same launch as sp:
  (d1) tagpu_wiki.check plays every demo to its end in the game, on the sidebar layout a demo would
       start on, on each of its sides at both interface types, and every logged hash equals `node
       tools/wiki/simparity.mjs --hash --layout --side --iface` on the layout the game wrote beside it
       (with --pack, the side pack of that layout, when it is the mod's); a game entry's demo is played
       as a replay, to its end, and the game ticks and milliseconds the check logged for it are printed;
  (d2) a demo's pace on the page's own clock: the ticks played between two dumps equal 30 a second
       times the speed (1x, then 2x) of the seconds the clock played, less the ticks its per-frame
       bound took off, to within a tick -- the rule the clock paces by, which no load can break;
  (d3) play pauses (the tick stands), replay restarts, an ended demo holds its last frame and
       play starts it again;
  (d4) each entry with a demo paused mid-play on the tick tagpu_wiki.pause asks for, played there
       under tagpu_wiki.turbo; with --shots DIR the game's frame and the mockup's at the same screen,
       entry, demo and tick, side by side (`<res>-<entry>-<demo>-t<tick>`), the mockup in the game
       look with the stock pack's sidebar (sidebar=mod&mod=stock&gfx=game);
  (d5) the most one fill of the open page cost the game thread, logged.
try, on the same launch as sp:
  (t1) Quick Build's `snap` and then Build Lines' `line` selected, and Try it yourself pressed: the
       stage is the player's, with the sidebar on (the dump's `side_h` rows) showing its builder's
       first page;
  (t2) the demo's inputs given as device input: each world point turned into the client point the
       dump's stage draws it at (tagpu_wikistage_fit inverted, from the `stage` hit and the frame's
       unit), moves as `dmove:`, the left button as `ddown:`/`dup:` there, Shift as `down:`/`up:`,
       a build as a player arms it on the stage's sidebar -- PREV or NEXT pressed the nearer way
       round to the building's page, then its button, each a press and a release inside. Paused,
       the dump's log of what the game gave its simulation holds the demo's presses and releases
       and the sidebar's in order, every move within a pixel of the point it was given at, and its
       state hash equals the host fed the same logged inputs at the same ticks (`simparity.mjs
       --try`); the host's view of it (tools/wiki/sideview.mjs --dump) then gives the page each pager
       reached and the building each button armed. With --shot, the presented frame is grabbed
       before `snap`'s click and before `line`'s first release, the line's sites on the stage;
  (t2c) on the sidebar, with Try it paused, read back the same way: NEXT and PREV page the ARMCK, the
       ORDERS tab shows the side's GEN and the BUILD tab its page again, a click on the map places the
       building the demo left armed (one order, the building put away), the sidebar arms it again,
       and STOP disarms it and empties the orders -- no tick runs between the placement and STOP;
  (t2b) exactly one cursor: the pointer over the sidebar's BUILD tab and over the stage's centre,
       one, on the stage; over the play control, off the stage, the player's alone (needs
       tools/wiki/gfx.py's pack, as cursor does);
  (t3) Shift and the left button held on the stage when Back to demo is pressed are let go in the
       simulation, and their late releases are taken, nothing owed;
  (t4) Ctrl and the left button held when Esc closes the window: let go, nothing owed after their
       releases, and the engine's key ring unmoved over the whole mode;
  (t5) reopened, the window is in Try it, afresh; Back to demo, and Esc.
watch, on the same launch as sp (the presentation spec's 6.5):
  (v1) Watching's entry picks it, drawn as a game frame: the tree's entries, demo:0..6 under Watching, play, replay, x1,
       x2, try and about are the page's controls (the hit map's `src` 0), the stage HUD's (`src` 1) lie inside the `stage`
       hit, which lies right of the tree; About puts its text's `scroll:text` first in the map;
  (v2) each demo paused (tagpu_wiki.pause, under the turbo) at each of its viewer's trips' presses: the frame record
       the game thread placed -- its playhead, nmark, toast, question, held and cur -- and the replay's hash equal
       replay.js's at the same demo tick in the game's context (`simparity.mjs --hash --frame`);
  (v3) with --shots DIR, each demo held at a tick (tagpu_wiki.shot) and the presented frame grabbed
       (`<res>-watching-<demo>-t<tick>.game.png`); play, track, bookmarks and leave also beside the mockup at the same
       state (the game look, the stock pack): the frame's column and both bars equal pixel for pixel, located by the
       dump's frame_fit (the render thread's fit of the same canvas), and the world with the HUD over it measured;
  (v4) Try it on the first demo through device clicks at the stage HUD's controls: play toggles the pause; fwd, fwd,
       rew move the playhead by +300, +300, -300, clamped; the track pressed at 25 % of its run seeks there to within
       a pixel's ticks, a 10-move drag to 75 % seeks along it and the release lands there; bookmark gives its toast;
       leave opens the question, a click on the world outside it is No, the replay as it was; leave and Yes end Try
       it with the line that says where the game goes. GameTime stands and the key ring's indices stay equal;
  (v5) the window closed and opened again on Watching, Try it and the track pressed at its end: the seek's time and
       the most one fill cost the game thread from the open;
       Esc, and the render thread's stage HUD and bars cost and the pass's peak instances and batches against its
       caps, from the log.
rewind, on the same launch as sp (rewind-spec.md 12.6). Every tick it uses is read from art/wiki/entries/rewind.json or
from simparity's records of it, none written here:
  (r1) the tree's Rewind drawn as a live game frame: the live HUD's rewind button hit at frame pixels Wg - 75 .. Wg - 48,
       rows 2..29 (through frame_fit, within a pixel), and none of the replay HUD's controls;
  (r2) demos steps and chain paused (tagpu_wiki.pause, under the turbo) at ticks spread over each rewind state the
       demo reaches with no seek running (simparity --hash --frame every 10 ticks, the first, middle and last of each
       state): the record's FRAME_KEYS, its live block, its bar and its simulation's cursor, f32 for f32, and the
       replay's hash equal replay.js's;
  (r3) with --shots DIR, demo play held (tagpu_wiki.shot) at the open strip, the armed second click and the fork's
       first ticks, and demo button early on with its bar's numbers: each grabbed beside the mockup at the same state,
       the column and both bars pixel-equal (the emblems' columns and the HUD's controls left out), the emblems and
       the world measured;
  (r4) Try it through device clicks: rewind opens the strip (live, track, live_play, live_now drawn; L at G), rew shows
       the tick 300 back, the track pressed at 30 % and dragged to 60 % shows the drawn span's ticks, Play from here
       twice forks F1 in stall mode (the fork's time said); then the world through the frame's fit: a click selects
       seat 0's builder, a click on its column's build button arms it, a green ghost found round it and clicked places
       it, and the building stands; rewind and Back to now from the open strip close it with L still and the
       selection and the armed building kept; rewind, rew and Back to now from the past release both, logged on F1;
       GameTime stands and the key ring's indices stay equal;
  (r5) reopened, Try it played to tick 1500 and the track clicked at the strip's end: the longest seek's steps and
       seconds, the most one fill cost the game thread (the target 0.5 ms), the fork's time from (r4); Esc, and the
       render thread's stage HUD cost from the log.
takeover, on the same launch as sp (takeover-spec.md 10.5). Every tick it uses is read from
art/wiki/entries/takeover.json or from simparity's records of it, none written here:
  (t1) the tree's Take over drawn as a watching frame, demo lanes picked (a file with a fork, without which the bay
       takes no click): the replay HUD's Take over button and the Forks bay hit at the game's geometry (the button as
       wide as the transport plate and its layout height above it, the bay between the plate and the track, level
       with it, both inside the frame through frame_fit), and none of the live HUD's controls;
  (t2) demos lanes and evict paused (tagpu_wiki.pause, under the turbo) at ticks spread over each state the demo
       reaches with no seek running -- watching, the lanes open, the picker open, live after the takeover: the record's
       FRAME_KEYS, live block, bar, simulation's cursor and Take over block, and the replay's hash, equal replay.js's;
  (t3) with --shots DIR, demo evict held at the open picker at the fork limit (the warning, the lane it replaces
       outlined), demo lanes with F1 watched, and demo takeover after Bram is taken: each grabbed beside the mockup at
       the same state, the column and both bars pixel-equal -- the last one's top bar in the taken seat's side's art
       (top_side), the bottom bar the load's --, and its bars put beside M0-T's capture of a CORE seat taken on an ARM
       load (.data/wiki-replay/m0t-shots, for the eye; different screens, so not measured);
  (t4) Try it on demo evict's data through device clicks: the bay opens three lanes, a lane switches and Back to main
       recording returns, Save once and again (refused), Take over at the limit (the snap to R - 1, the warning's
       eviction), Bram's row (live, human 1, the evicted fork gone, the takeover's time said); then the world as Bram
       through the frame's fit: a click on Ada's commander selects nothing, one on Bram's selects it, a click on the
       ground (a right one at Interface Type 1) orders it there and it goes; afresh, a Delete armed and made, and the
       watched fork deleted through its parent; GameTime stands and the key ring's indices stay equal;
  (t5) reopened, Try it with the playhead at the end, the longest sought switch (F3's lane) and the snap there: their
       demo steps and seconds, the most one fill cost the game thread (the target 0.5 ms), the takeover's time from
       (t4); Esc, and the render thread's stage HUD cost from the log.
players, on the same launch as sp (players-spec.md 10). Every tick it uses is read from art/wiki/entries/players.json or
from simparity's records of it, none written here:
  (p1) the tree's Players drawn as a watching frame with a camera: the frame the entry's screen gives (frame_fit), its
       world rect the viewport, the image's clip equal to it and the image the whole map at the eye, as the drawn frame
       placed them (the dump's frame_clip and frame_img, TAGPU_CMD_WIKI img and clip); the replay HUD's controls, the
       Players set's switches and every seat's row hit inside the frame;
  (p2) every demo paused (tagpu_wiki.pause, under the turbo) at each trip's press, at each tick a press acts and at the
       first, middle and last tick of each players state with no seek running (simparity --hash --frame at every demo
       tick): the record's FRAME_KEYS, live block, bar and players block, every sample f32 for f32, the frame's view --
       the eye, the cursors, the clicks, the units drawn with their overlay selection, the fog, the minimap's pass --
       and the replay's hash equal replay.js's;
  (p3) with --shots DIR, the states simparity's records name held (tagpu_wiki.shot) -- Jump's acts; Follow's, mid-way
       and Free cam; Sight on Bram, w1's death vision, the vision gone, Ada's commander a radar dot, the caption over
       it and the full map; every overlay on, each tick Bram's first click is ringed and each switch; each act of the
       stats window -- and grabbed beside the mockup at the same state: the column (its minimap) and both bars
       pixel-equal, the top bar in the viewed seat's side's art under Sight; the stats window's plot (its lines, their
       halos and crosses, the grid and the playhead) within PL_PLOT_LEVELS of the mockup's; the emblems, the stats
       window and the world measured; the radar dot's frame also beside M0-P2's top bar and M0-P5's minimap
       (.data/wiki-replay/m0p-shots, for the eye: different screens, so not measured);
  (p4) on Watching's Try it the Players set and Take over inert: each control drawn held (the press machine's
       press_held) and let go, the record unchanged and no players block; then Try it on demo jump's data through device
       clicks, a row hovered by `dmove:` first: Jump on Bram's row and Ada's (the eye at the host's seatcam), Follow on
       Bram's with the replay playing (the eye on his camera) and again (Free cam: the eye stays), paused Sight on
       Bram, Ada and Bram again (the bar's rates each viewed seat's at once, OQ-D A; his side's top bar; the fog and
       the minimap pass) and again (the full map, the rates 0), each switch off and on, stats, a chip, the team split,
       close; GameTime stands and the key ring's indices stay equal;
  (p5) reopened, Try it on demo sight's data, the track clicked at its end, Sight on Bram and the stats window open:
       the seek's steps and seconds and the most one fill cost the game thread (the target 0.5 ms); Esc, and the
       render thread's stage HUD cost from the log.
recorded:
  (r) the button sits 3 bar pixels left of the rewind button (the two frames' hit maps); the rewind
      button opens the rewind; while it is open a click on the wiki button opens nothing and the log
      says `wiki: not opened - a rewind holds the pause` (the refusal tests the rewind's state, so the
      FLUSH it passes through is refused by the same test, but no step can hold the game in FLUSH);
      the rewind button closes it; the wiki button opens the wiki and Esc closes it.
asset, on the same launch as sp:
  (a1) the open starts the 3D asset load (tagpu_wikiasset.c); the trigger tagpu_wiki3d.dump writes
       its report, and the log's `wiki3d: loaded in` line gives its time and its arena's size;
  (a2) the report equals, field for field, the load tests/wikiassettest.c runs natively over the
       instance's folder with the game's own mount list and language (tools/wiki/assetcheck.py);
  (a3) every stage's ground and every unit type resolved.
stage3d, on the same launch as sp (research/notes/ingame-wiki-3d-stage-plan.md, landing 6g):
  (s1) the open's 3D asset load ends (`wiki3d: loaded in`) and the first stage drawn says its ground
       is in 3D (`wiki3d: stage ... the ground in 3D`);
  (s2) at ss 2 and then at ss 1 (tagpu_ss.off), quickbuild's demos 1 and 11 and buildshapes' demo 1
       held at ticks 30, 180 and 330 through the trigger tagpu_wiki.shot, each frame's capture of the
       wiki's target written to DIR as `<entry>-d<demo>-t<tick>-ss<ss>.game.ppm`, and the presented
       frame at ss 2 grabbed beside it (`<res>-<entry>-d<demo>-t<tick>.window.png`);
  (s3) tools/wiki/stage3dcheck.py over DIR: every terrain pixel equal to the mockup's, at most
       0.05 % of the feature pixels differing, the unit pixels within question 8's tolerance;
  (s4) the lever tagpu_wiki3d.on `nomap` and then `nofeat`: no frame draws the image (the stage is
       the whitebox, R1 whole: `0 of N frame(s) drew the image`), each grabbed; the lever gone, every
       frame draws it again -- each over the frame count, tagpu_wiki3d.count: the stage's next 60
       drawn frames from the first at rest;
  (s5) the stage at rest does no work over those frames -- no ground or type records built, nothing
       baked or dropped, no record the bake refused -- and its render-thread time is said.
units, on the same launch as sp (the plan's landing 6h):
  (u1) the open's 3D asset load ends and the first stage's types line names every type in 3D;
  (u2) at ss 2, Quick Build 3 and 8 (a construction, a reclaim, the upgrade's nanoframe), Build
       Lines 2 and 4 (the gesture's ghosts), Quick Build 9 (an ARMCK walking toward +x) and Reclaim 3
       (the field's wrecks, all standing and then two reclaimed) held at
       fixed ticks through tagpu_wiki.shot, each capture written to DIR as in stage3d with the
       presented frame grabbed beside it;
  (u3) tools/wiki/stage3dcheck.py over DIR, the unit pixels within question 8's tolerance;
  (u4) the walking ARMCK's facing in the mockup's simulation at that tick, toward +x, which the
       capture's unit pixels (u3) then show the game's model turned to;
  (u5) the lever `nounit=ARMCK`: the types line puts ARMCK alone among the boxes, every frame still
       draws the image, and the capture of Quick Build 3 differs from (u2)'s where the ARMCK stood;
  (u6) the lever gone, the stage at rest does no work over the frame count, as (s5), and its
       render-thread time, the producer and the passes, is said;
  (u7) the window closed, a reclaim in the game itself at its top speed: the ARMCK ordered (tacli
       order) to reclaim the scenario's ARMSOLAR, the solar's build fraction remaining (+0x104) and HP
       (+0x108) read until it is gone or 12000 ticks of GameTime have run, and the presented frame
       grabbed mid-reclaim -- the engine's own staging of a reclaimed unit, which the stage's records
       follow. (u3)'s check runs while (u4)..(u7) do.
cursor, on the same launch as sp (needs tools/wiki/gfx.py's pack, whose cursors.json and sheet are
the game's frames as the mockup draws them):
  (c1) Quick Build 1 at tick 100 (build placement: cursornormal) and Quick Build 3 at ticks 160 and
       180 (the ARMCK selected: cursormove, its frames 4 and 6) held through tagpu_wiki.shot; the
       presented frame and the mockup's at the same state each searched for every cursor frame,
       texel for texel within 3 a channel: the frame the engine's animation shows at that tick is
       found once, at the same pixel in both; DIR gets each pair cropped side by side, 8x;
  (c2) the pointer moved into the window and the frame grabbed: the player's own cursor and the
       stage's found in the one picture against the same frames, both at the game's scale, and
       cropped side by side (`<res>-cursor-real.pair.png`);
  (c3) Esc closes the window.
techtree, the Tech tree entry (research/notes/ingame-wiki.md, *The tech tree entry*), read through the
state dump's `tech`: the view asked, the camera the last frame drew, its canvas and each card's client point:
  (tt1) the open lands on the tree's first entry, the Tech tree, its tree drawn fitted with nothing picked,
        its row drawing Fit, the zoom steps, All links and About and no demo control (DIR gets the frame);
  (tt2) a click on the second card's centre picks its unit;
  (tt3) a press dragged 120 x 40 pixels moves the camera by that over the zoom, picks nothing and sends the tree's
       instances to the device not once (the dump's tech.sent);
  (tt4) a wheel notch up zooms by e^0.15 (or to four times 1:1) and keeps the tree point under the pointer, and a
    click on the zoomed tree picks the card under it;
  (tt5) the pick's unit panel narrows the canvas; a chip in it picks its unit at no less than 1:1, a click on its
       padding leaves the pick, the wheel over it
    scrolls it, and its close button closes it;
  (tt6) Fit returns to the open's fitted camera; All links turns on and off; with --shots the fitted tree and the
       fitted tree with every link grabbed, with their canvases and cameras (tree.json), for tools/wiki/treecheck.py
       to hold to the mockup's;
  (tt7) About narrows the canvas the tree is fitted to, clears the pick, and closes;
  (tt8) the unit's view: the commander's script runs on the view's host and its picture is drawn (`wikiview:`'s
       vertices; --shots grabs it), Walk moves its pieces, Reset makes a new host with Turn kept, a drag turns the
       camera and stops the spin, a notch moves it in, its first weapon card's More unfolds the card's details
       (the panel's limit grows), and the close ends it and folds them;
  (tt9) with --shots: ARMCV's and ARMSOLAR's views grabbed with Turn off, with their cameras (views.json), for
       tools/wiki/viewcheck.py to hold to the mockup's at the same camera.
mods, per setup of tools/compat/setups.json (`all`: retail, Escalation, Total Mayhem, ProTA, TA Zero,
Twilight), one game a setup, under the run lock (the plan's landing 6i; the sidebar's spec, 2E):
  (w1) the setup's folder built by tacompat's prepare_wine with this tree's DLL, started on a private
       2560x1440 Xvfb (the game takes the display's size) and walked into a skirmish on the suite's
       map (tacompat.wine_skirmish);
  (b1) the setup's own sidebar against the composer: the engine's frame cropped to the column, rows
       128 down to the layout's height, equal pixel for pixel to tools/wiki/sidedump.mjs on the
       setup's pack (tools/wiki/sidepacks.py) with each gadget greyed as the engine's snapshot of
       the screen has it -- nothing selected, and an ARMCK placed and selected where the pack gives
       it pages (its first page);
  (w2) the wiki opened: the 3D asset load's line, and its report tagpu_wiki3d.json copied to
       DIR/<setup>/ -- which archive each ground source, feature, unit file and texture came from;
  (t3) the Tech tree's panels: each card clicked on the fitted tree, and from its panel a chip of every kind not
       opened yet followed, until a unit of every kind the side's walk holds has had its panel opened (an Escalation or
       Total Mayhem upgrade among them, through the panel of what it upgrades), each panel scanned by the wheel;
  (w2m) the tech tree's models, after it (`wikitech3d: loaded in`): every unit of the tree, a model for each the
       pack has a mesh of (within the few a piece past the bake's bounds refuses; assetcheck.py --side names them);
  (w2t) the tech tree's load, last on the loader's thread (`wikitech: loaded in`): as many sides,
       units and pictures as the setup's pack (gfx.py tech_pack), which assetcheck.py --side pairs
       with the native load field for field;
  (w3) Quick Build demo 3 at tick 180 and Build Lines demo 2 at tick 100 captured through
       tagpu_wiki.shot (DIR/<setup>/<entry>-d<demo>-t<tick>.game.png) with the whole display grabbed
       beside each (.screen.png); each stage's ground line, its types line (in 3D, and the boxes) and
       the frame count at rest, as (s4);
  (b2) the check (tagpu_wiki.check): the layout every demo starts on is the mod's, its file
       tagpu_wiki.layout.json equal to the pack's layout, and every demo's hash on each side at both
       interface types equal to `simparity.mjs --hash --layout --pack --side --iface` of that file;
  (b3) Quick Build demo 1 held at tick 10 (the ARMCK selected, its first page at rest; TA Zero, which
       has no ARMCK page, its side's GEN): the presented frame's sidebar column, each client pixel
       mapped back to the texel its nearest sampling shows, equal to the composer on the pack for
       the same view (tools/wiki/sideview.mjs --play --compose); DIR/<setup>/sidebar.png puts the
       stage's column, the composed one and the engine's own sidebar side by side. With (b1) this
       is the chain stage == composer(pack, the wiki's state) and composer(pack, the engine's
       state) == the engine: one pack, one composer, the states apart only where the wiki sets
       them (decision 7 greys every order but STOP);
  (b4) Build Lines demo 1 played in the player's context: where the host, replaying the dump's ctx,
       locks it (a role with no unit, or a build the sidebar cannot reach) it holds at that tick with
       the "Turned off in this mod" badge above the stage; elsewhere it plays past it, no badge;
  (w6) Watching's first demo held at tick 150 (tagpu_wiki.shot): the game frame's two bars, each client pixel against
       the texel of bar.js's picture on the setup's pack that its nearest sampling shows, Impure's emblems left out
       (tools/wiki/barcheck.mjs --compose) -- the per-mod bar art the loader reads (Mayhem's GUI table, TA Zero's three
       sides and logos, Escalation's NEWINT) as the game draws it;
  (w7) the same of Rewind's first demo early on, a live frame: its bars against bar.js given the record's numbers;
  (w8) the same of Take over's first demo after Bram (seat 1) is taken: the top bar of his side's art (bar.js given
       the record's top_side), the bottom bar the load's, the numbers his;
  (w4) Esc closes the window;
  (w5) each stage drew what the report resolved: a ground that resolved in 3D on every frame of the
       line, one that did not as the whitebox on every frame.
  At every step the display is polled: any top-level window that is not the game's own, an
  ErrorLog.txt, or the game gone fails the setup. The table of every setup is printed at the end and
  kept in DIR/rows.json.
mp:
  (m) the wiki opened on the host takes no pause: both peers' GameTime advances over 3 s, and so
      does the host's demo, whose cost to the game thread is logged, and the host's stage at rest
      does no work over the frame count, as (s5); a right and a left click on
      the margin leave the host's selected commander's orders and selection as they were; Esc
      closes it, and both peers still run, with no desync line in either log.
"""
import argparse
import itertools
import json
import math
import os
import re
import shutil
import struct
import subprocess
import sys
import time
from importlib.machinery import SourceFileLoader
from pathlib import Path

from resource_regression import CHECK_FAILURES, TACLI, TREE, Check, cap_failure, hold_instance, tacli_api
import dllkey
import runlock
import talog

SCENARIO = TREE / "scenarios/place-basic.json"
END_SCENARIO = TREE / "scenarios/replay-end.json"
MAIN = "*0x511DE8"
GAMETIME = f"{MAIN}+0x38a47"
PAUSE = f"{MAIN}+0x38a51:2"
EYE = (f"{MAIN}+0x1431f", f"{MAIN}+0x14323")
KEY_RING = ("0x51F48E", "0x51F492")      # the key ring's enqueue and dequeue indices
HELD_AT = 120                            # the plan's GameTime for the single-player case
DUMP_S = 30
# s between two looks for an answer file the game writes. It decides how soon a wait sees the file,
# never what it reads: a look reads the file the game wrote, and a faster look reads it sooner.
LOOK_S = 0.02
GAP = 3                                  # client pixels kept clear of a margin's edges


def tacli(*args, timeout=600):
    r = subprocess.run([sys.executable, str(TACLI), *map(str, args)], capture_output=True,
                       text=True, timeout=timeout)
    assert r.returncode == 0, f"tacli {' '.join(map(str, args[:2]))}: {(r.stdout + r.stderr).strip()}"
    return r.stdout


class Wiki(Check):
    """resource_regression's Check, with the wiki's state and the margin."""

    def attach(self, name):
        """The log reader and the trigger file without Check's roster wait (the network game)."""
        self.name = name
        self.lockstep()
        self.base = self.values(f"{MAIN}+0x14357")[0]
        self.units = {}

    # -- the wiki's own state
    def dump(self):
        """The wiki's state dump, fresh: asked for and waited for (the fill writes it within 30
        fills of the ask)."""
        out, ask = self.gamedir / "tagpu_wiki.json", self.gamedir / "tagpu_wiki.dump"
        out.unlink(missing_ok=True)
        ask.write_text("")
        end = time.monotonic() + DUMP_S
        while True:
            if out.exists() and not ask.exists():
                try:
                    return json.loads(out.read_text())
                except ValueError:
                    pass
            assert time.monotonic() < end, f"no tagpu_wiki.json in {DUMP_S} s: the wiki filled no record"
            time.sleep(LOOK_S)

    @staticmethod
    def hit(d, key):
        got = [h["rect"] for h in d["hits"] if h["key"] == key]
        assert got, f"the last frame drawn has no '{key}' control: {[h['key'] for h in d['hits']]}"
        return got[0]

    @staticmethod
    def centre(r):
        return (r[0] + r[2]) // 2, (r[1] + r[3]) // 2

    @staticmethod
    def client(d, gx, gy):
        """An engine screen point as the client point a device injection names."""
        vx, vy, vw, vh = d["viewport"]
        gw, gh = d["game"]
        return vx + round(gx * vw / gw), vy + round(gy * vh / gh)

    @staticmethod
    def margins(d):
        """The margin's three strips the world shows through, as client rects [x0, y0, x1, y1):
        right of the window, above it under the top bar, below it over the bottom bar. The left
        strip lies under the engine's side panel. The window's rect is computed as the layout
        places it (90 %, centred), because a closed frame's hit map has no window."""
        vx, vy, vw, vh = d["viewport"]
        K = vh / d["game"][1]
        wy0 = vy + vh * 0.05
        wx1, wy1 = vx + vw * 0.95, vy + vh * 0.95
        bar = 32 * K
        return [(wx1 + GAP, vy + bar + GAP, vx + vw - GAP, vy + vh - bar - GAP),
                (vx + 128 * K + GAP, vy + bar + GAP, vx + vw - GAP, wy0 - GAP),
                (vx + 128 * K + GAP, wy1 + GAP, vx + vw - GAP, vy + vh - bar - GAP)]

    # -- the engine
    def gametime(self):
        return self.values(GAMETIME)[0]

    def paused(self):
        return self.values(PAUSE)[0] & 1

    def eye_at(self):
        """The eye, signed: peek answers the dword unsigned, and the camera goes past the map's
        north and west edges (the view centre stays on the map, gpu-status.md §2.3c)."""
        return tuple(v - (1 << 32) if v >= 1 << 31 else v for v in self.values(*EYE))

    def selected(self, kind):
        return bool(self.values(f"0x{self.address(kind) + 0x110:x}")[0] & 0x10)

    def runs(self, seconds):
        a = self.gametime()
        time.sleep(seconds)
        return self.gametime() != a

    def ring(self):
        return tuple(self.values(*KEY_RING))

    def found(self, start, rx):
        return self._found(rx, start)

    def mark(self):
        self.read()
        return len(self.log)

    def settle_eye(self, x, z):
        """The camera held at (x, z), or as near as the map's edge lets it come. The hold is taken
        at a later frame, so the eye is read until it reads (x, z); one the edge stops short of it
        is taken once two reads 2 s apart agree after that wait."""
        self.call("eye", x, z)
        end = time.monotonic() + 15
        while time.monotonic() < end:
            if self.eye_at() == (x, z):
                return (x, z)
            time.sleep(0.2)
        last, end = self.eye_at(), time.monotonic() + 30
        while True:
            time.sleep(2.0)
            now = self.eye_at()
            if now == last:
                return now
            assert time.monotonic() < end, "the camera never settled"
            last = now

    def to_margin(self, d, kind):
        """The camera moved so that `kind` sits in one of the margin's strips; the unit's client
        point, a bare-ground point in the same strip, and the strip."""
        b = self.bytes(f"0x{self.address(kind) + 0x6a:x}:xc")
        wx, h, wz = (v >> 16 for v in struct.unpack("<iii", b))
        vx, vy, vw, vh = d["viewport"]
        gw, gh = d["game"]
        for s in self.margins(d):
            if s[2] - s[0] < 12 or s[3] - s[1] < 12:
                continue
            # the strip's middle as an engine point, and the eye that puts the unit there
            tx = ((s[0] + s[2]) / 2 - vx) * gw / vw
            ty = ((s[1] + s[3]) / 2 - vy) * gh / vh
            ex, ez = self.settle_eye(round(wx + 128 - tx), round(wz - h // 2 + 32 - ty))
            sx, sy = wx - ex + 128, wz - h // 2 - ez + 32
            ux, uy = self.client(d, sx, sy)
            if not (s[0] <= ux < s[2] and s[1] <= uy < s[3]):
                continue
            # bare ground: along the strip, away from the unit, inside it
            along = (s[2] - s[0]) >= (s[3] - s[1])
            for off in (260, -260, 160, -160):
                gx, gy = (ux + off, uy) if along else (ux, uy + off)
                if s[0] <= gx < s[2] and s[1] <= gy < s[3]:
                    return (ux, uy), (round(gx), round(gy)), s
        raise AssertionError(f"no camera puts the {kind} in the margin {self.margins(d)}")

    def open_wiki(self, expect_pause):
        d = self.dump()
        assert not d["open"], f"the window is already open: {d}"
        start = self.mark()
        self.keys("dclick:%d,%d" % self.centre(self.hit(d, "wiki")))
        d = self.dump()
        assert d["open"] and d["holds"], f"a click on the wiki button did not open the window: {d}"
        assert self.found(start, r"wiki: open at"), "no `wiki: open at` line"
        assert bool(d["paused"]) == expect_pause, f"the window open, the wiki's pause reads {d['paused']}"
        return d


def held_at(c, T):
    """The launch's hold carried to GameTime T and then let go: the world runs from T."""
    c.hold()
    start = c._pause_at(T)
    c._resume()
    c._taken(T, start)
    c._resume()
    c.held = False


def grab(c, path):
    """The presented frame: the game window grabbed by its id on the instance's display."""
    me = next(i for i in json.loads(tacli("ls", "--json")) if i["name"] == c.name)
    r = subprocess.run(["import", "-display", me["display"], "-window", str(me["window"][0]), str(path)],
                       capture_output=True, text=True, timeout=60)
    assert r.returncode == 0, f"import: {r.stderr.strip()}"
    print(f"wiki: the open window grabbed to {path}")


def sp(c, shot=None):
    held_at(c, HELD_AT)
    d = c.dump()
    vx, vy, vw, vh = d["viewport"]
    K = vh / d["game"][1]

    # (a) the rewind button's slot; the margin's clicks, closed
    r = c.hit(d, "wiki")
    right = vx + vw - round(47 * K)
    assert abs(r[2] - right) <= 1 and abs((r[2] - r[0]) - round(28 * K)) <= 1 \
        and abs(r[1] - (vy + round(2 * K))) <= 1, \
        f"(a) the wiki button {r} is not in the rewind button's slot (right edge {right}, side {28 * K:g})"
    assert not d["open"] and not d["holds"], f"(a) the window is open before any click: {d}"
    c.keys("esc")
    unit, ground, strip = c.to_margin(d, "ARMCK")
    c.keys("dclick:%d,%d" % unit)
    c.once(c.selected("ARMCK"), f"(a) a device click on the ARMCK at {unit} did not select it")
    c.keys("dclick:%d,%d" % ground)
    c.once(not c.selected("ARMCK"), f"(a) a device click on bare ground at {ground} did not deselect it")
    c.keys("dclick:%d,%d" % unit)
    c.once(c.selected("ARMCK"), "(a) the ARMCK did not select again")
    before = c.orders("ARMCK")
    c.keys("drclick:%d,%d" % ground)
    c.until(lambda: c.orders("ARMCK") != before, "(a) a right click on bare ground ordered nothing")
    c.call("order", "stop", "--unit", c.units["ARMCK"], "--expect", "ARMCK")
    print(f"wiki sp: (a) the button at {r}; closed, the margin {tuple(round(v) for v in strip)} selects, "
          "deselects and orders")

    # (b) open: paused
    d = c.open_wiki(expect_pause=True)
    assert not d["pause_was"], "(b) single player was paused before the wiki"
    c.once(c.paused(), "(b) the pause bit is clear with the window open")
    c.once(not c.runs(2.0), "(b) GameTime ran with the window open")
    if shot:
        grab(c, shot)
    print("wiki sp: (b) open; paused, GameTime stands")

    # (c) the margin's clicks, open
    before = c.orders("ARMCK")
    ring = c.ring()
    assert ring[0] == ring[1], f"(c) the key ring holds keys before the clicks: {ring}"
    for tok in ("dclick:%d,%d" % unit, "drclick:%d,%d" % unit,
                "dclick:%d,%d" % ground, "drclick:%d,%d" % ground):
        c.keys(tok)
        c.once(c.selected("ARMCK"), f"(c) {tok} on the margin changed the selection")
        c.once(c.orders("ARMCK") == before, f"(c) {tok} on the margin changed the ARMCK's orders")
    print("wiki sp: (c) the margin's clicks took nothing")

    # (d) the camera holds; the Pause key; the key ring
    c.call("eye", "--release")
    eye = c.eye_at()
    c.keys("down:right")
    time.sleep(1.0)
    c.keys("up:right")
    c.once(c.eye_at() == eye, f"(d) an arrow held 1 s moved the eye {eye} -> {c.eye_at()}")
    c.keys(f"dmove:{vx + vw - 1},{vy + vh // 2}")
    time.sleep(1.0)
    c.once(c.eye_at() == eye, f"(d) the last column held 1 s scrolled the eye {eye} -> {c.eye_at()}")
    c.keys("dmove:%d,%d" % ground)
    c.keys("pause")
    c.once(c.paused() and not c.runs(1.0), "(d) the Pause key let the game run")
    c.once(c.ring() == ring, f"(d) the key ring moved with the window open: {ring} -> {c.ring()}")
    print("wiki sp: (d) the eye held, the Pause key took nothing, the key ring did not move")

    # (e) Esc: the press keeps it open, the release closes it
    start = c.mark()
    c.keys("down:esc")
    d = c.dump()
    assert d["open"], "(e) the Esc press closed the window"
    c.keys("up:esc")
    d = c.dump()
    assert not d["open"] and not d["holds"] and not d["paused"], f"(e) the Esc release did not close it: {d}"
    assert c.found(start, r"wiki: closed"), "(e) no `wiki: closed` line"
    c.once(c.ring() == ring, "(e) the Esc press or release reached the key ring")
    c.once(not c.paused(), "(e) the pause bit is still set after the close")
    c.once(c.runs(2.0), "(e) GameTime stands after the close")
    eye = c.eye_at()
    c.keys("down:right")
    time.sleep(1.0)
    c.keys("up:right")
    c.once(c.eye_at() != eye, "(e) the control: an arrow held 1 s with the window closed did not move the eye")
    print("wiki sp: (e) Esc closed it on the release; the game runs; the arrow scrolls again")

    # (f) the close button, released over the ARMCK
    d = c.dump()
    unit, ground, strip = c.to_margin(d, "ARMCK")
    c.once(c.selected("ARMCK"), "(f) the ARMCK is not selected before the close")
    d = c.open_wiki(expect_pause=True)
    x = c.centre(c.hit(d, "close"))
    c.keys(f"ddown:{x[0]},{x[1]}", "dmove:%d,%d" % unit, "dup:%d,%d" % unit)
    d = c.dump()
    assert not d["open"] and not d["owed_buttons"], f"(f) the close button did not close it cleanly: {d}"
    c.once(c.selected("ARMCK"), "(f) the close button's release over the ARMCK changed the selection")
    c.once(not c.paused(), "(f) the pause bit is still set after the close")
    print("wiki sp: (f) the close button closed it; its release took nothing")

    # (h) a button held across the open: the engine gets the release of the press it saw
    c.keys("dmove:%d,%d" % ground)
    got = c.call("keys", "down:rbutton", "--json")
    assert got["engine"] == 1, f"(h) the right press on the margin did not reach the engine: {got}"
    d = c.open_wiki(expect_pause=True)
    frozen = d["frozen"]
    got = c.call("keys", "up:rbutton", "--json")
    assert got["engine"] == 1 and got["menu"] == 0, \
        f"(h) the release of a press the engine saw did not reach it with the window open: {got}"
    d = c.dump()
    assert d["open"] and d["frozen"] == frozen and not d["owed_buttons"], \
        f"(h) the release moved the window's state: {d} (frozen at the open {frozen})"
    c.keys("esc")
    d = c.dump()
    assert not d["open"], f"(h) Esc did not close the window: {d}"
    c.call("order", "stop", "--unit", c.units["ARMCK"], "--expect", "ARMCK")
    print("wiki sp: (h) a right button held across the open was released to the engine, at the frozen point")

    # (i) a double-click on the close button: the second press is the wiki's while the window is
    # still drawn. REAL CLICKS, sent at once through the instance's X server: the window procedure
    # pumps all four messages before the game thread draws again, and the hit map changes only in
    # that draw (tagpu_wiki_take), so the second press meets the hit map that drew the window open.
    # An injected batch posts one event a flip and never reaches that gap. The shield swallows a
    # real press the wiki does not take, so what the wiki did is read from its log.
    d = c.open_wiki(expect_pause=True)
    x = c.centre(c.hit(d, "close"))
    real_pointer(c, *x)
    start = c.mark()
    xdo(c, "click", "--repeat", 2, "--delay", 0, 1)
    d = wait_dump(c, lambda d: not d["open"], "(i) a real double-click on X did not close the window")
    assert not d["owed_buttons"], f"(i) the double-click left a button owed: {d['owed_buttons']}"
    assert c.found(start, r"wiki: closed \(the close button\)"), "(i) no `wiki: closed (the close button)` line"
    assert c.found(start, r"wiki: a press on 'close' of the window still drawn after its close was taken"), \
        "(i) the second press of the double-click was not taken on the window still drawn"
    print("wiki sp: (i) a real double-click on X closed the window, and the second press, on the window "
          "still drawn, was taken")

    # (g) the level ends with the window open, on the test's own hold
    T = c.gametime() + 30
    start = c._pause_at(T)
    c._taken(T, start)
    d = c.open_wiki(expect_pause=True)
    assert d["pause_was"] == 1, f"(g) the wiki did not see the hold's pause: {d}"
    start = c.mark()
    tacli("scenario", "apply", c.name, END_SCENARIO, timeout=300)
    c._resume()
    c.held = False
    end = time.monotonic() + 300
    while not c.found(start, r"wiki: closed \(the level ended\)"):
        assert time.monotonic() < end, "(g) no `wiki: closed (the level ended)` line in 300 s"
        time.sleep(1)
    while "ENDMSN" not in c.call("ui", "--json")["gui"].upper():
        assert time.monotonic() < end, "(g) the results screen never came up"
        time.sleep(1)
    # no dump here: the fill runs on in-play frames only, and the log line above is the close
    ring = c.ring()
    c.keys("a")
    c.once(c.ring()[0] != ring[0], "(g) an injected key did not reach the engine's key ring at the results screen")
    print("wiki sp: (g) the window closed at the level's end; the results screen takes keys")


# ---- the page and the demos (landings 3 and 4) ----------------------------------------------------

TEXT = 2                                 # WIKI_SCROLL_TEXT: the panels are tree, demos, text
WHEEL_UNITS = 48                         # tagpu_wiki.c: a notch scrolls three of the tree's rows
BURST = 4                                # (p7): real wheel notches sent at once


def trigger(path, text):
    """A trigger file with content written whole: the DLL reads it on its own beat and takes an empty
    read as a malformed ask, so it is written beside and renamed onto its name, which the reader sees
    as absent or as all of it."""
    tmp = path.with_name(path.name + ".tmp")
    tmp.write_text(text)
    os.replace(tmp, path)


def wait_dump(c, pred, what, seconds=20):
    """The state dump until `pred` holds of it: a press is the game thread's at once, but what a
    frame drew (the hit map, a scroll as drawn) is the next frame's."""
    end = time.monotonic() + seconds
    while True:
        d = c.dump()
        if pred(d):
            return d
        assert time.monotonic() < end, f"{what}: {json.dumps({k: d[k] for k in d if k != 'hits'})[:600]}"
        time.sleep(0.3)


def page_drawn(d):
    """Whether the dump's hit map is the selected entry's page: a pick moves the rows under the entry, so a control read
    from the frame before it is somewhere else on the page after it"""
    return d["drawn_open"] and d["drawn_entry"] == d["entry_n"]


def press(c, d, key):
    """A click on the drawn frame's control `key`; returns the time just before it."""
    t0 = time.monotonic()
    c.keys("dclick:%d,%d" % c.centre(c.hit(d, key)))
    return t0


def panel_until(c, d, want, what, notches=16):
    """The unit's panel wheeled down a notch at a time until the drawn frame has a hit `want(key)` takes: its
    sections below the first screen (the Weapons section's cards push the chips down). Returns the frame."""
    for _ in range(notches):
        if any(want(h["key"]) for h in d["hits"]):
            return d
        top = d["scroll_drawn"][3]
        assert top < d["scroll_max"][3], f"{what}: the panel is scrolled to its end and shows none"
        x, y = c.centre(c.hit(d, "scroll:unit"))
        c.keys(f"dwheel:{x},{y},-1")
        d = wait_dump(c, lambda d: d["scroll_drawn"][3] != top, f"{what}: the wheel over the panel did not scroll it")
    assert any(want(h["key"]) for h in d["hits"]), f"{what}: {notches} notches down the panel show none"
    return d


def to_entry(c, entry, what):
    """The open page moved to `entry` from the tree, if it is not on it, its first demo playing: the open lands on the
    tree's first entry, the Tech tree, which has none"""
    d = wait_dump(c, lambda d: d["drawn_open"], f"{what} the page was not drawn")
    if d["entry"] != entry:
        press(c, d, f"entry:{tree_node(entry)}")
    return wait_dump(c, lambda d: d["entry"] == entry and page_drawn(d) and d["sim"], f"{what} entry {entry} was not drawn playing")


def fresh(d, t0):
    """Whether the dump's demo can have started after `t0`: the clock steps at most 30 ticks a
    second times the speed, plus the 8 one frame may carry, so a demo that ran on from before is
    told apart by its tick however slowly the game answers the dump."""
    return d["tick"] <= 30 * d["speed"] * (time.monotonic() - t0) + 9


def keys_of(d, prefix):
    return sorted(h["key"] for h in d["hits"] if h["key"].startswith(prefix))


def text_scroll(c, d):
    """(p4), (p5) and (p7) on the text panel, as far as its scroll range lets each be told apart;
    the dump after them."""
    mx = d["scroll_max"][TEXT]
    if mx <= 0:
        print(f"wiki page: (p4), (p5), (p7) not run: the text does not scroll at {d['viewport'][2]}x{d['viewport'][3]}")
        return d
    x, y = c.centre(c.hit(d, "scroll:text"))
    c.keys(f"dwheel:{x},{y},-2")
    want = min(2 * WHEEL_UNITS, mx)
    d = wait_dump(c, lambda d: abs(d["scroll_drawn"][TEXT] - want) < 0.02, f"(p4) two notches down did not scroll the text to {want}")
    c.keys(f"dwheel:{x},{y},1")
    want -= WHEEL_UNITS
    d = wait_dump(c, lambda d: abs(d["scroll_drawn"][TEXT] - max(0, want)) < 0.02, "(p4) a notch up did not scroll back")
    print(f"wiki page: (p4) the wheel scrolled the text to {d['scroll_drawn'][TEXT]:g} of {mx:g} units")

    b = d["bars"][TEXT]
    assert b["track"][3] > b["track"][1] and b["thumb"][1] > 0, f"(p5) the text panel shows no scrollbar: {b}"
    tx, ty = (b["track"][0] + b["track"][2]) // 2, b["thumb"][0] + b["thumb"][1] // 2
    before, dy = d["scroll_drawn"][TEXT], 12
    c.keys(f"ddown:{tx},{ty}", f"dmove:{tx},{ty + dy}", f"dup:{tx},{ty + dy}")
    want = min(mx, before + dy * b["per_px"])
    d = wait_dump(c, lambda d: abs(d["scroll_drawn"][TEXT] - want) < 0.05,
                  f"(p5) a {dy} px drag of the thumb did not scroll the text from {before:g} to {want:g}")
    print(f"wiki page: (p5) the thumb dragged {dy} px scrolled the text {before:g} -> {d['scroll_drawn'][TEXT]:g}")

    # (p7) several notches in one frame: real wheel clicks, which the window procedure pumps in one
    # go, where an injected batch posts one event a flip. Told apart from one notch only where the
    # text scrolls past two
    n = min(BURST, int(mx // WHEEL_UNITS))
    if n < 2:
        print(f"wiki page: (p7) not run: the text scrolls {mx:g} units, under two {WHEEL_UNITS}-unit notches, "
              "so one notch and a burst reach the same limit")
        return d
    c.keys(f"dwheel:{x},{y},64")
    d = wait_dump(c, lambda d: d["scroll_drawn"][TEXT] == 0, "(p7) 64 notches up did not bring the text to the top")
    real_pointer(c, x, y)
    xdo(c, "click", "--repeat", n, "--delay", 1, 5)
    want = n * WHEEL_UNITS
    d = wait_dump(c, lambda d: abs(d["scroll_drawn"][TEXT] - want) < 0.02,
                  f"(p7) {n} real notches down did not scroll the text to {want}")
    print(f"wiki page: (p7) {n} real wheel notches in a burst scrolled the text {n} steps, to {want:g}")
    return d


MEGAMAP = "megamap"                            # (p8) the text entry: Quality of Life > Camera
TECHTREE = "techtree"                          # the tree's first entry: the Tech tree (techtree lane)


def page(c, shot=None):
    """(p1)..(p8): the page's controls, against the dump's state."""
    held_at(c, HELD_AT)
    qb, bs = f"entry:{tree_node('quickbuild')}", f"entry:{tree_node('buildshapes')}"
    qol, bld = f"fold:{tree_node(title='Quality of Life')}", f"fold:{tree_node(title='Building')}"
    d = c.open_wiki(expect_pause=True)
    d = wait_dump(c, lambda d: d["drawn_open"] and qb in keys_of(d, "entry:"), "(p1) the page was not drawn")
    assert (d["entry"], d["sim"]) == (TECHTREE, 0), \
        f"(p1) the open did not pick the tree's first entry, {TECHTREE}, with no demo: {d['entry']}/{d['demo']}"
    press(c, d, qb)
    d = wait_dump(c, lambda d: (d["entry"], d["demo"], d["sim"], d["stage"]) == ("quickbuild", "snap", 1, 1) and
                  page_drawn(d) and "demo:0" in keys_of(d, "demo:"),
                  f"(p1) {qb} did not start quickbuild's first demo, playing")
    for k in (qol, bld, qb, bs, "demo:0", "play", "replay", "x1", "x2", "try",
              "stage", "scroll:tree", "scroll:demos", "scroll:text", "close", "wiki", "window"):
        c.hit(d, k)
    print(f"wiki page: (p1) open on {TECHTREE}, then quickbuild/snap, {len(d['hits'])} controls drawn")

    press(c, d, bs)
    d = wait_dump(c, lambda d: d["entry"] == "buildshapes" and d["demo"] == "clicks", f"(p2) {bs} did not select buildshapes")
    d = wait_dump(c, lambda d: "demo:9" in keys_of(d, "demo:"), "(p2) buildshapes' ten demos were not drawn")
    t0 = press(c, d, "demo:1")
    d = wait_dump(c, lambda d: d["demo"] == "line" and fresh(d, t0), "(p2) demo:1 did not start buildshapes/line")
    print("wiki page: (p2) the second entry and its second demo selected")
    if shot:
        grab(c, shot)
    text_h = text_height(c, d)

    # Building's leaves are Quick Build and Build Lines; the Tech tree, Reclaiming's and Camera's entries and the
    # Replays category's Watching, Take over, Rewind and Players are drawn either way
    rest = sorted(f"entry:{tree_node(e)}" for e in (TECHTREE, "reclaim", MEGAMAP, WATCH, TAKEOVER, REWIND, PLAYERS))
    nb = tree_node(title="Building")
    press(c, d, bld)
    d = wait_dump(c, lambda d: d["folds"] == [nb] and keys_of(d, "entry:") == rest, f"(p3) {bld} did not fold Building")
    press(c, d, bld)
    d = wait_dump(c, lambda d: d["folds"] == [] and keys_of(d, "entry:") == sorted([qb, bs, *rest]),
                  f"(p3) {bld} did not unfold Building")
    print("wiki page: (p3) Building folded and unfolded")

    d = text_scroll(c, d)

    c.keys("esc")
    d = wait_dump(c, lambda d: not d["open"] and not d["sim"], "(p6) Esc did not close the window and free the demo")
    t0 = time.monotonic()
    d = c.open_wiki(expect_pause=True)
    d = wait_dump(c, lambda d: d["drawn_open"] and d["sim"], "(p6) the reopened page was not drawn")
    assert (d["entry"], d["demo"], d["folds"]) == ("buildshapes", "line", []), \
        f"(p6) the reopened page lost its selection: {d['entry']}/{d['demo']} folds {d['folds']}"
    assert fresh(d, t0), f"(p6) the demo did not start afresh at the open: tick {d['tick']}"
    print("wiki page: (p6) closed and reopened on the same entry and demo, the demo afresh")

    press(c, d, f"entry:{tree_node(MEGAMAP)}")
    d = wait_dump(c, lambda d: d["entry"] == MEGAMAP and d["drawn_entry"] == tree_leaf(MEGAMAP) and d["demo"] == ""
                  and d["sim"] == 0 and d["stage"] == 0,
                  f"(p8) entry:{tree_node(MEGAMAP)} did not select and draw the text entry {MEGAMAP}")
    drawn = sorted({h["key"] for h in d["hits"]} & {"stage", "play", "replay", "x1", "x2", "try"})
    assert not drawn, f"(p8) the text entry drew the stage's controls {drawn}"
    h = text_height(c, d)
    assert h > text_h, f"(p8) the text entry's text panel is {h} px tall, not taller than buildshapes' {text_h}"
    print(f"wiki page: (p8) {MEGAMAP} is a text entry: no demo, sim or stage, its text {h} px tall against {text_h}")
    if shot:
        grab(c, Path(shot).with_name(f"{Path(shot).stem}-text{Path(shot).suffix}"))
    c.keys("esc")
    wait_dump(c, lambda d: not d["open"], "(p8) Esc did not close it")


def text_height(c, d):
    """The drawn text panel's height, from the hit map's `scroll:text`"""
    x0, y0, x1, y1 = c.hit(d, "scroll:text")
    return y1 - y0


def xdo(c, *args):
    """xdotool on the instance's own display -- a private X server, never the owner's (the instance
    is created with `--display`): the device as a player's hand drives it, through the X server."""
    me = next(i for i in json.loads(tacli("ls", "--json")) if i["name"] == c.name)
    r = subprocess.run(["xdotool", *map(str, args)], capture_output=True, text=True, timeout=30,
                       env={**os.environ, "DISPLAY": me["display"]})
    assert r.returncode == 0, f"xdotool {' '.join(map(str, args))}: {r.stderr.strip()}"
    return me


def real_pointer(c, x, y):
    """The X pointer brought over client point (x, y) of the game's window, as the window open
    notes it (the dump's `ptr`, the client point of the last move the wiki took): moved to the
    point in the X window's own pixels, then by what that point read as, which is the client
    area's offset in the X window."""
    me = next(i for i in json.loads(tacli("ls", "--json")) if i["name"] == c.name)
    wid = me["window"][0]
    want = [x, y]
    at = [x, y]
    d = None
    for _ in range(3):
        xdo(c, "mousemove", "--window", wid, at[0], at[1])
        time.sleep(0.3)
        d = c.dump()
        if d["ptr"] == want:
            return
        if d["ptr"] != [-1, -1]:
            at = [at[0] + want[0] - d["ptr"][0], at[1] + want[1] - d["ptr"][1]]
    raise AssertionError(f"the real pointer reads {d['ptr'] if d else None}, not {want}")


# a line of the game's check (tagpu_wiki.c check): `<entry>/<demo>/<side>/<iface> <hash>`, or the same key and
# `did not start - <why>` for a demo the DLL's loader or sim refused
CHECK_LINE = re.compile(r"wiki check: (\S+?/\S+?/\d+/\d+) (?:([0-9a-f]{16})|did not start - .*)$")
REFUSED = "refused"


def check_hashes(lines):
    """The game's check as `{entry/demo/side/iface: hash}`, REFUSED for a demo that did not start."""
    out = {}
    for ln in lines:
        if (m := CHECK_LINE.search(ln)):
            out[m.group(1)] = m.group(2) or REFUSED
    return out


def simparity_hash(args):
    """`simparity.mjs --hash` with `args`: its lines, its closing `end` taken off. Its output goes to a file, never a
    pipe: node writes a file synchronously, while a pipe's writes still queued when it calls process.exit are lost
    [INFERRED: a players lane was given 365 of its 3795 records with exit 0 and nothing on stderr, three times under
    the gate's load and never alone]; the closing `end` proves the answer whole whatever the cause. No deadline: a
    simparity that never ends is a hang, which the gate's lane bound (GATE_LANE_S) ends."""
    import tempfile
    with tempfile.TemporaryFile(mode="w+", encoding="utf-8") as out:
        r = subprocess.run(["node", str(TREE / "tools/wiki/simparity.mjs"), "--hash", *args], stdout=out,
                           stderr=subprocess.PIPE, text=True)
        out.seek(0)
        lines = out.read().split("\n")
    what = f"simparity --hash {' '.join(a for a in args if not a.startswith(('/', '{')) and len(a) < 80)}"
    assert r.returncode == 0, f"{what}: {r.stderr.strip()[-1500:]}"
    while lines and lines[-1] == "":
        lines.pop()
    assert lines and lines[-1] == "end", f"{what}: its answer ends after {len(lines)} lines without its closing `end`: " \
                                         f"{r.stderr.strip()[-1500:]!r}"
    return lines[:-1]


def simparity_hashes(layout, pack=None, scripts=False):
    """The host's hashes of every demo in every context the game's check plays (tagpu_wiki.c check): each side of the
    sidebar layout file `layout` (tagpu_wiki.layout.json, the one the check played on and wrote: the running mod's,
    the fixture, or null and one side) at Interface Type 0 and 1, with that side's casting from the side pack `pack`
    when the layout is the mod's -- the check gives a casting on the mod's layout only -- and with `scripts` the
    units' scripts, from the packs gfx.py built from the same install, as the check runs them when its log says so.
    Keyed as check_hashes keys the game's lines; REFUSED where the host refuses the demo."""
    lay = json.loads(Path(layout).read_text())
    want = {}
    for k in range(len(lay["sides"]) if lay else 1):
        for i in (0, 1):
            for ln in simparity_hash(["--layout", str(layout), "--side", str(k), "--iface", str(i),
                                      *(["--pack", str(pack)] if pack else []), *(["--scripts"] if scripts else [])]):
                if ln.strip():
                    key, val = ln.split(None, 1)
                    want[f"{key}/{k}/{i}"] = REFUSED if val.startswith("refused") else val.strip()
    return want


def check_against(got, want, what):
    """The game's check equal to the host's, key for key: the same contexts played, each hash equal, and a demo
    refused on one side exactly when it is on the other. A difference fails naming its keys."""
    missing, extra = sorted(set(want) - set(got)), sorted(set(got) - set(want))
    differ = sorted(k for k in set(want) & set(got) if got[k] != want[k])
    assert not (missing or extra or differ), \
        f"{what} the game's check and simparity --hash differ: " + "; ".join(
            f"{name} {', '.join(f'{k} (game {got.get(k)}, host {want.get(k)})' for k in keys[:12])}"
            f"{f' and {len(keys) - 12} more' if len(keys) > 12 else ''}"
            for name, keys in (("not played in the game:", missing), ("played only in the game:", extra),
                               ("differ:", differ)) if keys)
    return len(want)


def pack_for_layout(layout):
    """The side pack whose layout is the game's (tagpu_wiki.layout.json), whose castings the check plays on the mod's
    layout: the one pack under SIDE_PACKS with the same layout, or a failure naming why."""
    game = layout_norm(json.loads(Path(layout).read_text()))
    hits = [d for d in sorted(SIDE_PACKS.glob("*")) if (d / "side.json").is_file()
            and layout_norm(json.loads((d / "side.json").read_text())["layout"]) == game]
    assert len(hits) == 1, (f"the game's layout {layout} is the layout of {len(hits)} side packs "
                            f"({', '.join(d.name for d in hits) or 'none: tools/wiki/sidepacks.py builds them'})")
    return hits[0]


def tick_rate(c, speed, ticks=60):
    """(d2) the demo's pace on its own clock (tagpu_wiki.c, THE CLOCK'S OWN ACCOUNT): from one dump to
    a later one of the same demo, the ticks it played equal 30 x `speed` x the seconds the page's
    clock played, less the ticks STEPS_MAX took off them, to within the one tick a fill may leave
    owed. Exact under any load: a slow frame is seconds the clock clamped, and ticks it took off,
    never a rate the harness measured. (ticks played, clock seconds, the later dump)"""
    a = c.dump()
    assert a["speed"] == speed and not a["turbo"], f"(d2) the demo is not at {speed}x on the clock: {a}"
    b = wait_dump(c, lambda d: d["tick"] - a["tick"] >= ticks or d["done"] or d["demo"] != a["demo"],
                  f"(d2) {a['demo']} did not play {ticks} ticks", seconds=120)
    assert b["demo"] == a["demo"] and not b["done"], f"(d2) the demo ended or changed inside the window, at tick {b['tick']}"
    played, secs = b["tick"] - a["tick"], b["clock_s"] - a["clock_s"]
    owed = 30 * speed * secs - (b["clipped"] - a["clipped"])
    assert abs(played - owed) < 1.01, (f"(d2) {a['demo']} at {speed}x played {played} ticks over {secs:.3f} s of its "
                                       f"clock, where the clock owes {owed:.2f}")
    return played, secs, b


def turbo(c, k):
    """tagpu_wiki.turbo at k ticks a fill (0: gone, the demo on the clock again), once the game says so"""
    f, start = c.gamedir / "tagpu_wiki.turbo", c.mark()
    if k:
        trigger(f, f"{k}\n")
        wait_line(c, start, r"wiki: tagpu_wiki\.turbo: a playing demo steps", "the turbo was not read")
    else:
        f.unlink(missing_ok=True)
        wait_line(c, start, r"wiki: tagpu_wiki\.turbo: gone", "the turbo's end was not read")


def mockup_shot(state, path, out=None):
    """The mockup at the same state -- the screen, the entry, the demo paused at the tick -- grabbed
    headless by playwright-cli, one CSS pixel a device pixel, as wikilaycheck.py opens it. The
    sidebar is the mod's (`mod`, a tools/wiki/sidepacks.py pack name, stock by default), its pack
    loaded before the demo is read. `look` "game" draws the stage in the game's graphics and the
    sidebar in the mod's pictures, as the game draws both (gfx=game, on the GPU as
    tools/wiki/stage3dcheck.py renders it); without it the stage is the whitebox. tools/wiki/serve.py
    serves it, so its demo plays with the units' scripts as the game's does. A frame:game entry's demo is its replay,
    stepped to the demo tick as tagpu_wiki.shot steps the game's. Returns the frame's viewer's cursor, the point it
    is drawn at in the picture's pixels, or None. A dict `out` is given the stage HUD's chart, None while the stats
    window is closed: `rect`, its SVG [x0, y0, x1, y1) on the device pixels hud.js pins it to (pinChart), and `plot`,
    its plot area [x0, y0, x1, y1) as hud.js chart() places it (layout.json chart.plot, the legend's width R from the
    SVG's data-chart), both in the picture's pixels, unrounded."""
    sys.path.insert(0, str(TREE / "tools/wiki"))
    import wikilaycheck as wl
    from PIL import Image
    gw, gh = state["res"]
    game = state.get("look") == "game"
    url = (f"/tools/wiki/mockup/index.html?res={gw}x{gh}&open&skin=kit&sidebar=mod&mod={state.get('mod', 'stock')}"
           f"&rewind=0{'&gfx=game' if game else ''}&entry={state['entry']}&demo={state['demo_n'] + 1}")
    m = MockupPage.at(path.parent, game)
    run = m.run
    if m.url != url:
        m.url, m.tick = None, None
        run("resize", str(gw + 34), str(gh + 900))
        run("goto", f"http://127.0.0.1:{m.httpd.server_address[1]}{url}")
        # THE PAGE SETTLED (wiki.js settled): the content, the skin's kit, the mod's sidebar pack, the fonts, and with
        # the game look the demo's stage -- WikiGfx keys a stage `<entry>.<scene>`, WikiPage.stageId() -- each
        # 'pending: <what>' only while a load it waits on is in flight. Every such load resolves or fails, and every
        # state that cannot change by itself (a failed sim, a missing demo, a kit that did not load, a frame that
        # threw) answers its reason instead, so the wait's verdict has no timing: a picture of a page still loading
        # is never taken, and a failure is named. Each eval waits a slice inside the page (a playwright-cli call is a
        # process, a second each) and says where it stands; the slice decides nothing. SETTLE_S only bounds a page
        # that breaks that rule, failing with what it was still waiting for; it never passes a picture
        status = ("() => window.WikiPageFailed ? `the page did not start: ${WikiPageFailed}`"
                  " : !window.WikiPage ? 'pending: the page scripts and layout.json'"
                  + (" : !window.WikiGfx ? 'gfx.js is not loaded'" if game else "")
                  + " : WikiPage.settled()")
        end = time.monotonic() + SETTLE_S
        while (ready := wl.result(run("eval", f"async () => {{ const s = {status}, t0 = performance.now();"
                                              " while (s().startsWith('pending') && performance.now() - t0 < 10000)"
                                              " await new Promise(r => setTimeout(r, 50)); return s(); }").stdout)) \
                and ready.startswith("pending"):
            assert time.monotonic() < end, \
                f"the mockup page was still {ready} after {SETTLE_S} s ({state['entry']}, demo {state['demo_n'] + 1}" \
                f"{', game look' if game else ''}): a load that never resolved, which wiki.js settled() rules out"
        assert ready == "ready", f"the mockup page did not settle ({state['entry']}, " \
                                 f"demo {state['demo_n'] + 1}{', game look' if game else ''}): {ready}"
        m.url = url
    # THE DEMO AT THE TICK: afresh and paused in one task, whatever the load left it at (past the tick, or done: play
    # on a done demo restarts it playing), and no frame runs between the two; or, on a page this process paused at an
    # earlier tick of the same demo, stepped on from there -- the same state, as the simulation is deterministic and
    # only these steps drive the paused page
    fresh = m.tick is None or m.tick > state["tick"]
    m.tick = None
    v = wl.result(run("eval", "async () => { const S = WikiPage.state, $ = s => document.querySelector(s);"
                              + (" $('#c-replay').click(); if (S.playing) $('#c-play').click();" if fresh else
                                 " if (S.playing) throw new Error('the page this process paused is playing');")
                              + " const sim = WikiPage.sim(), rep = WikiPage.replay();"
                              f" if (sim) while (sim.tick < {state['tick']} && !sim.done) sim.step();"
                              f" else while (rep.view().tick < {state['tick']} && !rep.view().done) rep.step();"
                              " for (let i = 0; i < 4; i++) await new Promise(r => requestAnimationFrame(r));"
                              " const f = $('#frame').getBoundingClientRect();"
                              " const F = WikiPage.frameDrawn && WikiPage.frameDrawn(), q = F && F.cursor,"
                              " c = $('#stage'), r = c.getBoundingClientRect();"
                              " const at = q ? [r.left + q.x * r.width / c.width - f.left, r.top + q.y * r.height / c.height - f.top] : null;"
                              " const k = $('#stagehud [data-chart]'), b = k && k.getBoundingClientRect();"
                              " const ch = b ? [b.left, b.top, b.right, b.bottom, k.dataset.chart, k.getAttribute('viewBox')] : null;"
                              " return JSON.stringify([f.left, f.top, f.width, f.height, sim ? sim.tick : rep.view().tick, at, ch]); }").stdout)
    assert v, f"the mockup page could not be stepped to tick {state['tick']} ({state['entry']}, demo {state['demo_n'] + 1})"
    fx, fy, fw, fh, tick, cursor_at, chart = json.loads(v)
    assert (round(fw), round(fh)) == (gw, gh) and tick == state["tick"], \
        f"the mockup's frame is {fw} x {fh} at tick {tick}, not {gw} x {gh} at {state['tick']}"
    m.tick = tick
    run("screenshot", f"--filename={m.tmp / 'page.png'}")
    Image.open(m.tmp / "page.png").crop((round(fx), round(fy), round(fx) + gw, round(fy) + gh)).save(path)
    print(f"wiki: the mockup at the same state grabbed to {path}")
    if out is not None:
        out["chart"] = chart and chart_box(chart, round(fx), round(fy))
    return cursor_at


SETTLE_S = 1200                          # mockup_shot: the page settles in 34..128 s alone (MEASURED 2026-11-11, the
                                         # takeover lane's first picture); a page past this broke settled()'s rule
PW_CALL_S = 600                          # MockupPage.run: a call's own wait in the page is at most a 10 s slice


class MockupPage:
    """mockup_shot's page, one a process: its server, its playwright-cli browser and the page it has open, kept from
    one picture to the next so that a picture of the same demo needs no load, and one at a later tick no replay from
    the start. A new look (the game's, on the GPU, or the whitebox) launches a browser of its own; the process's exit
    closes the last."""
    open_ = None

    @classmethod
    def at(cls, folder, game):
        if cls.open_ and cls.open_.game == game:
            return cls.open_
        if cls.open_:
            cls.open_.close()
        cls.open_ = cls(folder, game)
        return cls.open_

    def __init__(self, folder, game):
        import atexit
        self.game, self.url, self.tick = game, None, None
        self.httpd = SourceFileLoader("wikiserve", str(TREE / "tools/wiki/serve.py")).load_module().server(quiet=True)
        self.tmp = folder / f".mock{os.getpid()}"
        self.tmp.mkdir(parents=True, exist_ok=True)
        cfg = self.tmp / "pw.json"
        launch = {"ignoreDefaultArgs": ["--hide-scrollbars"]}
        if game:
            import stage3dcheck
            launch.update(headless=True, args=stage3dcheck.GPU_ARGS["vulkan"])
        cfg.write_text(json.dumps({"browser": {"contextOptions": {"deviceScaleFactor": 1, "viewport": {"width": 1200, "height": 900}},
                                               "launchOptions": launch}}))
        self.pw = ["playwright-cli", f"-s=wikishot{os.getpid()}", f"--config={cfg}"]
        self.run("open", "about:blank")
        self.closed = False
        atexit.register(self.close)

    def run(self, *a):
        """One playwright-cli call. PW_CALL_S only bounds a call that never returns -- a browser or a page whose main
        thread is stuck -- and fails naming it; an answer of any kind is the caller's to judge."""
        try:
            return subprocess.run(self.pw + list(a), capture_output=True, text=True, cwd=self.tmp, timeout=PW_CALL_S)
        except subprocess.TimeoutExpired:
            raise AssertionError(f"playwright-cli {a[0]} did not return in {PW_CALL_S} s: the mockup's browser or its "
                                 f"page is stuck") from None

    def close(self):
        if self.closed:
            return
        self.closed = True
        try:
            self.run("close")
        except AssertionError as e:
            print(f"wiki: {e}")
        self.httpd.shutdown()
        shutil.rmtree(self.tmp, ignore_errors=True)
        if MockupPage.open_ is self:
            MockupPage.open_ = None


def chart_box(chart, ox, oy):
    """The stats window's chart from mockup_shot's page: its SVG's client rect, data-chart (`W H R`, its size and the
    legend's width in units) and view box, as {rect, plot} in the pixels of a picture cropped at (ox, oy). The plot is
    hud.js chart()'s [Lp, Tp] to [W - R, H - plot.b] in the SVG's units, mapped through the view box to its pixels."""
    x0, y0, x1, y1, dc, vb = chart
    W, H, R = map(float, dc.split())
    vx, vy, vw, vh = map(float, vb.split())
    P = json.loads((TREE / "art/hud/layout.json").read_text())["chart"]["plot"]
    sx, sy = (x1 - x0) / vw, (y1 - y0) / vh
    X, Y = (lambda u: x0 - ox + (u - vx) * sx), (lambda v: y0 - oy + (v - vy) * sy)
    return {"rect": [x0 - ox, y0 - oy, x1 - ox, y1 - oy], "plot": [X(P["l"]), Y(P["t"]), X(W - R), Y(H - P["b"])]}


def demos(c, shots, res):
    """(d1)..(d6): the demos' parity in the game, their clock, the controls, captures beside the
    mockup's, and what the page costs the game thread."""
    held_at(c, HELD_AT)
    start = c.mark()
    (c.gamedir / "tagpu_wiki.check").write_text("")
    end = time.monotonic() + 120
    while not (line := c.found(start, r"wiki check: \d+ demos played")):
        assert time.monotonic() < end, "(d1) no `wiki check: N demos played` line in 120 s"
        time.sleep(0.5)
    lay = c.found(start, r"wiki check: the sidebar layout is ")
    assert lay, "(d1) no `wiki check: the sidebar layout is` line"
    print(f"wiki demos: (d1) {lay.split('wiki check: ', 1)[1]}")
    layf = c.gamedir / "tagpu_wiki.layout.json"
    pack = pack_for_layout(layf) if "the mod's" in lay else None
    # the check names both of its sources; simparity --hash --scripts gives the host both or neither, as the game's one 3D
    # load does, so a line that says otherwise, or does not say, is a failure rather than a guess
    src = re.search(r"the units' scripts are (on|off), their sounds (on|off)", lay)
    assert src, f"(d1) the check's line does not say whether the units' scripts and sounds are on: {lay}"
    assert src.group(1) == src.group(2), f"(d1) the game's check has scripts {src.group(1)} but sounds {src.group(2)}"
    n = check_against(check_hashes(c.log[start:]), simparity_hashes(layf, pack, src.group(1) == "on"), "(d1)")
    print(f"wiki demos: (d1) {line.split('wiki check: ', 1)[1]}; all {n} hashes (every side at both interface types"
          f"{f', with {pack.name} castings' if pack else ''}) equal simparity --hash")
    # a game entry's demos, played as replays: their cost in the game, what the replay layer's step budgets are set from
    for ln in c.log[start:]:
        if "wiki check: the replay " in ln:
            print(f"wiki demos: (d1) {ln.split('wiki check: ', 1)[1]}")

    c.open_wiki(expect_pause=True)
    d = to_entry(c, "quickbuild", "(d2)")
    t0 = press(c, d, "demo:3")
    wait_dump(c, lambda d: d["demo"] == "bestfit" and fresh(d, t0), "(d2) demo:3 did not start quickbuild/bestfit")
    n1, s1, d = tick_rate(c, 1)
    press(c, d, "x2")
    d = wait_dump(c, lambda d: d["speed"] == 2, "(d2) x2 did not set 2x")
    # from the start again, so the window at 2x ends inside the demo's 722 ticks however long the
    # dumps take to come back
    t0 = press(c, d, "replay")
    wait_dump(c, lambda d: d["playing"] and fresh(d, t0), "(d2) replay did not restart the demo at 2x")
    n2, s2, d = tick_rate(c, 2)
    print(f"wiki demos: (d2) quickbuild/bestfit on its own clock: {n1} ticks in {s1:.3f} s at 1x, {n2} in {s2:.3f} s at "
          f"2x, each 30 a second times the speed less what the clock clamped, to within a tick")

    # from the start again, so the pause lands inside the demo however long the dumps take
    t0 = press(c, d, "replay")
    d = wait_dump(c, lambda d: d["playing"] and fresh(d, t0), "(d3) replay did not restart the demo")
    press(c, d, "play")
    d = wait_dump(c, lambda d: not d["playing"], "(d3) play did not pause the demo")
    assert not d["done"], f"(d3) the demo ended before play paused it, at tick {d['tick']}"
    t = d["tick"]
    time.sleep(1.5)
    d = c.dump()
    assert d["tick"] == t, f"(d3) the paused demo ran from tick {t} to {d['tick']}"
    t0 = press(c, d, "replay")
    d = wait_dump(c, lambda d: d["playing"] and fresh(d, t0), "(d3) replay did not restart the demo, playing")
    press(c, d, "demo:5")
    d = wait_dump(c, lambda d: d["demo"] == "cancel", "(d3) demo:5 did not select quickbuild/cancel")
    turbo(c, 8)                  # to its end the sooner; an end is an end at any pace
    try:
        d = wait_dump(c, lambda d: d["done"], "(d3) quickbuild/cancel did not end", seconds=120)
    finally:
        turbo(c, 0)
    t = d["tick"]
    time.sleep(1.0)
    d = c.dump()
    assert d["done"] and d["tick"] == t, f"(d3) the ended demo did not hold its last frame: {t} -> {d['tick']}"
    t0 = press(c, d, "play")
    d = wait_dump(c, lambda d: not d["done"] and fresh(d, t0), "(d3) play on an ended demo did not start it again")
    press(c, d, "x1")
    wait_dump(c, lambda d: d["speed"] == 1, "(d3) x1 did not set 1x")
    print("wiki demos: (d3) pause, replay, the last frame held and played again")

    # (d4) each entry with a demo paused mid-play, on the tick tagpu_wiki.pause asks for, grabbed beside
    # the mockup at the same state -- the retail game's, so the stock pack's sidebar: past tick 150 of
    # either building demo, the METAL ring at 190, its drag nearly out before its release at 248, and
    # the ENERGY ring at 812, its two trees reclaimed (780, 807) and so gone from the game look's image
    # before the demo's end at 878. The turbo plays each there the sooner; the pause is on its tick at any pace.
    turbo(c, 8)
    try:
        for entry, k, demo, at in (("quickbuild", 0, "snap", 150), ("buildshapes", 1, "line", 150),
                                   ("reclaim", 2, "metal", 190), ("reclaim", 3, "energy", 812)):
            start = c.mark()
            trigger(c.gamedir / "tagpu_wiki.pause", f"{entry} {k + 1} {at}\n")
            asked = wait_line(c, start, r"wiki: (pause \d+ asked|tagpu_wiki\.pause: )", f"(d4) {entry}/{demo}")
            assert re.search(r" asked: .*\d$", asked), f"(d4) {asked}"
            n = re.search(r"pause (\d+) asked", asked).group(1)
            wait_line(c, start, rf"wiki: pause {n}: ", f"(d4) {entry}/{demo} did not pause at tick {at}", 120)
            d = wait_dump(c, lambda d: d["entry"] == entry and d["demo"] == demo and not d["playing"],
                          f"(d4) {entry}/{demo} is not the paused demo")
            assert d["tick"] == at and not d["done"], f"(d4) {entry}/{demo} paused at tick {d['tick']}, not {at}"
            time.sleep(1.0)          # the paused frame presented
            if shots:
                shots.mkdir(parents=True, exist_ok=True)
                base = shots / f"{res}-{entry}-{demo}-t{d['tick']}"
                grab(c, base.with_suffix(".game.png"))
                mockup_shot({"res": [int(v) for v in res.split("x")], "entry": entry, "demo_n": k, "tick": d["tick"],
                             "mod": "stock", "look": "game"}, base.with_suffix(".mockup.png"))
            print(f"wiki demos: (d4) {entry}/{demo} paused at tick {d['tick']}")
    finally:
        turbo(c, 0)

    # (d5) the game thread's cost: the most one fill of the open page took, the demos above playing
    d = c.dump()
    print(f"wiki demos: (d5) the page cost the game thread at most {d['cost_max_ms']:.3f} ms in one frame "
          f"over {d['cost_frames']} frames (the plan's target is under 0.5 ms)")
    c.keys("esc")
    wait_dump(c, lambda d: not d["open"], "(d5) Esc did not close the window")


TRY_DEMOS = (("quickbuild", "snap", 83), ("buildshapes", "line", 60))   # (entry, the demo, the input before
                                         # which the stage is grabbed)
TRY_KEYS = {"shift": "shift", "alt": "alt", "ctrl": "ctrl", "z": "z", "x": "x"}
SIDE_W = 128                             # the sidebar's column, in the stage's world units left of x = 0


def demo_inputs(entry, demo_id):
    return next(x for x in json.loads((TREE / f"art/wiki/entries/{entry}.json").read_text())["demos"]
                if x["id"] == demo_id)["inputs"]


def stage_fit(d):
    """tagpu_wikistage_fit on the stage the dump's hit map drew: the map's scale and the client
    pixel of its world origin, from the stage's canvas -- its `stage` hit -- and the frame's unit,
    as both of the game's threads fit it. The content is the map and, with the sidebar on (the
    dump's `side_h` rows), the 128-unit column left of it, as tall as the taller of the two."""
    x0, y0, x1, y1 = Wiki.hit(d, "stage")
    u, (mw, mh), cell, side = d["u"], d["map"], 16, d.get("side_h", 0)
    pad = 6 * u
    cx0, cw, ch = (-SIDE_W, SIDE_W + mw * cell, max(mh * cell, side)) if side > 0 else (0, mw * cell, mh * cell)
    s = min((x1 - x0 - 2 * pad) / cw, (y1 - y0 - 2 * pad) / ch)
    return s, x0 + (x1 - x0 - cw * s) / 2 - cx0 * s, y0 + (y1 - y0 - ch * s) / 2


def try_view(c, d, what):
    """Try it yourself as the game played it, read back through the host: the dump's state hash must
    equal simparity.mjs --try's -- the host fed the inputs the dump logged at the ticks it logged them
    -- and then tools/wiki/sideview.mjs --dump's view describes the game's simulation: the routed
    screen, its page and gadget states, the armed mode, the selection's orders."""
    assert not d["try_cut"], f"{what}: the dump's log of Try it was cut ({d['try_cut']} inputs)"
    dumpf = c.gamedir / "tagpu_wiki.try.json"
    dumpf.write_text(json.dumps(d))
    try:
        r = subprocess.run(["node", str(TREE / "tools/wiki/simparity.mjs"), "--try", str(dumpf)], capture_output=True,
                           text=True, timeout=300)
        assert r.returncode == 0, f"simparity --try: {r.stderr.strip()}"
        if r.stdout.strip() != d["hash"]:
            # kept for an offline replay: simparity.mjs --try <it>
            kept = c.gamedir / "tagpu_wiki.try.differ.json"
            kept.write_text(dumpf.read_text())
            raise AssertionError(f"{what}: the game's Try it hashes {d['hash']} at tick {d['tick']}, the host fed its inputs "
                                 f"{r.stdout.strip()}; the dump kept in {kept}")
        r = subprocess.run(["node", str(TREE / "tools/wiki/sideview.mjs"), "--dump", str(dumpf)], capture_output=True,
                           text=True, timeout=300)
        assert r.returncode == 0, f"sideview --dump: {r.stderr.strip()}"
    finally:
        dumpf.unlink(missing_ok=True)
    return json.loads(r.stdout)


def view_side(d, sv, what):
    """The layout side the game's wiki plays, from its state dump `d`: `ctx.side`, the side its simulation was made
    for, which on the mod's layout is the engine's own (`engine_side`, the controlled player's PlayerInfo+0x95). Its
    types hold the shown builder's pages and its GEN is the ORDERS tab's screen. The view `sv` is sideview.mjs's replay
    of the dump, made with the same ctx, so it must show that side too."""
    lay, ctx = d["layout"], d.get("ctx") or {}
    k = ctx.get("side")
    assert isinstance(k, int) and 0 <= k < len(lay["sides"]), f"{what}: the dump's ctx names no side of the layout: {ctx}"
    if d["layout_src"] == "mod":
        assert k == d["engine_side"], f"{what}: the wiki plays side {k} on the mod's layout, the engine's is {d['engine_side']}"
    assert sv and sv.get("index") == k, f"{what}: the host's replay shows side {sv and sv.get('index')}, the game side {k}: {sv}"
    return lay["sides"][k]


def side_by_prefix(lay, prefix, what):
    """The layout side whose screens carry `prefix`, the engine's own side prefix (main + 0x37F5B + side * 0x232, the
    one its MAIN2's file name starts with): the side the player plays in the running game."""
    hit = [sd for sd in lay["sides"] if sd["prefix"].upper() == prefix.upper()]
    assert len(hit) == 1, f"{what}: {len(hit)} sides of the layout have the prefix {prefix}: {[sd['name'] for sd in lay['sides']]}"
    return hit[0]


def side_centre(lay, screen, i):
    """Gadget i of a layout screen: its centre in the stage's world units, where the build trip
    presses it (tagpu_wikisim.c centre_of)."""
    s = lay["screens"][screen]
    gx, gy, gw, gh = s["gadgets"][i]["rect"]
    return -SIDE_W + gx + gw / 2, s["y"] + gy + gh / 2


def side_gadget(lay, screen, pred, what):
    i = next((k for k, g in enumerate(lay["screens"][screen]["gadgets"]) if pred(g) and not g.get("hidden")), None)
    assert i is not None, f"{what}: {screen} has no such gadget"
    return i


class Stage:
    """The Try it stage's client geometry (stage_fit) and the presses given on its sidebar: each
    a move onto the gadget's centre, the left button down and up there -- a release inside, where
    the engine's buttons act (0x4A6AE0), a tab having acted on the press already. Every world
    point given is kept, so the log's moves can be checked against them."""

    def __init__(self, c, d):
        self.c = c
        self.s, self.ox, self.oz = stage_fit(d)
        self.points, self.want = [], []

    def client(self, x, z):
        return round(self.ox + x * self.s), round(self.oz + z * self.s)

    def click(self, x, z):
        """a left click at world point (x, z): a move there, the button down and up there"""
        at = self.client(x, z)
        self.c.keys("dmove:%d,%d" % at, "ddown:%d,%d" % at, "dup:%d,%d" % at)
        self.points.append((x, z))
        self.want += [["down", "lmb"], ["up", "lmb"]]
        return at

    def press(self, lay, screen, i):
        return self.click(*side_centre(lay, screen, i))

    def view(self, what):
        return try_view(self.c, self.c.dump(), what)

    def arm(self, T, what):
        """T armed through the sidebar, as a player arms it: the pager pressed the nearer way round
        to T's page (a tie goes to NEXT, as the build trip goes), then T's button. The page reached
        and the mode armed are read back from the simulation."""
        v = self.view(what)
        d = self.c.dump()
        sv, lay = v["side"], d["layout"]
        types = view_side(d, sv, what)["types"]
        assert sv["type"] in types, f"{what}: the sidebar shows no builder's page: {sv}"
        pages = types[sv["type"]]["pages"]
        holds = [k for k, n in enumerate(pages, 1) if any(g["role"] == "build" and g.get("unit") == T
                                                          for g in lay["screens"][n]["gadgets"])]
        assert holds, f"{what}: no page of {sv['type']} holds {T}"
        n, page, p = len(pages), sv["page"], holds[0]
        k_next, k_prev = (p - page) % n, (page - p) % n
        role = "next" if k_next <= k_prev else "prev"
        for _ in range(min(k_next, k_prev)):
            self.press(lay, pages[page - 1], side_gadget(lay, pages[page - 1], lambda g: g["role"] == role, what))
            page = page % n + 1 if role == "next" else (page - 2) % n + 1
        v = self.view(what)
        assert v["side"]["screen"] == pages[p - 1] and v["side"]["page"] == p, \
            f"{what}: {min(k_next, k_prev)} x {role.upper()} did not reach page {p} ({pages[p - 1]}): {v['side']}"
        i = side_gadget(lay, pages[p - 1], lambda g: g["role"] == "build" and g.get("unit") == T, what)
        assert v["side"]["state"][i] == 0, f"{what}: {T}'s button on {pages[p - 1]} is not live: state {v['side']['state'][i]}"
        self.press(lay, pages[p - 1], i)
        v = self.view(what)
        assert v["mode"] == f"build:{T}", f"{what}: the release on {T}'s button armed {v['mode']}"
        return min(k_next, k_prev), role, p


def replay_try(c, d, entry, demo_id, grab_at=None, shot=None):
    """One demo's inputs (art/wiki/entries/<entry>.json) given to Try it yourself as device input:
    each world point turned into the client point the dump's stage shows it at (stage_fit
    inverted), a move as `dmove:`, the left button as `ddown:`/`dup:` there, the right as
    `down:rbutton`/`up:rbutton` where the pointer is, a key as `down:`/`up:`, a build as a player
    arms it on the stage's sidebar (Stage.arm), the pointer then brought back to the demo's point;
    captions are the demo's own and are skipped. With `grab_at`, the presented frame is grabbed to
    `shot` before that input is given. The Stage, holding what the simulation must have been given
    without its moves, and every world point given."""
    st = Stage(c, d)
    at = None
    pending, arms = [], []

    def flush():
        if pending:
            c.keys(*pending)
        pending.clear()

    for i, ev in sorted(enumerate(demo_inputs(entry, demo_id)), key=lambda p: (p[1]["at"], p[0])):
        if shot and grab_at is not None and i == grab_at:
            flush()
            time.sleep(1.0)
            grab(c, shot)
        if "move" in ev:
            at = st.client(*ev["move"])
            st.points.append(tuple(ev["move"]))
            pending.append("dmove:%d,%d" % at)
        for kind in ("down", "up"):
            k = ev.get(kind)
            if k is None:
                continue
            st.want.append([kind, k])
            if k in ("lmb", "rmb"):
                assert at, f"{entry}/{demo_id}: a button before any move"
                pending.append(("ddown:%d,%d" if kind == "down" else "dup:%d,%d") % at if k == "lmb"
                               else f"{kind}:rbutton")
            else:
                pending.append(f"{kind}:{TRY_KEYS[k]}")
        if "build" in ev:
            flush()
            arms.append((ev["build"], *st.arm(ev["build"], f"(t2) {entry}/{demo_id}: {ev['build']}")))
            if at:
                pending.append("dmove:%d,%d" % at)
    flush()
    return st, arms


T2C_SITE = (80, 288)                     # (t2c) the world point its placement clicks: where buildshapes/line starts the
                                         # line it lets go of (Shift up before the button), so no build order of that
                                         # Try it ever covers it, and mobile units never block a site (tasim_site_ok)


def side_controls(c, d):
    """(t2c) the sidebar's other controls, on the ARMCK the last demo left selected and armed (its last inputs let go
    of a line and keep the building armed): NEXT and PREV page it, ORDERS shows the side's GEN and BUILD its page
    again (tabs act on the press); a click on the map places the armed building -- the ARMCK's one order, the
    building put away -- and the sidebar arms it again; and STOP disarms and empties the orders. Each is read back
    from the simulation, whose hash equals the game's at every read.

    TRY IT IS PAUSED THROUGHOUT, through the page's play control, and its input stands between two ticks
    (tagpu_wikisim_input), so no tick runs between the placement and STOP: the order STOP has to clear is the one the
    click gave, there by construction, never one of the demo's that the ARMCK may or may not have worked off by the
    tick wall time let Try it reach. The tick standing from the pause to STOP is checked."""
    press(c, d, "play")
    d = wait_dump(c, lambda d: not d["playing"], "(t2c) play did not pause Try it")
    paused_at = d["tick"]
    st = Stage(c, d)
    lay = d["layout"]
    v = st.view("(t2c)")
    sv = v["side"]
    shown = view_side(d, sv, "(t2c)")
    pages = shown["types"][sv["type"]]["pages"]
    n, page, screen = len(pages), sv["page"], sv["screen"]
    gen = shown["gen"]
    steps = []
    for role, want in (("next", page % n + 1), ("prev", page)):
        st.press(lay, screen, side_gadget(lay, screen, lambda g: g["role"] == role, "(t2c)"))
        v = st.view(f"(t2c) {role.upper()}")
        assert v["side"]["page"] == want and v["side"]["screen"] == pages[want - 1], \
            f"(t2c) {role.upper()} on {screen} did not show page {want}: {v['side']}"
        screen = v["side"]["screen"]
        steps.append(f"{role.upper()} -> {screen}")
    for role, want in (("orders", gen), ("buildtab", screen)):
        st.press(lay, v["side"]["screen"], side_gadget(lay, v["side"]["screen"], lambda g: g["role"] == role, "(t2c)"))
        v = st.view(f"(t2c) {role}")
        assert v["side"]["screen"] == want, f"(t2c) the {role} tab did not show {want}: {v['side']}"
        steps.append(f"{role} -> {want}")
    assert v["mode"].startswith("build:") and v["selected"], \
        f"(t2c) the demo left no building armed on a selection: mode {v['mode']}, selected {v['selected']}"
    T = v["mode"].split(":", 1)[1]
    st.click(*T2C_SITE)
    v = st.view("(t2c) the placement")
    placed = {u: [o["k"] for o in os] for u, os in v["orders"].items()}
    assert v["mode"] == "contextual" and placed and all(k == ["build"] for k in placed.values()), \
        f"(t2c) a click at {T2C_SITE} with {T} armed did not place it alone: mode {v['mode']}, orders {placed}"
    steps.append(f"{T} placed at {T2C_SITE}: {placed}")
    k, role, p = st.arm(T, "(t2c)")
    steps.append(f"{T} armed again on page {p} after {k} x {role.upper()}")
    v = st.view("(t2c) armed")
    before = {u: len(o) for u, o in v["orders"].items()}
    assert v["mode"] == f"build:{T}" and before == {u: 1 for u in placed}, \
        f"(t2c) STOP needs {T} armed and the placement's order: mode {v['mode']}, orders {before}"
    st.press(lay, v["side"]["screen"], side_gadget(lay, v["side"]["screen"], lambda g: g["role"] == "stop", "(t2c)"))
    v = st.view("(t2c) STOP")
    assert v["mode"] == "contextual" and not any(v["orders"].values()), \
        f"(t2c) STOP left mode {v['mode']} and orders {v['orders']}"
    steps.append(f"STOP: {before} orders and the armed building -> none")
    d = c.dump()
    assert d["tick"] == paused_at, f"(t2c) Try it ran from tick {paused_at} to {d['tick']} while paused"
    got = [[k, a] for _, k, a, *_ in d["try_log"] if k != "move"]
    assert got[-len(st.want):] == st.want, f"(t2c) the game gave its simulation {got[-len(st.want):]}, the presses {st.want}"
    print(f"wiki try: (t2c) on the sidebar, Try it paused at tick {d['tick']}: {'; '.join(steps)}; "
          f"hash {d['hash']} equal to the host's")
    press(c, d, "play")
    return wait_dump(c, lambda d: d["playing"], "(t2c) play did not start Try it again")


def one_cursor(c, d):
    """(t2b) Try it shows exactly one cursor: with the pointer over a gadget of the stage's sidebar,
    one, on the stage, and over the stage's centre one, on the stage -- the stage's, the player's
    hidden; over the page's play control, off the stage, the player's alone. Found against the
    game's own frames (tools/wiki/gfx.py's pack), as cursor's (c2)."""
    import numpy as np
    from PIL import Image
    frames = sprite_frames()
    x0, y0, x1, y1 = c.hit(d, "stage")
    st = Stage(c, d)
    v = st.view("(t2b)")
    lay = d["layout"]
    gx, gz = side_centre(lay, v["side"]["screen"],
                         side_gadget(lay, v["side"]["screen"], lambda g: g["role"] == "buildtab", "(t2b)"))
    path = c.gamedir / "tagpu_wiki.cursor.png"
    for where, at, on_stage in (("the sidebar's BUILD tab", st.client(gx, gz), 1),
                                ("the stage", ((x0 + x1) // 2, (y0 + y1) // 2), 1),
                                ("the play control", c.centre(c.hit(d, "play")), 0)):
        c.keys("dmove:%d,%d" % at)
        time.sleep(1.0)
        grab(c, path)
        img = np.asarray(Image.open(path).convert("RGB"))
        hits = [(name, p) for name, _f, rgba in frames for p in find_sprite(img, rgba)]
        on = [h for h in hits if x0 <= h[1][0] < x1 and y0 <= h[1][1] < y1]
        assert len(hits) == 1 and len(on) == on_stage, \
            f"(t2b) the pointer over {where} at {at}: the frame holds {hits}, {len(on)} on the stage"
        print(f"wiki try: (t2b) the pointer over {where}: one cursor, {hits[0][0]} at {hits[0][1]}, "
              f"{'on' if on_stage else 'off'} the stage")
    path.unlink(missing_ok=True)


def try_it(c, shot=None):
    """(t1)..(t5): Try it yourself driven by device input on the stage and its sidebar, its
    simulation against the host fed what the game logged."""
    held_at(c, HELD_AT)
    d = c.open_wiki(expect_pause=True)
    d = wait_dump(c, lambda d: d["drawn_open"], "(t1) the page was not drawn")
    ring = c.ring()
    for entry, demo, grab_at in TRY_DEMOS:
        node = tree_node(entry)
        if d["entry"] != entry:
            press(c, d, f"entry:{node}")
            d = wait_dump(c, lambda d: d["entry"] == entry and page_drawn(d) and "demo:1" in keys_of(d, "demo:"), f"(t1) entry:{node} did not select {entry}")
        if d["demo"] != demo:
            k = [x["id"] for x in json.loads((TREE / f"art/wiki/entries/{entry}.json").read_text())["demos"]].index(demo)
            press(c, d, f"demo:{k}")
            d = wait_dump(c, lambda d: d["demo"] == demo, f"(t1) demo:{k} did not select {entry}/{demo}")
        press(c, d, "try")
        d = wait_dump(c, lambda d: d["try"] and d["sim"] and d["side_h"] > 0, "(t1) Try it yourself did not take the stage")
        v = try_view(c, d, "(t1)")
        sv = v["side"]
        types = view_side(d, sv, "(t1)")["types"]
        assert sv["page"] == 1 and sv["type"] in types and sv["screen"] == types[sv["type"]]["pages"][0], \
            f"(t1) {entry}/{demo}: Try it's sidebar is not its builder's first page: {sv}"
        print(f"wiki try: (t1) {entry}/{demo}: Try it took the stage, its sidebar the {d['layout_src']} layout's "
              f"{sv['screen']} ({sv['type']} page 1 of {len(types[sv['type']]['pages'])}), "
              f"{d['side_h']} rows")

        shot_n = shot and Path(shot).with_name(f"{Path(shot).stem}-{entry}-{demo}{Path(shot).suffix}")
        if shot:
            # the control for the hidden cursor: the pointer over a page control, off the stage
            c.keys("dmove:%d,%d" % c.centre(c.hit(d, "play")))
            time.sleep(1.0)
            grab(c, Path(shot).with_name(f"{Path(shot).stem}-{entry}-{demo}-page{Path(shot).suffix}"))
        st, arms = replay_try(c, d, entry, demo, grab_at, shot_n)
        press(c, wait_dump(c, lambda d: d["playing"], "(t2) Try it is not playing"), "play")
        d = wait_dump(c, lambda d: not d["playing"], "(t2) play did not pause Try it")
        got = [[k, a] for _, k, a, *_ in d["try_log"] if k != "move"]
        assert got == st.want, f"(t2) {entry}/{demo}: the game gave its simulation {got}, the demo and the sidebar {st.want}"
        moves = [(x, z) for _, k, x, z in (e for e in d["try_log"] if e[1] == "move")]
        far = [m for m in moves if min(math.hypot(m[0] - p[0], m[1] - p[1]) for p in st.points) > 0.75 / st.s]
        assert not far, f"(t2) {len(far)} of {len(moves)} moves landed more than a pixel off the points given: {far[:4]}"
        try_view(c, d, f"(t2) {entry}/{demo}")
        print(f"wiki try: (t2) {entry}/{demo} replayed through the stage: {len(d['try_log'])} inputs "
              f"({len(moves)} moves, every one within a pixel of its point), "
              + ", ".join(f"{T} armed on page {p} after {k} x {role.upper()}" for T, k, role, p in arms)
              + f"; tick {d['tick']}, hash {d['hash']} equal to the host's")
        press(c, d, "play")
        d = wait_dump(c, lambda d: d["playing"], "(t2) play did not start Try it again")

    d = side_controls(c, d)
    one_cursor(c, d)

    # (t3) a button and a key held when Try it is left: both let go in the simulation, and their late
    # releases are taken -- nothing reaches the engine
    x0, y0, x1, y1 = c.hit(d, "stage")
    cx, cy = (x0 + x1) // 2, (y0 + y1) // 2
    c.keys("down:shift", f"ddown:{cx},{cy}")
    d = wait_dump(c, lambda d: d["try_down"] == ["shift", "lmb"], "(t3) the held Shift and left button are not in Try it's set")
    press(c, d, "try")
    d = wait_dump(c, lambda d: not d["try"], "(t3) Back to demo did not return the demo")
    assert d["try_down"] == [], f"(t3) leaving Try it left {d['try_down']} held"
    c.keys("up:shift", f"dup:{cx},{cy}")
    d = c.dump()
    assert not d["owed_keys"] and not d["owed_buttons"], f"(t3) owed after the late releases: {d['owed_keys']} {d['owed_buttons']}"
    print("wiki try: (t3) Back to demo let Shift and the left button go; their late releases were taken")

    # (t4) held when the window closes (Esc): released, and nothing owed once let go
    press(c, d, "try")
    d = wait_dump(c, lambda d: d["try"] and d["sim"], "(t4) Try it did not take the stage again")
    c.keys("down:ctrl", f"ddown:{cx},{cy}")
    d = wait_dump(c, lambda d: d["try_down"] == ["ctrl", "lmb"], "(t4) the held Ctrl and left button are not in Try it's set")
    c.keys("esc")
    d = wait_dump(c, lambda d: not d["open"], "(t4) Esc did not close the window")
    assert d["try_down"] == [] and not d["sim"], f"(t4) the close left {d['try_down']} held, sim {d['sim']}"
    c.keys("up:ctrl", f"dup:{cx},{cy}")
    d = c.dump()
    assert not d["owed_keys"] and not d["owed_buttons"], f"(t4) owed after the late releases: {d['owed_keys']} {d['owed_buttons']}"
    assert c.ring() == ring, f"(t4) a key reached the engine's ring: {ring} -> {c.ring()}"
    print("wiki try: (t4) the close let Ctrl and the left button go; nothing reached the engine's key ring")

    # (t5) reopened in Try it, afresh
    d = c.open_wiki(expect_pause=True)
    d = wait_dump(c, lambda d: d["drawn_open"] and d["sim"], "(t5) the reopened page was not drawn")
    assert d["try"] and d["try_log"] == [] and d["try_down"] == [], f"(t5) reopened: try {d['try']}, log {len(d['try_log'])}"
    press(c, d, "try")
    d = wait_dump(c, lambda d: not d["try"], "(t5) Back to demo")
    c.keys("esc")
    wait_dump(c, lambda d: not d["open"], "(t5) Esc did not close the window")
    print("wiki try: (t5) the window reopens in Try it, afresh; Back to demo and Esc close it")


STAGE3D_SHOTS = (("quickbuild", 1), ("quickbuild", 11), ("buildshapes", 1))
STAGE3D_TICKS = (30, 180, 330)
# (entry, demo, ticks): the wiki's simulation puts a nanoframe in Quick Build 3 at
# 267..287, the reclaim in Quick Build 8 at 171..180 and the upgrade's nanoframe after it, the gesture's
# ghosts in Build Lines 2 and 4 from tick 0, Quick Build 9's ARMCK walking toward +x at 164..233, and Reclaim 3's
# field of wrecks (3D features through the unit pass) all nine standing at 300 and two of them reclaimed by 500
UNITS_SHOTS = (("quickbuild", 3, (180, 277)), ("quickbuild", 8, (120, 175, 300)),
               ("buildshapes", 2, (100, 350)), ("buildshapes", 4, (100, 350)), ("quickbuild", 9, (170,)),
               ("reclaim", 3, (300, 500)))
FACING = ("quickbuild", 9, 170)
NOUNIT = ("quickbuild", 3, 180)
# the stage's frame count (tagpu_wikiworld.c, THE COUNT): COUNT_FRAMES drawn frames from the first at rest
COUNT_FRAMES = 60
COUNTED = (r"wiki3d: count (\d+): (\d+) of (\d+) frame\(s\) drew the image, frames \d+\.\.\d+; the work: (\d+) ground\(s\), "
           r"(\d+) type record set\(s\), (\d+) bake\(s\), (\d+) drop\(s\), (\d+) frame\(s\) with a record the bake refused; "
           r"[\d.]+ model record\(s\) a frame; render thread: the producer ([\d.]+) ms and the passes ([\d.]+) ms a frame "
           r"on average, the passes at most ([\d.]+) ms")


def wait_line(c, start, rx, what, seconds=30):
    """The first log line from index `start` on that matches `rx`, `start` being a mark (c.mark()) taken before the
    action whose answer the line is. The first, not the newest: which lines follow a mark is the game's to say, so
    the answer cannot depend on when a look lands, and the look's interval decides only how soon it is seen. Each
    line is searched once."""
    rx, end, k = re.compile(rx), time.monotonic() + seconds, start
    while True:
        c.mark()
        for ln in c.log[k:]:
            if rx.search(ln):
                return ln
        k = max(k, len(c.log))
        assert time.monotonic() < end, f"{what}: no line matching `{rx.pattern}` in {seconds} s"
        time.sleep(LOOK_S)


def drawn_window(c, what, want_all):
    """The stage's next COUNT_FRAMES drawn frames from the first at rest, counted by the DLL on the
    trigger tagpu_wiki3d.count: (drew, of, producer ms, passes ms, max ms). Each frame drew the image
    (want_all), or none did (False), or either (None: the caller judges); and the stage did no work over them -- no ground or type records built,
    nothing baked or dropped, no record the bake refused: the stage's cost judged by its work, its
    milliseconds only said. A stage that works on every frame never comes to rest, and the count is
    never answered."""
    start = c.mark()
    trigger(c.gamedir / "tagpu_wiki3d.count", f"{COUNT_FRAMES}\n")
    asked = wait_line(c, start, r"wiki3d: count (\d+ asked|: )|wiki3d: count: ", f"{what}: the count", 60)
    assert " asked: " in asked, f"{what}: {asked}"
    n = re.search(r"count (\d+) asked", asked).group(1)
    m = re.search(COUNTED, wait_line(c, start, rf"wiki3d: count {n}: ", f"{what}: the stage never came to rest", 180))
    assert m and m.group(1) == n, f"{what}: the count's line does not read as one"
    drew, of = int(m.group(2)), int(m.group(3))
    work = dict(zip(("ground(s) built", "type record set(s) built", "bake(s)", "drop(s)", "frame(s) refused"),
                    (int(m.group(k)) for k in range(4, 9))))
    assert want_all is None or ((drew == of) if want_all else (drew == 0)), f"{what}: {drew} of {of} frame(s) drew the image"
    assert not any(work.values()), f"{what}: the stage worked over {of} frames at rest: " + \
        ", ".join(f"{v} {k}" for k, v in work.items() if v)
    return drew, of, float(m.group(9)), float(m.group(10)), float(m.group(11))


def shoot(c, shots, res, entry, demo, tick, ss, name=None, window=True):
    """One capture of the wiki's target through tagpu_wiki.shot, copied into `shots` (as
    `<entry>-d<demo>-t<tick>-ss<ss>.game.ppm` unless `name`), with the presented frame grabbed beside
    it; the capture's `armed` line. `ss` None takes the capture at the Supersampling setting's ss."""
    ppm = c.gamedir / "tagpu_wiki3d_shot.ppm"
    start = c.mark()
    ppm.unlink(missing_ok=True)
    trigger(c.gamedir / "tagpu_wiki.shot", f"{entry} {demo} {tick}\n")
    asked = wait_line(c, start, r"wiki: shot \d+ asked|wiki: tagpu_wiki\.shot: ", f"{entry} {demo} {tick}")
    assert " asked: " in asked, asked
    n = re.search(r"wiki: shot (\d+) asked", asked).group(1)
    armed = wait_line(c, start, rf"wiki3d: shot {n}: ", f"shot {n} was never armed")
    m = re.search(r"the (\d+)x(\d+) target at ss (\d+)", armed)
    assert m and (ss is None or int(m.group(3)) == ss), armed
    ss = int(m.group(3))
    wait_line(c, start, r"shot: wrote tagpu_wiki3d_shot\.ppm", f"shot {n} was never written")
    out = shots / (name or f"{entry}-d{demo}-t{tick}-ss{ss}.game.ppm")
    shutil.copyfile(ppm, out)
    if window:
        time.sleep(0.5)
        grab(c, shots / f"{res}-{out.name.split('.')[0]}.window.png")
    return out, armed


class Stage3dCheck:
    """tools/wiki/stage3dcheck.py over DIR, started once the captures are written and judged at `end`: its
    mockup renders on the GPU while the game goes on to its next steps, which write no `*.game.ppm`
    there. A mode that fails before `end` ends it too."""
    def __init__(self, shots):
        self.p = subprocess.Popen([sys.executable, str(TREE / "tools/wiki/stage3dcheck.py"), str(shots), "--out",
                                   str(shots / "check")], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)

    def end(self):
        """(exit code, its stdout, the tail of its stderr)"""
        out, err = self.p.communicate(timeout=3600)
        return self.p.returncode, out.rstrip(), err.strip()[-600:]

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        if self.p.poll() is None:
            self.p.kill()
            self.p.wait()


def stage3d(c, shots, res):
    """(s1)..(s5): the stage's ground in 3D, against the mockup."""
    assert shots, "stage3d needs --shots DIR"
    shots.mkdir(parents=True, exist_ok=True)
    held_at(c, HELD_AT)
    gamedir = c.gamedir
    ss_off, lever = gamedir / "tagpu_ss.off", gamedir / "tagpu_wiki3d.on"
    had_ss = ss_off.exists()
    lever.unlink(missing_ok=True)
    start = c.mark()
    c.open_wiki(expect_pause=True)
    to_entry(c, "quickbuild", "(s1)")
    line = wait_line(c, start, r"wiki3d: loaded in", "(s1) the 3D asset load", 120)
    print(f"wiki stage3d: (s1) {line.split('wiki3d: ', 1)[1]}")
    line = wait_line(c, start, r"wiki3d: stage \S+: the ground", "(s1) the first stage's ground", 30)
    assert "the ground in 3D" in line, f"(s1) {line}"
    print(f"wiki stage3d: (s1) {line.split('wiki3d: ', 1)[1]}")
    try:
        for ss in (2, 1):
            if ss == 1:
                ss_off.write_text("")
            else:
                ss_off.unlink(missing_ok=True)
            time.sleep(1.5)
            for entry, demo in STAGE3D_SHOTS:
                for tick in STAGE3D_TICKS:
                    out, armed = shoot(c, shots, res, entry, demo, tick, ss, window=ss == 2)
                    print(f"wiki stage3d: (s2) {out.name}: {armed.split('wiki3d: ', 1)[1]}")
    finally:
        if had_ss:
            ss_off.write_text("")
        else:
            ss_off.unlink(missing_ok=True)
    with Stage3dCheck(shots) as check:
        stage3d_levers(c, shots, res, gamedir, lever)
        code, out, err = check.end()
    print(out)
    assert code == 0, f"(s3) stage3dcheck exited {code}: {err}"


def stage3d_levers(c, shots, res, gamedir, lever):
    """(s4), (s5): the levers, then the stage at rest; Esc"""
    # the levers on quickbuild, whose stage has features (buildshapes' has none, so `nofeat` would
    # withhold nothing the image expects there)
    start = c.mark()
    trigger(gamedir / "tagpu_wiki.shot", "quickbuild 1 30\n")
    wait_line(c, start, r"wiki3d: shot \d+: quickbuild", "(s4) quickbuild was not drawn before the levers")
    try:
        for tok in ("nomap", "nofeat"):
            start = c.mark()
            trigger(lever, tok)
            wait_line(c, start, rf"wiki3d: tagpu_wiki3d\.on: {tok}", f"(s4) the lever {tok} was not read")
            got = drawn_window(c, f"(s4) under {tok}", want_all=False)
            grab(c, shots / f"{res}-lever-{tok}.window.png")
            print(f"wiki stage3d: (s4) {tok}: {got[0]} of {got[1]} frames drew the image - the whitebox whole")
    finally:
        gone = c.mark()
        lever.unlink(missing_ok=True)
    wait_line(c, gone, r"wiki3d: tagpu_wiki3d\.on: the 3D stage on", "(s4) the lever's end was not read")
    got = drawn_window(c, "(s4) the lever gone", want_all=True)
    print(f"wiki stage3d: (s4) the lever gone: {got[0]} of {got[1]} frames drew the image")
    print(f"wiki stage3d: (s5) at rest: nothing built, baked or dropped; render thread: the producer {got[2]:.3f} ms "
          f"and the passes {got[3]:.3f} ms a frame on average, the passes at most {got[4]:.3f} ms ({res})")
    c.keys("esc")
    wait_dump(c, lambda d: not d["open"], "(s5) Esc did not close the window")


# (entry, demo, tick, frame): the mockup's sim puts quickbuild's demo 1 in build placement from tick 20 (the
# game's cursornormal, one frame), and demo 3's ARMCK selected from tick 0 (cursormove, 8 frames of 8 ticks
# looping: frame 4, the largest, at tick 160, frame 6 -- frame 2 again -- at 180). No demo has nothing selected, the arrow, which
# shows cursornormal too.
CURSOR_SHOTS = (("quickbuild", 1, 100, "build frame 0"), ("quickbuild", 3, 160, "move frame 4"),
                ("quickbuild", 3, 180, "move frame 2/6"))


def sprite_frames():
    """The game's cursor frames as tools/wiki/gfx.py decoded them: [(name, frame, rgba array h x w x 4)]."""
    import numpy as np
    gfx = TREE / "tools/wiki/mockup/gfx"
    j = json.loads((gfx / "cursors.json").read_text())
    sheet = np.frombuffer((gfx / "cursors.rgba").read_bytes(), np.uint8).reshape(j["sheet"][1], j["sheet"][0], 4)
    import numpy as np
    out = []
    for shape in ("build", "move"):
        s = j["seq"][shape]
        mine = []
        for k in range(s["n"]):
            f = j["frames"][s["first"] + k]
            px = sheet[:f["h"], f["sx"]:f["sx"] + f["w"]]
            # cursormove's frames 5..7 repeat 3..1 texel for texel: one name for each picture
            same = next((m for m in mine if m[2].shape == px.shape and np.array_equal(m[2], px)), None)
            if same:
                same[0].append(k)
            else:
                mine.append(([k], f, px))
        out += [(f"{shape} frame {'/'.join(map(str, ks))}", f, px) for ks, f, px in mine]
    return out


def find_sprite(img, rgba, tol=3):
    """Every top-left where the frame's opaque texels all appear in `img` (RGB) within `tol` a channel."""
    import numpy as np
    ys, xs = np.nonzero(rgba[..., 3])
    col = rgba[ys, xs, :3].astype(int)
    a = img.astype(int)
    H, W = a.shape[:2]
    h, w = rgba.shape[:2]
    first = np.all(np.abs(a - col[0]) <= tol, axis=2)
    hits = []
    for y, x in zip(*np.nonzero(first)):
        y0, x0 = y - ys[0], x - xs[0]
        if y0 < 0 or x0 < 0 or y0 + h > H or x0 + w > W:
            continue
        if np.all(np.abs(a[y0 + ys, x0 + xs] - col) <= tol):
            hits.append((int(x0), int(y0)))
    return hits


def cursor(c, shots, res):
    """(c1)..(c3): the stage's cursor is the game's own sprite, against the mockup and the real cursor."""
    import numpy as np
    from PIL import Image
    assert shots, "cursor needs --shots DIR"
    shots.mkdir(parents=True, exist_ok=True)
    frames = sprite_frames()
    held_at(c, HELD_AT)
    start = c.mark()
    d = c.open_wiki(expect_pause=True)
    wait_line(c, start, r"wiki3d: loaded in", "(c1) the 3D asset load", 120)
    for entry, demo, tick, shape in CURSOR_SHOTS:
        start = c.mark()
        trigger(c.gamedir / "tagpu_wiki.shot", f"{entry} {demo} {tick}\n")
        wait_line(c, start, r"wiki: shot \d+ asked", f"(c1) {entry} {demo} {tick}")
        time.sleep(1.0)
        base = shots / f"{res}-cursor-{entry}-d{demo}-t{tick}"
        grab(c, base.with_suffix(".game.png"))
        mockup_shot({"res": [int(v) for v in res.split("x")], "entry": entry, "demo_n": demo - 1, "tick": tick},
                    base.with_suffix(".mockup.png"))
        # (c1) the frame the engine's animation shows at that tick, found pixel for pixel in both, at one place
        got = {}
        for side in ("game", "mockup"):
            img = np.asarray(Image.open(base.with_suffix(f".{side}.png")).convert("RGB"))
            got[side] = [(name, at) for name, f, rgba in frames for at in find_sprite(img, rgba)]
        both = [g for g in got["game"] if g in got["mockup"]]
        assert len(both) == 1 and both[0][0] == shape, \
            f"(c1) {entry} {demo} {tick}: not the {shape} once - game {got['game']}, mockup {got['mockup']}"
        print(f"wiki cursor: (c1) {entry} {demo} t{tick}: {shape} at {both[0][1]} in the game and the mockup, "
              f"pixel for pixel")
        name, at = both[0]
        f = next(f for n, f, _r in frames if n == name)
        crop = (at[0] - 8, at[1] - 8, at[0] + f["w"] + 8, at[1] + f["h"] + 8)
        pair = Image.new("RGB", (2 * (crop[2] - crop[0]) + 4, crop[3] - crop[1]), (255, 0, 255))
        pair.paste(Image.open(base.with_suffix(".game.png")).convert("RGB").crop(crop), (0, 0))
        pair.paste(Image.open(base.with_suffix(".mockup.png")).convert("RGB").crop(crop), (crop[2] - crop[0] + 4, 0))
        pair.resize((pair.width * 8, pair.height * 8), Image.NEAREST).save(base.with_suffix(".pair.png"))

    # (c2) the player's own cursor in the picture beside the stage's, both at the game's scale: the
    # pointer moved into the window, the frame grabbed once, each found against the same sprites
    vx, vy, vw, vh = d["viewport"]
    c.keys(f"dmove:{vx + vw // 2},{vy + vh // 2}")
    time.sleep(1.0)
    base = shots / f"{res}-cursor-real"
    grab(c, base.with_suffix(".game.png"))
    img = np.asarray(Image.open(base.with_suffix(".game.png")).convert("RGB"))
    hits = [(name, at, f) for name, f, rgba in frames for at in find_sprite(img, rgba)]
    print(f"wiki cursor: (c2) the frame holds {len(hits)} of the game's cursor frames: "
          + ", ".join(f"{n} at {a}" for n, a, _f in hits))
    assert len(hits) >= 2, f"(c2) the player's cursor and the stage's were not both found: {hits}"
    tiles = []
    for name, at, f in hits[:4]:
        tiles.append(Image.fromarray(img).crop((at[0] - 4, at[1] - 4, at[0] + f["w"] + 4, at[1] + f["h"] + 4)))
    side = Image.new("RGB", (sum(t.width + 4 for t in tiles), max(t.height for t in tiles)), (255, 0, 255))
    x = 0
    for t in tiles:
        side.paste(t, (x, 0))
        x += t.width + 4
    side.resize((side.width * 8, side.height * 8), Image.NEAREST).save(base.with_suffix(".pair.png"))
    c.keys("esc")
    wait_dump(c, lambda d: not d["open"], "(c3) Esc did not close the window")


def sim_facing(entry, demo, tick, kind):
    """The facing and the step of the first `kind` moving at `tick` in the mockup's simulation."""
    js = ("const S = require(process.argv[1]); const fs = require('fs');"
          "const e = JSON.parse(fs.readFileSync(process.argv[2], 'utf8')); const sim = S.play(e, e.demos[+process.argv[3] - 1]);"
          "let prev = null; while (sim.tick < +process.argv[4] && !sim.done) { prev = sim.view(); sim.step(); }"
          "const v = sim.view(); const out = v.units.filter(u => u.type === process.argv[5]).map(u => {"
          " const p = prev && prev.units.find(q => q.id === u.id); return { hx: u.hx, hz: u.hz, dx: p ? u.x - p.x : 0, dz: p ? u.z - p.z : 0 }; });"
          "console.log(JSON.stringify(out));")
    r = subprocess.run(["node", "-e", js, str(TREE / "tools/wiki/mockup/simhost.js"), str(TREE / f"art/wiki/entries/{entry}.json"),
                        str(demo), str(tick), kind], capture_output=True, text=True, timeout=120)
    assert r.returncode == 0, r.stderr
    got = [u for u in json.loads(r.stdout) if u["dx"] or u["dz"]]
    assert got, f"no {kind} moves at {entry} demo {demo} tick {tick}"
    return got[0]


def units(c, shots, res):
    """(u1)..(u7): the stage's units in 3D, against the mockup, and a reclaim in the game."""
    assert shots, "units needs --shots DIR"
    shots.mkdir(parents=True, exist_ok=True)
    held_at(c, HELD_AT)
    gamedir = c.gamedir
    ss_off, lever = gamedir / "tagpu_ss.off", gamedir / "tagpu_wiki3d.on"
    assert not ss_off.exists(), "units runs at the Supersampling setting's ss 2: remove tagpu_ss.off"
    lever.unlink(missing_ok=True)
    start = c.mark()
    c.open_wiki(expect_pause=True)
    to_entry(c, "quickbuild", "(u1)")
    line = wait_line(c, start, r"wiki3d: loaded in", "(u1) the 3D asset load", 120)
    print(f"wiki units: (u1) {line.split('wiki3d: ', 1)[1]}")
    line = wait_line(c, start, r"wiki3d: \S+: the types in 3D:", "(u1) the first stage's types", 30)
    assert line.endswith("the boxes: none"), f"(u1) {line}"
    print(f"wiki units: (u1) {line.split('wiki3d: ', 1)[1]}")

    for entry, demo, ticks in UNITS_SHOTS:
        for tick in ticks:
            out, armed = shoot(c, shots, res, entry, demo, tick, 2)
            print(f"wiki units: (u2) {out.name}: {armed.split('wiki3d: ', 1)[1]}")
    with Stage3dCheck(shots) as check:
        units_rest(c, shots, res, gamedir, lever)
        code, out, err = check.end()
    print(out)
    # (u3)'s verdict is given after (u4)..(u7), so one run reports every step
    assert code == 0, f"(u3) stage3dcheck exited {code}: {err}"


def units_rest(c, shots, res, gamedir, lever):
    """(u4)..(u7), while (u3)'s check runs"""
    f = sim_facing(*FACING, "ARMCK")
    assert f["hx"] > 0.9 and f["dx"] > 0, f"(u4) the ARMCK at {FACING} is not walking toward +x: {f}"
    print(f"wiki units: (u4) {FACING[0]} demo {FACING[1]} tick {FACING[2]}: the ARMCK walks ({f['dx']:.3f}, {f['dz']:.3f}) "
          f"a tick facing ({f['hx']:.3f}, {f['hz']:.3f}); its capture is {FACING[0]}-d{FACING[1]}-t{FACING[2]}, "
          f"against the mockup's in (u3)")

    try:
        start = c.mark()
        trigger(lever, "nounit=ARMCK")
        wait_line(c, start, r"wiki3d: tagpu_wiki3d\.on: nounit=ARMCK", "(u5) the lever was not read")
        entry, demo, tick = NOUNIT
        out, _ = shoot(c, shots, res, entry, demo, tick, 2, name=f"lever-nounit-{entry}-d{demo}-t{tick}.ppm")
        line = wait_line(c, start, rf"wiki3d: {entry}: the types in 3D:", "(u5) no types line under the lever")
        assert line.endswith("the boxes: ARMCK"), f"(u5) {line}"
        got = drawn_window(c, "(u5) under nounit=ARMCK", want_all=True)
        from PIL import Image
        import numpy as np
        a = np.asarray(Image.open(out)); b = np.asarray(Image.open(shots / f"{entry}-d{demo}-t{tick}-ss2.game.ppm"))
        ndiff = int((a != b).any(axis=2).sum())
        assert ndiff > 0, "(u5) the capture under nounit=ARMCK equals the one without it"
        print(f"wiki units: (u5) nounit=ARMCK: {line.split('wiki3d: ', 1)[1]}; {got[0]} of {got[1]} frames drew the "
              f"image; {ndiff} px of the capture differ from (u2)'s")
    finally:
        gone = c.mark()
        lever.unlink(missing_ok=True)
    wait_line(c, gone, r"wiki3d: tagpu_wiki3d\.on: the 3D stage on", "(u6) the lever's end was not read")
    got = drawn_window(c, "(u6) the lever gone", want_all=True)
    print(f"wiki units: (u6) at rest over {got[1]} frames: nothing built, baked or dropped; render thread: the producer "
          f"{got[2]:.3f} ms and the passes {got[3]:.3f} ms a frame on average, the passes at most {got[4]:.3f} ms ({res})")
    c.keys("esc")
    wait_dump(c, lambda d: not d["open"], "(u6) Esc did not close the window")
    reclaim(c, shots, res)


def unit_state(c, kind):
    """A unit's build fraction remaining (+0x104, float) and HP (+0x108, word), read at one instant."""
    b = c.bytes(f"0x{c.address(kind) + 0x104:x}:x6")
    frac, hp = struct.unpack("<fH", b)
    return frac, hp


# (u7)'s bound on the game's own clock, past which the reads stop: past the 7134 ticks 240 s of 1x ran
# (MEASURED 2026-10-30, place-basic.json); a game whose clock stands RECLAIM_STALL_S fails as hung
RECLAIM_TICKS = 12000
RECLAIM_STALL_S = 60


def reclaim(c, shots, res):
    """(u7): the engine's own reclaim, read as it runs, at the game's top speed (TA's `+`, ten
    steps: twice the normal tick) and bounded on GameTime."""
    ck, solar = c.units["ARMCK"], c.units["ARMSOLAR"]
    frac, hp = unit_state(c, "ARMSOLAR")
    assert frac == 0.0 and hp > 0, f"(u7) the solar is not a finished unit before the reclaim: {frac}, {hp}"
    sx, sz = 1600, 5800
    c.settle_eye(sx - 500, sz - 400)
    c.keys(*["plus"] * 10)
    try:
        tacli("order", c.name, "reclaim", "unit", solar, "--unit", ck, "--expect", "ARMCK", "--expect-target",
              "ARMSOLAR", timeout=60)
        rows, grabbed, hp0 = [], False, hp
        t0 = c.gametime()
        last, moved = t0, time.monotonic()
        while True:
            try:
                frac, hp = unit_state(c, "ARMSOLAR")
                alive = c.values(f"0x{c.address('ARMSOLAR') + 0x110:x}")[0] != 0
            except AssertionError:
                break
            now = c.gametime()
            rows.append((now, frac, hp))
            if not grabbed and 0 < hp < hp0 * 0.6:
                grab(c, shots / f"{res}-reclaim-live.window.png")
                grabbed = True
            # gone: HP at 0, or the word past where a finished unit's full HP started -- under a reclaim it only
            # falls, so a larger one has passed below zero (MEASURED 2026-10-30: 326 read 65534 at the end)
            if hp == 0 or hp > hp0 or not alive or (len(rows) > 3 and rows[-1][2] == rows[-4][2] == 0) \
                    or now - t0 > RECLAIM_TICKS:
                break
            if now != last:
                last, moved = now, time.monotonic()
            assert time.monotonic() - moved < RECLAIM_STALL_S, f"(u7) GameTime stood at {now} for {RECLAIM_STALL_S} s"
            time.sleep(0.5)
    finally:
        c.keys(*["minus"] * 10)
    fell = [r for r in rows if r[2] < hp0]
    assert fell, f"(u7) the solar's HP never fell under the reclaim over GameTime {t0}..{rows[-1][0] if rows else t0}: {rows[:5]}"
    nano = [r for r in rows if r[1] != 0.0]
    print(f"wiki units: (u7) the ARMCK reclaimed the ARMSOLAR: HP {hp0} -> {rows[-1][2]} over GameTime "
          f"{rows[0][0]}..{rows[-1][0]} ({len(rows)} reads); the build fraction remaining (+0x104) read "
          f"{'0.0 at every read' if not nano else f'non-zero at {len(nano)} reads, e.g. {nano[0]}'}")
    assert not nano, "(u7) the engine staged the reclaimed unit as a nanoframe"



# ---- watch: a frame:game entry on the page, Watching (research/notes/ingame-wiki-replay-plan.md; the presentation
# spec's 6.5) ----

WATCH = "watching"
WATCH_DEMOS = ("play", "speed", "rewfwd", "track", "markers", "bookmarks", "leave")
WATCH_PAGE = ("play", "replay", "x1", "x2", "try", "about")
# (v3) each demo held at a tick it shows its point at, no seek pending there (a capture then shows no world): play
# paused, speed at 2x, fwd's seek done, the track let go, Bram's commander gone, the bookmark's toast, the question
WATCH_SHOTS = (("play", 150), ("speed", 120), ("rewfwd", 100), ("track", 180), ("markers", 130), ("bookmarks", 90),
               ("leave", 201))     # leave at 201: Leave's question up, No held (replay.js: held 199..204)
WATCH_PAIRED = ("play", "track", "bookmarks", "leave")    # (v3) beside the mockup at the same state
HIT_PAGE, HIT_HUD, HIT_DIALOG = 0, 1, 2        # TAGPU_CMD_WIKIHIT.src (tagpu_wikiframe.h WIKIHIT_*)
S_LEFT = "In the game, this goes back to the Replays browser."    # tagpu_wikiframe.h WIKIFRAME_LEFT
FRAME_KEYS = ("playhead", "nmark", "toast", "question", "held", "cur")   # (v2) the record's fields compared


def hit_of(d, key, src):
    """The drawn frame's control `key` of source `src` (HIT_*): the same key can be the page's and the stage HUD's"""
    got = [h["rect"] for h in d["hits"] if h["key"] == key and h.get("src", HIT_PAGE) == src]
    assert got, f"the last frame drawn has no '{key}' control of source {src}: " \
                f"{[(h['key'], h.get('src')) for h in d['hits']]}"
    return got[0]


def frame_rects(d):
    """A drawn game frame's parts in client pixels [x0, y0, x1, y1), from the dump's frame_fit (the render thread's
    fit of the same canvas): the whole frame, its column, its top bar and its bottom bar (stage.js frame mode: the
    column left of the map's origin, the bars from it to the frame's right edge), each edge snapped as the stage
    snaps it."""
    f = d["frame_fit"]
    cx, cy, s, ox, oz, Wg, Hg = *f["canvas"], f["s"], f["ox"], f["oz"], f["Wg"], f["Hg"]
    snap = lambda v: math.floor(v + 0.5 + 1 / 64)
    X = lambda wx: cx + snap(ox + wx * s)
    Z = lambda wz: cy + snap(oz + wz * s)
    return {"frame": [X(-128), Z(-32), X(Wg - 128), Z(Hg - 32)], "column": [X(-128), Z(-32), X(0), Z(Hg - 32)],
            "top": [X(0), Z(-32), X(Wg - 128), Z(0)], "bottom": [X(0), Z(Hg - 64), X(Wg - 128), Z(Hg - 32)],
            "world": [X(0), Z(0), X(Wg - 128), Z(Hg - 64)]}


def watch_open(c):
    """The wiki opened on Watching, drawn as a game frame: picked from the tree, or already the selection, which a
    reopened window keeps"""
    d = c.open_wiki(expect_pause=True)
    d = wait_dump(c, lambda d: d["drawn_open"], "(v1) the page was not drawn")
    if d["entry"] != WATCH:
        c.keys("dclick:%d,%d" % c.centre(c.hit(d, f"entry:{tree_node(WATCH)}")))
    return wait_dump(c, lambda d: d["entry"] == WATCH and page_drawn(d) and d.get("drawn_frame")
                     and any(h.get("src") == HIT_HUD for h in d["hits"]),
                     f"(v1) entry:{tree_node(WATCH)} did not draw Watching's game frame with its stage HUD", seconds=60)


def watch_v1(c, d):
    """(v1) the theatre's controls, the tree beside the stage, the stage HUD's inside the stage, and About's over
    everything"""
    keys = {(h["key"], h.get("src", HIT_PAGE)) for h in d["hits"]}
    want = [k for k in WATCH_PAGE + tuple(f"demo:{i}" for i in range(len(WATCH_DEMOS))) if (k, HIT_PAGE) not in keys]
    assert not want, f"(v1) the theatre has no {want}: {sorted(keys)}"
    st = hit_of(d, "stage", HIT_PAGE)
    tree = hit_of(d, "scroll:tree", HIT_PAGE)
    assert tree[2] <= st[0], f"(v1) the tree {tree} is not left of the stage {st}"
    hud = [h for h in d["hits"] if h.get("src") == HIT_HUD]
    out = [h["key"] for h in hud if not (st[0] <= h["rect"][0] and h["rect"][2] <= st[2] and st[1] <= h["rect"][1]
                                         and h["rect"][3] <= st[3])]
    assert not out, f"(v1) stage HUD controls outside the stage {st}: {out}"
    assert {"play", "track", "leave"} <= {h["key"] for h in hud}, f"(v1) the stage HUD lacks play, track or leave: " \
                                                                 f"{sorted(h['key'] for h in hud)}"
    press(c, d, "about")
    d = wait_dump(c, lambda d: d["about"] and d["hits"] and d["hits"][0]["key"] == "scroll:text",
                  "(v1) About did not put its text first in the hit map")
    press(c, d, "about")
    d = wait_dump(c, lambda d: not d["about"], "(v1) About did not close")
    print(f"wiki watch: (v1) the theatre: {len(WATCH_PAGE) + len(WATCH_DEMOS)} page controls, {len(hud)} stage HUD "
          f"controls inside the stage, the tree beside it; About's text topmost")
    return d


def simparity_frames(d, asks, entry=WATCH):
    """(v2) replay.js's hash and frame record at each (demo, tick) of `asks` of `entry` in the dump's context: its layout,
    side, interface type, the pack of a mod's layout and the units' scripts (simparity.mjs --hash --frame)"""
    # one file a process: the gate runs several lanes at once, each writing and removing its own
    lay = TREE / f".wiki-watch-layout.{os.getpid()}.json"
    lay.write_text(json.dumps(d["layout"]))
    try:
        args = ["--layout", str(lay) if d["layout"] is not None else "null", "--side", str(d["ctx"]["side"]),
                "--iface", str(d["ctx"]["iface"])]
        if d["layout_src"] == "mod":
            args += ["--pack", str(pack_for_layout(lay))]
        if d["ctx"]["cob"]:
            args.append("--scripts")
        lines = simparity_hash([*args, "--frame", ",".join(f"{entry}/{k}@{t}" for k, t in asks)])
    finally:
        lay.unlink(missing_ok=True)
    out = {}
    for ln in lines:
        # a demo replay.js refused to play gives no record at all: named, never a demo quietly missing
        assert not ln.startswith(f"{entry}/") or " refused " not in ln, f"(v2) simparity --hash --frame: {ln}"
        m = re.match(r"frame (\S+?)/(\S+?)@(\d+) ([0-9a-f]{16}) (.*)$", ln)
        if m and m.group(1) == entry:
            out[(m.group(2), int(m.group(3)))] = (m.group(4), json.loads(m.group(5)))
    return out


def watch_v2(c):
    """(v2) each demo paused at its trips' presses: the frame record the game thread placed equals replay.js's at
    that demo tick, and so does the whole replay's hash"""
    entry = json.loads((TREE / f"art/wiki/entries/{WATCH}.json").read_text())
    # a trip's press is HUD_DOWN (WIKI_PICK_DOWN, 20) demo ticks after it starts
    asks = [(dm["id"], ev["at"] + 20) for dm in entry["demos"] for ev in dm["inputs"] if "hud" in ev]
    got = {}
    turbo(c, 8)
    try:
        for k, t in asks:
            n = WATCH_DEMOS.index(k) + 1
            start = c.mark()
            trigger(c.gamedir / "tagpu_wiki.pause", f"{WATCH} {n} {t}\n")
            asked = wait_line(c, start, r"wiki: (pause \d+ asked|tagpu_wiki\.pause: )", f"(v2) {k}@{t}")
            assert re.search(r" asked: .*\d$", asked), f"(v2) {asked}"
            pn = re.search(r"pause (\d+) asked", asked).group(1)
            wait_line(c, start, rf"wiki: pause {pn}: ", f"(v2) {k} did not pause at tick {t}", 120)
            d = wait_dump(c, lambda d: d["demo"] == k and not d["playing"] and d.get("replay"),
                          f"(v2) {k} is not the paused replay")
            assert d["tick"] == t, f"(v2) {k} paused at tick {d['tick']}, not {t}"
            got[(k, t)] = (d["hash"], d["frame"])
    finally:
        turbo(c, 0)
    want = simparity_frames(d, asks)
    for key, (h, rec) in got.items():
        assert key in want, f"(v2) simparity gave no frame for {key}"
        wh, wrec = want[key]
        bad = [f for f in FRAME_KEYS if f != "nmark" and rec[f] != wrec[f]] + \
              (["nmark"] if rec["nmark"] != wrec["nmark"] else [])
        assert not bad, f"(v2) {key}: the record's {bad} differ: game {[rec[f] for f in bad]}, replay.js {[wrec[f] for f in bad]}"
        assert h == wh, f"(v2) {key}: the replay's hash {h}, replay.js's {wh}"
    print(f"wiki watch: (v2) {len(got)} trips' presses over {len(WATCH_DEMOS)} demos: each record's "
          f"{', '.join(FRAME_KEYS)} and the replay's hash equal replay.js's")


def watch_shot(c, demo, tick):
    """A demo held at a tick through tagpu_wiki.shot (stepped there in one fill, as the mockup's capture is), once
    the game frame drawn is that one's: the dump"""
    n = WATCH_DEMOS.index(demo) + 1
    start = c.mark()
    trigger(c.gamedir / "tagpu_wiki.shot", f"{WATCH} {n} {tick}\n")
    asked = wait_line(c, start, r"wiki: shot \d+ asked|wiki: tagpu_wiki\.shot: ", f"(v3) {demo} {tick}")
    assert " asked: " in asked and asked.endswith(f"held at tick {tick}"), f"(v3) {asked}"
    d = wait_dump(c, lambda d: d["demo"] == demo and not d["playing"] and d.get("frame_fit"),
                  f"(v3) {demo} at {tick} was not drawn as a frame", seconds=60)
    time.sleep(1.0)          # the held frame presented
    return d


def region_diff(a, b, r, texels=None, skip=None, over=()):
    """(pixels that differ, pixels compared, the largest channel difference) over client rect r of two captures. With
    `texels` (tw, th), r shows a picture of tw x th texels sampled nearest: a pixel whose centre lies exactly on the
    edge between two texels may show either, so there it may equal b's pixel on either side of that edge. The GPU's
    sampler and the browser's round apart there: MEASURED 2026-10-31 on Watching at 1920 x 1080, one client column of
    the column and one row of the top bar, each centred on an edge, and no other pixel of either. `skip` (x0, x1):
    client columns left out; `over`, client rects [x0, y0, x1, y1) of what is drawn over the picture, each left out
    with the pixel round it, where its edge's filtered art blends into the picture."""
    import numpy as np
    x0, y0, x1, y1 = r
    A, B = a[y0:y1, x0:x1, :3].astype(int), b[y0:y1, x0:x1, :3].astype(int)
    if A.size == 0 or A.shape != B.shape:
        return 0, 0, 0
    ok = np.all(A == B, axis=2)
    if texels:
        eps = 1e-6
        for axis, n, t in ((1, x1 - x0, texels[0]), (0, y1 - y0, texels[1])):
            u = (np.arange(n) + 0.5) * t / n
            edge = np.abs(u - np.round(u)) < eps
            for k in (-1, 1):
                Bk = np.roll(B, -k, axis=axis)
                eq = np.all(A == Bk, axis=2)
                ok |= eq & (edge[None, :] if axis == 1 else edge[:, None])
    if skip:
        ok[:, max(0, skip[0] - x0):max(0, skip[1] - x0)] = True
    for q in over:
        ok[max(0, q[1] - 1 - y0):max(0, q[3] + 1 - y0), max(0, q[0] - 1 - x0):max(0, q[2] + 1 - x0)] = True
    dif = np.abs(A - B).max(axis=2)
    return int((~ok).sum()), int(ok.size), int(dif[~ok].max()) if (~ok).any() else 0


def watch_v3(c, shots, res):
    """(v3) each demo held at its tick and the presented frame grabbed; four of them beside the mockup at the same
    state (the game look, the stock pack): the column and both bars pixel-equal, the world and the HUD over it
    measured"""
    import numpy as np
    shots.mkdir(parents=True, exist_ok=True)
    for demo, tick in WATCH_SHOTS:
        d = watch_shot(c, demo, tick)
        base = shots / f"{res}-{WATCH}-{demo}-t{tick}"
        grab(c, base.with_suffix(".game.png"))
        base.with_suffix(".frame.json").write_text(json.dumps({"frame_fit": d["frame_fit"], "rects": frame_rects(d),
                                                               "hud": [h for h in d["hits"] if h.get("src") == HIT_HUD]}))
        if demo not in WATCH_PAIRED:
            continue
        at = mockup_shot({"res": [int(v) for v in res.split("x")], "entry": WATCH, "demo_n": WATCH_DEMOS.index(demo),
                          "tick": tick, "mod": "stock", "look": "game"}, base.with_suffix(".mockup.png"))
        g, m = png_rgba(base.with_suffix(".game.png")), png_rgba(base.with_suffix(".mockup.png"))
        R, f = frame_rects(d), d["frame_fit"]
        hud = [h["rect"] for h in d["hits"] if h.get("src") == HIT_HUD]   # the stage HUD's controls, over the bars
        # and the viewer's cursor, the game's sprite of at most HUD_SPRITE_CELL (64) texels about its point
        if at:
            hud.append([round(at[0]) - 64, round(at[1]) - 64, round(at[0]) + 64, round(at[1]) + 64])
        said = []
        # Impure's emblems on the top bar, frame x Wg - 75 .. Wg - 17 (the presentation spec's 3.4): kit parts each
        # renderer scales with its own filter, measured with the HUD, not held to the bars' equality
        cx, s_, ox = f["canvas"][0], f["s"], f["ox"]
        emb = [cx + math.floor(ox + (f["Wg"] - 128 - k) * s_ + 0.5 + 1 / 64) for k in (76, 16)]
        # the column one texel a game pixel from the frame's top (HUD_TEX_SIDE), each bar Wg - 128 x 32 (HUD_TEX_BAR)
        for part, tex in (("column", (128, f["Hg"])), ("top", (f["Wg"] - 128, 32)), ("bottom", (f["Wg"] - 128, 32))):
            n, of, mx = region_diff(g, m, R[part], tex, emb if part == "top" else None, hud)
            assert of > 0, f"(v3) {demo}@{tick}: the {part} rect {R[part]} is empty"
            assert n == 0, f"(v3) {demo}@{tick}: {n} of {of} pixels of the {part} differ from the mockup's (up to {mx})"
            said.append(f"{part} {of} px equal")
        n, of, mx = region_diff(g, m, [emb[0], R["top"][1], emb[1], R["top"][3]])
        said.append(f"the emblems {n} of {of} px differ (up to {mx})")
        # Leave's question: drawn in the game whenever the record has it open, measured beside the mockup's
        dlg = [h for h in d["hits"] if h.get("src") == HIT_DIALOG]
        if d["frame"].get("question"):
            box = next((h["rect"] for h in dlg if h["key"] == "dialog"), None)
            assert box and {"yes", "no"} <= {h["key"] for h in dlg}, \
                f"(v3) {demo}@{tick}: the record has Leave's question open but the game drew no dialog: {dlg}"
            n, of, mx = region_diff(g, m, box)
            said.append(f"the question (held {d['frame'].get('held')!r}) {n} of {of} px differ (up to {mx})")
        n, of, mx = region_diff(g, m, R["world"])
        said.append(f"world and HUD {n} of {of} px differ (up to {mx})")
        print(f"wiki watch: (v3) {demo} at tick {tick}: {'; '.join(said)}")
    print(f"wiki watch: (v3) {len(WATCH_SHOTS)} demos grabbed to {shots}")


def watch_v4(c):
    """(v4) Try it on demo 1 through the stage HUD's controls, device clicks at their centres"""
    def hud_click(d, key):
        c.keys("dclick:%d,%d" % c.centre(hit_of(d, key, HIT_HUD)))

    def settled(what, pred=lambda d: True):
        return wait_dump(c, lambda d: d.get("replay") and d["replay"]["target"] < 0 and d.get("drawn_frame") and pred(d),
                         what, seconds=60)
    gt0, ring0 = c.gametime(), c.ring()
    d = c.dump()
    press(c, d, "demo:0")
    d = wait_dump(c, lambda d: d["demo"] == "play", "(v4) demo:0 did not pick Watching's first demo")
    press(c, d, "try")
    d = settled("(v4) Try it did not start the replay for the player",
                lambda d: d["try"] and d["replay"]["try"] and any(h.get("src") == HIT_HUD for h in d["hits"]))
    p0 = d["replay"]["paused"]
    hud_click(d, "play")
    d = settled("(v4) play did not toggle the pause", lambda d: d["replay"]["paused"] != p0)
    if not d["replay"]["paused"]:
        hud_click(d, "play")
        d = settled("(v4) play did not pause", lambda d: d["replay"]["paused"])
    end = d["replay"]["end"]
    for key, delta in (("fwd", 300), ("fwd", 300), ("rew", -300)):
        was = d["replay"]["playhead"]
        hud_click(d, key)
        want = min(max(was + delta, 0), end)
        d = settled(f"(v4) {key} did not move the playhead from {was} to {want}", lambda d: d["replay"]["playhead"] == want)
    # the track: pressed at 25 % of its run, dragged in 10 moves to 75 %, let go there
    x0, x1, hend = d["hud_run"]
    tr = hit_of(d, "track", HIT_HUD)
    y = (tr[1] + tr[3]) // 2
    per = hend / max(1, x1 - x0)
    at = lambda f: x0 + round(f * (x1 - x0))
    tick = lambda x: math.trunc(min(1, max(0, (x - x0) / (x1 - x0))) * hend + 0.5)
    c.keys("dmove:%d,%d" % (at(0.25), y), "ddown:%d,%d" % (at(0.25), y))
    d = wait_dump(c, lambda d: d["replay"]["press_held"] == "track", "(v4) the track was not held")
    assert abs(d["replay"]["playhead"] - round(0.25 * hend)) <= per + 1, \
        f"(v4) the press at 25 % sought {d['replay']['playhead']}, not {round(0.25 * hend)}"
    seen = []
    for k in range(1, 11):
        x = at(0.25 + 0.05 * k)
        c.keys("dmove:%d,%d" % (x, y))
        d = wait_dump(c, lambda d: abs(d["replay"]["playhead"] - tick(x)) <= per + 1,
                      f"(v4) the drag to {x} did not seek to {tick(x)}")
        seen.append(d["replay"]["playhead"])
    c.keys("dup:%d,%d" % (at(0.75), y))
    d = settled("(v4) the track's release did not land at 75 %",
                lambda d: not d["replay"]["press_held"] and abs(d["replay"]["playhead"] - tick(at(0.75))) <= per + 1)
    t0 = d["replay"]["tick"]
    hud_click(d, "bookmark")
    d = settled("(v4) bookmark gave no toast", lambda d: toast_since(d, t0))
    toast = toast_since(d, t0)
    paused = d["replay"]["paused"]
    hud_click(d, "leave")
    d = settled("(v4) leave did not open the question", lambda d: d["frame"]["question"])
    # outside the dialog, on the frame's world: No at once
    out = hit_of(d, "outside", HIT_DIALOG)
    dl = hit_of(d, "dialog", HIT_DIALOG)
    c.keys("dclick:%d,%d" % ((out[0] + dl[0]) // 2, (dl[1] + dl[3]) // 2))
    d = settled("(v4) a click outside the question did not close it", lambda d: not d["frame"]["question"])
    assert d["replay"]["paused"] == paused, f"(v4) No left the replay paused={d['replay']['paused']}, not {paused}"
    hud_click(d, "leave")
    d = settled("(v4) leave did not open the question again", lambda d: d["frame"]["question"])
    c.keys("dclick:%d,%d" % c.centre(hit_of(d, "yes", HIT_DIALOG)))
    d = wait_dump(c, lambda d: d.get("replay") and d["replay"]["left"] and not d["try"] and d["caption"] == S_LEFT,
                  "(v4) Yes did not end Try it with the line that says where the game goes")
    assert c.gametime() == gt0, f"(v4) GameTime ran under the page: {gt0} -> {c.gametime()}"
    assert c.ring() == ring0, f"(v4) the engine's key ring moved: {ring0} -> {c.ring()}"
    print(f"wiki watch: (v4) Try it on {WATCH}/play: play toggled the pause, fwd fwd rew moved the playhead by 300 "
          f"each, the track pressed at 25 % sought {round(0.25 * hend)} and followed a 10-move drag ({seen[0]}..{seen[-1]}) "
          f"to 75 %, bookmark said '{toast}', a click outside the question was No, and Yes left; GameTime stood and the "
          f"key ring stayed equal; no replay HUD is underway in this skirmish, and the stage's hits are the wiki's map's")
    return d


def watch_v5(c):
    """(v5) the costs: one fill's most during Try it's seek to the end (paused, so the seek alone moves the game), the
    render thread's stage HUD and bars, the pass's peak against its caps. The window is closed and opened again first: the page's cost is counted from its
    open, and the shots above step a whole replay in one fill, which no player's fill does."""
    c.keys("esc")
    wait_dump(c, lambda d: not d["open"], "(v5) Esc did not close the window")
    d = watch_open(c)
    press(c, d, "try")
    # the walk over first (a press does nothing while it runs), then paused, so that only the seek moves the game:
    # a lost press then fails here rather than the replay playing to the end at 1x
    d = wait_dump(c, lambda d: d.get("replay") and d["replay"]["try"] and d["try"]
                  and d["replay"]["walked"] >= d["replay"]["end"] and any(h.get("src") == HIT_HUD for h in d["hits"]),
                  "(v5) Try it did not start again", seconds=60)
    if not d["replay"]["paused"]:
        c.keys("dclick:%d,%d" % c.centre(hit_of(d, "play", HIT_HUD)))
        d = wait_dump(c, lambda d: d["replay"]["paused"], "(v5) play did not pause the replay")
    x0, x1, _ = d["hud_run"]
    tr = hit_of(d, "track", HIT_HUD)
    k0 = d["replay"]["tick"]
    t0 = time.monotonic()
    c.keys("dclick:%d,%d" % (x1 - 1, (tr[1] + tr[3]) // 2))
    d = wait_dump(c, lambda d: d["replay"]["target"] < 0 and d["replay"]["game_tick"] >= d["replay"]["end"] - 30,
                  "(v5) the seek to the end did not finish", seconds=60)
    secs = time.monotonic() - t0
    print(f"wiki watch: (v5) a seek to the end ({d['replay']['end']} game ticks) in {secs:.1f} s and "
          f"{d['replay']['tick'] - k0} demo ticks (the walk {d['replay']['walked']}); the page cost the game thread at "
          f"most {d['cost_max_ms']:.3f} ms in one frame over {d['cost_frames']} frames")
    start = c.mark()
    c.keys("esc")
    wait_dump(c, lambda d: not d["open"], "(v5) Esc did not close the window")
    for rx in (r"wiki: the stage HUD cost the render thread", r"wiki: its frames peaked at"):
        print(f"wiki watch: (v5) {wait_line(c, start, rx, f'(v5) no `{rx}` line', 30).split('] ', 1)[-1]}")


def watch(c, shots, res):
    """(v1)..(v5): Watching, a frame:game entry, on the page"""
    held_at(c, HELD_AT)
    d = watch_open(c)
    d = watch_v1(c, d)
    watch_v2(c)
    if shots:
        watch_v3(c, shots, res)
    watch_v4(c)
    watch_v5(c)


# ---- rewind: a live entry on the page, Rewind a skirmish (rewind-spec.md 12.6) ----

REWIND = "rewind"
RW_IDLE, RW_OPEN, RW_PAST = 0, 1, 2            # tagpu_wikireplay.h WIKI_RW_*
ARM_ARMED = 2                                  # WIKI_ARM_ARMED
ECON_STALL = 1                                 # tagpu_wikisim.h WIKI_ECON_STALL
LIVE_KEYS = ("live", "rw", "arm", "first", "G", "now", "last", "armR", "simcur")   # (r2) the record's live block
REPLAY_ONLY = ("play", "leave", "bookmark", "speed", "track")   # the replay HUD's, which an idle live HUD draws none of
STRIP = ("live", "track", "live_play", "live_now")             # the strip's, drawn while the rewind is open
REWIND_R2 = ("steps", "chain")                 # (r2) the demos whose records are compared
REWIND_R3 = "play"                             # (r3) the demo shot at the open strip, the arm and the fork
REWIND_BAR = ("button", 90)                    # (r3), (w7) the first demo early on, the live game idle: its bar's
                                               # numbers are seat 0's from tick 0 (rewind-spec.md 7.7)
REWIND_STRIDE = 10                             # (r2), (r3) simparity's records every this many demo ticks


def tree_node(entry=None, title=None):
    """The tree's node index of `entry`, or of the category titled `title` (art/wiki/tree.json in depth-first order,
    categories counted): the page's `entry:<n>` or `fold:<n>` control"""
    n = 0

    def walk(nodes):
        nonlocal n
        for x in nodes:
            k, n = n, n + 1
            if (entry is not None and x.get("entry") == entry) or (title is not None and x.get("title") == title):
                return k
            r = walk(x.get("children", []))
            if r is not None:
                return r
        return None
    k = walk(json.loads((TREE / "art/wiki/tree.json").read_text())["tree"])
    assert k is not None, f"art/wiki/tree.json has no {'entry ' + entry if entry else 'category ' + title}"
    return k


def tree_leaf(entry):
    """The entry's index among the tree's entries in depth-first order, which is the order the DLL loads them in
    (tagpu_wikidata.c, the nodes in preorder): the dump's `drawn_entry` for a frame drawn with it selected"""
    def leaves(nodes):
        return [e for x in nodes for e in ([x["entry"]] if "entry" in x else leaves(x.get("children", [])))]
    order = list(dict.fromkeys(leaves(json.loads((TREE / "art/wiki/tree.json").read_text())["tree"])))
    assert entry in order, f"art/wiki/tree.json has no entry {entry}"
    return order.index(entry)


def entry_demos(entry):
    """The entry's demos, by id, in their order (each demo's number from 1 is its index plus one)"""
    return json.loads((TREE / f"art/wiki/entries/{entry}.json").read_text())["demos"]


def hud_click(c, d, key):
    """A device click at the centre of the stage HUD's control `key` of the drawn frame"""
    c.keys("dclick:%d,%d" % c.centre(hit_of(d, key, HIT_HUD)))


def frame_client(d, x, z):
    """A world point of the drawn game frame (the column's rows from the top bar's first, as the game simulation
    takes them) as the client point the frame draws it at: the dump's frame_fit, the render thread's fit"""
    f = d["frame_fit"]
    return round(f["canvas"][0] + f["ox"] + x * f["s"]), round(f["canvas"][1] + f["oz"] + z * f["s"])


def live_of(d):
    assert d.get("replay") and d["replay"].get("live"), f"the dump holds no live replay: {d.get('replay')}"
    return d["replay"]["live"]


def rewind_open(c):
    """The wiki opened on Rewind a skirmish, drawn as a live game frame with its stage HUD"""
    d = c.open_wiki(expect_pause=True)
    d = wait_dump(c, lambda d: d["drawn_open"], "(r1) the page was not drawn")
    if d["entry"] != REWIND:
        c.keys("dclick:%d,%d" % c.centre(c.hit(d, f"entry:{tree_node(REWIND)}")))
    return wait_dump(c, lambda d: d["entry"] == REWIND and page_drawn(d) and d.get("drawn_frame") and d.get("frame_fit")
                     and d["frame"]["live"] and any(h.get("src") == HIT_HUD for h in d["hits"]),
                     "(r1) the tree did not draw Rewind's live game frame with its stage HUD", seconds=60)


def rewind_r1(d):
    """(r1) the live frame: the live HUD's rewind button at frame pixels Wg - 75 .. Wg - 48, rows 2..29, and no replay
    control; the wiki's emblem and the sprocket are measured beside the mockup's in (r3)"""
    hud = {h["key"] for h in d["hits"] if h.get("src") == HIT_HUD}
    assert "rewind" in hud, f"(r1) the live HUD has no rewind button: {sorted(hud)}"
    bad = sorted(hud & set(REPLAY_ONLY))
    assert not bad, f"(r1) the live frame idle draws the replay's controls {bad}"
    f = d["frame_fit"]
    snap = lambda v: math.floor(v + 0.5 + 1 / 64)
    want = [f["canvas"][0] + snap(f["ox"] + (f["Wg"] - 75 - 128) * f["s"]), f["canvas"][1] + snap(f["oz"] + (2 - 32) * f["s"]),
            f["canvas"][0] + snap(f["ox"] + (f["Wg"] - 47 - 128) * f["s"]), f["canvas"][1] + snap(f["oz"] + (30 - 32) * f["s"])]
    got = hit_of(d, "rewind", HIT_HUD)
    assert all(abs(a - b) <= 1 for a, b in zip(got, want)), \
        f"(r1) the rewind button's hit {got}, not the frame's pixels Wg - 75 .. Wg - 48 x 2..29 at {want}"
    print(f"wiki rewind: (r1) a live frame {f['Wg']} x {f['Hg']}: the rewind button's hit {got} on frame pixels "
          f"Wg - 75 .. Wg - 48, rows 2..29 (within a pixel of {want}); the HUD's controls {sorted(hud)}, no replay control")


def rewind_candidates(d, demos, entry=REWIND):
    """Every REWIND_STRIDE-th demo tick of each demo of `demos` of `entry` up to its end and the longest wait past it,
    through simparity: {demo: [(tick, hash, record), ...]} in tick order"""
    byid = {dm["id"]: dm for dm in entry_demos(entry)}
    asks = [(k, t) for k in demos for t in range(REWIND_STRIDE, int(byid[k]["end"]) + 600, REWIND_STRIDE)]
    got = simparity_frames(d, asks, entry)
    out = {k: [] for k in demos}
    for (k, t), (h, rec) in sorted(got.items(), key=lambda p: p[0][1]):
        if k in out and not any(t == q for q, _, _ in out[k]):
            out[k].append((t, h, rec))
    # the asks run past the end, so each demo's last tick is the one it ended on, where the game stops without a pause
    return {k: v[:-1] for k, v in out.items()}


def paused_at(c, entry, n, demo, t, what):
    """Demo number `n` of `entry` played afresh under the turbo and paused on demo tick `t` (tagpu_wiki.pause): the
    dump"""
    start = c.mark()
    trigger(c.gamedir / "tagpu_wiki.pause", f"{entry} {n} {t}\n")
    asked = wait_line(c, start, r"wiki: (pause \d+ asked|tagpu_wiki\.pause: )", f"{what} {demo}@{t}")
    assert re.search(r" asked: .*\d$", asked), f"{what} {asked}"
    pn = re.search(r"pause (\d+) asked", asked).group(1)
    wait_line(c, start, rf"wiki: pause {pn}: ", f"{what} {demo} did not pause at tick {t}", 120)
    d = wait_dump(c, lambda d: d["demo"] == demo and not d["playing"] and d.get("replay"), f"{what} {demo} is not the paused replay")
    assert d["tick"] == t, f"{what} {demo} paused at tick {d['tick']}, not {t}"
    return d


def f32(v):
    return struct.unpack("<f", struct.pack("<f", float(v)))[0]


def record_diff(rec, want):
    """The fields of a game frame record that differ from replay.js's: FRAME_KEYS, the live block, and the bar's and
    the simulation cursor's numbers as the f32 each is"""
    bad = [k for k in FRAME_KEYS + LIVE_KEYS if rec[k] != want[k]]
    bad += [f"bar.{k}" for k in want["bar"] if f32(rec["bar"][k]) != f32(want["bar"][k])]
    bad += [f"sim.{k}" for k in ("x", "z") if f32(rec["sim"][k]) != f32(want["sim"][k])]
    bad += [f"sim.{k}" for k in ("shape", "age") if rec["sim"][k] != want["sim"][k]]
    return bad


def rewind_r2(c, d):
    """(r2) demos 2 and 5 paused at demo ticks spread over each rewind state the demo reaches, no seek running there:
    the frame record the game thread placed -- FRAME_KEYS, the live block, the bar and the simulation's cursor -- and
    the replay's hash equal replay.js's at the same tick in the game's context"""
    cand = rewind_candidates(d, REWIND_R2)
    ids = [dm["id"] for dm in entry_demos(REWIND)]
    turbo(c, 8)
    said = []
    try:
        for k in REWIND_R2:
            by_rw = {}
            for t, h, rec in cand[k]:
                if not rec["pending"]:
                    by_rw.setdefault(rec["rw"], []).append((t, h, rec))
            assert {RW_IDLE, RW_OPEN, RW_PAST} <= set(by_rw), f"(r2) {k} reaches the states {sorted(by_rw)} with no seek running"
            picks = sorted({rows[i][0]: rows[i] for rows in by_rw.values() for i in (0, len(rows) // 2, -1)}.values(),
                           key=lambda p: p[0])
            for t, h, want in picks:
                g = paused_at(c, REWIND, ids.index(k) + 1, k, t, "(r2)")
                bad = record_diff(g["frame"], want)
                assert not bad, f"(r2) {k}@{t}: the record's {bad} differ: game {[g['frame'].get(f.split('.')[0]) for f in bad]}, " \
                                f"replay.js {[want.get(f.split('.')[0]) for f in bad]}"
                assert g["hash"] == h, f"(r2) {k}@{t}: the replay's hash {g['hash']}, replay.js's {h}"
            said.append(f"{k} at {len(picks)} ticks ({', '.join(str(p[0]) for p in picks)})")
    finally:
        turbo(c, 0)
    print(f"wiki rewind: (r2) {'; '.join(said)}: each record's {', '.join(FRAME_KEYS + LIVE_KEYS)}, bar and sim, and "
          f"the replay's hash equal replay.js's")


def rewind_shot(c, n, demo, tick, entry=REWIND):
    """Demo number `n` of `entry` held at a tick through tagpu_wiki.shot, once the game frame drawn is that one's: the
    dump"""
    start = c.mark()
    trigger(c.gamedir / "tagpu_wiki.shot", f"{entry} {n} {tick}\n")
    asked = wait_line(c, start, r"wiki: shot \d+ asked|wiki: tagpu_wiki\.shot: ", f"{demo} {tick}")
    assert " asked: " in asked and asked.endswith(f"held at tick {tick}"), asked
    d = wait_dump(c, lambda d: d["demo"] == demo and not d["playing"] and d.get("frame_fit") and d["tick"] == tick,
                  f"{demo} at {tick} was not drawn as a frame", seconds=60)
    time.sleep(1.0)          # the held frame presented
    return d


def rewind_r3(c, d, shots, res):
    """(r3) demo 3 held at the open strip, the armed second click and the fork's first ticks, and demo 1 early on with
    its bar's numbers: each presented frame grabbed and the mockup's at the same state beside it -- the column and both
    bars pixel-equal (the emblems' columns and the HUD's controls left out), the emblems and the world measured"""
    shots.mkdir(parents=True, exist_ok=True)
    cand = rewind_candidates(d, (REWIND_R3,))[REWIND_R3]
    ready = [(t, rec) for t, _, rec in cand if not rec["pending"]]
    first = lambda pred, what: next((t for t, rec in ready if pred(rec)), None) or \
        (_ for _ in ()).throw(AssertionError(f"(r3) {REWIND_R3} reaches no {what} with no seek running"))
    t_open = first(lambda r: r["rw"] == RW_OPEN, "open strip")
    t_arm = first(lambda r: r["arm"] == ARM_ARMED and r["toast"].startswith("Click again"), "armed second click")
    t_fork = first(lambda r: r["rw"] == RW_IDLE and r["toast"].startswith("Playing from"), "fork")
    ids = [dm["id"] for dm in entry_demos(REWIND)]
    for demo, tick, what in ((REWIND_R3, t_open, "open"), (REWIND_R3, t_arm, "armed"), (REWIND_R3, t_fork, "forked"),
                             (*REWIND_BAR, "bar")):
        d = rewind_shot(c, ids.index(demo) + 1, demo, tick)
        r = d["frame"]
        assert r["live"], f"(r3) {demo}@{tick}: the record is not live"
        if what == "bar":
            assert r["rw"] == RW_IDLE and (r["bar"]["e"] or r["bar"]["m"]) and (r["bar"]["emax"] or r["bar"]["mmax"]), \
                f"(r3) {demo}@{tick}: the bar has no numbers to show: {r['bar']}, rw {r['rw']}"
        base = shots / f"{res}-{REWIND}-{demo}-t{tick}"
        grab(c, base.with_suffix(".game.png"))
        base.with_suffix(".frame.json").write_text(json.dumps({"frame_fit": d["frame_fit"], "rects": frame_rects(d),
                                                               "record": r, "hud": [h for h in d["hits"] if h.get("src") == HIT_HUD]}))
        at = mockup_shot({"res": [int(v) for v in res.split("x")], "entry": REWIND, "demo_n": ids.index(demo),
                          "tick": tick, "mod": "stock", "look": "game"}, base.with_suffix(".mockup.png"))
        g, m = png_rgba(base.with_suffix(".game.png")), png_rgba(base.with_suffix(".mockup.png"))
        R, f = frame_rects(d), d["frame_fit"]
        hud = [h["rect"] for h in d["hits"] if h.get("src") == HIT_HUD]
        if at:
            hud.append([round(at[0]) - 64, round(at[1]) - 64, round(at[0]) + 64, round(at[1]) + 64])
        cx, s_, ox = f["canvas"][0], f["s"], f["ox"]
        # a live frame's emblems on the top bar, frame x Wg - 106 .. Wg - 17: the wiki's at right[0], the rewind
        # button, the sprocket (rewind-spec.md 9.4), kit parts each renderer scales with its own filter
        emb = [cx + math.floor(ox + (f["Wg"] - 128 - k) * s_ + 0.5 + 1 / 64) for k in (107, 16)]
        said = []
        for part, tex in (("column", (128, f["Hg"])), ("top", (f["Wg"] - 128, 32)), ("bottom", (f["Wg"] - 128, 32))):
            n, of, mx = region_diff(g, m, R[part], tex, emb if part == "top" else None, hud)
            assert of > 0, f"(r3) {demo}@{tick}: the {part} rect {R[part]} is empty"
            assert n == 0, f"(r3) {demo}@{tick} ({what}): {n} of {of} pixels of the {part} differ from the mockup's (up to {mx})"
            said.append(f"{part} {of} px equal")
        n, of, mx = region_diff(g, m, [emb[0], R["top"][1], emb[1], R["top"][3]])
        said.append(f"the emblems {n} of {of} px differ (up to {mx})")
        n, of, mx = region_diff(g, m, R["world"])
        said.append(f"world and HUD {n} of {of} px differ (up to {mx})")
        print(f"wiki rewind: (r3) {demo} at tick {tick} ({what}: rw {r['rw']}, arm {r['arm']}, toast {r['toast']!r}, "
              f"bar e {r['bar']['e']:g} m {r['bar']['m']:g}): {'; '.join(said)}")
    print(f"wiki rewind: (r3) 4 frames grabbed to {shots}")


def settled_live(c, what, pred=lambda d: True, seconds=60):
    """The dump once the live replay runs no seek and the frame drawn is the running replay's, and `pred` holds"""
    return wait_dump(c, lambda d: d.get("replay") and d["replay"].get("live") and d.get("drawn_frame")
                     and (d["replay"]["live"]["past"] is None or d["replay"]["live"]["past"]["target"] < 0) and pred(d),
                     what, seconds=seconds)


def toast_since(d, t0):
    """The words of the toast the replay set at or after demo tick t0, "" if it set none since: the frame shows a
    toast 54 demo ticks (WIKIFRAME_TOAST), which a dump on a loaded machine can come after, so a press's toast is
    read from the replay's own (tagpu_wikiframe_toast_words), whatever its age"""
    r = d["replay"]
    return r["toast_said"] if r["toast_at"] >= t0 else ""


def span_tick(d, x):
    """The track's tick under client column x as the game maps it on the strip's drawn span (tagpu_wiki.c track_tick)"""
    x0, x1, _ = d["hud_run"]
    first, G = d["hud_span"]
    f = min(1, max(0, (x - x0) / (x1 - x0)))
    return first + math.trunc(f * (max(G, first) - first) + 0.5)


def seek_shows(L, T):
    """The tick shown by a seek to T: clamped to the rewind's span, one before it (rewind-spec.md 7.3)"""
    return min(max(T, L["first"] + 1), L["last"]) - 1


def seat0_builder(d):
    """Seat 0's first unit whose type the sidebar layout gives pages, as (unit, its type's pages)"""
    types = d["layout"]["sides"][d["ctx"]["side"]]["types"]
    w = live_of(d)["world"]
    u = next((u for u in w["units"] if u["owner"] == 0 and u["built"] >= 1 and u["type"] in types
              and types[u["type"]]["pages"]), None)
    assert u, f"(r4) seat 0 has no unit the layout pages: {[(u['id'], u['type']) for u in w['units'] if u['owner'] == 0]}"
    return u, types[u["type"]]["pages"]


def rewind_r4(c):
    """(r4) Try it on the live entry: the strip opened, rew, a track drag, Play from here twice (a fork in stall mode),
    then the world: a builder selected, a building armed on the column and placed on the map, standing; rewind and
    Back to now from the open strip, a close: L still across the open, the selection and the armed building kept;
    rewind, rew and Back to now from the past: nothing selected and nothing armed after it (the release), logged"""
    gt0, ring0 = c.gametime(), c.ring()
    d = c.dump()
    press(c, d, "try")
    d = settled_live(c, "(r4) Try it did not start the live replay for the player",
                     lambda d: d["try"] and d["replay"]["try"] and any(h.get("src") == HIT_HUD for h in d["hits"]))
    # the live game played on far enough for a refresh behind it (the turbo, then the clock)
    turbo(c, 8)
    try:
        d = wait_dump(c, lambda d: d["replay"]["game_tick"] >= 900, "(r4) the live game did not reach tick 900", seconds=120)
    finally:
        turbo(c, 0)
    d = settled_live(c, "(r4) the frame", lambda d: True)
    hud_click(c, d, "rewind")
    d = settled_live(c, "(r4) rewind did not open the strip", lambda d: live_of(d)["rw"] == RW_OPEN
                     and {h["key"] for h in d["hits"] if h.get("src") == HIT_HUD} >= set(STRIP))
    L = live_of(d)
    G, l0 = L["G"], d["replay"]["game_tick"]
    assert l0 == G, f"(r4) the open at G {G} left the live game at {l0}"
    said = [f"rewind opened at G {G}, the strip's {', '.join(STRIP)} drawn"]
    hud_click(c, d, "rew")
    want = seek_shows(L, max(L["now"] - 300, L["first"] + 1))
    d = settled_live(c, f"(r4) rew did not show {want}", lambda d: live_of(d)["rw"] == RW_PAST and live_of(d)["now"] == want)
    said.append(f"rew showed {want}")
    # the track: pressed at 30 % of its run, dragged in 5 moves to 60 %, let go there
    x0, x1, _ = d["hud_run"]
    tr = hit_of(d, "track", HIT_HUD)
    y = (tr[1] + tr[3]) // 2
    per = (d["hud_span"][1] - d["hud_span"][0]) / max(1, x1 - x0)
    at = lambda f: x0 + round(f * (x1 - x0))
    near = lambda d, x: abs(live_of(d)["now"] - seek_shows(live_of(d), span_tick(d, x))) <= per + 1
    c.keys("dmove:%d,%d" % (at(0.3), y), "ddown:%d,%d" % (at(0.3), y))
    d = settled_live(c, "(r4) the track was not held at 30 %", lambda d: d["replay"]["press_held"] == "track" and near(d, at(0.3)))
    for k in range(1, 6):
        x = at(0.3 + 0.06 * k)
        c.keys("dmove:%d,%d" % (x, y))
        d = settled_live(c, f"(r4) the drag to {x} did not show {seek_shows(L, span_tick(d, x))}", lambda d: near(d, x))
    c.keys("dup:%d,%d" % (at(0.6), y))
    d = settled_live(c, "(r4) the track's release did not land at 60 %",
                     lambda d: not d["replay"]["press_held"] and near(d, at(0.6)))
    said.append(f"the track pressed at 30 % and dragged to 60 % showed {live_of(d)['now']}")
    start, t0 = c.mark(), d["replay"]["tick"]
    hud_click(c, d, "live_play")
    d = settled_live(c, "(r4) Play from here neither armed nor forked",
                     lambda d: live_of(d)["arm"] == ARM_ARMED or len(live_of(d)["timelines"]) == 2)
    if len(live_of(d)["timelines"]) < 2:
        armed = toast_since(d, t0)
        assert armed.startswith("Click again to play from"), f"(r4) the arm's toast: {armed!r}"
        said.append(f"Play from here armed at {live_of(d)['arm_R']} ('{armed}')")
        t0 = d["replay"]["tick"]
        hud_click(c, d, "live_play")
        d = settled_live(c, "(r4) the second Play from here did not fork", lambda d: len(live_of(d)["timelines"]) == 2)
    L = live_of(d)
    tl = L["timelines"][1]
    assert L["rw"] == RW_IDLE and L["selected"] == 1 and tl["parent"] == 0 and tl["mode"] == ECON_STALL, \
        f"(r4) the fork: rw {L['rw']}, selected {L['selected']}, {tl}"
    assert toast_since(d, t0).startswith("Playing from"), f"(r4) the fork's toast: {toast_since(d, t0)!r}"
    fork_line = wait_line(c, start, r"wiki: the rewind forked F1 at", "(r4) the fork's time was not said")
    said.append(f"forked F1 at {tl['R']} in stall mode ({fork_line.split('wiki: ', 1)[1]})")

    # the world: the builder selected with a click on it, its pages on the column
    u, pages = seat0_builder(d)
    c.keys("dclick:%d,%d" % frame_client(d, u["x"], u["z"]))
    d = settled_live(c, f"(r4) a click on {u['id']} did not select it and show its page",
                     lambda d: any(v["id"] == u["id"] and v["selected"] for v in live_of(d)["world"]["units"])
                     and (live_of(d)["world"]["side"] or {}).get("unit") == u["id"])
    sd = live_of(d)["world"]["side"]
    lay = d["layout"]
    gads = lay["screens"][sd["screen"]]["gadgets"]
    i = next((k for k, g in enumerate(gads) if g["role"] == "build" and g.get("unit") and not g.get("hidden")
              and sd["state"][k] == 0), None)
    assert i is not None, f"(r4) {sd['screen']} shows no live build button: {sd['state']}"
    T = gads[i]["unit"]
    gx, gy, gw, gh = gads[i]["rect"]
    c.keys("dclick:%d,%d" % frame_client(d, -SIDE_W + gx + gw / 2, lay["screens"][sd["screen"]]["y"] + gy + gh / 2 - 32))
    d = settled_live(c, f"(r4) {T}'s button did not arm it", lambda d: live_of(d)["world"]["mode"] == T)
    said.append(f"{u['id']} selected and {T} armed from {sd['screen']}")
    # the placement: the first point round the builder where the ghost is green
    before = {v["id"] for v in live_of(d)["world"]["units"]}
    mw, mh = d["map"][0] * 16, d["map"][1] * 16
    spot = None
    for r_ in (96, 144, 192, 240):
        for a in range(8):
            x, z = u["x"] + r_ * math.cos(a * math.pi / 4), u["z"] + r_ * math.sin(a * math.pi / 4)
            if not (32 <= x < mw - 32 and 32 <= z < mh - 32):
                continue
            c.keys("dmove:%d,%d" % frame_client(d, x, z))
            try:
                d = settled_live(c, "ghost", lambda d: d["try_world"] == 1 and live_of(d)["world"]["has_ghost"]
                                 and abs(live_of(d)["world"]["cursor"][0] - x) < 2, seconds=5)
            except AssertionError:
                continue
            if live_of(d)["world"]["ghost_ok"]:
                spot = (x, z)
                break
        if spot:
            break
    assert spot, f"(r4) no point round {u['id']} at ({u['x']:.0f}, {u['z']:.0f}) gives a green ghost of {T}"
    c.keys("dclick:%d,%d" % frame_client(d, *spot))
    turbo(c, 8)
    try:
        d = wait_dump(c, lambda d: any(v["id"] not in before and v["type"] == T and v["owner"] == 0
                                       for v in live_of(d)["world"]["units"]),
                      f"(r4) no {T} stands where it was placed at ({spot[0]:.0f}, {spot[1]:.0f})", seconds=90)
    finally:
        turbo(c, 0)
    new = next(v for v in live_of(d)["world"]["units"] if v["id"] not in before and v["type"] == T)
    said.append(f"{T} placed at ({spot[0]:.0f}, {spot[1]:.0f}) stands as {new['id']} ({new['built']:.2f} built)")

    # rewind then Back to now, twice: from the open strip a close, which rebuilds nothing (the selection and the armed
    # building kept, L still across the open); from the past Back to now, whose release lets go of both, logged on F1
    d = settled_live(c, "(r4) the frame", lambda d: True)
    if live_of(d)["world"]["mode"] != T:
        c.keys("dclick:%d,%d" % frame_client(d, -SIDE_W + gx + gw / 2, lay["screens"][sd["screen"]]["y"] + gy + gh / 2 - 32))
        d = settled_live(c, f"(r4) {T}'s button did not arm it again", lambda d: live_of(d)["world"]["mode"] == T)
    assert any(v["id"] == u["id"] and v["selected"] for v in live_of(d)["world"]["units"]), f"(r4) {u['id']} is not selected"
    hud_click(c, d, "rewind")
    d = settled_live(c, "(r4) rewind did not open the strip again", lambda d: live_of(d)["rw"] == RW_OPEN)
    G2, k0 = live_of(d)["G"], d["replay"]["tick"]
    # the live game standing is proven over replay steps, each one a tick it would have played at idle: a second's
    # worth of them taken with the strip open, waited on rather than slept, so a loaded run cannot pass it unstepped
    d = settled_live(c, "(r4) the replay took no second of steps under the open strip",
                     lambda d: live_of(d)["rw"] == RW_OPEN and d["replay"]["tick"] >= k0 + 30)
    assert d["replay"]["game_tick"] == G2, \
        f"(r4) the live game ran under the open strip: {G2} -> {d['replay']['game_tick']} over {d['replay']['tick'] - k0} steps"
    hud_click(c, d, "live_now")
    d = settled_live(c, "(r4) Back to now did not close the open strip", lambda d: live_of(d)["rw"] == RW_IDLE)
    w = live_of(d)["world"]
    assert w["mode"] == T and any(v["id"] == u["id"] and v["selected"] for v in w["units"]), \
        f"(r4) the close from the open strip let go of the selection or the armed {T}: armed {w['mode']!r}"
    said.append(f"rewind at G {G2} held the live game still and Back to now from the open strip closed it, "
                f"{u['id']} selected and {T} armed as before")
    nlog = live_of(d)["timelines"][1]["nlog"]
    hud_click(c, d, "rewind")
    d = settled_live(c, "(r4) rewind did not open the strip a third time", lambda d: live_of(d)["rw"] == RW_OPEN)
    hud_click(c, d, "rew")
    d = settled_live(c, "(r4) rew did not show the past", lambda d: live_of(d)["rw"] == RW_PAST)
    hud_click(c, d, "live_now")
    d = settled_live(c, "(r4) Back to now did not return", lambda d: live_of(d)["rw"] == RW_IDLE)
    w = live_of(d)["world"]
    sel = [v["id"] for v in w["units"] if v["owner"] == 0 and v["selected"]]
    assert not sel and not w["mode"], f"(r4) after Back to now: selected {sel}, armed {w['mode']!r}"
    assert live_of(d)["timelines"][1]["nlog"] > nlog, "(r4) Back to now's release was not logged on F1"
    assert any(v["id"] == new["id"] for v in w["units"]), f"(r4) {new['id']} is gone after Back to now"
    said.append(f"from the past Back to now released (nothing selected, nothing armed, logged on F1), {new['id']} "
                f"still standing")
    assert c.gametime() == gt0, f"(r4) GameTime ran under the page: {gt0} -> {c.gametime()}"
    assert c.ring() == ring0, f"(r4) the engine's key ring moved: {ring0} -> {c.ring()}"
    print(f"wiki rewind: (r4) Try it: {'; '.join(said)}; GameTime stood and the key ring stayed equal")
    return fork_line


def rewind_r5(c, fork_line):
    """(r5) the costs: the window closed and opened again (the page's cost counts from its open), Try it, the live game
    played on, the strip opened and the track clicked at its end -- the longest seek, a new past game re-simulated
    from tick 0 -- its demo steps and seconds, the most one fill cost the game thread, and the fork's time from (r4)"""
    c.keys("esc")
    wait_dump(c, lambda d: not d["open"], "(r5) Esc did not close the window")
    d = rewind_open(c)
    # Try it outlives a close (the page reopens on it), so the demo is picked afresh, which leaves Try it, and Try it
    # pressed from there starts a new live game from tick 0
    press(c, d, "demo:0")
    d = wait_dump(c, lambda d: d["demo"] == entry_demos(REWIND)[0]["id"] and not d["try"], "(r5) the first demo was not picked")
    press(c, d, "try")
    settled_live(c, "(r5) Try it did not start again", lambda d: d["try"] and d["replay"]["try"])
    turbo(c, 8)
    try:
        wait_dump(c, lambda d: d["replay"]["game_tick"] >= 1500, "(r5) the live game did not reach tick 1500", seconds=120)
    finally:
        turbo(c, 0)
    d = settled_live(c, "(r5) the frame", lambda d: True)
    hud_click(c, d, "rewind")
    d = settled_live(c, "(r5) rewind did not open the strip", lambda d: live_of(d)["rw"] == RW_OPEN and d["hud_run"][1] > d["hud_run"][0])
    x0, x1, _ = d["hud_run"]
    tr = hit_of(d, "track", HIT_HUD)
    k0, t0 = d["replay"]["tick"], time.monotonic()
    c.keys("dclick:%d,%d" % (x1 - 1, (tr[1] + tr[3]) // 2))
    d = settled_live(c, "(r5) the seek to the strip's end did not finish",
                     lambda d: live_of(d)["rw"] == RW_PAST and live_of(d)["now"] >= live_of(d)["last"] - 2)
    secs = time.monotonic() - t0
    L = live_of(d)
    print(f"wiki rewind: (r5) the longest seek, a past game from tick 0 to {L['now']} (G {L['G']}), in "
          f"{d['replay']['tick'] - k0} demo steps and {secs:.1f} s; the page cost the game thread at most "
          f"{d['cost_max_ms']:.3f} ms in one frame over {d['cost_frames']} frames (the target 0.5 ms); "
          f"{fork_line.split('wiki: ', 1)[1]}")
    start = c.mark()
    c.keys("esc")
    wait_dump(c, lambda d: not d["open"], "(r5) Esc did not close the window")
    print(f"wiki rewind: (r5) {wait_line(c, start, r'wiki: the stage HUD cost the render thread', '(r5) no stage HUD cost line', 30).split('] ', 1)[-1]}")


def rewind(c, shots, res):
    """(r1)..(r5): Rewind a skirmish, a live entry, on the page"""
    held_at(c, HELD_AT)
    d = rewind_open(c)
    rewind_r1(d)
    rewind_r2(c, d)
    if shots:
        rewind_r3(c, d, shots, res)
    fork_line = rewind_r4(c)
    rewind_r5(c, fork_line)


# ---- takeover: a takeover entry on the page, Take over a replay (takeover-spec.md 10.5) ----

TAKEOVER = "takeover"
TK_KEYS = ("tk", "pick", "lanes", "nfork", "human", "fork_max", "tk_full", "chain_last", "fill_to", "pickR", "pickEvict",
           "fork", "top_side")                          # (t2) the record's Take over block
LIVE_ONLY = ("rewind", "live", "live_play", "live_now")  # the live HUD's, which a watching frame draws none of
TK_T2 = ("lanes", "evict")                              # (t2) the demos whose records are compared
TK_PICK_OPEN = 2                                        # the record's pick: 0 closed, 1 asked or sought, 2 open
TK_WATCHED = 1                                          # WIKIFRAME_FORK_WATCHED
TK_LIVE_EMBLEM, TK_WATCH_EMBLEM = 107, 76               # the emblems' first column, Wg less this (rewind-spec.md 9.4)
TK_TRY = ("evict", 1100)                                # (t4) Try it on demo 4's data, taken over from GameTime 1100
TK_BAR = ("takeover", 700)                              # (w8) demo 1 after Bram is taken, the glide back over and the
                                                        # top bar's memo eased to his numbers
M0T_BARS = "m0t-shots/q2-401-R+1"                       # (t3) M0-T's CORE seat taken on an ARM load, R + 1


def data_root():
    """The main checkout's .data (gitignored, so a linked worktree has none of its own)"""
    common = subprocess.run(["git", "rev-parse", "--git-common-dir"], capture_output=True, text=True, cwd=TREE).stdout.strip()
    return (TREE / common).resolve().parent / ".data"


def tk_of(d):
    assert d.get("replay") and d["replay"].get("tk"), f"the dump holds no takeover replay: {d.get('replay')}"
    return d["replay"]["tk"]


def takeover_open(c):
    """The wiki opened on Take over a replay, drawn as a game frame with its stage HUD"""
    d = c.open_wiki(expect_pause=True)
    d = wait_dump(c, lambda d: d["drawn_open"], "(t1) the page was not drawn")
    if d["entry"] != TAKEOVER:
        c.keys("dclick:%d,%d" % c.centre(c.hit(d, f"entry:{tree_node(TAKEOVER)}")))
    return wait_dump(c, lambda d: d["entry"] == TAKEOVER and page_drawn(d) and d.get("drawn_frame") and d.get("frame_fit")
                     and d["frame"]["tk"] and any(h.get("src") == HIT_HUD for h in d["hits"]),
                     "(t1) the tree did not draw Take over's game frame with its stage HUD", seconds=60)


def takeover_t1(c, d):
    """(t1) a watching frame of demo lanes, whose file keeps a fork (with none the bay is drawn dimmed and takes no
    click, tagpu_hudlay.c forks_bay): the replay HUD with Take over's button and the Forks bay at the game's geometry
    (tagpu_hudlay.c `takeover`, `forks_bay`: the button on the transport plate, as wide as it, its layout height
    above it; the bay at the timeline housing's left end, level with the track), inside the frame, and none of the live
    HUD's controls"""
    ids = [dm["id"] for dm in entry_demos(TAKEOVER)]
    press(c, d, f"demo:{ids.index('lanes')}")
    d = wait_dump(c, lambda d: d["demo"] == "lanes" and d.get("drawn_frame") and d.get("frame_fit") and d["frame"]["nfork"]
                  and any(h.get("src") == HIT_HUD and h["key"] == "lanes" for h in d["hits"]),
                  "(t1) demo lanes did not draw the Forks bay with its fork", seconds=60)
    hud = {h["key"]: h["rect"] for h in d["hits"] if h.get("src") == HIT_HUD}
    want = {"takeover", "lanes", "rew", "play", "fwd", "track"}
    assert want <= set(hud), f"(t1) the watching frame lacks {sorted(want - set(hud))}: {sorted(hud)}"
    bad = sorted(set(hud) & set(LIVE_ONLY))
    assert not bad, f"(t1) the watching frame draws the live HUD's {bad}"
    lay = json.loads((TREE / "art/hud/layout.json").read_text())
    T = lay["proposed"]["forks"]["takeover"]
    f = d["frame_fit"]
    u = f["Hg"] * f["s"] / 720                    # client pixels a HUD unit (tagpu_wikiframe.h WIKIFRAME_HUD_H)
    R, tk, bay, tr = frame_rects(d), hud["takeover"], hud["lanes"], hud["track"]
    plate = [min(hud[k][0] for k in ("rew", "play", "fwd")), min(hud[k][1] for k in ("rew", "play", "fwd")),
             max(hud[k][2] for k in ("rew", "play", "fwd")), max(hud[k][3] for k in ("rew", "play", "fwd"))]
    inside = lambda r: R["frame"][0] <= r[0] and r[2] <= R["frame"][2] and R["frame"][1] <= r[1] and r[3] <= R["frame"][3]
    assert inside(tk) and inside(bay), f"(t1) Take over {tk} or the bay {bay} lies outside the frame {R['frame']}"
    assert abs((tk[3] - tk[1]) - T["h"] * u) <= 1, f"(t1) Take over is {tk[3] - tk[1]} px tall, not {T['h']} units ({T['h'] * u:.1f} px)"
    assert tk[0] <= plate[0] + 1 and tk[2] >= plate[2] - 1, f"(t1) Take over {tk} is not as wide as the transport {plate}"
    assert tk[3] <= plate[1], f"(t1) Take over {tk} does not stand above the transport {plate}"
    assert bay[0] >= plate[2] - 1 and bay[2] <= tr[0] + 1 and bay[1] < tr[3] and bay[3] > tr[1], \
        f"(t1) the bay {bay} is not between the transport {plate} and the track {tr}, level with it"
    print(f"wiki takeover: (t1) a watching frame {f['Wg']} x {f['Hg']}: Take over {tk} ({T['h']} units tall, as wide as "
          f"the transport {plate}, above it), the Forks bay {bay} at the housing's left end level with the track; no live "
          f"HUD control among {sorted(hud)}")


def tk_record_diff(rec, want):
    """The fields of a takeover frame record that differ from replay.js's: record_diff's and the Take over block"""
    return record_diff(rec, want) + [k for k in TK_KEYS if rec[k] != want[k]]


def tk_state(rec):
    """A watching record's state as the lane picks ticks by: live, the picker open, the lanes open, or neither"""
    return "live" if rec["live"] else "picker" if rec["pick"] == TK_PICK_OPEN else "lanes" if rec["lanes"] else "watch"


def takeover_t2(c, d):
    """(t2) demos 2 and 4 paused at demo ticks spread over each state the demo reaches with no seek running -- watching,
    the lanes open, the picker open, live after the takeover: the frame record the game thread placed (FRAME_KEYS, the
    live block, the bar, the simulation's cursor and the Take over block) and the replay's hash equal replay.js's"""
    cand = rewind_candidates(d, TK_T2, TAKEOVER)
    ids = [dm["id"] for dm in entry_demos(TAKEOVER)]
    want_states = {"lanes": {"lanes"}, "evict": {"lanes", "picker", "live"}}
    turbo(c, 8)
    said = []
    try:
        for k in TK_T2:
            by = {}
            for t, h, rec in cand[k]:
                if not rec["pending"]:
                    by.setdefault(tk_state(rec), []).append((t, h, rec))
            assert want_states[k] <= set(by), f"(t2) {k} reaches the states {sorted(by)} with no seek running"
            picks = sorted({rows[i][0]: rows[i] for rows in by.values() for i in (0, len(rows) // 2, -1)}.values(),
                           key=lambda p: p[0])
            for t, h, want in picks:
                g = paused_at(c, TAKEOVER, ids.index(k) + 1, k, t, "(t2)")
                bad = tk_record_diff(g["frame"], want)
                assert not bad, f"(t2) {k}@{t}: the record's {bad} differ: game {[g['frame'].get(f.split('.')[0]) for f in bad]}, " \
                                f"replay.js {[want.get(f.split('.')[0]) for f in bad]}"
                assert g["hash"] == h, f"(t2) {k}@{t}: the replay's hash {g['hash']}, replay.js's {h}"
            said.append(f"{k} at {len(picks)} ticks over {', '.join(sorted(by))} "
                        f"({', '.join(f'{p[0]} {tk_state(p[2])}' for p in picks)})")
    finally:
        turbo(c, 0)
    print(f"wiki takeover: (t2) {'; '.join(said)}: each record's {', '.join(FRAME_KEYS + LIVE_KEYS + TK_KEYS)}, bar and "
          f"sim, and the replay's hash equal replay.js's")


def bars_beside(game_png, R, path):
    """The game frame's top and bottom bars beside M0-T's capture of a CORE seat taken on an ARM load (its top rows and
    the bottom rows of its 1024 x 768 screen, right of the column), each scaled to one width, for the eye: the two are
    different screens, so nothing is measured"""
    from PIL import Image
    src = data_root() / "wiki-replay" / M0T_BARS
    top, shot = Path(f"{src}-topbar.png"), Path(f"{src}-shot.png")
    if not (top.exists() and shot.exists()):
        print(f"wiki takeover: (t3) no M0-T capture at {src}-*.png: the bars are not put beside it")
        return
    g = Image.open(game_png).convert("RGB")
    s = Image.open(shot).convert("RGB")
    W = 1024
    t = Image.open(top).convert("RGB")
    rows = [g.crop(tuple(R["top"])), t.crop((128, 0, t.width, t.height)), g.crop(tuple(R["bottom"])),
            s.crop((128, s.height - 32, s.width, s.height))]
    rows = [r.resize((W, max(1, round(r.height * W / r.width))), Image.NEAREST) for r in rows]
    out = Image.new("RGB", (W, sum(r.height + 4 for r in rows)), (255, 0, 255))
    y = 0
    for r in rows:
        out.paste(r, (0, y))
        y += r.height + 4
    out.save(path)
    print(f"wiki takeover: (t3) the top and bottom bars beside M0-T's (game, M0-T, game, M0-T) in {path}")


def takeover_t3(c, d, shots, res):
    """(t3) demo 4 held at the open picker (the warning, the lane it replaces outlined), demo 2 with F1 watched, and demo
    1 after the takeover of Bram: each presented frame grabbed and the mockup's at the same state beside it -- the
    column and both bars pixel-equal (the emblems' columns and the HUD's controls left out), the world measured; the
    last one's top bar in the taken seat's side's art (`top_side`), and its bars beside M0-T's capture"""
    shots.mkdir(parents=True, exist_ok=True)
    cand = rewind_candidates(d, ("takeover", "lanes", "evict"), TAKEOVER)
    first = lambda k, pred, what: next((t for t, _, rec in cand[k] if not rec["pending"] and pred(rec)), None) or \
        (_ for _ in ()).throw(AssertionError(f"(t3) {k} reaches no {what} with no seek running"))
    t_open = first("evict", lambda r: r["pick"] == TK_PICK_OPEN and r["nfork"] == r["fork_max"] and r["pickEvict"] > 0
                   and r["cur"]["i"] >= r["cur"]["n"], "open picker at the limit")
    t_lane = first("lanes", lambda r: r["lanes"] and any(f["flags"] & TK_WATCHED for f in r["fork"]), "watched lane")
    t_live = first("takeover", lambda r: r["live"] and r["human"] == 1 and r["simcur"] and r["bar"]["e"] > 0, "taken seat")
    ids = [dm["id"] for dm in entry_demos(TAKEOVER)]
    for demo, tick, what in (("evict", t_open, "picker"), ("lanes", t_lane, "lane"), ("takeover", t_live, "taken")):
        d = rewind_shot(c, ids.index(demo) + 1, demo, tick, TAKEOVER)
        r = d["frame"]
        if what == "taken":
            assert r["live"] and r["human"] == 1 and r["colour"] == 1 and r["top_side"] != r["side"], \
                f"(t3) {demo}@{tick}: not Bram's live frame with the top bar of his side: live {r['live']}, human " \
                f"{r['human']}, colour {r['colour']}, top_side {r['top_side']}, side {r['side']}"
        base = shots / f"{res}-{TAKEOVER}-{demo}-t{tick}"
        grab(c, base.with_suffix(".game.png"))
        base.with_suffix(".frame.json").write_text(json.dumps({"frame_fit": d["frame_fit"], "rects": frame_rects(d),
                                                               "record": r, "hud": [h for h in d["hits"] if h.get("src") == HIT_HUD]}))
        at = mockup_shot({"res": [int(v) for v in res.split("x")], "entry": TAKEOVER, "demo_n": ids.index(demo),
                          "tick": tick, "mod": "stock", "look": "game"}, base.with_suffix(".mockup.png"))
        g, m = png_rgba(base.with_suffix(".game.png")), png_rgba(base.with_suffix(".mockup.png"))
        R, f = frame_rects(d), d["frame_fit"]
        hud = [h["rect"] for h in d["hits"] if h.get("src") == HIT_HUD]
        if at:
            hud.append([round(at[0]) - 64, round(at[1]) - 64, round(at[0]) + 64, round(at[1]) + 64])
        cx, s_, ox = f["canvas"][0], f["s"], f["ox"]
        emb = [cx + math.floor(ox + (f["Wg"] - 128 - k) * s_ + 0.5 + 1 / 64)
               for k in ((TK_LIVE_EMBLEM if r["live"] else TK_WATCH_EMBLEM), 16)]
        said = []
        for part, tex in (("column", (128, f["Hg"])), ("top", (f["Wg"] - 128, 32)), ("bottom", (f["Wg"] - 128, 32))):
            n, of, mx = region_diff(g, m, R[part], tex, emb if part == "top" else None, hud)
            assert of > 0, f"(t3) {demo}@{tick}: the {part} rect {R[part]} is empty"
            assert n == 0, f"(t3) {demo}@{tick} ({what}): {n} of {of} pixels of the {part} differ from the mockup's (up to {mx})"
            said.append(f"{part} {of} px equal")
        n, of, mx = region_diff(g, m, [emb[0], R["top"][1], emb[1], R["top"][3]])
        said.append(f"the emblems {n} of {of} px differ (up to {mx})")
        n, of, mx = region_diff(g, m, R["world"])
        said.append(f"world and HUD {n} of {of} px differ (up to {mx})")
        print(f"wiki takeover: (t3) {demo} at tick {tick} ({what}: pick {r['pick']}, lanes {r['lanes']}, live {r['live']}, "
              f"human {r['human']}, side {r['side']}, top_side {r['top_side']}, toast {r['toast']!r}): {'; '.join(said)}")
        if what == "taken":
            bars_beside(base.with_suffix(".game.png"), R, base.with_suffix(".m0t.png"))
    print(f"wiki takeover: (t3) 3 frames grabbed to {shots}")


def tk_settled(c, what, pred=lambda d: True, seconds=60):
    """The dump once the takeover replay runs no seek, its walk is over, the frame drawn is the running replay's, and
    `pred` holds"""
    def ok(d):
        if not (d.get("replay") and d["replay"].get("tk") and d.get("drawn_frame") and d["replay"]["target"] < 0):
            return False
        L = d["replay"].get("live")
        return (L is None or L["past"] is None or L["past"]["target"] < 0) and pred(d)
    return wait_dump(c, ok, what, seconds=seconds)


def tk_try_start(c, demo):
    """Try it afresh on `demo`'s data, its walk over, paused: the dump"""
    ids = [dm["id"] for dm in entry_demos(TAKEOVER)]
    d = c.dump()
    press(c, d, f"demo:{ids.index(demo)}")
    d = wait_dump(c, lambda d: d["demo"] == demo and not d["try"], f"(t4) demo:{ids.index(demo)} did not pick {demo}")
    press(c, d, "try")
    d = tk_settled(c, "(t4) Try it did not start the replay for the player",
                   lambda d: d["try"] and d["replay"]["try"] and d["replay"]["walked"] >= d["replay"]["end"]
                   and any(h.get("src") == HIT_HUD for h in d["hits"]))
    if not d["replay"]["paused"]:
        hud_click(c, d, "play")
        d = tk_settled(c, "(t4) play did not pause the replay", lambda d: d["replay"]["paused"])
    return d


def tk_seek(c, d, T):
    """The track clicked where the drawn run puts tick T: the dump once the seek has ended, and the demo ticks and
    seconds it took"""
    x0, x1, hend = d["hud_run"]
    tr = hit_of(d, "track", HIT_HUD)
    x = x0 + round(T / hend * (x1 - x0))
    k0, t0 = d["replay"]["tick"], time.monotonic()
    c.keys("dclick:%d,%d" % (x, (tr[1] + tr[3]) // 2))
    per = hend / max(1, x1 - x0)
    d = tk_settled(c, f"(t4) the track did not seek to {T}", lambda d: abs(d["replay"]["playhead"] - T) <= per + 1)
    return d, d["replay"]["tick"] - k0, time.monotonic() - t0


def unit_of(d, uid):
    w = live_of(d)["world"]
    u = next((u for u in w["units"] if u["id"] == uid), None)
    assert u, f"(t4) no unit {uid} in the live world: {[v['id'] for v in w['units']]}"
    return u


def takeover_t4(c):
    """(t4) Try it on demo 4's data through device clicks: the bay opens three lanes, a lane switches and Back to main
    recording returns, Save as a replay once and again (refused), Take over at the limit (the snap, the picker's
    warning and the fork it evicts), Bram's row (live, human 1, the evicted fork gone); then the world as Bram: a click
    on Ada's commander selects nothing, one on Bram's selects it, and a click on the ground (a right one at Interface
    Type 1) orders it there, where it goes. Afresh: a Delete armed and then made, and the watched fork deleted through
    its parent. GameTime stands and the key ring's indices stay equal. The steps of the sought switch and of the snap,
    and the takeover's time."""
    gt0, ring0 = c.gametime(), c.ring()
    demo, T0 = TK_TRY
    d = tk_try_start(c, demo)
    d, _, _ = tk_seek(c, d, T0)
    p = d["replay"]["playhead"]
    said = [f"Try it on {demo}'s data at {p}"]
    hud_click(c, d, "lanes")
    d = tk_settled(c, "(t4) the bay did not open three lanes",
                   lambda d: tk_of(d)["lanes"] and len(d["hud_lanes"]) == 3
                   and {f"lane:{k}" for k in range(3)} <= {h["key"] for h in d["hits"] if h.get("src") == HIT_HUD})
    lanes = d["hud_lanes"]
    said.append(f"the bay opened the lanes {lanes}")
    k0, g0, t0 = d["replay"]["tick"], d["replay"]["gen"], time.monotonic()
    hud_click(c, d, "lane:0")
    d = tk_settled(c, f"(t4) lane:0 did not switch to F{lanes[0]}", lambda d: tk_of(d)["selected"] == lanes[0])
    hud_click(c, d, "main")
    d = tk_settled(c, "(t4) Back to main recording did not return", lambda d: tk_of(d)["selected"] == 0)
    said.append(f"lane:0 watched F{lanes[0]} and Back to main recording returned at {d['replay']['playhead']} "
                f"({d['replay']['tick'] - k0} demo steps, {time.monotonic() - t0:.1f} s, "
                f"{d['replay']['gen'] - g0} of the two switches sought)")
    t0 = d["replay"]["tick"]
    hud_click(c, d, "export:1")
    d = tk_settled(c, f"(t4) Save did not save F{lanes[1]}", lambda d: lanes[1] in tk_of(d)["saved"]
                   and toast_since(d, t0) == f"F{lanes[1]} saved as a replay of its own")
    t0 = d["replay"]["tick"]
    hud_click(c, d, "export:1")
    d = tk_settled(c, f"(t4) a second Save of F{lanes[1]} was not refused",
                   lambda d: toast_since(d, t0) == f"Cannot save F{lanes[1]}")
    said.append(f"F{lanes[1]} saved, then 'Cannot save F{lanes[1]}'")
    k0, t0 = d["replay"]["tick"], time.monotonic()
    hud_click(c, d, "takeover")
    d = tk_settled(c, "(t4) Take over did not open the picker", lambda d: tk_of(d)["pick"] == "open")
    snap = (d["replay"]["tick"] - k0, time.monotonic() - t0)
    T = tk_of(d)
    R, ev = T["pickR"], T["pickEvict"]
    assert R <= p + 1 and d["replay"]["playhead"] == R - 1, f"(t4) the snap: pickR {R} from {p}, the playhead {d['replay']['playhead']}"
    assert d["frame"]["pick"] == TK_PICK_OPEN and d["frame"]["nfork"] == d["frame"]["fork_max"] and ev == lanes[1], \
        f"(t4) the picker at the limit: pick {d['frame']['pick']}, {d['frame']['nfork']} of {d['frame']['fork_max']} " \
        f"forks, evicting F{ev}, not F{lanes[1]} (the least recently watched, the earlier on a tie)"
    rows = {h["key"] for h in d["hits"] if h.get("src") == HIT_HUD and h["key"].startswith("takeas:")}
    assert {"takeas:0", "takeas:1"} <= rows, f"(t4) the picker's rows: {sorted(rows)}"
    said.append(f"Take over snapped {p} to {R - 1} ({snap[0]} demo steps, {snap[1]:.1f} s) and warned of F{ev}")
    start, t1 = c.mark(), d["replay"]["tick"]
    hud_click(c, d, "takeas:1")
    d = tk_settled(c, "(t4) Bram's row did not take over",
                   lambda d: tk_of(d)["mode"] == "live" and tk_of(d)["human"] == 1 and d["replay"].get("live"))
    T = tk_of(d)
    gone = next(t for t in T["timelines"] if t["id"] == ev)
    me = T["timelines"][T["selected"]]
    assert not gone["live"] and me["R"] == R and me["seat"] == 1 and me["parent"] == 0, \
        f"(t4) after the takeover: F{ev} {gone}, the new timeline {me}"
    assert toast_since(d, t1).startswith("Taking over Bram at"), f"(t4) the takeover's toast: {toast_since(d, t1)!r}"
    fork_line = wait_line(c, start, r"wiki: the takeover forked F\d+ at", "(t4) the takeover's time was not said")
    said.append(f"Bram taken over as F{me['id']} at {R} (F{ev} gone; {fork_line.split('wiki: ', 1)[1]})")

    # the world as seat 1: Ada's commander takes no selection of Bram's, Bram's commander is selected and ordered
    d = settled_live(c, "(t4) the live frame", lambda d: d["try_world"] in (0, 1))
    c0, c1 = unit_of(d, "c0"), unit_of(d, "c1")
    # Bram's selection is already empty after the takeover's release, so "nothing changed" proves something only once
    # the click is in his world: waited on until the selected timeline's log ends on the click's left release, logged
    # and so applied (tagpu_wikireplay_input: logged first), past the click's move and press, with his cursor on c0
    sel = live_of(d)["selected"]
    at, tol = frame_client(d, c0["x"], c0["z"]), 1 + 1 / d["frame_fit"]["s"]
    n0, t0 = live_of(d)["timelines"][sel]["nlog"], time.monotonic()
    c.keys("dclick:%d,%d" % at)
    d = settled_live(c, "(t4) the click on c0 was not logged on Bram's timeline",
                     lambda d: live_of(d)["timelines"][sel]["nlog"] >= n0 + 2 and live_of(d)["timelines"][sel]["tail"] == ["up", "lmb"]
                     and all(abs(a - b) <= tol for a, b in zip(live_of(d)["world"]["cursor"], (c0["x"], c0["z"]))))
    took = (live_of(d)["timelines"][sel]["nlog"] - n0, time.monotonic() - t0)
    mine = [u["id"] for u in live_of(d)["world"]["units"] if u["owner"] == 1 and u["selected"]]
    assert not mine and unit_of(d, "c0")["selected"] == c0["selected"], \
        f"(t4) a click on Ada's c0 as Bram: Bram's selected {mine}, c0 {c0['selected']} -> {unit_of(d, 'c0')['selected']}"
    c1 = unit_of(d, "c1")
    c.keys("dclick:%d,%d" % frame_client(d, c1["x"], c1["z"]))
    d = settled_live(c, "(t4) a click on Bram's c1 did not select it", lambda d: unit_of(d, "c1")["selected"])
    c1 = unit_of(d, "c1")
    mw, mh = d["map"][0] * 16, d["map"][1] * 16
    goal = (min(max(c1["x"] + 160, 48), mw - 48), min(max(c1["z"] + 96, 48), mh - 48))
    if math.hypot(goal[0] - c1["x"], goal[1] - c1["z"]) < 96:
        goal = (min(max(c1["x"] - 160, 48), mw - 48), min(max(c1["z"] - 96, 48), mh - 48))
    far = math.hypot(goal[0] - c1["x"], goal[1] - c1["z"])
    # the move: a right press at Interface Type 1, a left click at type 0 (tagpu_wikisim.c right_click, left_click)
    c.keys(("drclick:%d,%d" if d["ctx"]["iface"] else "dclick:%d,%d") % frame_client(d, *goal))
    turbo(c, 8)
    try:
        d = wait_dump(c, lambda d: math.hypot(goal[0] - unit_of(d, "c1")["x"], goal[1] - unit_of(d, "c1")["z"]) < far / 2,
                      f"(t4) c1 did not go towards ({goal[0]:.0f}, {goal[1]:.0f})", seconds=90)
    finally:
        turbo(c, 0)
    c1b = unit_of(d, "c1")
    said.append(f"as Bram a click on c0 selected nothing (its release logged on F{sel} {took[1]:.1f} s after it was sent, "
                f"{took[0]} log entries), one on c1 selected it, and a {'right ' if d['ctx']['iface'] else ''}"
                f"click on the ground at ({goal[0]:.0f}, {goal[1]:.0f}) ordered it there: from {far:.0f} to "
                f"{math.hypot(goal[0] - c1b['x'], goal[1] - c1b['z']):.0f} units away")

    # afresh: a Delete in two clicks, and the watched fork deleted through its parent
    d = tk_try_start(c, demo)
    hud_click(c, d, "lanes")
    d = tk_settled(c, "(t4) the bay did not open again", lambda d: len(d["hud_lanes"]) == 3)
    lanes = d["hud_lanes"]
    t0 = d["replay"]["tick"]
    hud_click(c, d, "delete:2")
    d = tk_settled(c, f"(t4) Delete did not arm F{lanes[2]}", lambda d: tk_of(d)["armed"] == lanes[2]
                   and toast_since(d, t0) == f"Click again to delete F{lanes[2]}")
    t0 = d["replay"]["tick"]
    hud_click(c, d, "delete:2")
    d = tk_settled(c, f"(t4) the second Delete did not delete F{lanes[2]}",
                   lambda d: not next(t for t in tk_of(d)["timelines"] if t["id"] == lanes[2])["live"]
                   and toast_since(d, t0) == f"F{lanes[2]} deleted" and len(d["hud_lanes"]) == 2)
    said.append(f"F{lanes[2]}'s Delete armed and then deleted it (lanes {d['hud_lanes']})")
    lanes = d["hud_lanes"]
    hud_click(c, d, "lane:0")
    d = tk_settled(c, f"(t4) lane:0 did not watch F{lanes[0]}", lambda d: tk_of(d)["selected"] == lanes[0])
    hud_click(c, d, "delete:0")
    d = tk_settled(c, f"(t4) Delete did not arm the watched F{lanes[0]}", lambda d: tk_of(d)["armed"] == lanes[0])
    hud_click(c, d, "delete:0")
    d = tk_settled(c, f"(t4) the watched F{lanes[0]} was not deleted through its parent",
                   lambda d: tk_of(d)["selected"] == 0 and not next(t for t in tk_of(d)["timelines"] if t["id"] == lanes[0])["live"])
    said.append(f"the watched F{lanes[0]} deleted: the replay went back to the recording first")
    assert c.gametime() == gt0, f"(t4) GameTime ran under the page: {gt0} -> {c.gametime()}"
    assert c.ring() == ring0, f"(t4) the engine's key ring moved: {ring0} -> {c.ring()}"
    print(f"wiki takeover: (t4) Try it: {'; '.join(said)}; GameTime stood and the key ring stayed equal")
    return fork_line


def takeover_t5(c, fork_line):
    """(t5) the costs: the window closed and opened again (the page's cost counts from its open), Try it on demo 4's
    data with the playhead at the end, the lanes opened and F3's lane pressed -- a switch sought from tick 0 to the
    playhead, the longest -- then Take over there, the snap; each one's demo steps and seconds, the most one fill cost
    the game thread (the target 0.5 ms), and the takeover's time from (t4); Esc, and the render thread's stage HUD cost"""
    c.keys("esc")
    wait_dump(c, lambda d: not d["open"], "(t5) Esc did not close the window")
    d = takeover_open(c)
    demo = TK_TRY[0]
    d = tk_try_start(c, demo)
    d, steps, secs = tk_seek(c, d, d["replay"]["end"])
    said = [f"the seek to {d['replay']['playhead']} in {steps} demo steps, {secs:.1f} s"]
    hud_click(c, d, "lanes")
    d = tk_settled(c, "(t5) the bay did not open", lambda d: len(d["hud_lanes"]) == 3)
    last = d["hud_lanes"][2]
    k0, t0 = d["replay"]["tick"], time.monotonic()
    hud_click(c, d, "lane:2")
    d = tk_settled(c, f"(t5) lane:2 did not switch to F{last}", lambda d: tk_of(d)["selected"] == last)
    said.append(f"the switch to F{last} sought to {d['replay']['playhead']} in {d['replay']['tick'] - k0} demo steps, "
                f"{time.monotonic() - t0:.1f} s")
    k0, t0 = d["replay"]["tick"], time.monotonic()
    hud_click(c, d, "takeover")
    d = tk_settled(c, "(t5) Take over did not open the picker", lambda d: tk_of(d)["pick"] == "open")
    said.append(f"the snap to {tk_of(d)['pickR'] - 1} in {d['replay']['tick'] - k0} demo steps, {time.monotonic() - t0:.1f} s")
    print(f"wiki takeover: (t5) {'; '.join(said)}; the page cost the game thread at most {d['cost_max_ms']:.3f} ms in one "
          f"frame over {d['cost_frames']} frames (the target 0.5 ms); {fork_line.split('wiki: ', 1)[1]}")
    start = c.mark()
    c.keys("esc")
    wait_dump(c, lambda d: not d["open"], "(t5) Esc did not close the window")
    print(f"wiki takeover: (t5) {wait_line(c, start, r'wiki: the stage HUD cost the render thread', '(t5) no stage HUD cost line', 30).split('] ', 1)[-1]}")


def takeover(c, shots, res):
    """(t1)..(t5): Take over a replay, a takeover entry, on the page"""
    held_at(c, HELD_AT)
    d = takeover_open(c)
    takeover_t1(c, d)
    takeover_t2(c, d)
    if shots:
        takeover_t3(c, d, shots, res)
    fork_line = takeover_t4(c)
    takeover_t5(c, fork_line)


# ---- players: a players entry on the page, Players and the camera (players-spec.md 10) ----

PLAYERS = "players"
PL_KEYS = ("pl", "sight", "follow", "tog", "folded", "stat_open", "stat_team", "stat_measure", "npt", "period", "base",
           "team", "cam", "top_side")                   # (p2) the record's players block, but its samples
PL_SWITCHES = ("cursors", "clicks", "selections", "chat", "marks")  # (p4) the Players set's switches, replay.js TOG's names
PL_INERT = ("jump:1", "sight:1", "follow:1", "cursors", "stats", "takeover")   # (p4) pressed on Watching: none acts
PL_EMBLEM = 76                                          # a watching frame's emblems' first column, Wg less this
M0P_FIGS = ("fig-p2-topbar.png", "fig-p5-minimap-sight1.png")   # (p3) M0-P2's top bar and M0-P5's minimap, for the eye
# (p3) the most a pixel of the stats window's plot may differ from the mockup's, a channel's levels: the GPU's coverage
# of a 1.1-unit stroke and the browser's antialiasing round apart by up to 16, while a halo drawn by the mockup alone
# left 21, 167 and 49 pixels of the three shots with a past more than 24 apart, up to 92 (MEASURED 2026-11-02, the
# players lane's stats shots with the window open, 1920 x 1080): a halo, a line or a cross one side lacks fails it
PL_PLOT_LEVELS = 24


def pl_entry():
    return json.loads((TREE / f"art/wiki/entries/{PLAYERS}.json").read_text())


def pl_twin(expr):
    """`expr` evaluated by node with simhost.js as S, replay.js as R and the players entry as E: the mockup's own answer"""
    js = ("const S = require(process.argv[1]), R = require(process.argv[2]), E = require(process.argv[3]);"
          f" console.log(JSON.stringify({expr}));")
    r = subprocess.run(["node", "-e", js, str(TREE / "tools/wiki/mockup/simhost.js"), str(TREE / "tools/wiki/mockup/replay.js"),
                        str(TREE / f"art/wiki/entries/{PLAYERS}.json")], capture_output=True, text=True, timeout=60)
    assert r.returncode == 0, f"node: {r.stderr.strip()[-400:]}"
    return json.loads(r.stdout)


def pl_eye(d, demo, seat, g):
    """The eye seat `seat`'s recorded camera at game tick g gives the drawn frame (frame.js eye): the host's seatcam, less
    half the viewport, held to the map less the viewport, the viewport and the map the dump's"""
    cam = pl_twin(f"S.seatCam(E, E.demos.find(d => d.id === {json.dumps(demo)}), {seat}, {g})")
    assert cam, f"seat {seat} of {demo} has no recorded camera"
    vw, vh = d["view"]["eye"][2:]
    mw, mh = d["map"][0] * 16, d["map"][1] * 16
    return [min(max(cam[0] - vw // 2, 0), max(0, mw - vw)), min(max(cam[1] - vh // 2, 0), max(0, mh - vh))]


def pl_open(c):
    """The wiki opened on Players and the camera, drawn as a watching frame with its stage HUD: picked from the tree"""
    d = c.open_wiki(expect_pause=True)
    d = wait_dump(c, lambda d: d["drawn_open"], "(p1) the page was not drawn")
    return pl_pick(c, d, PLAYERS, "(p1)")


def pl_pick(c, d, entry, what):
    """`entry` picked from the tree: the dump once its game frame is drawn with its stage HUD"""
    key = f"entry:{tree_node(entry)}"
    if d["entry"] != entry:
        c.keys("dclick:%d,%d" % c.centre(c.hit(d, key)))
    return wait_dump(c, lambda d: d["entry"] == entry and page_drawn(d) and d.get("drawn_frame") and d.get("frame_fit")
                     and any(h.get("src") == HIT_HUD for h in d["hits"]) and (entry != PLAYERS or d["frame"].get("pl")),
                     f"{what} the tree did not draw {entry}'s game frame with its stage HUD", seconds=60)


def pl_p1(c, d):
    """(p1) a watching frame with a camera: the frame the entry's screen gives (128 + 16 sw wide, the viewport 16 sw x
    Hg - 64 at least 16 sh deep), its world rect the viewport, the image's clip equal to it and the image the whole map
    at the eye, all as the drawn frame placed them (frame_fit, frame_clip, frame_img); the replay HUD's controls, the
    Players set's switches and every seat's row inside the frame"""
    sw, sh = pl_entry()["screen"]
    f, v = d["frame_fit"], d["view"]
    assert v["screen"] == 1 and f["Wg"] == 128 + 16 * sw and v["eye"][2] == 16 * sw and f["Hg"] == v["eye"][3] + 64 \
        and v["eye"][3] >= 16 * sh, f"(p1) the frame {f['Wg']} x {f['Hg']} with the viewport {v['eye']} is not the " \
                                    f"screen {sw} x {sh}'s"
    R = frame_rects(d)
    snap = lambda x: math.floor(x + 0.5 + 1 / 64)
    X = lambda wx: f["canvas"][0] + snap(f["ox"] + wx * f["s"])
    Z = lambda wz: f["canvas"][1] + snap(f["oz"] + wz * f["s"])
    ex, ez = v["eye"][:2]
    mw, mh = d["map"][0] * 16, d["map"][1] * 16
    img = [X(-ex), Z(-ez), X(mw - ex), Z(mh - ez)]
    near = lambda a, b: all(abs(p - q) <= 1 for p, q in zip(a, b))
    assert near(d["frame_clip"], R["world"]), f"(p1) the image's clip {d['frame_clip']} is not the viewport {R['world']}"
    assert near(d["frame_img"], img), f"(p1) the image {d['frame_img']} is not the map {mw} x {mh} at the eye {img}"
    hud = {h["key"]: h["rect"] for h in d["hits"] if h.get("src") == HIT_HUD}
    want = {"play", "track", "leave", "stats", *PL_SWITCHES, *(f"row:{k}" for k in range(d["frame"]["nseat"]))}
    assert want <= set(hud), f"(p1) the stage HUD lacks {sorted(want - set(hud))}: {sorted(hud)}"
    out = [k for k in want if not (R["frame"][0] <= hud[k][0] and hud[k][2] <= R["frame"][2] and R["frame"][1] <= hud[k][1]
                                   and hud[k][3] <= R["frame"][3])]
    assert not out, f"(p1) stage HUD controls outside the frame {R['frame']}: {out}"
    print(f"wiki players: (p1) a watching frame {f['Wg']} x {f['Hg']} on the screen {sw} x {sh}: the viewport "
          f"{v['eye'][2]} x {v['eye'][3]} at the eye ({ex}, {ez}), the image's clip {d['frame_clip']} the world rect, the "
          f"image {d['frame_img']} the {mw} x {mh} map at the eye; {len(hud)} stage HUD controls, {sorted(want)} among them")


def pl_candidates(d, demos):
    """Every demo tick of each demo of `demos` to its end, through simparity: {demo: [(tick, hash, record), ...]} in
    tick order, each record with its frame view (simparity --frame's `view`)"""
    byid = {dm["id"]: dm for dm in entry_demos(PLAYERS)}
    asks = [(k, t) for k in demos for t in range(1, int(byid[k]["end"]) + 120)]
    got = simparity_frames(d, asks, PLAYERS)
    # each demo answered to its end, its replay stepped to every tick asked (past the demo's end once it is done), and
    # with no seek under way at its end
    last = {k: max(((t, rec) for (q, t), (_, rec) in got.items() if q == k), default=(0, None), key=lambda p: p[0])
            for k in demos}
    short = [k for k in demos if last[k][0] < int(byid[k]["end"]) or last[k][1]["pending"]]
    assert not short, f"(p2) simparity --frame did not answer {short} to their end: " + \
        ", ".join(f"{k} {sum(1 for q in got if q[0] == k)} records, {sum(1 for q, (_, r) in got.items() if q[0] == k and r['pending'])} "
                  f"pending, the last at {last[k][0]}" for k in demos) + \
        f" (layout_src {d['layout_src']}, ctx {d['ctx']})"
    out = {k: [] for k in demos}
    for (k, t), (h, rec) in sorted(got.items(), key=lambda p: p[0][1]):
        if k in out and not any(t == q for q, _, _ in out[k]):
            out[k].append((t, h, rec))
    return {k: v[:-1] for k, v in out.items()}


def pl_sig(rec):
    """A players record's state as the lane picks ticks by: Sight, Follow, the switches and the stats window"""
    return rec["sight"], rec["follow"], rec["tog"], rec["stat_open"], rec["stat_team"], rec["stat_measure"]


def pl_acts(rows):
    """The ticks of `rows` at which a press acts: the players state changes, or the eye moves with no Follow (a Jump)"""
    out = []
    for (_, _, a), (t, _, b) in zip(rows, rows[1:]):
        if pl_sig(a) != pl_sig(b) or (a["follow"] < 0 and b["follow"] < 0 and a["view"]["eye"] != b["view"]["eye"]):
            out.append(t)
    return out


def pl_view_diff(g, w):
    """The fields of the game's players view that differ from frame.js view's (simparity's `view`): the eye, the
    cursors, the clicks, the units drawn with their overlay selection (positions as the f32 the record holds), the
    fog, the minimap's pass"""
    pts = lambda L, n: [tuple(f32(x) for x in p[:2]) + tuple(p[2:n]) for p in L]
    bad = [k for k in ("screen", "eye", "fog") if g[k] != w[k]]
    bad += [k for k, n in (("ocur", 3), ("oclick", 4), ("units", 4)) if pts(g[k], n) != pts(w[k], n)]
    if (g["mini"] is None) != (w["mini"] is None) or (g["mini"] and any(g["mini"][k] != w["mini"][k] for k in g["mini"])):
        bad.append("mini")
    return bad


def pl_record_diff(rec, want):
    """The fields of a players record that differ from replay.js's: record_diff's, the players block, each sample as
    the f32 it is, and the frame's view"""
    bad = record_diff(rec, want) + [k for k in PL_KEYS if rec.get(k) != want.get(k)]
    if [[f32(x) for x in s] for s in rec.get("series", [])] != [[f32(x) for x in s] for s in want.get("series", [])]:
        bad.append("series")
    return bad + [f"view.{k}" for k in pl_view_diff(rec["view"], want["view"])]


def pl_p2(c, d, cand):
    """(p2) every demo paused (tagpu_wiki.pause, under the turbo) at each trip's press, at each tick a press acts, and at
    the first, middle and last tick of each players state the demo reaches with no seek running: the record the game
    thread placed -- FRAME_KEYS, the live block, the bar, the players block, each sample f32 for f32 -- the frame's view
    -- the eye, the overlays, the fog and the minimap's pass -- and the replay's hash, equal replay.js's"""
    ids = [dm["id"] for dm in entry_demos(PLAYERS)]
    turbo(c, 8)
    said, n = [], 0
    try:
        for k in ids:
            rows = [r for r in cand[k] if not r[2]["pending"]]
            press_at = {t for (_, _, a), (t, _, b) in zip(rows, rows[1:]) if b["held"] and not a["held"]}
            runs = {}
            for t, h, rec in rows:
                runs.setdefault(pl_sig(rec), []).append(t)
            at = press_at | set(pl_acts(rows)) | {ts[i] for ts in runs.values() for i in (0, len(ts) // 2, -1)}
            by = {t: (h, rec) for t, h, rec in rows}
            for t in sorted(at):
                h, want = by[t]
                g = paused_at(c, PLAYERS, ids.index(k) + 1, k, t, "(p2)")
                assert g.get("view"), f"(p2) {k}@{t}: the dump carries no players view"
                rec = {**g["frame"], "view": g["view"]}
                bad = pl_record_diff(rec, want)
                assert not bad, f"(p2) {k}@{t}: the record's {bad} differ: game " \
                                f"{[rec.get(f.split('.')[0]) if not f.startswith('view.') else g['view'].get(f[5:]) for f in bad]}"[:900] + \
                                f", replay.js {[want.get(f.split('.')[0]) if not f.startswith('view.') else want['view'].get(f[5:]) for f in bad]}"[:900]
                assert g["hash"] == h, f"(p2) {k}@{t}: the replay's hash {g['hash']}, replay.js's {h}"
                n += 1
            said.append(f"{k} at {len(at)} ticks over {len(runs)} states")
    finally:
        turbo(c, 0)
    print(f"wiki players: (p2) {n} paused frames, {'; '.join(said)}: each record's {', '.join(FRAME_KEYS + LIVE_KEYS + PL_KEYS)}, "
          f"bar, sim and samples, the view's eye, cursors, clicks, units, fog and minimap pass, and the replay's hash equal "
          f"replay.js's")


def pl_shots(cand):
    """(p3) the demo ticks to shoot, each with what it shows, all read from simparity's records: Jump's two acts;
    Follow's two and the middle of its run; Sight's two, w1's death under it (Bram's units drawn one fewer), the tick
    its vision goes (the most blocks gone dark at once after it), the first pass after that (the minimap's bits
    change) with Ada's commander a dot and not drawn -- a radar contact -- and every caption of the demo while it is
    one; the overlays' tick before the first switch, each tick Bram's first click is ringed, and each switch's act; and
    each act of the stats window. [(demo, tick, what)]"""
    out = []
    ok = lambda k: [r for r in cand[k] if not r[2]["pending"]]
    rows = ok("jump")
    out += [("jump", t, "jump") for t in pl_acts(rows)]
    rows = ok("follow")
    acts = pl_acts(rows)
    on = [t for t, _, r in rows if r["follow"] >= 0]
    out += [("follow", acts[0], "follow"), ("follow", on[len(on) // 2], "following"), ("follow", acts[-1], "free cam")]
    rows = ok("sight")
    acts = pl_acts(rows)
    pairs = list(zip(rows, rows[1:]))
    under = [(a, b) for a, b in pairs if a[2]["sight"] == 1 and b[2]["sight"] == 1]
    seen = lambda r: sum(1 for u in r["view"]["units"] if u[2] == 1)
    death = next(b[0] for a, b in under if seen(b[2]) < seen(a[2]))
    dark = lambda a, b: a[2]["view"]["fog"].count("0") - b[2]["view"]["fog"].count("0")
    gone = max((p for p in under if p[1][0] > death), key=lambda p: dark(*p))[1][0]

    def radar(r):
        mine = {(math.trunc(u[0]), math.trunc(u[1])) for u in r["view"]["units"] if u[2] == 0}
        return any(q[2] == 0 and (q[0], q[1]) not in mine for q in r["view"]["mini"]["dots"])
    dot = next(b[0] for a, b in under if b[0] > gone and a[2]["view"]["mini"]["lit"] != b[2]["view"]["mini"]["lit"])
    assert radar(next(r for t, _, r in rows if t == dot)), f"(p3) sight: the pass at {dot} makes no radar dot of Ada's"
    out += [("sight", acts[0], "sight on Bram"), ("sight", death, "w1's death vision"), ("sight", gone, "the vision gone"),
            ("sight", dot, "c0 a radar dot")]
    caps = [ev["at"] for ev in next(dm for dm in entry_demos(PLAYERS) if dm["id"] == "sight")["inputs"] if "caption" in ev]
    hold = pl_hold(rows, "sight")
    out += [("sight", a + hold, "the radar caption") for a in caps if dot < a + hold < acts[-1]]
    out += [("sight", acts[-1], "the full map")]
    rows = ok("overlays")
    acts = pl_acts(rows)
    first = next(q for _, _, r in rows for q in r["view"]["oclick"] if q[2] == 1)
    ring = [t for t, _, r in rows if any(q[:3] == first[:3] for q in r["view"]["oclick"])]
    out += [("overlays", acts[0] - 1, "every overlay on")]
    out += [("overlays", t, "Bram's first click ringed") for t in ring]
    out += [("overlays", t, "a switch") for t in acts]
    rows = ok("stats")
    out += [("stats", t, "the stats window") for t in pl_acts(rows)]
    return out


def pl_hold(rows, demo):
    """The demo ticks the walk holds the clock: the first trip's start less its `at` in players.json (the record's
    viewer's cursor leaves the rest point at the trip's start)"""
    first = next(ev for ev in next(dm for dm in entry_demos(PLAYERS) if dm["id"] == demo)["inputs"] if "hud" in ev)
    t = next(t for t, _, r in rows if r["cur"]["to"])
    return t - first["at"]


def pl_beside(game_png, d, path):
    """The game frame's top bar and its column's minimap beside M0-P2's top bar and M0-P5's minimap under Sight, each
    scaled to one width, for the eye: different screens, so nothing is measured"""
    from PIL import Image
    src = data_root() / "wiki-replay" / "m0p-shots"
    figs = [src / n for n in M0P_FIGS]
    if not all(p.exists() for p in figs):
        print(f"wiki players: (p3) no M0-P figure at {src}: the frame is not put beside them")
        return
    R, f = frame_rects(d), d["frame_fit"]
    g = Image.open(game_png).convert("RGB")
    col = R["column"]
    mini = (col[0], col[1], col[2], col[1] + round(160 * f["s"]))
    rows = [g.crop(tuple(R["top"])), Image.open(figs[0]).convert("RGB"), g.crop(mini), Image.open(figs[1]).convert("RGB")]
    W = 1024
    rows = [r.resize((W, max(1, round(r.height * W / r.width))), Image.NEAREST) for r in rows]
    out = Image.new("RGB", (W, sum(r.height + 4 for r in rows)), (255, 0, 255))
    y = 0
    for r in rows:
        out.paste(r, (0, y))
        y += r.height + 4
    out.save(path)
    print(f"wiki players: (p3) the top bar and the minimap beside M0-P's (game, M0-P2, game, M0-P5) in {path}")


def pl_plot(g, m, chart, ptr, at, what):
    """The stats window's plot (mockup_shot's chart: its lines, their halos and crosses, the grid and the playhead)
    held to the mockup's: no pixel more than PL_PLOT_LEVELS apart, except under the game's pointer at `ptr` (the dump's,
    the client point of the last move the wiki took) and the frame's viewer cursor at `at` (the mockup's), each the
    box any cursor frame drawn with its hotspot there can cover (tools/wiki/mockup/gfx/cursors.json)"""
    import numpy as np
    assert chart, f"{what}: the mockup drew no chart with the stats window open"
    x0, y0, x1, y1 = (math.floor(v) if k < 2 else math.ceil(v) for k, v in enumerate(chart["plot"]))
    A, B = g[y0:y1, x0:x1, :3].astype(int), m[y0:y1, x0:x1, :3].astype(int)
    assert A.size and A.shape == B.shape, f"{what}: the plot {chart['plot']} is empty"
    dif = np.abs(A - B).max(axis=2)
    fr = json.loads((TREE / "tools/wiki/mockup/gfx/cursors.json").read_text())["frames"]
    e = max(max(f["w"], f["h"]) for f in fr) + 1
    for q in (ptr, at):
        if q and q[0] >= 0:
            qx, qy = round(q[0]), round(q[1])
            dif[max(0, qy - e - y0):max(0, qy + e - y0), max(0, qx - e - x0):max(0, qx + e - x0)] = 0
    bad = np.argwhere(dif > PL_PLOT_LEVELS)
    assert not len(bad), f"{what}: {len(bad)} pixels of the stats window's plot {[x0, y0, x1, y1]} differ from the mockup's " \
                         f"by more than {PL_PLOT_LEVELS} (up to {int(dif.max())}), first at {[(int(x) + x0, int(y) + y0) for y, x in bad[:6]]}"
    return f"its plot {dif.size} px within {PL_PLOT_LEVELS} (up to {int(dif.max())})"


def pl_p3(c, shots, res, cand):
    """(p3) each tick of pl_shots held (tagpu_wiki.shot) and the presented frame grabbed, the mockup's at the same state
    beside it: the column (its minimap, dots and camera box included) and both bars pixel-equal -- the top bar in the
    viewed seat's side's art under Sight -- the stats window's plot within PL_PLOT_LEVELS (pl_plot), the emblems, the
    stats window and the world measured; the record says what each shows. Sight's radar dot also beside M0-P's
    captures"""
    shots.mkdir(parents=True, exist_ok=True)
    ids = [dm["id"] for dm in entry_demos(PLAYERS)]
    by = {(k, t): rec for k in cand for t, _, rec in cand[k]}
    todo = pl_shots(cand)
    for demo, tick, what in todo:
        want = by[(demo, tick)]
        d = rewind_shot(c, ids.index(demo) + 1, demo, tick, PLAYERS)
        r, v = d["frame"], d["view"]
        bad = [k for k in ("sight", "follow", "tog", "stat_open", "stat_team", "stat_measure", "top_side") if r[k] != want[k]]
        bad += ["view.eye"] if v["eye"] != want["view"]["eye"] else []
        assert not bad, f"(p3) {demo}@{tick} ({what}): the frame shot is not replay.js's at that tick: {bad}"
        if r["sight"] >= 0:
            assert r["top_side"] == want["top_side"] and v["mini"], f"(p3) {demo}@{tick}: Sight drew no minimap pass"
        base = shots / f"{res}-{PLAYERS}-{demo}-t{tick}"
        grab(c, base.with_suffix(".game.png"))
        base.with_suffix(".frame.json").write_text(json.dumps({"frame_fit": d["frame_fit"], "rects": frame_rects(d), "record": r,
                                                               "view": v, "hud": [h for h in d["hits"] if h.get("src") == HIT_HUD]}))
        mk = {}
        at = mockup_shot({"res": [int(x) for x in res.split("x")], "entry": PLAYERS, "demo_n": ids.index(demo), "tick": tick,
                          "mod": "stock", "look": "game"}, base.with_suffix(".mockup.png"), mk)
        g, m = png_rgba(base.with_suffix(".game.png")), png_rgba(base.with_suffix(".mockup.png"))
        R, f = frame_rects(d), d["frame_fit"]
        hud = [h["rect"] for h in d["hits"] if h.get("src") == HIT_HUD]
        if at:
            hud.append([round(at[0]) - 64, round(at[1]) - 64, round(at[0]) + 64, round(at[1]) + 64])
        # the open stats window with its drop shadow (layout.json window.shadow: its offset down and its blur), which
        # reaches 3 sigma, 1.5 blurs, past the box (tagpu_huddraw.c HOPF_DROP) and lies over the column's right edge:
        # each renderer blurs it its own way, so it is measured with the window, not held to the column's equality
        win = next((h["rect"] for h in d["hits"] if h.get("src") == HIT_HUD and h["key"] == "window"), None)
        if r["stat_open"] and win:
            dy, blur = json.loads((TREE / "art/hud/layout.json").read_text())["window"]["shadow"][:2]
            u = f["Hg"] * f["s"] / 720
            e = math.ceil(1.5 * blur * u)
            win = [win[0] - e, win[1] - e, win[2] + e, win[3] + e + math.ceil(dy * u)]
            hud.append(win)
        cx, s_, ox = f["canvas"][0], f["s"], f["ox"]
        emb = [cx + math.floor(ox + (f["Wg"] - 128 - k) * s_ + 0.5 + 1 / 64) for k in (PL_EMBLEM, 16)]
        said = []
        for part, tex in (("column", (128, f["Hg"])), ("top", (f["Wg"] - 128, 32)), ("bottom", (f["Wg"] - 128, 32))):
            n, of, mx = region_diff(g, m, R[part], tex, emb if part == "top" else None, hud)
            assert of > 0, f"(p3) {demo}@{tick}: the {part} rect {R[part]} is empty"
            assert n == 0, f"(p3) {demo}@{tick} ({what}): {n} of {of} pixels of the {part} differ from the mockup's (up to {mx})"
            said.append(f"{part} {of} px equal")
        n, of, mx = region_diff(g, m, [emb[0], R["top"][1], emb[1], R["top"][3]])
        said.append(f"the emblems {n} of {of} px differ (up to {mx})")
        if r["stat_open"] and win:
            n, of, mx = region_diff(g, m, win)
            said.append(f"the stats window and its shadow {n} of {of} px differ (up to {mx})")
            said.append(pl_plot(g, m, mk.get("chart"), d["ptr"], at, f"(p3) {demo}@{tick} ({what})"))
        n, of, mx = region_diff(g, m, R["world"])
        said.append(f"world and HUD {n} of {of} px differ (up to {mx})")
        print(f"wiki players: (p3) {demo} at tick {tick}, game {r['playhead']} ({what}: eye {v['eye'][:2]}, sight {r['sight']}, "
              f"follow {r['follow']}, tog {r['tog']}, stats {r['stat_open']}/{r['stat_measure']}/{r['stat_team']}, top_side "
              f"{r['top_side']}, {len(v['ocur'])} cursors, {len(v['oclick'])} clicks, {sum(u[3] for u in v['units'])} selected, "
              f"{len(v['units'])} units, {len(v['mini']['dots']) if v['mini'] else 0} dots): {'; '.join(said)}")
        if what == "c0 a radar dot":
            pl_beside(base.with_suffix(".game.png"), d, base.with_suffix(".m0p.png"))
    print(f"wiki players: (p3) {len(todo)} frames grabbed to {shots}")


def pl_settled(c, what, pred=lambda d: True, seconds=60):
    """The dump once the players replay runs no seek, its walk is over, the frame drawn is the running replay's, and
    `pred` holds"""
    return wait_dump(c, lambda d: d.get("replay") and d["replay"]["target"] < 0 and d["replay"]["walked"] >= d["replay"]["end"]
                     and d.get("drawn_frame") and d["frame"].get("pl") and d.get("view") and pred(d), what, seconds=seconds)


def pl_try_start(c, demo):
    """Try it afresh on `demo`'s data, its walk over, paused: the dump"""
    ids = [dm["id"] for dm in entry_demos(PLAYERS)]
    d = c.dump()
    press(c, d, f"demo:{ids.index(demo)}")
    d = wait_dump(c, lambda d: d["demo"] == demo and not d["try"], f"(p4) demo:{ids.index(demo)} did not pick {demo}")
    press(c, d, "try")
    d = pl_settled(c, "(p4) Try it did not start the replay for the player",
                   lambda d: d["try"] and d["replay"]["try"] and any(h.get("src") == HIT_HUD for h in d["hits"]))
    if not d["replay"]["paused"]:
        hud_click(c, d, "play")
        d = pl_settled(c, "(p4) play did not pause the replay", lambda d: d["replay"]["paused"])
    return d


def pl_row(c, d, k, settled):
    """The pointer brought onto row k of the players column: the dump once the frame drawn lays out its hover strip"""
    c.keys("dmove:%d,%d" % c.centre(hit_of(d, f"row:{k}", HIT_HUD)))
    return settled(f"row {k} hovered did not draw its strip",
                   lambda d: any(h["key"] == f"jump:{k}" and h.get("src") == HIT_HUD for h in d["hits"]))


def pl_rates(rec, k):
    """Whether the record's bar rates are seat k's, the f32 of each, or the watcher's zeros for k -1"""
    want = [0, 0, 0, 0] if k < 0 else [rec["seat"][k][f] for f in ("ei", "eo", "mi", "mo")]
    return [f32(rec["bar"][f]) for f in ("ei", "eo", "mi", "mo")] == [f32(x) for x in want]


def pl_inert(c, d):
    """(p4) on Watching, Try it, the Players set and Take over inert (OQ-B A; takeover-spec QD): each of PL_INERT the
    HUD draws -- a row's strip with the pointer on it -- pressed and let go on the stage HUD, the press machine holding
    it in between (the dump's press_held, the proof the press was the replay's), and after it the record the same:
    no players block, no view, no Take over block, the playhead, the pause and the toast as they were"""
    d = pl_pick(c, d, WATCH, "(p4)")
    press(c, d, "demo:0")
    d = wait_dump(c, lambda d: d["demo"] == WATCH_DEMOS[0] and not d["try"], "(p4) demo:0 did not pick Watching's first demo")
    press(c, d, "try")

    def settled(what, pred=lambda d: True):
        return wait_dump(c, lambda d: d.get("replay") and d["replay"]["target"] < 0 and d["replay"]["walked"] >= d["replay"]["end"]
                         and d.get("drawn_frame") and d["try"] and d["replay"]["try"] and pred(d), f"(p4) Watching: {what}", seconds=60)
    d = settled("Try it did not start")
    if not d["replay"]["paused"]:
        hud_click(c, d, "play")
        d = settled("play did not pause", lambda d: d["replay"]["paused"])
    d = pl_row(c, d, 1, settled)
    keep = lambda d: (d["frame"]["playhead"], d["replay"]["paused"], d["replay"]["toast_at"], d["replay"]["toast_said"],
                      d["frame"]["tk"], d["frame"]["pick"])
    k0, said = keep(d), []
    for key in PL_INERT:
        h = next((h["rect"] for h in d["hits"] if h.get("src") == HIT_HUD and h["key"] == key), None)
        if not h:
            said.append(f"{key} not drawn")
            continue
        x, y = c.centre(h)
        c.keys(f"ddown:{x},{y}")
        settled(f"{key} was not held", lambda d: d["replay"]["press_held"] == key)
        c.keys(f"dup:{x},{y}")
        d = settled(f"{key}'s release was not taken", lambda d: not d["replay"]["press_held"])
        assert not d["frame"].get("pl") and not d.get("view") and keep(d) == k0, \
            f"(p4) Watching: {key} acted: pl {d['frame'].get('pl')}, view {bool(d.get('view'))}, {keep(d)} not {k0}"
        said.append(f"{key} held and let go, nothing changed")
    print(f"wiki players: (p4) Watching's Try it: {'; '.join(said)}")
    return d


def pl_p4(c, d):
    """(p4) Try it on demo jump's data through device clicks, each read back through the dump's record and view: Jump on
    Bram's row and on Ada's (the row hovered by `dmove:` first), Follow on Bram's with the replay playing and Follow
    again (Free cam), then paused: Sight on Bram, on Ada, on Bram again -- the bar's rates each viewed seat's at once,
    the top bar's side his, the fog and the minimap his pass -- and once more (the full map); each switch off and on;
    the stats window opened, a chip, the team split, closed. GameTime stands and the key ring's indices stay equal.
    Before it, on Watching, the same controls are inert (pl_inert)."""
    gt0, ring0 = c.gametime(), c.ring()
    d = pl_inert(c, d)
    d = pl_pick(c, d, PLAYERS, "(p4)")
    demo = entry_demos(PLAYERS)[0]["id"]
    d = pl_try_start(c, demo)
    said = [f"Try it on {demo}'s data, paused at {d['replay']['game_tick']}"]

    def settled(what, pred=lambda d: True, seconds=60):
        return pl_settled(c, f"(p4) {what}", pred, seconds)

    def press_on(d, k, key, pred, what):
        d = pl_row(c, d, k, settled)
        hud_click(c, d, f"{key}:{k}")
        return settled(what, pred)
    for k in (1, 0):
        g = d["replay"]["game_tick"]
        eye = pl_eye(d, demo, k, g)
        d = press_on(d, k, "jump", lambda d: d["view"]["eye"][:2] == eye and d["frame"]["follow"] == -1,
                     f"Jump on row {k} did not put the eye at {eye}")
        said.append(f"Jump on row {k} put the eye at {eye}")
    d = press_on(d, 1, "follow", lambda d: d["frame"]["follow"] == 1, "Follow on Bram's row did not follow")
    hud_click(c, d, "play")
    # played on until Bram's camera is gliding (players.json: his glide from 220 over 240), so the eye has moved
    g0 = d["replay"]["game_tick"]
    glide = pl_twin("E.demos[0].game.inputs.filter(i => i.camera && i.seat === 1).map(i => [i.at, i.over])")
    assert glide, "(p4) players.json records no camera glide of Bram's"
    gt = max(g0 + 60, glide[0][0] + glide[0][1] // 2)
    d = settled(f"Follow: the replay did not play to {gt} with the eye on Bram's camera",
                lambda d: not d["replay"]["paused"] and d["replay"]["game_tick"] >= gt, seconds=120)
    hud_click(c, d, "play")
    d = settled("play did not pause", lambda d: d["replay"]["paused"])
    g1 = d["replay"]["game_tick"]
    eye = pl_eye(d, demo, 1, g1)
    assert d["view"]["eye"][:2] == eye, f"(p4) following Bram at {g1}: the eye {d['view']['eye'][:2]}, his camera's {eye}"
    said.append(f"Follow on Bram's row kept the eye on his camera from {g0} to {g1} ({eye})")
    d = press_on(d, 1, "follow", lambda d: d["frame"]["follow"] == -1, "Follow again did not free the camera")
    free = d["view"]["eye"][:2]
    hud_click(c, d, "play")
    d = settled("Free cam: the replay did not play 60 ticks", lambda d: d["replay"]["game_tick"] >= g1 + 60)
    g2 = d["replay"]["game_tick"]
    assert d["view"]["eye"][:2] == free, f"(p4) Free cam: the eye moved from {free} to {d['view']['eye'][:2]} by {g2}"
    said.append(f"Follow again stopped it: the eye stayed at {free} from {g1} to {g2} while Bram's camera went to "
                f"{pl_eye(d, demo, 1, g2)}")
    hud_click(c, d, "play")
    d = settled("play did not pause", lambda d: d["replay"]["paused"])
    side = d["frame"]["side"]
    for k in (1, 0, 1):
        d = press_on(d, k, "sight", lambda d: d["frame"]["sight"] == k, f"Sight on row {k} did not view seat {k}")
        r = d["frame"]
        assert pl_rates(r, k), f"(p4) Sight on seat {k}, paused: the bar's rates {r['bar']} are not seat {k}'s {r['seat'][k]}"
        assert d["view"]["mini"] and "1" in d["view"]["fog"], f"(p4) Sight on seat {k}: no minimap pass or no fog"
        assert (r["top_side"] != side) == (k == 1), f"(p4) Sight on seat {k}: the top bar's side {r['top_side']}, the load's {side}"
        said.append(f"Sight on row {k}: the rates seat {k}'s at once ({r['bar']['ei']:g} -{r['bar']['eo']:g}), top_side "
                    f"{r['top_side']}")
    d = press_on(d, 1, "sight", lambda d: d["frame"]["sight"] == -1, "Sight again did not give the full map")
    assert pl_rates(d["frame"], -1) and d["view"]["mini"] is None and "1" not in d["view"]["fog"], \
        f"(p4) the full map: bar {d['frame']['bar']}, mini {d['view']['mini']}"
    said.append("Sight again: the full map, the rates 0")
    tog = pl_twin("R.TOG")
    for name in PL_SWITCHES:
        bit = tog[name]
        for on in (0, 1):
            hud_click(c, d, name)
            d = settled(f"{name} did not turn {'on' if on else 'off'}", lambda d: bool(d["frame"]["tog"] & bit) == bool(on))
            v = d["view"]
            if not on and name == "cursors":
                assert not v["ocur"], f"(p4) cursors off: {v['ocur']}"
            if not on and name == "clicks":
                assert not v["oclick"], f"(p4) clicks off: {v['oclick']}"
            if not on and name == "selections":
                assert not any(u[3] for u in v["units"]), "(p4) selections off: a unit's selection drawn"
    said.append(f"each of {', '.join(PL_SWITCHES)} off and on")
    measures = pl_twin("R.MEASURES")
    hud_click(c, d, "stats")
    d = settled("stats did not open the window", lambda d: d["frame"]["stat_open"]
                and any(h["key"] == "chip:army" for h in d["hits"] if h.get("src") == HIT_HUD))
    hud_click(c, d, "chip:army")
    d = settled("chip:army did not chart the army", lambda d: d["frame"]["stat_measure"] == measures.index("army"))
    hud_click(c, d, "chip:team")
    d = settled("chip:team did not split by teams", lambda d: d["frame"]["stat_team"])
    hud_click(c, d, "close")
    d = settled("close did not close the window", lambda d: not d["frame"]["stat_open"])
    said.append("stats opened the window, army and team charted, close closed it")
    assert c.gametime() == gt0, f"(p4) GameTime ran under the page: {gt0} -> {c.gametime()}"
    assert c.ring() == ring0, f"(p4) the engine's key ring moved: {ring0} -> {c.ring()}"
    print(f"wiki players: (p4) Try it: {'; '.join(said)}; GameTime stood and the key ring stayed equal")


def pl_p5(c):
    """(p5) the costs: the window closed and opened again (the page's cost counts from its open), Try it on demo
    sight's data, the track clicked at its end, Sight on Bram and the stats window open: the seek's demo steps and
    seconds, the most one fill cost the game thread (the target 0.5 ms); Esc, and the render thread's stage HUD cost,
    the stats window drawn, from the log"""
    c.keys("esc")
    wait_dump(c, lambda d: not d["open"], "(p5) Esc did not close the window")
    d = pl_open(c)
    d = pl_try_start(c, "sight")
    x0, x1, _ = d["hud_run"]
    tr = hit_of(d, "track", HIT_HUD)
    k0, t0 = d["replay"]["tick"], time.monotonic()
    c.keys("dclick:%d,%d" % (x1 - 1, (tr[1] + tr[3]) // 2))
    d = pl_settled(c, "(p5) the seek to the end did not finish", lambda d: d["replay"]["game_tick"] >= d["replay"]["end"] - 30)
    said = [f"the seek to {d['replay']['game_tick']} in {d['replay']['tick'] - k0} demo steps, {time.monotonic() - t0:.1f} s"]
    d = pl_row(c, d, 1, lambda what, pred: pl_settled(c, f"(p5) {what}", pred))
    hud_click(c, d, "sight:1")
    d = pl_settled(c, "(p5) Sight on Bram did not view him", lambda d: d["frame"]["sight"] == 1)
    hud_click(c, d, "stats")
    d = pl_settled(c, "(p5) stats did not open the window", lambda d: d["frame"]["stat_open"])
    print(f"wiki players: (p5) {'; '.join(said)}; Sight on Bram and the stats window open; the page cost the game thread "
          f"at most {d['cost_max_ms']:.3f} ms in one frame over {d['cost_frames']} frames (the target 0.5 ms)")
    start = c.mark()
    c.keys("esc")
    wait_dump(c, lambda d: not d["open"], "(p5) Esc did not close the window")
    print(f"wiki players: (p5) {wait_line(c, start, r'wiki: the stage HUD cost the render thread', '(p5) no stage HUD cost line', 30).split('] ', 1)[-1]}")


def players(c, shots, res):
    """(p1)..(p5): Players and the camera, a players entry, on the page"""
    held_at(c, HELD_AT)
    d = pl_open(c)
    pl_p1(c, d)
    cand = pl_candidates(d, [dm["id"] for dm in entry_demos(PLAYERS)])
    pl_p2(c, d, cand)
    if shots:
        pl_p3(c, shots, res, cand)
    pl_p4(c, c.dump())
    pl_p5(c)


def hud(c):
    return json.loads(tacli("hud", c.name, "show", "--json", timeout=180))


def rewind_state(c):
    return hud(c)["state"]["rw"]["state"]


def recorded(c):
    held_at(c, HELD_AT)
    d = c.dump()
    h = hud(c)
    ctl = {k["key"]: k["r"] for k in h["hits"]["at"]}
    assert "rewind" in ctl, f"(r) no rewind button in a recorded skirmish: {sorted(ctl)}"
    K = d["viewport"][3] / d["game"][1]
    w, rw = c.hit(d, "wiki"), ctl["rewind"]
    assert abs((rw[0] - w[2]) - round(3 * K)) <= 1 and abs(w[1] - rw[1]) <= 1 \
        and abs((w[2] - w[0]) - (rw[2] - rw[0])) <= 1, \
        f"(r) the wiki button {w} is not 3 bar pixels left of the rewind button {rw}"
    tacli("hud", c.name, "click", "rewind", timeout=180)
    c.until(lambda: rewind_state(c) == "open", "(r) the rewind button did not open the rewind", seconds=120)
    d = c.dump()
    start = c.mark()
    c.keys("dclick:%d,%d" % c.centre(c.hit(d, "wiki")))
    c.until(lambda: c.found(start, r"wiki: not opened - a rewind holds the pause"),
            "(r) no `wiki: not opened - a rewind holds the pause` line", seconds=30)
    d = c.dump()
    assert not d["open"] and not d["holds"], f"(r) the wiki opened over an open rewind: {d}"
    tacli("hud", c.name, "click", "rewind", timeout=180)
    c.until(lambda: rewind_state(c) == "idle", "(r) the rewind button did not close the rewind", seconds=120)
    c.until(lambda: c.runs(1.0), "(r) the game does not run after the rewind closed", seconds=120)
    d = c.open_wiki(expect_pause=True)
    c.once(not c.runs(2.0), "(r) GameTime ran with the window open")
    c.keys("esc")
    d = c.dump()
    assert not d["open"] and not d["paused"], f"(r) Esc did not close the wiki: {d}"
    c.once(c.runs(2.0), "(r) GameTime stands after the close")
    print(f"wiki recorded: (r) the wiki button {w}, the rewind button {rw}; each opens what it should, "
          "and the wiki does not open over an open rewind")


def asset(c):
    """(a1)..(a3): the 3D asset load in the game, against the same load run natively."""
    sys.path.insert(0, str(TREE / "tools/wiki"))
    import assetcheck
    held_at(c, HELD_AT)
    gamedir = tacli_api().Instance(c.name).gamedir
    out, ask = gamedir / "tagpu_wiki3d.json", gamedir / "tagpu_wiki3d.dump"
    out.unlink(missing_ok=True)
    start = c.mark()
    c.open_wiki(expect_pause=True)
    ask.write_text("")
    end = time.monotonic() + 60
    while not out.exists():
        assert time.monotonic() < end, "(a1) no tagpu_wiki3d.json within 60 s of the open"
        time.sleep(0.5)
    game = json.loads(out.read_text())
    line = c.found(start, r"wiki3d: loaded in")
    assert line, "(a1) no `wiki3d: loaded in` line"
    m = re.search(r"loaded in ([\d.]+) ms - arena (\d+) bytes", line)
    print(f"wiki asset: (a1) the game's load: {line.split('wiki3d: ', 1)[1]}")
    c.keys("esc")
    wait_dump(c, lambda d: not d["open"], "(a1) Esc did not close the window")

    assetcheck.build()
    mounts = gamedir / "tagpu_wiki3d.mounts"
    mounts.write_text("".join(f"{x['archive']}\n" for x in game["mounts"]))
    try:
        native, log = assetcheck.run_load(gamedir, assetcheck.pak_of_tree(), mounts, None, game["language"])
    finally:
        mounts.unlink(missing_ok=True)
    bad = assetcheck.diff(game, native, exact=True)
    assert not bad, f"(a2) the game's report and the native load differ in {len(bad)} place(s): {bad[:8]}"
    print(f"wiki asset: (a2) the game's report equals the native load over the instance's {len(game['mounts'])} "
          f"mounts: {sum(s['ok'] for s in game['stages'])} of {len(game['stages'])} grounds, "
          f"{sum(u['ok'] for u in game['units'])} of {len(game['units'])} unit types; native {log.splitlines()[-1]}")
    assert all(s["ok"] for s in game["stages"]) and all(u["ok"] for u in game["units"]), \
        "(a3) a ground or a unit type did not resolve on the retail setup"
    print(f"wiki asset: (a3) every ground and unit type resolved; the game's load took {m.group(1)} ms, "
          f"its arena {int(m.group(2))} bytes")


def launched(instance, mode, res):
    """The instance on the scenario with the launch's hold, under the run lock; the callable that
    stops it and puts its levers back."""
    hold_instance(f"wiki_regression {mode} on {instance}", instance, suite="wiki")
    gamedir = tacli_api().Instance(instance).gamedir
    levers = {"tagpu_hold.on": True, "tagpu_recorder.off": mode != "recorded"}
    had = {n: (gamedir / n).exists() for n in levers}
    for n, want in levers.items():
        if want:
            (gamedir / n).write_text("")
        else:
            (gamedir / n).unlink(missing_ok=True)
    tacli("scenario", "load", instance, SCENARIO, "--defaults", "--res", res, timeout=900)

    def stop():
        try:
            tacli("stop", instance, timeout=300)
        finally:
            for n in levers:
                if had[n]:
                    (gamedir / n).write_text("")
                else:
                    (gamedir / n).unlink(missing_ok=True)
    return stop


def techtree(c, shots, res):
    """(tt1)..(tt7): the Tech tree entry (tagpu_wikitech.h), the tree's stage driven through its hit map and read back
    through the state dump's `tech`: the camera the frame drew, the canvas, and each card's client point."""
    held_at(c, HELD_AT)
    if shots:
        shots.mkdir(parents=True, exist_ok=True)
    c.open_wiki(expect_pause=True)
    # (tt1) the open lands on the tree's first entry, its tree drawn fitted, nothing picked, and its row's controls
    d = wait_dump(c, lambda d: d["entry"] == TECHTREE and page_drawn(d) and d["tech"]["drawn"], "(tt1) the tree was not drawn",
                  seconds=120)
    t = d["tech"]
    assert t["on"] and t["fit"] and t["sel"] == -1 and t["n"] > 0 and t["cards"] > 1 and len(t["cards_at"]) == t["cards"], \
        f"(tt1) the tree's state: {json.dumps({k: v for k, v in t.items() if k != 'cards_at'})}"
    for k in ("fit", "zout", "zin", "links", "about", "stage"):
        c.hit(d, k)
    for k in ("play", "replay", "x1", "x2", "try"):
        assert not [h for h in d["hits"] if h["key"] == k], f"(tt1) the tree's row draws the demo control {k}"
    fit_cam, cv0 = t["cam"], t["cv"]
    print(f"wiki techtree: (tt1) open on {TECHTREE}: side {t['side']}, {t['n']} units on {t['cards']} cards, fitted at "
          f"z {fit_cam[0]:.4f} in a {cv0[2]:.0f}x{cv0[3]:.0f} canvas")
    trees = []                                      # the tree's shots for tools/wiki/treecheck.py (tree.json)
    if shots:
        time.sleep(2.0)                             # the sheet's bands: a few frames
        grab(c, shots / f"techtree-{res}-fit.png")
        trees.append({"file": f"techtree-{res}-fit.png", "res": res, "cv": t["cv"], "cam": t["cam"], "links": 0})

    # (tt2) a click on a card picks its unit: the second card, the commander's first builder
    k, x, y = t["cards_at"][1]
    c.keys(f"dclick:{round(x)},{round(y)}")
    d = wait_dump(c, lambda d: d["tech"]["sel"] == k, f"(tt2) a click on card {k} at {x:.0f},{y:.0f} did not pick it")
    name = d["tech"]["sel_name"]
    print(f"wiki techtree: (tt2) a click on the second card picked {name} (order {k})")
    if shots:
        grab(c, shots / f"techtree-{res}-picked.png")

    # (tt3) a drag moves the camera by what the pointer moved over the zoom, and picks nothing -- and sends the tree's
    # instances to the device not once: a pan moves the copy the device holds (tagpu_vk_hud.c, THE TECH TREE ON THE DEVICE)
    # the frame drawn with the pick, from the device's copy: what the render thread drew, not what the game thread asked
    d = wait_dump(c, lambda d: d["tech"]["dsel"] == k and d["tech"]["dev"] and d["tech"]["sel"] == k,
                  "(tt3) the pick's tree was not drawn from the device")
    sent0 = d["tech"]["sent"]
    z, x0, y0 = d["tech"]["cam"]
    sx, sy = round(cv0[0] + cv0[2] / 2), round(cv0[1] + cv0[3] / 2)
    c.keys(f"ddown:{sx},{sy}", f"dmove:{sx + 60},{sy + 20}", f"dmove:{sx + 120},{sy + 40}", f"dup:{sx + 120},{sy + 40}")
    want = (x0 - 120 / z, y0 - 40 / z)
    d = wait_dump(c, lambda d: not d["tech"]["fit"] and abs(d["tech"]["cam"][1] - want[0]) < 1e-3 and
                  abs(d["tech"]["cam"][2] - want[1]) < 1e-3, f"(tt3) a drag of 120,40 did not move the camera to {want}")
    assert d["tech"]["sel"] == k, f"(tt3) the drag changed the pick: {d['tech']['sel']}"
    assert d["tech"]["sent"] == sent0, f"(tt3) the drag sent the tree to the device {d['tech']['sent'] - sent0} times"
    print(f"wiki techtree: (tt3) a drag of 120,40 pixels moved the camera by {120 / z:.2f},{40 / z:.2f} tree units and "
          f"sent the tree to the device no time (sent {sent0} times before)")

    # (tt4) a wheel notch up zooms about the pointer: the tree point under it stays, the zoom up by e^0.15 or to 4:1
    z, x0, y0 = d["tech"]["cam"]
    px, py = round(cv0[0] + cv0[2] / 3), round(cv0[1] + cv0[3] / 3)
    under = (x0 + (px - cv0[0]) / z, y0 + (py - cv0[1]) / z)
    zw = min(z * math.exp(0.15), 4 * d["u"])
    c.keys(f"dwheel:{px},{py},1")
    d = wait_dump(c, lambda d: d["tech"]["cam"][0] > z * 1.0001, "(tt4) a notch up did not zoom in")
    z2, x2, y2 = d["tech"]["cam"]
    at = (x2 + (px - cv0[0]) / z2, y2 + (py - cv0[1]) / z2)
    assert abs(at[0] - under[0]) < 1e-3 and abs(at[1] - under[1]) < 1e-3, \
        f"(tt4) the tree point under the pointer moved: {under} -> {at}"
    assert abs(z2 - zw) < 1e-4 * zw, f"(tt4) a notch zoomed {z} to {z2}, not {zw}"
    print(f"wiki techtree: (tt4) a notch up zoomed {z:.4f} -> {z2:.4f} about the pointer")
    # ... and a click on the zoomed, dragged tree picks the card under it: read through the camera drawn
    cv = d["tech"]["cv"]
    inside = [(kk, cx, cy) for kk, cx, cy in d["tech"]["cards_at"]
              if kk != d["tech"]["sel"] and cv[0] + 10 < cx < cv[0] + cv[2] - 10 and cv[1] + 10 < cy < cv[1] + cv[3] - 10]
    assert inside, "(tt4) no card other than the pick lies inside the zoomed canvas"
    k2, x, y = inside[0]
    c.keys(f"dclick:{round(x)},{round(y)}")
    d = wait_dump(c, lambda d: d["tech"]["sel"] == k2, f"(tt4) a click on card {k2} at {x:.0f},{y:.0f} of the zoomed tree "
                  "did not pick it")
    assert not d["tech"]["fit"] and abs(d["tech"]["cam"][0] - z2) < 1e-6, "(tt4) the click moved the camera"
    print(f"wiki techtree: (tt4) a click on the zoomed tree picked {d['tech']['sel_name']} (order {k2})")

    # (tt5) the pick's panel over the stage's right (wiki.js techPanel): the tree's fit leaves it out; a chip picks its
    # unit and brings its card to the uncovered canvas's middle at no less than 1:1; the wheel over it scrolls it; its
    # close button closes it and gives the canvas back
    d = wait_dump(c, lambda d: page_drawn(d) and d["tech"]["drawn"] and any(h["key"] == "uclose" for h in d["hits"])
                  and d["tech"]["cv"][2] < cv0[2] - 1, "(tt5) the pick opened no panel over the stage")
    cvp = d["tech"]["cv"][2]
    other = lambda k, sel=d["tech"]["sel"]: k.startswith("unit:") and int(k[5:]) != sel  # noqa: E731
    d = panel_until(c, d, other, "(tt5) a chip of another unit")
    chips = [h for h in d["hits"] if other(h["key"])]
    k3 = int(chips[0]["key"][5:])
    press(c, d, chips[0]["key"])
    d = wait_dump(c, lambda d: d["tech"]["sel"] == k3 and not d["tech"]["fit"] and d["tech"]["drawn"],
                  f"(tt5) the chip of unit {k3} did not pick it")
    assert d["tech"]["cam"][0] >= d["u"] - 1e-4, f"(tt5) a chip's pick left the zoom under 1:1: {d['tech']['cam'][0]} < {d['u']}"
    if shots:
        grab(c, shots / f"techtree-{res}-panel.png")
    # a click on the panel's padding, beside its scroller, is the panel's: the tree under it is not picked on
    r = c.hit(d, "scroll:unit")
    c.keys(f"dclick:{r[0] - 3},{(r[1] + r[3]) // 2}")
    d = wait_dump(c, lambda d: d["tech"]["drawn"], "(tt5) no frame after the click on the panel's padding")
    assert d["tech"]["sel"] == k3 and any(h["key"] == "uclose" for h in d["hits"]), \
        f"(tt5) a click on the panel's padding reached the tree: the pick is {d['tech']['sel']}, not {k3}"
    if d["scroll_max"][3] > 0:
        x, y = c.centre(c.hit(d, "scroll:unit"))
        c.keys(f"dwheel:{x},{y},-1")
        d = wait_dump(c, lambda d: d["scroll_drawn"][3] > 0, "(tt5) the wheel over the panel did not scroll it")
    print(f"wiki techtree: (tt5) the panel over {cv0[2]:.0f} -> {cvp:.0f} pixels; its chip picked {d['tech']['sel_name']} "
          f"(order {k3}) at z {d['tech']['cam'][0]:.4f}; scrolled to {d['scroll_drawn'][3]:.1f} of {d['scroll_max'][3]:.1f} units")
    press(c, d, "uclose")
    d = wait_dump(c, lambda d: d["tech"]["sel"] == -1 and d["tech"]["drawn"] and abs(d["tech"]["cv"][2] - cv0[2]) < 0.5
                  and not any(h["key"] == "uclose" for h in d["hits"]), "(tt5) the close button did not close the panel")

    # (tt6) Fit fits again, to the camera the open drew; All links on and off
    press(c, d, "fit")
    d = wait_dump(c, lambda d: d["tech"]["fit"] and all(abs(a - b) < 1e-4 for a, b in zip(d["tech"]["cam"], fit_cam)),
                  f"(tt6) Fit did not return to the fitted camera {fit_cam}")
    press(c, d, "links")
    d = wait_dump(c, lambda d: d["tech"]["all"] == 1, "(tt6) All links did not turn on")
    if shots:
        grab(c, shots / f"techtree-{res}-links.png")
        trees.append({"file": f"techtree-{res}-links.png", "res": res, "cv": d["tech"]["cv"], "cam": d["tech"]["cam"], "links": 1})
        (shots / "tree.json").write_text(json.dumps(trees, indent=1))
    press(c, d, "links")
    d = wait_dump(c, lambda d: d["tech"]["all"] == 0, "(tt6) All links did not turn off")
    print("wiki techtree: (tt6) Fit returned to the fitted camera; All links on and off")

    # (tt7) About opens over the stage's right: the pick is cleared and the fit leaves out what it covers
    press(c, d, "about")
    d = wait_dump(c, lambda d: d["about"] and page_drawn(d) and d["tech"]["drawn"] and d["tech"]["cv"][2] < cv0[2] - 1,
                  "(tt7) About did not narrow the tree's canvas")
    assert d["tech"]["sel"] == -1, f"(tt7) About left the pick {d['tech']['sel']}"
    print(f"wiki techtree: (tt7) About open: the canvas the tree fits {cv0[2]:.0f} -> {d['tech']['cv'][2]:.0f} pixels wide, "
          "nothing picked")
    press(c, d, "about")
    d = wait_dump(c, lambda d: not d["about"] and abs(d["tech"]["cv"][2] - cv0[2]) < 0.5, "(tt7) About did not close")

    # (tt8) the unit's view: the commander's card picked, its script runs on the view's own host; Walk moves its
    # pieces as the ticks run; Reset makes a new host with Turn kept; a drag on the view turns the camera and stops
    # the spin; a notch over it moves the camera in
    k, x, y = d["tech"]["cards_at"][0]
    start = c.mark()
    c.keys(f"dclick:{round(x)},{round(y)}")
    d = wait_dump(c, lambda d: d["tech"]["sel"] == k and d["tech"]["view"]["host"] and d["tech"]["view"]["tick"] > 5
                  and any(h["key"] == "uview" for h in d["hits"]), "(tt8) the commander's view runs no script")
    v0 = d["tech"]["view"]
    assert v0["act"] == 0x20 and v0["pieces"] > 0, f"(tt8) the view opened with {v0}, not Turn alone and a posed model"
    # ...and its picture is drawn: the view's pass says what it drew (tagpu_vk_wikiview.c, every 300 frames)
    drew = wait_line(c, start, r"wikiview: frame \d+: \d+ vertices", "(tt8) the view drew no picture", 30)
    nv = int(re.search(r"(\d+) vertices", drew).group(1))
    assert nv >= 300, f"(tt8) the commander's picture is {nv} vertices: {drew}"
    if shots:
        time.sleep(1.0)
        grab(c, shots / f"techtree-{res}-view.png")
    press(c, d, "act:Walk")
    d = wait_dump(c, lambda d: d["tech"]["view"]["act"] & 0x01 and d["tech"]["view"]["tick"] > v0["tick"] + 30,
                  "(tt8) Walk did not turn on, or the ticks stopped")
    walk_pose = d["tech"]["view"]["pose"]
    assert walk_pose != v0["pose"], "(tt8) a second of walking left every piece where it stood"
    press(c, d, "act:Reset")
    d = wait_dump(c, lambda d: d["tech"]["view"]["serial"] == v0["serial"] + 1 and d["tech"]["view"]["host"],
                  "(tt8) Reset made no new host")
    assert d["tech"]["view"]["act"] == 0x20, f"(tt8) Reset left the actions {d['tech']['view']['act']:#x}, not Turn alone"
    r = c.hit(d, "uview")
    cx, cy = c.centre(r)
    # the first drag stops the turn, whose yaw runs until the press: only its pitch is exact; the second, on a
    # still camera, is exact in both
    c.keys(f"ddown:{cx},{cy}", f"dmove:{cx + 40},{cy + 10}", f"dmove:{cx + 80},{cy + 20}", f"dup:{cx + 80},{cy + 20}")
    d = wait_dump(c, lambda d: not d["tech"]["view"]["act"] & 0x20, "(tt8) a drag on the view did not stop the turn")
    cam = d["tech"]["view"]["cam"]
    assert abs(cam[1] - (0.45 + 0.2)) < 1e-3, f"(tt8) a drag of 80,20 pixels left the pitch at {cam[1]:.3f}, not 0.65"
    yaw0 = cam[0]
    c.keys(f"ddown:{cx},{cy}", f"dmove:{cx - 40},{cy}", f"dup:{cx - 40},{cy}")
    d = wait_dump(c, lambda d: abs(d["tech"]["view"]["cam"][0] - yaw0) > 1e-4, "(tt8) a second drag did not turn the camera")
    cam = d["tech"]["view"]["cam"]
    assert abs(cam[0] - (yaw0 + 0.4)) < 1e-3 and abs(cam[1] - 0.65) < 1e-3, \
        f"(tt8) a drag of -40,0 pixels on a still camera left it at {cam}, not yaw {yaw0 + 0.4:.3f} and pitch 0.65"
    c.keys(f"dwheel:{cx},{cy},1")
    d = wait_dump(c, lambda d: d["tech"]["view"]["cam"][2] < 0.99, "(tt8) a notch over the view did not move the camera in")
    print(f"wiki techtree: (tt8) the view of {d['tech']['sel_name']} drew {nv} vertices and ran {v0['pieces']} pieces; Walk moved them; Reset "
          f"made host {d['tech']['view']['serial']}; a drag turned the camera to {cam[0]:.3f}, {cam[1]:.3f}; a notch to "
          f"{d['tech']['view']['cam'][2]:.3f} of the fitted distance")
    # the first weapon card's More unfolds its details: the panel grows by them; a closed panel folds them again
    d = panel_until(c, d, lambda k: k == "wfold:0", f"(tt8) {d['tech']['sel_name']}'s first weapon card's More")
    mx0 = d["scroll_max"][3]
    press(c, d, "wfold:0")
    d = wait_dump(c, lambda d: d["tech"]["more"] == 1 and d["scroll_max"][3] > mx0, "(tt8) More unfolded no weapon's details")
    print(f"wiki techtree: (tt8) More on {d['tech']['sel_name']}'s first weapon: the panel's limit {mx0:.1f} -> "
          f"{d['scroll_max'][3]:.1f} units")
    press(c, d, "uclose")
    d = wait_dump(c, lambda d: d["tech"]["sel"] == -1 and d["tech"]["view"]["body"] == -1, "(tt8) the view outlived its panel")
    assert d["tech"]["more"] == 0, f"(tt8) the closed panel kept its weapon cards unfolded: {d['tech']['more']}"

    # (tt9) the pictures tools/wiki/viewcheck.py holds to the mockup's: ARMCV, a builder's card, and ARMSOLAR, a chip of
    # the commander's panel -- the cull and the per-pixel quads -- each view grabbed with Turn off, its camera and rect
    # written beside it
    if shots:
        names = [u[0] for u in d["tech"]["units"]]
        press(c, d, "fit")
        d = wait_dump(c, lambda d: d["tech"]["fit"], "(tt9) Fit did not fit the tree")
        rows = []
        for name in ("ARMCV", "ARMSOLAR"):
            k = names.index(name)
            card = [(x, y) for kk, x, y in d["tech"]["cards_at"] if kk == k]
            if card:
                c.keys(f"dclick:{round(card[0][0])},{round(card[0][1])}")
            else:
                k0, x0, y0 = d["tech"]["cards_at"][0]
                c.keys(f"dclick:{round(x0)},{round(y0)}")
                d = wait_dump(c, lambda d: d["tech"]["sel"] == k0 and any(h["key"] == "scroll:unit" for h in d["hits"]),
                              f"(tt9) the commander's panel did not open for {name}")
                while not any(h["key"] == f"unit:{k}" for h in d["hits"]):
                    assert d["scroll_drawn"][3] < d["scroll_max"][3] - 1e-3, f"(tt9) the commander's panel lists no {name}"
                    last = d["scroll_drawn"][3]
                    px, py = c.centre(c.hit(d, "scroll:unit"))
                    c.keys(f"dwheel:{px},{py},-2")
                    d = wait_dump(c, lambda d: d["scroll_drawn"][3] > last + 1e-3, "(tt9) the panel did not scroll down")
                press(c, d, f"unit:{k}")
            d = wait_dump(c, lambda d: d["tech"]["sel"] == k and d["tech"]["view"]["body"] >= 0 and d["tech"]["view"]["tick"] > 5
                          and any(h["key"] == "uview" for h in d["hits"]) and d["scroll_drawn"][3] == 0,
                          f"(tt9) {name}'s view did not open at the panel's top")
            press(c, d, "act:Turn")
            d = wait_dump(c, lambda d: not d["tech"]["view"]["act"] & 0x20, f"(tt9) Turn did not stop on {name}")
            time.sleep(3.0)                             # the script's Create settles; a few frames at the camera
            d = wait_dump(c, lambda d: True, "(tt9) no dump")
            r = c.hit(d, "uview")
            full = shots / f"view-{name}-full.png"
            grab(c, full)
            subprocess.run(["convert", str(full), "-crop", f"{r[2] - r[0]}x{r[3] - r[1]}+{r[0]}+{r[1]}", "+repage",
                            str(shots / f"view-{name}.png")], check=True)
            full.unlink()
            rows.append({"unit": name, "mod": d["mod"] if isinstance(d.get("mod"), str) else "", "res": res,
                         "cam": d["tech"]["view"]["cam"], "rect": r, "file": f"view-{name}.png"})
            press(c, d, "uclose")
            d = wait_dump(c, lambda d: d["tech"]["sel"] == -1, f"(tt9) {name}'s panel did not close")
        (shots / "views.json").write_text(json.dumps(rows, indent=1))
        print(f"wiki techtree: (tt9) the views of {', '.join(r['unit'] for r in rows)} grabbed at their cameras for "
              f"tools/wiki/viewcheck.py")

TECH_KINDS = ("Commander", "Factory", "Builder", "Economy", "Defense", "Support", "Land", "Air", "Sea", "Upgrade")


def tech_panels(c, what):
    """(t3): the Tech tree opened; each of its cards (the commander, every builder and factory) clicked with the tree
    fitted, which opens its panel; from each panel, a chip of every kind not opened yet followed, the panel scanned
    from its top by the wheel. An upgrade shows only in the panel of what it upgrades, so while none has been opened
    the panel's economy and defense chips are followed too until one lists an upgrade. Returns the kinds opened, by
    name, and the units whose panels opened."""
    d = wait_dump(c, lambda d: d["drawn_open"], f"{what} the page was not drawn")
    if d["entry"] != TECHTREE:
        press(c, d, f"entry:{tree_node(entry=TECHTREE)}")
    d = wait_dump(c, lambda d: d["entry"] == TECHTREE and page_drawn(d) and d["tech"]["drawn"] and d["tech"]["cards_at"],
                  f"{what} the tree was not drawn")
    units = d["tech"]["units"]
    cards = [k for k, _, _ in d["tech"]["cards_at"]]
    want, seen, opened = {u[1] for u in units}, set(), []
    UPGRADE = TECH_KINDS.index("Upgrade")

    def open_unit(d, key, pick):
        press(c, d, key)
        d = wait_dump(c, lambda d: d["tech"]["sel"] == pick and d["tech"]["drawn"] and any(h["key"] == "scroll:unit" for h in d["hits"]),
                      f"{what} {key} ({units[pick][0]}) did not open its panel")
        seen.add(units[pick][1])
        opened.append(units[pick][0])
        return d

    def chips_of(d):
        """every chip of the open panel, the panel scrolled from its top to its end, and the frame left at its top"""
        sel, got = d["tech"]["sel"], []
        while d["scroll_drawn"][3] > 0:
            px, py = c.centre(c.hit(d, "scroll:unit"))
            c.keys(f"dwheel:{px},{py},20")
            d = wait_dump(c, lambda d: d["scroll_drawn"][3] == 0, f"{what} the panel did not scroll up")
        while True:
            got += [int(h["key"][5:]) for h in d["hits"] if h["key"].startswith("unit:") and int(h["key"][5:]) not in got]
            if d["scroll_drawn"][3] >= d["scroll_max"][3] - 1e-3:
                break
            last = d["scroll_drawn"][3]
            px, py = c.centre(c.hit(d, "scroll:unit"))
            c.keys(f"dwheel:{px},{py},-2")
            d = wait_dump(c, lambda d: d["scroll_drawn"][3] > last + 1e-3, f"{what} the panel did not scroll down")
        assert d["tech"]["sel"] == sel
        return got, d

    def show_chip(d, k):
        """the frame scrolled until chip `k` shows, from the panel's top down"""
        key = f"unit:{k}"
        while d["scroll_drawn"][3] > 0:
            px, py = c.centre(c.hit(d, "scroll:unit"))
            c.keys(f"dwheel:{px},{py},20")
            d = wait_dump(c, lambda d: d["scroll_drawn"][3] == 0, f"{what} the panel did not scroll up")
        while not any(h["key"] == key for h in d["hits"]):
            assert d["scroll_drawn"][3] < d["scroll_max"][3] - 1e-3, f"{what} the chip {key} is in no frame of the panel"
            last = d["scroll_drawn"][3]
            px, py = c.centre(c.hit(d, "scroll:unit"))
            c.keys(f"dwheel:{px},{py},-1")
            d = wait_dump(c, lambda d: d["scroll_drawn"][3] > last + 1e-3, f"{what} the panel did not scroll down")
        return d

    def open_card(d, k):
        """card `k` clicked on the fitted tree"""
        press(c, d, "fit")
        d = wait_dump(c, lambda d: d["tech"]["fit"] and d["tech"]["drawn"], f"{what} Fit did not fit the tree")
        _, x, y = next(q for q in d["tech"]["cards_at"] if q[0] == k)
        c.keys(f"dclick:{round(x)},{round(y)}")
        d = wait_dump(c, lambda d: d["tech"]["sel"] == k and d["tech"]["drawn"] and any(h["key"] == "scroll:unit" for h in d["hits"]),
                      f"{what} a click on the card of {units[k][0]} did not open its panel")
        seen.add(units[k][1])
        opened.append(units[k][0])
        return d

    for k in cards:
        if seen >= want:
            break
        d = open_card(d, k)
        chips, d = chips_of(d)
        for q in chips:
            if units[q][1] in seen:
                continue
            d = open_unit(show_chip(d, q), f"unit:{q}", q)
            d = open_card(d, k)
        if UPGRADE in want and UPGRADE not in seen:
            for q in [q for q in chips if units[q][1] in (3, 4)][:12]:
                d = open_unit(show_chip(d, q), f"unit:{q}", q)
                sub, d = chips_of(d)
                up = next((x for x in sub if units[x][1] == UPGRADE), None)
                if up is not None:
                    d = open_unit(show_chip(d, up), f"unit:{up}", up)
                d = open_card(d, k)
                if UPGRADE in seen:
                    break
    assert seen >= want, f"{what} opened {sorted(TECH_KINDS[s] for s in seen)}, not every kind of {sorted(TECH_KINDS[s] for s in want)}"
    press(c, d, "uclose")
    wait_dump(c, lambda d: d["tech"]["sel"] == -1, f"{what} the panel did not close")
    return [TECH_KINDS[s] for s in sorted(seen)], opened


def mp(name, keep=False):
    """(m): the compatibility suite's two-player start on the retail setup, then the wiki on the
    host. Both peers' instances are removed once it passes, unless `keep`."""
    sys.path.insert(0, str(TREE / "tools/compat"))
    import tacompat
    import dpport
    runlock.hold(TREE, f"wiki_regression mp ({name})", 2, suite="wiki")      # the host and the joiner
    # they meet in one lobby, so they need their two seats together (runlock.together)
    why = runlock.together(2, "wiki_regression mp")
    assert not why, f"(m) could not run: {why}"
    setup = next(s for s in tacompat.load_json("setups.json")["setups"] if s["name"] == "retail")
    dll = tacompat.snapshot_dll(TREE / "tagpu/ddraw/ddraw.dll")
    xv = tacompat.start_xvfb()
    try:
        host = tacompat.prepare_wine(setup, dll, xv.tacompat_display, suffix="-wh")
        join = tacompat.prepare_wine(setup, dll, xv.tacompat_display, suffix="-wj")
    finally:
        tacompat.stop_xvfb(xv)
    lease = dpport.lease()          # held to the end of this process: the game's port
    port = lease.port
    games = {}
    # each peer's refusals of the GPU memory cap, read once both have stopped (talog.CapWatch)
    caps = {r: talog.CapWatch(inst["gamedir"]) for r, inst in (("host", host), ("join", join))}
    try:
        for inst in (host, join):
            dpport.set_port(inst["prefix"], port)
        held = tacompat.free_dplay_port(port, {str(host["prefix"]), str(join["prefix"])})
        assert not held, f"(m) DirectPlay's port {port} is held by {held}"
        games["host"] = tacompat.start_wine(host, None)
        time.sleep(3)
        games["join"] = tacompat.start_wine(join, None)
        end = time.monotonic() + tacompat.POLL_S
        for g in games.values():
            while "MAINMENU" not in (tacompat.tacli("ui", g["inst"]["name"], timeout=15).stdout.splitlines() or [""])[0]:
                assert time.monotonic() < end, f"(m) {g['inst']['name']}: the main menu never came up"
                time.sleep(2)
        tacompat.wine_lobby(host["name"], join["name"], port)
        peers = {}
        for role, inst in (("host", host), ("join", join)):
            peers[role] = Wiki.__new__(Wiki)
            peers[role].attach(inst["name"])
        c = peers["host"]
        roster = c.call("roster", "--json")["units"]
        com = next(u for u in roster if u["owner"] == 0)
        c.units["COM"] = com["engine_index"]
        marks = {r: p.mark() for r, p in peers.items()}

        d = c.dump()
        unit, ground, strip = c.to_margin(d, "COM")
        c.keys("dclick:%d,%d" % unit)
        c.once(c.selected("COM"), f"(m) a device click on the host's commander at {unit} did not select it")
        d = c.open_wiki(expect_pause=False)
        assert not d["single_player"], f"(m) the host's level reads as single player: {d}"
        c.once(not c.paused(), "(m) the host's pause bit is set with the window open")
        t0 = {r: p.gametime() for r, p in peers.items()}
        time.sleep(3)
        for r, p in peers.items():
            now = p.gametime()
            assert now > t0[r], f"(m) the {r}'s GameTime stood at {now} over 3 s with the host's wiki open"
        d2 = c.dump()
        assert d2["sim"] and d2["tick"] > d["tick"], f"(m) the host's demo did not play: tick {d['tick']} -> {d2['tick']}"
        print(f"wiki mp: (m) the host's demo played {d2['tick'] - d['tick']} ticks; the page cost the game thread "
              f"at most {d2['cost_max_ms']:.3f} ms in one frame over {d2['cost_frames']} frames")
        got = drawn_window(c, "(m) the host's stage", want_all=True)
        print(f"wiki mp: (m) the host's stage in 3D: {got[0]} of {got[1]} frames drew the image, at rest: nothing "
              f"built, baked or dropped; the render thread {got[2]:.3f} ms producer and {got[3]:.3f} ms passes a "
              f"frame on average, the passes at most {got[4]:.3f} ms")
        before = c.orders("COM")
        for tok in ("drclick:%d,%d" % ground, "dclick:%d,%d" % ground):
            c.keys(tok)
            c.once(c.orders("COM") == before, f"(m) {tok} on the margin ordered the commander")
            c.once(c.selected("COM"), f"(m) {tok} on the margin changed the selection")
        c.keys("esc")
        d = c.dump()
        assert not d["open"] and not d["holds"], f"(m) Esc did not close the window: {d}"
        t0 = {r: p.gametime() for r, p in peers.items()}
        time.sleep(3)
        for r, p in peers.items():
            assert p.gametime() > t0[r], f"(m) the {r}'s game stands after the close"
            p.mark()
            bad = [ln for ln in p.log[marks[r]:] if re.search(r"(?i)desync|out of sync", ln)]
            assert not bad, f"(m) the {r}'s log has a desync line: {bad[:2]}"
        for r, g in games.items():
            assert g["proc"].poll() is None, f"(m) the {r}'s game exited"
    finally:
        for g in games.values():
            tacompat.stop_wine(g)
    refused = [c for c in (caps[r].failure(f"the {r}") for r in games) if c]
    assert not refused, f"(m) {'; '.join(refused)}"
    print("wiki mp: (m) the host's wiki took no pause; both peers ran; the margin ordered nothing; "
          "both run on after the close, no desync line, no refusal of the GPU memory cap")
    if not keep:
        for why in tacompat.drop_instances(host["name"], join["name"]):
            print(f"wiki mp: the instance stays: {why}")


MODS_SCREEN = "2560x1440"                     # the private display, and so the game's screen (private_xvfb)
# the setups the wiki's 3D stage is measured under, as tools/compat/setups.json names them
MODS_SETUPS = ("retail", "escalation", "mayhem-11.3.0", "prota-4.8", "tazero-alpha5", "twilight-2.0b98")
# (entry, demo, tick) captured under each: a construction among Quick Build's units, the Metal maps demo on
# Quick Build's metal stage, and the gesture's ghosts on Build Lines' stage (the first frames of UNITS_SHOTS for
# each entry)
MODS_SHOTS = (("quickbuild", 3, 180), ("quickbuild", 10, 100), ("buildshapes", 2, 100))


def stage_of(entry, demo):
    """The stage demo `demo` (from 1) of `entry` plays on, `<entry>.<scene>`: its `on`, else the first scene."""
    e = json.loads((TREE / f"art/wiki/entries/{entry}.json").read_text())
    return f"{entry}.{e['demos'][demo - 1].get('on', next(iter(e['scenes'])))}"


# the sidebar's checks under each setup (mods (b1)..(b4)): the stage's state, the demo at a tick where its ARMCK
# stands selected on its first page at rest (TA Zero: its side's GEN, the ARMCK having no page there), and the
# demo whose build trip TA Zero cannot reach, which locks at its first build (tick 20) and plays on elsewhere
SIDE_STATE = ("quickbuild", 1, 10)
SIDE_LOCK = ("buildshapes", 0, 20)            # (entry, the demo's index, its first build's tick)
LOCK_RGB = (0xD0, 0x18, 0x18)                 # the badge's disc (tagpu_uikit.h UI_LOCK_RGB, wiki.css .lock)
SIDE_PACKS = TREE / "tools/wiki/mockup/gfx/side"


def pack_of(setup):
    """The setup's sidebar pack (tools/wiki/sidepacks.py, gitignored: drawn from the game's files)."""
    sys.path.insert(0, str(TREE / "tools/wiki"))
    import sidepacks
    mod = next((m for m, s in sidepacks.SETUPS.items() if s == setup), None)
    assert mod and (SIDE_PACKS / mod / "side.json").exists(), \
        f"no sidebar pack for {setup}: run tools/wiki/sidepacks.py {mod or ''}"
    return mod, SIDE_PACKS / mod


def private_xvfb(size):
    """A private X server of `size`, its display number read off its readiness pipe as
    tacompat.start_xvfb reads it: the game follows the display's size (impure.cfg
    resolution=native), and the stage's sidebar is drawn at 768 rows a mod, so a 1440-row screen
    shows nine in ten of its rows where a 1024-row one shows six."""
    sys.path.insert(0, str(TREE / "tools/compat"))
    import tacompat
    r, w = os.pipe()
    # -noreset: a display that regenerates when its last client leaves drops the clients connecting meanwhile
    # (tools/replay/tareplay.py, start_xvfb)
    p = subprocess.Popen(["Xvfb", "-displayfd", str(w), "-screen", "0", f"{size}x24", "-nolisten", "tcp", "-noreset"],
                         pass_fds=(w,), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
    os.close(w)
    try:
        answer = tacompat.xvfb_reply(r)
        if not re.fullmatch(rb"\d+\n", answer) or p.poll() is not None:
            raise AssertionError(f"Xvfb did not start: {answer!r}")
    except BaseException:
        tacompat.stop_xvfb(p)
        raise
    finally:
        os.close(r)
    p.tacompat_display = int(answer)
    return p


def window_grab(display, d, path):
    """The game's client window on a private display, grabbed: of the windows titled as the game's
    (one is its frame), the one the engine's screen fills, so the picture's pixels are the client
    points the dump's hit map names."""
    r = subprocess.run(["xwininfo", "-root", "-tree"], env={**os.environ, "DISPLAY": f":{display}"},
                       capture_output=True, text=True, timeout=10)
    wins = [(m.group(1), int(m.group(2)), int(m.group(3))) for m in
            re.finditer(r'^\s+(0x[0-9a-f]+) "Total Annihilation[^"]*": \([^)]*\)\s+(\d+)x(\d+)', r.stdout, re.M)]
    vx, vy, vw, vh = d["viewport"]
    fits = sorted((w * h, wid) for wid, w, h in wins if w >= vx + vw and h >= vy + vh)
    assert fits, f"no game window holds the viewport {d['viewport']}: {wins}"
    r = subprocess.run(["import", "-display", f":{display}", "-window", fits[0][1], str(path)],
                       capture_output=True, text=True, timeout=60)
    assert r.returncode == 0, f"import: {r.stderr.strip()}"


def png_rgba(path):
    import numpy as np
    from PIL import Image
    return np.asarray(Image.open(path).convert("RGBA")).copy()


def column_diff(cap, comp, layout, screen, rows):
    """The engine's capture (RGBA, the column at its left edge) against a composed column, over
    `rows`, as tools/wiki/sidedump.mjs's comparisons with the phase-1 captures read them: a pixel
    the composer left unpainted differs. The count, and the gadgets (or `panel`) holding them."""
    import numpy as np
    y0, y1 = rows
    a, b = cap[y0:y1, :128, :3].astype(int), comp[y0:y1, :, :3].astype(int)
    bad = np.any(a != b, axis=2) | (comp[y0:y1, :, 3] == 0)
    where = set()
    s = layout["screens"][screen]
    for y, x in zip(*np.nonzero(bad)):
        y += y0
        g = next((g["name"] for g in reversed(s["gadgets"]) if g["rect"][0] <= x < g["rect"][0] + g["rect"][2]
                  and s["y"] + g["rect"][1] <= y < s["y"] + g["rect"][1] + g["rect"][3]), None)
        where.add(g or ("the minimap" if y < 128 else "panel"))
    return int(bad.sum()), sorted(where)


def sidedump(pack, args, png):
    r = subprocess.run(["node", str(TREE / "tools/wiki/sidedump.mjs"), "--pack", str(pack), *map(str, args),
                        "--out", str(png)], capture_output=True, text=True, timeout=120)
    assert r.returncode == 0, f"sidedump {' '.join(map(str, args))}: {r.stderr.strip()}"
    # its line names `<side> <screen>, ...`; the screen is the layout's key
    return r.stdout.split(": ")[2].split(",")[0].split()[-1]


def live_sidebar(c, inst, pack, out, row):
    """(b1) the setup's own sidebar against the composer on its pack, by the phase-1 method (the
    captures in .data/wiki-sidebar/captures/): the engine's frame (`tacli shot`, one pixel a game
    pixel) cropped to the column, its rows from 128 down to the layout's height, against
    tools/wiki/sidedump.mjs on the pack with each gadget greyed as the engine's own snapshot of the
    screen has it (`tacli ui`, `--live`). Nothing selected (the player's side's MAIN2); then,
    where the player's side gives ARMCK pages, an ARMCK placed beside the commander and selected
    (its first page, the BUILD tab and the move-order button current, as the engine draws them for
    it)."""
    name, lay = inst["name"], json.loads((pack / "side.json").read_text())["layout"]
    H = lay["height"]
    got = {}

    def capture(state):
        full, ui = out / f"live-{state}.full.png", out / f"live-{state}.ui.json"
        tacli("shot", name, "-o", full, timeout=120)
        snap = json.loads(tacli("ui", name, "--json", timeout=60))
        ui.write_text(json.dumps(snap))
        return png_rgba(full), snap, ui

    cap, snap, ui = capture("main2")
    gui = snap["gui"].upper()
    assert gui.endswith("MAIN2.GUI"), f"(b1) nothing selected, the engine shows {snap['gui']}, not a MAIN2"
    prefix = gui[:-len("MAIN2.GUI")]
    player = side_by_prefix(lay, prefix, "(b1)")
    screen = sidedump(pack, ["--live", ui, "--screen", "main2", "--side", prefix], out / "live-main2.composed.png")
    n, where = column_diff(cap, png_rgba(out / "live-main2.composed.png"), lay, screen, (128, H))
    got["main2"] = (screen, n, where)
    assert n == 0, f"(b1) {snap['gui']}: {n} pixels of rows 128..{H - 1} differ from the composer, in {where}"

    if "ARMCK" in player["types"]:
        roster = c.call("roster", "--json")["units"]
        com = next(u for u in roster if u["owner"] == 0)
        cx, cz = com["world"]
        sc = {"format": "ta-scenario/1", "description": "An ARMCK of the player's beside its commander, for the sidebar.",
              "seed": 20261027, "on_error": "abort", "setup": {"clear_existing": False},
              "units": [{"id": "ck", "type": "ARMCK", "owner": 0, "pos": [cx, cz + 200], "facing": 0}]}
        scen = out / "live-ck.json"
        scen.write_text(json.dumps(sc, indent=1))
        tacli("scenario", "apply", name, scen, timeout=180)
        end = time.monotonic() + 60
        while "ARMCK" not in c.units:
            for u in c.call("roster", "--json")["units"]:
                if u["owner"] == 0 and u["type"].upper() == "ARMCK":
                    c.units["ARMCK"] = u["engine_index"]
            assert "ARMCK" in c.units or time.monotonic() < end, "(b1) the ARMCK never reached the roster"
            time.sleep(1)
        try:
            c.select("ARMCK")
            time.sleep(1.0)
            cap, snap, ui = capture("armck")
        finally:
            c.call("eye", "--release")
        page = player["types"]["ARMCK"]["pages"][0]
        current = [g["name"] for g in lay["screens"][page]["gadgets"] if g["role"] == "buildtab"] + ["ARMMOVEORD"]
        screen = sidedump(pack, ["--live", ui, "--side", prefix, "--type", "ARMCK", "--page", 1, "--pressed", ",".join(current)],
                          out / "live-armck.composed.png")
        n, where = column_diff(cap, png_rgba(out / "live-armck.composed.png"), lay, screen, (128, H))
        got["armck"] = (screen, n, where)
        assert n == 0, f"(b1) {snap['gui']}: {n} pixels of rows 128..{H - 1} differ from the composer, in {where}"
    row["live"] = got
    print(f"wiki mods: {row['setup']}: (b1) the engine's own sidebar equals the composer on the pack, rows 128..{H - 1}: "
          + "; ".join(f"{k} {s} ({n} differ)" for k, (s, n, _w) in got.items()))


def layout_norm(L):
    """A layout as the sim reads it, for comparing the game's tagpu_wiki.layout.json with the
    pack's: a gadget's absent `grey`/`hidden` is false, its absent `unit` null and its absent `key` 0."""
    out = json.loads(json.dumps(L))
    for s in out.get("screens", {}).values():
        for g in s["gadgets"]:
            g["grey"], g["hidden"], g["unit"] = bool(g.get("grey")), bool(g.get("hidden")), g.get("unit")
            g["key"] = g.get("key", 0)
    out.pop("note", None)
    return out


def column_rect(d, H):
    """The client rect [x0, y0, x1, y1) the stage draws its sidebar's image into, HOP_SIDE's: the
    128-unit column left of the map's origin (stage_fit), from the stage's top, H rows, each edge
    snapped as tagpu_wikistage.c's snapd snaps it."""
    s, ox, oz = stage_fit(d)
    snap = lambda v: math.floor(v + 0.5 + 1 / 64)
    return [snap(ox - SIDE_W * s), snap(oz), snap(ox), snap(oz + H * s)]


def sample(img, rect, H):
    """The client pixels of the column's rect, and the texel column and row each samples: both
    texels where a pixel's centre falls on the edge between two, which the sampler may round
    either way (the centre of client pixel p lands at texel (p + 0.5 - x0) * 128 / w)."""
    import numpy as np
    x0, y0, x1, y1 = rect
    eps = 1e-6

    def texels(n0, n1, n):
        u = (np.arange(n0, n1) + 0.5 - n0) * n / (n1 - n0)
        return np.clip(np.floor(u - eps), 0, n - 1).astype(int), np.clip(np.floor(u + eps), 0, n - 1).astype(int)
    return img[y0:y1, x0:x1], texels(x0, x1, SIDE_W), texels(y0, y1, H)


def stage_vs(img, rect, comp, H):
    """Each client pixel of the column's rect against the composed texel it samples (either, on an
    edge): (differing pixels, pixels compared, the texels sampled, the column resampled to texels
    with an unsampled texel magenta)."""
    import numpy as np
    shown, (tx0, tx1), (ty0, ty1) = sample(img, rect, H)
    ok = np.zeros(shown.shape[:2], bool)
    for ty in (ty0, ty1):
        for tx in (tx0, tx1):
            ok |= np.all(shown == comp[ty][:, tx][:, :, :3].astype(int), axis=2)
    grid = np.zeros((H, SIDE_W, 3), np.uint8)
    grid[:] = (255, 0, 255)
    grid[np.ix_(ty1, tx1)] = shown.astype(np.uint8)
    seen = np.zeros((H, SIDE_W), bool)
    seen[np.ix_(ty1, tx1)] = True
    return int((~ok).sum()), int(ok.size), int(seen.sum()), grid


def stage_sidebar(c, display, gamedir, pack, out, row):
    """(b2)..(b4) the wiki's sidebar under the setup."""
    import numpy as np
    from PIL import Image
    # (b2) the layout every demo starts on is the mod's, and the game plays every demo on it to
    # the hash the host gives on the same file
    start = c.mark()
    (gamedir / "tagpu_wiki.check").write_text("")
    line = wait_line(c, start, r"wiki check: \d+ demos played", "(b2) the check", 120)
    src = wait_line(c, start, r"wiki check: the sidebar layout is ", "(b2) the check's layout line", 5)
    assert "the mod's" in src, f"(b2) {src.split('wiki check: ', 1)[1]}"
    layf = out / "tagpu_wiki.layout.json"
    shutil.copyfile(gamedir / "tagpu_wiki.layout.json", layf)
    game_lay = json.loads(layf.read_text())
    pack_lay = json.loads((pack / "side.json").read_text())["layout"]
    assert layout_norm(game_lay) == layout_norm(pack_lay), \
        f"(b2) the game's layout {layf} is not the pack's {pack / 'side.json'}"
    # the check runs the units' scripts and their sounds when the packs hold them, and its line says which, as (d1) reads it
    scr = re.search(r"the units' scripts are (on|off), their sounds (on|off)", src)
    assert scr, f"(b2) the check's line does not say whether the units' scripts and sounds are on: {src}"
    assert scr.group(1) == scr.group(2), f"(b2) the game's check has scripts {scr.group(1)} but sounds {scr.group(2)}"
    c.mark()
    nhash = check_against(check_hashes(c.log[start:]), simparity_hashes(layf, pack, scr.group(1) == "on"), "(b2)")
    row["layout"] = {"screens": len(game_lay["screens"]), "height": game_lay["height"],
                     "types": {s["name"]: sorted(s["types"]) for s in game_lay["sides"]}}
    print(f"wiki mods: {row['setup']}: (b2) {src.split('wiki check: ', 1)[1]}, equal to the pack's "
          f"({row['layout']}); {line.split('wiki check: ', 1)[1]}; all {nhash} hashes (every side at both interface "
          f"types, with the pack's castings) equal simparity --hash")

    # (b3) the stage's column at a state, against the composer on the pack for the same view
    entry, demo, tick = SIDE_STATE
    start = c.mark()
    trigger(gamedir / "tagpu_wiki.shot", f"{entry} {demo} {tick}\n")
    wait_line(c, start, r"wiki: shot \d+ asked", f"(b3) {entry} {demo} {tick}")
    d = wait_dump(c, lambda d: d["tick"] == tick and not d["playing"] and d["side_h"] > 0, f"(b3) {entry} {demo} not held at {tick}")
    assert d["layout_src"] == "mod", f"(b3) the demo started on the {d['layout_src']} layout"
    c.keys("dmove:%d,%d" % c.centre(c.hit(d, "close")))
    time.sleep(1.5)
    d = c.dump()
    shot = out / f"stage-{entry}-d{demo}-t{tick}.window.png"
    window_grab(display, d, shot)
    comp = out / f"stage-{entry}-d{demo}-t{tick}.composed.png"
    # the context the game's demo plays in, side, interface type and casting, for the host's play of it
    ctxf = out / "stage-ctx.json"
    ctxf.write_text(json.dumps(d["ctx"]))
    r = subprocess.run(["node", str(TREE / "tools/wiki/sideview.mjs"),
                        *map(str, ("--play", entry, demo, tick, "--layout", layf, "--ctx", ctxf, "--compose", pack, "--out", comp))],
                       capture_output=True, text=True, timeout=120)
    assert r.returncode == 0, f"sideview: {r.stderr.strip()}"
    v = json.loads(r.stdout)
    H = v["side"]["h"]
    img, rect, cm = png_rgba(shot)[:, :, :3].astype(int), column_rect(d, H), png_rgba(comp)
    # the rect as snapped, or the placement within a pixel of each edge that matches the most texels,
    # which the line names when it is not the snapped one
    best = (rect, stage_vs(img, rect, cm, H))
    for dx0, dy0, dx1, dy1 in itertools.product((-1, 0, 1), repeat=4) if best[1][0] else ():
        rr = [rect[0] + dx0, rect[1] + dy0, rect[2] + dx1, rect[3] + dy1]
        res = stage_vs(img, rr, cm, H)
        if res[0] < best[1][0]:
            best = (rr, res)
    rr, (bad, painted, seen, grid) = best
    s = stage_fit(d)[0]
    row["stage"] = {"screen": v["side"]["screen"], "rect": rr, "snapped": rect, "scale": round(s, 4), "differ": bad, "pixels": painted,
                    "texels": seen, "of": SIDE_W * H, "minimap": v["composed"]["minimap"]}
    # the picture for the owner: the stage's column as drawn, the composer's for the same view, and
    # the engine's own sidebar (its first page with the ARMCK selected, else nothing selected)
    live = out / ("live-armck.full.png" if (out / "live-armck.full.png").exists() else "live-main2.full.png")
    lv = png_rgba(live)[:H, :SIDE_W, :3]
    pair = np.full((H, 3 * SIDE_W + 16, 3), (255, 0, 255), np.uint8)
    pair[:, :SIDE_W] = grid
    pair[:, SIDE_W + 8:2 * SIDE_W + 8] = cm[:, :, :3]
    pair[:lv.shape[0], 2 * SIDE_W + 16:] = lv
    Image.fromarray(pair).resize((pair.shape[1] * 2, H * 2), Image.NEAREST).save(out / "sidebar.png")
    print(f"wiki mods: {row['setup']}: (b3) {entry} demo {demo} held at tick {tick}: the stage's column "
          f"({v['side']['screen']}, the shown unit's page {v['side']['page']}) drawn at {s:.3f} client pixels a game "
          f"pixel into {rr}{'' if rr == rect else f' (the stage snaps it to {rect})'}: {bad} of {painted} pixels differ "
          f"from the composer on the pack, {seen} of {SIDE_W * H} "
          f"texels sampled; the minimap {'composed' if v['composed']['minimap'] else 'left to the whitebox'}")
    assert bad == 0, f"(b3) {bad} pixels of the stage's column differ from the composer (out: {out / 'sidebar.png'})"

    # (b4) the demo played in the player's context: held at the host's lock with the badge where the host
    # locks it, playing on past its first build elsewhere
    entry, k, at = SIDE_LOCK
    node = tree_node(entry)
    r = subprocess.run(["node", str(TREE / "tools/wiki/sideview.mjs"),
                        *map(str, ("--play", entry, k + 1, at + 60, "--layout", layf, "--ctx", ctxf, "--scripts", pack))],
                       capture_output=True, text=True, timeout=120)
    assert r.returncode == 0, f"sideview: {r.stderr.strip()}"
    v = json.loads(r.stdout)
    d = c.dump()
    if d["entry"] != entry:
        press(c, d, f"entry:{node}")
        d = wait_dump(c, lambda d: d["entry"] == entry and page_drawn(d) and f"demo:{k}" in keys_of(d, "demo:"), f"(b4) entry:{node}")
    t0 = press(c, d, f"demo:{k}")
    d = wait_dump(c, lambda d: d["playing"] and fresh(d, t0) and d["tick"] >= 0, f"(b4) demo:{k} did not start")
    time.sleep(3.0)
    d = c.dump()
    time.sleep(1.5)
    d2 = c.dump()
    c.keys("dmove:%d,%d" % c.centre(c.hit(d2, "close")))
    time.sleep(1.0)
    shot = out / f"lock-{entry}-d{k + 1}.window.png"
    window_grab(display, d2, shot)
    img = png_rgba(shot)[:, :, :3].astype(int)
    sx0, sy0, sx1, _ = c.hit(d2, "stage")
    above = img[d2["viewport"][1]:sy0, sx0:sx1]
    red = int(np.all(np.abs(above - LOCK_RGB) <= 8, axis=2).sum())
    if v["locked"]:
        assert d["done"] and d2["done"] and d["tick"] == d2["tick"] == v["tick"] == at, \
            f"(b4) {entry} demo {k + 1}: ticks {d['tick']} -> {d2['tick']}, done {d['done']}, not held at {at} (host: {v})"
        assert red > 0, f"(b4) {entry} demo {k + 1} held at its lock, but no badge above the stage ({shot})"
    else:
        assert d2["tick"] > d["tick"] > at and not red, \
            f"(b4) {entry} demo {k + 1}: ticks {d['tick']} -> {d2['tick']}, {red} badge pixels (host: not locked)"
    row["lock"] = {"locked": v["locked"], "ticks": [d["tick"], d2["tick"]], "badge_px": red}
    print(f"wiki mods: {row['setup']}: (b4) {entry} demo {k + 1} played: "
          + (f"held at its lock, tick {d['tick']} -> {d2['tick']} over 1.5 s, {v['locked']} out of reach, the badge "
             f"shown ({red} pixels of its disc)" if v["locked"] else
             f"past its first build at tick {at}, tick {d['tick']} -> {d2['tick']}, no badge"))


MODS_WATCH = ("play", 150)                    # (w6) Watching's first demo, paused, no seek pending


def mods_bars(c, display, pack, out, row, kind="watch"):
    """(w6) Watching's first demo held at a tick through tagpu_wiki.shot: the frame's two bars, each client pixel
    against the texel of bar.js's picture on the setup's pack (side and badge colour the record's, every number 0)
    its nearest sampling shows (either, on an edge, as the column's check takes it), Impure's emblems' columns left
    out (the stage draws them over the bar, from the kit). A side the pack has no bars for draws the whitebox strips
    and is said, not compared. (w7), `kind` "live": the same of Rewind's first demo early on, a live frame, whose bars
    show the record's numbers (bar.js given the record's `bar`) and whose emblems run from the wiki's at right[0].
    (w8), "takeover": the same of Take over's first demo after Bram is taken, a live frame whose top bar is his side's
    (bar.js given the record's top_side) and whose bottom bar is the load's."""
    import numpy as np
    live = kind != "watch"
    step, key = {"watch": ("w6", "bars"), "live": ("w7", "live_bars"), "takeover": ("w8", "takeover_bars")}[kind]
    if kind == "takeover":
        demo, tick = TK_BAR
        d = rewind_shot(c, [dm["id"] for dm in entry_demos(TAKEOVER)].index(demo) + 1, demo, tick, TAKEOVER)
        entry = TAKEOVER
        assert d["frame"]["live"] and d["frame"]["human"] == 1, \
            f"({step}) {entry}/{demo}@{tick}: not the live game of the seat taken: {d['frame']['live']}, {d['frame']['human']}"
    elif live:
        demo, tick = REWIND_BAR
        d = rewind_shot(c, [dm["id"] for dm in entry_demos(REWIND)].index(demo) + 1, demo, tick)
        entry = REWIND
    else:
        demo, tick = MODS_WATCH
        d = watch_shot(c, demo, tick)
        entry = WATCH
    png = out / f"{entry}-{demo}-t{tick}.window.png"
    window_grab(display, d, png)
    img = png_rgba(png)
    f, raw = d["frame_fit"], out / f"{key}.rgba"
    num = []
    if live:
        assert d["frame"]["live"] and (d["frame"]["bar"]["e"] or d["frame"]["bar"]["m"]), \
            f"({step}) {entry}/{demo}@{tick}: the live record shows no numbers: {d['frame']['bar']}"
        (out / f"{key}.num.json").write_text(json.dumps(d["frame"]["bar"]))
        num = [str(out / f"{key}.num.json")]
    if kind == "takeover":
        num.append(str(d["frame"]["top_side"]))
    r = subprocess.run(["node", str(TREE / "tools/wiki/barcheck.mjs"), "--compose", str(pack), str(d["ctx"]["side"]),
                        str(d["frame"]["colour"]), str(f["Wg"]), str(f["Hg"]), str(raw), *num],
                       capture_output=True, text=True, timeout=120)
    assert r.returncode == 0, f"({step}) barcheck --compose: {r.stderr.strip()[-400:]}"
    if r.stdout.strip() == "none":
        row[key] = "none: the pack has no bars for the side"
        print(f"wiki mods: ({step}) {pack.name} side {d['ctx']['side']}: bar.js composes no bars, the stage the whitebox")
        return
    w = int(r.stdout.strip())
    assert w == f["Wg"] - 128, f"({step}) bar.js's bars are {w} wide, the frame's {f['Wg'] - 128}"
    comp = np.frombuffer(raw.read_bytes(), np.uint8).reshape(64, 2048, 4)[:, :, :3].astype(int)
    R, eps, said = frame_rects(d), 1e-6, []

    def texels(n0, n1, n):
        u = (np.arange(n0, n1) + 0.5 - n0) * n / (n1 - n0)
        return np.clip(np.floor(u - eps), 0, n - 1).astype(int), np.clip(np.floor(u + eps), 0, n - 1).astype(int)
    for part, row0 in (("top", 0), ("bottom", 32)):
        x0, y0, x1, y1 = R[part]
        shown = img[y0:y1, x0:x1, :3].astype(int)
        (tx0, tx1), (ty0, ty1) = texels(x0, x1, w), texels(y0, y1, 32)
        ok = np.zeros(shown.shape[:2], bool)
        for ty in (ty0, ty1):
            for tx in (tx0, tx1):
                ok |= np.all(shown == comp[row0 + ty][:, tx], axis=2)
        if part == "top":
            # the emblems: frame x Wg - 75 .. Wg - 17 (the presentation spec's 3.4), a live frame's from the wiki's
            # at right[0], Wg - 106 (rewind-spec.md 9.4); bar texels from 128 less
            ok[:, (tx1 >= f["Wg"] - (107 if live else 76) - 128) & (tx0 < f["Wg"] - 16 - 128)] = True
        bad = int((~ok).sum())
        assert bad == 0, f"({step}) {bad} of {ok.size} pixels of the {part} bar differ from bar.js on {pack.name}"
        said.append(f"{part} {ok.size} px")
    row[key] = ", ".join(said) + " equal to bar.js" + (f" (energy {d['frame']['bar']['e']:g}, metal {d['frame']['bar']['m']:g})"
                                                         if live else "") + \
        (f", the top bar of layout side {d['frame']['top_side']}" if kind == "takeover" else "")
    print(f"wiki mods: ({step}) {entry}/{demo} at tick {tick} on {pack.name}, side {d['ctx']['side']}: the {row[key]}")


def mods_setup(tacompat, setup, dll, out):
    """(w1)..(w5) on one setup: its folder as a player has it, started on a private Xvfb and walked
    into a skirmish, the wiki opened on both entries. The row, passed or with why it failed."""
    from PIL import Image
    row = {"setup": setup["name"], "boxes": [], "pass": False}
    out.mkdir(parents=True, exist_ok=True)
    mod, pack = pack_of(setup["name"])
    row["pack"] = mod
    xv = private_xvfb(MODS_SCREEN)
    try:
        inst = tacompat.prepare_wine(setup, dll, xv.tacompat_display, suffix="-wk")
    except BaseException:
        tacompat.stop_xvfb(xv)
        raise
    caps = talog.CapWatch(inst["gamedir"])      # read once the game has stopped
    g = tacompat.start_wine(inst, xv.tacompat_display, display_server=xv)
    display, gamedir, t0, seen = g["display"], inst["gamedir"], time.time(), set()

    def poll(step):
        """The display polled: any top-level window that is not the game's own, the crash report,
        the process."""
        tacompat.new_boxes(display, seen, row["boxes"], t0)
        assert not row["boxes"], f"({step}) a box on the display: {row['boxes']}"
        assert not (gamedir / "ErrorLog.txt").exists(), f"({step}) ErrorLog.txt was written"
        assert g["proc"].poll() is None, f"({step}) the game exited"
        refused = caps.sweep()
        assert not refused, f"({step}) {talog.CAP_FAILED} an allocation: {refused[0]}"

    def screen_grab(name):
        """The whole private display, so a box beside the game would be in the picture too."""
        r = subprocess.run(["import", "-display", f":{display}", "-window", "root", str(out / name)],
                           capture_output=True, text=True, timeout=60)
        assert r.returncode == 0, f"import: {r.stderr.strip()}"

    try:
        end = time.monotonic() + tacompat.POLL_S
        while "MAINMENU" not in (tacompat.tacli("ui", inst["name"], timeout=15).stdout.splitlines() or [""])[0]:
            poll("w1")
            assert time.monotonic() < end, "(w1) the main menu never came up"
            time.sleep(2)
        why = tacompat.wine_skirmish(inst["name"], g["proc"])
        assert why is None, f"(w1) {why}"
        poll("w1")
        print(f"wiki mods: {setup['name']}: (w1) a skirmish on {tacompat.BATTLE_MAP}")

        c = Wiki.__new__(Wiki)
        c.attach(inst["name"])
        live_sidebar(c, inst, pack, out, row)
        poll("b1")
        start = c.mark()
        d = c.open_wiki(expect_pause=True)
        row["screen"] = "%dx%d" % tuple(d["game"])
        row["load"] = wait_line(c, start, r"wiki3d: loaded in", "(w2) the 3D asset load", 180).split("wiki3d: ", 1)[1]
        rep, ask = gamedir / "tagpu_wiki3d.json", gamedir / "tagpu_wiki3d.dump"
        rep.unlink(missing_ok=True)
        ask.write_text("")
        end = time.monotonic() + 60
        while True:
            try:
                report = json.loads(rep.read_text())
                break
            except (OSError, ValueError):
                assert time.monotonic() < end, "(w2) no whole tagpu_wiki3d.json within 60 s"
                time.sleep(LOOK_S)
        (out / "tagpu_wiki3d.json").write_text(json.dumps(report, indent=1))
        row["report"] = report
        poll("w2")
        print(f"wiki mods: {setup['name']}: (w2) {row['load']}; {len(report['mounts'])} mounts")
        # (w2t) the tech tree's load, last on the loader's thread: every side, unit and picture of the setup's pack
        # (gfx.py tech_pack; tools/wiki/assetcheck.py --side pairs the two field for field natively)
        tech = wait_line(c, start, r"wikitech: (loaded in|no tech tree)", "(w2t) the tech tree's load", 180)
        tree = json.loads((pack / "techtree" / "tree.json").read_text())
        want = (len(tree["sides"]), len(tree["units"]), sum(1 for u in tree["units"].values() if u["pic"]))
        got = re.search(r"(\d+) sides, (\d+) units, (\d+) pictures", tech)
        assert got and tuple(map(int, got.groups())) == want, \
            f"(w2t) the tech tree's load is not the pack's {want} sides, units and pictures: {tech}"
        row["tech"] = tech.split("wikitech: ", 1)[1]
        print(f"wiki mods: {setup['name']}: (w2t) {row['tech']}")
        # (w2m) the tree's models, after it: every unit of the tree resolved or refused, and a model for each unit the
        # pack has a mesh of but those with a piece past the bake's bounds (assetcheck.py --side pairs them by name)
        t3 = wait_line(c, start, r"wikitech3d: (loaded in|NOT loaded)", "(w2m) the tech tree's models' load", 180)
        got = re.search(r"(\d+) of (\d+) unit types resolved", t3)
        meshes = len(list((pack / "techtree" / "units").glob("*.0.bin")))
        assert got and int(got.group(2)) == len(tree["units"]) and meshes - 8 <= int(got.group(1)) <= meshes, \
            f"(w2m) the models' load is not the pack's {len(tree['units'])} units with {meshes} meshes: {t3}"
        row["tech3d"] = t3.split("wikitech3d: ", 1)[1]
        print(f"wiki mods: {setup['name']}: (w2m) {row['tech3d']}")

        row["stages"], row["types"], row["drawn"] = {}, {}, {}
        for entry, demo, tick in MODS_SHOTS:
            ppm, armed = shoot(c, out, None, entry, demo, tick, None, name=f"{entry}-d{demo}-t{tick}.game.ppm",
                               window=False)
            Image.open(ppm).save(ppm.with_suffix(".png"))
            ppm.unlink()
            sid = stage_of(entry, demo)
            ln = wait_line(c, start, rf"wiki3d: stage {re.escape(sid)}: the ground", f"(w3) no ground line for {sid}")
            row["stages"][sid] = ln.split(f"stage {sid}: ", 1)[1]
            ln = wait_line(c, start, rf"wiki3d: {entry}: the types in 3D:", f"(w3) no types line for {entry}")
            row["types"][entry] = ln.split(f"{entry}: ", 1)[1]
            # the frames of this stage alone, at rest; (w5) judges how many drew the image
            got = drawn_window(c, f"(w3) {entry}", want_all=None)
            row["drawn"][sid] = got[:2]
            screen_grab(f"{entry}-d{demo}-t{tick}.screen.png")
            poll("w3")
            print(f"wiki mods: {setup['name']}: (w3) {entry} demo {demo} tick {tick}: "
                  f"{armed.split('wiki3d: ', 1)[1]}; {row['stages'][sid]}; {row['types'][entry]}; "
                  f"{got[0]} of {got[1]} frames drew the image")
        stage_sidebar(c, display, gamedir, pack, out, row)
        poll("b4")
        mods_bars(c, display, pack, out, row)
        poll("w6")
        mods_bars(c, display, pack, out, row, "live")
        poll("w7")
        mods_bars(c, display, pack, out, row, "takeover")
        poll("w8")
        kinds, opened = tech_panels(c, "(t3)")
        poll("t3")
        print(f"wiki mods: {setup['name']}: (t3) the Tech tree's panels of every kind opened, {len(opened)} panels: "
              f"{', '.join(kinds)} ({' > '.join(opened)})")
        c.keys("esc")
        wait_dump(c, lambda d: not d["open"], "(w4) Esc did not close the window")
        time.sleep(2)
        poll("w4")
        # (w5) the claim: a ground the report resolved is drawn in 3D on every frame, one it did not
        # is the whitebox on every frame
        for st in report["stages"]:
            e = f"{st['entry']}.{st['scene']}"
            if e not in row["stages"]:
                continue
            in3d = row["stages"][e].startswith("the ground in 3D")
            assert in3d == bool(st["ok"]), f"(w5) {e}: the report says ok={st['ok']}, the stage `{row['stages'][e]}`"
            drew, of = row["drawn"][e]
            assert (drew == of) if st["ok"] else (drew == 0), f"(w5) {e}: {drew} of {of} frames drew the image"
        row["pass"] = True
        print(f"wiki mods: {setup['name']}: (w4, w5) each stage drew what the report resolved; no box, "
              "no crash report, the game alive")
    except CHECK_FAILURES as e:
        row["why"] = str(e)
        print(f"wiki mods: {setup['name']}: FAILED: {e}", file=sys.stderr)
        try:
            screen_grab("failure.screen.png")
        except Exception:
            pass
    finally:
        tacompat.stop_wine(g)
        logs = sorted((gamedir / "log").glob("tagpu*.log"), key=lambda f: f.stat().st_mtime) \
            if (gamedir / "log").is_dir() else []
        if logs:
            shutil.copyfile(logs[-1], out / "tagpu.log")
    # the game has stopped: a refusal of the GPU memory cap anywhere in it fails the setup
    refused = caps.failure(setup["name"])
    if refused and talog.CAP_FAILED not in row.get("why", ""):
        row["pass"], row["why"] = False, "; ".join(filter(None, (refused, row.get("why"))))
        print(f"wiki mods: {setup['name']}: FAILED: {refused}", file=sys.stderr)
    return row


def mods_table(rows):
    """Per setup: the archive each ground source, feature and unit came from, and what fell back."""
    def arc(p):
        return p.replace("\\", "/").rsplit("/", 1)[-1] if p else "-"
    for r in rows:
        rep = r.get("report") or {}
        print(f"== {r['setup']}: {'PASS' if r['pass'] else 'FAIL - ' + r.get('why', '')}")
        print(f"   {r.get('load')}; the screen {r.get('screen')}; boxes: {r['boxes'] or 'none'}; "
              f"the first mounts {[arc(m['archive']) for m in rep.get('mounts', [])][:4]}")
        print(f"   sidebar ({r.get('pack')}'s pack): the engine's {r.get('live')}; the layout {r.get('layout')}; "
              f"the stage {r.get('stage')}; the lock {r.get('lock')}; the frame's bars {r.get('bars')}; "
              f"the live frame's {r.get('live_bars')}; the takeover's {r.get('takeover_bars')}")
        for st in rep.get("stages", []):
            srcs = "; ".join(f"{s['map']} <- {arc(s['from'])}" + ("" if s["ok"] else f" ({s['why']})")
                             for s in st.get("sources", []))
            feats = sorted({f"{f['name']} <- {arc(f.get('from'))}/{arc(f.get('gaf_from'))}" + ("" if f["ok"] else " MISS")
                            for f in st.get("features", [])})
            sid = f"{st['entry']}.{st['scene']}"
            print(f"   stage {sid}: ok={st['ok']} {st.get('why') or ''} | {srcs} | {', '.join(feats)}")
            print(f"     drawn: {r.get('stages', {}).get(sid)}; {r.get('drawn', {}).get(sid)} frames")
            print(f"     {r.get('types', {}).get(st['entry'])}")
        for u in rep.get("units", []):
            md = u.get("model") or {}
            tex = sorted({arc(t.get("from")) for t in md.get("textures", []) if t.get("from")})
            print(f"   unit {u['name']}: ok={u['ok']} fbi <- {arc(u.get('from'))}, 3do <- {arc(md.get('from'))}, "
                  f"cob <- {arc(u.get('script_from'))}, textures <- {', '.join(tex) or '-'}"
                  + ("" if u["ok"] else f" - {u.get('why')}"))


def mods(names, shots, keep=False):
    """(w1)..(w5) per setup, one at a time under the run lock; a setup that passes has its instance removed,
    unless `keep`."""
    assert shots, "mods needs --shots DIR"
    sys.path.insert(0, str(TREE / "tools/compat"))
    import tacompat
    runlock.hold(TREE, f"wiki_regression mods ({','.join(names)})", 1, suite="wiki")     # one setup at a time
    byname = {s["name"]: s for s in tacompat.load_json("setups.json")["setups"]}
    unknown = [n for n in names if n not in byname]
    assert not unknown, f"no such setup in tools/compat/setups.json: {unknown}"
    dll = tacompat.snapshot_dll(TREE / "tagpu/ddraw/ddraw.dll")
    rows = []
    for n in names:
        rows.append(mods_setup(tacompat, byname[n], dll, shots / n))
        if rows[-1]["pass"] and not keep:
            for why in tacompat.drop_instances(tacompat.inst_name(n, "-wk")):
                print(f"wiki mods: {n}: the instance stays: {why}")
        (shots / "rows.json").write_text(json.dumps(rows, indent=1, default=str))
    mods_table(rows)
    bad = [r["setup"] for r in rows if not r["pass"]]
    assert not bad, f"failed on {bad}"


# the gate's shards of the simparity run (simparity.mjs --shard): its work items, dealt longest first by the costs of
# its last full run (build/simparity-costs.json), each shard keeping its three builds' hosts busy (simparity.mjs's
# header, THE COST)
SIMPARITY_SHARDS = 10
# and of each simcheck run (simcheck.mjs --shard): the fixture's 16 contexts, 8 without the scripts then 8 with them,
# four to a process, two of each kind
SIMCHECK_SHARDS = 4
# and of stagecheck (stagecheck.mjs --shard): its 16 passes, four to a process; alone it spends ~104 s playing and
# measuring, then 27 to 91 s a pass (MEASURED 2026-11-03, 1115 s in all), so a shard takes some 190 to 300 s
STAGECHECK_SHARDS = 4
# THE OFFLINE CHECKS' WEIGHT, the slots of the run lock each holds while it runs (tools/runlock.py, OFFLINE WORK): the
# processes it keeps busy at once. A simparity check sends each request to its three builds' hosts and then reads
# their answers (hostchan.cjs tee), so the three compute at once while node waits; every other check is node and at
# most one child it waits for, a host behind the synchronous channel (hostchan.cjs) or a spawnSync, so one at a time.
# [Read from the sources, not measured.]
SIMPARITY_HOSTS = 3


def offline_weight(cmd):
    """The slots the offline check `cmd` holds while it runs: SIMPARITY_HOSTS for simparity's parity run, else 1."""
    return SIMPARITY_HOSTS if any(str(c).endswith("simparity.mjs") for c in cmd) else 1


def offline_runs(shards=1, check_shards=1):
    """OFFLINE_CHECKS: every check of the wiki that plays no game, as (name, argv) -- the mockup's demos on the
    fixture, without a sidebar and on each side pack present (tools/wiki/sidepacks.py builds them, gitignored), then
    the DLL's code against the mockup's and against itself: the simulation in its three builds, native, sanitized and
    under Wine as the DLL is built (simparity), the text's fill natively and under Wine (textparity), the sidebar's
    column (sidecheck), the stage's ops (stagecheck), the 3D scene
    (scenecheck), the tech tree's drawing and hit test on each pack's tree (techcheck) and the window's load-time
    check over every pack's castings (wikilaycheck --check-only). None of
    them plays a game, and none writes what another reads: they run in any order, at once. None reads what a game
    lane writes either -- they read the tree, art/, the packs and build/simparity-costs.json, and build their programs
    in temporary folders or under names of their own in tagpu/ddraw/tests/, where a game lane writes its shots, its
    instance, scratch files named by its pid and assetcheck's program -- so the gate starts them before its game lanes. `shards` splits the
    simparity run, `check_shards` each simcheck run and stagecheck into that many processes, which together check what
    one does. The longest come first, as a pool starts the checks in this order."""
    packs = sorted(d for d in (TREE / "tools/wiki/mockup/gfx/side").glob("*") if (d / "side.json").is_file())
    wiki = TREE / "tools/wiki"
    checks = [("simcheck", [wiki / "simcheck.mjs"]), ("simcheck --null-layout", [wiki / "simcheck.mjs", "--null-layout"])]
    checks += [(f"simcheck --pack {d.name}", [wiki / "simcheck.mjs", "--pack", d]) for d in packs]
    runs = [("stagecheck", [wiki / "stagecheck.mjs"])] if check_shards == 1 else \
        [(f"stagecheck --shard {k}/{STAGECHECK_SHARDS}", [wiki / "stagecheck.mjs", "--shard", f"{k}/{STAGECHECK_SHARDS}"])
         for k in range(1, STAGECHECK_SHARDS + 1)]
    runs += checks if check_shards == 1 else [(f"{name} --shard {k}/{check_shards}", [*cmd, "--shard", f"{k}/{check_shards}"])
                                             for name, cmd in checks for k in range(1, check_shards + 1)]
    runs += [("simparity", [wiki / "simparity.mjs"])] if shards == 1 else \
        [(f"simparity --shard {k}/{shards}", [wiki / "simparity.mjs", "--shard", f"{k}/{shards}"]) for k in range(1, shards + 1)]
    runs += [("textparity", [wiki / "textparity.mjs"]), ("textparity --wine", [wiki / "textparity.mjs", "--wine"]),
             ("sidecheck", [wiki / "sidecheck.mjs"]), ("scenecheck", [wiki / "scenecheck.mjs"]),
             ("techcheck", [wiki / "techcheck.mjs"])]
    runs = [(name, ["node", *cmd]) for name, cmd in runs]
    runs += [("wikilaycheck --check-only", [sys.executable, wiki / "wikilaycheck.py", "--check-only"])]
    if not packs:
        print("wiki offline: no side pack present (tools/wiki/sidepacks.py builds them): the mods' runs are left out")
    return runs


def under_wine(cmd):
    """Whether an offline check runs a build under Wine: one given --wine, and simparity, whose three builds include
    the Wine one"""
    return "--wine" in map(str, cmd) or any(str(c).endswith("simparity.mjs") for c in cmd)


def git_dir():
    """This worktree's own git directory (the main checkout's `.git`, a linked worktree's `.git/worktrees/<name>`),
    which no other worktree reaches."""
    return Path(subprocess.run(["git", "-C", str(TREE), "rev-parse", "--absolute-git-dir"], capture_output=True,
                               text=True, check=True).stdout.strip())


def wine_prefix():
    """The prefix the offline checks' Wine builds run in (textparity --wine, simparity's `wine` build): the
    repository's one `wikigate-wine`, which shares no file with any other prefix, made the first time
    (tools/wiki/wineprefix.py, THE INVARIANT)."""
    sys.path.insert(0, str(TREE / "tools/wiki"))
    import wineprefix
    return wineprefix.ensure(TREE)


def offline_one(name, cmd, popen=subprocess.Popen, env=None, done=lambda p: None, bound=None, keep=()):
    """One offline check to its end: its verdict line printed, and its exit code -- 2 is a check that could not run,
    which fails like one that differs. `popen` starts it and `done` lets it go: the gate's own (Lanes), which end
    it with the gate; past `bound` seconds it is hung, ended and fails. `keep` are descriptors it inherits: its
    offline phase's slots (runlock.Workers.fds), which it then holds until it exits."""
    t0 = time.monotonic()
    p = popen(list(map(str, cmd)), stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, cwd=TREE, env=env,
              pass_fds=keep)
    try:
        stdout, stderr = p.communicate(timeout=bound)
    except subprocess.TimeoutExpired:
        Lanes.end(p)
        stdout, stderr = p.communicate()
        print(f"wiki offline: {name}: FAILED (still running after {bound} s, ended)", flush=True)
        return 124, f"still running after {bound} s, ended"
    finally:
        done(p)
    # the check's own verdict, the line it starts with its name (sidecheck prints its packs after it), else the last
    out = stdout.strip().splitlines() or stderr.strip().splitlines() or [""]
    own = Path(str(cmd[1])).stem + ":"
    last = next((ln for ln in out if ln.startswith(own)), out[-1])
    verdict = "passed" if p.returncode == 0 else "CANNOT RUN" if p.returncode == 2 else "FAILED"
    print(f"wiki offline: {name}: {verdict} ({p.returncode}, {time.monotonic() - t0:.0f} s): {last[:300]}", flush=True)
    return p.returncode, last[:300]


def offline_checks(jobs):
    """offline_runs as the gate shards them, each to its end whatever another said, the Wine ones in wine_prefix(), on
    at most `jobs` slots of the run lock and at least the heaviest check's (tools/runlock.py, OFFLINE WORK): each
    check holds its offline_weight of them while it runs."""
    import concurrent.futures
    runs = offline_runs(SIMPARITY_SHARDS, SIMCHECK_SHARDS)
    wenv = {**os.environ, "WINEPREFIX": str(wine_prefix())} if any(under_wine(c) for _, c in runs) else os.environ
    with runlock.offline(TREE, "wiki_regression offline", jobs, max(offline_weight(c) for _, c in runs)) as phase:
        print(f"wiki offline: {len(runs)} checks on {phase.n} slots of the run lock", flush=True)

        def one(name, cmd):
            with phase.share(offline_weight(cmd)):
                return offline_one(name, cmd, env=phase.environ(wenv if under_wine(cmd) else os.environ),
                                   keep=phase.fds())[0]
        with concurrent.futures.ThreadPoolExecutor(max_workers=phase.n) as pool:
            codes = list(pool.map(lambda nc: one(*nc), runs))
    failed = [name for (name, _), code in zip(runs, codes) if code]
    assert not failed, f"the offline checks {', '.join(failed)} did not pass"


GATE_MODES = ("sp", "page", "demos", "try", "asset", "stage3d", "units", "cursor", "watch", "rewind", "takeover", "players",
              "techtree")
GATE_SHOTS = {"demos", "stage3d", "units", "cursor", "watch", "rewind", "takeover", "players"}    # the modes that take --shots DIR
GATE_RES = "1920x1080"                                  # each game lane's private display, and so its game's screen
GATE_LANE_S = 3600                                      # a lane still running after this is hung, not slow: the
                                                        # slowest, units, takes some 750 s alone and 863 s at -j 6
GATE_STOP_S = 120                                       # a lane asked to stop (SIGINT, which runs its finally blocks:
                                                        # the game stopped, its X server and levers put back) is
                                                        # killed if it has not exited by then
GATE_VERDICT = re.compile(r"wiki regression (\w+: passed|FAILED)|wiki mods: \S+: (FAILED|\(w4, w5\))")


class Lanes:
    """Every process the gate starts, each in a session of its own, so the gate can end each with all it started: on
    any way out, a signal included, it stops starting lanes and ends every live one before it returns. The run lock
    does not rest on that: each game lane's process holds it itself (gate_lane), so it cannot go while one plays,
    however the gate leaves."""

    def __init__(self):
        import threading
        self.lock, self.live, self.stopping = threading.Lock(), set(), False

    def popen(self, cmd, **kw):
        with self.lock:
            if self.stopping:
                raise OSError("the gate is stopping: no new lane")
            p = subprocess.Popen(cmd, start_new_session=True, **kw)
            self.live.add(p)
        return p

    def done(self, p):
        with self.lock:
            self.live.discard(p)

    @staticmethod
    def end(p):
        """SIGINT to the process's session, then SIGKILL past GATE_STOP_S."""
        for sig, wait in ((2, GATE_STOP_S), (9, None)):
            if p.poll() is not None:
                return
            try:
                os.killpg(p.pid, sig)
            except ProcessLookupError:
                return
            try:
                p.wait(timeout=wait)
            except subprocess.TimeoutExpired:
                pass

    def end_all(self):
        """Every live lane asked at once, then killed together past one GATE_STOP_S: never one wait a lane."""
        with self.lock:
            self.stopping = True
            live = list(self.live)
        for p in live:
            try:
                os.killpg(p.pid, 2)
            except ProcessLookupError:
                pass
        deadline = time.monotonic() + GATE_STOP_S
        for p in live:
            try:
                p.wait(timeout=max(0.0, deadline - time.monotonic()))
            except subprocess.TimeoutExpired:
                pass
        for p in live:
            if p.poll() is None:
                try:
                    os.killpg(p.pid, 9)
                except ProcessLookupError:
                    pass
                p.wait()


def gate_lane(lanes, cmd, log, env, keep=()):
    """One lane's process to its end, everything it says into `log`: its exit code and its verdict line, the last
    line naming the regression's verdict, else the last it printed. A lane past GATE_LANE_S is ended and fails.
    `keep` are descriptors the process inherits: a game lane's are the run lock's (runlock.fds), by which it holds
    the lock until it exits, whatever the gate does meanwhile (runlock, A HOLD THAT ENDS BEFORE THE PROCESS)."""
    with open(log, "w") as f:
        p = lanes.popen(list(map(str, cmd)), stdout=f, stderr=subprocess.STDOUT, cwd=TREE, env=env, pass_fds=keep)
        try:
            code = p.wait(timeout=GATE_LANE_S)
        except subprocess.TimeoutExpired:
            lanes.end(p)
            return 124, f"still running after {GATE_LANE_S} s, ended"
        finally:
            lanes.done(p)
    lines = [ln for ln in Path(log).read_text(errors="replace").splitlines() if ln.strip()]
    said = [ln for ln in lines if GATE_VERDICT.match(ln)]
    return code, (said or lines or [""])[-1][:300]


def gate_instance_name(mode):
    """The game lane `mode`'s instance, carrying the run's tag (tools/runlock.py, TAGS): two gates at
    once never share one, and gate_instance's removal reaches only a dead run's instance of the same
    name."""
    return f"wikigate-{runlock.tag()}-{mode}"


def gate_instance(name, *create):
    """The instance `name` made afresh. Its registry hives are its own (tacli clone_prefix copies them), so lanes
    running at once share no hive, and the copies are whole: no prefix links the template's hives, so Wine only ever
    replaces them whole (tacli clone_prefix, EVERY HIVE HAS ONE LINK)."""
    if tacli_api().Instance(name).exists:
        tacli("rm", name, "--force", timeout=120)
    tacli("create", name, *create, timeout=300)
    return tacli_api().Instance(name)


def gate_tree_hold():
    """One gate a worktree: an exclusive flock(2) on `wikigate.lock` in this worktree's own git directory, waited for
    while another gate of this worktree runs and held by this process until it exits (the returned file). The run
    lock does not order two gates' offline lanes, and those of one worktree build into the same files
    (tagpu/ddraw/tests/*.exe, build/simparity-costs.json)."""
    import fcntl
    path = git_dir() / "wikigate.lock"
    f = open(path, "a+")
    try:
        fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        t0 = time.monotonic()
        print(f"wiki gate: another gate is running in this worktree ({path}); waiting for its end", flush=True)
        fcntl.flock(f, fcntl.LOCK_EX)
        print(f"wiki gate: the other gate ended after {time.monotonic() - t0:.0f} s", flush=True)
    return f


# RESUMING A GATE. Each lane's result is written the moment the lane ends, into `<shots>/verdicts/<kind>-<lane>.json`,
# written beside and renamed over (tacompat.py's pattern), so a lane the gate did not finish has none. `gate --resume`
# plays in the --shots folder an earlier sitting left: a lane whose pass or fail is kept there under this sitting's key
# is read back, every other lane is played whole, its log and shots folder emptied first. A fail is kept as a fail: a
# resume never plays a failed lane again. A gate without --resume starts with no verdict file.
#
# THE KEY is what a lane's result depends on besides its own command, which the tree holds: the tree (HEAD, with a
# worktree git sees no change in; a sitting on a dirty tree is never resumed), the DLL the game lanes install
# (tagpu/ddraw/ddraw.dll, hashed less the time it was linked, which `make` changes at every run: tools/dllkey.py,
# whose other bytes are the same for the same tree, so a rebuild between sittings keeps the key), the inputs outside the tree that the lanes read by offline_runs' own account -- the mockup's
# graphics and side packs (tools/wiki/mockup/gfx/, every file's hash) and simparity's dealt costs
# (build/simparity-costs.json, which decide what each simparity shard checks) -- and the game lanes' screen. A kept
# result whose key differs is refused, naming each field that differs, and its lane played again. What neither the tree
# nor those files hold -- the retail install, Wine and the offline checks' prefix -- is the reference setup's, the same
# for both sittings.
#
# WHAT A STOP LEAVES. A lane's verdict is written only when it ends as a pass or a fail (a check that could not run, exit
# 2, is played again) with the gate not stopping. Every lane is a process in a session of its own (Lanes), so a Ctrl-C
# or SIGTERM reaches the gate alone; the gate ends its lanes only through Lanes.end_all, which marks the gate stopping
# before it signals any of them. A lane the stop ended therefore finds the mark set when its process has exited, and
# keeps nothing: by construction no kept result is one a stop touched.

GATE_VERDICTS = "verdicts"


def write_atomic(path: Path, text: str):
    """`text` at `path` whole or not at all: written beside it, flushed to the disk, renamed over."""
    tmp = path.with_name(path.name + ".tmp")
    with open(tmp, "w") as f:
        f.write(text)
        f.flush()
        os.fsync(f.fileno())
    os.replace(tmp, path)


def file_md5(path) -> "str | None":
    """The file's MD5, None when there is no such file."""
    import hashlib
    h = hashlib.md5()
    try:
        with open(path, "rb") as f:
            for chunk in iter(lambda: f.read(1 << 20), b""):
                h.update(chunk)
    except FileNotFoundError:
        return None
    return h.hexdigest()


def folder_digest(d: Path) -> "str | None":
    """One digest of every file under `d`, by its path and its MD5; None when there is no such folder."""
    import hashlib
    if not d.is_dir():
        return None
    h = hashlib.sha256()
    for f in sorted(p for p in d.rglob("*") if p.is_file()):
        h.update(f"{f.relative_to(d)}\0{file_md5(f)}\n".encode())
    return h.hexdigest()


def gate_key(tree=TREE) -> dict:
    """The fields of every lane's key but its name (RESUMING A GATE); `tree` None when git sees a change in the
    worktree, tracked or untracked."""
    st = subprocess.run(["git", "-C", str(tree), "status", "--porcelain"], capture_output=True, text=True)
    head = subprocess.run(["git", "-C", str(tree), "rev-parse", "HEAD"], capture_output=True, text=True)
    clean = st.returncode == 0 and not st.stdout.strip() and head.returncode == 0
    return {"tree": head.stdout.strip() if clean else None,
            "dll": dllkey.digest(tree / "tagpu/ddraw/ddraw.dll"),
            "gfx": folder_digest(tree / "tools/wiki/mockup/gfx"),
            "costs": file_md5(tree / "build/simparity-costs.json"),
            "res": GATE_RES}


def verdict_path(shots: Path, kind: str, name: str) -> Path:
    """A lane's verdict file: its kind and its name, every character but a letter, a digit, '.' and '-' a '_'."""
    return shots / GATE_VERDICTS / (kind + "-" + re.sub(r"[^A-Za-z0-9.-]", "_", name) + ".json")


def key_differs(then: dict, now: dict) -> list:
    """The fields of two keys that differ, by name."""
    return [k for k in sorted(set(then) | set(now)) if then.get(k) != now.get(k)]


def kept_lanes(shots: Path, lanes, key: dict, say=print) -> dict:
    """{(kind, name): (kind, name, code, line)} of each lane of `lanes` ((kind, name) pairs) whose pass or fail `shots`
    keeps under `key` with its name; each refused one said, by the fields that differ."""
    got = {}
    for kind, name in lanes:
        f = verdict_path(shots, kind, name)
        if not f.is_file():
            continue
        try:
            doc = json.loads(f.read_text())
        except (OSError, ValueError) as e:
            say(f"wiki gate: {kind} {name}: the kept result is refused, {f.name} unreadable: {e}; played again")
            continue
        differ = key_differs(doc.get("key") or {}, {**key, "lane": f"{kind} {name}"})
        if differ or doc.get("code") in (None, 2):
            why = f"its key differs: {', '.join(differ)}" if differ else f"its exit code is {doc.get('code')}"
            say(f"wiki gate: {kind} {name}: the kept result is refused, {why}; played again")
            continue
        got[(kind, name)] = (kind, name, doc["code"], doc["line"])
    return got


def keep_lane(shots: Path, key: dict, kind: str, name: str, code: int, line: str):
    """A lane's verdict file (RESUMING A GATE): its exit code and its verdict line under its key."""
    f = verdict_path(shots, kind, name)
    f.parent.mkdir(parents=True, exist_ok=True)
    write_atomic(f, json.dumps({"key": {**key, "lane": f"{kind} {name}"}, "code": code, "line": line}, indent=1) + "\n")


# THE GAME LANES START LONGEST FIRST, by the median of each lane's last finished times in the runs journal (tarun's
# history.jsonl, the figures the runs viewer estimates from), a lane with none first, since it may be the longest: the
# longest lane, `players` (median 23 min), was queued twelfth of eighteen behind -j 6 and started 46 minutes into a
# 64-minute gate (MEASURED 2026-11-13 in the journal, 28 runs). The order changes when a lane starts, never what it
# finds: each lane is a process of this script with its own command line, on an instance of its own carrying the
# run's tag (gate_instance_name: wikigate-<tag>-<mode>; a mods setup's prepare_wine instance, tacompat.inst_name(setup,
# "-wk")), on an X server of its own (private_xvfb, reserved by -displayfd), writing only its own log
# (<shots>/<mode>.log, <shots>/mods-<setup>.log), its own shots folder (<shots>/<mode>, <shots>/mods/<setup>) and its
# own verdict file; the offline lanes read nothing a game lane writes (offline_runs). What they share is the machine,
# which -j and the run lock's games() bound whatever the order.

def game_lane_order(lanes, history) -> list:
    """`lanes`, (kind, name) game lanes, longest first by `history` (tarun.load_history's {(kind, name, variant):
    [seconds]}); those with no history first, in the order given."""
    import statistics
    import tarun

    def expect(lane):
        past = history.get((*lane, ""))
        return statistics.median(past[-tarun.KEEP_HISTORY:]) if past else None
    return sorted(lanes, key=lambda lane: (expect(lane) is not None, -(expect(lane) or 0)))


def gate_schedule(offline, games, checks, pool, what, cleanup, tree=TREE, lanes=None, offline_slots=None):
    """The gate's lanes in the order they need: first the offline lanes, `offline`'s (weight, fn) each, on slots of
    the run lock of their own (runlock.offline, OFFLINE WORK): at most `offline_slots` (None: their weights' sum) and
    at least the heaviest lane's weight, waited for in the queue; each fn is called with that hold, on the `checks`
    pool, once it holds its weight of the grant (Workers.share), and the hold is let go when the last offline lane
    ends, whatever the game lanes wait for meanwhile. Then, when `games` is given, the run lock taken for `lanes`
    game lanes at once (None, its whole budget) -- waited for while other runs hold what it needs, the log saying
    so -- and `games` called with its descriptors (runlock.fds; () when the run this gate is part of holds the lock
    already) for the game lanes' processes to inherit, returning the game lanes as callables, submitted to `pool`. The
    game lanes' hold lasts from the first game lane's start to the last one's end and is released then; the offline
    lanes still running are waited for after it. Returns every lane's result, the offline lanes' first, each in the
    order given.
    On any way out by an exception `cleanup` runs first -- it ends every lane -- and both holds are released after it.
    The game lanes hold the lock themselves (gate_lane), and an offline lane's process its phase's slots
    (offline_one's `keep`), so a clean-up cut short cannot let another run in beside one still running. The gate's
    process holds the run lock by no other call, so a release is always these holds'.
    No more game lanes play at once than the run lock's games(), its GPU tokens: each waits its turn on a semaphore of
    that size, whatever `pool` holds."""
    import concurrent.futures
    import threading
    t0 = time.monotonic()
    off, played, phase = [], [], None
    try:
        if offline:
            weights = [w for w, _ in offline]
            print(f"wiki gate: {len(offline)} offline lanes wait for {max(weights)} to "
                  f"{offline_slots or sum(weights)} slots of the run lock ({runlock.lock_path(tree)})", flush=True)
            phase = runlock.offline(tree, f"{what}: offline lanes", offline_slots or sum(weights), max(weights))
            print(f"wiki gate: the offline lanes start on {phase.n} slots after {time.monotonic() - t0:.0f} s", flush=True)

            def lane(weight, fn):
                with phase.share(weight):
                    return fn(phase)
            off = [checks.submit(lane, w, fn) for w, fn in offline]
            # its tasks are leaves that wait on no run, so its slots go when they end, never held for the game lanes
            threading.Thread(target=lambda: (concurrent.futures.wait(off), phase.release()), daemon=True).start()
        if games:
            print(f"wiki gate: {len(off)} offline lanes started; the game lanes wait for the run lock "
                  f"({runlock.lock_path(tree)})", flush=True)
            took = runlock.hold(tree, what, lanes, suite="wiki")
            t1 = time.monotonic()
            at_once = threading.BoundedSemaphore(runlock.games())

            def bounded(g):
                # no more game lanes at once than the run lock's games(), its GPU tokens
                with at_once:
                    return g()
            print(f"wiki gate: the run lock {'taken' if took else 'already held by the run this gate is part of'} "
                  f"after {t1 - t0:.0f} s; the game lanes start, {runlock.games()} at once", flush=True)
            played = [f.result() for f in [pool.submit(bounded, g) for g in games(runlock.fds())]]
            runlock.release()
            left = sum(not f.done() for f in off)
            print(f"wiki gate: the game lanes ended after {time.monotonic() - t1:.0f} s; the run lock released"
                  + (f", {left} offline lanes still running" if left else ""), flush=True)
        return [f.result() for f in off] + played
    except BaseException:
        cleanup()
        runlock.release()
        if phase is not None:
            phase.release()
        raise


def gate(shots, jobs, offline_jobs, modes, setups, resume=False, keep=False):
    """Every part of the wiki's gate at once: the offline checks on at most `offline_jobs` slots of the run lock, the
    Wine ones in wine_prefix(), and on `jobs` workers, once the run lock is held, each game lane -- a mode on its
    own instance `wikigate-<tag>-<mode>` with its own registry and its own private X server, and a setup of the mods run
    (prepare_wine makes each its own) -- each a process of this script, so every lane is the command a serial run
    would give and says the same verdict. The runs viewer shows one step a lane.
    THE RUN LOCK covers the game lanes and the offline lanes in two holds (gate_schedule). The offline checks play no
    game and read nothing a game lane writes (offline_runs), so none waits for one: they take slots of their own,
    each its offline_weight, as soon as the queue grants them, and run beside other runs' games as they run beside
    this gate's own; their hold is let go when the last of them ends. The game lanes' instances and X servers are made
    under the lock, named with its tag: tacli's instances are one set for every worktree, and another gate's game
    lanes play on its own tag's names meanwhile. The gate declares its game lanes, `jobs` and no more than it has.
    The game lanes start longest first (game_lane_order). With `resume` the gate goes on with the one an earlier sitting
    left in `shots`: each lane kept there under this sitting's key is read back, not played (RESUMING A GATE).
    A game lane that passes removes its instances when it ends, the mods and mp lanes' prepare_wine ones included;
    a lane that fails or could not run keeps them for diagnosis, and with `keep` every lane does."""
    sys.path.insert(0, str(TREE / "tools/compat"))
    import concurrent.futures
    import functools
    import signal
    import tacompat
    import tarun
    tree_lock = gate_tree_hold()        # noqa: F841 -- held while this process lives
    shots.mkdir(parents=True, exist_ok=True)
    offline = offline_runs(SIMPARITY_SHARDS, SIMCHECK_SHARDS) if offline_jobs else []
    key = gate_key()
    if resume and key["tree"] is None:
        print("wiki gate: cannot resume: the worktree has uncommitted or untracked changes, and a kept lane is keyed "
              "by HEAD; commit first", file=sys.stderr)
        raise SystemExit(2)
    every = [("offline", n) for n, _ in offline] + [("game", m) for m in modes] + [("mods", n) for n in setups]
    kept = kept_lanes(shots, every, key) if resume else {}
    if not resume:
        shutil.rmtree(shots / GATE_VERDICTS, ignore_errors=True)
    for kind, name in every if resume else ():
        if kind != "offline" and (kind, name) not in kept:      # played again from no log and no shots
            (shots / f"{name if kind == 'game' else 'mods-' + name}.log").unlink(missing_ok=True)
            shutil.rmtree(shots / name if kind == "game" else shots / "mods" / name, ignore_errors=True)
    order = game_lane_order([lane for lane in every if lane[0] != "offline"], tarun.load_history("wiki_regression"))
    rank = {lane: k for k, lane in enumerate(order)}
    items = [("offline", [{"id": n, "pool": "offline", "order": k} for k, (n, _) in enumerate(offline)]),
             ("game", [{"id": m, "pool": "game", "order": rank[("game", m)]} for m in modes]),
             ("mods", [{"id": n, "pool": "game", "order": rank[("mods", n)]} for n in setups])]
    items = [it for it in items if it[1]]
    J = tarun.begin("wiki_regression", items, kind="gate", title=f"wiki gate ({len(modes)} modes, {len(setups)} "
                    f"setups, {len(offline)} offline checks) -j {jobs}", pools={"game": jobs, "offline": max(1, offline_jobs)},
                    gate=True)
    me = [sys.executable, "-u", str(Path(__file__).resolve())]
    lane_keep = ["--keep"] if keep else []
    env = dict(os.environ)
    lanes = Lanes()
    servers = set()             # the game lanes' X servers not yet stopped by their lane
    state = "stopped"

    def on_term(*_):
        raise KeyboardInterrupt("SIGTERM")

    def verdict(code):
        return "pass" if code == 0 else "unrun" if code == 2 else "fail"

    def settled(kind, name, code, line):
        """The lane's verdict file, when it ended as a pass or a fail with the gate not stopping (RESUMING A GATE)."""
        with lanes.lock:
            stopping = lanes.stopping
        if code != 2 and not stopping:
            keep_lane(shots, key, kind, name, code, line)
        return (kind, name, code, line)

    def lane_offline(name, cmd, wenv, phase):
        J.start("offline", name)
        try:
            code, line = offline_one(name, cmd, lanes.popen, phase.environ(wenv), lanes.done, GATE_LANE_S, phase.fds())
        except (Exception, SystemExit) as e:        # noqa: BLE001 -- the lane's verdict, never the gate's crash
            code, line = 2, f"could not run: {type(e).__name__}: {e}"
        J.finish("offline", name, verdict(code), line)
        return settled("offline", name, code, line)

    def lane_mode(mode, inst, xv, genv, keep):
        J.start("game", mode)
        try:
            cmd = me + [inst.name, mode, "--launch", "--res", GATE_RES] + (["--shots", shots / mode] if mode in GATE_SHOTS else [])
            code, line = gate_lane(lanes, cmd + lane_keep, shots / f"{mode}.log", genv, keep)
        except (Exception, SystemExit) as e:        # noqa: BLE001
            code, line = 2, f"could not run: {type(e).__name__}: {e}"
        finally:
            servers.discard(xv)
            tacompat.stop_xvfb(xv)
        if code == 0 and not lane_keep:
            for why in tacompat.drop_instances(inst.name):
                print(f"wiki gate: {mode}: the instance stays: {why}", flush=True)
        J.finish("game", mode, verdict(code), line)
        print(f"wiki gate: {mode}: {'passed' if code == 0 else 'FAILED'} - {line}", flush=True)
        return settled("game", mode, code, line)

    def lane_setup(name, genv, keep):
        J.start("mods", name)
        try:
            code, line = gate_lane(lanes, me + [name, "mods", "--shots", shots / "mods" / name] + lane_keep,
                                   shots / f"mods-{name}.log", genv, keep)
        except (Exception, SystemExit) as e:        # noqa: BLE001
            code, line = 2, f"could not run: {type(e).__name__}: {e}"
        J.finish("mods", name, verdict(code), line)
        print(f"wiki gate: mods {name}: {'passed' if code == 0 else 'FAILED'} - {line}", flush=True)
        return settled("mods", name, code, line)

    def game_lanes(keep):
        """The game lanes, made once the run lock is held: each mode's X server and instance, the instance's display
        pinned to its server when it is made. Their environment is taken now, RUNLOCK_HELD in it, so a lane's own
        runlock.hold sees the lock its process holds through `keep`, the lock's descriptors."""
        genv = dict(os.environ)
        made = {}
        for m in [name for kind, name in play if kind == "game"]:
            # held until the server is in `servers`, where the clean-up finds it: a signal between the two would
            # leave it running in a session of its own
            signal.pthread_sigmask(signal.SIG_BLOCK, {signal.SIGINT, signal.SIGTERM})
            try:
                xv = private_xvfb(GATE_RES)
                servers.add(xv)
            finally:
                signal.pthread_sigmask(signal.SIG_UNBLOCK, {signal.SIGINT, signal.SIGTERM})
            made[m] = (gate_instance(gate_instance_name(m), "--display", f":{xv.tacompat_display}"), xv)
        return [functools.partial(lane_mode, name, *made[name], genv, keep) if kind == "game" else
                functools.partial(lane_setup, name, genv, keep) for kind, name in play]

    def ignore_signals():
        # the clean-up runs to its end: a second Ctrl-C or SIGTERM inside it would leave lanes running past the gate,
        # so both are ignored until it is done
        signal.signal(signal.SIGINT, signal.SIG_IGN)
        signal.signal(signal.SIGTERM, signal.SIG_IGN)

    def end_lanes():
        ignore_signals()
        lanes.end_all()

    for kind, name, code, line in kept.values():
        J.finish(kind, name, verdict(code), f"kept: {line}")
        print(f"wiki gate: {kind} {name}: {'passed' if code == 0 else 'FAILED'}, kept from the earlier sitting - {line}",
              flush=True)
    play = [lane for lane in order if lane not in kept]
    offline_play = [(n, c) for n, c in offline if ("offline", n) not in kept]
    t0 = time.monotonic()
    old_int = signal.getsignal(signal.SIGINT)
    old_term = signal.signal(signal.SIGTERM, on_term)
    games = concurrent.futures.ThreadPoolExecutor(max_workers=max(1, jobs))
    checks = concurrent.futures.ThreadPoolExecutor(max_workers=max(1, offline_jobs))
    try:
        wenv = {**env, "WINEPREFIX": str(wine_prefix())} if any(under_wine(c) for _, c in offline_play) else env
        done = list(kept.values()) + gate_schedule(
            [(offline_weight(c), functools.partial(lane_offline, n, c, wenv if under_wine(c) else env))
             for n, c in offline_play],
            game_lanes if play else None, checks, games, f"wiki_regression gate (-j {jobs})", end_lanes,
            lanes=min(jobs, len(play)), offline_slots=offline_jobs)
        bad = [f"{kind} {name}" for kind, name, code, _ in done if code]
        state = "fail" if bad else "pass"
    except BaseException as e:
        state = "stopped" if isinstance(e, KeyboardInterrupt) else "unrun"
        raise
    finally:
        ignore_signals()
        games.shutdown(wait=True, cancel_futures=True)
        checks.shutdown(wait=True, cancel_futures=True)
        for xv in list(servers):
            tacompat.stop_xvfb(xv)
        J.end(state)
        signal.signal(signal.SIGTERM, old_term)
        signal.signal(signal.SIGINT, old_int)
    print(f"wiki gate: {len(done) - len(bad)} of {len(done)} lanes passed in {time.monotonic() - t0:.0f} s"
          f"{'; failed: ' + ', '.join(bad) if bad else ''}; the logs in {shots}")
    assert not bad, f"the lanes {', '.join(bad)} did not pass"


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("instance")
    p.add_argument("mode", choices=("sp", "page", "demos", "try", "recorded", "asset", "stage3d", "units", "cursor", "watch",
                                    "rewind", "takeover", "players", "techtree", "mp", "mods", "offline", "gate"))
    p.add_argument("--launch", action="store_true",
                   help="sp/recorded: launch on place-basic.json first, under the run lock")
    p.add_argument("--res", default="1920x1080", help="sp/recorded: the game's resolution")
    p.add_argument("--shot", help="sp, page, try: grab the presented frame with the window open to this PNG "
                                  "(page: on the second entry and its second demo, at (p2); try: one a demo, "
                                  "named <stem>-<entry>-<demo>, mid-replay)")
    p.add_argument("--shots", type=Path, help="demos: grab each entry's demo mid-play, and the mockup's, into this folder; "
                                              "stage3d, units: the captures of the wiki's target and the presented frames; "
                                              "watch: each Watching demo's frame, four beside the mockup's; "
                                              "rewind: four Rewind frames beside the mockup's; "
                                              "takeover: three Take over frames beside the mockup's; "
                                              "players: the Players demos' states beside the mockup's")
    p.add_argument("--jobs", "-j", type=int, default=6, help="gate: the game lanes played at once")
    p.add_argument("--offline-jobs", type=int, help="gate, offline: the most slots of the run lock the offline checks "
                                                    "hold, each check its weight (offline_weight), 0 for none in the "
                                                    "gate; by default the slots the game lanes leave of the budget "
                                                    "(a Vulkan lane's weight each, tools/runlock-lanes.cfg), and at "
                                                    "least 4; fewer when fewer are free")
    p.add_argument("--modes", default=",".join(GATE_MODES), help="gate: the single-player modes, each a lane")
    p.add_argument("--setups", default=",".join(MODS_SETUPS), help="gate: the mods run's setups, each a lane, '' for none")
    p.add_argument("--keep", action="store_true", help="gate, mp, mods: keep every instance; by default a lane or "
                                                       "setup that passes has its instances removed when it ends")
    p.add_argument("--resume", action="store_true", help="gate: go on with the gate an earlier sitting left in --shots "
                                                         "DIR: each lane whose pass or fail it kept under this sitting's "
                                                         "key is read back, every other one played (RESUMING A GATE)")
    a = p.parse_args()
    t0 = time.monotonic()
    stop = None
    try:
        offline_jobs = a.offline_jobs if a.offline_jobs is not None else \
            max(4, runlock.BUDGET - runlock.lane_slots("vulkan") * (a.jobs if a.mode == "gate" else 0))
        if a.mode == "offline":
            offline_checks(offline_jobs)
        elif a.mode == "gate":
            assert a.shots, "gate needs --shots DIR"
            gate(a.shots, a.jobs, offline_jobs, [m for m in a.modes.split(",") if m], [n for n in a.setups.split(",") if n],
                 a.resume, a.keep)
        elif a.mode == "mp":
            mp(a.instance, a.keep)
        elif a.mode == "mods":
            mods(MODS_SETUPS if a.instance == "all" else a.instance.split(","), a.shots, a.keep)
        else:
            if a.launch:
                stop = launched(a.instance, a.mode, a.res)
            c = Wiki(a.instance, {"ARMCK"})
            try:
                if a.mode == "sp":
                    sp(c, a.shot)
                elif a.mode == "page":
                    page(c, a.shot)
                elif a.mode == "demos":
                    demos(c, a.shots, a.res)
                elif a.mode == "try":
                    try_it(c, a.shot)
                elif a.mode == "asset":
                    asset(c)
                elif a.mode == "stage3d":
                    stage3d(c, a.shots, a.res)
                elif a.mode == "units":
                    units(c, a.shots, a.res)
                elif a.mode == "cursor":
                    cursor(c, a.shots, a.res)
                elif a.mode == "watch":
                    watch(c, a.shots, a.res)
                elif a.mode == "rewind":
                    rewind(c, a.shots, a.res)
                elif a.mode == "takeover":
                    takeover(c, a.shots, a.res)
                elif a.mode == "players":
                    players(c, a.shots, a.res)
                elif a.mode == "techtree":
                    techtree(c, a.shots, a.res)
                else:
                    recorded(c)
            finally:
                c.call("eye", "--release")
    except CHECK_FAILURES as e:
        print(f"wiki regression FAILED: {e}", file=sys.stderr)
        return 1
    finally:
        if stop:
            stop()
    # a game this run launched has stopped: a refusal of the GPU memory cap anywhere in it fails
    # the mode, whatever its checks saw (resource_regression, THE CAP'S REFUSALS)
    refused = cap_failure(a.instance) if stop else None
    if refused:
        print(f"wiki regression FAILED: {refused}", file=sys.stderr)
        return 1
    print(f"wiki regression {a.mode}: passed in {time.monotonic() - t0:.0f} s")
    return 0


if __name__ == "__main__":
    sys.exit(main())
