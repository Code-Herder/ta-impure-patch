/* tagpu_wikisim.c -- the in-game wiki's simulation, its front end: tagpu_wikisim.h's entry points
   over the shared simulation core (tasim.h, the tasim_*.c files), and what only the wiki has -- the
   UI the inputs go through (the cursor, the sidebar's gadgets and page router, what a press lands
   on, the click window), the scripted input (the build and pick trips, the glide, the demo's clock
   and waits), the selection, the input of the placement gesture, the reclaim sweep, Quick Build
   and the snap to the game's own rules (tasim_place.c, tasim_sweep.c, tasim_snap.c), the scene
   and the casting's binding, the view, the state hash
   and the fork. Contract: tagpu_wikisim.h.

   A function the core shares across its files carries its prefix (tasim_site_ok). Where a value
   can be absent, a value that every comparison treats alike stands in for it: NaN for a metal
   value read off the map, -1 for no vent and for no building armed. */
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tagpu_sweepgeo.h"
#include "tagpu_wikisim.h"
#include "tasim.h"
#include "tasim_hash.h"
#include "tasim_place.h"
#include "tasim_snap.h"
#include "tasim_sweep.h"
#include "tasim_worldq.h"

#define RADIUS  3
#define ARENA   64
#define DRAG    4
/* THE CLICK WINDOW, the same at both Interface Types: a left release on the map is a click when
   its press is fewer than CLICK_TIME ticks old and the release point lies fewer than CLICK_BOX
   world units from the press point on each axis; any other release is a box
   (0x4993E9..0x499441, DISASSEMBLED). The engine stamps the press with 0x4B6340 (0x4994BC),
   GetTickCount times *0x51FBD0+0xE8 over 1000, a rate MEASURED at 30 a second, so its 25 units
   are 25 ticks here. It compares the world point's x and z words, main+0x2CAC and +0x2CB4, at
   the press (stored at +0x2C92, +0x2C9A) with the last ones before the release (+0x2C9E,
   +0x2CA6, rewritten on every other message while the box is open, 0x49946A..0x49949B), so a
   wobble that comes back is a click. DRAG only decides when the view draws the box. */
#define CLICK_TIME 25
#define CLICK_BOX  32
#define SPACING 24
/* the acting seat's input state (THE ORDERING of WIKISIM.act). act is a seat below
   nin wherever it is set (seat_in bounds it), so the index is in range. */
#define ST(s) ((s)->in[(s)->act])

/* The context a sim created with none plays in: the layout's side 0, which every
   checked layout has (tagpu_wikilayout_check: 1 to 8 sides), no casting, Interface Type 1, and
   neither scripts nor sound. */
static const WIKISIMCTX CTX_NONE = { 0, NULL, 1, NULL, NULL, NULL };
/* where the cursor is; NONE: a mouse button that has not gone down */
enum { OVER_NONE, OVER_SIDE, OVER_MAP };

static const WIKITRIPROW TRIP_ROWS[WIKI_TRIP_NROWS] = WIKI_TRIP_ROWS;
/* Every row ends on the button's down, or it would arm at another tick in another mod; and the
   inputs it makes -- its glide, a move, a down and an up per press, the glide on (row 0 has none),
   the button's down and up and the glide back -- fit WIKISIM.trip_in. Checked as this file
   compiles. */
#define TRIP_FITS_(k, g, h, gp, b, hv) \
    ((g) + (k) * ((h) + (gp)) + (b) + (hv) == WIKI_TRIP_DOWN \
     && (g) + 3 * (k) + ((k) ? (b) : 0) + 2 + (WIKI_TRIP - WIKI_TRIP_UP) <= WIKI_TRIP_EVENTS)
#define TRIP_FITS(k, row) TRIP_FITS_(k, row)
typedef char trip_row0_fits[TRIP_FITS(0, WIKI_TRIP_ROW0) ? 1 : -1];
typedef char trip_row1_fits[TRIP_FITS(1, WIKI_TRIP_ROW1) ? 1 : -1];
typedef char trip_row2_fits[TRIP_FITS(2, WIKI_TRIP_ROW2) ? 1 : -1];
typedef char trip_row3_fits[TRIP_FITS(3, WIKI_TRIP_ROW3) ? 1 : -1];
typedef char trip_rows_four[WIKI_TRIP_NROWS == 4 ? 1 : -1];
/* the pick trip's inputs -- its glide, the row's down and up and the glide back -- fit trip_in too */
typedef char pick_fits[WIKI_PICK_DOWN + 2 + (WIKI_PICK - WIKI_PICK_UP) <= WIKI_TRIP_EVENTS ? 1 : -1];
_Static_assert(SWEEP_LIST_CAP == PLACE_LIST_CAP, "a sweep's room is the core's list bound");
_Static_assert(WIKI_KIND_METAL == (int)SWEEP_KIND_METAL && WIKI_KIND_ENERGY == (int)SWEEP_KIND_ENERGY &&
               WIKI_KIND_ALL == (int)SWEEP_KIND_ALL, "the wiki's kinds are the sweep rule's");
_Static_assert(WIKI_FEATS_MAX <= SWEEP_MAX_TARGETS, "a ring holds every feature of a scene");

static double sq(double v) { return v * v; }

/* ---- tagpu_placegeo.c's shapes, called directly, and its take-off rule through tasim_place.c ---- */

/* the footprint's first cell for a centre at world v: 0x4197D0's rounding, floor((v - 8f + 8) / 16), half up */
static int origin(double v, int f) { return tasim_bound_cell(floor((v - 8 * f + 8) / CELL)); }

/* 0x43AFC0's predicate: within 16 world units of the node on both axes, inclusive */
static int within(XZ p, XZ q) { return fabs(p.x - q.x) <= 16 && fabs(p.z - q.z) <= 16; }

/* ---- definitions ---- */

/* FBI canreclamate, def+0x245 bit 0x400 (the FBI reader 0x42BF40 at 0x42C9EF..0x42CA1A): the
   resolver's first test for a reclaim (0x43F4FD) and what makes RECLAIM live (0x41B509..0x41B512) */
static int is_reclaimer(const WIKISIM* s, const WIKIUNIT* u)
{
    return u->sel && u->owner == s->act && tasim_def(&s->defs, u->type)->canreclamate;
}

/* ---- the grid ---- */

/* A cell's flat index as the JS arrays take it, -1 where the array has no element: JS reads
   undefined there, and an index aliasing into the next row reads that row, as it does here. */
static int flat(const WIKISIM* s, int cx, int cz)
{
    long k = (long)cz * s->sim.W + cx;
    return k >= 0 && k < (long)s->sim.W * s->sim.H ? (int)k : -1;
}

static int seen(const WIKISIM* s, int cx, int cz)
{
    int k = flat(s, cx, cz);
    return k < 0 || s->sim.fog[k] != 2;
}

/* Where the cursor is: the column left of x = 0, else the map, which is as tall as the column.
   The map is closed at its far edges because the stage clamps a pointer beyond them onto exactly
   W x 16 or H x 16, which the map rules have always read as the map. With the sidebar off
   everything is the map. */
static int over(const WIKISIM* s)
{
    return s->lay && ST(s).cursor_x < 0 ? OVER_SIDE : OVER_MAP;
}

/* v held to 0..m: a v at or below 0, -0 included, gives +0 */
static double clamp_map(double v, double m) { return v > 0 ? (v < m ? v : m) : 0.0; }

/* the cursor the map rules read: with the sidebar, clamped onto the map, so a drag released over
   the column selects up to its edge */
static XZ map_cursor(const WIKISIM* s)
{
    XZ c;
    c.x = s->lay ? clamp_map(ST(s).cursor_x, s->sim.W * CELL) : ST(s).cursor_x;
    c.z = s->lay ? clamp_map(ST(s).cursor_z, s->sim.H * CELL) : ST(s).cursor_z;
    return c;
}

/* ---- the acting seat's selection ---- */

static int is_builder(const WIKISIM* s, const WIKIUNIT* u)
{
    return u->sel && u->owner == s->act && tasim_mobile(&s->defs, u->type) && tasim_def(&s->defs, u->type)->worker_time > 0;
}

static int nbuilders(const WIKISIM* s)
{
    int i, n = 0;
    for (i = 0; i < s->sim.nunit; i++) n += is_builder(s, s->sim.unit[i]);
    return n;
}

/* the selected units of the player's that can reclaim */
static int nreclaimers(const WIKISIM* s)
{
    int i, n = 0;
    for (i = 0; i < s->sim.nunit; i++) n += is_reclaimer(s, s->sim.unit[i]);
    return n;
}

/* ---- Quick Build and the build cursor's snap: the game's rules (tasim_snap.c) over the core's WORLDQ,
   given the input tagpu_resource.c gives them ---- */

/* TASIM.rich, once metal and fog are filled: rich[(j + 1)(W + 1) + i + 1] counts the cells of
   columns 0..i and rows 0..j above SurfaceMetal, an unexplored cell's metal read as -1, as the core's
   metal op reads it (tasim_worldq.c coverage) */
static void rich_sums(WIKISIM* s)
{
    const int w = s->sim.W + 1;
    int i, j;
    memset(s->sim.rich, 0, (size_t)w * sizeof *s->sim.rich);
    for (j = 0; j < s->sim.H; j++) {
        int row = 0;
        s->sim.rich[(j + 1) * w] = 0;
        for (i = 0; i < s->sim.W; i++) {
            row += (seen(s, i, j) ? s->sim.metal[j * s->sim.W + i] : -1) > s->sim.SM;
            s->sim.rich[(j + 1) * w + i + 1] = s->sim.rich[j * w + i + 1] + row;
        }
    }
}

static WIKIUNIT* unit_at(const WIKISIM* s, double x, double z);

/* a unit's slot in the core's WORLDQ: its place in the list plus 1 (tasim_worldq.h) */
static int slot_of(const WIKISIM* s, const WIKIUNIT* u)
{
    int i;
    for (i = 0; i < s->sim.nunit; i++)
        if (s->sim.unit[i] == u) return i + 1;
    return -1;
}

/* QUICK BUILD'S INPUT, as tagpu_resource.c reads the game's: the cursor's point in 16.16, the profile's
   radius (RADIUS, retail's), the unit under the cursor of any owner and with none whether the feature there
   is reclaimable, the acting seat's selected units in slot order -- the first SNAP_UNITS_MAX, a seat's most
   in the game -- and Shift */
static void quick_in(WIKISIM* s, int shift, SNAP_QUICK_IN* in)
{
    const XZ m = map_cursor(s);
    const WIKIUNIT* u = unit_at(s, m.x, m.z);
    int i;
    memset(in, 0, sizeof *in);
    in->raw[0] = tasim_fix16(m.x);
    in->raw[2] = tasim_fix16(m.z);
    in->radius = RADIUS;
    in->target = u ? slot_of(s, u) : -1;
    if (!u) {
        const WIKIFEAT* f = tasim_feat_at(&s->sim, m.x, m.z);
        in->feature_reclaimable = f && f->reclaimable;
    }
    for (i = 0; i < s->sim.nunit && i < 0xFFFE && in->nbuilders < SNAP_UNITS_MAX; i++)
        if (s->sim.unit[i]->sel && s->sim.unit[i]->owner == s->act) s->snap_builders[in->nbuilders++] = (uint16_t)(i + 1);
    in->builders = s->snap_builders;
    in->shift = shift;
}

/* Quick Build's one answer, the ghost's, the cursor's and a click's (tasim_snap_quick). It offers in the
   contextual mode only, main+0x2CC3 == 1 (tagpu_resource.c's gate): not in the build-menu mode, not with
   reclaim armed, and not while Alt is held. */
static int quick_choice(WIKISIM* s, int shift, SNAP_QUICK_IN* in, SNAP_CHOICE* out)
{
    WQ_CORE ctx;
    WORLDQ q;
    if (ST(s).mode >= 0 || ST(s).rmode || ST(s).held[WIKI_KEY_ALT] || !tasim_worldq_open(&ctx, &q, &s->sim, &s->defs, s->act))
        return 0;
    quick_in(s, shift, in);
    return tasim_snap_quick(&q, in, out, s->snap);
}

/* the build cursor's snap of entry type `t` at the cursor (tasim_snap_snapped, no legality): 1 with the
   footprint's first cell */
static int snapped_at(WIKISIM* s, int t, XZ m, int* cx, int* cz)
{
    WQ_CORE ctx;
    WORLDQ q;
    SNAP_CHOICE c;
    int32_t raw[3];
    raw[0] = tasim_fix16(m.x);
    raw[1] = 0;
    raw[2] = tasim_fix16(m.z);
    if (!tasim_worldq_open(&ctx, &q, &s->sim, &s->defs, s->act) || !tasim_snap_snapped(&q, NULL, t + 1, raw, RADIUS, 0, &c, s->snap))
        return 0;
    *cx = c.x;
    *cz = c.z;
    return 1;
}

/* ---- what the cursor is over ---- */

static WIKIUNIT* unit_at(const WIKISIM* s, double x, double z)
{
    WIKIUNIT* hit = NULL;
    int i;
    for (i = 0; i < s->sim.nunit; i++) {
        WIKIUNIT* u = s->sim.unit[i];
        if (fabs(x - u->x) <= tasim_fpx(&s->defs, u->type) * CELL / 2.0 && fabs(z - u->z) <= tasim_fpz(&s->defs, u->type) * CELL / 2.0
            && (!hit || tasim_mobile(&s->defs, u->type) || !tasim_mobile(&s->defs, hit->type)))
            hit = u;
    }
    return hit;
}

/* ---- the sidebar's rules; none of them runs with the sidebar off (`lay` NULL) ---- */

static void toggle_reclaim(WIKISIM* s);

/* RECLAIM: an order button whose name holds RECLAIM, the orders handler's strstr (0x419F56) */
static int is_reclaim(const WIKIGADGET* g) { return g->role == WIKI_ROLE_ORDER && strstr(g->name, "RECLAIM") != NULL; }

static const WIKISCREEN* screen_of(const WIKISIM* s, int i) { return &s->lay->screen[i]; }

/* the layout's pages of a type, NULL for none or with the sidebar off */
static const WIKIPAGES* type_pages(const WIKISIM* s, int t)
{
    return s->lay && s->ltype[t] >= 0 ? &s->lay->type[s->ltype[t]] : NULL;
}
static int npages(const WIKISIM* s, int t) { const WIKIPAGES* p = type_pages(s, t); return p ? p->npage : 0; }

/* THE UNIT HOOK (tasim_state.h), what the wiki keeps of the core's units; `ctx` is the WIKISIM, which init
   points it at. ENTER: with the sidebar a unit carries its page state, which is the engine's unit record's
   (WIKIUNIT.bp) and so set as it is made: 0x485CD5 creates a unit whose type has numbered pages with bit 22 set
   and page 1, any other unit with neither. LEAVE: the sidebar's shown unit goes with its unit, which route()
   would make so on this tick's end anyway. BUILT: a building of the player's finished counts for the demo's
   BUILT waits. It writes the WIKISIM's own fields and the unit's bp and page alone, as the hook's contract
   wants. */
static void unit_hook(void* ctx, WIKIUNIT* u, int ev)
{
    WIKISIM* s = (WIKISIM*)ctx;
    if (ev == TASIM_UNIT_ENTER && s->lay) {
        const int n = npages(s, u->type);
        u->bp = n >= 1;
        u->page = n >= 1 ? 1 : 0;
    } else if (ev == TASIM_UNIT_LEAVE && s->shown == u)
        s->shown = NULL;
    else if (ev == TASIM_UNIT_BUILT && u->owner == 0)
        s->nbuilt++;
}

/* the column's row of world z (s->dz, the header's DZ) */
static double row_of(const WIKISIM* s, double z) { return z - s->dz; }

/* a point of the stage in the column's own pixels is (x + 128, row_of(z)); the minimap's 128 x 128
   there holds no gadget */
static int on_minimap(const WIKISIM* s, double x, double z)
{
    return x + WIKI_SIDE_W >= 0 && x + WIKI_SIDE_W < WIKI_SIDE_MINIMAP && row_of(s, z) >= 0 && row_of(s, z) < WIKI_SIDE_MINIMAP;
}

/* The engine's hit tests (the pump's 0x4AA1F6..0x4AA216, the button handler's 0x4A6B79..0x4A6B95
   on the press and 0x4A6E84..0x4A6EAC on the release) take the whole pixels x .. x + w - 1 and
   y .. y + h - 1, DISASSEMBLED. The cursor here is a double, and the pixel it stands in is its
   floor, so that is half-open on the doubles. */
static int in_rect(const WIKIGADGET* g, double px, double pz)
{
    return px >= g->x && px < g->x + g->w && pz >= g->y && pz < g->y + g->h;
}

static int inside(const WIKISIM* s, const WIKISCREEN* sc, const WIKIGADGET* g, double x, double z)
{
    return x < 0 && !on_minimap(s, x, z) && in_rect(g, x + WIKI_SIDE_W, row_of(s, z) - sc->y);
}

/* a build button's unit as a type of the entry, -1 when it names none the entry defines */
static int unit_def(const WIKISIM* s, const WIKIGADGET* g)
{
    return g->unit[0] ? tagpu_wikidata_def(s->defs.entry, g->unit) : -1;
}

/* OWNER QUESTION Q-O1, the recommended answer: a build button is live only when the entry defines
   its unit and the shown builder's list holds it, and greyed otherwise, so a button "comes alive"
   when an entry adds its unit (decision 7's principle) */
static int build_live(const WIKISIM* s, const WIKIGADGET* g, const WIKIUNIT* shown)
{
    const int t = unit_def(s, g);
    return !g->grey && t >= 0 && shown && tasim_can_build(&s->defs, shown, t);
}

/* A gadget's state as the stage draws it: -1 not drawn, 0 normal, 1 pressed or the current tab, 2
   greyed (frame 2 at rest, GUI_ButtonDraw 0x4A5F40). The tabs follow bit 22 as 0x41A120 sets them;
   every order button but STOP is greyed (decision 7: an entry that needs an order adds it to the
   simulation). STOP is live while some selected unit of the player's has canstop: the router
   0x41B2E0 ORs def+0x245 bit 3 over the controlled player's selected units (0x41B4AC) and 0x41A120
   greys STOP when the OR is clear (0x41A2F3), DISASSEMBLED. That 0x41A120 un-greys it for the next
   selection, because a route to the screen shown reloads it, is [INFERRED].
   RECLAIM is live while some selected unit of the player's has canreclamate: the router ORs
   def+0x245 bit 0x400 over them (0x41B509..0x41B512, packed into main+0x37EC1 bit 0x20 at
   0x41B6DA..0x41B6F7) and 0x41A120 greys RECLAIM when the bit is clear (0x41A38C..0x41A3AF),
   DISASSEMBLED. It is a toggle (attribs 64): its face shows frame 1 while reclaim is armed, and
   every disarm resets STOP's radio group, RECLAIM's, so the frame follows the mode. */
static int gadget_state(const WIKISIM* s, const WIKIGADGET* g, const WIKIUNIT* shown, int pressed)
{
    const int n = shown ? npages(s, shown->type) : 0;
    int i;
    if (g->hidden) return -1;
    switch (g->role) {
    case WIKI_ROLE_ORDERS:   return n >= 1 ? (shown->bp ? 0 : 1) : 2;
    case WIKI_ROLE_BUILDTAB: return n >= 1 ? (shown->bp ? 1 : 0) : 2;
    case WIKI_ROLE_BUILD:    return build_live(s, g, shown) ? pressed : 2;
    case WIKI_ROLE_STOP:
        for (i = 0; i < s->sim.nunit; i++)
            if (s->sim.unit[i]->sel && s->sim.unit[i]->owner == 0 && tasim_def(&s->defs, s->sim.unit[i]->type)->canstop) return pressed;
        return 2;
    case WIKI_ROLE_ORDER:    return is_reclaim(g) && nreclaimers(s) ? (pressed || ST(s).rmode) : 2;
    default:                 return pressed;
    }
}

static int live(int state) { return state == 0 || state == 1; }

/* a tab (commonattribs 0x10) acts on its press; every other button on its release */
static int press_acts(const WIKIGADGET* g) { return g->role == WIKI_ROLE_ORDERS || g->role == WIKI_ROLE_BUILDTAB; }

/* THE GADGET A PRESS AT (x, z) LANDS ON, as the GUI pump 0x4A9FD0 finds it, DISASSEMBLED: it
   offers the press to the gadgets in file order and stops at the first whose handler acts. An
   inactive gadget is skipped (0x4AA1CE..0x4AA1D3) and a greyed one's handler refuses at once
   (0x4A6B10..0x4A6B19), so neither takes it. A button that acts on the release takes the capture
   and lets the scan go on (0x4A6BAC, 0x49FC50 at 0x4A6BB3), so where buttons overlap the LAST one
   holds it. A tab acts during its own turn: it drops the capture an earlier button took (0x4A6C28)
   and returns 1 (0x4A6CD4), which ends the scan (0x4AA549..0x4AA54E), so the FIRST tab holding the
   point wins over any button before or after it. -1: none. */
