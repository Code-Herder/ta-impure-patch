/* tagpu_posedraw.c — the posed program.

   The pass that draws from tagpu_posebake.c's bake. See tagpu_posedraw.h for the
   contract and research/notes/gpu-posing.md §4 for the design; what follows is
   what the code does rather than why the design is what it is.

   TWO INSTANCES: compiled for the game's world and, under TAGPU_SCENE_WIKI, for
   the wiki's stage, each with its own statics; tagpu_scene.h names where the
   wiki's draws its hand-over from and what it may call.

   THE VERTEX SHADER IS TRANSCRIBED FROM THE ENGINE'S RASTER, expression by
   expression:

     piece transform   the pose matrix, rest -> model space, body turn folded in
     projection        sx = ax + x,  sy = ay + (-z - y/2)
     depth key         encBase + clamp((2y - z)/256, +-1.8)
     world             wx0 + sx-part, wz0 + sy-part   (what the fog samples)
     height            y                              (what the waterline clips)
     shade             a structure's vertex normal (the mean of its faces',
                       tagpu_posebake.c `piece_vnormals`) through the piece's
                       rotation, dotted with the engine's light and truncated
                       onto the 32-row SHD ramp -- 0x45A2B6..0x45A2EC, row 0
                       taken as 5 (THE SHADE, below). A vertex
                       stage output, interpolated across the face as the
                       engine's scanline does

   THREE RANGES IN THE BAKE, TWO OF THEM THIS PROGRAM'S, VS's `range`. The bake
   lays the body, the slant and the wire down in one buffer, so a range is a
   different `first`/`count` on the same bind; what differs in the shader is
   small and explicit:

     BODY   (0)  the projection above, the depth key, the shade.
     SLANT  (1)  0x45A610's projection `(x + y/4, -z - y/4)` off the posed
                 vertex SNAPPED to whole units, the neutral SHD row, and its
                 own per-piece rule — `(P_FLAGS & 3) == 3`, visible AND
                 `cached` — which the body's all-zero matrix cannot express
                 because such a piece still draws in the body range.

   The WIRE range is the bake's vertex pairs, one per edge, and VS does not
   draw it: `WVS` below draws it, one instance an edge, posing both ends as VS
   poses a vertex and placing them on the line grid by tagpu_line.h's rule, as
   bands in the nanoframe's animated blue.

   THE SNAP ROUNDS ONTO THE 16.16 GRID FIRST, and that is the whole reason the
   slant can be ported at all. `xi = v[0] >> 16` is an arithmetic FLOOR of the
   value the engine holds in 16.16; our float compose lands 1-2 LSB away from
   that value (gpu-posing.md §5), and a floor turns 2 LSB into a WHOLE screen
   unit — a shadow edge a pixel out — whenever a coordinate sits within
   2/65536 of an integer. Rounding to the grid before flooring puts us on the
   engine's own representation: it is EXACT against `recon_prim`, which rounds
   with the same `floor(x*65536 + 0.5)`, so Gate B isolates the port with
   nothing of §5's residual in it, and against the engine itself it leaves only
   the reconstruction's residual rather than multiplying it by 65536. The body
   and the wire do not NEED it the way the slant does: their projection is
   affine and continuous in the value, so the same 2 LSB moves a vertex 3e-5
   px. They take it anyway, because it is the vertex's representation -- VS
   rounds before any range reads the vertex, and WVS rounds the wire's ends the
   same way.

   16.16 is exactly representable in float32 while |model unit| < 128 (128 x
   65536 = 2^23, where the float32 spacing is still 0.5 and `+ 0.5` is exact);
   the largest stock model is an order of magnitude inside that.

   THE ONE KNOWN INEXACTNESS is not here but in the bake: the engine takes a
   structure's vertex normals from its posed vertices, rounded into 16.16 at
   every axis and every level of the tree, and the bake takes them from the
   rest vertices (tagpu_posebake.c `piece_vnormals`). A product `5 * N.L`
   within rounding of an integer can land a whole SHD row off. Gate B is told to
   look for exactly that — a whole face one row off, rather than an edge flip.

   THE POSE LIVES IN ONE STORAGE BUFFER PER FRAME, which is what takes the
   piece cap out of the design (gpu-posing.md decision 7). Every posed unit's
   rows are packed back to back, then every unit's `shaded` words, then every
   unit's visibility words (tagpu_posebake.h has the layout), and a unit reaches
   its own slice through three base indices in its `Unit` block. A unit
   therefore costs what its model has -- 2 016 bytes for stock's worst, 36
   pieces -- and the model ceiling, TAGPU_PBMAXPIECE (256), is a bound on one
   unit rather than a size every unit pays. The pass arms only on a device
   that can hold one unit at that ceiling (`tagpu_posedraw_ready`); the
   consumer checks each frame's packed size against the device's own limit.
   When the pass refuses to arm it says so, in its own `posedraw:` line.

   THE EFFECTS MODELS ARE `FXVS`, the second vertex stage: no attributes and
   no pose, a run of the engine's own rasterisers per six vertices, read out
   of the same storage buffer after the pose words (tagpu_posedraw.h
   TAGPU_PDFX, tagpu_fxmodel.h for why they are runs).

   A HIDDEN PIECE ARRIVES AS AN ALL-ZERO MATRIX and collapses its triangles onto
   the model origin; a face the material stream has nothing for carries the skip
   flag and is pushed outside the clip volume. Neither changes the vertex count,
   which is what lets the two buffers be rebuilt independently.

   RENDER THREAD ONLY. */

#include "tagpu_scene.h"            /* first: the wiki instance's names and sizes */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "tagpu_model3do.h"
#include "tagpu_posebake.h"
#include "tagpu_posedraw.h"
#include "tagpu_fxmodel.h"    /* TAGPU_FXM_RUN_MAX, the runs' budget */
#include "tagpu_native.h"
#include "tagpu_log.h"
#include "tagpu_packet.h"     /* the record count TAGPU_PD_MAXHAND must cover,
                                 and tagpu_grow_stress */
#include "tagpu_render3do.h"
#include "tagpu_gaf.h"        /* TAGPU_GAFVIEW */
#include "tagpu_classicpp.h"
#include "tagpu_vk.h"      /* tagpu_vk_armed(): whether to publish at all */
#include "tagpu_pal.h"
#include "tagpu_glsl.h"     /* TAGPU_GLSL_BAND_FN, for WVS */
#include "tagpu_line.h"     /* TAGPU_LINE_MAXC, for WVS */
#include "tagpu_posebake.h"

#define STR2(x) #x
#define STR(x)  STR2(x)

/* per piece: 3 rows, then two packed floats -- `shaded` for the body's SHD
   row and a visibility WORD (0 / 1 / 3) the slant and the wire read. Two
   arrays rather than bits of one float because a packed pair costs every
   reader of it a decode; the second is a word rather than two more arrays
   because its two values nest -- a slant caster is always visible. The
   numbers are tagpu_posebake.h's, shared with the Vulkan pass that fills the
   buffer, so the two cannot describe it differently. */
#define PD_FLAGV   TAGPU_PD_FLAGV
#define PD_UNITMAX TAGPU_PD_UNITMAX

/* The range's two values (BODY 0, SLANT 1) have no macro: VS derives it from
   the draw kind and the unit's `uSlant`, and is the only place it is read. */

static void plog(const char* s)
{
    tagpu_log(s);
}

/* ---- readiness ----------------------------------------------------------
   This pass is THE unit renderer and there is no lever: the one question is
   whether it can run at all, which `tagpu_posedraw_ready()` answers, and
   re-asks when the device changes.

   `s_state` is the render thread's alone. */
static int    s_state;          /* 0 untried, 1 ready, 2 refused, 3 building */


/* ---- THE VULKAN LANE'S HAND-OVER -----------------------------------------
   The contract is tagpu_posedraw.h's; this is the state behind it.

   NOTHING IS PUBLISHED ON A SHIPPED FRAME. `s_mirrorWant` is the latch the
   frame beat sets when the Vulkan lane is armed, and it is also what makes
   tagpu_posebake.c keep the two streams at all. While it is 0 the arenas are
   never allocated, no record is written, and the cost on the path every player
   runs is the one branch at the top of `pd_record`. */
static int          s_mirrorWant;
static unsigned     s_frame;
static TAGPU_PDHAND s_pub;
static int          s_pubHave;

/* WINDOWS, because `_begin`/`_end` is not once a frame. The build ghost draws
   through the very same entry points (tagpu_posedraw.h's `ghost` field says
   why) and opens a pair of its own after the units'.

   EVERY WINDOW RECORDS. What is first-window about a frame is two separate
   things: the first window PUBLISHES THE VIEW (one publication a frame is
   right), and the A/B's capture is bracketed around a NON-GHOST window -- not
   around "the first", because with no posed unit on screen the ghost's window
   IS the first. */
static int          s_win;          /* windows opened this frame              */
static int          s_recording;    /* inside a recording window              */
static int          s_abTaking;     /* THIS window opened the capture         */
static int          s_saidFrame;
static int          s_abClaim;      /* it reached the disk; frame-scoped      */
static int          s_other;        /* draws the hand-over carries no copy of */
static int          s_otherLast;    /* the last frame's whole `s_other`       */

static TAGPU_PDUREC* s_rec;       static unsigned s_recCap, s_nrec;
/* the effects models' runs, 8 floats each, every fx record's back to back */
static float*        s_runArena;  static unsigned s_runCap, s_nrunF;
/* effects models this window could not carry (tagpu_posedraw_fx), for the
   heartbeat; every one of them blanks its frame's effects */
static unsigned      s_fxDropped;
static float*        s_rowArena;  static unsigned s_rowCap, s_nrow;
static float*        s_flagArena; static unsigned s_flagCap, s_nflag;
static float*        s_visArena;  static unsigned s_visCap;
static int           s_saidCap, s_saidRoom, s_saidFxDrop;
static int           s_polled;      /* the 30-frame lever beat has run once   */

/* the cast-shadow depth record. `s_depthOn` has no writer but the frame
   reset -- `pd_record` says what that leaves */
static int          s_depthOn, s_ncast;
static float        s_depthMat[16];

/* THE NANOFRAME PAIR IS STICKY: `pd_record` takes uNanoT and uNanoC only
   from a unit with `nanoOn`, so a unit without one carries whatever the last
   one that had it left here. Reset with the frame, so the first unit of a
   frame has zero behind it. */
