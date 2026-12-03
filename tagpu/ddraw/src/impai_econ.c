/* impai_econ.c -- ImpAI's economy manager (impai.h, the brain): the ladder that gives each idle builder its
   task, the type it builds within a category, the plant the seat builds next (THE CHOICE), and the factories'
   orders (THE GOVERNOR, THE ARMY ORDERS). The sites and the orders are impai_build.c's. Engine-free, no statics. */
#include <float.h>
#include <math.h>
#include <string.h>
#include "impai_brain.h"
#include "impai_mil.h"
#include "tagpu_simreg.h"

/* The economy manager. OWNER: the brain calls it only inside a live ImpAI seat's turn, which plays no puppet
   seat (tagpu_impai.c, impai_play), so a puppet's orders come from the recording. */
SIM_FEATURE(impai_econ, SIM_PUPPET_OWNER, "impai-eco impai-fight impai-handicap impai-observe impai-observe-perm stock-impai-observe impai-naval stock-impai-naval impai-raid impai-persona");

/* the type's own menu offers an extractor */
static int builds_mex(IMPAI_DEC* d, int type)
{
    const IMPAI_BRAIN_IN* in = d->in;
    int k, n = d->q->ops->build_options(d->q, type, d->menu2, WQ_TYPES_MAX);
    for (k = 0; k < n; k++) if (d->menu2[k] < in->nti && in->ti[d->menu2[k]].cat == IMPAI_C_MEX) return 1;
    return 0;
}

/* ---- the type within a category, from the builder's menu; ties go to the lower type number ---- */

/* The ring places energy and plants around the anchor, so a type placed on water only (IMPAI_TF_WATER) can stand
   there only when the anchor's ground lies below the sea; on a dry anchor every site test of it fails. */
static int anchor_wet(IMPAI_DEC* d)
{
    const int32_t apos[3] = { (int32_t)((uint32_t)(d->in->st->ax * 16 + 8) << 16), 0,
                              (int32_t)((uint32_t)(d->in->st->az * 16 + 8) << 16) };
    return d->q->ops->ground(d->q, apos) < (int)d->m.sea;
}

/* THE PAYBACK of covering a want of energy with building t, raised by `builder`: the passes until the lot stands
   plus what the lot costs over what it returns a pass, both in metal at THE CONTENT'S PRICE OF METAL (e_per_m
   energy a metal, impai_tinfo_e_per_m),
       n          = the buildings the want takes, ceil(want / egain), 1 with no want, at most PAY_LOT_MAX
       payback(t) = n x buildtime / W
                    + n x (cost_m + cost_e / p) / (n x mgain + min(n x egain, want) / p)   passes,
   W the seat's whole workertime (THE SEAT BUILDS AS ONE),
   for an energy building (impai_tinfo.c, THE CATEGORY: its metal, a Forge's, counts beside its energy). The
   least payback wins, ties to the lower type; a water-only type only on a wet anchor.
   - THE WANT IS THE FIT. Of a lot's energy only what the seat is short of counts, `want` a pass (the rung's
     target less the energy coming in, energy_want), so a building larger than the want pays back slower by what
     it would waste: a fusion reactor's 1 000 a pass against a want of 100 counts 100. With no want one building
     counts whole.
   - THE LOT, NOT THE BUILDING. A want is covered by one large building or by many small ones, and the many take
     their builder as long as the one: 40 of retail's solar collectors 40 x 2 495 build time against the fusion
     reactor's 93 768 for an 800 want. Ranked a building each, the small one's build would look 40 times shorter
     than the wait it stands for.
   - THE BUILD IS PART OF THE WAIT. A building returns nothing until it stands, and a builder raises it in
     buildtime / workertime passes -- the engine's step adds workertime / 30 a tick (engine/weapons.md,
     RepairUnit; the build's step the same [INFERRED]) and a pass is 30 ticks; a builder of no workertime prices
     nothing.
   - THE SEAT BUILDS AS ONE. The lot is timed with the workertime of the seat's finished constructors and
     commander together (IMPAI_DEC.wt_seat, the census), never less than the offering builder's own: THE ASSIST
     (impai_build.c) sends every idle builder to the seat's unfinished buildings, and a lot of many is raised by
     several builders at once. Timed by the one builder that offers it, a type only the slow builder offers
     lost to a type the fast one offers by the builders' figures and not by its own: retail's reactor by an
     advanced vehicle constructor (200) 469 passes, its 40 collectors by the commander (300) 333. RESIDUAL: the
     constructors out at the patches do not help, so the sum is more than the lot gets; it is the same sum for
     every candidate, and the ranking reads the types' own build times.
   - WHY ONE PRICE FOR THE COST AND THE RETURN: the ratio then reads the same whatever the price, and the price is
     what the seat's army pays for energy, at which the energy a building returns buys metal's worth of army.
   THE UNIT DATA, retail at its 8.63, a seat of a commander, two vehicle constructors and an advanced one
   (300 + 100 + 100 + 200): at a want of 880 the fusion reactor 134 + 91 = 225 passes, 44 solar collectors
   157 + 101 = 258; at a want of 100 the reactor 134 + 803, 5 collectors 18 + 101. RESIDUAL: a lot
   of many returns from its first building on, which the lot's whole build time leaves out, so the small type is
   priced a little slow against the large. BOUND: one def read a candidate. */
#define PAY_LOT_MAX 64          /* the buildings a lot is priced to; a want past them counts what they give     */
/* the buildings of gain `g` a want takes: ceil(want / g), 1 with no want or no gain, at most PAY_LOT_MAX */
static float lot_n(float want, float g)
{
    float n = 1.0f;
    if (want > 0.0f && g > 0.0f && g < want) {
        n = (float)ceil((double)(want / g));
        if (!(n <= (float)PAY_LOT_MAX)) n = (float)PAY_LOT_MAX;
    }
    return n;
}

/* THE PAYBACK; the lot's build, passes, into *wait and its cost in metal into *cost when it has one */
static float payback(const IMPAI_DEC* d, int t, float want, int builder, const WQ_DEF_ECON* e, float* wait,
                     float* cost)
{
    const IMPAI_TINFO* ti = &d->in->ti[t];
    const float p = d->e_per_m, g = ti->egain, n = lot_n(want, g);
    const unsigned own = builder > 0 && builder < (int)d->in->nti ? d->in->ti[builder].workertime : 0;
    const unsigned wt = own && d->wt_seat > own ? d->wt_seat : own;        /* THE SEAT BUILDS AS ONE */
    float use, worth, w, c;
    if (!(p > 0.0f) || !wt) return FLT_MAX;
    use = want > 0.0f && n * g > want ? want : n * g;
    worth = n * ti->mgain + (use > 0.0f ? use : 0.0f) / p;
    if (!(worth > 0.0f)) return FLT_MAX;
    w = n * (float)e->buildtime / (float)wt;
    c = n * (e->cost_m + e->cost_e / p);
    if (wait) *wait = w;
    if (cost) *cost = c;
    return w + c / worth;
}

/* an energy building's def, 1 when its costs are finite and not below 0. THE VENT'S ENERGY: a geothermal
   plant (IMPAI_C_GEO) that makes energy is an energy building while a vent is open to the seat
   (impai_build.c, THE VENT), priced and ranked like any other; its site is the vent, not the ring
   (impai_build_ring). By the unit data it is retail's cheapest energy -- 520 metal and 9 568 energy for 250
   a pass, 6.5 metal an energy a pass at 8.63 against the solar collector's 11.7 and the fusion reactor's
   9.0 -- and no content's rule of ours says so. */
static int energy_def(IMPAI_DEC* d, int t, int wet, WQ_DEF_ECON* e)
{
    const IMPAI_BRAIN_IN* in = d->in;
    return t > 0 && t < (int)in->nti &&
           (in->ti[t].cat == IMPAI_C_ENERGY ||
            (in->ti[t].cat == IMPAI_C_GEO && in->ti[t].egain > 0.0f && impai_vent_open(d))) &&
           in->ti[t].value > 0 && (!(in->ti[t].flags & IMPAI_TF_WATER) || wet) && d->q->ops->def_econ(d->q, t, e) &&
           e->cost_m >= 0.0f && e->cost_e >= 0.0f && e->cost_m <= FLT_MAX && e->cost_e <= FLT_MAX;
}

/* THE FIT: a building fits the seat's economy when, over its own build (buildtime / workertime passes), the
   energy store with what the energy income leaves (the energy made less the energy asked, when above 0) pays
   its energy, and the metal store with the whole projected metal income pays its metal. THE MAKERS YIELD: the
   energy the seat's running makers draw counts as left, since THE MAKERS switches them off when the store
   runs low and a build that empties it takes their energy first. Without it no reactor ever fitted a seat
   that spends its spare on makers, as the ladder has it do: a retail seat with 650 to 800 energy a pass coming
   in and five metal makers running left 0 to 250 a pass, and its reactor asks 77 over 469 passes (MEASURED
   2026-12-03, the coarse simulator, a diagnostic build, Comet Catcher). A building that does
   not fit would be built from an empty store, at the rate the store allows, and hold every other spend of the
   seat's to that rate with it. THE METAL IS THE WHOLE INCOME'S, NOT THE SPARE'S: a seat's plants ask all the
   metal it makes, so no metal is ever left over, and a building takes its share of the income beside them. THE SEAT'S QUICKEST ENERGY ALWAYS FITS (seat_energy, e_quick): the
   building on the seat's builders' menus that pays for itself soonest built alone and used whole (THE PAYBACK
   with no want). A seat short of energy has neither store nor spare, and that building is how it gets them. So
   a seat raises the quick energy until its spare pays a reactor's build, and the reactor then -- the owner's
   rule, 2026-12-03: a fair amount of level-1 energy comes before a fusion reactor. Retail's reactor asks 36 058
   energy over a 469-pass build by one advanced vehicle constructor, 77 a pass; Escalation's 50 481 over 375,
   135 a pass (the unit data). WHY THE QUICKEST AND NOT THE CHEAPEST: the cheapest is the wind generator, which
   on a map of little wind returns next to nothing; held to it in a stall, where nothing else fits, the seats
   on Comet Catcher built wind alone and stood in an energy stall 53 % (Escalation) and 95 % (retail) of
   GameTime 9 000-18 000 (MEASURED 2026-12-03, the coarse simulator, runs/sim-esc-pay5-base and
   runs/sim-ret-pay5-base). */
static int fits(const IMPAI_DEC* d, const WQ_DEF_ECON* e, int builder)
{
    const unsigned wt = builder > 0 && builder < (int)d->in->nti ? d->in->ti[builder].workertime : 0;
    const float T = wt ? (float)e->buildtime / (float)wt : 0.0f;
    float se = d->e.energy_in - d->e.energy_out;
    int k;
    for (k = 0; k < d->nmk; k++)        /* THE MAKERS YIELD */
        if (d->mk_active[k]) se += d->in->ti[d->mk[k].type].sw_e;
    return d->e.energy + (se > 0.0f ? se : 0.0f) * T >= e->cost_e &&
           d->e.metal + (d->pm_in > 0.0f ? d->pm_in : 0.0f) * T >= e->cost_m;
}

/* THE SEAT'S BEST ENERGY for a want: over the seat's finished builders' menus (the census's btype), the quickest
   energy building (e_quick: the least payback with no want, ties to the lower type), then among the buildings
   that fit (THE FIT) and it, the least payback (THE PAYBACK), each priced with its own builder, and its type. Read again when the
   want differs: an energy order of the decision lowers it (energy_ordered). THE PAYBACK RANKS ACROSS BUILDERS,
   NOT ONLY WITHIN ONE (energy_pick). BOUND: twice IMPAI_SEA_BUILDERS menus of at most WQ_TYPES_MAX types, one def
   read each, a read. */
static void seat_energy(IMPAI_DEC* d, float want)
{
    const int wet = anchor_wet(d);
    float quick = FLT_MAX;
    WQ_DEF_ECON e;
    int b, k, pass;
    if (d->e_best_read && d->e_best_want == want) return;
    d->e_best_read = 1;
    d->e_best_want = want;
    d->e_best_pay = FLT_MAX;
    d->e_best_type = d->e_quick = 0;
    if (!(d->e_per_m > 0.0f)) return;
    for (pass = 0; pass < 2; pass++)
        for (b = 0; b < d->nbtype; b++) {
            const int n = d->q->ops->build_options(d->q, d->btype[b], d->menu2, WQ_TYPES_MAX);
            for (k = 0; k < n; k++) {
                const int t = d->menu2[k];
                float pay, w = 0.0f, c = 0.0f;
                if (!energy_def(d, t, wet, &e)) continue;
                if (!pass) {
                    pay = payback(d, t, 0.0f, d->btype[b], &e, NULL, NULL);
                    if (pay < quick || (pay == quick && d->e_quick && t < (int)d->e_quick)) {
                        quick = pay;
                        d->e_quick = (uint16_t)t;
                    }
                    continue;
                }
                if (!(t == (int)d->e_quick || fits(d, &e, d->btype[b]))) continue;
                pay = payback(d, t, want, d->btype[b], &e, &w, &c);
                if (pay < d->e_best_pay || (pay == d->e_best_pay && d->e_best_type && t < (int)d->e_best_type)) {
                    d->e_best_pay = pay;
                    d->e_best_type = (uint16_t)t;
                    d->e_best_wait = w;
                    d->e_best_cost = c;
                }
            }
        }
}

/* THE ENERGY WITHIN THE SEAT'S BEST: every energy rung gives a builder the least payback on its menu among the
   buildings the seat's economy offers (THE FIT, or the seat's quickest), and only while that is the seat's best
   -- the seat's best type itself, whichever builder of it is asked, or a payback no worse. A builder whose pick
   is worse, or whose menu holds nothing offered, is asked the rungs below, and a builder with the better pick
   takes the energy: an advanced constructor whose one energy building is a reactor the want does not fill, or
   the seat's spare does not pay, leaves the energy to the builders with collectors. With no such builder the
   reactor is the seat's quickest and its best, and the constructor takes it. The stall's energy and the
   opening's are picked the same way. WHY: retail's advanced constructors, asked the stall's energy from their
   own menu alone, began a fusion reactor in an energy stall -- 18 against 8 in the coarse simulator's base
   mirror, most past GameTime 55 000 -- and the seat's value share at 45 000 fell by 0.103 (MEASURED 2026-12-02,
   runs/sim-ret-pay4-base, 128 games). 0 for none. */
static int energy_pick(IMPAI_DEC* d, const uint16_t* menu, int n, const IMPAI_UNITREF* b, float want)
{
    const int wet = anchor_wet(d), builder = b->type;
    float best_p = FLT_MAX;
    WQ_DEF_ECON e;
    int k, best = 0;
    seat_energy(d, want);
    for (k = 0; k < n; k++) {
        const int t = menu[k];
        float pay;
        if (!energy_def(d, t, wet, &e)) continue;
        if (d->in->ti[t].cat == IMPAI_C_GEO && !impai_vent_for(d, b)) continue;     /* no vent this builder reaches */
        if (!(t == (int)d->e_quick || fits(d, &e, builder))) continue;
        pay = payback(d, t, want, builder, &e, NULL, NULL);
        if (!best || pay < best_p || (pay == best_p && t < best)) {
            best = t;
            best_p = pay;
        }
    }
    return best && (best == (int)d->e_best_type || best_p <= d->e_best_pay) ? best : 0;
}

/* the extractors, one for each kind of ground (impai_brain.h IMPAI_MEX): `dry` among the menu's types placed on any
   ground, `wet` among the water-only ones (IMPAI_TF_WATER) with its minwaterdepth; each the most mgain per value,
   as energy is ranked (owner's decision, 2026-11-14), ties to the lower type. 1 when either is set. The two kinds
   are never ranked against each other: the patch's ground picks between them (impai_build.c, THE EXTRACTOR FOR THE
   PATCH), so no tie between a land and a water extractor arises, and retail's land one no longer rests on its type
   number being the lower. A water type whose minwaterdepth cannot be read or is not above 0 -- an extractor
   flagged by its yard alone (impai_tinfo.c, PLACED ON WATER ONLY) -- is passed over before the ranking, so it
   never takes the wet slot from one that states a depth: with a depth of 0 no ground would tell its patches
   from the land one's, a patch at the sea's own level being both. BOUND: one def read a water extractor of the
   menu. */
static int choose_mex(IMPAI_DEC* d, const uint16_t* menu, int n, IMPAI_MEX* out)
{
    const IMPAI_BRAIN_IN* in = d->in;
    WQ_DEF_ECON e;
    int k;
    memset(out, 0, sizeof *out);
    for (k = 0; k < n; k++) {
        const int t = menu[k];
        const IMPAI_TINFO* ti;
        uint16_t* best;
        int wet;
        if (t >= (int)in->nti || in->ti[t].cat != IMPAI_C_MEX || in->ti[t].value <= 0) continue;
        ti = &in->ti[t];
        wet = (ti->flags & IMPAI_TF_WATER) != 0;
        if (wet && !(d->q->ops->def_econ(d->q, t, &e) && e.minwater > 0)) continue;
        best = wet ? &out->wet : &out->dry;
        if (!*best || ti->mgain * in->ti[*best].value > in->ti[*best].mgain * ti->value ||
            (ti->mgain * in->ti[*best].value == in->ti[*best].mgain * ti->value && t < *best)) {
            *best = (uint16_t)t;
            if (wet) out->wet_min = e.minwater;
        }
    }
    return out->dry || out->wet;
}

/* an extractor's payback per unit of the patch's metal: its cost at THE CONTENT'S PRICE OF METAL over its
   extractsmetal (THE PAYBACK; a patch's coverage multiplies the return of every extractor on it alike) */
static float mex_pay(const IMPAI_DEC* d, int t)
{
    WQ_DEF_ECON e;
    const float g = t > 0 && t < (int)d->in->nti ? d->in->ti[t].mgain : 0.0f;
    if (!t || !(g > 0.0f) || !(d->e_per_m > 0.0f) || !d->q->ops->def_econ(d->q, t, &e) || !(e.cost_m >= 0.0f) ||
        !(e.cost_e >= 0.0f) || !(e.cost_m <= FLT_MAX) || !(e.cost_e <= FLT_MAX))
        return FLT_MAX;
    return (e.cost_m + e.cost_e / d->e_per_m) / g;
}

/* THE EXTRACTOR WITHIN THE SEAT'S BEST: choose_mex on the builder's menu, each kind kept only while its payback
   on a patch (mex_pay) is no worse than the best of that kind on the seat's finished builders' menus (the
   census's btype): a constructor whose only extractor is an advanced one leaves the free patches to the
   builders with the plain one, which returns more metal for its cost on any patch, and is asked the rungs
   below; with no such builder left it takes them itself. WHY: with an advanced constructor ordered past the
   count (THE ADVANCED BUILDER, gov_cons) retail's seats put moho extractors on free patches -- ARMMOHO's 3 times
   the metal for about 30 times the cost -- 58 against 15 in the coarse simulator's base mirror, with fewer plain
   extractors (6 360 against 6 651) and the value share at 30 000 behind by 0.052 (MEASURED 2026-12-02,
   runs/sim-ret-pay2-base, 128 games to 60 000). 1 when a kind is left. BOUND: IMPAI_SEA_BUILDERS menus of at
   most WQ_TYPES_MAX types, choose_mex's reads each. */
static int choose_mex_seat(IMPAI_DEC* d, const uint16_t* menu, int n, IMPAI_MEX* out)
{
    IMPAI_MEX s;
    float best_dry = FLT_MAX, best_wet = FLT_MAX;
    int b;
    if (!choose_mex(d, menu, n, out)) return 0;
    for (b = 0; b < d->nbtype; b++) {
        const int m = d->q->ops->build_options(d->q, d->btype[b], d->menu2, WQ_TYPES_MAX);
        float p;
        if (m <= 0 || !choose_mex(d, d->menu2, m, &s)) continue;
        if (s.dry && (p = mex_pay(d, s.dry)) < best_dry) best_dry = p;
        if (s.wet && (p = mex_pay(d, s.wet)) < best_wet) best_wet = p;
    }
    if (out->dry && mex_pay(d, out->dry) > best_dry) out->dry = 0;
    if (out->wet && mex_pay(d, out->wet) > best_wet) out->wet = 0;
    return out->dry || out->wet;
}

/* a maker's def: a building that turns energy into metal (impai_tinfo.c, THE CATEGORY: its egain what it costs
   a pass, 0 for one that makes its metal for nothing), a water-only one only on a wet anchor (the ring places
   it, as energy: anchor_wet); 1 when its costs are finite and not below 0 */
static int maker_def(const IMPAI_DEC* d, int t, int wet, WQ_DEF_ECON* e)
{
    const IMPAI_BRAIN_IN* in = d->in;
    return t > 0 && t < (int)in->nti && in->ti[t].cat == IMPAI_C_MAKER && in->ti[t].egain >= 0.0f &&
           in->ti[t].mgain > 0.0f && (!(in->ti[t].flags & IMPAI_TF_WATER) || wet) &&
           d->q->ops->def_econ(d->q, t, e) && e->cost_m >= 0.0f && e->cost_e >= 0.0f && e->cost_m <= FLT_MAX &&
           e->cost_e <= FLT_MAX;
}

/* THE NEXT MAKER AND ITS ENERGY: the chain the seat plans (THE MAKER'S FEED) -- a maker on its finished
   builders' menus and the energy building that runs it, both new --, the least payback over every pair,
       chain(t, x) = buildtime_x / W + buildtime_t / W
                     + cost_t / mgain_t + (egain_t / mgain_t) x (cost_x / egain_x)   passes:
                     the two builds, the maker's cost a metal a pass it makes, and the energy a metal a
                     pass asks at the energy building's cost an energy a pass,
   costs in metal at THE CONTENT'S PRICE OF METAL, W the seat's workertime (THE PAYBACK, THE SEAT BUILDS AS
   ONE). A maker of no energy cost has no energy term. Candidates: a maker whose metal the seat's income pays
   over its build (THE FIT's metal; the chain's own energy pays a maker's energy, so the seat's spare today is
   not asked for it: retail's moho metal maker costs 9 350 energy, which a seat one basic maker ahead never has
   spare); an energy building that fits or is the seat's quickest (THE FIT).
   PER ENERGY, NOT PER LOT: the energy building is priced by what an energy a pass costs of it, whatever one
   maker draws, because the seat goes on raising makers on what is left over (rung_maker). Priced as a lot for
   the one maker, a fusion reactor's 1 000 counted only the 625 or 800 a moho metal maker draws and lost to the
   collectors that cover exactly that; and the energy an army's price values at 8.63 a metal returns a maker's
   one metal for 50 to 60, so the collectors' short build decided where the reactor's cheaper energy should.
   THE UNIT DATA, a seat of workertime 1 400: retail's Arm, a moho metal maker (800 for 16) on a reactor 628
   passes and on solar collectors 680, a metal maker (60 for 1) on collectors 782; its Core (625 for 12) 672,
   729 and 782. Escalation at 12.07: its metal maker (80 for 1) on collectors about 780, its moho metal maker
   (800 for 10) on a reactor past 1 100. So retail's seat raises collectors and metal makers until a reactor
   fits and an advanced builder offers the moho maker, and the reactor's chain then; Escalation's stays with
   the collectors -- by the data, with no rule of ours. RESIDUAL: an energy building's own metal (Escalation's
   Forge) is not credited here; THE PAYBACK credits it where the energy rung ranks it.
   THE HORIZON: a chain is planned only when its payback is no longer than the game has run, GameTime / 30
   passes. A seat cannot know how long the game lasts; a game that has run a time t is taken to run as long
   again, so what pays back within t is worth its metal and what does not is the army's. Cheap returns so come
   early and the long ones late, whatever the content's figures, with no figure of ours. WHY: planned from the
   opening on, the chain's 780 to 950 passes of cost alone (26 to 32 minutes of GameTime with the builds) took
   the metal of armies in games that ended at GameTime 39 000 on average: the coarse simulator's base mirror
   against the brain without the plan, to 60 000, Escalation's value share at 45 000 -0.039 [-0.083, +0.005]
   (16 pairs worse, 6 better) and retail's -0.037 [-0.091, +0.014], with 727 metal makers against 529 and 1 827
   solar collectors against 1 250 in retail's 128 games (MEASURED 2026-12-03, runs/sim-esc-pay10-base,
   runs/sim-ret-pay10-base).
   mk_next 0 for none; mk_energy 0 when the maker asks no energy. BOUND: the seat's menus twice, CHAIN_ES energy
   candidates kept (the first met; a seat's builders offer fewer in every content surveyed), and for each
   maker one pass over them. */
#define HORIZON_PASS 30         /* ticks a pass (engine/weapons.md, The settle: the 30-tick pass)               */
#define CHAIN_ES 16
typedef struct CHAIN { uint16_t mk, en; float pay; } CHAIN;

static void chain_take(CHAIN* c, int mk, int en, float pay, float limit)
{
    if (pay > limit) return;                                                /* THE HORIZON */
    if (pay < c->pay || (pay == c->pay && (mk < (int)c->mk || (mk == (int)c->mk && en < (int)c->en)))) {
        c->mk = (uint16_t)mk;
        c->en = (uint16_t)en;
        c->pay = pay;
    }
}

/* THE NEXT MAKER AND ITS ENERGY over the menus of the builder types bt[0..nbt), no chain past `limit` passes;
   out->mk 0 for none. A BUILDING WITH ITS OWN SWITCH (impai_tinfo.c, THE SWITCH) is a chain by itself, the
   switch's energy at the building's own cost an energy a pass and no maker to build: mk and en both it. */
static void chain_over(IMPAI_DEC* d, const uint16_t* bt, int nbt, float limit, CHAIN* out)
{
    const IMPAI_BRAIN_IN* in = d->in;
    const int wet = anchor_wet(d);
    struct { uint16_t type; float per_e, wait; } es[CHAIN_ES];
    WQ_DEF_ECON e;
    int b, k, i, nes = 0;
    out->mk = out->en = 0;
    out->pay = FLT_MAX;
    for (b = 0; b < nbt; b++) {
        const unsigned own = in->ti[bt[b]].workertime, W = own && d->wt_seat > own ? d->wt_seat : own;
        const int n = d->q->ops->build_options(d->q, bt[b], d->menu3, WQ_TYPES_MAX);
        for (k = 0; W && k < n && nes < CHAIN_ES; k++) {
            const int t = d->menu3[k];
            if (!energy_def(d, t, wet, &e) || !(in->ti[t].egain > 0.0f) ||
                !(t == (int)d->e_quick || fits(d, &e, bt[b])))
                continue;
            for (i = 0; i < nes && es[i].type != t; i++) {}
            if (i < nes) continue;
            es[nes].type = (uint16_t)t;
            es[nes].per_e = (e.cost_m + e.cost_e / d->e_per_m) / in->ti[t].egain;
            es[nes].wait = (float)e.buildtime / (float)W;
            if (in->ti[t].sw_e > 0.0f && in->ti[t].sw_m > 0.0f)
                chain_take(out, t, t, es[nes].wait + in->ti[t].sw_e / in->ti[t].sw_m * es[nes].per_e, limit);
            nes++;
        }
    }
    for (b = 0; b < nbt; b++) {
        const unsigned own = in->ti[bt[b]].workertime, W = own && d->wt_seat > own ? d->wt_seat : own;
        const int n = d->q->ops->build_options(d->q, bt[b], d->menu3, WQ_TYPES_MAX);
        for (k = 0; W && k < n; k++) {
            const int t = d->menu3[k];
            float base, per_m;
            if (!maker_def(d, t, wet, &e) ||
                !(d->e.metal + (d->pm_in > 0.0f ? d->pm_in : 0.0f) * (float)e.buildtime / (float)own >= e.cost_m))
                continue;
            base = (float)e.buildtime / (float)W + (e.cost_m + e.cost_e / d->e_per_m) / in->ti[t].mgain;
            per_m = in->ti[t].egain / in->ti[t].mgain;
            if (!(per_m > 0.0f)) chain_take(out, t, 0, base, limit);
            else
                for (i = 0; i < nes; i++) chain_take(out, t, es[i].type, base + es[i].wait + per_m * es[i].per_e, limit);
        }
    }
}

static void seat_maker(IMPAI_DEC* d)
{
    CHAIN c;
    if (d->mk_next_read) return;
    d->mk_next_read = 1;
    d->mk_next = d->mk_energy = 0;
    d->mk_pay = 0.0f;
    if (!(d->e_per_m > 0.0f)) return;
    seat_energy(d, 0.0f);       /* e_quick */
    chain_over(d, d->btype, d->nbtype, (float)d->now / (float)HORIZON_PASS, &c);
    if (!c.mk) return;
    d->mk_next = c.mk;
    d->mk_energy = c.en;
    d->mk_pay = c.pay;
}

/* the energy a pass the chain's maker draws: a maker's cost, or a switch's (chain_over) */
static float maker_draw(const IMPAI_TINFO* t) { return t->cat == IMPAI_C_MAKER ? t->egain : t->sw_e; }

/* THE MAKER'S FEED, a pass: the energy the seat plans past what it asks now -- that of its makers standing
   switched off, or with none off that of THE NEXT MAKER -- which the energy rung adds to its target
   (rung_energy), so the seat raises energy it does not need yet and the maker rung finds the spare a maker
   asks (rung_maker). The owner's rule, 2026-12-03: the energy for an advanced metal maker is planned ahead of
   it. ONE MAKER AHEAD: the feed is one maker's, whatever the seat asks, so the target stands one maker above
   the seat's use and rises by one when a maker begins to draw. THE FEED'S BUILDING is the chain's own energy
   building (mk_energy) and no other: a builder that does not offer it raises nothing for the feed, so a seat
   whose chain runs on a reactor stops adding collectors for its makers and its advanced builder raises the
   reactor (rung_energy). What the seat is short of now is another matter and takes THE SEAT'S BEST ENERGY as
   before. None before the opening is done, nor under THE
   PRESSURE, when the army is what the seat needs. It stands in THE HOLD and in a metal stall: the hold keeps
   the economy's own buildings going (impai_brain.c, THE HOLD), and a seat that spends all it makes is in one
   or the other for most of a long game -- held to neither, the feed stood at 0 from GameTime 43 000 on in a
   retail seat with three builder types and its metal store empty (MEASURED 2026-12-03, the coarse simulator,
   a diagnostic build, Comet Catcher). Only a builder the ladder has no patch for reaches the energy rung, so
   free metal on held ground comes first. */
static float maker_feed(IMPAI_DEC* d)
{
    const IMPAI_BRAIN_IN* in = d->in;
    float off = 0.0f;
    int k;
    if (!in->st->opened || (d->gates & IMPAI_G_PRESSED)) return 0.0f;
    for (k = 0; k < d->nmk; k++)
        if (!d->mk_active[k]) off += in->ti[d->mk[k].type].sw_e;
    if (off > 0.0f) return off;
    seat_maker(d);
    return d->mk_next ? maker_draw(&in->ti[d->mk_next]) : 0.0f;
}

/* a maker: the most mgain per egain (its energy cost), then the least value */
static int choose_maker(IMPAI_DEC* d, const uint16_t* menu, int n)
{
    const IMPAI_BRAIN_IN* in = d->in;
    int k, best = 0;
    for (k = 0; k < n; k++) {
        const int t = menu[k];
        const IMPAI_TINFO* ti;
        float lhs, rhs;
        if (t >= (int)in->nti || in->ti[t].cat != IMPAI_C_MAKER || in->ti[t].egain < 0 || !(in->ti[t].mgain > 0)) continue;
        ti = &in->ti[t];
        if (!best) { best = t; continue; }
        lhs = ti->mgain * in->ti[best].egain;
        rhs = in->ti[best].mgain * ti->egain;
        if (lhs > rhs || (lhs == rhs && (ti->value < in->ti[best].value || (ti->value == in->ti[best].value && t < best))))
            best = t;
    }
    return best;
}

