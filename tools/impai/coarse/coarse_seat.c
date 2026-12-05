/* coarse_seat -- one ImpAI seat on the coarse world, the seat runner of one brain build (coarse_seat.h): what the
   engine's seam builds at the level init (tagpu_impai.c: types, roles, the type table, the threat table, the fight
   content, the plant values, the reach labels), once a build, and the seat's turn as the seam takes it. Compiled
   into the build's shared object against the brain's own headers; every symbol hidden but coarse_seat_api.

   The role filler is tasim_run.c's own, included here with its main renamed, so the TASIM_ROLE_IN the content is
   built from is the one `tasim_run roles` prints. */
#define main tasim_run_main
#include "tasim_run.c"
#undef main

#include <math.h>
#include <strings.h>
#include <time.h>
#include "coarse_seat.h"
#include "impai.h"
#include "impai_fight.h"
#include "impai_mil.h"
#include "impai_react.h"
#include "impai_table.h"
#include "tasim_snap.h"

/* the plan a seat plays: its style's row on a brain that has styles (impai.h, THE PLAN), the one row on a brain from
   before them, so a versus can still name such a brain */
#ifdef IMPAI_STYLE_DEFAULT
#define SEAT_PLAN(S) impai_plan_of(&(S)->mil)
#else
#define SEAT_PLAN(S) (&IMPAI_PLAN_ROW)
#endif

static int type_named(const TASIM_INSTALL* L, const char* unitname)
{
    int i;
    for (i = 0; i < L->nu; i++)
        if (!strcasecmp(L->u[i].unitname, unitname)) return i + 1;
    return 0;
}

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + ts.tv_nsec * 1e-9;
}

typedef struct {
    int             n;              /* ndefs: the install's types and None                                     */
    TASIM_ROLE_IN*  in;
    TASIM_ROLE_OUT* out;
    uint16_t*       opt;            /* the build options as types                                              */
    IMPAI_TINFO*    ti;
    IMPAI_THREAT*   threat;
    IMPAI_TVALUE*   tv;
    int             tv_ok;
    float           e_per_m;
    IMPAI_FTYPE*    ft;
    IMPAI_FWEAPON*  fw;
    IMPAI_FDMG*     fd;
    unsigned        nfw, nfd;
    int             fight_ok;
} CONTENT;

static int dmg_cmp(const void* a, const void* b)
{
    return (int)((const IMPAI_FDMG*)a)->type - (int)((const IMPAI_FDMG*)b)->type;
}

/* THE FIGHT CONTENT from the install, as tagpu_worldq.c's engine filler takes it from the engine's records: a
   weapon's row is its slot ID. COARSE: no type is flagged SUBMERGED (the model's top is not loaded). */
