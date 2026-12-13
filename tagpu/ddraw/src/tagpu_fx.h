#ifndef TAGPU_FX_H
#define TAGPU_FX_H
/* Effects pass (weapon fire, explosions, debris) — gathered from the live
   engine arrays the two engine passes read (projectiles 0x49BE60, explosions
   0x420B00), rendered natively into the native pass's FBO. Armed by
   tagpu_fx.on. See research/notes/effects.md. */
#include "tagpu.h"
#include "tagpu_restoreglsl.h"   /* TAGPU_RGLSL_FRAME, the restore request */
#include "tagpu_packet.h"        /* the effect and particle tables' caps: the buckets' sizes */
#include "tagpu_fogsrc.h"

/* everything the effects gather/render needs from the native pass's frame.
   THE ENGINE POINTER IS NOT IN IT (frame packet exchange), and neither
   effects pass reads engine memory at all: the projectiles, explosions, debris and the ten particle layers arrive as
   tables in `packet`, gathered by the game thread once per sim tick. */
struct TAGPU_PACKET;
typedef struct TAGPU_FXVIEW {
    const struct TAGPU_PACKET* packet;  /* this frame's packet (tagpu_packet.h), never NULL
                                    here; valid for this frame only, never cached */
    int eyeX, eyeY, vpL, vpT;    /* the PREDICTED eye and the true viewport, from the packet */
    int gw, gh, ss;
    /* THE COMPOSITE'S SCALE: `devPx` device px a game px, vp_w / gw, and
       `devres` 1 when the composite reads the ss target itself (tagpu_native.c,
       "the world at the device's resolution") rather than its resolve to the
       game resolution. A width that belongs to the device -- the reclaim
       sweep's strokes -- is converted through these. */
    float devPx;
    int   devres;
    int mirror;                  /* the map edge: 1 mirror, 0 black (this frame) */
    float zoom, zoomCx, zoomCy;  /* the native pass's view zoom                */
    /* THE EFFECTS BAND'S SEQUENCE (tagpu_fx.c, "the effects band"): model k
       of this frame takes `encFx + (2k + 1) * encStep`, and a sprite or a
       line emitted after k models `encFx + 2k * encStep`. `modelCap` is the
       count the step was sized for (tagpu_fx_model_bound), so no key leaves
       the band; `modelsOn` is 0 on a frame the posed pass cannot record or
       the Vulkan unit pass cannot draw (tagpu_vk_unit_fx_ready), and then no
       record with a model is drawn and every other one is. */
    float encFx, encStep;
    int   modelCap, modelsOn;
    float depthScale;            /* the vertex stages' depth scale             */
    float encLayer[10];          /* particle layer n -> depth key (the events) */
    int r0, rows;                /* the row sweep's base row and count: a row  */
                                 /* key is (feat?3:1) + (row-r0)*4 (tagpu_feat)*/
    int vw, vh, scafOn;          /* viewport size; scene-depth scaffold armed  */
    /* The viewport the ZOOM actually shows. The vertex shaders scale about the
       view centre, so at zoom z a fragment inside the viewport comes from a
       game-space rect of vw/z x vh/z centred on the same point: zoomed out, the
       gathers must reach further than the engine's own viewport or the world
       stops short of the frame edge. Identical to vpL/vpT/vw/vh at z >= 1, so
       at 1x they change nothing. */
    int evpL, evpT, evw, evh;
    int fogMode;                 /* bit0 = the engine's fog overlay is live    */
                                 /* (the source itself says what it paints);   */
                                 /* bit1 = LosType true-LOS mode, diagnostic   */
    const TAGPU_FOGSRC* fog;     /* the frame's fog source (inc/tagpu_fogsrc.h),
                                    the whole map's; non-NULL whenever bit0 is
                                    set, and the native pass's copy, valid for
                                    this frame */
    unsigned int frame_counter;
} TAGPU_FXVIEW;

/* THE MAP EDGE'S FOLD, shared by the two passes it mirrors (the terrain's
   32-px cells, the features' 16-px ones) so they cannot disagree about where
   a cell lands: the lab's triangle wave (tascene-view.html `reflect`). Cell
   `m` of an axis `n` cells long, folded into [0, n) by reflection about the
   map's edges, with *flip set when it lands turned over; two maps out it is
   the map again, the right way round. The fold is the whole bound: p is in
   [0, 2n) for any m, so the answer indexes the axis. n > 0 is the caller's. */
static __inline int tagpu_edge_reflect(int m, int n, int* flip)
{
    int p = m % (2 * n);
    if (p < 0) p += 2 * n;
    if (p < n) { *flip = 0; return p; }
    *flip = 1;
    return 2 * n - 1 - p;
}

