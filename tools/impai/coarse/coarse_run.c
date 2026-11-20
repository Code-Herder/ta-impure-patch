/* coarse_run -- one ImpAI seat played on the coarse world (coarse_world.h) from its commander's start to a GameTime,
   the brain unmodified and ticked as the engine's seam ticks it (tagpu_impai.c, impai_turn): every tick the
   observation (impai_know_tick) and the reaction's apply, on the economy's phase a decision (impai_brain_decide),
   else on the military's phase its decision (impai_mil_decide), then the seat's economy pass when due.

     coarse_run --profile FILE --map FILE --seat S --unit NAME X Z [--enemy SEAT NAME X Z] [--start X Z SEATED]...
                [--until T] [--wind W] [--tide T] [--storage M E] [--log FILE]

   --map is the map's values in classmap.c's stdin format (tools/impai/coarse/coarse.py writes it from the install
   with classcheck.py's readers). Prints one JSON object: the run's timing, the seat's construction timeline and
   its economy every 3000 ticks. --log writes the seam's `impai: plant` and `impai: pulse` lines in the engine's
   format.

   The role filler is tasim_run.c's own, included here with its main renamed, so the TASIM_ROLE_IN this world's
   content is built from is the one `tasim_run roles` prints. */
#define main tasim_run_main
#include "tasim_run.c"
#undef main

#include <math.h>
#include <strings.h>
#include <time.h>
#include "coarse_world.h"
#include "impai.h"
#include "impai_fight.h"
#include "impai_mil.h"
#include "impai_react.h"
#include "impai_table.h"
#include "tagpu_limits.h"
#include "tasim_snap.h"

#define LINE_CAP (64 * 1024 * 1024)
#define EV_MAX   16384
#define SAMPLE_EVERY 1000u
#define SAMPLES_MAX  1024

/* ---- the map's values (classmap.c's stdin format) ------------------------------------------------------------ */

typedef struct { int n; char key[256][64]; char val[256][256]; } SECTION;

static const char* sec_get(void* ctx, const char* key)
{
    const SECTION* s = (const SECTION*)ctx;
    int i;
    for (i = s->n - 1; i >= 0; i--)
        if (!strcasecmp(s->key[i], key)) return s->val[i];
    return NULL;
}

