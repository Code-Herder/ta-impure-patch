/* wikilaycheck.c -- tagpu_wikilay's ops for a page the mockup dumped, as JSON on stdout; or the
   layout's load-time check over every pack's castings.

     wikilaycheck <art/hud dir> <art/wiki dir> <wikipak.bin> <state.json>
     wikilaycheck --check <art/hud dir> <art/wiki dir> <wikipak.bin> [side.json ...]

   --check runs tagpu_wikilay_check as the game's load does, in the game's faces at their own sizes
   (no browser fallback), with every casting of each side.json given besides the entries' own names
   and the worst castings: exit 0 when the page builds whole and every caption shows whole in its
   strip, 1 with the first failure.

   The data and the layout's numbers are read out of the archive the DLL embeds (tools/hudpak.py
   --set wiki), the kit from art/wiki/kit/ (not packed yet), the text styles and faces from art/hud/
   as tagpu_hudart.c opens them, and each kit part's face lightness from its decoded PNG. The state
   is the mockup's page (wikilaycheck.py COLLECT); its `fallback` gives the browser's advance, in em,
   of each code point the HUD faces lack, by style. Each text op carries its baseline as the draw
   places it (tagpu_hudlay_baseline at the screen's pixels a unit). tools/wiki/wikilaycheck.py
   compiles this with tagpu_wikilay.c, tagpu_uikit.c, tagpu_hudlay.c, tagpu_hudtext.c, tagpu_wikidata.c,
   tagpu_json.c, tagpu_pak.c and lodepng.c, and compares its output with the mockup's boxes.

   A game entry's theatre adds the stage HUD (`stagehud` below): the state's `stagehud` carries the
   mockup's frame record, its map and its column, and the output's `stagehud` the frame, the HUD's
   controls, the cursor, the emblems and Leave's question as the game draws them from that record,
   in page device pixels, which wikilaycheck.py pairs with the mockup's own. */
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tagpu_json.h"
#include "tagpu_hudlay.h"
#include "tagpu_hudtext.h"
#include "tagpu_mod.h"
#include "tagpu_pak.h"
#include "tagpu_wikidata.h"
#include "tagpu_wikiasset.h"
#include "tagpu_wikiframe.h"
#include "tagpu_wikilay.h"
#include "tagpu_wikistage.h"
#include "lodepng.h"
#include "techpack.h"
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

static char* slurp(const char* path, size_t* n)
{
    FILE* f = fopen(path, "rb");
    char* b;
    long len;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = (char*)malloc((size_t)len + 1);
    if (b && fread(b, 1, (size_t)len, f) != (size_t)len) { free(b); b = NULL; }
    fclose(f);
    if (b) { b[len] = 0; *n = (size_t)len; }
    return b;
}

/* a PNG's size from its IHDR, which is always the first chunk */
static int png_size(void* ctx, const char* part, int* w, int* h)
{
    char path[1024];
    unsigned char b[24];
    FILE* f;
    snprintf(path, sizeof path, "%s/parts/%s.png", (const char*)ctx, part);
    if (!(f = fopen(path, "rb"))) return 0;
    if (fread(b, 1, 24, f) != 24 || memcmp(b + 12, "IHDR", 4)) { fclose(f); return 0; }
    fclose(f);
    *w = (b[16] << 24) | (b[17] << 16) | (b[18] << 8) | b[19];
    *h = (b[20] << 24) | (b[21] << 16) | (b[22] << 8) | b[23];
    return 1;
}

static stbtt_fontinfo s_info[24];
static const TJV* s_fallback;
static const TJV* s_sizes;
static const HUDGLOBALS* s_g;

/* each style's face and its metrics, as tagpu_hudart.c face_open reads them: OS/2's typo
   metrics when the face sets USE_TYPO_METRICS, hhea's otherwise */
static void faces(UIFACES* f, const char* dir)
{
    int i;
    for (i = 0; i < s_g->nstyle && i < 24; i++) {
        char path[1024], fam[32];
        const char* s;
        size_t n;
        int k = 0, asc, desc, gap, upem;
        unsigned char* b;
        stbtt_uint32 os2;
        for (s = s_g->style[i].font; *s && k + 1 < (int)sizeof fam; s++)
            if (*s != ' ') fam[k++] = (char)(*s >= 'A' && *s <= 'Z' ? *s + 32 : *s);
        fam[k] = 0;
        snprintf(path, sizeof path, "%s/fonts/%s-%d.ttf", dir, fam, s_g->style[i].weight);
        if (!(b = (unsigned char*)slurp(path, &n)) || !stbtt_InitFont(&s_info[i], b, stbtt_GetFontOffsetForIndex(b, 0))) continue;
        upem = ttUSHORT(s_info[i].data + s_info[i].head + 18);
        os2 = stbtt__find_table(s_info[i].data, (stbtt_uint32)s_info[i].fontstart, "OS/2");
        if (os2 && (ttUSHORT(s_info[i].data + os2 + 62) & 0x80)) stbtt_GetFontVMetricsOS2(&s_info[i], &asc, &desc, &gap);
        else stbtt_GetFontVMetrics(&s_info[i], &asc, &desc, &gap);
        f->face[i].info = &s_info[i];
        f->face[i].ascent = (float)asc / (float)upem;
        f->face[i].descent = (float)-desc / (float)upem;
    }
}

