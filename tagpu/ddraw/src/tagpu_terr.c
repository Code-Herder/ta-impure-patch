/* tagpu_terr.c — the terrain pass: the 32x32 map tiles, native.

   The engine's pass 0x483FA0 is a grid blit and nothing else
   (research/notes/terrain-depth.md 2, re-read from the bytes):

     tileX0 = eyeX/32 (toward zero);  fracX = eyeX - tileX0*32
     cols   = ceil((viewW + fracX)/32)            same for rows/viewH/fracY
     idx    = TILE_MAP[(tileY0+row)*rowStride + tileX0+col]   u16, *(main+0x1428B)
     gfx    = *(TILE_SET+4) + idx*0x400           8bpp, 32 wide, *(main+0x14283)
     screen = (vpL + col*32 - fracX, vpT + row*32 - fracY)

   rowStride = FeatureMapSizeX/2 (the map's width in 32-px cells). Colour plane
   only: no colour key (tiles are opaque), no shading, no depth, and NEITHER
   height NOR LOS enters it — cliffs, water and shadows are painted into the
   tile art by the map compiler. Three things follow, and this module leans on
   all three:

   * Terrain is the frame's implicit far plane, so it draws at a depth key
     BELOW every other band — under the flat-feature band (0.40), not merely
     under the row sweep.
   * Water does not animate, so a still atlas loses nothing. MEASURED
     2026-09-05, not assumed: camera pinned over open water on Anteer Strait
     and over Ring Atoll's lagoon, NOT ONE PIXEL of the viewport changed over
     10 s, nor over 30 s at +10 game speed, and NOT ONE BYTE of the 256-entry
     live palette changed across 24 samples. The minimap kept changing in the
     same frames, which is what says the capture was live. The engine does
     not cycle the palette for water.
   * Fog is a straight import of the shared rule (tagpu_glsl.h) — with one
     change that owning the bottom layer forces. Terrain must PAINT the fog's
     solid black in unexplored cells rather than discard: nothing is behind it
     except tagpu_terrown.c's key fill (TAGPU_GLSL_FOG_TERRAIN).

   The tile set is built by LoadMap and never changes after, so the atlas is
   laid out ONCE per map — one tall R8 atlas of 32x32 cells on a 34-texel pitch,
   as many a row as the device's 2D image limit allows and at most 256, which
   the device holds as pages of whole rows, one layer each, so that every u16
   tile index fits every conformant device (tagpu_terr.h,
   tagpu_terr_atlas_layout). The spare texel on each side is a
   replicated edge guard, not padding — see CELL_PITCH. A map change is a new
   level (`ensure_atlas`, keyed on the packet's level generation), or the
   TILE_SET pointer or its count moving.
   THE ATLAS IS NEVER WHOLE IN RAM: the device's copy is filled a band of
   rows at a time, each band cut out of the engine's tile set into one buffer
   of a fixed size when the consumer asks for it (`terr_band`). */

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tagpu_opt.h"
#include "tagpu_addr.h"   /* tagpu_user_top: the range filters' upper end */
#include "tagpu_terr.h"
#include "tagpu_pal.h"
#include "tagpu_restoreglsl.h"
#include "tagpu_classicpp.h"
#include "tagpu_glsl.h"
#include "tagpu_terrown.h"
#include "tagpu_tilespool.h"
#include "tagpu_native.h"
#include "tagpu_vk.h"       /* tagpu_vk_armed(): whether to pay for the mirrors */
#include "tagpu_log.h"

/* ---- engine layout (terrain-depth.md 1, byte-confirmed) ---- */
#define OFF_TILEMAP  0x1428B   /* u16 per 32-px cell, stride mapW16/2         */
#define OFF_TILESET  0x14283   /* -> {u32 count; u8* pixels}                  */
#define OFF_MAPW16   0x14233   /* map W/H in 16-px tiles                      */
#define OFF_MAPH16   0x14237
#define OFF_FEATMAP  0x14287   /* FeatureStruct grid, stride 0xD, one per     */
#define FT_STRIDE    0x0D      /* 16-px cell; the height byte at +4 is what   */
#define FT_HEIGHT    0x04      /* Classic++ lights the terrain from           */

#define TILE_PX      32
#define TILE_BYTES   0x400
/* Cells are laid out one texel apart, and that texel is a COPY of the cell's
   last row/column — it is not padding, it is a guard rail. A fragment centre
   that lands exactly on a quad's far edge interpolates u (or v) to exactly u1,
   and a NEAREST sampler resolves that to floor(u1*W) = the FIRST texel of the next
   cell: at zoom 0.25 with ss=2 a tile is 16 target px, so a tile boundary lands
   on a pixel centre whenever the cell's game-space top edge is odd, and every
   such row sampled the unrelated tile one atlas row later — the blue
   hairlines along tile edges. Duplicating the edge texel makes that sample the
   right colour instead. Nothing else changes: the quad still spans 32 texels,
   so sampling at 1:1 is bit-identical to the un-padded atlas. */
#define CELL_BORDER  1
#define CELL_PITCH   (TILE_PX + 2 * CELL_BORDER) /* 34                         */
#define MAX_TILES    TAGPU_TERR_MAX_TILES        /* the index is a u16          */
typedef char terr_pitch_is_the_shared_one[CELL_PITCH == TAGPU_TERR_CELL_PITCH ? 1 : -1];
#define TERR_ENC     0.10f                      /* under every other band      */
#define DEFAULT_KEY  254                        /* see tagpu_terrown.c         */

static int ptr_ok(const void* p) { return (size_t)p > 0x10000u && (size_t)p <= tagpu_user_top(); }

static void flog(const char* s)
{
    tagpu_log(s);
}

/* ---- arming ---- */
static int s_armed = -1;
static int s_log = 0, s_passive = 0, s_over = 0, s_key = DEFAULT_KEY;
static unsigned s_armCheck = 0;

/* ---- the hand-over to the Vulkan edition, and the A/B lever ----
   `tagpu_terr.ab` claims ONE Vulkan capture of this pass; `s_abFrame` travels
   to the Vulkan pass with the hand-over rather than being polled again on a
   cadence of its own, so the capture is of the frame the claim was made on.
   See tagpu_terr.h and tagpu_vk_terr.c. */
#define ABFILE   "tagpu_terr.ab"
static int s_ab, s_abDone, s_abFrame;
static int s_pubHave;                  /* this frame's hand-over is waiting   */
static TAGPU_TERRHAND s_pub;
/* THE VULKAN LANE'S TEXELS ARE ASKED FOR ONCE, AND THEN KEPT ASKED.
   The height grid is built WHOLE in one pass out of a buffer the build would
   otherwise free, so its mechanism is "do not free it", and its mirror is
   correct from the instant it exists because it IS the buffer the build loop
   filled. What the flag has to do is force ONE rebuild when the Vulkan lane
   arms after the grid was built: `ensure_height` early-returns on an identity
   test, and the flag's term in it makes it fall through exactly once.
   The tile atlas has no mirror: its bands are cut on demand (`terr_band`),
   into the band buffer this flag also allocates. */
static int s_mirrorWant;               /* the Vulkan lane asked for mirrors   */
/* THE BAND BUFFER, TAGPU_TERR_BAND_BYTES, allocated on the beat that latches
   `s_mirrorWant` -- early in the process, before a map has cut the address
   space up -- and never freed, so its size is the most this pass ever asks
   for, whatever the map. NULL while the allocation is refused: the arm beat
   asks again, and no band is cut meanwhile. */
static unsigned char* s_band;
static int s_bandSaid;                 /* the refusal is said once            */
/* ONE ATLAS ROW OF THE SPOOL'S TILES, TAGPU_TERR_ATLAS_COLS of them: the tail of
   the band buffer's allocation, so it exists exactly when the band buffer does */
static unsigned char* s_spoolRow;
#define SPOOL_ROW_BYTES ((size_t)TAGPU_TERR_ATLAS_COLS * 1024u)
/* THE CONSUMER'S ASK (tagpu_terr_atlas_want): the atlas serial and the first
   row of the next band; `s_wantRow` < 0 for none */
static unsigned s_wantSerial;
static int      s_wantRow = -1;
/* THE ORACLE'S SAMPLE TILES (TAGPU_TERRHAND `samples`), cut with the layout */
static unsigned char s_samples[TAGPU_TERR_SAMPLES * TILE_BYTES];
static int      s_sampleCells;
/* ---- THE RESTORE REQUEST, for a lane that restores on its own -----------
   Instead of restored pixels, hand the lane that restores the WORK.
   Latched on the arm beat exactly as `s_mirrorWant` is, and for the same
   reason -- the answer is a file-attribute query and it does not change
   mid-map in any way worth paying for every frame.

   The list is `restore_publish`'s, retained rather than freed: see
   tagpu_terr.h, `restoreFrames`. Retaining it costs
   `s_atlasN * sizeof(TAGPU_RGLSL_FRAME)` -- 44 bytes a tile, so 217 KiB for
   Two Continents' 5062 tiles, 497 KiB for the largest stock map's 11,561, and
   2.75 MiB at the u16 index's ceiling of 65536 (6P Wild Hunt has 65,029).
   It is the only copy of two facts a `_vk` file cannot re-derive,
   the tileability flags and the centre-out order. */
static int                s_rvkWant;   /* Classic++ `assets=`, latched        */
static TAGPU_RGLSL_FRAME* s_rFrames;   /* s_rFrameN entries, restore order    */
static int                s_rFrameN;
static unsigned           s_rSerial;   /* bumped on every change, drop included */
/* THE NEIGHBOURHOODS, the same request in its seam-correct form
   (research/notes/compute-restorer.md D5; `nb_build`): each map cell's key,
   and one frame per key. Built with the list above, dropped with it, and
   published under its serial. `s_cellKey` is the key of map cell (x, y) at
   y * s_keyW + x; key k's cell in the neighbourhood atlas is column
   k % s_nbCols, row k / s_nbCols, on the CELL_PITCH pitch. `s_keySerial`
   moves whenever `s_cellKey` is installed or freed, so the Vulkan lane
   uploads the keys once per build and never names a freed buffer's bytes. */
static int*               s_cellKey;
static int                s_keyW, s_keyH;
static unsigned           s_keySerial;
static TAGPU_RNBFRAME*    s_nbFrames;  /* s_nbN entries, key order            */
static int*               s_nbOrder;   /* the keys, centre-out                */
static int                s_nbN, s_nbCols, s_nbW, s_nbH;
static int                s_nbKeysOn;  /* the keys are this map's, this frame */

/* Forget the list. Every caller is a point where the ATLAS stopped being the
   one the list describes, so the serial moves even though nothing replaces it:
   a consumer keyed on the serial then drops its job instead of painting the
   new map's atlas with the old map's rectangles. */
static void rlist_drop(void)
{
    if (s_rFrames) { free(s_rFrames); s_rFrames = NULL; }
    s_rFrameN = 0;
    if (s_cellKey) s_keySerial++;
    free(s_cellKey); s_cellKey = NULL; s_keyW = s_keyH = 0;
    free(s_nbFrames); s_nbFrames = NULL;
    free(s_nbOrder); s_nbOrder = NULL;
    s_nbN = s_nbCols = s_nbW = s_nbH = 0;
    s_rSerial++;
}
static unsigned char* s_hMirror;       /* s_hW x s_hH, or NULL                */
static unsigned s_hMirrorSerial;

int tagpu_terr_key(void) { return s_key; }

