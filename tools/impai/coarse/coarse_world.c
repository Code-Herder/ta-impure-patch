/* coarse_world -- the lean world (coarse_world.h). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "coarse_world.h"
#include "tasim_cobfire.h"
#include "tasim_dmg.h"
#include "tasim_roles.h"

#define F241_BUILDER  (1u << 6)
#define F241_CANFLY   (1u << 11)
#define F241_UPRIGHT  (1u << 20)
#define F245_ONOFF    (1u << 2)
#define F245_ASSIST   (1u << 9)
#define F245_RECLAIM  (1u << 10)
#define F245_COMMANDER (1u << 18)
#define F241_ACTIVATE (1u << 18)
#define F241_INIT_CLOAKED (1u << 4)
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

static int  war_init(CWORLD* w);
static void war_free(CWORLD* w);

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
    for (t = 0; t < CW_SEATS; t++) w->seat[t].income = 1;
    w->u = (CUNIT*)calloc(CW_SLOTS, sizeof *w->u);
    w->yard = (uint8_t*)calloc((size_t)(L->nu + 1), CW_FOOT2);
    w->yard_n = (uint8_t*)calloc((size_t)(L->nu + 1), 1);
    w->occ = (uint16_t*)calloc((size_t)w->w * (size_t)w->h, sizeof *w->occ);
    if (!w->u || !w->yard || !w->yard_n || !w->occ) return -1;
    for (t = 1; t <= L->nu; t++)
        w->yard_n[t] = (uint8_t)(tasim_yard_cells(&L->u[t - 1], w->yard + (size_t)t * CW_FOOT2, CW_FOOT2) > 0);
    return war_init(w);
}

void cw_free(CWORLD* w)
{
    free(w->u);
    free(w->yard);
    free(w->yard_n);
    free(w->occ);
    war_free(w);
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
    u->hp = 1;
    if (s > w->top[seat]) w->top[seat] = s;
    w->seat[seat].alive++;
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
        w->u[s].hp = d ? d->maxdamage : 1;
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
   either debt is above 0; progress only on a grant. The increment is the build step's work over buildtime, the work
   floor(workertime / 30): the engine divides the def's workertime by 30 in integers (0x88888889, sar 4) before the
   step 0x41BA60 takes it as a float -- BuildingBuild at 0x4029E6, MobileBuild 0x403E1D, HelpBuild 0x404111
   (engine/weapons.md, the unit reclaim step's row; engine/cob.md, MobileBuild's states). So a plant of workertime
   100 builds at 3 a tick, not 3.33: MEASURED 2026-11-24 on Full Moon ac-0 (engine-rush-prod1, ARMVP), the Flash's
   metal drawn 5.69 a pass where 106 x 3.33 / 1 676 x 30 would draw 6.33. */