static int gadget_at(const WIKISIM* s, int screen, const WIKIUNIT* shown, double x, double z)
{
    const WIKISCREEN* sc = screen_of(s, screen);
    int i, last = -1;
    for (i = 0; i < sc->ngadget; i++) {
        const WIKIGADGET* g = &sc->gadget[i];
        if (!live(gadget_state(s, g, shown, 0)) || !inside(s, sc, g, x, z)) continue;
        if (press_acts(g)) return i;
        last = i;
    }
    return last;
}

/* THE PAGE ROUTER, 0x41B2E0, run from the frame loop at 0x4969B4: nothing of the player's selected
   shows the side's MAIN2; EXACTLY ONE selected unit whose type has pages shows its numbered page
   while bit 22 is set, else its orders page (<NAME>0.GUI) when the type has one; anything else,
   two builders of one type included, shows the side's GEN, with the unit shown when there is
   exactly one. GEN and MAIN2 are those of the side the sim plays (WIKISIMCTX.side). The sim
   routes after every input and every tick, where the engine re-routes a frame or more later: a
   known difference of at most a frame.
   A screen change drops the capture, as the engine's page swap reloads the screen and its
   gadgets. */
static void route(WIKISIM* s)
{
    /* THE BOUND: tagpu_wikisim_init refused a side the layout lacks */
    const WIKISIDEDEF* side = &s->lay->side[s->side];
    const WIKIPAGES* T;
    WIKIUNIT* u = NULL;
    int i, nsel = 0, screen;
    for (i = 0; i < s->sim.nunit; i++)
        if (s->sim.unit[i]->sel && s->sim.unit[i]->owner == 0 && nsel++ == 0) u = s->sim.unit[i];
    if (nsel != 1) u = NULL;
    T = u ? type_pages(s, u->type) : NULL;
    /* THE BOUND on the screen shown: every index taken here is one tagpu_wikilayout_check held
       below lay->nscreen (a side's main2 and gen, a type's pages and orders), and u->page is 1..n:
       tasim_world.c's enter starts it at 1 and act() is its only other writer, wrapping within 1..n */
    screen = !nsel ? side->main2
           : T && u->bp && u->page >= 1 && u->page <= T->npage ? T->page[u->page - 1]
           : T && T->orders >= 0 ? T->orders : side->gen;
    if (screen != s->screen) s->cap = -1;
    s->screen = screen;
    s->shown = u;
}

/* leaving the build-menu mode ends the gesture and clears the Shift-placement bit with it */
static void disarm(WIKISIM* s)
{
    ST(s).mode = -1;
    ST(s).has_gesture = 0;
    ST(s).shift_placed = 0;
    ST(s).rmode = 0;
    ST(s).has_rg = 0;
}

/* ARMING a building, the build button's branch of 0x41AA00, DISASSEMBLED: main+0x2CC3 = 0x0E
   (0x41AB89) and the type at main+0x2CC4 (0x41AB9C), and no write to main+0x2CC6. So a
   Shift-placement made earlier in this Shift hold keeps bit 5 (shift_placed), and releasing
   Shift disarms the building armed since as well: 0x4992D8..0x49930F tests bit 5, not the mode.
   tagpu_place.c leaves the bit too (it sets it only on a commit), and ends its gesture when the
   armed type changes (its evaluate, `s_gesture.type != c.type`), so a gesture outlives a re-arm
   of its own type only. With the sidebar off as well as on. */
static void arm(WIKISIM* s, int t)
{
    if (ST(s).mode != t) ST(s).has_gesture = 0;
    ST(s).mode = t;
    ST(s).has_drag = 0;
    ST(s).rmode = 0;
    ST(s).has_rg = 0;
}

/* A BUTTON ACTS ON THE RELEASE INSIDE IT, as the engine's: 0x4A6AE0 returns 1 for a release inside
   a captured button, 0x4A9E98 stores its index and 0x4AA797 calls the screen's handler 0x41AA00.
   The tabs, which act on the press, come here too. PREV and NEXT step the shown unit's page as
   0x41BF10 and 0x41BDE0 do, wrapping within 1..n, and set bit 22; ORDERS and BUILD clear and set
   bit 22 (0x41C180). A build button arms its building; a mobile unit's button would queue it at a
   factory (0x419B00), which no entry has, so it does nothing.

   STOP is 0x419BE0's STOP branch (0x419CB6..0x419CF2, called from 0x41AA00 at 0x41ABCC),
   DISASSEMBLED: main+0x2CC3 = 1 (0x419CC2) replaces an armed build's mode 0x0E, so it disarms; it
   clears main+0x2CC6 bit 3 (0x419CCE..0x419CD8) and leaves bit 5, the Shift-placement bit
   (shift_placed), so a placement made earlier in this Shift hold still disarms when Shift is
   released (0x4992D8); the order
   issuer 0x48CF30 then gives every selected unit of the controlled player the STOP order through
   0x43AFC0 (0x48D1F4), which replaces its orders, with no canstop test. Its effect with Shift held
   is not established; the orders are emptied either way [INFERRED]. The placement gesture ends
   with the mode, as tagpu_place.c ends it on the first record handled in any mode but 14. */
static void act(WIKISIM* s, const WIKIGADGET* g)
{
    WIKIUNIT* u = s->shown;
    const int n = u ? npages(s, u->type) : 0;
    int i, t;
    /* THE BUTTON'S SOUND, 0x41AA00's: ORDERS `ordersbutton` (0x41AB04), BUILD `buildbutton`
       (0x41AB45), a build button that arms `addbuild` (0x41ABA3), STOP `immediateorders` (its
       branch jumps to 0x41A0EA); PREV and NEXT only set flags there, and the dispatcher 0x41C180
       calls NEXT 0x41BDE0 or PREV 0x41BF10, which play `nextbuildmenu` (0x41BF01, 0x41C04C) on
       every press: their exits for no unit shown or a unit with no pages (0x41BDF2, 0x41BE1F,
       0x41BF21) jump to the play */
    if (g->role == WIKI_ROLE_ORDERS) tasim_sound_named(&s->sim, WIKI_SNDNAME_ORDERSBUTTON);
    else if (g->role == WIKI_ROLE_BUILDTAB) tasim_sound_named(&s->sim, WIKI_SNDNAME_BUILDBUTTON);
    else if (g->role == WIKI_ROLE_STOP) tasim_sound_named(&s->sim, WIKI_SNDNAME_IMMEDIATE);
    else if (g->role == WIKI_ROLE_PREV || g->role == WIKI_ROLE_NEXT) tasim_sound_named(&s->sim, WIKI_SNDNAME_NEXTBUILDMENU);
    else if (g->role == WIKI_ROLE_BUILD && (t = unit_def(s, g)) >= 0 && !tasim_mobile(&s->defs, t)) tasim_sound_named(&s->sim, WIKI_SNDNAME_ADDBUILD);
    if ((g->role == WIKI_ROLE_PREV || g->role == WIKI_ROLE_NEXT) && n) {
        u->page = g->role == WIKI_ROLE_NEXT ? (u->page == n ? 1 : u->page + 1) : (u->page < 2 ? n : u->page - 1);
        u->bp = 1;
    } else if (g->role == WIKI_ROLE_ORDERS && n) u->bp = 0;
    else if (g->role == WIKI_ROLE_BUILDTAB && n) u->bp = 1;
    else if (g->role == WIKI_ROLE_STOP) {
        ST(s).mode = -1;
        ST(s).has_gesture = 0;
        ST(s).rmode = 0;
        ST(s).has_rg = 0;
        for (i = 0; i < s->sim.nunit; i++)
            if (s->sim.unit[i]->sel && s->sim.unit[i]->owner == s->act) s->sim.unit[i]->norder = 0;
    } else if (g->role == WIKI_ROLE_BUILD && (t = unit_def(s, g)) >= 0 && !tasim_mobile(&s->defs, t)) arm(s, t);
    else if (is_reclaim(g)) toggle_reclaim(s);
    route(s);
}

/* a press over the column: a tab drops the capture (0x4A6C28) and acts now; any other button is
   captured, either mouse button alike (0x41AA00 never tests which one arms a structure) */
static void press_side(WIKISIM* s, int key)
{
    const int i = gadget_at(s, s->screen, s->shown, ST(s).cursor_x, ST(s).cursor_z);
    const WIKIGADGET* g;
    if (i < 0) return;
    g = &screen_of(s, s->screen)->gadget[i];
    if (press_acts(g)) {
        s->cap = -1;
        act(s, g);
    } else {
        s->cap = i;
        s->cap_key = key;
    }
}

/* WHO TAKES A MOUSE PRESS, DISASSEMBLED. IdleTick runs the GUI pump 0x4A9FD0 (0x499992) before the
   in-play handler 0x499200 (called through main+0x391F5 at 0x499A1C), and the pump's poll
   0x4AB5D0 pops a record whose point is inside the screen's window, its gadget 0 (0x4A1680, the inclusive test 0x4A1920 at 0x4AB63E),
   and leaves a record outside it that carries a button (0x4AB647..0x4AB64D: its wParam's MK_
   bits). A press on the screen, on a gadget or not, is the GUI's alone; the handler sees only the
   releases IdleTick copies after the pump (0x4999EF..0x499A04). Every other press, the minimap's
   and the column's rows outside the screen included, reaches the handler, whose WM_RBUTTONDOWN
   calls 0x499100 at 0x4993AC wherever the point is; with an order armed (main+0x2CC3 != 1) that
   is the cancel, and it reads neither the point nor the Interface Type (0x499107..0x49915F). A
   left press there with a building armed is one placement (see input()). A press there with
   nothing armed depends on the Interface Type (0x499162, 0x499567), and the sim does none of
   it. */
static int on_screen(const WIKISIM* s)
{
    const WIKISCREEN* sc = screen_of(s, s->screen);
    const double px = ST(s).cursor_x + WIKI_SIDE_W, pz = row_of(s, ST(s).cursor_z);
    return px >= 0 && px < sc->w && pz >= sc->y && pz < sc->y + sc->h;
}

/* the release of the captured button: inside its gadget, still live, it acts; outside, nothing */
static void release_side(WIKISIM* s)
{
    const WIKISCREEN* sc = screen_of(s, s->screen);
    const int i = s->cap;
    s->cap = -1;
    /* THE BOUND: a capture is a gadget of the screen shown, since route() drops it with any
       change of screen */
    if (i < 0 || i >= sc->ngadget) return;
    if (live(gadget_state(s, &sc->gadget[i], s->shown, 0)) && inside(s, sc, &sc->gadget[i], ST(s).cursor_x, ST(s).cursor_z))
        act(s, &sc->gadget[i]);
}

/* the sidebar as the view shows it; `under` reads the cursor unclamped */
static void side_view(const WIKISIM* s, WIKIVSIDE* v)
{
    const WIKISCREEN* sc = screen_of(s, s->screen);
    const WIKIUNIT* under = over(s) == OVER_MAP ? unit_at(s, ST(s).cursor_x, ST(s).cursor_z) : NULL;
    int i;
    memset(v, 0, sizeof *v);
    v->index = s->side;
    v->h = s->lay->height;
    v->screen = s->screen;
    if (s->shown) snprintf(v->unit, sizeof v->unit, "%s", s->shown->id);
    v->page = s->shown ? s->shown->page : 0;
    /* sc->ngadget <= WIKI_SIDE_GADGETS, the length of state[] (tagpu_wikilayout_check) */
    v->nstate = sc->ngadget;
    for (i = 0; i < sc->ngadget; i++) {
        const WIKIGADGET* g = &sc->gadget[i];
        v->state[i] = gadget_state(s, g, s->shown, s->cap == i && inside(s, sc, g, ST(s).cursor_x, ST(s).cursor_z));
    }
    if (under) snprintf(v->under, sizeof v->under, "%s", under->id);
}

/* ---- THE RECLAIM SWEEP (tagpu_sweep.c; research/notes/gpu-status.md section 2.110), the game's
   rule (tasim_sweep.c) over the sim's features. With reclaim armed a press on the map that travels
   RECL_DRAG or more is a ring round the press point; its release orders the selected reclaimers
   to take the features of the chosen kind it holds, split nearest-first between them
   (tagpu_sweepgeo.c, which the game's sweep calls too). A shorter press is stock's click. A popup
   off RECLAIM's row picks the kind, and RECLAIM's own key cycles it. ---- */

/* the press travel past which a press is a ring (tagpu_sweep.c DRAG_PX, screen pixels, the
   stage's world units at zoom 1) and the ring's bound (RING_MAX_WU); the popup, in the engine's
   1x pixels (POP_X, POP_W, POP_H) */
#define RECL_DRAG 7
#define RING_MAX  4096
#define POP_X     129
#define POP_W     124
#define POP_H     72

/* the routed screen's first RECLAIM, its index, -1 for none (tagpu_sweep.c reclaim_gadget) */
static int reclaim_index(const WIKISIM* s)
{
    const WIKISCREEN* sc;
    int i;
    if (!s->lay) return -1;
    sc = screen_of(s, s->screen);
    for (i = 0; i < sc->ngadget; i++)
        if (is_reclaim(&sc->gadget[i])) return i;
    return -1;
}

/* the acting seat's selected units, slots ascending, into s->snap_builders: their count */
static int selected_slots(WIKISIM* s)
{
    int i, n = 0;
    for (i = 0; i < s->sim.nunit && i < 0xFFFE && n < SNAP_UNITS_MAX; i++)
        if (s->sim.unit[i]->sel && s->sim.unit[i]->owner == s->act) s->snap_builders[n++] = (uint16_t)(i + 1);
    return n;
}

/* the feature under the map cursor when the sweep's rule takes it for the kind
   (tasim_sweep_feature_takes, over the core's view of the acting seat); NULL otherwise */
static const WIKIFEAT* takes_at_cursor(WIKISIM* s)
{
    const XZ c = map_cursor(s);
    const WIKIFEAT* f = tasim_feat_at(&s->sim, c.x, c.z);
    WQ_CORE ctx;
    WORLDQ q;
    SWEEP_TARGET t;
    if (!f || !tasim_worldq_open(&ctx, &q, &s->sim, &s->defs, s->act) ||
        !tasim_sweep_feature_takes(&q, tasim_cell_of(c.x), tasim_cell_of(c.z), (unsigned)ST(s).kind, &t)) return NULL;
    return f;
}

/* ARMING AND DISARMING, the orders handler's RECLAIM branch (0x419F3D..0x419FAF): the toggle on
   writes mode 12 (0x419F8A), off mode 1 (0x419F71); both play specialorders, and neither writes
   the Shift-placement bit, the cursor or an order. Mode 12 replaces a building armed, and its
   gesture goes with it. */
static void toggle_reclaim(WIKISIM* s)
{
    if (ST(s).rmode) {
        ST(s).rmode = 0;
        ST(s).has_rg = 0;
    } else {
        ST(s).mode = -1;
        ST(s).has_gesture = 0;
        ST(s).has_drag = 0;
        ST(s).rmode = 1;
    }
    tasim_sound_named(&s->sim, WIKI_SNDNAME_SPECIAL);
}

typedef struct { int rect[4], rows[WIKI_NKINDS][4], tongue[4]; } POPUP;

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* THE POPUP, tagpu_sweep.c popup_rect at the stage's scale: 124 x 72 at x POP_X of the column (one
   past the map's left edge), its middle centred on RECLAIM's row and held inside the map's rows,
   while reclaim is armed and RECLAIM is on the routed screen, shown and live; its three rows 112 x
   18, 21 apart; the tongue to the button's row. In the stage's coordinates: x from the map's left
   edge, z the world's, the button's row taken there with s->dz and the popup held inside the map
   beside the column. 0 for none. */
static int popup(const WIKISIM* s, POPUP* P)
{
    const int i = reclaim_index(s);
    const WIKISCREEN* sc;
    const WIKIGADGET* g;
    int by, hi, x0, y0, k;
    if (!ST(s).rmode || i < 0) return 0;
    sc = screen_of(s, s->screen);
    g = &sc->gadget[i];
    if (g->hidden || !live(gadget_state(s, g, s->shown, 0))) return 0;
    by = sc->y + g->y + s->dz;
    hi = (s->sim.H * CELL < s->lay->height + s->dz ? s->sim.H * CELL : s->lay->height + s->dz) - POP_H;
    if (hi < 0) return 0;
    y0 = clampi(by + g->h / 2 - POP_H / 2, 0, hi);
    x0 = POP_X - WIKI_SIDE_W;
    P->rect[0] = x0;
    P->rect[1] = y0;
    P->rect[2] = POP_W;
    P->rect[3] = POP_H;
    for (k = 0; k < WIKI_NKINDS; k++) {
        P->rows[k][0] = x0 + 6;
        P->rows[k][1] = y0 + 6 + 21 * k;
        P->rows[k][2] = 112;
        P->rows[k][3] = 18;
    }
    P->tongue[0] = 124 - WIKI_SIDE_W;
    P->tongue[1] = clampi(by + 4, y0 + 6, y0 + POP_H - 24);
    P->tongue[2] = 6;
    P->tongue[3] = 18;
    return 1;
}

static int in_box(const int r[4], double x, double z) { return x >= r[0] && x < r[0] + r[2] && z >= r[1] && z < r[1] + r[3]; }

static int on_popup(const WIKISIM* s, const POPUP* P)
{
    return P && over(s) == OVER_MAP && in_box(P->rect, ST(s).cursor_x, ST(s).cursor_z);
}

/* the popup's row under the pointer, -1 for none */
static int popup_row(const WIKISIM* s, const POPUP* P)
{
    int k;
    for (k = 0; k < WIKI_NKINDS; k++)
        if (in_box(P->rows[k], ST(s).cursor_x, ST(s).cursor_z)) return k;
    return -1;
}

/* A KEY, tagpu_sweep_char then the GUI pump's match: with reclaim armed, RECLAIM's own quickkey on
   the routed screen cycles the kind and the engine never sees it; any other key goes to the pump,
   which offers it to the screen's buttons in file order (0x4A6AE0, matched through tolower and
   toupper at 0x4A70FB..0x4A7129), and the first live one with that quickkey acts as its click does;
   a greyed one refuses at once (0x4A6B10) and an inactive one is skipped. Only E is a key of the
   sim. */
static int key_is(const WIKIGADGET* g, int c)
{
    const int lo = g->key >= 'A' && g->key <= 'Z' ? g->key + 32 : g->key, up = g->key >= 'a' && g->key <= 'z' ? g->key - 32 : g->key;
    return g->key && (c == lo || c == up);
}

static void key_press(WIKISIM* s, int c)
{
    const WIKISCREEN* sc;
    int i, j;
    if (!s->lay) return;
    sc = screen_of(s, s->screen);
    i = reclaim_index(s);
    if (ST(s).rmode && i >= 0 && live(gadget_state(s, &sc->gadget[i], s->shown, 0)) && key_is(&sc->gadget[i], c)) {
        ST(s).kind = (ST(s).kind + 1) % WIKI_NKINDS;
        return;
    }
    for (j = 0; j < sc->ngadget; j++) {
        const WIKIGADGET* g = &sc->gadget[j];
        if (!g->hidden && key_is(g, c) && live(gadget_state(s, g, s->shown, 0))) {
            s->cap = -1;
            act(s, g);
            return;
        }
    }
}

/* A LEFT PRESS ON THE MAP WITH RECLAIM ARMED: on the popup it picks the row under it (between rows
   nothing) and is taken; anywhere else it starts the gesture at the press point
   (tagpu_sweep_button) */
static void reclaim_press(WIKISIM* s)
{
    POPUP P;
    XZ c;
    if (popup(s, &P) && on_popup(s, &P)) {
        const int r = popup_row(s, &P);
        if (r >= 0) ST(s).kind = r;
        return;
    }
    c = map_cursor(s);
    ST(s).has_rg = 1;
    ST(s).rg_drag = 0;
    ST(s).rg_x0 = ST(s).rg_x1 = c.x;
    ST(s).rg_z0 = ST(s).rg_z1 = c.z;
}

/* the drag follows the pointer while it is over the map (region bit 1), and is a ring once it has
   gone RECL_DRAG */
static void reclaim_move(WIKISIM* s)
{
    XZ c;
    if (!ST(s).has_rg || over(s) != OVER_MAP) return;
    c = map_cursor(s);
    ST(s).rg_x1 = c.x;
    ST(s).rg_z1 = c.z;
    if (sqrt(sq(c.x - ST(s).rg_x0) + sq(c.z - ST(s).rg_z0)) >= RECL_DRAG) ST(s).rg_drag = 1;
}

