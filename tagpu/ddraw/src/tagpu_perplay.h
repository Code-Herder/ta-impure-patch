#ifndef TAGPU_PERPLAY_H
#define TAGPU_PERPLAY_H
/* tagpu_perplay -- the layout of the main menu's Perpetual Obliteration Online widget: its plate in
   the screen's upper right corner, the ENTER button on it in one of three states, and the status
   line under the button. State and input: tagpu_perpetual.h.

   A PURE LAYOUT over tagpu_uikit, like tagpu_modslay.c: it reads what it is given and writes the
   HUDOPS it is given, and nothing else -- no engine memory, no global, no clock. The parts are the
   wiki kit's (art/wiki/kit, `perpetual_*`), the status line's lettering among them, and the unit
   the wiki's: the screen's height / 720. */
#include <stddef.h>
#include "tagpu_uikit.h"

#define PERP_KEY_ENTER "enter"      /* the button's key in the hit map */

/* What one frame draws. */
typedef struct {
    float         W, H;         /* the shell's viewport, device pixels                          */
    float         mx, my;       /* the pointer, device pixels from the viewport's corner;
                                   mx < 0: none                                                 */
    unsigned char held;         /* ENTER is held                                                */
    unsigned char online;       /* the server answers                                           */
} PERPPAGE;

enum { PERP_PLATE, PERP_DEFAULT, PERP_HOVER, PERP_DOWN, PERP_STATUS_ON, PERP_STATUS_OFF, PERP_NPART };

/* The kit's parts the layout draws with, resolved by name. */
typedef struct {
    int                    part[PERP_NPART];
    const struct HUDSTYLE* styles;              /* the kit's, by index: the builder's, no text  */
    unsigned char          light[UI_MAXPART];   /* no text lies on a part's face: all 0         */
} PERPLAY;

/* 1 with `l` resolved against `kit`; 0 with the missing part named in `err`. */
int  tagpu_perplay_load(PERPLAY* l, const HUDLAY* kit, char* err, size_t errn);

/* The frame's ops into `out`, with one control, PERP_KEY_ENTER. `work` is the build's scratch
   (26 KB: a caller keeps it off its stack). */
void tagpu_perplay_build(const PERPLAY* l, const UIFACES* f, const PERPPAGE* st, UI* work, HUDOPS* out);

#endif