static float        s_lastNanoT, s_lastNanoC[3];

/* the A/B lever, the same shape as every other ported pass's */
#define PD_ABFILE "tagpu_posedraw.ab"
static int          s_ab, s_abDone;

/* Grow one of the three arenas. A failure is not an error: the frame simply
   hands nothing over and the Vulkan pass draws nothing, which is a pass that
   stood down rather than one that drew a different picture. */
static int arena_room(void** p, unsigned* cap, unsigned need, size_t elem)
{
    void* q;
    unsigned want;
    if (need <= *cap) return 1;
    want = *cap ? *cap * 2 : 1024;
    while (want < need) want *= 2;
    /* the lever: grow to the exact size, so nearly every append moves the
       arena -- which the records survive because they hold offsets */
    if (tagpu_grow_stress()) want = need;
    q = realloc(*p, (size_t)want * elem);
    if (!q) {
        if (!s_saidRoom) {
            s_saidRoom = 1;
            plog("posedraw: the Vulkan hand-over's arena would not grow - nothing "
                 "is handed over while that is true");
        }
        return 0;
    }
    *p = q; *cap = want;
    return 1;
}

/* NOT GATED ON THE ARM STATE: `tagpu_posedraw_ready` first arms the pass later
   in the same frame than the packet is checked, so a gate here would let the
   arming frame -- the one most likely to be truncated, at load -- through.
   The count is reset by `tagpu_posedraw_frame` and read only by this frame's
   publish. */
void tagpu_posedraw_uncarried(void) { s_other++; }

int tagpu_posedraw_other_forecast(void) { return s_other + s_otherLast; }

/* NO CAST SHADOWS: nothing in this file writes `shadowMat`, `shadowSun`,
   `shScale`, `penumbra` or `shade`, so the hand-over's whole cast-shadow
   block is zero and this is the `shadowOn` it publishes. Reviving cast
   shadows means writing a producer; see `tagpu_vk_shadow.h` on
   TAGPU_SHADOWHAND. */
int tagpu_posedraw_shadow_on(void) { return 0; }


/* THE MIRRORS THROUGH THE HAND-OVER'S OWN READERS: `tagpu_posedraw_atlas_hand`
   is what the hand-over fills its atlas and palette with, and `shadeK` is
   `pd_view_publish`'s read. Both reads are pure. */
void tagpu_posedraw_mirrors(const unsigned char** atlas, int* atlasDim,
                            const unsigned char** pal, const float** shadeK)
{
    TAGPU_PDHAND m;
    tagpu_posedraw_atlas_hand(&m);
    *atlas = m.atlas; *atlasDim = m.atlasDim; *pal = m.pal;
    *shadeK = tagpu_r3d_shade_k();
}

/* TAGPU_PD_MAXHAND is every record the producer can make (tagpu_posedraw.h),
   so a frame is never refused for its count while the packet's tables are the
   size they are -- and the tables cover the design point. */
typedef char pd_maxhand_covers[(TAGPU_PD_MAXHAND >= (int)(TAGPU_PK_MAX_UNITS +
    TAGPU_PK_MAX_WRECKS + 1u + TAGPU_PK_MAX_BUILDS + TAGPU_PK_MAX_FXMODEL)) ? 1 : -1];
typedef char pd_maxfx_covers[(TAGPU_PD_MAXFX >= (int)TAGPU_PK_MAX_FXMODEL) ? 1 : -1];
typedef char pd_units_design[(TAGPU_PK_MAX_UNITS >= TAGPU_PK_DESIGN_SLOTS) ? 1 : -1];

/* ---- the shader ---------------------------------------------------------
   NEITHER OF THE TWO BELOW HAS A C REFERENCE, and neither is dead code.
   They are a BUILD INPUT: `tools/spirv-gen.py` reads them out of the
   PREPROCESSED translation unit under the manifest names tagpu_posedraw::VS
   and tagpu_posedraw::DFS, and generates the SPIR-V the two posed pipelines
   are built from -- `pose_unit` pairs this vertex stage with
   tagpu_native::FS, `pose_depth` with the DFS below (spirv-gen.py's manifest).
   `FXVS` further down is the third, `pose_fx`, with tagpu_native::FS again,
   and `WVS` the fourth, `pose_wire`, with it once more.
   Deleting either fails the build, and editing one edits the units the player
   sees. `tools/spirv-check.sh` re-extracts them through the preprocessor on
   every link and compares the hashes.
   The pragma below is paired and its `pop` is PROVED with a planted probe
   rather than read: a `pop` at column 0 inside a comment is text, not a
   directive. */
/* THE VERTEX STAGES' UNIFORMS, the same three declarations in VS, FXVS and
   WVS because tagpu_vk_unit.c fills one layout for all three. The default
   block is what every unit of a frame shares for one draw kind, written once
   a frame; `Unit` is the unit's own, written once a unit (tagpu_glsl.h).
   uShadowMat is read on the uDepthPass branch alone. */