/* the stage HUD's text in the game's faces, as tagpu_hudart.c measures it for the HUD's layout: a
   box sized to its text -- a watched lane's Back to main recording -- is the text's advance and its
   padding, as the game draws it */
static double hud_measure(void* ctx, int style, double size, const char* s)
{
    (void)ctx;
    if (style < 0 || style >= s_g->nstyle || style >= 24 || !s_info[style].data) return 0;
    return tagpu_hudtext_width(&s_info[style], (float)size, s_g->style[style].spacing, s_g->style[style].upper, s, strlen(s));
}

/* the browser's advance of a code point the faces lack, from the state's `fallback` */
static double missing(void* ctx, int style, double size, uint32_t cp)
{
    char k[16];
    const TJV* v;
    (void)ctx;
    snprintf(k, sizeof k, "%u", (unsigned)cp);
    v = tj_get(tj_get(s_fallback, s_g->style[style].name), k);
    return tj_is(v, TJ_NUM) ? v->num * size : 0;
}

/* the size Chrome sets a face at: the sixty-fourth of a pixel near the CSS size at which the face
   gives the reference string the width the browser's canvas measured, from the state's `sizes` */
#define REF "Hold Shift to queue one deposit after another"
static double set_size(void* ctx, int style, double px)
{
    char k[32];
    const TJV* v;
    double best = px, bd = 1e9;
    int i;
    (void)ctx;
    snprintf(k, sizeof k, "%.4f", px);
    v = tj_get(tj_get(s_sizes, s_g->style[style].name), k);
    if (!tj_is(v, TJ_NUM) || !s_info[style].data) return px;
    for (i = -3; i <= 3; i++) {
        double z = (floor(px * 64) + i) / 64;
        double w = tagpu_hudtext_width(&s_info[style], (float)z, 0, 0, REF, strlen(REF));
        if (fabs(w - v->num) < bd) { bd = fabs(w - v->num); best = z; }
    }
    return best;
}

static void json_str(const char* s, int n)
{
    int i;
    putchar('"');
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '"' || c == '\\') printf("\\%c", c);
        else if (c < 0x20) printf("\\u%04x", c);
        else putchar(c);
    }
    putchar('"');
}

static int mod_of(const char* s)
{
    int m;
    for (m = 0; m < MOD_N; m++)
        if (!strcmp(tagpu_wikilay_mod_name(m), s)) return m;
    return MOD_UNKNOWN;
}

/* --check: tagpu_wikilay_check with every casting of each pack's side.json, in the game's faces */
/* THE TECH TREE'S PANELS: every unit's panel of every side of each pack's tree (techtree/ beside
   its side.json), at every scroll from its top to its limit a view at a time, on screens from 4:3
   to 48:9 and to 4K: none may drop an op, a run, a text, a hit or a group. The bound the layout
   argues for its hits (WIKI_MAXHOT) holds at any aspect by theatre.about_max; its ops are bounded
   by HUD_MAXOP only, and this is where that is measured. Prints the most hits and ops a frame
   took. */
