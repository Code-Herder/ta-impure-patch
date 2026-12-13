/* tagpu_buildtime.c -- the time left over everything being built (tagpu_buildtime.h).

   THE TIME IS MEASURED: how fast the fraction left falls, against what is left. So a helper that
   joins, or resources that run short, show in it. */
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "tagpu_buildtime.h"
#include "tagpu_icon.h"
#include "tagpu_pal.h"
#include "tagpu_settings.h"

#define TICKS       30.0f   /* ticks a second, and of an economy pass's period                    */
#define CUTOFF      60u     /* a build with no time yet says "???" from here on, in ticks         */
#define WINDOW      60u     /* the ticks the rate of a build in progress is taken over            */
#define SPAN_MIN    12u     /* the least ticks it is taken over                                   */
#define SPACE       3u      /* the least ticks between two kept samples; the newest is always kept */
#define NSAMPLE     24
#define NTRACK      1024    /* the builds followed at once                                        */
#define NITEM       128     /* the readouts drawn at once                                         */
#define CHAIN_MAX   64      /* the most cargo a plant's chain is searched for a build             */
#define STATE_STRUCTURE (1u << 29)
#define TEXT_SCALE  (2.0f / 3.0f)   /* the time's text against BAR's: a third smaller, the owner's choice */

/* WHAT TELLS A BUILD'S FRACTION. A build simulated here is exact every tick, on this peer's clock. A
   remote ally's is its owner's: its peer publishes its units here (the recorder's contribution
   channel, every peer on Impure), and the packet lists the build with its owner's own fraction
   (`told`) and the owner's tick of the newest packet applied (`told_time`), the clock it is timed
   on. A remote build the channel tells nothing of has no time: the engine's own copy is whole only
   once a round of the owner's block (engine/network.md, *The round robin's carrier*). MEASURED
   2026-12-11, two peers: a 44 s build read within 0.1 s of its true time on both, from its first
   time on. */
enum { SRC_HERE, SRC_TOLD };

/* A BUILD THE ECONOMY CANNOT PAY FOR ADVANCES IN RUNS OF WHOLE SECONDS. A builder asks its own ledger
   for each tick's cost; the ask is refused while the ledger owes anything, and debts are paid only at
   its owner's economy pass, once a second: the debts first, then what was granted, each the same
   fraction of what there is, and a ledger owes what its share left unpaid (0x4011C0, 0x401360;
   engine/weapons.md, *The ledger*). So a stalled player's consumers are paid a whole second together,
   then refused whole seconds until the income has paid the debt off, and the build advances at its
   full rate or not at all. MEASURED 2026-12-11, an ARMCK's plant: 30 ticks of progress, then 180 or
   210 of none, start to start 210 ticks eleven times in thirteen and 240 twice. Its time is then
   counted in such cycles: how long one takes and how much one builds, over whole cycles, the
   newest's start the phase, and the build ends in a paid second. Before CYCLES_TOLD cycles have been
   measured, the share of the seconds that will be paid is another build's of the same owner that has
   them -- a player's stalled consumers are paid the same seconds -- or else what its owner's economy
   said: the income over the spending, which counts every ask, refused ones too, once what is stored
   has run out. */
#define RUNS        64      /* the run starts kept                                                */
#define RUNS_SPAN   3600u   /* the most ticks they span: the cycles a stall is measured over      */
#define REST        15u     /* ticks seen without progress that end a run: half an economy second  */
#define REST_MAX    300u    /* a build with one run that has rested this long has stopped          */
#define CYCLES_TOLD 4       /* the cycles measured that tell a stall's share better than its economy */

