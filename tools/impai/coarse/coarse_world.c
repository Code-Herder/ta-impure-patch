/* coarse_world -- the lean world (coarse_world.h). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "coarse_world.h"

#define F241_BUILDER  (1u << 6)
#define F241_CANFLY   (1u << 11)
#define F245_ONOFF    (1u << 2)
#define F245_ASSIST   (1u << 9)
#define F245_RECLAIM  (1u << 10)
#define F245_COMMANDER (1u << 18)
#define F241_ACTIVATE (1u << 18)
#define YARD_LAND     0x08u
#define YARD_WATER    0x10u
#define YARD_G        0x80u
#define FD_GEO        0x20u
#define STATE_BUILDING (1u << 29)

static CWORLD* W_(const WORLDQ* q) { return (CWORLD*)q->self; }

static const TASIM_UNITDEF* def_of(const CWORLD* w, int type)
{
    return type >= 1 && type <= w->L->nu ? &w->L->u[type - 1] : NULL;
}

static int mover(const TASIM_UNITDEF* d) { return d && d->bmcode == 1; }
static int foot(int v) { return v < 1 ? 1 : v > WQ_FOOT_MAX ? WQ_FOOT_MAX : v; }

int cw_type_of(const CWORLD* w, const char* unitname)
{
    int i;
    for (i = 0; i < w->L->nu; i++)
        if (!strcasecmp(w->L->u[i].unitname, unitname)) return i + 1;
    return 0;
}

/* a footprint's first cell for a 16.16 centre: 0x4197D0's rounding (tasim_worldq.c, origin) */
static int origin(int32_t centre, int f) { return (int)((unsigned)centre - ((unsigned)f << 19) + 0x80000u) >> 20; }
static int32_t centre_of(int o, int f) { return (int32_t)((unsigned)(2 * o + f) << 19); }

static CUNIT* own(const WORLDQ* q, int slot)
{
    CWORLD* w = W_(q);
    return slot >= 1 && slot < CW_SLOTS && w->u[slot].live && w->u[slot].owner == q->seat ? &w->u[slot] : NULL;
}

static CUNIT* live(const CWORLD* w, int slot)
{
    return slot >= 1 && slot < CW_SLOTS && w->u[slot].live ? &w->u[slot] : NULL;
}

/* ---- the world's memory -------------------------------------------------------------------------------------- */

int cw_init(CWORLD* w, const TASIM_INSTALL* L, TS_MAP* m, TS_CLASSMAPS* cm, int threshold,
            float wind_mean, float tide)
{
    int t;
    memset(w, 0, sizeof *w);
    w->L = L;
    w->map = m;
    w->cm = cm;
    w->w = m->w;
    w->h = m->h;
    w->threshold = threshold;
    w->wind_mean = wind_mean;
    w->tide = tide;
    w->u = (CUNIT*)calloc(CW_SLOTS, sizeof *w->u);
    w->yard = (uint8_t*)calloc((size_t)(L->nu + 1), CW_FOOT2);
    w->yard_n = (uint8_t*)calloc((size_t)(L->nu + 1), 1);
    w->lit = (uint8_t*)calloc((size_t)(w->w / 2 + 1) * (size_t)(w->h / 2 + 1), 1);
    w->occ = (uint16_t*)calloc((size_t)w->w * (size_t)w->h, sizeof *w->occ);
    w->lit_seat = -1;
    if (!w->u || !w->yard || !w->yard_n || !w->lit || !w->occ) return -1;
    for (t = 1; t <= L->nu; t++)
        w->yard_n[t] = (uint8_t)(tasim_yard_cells(&L->u[t - 1], w->yard + (size_t)t * CW_FOOT2, CW_FOOT2) > 0);
    return 0;
}

void cw_free(CWORLD* w)
{
    free(w->u);
    free(w->yard);
    free(w->yard_n);
    free(w->lit);
    free(w->occ);
    memset(w, 0, sizeof *w);
}

/* the structure (built or a frame) covering cell (cx, cz), other than `ignore`; 0 none: the occupancy grid's cell */
static int structure_at(const CWORLD* w, int cx, int cz, int ignore)
{
    int s;
    if (cx < 0 || cz < 0 || cx >= w->w || cz >= w->h) return 0;
    s = w->occ[cz * w->w + cx];
    return s && s != ignore && w->u[s].live ? s : 0;
}

/* a new structure's footprint into the occupancy grid, clipped to the map */
static void occupy(CWORLD* w, int s)
{
    const CUNIT* u = &w->u[s];
    const TASIM_UNITDEF* d = def_of(w, u->type);
    int x, z;
    if (!d || mover(d)) return;
    for (z = u->oz; z < u->oz + foot(d->footz); z++)
        for (x = u->ox; x < u->ox + foot(d->footx); x++)
            if (x >= 0 && z >= 0 && x < w->w && z < w->h) w->occ[z * w->w + x] = (uint16_t)s;
}

/* THE SITE TEST, the engine's 0x47D2E0 as engine/orders.md disassembles it, over this world: the bounds; every
   footprint cell clear of a structure but `ignore` (COARSE: the engine refuses on a yard occupant; mobile units
   refuse nothing here) and not a blocked cell (cell_blocked); the height tail exactly -- the land
   extremes over the yard's 0x08 cells, the water maximum over its 0x10 cells, maxslope, the waterline altitude
   of a footprint with no land cell, maxwaterdepth and minwaterdepth; and a G cell's vent. */
unsigned cw_site_why[CW_SITE_WHYS];

/* the feature definition standing on cell `idx`: its own word, or a footprint cell's anchor's through the back
   reference (+0x0A dz rows, +0x0B dx columns, the engine's 0x47D6C7..0x47D6E4); TS_F_NONE for none, and any marker
   word (TS_F_MARK up) as it is */
static unsigned feature_word(const TS_MAP* m, int idx)
{
    unsigned word = m->fdef[idx];
    if (word == TS_F_FOOT) {
        const int dz = m->back[idx] & 0xFF, dx = m->back[idx] >> 8, a = idx - dz * m->w - dx;
        if (a < 0 || dx > idx % m->w) return TS_F_NONE;
        word = m->fdef[a];
        if (word == TS_F_FOOT) return TS_F_NONE;
    }
    return word;
}

/* THE BLOCKED CELL, the rule the yardmap placement test shares with the pathing (engine/map.md, *What 0xFFFD means
   to the engine*, the `blocked` row, DISASSEMBLED): TS_F_NONE is free; a definition is blocked when its FeatureDef
   +0xFE has bit 6 (`blocking`) or it is past the count; TS_F_MARK and up are blocked, but a footprint cell whose
   anchor holds such a word is free. */
static int cell_blocked(const TS_MAP* m, int idx)
{
    const unsigned own = m->fdef[idx], word = feature_word(m, idx);
    if (own == TS_F_NONE) return 0;
    if (own == TS_F_FOOT) return word < TS_F_MARK && (word >= (unsigned)m->nfd || (m->fd[word].flags & 0x40u));
    if (own >= TS_F_MARK) return 1;
    return own >= (unsigned)m->nfd || (m->fd[own].flags & 0x40u);
}

