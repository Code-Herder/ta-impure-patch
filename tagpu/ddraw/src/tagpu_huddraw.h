#ifndef TAGPU_HUDDRAW_H
#define TAGPU_HUDDRAW_H
/* tagpu_huddraw -- the replay HUD's ops as the instances tagpu_vk_hud.c draws: the parts as
   textured quads (tagpu_hudlay_expand), the fills, and the text through a glyph atlas this
   module rasterises with stb_truetype. It holds the pass's shaders too (tools/spirv-gen.py reads
   them from here). No Vulkan, and no engine state: RENDER THREAD ONLY, because the glyph atlas is
   this module's and only that thread writes it. */
#include "tagpu_hudart.h"

/* One instance: a quad, drawn as a four-vertex strip, or for a CURVE a strip the vertex stage lays
   along the curve (HUDBATCH.nv). 96 bytes; the vertex input of tagpu_vk_hud.c describes exactly
   these six vec4s, locations 0..5. */
typedef struct {
    float ndc[4];       /* x0, y0, x1, y1 in clip space (y down: no viewport flip); a CURVE's
                           2 / the attachment's width and height in x0, y0                    */
    float px[4];        /* the same, in device pixels: the dot's circle, the shade's box, a
                           rounded box, the grid's box, the cells' unsnapped box; a line's or a
                           curve's two ends; a
                           triangle's first two points; a drop shadow's box; a ring's circle,
                           unsnapped; a chart band's segments j0, j1 and its column; an SDF
                           glyph's grown edge and its distance per unit of the atlas, both in
                           pixels                                                             */
    float uv[4];        /* u0, v0, u1, v1; a drop shadow's offset down in u0 and u1 and its
                           corner radius in v0 and v1; a curve's dash in u0 and u1; the grid's
                           pitch in u0 and u1 and its square's side in v0 and v1; the cells'
                           first cell plus 256 times their count, across in u0 and u1, down in
                           v0 and v1;
                           the stripes' period in u0 and u1 and their slope in v0 and v1; a triangle's
                           third point less its first, in (u0, v0) and (u1, v1) -- an offset,
                           so a group's move of px moves the whole triangle                   */
    float rgba[4];      /* premultiplied; a part's opacity in all four                        */
    float clip[4];      /* x0, y0, x1, y1 in device pixels; x1 < x0: none                     */
    float prm[4];       /* mode (HUDM_*), the shade's or the drop's sigma, a line's or a
                           curve's half width, a ring's depth or a rounded box's radius in
                           pixels, the cells' layer; dim brightness, saturate                 */
} HUDINST;

enum { HUDM_PART, HUDM_SOLID, HUDM_SHADE, HUDM_DOT, HUDM_GLYPH, HUDM_LINE, HUDM_CHART, HUDM_DROP, HUDM_RING, HUDM_TRI,
       HUDM_RRECT, HUDM_CURVE, HUDM_GRID, HUDM_CELLS, HUDM_SDF, HUDM_STRIPE };

/* A HOP_CURVE's pieces: the vertex stage builds its stroke as a strip of HUD_CURVE_SEG + 1 pairs of
   vertices, one pair at each end of a piece (tagpu_huddraw.c) */
#define HUD_CURVE_SEG 24

/* A run of instances drawn with one texture bound: a part's index, HUD_TEX_ATLAS,
   HUD_TEX_CHART or HUD_TEX_CHART_WIKI (the chart's image of slot 0 or 1, THE CHART'S LINES AS
   DATA below), HUD_TEX_LAYER, HUD_TEX_SPRITE (the wiki's sprite sheet, tagpu_wikistate.h),
   HUD_TEX_SIDE (the wiki stage's composed sidebar column, HUD_SIDE_W x HUD_SIDE_H RGBA8, the
   same) or HUD_TEX_BAR (the wiki stage's game frame's two bars, HUD_BAR_W x HUD_BAR_H RGBA8: rows
   0..31 the top bar, 32..63 the bottom bar, tagpu_wikibar.h).
   A fill samples nothing, so it joins whatever run it falls in rather than breaking it -- except
   a HUD_TEX_LAYER run, which holds only groups' composites, since the pass rescales its uv. */
