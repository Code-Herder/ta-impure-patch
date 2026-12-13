/* wikiscenetest.c -- the C half of the wiki's 3D scene check, for tools/wiki/scenecheck.mjs: the real
   tagpu_wikisim.c, tagpu_wikistage.c (the record's copy) and tagpu_wikiscene.c, compiled natively,
   write the stage's scene as JSON lines, and scenecheck.mjs pairs them with the mockup's.

   `wikiscenetest PAK GROUNDS` reads every stage's ground from GROUNDS, a text file scenecheck.mjs
   writes out of the mockup's packs (tools/wiki/gfx.py), one stage per scene of an entry -- per stage
   a line `STAGE W H NTILE NFEAT`, STAGE being `<entry>.<scene>`,
   a line of the W/2 x H/2 tile map, and a line per feature `CX CZ FX FZ HEIGHT FLAGS NBODY
   [W H HX HY CK SUBALP]... NSHADOW [...]` -- and writes, per stage, one line
   {"e", "ground": {"refused", "gw", "gh", "cells": [[col, row, tile]...], "shadow": [[x0, y0, x1,
   y1, enc, mode, sub, feat, wax, waz]...], "body": [...]}}; then plays every demo of every entry in
   PAK (tools/hudpak.py --set wiki) to its end, and at tick 0, every 30th tick and the last copies
   the view as the record carries it (tagpu_wikistage_copy) and writes {"e", "d", "t", "fog": null
   or {"cols", "rows", "org": [x, z], "grid": [...]}}: the fog source tagpu_wikiscene_fog makes,
   expanded by tagpu_fog_entry -- what the stage's passes sample -- over its w x h entries from
   origin (16, 16), each entry as two bytes, the black mask then the grey.
   Exit 0 when everything loaded and ran; the comparison is scenecheck.mjs's. */
#define STB_TRUETYPE_IMPLEMENTATION   /* tagpu_wikistage.c links tagpu_hudtext.c, which needs it once */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tagpu_hudtext.h"
#include "tagpu_wikidata.h"
#include "tagpu_wikisim.h"
#include "tagpu_wikistage.h"
#include "tagpu_wikiscene.h"

static char* slurp(const char* path, size_t* n)
{
    FILE* f = fopen(path, "rb");
    char* p;
    long len;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (len < 0 || !(p = (char*)malloc((size_t)len + 1)) || fread(p, 1, (size_t)len, f) != (size_t)len) {
        fclose(f);
        return NULL;
    }
    fclose(f);
    p[len] = 0;
    *n = (size_t)len;
    return p;
}

static void quads(const char* name, const WSCENEQUAD* q, int n)
{
    int i;
    printf(",\"%s\":[", name);
    for (i = 0; i < n; i++)
        printf("%s[%.9g,%.9g,%.9g,%.9g,%.9g,%d,%d,%d,%.9g,%.9g]", i ? "," : "", q[i].x0, q[i].y0, q[i].x1,
               q[i].y1, q[i].enc, q[i].mode, q[i].sub, q[i].feat, q[i].wax, q[i].waz);
    putchar(']');
}

/* one entry's ground from the file, its scene written; 0 at the file's end, -1 when it is malformed */
static int ground(FILE* f, char* entry, size_t n)
{
    static WSCENE sc;
    static WSCENEFEAT feat[WIKISCENE_FEATS];
    static uint16_t tm[WIKISCENE_TILES];
    WSCENEGROUND g;
    char fmt[16];
    int i, k;
    snprintf(fmt, sizeof fmt, "%%%us", (unsigned)(n - 1));
    if (fscanf(f, fmt, entry) != 1) return 0;
    if (fscanf(f, "%d %d %d %d", &g.w, &g.h, &g.ntile, &g.nfeat) != 4 || g.w < 2 || g.h < 2 ||
        g.w > WIKISCENE_MAP || g.h > WIKISCENE_MAP || g.nfeat < 0 || g.nfeat > WIKISCENE_FEATS)
        return -1;
    for (i = 0; i < (g.w / 2) * (g.h / 2); i++) {
        unsigned v;
        if (fscanf(f, "%u", &v) != 1) return -1;
        tm[i] = (uint16_t)v;
    }
    for (i = 0; i < g.nfeat; i++) {
        WSCENEFEAT* t = &feat[i];
        int cx, cz, fx, fz, h, nb, ns;
        unsigned fl;
        memset(t, 0, sizeof *t);
        if (fscanf(f, "%d %d %d %d %d %u %d", &cx, &cz, &fx, &fz, &h, &fl, &nb) != 7 || nb < 0 || nb > WIKISCENE_SUBS)
            return -1;
        t->cx = (int16_t)cx; t->cz = (int16_t)cz; t->fx = (int16_t)fx; t->fz = (int16_t)fz;
        t->height = (int16_t)h; t->flags = fl; t->nbody = (uint8_t)nb;
        for (k = 0; k < nb; k++) {
            int w, hh, hx, hy, ck, sa;
            if (fscanf(f, "%d %d %d %d %d %d", &w, &hh, &hx, &hy, &ck, &sa) != 6) return -1;
            t->body[k].w = (int16_t)w; t->body[k].h = (int16_t)hh; t->body[k].hx = (int16_t)hx;
            t->body[k].hy = (int16_t)hy; t->body[k].ck = (uint8_t)ck; t->body[k].subalp = (uint8_t)sa;
        }
        if (fscanf(f, "%d", &ns) != 1 || ns < 0 || ns > WIKISCENE_SUBS) return -1;
        t->nshadow = (uint8_t)ns;
        for (k = 0; k < ns; k++) {
            int w, hh, hx, hy, ck, sa;
            if (fscanf(f, "%d %d %d %d %d %d", &w, &hh, &hx, &hy, &ck, &sa) != 6) return -1;
            t->shadow[k].w = (int16_t)w; t->shadow[k].h = (int16_t)hh; t->shadow[k].hx = (int16_t)hx;
            t->shadow[k].hy = (int16_t)hy; t->shadow[k].ck = (uint8_t)ck; t->shadow[k].subalp = (uint8_t)sa;
        }
    }
    g.tilemap = tm;
    g.feat = feat;
    tagpu_wikiscene_ground(&g, &sc);
    printf("{\"e\":\"%s\",\"ground\":{\"refused\":%d,\"gw\":%d,\"gh\":%d,\"cells\":[", entry, sc.refused, sc.gw, sc.gh);
    for (i = 0; i < sc.ncell; i++)
        printf("%s[%d,%d,%u]", i ? "," : "", sc.cell[i].col, sc.cell[i].row, (unsigned)sc.cell[i].tile);
    putchar(']');
    quads("shadow", sc.shadow, sc.nshadow);
    quads("body", sc.body, sc.nbody);
    puts("}}");
    return 1;
}