int tagpu_terr_armed(unsigned frame_counter)
{
    int was;
    char buf[128];
    int n;
    if (s_armed >= 0 && frame_counter - s_armCheck < 30) return s_armed > 0;
    s_armCheck = frame_counter;
    was = s_armed;
    s_armed = 0;
    n = tagpu_opt_read("tagpu_terr.on", buf, sizeof buf);
    if (n < 0) {
        tagpu_terrown_set_skip(0);
        if (was > 0) flog("terr: disarmed");
        return 0;
    }
    {
        int wasKey = s_key;
        s_log = 0; s_passive = 0; s_over = 0; s_key = DEFAULT_KEY;
        if (n > 0) {
            char* p = buf;
            buf[n] = 0;
            while (*p) {
                char* q;
                int last;
                while (*p && *p <= ' ') p++;
                q = p;
                while (*q && *q > ' ') q++;
                last = (*q == 0);
                *q = 0;
                if (!lstrcmpiA(p, "log")) s_log = 1;
                else if (!lstrcmpiA(p, "passive")) s_passive = 1;
                else if (!lstrcmpiA(p, "over")) s_over = 1;
                else if (!strncmp(p, "key=", 4)) {
                    int k = atoi(p + 4);
                    /* index 0 is the fog's own solid black — never a free key */
                    if (k > 0 && k < 256) s_key = k;
                }
                if (last) break;
                p = q + 1;
            }
        }
        /* a live key change would leave one frame filled with the old index
           while the composite inverts against the new one — hand the draw back
           for a frame instead */
        if (s_key != wasKey) tagpu_terrown_set_skip(0);
    }
    s_armed = 1;
    /* the A/B lever, on the same beat. It re-arms when the file goes away and
       comes back, which is why `touch` on one that is already there does
       nothing. */
    s_ab = GetFileAttributesA(ABFILE) != INVALID_FILE_ATTRIBUTES;
    if (!s_ab) s_abDone = 0;
    /* THE CPU MIRRORS, on this beat and not per frame --
       tagpu_vk_armed() is two file-attribute queries and a pass that asked
       every frame would make them on every frame of ordinary play, where the
       answer is no and stays no.
       ASKED FOR HERE, AND THIS RUNS BEFORE THE GATHER, so the rebuild the flag
       forces happens in the same frame's ensure_height and the first hand-over
       that carries the height mirror carries a COMPLETE one; the band buffer
       is had on the same beat. Once asked
       it stays asked for the process's life: the flag is what keeps the buffers
       off an ordinary play session, and un-asking it mid-session would only buy
       back memory a re-arm would immediately spend again. */
    /* ASKED OF THE CONSUMER, NOT OF THE LEVER. `tagpu_vk_armed()` is true
    whenever `tagpu_vk.on` exists, whether or not anything will consume the
    mirror -- and these latches are one-way, so once asked the memory is held
    for the process's life. `tagpu_vk_owns_present()` is exactly "a Vulkan
    pass will run in this process", which is the question. */
    if (!s_mirrorWant && tagpu_vk_owns_present()) s_mirrorWant = 1;
    /* THE BAND BUFFER, on the same latch: this beat first runs at the shell,
       long before a map load takes its share of the address space, so the one
       fixed buffer is taken while a gap for it certainly exists. A refusal is
       said once with the address space beside it and asked again here. */
    if (s_mirrorWant && !s_band) {
        s_band = (unsigned char*)malloc(TAGPU_TERR_BAND_BYTES + SPOOL_ROW_BYTES);
        if (s_band) s_spoolRow = s_band + TAGPU_TERR_BAND_BYTES;
        if (!s_band && !s_bandSaid) {
            char b[160];
            s_bandSaid = 1;
            _snprintf(b, sizeof b, "terr: the band buffer (%u KB) was refused - no terrain "
                                   "until it is had; asked again every 30 frames",
                      (unsigned)(TAGPU_TERR_BAND_BYTES >> 10));
            flog(b);
            tagpu_vk_va_map_log("at the band buffer's refusal");
        }
    }
    /* AND THE FRAME LIST THAT LANE RESTORES FROM. Latched on the same beat
       and read only when there is a lane to feed. */
    /* THE KNOB IS `assets=`, NOT A SECOND LEVER -- the same knob
       `tagpu_gaf_atlas_restore_vk` follows, for the one atlas that is not a
       GAF atlas: a lever on no defaults table would leave the shipped game
       never feeding the restorer at all. This beat is 30 frames, so
       `assets=0 -> 1` from the render-options row arms within half a second
       and `restore_step` publishes on the frame after. */
    if (!s_rvkWant && s_mirrorWant && tagpu_classicpp_assets()) {
        s_rvkWant = 1;
        flog("terr: restorevk -- the restored atlas is the other lane's to paint, "
             "so no read-back and the frame list is published instead");
    }
    if (s_passive || s_over) tagpu_terrown_set_skip(0);
    if (was != 1) {
        char b[160];
        _snprintf(b, sizeof b, "terr: ARMED (log=%d passive=%d over=%d key=%d)",
                  s_log, s_passive, s_over, s_key);
        flog(b);
    }
    return 1;
}

/* ---- the atlas -----------------------------------------------------------
   THE ATLAS IS LAID OUT WHEN THIS SAYS SO, and nothing else answers that: an
   already-built test that never came true would lay it out again EVERY
   FRAME -- an `IsBadReadPtr` over the tile set, a log line a frame, and an
   `s_atlasSerial++` that makes tagpu_vk_terr.c ask for the whole atlas
   again, band by band, every frame. */
static int    s_atlasBuilt;
static unsigned s_atlasSerial;         /* never 0 once laid out; see the hand-over */
static int    s_atlasH, s_atlasN;      /* atlas rows*CELL_PITCH, tiles held   */
static int    s_atlasCols, s_atlasW;   /* its columns, and cols*CELL_PITCH    */
static int    s_atlasPageH;            /* a page's rows * CELL_PITCH          */
static int    s_fitBadN, s_fitBadDim;  /* the count and limit last refused    */
static const void* s_setPtr;           /* the TILE_SET we built from          */
static int    s_setCount;
static unsigned s_atlasLevel;          /* the packet's level_gen it was built under */
static int    s_maxTex;
/* THE 2D IMAGE LIMIT THIS PASS HAS ALREADY REFUSED, or 0. Latched on the VALUE
   rather than as a flag, so a device swap (the GPU picker re-picks) is asked
   again on its own merits and a re-picked identical limit is still refused
   without a second log line. See the refusal in tagpu_terr_gather. */
/* Classic++ (tagpu_classicpp.on): the RESTORED copy of the atlas -- the same
   cells on the same pitch, true colour from the unditherer's model -- so the
   one set of UVs serves both looks. THE IMAGE IS NOT OURS. This side owns the
   REQUEST and nothing else: the order, the frame list, and
   the two flags below. The consumer (tagpu_vk_terr.c) owns the image, runs the
   model, and knows when a cell has been painted; `restored` in the hand-over
   is this side saying a request STANDS, not that anything has been restored.
   The look it produces is described where it is made:
   a slice per frame, the cells SHOW AS THEY LAND (renderers.md 4c Q6), the
   destination cleared to alpha 0 at the start of a job and each out pass
   writing alpha 1 over the cell it paints, guard ring included, so the
   fragment shader's alpha test is the per-cell flag. */
static int    s_rgbState = 0;      /* 0 none, 1 request published, -1 failed  */
static const unsigned char* s_setPix;   /* the current set's tile pixels     */
/* OR THE MAP'S TILES ARE THE SPOOL'S (tagpu_tilespool.h): the engine's set holds
   none, and this is the reference the atlas was laid out from, with its serial.
   RENDER THREAD. Exactly one of s_setPix and s_spool is non-NULL once an atlas
   is laid out. */
static TAGPU_TILESPOOL* s_spool;
static unsigned s_spoolSerial;
/* the last gathered rect, in 32-px cells: the GLSL job restores the tiles
   under it first (renderers.md 4c Q6), so it starts one frame after the atlas */
static int    s_rectTx0, s_rectTy0, s_rectCols, s_rectRows, s_rectValid;
/* Classic++ lighting: the engine's height grid as one R8 texel per 16-px
   cell, built with the atlas (once per map, from FeatureStruct+4 -- the byte
   tagpu_feat.c reads per anchor) so the fragment shader can take the lab's
   normal at any point of the map without a vertex stream growing: the
   heightfield normal is per fragment here, from the grid, where the lab
   computes it per vertex on 16-px sub-quads -- 4x the terrain vertices,
   29 MB a frame at the zoom floor, for the same field. Unit 5. */
static int    s_hW, s_hH;              /* 0 while there is no usable grid    */
static const void* s_hGrid;            /* the inputs the texture was built  */
static const void* s_hSet;             /* from, or last attempted from      */
static unsigned s_hLevel;              /* ...and the level it was, too      */
static unsigned s_hFrame;              /* the frame of that attempt          */

/* THE LEVEL'S TILE MAP, copied once a level (`ensure_tilemap`): `s_tmW` x
   `s_tmH` u16 tile indices, the engine's own. The vertex shader derives every
   cell's tile from it, so it is what the frame's draw reads instead of a
   record per cell. `s_tmLevel` is the packet's level generation it was copied
   under, `s_mapSerial` moves with every copy, and `s_tmJunk` counts its cells
   whose tile is past the atlas (`s_atlasN` at the copy). */
static unsigned short* s_tileMap;
static int      s_tmW, s_tmH, s_tmJunk;
static unsigned s_tmLevel, s_mapSerial;
/* THIS FRAME'S GRID: `s_cols` x `s_rows` cells from map cell
   (s_rectTx0, s_rectTy0), 0 when the gather drew nothing; and whether a cell
   past the area mirrors (`v->mirror`) or is not drawn. */
static int      s_cols, s_rows, s_mirror;
/* what the shader needs besides the tile map: the screen point grid cell
   (0,0)'s top-left corner sits on, and the atlas's texel size. The map cell
   it is, the other half of the derivation, is s_rectTx0/s_rectTy0. */
static float s_origX, s_origY, s_iw, s_ih;
/* the engine's area on the tile grid, in 32-px cells (tagpu_edge_area): what
   the mirror reflects about (uMapPx, published) */
static int   s_mapCellsW, s_mapCellsH;
/* The shader spells CELL_PITCH, CELL_BORDER and TILE_PX as literals — GLSL
   cannot see a C macro — so a change to any of them must not silently leave
   the UVs a texel out. This is that change refusing to compile. The column
   count is not one of them: it is `uAtlasCols`. */
typedef char terr_atlas_consts_unchanged[
    (CELL_PITCH == 34 && CELL_BORDER == 1 && TILE_PX == 32) ? 1 : -1];
/* ONE QUAD PER CELL OF THE GRID, AND THE CELL IS AN INSTANCE. `aCorner` is
   the unit quad's six corners in the engine's own vertex order -- one static
   buffer uploaded at init and never touched again -- and the cell is
   `gl_InstanceID`: column i % uCols and row i / uCols of the grid
   `tagpu_terr_gather` sized, map cell uTile0 + (column, row).

   THE CELL'S RECORD IS NOT STORED: the shader derives it, term by term, from
   the level's tile map (uTileMap, `ensure_tilemap`) and the neighbourhood
   keys (uKeys). Each term has its C original, and the two are one rule --
   EDIT BOTH OR NEITHER:
     * the grid and its origin: `tagpu_terr_gather` (tx0, ty0, cols, rows);
     * the cell a cell past the area shows: `tagpu_edge_reflect` (tagpu_fx.h),
       which stays the C definition -- the feature pass's mirror and the
       restore feed (tagpu_vk_terr.c `nb_feed`) fold with it. taEdgeFold below
       is the same triangle wave with its dividend made non-negative first,
       because GLSL leaves `%` undefined on a negative operand: q = m + 2n k,
       k = (-m) / 2n + 1, is a multiple of 2n away from m and >= 0;
     * the folds of a turned-over cell, its low or high edge on the map's own
       edge or a map's width further out (p % n is 0 or n - 1), where its
       neighbour is NOT turned over and the nudge below changes side; they
       are defined here alone;
     * a cell past the area while the mirror is off, and a tile index at or
       past the atlas's `s_atlasN`, are not drawn: all six corners go to one
       point outside the clip volume, so the triangles have no area and no
       fragment.

   EVERY VALUE IS EXACT IN FLOAT, so aPos, aUV and aWorld are bit for bit the
   floats a CPU would compute. A grid column or row is under
   TAGPU_TERR_MAX_SIDE (2050: tagpu_vk_terr.c refuses a larger grid), a map
   cell under 2048 (`mapW16 <= 4096`, and the tile map's stride is half that),
   an atlas column 63 and an atlas row 1023 (a tile index is a u16) -- all
   integers far below 2^24, as is every product and sum below. A key's column
   and row are under the device's image limit over CELL_PITCH (nb_build bounds
   the neighbourhood atlas by it; tagpu_vk_terr.c then refuses one past
   16384): 963 at a 32768 limit. The atlas texel size arrives as the `uTexel`
   float a CPU would multiply by, so the UVs are the same product of the same
   two operands.

   EVERY texelFetch IS INSIDE ITS IMAGE: (sx, sy) is the cell itself, on the
   map inside the area, or tagpu_edge_reflect's answer, in [0, area); and the
   area is inside the tile map, which tagpu_vk_terr.c refuses otherwise. The
   keys image has the tile map's size (`terr_publish` hands keys over only
   then), and uKeys is read only under uNbhd. */