static int site_free(const CWORLD* w, int type, int cx, int cz, int ignore, int* alt)
{
    const TASIM_UNITDEF* d = def_of(w, type);
    const TS_MAP* m = w->map;
    const uint8_t* y;
    int fx, fz, dx, dz, lmin = 0xFF, lmax = 0, wmax = 0, g = 0, vent = 0, a;
    if (!d || mover(d) || !w->yard_n[type]) return cw_site_why[0]++, 0;
    fx = foot(d->footx);
    fz = foot(d->footz);
    if (cx < 1 || cz < 1 || cx + fx >= w->w || cz + fz >= w->h) return cw_site_why[1]++, 0;
    y = w->yard + (size_t)type * CW_FOOT2;
    for (dz = 0; dz < fz; dz++)
        for (dx = 0; dx < fx; dx++) {
            const int idx = (cz + dz) * w->w + cx + dx;
            const unsigned b = y[dz * fx + dx];
            const unsigned word = feature_word(m, idx);
            const int geo = word < (unsigned)m->nfd && (m->fd[word].flags & FD_GEO) != 0;
            if (structure_at(w, cx + dx, cz + dz, ignore)) return cw_site_why[2]++, 0;
            if (cell_blocked(m, idx)) return cw_site_why[3]++, 0;
            if (b & YARD_LAND) {
                if (m->hmin[idx] < lmin) lmin = m->hmin[idx];
                if (m->hmax[idx] > lmax) lmax = m->hmax[idx];
            }
            if ((b & YARD_WATER) && m->hmax[idx] > wmax) wmax = m->hmax[idx];
            if (b & YARD_G) {
                g = 1;
                vent |= geo;
            }
        }
    if (g && !vent) return cw_site_why[4]++, 0;
    if (lmax < lmin)
        a = (uint8_t)(m->sea - d->waterline);
    else {
        if (lmax - lmin > d->maxslope) return cw_site_why[5]++, 0;
        a = lmin;
    }
    if (wmax > a) return cw_site_why[6]++, 0;
    if (lmin < (int)m->sea - d->maxwaterdepth) return cw_site_why[7]++, 0;
    if ((lmax > wmax ? lmax : wmax) > (int)m->sea - d->minwaterdepth) return cw_site_why[8]++, 0;
    cw_site_why[9]++;
    if (alt) *alt = a;
    return 1;
}

static int new_slot(CWORLD* w, int seat)
{
    int s;
    for (s = 1 + seat * CW_EACH; s <= (seat + 1) * CW_EACH; s++)
        if (!w->u[s].live) return s;
    return 0;
}

static int32_t extractor_speed(const CWORLD* w, const CUNIT* u, const TASIM_UNITDEF* d)
{
    int x, z, sum = 0;
    for (z = u->oz; z < u->oz + foot(d->footz); z++)
        for (x = u->ox; x < u->ox + foot(d->footx); x++)
            if (x >= 0 && x < w->w && z >= 0 && z < w->h) sum += w->map->metal[z * w->w + x] + 1;
    sum &= 0xFFFF;
    return sum >= 0x8000 ? sum - 0x10000 : sum;
}

static int make_unit(CWORLD* w, int seat, int type, int32_t x, int32_t z)
{
    const TASIM_UNITDEF* d = def_of(w, type);
    const int s = d ? new_slot(w, seat) : 0;
    CUNIT* u;
    if (!s) return 0;
    u = &w->u[s];
    memset(u, 0, sizeof *u);
    u->live = 1;
    u->owner = (uint8_t)seat;
    u->type = (uint16_t)type;
    u->birth = ++w->births;
    u->pos[0] = x;
    u->pos[2] = z;
    u->ox = origin(x, foot(d->footx));
    u->oz = origin(z, foot(d->footz));
    occupy(w, s);
    return s;
}

static void finish(CWORLD* w, int s)
{
    CUNIT* u = &w->u[s];
    const TASIM_UNITDEF* d = def_of(w, u->type);
    u->built = 1;
    u->ready = w->gametime + CW_FACTORY_OPEN;
    u->active = d && (d->flags241 & F241_ACTIVATE) != 0;    /* 0x41B9A6: ActivateWhenBuilt at a completion */
    if (d && d->extractsmetal > 0) u->ext_speed = extractor_speed(w, u, d);
    w->seat[u->owner].built++;
    if (w->ev) w->ev(w->ev_ctx, CW_EV_DONE, w->gametime, u->owner, s, u->type, 0);
}

int cw_spawn(CWORLD* w, int seat, int type, int32_t x, int32_t z, int finished)
{
    const int s = make_unit(w, seat, type, x << 16, z << 16);
    if (s && finished) {
        const TASIM_UNITDEF* d = def_of(w, type);
        w->u[s].built = 1;
        w->u[s].active = d && (d->flags241 & F241_ACTIVATE) != 0;  /* 0x48612F: the same at a finished create */
    }
    return s;
}

/* ---- the work ------------------------------------------------------------------------------------------------ */

static double dist_px(const int32_t a[3], const int32_t b[3])
{
    const double dx = (double)(a[0] - b[0]) / 65536.0, dz = (double)(a[2] - b[2]) / 65536.0;
    return sqrt(dx * dx + dz * dz);
}

/* COARSE MOVEMENT, a kinematic walk with no path and no collision: each tick the unit turns toward `to` by at most
   its turnrate (engine angle units, 65536 a turn, 0 facing +z) and moves along its heading, its speed rising by its
   acceleration a tick to its maxvelocity and falling by its brakerate while the target lies more than a quarter turn
   off its heading. MEASURED on the champion's recordings (Core Prime, CORCOM from its start): the commander starts
   at rest facing +z and turns about the heading as it accelerates, 6 degrees a tick (turnrate 1030), to its 1.07
   px a tick. */
static void steer(CWORLD* w, CUNIT* u, const int32_t to[3])
{
    const TASIM_UNITDEF* d = def_of(w, u->type);
    const double dx = (double)(to[0] - u->pos[0]) / 65536.0, dz = (double)(to[2] - u->pos[2]) / 65536.0;
    const double r = sqrt(dx * dx + dz * dz), vmax = d ? (double)d->maxvelocity / 65536.0 : 0;
    double step, a;
    int diff, turn;
    if (!d || vmax <= 0 || r <= 0) return;
    diff = (int16_t)(uint16_t)((int)lround(atan2(dx, dz) * 32768.0 / M_PI) - u->heading);
    turn = d->turnrate;
    u->heading = (uint16_t)(u->heading + (diff > turn ? turn : diff < -turn ? -turn : diff));
    if (diff > 16384 || diff < -16384) {
        u->speed -= (double)d->brakerate / 65536.0;
        if (u->speed < 0) u->speed = 0;
    } else {
        u->speed += (double)d->acceleration / 65536.0;
        if (u->speed > vmax) u->speed = vmax;
    }
    step = u->speed < r ? u->speed : r;
    a = (double)u->heading * M_PI / 32768.0;
    u->pos[0] += (int32_t)lround(step * sin(a) * 65536.0);
    u->pos[2] += (int32_t)lround(step * cos(a) * 65536.0);
    u->moved = 1;
}

