/* tagpu_perplay.c -- the layout of the main menu's Perpetual Obliteration Online widget.
   Contract: tagpu_perplay.h. */
#include <stdio.h>
#include <string.h>
#include "tagpu_perplay.h"

/* ---- the numbers ------------------------------------------------------------------------------
   The plate is painted 1325 x 906 and drawn PLATE_W units wide, so a length measured on the
   painting is K units. Everything on the plate is placed by its box on the painting, from the
   plate's top-left corner: the button's frame, which is what a press must land in; the box of the
   button's picture, lugs and the hover's glow included; and the status line's picture, the lamp
   and its lettering, in the recess under the button.

   THE BUTTON IS ONE BOX AND THREE PICTURES OF IT. Each state is a picture of the whole button on
   the same canvas, drawn in the same box, so the draw snaps the same four edges to the device
   whichever state it is and a change of state moves nothing, at any screen size. The plate has
   the button painted in too; a state baked into the plate would lie on the plate's snapped
   edges and the other two on their own, half a device pixel apart at worst. */
#define PAINT_W     1325.0
#define PAINT_H     906.0
#define PLATE_W     250.5                   /* units                                              */
#define MARGIN      11.7                    /* units, from the screen's top and right edges       */
#define K           (PLATE_W / PAINT_W)
static const double FRAME[4]  = { 320, 546, 815, 217 };     /* the button's frame: x y w h         */
static const double STATE[4]  = { 215, 497, 1023, 314 };    /* the button's picture               */
static const double STATUS[4] = { 339, 759, 747, 84 };      /* the status line's picture          */

static const char* const PART[PERP_NPART] = {
    "perpetual_plate", "perpetual_enter", "perpetual_enter_hover", "perpetual_enter_down",
    "perpetual_status_on", "perpetual_status_off"
};

int tagpu_perplay_load(PERPLAY* l, const HUDLAY* kit, char* err, size_t errn)
{
    const HUDGLOBALS* g = kit ? tagpu_hudlay_globals(kit) : NULL;
    int i;
    if (err && errn) err[0] = 0;
    memset(l, 0, sizeof *l);
    if (!g) {
        if (err && errn) snprintf(err, errn, "no kit");
        return 0;
    }
    for (i = 0; i < PERP_NPART; i++)
        if ((l->part[i] = tagpu_hudlay_part_index(kit, PART[i])) < 0) {
            if (err && errn) snprintf(err, errn, "the kit has no part '%s'", PART[i]);
            return 0;
        }
    l->styles = g->style;
    return 1;
}

void tagpu_perplay_build(const PERPLAY* l, const UIFACES* f, const PERPPAGE* st, UI* u, HUDOPS* out)
{
    const double px = (double)st->H / 720;
    const double x0 = st->W - (MARGIN + PLATE_W) * px, y0 = MARGIN * px, k = K * px;
    const UIR frame = ui_rect(x0 + FRAME[0] * k, y0 + FRAME[1] * k, FRAME[2] * k, FRAME[3] * k);
    const UIR over = ui_rect(x0 + STATE[0] * k, y0 + STATE[1] * k, STATE[2] * k, STATE[3] * k);
    const UIR status = ui_rect(x0 + STATUS[0] * k, y0 + STATUS[1] * k, STATUS[2] * k, STATUS[3] * k);
    const HUDOP* hot;
    int before, hover = 0;

    out->n = out->nrun = out->ntext = out->overflow = out->ngrp = 0;
    out->first = out->last = 0;
    out->track_x0 = out->track_x1 = 0;
    if (!(px > 0)) return;
    ui_begin(u, out, f, l->styles, l->light, px, 1);

    ui_art(u, l->part[PERP_PLATE], ui_rect(x0, y0, PLATE_W * px, PLATE_W * px * PAINT_H / PAINT_W), NULL);

    /* THE POINTER IS OVER THE BUTTON where a press would be the button's: inside the control's
       box on the device pixels the hit map gives it (tagpu_wikistate.c page_hits snaps the same
       op by the same two functions), so the glow and the click agree at every edge. */
    before = out->n;
    ui_hot(u, frame, NULL, PERP_KEY_ENTER);
    if (out->n > before && st->mx >= 0) {
        const float fpx = st->H / 720.0f;
        hot = &out->op[out->n - 1];
        hover = st->mx >= tagpu_hud_snap(hot->r.x * fpx) && st->mx < tagpu_hud_edge(hot->r.x, hot->r.w, fpx) &&
                st->my >= tagpu_hud_snap(hot->r.y * fpx) && st->my < tagpu_hud_edge(hot->r.y, hot->r.h, fpx);
    }
    ui_art(u, l->part[st->held ? PERP_DOWN : hover ? PERP_HOVER : PERP_DEFAULT], over, NULL);

    ui_art(u, l->part[st->online ? PERP_STATUS_ON : PERP_STATUS_OFF], status, NULL);
}