/* WHERE THE MAP ENDS FOR EVERY EDGE PASS: the engine's scroll extent
   (`main+0x1422B`/`+0x1422F`, the packet's `map_pxw/h`), in 32-px tile cells.
   The extent is the map's pixel size less 32 and 128 (`0x4833B0`), and stock
   never shows a pixel past it: its camera clamp `0x41C3C0` holds the eye in
   `[0, extent - view]`. The strip between the extent and the tile map's own
   size is therefore art no player saw -- often the map editor's blank tile
   (Painted Desert's blue column) -- and the load-time mask makes its right
   strip unbuildable, and its bottom strip wherever the ground's projected y
   lies past the extent (exe map, "A saved game's features"). So the mirror
   folds HERE, and
   that strip is drawn as the reflection of the map beside it.
   Every stock map's extent is a whole number of tiles (all 275 TNTs have even
   16-px dimensions); a custom map whose extent is not rounds down to the tile.
   THE BOUND: the answer is in [1, cells32], `cells32` being the tile map's own
   width or height that the caller indexes with, so a cell folded into
   [0, answer) by tagpu_edge_reflect indexes the tile map. An extent that is not
   positive, or not inside the map, answers the whole map. */
static __inline int tagpu_edge_area(int extent_px, int cells32)
{
    int n = extent_px > 0 ? extent_px / 32 : 0;
    return n > 0 && n < cells32 ? n : cells32;
}

/* ONE EFFECTS MODEL, already rasterised: its runs are `nrun` entries of
   tagpu_fxmodel.c's arena from `run0` (tagpu_fxmodel_runs), in frame pixels,
   and the unit pass draws them (tagpu_native.c hands each model to
   tagpu_posedraw_fx). The packet's model itself is not carried: the
   rasteriser is the one module that reads it. */
typedef struct TAGPU_FXMODEL {
    unsigned run0, nrun;         /* its runs in the arena, this frame's        */
    float wx, wz;                /* world x, projected world z (fog lookup)    */
    float enc;                   /* its key in the effects band's sequence     */
} TAGPU_FXMODEL;

#define TAGPU_FXMODE_FLAT   0
#define TAGPU_FXMODE_OPAQUE 1
#define TAGPU_FXMODE_ALPHA  2
#define TAGPU_FXMODE_FLASH  3

/* THE FLASH LEVEL OF A TEXEL, AND WHERE IT TRAVELS. A flash sprite (mode 3)
   is the engine's blit (0x4B8EC0, its raw rasteriser 0x4CC332: `dst = LHT[(src
   - 0x4F) * 256 + dst]` on every non-key texel, effects.md) at level `index -
   0x4F`, clamped to the table's 32 levels where the engine does not clamp, so
   no level reads outside the table. The ordered editions apply that row to
   the pixel underneath (tagpu_fx.c TAGPU_FX_ALP_FN); the 50 % path adds the
   level's mean colour instead. The base atlas the Vulkan pass samples is RGBA and
   has no index left, so the level travels in its ALPHA: 255 - level at an art
   texel (224..255, so the hole test every reader makes, alpha < 0.5, is
   exact) and 0 at the frame's key (tagpu_pal_expand). The fragment stage
   reads it back as 255 - alpha. */
/* The blend image's shape (tagpu_fx.c `s_alpT`): 256 rows of the engine's ALP table, one row
   of the sorted palette, then the engine's 32 light-table rows from TAGPU_FX_ALPT_LHT. */
#define TAGPU_FX_ALPT_W 256
#define TAGPU_FX_ALPT_LHT 257
#define TAGPU_FX_ALPT_H (TAGPU_FX_ALPT_LHT + 32)
#define TAGPU_FX_FLASH_LO 0x4F
#define TAGPU_FX_FLASH_ALPHA(i) \
    (255 - ((i) < TAGPU_FX_FLASH_LO ? 0 : (i) > TAGPU_FX_FLASH_LO + 31 ? 31 : (i) - TAGPU_FX_FLASH_LO))

int  tagpu_fx_armed(unsigned frame_counter);    /* tagpu_fx.on present (30f) */
/* An upper bound on the models the gather can emit from this packet: every
   model a projectile, a debris piece or an explosion names, before any gate.
   The native pass sizes the effects band's step from it BEFORE it fixes the
   frame's depth bands, and the gather refuses a model past it. */