/* where an order stands, for the split's start and the order lines: a move's point, a build's
   site, a reclaim's target; a guard none, nor a reclaim of a unit gone. 1 with the point in *p. */
static int order_point(const WIKISIM* s, const WIKIORDER* o, XZ* p)
{
    const WIKIUNIT* u;
    if (o->k == WIKI_ORDER_MOVE || (o->k == WIKI_ORDER_RECLAIM && o->feat)) {
        p->x = o->x;
        p->z = o->z;
        return 1;
    }
    if (o->k == WIKI_ORDER_BUILD) {
        *p = tasim_centre(&s->defs, o->type, o->ox, o->oz);
        return 1;
    }
    if (o->k != WIKI_ORDER_RECLAIM || !(u = tasim_by_id(&s->sim, o->target))) return 0;
    p->x = u->x;
    p->z = u->z;
    return 1;
}

typedef struct { int32_t x, z, r; } RING;

/* the ring of the gesture: its centre, the press point in whole world units, and the drag's
   length, bounded. The press point is a cursor clamped onto the map, so it is a small number. */
static RING ring_in(const WIKISEATIN* q)
{
    const double d = sqrt(sq(q->rg_x1 - q->rg_x0) + sq(q->rg_z1 - q->rg_z0));
    RING R;
    R.x = (int32_t)floor(q->rg_x0);
    R.z = (int32_t)floor(q->rg_z0);
    R.r = (int32_t)trunc(d < RING_MAX ? d : RING_MAX);
    return R;
}

/* the acting seat's */
static RING ring_of(const WIKISIM* s) { return ring_in(&ST(s)); }

/* the sweep rule's input for ring R: its centre and radius, the kind, the acting seat's selection and
   Shift (tasim_sweep.h), and the core's view of the acting seat */
static int sweep_in(WIKISIM* s, const RING* R, int shift, SWEEP_IN* in, WQ_CORE* ctx, WORLDQ* q)
{
    memset(in, 0, sizeof *in);
    in->c[0] = R->x;
    in->c[2] = R->z;
    in->r = R->r;
    in->kind = (unsigned)ST(s).kind;
    in->nselected = selected_slots(s);
    in->selected = s->snap_builders;
    in->shift = shift;
    return tasim_worldq_open(ctx, q, &s->sim, &s->defs, s->act);
}

/* WHICH FEATURES A RING HOLDS, by the game's rule (tasim_sweep_targets), nearest first, into idx[] as
   indices into s->feat: their count. Each target is found again by its anchor cell. */
static int ring_targets(WIKISIM* s, const RING* R, int* idx)
{
    SWEEP_IN in;
    WQ_CORE ctx;
    WORLDQ q;
    unsigned more, n, k;
    int i, m = 0;
    if (!sweep_in(s, R, 0, &in, &ctx, &q)) return 0;
    n = tasim_sweep_targets(&q, &in, s->sweep->t, WIKI_FEATS_MAX, &more);
    for (k = 0; k < n; k++)
        for (i = 0; i < s->sim.nfeat; i++)
            if (s->sim.feat[i].ox == s->sweep->t[k].ax && s->sim.feat[i].oz == s->sweep->t[k].az) {
                idx[m++] = i;
                break;
            }
    return m;
}

/* a reclaim of feature f */
static WIKIORDER order_feat(const WIKIFEAT* f)
{
    WIKIORDER o;
    memset(&o, 0, sizeof o);
    o.k = WIKI_ORDER_RECLAIM;
    o.feat = 1;
    o.x = f->x;
    o.z = f->z;
    snprintf(o.target, sizeof o.target, "%s", f->id);
    return o;
}

/* the stock tail of an order click (0x4958C0): with Shift the Shift-placement bit, so releasing
   Shift disarms; without it mode 1 and the bit cleared */
static void click_tail(WIKISIM* s, int shift)
{
    if (shift) ST(s).shift_placed = 1;
    else {
        ST(s).rmode = 0;
        ST(s).has_rg = 0;
        ST(s).shift_placed = 0;
    }
}

/* STOCK'S CLICK IN MODE 12, at the release (the route's 2, tagpu_sweep_button): a feature under the
   pointer that the kind takes is ordered to every selected reclaimer -- replacing its orders, or
   with Shift toggled as 0x43AFC0 does (a reclaim of it within 16 world units taken off instead of
   one added) -- and the click's tail runs. A feature of the other kind shows cursornormal and its
   click orders nothing; nothing reclaimable under the pointer orders nothing either and keeps the
   mode [INFERRED for empty ground]. A unit under the pointer is not modelled. */
static void reclaim_click(WIKISIM* s, int shift)
{
    const WIKIFEAT* f = takes_at_cursor(s);
    WIKIORDER o;
    XZ at;
    int i, j;
    if (!f) return;
    o = order_feat(f);
    at.x = f->x;
    at.z = f->z;
    for (i = 0; i < s->sim.nunit; i++) {
        WIKIUNIT* u = s->sim.unit[i];
        int k = -1;
        if (!is_reclaimer(s, u)) continue;
        for (j = 0; shift && j < u->norder && k < 0; j++) {
            XZ q;
            q.x = u->order[j].x;
            q.z = u->order[j].z;
            if (u->order[j].k == WIKI_ORDER_RECLAIM && u->order[j].feat && within(at, q)) k = j;
        }
        if (k >= 0) tasim_splice_orders(u, k, 1);
        else tasim_assign(&s->sim, u, &o, 1, shift);
    }
    click_tail(s, shift);
}

/* THE COMMIT, tagpu_sweep.c's: tasim_sweep_commit over the core's view -- the ring's targets split
   across the selected reclaimers, without Shift their other orders taken off -- then the click's tail,
   only when it ordered or took something off, so an empty ring keeps reclaim armed. */
static void sweep_commit(WIKISIM* s, const RING* R, int shift)
{
    SWEEP_IN in;
    SWEEP_RES res;
    WQ_CORE ctx;
    WORLDQ q;
    if (!sweep_in(s, R, shift, &in, &ctx, &q) || !tasim_sweep_commit(&q, &in, &res, s->sweep)) return;
    if (res.issued || res.cancelled) click_tail(s, shift);
}

/* THE RELEASE of a press that went down on the map with reclaim armed: past the threshold it
   commits wherever it lands; below it, a click over the map, and off the map nothing */
static void reclaim_release(WIKISIM* s)
{
    const int shift = ST(s).held[WIKI_KEY_SHIFT], drag = ST(s).rg_drag;
    const RING R = ring_of(s);
    ST(s).has_rg = 0;
    if (drag) sweep_commit(s, &R, shift);
    else if (over(s) == OVER_MAP) reclaim_click(s, shift);
}

/* ---- the build trip: a scripted `build` input played out through the sidebar ----
   A data input {build: T} at tick t arms nothing itself: it becomes generated inputs, a glide, the
   pager presses and the button's own press, that go through exactly the path the player's clicks
   take in Try it. They are made when tick t is fed, from the state at t, and the arm is the
   release at t + WIKI_TRIP_UP whatever the route (tagpu_wikisim.h says why it is fixed). */

enum { GEN_MOVE, GEN_DOWN, GEN_UP };

/* The demo stops under the entry's badge: the first lock of the sim names the type, and the tick
   it falls on finishes as any tick does (a trip's data rule leaves only captions after its build
   there). Its sources: a build the layout cannot reach (trip), and a scene unit or a build of a
   cast the casting leaves unbound (decision 12), with the sidebar or without. */
static void lock(WIKISIM* s, int t)
{
    if (s->locked == -1) s->locked = t;
}

static void gen_push(WIKISIM* s, int at, int kind, double x, double z)
{
    WIKIINPUT* in;
    /* THE BOUND: one trip makes at most WIKI_TRIP_EVENTS inputs (TRIP_FITS), and trip() starts
       the table afresh once the last trip's are all fed or dropped (tagpu_wikisim_release), which
       the data rule makes so before the next build: no other input stands in a trip */
    if (s->ntrip_in >= WIKI_TRIP_EVENTS) return;
    in = &s->trip_in[s->ntrip_in++];
    memset(in, 0, sizeof *in);
    in->at = at;
    in->down = in->up = in->build = -1;
    if (kind == GEN_MOVE) {
        in->has = WIKI_IN_MOVE;
        in->move.x = x;
        in->move.z = z;
    } else if (kind == GEN_DOWN) in->down = WIKI_KEY_LMB;
    else in->up = WIKI_KEY_LMB;
}

static XZ centre_of(const WIKISIM* s, const WIKISCREEN* sc, const WIKIGADGET* g)
{
    XZ c;
    c.x = -WIKI_SIDE_W + g->x + g->w / 2.0;
    c.z = sc->y + g->y + g->h / 2.0 + s->dz;
    return c;
}

typedef struct { int k; XZ press[WIKI_TRIP_NROWS - 1]; XZ button; } TRIPPLAN;

/* the plan: the shown unit's first page holding a live T button, the pagers the nearer way round
   (a tie goes to NEXT), and each press's point. Each point is the pager on the page it is pressed
   on, and every point is checked to land on its gadget, so the release at t + WIKI_TRIP_UP arms T
   in any layout this accepts. 0: T cannot be reached here. */
static int plan_trip(const WIKISIM* s, int T, TRIPPLAN* plan)
{
    const WIKIUNIT* u = s->shown;
    const WIKIPAGES* TP = u ? type_pages(s, u->type) : NULL;
    const int n = TP ? TP->npage : 0;
    const char* name = tasim_def(&s->defs, T)->name;
    int p = 0, gi = -1, k, i, j, c, page, knext, kprev, dir;
    const WIKISCREEN* sc;
    /* no data input presses a tab, so bp is set in a scripted demo; a build met on the orders page
       is locked */
    if (!n || !u->bp) return 0;
    for (k = 1; k <= n && !p; k++) {
        sc = screen_of(s, TP->page[k - 1]);
        for (i = 0; i < sc->ngadget; i++) {
            const WIKIGADGET* g = &sc->gadget[i];
            if (g->role == WIKI_ROLE_BUILD && !strcmp(g->unit, name) && live(gadget_state(s, g, u, 0))) {
                p = k;
                gi = i;
                break;
            }
        }
    }
    if (!p) return 0;
    c = u->page;
    knext = ((p - c) % n + n) % n;
    kprev = ((c - p) % n + n) % n;
    dir = knext <= kprev ? WIKI_ROLE_NEXT : WIKI_ROLE_PREV;
    plan->k = knext < kprev ? knext : kprev;
    /* THE BOUND: n <= WIKI_SIDE_PAGES = 7, so the nearer way round is at most 3 presses, the rows
       TRIP_ROWS has; and c is 1..n (route() says why), so every page below is too */
    if (plan->k >= WIKI_TRIP_NROWS || c < 1 || c > n) return 0;
    for (j = 0, page = c; j < plan->k; j++) {
        const int scr = TP->page[page - 1];
        sc = screen_of(s, scr);
        for (i = 0; i < sc->ngadget && !(sc->gadget[i].role == dir && live(gadget_state(s, &sc->gadget[i], u, 0))); i++) {}
        if (i == sc->ngadget) return 0;
        plan->press[j] = centre_of(s, sc, &sc->gadget[i]);
        if (gadget_at(s, scr, u, plan->press[j].x, plan->press[j].z) != i) return 0;
        page = dir == WIKI_ROLE_NEXT ? (page == n ? 1 : page + 1) : (page < 2 ? n : page - 1);
    }
    sc = screen_of(s, TP->page[p - 1]);
    plan->button = centre_of(s, sc, &sc->gadget[gi]);
    return gadget_at(s, TP->page[p - 1], u, plan->button.x, plan->button.z) == gi;
}

/* THE RECLAIM TRIP's plan: RECLAIM on the routed screen, live, pressed where it is; else the
   screen's live ORDERS tab (a tab acts on its press) and then RECLAIM on the screen ORDERS routes
   to, the shown type's orders page or the side's GEN; each point checked to land on its gadget.
   0: RECLAIM cannot be reached here. */
static int find_reclaim(const WIKISIM* s, int screen)
{
    const WIKISCREEN* sc = screen_of(s, screen);
    int i;
    for (i = 0; i < sc->ngadget; i++)
        if (is_reclaim(&sc->gadget[i]) && live(gadget_state(s, &sc->gadget[i], s->shown, 0))) return i;
    return -1;
}

/* the centre of gadget i of `screen`, when a press there lands on it */
static int press_at(const WIKISIM* s, int screen, int i, XZ* p)
{
    const WIKISCREEN* sc = screen_of(s, screen);
    *p = centre_of(s, sc, &sc->gadget[i]);
    return gadget_at(s, screen, s->shown, p->x, p->z) == i;
}

static int plan_reclaim(const WIKISIM* s, TRIPPLAN* plan)
{
    const WIKIUNIT* u = s->shown;
    const WIKISCREEN* sc = screen_of(s, s->screen);
    const WIKIPAGES* TP;
    int i = find_reclaim(s, s->screen), ti, to;
    if (i >= 0) {
        plan->k = 0;
        return press_at(s, s->screen, i, &plan->button);
    }
    for (ti = 0; ti < sc->ngadget && !(sc->gadget[ti].role == WIKI_ROLE_ORDERS && live(gadget_state(s, &sc->gadget[ti], u, 0))); ti++) {}
    TP = u ? type_pages(s, u->type) : NULL;
    if (ti == sc->ngadget || !TP) return 0;
    to = TP->orders >= 0 ? TP->orders : s->lay->side[s->side].gen;
    if (!press_at(s, s->screen, ti, &plan->press[0]) || (i = find_reclaim(s, to)) < 0) return 0;
    plan->k = 1;
    return press_at(s, to, i, &plan->button);
}

/* THE GLIDE, exact in both languages: step i of n from a to b is
   a + trunc((b - a) * (i*i*(3n - 2i)) / (n*n*n)), each axis, evaluated in that order. Step n is b
   itself: the formula reaches b only when b - a is a whole number, and the cursor must stand
   exactly on the button and exactly back where it started. */
static double glide_at(double a, double b, int i, int n)
{
    return i == n ? b : a + trunc((b - a) * (double)(i * i * (3 * n - 2 * i)) / (double)(n * n * n));
}

static void glide(WIKISIM* s, int t, XZ from, XZ to, int n, int t0)
{
    int i;
    for (i = 1; i <= n; i++) gen_push(s, t + t0 + i, GEN_MOVE, glide_at(from.x, to.x, i, n), glide_at(from.z, to.z, i, n));
}

/* T: the type a build trip arms, or -1 for the reclaim trip */
static void trip(WIKISIM* s, int T)
{
    const int t = s->feeding;
    const WIKITRIPROW* R;
    TRIPPLAN plan;
    XZ a, cur;
    int j;
    /* OWNER QUESTION Q-O2, the recommended answer: a build this layout cannot reach stops the demo
       here, holding the frame under the entry's "Turned off in this mod" badge (decision 4),
       rather than playing on unarmed; so does a RECLAIM it cannot reach */
    if (!(T < 0 ? plan_reclaim(s, &plan) : plan_trip(s, T, &plan))) {
        lock(s, T < 0 ? WIKI_LOCK_RECLAIM : T);
        return;
    }
    if (s->trip_next == s->ntrip_in) s->ntrip_in = s->trip_next = 0;
    a.x = ST(s).cursor_x;
    a.z = ST(s).cursor_z;
    R = &TRIP_ROWS[plan.k];
    cur = a;
    if (plan.k) {
        glide(s, t, a, plan.press[0], R->glide, 0);
        cur = plan.press[0];
        for (j = 0; j < plan.k; j++) {
            const int d = R->glide + j * (R->hold + R->gap);
            /* a mod whose pages move the pager: the cursor steps onto it, before the press of the
               same tick */
            if (plan.press[j].x != cur.x || plan.press[j].z != cur.z)
                gen_push(s, t + d, GEN_MOVE, plan.press[j].x, plan.press[j].z);
            gen_push(s, t + d, GEN_DOWN, 0, 0);
            gen_push(s, t + d + R->hold, GEN_UP, 0, 0);
            cur = plan.press[j];
        }
    }
    glide(s, t, cur, plan.button, plan.k ? R->back : R->glide, plan.k ? R->glide + plan.k * (R->hold + R->gap) : 0);
    gen_push(s, t + WIKI_TRIP_DOWN, GEN_DOWN, 0, 0);
    gen_push(s, t + WIKI_TRIP_UP, GEN_UP, 0, 0);
    glide(s, t, plan.button, a, WIKI_TRIP - WIKI_TRIP_UP, WIKI_TRIP_UP);
}

/* the pick trip: no popup to click stops the demo as a RECLAIM it cannot reach does */
static void pick_trip(WIKISIM* s, int k)
{
    const int t = s->feeding;
    POPUP P;
    XZ a, B;
    int i;
    if (!popup(s, &P)) {
        lock(s, WIKI_LOCK_RECLAIM);
        return;
    }
    if (s->trip_next == s->ntrip_in) s->ntrip_in = s->trip_next = 0;
    a.x = ST(s).cursor_x;
    a.z = ST(s).cursor_z;
    B.x = P.rows[k][0] + P.rows[k][2] / 2.0;
    B.z = P.rows[k][1] + P.rows[k][3] / 2.0;
    for (i = 1; i <= WIKI_PICK_DOWN; i++)
        gen_push(s, t + i, GEN_MOVE, glide_at(a.x, B.x, i, WIKI_PICK_DOWN), glide_at(a.z, B.z, i, WIKI_PICK_DOWN));
    gen_push(s, t + WIKI_PICK_DOWN, GEN_DOWN, 0, 0);
    gen_push(s, t + WIKI_PICK_UP, GEN_UP, 0, 0);
    for (i = 1; i <= WIKI_PICK - WIKI_PICK_UP; i++)
        gen_push(s, t + WIKI_PICK_UP + i, GEN_MOVE, glide_at(B.x, a.x, i, WIKI_PICK - WIKI_PICK_UP),
                 glide_at(B.z, a.z, i, WIKI_PICK - WIKI_PICK_UP));
}

static void evaluate(WIKISIM* s, WIKIPLACE* p);

/* the build-menu mode: the ghost is manual_cursor's snapped site (no legality), or where the cursor
   is, as the build cursor 0x4197D0 rounds it */
static WIKIHOVER map_hover(WIKISIM* s)
{
    const XZ m = map_cursor(s);
    const double x = m.x, z = m.z;
    const int shift = ST(s).held[WIKI_KEY_SHIFT];
    WIKIHOVER h;
    SNAP_QUICK_IN in;
    SNAP_CHOICE c;
    memset(&h, 0, sizeof h);
    evaluate(s, &ST(s).place);
    if (ST(s).mode >= 0) {
        const int t = ST(s).mode;
        h.kind = WIKI_HOVER_PLACE;
        h.type = t;
        if (ST(s).held[WIKI_KEY_ALT] || !snapped_at(s, t, m, &h.ox, &h.oz)) {
            h.ox = origin(x, tasim_fpx(&s->defs, t));
            h.oz = origin(z, tasim_fpz(&s->defs, t));
        }
        h.ok = tasim_site_ok(&s->sim, &s->defs, t, h.ox, h.oz, NULL);
        return h;
    }
    if (quick_choice(s, shift, &in, &c)) {
        h.kind = WIKI_HOVER_QUICK;
        h.type = c.type - 1;
        h.ox = c.x;
        h.oz = c.z;
        h.ok = 1;
        return h;
    }
    h.kind = unit_at(s, x, z) ? WIKI_HOVER_UNIT : WIKI_HOVER_GROUND;
    return h;
}

/* None while the cursor is off the map, and the gesture's evaluation stands as the map last left
   it: the in-play handler calls 0x4197D0 only with main+0x2CC6 bit 1, the cursor in the viewport
   (0x499236..0x499241), and tagpu_place.c evaluates only from that call. */
static WIKIHOVER hover(WIKISIM* s)
{
    WIKIHOVER h;
    if (over(s) == OVER_MAP) return map_hover(s);
    memset(&h, 0, sizeof h);
    h.kind = WIKI_HOVER_NONE;
    return h;
}

/* the evaluation the stage shows, as tagpu_place.c's current() lets the packet have it: only while
   the building it was made for is still the one armed; NULL for none. With the sidebar off as
   well as on. */
static const WIKIPLACE* placed_in(const WIKISEATIN* q)
{
    return q->place.kind != PLACE_NONE && q->mode == q->place.type ? &q->place : NULL;
}

/* the acting seat's */
static const WIKIPLACE* placed(const WIKISIM* s) { return placed_in(&ST(s)); }

/* ---- the placement gesture: tagpu_place.c's input mirrored, its rule tasim_place.c's ---- */

/* mirrors tagpu_place.c's cursor site: the build cursor's rectangle, snapped as the ghost is.
   PlaceCell holds int16, so the cell is held to its range. */