static int check_tech(const WIKILAY* l, WIKIDATA* d, const UIFACES* f, int npack, char** pack, HUDOPS* o)
{
    static const float SCREEN[][2] = { { 1024, 768 }, { 1920, 1080 }, { 3840, 2160 }, { 3840, 1080 }, { 5760, 1080 } };
    static WIKIPAGE st;
    static WIKITECHTREE tree;
    WIKIFRAME fr;
    char err[256], dir[1024], tp[1100];
    int k, e, side, s, sel, entry = -1, panels = 0, mhot = 0, mop = 0, mtext = 0, mrun = 0, mgrp = 0;
    for (e = 0; e < d->nentry; e++)
        if (d->entry[e].techtree) entry = e;
    if (entry < 0) { printf("wikilaycheck: the tech tree's panels: no tech tree entry\n"); return 1; }
    for (k = 0; k < npack; k++) {
        const char* slash = strrchr(pack[k], '/');
        const char* name;
        WIKITECH* t;
        snprintf(dir, sizeof dir, "%.*s/techtree", slash ? (int)(slash - pack[k]) : 1, slash ? pack[k] : ".");
        snprintf(tp, sizeof tp, "%s/tree.json", dir);
        if (!(t = techpack_load(tp, dir, err, sizeof err))) { printf("wikilaycheck: the tech tree's panels: %s\n", err); return 1; }
        name = slash ? slash : pack[k];
        while (name > pack[k] && name[-1] != '/') name--;
        for (side = 0; side < WIKITECH_SIDES && tagpu_wikitech_tree(t, side, &tree); side++)
            for (s = 0; s < (int)(sizeof SCREEN / sizeof *SCREEN); s++)
                for (sel = 0; sel < tree.n; sel++) {
                    float at = 0;
                    memset(&st, 0, sizeof st);
                    st.W = SCREEN[s][0];
                    st.H = SCREEN[s][1];
                    st.bar = 24;
                    st.open = 1;
                    st.entry = entry;
                    st.iface = 1;
                    st.mod = mod_of(name);
                    st.tech = &tree;
                    st.tech_sel = sel;
                    st.tech_more = 7;   /* every weapon card unfolded: the most a panel draws */
                    for (;;) {
                        int i, hot = 0;
                        st.scroll[WIKI_SCROLL_UNIT] = at;
                        if (!tagpu_wikilay_build(l, d, f, &st, o, &fr, err, sizeof err) || o->overflow) {
                            printf("wikilaycheck: the tech tree's panels FAILED: %s side %d unit %d at %.0fx%.0f, scroll %.0f: %s "
                                   "(%d ops of %d, %d runs of %d, %d text bytes of %d, %d groups of %d)\n",
                                   dir, side, sel, st.W, st.H, at, o->overflow ? "the page overflows its bounds" : err,
                                   o->n, HUD_MAXOP, o->nrun, HUD_MAXRUN, o->ntext, HUD_TEXTMAX, o->ngrp, HUD_MAXGRP);
                            return 1;
                        }
                        for (i = 0; i < o->n; i++) hot += o->op[i].kind == HOP_HOT;
                        if (hot > mhot) mhot = hot;
                        if (o->n > mop) mop = o->n;
                        if (o->ntext > mtext) mtext = o->ntext;
                        if (o->nrun > mrun) mrun = o->nrun;
                        if (o->ngrp > mgrp) mgrp = o->ngrp;
                        panels++;
                        if (fr.scroll_max[WIKI_SCROLL_UNIT] <= at) break;
                        at += (float)fmax(1.0, st.H / (st.H / 720.0) / 2);   /* half the screen's units a step */
                    }
                }
        techpack_free(t);
    }
    printf("wikilaycheck: the tech tree's panels: %d frames of every unit's panel of %d packs, every scroll, 4:3 to 48:9 and 4K, "
           "built whole: at most %d hits of %d, %d ops of %d, %d runs of %d, %d text bytes of %d, %d groups of %d\n",
           panels, npack, mhot, WIKI_MAXHOT, mop, HUD_MAXOP, mrun, HUD_MAXRUN, mtext, HUD_TEXTMAX, mgrp, HUD_MAXGRP);
    return 0;
}

static int check_packs(const WIKILAY* l, WIKIDATA* d, const char* huddir, int npack, char** pack, HUDOPS* o)
{
    UIFACES f;
    WIKICASTING* all = NULL;
    char err[256];
    int n = 0, k;
    memset(&f, 0, sizeof f);
    faces(&f, huddir);
    for (k = 0; k < npack; k++) {
        size_t len;
        char* text = slurp(pack[k], &len);
        TJDOC* doc = text ? tagpu_json_parse(text, len, err, sizeof err) : NULL;
        const TJV *list = doc ? tj_get(tagpu_json_root(doc), "casting") : NULL, *v;
        if (!tj_is(list, TJ_ARR)) { fprintf(stderr, "wikilaycheck: %s holds no casting list\n", pack[k]); return 2; }
        for (v = list->first; v; v = v->next) {
            if (!(all = (WIKICASTING*)realloc(all, (size_t)(n + 1) * sizeof *all))) { fprintf(stderr, "wikilaycheck: out of memory\n"); return 2; }
            if (!tagpu_wikidata_casting(v, &all[n], err, sizeof err)) { fprintf(stderr, "wikilaycheck: %s: %s\n", pack[k], err); return 1; }
            n++;
        }
        tagpu_json_free(doc);
        free(text);
    }
    if (!tagpu_wikilay_check(l, d, &f, all, n, o, err, sizeof err)) {
        printf("wikilaycheck: the load-time check FAILED: %s\n", err);
        return 1;
    }
    printf("wikilaycheck: the load-time check passed: the page builds whole with the entries' own names, %d castings of "
           "%d packs and the worst castings, and every caption shows whole in its strip but the worst castings'\n", n, npack);
    free(all);
    return check_tech(l, d, &f, npack, pack, o);
}

/* ---- THE STAGE HUD of a game entry's theatre ---- */

static double snap(double v) { return floor(v + 0.5 + 1.0 / 64); }

static void key_copy(char* d, size_t n, const char* s) { snprintf(d, n, "%s", s ? s : ""); }