/* THIS PASS'S TWO SHADERS, AND NEITHER HAS A C REFERENCE. They are a
   BUILD INPUT, not dead code: `tools/spirv-gen.py` reads them out of the
   PREPROCESSED translation unit under the manifest names tagpu_terr::VS and
   tagpu_terr::FS, and generates the SPIR-V `tagpu_vk_terr.c` draws the terrain
   with -- so deleting either fails the build, and editing one edits the
   terrain the player sees. `tools/spirv-check.sh` re-extracts them through the
   preprocessor on every link and compares the hashes.
   The pragma below is paired and its `pop` is PROVED with a planted probe
   rather than read: a `pop` at column 0 inside a comment is text and not a
   directive. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-variable"
static const char* VS =
    "#version 330 core\n"
    "layout(location=0) in vec2 aCorner;\n"   /* per vertex: 0/1 x 0/1        */
    "uniform vec2 uGame;\n"
    "uniform float uZoom;\n"
    "uniform vec2 uZoomC;\n"
    "uniform float uDepthScale;\n"
    "uniform float uEnc;\n"
    "uniform vec2 uOrigin;\n"   /* screen px of grid cell (0,0)'s corner      */
    "uniform ivec2 uTile0;\n"   /* the map cell grid cell (0,0) IS            */
    "uniform vec2 uTexel;\n"    /* 1/atlas width, 1/a page's height           */
    "uniform int uNbhd;\n"      /* 1 = uAtlasRGB is the neighbourhood atlas   */
    "uniform vec2 uTexelN;\n"   /* ...and 1/its width, 1/its height           */
    "uniform int uCols;\n"      /* the grid's columns, >= 1                   */
    "uniform ivec2 uArea;\n"    /* the engine's area, 32-px cells (>= 1)      */
    "uniform int uMirror;\n"    /* 1 = a cell past the area shows its fold    */
    "uniform int uAtlasN;\n"    /* tiles the atlas holds                      */
    "uniform int uNbCols;\n"    /* the neighbourhood atlas's columns          */
    "uniform int uAtlasCols;\n" /* the tile atlas's columns, 1..256           */
    "uniform int uPageRows;\n"  /* ...and a page's rows: row r is row r % this
                                   of layer r / this (tagpu_terr.h)            */
    "uniform usampler2D uTileMap;\n"  /* R16UI: the level's tile indices      */
    "uniform usampler2D uKeys;\n"     /* R32UI: each map cell's key           */
    "out vec2 vUV; out vec2 vWorld; flat out float vMirror; out vec2 vUVR;\n"
    /* THE LAYERS the two atlases hold this tile in: x the tile atlas's page
       (the base atlas and its chain), y the restored atlas's -- the same page
       in the per-tile layout, and 0 in the neighbourhood atlas, one image */
    "flat out vec2 vLayers;\n"
    /* the mip chains' inputs (taChain in the FS): the base atlas's cell and the
       restored atlas's, carried as floats as vMirror is -- exact integers under
       2^24, and no integer varying for the GL-330 transform or the lab's ES */
    "flat out vec4 vCells; out vec2 vIn;\n"
    /* tagpu_edge_reflect over a non-negative dividend, and the cell's folds */
    "int taEdgeFold(int m, int n, out float flip, out float lo, out float hi){\n"
    "  int n2 = 2 * n;\n"
    "  int q = m < 0 ? m + n2 * ((-m) / n2 + 1) : m;\n"
    "  int p = q % n2;\n"
    "  int pm = p < n ? p : p - n;\n"
    "  flip = p < n ? 0.0 : 1.0;\n"
    "  lo = flip * (pm == 0 ? 1.0 : 0.0);\n"
    "  hi = flip * (pm == n - 1 ? 1.0 : 0.0);\n"
    "  return p < n ? p : n2 - 1 - p;\n"
    "}\n"
    /* a cell not drawn: one point outside the clip volume, no fragment */
    "void taNoCell(){\n"
    "  gl_Position = vec4(-2.0, -2.0, -2.0, 1.0);\n"
    "  vUV = vec2(0.0); vWorld = vec2(0.0); vMirror = 0.0; vUVR = vec2(0.0); vLayers = vec2(0.0);\n"
    "  vCells = vec4(0.0); vIn = vec2(0.0);\n"
    "}\n"
    "void main(){\n"
    "  int c = gl_InstanceID % uCols, r = gl_InstanceID / uCols;\n"
    "  ivec2 mc = uTile0 + ivec2(c, r);\n"
    "  bool offX = mc.x < 0 || mc.x >= uArea.x, offY = mc.y < 0 || mc.y >= uArea.y;\n"
    "  if ((offX || offY) && uMirror == 0) { taNoCell(); return; }\n"
    "  ivec2 s = mc;\n"
    "  vec2 f = vec2(0.0), lo = vec2(0.0), hi = vec2(0.0);\n"
    "  if (offX) s.x = taEdgeFold(mc.x, uArea.x, f.x, lo.x, hi.x);\n"
    "  if (offY) s.y = taEdgeFold(mc.y, uArea.y, f.y, lo.y, hi.y);\n"
    "  uint idx = texelFetch(uTileMap, s, 0).r;\n"
    "  if (idx >= uint(uAtlasN)) { taNoCell(); return; }\n"
    "  uint ac = uint(uAtlasCols), pr = uint(uPageRows), row = idx / ac;\n"
    "  vec2 t = vec2(float(idx % ac), float(row % pr));\n"
    "  float layer = float(row / pr);\n"
    "  float m = (offX || offY) ? 1.0 : 0.0;\n"
    "  vec2 aKey = vec2(0.0);\n"
    "  if (uNbhd == 1) {\n"
    "    uint key = texelFetch(uKeys, s, 0).r, nc = uint(uNbCols);\n"
    "    aKey = vec2(float(key % nc), float(key / nc));\n"
    "  }\n"
    /* CELL_PITCH 34, CELL_BORDER 1, TILE_PX 32 — held to those values by
       terr_atlas_consts_unchanged in tagpu_terr.c. An on-map cell has no flip
       and no fold, so every term below reduces to the map's own. A flipped
       axis runs its corner the other way, which swaps the quad's two texel
       edges.
       THE NUDGE, REFLECTED. TAGPU_EDGE_NUDGE moves every map quad the same
       way on screen, so a sample reads the texel at its world point plus
       e = NUDGE/uZoom: at 0.25x, where every sample sits on a texel boundary,
       that is what breaks the tie toward the next texel. A mirrored sample at
       w must read what the map's sample at its reflection r(w) reads, the
       texel under r(w) + e, and on a flipped axis that is an affine function
       of w running backwards: u = r(w) + e - (the source cell's origin). The
       quad carries that function exactly at its corners, wherever they sit,
       so the question is only WHICH quad each sample falls in -- and a sample
       belongs to the cell whose u lies in [0, 32), which on a flipped axis is
       the cell's own span moved the OTHER way by e. So a flipped quad is
       nudged +NUDGE, not -NUDGE: every sample then lands in the quad that
       owns its texel, the seam between two flipped cells included. At a fold
       (lo/hi) the neighbour is the map or a copy the right way round, nudged
       -NUDGE, and the shared edge keeps -NUDGE so the two quads meet with no
       gap and no overlap; the corner's u there is the same function's value,
       32 + 2e or 2e, which reads the guard ring only for the samples within
       2e of the fold -- where r(w) + e is past the tile's last texel, whose
       copy the guard ring is. On-map and unflipped axes are -NUDGE and u =
       the corner.
       THE RESTORED COLOUR'S UV, vUVR, is the same function over the cell the
       restored atlas holds: the tile's own cell in the per-tile atlas, or the
       KEY's cell in the neighbourhood atlas (uNbhd), whose ring is the real
       neighbours' texels rather than a copy -- which is the seam fix. A
       mirrored cell takes the key of the cell it reflects to, turned over
       with it, so its ring is still the texels beside it in the reflection. */
    "  vec2 k = mix(aCorner, 1.0 - aCorner, f);\n"
    "  vec2 fold = mix(lo, hi, aCorner);\n"
    "  vec2 back = f * (1.0 - fold);\n"
    "  vec2 g = vec2(float(c), float(r)) + aCorner;\n"
    "  vec2 aPos = uOrigin + g * 32.0;\n"
    "  vec2 aWorld = (vec2(uTile0) + g) * 32.0;\n"
    "  vec2 e = f * fold * (2.0 * " TAGPU_EDGE_NUDGE " / uZoom);\n"
    "  vec2 aUV = (t * 34.0 + 1.0 + k * 32.0 + e) * uTexel;\n"
    "  vUVR = uNbhd == 1 ? (aKey * 34.0 + 1.0 + k * 32.0 + e) * uTexelN : aUV;\n"
    /* THE CHAINS' CELLS AND THE IN-TILE COORDINATE: the cell each atlas holds
       this tile in (the restored one's is the key's under uNbhd, as vUVR's),
       and k * 32 + e, the very function both UVs are built on less the cell's
       origin -- so where level 0 reads texel floor(vIn) of its cell, a chain
       level reads the block that holds it, the nudge and the flip included. */
    "  vCells = vec4(t, uNbhd == 1 ? aKey : t);\n"
    "  vLayers = vec2(layer, uNbhd == 1 ? 0.0 : layer);\n"
    "  vIn = k * 32.0 + e;\n"
    "  vec2 p = (aPos - uZoomC) * uZoom + uZoomC - (1.0 - 2.0 * back) * " TAGPU_EDGE_NUDGE ";\n"
    "  gl_Position = vec4(p.x/uGame.x*2.0-1.0, p.y/uGame.y*2.0-1.0,\n"
    "                     clamp(1.0 - uEnc/uDepthScale, 0.0, 1.0), 1.0);\n"
    "  vUV = aUV; vWorld = aWorld; vMirror = m;\n"
    "}\n";