static PlaceCell cursor_site(WIKISIM* s)
{
    const int t = ST(s).mode;
    const XZ m = map_cursor(s);
    PlaceCell p;
    int cx, cz;
    if (ST(s).held[WIKI_KEY_ALT] || !snapped_at(s, t, m, &cx, &cz)) {
        cx = origin(m.x, tasim_fpx(&s->defs, t));
        cz = origin(m.z, tasim_fpz(&s->defs, t));
    }
    p.cx = (int16_t)(cx < -32768 ? -32768 : cx > 32767 ? 32767 : cx);
    p.cz = (int16_t)(cz < -32768 ? -32768 : cz > 32767 ? 32767 : cz);
    return p;
}

static XZ site_centre(const WIKISIM* s, int t, const WIKISITE* w) { return tasim_centre(&s->defs, t, w->cx, w->cz); }
static XZ order_at(const WIKISIM* s, const WIKIORDER* o) { return tasim_centre(&s->defs, o->type, o->ox, o->oz); }

/* the gesture's rule input: the armed type, the shape's ring flag and the acting seat's selected
   units in slot order (tasim_place.h), and the core's view of the acting seat */
static int place_in(WIKISIM* s, int t, int ring, PLACE_IN* in, WQ_CORE* ctx, WORLDQ* q)
{
    memset(in, 0, sizeof *in);
    in->type = t + 1;
    in->ring = ring;
    in->nselected = selected_slots(s);
    in->selected = s->snap_builders;
    return tasim_worldq_open(ctx, q, &s->sim, &s->defs, s->act);
}

/* the sites as the game's rule judges them (tasim_place_classify), in the wiki's states */
static void wiki_sites(const PLACE_SITE* in, int n, WIKISITE* out)
{
    int i;
    for (i = 0; i < n; i++) {
        out[i].cx = in[i].cx;
        out[i].cz = in[i].cz;
        out[i].state = in[i].state == PLACE_SITE_FREE ? WIKI_SITE_PLACE
                     : in[i].state == PLACE_SITE_TAKE ? WIKI_SITE_REMOVE : WIKI_SITE_REFUSED;
    }
}

/* mirrors tagpu_place.c ring_target: the unit under the cursor, any unit (0x48CD80), else a selected
   builder's queued build whose footprint holds the cursor's cell (tasim_place_queued_at). As
   cells. */
static int ring_target(WIKISIM* s, const WORLDQ* q, int* tx, int* tz, int* tw, int* th)
{
    const XZ m = map_cursor(s);
    const WIKIUNIT* u = unit_at(s, m.x, m.z);
    if (u) {
        *tw = tasim_fpx(&s->defs, u->type);
        *th = tasim_fpz(&s->defs, u->type);
        *tx = origin(u->x, *tw);
        *tz = origin(u->z, *th);
        return 1;
    }
    return tasim_place_queued_at(q, tasim_cell_of(m.x), tasim_cell_of(m.z), tx, tz, tw, th, s->place);
}

/* mirrors tagpu_place.c evaluate: the shape the cursor shows, with the modifiers read live. Nothing
   without Shift (the release would order nothing); Shift + Ctrl over a ring target is a ring,
   before any drag shape; otherwise the gesture's shape from the press site to the cursor site: Alt
   a rectangle, Ctrl held to its axis or hollow. Cut to the order budget; a ring leaves out the
   sites that would take an order off. PLACE_NONE: the engine's single square stands. */
static void evaluate(WIKISIM* s, WIKIPLACE* p)
{
    PlaceCell cells[PLACE_MAX_SITES];
    PLACE_SITE sites[PLACE_MAX_SITES];
    PLACE_IN in;
    WQ_CORE ctx;
    WORLDQ q;
    const int shift = ST(s).held[WIKI_KEY_SHIFT], ctrl = ST(s).held[WIKI_KEY_CTRL], alt = ST(s).held[WIKI_KEY_ALT];
    int t, fx, fz, tx, tz, tw, th, n, i, k;
    p->kind = PLACE_NONE;
    p->n = 0;
    if (ST(s).mode < 0 || !shift || (!ctrl && !ST(s).has_gesture)) return;
    t = ST(s).mode;
    fx = tasim_fpx(&s->defs, t);
    fz = tasim_fpz(&s->defs, t);
    if (!place_in(s, t, 0, &in, &ctx, &q)) return;
    tasim_place_builders(&q, &in, s->place);
    tasim_place_snapshot(&q, s->place);
    if (ctrl && ring_target(s, &q, &tx, &tz, &tw, &th)) {
        p->kind = PLACE_RING;
        n = (int)place_ring(fx, fz, tx, tz, tw, th, cells, PLACE_MAX_SITES);
    } else if (ST(s).has_gesture) {
        p->kind = alt ? (ctrl ? PLACE_HOLLOW : PLACE_RECT) : (ctrl ? PLACE_AXIS : PLACE_LINE);
        n = (int)place_shape(p->kind, fx, fz, ST(s).spacing[t], ST(s).gesture, cursor_site(s), cells, PLACE_MAX_SITES);
    } else return;
    n = (int)tasim_place_budget((unsigned)n, s->place->nb);
    p->type = t;
    for (i = 0; i < n; i++) {
        sites[i].cx = cells[i].cx;
        sites[i].cz = cells[i].cz;
    }
    in.ring = p->kind == PLACE_RING;
    tasim_place_classify(&q, &in, sites, (unsigned)n, s->place);
    wiki_sites(sites, n, p->site);
    p->n = n;
    if (p->kind == PLACE_RING) {
        for (i = k = 0; i < n; i++)
            if (p->site[i].state != WIKI_SITE_REMOVE) p->site[k++] = p->site[i];
        p->n = k;
    }
}

static void place_click(WIKISIM* s, int shift);

/* tagpu_place.c's commit: tasim_place_commit over the evaluation's sites, judged afresh, and a
   changed queue sets the Shift-placement bit, so releasing Shift disarms, and plays stock's
   `oktobuild` once a gesture */
static void commit(WIKISIM* s, const WIKIPLACE* p)
{
    PLACE_SITE sites[PLACE_MAX_SITES];
    uint16_t order[PLACE_MAX_SITES];
    PLACE_IN in;
    PLACE_COMMIT_RES r;
    WQ_CORE ctx;
    WORLDQ q;
    unsigned n;
    int i;
    if (!place_in(s, p->type, p->kind == PLACE_RING, &in, &ctx, &q)) return;
    n = tasim_place_budget((unsigned)p->n, tasim_place_builders(&q, &in, s->place));
    for (i = 0; i < (int)n; i++) {
        sites[i].cx = p->site[i].cx;
        sites[i].cz = p->site[i].cz;
        order[i] = (uint16_t)i;
    }
    tasim_place_commit(&q, &in, sites, n, order, &r, s->place);
    if (r.issued || r.removed) {
        ST(s).shift_placed = 1;
        tasim_sound_named(&s->sim, WIKI_SNDNAME_OKTOBUILD);
    }
}

/* mirrors tagpu_place.c's release (tagpu_place_button): Shift up first drops the gesture and the building
   stays armed; a one-site gesture ending at the cursor is the stock Shift-click itself; anything
   else commits the last evaluation. A release over the sidebar reaches tagpu_place.c too: IdleTick
   hands the in-play handler a button's release the GUI pump took (0x4999CB..0x499A04, then the
   call through main+0x391F5 at 0x499A1C), and the route at 0x4993BF passes it to tagpu_place_button wherever the cursor is. Its
   record is never the evaluated one there (the evaluation stands as the map left it), so it is
   never the stock Shift-click: it commits the evaluation the map last made. */
static void release(WIKISIM* s)
{
    const WIKIPLACE* p;
    PlaceCell cur;
    ST(s).has_gesture = 0;
    if (!ST(s).held[WIKI_KEY_SHIFT]) return;
    p = placed(s);
    cur = cursor_site(s);
    if (p && over(s) == OVER_MAP && p->kind != PLACE_RING && p->n == 1 && p->site[0].cx == cur.cx
        && p->site[0].cz == cur.cz) {
        place_click(s, 1);
        return;
    }
    if (p) commit(s, p);
}

/* ---- orders ---- */

/* a move: the selected mobile units to points SPACING apart across the cursor, in selection order */
static void move_order(WIKISIM* s, int shift)
{
    const XZ c = map_cursor(s);
    int i, n = 0, m = 0;
    for (i = 0; i < s->sim.nunit; i++)
        if (s->sim.unit[i]->sel && s->sim.unit[i]->owner == s->act && tasim_mobile(&s->defs, s->sim.unit[i]->type)) n++;
    for (i = 0; i < s->sim.nunit; i++) {
        WIKIUNIT* u = s->sim.unit[i];
        WIKIORDER o;
        if (!(u->sel && u->owner == s->act && tasim_mobile(&s->defs, u->type))) continue;
        memset(&o, 0, sizeof o);
        o.k = WIKI_ORDER_MOVE;
        o.x = c.x + (m++ - (n - 1) / 2.0) * SPACING;
        o.z = c.z;
        tasim_assign(&s->sim, u, &o, 1, shift);
    }
}

/* Quick Build's click, the same at both Interface Types: tagpu_resource.c gates the button that
   orders, the right press at type 1 (0x499100) and the left click at type 0 (0x498F70,
   `(iface != 0) != right` in its gate), and tasim_snap_commit decides it. 0: nothing ordered, the
   click is the game's own. */
static int quick_click(WIKISIM* s, int shift)
{
    WQ_CORE ctx;
    WORLDQ q;
    SNAP_QUICK_IN in;
    SNAP_CHOICE c;
    SNAP_COMMIT_RES res;
    if (!quick_choice(s, shift, &in, &c) || !tasim_worldq_open(&ctx, &q, &s->sim, &s->defs, s->act)) return 0;
    return tasim_snap_commit(&q, &in, &c, &res, s->snap) != SNAP_NONE;
}

static int unfinished_own(const WIKISIM* s, const WIKIUNIT* u)
{
    return u->owner == s->act && !tasim_mobile(&s->defs, u->type) && u->built < 1;
}

/* the assist: every selected builder is ordered to build the unfinished building where it stands */
static void assist(WIKISIM* s, const WIKIUNIT* u, int shift)
{
    const WIKIORDER o = tasim_order_build(u->type, u->ox, u->oz);
    int i;
    for (i = 0; i < s->sim.nunit; i++)
        if (is_builder(s, s->sim.unit[i])) tasim_assign(&s->sim, s->sim.unit[i], &o, 1, shift);
}

/* TYPE 1, a right press on the map with nothing armed (tagpu_resource.c right_click): Quick
   Build's, else the game's own, which orders at the press (0x4991D5..0x4991F5, MEASURED): assist
   an unfinished building of the player's, or move */
static void right_click(WIKISIM* s, int shift)
{
    WIKIUNIT* u;
    XZ m;
    if (quick_click(s, shift)) return;
    m = map_cursor(s);
    u = unit_at(s, m.x, m.z);
    if (u && unfinished_own(s, u)) assist(s, u, shift);
    else move_order(s, shift);
}

static void select_units(WIKISIM* s, int shift, int box);

/* SELECTION: one flag per unit, the hash's item 3; the acting seat's selection is the
   flagged units it owns, and every select and deselect of its input touches its own units alone,
   so an input of one seat never changes another's selection. That leaves a selected unit of a
   seat with no input state selected for good, which is why init refuses a scene that selects one. */
static void deselect(WIKISIM* s)
{
    int i;
    for (i = 0; i < s->sim.nunit; i++)
        if (s->sim.unit[i]->owner == s->act) s->sim.unit[i]->sel = 0;
}

/* TYPE 0, a left click on the map with nothing armed: the release of a press that went down on the
   map, inside the click window (CLICK_TIME, CLICK_BOX; 0x499421..0x499441 call 0x498F70), so its
   order lands at the release where type 1's lands at the press. In order: Quick Build's choice;
   else over a unit of the player's, an unfinished building with a selected builder is assisted
   (cursor 6, 0x43EDB6..0x43EE42) and any other is selected as a click selects (cursor 0xF,
   0x48C7F0); else the selected mobile units of the player's move (0x48CF30, Shift appends), and
   with none nothing happens. MEASURED in game 2026-10-28 (stock ARM skirmish, an ARMCK selected):
   the move order appears after the release, Quick Build takes a deposit and a vent, an unfinished
   ARMSOLAR is assisted, a click on the ARMCK selects it, and the cursor is 14 over ground, a
   deposit and a vent, 6 over the unfinished building and 15 over a finished unit of the player's.
   [INFERRED] that an unfinished building of the player's with no builder selected is selected:
   0x43EDB6 gives 0xF only over a finished unit (+0x104 == 0.0), so the engine may show another
   cursor there. [INFERRED] that a unit of another player under the cursor gives the move: no
   measured scene had one. */
static void left_click(WIKISIM* s, int shift)
{
    WIKIUNIT* u;
    XZ m;
    if (quick_click(s, shift)) return;
    m = map_cursor(s);
    u = unit_at(s, m.x, m.z);
    if (u && u->owner == s->act) {
        if (unfinished_own(s, u) && nbuilders(s)) assist(s, u, shift);
        else select_units(s, shift, 0);
    } else move_order(s, shift);
}

/* TYPE 0, a right press on the map with nothing armed (0x499172..0x499196, DISASSEMBLED): without
   Ctrl every unit is deselected (0x48BD00), at the press (MEASURED 2026-10-28: the ARMCK was no
   longer selected before the release). With Ctrl it calls 0x41CC60, which hands the mouse to a
   view mode (main+0x2CDF = 1, the camera follow released, the cursor centred) that the stage,
   having no camera to move, does not model; the selection stays (MEASURED), and main+0x2CDF read
   0 after the press, so the view mode itself was not seen. */
static void right_press0(WIKISIM* s)
{
    if (!ST(s).held[WIKI_KEY_CTRL]) deselect(s);
}

/* a build-menu placement, stock's click: the selected builders with that button get it; without
   Shift the menu mode ends. With Shift (0x43AFC0) the first build order of the builder's within 16
   world units of the site is taken off instead of adding one, and the placement sets the
   Shift-placement bit: releasing Shift then disarms. */
static void place_click(WIKISIM* s, int shift)
{
    const WIKIHOVER h = map_hover(s);
    XZ at;
    int i, j;
    /* stock's click 0x498F70: a site the build cursor found refused says `notoktobuild` and keeps the
       building armed (0x49901D); a placed one says `oktobuild` (0x498FA4) */
    if (h.kind != WIKI_HOVER_PLACE || !h.ok) {
        tasim_sound_named(&s->sim, WIKI_SNDNAME_NOTOKTOBUILD);
        return;
    }
    at = tasim_centre(&s->defs, h.type, h.ox, h.oz);
    for (i = 0; i < s->sim.nunit; i++) {
        WIKIUNIT* u = s->sim.unit[i];
        int k = -1;
        if (!is_builder(s, u) || !tasim_can_build(&s->defs, u, h.type)) continue;
        for (j = 0; shift && j < u->norder; j++)
            if (u->order[j].k == WIKI_ORDER_BUILD && within(at, order_at(s, &u->order[j]))) { k = j; break; }
        if (k >= 0) tasim_splice_orders(u, k, 1);
        else {
            const WIKIORDER o = tasim_order_build(h.type, h.ox, h.oz);
            tasim_assign(&s->sim, u, &o, 1, shift);
        }
    }
    tasim_sound_named(&s->sim, WIKI_SNDNAME_OKTOBUILD);
    if (!shift) disarm(s);
    else ST(s).shift_placed = 1;
}

/* THE BOX IS SMART SELECT'S, the play default (tagpu_smartsel.c, research/notes/modules/smart-select.md):
   the acting seat's units in the box from the press to the cursor, fully built, are its catch; a
   plain box takes the first class the catch holds any of -- the army (mobile, no WorkerTime), then
   the mobile builders, then the buildings -- and keys held at the release change it: Shift adds the
   whole catch to the selection, Alt keeps the army's armed units (WIKIDEF.armed), Z the types
   already selected, Ctrl deselects the catch and is narrowed by neither. The game's classes come
   from the def's builder bit and the engine's structure bit; here from WorkerTime and MaxVelocity,
   the two figures the stage's other rules already read them by (is_builder, tasim_mobile). */
enum { BOX_ARMY, BOX_BUILDER, BOX_BUILDING, BOX_CLASSES };
#define BOX_ALL   ((1u << BOX_CLASSES) - 1)
#define BOX_ARMED 0x100u

typedef struct {
    double   x0, x1, z0, z1;
    int      shift, ctrl, alt, same;
    uint64_t types;              /* Z: the types selected before the box, bit t for type t (< 64, WIKIDEF.builds' width) */
    unsigned rule;               /* the classes taken, BOX_ARMED for Alt; none under Ctrl */
} SBOX;

static int box_class(const WIKISIM* s, const WIKIUNIT* u)
{
    if (!tasim_mobile(&s->defs, u->type)) return BOX_BUILDING;
    return tasim_def(&s->defs, u->type)->worker_time > 0 ? BOX_BUILDER : BOX_ARMY;
}

static int box_caught(const WIKISIM* s, const SBOX* b, const WIKIUNIT* u)
{
    return u->owner == s->act && u->built >= 1 && u->x >= b->x0 && u->x <= b->x1 && u->z >= b->z0 && u->z <= b->z1
        && (!b->same || ((b->types >> u->type) & 1));
}

static int box_taken(const WIKISIM* s, const SBOX* b, const WIKIUNIT* u)
{
    if (!(b->rule & (1u << box_class(s, u)))) return 0;
    return !(b->rule & BOX_ARMED) || tasim_def(&s->defs, u->type)->armed;
}

/* whether `u` is selected once the box is let go: the rule, from the selection now */
static int box_after(const WIKISIM* s, const SBOX* b, const WIKIUNIT* u)
{
    const int hit = box_caught(s, b, u);
    if (u->owner != s->act) return u->sel;
    if (b->ctrl) return u->sel && !hit;
    if (b->shift) return u->sel || (hit && box_taken(s, b, u));
    return hit && box_taken(s, b, u);
}

/* the box from the press to the cursor, the acting seat's keys held now, Z's types and the rule */
static void box_make(const WIKISIM* s, SBOX* b)
{
    const XZ m = map_cursor((WIKISIM*)s);
    unsigned held = 0;
    int i;
    b->x0 = ST(s).drag_x0 < m.x ? ST(s).drag_x0 : m.x; b->x1 = ST(s).drag_x0 > m.x ? ST(s).drag_x0 : m.x;
    b->z0 = ST(s).drag_z0 < m.z ? ST(s).drag_z0 : m.z; b->z1 = ST(s).drag_z0 > m.z ? ST(s).drag_z0 : m.z;
    b->shift = ST(s).held[WIKI_KEY_SHIFT];
    b->ctrl = ST(s).held[WIKI_KEY_CTRL];
    b->alt = !b->ctrl && ST(s).held[WIKI_KEY_ALT];
    b->same = !b->ctrl && ST(s).held[WIKI_KEY_Z];
    b->types = 0;
    for (i = 0; i < s->sim.nunit; i++) {
        const WIKIUNIT* u = s->sim.unit[i];
        if (u->sel && u->owner == s->act && u->type < 64) b->types |= (uint64_t)1 << u->type;
    }
    b->rule = 0;
    if (b->ctrl) return;
    if (b->alt) { b->rule = (1u << BOX_ARMY) | BOX_ARMED; return; }
    if (b->shift) { b->rule = BOX_ALL; return; }
    for (i = 0; i < s->sim.nunit; i++)
        if (box_caught(s, b, s->sim.unit[i])) held |= 1u << box_class(s, s->sim.unit[i]);
    for (i = 0; i < BOX_CLASSES; i++)
        if (held & (1u << i)) { b->rule = 1u << i; return; }
}

/* the press would end as a box rather than a click: outside the click window (CLICK_TIME, CLICK_BOX) */
static int box_open(const WIKISIM* s)
{
    const XZ c = map_cursor((WIKISIM*)s);
    return ST(s).has_drag && !(s->feeding - ST(s).drag_t < CLICK_TIME && fabs(c.x - ST(s).drag_x0) < CLICK_BOX &&
                                fabs(c.z - ST(s).drag_z0) < CLICK_BOX);
}

