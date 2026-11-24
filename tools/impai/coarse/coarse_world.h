#ifndef COARSE_WORLD_H
#define COARSE_WORLD_H
/* coarse_world -- a lean game world for ImpAI outside the engine: worldq.h implemented directly over the install
   loader's definitions (tools/tasim/tasim_load.h) and a real map loaded by the shared core's LoadMap
   (tasim_map.c) and class fill (tasim_class.c). What is exact, what is
   coarse and what is off:

   EXACT where the brain is sensitive and the arithmetic is cheap: the economy pass's ledgers and settle (the
   engine's 0x401360 as tasim_econ.c models it), build progress from build power, the build menus (the loader's),
   the map's metal, heights, water and features, the site test's bounds, occupancy and height tail.
   COARSE: movement (a turn-and-accelerate walk along a block path planned over the unit's class map, its legs on
   the eight directions, aircraft straight; no collision, no slope speed), the build stance (measured waits, no
   script), sight and radar (each seat's 32-px blocks within its finished units' sightdistance and radardistance,
   counted incrementally).
   COARSE: a feature's reclaim (the countdown, the payout into the pass, the feature destroyed; no successor).
   COARSE: combat (coarse_world.c, THE FIGHT): a shot lands at once, its hit drawn from the world's seeded
   generator; damage by the weapon's [DAMAGE] row for the target's type, area damage by the shared falloff
   (tasim_dmg.c), no friendly fire, no wreck, no veterancy, no armour.
   OFF: transports, wrecks, a unit's reclaim, scripts, cloak, jamming, sonar, stockpiles.

   Slots follow the engine's design point: seat k's units take slots 1 + k CW_EACH .. (k + 1) CW_EACH, so a
   slot here names the same seat block as in an engine recording. */
#include <stdint.h>
#include <stdio.h>
#include "tasim_class.h"
#include "tasim_load.h"
#include "tasim_map.h"
#include "worldq.h"

#define CW_SEATS  10
#define CW_EACH   1500
#define CW_SLOTS  (CW_SEATS * CW_EACH + 1)
#define CW_ORDERS 32            /* a unit's order list: past it, an append is refused                        */
#define CW_STARTS 16
/* A FACTORY'S WAITS, measured constants in place of its script (MEASURED 2026-11-19 on the champion's recordings
   of Core Prime cc-1, Red Triangle ac-1 and Plains & Passes ac-1, the frame's +0x104 build fraction left and the
   product's create): its completion to its first product's create 93, 88 and 86 ticks for the vehicle plants, 113
   for Core Prime's kbot lab; a product's completion to the next product's create at least 28, 34, 37 and 37 ticks
   (the longer gaps wait on the brain's orders). [INFERRED] the yard's opening and the product leaving the pad. */
#define CW_FACTORY_OPEN 88
#define CW_FACTORY_NEXT 28
#define CW_WP     48            /* a unit's path: the waypoints kept of a plan, re-planned past the last       */
#define CW_SECT   128           /* the target search's sector, px                                            */

/* the world's action bytes: 0 is no action, as in the engine's table */
enum { CA_NONE, CA_MOVE, CA_ATTACK, CA_MOBILEBUILD, CA_VTOL_MOBILEBUILD, CA_BUILDINGBUILD, CA_RECLAIM,
       CA_VTOL_RECLAIM, CA_RESURRECT, CA_GUARD, CA_PATROL, CA_STOP, CA_PARK, CA_ACTIVATE, CA_DEACTIVATE,
       CA_REPAIR, CA_ATTACKSPECIAL, CA_COUNT };

typedef struct CORDER {
    uint8_t  action, started;
    uint16_t type;              /* worldq type, 0 none                                                       */
    uint16_t target;            /* slot, WQ_NONE none                                                        */
    uint16_t frame;             /* the frame this build order made or helps, 0 none                         */
    int32_t  pos[3];            /* 16.16                                                                     */
    int32_t  count;             /* a factory's count node                                                    */
    uint32_t serial;
    int32_t  wait;              /* a build's stance: ticks before its first step, -1 not yet placed         */
    int32_t  goal[3];           /* a help's walk: the target's position when the help began, 16.16           */
    uint8_t  walking;           /* a help: its walk to `goal` is under way                                   */
} CORDER;