#define PD_VS_UNIFORMS \
    "uniform vec2 uGame;\n" \
    "uniform float uZoom;\n" \
    "uniform vec2 uZoomC;\n" \
    "uniform float uDepthScale;\n" \
    "uniform float uShNeutral;\n"           /* the neutral shade row          */ \
    "uniform int uDepthPass;\n" \
    "uniform int uPass;\n"                  /* TAGPU_GLSL_PASS_*              */ \
    "uniform float uLineS;\n"               /* WVS: zoom * ss, one float      */ \
    "uniform float uLineSs;\n"              /* WVS: the line grid's ss        */ \
    "uniform mat4 uShadowMat;\n" \
    TAGPU_GLSL_UNIT_BLOCK

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-variable"
static const char* VS =
    "#version 330 core\n"
    /* the hole's set and clear draws, and the hard shadow's mark and draw,
       are two pipelines each that must cover the same samples */
    "invariant gl_Position;\n"
    "layout(location=0) in vec3 aPos;\n"     /* rest position, model units    */
    "layout(location=1) in vec3 aNrm;\n"     /* rest normal of the VERTEX     */
    "layout(location=2) in float aPiece;\n"
    "layout(location=3) in float aGF;\n"     /* TAGPU_PBF_SHADED              */
    /* a quad's four corner normals, twelve SNORM16 in the face's index order
       (tagpu_posebake.h): c0 = A.xyz, c1 = (A.w, B.xy), c2 = (B.zw, C.x),
       c3 = C.yzw */
    "layout(location=10) in vec4 aCA;\n"
    "layout(location=11) in vec4 aCB;\n"
    "layout(location=12) in vec4 aCC;\n"
    "layout(location=4) in vec2 aUV;\n"
    "layout(location=5) in vec2 aFC;\n"      /* flat idx/255, tex ck/255      */
    "layout(location=6) in float aSkip;\n"
    /* a textured quad's per-pixel mapping (tagpu_posebake.c `quad_frame`):
       this corner's point in the quad's frame, the fourth corner in it, and
       the frame's atlas rect -- x < 0 where the face keeps aUV */
    "layout(location=7) in vec2 aQH;\n"
    "layout(location=8) in vec2 aQAB;\n"
    "layout(location=9) in vec4 aQR;\n"
    /* The frame's poses, packed (tagpu_posebake.h). This unit's slice: 3 rows
       of a 4x3 per piece from uRowBase, and two per-piece words packed 4 to a
       vec4 from uFlagBase and uVisBase --
         flag 1.0 = the piece is shaded (emit_geom_at's `pieceShaded`);
         vis  0 = not drawn, 1 = drawn, 3 = drawn AND the hard shadow casts
              from it (`P_FLAGS` bit 0, and bit 1 as well).
       readonly: a vertex stage that wrote it would need a device feature no
       pass enables. */
    "layout(std430) readonly buffer Pose {\n"
    "  vec4 uPose[];\n"
    "};\n"
    PD_VS_UNIFORMS
    "out vec2 vUV; flat out vec2 vFC; out float vShade; flat out vec4 vShQ; out vec2 vWorld;\n"
    "out float vEnc; out float vVY; flat out vec3 vNrm; out vec3 vShW;\n"
    /* the line test's two inputs, which only WVS turns on (tagpu_native.c FS) */
    "flat out vec4 vLine; flat out int vLineOn;\n"
    "out vec2 vQH; flat out vec2 vQAB; flat out vec4 vQR;\n"
    /* SH_V is tagpu_native.c's: the way a normal faces the viewer, which only
       the Classic++ lighting term reads. SH_L is the ENGINE's light, the three
       floats at 0x5065F8 -- not normalised -- and the 5.0 the vertex loop scales
       the dot by is the float at 0x4FD4CC (0x45A2BD..0x45A2E1). */
    "const vec3 SH_V = vec3(0.0, 0.8944, -0.4472);\n"
    "const vec3 SH_L = vec3(-0.8, 1.0, 0.25);\n"
    "vec3 shRot(int pb, vec3 v){\n"
    "  return vec3(dot(uPose[pb].xyz, v), dot(uPose[pb+1].xyz, v), dot(uPose[pb+2].xyz, v));\n"
    "}\n"
    /* a row of 0 becomes 5: see THE SHADE below */
    "float shRow(vec3 n){\n"
    "  int r = int(dot(n, SH_L) * 5.0) & 31;\n"
    "  return float(r == 0 ? 5 : r) / 31.0;\n"
    "}\n"
    "void main(){\n"
    "  int pi = int(aPiece + 0.5);\n"
    /* EVERY INDEX INTO `uPose` IS CLAMPED TO THE BOUND RANGE, so no vertex can
       read past it whatever it is handed. That is the memory bound, not the
       correctness one: the consumer refuses a frame in which any unit's slice
       does not fit (tagpu_vk_unit.c), and the bake's piece index stays below
       the unit's pose count (`pb_walk` emits p < nparts, `unit_ok` requires
       npose >= nparts). On data that passes both, every clamp is a no-op. */
    "  int pl = uPose.length() - 1;\n"
    "  int pb = clamp(uRowBase + pi * 3, 0, pl - 2);\n"
    /* Two ways a vertex is not drawn, and both collapse the same way
       — every vertex of the primitive carries the same answer, so the whole
       primitive lands outside the same clip plane and nothing survives.

       aSkip: a face the engine's rasteriser paints nothing for. It is baked so
       that the geometry and the material buffers hold the same number of
       vertices (gpu-posing.md §4). Always 0 in the slant range, which flat
       fills every face it is given.

       vis >= 3, the HARD SHADOW's per-piece rule, both kinds: `(P_FLAGS & 3)
       == 3`, visible AND `cached`, which a COB's dont-cache clears (a wind
       generator's mast; every piece of an Escalation hovercraft on water,
       whose setSFXoccupy dont-caches them all to drop its shadow). The slant
       is 0x45A610's own filter; the silhouette 0x45A470 is cut from the
       composite, which the builder bakes from the cached pieces alone for a
       finished unit (0x459963: bit 1 equal to the mode, 1), and an
       unfinished one's from every visible piece (0x459971..0x459985), so a
       nanoframe's silhouette casts from every drawn piece (`casts`); the
       slant keeps its own filter whatever the unit. The dont-cache pieces are
       drawn live after the shadow is blitted (path A 0x4593D4..0x4593FF after
       0x459353, path B 0x45962F..0x459641 after 0x4595E9). It cannot ride the
       all-zero matrix the way body visibility does, because such a piece
       still draws in the BODY range and needs its matrix there. */
    "  vLine = vec4(0.0); vLineOn = 0;\n"
    "  vQH = aQH; vQAB = aQAB; vQR = aQR;\n"
    /* THE HARD SHADOW IS THE BODY'S DRAW WITH TWO THINGS MOVED, both the
       unit's own: its RANGE (1 = the structure's slant, whose projection and
       per-piece rule are 0x45A610's; every other shadow is the body's
       triangles again, blackened) and its SHIFT, 5 px right and onto the
       ground line -- the engine blits the shadow at `(sx + 0x85, groundY)`
       against the body's `sx + 0x80` (shadows-cloak.md 3), and uShOffY is
       `groundY - ay`, 0 for anything standing on the ground. THE SLANT'S HOLE
       (uPass HOLE) stands on the same line without the 5: the punch 0x4B9D70
       lays the composite onto the slant's own frame by the two hot spots less
       (5, 0) (0x4B9D7C..0x4B9DC4, called at 0x45A84E), and the slant frame is
       blitted at groundY. */
    "  bool hard = uPass == " TAGPU_GLSL_STR(TAGPU_GLSL_PASS_SHADOW) ";\n"
    "  int range = hard ? uSlant : 0;\n"
    "  vec2 shift = hard ? vec2(5.0, uShOffY)\n"
    "             : uPass == " TAGPU_GLSL_STR(TAGPU_GLSL_PASS_HOLE) " ? vec2(0.0, uShOffY) : vec2(0.0);\n"
    "  float pvis = uPose[clamp(uVisBase + (pi >> 2), 0, pl)][pi & 3];\n"
    "  float casts = range == 0 && uNanoOn != 0 ? 0.5 : 2.5;\n"
    "  if (aSkip > 0.5 || (hard && pvis < casts)) {\n"
    "    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);\n"
    "    vUV = vec2(0.0); vFC = vec2(0.0); vShade = 0.0; vShQ = vec4(0.0); vWorld = vec2(0.0);\n"
    "    vEnc = 0.0; vVY = 0.0; vNrm = vec3(0.0, 1.0, 0.0); vShW = vec3(0.0);\n"
    "    return;\n"
    "  }\n"
    "  vec4 rp = vec4(aPos, 1.0);\n"
    "  vec3 m = vec3(dot(uPose[pb], rp), dot(uPose[pb+1], rp), dot(uPose[pb+2], rp));\n"
    /* THE POSED VERTEX ONTO THE ENGINE'S OWN 16.16 GRID, before anything reads
       it. This is not an optimisation of the slant's snap: it is the vertex's
       REPRESENTATION. The engine holds every posed vertex as three 16.16
       integers, every CPU emitter reads them back as `v[i] / 65536.0f`, and
       `recon_prim` writes the reconstruction into the same form with the same
       `floor(x * 65536 + 0.5)`. A float compose that stops short of it sits up
       to half an LSB off a value that is exactly representable — see the file
       header for why the representation is exact here — so rounding is what
       makes the port reproduce the chain rather than approximate it. */
    "  m = floor(m * 65536.0 + 0.5) / 65536.0;\n"
    /* the engine's projection of a unit's body — and, for the slant range,
       0x45A610's instead */
    "  float px, py;\n"
    "  if (range == 1) {\n"
    /* emit_slant_at's snap: `xi = v[0] >> 16`, `nzi = (-v[2]) >> 16`,
       `q = (v[1] >> 16) >> 2` — every one an arithmetic FLOOR and never a
       truncation toward zero. `m` is already the 16.16 value, so `floor` of it
       is the shift. */
    "    float xi = floor(m.x);\n"
    "    float yi = floor(m.y);\n"
    "    float nzi = floor(-m.z);\n"
    "    float q = floor(yi / 4.0);\n"
    "    px = xi + q; py = nzi - q;\n"
    "  } else {\n"
    "    px = m.x; py = -m.z - m.y * 0.5;\n"
    "  }\n"
    "  vec2 p0 = uAnchor.xy + vec2(px, py);\n"
    /* uMdBias moves a CARGO unit against its parent inside their shared row
       (tagpu_native.c, the cargo loop) and is 0 for everything else. It is
       added BEFORE the clamp, so no bias can carry a vertex out of the row's
       +-1.8 band into a neighbour's. */
    "  float md = clamp((2.0 * m.y - m.z) / 256.0 + uMdBias, -1.8, 1.8);\n"
    "  float enc = uEnc + md;\n"
    /* THE SHADE, and it is the engine's only for a LIT unit (uLit: the
       structure bit and the Shading option, tagpu_native.c). The sprite builder
       sends a structure through 0x459C70 and everything else through the plain
       rasteriser (0x45873C, 0x45874A), so every other unit stays on the neutral
       row, whose multiplier is exactly 1.0.

       For a lit unit each vertex takes `ftol(dot(N, L) * 5.0) & 0x1F`: N the
       vertex's own normal (a mean of unit vectors, not renormalised, rotated
       by the piece), the truncation toward zero of GLSL's int() (the helper at
       0x4E43A0 sets the FPU to truncate), and the mask WRAPS a negative value
       onto the table's top rows, so a dot just under zero is a bright row
       and one between -0.2 and 0.2 is row 0. The wrap is the engine's own
       picture and is reproduced, not clamped, except for row 0 itself: the
       stock PALETTE.SHD maps every colour on it to black, so a face whose
       corners compute 0 draws solid black (a solar's opened wing). Row 0 is
       taken as row 5, which is TADR's fix for the same defect (ShadingFix.cpp,
       a hook on 0x45A2EC with ShadingZeroFallbackLevel at its default 5); every
       other row stays the engine's. A piece whose shade flag is clear (COB
       dont-shade) takes the engine's default row 15, and a piece the engine
       draws live (TAGPU_PD_SHADE_LIVE, _PAINT) the neutral row: it goes
       through the plain rasteriser, which writes a face's indices as they
       are.

       The engine's rasteriser carries those rows down a quad's two edge chains
       and across each row (0x4C8BB0), so a quad's shade is the BILINEAR blend of
       its four corners' rows, not a plane through three: with rows 0, 30, 0, 1
       (a solar's opened panel) a triangle split on the wrong diagonal is one
       whole triangle of rows 0, 0, 1. `vShQ` is the four corners' rows in the
       face's index order, and the fragment stage blends them over the quad's own
       frame (tagpu_native.c). `vShade` is this vertex's row, for the faces that
       have no frame. Both leave this stage as floats and the fragment stage
       floors the blend, which is what the span loop does with its 16.16
       intensity (0x4C81A4..0x4C81BD). The flip toward SH_V below is for the
       Classic++ lighting term alone: the engine does not flip. `un` is the
       VERTEX's smoothed normal, not its face's, and `vNrm` is flat: a lambert
       from it would light unit facets from the provoking vertex's mean. Nothing
       reads it while `uLambert` is published as 0. */
    "  float shade = uShNeutral / 31.0;\n"
    "  vShQ = vec4(shade);\n"
    "  vec3 un = vec3(0.0, 1.0, 0.0);\n"
    "  float pWord = uPose[clamp(uFlagBase + (pi >> 2), 0, pl)][pi & 3];\n"
    /* the word is TAGPU_PD_SHADE_*: 0 default row, 1 own rows, 2 live into
       the keyed scratch, 3 live onto the frame */
    "  bool pLive = pWord > 1.5;\n"
    "  bool pPaint = pWord > 2.5;\n"
    "  bool pShaded = pWord > 0.5 && !pLive;\n"
    "  bool pRaw = uLit < 0.5 || pLive;\n"
    "  if (aGF >= 0.5) {\n"
    "    vec3 n = shRot(pb, aNrm);\n"
    "    if (!pRaw) {\n"
    "      if (pShaded) {\n"
    "        shade = shRow(n);\n"
    "        vShQ = vec4(shRow(shRot(pb, aCA.xyz)), shRow(shRot(pb, vec3(aCA.w, aCB.xy))),\n"
    "                    shRow(shRot(pb, vec3(aCB.zw, aCC.x))), shRow(shRot(pb, aCC.yzw)));\n"
    "      } else {\n"
    "        shade = 15.0 / 31.0;\n"
    "        vShQ = vec4(shade);\n"
    "      }\n"
    "    }\n"
    "    if (pShaded) {\n"
    "      if (dot(n, SH_V) < 0.0) n = -n;\n"
    "      float nl = length(n);\n"
    "      if (nl > 1e-6) un = vec3(n.x / nl, n.y / nl, -n.z / nl);\n"
    "    }\n"
    "  }\n"
    "  vec2 p = (p0 + shift - uZoomC) * uZoom + uZoomC;\n"
    "  gl_Position = vec4(p.x/uGame.x*2.0-1.0, p.y/uGame.y*2.0-1.0,\n"
    "                     clamp(1.0 - enc/uDepthScale, 0.0, 1.0), 1.0);\n"
    /* a flat face's y says how its index reaches the frame, which the
       fragment stage tests against the key (tagpu_native.c FS): -1 into the
       composite through the shade table at its row, -2 into it as it is, -3
       onto the frame as it is, past every key */
    "  vUV = aUV; vFC = aFC;\n"
    "  if (aFC.y < 0.0 && pRaw) vFC.y = pPaint ? -3.0 : -2.0;\n"
    "  vShade = shade;\n"
    "  vWorld = uAnchor.zw + vec2(px, py);\n"
    /* THE HEIGHT IS THE ENGINE'S INTEGER ONE. The bake truncates each posed
       vertex's 16.16 y to whole units (`sar 0x10` at 0x4599CB / 0x4599ED)
       before it interpolates the depth plane, and its spans take the integer
       part of what they interpolate, so every per-pixel height test -- the
       build band's edges, the digger cut, the waterline cut and tint -- falls
       on floor(lerp(floor(y))). The vertex floors here and tagpu_native.c's FS
       floors the interpolated value. Only those tests read vVY: the shape,
       the depth order and the shading stay on the exact pose. */
    "  vEnc = enc; vVY = floor(m.y); vNrm = un;\n"
    /* the vertex's SHADOW-SPACE point, the expression tagpu_native.c's
       vertex stage writes to its own `vShW`, so a unit's fragments look their
       shadow up on their own caster */
    "  vShW = vec3(vWorld.x, uCast.y + uCast.z * m.y,\n"
    "              vWorld.y + (uCast.x + m.y) * 0.5);\n"
    /* the light matrix fills [-1, 1] in z and Vulkan clips to [0, w]: the
       remap keeps the matrix's own volume and stores (z/w + 1)/2, the value
       taShadowAt compares against (tagpu_vk_shadow.c item 2) */
    "  if (uDepthPass == 1) {\n"
    "    gl_Position = uShadowMat * vec4(vShW, 1.0);\n"
    "    gl_Position.z = (gl_Position.z + gl_Position.w) * 0.5;\n"
    "  }\n"
    "}\n";