/* box: the release that ends a press on the map outside the click window selects by the rule above */
static void select_units(WIKISIM* s, int shift, int box)
{
    const XZ m = map_cursor(s);
    const double x = m.x, z = m.z;
    WIKIUNIT* u;
    int i;
    if (box) {
        SBOX b;
        const WIKIUNIT* last = NULL;
        int count = 0;
        box_make(s, &b);
        for (i = 0; i < s->sim.nunit; i++) {
            u = s->sim.unit[i];
            u->sel = box_after(s, &b, u);
            if (u->sel && u->owner == s->act && u->built >= 1) { last = u; count++; }
        }
        /* the box's sound (0x48C65A..0x48C681): the selection left, one unit its select, more the
           allsound SelectMultipleUnits, none nothing */
        if (count == 1) tasim_notice(&s->sim, last, WIKI_SND_SELECT);
        else if (count > 1) tasim_sound_named(&s->sim, WIKI_SNDNAME_MULTI);
        return;
    }
    u = unit_at(s, x, z);
    if (u && u->owner == s->act) {
        if (shift) u->sel = !u->sel;
        else {
            deselect(s);
            u->sel = 1;
        }
        /* the click's select says it when its unit is left selected (0x48C8B9, 0x48C997) */
        if (u->sel) tasim_notice(&s->sim, u, WIKI_SND_SELECT);
    } else if (!shift) deselect(s);
}

/* ---- input ---- */

/* mirrors tagpu_place.c tagpu_place_key and spacing_step: with a building armed and Alt down, Z adds
   one empty cell between neighbours and X takes one away, 0..PLACE_SPACING_MAX, kept per building
   type; every down steps, an auto-repeat included, and the next evaluation shows it */
static void step_spacing(WIKISIM* s, int key)
{
    int v;
    if (ST(s).mode < 0 || !ST(s).held[WIKI_KEY_ALT]) return;
    v = ST(s).spacing[ST(s).mode] + (key == WIKI_KEY_Z ? 1 : -1);
    ST(s).spacing[ST(s).mode] = v < 0 ? 0 : v > PLACE_SPACING_MAX ? PLACE_SPACING_MAX : v;
}

/* A scripted demo with the sidebar on plays a `build` out as its trip; Try it, and a demo without
   the sidebar, arm at once (the wiki never sends `build`, and the rule cases use it as their
   shortcut). */
/* A CLICK ACTION of the acting seat, recorded before the action runs (WIKICLICK): the left click's -- 0x4993C5..0x4993D0 and 0x499435..0x499441, here a placement at
   a press, the sweep's press, the click branch of a release (select at type 1, left_click at type
   0) and a placement off the map (perspective-streams E6) -- and the right press's, 0x499100,
   every right press on the map: right_click, right_press0 and the cancel of an armed building or
   sweep. [INFERRED] a right press over the column is the GUI's and records none; a players game
   has no column. A game's only. */
static void click_action(WIKISIM* s)
{
    WIKICLICK* c;
    XZ m;
    if (!s->sim.game) return;
    m = map_cursor(s);
    c = &s->clicks[s->nclicks++ % WIKI_CLICKS];
    c->tick = s->feeding;
    c->seat = s->act;
    c->x = m.x;
    c->z = m.z;
}

static void input(WIKISIM* s, const WIKIINPUT* ev)
{
    if (ev->has & WIKI_IN_CAPTION) s->caption = ev->caption;
    if (ev->has & WIKI_IN_BUILD) {
        /* tagpu_wikidata_trips refused a trip's build naming no type before the sim started */
        if (ev->build >= 0 && ev->build < s->defs.entry->ndef && s->unbound[ev->build]) lock(s, ev->build);
        else if (s->trips) {
            if (ev->build >= 0 && ev->build < s->defs.entry->ndef) trip(s, ev->build);
        } else if (ev->build >= 0 && ev->build < s->defs.entry->ndef) arm(s, ev->build);
        else {
            disarm(s);
            ST(s).has_drag = 0;
        }
    }
    /* a `reclaim` arms reclaim through RECLAIM: a trip to the button with the sidebar on, at once
       without it; a `pick` clicks the popup's row of that kind: a trip there with the sidebar on,
       the kind at once without it */
    if (ev->has & WIKI_IN_RECLAIM) {
        if (s->trips) trip(s, -1);
        else if (!ST(s).rmode) toggle_reclaim(s);
    }
    if ((ev->has & WIKI_IN_PICK) && ev->pick >= 0 && ev->pick < WIKI_NKINDS) {
        if (s->trips) pick_trip(s, ev->pick);
        else ST(s).kind = ev->pick;
    }
    if (ev->has & WIKI_IN_MOVE) {
        XZ c;
        ST(s).cursor_x = ev->move.x;
        ST(s).cursor_z = ev->move.z;
        ST(s).moved = 1;
        c = map_cursor(s);
        if (ST(s).has_drag && sq(c.x - ST(s).drag_x0) + sq(c.z - ST(s).drag_z0) > DRAG * DRAG) ST(s).drag_active = 1;
        reclaim_move(s);
    }
    if (ev->down == WIKI_KEY_Z || ev->down == WIKI_KEY_X) {
        ST(s).held[ev->down] = 1;
        step_spacing(s, ev->down);
    } else if (ev->down == WIKI_KEY_E) {
        /* every down, an auto-repeat included, is a key to the GUI */
        ST(s).held[WIKI_KEY_E] = 1;
        key_press(s, 'e');
    } else if (ev->down >= 0 && ev->down < WIKI_NKEYS && !ST(s).held[ev->down]) {
        const int mouse = ev->down == WIKI_KEY_LMB || ev->down == WIKI_KEY_RMB;
        int shift, where;
        ST(s).held[ev->down] = 1;
        shift = ST(s).held[WIKI_KEY_SHIFT];
        where = over(s);
        if (mouse) ST(s).down_on[ev->down] = where;
        /* A RIGHT PRESS WHILE A RECLAIM DRAG'S LEFT PRESS IS HELD, wherever it lands, ends the drag
           and keeps reclaim armed; the window procedure takes it and its release before the engine
           or the GUI sees either (tagpu_sweep_mouse) */
        if (ev->down == WIKI_KEY_RMB && ST(s).has_rg) {
            ST(s).has_rg = 0;
            ST(s).down_on[WIKI_KEY_RMB] = OVER_NONE;
        } else if (mouse && where == OVER_SIDE && on_screen(s)) press_side(s, ev->down);
        else if (where == OVER_MAP) {
            /* with reclaim armed a left press is the sweep's; with a building armed a left press
               carrying Shift starts a gesture at the cursor site instead of placing */
            if (ev->down == WIKI_KEY_LMB) {
                if (ST(s).rmode) {
                    click_action(s);
                    reclaim_press(s);
                } else if (ST(s).mode >= 0 && shift) {
                    ST(s).gesture = cursor_site(s);
                    ST(s).has_gesture = 1;
                } else if (ST(s).mode >= 0) {
                    click_action(s);
                    place_click(s, 0);
                } else {
                    const XZ c = map_cursor(s);
                    ST(s).has_drag = 1;
                    ST(s).drag_active = 0;
                    ST(s).drag_t = s->feeding;
                    ST(s).drag_x0 = c.x;
                    ST(s).drag_z0 = c.z;
                }
            }
            /* with a building armed a right press cancels it at both types (0x499100, MEASURED
               at type 1), and with reclaim armed it is the same handler's cancel */
            if (ev->down == WIKI_KEY_RMB) {
                ST(s).has_drag = 0;
                click_action(s);
                if (ST(s).mode >= 0 || ST(s).rmode) disarm(s);
                else if (s->iface) right_click(s, shift);
                else right_press0(s);
            }
        }
        /* OFF THE MAP AND OFF THE SCREEN a left press with a building armed places it once, at
           the press. The handler finds bit 1 clear, so tagpu_place_button returns 0 at the route
           0x4993BF and stock's click 0x498F70 runs; the resource module's gate there re-runs the
           build cursor 0x4197D0 on the point 0x498DA0 clamped to the view's edge (0x498E32..), and
           0x419670 places that site. Shift keeps the building armed (bit 5, 0x498FB4), and
           without it the press disarms (0x498FC0); no gesture starts, and the release adds
           nothing. MEASURED 2026-10-27, Interface Type 1, 1024 x 768: a press at (60, 600), below
           the screen, placed one site at the clamped point (1148, 6416), snapped to
           (1144, 6424). The sim's clamp onto the map stands for the engine's onto the view,
           because the stage shows the map where the game shows a view. The minimap stays inert
           (the owner's decision 6), where the game would place at its world point. A right press there is the handler's
           cancel and nothing else. */
        else if (ev->down == WIKI_KEY_LMB && ST(s).mode >= 0 && !on_minimap(s, ST(s).cursor_x, ST(s).cursor_z)) {
            click_action(s);
            place_click(s, shift);
        }
        else if (ev->down == WIKI_KEY_RMB && (ST(s).mode >= 0 || ST(s).rmode)) disarm(s);
    }
    if (ev->up >= 0 && ev->up < WIKI_NKEYS && ST(s).held[ev->up]) {
        ST(s).held[ev->up] = 0;
        /* a release runs the map rules only for a press that went down on the map */
        if (s->cap >= 0 && s->cap_key == ev->up) release_side(s);
        else if (ST(s).down_on[ev->up] == OVER_MAP) {
            if (ev->up == WIKI_KEY_LMB && ST(s).has_rg) reclaim_release(s);
            else if (ev->up == WIKI_KEY_LMB && ST(s).has_gesture) release(s);
            else if (ev->up == WIKI_KEY_LMB && ST(s).has_drag) {
                /* a box is the same at both types; a click is type 1's select and type 0's left_click */
                const XZ c = map_cursor(s);
                const int shift = ST(s).held[WIKI_KEY_SHIFT];
                const int click = s->feeding - ST(s).drag_t < CLICK_TIME && fabs(c.x - ST(s).drag_x0) < CLICK_BOX &&
                                  fabs(c.z - ST(s).drag_z0) < CLICK_BOX;
                if (!click) select_units(s, 0, 1);
                else {
                    click_action(s);
                    if (s->iface) select_units(s, shift, 0);
                    else left_click(s, shift);
                }
                ST(s).has_drag = 0;
            }
        }
        /* 0x4992D8: Shift found up after a placement in this hold disarms, as after a stock Shift-click */
        if (ev->up == WIKI_KEY_SHIFT) {
            if (ST(s).shift_placed) disarm(s);
            ST(s).shift_placed = 0;
        }
    }
    if (s->lay) route(s);
    ST(s).hover = hover(s);
}

/* ---- the sim ---- */

/* THE CURSOR'S SHAPE (WIKI_CURSOR_*, the game's cursor for each): the build-menu mode, else a
   selection holding a mobile unit of the player's, else none. Quick Build's ghost changes nothing
   here: it is drawn from the packet and leaves the engine's cursor as the selection has it. Off
   the map it is the arrow: the GUI shows cursornormal [INFERRED, capture C5]. With reclaim armed it
   is cursorreclamate [INFERRED: the chooser's answer in mode 12 everywhere on the map], but
   cursornormal (the engine's "nothing", 0x13) over the popup and over a feature the resolver would
   reclaim that is not of the chosen kind (tagpu_sweep_cursor). */
static int reclaim_cursor(const WIKISIM* s)
{
    const XZ c = map_cursor(s);
    const WIKIFEAT* f = tasim_feat_at(&s->sim, c.x, c.z);
    POPUP P;
    if (popup(s, &P) && on_popup(s, &P)) return WIKI_CURSOR_ARROW;
    return ST(s).kind != WIKI_KIND_ALL && f && f->reclaimable && seen(s, tasim_cell_of(f->x), tasim_cell_of(f->z)) &&
           !tasim_sweep_kind_ok((float)f->metal, (float)f->energy, (unsigned)ST(s).kind)
         ? WIKI_CURSOR_ARROW : WIKI_CURSOR_RECLAIM;
}

static int cursor_shape(const WIKISIM* s)
{
    int i;
    if (over(s) != OVER_MAP) return WIKI_CURSOR_ARROW;
    if (ST(s).rmode) return reclaim_cursor(s);
    if (ST(s).mode >= 0) return WIKI_CURSOR_BUILD;
    for (i = 0; i < s->sim.nunit; i++)
        if (s->sim.unit[i]->sel && s->sim.unit[i]->owner == s->act && tasim_mobile(&s->defs, s->sim.unit[i]->type)) return WIKI_CURSOR_MOVE;
    return WIKI_CURSOR_ARROW;
}

/* the sequence a shape shows: the build cursor is the arrow's cursornormal (tagpu_wikisim.h) */
static int cursor_seq(int shape) { return shape == WIKI_CURSOR_BUILD ? WIKI_CURSOR_ARROW : shape; }

/* THE SHAPE AFTER EVERY CHANGE, and `now`, the first tick that shows it, as the tick its animation
   began when it shows another sequence. The engine installs a cursor only when its index differs
   from the installed one (0x499254, 0x4992A9 compare main+0x2CBE first), so the arrow and the
   build cursor, both cursornormal, run on through each other. */
static void cursor_tick(WIKISIM* s, int now)
{
    const int k = cursor_shape(s);
    if (cursor_seq(k) != cursor_seq(ST(s).cursor_shape)) ST(s).cursor_since = now;
    ST(s).cursor_shape = k;
}

/* THE BOUND an index into s->in rests on: a seat of the sim's input seats, 0..nin - 1 */
static int seat_in(const WIKISIM* s, int k) { return k >= 0 && k < s->nin; }

/* a script's inputs of tick `t` are shown first by tick t, which the step's cursor_tick records; a
   tick's generated inputs come before its data inputs, and within a trip's tick a move comes
   before a press. The trips' inputs are seat 0's, which act is here; a script input acts as its
   own seat, which init and the fork held below nin. */
static void feed(WIKISIM* s, int t)
{
    s->feeding = t;
    while (s->trip_next < s->ntrip_in && s->trip_in[s->trip_next].at <= t) {
        input(s, &s->trip_in[s->trip_next++]);
        s->in[0].fed++;
    }
    while (s->next < s->nscript && s->script[s->next]->at == t) {
        const WIKIINPUT* e = s->script[s->next++];
        if (e->has & WIKI_IN_UNTIL) {
            s->waiting = e->until;
            s->wait_max = e->until_max;
            s->wait_from = s->sim.tick;
            if (e->until == WIKI_UNTIL_BUILT) s->wait_built = ++s->built_waits;
        } else if (s->sim.game && (e->has & WIKI_IN_KILL)) tasim_kill(&s->sim, &s->defs, e->kill, e->by, s->feeding);
        /* a seat's camera is recorded data the replay layer reads (tagpu_wikidata_seat_cam); the
           simulation never sees it */
        else if (e->has & WIKI_IN_CAMERA) {}
        else if (seat_in(s, e->seat)) {
            s->act = e->seat;
            input(s, e);
            s->act = 0;
            s->in[e->seat].fed++;
        }
    }
}

/* the wait's state holds: WIKI_UNTIL_IDLE, no unit of the player's holds a build or a reclaim
   order; WIKI_UNTIL_ARRIVED, none holds a move order; WIKI_UNTIL_BUILT, the demo's k-th such
   wait, k buildings of the player's have been finished in the demo */
static int holds(const WIKISIM* s, int until)
{
    int i, j;
    if (until == WIKI_UNTIL_BUILT) return s->nbuilt >= s->wait_built;
    for (i = 0; i < s->sim.nunit; i++) {
        const WIKIUNIT* u = s->sim.unit[i];
        if (u->owner != 0) continue;
        for (j = 0; j < u->norder; j++) {
            const int k = u->order[j].k;
            if (until == WIKI_UNTIL_IDLE ? k == WIKI_ORDER_BUILD || k == WIKI_ORDER_RECLAIM : k == WIKI_ORDER_MOVE)
                return 0;
        }
    }
    return 1;
}

/* the player's input stands between two ticks: the view of the tick the sim stands at shows it */
void tagpu_wikisim_input(WIKISIM* s, const WIKIINPUT* ev)
{
    if (!seat_in(s, ev->seat)) return;
    s->sim.now = s->sim.tick;
    s->act = ev->seat;
    input(s, ev);
    tasim_drop_work(&s->sim);
    cursor_tick(s, s->sim.tick);
    s->act = 0;
}

void tagpu_wikisim_step(WIKISIM* s)
{
    const int t = s->sim.tick + 1;
    int i;
    s->sim.now = t;
    if (s->waiting && holds(s, s->waiting)) s->waiting = 0;
    else if (s->waiting && t - s->wait_from > s->wait_max) s->stalled = 1;
    if (!s->waiting) feed(s, ++s->clock);
    tasim_drop_work(&s->sim);
    /* the slice: every unit's DoScriptsNow(1), before its orders and its movement (0x48ADEB) */
    if (s->sim.cob) {
        const int n = tasim_facts(&s->sim);
        tagpu_wikicob_slice(s->sim.cob, s->sim.fact, n);
        for (i = 0; i < s->sim.nunit; i++) tasim_notice_active(&s->sim, s->sim.unit[i]);
    }
    tasim_advance(&s->sim, &s->defs);
    tasim_spray_tick(&s->sim, t);
    tasim_sound_tick(&s->sim);
    /* a game's counts after the work, then on ticks 1, 30, 60, ... its economy's pass */
    if (s->sim.game) {
        tasim_econ_counts(&s->sim);
        if (t == 1 || t % TPS == 0) tasim_econ_pass(&s->sim, &s->defs);
    }
    s->sim.tick = t;
    /* a lock ends the demo on its own tick, which then holds under the entry's badge; a game ends as
       well on a pass that starved and at a kill that found no unit */
    s->done = s->clock >= s->end || s->locked != -1 || s->stalled || s->sim.starved || s->sim.bad_kill;
    if (s->lay) route(s);
    /* the step's per-seat tail: each seat's hover and cursor shape over the world the tick left */
    for (s->act = 0; s->act < s->nin; s->act++) {
        ST(s).hover = hover(s);
        cursor_tick(s, t);
    }
    s->act = 0;
}

int tagpu_wikisim_orders(const WIKISIM* s, const char* id, const WIKIORDER** o)
{
    const WIKIUNIT* u = tasim_by_id(&s->sim, id);
    if (!u) return -1;
    *o = u->order;
    return u->norder;
}

static WIKIVSITE vsite(const WIKISIM* s, int t, int ox, int oz)
{
    WIKIVSITE v;
    const XZ p = tasim_centre(&s->defs, t, ox, oz);
    memset(&v, 0, sizeof v);
    v.type = t;
    v.fx = tasim_fpx(&s->defs, t);
    v.fz = tasim_fpz(&s->defs, t);
    v.x = p.x;
    v.z = p.z;
    return v;
}

const unsigned char* tagpu_wikisim_model(const WIKISIM* s, int i, int* nprim)
{
    *nprim = 0;
    if (!s->sim.cob || i < 0 || i >= s->sim.nunit || !s->sim.unit[i]->cob) return NULL;
    return tagpu_wikicob_model(s->sim.cob, s->sim.unit[i]->cob, nprim);
}

/* what the acting seat's input shows: the ghost, the gesture's sites (into
   `site`, PLACE_MAX_SITES of room) and shape, the spacing, the cursor, the keys held, the drag, the
   armed mode, and the sweep's armed, kind and ring */
static void seat_block(WIKISIM* s, WIKIVSEAT* b, WIKIVSITE* site)
{
    /* the gesture's sites replace the cursor's single square; none (an empty ring) leaves the square standing */
    const WIKIPLACE* p = placed(s) && ST(s).place.n ? &ST(s).place : NULL;
    const WIKIHOVER* h = &ST(s).hover;
    int i, n = 0;
    memset(b, 0, sizeof *b);
    if ((b->has_ghost = !p && (h->kind == WIKI_HOVER_PLACE || h->kind == WIKI_HOVER_QUICK))) {
        b->ghost = vsite(s, h->type, h->ox, h->oz);
        b->ghost.ok = h->ok;
    }
    b->nsite = p ? p->n : 0;
    for (i = 0; i < b->nsite; i++) {
        site[i] = vsite(s, p->type, p->site[i].cx, p->site[i].cz);
        site[i].state = p->site[i].state;
        site[i].order = p->site[i].state == WIKI_SITE_PLACE ? ++n : 0;
    }
    b->site = site;
    b->shape = p ? p->kind : PLACE_NONE;
    b->spacing = ST(s).mode >= 0 ? ST(s).spacing[ST(s).mode] : -1;
    b->cursor_x = ST(s).cursor_x;
    b->cursor_z = ST(s).cursor_z;
    /* every change of the shape -- an input, a tick, the scene -- records it (cursor_tick) */
    b->cursor_shape = ST(s).cursor_shape;
    b->cursor_since = ST(s).cursor_since;
    memcpy(b->held, ST(s).held, sizeof b->held);
    if ((b->has_drag = ST(s).has_drag && ST(s).drag_active)) {
        const XZ c = map_cursor(s);
        b->drag_x0 = ST(s).drag_x0;
        b->drag_z0 = ST(s).drag_z0;
        b->drag_x1 = c.x;
        b->drag_z1 = c.z;
    }
    b->mode = ST(s).mode;
    b->rmode = ST(s).rmode;
    b->kind = ST(s).kind;
    if ((b->has_ring = ST(s).rmode && ST(s).has_rg && ST(s).rg_drag)) {
        const RING R = ring_of(s);
        b->ring_x = R.x;
        b->ring_z = R.z;
        b->ring_r = R.r;
    }
}