static int fight_build(const TASIM_INSTALL* L, CONTENT* c)
{
    unsigned at = 0, top = 0;
    int t, k;
    uint8_t* seen = (uint8_t*)calloc(IMPAI_FWEAPONS, 1);
    if (!seen) return -1;
    for (t = 1; t < c->n; t++) {
        const TASIM_UNITDEF* d = &L->u[t - 1];
        IMPAI_FTYPE* o = &c->ft[t];
        memset(o, 0, sizeof *o);
        o->hp = d->maxdamage;
        o->value = (float)c->out[t].value;
        o->speed = d->maxvelocity;
        o->layer = (uint8_t)c->out[t].layer;
        o->role = (uint8_t)c->out[t].role;
        o->klass = (uint8_t)impai_class_of(&c->in[t], &c->out[t]);
        o->fx = (uint8_t)(d->footx < 0 ? 0 : d->footx > 255 ? 255 : d->footx);
        o->fz = (uint8_t)(d->footz < 0 ? 0 : d->footz > 255 ? 255 : d->footz);
        if (c->out[t].flags & TASIM_RF_MOBILE) o->flags |= IMPAI_FT_MOBILE;
        if (c->out[t].flags & TASIM_RF_COMMANDER) o->flags |= IMPAI_FT_COMMANDER;
        if (c->in[t].flags241 & TASIM_F241_CANFLY) o->flags |= IMPAI_FT_FLIES;
        for (k = 0; k < IMPAI_FW_SLOTS && k < TS_UNIT_WEAPONS; k++) {
            const int32_t id = d->weaponid[k];
            const TASIM_WEAPONDEF* wr;
            if (id == TS_NONE || id <= 0 || id >= TS_WEAPON_IDS || (unsigned)id >= IMPAI_FWEAPONS || !(wr = L->ids[id]))
                continue;
            if (wr->flags & (TASIM_WF_STOCKPILE | TASIM_WF_INTERCEPTOR)) continue;
            o->w[k] = (uint16_t)id;
            if (c->in[t].w[k].reload_ticks > (float)wr->reloadtime)
                o->rl[k] = (uint16_t)(c->in[t].w[k].reload_ticks < 65535.0f ? c->in[t].w[k].reload_ticks : 65535.0f);
            if (tasim_roles_slot_antiair(&c->in[t], k)) o->air |= (uint16_t)(1u << k);
            if ((unsigned)id + 1 > top) top = (unsigned)id + 1;
            if (seen[id]) continue;
            seen[id] = 1;
            {
                IMPAI_FWEAPON* f = &c->fw[id];
                const int wi = (int)(wr - L->w);
                int r, got = 0;
                memset(f, 0, sizeof *f);
                f->range = wr->range;
                f->velocity = wr->weaponvelocity;
                f->reload = wr->reloadtime;
                f->burst = wr->burst;
                f->dmg = wr->damage;
                f->aoe = wr->areaofeffect;
                f->edge = wr->edgeeffectiveness;
                f->accuracy = wr->accuracy;
                f->spray = wr->sprayangle;
                f->flags = (wr->flags & ~TASIM_WF_NOTTOAIR) | ((wr->wkeys & 0x01u) ? TASIM_WF_NOTTOAIR : 0u);
                f->kind = (uint8_t)impai_fight_kind(f->flags);
                for (r = 0; r < L->dmg_count[wi]; r++) {
                    const TASIM_LOAD_DMG* row = &L->dmg[L->dmg_first[wi] + r];
                    const int ty = type_named(L, row->name);
                    if (!ty || at + (unsigned)got >= IMPAI_FDMG_POOL) continue;
                    c->fd[at + (unsigned)got].type = (uint16_t)ty;
                    c->fd[at + (unsigned)got].dmg = row->damage;
                    got++;
                }
                qsort(c->fd + at, (size_t)got, sizeof *c->fd, dmg_cmp);
                f->d0 = at;
                f->nd = (uint16_t)got;
                at += (unsigned)got;
            }
        }
    }
    c->nfw = top;
    c->nfd = at;
    free(seen);
    return 0;
}