/* the gap between the unit's centre and a footprint's rectangle, the larger of the two axes', px */
static double gap_to(const int32_t p[3], int ox, int oz, int fx, int fz)
{
    const double x = (double)p[0] / 65536.0, z = (double)p[2] / 65536.0;
    const double gx = x < ox * 16.0 ? ox * 16.0 - x : x > (ox + fx) * 16.0 ? x - (ox + fx) * 16.0 : 0;
    const double gz = z < oz * 16.0 ? oz * 16.0 - z : z > (oz + fz) * 16.0 ? z - (oz + fz) * 16.0 : 0;
    return gx > gz ? gx : gz;
}

/* THE WALK'S ARRIVAL at a footprint: the gap above within the builder's half footprint and 7 px. MEASURED on the
   champion's recordings of Core Prime, Red Triangle and Plains & Passes: at each frame's creation its builder stood
   21.4 to 23.1 px from the site's rectangle for a 2 x 2 commander (34 builds) and 29.0 to 30.2 px for a 3 x 3
   constructor (11 builds), on the larger axis, whatever the site's footprint (3 x 3 to 8 x 6) and however far the
   walk; builddistance (60 and 40) does not enter it. */
static int arrived(const CWORLD* w, const CUNIT* u, int ox, int oz, int fx, int fz)
{
    const TASIM_UNITDEF* d = def_of(w, u->type);
    const int fb = d ? foot(d->footx > d->footz ? d->footx : d->footz) : 1;
    return gap_to(u->pos, ox, oz, fx, fz) <= 8.0 * fb + 7.0;
}

/* THE STANCE, the StartBuilding script's wait before a build's first step (engine/cob.md, MobileBuild's states:
   state 2 waits for the script to set INBUILDSTANCE). COARSE: the scripts are not run; the wait is what the
   champion's recordings measure between a frame's creation and its first progress -- a commander 34 (ARMCOM) and
   44 (CORCOM) ticks, a constructor vehicle 50 to 62, and 6 to 22 when the builder's last build ended at most 40
   ticks before, its arm not yet folded. */
#define STANCE_COMMANDER 39
#define STANCE_BUILDER   55
#define STANCE_CARRIED   12
#define STANCE_KEPT      40
static int stance(const CWORLD* w, const CUNIT* u)
{
    const TASIM_UNITDEF* d = def_of(w, u->type);
    if (u->built_end && w->gametime - u->built_end <= STANCE_KEPT) return STANCE_CARRIED;
    return d && (d->flags245 & F245_COMMANDER) ? STANCE_COMMANDER : STANCE_BUILDER;
}

static void pop(CUNIT* u)
{
    if (!u->nord) return;
    memmove(&u->ord[0], &u->ord[1], (size_t)(u->nord - 1) * sizeof u->ord[0]);
    u->nord--;
}

/* THE BUILD'S REQUEST on the builder's ledger (tasim_econ.c, tasim_econ_request): always added, granted unless
   either debt is above 0; progress only on a grant. The increment is workertime / 30 / buildtime. */
static int credit(CWORLD* w, CUNIT* b, int frame)
{
    CUNIT* f = &w->u[frame];
    const TASIM_UNITDEF *bd = def_of(w, b->type), *fd = def_of(w, f->type);
    double inc, left, dd;
    if (!bd || !fd || f->built >= 1) return f->built >= 1;
    inc = (double)bd->workertime / 30.0 / (double)(fd->buildtime > 0 ? fd->buildtime : 1);
    left = 1 - f->built;
    dd = inc < left ? inc : left;
    b->eR += dd * fd->buildcostenergy;
    b->mR += dd * fd->buildcostmetal;
    if (b->eD > 0 || b->mD > 0) return 0;
    b->eG += dd * fd->buildcostenergy;
    b->mG += dd * fd->buildcostmetal;
    f->built += dd;
    if (f->built >= 1 - 1e-12) finish(w, frame);
    return f->built >= 1;
}

/* the frame unit u works on now: a factory's, or the head build order's; 0 none */
static int working_frame(const CWORLD* w, const CUNIT* u)
{
    if (u->making && live(w, u->making) && w->u[u->making].built < 1) return u->making;
    if (u->nord && (u->ord[0].action == CA_MOBILEBUILD || u->ord[0].action == CA_VTOL_MOBILEBUILD) &&
        u->ord[0].frame && live(w, u->ord[0].frame) && w->u[u->ord[0].frame].built < 1)
        return u->ord[0].frame;
    return 0;
}

static void work_build(CWORLD* w, int s, CUNIT* u, const TASIM_UNITDEF* d)
{
    CORDER* o = &u->ord[0];
    const TASIM_UNITDEF* bd = def_of(w, o->type);
    int fx, fz, ox, oz;
    int32_t c[3];
    (void)d;
    if (!bd) { pop(u); return; }
    fx = foot(bd->footx);
    fz = foot(bd->footz);
    ox = origin(o->pos[0], fx);
    oz = origin(o->pos[2], fz);
    c[0] = centre_of(ox, fx);
    c[1] = 0;
    c[2] = centre_of(oz, fz);
    if (o->frame && (!live(w, o->frame) || w->u[o->frame].type != o->type)) {
        pop(u);
        return;
    }
    if (!o->frame) {
        int at;
        if (!arrived(w, u, ox, oz, fx, fz)) {
            const int fb = foot(d->footx > d->footz ? d->footx : d->footz);
            const int32_t aim[3] = { (int32_t)((unsigned)(2 * ox + fb) << 19), 0, (int32_t)((unsigned)(2 * oz + fb) << 19) };
            steer(w, u, aim);
            return;
        }
        u->speed = 0;
        at = structure_at(w, ox, oz, 0);
        if (at && w->u[at].owner == u->owner && w->u[at].type == o->type && w->u[at].ox == ox && w->u[at].oz == oz &&
            w->u[at].built < 1)
            o->frame = (uint16_t)at;
        else if (site_free(w, o->type, ox, oz, 0, NULL)) {
            const int f = make_unit(w, u->owner, o->type, c[0], c[2]);
            if (!f) { pop(u); return; }
            o->frame = (uint16_t)f;
            if (w->ev) w->ev(w->ev_ctx, CW_EV_START, w->gametime, u->owner, f, o->type, s);
        } else {
            w->refused_site++;
            pop(u);
            return;
        }
        o->started = 1;
        o->wait = stance(w, u);
    }
    if (o->wait > 0) {
        o->wait--;
        return;
    }
    u->built_end = w->gametime;
    if (credit(w, u, o->frame)) pop(u);
}

static void work_factory(CWORLD* w, int s, CUNIT* u, const TASIM_UNITDEF* d)
{
    CORDER* o = &u->ord[0];
    const TASIM_UNITDEF* bd = def_of(w, o->type);
    (void)d;
    if (!bd || o->count <= 0) { pop(u); return; }
    if (!u->making || !live(w, u->making)) {
        int f;
        if (w->gametime < u->ready) return;
        f = make_unit(w, u->owner, o->type, u->pos[0], u->pos[2]);
        if (!f) return;
        u->making = (uint16_t)f;
        o->started = 1;
        o->frame = (uint16_t)f;
        if (w->ev) w->ev(w->ev_ctx, CW_EV_START, w->gametime, u->owner, f, o->type, s);
    }
    if (credit(w, u, u->making)) {
        CUNIT* n = &w->u[u->making];
        const TASIM_UNITDEF* fd = def_of(w, u->type);
        /* COARSE: the unit leaves at once, a footprint south of the yard, and parks */
        n->pos[2] += (int32_t)((unsigned)(fd ? foot(fd->footz) * 8 + 24 : 40) << 16);
        n->nord = 1;
        memset(&n->ord[0], 0, sizeof n->ord[0]);
        n->ord[0].action = CA_PARK;
        n->ord[0].target = (uint16_t)WQ_NONE;
        memcpy(n->ord[0].pos, n->pos, sizeof n->pos);
        n->ord[0].serial = ++w->serial;
        u->making = 0;
        u->ready = w->gametime + CW_FACTORY_NEXT;
        o->frame = 0;
        o->started = 0;
        if (--o->count <= 0) pop(u);
    }
}