/* ---- THE CHOICE: which plant the seat builds next ----

   THE REACH (reach_mask_of): bit c is set when movement class c reaches a plausible enemy base from the base.
   - THE BASE'S COMPONENT: the label most of the blocks within IMPAI_REACH_RINGS rings of the anchor's 32-px block
     carry (base_label). The anchor is where the commander stood, and the content map can hold a larger class's block
     there impassable (a feature, a slope) where the plants' yards around it are not, or a pocket beside it that
     the yards' ground does not join; a class with no label within the rings has no ground at the base, and does
     not reach. RESIDUAL: past BASE_LABELS distinct labels in the rings the later ones are not counted.
   - THE TARGETS: once enemy structures have been seen (impai_est_known), the military's estimate, their
     value-weighted centroid or the last one kept; before that, every start position that can hold an enemy's
     base (THE FOE'S STARTS, impai_start_foe: not the seat's own -- the one nearest the anchor -- and, where the
     level seated its starts, neither left empty nor an ally's), the military's and the held ground's own rule:
     the military's estimate is then only the nearest such start, which on Trout Farm is cut off by water from
     the anchor while the enemy, at another start, was land-linked (MEASURED 2026-11-14, plantchoice r1 and r3's
     Trout Farm games, and governor play1's b5 naval note). The starts are public: the skirmish screen shows them,
     and at fixed starts the battle room shows who stands at each. WHY THE FOE'S STARTS: an empty start on the
     seat's own island made every land class reach, so Gods of War's seat opened on a vehicle plant whose army
     reached no enemy (MEASURED 2026-11-17, exploit-naval-turtle at 5e4e9c24: `reach=fffff83f chose=CORVP`,
     every other start empty but two, neither land-linked). With no such start, or fewer than two starts, the
     estimate; with no estimate either, every bit is set. ON THE ISLAND (pos.island) the targets are the estimate
     and the foe's starts together, a start the level seated at random left out once enemy structures are known
     (the military's own reading, impai_mil.c, THE ISLAND), so the economy agrees with the verdict only when its
     land army reaches none of them. WHY: the verdict reads the rows, and an estimate taken from structures first
     seen on water -- a lake's tidal generators or shipyard -- stands where no land class reaches on a map whose
     enemy base the land army does reach; aimed at that one estimate the agreement would have held the seat to
     sea and air plants and a capped land army for good.
   - A class reaches when one target has a block of the base's component within IMPAI_REACH_RINGS rings (a start's own
     block may be impassable to a large class as the anchor's may). Any, not all: the extra mobility of a class
     counts only where the map needs it, and before the enemy is known the map needs it only when no plausible
     enemy is reached otherwise -- "a hover only where the route to the enemy needs water" (owner, 2026-11-14).
     RESIDUAL: until a structure is seen, a seat whose real enemy sits on the one start cut off from it builds land
     plants; the first enemy structure seen moves the targets to it.
   - Every bit is set with no reach table, no military or no anchor, and a class with no labels (-1) keeps its bit.
   A type reaches when it is a VTOL, its class's bit is set, or its class is past the mask (no evidence). The reach
   only filters: a hover's mobility adds nothing where the land classes reach, and is what makes its plant score
   where they do not. A route much shorter over water is not counted (owner's decision,
   research/notes/impai/decisions.md). BOUND: once a decision, for each class with labels, one spiral at the
   anchor and one at each target, each at most (2 IMPAI_REACH_RINGS + 1)^2 label reads, at most PLANT_STARTS + 1
   targets.

   THE SCORE of plant P at the tech level T (choice_tech), at most IMPAI_QTECH: max(ftop, 1), the enemy taken at the
   seat's own tech, and for a tech-up the level above it, the tech its candidates are built for (owner's decision,
   2026-11-14) -- against the tech-1 field a tech-2 unit saturated: Total Mayhem's CORAVP and Escalation's ARMAVP
   scored 1.000, and the same Mayhem seat at T = 2 scored CORAVP 0.831 against CORHP 0.288, the same order
   (MEASURED 2026-11-14) --: S(P) = the highest value (IMPAI_TVALUE.q[T - 1], impai_tinfo.c THE VALUES) of a type on
   P's menu of a gated class (IMPAI_GATED: the land fighting three) with a value above 0 that reaches -- P's LAND
   ARMY --; IMPAI_Q_NONE when there is none or no values. A plant is scored by its best unit; THE ARMY ORDERS then
   hold it to the classes in which its unit is that good.

   THE CANDIDATES: the distinct factory types on the menus of the seat's finished builder types (IMPAI_DEC.btype, at
   most IMPAI_SEA_BUILDERS, in census order, each menu ascending), then on the menus of THE UNLOCKS, at most
   IMPAI_PLANT_CANDS of them examined, each a menu read of at most PLANT_MENU types and one more for each
   constructor on it, kept when
   - its menu holds a constructor whose own menu holds an extractor;
   - it is placed on dry ground, or the anchor is wet (a water-only plant fits no site of the ring otherwise);
   - its way out has not been refused too often (impai_build.c, THE PLANT'S FALLBACK), unless `waived`;
   - THE ISLAND'S PLANTS (the owner's decision, 2026-11-17): past the seat's first plant, when the military judges the
     seat on an island (impai_mil.c, island) and no candidate the pass may take has a land army -- the choice's own
     reach agrees --, only a sea or an air plant (island_plant), by THE ISLAND'S PLANT ORDER: a land plant instead while
     the seat has none on an island big enough for one, else the sea plant, placed by the sea plant's own search
     (assign, IMPAI_DEC.plant_sea) while the sea refusals are not spent, until the seat holds ISLE_SEA_BEFORE_AIR sea
     plants and none of air, and the air plant then. WHY THE AGREEMENT: the military's verdict reads the seat's land
     army and the rows, and a row on a block the land army does not stand on reads as off the land, so the verdict came
     and went on a linked map: on Trout Farm it held at GameTime 12 517, the seat's second plant was an air plant beside
     a lab whose land army reached (s 0.388), and the win came at 54 559 against 45 445 (MEASURED 2026-11-17,
     bar-hota-troutfarm-ca-1 at 31ada7aa; with the agreement the lab again, and 45 445). A plant is for the rest of the
     game, so it waits for both readings. RESIDUAL: the default table buys no aircraft (impai_table.c,
     IMPAI_TABLE_HAND_INIT), so such an air plant makes constructors alone;
   - THE BUILD TECH (IMPAI_TINFO.ctech) fits the want: a tech-up takes only a plant above the seat's highest
     (IMPAI_DEC.ftop); a first or further plant only one at or below max(ftop, lo), lo the least among the
     candidates, so the economy's income gate stays the only way up and a mod whose cheapest plant already
     brings tech 2 still has a first plant.
   THE TECH-UP FIRST: a seat that wants both -- a further plant beside a tech-up that is due
   (impai_brain.c, economy) -- takes the tech-up's passes first and the further plant's only when they find
   none, so a full store never builds a third plant of tech 1 in place of the tech-up, and a seat with nothing
   above its highest tech is not held at its count by a tech-up no menu offers.
   The seat's menus and not the idle builder's: a builder's own menu would hide the plant it cannot build (an ARMCV
   sees only ARMAVP and ARMHP). A builder whose menu holds the choice builds it; one whose menu does not passes the
   factory rule, and the plant waits for a builder that offers it.
   THE UNLOCKS: the constructor types the seat's factories make of which it has no finished unit (plant_unlocks,
   the census's IMPAI_DEC.cons_done, at most PLANT_VIA). A plant only such a constructor builds is a candidate like
   any other, and when it is chosen the governor's next constructor is that type, at a factory that makes it
   (impai_econ_factories), once a decision and while none is a frame; the plant then waits for it. WHY: CORE's
   opening plant is CORVP and its governor walks the cheapest-army plant first, so the seat made CORCVs only and
   CORCK's CORALAB (+0.517) was no candidate: 6 of 7 CORE seats teched up to CORAVP at -0.396 (MEASURED
   2026-11-14, plantchoice r1 and r3). The governor's rules still bound every constructor: an unlock changes
   which type, never how many. So the unlocks are candidates only while the constructors are below cons_max, the
   count gov_cons tests: at the cap no constructor can come, and the best of the seat's own plants is taken.
   RESIDUAL: below the cap the governor's other rules can still hold the unlock back -- the army's share and the
   pressure -- and the plant waits while they do.
   THE KEPT UNLOCK (IMPAI_BRAIN.unlock): the choice runs only in a decision that wants a plant, and the wants are
   gates that lapse for a decision -- an energy stall, the hold, the steady income dipping under tech_m -- so an
   unlock read from this decision's choice alone came and went with them, and a factory the unlock is not on the
   menu of made its own constructor in between. So the choice's unlock is kept
   until the next decision that runs the choice, whose answer replaces it (0 when it waits for none), and is
   dropped as soon as it is no unlock: a decision that does not run the choice keeps it only while plant_unlocks
   still names it -- a constructor type on the menu of a factory of the seat's with no finished unit -- so it ends
   at the first finished unit of it, or with the last factory that makes it. BOUND: that test is one
   plant_unlocks a decision.

   THE BEST: the highest score, then a plant the seat's own builders build before one an unlock waits for, then the
   least value, then the lower type. The first plant (no factory of the seat's yet, frames included) is the least
   value among the plants with a land army, by the same rule as the score but with no values read, and the least
   value of all when none has one: its first purpose is the constructors, and the army it can make next (owner's
   decision, 2026-11-14) -- the least value alone put TA Zero's GoK on GoKT1AF, an air plant with no land army
   (MEASURED 2026-11-14). On a wet anchor the least value of all: the score ranks land armies,
   and a ring around an anchor below the sea may hold no site for a land plant (no bar seat-game's first plant was
   a shipyard, MEASURED 2026-11-14, so no bar start is wet). With no values every score ties and the choice is the
   least value. The runner-up is kept for the plant line. A tech-up whose best candidate scores below 0 still goes
   ahead (owner's decision, 2026-11-14): it brings the tech-2 constructors and economy, and THE ARMY ORDERS keep a
   plant whose army is poor here to constructors.
   THE ISLAND'S FIRST PLANT (IMPAI_DEC.plant_sea): on a dry anchor, when no candidate the first plant's pick may
   take (a build tech no higher than the seat's top factory's or the lowest candidate's, plant_pick) has a land
   army, at least one does, and the military judges the map naval (IMPAI_MIL.naval), the first plant is never an
   air plant while another is pickable, and is the sea plant when THE ISLAND'S PLANT ORDER says sea, built where
   the sea plant is (assign: choose_sea_plant, impai_build_sea_plant), while the level has
   counted no sea refusal (IMPAI_BRAIN.sea_refused); the least value of all stays the choice for a builder that
   offers no sea plant, and for every decision once one refusal is counted -- a search that orders none counts one
   in its own decision, a sea plant's job that fails counts one before the next decision's assignment
   (impai_brain.c, job_checks) --, so the first plant tries the sea once and then builds on land: a seat whose sea
   plant cannot be finished waits one failed job for its first plant, not the sixteen fail_t windows the sea
   plant's own want may spend. A water plant is no candidate on a dry anchor, since the ring holds no water site,
   so "the least value of all" reads the dry plants alone, and on an island none of them has an army that reaches.
   WHY: the owner's rule is the opening's constructors and the army it can make next, and on an island the sea
   army is the one the seat can send: on Gods of War the seat opened on a vehicle plant at GameTime 2 974, its
   shipyard came on the pacing at 9 552, and it ended at the cap with two ships and nothing attacked (MEASURED
   2026-11-17, exploit-naval-turtle at 5e4e9c24).

   WHY, MEASURED 2026-11-14 over 377 bar seat-games: the least value with the offer -- the highest classifier tech
   of a plant's units, a graph distance -- took CORE's hover plant as the tech-up in 167 of 170 seats (CORHP 1 883
   against CORAVP 2 006 and CORALAB 2 032), whose constructor builds nothing above tech 1, and its offer 2 ended the
   tech-up for good: no CORE seat built a plant of tech 2. */
#define FACTORY_LOOK 8
#define PLANT_MENU   256
#define PLANT_VIA    8          /* THE UNLOCKS: constructor types a pass looks through                       */
#define PLANT_LOOK   (2 * IMPAI_PLANT_CANDS)  /* plant menus a pass of THE CHOICE reads               */

#define PLANT_STARTS 16

#define BASE_LABELS  8          /* distinct labels base_label counts; a ninth and later one is not counted    */

/* class c's base component: the label most blocks within IMPAI_REACH_RINGS rings of block (bx, bz) carry, ties to
   the one met first in ring order -- the yards stand round the anchor, and one passable pocket next to it must not
   speak for the ground they stand on; 0 none; -1 the level has no labels for c. BOUND: (2 IMPAI_REACH_RINGS + 1)^2
   label reads and BASE_LABELS counters */
static int base_label(const IMPAI_REACH* r, unsigned c, int bx, int bz)
{
    int lab[BASE_LABELS], cnt[BASE_LABELS], n = 0, ring, i, k, dx, dz, best = -1;
    if (impai_reach_at(r, c, bx, bz) < 0) return -1;
    for (ring = 0; ring <= IMPAI_REACH_RINGS; ring++)
        for (i = 0; impai_ring_at(ring, i, &dx, &dz); i++) {
            const int l = impai_reach_at(r, c, bx + dx, bz + dz);
            if (l <= 0) continue;
            for (k = 0; k < n && lab[k] != l; k++) {}
            if (k == n) {
                if (n == BASE_LABELS) continue;
                lab[n] = l;
                cnt[n++] = 0;
            }
            cnt[k]++;
        }
    for (k = 0; k < n; k++)
        if (best < 0 || cnt[k] > cnt[best]) best = k;
    return best < 0 ? 0 : lab[best];
}

/* the seat's own start of st[0..ns): the one nearest the anchor, ties to the lower index */
static int own_start(const IMPAI_DEC* d, const WQ_START* st, int ns)
{
    const int64_t ax = (int64_t)d->in->st->ax * 16 + 8, az = (int64_t)d->in->st->az * 16 + 8;
    int own = 0, k;
    for (k = 1; k < ns; k++)
        if ((st[k].x - ax) * (st[k].x - ax) + (st[k].z - az) * (st[k].z - az) <
            (st[own].x - ax) * (st[own].x - ax) + (st[own].z - az) * (st[own].z - az))
            own = k;
    return own;
}

/* THE TARGETS' 32-px blocks into tx/tz, at most PLANT_STARTS + 1: 0 none */
static int reach_targets(const IMPAI_DEC* d, int* tx, int* tz)
{
    const IMPAI_MIL* mil = d->in->mil;
    const int known = impai_est_known(mil), isle = d->pos.island;
    WQ_START st[PLANT_STARTS];
    int ns = 0, own, k, n = 0;
    if ((isle || !known) && (ns = d->q->ops->starts(d->q, st, PLANT_STARTS)) >= 2) {
        own = own_start(d, st, ns);
        for (k = 0; k < ns; k++)
            if (k != own && impai_start_foe(d->in->view, st[k].seated) && !(isle && known && st[k].seated == 0)) {
                tx[n] = st[k].x >> 5;
                tz[n++] = st[k].z >> 5;
            }
        if (n && !isle) return n;
    }
    if (mil->ebx == IMPAI_NO_ANCHOR) return n;
    tx[n] = mil->ebx;
    tz[n] = mil->ebz;
    return n + 1;
}

static uint32_t reach_mask_of(IMPAI_DEC* d)
{
    const IMPAI_BRAIN_IN* in = d->in;
    int tx[PLANT_STARTS + 1], tz[PLANT_STARTS + 1], nt, k, ox, oz;
    unsigned c;
    if (d->reach_done) return d->reach_mask;
    d->reach_done = 1;
    d->reach_mask = 0xFFFFFFFFu;
    if (!in->reach || !in->mil || in->st->ax == IMPAI_NO_ANCHOR || !(nt = reach_targets(d, tx, tz)))
        return d->reach_mask;
    for (c = 0; c < WQ_MCLASSES; c++) {
        const int a = base_label(in->reach, c, in->st->ax >> 1, in->st->az >> 1);
        int any = 0;
        if (a < 0) continue;
        for (k = 0; k < nt && a > 0 && !any; k++)
            any = impai_reach_near(in->reach, c, (uint16_t)a, tx[k], tz[k], IMPAI_REACH_RINGS, &ox, &oz);
        if (!any) d->reach_mask &= ~(1u << c);
    }
    return d->reach_mask;
}

static int reaches(const IMPAI_DEC* d, uint32_t mask, unsigned type)
{
    const IMPAI_TINFO* t = &d->in->ti[type];
    return (t->flags & IMPAI_TF_VTOL) || t->mclass >= WQ_MCLASSES || (mask >> t->mclass & 1u);
}

/* THE METAL'S REACH. A constructor is worth its extractors only where it reaches the metal: the seat grows its
   income by the patches its constructors can stand at, and a map whose metal lies where the plants' constructors
   cannot go holds the seat to what its commander takes. So:
   - A CONSTRUCTOR TYPE REACHES THE METAL when an OPEN patch -- published, free of claims, failures and other
     players' buildings, on THE HELD GROUND (impai_build.c) -- has its anchor's block on the label of the type's
     class at the base (base_label: the label most blocks round the anchor carry; a VTOL type and a class with no
     labels reach every block) and an extractor of the type's own menu fits the patch's ground (choose_mex,
     impai_mex_at: a water extractor where the patch lies deep enough, the land one elsewhere).
   - THE SEAT IS SHORT of reach (impai_econ_metal_short) past its first FINISHED factory, with no plant frame
     standing -- a frame's constructors are not yet the seat's to judge, and a frame interrupted in the opening
     would otherwise read as a seat cut off from the metal on any map; THE ASSIST resumes a frame its builders
     can reach (impai_build.c), and RESIDUAL: one none resumes holds the reach off while it stands --, while
     MORE PATCHES LIE OPEN than
     the seat has extractors, built, framed or ordered, and neither a finished constructor of the seat's (the
     commander apart: THE COMMANDER'S REACH holds it near the anchor) nor a constructor type on the menu of one of
     its finished factories reaches one. The count is the seat's own measure of what it is cut off from: a patch
     on an island, or the last few under a cliff, against a base that holds the rest is not worth a plant, while
     a map whose metal lies mostly beyond reach leaves the seat with fewer extractors than open patches.
   - THE REACHING PLANT. While the seat is short and a plant on its builders' menus, of its top build tech or
     lower, makes a constructor that reaches the metal (impai_econ_reach_plant), a further plant is wanted
     whatever the income (impai_brain.c, economy), and THE CHOICE's further pass takes only such a plant
     (mr_only), whichever rule wanted it: a plant whose constructors reach no open patch adds nothing to the
     seat's metal, and a pass that skips the others before they take a candidate's place cannot run out of
     candidates on them.
   - THE GOVERNOR'S CONSTRUCTOR (choose_cons) is one that reaches the metal before one that does not, while more
     patches lie open than the seat has extractors and no finished constructor of the seat's reaches one.
   WHY, MEASURED 2026-11-15 on Steel Jungle, whose 43 metal patches are all WaterAquaOre lying 64 to 75 under the
   sea (sjmap.py over the core's load of the map): the land classes' content maps reach none of them, the
   commander -- amphibious -- took the one or two within its reach, and in round 3's eight p:L5 games ImpAI held
   one or two extractors for the whole game (a metal income of 2.7 to 8.4 a pass at the end) while the stock AI
   went to sea for six; ImpAI's plants were a vehicle plant and a lab, whose constructors reach no patch, and the
   hover plant's (CORCH, ARMCH) reaches all. The rule is the map's metal against the content's movement classes,
   so on a map whose land constructors reach the land patches it never fires until those are all taken.
   BOUND, a decision: the judgement once -- the published patches, IMPAI_CLUSTERS_HALF at most, and each finished
   factory's menu, one read -- and each constructor type judged at most once (IMPAI_MR_MEMO kept; a type past them
   is judged again when asked), each judgement one menu read of at most WQ_TYPES_MAX types, one base label of
   (2 IMPAI_REACH_RINGS + 1)^2 reads and the published patches, one claim, held, label and ground test each; THE
   REACHING PLANT at most PLANT_LOOK plant menus. RESIDUAL: a water-only plant (a shipyard) is no candidate on a
   dry anchor, as in THE CHOICE, so a seat whose only reaching constructor comes from a shipyard waits on the sea
   plant's own rules. */
static int cons_reaches_metal(IMPAI_DEC* d, unsigned type)
{
    const IMPAI_BRAIN_IN* in = d->in;
    const IMPAI_TINFO* t;
    IMPAI_MEX mx;
    int n, k, lab, v;
    if (type >= in->nti) return 0;
    for (k = 0; k < d->nmr; k++)
        if (d->mr_type[k] == type) return d->mr_val[k];
    t = &in->ti[type];
    n = d->q->ops->build_options(d->q, (int)type, d->menu2, WQ_TYPES_MAX);
    if (n <= 0 || !choose_mex(d, d->menu2, n, &mx)) {
        v = 0;
    } else {
        lab = !in->reach || (t->flags & IMPAI_TF_VTOL) || t->mclass >= WQ_MCLASSES
                  ? -1 : base_label(in->reach, t->mclass, in->st->ax >> 1, in->st->az >> 1);
        v = lab != 0 && impai_patch_open_to(d, t->mclass, lab, &mx);
    }
    if (d->nmr < IMPAI_MR_MEMO) {
        d->mr_type[d->nmr] = (uint16_t)type;
        d->mr_val[d->nmr++] = (uint8_t)v;
    }
    return v;
}

static void metal_judge(IMPAI_DEC* d)
{
    const IMPAI_BRAIN_IN* in = d->in;
    int i, k;
    if (d->mr_done) return;
    d->mr_done = 1;
    if (in->st->ax == IMPAI_NO_ANCHOR ||
        !(d->mr_open = impai_patch_open_to(d, 0, -1, NULL) > d->count[IMPAI_C_MEX] + d->pending[IMPAI_C_MEX]))
        return;
    for (k = 0; k < d->nbtype && !d->mr_units; k++)
        d->mr_units = (uint8_t)(in->ti[d->btype[k]].cat == IMPAI_C_CONS && cons_reaches_metal(d, d->btype[k]));
    for (i = 0; i < d->nfidle + d->nfbusy && !d->mr_units && !d->mr_make; i++) {
        const unsigned f = i < d->nfidle ? d->fidle[i].type : d->fbusy[i - d->nfidle].type;
        const int n = d->q->ops->build_options(d->q, (int)f, d->menu3, WQ_TYPES_MAX);
        for (k = 0; k < n && !d->mr_make; k++)
            d->mr_make = (uint8_t)(d->menu3[k] < in->nti && in->ti[d->menu3[k]].cat == IMPAI_C_CONS &&
                                   cons_reaches_metal(d, d->menu3[k]));
    }
}

int impai_econ_metal_short(IMPAI_DEC* d)
{
    if (d->done[IMPAI_C_FACTORY] < 1 || d->count[IMPAI_C_FACTORY] != d->done[IMPAI_C_FACTORY]) return 0;
    metal_judge(d);
    return d->mr_open && !d->mr_units && !d->mr_make;
}

/* plant `type`'s menu, read into plant[], holds a constructor that reaches the metal */
static int plant_reaches_metal(IMPAI_DEC* d, unsigned type, uint16_t* plant, int cap)
{
    const int np = d->q->ops->build_options(d->q, (int)type, plant, cap);
    int j;
    for (j = 0; j < np; j++)
        if (plant[j] < d->in->nti && d->in->ti[plant[j]].cat == IMPAI_C_CONS && cons_reaches_metal(d, plant[j]))
            return 1;
    return 0;
}

int impai_econ_reach_plant(IMPAI_DEC* d)
{
    const IMPAI_BRAIN_IN* in = d->in;
    const int wet = anchor_wet(d);
    uint16_t plant[PLANT_MENU];
    int k, j, looked = 0;
    for (k = 0; k < d->nbtype; k++) {
        const int n = d->q->ops->build_options(d->q, d->btype[k], d->menu3, WQ_TYPES_MAX);
        for (j = 0; j < n && looked < PLANT_LOOK; j++) {
            const unsigned t = d->menu3[j];
            if (t >= in->nti || in->ti[t].cat != IMPAI_C_FACTORY || ((in->ti[t].flags & IMPAI_TF_WATER) && !wet) ||
                impai_plant_off(d, (int)t) || in->ti[t].ctech > d->ftop)
                continue;
            looked++;
            if (plant_reaches_metal(d, t, plant, PLANT_MENU)) return 1;
        }
    }
    return 0;
}

/* the tech level the values are read at: the seat's highest build tech, at least 1, at most IMPAI_QTECH */
static unsigned value_tech(const IMPAI_DEC* d)
{
    const unsigned T = d->ftop > 1 ? d->ftop : 1u;
    return T < IMPAI_QTECH ? T : IMPAI_QTECH;
}

/* 1 when `type` is of a gated class with a value above 0, reaching by `mask` */
static int gated_reaching(const IMPAI_DEC* d, uint32_t mask, unsigned type)
{
    const IMPAI_TINFO* t;
    if (type >= d->in->nti) return 0;
    t = &d->in->ti[type];
    return t->klass < IMPAI_KS && (IMPAI_GATED >> t->klass & 1u) && t->value > 0.0f && reaches(d, mask, type);
}

/* the tech level THE CHOICE scores at (THE SCORE): the seat's, and a tech-up pass's (`up`) the level above it, at
   most IMPAI_QTECH. plant_ordered reads it with the pass that found the plant (IMPAI_DEC.plant_up), so the plant
   line's T is the one the scores were read at */
static unsigned choice_tech(const IMPAI_DEC* d, int up)
{
    const unsigned T = value_tech(d) + (up ? 1u : 0u);
    return T < IMPAI_QTECH ? T : IMPAI_QTECH;
}

/* S(P) over P's menu (THE SCORE); *army 1 when the menu holds a land army, a gated type that reaches, whatever the
   values. A type counts only when its weapons hit a target class the seat buys for (`want`, THE TARGETS BOUGHT
   FOR), the filter the army orders read the menus through (army_menu), so the choice never takes a plant for a
   type its factory would not buy -- a mod's land unit with waterweapons alone, against an enemy on land */
static float plant_score(const IMPAI_DEC* d, const uint16_t* menu, int n, unsigned T, uint32_t mask, unsigned want,
                         uint8_t* army)
{
    float s = IMPAI_Q_NONE;
    int k;
    *army = 0;
    for (k = 0; k < n; k++) {
        if (!gated_reaching(d, mask, menu[k]) || !(impai_type_hits(&d->in->ti[menu[k]]) & want)) continue;
        *army = 1;
        if (d->in->tv && d->in->tv[menu[k]].q[T - 1] > s) s = d->in->tv[menu[k]].q[T - 1];
    }
    return s;
}

/* THE GROUND (P6, the owner's rule of 2026-11-24): the kind of every plant THE CHOICE takes, the first included and
   a tech-up's, is the terrain's -- "on large flat maps, vehicles are favored. Kbots are better in rough terrain or
   hilly regions" --, measured on the way between the bases from the map's heights against the army's own climbing
   limits, never from a list of maps:
   - THE KIND of a plant: of its land army (plant_score's types), a K-bot plant when most are upright (WQ_DF_UPRIGHT,
     the unit data's walker), a vehicle plant when most are not; no kind -- judged as before -- when one of them
     hovers (canhover, IMPAI_TA_HOVER) or has no movement class, or the counts tie.
   - THE WAY: the straight line from the anchor to the enemy base's estimate (IMPAI_MIL.ebx, impai_mil.c: the
     enemy's structures, else a start), sampled every GROUND_STEP px (at most GROUND_ROWS + 1 rows) and at
     GROUND_SIDE px steps up to GROUND_HALF each side of it, a band 512 px wide; a sample off the map is no sample.
   - THE GOOD SHARE of movement class c: the share of the samples the class's content map holds good (worldq.h,
     passable: 3). The map is the engine's own judgement of the class's limits over the heights -- a cell whose
     2x2 rise passes the class's badslope is bad, past its maxslope blocked (tasim_class.c, ts_class_ground) -- and
     a unit's climbing limit is its class's: a named class replaces the unit's own maxslope (DISASSEMBLED,
     engine/keys.md, *Movement*). Read at first use, once a class a decision (IMPAI_DEC.ground_good).
   - THE STEEP SHARE: 1 less the vehicles' good share, the mean over THE PLANT'S ARMY -- the types the vehicle plant
     would build, not every type it offers -- of its types' classes' good shares (the best vehicle plant of the
     pass). The way is ROUGH when it is above IMPAI_GROUND_ROUGH.
   - THE GROUND'S PLANTS: in a pass that has candidates of both kinds, a rough way keeps the K-bot plants alone and
     a flat one the vehicle plants alone; THE BEST orders what is left, plants of no kind with them. THE BORDER
     (option 2 of the owner's word, 2026-12-02): a steep share within IMPAI_GROUND_BAND of IMPAI_GROUND_ROUGH keeps
     both kinds, so THE BEST -- the plants' units' values -- decides: a share 1 % past the line is no verdict on
     the ground. WHY: Painted Desert read 0.53 for retail's vehicles and 0.61-0.63 for Escalation's, and every one
     of Escalation's plants was a K-bot lab (MEASURED 2026-12-02, runs/engine-esc2).
   With no estimate, no anchor or no military there is no way, and the ground judges nothing. BOUND: at most
   (GROUND_ROWS + 1) x (2 GROUND_HALF + 1) passable reads of one cell a class, for the classes of the vehicle
   candidates' armies, at most WQ_MCLASSES a decision; a def read a type for its kind. */
#define GROUND_STEP  32
#define GROUND_ROWS  256
#define GROUND_HALF  2
#define GROUND_SIDE  128
enum { GK_NONE, GK_VEH, GK_KBOT };

static int ground_way(const IMPAI_DEC* d, int32_t* ax, int32_t* az, int32_t* ex, int32_t* ez)
{
    const IMPAI_MIL* m = d->in->mil;
    if (!m || m->ebx == IMPAI_NO_ANCHOR || d->in->st->ax == IMPAI_NO_ANCHOR) return 0;
    *ax = d->in->st->ax * 16 + 8;
    *az = d->in->st->az * 16 + 8;
    *ex = m->ebx * 32 + 16;
    *ez = m->ebz * 32 + 16;
    return 1;
}

static float ground_good(IMPAI_DEC* d, unsigned c)
{
    uint8_t cell[WQ_PASS_CAP(1, 1)];
    int32_t ax, az, ex, ez;
    int64_t dx, dz;
    uint32_t len;
    int rows, r, k, n = 0, good = 0;
    if (c >= WQ_MCLASSES) return 0.0f;
    if (d->ground_good[c] >= 0.0f) return d->ground_good[c];
    if (!ground_way(d, &ax, &az, &ex, &ez)) return d->ground_good[c] = 0.0f;
    dx = (int64_t)ex - ax;
    dz = (int64_t)ez - az;
    len = impai_isqrt((uint64_t)(dx * dx + dz * dz));
    rows = (int)(len / GROUND_STEP);
    if (rows < 1) rows = 1;
    if (rows > GROUND_ROWS) rows = GROUND_ROWS;
    for (r = 0; r <= rows; r++)
        for (k = -GROUND_HALF; k <= GROUND_HALF; k++) {
            const int64_t px = ax + dx * r / rows - (len ? dz * k * GROUND_SIDE / (int64_t)len : 0);
            const int64_t pz = az + dz * r / rows + (len ? dx * k * GROUND_SIDE / (int64_t)len : 0);
            const int64_t cx = px >> 4, cz = pz >> 4;
            if (px < 0 || pz < 0 || cx >= d->m.w || cz >= d->m.h ||
                !d->q->ops->passable(d->q, (int)c, (int)cx, (int)cz, 1, 1, cell, sizeof cell))
                continue;
            n++;
            good += cell[0] == 3;
        }
    return d->ground_good[c] = n ? (float)good / (float)n : 0.0f;
}

/* THE PLANT'S ARMY (option 1 of the owner's word, 2026-12-02): the land types the plant would build of menu[0..n),
   into out (at most GATE_BUILT), each once -- THE RAIDER'S PICK of its raider, scout and assault types that hit the
   dry ground (the rush's type and the prods' stock, rush_type), and, of each land line class (raider, assault,
   artillery), the type its buy takes before contact: the most value per metal at tech T with values (class_best),
   else the cheapest. Of the types plant_score reads: gated, reaching by `mask`, hitting a class `want` names.
   BOUND: two walks of the menu, one def read a type for the pick */
#define GATE_BUILT 4
static int plant_army(IMPAI_DEC* d, const uint16_t* menu, int n, uint32_t mask, unsigned want, unsigned T,
                      uint16_t* out)
{
    static const uint8_t LINE[] = { IMPAI_K_LRAIDER, IMPAI_K_LASSAULT, IMPAI_K_LARTY };
    const IMPAI_BRAIN_IN* in = d->in;
    uint16_t cand[PLANT_MENU];
    int k, j, nc = 0, no = 0, t;
    for (k = 0; k < n && nc < PLANT_MENU; k++) {
        const unsigned u = menu[k], kl = u < in->nti ? in->ti[u].klass : IMPAI_K_NONE;
        if (!gated_reaching(d, mask, u) || !(impai_type_hits(&in->ti[u]) & want) ||
            !(impai_type_hits(&in->ti[u]) & (1u << IMPAI_TG_DRY)))
            continue;
        if (kl == IMPAI_K_LRAIDER || kl == IMPAI_K_LSCOUT || kl == IMPAI_K_LASSAULT) cand[nc++] = (uint16_t)u;
    }
    if (!d->line_read) {
        d->line_speed = impai_line_speed(d->q, in->ti, in->nti);
        d->line_read = 1;
    }
    if ((t = impai_raider_pick(d->q, in->ti, in->nti, cand, nc, d->line_speed)) > 0) out[no++] = (uint16_t)t;
    for (j = 0; j < (int)sizeof LINE; j++) {
        t = -1;
        for (k = 0; k < n; k++) {
            const unsigned u = menu[k];
            if (!gated_reaching(d, mask, u) || in->ti[u].klass != LINE[j] || !(impai_type_hits(&in->ti[u]) & want))
                continue;
            if (t < 0 || (in->tv ? in->tv[u].q[T - 1] > in->tv[t].q[T - 1] : in->ti[u].value < in->ti[t].value))
                t = (int)u;
        }
        for (k = 0; t > 0 && k < no; k++)
            if (out[k] == t) t = -1;
        if (t > 0 && no < GATE_BUILT) out[no++] = (uint16_t)t;
    }
    return no;
}

/* THE KIND of the plant whose menu is menu[0..n) (GK_*); *good, read for a vehicle plant only (-1 otherwise), the
   mean good share of THE PLANT'S ARMY's classes, else of its whole land army as plant_score reads it */
static int ground_kind(IMPAI_DEC* d, const uint16_t* menu, int n, uint32_t mask, unsigned want, unsigned T,
                       float* good)
{
    int32_t ax, az, ex, ez;
    int k, na = 0, up = 0, kind;
    *good = -1.0f;
    for (k = 0; k < n; k++) {
        const IMPAI_TINFO* t;
        WQ_DEF def;
        if (!gated_reaching(d, mask, menu[k]) || !(impai_type_hits(&d->in->ti[menu[k]]) & want)) continue;
        t = &d->in->ti[menu[k]];
        if ((t->attack & IMPAI_TA_HOVER) || t->mclass >= WQ_MCLASSES || !d->q->ops->def(d->q, menu[k], &def))
            return GK_NONE;
        up += (def.flags & WQ_DF_UPRIGHT) != 0;
        na++;
    }
    kind = !na || 2 * up == na ? GK_NONE : 2 * up > na ? GK_KBOT : GK_VEH;
    if (kind == GK_VEH && ground_way(d, &ax, &az, &ex, &ez)) {
        uint16_t built[GATE_BUILT];
        const int nb = plant_army(d, menu, n, mask, want, T, built);
        float sum = 0.0f;
        if (nb > 0) {
            for (k = 0; k < nb; k++) sum += ground_good(d, d->in->ti[built[k]].mclass);
            *good = sum / (float)nb;
        } else {
            for (k = 0; k < n; k++)
                if (gated_reaching(d, mask, menu[k]) && (impai_type_hits(&d->in->ti[menu[k]]) & want))
                    sum += ground_good(d, d->in->ti[menu[k]].mclass);
            *good = sum / (float)na;
        }
    }
    return kind;
}

typedef struct PLANT_CAND { uint16_t type, via; uint8_t ctech, army, isle, air, gk; float s, g; } PLANT_CAND;

static unsigned targets_bought_for(IMPAI_DEC* d);

/* a before b in THE BEST's order; `scored` 0 ranks by the rest alone, and `armed` (the opening on dry ground) puts
   a plant with a land army first. A plant the seat's own builders build goes before one that waits for an unlock
   at an equal score, and always with no values, so the choice with no values is the least value among the plants
   the seat can build now */
static int plant_before(const IMPAI_DEC* d, const PLANT_CAND* a, const PLANT_CAND* b, int scored, int armed)
{
    const float va = d->in->ti[a->type].value, vb = d->in->ti[b->type].value;
    if (scored && a->s != b->s) return a->s > b->s;
    if (armed && a->army != b->army) return a->army;
    if (!a->via != !b->via) return !a->via;
    return va < vb || (va == vb && a->type < b->type);
}