/* the unit types the mockup's packs resolved, from TYPES: per stage a line `STAGE N M`, N lines
   `NAME MOBILE SLANT SHADOW` and M lines `KEY CX CZ FX FZ`, the stage's 3D features (gfx.py
   features3d); a type a stage does not list there is a box */
#define MAXENTRY 64
static char s_tent[MAXENTRY][64];
static char s_tname[MAXENTRY][WIKI_MAX_DEFS][64];
static WSCENETYPE s_types[MAXENTRY][WIKI_MAX_DEFS];
static int  s_ntypes[MAXENTRY], s_nent;
static char s_wname[MAXENTRY][WIKISCENE_WRECKS][64];
static WSCENEWRECK s_wrecks[MAXENTRY][WIKISCENE_WRECKS];
static int  s_nwrecks[MAXENTRY];

static int types(FILE* f)
{
    char name[64];
    int n, nw, k;
    while (fscanf(f, "%63s %d %d", name, &n, &nw) == 3) {
        if (s_nent >= MAXENTRY || n < 0 || n > WIKI_MAX_DEFS || nw < 0 || nw > WIKISCENE_WRECKS) return -1;
        memcpy(s_tent[s_nent], name, sizeof name);
        for (k = 0; k < n; k++) {
            int mo, sl, sh, ds, dg;
            if (fscanf(f, "%63s %d %d %d %d %d", s_tname[s_nent][k], &mo, &sl, &sh, &ds, &dg) != 6) return -1;
            s_types[s_nent][k].ok = 1; s_types[s_nent][k].mobile = (uint8_t)mo;
            s_types[s_nent][k].slant = (uint8_t)sl; s_types[s_nent][k].shadow = (uint8_t)sh;
            s_types[s_nent][k].digsil = (uint8_t)ds;
            s_types[s_nent][k].digger = (uint8_t)dg;
        }
        for (k = 0; k < nw; k++) {
            int cx, cz, fx, fz;
            if (fscanf(f, "%63s %d %d %d %d", s_wname[s_nent][k], &cx, &cz, &fx, &fz) != 5) return -1;
            s_wrecks[s_nent][k].cx = (int16_t)cx; s_wrecks[s_nent][k].cz = (int16_t)cz;
            s_wrecks[s_nent][k].fx = (int16_t)fx; s_wrecks[s_nent][k].fz = (int16_t)fz;
        }
        s_nwrecks[s_nent] = nw;
        s_ntypes[s_nent++] = n;
    }
    return 0;
}

/* the view's model records as {"m": [[type, owner, ghost, shadow, nanoOn, slot, x, z, cs, sn, enc,
   alpha, nanoT, nanoC0, nanoC1, nanoC2, wire, wreck]...], "nu": units and wrecks}, the view's types
   matched to the stage's resolved ones by name, as the stage's producer matches them to the
   arena's; a wreck's type is its key */