/* the walk's arrival at another unit: a structure by its footprint, a mobile unit by a 2 x 2 box about it */
static int near_unit(const CWORLD* w, const CUNIT* u, const CUNIT* t)
{
    const TASIM_UNITDEF* td = def_of(w, t->type);
    if (td && !mover(td)) return arrived(w, u, t->ox, t->oz, foot(td->footx), foot(td->footz));
    return arrived(w, u, (t->pos[0] >> 20) - 1, (t->pos[2] >> 20) - 1, 2, 2);
}

static void work_guard(CWORLD* w, CUNIT* u, const TASIM_UNITDEF* d)
{
    const CORDER* o = &u->ord[0];
    CUNIT* t = live(w, o->target);
    int f;
    if (!t || t->owner != u->owner) { pop(u); return; }
    if (!near_unit(w, u, t)) {
        steer(w, u, t->pos);
        return;
    }
    u->speed = 0;
    if ((f = working_frame(w, t)) && d->workertime) {
        u->built_end = w->gametime;
        credit(w, u, f);
    }
}

/* the anchor cell of the feature on the cell at 16.16 point p, -1 none or a marker word */
static int feature_anchor(const CWORLD* w, const int32_t p[3])
{
    const TS_MAP* m = w->map;
    const int cx = p[0] >> 20, cz = p[2] >> 20;
    int idx;
    if (cx < 0 || cz < 0 || cx >= w->w || cz >= w->h) return -1;
    idx = cz * w->w + cx;
    if (m->fdef[idx] == TS_F_FOOT) idx -= (m->back[idx] & 0xFF) * w->w + (m->back[idx] >> 8);
    return idx >= 0 && m->fdef[idx] < (unsigned)m->nfd ? idx : -1;
}

/* COARSE RECLAIM of a feature (engine/orders.md, the reclaim sweep's engine side): the builder walks to the
   feature's footprint by the build's arrival, waits the stance, then counts down 15 + (energy + metal) / 2 by 2
   every two ticks (node +0x36), and the feature's metal and energy are paid into the reclaimer's ledger of the pass
   in progress -- the pass where the champion's recording shows the seat's metal income rise by the feature's metal
   (Red Triangle, GameTime 2 340, 4.123 to 54.123) -- and the feature destroyed by the shared FEATURES_Destroy
   (ts_map_destroy), with no successor spawned. A feature gone before the payout ends the order. */
static void work_reclaim(CWORLD* w, CUNIT* u)
{
    CORDER* o = &u->ord[0];
    const int a = feature_anchor(w, o->pos);
    const TASIM_FEATUREDEF* f;
    if (a < 0 || !((f = &w->map->fd[w->map->fdef[a]])->flags & 0x80u)) { pop(u); return; }
    if (!o->started) {
        const int fx = f->footx < 1 ? 1 : f->footx > 16 ? 16 : f->footx, fz = f->footz < 1 ? 1 : f->footz > 16 ? 16 : f->footz;
        if (!arrived(w, u, a % w->w, a / w->w, fx, fz)) {
            steer(w, u, o->pos);
            return;
        }
        u->speed = 0;
        o->started = 1;
        o->wait = stance(w, u);
        o->count = 15 + (int)ceil(((double)f->energy + (double)f->metal) / 2.0);
        o->count += o->count & 1;
    }
    if (o->wait > 0) { o->wait--; return; }
    u->built_end = w->gametime;
    if (--o->count > 0) return;
    u->mP += f->metal;
    u->eP += f->energy;
    ts_map_destroy(w->map, w->cm, a, 0);
    pop(u);
}

static void work(CWORLD* w, int s)
{
    CUNIT* u = &w->u[s];
    const TASIM_UNITDEF* d = def_of(w, u->type);
    u->moved = 0;
    if (!d || u->built < 1 || !u->nord) return;
    switch (u->ord[0].action) {
    case CA_MOBILEBUILD: case CA_VTOL_MOBILEBUILD: work_build(w, s, u, d); break;
    case CA_BUILDINGBUILD: work_factory(w, s, u, d); break;
    case CA_GUARD: work_guard(w, u, d); break;
    case CA_REPAIR: {
        CUNIT* t = live(w, u->ord[0].target);
        if (!t || t->built >= 1) { pop(u); break; }
        if (!near_unit(w, u, t)) steer(w, u, t->pos);
        else {
            u->speed = 0;
            u->built_end = w->gametime;
            if (credit(w, u, u->ord[0].target)) pop(u);
        }
        break;
    }
    case CA_MOVE: case CA_PATROL: case CA_ATTACK:
        if (dist_px(u->pos, u->ord[0].pos) <= 16.0) {
            u->speed = 0;
            pop(u);
        } else
            steer(w, u, u->ord[0].pos);
        break;
    case CA_RECLAIM: case CA_VTOL_RECLAIM: work_reclaim(w, u); break;
    case CA_PARK: break;
    default: pop(u); break;
    }
}

void cw_tick(CWORLD* w)
{
    int s;
    w->gametime++;
    for (s = 1; s < CW_SLOTS; s++)
        if (w->u[s].live) work(w, s);
}

int cw_pass_due(const CWORLD* w) { return w->next_pass <= w->gametime; }

/* THE PASS, 0x401360 as tasim_econ.c's tasim_econ_pass models it, per seat over its units in slot order; with the
   three terms tasim_econ.c leaves out, each COARSE: a maker's makesmetal paid while it is active and its energy
   granted, a wind generator's windgenerator x the map's mean wind ratio, a tidal generator's tidalgenerator x tide.
   A mobile unit's EnergyUse is charged while it is active or moved this tick, as tasim_econ.c charges it. */
/* `over` gains what the store cannot hold: the pass's production past the storage, the seat's WASTE */
static void settle(double* cur, double P, double D, double G, double max, double* fD, double* fG, double* over)
{
    const double A = *cur + P;
    const double rest = A - (D <= A ? D : A);
    double c;
    *fD = D <= A ? 1 : A / D;
    *fG = G <= rest ? 1 : rest / G;
    c = rest - (G <= rest ? G : rest);
    if (c > max) *over += c - max;
    *cur = c > max ? max : c;
}