const WIKIVIEW* tagpu_wikisim_view(WIKISIM* s)
{
    return tagpu_wikisim_view_as(s, 0);
}

const WIKIVIEW* tagpu_wikisim_view_as(WIKISIM* s, int seat)
{
    WIKIVIEW* v = &s->view;
    WIKIVSEAT m;
    SBOX pb;
    int i, j, k, preview;
    s->act = seat_in(s, seat) ? seat : 0;
    seat_block(s, &m, s->vsite);

    v->w = s->sim.W;
    v->h = s->sim.H;
    v->surface_metal = s->sim.SM;
    v->metal = s->sim.metal;
    v->fog = s->sim.fog;
    v->nvent = s->sim.nvent;
    v->vent = s->sim.vent_centre;

    /* SMART SELECT'S PREVIEW, as the game draws it (tagpu_smartsel.c): while the seat drags a box the
       release would run, each unit is shown as the release would leave it */
    preview = box_open(s);
    if (preview) box_make(s, &pb);
    v->nunit = 0;
    if (tasim_grow(&s->sim, (void**)&s->vunit, &s->cvunit, s->sim.nunit, sizeof *s->vunit))
        for (i = 0; i < s->sim.nunit; i++) {
            const WIKIUNIT* u = s->sim.unit[i];
            WIKIVUNIT* w = &s->vunit[v->nunit++];
            w->id = u->id;
            w->type = u->type;
            w->owner = u->owner;
            w->x = u->x;
            w->z = u->z;
            w->hx = u->hx;
            w->hz = u->hz;
            w->fx = tasim_fpx(&s->defs, u->type);
            w->fz = tasim_fpz(&s->defs, u->type);
            w->selected = preview ? box_after(s, &pb, u) : u->sel;
            w->built = u->built;
            w->reclaimed = u->reclaimed;
            w->label = u->label;
            w->cant = tasim_cant_said(u);
        }
    v->unit = s->vunit;

    v->has_ghost = m.has_ghost;
    v->ghost = m.ghost;
    v->nsite = m.nsite;
    v->site = m.site;
    v->shape = m.shape;
    v->spacing = m.spacing;

    /* plans(): the viewed seat's unstarted build orders, one per site; each owned by the last unit,
       of any owner, that holds an order for it */
    v->nqueued = 0;
    for (i = 0; i < s->sim.nunit; i++) {
        const WIKIUNIT* u = s->sim.unit[i];
        if (u->owner != s->act) continue;
        for (j = 0; j < u->norder; j++) {
            const WIKIORDER* o = &u->order[j];
            const XZ c = tasim_centre(&s->defs, o->type, o->ox, o->oz);
            int q;
            if (o->k != WIKI_ORDER_BUILD || tasim_started(&s->sim, &s->defs, o)) continue;
            /* one type at one centre is one site */
            for (q = 0; q < v->nqueued; q++)
                if (s->vqueued[q].type == o->type && s->vqueued[q].x == c.x && s->vqueued[q].z == c.z) break;
            if (q < v->nqueued || !tasim_grow(&s->sim, (void**)&s->vqueued, &s->cvqueued, v->nqueued + 1, sizeof *s->vqueued)) continue;
            s->vqueued[v->nqueued] = vsite(s, o->type, o->ox, o->oz);
            for (k = 0; k < s->sim.nunit; k++) {
                int m;
                for (m = 0; m < s->sim.unit[k]->norder; m++) {
                    const WIKIORDER* r = &s->sim.unit[k]->order[m];
                    if (r->k == WIKI_ORDER_BUILD && r->type == o->type && r->ox == o->ox && r->oz == o->oz)
                        s->vqueued[v->nqueued].owner = s->sim.unit[k]->owner;
                }
            }
            v->nqueued++;
        }
    }
    v->queued = s->vqueued;

    v->nline = 0;
    for (i = 0; i < s->sim.nunit; i++) {
        const WIKIUNIT* u = s->sim.unit[i];
        double fx = u->x, fz = u->z;
        if (!u->sel || u->owner != s->act) continue;
        for (j = 0; j < u->norder; j++) {
            const WIKIORDER* o = &u->order[j];
            const WIKIUNIT* g;
            double tx, tz;
            XZ p;
            /* a guard's line goes to its unit */
            if (order_point(s, o, &p)) {
                tx = p.x;
                tz = p.z;
            } else if ((g = tasim_by_id(&s->sim, o->target))) {
                tx = g->x;
                tz = g->z;
            } else continue;
            if (!tasim_grow(&s->sim, (void**)&s->vline, &s->cvline, v->nline + 1, sizeof *s->vline)) break;
            s->vline[v->nline].from_x = fx;
            s->vline[v->nline].from_z = fz;
            s->vline[v->nline].to_x = tx;
            s->vline[v->nline].to_z = tz;
            s->vline[v->nline].kind = o->k;
            v->nline++;
            fx = tx;
            fz = tz;
        }
    }
    v->line = s->vline;

    v->cursor_x = m.cursor_x;
    v->cursor_z = m.cursor_z;
    v->cursor_shape = m.cursor_shape;
    v->cursor_since = m.cursor_since;
    memcpy(v->held, m.held, sizeof v->held);
    if ((v->has_drag = m.has_drag)) {
        v->drag_x0 = m.drag_x0;
        v->drag_z0 = m.drag_z0;
        v->drag_x1 = m.drag_x1;
        v->drag_z1 = m.drag_z1;
    }
    v->caption = s->caption;
    v->pace = s->sim.PACE;
    v->clock = s->clock;
    v->waiting = s->waiting;
    v->stalled = s->stalled;
    v->has_cob = s->sim.cob != NULL;
    v->cob_hash = s->sim.cob ? tagpu_wikicob_hash(s->sim.cob, 0xCBF29CE484222325ull) : 0;
    v->npart = s->sim.npart;
    v->part = s->sim.part;
    v->part_cut = s->sim.part_cut;
    v->nburst = s->sim.nburst;
    v->burst = s->sim.burst;
    v->has_sound = s->sim.snd_on;
    memcpy(v->snd_next, s->sim.snd_next, sizeof v->snd_next);
    v->snd_last = s->sim.snd_last;
    v->nsndq = s->sim.nsndq;
    v->sndq = s->sim.sndq;
    v->snd_total = s->sim.snd_total;
    v->nsnd = s->sim.snd_total < WIKI_SND_LOG ? s->sim.snd_total : WIKI_SND_LOG;
    for (i = 0; i < v->nsnd; i++) s->vsnd[i] = s->sim.snd[(s->sim.snd_total - v->nsnd + i) % WIKI_SND_LOG];
    v->snd = s->vsnd;
    v->mode = m.mode;
    v->nfeat = s->sim.nfeat;
    for (i = 0; i < s->sim.nfeat; i++) {
        const WIKIFEAT* f = &s->sim.feat[i];
        WIKIVFEAT* w = &s->vfeat[i];
        w->id = f->id;
        w->def = f->def;
        w->ox = f->ox;
        w->oz = f->oz;
        w->fx = f->fx;
        w->fz = f->fz;
        w->metal = f->metal;
        w->energy = f->energy;
        w->wreck = s->defs.entry->feat[f->def].object[0] != 0;
    }
    v->feat = s->vfeat;
    v->ngone = s->sim.ngone;
    v->gone = s->sim.gone;
    /* THE SWEEP as tagpu_sweep_fill publishes it (WIKIVSWEEP) */
    if ((v->rmode = ST(s).rmode)) {
        WIKIVSWEEP* w = &v->sweep;
        POPUP P;
        const int pop = popup(s, &P);
        memset(w, 0, sizeof *w);
        w->kind = ST(s).kind;
        w->hover = -1;
        w->hot = -1;
        if ((w->has_ring = ST(s).has_rg && ST(s).rg_drag)) {
            const RING R = ring_of(s);
            w->ring_x = R.x;
            w->ring_z = R.z;
            w->ring_r = R.r;
            w->ntarget = ring_targets(s, &R, w->target);
            for (i = 0; i < w->ntarget; i++) {
                const WIKIFEAT* f = &s->sim.feat[w->target[i]];
                if (f->metal > 0) w->wrecks++;
                else if (f->energy > 0) w->trees++;
                w->metal += f->metal;
                w->energy += f->energy;
            }
        }
        if (!ST(s).has_rg && over(s) == OVER_MAP && !(pop && on_popup(s, &P))) {
            const WIKIFEAT* f = takes_at_cursor(s);
            if (f) w->hover = (int)(f - s->sim.feat);
        }
        if ((w->has_popup = pop)) {
            memcpy(w->rect, P.rect, sizeof w->rect);
            memcpy(w->rows, P.rows, sizeof w->rows);
            memcpy(w->tongue, P.tongue, sizeof w->tongue);
            w->hot = on_popup(s, &P) ? popup_row(s, &P) : -1;
        }
    }
    /* the column, only with the sidebar on; the type the demo stopped on, with it or without */
    if ((v->has_side = s->lay != NULL)) side_view(s, &v->side);
    v->locked = s->locked;
    /* a game's own part; with no room for the ledgers the part says none (ledger NULL) */
    v->game = s->sim.game;
    if (s->sim.game) {
        v->nseat = s->sim.nseat;
        v->seat = s->seat;
        v->econ = s->sim.econ;
        v->econ_mode = s->sim.econ_mode;
        v->starved = s->sim.starved;
        v->bad_kill = s->sim.bad_kill;
        v->nkill = s->sim.nkill;
        v->ledger = NULL;
        if (tasim_grow(&s->sim, (void**)&s->vledger, &s->cvledger, s->sim.nunit, sizeof *s->vledger)) {
            for (i = 0; i < s->sim.nunit; i++) s->vledger[i] = s->sim.unit[i]->led;
            v->ledger = s->vledger;
        }
        /* the overlays' and sight's part: each input seat's cursor, the clicks kept oldest first,
           the deaths and the types' sight figures */
        for (k = 0; k < s->nin; k++) {
            XZ c;
            s->act = k;
            c = map_cursor(s);
            s->vcursor[k].x = c.x;
            s->vcursor[k].z = c.z;
            s->vcursor[k].on = s->in[k].moved && over(s) == OVER_MAP;
        }
        s->act = seat_in(s, seat) ? seat : 0;
        v->ncursor = s->nin;
        v->cursor = s->vcursor;
        v->nclick = s->nclicks < WIKI_CLICKS ? s->nclicks : WIKI_CLICKS;
        for (i = 0; i < v->nclick; i++) s->vclick[i] = s->clicks[(s->nclicks - v->nclick + i) % WIKI_CLICKS];
        v->click = s->vclick;
        v->ndeath = s->sim.ndeath;
        v->death = s->sim.death;
        v->ntype = s->defs.entry->ndef;
        for (i = 0; i < s->defs.entry->ndef && i < WIKI_MAX_DEFS; i++) {
            const WIKIDEF* d = &s->defs.entry->def[i];
            s->vtype[i].sight_distance = d->sight_distance;
            s->vtype[i].radar_distance = d->radar_distance;
            s->vtype[i].sonar_distance = d->sonar_distance;
            s->vtype[i].activates = d->activate_when_built != 0;
            s->vtype[i].model_height = d->model_height;
        }
        v->type = s->vtype;
    }
    /* the input seats beyond seat 0, only in a game with more than one (the hash's item 13); init
       gave vinsite PLACE_MAX_SITES sites a seat for them */
    v->nin = s->nin;
    v->viewed = s->sim.viewed;
    v->input = s->vinput;
    for (k = 1; s->sim.game && k < s->nin; k++) {
        s->act = k;
        seat_block(s, &s->vinput[k - 1], &s->vinsite[(size_t)(k - 1) * PLACE_MAX_SITES]);
    }
    s->act = 0;
    return v;
}

/* ---- the state hash, in tagpu_wikisim.h's order: the core's items through tasim_hash.h's feeders ---- */

/* one seat's input as items 4, 5 and 6 feed it (item 6 without the caption) */
static void fnv_input(uint64_t* h, const WIKISIM* s, const WIKISEATIN* q)
{
    /* the view's own rule: the gesture's sites stand in for the ghost (tagpu_wikisim_view) */
    const WIKIPLACE* p = placed_in(q) && q->place.n ? &q->place : NULL;
    const WIKIHOVER* g = &q->hover;
    const int ghost = !p && (g->kind == WIKI_HOVER_PLACE || g->kind == WIKI_HOVER_QUICK);
    int i;
    fnv_int(h, ghost);
    if (ghost) {
        const XZ c = tasim_centre(&s->defs, g->type, g->ox, g->oz);
        fnv_str(h, tasim_def(&s->defs, g->type)->name);
        fnv_double(h, c.x);
        fnv_double(h, c.z);
        fnv_int(h, g->ok ? 1 : 0);
    }

    fnv_int(h, p ? p->kind : PLACE_NONE);
    fnv_int(h, p ? p->n : 0);
    for (i = 0; p && i < p->n; i++) {
        const XZ c = site_centre(s, p->type, &p->site[i]);
        fnv_double(h, c.x);
        fnv_double(h, c.z);
        fnv_int(h, p->site[i].state);
    }

    fnv_double(h, q->cursor_x);
    fnv_double(h, q->cursor_z);
    for (i = 0; i < WIKI_NKEYS; i++) fnv_int(h, q->held[i] ? 1 : 0);
    fnv_str(h, q->mode >= 0 ? tasim_def(&s->defs, q->mode)->name : "");
    fnv_int(h, q->mode >= 0 ? q->spacing[q->mode] : -1);
    fnv_int(h, q->has_drag && q->drag_active);
    if (q->has_drag && q->drag_active) {
        fnv_double(h, q->drag_x0);
        fnv_double(h, q->drag_z0);
    }
}

/* one seat's sweep as item 11's tail feeds it: reclaim armed, its kind and its ring */
static void fnv_sweep(uint64_t* h, const WIKISEATIN* q)
{
    fnv_int(h, q->rmode);
    if (!q->rmode) return;
    fnv_int(h, q->kind);
    fnv_int(h, q->has_rg && q->rg_drag);
    if (q->has_rg && q->rg_drag) {
        const RING R = ring_in(q);
        fnv_int(h, R.x);
        fnv_int(h, R.z);
        fnv_int(h, R.r);
    }
}

uint64_t tagpu_wikisim_hash(const WIKISIM* s)
{
    uint64_t h = TASIM_FNV_BASIS;
    int i;

    fnv_int(&h, s->sim.tick);
    fnv_int(&h, s->done ? 1 : 0);
    fnv_int(&h, s->side);
    fnv_int(&h, s->iface);
    tasim_hash_map(&h, &s->sim);
    tasim_hash_units(&h, &s->sim, &s->defs);

    /* items 4 to 6, seat 0's input; item 7's column is seat 0's too, and act is 0 between calls */
    fnv_input(&h, s, &s->in[0]);
    fnv_str(&h, s->caption);

    fnv_int(&h, s->lay != NULL);
    if (s->lay) {
        WIKIVSIDE v;
        side_view(s, &v);
        fnv_int(&h, v.h);
        fnv_str(&h, s->lay->screen[v.screen].name);
        fnv_str(&h, v.unit);
        fnv_int(&h, v.page);
        fnv_int(&h, v.nstate);
        for (i = 0; i < v.nstate; i++) fnv_int(&h, v.state[i]);
        fnv_str(&h, v.under);
    }
    fnv_str(&h, s->locked >= 0 ? tasim_def(&s->defs, s->locked)->name : s->locked == WIKI_LOCK_RECLAIM ? "RECLAIM" : "");

    fnv_int(&h, s->clock);
    fnv_int(&h, s->waiting);
    fnv_int(&h, s->stalled);
    tasim_hash_cob(&h, &s->sim);
    tasim_hash_fx(&h, &s->sim, &s->defs);
    tasim_hash_feats(&h, &s->sim, &s->defs);
    fnv_sweep(&h, &s->in[0]);
    tasim_hash_econ(&h, &s->sim);
    /* 13. the input seats beyond seat 0, only in a game with more than one */
    if (s->sim.game && s->nin > 1) {
        fnv_int(&h, s->nin);
        fnv_int(&h, s->sim.viewed);
        for (i = 1; i < s->nin; i++) {
            fnv_input(&h, s, &s->in[i]);
            fnv_sweep(&h, &s->in[i]);
        }
    }
    tasim_hash_deaths(&h, &s->sim, &s->defs);
    return h;
}

/* the sight rules over a view's records (tasim_sight.c) */
static TASIM_SIGHTIN sight_in(const WIKIVIEW* v)
{
    TASIM_SIGHTIN in;
    in.w = v->w;
    in.h = v->h;
    in.game = v->game;
    in.nunit = v->nunit;
    in.unit = v->unit;
    in.ntype = v->ntype;
    in.type = v->type;
    in.ndeath = v->ndeath;
    in.death = v->death;
    return in;
}

int tagpu_wikisim_sight_lit(const WIKIVIEW* v, const WIKISIGHT* t, int seat, int g, uint8_t* out)
{
    const TASIM_SIGHTIN in = sight_in(v);
    return tasim_sight_lit(&in, t, seat, g, out);
}

void tagpu_wikisim_contacts(const WIKIVIEW* v, const uint8_t* lit, int seat, uint8_t* out)
{
    const TASIM_SIGHTIN in = sight_in(v);
    tasim_contacts(&in, lit, seat, out);
}

float tagpu_wikisim_army(const WIKISIM* s, int seat) { return tasim_army(&s->sim, &s->defs, seat); }

void tagpu_wikisim_free(WIKISIM* s)
{
    tasim_free(&s->sim);
    free((void*)s->script);
    free(s->resolved);
    free(s->bound);
    free(s->snap);
    free(s->place);
    free(s->sweep);
    free(s->snap_builders);
    free(s->vunit);
    free(s->vledger);
    free(s->vqueued);
    free(s->vline);
    free(s->vinsite);
    memset(s, 0, sizeof *s);
}

static void fill_metal(WIKISIM* s, const WIKIMETAL* m)
{
    int i, j;
    for (j = m->z > 0 ? m->z : 0; j < (s->sim.H < m->z + m->h ? s->sim.H : m->z + m->h); j++)
        for (i = m->x > 0 ? m->x : 0; i < (s->sim.W < m->x + m->w ? s->sim.W : m->x + m->w); i++) s->sim.metal[j * s->sim.W + i] = m->v;
}

static void fill_fog(WIKISIM* s, const WIKIFOG* f)
{
    int i, j;
    for (j = f->z > 0 ? f->z : 0; j < (s->sim.H < f->z + f->h ? s->sim.H : f->z + f->h); j++)
        for (i = f->x > 0 ? f->x : 0; i < (s->sim.W < f->x + f->w ? s->sim.W : f->x + f->w); i++) s->sim.fog[j * s->sim.W + i] = f->black ? 2 : 1;
}

/* the script's order: by tick, then file order */
static int by_tick(const void* a, const void* b)
{
    const WIKIINPUT* x = *(const WIKIINPUT* const*)a;
    const WIKIINPUT* y = *(const WIKIINPUT* const*)b;
    return x->at < y->at ? -1 : x->at > y->at ? 1 : x < y ? -1 : x > y;
}

static WIKIRECT scene_rect(const WIKISIM* s, int t, double x, double z)
{
    if (tasim_mobile(&s->defs, t)) return tasim_body_at_type(&s->defs, t, x, z);
    return tasim_rect_of(&s->defs, t, tasim_bound_cell(tasim_js_round(x / CELL - tasim_fpx(&s->defs, t) / 2.0)), tasim_bound_cell(tasim_js_round(z / CELL - tasim_fpz(&s->defs, t) / 2.0)));
}

/* the scene's units, merged: the entry's, then the demo's (b, or NULL) */
static int scene_n(const WIKISCENE* a, const WIKISCENE* b) { return a->nunit + (b ? b->nunit : 0); }
static const WIKISCENEUNIT* scene_unit(const WIKISCENE* a, const WIKISCENE* b, int k)
{
    return k < a->nunit ? &a->unit[k] : &b->unit[k - a->nunit];
}

/* scene unit k's body at (x, z) lies on the scene's map and overlaps no scene structure, no mobile
   scene unit before k, at the place spot[] settled for it, and no blocking feature */
static int scene_free(const WIKISIM* s, const WIKISCENE* a, const WIKISCENE* b, const double* spot, int k,
                      double x, double z)
{
    const WIKIRECT r = scene_rect(s, scene_unit(a, b, k)->def, x, z);
    int m;
    if (!(r.x0 >= 0 && r.z0 >= 0 && r.x1 <= s->sim.W * CELL && r.z1 <= s->SH * CELL)) return 0;
    for (m = 0; m < scene_n(a, b); m++) {
        const int t = scene_unit(a, b, m)->def;
        if (tasim_mobile(&s->defs, t) && m >= k) continue;
        if (tasim_hits(r, scene_rect(s, t, spot[2 * m], spot[2 * m + 1]))) return 0;
    }
    for (m = 0; m < s->sim.nfeat; m++)
        if (s->sim.feat[m].blocking && tasim_hits(r, tasim_feat_rect(&s->sim.feat[m]))) return 0;
    return 1;
}