#define HUD_TEX_ATLAS  (-2)
#define HUD_TEX_CHART  (-3)
#define HUD_TEX_LAYER  (-4)
#define HUD_TEX_SPRITE (-5)
#define HUD_TEX_SIDE   (-6)
#define HUD_SIDE_W     128          /* WIKI_SIDE_W: the column's width                        */
#define HUD_SIDE_H     768          /* WIKI_SIDE_ROWS: the most rows a layout may have        */
#define HUD_TEX_BAR    (-7)
#define HUD_BAR_W      2048         /* the widest bar: 16 x WIKISTAGE_MAP, frame x 128 .. Wg - 1 */
#define HUD_BAR_H      64           /* the top bar's 32 rows, then the bottom bar's 32          */
#define HUD_TEX_CHART_WIKI (-8)
/* the tech tree's picture sheet (tagpu_wikistate.c tech_sheet), HUD_TECH_W x HUD_TECH_H RGBA8, its
   pictures' rects named by the op list's `pic`: sampled nearest (HUD_TEX_TECH) or filtered
   (HUD_TEX_TECH_SMOOTH), one image under two samplers */
#define HUD_TEX_TECH        (-9)
#define HUD_TEX_TECH_SMOOTH (-10)
#define HUD_TECH_W 2048
#define HUD_TECH_H 2048
/* the wiki stage's map cells (tagpu_wikistate.h tagpu_wikistate_cells), HUD_CELLS x HUD_CELLS RGBA8:
   a cell's ground shade in rgb and its fog in alpha (0 clear, 1 seen before, 2 unexplored), read
   texel for texel */
#define HUD_TEX_CELLS (-11)
/* `nv` the vertices each of its instances is drawn with: 4, a quad, for every mode but CURVE's,
   2 (HUD_CURVE_SEG + 1); a batch holds instances of one count */
typedef struct { int tex, first, count, nv; } HUDBATCH;

/* A GROUP'S REGION OF THE LAYER IMAGE (tagpu_huddraw.c, THE GROUPS), in its pixels from its top
   left, and its instances: batches b0 .. b0 + nb - 1, drawn into the layer with the attachment's
   viewport and the region as the scissor. */
typedef struct { int x, y, w, h, b0, nb; } HUDLAYREG;

/* The shelf the next region opens on, and the layer's extent so far: one a frame, zeroed before
   its first build and carried through both, so the two layers' groups share one layer image. */
typedef struct { int x, y, h, w_used, h_used; } HUDSHELF;

/* A frame's builds begin: the glyph atlas is emptied here, if a glyph did not fit, and nowhere
   else. THE ORDERING THE TWO LAYERS REST ON: an atlas emptied between a frame's two builds would
   leave the first build's glyphs naming emptied texels; emptied only before the frame's first
   build, both layers' glyphs are of one generation, which the upload rule above covers. Once a
   frame, before its first tagpu_huddraw_build. */
void tagpu_huddraw_begin(void);

/* The instances for layer `layer` of `ops` -- 0 the ops without HOPF_TOP, 1 those with it -- at
   `px` device pixels a unit, the game screen's top-left corner at (`ox`, `oy`) on a `w` x `h`
   attachment. Returns the instance count; `*nb` batches, of which the first `*nmain` are the
   attachment's, holding the first `*nminst` instances, and the rest the groups'. The groups'
   regions are appended to `g` from `*ng` on (room for HUD_MAXGRP in all), packed on `*shelf`,
   whose extent is then the least the layer must be, never more than `w` x `h`; each region's b0
   is an index into `b`. A group's composite is a HUD_TEX_LAYER instance whose uv are the region's
   corners IN LAYER PIXELS, which the pass divides by the size of the image it binds. A group whose
   region does not fit is drawn op by op on the attachment instead, counted in `*unfit`. Glyphs the
   atlas could not take are left out and counted in `*dropped` (the atlas is rebuilt at the next
   frame's tagpu_huddraw_begin). */