static const char* FS =
    "#version 330 core\n"
    "in vec2 vUV; in vec2 vWorld; flat in float vMirror; in vec2 vUVR;\n"
    "flat in vec4 vCells; in vec2 vIn; flat in vec2 vLayers;\n"
    "out vec4 frag;\n"
    "uniform sampler2D uPal;\n"        /* the engine's table: index 0 is the
                                          unexplored black (FOG_TERRAIN)    */
    "uniform sampler2DArray uAtlasRGB;\n" /* Classic++: the restored atlas, per
                                          tile or per neighbourhood, at vUVR */
    "uniform int uRestored;\n"         /* 1 = a restore is running or done:
                                          sample it where its alpha says so */
    "uniform sampler2D uHeight;\n"     /* R8 height per 16-px cell          */
    "uniform vec2 uHDim;\n"            /* its size: mapW16, mapH16; 0 = none */
    TAGPU_GLSL_FOG_UNIFORMS
    TAGPU_GLSL_FOG_FN
    TAGPU_GLSL_LIGHT_UNIFORMS
    TAGPU_GLSL_SHADOW_UNIFORMS
    /* the base atlas: the tile atlas's palette indices, R8, a layer a page
       (tagpu_vk_terr.c) -- what every texel is drawn from, through uPal
       (taBase) */
    "uniform sampler2DArray uBase;\n"
    /* declared LAST, so the block offsets every other uniform already has are
       the ones the generated header printed before it */
    TAGPU_GLSL_EDGE_UNIFORMS
    /* THE MIP CHAINS, declared after everything above for the same reason:
       the level this frame draws at (tagpu_chain_level, written at the pass's
       `record`), whether the restored atlas's chain is current, and the two
       chains (inc/tagpu_chain.h) */
    "uniform int uLod;\n"
    "uniform int uRestChain;\n"
    "uniform sampler2DArray uChainBase;\n"
    "uniform sampler2DArray uChainRest;\n"
    "uniform float uSea;\n"           /* the map's sea level, world units; 0 = no water */
    TAGPU_GLSL_LIGHT_FN
    TAGPU_GLSL_EDGE_FN
    /* A BASE TEXEL: the index at uv through the engine's table. The sampler is
       NEAREST, so the index is one texel's, never a blend of two, and an
       R8_UNORM texel reads back as k / 255, which the rounding returns as k --
       the colour is the table's entry exactly, as an RGBA8 atlas expanded
       through the same table would give it. */
    "vec3 taBase(vec2 uv){\n"
    "  return texelFetch(uPal, ivec2(int(texture(uBase, vec3(uv, vLayers.x)).r * 255.0 + 0.5), 0), 0).rgb;\n"
    "}\n"
    /* A CHAIN TEXEL. Tile level L is image level L-1, `32 >> L` texels a cell
       side, and cell (cx, cy) is at (cx, cy) * (32 >> L) there.
       THE BOUND: q is clamped into the cell's block, and the cell is inside
       the atlas grid the chain has -- a tile index under uAtlasN (the vertex
       stage culls the rest) or a key under the neighbourhood atlas's count --
       so every fetch is inside image level L-1.
       THE PROPERTY: for p in [0, 32) the block holds floor(p), the texel level
       0 samples; the nudge is inside p, so ties break as they do at level 0.
       `layer` is the page the cell is on, which the chain shares with its
       atlas, so the cell's coordinates are the page's own.
       THE C MIRROR is tagpu_chain_texel (src/tagpu_chain_ref.c): EDIT BOTH OR
       NEITHER. */
    "vec4 taChain(sampler2DArray s, vec2 cell, float layer, vec2 p){\n"
    "  int n = 32 >> uLod;\n"
    "  ivec2 q = clamp(ivec2(floor(p / float(1 << uLod))), ivec2(0), ivec2(n - 1));\n"
    "  return texelFetch(s, ivec3(ivec2(cell) * n + q, int(layer)), uLod - 1);\n"
    "}\n"
    /* the lab's normalAt (tascene-view.html): at a grid point, central
       differences of the height over 32 world units, coordinates clamped to
       the map; elevation and x/z are the same world units. The height is the
       engine's byte, so `* 255.0` gives it back exactly. */
    "float taH(ivec2 p){\n"
    "  p = clamp(p, ivec2(0), ivec2(uHDim) - 1);\n"
    "  return texelFetch(uHeight, p, 0).r * 255.0;\n"
    "}\n"
    /* THE SURFACE THE LIGHT FALLS ON is the one the player sees: the ground,
       or the water over it. So the normal is taken from max(height, sea) and
       the seabed's relief never reaches the light. The C twin is tagpu_feat.c's
       ground_lambert: EDIT BOTH OR NEITHER. */
    "float taLitH(ivec2 p){ return max(taH(p), uSea); }\n"
    "vec3 taGridN(ivec2 p){\n"
    "  float dx = (taLitH(p + ivec2(1, 0)) - taLitH(p - ivec2(1, 0))) * (1.0/32.0);\n"
    "  float dz = (taLitH(p + ivec2(0, 1)) - taLitH(p - ivec2(0, 1))) * (1.0/32.0);\n"
    "  return normalize(vec3(-dx, 1.0, -dz));\n"
    "}\n"
    /* the lab's terrain normal AT THIS FRAGMENT: the four grid-point normals
       of the 16-px cell it is in, interpolated exactly as the lab's two
       triangles per cell interpolate them (the diagonal runs (1,0)-(0,1)),
       so the field is the one the owner looked at, not a bilinear cousin */
    "vec3 taTerrN(vec2 w){\n"
    "  vec2 g = w * (1.0/16.0);\n"
    "  vec2 f = floor(g), t = g - f;\n"
    "  ivec2 c = ivec2(f);\n"
    "  vec3 n00 = taGridN(c), n10 = taGridN(c + ivec2(1, 0));\n"
    "  vec3 n01 = taGridN(c + ivec2(0, 1)), n11 = taGridN(c + ivec2(1, 1));\n"
    "  return t.x + t.y <= 1.0\n"
    "    ? n00 + t.x * (n10 - n00) + t.y * (n01 - n00)\n"
    "    : n11 + (1.0 - t.x) * (n01 - n11) + (1.0 - t.y) * (n10 - n11);\n"
    "}\n"
    /* HOW MUCH OF THE RELIEF THIS FRAGMENT TAKES, the lesser of two:
       - its own height over the sea, 0 at the waterline and under it, 1 from
         TAGPU_LIGHT_SHORE world units up. This is what makes water exactly
         level ground's 1.0;
       - the same of the cell's four grid points, interpolated and squared. The
         grid places the waterline to a cell and no better, and a map's art can
         miss it by several pixels (Anteer Strait's cliffs, 6 px), so a cliff's
         relief comes in across a cell: without this term its shade stands in
         the water as a hard dark rim.
       A point at height h is painted h/2 rows above its own z, so the water
       painted at row y is the water surface of z = y + sea/2, and that is where
       the height is read. MEASURED 2026-12-18 over 45 stock maps
       with a sea, against the water of the tile art in the band around each
       shore: the contour read there agrees with the art on 94.7 % of it, the
       best shift of each map on 95.1 %, and the contour read at y on 88.1 %. */
    "float taShore(vec2 w){\n"
    "  if (uSea < 0.5) return 1.0;\n"
    "  vec2 g = vec2(w.x, w.y + 0.5 * uSea) * (1.0/16.0);\n"
    "  vec2 f = floor(g), t = g - f;\n"
    "  ivec2 c = ivec2(f);\n"
    "  vec4 a = (vec4(taH(c), taH(c + ivec2(1, 0)), taH(c + ivec2(0, 1)), taH(c + ivec2(1, 1))) - uSea)\n"
    "           * (1.0/" TAGPU_GLSL_STR(TAGPU_LIGHT_SHORE) ");\n"
    "  vec4 k = clamp(a, 0.0, 1.0);\n"
    "  float own  = mix(mix(a.x, a.y, t.x), mix(a.z, a.w, t.x), t.y);\n"
    "  float cell = mix(mix(k.x, k.y, t.x), mix(k.z, k.w, t.x), t.y);\n"
    "  return min(clamp(own, 0.0, 1.0), cell * cell);\n"
    "}\n"
    /* the world point THIS FRAGMENT depicts -- (x, h, z + h/2), the lab's
       terrain vertex (tascene-view.html buildTerrainLab), h the height at
       the fragment over the same two triangles -- and its screen derivatives
       for the shadow's receiver-plane bias. The derivatives are ANALYTIC:
       the height is reconstructed here from the grid, so a dFdx() of it
       would jump at every cell edge (the lab interpolates the point as a
       varying, whose derivative is exact per triangle); the gradient of the
       triangle the fragment is in, times the derivative of vWorld, which IS
       a varying, is the same clean number. */
    "vec3 taTerrW(vec2 w, out vec3 dWdx, out vec3 dWdy){\n"
    "  vec2 g = w * (1.0/16.0);\n"
    "  vec2 f = floor(g), t = g - f;\n"
    "  ivec2 c = ivec2(f);\n"
    "  float h00 = taH(c), h10 = taH(c + ivec2(1, 0));\n"
    "  float h01 = taH(c + ivec2(0, 1)), h11 = taH(c + ivec2(1, 1));\n"
    "  float h, gx, gz;\n"
    "  if (t.x + t.y <= 1.0) {\n"
    "    h = h00 + t.x * (h10 - h00) + t.y * (h01 - h00);\n"
    "    gx = (h10 - h00) * (1.0/16.0); gz = (h01 - h00) * (1.0/16.0);\n"
    "  } else {\n"
    "    h = h11 + (1.0 - t.x) * (h01 - h11) + (1.0 - t.y) * (h10 - h11);\n"
    "    gx = (h11 - h01) * (1.0/16.0); gz = (h11 - h10) * (1.0/16.0);\n"
    "  }\n"
    "  vec2 sx = dFdx(w), sy = dFdy(w);\n"
    "  float hx = gx * sx.x + gz * sx.y, hy = gx * sy.x + gz * sy.y;\n"
    "  dWdx = vec3(sx.x, hx, sx.y + 0.5 * hx);\n"
    "  dWdy = vec3(sy.x, hy, sy.y + 0.5 * hy);\n"
    "  return vec3(w.x, h, w.y + 0.5 * h);\n"
    "}\n"
    "void main(){\n"
    /* the depicted world point and its derivatives FIRST, while the flow is
       still uniform (tagpu_glsl.h, the shadow half) */
    "  vec3 taWx = vec3(0.0), taWy = vec3(0.0);\n"
    "  vec3 taW = uHDim.x > 0.5 ? taTerrW(vWorld, taWx, taWy) : vec3(vWorld.x, 0.0, vWorld.y);\n"
    /* A CELL PAST THE MAP is the tile of the cell it mirrors, in the edge's
       tone and nothing else: no fog of war -- there is no ground out there to
       have explored -- and no light, for the reason at taEdge. The restored
       colour where the reveal has painted it, as on the map, and from the
       chains below level 0 by the rule of the branch further down. */
    "  if (vMirror > 0.5) {\n"
    "    if (uLod == 0) {\n"
    "      vec4 e = uRestored == 1 ? texture(uAtlasRGB, vec3(vUVR, vLayers.y)) : vec4(0.0);\n"
    "      frag = vec4(taEdge(e.a > 0.5 ? e.rgb : taBase(vUV), vWorld), 1.0);\n"
    "    } else {\n"
    "      vec4 e = uRestChain == 1 ? taChain(uChainRest, vCells.zw, vLayers.y, vIn) : vec4(0.0);\n"
    "      frag = vec4(taEdge(e.a > 0.5 ? e.rgb : taChain(uChainBase, vCells.xy, vLayers.x, vIn).rgb, vWorld), 1.0);\n"
    "    }\n"
    "    return;\n"
    "  }\n"
    /* terrain is the bottom layer: it paints the fog's black instead of
       discarding, and it darkens (never hides) in grey — the engine's rule */
    TAGPU_GLSL_FOG_TERRAIN
    /* the restored colour where the reveal has painted it -- alpha is the
       restorer's own "painted" mark, a cell it has not reached yet is alpha 0
       -- and the base atlas's colour elsewhere, so the reveal goes lit-base to
       lit-restored; lit by the lab's rule from the heightfield normal (the
       level normal under `light=0`: exactly 1.0 where no shadow falls); then the grey band
       as the RGB rule (renderers.md 2.6). Classic is this with `uRestored` 0
       and `uLambert` 0: the base atlas, NEAREST, as the engine's tiles. The
       quad spans exactly the tile's 32 texels, so no filtering to get wrong;
       a fragment landing exactly on the far edge reads the cell's replicated
       guard texel rather than the next cell (CELL_PITCH).
       BELOW A TEXEL A TARGET PIXEL (uLod >= 1, tagpu_chain_level) the same
       choice is made between the two atlases' chains at that level: the
       restored chain's alpha is its level 0's painted mark reduced, so a cell
       shows restored or base exactly as level 0 picks. uLod 0 is the atlases
       exactly as at 1x -- the same statements on the same inputs -- and the
       branch is on a uniform, so texture()'s implicit derivatives stay in
       uniform control flow. */
    "  vec3 c;\n"
    "  if (uLod == 0) {\n"
    "    vec4 t = uRestored == 1 ? texture(uAtlasRGB, vec3(vUVR, vLayers.y)) : vec4(0.0);\n"
    "    c = t.a > 0.5 ? t.rgb : taBase(vUV);\n"
    "  } else {\n"
    "    vec4 t = uRestChain == 1 ? taChain(uChainRest, vCells.zw, vLayers.y, vIn) : vec4(0.0);\n"
    "    c = t.a > 0.5 ? t.rgb : taChain(uChainBase, vCells.xy, vLayers.x, vIn).rgb;\n"
    "  }\n"
    "  if (uHDim.x > 0.5) c *= taLambert(uLambert == 1\n"
    "                                     ? mix(vec3(0.0, 1.0, 0.0), taTerrN(vWorld), taShore(vWorld))\n"
    "                                     : vec3(0.0, 1.0, 0.0),\n"
    "                                   taW, taWx, taWy);\n"
    TAGPU_GLSL_FOG_GREY_RGB("c")
    "  frag = vec4(c, 1.0);\n"
    "}\n";
#pragma GCC diagnostic pop

/* ---- the height grid: one R8 texel per 16-px cell, once per map ----
   Keyed on THE LEVEL (the packet's level generation, `ensure_atlas`'s key and
   for the same reason: LoadMap can hand the next level's grid the previous
   one's allocation, so no pointer says "new map") and on its own inputs --
   the grid pointer, the dims, and the tile set the atlas was built from --
   and re-checked every frame by ensure_height, because the set can be ready
   a frame before the grid is. A build that fails leaves
   s_hW 0, which is what the hand-over gates the lambert on -- the dimensions,
   never a texture name, which a previous map's build would leave standing --
   and is retried every 60 frames
   until it succeeds or the inputs change. Without a grid Classic++ terrain
   draws UNLIT -- the restored colour and the grey rule stay, only the
   lambert is skipped (uHDim 0 in the shader). */
static void build_height(const char* ta, unsigned frame, unsigned level)
{
    const char* grid = *(const char* const*)(ta + OFF_FEATMAP);
    int w = *(const int*)(ta + OFF_MAPW16), h = *(const int*)(ta + OFF_MAPH16);
    unsigned char* buf;
    int r, c;
    char b[160];
    s_hW = s_hH = 0;
    /* and the mirror goes with the dimensions, so that "s_hMirror is non-NULL"
       and "it is s_hW x s_hH bytes" are one fact rather than two: every exit
       below this point either fails, leaving no mirror, or installs one at the
       size it also sets. */
    free(s_hMirror); s_hMirror = NULL;
    s_hGrid = grid; s_hSet = s_setPtr; s_hLevel = level; s_hFrame = frame;
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096 || w > s_maxTex || h > s_maxTex) {
        flog("terr: height grid dims out of range -- Classic++ terrain draws unlit");
        return;
    }
    if (!ptr_ok(grid) || IsBadReadPtr(grid, (SIZE_T)w * (SIZE_T)h * FT_STRIDE)) {
        flog("terr: height grid unreadable -- Classic++ terrain draws unlit (retried)");
        return;
    }
    buf = (unsigned char*)malloc((size_t)w * (size_t)h);
    if (!buf) return;
    for (r = 0; r < h; r++)
        for (c = 0; c < w; c++)
            buf[(size_t)r * w + c] =
                *(const unsigned char*)(grid + ((size_t)r * w + c) * FT_STRIDE + FT_HEIGHT);
    /* THE MIRROR IS THE BUFFER, exactly as the atlas's: the
       memory the loop above filled, kept instead of freed, so the Vulkan lane's
       uHeight is those texels rather than a second read of the engine's grid.
       0.5 MB at 512x512 cells, 16 MB at the 4096 ceiling, and paid for only
       while the Vulkan lane is armed. `s_hW`/`s_hH` reach the consumer through
       the hand-over's `hDimW`/`hDimH`, and build_height keeps those in step
       with the mirror -- see the free at the top of this function. */
    if (s_mirrorWant) {
        free(s_hMirror);
        s_hMirror = buf;
        s_hMirrorSerial++;
    } else {
        free(s_hMirror);
        s_hMirror = NULL;
        free(buf);
    }
    s_hW = w; s_hH = h;
    _snprintf(b, sizeof b, "terr: height grid %dx%d uploaded from %p (Classic++ lighting)",
              w, h, (const void*)grid);
    flog(b);
}

/* once per frame after the atlas is known: (re)build when the inputs moved,
   or when the last attempt failed and 60 frames have passed */
static void ensure_height(const char* ta, unsigned frame, unsigned level)
{
    const char* grid = *(const char* const*)(ta + OFF_FEATMAP);
    int w = *(const int*)(ta + OFF_MAPW16), h = *(const int*)(ta + OFF_MAPH16);
    int same = s_hGrid == (const void*)grid && s_hSet == s_setPtr && s_hLevel == level;
    /* the mirror term: the only way to obtain one for a grid that is already
       uploaded is to build it again, once */
    if (s_hW > 0 && same && s_hW == w && s_hH == h &&
        (!s_mirrorWant || s_hMirror)) return;
    if (s_hW == 0 && same && s_hFrame != 0 && frame - s_hFrame < 60) return;
    build_height(ta, frame, level);
}

/* ---- the atlas: laid out once per map, never per frame ----
   KEYED ON THE LEVEL. LoadMap 0x483610 allocates the tile set and stores its
   pointer at 0x483B68, writes its count and pixels at 0x483B72..0x483BA4 and
   nowhere else, and the map-free routine 0x483DD0 frees and nulls it
   (0x483ECA) inside the level teardown: from LoadMap to the teardown the set
   is immutable (DISASSEMBLED 2026-11-03, every store to and through
   main+0x14283). But the next level's MEM_Alloc can return the same address
   for a set of the same count -- the same map loaded twice, or two maps with
   equal tile counts -- so pointer and count are not a level's identity, and
   keyed on them alone the atlas, the height grid and the neighbourhood keys
   would stay the previous level's. The packet's `level_gen` moves at every
   level end, and the world passes run only on an in-play packet
   (tagpu_native.c), so the generation the gather is handed is a live level's:
   it is the key. The pointer and count tests stay beside it for what they
   catch within a level -- a device-limit rebuild is the same set, and only a
   new level or a new set drops the restore.

   WHAT IS READ, AND WHEN. This function reads the set's header and probes its
   pixels once a layout; `terr_band` reads the pixels a band at a time. Both
   run inside the render thread's pass, which tagpu_reclaim's fence keeps the
   level teardown out of, and both on a frame whose gather passed this
   function for the packet's level. Why those reads are of live memory is a
   bound and the lifetime above, not the probes: every index read is under a
   count this frame held to the set's own block (`set_block_bytes`, below), and
   the block's free is inside the fenced teardown (cross-thread-engine-reads.md
   §2, §4, with the fence's residuals stated there). */

/* One tile into its 34-texel cell, the guard ring copied from its edge.
   `cell` is the cell's top-left texel in rows `pitch` texels apart. */