/* frame.js record()'s object, the mockup's WikiPage.frame(), into a WIKIFRAMEREC */
static void rec_json(const TJV* R, WIKIFRAMEREC* f)
{
    const TJV *v, *e;
    int k = 0;
    memset(f, 0, sizeof *f);
    f->on = (uint8_t)tj_num(tj_get(R, "on"), 0);
    f->playing = (uint8_t)tj_num(tj_get(R, "playing"), 0);
    f->question = (uint8_t)tj_num(tj_get(R, "question"), 0);
    f->side = (int8_t)tj_num(tj_get(R, "side"), -1);
    f->colour = (uint8_t)tj_num(tj_get(R, "colour"), 0);
    f->speed = (uint8_t)tj_num(tj_get(R, "speed"), 10);
    f->try_it = (uint8_t)tj_num(tj_get(R, "try_it"), 0);
    f->playhead = (int32_t)tj_num(tj_get(R, "playhead"), 0);
    f->end = (int32_t)tj_num(tj_get(R, "end"), 1);
    v = tj_get(R, "seat");
    for (e = v ? v->first : NULL; e && k < WIKI_SEATS; e = e->next, k++) {
        WIKIFRAMESEAT* z = &f->seat[k];
        key_copy(z->name, sizeof z->name, tj_str(tj_get(e, "name"), ""));
        z->colour = (uint8_t)tj_num(tj_get(e, "colour"), k);
        z->lost = (uint8_t)tj_num(tj_get(e, "lost"), 0);
        z->out = (uint8_t)tj_num(tj_get(e, "out"), 0);
#define F_(n_) z->n_ = (float)tj_num(tj_get(e, #n_), 0)
        F_(units); F_(m); F_(mmax); F_(mi); F_(mo); F_(e); F_(emax); F_(ei); F_(eo);
#undef F_
    }
    f->nseat = (uint8_t)k;
    v = tj_get(R, "mark");
    for (k = 0, e = v ? v->first : NULL; e && k < WIKIFRAME_MARKS; e = e->next, k++) {
        f->mark[k].t = (int32_t)tj_num(tj_get(e, "t"), 0);
        f->mark[k].kind = (int8_t)tj_num(tj_get(e, "kind"), 0);
        f->mark[k].seat = (int8_t)tj_num(tj_get(e, "seat"), -1);
    }
    f->nmark = (uint16_t)k;
    key_copy(f->held, sizeof f->held, tj_str(tj_get(R, "held"), ""));
    key_copy(f->toast, sizeof f->toast, tj_str(tj_get(R, "toast"), ""));
    v = tj_get(R, "cur");
    f->cur.on = (uint8_t)tj_num(tj_get(v, "on"), 0);
    key_copy(f->cur.from, sizeof f->cur.from, tj_str(tj_get(v, "from"), ""));
    key_copy(f->cur.to, sizeof f->cur.to, tj_str(tj_get(v, "to"), ""));
    f->cur.from_v = (int32_t)tj_num(tj_get(v, "from_v"), -1);
    f->cur.to_v = (int32_t)tj_num(tj_get(v, "to_v"), -1);
    f->cur.watched = (int32_t)tj_num(tj_get(v, "watched"), 0);
    f->cur.i = (uint8_t)tj_num(tj_get(v, "i"), 0);
    f->cur.n = (uint8_t)tj_num(tj_get(v, "n"), 0);
    f->live = (uint8_t)tj_num(tj_get(R, "live"), 0);
    f->rw = (uint8_t)tj_num(tj_get(R, "rw"), 0);
    f->arm = (uint8_t)tj_num(tj_get(R, "arm"), 0);
    f->first = (int32_t)tj_num(tj_get(R, "first"), 0);
    f->G = (int32_t)tj_num(tj_get(R, "G"), 0);
    f->now = (int32_t)tj_num(tj_get(R, "now"), 0);
    f->last = (int32_t)tj_num(tj_get(R, "last"), 0);
    f->arm_R = (int32_t)tj_num(tj_get(R, "armR"), 0);
    v = tj_get(R, "bar");
#define F_(n_) f->bar.n_ = (float)tj_num(tj_get(v, #n_), 0)
    F_(e); F_(m); F_(ei); F_(eo); F_(mi); F_(mo); F_(emax); F_(mmax); F_(raw_e); F_(raw_m);
#undef F_
    f->simcur = (uint8_t)tj_num(tj_get(R, "simcur"), 0);
    v = tj_get(R, "sim");
    f->sim.x = (float)tj_num(tj_get(v, "x"), 0);
    f->sim.z = (float)tj_num(tj_get(v, "z"), 0);
    f->sim.shape = (uint8_t)tj_num(tj_get(v, "shape"), 0);
    f->sim.age = (int32_t)tj_num(tj_get(v, "age"), 0);
    /* the Take over block: none in a record without it */
    f->tk = (uint8_t)tj_num(tj_get(R, "tk"), 0);
    f->pick = (uint8_t)tj_num(tj_get(R, "pick"), 0);
    f->lanes = (uint8_t)tj_num(tj_get(R, "lanes"), 0);
    f->human = (int8_t)tj_num(tj_get(R, "human"), 0);
    f->fork_max = (uint8_t)tj_num(tj_get(R, "fork_max"), 0);
    f->tk_full = (uint8_t)tj_num(tj_get(R, "tk_full"), 0);
    f->top_side = (int8_t)tj_num(tj_get(R, "top_side"), f->side);
    f->chain_last = (int32_t)tj_num(tj_get(R, "chain_last"), 0);
    f->fill_to = (int32_t)tj_num(tj_get(R, "fill_to"), 0);
    f->pick_R = (int32_t)tj_num(tj_get(R, "pickR"), 0);
    f->pick_evict = (int32_t)tj_num(tj_get(R, "pickEvict"), 0);
    v = tj_get(R, "fork");
    for (k = 0, e = v ? v->first : NULL; e && k < WIKIFRAME_FORKS; e = e->next, k++) {
        WIKIFRAMEFORK* q = &f->fork[k];
        q->id = (int32_t)tj_num(tj_get(e, "id"), 0);
        q->from = (int32_t)tj_num(tj_get(e, "from"), 0);
        q->end = (int32_t)tj_num(tj_get(e, "end"), 0);
        q->parent = (int32_t)tj_num(tj_get(e, "parent"), 0);
        q->seat = (uint8_t)tj_num(tj_get(e, "seat"), 0);
        q->flags = (uint8_t)tj_num(tj_get(e, "flags"), 0);
    }
    f->nfork = (uint8_t)k;
}

