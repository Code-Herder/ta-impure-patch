#ifndef TAGPU_ROUTE_H
#define TAGPU_ROUTE_H
/* tagpu_route.c -- the in-play mouse handler's shared hooks and the bounded world view their
   clients use. The handler 0x499200 is the engine's per-mode call for a mouse record in play;
   four clients act inside it: tagpu_place.c (cursor mode 14, a building armed), tagpu_sweep.c
   (12, RECLAIM armed), tagpu_formation.c (mode 2, Move armed, and the right press in
   mode 1 at either Interface Type) and tagpu_smartsel.c (the left box's release, and a left
   double-click in mode 1). Everything here runs on the GAME thread. */
#include <stdint.h>

/* The sites, for tagpu_route_ok: the click routing's stub at 0x4993BF, the before-observer on
   the handler's entry 0x499200, the cursor chooser 0x48D220's call 0x499297 in the handler, the
   right-press branch's stub at 0x49939B, the hover query 0x48CD80's call 0x499278, which
   asks tagpu_zoom_radar_pick when the engine found no unit, the box release's call 0x49944C
   of 0x48C390, which asks tagpu_smartsel_box, and the mouse ring's push 0x4B5F51, peek 0x49999C
   and pop 0x4999C4, which tag its records (tagpu_route_press_id). */
#define TAGPU_ROUTE_STUB   1u
#define TAGPU_ROUTE_ENTRY  2u
#define TAGPU_ROUTE_CURSOR 4u
#define TAGPU_ROUTE_RIGHT  8u
#define TAGPU_ROUTE_HOVER  16u
#define TAGPU_ROUTE_BOX    32u
#define TAGPU_ROUTE_RING   64u

/* DLL attach, before tagpu_place_init, tagpu_sweep_init and tagpu_formation_init: byte-matches
   and writes the sites.
   Each client asks tagpu_route_ok for the ones it needs and arms only on all of them. */
void tagpu_route_init(void);
/* 1 when every site in `what` is installed */
int  tagpu_route_ok(unsigned what);

/* One record's view of the world: the main block, the unit defs and their count, the unit array
   and its slot count, and the controlled player's block of slots, every one bounded against the
   engine's own counts. */
typedef struct {
    char *ta, *defs, *units;
    unsigned ndefs, nslots, first, last;
    int player;
} TagpuWorld;

/* 1 when the view holds: in a level, the controlled player (main+0x2A42) below 10 and not a
   puppet seat, the array's two ends and the player's block consistent with its slot count. */
int      tagpu_route_world(TagpuWorld* w);
/* an alive, not excluded unit at `slot`, or NULL */
char*    tagpu_route_unit(const TagpuWorld* w, unsigned slot);
/* the unit's def index, bounded by UNITINFOCount; 0 when its def pointer is not a def */
unsigned tagpu_route_def_id(const TagpuWorld* w, const char* u);
/* the mouse object's current move record, six dwords */
void     tagpu_route_stale_move(int out[6]);
/* the two move records are one move, whatever their x and y say */
int      tagpu_route_same_move(const int a[6], const int b[6]);

/* THE PRESS A RECORD IS. tagpu_route_window_press: tagpu_shield_wndproc calls it for every press
   message the window has, real or injected, before anything can consume it. tagpu_route_press_id:
   for a press record the in-play handler was called with (`rec`, its copy), the id the mouse
   ring's push gave it, never 0 and never reused, and in `first` the id of a 0x203's first press
   when that press is the one before it in the window's stream and in the ring, else 0; 0 when the
   record is not one the ring tagged (the ring's calls not installed, or not a ring record). */
void     tagpu_route_window_press(void);
int      tagpu_route_press_id(const int* rec, unsigned* first);

#endif