int  tagpu_fx_model_bound(const struct TAGPU_PACKET* pk);
int  tagpu_fx_gather(const TAGPU_FXVIEW* v);    /* returns total drawables    */
int  tagpu_fx_nmodels(void);
const TAGPU_FXMODEL* tagpu_fx_model(int i);
/* lines + sprites into the currently bound FBO (depth test on, mask off);
   uses its own program/VAO; leaves program/VAO/texture bindings dirty */
void tagpu_fx_render(const TAGPU_FXVIEW* v);

/* this frame's particle events, the packet's table (tagpu_sfx.c): drawn by the Vulkan pass at
   the packet's GameTime `tick`; `n` 0 draws none. `frames` the packet's sprite frames, sequence s
   at row s * TAGPU_PEVT_NFRAME (`nframe[s]` of them); `wind` the wind's prefix-sum rows from tick
   `wbase` on (`nwind` of them, 4 words a row); `classes` bit 0 nano, bit 1 fire and the flare,
   bit 2 the wake and the bubbles, bit 3 smoke to draw. */
void tagpu_fx_set_events(const TAGPU_PEVT* e, int n, unsigned tick, const unsigned* frames,
                         const unsigned* nframe, const int32_t* wind, int nwind, unsigned wbase,
                         unsigned classes);
unsigned tagpu_fx_caps(void);                   /* the PACKET's copy of TAProgram+0xF0:
                                                   bit5 ALP built, bit7 LHT built      */
int  tagpu_fx_tile_visible(const TAGPU_FXVIEW* v, int wx, int wzp);   /* engine LOS gate */
/* the fragment shaders' fog rule (tagpu_glsl.h) on the CPU, for gather-side
   gates: bit0 = the engine paints this point black, bit1 = it shade-remaps it.
   wzp is the PROJECTED world z (y - alt/2), the space the engine's grid is
   built in. Every point has its fog, on the map or off it: the source is the
   whole map's and the expansion clamps (tagpu_fog_entry). 0 when `f` is not a
   source tagpu_fog_src_ok accepts. */
int  tagpu_fog_at(const TAGPU_FOGSRC* f, int wx, int wzp);

/* ---- the hand-over to the Vulkan pass ----------------------------------------

   Everything this pass built this frame, so that tagpu_vk_fx.c draws it
   rather than a second implementation of it. Nothing here is re-derived: the
   vertices are the four bucket arrays the gather filled, the uniforms are the
   view's numbers, the texels are the CPU-side bytes (the atlas's mirror and
   the tables below), and the shader is tagpu_fx.c's GLSL through
   tools/spirv-gen.py.

   HANDED OVER EXACTLY ONCE, like the feature pass's, so one frame's geometry
   can never be drawn twice; a frame this pass skipped hands over nothing and
   the Vulkan lane draws nothing.

   THE POINTERS ARE THIS FILE'S AND THE ATLAS MODULE'S. Both halves run on the
   RENDER THREAD and the whole of the native pass happens earlier in the same
   iteration of render_vk.c's loop than the tagpu_vk_frame that consumes this,
   so the game thread never touches them.

   WHAT THE FRAME STAMP BOUNDS HERE IS STALENESS, NOT A DANGLING POINTER. None
   of these pointers can dangle: `s_verts` is a fixed file-static array,
   `s_lhtRGB` is another, and tagpu_gaf.c never frees a mirror -- it memsets
   it. What CAN happen is worse than it sounds anyway: `tagpu_native.c` calls
   `tagpu_fx_render` only `if (nfx)`, so a frame that gathered nothing never
   reaches the publisher at all, while the NEXT gather has already overwritten
   `s_verts`. A hand-over left standing would then be read with one frame's
   counts over another frame's vertices. Hence the stamp, and hence the
   unconditional clear on every path that does not publish. */

/* FLOATS PER VERTEX, AND THE ATTRIBUTE TABLE, DEFINED ONCE -- tagpu_feat.h's
   rule and for the same reason: the gather that writes the vertices and the
   pass that reads them share this header, and a vertex layout copied into a
   second file is two things that can drift. Each entry is {location,
   components, byte offset}. The LINES bucket holds line RECORDS in the same
   layout, one a line: the centre of end A's line-grid pixel after the zoom,
   in game units, in x,y, end B's in u,v (tagpu_fx.c `emit_line`,
   tagpu_line.h `tagpu_line_centre`), read once per instance. */