typedef struct {
    int      used, owner;
    int      src;                   /* SRC_*: another is another clock and fraction                */
    unsigned id, type, seen;        /* seen: the frame it was last in a packet                    */
    unsigned first;                 /* the tick it was first seen                                 */
    float    last;                  /* the fraction left in the last packet                       */
    unsigned lastTick;
    int      n;                     /* oldest first; s[n - 1] the newest                          */
    struct { unsigned t; float left; } s[NSAMPLE];
    int      nrun;                  /* run[0 .. nrun), oldest first: where each run started       */
    struct { unsigned t; float left; } run[RUNS];
    unsigned moved;                 /* the tick of the newest sample that showed progress         */
    unsigned rested;                /* the tick of the newest sample since then that showed none; 0 none */
    unsigned runlen;                /* the longest run before the newest, in ticks                */
    float    full;                  /* the run's rate, fraction a tick: the newest run's highest
                                       window that spans SPAN_MIN, the run before's until it has one;
                                       a stillness shorter than REST inside a run lowers a window */
    float    peak;                  /* the newest run's highest window; 0 none yet                */
    float    before;                /* the run before's rate; 0 none                               */
    int      opening;               /* run[0] is a run of steady progress, not a stall's: the build's
                                       first, or the one a stall ended in                         */
    /* WHAT THE OWNER'S ECONOMY SAID in a run before the build stalled, summed over the passes seen: a
       rest's pass pays a stalled player's metal makers nothing, so its income says less than the
       economy makes, and the passes of a game's first seconds differ */
    int      clean;                 /* 0 once the cycles' measure started again: what it said is old */
    int      passes;
    float    in[2], out[2];         /* the sums                                                   */
    float    seen_in[2], seen_out[2];   /* the pass last seen                                     */
    int      looked;                /* a pass was seen: the first only marks where the build began  */
    float    stock;                 /* the tick what was stored runs out, on the build's clock    */
    int      shown;                 /* the seconds on screen, -1 none                             */
} TRACK;

static TRACK          s_track[NTRACK];
static unsigned short s_of[0x10000];    /* a unit's id -> its track + 1 */
static int            s_ntrack;         /* s_track[0 .. s_ntrack) may be used                     */
static unsigned       s_allies;
static unsigned       s_level, s_tick;
static float          s_paid[TAGPU_PK_PLAYERS]; /* the share of seconds a stalled player is paid, from
                                           its build with the most cycles measured; 0 none        */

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
        t->clean = 1;
        t->opening = 1;
    }
    t->seen = frame;
    return t;
}

/* the window: the samples of the last WINDOW ticks. `tick` is on the clock the build is told by */
static void sample(TRACK* t, unsigned tick, float left)
{
    int drop = 0, i;
    /* a change after samples that all agree starts the window: the still ones say when nothing had
       moved yet only as finely as they came */
    if (t->n >= 2 && left != t->s[t->n - 1].left) {
        for (i = 0; i < t->n - 1 && t->s[i].left == t->s[t->n - 1].left; i++) {}
        if (i == t->n - 1) t->n = 0;
    }
    /* the newest stays the newest until it stands SPACE past the one before it */
    if (t->n >= 2 && t->s[t->n - 1].t - t->s[t->n - 2].t < SPACE) t->n--;
    while (t->n - drop >= 2 && (t->n - drop == NSAMPLE || tick - t->s[drop + 1].t >= WINDOW)) drop++;
    if (drop) {
        memmove(t->s, t->s + drop, (size_t)(t->n - drop) * sizeof t->s[0]);
        t->n -= drop;
    }
    t->s[t->n].t = tick;
    t->s[t->n].left = left;
    t->n++;
}

/* the window's rate, fraction a tick, falling > 0; 0 when it spans too little to say */
static float window_rate(const TRACK* t)
{
    unsigned dt;
    float rate;
    if (t->n < 2) return 0;
    dt = t->s[t->n - 1].t - t->s[0].t;
    if (dt < SPAN_MIN) return 0;
    rate = (t->s[0].left - t->s[t->n - 1].left) / (float)dt;
    return fabsf(rate) < 1e-7f ? 0 : rate;
}

/* a run starts at `tick`: the newest cycle closes, and one that is not the cycles' like is another
   economy's (an income, a consumer or a helper come or gone), so the measure starts again from it */