/* A SCENE'S MOBILE UNIT STARTS CLEAR: at its authored centre, or the nearest centre a
   whole number of cells away, at most SCENE_SPREAD either way, by distance, then z, then x, whose
   body is on the map and clear of the scene's structures and of the mobile units before it, the
   entry's and the demo's together; with none, where authored. Into spot[2k], spot[2k + 1],
   before any unit enters: entering starts its script, which may read where it stands. */
#define SCENE_SPREAD 8
static void scene_spots(const WIKISIM* s, const WIKISCENE* a, const WIKISCENE* b, double* spot)
{
    const int n = scene_n(a, b);
    int k, d2, i, j;
    for (k = 0; k < n; k++) {
        spot[2 * k] = scene_unit(a, b, k)->x;
        spot[2 * k + 1] = scene_unit(a, b, k)->z;
    }
    for (k = 0; k < n; k++) {
        const double x = scene_unit(a, b, k)->x, z = scene_unit(a, b, k)->z;
        int found = 0;
        if (!tasim_mobile(&s->defs, scene_unit(a, b, k)->def)) continue;
        for (d2 = 0; d2 <= 2 * SCENE_SPREAD * SCENE_SPREAD && !found; d2++)
            for (j = -SCENE_SPREAD; j <= SCENE_SPREAD && !found; j++)
                for (i = -SCENE_SPREAD; i <= SCENE_SPREAD && !found; i++)
                    if (i * i + j * j == d2 && scene_free(s, a, b, spot, k, x + i * CELL, z + j * CELL)) {
                        spot[2 * k] = x + i * CELL;
                        spot[2 * k + 1] = z + j * CELL;
                        found = 1;
                    }
    }
}

/* A SCENE ITS TYPES DO NOT FIT IS REFUSED. A scene unit is placed by its centre, so a bound
   footprint other than the authored one can overlap a structure placed before it or leave the
   placeable interior (cells 1 to w - 2, tasim_site_ok's bound); the demo is refused for that casting
   rather than played broken. Mobile units never block. The entry's units,
   then the demo's (b, or NULL). 1, or 0 with the refusal in `err`, or -1 when memory ran out. */
static int scene_units(WIKISIM* s, const WIKISCENE* a, const WIKISCENE* b, char* err, size_t errn)
{
    const int n = scene_n(a, b);
    int i, j, k = 0;
    double* spot = (double*)malloc((size_t)(n + 1) * 2 * sizeof *spot);
    if (!spot) return -1;
    scene_spots(s, a, b, spot);
    for (i = 0; i < n; i++) {
        const WIKISCENEUNIT* d = scene_unit(a, b, i);
        WIKIUNIT* u = tasim_add(&s->sim, &s->defs, d->def, d->owner, spot[2 * i], spot[2 * i + 1], d->built, d->id, d->label, d->hx, d->hz);
        BOX fb;
        if (!u) {
            free(spot);
            return -1;
        }
        for (j = 0; j < d->nmove; j++) {
            WIKIORDER o;
            memset(&o, 0, sizeof o);
            o.k = WIKI_ORDER_MOVE;
            o.x = d->move[j].x;
            o.z = d->move[j].z;
            tasim_push_order(&s->sim, u, &o);
            if (s->sim.oom) {
                free(spot);
                return -1;
            }
        }
        if (tasim_mobile(&s->defs, u->type)) continue;
        fb = tasim_box(&s->defs, u->type, u->ox, u->oz);
        for (j = 0; j < s->sim.nunit; j++) {
            const WIKIUNIT* v = s->sim.unit[j];
            if (v != u && !tasim_mobile(&s->defs, v->type) && tasim_overlap(fb, tasim_box(&s->defs, v->type, v->ox, v->oz))) break;
        }
        for (k = 0; j == s->sim.nunit && k < s->sim.nfeat && !tasim_overlap(fb, tasim_feat_box(&s->sim.feat[k])); k++) {}
        if (!(fb.ox >= 1 && fb.oz >= 1 && fb.ox + fb.fx < s->sim.W && fb.oz + fb.fz < s->SH) || j < s->sim.nunit || k < s->sim.nfeat) {
            snprintf(err, errn, "%s's %s does not fit the scene", u->id, tasim_def(&s->defs, u->type)->name);
            free(spot);
            return 0;
        }
    }
    free(spot);
    return 1;
}

/* THE SCENE'S FEATURES: the entry's scene's, then the demo's, each its table row at its
   anchor cell, named by its id or f<k + 1>; refused when it leaves the scene's map, overlaps a
   feature before it, or takes an id given before it. 1, or 0 with the refusal in `err`, or -1 when
   memory ran out. THE BOUND: at most WIKI_FEATS_MAX, the view's and the sweep's tables; each row
   index is one the loader resolved against the entry's table, which the bound entry shares. */
static int scene_feats(WIKISIM* s, const WIKISCENE* a, const WIKISCENE* b, int kills, int game, char* err, size_t errn)
{
    const int n = a->nfeat + (b ? b->nfeat : 0);
    int k, j;
    if (n > WIKI_FEATS_MAX || kills < 0 || n + kills > WIKI_FEATS_MAX) {
        snprintf(err, errn, "the scene has more than %d features and kills", WIKI_FEATS_MAX);
        return 0;
    }
    /* room for a wreck per kill (corpse); a game's for WIKI_FEATS_MAX, which a fork's kills are held
       to as well */
    if (!(s->sim.feat = (WIKIFEAT*)calloc((size_t)(game ? WIKI_FEATS_MAX : n + kills) + 1, sizeof *s->sim.feat)) || !(s->sim.gone = (int*)calloc(2 * WIKI_FEATS_MAX, sizeof *s->sim.gone)))
        return -1;
    for (k = 0; k < n; k++) {
        const WIKISCENEFEAT* sf = k < a->nfeat ? &a->feat[k] : &b->feat[k - a->nfeat];
        const WIKIFEATDEF* d;
        WIKIFEAT* f = &s->sim.feat[k];
        if (sf->def < 0 || sf->def >= s->defs.entry->nfeat) {
            snprintf(err, errn, "feature %d of the scene names no feature of the entry", k);
            return 0;
        }
        d = &s->defs.entry->feat[sf->def];
        if (sf->id[0]) snprintf(f->id, sizeof f->id, "%s", sf->id);
        else snprintf(f->id, sizeof f->id, "f%d", k + 1);
        for (j = 0; j < k && strcmp(s->sim.feat[j].id, f->id); j++) {}
        if (j < k) {
            snprintf(err, errn, "feature %d of the scene: the id is not a new name", k);
            return 0;
        }
        f->def = sf->def;
        f->ox = sf->ox;
        f->oz = sf->oz;
        f->fx = d->fx;
        f->fz = d->fz;
        if (f->ox < 0 || f->oz < 0 || f->ox + f->fx > s->sim.W || f->oz + f->fz > s->SH) {
            snprintf(err, errn, "feature %d of the scene is not on the map", k);
            return 0;
        }
        f->x = (f->ox + f->fx / 2.0) * CELL;
        f->z = (f->oz + f->fz / 2.0) * CELL;
        f->metal = d->metal;
        f->energy = d->energy;
        f->height = d->height;
        f->blocking = d->blocking;
        f->reclaimable = d->reclaimable;
        for (j = 0; j < k && !tasim_overlap(tasim_feat_box(&s->sim.feat[j]), tasim_feat_box(f)); j++) {}
        if (j < k) {
            snprintf(err, errn, "feature %d of the scene overlaps another feature", k);
            return 0;
        }
    }
    s->sim.nfeat = n;
    return 1;
}

/* the scene gives the player a mobile builder: a builder, without the selection test, over
   the types the sim plays */
static int scene_builder(const WIKIENTRY* e, const WIKISCENE* sc)
{
    int i;
    for (i = 0; sc && i < sc->nunit; i++) {
        const WIKIDEF* t = &e->def[sc->unit[i].def];
        if (sc->unit[i].owner == 0 && t->max_velocity > 0 && t->worker_time > 0) return 1;
    }
    return 0;
}

/* the bound entry, its types and, in a game, its features table with the casts' wrecks */
struct WIKISIMBOUND {
    WIKIENTRY   e;
    WIKIDEF     def[WIKI_MAX_DEFS];
    WIKIFEATDEF feat[WIKI_FEAT_DEFS];
};

/* THE BOUND ENTRY, into s->bound and s->unbound (tagpu_wikisim.h says what it
   is). A game entry's rival type binds to `rk`, the rival casting, as the player's to `k`, and keeps
   its own definition, not unbound, when `rk` is NULL; in a game (`game`) each bound type takes its
   cast's wreck, put over the features table's row of its name or appended to it. THE BOUND on every
   index: the entry holds at most WIKI_MAX_DEFS types (the loader), each cast is checked against
   WIKI_NCAST before it indexes the casting, the casting's footprints and G rows were held to
   WIKI_FP_MAX by its reader, and a wreck past WIKI_FEAT_DEFS rows refuses the sim before it is
   written. `sight` is the layout's sight table (NULL without a layout), which a players entry's
   game binds a cast over. 1, or 0 with the refusal in `err` (-1 when memory ran out), and s->entry
   is the bound entry once it is 1. */
static int bind(WIKISIM* s, const WIKIENTRY* e, const WIKICASTING* k, const WIKICASTING* rk, int game,
                const WIKISIGHT* sight, char* err, size_t errn)
{
    struct WIKISIMBOUND* B;
    unsigned seen[2] = { 0, 0 };
    int i, j;
    if (e->ndef < 0 || e->ndef > WIKI_MAX_DEFS || e->nfeat < 0 || e->nfeat > WIKI_FEAT_DEFS) {
        snprintf(err, errn, "wiki sim: the entry has %d types and %d features", e->ndef, e->nfeat);
        return 0;
    }
    for (i = 0; i < e->ndef; i++) {
        const int c = e->def[i].cast, r = e->def[i].rival != 0;
        if (c < 0 || c >= WIKI_NCAST) {
            snprintf(err, errn, "unit %s names no cast", e->def[i].name);
            return 0;
        }
        if ((seen[r] >> c) & 1) {
            snprintf(err, errn, "two %sunits name the cast %s", r ? "rival " : "", tagpu_wikidata_cast_name(c));
            return 0;
        }
        seen[r] |= 1u << c;
    }
    if (!(B = (struct WIKISIMBOUND*)calloc(1, sizeof *B))) return -1;
    s->bound = B;
    B->e = *e;
    B->e.def = B->def;
    if (game) {
        if (e->nfeat) memcpy(B->feat, e->feat, (size_t)e->nfeat * sizeof *B->feat);
        B->e.feat = B->feat;
    }
    for (i = 0; i < e->ndef; i++) {
        const WIKIDEF* a = &e->def[i];
        const WIKICASTING* kc = a->rival ? rk : k;
        const WIKICASTDEF* c = kc ? &kc->cast[a->cast] : NULL;
        WIKIDEF* d = &B->def[i];
        /* a game's economy reads the cast's economy figures, so a game leaves a cast whose figures
           are outside the economy's bounds unbound; a page entry reads none of them. A players
           entry's game leaves one unbound too when it is below THE SIGHT FLOOR or its radius index
           is one the layout's table does not store (tagpu_wikidata_sight_ok), so no type it plays
           makes the stamp's out-of-bounds index 0 or reads a table the layout does not hold */
        if (!c || !c->bound || (game && !tagpu_wikidata_cast_economy(c))
            || (game && e->players && !tagpu_wikidata_sight_ok(sight, c->sight_distance))) {
            *d = *a;
            s->unbound[i] = c != NULL;
            continue;
        }
        memset(d, 0, sizeof *d);
        d->rival = a->rival;
        d->corpse = -1;
        d->build_cost_metal = c->build_cost_metal;
        d->build_cost_energy = c->build_cost_energy;
        d->metal_make = c->metal_make;
        d->metal_storage = c->metal_storage;
        d->energy_storage = c->energy_storage;
        d->energy_use = c->energy_use;
        if (game && c->has_corpse) {
            for (j = 0; j < B->e.nfeat && strcmp(B->feat[j].name, c->corpse.name); j++) {}
            if (j == WIKI_FEAT_DEFS) {
                snprintf(err, errn, "the casting's corpses overflow the features table");
                return 0;
            }
            B->feat[j] = c->corpse;
            if (j == B->e.nfeat) B->e.nfeat++;
            d->corpse = j;
        }
        snprintf(d->name, sizeof d->name, "%s", c->type);
        d->title = c->title;
        d->cast = a->cast;
        d->fx = c->fx;
        d->fz = c->fz;
        d->build_time = c->build_time;
        d->worker_time = c->worker_time;
        d->build_distance = c->build_distance;
        d->max_velocity = c->max_velocity;
        d->extracts = c->extracts;
        d->energy_make = c->energy_make;
        d->vent = c->vent;
        memcpy(d->g, c->g, sizeof d->g);
        d->canstop = c->canstop;
        d->canreclamate = c->canreclamate;
        d->armed = c->armed;
        d->activate_when_built = c->activate_when_built;
        d->sight_distance = c->sight_distance;
        d->radar_distance = c->radar_distance;
        d->sonar_distance = c->sonar_distance;
        d->model_height = c->model_height;
        for (j = 0; j < e->ndef; j++)
            if (!e->def[j].rival == !a->rival && ((c->builds >> e->def[j].cast) & 1)) d->builds |= (uint64_t)1 << j;
    }
    for (i = 0; i < e->ndef; i++)
        for (j = 0; j < i; j++)
            if (!strcmp(B->def[i].name, B->def[j].name)) {
                snprintf(err, errn, "the casting binds two units to one type");
                return 0;
            }
    s->defs.entry = &B->e;
    return 1;
}

/* the first scene unit, in creation order, of a cast the casting leaves unbound: decision 12 stops
   the demo on tick 0 under the entry's badge, naming its type; -1 for none */
static int unbound_in_scene(const WIKISIM* s, const WIKISCENE* a, const WIKISCENE* b)
{
    int i;
    for (i = 0; i < a->nunit; i++)
        if (s->unbound[a->unit[i].def]) return a->unit[i].def;
    for (i = 0; b && i < b->nunit; i++)
        if (s->unbound[b->unit[i].def]) return b->unit[i].def;
    return -1;
}

/* THE RESOLVED SCRIPT: the demo's inputs copied into the sim's own array with
   each action turned into its button at s->iface, then ordered by tick, file order breaking ties.
   tagpu_wikidata_buttons has held the copy to its data rule; s->script points into it. 0 when
   memory ran out. */
static int resolve(WIKISIM* s, const WIKIDEMO* d)
{
    int k;
    if (!(s->resolved = (WIKIINPUT*)malloc(((size_t)d->ninput + 1) * sizeof *s->resolved))
        || !(s->script = (const WIKIINPUT**)malloc(((size_t)d->ninput + 1) * sizeof *s->script)))
        return 0;
    for (k = 0; k < d->ninput; k++) {
        s->resolved[k] = d->input[k];
        s->resolved[k].down = tagpu_wikidata_button(d->input[k].down, s->iface);
        s->resolved[k].up = tagpu_wikidata_button(d->input[k].up, s->iface);
        s->script[k] = &s->resolved[k];
    }
    qsort((void*)s->script, (size_t)d->ninput, sizeof *s->script, by_tick);
    s->nscript = d->ninput;
    return 1;
}

/* THE INPUT SEATS of the inputs `in`: 1 + the highest seat they name (a kill
   names none, and a camera input acts on no input state), at least `seats`; -1 when an input names
   a seat outside 0..WIKI_SEATS - 1, which the loader refuses (THE BOUND every index into WIKISIM.in
   rests on) */
static int input_seats(const WIKIINPUT* in, int n, int seats)
{
    int i;
    for (i = 0; i < n && seats > 0; i++) {
        if (in[i].has & (WIKI_IN_KILL | WIKI_IN_CAMERA)) continue;
        if (in[i].seat < 0 || in[i].seat >= WIKI_SEATS) return -1;
        if (in[i].seat + 1 > seats) seats = in[i].seat + 1;
    }
    return seats;
}

