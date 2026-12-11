/* tagpu_buildtime.c -- the time left over everything being built (tagpu_buildtime.h).

   THE TIME IS MEASURED: how fast the fraction left fell over the last two seconds of game time,
   against what is left. So a helper that joins, or resources that run short, show in it. */
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "tagpu_buildtime.h"
#include "tagpu_icon.h"
#include "tagpu_pal.h"
#include "tagpu_settings.h"

#define TICKS       30.0f
#define CUTOFF      60u     /* a build with no time yet says "???" from here on, in ticks         */
#define SPAN_MIN    12u     /* the least ticks a rate is taken over                               */
#define NSAMPLE     24
#define NTRACK      1024    /* the builds followed at once                                        */
#define NITEM       128     /* the readouts drawn at once                                         */
#define CHAIN_MAX   64      /* the most cargo a plant's chain is searched for a build             */
#define STATE_STRUCTURE (1u << 29)
#define TEXT_SCALE  (2.0f / 3.0f)   /* the time's text against BAR's: a third smaller, the owner's choice */

/* A BUILD SIMULATED HERE IS EXACT EVERY TICK. A remote ally's fraction is its own machine's: it reaches ours
   by the engine's round robin, a 255th at a time and seconds apart (engine/network.md, *The round
   robin's carrier*), so only its changes are samples, over a longer window. */
typedef struct { unsigned window, stall; } PACE;
static const PACE LOCAL = { 60, 60 }, REMOTE = { 900, 450 };

typedef struct {
    int      used, owner;
    unsigned id, type, seen;        /* seen: the frame it was last in a packet                    */
    unsigned first;                 /* the tick it was first seen                                 */
    float    last;                  /* the fraction left in the last packet                       */
    unsigned lastTick;
    int      changed;               /* that fraction has been seen to change                      */
    int      n;                     /* oldest first; s[n - 1] the newest                          */
    struct { unsigned t; float left; } s[NSAMPLE];
    int      shown;                 /* the seconds on screen, -1 none                             */
} TRACK;

static TRACK          s_track[NTRACK];
static unsigned short s_of[0x10000];    /* a unit's id -> its track + 1 */
static int            s_ntrack;         /* s_track[0 .. s_ntrack) may be used                     */
static unsigned       s_level, s_tick;

static HUDREADOUT s_item[NITEM];
static int        s_nitem;
static unsigned   s_frame;
static int        s_have;

static void forget(void)
{
    memset(s_track, 0, sizeof s_track);
    memset(s_of, 0, sizeof s_of);
    s_ntrack = 0;
}

static TRACK* track(const TAGPU_PK_UNIT* u, unsigned tick, unsigned frame)
{
    TRACK* t = s_of[u->id] ? &s_track[s_of[u->id] - 1] : NULL;
    int i;
    if (!t) {
        for (i = 0; i < NTRACK && s_track[i].used; i++) {}
        if (i == NTRACK) return NULL;
        t = &s_track[i];
        if (i >= s_ntrack) s_ntrack = i + 1;
        s_of[u->id] = (unsigned short)(i + 1);
        t->used = 0;
    }
    /* a unit id comes back to another build: of another type, or one back at its start */
    if (!t->used || t->type != u->type_row || t->owner != u->owner || u->nano > t->last + 0.25f) {
        memset(t, 0, sizeof *t);
        t->used = 1;
        t->id = u->id; t->type = u->type_row; t->owner = u->owner;
        t->first = t->lastTick = tick;
        t->last = u->nano;
        t->shown = -1;
    }
    t->seen = frame;
    return t;
}

static void sample(TRACK* t, unsigned tick, float left, int local)
{
    const PACE* p = local ? &LOCAL : &REMOTE;
    const int moved = left != t->last;
    int drop = 0;
    if (tick == t->lastTick && t->n && !moved) return;
    if (moved) t->changed = 1;
    t->last = left;
    t->lastTick = tick;
    if (!local && !moved) return;
    /* progress that starts, or starts again, is timed from its start, not from the wait before */
    if (local && moved && t->n >= 2 && t->s[0].left == t->s[t->n - 1].left) {
        t->s[0] = t->s[t->n - 1];
        t->n = 1;
    }
    /* the newest stays the newest until it stands a share of the window past the one before it */
    if (t->n >= 2 && t->s[t->n - 1].t - t->s[t->n - 2].t < p->window / (NSAMPLE - 4)) t->n--;
    while (t->n - drop >= 2 && (t->n - drop == NSAMPLE || tick - t->s[drop + 1].t >= p->window)) drop++;
    if (drop) {
        memmove(t->s, t->s + drop, (size_t)(t->n - drop) * sizeof t->s[0]);
        t->n -= drop;
    }
    t->s[t->n].t = tick;
    t->s[t->n].left = left;
    t->n++;
}

