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

/* A BUILD SIMULATED HERE IS EXACT EVERY TICK, and is timed over its last `window` ticks.
   A REMOTE ALLY'S IS ITS OWNER'S, AND ARRIVES HERE ONCE A ROUND OF THE OWNER'S BLOCK: the copy in
   slot s is whole as of the owner's GameTime g, g % block_slots == s, its fraction f sent as the byte
   1 + floor(254 f), 0 for none, and read here as a 255th (0x48B246..0x48B275; `sent`) (the
   packet's stream_time; engine/network.md, *The round robin's carrier*). MEASURED 2026-12-11, two peers,
   1500 slots: a plant 165 s in the building changed on its ally's machine four times, 1500 ticks apart,
   each time to the owner's fraction of that tick. So a remote build has one sample a refresh, on its
   owner's clock, and its time counts down on that clock between two. A refresh the network lost reads
   as one round without progress and the next as two rounds' worth: one round wrong each, then right.
   A COPY'S FIRST SAMPLE IS ITS MAKING, at nothing built, and its builder starts some ticks after (a
   constructor opens first: MEASURED the same day, an ARMCK's plant read a sixth long from a first
   refresh 11 s after the making and within 4 s from the second on). So a remote time is told over no
   less than FAR_SPAN ticks, which holds that wait to a fifth of what is measured. */
#define FAR_WINDOW  900u    /* the least owner's ticks a remote build is timed over                 */
#define FAR_SPAN    450u    /* the least it is told from, and the least without a 255th of progress
                               that is a stall                                                      */
#define FAR_STEPS   4       /* the least 255ths a remote build's time is told from                  */
typedef struct {
    unsigned window;        /* the ticks a rate is taken over                                       */
    unsigned span;          /* the least ticks it is taken over                                     */
    unsigned space;         /* the least ticks between two kept samples; the newest is always kept  */
    unsigned stall;         /* samples this far apart and equal are a stall; 0: the window's rate says */
    int      steps;         /* the least 255ths of progress a time is told from                     */
} PACE;
static const PACE LOCAL = { 60, SPAN_MIN, 3, 0, 0 };

typedef struct {
    int      used, owner;
    int      src;                   /* what tells it: SRC_* ; another is another clock and fraction */
    unsigned id, type, seen;        /* seen: the frame it was last in a packet                    */
    unsigned first;                 /* the tick it was first seen                                 */
    float    last;                  /* the fraction left in the last packet                       */
    unsigned lastTick;
    unsigned at;                    /* a remote build: the owner's GameTime of the refresh it holds */
    int      n;                     /* oldest first; s[n - 1] the newest                          */
    struct { unsigned t; float left; } s[NSAMPLE];
    int      shown;                 /* the seconds on screen, -1 none                             */
} TRACK;

static TRACK          s_track[NTRACK];
static unsigned short s_of[0x10000];    /* a unit's id -> its track + 1 */
static int            s_ntrack;         /* s_track[0 .. s_ntrack) may be used                     */
static int            s_whole;          /* every build of the frame before has its track, so a build with
                                           none is a new one                                      */
static unsigned       s_allies;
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

enum { SRC_HERE, SRC_TOLD, SRC_FAR };

/* the build's entry in the packet's told list, which is in slot order as the unit table is */
static const TAGPU_PK_TOLD* told_of(const TAGPU_PACKET* pk, unsigned slot)
{
    unsigned lo = 0, hi = pk->n_told < TAGPU_PK_MAX_TOLD ? pk->n_told : TAGPU_PK_MAX_TOLD;
    while (lo < hi) {
        const unsigned mid = lo + (hi - lo) / 2u;
        if (pk->told[mid].slot < slot) lo = mid + 1u; else hi = mid;
    }
    return lo < pk->n_told && lo < TAGPU_PK_MAX_TOLD && pk->told[lo].slot == slot ? &pk->told[lo] : NULL;
}

static TRACK* track(const TAGPU_PK_UNIT* u, int src, float left, unsigned tick, unsigned frame)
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
    if (!t->used || t->type != u->type_row || t->owner != u->owner || t->src != src || left > t->last + 0.25f) {
        memset(t, 0, sizeof *t);
        t->used = 1;
        t->id = u->id; t->type = u->type_row; t->owner = u->owner; t->src = src;
        t->first = tick;
        t->last = left;
        t->shown = -1;
    }
    t->seen = frame;
    return t;
}

/* the samples equal to the newest, counted back from it, and the ticks they span */
static unsigned still(const TRACK* t, int* from)
{
    int i = t->n - 1;
    while (i > 0 && t->s[i - 1].left == t->s[t->n - 1].left) i--;
    *from = i;
    return t->s[t->n - 1].t - t->s[i].t;
}