static void cut_tile(unsigned char* cell, int pitch, const unsigned char* src)
{
    unsigned char* dst = cell + (size_t)CELL_BORDER * pitch + CELL_BORDER;
    int r;
    for (r = 0; r < TILE_PX; r++) {
        unsigned char* row = dst + (size_t)r * pitch;
        memcpy(row, src + (size_t)r * TILE_PX, TILE_PX);
        row[-1] = row[0];                       /* left  border column */
        row[TILE_PX] = row[TILE_PX - 1];        /* right border column */
    }
    memcpy(cell, dst - CELL_BORDER, CELL_PITCH);                    /* top    */
    memcpy(cell + (size_t)(CELL_PITCH - 1) * pitch,                 /* bottom */
           dst + (size_t)(TILE_PX - 1) * pitch - CELL_BORDER, CELL_PITCH);
}

/* THE SET'S BLOCK SIZE, the allocator's own answer: `MEM_Size 0x4D8360(p)`
   (cdecl) under the allocator's section `0x528A28` (`0x4DA780`), the locks and
   the order `0x4D85B0` takes around its own call at `0x4D85E7` -- the shape of
   tagpu_gui_hook.c's `mem_block_size`, DISASSEMBLED there. The block is live
   under the fence: the set pointer is the engine's, and its free (`0x483E5C`)
   is inside the teardown the reclaim fence keeps out of this pass -- with the
   fence's timeout and an unarmed reclaim as its residuals
   (cross-thread-engine-reads.md §2 Hole 1, thread-safe-destruction.md §10b).
   Nothing that holds that section waits on this thread. */
typedef CRITICAL_SECTION* (__cdecl *terr_mem_lock_fn)(void);
typedef unsigned (__cdecl *terr_mem_size_fn)(unsigned block);
static unsigned set_block_bytes(const void* set)
{
    CRITICAL_SECTION* cs = ((terr_mem_lock_fn)(size_t)0x004DA780u)();
    unsigned n;
    EnterCriticalSection(cs);
    n = ((terr_mem_size_fn)(size_t)0x004D8360u)((unsigned)(size_t)set);
    LeaveCriticalSection(cs);
    return n;
}

/* The spool's tiles [first, first + n) into `dst`, n <= TAGPU_TERR_ATLAS_COLS; a
   read that fails leaves zeros, which the atlas then shows, and is said once a
   spool. RENDER THREAD. */
static void spool_tiles(int first, int n, unsigned char* dst)
{
    static unsigned s_badSaid;
    if (tagpu_tilespool_read(s_spool, first, n, dst) || s_badSaid == s_spoolSerial) return;
    s_badSaid = s_spoolSerial;
    flog("terr: a read of the tile spool failed - those tiles show as index 0");
}

/* The spool LoadTNTFile filled for this map, when the engine's set holds no tiles:
   1 with `*sp` a reference the caller keeps or drops, 0 for none. */
static int spool_current(TAGPU_TILESPOOL** sp, unsigned* serial)
{
    *sp = tagpu_tilespool_take(serial);
    return *sp != NULL;
}

static int ensure_atlas(const char* ta, unsigned level)
{
    const int* set = *(const int* const*)(ta + OFF_TILESET);
    const unsigned char* pix;
    TAGPU_TILESPOOL* sp = NULL;
    unsigned bytes, spSerial = 0, laidSerial;
    int count, cols, pageRows, pages, w, rows, h, cells, j;
    char b[192];

    if (!ptr_ok(set) || IsBadReadPtr((void*)set, 8)) return 0;
    count = set[0];
    pix = (const unsigned char*)(size_t)(unsigned)set[1];
    if (count < 0 || count > MAX_TILES) return 0;
    /* THE BOUND EVERY PIXEL READ RESTS ON, asked every frame before the
       identity test: the pixels start 8 bytes into the set's own block
       (below) and `count` tiles of them end inside it. So `terr_band`, which
       reads only tiles under the count this frame's test passed, reads inside
       the allocation the live pointer names -- whatever the count says,
       including in the instructions between LoadMap's store of a new block's
       pointer (0x483B68) and of its count (0x483B72), when the count is
       whatever the block held before. */
    bytes = set_block_bytes(set);
    if (bytes < 8 || (unsigned)count > (bytes - 8) / TILE_BYTES) return 0;
    /* A SET OF NO TILES IS A MAP WHOSE TILES ARE THE SPOOL'S, and the spool is
       that map's or none, by two orderings. LoadTNTFile was replaced
       (tagpu_terrown.c, THE TILE SPOOL): it publishes this map's spool, or none,
       on the loader thread before LoadMap stores the set's pointer (0x483B68),
       and this thread reads the pointer before it takes the spool. And the
       previous map's set is freed (0x483E5C) and its pointer cleared (0x483ECA)
       by the level teardown, which the reclaim fence keeps out of this pass, so
       no pass sees an old set while a new spool stands. The residual is the
       fence's own: a pass past its timeout can pair an old set with the next
       map's spool for one layout (cross-thread-engine-reads.md §2 Hole 1); its
       reads are still of the spool it holds. Every tile index this atlas reads is
       under the spool's own count, and every read is of the spool's own section,
       whatever the pairing. */
    if (count == 0) {
        if (!s_spoolRow || !spool_current(&sp, &spSerial)) return 0;
        count = tagpu_tilespool_count(sp);
        if (count <= 0 || count > MAX_TILES) { tagpu_tilespool_drop(sp); return 0; }
    }
    /* THE LAYOUT IS THE DEVICE'S, decided before any tile is read: as many
       columns as `s_maxTex` allows, at most 256, and pages of as many rows
       (tagpu_terr.h). It refuses only a limit under Vulkan's floor, which no
       conformant device reports -- said once, and the frame then draws no
       terrain, because on this backend nothing of the engine's own frame
       reaches the screen. The refusal is arithmetic, so it costs nothing a
       frame. */
    if (!tagpu_terr_atlas_layout(count, s_maxTex, &cols, &pageRows, &pages)) {
        tagpu_tilespool_drop(sp);
        if (s_fitBadN != count || s_fitBadDim != s_maxTex) {
            s_fitBadN = count; s_fitBadDim = s_maxTex;
            _snprintf(b, sizeof b, "terr: a 2D image limit of %d is under Vulkan's floor of %d - "
                                   "no terrain atlas for %d tiles", s_maxTex, TAGPU_TERR_MIN_DIM, count);
            flog(b);
        }
        return 0;
    }
    s_fitBadN = s_fitBadDim = 0;
    /* THE PIXELS ARE INSIDE THE SET'S OWN BLOCK: LoadMap makes one MEM_Alloc of
       count * 1024 + 8 (0x483B5A/0x483B63) and writes set[1] = set + 8
       (0x483B7D/0x483B80), DISASSEMBLED. A set whose second word is anything
       else is one LoadMap has stored the pointer of (0x483B68) and not yet
       filled in (0x483B80): refused until it is. */
    if (pix != (const unsigned char*)set + 8) { tagpu_tilespool_drop(sp); return 0; }
    /* in the spool's case the pixels are not the set's */
    if (sp) pix = NULL;
    /* the identity test before the probe, which walks megabytes of tile art;
       the probe is a sanity filter, the bound above is the argument */
    if (s_atlasBuilt && s_atlasLevel == level && s_setPtr == (const void*)set &&
        s_setCount == count && s_setPix == pix && s_spoolSerial == spSerial &&
        s_atlasCols == cols && s_atlasPageH == pageRows * CELL_PITCH) {
        tagpu_tilespool_drop(sp);
        return 1;
    }
    if (!sp && (!ptr_ok(pix) || IsBadReadPtr((void*)pix, (SIZE_T)count * TILE_BYTES))) return 0;
    /* THE SPOOL THE ATLAS IS CUT FROM is held from here until another layout:
       the reference keeps its section alive whatever the loader publishes */
    if (s_spool != sp) {
        tagpu_tilespool_drop(s_spool);
        s_spool = sp;
    } else {
        tagpu_tilespool_drop(sp);
    }
    laidSerial = s_spoolSerial;
    s_spoolSerial = spSerial;

    /* EVERY TILE FITS: `w` and a page's height are both at most `s_maxTex`,
       and the tall atlas is at most `pages` of them (tagpu_terr.h) */
    w = cols * CELL_PITCH;
    rows = (count + cols - 1) / cols;
    h = rows * CELL_PITCH;

    /* THE ORACLE'S TILES, the cells the consumer's check takes (tagpu_terr.h,
       `samples`): copied now, while the set is known live, so the check never
       needs the atlas whole */
    cells = cols * rows;
    for (j = 0; j < TAGPU_TERR_SAMPLES; j++) {
        const int c = (int)((long long)j * cells / TAGPU_TERR_SAMPLES);
        unsigned char* d = s_samples + (size_t)j * TILE_BYTES;
        if (c >= count) memset(d, 0, TILE_BYTES);
        else if (s_spool) spool_tiles(c, 1, d);
        else memcpy(d, pix + (size_t)c * TILE_BYTES, TILE_BYTES);
    }
    s_sampleCells = cells;

    /* a new level or a different set is a new map: drop a restore still
       running on the old one -- its frame list and its neighbourhood keys --
       and start over. A new column count or page height is a new layout of
       the same map, and the restore's frames and neighbourhoods are
       rectangles in the old one, so it is dropped too. */
    if (s_atlasLevel != level || s_setPtr != (const void*)set || s_setCount != count ||
        s_setPix != pix || laidSerial != spSerial || s_atlasCols != cols ||
        s_atlasPageH != pageRows * CELL_PITCH) {
        s_rgbState = 0;
        rlist_drop();
    }
    s_atlasCols = cols; s_atlasW = w;
    s_atlasPageH = pageRows * CELL_PITCH;
    s_atlasH = h;
    s_atlasN = count;
    s_setPtr = (const void*)set; s_setCount = count; s_setPix = pix;
    s_atlasLevel = level;
    s_atlasBuilt = 1;
    /* A NEW SERIAL FOR EVERY LAYOUT, never 0: the consumer's image holds the
       serial it was filled for, and a band is cut only for the serial asked */
    if (++s_atlasSerial == 0) s_atlasSerial = 1;
    _snprintf(b, sizeof b, "terr: atlas laid out %dx%d for %d tiles, %d page(s) of %d rows, "
                           "%d band(s) of %d rows (set=%p pix=%p%s, %d KB)", w, h, count, pages,
              pageRows, (rows + TAGPU_TERR_BAND_ROWS - 1) / TAGPU_TERR_BAND_ROWS,
              TAGPU_TERR_BAND_ROWS, (void*)set, (void*)pix, s_spool ? " spool" : "",
              (count * TILE_BYTES) >> 10);
    flog(b);
    return 1;
}

/* THE BAND: atlas rows [row, row + n) cut into `s_band`, `s_atlasW` texels a
   row, from the set `ensure_atlas` laid out this frame. Returns n, 0 when there
   is nothing to cut. n is clamped to the band buffer's rows and to the atlas,
   and every tile index read is under `s_atlasN`, which `ensure_atlas` probed. A
   cell past the last tile is zeros, as it is in the device's image. */
static int terr_band(int row, int n)
{
    const int rows = s_atlasCols > 0 ? s_atlasH / CELL_PITCH : 0;
    int r, c;
    if (!s_band || (!s_setPix && !s_spool) || row < 0 || row >= rows) return 0;
    if (n > TAGPU_TERR_BAND_ROWS) n = TAGPU_TERR_BAND_ROWS;
    if (n > rows - row) n = rows - row;
    for (r = 0; r < n; r++) {
        unsigned char* line = s_band + (size_t)r * CELL_PITCH * s_atlasW;
        const int t0 = (row + r) * s_atlasCols;
        /* a row's tiles are consecutive in the spool: one read a row */
        if (s_spool && t0 < s_atlasN)
            spool_tiles(t0, s_atlasN - t0 < s_atlasCols ? s_atlasN - t0 : s_atlasCols, s_spoolRow);
        for (c = 0; c < s_atlasCols; c++) {
            const int t = t0 + c;
            unsigned char* cell = line + (size_t)c * CELL_PITCH;
            if (t < s_atlasN) {
                cut_tile(cell, s_atlasW, s_spool ? s_spoolRow + (size_t)c * TILE_BYTES
                                                 : s_setPix + (size_t)t * TILE_BYTES);
            } else {
                int y;
                for (y = 0; y < CELL_PITCH; y++)
                    memset(cell + (size_t)y * s_atlasW, 0, (size_t)(s_atlasCols - c) * CELL_PITCH);
                break;
            }
        }
    }
    return n;
}

void tagpu_terr_atlas_want(unsigned serial, int row)
{
    s_wantSerial = serial;
    s_wantRow = row;
}

/* ---- Classic++: the restore ORDER, which is this side's half of it ----
   Every tile of the set as a frame, visible ones first, and since the cells
   show as they land the order is what the player watches: a tile's
   rank is the Chebyshev distance in cells from the CENTRE of the last gathered
   rect to the nearest map cell that uses it, so the reveal radiates from the
   middle of the screen, reaches the viewport's edge at rank ~half its span and
   carries on outward across the map at the same pace. (Ranking the whole rect
   0 would restore the visible cells in tile-index order -- a scatter.) The
   set holds every tile the map references and nothing else, so no tile is
   left unranked, but an unreferenced one would simply go last. */