static int content_build(const TASIM_INSTALL* L, const WORLDQ* q, CONTENT* c)
{
    TASIM_ROLE_Q rq;
    uint16_t* air;
    void* work;
    int i, nair = 0, rc;
    c->n = L->nu + 1;
    c->in = (TASIM_ROLE_IN*)calloc((size_t)c->n, sizeof *c->in);
    c->out = (TASIM_ROLE_OUT*)calloc((size_t)c->n, sizeof *c->out);
    c->opt = (uint16_t*)calloc((size_t)(L->nopt + 1), sizeof *c->opt);
    c->ti = (IMPAI_TINFO*)calloc((size_t)c->n, sizeof *c->ti);
    c->threat = (IMPAI_THREAT*)calloc((size_t)c->n, sizeof *c->threat);
    c->tv = (IMPAI_TVALUE*)calloc((size_t)c->n, sizeof *c->tv);
    c->ft = (IMPAI_FTYPE*)calloc((size_t)c->n, sizeof *c->ft);
    c->fw = (IMPAI_FWEAPON*)calloc(IMPAI_FWEAPONS, sizeof *c->fw);
    c->fd = (IMPAI_FDMG*)calloc(IMPAI_FDMG_POOL, sizeof *c->fd);
    air = (uint16_t*)malloc((size_t)c->n * sizeof *air);
    work = malloc(tasim_roles_work(c->n));
    if (!c->in || !c->out || !c->opt || !c->ti || !c->threat || !c->tv || !c->ft || !c->fw || !c->fd || !air || !work)
        return -1;
    for (i = 0; i < L->nopt; i++) c->opt[i] = (uint16_t)(L->opt[i] + 1);
    for (i = 0; i < L->nu; i++)
        if (tasim_load_has_word(L->u[i].category, "VTOL")) air[nair++] = (uint16_t)i;
    strcpy(c->in[0].name, "None");
    for (i = 0; i < L->nu; i++) {
        fill_unit(L, i, air, nair, &c->in[i + 1]);
        c->in[i + 1].build = c->opt + L->opt_first[i];
    }
    rc = tasim_roles_classify(c->in, c->n, c->out, &rq, work);
    free(work);
    free(air);
    if (rc != 0 && rc != -1) return -1;
    impai_threat_from_roles(c->in, c->out, c->n, c->threat);
    if (impai_tinfo_build(q, c->out, c->n, c->ti, c->n) != c->n) return -1;
    for (i = 1; i < c->n; i++) {
        c->ti[i].klass = (uint8_t)impai_class_of(&c->in[i], &c->out[i]);
        impai_tinfo_attack(&c->in[i], &c->ti[i]);
        impai_tinfo_fight(&c->in[i], &c->out[i], &c->ti[i]);
        c->ti[i].blast_r = (uint16_t)(c->in[i].explode_aoe / 2u);
        c->ti[i].sight = c->in[i].sight;
    }
    impai_tinfo_ctech(c->in, c->out, c->n, c->ti, c->n);
    c->e_per_m = impai_tinfo_e_per_m(c->in, c->out, c->ti, c->n, c->n);
    c->fight_ok = fight_build(L, c) == 0;
    if (c->fight_ok) {
        const IMPAI_FCONTENT fc = { c->ft, (unsigned)c->n, c->fw, c->nfw, c->fd, c->nfd, 0 };
        IMPAI_FWORK* fwk = (IMPAI_FWORK*)calloc(1, sizeof *fwk);
        IMPAI_TVALUE_STATS st;
        c->tv_ok = fwk && impai_tinfo_values(&fc, &impai_fitparams, c->ti, (unsigned)c->n, c->tv, fwk, &st) == 0;
        free(fwk);
    }
    return 0;
}

/* ---- the reach labels (tagpu_impai.c, impai_reach_build) ---------------------------------------------------- */

static int reach_pass(const void* ctx, int mclass, int cx, int cz)
{
    return ts_class_code((const TS_CLASSMAPS*)ctx, mclass, cx, cz);
}

static int cell_top(const void* ctx, int cx, int cz)
{
    const TS_MAP* m = (const TS_MAP*)ctx;
    if (cx < 0 || cz < 0 || cx >= m->w - 1 || cz >= m->h - 1) return 255;
    return m->hmax[cz * m->w + cx];
}

static int reach_build(const TS_MAP* m, const TS_CLASSMAPS* cm, const CONTENT* c, IMPAI_REACH* r)
{
    const int w = m->w, h = m->h;
    const size_t blocks = (size_t)(w / 2) * (size_t)(h / 2);
    unsigned cl, n = 0;
    uint16_t* labels;
    uint8_t* top;
    void* work = malloc(impai_reach_work(w, h));
    memset(r, 0, sizeof *r);
    r->sea_ref = 0xFF;
    for (cl = 0; cl < WQ_MCLASSES && cl < TS_CLASSES; cl++)
        if (cm->c[cl].present) n++;
    labels = (uint16_t*)calloc(n * blocks + 1, sizeof *labels);
    top = (uint8_t*)calloc(blocks, 1);
    if (!work || !labels || !top) return -1;
    r->bw = (uint16_t)(w / 2);
    r->bh = (uint16_t)(h / 2);
    for (cl = 0, n = 0; cl < WQ_MCLASSES && cl < TS_CLASSES; cl++) {
        int k;
        if (!cm->c[cl].present) continue;
        r->at[cl] = (uint32_t)(n * blocks);
        k = impai_reach_label(reach_pass, cm, (int)cl, w, h, labels + n * blocks, work);
        if ((unsigned)k < IMPAI_REACH_MANY) r->present |= 1u << cl;
        n++;
    }
    free(work);
    impai_reach_top(cell_top, m, w, h, top);
    r->labels = labels;
    r->top = top;
    impai_reach_summary(r, c->ti, (unsigned)c->n);
    return 0;
}