static int type_bit(const uint32_t* bits, unsigned t) { return t < WQ_TYPES_MAX && (bits[t >> 5] >> (t & 31) & 1u); }

/* THE CONSTRUCTOR ROOM: 1 while the governor's caps leave room for another constructor -- below cons_max, and with
   the seat's finished commanders below att_eco under a persona that limits it (THE ATTENTION: the governor keeps
   no more builders than the seat keeps busy, and the attention counts the commander's economy jobs; counting the
   constructors alone kept one more than the attention ever lets work while the commander builds). One predicate for the governor (gov_cons) and THE UNLOCKS (plant_pick), so an unlock is a candidate only
   while the governor can make its constructor: with the unlocks admitted to cons_max and the governor stopping at
   att_eco, a plant that waited for an unlock between the two waited for ever, and while it stood no factory made a
   constructor (THE GOVERNOR). The pressure and the army's share still hold an unlock back below the caps, for as
   long as they last. */
static int cons_room(const IMPAI_DEC* d)
{
    const int64_t c = d->gov_c, att = d->in->persona->att_eco;
    return c < (int64_t)d->in->plan->cons_max && !(att && c + d->done[IMPAI_C_COMMANDER] >= att);
}

/* THE UNLOCKS: the constructor types on the menus of the seat's factory types (fidle, fbusy) of which it has no
   finished unit (IMPAI_DEC.cons_done), into via[], at most PLANT_VIA; their count */
static int plant_unlocks(IMPAI_DEC* d, uint16_t* via)
{
    const IMPAI_BRAIN_IN* in = d->in;
    uint16_t seen[IMPAI_GATE_TYPES];
    int nseen = 0, nv = 0, i, k, j;
    for (i = 0; i < d->nfidle + d->nfbusy && nseen < IMPAI_GATE_TYPES; i++) {
        const unsigned f = i < d->nfidle ? d->fidle[i].type : d->fbusy[i - d->nfidle].type;
        int n, dup = 0;
        for (j = 0; j < nseen; j++) dup |= seen[j] == f;
        if (dup) continue;
        seen[nseen++] = (uint16_t)f;
        n = d->q->ops->build_options(d->q, (int)f, d->menu3, WQ_TYPES_MAX);
        for (k = 0; k < n && nv < PLANT_VIA; k++) {
            const unsigned t = d->menu3[k];
            if (t >= in->nti || in->ti[t].cat != IMPAI_C_CONS || in->ti[t].value <= 0.0f || type_bit(d->cons_done, t))
                continue;
            for (j = 0, dup = 0; j < nv; j++) dup |= via[j] == t;
            if (!dup) via[nv++] = (uint16_t)t;
        }
    }
    return nv;
}

/* THE KEPT UNLOCK: the constructor the governor makes first this decision, 0 none (while one is a frame, none) */
static unsigned unlock_kept(IMPAI_DEC* d)
{
    IMPAI_BRAIN* st = d->in->st;
    if (d->plant_done) {
        st->unlock = d->plant_t || d->plant_tw ? d->plant_via : 0;
        st->unlock_plant = st->unlock ? (d->plant_t ? d->plant_t : d->plant_tw) : 0;
    } else if (st->unlock) {
        uint16_t via[PLANT_VIA];
        const int n = plant_unlocks(d, via);
        int k, still = 0;
        for (k = 0; k < n; k++) still |= via[k] == st->unlock;
        if (!still) st->unlock = st->unlock_plant = 0;
    }
    return type_bit(d->cons_frame, st->unlock) ? 0 : st->unlock;
}

/* a menu menu[0..n) that offers an air army type (a class of IMPAI_K_AIRMASK, a value above 0). BOUND: n reads */
static int menu_air(const IMPAI_DEC* d, const uint16_t* menu, int n)
{
    const IMPAI_BRAIN_IN* in = d->in;
    int k;
    for (k = 0; k < n; k++)
        if (menu[k] < in->nti && in->ti[menu[k]].klass < IMPAI_KS && (IMPAI_K_AIRMASK >> in->ti[menu[k]].klass & 1u) &&
            in->ti[menu[k]].value > 0.0f)
            return 1;
    return 0;
}

int impai_econ_air_plant(IMPAI_DEC* d, unsigned type)
{
    uint16_t plant[PLANT_MENU];
    int n;
    if (type >= d->in->nti || d->in->ti[type].cat != IMPAI_C_FACTORY || (d->in->ti[type].flags & IMPAI_TF_WATER))
        return 0;
    n = d->q->ops->build_options(d->q, (int)type, plant, PLANT_MENU);
    return n > 0 && menu_air(d, plant, n);
}

/* THE ISLAND'S PLANTS: 1 when plant type t, its menu menu[0..n), may be a plant past the seat's first on THE
   ISLAND: a plant placed on water only (IMPAI_TF_WATER), or an air plant (menu_air). A water plant is a candidate
   only on a wet anchor (THE CANDIDATES). BOUND: n menu reads */
static int island_plant(const IMPAI_DEC* d, unsigned t, const uint16_t* menu, int n)
{
    return (d->in->ti[t].flags & IMPAI_TF_WATER) || menu_air(d, menu, n);
}

/* THE ISLAND'S PLANT ORDER (the owner's decision, 2026-11-17): on an island the order of the plants is a
   calculation, not a fixed "sea, then air":
   - THE SEA FIRST when sea defences are needed -- an enemy on or under the water known (THE TARGETS KNOWN,
     impai_tg_known: FLOAT or UNDER) -- or the metal lies at sea: the water patches a sea plant's constructor
     reaches (cons_patches) are at least the island's;
   - A LAND PLANT FIRST when the island is big enough that its constructors pay: at least ISLE_PATCHES open
     patches of THE ISLAND a land plant's constructor's extractor fits, more than the sea's, and at least
     ISLE_BLOCKS blocks of THE ISLAND within ISLE_RINGS rings of the anchor. THE ISLAND is the base component
     (base_label) of THE ISLAND'S CLASS (isle_class), the class most of the content's land army types travel by,
     not the constructor's own: a hover or amphibious constructor's component spans the sea, and measured by it
     the sea's blocks and patches read as the island's. With no such class -- no labels, or no land army type on
     a labelled class -- the constructor's own class measures it. RESIDUAL: a sea plant whose constructor walks
     the land too (a floating hover plant's) counts the island's patches as the sea's, which only leans to the
     sea;
   - NEVER AN AIR PLANT FIRST (THE CANDIDATES' first plant), and aircraft eventually: on the island the plants past
     the first are the sea plant's while the seat holds fewer than ISLE_SEA_BEFORE_AIR sea plants or already has an
     air plant, and an air plant then -- or sooner, past one sea plant, under THE AIR PLANT FOR THE BLIND.
   Only the plants it can make count: a plant on a builder's menu of the seat's, its constructor one that builds
   an extractor; each plant type read once (looked[]), whatever builders offer it.
   WHY: "Air first is often a bad idea and extremely hard to pull off even for a human. Whether you
   have a land plant first really depends on the size of the island to know if it's worth it" (the owner,
   2026-11-17): on Gods of War, an island of four patches, the seat's land plant cost the metal of 1.4 destroyers
   (MEASURED 2026-11-17, exploit-naval-turtle at cc27da06), and an air plant makes constructors alone under the
   default table (IMPAI_TABLE_HAND_INIT buys no aircraft). A tie of the two counts is the sea's. Once a decision
   (IMPAI_DEC.isle_order). BOUND: the seat's builder types' menus, at most PLANT_LOOK distinct plants and a plant
   menu read each, each constructor counted once a side (ISLE_CONS kept; one past them is counted again) -- a menu
   read, a base label, at most (2 ISLE_SEA_RINGS + 1)^2 label reads and the published patches --, WQ_MCLASSES
   counts and one base label for THE ISLAND, and (2 ISLE_RINGS + 1)^2 label reads for the area. */
#define ISLE_SEA       1
#define ISLE_LAND      2
#define ISLE_SEA_RINGS 32       /* a constructor's water searched within 1 024 px of the anchor                */
#define ISLE_RINGS     48       /* the island measured within 1 536 px of the anchor                           */
#define ISLE_PATCHES   6        /* [hand-written: the bar's to move] more than the commander's opening takes   */
#define ISLE_BLOCKS    1024     /* [hand-written: the bar's to move] a 1 024 px square, a ninth of the window */
#define ISLE_SEA_BEFORE_AIR 2   /* [hand-written: the bar's to move]                                           */

/* THE AIR PLANT FOR THE BLIND (the owner's decision, 2026-11-17; research/notes/impai/decisions.md, *The air plant
   for the blind*): on the island, with one sea plant or more and no air plant, the air plant comes ahead of the next
   sea plant while all three hold:
   - an enemy area needs the air scout (impai_blind: THE BLIND SPOT, impai_mil.c);
   - THE WATER HELD: the seat's sea army value -- its sea classes' kspent, built, building and queued -- is above 0
     and at least WATER_HOLD_K times the most enemy sea army value seen lately (IMPAI_MIL.sea_held). A lost
     prediction does not count against it: the retreats an island seat meets are from what stands ashore -- the
     commander at its shore, the towers --, which is what the air scout is for, not the water war (MEASURED
     2026-11-17, exploit-naval-turtle at b54d27f3: a retreat at GameTime 8 460 from the shore, the second plant due
     at 8 587, no enemy ship seen);
   - the economy pays for it: no metal or energy stall, not in THE HOLD, and the income paying one more plant
     (THE PLANTS' FORECAST's plant_room, impai_brain.c).
   WHY: "When blind AND you safely control the water. Not much upside to seeing the island if you're losing the
   water war ... a heuristic that is not too safe but also a bit cautious, so that an air plant won't hobble your
   naval forces in the early game" (the owner, 2026-11-17). A recorded sea_held that is not a finite non-negative
   number, or a stamp past now, reads as the water not held. The figures are the writer's. */
#define WATER_HOLD_K  1.5f      /* [hand-written: the bar's to move] the sea army over the enemy's seen         */
static int air_for_blind(const IMPAI_DEC* d)
{
    const IMPAI_MIL* m = d->in->mil;
    float own = 0.0f;
    unsigned k;
    /* the posture is blind only with a military record (posture_read), so m is not NULL past this line */
    if (!d->pos.blind || d->sea_plants < 1 || d->air_plants) return 0;
    if (!(m->sea_held >= 0.0f && m->sea_held < 1e30f) || m->sea_held_t > d->now) return 0;
    for (k = IMPAI_K_SRAIDER; k <= IMPAI_K_SSCOUT; k++) own += d->kspent[k];
    if (!(own > 0.0f) || own < WATER_HOLD_K * m->sea_held) return 0;
    return !d->m_stall && !d->e_stall && !d->hold && d->plant_room;
}
#define ISLE_CONS      16

/* the open patches constructor type `type` reaches (THE METAL'S REACH, counted): on its class's component at the
   base (base_label) -- for a class with no block in the base's rings, a ship's at a dry anchor, the first
   labelled block within ISLE_SEA_RINGS rings --, those an extractor of its own menu fits; its class and label
   into *cls, *lab (-1: a VTOL or a class with no labels, every patch). With isle_c >= 0 the component is THE
   ISLAND instead, class isle_c's label isle_l (0: the anchor on none of its ground, no patch). Reads d->menu2. */
static int cons_patches(IMPAI_DEC* d, unsigned type, unsigned* cls, int* lab, int isle_c, int isle_l)
{
    const IMPAI_BRAIN_IN* in = d->in;
    const IMPAI_TINFO* t = &in->ti[type];
    const int n = d->q->ops->build_options(d->q, (int)type, d->menu2, WQ_TYPES_MAX);
    IMPAI_MEX mx;
    int l = -1, ring, i, dx, dz;
    *cls = t->mclass;
    *lab = -1;
    if (n <= 0 || !choose_mex(d, d->menu2, n, &mx)) return 0;
    if (isle_c >= 0) {
        *cls = (unsigned)isle_c;
        *lab = isle_l;
        return isle_l > 0 ? impai_patch_open_to(d, (unsigned)isle_c, isle_l, &mx) : 0;
    }
    if (in->reach && !(t->flags & IMPAI_TF_VTOL) && t->mclass < WQ_MCLASSES) {
        const int bx = in->st->ax >> 1, bz = in->st->az >> 1;
        l = base_label(in->reach, t->mclass, bx, bz);
        for (ring = IMPAI_REACH_RINGS + 1; l == 0 && ring <= ISLE_SEA_RINGS; ring++)
            for (i = 0; l == 0 && impai_ring_at(ring, i, &dx, &dz); i++) {
                const int v = impai_reach_at(in->reach, t->mclass, bx + dx, bz + dz);
                if (v > 0) l = v;
            }
        if (l == 0) return 0;
    }
    *lab = l;
    return impai_patch_open_to(d, t->mclass, l, &mx);
}

/* the blocks of class c's component `lab` within ISLE_RINGS rings of the anchor; a component of no labels (-1)
   reads as the whole window */
static int isle_blocks(const IMPAI_DEC* d, unsigned c, int lab)
{
    const int bx = d->in->st->ax >> 1, bz = d->in->st->az >> 1;
    int ring, i, dx, dz, n = 0;
    if (lab < 0 || !d->in->reach) return (2 * ISLE_RINGS + 1) * (2 * ISLE_RINGS + 1);
    for (ring = 0; ring <= ISLE_RINGS; ring++)
        for (i = 0; impai_ring_at(ring, i, &dx, &dz); i++)
            n += impai_reach_at(d->in->reach, c, bx + dx, bz + dz) == lab;
    return n;
}

/* THE ISLAND'S CLASS: the labelled class with the most of the content's land army types (IMPAI_REACH.land_w),
   ties to the lower; -1 none */
static int isle_class(const IMPAI_REACH* r)
{
    int c, best = -1;
    if (!r) return -1;
    for (c = 0; c < WQ_MCLASSES; c++)
        if ((r->present >> c & 1u) && r->land_w[c] && (best < 0 || r->land_w[c] > r->land_w[best])) best = c;
    return best;
}

static int isle_order(IMPAI_DEC* d)
{
    const IMPAI_BRAIN_IN* in = d->in;
    int ic, il;
    uint16_t plant[PLANT_MENU], ctype[ISLE_CONS], looked[PLANT_LOOK];
    int cnum[ISLE_CONS], clab[ISLE_CONS], cwet[ISLE_CONS];
    unsigned ccls[ISLE_CONS], land_cls = 0;
    int b, k, j, m, nm = 0, nl = 0, wet = 0, land = 0, land_lab = -1;
    if (d->isle_order) return d->isle_order;
    if (in->mil && (impai_tg_known(in->mil, d->now) & ((1u << IMPAI_TG_FLOAT) | (1u << IMPAI_TG_UNDER))))
        return d->isle_order = ISLE_SEA;
    ic = isle_class(in->reach);
    il = ic >= 0 ? base_label(in->reach, (unsigned)ic, in->st->ax >> 1, in->st->az >> 1) : -1;
    for (b = 0; b < d->nbtype; b++) {
        const int n = d->q->ops->build_options(d->q, d->btype[b], d->menu3, WQ_TYPES_MAX);
        for (k = 0; k < n && nl < PLANT_LOOK; k++) {
            const unsigned t = d->menu3[k];
            int np, water, seen = 0;
            if (t >= in->nti || in->ti[t].cat != IMPAI_C_FACTORY) continue;
            for (j = 0; j < nl; j++) seen |= looked[j] == t;
            if (seen) continue;
            looked[nl++] = (uint16_t)t;
            np = d->q->ops->build_options(d->q, (int)t, plant, PLANT_MENU);
            water = impai_water_plant(in, t);
            if (!water && menu_air(d, plant, np)) continue;
            for (j = 0; j < np; j++) {
                unsigned c = 0;
                int l = -1, p = 0;
                if (plant[j] >= in->nti || in->ti[plant[j]].cat != IMPAI_C_CONS) continue;
                for (m = 0; m < nm && (ctype[m] != plant[j] || cwet[m] != water); m++) {}
                if (m < nm) {
                    p = cnum[m];
                    c = ccls[m];
                    l = clab[m];
                } else {
                    if (builds_mex(d, plant[j]))
                        p = cons_patches(d, plant[j], &c, &l, water ? -1 : ic, il);
                    if (nm < ISLE_CONS) {
                        ctype[nm] = plant[j];
                        cwet[nm] = water;
                        cnum[nm] = p;
                        ccls[nm] = c;
                        clab[nm++] = l;
                    }
                }
                if (water) {
                    if (p > wet) wet = p;
                } else if (p > land) {
                    land = p;
                    land_cls = c;
                    land_lab = l;
                }
            }
        }
    }
    return d->isle_order = land >= ISLE_PATCHES && land > wet && isle_blocks(d, land_cls, land_lab) >= ISLE_BLOCKS
                               ? ISLE_LAND : ISLE_SEA;
}

static int choose_sea_plant(IMPAI_DEC* d, const uint16_t* menu, int n);

/* One pass of THE CHOICE, a tech-up's when `up`: its plant, 0 none, the constructor it needs first (THE UNLOCKS)
   into *via, 0 none, and its runner-up and their scores. A plant is read once (looked[]) and takes a candidate's
   place only when it passes the filters a single plant can fail -- its constructor, and a tech-up's build tech --
   so a plant that can never be chosen holds no place. BOUND: at most PLANT_LOOK plant menus read,
   IMPAI_PLANT_CANDS kept */
static int plant_pick(IMPAI_DEC* d, int waived, int up, uint16_t* via, uint16_t* next, float* s, float* next_s)
{
    const IMPAI_BRAIN_IN* in = d->in;
    const int wet = anchor_wet(d);
    const int scored = in->tv && !wet && d->count[IMPAI_C_FACTORY] > 0;
    const int armed = !wet && d->count[IMPAI_C_FACTORY] == 0;
    const unsigned T = choice_tech(d, up);
    const uint32_t mask = reach_mask_of(d);
    const int island = d->pos.island && d->count[IMPAI_C_FACTORY] > 0;
    const unsigned want = targets_bought_for(d);
    PLANT_CAND c[IMPAI_PLANT_CANDS];
    uint16_t plant[PLANT_MENU], src[IMPAI_SEA_BUILDERS + PLANT_VIA], looked[PLANT_LOOK];
    int nc = 0, nl = 0, b, k, j, best = -1, second = -1, keep = GK_NONE, nsrc = d->nbtype, nown = d->nbtype, isle_only = 0,
        no_air = 0;
    unsigned lo = 256, top, kinds = 0;
    float veh_good = -1.0f;
    memcpy(src, d->btype, (size_t)d->nbtype * sizeof src[0]);
    if (d->count[IMPAI_C_FACTORY] > 0 && cons_room(d)) nsrc += plant_unlocks(d, src + nsrc);
    for (b = 0; b < nsrc; b++) {
        const int n = d->q->ops->build_options(d->q, src[b], d->menu3, WQ_TYPES_MAX);
        if (island && b < nown && !d->plant_sea_menu && n > 0)
            d->plant_sea_menu = choose_sea_plant(d, d->menu3, n) != 0;
        for (k = 0; k < n && nc < IMPAI_PLANT_CANDS && nl < PLANT_LOOK; k++) {
            const unsigned t = d->menu3[k];
            int seen = 0, np, ok = 0;
            if (t >= in->nti || in->ti[t].cat != IMPAI_C_FACTORY) continue;
            for (j = 0; j < nl; j++) seen |= looked[j] == t;
            if (seen || ((in->ti[t].flags & IMPAI_TF_WATER) && !wet) || (!waived && impai_plant_off(d, (int)t)) ||
                (up && in->ti[t].ctech <= d->ftop))
                continue;
            looked[nl++] = (uint16_t)t;
            np = d->q->ops->build_options(d->q, (int)t, plant, PLANT_MENU);
            for (j = 0; j < np && !ok; j++)
                ok = plant[j] < in->nti && in->ti[plant[j]].cat == IMPAI_C_CONS && builds_mex(d, plant[j]);
            if (!ok || (d->mr_only && !up && !plant_reaches_metal(d, t, plant, PLANT_MENU))) continue;
            c[nc].type = (uint16_t)t;
            c[nc].via = (uint16_t)(b < nown ? 0 : src[b]);
            c[nc].ctech = in->ti[t].ctech;
            c[nc].s = plant_score(d, plant, np, T, mask, want, &c[nc].army);
            c[nc].gk = (uint8_t)ground_kind(d, plant, np, mask, want, T, &c[nc].g);
            c[nc].air = (uint8_t)(!(in->ti[t].flags & IMPAI_TF_WATER) && menu_air(d, plant, np));
            c[nc].isle = (uint8_t)(island && island_plant(d, t, plant, np));
            if (c[nc].ctech < lo) lo = c[nc].ctech;
            nc++;
        }
    }
    /* the build tech a further plant may have: the seat's highest, or the least among the candidates while the
       want is THE PLANTS' FORECAST's level-1 plant (plant_lv1) */
    top = !up && d->plant_lv1 && lo < 256 ? lo : d->ftop > lo ? d->ftop : lo;
    if (armed && !up) {
        int pickable = 0, ground = 0;
        for (k = 0; k < nc; k++) {
            if (c[k].ctech > top) continue;
            if (c[k].army) break;
            pickable = 1;
            ground |= !c[k].air;
        }
        /* THE ISLAND'S FIRST PLANT by THE ISLAND'S PLANT ORDER, and never an air plant while another is pickable */
        no_air = pickable && k == nc && ground;
        d->plant_sea = pickable && k == nc && d->pos.naval == 1 && isle_order(d) == ISLE_SEA;
    }
    if (island) {
        int air = 0;
        for (k = 0; k < nc; k++)
            if ((up || c[k].ctech <= top) && c[k].army) break;
        isle_only = k == nc;
        /* THE ISLAND'S PLANT ORDER past the first plant: a land plant while the seat has none on an island big
           enough for one; else the sea plant, then an air plant once the seat holds ISLE_SEA_BEFORE_AIR sea
           plants and none of air */
        if (isle_only && isle_order(d) == ISLE_LAND &&
            (int)d->count[IMPAI_C_FACTORY] - (int)d->sea_plants - (int)d->air_plants <= 0) {
            isle_only = 0;
            no_air = 1;
        }
        for (k = 0; k < nc && isle_only; k++)
            air |= c[k].isle && c[k].air && (up || c[k].ctech <= top);
        if (!up) {
            const int sea = isle_only && (d->sea_plants < ISLE_SEA_BEFORE_AIR || d->air_plants || !air);
            d->plant_air_blind = sea && air && air_for_blind(d);
            d->plant_sea = sea && !d->plant_air_blind;
        }
    }
    /* THE AIR PLANT FOR THE BLIND picks among the air plants alone: the sea plant is placed by its own search
       (assign's plant_sea branch), never by the ring, so a shipyard that out-ranks the air plant is no candidate
       here. BOUND: plant_air_blind is set only when `air` found an island air candidate under the same ctech
       bound, so the pass always has one */
    const int air_only = !up && d->plant_air_blind;
#define PLANT_SKIP(k) ((!up && c[k].ctech > top) || (isle_only && !c[k].isle) || (no_air && c[k].air) || \
                       (air_only && !c[k].air))
    /* THE GROUND'S PLANTS: the steep share by the best vehicle plant the pass may take, and the kind it keeps */
    for (k = 0; k < nc; k++) {
        if (PLANT_SKIP(k) || !c[k].gk) continue;
        kinds |= 1u << c[k].gk;
        if (c[k].gk == GK_VEH && c[k].g >= 0.0f && (veh_good < 0.0f || c[k].g > veh_good)) veh_good = c[k].g;
    }
    if (kinds == (1u << GK_VEH | 1u << GK_KBOT) && veh_good >= 0.0f &&
        fabsf(1.0f - veh_good - IMPAI_GROUND_ROUGH) > IMPAI_GROUND_BAND)
        keep = 1.0f - veh_good > IMPAI_GROUND_ROUGH ? GK_KBOT : GK_VEH;
    d->ground_steep = veh_good >= 0.0f ? 1.0f - veh_good : -1.0f;
    d->ground_keep = (uint8_t)keep;
    for (k = 0; k < nc; k++) {
        if (PLANT_SKIP(k) || (keep && c[k].gk && c[k].gk != keep)) continue;
        if (best < 0 || plant_before(d, &c[k], &c[best], scored, armed)) {
            second = best;
            best = k;
        } else if (second < 0 || plant_before(d, &c[k], &c[second], scored, armed))
            second = k;
    }
#undef PLANT_SKIP
    *via = best >= 0 ? c[best].via : 0;
    *next = second >= 0 ? c[second].type : 0;
    *s = best >= 0 ? c[best].s : IMPAI_Q_NONE;
    *next_s = second >= 0 ? c[second].s : IMPAI_Q_NONE;
    return best >= 0 ? c[best].type : 0;
}

static int on_menu(const uint16_t* menu, int n, unsigned type);

/* THE AIR PLANT TAKES THE ENERGY BUILDER (the owner's decision, 2026-11-17; decisions.md, *The air plant for the
   blind*): 1 when jobbed builder i may be taken off its job for the air plant for the blind -- its job a BUILD of an
   energy type (wind, solar, any IMPAI_C_ENERGY) not given in this decision, no energy stall, and its far record not
   holding it from plants. In a stall the energy build stands (the owner's exception); air_for_blind holds in no
   stall either, so the clause here is the rule stated where it applies, not its only guard */
static int energy_leaver(const IMPAI_DEC* d, int i)
{
    const IMPAI_BRAIN_IN* in = d->in;
    const IMPAI_JOB* j = &in->job[d->jobbed[i].slot];
    return !d->e_stall && j->kind == IMPAI_JOB_BUILD && j->build < in->nti && in->ti[j->build].cat == IMPAI_C_ENERGY &&
           j->since != d->now && !impai_far(d, &d->jobbed[i]);
}

/* the air plant for the blind let go: the decision's plant is the sea plant, as before the rule */
static void air_let_go(IMPAI_DEC* d)
{
    d->plant_air_blind = 0;
    d->plant_sea = 1;
}

/* THE CHOICE, once a decision: the plant, else the waived pass's (the cramped exit, THE PLANT'S FALLBACK); the
   tech-up's two passes first when it is due, then the further plant's when that is wanted too (THE TECH-UP
   FIRST). At most four passes.
   The air plant for the blind is let go for the sea plant, when air_take placed it nowhere, by the ladder (assign). */
static void plant_choice(IMPAI_DEC* d)
{
    uint16_t next, via;
    float s, next_s;
    int up;
    d->plant_done = 1;
    for (up = d->want_tech ? 1 : 0; up >= 0 && (up || d->want_factory); up--) {
        d->plant_up = up;
        d->plant_t = (uint16_t)plant_pick(d, 0, up, &d->plant_via, &d->plant_next, &d->plant_s, &d->plant_next_s);
        if (d->plant_t) return;
        d->plant_tw = (uint16_t)plant_pick(d, 1, up, &via, &next, &s, &next_s);
        if (!d->plant_tw) continue;
        d->plant_via = via;
        d->plant_next = next;
        d->plant_s = s;
        d->plant_next_s = next_s;
        return;
    }
}

static int on_menu(const uint16_t* menu, int n, unsigned type)
{
    int k;
    for (k = 0; k < n; k++)
        if (menu[k] == type) return 1;
    return 0;
}

/* the plant ordered, for the plant line (IMPAI_BRAIN_OUT.plant*), before the wants are cleared */
static void plant_ordered(IMPAI_DEC* d, int type)
{
    IMPAI_BRAIN_OUT* o = d->out;
    o->plant = (uint16_t)type;
    o->plant_next = d->plant_next;
    o->plant_s = d->plant_s;
    o->plant_next_s = d->plant_next_s;
    o->plant_want = (uint8_t)(d->count[IMPAI_C_FACTORY] == 0 ? 1 : d->plant_up ? 3 : 2);
    o->plant_T = (uint8_t)choice_tech(d, d->plant_up);
    o->plant_reach = reach_mask_of(d);
    o->ground_steep = d->ground_steep;
    o->ground_keep = d->ground_keep;
    d->in->st->com_plant_t = d->in->st->com_plant_last = 0;
}

/* THE PLANT WALK'S TRACE (impai.h): the decision keeps the first builder's walk of the base ring, and with no
   walk the first builder's answer */
static void plantwalk_keep(IMPAI_DEC* d, const IMPAI_PLANTWALK* w)
{
    IMPAI_PLANTWALK* o = &d->out->walk;
    if (!o->set || (o->exit < IMPAI_PW_LEFT && w->exit >= IMPAI_PW_LEFT)) *o = *w;
}

/* THE SEA PLANT's type: the least value among the menu's water factories (impai_water_plant) whose own menu
   offers a sea army type (klass IMPAI_K_SRAIDER..IMPAI_K_SAA, a value above 0), ties to the lower type; at most
   FACTORY_LOOK candidates examined, each a menu read of at most PLANT_MENU types. Writes neither d->menu nor
   d->menu2. Sea army types are bought only where a factory offers them (THE ARMY ORDERS), so this is the plant
   that can make them. */
static int choose_sea_plant(IMPAI_DEC* d, const uint16_t* menu, int n)
{
    const IMPAI_BRAIN_IN* in = d->in;
    uint16_t plant[PLANT_MENU];
    int k, j, best = 0, looked = 0;
    for (k = 0; k < n && looked < FACTORY_LOOK; k++) {
        const int t = menu[k];
        int np, ok = 0;
        if (!impai_water_plant(in, (unsigned)t)) continue;
        if (best && (in->ti[t].value > in->ti[best].value || (in->ti[t].value == in->ti[best].value && t > best))) continue;
        looked++;
        np = d->q->ops->build_options(d->q, t, plant, (int)(sizeof plant / sizeof plant[0]));
        for (j = 0; j < np && !ok; j++)
            ok = plant[j] < in->nti && in->ti[plant[j]].klass >= IMPAI_K_SRAIDER && in->ti[plant[j]].klass <= IMPAI_K_SAA &&
                 in->ti[plant[j]].value > 0.0f;
        if (ok) best = t;
    }
    return best;
}

int impai_econ_sea_able(IMPAI_DEC* d)
{
    int k, n;
    for (k = 0; k < d->nbtype; k++)
        if ((n = d->q->ops->build_options(d->q, d->btype[k], d->menu, WQ_TYPES_MAX)) > 0 && choose_sea_plant(d, d->menu, n))
            return 1;
    return 0;
}

/* an anti-air structure: the cheapest of the menu's (impai_aa_struct), ties to the lower type */
static int choose_aa(IMPAI_DEC* d, const uint16_t* menu, int n)
{
    const IMPAI_BRAIN_IN* in = d->in;
    int k, best = 0;
    for (k = 0; k < n; k++) {
        const int t = menu[k];
        if (!impai_aa_struct(in, (unsigned)t)) continue;
        if (!best || in->ti[t].value < in->ti[best].value || (in->ti[t].value == in->ti[best].value && t < best))
            best = t;
    }
    return best;
}

/* THE GROUND DEFENCES. While THE PRESSURE stands at the base (impai_mil.c) the ladder builds a ground defence
   (impai_def_struct) before an anti-air structure: one, and one more for each def_v of pressing value, at most
   def_max (impai_brain.c, economy), on the ring site nearest THE DEFENCE'S POINT, the anchor moved rally_px
   towards the pressing member (impai_build_def). Its site and its walk obey the ring's threat rules like any
   other: a site inside known ground threat is skipped, so the tower stands at the threat's edge, and a missile
   tower's range covers it from there. No defence is built before a raid: the governor's army is the seat's
   answer to what it has not seen yet.
   THE TYPE is the one worth most against what the seat sees, by cost:
       score(t) = sum over the picture's enemy types e of share_e x rate(t, e) x [reach_t >= reach_e] / value_t
   with rate the fight predictor's pair rate (HP a tick), share the seen enemy mobile value's, reach the ground
   reach (IMPAI_THREAT.hit_range) and value the type's. A tower the enemy outranges takes its damage and returns
   none, so its rate counts only against what it outranges. Ties to the lower type; a water-only type only on a
   wet anchor; only a score above 0 qualifies, so with no picture or no predictor no defence is built. No unit
   list: a mod's towers are scored by the same rule.
   THE TOWER IS NO DEARER THAN THE RAID: the best-scoring type among those whose metal cost the store holds now
   and whose value is at most the pressing value (IMPAI_MIL.press_v, the stamp's); with none, the cheapest type
   that scores, ties to the higher score and then the lower type. A defence answers a raid that is there now: a
   tower the store cannot pay comes up after the raid has done its work and holds the store at 0 until then, and
   one worth more than the raid costs more than the raid can take. Mobile units are the base's answer to a raid
   (THE HOME STOCK, impai_brain.c's BASE row); in the stock game only the missile tower pays for itself (the
   owner, 2026-11-29), which the score takes among the cheap ones. WHY: CORE's commander took the plasma battery (CORPLAS) for the light laser tower in
   20 of 22 CORE ground defences of twelve games, the BASE seat's metal at 0 from GameTime 6 300 with two of its
   frames standing and its income at 1.2-2.3 (MEASURED 2026-11-29, runs/engine-4c2 and the simulator's Full Moon
   twin; the score is per value, which a dear tower's rate carries). OFFLINE, against the opponent's T1 lab and vehicle-plant
   army at equal shares: retail ARM takes ARMRL (7.19 against ARMLLT 6.57), CORE CORRL (7.32 against CORLLT
   4.91), the LLT winning both without the reach term; Total Mayhem ARM ARMRL, CORE CORHLT (6.99 against CORRL
   6.84); ProTA ARM ARMRL, CORE CORPLAS.
   WHY, MEASURED: 895 constructor frames killed on the yard at the bar's second start (2026-11-13), and no seat
   ever built a ground defence. BARb's AiMakeDefence answers a mobile threat with a tower, read for its design
   only (GPL v2: no code taken). BOUND: def_max, at most 4 (impai_brain_test.c, check_plan); the score walks the
   menu (WQ_TYPES_MAX) x the picture (IMPAI_PIC_ENEMY). */
