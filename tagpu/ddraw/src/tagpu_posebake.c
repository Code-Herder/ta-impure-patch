/* tagpu_posebake.c — the per-type geometry bake and its caches.

   The design and the reasoning are research/notes/gpu-posing.md §3 and §4;
   tagpu_posebake.h carries the contract. What is here is the walk that turns a
   `Model3DONode` template into two vertex streams, the two caches over them,
   the four things that invalidate an entry, and the lever.

   TWO INSTANCES: compiled for the game's world and, under TAGPU_SCENE_WIKI, for
   the wiki's stage, each with its own statics but one: the bake's scratch, which
   the two share (see it). tagpu_scene.h names where the wiki's draws its
   hand-over from and what it may call.

   THE WALK IS THE POINT. The body, the structure-shadow slant and the
   nanoframe wire each walk the same tree with slightly different rules, and the
   bake has to reproduce all three EXACTLY — the same faces, the same fan, the
   same corner-to-UV mapping, the same skips — or the GPU path draws a different
   model from the engine's. So there is ONE walk here, `pb_walk`, and
   both bakes and the predictor drive it. A rule that lives in one place cannot
   drift between the geometry buffer and the material stream, and the two
   therefore always agree about how many vertices there are, which is what makes
   them independently rebuildable (gpu-posing.md §4).

   WHAT THE WALK DOES NOT DECIDE is anything per UNIT. Piece visibility, the
   `cached` bit the slant tests, the body turn, the nano state, the team colour
   of a *pixel* — none of that is a property of the template, so none of it is
   baked. A hidden piece arrives at the shader as an all-zero matrix and
   collapses onto the model origin; that is the whole mechanism, and it is why
   the bake can be per type at all. */

#include "tagpu_scene.h"            /* first: the wiki instance's names and sizes */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "tagpu_model3do.h"
#include "tagpu_addr.h"   /* tagpu_user_top: the range filters' upper end */
#include "tagpu_posebake.h"
#include "tagpu_render3do.h"
#include "tagpu_packet.h"   /* the piece run the bake keys on */
#include "tagpu_vk.h"       /* tagpu_vk_armed(): whether to pay for the mirrors */
#include "tagpu_log.h"

/* The two cache sizes and their keeps are tagpu_posebake.h's, which says why.
   Entries are allocated as they are baked and kept until evicted, so a session
   pays for the types it has actually drawn: a stock model bakes to ~2000
   vertices, 64 KB of geometry and 40 KB of material stream with their mirrors,
   so a material table at its keep is ~43 MB -- a 10-player game's cost, not a
   1v1's -- and a level whose busiest frame draws more streams than the keep
   holds that frame's worth until it ends. */
#define PB_MAXGEOM  TAGPU_PB_MAXGEOM
#define PB_MAXMAT   TAGPU_PB_MAXMAT
/* The vertices one model may bake to, its three ranges together: a sanity bound,
   and the most the unit pass draws of one stream (tagpu_vk_unit.c). The largest of
   the compatibility suite's mods bakes to 87 568 (Escalation's CORMS); a stock
   model to some 2 000. */
#define PB_MAXVERT 262144
#define PB_SCRATCH_MIN 16384     /* the scratch's first size, in vertices */
#define PB_MAXNODEV 4096         /* vertices in one piece: a sanity bound on the template's count */

static int ptr_ok(const void* p) { return (size_t)p > 0x600000u && (size_t)p <= tagpu_user_top(); }

static void blog(const char* s)
{
    tagpu_log(s);
}

/* ---- the lever ---------------------------------------------------------
   The bake runs whether or not `tagpu_posebake.on` exists. The lever only
   carries the `log` token, which writes a line per baked model and per
   material stream. Re-read on the same cadence as the pass's other levers. */
static int s_log, s_polled;

