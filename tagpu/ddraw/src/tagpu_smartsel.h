#ifndef TAGPU_SMARTSEL_H
#define TAGPU_SMARTSEL_H
/* tagpu_smartsel.c -- smart box select, BAR's SmartSelect on TA's box. A left box-drag takes the
   army in the box -- every unit that moves and is not a builder -- and only when the box holds no
   army the mobile builders, and only when it holds neither the buildings. Keys held at the
   release: Shift adds everything in the box (no filter, never deselects); Alt keeps only the
   army's armed units; Z keeps only the types already selected; Ctrl deselects everything in the
   box. Everything here runs on the GAME thread, inside the in-play mouse handler 0x499200.
   Toggled by `smartselect=` in impure.cfg (tagpu_smartsel.on / .off); off, the box is stock's,
   Shift's toggle included. */

/* The box release's selection, in 0x48C390's place (tagpu_route.c's redirect of its one call,
   0x49944C): `rec` is the handler's copy of the mouse record. Returns 0x48C390's answer -- 0 when
   nothing is left selected, else 1 -- or -1 when the box is stock's (the option off, or no world
   view: out of play, or a puppet seat watched), and then the caller runs 0x48C390 itself. */
int tagpu_smartsel_box(const int* rec);

#endif
