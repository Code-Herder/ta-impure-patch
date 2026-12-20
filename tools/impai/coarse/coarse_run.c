/* coarse_run -- a game on the coarse world (coarse_world.h): seats each played by a brain build's seat runner
   (coarse_seat.h, one shared object a build, loaded apart), or a fight between placed groups with no brain, from
   GameTime 0 to an end -- one seat left with units -- or a cap.

     coarse_run --profile FILE --map FILE --player SEAT SO|- NAME X Z LOG|- [--player ...] [--start X Z SEATED]...
                [--until T] [--seed N] [--wind W] [--wind-range LO HI] [--tide T] [--storage M E]
                [--commander-death] [--timeline SEAT] [--income SEAT X]... [--decide S,H] [--decide-observe]
                [--trace FILE]
     coarse_run --profile FILE --map FILE --fight FILE [--until T] [--seed N]

   --map is the map's values in classmap.c's stdin format (coarse.py writes it from the install with classcheck.py's
   readers). A --player's SO is its brain build's shared object, `-` for a seat no brain plays; its LOG takes the
   seam's `impai:` lines in the engine's format. A --fight FILE holds a line a unit, `unit OWNER TYPE X Z TARGET`
   (TARGET the 0-based line of the unit it is ordered to attack, -1 none); the units start finished.
   --income SEAT X multiplies the seat's production in every economy pass by X (CSEAT.income): a handicap for the judge.
   --decide S,H ends a two-seat game once one seat's share of both seats' live value (seat_value) has stood at or above S
   for H ticks, that seat the winner (THE DECISION); --decide-observe plays to the true end and records when each rule
   of the validation grid (DECIDE_GRID) would have fired, for whom and at what wall time.

   Prints one JSON object: the game (seed, end, reason, winner, first contact, each seat's figures), the timeline
   seat's construction timeline and economy samples, the fight's units at the end, and, under "timing", the clocks
   -- everything outside "timing" is a function of the inputs and the seed alone. */
#include <dlfcn.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include "coarse_seat.h"
#include "coarse_world.h"
#include "tagpu_limits.h"
#include "tasim_keys.h"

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

/* ---- the run ----------------------------------------------------------------------------------------------- */

#define EV_MAX       16384
#define SAMPLE_EVERY 1000u
#define SAMPLES_MAX  1024
#define PLAYERS      CW_SEATS
#define BUILDS       4

/* THE EARLY RECORD, the judge of an opening's: each seat's kills by the victim's kind, counted at the death (a death
   with no killing seat counts nowhere), and every EARLY_EVERY ticks each played seat's kills so far, its finished
   extractors, its income and its finished armed mobiles' metal cost; its stores and storage; its extractors, energy
   buildings and factories alive with their frames (as engearly.py counts a recording's); and the ticks so far its
   commander's head order was a reclaim while metal or energy stood at EARLY_FULL of its storage or more -- the
   reclaim the economy wastes */
#define EF_COMMANDER (1u << 18)         /* flags245's commander bit, as coarse_world.c's F245_COMMANDER */
#define EF_BUILDER   (1u << 6)          /* flags241's builder bit, as coarse_world.c's F241_BUILDER     */
#define EARLY_EVERY  300u
#define EARLY_MAX    256
#define EARLY_FULL   0.9
enum { EK_MEX, EK_ENERGY, EK_BUILDER, EK_ARMY, EK_COMMANDER, EK_OTHER, EK_KINDS };
static const char* const EK_NAME[EK_KINDS] = { "mex", "energy", "builder", "army", "commander", "other" };
enum { EA_MEX, EA_ENERGY, EA_FACTORY, EA_KINDS };
static const char* const EA_NAME[EA_KINDS] = { "mex", "energy", "factory" };
typedef struct {
    uint32_t t;
    int kills[EK_KINDS], ext, alive[EA_KINDS];
    double mi, ei, army_m, m, e, mmax, emax;
    uint32_t rec_full;
} EARLY;

static int def_armed(const TASIM_UNITDEF* d)
{
    int k;
    for (k = 0; k < 3 && k < TS_UNIT_WEAPONS; k++)
        if (d->weaponid[k] != TS_NONE && d->weaponid[k] > 0) return 1;
    return 0;
}

static int early_kind(const TASIM_UNITDEF* d)
{
    if (d->flags245 & EF_COMMANDER) return EK_COMMANDER;
    if (d->bmcode == 1) return def_armed(d) ? EK_ARMY : EK_BUILDER;
    if (d->extractsmetal > 0) return EK_MEX;
    /* a solar collector makes its energy as a negative energyuse, and a metal maker is the economy's too */
    if (d->energymake > 0 || d->energyuse < 0 || d->windgenerator > 0 || d->tidalgenerator > 0 || d->makesmetal)
        return EK_ENERGY;
    return EK_OTHER;
}

typedef struct { uint32_t t; int kind, slot, type, by_type; } EVENT;
typedef struct { EVENT ev[EV_MAX]; int n; int seat; const CWORLD* w; int kills[CW_SEATS][EK_KINDS]; FILE* trace; } TIMELINE;

/* THE WORLD'S TRACE (--trace FILE), what tools/impai/coarse/trace.py reads beside the seats' brain trace and makes of
   a recording the same way: each unit's birth (a frame started, or a unit placed), its frame's finish and its death,
   with its point, and
   every TRACE_EVERY ticks each played seat's stores, storage, incomes and its commander's point (-1 none):
       b T SEAT SLOT TYPE X Z
       f T SEAT SLOT TYPE
       d T SEAT SLOT TYPE X Z KILLER_SEAT
       p T SEAT M E MMAX EMAX MI EI CX CZ
   and every TRACE_MOVE ticks each unit of a played seat that moved since its last line:
       u T SEAT SLOT X Z */