/* THE EFFECTS MODELS' VERTEX STAGE. Six vertices a run, two triangles over
   [x0, x1) x [y, y + 1) in frame pixels -- the pixels the engine's span
   painted -- and the run's texel or palette index flat across it. It has to
   hand `tagpu_native::FS` everything `VS` hands it, so its uniforms and its
   outputs are VS's own, declared in the same order: the uniform block's
   offsets are one contract for both (tagpu_vk_unit.c `fill_blocks`), and
   tools/spirv-gen.py refuses a fragment stage whose two vertex stages lay
   its inputs out differently.

   WHAT EACH OUTPUT IS FOR AN EFFECT:
     vUV, vFC   the texel's centre in the unit atlas, or (-1, -1) and the
                palette index -- the fragment stage's flat path -- with y 0:
                the run is painted straight onto the frame, where no key
                makes a hole of it
     vShade     the NEUTRAL SHD row, whose multiplier is exactly 1.0: neither
                effects draw shades a face (0x46BAE0, 0x4211D0)
     vWorld     the effect's anchor, so the whole model reads the fog its
                record's sprites read
     vEnc       its key in the effects band, flat: the engine draws a model's
                faces in order with no depth, and the pipeline's LESS_OR_EQUAL
                lets a later run paint over an earlier one at the same key
     vVY        0, under uWaterT and uDigT of -1e9: no waterline, no clip
     vNrm, vShW the level normal and a point at the anchor: Classic++'s
                lambert of the level normal is the constant a unit's is, and
                no shadow is read (the record's uShadowOn is 0)
     vLineOn    0: no line test
     vQR        -1: a run's texel is vUV itself, not a quad mapped per pixel */
static const char* FXVS =
    "#version 330 core\n"
    "layout(std430) readonly buffer Pose {\n"
    "  vec4 uPose[];\n"
    "};\n"
    PD_VS_UNIFORMS
    "out vec2 vUV; flat out vec2 vFC; out float vShade; flat out vec4 vShQ; out vec2 vWorld;\n"
    "out float vEnc; out float vVY; flat out vec3 vNrm; out vec3 vShW;\n"
    "flat out vec4 vLine; flat out int vLineOn;\n"
    "out vec2 vQH; flat out vec2 vQAB; flat out vec4 vQR;\n"
    "void main(){\n"
    "  int r = gl_VertexID / 6, c = gl_VertexID - r * 6;\n"
    "  vLine = vec4(0.0); vLineOn = 0;\n"
    "  vQH = vec2(0.0); vQAB = vec2(1.0); vQR = vec4(-1.0);\n"
    /* THE INDEX IS CLAMPED TO THE BOUND RANGE, as VS's are: the consumer
       refuses a record whose runs do not lie inside the copied arena
       (tagpu_vk_unit.c), so on data that reaches a draw this is a no-op */
    "  int pl = uPose.length() - 1;\n"
    "  int b = clamp(uRowBase + r * 2, 0, pl - 1);\n"
    "  vec4 r0 = uPose[b], r1 = uPose[b + 1];\n"
    /* corners (0,0) (1,0) (0,1), (0,1) (1,0) (1,1) */
    "  float cx = (c == 1 || c == 4 || c == 5) ? 1.0 : 0.0;\n"
    "  float cy = (c == 2 || c == 3 || c == 5) ? 1.0 : 0.0;\n"
    "  vec2 p0 = vec2(mix(r0.x, r0.y, cx), r0.z + cy);\n"
    "  vec2 p = (p0 - uZoomC) * uZoom + uZoomC;\n"
    "  gl_Position = vec4(p.x/uGame.x*2.0-1.0, p.y/uGame.y*2.0-1.0,\n"
    "                     clamp(1.0 - uEnc/uDepthScale, 0.0, 1.0), 1.0);\n"
    "  vUV = r1.xy; vFC = vec2(r1.z, 0.0);\n"
    "  vShade = uShNeutral / 31.0; vShQ = vec4(vShade);\n"
    "  vWorld = uAnchor.zw;\n"
    "  vEnc = uEnc; vVY = 0.0; vNrm = vec3(0.0, 1.0, 0.0);\n"
    "  vShW = vec3(uAnchor.z, uCast.y, uAnchor.w + uCast.x * 0.5);\n"
    "}\n";

/* THE NANOFRAME WIRE'S VERTEX STAGE, paired with tagpu_native::FS as VS and
   FXVS are, and declaring their uniforms and outputs in their order for the
   same reason. One INSTANCE an edge, six vertices a band over it (tagpu_glsl.h
   `taBandAt`); the fragment stage keeps the pixels 0x4C0820 lights for the edge
   between the two line-grid ends (`vLineOn` 1, tagpu_glsl.h `taOnRows`): one a
   row, where 0x4C0820's 16.16 walk crosses it, the top row drawn and the
   bottom row not, none for a horizontal edge -- walked on the game-pixel
   grid, each pixel the whole ss x ss block of the world target's, over a band
   of taWireBandR.

   THE EDGE IS THE BAKE'S, READ AS THE BODY READS ITS VERTICES. The unit's
   geometry stream is bound at INSTANCE rate with a stride of two vertices,
   from the WIRE range's first vertex (tagpu_vk_unit.c `wire_layout`), so
   instance i is the bake's pair 2i, 2i+1: both rest positions and pieces, and
   the vector area of the face the edge belongs to (tagpu_posebake.c
   `geom_emit`).

   AN EDGE IS NOT DRAWN -- its six vertices all land outside the same clip
   plane -- when its face is wound against the screen, its piece is hidden
   (the visibility word under 0.5), or an end lies past tagpu_line.h's
   TAGPU_LINE_MAXC box. 0x4C0820 lights a row only when its right edge lies
   right of its left one, which is a face running clockwise on the engine's
   y-down screen: the posed vector area n against the projection's two rows
   (1, 0, 0) and (0, -1/2, -1) is the projected polygon's signed area,
   n . (0, 1, -1/2), and the face is drawn when that is positive -- the rule
   the body's cull applies (tagpu_vk_unit.c `build_body_pipeline`). Every
   face is outlined whatever its material, as 0x458FA0 tests none.

   THE ENDS ARE EXACT, BY CONSTRUCTION, AGAINST tagpu_vk_unit.c `wire_ref`,
   which computes the same float operations in the same order on the CPU for
   the A/B frame's line list (tools/line-oracle.py). Everything on the path to
   the line-grid pixel is `precise` -- no operation is contracted into a fused
   multiply-add -- and Vulkan rounds an add and a multiply correctly, so each
   step rounds once, as the CPU's does:
     the pose     m = ((r.x * x + r.y * y) + r.z * z) + r.w, each row
     the grid     m = floor(m * 65536 + 0.5) * 2^-16, exact while |m| < 128
     the offset   q = (m.x, (-m.z) - m.y * 0.5) from the anchor
     the pixel    uWireKi + floor(uWireKf + q * uLineS)
   `uWireKi` + `uWireKf` is the anchor's line-grid position ss * Z(anchor),
   computed once a unit in double and split into whole pixels and a fraction
   (tagpu_vk_unit.c's `wire_anchor`; `unit_block` copies it into the block), so the float sum carries only an offset of a few hundred
   pixels and its fraction. tagpu_line.h's rule, floor(ss * Z(anchor + q)),
   is that sum with Z's affinity taken apart.

   THE +0.15 puts the wire one notch NEARER than the surface it traces, so it
   wins against the solid part of the model: md reaches +-1.8 and the bias is
   0.15, against the 2.0 half-gap between depth rows (emit_wire).

   EVERY PER-END VALUE IS CARRIED ALONG THE SEGMENT, NOT ACROSS IT. `taBand`
   hands back each corner's position `t` along the segment (0 at end A's
   centre, 1 at B's, outside [0, 1] past the ends), and the depth, the height
   and the world point are the two ends' values mixed at `t`. Both corners of
   one end of the band share a `t`, so each value is an affine function of
   the position along the segment alone, and the rasteriser's interpolation
   over the two triangles reproduces it exactly: a fragment's depth is the
   segment's depth where the fragment projects onto it. That is the depth of
   the wire a device without the stencil pipelines draws; the stencil draws
   write their own key from the whole heights (tagpu_native.c FS,
   TAGPU_HEIGHT_DEPTH). */