static void models(const WIKISTAGEVIEW* v, const char* id)
{
    static WSCENEMODEL m[WIKISCENE_MODELS];
    WSCENETYPE ty[WIKI_MAX_DEFS];
    int e, k, j, n, nu = 0;
    for (e = 0; e < s_nent && strcmp(s_tent[e], id); e++) {}
    memset(ty, 0, sizeof ty);
    for (k = 0; k < v->ntype && e < s_nent; k++)
        for (j = 0; j < s_ntypes[e]; j++)
            if (!strcmp(v->type[k], s_tname[e][j])) ty[k] = s_types[e][j];
    n = tagpu_wikiscene_models(v, ty, v->ntype, e < s_nent ? s_wrecks[e] : NULL, e < s_nent ? s_nwrecks[e] : 0,
                               m, &nu);
    printf(",\"nu\":%d,\"m\":[", nu);
    for (k = 0; k < n; k++)
        printf("%s[\"%s\",%d,%d,%d,%d,%d,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%d]", k ? "," : "",
               m[k].wreck ? (e < s_nent && m[k].type < s_nwrecks[e] ? s_wname[e][m[k].type] : "?")
                          : m[k].type < v->ntype ? v->type[m[k].type] : "?", m[k].owner, m[k].ghost, m[k].shadow,
               m[k].nanoOn, m[k].slot, m[k].x, m[k].z, m[k].cs, m[k].sn, m[k].enc, m[k].alpha,
               m[k].nanoOn ? m[k].nanoT : 0.0f, m[k].nanoOn ? m[k].nanoC[0] : 0.0f,
               m[k].nanoOn ? m[k].nanoC[1] : 0.0f, m[k].nanoOn ? m[k].nanoC[2] : 0.0f,
               m[k].nanoOn ? m[k].nanoWire : 0.0f, m[k].wreck);
    putchar(']');
}

int main(int argc, char** argv)
{
    static WIKISTAGEVIEW v;
    static WSCENEFOG fog;
    char err[256], entry[64];
    size_t n;
    char* pak;
    FILE* gf;
    WIKIDATA* d;
    int i, j, r;
    if (argc != 4) {
        fprintf(stderr, "usage: wikiscenetest PAK GROUNDS TYPES\n");
        return 2;
    }
    if (!(gf = fopen(argv[2], "r"))) { fprintf(stderr, "wikiscenetest: cannot read %s\n", argv[2]); return 2; }
    while ((r = ground(gf, entry, sizeof entry)) > 0) {}
    fclose(gf);
    if (r < 0) { fprintf(stderr, "wikiscenetest: %s: a malformed ground after %s\n", argv[2], entry); return 2; }
    if (!(gf = fopen(argv[3], "r")) || types(gf) < 0) {
        fprintf(stderr, "wikiscenetest: cannot read the types from %s\n", argv[3]);
        return 2;
    }
    fclose(gf);
    if (!(pak = slurp(argv[1], &n))) { fprintf(stderr, "wikiscenetest: cannot read %s\n", argv[1]); return 2; }
    if (!(d = tagpu_wikidata_load((const unsigned char*)pak, n, err, sizeof err))) {
        fprintf(stderr, "wikiscenetest: %s\n", err);
        return 2;
    }
    for (i = 0; i < d->nentry; i++)
        for (j = 0; j < d->entry[i].ndemo; j++) {
            const WIKIENTRY* e = &d->entry[i];
            WIKISIM s;
            /* a game entry's demo plays its game, the simulation its stage shows (tagpu_wikireplay.h) */
            const int play = e->frame == WIKI_FRAME_GAME ? WIKI_PLAY_GAME : WIKI_PLAY_DEMO;
            if (!tagpu_wikisim_init(&s, e, &e->demo[j], play, NULL, NULL, err, sizeof err)) {
                fprintf(stderr, "wikiscenetest: %s/%s: %s\n", e->id, e->demo[j].id, err);
                return 2;
            }
            for (;;) {
                if (s.sim.tick % 30 == 0 || s.done) {
                    int k;
                    tagpu_wikistage_copy(&v, tagpu_wikisim_view(&s), e, s.lay ? WIKISTAGE_LAYOUT_FIXTURE : WIKISTAGE_LAYOUT_NONE);
                    v.tick = s.sim.tick;
                    tagpu_wikiscene_fog(v.fog, v.w, v.h, &fog);
                    printf("{\"e\":\"%s\",\"d\":\"%s\",\"t\":%d,\"fog\":", e->id, e->demo[j].id, s.sim.tick);
                    if (!fog.on) fputs("null", stdout);
                    else {
                        TAGPU_FOGSRC src;
                        src.words = fog.words; src.w = fog.w; src.h = fog.h;
                        src.stride = fog.stride; src.serial = 0;
                        printf("{\"cols\":%d,\"rows\":%d,\"org\":[16,16],\"grid\":[", fog.w, fog.h);
                        for (k = 0; k < fog.w * fog.h; k++) {
                            unsigned m = tagpu_fog_entry(&src, k % fog.w, k / fog.w);
                            printf("%s%u,%u", k ? "," : "", m & 0xFu, (m >> 4) & 0xFu);
                        }
                        fputs("]}", stdout);
                    }
                    /* the types the demo's stage resolved: its scene's pack, `<entry>.<scene>` */
                    snprintf(entry, sizeof entry, "%s.%s", e->id, e->scenes[e->demo[j].on].name);
                    models(&v, entry);
                    puts("}");
                }
                if (s.done) break;
                tagpu_wikisim_step(&s);
            }
            tagpu_wikisim_free(&s);
        }
    tagpu_wikidata_free(d);
    free(pak);
    return 0;
}
