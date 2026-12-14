/* tagpu_perpetual.c -- the main menu's Perpetual Obliteration Online widget: its state and its
   input. Contract and what crosses the threads: tagpu_perpetual.h. */
#include <windows.h>
#include <windowsx.h>
#include <string.h>
#include "tagpu_log.h"
#include "tagpu_opt.h"
#include "tagpu_gui.h"
#include "tagpu_shield.h"
#include "tagpu_perpetual.h"

#define LEVER "tagpu_perpetual.on"

static CRITICAL_SECTION s_lock;
/* under s_lock */
static int   s_held;                    /* game thread writes: ENTER is held                     */
static int   s_box;                     /* render thread writes: the last frame drew the button  */
static short s_x0, s_y0, s_x1, s_y1;    /* ... on [x0, x1) x [y0, y1), client pixels             */
/* the game thread's own */
static int   s_owed;                    /* a press was taken: its release is the widget's too    */
static int   s_real;                    /* ... and it was a real one, whose release can be lost  */
/* the lever, written once at attach, before any other thread of ours exists, and never again */
static int   s_on, s_online;

void tagpu_perpetual_init(void)
{
    char tok[64];
    InitializeCriticalSection(&s_lock);
    if (tagpu_opt_read(LEVER, tok, sizeof tok) < 0) return;
    s_on = 1;
    s_online = strstr(tok, "online") != NULL;
    tagpu_logf("perpetual: ARMED - the main menu's widget is drawn, its status line says %s", s_online ? "online" : "offline");
}

int tagpu_perpetual_on(void)
{
    return s_on;
}

/* ---- the game thread's --------------------------------------------------------------------- */

static int on_button(int cx, int cy)
{
    int in;
    EnterCriticalSection(&s_lock);
    in = s_box && cx >= s_x0 && cx < s_x1 && cy >= s_y0 && cy < s_y1;
    LeaveCriticalSection(&s_lock);
    return in;
}

static void hold(int on)
{
    EnterCriticalSection(&s_lock);
    s_held = on;
    LeaveCriticalSection(&s_lock);
}

static int press(int cx, int cy, int real)
{
    /* A NEW PRESS ENDS A HOLD WHOSE RELEASE NEVER CAME HERE: the button was up for this press to
       be made, so the release went elsewhere (the Mods screen opened over the menu by its key,
       an injected press never let up). Left owed, it would take this press's release from the
       engine, which would then hold the button down. */
    if (s_owed) {
        s_owed = 0;
        hold(0);
    }
    if (!tagpu_perpetual_on() || cx < 0 || !tagpu_gui_menu_on_top() || !on_button(cx, cy)) return 0;
    s_owed = 1;
    s_real = real;
    hold(1);
    return 1;
}

static int release(int cx, int cy)
{
    if (!s_owed) return 0;
    s_owed = 0;
    hold(0);
    if (cx >= 0 && tagpu_gui_menu_on_top() && on_button(cx, cy))
        tagpu_logf("perpetual: ENTER");
    return 1;
}

int tagpu_perpetual_message(UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        return press(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), 1);
    case WM_LBUTTONUP:
        return release(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
    case WM_MOUSEMOVE:
        /* A REAL PRESS'S RELEASE CAN BE LOST: made outside the window, it is never sent here.
           Every real move carries the button's state, so the first one with the left button up
           ends the hold; the release that never came acts on nothing. */
        if (s_owed && s_real && !(wp & MK_LBUTTON)) {
            s_owed = 0;
            hold(0);
        }
        return 0;
    }
    return 0;
}

int tagpu_perpetual_mouse(int code, int cx, int cy)
{
    switch (code) {
    case TAGPU_M_LDOWN: return press(cx, cy, 0);
    case TAGPU_M_LUP:   return release(cx, cy);
    }
    return 0;
}

/* ---- the render thread's ------------------------------------------------------------------- */

int tagpu_perpetual_page(PERPPAGE* out)
{
    if (!s_on) return 0;
    EnterCriticalSection(&s_lock);
    out->held = (unsigned char)(s_held != 0);
    LeaveCriticalSection(&s_lock);
    out->online = (unsigned char)s_online;
    return 1;
}

void tagpu_perpetual_drawn(const TAGPU_CMD_WIKI* map)
{
    const TAGPU_CMD_WIKIHIT* h = NULL;
    unsigned i;
    for (i = 0; map && i < map->n && i < TAGPU_CMD_WIKIHITS && !h; i++)
        if (!strcmp(map->hit[i].key, PERP_KEY_ENTER)) h = &map->hit[i];
    EnterCriticalSection(&s_lock);
    s_box = h != NULL;
    if (h) { s_x0 = h->x0; s_y0 = h->y0; s_x1 = h->x1; s_y1 = h->y1; }
    LeaveCriticalSection(&s_lock);
}
