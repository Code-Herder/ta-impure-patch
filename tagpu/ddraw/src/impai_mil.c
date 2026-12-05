/* impai_mil.c -- ImpAI's military manager (impai_mil.h): squads per layer, five tasks and a scout, engagement by
   the fight predictor, the commander kept out of fights it would lose, and the picture of the enemy the
   factories buy against. Engine-free, no statics: everything it knows comes through the WORLDQ and its
   arguments, everything it keeps is the caller's (IMPAI_MIL, the job table). */
#include <float.h>
#include <string.h>
#include "impai_mil.h"
#include "impai_brain.h"
#include "tagpu_simreg.h"

/* The military's decision. OWNER as tagpu_impai.c's impai_mil: it decides only for a live ImpAI seat, so a
   puppet's orders and its IMPAI_MIL come from the recording. */
SIM_FEATURE(impai_mil_decide, SIM_PUPPET_OWNER, "impai-fight stock-impai-fight impai-eco impai-observe stock-impai-observe impai-naval stock-impai-naval impai-raid impai-persona");

#define REACH_PAD    384        /* a squad engages a contact within its longest range plus this              */
#define BASE_PAD     512        /* a contact this far past base_r from the anchor, or from an own structure,
                                   threatens the base                                                       */
#define NEAR_DEF_PX  512        /* enemy defences this near a contact or a target join its side             */
#define TARGET_PX    1024       /* a wave's target: the enemy structure of most value this near the estimate */
#define ARRIVE_PX    256        /* a point is reached within this (scout_step, raid, attack_arrived)        */
#define PROGRESS_PX  ARRIVE_PX  /* an ATTACK's goal progresses when a member comes this much nearer (THE GOAL'S
                                   PROGRESS)                                                                  */
#define LEAD_IN      2.5f       /* THE LEAD begins at this ratio of the seat's value to the enemy's it knows  */
#define LEAD_OUT     2.0f       /* and ends below this one (lead)                                            */
#define VALUE_HELD   1.0e9f     /* a type's value is data: one past this, or not above 0, counts nothing      */
#define RALLY_PX     512        /* a retreating member has arrived this near its point (arrived)            */
#define CMD_ARMY_PX  512        /* the army this near the commander fights beside it                        */
#define SPREAD_PX    64         /* members travel to a 5 x 5 grid of points this far apart                  */
#define HEAD_NEAR_PX 128        /* a member already moving within this of its point gets no new order       */
#define SAFE_TICKS   300        /* the commander is the military's this long after a move to safety         */
#define RAID_MAX     6
#define SCOUT_LEGS   3
#define TARGETS      32         /* the seen enemies of a contact a fighting squad chooses among             */
#define FOCUS_TYPES  8          /* the target types the quickest kill is weighed over                       */
#define ETYPES       64         /* distinct enemy types the picture weighs                                  */
#define SIDE_IN      64         /* entries gathered for one side before impai_fight_side merges them        */
#define STARTS       16
_Static_assert(STARTS + 1 == IMPAI_AREAS, "THE AREAS: every start and the estimate have an eyed[] stamp");
_Static_assert(IMPAI_SWEEP <= 256, "IMPAI_MIL.eyed_cell holds a sweep cell");
_Static_assert(IMPAI_K_SSCOUT - IMPAI_K_SRAIDER + 1 == 5, "THE WATER HELD sums the five sea classes");
#define SUB_BLOCKS   32         /* a move's point is moved at most this many 32-px blocks (1024 px)          */
#define SUB_CACHE    32         /* the substitutes one decision computes                                     */
#define HOME_BLOCKS  192        /* THE HOME POINT lies at most this many 32-px blocks from the rally (6 144 px)  */
#define HOME_SPIRALS 4          /* the home points one decision searches for                                 */
#define NEAR_KEYS    8          /* the (class, label) pairs one reach test of a squad computes               */
#define RANGE_MAX    1024       /* a range read from the threat table is data: held to this for a reach test */
#define STAND_COMS   2          /* the commanders one squad's stand-off weighs, the nearest its centroid     */
typedef struct MUNIT {          /* an army unit of the census                                              */
    uint16_t slot, type;
    uint8_t  sq, layer, klass, fresh;   /* its squad, IMPAI_SQUADS for none yet; TASIM_LAYER; IMPAI_K_*; 1 when
                                           it joined a squad this decision                                  */
    uint8_t  armed, attack;     /* its +0x110 bit 31, which the resolver reads as "has a weapon" (0x43F161..
                                   0x43F171); its type's IMPAI_TA_*                                          */
    int32_t  x, z, hp;
    uint32_t hp_max;
    float    value;
    int32_t  range, speed;
    uint8_t  stand;             /* 1 when THE STAND-OFF ordered it this decision: fight and travel pass it    */
} MUNIT;

typedef struct MENEMY {         /* an enemy row of the seat's column                                       */
    uint16_t slot, type;        /* type WQ_NONE: a radar contact never identified                           */
    int32_t  x, z;              /* its block's centre, px                                                   */
    float    value;
    uint8_t  now, mobile, armed, contact;   /* seen now: 1 own sight or shared, 2 the radar pass alone, 0 not;
                                               its contact + 1                                              */
    uint8_t  owner, threat;     /* its row's owner, 0xFF never identified; 1 when it threatens the base
                                   (base_threats)                                                          */
    uint8_t  under;             /* 1 under the sea as far as the seat knows: held by its sonar alone, or of a type
                                   the fight content holds submerged (IMPAI_FT_SUBMERGED); THE DRY HUNT        */
    uint8_t  raid;              /* 1 when it raids an outlying structure (base_threats, THE OUTLYING DEFENCE) */
    int16_t  cnext, next;       /* the next enemy of its 256-px cell; of its contact                        */
} MENEMY;

typedef struct MCONTACT {
    int64_t  sx, sz;
    int32_t  x, z;
    int32_t  tx, tz;            /* a threat's: its threatening member nearest the anchor, px (base_threats)  */
    uint32_t near_anchor;       /* its nearest member's distance from the anchor; a threat's, that of (tx, tz) */
    float    value;
    uint16_t n;
    int16_t  first;
    uint8_t  threat;            /* it threatens the base                                                    */
    uint8_t  raid;              /* it raids an outlying structure (THE OUTLYING DEFENCE)                    */
    int32_t  rx, rz;            /* a raid's: its raiding member nearest the anchor, px                      */
    uint32_t raid_anchor;       /* that member's distance from the anchor                                   */
} MCONTACT;

typedef struct MSQ {            /* a squad's figures in this decision                                       */
    int64_t  sx, sz;
    int32_t  x, z, range, speed;
    uint16_t n;
    float    value;
    int      contact;           /* the contact it fights, -1 none                                           */
    uint8_t  held;              /* 1 for a DEFEND THE RETREAT HOME held this decision: it travels home       */
    uint8_t  trade;             /* 1 for a RAID under THE RAID'S TRADE: its fight's focus is the economy's    */
} MSQ;

typedef struct ETYPE { uint16_t type, n; float value; } ETYPE;
typedef struct OWNS { int32_t x, z; } OWNS;
typedef struct MYARD { int32_t x0, z0, x1, z1; } MYARD;    /* a factory's footprint, px, half-open           */
#define YARDS_MAX 64            /* the factories travel's yard rule lists (on_yard); past them a spread point is
                                   tested against the first YARDS_MAX alone                                    */
typedef struct MSPARE { int32_t x, z, r; } MSPARE;     /* a friendly unit the D-gun spares: its point and clearance, px */
#define DGUN_SPARE_MAX 256      /* the friendly units the D-gun's guard holds; more near the commander: no shot  */
/* a move's substitute point (point_for): for a member of class `cls` on component `label`, the block nearest
   (bx, bz) of that component, (sx, sz), when `found` */
typedef struct MSUB { uint16_t label; uint8_t cls, found; int16_t bx, bz, sx, sz; } MSUB;
typedef struct SIDEIN { IMPAI_FENTRY e[SIDE_IN]; unsigned n; } SIDEIN;   /* one side's entries for the predictor */
typedef struct MTOWER {         /* an armed own structure of the census (THE HOME, home_side)               */
    int32_t  x, z;
    uint16_t type, hp_frac;
    float    value;
} MTOWER;

#define ACTS_NONE 0x7FFFFFFF  /* no budget: more actions than any decision spends (IMPAI_SQUADS + 3 at most)    */
#define COM_ACTS_KEPT  1      /* actions the squads' orders leave in the bucket for the next decision's
                                 commander: its flight, its leash or its D-gun                                */

typedef struct MDEC {
    const IMPAI_MIL_IN* in;
    IMPAI_MIL_OUT*      out;
    const WORLDQ*       q;
    IMPAI_MIL*          st;
    const IMPAI_PLAN*  plan;
    uint32_t            now;
    int32_t             ax, az, rx, rz;     /* the anchor and the rally point, px                           */
    int                 gw, gh;             /* the 256-px grid                                              */
    int32_t             mw, mh;             /* the map, px, at least 1: the sweep cells' extent             */
    MUNIT               army[IMPAI_ARMY_MAX];
    int                 narmy;
    MSQ                 sq[IMPAI_SQUADS];
    int                 com;                /* the commander's census entry: slot, else 0                   */
    uint16_t            com_type;
    int32_t             com_x, com_z;
    int32_t             com_hp;             /* its health and its maximum (THE STAND, commander)          */
    uint32_t            com_hp_max;
    OWNS                own[IMPAI_STRUCT_MAX];
    int                 nown, own_mex;
    uint16_t            mex_type;           /* the seat's first finished extractor's type, 0 none (THE RAID'S ESTIMATE) */
    MTOWER              tower[IMPAI_STRUCT_MAX];    /* the finished own structures with a weapon the fight content
                                                       holds                                                  */
    int                 ntower;
    MYARD               yard[YARDS_MAX];    /* the seat's finished factories' footprints (travel's yard rule) */
    int                 nyard;
    unsigned            tech;
    uint16_t            finished;
    MENEMY              en[IMPAI_ENEMY_MAX];
    int                 nen;
    MCONTACT            ct[IMPAI_CONTACTS];
    int                 nct;
    ETYPE               et[ETYPES];
    int                 net;
    uint16_t            sub;                /* the type a never-identified radar contact counts as          */
    int                 est_struct;         /* the estimate rests on enemy structures                      */
    WQ_START            starts[STARTS];
    int                 nstarts, own_start; /* the start nearest the anchor is the seat's own              */
    int                 predictions, roots;
    int                 acts;               /* THE BUDGET's actions left: the bucket's, ACTS_NONE without one */
    float               v[TASIM_LAYERS];    /* each layer's median army unit's value, 0 with none           */
    IMPAI_FWORK         fw;                 /* the fight predictor's work, one prediction at a time        */
    int                 act_move;
    MSUB                sub_pt[SUB_CACHE];  /* the decision's substitute points (point_for)                 */
    int                 nsub_pt;
    MSUB                home_pt[HOME_SPIRALS];  /* the decision's home points (home_point)                  */
    int                 nhome_pt;
    int                 act_park;           /* the world's action byte of a factory's Park, -1 none (halt)  */
    MSPARE              spare[DGUN_SPARE_MAX];  /* the D-gun's guard (spare_list)                          */
    int                 nspare;
    uint8_t             shoot[IMPAI_ENEMY_MAX]; /* the D-gun's candidates, by enemy index                  */
    /* scratch beside the struct */
    int16_t*            cellhead;
    uint8_t*            label;
    uint8_t*            ownnear;
    int16_t*            ownidx;             /* each 256-px cell's own structure within BASE_PAD, its index + 1, 0
                                               none (THE PRESSURE)                                          */
    int16_t*            cells;
    IMPAI_MAPS          maps;
    int                 maps_built;         /* 0 not yet, 1 built, -1 none to build (mil_maps)              */
    int                 base_threat;        /* a base threat stands this decision (base_threats): THE HOME HOLDS
                                               reads it                                                      */
    /* THE HOME (home_side): its side without the commander, its value, each threat's gap to it, the layers with a
       RETREAT member outside the anchor box (bit L), whether the commander counts in it; the recall's verdict */
    SIDEIN              home;
    float               home_v;
    int32_t             home_gap[IMPAI_CONTACTS];
    unsigned            coming;
    int                 com_home, home_lost;
    /* THE PRESSURE (base_threats, pressure): the pressing value, its member nearest the anchor, that member's
       base verdict */
    float               press_p, press_out;   /* press_out: the pressing members not at the base             */
    const MENEMY*       press_m;
    int                 press_base;
    uint8_t             was_dry;            /* IMPAI_MIL.dry before this decision's dry_hunt: THE FINISH'S END */
    uint8_t             was_lead;           /* IMPAI_MIL.lead before this decision's lead: THE FINISH'S END    */
    float               own_v;              /* the seat's finished units' value (census, THE LEAD)            */
    float               own_sv;             /* of it, its structures' (THE BASE'S FLOOR)                      */
    float               raid_held;          /* THE LEAD's raid memory as this decision read it (lead): THE
                                               LEAD'S HOME FLOOR                                               */
    int                 graves_on;          /* THE RAID'S GRAVES close places this decision (graves_hold)     */
    /* THE RAID'S WAY (way_field): the decision's one field, from cell way_src for type way_type, -1 none */
    uint32_t*           way_cost;
    int16_t*            way_from;
    int16_t*            way_heap;
    int16_t*            way_pos;
    int                 way_src;
    unsigned            way_type;
} MDEC;

#define ALIGN16(n)  (((n) + 15u) & ~(size_t)15u)
#define GRID_CELLS  ((size_t)IMPAI_GRID_MAX * IMPAI_GRID_MAX)
#define GRID_BYTES  (2 * ALIGN16(GRID_CELLS * sizeof(int16_t)) + 2 * ALIGN16(GRID_CELLS) + \
                     ALIGN16(IMPAI_ENEMY_MAX * sizeof(int16_t)))
#define WAY_BYTES   (ALIGN16(GRID_CELLS * sizeof(uint32_t)) + 3 * ALIGN16(GRID_CELLS * sizeof(int16_t)))
#define MAPS_BYTES  (IMPAI_THREATS * ALIGN16(GRID_CELLS * sizeof(uint32_t)) + ALIGN16(GRID_CELLS * sizeof(int32_t)) + \
                     ALIGN16(GRID_CELLS * sizeof(uint16_t)) + \
                     ALIGN16((IMPAI_GRID_MAX + 1) * (size_t)IMPAI_GRID_MAX * sizeof(int32_t)))
_Static_assert(ALIGN16(sizeof(MDEC)) + GRID_BYTES + WAY_BYTES + MAPS_BYTES <= IMPAI_MIL_SCRATCH_MAX,
               "a military decision's scratch fits IMPAI_MIL_SCRATCH_MAX");

size_t impai_mil_scratch_bytes(void) { return ALIGN16(sizeof(MDEC)) + GRID_BYTES + WAY_BYTES + MAPS_BYTES; }

int impai_mil_due(unsigned gametime, unsigned seat, unsigned look)
{
    return look && gametime % look == (7u * seat + 8u) % 15u;
}

char impai_mil_letter(unsigned task)
{
    static const char L[IMPAI_SQ_TASKS] = { 'f', 'F', 'D', 'R', 'A', 'B', 'S' };
    return task < IMPAI_SQ_TASKS ? L[task] : '?';
}

static MDEC* carve(const IMPAI_MIL_IN* in)
{
    unsigned char* p = (unsigned char*)in->scratch;
    MDEC* d = (MDEC*)p;
    int k;
    memset(d, 0, sizeof *d);
    p += ALIGN16(sizeof *d);
    d->cellhead = (int16_t*)p; p += ALIGN16(GRID_CELLS * sizeof(int16_t));
    d->label = p; p += ALIGN16(GRID_CELLS);
    d->ownnear = p; p += ALIGN16(GRID_CELLS);
    d->ownidx = (int16_t*)p; p += ALIGN16(GRID_CELLS * sizeof(int16_t));
    d->cells = (int16_t*)p; p += ALIGN16(IMPAI_ENEMY_MAX * sizeof(int16_t));
    d->way_cost = (uint32_t*)p; p += ALIGN16(GRID_CELLS * sizeof(uint32_t));
    d->way_from = (int16_t*)p; p += ALIGN16(GRID_CELLS * sizeof(int16_t));
    d->way_heap = (int16_t*)p; p += ALIGN16(GRID_CELLS * sizeof(int16_t));
    d->way_pos = (int16_t*)p; p += ALIGN16(GRID_CELLS * sizeof(int16_t));
    d->way_src = -1;
    for (k = 0; k < IMPAI_THREATS; k++) {
        d->maps.threat[k] = (uint32_t*)p;
        p += ALIGN16(GRID_CELLS * sizeof(uint32_t));
    }
    d->maps.influence = (int32_t*)p; p += ALIGN16(GRID_CELLS * sizeof(int32_t));
    d->maps.presence = (uint16_t*)p; p += ALIGN16(GRID_CELLS * sizeof(uint16_t));
    d->maps.diff = (int32_t*)p;
    return d;
}

/* ---- small rules ---- */

static uint32_t dist(int32_t ax, int32_t az, int32_t bx, int32_t bz)
{
    const int64_t dx = (int64_t)ax - bx, dz = (int64_t)az - bz;
    return impai_isqrt((uint64_t)(dx * dx + dz * dz));
}

/* type t's value as data: one not above 0 or past VALUE_HELD counts nothing (THE LEAD's sums) */
static float value_of(const IMPAI_TINFO* t)
{
    return t->value > 0.0f && t->value <= VALUE_HELD ? t->value : 0.0f;
}

/* 1 when layer L gave up a goal within ARRIVE_PX of (x, z) less than IMPAI_UNREACHED_T ago (THE UNREACHED GOALS:
   one ring for every layer, each entry its layer's) */
static int unreached(const MDEC* d, unsigned L, int32_t x, int32_t z)
{
    int k;
    for (k = 0; k < IMPAI_UNREACHED; k++) {
        const IMPAI_GOALFAIL* f = &d->st->unreached[k];
        if (f->t && f->layer == L && f->t <= d->now && d->now - f->t <= IMPAI_UNREACHED_T &&
            dist(f->bx * 32 + 16, f->bz * 32 + 16, x, z) <= ARRIVE_PX)
            return 1;
    }
    return 0;
}

/* THE AIR SCOUT IS SCOUT ONLY (the owner's decision, 2026-11-17; research/notes/impai/decisions.md, *One air
   scout a seat*): an army unit of class IMPAI_K_ASCOUT belongs to no squad but its own trip's (THE AIR SCOUT'S
   TRIP), and no army sum counts it -- no wave, defence, retreat, home, pressure or commander's side, and no
   layer's median. It stays in the census so its trip travels as any squad does */
static int scout_only(const MUNIT* u) { return u->klass == IMPAI_K_ASCOUT; }

static uint8_t layer_of_class(unsigned k)
{
    if ((IMPAI_K_AIRMASK >> k) & 1u) return TASIM_LAYER_AIR;
    if (k >= IMPAI_K_SRAIDER && k <= IMPAI_K_SSCOUT) return TASIM_LAYER_SEA;
    return TASIM_LAYER_LAND;
}

static int fc_type(const MDEC* d, unsigned t) { return d->in->fc && t < d->in->fc->nt; }

static void job_clear(IMPAI_JOB* j)
{
    memset(j, 0, sizeof *j);
    j->type = j->build = j->target = (uint16_t)WQ_NONE;
}

/* army unit u joins squad s */
static void join(MDEC* d, MUNIT* u, int s)
{
    IMPAI_JOB* j = &d->in->job[u->slot];
    if (j->kind != IMPAI_JOB_SQUAD) {
        job_clear(j);
        j->kind = IMPAI_JOB_SQUAD;
        j->type = u->type;
        j->since = 0;
    }
    j->squad = (uint8_t)s;
    u->sq = (uint8_t)s;
    u->fresh = 1;
}

/* the squad of `task` on `layer`, else a free one made so, else -1 */
static int squad_of(MDEC* d, unsigned task, unsigned layer)
{
    int k;
    for (k = 0; k < IMPAI_SQUADS; k++)
        if (d->st->sq[k].task == task && d->st->sq[k].layer == layer) return k;
    for (k = 0; k < IMPAI_SQUADS; k++)
        if (d->st->sq[k].task == IMPAI_SQ_FREE) {
            IMPAI_SQUAD* s = &d->st->sq[k];
            memset(s, 0, sizeof *s);
            s->task = (uint8_t)task;
            s->layer = (uint8_t)layer;
            s->target = (uint16_t)WQ_NONE;
            s->since = d->now;
            return k;
        }
    return -1;
}

/* squad s freed: no task, no figures; its members are left with none (IMPAI_SQUADS), so squads() puts each in
   its layer's FORM squad */
static void free_squad(MDEC* d, int s)
{
    int k;
    for (k = 0; k < d->narmy; k++) if (d->army[k].sq == s) d->army[k].sq = IMPAI_SQUADS;
    memset(&d->st->sq[s], 0, sizeof d->st->sq[s]);
    d->st->sq[s].target = (uint16_t)WQ_NONE;
    memset(&d->sq[s], 0, sizeof d->sq[s]);
    d->sq[s].contact = -1;
}

/* the member of squad s that is an air scout (scout_only), the squad of THE AIR SCOUT'S TRIP; -1 none. BOUND: the
   army once */
static int ascout_member(const MDEC* d, int s)
{
    int k;
    for (k = 0; k < d->narmy; k++)
        if (d->army[k].sq == s && scout_only(&d->army[k])) return k;
    return -1;
}

/* 1 when an army unit of the census is in squad s */
static int squad_manned(const MDEC* d, int s)
{
    int k;
    for (k = 0; k < d->narmy; k++)
        if (d->army[k].sq == s) return 1;
    return 0;
}

/* THE AIR SCOUT'S TRIP ended: squad s freed and each member's job cleared, so the census finds the air scout in no
   squad and squads() leaves it there (THE AIR SCOUT IS SCOUT ONLY) */
static void ascout_release(MDEC* d, int s)
{
    int k;
    for (k = 0; k < d->narmy; k++)
        if (d->army[k].sq == s) job_clear(&d->in->job[d->army[k].slot]);
    free_squad(d, s);
}

/* squad `from`'s members and this decision's figures into squad `to`, and `from` freed. Before squads() has
   summed the figures both are zero, so it is a change of membership alone. */
static void merge(MDEC* d, int from, int to)
{
    MSQ* a = &d->sq[from];
    MSQ* b = &d->sq[to];
    int k;
    for (k = 0; k < d->narmy; k++)
        if (d->army[k].sq == from) join(d, &d->army[k], to);
    b->n = (uint16_t)(b->n + a->n);
    b->value += a->value;
    b->sx += a->sx;
    b->sz += a->sz;
    if (a->range > b->range) b->range = a->range;
    if (a->speed > 0 && (!b->speed || a->speed < b->speed)) b->speed = a->speed;
    if (b->n) {
        b->x = (int32_t)(b->sx / b->n);
        b->z = (int32_t)(b->sz / b->n);
        d->st->sq[to].n = (uint8_t)(b->n < 255 ? b->n : 255);
        d->st->sq[to].value = b->value;
    }
    if (d->st->sq[from].task == IMPAI_SQ_ATTACK) d->st->sq[to].counted |= d->st->sq[from].counted;
    memset(&d->st->sq[from], 0, sizeof d->st->sq[from]);
    d->st->sq[from].target = (uint16_t)WQ_NONE;
    memset(a, 0, sizeof *a);
    a->contact = -1;
}

/* THE SQUAD TABLE CANNOT FILL. INVARIANT: at most one FORM, one DEFEND and one RETREAT squad a layer, at most
   IMPAI_ATTACKS_MAX ATTACK squads, IMPAI_RAIDS_MAX RAID squads and one SCOUT squad:
   3 TASIM_LAYERS + IMPAI_ATTACKS_MAX + IMPAI_RAIDS_MAX + 1 = 9 + 4 + 2 + 1 = 16 <= IMPAI_SQUADS. A layer with no
   FORM squad holds at most two squads of its own tasks, so at most 15 are taken and one is free: squad_of(FORM,
   layer) always succeeds, and no army unit is left without a squad (IMPAI_MIL_OUT.left_squad stays 0).
   EVERY TASK CHANGE GOES THROUGH become, which keeps the bound: FORM, DEFEND and RETREAT -- when the layer has a
   squad of the task already, s's members join it and s is freed, else s takes the task; ATTACK -- s takes it while
   fewer than IMPAI_ATTACKS_MAX others go, else its members reinforce its layer's ATTACK squad whose point is nearest
   the goal, and with none of its layer two ATTACK squads of another layer merge to make room (attack_room); RAID
   and SCOUT -- s takes them, raid holding them to IMPAI_RAIDS_MAX and scouting sending none while one is out.
   normalise makes the counts a fact at every decision's start too. (x, z) is the task's point, and a RETREAT's
   the point it retreats from, the squad's centroid: a squad joining the layer's RETREAT from farther from the
   rally point moves that point and restarts its lifetime (THE TASK'S LIFETIME). Returns the squad that holds the
   task, -1 for none. */
_Static_assert(3 * TASIM_LAYERS + IMPAI_ATTACKS_MAX + IMPAI_RAIDS_MAX + 1 <= IMPAI_SQUADS,
               "the per-task bounds fit the squad table");

/* ROOM FOR A LAYER'S FIRST WAVE. INVARIANT: with IMPAI_ATTACKS_MAX ATTACK squads out and none of squad s's layer,
   they stand on the other TASIM_LAYERS - 1 layers, fewer than IMPAI_ATTACKS_MAX, so by the pigeonhole one layer
   holds two or more: of every such pair the two whose points are nearest each other merge, the higher index into
   the lower, ties to the lowest pair. So four land waves cannot keep a sea or air wave from ever going, and the
   ATTACK count, hence the table's arithmetic, is unchanged. Returns 0 with a squad freed, -1 with no pair (a table
   past the bound, which normalise has already sent to FORM). COST: 16 x 16 point distances. */
_Static_assert(IMPAI_ATTACKS_MAX > TASIM_LAYERS - 1, "a full ATTACK count with one layer empty shares a layer");
static int attack_room(MDEC* d, int s)
{
    int a, b, ba = -1, bb = -1;
    uint32_t best = 0;
    for (a = 0; a < IMPAI_SQUADS; a++) {
        const IMPAI_SQUAD* p = &d->st->sq[a];
        if (a == s || p->task != IMPAI_SQ_ATTACK) continue;
        for (b = a + 1; b < IMPAI_SQUADS; b++) {
            const IMPAI_SQUAD* r = &d->st->sq[b];
            uint32_t y;
            if (b == s || r->task != IMPAI_SQ_ATTACK || r->layer != p->layer) continue;
            y = dist(p->tx * 32 + 16, p->tz * 32 + 16, r->tx * 32 + 16, r->tz * 32 + 16);
            if (ba < 0 || y < best) { ba = a; bb = b; best = y; }
        }
    }
    if (ba < 0) return -1;
    merge(d, bb, ba);
    return 0;
}

/* THE ATTENTION: an operation is a squad holding RAID or ATTACK -- FORM is always held, a SCOUT is one scout and a
   RETREAT an operation coming home, and DEFEND is exempt (the owner's decision of 2026-11-14,
   research/notes/impai/decisions.md): a seat answers a threat to its base whatever it has out. A seat whose
   persona holds att_mil operations at once starts no other while it holds that many. ops counts them over the
   squad table; at most IMPAI_SQUADS.
   THE FINISH IS EXEMPT TOO: in THE DRY HUNT a squad of a layer but land neither needs room nor takes any
   (finish_exempt), so the land army keeps its operations sweeping for an enemy it has not seen on land while the
   finish's waves go; when the dry hunt ends, THE FINISH'S END returns them to FORM while the seat holds more than
   its att_mil, so they hold no room a land wave needs. WHY: Easy's att_mil of 2 was held by two land sweeps for 20 000 ticks of a dry hunt on
   bar-eota-troutfarm-cc-2 while a FORM squad of submarines predicted to win stayed home; with a sweep ended for it
   instead, the stock AI rebuilt a land base of nine extractors and two labs unseen and the game reached its cap,
   where with both sweeps kept it ended at 65 176 (MEASURED 2026-11-15).
   IN THE LEAD NOTHING COUNTS: while the seat is far ahead (lead) every squad's operation is outside the attention,
   so the army converges on what the enemy has left whatever the persona holds; when the lead ends, THE FINISH'S
   END gives the room back. WHY: on bar-eota-redtriangle-ac-2 Easy's two operations were held from GameTime 25 000
   to the cap by two sea ATTACKs sweeping for an enemy they could not reach, while a land FORM squad of 255 units
   worth 49 000 stood at home beside the estimate, on the enemy's last base of 38 units with its commander (bb11df10,
   MEASURED 2026-11-15, the recording's s_mil and its units at 80 900). BOUND: at most TASIM_LAYERS FORM squads
   become exempt operations a decision. */
static int is_op(unsigned task)
{
    return task == IMPAI_SQ_RAID || task == IMPAI_SQ_ATTACK;
}

/* 1 when squad s's operation is outside the attention: any squad in THE LEAD, a layer but land in THE DRY HUNT */
static int finish_exempt(const MDEC* d, int s)
{
    return d->st->lead || (d->st->dry && d->st->sq[s].layer != TASIM_LAYER_LAND);
}

static int ops(const MDEC* d)
{
    int k, n = 0;
    for (k = 0; k < IMPAI_SQUADS; k++) n += is_op(d->st->sq[k].task) && !finish_exempt(d, k);
    return n;
}

/* 1 when the persona has no room for another operation */
static int op_full(const MDEC* d)
{
    const unsigned att = d->in->persona->att_mil;
    return att && ops(d) >= (int)att;
}

/* the squad other than s of `task` on s's layer that s joins on becoming it (become): the lowest index; -1 none */
static int task_squad(const MDEC* d, int s, unsigned task)
{
    int k;
    for (k = 0; k < IMPAI_SQUADS; k++)
        if (k != s && d->st->sq[k].task == task && d->st->sq[k].layer == d->st->sq[s].layer) return k;
    return -1;
}

static int become(MDEC* d, int s, unsigned task, int32_t x, int32_t z, uint16_t target)
{
    IMPAI_SQUAD* q = &d->st->sq[s];
    int k, to = -1, others = 0;
    uint32_t best = 0;
    if (task == IMPAI_SQ_FORM || task == IMPAI_SQ_DEFEND || task == IMPAI_SQ_RETREAT) {
        to = task_squad(d, s, task);
    } else if (task == IMPAI_SQ_ATTACK) {
        for (k = 0; k < IMPAI_SQUADS; k++) {
            const IMPAI_SQUAD* a = &d->st->sq[k];
            uint32_t y;
            if (k == s || a->task != IMPAI_SQ_ATTACK) continue;
            others++;
            if (a->layer != q->layer) continue;
            y = dist(a->tx * 32 + 16, a->tz * 32 + 16, x, z);
            if (to < 0 || y < best) { to = k; best = y; }
        }
        if (others < IMPAI_ATTACKS_MAX) to = -1;
    }
    /* THE ATTENTION, before attack_room's merge so that a refusal changes nothing: s would START an operation
       (not merge into a squad that holds one, nor move one it holds) with no room for it */
    if (to < 0 && is_op(task) && !is_op(q->task) && !finish_exempt(d, s) && op_full(d)) return -1;
    if (task == IMPAI_SQ_ATTACK && to < 0 && others >= IMPAI_ATTACKS_MAX && attack_room(d, s) < 0) return -1;
    if (to >= 0) {
        IMPAI_SQUAD* r = &d->st->sq[to];
        if (task == IMPAI_SQ_RETREAT && dist(x, z, d->rx, d->rz) > dist(r->tx * 32 + 16, r->tz * 32 + 16, d->rx, d->rz)) {
            r->tx = (int16_t)(x >> 5);
            r->tz = (int16_t)(z >> 5);
            r->since = d->now;
        }
        merge(d, s, to);
        return to;
    }
    q->task = (uint8_t)task;
    q->tx = (int16_t)(x >> 5);
    q->tz = (int16_t)(z >> 5);
    q->target = target;
    q->seen = 0;
    q->flags = 0;
    q->counted = 0;
    q->since = d->now;
    q->closest = IMPAI_CLOSEST_NONE;
    return s;
}

static void back_to_form(MDEC* d, int s) { become(d, s, IMPAI_SQ_FORM, d->rx, d->rz, (uint16_t)WQ_NONE); }

/* THE NORMALISATION, at each decision's start, after the census and before the squads' figures: a squad whose
   task or layer is past its enum -- a recorded byte -- is freed; duplicates of a per-layer task (FORM, DEFEND,
   RETREAT) merge into the lowest-indexed; ATTACK squads past the IMPAI_ATTACKS_MAX-th, RAID past the
   IMPAI_RAIDS_MAX-th and SCOUT past the first go back to FORM (become). A SCOUT squad no unit of the census is in
   (its scout died, the air scout's above all) is not counted, so it sends no living scout back. It makes become's
   bound a fact of every decision, whatever a recorded or restored table holds and whatever a later edit adds,
   rather than an induction over every transition. COST: 16 x 16 compares, and the army once a SCOUT squad. */
static void normalise(MDEC* d)
{
    int k, j, attacks = 0, raids = 0, scouts = 0, ascouts = 0;
    for (k = 0; k < IMPAI_SQUADS; k++) {
        const IMPAI_SQUAD* q = &d->st->sq[k];
        if (q->task == IMPAI_SQ_FREE) continue;
        if (q->task >= IMPAI_SQ_TASKS || q->layer >= TASIM_LAYERS) {
            free_squad(d, k);
            continue;
        }
        if (q->task != IMPAI_SQ_FORM && q->task != IMPAI_SQ_DEFEND && q->task != IMPAI_SQ_RETREAT) continue;
        for (j = 0; j < k && !(d->st->sq[j].task == q->task && d->st->sq[j].layer == q->layer); j++) {}
        if (j < k) merge(d, k, j);
    }
    for (k = 0; k < IMPAI_SQUADS; k++) {
        const unsigned t = d->st->sq[k].task;
        if (t == IMPAI_SQ_SCOUT && ascout_member(d, k) >= 0) {
            if (++ascouts > 1) ascout_release(d, k);
        } else if (t == IMPAI_SQ_SCOUT && !squad_manned(d, k)) {
            continue;
        } else if ((t == IMPAI_SQ_ATTACK && ++attacks > IMPAI_ATTACKS_MAX) ||
                   (t == IMPAI_SQ_RAID && ++raids > IMPAI_RAIDS_MAX) || (t == IMPAI_SQ_SCOUT && ++scouts > 1)) {
            back_to_form(d, k);
        }
    }
}

/* ---- 1. the army's census ---- */

/* the sweep cell (IMPAI_MIL.swept) holding (x, z) px, each axis held to 0..IMPAI_SWEEP_SIDE - 1 */
static int sweep_cell(const MDEC* d, int32_t x, int32_t z)
{
    int64_t cx = (int64_t)x * IMPAI_SWEEP_SIDE / d->mw, cz = (int64_t)z * IMPAI_SWEEP_SIDE / d->mh;
    if (cx < 0) cx = 0;
    if (cz < 0) cz = 0;
    if (cx >= IMPAI_SWEEP_SIDE) cx = IMPAI_SWEEP_SIDE - 1;
    if (cz >= IMPAI_SWEEP_SIDE) cz = IMPAI_SWEEP_SIDE - 1;
    return (int)(cz * IMPAI_SWEEP_SIDE + cx);
}

/* the sweep's stamp for an army unit standing in a cell now: GameTime / 64, 0 kept for never, held at 65 535 */
static uint16_t sweep_stamp(const MDEC* d)
{
    return (uint16_t)(d->now >> 6 == 0 ? 1u : d->now >> 6 > 0xFFFFu ? 0xFFFFu : d->now >> 6);
}

/* the centre of sweep cell c, px */
static void sweep_centre(const MDEC* d, int c, int32_t* x, int32_t* z)
{
    *x = (int32_t)(((int64_t)(c % IMPAI_SWEEP_SIDE) * 2 + 1) * d->mw / (2 * IMPAI_SWEEP_SIDE));
    *z = (int32_t)(((int64_t)(c / IMPAI_SWEEP_SIDE) * 2 + 1) * d->mh / (2 * IMPAI_SWEEP_SIDE));
}

#define SCOUT_EDGE 0x80         /* IMPAI_SQUAD.flags of a land or sea scout on THE BASE'S EDGE                */

static int edge_leg(const IMPAI_SQUAD* q)
{
    return q->task == IMPAI_SQ_SCOUT && q->layer != TASIM_LAYER_AIR && q->flags == SCOUT_EDGE;
}

/* the leg of edge scout squad q ends: its goal's cell is looked at as far as the seat can look (THE BASE'S EDGE) */
static void edge_stamp(MDEC* d, const IMPAI_SQUAD* q)
{
    d->st->swept[sweep_cell(d, q->tx * 32 + 16, q->tz * 32 + 16)] = sweep_stamp(d);
}

/* a type's maxvelocity: from an army unit of the type already listed, else its def */
static int32_t type_speed(MDEC* d, unsigned type)
{
    WQ_DEF def;
    int k;
    for (k = 0; k < d->narmy; k++) if (d->army[k].type == type) return d->army[k].speed;
    return d->q->ops->def(d->q, (int)type, &def) ? def.speed : 0;
}

/* 1 when an own structure of `type` is a tower of THE HOME (home_side): some dps in the threat table, as an
   enemy's `armed` (picture), and a type the fight content holds, so the predictor can weigh it */
static int tower_type(const MDEC* d, unsigned type)
{
    const IMPAI_VIEW* v = d->in->view;
    const IMPAI_THREAT* th = v && v->threat && type < (unsigned)v->ntypes ? &v->threat[type] : NULL;
    return th && (th->dps_ground || th->dps_air || th->dps_water) && fc_type(d, type);
}

static uint16_t hp_frac_of(int32_t hp, uint32_t hp_max);

static void census(MDEC* d)
{
    const IMPAI_MIL_IN* in = d->in;
    int first, last, slot, k;
    if (!d->q->ops->seat_units(d->q, &first, &last)) return;
    if (first < 1) first = 1;
    if (last >= (int)in->njob) last = (int)in->njob - 1;
    for (slot = first; slot <= last; slot++) {
        IMPAI_JOB* j = &in->job[slot];
        const IMPAI_TINFO* t;
        WQ_UNIT u;
        MUNIT* m;
        int32_t speed;
        if (!d->q->ops->unit(d->q, slot, &u) || !u.type || u.type >= in->nti) continue;
        t = &in->ti[u.type];
        d->finished += u.finished;
        if (!u.finished) continue;
        d->own_v += value_of(t);
        if (!(t->flags & IMPAI_TF_MOBILE)) {
            d->own_sv += value_of(t);
            if (d->nown < IMPAI_STRUCT_MAX) {
                d->own[d->nown].x = u.pos[0] >> 16;
                d->own[d->nown].z = u.pos[2] >> 16;
                d->nown++;
            }
            if (d->ntower < IMPAI_STRUCT_MAX && tower_type(d, u.type)) {
                MTOWER* w = &d->tower[d->ntower++];
                w->x = u.pos[0] >> 16;
                w->z = u.pos[2] >> 16;
                w->type = u.type;
                w->hp_frac = hp_frac_of(u.hp, u.hp_max);
                w->value = t->value;
            }
            if (t->cat == IMPAI_C_MEX && !d->own_mex++) d->mex_type = u.type;
            if (t->cat == IMPAI_C_FACTORY && t->tech > d->tech) d->tech = t->tech;
            if (t->cat == IMPAI_C_FACTORY && d->nyard < YARDS_MAX) {
                /* the footprint from the type's cells, held to 0..64 a side as data: fx x 8 px each way */
                const int32_t hx = (t->fx < 0 ? 0 : t->fx > 64 ? 64 : t->fx) * 8;
                const int32_t hz = (t->fz < 0 ? 0 : t->fz > 64 ? 64 : t->fz) * 8;
                MYARD* y = &d->yard[d->nyard++];
                y->x0 = (u.pos[0] >> 16) - hx;
                y->x1 = (u.pos[0] >> 16) + hx;
                y->z0 = (u.pos[2] >> 16) - hz;
                y->z1 = (u.pos[2] >> 16) + hz;
            }
            continue;
        }
        if (t->cat == IMPAI_C_COMMANDER && !d->com) {
            d->com = slot;
            d->com_type = u.type;
            d->com_x = u.pos[0] >> 16;
            d->com_z = u.pos[2] >> 16;
            d->com_hp = u.hp;
            d->com_hp_max = u.hp_max;
        }
        if (t->klass >= IMPAI_KS) continue;
        /* A recycled slot: a job of another type is voided, and a squad index past the table is a bound on
           a recorded byte, voided too */
        if (j->type != WQ_NONE && j->type != u.type) job_clear(j);
        if (j->kind == IMPAI_JOB_SQUAD && j->squad >= IMPAI_SQUADS) job_clear(j);
        if (d->narmy >= IMPAI_ARMY_MAX) {
            d->out->left_army++;
            continue;
        }
        speed = type_speed(d, u.type);
        m = &d->army[d->narmy++];
        memset(m, 0, sizeof *m);
        m->slot = (uint16_t)slot;
        m->type = u.type;
        m->klass = t->klass;
        m->layer = layer_of_class(t->klass);
        m->armed = (uint8_t)(u.state >> 31);
        m->attack = t->attack;
        m->x = u.pos[0] >> 16;
        m->z = u.pos[2] >> 16;
        m->hp = u.hp;
        m->hp_max = u.hp_max;
        m->value = t->value;
        m->range = in->view && in->view->threat && u.type < (unsigned)in->view->ntypes
                       ? in->view->threat[u.type].range : 0;
        m->speed = speed;
        /* THE OWNERSHIP INVARIANT, an ordering by the job field: only the military writes an army unit's job,
           and the economy voids one only for another type in the slot, so each listed army unit is a squad's
           (SQUAD) or none yet, which squads() joins to its layer's FORM squad */
        m->sq = j->kind == IMPAI_JOB_SQUAD && d->st->sq[j->squad].task != IMPAI_SQ_FREE ? j->squad : IMPAI_SQUADS;
        /* THE AIR SCOUT IS SCOUT ONLY: one in any squad but a SCOUT squad (a recording made before the rule) is let
           go, so it never joins a FORM squad's sums */
        if (scout_only(m) && m->sq < IMPAI_SQUADS && d->st->sq[m->sq].task != IMPAI_SQ_SCOUT) {
            job_clear(j);
            m->sq = IMPAI_SQUADS;
        }
        /* THE SWEEP: the army unit stands in its cell now; at most IMPAI_ARMY_MAX writes */
        d->st->swept[sweep_cell(d, m->x, m->z)] = sweep_stamp(d);
    }
    /* each layer's median army unit's value, v[L]: by insertion over the layer's at most IMPAI_ARMY_MAX values */
    {
        float vals[IMPAI_ARMY_MAX];
        unsigned L;
        int i, n;
        for (L = 0; L < TASIM_LAYERS; L++) {
            for (k = n = 0; k < d->narmy; k++) {
                const float x = d->army[k].value;
                if (d->army[k].layer != L || scout_only(&d->army[k])) continue;
                for (i = n; i > 0 && vals[i - 1] > x; i--) vals[i] = vals[i - 1];
                vals[i] = x;
                n++;
            }
            d->v[L] = n ? vals[n / 2] : 0.0f;
        }
    }
}

/* THE RAID'S GRAVES (the owner's P2: the core's defenders too many, the raids harry the extractors round it): a RAID
   squad that holds fewer members than at the last decision lost them where it stood then -- only death takes a
   member from a RAID squad, whose other ends free it whole (merge) -- and that block is a grave, stamped now over
   the oldest. Under a plan with raid_graves, for IMPAI_RAID_GRAVE_T ticks a place within IMPAI_RAID_GRAVE_PX of a
   grave is defended as far as the seat knows (raid_closed): no raid takes a target there (raid_pick), one going
   for such a target short of its push takes the next (raid_step), and THE DIVE passes it while another target is
   let (raid_dive). After that the place is a target again, so the defence is tested again at the price of one
   pack.
   WHY THE SEAT'S OWN LOSSES: the picture holds an armed mobile only while it is seen, and a raid sees its target's
   defenders only once it stands among them, so THE RAID'S ESTIMATE lets every raid go to the enemy's core, where
   the home squad stands. MEASURED 2026-11-29 (the coarse simulator, 128 games, and 12 engine games,
   runs/engine-long3; GameTime 9 000-18 000, a seat a game, .data/impai/early/r1-tools/zones.py): within 700 px of
   the enemy's start 5.1-6.3 raiders die for 2.0-2.5 extractors (engine 5.0-5.2 for 2.3-3.5), 700-1 400 px from it
   0.9-1.2 for 2.2-2.4 (0.8-1.4 for 2.2-2.5), farther 0.1-0.2 for 1.4-1.5 (none for 0.8-1.1).
   THE GRAVES' ELSEWHERE (graves_hold): the graves turn the raids from the enemy's core to the extractors round it,
   so they close a place only while the seat knows of such ground. While the rush is on no grave closes anything
   (the owner's P1: very early the raids go for the core), and past it the graves close places only while the
   seat's picture held, within the last IMPAI_RAID_GRAVE_T ticks, an enemy economy structure outside every live
   grave (IMPAI_MIL.else_t). WHY: an enemy that holds only its core has every extractor inside one grave's circle,
   and the raids the grave turns away go to ASSUMED EXTRACTORS on patches that enemy never took, while its core
   rebuilds unraided. MEASURED 2026-11-30 (the coarse simulator; .data/impai/early/f1-tools/where.py, wins.py):
   on Full Moon, RUSH against RUSH, the brain with the graves alone against the same brain without them, 96
   games, from GameTime 6 000 to 9 000 the raids stood 4-14 % of their time at a point that held an enemy
   extractor against 26-44 %, and the games went 31 : 54; with this rule 43 : 42. On four maps this rule against
   the graves alone plays ECONOMY against ECONOMY 74 : 75 over 256 games, 8 of 128 seed pairs differing at 30 000, and
   RUSH against ECONOMY wins 57 : 32 where the graves alone win 47 : 33 and no graves 46 : 39.
   BOUND: IMPAI_RAID_GRAVES entries a stamp and a test; the picture's enemies once a decision (graves_hold). */
static void grave_stamp(MDEC* d, int s)
{
    IMPAI_RAIDGRAVE* g = &d->st->grave[0];
    int k;
    for (k = 1; k < IMPAI_RAID_GRAVES; k++) {
        const IMPAI_RAIDGRAVE* e = &d->st->grave[k];
        if ((e->t > d->now ? 0 : e->t) < (g->t > d->now ? 0 : g->t)) g = &d->st->grave[k];
    }
    g->bx = d->st->raid_bx[s];
    g->bz = d->st->raid_bz[s];
    g->t = d->now ? d->now : 1;
}

/* 1 when (x, z) lies within IMPAI_RAID_GRAVE_PX of one of THE RAID'S GRAVES younger than IMPAI_RAID_GRAVE_T */
static int grave_near(const MDEC* d, int32_t x, int32_t z)
{
    int k;
    for (k = 0; k < IMPAI_RAID_GRAVES; k++) {
        const IMPAI_RAIDGRAVE* g = &d->st->grave[k];
        if (g->t && g->t <= d->now && d->now - g->t < IMPAI_RAID_GRAVE_T &&
            dist(g->bx * 32 + 16, g->bz * 32 + 16, x, z) <= IMPAI_RAID_GRAVE_PX)
            return 1;
    }
    return 0;
}

/* 1 when THE RAID'S GRAVES close places this decision (graves_hold) and (x, z) lies near one (grave_near) */
static int raid_closed(const MDEC* d, int32_t x, int32_t z)
{
    return d->graves_on && grave_near(d, x, z);
}

/* each squad's members, value, centroid, range and speed; an army unit with no squad joins its layer's FORM
   squad; a squad with no member is free; a RAID squad that lost a member stamps its grave (THE RAID'S GRAVES) */
static void squads(MDEC* d)
{
    int k;
    for (k = 0; k < d->narmy; k++) {
        MUNIT* u = &d->army[k];
        int s = u->sq;
        if (s >= IMPAI_SQUADS && scout_only(u)) continue;
        if (s >= IMPAI_SQUADS) {
            if ((s = squad_of(d, IMPAI_SQ_FORM, u->layer)) < 0) {
                d->out->left_squad++;
                continue;
            }
            join(d, u, s);
        }
        d->sq[s].n++;
        d->sq[s].value += u->value;
        d->sq[s].sx += u->x;
        d->sq[s].sz += u->z;
        if (u->range > d->sq[s].range) d->sq[s].range = u->range;
        if (!d->sq[s].speed || (u->speed > 0 && u->speed < d->sq[s].speed)) d->sq[s].speed = u->speed;
    }
    for (k = 0; k < IMPAI_SQUADS; k++) {
        MSQ* s = &d->sq[k];
        IMPAI_SQUAD* q = &d->st->sq[k];
        s->contact = -1;
        s->trade = 0;
        if (q->task == IMPAI_SQ_FREE) continue;
        if (q->task == IMPAI_SQ_RAID && s->n < q->n) grave_stamp(d, k);
        if (!s->n && edge_leg(q)) edge_stamp(d, q);     /* THE BASE'S EDGE: the scout died on this leg */
        if (!s->n) {
            memset(q, 0, sizeof *q);
            q->target = (uint16_t)WQ_NONE;
            continue;
        }
        s->x = (int32_t)(s->sx / s->n);
        s->z = (int32_t)(s->sz / s->n);
        q->n = (uint8_t)(s->n < 255 ? s->n : 255);
        q->value = s->value;
        d->st->raid_bx[k] = (int16_t)(s->x >> 5);
        d->st->raid_bz[k] = (int16_t)(s->z >> 5);
    }
}

/* ---- 2. the picture ---- */

static void etype_add(MDEC* d, uint16_t type, float value)
{
    int k;
    for (k = 0; k < d->net && d->et[k].type != type; k++) {}
    if (k == d->net) {
        if (d->net >= ETYPES) return;
        d->et[d->net].type = type;
        d->et[d->net].n = 0;
        d->et[d->net].value = 0.0f;
        d->net++;
    }
    d->et[k].n++;
    d->et[k].value += value;
}

/* 1 when type t is the air scout's class and deals nothing (no ground, air or water damage on its threat row, or no
   row): the owner's one exception to *No army class without damage* is for the seat's own buy (impai_table.c, THE
   AIR SCOUT), so the enemy's such scouts stay out of what that rule kept them out of -- THE SUBSTITUTE and the
   picture's class values (picture). WHY: on bar-nota-lavamania-ca-2 under ProTA, once the class took the enemy's
   unarmed air scouts, a squad's prediction there weighed nine more members (m 0.652 against 0.760 at GameTime
   41 002) and the seat retreated 344 times to the champion's 164 and reached the cap, where the champion won at
   57 495 (MEASURED 2026-11-17, the a7fc308e and 9f118119 brains with a prediction log) */
static int scout_unarmed(const MDEC* d, unsigned t)
{
    const IMPAI_VIEW* v = d->in->view;
    const IMPAI_THREAT* th = v && v->threat && t < (unsigned)v->ntypes ? &v->threat[t] : NULL;
    return t < d->in->nti && d->in->ti[t].klass == IMPAI_K_ASCOUT &&
           (!th || (!th->dps_ground && !th->dps_air && !th->dps_water));
}

/* the type a never-identified radar contact counts as: the identified enemy mobile type of an army class of
   median value, else the seat's own army type of median value, else none.
   AN ARMY TYPE, a bound: a radar dot counts as a type some enemy factory builds for its army -- never a commander
   (TASIM_RF_COMMANDER has no class), never a builder (role BUILDER has none) and never a type that deals no damage
   (impai_class_of). klass is below IMPAI_KS by its own test, and every et[] type is below nti (picture adds only
   identified rows), and never the enemy's air scout that deals nothing (scout_unarmed). WHY: early in a game the
   identified mobiles are the commander and its builders, and the median of them made every dot a commander with
   its D-gun (value 24 109-30 423 retail) -- ARMCOM at 12 of 13 retreats on Lava Mania against TADR's install -- or a
   builder, a target that deals nothing (CORCA, ProTA), both MEASURED 2026-11-14 from the recordings' s_mil radar_as. The air classes stay in: a dot carries no height
   (IMPAI_SEEN), so the median of what was identified is the best guess, and a squad's stay-or-go decides what
   to do about an aircraft it cannot fight (tasks, member_counts). IMPAI_MIL.radar_as, the builders' ground map
   (impai_maps_build) and THE PRESSURE's sub_hits_ground all read this one answer. */
static uint16_t substitute(const MDEC* d)
{
    uint16_t types[ETYPES > IMPAI_ARMY_MAX ? ETYPES : IMPAI_ARMY_MAX];
    float vals[ETYPES > IMPAI_ARMY_MAX ? ETYPES : IMPAI_ARMY_MAX];
    int k, i, n = 0;
    for (k = 0; k < d->net; k++) {
        const float x = d->in->ti[d->et[k].type].value;
        if (d->in->ti[d->et[k].type].klass >= IMPAI_KS || scout_unarmed(d, d->et[k].type)) continue;
        for (i = n; i > 0 && (vals[i - 1] > x || (vals[i - 1] == x && types[i - 1] > d->et[k].type)); i--) {
            vals[i] = vals[i - 1];
            types[i] = types[i - 1];
        }
        vals[i] = x;
        types[i] = d->et[k].type;
        n++;
    }
    if (n) return types[n / 2];
    for (k = 0; k < d->narmy; k++) {
        const float x = d->army[k].value;
        if (scout_only(&d->army[k])) continue;
        for (i = n; i > 0 && (vals[i - 1] > x || (vals[i - 1] == x && types[i - 1] > d->army[k].type)); i--) {
            vals[i] = vals[i - 1];
            types[i] = types[i - 1];
        }
        vals[i] = x;
        types[i] = d->army[k].type;
        n++;
    }
    return n ? types[n / 2] : (uint16_t)WQ_NONE;
}

_Static_assert(IMPAI_K_ASCOUT - IMPAI_K_FIGHTER + 1 == IMPAI_AIR_KS, "THE AIR HELD keeps every air class");

/* THE AIR HELD: an aircraft is seen when it comes, and the picture counts a mobile enemy only while it is seen
   (picture, below), so between raids the picture held no air, the table's anti-air share fell to 0 and the
   anti-air structures' rule read none. Each air class's most value seen at once is held for IMPAI_AIR_HOLD ticks
   after the seat last saw that much or more of it, and the picture counts the held value in the class's share and
   the total, and in air_seen. MEASURED on TA Twilight's bar-nota-pincushion-ac-1 at d665a00a: the stock AI built
   94 aircraft, ImpAI lost 221 of its 293 units to them and built 7 anti-air units and 3 anti-air structures. A held
   value is the seat's own sight replayed, never what it did not see; a recorded value that is not a finite
   non-negative number, or a tick past now, is let go. */
static void air_held(MDEC* d, IMPAI_PICTURE_IN* pin)
{
    unsigned j;
    d->st->air_seen = 0.0f;
    for (j = 0; j < IMPAI_AIR_KS; j++) {
        const unsigned k = IMPAI_K_FIGHTER + j;
        float* held = &d->st->air_held[j];
        uint32_t* t = &d->st->air_held_t[j];
        const float seen = pin->kval[k];
        if (!(*held >= 0.0f && *held < 1e30f) || seen >= *held || !(*t <= d->now && d->now - *t <= IMPAI_AIR_HOLD)) {
            *held = seen;
            *t = d->now;
        } else {
            pin->total += *held - seen;
            pin->kval[k] = *held;
        }
        d->st->air_seen += pin->kval[k];
    }
}

/* THE WATER HELD: the enemy sea army value the picture counts now (the sea classes' kval), held as the most seen at
   once for IMPAI_SEA_HOLD ticks after the seat last saw that much or more, as THE AIR HELD holds each air class --
   the picture counts a mobile enemy only while it is seen, so a navy out of sight would read as none. Only the
   economy reads it (impai_econ.c, THE AIR PLANT FOR THE BLIND); the picture's shares are not changed. A recorded
   value that is not a finite non-negative number, or a tick past now, is let go */
static void sea_held(MDEC* d, const IMPAI_PICTURE_IN* pin)
{
    float seen = 0.0f;
    unsigned k;
    for (k = IMPAI_K_SRAIDER; k <= IMPAI_K_SSCOUT; k++) seen += pin->kval[k];
    if (!(d->st->sea_held >= 0.0f && d->st->sea_held < 1e30f) || seen >= d->st->sea_held ||
        !(d->st->sea_held_t <= d->now && d->now - d->st->sea_held_t <= IMPAI_SEA_HOLD)) {
        d->st->sea_held = seen;
        d->st->sea_held_t = d->now;
    }
}

/* THE TARGETS KNOWN: each target class (impai.h, THE TARGET CLASSES) of an enemy the decision counts stamps
   IMPAI_MIL.tg_t with now, which the economy's army buy reads (impai_econ.c, THE TARGETS BOUGHT FOR). An enemy is
   UNDER when the decision holds it under the sea (MENEMY.under: by sonar alone, or a type the fight content holds
   submerged); else AIR for a VTOL type, FLOAT for a type placed on water only, and DRY for any other -- a contact
   never identified among them, which the radar finds only above the sea (UNDER THE SEA, picture). RESIDUAL: such a
   contact on the water is a ship as often as a hovercraft, and reads as DRY: a type with waterweapons alone waits
   for the ship's identification. BOUND: the decision's enemies, IMPAI_ENEMY_MAX; types below nti (picture) */
static void targets_known(MDEC* d)
{
    unsigned mask = 0, g;
    int k;
    for (k = 0; k < d->nen; k++) {
        const MENEMY* e = &d->en[k];
        const unsigned f = e->type != WQ_NONE ? d->in->ti[e->type].flags : 0u;
        mask |= 1u << (e->under ? IMPAI_TG_UNDER : (f & IMPAI_TF_VTOL) ? IMPAI_TG_AIR
                                 : (f & IMPAI_TF_WATER) ? IMPAI_TG_FLOAT : IMPAI_TG_DRY);
    }
    for (g = 0; g < IMPAI_TGS; g++)
        if (mask >> g & 1u) d->st->tg_t[g] = d->now;
}

/* The seat's column of the knowledge rows, bounded by the view's row count: an enemy row is one whose owner is
   neither the seat nor an ally, or a radar contact never identified. Seen now (own sight, an ally's, or the
   radar pass) counts as present; a ghost counts only for a structure. Every type is held below nti before it
   indexes a table. */
static int est_start(const MDEC* d);

static void picture(MDEC* d)
{
    const IMPAI_VIEW* v = d->in->view;
    const IMPAI_MIL_IN* in = d->in;
    IMPAI_PICTURE_IN pin;
    float mobile_value = 0.0f, sx = 0.0f, sz = 0.0f, sw = 0.0f;
    int i, k;
    memset(&pin, 0, sizeof pin);
    for (i = 1; v && i < v->nrows; i++) {
        const IMPAI_SEEN* r = &v->rows[i].seat[v->seat];
        const int ident = r->type != WQ_NONE && r->type < in->nti && r->owner < WQ_SEATS;
        const int now = (r->how & (IMPAI_NOW | IMPAI_PASS)) != 0;
        MENEMY* e;
        if (!r->how || (r->how & IMPAI_OWN)) continue;
        if (ident && (r->owner == (unsigned)v->seat || ((v->allies >> r->owner) & 1u))) continue;
        if ((r->how & IMPAI_PASS) && !(r->how & IMPAI_NOW) && d->out->pass_rows < 0xFFFFu) d->out->pass_rows++;
        /* THE COMMANDER'S MEMORY (IMPAI_MIL.foe): a foe's commander in the seat's own line of sight now
           (IMPAI_LOS; the seat's own units' rows are skipped above). Never an ally's (IMPAI_SHARED): that is a
           position only, and may describe a unit that has left the slot since. owner is below WQ_SEATS by ident's
           test */
        if (ident && (r->how & IMPAI_LOS) && in->ti[r->type].cat == IMPAI_C_COMMANDER) {
            IMPAI_FOE* f = &d->st->foe[r->owner];
            f->slot = (uint16_t)i;
            f->bx = (int16_t)r->bx;
            f->bz = (int16_t)r->bz;
            f->pad = 0;
            f->t = d->now;
        }
        if (!ident && !impai_row_unidentified_now(r, in->nti)) continue;
        if (ident && !now && (in->ti[r->type].flags & IMPAI_TF_MOBILE)) continue;
        if (d->nen >= IMPAI_ENEMY_MAX) {
            d->out->left_enemy++;
            continue;
        }
        e = &d->en[d->nen++];
        memset(e, 0, sizeof *e);
        e->slot = (uint16_t)i;
        e->type = ident ? r->type : (uint16_t)WQ_NONE;
        e->x = r->bx * 32 + 16;
        e->z = r->bz * 32 + 16;
        e->now = (uint8_t)(!now ? 0 : (r->how & IMPAI_NOW) ? 1 : 2);
        e->mobile = (uint8_t)(!ident || (in->ti[r->type].flags & IMPAI_TF_MOBILE));
        e->owner = (uint8_t)(ident ? r->owner : 0xFFu);
        e->cnext = e->next = -1;
        /* UNDER THE SEA: no line of sight shows a unit whose top is below the sea and no radar finds it, so a row the
           seat holds by its sonar alone is one (tagpu_worldq.c, unit_los); and a type the fight content holds
           submerged is one wherever it is seen */
        e->under = (uint8_t)(((r->how & IMPAI_SONAR) && !(r->how & (IMPAI_NOW | IMPAI_RADAR))) ||
                             (ident && fc_type(d, r->type) && (in->fc->t[r->type].flags & IMPAI_FT_SUBMERGED)));
        if (ident) {
            const IMPAI_TINFO* t = &in->ti[r->type];
            const IMPAI_THREAT* th = v->threat && r->type < (unsigned)v->ntypes ? &v->threat[r->type] : NULL;
            e->value = t->value;
            e->armed = (uint8_t)(th && (th->dps_ground || th->dps_air || th->dps_water));
            if (e->mobile && now) etype_add(d, r->type, t->value);
        }
    }
    d->sub = substitute(d);
    d->st->radar_as = d->sub;
    for (k = 0; k < d->nen; k++) {
        MENEMY* e = &d->en[k];
        if (e->type == WQ_NONE) {
            e->value = d->sub != WQ_NONE ? in->ti[d->sub].value : 0.0f;
            pin.total += e->value;
            continue;
        }
        {
            const IMPAI_TINFO* t = &in->ti[e->type];
            const IMPAI_THREAT* th = v->threat && e->type < (unsigned)v->ntypes ? &v->threat[e->type] : NULL;
            pin.total += e->value;
            if (e->mobile) {
                if (t->klass < IMPAI_KS && !scout_unarmed(d, e->type)) pin.kval[t->klass] += e->value;
                mobile_value += e->value;
            } else {
                if (th && th->dps_air > th->dps_ground) pin.aa_struct += e->value;
                else if (th && th->dps_ground) pin.defence += e->value;
                if (t->cat == IMPAI_C_MEX) pin.enemy_extractors++;
                sx += e->value * (float)e->x;
                sz += e->value * (float)e->z;
                sw += e->value;
            }
        }
    }
    air_held(d, &pin);
    sea_held(d, &pin);
    targets_known(d);
    pin.own_extractors = (uint32_t)d->own_mex;
    pin.gametime = d->now;
    pin.tech = d->tech;
    impai_picture_features(&pin, &d->st->pic);
    /* the enemy's mobile composition for the type choice: its ETYPES most valuable types, at most
       IMPAI_PIC_ENEMY, by insertion; ties to the lower type */
    {
        IMPAI_PICTURE* p = &d->st->pic;
        p->ne = 0;
        for (k = 0; k < d->net; k++) {
            const ETYPE* x = &d->et[k];
            unsigned j = p->ne < IMPAI_PIC_ENEMY ? p->ne : IMPAI_PIC_ENEMY - 1;
            if (p->ne == IMPAI_PIC_ENEMY && !(x->value > p->e[j].share)) continue;
            while (j > 0 && (p->e[j - 1].share < x->value ||
                             (p->e[j - 1].share == x->value && p->e[j - 1].type > x->type))) {
                p->e[j] = p->e[j - 1];
                j--;
            }
            p->e[j].type = x->type;
            p->e[j].pad = 0;
            p->e[j].share = x->value;
            if (p->ne < IMPAI_PIC_ENEMY) p->ne++;
        }
        for (k = 0; k < (int)p->ne; k++) p->e[k].share = mobile_value > 0.0f ? p->e[k].share / mobile_value : 0.0f;
    }
    /* THE ENEMY BASE'S ESTIMATE: the value-weighted centroid of the enemy structures seen or remembered
       (est_seen EST_STRUCT); with none known any longer, the last such centroid, kept (EST_KEPT); before any was
       known, a start position other than the seat's own (EST_START, est_start: THE STARTS LOOKED AT) -- the map's
       start positions are public, the skirmish screen shows them. WHY THE LAST CENTROID: a wave razes the structures it
       sees, and the rest of a base beyond its sight is nearer where they stood than any start the enemy was never
       seen at. On bar-nota-plainspasses-ca-2 at 95c8d47b a wave of 185 razed what it saw near (8 144, 3 952) by
       GameTime 47 000; the estimate fell back to the nearest other start, 3 600 px west, the sweep's ties went
       nearest it, and the army swept the west for the rest of the game while the stock AI's base -- 65 units, the
       commander at (9 142, 4 566), 13 extractors between x 8 300 and 10 100 -- was never seen again: the cap at
       561 units against 74 (MEASURED 2026-11-15). est_seen is recorded data, read through impai_est_known, so a
       value past EST_KEPT reads as EST_START; every branch writes est_seen. */
    d->est_struct = sw > 0.0f;
    d->out->est_struct = (uint8_t)d->est_struct;
    if (d->est_struct) {
        d->st->est_seen = EST_STRUCT;
        d->st->ebx = (int16_t)((int32_t)(sx / sw) >> 5);
        d->st->ebz = (int16_t)((int32_t)(sz / sw) >> 5);
    } else if (impai_est_known(d->st) && d->st->ebx != IMPAI_NO_ANCHOR) {
        d->st->est_seen = EST_KEPT;
    } else {
        const int best = d->nstarts > 1 ? est_start(d) : -1;
        d->st->est_seen = EST_START;
        if (best >= 0) {
            d->st->ebx = (int16_t)(d->starts[best].x >> 5);
            d->st->ebz = (int16_t)(d->starts[best].z >> 5);
        }
    }
}

/* THE NAVAL JUDGEMENT, each decision right after the picture, so it follows the estimate as it moves:
   naval = sea_blocks > 0 && (mostly water || the estimate is off the anchor's land component), into IMPAI_MIL.naval
   (impai.h; the economy's second factory waits for it, impai_brain.c, economy).
   - MOSTLY WATER: more than half of the level's 32-px blocks carry a label of some class a sea army type uses
     (impai_mostly_water). Labels, not heights, so lava and land-locked shallows no sea class reaches do not count.
     The half puts Red Triangle (75 % of its cells under the sea) in and Trout Farm (40 %) and Lake Shore (39 %)
     out (MEASURED 2026-11-13 from the install's TNT heights).
   - OFF THE ANCHOR'S LAND COMPONENT, by impai_land_link (the classes of the content's land army types, hover and
     amphibious ones included, holding at least half of them): with no enemy structure known, the estimate's
     block is not land-linked to the anchor's; with structures known, less than half of their value stands on
     land-linked blocks -- their value and not the estimate's centroid, because a value-weighted centroid of two
     islands falls in the sea. No land army type, no estimate, a block off the grid: not off, no evidence.
   - A map no sea army reaches is never naval (sea_blocks 0: a lava map with separated starts), and a level with
     no labels judges 0.
   THE TERRAIN IS PUBLIC: the labels answer over the whole map, as the economy's reach test does, because the
   skirmish screen shows the map's picture, land and water, to every seat, as it shows the start positions the
   estimate uses. COST: at most IMPAI_ENEMY_MAX structures, each at most WQ_MCLASSES label pairs. */
static void naval(MDEC* d)
{
    const IMPAI_REACH* r = d->in->reach;
    const int abx = d->ax >> 5, abz = d->az >> 5;
    int off = 0, k;
    if (!r || !r->labels || !r->sea_blocks) {
        d->st->naval = 0;
        return;
    }
    if (!impai_mostly_water(r) && r->land_total && d->st->ebx != IMPAI_NO_ANCHOR) {
        if (!d->est_struct)
            off = !impai_land_link(r, abx, abz, d->st->ebx, d->st->ebz, 0);
        else {
            float linked = 0.0f, total = 0.0f;
            for (k = 0; k < d->nen; k++) {
                const MENEMY* e = &d->en[k];
                if (e->mobile || e->type == WQ_NONE) continue;
                total += e->value;
                if (impai_land_link(r, abx, abz, e->x >> 5, e->z >> 5, 0)) linked += e->value;
            }
            off = 2.0f * linked < total;
        }
    }
    d->st->naval = (int8_t)(impai_mostly_water(r) || off);
}

/* THE DRY HUNT, each decision after THE NAVAL JUDGEMENT: whether the seat's land army still has anything to go
   for. Each enemy row of the seat's -- seen now, by radar or sonar, or a ghost (en[]) -- that is not of a VTOL type,
   and each foe's commander remembered fresh (IMPAI_MIL.foe, the wave goal's step 2), stands on a block the land
   army reaches or not (THE LAND ARMY'S REACH, below):
   - A LAND ENEMY KNOWN stamps IMPAI_MIL.land_t with now.
   - AN ENEMY KNOWN OFF THE LAND -- on the water, under it, or on another island -- stamps IMPAI_MIL.sea_t.
   `dry` holds while a land stamp exists and is more than IMPAI_DRY_T ticks old and an off-land stamp is IMPAI_DRY_T
   ticks old at most: what is left of the enemy, as far as the seat knows, stands where the land army cannot walk,
   and the economy builds the finish at sea (impai_brain.c, economy, THE FINISH AT SEA). WHY: on Trout Farm the stock
   AI's last plants floated in the lake and its commander walked on the lake bed, seen only by sonar and hit only by
   water weapons, and the seat's 481 land units swept the shore to the game's cap with nothing left to find
   (bar-nota-troutfarm-aa-2, the recall run at a237d62a: 541 units against 19 at GameTime 81 000).
   - THE EVIDENCE: a land army that has met no enemy for IMPAI_DRY_T is no evidence that the enemy is off the land
     -- its remnants may stand on land the seat has not seen, as on bar-eota-troutfarm-cc-2, where the stock AI
     rebuilt nine extractors and two labs unseen --, so the hunt also needs an enemy known off the land within
     IMPAI_DRY_T -- a structure's ghost on the water, a sonar contact, a commander seen on the lake bed -- or THE
     LAND LOOKED OVER (land_looked): since the last land enemy, an army unit of the seat has stood in every sweep
     cell whose centre the land army reaches, so no land it can walk to is left unlooked at. WHY THE SECOND: an enemy
     whose last plants float in the middle of a lake is seen from no shore, and on bar-hota-troutfarm-aa-1 at
     bcd7fa05 the land stamp was 42 360 while the waves swept the whole land every 9 000 ticks or so -- the same
     corner cell at 60 000, 69 000 and 78 000 -- and nothing off the land was seen until 66 150 (MEASURED
     2026-11-15, the recording's s_mil). RESIDUAL: a cell is the sweep's sixteenth of the map's side, and a unit
     standing in it does not see all of it, so a remnant in a corner of a cell stood in reads as none; the end
     below still holds, an identified land enemy seen now ends the hunt.
   - THE END NEEDS AN ENEMY SEEN NOW: while dry, only an identified row the seat holds now (MENEMY.now: in sight,
     shared, or the radar or sonar pass) stamps a land enemy. A contact never identified does not, so one blip on
     the shore does not end the hunt and demote its waves (finish_end); and neither does a ghost or a foe's memory,
     which say where an enemy stood when the hunt began without it. Before the hunt any row and any fresh foe memory
     stamp, a contact included, and delay it. WHY THE GHOST: A GOAL GIVEN UP holds a ghost ashore out of the stamps
     for IMPAI_UNREACHED_T only; once that ring entry went, the ghost stamped the land again and ended the hunt, so
     the seat was dry for two thirds of each such cycle.
   - NEVER BEFORE THE WAR: with no land stamp yet the seat is not dry, so a seat that has seen no enemy yet -- the
     opening -- builds nothing for the finish. A land stamp of 0 later in the game means every enemy the seat has
     known stood where the land army does not reach -- across the water or on another island --, where the dry
     menus' water weapons would hit nothing ashore; the naval judgement answers such a map (naval). Over the 14
     verification games at d665a00a, sampled every 300 ticks, no ImpAI seat held a land stamp of 0 while far ahead
     (lead), the only state that let a seat hunt with none (MEASURED 2026-11-15).
   - A GOAL GIVEN UP stamps nothing: an enemy row on the land's block within ARRIVE_PX of a goal the land layer gave
     up less than IMPAI_UNREACHED_T ago (THE UNREACHED GOALS, unreached) is one the land army has shown it cannot
     reach, so it neither keeps the land stamp fresh nor is evidence of an enemy off the land. A structure's ghost
     stays until the seat sees it gone (impai_know.c), so one ashore that no land wave can come to would otherwise
     hold the seat out of the finish; the ring holds it out until the hunt begins, and once dry a ghost stamps
     nothing (THE END NEEDS AN ENEMY SEEN NOW).
   - UNDER THE SEA, A WATER WEAPON: a row under the sea (MENEMY.under: held by the seat's sonar alone, or of a type
     the fight content holds submerged) is the land's only by the land units with a water weapon (IMPAI_TA_WATER1,
     IMPAI_TA_WATER2), the weapons that hit it (can_attack): their value must be half the land army's. WHY: hover
     units are of the land layer and their classes cross the water, so a hover army "reached" a commander on the lake
     bed by its labels and kept the land stamp fresh while nothing of it could hit the commander. With no land army no
     unit carries one, and such a row is off the land.
   - A level with no labels, no land army type or no sea block (r->sea_blocks: no sea army reaches anything) is
     never dry: there is no sea layer to finish with.
   - THE LAND ARMY'S REACH: a block is the land's when army units of the land layer holding at least half its value
     reach it by their own classes' labels -- the half the waves ask of a squad (squad_reaches), so the hunt and the
     waves agree whether the land army has anything to go for; a unit no label tests (unit_reaches: a block of
     label 0) reaches. With no land army the content's test stands, impai_land_link, the naval judgement's: a
     majority of the content's land classes' weights at the anchor's block and the enemy's. WHY THE ARMY: that
     majority is the content's and not the seat's, and at two exact blocks; on Trout Farm's west start it read every
     enemy as off the land for the whole game while the seat's land waves razed the stock AI's structures
     (bar-hota-troutfarm-aa-1 and -ac-1, land_t 0 at the level end), and once a land wave's goal had stamped the
     land, -ac-1 went dry 6 750 ticks later while its army regrouped at home, turned its factories to the sea, and
     lost its commander at GameTime 44 786 (MEASURED 2026-11-15). BOUND: at most LAND_KEYS (class, component) pairs,
     the army once; a unit past them counts as not reaching.
   - Conservative on land: a block off the grid is the land's -- no evidence either way, the content's test's own
     answer --, and an enemy's aircraft does not count either way: the land army mostly cannot hit it.
   RESIDUAL: a contact never identified carries no type, so an aircraft only the radar sees over the water reads
   as an enemy off the land; a shore target the land army could shell from its own component reads as off it; a
   ship on the water that the seat's sonar holds and nothing else reads as under the sea.
   BOUND: at most IMPAI_ENEMY_MAX rows and WQ_SEATS memories, each at most LAND_KEYS label reads or one
   impai_land_link (WQ_MCLASSES label pairs); THE LAND LOOKED OVER's IMPAI_SWEEP cells, each one stamp read and
   at most one land_block; land_t and sea_t are recorded data, held to now before they are read,
   so a restored stamp in the future delays `dry` by IMPAI_DRY_T at most. */
#define LAND_KEYS 16
typedef struct LANDKEY { uint16_t label; uint8_t cls; float value, water; } LANDKEY;
typedef struct LANDREACH { LANDKEY key[LAND_KEYS]; int nkey; float any, any_water, total; } LANDREACH;

/* the land layer's army units by (class, component) into *lr, those no label tests in `any`; of each, the value of
   the units with a water weapon apart (`water`, `any_water`). Each value as data (value_of) */
static void land_reach(const MDEC* d, LANDREACH* lr)
{
    int k, j;
    memset(lr, 0, sizeof *lr);
    for (k = 0; k < d->narmy; k++) {
        const MUNIT* u = &d->army[k];
        const IMPAI_TINFO* t = &d->in->ti[u->type];
        const float v = value_of(t), w = (u->attack & (IMPAI_TA_WATER1 | IMPAI_TA_WATER2)) ? v : 0.0f;
        int label;
        if (u->layer != TASIM_LAYER_LAND) continue;
        lr->total += v;
        if ((t->flags & IMPAI_TF_VTOL) ||
            (label = impai_reach_at(d->in->reach, t->mclass, u->x >> 5, u->z >> 5)) <= 0) {
            lr->any += v;
            lr->any_water += w;
            continue;
        }
        for (j = 0; j < lr->nkey && !(lr->key[j].cls == t->mclass && lr->key[j].label == label); j++) {}
        if (j == lr->nkey) {
            if (lr->nkey >= LAND_KEYS) continue;
            lr->key[j].cls = t->mclass;
            lr->key[j].label = (uint16_t)label;
            lr->nkey++;
        }
        lr->key[j].value += v;
        lr->key[j].water += w;
    }
}

/* 1 when block (bx, bz) is the land's for a row there, under the sea or not (`under`): half the land army's value
   reaches it -- of the units with a water weapon alone for a row under the sea --, a block off the grid, or with no
   land army the content's test for a row not under the sea (THE LAND ARMY'S REACH); a unit reaches it when its
   component holds a block within `rings` rings of it (impai_reach_near; 0, the block itself), and the content's
   test reads the same rings (impai_land_link). BOUND: one impai_reach_near a key, or one impai_land_link */
static int land_block(const MDEC* d, const LANDREACH* lr, int bx, int bz, int under, int rings)
{
    const IMPAI_REACH* r = d->in->reach;
    float v = under ? lr->any_water : lr->any;
    int k, ox, oz;
    if (bx < 0 || bz < 0 || bx >= r->bw || bz >= r->bh) return 1;
    if (!(lr->total > 0.0f)) return !under && impai_land_link(r, d->ax >> 5, d->az >> 5, bx, bz, rings);
    for (k = 0; k < lr->nkey; k++)
        if (impai_reach_near(r, lr->key[k].cls, lr->key[k].label, bx, bz, rings, &ox, &oz))
            v += under ? lr->key[k].water : lr->key[k].value;
    return 2.0f * v >= lr->total;
}

/* THE LAND LOOKED OVER (THE DRY HUNT's evidence): every sweep cell whose centre the land army reaches (land_block)
   has had an army unit of the seat stand in it (IMPAI_MIL.swept) after the last land enemy was known (land_t).
   RESIDUAL: the reach is tested at the cell's centre, so a cell whose centre is water while a strip of its shore is
   land is never required, and a remnant on that strip reads as none */
static int land_looked(const MDEC* d, const LANDREACH* lr)
{
    const uint32_t since = d->st->land_t >> 6;
    int c;
    for (c = 0; c < IMPAI_SWEEP; c++) {
        int32_t x, z;
        if (d->st->swept[c] > since) continue;
        sweep_centre(d, c, &x, &z);
        if (land_block(d, lr, x >> 5, z >> 5, 0, 0)) return 0;
    }
    return 1;
}

/* THE FOE'S STARTS: 1 when start k can hold an enemy's base -- it is not the seat's own (the start nearest the
   anchor) and, where the level seated its starts (WQ_START.seated, the engine's fixed-starts rule), the record
   seated there is neither the seat's nor an ally's (IMPAI_VIEW.seat, allies). A start the level left empty
   (WQ_SEATED_NONE) holds no base; at a level whose starts were random (seated 0) any record may stand at any other
   start. The estimate (est_start), the scouting's points (next_point, starts_reached) and the base threat's sides
   (nearer_anchor) read this one test, and the economy's held ground the seated half of it (impai_start_foe, from
   impai_build.c). The seated record is data: one past WQ_SEATS holds no base. RESIDUAL: at random starts an ally's
   start counts as a foe's, the level recording no seat at any start. */
int impai_start_foe(const IMPAI_VIEW* v, int32_t seated)
{
    const int32_t r = seated - 1;
    if (!seated) return 1;
    return seated > 0 && r < WQ_SEATS && !(v && (r == (int32_t)v->seat || ((v->allies >> r) & 1u)));
}

static int start_foe(const MDEC* d, int k)
{
    return k != d->own_start && impai_start_foe(d->in->view, d->starts[k].seated);
}

/* THE STARTS LOOKED AT, the estimate before any enemy structure is known (EST_START): the start position nearest the
   seat's own start, other than its own, whose sweep cell no army unit of the seat has stood in (IMPAI_MIL.swept)
   and whose cell centre the land army reaches (land_block, the sweep's own half), ties to the lower index; with
   none left, the nearest other start. So each candidate start is looked at in turn, nearest first: the sweep's ties
   go nearest the estimate (sweep_goal), so the waves go to its cell, and once an army unit has stood in it the
   estimate moves to the next. WHY: on Trout Farm's ten starts the estimate held the start nearest the seat's own
   -- the map's centre, empty --, the sweep spread out from it and the seat's scout ended each trip at its first
   contact before the third leg, the west start, where the stock AI's base stood: it was found at GameTime 55 980,
   and the Easy seat of bar-eota-troutfarm-cc-1 reached the cap at 9d21b778 (MEASURED 2026-11-15, the recording's
   s_mil and s_job). A start the land army cannot reach is skipped, so an island start never holds the estimate
   while one the army can walk to has not been looked at; a level with no reach map tests no reach. RESIDUAL: the
   reach is tested at the cell's centre, so a start whose cell centre is water or a cliff the army cannot stand on
   is taken as out of reach although its shore may not be. Only a start that can hold an enemy's base (THE FOE'S
   STARTS, start_foe) is a candidate at all. -1 when no other start can, and the seat has no estimate, as on a
   level of one start. BOUND: the starts (STARTS), each one cell read and one land_block; the army once
   (land_reach). */
static int est_start(const MDEC* d)
{
    LANDREACH lr;
    int k, best = -1, open = -1;
    uint32_t bd = 0, od = 0;
    land_reach(d, &lr);
    for (k = 0; k < d->nstarts; k++) {
        const int c = sweep_cell(d, d->starts[k].x, d->starts[k].z);
        const uint32_t y = dist(d->starts[k].x, d->starts[k].z, d->ax, d->az);
        int32_t cx, cz;
        if (!start_foe(d, k)) continue;
        if (best < 0 || y < bd) { best = k; bd = y; }
        sweep_centre(d, c, &cx, &cz);
        if (!d->st->swept[c] && (open < 0 || y < od) && (!d->in->reach || land_block(d, &lr, cx >> 5, cz >> 5, 0, 0))) {
            open = k;
            od = y;
        }
    }
    return open >= 0 ? open : best;
}

static void dry_hunt(MDEC* d)
{
    const IMPAI_REACH* r = d->in->reach;
    const IMPAI_VIEW* v = d->in->view;
    const uint32_t stamp = d->now ? d->now : 1u;
    LANDREACH lr;
    int k, land = 0, off = 0;
    if (!impai_finish_level(r)) {
        d->st->dry = 0;
        return;
    }
    land_reach(d, &lr);
    if (d->st->land_t > d->now) d->st->land_t = d->now;
    if (d->st->sea_t > d->now) d->st->sea_t = d->now;
    for (k = 0; k < d->nen && !(land && off); k++) {
        const MENEMY* e = &d->en[k];
        if (e->type != WQ_NONE && (d->in->ti[e->type].flags & IMPAI_TF_VTOL)) continue;
        if (!land_block(d, &lr, e->x >> 5, e->z >> 5, e->under, 0)) off = 1;
        else if (!unreached(d, TASIM_LAYER_LAND, e->x, e->z)) land |= !d->st->dry || (e->now && e->type != WQ_NONE);
    }
    for (k = 0; k < WQ_SEATS && !(land && off); k++) {
        /* a memory is written from the seat's own line of sight (picture), which shows no unit under the sea */
        const IMPAI_FOE* f = &d->st->foe[k];
        if (f->slot == WQ_NONE || !f->slot || d->now < f->t || d->now - f->t > IMPAI_FOE_FRESH ||
            (v && (k == v->seat || ((v->allies >> k) & 1u))))
            continue;
        if (!land_block(d, &lr, f->bx, f->bz, 0, 0)) off = 1;
        else if (!d->st->dry && !unreached(d, TASIM_LAYER_LAND, f->bx * 32 + 16, f->bz * 32 + 16)) land = 1;
    }
    if (land) d->st->land_t = stamp;
    if (off) d->st->sea_t = stamp;
    d->st->dry = (uint8_t)(d->st->land_t && d->now - d->st->land_t > IMPAI_DRY_T &&
                           ((d->st->sea_t && d->now - d->st->sea_t <= IMPAI_DRY_T) || land_looked(d, &lr)));
}

/* THE ISLAND, each decision after THE DRY HUNT: 1 into IMPAI_MIL.island when the map is naval (THE NAVAL JUDGEMENT), the
   level a finish level (impai_finish_level: labels, a land army type and a sea block), and the seat's land army
   reaches nothing that can hold an enemy, and at least one such thing is known -- with none there is no evidence,
   and no island. What can hold an enemy: every enemy row of a type that is not a VTOL, at its block (THE LAND
   ARMY'S REACH, land_block: before the seat has a land army the content's land classes, impai_land_link); and every
   start that can hold an enemy's base (THE FOE'S STARTS), which the land army reaches when its component holds a
   block within IMPAI_REACH_RINGS rings of the start -- the economy's reach of a target (impai_econ.c, THE REACH), so
   a start on a cliff or a feature the land classes do not stand on reads by the ground round it. Once enemy
   structures are known, or were (impai_est_known), a start the level seated at random (WQ_START.seated 0) is no
   longer evidence: its occupant is unknown, and the rows say where the enemy stands. A land army that crosses the
   water, hovers or amphibious units holding half its value, ends it. What it changes: the waves of every layer
   but land go at the finish's size (THE WAVE), so the sea's few ships go as soon as they would win; and the
   economy builds no land plant past the first and holds the land army to a base-defence budget (impai_econ.c,
   THE ISLAND'S PLANTS and THE ISLAND'S LAND BUDGET, the owner's decision of 2026-11-17). WHY: on an
   island map the land army has nothing it can reach, and the 8 median units a wave asks of the sea alone never
   came: on Gods of War the seat held a submarine and a destroyer at the cap and attacked nothing (MEASURED
   2026-11-17, exploit-naval-turtle at 5e4e9c24). WHY THE RANDOM STARTS GIVE WAY: at random starts every start but
   the seat's own can hold an enemy, so a second start on the seat's own land kept the island off for the whole
   game, wherever the enemy's structures were seen. RESIDUALS: a row on a block the land army's classes do not
   stand on -- a cliff, a feature -- reads as off the land; with every start round the land army's ground read so,
   or none known, a linked map reads as an island, and the waves still need the prediction. At random starts with
   more than one enemy, once one enemy's structures are known, a second enemy's base on the seat's own land that no
   row shows yet reads as none. BOUND: the starts (STARTS), each one land_block of at most LAND_KEYS ring searches of
   IMPAI_REACH_RINGS, and the enemy rows (IMPAI_ENEMY_MAX), each one exact land_block; the army once (land_reach). */
static void island(MDEC* d)
{
    LANDREACH lr;
    const int known = impai_est_known(d->st);
    int k, any = 0;
    d->st->island = 0;
    if (d->st->naval != 1 || !impai_finish_level(d->in->reach)) return;
    land_reach(d, &lr);
    for (k = 0; k < d->nstarts; k++) {
        if (!start_foe(d, k) || (known && d->starts[k].seated == 0)) continue;
        if (land_block(d, &lr, d->starts[k].x >> 5, d->starts[k].z >> 5, 0, IMPAI_REACH_RINGS)) return;
        any = 1;
    }
    for (k = 0; k < d->nen; k++) {
        const MENEMY* e = &d->en[k];
        if (e->type != WQ_NONE && (d->in->ti[e->type].flags & IMPAI_TF_VTOL)) continue;
        if (land_block(d, &lr, e->x >> 5, e->z >> 5, e->under, 0)) return;
        any = 1;
    }
    d->st->island = (uint8_t)any;
}

/* THE LEAD, each decision after THE NAVAL JUDGEMENT and before THE DRY HUNT: the seat is far ahead when its live
   value -- each finished unit of its own, army, builders, structures and commander, its type's IMPAI_TINFO.value
   (census) -- is at least LEAD_IN times the enemy's as the seat remembers it, and the evidence allows it. The
   enemy's value is three sums and a floor under the first:
   - THE STRUCTURES: every enemy row it holds that names a type not mobile, seen now, by radar or sonar, or a ghost
     at its last block, at its type's value;
   - THE MOBILE MEMORY: the enemy's mobile value -- every row that names a mobile type, seen or a ghost, and each
     contact held now and never identified at the substitute's value (picture) -- at its largest lately: the
     largest sum of a decision, IMPAI_MIL.mob_v at mob_t, decaying linearly to 0 over IMPAI_DRY_T, and replaced by
     the decision's own sum whenever that is larger. WHY: a mobile ghost lasts only until the seat's sight covers
     its last block (impai_know.c), so a raid that withdraws through lit ground is forgotten at once, and radar
     contacts come and go from decision to decision; counted as they stand, they moved the ratio across the
     2-2.5 band and the lead in and out of THE FINISH'S END. THE
     RAID MEMORY, IMPAI_MIL.raid_v at raid_t, is the same memory of the same sum less the rows of commander types
     (IMPAI_C_COMMANDER): what THE LEAD'S HOME FLOOR keeps home against. The ratio counts the commanders, the
     floor does not, as the home's value (home_v) leaves the seat's own out: a commander remembered, 24 109-30 423
     at retail, made a floor larger than a home of 22 500 and held the lead's every wave at home;
   - THE BASE'S FLOOR, a foe at a time: each foe the rows name, or one while they name none, counts at least the
     seat's own structures' value (own_sv) times the share of the map not looked over -- the sweep cells no army
     unit of the seat has stood in within IMPAI_DRY_T (unlooked): each foe is taken to have built the base the seat
     has, somewhere the seat's army has not been lately. WHY THE FLOOR: the structures the seat knows are what its sight has passed over, and early in a
     game that is the few nearest; on Escalation and Total Mayhem, whose stock AIs build faster than the seat, the
     lead began in every game of the broad check at 1a9350ea at GameTime 9 180-14 857, the seat at 2 959-5 304
     against 938-1 427 -- the commander's floor and one to three structures --, and ended 135-7 290 ticks later as
     the enemy showed 1.5-4.7 times more (MEASURED 2026-11-15, the logs' lead lines). The floor needs no content's
     number: the seat's own base, at the same GameTime on the same content, is the yardstick. WHY THE LOOKING:
     unbounded, the floor tied the lead to the seat's own base -- against one foe it began only while the seat's
     structures were at most 40 % of its value --, so a grown base ruled the lead out late in the game, when the
     army has fought over the map. WHY THE WHOLE MAP: the ground
     round the structures known is where the seat's raids go, and a foe's base not found is anywhere else; held to
     the ground round its known structures, on bar-nota-lavamania-ca-2 (Escalation) the seat's raiders stood in 7
     of the 16 cells round two outlying extractors, the floor fell to a third and the lead began at GameTime 14 857
     at 4 987 against 1 833, where the seat had stood in 50 of the map's 256 cells (MEASURED 2026-11-15, the
     recording's s_mil and s_known). Late, an army that fights over the map looks over much of it: 91 of 256 cells
     at GameTime 42 000 on bar-hota-redtriangle-ac-2, which holds the floor to 0.64 of the seat's base and keeps
     the lead that game began at 41 527 with 61 744 against 8 349. RESIDUAL: a foe that has
     truly built less is overestimated where the seat has not looked, which delays the lead and never begins one;
     a cell the seat's army cannot stand in -- sea for a land army, lava -- is never looked over, so on a map
     mostly out of its reach the floor keeps that share; a cell's stamp says an army unit stood in it, or a goal
     there was given up (THE GOAL'S PROGRESS), and a unit standing in a cell does not see all of it;
   - THE COMMANDER'S FLOOR, a foe at a time: the content's largest commander value for each foe the rows name
     (an identified row's owner) that has no commander row and whose commander the seat has never seen
     (IMPAI_MIL.foe), and one while the rows name no foe at all -- every foe has a commander while the game runs,
     and one seen and killed in sight is not counted again.
   THE EVIDENCE: the lead begins only while the estimate rests on enemy structures seen or remembered
   (IMPAI_MIL.est_seen EST_STRUCT), holds while it rests on structures known now or before (impai_est_known: a
   centroid kept after they went too), and either only while no prediction of the seat's was lost within
   IMPAI_DRY_T -- a squad's retreat (tasks) or the home losing (THE RECALL) stamps IMPAI_MIL.lost_t (lost) --, so a
   lost prediction also ends it at the next decision. WHY: the ratio is only as good as the rows, and a prediction
   lost is the enemy showing a strength the rows do not hold. WHY A KEPT ESTIMATE HOLDS IT: the lead's waves raze
   the last structures they know, and a lead ended there demoted the hunting ATTACKs at its end (THE FINISH'S END)
   while the next structure seen began it again, so the army went out and back through the finish; a kept estimate begins nothing, for the enemy has shown nothing since. On bar-nota-lavamania-ca-1 (ProTA, the broad check at d665a00a) the seat began
   the lead at GameTime 8 235 at 2 352 against 914 -- the enemy's commander alone, ProTA's ARMCOM at 914, whose
   row stood in for the floor, the only enemy it had seen --, its rows held about a third of the enemy's
   structures for the rest of the game (4 886 against 14 630 at 45 000), the true ratio stayed between 0.61 and
   1.19 past 6 000, and it went in and out nine times; each lead fed its army to the enemy a unit at a time, 66
   retreat decisions against 22 without the lead at bb11df10, and it reached the cap at 1.13 where bb11df10 had
   won at 50 384. In the three games at bb11df10 whose true lead the ratio found, the seat made one retreat
   decision after the lead would have begun (bar-eota-redtriangle-ac-2 at 80 287; bar-hota-troutfarm-aa-1 none
   after 60 270; bar-nota-plainspasses-ca-2 none in the game) (MEASURED 2026-11-15, the logs' mil lines and the
   recordings' s_known rows against their units).
   The lead holds until the ratio falls below LEAD_OUT. While it holds the army converges on what the enemy has
   left: no operation counts against THE ATTENTION (finish_exempt), a wave goes at its layer's base size with the
   prediction still deciding and adds nothing to the layer's count (THE WAVE), and the home keeps the mobile memory
   (THE LEAD'S HOME FLOOR).
   THE RATIO IS THE BAR'S, WITH THE SEAT'S MARGIN: the bar scores a game at its cap as the leader's at 1.3 times the
   other's live value (bar.py, by_value), but the seat does not know the enemy's units it has never seen, so its
   ratio overstates the true one -- on twelve recordings of the broad check at bb11df10, sampled every 900 ticks
   past 9 000, by 1.18 at the median, 1.86 at the 90th percentile and 2.36 at most (MEASURED 2026-11-15, the
   recordings' s_known rows against their units). LEAD_IN 2.5 is the bar's 1.3 with that margin: on those twelve
   the lead held only where the true ratio was 1.31 or more, in each of the three games that reached the cap
   (bar-eota-redtriangle-ac-2 from GameTime 64 800, bar-hota-troutfarm-aa-1 from 61 200,
   bar-nota-plainspasses-ca-2 from 46 800) and in none of the nine the seat won before it; at 1.3 it held in ten
   of them, where the true ratio was below 1 in five. WHY THE LEAD: those three games reached the cap with the
   seat holding 415, 483 and 589 units against 38, 36 and 76, its army kept from the remnants by the attention, by
   a dry hunt never begun -- no land stamp made, which THE LAND ARMY'S REACH answers --, or by a goal it never
   reached (THE GOAL'S PROGRESS).
   NO CHEATING: the enemy's side is the seat's own rows; a ghost of a unit destroyed out of sight still counts, so
   the seat errs towards the enemy. RESIDUAL: a foe the rows name nothing of counts no floor once another foe is
   named; a commander seen and lost from sight on lit ground is counted as gone. BOUND: the view's rows once, the
   content's nti types once, WQ_SEATS foes; every value held to (0, VALUE_HELD]; lost_t and the two memories are
   recorded data, held as impai.h says before they are read. */
/* a memory of a value at its largest lately (THE LEAD): *v at *t, read decaying linearly to 0 over IMPAI_DRY_T and
   replaced by `sum` when that is the larger. *v and *t are recorded data: a value not finite or below 0 is 0, a
   time past now is now. The value held now. */
static float memory(float* v, uint32_t* t, float sum, uint32_t now)
{
    float held;
    if (*t > now) *t = now;
    if (!(*v >= 0.0f && *v <= FLT_MAX)) *v = 0.0f;
    held = now - *t >= IMPAI_DRY_T ? 0.0f : *v * (1.0f - (float)(now - *t) / (float)IMPAI_DRY_T);
    if (sum >= held) {
        *v = sum;
        *t = now;
        held = sum;
    }
    return held;
}

/* THE MAP NOT LOOKED OVER (THE BASE'S FLOOR): the share of the map's sweep cells whose stamp (IMPAI_MIL.swept) is
   older than IMPAI_DRY_T or never made */
static float unlooked(const MDEC* d)
{
    int c, looked = 0;
    for (c = 0; c < IMPAI_SWEEP; c++)
        looked += d->st->swept[c] && (uint32_t)d->st->swept[c] * 64u + IMPAI_DRY_T >= d->now;
    return (float)(IMPAI_SWEEP - looked) / (float)IMPAI_SWEEP;
}

static void lead(MDEC* d)
{
    const IMPAI_VIEW* v = d->in->view;
    const IMPAI_MIL_IN* in = d->in;
    IMPAI_MIL* st = d->st;
    float structures = 0.0f, mobile = 0.0f, raid = 0.0f, com = 0.0f, held, enemy, base, sv[WQ_SEATS] = { 0.0f };
    uint32_t foes = 0, coms = 0, floors = 0;
    unsigned t;
    int i, evidence;
    for (i = 1; v && i < v->nrows; i++) {
        const IMPAI_SEEN* r = &v->rows[i].seat[v->seat];
        const int ident = r->type != WQ_NONE && r->type < in->nti && r->owner < WQ_SEATS;
        if (!r->how || (r->how & IMPAI_OWN)) continue;
        if (!ident) {
            if (d->sub != WQ_NONE && impai_row_unidentified_now(r, in->nti)) {
                mobile += value_of(&in->ti[d->sub]);
                raid += value_of(&in->ti[d->sub]);
            }
            continue;
        }
        if (r->owner == (unsigned)v->seat || ((v->allies >> r->owner) & 1u)) continue;
        foes |= 1u << r->owner;
        if (in->ti[r->type].cat == IMPAI_C_COMMANDER) coms |= 1u << r->owner;
        if (in->ti[r->type].flags & IMPAI_TF_MOBILE) {
            mobile += value_of(&in->ti[r->type]);
            if (in->ti[r->type].cat != IMPAI_C_COMMANDER) raid += value_of(&in->ti[r->type]);
        } else {
            structures += value_of(&in->ti[r->type]);
            sv[r->owner] += value_of(&in->ti[r->type]);
        }
    }
    /* THE MOBILE MEMORY and THE RAID MEMORY */
    held = memory(&st->mob_v, &st->mob_t, mobile, d->now);
    d->raid_held = memory(&st->raid_v, &st->raid_t, raid, d->now);
    /* THE COMMANDER'S FLOOR: a foe at a time; a memory's slot 0 or WQ_NONE names no commander seen */
    for (i = 0; i < WQ_SEATS; i++)
        if ((foes >> i & 1u) && !(coms >> i & 1u) && (st->foe[i].slot == WQ_NONE || !st->foe[i].slot)) floors++;
    if (!foes) floors = 1;
    for (t = 1; floors && t < in->nti; t++)
        if (in->ti[t].cat == IMPAI_C_COMMANDER && value_of(&in->ti[t]) > com) com = value_of(&in->ti[t]);
    /* THE BASE'S FLOOR: a foe at a time, the seat's own base held to the share of the map not looked over */
    base = d->own_sv * unlooked(d);
    if (!foes) {
        if (structures < base) structures = base;
    } else {
        structures = 0.0f;
        for (i = 0; i < WQ_SEATS; i++)
            if (foes >> i & 1u) structures += sv[i] > base ? sv[i] : base;
    }
    enemy = structures + held + (float)floors * com;
    /* THE EVIDENCE */
    if (st->lost_t > d->now) st->lost_t = d->now;
    evidence = (st->lead ? impai_est_known(st) : st->est_seen == EST_STRUCT) &&
               !(st->lost_t && d->now - st->lost_t <= IMPAI_DRY_T);
    d->out->lead_was = st->lead;
    d->out->own_v = d->own_v;
    d->out->enemy_v = enemy;
    st->lead = (uint8_t)(evidence && (st->lead ? !(d->own_v < LEAD_OUT * enemy)
                                               : d->own_v >= LEAD_IN * enemy && d->own_v > 0.0f));
    d->out->lead = st->lead;
}

/* a prediction of the seat's lost: THE LEAD's evidence against it, stamped now (0 is never) */
static void lost(MDEC* d)
{
    d->st->lost_t = d->now ? d->now : 1u;
}

/* THE FINISH'S END: in the decision the dry hunt ends, the operations it began outside THE ATTENTION
   (finish_exempt) count against it again, so a seat whose persona holds att_mil operations may now hold more. While
   it does, the ATTACK squad of a layer but land of least value (ties to the lower index; a RAID is the land's alone,
   raid()) goes back to FORM and gives its wave back when it counted -- waves[L] falls by one, held at 0, as a
   recalled ATTACK's does (THE RECALL, THE WAVE'S COUNT) --, so the room the land army, whose enemy it is again,
   needs comes back, and no layer's next threshold keeps a finish's wave that never ended. A persona with no
   att_mil (Hard's 0) has no room to give, and a seat within its att_mil none to take: their waves go on. THE LEAD'S END is the same: in the decision the lead
   ends, ATTACK squads of any layer counted again go back to FORM, least value first, while the seat holds more
   than its att_mil, each giving its wave back when it counted -- a lead's wave gave the count nothing (THE WAVE)
   and takes nothing back. WHY: on bar-eota-troutfarm-cc-2 a sea ATTACK of the finish held one of Easy's two
   operations for 4 400 ticks after the enemy's commander was found on land, the land wave waiting for it
   (MEASURED 2026-11-15). Runs after squads(), whose figures the merge moves. BOUND: at most IMPAI_SQUADS
   demotions, each one walk of the table. */
static void finish_end(MDEC* d)
{
    const unsigned att = d->in->persona->att_mil;
    const int lead_end = d->was_lead && !d->st->lead;
    int n;
    if (!((d->was_dry && !d->st->dry) || lead_end) || !att) return;
    for (n = 0; n < IMPAI_SQUADS && ops(d) > (int)att; n++) {
        int k, s = -1;
        for (k = 0; k < IMPAI_SQUADS; k++)
            if (d->st->sq[k].task == IMPAI_SQ_ATTACK && !finish_exempt(d, k) &&
                (lead_end || d->st->sq[k].layer != TASIM_LAYER_LAND) && d->st->sq[k].layer < TASIM_LAYERS &&
                (s < 0 || d->sq[k].value < d->sq[s].value))
                s = k;
        if (s < 0) return;
        if (d->st->sq[s].counted && d->st->waves[d->st->sq[s].layer]) d->st->waves[d->st->sq[s].layer]--;
        back_to_form(d, s);
    }
}

/* THE CONTACTS: the enemies seen now, joined by a flood over 256-px cells with an enemy within IMPAI_CONTACT_PX
   (3 cells, Chebyshev), seeded nearest the anchor first, so that when IMPAI_CONTACTS is reached the contacts
   left out are the farthest. Bounded: each enemy enters one cell list once, each occupied cell is flooded
   once and looks at 7 x 7 cells. */
static void contacts(MDEC* d)
{
    const int span = IMPAI_CONTACT_PX / IMPAI_CELL_PX;
    int16_t bucket[IMPAI_GRID_MAX], bnext[IMPAI_ENEMY_MAX];
    int k, nocc = 0, r;
    memset(d->label, 0, (size_t)d->gw * (size_t)d->gh);
    for (k = 0; k < d->gw * d->gh; k++) d->cellhead[k] = -1;
    for (k = 0; k < IMPAI_GRID_MAX; k++) bucket[k] = -1;
    for (k = 0; k < d->nen; k++) {
        MENEMY* e = &d->en[k];
        int cx = e->x / IMPAI_CELL_PX, cz = e->z / IMPAI_CELL_PX, c;
        if (!e->now) continue;
        if (cx >= d->gw) cx = d->gw - 1;
        if (cz >= d->gh) cz = d->gh - 1;
        c = cz * d->gw + cx;
        if (d->cellhead[c] < 0) {
            const int ax = d->ax / IMPAI_CELL_PX, az = d->az / IMPAI_CELL_PX;
            int ring = cx > ax ? cx - ax : ax - cx;
            if ((cz > az ? cz - az : az - cz) > ring) ring = cz > az ? cz - az : az - cz;
            if (ring >= IMPAI_GRID_MAX) ring = IMPAI_GRID_MAX - 1;
            d->cells[nocc] = (int16_t)c;
            bnext[nocc] = bucket[ring];
            bucket[ring] = (int16_t)nocc;
            nocc++;
        }
        e->cnext = d->cellhead[c];
        d->cellhead[c] = (int16_t)k;
    }
    for (r = 0; r < IMPAI_GRID_MAX; r++)
        for (k = bucket[r]; k >= 0; k = bnext[k]) {
            int16_t queue[IMPAI_ENEMY_MAX];
            int qh = 0, qt = 0;
            MCONTACT* ct;
            if (d->label[d->cells[k]]) continue;
            if (d->nct >= IMPAI_CONTACTS) {
                int16_t e;
                for (e = d->cellhead[d->cells[k]]; e >= 0; e = d->en[e].cnext) d->out->left_contact++;
                d->label[d->cells[k]] = 0xFF;
                continue;
            }
            ct = &d->ct[d->nct];
            memset(ct, 0, sizeof *ct);
            ct->first = -1;
            ct->near_anchor = 0xFFFFFFFFu;
            d->label[d->cells[k]] = (uint8_t)(d->nct + 1);
            queue[qt++] = d->cells[k];
            while (qh < qt) {
                const int c = queue[qh++], cx = c % d->gw, cz = c / d->gw;
                int dx, dz;
                int16_t e;
                for (e = d->cellhead[c]; e >= 0; e = d->en[e].cnext) {
                    MENEMY* m = &d->en[e];
                    const uint32_t da = dist(m->x, m->z, d->ax, d->az);
                    m->contact = (uint8_t)(d->nct + 1);
                    m->next = ct->first;
                    ct->first = e;
                    ct->n++;
                    ct->value += m->value;
                    ct->sx += m->x;
                    ct->sz += m->z;
                    if (da < ct->near_anchor) ct->near_anchor = da;
                }
                for (dz = -span; dz <= span; dz++)
                    for (dx = -span; dx <= span; dx++) {
                        const int nx = cx + dx, nz = cz + dz;
                        int n;
                        if (nx < 0 || nz < 0 || nx >= d->gw || nz >= d->gh) continue;
                        n = nz * d->gw + nx;
                        if (d->cellhead[n] < 0 || d->label[n] || qt >= IMPAI_ENEMY_MAX) continue;
                        d->label[n] = (uint8_t)(d->nct + 1);
                        queue[qt++] = (int16_t)n;
                    }
            }
            ct->x = (int32_t)(ct->sx / ct->n);
            ct->z = (int32_t)(ct->sz / ct->n);
            d->nct++;
        }
    d->out->contacts = (uint16_t)d->nct;
}

/* ---- 3. the base's threats ---- */

/* 1 when member e, at da px from the anchor, stands nearer the anchor than its own side's base: than every known
   enemy structure of its owner (of every foe for a contact never identified), else, with none known, every start
   position that can hold an enemy's base (THE FOE'S STARTS); with neither, 1. Squared distances, exact. `st` lists
   the enemy structures. */
static int nearer_anchor(const MDEC* d, const MENEMY* e, uint32_t da, const int16_t* st, int nst)
{
    const uint64_t da2 = (uint64_t)da * da;
    int k, known = 0;
    for (k = 0; k < nst; k++) {
        const MENEMY* b = &d->en[st[k]];
        const int64_t dx = (int64_t)b->x - e->x, dz = (int64_t)b->z - e->z;
        if (e->owner != 0xFFu && b->owner != e->owner) continue;
        if ((uint64_t)(dx * dx + dz * dz) <= da2) return 0;
        known = 1;
    }
    if (known) return 1;
    for (k = 0; k < d->nstarts; k++) {
        const int64_t dx = (int64_t)d->starts[k].x - e->x, dz = (int64_t)d->starts[k].z - e->z;
        if (start_foe(d, k) && (uint64_t)(dx * dx + dz * dz) <= da2) return 0;
    }
    return 1;
}

/* 1 when (x, z) px lies in THE ANCHOR BOX (base_threats): within base_r + BASE_PAD of the anchor, or in a 256-px
   cell within BASE_PAD of an own structure that stands within base_r of it (MDEC.ownnear); a point off the grid's
   low edge is outside, one past its high edge is read at the last cell */
static int in_anchor_box(const MDEC* d, int32_t x, int32_t z)
{
    int cx = x / IMPAI_CELL_PX, cz = z / IMPAI_CELL_PX;
    if (dist(x, z, d->ax, d->az) <= (uint32_t)d->plan->base_r + BASE_PAD) return 1;
    if (x < 0 || z < 0) return 0;
    if (cx >= d->gw) cx = d->gw - 1;
    if (cz >= d->gh) cz = d->gh - 1;
    return d->ownnear[cz * d->gw + cx];
}

/* 1 when contact member e threatens the base (base_threats, the invariant over it) */
static int threat_member(const MDEC* d, const MENEMY* e, const int16_t* st, int nst)
{
    if (!e->mobile || !(e->armed || e->type == WQ_NONE) || !in_anchor_box(d, e->x, e->z)) return 0;
    return nearer_anchor(d, e, dist(e->x, e->z, d->ax, d->az), st, nst);
}

_Static_assert(IMPAI_STRUCT_MAX < 32767, "an own structure's index + 1 fits ownidx's int16");

/* 1 when the substitute a radar contact never identified counts as (MDEC.sub) has a ground reach: the threat row
   the builders' ground map stamps for such a contact (impai_maps.c, impai_maps_build's radar_as) */
static int sub_hits_ground(const MDEC* d)
{
    const IMPAI_VIEW* v = d->in->view;
    return v && v->threat && d->sub < (unsigned)v->ntypes && v->threat[d->sub].hit_ground > 0;
}

/* 1 when contact member m presses the seat (THE PRESSURE, below), its base verdict (MENEMY.threat) into *base */
static int press_member(const MDEC* d, const MENEMY* m, const int16_t* st, int nst, int* base)
{
    int cx = m->x / IMPAI_CELL_PX, cz = m->z / IMPAI_CELL_PX, s;
    *base = m->threat;
    if (!m->mobile || !(m->armed || m->type == WQ_NONE)) return 0;
    if (m->type == WQ_NONE && !sub_hits_ground(d)) return 0;
    if (m->type != WQ_NONE && (m->type >= d->in->nti || d->in->ti[m->type].klass >= IMPAI_KS)) return 0;
    if (m->threat) return 1;
    if (cx >= d->gw) cx = d->gw - 1;
    if (cz >= d->gh) cz = d->gh - 1;
    if ((s = d->ownidx[cz * d->gw + cx]) <= 0) return 0;
    return nearer_anchor(d, m, dist(m->x, m->z, d->own[s - 1].x, d->own[s - 1].z), st, nst);
}

/* THE BASE'S THREATS. INVARIANT: a contact is a threat only through a member that is MOBILE AND ARMED -- an
   identified type with any dps in the threat table, or a radar contact never identified, which the picture
   already counts as a mobile type -- that stands within base_r + BASE_PAD of the anchor or within BASE_PAD (two
   256-px cells, Chebyshev) of an own structure that itself stands within base_r of the anchor (THE ANCHOR BOX, the
   bound), and that stands NEARER THE ANCHOR THAN ITS OWN SIDE'S BASE (nearer_anchor): than every known enemy
   structure of its owner, else than every start position but the seat's own. So a structure, an unarmed builder,
   or a unit at home among its own side's structures never holds a FORM squad in DEFEND, and a threat ends when its
   armed mobiles die or leave that box. Each member's own owner, and not one estimate of every enemy's base,
   because the value-weighted centre of two enemies' structures on opposite sides of the seat falls near the seat's
   own base and would hold every enemy nearer it than the anchor. The contact's (tx, tz) and near_anchor are its
   threatening member nearest the anchor, where DEFEND goes; each member's verdict is kept (MENEMY.threat).
   WHY THE HALF-MAP BOUND: base_r + BASE_PAD is 2 048 px at every level, which reaches into the enemy base on a
   small map -- the enemy commander stood 2 674..4 767 px from ImpAI's anchor at the cap in the 16 Pincushion games
   of b7 r1's 50 cap games, and 2 629..3 380 px in the five Lava Mania ones (MEASURED 2026-11-13 from the
   recordings' s_brain and unit images) -- and the economy's outlying extractors stand beside the enemy's. KNOWN
   GAPS: an outlying structure raided by armed enemies is no base threat, and neither is an armed enemy nearer one
   of its own side's structures than the anchor -- one the enemy built inside the anchor box among them; only a
   squad that already has the contact within its reach (tasks) answers either. COST: the anchor box first, then
   for each member in it at most IMPAI_ENEMY_MAX structures, and the members and the structures are both enemy
   rows, at most IMPAI_ENEMY_MAX together. */
/* THE PRESSURE, stamped here for the economy (IMPAI_MIL.press_*; impai_econ.c, THE GOVERNOR and THE GROUND
   DEFENCES).
   - WHAT PRESSES: an army-class enemy (IMPAI_TINFO.klass), or a radar contact never identified while the
     substitute it counts as has a ground reach (sub_hits_ground, the reach the builders' ground map stamps for
     it), seen now and mobile and armed as THE BASE'S THREATS takes it, standing at the base by that rule or
     within BASE_PAD (two 256-px cells, Chebyshev) of any own structure at any distance from the anchor and nearer
     that structure than its own side's base -- the base rule's own test (nearer_anchor), the structure in the
     anchor's place, so an enemy at home beside the seat's forward extractor does not press. Each cell names its
     first own structure in census order (MDEC.ownidx).
   - THE STAMP (pressure, after THE RECALL): the value of the members pressing the base (THE BASE'S THREATS'
     verdict) against THE HOME (home_side), the side the recall weighs, and of those pressing an outlying structure
     against the whole army; while either is worth less than press_k times its pressing value, or the recall finds
     the home losing, the stamp holds the economy's constructors for press_hold ticks, with the whole value and the
     pressing member nearest the anchor. The home at the base, because a wave out defends nothing there: against
     the whole army, a wave of 40 out and a raid of 5 in the base stamps nothing, so the economy would build no
     ground defence and keep its hold while the recall brings the wave back. The whole army at an outlying
     structure, which no home defends and any squad may answer: against the home, one armed scout beside an
     extractor held the constructors for press_hold and lifted the hold whenever the waves were out. COST: the
     recall's (home_side) and one walk of the army's rows.
   - WHY NO ENEMY COMMANDER: its value (24 109-30 423 retail) would hold the constructors whenever it walks among
     the expansions -- MEASURED 2026-11-13, an enemy armed unit or commander came within 1 500 px of the anchor
     from GameTime 6 600 at Lava Mania's second start; the commander's safety and the hunt answer it. Builders
     never press either.
   - WHAT IT ANSWERS: raids. MEASURED 2026-11-13: 895 constructor frames killed on the yard at the bar's second
     start; 26 of 27 constructors a human's Samson line killed on Comet Catcher.
   - WHY LOCAL: a seat sees enemy mobiles only now (picture), so BARb's global army ratio has no figure here.
   RESIDUAL: a radar contact carries no type, so one aircraft on the radar -- a scout passing over an extractor --
   presses while the enemy's median seen mobile type has a ground reach; with no ground reach, or no substitute,
   no radar contact presses. COST: the marking is at most IMPAI_STRUCT_MAX x 25 cells, and each member costs O(1)
   beyond base_threats' own nearer_anchor. */
static void base_threats(MDEC* d)
{
    const int span = BASE_PAD / IMPAI_CELL_PX;
    int16_t st[IMPAI_ENEMY_MAX];
    int k, nst = 0, press_base = 0;
    const MENEMY* pm = NULL;
    uint32_t pda = 0;
    float P = 0.0f, Pout = 0.0f;
    memset(d->ownnear, 0, (size_t)d->gw * (size_t)d->gh);
    memset(d->ownidx, 0, (size_t)d->gw * (size_t)d->gh * sizeof *d->ownidx);
    for (k = 0; k < d->nown; k++) {
        const int cx = d->own[k].x / IMPAI_CELL_PX, cz = d->own[k].z / IMPAI_CELL_PX;
        const int near = dist(d->own[k].x, d->own[k].z, d->ax, d->az) <= d->plan->base_r;
        int dx, dz;
        for (dz = -span; dz <= span; dz++)
            for (dx = -span; dx <= span; dx++)
                if (cx + dx >= 0 && cz + dz >= 0 && cx + dx < d->gw && cz + dz < d->gh) {
                    const int c = (cz + dz) * d->gw + cx + dx;
                    if (near) d->ownnear[c] = 1;
                    if (!d->ownidx[c]) d->ownidx[c] = (int16_t)(k + 1);
                }
    }
    for (k = 0; k < d->nen; k++)
        if (!d->en[k].mobile && d->en[k].type != WQ_NONE) st[nst++] = (int16_t)k;
    for (k = 0; k < d->nct; k++) {
        MCONTACT* c = &d->ct[k];
        int16_t e;
        for (e = c->first; e >= 0; e = d->en[e].next) {
            MENEMY* m = &d->en[e];
            uint32_t da;
            int base;
            m->threat = (uint8_t)threat_member(d, m, st, nst);
            m->raid = 0;
            if (press_member(d, m, st, nst, &base)) {
                const uint32_t pa = dist(m->x, m->z, d->ax, d->az);
                P += m->value;
                if (!base) Pout += m->value;
                if (!base && nearer_anchor(d, m, pa, st, nst)) {
                    m->raid = 1;
                    if (!c->raid || pa < c->raid_anchor) {
                        c->raid_anchor = pa;
                        c->rx = m->x;
                        c->rz = m->z;
                    }
                    c->raid = 1;
                }
                if (!pm || pa < pda) {
                    pm = m;
                    pda = pa;
                    press_base = base;
                }
            }
            if (!m->threat) continue;
            da = dist(m->x, m->z, d->ax, d->az);
            if (!c->threat || da < c->near_anchor) {
                c->near_anchor = da;
                c->tx = m->x;
                c->tz = m->z;
            }
            c->threat = 1;
        }
        d->out->threats = (uint16_t)(d->out->threats + c->threat);
        d->base_threat |= c->threat;
    }
    d->st->threat_seen = (uint8_t)(!d->base_threat ? 0 : d->st->threat_seen < 0xFF ? d->st->threat_seen + 1 : 0xFF);
    d->press_p = P;
    d->press_out = Pout;
    d->press_m = pm;
    d->press_base = press_base;
}

/* ---- the predictor ---- */

/* one unit of `type` at health hp_frac into side s: it joins the entry of its type and flags (IMPAI_FE_*) */
static void side_add_flags(SIDEIN* s, uint16_t type, uint16_t hp_frac, uint16_t flags)
{
    unsigned k;
    if (type == WQ_NONE) return;
    for (k = 0; k < s->n; k++)
        if (s->e[k].type == type && s->e[k].flags == flags) {
            s->e[k].hp_frac = (uint16_t)(((uint32_t)s->e[k].hp_frac * s->e[k].n + hp_frac) / (s->e[k].n + 1u));
            s->e[k].n++;
            return;
        }
    if (s->n >= SIDE_IN) return;
    s->e[s->n].type = type;
    s->e[s->n].n = 1;
    s->e[s->n].hp_frac = hp_frac;
    s->e[s->n].flags = flags;
    s->n++;
}

static void side_add(SIDEIN* s, uint16_t type, uint16_t hp_frac) { side_add_flags(s, type, hp_frac, 0); }

static uint16_t hp_frac_of(int32_t hp, uint32_t hp_max)
{
    if (!hp_max || hp <= 0) return hp_max ? 0 : 65535;
    return (uint32_t)hp >= hp_max ? 65535 : (uint16_t)((uint64_t)hp * 65535u / hp_max);
}

static uint16_t hp_frac(const MUNIT* u) { return hp_frac_of(u->hp, u->hp_max); }

/* the commander's entry, flagged `flags` and IMPAI_FE_KEEP, then every entry of `rest`, into *out: the commander
   FIRST, so a side past SIDE_IN entries never drops it, and flagged whatever `flags` holds -- THE STAND passes none
   while the D-gun may fire --, so THE MERGE (impai_fight.c) keeps it first too and never merges it into another */
static void side_commander_first(const MDEC* d, const SIDEIN* rest, uint16_t flags, SIDEIN* out)
{
    unsigned k;
    memset(out, 0, sizeof *out);
    side_add_flags(out, d->com_type, hp_frac_of(d->com_hp, d->com_hp_max), (uint16_t)(flags | IMPAI_FE_KEEP));
    for (k = 0; k < rest->n && out->n < SIDE_IN; k++) out->e[out->n++] = rest->e[k];
}

/* the armed enemy structures within NEAR_DEF_PX of (x, z), seen or remembered, but contact c's own members: a
   side that holds contact c's members holds each structure once */
static void side_defences(const MDEC* d, SIDEIN* s, int32_t x, int32_t z, int c)
{
    int k;
    for (k = 0; k < d->nen; k++) {
        const MENEMY* e = &d->en[k];
        if (!e->mobile && e->armed && e->contact != c + 1 && dist(e->x, e->z, x, z) <= NEAR_DEF_PX)
            side_add(s, e->type, 65535);
    }
}

/* m, the predicted margin of side a against side b with their fronts `gap_px` apart: 1 when b is empty, -1 when
   a is; 0 for a prediction made, -1 when the predictor refused or the decision has spent its predictions, with *m
   untouched. The gap is the fronts' distance, a side's nearest unit
   to the other's, because the predictor tests its weapons' ranges against it, centre to centre as the engine
   does (impai_fight.c, E1). `ca`, `cb`: whether each side CLOSES, can come within range of the other on its own
   component (squad_reaches, contact_closes); a side that cannot keeps speed 0 in the model, which is what an
   unreachable side does. Sea against sea in one water body closes on both sides, the calibrated naval kind; a
   prediction with a side that cannot close has no reference kind and is counted (IMPAI_MIL_OUT.cross). */
static int predict(MDEC* d, const SIDEIN* a, const SIDEIN* b, int32_t gap_px, int ca, int cb, float* m)
{
    IMPAI_FSIDE sa, sb;
    IMPAI_FRESULT r;
    if (!b->n) { *m = 1.0f; return 0; }
    if (!a->n) { *m = -1.0f; return 0; }
    if (d->predictions >= d->plan->predict_max || d->predictions >= IMPAI_PREDICT_CAP || !d->in->fc || !d->in->fit)
        return -1;
    d->predictions++;
    d->out->predictions++;
    if (impai_fight_side(d->in->fc, a->e, a->n, ca, &sa) < 0 || impai_fight_side(d->in->fc, b->e, b->n, cb, &sb) < 0) {
        d->out->refused_predictions++;
        return -1;
    }
    /* each side one block (impai_fight.h, THE BLOCK): the sides here are counts with no positions. RESIDUAL: a
       squad strung out along its route is deeper than its block, and the prediction rates it above what it is */
    impai_fight_side_block(d->in->fc, &sa);
    impai_fight_side_block(d->in->fc, &sb);
    if (impai_fight_predict(d->in->fc, d->in->fit, &sa, &sb, gap_px, &d->fw, &r) < 0) {
        d->out->refused_predictions++;
        return -1;
    }
    if (!ca || !cb) d->out->cross++;
    *m = r.m;
    return 0;
}

/* a range the threat table gives, as data: held to 0..RANGE_MAX */
static int32_t range_held(int32_t range) { return range < 0 ? 0 : range > RANGE_MAX ? RANGE_MAX : range; }

/* THE SIDE THAT FIGHTS squad s's stay-or-go (tasks) against the contact's member e: its members first, and then
   every army unit of another squad holding ATTACK, RAID, DEFEND or FORM that stands within its own reach of e --
   range_held(range) + REACH_PAD, the reach that engages a contact, whatever its squad's task is aimed at --;
   *gap the side's front, its unit nearest e (THE FRONT GAP). INVARIANT: no squad is predicted alone beside the
   seat's units in reach of its contact's member, and its own members are added before any other's, so a side
   past SIDE_IN types drops a helper's type, never one of the squad's own. Two squads at one contact are still
   weighed apart -- each from its own member e and its own front --, so they need not take one answer. WHY: a wave that met the enemy's
   commander and its towers was predicted alone and fell back while another of its layer fought the same contact
   -- 28 of the 35 retreats of bar-hota-pincushion-ca-2 at 1a9350ea had an ATTACK of the same layer within 1 024 px,
   a squad of 41 worth 9 755 beside two worth 9 133, and 414 units against 40 reached the cap (MEASURED 2026-11-15,
   the recording's s_mil). A RETREAT is leaving and a SCOUT is one scout, so neither counts. BOUND: the army's
   census, once a prediction. */
static void side_engaged(const MDEC* d, int s, int16_t e, SIDEIN* out, int32_t* gap)
{
    uint32_t best = 0x7FFFFFFFu;
    int k, pass;
    memset(out, 0, sizeof *out);
    for (pass = 0; pass < 2; pass++) {
        for (k = 0; k < d->narmy; k++) {
            const MUNIT* u = &d->army[k];
            const uint32_t y = dist(u->x, u->z, d->en[e].x, d->en[e].z);
            if ((u->sq == s) == pass) continue;
            if (u->sq != s) {
                unsigned t;
                if (u->sq >= IMPAI_SQUADS) continue;
                t = d->st->sq[u->sq].task;
                if (t != IMPAI_SQ_ATTACK && t != IMPAI_SQ_RAID && t != IMPAI_SQ_DEFEND && t != IMPAI_SQ_FORM) continue;
                if (y > (uint32_t)range_held(u->range) + REACH_PAD) continue;
            }
            side_add(out, u->type, hp_frac(u));
            if (y < best) best = y;
        }
    }
    *gap = (int32_t)best;
}

static void side_contact(const MDEC* d, int c, SIDEIN* out)
{
    int16_t e;
    memset(out, 0, sizeof *out);
    for (e = d->ct[c].first; e >= 0; e = d->en[e].next)
        side_add(out, d->en[e].type != WQ_NONE ? d->en[e].type : d->sub, 65535);
    side_defences(d, out, d->ct[c].x, d->ct[c].z, c);
}

/* a contact's member nearest (x, z), ties to the earlier in its list; -1 for a contact of none */
static int16_t contact_nearest(const MDEC* d, int c, int32_t x, int32_t z)
{
    uint32_t best = 0xFFFFFFFFu;
    int16_t e, at = -1;
    for (e = d->ct[c].first; e >= 0; e = d->en[e].next) {
        const uint32_t y = dist(x, z, d->en[e].x, d->en[e].z);
        if (y < best) { best = y; at = e; }
    }
    return at;
}

/* ---- THE STAY-OR-GO: what a side weighs an enemy by ----

   An enemy the side cannot hurt and cannot outrun costs it the same whether it stays or goes, so it cannot decide
   between them: a squad's stay-or-go (tasks) and a wave's prediction (form_attack) weigh only the enemies that
   enter it (member_counts), and the decision turns on what the side can change -- THE RECALL weighs every member,
   because it asks whether the home holds the base, not whether a squad should leave (threat_side). Retail
   aircraft move at 9.6 px a tick against 1.27 on land (the median speeds of roles.json, MEASURED); 185 of 200
   retreats of a 70-to-169-unit ground army in a Pin Cushion game against the stock AI had an aircraft nearest,
   CORVENG in 121 of them, and the army sat at home in RETREAT or FORM from GameTime 41 000 to 72 600 (MEASURED
   2026-11-14 from the recording's s_mil). The defence already leaves out a threat no squad can hurt
   (squad_hurts). RESIDUAL: a side of more than FOCUS_TYPES types tests its FOCUS_TYPES dearest, so a minor
   anti-air member of a large mixed squad does not make the squad count aircraft. */
typedef struct MCOUNT { uint16_t type; uint8_t counts; } MCOUNT;
#define WEIGH_MEMO (ETYPES + 1)         /* the picture's enemy mobile types and the substitute                 */
typedef struct MWEIGH {
    uint16_t sa[FOCUS_TYPES];           /* the side's types the hurt test reads (squad_types)                  */
    int      na;
    int32_t  speed;                     /* the side's slowest member, 16.16 px a tick; 0 none                 */
    MCOUNT   memo[WEIGH_MEMO];          /* the verdicts on the fast enemy types met so far                    */
    int      nmemo;
} MWEIGH;

/* THE MEMBER TYPES of the squads in mask `squads` (bit s: squad s) for the hurt test: their distinct types the
   fight content holds, at most FOCUS_TYPES, the dearest first by summed value, ties to the lower type, into
   w->sa; and the slowest member's speed, the least positive MSQ.speed of them, into w->speed. BOUND: the
   distinct types gathered are at most the census's IMPAI_ARMY_MAX, each member one linear look among them. */
static void squad_types(const MDEC* d, uint32_t squads, MWEIGH* w)
{
    uint16_t type[IMPAI_ARMY_MAX];
    float sum[IMPAI_ARMY_MAX];
    int k, i, j, n = 0;
    memset(w, 0, sizeof *w);
    for (k = 0; k < IMPAI_SQUADS; k++)
        if ((squads >> k & 1u) && d->sq[k].speed > 0 && (!w->speed || d->sq[k].speed < w->speed))
            w->speed = d->sq[k].speed;
    for (k = 0; k < d->narmy; k++) {
        const MUNIT* u = &d->army[k];
        if (u->sq >= IMPAI_SQUADS || !(squads >> u->sq & 1u) || !fc_type(d, u->type)) continue;
        for (i = 0; i < n && type[i] != u->type; i++) {}
        if (i == n) {
            type[n] = u->type;
            sum[n++] = 0.0f;
        }
        sum[i] += u->value;
    }
    for (i = 0; i < n; i++) {
        if (w->na == FOCUS_TYPES && !(sum[i] > sum[w->sa[FOCUS_TYPES - 1]] ||
                                      (sum[i] == sum[w->sa[FOCUS_TYPES - 1]] && type[i] < type[w->sa[FOCUS_TYPES - 1]])))
            continue;
        j = w->na < FOCUS_TYPES ? w->na++ : FOCUS_TYPES - 1;
        while (j > 0 && (sum[w->sa[j - 1]] < sum[i] || (sum[w->sa[j - 1]] == sum[i] && type[w->sa[j - 1]] > type[i]))) {
            w->sa[j] = w->sa[j - 1];
            j--;
        }
        w->sa[j] = (uint16_t)i;
    }
    for (j = 0; j < w->na; j++) w->sa[j] = type[w->sa[j]];
}

/* 1 when an enemy of type t enters the side's stay-or-go: the side outruns it -- its fight-content speed is below
   the side's slowest member's, and a structure's 0 always is --, or some type of the side hurts it (a pair rate
   above 0, impai_fight_rate: the predictor's own rule, anti-air slots for a flyer, waterweapons for the
   submerged). WQ_NONE, a type past the content, and no content or coefficients at all enter: with nothing to
   test, everything is weighed, as before the test. d->sub stands for a member never identified, as in
   side_contact. MEMO: the verdict on a type the speed test does not settle is kept in w->memo, which holds the
   picture's ETYPES enemy mobile types and the substitute; a type past it is tested again. BOUND: at most
   FOCUS_TYPES rate calls a test. */
static int member_counts(const MDEC* d, MWEIGH* w, uint16_t t)
{
    const IMPAI_FTYPE* f;
    float r;
    int32_t range;
    int k, hurt = 0;
    if (t == WQ_NONE || !fc_type(d, t) || !d->in->fit) return 1;
    f = &d->in->fc->t[t];
    if (!(f->speed > 0) || f->speed < w->speed) return 1;
    for (k = 0; k < w->nmemo; k++)
        if (w->memo[k].type == t) return w->memo[k].counts;
    for (k = 0; k < w->na && !hurt; k++)
        hurt = impai_fight_rate(d->in->fc, d->in->fit, w->sa[k], t, &r, &range) == 0 && r > 0.0f;
    if (w->nmemo < WEIGH_MEMO) {
        w->memo[w->nmemo].type = t;
        w->memo[w->nmemo].counts = (uint8_t)hurt;
        w->nmemo++;
    }
    return hurt;
}

/* the type a contact member is weighed as: its own, d->sub for one never identified */
static uint16_t member_type(const MDEC* d, const MENEMY* e) { return e->type != WQ_NONE ? e->type : d->sub; }

/* 1 when contact c has a member that enters the side's stay-or-go */
static int contact_counts(const MDEC* d, int c, MWEIGH* w)
{
    int16_t e;
    for (e = d->ct[c].first; e >= 0; e = d->en[e].next)
        if (member_counts(d, w, member_type(d, &d->en[e]))) return 1;
    return 0;
}

/* side_contact restricted to the members that enter the side's stay-or-go, with the defences near the contact
   that are not its members, which are structures and so always enter */
static void side_contact_counts(const MDEC* d, int c, MWEIGH* w, SIDEIN* out)
{
    int16_t e;
    memset(out, 0, sizeof *out);
    for (e = d->ct[c].first; e >= 0; e = d->en[e].next) {
        const uint16_t t = member_type(d, &d->en[e]);
        if (member_counts(d, w, t)) side_add(out, t, 65535);
    }
    side_defences(d, out, d->ct[c].x, d->ct[c].z, c);
}

/* contact_nearest over the members that enter the side's stay-or-go; -1 for none */
static int16_t counting_nearest(const MDEC* d, int c, MWEIGH* w, int32_t x, int32_t z)
{
    uint32_t best = 0xFFFFFFFFu;
    int16_t e, at = -1;
    for (e = d->ct[c].first; e >= 0; e = d->en[e].next) {
        const uint32_t y = dist(x, z, d->en[e].x, d->en[e].z);
        if (y < best && member_counts(d, w, member_type(d, &d->en[e]))) { best = y; at = e; }
    }
    return at;
}

/* the distance from a squad's centroid to a contact's nearest member */
static uint32_t to_contact(const MDEC* d, int s, int c)
{
    const int16_t e = contact_nearest(d, c, d->sq[s].x, d->sq[s].z);
    return e >= 0 ? dist(d->sq[s].x, d->sq[s].z, d->en[e].x, d->en[e].z) : 0xFFFFFFFFu;
}

/* THE FRONT GAP of squad s to the point (x, z): its member nearest the point's distance from it, held to
   INT32_MAX (a squad of no member is that far); the point stands for the other side's front (impai_fight.c,
   E1). Bounded by the army's census. */
static int32_t squad_gap(const MDEC* d, int s, int32_t x, int32_t z)
{
    uint32_t best = 0x7FFFFFFFu;
    int k;
    for (k = 0; k < d->narmy; k++)
        if (d->army[k].sq == s) {
            const uint32_t y = dist(d->army[k].x, d->army[k].z, x, z);
            if (y < best) best = y;
        }
    return (int32_t)best;
}

/* ---- keeping to the layer: every point a member is sent to, tested against the reach labels ---- */


/* 1 when a unit of `type` at (ux, uz) px can travel to (x, z): the labels of its class at the two blocks are
   equal. No test, 1, for a VTOL, a class the level has no labels for, or a unit on a block of label 0. */
static int unit_reaches(const MDEC* d, unsigned type, int32_t ux, int32_t uz, int32_t x, int32_t z)
{
    const IMPAI_TINFO* t;
    int a;
    if (!d->in->reach || type >= d->in->nti) return 1;
    t = &d->in->ti[type];
    if ((t->flags & IMPAI_TF_VTOL) || (a = impai_reach_at(d->in->reach, t->mclass, ux >> 5, uz >> 5)) <= 0) return 1;
    return impai_reach_at(d->in->reach, t->mclass, x >> 5, z >> 5) == a;
}

/* THE SUBSTITUTE POINT for a unit of `type` at (ux, uz) sent to (*x, *z): 1 with the point unchanged when the unit
   reaches it; else the centre of the block nearest the point, in ring order within SUB_BLOCKS rings, that holds
   the unit's own component (impai_reach_near), 1; 0 when there is none. Keyed by (class, label, the point's
   block) and cached, found or not, so a squad sent to one point costs one spiral a class. BOUND: at most
   SUB_CACHE spirals a decision, each at most (2 SUB_BLOCKS + 1)^2 = 4225 label reads; with the cache full and the
   key not in it the answer is -1, UNDECIDED, never 0: a capacity says nothing about the map, and THE ARRIVAL
   reads 0 as "no point to travel to, arrived".
   RESIDUAL, no bound on who is left undecided: the cache fills in the decision's order -- the commander's moves
   (commander, flee); every squad's task (tasks: form_attack's arrival, scout_step's arrival and its starts,
   retreat_home's and release_arrived's homes); scouting (a new scout's starts, and THE BLIND SPOT up to half the
   cache, sees_area); every squad's orders. tasks and orders each walk the squads round-robin from next_squad, so
   within one of them the squad read first changes; but an ATTACK's points are first asked in orders, behind every
   read of tasks and scouting in every decision, and neither the commander nor scouting walks the rotation. While
   the reads ahead of a squad fill the cache each decision, its arrival stays undecided and its members that need a
   substitute get no move, for as long as that lasts. */
static int point_for(MDEC* d, unsigned type, int32_t ux, int32_t uz, int32_t* x, int32_t* z)
{
    const IMPAI_REACH* r = d->in->reach;
    unsigned cls;
    int label, bx, bz, k, ox, oz;
    MSUB* m;
    if (unit_reaches(d, type, ux, uz, *x, *z)) return 1;
    cls = d->in->ti[type].mclass;
    label = impai_reach_at(r, cls, ux >> 5, uz >> 5);
    bx = *x >> 5;
    bz = *z >> 5;
    for (k = 0; k < d->nsub_pt; k++) {
        m = &d->sub_pt[k];
        if (m->cls == cls && m->label == label && m->bx == bx && m->bz == bz) break;
    }
    if (k == d->nsub_pt) {
        if (d->nsub_pt >= SUB_CACHE) return -1;
        m = &d->sub_pt[d->nsub_pt++];
        m->cls = (uint8_t)cls;
        m->label = (uint16_t)label;
        m->bx = (int16_t)bx;
        m->bz = (int16_t)bz;
        m->found = (uint8_t)impai_reach_near(r, cls, (uint16_t)label, bx, bz, SUB_BLOCKS, &ox, &oz);
        m->sx = (int16_t)(m->found ? ox : 0);
        m->sz = (int16_t)(m->found ? oz : 0);
    }
    m = &d->sub_pt[k];
    if (!m->found) return 0;
    *x = m->sx * 32 + 16;
    *z = m->sz * 32 + 16;
    return 1;
}

/* the point of the k-th member of a squad travelling to (x, z): a 5 x 5 grid SPREAD_PX apart, HELD TO THE MAP --
   the order check refuses a point off it (worldq.h, wq_cmd_formed), and a refused move still costs its root and
   its action; a VTOL's reach test passes any point (unit_reaches), so near an edge a member's point past it
   would be refused at every decision */
static void spread(const MDEC* d, int k, int32_t* x, int32_t* z)
{
    *x += ((k % 5) - 2) * SPREAD_PX;
    *z += (((k / 5) % 5) - 2) * SPREAD_PX;
    *x = *x < 0 ? 0 : *x >= d->mw ? d->mw - 1 : *x;
    *z = *z < 0 ? 0 : *z >= d->mh ? d->mh - 1 : *z;
}

/* the n-th member u's spread point about (x, z) when it reaches it (unit_reaches), else the point itself, which
   move_to substitutes (point_for) */
static void spread_point(const MDEC* d, const MUNIT* u, int n, int32_t x, int32_t z, int32_t* px, int32_t* pz)
{
    *px = x;
    *pz = z;
    spread(d, n, px, pz);
    if (unit_reaches(d, u->type, u->x, u->z, *px, *pz)) return;
    *px = x;
    *pz = z;
}

/* 1 when army unit u standing at (x, z) would touch a factory's footprint (MDEC.yard) or a kept way out of the
   economy's (IMPAI_BRAIN.way, impai_build.c THE WAY OUT), each grown by u's own half-size, its type's larger side
   held to 0..64 cells as data: travel's yard rule (travel_point). The ways are recorded data: at most IMPAI_WAYS of
   IMPAI_WAY_RECTS int16 cell rectangles, so every bound is an int32 of px. BOUND: YARDS_MAX + IMPAI_WAYS x
   IMPAI_WAY_RECTS rectangle tests. */
static int on_yard(const MDEC* d, const MUNIT* u, int32_t x, int32_t z)
{
    const IMPAI_TINFO* t = &d->in->ti[u->type];
    const IMPAI_BRAIN* b = d->in->brain;
    const int32_t f = t->fx > t->fz ? t->fx : t->fz, h = (f < 0 ? 0 : f > 64 ? 64 : f) * 8;
    int k, i;
    for (k = 0; k < d->nyard; k++)
        if (x >= d->yard[k].x0 - h && x < d->yard[k].x1 + h && z >= d->yard[k].z0 - h && z < d->yard[k].z1 + h)
            return 1;
    for (k = 0; b && k < b->nway && k < IMPAI_WAYS; k++)
        for (i = 0; i < b->way[k].n && i < IMPAI_WAY_RECTS; i++) {
            const int16_t* r = b->way[k].r[i];
            if (x >= r[0] * 16 - h && x < (r[2] + 1) * 16 + h && z >= r[1] * 16 - h && z < (r[3] + 1) * 16 + h)
                return 1;
        }
    return 0;
}

/* the point travel gives u, the n-th member of a squad sent to (x, z): its spread point (spread_point), and THE
   YARD RULE: where that point would have u touch a factory's footprint or a kept way out (on_yard), the next of the
   25 spread points in order that u reaches and at which it touches none; with none, the spread point as it is.
   WHY: a member stands where travel sends it, and one on a yard or its way holds the factory's next product as a
   builder does (impai_brain.c, THE YARD, which moves the economy's builders, not the army). MEASURED 2026-11-14 on
   Pincushion (bar-eota-pincushion-ac-1): an army unit with a move at its head stood on an ARMVP's exit rows, inside
   its footprint, at every read from GameTime 16 000 to 80 000; the 3 x 3 constructor finished there had two of the
   exit's four columns left and never left, and the plant built nothing more.
   The arrival reads the same point (arrived), so a squad arrives where it is sent. BOUND: at most 25 on_yard tests
   a member. */
static void travel_point(const MDEC* d, const MUNIT* u, int n, int32_t x, int32_t z, int32_t* px, int32_t* pz)
{
    int k;
    spread_point(d, u, n, x, z, px, pz);
    if (!on_yard(d, u, *px, *pz)) return;
    for (k = 1; k < 25; k++) {
        int32_t sx = x, sz = z;
        spread(d, n + k, &sx, &sz);
        if (on_yard(d, u, sx, sz) || !unit_reaches(d, u->type, u->x, u->z, sx, sz)) continue;
        *px = sx;
        *pz = sz;
        return;
    }
}

/* THE HOME POINT of army unit u, which point_for answered 0 for at the rally point -- no block of its class's
   component within SUB_BLOCKS of it, as a ship whose rally is ashore: the block of that component nearest the rally
   point, in ring order within HOME_BLOCKS rings (impai_reach_near), its centre into (*x, *z), 1; 0 when there is
   none within them; -1, UNDECIDED, when the decision's HOME_SPIRALS searches are spent on other keys. point_for's
   0 means the level has labels for u's class and u stands on a labelled block, so the key, (class, label), is
   u's own; the rally point is the decision's one. Cached, found or not, so a squad costs one search a class. A
   unit within HOME_BLOCKS of the rally has its own block within the rings, so it always has one. BOUND: at most
   HOME_SPIRALS searches a decision, each at most (2 HOME_BLOCKS + 1)^2 = 148 225 label reads. */
static int home_point(MDEC* d, const MUNIT* u, int32_t* x, int32_t* z)
{
    const IMPAI_REACH* r = d->in->reach;
    const unsigned cls = d->in->ti[u->type].mclass;
    const int label = impai_reach_at(r, cls, u->x >> 5, u->z >> 5);
    MSUB* m;
    int k, ox, oz;
    for (k = 0; k < d->nhome_pt; k++)
        if (d->home_pt[k].cls == cls && d->home_pt[k].label == label) break;
    if (k == d->nhome_pt) {
        if (d->nhome_pt >= HOME_SPIRALS) return -1;
        m = &d->home_pt[d->nhome_pt++];
        m->cls = (uint8_t)cls;
        m->label = (uint16_t)label;
        m->bx = (int16_t)(d->rx >> 5);
        m->bz = (int16_t)(d->rz >> 5);
        m->found = (uint8_t)impai_reach_near(r, cls, (uint16_t)label, m->bx, m->bz, HOME_BLOCKS, &ox, &oz);
        m->sx = (int16_t)(m->found ? ox : 0);
        m->sz = (int16_t)(m->found ? oz : 0);
    }
    m = &d->home_pt[k];
    if (!m->found) return 0;
    *x = m->sx * 32 + 16;
    *z = m->sz * 32 + 16;
    return 1;
}

/* THE POINT HOME of army unit u, the n-th member of a squad sent home: the point travel gives it about the rally
   point and its substitute (travel_point, point_for); where there is neither, the point travel gives it about its
   HOME POINT (home_point), which u reaches -- the home point holds u's own label, and travel_point keeps to points
   u reaches. 1 with the point in (*px, *pz); 0 when u has no home point either: it is stopped where it stands
   (travel_home); -1, UNDECIDED, a cache spent (point_for, home_point). FORM and RETREAT travel to it
   (travel_home), and THE RETREAT HOME and THE RETREAT RELEASES ON ARRIVAL measure a member against it, so a squad
   is home where it is sent. */
static int point_home(MDEC* d, const MUNIT* u, int n, int32_t* px, int32_t* pz)
{
    int32_t hx, hz;
    int p;
    travel_point(d, u, n, d->rx, d->rz, px, pz);
    if ((p = point_for(d, u->type, u->x, u->z, px, pz)) != 0) return p;
    if ((p = home_point(d, u, &hx, &hz)) <= 0) return p;
    travel_point(d, u, n, hx, hz, px, pz);
    return 1;
}

/* THE ARRIVAL of squad s sent to (x, z). A member has arrived when it stands within `r` px of the point travel
   gives it -- its spread point, or the point or the substitute move_to gives it (point_for), cleared of a shore
   commander's reach (com_clear) -- or when travel gives it none, no substitute or no clear point. Each member is held to the point it is actually sent to, so a squad whose members stop at substitutes
   off the point (a sea squad at a coast target) has arrived where they stop. The members are counted in travel's
   order, so the spread points are travel's. Into *at the arrived members' value and *total the squad's, each
   summed in the members' order; returns 1 when every member has arrived, 0 when one has not, and -1, UNDECIDED,
   when point_for could not answer for a member, for its point or for its clearance's (its cache full): that member
   counts as not arrived. INVARIANT,
   an ordering: a capacity never decides an arrival, so a squad whose substitutes a full cache hides neither ends
   nor starts a wave on it. On Red Triangle a sea squad flipped FORM to ATTACK and back 52 times without moving,
   each flip a wave, while its members stood 1 000 px and more off their goal (MEASURED 2026-11-14, the closing
   run; the cache's part [INFERRED] from the arrival read late in the decision as 0, the same key early as a
   point). COST: point_for's, whose cache travel then reads. */
static int squad_coms(const MDEC* d, int s, int16_t* com);
static int com_clear(MDEC* d, const MUNIT* u, const int16_t* com, int nc, int32_t* x, int32_t* z);
static int arrived(MDEC* d, int s, int32_t x, int32_t z, uint32_t r, float* at, float* total)
{
    int16_t com[STAND_COMS];
    const int nc = squad_coms(d, s, com);
    int k, n = 0, all = 1, undecided = 0;
    *at = *total = 0.0f;
    for (k = 0; k < d->narmy; k++) {
        const MUNIT* u = &d->army[k];
        int32_t px, pz;
        if (u->sq != s) continue;
        *total += u->value;
        travel_point(d, u, n++, x, z, &px, &pz);
        int p = point_for(d, u->type, u->x, u->z, &px, &pz);
        if (p > 0 && nc) p = com_clear(d, u, com, nc, &px, &pz);
        if (p < 0) {
            undecided = 1;
            all = 0;
        } else if (!p || dist(u->x, u->z, px, pz) <= r) *at += u->value;
        else all = 0;
    }
    return undecided ? -1 : all;
}

/* 1 when ATTACK squad s has arrived at (x, z): members holding at least half its value within ARRIVE_PX of the
   points they are sent to (arrived), so a straggler the engine cannot bring up does not hold the wave there; 0
   when not; -1 when arrived could not decide, which every caller reads as "go on as it is": an ATTACK keeps its
   goal, a FORM squad forms no wave. Every caller tests the point the squad stores, its goal's block centre (THE
   GOAL'S POINT, goal_point), so the decision that forms a wave and every later one read one predicate at one
   point. */
static int attack_arrived(MDEC* d, int s, int32_t x, int32_t z)
{
    float at, total;
    if (arrived(d, s, x, z, ARRIVE_PX, &at, &total) < 0) return -1;
    return 2.0f * at >= total;
}

/* THE GOAL'S TARGET: ATTACK squad k goes for `slot`, and its flags record whether the seat holds a structure's
   row for it. A structure's row stays, a ghost, until the seat sees it gone; a mobile's goes when it leaves sight
   and radar. So only a structure target's absence proves it destroyed, which THE RESET (tasks) reads. */
static void aim(MDEC* d, int k, uint16_t slot)
{
    IMPAI_SQUAD* q = &d->st->sq[k];
    int i;
    q->target = slot;
    q->flags = 0;
    for (i = 0; i < d->nen; i++)
        if (d->en[i].slot == slot) {
            q->flags = (uint8_t)!d->en[i].mobile;
            break;
        }
}

/* THE GOAL'S POINT: (x, z) px as a squad stores it, its 32-px block's centre (IMPAI_SQUAD.tx, tz) */
static int32_t goal_point(int32_t x) { return (x >> 5) * 32 + 16; }

/* THE REACH TABLE of one squad test: whether class `cls`'s component `label` has a block within the test's
   radius of its point, NEAR_KEYS of them computed (squad_reaches) */
typedef struct NEARKEY { uint16_t label; uint8_t cls, ok; } NEARKEY;

/* 1 when at least half of squad s's value can come within range of (x, z): a member reaches by its class's label,
   or by a block of its own component within min(the squad's range, RANGE_MAX) / 32 blocks of the point
   (impai_reach_near), so a sea wave goes for a coast target it can shell. A member with no test (unit_reaches)
   reaches. BOUND: NEAR_KEYS (class, label) pairs are computed, each at most (2 RANGE_MAX / 32 + 1)^2 label reads;
   a member past them counts as not reaching. */
static int squad_reaches(const MDEC* d, int s, int32_t x, int32_t z)
{
    const IMPAI_REACH* r = d->in->reach;
    const int radius = range_held(d->sq[s].range) / 32;
    NEARKEY key[NEAR_KEYS];
    float total = 0.0f, near = 0.0f;
    int k, j, nkey = 0, ox, oz;
    for (k = 0; k < d->narmy; k++) {
        const MUNIT* u = &d->army[k];
        unsigned cls;
        int label;
        if (u->sq != s) continue;
        total += u->value;
        if (unit_reaches(d, u->type, u->x, u->z, x, z)) {
            near += u->value;
            continue;
        }
        cls = d->in->ti[u->type].mclass;
        label = impai_reach_at(r, cls, u->x >> 5, u->z >> 5);
        for (j = 0; j < nkey && !(key[j].cls == cls && key[j].label == label); j++) {}
        if (j == nkey) {
            if (nkey >= NEAR_KEYS) continue;
            key[nkey].cls = (uint8_t)cls;
            key[nkey].label = (uint16_t)label;
            key[nkey].ok = (uint8_t)impai_reach_near(r, cls, (uint16_t)label, x >> 5, z >> 5, radius, &ox, &oz);
            nkey++;
        }
        if (key[j].ok) near += u->value;
    }
    return 2.0f * near >= total;
}

static int32_t com_reach(const MDEC* d, unsigned t);
static int outranges(int32_t own, int32_t r);
static int32_t ground_reach(const MDEC* d, unsigned t);
static int hurts_type(const MDEC* d, unsigned a, unsigned b);

/* 1 when every member of squad s stands off an armed enemy commander of `type` (THE SHORE COMMANDER, stand_off's
   own test of a member: its ground reach outranges com_reach and the fight content gives it a rate on the type); 0
   for a squad with none */
static int squad_stands_off(const MDEC* d, unsigned type, int s)
{
    int k, n = 0;
    for (k = 0; k < d->narmy; k++) {
        const MUNIT* u = &d->army[k];
        if (u->sq != s) continue;
        if (!outranges(ground_reach(d, u->type), com_reach(d, type)) || !hurts_type(d, u->type, type)) return 0;
        n++;
    }
    return n > 0;
}

/* contact_closes for one contact member m; *stood set when m is a commander THE SHORE COMMANDER holds out of reach */
static int member_closes(const MDEC* d, const MENEMY* m, int s, int* stood)
{
    const IMPAI_REACH* r = d->in->reach;
    const unsigned type = m->type != WQ_NONE ? m->type : d->sub;
    const IMPAI_VIEW* v = d->in->view;
    uint32_t best = 0xFFFFFFFFu;
    int32_t mx = m->x, mz = m->z;
    int k, label, ox, oz;
    unsigned cls;
    *stood = 0;
    if (!r || type == WQ_NONE || type >= d->in->nti || (d->in->ti[type].flags & IMPAI_TF_VTOL)) return 1;
    cls = d->in->ti[type].mclass;
    if ((label = impai_reach_at(r, cls, m->x >> 5, m->z >> 5)) <= 0) return 1;
    for (k = 0; k < d->narmy; k++)
        if (d->army[k].sq == s) {
            const uint32_t y = dist(d->army[k].x, d->army[k].z, m->x, m->z);
            if (y < best) { best = y; mx = d->army[k].x; mz = d->army[k].z; }
        }
    if (impai_reach_at(r, cls, mx >> 5, mz >> 5) == label) return 1;
    if (m->type != WQ_NONE && m->armed && d->in->ti[type].cat == IMPAI_C_COMMANDER &&
        d->st->sq[s].task == IMPAI_SQ_ATTACK && squad_stands_off(d, type, s)) {
        *stood = 1;
        return 0;
    }
    return impai_reach_near(r, cls, (uint16_t)label, mx >> 5, mz >> 5,
                            range_held(v && v->threat && type < (unsigned)v->ntypes ? v->threat[type].range : 0) / 32,
                            &ox, &oz);
}

/* 1 when contact member e can come within range of squad s: its type (d->sub for one never identified) reaches,
   by its class's label or within min(its threat range, RANGE_MAX) of a block of its own component, the block of
   s's member nearest it. No test, 1, for no type, a VTOL, or a class with no labels. THE SHORE COMMANDER: an
   armed enemy commander that cannot walk to that block does not close on an ATTACK squad EVERY member of which
   stands it off (squad_stands_off: the stand-off holds each such member past the commander's reach of each block
   the commander can walk to), so the squad shells it from range rather than retreating home for it (the owner's
   decision, 2026-11-17); a squad with a member the stand-off does not hold -- a boat it does not outrange --
   reads the commander as closing. Then the contact closes when any other of its members does, each by the same
   test, so a unit beside the commander that can come to the squad is not hidden by it. BOUND: the contact's members,
   each one scan of the army and one impai_reach_near or squad_stands_off */
static int contact_closes(const MDEC* d, int16_t e, int s)
{
    const MENEMY* m = &d->en[e];
    int16_t k;
    int stood, other;
    if (member_closes(d, m, s, &stood)) return 1;
    if (!stood || !m->contact) return 0;
    for (k = d->ct[m->contact - 1].first; k >= 0; k = d->en[k].next)
        if (k != e && member_closes(d, &d->en[k], s, &other)) return 1;
    return 0;
}

/* ---- 4. the squads' tasks ---- */

static int goal_failed(const MDEC* d, int s, int32_t x, int32_t z);
static void goal_to(MDEC* d, int s, int32_t x, int32_t z);

/* the enemy structure of most value within TARGET_PX of the estimate, seen or remembered, at no goal squad s's
   layer gave up (goal_failed); -1 none */
static int wave_target(const MDEC* d, int s)
{
    const int32_t ex = d->st->ebx * 32 + 16, ez = d->st->ebz * 32 + 16;
    int k, best = -1;
    for (k = 0; k < d->nen; k++) {
        const MENEMY* e = &d->en[k];
        if (e->mobile || dist(e->x, e->z, ex, ez) > TARGET_PX) continue;
        if ((best < 0 || e->value > d->en[best].value ||
             (e->value == d->en[best].value && e->slot < d->en[best].slot)) &&
            !goal_failed(d, s, e->x, e->z))
            best = k;
    }
    return best;
}

/* the seat still knows an enemy at the slot a task goes for */
static int target_known(const MDEC* d, uint16_t slot)
{
    int k;
    if (slot == WQ_NONE) return 0;
    for (k = 0; k < d->nen; k++) if (d->en[k].slot == slot) return 1;
    return 0;
}

/* THE SWEEP'S GOAL for squad s: of the IMPAI_SWEEP cells whose centre members holding at least half the squad's
   value reach, the one an army unit of the seat stood in least recently (IMPAI_MIL.swept), ties to the nearest
   (nx, nz), then to the lowest index; its centre into (*x, *z), 1, or 0 when there is none. A member reaches a
   centre as unit_reaches says: by its class's label at the two blocks, or with no test (a VTOL, a level with no
   labels, a member on a block of label 0) at every centre. The members' (class, label) pairs are gathered once,
   at most NEAR_KEYS of them, and a member past them reaches no centre. INVARIANT: squad_reaches holds at the goal
   by construction -- it counts every member counted here, by the same test, first, and both sum the members'
   values in the members' order, so its sum is never the smaller (round-to-nearest is monotone) -- and the goal
   needs no second test. So a mixed squad goes where its army goes, not where its first member alone goes.
   BOUND: IMPAI_SWEEP cells, each at most NEAR_KEYS label reads and the squad's members. */
static int sweep_goal(const MDEC* d, int s, int32_t nx, int32_t nz, int32_t* x, int32_t* z)
{
    const IMPAI_REACH* r = d->in->reach;
    enum { KEY_ALWAYS = 0xFE, KEY_NONE = 0xFF };
    int16_t mem[IMPAI_ARMY_MAX];
    uint8_t mkey[IMPAI_ARMY_MAX], ok[NEAR_KEYS];
    NEARKEY key[NEAR_KEYS];
    float total = 0.0f;
    uint32_t bd = 0;
    int k, j, c, nm = 0, nkey = 0, best = -1;
    for (k = 0; k < d->narmy; k++) {
        const MUNIT* u = &d->army[k];
        const IMPAI_TINFO* t = &d->in->ti[u->type];
        int label;
        if (u->sq != s) continue;
        total += u->value;
        mem[nm] = (int16_t)k;
        if (!r || (t->flags & IMPAI_TF_VTOL) || (label = impai_reach_at(r, t->mclass, u->x >> 5, u->z >> 5)) <= 0) {
            mkey[nm++] = KEY_ALWAYS;
            continue;
        }
        for (j = 0; j < nkey && !(key[j].cls == t->mclass && key[j].label == label); j++) {}
        if (j == nkey && nkey < NEAR_KEYS) {
            key[nkey].cls = (uint8_t)t->mclass;
            key[nkey].label = (uint16_t)label;
            nkey++;
        }
        mkey[nm++] = (uint8_t)(j < nkey ? j : KEY_NONE);
    }
    for (c = 0; c < IMPAI_SWEEP; c++) {
        int32_t cx, cz;
        uint32_t y;
        float at = 0.0f;
        if (best >= 0 && d->st->swept[c] > d->st->swept[best]) continue;
        sweep_centre(d, c, &cx, &cz);
        y = dist(cx, cz, nx, nz);
        if (best >= 0 && d->st->swept[c] == d->st->swept[best] && y >= bd) continue;
        for (j = 0; j < nkey; j++) ok[j] = (uint8_t)(impai_reach_at(r, key[j].cls, cx >> 5, cz >> 5) == key[j].label);
        for (k = 0; k < nm; k++)
            if (mkey[k] == KEY_ALWAYS || (mkey[k] != KEY_NONE && ok[mkey[k]])) at += d->army[mem[k]].value;
        if (!(2.0f * at >= total)) continue;
        best = c;
        bd = y;
    }
    if (best < 0) return 0;
    sweep_centre(d, best, x, z);
    return 1;
}

/* THE WAVE'S GOAL, chosen when a wave forms (form_attack), again at each decision for each ATTACK squad (tasks),
   and when an ATTACK has arrived with nothing to attack (move_on): the first of these that holds and that the
   squad reaches (squad_reaches, so no land wave goes across a strait and a sea wave goes for a coast target it can
   shell), at most three reach tests and the sweep's own:
   1. an enemy commander the seat sees now, the nearest the squad: its block, its slot;
   2. a foe's commander remembered (IMPAI_MIL.foe), last seen within IMPAI_FOE_FRESH ticks in a sweep cell no army
      unit of the seat has stood in since: the nearest the squad, its block, no slot. Never the seat's own or an
      ally's entry, which the memory never writes but a recorded table may hold;
   3. an enemy factory the seat knows, seen now or a ghost (an en[] row, as target_known reads them), the nearest
      the squad, ties to the lower row: its block, its slot (THE PLANTS, below);
   4. the enemy structure of most value within TARGET_PX of the estimate, seen or remembered (wave_target);
   5. the sweep (sweep_goal) for the squad, ties to the nearest the estimate (the squad's centroid with none), so
      with nothing known it starts at the enemy's start position and spreads out from it.
   Steps 1 to 4 pass over a goal the squad's layer gave up (goal_failed, THE GOAL'S PROGRESS) and take the next
   nearest; the sweep passes over one by its stamp.
   THE COMMANDER COMES FIRST because it is the win condition of a commander-death game: nothing else ends one, and
   a wave that razes structures leaves the commander to rebuild them. THE PLANTS COME NEXT because a plant is where
   the enemy's army comes from, and the estimate, a value-weighted centre of the enemy's structures, is pulled
   towards the outlying ones: on Trout Farm the waves went for (6128, 2416) and then (5360, 4240) while the stock
   AI's base stood on the far side, and its army of 17 killed the commander at home (MEASURED 2026-11-14, the
   recording's s_mil, the loss at GameTime 38 434). NO CHEATING: 1 reads rows the seat sees now, 2 the seat's own
   memory of them, 3 and 4 its rows and ghosts, 5 its own army's positions. 1 with the goal in (*x, *z) and
   *target, or 0 with none, the outputs untouched. BOUNDS: en[] below nen, every en[] type below nti (picture),
   foe[] below WQ_SEATS, swept[] below IMPAI_SWEEP; at most four reach tests and the sweep's own. 0 means no cell
   holds members worth half the squad on one component; the caller keeps the point it had, and an ATTACK that
   arrives there moves on or goes back to FORM (move_on). */
static int wave_goal(const MDEC* d, int s, int32_t* x, int32_t* z, uint16_t* target)
{
    const IMPAI_VIEW* v = d->in->view;
    const int est = d->st->ebx != IMPAI_NO_ANCHOR;
    const int32_t ex = est ? d->st->ebx * 32 + 16 : d->sq[s].x, ez = est ? d->st->ebz * 32 + 16 : d->sq[s].z;
    int32_t gx, gz;
    uint32_t bd = 0;
    int k, best = -1;
    for (k = 0; k < d->nen; k++) {
        const MENEMY* e = &d->en[k];
        uint32_t y;
        if (!e->now || e->type == WQ_NONE || d->in->ti[e->type].cat != IMPAI_C_COMMANDER) continue;
        y = dist(e->x, e->z, d->sq[s].x, d->sq[s].z);
        if ((best < 0 || y < bd) && !goal_failed(d, s, e->x, e->z)) { best = k; bd = y; }
    }
    if (best >= 0 && squad_reaches(d, s, d->en[best].x, d->en[best].z)) {
        *x = d->en[best].x;
        *z = d->en[best].z;
        *target = d->en[best].slot;
        return 1;
    }
    best = -1;
    for (k = 0; k < WQ_SEATS; k++) {
        /* slot 0 holds no unit (the rows start at 1), so a zeroed memory remembers nothing */
        const IMPAI_FOE* f = &d->st->foe[k];
        const int32_t fx = f->bx * 32 + 16, fz = f->bz * 32 + 16;
        uint32_t y;
        if (f->slot == WQ_NONE || !f->slot || d->now < f->t || d->now - f->t > IMPAI_FOE_FRESH ||
            d->st->swept[sweep_cell(d, fx, fz)] > (f->t >> 6) || (v && (k == v->seat || ((v->allies >> k) & 1u))))
            continue;
        y = dist(fx, fz, d->sq[s].x, d->sq[s].z);
        if ((best < 0 || y < bd) && !goal_failed(d, s, fx, fz)) { best = k; bd = y; }
    }
    if (best >= 0 && squad_reaches(d, s, d->st->foe[best].bx * 32 + 16, d->st->foe[best].bz * 32 + 16)) {
        *x = d->st->foe[best].bx * 32 + 16;
        *z = d->st->foe[best].bz * 32 + 16;
        *target = (uint16_t)WQ_NONE;
        return 1;
    }
    best = -1;
    for (k = 0; k < d->nen; k++) {
        const MENEMY* e = &d->en[k];
        uint32_t y;
        if (e->mobile || e->type == WQ_NONE || d->in->ti[e->type].cat != IMPAI_C_FACTORY) continue;
        y = dist(e->x, e->z, d->sq[s].x, d->sq[s].z);
        if ((best < 0 || y < bd) && !goal_failed(d, s, e->x, e->z)) { best = k; bd = y; }
    }
    if (best >= 0 && squad_reaches(d, s, d->en[best].x, d->en[best].z)) {
        *x = d->en[best].x;
        *z = d->en[best].z;
        *target = d->en[best].slot;
        return 1;
    }
    if (est && (k = wave_target(d, s)) >= 0 && squad_reaches(d, s, d->en[k].x, d->en[k].z)) {
        *x = d->en[k].x;
        *z = d->en[k].z;
        *target = d->en[k].slot;
        return 1;
    }
    if (!sweep_goal(d, s, ex, ez, &gx, &gz)) return 0;
    *x = gx;
    *z = gz;
    *target = (uint16_t)WQ_NONE;
    return 1;
}

/* THE WAVE: a FORM squad of layer L worth (wave_value + waves[L]) v[L] -- v[L] the median value of layer L's army
   units, waves[L] the layer's waves since its last wave destroyed its target --, with a goal it has not arrived at
   (wave_goal; attack_arrived 0, undecided forming none), goes when it is predicted to win, past attack_margin,
   against every enemy mobile seen now that enters its stay-or-go (`w`, THE STAY-OR-GO) and the defences near the
   goal. Each new wave of a layer is one median unit of that layer bigger, and THE RESET (tasks) starts the layer
   over when its wave destroys its target. INVARIANT, a bound: a wave of layer L changes no other layer's
   threshold, so no layer's waves hold another layer's army at home. WHY: with one count and one median for every
   layer, on Red Triangle 52 sea waves raised the land threshold to 67 median units, a median the submarines
   pulled up, and a land FORM squad of 24 sat at home while the enemy rebuilt its plants (MEASURED 2026-11-14, the
   closing run's ac-1). THE FINISH'S WAVE: in THE DRY HUNT a wave of any layer but land goes at (1 + waves[L])
   v[L], the prediction still deciding, so the few water-weapon units one sea plant makes in the finish
   (impai_econ.c, army_menu) go as soon as they would win and each next one is still a median unit bigger; the
   land layer keeps wave_value, having nothing it can reach. WHY: one ARMSY made an ARMSUB each 3 300 ticks or so
   (MEASURED 2026-11-15, bar-nota-troutfarm-aa-2), so eight median units took past 26 000 of the game's ticks.
   Such a wave is outside THE ATTENTION (finish_exempt). THE ISLAND'S WAVE: on THE ISLAND (island) the same size,
   for the same reason -- the land army has nothing it can reach --, but inside THE ATTENTION, since no land
   operation competes for it there. THE LEAD'S WAVE: while the seat is far ahead (lead) a wave
   of any layer goes at its base size, base v[L] -- wave_value, or 1 for the finish's --, the prediction still
   deciding, and adds nothing to waves[L], so the army converges on what is left whatever the layer's count, and a
   lead that ends leaves the count as it found it. WHY THE BASE AND NOT ONE UNIT: at one median unit a lead fed the
   army to the enemy as it was made, a unit a wave -- on bar-nota-lavamania-ca-1 at d665a00a 66 retreat decisions
   where bb11df10 made 22 (THE LEAD, its evidence) --, and the recall then brought home one unit while the layer's
   others stayed out (MDEC.coming). THE LEAD'S HOME FLOOR (wave_members): in the lead the wave leaves at home, of
   its FORM squad's members in the anchor box, what the home lacks of the enemy's raid memory -- its mobile memory
   less its commanders (lead, MDEC.raid_held) -- besides them, the rest of the home being its value (home_v) less
   theirs, and home_v losing the in-box members of each wave that leaves, so a second layer's wave in the same
   decision reads the home the first left; the members past it go
   to a free squad of the layer (split), which takes the wave, and the FORM squad keeps the rest. A wave whose
   movers are worth less than the base goes nowhere. INVARIANT, a bound: a wave in the lead leaves the home --
   every FORM, DEFEND and RETREAT unit in the anchor box and every tower there -- worth at least the enemy's
   raid memory, or with every member of the FORM squad in the box it had. WHY: the attention keeps nothing home
   in the lead, so each wave took the whole FORM squad and the home stood empty whenever the waves were out; out
   of the lead the attention's limit and the growing
   threshold keep the FORM squad home between waves, and the recall answers a threat. RESIDUAL: with no free
   squad the lead's wave waits; the members kept are the box's first in the army's order, not its strongest.
   THE WAVE'S COUNT: an ATTACK whose wave added to waves[L] carries IMPAI_SQUAD.counted -- set here, cleared when a
   squad takes a task of its own (become), carried into the ATTACK a squad merges into (merge) --, and only such an
   ATTACK gives its wave back when it comes home before its target falls (THE RECALL, THE FINISH'S END). INVARIANT:
   a lead's wave never takes from the count a wave that never added to it, and a counted one demoted at the lead's
   end gives its own back; an ATTACK that two counted waves made gives back one.
   BOUND: waves[L] is recorded data, held to 65 535 and read only as a float factor; a squad's
   layer is tested below TASIM_LAYERS before it indexes; the members once a pass, two passes and a split. */
static float wave_members(const MDEC* d, int s, uint8_t* go)
{
    float in_box = 0.0f, keep = 0.0f, moved = 0.0f;
    int k, floor_on;
    for (k = 0; k < d->narmy; k++)
        if (d->army[k].sq == s && in_anchor_box(d, d->army[k].x, d->army[k].z)) in_box += d->army[k].value;
    if (d->st->lead) keep = d->raid_held - (d->home_v - in_box);
    /* THE WAVE'S HOME GUARD: out of the lead a land wave leaves the home worth the plan's prod_home median land
       units -- THE HOME RESERVE's number, here in value --, by the lead's floor's rule: of the FORM squad's
       members in the anchor box, what the home (home_v) lacks of it besides them. A style with no reserve keeps
       nothing. The members that go must still be worth the wave's base size (form_attack), so a wave leaves
       later by what it leaves behind. WHY: a wave that takes the whole FORM squad takes the reserve with it, and
       the other seat's raids of one or two meet an empty home until the plant's next unit. MEASURED 2026-11-29,
       coarse simulator, the guard against none, both seats one style (128 games a style): RUSH's army alive at
       27 000 11 against 8.7 and its metal income 8.5 against 6.8, wins 34 : 32 (RUSH) and 40 : 36 (ECONOMY); a
       guard of 5 won 29 : 32 and 34 : 39. With THE HOME RESERVE past the rush and THE OPERATIONS ARE THE EYES
       (256 games a style): wins 85 : 61 and 78 : 66, RUSH's army alive at 27 000 12 against 8.9. */
    else if (d->st->sq[s].layer == TASIM_LAYER_LAND)
        keep = (float)d->plan->prod_home * d->v[TASIM_LAYER_LAND] - (d->home_v - in_box);
    floor_on = keep > 0.0f;
    for (k = 0; k < d->narmy; k++) {
        const MUNIT* u = &d->army[k];
        const int in = in_anchor_box(d, u->x, u->z);
        go[k] = 0;
        if (u->sq != s || (floor_on && in && !(in_box - u->value >= keep))) continue;
        go[k] = 1;
        moved += u->value;
        if (in) in_box -= u->value;
    }
    return moved;
}

/* squad s's figures (squads()) summed again from its members */
static void figures(MDEC* d, int s)
{
    MSQ* q = &d->sq[s];
    const int contact = q->contact;
    const uint8_t held = q->held;
    int k;
    memset(q, 0, sizeof *q);
    q->contact = contact;
    q->held = held;
    for (k = 0; k < d->narmy; k++) {
        const MUNIT* u = &d->army[k];
        if (u->sq != s) continue;
        q->n++;
        q->value += u->value;
        q->sx += u->x;
        q->sz += u->z;
        if (u->range > q->range) q->range = u->range;
        if (!q->speed || (u->speed > 0 && u->speed < q->speed)) q->speed = u->speed;
    }
    if (q->n) {
        q->x = (int32_t)(q->sx / q->n);
        q->z = (int32_t)(q->sz / q->n);
    }
    d->st->sq[s].n = (uint8_t)(q->n < 255 ? q->n : 255);
    d->st->sq[s].value = q->value;
}

/* the members of FORM squad s marked in `go` into a free squad of its layer, which holds FORM until become gives
   it the wave: that squad, -1 with none free (nothing moved) */
static int split(MDEC* d, int s, const uint8_t* go)
{
    int k, n;
    for (n = 0; n < IMPAI_SQUADS && d->st->sq[n].task != IMPAI_SQ_FREE; n++) {}
    if (n == IMPAI_SQUADS) return -1;
    d->st->sq[n] = d->st->sq[s];
    for (k = 0; k < d->narmy; k++)
        if (go[k]) join(d, &d->army[k], n);
    figures(d, s);
    figures(d, n);
    d->sq[n].contact = -1;
    return n;
}

/* THE GOAL'S SIDE, what a wave is predicted against before it leaves: every enemy mobile seen now that enters its
   stay-or-go (member_counts), wherever it stands, and every enemy structure the seat holds a row for -- seen now
   or remembered, armed or not -- within GOAL_SIDE_PX of the goal. INVARIANT, the wave's two tests weigh one side:
   at the goal THE STAY-OR-GO weighs the contact's members that enter it -- a base's contact holds its unarmed
   structures, a structure always entering, whose hp the wave's fire is spread over -- and the defences near it
   (side_contact_counts), so a wave goes only against what decides whether it stays. WHY: on
   bar-hota-plainspasses-ac-1 at 1001266a the waves left predicted to win against the armed structures near the
   goal and the mobiles seen at home -- 6 entries against 23 at GameTime 42 600 (m 0.121) -- and fell back at the
   base's contact against its laboratory, wind and solar plants, builders and defenders -- 12 entries against 13
   at 42 690 (m -0.448) --: 50 retreats in a game whose army reached 280 units against 61 at the cap, the enemy's
   commander never touched (MEASURED 2026-11-17, a diagnostic build logging each wave's and each retreat's
   sides). RESIDUALS: the contact floods IMPAI_CONTACT_PX at a time over what is seen, so a base spread past
   GOAL_SIDE_PX is weighed short here and can still turn a wave back; the enemy's mobiles at its base are weighed
   only once seen, the picture keeping no mobile it does not see now. The other way, this side can be the
   heavier, and a wave then waits where it would have won: the contact holds what is seen now, this side the
   remembered unarmed structures too, and a remembered row stays until its block is lit again (impai_know.c), so a
   structure destroyed out of sight is weighed here until the seat looks. A row whose type the fight content does not
   hold (no hp) is left out: the predictor refuses a side that holds it, and at the contact such a refusal takes
   no retreat either (tasks), so the two tests still agree. BOUND: the enemy rows, IMPAI_ENEMY_MAX, one
   member_counts each (memoized by type) */
#define GOAL_SIDE_PX (IMPAI_CONTACT_PX + NEAR_DEF_PX)
static void side_goal(const MDEC* d, MWEIGH* w, SIDEIN* b, int32_t tx, int32_t tz)
{
    int k;
    memset(b, 0, sizeof *b);
    for (k = 0; k < d->nen; k++) {
        const MENEMY* e = &d->en[k];
        const uint16_t t = member_type(d, e);
        if (e->now && e->mobile) {
            if (member_counts(d, w, t)) side_add(b, t, 65535);
        } else if (!e->mobile && fc_type(d, t) && d->in->fc->t[t].hp &&
                   dist(e->x, e->z, goal_point(tx), goal_point(tz)) <= GOAL_SIDE_PX)
            side_add(b, t, 65535);
    }
    /* THE COMMANDER AT THE GOAL: a foe's commander the seat has seen (IMPAI_MIL.foe) and does not see now is taken
       to stand where it was last seen, and joins the side when that block lies within GOAL_SIDE_PX of the goal, at
       its row's type while the row still names a commander and at the content's commander of most value
       otherwise. A commander seen now is an enemy row above and is not added twice. WHY: the goal is the enemy's
       plant or its commander's last block, and the commander stands within 1 000 px of its start 83-91 % of the
       time, so a wave weighed against the structures alone meets the commander there: 74-82 % of the ATTACK
       stints of a seat under 2.5 times the enemy's army value end in a retreat, 57-60 % of those within 800 px
       of the commander, and 46-49 % of what a wave loses on the enemy's side falls there (MEASURED 2026-11-30,
       coarse simulator, 128 games; the 12 engine games of runs/engine-long4: 73-88 %, 77-82 %, 49 %). With the
       commander weighed the wave leaves when it is predicted to beat it too, later and larger. MEASURED
       2026-11-30, coarse simulator, this rule against none, both seats one style, 256 games a style: a wave of
       14.5 units against 12.6, what it loses on the enemy's side per value it kills there 0.39 against 0.44;
       ECONOMY's army value alive at 27 000 1 977 against 1 817 and at 36 000 3 540 against 2 707 in the games
       still open, its metal income there 30.7 against 25.8, wins 70 : 79; RUSH's wave 13.5 against 12.1, 0.35
       against 0.45, its army value at 27 000 1 624 against 1 519, incomes level, wins 75 : 65. NO CHEATING: the memory is written
       from the seat's own line of sight (picture). RESIDUAL: a commander that walked off unseen is weighed at
       its last block until it is seen elsewhere, so a wave can wait for a commander that is not there; one never
       seen is not weighed. BOUND: WQ_SEATS foes, each the enemy rows once and at most the content's nti types;
       the row is read below nrows and its type below nti. */
    for (k = 0; k < WQ_SEATS; k++) {
        const IMPAI_VIEW* v = d->in->view;
        const IMPAI_FOE* f = &d->st->foe[k];
        unsigned t, i;
        int j;
        if (f->slot == WQ_NONE || !f->slot || !v || k == (int)v->seat || ((v->allies >> k) & 1u) ||
            f->slot >= v->nrows || d->now < f->t ||
            dist(f->bx * 32 + 16, f->bz * 32 + 16, goal_point(tx), goal_point(tz)) > GOAL_SIDE_PX)
            continue;
        for (j = 0; j < d->nen && !(d->en[j].slot == f->slot && d->en[j].now); j++) {}
        if (j < d->nen) continue;
        t = v->rows[f->slot].seat[v->seat].type;
        if (!(t < d->in->nti && d->in->ti[t].cat == IMPAI_C_COMMANDER))
            for (t = 0, i = 1; i < d->in->nti; i++)
                if (d->in->ti[i].cat == IMPAI_C_COMMANDER && (!t || value_of(&d->in->ti[i]) > value_of(&d->in->ti[t])))
                    t = i;
        if (t && fc_type(d, t) && d->in->fc->t[t].hp) side_add(b, (uint16_t)t, 65535);
    }
}

static void form_attack(MDEC* d, int s, MWEIGH* w)
{
    SIDEIN a, b;
    float m;
    int k, j, go_s = s;
    int32_t tx, tz;
    uint16_t t;
    uint8_t go[IMPAI_ARMY_MAX];
    const unsigned L = d->st->sq[s].layer;
    const float base = (d->st->dry || d->st->island) && L != TASIM_LAYER_LAND ? 1.0f : d->plan->wave_value;
    if (L >= TASIM_LAYERS || d->st->ebx == IMPAI_NO_ANCHOR || d->v[L] <= 0.0f ||
        d->sq[s].value < (base + (d->st->lead ? 0.0f : (float)d->st->waves[L])) * d->v[L] ||
        !wave_goal(d, s, &tx, &tz, &t) || attack_arrived(d, s, goal_point(tx), goal_point(tz)) != 0)
        return;
    if (wave_members(d, s, go) < base * d->v[L]) return;
    memset(&a, 0, sizeof a);
    for (k = 0; k < d->narmy; k++)
        if (go[k]) side_add(&a, d->army[k].type, hp_frac(&d->army[k]));
    side_goal(d, w, &b, tx, tz);
    if (predict(d, &a, &b, squad_gap(d, s, tx, tz), 1, 1, &m) < 0 ||
        !(m > d->plan->attack_margin))
        return;
    for (k = 0; k < d->narmy && (go[k] || d->army[k].sq != s); k++) {}
    if (k < d->narmy && (go_s = split(d, s, go)) < 0) return;
    /* past IMPAI_ATTACKS_MAX the wave reinforces an ATTACK squad of its layer (become); a wave all the same */
    if ((k = become(d, go_s, IMPAI_SQ_ATTACK, tx, tz, t)) < 0) {
        if (go_s != s) merge(d, go_s, s);
        return;
    }
    aim(d, k, d->st->sq[k].target);
    d->st->sq[k].value = d->sq[k].value;
    for (j = 0; j < d->narmy; j++)
        if (go[j] && in_anchor_box(d, d->army[j].x, d->army[j].z)) d->home_v -= d->army[j].value;
    if (!d->st->lead && d->st->waves[L] < 0xFFFF) {
        d->st->waves[L]++;
        d->st->sq[k].counted = 1;
    }
    d->st->wave_t = d->now;
    d->out->attacks++;
    d->out->waves[L]++;
}

/* THE MILITARY'S MAPS, built once a decision when a step first needs them -- the raid's target --, a radar contact
   never identified stamped as the decision's substitute (d->sub, which picture() records as IMPAI_MIL.radar_as):
   ONE THREAT MAP, the builders' rule (impai_build.c, whose maps take IMPAI_MIL.radar_as), so the raid and the
   builders read one picture of the threat. 1 built, 0 none to build */
static int mil_maps(MDEC* d)
{
    if (!d->maps_built) d->maps_built = d->in->view && impai_maps_build(d->in->view, &d->maps, d->sub) ? 1 : -1;
    return d->maps_built > 0;
}

/* THE RUSH'S RAIDS (the RUSH style, impai.h THE PLAN), while GameTime is below the plan's rush_t (rush_on), and THE
   PRODS past it (prods_on): together the raid rules (raid_rules), the owner's R1-R6 and P1-P3 (2026-11-24).
   - THE PACK (R1): a raid takes prod_min..prod_max of the land FORM squad's raiders and armed scouts, one pack of the
     types THE RUSH buys (impai_econ.c), moving at its slowest member's pace -- never more;
   - THE RAID'S TARGET (raid_pick): an enemy extractor -- seen, remembered or assumed (THE ASSUMED EXTRACTORS) --
     before an energy building or a geothermal, before a maker (R4: the economy, extractors first); among those the
     nearest the enemy base's estimate first (P1: the core, where the extractors certainly are), ties to the nearer
     the raid; and only one THE RAID'S ESTIMATE lets the pack take (R6). So where the core's defence is beyond the
     estimate the raid takes the outlying extractors round the base (P2), and a patch whose rebuild is due is assumed
     again and raided again (P3, IMPAI_REBUILD_T);
   - a target lies at least RUSH_COM_KEEP_PX from every enemy commander the seat's picture holds -- the raiders kill
     what cannot fight back and leave the commander, whose gun and D-gun end a raid of light units;
   - a target lies more than IMPAI_RAID_GRAVE_PX from every place the seat lost a raider at within
     IMPAI_RAID_GRAVE_T ticks while the graves close places (THE RAID'S GRAVES, THE GRAVES' ELSEWHERE,
     raid_closed), which counts as refused, so with every target closed the pack waits in FORM as it does with
     every target refused by the estimate;
   - TWO DIRECTIONS: the second raid squad's target lies at least RUSH_SPLIT_PX from the first's while one such
     target is known, so the defence answers two places at once;
   - THE FLANK: with no target known at all, the raid goes to THE FLANK POINT, the enemy base's estimate moved
     RUSH_FLANK_PX across the line from the anchor -- the side away from the other raid's point --, past the
     extractors round the base, which it then sees. With targets known and every one refused by the estimate no raid
     goes: the pack waits in FORM for the picture to change;
   - THE HELD TARGET and THE DIVE (raid_step, R2-R4): a raid is never predicted against what it meets. It keeps its
     target while the estimate holds it -- re-tested each decision until the raid stands within its range plus
     RAID_PUSH_PX of the target, where it pushes through untested (R2) -- and takes another only when the estimate
     turns against it (THE CHAIN), going back to FORM with none. Enemies that are not the target's defence are passed,
     not fought (R3): it fights a contact only where the contact holds the enemy's economy, its focus the economy
     (THE RAID'S TRADE). One caught short of the push by an armed enemy mobile dives for the nearest enemy resource
     building and holds it, the estimate untested (R4): it never retreats piecemeal;
   - THE CHAIN: a raid whose target is gone or whose point is reached with none takes the next target from where it
     stands (raid_next). Each target is one become, which starts the task's lifetime again, so a chain ends at its
     lifetime or with nothing left to take.
   Past rush_t the raid is THE PRODS' when the plan has them (prod_min), else ECONOMY's: no scouts, no keep, one target
   of least threat, home after it, predicted against what it meets.
   THE PRODS (the plan's prod_min, prod_max; RUSH's row): past the rush -- from the start in a style with no rush_t
   -- raids keep going all game under the rules above, so the enemy's defences are tested again as they grow. THE
   PRODS' STOCK (impai_econ.c) keeps the raiders coming. */
#define RUSH_COM_KEEP_PX 768        /* [hand-written: the early judge's to move] */
#define RUSH_SPLIT_PX    1024
#define RUSH_FLANK_PX    768

static int rush_on(const MDEC* d) { return d->plan->rush_t && d->now < d->plan->rush_t; }
static int prods_on(const MDEC* d) { return d->plan->prod_min && !rush_on(d); }
/* the rush's raid rules hold: under THE RUSH'S RAIDS or THE PRODS */
static int raid_rules(const MDEC* d) { return rush_on(d) || prods_on(d); }

/* 1 when (x, z) lies within `keep` px of an enemy commander the seat's picture holds */
static int near_foe_commander(const MDEC* d, int32_t x, int32_t z, uint32_t keep)
{
    int k;
    for (k = 0; k < d->nen; k++) {
        const MENEMY* e = &d->en[k];
        if (e->mobile && e->type != WQ_NONE && e->type < d->in->nti &&
            d->in->ti[e->type].cat == IMPAI_C_COMMANDER && dist(e->x, e->z, x, z) <= keep)
            return 1;
    }
    return 0;
}

/* the point of a RAID squad other than s into (*ox, *oz): 1, or 0 with none */
static int other_raid(const MDEC* d, int s, int32_t* ox, int32_t* oz)
{
    int k;
    for (k = 0; k < IMPAI_SQUADS; k++)
        if (k != s && d->st->sq[k].task == IMPAI_SQ_RAID) {
            *ox = d->st->sq[k].tx * 32 + 16;
            *oz = d->st->sq[k].tz * 32 + 16;
            return 1;
        }
    return 0;
}

/* THE ASSUMED EXTRACTORS (the owner's M1 and M2, 2026-11-24): every metal patch the seat knows (the view's
   published patches) on THE ENEMY'S GROUND holds an enemy extractor as far as the seat assumes, seen or not, unless
   the picture holds an enemy structure on it -- a known extractor is the picture's own row -- or the seat saw it
   free within the last IMPAI_REBUILD_T ticks. The raid reads them (THE RAID'S TARGET); nothing else does.
   - THE ENEMY'S GROUND: a patch whose centre lies strictly nearer an enemy base point than any of the seat's. The
     enemy's points: each identified enemy structure the picture holds, seen now or a ghost, and each start that can
     hold an enemy's base (THE FOE'S STARTS) -- a seated one always, its enemy started there; at random starts
     (seated 0) one only while the picture holds no enemy structure, or when it is the only such start. The seat's:
     its finished structures (census) and the anchor. WHY: an extractor goes where its owner's builders come first,
     and they work outward from the owner's start and structures, the owner's rule's own terms.
   - THE SPOTS SEEN FREE (M2): at every decision a patch on the enemy's ground with no enemy structure on it, whose
     centre block the seat sees now (block_lit), is stamped at now (IMPAI_MIL.spot_seen): nothing stands there, or
     what stood there died under the seat's eyes -- the knowledge drops a structure's row when it sees it gone
     (impai_know.c, A UNIT SEEN GONE) --, so "killed" and "seen empty" are one stamp. IMPAI_REBUILD_T ticks after
     its last stamp the patch holds an assumed extractor again: rebuilt, a target again. A patch the enemy builds on
     again while the seat looks holds the frame's row, a structure, and no assumption.
   BOUND: the view's patches, at most IMPAI_CLUSTERS_HALF, each against the picture's enemies, the seat's structures
   (IMPAI_STRUCT_MAX), the starts (STARTS) and the IMPAI_SPOTS_SEEN entries. RESIDUAL: a patch's centre block lit
   while its far cells are dark is seen whole; ground is straight distance, blind to water and cliffs. */
static void spot_centre(const SNAP_PATCH* p, int32_t* x, int32_t* z)
{
    *x = ((int32_t)p->x0 + p->x1 + 1) * 8;
    *z = ((int32_t)p->z0 + p->z1 + 1) * 8;
}

/* 1 when the picture holds an identified enemy structure on patch p -- its block's centre within the patch's cells
   grown by a block --, its enemy index into *e */
static int spot_struct(const MDEC* d, const SNAP_PATCH* p, int* e)
{
    const int32_t x0 = p->x0 * 16 - 32, z0 = p->z0 * 16 - 32, x1 = (p->x1 + 1) * 16 + 32, z1 = (p->z1 + 1) * 16 + 32;
    int k;
    for (k = 0; k < d->nen; k++) {
        const MENEMY* m = &d->en[k];
        if (m->mobile || m->type == WQ_NONE || m->x < x0 || m->x >= x1 || m->z < z0 || m->z >= z1) continue;
        *e = k;
        return 1;
    }
    return 0;
}

/* THE ENEMY'S GROUND at (x, z) px */
static int enemy_ground(const MDEC* d, int32_t x, int32_t z)
{
    uint32_t own = dist(d->ax, d->az, x, z), foe = UINT32_MAX, y;
    int k, structs = 0, random = 0;
    for (k = 0; k < d->nown; k++)
        if ((y = dist(d->own[k].x, d->own[k].z, x, z)) < own) own = y;
    for (k = 0; k < d->nen; k++) {
        const MENEMY* m = &d->en[k];
        if (m->mobile || m->type == WQ_NONE) continue;
        structs = 1;
        if ((y = dist(m->x, m->z, x, z)) < foe) foe = y;
    }
    for (k = 0; k < d->nstarts; k++) random += start_foe(d, k) && !d->starts[k].seated;
    for (k = 0; k < d->nstarts; k++)
        if (start_foe(d, k) && (d->starts[k].seated || !structs || random == 1) &&
            (y = dist(d->starts[k].x, d->starts[k].z, x, z)) < foe)
            foe = y;
    return foe < own;
}

/* the view's patches: their count, bounded by the published half */
static int spots_known(const MDEC* d)
{
    const IMPAI_VIEW* v = d->in->view;
    if (!v || !v->clusters || v->nclusters < 1) return 0;
    return v->nclusters < IMPAI_CLUSTERS_HALF ? v->nclusters : IMPAI_CLUSTERS_HALF;
}

/* 1 when the patch at block (bx, bz) was seen free within IMPAI_REBUILD_T ticks */
static int spot_free(const MDEC* d, int32_t bx, int32_t bz)
{
    int j;
    for (j = 0; j < IMPAI_SPOTS_SEEN; j++) {
        const IMPAI_SPOTSEEN* e = &d->st->spot_seen[j];
        if (e->t && e->t <= d->now && d->now - e->t < IMPAI_REBUILD_T && e->bx == bx && e->bz == bz) return 1;
    }
    return 0;
}

/* THE SPOTS SEEN FREE, stamped at the decision's start, after the picture */
static void spots_seen(MDEC* d)
{
    const int n = spots_known(d);
    int k, j, e;
    for (k = 0; k < n; k++) {
        const SNAP_PATCH* p = &d->in->view->clusters[k];
        IMPAI_SPOTSEEN* slot = NULL;
        int32_t x, z;
        spot_centre(p, &x, &z);
        if (!d->q->ops->block_lit(d->q, x >> 5, z >> 5) || spot_struct(d, p, &e) || !enemy_ground(d, x, z)) continue;
        for (j = 0; j < IMPAI_SPOTS_SEEN; j++) {
            IMPAI_SPOTSEEN* s = &d->st->spot_seen[j];
            const uint32_t t = s->t > d->now ? 0 : s->t;
            if (s->t && s->bx == x >> 5 && s->bz == z >> 5) {
                slot = s;
                break;
            }
            if (!slot || t < (slot->t > d->now ? 0 : slot->t)) slot = s;
        }
        slot->bx = (int16_t)(x >> 5);
        slot->bz = (int16_t)(z >> 5);
        slot->t = d->now ? d->now : 1;
    }
}

/* 1 when patch p holds an ASSUMED EXTRACTOR, its centre into (*x, *z) */
static int spot_assumed(const MDEC* d, const SNAP_PATCH* p, int32_t* x, int32_t* z)
{
    int e;
    spot_centre(p, x, z);
    return !spot_struct(d, p, &e) && !spot_free(d, *x >> 5, *z >> 5) && enemy_ground(d, *x, *z);
}

/* THE SPOT FOUND: a RAID going for an assumed extractor -- no target slot, its point a patch's centre block -- whose
   patch the picture now holds an enemy extractor on takes that extractor as its target, so it stays for what it
   came for (THE CHAIN takes the next only once that one is gone) rather than reading the patch as a point reached */
static void spot_found(MDEC* d, int s)
{
    IMPAI_SQUAD* q = &d->st->sq[s];
    const int n = spots_known(d);
    int k, e;
    for (k = 0; k < n; k++) {
        const SNAP_PATCH* p = &d->in->view->clusters[k];
        int32_t x, z;
        spot_centre(p, &x, &z);
        if (x >> 5 != q->tx || z >> 5 != q->tz) continue;
        if (spot_struct(d, p, &e) && d->en[e].type < d->in->nti && d->in->ti[d->en[e].type].cat == IMPAI_C_MEX)
            q->target = d->en[e].slot;
        return;
    }
}

/* a raid's target: its point, px, its unit slot, WQ_NONE for an assumed extractor, and its type, WQ_NONE unknown */
typedef struct RTARGET { int32_t x, z; uint16_t slot, type; } RTARGET;

/* a raid's pack: its members' army indices, summed health, summed position, longest range and least speed (the
   squad's own figures, squads(), for members not yet joined) */
typedef struct RPACK { int k[RAID_MAX]; int n; float hp; int64_t sx, sz; int32_t range, speed; } RPACK;

static void pack_add(const MDEC* d, RPACK* p, int k)
{
    const MUNIT* u = &d->army[k];
    if (p->n >= RAID_MAX) return;
    p->k[p->n] = k;
    p->hp += (float)(u->hp > 0 ? u->hp : 0);
    p->sx += u->x;
    p->sz += u->z;
    if (u->range > p->range) p->range = u->range;
    if (!p->n || (u->speed > 0 && u->speed < p->speed)) p->speed = u->speed;
    p->n++;
}

/* squad s's members as a pack, the first RAID_MAX */
static void pack_of(const MDEC* d, int s, RPACK* p)
{
    int k;
    memset(p, 0, sizeof *p);
    for (k = 0; k < d->narmy; k++)
        if (d->army[k].sq == s) pack_add(d, p, k);
}

/* the length, px, of the segment (ax, az)-(bx, bz) that lies within r of (cx, cz) */
static uint32_t inside_px(int32_t ax, int32_t az, int32_t bx, int32_t bz, int32_t cx, int32_t cz, int32_t r)
{
    const int64_t dx = (int64_t)bx - ax, dz = (int64_t)bz - az, len = dist(ax, az, bx, bz);
    const int64_t wx = (int64_t)cx - ax, wz = (int64_t)cz - az;
    int64_t proj, perp2, h, lo, hi;
    if (!len || r <= 0) return 0;
    proj = (wx * dx + wz * dz) / len;
    perp2 = wx * wx + wz * wz - proj * proj;
    if (perp2 < 0) perp2 = 0;
    if (perp2 >= (int64_t)r * r) return 0;
    h = (int64_t)impai_isqrt((uint64_t)((int64_t)r * r - perp2));
    lo = proj - h < 0 ? 0 : proj - h;
    hi = proj + h > len ? len : proj + h;
    return hi > lo ? (uint32_t)(hi - lo) : 0;
}

/* THE RAID'S WAY (the owner's O2, 2026-12-02: "it raided only in a straight line"): a raid goes round the enemy's
   defence, not through it. The way is a least-cost path on the maps' 256-px cells (way_field, Dijkstra from the
   pack's cell, 8 neighbours, a step 256 px straight and 362 px diagonal), a step into a cell holding ground threat
   (the military's one threat map, mil_maps) costing WAY_THREAT_K times its length and a step into a cell whose
   centre the unit's class does not reach (unit_reaches) WAY_OFF_K times, so a cell is never closed and every
   target keeps a way. Of that path the raid reads two points:
   - THE APPROACH (way_approach): the last cell clear of threat before the target, walking back from it -- where
     the pack stands when it turns in, so THE RAID'S ESTIMATE counts the defence's fire on the walk from there;
   - THE WAY POINT (way_point): the farthest cell of the path's clear start whose straight line from the pack
     crosses no threat (impai_route_threat), where the pack is sent; with the next cell already in threat, the
     target itself (the turn in).
   WHY: the estimate walked the straight line from the pack to its target, so an extractor behind the tower line
   was refused or the pack was sent through the towers. Against the owner's base (own-tools/ownerbase.py: 22
   extractors off the line between the starts), the extractors off it killed by 20 min, six games each, went from
   6.8 to 12.3 under RUSH and from 11.8 to 12.8 under ECONOMY with the way for raids and scouts (MEASURED 2026-12-02,
   runs/ownerbase-edge4-*, runs/ownerbase-way2-*). COARSE: a 256-px cell is threatened when its centre lies in a
   reach, so a way can graze a reach; the engine paths between the points. BOUND: one field a source and type,
   gw x gh cells each popped once from an indexed heap, eight relaxations a cell; a path walk at most gw x gh
   steps. */
#define WAY_THREAT_K 8          /* [hand-written] a step into threat costs this many times its length          */
#define WAY_OFF_K    3          /* [hand-written] a step to a cell whose centre the class does not reach       */

static int way_less(const MDEC* d, int a, int b)
{
    const uint32_t ca = d->way_cost[a], cb = d->way_cost[b];
    return ca < cb || (ca == cb && a < b);
}

static void way_up(MDEC* d, int i)
{
    while (i > 0) {
        const int p = (i - 1) / 2;
        const int16_t c = d->way_heap[i];
        if (!way_less(d, c, d->way_heap[p])) break;
        d->way_heap[i] = d->way_heap[p];
        d->way_pos[d->way_heap[i]] = (int16_t)i;
        d->way_heap[p] = c;
        d->way_pos[c] = (int16_t)p;
        i = p;
    }
}

static void way_down(MDEC* d, int i, int n)
{
    for (;;) {
        const int l = 2 * i + 1, r = l + 1;
        int m = i;
        int16_t c;
        if (l < n && way_less(d, d->way_heap[l], d->way_heap[m])) m = l;
        if (r < n && way_less(d, d->way_heap[r], d->way_heap[m])) m = r;
        if (m == i) return;
        c = d->way_heap[i];
        d->way_heap[i] = d->way_heap[m];
        d->way_pos[d->way_heap[i]] = (int16_t)i;
        d->way_heap[m] = c;
        d->way_pos[c] = (int16_t)m;
        i = m;
    }
}

/* the maps' cell of (x, z) px, held to the grid */
static int way_cell(const MDEC* d, int32_t x, int32_t z)
{
    int cx = x < 0 ? 0 : x / IMPAI_CELL_PX, cz = z < 0 ? 0 : z / IMPAI_CELL_PX;
    if (cx >= d->maps.gw) cx = d->maps.gw - 1;
    if (cz >= d->maps.gh) cz = d->maps.gh - 1;
    return cz * d->maps.gw + cx;
}

static int32_t way_cx(const MDEC* d, int c) { return (c % d->maps.gw) * IMPAI_CELL_PX + IMPAI_CELL_PX / 2; }
static int32_t way_cz(const MDEC* d, int c) { return (c / d->maps.gw) * IMPAI_CELL_PX + IMPAI_CELL_PX / 2; }
static int way_hot(const MDEC* d, int c) { return d->maps.threat[IMPAI_THREAT_GROUND][c] > 0; }

/* THE RAID'S WAY's field from (x, z) for a unit of `type`: 1 built or already the decision's, 0 with no maps */
static int way_field(MDEC* d, unsigned type, int32_t x, int32_t z)
{
    static const int DX[8] = { 1, -1, 0, 0, 1, 1, -1, -1 }, DZ[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
    int n, c, k, src, heap = 0;
    if (!mil_maps(d) || d->maps.gw < 1 || d->maps.gh < 1) return 0;
    src = way_cell(d, x, z);
    if (d->way_src == src && d->way_type == type) return 1;
    n = d->maps.gw * d->maps.gh;
    for (c = 0; c < n; c++) {
        d->way_cost[c] = UINT32_MAX;
        d->way_from[c] = -1;
        d->way_pos[c] = -1;
    }
    d->way_cost[src] = 0;
    d->way_heap[heap] = (int16_t)src;
    d->way_pos[src] = (int16_t)heap++;
    while (heap) {
        const int u = d->way_heap[0];
        const int ux = u % d->maps.gw, uz = u / d->maps.gw;
        d->way_pos[u] = -2;                                     /* settled */
        if (--heap) {
            d->way_heap[0] = d->way_heap[heap];
            d->way_pos[d->way_heap[0]] = 0;
            way_down(d, 0, heap);
        }
        for (k = 0; k < 8; k++) {
            const int vx = ux + DX[k], vz = uz + DZ[k];
            int v;
            uint32_t step, cost;
            if (vx < 0 || vz < 0 || vx >= d->maps.gw || vz >= d->maps.gh) continue;
            v = vz * d->maps.gw + vx;
            if (d->way_pos[v] == -2) continue;
            step = k < 4 ? 256u : 362u;
            if (way_hot(d, v)) step *= WAY_THREAT_K;
            if (!unit_reaches(d, type, x, z, way_cx(d, v), way_cz(d, v))) step *= WAY_OFF_K;
            cost = d->way_cost[u] + step;
            if (cost >= d->way_cost[v]) continue;
            d->way_cost[v] = cost;
            d->way_from[v] = (int16_t)u;
            if (d->way_pos[v] < 0) {
                d->way_heap[heap] = (int16_t)v;
                d->way_pos[v] = (int16_t)heap++;
            }
            way_up(d, d->way_pos[v]);
        }
    }
    d->way_src = src;
    d->way_type = type;
    return 1;
}

/* THE APPROACH to (tx, tz) on the decision's field (way_field first): the centre of the last cell clear of threat on
   the path before the target's cell, the target's own cell when it is clear, into (*ax, *az): 1; 0 when every cell
   back to the source's is in threat, which leaves the point unchanged */
static int way_approach(const MDEC* d, int32_t tx, int32_t tz, int32_t* ax, int32_t* az)
{
    int c = way_cell(d, tx, tz), steps = d->maps.gw * d->maps.gh;
    for (; c >= 0 && steps-- > 0; c = d->way_from[c])
        if (!way_hot(d, c)) {
            *ax = way_cx(d, c);
            *az = way_cz(d, c);
            if (c == way_cell(d, tx, tz)) {
                *ax = tx;
                *az = tz;
            }
            return 1;
        }
    return 0;
}

/* THE WAY POINT for a pack of `type` at (x, z) going to (tx, tz): into (*wx, *wz) the farthest cell of the path's
   clear start the pack sees a clear straight line to, the target itself when that is the target's own cell or when
   the path's first step is in threat; with no field, the target */
static void way_point(MDEC* d, unsigned type, int32_t x, int32_t z, int32_t tx, int32_t tz, int32_t* wx, int32_t* wz)
{
    const int src = way_cell(d, x, z), dst = way_cell(d, tx, tz);
    int c, first_hot = -1, steps;
    *wx = tx;
    *wz = tz;
    if (src == dst || !way_field(d, type, x, z) || d->way_cost[dst] == UINT32_MAX) return;
    /* the hot cell nearest the source on the path: the clear start ends before it */
    for (c = dst, steps = d->maps.gw * d->maps.gh; c != src && c >= 0 && steps-- > 0; c = d->way_from[c])
        if (way_hot(d, c)) first_hot = c;
    for (c = first_hot >= 0 ? d->way_from[first_hot] : dst, steps = d->maps.gw * d->maps.gh;
         c != src && c >= 0 && steps-- > 0; c = d->way_from[c]) {
        const int32_t px = c == dst ? tx : way_cx(d, c), pz = c == dst ? tz : way_cz(d, c);
        if (!impai_route_threat(&d->maps, x, z, px, pz)) {
            *wx = px;
            *wz = pz;
            return;
        }
        if (d->way_from[c] == src) {            /* the first step: no straight line clear, go to it all the same */
            *wx = px;
            *wz = pz;
            return;
        }
    }
}

/* THE RAID'S ESTIMATE (the owner's R6, with R3 and R5, 2026-11-24): can pack p kill the target at (tx, tz), of type
   tt, before the target's defence kills the pack? From the fight content (impai_fight_rate: damage a tick, its hit
   chance included; IMPAI_FTYPE.hp), in ticks:
   - the kill: the target type's health over the members' summed rates on it; an unknown type (no extractor of either
     side known for an assumed one) is no kill time;
   - the defence, only what covers the target (R3): each armed enemy structure the picture holds, seen now or
     remembered -- a tower stays in the picture as a ghost row until the seat sees it gone (impai_know.c, A UNIT SEEN
     GONE), which is the owner's R5 -- whose reach on the members covers the target, and each armed enemy mobile seen
     now within RAID_NEAR_PX of it; each deals its mean rate over the members' types;
   - the exposure: a mobile fires through the kill; a structure through the walk inside its reach on the straight
     line from THE APPROACH (THE RAID'S WAY: where the pack's way turns in; the pack's centroid with no clear cell)
     to its firing point (the target less the pack's longest range) at the slowest
     member's speed, and through the kill when that point lies in its reach.
   GO when the defence's damage over its exposure stays below the members' summed health: one extractor killed is
   worth the whole pack, raids being sacrificial. COARSE: every defender fires from the walk's first tick, no member's
   death lowers the pack's rate, and the walk in is a straight line. No fight content: go. BOUND:
   the picture's enemies once, a rate call a member each. */
#define RAID_NEAR_PX 640        /* [hand-written] an armed mobile within this of a target defends it              */

static int raid_estimate(MDEC* d, const RPACK* p, int32_t tx, int32_t tz, uint16_t tt)
{
    const IMPAI_FCONTENT* fc = d->in->fc;
    float kill = 0.0f, dmg = 0.0f, rate;
    int32_t px, pz, fx, fz, range;
    uint32_t len;
    int j, k;
    if (!fc || !p->n) return 1;
    px = (int32_t)(p->sx / p->n);
    pz = (int32_t)(p->sz / p->n);
    if (way_field(d, d->army[p->k[0]].type, px, pz)) way_approach(d, tx, tz, &px, &pz);    /* THE RAID'S WAY */
    if (tt != WQ_NONE && fc_type(d, tt) && fc->t[tt].hp) {
        float sum = 0.0f;
        for (j = 0; j < p->n; j++)
            if (fc_type(d, d->army[p->k[j]].type) &&
                impai_fight_rate(fc, d->in->fit, d->army[p->k[j]].type, tt, &rate, &range) == 0)
                sum += rate;
        if (sum <= 0.0f) return 0;
        kill = (float)fc->t[tt].hp / sum;
    }
    len = dist(px, pz, tx, tz);
    fx = len > (uint32_t)p->range ? tx - (int32_t)((int64_t)(tx - px) * p->range / len) : px;
    fz = len > (uint32_t)p->range ? tz - (int32_t)((int64_t)(tz - pz) * p->range / len) : pz;
    for (k = 0; k < d->nen; k++) {
        const MENEMY* m = &d->en[k];
        const uint16_t t = member_type(d, m);
        float fire = 0.0f, ticks;
        int32_t reach = 0;
        if (!m->armed || t == WQ_NONE || !fc_type(d, t)) continue;
        if (m->mobile && (!m->now || dist(m->x, m->z, tx, tz) > RAID_NEAR_PX)) continue;
        for (j = 0; j < p->n; j++)
            if (fc_type(d, d->army[p->k[j]].type) &&
                impai_fight_rate(fc, d->in->fit, t, d->army[p->k[j]].type, &rate, &range) == 0) {
                fire += rate;
                if (range > reach) reach = range;
            }
        if ((fire /= (float)p->n) <= 0.0f) continue;
        if (m->mobile) {
            ticks = kill;
        } else {
            if (dist(m->x, m->z, tx, tz) > (uint32_t)reach) continue;
            ticks = (p->speed > 0 ? (float)inside_px(px, pz, fx, fz, m->x, m->z, reach) * 65536.0f / (float)p->speed
                                  : 0.0f) +
                    (dist(m->x, m->z, fx, fz) <= (uint32_t)reach ? kill : 0.0f);
        }
        dmg += fire * ticks;
    }
    return dmg < p->hp;
}

/* the type an assumed extractor is estimated as: an enemy extractor's the picture holds, else the seat's own */
static uint16_t assumed_type(const MDEC* d)
{
    int k;
    for (k = 0; k < d->nen; k++)
        if (!d->en[k].mobile && d->en[k].type != WQ_NONE && d->in->ti[d->en[k].type].cat == IMPAI_C_MEX)
            return d->en[k].type;
    return d->mex_type ? d->mex_type : (uint16_t)WQ_NONE;
}

/* the type of a raid's target slot as the picture holds it; WQ_NONE (an assumed extractor) is assumed_type's */
static uint16_t raid_target_type(const MDEC* d, uint16_t slot)
{
    int k;
    if (slot == WQ_NONE) return assumed_type(d);
    for (k = 0; k < d->nen; k++)
        if (d->en[k].slot == slot) return d->en[k].type;
    return (uint16_t)WQ_NONE;
}

/* R4's order of a structure category under the raid rules: an extractor 0, energy or a geothermal 1, a maker 2;
   -1 for no economy */
static int raid_class(unsigned cat)
{
    return cat == IMPAI_C_MEX ? 0 : cat == IMPAI_C_ENERGY || cat == IMPAI_C_GEO ? 1 : cat == IMPAI_C_MAKER ? 2 : -1;
}

/* 1 when (x, z) passes THE RUSH'S RAIDS' keep and split (raid_pick) */
static int raid_point_ok(const MDEC* d, int pass, int32_t x, int32_t z, int32_t ox, int32_t oz)
{
    return !near_foe_commander(d, x, z, RUSH_COM_KEEP_PX) && (pass || dist(x, z, ox, oz) >= RUSH_SPLIT_PX);
}

/* the ground threat on the maps' cell of (x, z) */
static uint64_t ground_threat(const MDEC* d, int32_t x, int32_t z)
{
    const int cx = x / IMPAI_CELL_PX, cz = z / IMPAI_CELL_PX;
    return cx < d->maps.gw && cz < d->maps.gh ? d->maps.threat[IMPAI_THREAT_GROUND][cz * d->maps.gw + cx] : 0;
}

/* the i-th candidate of a raid's targets into *t: the picture's enemies first (i < nen), then the view's patches; 1
   when it is one -- an identified enemy structure of an economy category (raid_class), or a patch holding an assumed
   extractor (spot_assumed) -- with its class into *cls */
static int raid_candidate(const MDEC* d, int i, RTARGET* t, int* cls)
{
    if (i < d->nen) {
        const MENEMY* e = &d->en[i];
        if (e->mobile || e->type == WQ_NONE || (*cls = raid_class(d->in->ti[e->type].cat)) < 0) return 0;
        t->x = e->x;
        t->z = e->z;
        t->slot = e->slot;
        t->type = e->type;
        return 1;
    }
    if (!spot_assumed(d, &d->in->view->clusters[i - d->nen], &t->x, &t->z)) return 0;
    t->slot = (uint16_t)WQ_NONE;
    t->type = assumed_type(d);
    *cls = 0;
    return 1;
}

/* THE GRAVES' ELSEWHERE (THE RAID'S GRAVES): 1 when the graves close places this decision -- the plan holds
   raid_graves, the rush is over, and the picture holds an enemy economy structure (raid_candidate) outside every
   live grave now, which stamps IMPAI_MIL.else_t, or held one within the last IMPAI_RAID_GRAVE_T ticks. The stamp
   is not made while the rush is on, so the graves hold past it only on what the seat has known since.
   BOUND: the picture's enemies once */
static int graves_hold(MDEC* d)
{
    IMPAI_MIL* st = d->st;
    RTARGET c;
    int k, cls;
    if (!d->plan->raid_graves || rush_on(d)) return 0;
    for (k = 0; k < d->nen; k++)
        if (raid_candidate(d, k, &c, &cls) && !grave_near(d, c.x, c.z)) {
            st->else_t = d->now ? d->now : 1;
            return 1;
        }
    return st->else_t && st->else_t <= d->now && d->now - st->else_t < IMPAI_RAID_GRAVE_T;
}

/* THE RAID'S TARGET for squad s (or the squad it is formed from), pack p whose raiders are of `type`, the first
   standing at (ux, uz), measured from (fx, fz). Under the raid rules (THE RUSH'S RAIDS): by raid_class; within a
   class THE KNOWN FIRST (the owner's rule, 2026-12-02: the raids take the extractors the base cannot guard) -- a
   structure the picture holds, by the least ground threat on its cell, then nearest (fx, fz), before an assumed
   extractor, by nearest the enemy base's estimate (P1; with none, nearest (fx, fz)), then nearest (fx, fz) --,
   then the lower candidate,
   passing the keep and the split (raid_point_ok), reached (unit_reaches), clear of THE RAID'S GRAVES (raid_closed)
   and let by THE RAID'S ESTIMATE -- tested only
   on a candidate that would be the best so far, so a decision makes as few estimates as it can. Else (ECONOMY's raid):
   the seen or remembered extractor or energy building of least threat on its cell of the ground threat map (ties to
   the nearer to (fx, fz), then the lower index), and AN ASSUMED EXTRACTOR, by the same order, only when no known
   structure passes: a known target is always the better, since a raid sent to an assumed one found an extractor
   there at 20-32 % of its goals when the two competed on threat alone (MEASURED 2026-11-24, runs/engine-pic1,
   raidgoals.py: an extractor within 96 px of the goal at the goal's tick). Into *t: 1; 0 with no candidate; -1 under
   the raid rules when candidates were there and the graves or the estimate refused every one */
static int raid_pick(MDEC* d, int s, const RPACK* p, uint16_t type, int32_t ux, int32_t uz, int32_t fx, int32_t fz,
                     RTARGET* t)
{
    const int n = spots_known(d);
    RTARGET c;
    int k, cls, best_cls = 3;
    if (raid_rules(d)) {
        int32_t ox = 0, oz = 0, cx = fx, cz = fz;
        const int split = other_raid(d, s, &ox, &oz);
        uint64_t best_key = 0, key;
        uint32_t best_from = 0, from;
        int pass, refused = 0, best_guess = 0;
        if (d->st->ebx != IMPAI_NO_ANCHOR) {
            cx = d->st->ebx * 32 + 16;
            cz = d->st->ebz * 32 + 16;
        }
        for (pass = split ? 0 : 1; pass < 2 && best_cls > 2; pass++)
            for (k = 0; k < d->nen + n; k++) {
                const int guess = k >= d->nen;
                if (!raid_candidate(d, k, &c, &cls) || cls > best_cls) continue;
                /* THE KNOWN FIRST: a known target by the threat on its cell, an assumed one by the core */
                key = guess ? dist(c.x, c.z, cx, cz) : ground_threat(d, c.x, c.z);
                from = dist(c.x, c.z, fx, fz);
                if (cls == best_cls &&
                    (guess > best_guess ||
                     (guess == best_guess && (key > best_key || (key == best_key && from >= best_from)))))
                    continue;
                if (!raid_point_ok(d, pass, c.x, c.z, ox, oz) || !unit_reaches(d, type, ux, uz, c.x, c.z)) continue;
                if (raid_closed(d, c.x, c.z) || !raid_estimate(d, p, c.x, c.z, c.type)) {
                    refused = 1;
                    continue;
                }
                best_cls = cls;
                best_guess = guess;
                best_key = key;
                best_from = from;
                *t = c;
            }
        return best_cls <= 2 ? 1 : refused ? -1 : 0;
    }
    {
        uint64_t best_threat = 0, th;
        int known;
        for (known = 1; known >= 0 && best_cls > 2; known--)
            for (k = known ? 0 : d->nen; k < (known ? d->nen : d->nen + n); k++) {
                if (!raid_candidate(d, k, &c, &cls) || cls > 1 || !unit_reaches(d, type, ux, uz, c.x, c.z)) continue;
                th = ground_threat(d, c.x, c.z);
                if (best_cls <= 2 &&
                    (th > best_threat || (th == best_threat && dist(c.x, c.z, fx, fz) >= dist(t->x, t->z, fx, fz))))
                    continue;
                best_cls = cls;
                best_threat = th;
                *t = c;
            }
        return best_cls <= 2;
    }
}

/* THE DIVE's target for pack p of raiders of `type`, the first at (ux, uz): the enemy economy's structure or assumed
   extractor (raid_candidate) nearest the pack's centroid that the unit reaches, that lies clear of THE RAID'S GRAVES
   (raid_closed) and that THE RAID'S ESTIMATE lets the pack
   take, else with none such the nearest it reaches; ties to the lower candidate, no keep. Into *t: 1, or 0 with none.
   BOUND: an estimate only on a candidate nearer than the best let so far */
static int raid_dive(MDEC* d, const RPACK* p, uint16_t type, int32_t ux, int32_t uz, RTARGET* t)
{
    const int n = spots_known(d);
    const int32_t px = p->n ? (int32_t)(p->sx / p->n) : ux, pz = p->n ? (int32_t)(p->sz / p->n) : uz;
    RTARGET c, any;
    uint32_t best = UINT32_MAX, near = UINT32_MAX, y;
    int k, cls;
    for (k = 0; k < d->nen + n; k++) {
        if (!raid_candidate(d, k, &c, &cls) || (y = dist(c.x, c.z, px, pz)) >= best ||
            !unit_reaches(d, type, ux, uz, c.x, c.z))
            continue;
        if (y < near) {
            near = y;
            any = c;
        }
        if (!raid_closed(d, c.x, c.z) && raid_estimate(d, p, c.x, c.z, c.type)) {
            best = y;
            *t = c;
        }
    }
    if (best == UINT32_MAX && near != UINT32_MAX) *t = any;
    return near != UINT32_MAX;
}

/* THE FLANK POINT for squad s, raiders of `type` with the first at (ux, uz): the estimate moved RUSH_FLANK_PX
   across the line from the anchor, on the side away from (avx, avz) -- the other raid's point, or the squad's own
   when it re-flanks --, else the other side; the first the unit reaches, into (*x, *z): 1, or 0 for none */
static int raid_flank(MDEC* d, uint16_t type, int32_t ux, int32_t uz, int avoid, int32_t avx, int32_t avz,
                      int32_t* x, int32_t* z)
{
    const IMPAI_MIL* st = d->st;
    int64_t ex, ez, dx, dz, len, cross;
    int side, pass;
    if (st->ebx == IMPAI_NO_ANCHOR) return 0;
    ex = st->ebx * 32 + 16;
    ez = st->ebz * 32 + 16;
    dx = ex - d->ax;
    dz = ez - d->az;
    if (!(len = dist(d->ax, d->az, (int32_t)ex, (int32_t)ez))) return 0;
    cross = avoid ? dx * (avz - d->az) - dz * (avx - d->ax) : 0;
    side = cross > 0 ? -1 : 1;
    for (pass = 0; pass < 2; pass++, side = -side) {
        const int32_t px = (int32_t)(ex - side * dz * RUSH_FLANK_PX / len);
        const int32_t pz = (int32_t)(ez + side * dx * RUSH_FLANK_PX / len);
        if (px >= 0 && pz >= 0 && unit_reaches(d, type, ux, uz, px, pz)) {
            *x = px;
            *z = pz;
            return 1;
        }
    }
    return 0;
}

/* THE CHAIN (THE RUSH'S RAIDS): RAID squad s takes its next target from where it stands -- a target by raid_pick,
   else with none known THE FLANK POINT away from its own point --, by become: 1; 0 with none, -1 with every target
   refused by THE RAID'S ESTIMATE, the squad unchanged */
static int raid_next(MDEC* d, int s)
{
    IMPAI_SQUAD* q = &d->st->sq[s];
    RPACK p;
    RTARGET t;
    int k, r;
    int32_t x, z;
    for (k = 0; k < d->narmy && d->army[k].sq != s; k++) {}
    if (k == d->narmy || !mil_maps(d)) return 0;
    pack_of(d, s, &p);
    if ((r = raid_pick(d, s, &p, d->army[k].type, d->army[k].x, d->army[k].z, d->sq[s].x, d->sq[s].z, &t)) != 0)
        return r > 0 && become(d, s, IMPAI_SQ_RAID, t.x, t.z, t.slot) == s ? 1 : r;
    if (!raid_flank(d, d->army[k].type, d->army[k].x, d->army[k].z, 1, q->tx * 32 + 16, q->tz * 32 + 16, &x, &z))
        return 0;
    return become(d, s, IMPAI_SQ_RAID, x, z, (uint16_t)WQ_NONE) == s;
}

/* THE RAID'S TRADE (the plan's raid_trade; RUSH's row): a raid's units are spent on the enemy's economy. Its fight
   takes as focus the enemy extractor it kills soonest, then energy, then a maker (raid_class), never the commander
   first (fight); whether it goes at all is THE RAID'S ESTIMATE's. */

/* 1 when contact c holds an armed enemy mobile seen now: a raid in its reach is caught (THE DIVE) */
static int contact_hunts(const MDEC* d, int c)
{
    int16_t e;
    for (e = d->ct[c].first; e >= 0; e = d->en[e].next)
        if (d->en[e].mobile && d->en[e].armed && d->en[e].now) return 1;
    return 0;
}

/* 1 when contact c holds an enemy economy structure seen now (raid_class) */
static int contact_economy(const MDEC* d, int c)
{
    int16_t e;
    for (e = d->ct[c].first; e >= 0; e = d->en[e].next) {
        const MENEMY* m = &d->en[e];
        if (!m->mobile && m->now && m->type != WQ_NONE && raid_class(d->in->ti[m->type].cat) >= 0) return 1;
    }
    return 0;
}

/* THE HELD TARGET and THE DIVE (THE RUSH'S RAIDS): RAID squad s under the raid rules, after THE CHAIN's ends, best
   the nearest contact in its reach that counts (tasks), -1 none, w the squad's types. Within its range plus
   RAID_PUSH_PX of its point, or diving (IMPAI_SQUAD.flags RAID_DIVE), it pushes: nothing is tested. Short of that, a
   raid whose contact holds an armed enemy mobile seen now and is predicted to beat it (below retreat_margin, the
   stay-or-go's test) is caught and dives: THE DIVE's target, held to the end of the target (THE CHAIN). Else THE
   RAID'S GRAVES and THE RAID'S ESTIMATE are tested again on its target with what the seat knows now, and a target
   either turns against is left for the next (raid_next) or, with none, for FORM.
   A contact that holds the enemy's economy is fought, its focus the
   economy (THE RAID'S TRADE); any other contact is passed. WHY THE PREDICTION: an armed mobile the raid would beat
   does not catch it -- the members' own fire answers it on the way --, and a dive at every passing Flash took the
   raid off a target it could kill (MEASURED 2026-11-24, runs/engine-r1: 26 of the 35 goal stretches where raiders
   died and nothing of the enemy's economy did were dives). BOUND: one prediction, the dive's estimates, one
   estimate, at most one raid_pick. */
#define RAID_TYPES 32           /* the distinct types of the FORM squad THE RAIDER'S PICK reads, the rest unread */
#define RAID_PUSH_PX 512        /* [hand-written] R2: within its range plus this of its target a raid pushes   */
#define RAID_DIVE    1          /* IMPAI_SQUAD.flags of a RAID that dives                                      */

/* 1 when RAID squad s is predicted to lose to contact c (THE STAY-OR-GO's test), the loss stamped (lost) */
static int raid_caught(MDEC* d, int s, int c, MWEIGH* w)
{
    const int16_t e = counting_nearest(d, c, w, d->sq[s].x, d->sq[s].z);
    SIDEIN a, b;
    int32_t gap;
    float m;
    if (e < 0) return 0;
    side_engaged(d, s, e, &a, &gap);
    side_contact_counts(d, c, w, &b);
    if (predict(d, &a, &b, gap, squad_reaches(d, s, d->en[e].x, d->en[e].z), contact_closes(d, e, s), &m) != 0 ||
        !(m < d->plan->retreat_margin))
        return 0;
    lost(d);
    return 1;
}

static void raid_step(MDEC* d, int s, int best, MWEIGH* w)
{
    IMPAI_SQUAD* q = &d->st->sq[s];
    const int push = (q->flags & RAID_DIVE) ||
                     dist(d->sq[s].x, d->sq[s].z, q->tx * 32 + 16, q->tz * 32 + 16) <= (uint32_t)d->sq[s].range + RAID_PUSH_PX;
    RPACK p;
    RTARGET t = { 0, 0, (uint16_t)WQ_NONE, (uint16_t)WQ_NONE };
    int k;
    if (!push) {
        pack_of(d, s, &p);
        for (k = 0; k < d->narmy && d->army[k].sq != s; k++) {}
        if (best >= 0 && contact_hunts(d, best) && raid_caught(d, s, best, w)) {
            if (k < d->narmy && raid_dive(d, &p, d->army[k].type, d->army[k].x, d->army[k].z, &t)) {
                if ((t.x >> 5 != q->tx || t.z >> 5 != q->tz || t.slot != q->target) &&
                    become(d, s, IMPAI_SQ_RAID, t.x, t.z, t.slot) != s)
                    return;
                q->flags = RAID_DIVE;
            }
        } else if ((raid_closed(d, q->tx * 32 + 16, q->tz * 32 + 16) ||
                    !raid_estimate(d, &p, q->tx * 32 + 16, q->tz * 32 + 16, raid_target_type(d, q->target))) &&
                   raid_next(d, s) <= 0) {
            back_to_form(d, s);
            return;
        }
    }
    if (best >= 0 && contact_economy(d, best)) {
        d->sq[s].contact = best;
        d->sq[s].trade = d->plan->raid_trade;
    }
}

/* 1 when army unit k of FORM squad `form` raids: of the type `fast`, or under THE RUSH'S RAIDS (`rush`) of the
   raider or the scout class as well (the rush's type, THE RAIDER'S PICK, may be of the assault class) */
static int raider_of(const MDEC* d, int k, int form, uint16_t fast, int rush)
{
    const MUNIT* u = &d->army[k];
    if (u->sq != form) return 0;
    return u->type == fast || (rush && (u->klass == IMPAI_K_LRAIDER || u->klass == IMPAI_K_LSCOUT));
}

/* RAIDS: while fewer than IMPAI_RAIDS_MAX raid squads go, up to RAID_MAX units of one type of a land FORM squad --
   THE RAIDER'S PICK (impai_tinfo.c) of its types, faster than THE LINE'S SPEED and then the strongest on the ground
   for its cost, never the fastest whatever it deals: Escalation's Jethro outran its Warriors and hits the ground
   for 31 --, at least the plan's raid_min, go for THE RAID'S TARGET (raid_pick) from the FORM squad's
   centroid; under the raid rules (THE RUSH'S RAIDS) prod_min..prod_max of the raider and scout classes (THE PACK),
   for THE FLANK POINT with no target known, and none while THE RAID'S ESTIMATE refuses every target */
static void raid(MDEC* d)
{
    int k, raids = 0, form = -1, s, n = 0, first = -1, r;
    const int rush = raid_rules(d), pack = rush && d->plan->prod_min;
    RTARGET t;
    RPACK p;
    const int least = pack ? d->plan->prod_min : d->plan->raid_min;
    const int most = pack && d->plan->prod_max && d->plan->prod_max < RAID_MAX ? d->plan->prod_max : RAID_MAX;
    /* THE HOME RESERVE: the pack's raiders come from those past the plan's prod_home, which stay in FORM for THE
       BASE'S DEFENCE. Past the rush only: the rush's packs take every raider (THE RUSH'S RAIDS), and a style with
       no rush_t holds the reserve from the start */
    const int home = pack && !rush_on(d) ? d->plan->prod_home : 0;
    uint16_t fast = 0;
    int32_t x = 0, z = 0, ox = 0, oz = 0;
    for (k = 0; k < IMPAI_SQUADS; k++) {
        raids += d->st->sq[k].task == IMPAI_SQ_RAID;
        if (d->st->sq[k].task == IMPAI_SQ_FORM && d->st->sq[k].layer == TASIM_LAYER_LAND) form = k;
    }
    if (raids >= IMPAI_RAIDS_MAX || op_full(d) || form < 0 || !d->in->view || !d->in->view->threat)
        return;
    {
        uint16_t types[RAID_TYPES];
        int nt = 0, i;
        for (k = 0; k < d->narmy; k++) {
            if (d->army[k].sq != form || d->army[k].type >= d->in->nti) continue;
            for (i = 0; i < nt && types[i] != d->army[k].type; i++) {}
            if (i == nt && nt < RAID_TYPES) types[nt++] = d->army[k].type;
        }
        if ((k = impai_raider_pick(d->q, d->in->ti, d->in->nti, types, nt,
                                   impai_line_speed(d->q, d->in->ti, d->in->nti))) > 0)
            fast = (uint16_t)k;
    }
    for (k = 0; k < d->narmy; k++)
        if (raider_of(d, k, form, fast, rush)) {
            if (first < 0 || d->army[k].speed < d->army[first].speed) first = k;
            n++;
        }
    if (first >= 0) fast = d->army[first].type;
    if (n - home < least || !mil_maps(d)) return;
    for (s = 0; s < IMPAI_SQUADS && d->st->sq[s].task != IMPAI_SQ_FREE; s++) {}
    if (s == IMPAI_SQUADS) return;
    memset(&p, 0, sizeof p);
    for (k = 0; k < d->narmy && p.n < most && p.n < n - home; k++)
        if (raider_of(d, k, form, fast, rush)) pack_add(d, &p, k);
    if ((r = raid_pick(d, s, &p, fast, d->army[first].x, d->army[first].z, d->sq[form].x, d->sq[form].z, &t)) > 0) {
        x = t.x;
        z = t.z;
    } else if (r < 0 || !rush || !raid_flank(d, fast, d->army[first].x, d->army[first].z, other_raid(d, s, &ox, &oz), ox,
                                             oz, &x, &z)) {
        return;
    } else {
        t.slot = (uint16_t)WQ_NONE;
    }
    d->st->sq[s].layer = TASIM_LAYER_LAND;
    /* never leaves members in a squad that holds no task: THE ATTENTION was tested above, and any refusal ends
       the raid before a member joins */
    if (become(d, s, IMPAI_SQ_RAID, x, z, t.slot) != s) return;
    for (k = 0; k < p.n; k++) {
        MUNIT* u = &d->army[p.k[k]];
        d->sq[form].n--;
        d->sq[form].value -= u->value;
        d->sq[form].sx -= u->x;
        d->sq[form].sz -= u->z;
        join(d, u, s);
        d->sq[s].n++;
        d->sq[s].value += u->value;
        d->sq[s].sx += u->x;
        d->sq[s].sz += u->z;
    }
    d->sq[s].range = p.range;
    d->sq[s].speed = p.speed;
    d->sq[s].x = (int32_t)(d->sq[s].sx / d->sq[s].n);
    d->sq[s].z = (int32_t)(d->sq[s].sz / d->sq[s].n);
    d->sq[s].contact = -1;
    d->st->sq[s].n = (uint8_t)p.n;
    d->st->raid_bx[s] = (int16_t)(d->sq[s].x >> 5);
    d->st->raid_bz[s] = (int16_t)(d->sq[s].z >> 5);
    d->out->raids++;
}

/* 1 when scout u reaches the start position (x, z): it reaches the start's block (unit_reaches), or it is of the sea
   layer and a block of its own component lies within SUB_BLOCKS of it -- the substitute it travels to (point_for)
   and arrives at (scout_step). WHY THE SEA'S SUBSTITUTE: a start is where a commander stood, on land, so no ship
   reaches one, and from the nearest water a ship sees the shore. RESIDUAL: the substitute may lie past the ship's
   sight of the start; with the substitutes' cache full (SUB_CACHE) a start counts as not reached that decision. */
static int scout_reaches(MDEC* d, const MUNIT* u, int32_t x, int32_t z)
{
    if (unit_reaches(d, u->type, u->x, u->z, x, z)) return 1;
    return u->layer == TASIM_LAYER_SEA && point_for(d, u->type, u->x, u->z, &x, &z) > 0;
}

/* The next scouting point of scout u: start positions round the list from scout_next, those that can hold no
   enemy's base (THE FOE'S STARTS) and every one the unit does not reach (scout_reaches) skipped -- first those whose
   sweep cell no army unit of the seat has stood in (THE STARTS LOOKED AT, est_start), then any --, at most 2 nstarts
   looks; -1 for none, scout_next unchanged. WHY FIRST: a trip ends at its first contact, so a start the round order
   put third was never reached on Trout Farm while the trips looked at the same two again (est_start). BOUND:
   scout_next is recorded state, taken modulo the count before it indexes the list. */
static int next_point(MDEC* d, const MUNIT* u)
{
    int n, pass;
    for (pass = 0; pass < 2; pass++)
        for (n = 0; n < d->nstarts; n++) {
            const int k = (d->st->scout_next % d->nstarts + n) % d->nstarts;
            if (!start_foe(d, k) || (!pass && d->st->swept[sweep_cell(d, d->starts[k].x, d->starts[k].z)]) ||
                !scout_reaches(d, u, d->starts[k].x, d->starts[k].z))
                continue;
            d->st->scout_next = (uint8_t)((k + 1) % d->nstarts);
            return k;
        }
    return -1;
}

/* the start positions that can hold an enemy's base (THE FOE'S STARTS) that scout u reaches (scout_reaches) */
static int starts_reached(MDEC* d, const MUNIT* u)
{
    int k, n = 0;
    for (k = 0; k < d->nstarts; k++)
        n += start_foe(d, k) && scout_reaches(d, u, d->starts[k].x, d->starts[k].z);
    return n;
}

/* THE BASE'S EDGE (the owner's rule, 2026-12-02: the scouting defines the shape of the enemy's whole base and
   knows it). AN ENEMY CELL is a sweep cell holding an identified enemy structure of the picture, seen now or
   remembered. AN EDGE CELL is a sweep cell that is none and touches one (its eight neighbours); A GUESSED CELL
   is one that is none and holds an assumed extractor (THE ASSUMED EXTRACTORS), an outpost the ring would not
   grow to. Either is OPEN until an army unit of the seat stood in it, or a leg to it ended, within IMPAI_EDGE_T
   ticks (IMPAI_MIL.swept, whose readers take a given-up cell as looked at). While no cell is open every enemy
   cell is ringed by cells the seat looked at lately and every guess was looked at: the shape is known. A
   structure found in an open cell makes it an enemy cell and its own neighbours the edge, so the ring grows
   until it closes round the whole base.
   THE EDGE SCOUT: while the estimate rests on an enemy structure, a unit of the layer's scout class in a FORM
   squad (edge_pick; land first, then sea) goes as a SCOUT squad of one to the open cell of least ground threat
   that it reaches, the nearest of those (edge_goal), whatever operation is out -- the scout class is the seat's
   one expendable unit (THE SCOUT IS ONE), no army unit --, and from each cell to the next, so it walks the ring
   where the seat knows no defence before it tries the rest. Its legs are not counted (SCOUT_EDGE in the squad's
   flags); each has the task's lifetime to itself.
   INVARIANT, an ordering: every leg ends with its cell stamped -- on arrival (scout_step), when its lifetime
   ends (tasks) and when the scout dies on it (squads) --, so no cell is a leg's goal twice within IMPAI_EDGE_T
   and a scout makes at most IMPAI_SWEEP legs in that long. A cell the scout died for is known as far as the
   seat can know it: something there kills scouts.
   MEASURED 2026-12-02, engine, six twenty-minute games a row against a static base of 49 missile towers and 31
   extractors, 22 of them off the straight line between the starts: of those the seat killed 4.5 (RUSH) and 5.7
   (ECONOMY) before THE BASE'S EDGE, THE KNOWN FIRST (raid_pick) and THE SCOUT WITH THE PACK (impai_econ.c), and 6.8
   and 11.8 with the three.
   RESIDUAL: a cell whose centre block the scout's class does not reach stays open and is no leg's goal; standing
   in a cell is taken for seeing it, which a cell wider than the scout's sight does not give; the way to a cell
   goes round the ground threat the seat knows (way_travel) and none it has not seen, and a scout in a FORM squad
   can be taken into a raid's pack first.
   BOUND: the enemy rows once, IMPAI_SWEEP cells each with eight neighbours and one label read. */
/* 1 when sweep cell c was looked at within IMPAI_EDGE_T: its stamp set, not past now (recorded data) */
static int edge_known(const MDEC* d, int c)
{
    const uint32_t s = d->st->swept[c], now = sweep_stamp(d);
    return s && s <= now && now - s <= IMPAI_EDGE_T / 64;
}

/* the edge scout's next cell (THE BASE'S EDGE): of the open cells -- an edge cell, or one holding an assumed
   extractor -- that scout u reaches, the one of least ground threat at its centre, ties to the nearest u, then to
   the lower cell: its centre into (*x, *z), 1; 0 for none */
static int edge_goal(const MDEC* d, const MUNIT* u, int32_t* x, int32_t* z)
{
    uint8_t held[IMPAI_SWEEP], guess[IMPAI_SWEEP];
    const int n = spots_known(d);
    uint64_t bt = 0, th;
    uint32_t bd = 0;
    int k, c, found = 0;
    memset(held, 0, sizeof held);
    memset(guess, 0, sizeof guess);
    for (k = 0; k < d->nen; k++)
        if (!d->en[k].mobile && d->en[k].type != WQ_NONE) held[sweep_cell(d, d->en[k].x, d->en[k].z)] = 1;
    for (k = 0; k < n; k++) {
        int32_t px, pz;
        if (spot_assumed(d, &d->in->view->clusters[k], &px, &pz)) guess[sweep_cell(d, px, pz)] = 1;
    }
    for (c = 0; c < IMPAI_SWEEP; c++) {
        const int cx = c % IMPAI_SWEEP_SIDE, cz = c / IMPAI_SWEEP_SIDE;
        int32_t px, pz;
        uint32_t y;
        int i, j, open = guess[c];
        if (held[c] || edge_known(d, c)) continue;
        for (j = cz > 0 ? cz - 1 : 0; j <= cz + 1 && j < IMPAI_SWEEP_SIDE; j++)
            for (i = cx > 0 ? cx - 1 : 0; i <= cx + 1 && i < IMPAI_SWEEP_SIDE; i++)
                open |= held[j * IMPAI_SWEEP_SIDE + i];
        if (!open) continue;
        sweep_centre(d, c, &px, &pz);
        th = ground_threat(d, px, pz);
        y = dist(px, pz, u->x, u->z);
        if ((found && (th > bt || (th == bt && y >= bd))) || !unit_reaches(d, u->type, u->x, u->z, px, pz)) continue;
        found = 1;
        bt = th;
        bd = y;
        *x = px;
        *z = pz;
    }
    return found;
}

/* THE EDGE SCOUT of layer L: the dearest unit of L's scout class in a FORM squad; -1 none. BOUND: the army */
static int edge_pick(const MDEC* d, unsigned L)
{
    const unsigned sk = L == TASIM_LAYER_LAND ? IMPAI_K_LSCOUT : IMPAI_K_SSCOUT;
    int k, pick = -1;
    for (k = 0; k < d->narmy; k++) {
        const MUNIT* u = &d->army[k];
        if (u->layer != L || u->klass != sk || u->sq >= IMPAI_SQUADS || d->st->sq[u->sq].task != IMPAI_SQ_FORM)
            continue;
        if (pick < 0 || u->value > d->army[pick].value) pick = k;
    }
    return pick;
}

/* 1 when u is at least half its maximum health (THE LAYER'S LAST HEALTHY UNIT, scout_pick) */
static int healthy(const MUNIT* u) { return 2 * (int64_t)u->hp >= (int64_t)u->hp_max; }

/* the scout of layer L (scouting): the dearest unit of L's scout class (IMPAI_K_LSCOUT, IMPAI_K_SSCOUT) in a FORM
   squad, else the cheapest of L's FORM units among the fastest quarter of their speeds; -1 none. The air scout
   class is in no FORM squad (THE AIR SCOUT IS SCOUT ONLY), so the air layer's scout is the fallback's.
   THE LAYER'S LAST HEALTHY UNIT: while the estimate rests on an enemy structure -- L's wave, forming or waiting
   in its FORM squad, has a goal known --, the scout is never L's only healthy army unit (healthy: at least half
   its maximum health, whatever its squad): the pick then takes only a unit below that, and none when there is
   none. A unit of a scout class is never held, nor counted among the healthy: scouts are expendable (the owner's
   decision, 2026-11-17). While nothing is known the wave's goal is a guess and the scout is how it gets a real
   one, so a navy of one healthy ship still scouts: on an island a sea layer's wave is one median unit (form_attack), so a rule
   that held a forming wave's only unit whatever was known would never scout with it, the state scouting's WHY
   measured (no enemy seen to the cap). WHY: on Gods of War the scout took the second of the seat's two
   destroyers, its one healthy unit, the first at 750 of 3 150 hp, east across the map from GameTime 15 600 to
   the cap while the enemy's tower and commander were known (MEASURED 2026-11-17, exploit-naval-turtle at
   75236135's code). BOUND: the army three times. */
static int scout_pick(const MDEC* d, unsigned L)
{
    const unsigned sk = L == TASIM_LAYER_LAND ? IMPAI_K_LSCOUT : L == TASIM_LAYER_SEA ? IMPAI_K_SSCOUT : IMPAI_K_ASCOUT;
    int k, pick = -1, fit = 0, keep;
    int32_t fastest = 0;
    for (k = 0; k < d->narmy; k++) {
        const MUNIT* u = &d->army[k];
        if (u->layer != L) continue;
        fit += healthy(u) && u->klass != sk;
        if (u->sq < IMPAI_SQUADS && d->st->sq[u->sq].task == IMPAI_SQ_FORM && u->speed > fastest) fastest = u->speed;
    }
    keep = d->est_struct && fit <= 1;
    for (k = 0; k < d->narmy; k++) {
        const MUNIT* u = &d->army[k];
        if (u->sq >= IMPAI_SQUADS || d->st->sq[u->sq].task != IMPAI_SQ_FORM || u->layer != L) continue;
        if (keep && healthy(u) && u->klass != sk) continue;
        if (u->klass == sk) {
            if (pick < 0 || d->army[pick].klass != sk || u->value > d->army[pick].value) pick = k;
        } else if (u->speed * 4 >= fastest * 3 && (pick < 0 || (d->army[pick].klass != sk &&
                                                                 u->value < d->army[pick].value))) {
            pick = k;
        }
    }
    return pick;
}

/* squad s, FREE, sent as a SCOUT squad of army unit `pick` alone to (x, z); `pick` from its squad, or from none
   (an air scout, THE AIR SCOUT IS SCOUT ONLY) */
static void send_scout(MDEC* d, int s, int pick, int32_t x, int32_t z)
{
    MUNIT* u = &d->army[pick];
    const int from = u->sq;
    if (from < IMPAI_SQUADS) {
        d->sq[from].n--;
        d->sq[from].value -= u->value;
        d->sq[from].sx -= u->x;
        d->sq[from].sz -= u->z;
    }
    d->st->sq[s].layer = u->layer;
    become(d, s, IMPAI_SQ_SCOUT, x, z, (uint16_t)WQ_NONE);
    join(d, u, s);
    d->sq[s].n = 1;
    d->sq[s].value = u->value;
    d->sq[s].x = u->x;
    d->sq[s].z = u->z;
    d->sq[s].range = u->range;
    d->sq[s].speed = u->speed;
    d->sq[s].contact = -1;
    d->st->sq[s].n = 1;
    d->out->scouts++;
}

/* THE EYES' DISC: the engine's sight (the stamp 0x482270) lights the offsets of los.tdf's TABLE R around the unit's
   block, R = SightDistance / 32 held to numtables - 1 (0x48232E..0x48233A), which is 8 blocks under stock's numtables
   9 (engine/map.md, *The sight table and the stamp*): a Chebyshev radius of R that the table does not fill (TABLE8
   lights 212 of the square's 288 offsets). The disc dx^2 + dz^2 <= R^2 lies inside every TABLE1..TABLE12 of stock's
   los.tdf and of Escalation's, each offset taken in the loader's four images (MEASURED 2026-11-17 over both files).
   A content whose numtables is above 9 lets sight past 8 blocks; the test holds R to 8 all the same, so there it
   claims less than the engine lights, never more. ASSUMPTION: numtables is 9 or more, as in stock's and
   Escalation's los.tdf. The brain does not read numtables, so under a content with fewer tables, whose engine
   holds R to numtables - 1 below 8, a unit of more sight than that is claimed to light up to 8 - (numtables - 1)
   blocks the engine does not -- a residual the bound below does not cover.
   THE SHEAR: the emitter 0x4825B0 centres the stamp on the row (z - h/2) >> 5, h = def+0x170 + the unit's altitude
   clamped to 0..255 (0x4825EA..0x48261C), and a unit is seen over the block of (x >> 5, (z - y/2) >> 5), y its
   altitude, a byte for anything standing on the ground (tasim_sight.c, loop 5). Each half-height is 0..127 px, so
   each row moves 0..4 blocks north of z >> 5, and the stamp's centre stands within 4 rows of the area's row either
   way. BOUND: the test is the disc of R - 4 around the unsheared blocks; any shift s of at most 4 rows keeps such an
   offset within R of the sheared centre (|v + s| <= |v| + 4), so the test claims sight only where the engine lights,
   whatever the heights, terrain aside. RESIDUAL: it claims up to 4 blocks less than the engine lights -- the exact
   row needs def+0x170, which the brain does not read: an area seen at 128 px on an axis is seen, one at 160 px is
   not. */
#define SIGHT_BLOCKS_MAX 8
#define SHEAR_BLOCKS     4      /* 127 px of a half-height, rounded up to blocks */
static int in_eyes(unsigned sight, int32_t ux, int32_t uz, int32_t x, int32_t z)
{
    const int32_t r = ((int32_t)(sight >> 5) < SIGHT_BLOCKS_MAX ? (int32_t)(sight >> 5) : SIGHT_BLOCKS_MAX) -
                      SHEAR_BLOCKS;
    const int32_t dx = (x >> 5) - (ux >> 5), dz = (z >> 5) - (uz >> 5);
    return r >= 0 && (int64_t)dx * dx + (int64_t)dz * dz <= (int64_t)r * r;
}

/* 1 when army unit u can bring its sight over (x, z) (THE BLIND SPOT): it reaches the point's block (unit_reaches),
   or its substitute (point_for) has the point in its eyes (in_eyes); -1 undecided: the substitutes' cache half full,
   the other half kept for the orders' travel this decision (orders runs after scouting). The reach is asked first,
   so a point the unit reaches is answered whatever the cache holds */
static int sees_area(MDEC* d, const MUNIT* u, int32_t x, int32_t z)
{
    int32_t sx = x, sz = z;
    int p;
    if (unit_reaches(d, u->type, u->x, u->z, x, z)) return 1;
    if (d->nsub_pt >= SUB_CACHE / 2 || (p = point_for(d, u->type, u->x, u->z, &sx, &sz)) < 0) return -1;
    return p > 0 && in_eyes(d->in->ti[u->type].sight, sx, sz, x, z);
}

/* THE AREAS: area a < nstarts is start a when it can hold an enemy's base (THE FOE'S STARTS, start_foe), area STARTS
   the enemy base's estimate when there is one; its point into (*x, *z), 0 when a is no area */
static int area_point(const MDEC* d, int a, int32_t* x, int32_t* z)
{
    if (a < d->nstarts) {
        if (!start_foe(d, a)) return 0;
        *x = d->starts[a].x;
        *z = d->starts[a].z;
        return 1;
    }
    if (a != STARTS || d->st->ebx == IMPAI_NO_ANCHOR) return 0;
    *x = d->st->ebx * 32 + 16;
    *z = d->st->ebz * 32 + 16;
    return 1;
}

/* THE AIR SCOUT'S EYES: each area (THE AREAS) an air scout of the seat has in its eyes (in_eyes, from where it flies)
   stamps IMPAI_MIL.eyed with this decision's sweep_stamp, the estimate's with its sweep cell. BOUND: the army times
   IMPAI_AREAS */
static void eye_stamp(MDEC* d, int a, int32_t x, int32_t z)
{
    d->st->eyed[a] = sweep_stamp(d);
    if (a == STARTS) d->st->eyed_cell = (uint8_t)sweep_cell(d, x, z);
}

static void air_eyes(MDEC* d)
{
    int k, a;
    for (k = 0; k < d->narmy; k++) {
        const MUNIT* u = &d->army[k];
        if (!scout_only(u)) continue;
        for (a = 0; a < IMPAI_AREAS; a++) {
            int32_t x, z;
            if (area_point(d, a, &x, &z) && in_eyes(d->in->ti[u->type].sight, u->x, u->z, x, z)) eye_stamp(d, a, x, z);
        }
    }
}

/* THE LEG TRIED: a leg that outlived its task stamps the areas at its block as THE AIR SCOUT'S EYES would, so they
   need no look until IMPAI_EYED_REFRESH. BOUND: an area the scout cannot get over (anti-air, a leg it never ends)
   costs one leg a refresh, not a loop out and home for the rest of the game */
static void leg_tried(MDEC* d, int tx, int tz)
{
    int a;
    for (a = 0; a < IMPAI_AREAS; a++) {
        int32_t x, z;
        if (area_point(d, a, &x, &z) && x >> 5 == tx && z >> 5 == tz) eye_stamp(d, a, x, z);
    }
}

/* 1 when area a, at (x, z), was in an air scout's eyes within IMPAI_EYED_REFRESH (THE AIR SCOUT'S EYES): its stamp
   set, not past now, and for the estimate taken in the cell the estimate is in now. A stamp k stands for GameTime
   k x 64, and 1 for 0 (sweep_stamp writes 1 for the first 64 ticks) */
static int eyed_fresh(const MDEC* d, int a, int32_t x, int32_t z)
{
    const uint32_t t = d->st->eyed[a] > 1 ? (uint32_t)d->st->eyed[a] * 64u : 0u;
    if (!d->st->eyed[a] || t > d->now || d->now - t > IMPAI_EYED_REFRESH) return 0;
    return a != STARTS || d->st->eyed_cell == sweep_cell(d, x, z);
}

/* THE BLIND SPOT (the owner's decisions, 2026-11-17; research/notes/impai/decisions.md, *One air scout a seat*): the
   areas (THE AREAS) that need the air scout, as a mask, bit a for area a: those no land or sea army unit of the
   seat can bring its sight over (sees_area) and no air scout had in its eyes within IMPAI_EYED_REFRESH
   (eyed_fresh) -- RE-FLY ONLY WHEN NEEDED. An undecided answer ends the walk, so no area is called blind on a
   capacity; an area eyed lately is not asked at all, so the substitutes' cache goes to the areas that are not, and
   a start that stays empty (an unseated level's, or one an ally watches) is looked at once a refresh, not at every
   decision. A seat with no land or sea army unit is blind to every area. WHY: on Gods of War the enemy commander
   and its west tower stand ~370 and ~415 px from the nearest water the seat's ships sail, past the 256 px any
   unit's eyes reach on an axis, so nothing the seat bought saw them to the cap (MEASURED 2026-11-17,
   exploit-naval-turtle at bca430ab). The seat's builders and commander are not weighed. BOUND: IMPAI_AREAS areas,
   each against BLIND_KEYS army units of distinct (type, component), one sees_area each; a unit past the keys is
   not weighed, which can only call an area blind. */
#define BLIND_KEYS 16
static uint32_t blind_spot(MDEC* d)
{
    int16_t key[BLIND_KEYS];
    int nkey = 0, k, j, a, r = 0;
    uint32_t need = 0;
    for (k = 0; k < d->narmy && nkey < BLIND_KEYS; k++) {
        const MUNIT* u = &d->army[k];
        const int lu = d->in->reach ? impai_reach_at(d->in->reach, d->in->ti[u->type].mclass, u->x >> 5, u->z >> 5) : 0;
        if (u->layer != TASIM_LAYER_LAND && u->layer != TASIM_LAYER_SEA) continue;
        for (j = 0; j < nkey; j++) {
            const MUNIT* v = &d->army[key[j]];
            if (v->type == u->type &&
                (d->in->reach ? impai_reach_at(d->in->reach, d->in->ti[v->type].mclass, v->x >> 5, v->z >> 5) : 0) == lu)
                break;
        }
        if (j == nkey) key[nkey++] = (int16_t)k;
    }
    for (a = 0; a < IMPAI_AREAS; a++) {
        int32_t px, pz;
        if (!area_point(d, a, &px, &pz) || eyed_fresh(d, a, px, pz)) continue;
        for (j = 0; j < nkey && !(r = sees_area(d, &d->army[key[j]], px, pz)); j++) {}
        if (j == nkey) need |= 1u << a;
        else if (r < 0) break;
    }
    return need;
}

/* the area of mask `need` (THE BLIND SPOT) nearest (x, z), its point into (*nx, *nz), ties to the lower index; 0
   when the mask holds none */
static int need_nearest(const MDEC* d, uint32_t need, int32_t x, int32_t z, int32_t* nx, int32_t* nz)
{
    int a, got = 0;
    uint32_t best = 0;
    for (a = 0; a < IMPAI_AREAS; a++) {
        int32_t px, pz;
        uint32_t y;
        if (!(need >> a & 1u) || !area_point(d, a, &px, &pz)) continue;
        y = dist(x, z, px, pz);
        if (!got || y < best) {
            got = 1;
            best = y;
            *nx = px;
            *nz = pz;
        }
    }
    return got;
}

static int task_over(const MDEC* d, int s);

/* THE AIR SCOUT'S TRIP (the owner's decisions, 2026-11-17; decisions.md, *One air scout a seat*), at each decision
   after the tasks: the eyes stamped (air_eyes) and the areas that need a look found (blind_spot), which stamps
   IMPAI_MIL.blind_t for the economy (THE SCOUT FIRST). With no trip under way and an area in need, the dearest air
   scout in no squad goes as a SCOUT squad of one to the area nearest it. A trip's leg ends when the leg's point is
   in its eyes; it goes on to the area in need nearest it, and with none left it turns home, to the rally point
   (flags ASCOUT_HOME), where it is let go of (ascout_release) and waits in no squad until an area needs it again;
   one on its way home turns back out to an area in need. A leg that outlives its task (THE TASK'S LIFETIME, a leg's
   lifetime counted from the leg's start) turns home and stamps its area tried (leg_tried), so the way home turns
   out only to another area in need; the trip home outlived ends it there. Only a unit of
   class IMPAI_K_ASCOUT ever makes this trip: a seat without one sends no aircraft to a blind area, so an air army
   is never detached a fighter at a time. BOUND: blind_spot once, the army a few times, one squad written. */
#define ASCOUT_HOME 0xFF        /* IMPAI_SQUAD.flags of an air scout's trip on its way home                 */
static void air_scout(MDEC* d)
{
    uint32_t need;
    int s, m = -1, k, over;
    int32_t x, z;
    IMPAI_SQUAD* q;
    const MUNIT* u;
    air_eyes(d);
    need = blind_spot(d);
    if (need) d->st->blind_t = d->now ? d->now : 1;
    for (s = 0; s < IMPAI_SQUADS; s++)
        if (d->st->sq[s].task == IMPAI_SQ_SCOUT && (m = ascout_member(d, s)) >= 0) break;
    if (s == IMPAI_SQUADS) {
        int pick = -1;
        if (!need) return;
        for (k = 0; k < d->narmy; k++)
            if (scout_only(&d->army[k]) && d->army[k].sq >= IMPAI_SQUADS &&
                (pick < 0 || d->army[k].value > d->army[pick].value))
                pick = k;
        if (pick < 0 || !need_nearest(d, need, d->army[pick].x, d->army[pick].z, &x, &z)) return;
        for (s = 0; s < IMPAI_SQUADS && d->st->sq[s].task != IMPAI_SQ_FREE; s++) {}
        if (s < IMPAI_SQUADS) send_scout(d, s, pick, x, z);
        return;
    }
    q = &d->st->sq[s];
    u = &d->army[m];
    over = task_over(d, s);
    if (q->flags != ASCOUT_HOME && !over &&
        !in_eyes(d->in->ti[u->type].sight, u->x, u->z, q->tx * 32 + 16, q->tz * 32 + 16))
        return;
    if ((q->flags == ASCOUT_HOME || !over) && need_nearest(d, need, u->x, u->z, &x, &z)) {
        q->flags = (uint8_t)(q->flags == ASCOUT_HOME ? 0 : q->flags < ASCOUT_HOME - 1 ? q->flags + 1 : q->flags);
        q->tx = (int16_t)(x >> 5);
        q->tz = (int16_t)(z >> 5);
        q->since = d->now;
        return;
    }
    if (q->flags != ASCOUT_HOME) {
        if (over) leg_tried(d, q->tx, q->tz);
        q->flags = ASCOUT_HOME;
        q->tx = (int16_t)(d->rx >> 5);
        q->tz = (int16_t)(d->rz >> 5);
        q->since = d->now;
        return;
    }
    if (over || dist(u->x, u->z, d->rx, d->rz) <= ARRIVE_PX) ascout_release(d, s);
}

/* SCOUTING: THE AIR SCOUT'S TRIP first (air_scout); then every scout_period, or while the estimate rests on no
   enemy structure, and with no land or sea scout out: the scout of the first layer, in the order land, sea, air,
   that has a start to go to (scout_pick, next_point) goes as a squad of one to the start positions that can hold an
   enemy's base (THE FOE'S STARTS), from scout_next on, round the list, those no army unit has stood in first, of
   those it reaches; with none in any layer it does not go -- the air too while an air squad scouts. Once its legs
   have visited every start it reaches, the next leg is the sweep's cell (sweep_goal) with ties to the nearest the
   scout. It ends at the third point or with no point left it reaches, never at a contact: a scout is expendable
   and goes as deep as its legs go (the owner's decision, 2026-11-17), so on the sea a leg to a start ashore is a
   peek at the shore and the next leg pulls it away. The air scout is never this scout: it is in no FORM squad.
   THE SCOUT'S LAYER: land first, so a seat whose land army reaches a start scouts with it; the sea and the air only
   when no land scout has a start to go to, so a seat whose land army reaches no start still learns where the enemy
   stands. WHY: on Gods of War, whose starts stand on islands, no land unit reached a start, so the seat sent no
   scout and saw no enemy to the cap, a submarine and a destroyer of its own at home (MEASURED 2026-11-17,
   exploit-naval-turtle at 5e4e9c24: scouts=0, enemies_max=0 at GameTime 20 000).
   ONE SCOUT SQUAD besides the air scout's trip: normalise sends a second back to FORM. BOUND: air_scout, three picks,
   each the army three times, and at most three next_point. */
static void scouting(MDEC* d)
{
    static const uint8_t LAYERS[] = { TASIM_LAYER_LAND, TASIM_LAYER_SEA, TASIM_LAYER_AIR };
    int k = -1, s, l, pick = -1, air_out = 0;
    air_scout(d);
    for (s = 0; s < IMPAI_SQUADS; s++)
        if (d->st->sq[s].task == IMPAI_SQ_SCOUT && ascout_member(d, s) < 0) {
            if (d->st->sq[s].layer != TASIM_LAYER_AIR) return;
            air_out = 1;
        }
    if (d->est_struct) {                        /* THE BASE'S EDGE: the edge scout goes whatever else is out */
        int32_t x, z;
        for (s = 0; s < IMPAI_SQUADS && d->st->sq[s].task != IMPAI_SQ_FREE; s++) {}
        for (l = 0; l < 2 && s < IMPAI_SQUADS; l++)
            if ((pick = edge_pick(d, LAYERS[l])) >= 0 && edge_goal(d, &d->army[pick], &x, &z)) {
                send_scout(d, s, pick, x, z);
                d->st->sq[s].flags = SCOUT_EDGE;
                d->st->scout_t = d->now;
                return;
            }
    }
    if (d->nstarts < 2 || (d->st->scout_t && d->now - d->st->scout_t < d->plan->scout_period && d->est_struct)) return;
    /* THE OPERATIONS ARE THE EYES: while the estimate rests on an enemy structure and a RAID or an ATTACK the
       attention counts is out (ops), no scout leaves -- the operation stands in the enemy's ground and sees it,
       and the scout is a FORM unit the home then keeps. A scout already out ends its legs. In THE LEAD no
       operation counts (finish_exempt), so the scout goes on looking for what is left. WHY: under the raid
       rules a raid is out at almost every decision, and a scout every scout_period takes one unit of a FORM
       squad of two -- 0.8-1.0 army units in a SCOUT squad at every sample from GameTime 6 000 to 36 000,
       0.5-0.9 of them lost each 9 000 ticks (MEASURED 2026-11-29, coarse simulator, 128 games on four
       two-seat land maps). With the rule against without it, both seats one style (128 games a style): wins
       47 : 35 (RUSH) and 46 : 43 (ECONOMY); RUSH's extractors at 18 000 4.7 against 3.9, at 27 000 its army alive 11
       against 8.5 and its metal income 9.0 against 7.1. RESIDUAL: a third seat's base, or an expansion no raid
       passes, is found only when no operation is out or by THE SWEEP of an ATTACK; round a base the seat
       knows, THE BASE'S EDGE sends the scout class all the same. */
    if (d->est_struct && ops(d) > 0) return;
    for (s = 0; s < IMPAI_SQUADS && d->st->sq[s].task != IMPAI_SQ_FREE; s++) {}
    if (s == IMPAI_SQUADS) return;
    for (l = 0, pick = -1; l < (int)(sizeof LAYERS / sizeof LAYERS[0]) && k < 0; l++)
        if ((LAYERS[l] != TASIM_LAYER_AIR || !air_out) && (pick = scout_pick(d, LAYERS[l])) >= 0)
            k = next_point(d, &d->army[pick]);
    if (k < 0) return;
    send_scout(d, s, pick, d->starts[k].x, d->starts[k].z);
    d->st->scout_t = d->now;
}

/* the scout's leg: arrived within ARRIVE_PX of the point travel sends it to (arrived: its spread point, or the
   substitute its class stops at, point_for), the next leg (SCOUTING); undecided, the leg goes on as it is. A leg
   travel gives no point, no substitute either, is arrived at once, as THE ARRIVAL reads it, so the scout does not
   stand out its lifetime short of a point it cannot go to */
static void scout_step(MDEC* d, int s)
{
    IMPAI_SQUAD* q = &d->st->sq[s];
    int32_t x = q->tx * 32 + 16, z = q->tz * 32 + 16;
    float at, total;
    int k, m;
    if (arrived(d, s, x, z, ARRIVE_PX, &at, &total) <= 0) return;
    for (m = 0; m < d->narmy && d->army[m].sq != s; m++) {}
    if (edge_leg(q)) {                          /* THE BASE'S EDGE: this cell is looked at; on to the next */
        edge_stamp(d, q);
        if (m == d->narmy || !d->est_struct || !edge_goal(d, &d->army[m], &x, &z)) {
            back_to_form(d, s);
            return;
        }
        q->tx = (int16_t)(x >> 5);
        q->tz = (int16_t)(z >> 5);
        q->since = d->now;
        return;
    }
    if (++q->flags >= SCOUT_LEGS || d->nstarts < 2 || m == d->narmy) {
        back_to_form(d, s);
        return;
    }
    {
        const MUNIT* u = &d->army[m];
        if (q->flags < starts_reached(d, u)) {
            if ((k = next_point(d, u)) < 0) {
                back_to_form(d, s);
                return;
            }
            x = d->starts[k].x;
            z = d->starts[k].z;
        } else if (!sweep_goal(d, s, u->x, u->z, &x, &z)) {
            back_to_form(d, s);
            return;
        }
    }
    q->tx = (int16_t)(x >> 5);
    q->tz = (int16_t)(z >> 5);
}

/* THE TASK'S LIFETIME: a RAID, RETREAT or SCOUT squad, and a DEFEND squad with no contact in its reach, goes back
   to FORM once now - since passes task_timeout + its travel, so task_timeout is the plan's time AT the task's
   point. The travel is TRAVEL_K times the straight line from the rally point to the task's point at the squad's
   slowest member's maxvelocity (MSQ.speed, 16.16 px a tick), held to TRAVEL_CAP; a speed of 0 takes TRAVEL_CAP.
   A RETREAT's point is the rally point itself, so its travel is THE WHOLE WAY HOME: from the point its retreat
   began -- its centroid then, which it keeps in tx, tz (become), or the farther point of a squad that joined it,
   which starts its lifetime again -- to the rally point. Measured from the rally point to itself it would be 0,
   and a wave recalled from farther than it walks in task_timeout -- 3 430 px at 1.27 px a tick, the retail land
   median, at Hard's 2 700 -- would end its retreat on the way home, become FORM out there and could leave again
   as a wave; measured from the way still left at each decision, it would end at (T + 2 W / v) / 3 of a way W,
   short of home whenever W passes v T.
   INVARIANT, a bound on a recorded tick difference: after every decision no RAID, RETREAT or SCOUT squad, nor a
   DEFEND squad with no contact in its reach, has held its task longer than task_timeout + TRAVEL_CAP (every squad
   is looked at in every decision; a DEFEND in a fight stays in it), so no point it cannot reach parks it -- a sea
   RETREAT whose rally point is on land, a SCOUT leg it never arrives at, a DEFEND whose threat stays out of its
   reach. Counted from the launch alone, the timeout recalled the slow half of a wave before it crossed the map: at
   0.8 px a tick (CORLEVLR) Pin Cushion's 2 913 px take 3 641 ticks against Hard's 2 700, Trout Farm's 4 742 px
   5 928 against Easy's 5 400 (b7 r1, from the FBIs' maxvelocity). An ATTACK has no lifetime: its goal is chosen
   again at every decision among the points the squad reaches (wave_goal), and it ends by retreat or on arriving
   with nothing to attack and no goal it has not arrived at (move_on); a goal it stops coming nearer is given up
   after the same allowance, task_timeout + its travel (THE GOAL'S PROGRESS), so no point parks it either. */
#define TRAVEL_K   2
#define TRAVEL_CAP 16200        /* ticks, nine game minutes [hand-written: the bar's to move, as TRAVEL_K]   */
static uint32_t travel_ticks(const MDEC* d, int s)
{
    const IMPAI_SQUAD* q = &d->st->sq[s];
    const uint32_t way = q->task == IMPAI_SQ_RETREAT ? dist(q->tx * 32 + 16, q->tz * 32 + 16, d->rx, d->rz)
                                                     : dist(d->rx, d->rz, q->tx * 32 + 16, q->tz * 32 + 16);
    int64_t t;
    if (d->sq[s].speed <= 0) return TRAVEL_CAP;
    t = (int64_t)TRAVEL_K * way * 65536 / d->sq[s].speed;
    return t < TRAVEL_CAP ? (uint32_t)t : TRAVEL_CAP;
}

static int task_over(const MDEC* d, int s)
{
    return d->now - d->st->sq[s].since > (uint32_t)d->plan->task_timeout + travel_ticks(d, s);
}

/* 1 when army unit u, the n-th member of its RETREAT squad in the army's order, has arrived where the retreat takes
   it (THE RETREAT RELEASES ON ARRIVAL) */
static int member_home(MDEC* d, MUNIT* u, int n)
{
    int32_t px, pz;
    const int p = point_home(d, u, n, &px, &pz);
    return p >= 0 && (!p || dist(u->x, u->z, px, pz) <= RALLY_PX);
}

/* THE RETREAT RELEASES ON ARRIVAL: each member of RETREAT squad s that has arrived -- within RALLY_PX of THE POINT
   HOME (point_home), or with none, stopped where it stands (travel_home); one the caches cannot answer for stays --
   joins its layer's FORM squad, and the squad holds the rest; a squad left with none is freed. INVARIANT: no member
   that has arrived waits on another, so a squad that joins the layer's RETREAT from farther out (become, which
   restarts its lifetime) holds none of the members already home. WHY: the whole squad waited for its last member, and
   every squad that fell back joined it and restarted its lifetime, so the retreat never ended while the waves kept
   falling back: 60 % of the army's value stood in RETREAT from GameTime 30 000 on bar-hota-pincushion-ca-2 at
   1a9350ea, 195 units of 414 at the cap, and 40-44 % in aa-2, ac-2 and cc-2 (MEASURED 2026-11-15, the
   recordings' s_mil every 150 ticks from 20 000). A FORM squad walks to the same points and fights what reaches
   it, which a member home has no reason not to. BOUND: the squad's members once a decision, point_home's cost
   each. */
static void release_arrived(MDEC* d, int s)
{
    int k, n = 0, form = -1;
    for (k = 0; k < d->narmy; k++) {
        MUNIT* u = &d->army[k];
        if (u->sq != s || !member_home(d, u, n++)) continue;
        if (form < 0 && (form = squad_of(d, IMPAI_SQ_FORM, d->st->sq[s].layer)) < 0) return;
        join(d, u, form);
    }
    if (form < 0) return;
    figures(d, s);
    figures(d, form);
    if (!d->sq[s].n) free_squad(d, s);
}

/* THE HOME HOLDS: a DEFEND squad whose centroid stands in THE ANCHOR BOX (in_anchor_box) while a base threat
   stands takes no field retreat: it fights its contact, and no prediction is spent on it. WHY: a RETREAT goes to
   the rally point, rally_px from the anchor towards the estimate, so a defence retreating from a raid that has
   passed the rally point walks towards the raid; a RETREAT gives no attack order (orders) and ends on arrival, and
   the next decision's defence makes the squad DEFEND again, so a home defence that kept losing its prediction went
   DEFEND, RETREAT, FORM and DEFEND with no attack order given while the raid stood in the base. Fighting rather
   than falling back, because what the walk would cost is the base itself, its builders, frames and towers. */
static int home_holds(const MDEC* d, int s)
{
    return d->st->sq[s].task == IMPAI_SQ_DEFEND && d->base_threat && in_anchor_box(d, d->sq[s].x, d->sq[s].z);
}

/* AT THE RALLY: a FORM squad whose centroid stands within RALLY_PX of the rally point, against a contact that
   threatens the base (MCONTACT.threat), takes no retreat, and no prediction is spent on it: it fights its
   contact. A FORM squad farther out is predicted, as every squad against any other contact. */
static int at_rally(const MDEC* d, int s, int c)
{
    return d->st->sq[s].task == IMPAI_SQ_FORM && d->ct[c].threat &&
           dist(d->sq[s].x, d->sq[s].z, d->rx, d->rz) <= RALLY_PX;
}

/* THE RETREAT HOME: a squad of any task that loses its prediction while every member already stands within RALLY_PX
   of the point a retreat would take it to (member_at_rally: THE POINT HOME, at the index the member takes in the
   RETREAT squad it would become or join -- become's merge keeps the army's order --, a point found) takes no
   retreat and, this decision, not the contact; the lost prediction is stamped all the same (lost, the lead's
   evidence). A FORM squad forms its wave if it would win (form_attack: its size, its goal, and the prediction
   against every enemy mobile seen now that enters its stay-or-go and the defences at the goal); a RAID and an
   ATTACK go back to FORM where they stand (back_to_form); a DEFEND keeps its task and travels home this decision
   (MSQ.held, travel_home) -- so a squad at home that has lost does not walk on at its goal. A DEFEND keeps its task
   because the defence runs before the tasks and makes a FORM squad with a threat in view DEFEND again: sent back
   to FORM, a held DEFEND went DEFEND, FORM and DEFEND at every decision, a defence counted at each. INVARIANT: a
   squad that becomes a RETREAT holds a member the release does not hand back at once, which walks, or one with no
   point (below); its members already home are handed back to FORM, where the next lost prediction holds them
   here -- so no squad whose members have points is sent back, round after round, to where it stands. A member of
   a class whose component has no block within SUB_BLOCKS of the rally -- a ship, the rally ashore with no water
   within 1 024 px -- is measured against its HOME POINT, the block of its component nearest the rally, so a lost
   sea ATTACK falls back to the water nearest home. NO POINT IS NOT HOME: a member with no point (point_home 0:
   none within HOME_BLOCKS either) is not home here, though the release reads it as arrived; held as home, a lost
   sea ATTACK went on at the force it lost to. WHY THE RETREAT HOME: without it a squad whose retreat would end where
   it stands became RETREAT, was released to FORM in the same decision and was predicted again at the next, each
   round a prediction, a retreat and a lost prediction, with no attack order and no wave formed while it stood
   where it was, for as long as a contact stood within its reach -- range and REACH_PAD -- of there: on ProTA's Lava
   Mania (bar-nota-lavamania-ca-2 at c1dc2e70) the rally stood at about (808, 2 150) px, 900 px short of the estimate,
   and from GameTime 12 000 to 40 000 FORM squads were sent back 221 times, every one within 394 px of the rally
   (median 113), and raids 108 times, 100 of them within 512 px, by contacts 411 to 845 px off; no attack was given
   from 15 262 to 38 032 and the game reached the cap at 7 009 against 50 567. On hota Red Triangle cc-1 at the
   same commit, the rally at about (4 190, 5 390) from GameTime 30 000 to 63 000, FORM squads were sent back 359
   times, 344 within 512 px of it, and raids 229 times, 147 within 512 px, by contacts a median 626 and 516 px
   off (MEASURED 2026-11-16, diagnostic builds logging each retreat, the rally from the recordings' anchor and
   estimate). A squad with a member still to walk home falls back, so a wave or a raid that meets a stronger force
   on its way still does. RESIDUAL: a squad so held may stand within reach of the contact it lost to -- artillery
   out-ranging the rally -- answered only by its units' own fire, and is predicted again at each decision, one of
   the plan's predict_max. A squad of members with no point becomes a RETREAT whose members are stopped (halt) and
   released where they stand at the next decision: it stops, it does not withdraw, and as FORM it is sent back
   every other decision while the contact stays in its reach; a stopped unit's Standby may take a target in its
   reach and, at the roam move state, chase it (the reaction 0x43B1F0, engine/orders.md) until a decision stops it
   again. BOUND: the squad's members, point_home's cost each, once a lost prediction. */
/* THE RETREAT HOME's test of army unit u, the n-th member: within RALLY_PX of THE POINT HOME (point_home), a point
   found -- not member_home, which reads no point as arrived */
static int member_at_rally(MDEC* d, MUNIT* u, int n)
{
    int32_t px, pz;
    return point_home(d, u, n, &px, &pz) > 0 && dist(u->x, u->z, px, pz) <= RALLY_PX;
}

static int retreat_home(MDEC* d, int s)
{
    const int to = task_squad(d, s, IMPAI_SQ_RETREAT);
    int k, n = 0;
    for (k = 0; k < d->narmy; k++) {
        const int sq = d->army[k].sq, i = sq == s || (to >= 0 && sq == to) ? n++ : -1;
        if (sq == s && !member_at_rally(d, &d->army[k], i)) return 0;
    }
    return 1;
}

/* Each squad, round-robin from next_squad. AN ATTACK squad's goal is chosen again first (wave_goal), before and
   whatever the contact test finds, so the goal follows what the seat knows. A RAID ends first, before the
   contact test, at its lifetime (THE TASK'S LIFETIME), when its target is no longer known, or on arrival with
   none, and one under the raid rules is then never predicted: THE HELD TARGET and THE DIVE decide it (raid_step); a SCOUT, a RETREAT and a DEFEND end at their lifetime too, a DEFEND with no contact in its reach, and a
   RETREAT's members go back to FORM one by one as they arrive at the rally point (release_arrived). Then the
   nearest contact within the squad's reach that has a member entering its stay-or-go (THE STAY-OR-GO,
   member_counts) is predicted against those members and the defences near it -- below retreat_margin the squad
   falls back to the rally point, otherwise it fights; a DEFEND squad in the anchor box (THE HOME HOLDS) and a FORM
   squad at the rally point against a base threat (AT THE RALLY) fight unpredicted, and a squad whose retreat would
   end where it stands takes no retreat and not the contact, a squad that is not FORM going back to FORM (THE
   RETREAT HOME) --, and a FORM squad with none forms
   a wave. A contact with no member that enters is no
   contact for the squad: no retreat test, no fight, and a FORM squad under aircraft it can neither hurt nor
   outrun still forms its wave. Every prediction comes out of the plan's predict_max; a squad left without one
   keeps its task. An ATTACK has no lifetime: it ends by retreat, or when it has arrived with nothing to attack
   and no goal it has not arrived at (orders, move_on), and its goal ends when it stops progressing (THE GOAL'S
   PROGRESS). COST: THE STAY-OR-GO's -- a squad's types once a
   decision, and at most FOCUS_TYPES rate calls for each enemy type its memo holds, 16 squads x 65 types x 8 =
   8 320 calls a decision; an enemy type past the memo's 65 is tested again at each of its members, which only a
   picture of more than ETYPES distinct fast mobile types reaches. */
static void tasks(MDEC* d)
{
    const IMPAI_PLAN* plan = d->plan;
    MWEIGH w;
    int i;
    for (i = 0; i < IMPAI_SQUADS; i++) {
        const int s = (d->st->next_squad + i) % IMPAI_SQUADS;
        IMPAI_SQUAD* q = &d->st->sq[s];
        int32_t gx, gz;
        uint16_t gt;
        int c, best = -1;
        uint32_t bd = 0;
        if (q->task == IMPAI_SQ_FREE || !d->sq[s].n) continue;
        squad_types(d, 1u << s, &w);
        /* THE RESET: an ATTACK whose structure target (aim) the seat no longer holds a row for, standing within
           its range and ARRIVE_PX of the target's point, destroyed it -- or saw it destroyed, a structure's row
           being dropped only when it is seen gone -- and its layer's count starts over (THE WAVE), once: the
           target is cleared. A mobile target's absence (a commander out of sight) and a full enemy list prove
           nothing, so they reset nothing. */
        if (q->task == IMPAI_SQ_ATTACK && q->target != WQ_NONE && q->flags && q->layer < TASIM_LAYERS &&
            d->nen < IMPAI_ENEMY_MAX && !target_known(d, q->target) &&
            dist(d->sq[s].x, d->sq[s].z, q->tx * 32 + 16, q->tz * 32 + 16) <= (uint32_t)d->sq[s].range + ARRIVE_PX) {
            d->st->waves[q->layer] = 0;
            q->target = (uint16_t)WQ_NONE;
            d->out->wave_resets++;
        }
        if (q->task == IMPAI_SQ_ATTACK && wave_goal(d, s, &gx, &gz, &gt)) {
            goal_to(d, s, gx, gz);
            aim(d, s, gt);
        }
        if (q->task == IMPAI_SQ_RAID && q->target == WQ_NONE) spot_found(d, s);
        if (q->task == IMPAI_SQ_RAID &&
            (task_over(d, s) || (q->target != WQ_NONE && !target_known(d, q->target)) ||
             (q->target == WQ_NONE && dist(d->sq[s].x, d->sq[s].z, q->tx * 32 + 16, q->tz * 32 + 16) <= ARRIVE_PX))) {
            /* THE CHAIN (THE RUSH'S RAIDS): a target gone or a point reached is the next target's start */
            if (task_over(d, s) || !raid_rules(d) || raid_next(d, s) <= 0) {
                back_to_form(d, s);
                continue;
            }
        }
        for (c = 0; c < d->nct; c++) {
            const uint32_t x = to_contact(d, s, c);
            if (x <= (uint32_t)d->sq[s].range + REACH_PAD && (best < 0 || x < bd) && contact_counts(d, c, &w)) {
                best = c;
                bd = x;
            }
        }
        if (q->task == IMPAI_SQ_RAID && raid_rules(d)) {
            raid_step(d, s, best, &w);
            continue;
        }
        if (q->task == IMPAI_SQ_SCOUT) {
            if (ascout_member(d, s) >= 0) continue;     /* THE AIR SCOUT'S TRIP: air_scout, in scouting */
            if (task_over(d, s)) {
                if (edge_leg(q)) edge_stamp(d, q);      /* THE BASE'S EDGE: a leg outlived is a cell looked at */
                back_to_form(d, s);
            } else {
                scout_step(d, s);
            }
            continue;
        }
        if (q->task == IMPAI_SQ_RETREAT) {
            if (task_over(d, s)) back_to_form(d, s);
            else release_arrived(d, s);
            continue;
        }
        if (q->task == IMPAI_SQ_DEFEND && best < 0 && task_over(d, s)) {
            back_to_form(d, s);
            continue;
        }
        if (best >= 0) {
            SIDEIN a, b;
            float m;
            const int16_t e = counting_nearest(d, best, &w, d->sq[s].x, d->sq[s].z);
            if (e >= 0 && !home_holds(d, s) && !at_rally(d, s, best)) {
                int32_t gap;
                side_engaged(d, s, e, &a, &gap);
                side_contact_counts(d, best, &w, &b);
                if (predict(d, &a, &b, gap, squad_reaches(d, s, d->en[e].x, d->en[e].z), contact_closes(d, e, s),
                            &m) == 0 &&
                    m < plan->retreat_margin) {
                    lost(d);
                    if (!retreat_home(d, s)) {
                        become(d, s, IMPAI_SQ_RETREAT, d->sq[s].x, d->sq[s].z, (uint16_t)WQ_NONE);
                        d->out->retreats++;
                        continue;
                    }
                    if (q->task == IMPAI_SQ_ATTACK || q->task == IMPAI_SQ_RAID) {
                        back_to_form(d, s);
                        continue;
                    }
                    d->sq[s].held = q->task == IMPAI_SQ_DEFEND;
                    best = -1;
                }
            }
        }
        if (best >= 0) {
            d->sq[s].contact = best;
            continue;
        }
        if (q->task == IMPAI_SQ_FORM) form_attack(d, s, &w);
    }
}

/* 1 when squad s can hurt threat c: the sum of the fight content's pair rates of the squad's types on the
   contact's threatening types (threat_member; a radar contact never identified as d->sub) is above 0 -- the
   predictor's own rule (impai_fight.c, hurts: anti-air slots for flyers, waterweapons for the submerged), so a
   ground squad is not pinned by aircraft it cannot shoot. BOUND: at most FOCUS_TYPES types a side; a type past
   the content counts nothing, and with no content no squad can hurt anything. */
static int squad_hurts_set(const MDEC* d, int s, int c, int raid)
{
    uint16_t sa[FOCUS_TYPES], sb[FOCUS_TYPES];
    int na = 0, nb = 0, i, j, k;
    int16_t e;
    float sum = 0.0f;
    for (k = 0; k < d->narmy && na < FOCUS_TYPES; k++) {
        const uint16_t t = d->army[k].type;
        if (d->army[k].sq != s || !fc_type(d, t)) continue;
        for (i = 0; i < na && sa[i] != t; i++) {}
        if (i == na) sa[na++] = t;
    }
    for (e = d->ct[c].first; e >= 0 && nb < FOCUS_TYPES; e = d->en[e].next) {
        const uint16_t t = d->en[e].type != WQ_NONE ? d->en[e].type : d->sub;
        if (!(raid ? d->en[e].raid : d->en[e].threat) || t == WQ_NONE || !fc_type(d, t)) continue;
        for (j = 0; j < nb && sb[j] != t; j++) {}
        if (j == nb) sb[nb++] = t;
    }
    for (i = 0; i < na; i++)
        for (j = 0; j < nb; j++) {
            float r;
            int32_t range;
            if (impai_fight_rate(d->in->fc, d->in->fit, sa[i], sb[j], &r, &range) == 0) sum += r;
        }
    return sum > 0.0f;
}

static int squad_hurts(const MDEC* d, int s, int c) { return squad_hurts_set(d, s, c, 0); }

/* THE HOME, once a decision after the defence and the commander's safety, before THE RECALL: what defends the base
   now, the one side THE RECALL predicts and THE PRESSURE weighs.
   - WHO: every member of a FORM, DEFEND or RETREAT squad, of any layer, standing in THE ANCHOR BOX
     (in_anchor_box); every finished own structure there with a weapon the fight content holds (tower_type); and
     the commander there while the military's window is shut (impai_com_safe) -- a commander in flight, from this
     decision's safety or an earlier one's, is leaving the fight.
   - WHERE: each member at its own point, never its squad's: a home squad outside the box -- a field RETREAT
     4 000 px out, a FORM squad still walking home -- defends nothing yet.
   - each threat's GAP (home_gap): the distance from its point (tx, tz), its threatening member nearest the anchor,
     to the home's member nearest that point -- the fronts' distance the predictor reads, squad_gap's rule; held to
     INT32_MAX, which a home of no member takes.
   - COMING (bit L): a member of a RETREAT squad of layer L stands outside the box, so a squad of the layer is on
     its way home (THE RECALL, WHY ONE ON ITS WAY).
   - THE VALUE (home_v): the members' and the towers' value, the commander's left out: its cost (24 109-30 423
     retail) is the price of the win condition, not what it adds to a fight, and it would outweigh every raid.
   The commander enters the recall's side with flags of the threats it faces and with no value (recall). BOUND: at most
   IMPAI_ARMY_MAX members, IMPAI_STRUCT_MAX towers and the commander, each against at most IMPAI_CONTACTS threat points;
   the side keeps SIDE_IN entries, a type past them left out (side_add). */
static void home_near(MDEC* d, uint64_t* g2, int32_t x, int32_t z)
{
    int c;
    for (c = 0; c < d->nct; c++) {
        const int64_t dx = (int64_t)d->ct[c].tx - x, dz = (int64_t)d->ct[c].tz - z;
        const uint64_t y = (uint64_t)(dx * dx + dz * dz);
        if (d->ct[c].threat && y < g2[c]) g2[c] = y;
    }
}

static void home_side(MDEC* d)
{
    uint64_t g2[IMPAI_CONTACTS];
    int k, c;
    memset(&d->home, 0, sizeof d->home);
    d->home_v = 0.0f;
    d->coming = 0;
    d->com_home = 0;
    for (c = 0; c < IMPAI_CONTACTS; c++) g2[c] = UINT64_MAX;
    for (k = 0; k < d->narmy; k++) {
        const MUNIT* u = &d->army[k];
        unsigned t;
        if (u->sq >= IMPAI_SQUADS) continue;
        t = d->st->sq[u->sq].task;
        if (t != IMPAI_SQ_FORM && t != IMPAI_SQ_DEFEND && t != IMPAI_SQ_RETREAT) continue;
        if (!in_anchor_box(d, u->x, u->z)) {
            if (t == IMPAI_SQ_RETREAT) d->coming |= 1u << u->layer;
            continue;
        }
        side_add(&d->home, u->type, hp_frac(u));
        d->home_v += u->value;
        home_near(d, g2, u->x, u->z);
    }
    for (k = 0; k < d->ntower; k++) {
        const MTOWER* w = &d->tower[k];
        if (!in_anchor_box(d, w->x, w->z)) continue;
        side_add(&d->home, w->type, w->hp_frac);
        d->home_v += w->value;
        home_near(d, g2, w->x, w->z);
    }
    if (d->com && fc_type(d, d->com_type) && in_anchor_box(d, d->com_x, d->com_z) &&
        !impai_com_safe(d->st->safe_until, d->now)) {
        d->com_home = 1;
        home_near(d, g2, d->com_x, d->com_z);
    }
    for (c = 0; c < IMPAI_CONTACTS; c++) {
        const uint32_t y = g2[c] == UINT64_MAX ? 0x7FFFFFFFu : impai_isqrt(g2[c]);
        d->home_gap[c] = (int32_t)(y < 0x7FFFFFFFu ? y : 0x7FFFFFFFu);
    }
}

/* THE THREATS' SIDE of THE RECALL: every member of the threat contacts in `set` (bit c: contact c), weighed as
   member_type, and every armed enemy structure, seen or remembered, within NEAR_DEF_PX of such a contact's centre
   -- each enemy once, so a tower in a contact, or near two, is one unit. Every member, with no stay-or-go: the
   recall asks whether the home holds the base, and an enemy it can neither hurt nor outrun is just what it cannot
   hold it against; a fight in which neither side hurts the other is a margin of 0 (impai_fight_run, both sides
   keep their health), above retreat_margin, so aircraft that hurt nothing at home recall nothing. COST: the enemy
   list once, a structure against at most IMPAI_CONTACTS centres. */
_Static_assert(IMPAI_CONTACTS <= 32, "a set of contacts fits a uint32_t, bit c for contact c");
static void threat_side(const MDEC* d, uint32_t set, SIDEIN* out)
{
    int k, c;
    memset(out, 0, sizeof *out);
    for (k = 0; k < d->nen; k++) {
        const MENEMY* e = &d->en[k];
        int in = e->contact && (set >> (e->contact - 1) & 1u);
        for (c = 0; !in && !e->mobile && e->armed && c < d->nct; c++)
            in = (set >> c & 1u) && dist(e->x, e->z, d->ct[c].x, d->ct[c].z) <= NEAR_DEF_PX;
        if (in) side_add(out, member_type(d, e), 65535);
    }
}

/* THE SQUADS' RESERVE of THE RECALL: one prediction for each squad whose retreat test tasks() may make this
   decision -- a FORM, DEFEND, ATTACK or RAID squad with members, the home it holds aside (home_holds), with a
   contact within its longest range + REACH_PAD. It counts every squad tasks() tests and more -- a contact with no
   member that enters the squad's stay-or-go, a RAID that ends first, a squad the recall sends home --, so the
   recall never takes a squad's test. COST: 16 squads x the contacts' members. */
static int squads_reserve(const MDEC* d)
{
    int k, c, n = 0;
    for (k = 0; k < IMPAI_SQUADS; k++) {
        const unsigned t = d->st->sq[k].task;
        if (!d->sq[k].n || (t != IMPAI_SQ_FORM && t != IMPAI_SQ_DEFEND && t != IMPAI_SQ_ATTACK && t != IMPAI_SQ_RAID) ||
            home_holds(d, k))
            continue;
        for (c = 0; c < d->nct && to_contact(d, k, c) > (uint32_t)d->sq[k].range + REACH_PAD; c++) {}
        n += c < d->nct;
    }
    return n;
}

static int dgun_could(MDEC* d, int c);

/* THE RECALL, after THE HOME (home_side): once the base has had a threat standing at react_confirm decisions in a
   row (IMPAI_MIL.threat_seen) -- the base's confirmation, not a squad's, so a home with no squad confirms its
   threats too: contacts are joined anew at every decision and carry no identity --, ONE PREDICTION A LAYER GROUP.
   For each layer L with an ATTACK or RAID squad that can hurt a threat (squad_hurts), the GROUP is every threat a
   squad of L out there can hurt, and THE HOME, whole, is predicted against the group (threat_side), the gap the
   group's nearest (home_gap), the commander's CommandFire counted while its D-gun could fire at one of the group's
   contacts (dgun_could, THE STAND's rule) and its entry flagged IMPAI_FE_NO_COMMANDFIRE otherwise. THE
   COMMANDER FIGHTS FOR NOTHING OF ITS OWN: its entry is flagged IMPAI_FE_NO_VALUE, so it fires and is fired at
   but the margin is what the rest of the home keeps against what is left of the group (impai_fight.c, THE
   MARGIN) -- a home of the commander alone keeps all while the group does not hurt it, so a fight in which
   neither side hurts the other is still a margin of 0, and once hurt holds only by destroying the group. WHY:
   its value (24 109-30 423 retail, THE HOME's own reason to leave it out of home_v) made the home's kept share
   about the commander's health, so a raid that killed every tower while the commander lived read as a win and
   recalled nothing. A group equal to an earlier layer's takes that layer's margin and makes no prediction; AN
   EMPTY HOME is a loss, margin -1, with none. Below retreat_margin the home is losing (MDEC.home_lost, which THE PRESSURE stamps), and unless a
   squad of L is on its way home (MDEC.coming), the ATTACK or RAID squad of L nearest a threat it can hurt -- its
   centroid to the threat's point -- becomes RETREAT (become, so it joins the layer's RETREAT squad when there is
   one): it travels to the rally point, each member going back to FORM as it arrives there (release_arrived),
   which the defence makes DEFEND while a threat it can hurt stands. A RECALLED ATTACK GIVES ITS WAVE BACK when it
   counted (THE WAVE'S COUNT): waves[L] falls by one, held at 0, so a raid that brings a wave home leaves the layer's
   next threshold where it was (THE WAVE).
   - WHY: an ATTACK has no lifetime and nothing else brings it home. On Trout Farm the stock AI's army of 17 killed
     the commander at home while 24 of the seat's units were in three ATTACK squads chasing outlying structures
     on the far side (the loss at GameTime 38 434), and in another game an ARMMAV killed it while a wave of 67
     stood about 2 400 px off (76 160), both MEASURED 2026-11-14 from the recordings' s_mil. The home is empty
     whenever every army unit went out with a wave (form_attack takes the whole FORM squad), until a new unit is
     finished: a raid then meets no squad, and a recall that waited for a home squad to confirm the threat never
     came.
   - WHY THE WHOLE HOME: a layer's wave takes the layer's whole FORM squad, so a home judged one layer at a time is
     empty in every layer whose wave is out, whatever the others hold -- a land raid the land army beats would
     recall the air and sea waves --; and towers and the commander kill a lone scout that the squads alone read
     as a loss.
   - WHY A GROUP, NOT A THREAT: against each threat apart the home is predicted once a threat and layer -- all of
     predict_max under a raid of ten contacts, the commander then fleeing with no D-gun and the waves untested --,
     and two prongs it beats one at a time but not together recall nothing.
   - WHY ONE ON ITS WAY: a recalled squad counts only once it stands in the box (THE HOME, WHERE), so without the
     rule each decision until then would find the home still losing and recall the layer's next wave too; the
     squad coming is weighed once it is home, and the next recalled only if the home still loses then. A field
     RETREAT of the layer is on its way home just the same.
   - WHY A RETREAT AND NOT DEFEND: become merges a DEFEND into the layer's DEFEND squad, whose centroid the far
     members drag out of reach of the threat (tasks' contact test reads the centroid), so the home defenders
     stopped fighting and travelled; RETREAT keeps the far squad apart until it stands home. RETREAT is not an
     operation (THE ATTENTION), so a seat at its att_mil can still recall.
   - AN ORDERING: the recall runs after the commander's safety and the D-gun (impai_mil_decide), so the commander's
     two predictions come first and THE HOME knows whether it fled, and before tasks(), so a recalled squad's task
     this decision is RETREAT and tasks() gives it no ATTACK goal.
   - BOUNDS: at most TASIM_LAYERS predictions a decision, each made only while the decision keeps one for every
     squad tasks() may test after it (squads_reserve); a layer left without one recalls nothing this decision, and
     the next decision asks again -- a decision rule, not a safety argument: nothing is read stale. At most one
     recall a layer a decision. threat_seen is recorded data, a byte compared with react_confirm and nothing else.
   - GAPS: a group takes a contact whole, so a land wave that can hurt a contact's tanks is weighed against its
     bombers too; and a squad on its way home holds the layer's next recall until it arrives, however small it
     is. */
static void recall(MDEC* d)
{
    const int cap = d->plan->predict_max < IMPAI_PREDICT_CAP ? d->plan->predict_max : IMPAI_PREDICT_CAP;
    uint32_t hurts[IMPAI_SQUADS], group[TASIM_LAYERS];
    float gm[TASIM_LAYERS];
    int done[TASIM_LAYERS];
    int k, c, kept;
    unsigned L, j;
    if (d->st->threat_seen < d->plan->react_confirm) return;
    memset(group, 0, sizeof group);
    memset(done, 0, sizeof done);
    for (k = 0; k < IMPAI_SQUADS; k++) {
        const IMPAI_SQUAD* q = &d->st->sq[k];
        hurts[k] = 0;
        if ((q->task != IMPAI_SQ_ATTACK && q->task != IMPAI_SQ_RAID) || !d->sq[k].n || q->layer >= TASIM_LAYERS)
            continue;
        for (c = 0; c < d->nct; c++)
            if (d->ct[c].threat && squad_hurts(d, k, c)) hurts[k] |= 1u << c;
        group[q->layer] |= hurts[k];
    }
    kept = squads_reserve(d);
    for (L = 0; L < TASIM_LAYERS; L++) {
        float m = -1.0f;
        uint32_t pd = 0;
        int pick = -1;
        unsigned was, counted;
        if (!group[L]) continue;
        for (j = 0; j < L && !(done[j] && group[j] == group[L]); j++) {}
        if (j < L)
            m = gm[j];
        else {
            SIDEIN a, b;
            int32_t gap = 0x7FFFFFFF;
            int fire = 0;
            threat_side(d, group[L], &b);
            for (c = 0; c < d->nct; c++)
                if (group[L] >> c & 1u) {
                    if (d->home_gap[c] < gap) gap = d->home_gap[c];
                    if (d->com_home && !fire) fire = dgun_could(d, c);
                }
            if (d->com_home)
                side_commander_first(d, &d->home,
                                     (uint16_t)(IMPAI_FE_NO_VALUE | (fire ? 0u : IMPAI_FE_NO_COMMANDFIRE)), &a);
            else
                a = d->home;
            if (a.n && b.n && d->predictions + kept >= cap) continue;
            if (predict(d, &a, &b, gap, 1, 1, &m) < 0) continue;
            done[L] = 1;
            gm[L] = m;
        }
        if (!(m < d->plan->retreat_margin)) continue;
        d->home_lost = 1;
        lost(d);
        if (d->coming >> L & 1u) continue;
        for (k = 0; k < IMPAI_SQUADS; k++) {
            uint32_t y = 0xFFFFFFFFu;
            if (!hurts[k] || d->st->sq[k].layer != L) continue;
            for (c = 0; c < d->nct; c++)
                if (hurts[k] >> c & 1u) {
                    const uint32_t x = dist(d->sq[k].x, d->sq[k].z, d->ct[c].tx, d->ct[c].tz);
                    if (x < y) y = x;
                }
            if (pick < 0 || y < pd) {
                pick = k;
                pd = y;
            }
        }
        if (pick < 0) continue;
        was = d->st->sq[pick].task;
        counted = d->st->sq[pick].counted;
        if (become(d, pick, IMPAI_SQ_RETREAT, d->sq[pick].x, d->sq[pick].z, (uint16_t)WQ_NONE) < 0) continue;
        if (was == IMPAI_SQ_ATTACK && counted && d->st->waves[L]) d->st->waves[L]--;
        d->coming |= 1u << L;
        d->out->defends++;
    }
}

/* THE PRESSURE's stamp, after THE RECALL (base_threats, THE STAMP). BOUND: the army's rows once. */
static void pressure(MDEC* d)
{
    const MENEMY* pm = d->press_m;
    const float k = d->plan->press_k, at_base = d->press_p - d->press_out;
    float army_v = 0.0f;
    int j;
    if (!pm || !(d->press_p > 0.0f)) return;
    for (j = 0; j < d->narmy; j++)
        if (!scout_only(&d->army[j])) army_v += d->army[j].value;
    if (!(at_base > 0.0f && d->home_v < k * at_base) && !(d->press_out > 0.0f && army_v < k * d->press_out) &&
        !d->home_lost)
        return;
    d->st->press_until = d->now + d->plan->press_hold;
    d->st->press_v = d->press_p;
    d->st->press_bx = (int16_t)(pm->x >> 5);
    d->st->press_bz = (int16_t)(pm->z >> 5);
    d->st->press_base = (uint8_t)d->press_base;
    d->out->press = 1;
}

/* THE BASE'S DEFENCE: a threat to the base (base_threats) that has persisted react_confirm decisions takes each
   layer's FORM squad, and every DEFEND squad, to the threat nearest the anchor that the squad can hurt
   (squad_hurts), at its threatening member nearest the anchor; a DEFEND squad with no such threat left goes back
   to FORM.
   THE OUTLYING DEFENCE (the owner's rule: a raider seen at an outlying extractor is answered): with no base threat
   the squad can hurt, the same squads go to the raid nearest the anchor they can hurt -- a contact with a member
   that presses an outlying structure (press_member: armed, mobile, within BASE_PAD of an own structure outside THE
   ANCHOR BOX and nearer it than its own side's base) and stands nearer the anchor than its own side's base
   (nearer_anchor), so the answer never crosses to the enemy's half. A base threat always comes first. The squad
   out there is a DEFEND like any other: outside the anchor box THE HOME HOLDS does not apply, so its fight is
   predicted and a losing one retreats (tasks), and it comes back to FORM when the raid is dead or gone. WHY: the
   raids of one or two killed the outer extractors beside a home squad that stood at the rally point -- ECONOMY lost
   10-13 extractors by GameTime 18 000 against the rusher's 0-2 in both side orders (MEASURED 2026-11-24, Painted
   Desert, runs/engine-r2). BOUND: one more walk of the contacts a squad. */
static void defence(MDEC* d)
{
    int k, c;
    for (k = 0; k < IMPAI_SQUADS; k++) {
        IMPAI_SQUAD* q = &d->st->sq[k];
        int near = -1, raid = 0;
        int32_t x, z;
        if (q->task != IMPAI_SQ_FORM && q->task != IMPAI_SQ_DEFEND) continue;
        for (c = 0; c < d->nct; c++)
            if (d->ct[c].threat && (near < 0 || d->ct[c].near_anchor < d->ct[near].near_anchor) && squad_hurts(d, k, c))
                near = c;
        if (near < 0)
            for (c = 0; c < d->nct; c++)
                if (d->ct[c].raid && (near < 0 || d->ct[c].raid_anchor < d->ct[near].raid_anchor) &&
                    squad_hurts_set(d, k, c, 1)) {
                    near = c;
                    raid = 1;
                }
        if (near < 0) {
            q->seen = 0;
            if (q->task == IMPAI_SQ_DEFEND) back_to_form(d, k);
            continue;
        }
        x = raid ? d->ct[near].rx : d->ct[near].tx;
        z = raid ? d->ct[near].rz : d->ct[near].tz;
        if (q->seen < 0xFFFF) q->seen++;
        if (q->seen < d->plan->react_confirm) continue;
        if (q->task == IMPAI_SQ_FORM) {
            const uint16_t seen = q->seen;
            const int r = become(d, k, IMPAI_SQ_DEFEND, x, z, (uint16_t)WQ_NONE);
            if (r == k) q->seen = seen;
            if (r >= 0) {
                d->out->defends++;
                if (raid && d->out->out_defends < 0xFF) d->out->out_defends++;
            }
        } else {
            q->tx = (int16_t)(x >> 5);
            q->tz = (int16_t)(z >> 5);
        }
    }
}

/* ---- 5. the orders ---- */

/* can_attack's aim for a target whose observation does not identify it (SHARED, CONTACT): observe gives no
   WQ_AIM_* there, the facts being its type's and its state's, which the seat does not see */
#define AIM_HIDDEN 0x80u

/* THE TARGET IS THERE THIS TURN: 1 when the seat's own observation of this turn finds, at enemy e's slot, the
   unit e's row is about. A row is only as fresh as the line-of-sight slice's last visit of its slot, which
   covers every slot once in nslots / OBS_SLICE ticks (8 at the 15 001 slots of the raised limit), and a radar
   row as its pass, so the unit it was written for may have died since and another taken its slot; observe
   answers for whichever unit holds the slot now. What the observation tells decides:
   - an identified observation (LOS) of an identified row: the type and owner the row names. The row's owner
     is an enemy (picture), so a unit that passes is an enemy of the type the row says, which the seat sees
     now, whichever incarnation it is; a slot taken since by another type or owner -- an ally's unit, one of
     the seat's own -- fails;
   - any other: the slot's incarnation is the seat's radar record of it (WQ_RADAR_HIT, the view's hits), as the
     publish tests a contact (impai_know.c): a unit the seat's own radar found, in the published pass or in
     the one in progress, whose records are written as it finds each unit. An incarnation unknown on either
     side, or no records, matches nothing.
   A slot that holds no unit now fails (observe answers 0). The order follows in the same call on the game
   thread, so what this finds holds when the order is given; a unit pending death (+0x110 bit 14), reaped at
   its owner's next unit tick, is still observed, and an order at it is refused (wq_can). *aim is the
   observation's WQ_AIM_* where it identifies the unit, else AIM_HIDDEN; can_attack reads it. */
static int target_now(const MDEC* d, const MENEMY* e, uint8_t* aim)
{
    const IMPAI_VIEW* v = d->in->view;
    const IMPAI_SEEN* r = &v->rows[e->slot].seat[v->seat];
    const WQ_RADAR_HIT* h;
    WQ_OBS o;
    *aim = AIM_HIDDEN;
    if (d->q->ops->observe(d->q, e->slot, e->now == 2, &o) <= WQ_SEEN_OWN) return 0;
    if (o.seen == WQ_SEEN_LOS) *aim = o.aim;
    if (o.seen == WQ_SEEN_LOS && e->type != WQ_NONE) return o.type == e->type && o.owner == r->owner;
    if (!v->hits.at || e->slot >= v->hits.n || v->hits.stride < sizeof(WQ_RADAR_HIT)) return 0;
    h = wq_hit(&v->hits, e->slot);
    return h->known && o.birth_known && o.birth == h->birth;
}

/* 1 when the order resolver 0x43F0E0 answers an attack (mode 3) for army unit u on an enemy whose WQ_AIM_* is
   `aim`, its tests in its order (DISASSEMBLED, engine/orders.md, *What each resolver mode answers*):
   - no canattack (+0x245 bit 4): refused (0x43F154..0x43F15B);
   - no weapon (+0x110 bit 31): only a kamikaze (+0x241 bit 28) is answered (0x43F161..0x43F171,
     0x43F38E..0x43F39A);
   - a target not airborne, with weapon 1 toairweapon: refused (0x43F1D4..0x43F1EB);
   - a target under the sea: refused unless weapon 1, or a weapon 2, is a waterweapon (0x43F1F1..0x43F236);
   - a target not under it, for a canhover unit with either a waterweapon: refused (0x43F240..0x43F277);
   - a canfly unit whose weapon 1 is dropped, on a target whose type flies: refused (0x43F27E..0x43F31D).
   A mobile unit with a weapon is then answered (ATTACK_CHASE, 0x43F348): every army unit has a mover, army
   being mobile and mobile bmcode 1, the creates' own test for one (0x4860BB, 0x4862CF; tasim_roles.c), unless
   the mover's allocation failed. Read with the target's state of this turn (target_now) and the unit's flag
   word of this decision's census, it answers as the resolver will in the same call. A target whose aim is
   AIM_HIDDEN is taken on the unit's own two tests alone: the rest are the target's, which the seat does not
   see, so the resolver decides them when the order is asked (order: a refusal counted, no order spent). */
static int can_attack(const MUNIT* u, uint8_t aim)
{
    const unsigned a = u->attack, water = a & (IMPAI_TA_WATER1 | IMPAI_TA_WATER2);
    if (!(a & IMPAI_TA_CANATTACK)) return 0;
    if (!u->armed) return (a & IMPAI_TA_KAMIKAZE) != 0;
    if (aim & AIM_HIDDEN) return 1;
    if (!(aim & WQ_AIM_AIRBORNE) && (a & IMPAI_TA_TOAIR1)) return 0;
    if (aim & WQ_AIM_UNDER) {
        if (!water) return 0;
    } else if ((a & IMPAI_TA_HOVER) && water) {
        return 0;
    }
    return !((a & IMPAI_TA_FLY) && (a & IMPAI_TA_DROP1) && (aim & WQ_AIM_FLIES));
}

/* One order of resolver mode `mode` to army unit u, at target slot `target` or point (x, z): none when the
   decision's orders are spent, when the resolver answers 0 or -1 (counted), or when the unit's head already
   says it -- the same action and target, or for a move or a ground attack (no target) the same action within
   HEAD_NEAR_PX of the point; for the commander, not
   while an economy order to it is pending, which will replace that head (impai_brain.c, THE COMMANDER'S
   MARKERS). No node pointer is kept: the head is a copy. An order to the commander the WORLDQ takes sets the
   military's marker. 1 when an order was given, 2 when the head already says it, 0 otherwise. */
static int order(MDEC* d, uint16_t slot, int mode, uint16_t target, int32_t x, int32_t z)
{
    WQ_ORDER o;
    WQ_CMD c;
    int a, h;
    if (d->roots >= d->plan->mil_roots) return 0;
    memset(&c, 0, sizeof c);
    c.pos[0] = (int32_t)((uint32_t)x << 16);
    c.pos[2] = (int32_t)((uint32_t)z << 16);
    c.pos[1] = (int32_t)((uint32_t)(d->q->ops->ground(d->q, c.pos) & 0x7FFF) << 16);
    if ((a = d->q->ops->can(d->q, slot, mode, target, c.pos)) <= 0) {
        d->out->refused++;
        return 0;
    }
    h = d->q->ops->head(d->q, slot, &o);
    if (h == 1 && o.action == a &&
        !(d->com && slot == d->com && impai_com_marked(d->in->brain->com_until, d->now, d->in->persona)) &&
        ((mode == WQ_CAN_ATTACK || mode == WQ_CAN_DGUN) && target != WQ_NONE
             ? o.target == target : dist(o.pos[0] >> 16, o.pos[2] >> 16, x, z) <= HEAD_NEAR_PX))
        return 2;
    c.verb = WQ_CMD_NEW;
    c.action = (uint8_t)a;
    c.unit = slot;
    c.target = target;
    d->roots++;
    d->st->pulse_roots++;
    if (d->q->ops->order(d->q, &c) != WQ_OK) d->out->refused++;
    else if (d->com && slot == d->com && d->in->persona->react) d->st->com_until = d->now + d->in->persona->react;
    return 1;
}

/* A MOVE of army unit `slot`, of `type` at (ux, uz), to (x, z) or its substitute (point_for): EVERY MOVE ORDER OF
   THE MILITARY GOES THROUGH IT but a squad's way home, whose points THE POINT HOME substitutes the same way
   (travel_home), so no member is sent where its class cannot travel. With no substitute the move is not given and
   is counted (IMPAI_MIL_OUT.unreached). As order: 1 given, 2 already at the head, 0 neither. */
static int move_to(MDEC* d, uint16_t slot, unsigned type, int32_t ux, int32_t uz, int32_t x, int32_t z)
{
    if (point_for(d, type, ux, uz, &x, &z) <= 0) {
        d->out->unreached++;
        return 0;
    }
    return order(d, slot, WQ_CAN_MOVE, (uint16_t)WQ_NONE, x, z);
}

/* THE STAND-OFF: an ATTACK squad's member never closes on a static defence it outranges. A defence is an armed
   enemy structure the seat holds a row for, seen now or remembered; its reach R is its type's ground reach (the
   threat row's hit_range: what it hits a surface unit with), and member u OUTRANGES it when u's own ground reach
   is at least R + STAND_PAD + STAND_HYST and the fight content gives u a rate on it. For each member, the nearest
   defence it outranges within its reach + REACH_PAD -- the distance at which the squad engages a contact -- decides
   its order before any target or travel point:
   - inside R + STAND_PAD of it: a move out (step_out) to R + STAND_PAD + STAND_HYST from it, on the line from it
     through the member (the anchor's side for a member on its point), held to the map, or to the point's
     substitute (point_for) -- given only when the point it goes to lies outside R + STAND_PAD of it and of every
     other defence the squad weighs, each by its own reach, so a member in a bay whose nearest water is under the
     tower, with the map's edge at its back, or between two towers whose reaches overlap, is never ordered to stand
     inside a reach it was moved for, nor moved out of one into the other and back each decision; with no such
     point it attacks the defence if seen, else it is not stood;
   - else, the defence seen now (target_now, can_attack): an attack on it, which the engine carries out from the
     member's own range, past the defence's;
   - else, remembered: an attack on the ground at its block, the engine's ground attack (WQ_CAN_ATTACK with no
     target): a structure stands where it was seen, so this sees nothing through the fog, and the member does not
     need its own sight of it -- a destroyer's 660 px against its sight of 330 px.
   A member so ordered is passed over by fight, travel and the way home this decision (MUNIT.stand).
   THE HYSTERESIS: the move out ends STAND_HYST past the line that orders it, and an attack is ordered only on a
   defence the member outranges by STAND_PAD + STAND_HYST, so a member that stops short of its point, or closes to
   its own range to fire (its type's longest reach, which a member with weapons of several ranges may close past
   for a shorter one: not measured), still stands outside R + STAND_PAD and is not ordered out again at the next
   decision.
   THE GOAL'S PROGRESS: an attack on a defence counts only when the member has it in its range now or travels to a
   point in its range (in_reach: the target's own point or its substitute); a defence it cannot come within range
   of is shelled as a ghost is. TERMINATION: a ghost stays until its block is lit (impai_know.c), which a member held
   at R + STAND_PAD may never do, and a seen defence out of reach stays seen, so such a defence is shelled only while
   the squad's layer has not given its block up (unreached) -- a seen one held still while the member has it in its
   range or must step out of it (defence_passed, which the fight's target_of reads too) -- and the shelling is no
   progress: a squad whose only work is shelling such defences stalls in task_timeout + its travel and gives up its
   goal and, with it, the last such defence it shelled (*ghost), which travel then passes -- lighting its block or
   meeting it alive, seen. THE SHELLING HOLDS THE GOAL: a member's ground attack on a remembered defence it has in
   reach (in_reach) is counted (*shell), and while one is, an ATTACK that has arrived at its goal does not move on
   (orders, move_on) but waits out the same stall window: the engine closes a member in to where its gun reaches
   the point, so the shelling needs that time, and the window still ends it. WHY: on Gods of War the seat's
   destroyers ground-attacked the remembered west tower from 388 to 548 px, the engine closing them in, and their
   ATTACK moved on at its goal 90 to 690 ticks later, the tower unharmed at 750 hp, while three destroyers given
   the same order from those points killed it within 600 ticks (MEASURED 2026-11-17, exploit-turtle-air and a
   scratch roy-test at 386dd7a6). WHY THE STAND-OFF: on Gods of War
   the seat's first destroyer (reach 660 px) sailed to the water nearest its goal, the enemy commander, 231 px
   from a light laser tower (reach 300 px), and lost 2 400 of its 3 150 hp there in 600 ticks while it killed the
   tower (MEASURED 2026-11-17, exploit-naval-turtle at 75236135's code, GameTime 11 960..12 560). THE SHORE
   COMMANDER (com_point) is the one mobile stood off: here, past its reach of where it can walk to, shelled only
   from where the member stands; and in the squad's travel, its fight's moves and its arrival (com_clear) and its
   fight's attacks (attack_clear), so neither an ATTACK's travel nor its fight -- nor a FORM's fight, whose arrival
   reads the same commanders (squad_coms) -- sends a member into that reach. RESIDUALS: the stand-off's own attack on
   a defence, seen or remembered, is not tested against a commander's reach, and the engine closes the member to its
   range of the defence; a defence not yet seen is met at the member's
   sight, which can be inside its reach; other mobile units are not stood off; a seen defence out of reach whose block is not given up is a candidate of the squad's fight (target_of) for
   a member the stand-off did not order, and the fight's attack counts as progress. BOUND: the enemy rows once, STAND_MAX defences kept nearest the squad's centroid, and each
   member against them twice (its nearest, and its move out's point), one substitute (point_for, cached) a member at most for each of the move out and in_reach.
   Returns the members ordered at a defence that is progress; *shell, the members shelling a remembered one in
   reach. */
#define STAND_PAD  64           /* [hand-written: the bar's to move] past a defence's reach                      */
#define STAND_HYST 64           /* [hand-written: the bar's to move] the move out's point past STAND_PAD         */
#define STAND_MAX  32           /* the defences one squad's stand-off weighs, the nearest its centroid           */

/* enemy or own type t's ground reach, px: its threat row's hit_range, 0 none */
static int32_t ground_reach(const MDEC* d, unsigned t)
{
    const IMPAI_VIEW* v = d->in->view;
    return v && v->threat && t < (unsigned)v->ntypes ? (int32_t)v->threat[t].hit_range : 0;
}

/* 1 when a ground reach of `own` px outranges a defence's reach of r px (THE STAND-OFF) */
static int outranges(int32_t own, int32_t r) { return r > 0 && r + STAND_PAD + STAND_HYST <= own; }
_Static_assert(STAND_PAD + STAND_HYST == IMPAI_OUTRANGE_PX, "the economy's long reach is the stand-off's margin");

/* 1 when the fight content gives own type a a rate on enemy type b */
static int hurts_type(const MDEC* d, unsigned a, unsigned b)
{
    float r;
    int32_t range;
    return fc_type(d, a) && fc_type(d, b) && impai_fight_rate(d->in->fc, d->in->fit, a, b, &r, &range) == 0 &&
           r > 0.0f;
}

/* 1 when member u, its ground reach `own` px, has defence t within it now or travels to a point within it: t's own
   point or its substitute (point_for); 0 otherwise, an undecided substitute included */
static int in_reach(MDEC* d, const MUNIT* u, const MENEMY* t, int32_t own)
{
    int32_t x = t->x, z = t->z;
    if (dist(u->x, u->z, t->x, t->z) <= (uint32_t)own) return 1;
    return point_for(d, u->type, u->x, u->z, &x, &z) > 0 && dist(x, z, t->x, t->z) <= (uint32_t)own;
}

/* 1 when member u passes seen defence e, y px off (THE STAND-OFF's TERMINATION): e is one u outranges, out of u's
   range and of e's reach + STAND_PAD, at a block u's squad's layer has given up (unreached). Neither the stand-off
   nor the fight (target_of) attacks such a defence, so a squad that gave up its goal over it travels on. COST: at
   most one scan of the IMPAI_UNREACHED ring. */
static int defence_passed(const MDEC* d, const MUNIT* u, const MENEMY* e, uint32_t y)
{
    const int32_t own = ground_reach(d, u->type);
    const int32_t re = e->mobile || !e->armed || e->type == WQ_NONE ? 0 : ground_reach(d, e->type);
    return e->now && u->sq < IMPAI_SQUADS && outranges(own, re) && y > (uint32_t)own &&
           y >= (uint32_t)(re + STAND_PAD) && unreached(d, d->st->sq[u->sq].layer, e->x, e->z);
}

/* 1 when member u, its ground reach `own` px, stands off defence e, y px off (THE STAND-OFF): u outranges e, the
   fight content gives u a rate on it, and u has not passed it (defence_passed). The nearest pick and step_out's
   refusal read this one predicate, so a point step_out refuses is exactly one the pick would step out of again */
static int stands_from(const MDEC* d, const MUNIT* u, const MENEMY* e, int32_t own, uint32_t y)
{
    return outranges(own, ground_reach(d, e->type)) && hurts_type(d, u->type, e->type) && !defence_passed(d, u, e, y);
}

/* THE SHORE COMMANDER (the owner's decision, 2026-11-17; decisions.md, *A commander at the shore*): an armed enemy
   commander confined to a component of its class that does not hold the point's block -- a commander ashore, for a
   ship -- is stood off as a defence is, at its reach -- the longer of its ground reach and its D-gun's range
   (IMPAI_TINFO.dgun_range), which the ground reach leaves out -- and from where it can walk to rather than where it
   stands: the block of its component nearest the point's block by Euclidean distance (impai_reach_nearest), within
   `rings` rings. So a member keeps that reach plus STAND_PAD from every block the commander can come to, which no
   walk of the commander's changes; ATTACK squads alone stand off, at any range of the commander, wherever on its
   component it stands. A commander whose class has no labels here, or whose component holds the point's block (it
   can walk to the member), is no shore commander: the stand-off leaves it to the fight, as before. Its point into
   (*px, *pz), the block's centre; 0 when it is no shore commander or its component has no block within `rings`
   rings. RESIDUAL: the search is block to block, so the distance from the point to the nearest place the commander
   can stand is short of the one measured by at most two blocks' half-diagonals, 46 px, which STAND_PAD (64) holds.
   BOUND: one impai_reach_nearest, at most (2 rings + 1)^2 blocks */
static int32_t com_reach(const MDEC* d, unsigned t)
{
    const int32_t g = ground_reach(d, t), dg = t < d->in->nti ? (int32_t)d->in->ti[t].dgun_range : 0;
    return g > dg ? g : dg;
}

static int com_point(const MDEC* d, const MENEMY* e, int32_t x, int32_t z, int rings, int32_t* px, int32_t* pz)
{
    const IMPAI_REACH* r = d->in->reach;
    const unsigned cls = d->in->ti[e->type].mclass;
    int lab, ox, oz;
    if (!r || (d->in->ti[e->type].flags & IMPAI_TF_VTOL) || (lab = impai_reach_at(r, cls, e->x >> 5, e->z >> 5)) <= 0 ||
        impai_reach_at(r, cls, x >> 5, z >> 5) == lab ||
        !impai_reach_nearest(r, cls, (uint16_t)lab, x >> 5, z >> 5, rings, &ox, &oz))
        return 0;
    *px = ox * 32 + 16;
    *pz = oz * 32 + 16;
    return 1;
}

/* 1 when (x, z) lies within reach + STAND_PAD of a commander of com[0..nc) that member u stands off from
   (THE SHORE COMMANDER: its point for (x, z), com_point) */
static int com_near(const MDEC* d, const MUNIT* u, const int16_t* com, int nc, int32_t x, int32_t z)
{
    const int32_t own = ground_reach(d, u->type);
    int i;
    for (i = 0; i < nc; i++) {
        const MENEMY* e = &d->en[com[i]];
        const int32_t rc = com_reach(d, e->type);
        int32_t cx, cz;
        if (outranges(own, rc) && hurts_type(d, u->type, e->type) &&
            com_point(d, e, x, z, (rc + STAND_PAD) / 32 + 1, &cx, &cz) &&
            dist(x, z, cx, cz) < (uint32_t)(rc + STAND_PAD))
            return 1;
    }
    return 0;
}

/* THE STAND-OFF's move out of member u, `best` px from defence t, its reach r: as order, 0 when no point is given
   that lies outside the reach + STAND_PAD of every defence of the squad's, def[0..nd), that u would stand off from
   that point (stands_from) or that the fight content gives a rate on u and u has not passed (defence_passed), t
   among them -- (none, the substitute's within one, or undecided). So a member between two overlapping defences is
   not moved out of one into the other and back (the nearest pick reads stands_from), nor into the reach of one
   that hurts it, and a defence that neither hurts it nor is stood off refuses nothing */
static int step_out(MDEC* d, const MUNIT* u, int32_t tx, int32_t tz, uint32_t best, int32_t r, const int16_t* def,
                    int nd, const int16_t* com, int nc)
{
    const int32_t own = ground_reach(d, u->type);
    const int64_t dx = best ? u->x - tx : d->ax - tx, dz = best ? u->z - tz : d->az - tz;
    const uint32_t len = best ? best : dist(d->ax, d->az, tx, tz);
    int32_t px, pz;
    int p, i;
    if (!len) return 0;
    px = tx + (int32_t)(dx * (r + STAND_PAD + STAND_HYST) / (int64_t)len);
    pz = tz + (int32_t)(dz * (r + STAND_PAD + STAND_HYST) / (int64_t)len);
    px = px < 0 ? 0 : px >= d->mw ? d->mw - 1 : px;
    pz = pz < 0 ? 0 : pz >= d->mh ? d->mh - 1 : pz;
    if ((p = point_for(d, u->type, u->x, u->z, &px, &pz)) <= 0) {
        d->out->unreached++;
        return 0;
    }
    for (i = 0; i < nd; i++) {
        const MENEMY* e = &d->en[def[i]];
        const uint32_t y = dist(px, pz, e->x, e->z);
        if (y < (uint32_t)(ground_reach(d, e->type) + STAND_PAD) &&
            (stands_from(d, u, e, own, y) || (hurts_type(d, e->type, u->type) && !defence_passed(d, u, e, y))))
            return 0;
    }
    if (com_near(d, u, com, nc, px, pz)) return 0;
    return order(d, u->slot, WQ_CAN_MOVE, (uint16_t)WQ_NONE, px, pz);
}

/* squad s's stand-off lists: the defences (def, STAND_MAX; none read when def is NULL) and the armed enemy
   commanders (com, STAND_COMS) its range outranges, nearest its centroid, seen now or at a block its layer has not
   given up (unreached). A pure function of the decision's rows and the squad's figures, so every reader -- the
   stand-off, travel, the fight's moves and the arrival -- weighs the same commanders. BOUND: the enemy rows once */
static void stand_lists(const MDEC* d, int s, int16_t* def, int* nd, int16_t* com, int* nc)
{
    uint32_t dd[STAND_MAX], dc[STAND_COMS];
    const unsigned L = d->st->sq[s].layer;
    int i;
    *nc = 0;
    if (def) *nd = 0;
    for (i = 0; i < d->nen; i++) {
        const MENEMY* e = &d->en[i];
        const int coms = e->type != WQ_NONE && e->type < d->in->nti && e->armed &&
                         d->in->ti[e->type].cat == IMPAI_C_COMMANDER;
        const int32_t r = coms ? com_reach(d, e->type)
                               : e->mobile || !e->armed || e->type == WQ_NONE ? 0 : ground_reach(d, e->type);
        int16_t* list = coms ? com : def;
        uint32_t* dl = coms ? dc : dd;
        int* n = coms ? nc : nd;
        const int cap = coms ? STAND_COMS : STAND_MAX;
        uint32_t y;
        int j;
        if (!list || !outranges(d->sq[s].range, r)) continue;
        if (!e->now && unreached(d, L, e->x, e->z)) continue;
        y = dist(e->x, e->z, d->sq[s].x, d->sq[s].z);
        if (*n == cap && y >= dl[*n - 1]) continue;
        j = *n < cap ? (*n)++ : *n - 1;
        while (j > 0 && dl[j - 1] > y) { list[j] = list[j - 1]; dl[j] = dl[j - 1]; j--; }
        list[j] = (int16_t)i;
        dl[j] = y;
    }
}

/* THE SHORE COMMANDER'S CLEARANCE of member u's travel point (*x, *z), the point move_to would send it to (its
   substitute already taken, point_for): a point within reach + STAND_PAD of a commander of com[0..nc) that u stands
   off from (com_near) is moved out, once, to reach + STAND_PAD + STAND_HYST from that commander's point for it
   (com_point), on the line from that point through it -- through u where the two meet --, held to the map and to
   its own substitute. 1 with the point clear of every such commander, moved or not; 0 when the moved point is not
   (a bay, a strait narrower than two reaches) or has no substitute; -1, UNDECIDED, when the moved point's
   substitute could not be answered (point_for, its cache full) -- never 0, which THE ARRIVAL reads as "no point to
   travel to, arrived" and squad_move as a stop. So no move of an ATTACK's travel or its fight sends a member inside
   the reach of a commander it stands off, wherever on its landmass that commander stands, and the arrival measures
   the member against the same point (arrived). BOUND: at most 2 nc com_point and one point_for */
static int com_clear(MDEC* d, const MUNIT* u, const int16_t* com, int nc, int32_t* x, int32_t* z)
{
    const int32_t own = ground_reach(d, u->type);
    int i, p;
    for (i = 0; i < nc; i++) {
        const MENEMY* e = &d->en[com[i]];
        const int32_t rc = com_reach(d, e->type);
        int32_t cx, cz, px, pz;
        int64_t dx, dz;
        uint32_t len;
        if (!outranges(own, rc) || !hurts_type(d, u->type, e->type) ||
            !com_point(d, e, *x, *z, (rc + STAND_PAD) / 32 + 1, &cx, &cz) ||
            (len = dist(*x, *z, cx, cz)) >= (uint32_t)(rc + STAND_PAD))
            continue;
        dx = len ? *x - cx : u->x - cx;
        dz = len ? *z - cz : u->z - cz;
        if (!len && !(len = dist(u->x, u->z, cx, cz))) return 0;
        px = cx + (int32_t)(dx * (rc + STAND_PAD + STAND_HYST) / (int64_t)len);
        pz = cz + (int32_t)(dz * (rc + STAND_PAD + STAND_HYST) / (int64_t)len);
        px = px < 0 ? 0 : px >= d->mw ? d->mw - 1 : px;
        pz = pz < 0 ? 0 : pz >= d->mh ? d->mh - 1 : pz;
        if ((p = point_for(d, u->type, u->x, u->z, &px, &pz)) <= 0) return p;
        *x = px;
        *z = pz;
        break;
    }
    return !com_near(d, u, com, nc, *x, *z);
}

/* the commanders squad s stands off, into com[STAND_COMS]: those of its stand-off lists (stand_lists) for an
   ATTACK, and for a FORM, whose arrival at a goal decides whether it forms an ATTACK wave there (form_attack), so
   that FORM and the ATTACK it forms read one arrival; none for any other task. Every reader takes them: the
   arrival, travel (an ATTACK's; a FORM travels home, travel_home) and the fight's attacks and moves, so a FORM in
   a fight closes on no target inside such a commander's reach either; the stand-off itself is an ATTACK's alone */
static int squad_coms(const MDEC* d, int s, int16_t* com)
{
    const uint8_t t = d->st->sq[s].task;
    int nc = 0;
    if (t == IMPAI_SQ_ATTACK || t == IMPAI_SQ_FORM) stand_lists(d, s, NULL, NULL, com, &nc);
    return nc;
}

static int halt(MDEC* d, uint16_t slot, int32_t x, int32_t z);

/* member u's move to (x, z), as move_to, for squad s's travel and its fight: with the commanders s stands off
   (com[0..nc)), the substitute cleared of them (com_clear), and with no clear point a stop where u stands when that
   is clear (halt), so a member travel would send inside such a reach holds outside it. A member whose clearance
   is undecided (com_clear, -1) gets no order this decision and is counted (IMPAI_MIL_OUT.unreached), as one with
   no substitute is: a capacity never stops a unit. As order. */
static int squad_move(MDEC* d, const MUNIT* u, const int16_t* com, int nc, int32_t x, int32_t z)
{
    int c;
    if (!nc) return move_to(d, u->slot, u->type, u->x, u->z, x, z);
    if (point_for(d, u->type, u->x, u->z, &x, &z) <= 0 || (c = com_clear(d, u, com, nc, &x, &z)) < 0) {
        d->out->unreached++;
        return 0;
    }
    if (c) return order(d, u->slot, WQ_CAN_MOVE, (uint16_t)WQ_NONE, x, z);
    return com_near(d, u, com, nc, u->x, u->z) ? 0 : halt(d, u->slot, u->x, u->z);
}

static int stand_off(MDEC* d, int s, int* ghost, int* shell)
{
    int16_t def[STAND_MAX], com[STAND_COMS];
    int nd = 0, nc = 0, i, k, seen = 0;
    *ghost = -1;
    stand_lists(d, s, def, &nd, com, &nc);
    for (k = 0; k < d->narmy; k++) {
        MUNIT* u = &d->army[k];
        const int32_t own = ground_reach(d, u->type);
        const MENEMY* t = NULL;
        uint32_t best = 0, y;
        int32_t r = 0, tx = 0, tz = 0;
        uint8_t aim;
        int got = 0, isc = 0;
        if (u->sq != s) continue;
        u->stand = 0;
        if (d->roots >= d->plan->mil_roots) continue;
        for (i = 0; i < nd; i++) {
            const MENEMY* e = &d->en[def[i]];
            const int32_t re = ground_reach(d, e->type);
            y = dist(u->x, u->z, e->x, e->z);
            if (y > (uint32_t)own + REACH_PAD || !stands_from(d, u, e, own, y)) continue;
            if (!t || y < best) { t = e; best = y; r = re; tx = e->x; tz = e->z; }
        }
        for (i = 0; i < nc; i++) {
            const MENEMY* e = &d->en[com[i]];
            const int32_t rc = com_reach(d, e->type);
            int32_t px, pz;
            if (!outranges(own, rc) || !hurts_type(d, u->type, e->type) ||
                !com_point(d, e, u->x, u->z, (own + REACH_PAD) / 32 + 1, &px, &pz))
                continue;
            y = dist(u->x, u->z, px, pz);
            if (y > (uint32_t)own + REACH_PAD) continue;
            if (!t || y < best) { t = e; best = y; r = rc; tx = px; tz = pz; isc = 1; }
        }
        if (!t) continue;
        if (best < (uint32_t)(r + STAND_PAD)) got = step_out(d, u, tx, tz, best, r, def, nd, com, nc);
        if (isc) {
            /* THE SHORE COMMANDER: shelled from where the member stands, never closed on -- an attack only with
               it in the member's range now; else the member travels, whose point is cleared of the commander's
               reach (squad_move, com_clear) */
            if (got <= 0 && t->now && dist(u->x, u->z, t->x, t->z) <= (uint32_t)own && target_now(d, t, &aim) &&
                can_attack(u, aim)) {
                got = order(d, u->slot, WQ_CAN_ATTACK, t->slot, t->x, t->z);
                if (got > 0) seen++;
            }
        } else if (got <= 0 && t->now && target_now(d, t, &aim) && can_attack(u, aim)) {
            got = order(d, u->slot, WQ_CAN_ATTACK, t->slot, t->x, t->z);
            if (got > 0 && in_reach(d, u, t, own)) seen++;
            else if (got > 0) *ghost = (int)(t - d->en);
        } else if (got <= 0 && best >= (uint32_t)(r + STAND_PAD)) {
            got = order(d, u->slot, WQ_CAN_ATTACK, (uint16_t)WQ_NONE, t->x, t->z);
            if (got > 0) *ghost = (int)(t - d->en);
            if (got > 0 && !t->now && in_reach(d, u, t, own)) (*shell)++;
        }
        u->stand = (uint8_t)(got > 0);
    }
    return seen;
}

/* The candidate member u attacks: the focus where the resolver answers u for it and u has it within its range
   plus REACH_PAD, else u's nearest candidate the resolver answers it for that u has within that range or can
   travel to (unit_reaches); -1 for none. A defence THE STAND-OFF passes (defence_passed) is no candidate. */
/* THE SHORE COMMANDER IN THE FIGHT: 1 when member u's attack on enemy t keeps it clear of every commander of
   com[0..nc) it stands off. The engine closes an attacker to its range of the target, so an attack on t past u's
   ground reach (the reach THE STAND-OFF reads) brings u to the point at that reach from t on the line to u, which
   must lie outside each such commander's reach + STAND_PAD of its point for it (com_near); an attack on t within
   that reach does not move u and is always clear. So the fight never closes a member on the shore commander, nor
   on a unit beside its shore, inside the commander's reach -- which the stand-off's own attack (stand_off) holds to
   a commander in the member's range now. RESIDUAL: the engine's path to that point is its own, so on a coast that
   bends between the two points the path can pass nearer; a member's weapons of several ranges may close past its
   longest (THE STAND-OFF's HYSTERESIS). BOUND: one com_near */
static int attack_clear(const MDEC* d, const MUNIT* u, const MENEMY* t, const int16_t* com, int nc)
{
    const int32_t own = ground_reach(d, u->type);
    const uint32_t y = dist(u->x, u->z, t->x, t->z);
    int32_t px, pz;
    if (!nc || own <= 0 || y <= (uint32_t)own) return 1;
    px = t->x + (int32_t)((int64_t)(u->x - t->x) * own / (int64_t)y);
    pz = t->z + (int32_t)((int64_t)(u->z - t->z) * own / (int64_t)y);
    return !com_near(d, u, com, nc, px, pz);
}

static int target_of(const MDEC* d, const MUNIT* u, const int16_t* cand, const uint8_t* caim, int nc, int focus,
                     int fi, const int16_t* com, int ncom)
{
    uint32_t bd = 0;
    int target = -1, i;
    if (focus >= 0 && can_attack(u, caim[fi])) {
        const uint32_t x = dist(u->x, u->z, d->en[focus].x, d->en[focus].z);
        if (x <= (uint32_t)u->range + REACH_PAD && !defence_passed(d, u, &d->en[focus], x) &&
            attack_clear(d, u, &d->en[focus], com, ncom))
            return focus;
    }
    for (i = 0; i < nc; i++) {
        const uint32_t x = dist(u->x, u->z, d->en[cand[i]].x, d->en[cand[i]].z);
        if (can_attack(u, caim[i]) && (target < 0 || x < bd) &&
            (x <= (uint32_t)u->range + REACH_PAD ||
             unit_reaches(d, u->type, u->x, u->z, d->en[cand[i]].x, d->en[cand[i]].z)) &&
            !defence_passed(d, u, &d->en[cand[i]], x) && attack_clear(d, u, &d->en[cand[i]], com, ncom)) {
            target = cand[i];
            bd = x;
        }
    }
    return target;
}

/* A fighting squad's orders. The candidates are the TARGETS seen-now members of its contact nearest its
   centroid that are there this turn (target_now), armed or mobile ones before the rest. Every member attacks
   the FOCUS, the candidate of least hp / sum of the squad's pair rates on it -- the quickest kill, over
   FOCUS_TYPES types, by the type's maximum health, which is all the seat knows of an enemy's -- where it
   reaches it, else its own nearest candidate. A member attacks only a candidate the
   resolver answers it for (can_attack); one with none -- an anti-air unit in a ground fight, a unit with no
   waterweapon against submarines -- keeps with the squad: it moves to the centroid when it is farther than
   SPREAD_PX from it, and is given nothing nearer, so a member that can attack nothing costs no order while it
   stands with the squad. A member attacks a candidate only where it has it within its range plus REACH_PAD or
   can travel to it (target_of, unit_reaches), so no ship is sent at a target inland and no tank at one across
   the water; its moves go through move_to. EVERY MEMBER FIGHTS, whatever its health: the squad's side in each
   prediction, its wave's threshold, THE HOME and THE STAND count every member, so every member counted is one
   that fights. WHY: no army type heals by itself, so a member that left fights below a share of its health would
   leave every fight for the rest of its life, counted as a fighter everywhere it is not one (*The step back:
   removed*, research/notes/impai/decisions.md). Two passes over the members, so the decision's orders
   (mil_roots) go to the attacks first and to the centroid moves only with what is left; the second pass runs only
   when some member attacks. An enemy commander among the candidates is the focus before any quickest kill: it is
   the win condition (wave_goal). Only a unit the seat sees now is ever ordered at. Returns the members attacking:
   an attack order given now, or one the unit's head already holds. */
/* THE KITE (the owner's rule, 2026-12-02: a group that outranges what charges it backs away from the charge and
   kills it as it comes). Member u, in a fight with contact ct: when an armed mobile enemy of the contact, seen
   now, that hurts u and that u outranges (outranges: its reach + STAND_PAD + STAND_HYST within u's) is within its
   reach + KITE_PAD of u, u is moved straight away from the nearest such enemy to u's own reach of it, and fires
   as it goes (the engine aims a moving unit's slots at what is in range, AutoAim 0x49E1A0). 1 when the move was
   ordered; 0 otherwise -- no such enemy, no point (point_for), a point inside an enemy commander's reach
   (com_near) -- and the member takes the fight's attack as before. No commander is kited: THE STAND and the
   stand-off decide those. The trigger is inside u's reach by construction (outranges), so a kiting member has had
   the enemy in range since before it moved, and one the enemy does not close on gets its attack order back at the
   next decision. MEASURED 2026-12-02 (engine, 9 runs each, equal value, the trucks' margin): 24 Samsons that
   walk away from 27 charging Flashes -0.28 against -0.45 standing to fight, 8 from 9 -0.57 against -0.59.
   RESIDUAL: the point is tested against no other enemy's reach, so the move can back into a second group.
   BOUND: the contact's members once a member. */
#define KITE_PAD (STAND_PAD + STAND_HYST)   /* [hand-written] past the enemy's reach: where the backing off starts */
static int kite(MDEC* d, const MCONTACT* ct, const MUNIT* u, const int16_t* com, int ncom)
{
    const int32_t own = ground_reach(d, u->type);
    const MENEMY* near = NULL;
    uint32_t best = 0;
    int32_t px, pz;
    int16_t e;
    if (own <= 0) return 0;
    for (e = ct->first; e >= 0; e = d->en[e].next) {
        const MENEMY* m = &d->en[e];
        int32_t re;
        uint32_t y;
        if (!m->now || !m->mobile || !m->armed || m->type == WQ_NONE || m->type >= d->in->nti ||
            d->in->ti[m->type].cat == IMPAI_C_COMMANDER)
            continue;
        re = ground_reach(d, m->type);
        if (!outranges(own, re)) continue;
        y = dist(u->x, u->z, m->x, m->z);
        if (y >= (uint32_t)(re + KITE_PAD) || (near && y >= best) || !hurts_type(d, m->type, u->type)) continue;
        near = m;
        best = y;
    }
    if (!near || !best) return 0;
    px = near->x + (int32_t)((int64_t)(u->x - near->x) * own / (int64_t)best);
    pz = near->z + (int32_t)((int64_t)(u->z - near->z) * own / (int64_t)best);
    px = px < 0 ? 0 : px >= d->mw ? d->mw - 1 : px;
    pz = pz < 0 ? 0 : pz >= d->mh ? d->mh - 1 : pz;
    if (point_for(d, u->type, u->x, u->z, &px, &pz) <= 0 || com_near(d, u, com, ncom, px, pz)) return 0;
    return order(d, u->slot, WQ_CAN_MOVE, (uint16_t)WQ_NONE, px, pz) > 0;
}

static int fight(MDEC* d, int s)
{
    const MCONTACT* ct = &d->ct[d->sq[s].contact];
    int16_t cand[TARGETS];
    uint32_t cd[TARGETS];
    uint8_t caim[TARGETS];
    int16_t com[STAND_COMS];
    int nc = 0, k, focus = -1, fi = -1, attacking = 0, ncom = 0;
    int16_t e;
    for (e = ct->first; e >= 0; e = d->en[e].next) {
        const MENEMY* m = &d->en[e];
        const uint32_t x = dist(m->x, m->z, d->sq[s].x, d->sq[s].z) + (m->armed || m->mobile ? 0u : 4096u);
        uint8_t aim;
        int i;
        if (!m->now) continue;
        if (nc == TARGETS && x >= cd[nc - 1]) continue;
        if (!target_now(d, m, &aim)) continue;
        i = nc < TARGETS ? nc++ : nc - 1;
        while (i > 0 && cd[i - 1] > x) { cand[i] = cand[i - 1]; cd[i] = cd[i - 1]; caim[i] = caim[i - 1]; i--; }
        cand[i] = e;
        cd[i] = x;
        caim[i] = aim;
    }
    if (!nc) return 0;
    if (d->sq[s].trade && d->in->fc) {
        float best = 0.0f;
        int cls = 3;
        for (k = 0; k < nc; k++) {
            const uint16_t t = d->en[cand[k]].type;
            float sum = 0.0f;
            int j;
            if (t == WQ_NONE || t >= d->in->nti || raid_class(d->in->ti[t].cat) < 0 || !fc_type(d, t)) continue;
            for (j = 0; j < d->narmy; j++) {
                float r;
                int32_t range;
                if (d->army[j].sq == s && fc_type(d, d->army[j].type) &&
                    impai_fight_rate(d->in->fc, d->in->fit, d->army[j].type, t, &r, &range) == 0)
                    sum += r;
            }
            /* R4's order first: an extractor before energy before a maker, the quickest kill within a class */
            if (sum > 0.0f && (focus < 0 || raid_class(d->in->ti[t].cat) < cls ||
                               (raid_class(d->in->ti[t].cat) == cls && (float)d->in->fc->t[t].hp / sum < best))) {
                cls = raid_class(d->in->ti[t].cat);
                best = (float)d->in->fc->t[t].hp / sum;
                focus = cand[k];
                fi = k;
            }
        }
    }
    for (k = 0; k < nc && focus < 0; k++) {
        const uint16_t t = d->en[cand[k]].type;
        if (t != WQ_NONE && t < d->in->nti && d->in->ti[t].cat == IMPAI_C_COMMANDER) {
            focus = cand[k];
            fi = k;
        }
    }
    if (focus < 0 && d->in->fc && d->in->fc->nt) {
        uint16_t types[FOCUS_TYPES];
        float best = 0.0f;
        int nt = 0, i, j;
        for (i = 0; i < nc; i++) {
            const uint16_t t = d->en[cand[i]].type;
            for (j = 0; j < nt && types[j] != t; j++) {}
            if (j == nt && nt < FOCUS_TYPES && t != WQ_NONE && fc_type(d, t)) types[nt++] = t;
        }
        for (j = 0; j < nt; j++) {
            float sum = 0.0f;
            for (k = 0; k < d->narmy; k++) {
                float r;
                int32_t range;
                if (d->army[k].sq != s || !fc_type(d, d->army[k].type)) continue;
                if (impai_fight_rate(d->in->fc, d->in->fit, d->army[k].type, types[j], &r, &range) == 0) sum += r;
            }
            if (sum > 0.0f) {
                const float kill = (float)d->in->fc->t[types[j]].hp / sum;
                if (focus < 0 || kill < best) {
                    best = kill;
                    for (i = 0; i < nc && d->en[cand[i]].type != types[j]; i++) {}
                    focus = cand[i];
                    fi = i;
                }
            }
        }
    }
    ncom = squad_coms(d, s, com);
    for (k = 0; k < d->narmy && d->roots < d->plan->mil_roots; k++) {
        const MUNIT* u = &d->army[k];
        int target;
        if (u->sq != s || u->stand) continue;
        if (kite(d, ct, u, com, ncom)) {       /* THE KITE: it backs away firing, and counts as fighting */
            attacking++;
            continue;
        }
        if ((target = target_of(d, u, cand, caim, nc, focus, fi, com, ncom)) >= 0 &&
            order(d, u->slot, WQ_CAN_ATTACK, d->en[target].slot, d->en[target].x, d->en[target].z) > 0)
            attacking++;
    }
    for (k = 0; k < d->narmy && d->roots < d->plan->mil_roots && attacking; k++) {
        const MUNIT* u = &d->army[k];
        if (u->sq != s || u->stand || target_of(d, u, cand, caim, nc, focus, fi, com, ncom) >= 0 ||
            dist(u->x, u->z, d->sq[s].x, d->sq[s].z) <= SPREAD_PX)
            continue;
        squad_move(d, u, com, ncom, d->sq[s].x, d->sq[s].z);
    }
    return attacking;
}

/* A squad's members to (x, z): each to its spread point when it reaches it, else to the unspread point or its
   substitute (move_to), whose cache key is the squad's one point, so a squad costs one spiral a class. */
static void travel(MDEC* d, int s, int32_t x, int32_t z)
{
    int16_t com[STAND_COMS];
    const int nc = squad_coms(d, s, com);
    int k, n = 0;
    for (k = 0; k < d->narmy && d->roots < d->plan->mil_roots; k++) {
        const MUNIT* u = &d->army[k];
        int32_t px, pz;
        if (u->sq != s) continue;
        travel_point(d, u, n++, x, z, &px, &pz);
        if (!u->stand) squad_move(d, u, com, nc, px, pz);
    }
}

/* A RAID or a land SCOUT squad's members on THE RAID'S WAY to its point (way_point); a RAID goes to the point
   itself once it pushes or dives (THE HELD TARGET and THE DIVE: the turn in is made). WHY THE SCOUT: its goals lie
   on the enemy base's edge (THE BASE'S EDGE), and the straight line there crossed the towers -- 5 to 8 of 6 to 9
   FAVs lost a game against the owner's base (MEASURED 2026-12-02, runs/ownerbase-way1-*). */
static void way_travel(MDEC* d, int s)
{
    const IMPAI_SQUAD* q = &d->st->sq[s];
    const int32_t tx = q->tx * 32 + 16, tz = q->tz * 32 + 16;
    int32_t wx = tx, wz = tz;
    int k;
    for (k = 0; k < d->narmy && d->army[k].sq != s; k++) {}
    if (k < d->narmy &&
        (q->task == IMPAI_SQ_SCOUT ||
         (!(q->flags & RAID_DIVE) && dist(d->sq[s].x, d->sq[s].z, tx, tz) > (uint32_t)d->sq[s].range + RAID_PUSH_PX)))
        way_point(d, d->army[k].type, d->sq[s].x, d->sq[s].z, tx, tz, &wx, &wz);
    travel(d, s, wx, wz);
}

/* A STOP of army unit `slot`, standing at (x, z) px: the engine's Stop replaces its list and ends at once, leaving
   one Standby and the unit where it stands (engine/ui.md, Stop's handler 0x401C20: MEASURED 2026-10-27, an ARMCK
   held to 0.1 world units for 15 s). None for a unit that holds no task -- no order, a head the engine drops
   (WQ_OF_DROP: the Standby a stop leaves) or a factory's lone Park, which walks it off the yard (impai_brain.c,
   idle_head's rule) --, so a stopped unit costs no further root and a unit leaving its factory is not held on the
   yard. As order. */
static int halt(MDEC* d, uint16_t slot, int32_t x, int32_t z)
{
    WQ_ORDER o[2];
    const int h = d->q->ops->head(d->q, slot, &o[0]);
    if (h <= 0 || (o[0].flags & WQ_OF_DROP) ||
        (d->act_park > 0 && o[0].action == d->act_park && d->q->ops->orders(d->q, slot, o, 2) == 1))
        return 2;
    return order(d, slot, WQ_CAN_STOP, (uint16_t)WQ_NONE, x, z);
}

/* A FORM or RETREAT squad's members home, and a squad THE RETREAT HOME held: each to THE POINT HOME (point_home),
   about the rally point or its home point. INVARIANT: every member point_home answers for gets an order that
   replaces its head, unless the head already says it -- a move to its point, or with no point a stop (halt) --, so
   no member sent home keeps an attack it was given at the force it lost to. One the caches cannot answer for
   (-1) gets none this decision and is counted (IMPAI_MIL_OUT.unreached), as one with no point is: a capacity never
   stops a unit. */
static void travel_home(MDEC* d, int s)
{
    int k, n = 0;
    for (k = 0; k < d->narmy && d->roots < d->plan->mil_roots; k++) {
        const MUNIT* u = &d->army[k];
        int32_t px, pz;
        int p;
        if (u->sq != s || u->stand) continue;
        p = point_home(d, u, n++, &px, &pz);
        if (p <= 0) d->out->unreached++;
        if (p > 0) order(d, u->slot, WQ_CAN_MOVE, (uint16_t)WQ_NONE, px, pz);
        else if (!p) halt(d, u->slot, u->x, u->z);
    }
}

/* AN ATTACK THAT HAS ARRIVED WITH NOTHING TO ATTACK MOVES ON (orders): the point's sweep cell is stamped as its
   own members' (sweep_stamp), so the remembered commander and the sweep's cell there are spent, and the goal is
   chosen again (wave_goal); a goal the squad has not arrived at is taken, else -- no goal, or the same place, as a
   commander it sees but cannot attack or a structure it cannot hit -- the squad goes back to FORM. INVARIANT: an
   ATTACK squad never keeps a point it has arrived at while no member attacks, so it cannot hold an ATTACK slot
   standing -- a member shelling a remembered defence in reach (THE SHELLING HOLDS THE GOAL) keeps it there only
   until the goal's stall window ends it (goal_stalled, give_up); and form_attack forms no wave at a point the squad has arrived at, so FORM cannot turn it straight
   back. */
static void move_on(MDEC* d, int s)
{
    IMPAI_SQUAD* q = &d->st->sq[s];
    int32_t gx, gz;
    uint16_t gt;
    d->st->swept[sweep_cell(d, q->tx * 32 + 16, q->tz * 32 + 16)] = sweep_stamp(d);
    if (wave_goal(d, s, &gx, &gz, &gt) && attack_arrived(d, s, goal_point(gx), goal_point(gz)) != 1) {
        goal_to(d, s, gx, gz);
        q->closest = IMPAI_CLOSEST_NONE;
        aim(d, s, gt);
        return;
    }
    back_to_form(d, s);
}

/* THE GOAL'S PROGRESS, for each ATTACK squad its orders serve (orders): its goal progresses when the nearest of its
   members comes PROGRESS_PX nearer it than at the goal's last progress (IMPAI_SQUAD.closest, `since`), and while a
   member attacks; a goal moved more than ARRIVE_PX (goal_to), a goal taken on moving on (move_on) and a new task
   are measured afresh -- the next goal of a squad that gave one up may lie within ARRIVE_PX of it, and measured
   from the old goal's progress it would be given up at once, never tried. A goal that has
   not progressed for the plan's task_timeout plus the squad's travel to it (travel_ticks: THE TASK'S LIFETIME's
   allowance, so a detour round a lake or through a pass, which can hold the straight line for minutes, is not a
   stall) is GIVEN UP (give_up): its block goes into THE UNREACHED GOALS for the squad's layer, which the wave's
   known goals pass over for IMPAI_UNREACHED_T (goal_failed), and the squad moves on (move_on), which stamps the
   goal's sweep cell, so the sweep's next goal is another cell and the given-up one comes round again only after
   every other the squad reaches. INVARIANT, a bound: no ATTACK holds a goal it does not come nearer for more than
   task_timeout + TRAVEL_CAP plus a decision, and with THE ATTENTION that is every operation it holds, so a squad
   its members cannot bring to a point -- a pass the engine's path search does not find, a cliff the reach labels
   join -- holds neither the point nor a persona's room for good. WHY: on bar-nota-plainspasses-ca-2
   Normal's three operations went to one sweep cell on the map's north edge, (6736, 336), never reached it for
   45 000 ticks, and so never stamped it; the sweep chose it at every decision, no wave could start, and a FORM
   squad of 255 units worth 48 000 stood at home while the enemy's base stood unswept (bb11df10, MEASURED
   2026-11-15, the recording's s_mil). RESIDUAL: a goal chasing a target that moves more than ARRIVE_PX a decision
   is measured afresh each time; a squad whose nearest member edges PROGRESS_PX nearer once a window holds the goal
   for another. BOUND: the squad's members once a decision. */
static uint16_t members_near(const MDEC* d, int s, int32_t x, int32_t z)
{
    uint32_t best = 0xFFFFFFFFu;
    int k;
    for (k = 0; k < d->narmy; k++)
        if (d->army[k].sq == s) {
            const uint32_t y = dist(d->army[k].x, d->army[k].z, x, z);
            if (y < best) best = y;
        }
    best >>= 5;
    return (uint16_t)(best >= IMPAI_CLOSEST_NONE ? IMPAI_CLOSEST_NONE - 1 : best);
}

/* squad s's goal to (x, z), measured afresh when it moves more than ARRIVE_PX */
static void goal_to(MDEC* d, int s, int32_t x, int32_t z)
{
    IMPAI_SQUAD* q = &d->st->sq[s];
    if (dist(q->tx * 32 + 16, q->tz * 32 + 16, x, z) > ARRIVE_PX) q->closest = IMPAI_CLOSEST_NONE;
    q->tx = (int16_t)(x >> 5);
    q->tz = (int16_t)(z >> 5);
}

/* 1 when ATTACK squad s's goal has not progressed for task_timeout + its travel; progress taken, 0, otherwise. A
   `since` past now is recorded data and is measured afresh. */
static int goal_stalled(MDEC* d, int s, int attacking)
{
    IMPAI_SQUAD* q = &d->st->sq[s];
    const uint16_t n = members_near(d, s, q->tx * 32 + 16, q->tz * 32 + 16);
    if (q->closest == IMPAI_CLOSEST_NONE || attacking || d->now < q->since ||
        (uint32_t)n + PROGRESS_PX / 32 <= q->closest) {
        q->closest = n;
        q->since = d->now;
        return 0;
    }
    return d->now - q->since > (uint32_t)d->plan->task_timeout + travel_ticks(d, s);
}

/* 1 when squad s's layer gave up a goal within ARRIVE_PX of (x, z) less than IMPAI_UNREACHED_T ago */
static int goal_failed(const MDEC* d, int s, int32_t x, int32_t z)
{
    return unreached(d, d->st->sq[s].layer, x, z);
}

/* block (bx, bz) given up by layer L now: into the ring of THE UNREACHED GOALS, oldest overwritten */
static void unreached_add(MDEC* d, unsigned L, int bx, int bz)
{
    IMPAI_GOALFAIL* f = &d->st->unreached[d->st->unreached_next % IMPAI_UNREACHED];
    f->bx = (int16_t)bx;
    f->bz = (int16_t)bz;
    f->t = d->now ? d->now : 1u;
    f->layer = (uint8_t)L;
    d->st->unreached_next = (uint8_t)((d->st->unreached_next % IMPAI_UNREACHED + 1) % IMPAI_UNREACHED);
}

/* squad s gives its goal up: into the ring, oldest overwritten, and on (move_on) */
static void give_up(MDEC* d, int s)
{
    IMPAI_SQUAD* q = &d->st->sq[s];
    unreached_add(d, q->layer, q->tx, q->tz);
    d->out->stalled++;
    move_on(d, s);
}

/* THE BUDGET's reserve: `want` actions, held below the persona's burst so a full bucket always has one to spend --
   min(want, burst_mil - 1), 0 at a burst of 1; with no budget acts is ACTS_NONE and the reserve never binds */
static int acts_kept(const MDEC* d, int want)
{
    const int room = (int)d->in->persona->burst_mil - 1;
    return want < room ? want : room > 0 ? room : 0;
}

/* THE BUDGET (impai_react.c): one squad served is one action, a group order as a player gives it, its members'
   orders all part of it; a squad served with no order given costs none. The squads never spend
   the bucket's last acts_kept(COM_ACTS_KEPT) actions, so the next decision's commander has one whatever the
   squads did -- the horizon THE COMMANDER'S SAFETY counts on (commander). With no action to spend the round robin
   stops at the squad, which the next decision serves first, as at the order bound. */
static void orders(MDEC* d)
{
    int i, start = d->st->next_squad % IMPAI_SQUADS, stop = -1;
    for (i = 0; i < IMPAI_SQUADS; i++) {
        const int s = (start + i) % IMPAI_SQUADS;
        const IMPAI_SQUAD* q = &d->st->sq[s];
        const int roots = d->roots;
        if (d->roots >= d->plan->mil_roots) { stop = s; break; }
        if (q->task == IMPAI_SQ_FREE || !d->sq[s].n) continue;
        if (d->acts < 1 + acts_kept(d, COM_ACTS_KEPT)) { stop = s; break; }
        /* A SQUAD NEVER STANDS WHILE IT HAS NOTHING TO FIGHT. INVARIANT: in each decision a squad with a task
           point either has a member attacking (fight's count: ordered now or already at its head) or its members
           are sent on to its point as with no contact -- FORM, RETREAT and a DEFEND THE RETREAT HOME held home
           (travel_home), DEFEND, ATTACK and RAID to theirs -- and an ATTACK's goal was chosen before, and whatever,
           the contact test found (tasks).
           So a contact holding nothing the squad can attack -- a submarine for a land squad, a target across
           water -- cannot hold a wave at the centroid. An ATTACK that has arrived at its point moves on or goes
           back to FORM first (move_on), so it is never sent to where it stands. */
        const int fought = d->sq[s].contact >= 0 && q->task != IMPAI_SQ_RETREAT && q->task != IMPAI_SQ_SCOUT;
        int ghost = -1, shell = 0;
        const int stood = q->task == IMPAI_SQ_ATTACK ? stand_off(d, s, &ghost, &shell) : 0;
        if ((fought && fight(d, s) > 0) || stood) {
            if (q->task == IMPAI_SQ_ATTACK) goal_stalled(d, s, 1);
        } else {
            if (q->task == IMPAI_SQ_ATTACK) {
                const int at = attack_arrived(d, s, q->tx * 32 + 16, q->tz * 32 + 16);
                if (at == 1 && !shell) move_on(d, s);
                else if ((at == 0 || (at == 1 && shell)) && goal_stalled(d, s, 0)) {
                    if (ghost >= 0) unreached_add(d, q->layer, d->en[ghost].x >> 5, d->en[ghost].z >> 5);
                    give_up(d, s);
                }
            }
            if (q->task == IMPAI_SQ_FORM || q->task == IMPAI_SQ_RETREAT || d->sq[s].held) travel_home(d, s);
            else if (q->task == IMPAI_SQ_RAID || (q->task == IMPAI_SQ_SCOUT && q->layer == TASIM_LAYER_LAND))
                way_travel(d, s);
            else if (q->task != IMPAI_SQ_FREE) travel(d, s, q->tx * 32 + 16, q->tz * 32 + 16);
        }
        if (d->roots > roots) d->acts--;
    }
    d->st->next_squad = (uint8_t)(stop >= 0 ? stop : (start + 1) % IMPAI_SQUADS);
}

/* ---- 6. the commander's safety ---- */

#define BLAST_PAD_PX  64        /* the commander keeps this far past a seen enemy commander's blast radius: MEASURED
                                   in the bar's round 1, 14 of 14 mutual kills with the commanders <= 484 px apart
                                   the step before, against a 475 px radius                                    */
#define LEASH_PAD_PX  512       /* past the commander's reach before the military brings it home              */
#define COM_STAY_MARGIN 0.5f    /* the margin the commander's own side must be predicted to win by for it to stand
                                   (THE STAND) [hand-written: the bar's to move]                               */
_Static_assert(IMPAI_BLAST_SEEN_T == 2 * SAFE_TICKS, "the approach holds up to as long again past the flight");
#define SPEED_HELD    (16 << 16)    /* a maxvelocity read as data: held to 16 px a tick, so a blast's keep,
                                       2^20 x (H + H + age) with H at most 150 + 135 and age at most
                                       IMPAI_BLAST_SEEN_T 600, stays below 2^20 x 1 170 < 2^31 (its sum is int64 all
                                       the same)                                                              */

static int32_t speed_held(int32_t s) { return s < 0 ? 0 : s > SPEED_HELD ? SPEED_HELD : s; }

/* THE KEEP from a foe's commander of `type` seen `age` ticks ago, both commanders' speeds sp_own and sp_foe held
   (speed_held), over THE HORIZON H (commander): its blast_r + BLAST_PAD_PX + the own commander's approach over H
   and the foe's over H + age, the age held to IMPAI_BLAST_SEEN_T; a foe speed that reads 0 takes the own commander's.
   THE BLAST and THE BLAST'S APPROACH both keep this, so the flight and the economy read one distance. */
static uint32_t blast_keep(const IMPAI_TINFO* ti, unsigned type, int32_t sp_own, int32_t sp_foe, uint32_t H, uint32_t age)
{
    if (!sp_foe) sp_foe = sp_own;
    if (age > IMPAI_BLAST_SEEN_T) age = IMPAI_BLAST_SEEN_T;
    return (uint32_t)ti[type].blast_r + BLAST_PAD_PX +
           (uint32_t)(((int64_t)sp_own * H + (int64_t)sp_foe * (H + age)) >> 16);
}

/* THE BLAST'S APPROACH, the economy's half of THE BLAST (commander): 1 when the commander of type `ctype` at
   (cx, cz) px, sent to work at the point (x, z), would walk nearer to where a foe's commander was seen within the
   last IMPAI_BLAST_SEEN_T ticks, to within that commander's keep (blast_keep, the flight's own). THE WALK, not the site:
   a task the commander works at works within its builddistance (WQ_DEF.reach) of the point, so a point within that
   of it walks it nowhere and is never refused, and otherwise it walks straight towards the point until it is that
   far from it, where the walk ends; a move (`to_point`: a walk to a feature believed there)
   walks to the point itself, so its end is the point. The end is what is tested. Moving away or across is never
   refused, and a move with no job -- the turn back, THE YARD's move off a yard -- is not tested (impai_build.c,
   order_mode): it leaves a threat or a factory's way. So no economy task
   walks the commander towards a commander it fled or could meet within the blast while the sighting is recent.
   WHY: on bar-eota-lavamania-ac-2 at 1a9350ea the seat's commander, handed back 300 ticks after fleeing the
   enemy's commander seen 1 000 px off, walked 130 px towards where it was seen while the enemy's commander, unseen
   for 540 ticks, walked 550 px towards it; seen at 393 px, it died to the seat's army 302 ticks later and its
   blast took the seat's commander with it, 57 units against 14 (MEASURED 2026-11-15, the recording's units and
   s_mil.foe). WHY IMPAI_BLAST_SEEN_T: it runs from the sighting, so it covers the flight's SAFE_TICKS and up to as
   long again past the hand-back -- 15 to 300 ticks, by when in look_mil the flight began --, which covers the 540
   ticks measured; held to IMPAI_DRY_T instead, the keep grew to about
   6 600 px at CORCOM's speed and refused every site nearer the foe than the commander for a minute and more. At
   most it is blast_r + 64 px + the two commanders' approach over
   2 H + 600 ticks. RESIDUAL: a commander unseen can come from where it was not seen, or after IMPAI_BLAST_SEEN_T; the
   military flees one seen within its keep (THE BLAST), straight away (THE FLIGHT); a walk that bends round the
   ground ends elsewhere than the straight line's end. BOUND: WQ_SEATS entries, a def read each, and the
   commander's def once. */
int impai_blast_nearer(const WORLDQ* q, const IMPAI_MIL* st, const IMPAI_VIEW* v, const IMPAI_TINFO* ti, unsigned nti,
                       const IMPAI_PERSONA* p, uint32_t now, int ctype, int to_point, int32_t cx, int32_t cz,
                       int32_t x, int32_t z)
{
    const uint32_t H = p ? p->look_mil + p->react : 0;
    WQ_DEF def;
    int32_t sp_own, ex = x, ez = z;
    uint32_t walk, reach;
    int k;
    if (!q || !st || !v || !ti || !q->ops->def(q, ctype, &def)) return 0;
    reach = to_point ? 0u : def.reach;
    walk = dist(cx, cz, x, z);
    if (walk <= reach) return 0;
    if (reach) {
        ex = cx + (int32_t)((int64_t)(x - cx) * (int64_t)(walk - reach) / (int64_t)walk);
        ez = cz + (int32_t)((int64_t)(z - cz) * (int64_t)(walk - reach) / (int64_t)walk);
    }
    sp_own = speed_held(def.speed);
    for (k = 0; k < WQ_SEATS; k++) {
        const IMPAI_FOE* f = &st->foe[k];
        const IMPAI_SEEN* r;
        WQ_DEF fdef;
        uint32_t age, y;
        int32_t px, pz;
        if (f->slot == WQ_NONE || !f->slot || f->slot >= v->nrows || now < f->t || (age = now - f->t) > IMPAI_BLAST_SEEN_T)
            continue;
        r = &v->rows[f->slot].seat[v->seat];
        if (r->type == WQ_NONE || r->type >= nti || ti[r->type].cat != IMPAI_C_COMMANDER) continue;
        px = f->bx * 32 + 16;
        pz = f->bz * 32 + 16;
        y = dist(ex, ez, px, pz);
        if (y <= blast_keep(ti, r->type, sp_own, speed_held(q->ops->def(q, (int)r->type, &fdef) ? fdef.speed : 0), H, age) &&
            y < dist(cx, cz, px, pz))
            return 1;
    }
    return 0;
}

/* THE COMMANDER'S JOB: every order the military gives the commander -- a flight, the leash, a D-gun -- replaces
   its list (WQ_CMD_NEW), so the economy job it held ends here with no failure, its far record kept
   (impai_job_end), as a reclaim another hand replaced does (impai_brain.c, REPLACED): the site is not failed for
   the seat, nor the commander held back from it, because the military took the commander on its way; a frame it
   began stays a building of the seat's, which the assist finishes. A squad job is the military's own, and a
   commander holds none. */
static void release_commander(MDEC* d)
{
    IMPAI_JOB* j = &d->in->job[d->com];
    if (j->kind == IMPAI_JOB_RECLAIM) d->out->rc_taken = 1;
    if (j->kind != IMPAI_JOB_NONE && j->kind != IMPAI_JOB_SQUAD) impai_job_end(j);
}

/* THE WINDOW IS DATA, as a marker is (impai_react.c, impai_com_marked): safe_until is read from the seat's own
   record, which a recording restores, and no decision sets it past now + SAFE_TICKS, so a restored window past
   that holds nothing -- a corrupt one cannot keep the commander from the economy and the D-gun for the rest of
   the game. */
int impai_com_safe(uint32_t until, uint32_t now)
{
    return until > now && until - now <= SAFE_TICKS;
}

/* THE FLIGHT from the point (tx, tz) to `keep` px of it: of the anchor and the own structures within comm_r of the
   anchor, those `keep` or more from the point are SAFE, and the commander moves to the safe one that opens the gap
   the most for each px walked to it -- its distance from the point less the commander's, over the walk -- ties to
   the anchor, then to the lower own[] index; with none safe, to whichever lies farthest from the point, ties the
   same. WHY THE GAP AND NOT THE FARTHEST: the farthest point may lie across the threat's line, and a walk across it
   opens the gap at a fraction of the commander's speed: on bar-eota-lavamania-ac-2 at 1a9350ea the Easy seat's
   commander fled the enemy's commander seen 393 px off by walking north to a structure farthest from it, the gap
   was 342 px when the seat's army killed the enemy's commander 302 ticks later, and its blast, 475 px, took both
   (MEASURED 2026-11-15, the recording's units and s_mil.foe); a walk straight away would have opened it to about
   600. The flight is the military's for SAFE_TICKS (IMPAI_MIL.safe_until, which the economy's census honours) when the move is given or
   already at its head -- so a move with no point, or one the resolver refused, leaves it to the economy. The
   destination is in the base by construction, the anchor's substitute aside (move_to; the anchor is the
   commander's own start cell, so its component's). MEASURED in the bar's round 1: with the farthest own structure
   anywhere, 94 of the 105 distinct safety moves went past comm_r, median 2 470 px, at most 6 553 px. A
   structure's point is its centre, which the commander cannot reach, so the move never ends by itself (MEASURED
   in the bar's cmdr run: it stopped 39-51 px short, p10-p90, the move holding its head); the economy's hand-back,
   not the move's end, returns it to the economy once the window lapses (impai_brain.c, THE HAND-BACK). RESIDUAL:
   a threat between the commander and every candidate is fled through. */
static int flee(MDEC* d, int32_t tx, int32_t tz, uint32_t keep)
{
    const int64_t at = dist(d->com_x, d->com_z, tx, tz);
    int32_t x = d->ax, z = d->az, sx = 0, sz = 0;
    uint32_t far = dist(d->ax, d->az, tx, tz);
    int64_t best_num = 0, best_den = 1;
    int k, r, safe = 0;
    if (d->acts < 1) return 0;
    for (k = -1; k < d->nown; k++) {
        const int32_t ox = k < 0 ? d->ax : d->own[k].x, oz = k < 0 ? d->az : d->own[k].z;
        const uint32_t y = dist(ox, oz, tx, tz), w = dist(ox, oz, d->com_x, d->com_z);
        const int64_t num = (int64_t)y - at, den = w ? (int64_t)w : 1;
        if (k >= 0 && dist(ox, oz, d->ax, d->az) > d->plan->comm_r) continue;
        if (k >= 0 && y > far) {
            far = y;
            x = ox;
            z = oz;
        }
        if (y >= keep && (!safe || num * best_den > best_num * den)) {
            safe = 1;
            best_num = num;
            best_den = den;
            sx = ox;
            sz = oz;
        }
    }
    if (safe) {
        x = sx;
        z = sz;
    }
    if ((r = move_to(d, (uint16_t)d->com, d->com_type, d->com_x, d->com_z, x, z)) > 0) {
        d->st->safe_until = d->now + SAFE_TICKS;
        d->out->safe++;
        if (r == 1) {
            release_commander(d);
            d->acts--;
        }
    }
    return r;
}

static const IMPAI_TINFO* dgun_armed(MDEC* d, float* worth);
static int dgun_class(const MDEC* d, const MENEMY* m, float worth);

/* 1 when THE D-GUN's own rules could fire the commander's D-gun at a member of contact c this decision: the
   commander armed with one now (dgun_armed: a D-gun type, outside the military's window, the stored energy for
   the shot and dgun_reserve) and a member it would take as a target (dgun_class: seen now, identified -- never a
   radar contact --, worth the shot, no commander). Where the member and the commander stand is not tested --
   the range, the reach and the guard (dgun) --: the stand predicts the fight as the two sides close. */
static int dgun_could(MDEC* d, int c)
{
    float worth;
    int16_t e;
    if (!dgun_armed(d, &worth)) return 0;
    for (e = d->ct[c].first; e >= 0; e = d->en[e].next)
        if (dgun_class(d, &d->en[e], worth)) return 1;
    return 0;
}

/* THE STAND (commander, step 2): 1 when the commander, within comm_r of the anchor, and its army `army` are
   predicted to beat contact c, side b, by COM_STAY_MARGIN or more, the gap the fronts' with the commander among
   side a's members; enemy e is the contact's member nearest the commander. The commander's CommandFire weapons
   count only while its D-gun could fire at the contact this decision (dgun_could); otherwise its entry is
   flagged IMPAI_FE_NO_COMMANDFIRE and fights with its other weapons alone. A refused or spent prediction is 0. */
static int stands(MDEC* d, const SIDEIN* army, const SIDEIN* b, int c, int16_t e, uint32_t gap)
{
    SIDEIN a;
    float m = -1.0f;
    const uint32_t y = dist(d->com_x, d->com_z, d->en[e].x, d->en[e].z);
    if (dist(d->com_x, d->com_z, d->ax, d->az) > d->plan->comm_r) return 0;
    side_commander_first(d, army, (uint16_t)(dgun_could(d, c) ? 0u : IMPAI_FE_NO_COMMANDFIRE), &a);
    return predict(d, &a, b, (int32_t)(y < gap ? y : gap), 1, 1, &m) == 0 && m >= COM_STAY_MARGIN;
}

/* THE COMMANDER'S SAFETY, three steps; the first that moves the commander ends it. Run before the squads'
   orders, so that the decision's order budget cannot starve it, and under a persona's bucket the squads leave
   the next decision's commander an action (orders, COM_ACTS_KEPT), so it can move at every decision. Everything
   it reads is the seat's own: its
   column of the knowledge rows (the commander's memory, IMPAI_MIL.foe, written from it in picture; the contacts)
   and its own units.
   1. THE BLAST. A commander within the blast radius of a dying commander dies with it, whoever killed which, and
      the D-gun's range (240 px, ARMCOM's and CORCOM's) is inside that radius (475 px), so no D-gun duel ends
      otherwise. Of the foes' commanders the memory holds as seen within the last look_mil ticks -- the row at
      its slot still a commander type, else the slot is another unit's now -- the nearest within its KEEP flees
      it: keep = its type's blast_r + BLAST_PAD_PX + the approach of both over THE HORIZON H = look_mil + react,
      the ticks from this decision until the next one's orders can move the commander -- the own commander's
      speed over H and the foe's over H plus the time since it was seen -- so the gap is still open when the
      military can act again (blast_keep, which THE BLAST'S APPROACH keeps too). A speed is the type's maxvelocity
      held to SPEED_HELD; a foe type whose speed reads 0 takes the own commander's. It flees straight away (THE
      FLIGHT), and for IMPAI_BLAST_SEEN_T after the sighting the economy never walks it to within the keep nearer to where
      the foe's commander was seen (THE BLAST'S APPROACH, impai_blast_nearer). RESIDUAL: a
      foe's commander faster than ours can follow it; one unseen can come from where it was not seen, and is fled
      only once seen; other large blasts -- fusion plants, the Krogoth -- are not kept clear of.
   2. THE CONTACT. The contact of most value with a member within IMPAI_CMD_SAFE_PX of the commander that is armed
      or never identified is predicted: side a the army within CMD_ARMY_PX of the commander, WITHOUT the
      commander, side b the contact (side_contact), the gap the distance from e*, the contact's member nearest
      the commander, to side a's member nearest it. The commander's death ends the side, so it stays where its
      army would win alone (a margin of at least 0) or where THE STAND holds; otherwise it flees e*, and an empty
      side a predicts -1 without spending a prediction. This first prediction leaves the commander off side a
      because the fight content counts its D-gun as firing on its own (tagpu_worldq.c, the fight filler), which an
      ImpAI seat's weapon scan never does; and there is no value gate: the commander's cost (30 423 for ARMCOM,
      24 109 for CORCOM, metal + energy / 60 from the retail FBIs) was above every army contact, and the old gate
      left safe=0 in 162 of the round's 222 seat-games. RESIDUAL: past comm_r a lone armed scout still steps the
      commander back for SAFE_TICKS, and IMPAI_CMD_SAFE_PX does not scale with Easy's 150-tick decision.
      THE STAND (stands): when the army alone does not win, the commander stays where side a WITH the commander
      wins by COM_STAY_MARGIN or more, while it stands within comm_r of the anchor; otherwise it flees as above,
      from a contact that is close in the prediction as from a stronger one. The fight content fires a
      CommandFire weapon on its own, while an ImpAI seat fires it only by THE D-GUN's rule (its weapon scan runs
      with argument 0, 0x408A88..0x408A96, DISASSEMBLED: research/notes/impai/decisions.md), so the commander's
      D-gun counts only while that rule could fire it at the contact this decision -- outside the window, the
      stored energy for the shot and dgun_reserve, a member seen now, identified, worth the shot and no commander
      (dgun_could) --, and otherwise its entry fights without it (IMPAI_FE_NO_COMMANDFIRE). RESIDUAL: a counted
      D-gun fires at its reload in the prediction, where the seat orders it at one target a decision and the
      guard can refuse that target; the margin is what bounds that overrating [INFERRED]. MEASURED in
      the bar's cmdr run (65 games, the commander's head every 300 ticks): 249 of 461 flight runs began with 3 or
      fewer armed enemies within 800 px, and in ne-troutfarm-ca-2 the commander fled 1-8 raiders around its base
      for 11 000 ticks while 78 constructor frames died on its factory's yard. The second prediction counts
      against predict_max as every prediction does, so a decision with none left flees.
   3. THE LEASH, a bound on where the commander stands, whatever moved it: farther than its reach + LEASH_PAD_PX
      from the anchor -- the reach FAR_PATCH_K x comm_r, the farthest site any economy order gives it: THE
      COMMANDER WALKS OUT's extractors and THE FINISH AT SEA's sea plant (impai_build.c, impai_spot_pick and
      sea_radius) -- it moves to the anchor, which holds the window as the flight does. The engine moves units between decisions
      (defaults, pushes), so between two decisions the commander passes the leash by at most its speed
      x (look_mil + react). */
static void commander(MDEC* d)
{
    const IMPAI_PLAN* plan = d->plan;
    const IMPAI_VIEW* v = d->in->view;
    const uint32_t look = d->in->persona->look_mil, H = look + d->in->persona->react;
    int32_t sp_own;
    int c, k, r, worst = -1, foe = -1;
    uint32_t foe_d = 0, foe_keep = 0, reach;
    if (!d->com) return;
    sp_own = speed_held(type_speed(d, d->com_type));
    for (k = 0; k < WQ_SEATS && v; k++) {
        const IMPAI_FOE* f = &d->st->foe[k];
        const IMPAI_SEEN* r;
        uint32_t age, keep, y;
        int32_t sp;
        if (f->slot == WQ_NONE || !f->slot || f->slot >= v->nrows || d->now < f->t || (age = d->now - f->t) > look)
            continue;
        r = &v->rows[f->slot].seat[v->seat];
        if (r->type == WQ_NONE || r->type >= d->in->nti || d->in->ti[r->type].cat != IMPAI_C_COMMANDER) continue;
        sp = speed_held(type_speed(d, r->type));
        keep = blast_keep(d->in->ti, r->type, sp_own, sp, H, age);
        y = dist(f->bx * 32 + 16, f->bz * 32 + 16, d->com_x, d->com_z);
        if (y <= keep && (foe < 0 || y < foe_d)) {
            foe = k;
            foe_d = y;
            foe_keep = keep;
        }
    }
    if (foe >= 0 && flee(d, d->st->foe[foe].bx * 32 + 16, d->st->foe[foe].bz * 32 + 16, foe_keep) > 0) return;
    for (c = 0; c < d->nct; c++) {
        int16_t e;
        int near = 0;
        for (e = d->ct[c].first; e >= 0 && !near; e = d->en[e].next)
            near = (d->en[e].armed || d->en[e].type == WQ_NONE) &&
                   dist(d->en[e].x, d->en[e].z, d->com_x, d->com_z) <= IMPAI_CMD_SAFE_PX;
        if (near && (worst < 0 || d->ct[c].value > d->ct[worst].value)) worst = c;
    }
    if (worst >= 0) {
        SIDEIN a, b;
        float m = -1.0f;
        const int16_t e = contact_nearest(d, worst, d->com_x, d->com_z);
        uint32_t gap = 0x7FFFFFFFu;
        memset(&a, 0, sizeof a);
        for (k = 0; k < d->narmy; k++)
            if (!scout_only(&d->army[k]) && dist(d->army[k].x, d->army[k].z, d->com_x, d->com_z) <= CMD_ARMY_PX) {
                side_add(&a, d->army[k].type, hp_frac(&d->army[k]));
                if (e >= 0) {
                    const uint32_t y = dist(d->army[k].x, d->army[k].z, d->en[e].x, d->en[e].z);
                    if (y < gap) gap = y;
                }
            }
        side_contact(d, worst, &b);
        if (e >= 0 && !(predict(d, &a, &b, (int32_t)gap, 1, 1, &m) == 0 && !(m < 0.0f)) &&
            !stands(d, &a, &b, worst, e, gap) && flee(d, d->en[e].x, d->en[e].z, IMPAI_CMD_SAFE_PX) > 0)
            return;
    }
    reach = (uint32_t)FAR_PATCH_K * plan->comm_r;
    if (dist(d->com_x, d->com_z, d->ax, d->az) > reach + LEASH_PAD_PX && d->acts >= 1 &&
        (r = move_to(d, (uint16_t)d->com, d->com_type, d->com_x, d->com_z, d->ax, d->az)) > 0) {
        d->st->safe_until = d->now + SAFE_TICKS;
        d->out->leash = 1;
        if (r == 1) {
            release_commander(d);
            d->acts--;
        }
    }
}

/* ---- 6b. the D-gun ----

   THE D-GUN IS ORDERED, never automatic: an ImpAI seat's weapon scan runs with argument 0, which leaves
   CommandFire weapons alone (0x408A88..0x408A96), as a human seat's does. The commander D-guns one target when
   all of these hold: the target is SEEN NOW (an identified enemy row with IMPAI_NOW or IMPAI_PASS -- never a ghost,
   never a radar contact never identified); the seat's stored energy is at least the shot's plus dgun_reserve of
   its energy storage; the target is WORTH THE SHOT, its value at least the shot's energy in metal (energy /
   TASIM_ROLES_R); and THE D-GUN'S GUARD passes it (spares). Of those within the D-gun's range of the commander --
   the row's block centre plus the block's half diagonal, 24 px, inside the weapon's range -- the most valuable,
   ties to the lower slot, so a target among the seat's own units is passed over for the next. NEVER A COMMANDER:
   its death blast reaches past the D-gun's range (THE BLAST, commander), so the shot is a draw; the safety
   already keeps the commander farther from a seen one, and this holds it for one it has not kept clear of. NEVER
   PAST THE REACH: a target farther than comm_r from the anchor is not shot, because an ordered attack chases its
   target (Attack_Chase 0x4034A0, DISASSEMBLED, engine/orders.md); RESIDUAL: a chase that starts inside the reach
   can follow its target out until the target dies. Not while the commander is the military's for its safety or
   its leash. BOUNDS: the range, the energy and the radius are the content's, held at the build; the economy's
   floats are compared so that a value not finite refuses the shot. A target must be there this turn
   (target_now). The order ends the commander's economy job with no failure (THE COMMANDER'S JOB). */

/* THE D-GUN'S GUARD: a shot is refused when it could reach a friendly unit -- one of the seat's own, its
   structures and unfinished frames included, or an ally's -- or the commander itself:
   - THE LINE. A unit whose point lies within the shot's radius (IMPAI_TINFO.dgun_r) plus its clearance of the
     line from the commander toward the target, out to the weapon's whole range past the commander whatever the
     shot does at its target [INFERRED: a shot ends at its range, as the line-of-sight path's death at
     GameTime + (range << 16) / weaponvelocity does, 0x49CB1C..0x49CB3A, engine/weapons.md]. The target is known
     by its 32-px block only, so the line may point anywhere through a disc of 24 px round the block's centre:
     at a distance t along it the band widens by 24 t / (d - 24), d the block centre's distance, the divisor
     held at 1 or more, so a target within 25 px of the commander widens it past any range.
   - THE BLAST. A unit within the target's death blast (IMPAI_TINFO.blast_r, or the shot's radius when larger)
     plus 24 px of the block and its clearance; and the commander itself within the target's blast plus
     BLAST_PAD_PX and 24 px, the rule THE BLAST keeps against a seen commander.
   A unit's clearance is the half diagonal of its type's footprint plus DGUN_CLEAR_PX. The seat's own units are
   read at their positions this turn, by a walk of its slot block; an own unit outside the block and an ally's
   are read from the seat's rows, at their block's centre, so theirs adds 24 px of the block and the farthest
   their type moves in IMPAI_ROW_AGE_MAX ticks, the row's age. INVARIANT: no friendly unit stands in the band
   or the blast when the order is given; when more than DGUN_SPARE_MAX of them stand near enough to matter, or
   the seat's units cannot be read, no shot. RESIDUAL: a unit that walks into the line after the order, and a
   second shot at the same target, which the order keeps firing until the target dies, are not tested again;
   one retail shot does 30 000 damage (engine/weapons.md), past every retail unit's health. COST: one walk of
   the seat's slot block and of the view's rows, only when a target passes every other test. */
#define DGUN_CLEAR_PX 32        /* past the shot's radius and a footprint [hand-written: the bar's to move]      */
#define BLOCK_HALF_PX 24        /* a 32-px block's half diagonal, 22.6, rounded up                              */

/* the half diagonal of a type's footprint, px, a footprint past 1..WQ_FOOT_MAX cells taken as one cell */
static int32_t foot_r(const IMPAI_TINFO* t)
{
    const int64_t fx = t->fx > 0 && t->fx <= WQ_FOOT_MAX ? t->fx * 16 : 16;
    const int64_t fz = t->fz > 0 && t->fz <= WQ_FOOT_MAX ? t->fz * 16 : 16;
    return (int32_t)(impai_isqrt((uint64_t)(fx * fx + fz * fz)) / 2 + 1);
}

static int spare_add(MDEC* d, int32_t x, int32_t z, int32_t r, uint32_t reach)
{
    if (dist(x, z, d->com_x, d->com_z) > reach + (uint32_t)r) return 0;
    if (d->nspare >= DGUN_SPARE_MAX) return -1;
    d->spare[d->nspare].x = x;
    d->spare[d->nspare].z = z;
    d->spare[d->nspare].r = r;
    d->nspare++;
    return 0;
}

/* the friendly units within `reach` (plus their own clearance) of the commander into d->spare: -1 when the seat's
   units cannot be read or more than DGUN_SPARE_MAX of them stand there */
static int spare_list(MDEC* d, uint32_t reach)
{
    const IMPAI_MIL_IN* in = d->in;
    const IMPAI_VIEW* v = in->view;
    int first, last, slot, i;
    d->nspare = 0;
    if (!v || !d->q->ops->seat_units(d->q, &first, &last)) return -1;
    for (slot = first < 1 ? 1 : first; slot <= last && slot < (int)in->njob; slot++) {
        WQ_UNIT u;
        if (slot == d->com || !d->q->ops->unit(d->q, slot, &u) || !u.type || u.type >= in->nti) continue;
        if (spare_add(d, u.pos[0] >> 16, u.pos[2] >> 16, foot_r(&in->ti[u.type]) + DGUN_CLEAR_PX, reach) < 0)
            return -1;
    }
    for (i = 1; i < v->nrows; i++) {
        const IMPAI_SEEN* w = &v->rows[i].seat[v->seat];
        int32_t sp;
        if (i == d->com || !w->how || w->type == WQ_NONE || w->type >= in->nti || w->owner >= WQ_SEATS) continue;
        if (w->how & IMPAI_OWN) {
            if (i >= first && i <= last) continue;
        } else if (w->owner == (unsigned)v->seat || !((v->allies >> w->owner) & 1u)) {
            continue;
        }
        sp = type_speed(d, w->type);
        sp = sp > 0 ? (int32_t)(((int64_t)sp + 65535) >> 16) : 0;
        if (sp > 255) sp = 255;
        if (spare_add(d, w->bx * 32 + 16, w->bz * 32 + 16,
                      foot_r(&in->ti[w->type]) + DGUN_CLEAR_PX + BLOCK_HALF_PX + IMPAI_ROW_AGE_MAX * sp, reach) < 0)
            return -1;
    }
    return 0;
}

/* 1 when the guard lets the commander D-gun target m (THE D-GUN'S GUARD); d->spare holds every friendly unit
   that can stand in the line or a candidate's blast */
static int spares(const MDEC* d, const MENEMY* m, uint32_t range, uint32_t shot_r)
{
    const uint32_t blast = d->in->ti[m->type].blast_r, hit = blast > shot_r ? blast : shot_r;
    const int64_t ax = m->x - d->com_x, az = m->z - d->com_z;
    const int64_t dd = (int64_t)dist(d->com_x, d->com_z, m->x, m->z);
    const int64_t den = dd - BLOCK_HALF_PX > 1 ? dd - BLOCK_HALF_PX : 1;
    int k;
    if (dd <= (int64_t)blast + BLAST_PAD_PX + BLOCK_HALF_PX) return 0;
    for (k = 0; k < d->nspare; k++) {
        const MSPARE* n = &d->spare[k];
        const int64_t px = n->x - d->com_x, pz = n->z - d->com_z, w = (int64_t)shot_r + n->r;
        int64_t t, lat, tc;
        if (dist(n->x, n->z, m->x, m->z) <= hit + BLOCK_HALF_PX + (uint32_t)n->r) return 0;
        t = (px * ax + pz * az) / dd;
        lat = px * az - pz * ax;
        lat = (lat < 0 ? -lat : lat) / dd;
        if (t < -w || t > (int64_t)range + w) continue;
        tc = t < 0 ? 0 : t > (int64_t)range ? (int64_t)range : t;
        if (lat <= w + BLOCK_HALF_PX * tc / den) return 0;
    }
    return 1;
}

/* The commander's type when it can fire its D-gun now by THE D-GUN's rules that do not depend on a target: a
   commander of a type with a D-gun, outside the military's window, the seat's stored energy at least the shot
   plus dgun_reserve of its storage; the shot's worth, its energy in metal, into *worth. NULL otherwise. */
static const IMPAI_TINFO* dgun_armed(MDEC* d, float* worth)
{
    const IMPAI_TINFO* ct;
    WQ_ECON e;
    float need;
    if (!d->com || d->com_type >= d->in->nti || impai_com_safe(d->st->safe_until, d->now)) return NULL;
    ct = &d->in->ti[d->com_type];
    if (!ct->dgun_range) return NULL;
    if (d->q->ops->economy(d->q, &e) != WQ_OK) return NULL;
    need = (float)ct->dgun_e + d->plan->dgun_reserve * e.energy_max;
    if (!(e.energy >= need)) return NULL;
    *worth = (float)ct->dgun_e / (float)TASIM_ROLES_R;
    return ct;
}

/* 1 when enemy m is of the class THE D-GUN takes as a target: seen now, identified, worth the shot, no commander.
   The picture holds an identified enemy's type below nti. */
static int dgun_class(const MDEC* d, const MENEMY* m, float worth)
{
    return m->now && m->type != WQ_NONE && m->value >= worth && d->in->ti[m->type].cat != IMPAI_C_COMMANDER;
}

static void dgun(MDEC* d)
{
    const IMPAI_TINFO* ct;
    float worth = 0.0f;
    uint32_t reach = 0;
    int k, n = 0, best = -1;
    if (d->acts < 1 || !(ct = dgun_armed(d, &worth))) return;
    /* the candidates first, so that the guard's walks run only when some target passes every other test */
    for (k = 0; k < d->nen; k++) {
        const MENEMY* m = &d->en[k];
        d->shoot[k] = 0;
        if (!dgun_class(d, m, worth) || dist(m->x, m->z, d->ax, d->az) > d->plan->comm_r) continue;
        if (dist(m->x, m->z, d->com_x, d->com_z) + 24u > ct->dgun_range) continue;
        d->shoot[k] = 1;
        if (d->in->ti[m->type].blast_r > reach) reach = d->in->ti[m->type].blast_r;
        n++;
    }
    if (!n) return;
    reach = (uint32_t)ct->dgun_range + (reach > ct->dgun_r ? reach : ct->dgun_r) + BLOCK_HALF_PX;
    if (spare_list(d, reach) < 0) return;
    for (k = 0; k < d->nen; k++) {
        const MENEMY* m = &d->en[k];
        uint8_t aim;
        if (!d->shoot[k]) continue;
        if (!(best < 0 || m->value > d->en[best].value ||
              (m->value == d->en[best].value && m->slot < d->en[best].slot)) ||
            !spares(d, m, ct->dgun_range, ct->dgun_r) || !target_now(d, m, &aim))
            continue;
        best = k;
    }
    if (best < 0) return;
    if (order(d, (uint16_t)d->com, WQ_CAN_DGUN, d->en[best].slot, d->en[best].x, d->en[best].z) == 1) {
        d->out->dgun = 1;
        release_commander(d);
        d->acts--;
    }
}

/* ---- the entry ----

   ONE MILITARY DECISION, in order: (1) the army's census over the seat's slot block, which marks the sweep's
   cells; (2) the picture of the enemy over the seat's column of the knowledge rows, the commander's memory, the
   base's estimate, the naval judgement; the squad table's normalisation, the squads' figures and the contacts;
   (3) the base's threats; (3) the base's defence; (6) the commander's safety -- the blast, the contact and the
   leash, every flight inside comm_r --
   then its D-gun, never at a commander nor past the reach; (3) THE HOME, THE RECALL and THE PRESSURE's stamp,
   after the commander so that its predictions come first; (4) the squads' tasks
   with their goals and predictions, raids and scouting; (5) the orders; (7) the picture kept for the factories;
   (8) the pulse's counts.

   BOUNDS. Every slot taken from a table -- a job row, a squad's target, a knowledge row -- is below the
   table's count before it indexes it, and is re-read through the WORLDQ, which answers from the engine's
   unit array under the adapter's bounds (tagpu_worldq.c, ORDERS OUT): a recycled slot costs one wrong order
   or one wrong membership, the resolver answering for the unit as it is now. A squad index is below
   IMPAI_SQUADS, a type below nti before any table is read by it, and the predictor refuses a type past its
   content. NO CHEATING: a target is ordered only while the seat sees it now (IMPAI_NOW | IMPAI_PASS on its own
   row), the picture and the commander's memory read the seat's column alone, and the sweep the seat's own army.
   COST: units at most nslots, listed at most IMPAI_ARMY_MAX; enemies IMPAI_ENEMY_MAX; contacts IMPAI_CONTACTS;
   squads IMPAI_SQUADS; predictions predict_max (<= IMPAI_PREDICT_CAP); orders mil_roots; the maps
   IMPAI_GRID_MAX^2 cells; substitute points SUB_CACHE spirals, home points HOME_SPIRALS; each squad's reach test
   NEAR_KEYS spirals; the hunt's goals, for at most IMPAI_ATTACKS_MAX ATTACK squads, a forming wave and the scout,
   IMPAI_SWEEP cells each.

   THE TICK RULE (impai_mil_due) keeps this decision and the economy's on different ticks of the same seat. */
int impai_mil_decide(const IMPAI_MIL_IN* in, IMPAI_MIL_OUT* out)
{
    MDEC* d;
    const WORLDQ* q = in->q;
    WQ_MAP m;
    int k;
    if (!q || !in->st || !in->job || !in->ti || !in->plan || !in->persona || !in->brain || !in->scratch ||
        in->plan->mil_roots > IMPAI_MIL_ROOTS_MAX ||
        in->scratch_bytes < impai_mil_scratch_bytes() || (int)in->nti != q->ops->ndefs(q) ||
        (int)in->njob < q->ops->nslots(q))
        return -1;
    memset(out, 0, sizeof *out);
    d = carve(in);
    d->in = in;
    d->out = out;
    d->q = q;
    d->st = in->st;
    d->plan = in->plan;
    d->now = (uint32_t)q->ops->gametime(q);
    d->acts = in->acts < 0 ? ACTS_NONE : in->acts;
    d->act_park = q->ops->action(q, WQ_ACT_PARK);
    q->ops->map(q, &m);
    d->mw = m.w > 0 ? m.w * 16 : 1;
    d->mh = m.h > 0 ? m.h * 16 : 1;
    d->gw = (m.w * 16 + IMPAI_CELL_PX - 1) / IMPAI_CELL_PX;
    d->gh = (m.h * 16 + IMPAI_CELL_PX - 1) / IMPAI_CELL_PX;
    if (d->gw < 1) d->gw = 1;
    if (d->gh < 1) d->gh = 1;
    if (d->gw > IMPAI_GRID_MAX) d->gw = IMPAI_GRID_MAX;
    if (d->gh > IMPAI_GRID_MAX) d->gh = IMPAI_GRID_MAX;
    /* a decision with no anchor judges nothing, so THE ISLAND is not left standing from an earlier one: the economy
       reads it at every decision (impai_econ.c, THE ISLAND'S PLANTS, THE ISLAND'S LAND BUDGET) */
    if (in->brain->ax == IMPAI_NO_ANCHOR) {
        d->st->island = 0;
        return 0;
    }
    d->ax = in->brain->ax * 16 + 8;
    d->az = in->brain->az * 16 + 8;
    if ((d->nstarts = q->ops->starts(q, d->starts, STARTS)) < 0) d->nstarts = 0;
    for (k = 1; k < d->nstarts; k++)
        if (dist(d->starts[k].x, d->starts[k].z, d->ax, d->az) <
            dist(d->starts[d->own_start].x, d->starts[d->own_start].z, d->ax, d->az))
            d->own_start = k;
    d->st->air_seen = 0.0f;
    census(d);
    picture(d);
    spots_seen(d);
    naval(d);
    d->was_dry = d->st->dry;
    d->was_lead = d->st->lead;
    lead(d);
    dry_hunt(d);
    island(d);
    /* the rally point: the anchor moved rally_px towards the estimate */
    d->rx = d->ax;
    d->rz = d->az;
    if (d->st->ebx != IMPAI_NO_ANCHOR) {
        const int32_t ex = d->st->ebx * 32 + 16, ez = d->st->ebz * 32 + 16;
        const uint32_t de = dist(d->ax, d->az, ex, ez);
        if (de > d->plan->rally_px) {
            d->rx = d->ax + (int32_t)((int64_t)(ex - d->ax) * d->plan->rally_px / de);
            d->rz = d->az + (int32_t)((int64_t)(ez - d->az) * d->plan->rally_px / de);
        }
    }
    out->army = (uint16_t)d->narmy;
    out->enemies = (uint16_t)d->nen;
    normalise(d);
    squads(d);
    d->graves_on = graves_hold(d);
    finish_end(d);
    contacts(d);
    base_threats(d);
    defence(d);
    commander(d);
    if (!d->out->safe) dgun(d);
    home_side(d);
    recall(d);
    pressure(d);
    tasks(d);
    raid(d);
    scouting(d);
    orders(d);
    out->roots = (uint16_t)d->roots;
    out->acts = (uint16_t)(in->acts < 0 ? 0 : in->acts - d->acts);
    out->ops = (uint8_t)ops(d);
    out->left_out = (uint16_t)(out->left_squad + out->left_army + out->left_enemy + out->left_contact);
    for (k = 0; k < IMPAI_SQUADS; k++)
        if (d->st->sq[k].task < IMPAI_SQ_TASKS) out->tasks[d->st->sq[k].task]++;
    return 0;
}