int tagpu_huddraw_build(const HUDART* art, const HUDOPS* ops, int layer, float px, int ox, int oy,
                        int w, int h, HUDINST* inst, int cap, HUDBATCH* b, int bcap, int* nb,
                        int* nmain, int* nminst, HUDLAYREG* g, int* ng, HUDSHELF* shelf,
                        int* dropped, int* unfit);

/* THE PARTITION of a frame's builds: `nlist` lists' batches lie in `b` one list after another
   from b[at[0]], list k's `nbatch[k]` of them at at[k], its first `nmain[k]` the attachment's and
   the rest its groups' (tagpu_huddraw_build_list's *nb and *nmain). In place, every list's main
   batches are put first, in list order, then every list's group batches, in list order, and each
   of the `ng` regions in `g` whose b0 names a moved group batch follows it. MAIN BATCHES FIRST,
   THEN GROUPS: the pass draws the attachment's batches as runs, and the layer pass records the
   group runs after the last main batch, so a group batch between two main runs would be drawn on
   the attachment and a b0 left behind would composite another group's region -- silently. Returns
   the index in `b` of the first group batch (the end of the main batches), or -1 when the lists do
   not lie one after another inside [0, nb) or a list's main batches outnumber its batches; `b` is
   then untouched, as it is when `nb` is above HUD_PARTITION_MAX. A list of no batches is skipped
   whatever its `at`. */
#define HUD_PARTITION_MAX 1024      /* the pass's HUD_MAXBATCH (tagpu_vk_hud.c)                */
int tagpu_huddraw_partition(HUDBATCH* b, int nb, const int* at, const int* nmain, const int* nbatch, int nlist,
                            HUDLAYREG* g, int ng);

/* AN OP LIST BY POINTER AND COUNT: the arrays a build reads, which a HUDOPS holds at the replay
   HUD's bounds (HUD_MAXOP) and another list of the same HUDOP/HUDRUN/text layout holds at its own
   -- the in-game wiki's stage, WIKISTAGEOPS, at WIKI_MAXOP. Read only during the build. Every
   index an op carries is checked against these counts: a text whose runs or bytes fall outside
   them, a group past `ngrp` and a HOP_CHART with no `chart` draw nothing. */
typedef struct {
    const HUDOP*    op;
    int             n;
    const HUDRUN*   run;
    int             nrun;
    const char*     text;
    int             ntext;
    const float*    grp;        /* each group's opacity; NULL with ngrp 0: none              */
    int             ngrp;
    const HUDCHART* chart;      /* NULL: no chart                                            */
    int             chart_slot; /* the chart's image its HOP_CHART ops draw from: 0 the replay
                                   HUD's (HUD_TEX_CHART), 1 the wiki stage HUD's
                                   (HUD_TEX_CHART_WIKI); any other value draws no chart      */
    int             watch;      /* an op whose instances the build counts; -1: none          */
    const float*    pic;        /* HOP_PIC: each picture's [u0, v0, u1, v1] on the tech sheet,
                                   u1 <= u0 for a picture not on it; NULL with npic 0: none   */
    int             npic;
} HUDOPLIST;

/* `ops` as a list, its chart in slot 0. */
HUDOPLIST tagpu_huddraw_list(const HUDOPS* ops);

/* tagpu_huddraw_build, of a list; `*watched` (NULL: not asked) the instances op `ops->watch`, one
   of no group, was given on the attachment -- 0 when the cap or the batches had no room left for
   it, or it draws nothing. */
