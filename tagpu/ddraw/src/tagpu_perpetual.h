#ifndef TAGPU_PERPETUAL_H
#define TAGPU_PERPETUAL_H
/* tagpu_perpetual -- the main menu's Perpetual Obliteration Online widget: its state and its
   input. The layout is tagpu_perplay.h; the picture is drawn by the wiki's layer of the HUD pass
   (tagpu_wikistate.c, menu_present) over the shell's main menu and no other screen.

   ARMED BY A FILE, read once, at attach: `tagpu_perpetual.on` beside TotalA.exe. Its token
   `online` makes the status line say the server answers; without it the line says it does not. Nothing else decides the status: no server is spoken to. Without the file
   nothing is drawn and no input is taken.

   WHAT CROSSES THE TWO THREADS, each way a few bytes copied under one lock:
     game -> render   whether ENTER is held (tagpu_perpetual_page);
     render -> game   the button's box on the frame last presented, in client pixels, or none
                      when that frame did not draw the widget (tagpu_perpetual_drawn).
   WHETHER A FRAME DRAWS THE WIDGET is not in this module: it is the composite's own word that
   its flip showed the main menu (TAGPU_GUIHAND::shellMenu), read by the render thread with the
   composite it draws over.

   A PRESS IS THE BUTTON'S only when, at the press, on the game thread: the main menu is the
   engine's top screen (tagpu_gui_menu_on_top, the engine's own test), the Mods screen is closed
   (the caller, tagpu_wiki.c, asks it first) and the point is inside the box the last presented
   frame drew. The button acts on the release, when that still holds at the release. */
#include <windows.h>
#include "tagpu_wikipk.h"
#include "tagpu_perplay.h"

void tagpu_perpetual_init(void);        /* once, at attach, after the log's: reads the lever */

/* 1 when the widget is armed. Any thread. */
int  tagpu_perpetual_on(void);

/* ---- the game thread's: 1 = the event is the widget's and goes no further ---- */
int  tagpu_perpetual_message(UINT msg, WPARAM wp, LPARAM lp);       /* a real message            */
int  tagpu_perpetual_mouse(int code, int cx, int cy);               /* an injected TAGPU_M_*,
                                                                       client point or -1        */

/* ---- the render thread's ---- */
/* `held` and `online` of `out`; 0 when the widget is not armed. */
int  tagpu_perpetual_page(PERPPAGE* out);
/* The hit map of the frame just presented, when it drew the widget; NULL when it did not. */
void tagpu_perpetual_drawn(const TAGPU_CMD_WIKI* map);

#endif