typedef struct {
    CONTENT              c;
    IMPAI_REACH          reach;
    const TASIM_INSTALL* L;
    int                  w, h;
} BUILD;

typedef struct {
    BUILD*                  b;
    int                     seat, nslots;
    FILE*                   log;
    IMPAI_ROW*              known;
    IMPAI_HITROW*           hits;
    IMPAI_JOB*              job;
    SNAP_PATCH*             clusters;
    uint8_t*                bits;
    IMPAI_PLANTREF*         pref;
    void *                  bscr, *mscr;
    size_t                  bbytes, mbytes;
    SNAP_SCRATCH            snap;
    IMPAI_BRAIN             brain;
    IMPAI_MIL               mil;
    IMPAI_SEAT              sst;
    IMPAI_REACT_COUNTS      rc_n;
    IMPAI_WHY_SEEN          why_seen;
    IMPAI_PLANTWALK_SEEN    walk_seen;
    CS_STATS                st;
    unsigned                squads_t;       /* COARSE_SQUADS: the GameTime of the next squad lines */
    int                     trace;          /* COARSE_TRACE set: the brain's trace lines on the log        */
    IMPAI_JOB*              job_was;        /* THE BRAIN'S TRACE: the job table and the squads as last written */
    IMPAI_SQUAD             sq_was[IMPAI_SQUADS];
} SEAT;

static const char* tname(const TASIM_INSTALL* L, int type)
{
    return type >= 1 && type <= L->nu ? L->u[type - 1].unitname : "-";
}

static void* cs_content_new(const CS_HOST* host, const WORLDQ* q)
{
    BUILD* b = (BUILD*)calloc(1, sizeof *b);
    if (!b) return NULL;
    b->L = host->L;
    b->w = host->map->w;
    b->h = host->map->h;
    if (content_build(host->L, q, &b->c) < 0 || reach_build(host->map, host->cm, &b->c, &b->reach) < 0) {
        free(b);
        return NULL;
    }
    return b;
}

static int cs_content_ok(void* content, int* fight, int* values)
{
    const BUILD* b = (const BUILD*)content;
    *fight = b->c.fight_ok;
    *values = b->c.tv_ok;
    return b->c.n;
}

static void cs_type_of(void* content, int type, CS_TYPE* out)
{
    const BUILD* b = (const BUILD*)content;
    const CONTENT* c = &b->c;
    int k, weapon = 0;
    memset(out, 0, sizeof *out);
    if (type < 1 || type >= c->n) return;
    for (k = 0; k < IMPAI_FW_SLOTS; k++) weapon |= c->ft[type].w[k] != 0;
    out->cat = c->ti[type].cat;
    out->armed = b->L->u[type - 1].bmcode == 1 && weapon && out->cat != IMPAI_C_CONS && out->cat != IMPAI_C_COMMANDER;
}

static void* cs_seat_new(void* content, int seat, FILE* log)
{
    BUILD* b = (BUILD*)content;
    SEAT* s = (SEAT*)calloc(1, sizeof *s);
    const int n = WQ_SEATS * 1500 + 1;
    if (!s) return NULL;
    s->b = b;
    s->seat = seat;
    s->nslots = n;
    s->log = log;
    s->trace = log && getenv("COARSE_TRACE") != NULL;
    s->job_was = (IMPAI_JOB*)calloc((size_t)n, sizeof *s->job_was);
    s->known = (IMPAI_ROW*)calloc((size_t)n, sizeof *s->known);
    s->hits = (IMPAI_HITROW*)calloc((size_t)n, sizeof *s->hits);
    s->job = (IMPAI_JOB*)calloc((size_t)n, sizeof *s->job);
    s->clusters = (SNAP_PATCH*)calloc(IMPAI_CLUSTERS, sizeof *s->clusters);
    s->bits = (uint8_t*)calloc(WQ_RADAR_BYTES(n), 1);
    s->pref = (IMPAI_PLANTREF*)calloc((size_t)b->c.n, sizeof *s->pref);
    s->bbytes = impai_brain_scratch_bytes();
    s->mbytes = impai_mil_scratch_bytes();
    s->bscr = malloc(s->bbytes);
    s->mscr = malloc(s->mbytes);
    if (!s->job_was || !s->known || !s->hits || !s->job || !s->clusters || !s->bits || !s->pref || !s->bscr || !s->mscr) return NULL;
    impai_brain_reset(&s->brain, s->job, n);
    impai_mil_reset(&s->mil, IMPAI_LV_HARD, &IMPAI_PERSONAS[IMPAI_LV_HARD], &IMPAI_TABLE_DEFAULT, 0);
    return s;
}