static const char* WVS =
    "#version 330 core\n"
    /* the wire's mark and its draw are two pipelines, and the draw passes
       LEQUAL against the depth the mark left: equal by construction */
    "invariant gl_Position;\n"
    "layout(location=0) in vec3 aPosA;\n"
    "layout(location=1) in float aPieceA;\n"
    "layout(location=2) in vec3 aPosB;\n"
    "layout(location=3) in float aPieceB;\n"
    "layout(location=4) in vec3 aArea;\n"
    "layout(std430) readonly buffer Pose {\n"
    "  vec4 uPose[];\n"
    "};\n"
    PD_VS_UNIFORMS
    "out vec2 vUV; flat out vec2 vFC; out float vShade; flat out vec4 vShQ; out vec2 vWorld;\n"
    "out float vEnc; out float vVY; flat out vec3 vNrm; out vec3 vShW;\n"
    "flat out vec4 vLine; flat out int vLineOn;\n"
    "out vec2 vQH; flat out vec2 vQAB; flat out vec4 vQR;\n"
    TAGPU_GLSL_BAND_FN
    /* one end, posed and placed: its 16.16 posed vertex `m`, its line-grid
       pixel `e` and exact line-grid row `ey`, and whether it is drawn. Every index into `uPose` is clamped
       to the bound range, as VS's are: on data that reaches a draw the clamps
       are no-ops (the bake's piece index stays below the unit's pose count). */
    "bool wEnd(vec3 a, float piece, out vec3 m, out ivec2 e, out float ey){\n"
    "  int pl = uPose.length() - 1;\n"
    "  int pi = int(piece + 0.5);\n"
    "  int pb = clamp(uRowBase + pi * 3, 0, pl - 2);\n"
    "  float pvis = uPose[clamp(uVisBase + (pi >> 2), 0, pl)][pi & 3];\n"
    "  vec4 r0 = uPose[pb], r1 = uPose[pb + 1], r2 = uPose[pb + 2];\n"
    "  precise vec3 pm = vec3(((r0.x * a.x + r0.y * a.y) + r0.z * a.z) + r0.w,\n"
    "                         ((r1.x * a.x + r1.y * a.y) + r1.z * a.z) + r1.w,\n"
    "                         ((r2.x * a.x + r2.y * a.y) + r2.z * a.z) + r2.w);\n"
    "  precise vec3 pg = floor(pm * 65536.0 + 0.5) * (1.0 / 65536.0);\n"
    "  precise vec2 pq = vec2(pg.x, (-pg.z) - pg.y * 0.5);\n"
    "  precise vec2 pu = uWireKf + pq * uLineS;\n"
    "  m = pg;\n"
    "  e = uWireKi + ivec2(floor(pu));\n"
    "  ey = float(uWireKi.y) + pu.y;\n"
    "  return pvis >= 0.5 &&\n"
    "         all(lessThanEqual(abs(e), ivec2(" TAGPU_GLSL_STR(TAGPU_LINE_MAXC) ")));\n"
    "}\n"
    "void main(){\n"
    "  int c = gl_VertexID;\n"
    "  vQH = vec2(0.0); vQAB = vec2(1.0); vQR = vec4(-1.0);\n"
    "  vec3 mA, mB;\n"
    "  ivec2 eA, eB;\n"
    "  float yA, yB;\n"
    "  bool okA = wEnd(aPosA, aPieceA, mA, eA, yA);\n"
    "  bool okB = wEnd(aPosB, aPieceB, mB, eB, yB);\n"
    "  int pl = uPose.length() - 1;\n"
    "  int fb = clamp(uRowBase + int(aPieceA + 0.5) * 3, 0, pl - 2);\n"
    "  vec3 n = vec3(dot(uPose[fb].xyz, aArea), dot(uPose[fb + 1].xyz, aArea),\n"
    "                dot(uPose[fb + 2].xyz, aArea));\n"
    "  if (!(okA && okB) || dot(n, vec3(0.0, 1.0, -0.5)) <= 0.0) {\n"
    "    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);\n"
    "    vUV = vec2(0.0); vFC = vec2(0.0); vShade = 0.0; vShQ = vec4(0.0); vWorld = vec2(0.0);\n"
    "    vEnc = 0.0; vVY = 0.0; vNrm = vec3(0.0, 1.0, 0.0); vShW = vec3(0.0);\n"
    "    vLine = vec4(0.0); vLineOn = 0;\n"
    "    return;\n"
    "  }\n"
    /* the line grid's pixel centres in game units, (T + 0.5) / ss: the
       fragment stage takes T back as floor(c * ss), half a pixel from either
       neighbour, which no float error reaches (tagpu_line.h) */
    "  vec4 line = (vec4(vec2(eA), vec2(eB)) + 0.5) / uLineSs;\n"
    "  float t;\n"
    "  vec2 p = taBandAt(line.xy, line.zw, c, taWireBandR, t);\n"
    "  float mdA = clamp((2.0 * mA.y - mA.z) / 256.0 + uMdBias, -1.8, 1.8);\n"
    "  float mdB = clamp((2.0 * mB.y - mB.z) / 256.0 + uMdBias, -1.8, 1.8);\n"
    "  float enc = mix(uEnc + mdA, uEnc + mdB, t) + " TAGPU_GLSL_STR(TAGPU_GLSL_WIRE_NEAR) ";\n"
    "  float vy = mix(mA.y, mB.y, t);\n"
    "  gl_Position = vec4(p.x/uGame.x*2.0-1.0, p.y/uGame.y*2.0-1.0,\n"
    "                     clamp(1.0 - enc/uDepthScale, 0.0, 1.0), 1.0);\n"
    /* the wire's colour is per UNIT (the nanoframe's animated blue), on the
       flat path, on the neutral SHD row the bake gives every wire vertex */
    "  vUV = vec2(-1.0); vFC = vec2(uWire, -1.0);\n"
    "  vShade = uShNeutral / 31.0; vShQ = vec4(vShade);\n"
    "  vWorld = uAnchor.zw + mix(vec2(mA.x, -mA.z - mA.y * 0.5),\n"
    "                            vec2(mB.x, -mB.z - mB.y * 0.5), t);\n"
    /* the height tests take each end's height whole, as VS floors a
       vertex's; the shadow lookup below keeps the exact one */
    "  vEnc = enc; vVY = mix(floor(mA.y), floor(mB.y), t); vNrm = vec3(0.0, 1.0, 0.0);\n"
    /* the shadow-space point of a wire is its own height over its own
       world point: the unit's uCast is its body's */
    "  vShW = vec3(vWorld.x, vy, vWorld.y + vy * 0.5);\n"
    "  vLine = line; vLineOn = 1;\n"
    /* for the height test (tagpu_native.c FS, TAGPU_HEIGHT_DEPTH), in
       vLine's order: the two ends' whole heights, and their exact rows in
       vLine's game units. A wire maps no quad (vQR.x is -1), so the fragment
       stage reads vQAB and vQR for nothing else */
    "  vQAB = vec2(floor(mA.y), floor(mB.y));\n"
    "  vQR = vec4(-1.0, yA / uLineSs, yB / uLineSs, -1.0);\n"
    "}\n";

/* the depth stage writes no fragment at all and discards nothing, so a
   colour-keyed texel casts a shadow */
static const char* DFS =
    "#version 330 core\n"
    "void main(){}\n";
#pragma GCC diagnostic pop

int tagpu_posedraw_ready(void)
{
    int lim;
    char b[256];

    if (s_state) {
        /* RE-ASKED, NOT LATCHED, where the bound belongs to a device that can
           change under us: the GPU picker tears the lane down and re-picks, and
           a smaller device may not hold one unit's pose the larger one did. The
           accessor caches per device, so this is one compare in the steady
           state. */
        if (s_state == 1) {
            lim = tagpu_vk_max_storage_range();
            if (lim > 0 && lim < PD_UNITMAX) {
                _snprintf(b, sizeof b,
                          "posedraw: the device changed and its maxStorageBufferRange is "
                          "%d, one unit's pose needs %d - standing down", lim, PD_UNITMAX);
                b[sizeof b - 1] = 0;
                plog(b);
                s_state = 2;
            }
        }
        return s_state == 1;
    }
    /* 3 = BUILDING, not 2 = refused: it blocks re-entry exactly as 2 would,
       while the entry points load and the block size is queried. Every real
       refusal below sets 2 before returning. */
    s_state = 3;

    /* THIS PASS ARMS WITHOUT A PROGRAM OF ITS OWN. It never rasterises
       anything: it fills the hand-over whose poses tagpu_vk_unit.c binds, and
       the SPIR-V for that draw is compiled from `VS`/`DFS` above by
       tools/spirv-gen.py.
       What the callers need from this function is a yes, because the per-unit
       gather is gated on it (`if (!pdReady) continue;`) and the gather is what
       feeds the hand-over.

       THE ONE DEVICE QUESTION IS WHETHER IT CAN BIND ONE UNIT AT THE PIECE
       CEILING (`PD_UNITMAX`, 14 336 bytes). The spec guarantees every device
       at least 128 MB of `maxStorageBufferRange`, so this cannot refuse a
       conformant device; it is asked because the number is the device's, not
       ours. The FRAME's size is the consumer's check, against the same limit,
       on every frame. A 0 here means no device YET, not a device that cannot:
       `s_state` goes back to 0 so the next frame asks again, rather than
       latching a refusal during the lane's ~200 ms bring-up. */
    lim = tagpu_vk_max_storage_range();
    if (lim <= 0) { s_state = 0; return 0; }
    if (lim < PD_UNITMAX) {
        _snprintf(b, sizeof b,
                  "posedraw: refused — the device's maxStorageBufferRange is %d, "
                  "one unit's pose needs %d", lim, PD_UNITMAX);
        b[sizeof b - 1] = 0;
        plog(b);
        s_state = 2;
        return 0;
    }
    s_state = 1;
    _snprintf(b, sizeof b,
              "posedraw: armed — no rasteriser of its own, one unit's pose "
              "at most %d bytes (%d pieces), device storage limit %d",
              PD_UNITMAX, TAGPU_PBMAXPIECE, lim);
    b[sizeof b - 1] = 0;
    plog(b);
    return 1;
}

/* ---- the pose words ------------------------------------------------------
   The two packed per-piece words, one float a piece, zero-filled out to the
   vec4 the storage buffer holds them in. This is the one place those bytes
   are made: the hand-over appends them to its `flags` and `vis` arrays and the
   Vulkan pass copies those arrays whole into the buffer's two word sections.

   IT IS PURE: it fills two caller-provided arrays and returns a count,
   holding nothing between calls. Returns the piece count it wrote, clamped,
   or 0 for a unit with no pose. */