#define TRACE_EVERY 30u
#define TRACE_MOVE  60u
static const char* tname(const CWORLD* w, int type);

static void on_event(void* ctx, int kind, uint32_t t, int seat, int slot, int type, int by)
{
    TIMELINE* tl = (TIMELINE*)ctx;
    if (kind == CW_EV_DEAD && getenv("COARSE_DEATHS"))
        fprintf(stderr, "death t=%u seat=%d slot=%d type=%s by=%d at=%d,%d built=%.2f\n", t, seat, slot,
                type >= 1 && type <= tl->w->L->nu ? tl->w->L->u[type - 1].unitname : "-", by,
                tl->w->u[slot].pos[0] >> 16, tl->w->u[slot].pos[2] >> 16, tl->w->u[slot].built);
    if (tl->trace) {
        const CUNIT* u = &tl->w->u[slot];
        if (kind == CW_EV_DONE)
            fprintf(tl->trace, "f %u %d %d %s\n", t, seat, slot, tname(tl->w, type));
        else if (kind == CW_EV_START)
            fprintf(tl->trace, "b %u %d %d %s %d %d\n", t, seat, slot, tname(tl->w, type), u->pos[0] >> 16,
                    u->pos[2] >> 16);
        else
            fprintf(tl->trace, "d %u %d %d %s %d %d %d\n", t, seat, slot, tname(tl->w, type), u->pos[0] >> 16,
                    u->pos[2] >> 16, by < 0 ? -by - 1 : -1);
    }
    if (kind == CW_EV_DEAD && by < 0 && -by - 1 < CW_SEATS && -by - 1 != seat && type >= 1 && type <= tl->w->L->nu)
        tl->kills[-by - 1][early_kind(&tl->w->L->u[type - 1])]++;
    if (seat != tl->seat || tl->n >= EV_MAX) return;
    tl->ev[tl->n].t = t;
    tl->ev[tl->n].kind = kind;
    tl->ev[tl->n].slot = slot;
    tl->ev[tl->n].type = type;
    tl->ev[tl->n].by_type = by < 0 ? by : by > 0 && by < CW_SLOTS ? tl->w->u[by].type : 0;
    tl->n++;
}

static const char* tname(const CWORLD* w, int type)
{
    return type >= 1 && type <= w->L->nu ? w->L->u[type - 1].unitname : "-";
}

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + ts.tv_nsec * 1e-9;
}

typedef struct {
    int         seat;
    const char* so;
    const char* unit;
    int         x, z;
    const char* logpath;
    FILE*       log;
    int         build;      /* index in the builds, -1 no brain */
    void*       st;
} PLAYER;

typedef struct {
    const char*   so;
    void*         dl;
    const CS_API* api;
    void*         content;
} BUILD;

/* a brain build's shared object, loaded on its own (RTLD_LOCAL: none of its symbols is seen by another), its
   interface's sizes checked against the driver's worldq.h */
static int build_load(BUILD* b, const CS_HOST* host, const WORLDQ* q)
{
    CS_ENTRY entry;
    if (!(b->dl = dlopen(b->so, RTLD_NOW | RTLD_LOCAL))) {
        fprintf(stderr, "coarse_run: %s: %s\n", b->so, dlerror());
        return -1;
    }
    if (!(entry = (CS_ENTRY)dlsym(b->dl, CS_ENTRY_NAME)) || !(b->api = entry())) {
        fprintf(stderr, "coarse_run: %s: no %s\n", b->so, CS_ENTRY_NAME);
        return -1;
    }
    if (b->api->abi != COARSE_SEAT_ABI || b->api->worldq_ops != sizeof(WORLDQ_OPS) || b->api->wq_cmd != sizeof(WQ_CMD) ||
        b->api->wq_unit != sizeof(WQ_UNIT) || b->api->wq_obs != sizeof(WQ_OBS)) {
        fprintf(stderr, "coarse_run: %s: its interface is not the driver's (abi %d, worldq sizes differ)\n", b->so,
                b->api->abi);
        return -1;
    }
    if (!(b->content = b->api->content_new(host, q))) {
        fprintf(stderr, "coarse_run: %s: the content could not be built\n", b->so);
        return -1;
    }
    return 0;
}

static int usage(void)
{
    fprintf(stderr, "usage: coarse_run --profile FILE --map FILE (--player SEAT SO|- NAME X Z LOG|-)... | --fight FILE "
                    "[--start X Z SEATED]... [--until T] [--seed N] [--wind W] [--wind-range LO HI] [--tide T] "
                    "[--storage M E] [--commander-death] [--timeline SEAT] [--income SEAT X]... [--decide S,H] "
                    "[--decide-observe] [--trace FILE]\n");
    return 2;
}

typedef struct { int owner, type, target; int32_t x, z; int slot; } FUNIT;

/* COARSE_ARMY=N: every N ticks, a line a seat to stderr -- its mobile armed units, how far they stand from their
   own start and the enemy's (px, median), their head orders by action, and the structures it holds -- the
   evidence for a game that does not end */