/* the seconds left, or with *decay the seconds until it is gone; < 0 when it cannot be told */
static float estimate(const TRACK* t, unsigned tick, int local, int* decay)
{
    const PACE* p = local ? &LOCAL : &REMOTE;
    unsigned dt;
    float rate;
    *decay = 0;
    if (t->n < 2) return -1;
    dt = t->s[t->n - 1].t - t->s[0].t;
    if (dt < SPAN_MIN || tick - t->s[t->n - 1].t > p->stall) return -1;
    rate = (t->s[0].left - t->s[t->n - 1].left) / (float)dt;
    if (fabsf(rate) < 1e-7f) return -1;
    if (rate < 0) {
        *decay = 1;
        return fmaxf((1 - t->last) / -rate - (float)(tick - t->s[t->n - 1].t), 0) / TICKS;
    }
    return fmaxf(t->last / rate - (float)(tick - t->s[t->n - 1].t), 0) / TICKS;
}

/* whole seconds, rounded up; one more second than is shown only once the estimate is well into it,
   so an estimate that wavers across a second does not flicker */
static int seconds(TRACK* t, float s)
{
    int v = (int)ceilf(s - 0.05f);
    if (v < 0) v = 0;
    if (v > 99 * 60 + 59) v = 99 * 60 + 59;
    if (t->shown >= 0 && v == t->shown + 1 && s - (float)t->shown < 0.6f) v = t->shown;
    t->shown = v;
    return v;
}

/* where a unit's model is drawn, on the attachment: its anchor, and the top edge of its model */
static int place(const TAGPU_FXVIEW* v, const TAGPU_WORLDTGT* w, const TAGPU_PK_UNIT* u,
                 float* x, float* top)
{
    const TAGPU_PACKET* pk = v->packet;
    float wx, alt, wz, gx, gy;
    if (u->type_row >= pk->utype_n || !tagpu_native_unit_pos(u, &wx, &alt, &wz)) return 0;
    gx = wx - (float)v->eyeX + (float)v->vpL;
    gy = wz - (float)v->eyeY - alt * 0.5f + (float)v->vpT - (float)tagpu_pk_utypes(pk)[u->type_row].top_px;
    gx = v->zoomCx + (gx - v->zoomCx) * v->zoom;
    gy = v->zoomCy + (gy - v->zoomCy) * v->zoom;
    *x = (float)w->vx + gx * (float)w->vw / (float)w->gw;
    *top = (float)w->vy + gy * (float)w->vh / (float)w->gh;
    return 1;
}

/* THE PLANT A BUILD STANDS IN: the structure whose cargo chain it is on -- a plant attaches what it
   builds to its pad. NULL for a build that stands on its own. The chain's hops are packet indices
   the acquire checked. */
static const TAGPU_PK_UNIT* plant_of(const TAGPU_PACKET* pk, const TAGPU_PK_UNIT* uu, int ui)
{
    unsigned i;
    for (i = 0; i < pk->n_units; i++) {
        int c = uu[i].cargo_first, hops = 0;
        if (c < 0 || !(uu[i].state & STATE_STRUCTURE)) continue;
        for (; c >= 0 && hops < CHAIN_MAX; c = uu[c].cargo_next, hops++)
            if (c == ui) return &uu[i];
    }
    return NULL;
}

static float mix(float a, float b, float t) { return a + (b - a) * (t < 0 ? 0 : t > 1 ? 1 : t); }

/* THE COLOURS ARE THE TOP BAR'S AND THE HEALTH BAR'S OWN: entries of the engine's GUI table
   (main+0xDCB, the packet's `gui_col`) through the palette the screen is shown with, so the text
   is their colour at any gamma and on any mod's palette. The label is the grey the top bar writes
   "Wind :" in and the time the green of its value, which is a whole health bar's; a frame losing
   progress blinks an emptying bar's red and white. `stock` is the entry on the stock palette, for
   a frame before any palette can be read. */
#define GUI_GREY    0x07
#define GUI_GREEN   0x0A
#define GUI_RED     0x0C
#define GUI_WHITE   0x0F
#define STOCK(r, g, b) ((uint32_t)(r) << 16 | (uint32_t)(g) << 8 | (uint32_t)(b))