void cw_pass(CWORLD* w)
{
    int k, s;
    w->next_pass += 30;
    for (k = 0; k < CW_SEATS; k++) {
        CSEAT* z = &w->seat[k];
        double sm = 0, se = 0, EP = 0, ER = 0, EG = 0, ED = 0, MP = 0, MR = 0, MG = 0, MD = 0, fDe, fGe, fDm, fGm;
        int any = 0, cmd = 0;
        for (s = 1 + k * CW_EACH; s <= (k + 1) * CW_EACH; s++) {
            CUNIT* u = &w->u[s];
            const TASIM_UNITDEF* d;
            if (!u->live || !(d = def_of(w, u->type))) continue;
            any = 1;
            if (d->flags245 & (1u << 18)) cmd = 1;
            if (u->built >= 1) {
                if (!mover(d) && u->active) {
                    int granted = 0;
                    if (d->energyuse >= 0) {
                        u->eR += d->energyuse;
                        if (!(u->eD > 0)) { u->eG += d->energyuse; granted = 1; }
                    } else
                        u->eP += -d->energyuse;
                    if (d->extractsmetal > 0 && granted) u->mP += d->extractsmetal * u->ext_speed;
                    if (d->makesmetal && granted) u->mP += d->makesmetal;
                } else if (mover(d) && (u->active || u->moved)) {
                    /* 0x401617..0x401668: a mobile unit active or moving requests or produces its EnergyUse */
                    if (d->energyuse >= 0) {
                        u->eR += d->energyuse;
                        if (!(u->eD > 0)) u->eG += d->energyuse;
                    } else
                        u->eP += -d->energyuse;
                }
                u->eP += d->energymake + d->windgenerator * w->wind_mean + d->tidalgenerator * w->tide;
                u->mP += d->metalmake;
                se += d->energystorage;
                sm += d->metalstorage;
            }
        }
        if (!any) continue;
        for (s = 1 + k * CW_EACH; s <= (k + 1) * CW_EACH; s++) {
            const CUNIT* u = &w->u[s];
            if (!u->live) continue;
            EP += u->eP; ER += u->eR; EG += u->eG; ED += u->eD;
            MP += u->mP; MR += u->mR; MG += u->mG; MD += u->mD;
        }
        z->emax = se + (cmd ? z->be : 0);
        z->mmax = sm + (cmd ? z->bm : 0);
        z->ei = EP; z->eo = ER; z->mi = MP; z->mo = MR;
        z->etotal += EP;
        z->mtotal += MP;
        settle(&z->e, EP, ED, EG, z->emax, &fDe, &fGe, &z->ewaste);
        settle(&z->m, MP, MD, MG, z->mmax, &fDm, &fGm, &z->mwaste);
        for (s = 1 + k * CW_EACH; s <= (k + 1) * CW_EACH; s++) {
            CUNIT* u = &w->u[s];
            if (!u->live) continue;
            u->made_m = (float)u->mP;
            u->req_m = (float)u->mR;
            u->req_e = (float)u->eR;
            u->eD = (u->eG - fGe * u->eG) + (u->eD - fDe * u->eD);
            u->eP = u->eR = u->eG = 0;
            u->mD = (u->mG - fGm * u->mG) + (u->mD - fDm * u->mD);
            u->mP = u->mR = u->mG = 0;
        }
    }
}

/* ---- sight: COARSE, a radius ------------------------------------------------------------------------------- */

static void lit_build(CWORLD* w, int seat)
{
    const int bw = w->w / 2, bh = w->h / 2;
    int s;
    if (w->lit_seat == seat && w->lit_t == w->gametime) return;
    memset(w->lit, 0, (size_t)(bw + 1) * (size_t)(bh + 1));
    for (s = 1 + seat * CW_EACH; s <= (seat + 1) * CW_EACH; s++) {
        const CUNIT* u = &w->u[s];
        const TASIM_UNITDEF* d;
        int r, bx, bz, x0, z0;
        if (!u->live || u->built < 1 || !(d = def_of(w, u->type))) continue;
        r = d->sightdistance / 32 + 1;
        x0 = (u->pos[0] >> 16) / 32;
        z0 = (u->pos[2] >> 16) / 32;
        for (bz = z0 - r; bz <= z0 + r; bz++)
            for (bx = x0 - r; bx <= x0 + r; bx++)
                if (bx >= 0 && bz >= 0 && bx < bw && bz < bh &&
                    (bx - x0) * (bx - x0) + (bz - z0) * (bz - z0) <= r * r)
                    w->lit[bz * bw + bx] = 1;
    }
    w->lit_seat = seat;
    w->lit_t = w->gametime;
}

/* ---- the ops ------------------------------------------------------------------------------------------------- */

static int q_map(const WORLDQ* q, WQ_MAP* out)
{
    const CWORLD* w = W_(q);
    memset(out, 0, sizeof *out);
    out->w = w->w;
    out->h = w->h;
    out->threshold = w->threshold;
    out->sea = w->map->sea;
    out->lostype = 0;
    out->list_cap = CW_ORDERS;
    out->wind_mean = w->wind_mean;
    out->tide = w->tide;
    return 1;
}

/* the layout view: every cell of the map explored (worldq.h, ONE SEAT) */
static int q_explored(const WORLDQ* q, int cx, int cz)
{
    return cx >= 0 && cz >= 0 && cx < W_(q)->w && cz < W_(q)->h;
}

static int q_metal(const WORLDQ* q, int cx, int cz)
{
    return q_explored(q, cx, cz) ? W_(q)->map->metal[cz * W_(q)->w + cx] : -1;
}

static int q_coverage(const WORLDQ* q, int cx, int cz, int fx, int fz)
{
    int dx, dz, n = 0;
    for (dz = 0; dz < fz; dz++)
        for (dx = 0; dx < fx; dx++) n += q_metal(q, cx + dx, cz + dz) > W_(q)->threshold;
    return n;
}

static int q_mapped_point(const WORLDQ* q, const int32_t pos[3])
{
    return q_explored(q, pos[0] >> 20, pos[2] >> 20);
}

static int q_ground(const WORLDQ* q, const int32_t pos[3])
{
    const int32_t g = ts_map_ground(W_(q)->map, pos[0], pos[2]);
    return g < 0 ? 0 : g;
}

static int q_ndefs(const WORLDQ* q) { return W_(q)->L->nu + 1; }

static int q_def(const WORLDQ* q, int type, WQ_DEF* out)
{
    const TASIM_UNITDEF* d = def_of(W_(q), type);
    memset(out, 0, sizeof *out);
    if (!d) return 0;
    out->type = (uint16_t)type;
    out->fx = d->footx;
    out->fz = d->footz;
    if (d->extractsmetal > 0) {
        out->kind = WQ_KIND_MEX;
        out->strength = isfinite(d->extractsmetal) ? d->extractsmetal : 0;
    } else if (W_(q)->yard_n[type] && strchr(d->yardmap, 'G') && d->energymake > 0) {
        out->kind = WQ_KIND_GEO;
        out->strength = isfinite(d->energymake) ? d->energymake : 0;
    }
    out->yard = W_(q)->yard_n[type];
    if (d->flags241 & F241_BUILDER) out->flags |= WQ_DF_BUILDER;
    if ((d->flags241 & F241_BUILDER) && (d->flags245 & F245_ASSIST) && d->workertime) out->flags |= WQ_DF_ASSIST;
    if (d->flags241 & F241_CANFLY) out->flags |= WQ_DF_VTOL;
    if (d->flags245 & F245_RECLAIM) out->flags |= WQ_DF_RECLAIMER;
    if (d->bmcode == 1) out->flags |= WQ_DF_MOVER;
    if (d->flags245 & F245_ONOFF) out->flags |= WQ_DF_ONOFF;
    out->workertime = d->workertime;
    out->reach = d->builddistance;
    out->speed = d->maxvelocity;
    snprintf(out->name, sizeof out->name, "%s", d->unitname);
    out->mclass = d->classidx >= 0 && d->classidx < WQ_MCLASSES ? (uint8_t)d->classidx : WQ_MCLASS_NONE;
    return 1;
}