static void army_trace(const CWORLD* w, const PLAYER* pl, int np)
{
    int i, j;
    for (i = 0; i < np; i++) {
        const int seat = pl[i].seat;
        int s, n = 0, nb = 0, act[CA_COUNT] = { 0 };
        static double dn[CW_EACH], de[CW_EACH];
        const PLAYER* en = NULL;
        for (j = 0; j < np; j++)
            if (pl[j].seat != seat) en = &pl[j];
        for (s = 1 + seat * CW_EACH; s <= w->top[seat]; s++) {
            const CUNIT* u = &w->u[s];
            const TASIM_UNITDEF* d;
            double x, z;
            if (!u->live || u->built < 1 || !(d = &w->L->u[u->type - 1])) continue;
            if (d->bmcode != 1) { nb++; continue; }
            if (d->weaponid[0] == TS_NONE || (d->flags241 & (1u << 6))) continue;
            x = (u->pos[0] >> 16);
            z = (u->pos[2] >> 16);
            dn[n] = hypot(x - pl[i].x, z - pl[i].z);
            de[n] = en ? hypot(x - en->x, z - en->z) : 0;
            act[u->nord ? u->ord[0].action : 0]++;
            n++;
        }
        {
            int a2, b2;
            for (a2 = 1; a2 < n; a2++)
                for (b2 = a2; b2 > 0 && dn[b2 - 1] > dn[b2]; b2--) { double t = dn[b2]; dn[b2] = dn[b2 - 1]; dn[b2 - 1] = t; }
            for (a2 = 1; a2 < n; a2++)
                for (b2 = a2; b2 > 0 && de[b2 - 1] > de[b2]; b2--) { double t = de[b2]; de[b2] = de[b2 - 1]; de[b2 - 1] = t; }
        }
        fprintf(stderr, "army t=%u seat=%d armed=%d home=%.0f enemy=%.0f nearest_enemy=%.0f orders: none=%d move=%d "
                "attack=%d guard=%d patrol=%d park=%d stop=%d dgun=%d buildings=%d m=%.0f e=%.0f\n", w->gametime, seat, n,
                n ? dn[n / 2] : 0, n ? de[n / 2] : 0, n ? de[0] : 0, act[0], act[CA_MOVE], act[CA_ATTACK], act[CA_GUARD],
                act[CA_PATROL], act[CA_PARK], act[CA_STOP], act[CA_ATTACKSPECIAL], nb, w->seat[seat].m, w->seat[seat].e);
    }
}

/* THE VALUE SERIES: every VALUE_EVERY ticks, each played seat's live value -- every unit's buildcostmetal +
   buildcostenergy / VALUE_R, times its hp share and build fraction (cw_unit_frac) --, the army and the economy
   together: versus reads the seats' shares of it from the same position in the two games of a pair */
#define VALUE_EVERY 3000
#define VALUE_MAX   64
#define VALUE_R     60.0
static double seat_value(const CWORLD* w, int seat)
{
    double v = 0;
    int s;
    for (s = 1 + seat * CW_EACH; s <= w->top[seat]; s++) {
        const TASIM_UNITDEF* d;
        if (!w->u[s].live || !(d = &w->L->u[w->u[s].type - 1])) continue;
        v += (d->buildcostmetal + d->buildcostenergy / VALUE_R) * cw_unit_frac(w, s);
    }
    return v;
}

/* THE DECISION: a game whose outcome the value already shows is ended where it shows it, so a batch does not spend
   its wall on armies that grind to the cap. The rule's two seats are the played ones (or the two that stand, when no
   two are played); the share is read every DECIDE_EVERY ticks, so a lead "held H ticks" is one seen at every reading
   from the first at or above S to one H ticks later. One seat at most leads, since every S is above one half. */
#define DECIDE_EVERY 30
typedef struct {
    double   s;
    unsigned h;
    int      lead;              /* the seat at or above s since `since`, -1 none */
    unsigned since;
    unsigned fired;             /* the GameTime the rule held, 0 not yet */
    int      seat;
    double   wall;              /* the game's wall seconds at that time */
} DECIDE;
static const double   DECIDE_S[] = { 0.60, 0.65, 0.70, 0.75, 0.80, 0.85, 0.90 };
static const unsigned DECIDE_H[] = { 900, 1800, 3600, 6000, 9000, 15000 };
#define DECIDE_GRID ((int)(sizeof DECIDE_S / sizeof *DECIDE_S * (sizeof DECIDE_H / sizeof *DECIDE_H)))

static void decide_step(DECIDE* r, double share_a, int seat_a, int seat_b, unsigned now, double wall)
{
    const int lead = share_a >= r->s ? seat_a : 1 - share_a >= r->s ? seat_b : -1;
    if (r->fired) return;
    if (lead != r->lead) {
        r->lead = lead;
        r->since = now;
    }
    if (lead >= 0 && now - r->since >= r->h) {
        r->fired = now;
        r->seat = lead;
        r->wall = wall;
    }
}

/* COARSE_BUILDERS=N: each mobile builder of every played seat every N ticks, its head order, the order's type and
   target, and the target's build fraction and health share -- the table the engine's recordings give by their order
   lists, for comparing what the two worlds' constructors do */
static void builders_trace(const CWORLD* w, const PLAYER* pl, int np)
{
    static const char* const ACT[CA_COUNT] = { "idle", "move", "attack", "build", "vbuild", "factory", "reclaim",
                                               "vreclaim", "resurrect", "guard", "patrol", "stop", "park", "on",
                                               "off", "repair", "dgun" };
    int i, s;
    for (i = 0; i < np; i++)
        for (s = 1 + pl[i].seat * CW_EACH; s <= w->top[pl[i].seat]; s++) {
            const CUNIT* u = &w->u[s];
            const CORDER* o = u->nord ? &u->ord[0] : NULL;
            const CUNIT* t = o && o->target != WQ_NONE && o->target < CW_SLOTS ? &w->u[o->target] : NULL;
            const TASIM_UNITDEF* d;
            if (!u->live || u->built < 1 || !(d = &w->L->u[u->type - 1]) || d->bmcode != 1 || !(d->flags241 & (1u << 6)))
                continue;
            fprintf(stderr, "builder t=%u seat=%d slot=%d %s pos=%d,%d hp=%.0f act=%s type=%s target=%d %s built=%.2f "
                    "health=%.2f n=%d at=%d,%d\n", w->gametime, pl[i].seat, s, tname(w, u->type), u->pos[0] >> 16, u->pos[2] >> 16,
                    u->hp, ACT[o ? o->action : 0], o && o->type ? tname(w, o->type) : "-", t ? (int)o->target : -1,
                    t && t->live ? tname(w, t->type) : "-", t && t->live ? t->built : 0,
                    t && t->live && w->L->u[t->type - 1].maxdamage ? t->hp / w->L->u[t->type - 1].maxdamage : 0, u->nord,
                    o ? o->pos[0] >> 16 : 0, o ? o->pos[2] >> 16 : 0);
        }
}