int tagpu_huddraw_build_list(const HUDART* art, const HUDOPLIST* ops, int layer, float px, int ox, int oy,
                             int w, int h, HUDINST* inst, int cap, HUDBATCH* b, int bcap, int* nb,
                             int* nmain, int* nminst, HUDLAYREG* g, int* ng, HUDSHELF* shelf,
                             int* dropped, int* unfit, int* watched);

/* A BUILD READOUT (tagpu_buildtime.h): a bar of how much is built and the time left under it, as
   Beyond All Reason draws them. Lengths are device pixels on the attachment. */
typedef struct {
    float    x, y;              /* the middle of the text                                     */
    float    size;              /* the text's em                                              */
    float    w;                 /* the bar's width, which the rest of the bar follows         */
    float    built;             /* 0 .. 1                                                     */
    float    alpha;
    int      label;             /* the percentage and its striped square, left of the bar     */
    char     text[2][12];       /* the line's two runs, ASCII; both empty: no text            */
    uint32_t rgb[2];            /* each run's colour, 0xRRGGBB                                */
} HUDREADOUT;

/* The instances of `n` readouts in order, each one's bar and text over the one before, on a
   `w` x `h` attachment: the instance count, `*nb` batches. Between tagpu_huddraw_begin and the
   frame's upload, as tagpu_huddraw_build. Its glyphs are distance fields, one a glyph whatever
   the size, so a zoom rasterises none. */
int tagpu_huddraw_readouts(const HUDART* art, const HUDREADOUT* r, int n, int w, int h,
                           HUDINST* inst, int cap, HUDBATCH* b, int bcap, int* nb, int* dropped);

/* THE GLYPH ATLAS: one R8 coverage image. `gen` changes when it is emptied because a glyph did
   not fit; the rows [*y0, *y1) are the ones changed since tagpu_huddraw_atlas_sent last covered
   them. An emptied atlas is all zeros and every glyph it then takes lies, with the empty texels
   round it, inside the changed rows -- so a device copy of an older generation is current once
   those rows are sent, whatever the rest of it holds. */
#define HUD_ATLAS 2048
const unsigned char* tagpu_huddraw_atlas(unsigned* gen, int* y0, int* y1);
/* The changed rows below `y` are on the device. */
void                 tagpu_huddraw_atlas_sent(int y);

/* THE CHART'S LINES AS DATA: an RGBA32F image the chart mode reads with texelFetch, in device
   pixels on the attachment, one a slot. TWO SLOTS, because two HUDs can draw a chart in one frame
   -- the replay HUD's stats window, and the wiki stage HUD's over the same replay -- and one image
   would hold whichever was prepared last while the other's bands named its points. Each slot's
   image, bands and generation are its own: a build of a list in one slot neither reads nor moves
   the other's, so a frame that draws both draws each from its own image.
   Row 0 holds (groups, points, the line's and the halo's half width), the halo at its opacity,
   the halo opaque, and (the cross's half size, its half width, HUD_CHART_BOX), so the shader
   names no size of its own. Row 1 + g is group g: texel 0 its colour, premultiplied; texel 1
   (its halo, its cross, the cross's centre); texels 2 .. 2 + HUD_MAXPT - 1 its points; texel
   HUD_CHART_BOX + k the y range in which column k's instances can see it. `gen` changes with the
   slot's contents; the image is sent whole. */
#define HUD_CHART_SEG   8                                       /* segments a column          */
#define HUD_CHART_COLS  ((HUD_MAXPT - 1 + HUD_CHART_SEG - 1) / HUD_CHART_SEG)
#define HUD_CHART_BOX   (2 + HUD_MAXPT)
#define HUD_CHART_W     (HUD_CHART_BOX + HUD_CHART_COLS)
#define HUD_CHART_H     (HUD_MAXSEAT + 1)
#define HUD_CHART_SLOTS 2
/* Slot `slot`'s image and its generation; NULL, and `*gen` 0, for a slot that is not one. */
const float* tagpu_huddraw_chart(int slot, unsigned* gen);

#endif