static void box_out(const char* name, double x, double y, double w, double h)
{
    printf("\"%s\":[%.4f,%.4f,%.4f,%.4f]", name, x, y, w, h);
}

/* The stage HUD as the game lays it out over the theatre's stage `stage` (units, at `px` device
   pixels a unit) from the mockup's own record H.rec, of a map H.map beside a column H.side_h rows
   tall: the frame (tagpu_wikistage_fit, as the stage draws it), the HUD's state from the record
   (tagpu_wikiframe_hudstate, after the render thread's bound), its controls (tagpu_hudlay_build),
   the cursor (tagpu_wikiframe_point among the controls of tagpu_wikiframe_pressed's HUD, or the
   simulation's at tagpu_wikiframe_game_point outside Try it), the emblems at art/wiki/layout.json's
   `button` place -- right[0] for a live frame, right[1] for a replay's -- and Leave's question, every one in page device pixels; a box as x0 y0 x1 y1, each edge
   snapped as the HUD's draw snaps it (tagpu_hud_snap, tagpu_hud_edge); and the bars' sides and badge as
   tagpu_wikistate.c bar_bind composes them from the bounded record: [side, top_side, colour]. */
static void stagehud(const TJV* H, HUDRECT stage, double px, const char* lt, size_t nl, const HUDLAY* hud)
{
    static HUDSTATE st, pst;
    static HUDOPS ops, pops;
    char err[256];
    WIKIFRAMEREC rec, pr;
    WIKISTAGEFIT fit;
    WIKIFRAMEDLG dlg;
    WIKISTAGEFRAME sf;
    TJDOC* ld;
    const TJV* B;
    double X0, Y0, cw, ch, fx, fy, b[4], x, y, rx, ry, nx, ny, gx, gy;
    float hpx;
    int Wg, Hg, i, w, h, side_h, n = 0;
    if (!H || !tj_is(H, TJ_OBJ)) return;
    rec_json(tj_get(H, "rec"), &rec);
    tagpu_wikiframe_bound(&rec, WIKI_SIDE_SIDES, WIKI_LOGOS);
    w = (int)tj_num(tj_at(tj_get(H, "map"), 0), 1);
    h = (int)tj_num(tj_at(tj_get(H, "map"), 1), 1);
    side_h = (int)tj_num(tj_get(H, "side_h"), 0);
    tagpu_wikistage_canvas(stage, px, &X0, &Y0, &cw, &ch);
    tagpu_wikistage_fit(w, h, side_h, 1, 0, 0, cw, ch, px, &fit);
    {
        WIKIFRAMESIZE sz;
        tagpu_wikiframe_size(w, h, side_h, 0, 0, &sz);
        Wg = sz.Wg;
        Hg = sz.Hg;
    }
    fx = snap(fit.ox + fit.x0 * fit.s);
    fy = snap(fit.oz + fit.z0 * fit.s);
    hpx = (float)(Hg * fit.s / WIKIFRAME_HUD_H);
    tagpu_wikiframe_hudstate(&rec, Wg, Hg, hpx, NULL, tagpu_hudlay_globals(hud), &st);
    if (!tagpu_hudlay_build(hud, &st, &ops, err, sizeof err)) { fprintf(stderr, "wikilaycheck: the stage HUD: %s\n", err); exit(1); }
    printf(",\n\"stagehud\":{\"Wg\":%d,\"Hg\":%d,\"hpx\":%.9g,\"bar\":[%d,%d,%d],", Wg, Hg, hpx, rec.side, rec.top_side, rec.colour);
    box_out("canvas", X0, Y0, cw, ch);
    printf(",\"corner\":[%.4f,%.4f],\"hot\":[", X0 + fx, Y0 + fy);
    for (i = 0; i < ops.n; i++) {
        const HUDOP* p = &ops.op[i];
        if (p->kind != HOP_HOT) continue;
        printf("%s[", n++ ? "," : "");
        json_str(ops.text + p->run, (int)strlen(ops.text + p->run));
        printf(",%.4f,%.4f,%.4f,%.4f]", X0 + fx + tagpu_hud_snap(p->r.x * hpx), Y0 + fy + tagpu_hud_snap(p->r.y * hpx),
               X0 + fx + tagpu_hud_edge(p->r.x, p->r.w, hpx), Y0 + fy + tagpu_hud_edge(p->r.y, p->r.h, hpx));
    }
    putchar(']');
    tagpu_wikiframe_dialog(&fit, Wg, Hg, &dlg);
    rx = (fit.ox + w * WIKI_CELL / 2.0 * fit.s - fx) / hpx;
    ry = (fit.oz + h * WIKI_CELL / 2.0 * fit.s - fy) / hpx;
    nx = (dlg.no.x + dlg.no.w / 2.0 - fx) / hpx;
    ny = (dlg.no.y + dlg.no.h / 2.0 - fy) / hpx;
    tagpu_wikiframe_game_point(&rec, &fit, fx, fy, hpx, &gx, &gy);
    if (rec.cur.on) {
        const HUDOPS* among = &ops;
        if (tagpu_wikiframe_pressed(&rec, &pr)) {
            tagpu_wikiframe_hudstate(&pr, Wg, Hg, hpx, NULL, tagpu_hudlay_globals(hud), &pst);
            if (!tagpu_hudlay_build(hud, &pst, &pops, err, sizeof err)) {
                fprintf(stderr, "wikilaycheck: the pressed stage HUD: %s\n", err);
                exit(1);
            }
            among = &pops;
        }
        tagpu_wikiframe_point(&rec, among, among, hpx, tagpu_hudlay_globals(hud)->track_ends, rx, ry, nx, ny, gx, gy, &x, &y);
        printf(",\"cursor\":[%.9f,%.9f]", X0 + fx + x * hpx, Y0 + fy + y * hpx);
    } else if (rec.simcur && !rec.try_it && gx == gx && gy == gy)
        printf(",\"cursor\":[%.9f,%.9f]", X0 + fx + gx * hpx, Y0 + fy + gy * hpx);
    if (rec.question) {
        const WIKIFRAMEBOX* q[4] = { &dlg.panel, &dlg.title, &dlg.yes, &dlg.no };
        static const char* names[4] = { "panel", "title", "yes", "no" };
        fputs(",\"dialog\":{", stdout);
        for (i = 0; i < 4; i++) {
            if (i) putchar(',');
            box_out(names[i], X0 + q[i]->x, Y0 + q[i]->y, q[i]->w, q[i]->h);
        }
        putchar('}');
    }
    /* the emblems at the wiki layout's button place, as the theatre's stage draws them */
    ld = tagpu_json_parse(lt, nl, err, sizeof err);
    B = ld ? tj_get(tagpu_json_root(ld), "button") : NULL;
    memset(&sf, 0, sizeof sf);
    sf.btn_side = (int16_t)tj_num(tj_get(B, "side"), 0);
    sf.btn_top = (int16_t)tj_num(tj_get(B, "top"), 0);
    sf.btn_right = (int16_t)tj_num(tj_at(tj_get(B, "right"), rec.live ? 0 : 1), 0);
    sf.btn_config = (int16_t)tj_num(tj_get(B, "config"), 0);
    tagpu_json_free(ld);
    fputs(",\"emblems\":[", stdout);
    for (i = 0; i < 2 && sf.btn_side > 0; i++) {
        tagpu_wikistage_emblem(&fit, &sf, i, b);
        printf("%s[%.4f,%.4f,%.4f,%.4f]", i ? "," : "", X0 + b[0], Y0 + b[1], b[2], b[3]);
    }
    fputs("]}", stdout);
}