static void run_start(TRACK* t, unsigned tick, float left)
{
    int i;
    if (t->nrun) {
        const unsigned len = t->moved - t->run[t->nrun - 1].t;
        if (len > t->runlen) t->runlen = len;
    }
    /* a run of steady progress lasts as long as what is stored, so the cycle it opens is no stall's:
       the cycles are measured from the next run's start */
    if (t->nrun == 2 && t->opening) {
        t->run[0] = t->run[1];
        t->nrun = 1;
        t->opening = 0;
        t->runlen = t->moved - t->run[0].t;
    }
    /* the last CYCLES_TOLD cycles at another rate than the whole are another economy's (an income, a
       consumer or a helper come or gone): beyond what whole seconds make of their rate (a second over
       their span) and a twentieth, the measure starts again from them */
    if (t->nrun >= 2 * CYCLES_TOLD) {
        const int j = t->nrun - CYCLES_TOLD;
        const float span = (float)(tick - t->run[j].t), all = (float)(tick - t->run[0].t);
        const float recent = (t->run[j].left - left) / span, whole = (t->run[0].left - left) / all;
        if (recent > 0 && whole > 0 && fabsf(recent / whole - 1) > TICKS / span + 0.05f) {
            memmove(t->run, t->run + j, (size_t)(t->nrun - j) * sizeof t->run[0]);
            t->nrun -= j;
            t->clean = 0;
            t->passes = 0;
        }
    }
    for (i = 0; t->nrun - i >= 2 && (t->nrun - i == RUNS || tick - t->run[i + 1].t >= RUNS_SPAN); i++) {}
    if (i) {
        memmove(t->run, t->run + i, (size_t)(t->nrun - i) * sizeof t->run[0]);
        t->nrun -= i;
    }
    t->run[t->nrun].t = tick;
    t->run[t->nrun].left = left;
    t->nrun++;
    t->n = 0;                           /* the window is this run's alone */
    t->before = t->full;
    t->peak = 0;
}

/* an exact fraction's sample: the window, and the runs */
static void sample_here(TRACK* t, unsigned tick, float left)
{
    if (tick == t->lastTick && t->n && left == t->last) return;
    t->lastTick = tick;
    if (t->n) {
        const float was = t->s[t->n - 1].left;
        if (left < was) {
            /* progress after a rest that was seen, or the first: a run starts at this sample, the
               first that shows it */
            if (!t->nrun || (t->rested && t->rested - t->moved >= REST)) run_start(t, tick, left);
            /* a run that outlasts every one before it by a window is no run of a stall: the economy
               pays again, and the build is timed by this run alone */
            else if (t->nrun >= 2 && tick - t->run[t->nrun - 1].t > t->runlen + WINDOW) {
                t->run[0] = t->run[t->nrun - 1];
                t->nrun = 1;
                t->runlen = 0;
                t->clean = 1;
                t->opening = 1;
            }
            t->moved = tick;
            t->rested = 0;
        } else if (left > was) {
            t->nrun = 0;                /* it is being taken apart: the window's rate says how fast */
            t->runlen = 0;
            t->rested = 0;
        } else t->rested = tick;
    }
    sample(t, tick, left);
    if (t->moved == tick && t->nrun) {
        const float w = window_rate(t);
        if (w > t->peak) t->peak = t->full = w;
        /* A RUN AT ANOTHER RATE THAN THE ONE BEFORE has other builders: a run goes at what its
           builders build, so a helper come or gone, and the cycles measured are of the others; the
           measure starts again from this run */
        if (t->nrun >= 2 && t->before > 0 && t->peak > 0 && fabsf(t->peak / t->before - 1) > 0.15f) {
            t->run[0] = t->run[t->nrun - 1];
            t->nrun = 1;
            t->runlen = 0;
            t->clean = 1;
            t->passes = 0;
            t->before = 0;
        }
    }
}

/* no run for two of its longest cycles and a window: the build has stopped (cycles measured only) */
static int stopped(const TRACK* t, unsigned now)
{
    unsigned longest = 0;
    int i;
    for (i = 1; i < t->nrun; i++)
        if (t->run[i].t - t->run[i - 1].t > longest) longest = t->run[i].t - t->run[i - 1].t;
    return now > t->run[t->nrun - 1].t && now - t->run[t->nrun - 1].t > 2u * longest + WINDOW;
}