static int pose_words(const TAGPU_PDUNIT* u, float* flags, float* vis)
{
    int np = u->npose, i, nf;
    if (np > TAGPU_PBMAXPIECE) np = TAGPU_PBMAXPIECE;
    if (np <= 0) return 0;
    nf = (np + 3) / 4;
    memset(flags, 0, (size_t)nf * 4 * sizeof(float));
    memset(vis,   0, (size_t)nf * 4 * sizeof(float));
    for (i = 0; i < np; i++) {
        flags[i] = u->shaded ? (float)u->shaded[i] : (float)TAGPU_PD_SHADE_DEFAULT;
        vis[i]   = u->pvis ? (float)u->pvis[i] : 1.0f;
    }
    return np;
}

/* ---- the Vulkan lane's record ------------------------------------------- */
/* The two uniform blocks as `_begin` is about to leave them, taken from the
   same sources the view carries. Everything not set below is left at the
   memset's zero -- see tagpu_posedraw.h on uLambert, which is the one where
   that matters. */
static void pd_view_publish(const TAGPU_PDVIEW* v)
{
    memset(&s_pub, 0, sizeof s_pub);
    s_pub.frame = s_frame;
    s_pub.gw = v->game[0]; s_pub.gh = v->game[1];
    s_pub.zoom = v->zoom;
    s_pub.zoomCx = v->zoomC[0]; s_pub.zoomCy = v->zoomC[1];
    s_pub.depthScale = v->depthScale;
    s_pub.shNeutral = (float)v->shNeutral;

    /* `restored` IS SET BELOW, AFTER THE ARM: it asks whether the published
       list is armed, and asking that before the arm on the same beat would
       cost the first frame of a session for no reason. */
    s_pub.scafOn = v->scafOn ? 1 : 0;
    s_pub.scafP[0] = v->scafP[0]; s_pub.scafP[1] = v->scafP[1];
    s_pub.scafP[2] = v->scafP[2]; s_pub.scafP[3] = v->scafP[3];
    s_pub.ss = v->ss;
    s_pub.lambert = 0;                 /* never set -- see the header */
    s_pub.sun[0] = v->sun[0]; s_pub.sun[1] = v->sun[1]; s_pub.sun[2] = v->sun[2];
    s_pub.amb = v->amb; s_pub.norm = v->norm;

    /* NO CAST SHADOWS (`tagpu_posedraw_shadow_on`): the memset above leaves
       the whole cast-shadow block zero. */
    s_pub.shadowOn = tagpu_posedraw_shadow_on();

    /* the viewport and the clip, which the scaffold rect already carries as
       four floats -- published as the integers the scissor was set from */
    s_pub.vpL = (int)v->scafP[0]; s_pub.vpT = (int)v->scafP[1];
    s_pub.vw  = (int)v->scafP[2]; s_pub.vh  = (int)v->scafP[3];
    s_pub.scissorOn = tagpu_native_scissor_on();
    s_pub.ss_i = (int)(v->ss > 0.0f ? v->ss : 1.0f);

    /* THE TEXELS. The two mirrors are asked for HERE rather than on the arm
       beat, because `tagpu_r3d_atlas_mirror_want` needs the atlas to have its
       dimensions and that is not true of the first frames of a session; it is
       idempotent, so asking every publish costs one branch once it is there.
       The mirror is ASKED for here and READ in `tagpu_posedraw_handover`,
       beside the restore list -- see there for why the two reads are one. */
    tagpu_r3d_atlas_mirror_want();
    /* AND THE RESTORED ATLAS, AS THE REQUEST AND NOTHING ELSE. No texels are
       read back here: the Vulkan pass restores from the list itself.
       `atlasRgbAniso` is the restored atlas's SAMPLER ratio rather than a fact
       about the mirror, and the list accessor carries it.

       THE ARM IS A CALL ON THIS BEAT, and must stay one. `_want` arms the
       list; without it the unit atlas has NO list armed and the Vulkan
       restorer nothing to restore from. Silently, because a lane with no list stands
       down rather than complains. */
    tagpu_r3d_atlas_restore_want();
    /* AND NOW THE FLAG, because the arm above is what it asks about. */
    /* `_assets()`, NOT `_on()`. `tagpu_feat.c`, `tagpu_fx.c` and `tagpu_terr.c`
       all ask `tagpu_classicpp_assets()` -- `s_on && s_assets` -- and
       `tagpu_classicpp_on()` is `s_on` alone. `assets=` is live cfg the
       render-options menu writes back, so asking `_on()` here would, when
       assets are turned off mid-session, revert terrain, features and effects
       to the base atlas while units kept sampling the restored atlas: mixed
       art, silently, until restart. */
    s_pub.restored = (tagpu_r3d_atlas_restore_armed() && tagpu_classicpp_assets()) ? 1 : 0;
    /* THE ARM IS TAKEN HERE AND THE LIST IS NOT. Arming is an ASK and belongs
       on this beat; capturing the list is a READ of a buffer this frame is
       still painting into, and it is in `tagpu_posedraw_handover`. The reason
       is `ghost_record`: it runs after this function, inside the same
       `tagpu_native_frame`, and reaches `atlas_paint` through
       `tagpu_r3d_atlas_uv` -> `atlas_get` on a build ghost whose texture is
       not yet atlased. That appends to the very list a capture here would
       publish, so a capture here would be a snapshot taken before the frame
       has finished writing it. See the handover for the ordering. */
    s_pub.shadeK = tagpu_r3d_shade_k();

    s_pub.depthOn = s_depthOn;
    if (s_depthOn) memcpy(s_pub.castMat, s_depthMat, sizeof s_pub.castMat);

    s_nrec = 0; s_nrow = 0; s_nflag = 0; s_ncast = 0; s_nrunF = 0;
}


/* One drawn unit, appended to this frame's hand-over. Called from
   `tagpu_posedraw_unit` AFTER its own `unit_ok` has passed, so everything here
   is known good: the two bake entries agree about the vertex count, the pose
   carries at least `nparts` pieces, and the body range is non-empty.

   THE MIRRORS ARE NOT READ HERE, only named. tagpu_posebake.c owns them and
   evicts them, so the pass that reads them asks that module at the instant of
   the read, with the serial recorded here -- see tagpu_posebake.h. What this
   function stores is an identity, not a pointer it has dereferenced. */
static void pd_record(const TAGPU_PDUNIT* u, const TAGPU_PBGEOM* g,
                      const TAGPU_PBMAT* m)
{
    static float flags[PD_FLAGV * 4], vis[PD_FLAGV * 4];
    TAGPU_PDUREC* r;
    int np, nf;

    /* EVERY DRAW THIS FRAME THAT IS NOT RECORDED IS COUNTED INSTEAD, and that
       is the refusal the design rests on: a frame the Vulkan lane draws with
       one unit missing is a different frame, not a slightly worse one.

       THE BUILD GHOST IS RECORDED, NOT COUNTED. `ghost.on` is a play default,
       so counting it would leave `otherDraws` non-zero for as long as a
       building placement is open, and the Vulkan unit pass would draw NOTHING
       -- not the ghost, not the units. A ghost rides this same entry point
       with the same uniforms and differs in exactly two things: `alpha` (0.40,
       which `r->alpha` carries) and depth writes, which the consumer takes
       with a second pipeline. The other two counted cases -- an arena that
       would not grow, a unit with no pieces -- are refusals. */
    if (!s_recording) { s_other++; return; }
    if (s_nrec >= (unsigned)TAGPU_PD_MAXHAND) {
        if (!s_saidCap) {
            s_saidCap = 1;
            plog("posedraw: more posed units on screen than the Vulkan hand-over "
                 "carries - the Vulkan edition stands down on such a frame "
                 "(TAGPU_PD_MAXHAND)");
        }
        s_other++;
        return;
    }
    np = pose_words(u, flags, vis);
    if (np <= 0) { s_other++; return; }
    nf = (np + 3) / 4;

    /* The four arenas grow together or the unit is not recorded at all -- a
       record written against an arena that would not grow is the one shape
       this must never take. */
    if (!arena_room((void**)&s_rec, &s_recCap, s_nrec + 1, sizeof s_rec[0]) ||
        !arena_room((void**)&s_rowArena, &s_rowCap, s_nrow + (unsigned)np * 12,
                    sizeof(float)) ||
        !arena_room((void**)&s_flagArena, &s_flagCap, s_nflag + (unsigned)nf * 4,
                    sizeof(float)) ||
        !arena_room((void**)&s_visArena, &s_visCap, s_flagCap, sizeof(float)))
        { s_other++; return; }

    r = &s_rec[s_nrec++];
    memset(r, 0, sizeof *r);
    r->geom = g; r->mat = m;
    r->geomSerial = g->serial; r->matSerial = m->serial;
    r->nvert = g->nvert;
    r->first = g->first[TAGPU_PB_BODY];
    r->count = g->count[TAGPU_PB_BODY];
    /* THE HARD SHADOW'S RANGE, RESOLVED HERE AND NOWHERE ELSE. The silhouette
       is the BODY range shifted (the engine blackens the composite it has just
       built and blits it again, 0x45A470 then 0x459200); the structure slant is
       the bake's own SLANT range, whose per-piece `cached` rule the vertex
       shader applies off the visibility word. A ghost casts nothing -- it is a
       preview of a building that is not there, and the engine draws no shadow
       for a placement cursor. */
    r->shKind = u->ghost ? TAGPU_PDSH_NONE : u->shKind;
    r->shOffY = u->shOffY;
    r->lit = u->lit;
    if (r->shKind == TAGPU_PDSH_SLANT) {
        r->shFirst = g->first[TAGPU_PB_SLANT];
        r->shCount = g->count[TAGPU_PB_SLANT];
    } else if (r->shKind == TAGPU_PDSH_SIL) {
        r->shFirst = r->first;
        r->shCount = r->count;
    }
    if (r->shCount <= 0) r->shKind = TAGPU_PDSH_NONE;
    r->npose = np;
    r->rowOff = s_nrow / 4;                 /* in vec4, as the header says    */
    /* `arena_room` rounds up to a power of two, so the vis arena can end a
       call larger than the flag one asked for; both are indexed by `flagOff`
       and the one that matters is that neither is ever shorter. */
    r->flagOff = s_nflag;
    memcpy(s_rowArena + s_nrow, u->pose, (size_t)np * 12 * sizeof(float));
    s_nrow += (unsigned)np * 12;
    memcpy(s_flagArena + s_nflag, flags, (size_t)nf * 4 * sizeof(float));
    memcpy(s_visArena  + s_nflag, vis,   (size_t)nf * 4 * sizeof(float));
    s_nflag += (unsigned)nf * 4;

    r->anchor[0] = u->ax; r->anchor[1] = u->ay;
    r->anchor[2] = u->wx0; r->anchor[3] = u->wz0;
    r->enc = u->enc;
    r->mdBias = u->mdBias;
    r->cast[0] = u->cast[0]; r->cast[1] = u->cast[1]; r->cast[2] = u->cast[2];
    r->alpha = u->alpha;
    r->waterT = u->waterT; r->digT = u->digT;
    r->fog = u->fog; r->waterMode = u->waterMode; r->nanoOn = u->nanoOn;
    /* STICKY -- see `s_lastNanoT` above. The two are only written on a unit
       that has `nanoOn`, so a unit without one carries the last such unit's
       values. */
    if (u->nanoOn) {
        s_lastNanoT = u->nanoT;
        s_lastNanoC[0] = u->nanoC[0];
        s_lastNanoC[1] = u->nanoC[1];
        s_lastNanoC[2] = u->nanoC[2];
    }
    r->nanoT = s_lastNanoT;
    r->nanoC[0] = s_lastNanoC[0];
    r->nanoC[1] = s_lastNanoC[1];
    r->nanoC[2] = s_lastNanoC[2];
    /* THE NANOFRAME WIRE: every face of every visible piece as a closed
       outline, in the second oscillator's colour (build-state.md 3, the
       engine's 0x458FA0). The bake's WIRE range, drawn by the consumer after
       the bodies. A ghost is never a
       nanoframe and never carries one. */
    if (u->nanoOn && !u->ghost && g->count[TAGPU_PB_WIRE] > 0) {
        r->wireFirst = g->first[TAGPU_PB_WIRE];
        r->wireCount = g->count[TAGPU_PB_WIRE];
        r->wire = u->nanoWire;
    }
    /* `s_depthOn` HAS NO WRITER but the frame reset, so `casts` is 0 for every
       record and `s_ncast` never leaves 0. The consumer's chain and what it
       costs are in tagpu_posedraw.h. */
    r->ghost = u->ghost ? 1 : 0;
    r->casts = (s_depthOn && !u->castSkip) ? 1 : 0;
    if (r->casts) s_ncast++;
}

