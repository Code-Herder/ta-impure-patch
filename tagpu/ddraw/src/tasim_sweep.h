#ifndef TASIM_SWEEP_H
#define TASIM_SWEEP_H
/* tasim_sweep.c -- the reclaim sweep's rules over WORLDQ, one copy for the game (tagpu_sweep.c, through the
   engine's instance), the in-game wiki (tagpu_wikisim.c, through the core's) and ImpAI's reclaim
   (impai_build.c, THE RECLAIM): which features a ring holds, the reclaimers' split inputs and the model's
   ticks, and the commit's removals and appends. The ring's test and the split are tagpu_sweepgeo.h's.
   research/notes/modules/reclaim-sweep.md.

   Engine-free: everything it knows of a world comes through the WORLDQ it is given, and every list it reads
   is copied into the caller's SWEEP_SCRATCH. */
#include "worldq.h"
#include "tagpu_sweepgeo.h"

/* A list stops growing at SWEEP_LIST_CAP orders, below the 4096 a recorded list holds (REC_ORDERS_MAX,
   tagpu_recfmt.h), so no commit makes a list the recorder would cut. */
#define SWEEP_LIST_CAP     1024u
#define SWEEP_BUILDERS_MAX 1500u     /* the units a seat holds, at most: the raised limit */
#define SWEEP_FOOT_MAX     16        /* the reach of a feature's footprint below its anchor's cell */

/* METAL, ENERGY and ALL take features and never a unit; STRUCT takes the seat's own structures and never a
   feature. */
enum { SWEEP_KIND_METAL, SWEEP_KIND_ENERGY, SWEEP_KIND_ALL, SWEEP_KIND_STRUCT, SWEEP_KIND_COUNT };

/* A target the ring takes. A feature: its anchor cell (az * W + ax) and footprint, its centre (world px), its
   order position (16.16, at the ground's height), its definition's amounts. A structure (`unit` its slot, 0 for
   a feature): cell -1 - slot, which no anchor cell is, so one order serves both; its footprint's first cell and
   size, its position as its centre and its order position, its type as `def`, and as `metal` what its reclaim
   credits, its metal cost times the part of it built (WQ_UNIT.built), energy 0. Both with their squared
   distance to the ring's centre. */
typedef struct SWEEP_TARGET {
    int32_t  cell, ax, az, fx, fz, cx, cz;
    int32_t  pos[3];
    uint16_t def;
    uint16_t unit;
    float    metal, energy;
    uint64_t d2;
} SWEEP_TARGET;

/* What a sweep reads besides the world: the ring (its centre and radius in world px), the kind, the seat's
   selected live units, slots ascending -- the rule takes the reclaimers out of them -- Shift, and which map
   a target must lie on. seat_sight 0: mapped_point at its order position, the bit the click's resolver tests
   (the viewed player's); 1: what the feature draw shows the seat (tasim_feature_drawn), a cell on unexplored
   ground never taken, for a rule that orders RECLAIM by name, never asks the resolver and may know only what
   the game would show its player (ImpAI: research/notes/impai/engine-seam.md, *The order roots*). */
typedef struct SWEEP_IN {
    int32_t         c[3];
    int32_t         r;
    unsigned        kind;
    const uint16_t* selected;
    int             nselected;
    int             shift;
    int             seat_sight;
} SWEEP_IN;

/* The caller's scratch, for one call at a time: a UI's static, or the wiki's per sim. */
typedef struct SWEEP_SCRATCH {
    SWEEP_TARGET t[SWEEP_MAX_TARGETS];
    SweepTarget  st[SWEEP_MAX_TARGETS];
    uint16_t     who[SWEEP_MAX_TARGETS], seq[SWEEP_MAX_TARGETS], cell_order[SWEEP_MAX_TARGETS];
    uint8_t      drop[SWEEP_MAX_TARGETS];
    WQ_ORDER     list[WQ_LIST_MAX];
    uint16_t     cut[WQ_LIST_MAX];          /* the places of the orders a ring without Shift takes off */
    uint16_t     slot[SWEEP_BUILDERS_MAX];   /* the reclaimers, slots ascending */
    SweepBuilder b[SWEEP_BUILDERS_MAX];
    unsigned     nb;
    uint8_t      act[3];                     /* the reclaim family: RECLAIM, VTOL_RECLAIM, RESURRECT */
    uint8_t      uact[2];                    /* a unit's: RECLAIMUNIT, VTOL_RECLAIMUNIT; 0 where the world has
                                                none */
} SWEEP_SCRATCH;