static int choose_def(IMPAI_DEC* d, const uint16_t* menu, int n)
{
    const IMPAI_BRAIN_IN* in = d->in;
    const IMPAI_PICTURE* pic = in->mil ? &in->mil->pic : NULL;
    const uint32_t ne = pic && pic->ne <= IMPAI_PIC_ENEMY ? pic->ne : 0;
    const int wet = anchor_wet(d);
    const float press_v = in->mil ? in->mil->press_v : 0.0f;
    float best_s = 0.0f, low_s = 0.0f, low_m = 0.0f;
    int k, best = 0, low = 0;
    uint32_t e;
    if (!in->pred || !in->pred->rate || !ne) return 0;
    for (k = 0; k < n; k++) {
        const int t = menu[k];
        WQ_DEF_ECON ec;
        float s = 0.0f, cost;
        if (!impai_def_struct(in, (unsigned)t) || !(in->ti[t].value > 0.0f)) continue;
        if ((in->ti[t].flags & IMPAI_TF_WATER) && !wet) continue;
        for (e = 0; e < ne; e++) {
            const unsigned et = pic->e[e].type;
            if (et >= (unsigned)in->view->ntypes || !(pic->e[e].share > 0.0f)) continue;
            if (in->view->threat[t].hit_range >= in->view->threat[et].hit_range)
                s += pic->e[e].share * in->pred->rate(in->pred->ctx, (uint16_t)t, (uint16_t)et);
        }
        s /= in->ti[t].value;
        if (!(s > 0.0f)) continue;
        cost = d->q->ops->def_econ(d->q, t, &ec) && ec.cost_m >= 0.0f && ec.cost_m <= FLT_MAX ? ec.cost_m : FLT_MAX;
        if (cost <= d->e.metal && in->ti[t].value <= press_v && (s > best_s || (s == best_s && t < best))) {
            best_s = s;
            best = t;
        }
        if (!low || cost < low_m || (cost == low_m && (s > low_s || (s == low_s && t < low)))) {
            low_m = cost;
            low_s = s;
            low = t;
        }
    }
    return best ? best : low;
}

/* THE SENSORS. Past its sight a seat knows only its radar and sonar contacts (tagpu_worldq.c, THE SEAT'S RADAR
   PASS: its own acquisition's), which feed its picture, the threat maps, the lead's evidence and the hunts; its
   commander's and its army's own distances reach little past their sight. So once its tech_plants plants are
   finished the ladder stands sensor structures (impai_sensor_struct) by COVERAGE, NOT BY COUNT: a point is covered when it lies
   within three quarters of the distance of a building of the seat's with a sensor of its kind, built, framed or
   ordered (the census, sens: a plant with a radar covers too), and the want (impai_brain.c, sensor_want) is the
   first point not covered of: the anchor; the finished extractors, nearest the anchor first; the front, the
   anchor moved half way to the estimate of the enemy base, at most base_r; on a map with water a sea army class
   can use, the anchor for sonar. One a decision, at most sensor_max standing, none in a stall or the hold, and a
   tower lost is wanted again by the same rule. ONE TRY A DECISION: the first builder that tries the want ends it,
   ordered or not, so a point no site serves does not spend every builder's site tests; the commander tries the
   base ring alone and leaves the want to a constructor. A sensor is no army: the classes are mobile types', and
   a sensor stands where it is built. THE PLANTS FIRST: the plants the
   pacing asks for are the economy's, and a sensor bought before them delayed them -- the second plant 960 and 1740
   ticks later on Red Triangle ac-1 and Trout Farm ca-1 with the want past the first factory (MEASURED 2026-11-15,
   b5's two yard games to 12 000).
   THE TYPE is the menu's sensor of the want's kind with the most coverage per value, distance^2 / value, ties to
   the lower type, whose energy upkeep (energyuse) the seat's flows pay -- income less spending, before it is
   built; once it runs, its upkeep is in the spending the energy rung keeps the income above (THE LADDER, 1.1
   times energy_out) --, and a water-only type only on a wet anchor, where it takes the base ring alone. No unit
   list: a content's sensors are its types with a radardistance or a sonardistance and no weapon.
   THE SITE (impai_build.c, impai_build_sensor) covers the point BY CONSTRUCTION: a site whose footprint centre
   lies past three quarters of the type's distance from the point is never taken. The base ring's sites first,
   nearest the point first; then a ring around the point itself, on held ground only.
   WHY: the brain had no rule for a sensor, and no seat ever built one (MEASURED 2026-11-15: the owner's game of
   three Hard seats at 57d39d71, 20 minutes, no radar built), so beyond its sight a seat knew what its commander's
   own radar reached. BOUND: the menu (WQ_TYPES_MAX), one economy-keys read for each sensor type of it. */
static int choose_sensor(IMPAI_DEC* d, const uint16_t* menu, int n)
{
    const IMPAI_BRAIN_IN* in = d->in;
    const float room = d->e.energy_in - d->e.energy_out;
    const int wet = anchor_wet(d);
    float best_s = 0.0f;
    int k, best = 0;
    for (k = 0; k < n; k++) {
        const int t = menu[k];
        const IMPAI_TINFO* ti;
        WQ_DEF_ECON e;
        uint32_t r;
        float s;
        if (!impai_sensor_struct(in, (unsigned)t)) continue;
        ti = &in->ti[t];
        r = d->want_sensor == IMPAI_SENSE_SONAR ? ti->sonar : ti->radar;
        if (!r || !(ti->value > 0.0f)) continue;
        if ((ti->flags & IMPAI_TF_WATER) && !wet) continue;
        if (!d->q->ops->def_econ(d->q, t, &e) || !(e.energyuse <= 0.0f || e.energyuse <= room)) continue;
        s = (float)r * (float)r / ti->value;
        if (s > best_s || (s == best_s && best && t < best)) {
            best_s = s;
            best = t;
        }
    }
    return best;
}

/* a factory's constructor: the most workertime per value among those whose own menu holds an extractor; while more
   patches lie open than the seat has extractors and no finished constructor of the seat's reaches one, a
   constructor that reaches the metal before one that does not (THE METAL'S REACH) */
static int choose_cons(IMPAI_DEC* d, const uint16_t* menu, int n)
{
    const IMPAI_BRAIN_IN* in = d->in;
    int k, best = 0, best_r = 0, pref;
    metal_judge(d);
    pref = d->mr_open && !d->mr_units;
    for (k = 0; k < n; k++) {
        const int t = menu[k];
        const IMPAI_TINFO* ti;
        float lhs, rhs;
        int r;
        if (t >= (int)in->nti || in->ti[t].cat != IMPAI_C_CONS || in->ti[t].value <= 0) continue;
        ti = &in->ti[t];
        r = pref && cons_reaches_metal(d, (unsigned)t);
        if (best && r != best_r) {
            if (r < best_r) continue;
        } else if (best) {
            lhs = (float)ti->workertime * in->ti[best].value;
            rhs = (float)in->ti[best].workertime * ti->value;
            if (lhs < rhs || (lhs == rhs && t > best)) continue;
        }
        if (builds_mex(d, t)) {
            best = t;
            best_r = r;
        }
    }
    return best;
}

/* ---- 4. the builders ---- */

/* A METAL MAP (impai_metal_map): the threshold is 255 (SurfaceMetal, game state +0xD30, held to 255), so no cell can stand above
   it and the patch scan publishes no patch; the loader seeds every cell with the
   background (0x4839B3..0x4839E6, engine/map.md), and an extractor yields extractsmetal x its footprint's metal
   wherever it stands. Core Prime Industrial Area is one: SurfaceMetal 255, no metal feature, every cell 255.
   The stock AI places its extractors there by its general site search: it takes the spot search only when
   SurfaceMetal is below a draw of 0x4B6C30(255), 0..254 (0x40C150..0x40C16C), and the general search 0x40A5D0
   refuses a site only when its footprint holds more than twice the background over its area
   (0x40A5EC..0x40A602, 0x40A76F), which a footprint of 255s never does (DISASSEMBLED). So does ImpAI: the
   extractor goes to the base ring like any other building, and the ladder alone decides how many. */
int impai_metal_map(const IMPAI_DEC* d) { return d->m.threshold >= 255; }

/* THE LADDER for builder b, the first rule with a type in b's menu and a site winning; a rule that finds no
   site falls through. A HELPER (a builder assisting) answers the rules of a want the seat has now -- the stall's
   energy, the plant (the sea plant, the next factory or the tech-up), the ground defence and the anti-air -- and
   the reclaim, and keeps its assist for the rest: a help adds its build power to work under way, which is worth
   more than an extractor or an energy building the ladder would pace anyway, while a want waits for a builder, and
   a seat whose constructors all help -- the factories' products, frame after frame -- otherwise answers none of
   them. impai_econ_assign asks a helper only while one of those wants stands. The second
   is the factory: while the seat wants its sea plant (impai_brain.c, economy) a builder whose menu offers one
   searches for its site, and a land plant waits; a search that finds no site for any sea plant ends the want,
   so the next factory is a land one, in the same decision. A builder with no sea plant on its menu builds no
   factory while the want lasts: another builder offers one (impai_econ_sea_able). A builder whose far record is
   live takes neither rule (impai_brain.c, THE FAR RECORD), so the plant goes to one that can walk. An
   extractor's site is a patch, or on a metal map the ring, and its type is the one for the ground there -- the
   patch's centre, or on a metal map the anchor (impai_build.c, THE EXTRACTOR FOR THE PATCH). A constructor
   with no patch left for it -- none free, reachable on its class, unthreatened and with an extractor of its
   menu for its ground -- is asked the rungs below, so a patch it can never reach or build on does not keep it home.
   THE RECLAIM (impai_build.c) is asked twice, each time for a feature worth more than what the builder would
   do instead, and never before the plants or the seat's first open_mex extractors:
   - BEFORE AN EXTRACTOR, once open_mex are finished: a feature wins over the extractor b has a site for when it
     pays b more metal a tick than an extractor makes, the seat's steady metal income a pass (impai_brain.c,
     THE STEADY INCOME) over its finished extractors (the share pm_in projects by) over the pass's 30 ticks
     (engine/weapons.md, The settle). A
     reclaim pays in ticks what an extractor makes in minutes -- the countdown has no worker-time term and runs
     about half a tick a metal (engine/orders.md) -- so while the store has room a builder clears the features near it
     first; a full store makes every feature worth nothing, and the extractors come back.
   - BEFORE THE BUILDINGS THAT SPEND, while the seat is short of metal (impai_brain.c, economy: m_short): any
     feature with worth, ahead of energy, makers and the assist (for a builder with no menu, the
     assist alone). A helper's assist is a build's help, so a seat short of metal takes a helper to a feature as
     well.
   IN A SURPLUS THE METAL PRODUCERS WAIT, past the opening (surplus_waits): the extractor rule (its reclaim before
   the extractor included) and the maker rule are skipped while the store is at SURPLUS_FRAC of its maximum or
   more (impai_brain.c, hold_read) AND the income already pays for a further plant -- THE PLANTS' FORECAST's room
   (plant_room), or THE PLANT'S PRICE's overflow, the seat making a busy plant's request a pass more than it asks
   (impai_brain.c, economy). While the store is at its maximum the economy pass adds every further unit of
   metal to MetalWasted, the double at player +0xD4, holding the store +0x98 to the storage +0xA8
   (0x401AF0..0x401B27, DISASSEMBLED), so an extractor or a maker built then adds only waste. The
   ladder reaches energy first, at its unchanged target, then the assist, which helps the factories'
   products and adds its worker time to the spending. ONE THRESHOLD, NO HYSTERESIS: below SURPLUS_FRAC the
   extractors come back by the same test. Its 80 % is a chosen margin below the full store, where nothing is
   wasted yet, so the producers wait before the waste begins rather than after.
   INVARIANT, a bound: whenever the extractor and maker rules wait, the seat already makes more metal than it asks
   by every plant's draw and the next one's or by a busy plant's measured request (impai_brain.c, IN A SURPLUS THE FACTORIES
   ARE PACED BY WHAT THEY SPEND), so the full store has a spender: the next plant, the energy it waits for
   (plant_e_need), or the factories standing, which the governor keeps busy as the persona's actions allow. Below
   that income no plant comes, the extractors are the only way to it, and they never wait; with no factory asking
   metal -- one waiting at its yard -- there is no price, and they never wait either.
   WHY THE INCOME AND NOT THE STORE ALONE: the waste the rule is for is a flow, income above spending, and a store is
   a level. On Trout Farm a seat with one factory and an income of 3.3-3.8 a pass against the plant's 8 kept its
   store full on reclaim payouts (4 887 of 10 929 metal by GameTime 52 207) while its one factory waited on a
   blocked yard (THE YARD, impai_brain.c), so it never built its second extractor and held one for 40 000 ticks
   (MEASURED 2026-11-14, the closing run's four Trout Farm games, mex 1 in each). WHY: in long games against the stock AI 34-53 % of the metal produced
   was wasted while energy stayed short; on Pin Cushion at GameTime 36 000 the seat had 71 extractors, 36 energy
   buildings, 3 factories and 2 makers, energy 109 of 2 050, +427 -619 a pass (MEASURED 2026-11-14 from the
   recordings' player images). The makers already built are switched by THE MAKERS. */
/* THE OPENING'S TERMS (impai_brain.h) */
int impai_econ_open_mex(const IMPAI_DEC* d) { return d->done[IMPAI_C_MEX] >= d->in->plan->open_mex; }

int impai_econ_open_energy(const IMPAI_DEC* d, int ordered)
{
    const float frames = d->pe_extra - d->pe_claims;
    if (d->in->st->opened) return 1;
    if (d->count[IMPAI_C_ENERGY] + d->pending[IMPAI_C_ENERGY] >= IMPAI_OPEN_E_MAX) return 1;
    return d->e_expect + (ordered ? d->pe_extra : frames) >= d->open_draw;
}

/* THE OPENING'S DRAW: the energy a pass the first plant and its first products ask, so that the opening builds
   the energy the map gives for them and not a fixed count. For each plant type on a finished builder's menu that
   the seat could take as its first -- a land plant (no air plant, and a water plant only on a wet anchor, as
   THE CHOICE takes them) --, the larger of
   - its own build: its energy cost x the builder's workertime / its buildtime, and
   - its products': the plant's workertime x the mean over its mobile products of energy cost / buildtime;
   the draw is the largest over those plants and builders. A builder spends a pass workertime of build time, and
   the build asks the cost in proportion (MEASURED 2026-11-24 in runs/engine-pic2, Painted Desert ca-1 seat 4: the
   commander's CORVP asked 26.87 metal a pass, 600 x 300 / 6 700). THE TERM (impai_econ_open_energy): the
   expected net income -- each finished unit's egain, which holds the wind at the map's mean (impai_tinfo.c,
   THE GAIN; tagpu_worldq.c, THE WIND'S MEAN), the commander's make and the extractors' upkeep -- plus the energy
   frames standing (with `ordered`, the claims too) at least the draw. So the count is the map's: on Painted
   Desert's wind (mean ratio 0.41, 12.3 a generator) the Core commander's 24 less two extractors' 6 needs three
   wind generators for the CORLAB's 53.6, and on Comet Catcher and Full Moon, where solar's 20 is the most a
   value, two solar collectors. Which source is THE STALL's choice (energy_pick, THE PAYBACK).
   BOUND: at most IMPAI_SEA_BUILDERS builder types, each one menu read of at most WQ_TYPES_MAX types, and for each
   plant on it one menu read of at most PLANT_MENU types and a def read each; only while the seat has never had a
   factory -- past it the draw is 0 and the term holds. The term holds too once IMPAI_OPEN_E_MAX energy
   buildings are counted or ordered, so a draw no energy type on the menu can reach costs the opening
   IMPAI_OPEN_E_MAX buildings at most; a draw no menu gives (no builder, no plant) is 0. */
static float build_draw(const WORLDQ* q, int type, float wt, float* cost, float* passes)
{
    WQ_DEF_ECON e;
    if (!(wt > 0.0f) || !q->ops->def_econ(q, type, &e) || e.buildtime == 0 || !(e.cost_e > 0.0f && e.cost_e <= FLT_MAX))
        return 0.0f;
    if (cost) *cost = e.cost_e;
    if (passes) *passes = (float)e.buildtime / wt;
    return e.cost_e * wt / (float)e.buildtime;
}

void impai_econ_open_draw(IMPAI_DEC* d)
{
    const IMPAI_BRAIN_IN* in = d->in;
    const int wet = anchor_wet(d);
    int b, k;
    d->open_draw = d->open_cost = d->open_passes = 0.0f;
    if (in->st->opened || d->count[IMPAI_C_FACTORY]) return;
    for (b = 0; b < d->nbtype; b++) {
        const float wt = d->btype[b] < in->nti ? (float)in->ti[d->btype[b]].workertime : 0.0f;
        const int n = d->q->ops->build_options(d->q, d->btype[b], d->menu, WQ_TYPES_MAX);
        for (k = 0; k < n; k++) {
            const int p = d->menu[k];
            uint16_t prod[PLANT_MENU];
            float draw, sum = 0.0f, cost = 0.0f, passes = 0.0f;
            int np, j, nm = 0;
            if (p >= (int)in->nti || in->ti[p].cat != IMPAI_C_FACTORY || ((in->ti[p].flags & IMPAI_TF_WATER) && !wet))
                continue;
            np = d->q->ops->build_options(d->q, p, prod, PLANT_MENU);
            if (np > 0 && menu_air(d, prod, np)) continue;
            for (j = 0; j < np; j++)
                if (prod[j] < in->nti && (in->ti[prod[j]].flags & IMPAI_TF_MOBILE)) {
                    sum += build_draw(d->q, prod[j], (float)in->ti[p].workertime, NULL, NULL);
                    nm++;
                }
            draw = build_draw(d->q, p, wt, &cost, &passes);
            if (cost > d->open_cost) {
                d->open_cost = cost;
                d->open_passes = passes;
            }
            if (nm && sum / (float)nm > draw) draw = sum / (float)nm;
            if (draw > d->open_draw) d->open_draw = draw;
        }
    }
}

/* THE PLANT'S DRAW: the metal a pass plant type p asks while it makes its army non-stop -- a builder spends a pass
   its workertime of build time and the build asks the cost in proportion (THE OPENING'S DRAW), so a unit asks its
   metal cost x the plant's workertime / its buildtime --, the mean over its menu's land army (the gated fighting
   classes, a value above 0, mobile); with none on its menu the mean over its mobile products; 0 with neither or no
   workertime. Stock CORVP: CORGATOR 6.33, CORRAID 7.11, CORLEVLR 6.94, CORMIST 6.37, CORFAV 2.51, so 5.85 a pass
   (the unit data: cost 110 x 100 / buildtime 1 737 for the CORGATOR). *air: its menu offers an air army type. */
static float plant_draw(const IMPAI_DEC* d, unsigned p, int* air)
{
    const IMPAI_BRAIN_IN* in = d->in;
    const float wt = p < in->nti ? (float)in->ti[p].workertime : 0.0f;
    uint16_t prod[PLANT_MENU];
    float army = 0.0f, any = 0.0f;
    int na = 0, nm = 0, j;
    const int n = p < in->nti ? d->q->ops->build_options(d->q, (int)p, prod, PLANT_MENU) : 0;
    *air = n > 0 && menu_air(d, prod, n);
    for (j = 0; j < n && wt > 0.0f; j++) {
        const unsigned t = prod[j];
        WQ_DEF_ECON e;
        float r;
        if (t >= in->nti || !(in->ti[t].flags & IMPAI_TF_MOBILE) || !d->q->ops->def_econ(d->q, (int)t, &e) ||
            !e.buildtime || !(e.cost_m >= 0.0f && e.cost_m <= FLT_MAX))
            continue;
        r = e.cost_m * wt / (float)e.buildtime;
        any += r;
        nm++;
        if (in->ti[t].klass < IMPAI_KS && (IMPAI_GATED >> in->ti[t].klass & 1u) && in->ti[t].value > 0.0f) {
            army += r;
            na++;
        }
    }
    return na ? army / (float)na : nm ? any / (float)nm : 0.0f;
}

#define DRAW_MEMO 16
typedef struct DRAWS { uint16_t type[DRAW_MEMO]; float m[DRAW_MEMO]; uint8_t air[DRAW_MEMO]; int n; } DRAWS;

/* plant_draw once a type a decision: the first DRAW_MEMO types are kept, a type past them is read again */
static float draw_of(const IMPAI_DEC* d, DRAWS* w, unsigned p, int* air)
{
    int k, a;
    float m;
    for (k = 0; k < w->n; k++)
        if (w->type[k] == p) {
            *air = w->air[k];
            return w->m[k];
        }
    m = plant_draw(d, p, &a);
    *air = a;
    if (w->n < DRAW_MEMO) {
        w->type[w->n] = (uint16_t)p;
        w->m[w->n] = m;
        w->air[w->n++] = (uint8_t)a;
    }
    return m;
}

/* THE PLANTS' DRAWS, for THE PLANTS' FORECAST (impai_brain.c, economy), from the unit data alone:
   - draw_m, every plant of the seat's: its finished factories (the census's idle and busy lists) and its factory
     frames (nano), each its own type's draw, whatever its tech;
   - draw_next_m, the next level-1 plant's: the largest draw among the plants on its finished builders' menus that
     THE CHOICE could take as a further land plant -- placed on dry ground (or the anchor wet), no air army, a
     constructor of build tech 1 or more (ctech) -- of the least build tech among them, the level-1 plants. The
     largest, since THE GROUND picks the kind after the want, and the forecast must pay whichever it picks;
   - tech_cost_m, for THE TECH-UP'S PRICE (impai_brain.c, economy): the least metal cost among the plants on those
     menus whose build tech is above the seat's highest (ftop), placed as above; 0 with none. The least, since the
     price is a bar the tech-up waits at and THE CHOICE picks the plant after it: no candidate costs less.
   BOUND: at most IMPAI_IDLE_CAP x 2 + IMPAI_NANO_MAX plants and IMPAI_SEA_BUILDERS menus of at most WQ_TYPES_MAX
   types, each plant's menu read once while DRAW_MEMO types are kept, each product one def read. */
void impai_econ_plant_draws(IMPAI_DEC* d)
{
    const IMPAI_BRAIN_IN* in = d->in;
    const int wet = anchor_wet(d);
    DRAWS w;
    unsigned lo = 256;
    int i, b, k, air;
    w.n = 0;
    d->draw_m = d->draw_next_m = d->tech_cost_m = 0.0f;
    for (i = 0; i < d->nfidle + d->nfbusy; i++)
        d->draw_m += draw_of(d, &w, i < d->nfidle ? d->fidle[i].type : d->fbusy[i - d->nfidle].type, &air);
    for (i = 0; i < d->nnano; i++)
        if (d->nano[i].type < in->nti && in->ti[d->nano[i].type].cat == IMPAI_C_FACTORY)
            d->draw_m += draw_of(d, &w, d->nano[i].type, &air);
    for (b = 0; b < d->nbtype; b++) {
        const int n = d->q->ops->build_options(d->q, d->btype[b], d->menu, WQ_TYPES_MAX);
        for (k = 0; k < n; k++) {
            const unsigned p = d->menu[k];
            float m;
            if (p >= in->nti || in->ti[p].cat != IMPAI_C_FACTORY || ((in->ti[p].flags & IMPAI_TF_WATER) && !wet) ||
                !in->ti[p].ctech)
                continue;
            if (in->ti[p].ctech > d->ftop) {
                WQ_DEF_ECON e;
                if (d->q->ops->def_econ(d->q, (int)p, &e) && e.cost_m > 0.0f && e.cost_m <= FLT_MAX &&
                    (!(d->tech_cost_m > 0.0f) || e.cost_m < d->tech_cost_m))
                    d->tech_cost_m = e.cost_m;
            }
            if (in->ti[p].ctech > lo) continue;
            m = draw_of(d, &w, p, &air);
            if (air) continue;
            if (in->ti[p].ctech < lo) {
                lo = in->ti[p].ctech;
                d->draw_next_m = 0.0f;
            }
            if (m > d->draw_next_m) d->draw_next_m = m;
        }
    }
}

/* 1 when the metal producers wait (IN A SURPLUS THE METAL PRODUCERS WAIT): a surplus past the opening -- the seat's
   open_mex extractors finished and the energy for THE OPENING'S DRAW standing, or open_t reached, the first factory's
   own terms (impai_brain.c, economy) less NO PATCH ON THE MAP, which wants the plant without ending the opening --, with
   the income paying a further plant (THE PLANTS' FORECAST's plant_room) or THE OVERFLOW. A seat's store starts full -- 1000 of 1000 in impai_brain_test's economy game and the
   replay scenarios -- so without the opening's exemption the rule would hold back the very extractors the opening
   is for (the first at GameTime 3282 against 529 in impai_brain_test's economy game) */
static int surplus_waits(const IMPAI_DEC* d)
{
    return d->surplus &&
           ((impai_econ_open_mex(d) && impai_econ_open_energy(d, 0)) || d->now >= d->in->plan->open_t) &&
           (d->plant_room || d->over_m);
}

/* THE MAKERS: the seat's makers are switched off and on with the engine's own orders, so energy is traded for metal
   only while the metal is wanted and the energy is spare.
   - THE ENGINE. The orders Activate 0x403010 and Deactivate 0x403040 -- the on and off button's ACTIVATE and
     DEACTIVATE, resolved through 0x438760 (0x41A804, 0x41A83D) -- call the state setter 0x48B090(1, 1) or (1, 0)
     when the def is onoffable (+0x245 bit 2; 0x40301A..0x40302C, 0x40304A..0x40305C) and return 5, the node done;
     0x48B090 sets +0x10E bit 0 and starts the script's Activate or Deactivate. The economy pass charges a
     structure's energyuse and pays its makesmetal only while that bit is set (0x4013C5 jumps past both to
     0x4016C5), and pays makesmetal only on a granted request (0x4014CA..0x4014F7). A remote copy takes +0x10E
     through the 0x11 receiver and the round robin (engine/cob.md, COB on a puppet). DISASSEMBLED 2026-11-14.
   - THE RULE, on the store levels in thousandths of the storage (whole units, metal_whole's bound) and the last
     pass's flows:
     OFF, the least metal per energy first (mgain x egain compared crosswise, ties to the lower slot), while
     energy is short -- the store below MK_E_LOW and the energy made below the energy asked -- until the makers
     switched off cost the shortfall, and while metal is full -- the store at MK_M_FULL or more and m_steady above
     the metal asked -- until they made the overflow: a maker's metal past the store's maximum is MetalWasted
     (0x401AF0..0x401B27) and its energy is the builds'. ON, the most metal per energy first, while energy is
     spare -- the store at MK_E_HIGH or more, the energy made above the energy asked -- and the metal has room (no
     surplus): each one whose energy cost the spare still pays.
   - HYSTERESIS, by construction: OFF needs the energy store below MK_E_LOW or the metal store at MK_M_FULL, and ON
     needs the energy store at MK_E_HIGH or more and the metal store below SURPLUS_FRAC, so no decision holds both
     and a maker switched by one store's crossing comes back only after the store has crossed the band to the
     other side. A maker switched on is paid for by the spare it was switched on with, and one switched off frees
     what the shortfall asked, so a switch does not of itself bring the store back across. And a maker switched
     either way waits MK_DWELL ticks before its next switch (IMPAI_JOB_SWITCH, `since`): a maker whose own script
     turns it back on (SET ACTIVATION, engine/cob.md) is switched at most once in MK_DWELL, never once a decision.
   - BOUND: at most MK_SWITCH_MAX switches a decision, each one root within root_cap less the root THE RELEASE
     keeps (impai_release_keep: IT IS NEVER STARVED BY A BUDGET), over the census's
     IMPAI_MAKERS_MAX makers; a maker's flags and costs are its type's (IMPAI_TINFO), its activation bit the
     WORLDQ's. A recorded `since` past now reads as an old switch, so a restored job delays one maker at most
     MK_DWELL.
   - THE FLOWS' LAG, an ordering: the flows are the last pass's, and a seat decides up to twice a pass (look_eco
     15 at Hard against the pass's 30 ticks), so each maker switched since that pass is put into them before the
     rule reads them (IMPAI_DEC.mk_lag_e, mk_lag_m, the census's): an active maker whose ledger asked no energy in
     the last pass (+0xD0, WQ_UNIT.req_e) was off through it, so its energyuse is added to the energy asked and its
     metal to the metal made; an inactive one that asked was on through it, so they are taken off. The pass
     charges a structure's EnergyUse to the energy asked only while it is active (0x4013C5, 0x4013ED..0x401421;
     engine/weapons.md, the economy pass), so the ask and the bit disagree exactly for a maker switched since the
     pass. Without it the decision after a switch reads the same shortfall or spare and switches a second batch
     for it, about twice the energy. Each corrected flow is held at 0 or more.
   - The ladder's maker rule builds no maker while one stands off, and counts the flows' lag and the energy this
     decision switched on (THE LADDER); the plants' energy term reads the lag too (impai_brain.c, economy).
   WHY, MEASURED 2026-11-14 from the recordings, GameTime 9 000 to the end: the owner's game on Comet Catcher, its
   ImpAI seat 3 with 5 makers, held its metal store at 95 % or more 76 % of the time while in an energy stall 30 %
   of it, and wasted 26 % of the metal it made. A MAKER HERE IS ANY BUILDING WITH A SWITCH (impai_tinfo.c, THE
   SWITCH: sw_e energy a pass for sw_m metal): a metal maker, and an energy building that carries one, which
   stands off as built and is switched on by this rule. RESIDUAL: a maker past the census's IMPAI_MAKERS_MAX is
   counted in the costs but never switched; a building with no switch is left as it stands. */
#define MK_E_LOW      300       /* thousandths of the energy storage: below it, with energy falling, OFF          */
#define MK_E_HIGH     600       /* at or above it, with energy rising and metal room, ON                          */
#define MK_M_FULL     950       /* thousandths of the metal storage: at or above it, with metal overflowing, OFF */
#define MK_SWITCH_MAX 4
#define MK_DWELL      300       /* ticks: ten game seconds                                                        */

static int64_t whole(float v) { return v >= 1.0f ? (v < 1e9f ? (int64_t)v : 1000000000) : 0; }

/* thousandths of the storage the store holds; -1 with no storage */
static int64_t per_mille(float store, float storage)
{
    const int64_t m = whole(storage);
    return m > 0 ? whole(store) * 1000 / m : -1;
}

/* 1 when maker a gives less metal per energy than maker b (ties: a the higher slot) */
static int mk_worse(const IMPAI_DEC* d, const IMPAI_UNITREF* a, const IMPAI_UNITREF* b)
{
    const IMPAI_TINFO* ta = &d->in->ti[a->type];
    const IMPAI_TINFO* tb = &d->in->ti[b->type];
    const double l = (double)ta->sw_m * tb->sw_e, r = (double)tb->sw_m * ta->sw_e;
    return l < r || (l == r && a->slot > b->slot);
}

static void store_read(IMPAI_DEC* d);

void impai_econ_makers(IMPAI_DEC* d)
{
    const WQ_ECON* e = &d->e;
    const int64_t es = per_mille(e->energy, e->energy_max), ms = per_mille(e->metal, e->metal_max);
    const float e_out = e->energy_out + d->mk_lag_e > 0.0f ? e->energy_out + d->mk_lag_e : 0.0f;
    const float m_made = d->m_steady + d->mk_lag_m > 0.0f ? d->m_steady + d->mk_lag_m : 0.0f;
    float need_e = es >= 0 && es < MK_E_LOW && e->energy_in < e_out ? e_out - e->energy_in : 0.0f;
    float need_m = ms >= MK_M_FULL && m_made > e->metal_out ? m_made - e->metal_out : 0.0f;
    float spare = es >= MK_E_HIGH && !d->surplus && e->energy_in > e_out ? e->energy_in - e_out : 0.0f;
    const int keep = impai_release_keep(d);
    uint8_t tried[IMPAI_MAKERS_MAX];
    int k;
    seat_maker(d);      /* the chain's payback, before any builder asks for a patch (THE PATCH THAT PAYS) */
    store_read(d);
    if (d->act_on < 0 || d->act_off < 0 || !d->nmk) return;
    memset(tried, 0, sizeof tried);
    for (k = 0; k < MK_SWITCH_MAX && d->roots + keep < d->root_cap; k++) {
        const int off = need_e > 0.0f || need_m > 0.0f;
        const IMPAI_UNITREF* m;
        IMPAI_JOB* j;
        WQ_CMD c;
        int i, best = -1;
        if (!off && !(spare > 0.0f)) break;
        for (i = 0; i < d->nmk; i++) {
            const IMPAI_JOB* ji = &d->in->job[d->mk[i].slot];
            if (tried[i] || d->mk_active[i] != off) continue;
            if (ji->kind == IMPAI_JOB_SWITCH && d->now - ji->since < MK_DWELL) continue;
            if (!off && d->in->ti[d->mk[i].type].sw_e > spare) continue;
            if (best < 0 || (off ? mk_worse(d, &d->mk[i], &d->mk[best]) : mk_worse(d, &d->mk[best], &d->mk[i])))
                best = i;
        }
        if (best < 0) break;
        tried[best] = 1;
        m = &d->mk[best];
        memset(&c, 0, sizeof c);
        c.verb = WQ_CMD_NEW;
        c.action = (uint8_t)(off ? d->act_off : d->act_on);
        c.unit = m->slot;
        c.target = (uint16_t)WQ_NONE;
        memcpy(c.pos, m->pos, sizeof c.pos);
        if (impai_give(d, &c) != WQ_OK) continue;
        d->out->orders++;
        j = &d->in->job[m->slot];
        impai_job_end(j);
        j->type = m->type;
        j->kind = IMPAI_JOB_SWITCH;
        j->since = d->now;
        d->mk_active[best] = (uint8_t)!off;
        if (off) {
            const IMPAI_TINFO* t = &d->in->ti[m->type];
            need_e -= t->sw_e;
            need_m -= t->sw_m;
            d->mk_on_e -= t->sw_e;
            d->mk_off_n++;
            d->out->makers_off++;
        } else {
            const float eg = d->in->ti[m->type].sw_e;
            spare -= eg;
            d->mk_on_e += eg;
            d->mk_new_e += eg;
            d->mk_off_n--;
            d->out->makers_on++;
        }
    }
}

/* THE LADDER's energy target, a pass: the economy's keep (e_per_m of the projected metal), 1.1 x what the seat asks,
   and with a surplus plant held by energy alone (impai_brain.c, THE PLANT'S PRICE) the energy made plus what the
   plant is short of, whichever is most */
static float energy_target(const IMPAI_DEC* d, float keep)
{
    float t = keep > 1.1f * d->e.energy_out ? keep : 1.1f * d->e.energy_out;
    if (d->plant_e_need > 0.0f && d->e.energy_in + d->plant_e_need > t) t = d->e.energy_in + d->plant_e_need;
    return t;
}