/* THE TICKS UNTIL `left` IS BUILT IN CYCLES that each build `per` at `rate` a tick and take `cycle`
   ticks, the next starting `next` ticks from now: the whole cycles it needs, and the paid part of
   the last */
static float cycles_left(float left, float rate, float cycle, float per, float next)
{
    const float m = ceilf(left / per - 1e-4f);
    return next + (m - 1) * cycle + (left - (m - 1) * per) / rate;
}

/* WHAT THE OWNER'S ECONOMY SAYS, per resource asked for beyond its income: the ticks what is stored
   lasts at the full rate, and the share of the seconds the income pays once it has gone; share 1 when
   nothing is asked beyond the income. `in`, `out` are rates a second, `stored` now. */
static void economy(const float* in, const float* out, const float* stored, float* share, float* stock)
{
    int k;
    *share = 1;
    *stock = 1e30f;
    for (k = 0; k < 2; k++) {
        if (!(out[k] > in[k] * 1.001f) || !(out[k] > 0)) continue;
        *stock = fminf(*stock, fmaxf(stored[k], 0) / (out[k] - in[k]) * TICKS);
        *share = fminf(*share, fmaxf(in[k], 0) / out[k]);
    }
}

/* a pass the build's first run has seen: summed once, when the owner's figures change. Every frame,
   in view or not, while the build moves in a run before it stalled: the pass that stops it already
   says less */
static void heed(TRACK* t, const TAGPU_PK_ECON* e, unsigned now)
{
    float in[2], out[2], share;
    int k;
    if (t->looked && !memcmp(t->seen_in, e->in, sizeof t->seen_in) && !memcmp(t->seen_out, e->out, sizeof t->seen_out))
        return;
    memcpy(t->seen_in, e->in, sizeof t->seen_in);
    memcpy(t->seen_out, e->out, sizeof t->seen_out);
    /* the figures the build first sees are a pass's from before it asked for anything */
    if (!t->looked) {
        t->looked = 1;
        return;
    }
    for (k = 0; k < 2; k++) { t->in[k] += e->in[k]; t->out[k] += e->out[k]; }
    t->passes++;
    for (k = 0; k < 2; k++) { in[k] = t->in[k] / (float)t->passes; out[k] = t->out[k] / (float)t->passes; }
    economy(in, out, e->stored, &share, &t->stock);
    t->stock += (float)now;             /* the tick on the build's clock what is stored runs out */
}

/* the share the passes summed say, or -1 when none was */
static float said(const TRACK* t)
{
    float share, stock, in[2], out[2], none[2] = { 0, 0 };
    int k;
    if (!t->passes) return -1;
    for (k = 0; k < 2; k++) { in[k] = t->in[k] / (float)t->passes; out[k] = t->out[k] / (float)t->passes; }
    economy(in, out, none, &share, &stock);
    return share;
}