/* A commit's counts, its log line's. */
typedef struct SWEEP_RES {
    unsigned found, taken, builders, issued, unassigned, mismatch, capped, cancelled, stale, more;
} SWEEP_RES;

/* The target a feature is: its anchor cell and footprint, its centre, its order position (the centre at the
   ground's height, 0x485070), its definition and amounts; d2 0. */
void tasim_sweep_target_of(const WORLDQ* q, const WQ_MAP* m, const WQ_FEAT* f, SWEEP_TARGET* t);
/* a feature's amounts are of `kind` (SWEEP_KIND_*): the kind's amount above 0, any for ALL, none for STRUCT */
int tasim_sweep_kind_ok(float metal, float energy, unsigned kind);
/* A reclaimer's split inputs before its list: its position (world px), speed (its def's maxvelocity, world px a
   tick) and reach (its builddistance, px), load 0 and room 0. 1, or 0 with `out` zeroed for no unit of the
   seat's at `slot`. */
int tasim_sweep_builder(const WORLDQ* q, int slot, SweepBuilder* out);
/* THE MODEL'S TICKS for a reclaimer of `speed` and `reach` at (px, pz) to reclaim a feature of `energy` and
   `metal` centred at (cx, cz): the travel, max(0, d - reach) / speed with none for a reclaimer without speed,
   plus the countdown sweep_reclaim_ticks. The model the split balances by, and ImpAI's choice scores by. */
double tasim_sweep_ticks(double speed, double reach, int32_t px, int32_t pz, int32_t cx, int32_t cz,
                         float energy, float metal);
/* The selected reclaimers out of `in->selected` into `scr`: the count. */
unsigned tasim_sweep_reclaimers(const WORLDQ* q, const SWEEP_IN* in, SWEEP_SCRATCH* scr);
/* The reclaim family's three order bytes into `scr`, and a unit's two where the world has them: 0 when the order
   table lacks one of the three. */
int tasim_sweep_actions(const WORLDQ* q, SWEEP_SCRATCH* scr);
/* The order the resolver gives the reclaimer at `slot` for a ring at `pos` (no target unit), when it is of
   the reclaim family; 0 otherwise. After tasim_sweep_actions. */
int tasim_sweep_order_at(const WORLDQ* q, const SWEEP_SCRATCH* scr, int slot, const int32_t pos[3]);
/* The order the resolver gives the reclaimer at `slot` for the target unit at `target` and `pos`, when it is a
   unit's reclaim; 0 otherwise. After tasim_sweep_actions. */
int tasim_sweep_order_unit(const WORLDQ* q, const SWEEP_SCRATCH* scr, int slot, int target, const int32_t pos[3]);
/* The seat's structure at `slot` as the ring's rules take it, `selected` (nselected, slots ascending) the
   selection the reclaimers come from: 1 with it in `out` (its d2 0). */
int tasim_sweep_unit_takes(const WORLDQ* q, int slot, const uint16_t* selected, int nselected, SWEEP_TARGET* out);
/* The feature anchored at or covering cell (x, z) when the ring's rules take it for `kind`: 1 with it in
   `out` (its d2 0). */
int tasim_sweep_feature_takes(const WORLDQ* q, int x, int z, unsigned kind, SWEEP_TARGET* out);
/* 1 when DrawGameScreen would draw feature f for seat q->seat on its explored ground: tasim_sweep.c, WHAT THE
   FEATURE DRAW SHOWS THE SEAT */
int tasim_feature_drawn(const WORLDQ* q, const WQ_FEAT* f);
/* WHICH TARGETS A RING HOLDS, its kind's features or structures, nearest the centre first, at most `cap`, into
   `out`; `*more` the ones past it. */
unsigned tasim_sweep_targets(const WORLDQ* q, const SWEEP_IN* in, SWEEP_TARGET* out, unsigned cap, unsigned* more);
/* THE COMMIT, all but the click's tail: 0 and nothing done when there is no reclaimer or the order table
   lacks a reclaim order, else 1 with the counts in `res`. The tail is the caller's, when anything was issued
   or cancelled. */
int tasim_sweep_commit(const WORLDQ* q, const SWEEP_IN* in, SWEEP_RES* res, SWEEP_SCRATCH* scr);

#endif