static float fin(float v) { return isfinite(v) ? v : 0; }

static int q_def_econ(const WORLDQ* q, int type, WQ_DEF_ECON* out)
{
    const TASIM_UNITDEF* d = def_of(W_(q), type);
    memset(out, 0, sizeof *out);
    if (!d) return 0;
    out->cost_m = fin(d->buildcostmetal);
    out->cost_e = fin(d->buildcostenergy);
    out->buildtime = d->buildtime > 0 ? (uint32_t)d->buildtime : 0;
    out->energymake = fin(d->energymake);
    out->energyuse = fin(d->energyuse);
    out->metalmake = fin(d->metalmake);
    out->extracts = fin(d->extractsmetal);
    out->wind = fin(d->windgenerator);
    out->tidal = fin(d->tidalgenerator);
    out->estore = fin(d->energystorage);
    out->mstore = fin(d->metalstorage);
    out->makesmetal = d->makesmetal;
    out->building = d->classidx < 0;
    out->minwater = d->minwaterdepth;
    out->radar = (int16_t)(d->radardistance > 0x7FFF ? 0x7FFF : d->radardistance);
    out->sonar = (int16_t)(d->sonardistance > 0x7FFF ? 0x7FFF : d->sonardistance);
    return 1;
}

/* the yard's bytes and their count, fx * fz, as the engine's wq_yard answers it: the way out reads a yard whose
   count is not the footprint's as no yard (impai_build.c, exits_make) */
static int q_yard(const WORLDQ* q, int type, uint8_t* out, int cap)
{
    const TASIM_UNITDEF* d = def_of(W_(q), type);
    int n;
    if (!d || !W_(q)->yard_n[type] || d->footx < 1 || d->footz < 1 || d->footx > WQ_FOOT_MAX ||
        d->footz > WQ_FOOT_MAX)
        return 0;
    n = d->footx * d->footz;
    if (n > cap) return 0;
    memcpy(out, W_(q)->yard + (size_t)type * CW_FOOT2, (size_t)n);
    return n;
}

/* the loader's build options: every side's menu merged, as ImpAI merges them (tasim_load.h) */
static int q_build_options(const WORLDQ* q, int builder_type, uint16_t* out, int cap)
{
    const TASIM_INSTALL* L = W_(q)->L;
    int k, n, row = builder_type - 1;
    if (row < 0 || row >= L->nu) return 0;
    n = L->opt_count[row];
    if (n > cap) return -1;
    for (k = 0; k < n; k++) out[k] = (uint16_t)(L->opt[L->opt_first[row] + k] + 1);
    for (k = 1; k < n; k++) {           /* ascending */
        uint16_t v = out[k];
        int j = k - 1;
        while (j >= 0 && out[j] > v) { out[j + 1] = out[j]; j--; }
        out[j + 1] = v;
    }
    return n;
}

FILE* cw_site_trace;

static int q_site_ok(const WORLDQ* q, int type, int cx, int cz, int ignore_slot, int* alt)
{
    unsigned before[CW_SITE_WHYS];
    int ok, k;
    if (!cw_site_trace) return site_free(W_(q), type, cx, cz, ignore_slot, alt);
    memcpy(before, cw_site_why, sizeof before);
    ok = site_free(W_(q), type, cx, cz, ignore_slot, alt);
    for (k = 0; k < CW_SITE_WHYS && before[k] == cw_site_why[k]; k++) {}
    fprintf(cw_site_trace, "site t=%u type=%s cell=%d,%d ignore=%d ok=%d why=%d\n", W_(q)->gametime,
            def_of(W_(q), type) ? def_of(W_(q), type)->unitname : "-", cx, cz, ignore_slot, ok, k);
    return ok;
}

static int q_blocked_alt(const WORLDQ* q, int type, int cx, int cz)
{
    const CWORLD* w = W_(q);
    (void)type;
    return cx >= 0 && cz >= 0 && cx < w->w && cz < w->h ? w->map->height[cz * w->w + cx] : 0;
}

static int q_feature(const WORLDQ* q, int cx, int cz, WQ_FEAT* out)
{
    const CWORLD* w = W_(q);
    const TS_MAP* m = w->map;
    unsigned word;
    const TASIM_FEATUREDEF* f;
    memset(out, 0, sizeof *out);
    if (cx < 0 || cz < 0 || cx >= w->w || cz >= w->h) return 0;
    word = m->fdef[cz * w->w + cx];
    if (word >= (unsigned)m->nfd) return 0;
    f = &m->fd[word];
    out->ax = cx;
    out->az = cz;
    out->def = (uint16_t)word;
    out->fx = (int16_t)(f->footx < 1 ? 1 : f->footx > 16 ? 16 : f->footx);
    out->fz = (int16_t)(f->footz < 1 ? 1 : f->footz > 16 ? 16 : f->footz);
    out->flags = (uint8_t)f->flags;
    out->gated = (uint8_t)((f->flags >> 8 & 0x08u) != 0);
    out->owner = 10;
    out->alt = m->height[cz * w->w + cx];
    out->metal = f->metal;
    out->energy = f->energy;
    return 1;
}

static int q_nslots(const WORLDQ* q) { (void)q; return CW_SLOTS; }

static int q_seat_units(const WORLDQ* q, int* first, int* last)
{
    *first = 1 + q->seat * CW_EACH;
    *last = (q->seat + 1) * CW_EACH;
    return 1;
}

static int q_unit(const WORLDQ* q, int slot, WQ_UNIT* out)
{
    const CUNIT* u = own(q, slot);
    const TASIM_UNITDEF* d;
    memset(out, 0, sizeof *out);
    if (!u || !(d = def_of(W_(q), u->type))) return 0;
    out->slot = (uint16_t)slot;
    out->type = u->type;
    out->index = (uint16_t)slot;
    out->owner = u->owner;
    out->finished = u->built >= 1;
    memcpy(out->pos, u->pos, sizeof out->pos);
    out->state = mover(d) ? 0 : STATE_BUILDING;
    out->hp_max = d->maxdamage;
    out->hp = (int32_t)(u->built >= 1 ? d->maxdamage : (double)d->maxdamage * u->built);
    out->made_m = u->made_m;
    out->req_m = u->req_m;
    out->req_e = u->req_e;
    out->active = u->active;
    return 1;
}

static void copy_order(const CWORLD* w, const CORDER* o, int place, WQ_ORDER* out)
{
    memset(out, 0, sizeof *out);
    out->place = (uint16_t)place;
    out->action = o->action;
    out->started = o->started;
    out->build = (uint8_t)((o->action == CA_MOBILEBUILD || o->action == CA_VTOL_MOBILEBUILD ||
                            o->action == CA_BUILDINGBUILD) && o->type);
    out->owned = (uint8_t)(o->frame && live(w, o->frame));
    out->type = o->type;
    out->target = o->target;
    memcpy(out->pos, o->pos, sizeof out->pos);
    out->count = o->action == CA_BUILDINGBUILD ? o->count : 0;
}