/* ---- bodies ------------------------------------------------------------- */
static void pd_begin(const TAGPU_PDVIEW* v, int ghostWindow);

void tagpu_posedraw_begin(const TAGPU_PDVIEW* v)       { pd_begin(v, 0); }
void tagpu_posedraw_begin_ghost(const TAGPU_PDVIEW* v) { pd_begin(v, 1); }

static void pd_begin(const TAGPU_PDVIEW* v, int ghostWindow)
{
    if (s_state != 1) return;
    /* THE PUBLISH WINDOW. EVERY window of a frame records -- the build ghost
       draws in a SECOND one (ghost_pass opens its own, after the wire), and counting that window against the hand-over
       instead would stand the Vulkan unit pass down for the whole of any
       building placement.

       THE FIRST WINDOW OF A FRAME PUBLISHES THE VIEW, whichever window that is.
       THE A/B IS BRACKETED AROUND A NON-GHOST WINDOW AND NOTHING ELSE, and that
       is NOT the same test: with no posed unit on screen `tagpu_native.c` skips
       the unit window and the ghost's is the FIRST, so bracketing "the first"
       would black the frame around a pass whose draws the Vulkan lane makes in
       a different stage entirely. They are two tests because they disagree on
       exactly that frame. */
    {
        int first = (s_win++ == 0);
        s_recording = s_mirrorWant;
        if (first && s_recording) {
            pd_view_publish(v);
        }
        /* THE A/B ARMING, and that is the whole of it: the claim is taken
           when this window closes, in `tagpu_posedraw_end`. */
        if (!ghostWindow && s_recording && s_ab && !s_abDone)
            s_abTaking = 1;
    }
}

/* the geometry, the material stream and the pose all have to be present and
   agree about the piece count before anything is drawn: a mismatch would index
   the block past the pose we uploaded. `range` is the one about to be drawn —
   a model can have body triangles and no wire edges, or the reverse. */
static const TAGPU_PBGEOM* unit_ok(const TAGPU_PDUNIT* u, const TAGPU_PBMAT** mo,
                                   int range)
{
    const TAGPU_PBGEOM* g = (const TAGPU_PBGEOM*)u->geom;
    const TAGPU_PBMAT*  m = (const TAGPU_PBMAT*)u->mat;
    if (s_state != 1 || !g || !m || !u->pose) return NULL;
    /* the integrity this line is for: the material entry names THIS
       geometry and agrees with it about the vertex count */
    if (m->geom != g || m->nvert != g->nvert) return NULL;
    if (u->npose < g->nparts) return NULL;
    if (g->nparts > TAGPU_PBMAXPIECE) return NULL;
    if (g->count[range] <= 0) return NULL;
    *mo = m;
    return g;
}

void tagpu_posedraw_unit(const TAGPU_PDUNIT* u)
{
    const TAGPU_PBMAT* m;
    const TAGPU_PBGEOM* g = unit_ok(u, &m, TAGPU_PB_BODY);
    if (!g) return;
    pd_record(u, g, m);
}

/* ONE EFFECTS MODEL, appended to this frame's hand-over as a record of its
   own kind.

   ONE THAT CANNOT BE CARRIED IS DROPPED HERE, AND IT IS NOT `s_other`: that
   count stands every unit down, and a unit is never refused for an effect.
   The drop is still whole. The effects' hand-over counts the models it
   handed (tagpu_fx.h `nmodels`) and the unit pass the records it drew, and
   the Vulkan effects pass draws nothing on a frame the two disagree -- so a
   record missing here takes that frame's effects with it, and never leaves a
   record's sprites standing without its model. */
void tagpu_posedraw_fx(const TAGPU_PDFX* f)
{
    TAGPU_PDUREC* r;
    if (s_state != 1 || !f || f->nrun == 0) return;
    if (!s_recording) { s_fxDropped++; return; }
    /* the runs asked for lie inside the array they are asked of, and the
       arena stays inside the budget every holder of the runs shares */
    if (!f->runs || f->run0 > f->nrunAll || f->nrun > f->nrunAll - f->run0 ||
        f->nrun > TAGPU_FXM_RUN_MAX || s_nrunF / 8u > TAGPU_FXM_RUN_MAX - f->nrun)
        { s_fxDropped++; return; }
    if (s_nrec >= (unsigned)TAGPU_PD_MAXHAND ||
        !arena_room((void**)&s_rec, &s_recCap, s_nrec + 1, sizeof s_rec[0]) ||
        !arena_room((void**)&s_runArena, &s_runCap, s_nrunF + f->nrun * 8u, sizeof(float)))
        { s_fxDropped++; return; }
    r = &s_rec[s_nrec++];
    memset(r, 0, sizeof *r);
    r->fx = 1;
    r->first = (int)(s_nrunF / 8u);
    r->count = (int)f->nrun;
    memcpy(s_runArena + s_nrunF, f->runs + (size_t)f->run0 * 8u,
           (size_t)f->nrun * 8u * sizeof(float));
    s_nrunF += f->nrun * 8u;
    r->shKind = TAGPU_PDSH_NONE;
    r->anchor[2] = f->wx0; r->anchor[3] = f->wz0;
    r->enc = f->enc;
    r->alpha = 1.0f;
    r->waterT = -1.0e9f; r->digT = -1.0e9f;
    r->fog = f->fog;
    r->cast[2] = 1.0f;
    r->nanoT = s_lastNanoT;
    r->nanoC[0] = s_lastNanoC[0]; r->nanoC[1] = s_lastNanoC[1]; r->nanoC[2] = s_lastNanoC[2];
}

/* ---- closing the window -------------------------------------------------- */
/* CLOSES THE RECORDING WINDOW AND PUBLISHES IT. */
void tagpu_posedraw_end(void)
{
    if (s_state != 1) return;
    if (!s_recording) return;
    s_recording = 0;

    /* ONLY THE WINDOW THAT OPENED THE BRACKET CLOSES IT: a frame can have
       more than one window, so `s_abDone` alone is not enough. */
    if (s_abTaking) {
        s_abTaking = 0;
        s_abDone = 1;
        /* THE A/B CLAIM, of the Vulkan capture alone. `tagpu_vk_ab_arm` unlinks
           the target `_vk.ppm` at the instant the claim latches, which is what
           makes the file on the disk this arming's rather than an earlier
           run's; diff it against a capture from another BUILD. */
        s_abClaim = tagpu_vk_ab_arm("posedraw");
    }

    /* PUBLISHED LAST, with the counts this window ended with. A frame that
       recorded no unit still publishes: `otherDraws` may be non-zero, and the
       Vulkan lane has to see that rather than see nothing and draw its own
       idea of an empty frame. */
    s_pub.units = s_rec;   s_pub.nunit = s_nrec;
    s_pub.rows  = s_rowArena;  s_pub.nrow  = s_nrow / 4;
    s_pub.flags = s_flagArena; s_pub.vis   = s_visArena;
    s_pub.nflag = s_nflag;
    s_pub.runs  = s_runArena;  s_pub.nrun  = s_nrunF / 8u;
    s_pub.ncast = s_ncast;
    /* `otherDraws` IS NOT SET HERE, and that is deliberate: the wire, the
       slant and the build ghost all draw LATER in this
       frame than this window closes, and a count frozen now would miss exactly
       the draws the refusal exists to catch. It is read at the moment the
       hand-over is taken, which is later in this same iteration of
       render_vk.c's loop than every draw in the frame. */
    /* A GHOST FRAME IS AN ORDINARY FRAME FOR THIS INSTRUMENT, so the claim is
       not suppressed on one. What the lever claims is the VULKAN capture
       alone, diffed file-to-file against another BUILD, and both sides of that
       comparison carry whatever the frame had. Suppressing it would cost a
       capture per session: the unit window latches `s_abDone` and
       `tagpu_vk_ab_arm` unlinks the target, then the ghost window would
       republish `ab = 0`, and `s_abDone` only clears when the lever file is
       deleted -- so the one-shot would be spent and nothing written. */
    /* `s_abClaim` IS FRAME-SCOPED AND THIS LINE IS IDEMPOTENT: a SECOND
       window's `_end` re-runs it, so a claim consumed here would be dropped
       WHETHER OR NOT a ghost had been recorded. A frame whose queued build
       sites are all off screen opens the ghost window -- `ghost_pass` opens it
       on the site COUNT, before the per-site cull -- and records nothing, so
       the pair would be silently lost, with `s_abDone` latched so the one-shot
       never retried and the instrument reading as a port failure for the rest
       of the session. */
    s_pub.ab = s_abClaim;
    s_pubHave = 1;
}

