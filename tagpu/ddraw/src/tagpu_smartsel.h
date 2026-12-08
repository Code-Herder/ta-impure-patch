#ifndef TAGPU_SMARTSEL_H
#define TAGPU_SMARTSEL_H
/* tagpu_smartsel.c -- smart box select, BAR's SmartSelect on TA's box. A left box-drag takes the
   army in the box -- every unit that moves and is not a builder -- and only when the box holds no
   army the mobile builders, and only when it holds neither the buildings; while the box is dragged
   the units it would take are drawn selected. Keys held at the release: Shift adds everything in
   the box (no filter, never deselects); Alt keeps only the army's armed units; Z keeps only the
   types already selected; Ctrl deselects everything in the box. A left double-click on a unit
   selects its type on screen. Everything here runs on the GAME thread: the box and the
   double-click inside the in-play mouse handler 0x499200, the preview inside the draw.
   The box is toggled by `smartselect=` in impure.cfg (tagpu_smartsel.on / .off); off, it is
   stock's, Shift's toggle included. The double-click has no switch. */

/* The box release's selection, in 0x48C390's place (tagpu_route.c's redirect of its one call,
   0x49944C): `rec` is the handler's copy of the mouse record. Returns 0x48C390's answer -- 0 when
   nothing is left selected, else 1 -- or -1 when the box is stock's (the option off, or no world
   view: out of play, or a puppet seat watched), and then the caller runs 0x48C390 itself. */
int tagpu_smartsel_box(const int* rec);

/* THE DOUBLE-CLICK: a left double-click (WM_LBUTTONDBLCLK) on one of the player's units selects
   every unit of its type on screen -- the engine's HotUnits list -- and under Shift adds them to
   the selection, when its first press was one that selects that unit. No switch; it needs the
   router's stub on 0x49939B and its three mouse-ring calls (TAGPU_ROUTE_RING), and without them a
   double-click is stock's.
   tagpu_smartsel_button runs at tagpu_route.c's stub on 0x49939B with the handler's copy of the
   record and its message, and answers 1 when it took the record, 0 when it is stock's, which does
   nothing with a double-click. Which press is the 0x203's first is the mouse ring's tags'
   answer (tagpu_route_press_id). */
int  tagpu_smartsel_button(const int* rec, unsigned msg);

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