/* what the seat is short of the target, a pass: THE PAYBACK's want; 0 or less when the energy coming meets it */
static float energy_want(const IMPAI_DEC* d, float keep) { return energy_target(d, keep) - d->pe_in; }

/* THE REQUESTS, ended by the assignment (impai.h, IMPAI_RQ_*): want k, standing, is cleared for this decision and
   its request says how; one that does not stand keeps what economy said of it. Every clear of a want the
   assignment makes is one of these calls, so an order and a search with no site are told apart. */
static void request_close(IMPAI_DEC* d, int k, int how)
{
    int* const want[IMPAI_WANTS] = { [IMPAI_W_FACTORY] = &d->want_factory, [IMPAI_W_SEA] = &d->want_sea,
                                     [IMPAI_W_TECH] = &d->want_tech,       [IMPAI_W_DEF] = &d->want_def,
                                     [IMPAI_W_AA] = &d->want_aa,           [IMPAI_W_SENSOR] = &d->want_sensor };
    if (!*want[k]) return;
    *want[k] = 0;
    d->out->req[k] = (uint8_t)how;
}

/* bit k: request k stands */
static unsigned requests_open(const IMPAI_DEC* d)
{
    return (d->want_factory ? 1u << IMPAI_W_FACTORY : 0u) | (d->want_sea ? 1u << IMPAI_W_SEA : 0u) |
           (d->want_tech ? 1u << IMPAI_W_TECH : 0u) | (d->want_def ? 1u << IMPAI_W_DEF : 0u) |
           (d->want_aa ? 1u << IMPAI_W_AA : 0u) | (d->want_sensor ? 1u << IMPAI_W_SENSOR : 0u);
}

/* THE CHOICE's plant ordered: the request its pass was for is answered (plant_up: the tech-up's), and the other
   yields -- one plant a decision. Called after plant_ordered, which reads plant_up for the plant line the same way */
static void plant_close(IMPAI_DEC* d)
{
    request_close(d, IMPAI_W_TECH, d->plant_up ? IMPAI_RQ_ANSWERED : IMPAI_RQ_YIELDED);
    request_close(d, IMPAI_W_FACTORY, d->plant_up ? IMPAI_RQ_YIELDED : IMPAI_RQ_ANSWERED);
}

/* A builder at the ladder: its menu in d->menu (n types), its far record and the economy's energy keep */
typedef struct IMPAI_ASK {
    const IMPAI_UNITREF* b;
    int                  n, far;
    float                keep;
    uint8_t              yielded;       /* THE STALL YIELDS TO THE FIRST PLANT: the stall's rung passed this builder on */
    uint8_t              plant_asked;   /* the plant's rung was asked of it                                             */
    uint8_t              held;          /* THE OPENING WAITS FOR ITS STORE: no rung is asked of it this decision         */
} IMPAI_ASK;

/* An energy building ordered in this decision: its gain counts in the decision's income (pe_in, the ladder's energy
   target) and, as an order no frame answers yet, in THE OPENING'S TERMS (pe_extra, pe_claims), which the builders
   asked after it in the same decision read -- without it a second builder took the opening's energy again for an
   order the first had already placed. The census's claims carry it from the next decision on. */
static void energy_ordered(IMPAI_DEC* d, int t)
{
    const float g = d->in->ti[t].egain;
    d->pe_in += g;
    d->pe_extra += g;
    d->pe_claims += g;
}

static int stall_energy(IMPAI_DEC* d, IMPAI_ASK* a)
{
    int t;
    if (!((t = energy_pick(d, d->menu, a->n, a->b, energy_want(d, a->keep))) && impai_build_ring(d, a->b, t)))
        return 0;
    energy_ordered(d, t);
    return 1;
}

/* THE STALL YIELDS TO THE FIRST PLANT. The stall's energy is the ladder's top rung, and in the opening it would
   stand above the first plant for as long as the stall lasts: the opening's own energy buildings cost energy, so
   they bring the first stall forward, and each idle decision of it takes the commander for one more energy
   building before the plant is asked (decisions.md, *The opening's order*, has the games). So while the seat has never had a factory and none is ordered, once
   the energy for THE OPENING'S DRAW is counted or ordered (THE OPENING'S TERMS, the first factory's own) the
   stall's rung passes a builder on to the plant's rungs, and the row below them asks it the stall's energy in the
   same decision when they gave it no order -- or, the plant not wanted yet, holds it (THE OPENING'S STALL WAITS).
   INVARIANT, an ordering, so that no seat is left stalled behind a plant it cannot place: a builder passed on is
   asked the stall's energy by the row under the plant in the same assignment -- both rows have the stall's gate
   and the same builders, and nothing between them but the plants' rows can take it --, and the first time the
   plant's rung was asked of such a builder and gave it no order the yield is over for the level
   (IMPAI_BRAIN.open_stall_over), whatever ended the walk. So the yield costs a stalled seat the site tests of
   one decision at most, once, and from the next decision the stall's rung is the top rung as it is past the
   opening. Only the ladder passes a builder on: the reclaimers' pass (impai_econ_assign), which asks no row
   under the stall's, asks the stall's energy itself. A plant's row not asked -- no request standing, the builder held by its far record -- is no walk and
   ends nothing: the stall's energy is asked at once.
   BOUNDS. It ends with the first factory ordered (the census's pending count) or counted (IMPAI_BRAIN.opened,
   set by the census before the ladder is asked), so it puts at most one plant ahead of the stall's energy; one
   state byte. */
static int stall_yields(const IMPAI_DEC* d)
{
    const IMPAI_BRAIN* st = d->in->st;
    return !st->opened && !st->open_stall_over && !d->pending[IMPAI_C_FACTORY] && impai_econ_open_energy(d, 1);
}

/* THE OPENING WAITS FOR ITS STORE. When the first plant is asked the opening's energy meets THE OPENING'S DRAW, but
   the store may already be spent on the opening's own buildings -- a wind generator costs 523 for 12.3 a pass on
   Painted Desert, a solar collector 790 for 20, forty seconds of their income -- and the wind may blow under its
   mean. A plant begun then is built out of an empty store: in runs/engine-pic2 the store stood under 10 % of its
   storage at some tick of the first plant's build in 11 of 24 seats, at 0 in 6 (MEASURED 2026-11-24, e4meas.py).
   So the builder the plant's rung is asked of is given nothing this decision (IMPAI_ASK.held: the ladder stops for
   it) while the store holds less than IMPAI_OPEN_E_FLOOR of its storage plus what the dearest first plant's build
   would take from it at the last pass's net income: its energy less that income x its build's passes. The
   builder idle, the net income is the seat's own (the opening has no other spender), so the store fills and the
   plant starts once it can carry the build. GAP: the pass after a build still holds its spending, so the first
   decision after one reads the income low and may wait a decision longer. Another energy building would cost the store its price for forty
   seconds of income: waiting is the quicker way to the line. A build the storage cannot carry -- the line past
   IMPAI_STORE_FULL of the storage, a plant dearer than the store less the income over its build -- waits for that
   full store and no longer: past it the store's low point under the build is the same whenever it starts, and the
   line would hold the plant to the bound's end (impai_brain_test.c, the plant choice's opening: a 1 500-energy
   plant built in 3.3 passes from a 1 000 storage).
   BOUNDS: only for the first plant (no factory counted, none ordered: the plant's rung is asked only while the
   request stands); only while the seat's expected net income is above 0 (e_expect), so the store is expected to
   rise; and never from open_t + IMPAI_OPEN_WAIT_T on. GAP: the sea plant's rung, above this one, does not wait. */
static int opening_holds(const IMPAI_DEC* d)
{
    return !d->in->st->opened && !d->count[IMPAI_C_FACTORY] && d->e_expect > 0.0f &&
           d->now < (uint32_t)d->in->plan->open_t + IMPAI_OPEN_WAIT_T && d->e.energy_max > 0.0f;
}

static int opening_waits(const IMPAI_DEC* d)
{
    const WQ_ECON* e = &d->e;
    const float in = e->energy_in - e->energy_out, short_e = d->open_cost - (in > 0.0f ? in : 0.0f) * d->open_passes;
    const float need = IMPAI_OPEN_E_FLOOR * e->energy_max + (short_e > 0.0f ? short_e : 0.0f);
    const float full = IMPAI_STORE_FULL * e->energy_max;
    return opening_holds(d) && e->energy < (need < full ? need : full);
}

/* THE OPENING'S STALL WAITS: where the stall yields while the first plant is not wanted yet -- the opening's energy
   meets its draw and open_mex extractors are not finished --, the row under the plant would ask the stall's energy
   for each idle decision of the stall, and the opening's builder would take energy building after energy building
   instead of its next extractor: on Full Moon a Core commander built four solar collectors after one extractor and
   no second one before its plant at 2 560 (MEASURED 2026-11-24, runs/engine-e4b, ac-1 seat 1). The draw is met,
   so the store rises by itself: the builder waits it out (IMPAI_ASK.held) and is asked the extractor once the store
   is above the stall's line. BOUNDS: opening_holds, THE OPENING WAITS FOR ITS STORE's -- the opening only, the
   expected net income above 0, never from open_t + IMPAI_OPEN_WAIT_T on --, and from open_t on the plant is
   wanted, so the yield goes to its rows. */
static int rung_stall_energy(IMPAI_DEC* d, IMPAI_ASK* a)
{
    if (stall_yields(d)) {
        if (!d->want_factory && opening_holds(d)) a->held = 1;
        else a->yielded = 1;
        return 0;
    }
    return stall_energy(d, a);
}

static int rung_stall_yielded(IMPAI_DEC* d, IMPAI_ASK* a)
{
    if (!a->yielded) return 0;
    if (a->plant_asked) d->in->st->open_stall_over = 1;
    return stall_energy(d, a);
}

/* THE OPENING'S ENERGY: the plan's terms for the first factory are open_mex extractors and the energy for THE
   OPENING'S DRAW (THE OPENING'S TERMS), and the builder of the opening meets the energy first: once one extractor
   is finished, and until the energy term is met counting the orders, its next building is energy -- before a
   further extractor and before the plant, whose rungs stand below this one. Without it a commander with more than
   open_mex patches within comm_r walks patch to patch, the energy term is met by open_t alone, and the first
   factory is ordered with no energy standing: MEASURED 2026-11-18, Escalation on Pin Cushion, four extractors, the
   K-bot lab ordered at GameTime 2 160 and the first energy building at 3 150, on the first stall. WHY AFTER ONE
   EXTRACTOR AND NOT open_mex: the energy pays from the tick it stands, and the plant's metal is in the start's
   store; the second extractor's 514 energy before the generators left the Painted Desert seats' store under 10 %
   at some tick of the first plant's build in 6 of 8 seats, and with a third wind generator after it the plant
   came 14 s later (MEASURED 2026-11-24, runs/engine-pic2 and engine-e4a, e4meas.py). The type is the stall
   rung's, the most energy a value on the builder's menu, on the base ring.
   BOUNDS. It is the opening's: it ends for the level with the first factory counted (IMPAI_BRAIN.opened, set by
   the census before the ladder is asked) and waits while one is ordered, so it holds for IMPAI_OPEN_E_MAX
   buildings at most (THE OPENING'S TERMS) and never beside a plant. It asks nothing
   of a builder whose menu holds no energy type for the anchor's ground, at no site test.
   INVARIANT, an ordering, for a seat no site takes energy for: the FIRST walk of this rung that orders nothing
   ends the rule for the level (IMPAI_BRAIN.open_e_refused), whatever ended the walk -- no room, the builder's
   reach, a threat, the decision's site tests. So the rule costs such a seat one walk, at most the site tests of
   one decision, once; from the next decision on the extractor and the plant are asked as they are without the
   rule, with the decision's whole budget. What it gives up: a walk refused for a cause that passes -- a raid at
   the base -- ends the rule too, and that seat opens as one without it. */
static int open_energy_owed(const IMPAI_DEC* d)
{
    const IMPAI_BRAIN* st = d->in->st;
    return !st->opened && !st->open_e_refused && !d->pending[IMPAI_C_FACTORY] && d->done[IMPAI_C_MEX] >= 1 &&
           !impai_econ_open_energy(d, 1);
}

static int rung_open_energy(IMPAI_DEC* d, IMPAI_ASK* a)
{
    int t;
    if (!(open_energy_owed(d) && (t = energy_pick(d, d->menu, a->n, a->b, energy_want(d, a->keep))))) return 0;
    if (!impai_build_ring(d, a->b, t)) {
        d->in->st->open_e_refused = 1;
        return 0;
    }
    energy_ordered(d, t);
    return 1;
}

/* THE FRAME RESUMED (impai_build.c), in THE FINISH AT SEA */
static int rung_sea_frame(IMPAI_DEC* d, IMPAI_ASK* a) { return d->pos.dry && impai_build_sea_frame(d, a->b); }

/* the sea plant's request: ordered, it is the decision's plant and the plant's two requests yield; a search with
   no site at all ends it, so the plant rung below is asked of the same builder in the same decision */
static int rung_sea_plant(IMPAI_DEC* d, IMPAI_ASK* a)
{
    const int t = choose_sea_plant(d, d->menu, a->n);
    int y;
    if (!t) return 0;
    y = impai_build_sea_plant(d, a->b, t);
    if (y > 0) {
        request_close(d, IMPAI_W_SEA, IMPAI_RQ_ANSWERED);
        request_close(d, IMPAI_W_FACTORY, IMPAI_RQ_YIELDED);
        request_close(d, IMPAI_W_TECH, IMPAI_RQ_YIELDED);
        return 1;
    }
    if (y < 0) request_close(d, IMPAI_W_SEA, IMPAI_RQ_REFUSED);
    return 0;
}

/* THE COMMANDER'S PLANT (P4, the owner's rule of 2026-11-24): the level-1 plant THE PLANTS' FORECAST wants
   (plant_lv1, not a tech-up's pass) is the commander's to build -- "it should always be the commander constructing
   additional plants" -- so while the seat's commander is listed outside the military's window (d->commander,
   com_held 0) and its own menu offers the choice's plant, another builder asked the plant rung passes it by (1)
   and the plant waits for the commander's next free decision; the plant rung stands above the extractor's, so the
   commander takes it at the first decision it is free. The wait is bounded: IMPAI_COM_PLANT_T after the first
   pass of the current wait (com_plant_t; a wait ends when a plant is ordered, or when no builder has passed the
   plant for IMPAI_COM_PLANT_T) the plant is any builder's. WHY the bound: a commander busy with a long job left the
   wanted plant unordered for 3 200 ticks while the store stood full (MEASURED 2026-11-24, runs/engine-4a1, Comet
   Catcher ac-1 seat 3: want_factory taken from GameTime 8 151, the plant ordered at 11 361; Painted Desert ca-0
   seat 1, 11 872 to 13 087). With no commander, one the military holds, or one whose menu lacks the plant, any
   builder takes it as before. BOUND: one menu read (menu3, which THE CHOICE has finished with in this decision) */
static int commander_plant(IMPAI_DEC* d, const IMPAI_ASK* a)
{
    IMPAI_BRAIN* st = d->in->st;
    const unsigned t = d->plant_t ? d->plant_t : d->plant_tw;
    if (!d->plant_lv1 || d->plant_up || !t || !d->commander.slot || d->com_held || a->b->slot == d->commander.slot ||
        d->count[IMPAI_C_FACTORY] < 1 ||
        !on_menu(d->menu3, d->q->ops->build_options(d->q, d->commander.type, d->menu3, WQ_TYPES_MAX), t))
        return 0;
    if (!st->com_plant_last || d->now - st->com_plant_last > IMPAI_COM_PLANT_T) st->com_plant_t = d->now;
    st->com_plant_last = d->now | 1u;
    return d->now - st->com_plant_t < IMPAI_COM_PLANT_T;
}

static int rung_plant(IMPAI_DEC* d, IMPAI_ASK* a)
{
    const IMPAI_BRAIN_IN* in = d->in;
    IMPAI_PLANTWALK w;
    int t, y = 1, got;
    /* THE CHOICE is the seat's, built by a builder whose menu holds it; with every plant type it would
       take passed over (THE PLANT'S FALLBACK), the waived pass's, the cramped exit. plant_choice reads
       menu2 and menu3 only, so this builder's menu is still d->menu */
    if (opening_waits(d)) {
        a->held = 1;
        return 0;
    }
    a->plant_asked = 1;
    if (!d->plant_done) plant_choice(d);
    /* the air plant AHEAD OF THE SEA PLANT is air_take's alone (NEVER NEITHER): one still held here --
       air_take placed it nowhere, or the choice was made after air_take returned, its want_sea since spent --
       is let go, so the ladder asks the sea plant first; the choice's plant (plant_t, which may still be
       that air plant) comes below only where the sea plant cannot be had, as before the rule */
    if (d->plant_air_blind) air_let_go(d);
    if (!d->plant_sea && commander_plant(d, a)) return 0;
    memset(&w, 0, sizeof w);
    w.set = 1;
    w.sea = IMPAI_PW_SEA_UNASKED;
    w.waived = !d->plant_t && d->plant_tw;
    w.type = (uint16_t)(d->plant_t ? d->plant_t : d->plant_tw);
    w.grow = (uint8_t)impai_ring_grown(d, a->b, w.type);
    w.slot = a->b->slot;
    w.btype = a->b->type;
    w.exit = !w.type ? IMPAI_PW_NOTYPE : IMPAI_PW_MENU;
    /* THE ISLAND'S FIRST PLANT, by the sea plant's own search while the level has counted no sea refusal;
       THE ISLAND'S PLANTS past it the same way while the refusals are not spent, and the plant the choice
       took instead (an air plant) only once a search finds no site at all (-1) or no builder of the seat
       offers a sea plant: a builder that cannot place it now -- not its turn in this decision, a site past
       its reach, another sea type on its menu, its far record live, none on its menu -- leaves it to the
       decision's other builders and to later decisions, so a plant held for the rest of the game is never
       taken for one builder's answer */
    if (d->plant_sea &&
        (d->count[IMPAI_C_FACTORY] ? in->st->sea_refused < IMPAI_SEA_REFUSALS : !in->st->sea_refused)) {
        y = (t = choose_sea_plant(d, d->menu, a->n)) ? impai_build_sea_plant(d, a->b, t) : 0;
        if (y > 0) {
            plant_ordered(d, t);
            plant_close(d);
            return 1;
        }
        w.sea = (int8_t)(y < 0 ? -1 : 0);
        y = !d->count[IMPAI_C_FACTORY] || y < 0 || !d->plant_sea_menu;
        if (!y) w.exit = IMPAI_PW_SEA;
    }
    d->walk = &w;
    got = y && ((d->plant_t && on_menu(d->menu, a->n, d->plant_t) && impai_build_ring(d, a->b, (t = d->plant_t))) ||
                (!d->plant_t && d->plant_tw && on_menu(d->menu, a->n, d->plant_tw) &&
                 impai_build_plant_waived(d, a->b, (t = d->plant_tw))));
    d->walk = NULL;
    if (got) {
        plant_ordered(d, t);
        plant_close(d);
        return 1;
    }
    plantwalk_keep(d, &w);
    return 0;
}

static int rung_def(IMPAI_DEC* d, IMPAI_ASK* a)
{
    int t;
    if (!((t = choose_def(d, d->menu, a->n)) && impai_build_def(d, a->b, t))) return 0;
    request_close(d, IMPAI_W_DEF, IMPAI_RQ_ANSWERED);
    return 1;
}

static int rung_aa(IMPAI_DEC* d, IMPAI_ASK* a)
{
    int t;
    if (!((t = choose_aa(d, d->menu, a->n)) && impai_build_ring(d, a->b, t))) return 0;
    request_close(d, IMPAI_W_AA, IMPAI_RQ_ANSWERED);
    return 1;
}

/* the sensor's request ends with the first builder whose menu holds one, placed or not; the commander with no
   site on the base ring (-1) leaves it standing for a constructor (impai_build.c, THE SENSORS' SITE) */
static int rung_sensor(IMPAI_DEC* d, IMPAI_ASK* a)
{
    const int t = choose_sensor(d, d->menu, a->n);
    int y;
    if (!t) return 0;
    y = impai_build_sensor(d, a->b, t);
    if (y >= 0) request_close(d, IMPAI_W_SENSOR, y > 0 ? IMPAI_RQ_ANSWERED : IMPAI_RQ_REFUSED);
    if (y <= 0) return 0;
    d->out->sensors++;
    return 1;
}

/* the starved seat: a metal stall (THE STALLS: spending above the steady income) with the store under
   IMPAI_STARVE_PM thousandths of its storage, so what the seat asks is paid a fraction.
   NOT IN AN ENERGY STALL: an extractor pays its metal only in a pass that grants its energy (tasim_econ.c's pass,
   which the coarse world follows; [INFERRED] for the engine's 0x401360, not read again here), so with the energy
   store empty the extractors standing pay nothing, the steady income reads the commander's alone and the metal
   stall is the energy stall's own. A further extractor costs the energy the seat lacks and would stand unpowered
   beside the others; the stall's energy is what brings the metal back, so it keeps the ladder's top and its builder
   (THE STARVED SEAT TAKES ITS BUILDERS reads this too). MEASURED 2026-11-29 in the coarse simulator (rush against
   base, 4 maps x 32 games, each style's seat, GameTime 3 000-18 000): a seat was in both stalls 9-17 % of the time;
   its metal income with the energy store under 5 % was 4.1-7.9 a pass against 5.8-8.8 above it, lower on seven of
   the eight seats; the commander began 0.6-3.0 extractors a game in an energy stall against 0.5-3.8 energy
   buildings; a build job was replaced by another inside 60 ticks 0.7-2.1 times a game; and to GameTime 27 000 the
   next energy frame began a median 1 100-4 300 ticks after a stall did. */
static int starved(const IMPAI_DEC* d)
{
    return IMPAI_STARVE_PM > 0 && d->m_stall && !d->e_stall &&
           d->e.metal * 1000.0f < (float)IMPAI_STARVE_PM * d->e.metal_max;
}

/* THE STARVED SEAT'S EXTRACTOR COMES FIRST: the ladder's first row while the seat is starved, the extractor alone
   on the patch impai_spot_pick gives the builder -- by every test the extractor's own row passes: THE HELD GROUND,
   the threat at the patch and on the way, the commander's reach and safe distance. A builder with no such patch is
   passed on to the rows below. WHY: an empty store pays every frame the same fraction of what it asks (THE HOLD), so
   a seat whose extractors a raid killed crawls on every frame it begins, and the rows above the extractor's -- the
   stall's energy, the plant, the defence -- took its builders for frames of 3 to 12 times an extractor's metal while
   its patches stood free: the extractor's 50 metal is the one spend that raises what every other frame is paid.
   MEASURED 2026-11-29 in the coarse simulator (rush against base, 4 maps x 32 games) and in runs/engine-4b1's 12
   games alike: the base seat's metal store stood empty 41-59 % of GameTime 6 000-18 000 (engine 42-61 %), and its
   builders spent 12-27 % of their time on energy, tower and plant frames in an empty store. BOUND: the row gives
   one build order, on a patch no claim holds, and is asked only in a metal stall (its gate), so it ends with the
   stall or with the seat's free patches. */
static int rung_starved_mex(IMPAI_DEC* d, IMPAI_ASK* a)
{
    IMPAI_MEX mx;
    return starved(d) && !impai_metal_map(d) && choose_mex_seat(d, d->menu, a->n, &mx) && impai_build_spot(d, a->b, &mx);
}

/* THE BUILDER AFIELD: a constructor standing past IMPAI_AFIELD_PX of the anchor takes the nearest free patch that
   lies nearer to it than the anchor does, before the rows that place a building at the base -- the stall's
   energy, the plant, the sensor, the anti-air, the ladder's energy -- while the commander is listed outside the
   military's window to take those. WHY: a builder takes the first row with an order for it wherever it stands, and
   those rows place on the base ring, so a constructor out at its patches was called home across the map for a
   solar collector and sent out again before it had begun one. MEASURED 2026-11-29 in the coarse simulator (rush
   against base, 4 maps x 8 games, each builder's head order every 30 ticks from GameTime 3 000): constructors
   walked 56-62 % of their time and built 30 %; an order for a building at the base found its constructor more
   than 1 536 px from the site 4.6-4.9 times a game, 75-89 % of those orders ended with no frame begun -- the
   starved seat's extractor, a threat on the way, the job's timeout -- and they took 11-19 % of the constructors'
   time. With the row and THE STALL'S CALL, head to head against the brain without them (128 games a style), the
   constructors build 34-35 % of their time against 31-32 %, 24-29 % of their orders end with no frame against
   33-41 %, and the base style's seat has 1.3 more extractors at 18 000 and 2.4 more at 27 000, the rush style's
   as many at 18 000 and 1.2 more at 27 000.
   BOUNDS: the patch is the extractor's own row's by every test (impai_build_spot_near: THE HELD GROUND, the threat
   at the patch and on the way, the far record), the nearest within the builder's distance from the anchor, so the
   walk the row gives is shorter than the walk home it replaces; a constructor with no such patch, and every
   constructor while no commander is listed or the military holds it, is asked the ladder as it is without the
   row. Not in the opening, on a metal map, nor where the metal producers wait (surplus_waits). What it gives up:
   the energy an afield constructor would have built at the base; THE STALL'S CALL gives the stall's energy to
   the commander. */
static int afield(const IMPAI_DEC* d, const IMPAI_UNITREF* b, uint32_t* home)
{
    const IMPAI_BRAIN* st = d->in->st;
    *home = impai_dist_px(b->pos, st->ax * 16 + 8, st->az * 16 + 8);
    return IMPAI_AFIELD_PX > 0 && d->in->ti[b->type].cat != IMPAI_C_COMMANDER && *home > IMPAI_AFIELD_PX;
}

static int rung_afield_mex(IMPAI_DEC* d, IMPAI_ASK* a)
{
    IMPAI_MEX mx;
    uint32_t home;
    return afield(d, a->b, &home) && d->in->st->opened && d->commander.slot && !d->com_held && !impai_metal_map(d) &&
           !surplus_waits(d) && choose_mex_seat(d, d->menu, a->n, &mx) &&
           impai_build_spot_near(d, a->b, &mx, home < INT32_MAX ? (int)home : INT32_MAX);
}

/* THE BASE'S PATCH COMES BACK FIRST: once the seat has a plant, a free patch within IMPAI_NEAR_MEX_R of the anchor
   -- held, unthreatened, by every test of the extractor's own row -- is the builder's order ahead of the plant,
   the defence and the store's assist. WHY: the base's extractors are the seat's longest-lived (median life 6 100-
   7 500 ticks within 750 px of the start against 3 600 past 3 000) and the most often lost (58 % of a rusher's
   losses and 54 % of a base's lie within 1 024 px of the start), and a patch lost there stood free a median 2 600-
   2 950 ticks, a quarter of them 6 000 or more, with 85-90 % of the seat's builders on another build 300 ticks
   after the loss. MEASURED 2026-11-29 in the coarse simulator (rush against base, 4 maps x 32 games to 36 000).
   BOUND: one build order on a patch no claim holds; the row ends with the base's free patches. */
static int rung_near_mex(IMPAI_DEC* d, IMPAI_ASK* a)
{
    IMPAI_MEX mx;
    int y;
    if (IMPAI_NEAR_MEX_R <= 0 || !d->in->st->opened || impai_metal_map(d) || !choose_mex_seat(d, d->menu, a->n, &mx)) return 0;
    d->spot_near = IMPAI_NEAR_MEX_R;
    y = impai_build_spot(d, a->b, &mx);
    d->spot_near = 0;
    return y;
}

/* the extractor, and THE RECLAIM before it: one rung, since the feature is weighed against the extractor this
   builder has a site for */
static int rung_mex(IMPAI_DEC* d, IMPAI_ASK* a)
{
    const IMPAI_BRAIN_IN* in = d->in;
    IMPAI_MEX mx;
    int t;
    if (!(choose_mex_seat(d, d->menu, a->n, &mx) && !surplus_waits(d))) return 0;
    if (d->done[IMPAI_C_MEX] > 0 && impai_econ_open_mex(d) &&
        (impai_metal_map(d) || impai_spot_pick(d, a->b, &mx, NULL)) &&
        impai_build_reclaim(d, a->b, (double)d->m_steady / (double)d->done[IMPAI_C_MEX] / 30.0))
        return 1;
    return impai_metal_map(d) ? ((t = impai_mex_at(d, &mx, in->st->ax * 16 + 8, in->st->az * 16 + 8)) &&
                                 impai_build_ring(d, a->b, t))
                              : impai_build_spot(d, a->b, &mx);
}

static int rung_short_reclaim(IMPAI_DEC* d, IMPAI_ASK* a) { return d->m_short && impai_build_reclaim(d, a->b, 0.0); }

/* THE UPGRADE: a builder replaces one of the seat's standing extractors with a larger one of its menu when
   that pays back sooner than the seat's other buy:
       pay = reclaim + build + (cost_new - metal_old + made x (reclaim + build))
                               / (made x (mgain_new / mgain_old - 1) - (use_new - use_old) / p)
   passes, costs and the energy the new one uses more a pass in metal at THE CONTENT'S PRICE OF METAL;
   - made: the metal a pass the standing extractor makes, measured (THE PATCH'S RECORD, impai.h), so a rich
     patch is upgraded and a poor one is not, and the new one's gain is the old one's by the two extraction
     rates;
   - reclaim: metal_old x 320 / the builder's workertime ticks -- the engine's unit reclaim hits every 16 ticks
     for workertime x maxdamage x 15 / (metal cost x 300) and credits the whole metal cost at the death
     (engine/weapons.md, ReclaimUnit 0x404730, the step 0x438650; engine/memory.md, the kind-5 credit) --, a
     retail extractor 160 ticks by a vehicle constructor; build: buildtime / W (THE SEAT BUILDS AS ONE);
   - made x (reclaim + build): what the patch does not make meanwhile.
   Taken when pay is within THE HORIZON, no longer than the makers' chain's (IMPAI_DEC.mk_pay, with a chain),
   and the new extractor fits (THE FIT); the least pay first, ties to the lower slot; never an extractor
   another builder is on (impai_mex_job_at), nor one of another ground (water for land). THE UNIT DATA, a
   patch of 2 metal a pass, W 1 400: retail's moho mine (1 508 metal, 8 700 energy, 3 x the rate, 15 energy a
   pass against the extractor's 3) gains 4 less 1.39 and pays in 31 + 969 = 1 000 passes against its chain's
   628 to 672, so retail's seat goes to the chain; without the energy it uses the mine read 663 and took the
   chain's place, 43 mines against 3 and 17 reactors against 24 in 128 games (MEASURED 2026-12-03, the coarse
   simulator, runs/sim-ret-pay17-base). Escalation's (754 and 8 700 at 12.07, the same rates and energy) 18 +
   486 = 504 against its chain's 780, so Escalation's seat upgrades its good patches first. By the data, with no rule of ours (the owner's rule, 2026-12-03: in retail the moho mine is
   seldom worth it; other contents differ). Not before the opening is
   done, under THE PRESSURE, nor where the metal producers wait (surplus_waits).
   BOUND: the builder's menu x the seat's buildings x IMPAI_PATCH_MEM rows; one order pair a decision. */
/* THE UPGRADE's best over a menu, for a builder of type `builder`: the least payback within `limit` passes,
   FLT_MAX for none; the extractor's index in the census's buildings into *slot and the new type into *type */
static float upgrade_best(IMPAI_DEC* d, const uint16_t* menu, int n, int builder, float limit, int* slot, int* type)
{
    const IMPAI_BRAIN_IN* in = d->in;
    const IMPAI_BRAIN* st = in->st;
    const unsigned own = in->ti[builder].workertime, W = own && d->wt_seat > own ? d->wt_seat : own;
    float best = FLT_MAX;
    int bs = -1, bt = 0, i, k, m;
    if (!W || !(d->e_per_m > 0.0f)) return FLT_MAX;
    for (k = 0; k < n; k++) {
        const int t = menu[k];
        WQ_DEF_ECON e, eo;
        if (t >= (int)in->nti || in->ti[t].cat != IMPAI_C_MEX || !(in->ti[t].mgain > 0.0f) ||
            !d->q->ops->def_econ(d->q, t, &e) || !(e.cost_m >= 0.0f) || !(e.cost_e >= 0.0f) ||
            !(e.cost_m <= FLT_MAX) || !(e.cost_e <= FLT_MAX) || !fits(d, &e, builder))
            continue;
        for (i = 0; i < d->nstructs; i++) {
            const IMPAI_STRUCT* s = &d->structs[i];
            const IMPAI_TINFO* o = &in->ti[s->type];
            float made = 0.0f, gain, tr, tb, pay;
            if (s->cat != IMPAI_C_MEX || !s->finished || !(o->mgain > 0.0f) || !(in->ti[t].mgain > o->mgain) ||
                ((in->ti[t].flags ^ o->flags) & IMPAI_TF_WATER) || impai_mex_job_at(d, &s->r))
                continue;
            for (m = 0; m < IMPAI_PATCH_MEM; m++) {
                const IMPAI_PATCHMEM* r = &st->patch_mem[m];
                if (r->type == s->type && r->up && r->x0 == s->r.x0 && r->z0 == s->r.z0) made = r->made;
            }
            if (!(made > 0.0f) || !d->q->ops->def_econ(d->q, s->type, &eo) || !(eo.cost_m >= 0.0f)) continue;
            gain = made * (in->ti[t].mgain / o->mgain - 1.0f) - (o->egain - in->ti[t].egain) / d->e_per_m;
            if (!(gain > 0.0f)) continue;
            tr = eo.cost_m * 320.0f / (float)own / (float)HORIZON_PASS;
            tb = (float)e.buildtime / (float)W;
            pay = tr + tb + (e.cost_m + e.cost_e / d->e_per_m - eo.cost_m + made * (tr + tb)) / gain;
            if (pay > limit) continue;
            if (pay < best || (pay == best && s->slot < d->structs[bs].slot)) {
                best = pay;
                bs = i;
                bt = t;
            }
        }
    }
    if (slot) *slot = bs;
    if (type) *type = bt;
    return best;
}

static int rung_upgrade(IMPAI_DEC* d, IMPAI_ASK* a)
{
    const float horizon = (float)d->now / (float)HORIZON_PASS;
    int bs = -1, bt = 0;
    if (!d->in->st->opened || (d->gates & IMPAI_G_PRESSED) || surplus_waits(d)) return 0;
    seat_maker(d);
    upgrade_best(d, d->menu, a->n, a->b->type, d->mk_pay > 0.0f && d->mk_pay < horizon ? d->mk_pay : horizon, &bs, &bt);
    return bs >= 0 && impai_build_upgrade(d, a->b, &d->structs[bs], bt);
}