/* THE BRAIN'S TRACE (COARSE_TRACE): each job whose kind or cell changed, and each squad whose task, members, point,
   flags or target changed, after the seat's turn -- what think.py's timeline reads of a recording's s_job and s_mil,
   so tools/impai/coarse/trace.py measures both worlds from the same lines:
       tj T SEAT SLOT KIND CX CZ
       ts T SEAT SQ TASK N TX TZ FLAGS TARGET */
static void brain_trace(SEAT* S, unsigned now)
{
    int k;
    for (k = 0; k < S->nslots; k++) {
        const IMPAI_JOB *j = &S->job[k], *o = &S->job_was[k];
        if (j->kind == o->kind && j->cx == o->cx && j->cz == o->cz) continue;
        fprintf(S->log, "tj %u %d %d %u %d %d\n", now, S->seat, k, j->kind, j->cx, j->cz);
        S->job_was[k] = *j;
    }
    for (k = 0; k < IMPAI_SQUADS; k++) {
        const IMPAI_SQUAD *q = &S->mil.sq[k], *o = &S->sq_was[k];
        if (q->task == o->task && q->n == o->n && q->tx == o->tx && q->tz == o->tz && q->flags == o->flags &&
            q->target == o->target)
            continue;
        fprintf(S->log, "ts %u %d %d %u %u %d %d %u %u\n", now, S->seat, k, q->task, q->n, q->tx, q->tz, q->flags,
                q->target);
        S->sq_was[k] = *q;
    }
}

static void cs_seat_stats(void* seat, CS_STATS* out) { *out = ((const SEAT*)seat)->st; }

