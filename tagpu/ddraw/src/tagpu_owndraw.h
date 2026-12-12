#ifndef TAGPU_OWNDRAW_H
#define TAGPU_OWNDRAW_H
/* tagpu_owndraw -- on a Vulkan launch the engine's unit draw, DrawUnit's call of
   the composite at 0x45AE73, is removed at attach; every unit on the screen is
   the unit pass's (src/tagpu_owndraw.c says why nothing else is lost). Under
   tagpu_gdi.on nothing is written. DllMain, after cfg_load. */
void tagpu_owndraw_init(void);
/* 1 once the call is removed: no unit then ever has a composite, and what a
   draw would have built has to be derived (tagpu_packet_pub.c `anim_class`).
   Written once at attach, before any other thread runs. */
int tagpu_owndraw_removed(void);
#endif