/* THE TECH-UP PAYS: the seat wants its next build tech for the economy when the best buy an advanced
   builder would bring -- THE NEXT MAKER AND ITS ENERGY over the seat's menus and that builder's together, or
   THE UPGRADE of a standing extractor by it -- pays back, the way there included, within THE HORIZON and
   sooner than the best the seat can buy now (IMPAI_DEC.mk_pay; with no chain now, the horizon alone):
       pay = (cost_plant + cost_builder) / income + buildtime_plant / W + buildtime_builder / W_plant + buy
   passes: the entry at what the seat makes a pass in all, metal and energy at THE CONTENT'S PRICE OF METAL --
   the passes of its whole income the plant and its builder cost --, the two builds, and the buy's own payback.
   The way there is every plant on the finished builders' menus whose build tech is above the seat's plants'
   and builders' (IMPAI_TINFO.ctech against ftop and cons_top) and every constructor of that tech on its
   menu; THE CHOICE picks the plant after the want, as for the military's tech-up, and THE ADVANCED BUILDER
   orders the constructor. WHY THE WHOLE INCOME: the seat buys the chain's buildings one after another out of
   what it makes, so over the buy's own payback the entry is shared among all of them; priced against the
   first building alone it would wait for a game twice as long.
   THE BORDER (the owner's rule, 2026-12-03): not while free patches that pay stand on the seat's held ground
   for more builders than it has (impai_patch_safe_open against its constructors): a plain extractor there
   returns sooner than any of this, and builders are what take them. A patch the seat keeps losing is closed
   by THE PATCH THAT PAYS and does not hold the tech-up back.
   THE UNIT DATA, retail's Arm at an income of 25 metal and 400 energy a pass (71 in metal) and W 1 400: the
   advanced vehicle plant and its constructor about 2 900 in metal, 41 passes, the builds 22, the reactor's
   chain 628: 691 against the collectors' chain of 782, due from GameTime 20 700. Escalation's: a moho
   extractor on a patch of 2 metal a pass 504 and the entry about 60, against its chain's 780.
   Not before the opening is done, nor with no income. BOUND: IMPAI_SEA_BUILDERS menus for the plants, TECH_WAYS
   plants' menus for the constructors, and for each of TECH_WAYS constructors one chain_over and one
   upgrade_best. */
#define TECH_WAYS 12
int impai_econ_tech_pays(IMPAI_DEC* d)
{
    const IMPAI_BRAIN_IN* in = d->in;
    const int wet = anchor_wet(d);
    const float horizon = (float)d->now / (float)HORIZON_PASS;
    const float income = (d->pm_in > 0.0f ? d->pm_in : 0.0f) +
                         (d->e_per_m > 0.0f && d->pe_in > 0.0f ? d->pe_in / d->e_per_m : 0.0f);
    uint16_t fs[TECH_WAYS], cs[TECH_WAYS], bt[IMPAI_SEA_BUILDERS + 1];
    uint8_t cf[TECH_WAYS];
    float now;
    int nfs = 0, ncs = 0, b, k, i, j, nbt;
    if (!in->st->opened || !(d->e_per_m > 0.0f) || !(income > 0.0f) || !d->wt_seat) return 0;
    seat_maker(d);          /* before the patches are counted: THE PATCH THAT PAYS reads the chain's payback */
    if (impai_patch_safe_open(d) > (int)d->count[IMPAI_C_CONS]) return 0;      /* THE BORDER */
    now = d->mk_pay > 0.0f ? d->mk_pay : FLT_MAX;
    for (b = 0; b < d->nbtype; b++) {
        const int n = d->q->ops->build_options(d->q, d->btype[b], d->menu3, WQ_TYPES_MAX);
        for (k = 0; k < n && nfs < TECH_WAYS; k++) {
            const unsigned p = d->menu3[k];
            if (p >= in->nti || in->ti[p].cat != IMPAI_C_FACTORY || ((in->ti[p].flags & IMPAI_TF_WATER) && !wet) ||
                in->ti[p].ctech <= d->ftop || in->ti[p].ctech <= d->cons_top || !in->ti[p].workertime)
                continue;
            for (i = 0; i < nfs && fs[i] != p; i++) {}
            if (i == nfs) fs[nfs++] = (uint16_t)p;
        }
    }
    for (i = 0; i < nfs; i++) {
        const int n = d->q->ops->build_options(d->q, fs[i], d->menu3, WQ_TYPES_MAX);
        for (k = 0; k < n && ncs < TECH_WAYS; k++) {
            const unsigned c = d->menu3[k];
            if (c >= in->nti || in->ti[c].cat != IMPAI_C_CONS || in->ti[c].ctech <= d->cons_top || !in->ti[c].workertime)
                continue;
            for (j = 0; j < ncs && cs[j] != c; j++) {}
            if (j < ncs) continue;
            cs[ncs] = (uint16_t)c;
            cf[ncs++] = (uint8_t)i;
        }
    }
    nbt = d->nbtype < IMPAI_SEA_BUILDERS ? d->nbtype : IMPAI_SEA_BUILDERS;
    memcpy(bt, d->btype, (size_t)nbt * sizeof bt[0]);
    for (j = 0; j < ncs; j++) {
        const unsigned f = fs[cf[j]];
        WQ_DEF_ECON ef, ec;
        CHAIN c;
        float way, buy;
        int n;
        if (!d->q->ops->def_econ(d->q, (int)f, &ef) || !d->q->ops->def_econ(d->q, cs[j], &ec) ||
            !(ef.cost_m >= 0.0f) || !(ef.cost_e >= 0.0f) || !(ec.cost_m >= 0.0f) || !(ec.cost_e >= 0.0f) ||
            !(ef.cost_m <= FLT_MAX) || !(ef.cost_e <= FLT_MAX) || !(ec.cost_m <= FLT_MAX) || !(ec.cost_e <= FLT_MAX))
            continue;
        way = (ef.cost_m + ec.cost_m + (ef.cost_e + ec.cost_e) / d->e_per_m) / income +
              (float)ef.buildtime / (float)d->wt_seat + (float)ec.buildtime / (float)in->ti[f].workertime;
        if (!(way < horizon) || !(way < now)) continue;
        bt[nbt] = cs[j];
        chain_over(d, bt, nbt + 1, horizon - way, &c);
        buy = c.mk ? c.pay : FLT_MAX;
        n = d->q->ops->build_options(d->q, cs[j], d->menu3, WQ_TYPES_MAX);
        {
            const float up = upgrade_best(d, d->menu3, n, cs[j], horizon - way, NULL, NULL);
            if (up < buy) buy = up;
        }
        if (buy < FLT_MAX && way + buy <= horizon && way + buy < now) return 1;
    }
    return 0;
}

/* THE STORE THAT PAYS: a storage building is bought for what a larger store would have kept, measured.
   THE STORE'S RECORD (impai.h; store_read, once a decision): for each resource, what the seat made past what
   it asked while its store stood full (IMPAI_STORE_FULL of its storage: lost to the pass's cap,
   0x401AFE..0x401B27, engine/weapons.md, The settle), what it asked past what it made while the store stood
   empty (below IMPAI_E_EMPTY), and the times the store went from full to empty. A store larger by S carries
   at most S from each full spell into the empty one after it, and never more than was lost nor more than
   was missed, so over the record's time a storage building of metalstorage Sm and energystorage Se returns
       kept = min(over, under, cycles x S)    of each resource,
       pay  = buildtime / W + cost / ((kept_m + kept_e / p) / passes recorded)
   passes, costs and energy in metal at THE CONTENT'S PRICE OF METAL. Bought, the least payback on the
   builder's menu, when that is within THE HORIZON and no longer than the makers' chain's, and the building
   fits (THE FIT); the record then starts again, so the next one is bought on what the larger store still
   loses. A seat whose store never both fills and empties buys none: its storage returns nothing, whatever
   it costs -- which is retail's and Escalation's seat with THE MAKERS switching on the spare (by the rule,
   with no figure of ours). The candidates: a building of no category and no weapon whose def stores
   either resource. Not before the opening is done, nor under THE PRESSURE. BOUND: the builder's menu, one def
   read a candidate. */
static void store_read(IMPAI_DEC* d)
{
    IMPAI_STOREMEM* m = &d->in->st->store_mem;
    const WQ_ECON* e = &d->e;
    const float store[2] = { e->metal, e->energy }, max[2] = { e->metal_max, e->energy_max };
    const float flow[2] = { e->metal_in - e->metal_out, e->energy_in - e->energy_out };
    float dt;
    int r;
    if (!m->at || m->at > d->now || m->since > d->now) {
        memset(m, 0, sizeof *m);
        m->since = m->at = d->now ? d->now : 1;
        return;
    }
    dt = (float)(d->now - m->at) / (float)HORIZON_PASS;
    if (dt > 1.0f) dt = 1.0f;       /* the flows are one pass's: a longer gap counts one */
    m->at = d->now;
    for (r = 0; r < 2; r++) {
        if (!(max[r] > 0.0f)) continue;
        if (store[r] >= IMPAI_STORE_FULL * max[r]) {
            m->full[r] = 1;
            if (flow[r] > 0.0f) m->over[r] += flow[r] * dt;
        } else if (store[r] < IMPAI_E_EMPTY * max[r]) {
            if (m->full[r] && m->cycles[r] < 0xFFFF) m->cycles[r]++;
            m->full[r] = 0;
            if (flow[r] < 0.0f) m->under[r] -= flow[r] * dt;
        }
    }
}

static int rung_store(IMPAI_DEC* d, IMPAI_ASK* a)
{
    const IMPAI_BRAIN_IN* in = d->in;
    IMPAI_STOREMEM* m = &in->st->store_mem;
    const unsigned own = in->ti[a->b->type].workertime, W = own && d->wt_seat > own ? d->wt_seat : own;
    const float horizon = (float)d->now / (float)HORIZON_PASS;
    const float passes = d->now > m->since ? (float)(d->now - m->since) / (float)HORIZON_PASS : 0.0f;
    float best = FLT_MAX, limit;
    int k, r, bt = 0;
    if (!in->st->opened || (d->gates & IMPAI_G_PRESSED) || !W || !(d->e_per_m > 0.0f) || !(passes >= 1.0f)) return 0;
    if (!m->cycles[0] && !m->cycles[1]) return 0;
    seat_maker(d);
    limit = d->mk_pay > 0.0f && d->mk_pay < horizon ? d->mk_pay : horizon;
    for (k = 0; k < a->n; k++) {
        const int t = d->menu[k];
        const IMPAI_TINFO* ti;
        WQ_DEF_ECON e;
        float cap[2], kept = 0.0f, pay;
        if (t >= (int)in->nti) continue;
        ti = &in->ti[t];
        if (ti->cat != IMPAI_C_OTHER || (ti->flags & (IMPAI_TF_MOBILE | IMPAI_TF_HITDRY | IMPAI_TF_HITWET | IMPAI_TF_HITAIR)) ||
            !d->q->ops->def_econ(d->q, t, &e) || !e.building || !(e.mstore > 0.0f || e.estore > 0.0f) ||
            !(e.cost_m >= 0.0f) || !(e.cost_e >= 0.0f) || !(e.cost_m <= FLT_MAX) || !(e.cost_e <= FLT_MAX) ||
            !fits(d, &e, a->b->type))
            continue;
        cap[0] = e.mstore;
        cap[1] = e.estore;
        for (r = 0; r < 2; r++) {
            float v = m->over[r] < m->under[r] ? m->over[r] : m->under[r];
            if (!(cap[r] > 0.0f)) continue;
            if ((float)m->cycles[r] * cap[r] < v) v = (float)m->cycles[r] * cap[r];
            kept += r ? v / d->e_per_m : v;
        }
        if (!(kept > 0.0f)) continue;
        pay = (float)e.buildtime / (float)W + (e.cost_m + e.cost_e / d->e_per_m) * passes / kept;
        if (pay > limit) continue;
        if (pay < best || (pay == best && t < bt)) {
            best = pay;
            bt = t;
        }
    }
    if (!(bt && impai_build_ring(d, a->b, bt))) return 0;
    memset(m, 0, sizeof *m);
    m->since = m->at = d->now ? d->now : 1;
    return 1;
}

static int rung_energy(IMPAI_DEC* d, IMPAI_ASK* a)
{
    const float now = energy_want(d, a->keep), feed = maker_feed(d);
    int t = 0;
    if (now > 0.0f) t = energy_pick(d, d->menu, a->n, a->b, now);
    else if (now + 1.1f * feed > 0.0f) {       /* THE FEED'S BUILDING */
        seat_maker(d);
        t = d->mk_energy && on_menu(d->menu, a->n, d->mk_energy) ? (int)d->mk_energy : 0;
    }
    if (!(t && impai_build_ring(d, a->b, t))) return 0;
    energy_ordered(d, t);
    return 1;
}

/* THE PLANTS' ENERGY: ahead of the extractor, an idle builder builds energy while the seat's expected net income --
   e_expect, each finished unit's gain with the extractors' upkeep taken off and the wind at the map's mean, plus the
   energy frames and orders standing (pe_extra) -- is below what its plants ask making their army non-stop: THE
   PLANTS' DRAWS' metal (draw_m, every plant standing or framed) at THE CONTENT'S PRICE OF METAL (e_per_m). It is
   THE OPENING'S DRAW carried past the first plant: each further plant brings the energy for its draw while its
   frame is built, and energy a raid killed or extractors' upkeep took is made good before the store shows it.
   WHY ABOVE THE EXTRACTOR: the ladder's energy rule stands under the extractor's, and a seat whose commander walks
   out for patches always has one, so past the opening energy was built in a stall only -- outside one the commander
   began 0.1-0.8 energy buildings a game to GameTime 18 000 on seven of eight seats, against 3.2-7.7 extractors --
   after the store had emptied, the extractors had stopped paying and the builder had the walk home to make. WHY
   THE UNIT DATA AND NOT THE FLOWS: the last pass's request swings with the commander's own build (56 a pass, and
   135 a pass 390 ticks later with the commander at a frame: Full Moon, a diagnostic build), and a target read from
   it buys energy for the peak: with the energy rule itself asked above the extractor's the store stood at 90 % or
   more for 26-73 % of GameTime 9 000-18 000 and the second plant came later (plants at GameTime 9 000 2.0 -> 1.6
   for Comet Catcher's base seat, 1.6 -> 1.0 for Wretched Ridges' rusher; MEASURED 2026-11-29, the coarse
   simulator, 4 maps x 32 games).
   BOUND: each order adds its gain to pe_extra before the next builder is asked, so the rule orders energy up to
   the plants' draw and no further, at most IMPAI_IDLE_CAP x 2 + IMPAI_NANO_MAX plants' worth; with no plant the
   draw is 0 and it orders nothing. The builders' own draws are left to the store and to the stall's energy.
   BY THE PLAN (plants_energy): BASE asks the row, RUSH does not. The rusher's metal is its raiders' and its
   commander's patches': head to head against the brain without the row (the coarse simulator, 4 maps x 64 games a
   style, 2026-11-29) the base style's seat won 105 games to 49 with the row and 98 to 64 without, the rush
   style's 82 to 81 with it and 110 to 65 without (1.3 extractors fewer at GameTime 18 000); asking only builders
   within 1 024 or 1 536 px of the anchor left the rush style's loss as it was (82 : 85, 83 : 81). */
static int rung_plants_energy(IMPAI_DEC* d, IMPAI_ASK* a)
{
    int t;
    if (!(d->in->plan->plants_energy && d->e_expect + d->pe_extra < d->e_per_m * d->draw_m &&
          (t = energy_pick(d, d->menu, a->n, a->b, energy_want(d, a->keep))) && impai_build_ring(d, a->b, t)))
        return 0;
    energy_ordered(d, t);
    return 1;
}

/* THE MAKER: with no maker switched off and the energy store at 0.8 of its storage or more, a builder builds
   the seat's next maker (THE NEXT MAKER; with none, its menu's own best) while the energy the seat makes past
   what it asks runs one more. THE SEAT'S NEXT MAKER ONLY: a builder whose menu does not hold it builds none, so
   the spare planned for a moho metal maker is not taken by a constructor's sixteen metal makers first. */
static int rung_maker(IMPAI_DEC* d, IMPAI_ASK* a)
{
    int t;
    seat_maker(d);
    if (d->mk_next && d->in->ti[d->mk_next].cat != IMPAI_C_MAKER) return 0;    /* a switch: THE FEED'S BUILDING's */
    return !surplus_waits(d) && !d->mk_off_n &&
           (t = d->mk_next ? (on_menu(d->menu, a->n, d->mk_next) ? (int)d->mk_next : 0)
                           : choose_maker(d, d->menu, a->n)) &&
           (!(d->in->ti[t].egain > 0.0f) ||        /* a maker of no energy cost asks no spare */
            (d->e.energy > 0.8f * d->e.energy_max &&
             d->e.energy_in - d->e.energy_out - d->mk_lag_e - d->mk_new_e > d->in->ti[t].egain)) &&
           impai_build_ring(d, a->b, t);
}

/* THE HARVEST: a builder the ladder has nothing else for reclaims outside a surplus, where the metal it brings
   is what the seat spends next, and not in one, where the assist spends faster what the store holds; the
   reclaim's worth is held to the store's room, so a full store harvests nothing. A builder with a menu was
   asked with min_rate 0 at the short reclaim's rung while the seat is short; this is its one other zero-rate ask */
static int rung_harvest(IMPAI_DEC* d, IMPAI_ASK* a)
{
    return (a->n > 0 ? !d->m_short && !d->surplus : d->m_short || !d->surplus) && impai_build_reclaim(d, a->b, 0.0);
}

static int rung_assist(IMPAI_DEC* d, IMPAI_ASK* a) { return impai_build_assist(d, a->b); }

/* THE COMMANDER SPENDS THE STORE: with the metal store at IMPAI_ASSIST_STORE of its storage or more, the commander
   helps the nearest unfinished building or plant's product within comm_r (THE ASSIST) ahead of the extractor it
   would walk out for. A store that full is metal the plants are not spending, and the commander's worker time on a
   plant's product turns it into army at once, where an extractor adds income the store already cannot use. A help
   ends with its frame (impai_build.c, NO BUILDER GUARDS), so the commander is asked again at each product and goes
   back to its extractors once the store falls under the line. Not in THE HOLD, which keeps the store. */
static int rung_store_assist(IMPAI_DEC* d, IMPAI_ASK* a)
{
    return d->in->ti[a->b->type].cat == IMPAI_C_COMMANDER && !d->hold && d->e.metal_max > 0.0f &&
           d->e.metal >= IMPAI_ASSIST_STORE * d->e.metal_max && impai_build_assist(d, a->b);
}

/* THE LADDER'S ORDER: the rungs of THE LADDER, one row each, asked top to bottom; a builder takes the first that
   gives it an order. A row is asked of the builders its `who` names, while a request it serves stands and none it
   waits for does, with its gates as its `on` and `veto` say, and not of a builder held by its far record where it
   is `near`; what else a rung asks -- the posture, the income, the builder's menu, a site -- is its function's.
   The order is this table and nowhere else.
   - A HELPER is asked the rungs down to the short reclaim and keeps its assist for the rest (THE LADDER). One with
     no menu is asked the short reclaim alone.
   - The plant waits for the sea plant: while that request stands a land plant is not asked, and a sea search with
     no site at all ends it, so the plant is asked of the same builder in the same decision.
   - The frame resumed is held by the sea plant's gates (impai_brain.c, THE VETOES): the hold and both stalls.
   - An idle builder with no menu is asked the last two rungs; its reclaim while the seat is short is the
     harvest's.
   - The opening's energy stands above every plant and the extractor (THE OPENING'S ENERGY); a helper keeps its
     assist, as at the energy rung.
   - A constructor afield is asked its nearer patch under the starved seat's extractor alone (THE BUILDER AFIELD).
   - In the opening the stall's energy is asked under the first plant: its top row passes the builder on and
     the row under the plant asks it (THE STALL YIELDS TO THE FIRST PLANT).
   - The energy for the plants' draw stands above the extractor (THE PLANTS' ENERGY); the energy rule under the
     extractor keeps the rest of its target.
   INVARIANT, what the gate columns rest on: IMPAI_DEC.gates is set once, after the last write of hold, e_stall
   and m_stall (impai_brain.c, economy), so a gate's bit and its flag agree throughout the assignment.
   impai_brain_test.c, check_ladder_rows, holds the rows and their order. */
#define RQ(k)       (1u << IMPAI_W_##k)
#define ASK_MENUS   (IMPAI_ASK_MENU | IMPAI_ASK_HELPER)
#define ASK_IDLE    (IMPAI_ASK_MENU | IMPAI_ASK_BARE)
#define G_SPEND     (IMPAI_G_HOLD | IMPAI_G_M_STALL | IMPAI_G_E_STALL)
const IMPAI_RUNG impai_ladder[] = {
    /* name             who                                serves                  waits    near on               veto */
    { "starved-mex",   IMPAI_ASK_MENU,                    0,                      0,       0, IMPAI_G_M_STALL, 0,       rung_starved_mex },
    { "afield-mex",    IMPAI_ASK_MENU,                    0,                      0,       0, 0,               0,       rung_afield_mex },
    { "stall-energy",  ASK_MENUS,                         0,                      0,       0, IMPAI_G_E_STALL, 0,       rung_stall_energy },
    { "open-energy",   IMPAI_ASK_MENU,                    0,                      0,       0, 0,               0,       rung_open_energy },
    { "near-mex",      IMPAI_ASK_MENU,                    0,                      0,       0, 0,               0,       rung_near_mex },
    { "sea-frame",     ASK_MENUS,                         0,                      0,       1, 0,               G_SPEND, rung_sea_frame },
    { "sea-plant",     ASK_MENUS,                         RQ(SEA),                0,       1, 0,               0,       rung_sea_plant },
    { "plant",         ASK_MENUS,                         RQ(FACTORY) | RQ(TECH), RQ(SEA), 1, 0,               0,       rung_plant },
    { "stall-yielded", ASK_MENUS,                         0,                      0,       0, IMPAI_G_E_STALL, 0,       rung_stall_yielded },
    { "defence",       ASK_MENUS,                         RQ(DEF),                0,       0, 0,               0,       rung_def },
    { "anti-air",      ASK_MENUS,                         RQ(AA),                 0,       0, 0,               0,       rung_aa },
    { "sensor",        ASK_MENUS,                         RQ(SENSOR),             0,       0, 0,               0,       rung_sensor },
    { "plants-energy", IMPAI_ASK_MENU,                    0,                      0,       0, 0,               0,       rung_plants_energy },
    { "store-assist",  IMPAI_ASK_MENU,                    0,                      0,       0, 0,               0,       rung_store_assist },
    { "extractor",     IMPAI_ASK_MENU,                    0,                      0,       0, 0,               0,       rung_mex },
    { "short-reclaim", ASK_MENUS | IMPAI_ASK_HELPER_BARE, 0,                      0,       0, 0,               0,       rung_short_reclaim },
    { "upgrade",       IMPAI_ASK_MENU,                    0,                      0,       0, 0,               0,       rung_upgrade },
    { "store",         IMPAI_ASK_MENU,                    0,                      0,       0, 0,               0,       rung_store },
    { "energy",        IMPAI_ASK_MENU,                    0,                      0,       0, 0,               0,       rung_energy },
    { "maker",         IMPAI_ASK_MENU,                    0,                      0,       0, 0,               0,       rung_maker },
    { "harvest",       ASK_IDLE,                          0,                      0,       0, 0,               0,       rung_harvest },
    { "assist",        ASK_IDLE,                          0,                      0,       0, 0,               0,       rung_assist },
};
const int impai_ladder_n = (int)(sizeof impai_ladder / sizeof impai_ladder[0]);
#undef RQ
#undef ASK_MENUS
#undef ASK_IDLE
#undef G_SPEND

static int assign(IMPAI_DEC* d, const IMPAI_UNITREF* b, int helper)
{
    IMPAI_ASK a;
    unsigned who;
    int k;
    memset(&a, 0, sizeof a);
    a.b = b;
    a.n = d->q->ops->build_options(d->q, b->type, d->menu, WQ_TYPES_MAX);
    a.keep = d->e_per_m * d->pm_in;
    a.far = impai_far(d, b);
    who = helper ? (a.n > 0 ? IMPAI_ASK_HELPER : IMPAI_ASK_HELPER_BARE) : (a.n > 0 ? IMPAI_ASK_MENU : IMPAI_ASK_BARE);
    for (k = 0; k < impai_ladder_n; k++) {
        const IMPAI_RUNG* r = &impai_ladder[k];
        const unsigned open = requests_open(d);     /* read at each rung: the one above may have ended a request */
        if (!(r->who & who) || (d->gates & r->on) != r->on || (d->gates & r->veto) || (r->near && a.far) ||
            (r->serves && !(open & r->serves)) || (open & r->waits))
            continue;
        if (r->serve(d, &a)) return 1;
        if (a.held) return 0;
    }
    return 0;
}

/* Idle builders in slot order, then the helpers for the wants they answer
   (THE LADDER's helper), at most assign_max of them, while the decision's commands last. An idle builder whose BUILD
   or reclaim job this decision did not check waits for the check, which may record its feature as one it
   could not reach (impai_brain.c, job_checks). A helper whose job is no longer an assist is skipped: the census lists the helpers before the walk checks
   run (impai_brain.c), and a helper the walk check turned back this decision has had its order, the turn back's
   move, which a second WQ_CMD_NEW here would replace, spending a second root. It is idle at the next census and
   takes the ladder then.
   THE ATTENTION: a persona's att_eco holds the builders busy at once -- the census's busy ones, the commander's
   economy job among them, and the idle builders this decision makes busy (IMPAI_DEC.busied; impai_econ_room) --
   so an idle builder past it waits. A helper given another task here stays one busy builder:
   it needs no room and takes none, though it spends one of the decision's assign_max orders. The governor keeps
   no more builders than this (cons_room): its constructors and the commander.
   THE RELEASE, in THE HOLD (impai_brain.c, economy): a helper whose target is not an economy building's frame --
   a factory it guards, a factory's product, a plant's frame -- is given the ladder an idle builder gets, and is
   stopped (resolver mode 10, then the order, as the job checks' stop) when the ladder has nothing for it.
   INVARIANT, an ordering by the job field: the helper's job ends only together with an order that replaces its
   head -- the ladder's order, or a stop the resolver accepted and the WORLDQ queued -- so no finished builder is
   left with a busy head and no job, and THE HAND-BACK's invariant stays true: every finished builder is listed
   idle, as a helper or as jobbed. A guard never ends by itself, so an unlisted guard would be lost for the game.
   [INFERRED: a stopped builder's list empties and the controller's Standby, flagged 0x4000 (0x43B9AD..0x43BA3A,
   engine/orders.md), makes it idle at the next census, as the job checks' stop relies on.] BOUND: the census's
   helpers, at most IMPAI_IDLE_CAP, each with one search of at most IMPAI_NANO_MAX frames; every order within
   assign_max and the roots. RESIDUAL: an economy frame past the census's IMPAI_NANO_MAX is not found, and its
   helper is released (one order).
   THE RELEASE runs in its own pass, after the idle builders and before the economy helpers' reassignment, so the
   helpers on economy frames never take a root or an assignment a release needs. IT IS NEVER STARVED BY A
   BUDGET: with the economy's bucket limiting the decision (IMPAI_BRAIN_IN.acts 0 or more) and a helper to release
   in the hold (impai_release_keep), THE YARD, THE MAKERS and the idle loop leave the decision's last root, and
   the last two its last assignment, to the release pass, so each decision with a command to give releases one;
   idle builders, which appear whenever a build ends, yard moves and maker switches cannot
   take every root decision after decision. With no budget nothing is kept. The job checks and the walk checks
   run first and are not held back: a stop and a turn back are each one order a builder's job asks for once. */
int impai_econ_room(const IMPAI_DEC* d)
{
    const int att = d->in->persona->att_eco;
    return !att || d->nbusy + d->busied < att;
}

/* 1 when helper h assists an economy building's frame the census found (THE RELEASE's test) */
static int helper_eco(const IMPAI_DEC* d, const IMPAI_UNITREF* h)
{
    const uint16_t target = d->in->job[h->slot].target;
    int k;
    for (k = 0; k < d->nnano; k++)
        if (d->nano[k].slot == target) return IMPAI_ECO_CAT(d->in->ti[d->nano[k].type].cat);
    return 0;
}

/* 1 when helper h is one THE RELEASE takes off its work: in an assist, on no economy building's frame */
static int releasable(const IMPAI_DEC* d, const IMPAI_UNITREF* h)
{
    return d->in->job[h->slot].kind == IMPAI_JOB_ASSIST && !helper_eco(d, h);
}

int impai_release_keep(const IMPAI_DEC* d)
{
    int i, keep = 0;
    if (d->in->acts >= 0 && d->hold)
        for (i = 0; i < d->nhelpers && !keep; i++) keep = releasable(d, &d->helpers[i]);
    return keep;
}

/* THE RELEASE of helper h: the ladder an idle builder gets, else a stop; 1 when either was given */
static int release(IMPAI_DEC* d, const IMPAI_UNITREF* h)
{
    IMPAI_JOB* j = &d->in->job[h->slot];
    int a;
    if (assign(d, h, 0)) return 1;
    if (d->roots < d->root_cap && (a = d->q->ops->can(d->q, h->slot, 10, (int)WQ_NONE, h->pos)) > 0) {
        WQ_CMD c;
        memset(&c, 0, sizeof c);
        c.verb = WQ_CMD_NEW;
        c.action = (uint8_t)a;
        c.unit = h->slot;
        c.target = (uint16_t)WQ_NONE;
        memcpy(c.pos, h->pos, sizeof c.pos);
        if (impai_give(d, &c) == WQ_OK) {
            impai_job_end(j);
            return 1;
        }
    }
    return 0;
}

/* THE AIR PLANT FOR THE BLIND'S BUILDER, before the idle builders: the choice's plant the air plant for the blind
   (plant_choice), each builder that can take it is asked in turn -- the idle builders the idle loop would ask (no
   BUILD or reclaim job, THE ATTENTION's room), then the helpers on an assist, each not held from plants by its far
   record, then THE AIR PLANT TAKES THE ENERGY BUILDER (the owner's decision, 2026-11-17): the builders on an energy
   build (energy_leaver) -- whose menu holds the plant; each places it by THE AIR PLANT'S OWN SEARCH
   (impai_build_air: the base ring, then outside it), and the first that does is given it, its job the plant's, so
   the loops after this pass it over (the idle loop and the stall's skip a BUILD job, the helpers' an assist that is
   no longer one); a leaver's energy frame stays where it was ordered, for the assist or a later energy want.
   NEVER NEITHER, an ordering: no other path orders the air plant ahead of the sea plant -- the ladder's plant rung
   lets a plant_air_blind still set go (air_let_go) before it asks anything (assign), and orders the choice's plant,
   the air plant among them, only where the sea plant cannot be had (no site at all, no builder offering one), as
   before the rule; one plant at most either way --, so when no builder here places it
   -- none can take it, the budget is spent, or no site takes it -- the first builder the ladder asks for a plant
   is asked the sea plant's question, as before the rule: in every decision in which the air plant holds the want,
   it is either ordered here or the sea plant is the ladder's. THE SHIPYARD IS NOT HELD UP: the search spends its
   own site tests (AIR_OUT_TESTS), never the decision's, so the sea plant's search after it has all of them.
   WHY THE ORDER: on the naval turtle only the commander offers CORAP and it stood on wind generators each time the
   plant was due; the shipyard's CORCS could build neither, and the seat got no second plant to the cap (MEASURED
   2026-11-17, exploit-naval-turtle at 73593317 and 4487c188 with diagnostic builds: the commander's job BUILD CORWIN
   from 8 407, the plant due from 8 587). WHY THE OWN SEARCH: there the commander's base ring at its first size held
   24 sites and none took CORAP (MEASURED 2026-11-17 at 82cab0f3's tree, a diagnostic build); the owner's answer is a
   search outside the base ring, the shipyard not held up for it. */
static int air_place(IMPAI_DEC* d, const IMPAI_UNITREF* b, unsigned t)
{
    if (impai_far(d, b) ||
        !on_menu(d->menu, d->q->ops->build_options(d->q, b->type, d->menu, WQ_TYPES_MAX), t) ||
        !impai_build_air(d, b, (int)t, !d->plant_t))
        return 0;
    plant_ordered(d, (int)t);
    plant_close(d);
    d->assigned++;
    return 1;
}

static void air_take(IMPAI_DEC* d, int keep)
{
    const IMPAI_BRAIN_IN* in = d->in;
    unsigned t;
    int i;
    if (!(d->want_factory || d->want_tech) || d->want_sea) return;
    if (!d->plant_done) plant_choice(d);
    t = d->plant_t ? d->plant_t : d->plant_tw;
    if (!t || !d->plant_air_blind) return;
    for (i = 0; i < d->nidle + d->nhelpers + d->njobbed && d->assigned + keep < in->plan->assign_max &&
                d->roots + keep < d->root_cap;
         i++) {
        if (i < d->nidle) {
            const IMPAI_JOB* j = &in->job[d->idle[i].slot];
            if (j->kind == IMPAI_JOB_BUILD || j->kind == IMPAI_JOB_RECLAIM || j->kind == IMPAI_JOB_RECLAIM_GO ||
                !impai_econ_room(d) || !air_place(d, &d->idle[i], t))
                continue;
            d->busied++;
            return;
        }
        if (i < d->nidle + d->nhelpers) {
            const IMPAI_UNITREF* h = &d->helpers[i - d->nidle];
            if (in->job[h->slot].kind == IMPAI_JOB_ASSIST && air_place(d, h, t)) return;
            continue;
        }
        if (energy_leaver(d, i - d->nidle - d->nhelpers) && air_place(d, &d->jobbed[i - d->nidle - d->nhelpers], t))
            return;
    }
}