static void cs_seat_turn(void* seat_, const WORLDQ* qp, unsigned now)
{
    SEAT* S = (SEAT*)seat_;
    BUILD* B = S->b;
    CONTENT* cp = &B->c;
    const IMPAI_PERSONA* persona = &IMPAI_PERSONAS[IMPAI_LV_HARD];
    const int seat = S->seat;
    WORLDQ q = *qp;
    double a;
    {
        const IMPAI_ARRAYS arr = { S->known, S->nslots, S->bits, (int)WQ_RADAR_BYTES(S->nslots),
                                   { &S->hits[0].seat[seat], S->nslots, (unsigned)sizeof(IMPAI_HITROW), 0 }, S->clusters };
        const IMPAI_BUDGET bud = { 2048u, 32768u, 16u, 2u * SNAP_PATCH_CAP };
        IMPAI_WORK wk;
        a = now_s();
        impai_know_tick(&q, &S->sst, &arr, &bud, &S->snap, &wk);
        S->st.know_s += now_s() - a;
    }
    a = now_s();
        impai_exec_apply(&S->mil.exec, &q, persona, now, &S->rc_n);
        a = now_s();
        if (impai_brain_due(now, (unsigned)seat, persona->look_eco)) {
            IMPAI_BRAIN_IN in;
            IMPAI_BRAIN_OUT out;
            IMPAI_VIEW v;
            IMPAI_FCONTENT fc = { cp->ft, (unsigned)cp->n, cp->fw, cp->nfw, cp->fd, cp->nfd, 0 };
            IMPAI_FCTX fx;
            IMPAI_PREDICTOR pred;
            IMPAI_EXEC_VIEW xv;
            memset(&in, 0, sizeof in);
            memset(&v, 0, sizeof v);
            v.seat = seat;
            v.rows = S->known;
            v.nrows = S->nslots;
            v.clusters = S->clusters;
            v.nclusters = S->sst.nclusters < IMPAI_CLUSTERS_HALF ? S->sst.nclusters : IMPAI_CLUSTERS_HALF;
            v.hits.at = &S->hits[0].seat[seat];
            v.hits.n = S->nslots;
            v.hits.stride = (unsigned)sizeof(IMPAI_HITROW);
            v.threat = cp->threat;
            v.ntypes = cp->n;
            v.w = B->w;
            v.h = B->h;
            in.st = &S->brain;
            in.pref = S->pref;
            in.pref_stride = 1;
            in.job = S->job;
            in.njob = S->nslots;
            in.ti = cp->ti;
            in.nti = (unsigned)cp->n;
            in.e_per_m = cp->e_per_m;
            in.spots = S->clusters;
            in.nspots = v.nclusters;
            in.scanned = S->sst.scanned;
#ifdef IMPAI_VENTS  /* versus serves two brains' impai.h with this file; one from before THE VENTS has no such field */
            in.vents = S->sst.vents;
            in.nvents = S->sst.nvents < IMPAI_VENTS ? S->sst.nvents : IMPAI_VENTS;
#endif
            in.reach = &B->reach;
            in.view = &v;
            in.plan = SEAT_PLAN(S);
            in.persona = persona;
            in.q = impai_exec_view(&xv, &q, &S->mil.exec, persona, now, IMPAI_SRC_ECO, &S->rc_n);
            in.acts = impai_exec_acts(&S->mil.exec, IMPAI_SRC_ECO, persona, now);
            in.scratch = S->bscr;
            in.scratch_bytes = S->bbytes;
            in.snap = &S->snap;
            in.mil = &S->mil;
            fx.c = &fc;
            fx.p = &impai_fitparams;
            pred.rate = impai_fight_rate_of;
            pred.expf = impai_expf;
            pred.ctx = &fx;
            in.pred = cp->fight_ok ? &pred : NULL;
            in.tv = cp->tv_ok ? cp->tv : NULL;
            if (impai_brain_decide(&in, &out) >= 0) {
                S->st.decisions++;
                if (S->log && impai_why_due(&S->why_seen, now, &out.why)) {
                    char text[IMPAI_WHY_TEXT];
                    impai_why_text(&out.why, text, sizeof text);
                    fprintf(S->log, "impai: why seat=%d t=%u %s\n", seat, now, text);
                }
                if (S->log && impai_plantwalk_due(&S->walk_seen, now, &out.walk)) {
                    char text[IMPAI_PW_TEXT];
                    impai_plantwalk_text(&out.walk, text, sizeof text);
                    fprintf(S->log, "impai: plantwalk seat=%d t=%u type=%s %s\n", seat, now,
                            out.walk.type ? tname(B->L, out.walk.type) : "-", text);
                }
                impai_exec_spend(&S->mil.exec, IMPAI_SRC_ECO, persona, out.roots);
                if (out.plant && S->log) {
                    static const char* want[] = { "-", "first", "factory", "tech" };
                    fprintf(S->log, "impai: plant seat=%d gametime=%u want=%s T=%u reach=%08x chose=%s s=%.3f next=%s "
                                 "s=%.3f steep=%.3f kind=%s\n", seat, now, want[out.plant_want < 4 ? out.plant_want : 0],
                            (unsigned)out.plant_T, out.plant_reach, tname(B->L, out.plant), (double)out.plant_s,
                            out.plant_next ? tname(B->L, out.plant_next) : "none", (double)out.plant_next_s,
                            (double)out.ground_steep,
                            out.ground_keep == 1 ? "veh" : out.ground_keep == 2 ? "kbot" : "-");
                }
            } else
                S->st.refused++;
        } else if (impai_mil_due(now, (unsigned)seat, persona->look_mil)) {
            IMPAI_MIL_IN in;
            IMPAI_MIL_OUT out;
            IMPAI_VIEW v;
            IMPAI_FCONTENT fc = { cp->ft, (unsigned)cp->n, cp->fw, cp->nfw, cp->fd, cp->nfd, 0 };
            IMPAI_EXEC_VIEW xv;
            memset(&in, 0, sizeof in);
            memset(&v, 0, sizeof v);
            v.seat = seat;
            v.rows = S->known;
            v.nrows = S->nslots;
            v.clusters = S->clusters;
            v.nclusters = S->sst.nclusters < IMPAI_CLUSTERS_HALF ? S->sst.nclusters : IMPAI_CLUSTERS_HALF;
            v.hits.at = &S->hits[0].seat[seat];
            v.hits.n = S->nslots;
            v.hits.stride = (unsigned)sizeof(IMPAI_HITROW);
            v.threat = cp->threat;
            v.ntypes = cp->n;
            v.w = B->w;
            v.h = B->h;
            in.view = &v;
            in.reach = &B->reach;
            in.st = &S->mil;
            in.job = S->job;
            in.njob = S->nslots;
            in.ti = cp->ti;
            in.nti = (unsigned)cp->n;
            if (!cp->fight_ok) fc.nt = 0;
            in.fc = &fc;
            in.fit = &impai_fitparams;
            in.brain = &S->brain;
            in.plan = SEAT_PLAN(S);
            in.persona = persona;
            in.q = impai_exec_view(&xv, &q, &S->mil.exec, persona, now, IMPAI_SRC_MIL, &S->rc_n);
            in.acts = impai_exec_acts(&S->mil.exec, IMPAI_SRC_MIL, persona, now);
            in.scratch = S->mscr;
            in.scratch_bytes = S->mbytes;
            if (impai_mil_decide(&in, &out) >= 0) {
                S->st.mil_decisions++;
                impai_exec_spend(&S->mil.exec, IMPAI_SRC_MIL, persona, out.acts);
                S->st.attacks += out.attacks;
                S->st.raids += out.raids;
                S->st.scouts += out.scouts;
                S->st.retreats += out.retreats;
                S->st.dguns += out.dgun;
                /* the engine's lines (tagpu_impai.c, the military's play figures), in its format */
                if (S->log && (out.attacks || out.raids || out.scouts || out.retreats || out.safe || out.dgun || out.leash))
                    fprintf(S->log, "impai: mil seat=%d t=%u attack=%u raid=%u scout=%u retreat=%u safe=%u dgun=%u "
                            "leash=%u army=%u\n", seat, now, out.attacks, out.raids, out.scouts, out.retreats, out.safe,
                            out.dgun, out.leash, out.army);
                if (S->log && out.lead != out.lead_was)
                    fprintf(S->log, "impai: lead seat=%d t=%u lead=%u own=%.0f enemy=%.0f\n", seat, now, out.lead,
                            (double)out.own_v, (double)out.enemy_v);
                /* COARSE_SQUADS=N: every N ticks or more, each squad with members after the decision -- its task,
                   members, point (px) and target slot -- on the seat's log */
                if (S->log && getenv("COARSE_SQUADS") && now >= S->squads_t) {
                    int k;
                    S->squads_t = now + (unsigned)atoi(getenv("COARSE_SQUADS"));
                    for (k = 0; k < IMPAI_SQUADS; k++)
                        if (S->mil.sq[k].task != IMPAI_SQ_FREE && S->mil.sq[k].n)
                            fprintf(S->log, "squad seat=%d t=%u sq=%d task=%u layer=%u n=%u to=%d,%d target=%u\n", seat,
                                    now, k, S->mil.sq[k].task, S->mil.sq[k].layer, S->mil.sq[k].n,
                                    S->mil.sq[k].tx * 32 + 16, S->mil.sq[k].tz * 32 + 16, S->mil.sq[k].target);
                }
            } else
                S->st.mil_refused++;
        }
    S->st.brain_s += now_s() - a;
    if (S->trace) brain_trace(S, now);
}

__attribute__((visibility("default"))) const CS_API* coarse_seat_api(void);
const CS_API* coarse_seat_api(void)
{
    static const CS_API api = { COARSE_SEAT_ABI, sizeof(WORLDQ_OPS), sizeof(WQ_CMD), sizeof(WQ_UNIT), sizeof(WQ_OBS),
                                cs_content_new, cs_content_ok, cs_type_of, cs_seat_new, cs_seat_turn, cs_seat_stats };
    return &api;
}