static int* restore_order(const char* ta, int count)
{
    const unsigned short* tmap = *(const unsigned short* const*)(ta + OFF_TILEMAP);
    int mapW16 = *(const int*)(ta + OFF_MAPW16), mapH16 = *(const int*)(ta + OFF_MAPH16);
    int stride = mapW16 / 2, mrows = mapH16 / 2, my, mx, i, maxRank = 0, *rank, *order, *bucket, *next;
    int cx = s_rectTx0 + s_rectCols / 2, cy = s_rectTy0 + s_rectRows / 2;
    if (!ptr_ok(tmap) || stride <= 0 || mrows <= 0 || stride > 2048 || mrows > 2048) return NULL;
    rank = (int*)malloc((size_t)count * sizeof *rank);
    order = (int*)malloc((size_t)count * sizeof *order);
    if (!rank || !order) { free(rank); free(order); return NULL; }
    for (i = 0; i < count; i++) rank[i] = 8192;
    for (my = 0; my < mrows; my++) {
        int dy = my < cy ? cy - my : my - cy;
        for (mx = 0; mx < stride; mx++) {
            int dx = mx < cx ? cx - mx : mx - cx;
            int d = dx > dy ? dx : dy, idx = tmap[(size_t)my * stride + mx];
            if (idx < count && d < rank[idx]) rank[idx] = d;
        }
    }
    for (i = 0; i < count; i++) if (rank[i] > maxRank) maxRank = rank[i];
    /* counting sort by rank, stable in tile order */
    bucket = (int*)calloc((size_t)maxRank + 2, sizeof *bucket);
    next = (int*)calloc((size_t)maxRank + 2, sizeof *next);
    if (!bucket || !next) { free(bucket); free(next); free(rank); free(order); return NULL; }
    for (i = 0; i < count; i++) bucket[rank[i] + 1]++;
    for (i = 1; i <= maxRank + 1; i++) bucket[i] += bucket[i - 1];
    for (i = 0; i < count; i++) order[bucket[rank[i]] + next[rank[i]]++] = i;
    free(bucket); free(next); free(rank);
    return order;
}

/* ---- Classic++: the NEIGHBOURHOOD KEYS ----------------------------------
   A tile restored alone has seams: the network sees zeros past its edge where
   the map has the next tile. A cell restored with its eight neighbours around
   it is exactly what a restore of the whole map gives there
   (tagpu_restoreglsl.h, TAGPU_RNBFRAME), and cells that share a tile AND its
   eight neighbours share the result -- so there is one restore per KEY, the
   distinct (tile, eight neighbours, map sides) over the map's cells: King of
   the Hill's 69,958 cells are 26,827 keys (D5).

   THE KEY IS THE FRAME tagpu_rcore_nb_frame BUILDS FOR THE CELL, less its
   destination: the centre's origin, the eight neighbours' and the edge bits.
   Origins stand one-to-one for tile ids in the base atlas, so equal frames
   are equal windows, and the one rule that builds a key is the one the
   self-test's map is built by. The tile map is read ONCE, into a copy, and
   every id in it is bounded by the atlas (`s_atlasN`) before any key is made:
   a map naming a tile the atlas does not hold gets no neighbourhoods rather
   than a frame that reads outside it.

   THE ATLAS IS ONE IMAGE, near square, on CELL_PITCH: `s_maxTex` bounds its
   side, so a map with more keys than one image of this device holds keeps
   the per-tile request. Whether the device has the memory is the consumer's
   (D10). */
typedef struct { const unsigned short* ids; int w; } NBMAP;

static unsigned nb_org(void* ctx, int x, int y)
{
    const NBMAP* m = (const NBMAP*)ctx;
    int t = m->ids[(size_t)y * m->w + x];
    return (unsigned)((t % s_atlasCols) * CELL_PITCH + CELL_BORDER) |
           (unsigned)((t / s_atlasCols) * CELL_PITCH + CELL_BORDER) << 16;
}

static unsigned nb_hash(const TAGPU_RNBFRAME* f)
{
    unsigned h = 2166136261u, v[10];
    int i;
    v[0] = (unsigned)f->f.ax | (unsigned)f->f.ay << 16;
    v[1] = (unsigned)f->edge;
    memcpy(v + 2, f->nbo, sizeof f->nbo);
    for (i = 0; i < 10; i++) { h ^= v[i]; h *= 16777619u; h ^= h >> 15; }
    return h;
}

static int nb_same(const TAGPU_RNBFRAME* a, const TAGPU_RNBFRAME* b)
{
    return a->f.ax == b->f.ax && a->f.ay == b->f.ay && a->edge == b->edge &&
           !memcmp(a->nbo, b->nbo, sizeof a->nbo);
}

/* the open-addressed index of the keys so far, at least twice their count */
static int nb_rehash(int** tab, int* cap, const TAGPU_RNBFRAME* keys, int n)
{
    int c = *cap ? *cap * 2 : 65536, i;
    int* t = (int*)malloc((size_t)c * sizeof *t);
    if (!t) return 0;
    for (i = 0; i < c; i++) t[i] = -1;
    for (i = 0; i < n; i++) {
        unsigned h = nb_hash(&keys[i]) & (unsigned)(c - 1);
        while (t[h] >= 0) h = (h + 1) & (unsigned)(c - 1);
        t[h] = i;
    }
    free(*tab);
    *tab = t; *cap = c;
    return 1;
}

/* Build the keys of the map `ta` holds, the centre-out order over them and
   their frames, into the neighbourhood statics. 0 with the reason in the log
   when the map gets none; the per-tile list stands either way. */
static int nb_build(const char* ta)
{
    const unsigned short* tmap = *(const unsigned short* const*)(ta + OFF_TILEMAP);
    int mapW16 = *(const int*)(ta + OFF_MAPW16), mapH16 = *(const int*)(ta + OFF_MAPH16);
    const int w = mapW16 / 2, h = mapH16 / 2;
    const int cx = s_rectTx0 + s_rectCols / 2, cy = s_rectTy0 + s_rectRows / 2;
    unsigned short* ids = NULL;
    int *cellKey = NULL, *tab = NULL, *rank = NULL, *order = NULL, *bucket = NULL;
    TAGPU_RNBFRAME* keys = NULL;
    TAGPU_RNBFRAME* frames = NULL;
    int cap = 0, n = 0, kcap = 0, x, y, i, maxRank = 0, cols, rows, ok = 0;
    NBMAP m;
    char b[200];
    const char* why = "terr: the neighbourhood keys could not be allocated - the terrain restores per tile";

    if (!ptr_ok(tmap) || w <= 0 || h <= 0 || w > 2048 || h > 2048) return 0;
    ids = (unsigned short*)malloc((size_t)w * h * sizeof *ids);
    cellKey = (int*)malloc((size_t)w * h * sizeof *cellKey);
    if (!ids || !cellKey) goto out;
    memcpy(ids, tmap, (size_t)w * h * sizeof *ids);
    for (i = 0; i < w * h; i++)
        if (ids[i] >= s_atlasN) {
            _snprintf(b, sizeof b, "terr: map cell %d names tile %d past the atlas's %d - "
                                   "the terrain restores per tile", i, ids[i], s_atlasN);
            why = b;
            goto out;
        }
    m.ids = ids; m.w = w;
    if (!nb_rehash(&tab, &cap, keys, 0)) goto out;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            TAGPU_RNBFRAME f;
            unsigned hh;
            int d = (x < cx ? cx - x : x - cx), dy = (y < cy ? cy - y : y - cy);
            if (dy > d) d = dy;
            tagpu_rcore_nb_frame(&f, x, y, w, h, nb_org, &m, TILE_PX, TILE_PX, 0, 0, CELL_BORDER);
            hh = nb_hash(&f) & (unsigned)(cap - 1);
            while (tab[hh] >= 0 && !nb_same(&keys[tab[hh]], &f)) hh = (hh + 1) & (unsigned)(cap - 1);
            if (tab[hh] < 0) {
                if (n == kcap) {
                    int nc = kcap ? kcap * 2 : 4096;
                    TAGPU_RNBFRAME* nk = (TAGPU_RNBFRAME*)realloc(keys, (size_t)nc * sizeof *nk);
                    int* nr = (int*)realloc(rank, (size_t)nc * sizeof *nr);
                    if (nk) keys = nk;
                    if (nr) rank = nr;
                    if (!nk || !nr) goto out;
                    kcap = nc;
                }
                keys[n] = f; rank[n] = d;
                tab[hh] = n++;
                if (2 * n > cap) {
                    if (!nb_rehash(&tab, &cap, keys, n)) goto out;
                }
                cellKey[(size_t)y * w + x] = n - 1;
            } else {
                cellKey[(size_t)y * w + x] = tab[hh];
                if (d < rank[tab[hh]]) rank[tab[hh]] = d;
            }
        }
    /* the atlas: near square, one CELL_PITCH cell a key */
    for (cols = 1; cols * cols < n; cols++) ;
    rows = (n + cols - 1) / cols;
    if (cols * CELL_PITCH > s_maxTex || rows * CELL_PITCH > s_maxTex) {
        _snprintf(b, sizeof b, "terr: %d neighbourhood keys need a %dx%d atlas, past this device's %d - "
                               "the terrain restores per tile", n, cols * CELL_PITCH, rows * CELL_PITCH, s_maxTex);
        why = b;
        goto out;
    }
    /* the centre-out order (restore_order's rule, over keys): counting sort
       by rank, stable in key order */
    for (i = 0; i < n; i++) if (rank[i] > maxRank) maxRank = rank[i];
    order = (int*)malloc((size_t)n * sizeof *order);
    bucket = (int*)calloc((size_t)maxRank + 2, sizeof *bucket);
    frames = (TAGPU_RNBFRAME*)malloc((size_t)n * sizeof *frames);
    if (!order || !bucket || !frames) goto out;
    for (i = 0; i < n; i++) bucket[rank[i] + 1]++;
    for (i = 1; i <= maxRank + 1; i++) bucket[i] += bucket[i - 1];
    for (i = 0; i < n; i++) order[bucket[rank[i]]++] = i;
    for (i = 0; i < n; i++) {
        frames[i] = keys[i];
        frames[i].f.dx = (i % cols) * CELL_PITCH + CELL_BORDER;
        frames[i].f.dy = (i / cols) * CELL_PITCH + CELL_BORDER;
    }
    /* UNDER `tagpu_restoredump.on`, THE MAP BESIDE THE RESTORER'S DUMP of this
       atlas: every cell's tile and key, which tools/restore-dumpcheck.py
       --whole-map holds the painted cells to a restore of the whole map with.
       "TNB1", then W, H, the atlas's columns, CELL_PITCH, CELL_BORDER,
       TILE_PX and the tile atlas's columns as int32, then W x H u16 tiles and W x H int32
       keys. */
    if (GetFileAttributesA("tagpu_restoredump.on") != INVALID_FILE_ATTRIBUTES) {
        FILE* mf = fopen("tagpu_restore_terr_vk.map", "wb");
        if (mf) {
            const int hd[7] = { w, h, cols, CELL_PITCH, CELL_BORDER, TILE_PX, s_atlasCols };
            fwrite("TNB1", 1, 4, mf);
            fwrite(hd, sizeof hd[0], 7, mf);
            fwrite(ids, sizeof *ids, (size_t)w * h, mf);
            fwrite(cellKey, sizeof *cellKey, (size_t)w * h, mf);
            fclose(mf);
        }
    }
    s_cellKey = cellKey; cellKey = NULL;
    s_keyW = w; s_keyH = h;
    s_keySerial++;
    s_nbFrames = frames; frames = NULL;
    s_nbOrder = order; order = NULL;
    s_nbN = n; s_nbCols = cols; s_nbW = cols * CELL_PITCH; s_nbH = rows * CELL_PITCH;
    _snprintf(b, sizeof b, "terr: %d neighbourhood keys over %dx%d cells, a %dx%d atlas (%u KB)",
              n, w, h, s_nbW, s_nbH, (unsigned)(((size_t)s_nbW * s_nbH * 4) >> 10));
    flog(b);
    ok = 1;
out:
    if (!ok) flog(why);
    free(ids); free(cellKey); free(tab); free(rank); free(order); free(bucket);
    free(keys); free(frames);
    return ok;
}

/* ONE REQUEST PER TILE SET, AND NO REPAINT IS OWED: the restore's input is the
   base atlas, built from the engine's table, which nothing in play writes
   (tagpu_pal.h). The Gamma factor is applied to the finished world image,
   after the restore, so a factor that moves leaves every restored tile
   right. */
static int restore_publish(const char* ta)
{
    /* the ART's palette: the tileability test's, and -- through the base
       atlas -- the restore's own input */
    const unsigned char* art = tagpu_pal_engine();
    int n = s_atlasN, i;
    int* order;
    int* wrap;
    TAGPU_RGLSL_FRAME* frames;
    /* A REQUEST FOR NOTHING IS NOT A REQUEST. `malloc(0)` may hand back a
       non-NULL pointer, and `restored` below is keyed on `s_rFrames` being
       non-NULL -- so an atlas of zero tiles would publish "a restore stands"
       with a list of zero frames, and the consumer's own test is
       `restoreFrames && restoreN >= 1`. The two predicates would disagree
       across the seam about the same fact. `ensure_atlas` refuses `count <= 0`
       today; this is the BOUND that holds whatever it comes to accept. */
    if (n < 1) return 0;
    order = restore_order(ta, n);
    frames = (TAGPU_RGLSL_FRAME*)malloc((size_t)n * sizeof *frames);
    wrap = (int*)calloc((size_t)n, sizeof *wrap);
    if (!order || !frames || !wrap) {
        free(order); free(frames); free(wrap);
        flog("terr: restore order alloc failed");
        return 0;
    }
    /* EVERY TILE'S TILEABILITY, in tile order: the spool is read a row of tiles
       at a time, the engine's set in place */
    for (i = 0; art && i < n; i += TAGPU_TERR_ATLAS_COLS) {
        const int k = n - i < TAGPU_TERR_ATLAS_COLS ? n - i : TAGPU_TERR_ATLAS_COLS;
        const unsigned char* px = s_setPix ? s_setPix + (size_t)i * TILE_BYTES : s_spoolRow;
        int j;
        if (!s_setPix) spool_tiles(i, k, s_spoolRow);
        for (j = 0; j < k; j++)
            wrap[i + j] = tagpu_rglsl_tileable(px + (size_t)j * TILE_BYTES, TILE_PX, TILE_PX,
                                               art, -1);
    }
    for (i = 0; i < n; i++) {
        int t = order[i];
        TAGPU_RGLSL_FRAME* f = &frames[i];
        f->ax = f->dx = (t % s_atlasCols) * CELL_PITCH + CELL_BORDER;
        f->ay = f->dy = (t / s_atlasCols) * CELL_PITCH + CELL_BORDER;
        f->w = f->h = TILE_PX; f->border = CELL_BORDER; f->key = -1;   /* tiles are opaque */
        f->padR = f->padB = 0;                                          /* no alignment slack */
        f->wrap = wrap[t];
    }
    free(order);
    free(wrap);
    /* THE LIST IS THE HAND-OVER, so it is retained rather than freed and the
       serial is bumped by the drop -- a DROP IS NEWS, it is how a consumer
       learns the atlas it was painting is not this map's. Ownership stays
       ours; the consumer copies what it needs. */
    rlist_drop();                      /* whatever was there is the old list */
    s_rFrames = frames;
    s_rFrameN = n;
    nb_build(ta);
    if (s_log) {
        char b[160];
        _snprintf(b, sizeof b, "terr: restore request published -- %d frames, "
                  "%dx%d atlas, %d neighbourhoods, serial %u",
                  n, s_atlasW, s_atlasH, s_nbN, s_rSerial);
        flog(b);
    }
    return 1;
}

