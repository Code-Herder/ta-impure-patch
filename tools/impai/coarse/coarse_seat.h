#ifndef COARSE_SEAT_H
#define COARSE_SEAT_H
/* coarse_seat -- the fixed interface between the coarse world's driver (coarse_run.c) and one brain build.

   ONE SHARED OBJECT A BRAIN. Each brain build is a shared object holding the brain's sources, the seat runner
   (coarse_seat.c) compiled against that brain's own impai*.h, and the shared core the runner needs, every symbol
   hidden but coarse_seat_api. The driver loads each with dlopen(RTLD_LOCAL), so two brains in one process share no
   symbol and no state: what one build's seat holds lives in memory that build allocated and only its code reads.
   The two meet the world only through a WORLDQ, whose ops table is the driver's, so the driver refuses a build
   whose worldq.h is not the driver's own (coarse.py, before the load) and checks the sizes below at the load.

   The interface carries plain C types and the shared core's own (TASIM_INSTALL, TS_MAP, TS_CLASSMAPS), which no
   brain defines. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include "tasim_class.h"
#include "tasim_load.h"
#include "tasim_map.h"
#include "worldq.h"

#define COARSE_SEAT_ABI 1

typedef struct CS_HOST {
    const TASIM_INSTALL* L;
    const TS_MAP*        map;
    const TS_CLASSMAPS*  cm;
} CS_HOST;

typedef struct CS_STATS {
    int    decisions, mil_decisions, refused, mil_refused;
    int    attacks, raids, scouts, retreats, dguns;  /* the military's tasks begun (IMPAI_MIL_OUT)            */
    double brain_s, know_s;
} CS_STATS;

/* a type's figures from the build's content: its category (IMPAI_C_*), armed (a mobile type, no builder or
   commander, with a weapon the fight content keeps) */
typedef struct CS_TYPE { int cat, armed; } CS_TYPE;

typedef struct CS_API {
    int    abi;
    size_t worldq_ops, wq_cmd, wq_unit, wq_obs;  /* sizeof the WORLDQ_OPS, WQ_CMD, WQ_UNIT, WQ_OBS it was built with */
    /* the build's content for this install and map, `q` any seat's view of the world; NULL when it fails */
    void* (*content_new)(const CS_HOST* host, const WORLDQ* q);
    int   (*content_ok)(void* content, int* fight, int* values);
    void  (*type_of)(void* content, int type, CS_TYPE* out);
    /* a seat of the build: `log` takes its why, plantwalk and plant lines (NULL none) */
    void* (*seat_new)(void* content, int seat, FILE* log);
    /* the seat's turn of GameTime `now`, as the engine's seam takes it: the observation, the reaction's apply,
       then the economy's decision or, on its phase, the military's */
    void  (*seat_turn)(void* seat, const WORLDQ* q, unsigned now);
    void  (*seat_stats)(void* seat, CS_STATS* out);
} CS_API;

typedef const CS_API* (*CS_ENTRY)(void);
#define CS_ENTRY_NAME "coarse_seat_api"

#endif