#define TAGPU_FX_VST    9          /* x,y,enc, u,v, c,mode, wx,wz            */
#define TAGPU_FX_NATTR  4
#define TAGPU_FX_ATTRS  { {0,3,0}, {1,2,12}, {2,2,20}, {3,2,28} }
/* VERTICES PER BUCKET PER FRAME -- the gather's own caps, shared so that the
   Vulkan pass can re-check a handed-over count against the very number that
   produced it rather than against a second copy of it. SIZED FOR THE TABLES
   THEY DRAW as those usually fill: SPRITES holds a projectile's two quads
   (its shadow blob and its own frame) and an explosion's one, and
   TAGPU_FX_COMPOUND more quads for the composite frames, which make one quad
   per subframe (24 576 quads: the slack the bucket had when it also held
   the particles, under which tier 1's opening volley dropped none). Lines
   (in records) and flashes keep TAGPU_FX_MAXV. IT IS NOT A BOUND BY
   CONSTRUCTION: a composite frame's subframes and a lightning bolt's up to
   1 022 lines are not counted by any engine limit. A quad
   or line that does not
   fit its bucket is dropped and counted (`fx: DROPPED ... bucket-full` in the
   log), never written past it. */
#define TAGPU_FX_MAXV         65536
#define TAGPU_FX_COMPOUND     24576
#define TAGPU_FX_MAXV_SPRITES (6 * (2 * TAGPU_LIM_PROJ + TAGPU_LIM_EXPL + TAGPU_FX_COMPOUND))

/* THE THREE BUCKETS, IN DRAW ORDER, which is the order they are concatenated
   into one vertex buffer in. They are not three draws of one
   pipeline: the lines are instanced bands with a program of their own
   (tagpu_fx.c LVS/LFS) and the flashes take the engine's light table in the pixel interlock,
   and blend additively where the device has none. */
enum { TAGPU_FXB_LINES = 0, TAGPU_FXB_FLASH = 1, TAGPU_FXB_SPRITES = 2, TAGPU_FXB_N = 3 };
#define TAGPU_FX_MAXV_OF(b) ((b) == TAGPU_FXB_SPRITES ? TAGPU_FX_MAXV_SPRITES : TAGPU_FX_MAXV)