/* the seconds left at `now`, or with *decay the seconds until it is gone; < 0 when it cannot be told */
static float estimate(TRACK* t, const TAGPU_PK_ECON* e, unsigned now, int* decay)
{
    const float left = t->n ? t->s[t->n - 1].left : 0;
    const float fast = window_rate(t);
    const unsigned past = t->n && now > t->s[t->n - 1].t ? now - t->s[t->n - 1].t : 0;
    const unsigned quiet = now > t->moved ? now - t->moved : 0;
    const int running = t->nrun && quiet < REST;
    const unsigned start = t->nrun ? t->run[t->nrun - 1].t : 0;
    const unsigned since = t->nrun && now > start ? now - start : 0;
    float rate, cycle, per, share, stock, ticks;
    *decay = 0;
    if (fast < 0) {
        *decay = 1;
        return fmaxf((1 - left) / -fast - (float)past, 0) / TICKS;
    }
    if (!t->nrun || !(left > 0)) return -1;
    share = t->owner < TAGPU_PK_PLAYERS ? s_paid[t->owner] : 0;
    stock = 0;
    if (!(share > 0 && share < 1) && (share = said(t)) >= 0) stock = t->stock - (float)now;
    if (t->nrun >= 2 && (t->nrun > CYCLES_TOLD || !(share >= 0 && share < 1))) {
        /* CYCLES SEEN: their mean, start to start, and the newest's start the phase */
        if (!running && stopped(t, now)) return -1;
        cycle = (float)(start - t->run[0].t) / (float)(t->nrun - 1);
        per = (t->run[0].left - t->run[t->nrun - 1].left) / (float)(t->nrun - 1);
        rate = t->full > 0 ? t->full : per / TICKS;
        if (!(per > 1e-7f) || !(rate > 1e-7f)) return -1;
    } else {
        /* FEWER: the share another build of the owner's measures, or the owner's economy said */
        /* in its run the window's rate, but once it is still, the run's own: the window takes in the
           stillness that may be the run's end */
        rate = !quiet && t->nrun == 1 ? (fast > 0 ? fast : 0) : t->full;
        if (!(rate > 1e-7f)) return -1;
        if (share < 0) {
            float in[2], out[2];
            int k;
            for (k = 0; k < 2; k++) { in[k] = e ? e->in[k] : 0; out[k] = e ? e->out[k] : 0; }
            economy(in, out, e ? e->stored : in, &share, &stock);
            stock = 0;
        }
        if (share >= 1) {
            if (running) return fmaxf(left / rate - (float)past, 0) / TICKS;
            /* a rest the economy does not explain: what it built since it started, as it rests */
            if (quiet > REST_MAX || since < SPAN_MIN) return -1;
            rate = (t->run[0].left - left) / (float)since;
            return rate > 1e-7f ? left / rate / TICKS : -1;
        }
        if (running && t->nrun == 1 && left <= rate * stock) return fmaxf(left / rate - (float)past, 0) / TICKS;
        if (!(share > 1e-3f)) return -1;                     /* nothing pays for it once the store is gone */
        cycle = TICKS / share;
        per = rate * TICKS;
        if (!running && quiet > (unsigned)(2 * cycle) + WINDOW + REST_MAX) return -1;
        if (running && t->nrun == 1 && stock >= TICKS) {
            /* the stored part at the full rate, then a rest and the cycles */
            ticks = stock + cycles_left(left - rate * stock, rate, cycle, per, cycle - TICKS);
            return fmaxf(ticks - (float)past, 0) / TICKS;
        }
    }
    /* IN CYCLES from the newest run's start: what is left of it, then the next and the ones after */
    if (running) {
        const float rem = rate * fmaxf(per / rate - (float)since, 0);
        if (left <= rem) return fmaxf(left / rate - (float)past, 0) / TICKS;
        ticks = cycles_left(left - rem, rate, cycle, per, fmaxf((float)start + cycle - (float)now, 0));
    } else
        ticks = cycles_left(left, rate, cycle, per, fmaxf((float)start + cycle - (float)now, 0));
    return ticks / TICKS;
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

/* THE CLOCK ON SCREEN IS THE PLAYER'S: game seconds over the engine's ticks a real second. The
   scheduler 0x495230 runs 3 x the live speed `+0x38A4D` ticks a second (the packet's game_speed), and
   its clamp 0x4953F5 passes at most five ticks a clock step of a thirtieth, 150 a second: so speed 50
   and above all run at 150 (engine/sim.md, *The engine's rates*). No speed yet reads as the normal 10. */
static float real_seconds(const TAGPU_PACKET* pk, float ticks)
{
    int speed = pk->game_speed;
    if (speed < 1) speed = 10;
    if (speed > 50) speed = 50;
    return ticks / (3.0f * (float)speed);
}

static void clock_text(HUDREADOUT* q, const TAGPU_PACKET* pk, int sec)
{
    strcpy(q->text[0], "ETA ");
    snprintf(q->text[1], sizeof q->text[1], "%02d:%02d", sec / 60, sec % 60);
    q->rgb[0] = gui_rgb(pk, GUI_GREY, STOCK(171, 171, 171));
    q->rgb[1] = gui_rgb(pk, GUI_GREEN, STOCK(83, 223, 79));
}

static void item(HUDREADOUT* q, const TAGPU_PACKET* pk, TRACK* t, unsigned now, float x, float top,
                 float k, float z)
{
    const unsigned tick = pk->tick;
    const uint32_t grey = gui_rgb(pk, GUI_GREY, STOCK(171, 171, 171));
    const uint32_t blink = GetTickCount() % 667 < 333 ? gui_rgb(pk, GUI_RED, STOCK(255, 71, 0)) : gui_rgb(pk, GUI_WHITE, STOCK(255, 255, 255));
    float s;
    int decay, sec;
    lay(q, x, top, k, z);
    s = estimate(t, t->owner < TAGPU_PK_PLAYERS ? &pk->econ[t->owner] : NULL, now, &decay);
    if (s < 0) {
        t->shown = -1;
        if (tick - t->first < CUTOFF) return;       /* nothing, until there is a time */
        strcpy(q->text[0], "ETA "); q->rgb[0] = grey;
        strcpy(q->text[1], "???");  q->rgb[1] = grey;
        return;
    }
    sec = seconds(t, real_seconds(pk, s * TICKS));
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
        clock_text(&s_item[s_nitem++], pk, (int)fminf(ceilf(real_seconds(pk, (float)j->ticks)), 5999.0f));
    }
}