static int hexv(const char* p)
{
    int v = 0, i;
    for (i = 0; i < 2; i++) {
        const char c = p[i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= c - '0';
        else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
        else return -1;
    }
    return v;
}

static int unhex(const char* h, char* out, size_t cap)
{
    size_t n = strlen(h), i;
    if (n % 2 || n / 2 >= cap) return 0;
    for (i = 0; i < n / 2; i++) {
        const int v = hexv(h + 2 * i);
        if (v <= 0) return 0;
        out[i] = (char)v;
    }
    out[n / 2] = 0;
    return 1;
}

static void chomp(char* s)
{
    size_t n = strlen(s);
    while (n && (s[n - 1] == '\n' || s[n - 1] == '\r')) s[--n] = 0;
}

static int read_section(FILE* in, char* line, SECTION* s)
{
    s->n = 0;
    while (fgets(line, LINE_CAP, in)) {
        char *k, *v;
        chomp(line);
        if (!strcmp(line, "end")) return 1;
        if (strncmp(line, "k ", 2) || s->n >= 256) return 0;
        k = line + 2;
        if (!(v = strchr(k, ' '))) return 0;
        *v++ = 0;
        if (!unhex(k, s->key[s->n], sizeof s->key[0]) || (*v && !unhex(v, s->val[s->n], sizeof s->val[0]))) return 0;
        if (!*v) s->val[s->n][0] = 0;
        s->n++;
    }
    return 0;
}

typedef struct {
    TS_MAP m;
    TS_CLASSMAPS cm;
    TASIM_FEATUREDEF* fd;
    TASIM_MOVECLASS cls[TS_CLASSES];
    int threshold;
} MAPDATA;

static int load_map(const char* path, MAPDATA* md)
{
    static SECTION sec;
    FILE* f = fopen(path, "r");
    char* line = (char*)malloc(LINE_CAP);
    int32_t w = 0, h = 0, version = 0, surface = 0, lava = 0, nfd = 0, nsch = 0, sea = 0, i, bad;
    uint8_t* attr = NULL;
    TS_MAPFEAT* sch = (TS_MAPFEAT*)calloc(8192, sizeof *sch);
    size_t n;
    void *mm, *cmem;
    md->fd = (TASIM_FEATUREDEF*)calloc(4096, sizeof *md->fd);
    if (!f || !line || !sch || !md->fd) return -1;
    for (i = 0; i < TS_CLASSES; i++) tasim_moveclass_init(&md->cls[i]);
    while (fgets(line, LINE_CAP, f)) {
        chomp(line);
        if (!strncmp(line, "map ", 4)) {
            if (sscanf(line + 4, "%d %d %d %d %d %d", &w, &h, &sea, &version, &surface, &lava) != 6) return -1;
            attr = (uint8_t*)calloc((size_t)w * h, 8);
        } else if (!strncmp(line, "attr ", 5)) {
            const size_t rec = version == 0x2000 ? 4 : 8, want = (size_t)w * h * rec;
            if (!attr || strlen(line + 5) != 2 * want) return -1;
            for (n = 0; n < want; n++) attr[n] = (uint8_t)hexv(line + 5 + 2 * n);
        } else if (!strncmp(line, "fdef ", 5)) {
            char name[128];
            if (!unhex(line + 5, name, sizeof name) || nfd >= 4096 || !read_section(f, line, &sec)) return -1;
            tasim_featuredef_read(&md->fd[nfd++], name, sec_get, &sec);
        } else if (!strncmp(line, "schema ", 7)) {
            if (nsch >= 8192 || sscanf(line + 7, "%d %d %d", &sch[nsch].def, &sch[nsch].x, &sch[nsch].z) != 3) return -1;
            nsch++;
        } else if (!strncmp(line, "class ", 6)) {
            int k;
            if (sscanf(line + 6, "%d", &k) != 1 || k < 0 || k >= TS_CLASSES || !read_section(f, line, &sec)) return -1;
            snprintf(md->cls[k].name, sizeof md->cls[k].name, "%s", sec_get(&sec, "name") ? sec_get(&sec, "name") : "");
            md->cls[k].present = 1;
            tasim_moveclass_read(&md->cls[k], sec_get, &sec);
        } else if (!strcmp(line, "go"))
            break;
    }
    fclose(f);
    free(line);
    if (!attr) return -1;
    n = ts_map_bytes(w, h, TAGPU_LIM_WRECKS);
    mm = malloc(n ? n : 1);
    if (!mm || ts_map_init(&md->m, mm, n, w, h, (uint8_t)sea, TAGPU_LIM_WRECKS, md->fd, nfd) != TS_MAP_OK) return -1;
    {
        TS_MAPLOAD in;
        memset(&in, 0, sizeof in);
        in.version = version;
        in.attr = attr;
        in.surface_metal = surface;
        in.lava = lava;
        in.schema = sch;
        in.nschema = nsch;
        if (ts_map_load(&md->m, &in)) return -1;
    }
    n = ts_class_bytes(md->cls, w, h);
    cmem = malloc(n ? n : 1);
    if (!cmem || ts_class_init(&md->cm, cmem, n, md->cls, &md->m, NULL, &bad) != TS_CLASS_OK) return -1;
    ts_class_fill_all(&md->cm);
    md->threshold = surface < 0 ? 0 : surface > 255 ? 255 : surface;
    free(attr);
    free(sch);
    return 0;
}

/* ---- the content: what the seam builds at the level init (tagpu_impai.c) ------------------------------------- */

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
static int fight_build(const CWORLD* w, CONTENT* c)
{
    const TASIM_INSTALL* L = w->L;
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
                    const int ty = cw_type_of(w, row->name);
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

static int content_build(CWORLD* w, CONTENT* c)
{
    const TASIM_INSTALL* L = w->L;
    WORLDQ q;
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
    cw_open(w, &q, 0);
    if (impai_tinfo_build(&q, c->out, c->n, c->ti, c->n) != c->n) return -1;
    for (i = 1; i < c->n; i++) {
        c->ti[i].klass = (uint8_t)impai_class_of(&c->in[i], &c->out[i]);
        impai_tinfo_attack(&c->in[i], &c->ti[i]);
        c->ti[i].blast_r = (uint16_t)(c->in[i].explode_aoe / 2u);
        c->ti[i].sight = c->in[i].sight;
    }
    impai_tinfo_ctech(c->in, c->out, c->n, c->ti, c->n);
    c->e_per_m = impai_tinfo_e_per_m(c->in, c->out, c->ti, c->n, c->n);
    c->fight_ok = fight_build(w, c) == 0;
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

static int reach_build(const MAPDATA* md, const CONTENT* c, IMPAI_REACH* r)
{
    const int w = md->m.w, h = md->m.h;
    const size_t blocks = (size_t)(w / 2) * (size_t)(h / 2);
    unsigned cl, n = 0;
    uint16_t* labels;
    uint8_t* top;
    void* work = malloc(impai_reach_work(w, h));
    memset(r, 0, sizeof *r);
    r->sea_ref = 0xFF;
    for (cl = 0; cl < WQ_MCLASSES && cl < TS_CLASSES; cl++)
        if (md->cm.c[cl].present) n++;
    labels = (uint16_t*)calloc(n * blocks + 1, sizeof *labels);
    top = (uint8_t*)calloc(blocks, 1);
    if (!work || !labels || !top) return -1;
    r->bw = (uint16_t)(w / 2);
    r->bh = (uint16_t)(h / 2);
    for (cl = 0, n = 0; cl < WQ_MCLASSES && cl < TS_CLASSES; cl++) {
        int k;
        if (!md->cm.c[cl].present) continue;
        r->at[cl] = (uint32_t)(n * blocks);
        k = impai_reach_label(reach_pass, &md->cm, (int)cl, w, h, labels + n * blocks, work);
        if ((unsigned)k < IMPAI_REACH_MANY) r->present |= 1u << cl;
        n++;
    }
    free(work);
    impai_reach_top(cell_top, &md->m, w, h, top);
    r->labels = labels;
    r->top = top;
    impai_reach_summary(r, c->ti, (unsigned)c->n);
    return 0;
}

/* ---- the timeline ------------------------------------------------------------------------------------------- */

typedef struct { uint32_t t; int kind, slot, type, by_type; } EVENT;
typedef struct { EVENT ev[EV_MAX]; int n; int seat; const CWORLD* w; } TIMELINE;

static void on_event(void* ctx, int kind, uint32_t t, int seat, int slot, int type, int by)
{
    TIMELINE* tl = (TIMELINE*)ctx;
    if (seat != tl->seat || tl->n >= EV_MAX) return;
    tl->ev[tl->n].t = t;
    tl->ev[tl->n].kind = kind;
    tl->ev[tl->n].slot = slot;
    tl->ev[tl->n].type = type;
    tl->ev[tl->n].by_type = by > 0 && by < CW_SLOTS ? tl->w->u[by].type : 0;
    tl->n++;
}

static const char* tname(const CWORLD* w, int type)
{
    return type >= 1 && type <= w->L->nu ? w->L->u[type - 1].unitname : "-";
}

/* THE TYPES THE TIMELINE NAMES, for the driver's figures: cost, the brain's category (IMPAI_C_*), mobile, and
   armed -- a mobile type that is no builder and no commander and carries a weapon the fight content keeps (a
   regular slot, not stockpile or interceptor) -- and the energy it makes a pass at the world's wind and tide */
static void defs_print(const CWORLD* w, const CONTENT* c, const TIMELINE* tl, int commander)
{
    uint8_t* seen = (uint8_t*)calloc((size_t)c->n, 1);
    int i, first = 1;
    if (!seen) return;
    if (commander > 0 && commander < c->n) seen[commander] = 1;
    for (i = 0; i < tl->n; i++) {
        if (tl->ev[i].type > 0 && tl->ev[i].type < c->n) seen[tl->ev[i].type] = 1;
        if (tl->ev[i].by_type > 0 && tl->ev[i].by_type < c->n) seen[tl->ev[i].by_type] = 1;
    }
    for (i = 1; i < c->n; i++) {
        const TASIM_UNITDEF* d = &w->L->u[i - 1];
        const int mobile = d->bmcode == 1, cat = c->ti[i].cat;
        int k, weapon = 0;
        if (!seen[i]) continue;
        for (k = 0; k < IMPAI_FW_SLOTS; k++) weapon |= c->ft[i].w[k] != 0;
        printf("%s\n  \"%s\": {\"m\": %.1f, \"e\": %.1f, \"cat\": %d, \"mobile\": %d, \"armed\": %d, "
               "\"egain\": %.2f}", first ? "" : ",", tname(w, i), d->buildcostmetal, d->buildcostenergy, cat, mobile,
               mobile && weapon && cat != IMPAI_C_CONS && cat != IMPAI_C_COMMANDER,
               d->energymake + d->windgenerator * w->wind_mean + d->tidalgenerator * w->tide - (d->energyuse > 0 ? 0 : d->energyuse));
        first = 0;
    }
    free(seen);
}

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + ts.tv_nsec * 1e-9;
}

static int coarse_usage(void)
{
    fprintf(stderr, "usage: coarse_run --profile FILE --map FILE --seat S --unit NAME X Z [--enemy SEAT NAME X Z] "
                    "[--start X Z SEATED]... [--until T] [--wind W] [--tide T] [--storage M E] [--log FILE]\n");
    return 2;
}

int main(int argc, char** argv)
{
    static TASIM_INSTALL L;
    static MAPDATA md;
    static CWORLD w;
    static CONTENT c;
    static TIMELINE tl;
    static SNAP_SCRATCH snap;
    TASIM_PROFILE prof;
    TASIM_LOAD_IN lin;
    IMPAI_REACH reach;
    IMPAI_BRAIN brain;
    IMPAI_MIL mil;
    IMPAI_SEAT sst;
    IMPAI_REACT_COUNTS rc_n;
    IMPAI_ROW* known = (IMPAI_ROW*)calloc(CW_SLOTS, sizeof *known);
    IMPAI_HITROW* hits = (IMPAI_HITROW*)calloc(CW_SLOTS, sizeof *hits);
    IMPAI_JOB* job = (IMPAI_JOB*)calloc(CW_SLOTS, sizeof *job);
    SNAP_PATCH* clusters = (SNAP_PATCH*)calloc(IMPAI_CLUSTERS, sizeof *clusters);
    uint8_t* bits = (uint8_t*)calloc(WQ_RADAR_BYTES(CW_SLOTS), 1);
    IMPAI_PLANTREF* pref;
    const char *profile = NULL, *mapfile = NULL, *unit = NULL, *enemy = NULL, *logpath = NULL;
    int seat = 1, eseat = 2, i, ux = 0, uz = 0, ex = 0, ez = 0, nstart = 0, decisions = 0, mil_decisions = 0;
    int refused = 0, mrefused = 0;
    unsigned until = 12000;
    float wind = 0, tide = 0, sm = 1000, se = 1000;
    WQ_START starts[CW_STARTS];
    char why[256];
    const IMPAI_PERSONA* persona = &IMPAI_PERSONAS[IMPAI_LV_HARD];
    void *bscr, *mscr;
    size_t bbytes = impai_brain_scratch_bytes(), mbytes = impai_mil_scratch_bytes();
    double t0, t_content, t1, t_brain = 0, t_know = 0, t_world = 0;
    FILE* log = NULL;
    static IMPAI_WHY_SEEN why_seen;
    static IMPAI_PLANTWALK_SEEN walk_seen;
    /* a sample every SAMPLE_EVERY ticks, and every 300 before 3000 for the opening's comparison (compare.py) */
    struct { unsigned t; int ext, units, built; double mi, ei, mo, eo, m, e, mmax, emax, mtot, etot, mw, ew; }* samp;
    int nsamp = 0;

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--profile") && i + 1 < argc) profile = argv[++i];
        else if (!strcmp(argv[i], "--map") && i + 1 < argc) mapfile = argv[++i];
        else if (!strcmp(argv[i], "--seat") && i + 1 < argc) seat = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--unit") && i + 3 < argc) { unit = argv[++i]; ux = atoi(argv[++i]); uz = atoi(argv[++i]); }
        else if (!strcmp(argv[i], "--enemy") && i + 4 < argc) {
            eseat = atoi(argv[++i]); enemy = argv[++i]; ex = atoi(argv[++i]); ez = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--start") && i + 3 < argc && nstart < CW_STARTS) {
            starts[nstart].x = atoi(argv[++i]);
            starts[nstart].z = atoi(argv[++i]);
            starts[nstart].seated = atoi(argv[++i]);
            starts[nstart].index = nstart;
            nstart++;
        } else if (!strcmp(argv[i], "--until") && i + 1 < argc) until = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--wind") && i + 1 < argc) wind = (float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--tide") && i + 1 < argc) tide = (float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--storage") && i + 2 < argc) { sm = (float)atof(argv[++i]); se = (float)atof(argv[++i]); }
        else if (!strcmp(argv[i], "--log") && i + 1 < argc) logpath = argv[++i];
        else return coarse_usage();
    }
    if (!profile || !mapfile || !unit || seat < 0 || seat >= CW_SEATS || !known || !hits || !job || !clusters || !bits)
        return coarse_usage();
    t0 = now_s();
    memset(&lin, 0, sizeof lin);
    if (tasim_profile_read(&prof, profile, why, sizeof why) < 0) {
        fprintf(stderr, "coarse_run: profile: %s\n", why);
        return 2;
    }
    lin.profile = &prof;
    if (tasim_load(&L, &lin) < 0) return 2;
    if (load_map(mapfile, &md) < 0) {
        fprintf(stderr, "coarse_run: the map's values do not load\n");
        return 2;
    }
    if (cw_init(&w, &L, &md.m, &md.cm, md.threshold, wind, tide) < 0) return 2;
    memcpy(w.start, starts, sizeof starts);
    w.nstart = nstart;
    tl.seat = seat;
    tl.w = &w;
    w.ev = on_event;
    w.ev_ctx = &tl;
    if (content_build(&w, &c) < 0 || reach_build(&md, &c, &reach) < 0) {
        fprintf(stderr, "coarse_run: the content could not be built\n");
        return 2;
    }
    t_content = now_s();
    {
        unsigned k[IMPAI_CATS], j;
        const int ct = cw_type_of(&w, unit);
        uint16_t mo[4096];
        WORLDQ q0;
        int nm;
        cw_open(&w, &q0, seat);
        nm = q0.ops->build_options(&q0, ct, mo, 4096);
        impai_tinfo_count(c.ti, c.n, k);
        fprintf(stderr, "content: types=%d cats=", c.n);
        for (j = 0; j < IMPAI_CATS; j++) fprintf(stderr, "%u,", k[j]);
        fprintf(stderr, " menu(%s)=%d:", unit, nm);
        for (j = 0; j < (unsigned)nm && j < 40; j++) fprintf(stderr, " %s/%u/s%u/%dx%d", tname(&w, mo[j]), (unsigned)c.ti[mo[j]].cat, (unsigned)L.u[mo[j] - 1].maxslope, L.u[mo[j] - 1].footx, L.u[mo[j] - 1].footz);
        fprintf(stderr, "\n");
        if (getenv("COARSE_DEFS")) {
            int cl;
            fprintf(stderr, "classes present:");
            for (cl = 0; cl < TS_CLASSES; cl++)
                if (md.cm.c[cl].present) fprintf(stderr, " %d(%s %dx%d)", cl, md.cls[cl].name, md.cm.c[cl].fx, md.cm.c[cl].fz);
            fprintf(stderr, "\n");
            if (getenv("COARSE_PASS")) {
                int x0, z0, mc, bw = 60, bh = 60, i2, j2, hist[4] = { 0, 0, 0, 0 };
                static uint8_t pb[(60 + WQ_FOOT_MAX + 2) * (60 + WQ_FOOT_MAX + 2)];
                sscanf(getenv("COARSE_PASS"), "%d,%d,%d", &mc, &x0, &z0);
                if (q0.ops->passable(&q0, mc, x0, z0, bw, bh, pb, sizeof pb)) {
                    for (j2 = 0; j2 < bh; j2++) {
                        for (i2 = 0; i2 < bw; i2++) {
                            hist[pb[j2 * bw + i2] & 3]++;
                            fputc(".x-#"[pb[j2 * bw + i2] & 3], stderr);
                        }
                        fputc('\n', stderr);
                    }
                    fprintf(stderr, "pass hist %d %d %d %d\n", hist[0], hist[1], hist[2], hist[3]);
                }
            }
            char names[1024], *tok;
            snprintf(names, sizeof names, "%s", getenv("COARSE_DEFS"));
            for (tok = strtok(names, ","); tok; tok = strtok(NULL, ",")) {
                const int t = cw_type_of(&w, tok);
                const TASIM_UNITDEF* d = t ? &L.u[t - 1] : NULL;
                if (!d) continue;
                fprintf(stderr, "def %s: foot=%dx%d reach=%u speed=%.4f accel=%.4f brake=%.4f turn=%u worker=%u "
                        "buildtime=%d cost=%.1f/%.1f emake=%.2f euse=%.2f wind=%.2f maxslope=%d mclass=%d bmcode=%d\n",
                        tok, d->footx, d->footz, d->builddistance, d->maxvelocity / 65536.0, d->acceleration / 65536.0,
                        d->brakerate / 65536.0, d->turnrate, d->workertime, (int)d->buildtime, d->buildcostmetal,
                        d->buildcostenergy, d->energymake, d->energyuse, d->windgenerator, d->maxslope, d->classidx,
                        d->bmcode);
                {
                    uint16_t po[512];
                    int np = q0.ops->build_options(&q0, t, po, 512), k2;
                    for (k2 = 0; k2 < np; k2++)
                        if (L.u[po[k2] - 1].bmcode == 1)
                            fprintf(stderr, "   makes %s class %d foot %dx%d\n", L.u[po[k2] - 1].unitname,
                                    L.u[po[k2] - 1].classidx, L.u[po[k2] - 1].footx, L.u[po[k2] - 1].footz);
                }
            }
        }
    }
    if (!cw_type_of(&w, unit) || !cw_spawn(&w, seat, cw_type_of(&w, unit), ux, uz, 1)) {
        fprintf(stderr, "coarse_run: no unit %s\n", unit);
        return 2;
    }
    if (enemy && cw_type_of(&w, enemy)) cw_spawn(&w, eseat, cw_type_of(&w, enemy), ex, ez, 1);
    w.seat[seat].bm = w.seat[seat].mmax = w.seat[seat].m = sm;
    w.seat[seat].be = w.seat[seat].emax = w.seat[seat].e = se;
    w.seat[eseat].bm = w.seat[eseat].be = 1000;
    pref = (IMPAI_PLANTREF*)calloc((size_t)c.n, sizeof *pref);
    samp = calloc(SAMPLES_MAX, sizeof *samp);
    bscr = malloc(bbytes);
    mscr = malloc(mbytes);
    if (!pref || !bscr || !mscr || !samp) return 2;
    impai_brain_reset(&brain, job, CW_SLOTS);
    memset(&mil, 0, sizeof mil);
    impai_mil_reset(&mil, IMPAI_LV_HARD, persona, &IMPAI_TABLE_DEFAULT, 0);
    memset(&sst, 0, sizeof sst);
    memset(&rc_n, 0, sizeof rc_n);
    if (logpath) log = fopen(logpath, "w");
    if (getenv("COARSE_SITE_TRACE")) cw_site_trace = fopen(getenv("COARSE_SITE_TRACE"), "w");

    t1 = now_s();
    while (w.gametime < until) {
        WORLDQ q;
        double a, b2;
        unsigned now;
        a = now_s();
        cw_tick(&w);
        b2 = now_s();
        t_world += b2 - a;
        now = w.gametime;
        cw_open(&w, &q, seat);
        {
            const IMPAI_ARRAYS arr = { known, CW_SLOTS, bits, (int)WQ_RADAR_BYTES(CW_SLOTS),
                                       { &hits[0].seat[seat], CW_SLOTS, (unsigned)sizeof(IMPAI_HITROW), 0 }, clusters };
            const IMPAI_BUDGET bud = { 2048u, 32768u, 16u, 2u * SNAP_PATCH_CAP };
            IMPAI_WORK wk;
            a = now_s();
            impai_know_tick(&q, &sst, &arr, &bud, &snap, &wk);
            t_know += now_s() - a;
        }
        impai_exec_apply(&mil.exec, &q, persona, now, &rc_n);
        a = now_s();
        if (impai_brain_due(now, (unsigned)seat, persona->look_eco)) {
            IMPAI_BRAIN_IN in;
            IMPAI_BRAIN_OUT out;
            IMPAI_VIEW v;
            IMPAI_FCONTENT fc = { c.ft, (unsigned)c.n, c.fw, c.nfw, c.fd, c.nfd, 0 };
            IMPAI_FCTX fx;
            IMPAI_PREDICTOR pred;
            IMPAI_EXEC_VIEW xv;
            memset(&in, 0, sizeof in);
            memset(&v, 0, sizeof v);
            v.seat = seat;
            v.rows = known;
            v.nrows = CW_SLOTS;
            v.clusters = clusters;
            v.nclusters = sst.nclusters < IMPAI_CLUSTERS_HALF ? sst.nclusters : IMPAI_CLUSTERS_HALF;
            v.hits.at = &hits[0].seat[seat];
            v.hits.n = CW_SLOTS;
            v.hits.stride = (unsigned)sizeof(IMPAI_HITROW);
            v.threat = c.threat;
            v.ntypes = c.n;
            v.w = w.w;
            v.h = w.h;
            in.st = &brain;
            in.pref = pref;
            in.pref_stride = 1;
            in.job = job;
            in.njob = CW_SLOTS;
            in.ti = c.ti;
            in.nti = (unsigned)c.n;
            in.e_per_m = c.e_per_m;
            in.spots = clusters;
            in.nspots = v.nclusters;
            in.scanned = sst.scanned;
            in.reach = &reach;
            in.view = &v;
            in.plan = &IMPAI_PLAN_ROW;
            in.persona = persona;
            in.q = impai_exec_view(&xv, &q, &mil.exec, persona, now, IMPAI_SRC_ECO, &rc_n);
            in.acts = impai_exec_acts(&mil.exec, IMPAI_SRC_ECO, persona, now);
            in.scratch = bscr;
            in.scratch_bytes = bbytes;
            in.snap = &snap;
            in.mil = &mil;
            fx.c = &fc;
            fx.p = &impai_fitparams;
            pred.rate = impai_fight_rate_of;
            pred.expf = impai_expf;
            pred.ctx = &fx;
            in.pred = c.fight_ok ? &pred : NULL;
            in.tv = c.tv_ok ? c.tv : NULL;
            if (impai_brain_decide(&in, &out) >= 0) {
                decisions++;
                if (log && impai_why_due(&why_seen, now, &out.why)) {
                    char text[IMPAI_WHY_TEXT];
                    impai_why_text(&out.why, text, sizeof text);
                    fprintf(log, "impai: why seat=%d t=%u %s\n", seat, now, text);
                }
                if (log && impai_plantwalk_due(&walk_seen, now, &out.walk)) {
                    char text[IMPAI_PW_TEXT];
                    impai_plantwalk_text(&out.walk, text, sizeof text);
                    fprintf(log, "impai: plantwalk seat=%d t=%u type=%s %s\n", seat, now,
                            out.walk.type ? tname(&w, out.walk.type) : "-", text);
                }
                impai_exec_spend(&mil.exec, IMPAI_SRC_ECO, persona, out.roots);
                if (out.plant && log) {
                    static const char* want[] = { "-", "first", "factory", "tech" };
                    fprintf(log, "impai: plant seat=%d gametime=%u want=%s T=%u reach=%08x chose=%s s=%.3f next=%s "
                                 "s=%.3f\n", seat, now, want[out.plant_want < 4 ? out.plant_want : 0],
                            (unsigned)out.plant_T, out.plant_reach, tname(&w, out.plant), (double)out.plant_s,
                            out.plant_next ? tname(&w, out.plant_next) : "none", (double)out.plant_next_s);
                }
            } else
                refused++;
        } else if (impai_mil_due(now, (unsigned)seat, persona->look_mil)) {
            IMPAI_MIL_IN in;
            IMPAI_MIL_OUT out;
            IMPAI_VIEW v;
            IMPAI_FCONTENT fc = { c.ft, (unsigned)c.n, c.fw, c.nfw, c.fd, c.nfd, 0 };
            IMPAI_EXEC_VIEW xv;
            memset(&in, 0, sizeof in);
            memset(&v, 0, sizeof v);
            v.seat = seat;
            v.rows = known;
            v.nrows = CW_SLOTS;
            v.clusters = clusters;
            v.nclusters = sst.nclusters < IMPAI_CLUSTERS_HALF ? sst.nclusters : IMPAI_CLUSTERS_HALF;
            v.hits.at = &hits[0].seat[seat];
            v.hits.n = CW_SLOTS;
            v.hits.stride = (unsigned)sizeof(IMPAI_HITROW);
            v.threat = c.threat;
            v.ntypes = c.n;
            v.w = w.w;
            v.h = w.h;
            in.view = &v;
            in.reach = &reach;
            in.st = &mil;
            in.job = job;
            in.njob = CW_SLOTS;
            in.ti = c.ti;
            in.nti = (unsigned)c.n;
            if (!c.fight_ok) fc.nt = 0;
            in.fc = &fc;
            in.fit = &impai_fitparams;
            in.brain = &brain;
            in.plan = &IMPAI_PLAN_ROW;
            in.persona = persona;
            in.q = impai_exec_view(&xv, &q, &mil.exec, persona, now, IMPAI_SRC_MIL, &rc_n);
            in.acts = impai_exec_acts(&mil.exec, IMPAI_SRC_MIL, persona, now);
            in.scratch = mscr;
            in.scratch_bytes = mbytes;
            if (impai_mil_decide(&in, &out) >= 0) {
                mil_decisions++;
                impai_exec_spend(&mil.exec, IMPAI_SRC_MIL, persona, out.acts);
            } else
                mrefused++;
        }
        t_brain += now_s() - a;
        if (now % 1800u == (7u * (unsigned)seat) % 15u && log)
            fprintf(log, "impai: pulse seat=%d t=%u built=%u metal=%.0f energy=%.0f\n", seat, now, w.seat[seat].built,
                    w.seat[seat].mtotal, w.seat[seat].etotal);
        if (cw_pass_due(&w)) {
            cw_pass(&w);
            if (cw_site_trace)
                fprintf(cw_site_trace, "econ t=%u metal=%.3f energy=%.3f metal_max=%.0f energy_max=%.0f metal_in=%.3f "
                        "energy_in=%.3f metal_out=%.3f energy_out=%.3f\n", now, w.seat[seat].m, w.seat[seat].e,
                        w.seat[seat].mmax, w.seat[seat].emax, w.seat[seat].mi, w.seat[seat].ei, w.seat[seat].mo,
                        w.seat[seat].eo);
        }
        if (cw_site_trace) {
            int s2;
            for (s2 = 1 + seat * CW_EACH; s2 <= (seat + 1) * CW_EACH; s2++) {
                static uint32_t sig[CW_SLOTS];
                const CUNIT* u = &w.u[s2];
                uint32_t g;
                if (!u->live) continue;
                g = (uint32_t)u->nord * 2654435761u ^ (u->nord ? (uint32_t)u->ord[0].action * 40503u ^
                    (uint32_t)u->ord[0].type * 977u ^ (uint32_t)u->ord[0].frame * 7u : 0u) ^ (uint32_t)(u->built >= 1);
                if (g == sig[s2]) continue;
                sig[s2] = g;
                fprintf(cw_site_trace, "unit t=%u slot=%d type=%s built=%.3f pos=%d,%d nord=%d", now, s2, tname(&w, u->type),
                        u->built, u->pos[0] >> 16, u->pos[2] >> 16, u->nord);
                for (i = 0; i < u->nord && i < 4; i++)
                    fprintf(cw_site_trace, " [a=%d %s %d,%d f=%d]", u->ord[i].action, tname(&w, u->ord[i].type),
                            u->ord[i].pos[0] >> 16, u->ord[i].pos[2] >> 16, u->ord[i].frame);
                fprintf(cw_site_trace, "\n");
            }
        }
        if ((now % SAMPLE_EVERY == 0 || (now < 3000u && now % 300u == 0)) && nsamp < SAMPLES_MAX) {
            int s, ext = 0, units = 0;
            for (s = 1 + seat * CW_EACH; s <= (seat + 1) * CW_EACH; s++)
                if (w.u[s].live) {
                    units++;
                    ext += w.u[s].built >= 1 && L.u[w.u[s].type - 1].extractsmetal > 0;
                }
            samp[nsamp].t = now;
            samp[nsamp].ext = ext;
            samp[nsamp].units = units;
            samp[nsamp].built = (int)w.seat[seat].built;
            samp[nsamp].mi = w.seat[seat].mi;
            samp[nsamp].ei = w.seat[seat].ei;
            samp[nsamp].mo = w.seat[seat].mo;
            samp[nsamp].eo = w.seat[seat].eo;
            samp[nsamp].m = w.seat[seat].m;
            samp[nsamp].e = w.seat[seat].e;
            samp[nsamp].mmax = w.seat[seat].mmax;
            samp[nsamp].emax = w.seat[seat].emax;
            samp[nsamp].mtot = w.seat[seat].mtotal;
            samp[nsamp].etot = w.seat[seat].etotal;
            samp[nsamp].mw = w.seat[seat].mwaste;
            samp[nsamp].ew = w.seat[seat].ewaste;
            nsamp++;
        }
    }
    {
        const double wall = now_s() - t1;
        printf("{\"until\": %u, \"setup_s\": %.3f, \"content_s\": %.3f, \"wall_s\": %.3f, \"ticks_per_s\": %.1f, "
               "\"brain_s\": %.3f, \"know_s\": %.3f, \"world_s\": %.3f, \"decisions\": %d, \"mil_decisions\": %d, "
               "\"refused\": %d, \"mil_refused\": %d, \"fight\": %d, \"values\": %d, \"site_refused\": %u, "
               "\"order_refused\": %u, \"types\": %d,\n \"events\": [", until, t_content - t0, t_content - t0, wall,
               (double)until / wall, t_brain, t_know, t_world, decisions, mil_decisions, refused, mrefused, c.fight_ok,
               c.tv_ok, w.refused_site, w.refused_order, c.n);
        for (i = 0; i < tl.n; i++)
            printf("%s\n  {\"t\": %u, \"ev\": \"%s\", \"slot\": %d, \"type\": \"%s\", \"by\": \"%s\"}", i ? "," : "",
                   tl.ev[i].t, tl.ev[i].kind == CW_EV_START ? "start" : "done", tl.ev[i].slot, tname(&w, tl.ev[i].type),
                   tname(&w, tl.ev[i].by_type));
        printf("],\n \"site_why\": [");
        for (i = 0; i < CW_SITE_WHYS; i++) printf("%s%u", i ? ", " : "", cw_site_why[i]);
        printf("],\n \"names\": [\"None\"");
        for (i = 1; i < c.n; i++) printf(", \"%s\"", tname(&w, i));
        printf("],\n \"defs\": {");
        defs_print(&w, &c, &tl, cw_type_of(&w, unit));
        printf("},\n \"samples\": [");
        for (i = 0; i < nsamp; i++)
            printf("%s\n  {\"t\": %u, \"extractors\": %d, \"units\": %d, \"built\": %d, \"metal_in\": %.3f, "
                   "\"energy_in\": %.3f, \"metal_out\": %.3f, \"energy_out\": %.3f, \"metal\": %.1f, \"energy\": %.1f, "
                   "\"metal_max\": %.0f, \"energy_max\": %.0f, \"metal_total\": %.1f, \"energy_total\": %.1f, "
                   "\"metal_wasted\": %.1f, \"energy_wasted\": %.1f}",
                   i ? "," : "", samp[i].t, samp[i].ext, samp[i].units, samp[i].built, samp[i].mi, samp[i].ei,
                   samp[i].mo, samp[i].eo, samp[i].m, samp[i].e, samp[i].mmax, samp[i].emax, samp[i].mtot, samp[i].etot,
                   samp[i].mw, samp[i].ew);
        printf("]}\n");
    }
    if (log) fclose(log);
    return 0;
}