/* Once per frame after the atlas is known: publish the restore request when
   Classic++ is on and none stands for this tile set. There is no second
   publish: nothing the restore reads moves in play (restore_publish).

   THE PAINTING IS THE CONSUMER'S; THE ORDER IS OURS. This side owns
   `restore_order` above -- the centre-out reveal the player watches -- and the
   frame list; the Vulkan pass owns the image, the job and the progress
   (tagpu_vk_terr.c). */
static void restore_step(const char* ta)
{
    /* the request is only worth building when something asked for it: until
       the arm above takes there is no painter on this lane and the terrain
       draws its base atlas */
    if (!s_rvkWant) return;
    if (!tagpu_classicpp_assets() || !s_atlasBuilt || (!s_setPix && !s_spool)) return;
    if (s_rgbState != 0) return;
    if (!s_rectValid) return;              /* the order wants a viewport: next frame */
    if (!tagpu_pal_engine()) return;       /* ...and the engine's table: next frame  */
    if (!restore_publish(ta)) {
        s_rgbState = -1;
        flog("terr: the restore request could not be built; Classic++ terrain draws its base atlas");
        return;
    }
    s_rgbState = 1;
}

/* The cell a coordinate lies in: a FLOOR. The engine's own arithmetic
   (`cdq; and edx,0x1f; add; sar 5`) divides toward zero, which is the same
   number for every eye >= 0 — and those are the only windows the stock pass
   draws, since the window check at 0x484057 hands any other to
   terrain_window_draw. Past the map's top or left edge (an eye < 0, which the
   centre clamp reaches) toward zero would start the grid one cell late and
   leave the view's leading edge, up to 31 game px of it, undrawn: off the map,
   so skipped under black either way, and a band of clear colour under the
   mirror. */
static int div32_floor(int v) { return v >= 0 ? v / 32 : -((-v + 31) / 32); }
static int ceil32(int v)      { int q = div32_floor(v); return (v - q * 32) ? q + 1 : q; }

/* THE LEVEL'S TILE MAP, COPIED ONCE A LEVEL, on this thread under the same
   fence as every other read of it here (tagpu_terr.h; thread-split.allow).

   KEYED ON THE PACKET'S LEVEL GENERATION, NOT ON A POINTER. LoadMap 0x483610
   allocates the map at 0x483969 and fills it with its one `rep movs`
   (0x48397D), and the map-free routine 0x483DD0, inside the level teardown,
   frees and nulls it (0x483EED); nothing else in the exe stores to the
   pointer or through it, so between the two the map does not change.
   DISASSEMBLED (2026-11-03: every displacement and base-register form of
   main+0x1428B, every escape of the loaded pointer). Its identity is not a
   level's, though: the next level's allocation can come back at the same
   address, so a pointer compare could keep the previous level's tiles. The
   packet's `level_gen` moves at every level end, whoever noticed it, so a
   copy made under one generation is that level's.
   Re-made too when the map's dimensions are not the copy's, which the facts
   above say cannot happen within a level; it keeps "the copy is `s_tmW` x
   `s_tmH`" a fact this function holds rather than one it argues.
   Only while the Vulkan lane is armed (`s_mirrorWant`): nothing else reads
   it. 1 when the copy is this level's. */
static int ensure_tilemap(const unsigned short* tmap, int stride, int mrows, unsigned level)
{
    unsigned short* m;
    size_t n = (size_t)stride * (size_t)mrows, i;
    int junk = 0;
    if (!s_mirrorWant) return 1;
    if (s_tileMap && s_tmLevel == level && s_tmW == stride && s_tmH == mrows) return 1;
    m = (unsigned short*)malloc(n * sizeof *m);
    if (!m) {
        /* retried every frame, said once a level */
        static unsigned saidFor;
        if (saidFor != level + 1u) {
            saidFor = level + 1u;
            flog("terr: the tile map copy could not be allocated - no terrain drawn");
        }
        return 0;
    }
    memcpy(m, tmap, n * sizeof *m);
    for (i = 0; i < n; i++) if (m[i] >= s_atlasN) junk++;
    free(s_tileMap);
    s_tileMap = m; s_tmW = stride; s_tmH = mrows; s_tmJunk = junk;
    s_tmLevel = level;
    s_mapSerial++;
    {
        char b[160];
        _snprintf(b, sizeof b, "terr: tile map %dx%d copied for level %u (serial %u, %d cells past the atlas)",
                  stride, mrows, level, s_mapSerial, junk);
        flog(b);
    }
    return 1;
}

/* Every exit that draws nothing must hand the draw back: the skip byte is
   latched from the previous frame, so returning early with it set would leave
   the viewport flat key-colour until the 90-frame watchdog notices. */
static int terr_bail(void)
{
    /* A FRAME THAT GATHERS NOTHING HANDS NOTHING OVER. It is done here and not
       in `tagpu_terr_render`, which tagpu_native.c calls only when the gather
       returned cells -- otherwise every bail below would leave the PREVIOUS
       frame's hand-over standing, pointing at a tile atlas `ensure_atlas` may
       have freed on the way past. The frame stamp bounds it either way; this
       makes the flag tell the truth as well. */
    s_pubHave = 0; s_abFrame = 0;
    s_cols = s_rows = 0;
    tagpu_terrown_set_skip(0);
    return 0;
}

#define TA_MAINPP 0x00511DE8u   /* this file's own read (fenced: the tile set and map) */

int tagpu_terr_gather(const TAGPU_FXVIEW* v)
{
    const char* ta = *(const char* const*)TA_MAINPP;
    const unsigned short* tmap;
    int mapW16, mapH16, stride, mrows, areaC, areaR;
    int tx0, ty0, fx, fy, cols, rows, own, keysOn;
    int eyeX, eyeY, vpL, vpT, evw, evh;
    float iw, ih;

    if (s_armed != 1) return terr_bail();
    if (!ptr_ok(ta)) return terr_bail();
    /* THE ATLAS BOUND IS A DEVICE LIMIT, so it is asked of the device that will
       sample it. */
    if (s_maxTex <= 0 || s_maxTex != tagpu_vk_max_image_dim()) {
        /* `s_maxTex` also bounds the height grid and the neighbourhood atlas,
           so it is REFUSED RATHER THAN GUESSED while the lane is still coming
           up: 0 from
           `tagpu_vk_max_image_dim` means "no device yet", the gather hands the
           draw back for those few frames exactly as it does for any other
           missing input, and the atlas is built once the real limit is known. */
        int m = tagpu_vk_max_image_dim();
        if (m <= 0) return terr_bail();
        /* AND A CHANGED BOUND REBUILDS THE ATLAS. The accessor re-asks when
           the GPU picker re-picks a physical device, and the restore request
           built with the atlas -- the neighbourhood atlas sized against the
           old bound -- is rebuilt with it. */
        if (s_maxTex > 0 && m != s_maxTex) s_atlasBuilt = 0;
        /* THE LIMIT DECIDES THE ATLAS'S LAYOUT, not whether there is one:
           `ensure_atlas` takes as many columns and rows a page as it allows and
           as many pages as the map needs, and refuses only a limit under
           Vulkan's floor (tagpu_terr.h tagpu_terr_atlas_layout). */
        s_maxTex = m;
    }
    if (!ensure_atlas(ta, v->packet->level_gen)) return terr_bail();
    ensure_height(ta, v->frame_counter, v->packet->level_gen);
    restore_step(ta);

    /* THE GATHER IS UNCONDITIONAL: it is NOT gated on owning the engine's
       draw. There is nothing under us -- the engine's frame reaches no pixel
       of the screen, so an opaque terrain can hide nothing that was going to
       be shown; what it covers is the seam's clear colour.

       `own` IS THE ENGINE'S HALF: whether to tell `terrown` to stop the engine
       drawing its terrain. That is a lever about the reference frame and the
       CPU, not about what we draw. */
    own = !s_passive && !s_over && tagpu_terrown_installed();

    tmap = *(const unsigned short* const*)(ta + OFF_TILEMAP);
    mapW16 = *(const int*)(ta + OFF_MAPW16);
    mapH16 = *(const int*)(ta + OFF_MAPH16);
    if (!ptr_ok(tmap)) return terr_bail();
    if (mapW16 <= 0 || mapH16 <= 0 || mapW16 > 4096 || mapH16 > 4096) return terr_bail();
    stride = mapW16 / 2;                       /* TILE_MAP width in 32-px cells */
    mrows  = mapH16 / 2;
    if (stride <= 0 || mrows <= 0) return terr_bail();
    if (!ensure_tilemap(tmap, stride, mrows, v->packet->level_gen)) return terr_bail();
    /* THE MAP IS THE ENGINE'S AREA, not the tile map (tagpu_edge_area): a cell
       past it is past the map, mirrored or skipped like any other, and only
       the row stride stays the tile map's own. Read off the packet, the words
       the camera's range is computed from (tagpu_zoom.c `camera_range`), so the
       view centre and the fold stop at the same place. */
    areaC = tagpu_edge_area(v->packet->map_pxw, stride);
    areaR = tagpu_edge_area(v->packet->map_pxh, mrows);

    /* Run the engine's own algorithm over the ZOOM's viewport, not the
       engine's. Screen and world differ by a pure translation, so widening the
       rect is the same as moving the eye to its top-left corner and asking for
       more columns — the quads still land at unzoomed game coordinates, which is
       what the vertex shader's scale-about-the-centre expects. At zoom >= 1
       and an eye >= 0 these are the engine's own numbers; past the top or left
       edge the origin is a floor where the engine's is not (div32_floor). */
    vpL = v->evpL; vpT = v->evpT; evw = v->evw; evh = v->evh;
    eyeX = v->eyeX + (vpL - v->vpL);
    eyeY = v->eyeY + (vpT - v->vpT);
    tx0 = div32_floor(eyeX); fx = eyeX - tx0 * 32;    /* fx, fy in [0, 31] */
    ty0 = div32_floor(eyeY); fy = eyeY - ty0 * 32;
    cols = ceil32(evw + fx);
    rows = ceil32(evh + fy);
    /* the native pass's rect is at most TAGPU_GATHER_SPAN_MAX (the gather span's cap), so a grid
       past TAGPU_TERR_MAX_SIDE is a rect nothing should have asked for, and the Vulkan lane would
       refuse it. The engine's terrain is no fallback there: Vulkan never presents the engine's
       frame, so a refused grid is a frame with no terrain (terrain-depth.md §7.1). */
    if (cols <= 0 || rows <= 0 || cols > TAGPU_TERR_MAX_SIDE || rows > TAGPU_TERR_MAX_SIDE)
        return terr_bail();
    s_rectTx0 = tx0; s_rectTy0 = ty0; s_rectCols = cols; s_rectRows = rows; s_rectValid = 1;

    iw = 1.0f / (float)s_atlasW;
    ih = 1.0f / (float)s_atlasPageH;          /* a page's: the shader's UVs are within a layer */
    /* what the vertex shader rebuilds the quads from: the screen point grid
       cell (0,0) starts at, and the atlas texel size. `vpL - fx` is the same
       integer `vpL + c * 32 - fx` was built on, so the positions are the same
       floats. The map cell is s_rectTx0/s_rectTy0, set just above. */
    s_origX = (float)(vpL - fx); s_origY = (float)(vpT - fy);
    s_iw = iw; s_ih = ih;
    s_mapCellsW = areaC; s_mapCellsH = areaR;
    /* THE KEYS ARE THIS MAP'S OR NOT USED: built over a map of these very
       dimensions, which the drop on a new tile set keeps true, and checked
       here because the vertex stage indexes them on the tile map's grid */
    keysOn = s_cellKey && s_nbFrames && s_keyW == stride && s_keyH == mrows;
    s_nbKeysOn = keysOn;
    /* THE GRID IS THE WHOLE RECT, every cell an instance: the vertex stage
       derives each cell's tile, its mirror and its key (see the VS above), and
       draws nothing for a cell past the area while the mirror is off or for a
       tile past the atlas. */
    s_cols = cols; s_rows = rows;
    s_mirror = v->mirror ? 1 : 0;

    /* this frame has a grid -- `cols * rows > 0`, past the bail above -- so
       the engine's terrain pass may be skipped. A frame that publishes does
       not always draw: the Vulkan lane's prepare can still return without
       drawing after the hand-over, while a resize of a shared image waits
       for a retire to clear (shared_resize, one at a time) or when a staging
       upload cannot begin or copy -- a level's first frames can skip the
       terrain draw that way until the retire clears, and the next frame that
       prepares draws it. Handing the pass back here clears `filled`, so the
       composite stops inverting on the SAME frame the grid is published
       for. */
    tagpu_terrown_set_skip(own);
    tagpu_terrown_beat(v->frame_counter);

    {
        static unsigned last = 0;
        if (v->frame_counter - last >= 60) {
            char b[280];
            last = v->frame_counter;
            _snprintf(b, sizeof b,
                "terr: grid=%dx%d tile0=(%d,%d) frac=(%d,%d) map=%dx%d area=%dx%d cells=%d"
                " zoomvp=%dx%d mirror=%d junk=%d atlas=%dx%d/%d%s%s",
                cols, rows, tx0, ty0, fx, fy, stride, mrows, areaC, areaR, cols * rows, evw, evh,
                s_mirror, s_tileMap ? s_tmJunk : 0, s_atlasW, s_atlasH, s_setCount,
                s_over ? " (over: engine still drawing)"
                       : (s_passive ? " (passive: engine still drawing)" : ""),
                tagpu_terrown_installed() ? ""
                    : " (terrown off: the engine keeps its terrain, and the"
                      " reference frame with it)");
            /* `_snprintf` DOES NOT TERMINATE WHAT IT TRUNCATES on this CRT: a
               line past 240 bytes reaches the log with a garbled tail and no
               NUL behind it. Every other `_snprintf` in this file that can fill its
               buffer pairs it with this line. */
            b[sizeof b - 1] = 0;
            flog(b);
        }
    }
    if (s_log) {
        static unsigned lastl = 0;
        if (v->frame_counter - lastl >= 120) {
            char b[200];
            int lx = tx0 < 0 ? 0 : (tx0 >= stride ? stride - 1 : tx0);
            int ly = ty0 < 0 ? 0 : (ty0 >= mrows ? mrows - 1 : ty0);
            lastl = v->frame_counter;
            _snprintf(b, sizeof b,
                "terr: cell(0,0) idx=%u at=(%d,%d) world=(%d,%d) vp=(%d,%d %dx%d) key=%d",
                (unsigned)tmap[(size_t)ly * stride + lx],
                v->vpL - fx, v->vpT - fy, tx0 * 32, ty0 * 32,
                v->vpL, v->vpT, v->vw, v->vh, s_key);
            flog(b);
        }
    }
    return cols * rows;
}