/* each stalled player's share of paid seconds, from its build with the most cycles measured: the
   ticks a cycle's progress takes at the run's rate over the ticks the cycle takes */
static void paid(const TAGPU_PACKET* pk)
{
    int most[TAGPU_PK_PLAYERS] = { 0 }, i;
    memset(s_paid, 0, sizeof s_paid);
    for (i = 0; i < s_ntrack; i++) {
        const TRACK* t = &s_track[i];
        float cycle, per;
        if (!t->used || t->owner >= TAGPU_PK_PLAYERS || t->nrun <= CYCLES_TOLD || t->nrun <= most[t->owner] ||
            !(t->full > 1e-7f) || stopped(t, t->src == SRC_TOLD ? pk->told_time[t->owner] : pk->tick)) continue;
        cycle = (float)(t->run[t->nrun - 1].t - t->run[0].t) / (float)(t->nrun - 1);
        per = (t->run[0].left - t->run[t->nrun - 1].left) / (float)(t->nrun - 1);
        if (!(cycle > 0) || !(per > 0)) continue;
        most[t->owner] = t->nrun;
        s_paid[t->owner] = fminf(per / t->full / cycle, 1);
    }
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
    /* another level, a replay sought back, or other allies: what was measured is of another time */
    if (pk->level_gen != s_level || pk->tick < s_tick || pk->allies != s_allies) forget();
    s_level = pk->level_gen;
    s_tick = pk->tick;
    s_allies = pk->allies;
    z = v->zoom * (float)w->vw / (float)w->gw / k;
    paid(pk);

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
        const float left = o ? o->nano : u->nano;
        const unsigned now = o ? pk->told_time[u->owner] : pk->tick;
        TRACK* t;
        float x, top;
        if (!local && !o) continue;
        if (!(u->nano > 0.0f && u->nano <= 1.0f) || !(left > 0.0f && left <= 1.0f)) continue;
        if (!mine && !(u->owner < TAGPU_PK_PLAYERS && (pk->allies >> u->owner & 1))) continue;
        if (!(t = track(u, o ? SRC_TOLD : SRC_HERE, left, pk->tick, v->frame_counter))) continue;
        sample_here(t, now, left);
        t->last = left;
        if (t->nrun == 1 && !(now > t->moved) && t->clean && u->owner < TAGPU_PK_PLAYERS) heed(t, &pk->econ[u->owner], now);
        if (z <= 0.6f || s_nitem >= NITEM) continue;
        if (!unit_shown(u, ui) || job_on(pk, u->slot)) continue;
        on = plant_of(pk, uu, (int)ui);
        if (!place(v, w, on ? on : u, &x, &top) || !in_view(w, x, top, k)) continue;
        item(&s_item[s_nitem++], pk, t, now, x, top, k, z);
    }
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