static int credit(CWORLD* w, CUNIT* b, int frame)
{
    CUNIT* f = &w->u[frame];
    const TASIM_UNITDEF *bd = def_of(w, b->type), *fd = def_of(w, f->type);
    double inc, left, dd;
    if (!bd || !fd || f->built >= 1) return f->built >= 1;
    inc = (double)(bd->workertime / 30) / (double)(fd->buildtime > 0 ? fd->buildtime : 1);
    left = 1 - f->built;
    dd = inc < left ? inc : left;
    b->eR += dd * fd->buildcostenergy;
    b->mR += dd * fd->buildcostmetal;
    if (b->eD > 0 || b->mD > 0) return 0;
    b->eG += dd * fd->buildcostenergy;
    b->mG += dd * fd->buildcostmetal;
    f->built += dd;
    f->hp += dd * fd->maxdamage;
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

static void walk_to(CWORLD* w, CUNIT* u, const int32_t to[3], uint32_t serial);
static void work_attack(CWORLD* w, CUNIT* u, const TASIM_UNITDEF* d);

/* THE MOVE'S END SHORT OF THE SITE: the walk's plan for this point found no way to the point's block and its
   waypoints are spent, so the builder stands at the reached block nearest the site -- where the engine's mover posts
   the move's end, event 0x40, to MobileBuild. [INFERRED] that the engine's mover gives up where the class map's
   blocks give out: MEASURED on Core Prime cc-1's engine recording (ImpAI seat 1), eight CORCKs sent between GameTime
   13 440 and 28 500 to one CORALAB site on the top of the map's raised band (height 255, its sides some 23 a cell)
   each stopped at the band's foot, 180-190 px from the site, and lost the order there with no frame made. */
static int walk_ended_short(const CUNIT* u, const int32_t to[3])
{
    return u->plan_short && u->iwp >= u->nwp && !u->wp_more && u->plan_goal[0] == to[0] >> 16 &&
           u->plan_goal[1] == to[2] >> 16;
}

/* MOBILEBUILD'S REACH ABANDON (engine/orders.md): at the move's end, the integer distance from the builder to the
   site's centre, less (int)(8 hypot) of the builder's footprint and of the site type's, past the builder's
   builddistance ends the order ("I can't reach the construction site", 0x403B45..0x403C56). The controller's
   Standby that follows is the world's no order. */
static int beyond_reach(const CUNIT* u, const TASIM_UNITDEF* d, const TASIM_UNITDEF* bd, const int32_t c[3])
{
    const int dist = (int)dist_px(u->pos, c);
    const int bf = (int)(8.0 * hypot(d->footx, d->footz)), sf = (int)(8.0 * hypot(bd->footx, bd->footz));
    return dist - bf - sf > (int)d->builddistance;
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
            if (walk_ended_short(u, aim) && beyond_reach(u, d, bd, c)) {
                u->speed = 0;
                w->reach_abandon++;
                if (w->trace)
                    fprintf(w->trace, "abandon t=%u seat=%d slot=%d type=%d site=%d,%d at=%d,%d\n", w->gametime, u->owner,
                            s, o->type, c[0] >> 16, c[2] >> 16, u->pos[0] >> 16, u->pos[2] >> 16);
                pop(u);
                return;
            }
            walk_to(w, u, aim, o->serial);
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

/* THE YARD'S HOLD: BuildingBuild 0x402640's state 2 tests the frame's footprint with the placement test 0x47DB70,
   pushing no unit to ignore (0x402896), so every unit standing on it counts, and on a refusal sleeps 15 ticks
   (0x4028A2..0x4028A6) and asks again (engine/map.md, *A lab can open its yard*). So a plant's next product waits
   for the last one to drive off the yard. MEASURED on engine-r2's recordings (Comet Catcher ac-0, Painted Desert
   ca-1, Full Moon ac-0, the vehicle plants' 21 products to 12 000): the next frame was created 2 to 15 ticks after
   the first tick the previous product's footprint (unit +0x76/+0x78 by +0x7E/+0x80) left the frame's, 29 to 157
   ticks after its completion. 1 when a live unit's footprint, the cells origin() gives its centre, overlaps the
   footprint `type` would take centred at `at` */
#define CW_YARD_RETRY 15
static int yard_taken(const CWORLD* w, int type, const int32_t at[3])
{
    const TASIM_UNITDEF* td = def_of(w, type);
    int k, s, fx, fz, x0, z0;
    if (!td) return 0;
    fx = foot(td->footx);
    fz = foot(td->footz);
    x0 = origin(at[0], fx);
    z0 = origin(at[2], fz);
    for (k = 0; k < CW_SEATS; k++)
        for (s = 1 + k * CW_EACH; s <= w->top[k]; s++) {
            const CUNIT* v = &w->u[s];
            const TASIM_UNITDEF* d;
            int ux, uz, ufx, ufz;
            if (!v->live || !(d = def_of(w, v->type)) || !mover(d)) continue;
            ufx = foot(d->footx);
            ufz = foot(d->footz);
            ux = origin(v->pos[0], ufx);
            uz = origin(v->pos[2], ufz);
            if (ux < x0 + fx && x0 < ux + ufx && uz < z0 + fz && z0 < uz + ufz) return 1;
        }
    return 0;
}

static void work_factory(CWORLD* w, int s, CUNIT* u, const TASIM_UNITDEF* d)
{
    CORDER* o = &u->ord[0];
    const TASIM_UNITDEF* bd = def_of(w, o->type);
    (void)d;
    if (!bd || o->count <= 0) { pop(u); return; }
    /* A DEAD FRAME ENDS ITS PRODUCT: the frame's death event ends the build order's step and takes one from its
       count as a finished unit does, with nothing paid back (BuildingBuild 0x402640, event 8 at 0x402726..0x402751,
       the count node+0x3A at 0x402740; DISASSEMBLED 2026-11-23); the next frame begins at once */
    if (u->making && (!live(w, u->making) || w->u[u->making].type != o->type || w->u[u->making].owner != u->owner)) {
        u->making = 0;
        o->frame = 0;
        o->started = 0;
        if (--o->count <= 0) { pop(u); return; }
    }
    if (!u->making) {
        int f;
        if (w->gametime < u->ready) return;
        if (yard_taken(w, o->type, u->pos)) {
            u->ready = w->gametime + CW_YARD_RETRY;
            return;
        }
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
        /* THE PARK (GetBuilt 0x402DA0's PARK, handler 0x4061A0): the product drives off the yard from where it was
           made, from rest, as THE YARD'S HOLD needs it to. COARSE: its goal is a footprint south of the yard, in a
           straight line (MEASURED on engine-r2's Comet Catcher ac-0, ARMFLASH 1509: from rest at its frame's point,
           due +z, 1.1 px a tick after 60 ticks) */
        n->nord = 1;
        memset(&n->ord[0], 0, sizeof n->ord[0]);
        n->ord[0].action = CA_PARK;
        n->ord[0].target = (uint16_t)WQ_NONE;
        memcpy(n->ord[0].pos, n->pos, sizeof n->pos);
        n->ord[0].pos[2] += (int32_t)((unsigned)(fd ? foot(fd->footz) * 8 + 24 : 40) << 16);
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
        walk_to(w, u, t->pos, o->serial);
        return;
    }
    u->speed = 0;
    if ((f = working_frame(w, t)) && d->workertime) {
        u->built_end = w->gametime;
        credit(w, u, f);
    }
}

/* HELPBUILD 0x403F70 (engine/orders.md, *HelpBuild's walk and its abandon*): state 0 starts a walk to the target's
   position as it stands then and sets the node's wait mask 0xE8, so the handler runs again only on the walk's events;
   state 1, at the walk's end, returns 5 for a target already finished. A frame finished while its helper walks
   therefore leaves the helper walking on to where the frame stood -- a factory's product to the plant's yard, after
   the product has left it -- and the help ends there. MEASURED on Core Prime cc-1's two engine recordings (ImpAI seat
   1, GameTime 11 000-34 000, the order lists every 60 ticks): 26 of the 68 helps of one game's CORCKs and 18 of
   the 41 of the other's outlived their frame, 47 % of the helps' held ticks in both, the point kept in the node
   (+0x22, +0x2A).
   COARSE: the walk's end is the arrival test the build uses (the target's footprint for a structure, a 2 x 2 at the
   kept point for a mobile frame), and a help whose target dies ends at once [INFERRED: the death's wake of the node
   is not traced]. */
static void work_help(CWORLD* w, CUNIT* u)
{
    CORDER* o = &u->ord[0];
    CUNIT* t = live(w, o->target);
    const TASIM_UNITDEF* td;
    int there;
    if (!t) { pop(u); return; }
    if (!o->walking) {
        memcpy(o->goal, t->pos, sizeof o->goal);
        o->walking = 1;
    }
    td = def_of(w, t->type);
    there = td && !mover(td) ? near_unit(w, u, t)
                             : arrived(w, u, (o->goal[0] >> 20) - 1, (o->goal[2] >> 20) - 1, 2, 2);
    if (!there) {
        walk_to(w, u, o->goal, o->serial);
        return;
    }
    if (t->built >= 1) { pop(u); return; }
    u->speed = 0;
    u->built_end = w->gametime;
    if (credit(w, u, o->target)) pop(u);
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
static void kill_unit(CWORLD* w, int s, int by);

/* COARSE RECLAIM OF A UNIT, the seat's own (engine/weapons.md, ReclaimUnit 0x404730 and the step 0x438650,
   DISASSEMBLED): in range, a hit every 16 ticks of workertime x the target's maxdamage x 15 over
   max(its metal cost, 10) x 300 lowers the target's health (the reclaimer's veterancy factor left at 1), and
   the death by that hit credits the whole metal cost of a finished unit to the reclaimer's ledger
   (0x486C9E..0x486D1E; the difficulty's scale left out). The count is the order's hit counter, 2 a pair of
   ticks to 16. A target gone ends the order. */
static void work_reclaim_unit(CWORLD* w, CUNIT* u)
{
    CORDER* o = &u->ord[0];
    CUNIT* t = live(w, o->target);
    const TASIM_UNITDEF *d = def_of(w, u->type), *td = t ? def_of(w, t->type) : NULL;
    if (!t || !d || !td || t->owner != u->owner) { pop(u); return; }
    if (!near_unit(w, u, t)) {
        walk_to(w, u, t->pos, o->serial);
        return;
    }
    u->speed = 0;
    u->built_end = w->gametime;
    if (++o->count < 16) return;
    o->count = 0;
    t->hp -= (double)d->workertime * (double)td->maxdamage * 15.0 /
             ((td->buildcostmetal > 10.0 ? (double)td->buildcostmetal : 10.0) * 300.0);
    if (t->hp > 0.0) return;
    if (t->built >= 1) u->mP += td->buildcostmetal;
    kill_unit(w, o->target, -1);
    pop(u);
}

static void work_reclaim(CWORLD* w, CUNIT* u)
{
    CORDER* o = &u->ord[0];
    const int a = feature_anchor(w, o->pos);
    const TASIM_FEATUREDEF* f;
    if (o->target != WQ_NONE) { work_reclaim_unit(w, u); return; }
    if (a < 0 || !((f = &w->map->fd[w->map->fdef[a]])->flags & 0x80u)) { pop(u); return; }
    if (!o->started) {
        const int fx = f->footx < 1 ? 1 : f->footx > 16 ? 16 : f->footx, fz = f->footz < 1 ? 1 : f->footz > 16 ? 16 : f->footz;
        if (!arrived(w, u, a % w->w, a / w->w, fx, fz)) {
            walk_to(w, u, o->pos, o->serial);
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
    if (u->para > 0) {
        u->para -= d ? d->maxdamage / 150.0 : u->para;
        if (u->para > u->hp) return;        /* stunned */
    }
    if (!d || u->built < 1 || !u->nord) return;
    switch (u->ord[0].action) {
    case CA_MOBILEBUILD: case CA_VTOL_MOBILEBUILD: work_build(w, s, u, d); break;
    case CA_BUILDINGBUILD: work_factory(w, s, u, d); break;
    case CA_GUARD: work_guard(w, u, d); break;
    case CA_REPAIR: work_help(w, u); break;
    case CA_MOVE: case CA_PATROL:
        if (dist_px(u->pos, u->ord[0].pos) <= 16.0) {
            u->speed = 0;
            pop(u);
        } else
            walk_to(w, u, u->ord[0].pos, u->ord[0].serial);
        break;
    case CA_ATTACK: case CA_ATTACKSPECIAL: work_attack(w, u, d); break;
    case CA_RECLAIM: case CA_VTOL_RECLAIM: work_reclaim(w, u); break;
    case CA_PARK:
        if (dist_px(u->pos, u->ord[0].pos) > 1.0) steer(w, u, u->ord[0].pos);
        else u->speed = 0;
        break;
    default: pop(u); break;
    }
}

static void sight_update(CWORLD* w, int s);
static void fight_tick(CWORLD* w);

void cw_tick(CWORLD* w)
{
    int s, k;
    w->gametime++;
    for (k = 0; k < CW_SEATS; k++)
        for (s = 1 + k * CW_EACH; s <= w->top[k]; s++)
            if (w->u[s].live) work(w, s);
    fight_tick(w);
    for (k = 0; k < CW_SEATS; k++)
        for (s = 1 + k * CW_EACH; s <= w->top[k]; s++)
            if (w->u[s].live || w->u[s].lit_r || w->u[s].rad_r) sight_update(w, s);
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

static double rnd(CWORLD* w);

/* THE WIND, on the engine's clock (engine/map.md, The wind, 0x490C40): once GameTime passes `next`, the engine moves
   `next` on by 30 (5 + rand() 10 / 0x8000) ticks -- 150..420, a new wind every 9.5 s on average -- and draws a speed
   uniform on [lo, hi - 1] (lo alone when the range is under 2); every pass until the next draw pays a windgenerator
   min(speed, 5000) / 5000 of its key (the divisor main+0x37EC8, coarse.py WIND_DIVISOR). So the income a wind farm
   gives holds for seconds at a time, as the brain sees it in the engine, rather than changing every pass. Without
   the range, the mean (cw_init). COARSE: the draw is tested at the pass, not each tick, and from the world's
   generator, not the CRT's rand and the sim's. */
void cw_pass(CWORLD* w)
{
    int k, s;
    w->next_pass += 30;
    if (w->wind_hi) {
        if (w->gametime > w->wind_next) {
            const int span = w->wind_hi - w->wind_lo >= 2 ? w->wind_hi - w->wind_lo : 1;
            const int speed = w->wind_lo + (int)(rnd(w) * span);
            w->wind_next += 30u * (5u + (uint32_t)(rnd(w) * 10));
            w->wind_now = (float)((speed < 5000 ? (speed < 0 ? 0 : speed) : 5000) / 5000.0);
        }
    } else
        w->wind_now = w->wind_mean;
    for (k = 0; k < CW_SEATS; k++) {
        CSEAT* z = &w->seat[k];
        double sm = 0, se = 0, EP = 0, ER = 0, EG = 0, ED = 0, MP = 0, MR = 0, MG = 0, MD = 0, fDe, fGe, fDm, fGm;
        int any = 0, cmd = 0;
        for (s = 1 + k * CW_EACH; s <= w->top[k]; s++) {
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
                u->eP += d->energymake + d->windgenerator * w->wind_now + d->tidalgenerator * w->tide;
                u->mP += d->metalmake;
                se += d->energystorage;
                sm += d->metalstorage;
            }
        }
        if (!any) continue;
        for (s = 1 + k * CW_EACH; s <= w->top[k]; s++) {
            CUNIT* u = &w->u[s];
            if (!u->live) continue;
            if (z->income != 1) { u->eP *= z->income; u->mP *= z->income; }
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
        for (s = 1 + k * CW_EACH; s <= w->top[k]; s++) {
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

/* ---- the seed ------------------------------------------------------------------------------------------------ */

/* splitmix64: one state word, so the seed alone makes the sequence */
static double rnd(CWORLD* w)
{
    uint64_t z = (w->rng += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z ^= z >> 31;
    return (double)(z >> 11) / 9007199254740992.0;
}

void cw_seed(CWORLD* w, uint64_t seed, int wind_lo, int wind_hi)
{
    w->rng = seed;
    w->wind_lo = wind_lo;
    w->wind_hi = wind_hi > wind_lo ? wind_hi : 0;
}

int cw_alive(const CWORLD* w, int seat) { return seat >= 0 && seat < CW_SEATS ? (int)w->seat[seat].alive : 0; }

double cw_unit_frac(const CWORLD* w, int slot)
{
    const CUNIT* u = live(w, slot);
    const TASIM_UNITDEF* d = u ? def_of(w, u->type) : NULL;
    if (!d || !d->maxdamage) return 0;
    return (u->hp > 0 ? u->hp : 0) / d->maxdamage * (u->built < 1 ? u->built : 1);
}

/* ---- the world's war memory ---------------------------------------------------------------------------------- */

static int war_init(CWORLD* w)
{
    const TASIM_INSTALL* L = w->L;
    int k, i, n = 0;
    w->wind_now = w->wind_mean;
    w->bw = w->w / 2;
    w->bh = w->h / 2;
    w->sw = (w->w * 16 + CW_SECT - 1) / CW_SECT;
    w->sh = (w->h * 16 + CW_SECT - 1) / CW_SECT;
    for (k = 0; k < CW_SEATS; k++) {
        w->sight[k] = (uint16_t*)calloc((size_t)w->bw * w->bh, sizeof(uint16_t));
        w->radar[k] = (uint16_t*)calloc((size_t)w->bw * w->bh, sizeof(uint16_t));
        if (!w->sight[k] || !w->radar[k]) return -1;
    }
    w->sect_head = (uint16_t*)calloc((size_t)w->sw * w->sh, sizeof(uint16_t));
    w->sect_next = (uint16_t*)calloc(CW_SLOTS, sizeof(uint16_t));
    w->pf_g = (int32_t*)calloc((size_t)w->bw * w->bh, sizeof(int32_t));
    w->pf_from = (int32_t*)calloc((size_t)w->bw * w->bh, sizeof(int32_t));
    w->pf_seen = (uint32_t*)calloc((size_t)w->bw * w->bh, sizeof(uint32_t));
    w->pf_heap = (int32_t*)calloc((size_t)w->bw * w->bh * 16 + 16, sizeof(int32_t));
    if (!w->sect_head || !w->sect_next || !w->pf_g || !w->pf_from || !w->pf_seen || !w->pf_heap) return -1;
    /* a class's blocks: the best code among the block's four first cells, so a pass one cell wide stays open */
    for (k = 0; k < TS_CLASSES; k++) {
        int bx, bz;
        if (!w->cm->c[k].present) continue;
        if (!(w->blk_ok[k] = (uint8_t*)calloc((size_t)w->bw * w->bh, 1))) return -1;
        for (bz = 0; bz < w->bh; bz++)
            for (bx = 0; bx < w->bw; bx++) {
                int best = 0, dx, dz;
                for (dz = 0; dz < 2; dz++)
                    for (dx = 0; dx < 2; dx++) {
                        const int c = ts_class_code(w->cm, k, 2 * bx + dx, 2 * bz + dz);
                        const int v = c >= 3 ? 2 : c > 0 ? 1 : 0;
                        if (v > best) best = v;
                    }
                w->blk_ok[k][bz * w->bw + bx] = (uint8_t)best;
            }
    }
    /* each weapon's [DAMAGE] rows as types, the first row a type's name matches without case (ts_stricmp) */
    w->wdmg_first = (int32_t*)calloc((size_t)L->nw + 1, sizeof(int32_t));
    w->wdmg_n = (int32_t*)calloc((size_t)L->nw + 1, sizeof(int32_t));
    w->wdmg_type = (uint16_t*)calloc((size_t)L->ndmg + 1, sizeof(uint16_t));
    w->wdmg_val = (int32_t*)calloc((size_t)L->ndmg + 1, sizeof(int32_t));
    if (!w->wdmg_first || !w->wdmg_n || !w->wdmg_type || !w->wdmg_val) return -1;
    for (i = 0; i < L->nw; i++) {
        int r;
        w->wdmg_first[i] = n;
        for (r = 0; r < L->dmg_count[i]; r++) {
            const TASIM_LOAD_DMG* row = &L->dmg[L->dmg_first[i] + r];
            const int t = cw_type_of(w, row->name);
            int j;
            if (!t) continue;
            for (j = w->wdmg_first[i]; j < n && w->wdmg_type[j] != t; j++) {}
            if (j < n) continue;
            w->wdmg_type[n] = (uint16_t)t;
            w->wdmg_val[n] = row->damage;
            n++;
        }
        w->wdmg_n[i] = n - w->wdmg_first[i];
    }
    return 0;
}

static void war_free(CWORLD* w)
{
    int k;
    for (k = 0; k < CW_SEATS; k++) {
        free(w->sight[k]);
        free(w->radar[k]);
    }
    for (k = 0; k < TS_CLASSES; k++) free(w->blk_ok[k]);
    free(w->sect_head);
    free(w->sect_next);
    free(w->pf_g);
    free(w->pf_from);
    free(w->pf_seen);
    free(w->pf_heap);
    free(w->wdmg_first);
    free(w->wdmg_n);
    free(w->wdmg_type);
    free(w->wdmg_val);
}

/* ---- sight and radar: COARSE, a disk of 32-px blocks a unit, counted ----------------------------------------- */

static int blk_x(const CWORLD* w, int32_t x16)
{
    const int b = (x16 >> 16) / 32;
    return b < 0 ? 0 : b >= w->bw ? w->bw - 1 : b;
}
static int blk_z(const CWORLD* w, int32_t z16)
{
    const int b = (z16 >> 16) / 32;
    return b < 0 ? 0 : b >= w->bh ? w->bh - 1 : b;
}

static void disk(CWORLD* w, uint16_t* grid, int bx, int bz, int r, int add)
{
    int dz, dx;
    for (dz = -r; dz <= r; dz++) {
        const int z = bz + dz;
        int e;
        if (z < 0 || z >= w->bh) continue;
        e = (int)sqrt((double)(r * r - dz * dz));
        for (dx = -e; dx <= e; dx++) {
            const int x = bx + dx;
            if (x < 0 || x >= w->bw) continue;
            grid[z * w->bw + x] = (uint16_t)(grid[z * w->bw + x] + (add ? 1 : -1));
        }
    }
}

/* A unit's share of its seat's sight and radar: a finished live unit adds a disk of its sight (and of its
   radardistance) about its block, re-added when it changes block, taken away at its death. THE SIGHT'S RADIUS is
   the True line of sight's, the one the bar games and the calibration fights play (scenario `los` true, calib los
   1): SightDistance is an index into gamedata/los.tdf's ray tables, radius min(SightDistance / 32, numtables - 1)
   cells of 32 px, and stock numtables is 9, so no unit sees past 8 cells, 256 px (research/notes/line-of-sight.md:
   MEASURED as the LOS byte map's band, 128 / 256 / 288 px at numtables 5 / 9 / 10). An LLT (380) and a commander
   (290) see 256 px, a Flash (225) 224. COARSE: a disk of blocks, the terrain's occlusion of the rays left out. The
   radar's radius is radardistance / 32 + 1 blocks, a block whose any part is in range. */
#define CW_LOS_CELLS 8
static void sight_update(CWORLD* w, int s)
{
    CUNIT* u = &w->u[s];
    const TASIM_UNITDEF* d = u->live && u->built >= 1 ? def_of(w, u->type) : NULL;
    const int bx = blk_x(w, u->pos[0]), bz = blk_z(w, u->pos[2]);
    const int lr = d ? (d->sightdistance / 32 < CW_LOS_CELLS ? d->sightdistance / 32 : CW_LOS_CELLS) : 0,
              rr = d && d->radardistance ? d->radardistance / 32 + 1 : 0;
    if (u->lit_r && (u->lit_r != lr || u->lit_b[0] != bx || u->lit_b[1] != bz)) {
        disk(w, w->sight[u->owner], u->lit_b[0], u->lit_b[1], u->lit_r, 0);
        u->lit_r = 0;
    }
    if (u->rad_r && (u->rad_r != rr || u->rad_b[0] != bx || u->rad_b[1] != bz)) {
        disk(w, w->radar[u->owner], u->rad_b[0], u->rad_b[1], u->rad_r, 0);
        u->rad_r = 0;
    }
    if (lr && !u->lit_r) {
        disk(w, w->sight[u->owner], bx, bz, lr, 1);
        u->lit_r = (uint8_t)(lr > 255 ? 255 : lr);
        u->lit_b[0] = (int16_t)bx;
        u->lit_b[1] = (int16_t)bz;
    }
    if (rr && !u->rad_r) {
        disk(w, w->radar[u->owner], bx, bz, rr, 1);
        u->rad_r = (uint8_t)(rr > 255 ? 255 : rr);
        u->rad_b[0] = (int16_t)bx;
        u->rad_b[1] = (int16_t)bz;
    }
}

/* ---- the planner: COARSE, A* over the class's 32-px blocks ---------------------------------------------------- */

/* the heap holds (f << 20 | block) keys as two words, smallest first */
static void hpush(int32_t* h, int* n, int32_t f, int32_t b)
{
    int i = (*n)++;
    while (i > 0) {
        const int p = (i - 1) / 2;
        if (h[2 * p] < f || (h[2 * p] == f && h[2 * p + 1] <= b)) break;
        h[2 * i] = h[2 * p];
        h[2 * i + 1] = h[2 * p + 1];
        i = p;
    }
    h[2 * i] = f;
    h[2 * i + 1] = b;
}

static int32_t hpop(int32_t* h, int* n)
{
    const int32_t top = h[1];
    const int32_t f = h[2 * (*n - 1)], b = h[2 * (*n - 1) + 1];
    int i = 0;
    (*n)--;
    for (;;) {
        int c = 2 * i + 1;
        if (c >= *n) break;
        if (c + 1 < *n && (h[2 * (c + 1)] < h[2 * c] || (h[2 * (c + 1)] == h[2 * c] && h[2 * (c + 1) + 1] < h[2 * c + 1])))
            c++;
        if (f < h[2 * c] || (f == h[2 * c] && b <= h[2 * c + 1])) break;
        h[2 * i] = h[2 * c];
        h[2 * i + 1] = h[2 * c + 1];
        i = c;
    }
    h[2 * i] = f;
    h[2 * i + 1] = b;
    return top;
}

static int32_t octile(int ax, int az, int bx, int bz)
{
    const int dx = abs(ax - bx), dz = abs(az - bz);
    return 10 * (dx > dz ? dx : dz) + 4 * (dx < dz ? dx : dz);
}

/* 1 when every block the straight line from (ax, az) to (bx, bz), px, crosses is open to the class: the walk then
   needs no plan */
static int line_clear(const CWORLD* w, const uint8_t* ok, int32_t ax, int32_t az, int32_t bx, int32_t bz)
{
    const double dx = bx - ax, dz = bz - az, len = sqrt(dx * dx + dz * dz);
    const int n = (int)(len / 16.0) + 1;
    int k;
    for (k = 0; k <= n; k++) {
        const int x = (int)(ax + dx * k / n) / 32, z = (int)(az + dz * k / n) / 32;
        if (x < 0 || z < 0 || x >= w->bw || z >= w->bh || !ok[z * w->bw + x]) return 0;
    }
    return 1;
}

/* A path for unit u of class `cls` to px (gx, gz): A* over the blocks, a good block costing 10 a step and a bad one
   20 (diagonals 14 and 28), no corner cut past a blocked block, the distance left weighted twice (a path at most
   twice the shortest, for a search a fraction of the plain one's); the goal's block when it is reached, else the
   reached block nearest it. The waypoints are the blocks where the path turns, the first CW_WP of them. */
static void plan(CWORLD* w, CUNIT* u, int cls, int32_t gx, int32_t gz)
{
    static const int DX[8] = { 1, -1, 0, 0, 1, 1, -1, -1 }, DZ[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
    const uint8_t* ok = w->blk_ok[cls];
    const int bw = w->bw, bh = w->bh, cap = bw * bh * 8;
    const int sx = blk_x(w, u->pos[0]), sz = blk_z(w, u->pos[2]);
    const int tx = gx / 32 < 0 ? 0 : gx / 32 >= bw ? bw - 1 : gx / 32, tz = gz / 32 < 0 ? 0 : gz / 32 >= bh ? bh - 1 : gz / 32;
    const int sb = sz * bw + sx, tb = tz * bw + tx;
    int n = 0, best = sb, k, len;
    int32_t besth = octile(sx, sz, tx, tz);
    static int32_t* rev;
    static int rev_cap;
    u->plan_goal[0] = gx;
    u->plan_goal[1] = gz;
    u->plan_t = w->gametime;
    u->nwp = u->iwp = u->wp_more = u->plan_short = 0;
    if (line_clear(w, ok, u->pos[0] >> 16, u->pos[2] >> 16, gx, gz)) return;
    if (++w->pf_stamp == 0) {
        memset(w->pf_seen, 0, (size_t)bw * bh * sizeof *w->pf_seen);
        w->pf_stamp = 1;
    }
    w->plans++;
    w->pf_seen[sb] = w->pf_stamp;
    w->pf_g[sb] = 0;
    w->pf_from[sb] = -1;
    hpush(w->pf_heap, &n, besth, sb);
    while (n > 0) {
        const int b = hpop(w->pf_heap, &n), bx = b % bw, bz = b / bw;
        const int32_t g = w->pf_g[b];
        int32_t hb;
        w->plan_nodes++;
        if (b == tb) { best = tb; break; }
        hb = octile(bx, bz, tx, tz);
        if (hb < besth) { besth = hb; best = b; }
        for (k = 0; k < 8; k++) {
            const int x = bx + DX[k], z = bz + DZ[k], c = z * bw + x;
            int32_t ng;
            if (x < 0 || z < 0 || x >= bw || z >= bh || !ok[c]) continue;
            if (k >= 4 && (!ok[bz * bw + x] || !ok[z * bw + bx])) continue;
            ng = g + (k >= 4 ? 14 : 10) * (ok[c] == 2 ? 1 : 2);
            if (w->pf_seen[c] == w->pf_stamp && w->pf_g[c] <= ng) continue;
            w->pf_seen[c] = w->pf_stamp;
            w->pf_g[c] = ng;
            w->pf_from[c] = b;
            if (n < cap) hpush(w->pf_heap, &n, ng + 2 * octile(x, z, tx, tz), c);
        }
    }
    if (rev_cap < bw * bh) {
        free(rev);
        rev_cap = bw * bh;
        rev = (int32_t*)malloc((size_t)rev_cap * sizeof *rev);
    }
    u->plan_short = best != tb;
    for (len = 0, k = best; k >= 0 && len < rev_cap; k = w->pf_from[k]) rev[len++] = k;
    /* rev[len - 1] is the start; keep each block where the step's direction changes, and the end */
    u->nwp = 0;
    u->iwp = 0;
    u->wp_more = 0;
    for (k = len - 2; k >= 0; k--) {
        const int b = rev[k], a = rev[k + 1];
        const int turn = k == 0 || (b - a) != (rev[k - 1] - b);
        if (!turn) continue;
        if (u->nwp >= CW_WP) { u->wp_more = 1; break; }
        u->wp[u->nwp][0] = (int16_t)(b % bw);
        u->wp[u->nwp][1] = (int16_t)(b / bw);
        u->nwp++;
    }
    u->plan_goal[0] = gx;
    u->plan_goal[1] = gz;
    u->plan_t = w->gametime;
}

/* THE OCTILE LEG: a ground unit's leg to a point runs on the eight directions, the diagonal first while both axes
   have ground left (more than OCTILE_EPS px), then straight along the one left -- as the engine's grid paths do.
   MEASURED 2026-11-24 on Full Moon ac-0 (engine-rush-prod1, ARMCOM slot 1502, positions +0x6A a tick): on open
   ground from (3766,2169) to the extractor at (3528,1896) the commander walked at 45 degrees to (3526,1942), 330 px
   in 277 ticks, and from (3532,1928) to the solar at (3768,2088) at 45 degrees to (3702,2102), 258 px in 222 ticks;
   a straight walk to the same arrival stops after 287 and 166 px. */
#define OCTILE_EPS 2.0
static void steer_octile(CWORLD* w, CUNIT* u, const int32_t to[3])
{
    const double dx = (double)(to[0] - u->pos[0]) / 65536.0, dz = (double)(to[2] - u->pos[2]) / 65536.0;
    const double m = fabs(dx) < fabs(dz) ? fabs(dx) : fabs(dz);
    int32_t c[3];
    if (m <= OCTILE_EPS) { steer(w, u, to); return; }
    c[0] = u->pos[0] + (int32_t)lround((dx < 0 ? -m : m) * 65536.0);
    c[1] = to[1];
    c[2] = u->pos[2] + (int32_t)lround((dz < 0 ? -m : m) * 65536.0);
    steer(w, u, c);
}

/* THE WALK: an aircraft, or a unit with no class map, steers straight; any other follows its plan's waypoints, a
   block's centre at a time, then takes the octile leg to the point. The plan is made again for a new order, for the
   point moved more than 48 px from where it was planned to (a moving target, at most every 30 ticks), and at the
   end of a cut plan. */
static void walk_to(CWORLD* w, CUNIT* u, const int32_t to[3], uint32_t serial)
{
    const TASIM_UNITDEF* d = def_of(w, u->type);
    const int cls = d ? d->classidx : -1;
    if (d && !(d->flags241 & F241_CANFLY) && cls >= 0 && cls < TS_CLASSES && w->blk_ok[cls]) {
        const int32_t gx = to[0] >> 16, gz = to[2] >> 16;
        const int moved = abs(gx - u->plan_goal[0]) > 48 || abs(gz - u->plan_goal[1]) > 48;
        if (u->plan_serial != serial || (moved && w->gametime - u->plan_t >= 30) || (u->iwp >= u->nwp && u->wp_more)) {
            u->plan_serial = serial;
            plan(w, u, cls, gx, gz);
        }
        while (u->iwp < u->nwp) {
            const int32_t c[3] = { (u->wp[u->iwp][0] * 32 + 16) << 16, 0, (u->wp[u->iwp][1] * 32 + 16) << 16 };
            if (dist_px(u->pos, c) > 24.0 && dist_px(u->pos, to) > 32.0) {
                steer(w, u, c);
                return;
            }
            u->iwp++;
        }
        steer_octile(w, u, to);
        return;
    }
    steer(w, u, to);
}

/* ---- the fight: COARSE --------------------------------------------------------------------------------------- */

static const TASIM_WEAPONDEF* weapon_of(const CWORLD* w, const TASIM_UNITDEF* d, int k)
{
    const int32_t id = d->weaponid[k];
    return id == TS_NONE || id <= 0 || id >= TS_WEAPON_IDS ? NULL : w->L->ids[id];
}

static int armed(const CWORLD* w, const TASIM_UNITDEF* d)
{
    int k;
    for (k = 0; k < 3 && k < TS_UNIT_WEAPONS; k++)
        if (weapon_of(w, d, k)) return 1;
    return 0;
}

/* a mobile aircraft once finished is in the air: COARSE, it never lands */
static int flies(const CWORLD* w, const CUNIT* u)
{
    const TASIM_UNITDEF* d = def_of(w, u->type);
    return d && mover(d) && (d->flags241 & F241_CANFLY) && u->built >= 1;
}

static int wet(const CWORLD* w, const CUNIT* u)
{
    const int cx = u->pos[0] >> 20, cz = u->pos[2] >> 20;
    return cx >= 0 && cz >= 0 && cx < w->w && cz < w->h && w->map->height[cz * w->w + cx] < w->map->sea;
}

/* COARSE, UNDER THE SEA: a mobile unit in water whose waterline is SUB_WATERLINE px or more [INFERRED: the retail
   submarines' 20 and 25, every ship's 0] -- the engine's own test is the unit's altitude plus its def's +0x16E
   against the sea (worldq.h, WQ_AIM_UNDER) */
#define SUB_WATERLINE 15
static int under(const CWORLD* w, const CUNIT* t)
{
    const TASIM_UNITDEF* d = def_of(w, t->type);
    return d && mover(d) && d->waterline >= SUB_WATERLINE && wet(w, t);
}

/* the layers a weapon reaches: a toairweapon only what flies, any other only what does not; a waterweapon only
   what stands in water, and only a waterweapon what is under it */
static int reaches(const CWORLD* w, const TASIM_WEAPONDEF* wd, const CUNIT* t)
{
    if (flies(w, t)) return (wd->flags & TASIM_WF_TOAIR) != 0;
    if (wd->flags & TASIM_WF_TOAIR) return 0;
    if (under(w, t)) return (wd->flags & TASIM_WF_WATER) != 0;
    return !(wd->flags & TASIM_WF_WATER) || wet(w, t);
}

static int fires_at_will(const TASIM_WEAPONDEF* wd)
{
    return !(wd->flags & (TASIM_WF_COMMANDFIRE | TASIM_WF_STOCKPILE | TASIM_WF_INTERCEPTOR));
}

static int32_t reload_of(const CWORLD* w, const CUNIT* u, int k, const TASIM_WEAPONDEF* wd)
{
    const uint32_t srl = k < (int)TASIM_FIRE_SLOTS ? w->L->srl[(size_t)(u->type - 1) * TASIM_FIRE_SLOTS + k] : 0;
    const int32_t r = srl ? (int32_t)srl : wd->reloadtime;
    return r > 0 ? r : 1;
}

static double damage_to(const CWORLD* w, const TASIM_WEAPONDEF* wd, int type)
{
    const int wi = (int)(wd - w->L->w);
    int j;
    if (wi >= 0 && wi < w->L->nw)
        for (j = w->wdmg_first[wi]; j < w->wdmg_first[wi] + w->wdmg_n[wi]; j++)
            if (w->wdmg_type[j] == type) return w->wdmg_val[j];
    return wd->damage;
}

static void kill_unit(CWORLD* w, int s, int by);

/* a hit on unit s of `amount` by seat `by` (CW_SEATS for no seat): a paralyser's adds to its paralysis, any other
   takes its health; a unit with none left still shoots this tick and leaves the world at the tick's end (fight_tick,
   THE DEAD), so two units that kill each other in one tick both die, whichever seat's turn came first */
static void retaliate(CWORLD* w, int s, int by_slot);

static void hurt(CWORLD* w, int s, double amount, int para, int by)
{
    CUNIT* t = &w->u[s];
    if (!t->live || amount <= 0) return;
    if (by < CW_SEATS && by != t->owner && !w->first_contact) w->first_contact = w->gametime;
    if (w->hitter && by < CW_SEATS && by != t->owner) retaliate(w, s, w->hitter);
    if (para) {
        t->para += amount;
        return;
    }
    t->hp -= amount;
    if (t->hp <= 0 && !t->killer) t->killer = (uint16_t)(by + 1);
}

/* the area of a hit: every unit (of another seat than `by`, or every unit when `all`) whose centre is within
   aoe / 2 of the point, by the shared falloff (tasim_dmg.c, ts_area_falloff) over the centre's distance, the unit
   `skip` left out */
static void area(CWORLD* w, const TASIM_WEAPONDEF* wd, int32_t x, int32_t z, int by, int all, int skip)
{
    const int R = wd->areaofeffect >> 1;
    int sx, sz, x0, x1, z0, z1;
    if (R <= 0) return;
    x0 = ((x >> 16) - R) / CW_SECT; x1 = ((x >> 16) + R) / CW_SECT;
    z0 = ((z >> 16) - R) / CW_SECT; z1 = ((z >> 16) + R) / CW_SECT;
    for (sz = z0 < 0 ? 0 : z0; sz <= z1 && sz < w->sh; sz++)
        for (sx = x0 < 0 ? 0 : x0; sx <= x1 && sx < w->sw; sx++) {
            int s = w->sect_head[sz * w->sw + sx];
            while (s) {
                const int next = w->sect_next[s];
                CUNIT* t = &w->u[s];
                if (t->live && s != skip && (all || t->owner != by)) {
                    const double dx = (double)(t->pos[0] - x) / 65536.0, dz = (double)(t->pos[2] - z) / 65536.0;
                    const int dpx = (int)sqrt(dx * dx + dz * dz);
                    if (dpx < R)
                        hurt(w, s, damage_to(w, wd, t->type) * ts_area_falloff(dpx, R, wd->edgeeffectiveness),
                             (wd->flags & TASIM_WF_PARALYZER) != 0, by);
                }
                s = next;
            }
        }
}

static const TASIM_WEAPONDEF* weapon_named(const CWORLD* w, const char* section)
{
    int i;
    if (!section || !*section) return NULL;
    for (i = 0; i < w->L->nw; i++)
        if (!strcasecmp(w->L->w[i].section, section)) return &w->L->w[i];
    return NULL;
}

/* A UNIT LEAVES THE WORLD: its cells, its sight and radar, its seat's count. A commander's death applies its
   explodeas weapon around it, to every unit; under the setup's commander death its seat loses every unit. */
static void kill_unit(CWORLD* w, int s, int by)
{
    CUNIT* u = &w->u[s];
    const TASIM_UNITDEF* d = def_of(w, u->type);
    const int seat = u->owner;
    int x, z;
    if (!u->live) return;
    u->live = 0;
    if (!u->killer) u->killer = (uint16_t)(by + 1);
    w->seat[seat].alive--;
    w->seat[seat].lost++;
    w->seat[seat].lost_m += d ? d->buildcostmetal : 0;
    if (by >= 0 && by < CW_SEATS && by != seat) {
        w->seat[by].killed++;
        w->seat[by].killed_m += d ? d->buildcostmetal : 0;
    }
    if (d && !mover(d))
        for (z = u->oz; z < u->oz + foot(d->footz); z++)
            for (x = u->ox; x < u->ox + foot(d->footx); x++)
                if (x >= 0 && z >= 0 && x < w->w && z < w->h && w->occ[z * w->w + x] == s) w->occ[z * w->w + x] = 0;
    sight_update(w, s);
    if (w->ev) w->ev(w->ev_ctx, CW_EV_DEAD, w->gametime, seat, s, u->type, -(by + 1));
    if (d && (d->flags245 & F245_COMMANDER) && u->built >= 1) {
        const TASIM_WEAPONDEF* ex = weapon_named(w, d->explodeas);
        int k;
        if (ex) area(w, ex, u->pos[0], u->pos[2], seat, 1, s);
        if (w->commander_death) {
            w->seat[seat].commander_fell = w->gametime;
            for (k = 1 + seat * CW_EACH; k <= w->top[seat]; k++)
                if (w->u[k].live) kill_unit(w, k, by);
        }
    }
}

/* A SHOT: `burst` rounds at once, each landing at the aim point scattered by the weapon's accuracy and sprayangle
   (engine angle units, 65536 a turn) across the line of fire and half of it along, drawn from the seed: the target
   takes the weapon's damage for its type when the round lands within its half footprint, and the area of every
   round hurts the units about it. The energy a shot costs is taken from the seat's store; a store short of it
   holds the weapon. */
/* THE ROUND'S PATH (DISASSEMBLED 2026-11-23, scout-intercept: the projectile tick moves each round by its velocity
   and 0x49B090 tests the one map cell its head reaches): a round strikes the first unit standing in a cell it
   crosses that is not the shooter's seat's -- a structure by its footprint, a mobile unit or a frame by its own --
   whatever it was aimed at, and flies on past its aim point to its range, where it expires striking nothing. An
   open factory gives up its yard's `c` cells (yard byte 0x2D) while it makes a product, so its walls -- the `o`
   cells -- stand between the product's frame and every round but those from its open side. COARSE: the walk takes
   8-px steps from the shooter (the engine's are weaponvelocity / 30, under a cell for these weapons, so no wall is
   skipped either way); every unit counts as taller than a direct-fire round (the engine tests the model's top
   against the round's altitude, never below a Flash's round for the units it meets); a ballistic round, which
   flies over what stands between, and an anti-air one keep the landing test; the terrain stops nothing. Into
   (*ix, *iz) the struck cell's point; the slot struck, 0 none. BOUND: range / 8 steps, each one occupancy read and
   one sector's units */
#define PATH_STEP 8

static int unit_in_cell(const CWORLD* w, const CUNIT* t, int cx, int cz)
{
    const TASIM_UNITDEF* d = def_of(w, t->type);
    const int fx = d ? foot(d->footx) : 1, fz = d ? foot(d->footz) : 1;
    const int x0 = ((t->pos[0] >> 16) - fx * 8) >> 4, z0 = ((t->pos[2] >> 16) - fz * 8) >> 4;
    return cx >= x0 && cx < x0 + fx && cz >= z0 && cz < z0 + fz;
}

static int path_hit(const CWORLD* w, const CUNIT* u, int32_t hx, int32_t hz, int range, int32_t* ix, int32_t* iz)
{
    const double x0 = u->pos[0] / 65536.0, z0 = u->pos[2] / 65536.0;
    const double dx = hx / 65536.0 - x0, dz = hz / 65536.0 - z0, d = sqrt(dx * dx + dz * dz);
    int step, lcx = -1, lcz = -1;
    if (d <= 0.0) return 0;
    for (step = PATH_STEP; step <= range; step += PATH_STEP) {
        const double px = x0 + dx / d * step, pz = z0 + dz / d * step;
        const int cx = (int)px >> 4, cz = (int)pz >> 4;
        int s, sx, sz;
        if (px < 0 || pz < 0 || cx >= w->w || cz >= w->h) return 0;
        if (cx == lcx && cz == lcz) continue;
        lcx = cx;
        lcz = cz;
        if ((s = structure_at(w, cx, cz, 0)) && w->u[s].owner != u->owner) {
            const CUNIT* f = &w->u[s];
            const TASIM_UNITDEF* fd = def_of(w, f->type);
            const int open = f->making && fd && w->yard_n[f->type] &&
                             w->yard[(size_t)f->type * CW_FOOT2 + (size_t)((cz - f->oz) * foot(fd->footx) + (cx - f->ox))] == 0x2D;
            if (!open) {
                *ix = (int32_t)(px * 65536.0);
                *iz = (int32_t)(pz * 65536.0);
                return s;
            }
        }
        sx = (int)px / CW_SECT;
        sz = (int)pz / CW_SECT;
        if (sx >= w->sw) sx = w->sw - 1;
        if (sz >= w->sh) sz = w->sh - 1;
        for (s = w->sect_head[sz * w->sw + sx]; s; s = w->sect_next[s]) {
            const CUNIT* t = &w->u[s];
            if (!t->live || t->hp <= 0 || t->owner == u->owner || !mover(def_of(w, t->type)) || !unit_in_cell(w, t, cx, cz))
                continue;
            *ix = (int32_t)(px * 65536.0);
            *iz = (int32_t)(pz * 65536.0);
            return s;
        }
    }
    return 0;
}

static int shoot_rounds(CWORLD* w, CUNIT* u, const TASIM_WEAPONDEF* wd, int ts, int32_t ax, int32_t az);

/* a weapon's shot: its rounds, each hit naming the shooter to its victim's RETALIATION */
static int shoot(CWORLD* w, CUNIT* u, const TASIM_WEAPONDEF* wd, int ts, int32_t ax, int32_t az)
{
    const int fired = shoot_rounds(w, u, wd, ts, ax, az);
    w->hitter = 0;
    return fired;
}

static int shoot_rounds(CWORLD* w, CUNIT* u, const TASIM_WEAPONDEF* wd, int ts, int32_t ax, int32_t az)
{
    const int seat = u->owner;
    const double dx = (double)(ax - u->pos[0]) / 65536.0, dz = (double)(az - u->pos[2]) / 65536.0;
    const double d = sqrt(dx * dx + dz * dz), ux = d > 0 ? dx / d : 0, uz = d > 0 ? dz / d : 1;
    /* THE SHOOTER'S WEAR: the turret fire handler 0x49D580, the only reader of accuracy (0x49D6D7; engine/weapons.md),
       aims with a spread of accuracy - h + 0x800, h = (health << 11) / maxdamage, so a shooter at full health fires
       with its accuracy alone -- none for the many weapons without the key -- and one at half health with 0x400 more.
       COARSE: the veterancy divisor is left out (no veterancy here). */
    const TASIM_UNITDEF* sd = def_of(w, u->type);
    const double h = sd && sd->maxdamage > 0 ? floor(u->hp * 2048.0 / sd->maxdamage) : 2048.0;
    const double acc = (double)wd->accuracy + (h < 2048.0 ? 2048.0 - (h > 0 ? h : 0) : 0);
    const double spread = d * tan((acc + wd->sprayangle) * M_PI / 65536.0);
    int r, n = wd->burst > 1 ? wd->burst : 1;
    if (wd->energypershot > 0 && !w->free_shots) {
        if (w->seat[seat].e < wd->energypershot) return 0;
        w->seat[seat].e -= wd->energypershot;
    }
    w->hitter = (int)(u - w->u);
    /* A MOVING TARGET'S LAG: a round with a flight (no beam) is aimed where the target stands, which it has left by
       the time the round lands, by its speed times the flight, d / weaponvelocity ticks [INFERRED: no lead]; COARSE,
       a straight flight at the weapon's velocity */
    if (ts && w->u[ts].live && !(wd->flags & TASIM_WF_BEAM) && wd->weaponvelocity > 0 && w->u[ts].speed > 0) {
        const double flight = d / ((double)wd->weaponvelocity / 65536.0), a = (double)w->u[ts].heading * M_PI / 32768.0;
        ax -= (int32_t)(w->u[ts].speed * flight * sin(a) * 65536.0);
        az -= (int32_t)(w->u[ts].speed * flight * cos(a) * 65536.0);
    }
    for (r = 0; r < n; r++) {
        const double across = spread * (2 * rnd(w) - 1), along = 0.5 * spread * (2 * rnd(w) - 1);
        const int32_t hx = ax + (int32_t)((across * -uz + along * ux) * 65536.0);
        const int32_t hz = az + (int32_t)((across * ux + along * uz) * 65536.0);
        int direct = 0;
        w->seat[seat].shots++;
        if (!(wd->flags & (TASIM_WF_BALLISTIC | TASIM_WF_TOAIR))) {
            int32_t ix = hx, iz = hz;
            const int hit = path_hit(w, u, hx, hz, wd->range, &ix, &iz);
            if (hit) {
                const double was = w->u[hit].hp;
                if (hit == ts) w->seat[seat].hits++;
                hurt(w, hit, damage_to(w, wd, w->u[hit].type), (wd->flags & TASIM_WF_PARALYZER) != 0, seat);
                if (was > 0 && w->u[hit].hp <= 0 && w->trace_kills)
                    fprintf(stderr, "kill t=%u by=%s at=%d,%d victim=%s built=%.2f\n", w->gametime,
                            sd ? sd->unitname : "-", u->pos[0] >> 16, u->pos[2] >> 16,
                            def_of(w, w->u[hit].type) ? def_of(w, w->u[hit].type)->unitname : "-", w->u[hit].built);
                /* an area of effect of 16 or less hurts the struck unit alone (0x49A049, 0x49A062) */
                if (wd->areaofeffect > 16) area(w, wd, ix, iz, seat, 0, hit);
            }
            continue;
        }
        if (ts && w->u[ts].live) {
            const TASIM_UNITDEF* td = def_of(w, w->u[ts].type);
            const double rad = td ? 8.0 * foot(td->footx > td->footz ? td->footx : td->footz) : 8.0;
            const double ex = (double)(hx - w->u[ts].pos[0]) / 65536.0, ez = (double)(hz - w->u[ts].pos[2]) / 65536.0;
            if (ex * ex + ez * ez <= rad * rad) {
                direct = 1;
                w->seat[seat].hits++;
                const double was = w->u[ts].hp;
                hurt(w, ts, damage_to(w, wd, w->u[ts].type), (wd->flags & TASIM_WF_PARALYZER) != 0, seat);
                if (was > 0 && w->u[ts].hp <= 0 && w->trace_kills)
                    fprintf(stderr, "kill t=%u by=%s at=%d,%d victim=%s built=%.2f\n", w->gametime,
                            sd ? sd->unitname : "-", u->pos[0] >> 16, u->pos[2] >> 16,
                            def_of(w, w->u[ts].type) ? def_of(w, w->u[ts].type)->unitname : "-", w->u[ts].built);
            }
        }
        area(w, wd, hx, hz, seat, 0, direct ? ts : 0);
    }
    return 1;
}

/* THE TARGET SCAN (the weapon scan 0x4089A0, the target finder 0x40B7B0; DISASSEMBLED 2026-11-23, scout-frames):
   a weapon keeps a live target (0x408A9C..0x408B2F) and looks for another only on its unit's turn of the scan,
   every CW_SCAN ticks, among the units of THE SIGHT LIST rebuilt every CW_SCAN ticks -- a unit born since the last
   rebuild is no candidate yet --, each candidate drawn rand(dist^2) and the lowest taken. No candidate test reads
   the build fraction: a frame is a target like any unit. COARSE: the turn is GameTime + slot, the list's rebuild
   GameTime's multiple of CW_SCAN, every candidate drawn (the engine's at most 50) */
#define CW_SCAN 30

static int scan_turn(const CWORLD* w, int s) { return (w->gametime + (uint32_t)s) % CW_SCAN == 0; }

/* THE SIGHT LIST: the candidates of a seat's scan are the enemy units it sees -- periodic acquisition scans the
   player's list of the enemies in its line of sight, rebuilt every 30 ticks, with no range test of its own
   (0x40AA40 builds it, 0x40AD80 scans it; research/notes/line-of-sight.md, *Periodic target acquisition IS
   LOS-gated*: MEASURED, four Skeeters parked at 420 and 700 px in a ship's 810 range and outside its 256-px sight
   drew no target). So a tower out-ranging its eyes -- an LLT's 300 against its 256 px of sight -- reaches past them
   only on what another unit of its seat lights. Rebuilt with the scan's list, at GameTime's multiples of CW_SCAN:
   bit k of a live unit's `seen` when its block is lit for seat k. COARSE: the radar fallback (a player with an
   active unit of def flag 0x400) is left out */
static void sight_list(CWORLD* w)
{
    int k, s, j;
    for (k = 0; k < CW_SEATS; k++)
        for (s = 1 + k * CW_EACH; s <= w->top[k]; s++) {
            CUNIT* u = &w->u[s];
            const int b = blk_z(w, u->pos[2]) * w->bw + blk_x(w, u->pos[0]);
            u->seen = 0;
            if (!u->live) continue;
            for (j = 0; j < CW_SEATS; j++)
                if (w->sight[j][b]) u->seen |= (uint16_t)(1u << j);
        }
}

/* RETALIATION (0x406F80, research/notes/line-of-sight.md, *Retaliation -- no gate at all*): a unit hurt points every
   weapon slot that can engage the attacker at it, seen or not, with no visibility test; the weapon then keeps it
   while it stays a valid target in range (THE TARGET SCAN). COARSE: the stance and category filters are the
   weapon's `reaches` alone, and the target is taken on the weapon's next look */
static void retaliate(CWORLD* w, int s, int by_slot)
{
    CUNIT* t = &w->u[s];
    const TASIM_UNITDEF* d = def_of(w, t->type);
    const CUNIT* a = live(w, by_slot);
    int i;
    if (!d || !a || t->built < 1) return;
    for (i = 0; i < 3 && i < TS_UNIT_WEAPONS; i++) {
        const TASIM_WEAPONDEF* wd = weapon_of(w, d, i);
        if (wd && reaches(w, wd, a)) t->retal[i] = (uint16_t)by_slot;
    }
}

/* a target weapon wd keeps: live, an enemy, reached and within its range */
static int keeps(const CWORLD* w, const CUNIT* u, const TASIM_WEAPONDEF* wd, int ts)
{
    const CUNIT* t = ts ? live(w, ts) : NULL;
    return t && t->hp > 0 && t->owner != u->owner && reaches(w, wd, t) && dist_px(u->pos, t->pos) <= wd->range;
}

/* THE TARGET SCAN's pick of weapon wd: of the enemy units it reaches within its range on the scan's list, the lowest
   draw of rnd x dist^2; 0 none */
static int nearest(CWORLD* w, const CUNIT* u, const TASIM_WEAPONDEF* wd)
{
    const int range = wd->range < 1500 ? wd->range : 1500;
    const int ux = u->pos[0] >> 16, uz = u->pos[2] >> 16;
    const uint32_t listed = w->gametime - w->gametime % CW_SCAN;
    int sx, sz, best = 0;
    double bd = -1.0, r2 = (double)range * range;
    for (sz = (uz - range) / CW_SECT < 0 ? 0 : (uz - range) / CW_SECT; sz <= (uz + range) / CW_SECT && sz < w->sh; sz++)
        for (sx = (ux - range) / CW_SECT < 0 ? 0 : (ux - range) / CW_SECT; sx <= (ux + range) / CW_SECT && sx < w->sw; sx++) {
            int s = w->sect_head[sz * w->sw + sx];
            for (; s; s = w->sect_next[s]) {
                const CUNIT* t = &w->u[s];
                double dx, dz, dd;
                if (!t->live || t->hp <= 0 || t->owner == u->owner || t->birth > listed || !(t->seen >> u->owner & 1) ||
                    !reaches(w, wd, t))
                    continue;
                dx = (double)(t->pos[0] - u->pos[0]) / 65536.0;
                dz = (double)(t->pos[2] - u->pos[2]) / 65536.0;
                dd = dx * dx + dz * dz;
                if (dd > r2) continue;
                dd *= rnd(w);
                if (bd < 0.0 || dd < bd || (dd == bd && s < best)) {
                    bd = dd;
                    best = s;
                }
            }
        }
    return best;
}

/* the longest range among the unit's weapons that reach t (the D-gun's alone for ATTACKSPECIAL); 0 none */
static int reach_of(const CWORLD* w, const CUNIT* u, const CUNIT* t, int special)
{
    const TASIM_UNITDEF* d = def_of(w, u->type);
    int k, r = 0;
    for (k = 0; d && k < 3 && k < TS_UNIT_WEAPONS; k++) {
        const TASIM_WEAPONDEF* wd = weapon_of(w, d, k);
        if (!wd || (special ? !(wd->flags & TASIM_WF_COMMANDFIRE) : !fires_at_will(wd))) continue;
        if (t && !reaches(w, wd, t)) continue;
        if (wd->range > r) r = wd->range;
    }
    return r;
}

/* AN ATTACK ORDER: on a unit, walk until it is within nine tenths of the longest range that reaches it, then stand
   (the fight tick shoots); on the ground, the same about the point. It ends when the target is gone, or when no
   weapon of the unit reaches it. */
static void work_attack(CWORLD* w, CUNIT* u, const TASIM_UNITDEF* d)
{
    CORDER* o = &u->ord[0];
    const int special = o->action == CA_ATTACKSPECIAL;
    const CUNIT* t = o->target != WQ_NONE ? live(w, o->target) : NULL;
    const int32_t* at = t ? t->pos : o->pos;
    int r;
    (void)d;
    if (o->target != WQ_NONE && !t) { pop(u); u->speed = 0; return; }
    if (!(r = reach_of(w, u, t, special))) { pop(u); u->speed = 0; return; }
    o->started = 1;
    if (dist_px(u->pos, at) > 0.9 * r) walk_to(w, u, at, o->serial);
    else u->speed = 0;
}

/* THE FIGHT TICK: the sectors' buckets, then every finished armed unit's weapons in slot order: a weapon whose
   reload has run shoots the head order's target when it reaches it (a unit, or the ground's point), else the target
   it keeps, else on its unit's scan turn THE TARGET SCAN's pick -- a unit fires at will whatever its order -- and
   waits its reload, or its next scan turn when it found nothing. The D-gun fires only on its order. */
static void fight_tick(CWORLD* w)
{
    int k, s, i;
    if (w->gametime % CW_SCAN == 0) sight_list(w);
    memset(w->sect_head, 0, (size_t)w->sw * w->sh * sizeof *w->sect_head);
    for (k = CW_SEATS - 1; k >= 0; k--)
        for (s = w->top[k]; s >= 1 + k * CW_EACH; s--) {
            const CUNIT* u = &w->u[s];
            int sx, sz, c;
            if (!u->live) continue;
            sx = (u->pos[0] >> 16) / CW_SECT;
            sz = (u->pos[2] >> 16) / CW_SECT;
            sx = sx < 0 ? 0 : sx >= w->sw ? w->sw - 1 : sx;
            sz = sz < 0 ? 0 : sz >= w->sh ? w->sh - 1 : sz;
            c = sz * w->sw + sx;
            w->sect_next[s] = w->sect_head[c];
            w->sect_head[c] = (uint16_t)s;
        }
    for (k = 0; k < CW_SEATS; k++)
        for (s = 1 + k * CW_EACH; s <= w->top[k]; s++) {
            CUNIT* u = &w->u[s];
            const TASIM_UNITDEF* d;
            if (!u->live || u->built < 1 || (u->para > 0 && u->para > u->hp) || !(d = def_of(w, u->type))) continue;
            for (i = 0; i < 3 && i < TS_UNIT_WEAPONS; i++) {
                const TASIM_WEAPONDEF* wd = weapon_of(w, d, i);
                const CORDER* o = u->nord ? &u->ord[0] : NULL;
                int ts = 0;
                int32_t ax, az;
                if (!wd || u->reload[i] > w->gametime || !u->live) continue;
                if (wd->flags & TASIM_WF_COMMANDFIRE) {
                    const CUNIT* t;
                    if (!o || o->action != CA_ATTACKSPECIAL || !(t = live(w, o->target)) ||
                        dist_px(u->pos, t->pos) > wd->range)
                        continue;
                    if (shoot(w, u, wd, o->target, t->pos[0], t->pos[2])) u->reload[i] = w->gametime + reload_of(w, u, i, wd);
                    continue;
                }
                if (!fires_at_will(wd)) continue;
                if (o && o->action == CA_ATTACK) {
                    const CUNIT* t = o->target != WQ_NONE ? live(w, o->target) : NULL;
                    if (t && t->hp > 0 && t->owner != u->owner && reaches(w, wd, t) && dist_px(u->pos, t->pos) <= wd->range)
                        ts = o->target;
                    else if (o->target == WQ_NONE && dist_px(u->pos, o->pos) <= wd->range && !(wd->flags & TASIM_WF_TOAIR)) {
                        if (shoot(w, u, wd, 0, o->pos[0], o->pos[2])) u->reload[i] = w->gametime + reload_of(w, u, i, wd);
                        continue;
                    }
                }
                if (!ts && u->retal[i] && keeps(w, u, wd, u->retal[i])) ts = u->retal[i];
                u->retal[i] = 0;
                if (!ts && keeps(w, u, wd, u->aimed[i])) ts = u->aimed[i];
                if (!ts && !scan_turn(w, s)) {
                    u->reload[i] = w->gametime + (CW_SCAN - (w->gametime + (uint32_t)s) % CW_SCAN);
                    continue;
                }
                if (!ts) ts = nearest(w, u, wd);
                if (!ts) {
                    u->reload[i] = w->gametime + CW_SCAN;
                    continue;
                }
                /* THE AIM: a weapon that turns to a new target first waits a draw of up to its reload, at most a
                   second -- COARSE, the aim script's turn, whose length the engine's turret and heading decide */
                if (u->aimed[i] != ts) {
                    const int32_t r = reload_of(w, u, i, wd);
                    const uint32_t wait = (uint32_t)(rnd(w) * (r < 30 ? r : 30));
                    u->aimed[i] = (uint16_t)ts;
                    if (wait) {
                        u->reload[i] = w->gametime + wait;
                        continue;
                    }
                }
                ax = w->u[ts].pos[0];
                az = w->u[ts].pos[2];
                if (shoot(w, u, wd, ts, ax, az)) u->reload[i] = w->gametime + reload_of(w, u, i, wd);
                else u->reload[i] = w->gametime + 4;
            }
        }
    /* THE DEAD leave the world, a commander's explosion's dead with them */
    for (i = 1; i;) {
        i = 0;
        for (k = 0; k < CW_SEATS; k++)
            for (s = 1 + k * CW_EACH; s <= w->top[k]; s++)
                if (w->u[s].live && w->u[s].hp <= 0) {
                    kill_unit(w, s, w->u[s].killer ? w->u[s].killer - 1 : CW_SEATS);
                    i = 1;
                }
    }
}

int cw_order_attack(CWORLD* w, int slot, int target)
{
    CUNIT* u = live(w, slot);
    if (!u || !live(w, target)) return 0;
    u->nord = 1;
    memset(&u->ord[0], 0, sizeof u->ord[0]);
    u->ord[0].action = CA_ATTACK;
    u->ord[0].target = (uint16_t)target;
    memcpy(u->ord[0].pos, w->u[target].pos, sizeof u->ord[0].pos);
    u->ord[0].serial = ++w->serial;
    return 1;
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
    } else if (W_(q)->yard_n[type] && strchr(d->yardmap, 'G')) {     /* the DLL's rule: a G cell, whatever the keys */
        out->kind = WQ_KIND_GEO;
        out->strength = isfinite(d->energymake) && d->energymake > 0 ? d->energymake : 0;
    }
    out->yard = W_(q)->yard_n[type];
    if (d->flags241 & F241_BUILDER) out->flags |= WQ_DF_BUILDER;
    if ((d->flags241 & F241_BUILDER) && (d->flags245 & F245_ASSIST) && d->workertime) out->flags |= WQ_DF_ASSIST;
    if (d->flags241 & F241_CANFLY) out->flags |= WQ_DF_VTOL;
    if (d->flags245 & F245_RECLAIM) out->flags |= WQ_DF_RECLAIMER;
    if (d->bmcode == 1) out->flags |= WQ_DF_MOVER;
    if (d->flags245 & F245_ONOFF) out->flags |= WQ_DF_ONOFF;
    if (d->flags241 & F241_UPRIGHT) out->flags |= WQ_DF_UPRIGHT;
    if (!(d->flags241 & F241_ACTIVATE)) out->flags |= WQ_DF_BUILT_OFF;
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
    out->building = d->bmcode == 0;
    out->minwater = d->minwaterdepth;
    out->radar = (int16_t)(d->radardistance > 0x7FFF ? 0x7FFF : d->radardistance);
    out->sonar = (int16_t)(d->sonardistance > 0x7FFF ? 0x7FFF : d->sonardistance);
    out->cloak = (d->flags241 & F241_INIT_CLOAKED) && fin(d->cloakcost) > 0 ? fin(d->cloakcost) : 0;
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
    /* +0x110: bit 29 a building, bit 31 a weapon (the resolver's "has a weapon"), bits 0-1 2 in the air */
    out->state = (mover(d) ? 0 : STATE_BUILDING) | (armed(W_(q), d) ? 0x80000000u : 0) | (flies(W_(q), u) ? 2u : 0);
    out->hp_max = d->maxdamage;
    out->hp = (int32_t)(u->hp > 0 ? ceil(u->hp) : 0);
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
    if (target_slot != (int)WQ_NONE && !live(W_(q), target_slot)) return -1;
    switch (mode) {
    case WQ_CAN_MOVE: return mover(d) ? CA_MOVE : -1;
    case WQ_CAN_ATTACK: {   /* the resolver's mode 3 as worldq.h's WQ_AIM_* comment orders its tests, coarsely */
        const TASIM_WEAPONDEF* w1 = weapon_of(W_(q), d, 0);
        if (!mover(d) || !(d->flags245 & TASIM_F245_CANATTACK) || !armed(W_(q), d)) return -1;
        if (target_slot != (int)WQ_NONE && w1 && (w1->flags & TASIM_WF_TOAIR) && !flies(W_(q), &W_(q)->u[target_slot]))
            return -1;
        return CA_ATTACK;
    }
    case WQ_CAN_DGUN:
        return (d->flags245 & TASIM_F245_CANDGUN) && target_slot != (int)WQ_NONE ? CA_ATTACKSPECIAL : -1;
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
    case WQ_CAN_RECLAIM: {  /* a reclaimable feature at the point, or a standing unit of the seat's own; an
                               enemy's reclaim is OFF */
        const int a = target_slot == (int)WQ_NONE && pos ? feature_anchor(W_(q), pos) : -1;
        if (target_slot != (int)WQ_NONE) {
            const CUNIT* t = live(W_(q), target_slot);
            const TASIM_UNITDEF* td = t ? def_of(W_(q), t->type) : NULL;
            return (d->flags245 & F245_RECLAIM) && t != u && td && !mover(td) && t->owner == u->owner
                       ? (d->flags241 & F241_CANFLY ? CA_VTOL_RECLAIM : CA_RECLAIM) : -1;
        }
        return (d->flags245 & F245_RECLAIM) && a >= 0 && (W_(q)->map->fd[W_(q)->map->fdef[a]].flags & 0x80u)
                   ? (d->flags241 & F241_CANFLY ? CA_VTOL_RECLAIM : CA_RECLAIM) : -1;
    }
    default: return -1;     /* OFF: a unit's reclaim and capture */
    }
}

static int q_action(const WORLDQ* q, int act)
{
    static const int8_t map[WQ_ACTS] = { CA_MOBILEBUILD, CA_VTOL_MOBILEBUILD, CA_RECLAIM, CA_VTOL_RECLAIM,
                                         CA_RESURRECT, CA_BUILDINGBUILD, CA_PARK, CA_ACTIVATE, CA_DEACTIVATE,
                                         -1, -1 };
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
        if ((c->action == CA_GUARD || c->action == CA_REPAIR || c->action == CA_ATTACKSPECIAL) && c->target == WQ_NONE)
            return 0;
        if (c->action == CA_RECLAIM || c->action == CA_VTOL_RECLAIM) {
            const int a = c->target == WQ_NONE ? feature_anchor(w, c->pos) : -1;
            if (c->target != WQ_NONE) {
                const CUNIT* t = live(w, c->target);
                const TASIM_UNITDEF* td = t ? def_of(w, t->type) : NULL;
                return (d->flags245 & F245_RECLAIM) && t != u && td && !mover(td) && t->owner == u->owner;
            }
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
    const CWORLD* w = W_(q);
    if (bx < 0 || bz < 0 || bx >= w->bw || bz >= w->bh || q->seat < 0 || q->seat >= CW_SEATS) return 0;
    return w->sight[q->seat][bz * w->bw + bx] != 0;
}

/* own, else in the seat's sight (a block its units' sight disks hold), else a radar contact when `contact` */
static int q_observe(const WORLDQ* q, int slot, int contact, WQ_OBS* out)
{
    CWORLD* w = W_(q);
    const CUNIT* u = live(w, slot);
    const TASIM_UNITDEF* d;
    int bx, bz;
    memset(out, 0, sizeof *out);
    if (!u || !(d = def_of(w, u->type))) return 0;
    bx = blk_x(w, u->pos[0]);
    bz = blk_z(w, u->pos[2]);
    if (u->owner == q->seat) out->seen = WQ_SEEN_OWN;
    else if (q_block_lit(q, bx, bz)) out->seen = WQ_SEEN_LOS;
    else if (contact) out->seen = WQ_SEEN_CONTACT;
    else return 0;
    if (out->seen <= WQ_SEEN_LOS) {
        out->owner = u->owner;
        out->type = u->type;
        out->aim = (uint8_t)((flies(w, u) ? WQ_AIM_AIRBORNE : 0u) | ((d->flags241 & F241_CANFLY) ? WQ_AIM_FLIES : 0u));
    } else {
        out->owner = 0xFF;
        out->type = (uint16_t)WQ_NONE;
    }
    out->bx = (uint16_t)bx;
    out->bz = (uint16_t)bz;
    out->layer = flies(w, u) ? WQ_LAYER_AIR : WQ_LAYER_SURFACE;
    out->birth_known = 1;
    out->birth = u->birth;
    return out->seen;
}

/* THE RADAR PASS, COARSE and whole in one call: every other seat's live unit on a block the seat's radar disks hold
   is a radar contact, its record its incarnation and block; the seat's own units get their incarnation. No sonar,
   no jamming, no allies. */
static int q_radar_step(const WORLDQ* q, WQ_RADAR* st, uint8_t* bits, int nbytes, const WQ_HITS* hits,
                        int32_t* budget)
{
    const CWORLD* w = W_(q);
    int s, k;
    if (nbytes < (int)WQ_RADAR_BYTES(CW_SLOTS) || !hits || hits->n < CW_SLOTS) return 0;
    memset(bits, 0, (size_t)nbytes);
    for (k = 0; k < CW_SEATS; k++)
        for (s = 1 + k * CW_EACH; s <= w->top[k]; s++) {
            const CUNIT* u = &w->u[s];
            WQ_RADAR_HIT* h;
            if (!u->live) continue;
            h = wq_hit(hits, (unsigned)s);
            if (k == q->seat) {
                if (h->birth != u->birth || !h->known) {
                    h->birth = u->birth;
                    h->known = 1;
                    if (hits->stamp) h->at = w->gametime;
                }
                continue;
            }
            {
                const int bx = blk_x(w, u->pos[0]), bz = blk_z(w, u->pos[2]);
                if (!w->radar[q->seat][bz * w->bw + bx]) continue;
                wq_radar_set(bits, (unsigned)s, WQ_RB_RADAR);
                if (h->birth != u->birth || !h->known || h->bx != bx || h->bz != bz) {
                    h->birth = u->birth;
                    h->known = 1;
                    h->bx = (uint16_t)bx;
                    h->bz = (uint16_t)bz;
                }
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