/* THE PLANT'S CALL (P4, the owner's rule of 2026-11-24: "it should always be the commander constructing additional
   plants as soon as the economy prediction shows that he can support" them), after the idle builders: while THE
   PLANTS' FORECAST's level-1 plant is still wanted (want_factory with plant_lv1, not a tech-up's pass, not the sea
   or air plant's) and the commander, outside the military's window, is on a job it can leave without loss
   (impai_job_leavable: a reclaim, or a build whose frame has not started) and its menu holds THE CHOICE's plant, the
   commander is asked the plant rung directly; its job is replaced only when a site takes the plant, so a commander
   with no site keeps its job. A job given in this decision is left as it is. WHY: the commander and the
   constructors were all on other jobs in the short spans the forecast wanted the plant, and nothing made one leave
   its job for it -- THE COMMANDER'S PLANT waits for a commander that is free --: on Comet Catcher the rusher's
   store sat near full for about 3 600 ticks before its second plant (MEASURED 2026-11-24, runs/engine-4a3, ac-1:
   the plant wanted at 10 597-11 377, no builder reached the plant rung). BOUND: one commander, one menu read, one
   plant rung a decision, within the assignment's budget (assign_max, root_cap). */
static void plant_call(IMPAI_DEC* d, int keep)
{
    const IMPAI_BRAIN_IN* in = d->in;
    IMPAI_ASK a;
    unsigned t;
    int i;
    if (!d->want_factory || !d->plant_lv1 || d->want_tech || !d->commander.slot || d->com_held ||
        d->assigned + keep >= in->plan->assign_max || d->roots + keep >= d->root_cap)
        return;
    for (i = 0; i < d->njobbed && d->jobbed[i].slot != d->commander.slot; i++) {}
    if (i == d->njobbed || d->jobbed_idle[i] || in->job[d->jobbed[i].slot].since == d->now ||
        !impai_job_leavable(d, &in->job[d->jobbed[i].slot]))
        return;
    if (!d->plant_done) plant_choice(d);
    t = d->plant_t ? d->plant_t : d->plant_tw;
    if (!t || d->plant_up || d->plant_sea || d->plant_air_blind) return;
    memset(&a, 0, sizeof a);
    a.b = &d->jobbed[i];
    a.n = d->q->ops->build_options(d->q, a.b->type, d->menu, WQ_TYPES_MAX);
    if (!on_menu(d->menu, a.n, t) || !rung_plant(d, &a)) return;
    d->assigned++;
    d->out->plant_calls++;
}

/* THE STALL'S CALL, after the plant's: in an energy stall with no energy building ordered or begun
   (pending, which counts every build order at a builder's head), the commander, outside the military's window, on
   a build it can leave without loss (impai_job_leavable: no frame begun) that is no plant, is asked the stall's
   energy directly; its job is replaced only when a site takes the energy, so a commander with no site keeps its
   job. WHY: the stall's energy is the ladder's first row, but the ladder asks idle builders only. The commander
   has three times a constructor's worker time and is held within comm_r of the anchor, where the energy is
   placed, and it was on its way to an extractor while the stall waited for its next idle decision or brought a
   constructor home (THE BUILDER AFIELD). MEASURED 2026-11-29 in the coarse simulator, head to head against the
   brain without the two rules (128 games a style): the share of GameTime 9 000-18 000 with the energy store under
   5 % fell from 0.20 / 0.16 / 0.32 / 0.28 on the four maps to 0.17 / 0.11 / 0.20 / 0.22 for the base style and from
   0.21 / 0.08 / 0.18 / 0.26 to 0.07 / 0.02 / 0.10 / 0.16 for the rush.
   NOT WHILE THE SEAT IS STARVED: the starved seat's extractor is the ladder's first row, above the stall's energy,
   and THE STARVED SEAT TAKES ITS BUILDERS would take the commander back. At IMPAI_STALL_CALL 2 the site is one
   nearer to the commander than its build's (IMPAI_DEC.ring_within), so with IMPAI_STARVE_NEARER each of the two
   rules only ever shortens the commander's walk and no pair of calls sends it back and forth; at 1 the site is
   the ring's nearest to where it stands, however far. A job given in this decision is left as it is.
   BOUND: one commander, one menu read, one ring walk a decision, within assign_max and root_cap; the order
   counts in pending (build_at), so a stall calls once for each energy building. */
static void stall_call(IMPAI_DEC* d, int keep)
{
    const IMPAI_BRAIN_IN* in = d->in;
    const IMPAI_JOB* j;
    IMPAI_ASK a;
    int i;
    if (!IMPAI_STALL_CALL || !d->e_stall || starved(d) || !in->st->opened || d->pending[IMPAI_C_ENERGY] ||
        !d->commander.slot || d->com_held || d->assigned + keep >= in->plan->assign_max ||
        d->roots + keep >= d->root_cap)
        return;
    for (i = 0; i < d->njobbed && d->jobbed[i].slot != d->commander.slot; i++) {}
    if (i == d->njobbed || d->jobbed_idle[i]) return;
    j = &in->job[d->jobbed[i].slot];
    if (j->since == d->now || j->kind != IMPAI_JOB_BUILD || j->build >= in->nti ||
        in->ti[j->build].cat == IMPAI_C_FACTORY || !impai_job_leavable(d, j))
        return;
    memset(&a, 0, sizeof a);
    a.b = &d->jobbed[i];
    a.n = d->q->ops->build_options(d->q, a.b->type, d->menu, WQ_TYPES_MAX);
    if (IMPAI_STALL_CALL > 1) {
        const IMPAI_TINFO* t = &in->ti[j->build];
        d->ring_within = impai_dist_px(a.b->pos, (2 * j->cx + t->fx) * 8, (2 * j->cz + t->fz) * 8);
        if (!d->ring_within) return;
    }
    if (a.n > 0 && stall_energy(d, &a)) d->assigned++;
    d->ring_within = 0;
}

void impai_econ_assign(IMPAI_DEC* d)
{
    const IMPAI_BRAIN_IN* in = d->in;
    const int keep = impai_release_keep(d);
    int i;
    air_take(d, keep);
    for (i = 0; i < d->nidle && d->assigned + keep < in->plan->assign_max && d->roots + keep < d->root_cap &&
                impai_econ_room(d);
         i++) {
        const IMPAI_JOB* j = &in->job[d->idle[i].slot];
        if (j->kind == IMPAI_JOB_BUILD || j->kind == IMPAI_JOB_RECLAIM || j->kind == IMPAI_JOB_RECLAIM_GO)
            continue;
        if (assign(d, &d->idle[i], 0)) {
            d->assigned++;
            d->busied++;
        }
    }
    plant_call(d, keep);
    stall_call(d, keep);
    /* THE STALL TAKES THE RECLAIMERS: in an energy stall (impai_brain.c, THE STALLS) a builder at a reclaim, or on
       its way to one, is given the stall's energy -- the ladder's first rung alone, replacing the job only when
       a site takes it, so a builder with no energy to place keeps its reclaim. A job given in this decision (its
       `since` now: THE RECLAIM'S CHECK may have ordered the reclaim on arrival) is left as it is. WHY: the job
       checks list only an idle builder idle, so a reclaimer never answered the stall -- on Escalation the
       commander reclaimed into a full metal store while the energy stood at 0 (MEASURED 2026-11-15, the economy
       diagnosis at d665a00a). A builder on a BUILD is left at it: its frame stands where it was ordered, and THE
       STALLS keep the plants that frame would be from being ordered in a stall. THE YIELD IS THE LADDER'S
       ALONE: the stall's energy is asked here directly, whether or not THE STALL YIELDS TO THE FIRST PLANT holds.
       A reclaimer is asked no row under the stall's, so one passed on would be asked neither the plant nor the
       energy and would keep its job through the stall, to job_timeout at the longest; the yield's invariant
       rests on the row under the plant asking the same builder in the same assignment. What it gives up: a seat
       whose builder is at a reclaim when the opening's stall begins takes one energy building before its first
       plant, and is passed on to the plant at its next idle decision. */
    for (i = 0; d->e_stall && i < d->njobbed && d->assigned + keep < in->plan->assign_max && d->roots + keep < d->root_cap;
         i++) {
        const IMPAI_UNITREF* b = &d->jobbed[i];
        const IMPAI_JOB* j = &in->job[b->slot];
        IMPAI_ASK a;
        int ordered;
        if (d->jobbed_idle[i] || (j->kind != IMPAI_JOB_RECLAIM && j->kind != IMPAI_JOB_RECLAIM_GO) || j->since == d->now)
            continue;
        /* read before the build replaces the job: stall_taken counts the ordered reclaims, not the walks to one */
        ordered = j->kind == IMPAI_JOB_RECLAIM;
        memset(&a, 0, sizeof a);
        a.b = b;
        a.n = d->q->ops->build_options(d->q, b->type, d->menu, WQ_TYPES_MAX);
        if (a.n > 0 && stall_energy(d, &a)) {
            d->assigned++;
            if (ordered) d->out->stall_taken++;
        }
    }
    /* THE STARVED SEAT TAKES ITS BUILDERS: while the seat is starved (rung_starved_mex), a builder on its way to a
       BUILD of anything but an extractor -- no building of the job's type stands at its site yet
       (impai_job_leavable) -- is asked the starved seat's extractor, and its job is replaced only when a patch
       takes the order, so a builder with no patch keeps its job. WHY: the ladder asks idle builders only, and a
       builder sent to a solar collector or a tower one decision before the store ran out began a frame the store
       could not pay. A frame begun is not left at IMPAI_STARVE_LEAVE 1: its metal is spent (THE PLANT'S CALL).
       At IMPAI_STARVE_NEARER 1 the patch is the nearest one nearer the builder than the site it walks to
       (impai_build_spot_near), so the replacement shortens its walk: a builder walking straight to the nearer of
       two points stays nearer to it, so this rule never sends it back to a patch it was taken from, and a
       builder two thirds of the way to its solar collector finishes that walk.
       A job given in this decision is left as it is. TERMINATION: a builder on an extractor is never asked, each
       order claims its patch, and the rule ends with the stall. BOUND: the census's jobbed builders, one patch
       search each, within assign_max and the roots. */
    for (i = 0; IMPAI_STARVE_LEAVE > 0 && starved(d) && !impai_metal_map(d) && i < d->njobbed &&
                d->assigned + keep < in->plan->assign_max && d->roots + keep < d->root_cap;
         i++) {
        const IMPAI_UNITREF* b = &d->jobbed[i];
        const IMPAI_JOB* j = &in->job[b->slot];
        IMPAI_MEX mx;
        int n;
        if (d->jobbed_idle[i] || j->kind != IMPAI_JOB_BUILD || j->since == d->now || j->build >= in->nti ||
            in->ti[j->build].cat == IMPAI_C_MEX || (b->slot == d->commander.slot && d->com_held))
            continue;
        if (!impai_job_leavable(d, j) && (IMPAI_STARVE_LEAVE < 2 || in->ti[j->build].cat == IMPAI_C_FACTORY)) continue;
        n = d->q->ops->build_options(d->q, b->type, d->menu, WQ_TYPES_MAX);
        if (n <= 0 || !choose_mex(d, d->menu, n, &mx)) continue;
        if (IMPAI_STARVE_NEARER) {
            const IMPAI_TINFO* t = &in->ti[j->build];
            const uint32_t left = impai_dist_px(b->pos, (2 * j->cx + t->fx) * 8, (2 * j->cz + t->fz) * 8);
            if (impai_build_spot_near(d, b, &mx, left < INT32_MAX ? (int)left : INT32_MAX)) d->assigned++;
        } else if (impai_build_spot(d, b, &mx))
            d->assigned++;
    }
    /* THE BASE'S PATCH TAKES A BUILDER: as the starved seat's extractor does, outside a stall, for a patch within
       IMPAI_NEAR_MEX_R of the anchor alone -- a builder on its way to another build whose frame has not begun
       (impai_job_leavable). TERMINATION: a builder on an extractor is never asked and each order claims its patch. */
    for (i = 0; IMPAI_NEAR_MEX_TAKE > 0 && IMPAI_NEAR_MEX_R > 0 && in->st->opened && !impai_metal_map(d) &&
                i < d->njobbed && d->assigned + keep < in->plan->assign_max && d->roots + keep < d->root_cap;
         i++) {
        const IMPAI_UNITREF* b = &d->jobbed[i];
        const IMPAI_JOB* j = &in->job[b->slot];
        IMPAI_MEX mx;
        int n;
        if (d->jobbed_idle[i] || j->kind != IMPAI_JOB_BUILD || j->since == d->now || j->build >= in->nti ||
            in->ti[j->build].cat == IMPAI_C_MEX || (b->slot == d->commander.slot && d->com_held) ||
            !impai_job_leavable(d, j))
            continue;
        n = d->q->ops->build_options(d->q, b->type, d->menu, WQ_TYPES_MAX);
        if (n <= 0 || !choose_mex(d, d->menu, n, &mx)) continue;
        d->spot_near = IMPAI_NEAR_MEX_R;
        if (impai_build_spot(d, b, &mx)) d->assigned++;
        d->spot_near = 0;
    }
    /* the busy builders the decision leaves; the helpers' new tasks below change no count */
    d->out->busy = (uint16_t)(d->nbusy + d->busied);
    if (d->hold)
        for (i = 0; i < d->nhelpers && d->assigned < in->plan->assign_max && d->roots < d->root_cap; i++)
            if (releasable(d, &d->helpers[i]) && release(d, &d->helpers[i])) {
                d->assigned++;
                d->out->released++;
            }
    for (i = 0; i < d->nhelpers && d->assigned < in->plan->assign_max && d->roots < d->root_cap; i++) {
        const IMPAI_UNITREF* h = &d->helpers[i];
        if (in->job[h->slot].kind != IMPAI_JOB_ASSIST || (d->hold && !helper_eco(d, h))) continue;
        if ((d->e_stall || d->want_factory || d->want_tech || d->want_sea || d->want_def || d->want_aa || d->m_short) &&
            assign(d, h, 1))
            d->assigned++;
    }
}

/* ---- 5. the factories ---- */

/* THE FINISH'S BUY: 1 while the finish at sea has a plant to make its army -- the seat holds a water plant, a
   frame included (sea_plants), or can still place one: a builder offers one (IMPAI_DEC.sea_able), the refusals
   are not spent, and the search has not found the place empty (impai_sea_none_now). Read at each order, so a
   search that finds none in this decision's ladder lets the factories that follow buy as usual. */
static int finish_buys(const IMPAI_DEC* d)
{
    return d->sea_plants || (d->sea_able && d->in->st->sea_refused < IMPAI_SEA_REFUSALS && !impai_sea_none_now(d));
}

/* THE TARGETS BOUGHT FOR: the target classes (impai.h, THE TARGET CLASSES) the seat knows -- an enemy of the class
   counted by a military decision within IMPAI_TG_HOLD (impai_tg_known, THE TARGETS KNOWN in impai_mil.c) -- or
   expects: the ground of each start that can hold an enemy's base (impai_start_foe, THE FOE'S STARTS; the seat's
   own, the nearest its anchor, left out), where an enemy's commander began -- DRY where it lies at or above the
   sea, FLOAT and UNDER below it, where the commander walks the sea floor and its first structures stand on the
   water. With nothing known and no such start, every class: no evidence narrows nothing. With something known and
   no such start -- fewer than two starts, or none that can hold an enemy's base --, DRY beside it: nothing says
   where the enemy's base stands, so the land is never narrowed away by an aircraft or a ship alone; with only an
   aircraft known every land plant whose army has no anti-air would buy nothing. Where a start is expected DRY
   would add nothing, since every type that hits DRY hits FLOAT too (impai_type_hits). Once a decision. BOUND:
   PLANT_STARTS starts, one ground read each */
static unsigned targets_bought_for(IMPAI_DEC* d)
{
    const IMPAI_BRAIN_IN* in = d->in;
    WQ_START st[PLANT_STARTS];
    unsigned m;
    int ns, own, k, foes = 0;
    if (d->tg_done) return d->tg_mask;
    d->tg_done = 1;
    m = in->mil ? impai_tg_known(in->mil, d->now) : 0u;
    if ((ns = d->q->ops->starts(d->q, st, PLANT_STARTS)) >= 2) {
        own = own_start(d, st, ns);
        for (k = 0; k < ns; k++) {
            int32_t pos[3];
            if (k == own || !impai_start_foe(in->view, st[k].seated)) continue;
            foes = 1;
            pos[0] = (int32_t)((uint32_t)st[k].x << 16);
            pos[1] = 0;
            pos[2] = (int32_t)((uint32_t)st[k].z << 16);
            m |= d->q->ops->ground(d->q, pos) < (int)d->m.sea ? (1u << IMPAI_TG_FLOAT) | (1u << IMPAI_TG_UNDER)
                                                               : 1u << IMPAI_TG_DRY;
        }
    }
    if (m && !foes) m |= 1u << IMPAI_TG_DRY;
    d->tg_mask = m ? m : IMPAI_TG_ALL;
    return d->tg_mask;
}

/* factory type `type`'s army types into mt (at most IMPAI_MENU_MAX): its menu's types with an army class and a
   value that can hit a target class the seat buys for (THE TARGETS BOUGHT FOR, impai_type_hits) -- so a class
   none of whose types can is not bought, and a class is bought in the types that can: a submarine, whose
   waterweapons hit nothing above the sea, waits for a target on or under the water; reads into d->menu. WHY: on
   Gods of War the seat's shipyard made two submarines of 1 199 metal each while every enemy it knew stood on land
   (MEASURED 2026-11-17, exploit-naval-turtle at d8799688, the seated variant). THE FINISH AT SEA (impai_brain.c,
   economy): while the military's dry hunt holds and the finish has a plant (finish_buys), only types with a water
   weapon (IMPAI_TA_WATER1, IMPAI_TA_WATER2), the weapons that hit a unit under the sea (can_attack, impai_mil.c)
   -- so a land plant offers none and stands idle,
   and the army's rows (THE ARMY'S ROWS) are left to the units that can finish. With no plant to make them the
   factories buy as usual: a dry hunt with no water it can reach would otherwise build no army at all.
   RESIDUAL: a water-weapon type with no sonar of its own sees nothing under the sea, and the finish then waits for
   a sonar elsewhere. THE AIR SCOUT passes both filters: it is bought to see, not to hit (THE SCOUT FIRST). */
static uint32_t army_menu(IMPAI_DEC* d, unsigned type, IMPAI_MENU_TYPE* mt)
{
    const IMPAI_BRAIN_IN* in = d->in;
    const int n = d->q->ops->build_options(d->q, (int)type, d->menu, WQ_TYPES_MAX);
    const int dry = d->pos.dry && finish_buys(d);
    const unsigned want = targets_bought_for(d);
    uint32_t k, m = 0;
    for (k = 0; n > 0 && k < (uint32_t)n && m < IMPAI_MENU_MAX; k++) {
        const unsigned t = d->menu[k];
        if (t >= in->nti || in->ti[t].klass >= IMPAI_KS || !(in->ti[t].value > 0.0f)) continue;
        if (in->ti[t].klass != IMPAI_K_ASCOUT && (!(impai_type_hits(&in->ti[t]) & want) ||
                                                  (dry && !(in->ti[t].attack & (IMPAI_TA_WATER1 | IMPAI_TA_WATER2)))))
            continue;
        mt[m].type = (uint16_t)t;
        mt[m].klass = in->ti[t].klass;
        mt[m].also1 = (uint8_t)(impai_also_aa(&in->ti[t]) < IMPAI_KS ? impai_also_aa(&in->ti[t]) + 1u : 0u);
        mt[m].value = in->ti[t].value;
        m++;
    }
    return m;
}

/* a QUEUE of `count` units of `type` at factory f, 1..WQ_QUEUE_MAX (the WORLDQ refuses any other), counted
   against the decision's commands: its order's answer */
static int queue_units(IMPAI_DEC* d, const IMPAI_UNITREF* f, int type, int count)
{
    WQ_CMD c;
    memset(&c, 0, sizeof c);
    c.verb = WQ_CMD_QUEUE;
    c.unit = f->slot;
    c.target = (uint16_t)WQ_NONE;
    c.type = (uint16_t)type;
    c.count = (int16_t)count;
    return impai_give(d, &c);
}

/* THE ARMY ORDERS: which army classes each idle factory may take.
       fbest(f, k) = the highest value (impai_tinfo.c, THE VALUES, at the seat's tech level max(ftop, 1),
                     value_tech: the factories it orders stand at it) of f's menu types of
                     gated class k with a value above 0 that reach (THE REACH); IMPAI_Q_NONE for none
       kbest(k)    = the highest fbest(f, k) over the distinct types of the seat's finished factories, idle or busy
       eligible(f) = f's army classes outside IMPAI_GATED, and each gated class k with
                     fbest(f, k) > IMPAI_Q_NONE and fbest(f, k) >= min(0, kbest(k))
       poor(f)     = f offers a gated class and none is eligible
       A(f)        = the highest fbest(f, k), IMPAI_Q_NONE for none
   - A class's unit that holds its value against the field (q >= 0) may be built on any factory that has one;
     below 0 only on the factories whose unit is the seat's best of the class. So a plant whose army is poor here
     builds none of it, and a class only one plant offers stays that plant's, which keeps every class the seat
     can build in the table's composition. RESIDUAL: such a class is built there however low its value, because
     the table wants it.
   - A poor plant takes the governor's constructor when the governor allows one, else no army order outside a
     surplus (A SURPLUS below). It is counted (IMPAI_BRAIN_OUT.poor) when it is left without an order.
   - The governor walks the idle factories that offer a gated class in ascending A, then those that offer none --
     a shipyard, an air plant -- ties in slot order, so a constructor goes to the land plant whose army is worth
     least here; and a plant the values do not score makes a constructor only when no scored plant is idle this
     decision, so a land plant that took an army order instead does not pass the constructor to the yard behind
     it. WHY: such a plant's A is IMPAI_Q_NONE, below every scored plant's, and sorted by it alone the shipyard and
     the air plant took the governor's constructors (CORCS, CORCA) before any land plant; sorted after them alone,
     the yard still took 6 of 7 in the brain test's twenty decisions, each land army order meeting the army's
     share for the yard's constructor after it. A naval seat whose land plants are all busy still makes sea
     constructors, which is meant: its sea plant has work for them.
   - A CLASS NO UNIT OF THE SEAT REACHES: when no type of gated class k on the seat's factories reaches, class k
     is read without the reach, as on a linked map, so the land plants still build that class by value for the
     base's defence (owner's decision, 2026-11-14: with no land route, land factories still build land army by
     value). Per class and not per seat: one amphibious unit that reaches on the seat's advanced plant made every
     other plant poor, and Trout Farm's two vehicle plants sat without an order for 726 factory-decisions
     (MEASURED 2026-11-14, plantchoice r3, bar-eota-troutfarm-cc-1). The plant choice keeps the reach either way.
     On THE ISLAND the land classes are held to THE ISLAND'S LAND BUDGET (island_classes); every linked map
     keeps the fallback whole (owner's decision, 2026-11-17).
   - A SURPLUS: a poor plant beside a store in surplus buys its cheapest army type of any class of its menu, as an
     ungated factory's surplus buy: the store is full, so the metal buys nothing else (THE GOVERNOR, A SURPLUS).
   - With no values, or a factory type past IMPAI_GATE_TYPES, the factory is ungated: every class of its menu is
     eligible, it is not poor, and it walks with the plants that offer no gated class.
   - RESIDUAL, THE TYPE AFTER CONTACT: with a picture, a gated class's type is impai_class_type's -- the pair rate
     against the seen enemy per value -- which reads neither the values nor the reach, so an eligible factory may
     then build a type of the class that does not reach the enemy, where THE TYPE BEFORE CONTACT would not.
   WHY, MEASURED 2026-11-14 over the bar's recordings: army orders went to any idle plant, and 31 % of CORE's army
   units were hovers from the hover plant whatever their value. BOUND: one menu read for each distinct factory type
   of the census's lists, at most IMPAI_GATE_TYPES, and one for each idle factory of a type past them. */
/* type `type`'s army classes and its best value in each gated class by `mask` and without the reach, into
   *classes, best[] and all[]. BOUND: a menu type's class indexes best[] and all[] only once tested below
   IMPAI_GATE_K -- an army class runs to IMPAI_KS (14), and the rows sit inside IMPAI_DEC, where an overrun
   would write the memo's next fields unseen by any sanitizer */
static void gate_read(IMPAI_DEC* d, unsigned type, unsigned T, uint32_t mask, uint32_t* classes,
                      float best[IMPAI_GATE_K], float all[IMPAI_GATE_K])
{
    IMPAI_MENU_TYPE mt[IMPAI_MENU_MAX];
    IMPAI_MENU m;
    uint32_t i;
    unsigned k;
    for (k = 0; k < IMPAI_GATE_K; k++) best[k] = all[k] = IMPAI_Q_NONE;
    m.t = mt;
    m.n = army_menu(d, type, mt);
    *classes = impai_menu_classes(&m);
    for (i = 0; i < m.n; i++) {
        const unsigned t = mt[i].type;
        float q;
        if ((k = mt[i].klass) >= IMPAI_GATE_K) continue;
        q = gated_reaching(d, 0xFFFFFFFFu, t) ? d->in->tv[t].q[T - 1] : IMPAI_Q_NONE;
        if (q > all[k]) all[k] = q;
        if (gated_reaching(d, mask, t) && q > best[k]) best[k] = q;
    }
}

static int gate_find(const IMPAI_DEC* d, unsigned type)
{
    int g;
    for (g = 0; g < d->ngate; g++)
        if (d->gate_type[g] == type) return g;
    return -1;
}

/* the distinct factory types of fidle and fbusy into the memo, read by `mask` and without it; the gated classes
   no type reaches by `mask` into d->gate_noreach */
static void gate_types(IMPAI_DEC* d, unsigned T, uint32_t mask)
{
    int i, k;
    uint32_t reached = 0;
    d->ngate = 0;
    for (i = 0; i < d->nfidle + d->nfbusy; i++) {
        const unsigned type = i < d->nfidle ? d->fidle[i].type : d->fbusy[i - d->nfidle].type;
        if (gate_find(d, type) >= 0 || d->ngate >= IMPAI_GATE_TYPES) continue;
        d->gate_type[d->ngate] = (uint16_t)type;
        gate_read(d, type, T, mask, &d->gate_classes[d->ngate], d->gate_best[d->ngate], d->gate_all[d->ngate]);
        for (k = 0; k < IMPAI_GATE_K; k++)
            if (d->gate_best[d->ngate][k] > IMPAI_Q_NONE) reached |= 1u << k;
        d->ngate++;
    }
    d->gate_noreach = IMPAI_GATED & ~reached;
}

/* factory type g's best value in gated class k as the gate reads it: by the reach, or without it for a class no
   type of the seat reaches */
static float gate_fb(const IMPAI_DEC* d, int g, int k)
{
    if ((unsigned)g >= IMPAI_GATE_TYPES || (unsigned)k >= IMPAI_GATE_K) return IMPAI_Q_NONE;
    return (d->gate_noreach >> k & 1u) ? d->gate_all[g][k] : d->gate_best[g][k];
}

/* each idle factory's eligible classes, poverty, A (above) and whether it is unscored -- it offers no gated
   class, or the gate does not read it; with no values, every factory ungated and unscored */
static void plant_gate(IMPAI_DEC* d, uint32_t* elig, uint8_t* poor, float* A, uint8_t* unscored)
{
    IMPAI_MENU_TYPE mt[IMPAI_MENU_MAX];
    const unsigned T = value_tech(d);
    float kbest[IMPAI_GATE_K] = { IMPAI_Q_NONE, IMPAI_Q_NONE, IMPAI_Q_NONE };
    int i, g, k;
    d->gate_mask = reach_mask_of(d);
    d->gate_noreach = 0;
    if (d->in->tv) gate_types(d, T, d->gate_mask);
    for (g = 0; d->in->tv && g < d->ngate; g++)
        for (k = 0; k < IMPAI_GATE_K; k++)
            if (gate_fb(d, g, k) > kbest[k]) kbest[k] = gate_fb(d, g, k);
    for (i = 0; i < d->nfidle; i++) {
        const int at = d->in->tv ? gate_find(d, d->fidle[i].type) : -1;
        uint32_t e;
        poor[i] = 0;
        A[i] = IMPAI_Q_NONE;
        unscored[i] = (uint8_t)(at < 0 || !(d->gate_classes[at] & IMPAI_GATED));
        if (at < 0) {
            IMPAI_MENU m;
            m.t = mt;
            m.n = army_menu(d, d->fidle[i].type, mt);
            elig[i] = impai_menu_classes(&m);
            continue;
        }
        e = d->gate_classes[at] & ~IMPAI_GATED;
        for (k = 0; k < IMPAI_GATE_K; k++) {
            const float fb = gate_fb(d, at, k), floor_k = kbest[k] < 0.0f ? kbest[k] : 0.0f;
            if (fb > IMPAI_Q_NONE && fb >= floor_k) e |= 1u << k;
            if (fb > A[i]) A[i] = fb;
        }
        elig[i] = e;
        poor[i] = (uint8_t)((d->gate_classes[at] & IMPAI_GATED) && !(e & IMPAI_GATED));
    }
}

/* THE TYPE BEFORE CONTACT for gated class k on menu m: with the picture empty, the type of most value per metal
   (THE VALUES) among m's class-k types that reach as the gate reads class k, ties to the lower type; -1 none. A plant
   chosen for its best unit then builds that unit, not the cheapest of its class, which is what the type choice
   gives an empty picture (impai_table.c, impai_class_type) */
static int class_best(const IMPAI_DEC* d, const IMPAI_MENU* m, unsigned k, unsigned T)
{
    const uint32_t mask = (d->gate_noreach >> k & 1u) ? 0xFFFFFFFFu : d->gate_mask;
    float best = IMPAI_Q_NONE;
    int t = -1;
    uint32_t i;
    for (i = 0; i < m->n; i++) {
        const unsigned u = m->t[i].type;
        if (m->t[i].klass != k || !gated_reaching(d, mask, u)) continue;
        if (t < 0 || d->in->tv[u].q[T - 1] > best || (d->in->tv[u].q[T - 1] == best && (int)u < t)) {
            best = d->in->tv[u].q[T - 1];
            t = (int)u;
        }
    }
    return t;
}

/* THE ARMY for idle factory f, one unit, while the decision's commands last. The class is A3's (impai_table.h):
   of the classes `eligible` holds (THE ARMY ORDERS), the one furthest below its share of the army's value -- built,
   building and queued, kspent -- (impai_buy_next), the shares those of the seat's table over its military's
   picture for the classes some idle factory not poor may take (`share`, impai_table_shares). The type: for a gated
   class with the picture empty and the values given, THE TYPE BEFORE CONTACT; else the type choice's of the class
   (impai_class_type, the predictor's pair rate against the picture's enemy composition). `cheapest`: instead the
   cheapest army type of the factory's menu in an eligible class with a value above 0, ties to the lower type --
   the surplus's buy (THE GOVERNOR). 1 when ordered. One unit a factory a decision: the decision comes every
   look_eco ticks of the persona and its order is given react ticks later, so a factory is idle at most look_eco +
   react ticks between two units, and the composition answers the picture as it moves. BOUND: a menu past IMPAI_MENU_MAX army types is cut there.
   THE ARMY'S ROWS, a bound: no army order takes the governor's count past IMPAI_ARMY_MAX, the rows the military's
   census lists (impai_mil.c, census), so every army unit the seat's factories make is a unit a squad can hold.
   gov_a counts the finished army units and every count node's units, a superset of the finished army the military
   lists, so the bound holds for as long as no unit joins the seat but from its own factories. Past the rows a unit
   is in no squad and takes no order: MEASURED 2026-11-15 on bar-nota-troutfarm-aa-2 at cf3f68c9, the census filled
   its 512 rows and left 1 183 army units out over the game's decisions (IMPAI_MIL_OUT.left_army). A factory the
   bound refuses is idle, and counted as one (IMPAI_BRAIN_OUT.fidle) in a surplus.
   THE FINISH'S ROWS: on a level that can hold THE DRY HUNT (impai_finish_level), an order of a type with no water
   weapon may take the count to IMPAI_ARMY_MAX - IMPAI_FINISH_ROWS at most, and one with a water weapon (the types
   THE FINISH AT SEA buys, army_menu) to IMPAI_ARMY_MAX (army_rows). INVARIANT, a bound: the seat's army units with
   no water weapon never pass IMPAI_ARMY_MAX - IMPAI_FINISH_ROWS -- gov_a counts them all, and each order of them
   holds the whole count below that --, so at least IMPAI_FINISH_ROWS rows hold units with a water weapon or are
   free, whatever the land army has grown to: the finish always has rows for the units that can hit what is left
   under the water. WHY: the dry menus offer water weapons alone, so a land army at 512 rows when the dry hunt began
   left the finish's sea plant nothing to make for the rest of the game. A level that cannot be dry keeps all IMPAI_ARMY_MAX rows for any type. Each order these
   rows refuse below IMPAI_ARMY_MAX is counted (IMPAI_BRAIN_OUT.finish_rows, `finish_rows=` on the eco line): the
   cap holds on every level that can be dry, whether or not the seat ever builds a sea plant, and a pick at the
   cap is refused outright rather than turned to a type with a water weapon -- a GAP the count measures. */
#define IMPAI_FINISH_ROWS 64    /* the finish's first ten waves, 1 + 2 + ... + 10 = 55 median units (impai_mil.c,
                                   THE FINISH'S WAVE), with room [hand-written: the bar's to move]             */
_Static_assert(IMPAI_FINISH_ROWS < IMPAI_ARMY_MAX, "the finish's rows leave the land army rows");
static int64_t army_rows(const IMPAI_DEC* d, int t)
{
    const int water = t > 0 && (unsigned)t < d->in->nti &&
                      (d->in->ti[t].attack & (IMPAI_TA_WATER1 | IMPAI_TA_WATER2)) != 0;
    return impai_finish_level(d->in->reach) && !water ? IMPAI_ARMY_MAX - IMPAI_FINISH_ROWS : IMPAI_ARMY_MAX;
}

/* THE FIVE, bounded (THE GOVERNOR, A SURPLUS): the units of one surplus order of type t on a budgeted seat. The
   store above THE HOLD's line (stall_pm of the storage), less the metal already committed past the unit each
   factory makes (IMPAI_DEC.surplus_m: the busy factories' queues at the census, THE QUEUED METAL in impai_brain.c,
   and this decision's earlier orders past their first unit), is shared by the orders the decision may still give
   -- the fewer of queue_max - queued and the idle factories not yet ordered, nfidle - queued at most -- and bought
   at t's metal cost: at least 1, at most WQ_QUEUE_MAX, at most what THE ARMY'S ROWS leave. INVARIANT, a bound: a
   decision queues a unit past an order's first only while every factory's queued units past the one it makes
   cost at most the store above the hold's line as the decision read it, decision after decision: the next one
   sees the queues this one left. It bounds the queues, not the store: the units in production, the builders' work
   and the one unit an order always buys spend it too, and THE HOLD answers a store that falls through the line. WHY: the hold refuses only new orders, so five-unit queues the store cannot pay commit the
   spending the hold exists to stop -- four orders of five 150-metal units against a store of 800 --, and counted
   within one decision alone, the next would commit the same store again to the factories newly idle. A type with
   no metal cost takes WQ_QUEUE_MAX; a type the world gives no economy keys for, a cost below 0 or not finite, or
   a store not finite, takes 1. t's metal cost into *cost_m, 0 with none. */