typedef struct CUNIT {
    uint8_t  live, owner, active, moved;
    uint16_t type;
    uint16_t heading;           /* the engine's angle, 65536 a turn, 0 facing +z                             */
    double   speed;             /* px a tick                                                                 */
    uint32_t built_end;         /* the GameTime its last build step ended, 0 none                            */
    uint32_t ready;             /* a factory: the GameTime before which it begins no product (CW_FACTORY_*)  */
    uint32_t birth;
    int32_t  pos[3];            /* 16.16 world px                                                            */
    int32_t  ox, oz;            /* a structure's first cell                                                  */
    double   built;             /* 1 finished                                                                */
    double   eP, eR, eG, eD, mP, mR, mG, mD;     /* the ledger of the pass in progress                       */
    float    made_m, req_m, req_e;               /* the last pass's                                          */
    int32_t  ext_speed;         /* an extractor's SetSpeed                                                   */
    uint16_t making;            /* a factory's frame in progress, 0 none                                     */
    uint16_t nord;
    CORDER   ord[CW_ORDERS];
    double   hp;                /* health; a frame's grows with its build fraction                           */
    double   para;              /* paralysis taken, decaying; stunned while above hp                         */
    uint32_t reload[3];         /* a weapon slot's GameTime of its next shot (or next look for a target)     */
    uint16_t aimed[3];          /* the unit a weapon slot last shot at, 0 none                               */
    uint16_t killer;            /* the seat that dealt the killing hit, + 1; 0 none                          */
    uint16_t seen;              /* THE SIGHT LIST: bit k when seat k saw it at the last rebuild (CW_SCAN)    */
    uint16_t retal[3];          /* RETALIATION: the unit that last hurt it, a weapon slot's next target      */
    int16_t  wp[CW_WP][2];      /* the path's waypoints, 32-px blocks                                        */
    uint8_t  nwp, iwp, wp_more;  /* wp_more: the plan was cut at CW_WP, so its end is planned again    */
    uint8_t  plan_short;        /* the plan ends at the reached block nearest its goal: the goal's is not reached */
    uint32_t plan_serial;       /* the order the path was planned for (CORDER.serial)                        */
    int32_t  plan_goal[2];      /* the point the path was planned to, px                                     */
    uint32_t plan_t;
    int16_t  lit_b[2], rad_b[2];/* the block whose disk this unit adds to its seat's sight and radar counts  */
    uint8_t  lit_r, rad_r;      /* their radii in blocks; 0 adds nothing                                     */
} CUNIT;

typedef struct CSEAT {
    double   m, e, mmax, emax, bm, be;           /* stored, storage, the base storage                       */
    double   mi, ei, mo, eo;                     /* the last pass's produced and requested                  */
    double   mtotal, etotal;                     /* produced since the start: TotalMetalProduced's figure   */
    double   mwaste, ewaste;                     /* produced since the start past the storage: the waste    */
    uint32_t built;                              /* units completed                                         */
    uint32_t alive, lost, killed;                /* live units; units it lost; enemy units it killed        */
    double   lost_m, killed_m;                   /* their metal costs                                       */
    uint32_t shots, hits;
    /* A HANDICAP, the judge's and not the engine's: every unit's metal and energy production in the pass is
       multiplied by it (cw_pass), so the seat's income, stores and the figures the brain reads all follow; 1 none */
    double   income;
    uint32_t commander_fell;                     /* the GameTime its commander's death took every unit, 0 none */
} CSEAT;

/* what the world records of its own construction, for the driver's timeline: `slot` the unit begun or
   finished, `by` the slot of the builder or factory that began it (0 for a completion) */
typedef void (*CW_EVENT)(void* ctx, int kind, uint32_t t, int seat, int slot, int type, int by);
enum { CW_EV_START, CW_EV_DONE, CW_EV_DEAD };      /* a death's `by` is the killing seat + 1, 0 none */