int main(int argc, char** argv)
{
    static TASIM_INSTALL L;
    static MAPDATA md;
    static CWORLD w;
    static TIMELINE tl;
    static PLAYER pl[PLAYERS];
    static BUILD bl[BUILDS];
    static FUNIT fu[4096];
    static CS_STATS mil[PLAYERS];
    TASIM_PROFILE prof;
    TASIM_LOAD_IN lin;
    const char *profile = NULL, *mapfile = NULL, *fightfile = NULL, *tracepath = NULL;
    int np = 0, nb = 0, nfu = 0, i, k, nstart = 0, cdeath = 0, tseat = -1, wlo = 0, whi = 0, winner = -1, ninc = 0;
    int inc_seat[CW_SEATS];
    double inc_x[CW_SEATS];
    unsigned until = 12000, end = 0;
    unsigned long long seed = 0;
    float wind = 0, tide = 0, sm = 1000, se = 1000;
    WQ_START starts[CW_STARTS];
    char why[256];
    double t0, t1, t_world = 0, wall;
    struct { unsigned t; int ext, units, built; double mi, ei, mo, eo, m, e, mmax, emax, mtot, etot, mw, ew; }* samp;
    int nsamp = 0;
    static double val[VALUE_MAX][PLAYERS];
    int nval = 0;
    static EARLY early[EARLY_MAX][PLAYERS];
    int nearly = 0;
    uint32_t rec_full[PLAYERS] = { 0 };
    const char* reason = "cap";
    DECIDE rule = { 0, 0, -1, 0, 0, -1, 0 }, grid[DECIDE_GRID];
    int deciding = 0, observing = 0, dseat[2] = { -1, -1 };
    const unsigned army_every = getenv("COARSE_ARMY") ? (unsigned)atoi(getenv("COARSE_ARMY")) : 0;
    const unsigned fight_every = getenv("COARSE_FIGHT") ? (unsigned)atoi(getenv("COARSE_FIGHT")) : 0;
    const unsigned builders_every = getenv("COARSE_BUILDERS") ? (unsigned)atoi(getenv("COARSE_BUILDERS")) : 0;
    CS_HOST host;

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--profile") && i + 1 < argc) profile = argv[++i];
        else if (!strcmp(argv[i], "--map") && i + 1 < argc) mapfile = argv[++i];
        else if (!strcmp(argv[i], "--player") && i + 6 < argc && np < PLAYERS) {
            PLAYER* p = &pl[np++];
            p->seat = atoi(argv[++i]);
            p->so = argv[++i];
            p->unit = argv[++i];
            p->x = atoi(argv[++i]);
            p->z = atoi(argv[++i]);
            p->logpath = argv[++i];
            p->build = -1;
            if (p->seat < 0 || p->seat >= CW_SEATS) return usage();
        } else if (!strcmp(argv[i], "--fight") && i + 1 < argc) fightfile = argv[++i];
        else if (!strcmp(argv[i], "--start") && i + 3 < argc && nstart < CW_STARTS) {
            starts[nstart].x = atoi(argv[++i]);
            starts[nstart].z = atoi(argv[++i]);
            starts[nstart].seated = atoi(argv[++i]);
            starts[nstart].index = nstart;
            nstart++;
        } else if (!strcmp(argv[i], "--until") && i + 1 < argc) until = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--seed") && i + 1 < argc) seed = strtoull(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--wind") && i + 1 < argc) wind = (float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--wind-range") && i + 2 < argc) { wlo = atoi(argv[++i]); whi = atoi(argv[++i]); }
        else if (!strcmp(argv[i], "--tide") && i + 1 < argc) tide = (float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--storage") && i + 2 < argc) { sm = (float)atof(argv[++i]); se = (float)atof(argv[++i]); }
        else if (!strcmp(argv[i], "--commander-death")) cdeath = 1;
        else if (!strcmp(argv[i], "--timeline") && i + 1 < argc) tseat = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--income") && i + 2 < argc && ninc < CW_SEATS) {
            inc_seat[ninc] = atoi(argv[++i]);
            inc_x[ninc++] = atof(argv[++i]);
            if (inc_seat[ninc - 1] < 0 || inc_seat[ninc - 1] >= CW_SEATS || !(inc_x[ninc - 1] >= 0)) return usage();
        } else if (!strcmp(argv[i], "--decide") && i + 1 < argc) {
            if (sscanf(argv[++i], "%lf,%u", &rule.s, &rule.h) != 2 || !(rule.s > 0.5 && rule.s <= 1)) return usage();
            deciding = 1;
        } else if (!strcmp(argv[i], "--decide-observe")) observing = 1;
        else if (!strcmp(argv[i], "--trace") && i + 1 < argc) tracepath = argv[++i];
        else return usage();
    }
    if (!profile || !mapfile || (!np && !fightfile)) return usage();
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
    if (builders_every) w.trace = stderr;
    w.trace_kills = getenv("COARSE_DEATHS") != NULL;
    cw_seed(&w, seed, wlo, whi);
    w.commander_death = cdeath;
    for (i = 0; i < ninc; i++) w.seat[inc_seat[i]].income = inc_x[i];
    memcpy(w.start, starts, sizeof starts);
    w.nstart = nstart;
    tl.seat = tseat >= 0 ? tseat : np ? pl[0].seat : 0;
    tl.w = &w;
    w.ev = on_event;
    w.ev_ctx = &tl;
    if (tracepath && !(tl.trace = fopen(tracepath, "w"))) {
        fprintf(stderr, "coarse_run: %s: cannot write\n", tracepath);
        return 2;
    }
    host.L = &L;
    host.map = &md.m;
    host.cm = &md.cm;
    /* each distinct shared object once: two seats of one build share its content, as the engine's seats share the
       level's tables, and nothing else */
    for (i = 0; i < np; i++) {
        if (!strcmp(pl[i].so, "-")) continue;
        for (k = 0; k < nb && strcmp(bl[k].so, pl[i].so); k++) {}
        if (k == nb) {
            WORLDQ q0;
            if (nb >= BUILDS) return usage();
            bl[nb].so = pl[i].so;
            cw_open(&w, &q0, pl[i].seat);
            if (build_load(&bl[nb], &host, &q0) < 0) return 2;
            nb++;
        }
        pl[i].build = k;
    }
    for (i = 0; i < np; i++) {
        const int t = cw_type_of(&w, pl[i].unit);
        if (!t || !cw_spawn(&w, pl[i].seat, t, pl[i].x, pl[i].z, 1)) {
            fprintf(stderr, "coarse_run: no unit %s\n", pl[i].unit);
            return 2;
        }
        w.seat[pl[i].seat].bm = w.seat[pl[i].seat].mmax = w.seat[pl[i].seat].m = sm;
        w.seat[pl[i].seat].be = w.seat[pl[i].seat].emax = w.seat[pl[i].seat].e = se;
        pl[i].log = strcmp(pl[i].logpath, "-") ? fopen(pl[i].logpath, "w") : NULL;
        if (pl[i].build >= 0 &&
            !(pl[i].st = bl[pl[i].build].api->seat_new(bl[pl[i].build].content, pl[i].seat, pl[i].log)))
            return 2;
    }
    if (fightfile) {
        FILE* f = fopen(fightfile, "r");
        char line[512], name[64];
        if (!f) return usage();
        while (fgets(line, sizeof line, f) && nfu < 4096) {
            FUNIT* u = &fu[nfu];
            if (sscanf(line, "unit %d %63s %d %d %d", &u->owner, name, &u->x, &u->z, &u->target) != 5) continue;
            if (!(u->type = cw_type_of(&w, name)) || !(u->slot = cw_spawn(&w, u->owner, u->type, u->x, u->z, 1))) {
                fprintf(stderr, "coarse_run: no unit %s\n", name);
                return 2;
            }
            nfu++;
        }
        fclose(f);
        for (i = 0; i < nfu; i++)
            if (fu[i].target >= 0 && fu[i].target < nfu) cw_order_attack(&w, fu[i].slot, fu[i].slot ? fu[fu[i].target].slot : 0);
        /* the fight's seats have no commander, so no base storage: their shots are not charged */
        w.free_shots = 1;
    }
    if (getenv("COARSE_WEAPONS")) {
        /* COARSE_WEAPONS=NAME,...: each type's weapons as the fight reads them, to stderr */
        char names[1024], *tok;
        snprintf(names, sizeof names, "%s", getenv("COARSE_WEAPONS"));
        for (tok = strtok(names, ","); tok; tok = strtok(NULL, ",")) {
            const int t = cw_type_of(&w, tok);
            const TASIM_UNITDEF* d = t ? &L.u[t - 1] : NULL;
            if (!d) continue;
            fprintf(stderr, "%s: cat=[%s] waterline=%u class=%s maxdamage=%u speed=%.2f foot=%dx%d sight=%u flags245=%x\n", tok, d->category, d->waterline, d->movementclass, d->maxdamage,
                    d->maxvelocity / 65536.0, d->footx, d->footz, d->sightdistance, d->flags245);
            for (k = 0; k < TS_UNIT_WEAPONS; k++) {
                const TASIM_WEAPONDEF* wd = d->weaponid[k] > 0 && d->weaponid[k] < TS_WEAPON_IDS ? L.ids[d->weaponid[k]] : NULL;
                if (!wd) continue;
                fprintf(stderr, "  w%d %s range=%d reload=%u srl=%u dmg=%u burst=%u acc=%u spray=%u aoe=%u edge=%.2f vel=%.1f "
                        "flags=%x eps=%.0f\n", k, wd->section, wd->range, wd->reloadtime,
                        k < 3 ? L.srl[(size_t)(t - 1) * 3 + k] : 0, wd->damage, wd->burst, wd->accuracy, wd->sprayangle,
                        wd->areaofeffect, wd->edgeeffectiveness, wd->weaponvelocity / 65536.0, wd->flags, wd->energypershot);
            }
        }
    }
    if (tl.trace)
        for (k = 1; k < CW_SLOTS; k++)
            if (w.u[k].live)
                fprintf(tl.trace, "b 0 %d %d %s %d %d\n", w.u[k].owner, k, tname(&w, w.u[k].type), w.u[k].pos[0] >> 16,
                        w.u[k].pos[2] >> 16);
    samp = calloc(SAMPLES_MAX, sizeof *samp);
    if (!samp) return 2;
    {
        int played = 0, nd = 0, a, b;
        for (i = 0; i < np; i++) played += pl[i].build >= 0;
        for (i = 0; i < np && nd < 2; i++)
            if (played == 2 ? pl[i].build >= 0 : np == 2) dseat[nd++] = pl[i].seat;
        if (nd < 2) deciding = observing = 0;
        for (a = 0, k = 0; a < (int)(sizeof DECIDE_S / sizeof *DECIDE_S); a++)
            for (b = 0; b < (int)(sizeof DECIDE_H / sizeof *DECIDE_H); b++, k++) {
                DECIDE g = { DECIDE_S[a], DECIDE_H[b], -1, 0, 0, -1, 0 };
                grid[k] = g;
            }
    }

    t1 = now_s();
    while (w.gametime < until) {
        unsigned now;
        int left = 0, last = -1;
        double a = now_s();
        cw_tick(&w);
        t_world += now_s() - a;
        now = w.gametime;
        if (now % VALUE_EVERY == 0 && nval < VALUE_MAX) {
            for (i = 0; i < np; i++) val[nval][i] = seat_value(&w, pl[i].seat);
            nval++;
        }
        for (i = 0; i < np; i++) {
            const CSEAT* c = &w.seat[pl[i].seat];
            int s;
            if (pl[i].build < 0 || !(c->m >= EARLY_FULL * c->mmax || c->e >= EARLY_FULL * c->emax)) continue;
            for (s = 1 + pl[i].seat * CW_EACH; s <= w.top[pl[i].seat]; s++)
                if (w.u[s].live && w.u[s].built >= 1 && (L.u[w.u[s].type - 1].flags245 & EF_COMMANDER) && w.u[s].nord &&
                    (w.u[s].ord[0].action == CA_RECLAIM || w.u[s].ord[0].action == CA_VTOL_RECLAIM))
                    rec_full[i]++;
        }
        if (now % EARLY_EVERY == 0 && nearly < EARLY_MAX) {
            for (i = 0; i < np; i++) {
                EARLY* r = &early[nearly][i];
                const int seat = pl[i].seat;
                int s;
                r->t = now;
                memcpy(r->kills, tl.kills[seat], sizeof r->kills);
                r->mi = w.seat[seat].mi;
                r->ei = w.seat[seat].ei;
                r->m = w.seat[seat].m;
                r->e = w.seat[seat].e;
                r->mmax = w.seat[seat].mmax;
                r->emax = w.seat[seat].emax;
                r->rec_full = rec_full[i];
                for (s = 1 + seat * CW_EACH; s <= w.top[seat]; s++) {
                    const TASIM_UNITDEF* d;
                    int k;
                    if (!w.u[s].live) continue;
                    d = &L.u[w.u[s].type - 1];
                    k = early_kind(d);
                    if (k == EK_MEX) r->alive[EA_MEX]++;
                    else if (k == EK_ENERGY) r->alive[EA_ENERGY]++;
                    else if (d->bmcode != 1 && (d->flags241 & EF_BUILDER)) r->alive[EA_FACTORY]++;
                    if (w.u[s].built < 1) continue;
                    r->ext += d->extractsmetal > 0 && d->bmcode != 1;
                    if (k == EK_ARMY) r->army_m += d->buildcostmetal;
                }
            }
            nearly++;
        }
        /* the seats' turns in the --player order: MEASURED 2026-11-20, reversing it on every other tick plays 96 mirror
           games byte for byte the same, so which seat goes first does not reach the game */
        for (i = 0; i < np; i++)
            if (pl[i].build >= 0 && w.seat[pl[i].seat].alive) {
                WORLDQ q;
                cw_open(&w, &q, pl[i].seat);
                bl[pl[i].build].api->seat_turn(pl[i].st, &q, now);
            }
        for (i = 0; i < np; i++)
            if (pl[i].log && now % 1800u == (7u * (unsigned)pl[i].seat) % 15u)
                fprintf(pl[i].log, "impai: pulse seat=%d t=%u built=%u metal=%.0f energy=%.0f\n", pl[i].seat, now,
                        w.seat[pl[i].seat].built, w.seat[pl[i].seat].mtotal, w.seat[pl[i].seat].etotal);
        if (cw_pass_due(&w)) cw_pass(&w);
        if (tl.trace && now % TRACE_EVERY == 0)
            for (i = 0; i < np; i++) {
                const int seat = pl[i].seat;
                const CSEAT* c = &w.seat[seat];
                int s, cx = -1, cz = -1;
                if (pl[i].build < 0) continue;
                for (s = 1 + seat * CW_EACH; s <= w.top[seat]; s++)
                    if (w.u[s].live && (L.u[w.u[s].type - 1].flags245 & EF_COMMANDER)) {
                        cx = w.u[s].pos[0] >> 16;
                        cz = w.u[s].pos[2] >> 16;
                        break;
                    }
                fprintf(tl.trace, "p %u %d %.1f %.1f %.0f %.0f %.3f %.3f %d %d\n", now, seat, c->m, c->e, c->mmax,
                        c->emax, c->mi, c->ei, cx, cz);
            }
        if (tl.trace && now % TRACE_MOVE == 0)
            for (i = 0; i < np; i++) {
                static int32_t was[CW_SLOTS][2];
                const int seat = pl[i].seat;
                int s;
                if (pl[i].build < 0) continue;
                for (s = 1 + seat * CW_EACH; s <= w.top[seat]; s++) {
                    const int x = w.u[s].pos[0] >> 16, z = w.u[s].pos[2] >> 16;
                    if (!w.u[s].live || (x == was[s][0] && z == was[s][1])) continue;
                    was[s][0] = x;
                    was[s][1] = z;
                    fprintf(tl.trace, "u %u %d %d %d %d\n", now, seat, s, x, z);
                }
            }
        if ((now % SAMPLE_EVERY == 0 || (now < 3000u && now % 300u == 0)) && nsamp < SAMPLES_MAX) {
            const int seat = tl.seat;
            int s, ext = 0, units = 0;
            for (s = 1 + seat * CW_EACH; s <= w.top[seat]; s++)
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
        if (army_every && now % army_every == 0) army_trace(&w, pl, np);
        if (builders_every && now % builders_every == 0) builders_trace(&w, pl, np);
        if (fight_every && now % fight_every == 0)       /* COARSE_FIGHT=N: each fight unit every N ticks */
            for (i = 0; i < nfu; i++)
                fprintf(stderr, "fight t=%u u%d owner=%d %s live=%d pos=%d,%d hp=%.0f head=%d heading=%u speed=%.2f\n",
                        now, i, fu[i].owner, tname(&w, fu[i].type), w.u[fu[i].slot].live, w.u[fu[i].slot].pos[0] >> 16,
                        w.u[fu[i].slot].pos[2] >> 16, w.u[fu[i].slot].hp,
                        w.u[fu[i].slot].nord ? w.u[fu[i].slot].ord[0].action : 0, w.u[fu[i].slot].heading,
                        w.u[fu[i].slot].speed);
        /* THE END: of the seats that started, one left with units wins (its last enemy's commander death named when
           that took the units); none left is a draw */
        for (k = 0; k < CW_SEATS; k++)
            if (w.seat[k].alive) { left++; last = k; }
        if (left <= 1 && (np >= 2 || fightfile)) {
            int fell = 0;
            for (k = 0; k < CW_SEATS; k++)
                if (k != last && w.seat[k].commander_fell == now) fell = 1;
            end = now;
            winner = left ? last : -1;
            reason = !left ? "none left" : fell ? "commander death" : "no units";
            break;
        }
        if ((deciding || observing) && now % DECIDE_EVERY == 0) {
            const double va = seat_value(&w, dseat[0]), vb = seat_value(&w, dseat[1]);
            const double share = va + vb > 0 ? va / (va + vb) : 0.5, el = now_s() - t1;
            for (i = 0; observing && i < DECIDE_GRID; i++) decide_step(&grid[i], share, dseat[0], dseat[1], now, el);
            if (deciding) {
                decide_step(&rule, share, dseat[0], dseat[1], now, el);
                if (rule.fired) {
                    end = now;
                    winner = rule.seat;
                    reason = "decided";
                    break;
                }
            }
        }
    }
    wall = now_s() - t1;
    if (end) snprintf(why, sizeof why, "%u", end);
    else snprintf(why, sizeof why, "null");
    printf("{\"game\": {\"seed\": %llu, \"until\": %u, \"ticks\": %u, \"end\": %s, \"reason\": \"%s\", \"winner\": %d, "
           "\"first_contact\": %u, \"commander_death\": %d, \"plans\": %u, \"plan_nodes\": %u, ",
           seed, until, w.gametime, why, reason, winner, w.first_contact, cdeath, w.plans,
           w.plan_nodes);
    if (deciding) printf("\"decide\": [%.4f, %u], \"decided\": %u, ", rule.s, rule.h, rule.fired);
    if (observing) {
        printf("\"decide_observed\": [");
        for (i = 0; i < DECIDE_GRID; i++)
            printf("%s[%.2f, %u, %u, %d, %.3f]", i ? ", " : "", grid[i].s, grid[i].h, grid[i].fired, grid[i].seat,
                   grid[i].wall);
        printf("], ");
    }
    printf("\"seats\": {");
    for (k = 0, i = 0; k < CW_SEATS; k++) {
        const CSEAT* z = &w.seat[k];
        if (!z->built && !z->alive && !z->lost) continue;
        printf("%s\n  \"%d\": {\"alive\": %u, \"built\": %u, \"lost\": %u, \"killed\": %u, \"lost_m\": %.0f, "
               "\"killed_m\": %.0f, \"shots\": %u, \"hits\": %u, \"metal_total\": %.0f, \"energy_total\": %.0f}",
               i++ ? "," : "", k, z->alive, z->built, z->lost, z->killed, z->lost_m, z->killed_m, z->shots, z->hits,
               z->mtotal, z->etotal);
    }
    printf("}},\n \"timing\": {\"setup_s\": %.3f, \"wall_s\": %.3f, \"ticks_per_s\": %.1f, \"world_s\": %.3f",
           t1 - t0, wall, w.gametime / (wall > 0 ? wall : 1e-9), t_world);
    for (i = 0; i < np; i++)
        if (pl[i].build >= 0) {
            CS_STATS st;
            bl[pl[i].build].api->seat_stats(pl[i].st, &st);
            printf(", \"seat%d\": {\"brain_s\": %.3f, \"know_s\": %.3f, \"decisions\": %d, \"mil_decisions\": %d, "
                   "\"refused\": %d, \"mil_refused\": %d}", pl[i].seat, st.brain_s, st.know_s, st.decisions,
                   st.mil_decisions, st.refused, st.mil_refused);
            mil[i] = st;
        }
    printf("},\n \"military\": {");
    for (i = 0, k = 0; i < np; i++)
        if (pl[i].build >= 0)
            printf("%s\"%d\": {\"attacks\": %d, \"raids\": %d, \"scouts\": %d, \"retreats\": %d, \"dguns\": %d}",
                   k++ ? ", " : "", pl[i].seat, mil[i].attacks, mil[i].raids, mil[i].scouts, mil[i].retreats,
                   mil[i].dguns);
    printf("},\n \"site_refused\": %u, \"order_refused\": %u, \"reach_abandon\": %u, \"types\": %d,\n \"events\": [",
           w.refused_site, w.refused_order, w.reach_abandon, L.nu + 1);
    for (i = 0; i < tl.n; i++)
        printf("%s\n  {\"t\": %u, \"ev\": \"%s\", \"slot\": %d, \"type\": \"%s\", \"by\": \"%s\"}", i ? "," : "",
               tl.ev[i].t, tl.ev[i].kind == CW_EV_START ? "start" : tl.ev[i].kind == CW_EV_DONE ? "done" : "dead",
               tl.ev[i].slot, tname(&w, tl.ev[i].type),
               tl.ev[i].by_type < 0 ? (-tl.ev[i].by_type - 1 < CW_SEATS ? "seat" : "-") : tname(&w, tl.ev[i].by_type));
    printf("],\n \"site_why\": [");
    for (i = 0; i < CW_SITE_WHYS; i++) printf("%s%u", i ? ", " : "", cw_site_why[i]);
    printf("],\n \"names\": [\"None\"");
    for (i = 1; i <= L.nu; i++) printf(", \"%s\"", tname(&w, i));
    printf("],\n \"defs\": {");
    {
        /* the types the timeline names: cost, the brain's category, mobile, armed and the energy it makes a pass at
           the map's mean wind -- the figures coarse.py's duo reads (from the timeline seat's build) */
        uint8_t* seen = (uint8_t*)calloc((size_t)L.nu + 1, 1);
        const BUILD* b = NULL;
        int first = 1;
        for (i = 0; i < np; i++)
            if (pl[i].seat == tl.seat && pl[i].build >= 0) b = &bl[pl[i].build];
        for (i = 0; i < np; i++)
            if (pl[i].seat == tl.seat) seen[cw_type_of(&w, pl[i].unit)] = 1;
        for (i = 0; i < tl.n; i++) {
            if (tl.ev[i].type > 0 && tl.ev[i].type <= L.nu) seen[tl.ev[i].type] = 1;
            if (tl.ev[i].kind != CW_EV_DEAD && tl.ev[i].by_type > 0 && tl.ev[i].by_type <= L.nu)
                seen[tl.ev[i].by_type] = 1;
        }
        for (i = 1; seen && i <= L.nu; i++) {
            const TASIM_UNITDEF* d = &L.u[i - 1];
            CS_TYPE ty = { -1, 0 };
            if (!seen[i]) continue;
            if (b) b->api->type_of(b->content, i, &ty);
            printf("%s\n  \"%s\": {\"m\": %.1f, \"e\": %.1f, \"cat\": %d, \"mobile\": %d, \"armed\": %d, \"egain\": %.2f}",
                   first ? "" : ",", tname(&w, i), d->buildcostmetal, d->buildcostenergy, ty.cat, d->bmcode == 1,
                   ty.armed, d->energymake + d->windgenerator * w.wind_mean + d->tidalgenerator * w.tide -
                                 (d->energyuse > 0 ? 0 : d->energyuse));
            first = 0;
        }
        free(seen);
    }
    printf("},\n \"samples\": [");
    for (i = 0; i < nsamp; i++)
        printf("%s\n  {\"t\": %u, \"extractors\": %d, \"units\": %d, \"built\": %d, \"metal_in\": %.3f, "
               "\"energy_in\": %.3f, \"metal_out\": %.3f, \"energy_out\": %.3f, \"metal\": %.1f, \"energy\": %.1f, "
               "\"metal_max\": %.0f, \"energy_max\": %.0f, \"metal_total\": %.1f, \"energy_total\": %.1f, "
               "\"metal_wasted\": %.1f, \"energy_wasted\": %.1f}",
               i ? "," : "", samp[i].t, samp[i].ext, samp[i].units, samp[i].built, samp[i].mi, samp[i].ei,
               samp[i].mo, samp[i].eo, samp[i].m, samp[i].e, samp[i].mmax, samp[i].emax, samp[i].mtot, samp[i].etot,
               samp[i].mw, samp[i].ew);
    printf("],\n \"value\": {\"every\": %d", VALUE_EVERY);
    for (i = 0; i < np; i++) {
        printf(", \"%d\": [", pl[i].seat);
        for (k = 0; k < nval; k++) printf("%s%.0f", k ? ", " : "", val[k][i]);
        printf("]");
    }
    printf("},\n \"early\": {\"every\": %u", EARLY_EVERY);
    for (i = 0; i < np; i++) {
        printf(", \"%d\": [", pl[i].seat);
        for (k = 0; k < nearly; k++) {
            const EARLY* r = &early[k][i];
            int j;
            printf("%s{\"t\": %u, \"ext\": %d, \"mi\": %.2f, \"ei\": %.1f, \"army_m\": %.0f, \"m\": %.0f, \"e\": %.0f, "
                   "\"mmax\": %.0f, \"emax\": %.0f, \"rec_full\": %u, \"kills\": {", k ? ", " : "", r->t, r->ext, r->mi,
                   r->ei, r->army_m, r->m, r->e, r->mmax, r->emax, r->rec_full);
            for (j = 0; j < EK_KINDS; j++) printf("%s\"%s\": %d", j ? ", " : "", EK_NAME[j], r->kills[j]);
            printf("}, \"alive\": {");
            for (j = 0; j < EA_KINDS; j++) printf("%s\"%s\": %d", j ? ", " : "", EA_NAME[j], r->alive[j]);
            printf("}}");
        }
        printf("]");
    }
    printf("},\n \"fight\": [");
    for (i = 0; i < nfu; i++)
        printf("%s{\"owner\": %d, \"type\": \"%s\", \"frac\": %.6f}", i ? ", " : "", fu[i].owner, tname(&w, fu[i].type),
               cw_unit_frac(&w, fu[i].slot) * (w.u[fu[i].slot].live && w.u[fu[i].slot].owner == fu[i].owner &&
                                                w.u[fu[i].slot].type == fu[i].type));
    printf("]}\n");
    for (i = 0; i < np; i++)
        if (pl[i].log) fclose(pl[i].log);
    if (tl.trace) fclose(tl.trace);
    return 0;
}