static uint32_t gui_rgb(const TAGPU_PACKET* pk, int entry, uint32_t stock)
{
    const unsigned char* p = tagpu_pal_live();
    if (!p) return stock;
    p += 4 * pk->gui_col[entry];
    return (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
}

static void item(HUDREADOUT* q, const TAGPU_PACKET* pk, TRACK* t, int local, float x, float top, float k, float z)
{
    const unsigned tick = pk->tick;
    const uint32_t grey = gui_rgb(pk, GUI_GREY, STOCK(171, 171, 171));
    const uint32_t blink = GetTickCount() % 667 < 333 ? gui_rgb(pk, GUI_RED, STOCK(255, 71, 0)) : gui_rgb(pk, GUI_WHITE, STOCK(255, 255, 255));
    float s;
    int decay, sec;
    memset(q, 0, sizeof *q);
    /* THE SIZES ARE BAR'S, measured in screenshots at 3840 x 2160, less a third; `k` is one of their pixels and
       `z` how many of them a world unit takes. The text stops shrinking at 26 of them, and it all
       fades out below 0.9 a unit, because TA is played further out than BAR. */
    q->size = floorf(mix(26, 44, (z - 1.2f) / 3.7f) * TEXT_SCALE * k + 0.5f);
    q->alpha = mix(0, 1, (z - 0.6f) / 0.3f);
    q->x = floorf(x + 0.5f);
    q->y = floorf(top - 8 * k - 0.45f * q->size + 0.5f);
    s = estimate(t, tick, local, &decay);
    if (s < 0) {
        t->shown = -1;
        if (tick - t->first < CUTOFF) return;       /* nothing, until there is a time */
        strcpy(q->text[0], "ETA "); q->rgb[0] = grey;
        strcpy(q->text[1], "???");  q->rgb[1] = grey;
        return;
    }
    sec = seconds(t, s);
    strcpy(q->text[0], decay ? "Decaying " : "ETA ");
    snprintf(q->text[1], sizeof q->text[1], "%02d:%02d", sec / 60, sec % 60);
    q->rgb[0] = decay ? blink : grey;
    q->rgb[1] = decay ? blink : gui_rgb(pk, GUI_GREEN, STOCK(83, 223, 79));
}

void tagpu_buildtime_frame(const TAGPU_FXVIEW* v, const TAGPU_WORLDTGT* w)
{
    const TAGPU_PACKET* pk = v->packet;
    const TAGPU_PK_UNIT* uu;
    const float k = w ? (float)w->vh / 2160.0f : 0;
    float z;
    unsigned ui;
    int i;

    s_nitem = 0;
    s_have = 0;
    if (!tagpu_settings_buildtime() || !pk || !pk->in_game || !w || w->gw <= 0 || w->gh <= 0 || w->vh <= 0) {
        if (s_ntrack) forget();
        return;
    }
    s_have = 1;
    s_frame = v->frame_counter;
    /* another level, or a replay sought back: what was measured is of another time */
    if (pk->level_gen != s_level || pk->tick < s_tick) forget();
    s_level = pk->level_gen;
    s_tick = pk->tick;
    z = v->zoom * (float)w->vw / (float)w->gw / k;

    uu = tagpu_pk_units(pk);
    for (ui = 0; ui < pk->n_units; ui++) {
        const TAGPU_PK_UNIT* u = &uu[ui];
        const TAGPU_PK_UNIT* on;
        const int mine = u->owner == pk->local_player;
        const int local = mine || (u->owner < 16 && (pk->sim_here >> u->owner & 1));
        TRACK* t;
        float x, top;
        if (!(u->nano > 0.0f && u->nano <= 1.0f)) continue;
        if (!mine && !(u->owner < 16 && (pk->allies >> u->owner & 1))) continue;
        if (!(t = track(u, pk->tick, v->frame_counter))) continue;
        sample(t, pk->tick, u->nano, local);
        /* a remote ally's says nothing until its progress has been seen to arrive */
        if (!local && !t->changed) continue;
        if (z <= 0.6f || s_nitem >= NITEM) continue;
        if (!(u->flags & TAGPU_PK_U_NATIVE) || (u->flags & TAGPU_PK_U_UNSEEN) || tagpu_pk_held(u) ||
            tagpu_icon_hides(ui)) continue;
        on = plant_of(pk, uu, (int)ui);
        if (!place(v, w, on ? on : u, &x, &top)) continue;
        if (x < (float)w->vx - 200 * k || x > (float)(w->vx + w->vw) + 200 * k ||
            top < (float)w->vy || top > (float)(w->vy + w->vh) + 200 * k) continue;
        item(&s_item[s_nitem++], pk, t, local, x, top, k, z);
    }
    /* built, dead, or gone from the packet */
    for (i = 0; i < s_ntrack; i++)
        if (s_track[i].used && s_track[i].seen != v->frame_counter) {
            s_of[s_track[i].id] = 0;
            s_track[i].used = 0;
        }
}

const HUDREADOUT* tagpu_buildtime_items(unsigned frame, int* n)
{
    *n = s_have && s_frame == frame ? s_nitem : 0;
    return s_item;
}