/* ---- the Vulkan lane's hand-over ---------------------------------------- */
int tagpu_posedraw_handover(TAGPU_PDHAND* out, unsigned now)
{
    /* WHICH HALF REFUSED, ONCE. The consumer can say "no hand-over" but only
       this side knows whether there was nothing to give or it was stamped for
       another frame, and those have different causes -- the first is the pass
       standing down, the second is a counter disagreeing across the seam. One
       latch, cleared on the first success. */
    if (!s_pubHave || !out) {
        /* A WINDOW THAT NEVER OPENED IS THE ORDINARY CASE and must not be
           reported: the shell has no posed units, so `s_win` is 0 there on
           every frame and a latch spent on it hides the state that matters.
           What is worth a line is a window that OPENED and published nothing,
           which is a pass standing down mid-frame. */
        /* PERIODIC, AND IT REPORTS THE STATE RATHER THAN AN OPINION ABOUT IT.
           A one-shot latch would be spent on the shell's ordinary "no posed
           units" case and say nothing for the rest of the run. These four
           values are the whole
           decision: `mirrorWant` is whether a second backend asked for the
           record at all, `win` whether a window opened this frame,
           `recording` whether that window took it, and `pubHave` whether the
           frame ended with something to give. */
        if ((now % 300u) == 0u) {
            char b[192];
            _snprintf(b, sizeof b, "posedraw: nothing to hand over for frame %u - "
                      "mirrorWant=%d win=%d recording=%d pubHave=%d other=%d",
                      now, s_mirrorWant, s_win, s_recording, s_pubHave, s_other);
            b[sizeof b - 1] = 0;
            plog(b);
        }
        return 0;
    }
    if (s_pub.frame != now && !s_saidFrame) {
        char b[160];
        s_saidFrame = 1;
        _snprintf(b, sizeof b, "posedraw: published frame %u, asked for %u - the "
                  "two counters disagree across the seam", s_pub.frame, now);
        b[sizeof b - 1] = 0;
        plog(b);
    }
    if (s_pubHave && s_pub.frame == now) s_saidFrame = 0;
    /* NOT THIS FRAME'S, SO NOT ALIVE. `units`, `rows`, `flags` and `vis` are
       arrays this file REALLOCATES the moment a frame needs more room than the
       last did, and the records name bake entries tagpu_posebake.c evicts. The
       stale hand-over is cleared as well, so the next frame starts honest. */
    if (s_pub.frame != now) { s_pubHave = 0; return 0; }
    /* THE COUNT IS TAKEN NOW, not when the window closed -- `_end` says why.
       Every draw of this frame is behind us at this point, because the whole
       native pass runs earlier in this iteration of the render loop than the
       `tagpu_vk_frame` that calls this. On the Vulkan lane that is
       `render_vk.c`: `tagpu_overlay_draw`, then `tagpu_vk_frame`, in one
       iteration on one thread. */
    s_pub.otherDraws = s_other;
    /* AND SO IS THE RESTORE LIST, FOR THE SAME REASON AND A SHARPER ONE.
       `tagpu_native.c`'s `ghost_record` runs after the FIRST posedraw window
       of the frame, in the same `tagpu_native_frame`, and can paint the unit
       atlas through `tagpu_r3d_atlas_uv` -> `atlas_get`. `atlas_paint` feeds
       the published list, so a capture at `pd_begin` would hand the consumer
       a count taken before the frame finished appending to it.

       WHAT MAKES HERE CORRECT IS THE LOOP, NOT A LOCK. `tagpu_overlay_draw`
       has returned by the time `tagpu_vk_frame` calls us, so every paint of
       this frame -- the native pass's and the bake's alike -- is behind this
       line. `rlist_restart`, the only thing that rewrites list entries in
       place rather than appending past them, therefore cannot run between this
       capture and the consumer's read of it.

       The pointer itself is safe by the BOUND rather than by this ordering:
       the arm allocates the whole `rlist_cap(a)` in one go and nothing
       reallocs or frees it, so the address is fixed for the atlas's life. Two
       different guarantees for two different hazards, and neither is a
       timing argument. */
    /* THE INDEXED MIRROR IS READ ON THE SAME BEAT AS THE LIST, AND FOR THE
       SAME REASON. `atlas_paint` (tagpu_gaf.c) writes a cell's bytes into the
       mirror, bumps `mirrorSerial` and appends the cell to the list in one
       call, so a serial and a list read here together agree by construction:
       every listed frame's texels are in the mirror the serial names, and the
       consumer uploads that serial before it queues the frame. Read in
       `pd_view_publish`, BEFORE `ghost_record`, a build ghost that atlased a
       new unit's texture would publish the frame with the previous serial,
       the consumer would see nothing to upload, and the restorer would paint
       the cell from the texels the device still held there: palette index 0,
       opaque black, for the rest of the generation. */
    tagpu_posedraw_atlas_hand(&s_pub);
    {
        float aniso = 0.0f;
        const TAGPU_RGLSL_FRAME* fr =
            tagpu_r3d_atlas_restore_list(&s_pub.restoreDim, &s_pub.restoreN,
                                         &s_pub.restoreGen, &s_pub.restoreMips,
                                         &aniso);
        if (fr) {
            s_pub.atlasRgbAniso  = aniso;
            s_pub.restoreFrames  = fr;
        } else {
            s_pub.restoreFrames  = NULL;
            s_pub.restoreN = 0; s_pub.restoreGen = 0;
            s_pub.restoreDim = 0; s_pub.restoreMips = 0;
            /* WRITTEN ON BOTH PATHS, not left to the memset in the publisher.
               It is the only field of this block that would otherwise be set on
               one path only, and a reader here cannot see what zeroed it. */
            s_pub.atlasRgbAniso  = 0.0f;
            /* AND THE FLAG CANNOT OUTLIVE THE LIST IT PROMISES. `restored`
               is published ~440 lines above from
               `tagpu_r3d_atlas_restore_armed()`, one term; `restoreFrames`
               comes from `tagpu_r3d_atlas_restore_list()`, three. They agree
               only because `rlistWant` and `rlist` are set and cleared
               together and `dim` is never zeroed after `r3d_init` -- which is
               an argument about three other places. Clearing it here makes
               "flag set, list absent" unrepresentable in the hand-over instead
               of merely unreached. */
            s_pub.restored = 0;
        }
    }
    *out = s_pub;
    s_pubHave = 0;
    return 1;
}

/* The atlas's fields and the engine's table, from one writer for both of
   their readers (tagpu_feat.c `tagpu_feat_atlas_hand` has the argument). */
int tagpu_posedraw_atlas_hand(TAGPU_PDHAND* h)
{
    TAGPU_GAFVIEW av;
    int ok = tagpu_r3d_atlas_view(&av);
    h->atlas = av.idx; h->atlasDim = av.dim; h->atlasRows = av.rows;
    h->atlasSerial = av.serial; h->atlasWhole = av.whole;
    h->atlasKey = av.key; h->atlasDirty = av.dirty;
    h->pal = tagpu_pal_engine(); h->palSerial = tagpu_pal_engine_serial();
    return ok;
}

int  tagpu_posedraw_atlas_owed(void) { return tagpu_r3d_atlas_owed(); }
void tagpu_posedraw_atlas_ack(unsigned serial, int keep) { tagpu_r3d_atlas_ack(serial, keep); }

/* ---- frame and reset ---------------------------------------------------- */
void tagpu_posedraw_frame(unsigned frame_counter)
{
    /* THE HAND-OVER'S FRAME, and everything that is per-frame about it. The
       previous frame's publish is dropped here rather than left standing: the
       stamp would refuse it anyway, and clearing it is what makes that a
       belt-and-braces check instead of the only one. */
    s_frame = frame_counter;
    s_pubHave = 0;
    if (s_fxDropped && !s_saidFxDrop) {
        char lb[200];
        s_saidFxDrop = 1;
        _snprintf(lb, sizeof lb, "posedraw: %u effects model(s) could not be carried "
                  "(past the run budget, or an arena that would not grow) - that "
                  "frame's effects are not drawn, its units are", s_fxDropped);
        lb[sizeof lb - 1] = 0;
        plog(lb);
    } else if (!s_fxDropped) s_saidFxDrop = 0;
    s_fxDropped = 0;
    /* the count the last frame's hand-over was taken with: nothing adds to it
       between that and this */
    s_otherLast = s_other;
    s_win = 0; s_recording = 0; s_other = 0;
    s_abTaking = 0; s_abClaim = 0;
    s_depthOn = 0; s_ncast = 0;
    s_lastNanoT = 0.0f;
    s_lastNanoC[0] = s_lastNanoC[1] = s_lastNanoC[2] = 0.0f;
    /* The mirror latch and the A/B lever, on the same 30-frame beat every other
       lever in this stack is read on -- these are file probes, and one a frame
       is a syscall nobody asked for. The latch only ever goes 0 -> 1: what it
       turns on is tagpu_posebake.c keeping its two streams, and that module
       re-bakes the inventory once when it does. */
    if ((frame_counter % 30) == 0 || !s_polled) {
        s_polled = 1;
        /* ASKED OF THE CONSUMER, NOT OF THE LEVER. `tagpu_vk_armed()` is true
        whenever `tagpu_vk.on` exists, even where the lever arms nothing, and
        these latches are one-way, so once asked the memory is held for the
        process's life -- a mirror paid for with no consumer at all.
        `tagpu_vk_owns_present()` is exactly "a Vulkan pass will run in this
        process", which is the question. */
        if (!s_mirrorWant && tagpu_vk_owns_present()) s_mirrorWant = 1;
        s_ab = GetFileAttributesA(PD_ABFILE) != INVALID_FILE_ATTRIBUTES;
        if (!s_ab) s_abDone = 0;
    }
}
