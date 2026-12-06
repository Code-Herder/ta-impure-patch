#ifndef TAGPU_SMARTSEL_H
#define TAGPU_SMARTSEL_H
/* tagpu_smartsel.c -- smart box select, BAR's SmartSelect on TA's box. A left box-drag takes the
   army in the box -- every unit that moves and is not a builder -- and only when the box holds no
   army the mobile builders, and only when it holds neither the buildings; while the box is dragged
   the units it would take are drawn selected. Keys held at the release: Shift adds everything in
   the box (no filter, never deselects); Alt keeps only the army's armed units; Z keeps only the
   types already selected; Ctrl deselects everything in the box. Everything here runs on the GAME
   thread: the box inside the in-play mouse handler 0x499200, the preview inside the draw.
   Toggled by `smartselect=` in impure.cfg (tagpu_smartsel.on / .off); off, the box is stock's,
   Shift's toggle included. */

/* The box release's selection, in 0x48C390's place (tagpu_route.c's redirect of its one call,
   0x49944C): `rec` is the handler's copy of the mouse record. Returns 0x48C390's answer -- 0 when
   nothing is left selected, else 1 -- or -1 when the box is stock's (the option off, or no world
   view: out of play, or a puppet seat watched), and then the caller runs 0x48C390 itself. */
int tagpu_smartsel_box(const int* rec);

/* THE PREVIEW, for the frame packet's publisher on the GAME thread. preview_frame decides, once a
   draw, whether a box is being dragged that the release would run through tagpu_smartsel_box, and
   if so what it would leave selected, from the same corners, the same keys held now and the same
   rule; 1 when a preview is on. preview_slot then answers for one slot of the unit array. */
#define SMARTSEL_PV_NONE 0u   /* no preview: the unit's own selected bit stands */
#define SMARTSEL_PV_OUT  1u   /* the release would leave the unit unselected */
#define SMARTSEL_PV_IN   2u   /* the release would leave it selected */
int      tagpu_smartsel_preview_frame(void);
unsigned tagpu_smartsel_preview_slot(unsigned slot);

#endif