int main(int argc, char** argv)
{
    char path[1024], err[256];
    size_t n, nl, nk, npak;
    char *lt, *kt, *stt, *hl, *hk;
    const unsigned char *pak, *wl;
    TJDOC* sd;
    const TJV *S, *v, *e;
    HUDLAY* hud;
    WIKILAY* l;
    WIKIDATA* d;
    UIFACES f;
    WIKIPAGE* st = (WIKIPAGE*)calloc(1, sizeof(WIKIPAGE));
    WIKITECH* tech = NULL;
    WIKIFRAME fr;
    HUDOPS* o = (HUDOPS*)malloc(sizeof(HUDOPS));
    const HUDLAY* kit;
    int i, j, check = argc >= 5 && !strcmp(argv[1], "--check");
    double px;

    if (check) { argv++; argc--; }
    if (!check && argc != 5) {
        fprintf(stderr, "usage: wikilaycheck <art/hud dir> <art/wiki dir> <wikipak.bin> <state.json>\n"
                        "       wikilaycheck --check <art/hud dir> <art/wiki dir> <wikipak.bin> [side.json ...]\n");
        return 2;
    }
    snprintf(path, sizeof path, "%s/layout.json", argv[1]);
    if (!(hl = slurp(path, &nl))) { fprintf(stderr, "wikilaycheck: cannot read %s\n", path); return 2; }
    snprintf(path, sizeof path, "%s/kit.json", argv[1]);
    if (!(hk = slurp(path, &nk))) { fprintf(stderr, "wikilaycheck: cannot read %s\n", path); return 2; }
    if (!(hud = tagpu_hudlay_load(hl, nl, hk, nk, png_size, argv[1], err, sizeof err))) { fprintf(stderr, "wikilaycheck: hud: %s\n", err); return 1; }
    s_g = tagpu_hudlay_globals(hud);
    if (!(pak = (const unsigned char*)slurp(argv[3], &npak))) { fprintf(stderr, "wikilaycheck: cannot read %s\n", argv[3]); return 2; }
    if (!(d = tagpu_wikidata_load(pak, npak, err, sizeof err))) { fprintf(stderr, "wikilaycheck: data: %s\n", err); return 1; }
    if (!(wl = tagpu_pak_file(pak, npak, "layout.json", &n))) { fprintf(stderr, "wikilaycheck: the archive has no layout.json\n"); return 1; }
    lt = (char*)wl;
    nl = n;
    snprintf(path, sizeof path, "%s/kit/kit.json", argv[2]);
    if (!(kt = slurp(path, &nk))) { fprintf(stderr, "wikilaycheck: cannot read %s\n", path); return 2; }
    snprintf(path, sizeof path, "%s/kit", argv[2]);
    if (!(l = tagpu_wikilay_load(lt, nl, kt, nk, png_size, path, hud, err, sizeof err))) { fprintf(stderr, "wikilaycheck: %s\n", err); return 1; }
    kit = tagpu_wikilay_kit(l);
    if (!check) printf("{\"lights\":{");
    for (i = 0; i < tagpu_hudlay_nparts(kit); i++) {
        const HUDPART* k = tagpu_hudlay_part(kit, i);
        unsigned char* img = NULL;
        unsigned w = 0, h = 0;
        int lt_ = 0;
        snprintf(path, sizeof path, "%s/kit/parts/%s.png", argv[2], k->name);
        if (!lodepng_decode32_file(&img, &w, &h, path))
            lt_ = ui_face_light(img, (int)w, (int)h, k->kind == HK_NINE ? k->slice : NULL, 0);
        free(img);
        tagpu_wikilay_light(l, i, lt_);
        if (!check) printf("%s\"%s\":%d", i ? "," : "", k->name, lt_);
    }
    if (check) return check_packs(l, d, argv[1], argc - 4, argv + 4, o);
    printf("},\n");

    if (!(stt = slurp(argv[4], &n)) || !(sd = tagpu_json_parse(stt, n, err, sizeof err))) { fprintf(stderr, "wikilaycheck: state: %s\n", err); return 2; }
    S = tagpu_json_root(sd);
    memset(&f, 0, sizeof f);
    faces(&f, argv[1]);
    tagpu_hudlay_measure(hud, hud_measure, NULL);
    s_fallback = tj_get(S, "fallback");
    s_sizes = tj_get(S, "sizes");
    f.missing = missing;
    f.size = set_size;
    st->W = (float)tj_num(tj_get(S, "W"), 0);
    st->H = (float)tj_num(tj_get(S, "H"), 0);
    st->bar = (float)tj_num(tj_get(S, "bar"), 32);
    st->rewind = tj_is(tj_get(S, "rewind"), TJ_TRUE);
    st->config = (int)tj_num(tj_get(S, "config"), 0);
    st->open = tj_is(tj_get(S, "open"), TJ_TRUE);
    st->entry = (int)tj_num(tj_get(S, "entry"), -1);
    st->demo = (int)tj_num(tj_get(S, "demo"), 0);
    v = tj_get(S, "fold");
    for (e = v ? v->first : NULL; e; e = e->next) {
        int k = (int)tj_num(e, -1);
        if (k >= 0 && k < WIKI_MAXNODE) st->fold[k >> 5] |= 1u << (k & 31);
    }
    v = tj_get(S, "scroll");
    for (i = 0; i < WIKI_NSCROLL; i++) st->scroll[i] = (float)tj_num(tj_at(v, i), 0);
    st->playing = tj_is(tj_get(S, "playing"), TJ_TRUE);
    st->done = tj_is(tj_get(S, "done"), TJ_TRUE);
    st->speed = (int)tj_num(tj_get(S, "speed"), 1);
    st->try_it = tj_is(tj_get(S, "try"), TJ_TRUE);
    st->sim_locked = tj_is(tj_get(S, "sim_locked"), TJ_TRUE);
    st->mod = mod_of(tj_str(tj_get(S, "mod"), "stock"));
    snprintf(st->held, sizeof st->held, "%s", tj_str(tj_get(S, "held"), ""));
    snprintf(st->caption, sizeof st->caption, "%s", tj_str(tj_get(S, "caption"), ""));
    /* the context the mockup fills its text with (wiki.js `fill`): the interface type and the
       side's casting, null for the entry's own names */
    st->iface = (int)tj_num(tj_get(S, "iface"), 1);
    v = tj_get(S, "casting");
    if (v && !tj_is(v, TJ_NULL)) {
        static WIKICASTING casting;
        if (!tagpu_wikidata_casting(v, &casting, err, sizeof err)) { fprintf(stderr, "wikilaycheck: casting: %s\n", err); return 1; }
        st->casting = &casting;
    }
    v = tj_get(S, "keys");
    for (e = v ? v->first : NULL; e; e = e->next)
        for (j = 0; j < WIKI_NKEYS; j++)
            if (!strcmp(tagpu_wikidata_key_name(j), tj_str(e, ""))) st->keys |= 1u << j;
    st->about = tj_is(tj_get(S, "about"), TJ_TRUE);
    snprintf(st->tech_title, sizeof st->tech_title, "%s", tj_str(tj_get(S, "tech_title"), ""));
    st->tech_all = tj_is(tj_get(S, "tech_all"), TJ_TRUE);
    /* the unit's panel: the mod's pack made into the tree the game makes (techpack.h), the mockup's
       side and pick */
    st->tech_sel = -1;
    if ((int)tj_num(tj_get(S, "tech_sel"), -1) >= 0) {
        static WIKITECHTREE tree;
        char tp[2048];
        snprintf(tp, sizeof tp, "%s/tree.json", tj_str(tj_get(S, "tech_pack"), "."));
        if (!(tech = techpack_load(tp, tj_str(tj_get(S, "tech_pack"), "."), err, sizeof err))) {
            fprintf(stderr, "wikilaycheck: %s\n", err);
            return 1;
        }
        if (!tagpu_wikitech_tree(tech, (int)tj_num(tj_get(S, "tech_side"), 0), &tree)) {
            fprintf(stderr, "wikilaycheck: the pack made no tree for side %d\n", (int)tj_num(tj_get(S, "tech_side"), 0));
            return 1;
        }
        st->tech = &tree;
        st->tech_sel = (int)tj_num(tj_get(S, "tech_sel"), -1);
        st->tech_more = (unsigned)tj_num(tj_get(S, "tech_more"), 0);
        /* the view opens with Turn on (unitview.js `cam.spin`) */
        st->tech_act = TAGPU_TV_TURN;
    }
    /* the mockup's `theatre` switch forces the theatre on whichever entry is open, so the theatre
       is checked on the tree's entries whether or not one declares "frame": "game"; the same
       entry is made a game entry here */
    if (tj_is(tj_get(S, "theatre"), TJ_TRUE) && st->entry >= 0 && st->entry < d->nentry) d->entry[st->entry].frame = WIKI_FRAME_GAME;

    if (!tagpu_wikilay_build(l, d, &f, st, o, &fr, err, sizeof err)) { fprintf(stderr, "wikilaycheck: %s\n", err); return 1; }
    px = st->H / 720.0;
    printf("\"overflow\":%d,\"frame\":{\"scroll\":[%.4f,%.4f,%.4f,%.4f],\"max\":[%.4f,%.4f,%.4f,%.4f],"
           "\"stage\":[%.4f,%.4f,%.4f,%.4f],\"row_cut\":%d},\"ops\":[\n",
           o->overflow, fr.scroll[0], fr.scroll[1], fr.scroll[2], fr.scroll[3], fr.scroll_max[0], fr.scroll_max[1],
           fr.scroll_max[2], fr.scroll_max[3], fr.stage.x, fr.stage.y, fr.stage.w, fr.stage.h, fr.row_cut);
    for (i = 0; i < o->n; i++) {
        const HUDOP* p = &o->op[i];
        static const char* kinds[] = { "part", "solid", "dot", "text", "hot", "line", "chart", "side", "bar", "tri", "pic" };
        double a = (double)(p->rgba & 0xFF) * (p->grp ? o->grp[p->grp - 1] : 1);
        printf("%s{\"kind\":\"%s\",\"x\":%.4f,\"y\":%.4f,\"w\":%.4f,\"h\":%.4f", i ? ",\n" : "", kinds[p->kind],
               p->r.x, p->r.y, p->r.w, p->r.h);
        if (p->clip.w >= 0) printf(",\"clip\":[%.4f,%.4f,%.4f,%.4f]", p->clip.x, p->clip.y, p->clip.w, p->clip.h);
        if (p->kind == HOP_PART) {
            printf(",\"part\":"); json_str(tagpu_hudlay_part(kit, p->part)->name, (int)strlen(tagpu_hudlay_part(kit, p->part)->name));
            printf(",\"alpha\":%.0f", a);
        }
        if (p->kind == HOP_SOLID || p->kind == HOP_DOT) printf(",\"rgba\":\"%08x\"", p->rgba);
        if (p->kind == HOP_TEXT) {
            const HUDRUN* r = &o->run[p->run];
            const UIFACE* fc = &f.face[p->style];
            printf(",\"style\":\"%s\",\"size\":%.4f,\"ink\":%d,\"rgb\":\"%06x\",\"alpha\":%.0f", s_g->style[p->style].name, p->size,
                   (p->flags & HOPF_INK) != 0, r->rgb, (double)255 * (p->grp ? o->grp[p->grp - 1] : 1));
            printf(",\"base\":%.4f", tagpu_hudlay_baseline((float)(p->r.y * px), (float)(p->r.h * px), (float)(p->size * px),
                                                            fc->ascent, fc->descent) / px);
            printf(",\"text\":"); json_str(o->text + r->off, r->len);
        }
        if (p->kind == HOP_HOT) { printf(",\"key\":"); json_str(o->text + p->run, (int)strlen(o->text + p->run)); }
        if (p->kind == HOP_PIC && tech) {
            /* the unit whose picture it is, by the pack's key: its name in lower case */
            char key[WIKITECH_NAME] = "";
            int q, z;
            for (q = 0; q < tech->nunit; q++)
                if (tech->unit[q].pic == p->part) {
                    for (z = 0; z + 1 < (int)sizeof key && tech->unit[q].name[z]; z++)
                        key[z] = (char)tolower((unsigned char)tech->unit[q].name[z]);
                    key[z] = 0;
                    break;
                }
            printf(",\"key\":");
            json_str(key, (int)strlen(key));
        }
        if (p->flags & HOPF_TOP) printf(",\"top\":1");
        putchar('}');
    }
    putchar(']');
    stagehud(tj_get(S, "stagehud"), fr.stage, px, lt, nl, hud);
    printf("}\n");
    return 0;
}