int tagpu_wikisim_init(WIKISIM* s, const WIKIENTRY* e, const WIKIDEMO* d, int scripted, const WIKILAYOUT* lay,
                       const WIKISIMCTX* ctx, char* err, size_t errn)
{
    /* the scene the demo plays on: `on` is an index tagpu_wikidata_entry bounded by nscene */
    const WIKISCENE* a = &e->scenes[d ? d->on : 0];
    const WIKISCENE* b = d ? &d->scene : NULL;
    const WIKISCENE* sel = b && b->has_selected ? b : a->has_selected ? a : NULL;
    const int game = scripted == WIKI_PLAY_GAME || scripted == WIKI_PLAY_GAME_STALL;
    WIKIDEMO gd;
    size_t cells;
    int i, k, r, kills = 0;
    memset(s, 0, sizeof *s);
    /* the core tells the wiki of its units' lives from the first unit on (unit_hook) */
    s->sim.hook = unit_hook;
    s->sim.hook_ctx = s;
    /* a game entry plays only as a game and a game only from a game entry's demo, so no page demo
       reaches a branch of the game's */
    if (game != (e->frame == WIKI_FRAME_GAME)) {
        snprintf(err, errn, "%s", game ? "the entry is not a game entry: its demos play as demos"
                                       : "a game entry's demos play as games");
        return 0;
    }
    if (game && !(d && d->has_game)) {
        snprintf(err, errn, "a game plays a demo's game script");
        return 0;
    }
    /* THE INPUT SEATS: a takeover entry's game every seat of its scene, since Try it may take over
       any of them; any other game's its script's and its fork parts', each part's inputs and the
       seat it is played as; one for any other sim */
    s->nin = 1;
    if (game && e->takeover) s->nin = a->nseat;
    else if (game) {
        s->nin = input_seats(d->game.input, d->game.ninput, 1);
        for (i = 0; i < d->nfork; i++) {
            s->nin = input_seats(d->fork[i].input, d->fork[i].ninput, s->nin);
            if (s->nin >= 0 && d->fork[i].seat + 1 > s->nin) s->nin = d->fork[i].seat < WIKI_SEATS ? d->fork[i].seat + 1 : -1;
        }
    }
    if (game) {
        if (s->nin < 1 || s->nin > WIKI_SEATS) {
            snprintf(err, errn, "demo %s: an input names a seat outside 0..%d", d->id ? d->id : "?", WIKI_SEATS - 1);
            s->nin = 0;
            return 0;
        }
    }
    /* A GAME plays the demo's game script: its inputs, each with its
       seat, its end and its sidebar. `gd` lives only through init: resolve copies the inputs, and
       nothing below keeps `d`. */
    if (game) {
        gd = *d;
        gd.ninput = d->game.ninput;
        gd.input = d->game.input;
        gd.has_end = 1;
        gd.end = d->game.end;
        gd.has_sidebar = d->game.has_sidebar;
        gd.sidebar = d->game.sidebar;
        d = &gd;
        for (i = 0; i < d->ninput; i++) kills += (d->input[i].has & WIKI_IN_KILL) != 0;
    }
    /* a layout is checked whole before any sim reads it; every index
       read out of it below is then in range */
    if (lay && !tagpu_wikilayout_check(lay, err, errn)) return 0;
    /* THE CONTEXT, refused: an Interface Type other than 0 or 1
       (the DLL maps the engine's int to these two before it starts a demo), and with a layout a
       side that is not one of its sides, which every read of lay->side[s->side] rests on */
    if (!ctx) ctx = &CTX_NONE;
    if (ctx->iface != 0 && ctx->iface != 1) {
        snprintf(err, errn, "the interface type %d is not 0 or 1", ctx->iface);
        return 0;
    }
    if (lay && (ctx->side < 0 || ctx->side >= lay->nside)) {
        snprintf(err, errn, "side %d is not one of the layout's sides", ctx->side);
        return 0;
    }
    s->iface = ctx->iface;
    s->defs.entry = e;
    if (ctx->cast && (r = bind(s, e, ctx->cast, ctx->rival, game, lay ? &lay->sight : NULL, err, errn)) <= 0) {
        if (r < 0) goto oom;
        tagpu_wikisim_free(s);
        return 0;
    }
    /* THE SIGHT TABLE a players game stamps with: a type of the bound entry whose radius index the
       layout's table does not store refuses the game -- an entry's own type, since bind left a
       cast of one unbound */
    if (game && e->players && lay)
        for (i = 0; i < s->defs.entry->ndef; i++) {
            const WIKIDEF* t = &s->defs.entry->def[i];
            if (tagpu_wikidata_sight_ok(&lay->sight, t->sight_distance)) continue;
            snprintf(err, errn, "unit %s: a players entry's type of sightDistance %d reaches sight table %d, which the layout "
                     "does not store", t->name, t->sight_distance, tagpu_wikidata_sight_index(&lay->sight, t->sight_distance));
            goto refused;
        }
    /* THE SIDEBAR, on or off for the sim's whole life: a demo shows it when its `sidebar` says so,
       by default when the scene gives the player a mobile builder; Try it shows it whenever the
       scene does, whatever the demo said */
    s->lay = lay && (scripted && d && d->has_sidebar ? d->sidebar : scene_builder(s->defs.entry, a) || scene_builder(s->defs.entry, b))
           ? lay : NULL;
    /* THE COLUMN IS SEAT 0'S (WIKISIM.act): a game with the sidebar on gives no other seat an input */
    if (s->lay && s->nin > 1) {
        snprintf(err, errn, "demo %s: the column is seat 0's, so a game with the sidebar gives no other seat an input",
                 d && d->id ? d->id : "?");
        goto refused;
    }
    s->side = s->lay ? ctx->side : -1;
    s->dz = game && s->lay ? -WIKI_FRAME_BAR : 0;
    s->trips = scripted && s->lay;
    /* a type's pages are the ones of the side the sim plays: a type is found by (name, side) */
    for (i = 0; i < e->ndef; i++) {
        s->ltype[i] = -1;
        for (k = 0; s->lay && k < s->lay->ntype; k++)
            if (s->lay->type[k].side == s->side && !strcmp(s->lay->type[k].name, s->defs.entry->def[i].name)) s->ltype[i] = k;
    }
    s->cap = -1;
    s->locked = -1;
    /* THE MAP (tagpu_wiki_map_rows): the checked layout's height is its column's rows, at most
       WIKI_SIDE_ROWS, so H is at most 48, the rows every stage description's ground holds
       (tools/wiki/stagemap.py GROUND_ROWS) and within WIKI_MAP_MAX. The scene's content is checked
       against the scene's own rows (SH), so it is the same scene in every context; the rules of play
       read H. */
    s->sim.W = a->w;
    s->SH = a->h;
    s->sim.H = tagpu_wiki_map_rows(a->h, s->lay ? s->lay->height : 0);
    cells = (size_t)s->sim.W * s->sim.H;
    s->sim.SM = a->surface_metal;
    s->sim.PACE = e->pace;
    for (k = 0; k < WIKI_SEATS; k++) s->in[k].mode = -1;
    s->end = scripted && d && d->has_end ? d->end : INFINITY;
    s->demo_id = d ? d->id : NULL;
    s->sim.next_id = 1;
    if (!tasim_map_alloc(&s->sim)
        || !(s->snap = (SNAP_SCRATCH*)malloc(sizeof *s->snap)) || !(s->place = (PLACE_SCRATCH*)malloc(sizeof *s->place))
        || !(s->sweep = (SWEEP_SCRATCH*)malloc(sizeof *s->sweep))
        || !(s->snap_builders = (uint16_t*)malloc(SNAP_UNITS_MAX * sizeof *s->snap_builders)))
        goto oom;
    for (i = 0; i < (int)cells; i++) s->sim.metal[i] = s->sim.SM;
    for (i = 0; i < a->nmetal; i++) fill_metal(s, &a->metal[i]);
    for (i = 0; b && i < b->nmetal; i++) fill_metal(s, &b->metal[i]);
    for (i = 0; i < a->nfog; i++) fill_fog(s, &a->fog[i]);
    for (i = 0; b && i < b->nfog; i++) fill_fog(s, &b->fog[i]);
    rich_sums(s);
    s->sim.nvent = a->nvent + (b ? b->nvent : 0);
    if (!(s->sim.vent = (PlaceCell*)calloc((size_t)s->sim.nvent + 1, sizeof *s->sim.vent))
        || !(s->sim.vent_centre = (WIKIPOINT*)calloc((size_t)s->sim.nvent + 1, sizeof *s->sim.vent_centre)))
        goto oom;
    for (i = 0; i < s->sim.nvent; i++) {
        const WIKIPOINT* p = i < a->nvent ? &a->vent[i] : &b->vent[i - a->nvent];
        const int cx = tasim_cell_of(p->x), cz = tasim_cell_of(p->z);
        s->sim.vent[i].cx = (int16_t)(cx < -32768 ? -32768 : cx > 32767 ? 32767 : cx);
        s->sim.vent[i].cz = (int16_t)(cz < -32768 ? -32768 : cz > 32767 ? 32767 : cz);
        s->sim.vent_centre[i].x = (cx + 0.5) * CELL;
        s->sim.vent_centre[i].z = (cz + 0.5) * CELL;
    }
    /* THE UNITS' SCRIPTS, the host made before any unit so each scene unit's spawn reaches it: each
       of the sim's types (the bound ones, with a casting) asked of the context's source by name */
    if (ctx->cob) {
        WIKICOBTYPE types[WIKI_MAX_DEFS];
        memset(types, 0, sizeof types);
        for (i = 0; i < s->defs.entry->ndef && i < WIKI_MAX_DEFS; i++)
            if (!ctx->cob->type(ctx->cob->ctx, s->defs.entry->def[i].name, &types[i])) memset(&types[i], 0, sizeof types[i]);
        if (!(s->sim.cob = tagpu_wikicob_new(s->defs.entry->ndef, types, 1, err, errn))) goto refused;
        if (!(s->sim.part = (WIKIVPART*)calloc(WIKI_SPRAY_PARTS, sizeof *s->sim.part)) ||
            !(s->sim.burst = (WIKISPRAY*)calloc(WIKI_SPRAY_BURSTS, sizeof *s->sim.burst)))
            goto oom;
    }
    /* THE UNITS' SOUNDS, before any unit so a scene unit's spawn can say its activation: each type's
       category and counts from the context's source by name; a count below 0 is none */
    if (ctx->snd) {
        /* a demo is a scene of a game under way: its last reply is a gap past, so the first one has
           sound (the engine's level start zeroes it, 0x47EE30, which would silence every demo's
           first second) */
        s->sim.snd_on = 1;
        s->sim.snd_last = -WIKI_SND_GAP;
        for (i = 0; i < s->defs.entry->ndef && i < WIKI_MAX_DEFS; i++) {
            WIKISNDTYPE t;
            memset(&t, 0, sizeof t);
            if (!ctx->snd->type(ctx->snd->ctx, s->defs.entry->def[i].name, &t)) {
                memset(&t, 0, sizeof t);
                t.cat = -1;
            }
            s->sim.snd_cat[i] = t.cat;
            for (k = 0; k < WIKI_SND_KINDS; k++) s->sim.snd_count[i][k] = t.count[k] > 0 ? t.count[k] : 0;
        }
    }
    /* the scene's units say nothing as it is laid out: an engine level's units are there before
       its first second, which has no reply with sound (the queue's last time starts at 0) */
    /* the sweep's kind the scene starts with: the demo's, else the entry's scene's, else ALL */
    for (k = 0; k < WIKI_SEATS; k++) s->in[k].kind = b && b->has_kind ? b->kind : a->has_kind ? a->kind : WIKI_KIND_ALL;
    if ((r = scene_feats(s, a, b, kills, game, err, errn)) < 0) goto oom;
    if (!r) goto refused;
    s->sim.snd_quiet = 1;
    r = scene_units(s, a, b, err, errn);
    s->sim.snd_quiet = 0;
    if (r < 0) goto oom;
    if (!r) goto refused;
    /* the orders the scene gave its units, every serial up to here, say no ok */
    s->sim.scene_serial = s->sim.next_serial;
    /* THE SCENE'S SELECTION is of the input seats' units alone: a deselect and a release
       clear only the acting seat's units (deselect, tagpu_wikisim_release), so a selected unit of a
       seat with no input state would stay selected for the whole simulation */
    for (i = 0; sel && i < sel->nselected; i++) {
        WIKIUNIT* u = tasim_by_id(&s->sim, sel->selected[i]);
        if (!u) {
            snprintf(err, errn, "wiki sim: the scene selects %s, which it does not have", sel->selected[i]);
            goto refused;
        }
        if (u->owner < 0 || u->owner >= s->nin) {
            if (sel == b)
                snprintf(err, errn, "entry %s: demo %s's scene selects %s of seat %d, which takes no input (seats 0..%d do)",
                         e->id ? e->id : "?", d && d->id ? d->id : "?", sel->selected[i], u->owner, s->nin - 1);
            else
                snprintf(err, errn, "entry %s: the scene %s selects %s of seat %d, which takes no input (seats 0..%d do)",
                         e->id ? e->id : "?", a->name ? a->name : "?", sel->selected[i], u->owner, s->nin - 1);
            goto refused;
        }
        u->sel = 1;
    }
    /* every seat's cursor starts where the scene puts it */
    for (k = 0; k < WIKI_SEATS; k++)
        if (b && b->has_cursor) { s->in[k].cursor_x = b->cursor.x; s->in[k].cursor_z = b->cursor.z; }
        else if (a->has_cursor) { s->in[k].cursor_x = a->cursor.x; s->in[k].cursor_z = a->cursor.z; }
    if (scripted && d) {
        /* the wait's data rule beyond the loader's: no other input shares its tick */
        for (i = 0; i < d->ninput; i++) {
            if (!(d->input[i].has & WIKI_IN_UNTIL)) continue;
            for (k = 0; k < d->ninput; k++)
                if (k != i && d->input[k].at == d->input[i].at) {
                    snprintf(err, errn, "demo %s: the wait at tick %.17g shares its tick with another input",
                             d->id ? d->id : "?", d->input[i].at);
                    goto refused;
                }
        }
        if (!tagpu_wikidata_buttons(d, s->iface, NULL, err, errn)) goto refused;
        if (!resolve(s, d)) goto oom;
        if (s->trips && !tagpu_wikidata_trips(d, s->iface, err, errn)) goto refused;
    }
    /* THE GAME'S SEATS, the scene's, with their economy as the level starts it: stored the seat's
       settings (0x465EF5..0x465F1A), the base storage the same (0x496F64..0x496F97 floor it at 200,
       which the loader holds every setting to), the storage and the rates 0 until the first pass
       (0x46478F, 0x464795) */
    if ((s->sim.game = game)) {
        s->sim.econ_mode = scripted == WIKI_PLAY_GAME_STALL ? WIKI_ECON_STALL : WIKI_ECON_REFUSE;
        s->sim.nseat = a->nseat < 0 ? 0 : a->nseat > WIKI_SEATS ? WIKI_SEATS : a->nseat;
        for (i = 0; i < s->sim.nseat; i++) {
            s->seat[i] = a->seat[i];
            s->sim.econ[i].m = s->sim.econ[i].bm = a->seat[i].metal;
            s->sim.econ[i].e = s->sim.econ[i].be = a->seat[i].energy;
        }
    }
    if (s->lay) route(s);
    if ((k = unbound_in_scene(s, a, b)) >= 0) lock(s, k);
    /* a game's seats counted as the scene stands, then again after the script's tick 0, which may kill */
    if (s->sim.game) tasim_econ_counts(&s->sim);
    feed(s, 0);
    if (s->sim.game) tasim_econ_counts(&s->sim);
    s->done = s->locked != -1 || s->sim.bad_kill;
    for (s->act = 0; s->act < s->nin; s->act++) {
        ST(s).hover = hover(s);
        ST(s).cursor_shape = cursor_shape(s);
        ST(s).cursor_since = 0;
    }
    s->act = 0;
    /* the view's room for seats 1..nin - 1's gesture sites */
    if (s->nin > 1 && !(s->vinsite = (WIKIVSITE*)calloc((size_t)(s->nin - 1) * PLACE_MAX_SITES, sizeof *s->vinsite))) goto oom;
    if (s->sim.oom) goto oom;
    return 1;
oom:
    snprintf(err, errn, "wiki sim: out of memory");
refused:
    tagpu_wikisim_free(s);
    return 0;
}

/* THE RELEASE: what the game's rebuild leaves of a seat's input after Back to
   now and in a fork, MEASURED (wiki-replay m0-facts.md, 2026-11-01: a fork taken over at 1201 and a
   return to now, each from the commander selected and a building armed, came up with no unit
   selected, main+0x2CC3 back to 1 and the side's MAIN2 shown). The seat's held keys and buttons, a
   drag and a placement or reclaim gesture are let go without acting [INFERRED: they are the
   hardware's, which no recording carries]; not an input with `up`, since a release acts (a box
   select, a placement) and would act on the player's behalf. The seat's selection empties and its
   armed building or reclaim goes; its spacing and the sweep's kind, settings rather than what the
   measurement read, stay. Every other seat's input is untouched.

   Seat 0's release also lets go of the column's gadget capture, routes the column to MAIN2, and
   drops every generated input not yet fed: the rest of a build or reclaim trip the release cuts off
   (a live entry has no pick). The column, its capture and its trips are seat 0's (THE COLUMN IS
   SEAT 0'S, WIKISIM.act), so another seat's release has none of them to drop. The trip was planned
   from the selection the release empties, so what is left of it would press the column MAIN2 now
   shows; dropped, the release costs the game at most the one order in hand, a trip it cuts off or
   a building or reclaim armed and not yet used, as a player whose click is cut off loses their
   selection and the half-made order with it. This is the one place a timeline's trips are
   dropped: the fork drops them by calling this. A data input is never dropped, and THE LIVE DATA
   RULE (tagpu_wikidata.c live_orders) puts the select of a build's builder and of a reclaim's
   reclaimer on the order's own tick and seat, which a release, between two ticks, cannot split, and
   keeps out of a live entry the pick, whose popup a release closes. */
void tagpu_wikisim_release(WIKISIM* s, int seat)
{
    int k;
    if (!seat_in(s, seat)) return;
    s->act = seat;
    if (seat == 0) {
        s->trip_next = s->ntrip_in;
        s->cap = -1;
    }
    memset(ST(s).held, 0, sizeof ST(s).held);
    for (k = 0; k < WIKI_NKEYS; k++) ST(s).down_on[k] = OVER_NONE;
    ST(s).has_drag = ST(s).drag_active = 0;
    ST(s).has_gesture = 0;
    ST(s).place.kind = PLACE_NONE;
    ST(s).place.n = 0;
    ST(s).shift_placed = 0;
    ST(s).has_rg = ST(s).rg_drag = 0;
    deselect(s);
    ST(s).mode = -1;
    ST(s).rmode = 0;
    if (s->lay && seat == 0) route(s);
    ST(s).hover = hover(s);
    cursor_tick(s, s->sim.tick);
    s->act = 0;
}

/* THE FORK; the contract and THE ORDERING are tagpu_wikisim.h's. Every refusal
   comes before the first write, so a refused fork leaves the sim as it was. The script's inputs
   not yet fed are split: the other seats' carried, the taken seat's and every kill dropped. The
   release (above) lets go of the taken seat alone, and with seat 0 drops the trips' recorded
   future; the new script, the carried inputs and the part merged by tick, replaces the script's,
   and the release leaves the taken seat as the game's takeover does: an authored part begins with
   the selection it needs, on the tick of each build or reclaim it makes (THE LIVE DATA RULE). With
   seat 0 and a script of seat 0 alone nothing is carried, and the fork is the part alone. */
int tagpu_wikisim_fork(WIKISIM* s, int R, int seat, const WIKIINPUT* in, int n, int econ_mode, char* err, size_t errn)
{
    const char* id = s->demo_id ? s->demo_id : "?";
    WIKIINPUT* resolved;
    const WIKIINPUT** script;
    WIKIDEMO d;
    int held[2 * WIKI_SEATS];
    int k, c, kills = 0, carried = 0;
    if (!s->sim.game || s->sim.tick != R - 1) {
        snprintf(err, errn, "demo %s: the fork at tick %d: the game stands at tick %d", id, R, s->sim.tick);
        return 0;
    }
    if (s->locked != -1 || s->sim.starved || s->sim.bad_kill) {
        snprintf(err, errn, "demo %s: the fork at tick %d: the game has stopped", id, R);
        return 0;
    }
    if (econ_mode != WIKI_ECON_REFUSE && econ_mode != WIKI_ECON_STALL) {
        snprintf(err, errn, "demo %s: the fork at tick %d: the economy's mode %d is not refuse or stall", id, R, econ_mode);
        return 0;
    }
    if (!seat_in(s, seat)) {
        snprintf(err, errn, "demo %s: the fork at tick %d: seat %d is not one of the game's %d input seats", id, R, seat, s->nin);
        return 0;
    }
    if (n < 0 || (n > 0 && !in)) {
        snprintf(err, errn, "demo %s: the fork at tick %d: the part's inputs are not a list", id, R);
        return 0;
    }
    for (k = 0; k < n; k++) {
        if (!(in[k].at >= R)) {
            snprintf(err, errn, "demo %s: the fork at tick %d: an input of the part is before it", id, R);
            return 0;
        }
        if (in[k].has & (WIKI_IN_CAPTION | WIKI_IN_UNTIL)) {
            snprintf(err, errn, "demo %s: the fork at tick %d: a game input is a caption or a wait", id, R);
            return 0;
        }
        if (in[k].has & WIKI_IN_KILL) kills++;
        else if (!seat_in(s, in[k].seat)) {
            snprintf(err, errn, "demo %s: the fork at tick %d: an input of the part is of seat %d, no input seat of the game", id, R,
                     in[k].seat);
            return 0;
        }
    }
    /* THE BOUND the wrecks' table rests on (corpse): every wreck the part can make still fits; a
       carried input carries no kill */
    if (s->sim.nfeat + s->sim.ngone + kills > WIKI_FEATS_MAX) {
        snprintf(err, errn, "demo %s: the fork at tick %d: the features and the kills pass %d", id, R, WIKI_FEATS_MAX);
        return 0;
    }
    /* the recorded future split: every other seat's input not yet fed carried, in script order */
    for (k = s->next; k < s->nscript; k++)
        carried += s->script[k]->at >= R && !(s->script[k]->has & WIKI_IN_KILL) && s->script[k]->seat != seat;
    /* THE LIFETIME: the carried inputs and the part copied into the sim's own block, as resolve()
       copies a demo's, the carried first: by tick, then place in the block, they are merged with the
       carried first on a tie and each in its own order */
    if (!(resolved = (WIKIINPUT*)malloc(((size_t)carried + n + 1) * sizeof *resolved))) goto oom;
    if (!(script = (const WIKIINPUT**)malloc(((size_t)carried + n + 1) * sizeof *script))) {
        free(resolved);
        goto oom;
    }
    for (k = s->next, c = 0; k < s->nscript; k++)
        if (s->script[k]->at >= R && !(s->script[k]->has & WIKI_IN_KILL) && s->script[k]->seat != seat) resolved[c++] = *s->script[k];
    if (n) memcpy(resolved + carried, in, (size_t)n * sizeof *resolved);
    /* each seat's hand: the taken seat's from nothing, every other's as it holds at R - 1 */
    memset(held, 0, sizeof held);
    for (k = 0; k < s->nin; k++)
        if (k != seat) {
            held[2 * k] = s->in[k].held[WIKI_KEY_LMB];
            held[2 * k + 1] = s->in[k].held[WIKI_KEY_RMB];
        }
    memset(&d, 0, sizeof d);
    d.id = s->demo_id;
    d.ninput = carried + n;
    d.input = resolved;
    d.has_end = 1;
    d.end = s->end;
    if (!tagpu_wikidata_buttons(&d, s->iface, held, err, errn) || (s->trips && !tagpu_wikidata_trips(&d, s->iface, err, errn))) {
        free(resolved);
        free((void*)script);
        return 0;
    }
    for (k = 0; k < carried + n; k++) {
        resolved[k].down = tagpu_wikidata_button(resolved[k].down, s->iface);
        resolved[k].up = tagpu_wikidata_button(resolved[k].up, s->iface);
        script[k] = &resolved[k];
    }
    qsort((void*)script, (size_t)(carried + n), sizeof *script, by_tick);
    /* the release lets go of the taken seat, and with seat 0 drops the trips' inputs not yet fed with
       the selection they were planned from */
    tagpu_wikisim_release(s, seat);
    free(s->resolved);
    free((void*)s->script);
    s->resolved = resolved;
    s->script = script;
    s->nscript = carried + n;
    s->next = 0;
    s->sim.econ_mode = econ_mode;
    tasim_set_viewed(&s->sim, seat);
    s->done = s->clock >= s->end || s->locked != -1 || s->stalled || s->sim.starved || s->sim.bad_kill;
    return 1;
oom:
    snprintf(err, errn, "wiki sim: out of memory");
    return 0;
}