typedef struct CWORLD {
    const TASIM_INSTALL* L;
    TS_MAP*              map;           /* a reclaim destroys its feature (ts_map_destroy)                   */
    TS_CLASSMAPS*        cm;
    int                  w, h, threshold;
    float                wind_mean, tide;
    uint8_t*             yard;          /* every type's yard cells, CW_FOOT2 bytes a type                     */
    uint8_t*             yard_n;        /* 1 when the type has a yard                                         */
    uint16_t*            occ;           /* THE OCCUPANCY GRID: the slot of the structure or frame on each cell,
                                           0 none, w * h; written where a structure is made and nowhere else, as
                                           this world destroys none                                           */
    uint32_t             gametime, next_pass, serial, births;
    CUNIT*               u;             /* CW_SLOTS                                                           */
    CSEAT                seat[CW_SEATS];
    WQ_START             start[CW_STARTS];
    int                  nstart;
    CW_EVENT             ev;
    void*                ev_ctx;
    uint32_t             refused_site, refused_order, unbuildable, reach_abandon;
    FILE*                trace;         /* a line a reach abandon, NULL none                              */
    int                  top[CW_SEATS];  /* the highest slot the seat's block has used: every walk stops there  */
    /* THE SEED: every random draw the world makes (a shot's scatter, the wind of each pass) is from this one
       generator, so a seed is a game and the same seed the same game */
    uint64_t             rng;
    int                  wind_lo, wind_hi;  /* the map's wind range; wind_hi 0: every pass pays the mean     */
    float                wind_now;
    uint32_t             wind_next;         /* the GameTime past which the wind is drawn again (cw_pass)       */
    int                  commander_death;  /* a seat whose commander dies loses every unit (the setup's rule) */
    int                  free_shots;       /* a shot's energy is not charged: a fight's seats hold no economy     */
    uint16_t*            sight[CW_SEATS];  /* the units that see each 32-px block, by seat                     */
    uint16_t*            radar[CW_SEATS];
    int                  bw, bh;           /* blocks                                                           */
    int                  sw, sh;           /* sectors                                                          */
    uint16_t*            sect_head;        /* the target search's buckets: the first slot in each sector       */
    uint16_t*            sect_next;        /* by slot                                                          */
    uint8_t*             blk_ok[TS_CLASSES]; /* a class's blocks: 0 blocked, 1 bad, 2 good                     */
    int32_t*             pf_g;             /* the planner's work, a block each                                 */
    int32_t*             pf_from;
    uint32_t*            pf_seen;
    int32_t*             pf_heap;
    uint32_t             pf_stamp;
    uint32_t             first_contact;    /* the GameTime of the first hit on an enemy, 0 none                */
    int                  hitter;           /* the slot whose round is landing (shoot), for RETALIATION; 0 none   */
    uint32_t             plans, plan_nodes;
    int32_t*             wdmg_first;       /* by weapon index: its [DAMAGE] rows as types                      */
    int32_t*             wdmg_n;
    uint16_t*            wdmg_type;
    int32_t*             wdmg_val;
    int      trace_kills;       /* COARSE_DEATHS: each direct hit that kills is printed, its shooter named   */
} CWORLD;

#define CW_FOOT2 (WQ_FOOT_MAX * WQ_FOOT_MAX)

/* the site test's answers by the test that decided them: no yard, the bounds, a structure, a feature, a G cell
   with no vent, the slope, the water maximum, maxwaterdepth, minwaterdepth, accepted */
#define CW_SITE_WHYS 10
extern unsigned cw_site_why[CW_SITE_WHYS];
/* when set, every site_ok call is written to it, a line a call */
extern FILE* cw_site_trace;

int  cw_init(CWORLD* w, const TASIM_INSTALL* L, TS_MAP* m, TS_CLASSMAPS* cm, int threshold,
             float wind_mean, float tide);
/* the generator's seed and the map's wind range for a draw each pass (lo, hi: the OTA's keys; hi 0 keeps the
   mean) */
void cw_seed(CWORLD* w, uint64_t seed, int wind_lo, int wind_hi);
/* a unit's order as a player gives it, outside any seat's view: the fight driver's */
int  cw_order_attack(CWORLD* w, int slot, int target);
/* the seat's commander-or-not count of live units: the end test */
int  cw_alive(const CWORLD* w, int seat);
/* a unit's value for the fight metrics: hp over maxdamage times the build fraction, times `value` */
double cw_unit_frac(const CWORLD* w, int slot);
void cw_free(CWORLD* w);
/* a finished unit of `type` for `seat` at world px (x, z); its slot, 0 when the seat's block is full */
int  cw_spawn(CWORLD* w, int seat, int type, int32_t x, int32_t z, int finished);
/* one tick: GameTime + 1, every unit's work and movement; the economy pass is cw_pass, run by the caller after
   the players' turns when cw_pass_due says so (the engine's players phase order) */
void cw_tick(CWORLD* w);
int  cw_pass_due(const CWORLD* w);
void cw_pass(CWORLD* w);
void cw_open(CWORLD* w, WORLDQ* q, int seat);
int  cw_type_of(const CWORLD* w, const char* unitname);

#endif