static int q_orders(const WORLDQ* q, int slot, WQ_ORDER* out, int cap)
{
    const CUNIT* u = own(q, slot);
    int k;
    if (!u) return -1;
    for (k = 0; k < u->nord && k < cap; k++) copy_order(W_(q), &u->ord[k], k, &out[k]);
    return k;
}

static int q_head(const WORLDQ* q, int slot, WQ_ORDER* out)
{
    const CUNIT* u = own(q, slot);
    if (!u) return -1;
    if (!u->nord) {
        memset(out, 0, sizeof *out);
        return 0;
    }
    copy_order(W_(q), &u->ord[0], 0, out);
    return 1;
}

static int q_can(const WORLDQ* q, int slot, int mode, int target_slot, const int32_t pos[3])
{
    const CUNIT* u = own(q, slot);
    const TASIM_UNITDEF* d;
    (void)pos;
    if (!u || !(d = def_of(W_(q), u->type))) return -1;
    switch (mode) {
    case WQ_CAN_MOVE: return mover(d) ? CA_MOVE : -1;
    case WQ_CAN_ATTACK: return mover(d) && d->weaponid[0] != TS_NONE ? CA_ATTACK : -1;
    case WQ_CAN_GUARD:
        if (!mover(d) || target_slot == (int)WQ_NONE) return -1;
        return live(W_(q), target_slot) && W_(q)->u[target_slot].owner == u->owner ? CA_GUARD : -1;
    case WQ_CAN_PATROL: return mover(d) ? CA_PATROL : -1;
    case WQ_CAN_STOP: return CA_STOP;
    case 8:                 /* repair or assist: a frame of the seat's own (the resolver's mode 8) */
        if (!d->workertime || target_slot == (int)WQ_NONE || !live(W_(q), target_slot)) return -1;
        return W_(q)->u[target_slot].built < 1 ? CA_REPAIR : CA_GUARD;
    case 14:                /* build at a site: MOBILEBUILD, or VTOL_MOBILEBUILD for a builder that flies */
        if (!mover(d) || !(d->flags241 & F241_BUILDER)) return -1;
        return d->flags241 & F241_CANFLY ? CA_VTOL_MOBILEBUILD : CA_MOBILEBUILD;
    case WQ_CAN_RECLAIM: {  /* a reclaimable feature at the point; a unit's reclaim is OFF */
        const int a = target_slot == (int)WQ_NONE && pos ? feature_anchor(W_(q), pos) : -1;
        return (d->flags245 & F245_RECLAIM) && a >= 0 && (W_(q)->map->fd[W_(q)->map->fdef[a]].flags & 0x80u)
                   ? (d->flags241 & F241_CANFLY ? CA_VTOL_RECLAIM : CA_RECLAIM) : -1;
    }
    default: return -1;     /* OFF: the D-gun */
    }
}

static int q_action(const WORLDQ* q, int act)
{
    static const int8_t map[WQ_ACTS] = { CA_MOBILEBUILD, CA_VTOL_MOBILEBUILD, CA_RECLAIM, CA_VTOL_RECLAIM,
                                         CA_RESURRECT, CA_BUILDINGBUILD, CA_PARK, CA_ACTIVATE, CA_DEACTIVATE };
    (void)q;
    return act >= 0 && act < WQ_ACTS ? map[act] : -1;
}

static int in_menu(const WORLDQ* q, int builder_type, int type)
{
    uint16_t opt[2048];
    int n = q_build_options(q, builder_type, opt, 2048), k;
    for (k = 0; k < n; k++)
        if (opt[k] == type) return 1;
    return 0;
}

static int same_node(const CORDER* o, const WQ_ORDER* e)
{
    return o->action == e->action && o->type == e->type && o->pos[0] == e->pos[0] && o->pos[2] == e->pos[2] &&
           o->target == e->target;
}

/* THE ORDER'S CHECK, one for order and order_test: 1 when the command is accepted */
static int check(const WORLDQ* q, const WQ_CMD* c)
{
    const CWORLD* w = W_(q);
    const CUNIT* u = own(q, c->unit);
    const TASIM_UNITDEF* d;
    int k;
    if (!u || !(d = def_of(w, u->type))) return 0;
    if ((c->inc & WQ_INC_UNIT) && u->birth != c->birth) return 0;
    if (c->target != WQ_NONE && c->verb != WQ_CMD_REMOVE && c->verb != WQ_CMD_QUEUE) {
        const CUNIT* t = live(w, c->target);
        if (!t) return 0;
        if ((c->inc & WQ_INC_TARGET) && t->birth != c->tbirth) return 0;
    }
    switch (c->verb) {
    case WQ_CMD_NEW: case WQ_CMD_CLICK:
        if (!wq_cmd_formed(c, CA_COUNT, (unsigned)q_ndefs(q), w->w, w->h)) return 0;
        if ((c->action == CA_MOBILEBUILD || c->action == CA_VTOL_MOBILEBUILD) &&
            (!c->type || !mover(d) || !in_menu(q, u->type, c->type)))
            return 0;
        if ((c->action == CA_GUARD || c->action == CA_REPAIR) && c->target == WQ_NONE) return 0;
        if (c->action == CA_RECLAIM || c->action == CA_VTOL_RECLAIM) {
            const int a = c->target == WQ_NONE ? feature_anchor(w, c->pos) : -1;
            return (d->flags245 & F245_RECLAIM) && a >= 0 && (w->map->fd[w->map->fdef[a]].flags & 0x80u);
        }
        if (c->action == CA_RESURRECT) return 0;
        return 1;
    case WQ_CMD_REMOVE:
        for (k = 0; k < u->nord; k++)
            if (same_node(&u->ord[k], &c->expect)) return 1;
        return 0;
    case WQ_CMD_QUEUE:
        return !mover(d) && (d->flags241 & F241_BUILDER) && c->count >= 1 && c->count <= WQ_QUEUE_MAX &&
               in_menu(q, u->type, c->type) && u->nord < CW_ORDERS;
    }
    return 0;
}


static int q_order_test(const WORLDQ* q, const WQ_CMD* c) { return check(q, c) ? WQ_OK : WQ_REFUSED; }

static void append(CWORLD* w, CUNIT* u, const WQ_CMD* c)
{
    CORDER* o;
    if (u->nord >= CW_ORDERS) { w->refused_order++; return; }
    o = &u->ord[u->nord++];
    memset(o, 0, sizeof *o);
    o->action = c->action;
    o->type = c->type;
    o->target = c->target;
    memcpy(o->pos, c->pos, sizeof o->pos);
    o->serial = ++w->serial;
}