/* `tick` is on the clock the build is told by: the local peer's, or a remote ally's owner's */
static void sample(TRACK* t, const PACE* p, unsigned tick, float left)
{
    const int moved = t->n && left != t->s[t->n - 1].left;
    int drop = 0, from;
    /* progress that starts, or starts again, is timed from its start, not from the wait before */
    if (moved && t->n >= 2 && still(t, &from) >= p->stall && (p->stall || !from)) {
        t->s[0] = t->s[t->n - 1];
        t->n = 1;
    }
    /* the newest stays the newest until it stands `space` past the one before it */
    if (t->n >= 2 && t->s[t->n - 1].t - t->s[t->n - 2].t < p->space) t->n--;
    while (t->n - drop >= 2 && (t->n - drop == NSAMPLE || tick - t->s[drop + 1].t >= p->window)) drop++;
    if (drop) {
        memmove(t->s, t->s + drop, (size_t)(t->n - drop) * sizeof t->s[0]);
        t->n -= drop;
    }
    t->s[t->n].t = tick;
    t->s[t->n].left = left;
    t->n++;
}

/* the seconds left at `now` on the build's clock, or with *decay the seconds until it is gone; < 0 when
   it cannot be told */
static float estimate(const TRACK* t, const PACE* p, unsigned now, int* decay)
{
    const float left = t->n ? t->s[t->n - 1].left : 0;
    unsigned dt, past;
    float gone, rate;
    int from;
    *decay = 0;
    if (t->n < 2) return -1;
    past = now > t->s[t->n - 1].t ? now - t->s[t->n - 1].t : 0;
    dt = t->s[t->n - 1].t - t->s[0].t;
    if (dt < p->span || (p->stall && still(t, &from) >= p->stall)) return -1;
    gone = t->s[0].left - left;
    if (fabsf(gone) * 255.0f < (float)p->steps - 0.5f) return -1;
    rate = gone / (float)dt;
    if (fabsf(rate) < 1e-7f) return -1;
    if (rate < 0) {
        *decay = 1;
        return fmaxf((1 - left) / -rate - (float)past, 0) / TICKS;
    }
    return fmaxf(left / rate - (float)past, 0) / TICKS;
}

/* THE REFRESH A REMOTE COPY HOLDS: the last GameTime of its owner's below the stream's own whose round
   robin carried the copy's slot. Below, not at: a tick's stream may come in several messages, and the
   round robin rides the last (tagpu_patches.c, unit_stream). 0 when the packet's figures name none. */
static int refresh(const TAGPU_PACKET* pk, const TAGPU_PK_UNIT* u, unsigned* at)
{
    unsigned n = pk->block_slots, now, slot;
    if (u->owner >= TAGPU_PK_PLAYERS) return 0;
    now = pk->stream_time[u->owner];
    slot = (unsigned)u->id - pk->block_first[u->owner];
    if (!n || slot >= n || now <= slot) return 0;
    *at = now - 1 - (now - 1 - slot) % n;
    return 1;
}

/* THE FRACTION A REMOTE COPY WAS SENT FROM, at the least: its owner sends f as the byte 1 + floor(254 f)
   and the copy is that byte over 255, so f is at least (255 v - 1) / 254; 1.0 comes back 1.0. */
static float sent(float v)
{
    const float f = (v * 255.0f - 1.0f) / 254.0f;
    return f > 0.0f ? f : 0.0f;
}

/* a remote ally's build, sampled once a refresh; 0 while it has no span to tell a time from */
static int sample_far(TRACK* t, PACE* p, const TAGPU_PACKET* pk, const TAGPU_PK_UNIT* u, unsigned* now)
{
    unsigned at;
    if (!refresh(pk, u, &at)) return 0;
    *now = pk->stream_time[u->owner];
    p->window = pk->block_slots > FAR_WINDOW ? pk->block_slots : FAR_WINDOW;
    p->stall  = pk->block_slots > FAR_SPAN ? pk->block_slots : FAR_SPAN;
    p->span   = FAR_SPAN;
    p->space  = FAR_SPAN;
    p->steps  = FAR_STEPS;
    if (!t->n) {
        /* a copy made this frame is whole as of now, at nothing built; any other is as its refresh left it */
        const int made = s_whole && u->nano == 1.0f;
        t->at = at;
        sample(t, p, made ? *now : at, sent(u->nano));
    } else if (at != t->at) {
        if (at < t->at) t->n = 0;       /* the owner's clock went back: what was measured is of another time */
        t->at = at;
        sample(t, p, at, sent(u->nano));
    }
    return t->n >= 2 && t->s[t->n - 1].t - t->s[0].t >= p->span;
}