static void lever_read(void)
{
    char v[64];
    DWORD n;
    HANDLE h;
    s_log = 0;
    if (GetFileAttributesA("tagpu_posebake.on") == INVALID_FILE_ATTRIBUTES) return;
    h = CreateFileA("tagpu_posebake.on", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                    NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    n = 0;
    if (ReadFile(h, v, sizeof v - 1, &n, NULL)) {
        v[n] = 0;
        if (strstr(v, "log"))   s_log = 1;
    }
    CloseHandle(h);
}

/* THERE IS NO `check` TOKEN: there is no CPU emitter left to compare the bake
   against. Gates B and D (gpu-posing.md §4 step 6) are the record that the
   bake and the emitter agreed — 0 differing pixels on eleven of twelve scenes.

   `posed_pose` duplicates `pose_accum_body`'s arithmetic, and nothing compares
   the two, so they can be reconciled — but that is its own decision with its
   own risk, not a free tidy. */

/* ---- the caches --------------------------------------------------------- */
static TAGPU_PBGEOM s_geom[PB_MAXGEOM];
static int          s_ngeom;                  /* slots ever used: the high-water mark */
static TAGPU_PBMAT  s_mat[PB_MAXMAT];
/* THE LOOKUP IS A HASH, NOT A SCAN: a unit asks for its two entries every
   frame, and a scan of the table is O(units x entries), which the old table
   sizes kept affordable and the frame bound does not. Chains hold slot + 1, so
   0 ends one and a zeroed table is empty. A geometry entry hashes on its root
   and ghost flag, a material stream on its geometry's slot and its owner; the
   rest of each key is compared in the chain. */
#ifndef PB_HBITS                     /* the wiki's instance sets its own (tagpu_scene.h) */
#define PB_HBITS 16
#endif
#define PB_HSIZE (1u << PB_HBITS)
typedef char pb_chain_fits[(PB_MAXGEOM < 0xFFFF && PB_MAXMAT < 0xFFFF) ? 1 : -1];
static unsigned short s_geomHead[PB_HSIZE], s_geomNext[PB_MAXGEOM];
static unsigned short s_matHead[PB_HSIZE], s_matNext[PB_MAXMAT];
/* the free slots below each high-water mark, the live counts the keeps are
   tested on, and how many streams name each geometry entry (its drop scans
   the material table only when that is not 0) */
static unsigned short s_geomFree[PB_MAXGEOM], s_matFree[PB_MAXMAT];
static int          s_ngeomFree, s_nmatFree, s_geomLive, s_matLive;
static int          s_geomSaid, s_matSaid;    /* the peaks already logged */
static unsigned short s_geomNmat[PB_MAXGEOM];
/* ---- THE VULKAN LANE'S MIRRORS (Phase G, the unit pass) ----
   The bake's own output, copied out of the walk's scratch in the same call,
   once the latch below has armed -- tagpu_posebake.h says why, and
   tagpu_terr.c's `s_mirrorWant` is the pattern. Indexed by the same slot as
   the entry, freed by the same drop. */
static float*       s_geomMirror[PB_MAXGEOM];
static float*       s_matMirror[PB_MAXMAT];
static int          s_mirrorWant;             /* the Vulkan lane asked for them */
/* the WIRE range of a geometry stream, 4 floats a vertex (x, y, z, piece): what the nanoframe
   wire's records are posed from every frame, kept for the entry's life because the stream
   itself is not (tagpu_posebake.h, A STREAM IS HELD UNTIL IT IS SENT) */
static float*       s_geomWire[PB_MAXGEOM];
/* THE STREAMS OWED: the mirrors the consumer has not said it sent, in bytes and in streams.
   tagpu_posebake_unit bakes no further stream while the bytes are at TAGPU_PB_OWEMAX or the
   streams at `s_room`, the buffers the consumer said it can still make
   (tagpu_posebake_room); until it says, nothing bounds the count. */
static size_t       s_owed;
static unsigned     s_owedN;
static unsigned     s_room = ~0u;
static void owe_add(size_t nb) { if (!TAGPU_PB_KEEPSTREAMS) { s_owed += nb; s_owedN++; } }
static void owe_sub(size_t nb) { if (!TAGPU_PB_KEEPSTREAMS) { s_owed -= nb; s_owedN--; } }
static size_t geom_bytes(const TAGPU_PBGEOM* g) { return (size_t)g->nvert * TAGPU_PB_GEOMST * sizeof(float); }
static size_t mat_bytes(const TAGPU_PBMAT* m) { return (size_t)m->nvert * TAGPU_PB_MATST * sizeof(float); }
/* ONE COUNTER FOR BOTH TABLES, so that no geometry serial is ever a material
   serial and a ref handed to the wrong accessor cannot match. It starts at 1:
   0 is "never baked", which is what a zeroed entry reads. */
static unsigned     s_serial = 1;
static unsigned     s_nDrop;                  /* entries dropped, both tables: tagpu_posebake_work */
static int          s_nmat;                   /* slots ever used: the high-water mark */
/* THE BAKE'S OWN FRAME, advanced by every tagpu_posebake_frame, so "stamped
   this frame" means "asked for since the last latch" however the render
   thread's counter moves; nothing but the eviction reads it */
static unsigned     s_frame;
/* THE FRAME'S generations, latched by tagpu_posebake_frame and used by every
   lookup in it. Re-reading them per unit would be a real hazard: the teardown pre
   hook gives up after a timeout and lets the cascade free the templates while a
   render pass is still running, so the generation can move MID-FRAME — and a
   lookup that saw the new one would re-bake from templates 0x42DB90 has just
   freed and stamp the new generation on the result, which is the stale-template
   bug the generation exists to prevent. cache_gen_check latches once per frame
   for exactly this reason, and this matches it. */
static unsigned     s_lvlGen, s_atlasGen;

/* THE BAKE'S SCRATCH: one model at a time, render thread only, and dead when the
   bake that filled it returns. It is the one state the game's instance of this
   file and the wiki's share (tagpu_scene.h says why that is safe): the game's
   object defines it and the wiki's declares it `extern` through PB_SCRATCH, which
   is why it has external linkage and names of its own. */
#ifndef PB_SCRATCH
#define PB_SCRATCH
#endif
PB_SCRATCH float* tagpu_pb_scratch_geom;          /* tagpu_pb_scratch_cap x TAGPU_PB_GEOMST */
PB_SCRATCH float* tagpu_pb_scratch_mat;           /* x TAGPU_PB_MATST */
PB_SCRATCH int tagpu_pb_scratch_cap;              /* vertices each of the two holds */

/* Room for `nv` vertices in the bake's two streams, what they hold kept: 0 past
   PB_MAXVERT or with no memory. GROWN TO THE MODEL, so a game pays address space
   only for the largest model it has drawn. `cap` moves only once both have
   grown, so it never says more than the smallest holds; doubling from a power of
   two lands on PB_MAXVERT, another. */
static int scratch_room(int nv)
{
    int cap = tagpu_pb_scratch_cap ? tagpu_pb_scratch_cap : PB_SCRATCH_MIN;
    void* p;
    if (nv <= tagpu_pb_scratch_cap) return 1;
    if (nv > PB_MAXVERT) return 0;
    while (cap < nv) cap *= 2;
    p = realloc(tagpu_pb_scratch_geom, (size_t)cap * TAGPU_PB_GEOMST * sizeof(float));
    if (!p) return 0;
    tagpu_pb_scratch_geom = (float*)p;
    p = realloc(tagpu_pb_scratch_mat, (size_t)cap * TAGPU_PB_MATST * sizeof(float));
    if (!p) return 0;
    tagpu_pb_scratch_mat = (float*)p;
    tagpu_pb_scratch_cap = cap;
    return 1;
}

/* ---- the one walk ------------------------------------------------------- */
/* Emitted in range order; within a range, piece order, then face order, then
   the fan (or the edge loop). `vi` holds 3 vertex indices for a triangle and 2
   for a line; `slot` holds the fan slots the UV mapping needs (0, k, k+1). */
typedef void (*PB_EMIT)(void* ctx, int range, int p, const char* nd,
                        const int* rv, int nvert, const char* fa, int fvc,
                        const unsigned short* vi, const int* slot, int n);

typedef struct { int badNode, oddFace; } PBWALKSTAT;

static int pb_walk(const char* const* nd, int nparts, int range,
                   PB_EMIT emit, void* ctx, PBWALKSTAT* st)
{
    int p, produced = 0;
    for (p = 0; p < nparts; p++) {
        const char* n = nd[p];
        int nvert, nface, j, j0;
        const char* faces;
        const int* rv;
        if (!ptr_ok(n) || IsBadReadPtr(n, N_CHILD + 4)) { if (st) st->badNode++; continue; }
        nvert = *(const int*)(n + N_VCOUNT);
        nface = *(const int*)(n + N_FCOUNT);
        faces = *(const char* const*)(n + N_FACES);
        rv    = *(const int* const*)(n + N_VERTS);
        /* the emitters' own bounds, so a node they would skip is skipped here */
        if (nvert <= 0) continue;
        if (nvert > PB_MAXNODEV) { if (st) st->badNode++; continue; }
        if (!ptr_ok(rv) || IsBadReadPtr(rv, (SIZE_T)nvert * 12)) { if (st) st->badNode++; continue; }
        if (nface <= 0 || !ptr_ok(faces)) continue;
        if (nface > TAGPU_PBMAXFACE) { if (st) st->badNode++; continue; }
        if (IsBadReadPtr(faces, (SIZE_T)nface * FACE_STRIDE)) { if (st) st->badNode++; continue; }
        /* the engine skips face 0 when the node carries a selection primitive
           in every walk -- the body bake 0x459830 (0x459AA2), the slant
           0x45A610, the wire 0x458FA0 (0x459084..0x459099) -- but the body
           range keeps it here. Which face the loader leaves at index 0 is not
           measured (exe-reverse-engineering.md, "The rasterisers paint only
           faces that run clockwise on screen"); the body's face 0 is drawn
           only if it has a material, and the wire outlines every face it is
           given, so the wire takes the engine's skip. */
        j0 = (range != TAGPU_PB_BODY && *(const int*)(n + N_SELPRIM) != -1) ? 1 : 0;
        for (j = j0; j < nface; j++) {
            const char* fa = faces + j * FACE_STRIDE;
            int fvc = *(const int*)(fa + F_VCOUNT);
            const unsigned short* idx = *(const unsigned short* const*)(fa + F_INDICES);
            /* the emitters' own bound. A face outside it is CONTENT, not
               corruption — 14 of 67 stock models on the pose inventory carry
               one — so it is counted and not called an anomaly. */
            if (fvc < 3 || fvc > 32 || !ptr_ok(idx)) { if (st) st->oddFace++; continue; }
            if (IsBadReadPtr(idx, (SIZE_T)fvc * 2)) { if (st) st->oddFace++; continue; }
            if (range == TAGPU_PB_WIRE) {
                int e;
                for (e = 0; e < fvc; e++) {
                    unsigned short vi[2]; int slot[2];
                    vi[0] = idx[e]; vi[1] = idx[(e + 1) % fvc];
                    slot[0] = e; slot[1] = (e + 1) % fvc;
                    if (vi[0] >= nvert || vi[1] >= nvert) continue;
                    if (emit) emit(ctx, range, p, n, rv, nvert, fa, fvc, vi, slot, 2);
                    produced += 2;
                }
            } else {
                int k;
                for (k = 1; k + 1 < fvc; k++) {
                    unsigned short vi[3]; int slot[3];
                    vi[0] = idx[0];   slot[0] = 0;
                    vi[1] = idx[k];   slot[1] = k;
                    vi[2] = idx[k+1]; slot[2] = k + 1;
                    if (vi[0] >= nvert || vi[1] >= nvert || vi[2] >= nvert) continue;
                    if (emit) emit(ctx, range, p, n, rv, nvert, fa, fvc, vi, slot, 3);
                    produced += 3;
                }
            }
        }
    }
    return produced;
}

/* ---- the geometry bake -------------------------------------------------- */

/* THE ENGINE'S VERTEX NORMAL, per piece: 0x459C70 (the lit rasteriser) walks a
   piece's faces, takes each face's normal from its FIRST THREE vertex indices
   (a face repeating an index gets (0,1,0)), adds it to every vertex the face
   names, and divides each vertex's sum by its count -- no renormalisation, so a
   vertex between differing faces has a normal shorter than 1
   (0x45A0FD..0x45A22A, DISASSEMBLED; exe-reverse-engineering.md "The unit
   shade"). Face 0 is left out of the sums when the piece carries a selection
   primitive, as it is left out of the raster (0x45A13D).

   A rigid transform carries the rest normal to the posed one, and the mean of
   rotated vectors is the rotation of their mean, so the mean is taken here at
   rest and the shader only rotates it.

   THE BOUNDS are pb_walk's own, on the same template pieces in the same call:
   the piece's vertex count is at most PB_MAXNODEV (pb_walk skips a node past
   it), every index is checked against that count before it addresses
   `tagpu_pb_scratch_vn`, and the template's lifetime is the bake's (the level
   generation latched per frame, tagpu_posebake_frame).

   PB_SHADE_SIGN is which side of the winding the engine's normal points to:
   -1 against (V1-V0)x(V2-V0), MEASURED against the engine's own frames
   (tagpu_gdi.on, Shading on vs off, four structures: mean luminance error
   17-23 with -1, 36-56 with +1). The cross helpers' sign (0x4B6F00, 0x4B6F70)
   is not decoded. */
#define PB_SHADE_SIGN -1.0f

/* one piece's vertex normals: bake scratch, shared as the streams above are */
PB_SCRATCH float tagpu_pb_scratch_vn[PB_MAXNODEV][3];
PB_SCRATCH int   tagpu_pb_scratch_vncnt[PB_MAXNODEV];

typedef struct { int nv; int over; int vnPiece; } PBGEOMCTX;

/* a normal component in [-1, 1] as the GPU's SNORM16: the vertex format
   divides by 32767, so 32767 is exactly 1.0 */
static short snorm16(float x)
{
    if (!(x > -1.0f)) return -32767;
    if (!(x < 1.0f)) return 32767;
    return (short)(x * 32767.0f + (x < 0.0f ? -0.5f : 0.5f));
}

static void piece_vnormals(const char* n, const int* rv, int nvert)
{
    const int nface = *(const int*)(n + N_FCOUNT);
    const char* faces = *(const char* const*)(n + N_FACES);
    int j, k;
    for (k = 0; k < nvert; k++) {
        tagpu_pb_scratch_vn[k][0] = tagpu_pb_scratch_vn[k][1] = tagpu_pb_scratch_vn[k][2] = 0.0f;
        tagpu_pb_scratch_vncnt[k] = 0;
    }
    /* pb_walk's own bound on the face list, taken again because these are
       re-reads of engine memory: a piece it would not walk sums nothing */
    if (nface <= 0 || nface > TAGPU_PBMAXFACE || !ptr_ok(faces) ||
        IsBadReadPtr(faces, (SIZE_T)nface * FACE_STRIDE)) return;
    for (j = (*(const int*)(n + N_SELPRIM) != -1) ? 1 : 0; j < nface; j++) {
        const char* fa = faces + j * FACE_STRIDE;
        const int fvc = *(const int*)(fa + F_VCOUNT);
        const unsigned short* idx = *(const unsigned short* const*)(fa + F_INDICES);
        float f[3] = { 0.0f, 1.0f, 0.0f };
        int bad = 0;
        /* pb_walk's own bounds: a face outside them is not walked, so it is not
           summed either */
        if (fvc < 3 || fvc > 32 || !ptr_ok(idx) || IsBadReadPtr(idx, (SIZE_T)fvc * 2)) continue;
        for (k = 0; k < fvc; k++) if (idx[k] >= nvert) bad = 1;
        if (bad) continue;
        if (idx[0] != idx[1] && idx[1] != idx[2] && idx[2] != idx[0]) {
            const int* a = rv + idx[0] * 3, *b = rv + idx[1] * 3, *c = rv + idx[2] * 3;
            float e1[3], e2[3], x, y, z, nl;
            for (k = 0; k < 3; k++) {
                e1[k] = (float)b[k] / 65536.0f - (float)a[k] / 65536.0f;
                e2[k] = (float)c[k] / 65536.0f - (float)a[k] / 65536.0f;
            }
            x = e1[1]*e2[2] - e1[2]*e2[1];
            y = e1[2]*e2[0] - e1[0]*e2[2];
            z = e1[0]*e2[1] - e1[1]*e2[0];
            nl = sqrtf(x*x + y*y + z*z);
            /* a zero-length cross is a NaN in the engine and poisons every vertex
               the face names; (0,1,0) is the degenerate face's own value */
            if (nl > 1e-6f) { f[0] = PB_SHADE_SIGN * x / nl; f[1] = PB_SHADE_SIGN * y / nl; f[2] = PB_SHADE_SIGN * z / nl; }
        }
        for (k = 0; k < fvc; k++) {
            tagpu_pb_scratch_vn[idx[k]][0] += f[0];
            tagpu_pb_scratch_vn[idx[k]][1] += f[1];
            tagpu_pb_scratch_vn[idx[k]][2] += f[2];
            tagpu_pb_scratch_vncnt[idx[k]]++;
        }
    }
    for (k = 0; k < nvert; k++) {
        if (tagpu_pb_scratch_vncnt[k] > 0) {
            const float inv = 1.0f / (float)tagpu_pb_scratch_vncnt[k];
            tagpu_pb_scratch_vn[k][0] *= inv;
            tagpu_pb_scratch_vn[k][1] *= inv;
            tagpu_pb_scratch_vn[k][2] *= inv;
        }
        /* a vertex no face names keeps the engine's zeroed sum, whose row is 0
           (0x459F0A..0x459F15; the divide at 0x45A1FF skips a count of 0) */
    }
}

static void geom_emit(void* vctx, int range, int p, const char* nd,
                      const int* rv, int nvert, const char* fa, int fvc,
                      const unsigned short* vi, const int* slot, int n)
{
    PBGEOMCTX* c = (PBGEOMCTX*)vctx;
    float V[3][3], area[3] = { 0.0f, 0.0f, 0.0f };
    const float* cn4[4];
    int haveQ = 0;
    int t, r;
    (void)slot;
    if (c->over) return;
    if (!scratch_room(c->nv + n)) { c->over = 1; return; }
    for (t = 0; t < n; t++)
        for (r = 0; r < 3; r++)
            V[t][r] = (float)rv[vi[t] * 3 + r] / 65536.0f;
    /* THE BODY'S NORMAL IS THE VERTEX'S, not the face's: the engine shades a
       structure per vertex and interpolates across the face (piece_vnormals).
       The table is per piece and the walk is piece by piece, so it is rebuilt
       when the piece changes. Every body corner is `shaded`: whether a piece
       shades at all is the piece's own flag, read in the shader off the pose. The
       slant is drawn on the neutral row with a level normal, exactly as
       emit_slant_at writes it; the wire is drawn on the neutral row too, and
       its normal slots carry its FACE's vector area instead, which WVS turns
       into 0x4C0820's facing test (tagpu_posedraw.c). */
    if (range == TAGPU_PB_BODY && c->vnPiece != p) {
        piece_vnormals(nd, rv, nvert);
        c->vnPiece = p;
    }
    /* A QUAD'S FOUR CORNER NORMALS, in the face's own index order, ride on
       every vertex of the face: the fragment stage blends the four corners'
       intensities over the quad's frame (quad_frame), which is how the engine's
       row-by-row rasteriser spreads them, where two triangles would each take a
       plane through three. Any other face carries its own vertex's normal four
       times, and the fragment stage does not read them. The fourth corner is
       bounded here: the walk bounds only the three the triangle names. */
    if (range == TAGPU_PB_BODY && fvc == 4) {
        const unsigned short* fi = *(const unsigned short* const*)(fa + F_INDICES);
        if (ptr_ok(fi) && fi[0] < nvert && fi[1] < nvert && fi[2] < nvert && fi[3] < nvert) {
            for (t = 0; t < 4; t++) cn4[t] = tagpu_pb_scratch_vn[fi[t]];
            haveQ = 1;
        }
    }
    /* THE FACE'S VECTOR AREA, sum of (v_i - v_0) x (v_i+1 - v_0) over its
       vertices in index order: projected, it is the polygon's own signed
       area, which is what decides whether 0x4C0820 lights its rows. A face
       naming a vertex past the piece's count is left at zero, which no
       edge of it survives. */
    if (range == TAGPU_PB_WIRE) {
        const unsigned short* fi = *(const unsigned short* const*)(fa + F_INDICES);
        int okf = ptr_ok(fi) && fvc >= 3;
        area[0] = area[1] = area[2] = 0.0f;
        for (t = 0; okf && t < fvc; t++) okf = fi[t] < nvert;
        for (t = 1; okf && t + 1 < fvc; t++) {
            float a[3], b[3];
            for (r = 0; r < 3; r++) {
                a[r] = (float)(rv[fi[t] * 3 + r] - rv[fi[0] * 3 + r]) / 65536.0f;
                b[r] = (float)(rv[fi[t + 1] * 3 + r] - rv[fi[0] * 3 + r]) / 65536.0f;
            }
            area[0] += a[1] * b[2] - a[2] * b[1];
            area[1] += a[2] * b[0] - a[0] * b[2];
            area[2] += a[0] * b[1] - a[1] * b[0];
        }
    }
    for (t = 0; t < n; t++) {
        float* o = tagpu_pb_scratch_geom + (size_t)(c->nv + t) * TAGPU_PB_GEOMST;
        short q[12];
        int k;
        o[0] = V[t][0]; o[1] = V[t][1]; o[2] = V[t][2];
        if (range == TAGPU_PB_BODY) {
            o[3] = tagpu_pb_scratch_vn[vi[t]][0];
            o[4] = tagpu_pb_scratch_vn[vi[t]][1];
            o[5] = tagpu_pb_scratch_vn[vi[t]][2];
            o[7] = (float)TAGPU_PBF_SHADED;
        } else if (range == TAGPU_PB_WIRE) {
            o[3] = area[0]; o[4] = area[1]; o[5] = area[2];
            o[7] = 0.0f;
        } else {
            o[3] = 0.0f; o[4] = 1.0f; o[5] = 0.0f;
            o[7] = 0.0f;
        }
        o[6] = (float)p;
        for (k = 0; k < 4; k++) {
            const float* src = haveQ ? cn4[k] : &o[3];
            q[k * 3 + 0] = snorm16(src[0]);
            q[k * 3 + 1] = snorm16(src[1]);
            q[k * 3 + 2] = snorm16(src[2]);
        }
        memcpy(o + 8, q, sizeof q);
    }
    c->nv += n;
}

/* the parent links and the accumulated rest offsets, off the template — the
   same walk `pose_accum_body` does per unit per frame, done once per type */
static void bake_topology(TAGPU_PBGEOM* g, const char* const* nd, int nparts)
{
    int i, pass, left;
    for (i = 0; i < nparts; i++) { g->parent[i] = -1; g->done[i] = 0; }
    for (i = 0; i < nparts; i++) {
        const char* ch = *(const char* const*)(nd[i] + N_CHILD);
        int sib, k;
        for (sib = 0; sib < nparts && ptr_ok(ch); sib++) {
            for (k = 0; k < nparts; k++)
                if (nd[k] == ch) { if (g->parent[k] < 0) g->parent[k] = (short)i; break; }
            if (IsBadReadPtr(ch, N_SIB + 4)) break;
            ch = *(const char* const*)(ch + N_SIB);
        }
    }
    left = nparts;
    for (pass = 0; pass < nparts && left > 0; pass++) {
        for (i = 0; i < nparts; i++) {
            const int* off;
            int k;
            if (g->done[i] || (g->parent[i] >= 0 && !g->done[g->parent[i]])) continue;
            off = (const int*)(nd[i] + N_OFF);
            for (k = 0; k < 3; k++)
                g->restOff[i][k] = (g->parent[i] < 0 ? 0.0f : g->restOff[g->parent[i]][k])
                                 + (float)off[k] / 65536.0f;
            g->done[i] = 1;
            left--;
        }
    }
    /* a piece whose parent link never resolved is the piece tree's problem, not
       the renderer's: it is left at rest (gpu-posing.md §3, "degrade inside the
       unit") and counted as an anomaly so the model says so once */
    for (i = 0; i < nparts; i++) if (!g->done[i]) g->orphan++;
}

static unsigned pb_hash(unsigned a, unsigned b)
{
    return ((a ^ (b * 0x9E3779B9u)) * 0x85EBCA6Bu) >> (32 - PB_HBITS);
}

static unsigned geom_bucket(const TAGPU_PBGEOM* g)
{
    return pb_hash((unsigned)(size_t)g->root, (unsigned)g->ghost);
}

static unsigned mat_bucket(const TAGPU_PBMAT* m)
{
    return pb_hash((unsigned)(m->geom - s_geom), (unsigned)m->owner ^ m->akeyHash);
}

static void chain_unlink(unsigned short* head, unsigned short* next, unsigned b, int k)
{
    unsigned short* at = &head[b];
    while (*at && *at != (unsigned short)(k + 1)) at = &next[*at - 1];
    if (*at) *at = next[k];
    next[k] = 0;
}

static void mat_drop(int i)
{
    TAGPU_PBMAT* m = &s_mat[i];
    if (!m->geom) return;
    chain_unlink(s_matHead, s_matNext, mat_bucket(m), i);
    s_geomNmat[m->geom - s_geom]--;
    if (s_matMirror[i]) {
        owe_sub(mat_bytes(m));
        free(s_matMirror[i]); s_matMirror[i] = NULL;
    }
    free(m->akey);
    memset(m, 0, sizeof *m);
    s_matFree[s_nmatFree++] = (unsigned short)i;
    s_matLive--;
    s_nDrop++;
}

/* A material stream is only meaningful against the geometry it was walked
   beside, so dropping a geometry entry drops every stream that names it —
   otherwise the slot is re-baked for another type and a surviving stream would
   match a `geom ==` test against a model it has never seen. */
static void geom_drop(TAGPU_PBGEOM* g)
{
    int i, k = (int)(g - s_geom);
    if (!g->root) return;
    for (i = 0; i < s_nmat && s_geomNmat[k]; i++)
        if (s_mat[i].geom == g) mat_drop(i);
    chain_unlink(s_geomHead, s_geomNext, geom_bucket(g), k);
    /* the mirror goes with the entry, and the serial in it is what stops a
       hand-over published before this from reading the next model's bytes */
    if (s_geomMirror[k]) {
        owe_sub(geom_bytes(g));
        free(s_geomMirror[k]); s_geomMirror[k] = NULL;
    }
    if (s_geomWire[k]) { free(s_geomWire[k]); s_geomWire[k] = NULL; }
    free(g->restOff);                         /* the topology block */
    free((void*)g->animFace);                 /* the animated-face block */
    memset(g, 0, sizeof *g);
    s_geomFree[s_ngeomFree++] = (unsigned short)k;
    s_geomLive--;
    s_nDrop++;
}

/* THE SLOT A NEW ENTRY TAKES (tagpu_posebake.h says why). At the keep, the
   least recently used entry this frame has not asked for is evicted first;
   then a free slot, and a new one above the high-water mark only when there is
   none. Every entry this frame asks for is stamped with s_frame, a frame asks
   for at most TAGPU_PB_FRAMEMAX, and the table holds that many: so a table
   with every slot live has an unstamped entry to evict, a table with a slot
   not live has a free one, and the -1 is unreachable. The drop frees mirrors
   the Vulkan unit pass reads on the render thread, and every caller is on it. */
static int geom_slot(void)
{
    int i, worst = -1;
    if (s_geomLive >= TAGPU_PB_KEEPGEOM) {
        for (i = 0; i < s_ngeom; i++)
            if (s_geom[i].root && s_geom[i].lastFrame != s_frame &&
                (worst < 0 || s_geom[i].lastFrame < s_geom[worst].lastFrame)) worst = i;
        if (worst >= 0) geom_drop(&s_geom[worst]);
    }
    if (s_ngeomFree) return s_geomFree[--s_ngeomFree];
    if (s_ngeom < PB_MAXGEOM) return s_ngeom++;
    return -1;
}

static int mat_slot(void)
{
    int i, worst = -1;
    if (s_matLive >= TAGPU_PB_KEEPMAT) {
        for (i = 0; i < s_nmat; i++)
            if (s_mat[i].geom && s_mat[i].lastFrame != s_frame &&
                (worst < 0 || s_mat[i].lastFrame < s_mat[worst].lastFrame)) worst = i;
        if (worst >= 0) mat_drop(worst);
    }
    if (s_nmatFree) return s_matFree[--s_nmatFree];
    if (s_nmat < PB_MAXMAT) return s_nmat++;
    return -1;
}

/* the -1 above, which the bound makes unreachable, said once if it ever is */
static int s_saidFull;

static void say_full(const char* table)
{
    char b[160];
    if (s_saidFull) return;
    s_saidFull = 1;
    _snprintf(b, sizeof b, "posebake: the %s cache is full of entries this frame asked for "
              "(%u a frame is the bound) - the unit is not drawn", table,
              (unsigned)TAGPU_PB_FRAMEMAX);
    b[sizeof b - 1] = 0;
    blog(b);
}

/* THE ANIMATED-FACE LIST (TAGPU_PBGEOM.animFace): the body walk's faces with
   FF_ANIM set and FF_TEAM clear, each once -- the walk hands a face back once a
   fan triangle, consecutively. These are exactly the faces the binder 0x42A140
   registers in the engine's list (0x42A22F..0x42A234 skips a team face), so each
   has an entry there keyed by its address + 0x10. */
typedef struct {
    int n, cap, nomem;
    const char** face;
    unsigned char* piece;
} PBANIMCTX;

static void anim_emit(void* vctx, int range, int p, const char* nd,
                      const int* rv, int nvert, const char* fa, int fvc,
                      const unsigned short* vi, const int* slot, int n)
{
    PBANIMCTX* c = (PBANIMCTX*)vctx;
    const unsigned fl = *(const unsigned*)(fa + F_FLAGS);
    (void)range; (void)nd; (void)rv; (void)nvert; (void)fvc; (void)vi; (void)slot; (void)n;
    if ((fl & (FF_ANIM | FF_TEAM)) != FF_ANIM) return;
    if (c->n && c->face[c->n - 1] == fa) return;
    if (c->nomem) return;
    if (c->n == c->cap) {
        /* bounded by the walk: one entry a face, and pb_walk takes at most
           TAGPU_PBMAXFACE faces a piece, so nparts x TAGPU_PBMAXFACE */
        const int want = c->cap ? c->cap * 2 : 64;
        const char** nf = (const char**)realloc((void*)c->face, (size_t)want * sizeof *nf);
        unsigned char* np;
        if (!nf) { c->nomem = 1; return; }
        c->face = nf;
        np = (unsigned char*)realloc(c->piece, (size_t)want);
        if (!np) { c->nomem = 1; return; }
        c->piece = np;
        c->cap = want;
    }
    c->face[c->n] = fa;
    c->piece[c->n] = (unsigned char)p;
    c->n++;
}

static TAGPU_PBGEOM* geom_bake(const char* const* nd, int nparts, unsigned lvl,
                               int ghost)
{
    PBGEOMCTX c; PBWALKSTAT st;
    TAGPU_PBGEOM* g;
    unsigned char* topo;
    int r, slot;
    char b[192];
    c.nv = 0; c.over = 0; c.vnPiece = -1; st.badNode = 0; st.oddFace = 0;
    slot = geom_slot();
    if (slot < 0) { say_full("geometry"); return NULL; }
    g = &s_geom[slot];
    memset(g, 0, sizeof *g);
    /* the topology, nparts entries of each array in one block: restOff first
       for its alignment, then parent, then done */
    topo = (unsigned char*)malloc((size_t)nparts * (sizeof(float[3]) + sizeof(short) + 1));
    if (!topo) {
        s_geomFree[s_ngeomFree++] = (unsigned short)slot;
        return NULL;
    }
    g->restOff = (float (*)[3])(void*)topo;
    g->parent = (short*)(void*)(topo + (size_t)nparts * sizeof(float[3]));
    g->done = (unsigned char*)(g->parent + nparts);
    g->root = nd[0]; g->levelGen = lvl; g->nparts = nparts;
    g->ghost = ghost;
    {
        const unsigned b = geom_bucket(g);
        s_geomNext[slot] = s_geomHead[b];
        s_geomHead[b] = (unsigned short)(slot + 1);
    }
    s_geomLive++;
    for (r = 0; r < TAGPU_PB_NRANGE; r++) {
        g->first[r] = c.nv;
        pb_walk(nd, nparts, r, geom_emit, &c, r == 0 ? &st : NULL);
        g->count[r] = c.nv - g->first[r];
    }
    g->badNode = st.badNode; g->oddFace = st.oddFace;
    bake_topology(g, nd, nparts);
    {
        PBANIMCTX a;
        a.n = 0; a.cap = 0; a.nomem = 0; a.face = NULL; a.piece = NULL;
        pb_walk(nd, nparts, TAGPU_PB_BODY, anim_emit, &a, NULL);
        if (a.n && !a.nomem) {
            unsigned char* blk = (unsigned char*)malloc((size_t)a.n * (sizeof(char*) + 1));
            /* no block: the model keeps frame 0 on every face, as before the
               list existed, rather than failing its bake */
            if (blk) {
                g->animFace = (const char**)(void*)blk;
                g->animPiece = blk + (size_t)a.n * sizeof(char*);
                memcpy(g->animFace, a.face, (size_t)a.n * sizeof(char*));
                memcpy(g->animPiece, a.piece, (size_t)a.n);
                g->nanim = a.n;
            }
        }
        if (a.n && !g->nanim) {
            _snprintf(b, sizeof b, "posebake: root=%p: no memory for its animated-face "
                      "list; its %d animated faces show frame 0", (const void*)nd[0], a.n);
            blog(b);
        }
        free((void*)a.face); free(a.piece);
    }
    if (c.over) {
        _snprintf(b, sizeof b,
                  "posebake: REFUSED root=%p — %d pieces bake past the %d-vertex bound, "
                  "or past the memory there is",
                  (const void*)nd[0], nparts, PB_MAXVERT);
        blog(b);
        /* KEEP THE ENTRY, marked. Dropping it would leave `root == NULL`, which
           the lookup never matches — so the next frame would miss, take a fresh
           slot and walk the whole model again, once per frame for the life of
           the level, and log this line with it. Remembering the refusal costs
           one flag. The entry is dropped by the ordinary generation checks like any
           other, so a level change re-tries. */
        g->refused = 1;
        g->nvert = 0;
        g->lastFrame = s_frame;
        return NULL;
    }
    g->nvert = c.nv;
    g->serial = s_serial++;
    /* THE BAKE IS THE PASS, AND THE MIRROR IS WHERE IT LANDS. `c` above is the
       walk's own scratch; the mirror takes it verbatim, in the same call, so
       there is no second evaluation of the bake to drift from the first. It is
       the only destination the bake has: the Vulkan unit pass reads it through
       `tagpu_posebake_geom_mirror`. A refused malloc leaves the slot NULL,
       which the accessor reports as "no mirror" and the Vulkan pass stands
       down on, visibly. */
    /* A MODEL WITH NO BODY IS DRAWN BY NOBODY -- every caller leaves it out -- so it takes no
       stream: one would be owed for as long as the model is asked for (`s_owed`). */
    if (s_mirrorWant && c.nv > 0 && g->count[TAGPU_PB_BODY] > 0) {
        size_t nb = (size_t)c.nv * TAGPU_PB_GEOMST * sizeof(float);
        const int w0 = g->first[TAGPU_PB_WIRE], wn = g->count[TAGPU_PB_WIRE];
        s_geomMirror[slot] = (float*)malloc(nb);
        if (s_geomMirror[slot]) {
            memcpy(s_geomMirror[slot], tagpu_pb_scratch_geom, nb);
            owe_add(nb);
        }
        if (wn > 0 && w0 >= 0 && w0 <= c.nv - wn) {
            float* w = (float*)malloc((size_t)wn * TAGPU_PB_WIREST * sizeof(float));
            int v;
            for (v = 0; w && v < wn; v++) {
                const float* gv = tagpu_pb_scratch_geom + (size_t)(w0 + v) * TAGPU_PB_GEOMST;
                float* o = w + (size_t)v * TAGPU_PB_WIREST;
                o[0] = gv[0]; o[1] = gv[1]; o[2] = gv[2]; o[3] = gv[6];
                o[4] = gv[3]; o[5] = gv[4]; o[6] = gv[5];
            }
            s_geomWire[slot] = w;
        }
    }
    if (s_log) {
        _snprintf(b, sizeof b,
                  "posebake: root=%p %d piece(s) -> %d vert (body %d, slant %d, wire %d) odd-faces=%d",
                  (const void*)nd[0], nparts, g->nvert,
                  g->count[TAGPU_PB_BODY], g->count[TAGPU_PB_SLANT], g->count[TAGPU_PB_WIRE],
                  g->oddFace);
        blog(b);
    }
    /* ...but these two ARE anomalies, and they get a line whether or not the
       lever asked for logging: nothing in stock content produces either */
    if (g->badNode || g->orphan) {
        _snprintf(b, sizeof b,
                  "posebake: root=%p ANOMALY — %d piece(s) left out (an array does not read, "
                  "or a count is past its bound), %d whose parent link never resolved (left at rest)",
                  (const void*)nd[0], g->badNode, g->orphan);
        blog(b);
    }
    return g;
}

/* ---- the material stream ------------------------------------------------ */
typedef struct { int nv; int owner; int nskip; int anom; int over; int defer;
                 const TAGPU_PBGEOM* g; const unsigned char* akey;
                 int anext; } PBMATCTX;   /* anext: where the next list entry is looked for */

/* THE FRAME ONE ANIMATED FACE SHOWS in the stream being baked: its byte of the
   key, found by the face's place in the geometry's list. A face not in the list
   -- a team face, a plain texture -- is frame 0, as is every face of the NULL
   key. The body walk meets the list's faces in the list's order, each once a
   fan triangle, so the entry is the last one found or the next; the scan
   over the whole list is only for a face out of that order. */
static int mat_anim(PBMATCTX* c, const char* fa)
{
    const TAGPU_PBGEOM* g = c->g;
    int j = -1, k;
    if (!c->akey) return 0;
    /* anim_emit's test: a face it did not list is not looked for */
    if ((*(const unsigned*)(fa + F_FLAGS) & (FF_ANIM | FF_TEAM)) != FF_ANIM) return 0;
    if (c->anext > 0 && g->animFace[c->anext - 1] == fa) j = c->anext - 1;
    else if (c->anext < g->nanim && g->animFace[c->anext] == fa) j = c->anext;
    else for (k = 0; k < g->nanim; k++) if (g->animFace[k] == fa) { j = k; break; }
    if (j < 0) return 0;
    c->anext = j + 1;
    return c->akey[j] == TAGPU_PB_ANIM_NONE ? TAGPU_R3D_ANIM_NONE : (int)c->akey[j];
}

/* A TEXTURED QUAD'S OWN FRAME, which is what lets the fragment stage map it
   per pixel. The engine pins a quad's four corners to the frame's four
   (0x4C8760) and fills between them; two triangles with affine uv bend the
   texture along the diagonal of every quad that is not a parallelogram (a
   solar collector's opened panels). The fragment stage inverts the bilinear
   map P(s,t) = P0 + s e + t f + s t (P2 - P1 - P3 + P0) instead, in the frame
   where P0 = (0,0), P1 = (1,0), P3 = (0,1) and P2 = (a,b): each corner carries
   its point in that frame and the rasteriser interpolates it. That is exact
   because every step from the rest vertices to the screen is affine -- the
   piece transform is rigid, the engine's projection (px = x, py = -z - y/2)
   is linear, the zoom is a scale -- and an affine map moves (s,t) nowhere, so
   the mapping belongs to the model and does not swim as it turns.

   (a,b) is the least-squares fit of P2 - P0 on e = P1 - P0 and f = P3 - P0:
   exact for a planar quad. For one that is not, the two triangles still agree
   along their shared diagonal, since both carry P2's point.

   Returns 0 -- the face keeps its per-triangle uv -- unless the quad is convex
   in that frame (a > 0, b > 0, a + b > 1). The bilinear map's Jacobian is
   1 + s(b-1) + t(a-1), which is 1, b, a and a + b - 1 at the four corners and
   linear between them: convex is exactly "one-to-one over the face", and it
   is what makes the root the fragment stage takes (tagpu_native.c
   `taQuadST`) the only one on the face.
   The margin keeps a quad that has all but folded into a triangle, whose
   texture pinches to a point, on the triangles. The corners are bounded
   against the node's vertex count here: the walk bounds only the three
   corners of the triangle it hands over. */
static int quad_frame(const int* rv, int nvert, const char* fa, float* qa, float* qb)
{
    const unsigned short* idx = *(const unsigned short* const*)(fa + F_INDICES);
    float P[4][3], e[3], f[3], d[3];
    float ee = 0.0f, ff = 0.0f, ef = 0.0f, de = 0.0f, df = 0.0f, det, a, b;
    int k, r;
    for (k = 0; k < 4; k++) {
        if (idx[k] >= nvert) return 0;
        for (r = 0; r < 3; r++) P[k][r] = (float)rv[idx[k] * 3 + r] / 65536.0f;
    }
    for (r = 0; r < 3; r++) {
        e[r] = P[1][r] - P[0][r]; f[r] = P[3][r] - P[0][r]; d[r] = P[2][r] - P[0][r];
        ee += e[r] * e[r]; ff += f[r] * f[r]; ef += e[r] * f[r];
        de += d[r] * e[r]; df += d[r] * f[r];
    }
    det = ee * ff - ef * ef;
    if (!(det > 1e-6f * ee * ff)) return 0;       /* e and f (nearly) parallel */
    a = (de * ff - df * ef) / det;
    b = (df * ee - de * ef) / det;
    if (!(a > 1.0f / 64.0f && b > 1.0f / 64.0f && a + b > 1.0f + 1.0f / 64.0f)) return 0;
    *qa = a; *qb = b;
    return 1;
}

static void mat_emit(void* vctx, int range, int p, const char* nd,
                     const int* rv, int nvert, const char* fa, int fvc,
                     const unsigned short* vi, const int* slot, int n)
{
    PBMATCTX* c = (PBMATCTX*)vctx;
    float uv[4], ckf = -1.0f, colv = 0.0f, qa = 1.0f, qb = 1.0f;
    int hasTex = 0, skip = 0, quad = 0, t;
    (void)p; (void)nd; (void)vi;
    /* the geometry walk bounded itself and the two are supposed to agree, but
       the check that says so runs after this loop — so bound it here as well
       rather than trusting the invariant with the scratch buffer */
    if (c->over || !scratch_room(c->nv + n)) { c->over = 1; return; }
    /* The slant and the wire take no material from the face at all: the slant
       raster 0x4C1000 flat-fills every face it is given, and the wire 0x458FA0
       outlines every face of a visible piece in the nanoframe's animated blue,
       a per-unit uniform, whatever the face's material. */
    if (range == TAGPU_PB_BODY) {
        const int anim = mat_anim(c, fa);
        const char* tg = tagpu_r3d_face_texframe(fa, c->owner, anim);
        const int got = tg ? tagpu_r3d_atlas_uv(tg, uv, &ckf) : 0;
        if (got > 0) hasTex = 1;
        /* DEFERRED past the allowance: the bake is refused below, so this face
           is never baked flat for want of a texel that arrives next frame */
        if (got < 0) c->defer = 1;
        if (!hasTex) {
            /* a live textured face whose anim state names no frame: 0x4B7EE0
               returns 0 and the rasteriser paints nothing, so it takes no flat
               colour. A flat face fills whatever its anim state says: the
               bake tests the flat bit first (tagpu_render3do.c `face_colour`). */
            const int flat = (*(const unsigned*)(fa + F_FLAGS) & FF_FLAT) != 0;
            int fc = (anim == TAGPU_R3D_ANIM_NONE && !flat) ? -1 : tagpu_r3d_face_colour(fa);
            /* neither a texture the atlas has nor a flat colour: the engine's
               rasteriser paints nothing for this face and neither do we. It is
               baked and collapsed, so the two buffers stay the same length
               (gpu-posing.md §4). */
            if (fc < 0) {
                skip = 1;
                c->nskip += n;
                /* counted once a face: it comes back once per fan triangle,
                   and an anomaly is a fact about the FACE */
                if (slot[0] == 0 && slot[1] == 1) c->anom++;
            }
            else        colv = (float)fc / 255.0f;
        }
    }
    if (range == TAGPU_PB_BODY && hasTex && fvc == 4)
        quad = quad_frame(rv, nvert, fa, &qa, &qb);
    for (t = 0; t < n; t++) {
        float* o = tagpu_pb_scratch_mat + (size_t)(c->nv + t) * TAGPU_PB_MATST;
        if (range == TAGPU_PB_BODY && hasTex) {
            /* the fan's corner onto the quad's four UV corners; a face of more
               than four spreads its corners over the four */
            int cc = fvc <= 4 ? slot[t] : slot[t] * 4 / fvc;
            o[0] = (cc == 1 || cc == 2) ? uv[2] : uv[0];
            o[1] = (cc >= 2)            ? uv[3] : uv[1];
            o[2] = 0.0f; o[3] = ckf;
        } else {
            o[0] = -1.0f; o[1] = -1.0f;          /* the flat path              */
            o[2] = (range == TAGPU_PB_BODY) ? colv : 0.0f;
            /* -1 marks a body face's colour as the composite's, which the
               fragment stage tests against the key; the other ranges cast
               from geometry, whatever the composite holds */
            o[3] = (range == TAGPU_PB_BODY) ? -1.0f : 0.0f;
        }
        o[4] = skip ? 1.0f : 0.0f;
        if (quad) {
            /* corner 0 (0,0), 1 (1,0), 2 (a,b), 3 (0,1): quad_frame's frame */
            o[5] = slot[t] == 1 ? 1.0f : slot[t] == 2 ? qa : 0.0f;
            o[6] = slot[t] == 3 ? 1.0f : slot[t] == 2 ? qb : 0.0f;
            o[7] = qa; o[8] = qb;
            o[9] = uv[0]; o[10] = uv[1]; o[11] = uv[2]; o[12] = uv[3];
        } else {
            o[5] = 0.0f; o[6] = 0.0f; o[7] = 1.0f; o[8] = 1.0f;
            o[9] = o[10] = o[11] = o[12] = -1.0f;
        }
    }
    c->nv += n;
}

static TAGPU_PBMAT* mat_bake(const TAGPU_PBGEOM* g, const char* const* nd,
                             int owner, unsigned atlasGen, unsigned lvl,
                             const unsigned char* akey, unsigned akeyHash)
{
    PBMATCTX c;
    TAGPU_PBMAT* m;
    unsigned char* keep = NULL;
    int r, slot;
    char b[192];
    c.nv = 0; c.owner = owner; c.nskip = 0; c.anom = 0; c.over = 0; c.defer = 0;
    c.g = g; c.akey = akey; c.anext = 0;
    for (r = 0; r < TAGPU_PB_NRANGE; r++)
        pb_walk(nd, g->nparts, r, mat_emit, &c, NULL);
    /* A FACE WHOSE TEXTURE WAITS FOR THE ALLOWANCE (tagpu_r3d_atlas_uv's -1):
       no material this frame, so the unit is not drawn, and the next frame
       bakes it again with the faces that painted here already in the atlas
       and the rest first in line (tagpu_gaf.h `budget`). Not an anomaly, so
       no line: the atlas logs the deferral. */
    if (c.defer) return NULL;
    /* THE INVARIANT the split rests on. If this ever fires, the two walks have
       drifted apart and the material stream would be read against the wrong
       vertices — refuse rather than publish a stream that lies. */
    if (c.over || c.nv != g->nvert) {
        _snprintf(b, sizeof b,
                  "posebake: REFUSED material root=%p owner=%d — %d vertices against the "
                  "geometry's %d; the two walks disagree",
                  (const void*)g->root, owner, c.nv, g->nvert);
        blog(b);
        /* THE GEOMETRY'S STREAM HAS NO RECORD TO RIDE while this stands, and the model is
           asked for every frame it is in view, so it would be owed for good and count
           against the bake of every other type. It is given up; a material that does bake
           later makes a record, the consumer finds no stream and says so, and both are
           baked again. */
        {
            const int gk = (int)(g - s_geom);
            if (s_geomMirror[gk]) {
                owe_sub(geom_bytes(g));
                free(s_geomMirror[gk]); s_geomMirror[gk] = NULL;
            }
        }
        return NULL;
    }
    /* the key is the stream's identity: an entry that cannot keep it is not
       made, or the lookup would match it as the frame-0 stream */
    if (akey) {
        keep = (unsigned char*)malloc((size_t)g->nanim);
        if (!keep) return NULL;
        memcpy(keep, akey, (size_t)g->nanim);
    }
    slot = mat_slot();
    if (slot < 0) { free(keep); say_full("material"); return NULL; }
    m = &s_mat[slot];
    memset(m, 0, sizeof *m);
    m->geom = g; m->root = g->root; m->owner = owner; m->atlasGen = atlasGen;
    m->levelGen = lvl;
    m->akey = keep; m->akeyHash = akey ? akeyHash : 0u;
    {
        const unsigned b = mat_bucket(m);
        s_matNext[slot] = s_matHead[b];
        s_matHead[b] = (unsigned short)(slot + 1);
    }
    s_geomNmat[g - s_geom]++;
    s_matLive++;
    m->nvert = c.nv; m->nskip = c.nskip;
    m->serial = s_serial++;
    if (s_mirrorWant && c.nv > 0 && g->count[TAGPU_PB_BODY] > 0) {
        size_t nb = (size_t)c.nv * TAGPU_PB_MATST * sizeof(float);
        s_matMirror[slot] = (float*)malloc(nb);
        if (s_matMirror[slot]) {
            memcpy(s_matMirror[slot], tagpu_pb_scratch_mat, nb);
            owe_add(nb);
        }
    }
    /* WHAT THE VERTEX LAYOUT IS, recorded because the consumer has to
       reproduce it and nothing else in this file states it. Locations 0-3 come
       off the geometry stream (the type's), 4-9 off this material stream -- the
       same split the two mirrors have, so either can be re-baked without
       touching the other. tagpu_vk_unit.c builds its own binding from the two
       mirrors. */
    /* A FACE WITH NO MATERIAL IS ORDINARY, and measuring said so: all 67 models
       of the pose inventory have some (the footprint quad the slant raster
       fills and the body raster does not, among others), 2.7% of every baked
       vertex. The engine's own rasteriser skips them too. So this is a count,
       not a complaint, and it is logged only under `log`. */
    if (s_log) {
        _snprintf(b, sizeof b,
                  "posebake: material root=%p owner=%d atlas gen %u -> %d vert, "
                  "%d face(s) with no material collapsing %d vert",
                  (const void*)g->root, owner, atlasGen, m->nvert, c.anom, m->nskip);
        blog(b);
    }
    return m;
}

void tagpu_posebake_work(unsigned* baked, unsigned* dropped)
{
    *baked = s_serial - 1;
    *dropped = s_nDrop;
}

/* WHAT THE TWO CACHES HOLD, in host memory, said when it has moved and no more often than
   every five seconds: every entry's side blocks, and the streams still owed to the consumer
   (all of them, where the instance keeps its streams). A scene that is settled bakes nothing
   and says nothing; one that keeps baking -- more streams asked for over time than a keep
   holds, each new one evicting one a later frame asks for again -- shows as `baked` growing
   while the counts stand. */
static void held_say(void)
{
    static DWORD lastMs;
    static unsigned lastBaked;
    static size_t lastBytes;
    const DWORD now = GetTickCount();
    size_t gb = 0, mb = 0, st = 0;
    int i, keyed = 0;
    char b[320];

    if (now - lastMs < 5000u) return;
    for (i = 0; i < s_ngeom; i++) {
        const TAGPU_PBGEOM* g = &s_geom[i];
        if (!g->root) continue;
        if (s_geomMirror[i]) st += geom_bytes(g);
        if (s_geomWire[i]) gb += (size_t)g->count[TAGPU_PB_WIRE] * TAGPU_PB_WIREST * sizeof(float);
        gb += (size_t)g->nparts * (sizeof(float[3]) + sizeof(short) + 1);
        if (g->animFace) gb += (size_t)g->nanim * (sizeof(char*) + 1);
    }
    for (i = 0; i < s_nmat; i++) {
        const TAGPU_PBMAT* m = &s_mat[i];
        if (!m->geom) continue;
        if (s_matMirror[i]) st += mat_bytes(m);
        mb += (size_t)(m->nvert ? m->nvert : 1);
        if (m->akey) { mb += (size_t)m->geom->nanim; keyed++; }
    }
    if (gb + mb + st == lastBytes && s_serial - 1 == lastBaked) return;
    lastMs = now; lastBytes = gb + mb + st; lastBaked = s_serial - 1;
    _snprintf(b, sizeof b, "posebake: holding %d geometry entries, %u KB, and %d material "
              "streams, %u KB (%d of them one animation frame's), and %u KB of streams %s - "
              "%u baked and %u dropped since the start", s_geomLive, (unsigned)(gb >> 10),
              s_matLive, (unsigned)(mb >> 10), keyed, (unsigned)(st >> 10),
              TAGPU_PB_KEEPSTREAMS ? "kept" : "not yet sent", s_serial - 1, s_nDrop);
    b[sizeof b - 1] = 0;
    blog(b);
}

/* ---- the four invalidations --------------------------------------------- */
/* level teardown (node pointers are recycled by the next level), the mirror
   latch's first arming (below), an atlas recycle (every UV moves) and the
   owner (part of the material key). The first three are checked here, once per
   frame, because every lookup below is on the render thread inside the native
   pass. */
void tagpu_posebake_frame(unsigned frame_counter, unsigned level_gen)
{
    unsigned lvl = level_gen;
    unsigned agen = tagpu_r3d_atlas_gen();
    int i, dg = 0, dm = 0;
    /* the frame that just ended held more than a keep: said at each new peak,
       so a session that never needs more says nothing */
    if ((s_geomLive > TAGPU_PB_KEEPGEOM && s_geomLive > s_geomSaid) ||
        (s_matLive > TAGPU_PB_KEEPMAT && s_matLive > s_matSaid)) {
        char b[192];
        if (s_geomLive > s_geomSaid) s_geomSaid = s_geomLive;
        if (s_matLive > s_matSaid) s_matSaid = s_matLive;
        _snprintf(b, sizeof b, "posebake: a frame held %d geometry entries and %d material "
                  "streams (keep %d and %d, bound %u each)", s_geomLive, s_matLive,
                  TAGPU_PB_KEEPGEOM, TAGPU_PB_KEEPMAT, (unsigned)TAGPU_PB_FRAMEMAX);
        b[sizeof b - 1] = 0;
        blog(b);
    }
    held_say();
    /* A STREAM OWED FOR AN ENTRY THE FRAME JUST ENDED DID NOT ASK FOR has no consumer left to
       send it -- the consumer sends what the frame's records name -- and would stand against
       TAGPU_PB_OWEMAX for good. The entry goes with it, and is baked again if it is asked for
       again. One the frame did ask for is kept: the consumer was down, or refused the frame,
       and takes it on the first frame it draws. */
    if (!TAGPU_PB_KEEPSTREAMS && s_owed) {
        for (i = 0; i < s_nmat; i++)
            if (s_mat[i].geom && s_matMirror[i] && s_mat[i].lastFrame != s_frame) mat_drop(i);
        for (i = 0; i < s_ngeom; i++)
            if (s_geom[i].root && s_geomMirror[i] && s_geom[i].lastFrame != s_frame)
                geom_drop(&s_geom[i]);
    }
    s_frame++;
    s_lvlGen = lvl; s_atlasGen = agen;
    /* the same 30-frame cadence tagpu_native.on is read on: this is a file
       probe, and one per frame is a syscall nobody asked for */
    if ((frame_counter % 30) == 0 || !s_polled) {
        lever_read(); s_polled = 1;
        /* THE MIRROR LATCH, on the first poll and once. A Vulkan pass runs in
           every process (`tagpu_vk_owns_present()` is always true), so it arms
           unconditionally, and it only ever goes 0 -> 1.

           EVERY ENTRY IS DROPPED ON THE TRANSITION, and that is the point
           rather than a cost: an entry baked before the lane came up has no
           mirror and would never grow one -- the bake is what takes it, and
           nothing re-bakes an entry that is still valid. Dropping them makes
           the next frame re-bake each type as it is asked for, with a mirror,
           instead of leaving the Vulkan pass permanently standing down on
           models that happen to have been on screen first. It costs one
           re-bake of what is visible, once. */
        if (!s_mirrorWant) {
            s_mirrorWant = 1;
            for (i = 0; i < s_nmat; i++)
                if (s_mat[i].geom) { mat_drop(i); dm++; }
            for (i = 0; i < s_ngeom; i++)
                if (s_geom[i].root) { geom_drop(&s_geom[i]); dg++; }
        }
    }
    /* THE STREAMS FIRST: a stream carries its geometry's level, so a level
       change drops every stream here and the geometry drops below find none
       left to scan the material table for */
    for (i = 0; i < s_nmat; i++)
        if (s_mat[i].geom && (s_mat[i].levelGen != lvl ||
                              s_mat[i].atlasGen != agen || !s_mat[i].geom->root)) {
            mat_drop(i); dm++;
        }
    for (i = 0; i < s_ngeom; i++)
        if (s_geom[i].root && s_geom[i].levelGen != lvl) {
            geom_drop(&s_geom[i]); dg++;
        }
    if (dg || dm) {
        char b[160];
        _snprintf(b, sizeof b, "posebake: dropped %d material and %d geometry — level %u, atlas %u",
                  dm, dg, lvl, agen);
        blog(b);
    }
}

/* ---- the Vulkan lane's mirrors ------------------------------------------
   The contract, and the whole lifetime argument, is in tagpu_posebake.h. Both
   accessors do the same three things: bound the pointer against the array it
   must be in, check that it lands ON an entry rather than inside one, and only
   then compare the serial. A pointer from an evicted and re-baked slot fails
   the third; a pointer from anywhere else fails the first two. */
static int in_table(const void* p, const void* base, size_t stride, int n)
{
    size_t off;
    if ((const char*)p < (const char*)base) return 0;
    off = (size_t)((const char*)p - (const char*)base);
    if (off % stride) return 0;
    return (int)(off / stride) < n;
}

const float* tagpu_posebake_geom_mirror(const TAGPU_PBGEOM* g, unsigned serial,
                                        int* nvert)
{
    int k;
    if (nvert) *nvert = 0;
    if (!g || !serial) return NULL;
    if (!in_table(g, s_geom, sizeof s_geom[0], PB_MAXGEOM)) return NULL;
    k = (int)(g - s_geom);
    if (g->serial != serial || !s_geomMirror[k] || g->nvert <= 0) return NULL;
    if (nvert) *nvert = g->nvert;
    return s_geomMirror[k];
}

const float* tagpu_posebake_mat_mirror(const TAGPU_PBMAT* m, unsigned serial,
                                       int* nvert)
{
    int k;
    if (nvert) *nvert = 0;
    if (!m || !serial) return NULL;
    if (!in_table(m, s_mat, sizeof s_mat[0], PB_MAXMAT)) return NULL;
    k = (int)(m - s_mat);
    if (m->serial != serial || !s_matMirror[k] || m->nvert <= 0) return NULL;
    if (nvert) *nvert = m->nvert;
    return s_matMirror[k];
}

const float* tagpu_posebake_geom_wire(const TAGPU_PBGEOM* g, unsigned serial, int* nvert)
{
    int k;
    if (nvert) *nvert = 0;
    if (!g || !serial) return NULL;
    if (!in_table(g, s_geom, sizeof s_geom[0], PB_MAXGEOM)) return NULL;
    k = (int)(g - s_geom);
    if (g->serial != serial || !s_geomWire[k]) return NULL;
    if (nvert) *nvert = g->count[TAGPU_PB_WIRE];
    return s_geomWire[k];
}

void tagpu_posebake_geom_sent(const TAGPU_PBGEOM* g, unsigned serial)
{
    int k;
    if (TAGPU_PB_KEEPSTREAMS || !g || !serial) return;
    if (!in_table(g, s_geom, sizeof s_geom[0], PB_MAXGEOM)) return;
    k = (int)(g - s_geom);
    if (g->serial != serial || !s_geomMirror[k]) return;
    owe_sub(geom_bytes(g));
    free(s_geomMirror[k]); s_geomMirror[k] = NULL;
}

void tagpu_posebake_mat_sent(const TAGPU_PBMAT* m, unsigned serial)
{
    int k;
    if (TAGPU_PB_KEEPSTREAMS || !m || !serial) return;
    if (!in_table(m, s_mat, sizeof s_mat[0], PB_MAXMAT)) return;
    k = (int)(m - s_mat);
    if (m->serial != serial || !s_matMirror[k]) return;
    owe_sub(mat_bytes(m));
    free(s_matMirror[k]); s_matMirror[k] = NULL;
}

void tagpu_posebake_geom_lost(const TAGPU_PBGEOM* g, unsigned serial)
{
    if (!g || !serial) return;
    if (!in_table(g, s_geom, sizeof s_geom[0], PB_MAXGEOM)) return;
    if (g->serial != serial || s_geomMirror[g - s_geom]) return;
    geom_drop(&s_geom[g - s_geom]);
}

void tagpu_posebake_mat_lost(const TAGPU_PBMAT* m, unsigned serial)
{
    if (!m || !serial) return;
    if (!in_table(m, s_mat, sizeof s_mat[0], PB_MAXMAT)) return;
    if (m->serial != serial || s_matMirror[m - s_mat]) return;
    mat_drop((int)(m - s_mat));
}

void tagpu_posebake_room(unsigned streams) { s_room = streams; }

void tagpu_posebake_lost_all(void)
{
    int i;
    for (i = 0; i < s_nmat; i++)
        if (s_mat[i].geom && !s_matMirror[i]) mat_drop(i);
    for (i = 0; i < s_ngeom; i++)
        if (s_geom[i].root && !s_geomMirror[i]) geom_drop(&s_geom[i]);
}

/* ---- the lookup --------------------------------------------------------- */
/* THE FRAME OF ONE ANIMATED FACE, out of the packet's table: binary search on
   the face's anim state address, a KEY that is compared and never followed.
   A face the table does not hold (it did not fit this packet, or the engine's
   list does not name it) shows frame 0. A frame the bake's byte cannot carry is
   past every sequence face_texframe accepts (64 frames), so it is NONE. */
static unsigned char anim_frame(const TAGPU_PBANIM* a, const char* fa)
{
    const uint32_t key = (uint32_t)(size_t)(fa + 0x10);
    unsigned lo = 0, hi = a->n;
    while (lo < hi) {
        const unsigned mid = lo + (hi - lo) / 2;
        if (a->tab[mid].state < key) lo = mid + 1;
        else hi = mid;
    }
    if (lo >= a->n || a->tab[lo].state != key) return 0;
    return a->tab[lo].frame >= TAGPU_PB_ANIM_NONE ? (unsigned char)TAGPU_PB_ANIM_NONE
                                                  : (unsigned char)a->tab[lo].frame;
}

/* Grow the key buffer to `need` bytes; 0 when it would not grow, and the unit
   is then drawn from its frame-0 stream. */
static int grow_kb(unsigned char** kb, unsigned* cap, unsigned need)
{
    unsigned char* q = (unsigned char*)realloc(*kb, need);
    if (!q) return 0;
    *kb = q; *cap = need;
    return 1;
}

/* The unit's key into `kb` (g->nanim bytes): a face on a piece the engine drew
   with mode 0 shows its state's frame, every other face frame 0. Returns 0
   when every byte is 0 -- the frame-0 stream, keyed NULL -- else 1 with the
   key's hash. A piece is live when it is visible (P_FLAGS bit0) and the unit's
   class takes it: every piece, or the dont-cache ones (bit1 clear). */
static int anim_key(const TAGPU_PBGEOM* g, const TAGPU_PK_PIECE* pc,
                    const TAGPU_PBANIM* a, unsigned char* kb, unsigned* hash)
{
    int j, any = 0;
    unsigned h = 2166136261u;
    if (!a || !a->tab || !a->n || !g->nanim ||
        !(a->flags & (TAGPU_PK_U_ANIMDC | TAGPU_PK_U_ANIMALL))) return 0;
    for (j = 0; j < g->nanim; j++) {
        const unsigned fl = pc[g->animPiece[j]].flags;
        const int live = (fl & 1u) &&
                         ((a->flags & TAGPU_PK_U_ANIMALL) || !(fl & 2u));
        kb[j] = live ? anim_frame(a, g->animFace[j]) : 0;
        if (kb[j]) any = 1;
        h = (h ^ kb[j]) * 16777619u;
    }
    *hash = h;
    return any;
}

static TAGPU_PBMAT* mat_find(const TAGPU_PBGEOM* g, const char* root, int owner,
                             unsigned agen, const unsigned char* akey, unsigned akeyHash)
{
    const unsigned hh = akey ? akeyHash : 0u;
    unsigned k = s_matHead[pb_hash((unsigned)(g - s_geom), (unsigned)owner ^ hh)];
    for (; k; k = s_matNext[k - 1]) {
        TAGPU_PBMAT* e = &s_mat[k - 1];
        if (e->geom == g && e->root == root && e->owner == owner &&
            e->atlasGen == agen && e->akeyHash == hh &&
            (akey ? e->akey && !memcmp(e->akey, akey, (size_t)g->nanim) : !e->akey))
            return e;
    }
    return NULL;
}

/* No further stream while the consumer owes this many bytes: 1 = wait. Never true where the
   instance keeps its streams, which nothing ever sends. */
static int owe_full(void)
{
    return !TAGPU_PB_KEEPSTREAMS && (s_owed >= (size_t)TAGPU_PB_OWEMAX || s_owedN >= s_room);
}

int tagpu_posebake_unit(const TAGPU_PK_PIECE* pc, int nparts, int owner,
                        int ghost, const TAGPU_PBANIM* anim,
                        const TAGPU_PBGEOM** geomOut, const TAGPU_PBMAT** matOut)
{
    const char* nd[TAGPU_PBMAXPIECE];
    int i;
    unsigned lvl = s_lvlGen, agen = s_atlasGen;   /* the frame's, not a fresh read */
    TAGPU_PBGEOM* g = NULL;
    TAGPU_PBMAT* m = NULL;

    if (geomOut) *geomOut = NULL;
    if (matOut)  *matOut  = NULL;
    /* THE PIECE LIST COMES FROM THE FRAME PACKET. Each entry's
       `node` is the TYPE's Model3DONode — a per-level template the teardown
       cascade frees, which is what this module's fence argument has always
       been about — while a unit's Object3do is per UNIT and could be freed
       under this thread mid-frame. The publisher walked
       the prims on the game thread; nothing here dereferences a unit. */
    if (!pc || nparts <= 0 || nparts > TAGPU_PBMAXPIECE) return 0;
    for (i = 0; i < nparts; i++) {
        nd[i] = (const char*)(size_t)pc[i].node;
        if (!ptr_ok(nd[i]) || IsBadReadPtr(nd[i], N_CHILD + 4)) return 0;
    }
    /* THE KEY IS THE TEMPLATE, NOT THE UNIT — and `ghost` apart. Primitive 0's
       node identifies the tree every unit of the type shares (the same
       identity `pmap_for` uses), and the level generation says the tree is
       still the one it was baked from — a template is freed by the teardown
       cascade, not by any unit's destructor, so nothing else would notice its
       address being handed out again (thread-safe-destruction.md §6a). The
       ghost flag splits the entry in two: the ghost's synthesized run walks
       the tree in its own order, so its geometry stream's piece indices and
       `parent[]` do not line up with a live unit's prim-ordered run, and a
       shared entry would pose a building's parts with the wrong pieces'
       matrices. */
    {
        unsigned k = s_geomHead[pb_hash((unsigned)(size_t)nd[0], (unsigned)ghost)];
        for (; k; k = s_geomNext[k - 1]) {
            TAGPU_PBGEOM* e = &s_geom[k - 1];
            if (e->root == nd[0] && e->levelGen == lvl && e->nparts == nparts &&
                e->ghost == ghost) { g = e; break; }
        }
    }
    if (g && g->refused) { g->lastFrame = s_frame; return 0; }
    if (!g) {
        if (!tagpu_r3d_ready() || owe_full()) return 0;
        g = geom_bake(nd, nparts, lvl, ghost);
        if (!g) return 0;
    }
    g->lastFrame = s_frame;

    {
        /* one byte an animated face; render thread only, like every bake here */
        static unsigned char* kb;
        static unsigned kbCap;
        unsigned kh = 0;
        const unsigned char* key = NULL;
        if ((unsigned)g->nanim <= kbCap || grow_kb(&kb, &kbCap, (unsigned)g->nanim))
            key = anim_key(g, pc, anim, kb, &kh) ? kb : NULL;
        m = mat_find(g, nd[0], owner, agen, key, kh);
        if (!m && !owe_full()) m = mat_bake(g, nd, owner, agen, lvl, key, kh);
        /* A FRAME NOT IN THE ATLAS YET waits for the allowance like any face
           (mat_bake's deferral), and one past the streams owed waits for the
           consumer; the unit is drawn meanwhile from the frame-0 stream, which
           a frame of the same sequence is no worse than */
        if (!m && key) {
            m = mat_find(g, nd[0], owner, agen, NULL, 0);
            if (!m && !owe_full()) m = mat_bake(g, nd, owner, agen, lvl, NULL, 0);
        }
        if (!m) return 0;
    }
    m->lastFrame = s_frame;
    if (geomOut) *geomOut = g;
    if (matOut)  *matOut  = m;
    return 1;
}