/* THIS FRAME'S HAND-OVER, filled and flagged. Everything the consumer draws
   the terrain from is named here and nowhere else, and `s_pubHave` is set on
   the last line so a half-filled struct is never visible as a ready one. */
static void terr_publish(const TAGPU_FXVIEW* v, int restored, const TAGPU_LIGHT* L)
{
    int keysOk;
    /* NOTHING IS PUBLISHED ON A SHIPPED FRAME. `s_mirrorWant` is the latch the
       arm beat sets when the Vulkan lane is up (see there); while it is 0 the
       lane is not armed, nothing will ever call the hand-over, and the memset
       and the forty stores below are pure cost on the path every player runs.
       `s_pubHave` is cleared with it so no earlier frame's hand-over can be
       taken later. */
    if (!s_mirrorWant) { s_pubHave = 0; s_abFrame = 0; return; }
    memset(&s_pub, 0, sizeof s_pub);
    /* THE KEYS GO OUT ONLY ON THE TILE MAP'S GRID: the vertex stage fetches a
       cell's key at the texel it fetches the cell's tile from, so a keys
       buffer of any other size would be read past its image */
    keysOk = s_nbKeysOn && s_tileMap && s_keyW == s_tmW && s_keyH == s_tmH;
    s_pub.cols = s_cols; s_pub.rows = s_rows;
    s_pub.tile0X = s_rectTx0; s_pub.tile0Y = s_rectTy0;
    s_pub.areaW = s_mapCellsW; s_pub.areaH = s_mapCellsH;
    s_pub.mirror = s_mirror;
    s_pub.atlasN = s_atlasN;
    s_pub.tileMap = s_tileMap; s_pub.mapW = s_tmW; s_pub.mapH = s_tmH;
    s_pub.mapSerial = s_mapSerial;
    if (keysOk) {
        s_pub.keys = (const unsigned*)s_cellKey;       /* every key is >= 0 */
        s_pub.keySerial = s_keySerial;
    }
    s_pub.gw = (float)v->gw; s_pub.gh = (float)v->gh;
    s_pub.zoom = v->zoom > 0.0f ? v->zoom : 1.0f;
    s_pub.zoomCx = v->zoomCx; s_pub.zoomCy = v->zoomCy;
    s_pub.depthScale = v->depthScale > 1.0f ? v->depthScale : 512.0f;
    s_pub.enc = TERR_ENC;
    s_pub.origX = s_origX; s_pub.origY = s_origY;
    s_pub.texelW = s_iw; s_pub.texelH = s_ih;
    s_pub.restored = restored;
    s_pub.nbOn = keysOk;
    s_pub.lambert = tagpu_classicpp_lit() ? 1 : 0;
    s_pub.fog = v->fogMode & 1;
    /* THE CAST-SHADOW BLOCK: 0. The map is drawn by tagpu_vk_shadow.c into an
       image of its own, and that pass has no producer. The other shadow fields
       are published as zero: this function opens with
       `memset(&s_pub, 0, sizeof s_pub)` and NOTHING in this file writes
       `shadowMat`, `shadowSun`, `shScale`, `penumbra` or `shade` at all, which
       a grep checks. Reviving cast shadows means writing a producer; see
       `tagpu_vk_shadow.h` on TAGPU_SHADOWHAND. */
    s_pub.shadowOn = 0;
    s_pub.hDimW = (float)s_hW; s_pub.hDimH = (float)s_hH;
    s_pub.sea = (float)v->packet->sea_level;
    s_pub.sun[0] = L->sun[0]; s_pub.sun[1] = L->sun[1]; s_pub.sun[2] = L->sun[2];
    s_pub.amb = L->amb;
    s_pub.norm = 1.0f / L->level;
    s_pub.mapPxW = (float)(s_mapCellsW * 32); s_pub.mapPxH = (float)(s_mapCellsH * 32);
    s_pub.atlasW = s_atlasW; s_pub.atlasH = s_atlasH; s_pub.atlasPageH = s_atlasPageH;
    s_pub.atlasSerial = s_atlasSerial;
    /* THE BAND ASKED FOR, cut here because this is still inside the pass the
       fence covers and on a frame the gather laid this atlas out for (see
       `ensure_atlas`); the consumer copies it out later in this iteration.
       An ask for another serial is an earlier atlas's, and is not served.
       AN ASK IS SERVED ONCE: the consumer asks again on every frame it reaches
       its fill, so one that stops reaching it -- a refused pass, a lane down,
       an early return -- stops the cutting too, and the engine's tile set is
       read only on frames whose band someone takes. */
    if (s_wantRow >= 0 && s_wantSerial == s_atlasSerial) {
        const int n = terr_band(s_wantRow, TAGPU_TERR_BAND_ROWS);
        if (n > 0) {
            s_pub.band = s_band;
            s_pub.bandRow = s_wantRow; s_pub.bandRows = n;
        }
    }
    s_wantRow = -1;
    s_pub.samples = s_samples; s_pub.sampleCells = s_sampleCells;
    /* THE REQUEST, AND NOTHING ELSE: the restored atlas is never read back.
       The serial goes out even with no list, because a DROP is news: it is how
       a consumer learns the atlas it was painting is not this map's. */
    if (s_rvkWant) {
        s_pub.restoreFrames  = s_rFrames;
        s_pub.restoreN       = s_rFrames ? s_rFrameN : 0;
        s_pub.restoreSerial  = s_rSerial;
        /* the neighbourhoods only with the keys that name their cells */
        if (keysOk) {
            s_pub.nbFrames = s_nbFrames; s_pub.nbOrder = s_nbOrder;
            s_pub.nbN = s_nbN; s_pub.nbCols = s_nbCols;
            s_pub.nbW = s_nbW; s_pub.nbH = s_nbH;
            s_pub.nbTexelW = 1.0f / (float)s_nbW; s_pub.nbTexelH = 1.0f / (float)s_nbH;
        }
    }
    /* the height mirror only while it matches the dimensions the shader is
       being told about -- build_height keeps those two in step (see there) */
    if (s_hW > 0 && s_hH > 0) {
        s_pub.height = s_hMirror;
        s_pub.hW = s_hW; s_pub.hH = s_hH;
        s_pub.heightSerial = s_hMirrorSerial;
    }
    /* THE ENGINE'S TABLE, unscaled: the world composite applies the Gamma
       factor once, to the finished image (tagpu_pal.h) */
    s_pub.pal = tagpu_pal_engine(); s_pub.palSerial = tagpu_pal_engine_serial();
    s_pub.vpL = v->vpL; s_pub.vpT = v->vpT; s_pub.vw = v->vw; s_pub.vh = v->vh;
    /* WHETHER THE CLIP IS ACTUALLY ON, not whether a rect exists -- the feature
       pass's reasoning (tagpu_feat.c), and terrain covers the whole viewport,
       so an unclipped Vulkan draw would paint the entire margin the zoom's
       widened gather reaches past it. */
    s_pub.scissorOn = tagpu_native_scissor_on();
    s_pub.ss = v->ss;
    /* THE A/B FLAG LIVES EXACTLY ONE FRAME. The Vulkan lane takes the hand-over
       later in this same render-thread iteration, so a flag that was not taken
       was not taken because the lane is down -- and a claim left standing would
       ride with a later frame's hand-over and capture the wrong frame. */
    s_pub.ab = s_abFrame; s_abFrame = 0;
    /* THE STAMP IS WHAT MAKES THE POINTERS ABOVE SAFE (tagpu_terr.h). Every one
       of them aliases a buffer this file owns and rebuilds, so the hand-over is
       good for this frame and no other -- and `tagpu_terr_handover` is where
       that is enforced, because the flag alone cannot be: a frame whose gather
       bailed never reaches this function to clear it. */
    s_pub.frame = v->frame_counter;
    s_pubHave = s_cols > 0 && s_rows > 0 && s_tileMap;
}

/* The height grid for another reader on this thread (tagpu_terr.h). */
int tagpu_terr_heights(unsigned level, const unsigned char** grid, int* w, int* h, unsigned* serial)
{
    if (!s_hMirror || s_hW <= 0 || s_hH <= 0 || s_hLevel != level) return 0;
    *grid = s_hMirror; *w = s_hW; *h = s_hH; *serial = s_hMirrorSerial;
    return 1;
}

/* Hand it over, ONCE (tagpu_terr.h). */
int tagpu_terr_handover(TAGPU_TERRHAND* out, unsigned now)
{
    if (!s_pubHave || !out) return 0;
    /* NOT THIS FRAME'S, SO NOT ALIVE. Dropping it here rather than trusting the
       flag is the point: `s_pub.band`, `s_pub.height`, `s_pub.tileMap` and
       `s_pub.keys` are buffers this file frees or replaces on a map change, and the flag survives any frame the gather bailed on. The
       stale hand-over is also CLEARED, so the next frame starts honest. */
    if (s_pub.frame != now) { s_pubHave = 0; s_abFrame = 0; return 0; }
    *out = s_pub;
    s_pubHave = 0; s_abFrame = 0;
    return 1;
}

void tagpu_terr_render(const TAGPU_FXVIEW* v)
{
    /* THIS PASS DOES NOT DRAW; IT GATHERS AND HANDS OVER. The grid, the
       numbers and the texels below are the gather's; tagpu_vk_terr.c draws them.
       The scaffold (tagpu_scaffold.c) has the same shape. */
    int restored;
    /* A FRAME WITH NOTHING TO DRAW HANDS NOTHING OVER. Leaving the previous
       frame's hand-over standing would have the Vulkan lane draw last frame's
       terrain over this frame's -- and on the frame a level is torn down, over
       nothing at all. The gather's grid is the whole refusal. */
    if (s_cols <= 0 || s_rows <= 0) { s_pubHave = 0; s_abFrame = 0; return; }

    /* THE FIELD, NOT A STATE MACHINE'S WORD FOR IT. This says exactly "a
       restore request STANDS for this atlas" -- no more, and in particular not
       "the atlas is restored", which is the consumer's fact and is the
       consumer's to keep.
       WHAT THE SHADER IS TOLD IS NOT THIS. `tagpu_vk_terr.c` ANDs this with its
       own `s_rgbAtlas.view && .have` before writing `uRestored`, so a request
       this lane cannot or has not yet serviced draws indexed rather than
       drawing nothing. */
    restored = (s_rFrames && tagpu_classicpp_assets()) ? 1 : 0;
    {
        const TAGPU_LIGHT* L = tagpu_classicpp_light();
        /* Read once so the two arms cannot disagree about which frame is the
           capture frame. */
        int taking = s_ab && !s_abDone;
        /* NO `ss` BOUND ON THIS A/B: the Vulkan lane captures its gw*ss by
           gh*ss world target, so this pass is measurable at every `ss`,
           including the shipped ss=2. The refusal is in the lane that can see
           the target: if there is none that frame, tagpu_vk.c says so by name
           and captures nothing (tagpu_vk_world.h). */
        if (taking) {
            /* THE A/B CLAIM: the lever claims the VULKAN capture.
               `tagpu_vk_ab_arm` unlinks the target `_vk.ppm` at the instant the
               claim latches, which is what makes the file on the disk this
               arming's rather than an earlier run's. Diff it against a capture
               taken from another BUILD. */
            s_abDone = 1;
            s_abFrame = tagpu_vk_ab_arm("terr");
        }

        /* PUBLISHED AFTER THE GATHER: these are the grid, the numbers and
           the texels this frame built, and the Vulkan lane is about to draw the
           same ones. */
        terr_publish(v, restored, L);
    }
}