typedef struct TAGPU_FXHAND {
    /* THE FRAME THIS WAS PUBLISHED ON. `tagpu_fx_handover` refuses any other --
       see the header above for what that bounds, which for this pass is a stale
       READ of live buffers rather than a freed one. */
    unsigned frame;

    /* The geometry. `vert[b]` is bucket b's array and `n[b]` its vertex count
       -- its record count for the LINES bucket -- TAGPU_FX_VST floats each. */
    const float* vert[TAGPU_FXB_N];
    int          n[TAGPU_FXB_N];
    /* THE MODELS THIS FRAME'S RECORDS CARRY, which the posed pass draws
       (tagpu_vk_unit.c's effects stage). An effect is drawn whole or not at
       all, and its model and its sprites are drawn by two passes, so the two
       agree per frame: this pass draws only when the posed pass is drawing
       exactly this many (`tagpu_vk_unit_fx_count`), and the posed pass draws
       them only when this pass is drawing (`tagpu_vk_fx_models_ok`). */
    int          nmodels;

    /* The vertex stage's uniform block (std140 offsets are printed in
       inc/spirv/tagpu_fx.spv.h and are the contract for the buffer). */
    float gw, gh;
    float zoom, zoomCx, zoomCy;
    float depthScale;

    /* The fragment stage's. `uFog` carries bit1 set for this pass -- effects
       hide in grey rather than darkening -- so it is the number the shader
       takes and not `fogMode & 1`. */
    int   restored;                   /* Classic++ restored atlas in use      */
    int   fog;                        /* uFog, as the shader takes it; the
                                         source it samples is the slot's fog
                                         image (tagpu_vk_fog.h)              */
    float scafP[4];                   /* vpL, vpT, vw, vh, in frame px        */
    float uss;                        /* the supersample factor as the FS sees it */
    float zoomF, zoomCFx, zoomCFy;

    /* The texels, as CPU-side bytes. Each carries the serial that says when
       it last changed, so the Vulkan pass re-uploads on a change and not per
       frame. */
    const unsigned char*  atlas;      /* dim x dim palette indices,
                                         tagpu_gaf.c's mirror: the source of
                                         the base atlas (tagpu_pal_expand)   */
    int                   atlasDim;
    int                   atlasRows;  /* the rows the shelf packer has used   */
    unsigned              atlasSerial;
    unsigned              atlasWhole; /* the last whole-page write (tagpu_feat.h) */
    /* the base atlas's other two inputs -- tagpu_feat.h has them in full */
    const unsigned char*        atlasKey;
    const unsigned*             atlasDirty;

    /* THE RESTORE WORK, AS REQUESTS.

       IT IS AN APPEND-ONLY LIST WITH A CURSOR, not terrain's whole list per
       serial, because a effects atlas is a lazy QUEUE: tagpu_gaf.c adds one
       frame on every miss for the life of the atlas. A consumer keeps its own
       index into `restoreFrames` and takes `[cursor, restoreN)`; a frame on
       which it takes nothing costs nothing, because the entries are still
       there on the next one. `restoreGen` is the discontinuity a cursor cannot
       survive -- the arm, a recycle, a repack, the atlas dropped, the list
       overflowing -- and a consumer that sees a new one drops its job and
       starts at 0. Every generation blanks the destination, for tagpu_feat.h's
       reason.

       LIFETIME: the array is the atlas's, retained for the atlas rather than
       for the frame, but a consumer still copies on the frame it takes it (as
       tagpu_vk_restore_job_add does) -- a restart re-uses the same memory.
       The destination's size is the ATLAS's (`atlasDim` square). */
    const TAGPU_RGLSL_FRAME* restoreFrames;
    int                      restoreN;
    unsigned                 restoreGen;
    const unsigned char*  pal;        /* 256 x RGBA8, tagpu_pal_engine()      */
    unsigned              palSerial;  /* tagpu_pal_engine_serial()            */
    /* THE FLASH LIGHT TABLE, 32 x 1, THREE BYTES A TEXEL (tagpu_fx.c
       `s_lhtRGB`). NULL when it has never been built, and then a frame with
       flash vertices is refused rather than drawn with no colour for its
       flashes. */
    const unsigned char*  lht;        /* 32 x 3 bytes, or NULL                */
    /* THE BLEND TABLES AND THE SORTED PALETTE (tagpu_fx.c `s_alpT`), TAGPU_FX_ALPT_W x
       TAGPU_FX_ALPT_H words, or NULL until the engine's ALP table has been seen; `alpSerial` moves whenever
       its words do. Only the ordered path reads it (tagpu_vk_fx.c). */
    const uint32_t*       alpT;
    unsigned              alpSerial;

    /* THE SCISSOR THE NATIVE PASS SET AROUND THIS DRAW, in game-frame pixels
       measured from the TOP of the frame. tagpu_vk_feat.c has the argument for
       why the two APIs disagree about it and where the flip is done. */
    int   vpL, vpT, vw, vh;
    int   scissorOn;                  /* the native pass clips this frame     */
    int   ss;                         /* the world target's supersample factor */

    /* THE PARTICLE EMITTER EVENTS (inc/tagpu_pevt.h; tagpu_sfx.c hands them in): tagpu_fx.c's
       copy of the packet's table, made while the gather held the packet, drawn by the NVS/NFS
       program at `pevtTick`, the packet's GameTime, from the eye the gather projected with and
       each layer's depth key. NULL / 0 when the frame draws none. `pevtFrame`: the sprite
       classes' frame table, TAGPU_PEVT_NSEQ * TAGPU_PEVT_NFRAME rows put through this pass's
       atlas; `pevtWind`: the wind's rows, a header {base, n} and TAGPU_PEVT_WIND rows of 4
       words, of which n are this frame's (tagpu_pevt.h). */
    const TAGPU_PEVT* pevt;
    const TAGPU_PEVT_FRAME* pevtFrame;
    const uint32_t* pevtWind;
    int      npevt;
    unsigned pevtTick;
    int      eyeX, eyeY;
    float    encLayer[10];

    /* 1 on the ONE frame `tagpu_fx.ab` latched its claim and
       `tagpu_vk_ab_arm` got the `_vk.ppm` target unlinked, so the Vulkan lane
       captures THAT frame rather than whichever one its own lever poll landed
       on. It does NOT mean a capture file was written: the capture the seam
       then records is this lane's own. */
    int   ab;
} TAGPU_FXHAND;

/* 0 when there is nothing to draw, when this frame's has already been taken,
   or when the standing hand-over was published on a DIFFERENT frame than
   `now` -- the fork's monotonic render-thread counter, which a Vulkan pass has
   as TAGPU_VKPASS::frame. Render thread only. */
int tagpu_fx_handover(TAGPU_FXHAND* out, unsigned now);

/* THE ATLAS WITHOUT THE DRAW -- tagpu_feat.h's three, for this atlas. */
int  tagpu_fx_atlas_hand(TAGPU_FXHAND* h);
int  tagpu_fx_atlas_owed(void);
void tagpu_fx_atlas_ack(unsigned serial, int keep);
#endif