static void sample_here(TRACK* t, unsigned tick, float left)
{
    if (tick == t->lastTick && t->n && left == t->last) return;
    t->lastTick = tick;
    sample(t, &LOCAL, tick, left);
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

/* a readout with no text yet, its middle at `x` and its foot over `top` */
static void lay(HUDREADOUT* q, float x, float top, float k, float z)
{
    memset(q, 0, sizeof *q);
    /* THE SIZES ARE BAR'S, measured in screenshots at 3840 x 2160, less a third; `k` is one of their pixels and
       `z` how many of them a world unit takes. The text stops shrinking at 26 of them, and it all
       fades out below 0.9 a unit, because TA is played further out than BAR. */
    q->size = floorf(mix(26, 44, (z - 1.2f) / 3.7f) * TEXT_SCALE * k + 0.5f);
    q->alpha = mix(0, 1, (z - 0.6f) / 0.3f);
    q->x = floorf(x + 0.5f);
    q->y = floorf(top - 8 * k - 0.45f * q->size + 0.5f);
}

static void clock_text(HUDREADOUT* q, const TAGPU_PACKET* pk, int sec)
{
    strcpy(q->text[0], "ETA ");
    snprintf(q->text[1], sizeof q->text[1], "%02d:%02d", sec / 60, sec % 60);
    q->rgb[0] = gui_rgb(pk, GUI_GREY, STOCK(171, 171, 171));
    q->rgb[1] = gui_rgb(pk, GUI_GREEN, STOCK(83, 223, 79));
}

static void item(HUDREADOUT* q, const TAGPU_PACKET* pk, TRACK* t, const PACE* p, unsigned now, float x, float top,
                 float k, float z)
{
    const unsigned tick = pk->tick;
    const uint32_t grey = gui_rgb(pk, GUI_GREY, STOCK(171, 171, 171));
    const uint32_t blink = GetTickCount() % 667 < 333 ? gui_rgb(pk, GUI_RED, STOCK(255, 71, 0)) : gui_rgb(pk, GUI_WHITE, STOCK(255, 255, 255));
    float s;
    int decay, sec;
    lay(q, x, top, k, z);
    s = estimate(t, p, now, &decay);
    if (s < 0) {
        t->shown = -1;
        if (tick - t->first < CUTOFF) return;       /* nothing, until there is a time */
        strcpy(q->text[0], "ETA "); q->rgb[0] = grey;
        strcpy(q->text[1], "???");  q->rgb[1] = grey;
        return;
    }
    sec = seconds(t, s);
    clock_text(q, pk, sec);
    if (decay) {
        strcpy(q->text[0], "Decaying ");
        q->rgb[0] = q->rgb[1] = blink;
    }
}

/* THE WORK IN HAND: a reclaim or a resurrection the player's constructors are at, its time the engine's
   own count (the packet's jobs; tagpu_sweep.c). Over a unit it stands where a build's readout would,
   and in its place: a reclaim takes a frame's health and leaves its fraction. */
static const TAGPU_PK_JOB* job_on(const TAGPU_PACKET* pk, unsigned slot)
{
    unsigned i;
    for (i = 0; i < pk->n_jobs && i < TAGPU_PK_MAX_JOBS; i++)
        if (pk->jobs[i].slot && pk->jobs[i].slot == slot) return &pk->jobs[i];
    return NULL;
}

static int unit_shown(const TAGPU_PK_UNIT* u, unsigned ui)
{
    return (u->flags & TAGPU_PK_U_NATIVE) && !(u->flags & TAGPU_PK_U_UNSEEN) && !tagpu_pk_held(u) &&
           !tagpu_icon_hides(ui);
}

static int in_view(const TAGPU_WORLDTGT* w, float x, float top, float k)
{
    return x >= (float)w->vx - 200 * k && x <= (float)(w->vx + w->vw) + 200 * k &&
           top >= (float)w->vy && top <= (float)(w->vy + w->vh) + 200 * k;
}

static void jobs(const TAGPU_FXVIEW* v, const TAGPU_WORLDTGT* w, float k, float z)
{
    const TAGPU_PACKET* pk = v->packet;
    const TAGPU_PK_UNIT* uu = tagpu_pk_units(pk);
    unsigned i;
    for (i = 0; i < pk->n_jobs && i < TAGPU_PK_MAX_JOBS && s_nitem < NITEM; i++) {
        const TAGPU_PK_JOB* j = &pk->jobs[i];
        float x, top;
        if (j->slot) {
            unsigned lo = 0, hi = pk->n_units;
            while (lo < hi) {
                const unsigned mid = lo + (hi - lo) / 2u;
                if (uu[mid].slot < j->slot) lo = mid + 1u; else hi = mid;
            }
            if (lo >= pk->n_units || uu[lo].slot != j->slot || !unit_shown(&uu[lo], lo) ||
                !place(v, w, &uu[lo], &x, &top)) continue;
        } else {
            float gx = (float)j->x - (float)v->eyeX + (float)v->vpL;
            float gy = (float)j->z - (float)v->eyeY + (float)v->vpT;
            gx = v->zoomCx + (gx - v->zoomCx) * v->zoom;
            gy = v->zoomCy + (gy - v->zoomCy) * v->zoom;
            x = (float)w->vx + gx * (float)w->vw / (float)w->gw;
            top = (float)w->vy + gy * (float)w->vh / (float)w->gh;
        }
        if (!in_view(w, x, top, k)) continue;
        lay(&s_item[s_nitem], x, top, k, z);
        clock_text(&s_item[s_nitem++], pk, (int)((j->ticks + 29u) / 30u > 5999u ? 5999u : (j->ticks + 29u) / 30u));
    }
}

void tagpu_buildtime_frame(const TAGPU_FXVIEW* v, const TAGPU_WORLDTGT* w)
{
    const TAGPU_PACKET* pk = v->packet;
    const TAGPU_PK_UNIT* uu;
    const float k = w ? (float)w->vh / 2160.0f : 0;
    float z;
    unsigned ui;
    int i, whole;

    s_nitem = 0;
    s_have = 0;
    if (!tagpu_settings_buildtime() || !pk || !pk->in_game || !w || w->gw <= 0 || w->gh <= 0 || w->vh <= 0) {
        if (s_ntrack) forget();
        s_whole = 0;
        return;
    }
    s_have = 1;
    s_frame = v->frame_counter;
    /* another level, a replay sought back, or other allies: what was measured is of another time, and the
       builds first seen now are not new ones */
    if (pk->level_gen != s_level || pk->tick < s_tick || pk->allies != s_allies) { forget(); s_whole = 0; }
    /* and a build first seen after frames that were not drawn may be older than this one */
    if (pk->tick - s_tick > SPAN_MIN) s_whole = 0;
    s_level = pk->level_gen;
    s_tick = pk->tick;
    s_allies = pk->allies;
    whole = 1;
    z = v->zoom * (float)w->vw / (float)w->gw / k;

    uu = tagpu_pk_units(pk);
    for (ui = 0; ui < pk->n_units; ui++) {
        const TAGPU_PK_UNIT* u = &uu[ui];
        const TAGPU_PK_UNIT* on;
        const int mine = u->owner == pk->local_player;
        /* the watched player may be a remote one: what times a build is whether its copy is exact */
        const int local = u->owner < TAGPU_PK_PLAYERS && (pk->sim_here >> u->owner & 1);
        /* a remote ally whose peer publishes its units: its owner's own fraction, on its owner's clock */
        const TAGPU_PK_TOLD* o = !local && u->owner < TAGPU_PK_PLAYERS && (pk->told_owners >> u->owner & 1)
                                     ? told_of(pk, u->slot) : NULL;
        const int src = local ? SRC_HERE : o ? SRC_TOLD : SRC_FAR;
        const float left = o ? o->nano : u->nano;
        PACE theirs;
        const PACE* p = &LOCAL;
        unsigned now = o ? pk->told_time[u->owner] : pk->tick;
        int told = 1;
        TRACK* t;
        float x, top;
        if (!(u->nano > 0.0f && u->nano <= 1.0f) || !(left > 0.0f && left <= 1.0f)) continue;
        if (!mine && !(u->owner < TAGPU_PK_PLAYERS && (pk->allies >> u->owner & 1))) continue;
        if (!(t = track(u, src, left, pk->tick, v->frame_counter))) { whole = 0; continue; }
        if (src != SRC_FAR) sample_here(t, now, left);
        else                told = sample_far(t, &theirs, pk, u, &now), p = &theirs;
        t->last = left;
        /* a remote ally's copy says nothing until it has a span to tell a time from */
        if (!told) continue;
        if (z <= 0.6f || s_nitem >= NITEM) continue;
        if (!unit_shown(u, ui) || job_on(pk, u->slot)) continue;
        on = plant_of(pk, uu, (int)ui);
        if (!place(v, w, on ? on : u, &x, &top) || !in_view(w, x, top, k)) continue;
        item(&s_item[s_nitem++], pk, t, p, now, x, top, k, z);
    }
    s_whole = whole;
    if (z > 0.6f) jobs(v, w, k, z);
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