static int q_order(const WORLDQ* q, const WQ_CMD* c)
{
    CWORLD* w = W_(q);
    CUNIT* u;
    int k;
    if (!check(q, c)) {
        w->refused_order++;
        return WQ_REFUSED;
    }
    u = own(q, c->unit);
    switch (c->verb) {
    case WQ_CMD_REMOVE:
        for (k = 0; k < u->nord; k++)
            if (same_node(&u->ord[k], &c->expect)) {
                memmove(&u->ord[k], &u->ord[k + 1], (size_t)(u->nord - k - 1) * sizeof u->ord[0]);
                u->nord--;
                if (k == 0 && u->making) u->making = 0;
                break;
            }
        return WQ_OK;
    case WQ_CMD_QUEUE:
        if (u->nord && u->ord[u->nord - 1].action == CA_BUILDINGBUILD && u->ord[u->nord - 1].type == c->type)
            u->ord[u->nord - 1].count += c->count;
        else {
            append(w, u, c);
            u->ord[u->nord - 1].action = CA_BUILDINGBUILD;
            u->ord[u->nord - 1].count = c->count;
        }
        return WQ_OK;
    }
    if (c->action == CA_ACTIVATE || c->action == CA_DEACTIVATE) {
        u->active = c->action == CA_ACTIVATE;
        return WQ_OK;
    }
    if (c->action == CA_STOP) {
        u->nord = 0;
        u->making = 0;
        return WQ_OK;
    }
    if (c->verb == WQ_CMD_CLICK && c->shift) {
        for (k = 0; k < u->nord; k++) {
            const CORDER* o = &u->ord[k];
            if (o->action == c->action && llabs((long long)o->pos[0] - c->pos[0]) <= (16 << 16) &&
                llabs((long long)o->pos[2] - c->pos[2]) <= (16 << 16)) {
                memmove(&u->ord[k], &u->ord[k + 1], (size_t)(u->nord - k - 1) * sizeof u->ord[0]);
                u->nord--;
                return WQ_OK;
            }
        }
        append(w, u, c);
        return WQ_OK;
    }
    if (!c->shift) {
        u->nord = 0;
        u->making = 0;
    }
    append(w, u, c);
    return WQ_OK;
}

static int q_economy(const WORLDQ* q, WQ_ECON* out)
{
    const CSEAT* z = &W_(q)->seat[q->seat];
    out->metal = (float)z->m;
    out->energy = (float)z->e;
    out->metal_max = (float)z->mmax;
    out->energy_max = (float)z->emax;
    out->metal_in = (float)z->mi;
    out->energy_in = (float)z->ei;
    out->metal_out = (float)z->mo;
    out->energy_out = (float)z->eo;
    return WQ_OK;
}

static int q_gametime(const WORLDQ* q) { return (int)W_(q)->gametime; }

static int q_block_lit(const WORLDQ* q, int bx, int bz)
{
    CWORLD* w = W_(q);
    if (bx < 0 || bz < 0 || bx >= w->w / 2 || bz >= w->h / 2) return 0;
    lit_build(w, q->seat);
    return w->lit[bz * (w->w / 2) + bx];
}

static int q_observe(const WORLDQ* q, int slot, int contact, WQ_OBS* out)
{
    CWORLD* w = W_(q);
    const CUNIT* u = live(w, slot);
    int bx, bz;
    (void)contact;
    memset(out, 0, sizeof *out);
    if (!u) return 0;
    bx = (u->pos[0] >> 16) / 32;
    bz = (u->pos[2] >> 16) / 32;
    bx = bx < 0 ? 0 : bx >= w->w / 2 ? w->w / 2 - 1 : bx;
    bz = bz < 0 ? 0 : bz >= w->h / 2 ? w->h / 2 - 1 : bz;
    if (u->owner == q->seat) out->seen = WQ_SEEN_OWN;
    else if (q_block_lit(q, bx, bz)) out->seen = WQ_SEEN_LOS;
    else return 0;
    out->owner = u->owner;
    out->type = u->type;
    out->bx = (uint16_t)bx;
    out->bz = (uint16_t)bz;
    out->layer = WQ_LAYER_SURFACE;
    out->birth_known = 1;
    out->birth = u->birth;
    return 1;
}

/* OFF: radar. A pass completes at once with no contact; the seat's own units get their incarnation, as the
   publish writes them (worldq.h, WQ_RADAR_HIT). */
static int q_radar_step(const WORLDQ* q, WQ_RADAR* st, uint8_t* bits, int nbytes, const WQ_HITS* hits,
                        int32_t* budget)
{
    const CWORLD* w = W_(q);
    int s;
    if (nbytes < (int)WQ_RADAR_BYTES(CW_SLOTS) || !hits || hits->n < CW_SLOTS) return 0;
    memset(bits, 0, (size_t)nbytes);
    for (s = 1 + q->seat * CW_EACH; s <= (q->seat + 1) * CW_EACH; s++)
        if (w->u[s].live) {
            WQ_RADAR_HIT* h = wq_hit(hits, (unsigned)s);
            if (h->birth != w->u[s].birth || !h->known) {
                h->birth = w->u[s].birth;
                h->known = 1;
                if (hits->stamp) h->at = w->gametime;
            }
        }
    *budget -= 1;
    memset(st, 0, sizeof *st);
    return 1;
}

/* THE CONTENT MAP: the shared core's per-cell content rule (tasim_class.c) folded for the class footprint */
static int q_passable(const WORLDQ* q, int mclass, int x0, int z0, int w_, int h_, uint8_t* out, size_t cap)
{
    const CWORLD* w = W_(q);
    const TS_CLASSMAP* c;
    int fx, fz, x, z, gw;
    if (w_ < 1 || h_ < 1 || cap < WQ_PASS_CAP(w_, h_)) return 0;
    if (mclass < 0 || mclass >= WQ_MCLASSES || !(c = &w->cm->c[mclass])->present) {
        memset(out, 0, (size_t)w_ * (size_t)h_);
        return 1;
    }
    fx = c->fx < 1 ? 1 : c->fx;
    fz = c->fz < 1 ? 1 : c->fz;
    if (TS_FOLD_CAP(w_, h_, fx, fz) > cap) return 0;
    gw = w_ + fx + 2;
    for (z = 0; z < h_ + fz + 2; z++)
        for (x = 0; x < gw; x++) {
            const int cx = x0 - 1 + x, cz = z0 - 1 + z;
            out[z * gw + x] = (uint8_t)(cx >= 0 && cz >= 0 && cx < w->w && cz < w->h
                                            ? ts_class_content(w->cm, mclass, cz * w->w + cx) : 0);
        }
    ts_class_fold(out, w_, h_, fx, fz);
    return 1;
}

static int q_starts(const WORLDQ* q, WQ_START* out, int cap)
{
    const CWORLD* w = W_(q);
    int k;
    for (k = 0; k < w->nstart && k < cap; k++) out[k] = w->start[k];
    return w->nstart;
}

static const WORLDQ_OPS OPS = {
    q_map, q_explored, q_metal, q_coverage, q_mapped_point, q_ground, q_ndefs, q_def, q_def_econ, q_yard,
    q_build_options, q_site_ok, q_blocked_alt, q_feature, q_nslots, q_seat_units, q_unit, q_orders, q_head, q_can,
    q_action, q_order, q_economy, q_gametime, q_observe, q_block_lit, q_radar_step, q_passable, q_starts,
    q_order_test
};

void cw_open(CWORLD* w, WORLDQ* q, int seat)
{
    q->ops = &OPS;
    q->self = w;
    q->seat = seat;
}