static int surplus_count(const IMPAI_DEC* d, int t, float* cost_m)
{
    const IMPAI_PLAN* plan = d->in->plan;
    const int by_q = plan->queue_max - d->queued, by_f = d->nfidle - d->queued;
    const int left = by_q < by_f ? by_q : by_f;
    const int64_t rows = army_rows(d, t) - d->gov_a;
    WQ_DEF_ECON e;
    double n;
    int c;
    *cost_m = 0.0f;
    if (!d->q->ops->def_econ(d->q, t, &e) || !(e.cost_m >= 0.0f && e.cost_m <= FLT_MAX)) c = 1;
    else if (!(e.cost_m > 0.0f)) c = WQ_QUEUE_MAX;
    else {
        *cost_m = e.cost_m;
        n = (double)d->e.metal - (double)plan->stall_pm / 1000.0 * (double)d->e.metal_max - (double)d->surplus_m;
        n /= (double)e.cost_m * (left > 1 ? left : 1);
        c = !(n >= 1.0) ? 1 : n >= WQ_QUEUE_MAX ? WQ_QUEUE_MAX : (int)n;
    }
    return rows < c ? (rows > 1 ? (int)rows : 1) : c;
}

/* THE ISLAND'S AGREEMENT: 1 when the economy's own reach agrees with THE ISLAND -- no army type of a gated class on
   the menu of one of the seat's factories, as the army buy offers it (army_menu), reaches THE TARGETS (THE REACH,
   gated_reaching), which on the island are the estimate and the foe's starts together. Read from the menus, not
   the values, so a level with no values reads it the same. Once a decision. BOUND: the factories, at most
   IMPAI_GATE_TYPES distinct types read, one menu read each */
static int island_agrees(IMPAI_DEC* d)
{
    IMPAI_MENU_TYPE mt[IMPAI_MENU_MAX];
    uint16_t seen[IMPAI_GATE_TYPES];
    const uint32_t mask = reach_mask_of(d);
    int i, j, ns = 0, reached = 0;
    uint32_t k, n;
    if (d->isle_agree) return d->isle_agree == 1;
    for (i = 0; i < d->nfidle + d->nfbusy && !reached && ns < IMPAI_GATE_TYPES; i++) {
        const unsigned type = i < d->nfidle ? d->fidle[i].type : d->fbusy[i - d->nfidle].type;
        for (j = 0; j < ns && seen[j] != type; j++) {}
        if (j < ns) continue;
        seen[ns++] = (uint16_t)type;
        n = army_menu(d, type, mt);
        for (k = 0; k < n && !reached; k++) reached = gated_reaching(d, mask, mt[k].type);
    }
    d->isle_agree = reached ? 2 : 1;
    return !reached;
}

/* THE ISLAND'S LAND BUDGET (owner's decision, 2026-11-17): on THE ISLAND (pos.island) the land army classes
   (IMPAI_K_LRAIDER..IMPAI_K_LSCOUT) may take an order only while their value -- built, building and queued,
   kspent -- is below ISLAND_LAND_SHARE of the whole army's, so the land factories build a base defence that
   grows with the army the seat can send, and nothing while it has none. Only while the economy's reach agrees
   (THE ISLAND'S AGREEMENT), as THE ISLAND'S PLANTS wait for the choice's reach (WHY THE AGREEMENT there). Read
   before each order, with this decision's earlier orders in kspent. INVARIANT, a bound: on the island the land
   army's value passes the share by at most the one order the last test let through -- its type's value times its
   count, at most WQ_QUEUE_MAX units. A value not finite fails the test and refuses the land classes. WHY: on an
   island the land army reaches nothing, and the metal it takes is the sea's and the air's: on Gods of War the
   seat's vehicle plant, its two constructors and its one Leveler cost 1 242 metal by the cap, 1.4 of the
   destroyers (887 each) it had three of (MEASURED 2026-11-17, exploit-naval-turtle at cc27da06). A quarter: the
   base faces only what crosses the water, hovercraft and amphibious units, which the sea army and the air meet
   first [hand-written: the bar's to move]. */
#define ISLAND_LAND_SHARE 0.25f
#define IMPAI_K_LANDMASK  ((1u << IMPAI_K_LRAIDER) | (1u << IMPAI_K_LASSAULT) | (1u << IMPAI_K_LARTY) | \
                           (1u << IMPAI_K_LAA) | (1u << IMPAI_K_LSCOUT))
static uint32_t island_classes(IMPAI_DEC* d)
{
    float land = 0.0f, all = 0.0f;
    unsigned k;
    if (!d->pos.island || !island_agrees(d)) return 0xFFFFFFFFu;
    for (k = 0; k < IMPAI_KS; k++) {
        if (k == IMPAI_K_ASCOUT) continue;      /* THE AIR SCOUT IS SCOUT ONLY (impai_mil.c): in no army sum */
        all += d->kspent[k];
        if (IMPAI_K_LANDMASK >> k & 1u) land += d->kspent[k];
    }
    return land < ISLAND_LAND_SHARE * all ? 0xFFFFFFFFu : ~IMPAI_K_LANDMASK;
}

/* THE SCOUT FIRST (the owner's decision, 2026-11-17; research/notes/impai/decisions.md, *Scouts are cheap, fast,
   bought first and expendable*): a layer's scout class -- IMPAI_K_LSCOUT, IMPAI_K_SSCOUT, IMPAI_K_ASCOUT, a mobile
   armed type of the classifier's role SCOUT -- is the class of the order whenever the seat holds none of it, built,
   building or queued (kspent, this decision's earlier orders included), the factory's menu offers a type of it and
   the table gives it a share; -1 otherwise. So a layer's plant makes its scout first and a scout that died is
   replaced by the next order: scouts are expendable (impai_mil.c, SCOUTING sends them as deep as their legs go).
   THE SCOUT WITH THE PACK (queue_army): THE RUSH's type comes before the scout to the rush's end, and THE PRODS'
   STOCK only while the seat holds fewer army units than one raid pack (the plan's prod_min); from then on the
   scout is the order whenever the seat holds none, so THE BASE'S EDGE (impai_mil.c) has its scout. WHY: against
   a base that kills raiders the stock is never full, and the seat's first scout came at GameTime 13 853
   (MEASURED 2026-12-02, engine, the rush against a static base of 49 missile towers). WHY NOT IN THE RUSH: with
   the scout due from the first pack on, the rush lost to the rush without it, 12 wins to 24 with a value share
   of -0.062 at GameTime 30 000 (MEASURED 2026-12-02, coarse simulator, 128 games).
   THE SCOUT IS ONE: no other buy takes a scout class (IMPAI_K_SCOUTMASK) -- not the table's share, which is only
   the switch, nor the surplus's cheapest -- and its order is one unit, never a surplus's five. INVARIANT, a bound:
   the seat orders a layer's scout only while it holds none, so at most one is built, building or queued at a time.
   WHY: a share is a share of what the layer can build, so the table's 0.05 grew to a sixth of a navy of destroyers
   and skeeters alone, and the cheapest type of a plant is often its scout: on Gods of War the seat built five CORPT
   and two destroyers by the cap (MEASURED 2026-11-17, exploit-naval-turtle at bf92df19 and 949ed052: classes
   sraider:2, sscout:5).
   ONE AIR SCOUT A SEAT (the owner's decision, 2026-11-17; decisions.md, *One air scout a seat*): the air's scout class
   is wanted, whatever the table's share, while the military finds an enemy area out of sight of every land and sea
   army unit of the seat (impai_blind, THE BLIND SPOT in impai_mil.c) -- an unarmed aircraft of role SCOUT takes the
   class (impai_table.c, THE AIR SCOUT) --, and only then. The air plant it needs comes by the plant rules alone, never
   first (THE ISLAND'S PLANT ORDER). */
#define IMPAI_K_SCOUTMASK ((1u << IMPAI_K_LSCOUT) | (1u << IMPAI_K_SSCOUT) | (1u << IMPAI_K_ASCOUT))
static int scout_due(const IMPAI_DEC* d, const float* share, const int32_t* type, uint32_t eligible)
{
    static const uint8_t SK[] = { IMPAI_K_LSCOUT, IMPAI_K_SSCOUT, IMPAI_K_ASCOUT };
    const int blind = d->pos.blind;
    unsigned i;
    for (i = 0; i < sizeof SK; i++) {
        const unsigned k = SK[i];
        const int wanted = k == IMPAI_K_ASCOUT ? blind : share[k] > 0.0f;
        if ((eligible >> k & 1u) && wanted && !(d->kspent[k] > 0.0f) && type[k] > 0) return (int)k;
    }
    return -1;
}

/* THE RUSH (the RUSH style, impai.h THE PLAN): until the plan's rush_t an idle factory makes the RUSH'S TYPE ahead of
   the table's buy, in the classes it may take -- so the first plant's products are the raids' (impai_mil.c, THE
   RUSH'S RAIDS) --, and the governor queues its first constructor only after rush_first army units (gov_cons).
   THE RUSH'S TYPE: THE RAIDER'S PICK (impai_tinfo.c) of the factory's menu types of the raider, scout and assault
   classes it may take that hit the dry ground -- faster than THE LINE'S SPEED, then the strongest on the ground for
   its cost -- whatever class the classifier gave it: a Flash, an Instigator on retail, a Peewee on Escalation's
   kbot lab, whose health outlasts the first towers; on a large map -- the nearest foe start past rush_scout_px of
   the anchor -- the seat's first rush_scouts army units are the armed scout class (IMPAI_K_LSCOUT: a Jeffy, a
   Weasel), the fastest on the menu, ties to the lower value, then the lower type, which crosses it first and
   finds the extractors before the raiders arrive; with no type of the scout class the raider's pick. With no
   start known the map counts as small. 0 for none, and 0 for every style but RUSH or past rush_t, so the buy is
   the table's as before.
   THE PRODS' STOCK: past the rush -- or from the start in a style with no rush_t -- a row with prod_stock makes the
   raider's pick while the seat's units of its class, finished, building and queued (kspent), are worth less than
   prod_stock of it, so THE PRODS (impai_mil.c) always have raiders to send; no scout class then.
   WHY THE RAIDER FIRST: MEASURED 2026-11-23 in the coarse simulator's early judge (Comet Catcher, Painted Desert,
   Wretched Ridges, Full Moon; 8 seeds, both orders), the Flash rush beat base ImpAI by +0.172 of value share at
   15 000 and the rush of two or three Jeffies first by +0.137 and +0.139, Comet Catcher included; so RUSH's row
   holds rush_scouts 0, and the Jeffies-first opening stays a row's choice.
   BOUND: one menu walk, one start list of PLANT_STARTS */
static int64_t foe_start_d2(IMPAI_DEC* d)
{
    WQ_START st[PLANT_STARTS];
    const int64_t ax = (int64_t)d->in->st->ax * 16 + 8, az = (int64_t)d->in->st->az * 16 + 8;
    int64_t best = -1;
    int ns, own, k;
    if ((ns = d->q->ops->starts(d->q, st, PLANT_STARTS)) < 2) return -1;
    own = own_start(d, st, ns);
    for (k = 0; k < ns; k++) {
        int64_t d2;
        if (k == own || !impai_start_foe(d->in->view, st[k].seated)) continue;
        d2 = (st[k].x - ax) * (st[k].x - ax) + (st[k].z - az) * (st[k].z - az);
        if (best < 0 || d2 < best) best = d2;
    }
    return best;
}

static int rush_type(IMPAI_DEC* d, const IMPAI_MENU* m, uint32_t eligible)
{
    const IMPAI_PLAN* plan = d->in->plan;
    const int rush = plan->rush_t && d->now < plan->rush_t;
    const int64_t d2 = rush && d->gov_a < plan->rush_scouts ? foe_start_d2(d) : -1;
    const int scout = d2 > (int64_t)plan->rush_scout_px * plan->rush_scout_px;
    const uint32_t raiders = ((1u << IMPAI_K_LRAIDER) | (1u << IMPAI_K_LSCOUT) | (1u << IMPAI_K_LASSAULT)) & eligible;
    uint16_t cand[IMPAI_MENU_MAX];
    int t = -1, n = 0;
    uint32_t i;
    if (!rush && !plan->prod_stock) return 0;
    if (scout && (eligible >> IMPAI_K_LSCOUT & 1u))
        for (i = 0; i < m->n; i++) {
            const unsigned u = m->t[i].type;
            WQ_DEF a, b;
            if (m->t[i].klass != IMPAI_K_LSCOUT || u >= d->in->nti || !impai_type_hits(&d->in->ti[u]) ||
                !d->q->ops->def(d->q, (int)u, &a))
                continue;
            if (t < 0 || !d->q->ops->def(d->q, t, &b) || a.speed > b.speed ||
                (a.speed == b.speed && (m->t[i].value < d->in->ti[t].value ||
                                        (m->t[i].value == d->in->ti[t].value && (int)u < t))))
                t = (int)u;
        }
    if (t < 0) {
        for (i = 0; i < m->n && n < IMPAI_MENU_MAX; i++)
            if ((raiders >> m->t[i].klass & 1u) && m->t[i].type < d->in->nti &&
                (impai_type_hits(&d->in->ti[m->t[i].type]) & (1u << IMPAI_TG_DRY)))
                cand[n++] = m->t[i].type;
        if (!d->line_read) {
            d->line_speed = impai_line_speed(d->q, d->in->ti, d->in->nti);
            d->line_read = 1;
        }
        t = impai_raider_pick(d->q, d->in->ti, d->in->nti, cand, n, d->line_speed);
    }
    if (!rush && t > 0 && !(d->kspent[d->in->ti[t].klass] < (float)plan->prod_stock * d->in->ti[t].value)) return 0;
    return t > 0 ? t : 0;
}

/* THE CLASS MUST PAY: the table's shares are of classes, and a menu may offer a class through one type that fights
   badly for its metal -- the classifier calls a plant's slowest gun its assault type whatever it is worth. Of the
   gated classes' types this order would take, each with a value per metal (THE VALUES, at the seat's tech) more
   than IMPAI_CLASS_Q_GAP below the best of them takes no order: its cost is zeroed, which the buy reads as a class
   with nothing to buy (impai_buy_next), so the order goes to the class furthest below its share among those that
   pay. A menu with one gated class, and a seat with no values, buy as the table says. BOUND: the gated classes,
   each type below nti before it indexes the values.
   WHY: retail CORE's vehicle plant offers the Leveler alone as its assault class, at a value of -0.66 against the
   Instigator's +0.28, and the table's 0.45 for the class is 0.6 of that plant's army past the raiders' stock;
   retail ARM's offers no assault type and builds Flashes with the same share. MEASURED 2026-11-29: in twelve
   20-minute engine games CORE built 37 Levelers, each 292 metal and 2.4 Instigators of plant time, which killed
   0.36 of their metal from GameTime 18 000; in the coarse simulator (256 games, both seats BASE: the rule on CORE
   against none on ARM, and the reverse) the seat on CORE built 47.2 army units by 27 000 against 39.0, with 14.7
   alive against 9.6, a metal income of 17.1 against 14.1 and 11.1 extractors against 9.0.
   IMPAI_CLASS_Q_GAP 0.5 [hand-written]: the Leveler stands 0.94 below the Instigator. RESIDUAL: the best is of the
   types this order would take, so a class whose own pick is poor (the type choice's counter to the picture) hides
   a poorer class behind it.
   THE LONG REACH PAYS: a type whose ground reach passes the best type's by IMPAI_OUTRANGE_PX or more keeps its
   order whatever its value: the military backs it away from what charges it (impai_mil.c, THE KITE, by the same
   margin), and THE VALUES read one head-on fight, which a game is not. MEASURED 2026-12-02, twenty-minute engine
   games, retail ARM against ARM, one seat buying the assault class at the table's share (Samsons, reach 600
   against the Flash's 180, 40-55 % of its army) and one gating it on the values: in 18 games the first had the
   larger army at the end in 13, and in 12 of the 13 where the second built Flashes alone. The Leveler's reach is
   260 and stays gated. RESIDUAL: measured on the missile trucks alone; a slow long gun (a Hammer, 320 at 1.1 px a
   tick) passes by the same rule unmeasured. */
#ifndef IMPAI_CLASS_Q_GAP
#define IMPAI_CLASS_Q_GAP 0.5f
#endif
static void class_pays(const IMPAI_DEC* d, const int32_t* type, float* cost, unsigned T)
{
    const IMPAI_TVALUE* tv = d->in->tv;
    const IMPAI_VIEW* v = d->in->view;
    float top = IMPAI_Q_NONE;
    int32_t top_reach = 0;
    unsigned k;
    if (!tv) return;
    for (k = 0; k < IMPAI_GATE_K; k++)
        if (type[k] > 0 && (unsigned)type[k] < d->in->nti && cost[k] > 0.0f && tv[type[k]].q[T - 1] > top) {
            top = tv[type[k]].q[T - 1];
            top_reach = v && v->threat && type[k] < v->ntypes ? (int32_t)v->threat[type[k]].hit_range : 0;
        }
    for (k = 0; k < IMPAI_GATE_K; k++) {
        if (type[k] <= 0 || (unsigned)type[k] >= d->in->nti || !(tv[type[k]].q[T - 1] < top - IMPAI_CLASS_Q_GAP))
            continue;
        if (top_reach > 0 && v && v->threat && type[k] < v->ntypes &&
            (int32_t)v->threat[type[k]].hit_range >= top_reach + IMPAI_OUTRANGE_PX)
            continue;                           /* THE LONG REACH PAYS */
        cost[k] = 0.0f;
    }
}

static int queue_army(IMPAI_DEC* d, const IMPAI_UNITREF* f, const float* share, uint32_t eligible, int cheapest)
{
    const IMPAI_BRAIN_IN* in = d->in;
    const IMPAI_MIL* mil = in->mil;
    const unsigned T = value_tech(d);
    IMPAI_MENU_TYPE mt[IMPAI_MENU_MAX];
    float cost[IMPAI_KS];
    int32_t type[IMPAI_KS];
    IMPAI_MENU m;
    float cost_m = 0.0f;
    int k, t = -1, count, scout = 0;
    if (d->queued >= in->plan->queue_max || d->roots >= d->roots_max) return 0;
    eligible &= island_classes(d);
    m.t = mt;
    m.n = army_menu(d, f->type, mt);
    if (cheapest) {
        uint32_t i;
        for (i = 0; i < m.n; i++)
            if ((eligible >> mt[i].klass & 1u) && !(IMPAI_K_SCOUTMASK >> mt[i].klass & 1u) &&
                (t < 0 || mt[i].value < in->ti[t].value || (mt[i].value == in->ti[t].value && mt[i].type < t)))
                t = mt[i].type;
        if (t < 0) return 0;
        k = in->ti[t].klass;
    } else {
        const int rush = rush_type(d, &m, eligible);
        for (k = 0; k < IMPAI_KS; k++) {
            type[k] = -1;
            cost[k] = 0.0f;
            if (!(eligible >> k & 1u)) continue;
            if (in->tv && mil->pic.ne == 0 && (IMPAI_GATED >> k & 1u)) type[k] = class_best(d, &m, (unsigned)k, T);
            if (type[k] < 0) type[k] = impai_class_type(&mil->table, &mil->pic, &m, (unsigned)k, in->pred);
            if (type[k] > 0 && (unsigned)type[k] < in->nti) cost[k] = in->ti[type[k]].value;
        }
        class_pays(d, type, cost, T);
        /* THE SCOUT WITH THE PACK: past the rush, the prods' stock holds the order from the scout only until the
           seat holds one raid pack (prod_min army units) */
        k = scout_due(d, share, type, eligible);
        if (rush > 0 && !(k >= 0 && d->gov_a >= in->plan->prod_min &&
                          !(in->plan->rush_t && d->now < in->plan->rush_t))) {
            t = rush;
            k = in->ti[t].klass;
        } else if (k >= 0) {
            scout = 1;
        } else {
            /* THE AIR SCOUT IS SCOUT ONLY (impai_mil.c): its value is in no army sum, the shares' total included */
            float spent[IMPAI_KS];
            /* an anti-air class holds the ground types that answer aircraft as well (impai_also_aa): they are in
               their own class's sum too, so the total counts them twice and the anti-air share is met a little
               past its figure, never short of it */
            memcpy(spent, d->kspent, sizeof spent);
            for (k = 0; k < IMPAI_KS; k++) spent[k] += d->kalso[k];
            spent[IMPAI_K_ASCOUT] = 0.0f;
            if ((k = impai_buy_next(share, spent, cost, eligible & ~IMPAI_K_SCOUTMASK, FLT_MAX)) < 0) return 0;
        }
        if (t <= 0) {
            if (type[k] <= 0) return 0;
            t = type[k];
        }
    }
    count = d->surplus && in->acts >= 0 && !scout ? surplus_count(d, t, &cost_m) : 1;
    if ((int64_t)d->gov_a + count > army_rows(d, t)) {
        if ((int64_t)d->gov_a + count <= IMPAI_ARMY_MAX && d->out->finish_rows < 0xFFFF) d->out->finish_rows++;
        return 0;
    }
    if (queue_units(d, f, t, count) != WQ_OK) return 0;
    d->kspent[k] += in->ti[t].value * (float)count;
    d->surplus_m += cost_m * (float)(count - 1);
    d->gov_a += count;
    d->queued++;
    d->out->orders++;
    d->out->army = (uint16_t)(d->out->army + count);
    return 1;
}

/* THE GOVERNOR: 1 when an idle factory may queue a constructor now. THE RUSH's rush_first army units come before
   every constructor, so the opening's and the share's counts both start past them. THE RUSH HOLDS ONLY A PLANT
   THE ARMY WALK GIVES AN ORDER (`no_rush` 1 asks for the plant it left without one): a plant whose army has no
   order here -- a vehicle plant's with no land route to the foe -- held to the rush would stand with no order
   until the store filled, and where it is the seat's only plant the rush's count would never be reached. Its
   first cons_open constructors need nothing, as before the rush; the share still counts the army past the rush. */
#define OPEN_PER_CONS 3          /* [hand-written] THE OPEN METAL's free safe patches a constructor            */
static int gov_cons(IMPAI_DEC* d, int t, int no_rush)
{
    const IMPAI_PLAN* plan = d->in->plan;
    const int64_t c = d->gov_c, a = (int64_t)d->gov_a - plan->rush_first;
    if (!cons_room(d) || d->pos.pressed) return 0;                           /* the caps; THE PRESSURE      */
    if (d->in->ti[t].ctech > d->cons_top) return 1;                          /* THE ADVANCED BUILDER        */
    if (a < 0 && !no_rush) return 0;                                          /* THE RUSH                    */
    if (c < plan->cons_open) return 1;                                        /* THE OPENING                 */
    if (a >= (int64_t)plan->army_per_cons * (c - plan->cons_open + 1)) return 1;    /* THE ARMY'S SHARE     */
    return impai_patch_safe_open(d) >= (int64_t)OPEN_PER_CONS * (c + 1);     /* THE OPEN METAL              */
}

/* the governor's constructor `t` queued at factory f, counted; 0 when the governor or the factory refuses it */
static int cons_order(IMPAI_DEC* d, const IMPAI_UNITREF* f, int t, unsigned* unlock, int no_rush)
{
    if (!(t && gov_cons(d, t, no_rush) && queue_units(d, f, t, 1) == WQ_OK)) return 0;
    d->gov_c++;
    if (d->in->ti[t].ctech > d->cons_top) d->cons_top = d->in->ti[t].ctech;
    d->queued++;
    d->out->orders++;
    if (*unlock && t == (int)*unlock) {
        d->out->unlock = (uint16_t)*unlock;
        d->out->unlock_plant = d->in->st->unlock_plant;
        *unlock = 0;
    }
    return 1;
}

/* THE GOVERNOR. Each idle factory, in THE ARMY ORDERS' walk (the plants offering a gated class in ascending A, then
   the rest, ties in slot order), while the decision's commands last, is given one order: a constructor -- its best
   (choose_cons), or while the plant choice waits for an unlock (THE UNLOCKS) that constructor at a factory that
   makes it and none at any other until one is queued -- when all three rules
   hold, otherwise one army unit in a class it may take (queue_army), and a poor plant nothing outside a surplus.
   A constructor order the factory refuses leaves it for the army in the same decision.
   - THE OPENING. The first cons_open constructors need nothing.
   - THE ARMY'S SHARE. Past them, a constructor needs army >= army_per_cons x (constructors - cons_open + 1).
   - THE OPEN METAL (the owner's decision, 2026-12-02, every style). Or, short of the share, the free patches on
     THE HELD GROUND in the rear or the seat's half (impai_build.c, THE REAR FIRST; impai_patch_safe_open) number
     at least OPEN_PER_CONS x (constructors + 1): while safe metal waits for builders, the plant makes them. WHY:
     with the share alone a seat kept one or two constructors past GameTime 18 000 on Painted Desert while 20 to 40
     patches on its side stood free. MEASURED 2026-12-02, 12 rush v base engine games (runs/engine-rear4 ->
     runs/engine-open2): RUSH's extractors alive at 27 000 20.9 against 12.0 and its metal income 27.0 against
     18.9, BASE's 17.5 against 19.3, rush ahead 8 : 4 in both; extractors started on the enemy's side 147 of 976
     (106 lost) against 90 of 891 (49), the builders running out of safe patches sooner. COST: the coarse
     simulator's BASE mirror lost the value share at 30 000 to the brain without it 18 : 46 (p 0.001), the RUSH
     mirror even (with THE REAR FIRST's first pick).
   - THE ADVANCED BUILDER. A constructor of a build tech (IMPAI_TINFO.ctech) above the commander's and every
     constructor's the seat has, finished, framed or queued (cons_top), needs none of the three: one, which the
     share's count then includes. The commander counts, so a level-1 constructor is never one: the opening and
     THE RUSH are the plan's.
     WHY: the count is the seat's, whatever the tech, and the level-1 plants, idle between products more often,
     took every constructor it allowed; the advanced plant made army, and its constructor -- the only builder of
     the advanced economy (Escalation's moho extractor, fusion reactor and moho maker) -- came once in 2 of 24
     seats by GameTime 45 000, at 30 353 and with 2 moho extractors (MEASURED 2026-12-02, runs/engine-store1, two
     games traced: CORAVP begun at 14 343, ARMAVP at 13 119 and never a constructor). The caps and the pressure
     still hold it.
   - THE PRESSURE. No constructor while the military's stamp lasts (impai_mil.c, THE PRESSURE).
   - A SURPLUS. With the store at SURPLUS_FRAC of its maximum or more, income outruns spending: a factory whose
     table buy finds nothing buys its cheapest army type of a class it may take, and a poor plant its cheapest army
     type of any class, so no factory idles beside a full store; one with no such type is counted
     (IMPAI_BRAIN_OUT.fidle, a poor one .poor). The share, the cap and the pressure still hold. A SEAT WITH AN
     ACTION BUDGET (in->acts >= 0) QUEUES UP TO WQ_QUEUE_MAX UNITS AN ARMY ORDER IN A SURPLUS, the engine's own
     shift-click (the build button queues 5 when its shift key is down, 0x41AC0E..0x41AC13, through 0x419B00 to
     0x43B0B0): one order, which the budget counts as one action, keeps a plant busy for five products -- as many
     as the store above the hold's line pays and THE ARMY'S ROWS leave (THE FIVE, bounded: surplus_count). Otherwise
     every order is one unit: a seat with no budget reaches each idle plant at its next decision. WHY, MEASURED
     2026-11-14 on Pincushion (bar-eota-pincushion-ac-1, the Easy persona, apm_eco 10): from GameTime 34 000 the
     store stood full while 1 to 3 of the seat's 5 plants asked metal at any sample, spending 2-29 of 28.7 a pass,
     and 40.6 % of the steady income was wasted -- the plants waited on the budget's actions, not on metal. Why
     not every seat: the Hard seat on Trout Farm (bar-hota-troutfarm-ac-1) given five an order grew its army past
     the military's 512 rows and reached the game's cap at 81 000 with 677 units against 28, where one an order
     won at 28 542 (MEASURED 2026-11-14). COST: a surplus order commits up to five units' metal over the next
     minutes, which the store held.
   - THE HOLD'S FLOOR (impai_brain.c, economy). In THE FACTORIES' HOLD (impai_brain.c, hold_read: the hold with
     the store below its own, lower line) an idle factory is given no order once the busy ones and
     this walk's orders reach hold_fac, and is counted (IMPAI_BRAIN_OUT.held). The walk's order is unchanged: the
     hold decides how many factories run, not which plant does what, and the floor's factory takes whatever the
     governor gives it, a constructor included; a poor plant left without an order uses up no floor. A unit in
     progress is never stopped: a factory busy at the hold's start is held from its next idle decision on, after
     at most WQ_QUEUE_MAX units of an order a budgeted seat gave in a surplus (a hold needs none: impai_brain.c,
     economy). The hold refuses no constructor: constructors are the economy's growth, and the
     measured stall is one of too little income; a rule that refused them in a hold would hold them for most of
     the game [INFERRED from the store's runs below 20 % of its storage: 239 passes at the median, p90 543,
     MEASURED 2026-11-14 over the same seat-games as below]. INVARIANT, a bound on counts: d->queued counts only
     this walk's orders, so nfbusy + queued is the factories busy once the walk ends, and in a hold the walk gives
     at most max(0, hold_fac - nfbusy) orders -- at most max(nfbusy, hold_fac) finished factories busy after it. nfbusy is the census's, held to IMPAI_IDLE_CAP: a census past the cap
     counts fewer, never more, and hold_fac <= IMPAI_IDLE_CAP (impai_brain_test.c, check_plan).
   NO RULE TIES THE CONSTRUCTORS TO THE INCOME: constructors build the extractors that pay for them, so a cap
   proportional to income holds a seat to the income it already makes. MEASURED 2026-11-14: such a cap (24
   workertime a metal a pass) was the only rule refusing a constructor in 50 % of the samples past GameTime 9 000,
   and one of two in 8.5 % (57 ImpAI seat-games of the bar), and the seats held 2-4 constructors against 6-11
   before the governor.
   INVARIANT, a bound on counts: at every decision that queues a constructor, (1) the constructors are below
   cons_max; (2) below cons_open, or the army share holds; (3) not pressed. Every count is the census's of the
   same decision plus this decision's own orders, in
   the walk's order (THE GOVERNOR'S COUNTS, impai_brain.h): no state, no timing. Without a military or a predictor
   the factories buy no army, as at A1, and are not gated.
   WHY, MEASURED: the first army unit came at a median GameTime of 13 500-15 000 against a first factory at 3 300-
   3 600, and at 12 000 the seats held 5-6 constructors and no army at every level (196 seat-games of the bar,
   2026-11-13); a constructor takes a factory 1 485-1 745 ticks against 436-521 for a raider; in a game against a
   human on Comet Catcher, 95 % of the factory-ticks went to constructors and 27 of them were lost. BOUND: the
   factories looked at are the census's, IMPAI_IDLE_CAP, each one menu read for its constructor and at most two
   for its army, beside THE ARMY ORDERS' reads; the order is an insertion sort of at most IMPAI_IDLE_CAP. */
void impai_econ_factories(IMPAI_DEC* d)
{
    const IMPAI_BRAIN_IN* in = d->in;
    const IMPAI_PLAN* plan = in->plan;
    const int army = in->mil && in->pred;
    uint32_t elig[IMPAI_IDLE_CAP];
    uint8_t poor[IMPAI_IDLE_CAP], order[IMPAI_IDLE_CAP], unscored[IMPAI_IDLE_CAP];
    float A[IMPAI_IDLE_CAP], share[IMPAI_KS];
    unsigned buildable = 0, unlock;
    int i, j, t, scored_idle = 0;
    memset(share, 0, sizeof share);
    memset(poor, 0, sizeof poor);
    memset(unscored, 1, sizeof unscored);
    for (i = 0; i < d->nfidle; i++) A[i] = IMPAI_Q_NONE;
    if (army) {
        plant_gate(d, elig, poor, A, unscored);
        for (i = 0; i < d->nfidle; i++)
            if (!poor[i]) buildable |= elig[i];
        if (buildable) impai_table_shares(&in->mil->table, &in->mil->pic, buildable, share);
    }
    for (i = 0; i < d->nfidle; i++) {
        for (j = i; j > 0 && (unscored[order[j - 1]] > unscored[i] ||
                              (unscored[order[j - 1]] == unscored[i] && A[order[j - 1]] > A[i]));
             j--)
            order[j] = order[j - 1];
        order[j] = (uint8_t)i;
        scored_idle |= !unscored[i];
    }
    if ((d->want_factory || d->want_tech) && !d->want_sea && !d->plant_done) plant_choice(d);
    unlock = unlock_kept(d);
    for (j = 0; j < d->nfidle && d->queued < plan->queue_max && d->roots < d->roots_max; j++) {
        const int at = order[j];
        const IMPAI_UNITREF* f = &d->fidle[at];
        int n;
        if (d->fhold && d->nfbusy + d->queued >= plan->hold_fac) {
            d->out->held++;
            continue;
        }
        n = d->q->ops->build_options(d->q, f->type, d->menu, WQ_TYPES_MAX);
        t = n <= 0 || (unscored[at] && scored_idle) ? 0
            : !unlock ? choose_cons(d, d->menu, n) : on_menu(d->menu, n, unlock) ? (int)unlock : 0;
        if (cons_order(d, f, t, &unlock, 0)) continue;
        if (poor[at]) {
            if (d->surplus) {
                IMPAI_MENU_TYPE mt[IMPAI_MENU_MAX];
                IMPAI_MENU m;
                m.t = mt;
                m.n = army_menu(d, f->type, mt);
                if (queue_army(d, f, share, impai_menu_classes(&m), 1)) continue;
            }
            if (cons_order(d, f, t, &unlock, 1)) continue;
            d->out->poor++;
            continue;
        }
        if (army && (queue_army(d, f, share, elig[at], 0) || (d->surplus && queue_army(d, f, share, elig[at], 1))))
            continue;
        if (cons_order(d, f, t, &unlock, 1)) continue;
        if (d->surplus && d->queued < plan->queue_max && d->roots < d->roots_max) d->out->fidle++;
    }
}
