/* tagpu_native.c — the NATIVE unit pass.

   Chosen unit types leave the 8bpp composite path entirely: their composites
   are wiped to ColorKey (engine keeps pose/AABB/alloc/blit — of nothing) and
   the units are gathered here, in the present hook, and handed over to
   tagpu_vk_unit.c, which draws them as RGB into the offscreen world target
   (tagpu_vk_world.c) that is resolved onto the frame:

     - geometry: the same engine-posed PrimitiveStruct walk as render3do,
       positioned in VIEWPORT coordinates with the live viewport rect;
     - materials: the shared unit atlas as its RGBA8 base (every index
       expanded through the engine's own table, tagpu_pal.h), shaded per face
       by an RGB multiplier fitted to the engine's SHD rows
       (tagpu_render3do.c `shade_k_build`); a flat face's index is looked up
       in the same table;
     - occlusion: per-fragment test against the scene-depth scaffold
       (painter's row keys; a tall feature in a nearer row hides the unit),
       plus the world target's depth buffer for self/inter-unit occlusion;
     - fog: per-fragment expansion of the whole map's fog source -- the
       LOS and MAPPED bits of each 32-px cell, handed over each frame --
       as the engine's builder expands them (inc/tagpu_fogsrc.h);
     - shadow: engine rules (shadows-cloak.md): the unit silhouette, 50%
       black, +5px x, at ground height, options-gated, drawn before the body,
       and blended ONCE PER SILHOUETTE PIXEL through a stencil mask -- the
       engine blits one blackened copy of the composite, so a pixel the model
       covers twice is still darkened once (see the shadow loop). A mobile
       unit's is its body silhouette; a structure's is the engine's cached
       SLANT projection, which the engine no longer blits on a Vulkan launch
       (tagpu_owndraw.c) and emit_slant draws from the live posed prims by the engine's
       own raster rules -- every face, flat, no waterline erase. A 3DO
       wreck casts the slant too, as the engine draws one as a structure. FBI
       noshadow/canhover/floater gates mirror the engine;
     - cloak (unit+0x10E bit2): true translucency (alpha 0.5); cloaked
       enemies are skipped entirely (engine parity);
     - waterline / digger (shadows-cloak.md §3, path-B units only): parts
       whose model height sits at or below sea level minus the unit's
       altitude are erased (enemy, no sonar) or tinted r/2,g/2,b/2+50 (own,
       sonar-seen); shadows are cut there; diggers lose everything below
       the origin. Per-vertex model height rides in the vertex stream.

   Armed by tagpu_native.on (first token = type, default armcom; the 3-name
   match as everywhere). Under-construction units (unit+0x104 nano > 0) are
   owned like any other and staged here (build-state.md §7); see
   `tagpu_native_owns_unit`.

   Beyond the units themselves:
     - WRECKS (extra token "wrecks" in tagpu_native.on): 3D husks are found by
       walking the sweep-rect FeatureStruct tiles (flags bit0 -> wreck record
       *(main+0x1420B)+idx*0x30; only defs with FeatureMask bit0 CLEAR are 3D)
       and emitted at FEATURE depth (3+rel*4). The engine's own wreck draw
       (scratch fake-unit *(main+0x1420F) -> DrawUnit) paints nothing on a
       Vulkan launch (tagpu_owndraw.c).
     - 2x SUPERSAMPLING (the Supersampling row, tagpu_settings_ss; tagpu_ss.off
       is its lever): geometry renders into a 2x-game-res world target,
       resolved onto the frame through a LINEAR sampler (DVS/DFS below, drawn
       by tagpu_vk_world.c) — at k = 1 an exact 2:1 box filter, so edges are
       antialiased.
     - SUB-PIXEL MOTION (default on, killed by tagpu_subpix.off): engine
       positions are integer shorts at sim rate; anchors interpolate between
       the last two sim samples per unit slot (render-side only), so walkers
       glide at present rate instead of stepping at sim rate.

   RESOLUTION RULE: the world target is game_width x game_height times the
   supersample factor (the game's requested mode, from the frame struct); every viewport quantity is a live engine
   read. Nothing here knows 640x480. */

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "tagpu_opt.h"
#include "tagpu_addr.h"   /* tagpu_user_top: the range filters' upper end */
#include "tagpu_native.h"
#include "tagpu_posemath.h"
#include "tagpu_render3do.h"
#include "tagpu_nanostage.h" /* tagpu_nanostage_on_base: a Digger's threshold */
#include "tagpu_scaffold.h"
#include "tagpu_fx.h"
#include "tagpu_fxmodel.h"   /* the effects models' runs, handed to the unit window */
#include "tagpu_sfx.h"
#include "tagpu_fxown.h"
#include "tagpu_feat.h"
#include "tagpu_terr.h"
#include "tagpu_classicpp.h"
#include "tagpu_terrown.h"
#include "tagpu_mark.h"
#include "tagpu_range.h"
#include "tagpu_buildtime.h"
#include "tagpu_icon.h"     /* the strategic icons: which unit is one, which model hides */
#include "tagpu_order.h"
#include "tagpu_posebake.h"
#include "tagpu_posedraw.h"  /* the per-type geometry bake and its caches */
#include "tagpu_vk_unit.h"   /* tagpu_vk_unit_fx_ready: whether the models can be drawn */
#include "tagpu_lerp.h"      /* smooth-motion.md option A: the pose between two sim ticks */
#include "crc32.h"          /* the tagpu_posecrc.on gate oracle */
#include "tagpu_glsl.h"
#include "tagpu_zoom.h"
#include "tagpu_packet.h"  /* the view every pass draws from */
#include "tagpu_pal.h"       /* the palette the screen is SHOWN with, not main+0x143A7 */
#include "tagpu_log.h"
#include "tagpu_settings.h"
#include "tagpu_hud.h"       /* tagpu_hud_shift: where the world block lands */

/* ---- engine layout (all binary-verified) ---- */
#define TA_MAINPP    0x00511DE8u
#define U_MODELID    0xA6      /* u16 index into MODEL_PTRS                 */
#define OFF_MODELPTRS 0x14377  /* Model3DONode* [] (model templates)        */
#define OFF_UDEFCOUNT 0x1438F  /* u32 UNITINFOCount: the LENGTH of that     */
                               /* table as well as of the unit-def array —  */
                               /* 0x42DBCA loops i = 1 .. count-1 over      */
                               /* exactly these two (stride 4 and 0x249)    */
#define SELBOX_COLIDX 0x0A     /* the select box's GUI colour — an INDEX INTO */
                               /* the GUI colour byte array at ta+0xDCB      */
                               /* (GetGuiPaletteColor, composite-buffer.md), */
                               /* not a palette index: 0xA reads 233 in      */
                               /* stock TA, and 10 used raw is a dark colour */
#define U_TYPE       0x92
#define ST_STRUCT    0x20000000u /* state bit: engine takes the cached-shadow */
                                 /* (nanoframe/structure) blit path          */
#define ST_SONAR     0x200u    /* state bit: submerged enemy shown tinted    */
#define ST_RADARSEEN 0x300u    /* state bits: a radar or sonar contact, the
                                  minimap's dot test (0x466DC0)              */
#define UD_DIGGER    0x40000000u /* FBI mask bit30: clip below ground level  */
/* The per-unit composite's depth plane arrives as the packet's
   TAGPU_PK_U_DEPTHPLANE; its offsets (Object3do+0x10, GAFFrame+0x14) are in
   research/notes/exe-reverse-engineering.md. */
#include "tagpu_model3do.h"   /* O3_*, PRIM_*, P_*, N_*, F_*: the engine's model structures */

/* THE GATHER HAS NO UNIT CAP OF ITS OWN. A unit it leaves out is not merely
   undrawn, it is INVISIBLE -- tagpu_overlay.c wipes the engine's composite for
   every unit `tagpu_native_owns_unit` accepts, whether or not this gather
   included it. So its arrays are sized from the packet's own counts every
   frame (`grow_room`), and those counts are bounded by the packet's tables,
   which cover the design point (TAGPU_PK_DESIGN_SLOTS). An allocation that
   fails refuses the frame's unit hand-over rather than drawing some units. */
/* depth keys: ground rows encode as (feat?3:1) + rel*4 (rel = row − r0, up
   to the sweep's row count plus the ±256 px gather slack); the engine draws
   projectiles/explosions after every ground row and before the airborne sweep
   (terrain-depth.md 3), so per frame: fxKey = just above the last possible
   row, airKey above that, and the VS divides by a scale above airKey — no
   absolute constant survives a taller viewport */
#define ROW_SLACK 8               /* rows a gathered unit may sit past the sweep */

static int ptr_ok(const void* p) { return (size_t)p > 0x600000u && (size_t)p <= tagpu_user_top(); }

/* THE ENGINE'S CARGO MERGE, AS A SHIFT OF THE CARGO'S md. DISASSEMBLED:
   the blit's cargo loop calls 0x4B90A0(cargo, scratch, dx, dy, bias) with
   bias = hi(cargo.alt - parent.alt) (0x45968B..0x4596D8), and 0x4B90A0 lets
   a cargo pixel win where `dst <= src + bias` (0x4B913D..0x4B914D). Both
   planes hold model height plus a per-type base the rasteriser adds,
   0x32, or 0x7D with UnitDef+0x241 bit 30 (0x459A29..0x459A3C). So in the
   engine a cargo pixel sits `baseC - baseP + dAlt` height units above its
   parent's, and md counts height at 2/256 per unit. The z term md also
   carries has no counterpart in the merge; this matches the height part,
   which is all that separates a unit hanging under a transport from it. */
static int depth_base(const TAGPU_PK_UNIT* u)
{
    return (u->type_row != 0xFFFFu && (u->def_mask & UD_DIGGER)) ? 0x7D : 0x32;
}
/* the cargo's altitude over its parent's in whole units, the high word of the
   16.16 difference */
static int cargo_dalt(const TAGPU_PK_UNIT* parent, const TAGPU_PK_UNIT* c)
{
    return (int)(short)(((unsigned)c->pos[1] - (unsigned)parent->pos[1]) >> 16);
}
static float cargo_md_bias(const TAGPU_PK_UNIT* parent, const TAGPU_PK_UNIT* c)
{
    int dAlt = cargo_dalt(parent, c);
    return (float)(2 * (depth_base(c) - depth_base(parent) + dAlt)) / 256.0f;
}
static void pose_dump(const TAGPU_PACKET* pk, const TAGPU_PK_UNIT* u,
                      const TAGPU_PK_PIECE* pc, int nparts);

/* ---- sub-pixel motion, and why the table is file-static ----------------
   The engine keeps 16.16 fixed-point unit positions (the roster shorts are
   just their high words) and steps them once per SIM tick, while we present
   far more often than that. Keeping the last two samples per unit SLOT and
   interpolating between them is what makes an owned unit's body slide rather
   than step.

   The table is file-static because the unit pass is not its only reader: a
   marker drawn at native resolution — a crisp range circle centred on a
   walking unit — would step once per tick against a body that slides, and the
   step is plainly visible where the 1997 art's own blockiness hid it. So the
   read half is published as tagpu_native_unit_pos().

   ONLY THE UNIT PASS WRITES IT, and only for units it owns, so a unit the
   pass does not gather has no sample and every reader falls back to the raw
   16.16. Slot reuse (a dead unit's slot handed to a new one) is caught by the
   pass's distance snap, plus — for the accessor — a
   check that the stored sample still describes the unit being asked about. */
typedef struct { int x, z, y; int px, pz, py; unsigned tc, tp; } SPX;
/* one per unit-table slot the packet can carry, so no slot of the largest
   game this is built for goes without smoothing */
#define SPX_SLOTS TAGPU_PK_MAX_UNITS
typedef char spx_slots_design[(SPX_SLOTS >= TAGPU_PK_DESIGN_SLOTS) ? 1 : -1];
static SPX      s_spx[SPX_SLOTS];
static unsigned s_spxFrame;     /* the frame the pass last refreshed it in */

/* The read half. 1, and the three outputs filled, when slot `slot` carries a
   usable pair of samples for frame `fc`; 0 leaves them untouched, which is why
   every caller seeds them with the raw fixed-point position first. */
static int spx_sample(size_t slot, unsigned fc, float* fx, float* fz, float* fy)
{
    const SPX* e;
    unsigned dt, el;
    float dx, dz, dy, a;
    if (slot >= SPX_SLOTS) return 0;
    e = &s_spx[slot];
    if (e->tp == 0) return 0;
    dt = e->tc - e->tp;
    el = fc - e->tc;
    dx = (float)(e->x - e->px) / 65536.0f;
    dz = (float)(e->z - e->pz) / 65536.0f;
    dy = (float)(e->y - e->py) / 65536.0f;
    /* dt in [1,30]: a longer gap is a unit that stood still and started again,
       not a tick. el < dt: never extrapolate past the next expected sample.
       The distance bound is the slot-reuse snap — a teleport-sized "step" is a
       different unit in a recycled slot, and interpolating it would draw the
       marker somewhere between two unrelated places. */
    if (dt < 1 || dt > 30 || el >= dt ||
        dx * dx + dy * dy + dz * dz > 1024.0f) return 0;
    a = (float)el / (float)dt;
    *fx = (float)e->px / 65536.0f + dx * a;
    *fz = (float)e->pz / 65536.0f + dz * a;
    *fy = (float)e->py / 65536.0f + dy * a;
    return 1;
}

/* Grow one of the render thread's per-frame arrays to `need` elements. Grow
   only, doubling, and ONLY BETWEEN FRAMES' USES: every caller grows before it
   takes a pointer into the array, and the render thread is the only owner, so
   no pointer into the old block survives a realloc. 0 when the allocation
   failed; the array and its capacity are then unchanged. */
static int grow_room(void** p, unsigned* cap, unsigned need, size_t elem)
{
    void* q;
    unsigned want;
    if (tagpu_grow_stress()) {
        /* the lever: a fresh block every frame, exactly `need` long */
        free(*p); *p = NULL; *cap = 0;
        if (!need) return 1;
        if ((size_t)need > (size_t)-1 / elem) return 0;
        *p = malloc((size_t)need * elem);
        if (!*p) return 0;
        *cap = need;
        return 1;
    }
    if (need <= *cap) return 1;
    want = *cap ? *cap : 256;
    while (want < need) {
        if (want > 0x7FFFFFFFu / 2u) return 0;
        want *= 2;
    }
    if ((size_t)want > (size_t)-1 / elem) return 0;
    q = realloc(*p, (size_t)want * elem);
    if (!q) return 0;
    *p = q; *cap = want;
    return 1;
}

static void nlog(const char* s)
{
    tagpu_log(s);
}

/* units skipped because their object pointer moved between gather and emit
   (a death landed inside the frame); per 300-frame window, on the native: line */


/* READ FROM THE GAME THREAD (tagpu_native_owns_unit, via tagpu_markown.c's
   mark_selbox), written here on the render thread — volatile so the publishing
   store below cannot be hoisted above the state it publishes. */
static volatile int s_armed = -1;

static char   s_type[32] = "armcom";
static int    s_wrecks = 0;            /* "wrecks" token present            */
static int    s_ss     = 1;            /* 2x supersample (tagpu_settings_ss) */
static int    s_subpix = 1;            /* sub-pixel motion (tagpu_subpix.off)*/
static int    s_spxlog = 0;            /* anchor filmstrip (tagpu_spxlog.on) */
/* Nothing reads `prim+0x22`: the pose comes off the FIELDS, so the pose race
   cannot happen here (gpu-status.md §2.9). */
static int    s_nano   = 1;            /* build-state look (tagpu_nano.off)  */
#define TAGPU_SS_MAX 4                 /* the most we will supersample by */
static int    s_devres = 0;            /* the world at device res — OPT IN, tagpu_devres.on */
/* THE MAP EDGE (tagpu_mirror.on: lever, then the store's `edge`, then on).
   Read ONCE here and handed to every gather in the frame view, so terrain and
   features switch on the same frame: a mirrored ground under unmirrored trees,
   or the reverse, is a frame nobody drew on purpose. */
static int    s_mirror = -1;
static TAGPU_WORLDTGT s_wt;            /* the world target, published per frame */
static int    s_wtHave = 0;
/* whether this frame's world passes are actually scissored to the viewport
   (tagpu_native.h) */
static int s_scissorOn;
static float  s_zoom = 1.0f;
static TAGPU_PDVIEW s_pv;          /* the posed pass's view, filled once per
                                      frame and reused by the build-ghost pass */
static unsigned s_pvFrame = 0xFFFFFFFFu;   /* the frame that fill belongs to —
                                      never a real frame, so a ghost armed on
                                      the very first one cannot draw against a
                                      zeroed view */
/* THE FRAME'S FOG SOURCE, COPIED OUT OF ITS PACKET (inc/tagpu_fogsrc.h).
   The packet's lifetime ends at tagpu_packet_frame_end(), which render_vk.c
   calls before `tagpu_vk_frame`, and every Vulkan pass and the fog image's
   upload (tagpu_vk_fog.c) read the source there -- so they read this copy, the
   one the CPU gates below read too. Re-copied only when the packet's serial
   moves; grown, never shrunk, and bounded by the length the acquire checked
   (`stride * h` words inside the record). `s_fogHave` is 0 on a frame whose
   packet carries no source, and tagpu_native_fogsrc() then answers NULL.
   Render thread only. */
static uint32_t*    s_fogWords;
static size_t       s_fogWordsCap;
static TAGPU_FOGSRC s_fogSrc;
static int          s_fogHave, s_fogCopied;
/* presented frames whose gather slab was not inside the packet's tables'
   reach -- the reach bound's witness (tagpu_zoom.c) */
static unsigned s_fogOut = 0;
/* units inside a presented frame's gather slab that the packet carried
   outside its reach, and so without their pieces: not drawn
   (`nopieces=`, cumulative) */
static unsigned s_unitNoPieces = 0;
/* THIS FRAME'S SHARE OF THE THREE WITNESSES ABOVE, held until the frame is
   presented. They say what reached the screen wrong, and a gather is not a
   picture: all through the lane's bring-up, a swapchain rebuild or a skipped
   acquire, this pass gathers and nothing is presented. render_vk.c calls
   tagpu_native_presented with the frame number tagpu_vk_frame presented;
   only this frame's share is kept, keyed by the number it was gathered
   under, and the next frame's gather drops whatever was not presented. */
static unsigned s_pendFrame = 0xFFFFFFFFu;
static unsigned s_pendOut, s_pendNoPieces;
/* NOTHING WRITES THIS, AND THAT IS DELIBERATE.

   It means "every selection box this frame owed was actually emitted";
   `tagpu_markown.c`'s mark_selbox reads it through
   `tagpu_native_selbox_complete()` and suppresses the ENGINE's own box draw
   only when it is 1.

   OUR RECT (`selbox_emit`) IS DRAWN AND THIS STAYS 0 ON PURPOSE. The
   suppression exists so the engine's box and ours cannot both land on the
   screen. The engine's box lands only in its own reference surface -- the
   golden source `tacli shot` reads -- and nowhere a player sees, so there is
   no pair to prevent; suppressing it would only take the box out of the
   reference that our rect is measured against. The cost is the engine's own
   draw, four `DrawLine`s per selected unit on the game thread.

   The variable and its accessor are kept because markown still reads them:
   deleting the accessor means editing a patch whose job is unchanged, and a
   lane that wants the engine to stand down has its seam here. */
static volatile int s_selComplete = 0;

/* FOUR SHADERS, AND NONE OF THEM HAS A C REFERENCE. They are a BUILD INPUT,
   not dead code: `tools/spirv-gen.py` reads every one out of the PREPROCESSED
   translation unit. `FS` is the fragment stage of the posed program
   (`pose_unit` in its manifest: `tagpu_posedraw.c`'s vertex stage with this
   fragment stage, drawn by `tagpu_vk_unit.c`), and DVS/DFS are the resolve
   `tagpu_vk_world.c` draws with. `VS` is compiled by nothing: `tools/tascene`
   extracts VS and FS as the browser lab's unit program, and spirv-gen lists
   `tagpu_native::VS` in `NOT_PROGRAMS` for that reason. Deleting any of the
   four fails the build or the lab. The pragma below is paired and its `pop`
   is PROVED with a planted probe rather than read -- a `pop` inside a comment
   is text and not a directive. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-variable"
static const char* VS =
    "#version 330 core\n"
    "layout(location=0) in vec3 aPos;\n"     /* frame px, frame py, depth enc  */
    "layout(location=1) in vec2 aUV;\n"
    "layout(location=2) in vec2 aFC;\n"      /* flat idx/255, tex ck/255       */
    "layout(location=3) in float aShade;\n"  /* LUT row / 31                   */
    "layout(location=4) in vec2 aWorld;\n"   /* world x, projected world z     */
    "layout(location=5) in float aVY;\n"     /* posed model height, elev units */
    "layout(location=6) in vec3 aNrm;\n"     /* posed face normal, map space   */
    "uniform vec2 uGame;\n"                  /* game_width, game_height        */
    "uniform vec2 uOffset;\n"                /* shadow pass shift, px          */
    "uniform float uZoom;\n"                 /* view zoom about uZoomC         */
    "uniform vec2 uZoomC;\n"                 /* zoom centre, game px           */
    "uniform float uDepthScale;\n"           /* > every key in use this frame  */
    "uniform int uPass;\n"                   /* FS's: TAGPU_GLSL_PASS_*        */
    /* `uCast` is the block's, as FS declares it: a name is a default uniform
       in one stage and a block member in the other in no program that links */
    TAGPU_GLSL_UNIT_BLOCK
    "out vec2 vUV; flat out vec2 vFC; out float vShade; flat out vec4 vShQ; out vec2 vWorld;\n"
    "out float vEnc; out float vVY; flat out vec3 vNrm; out vec3 vShW;\n"
    "flat out vec4 vLine; flat out int vLineOn;\n"
    "out vec2 vQH; flat out vec2 vQAB; flat out vec4 vQR;\n"
    "void main(){\n"
    "  vLine = vec4(0.0); vLineOn = 0;\n"
    /* the lab's geometry carries no quad frame: every face keeps aUV */
    "  vQH = vec2(0.0); vQAB = vec2(1.0); vQR = vec4(-1.0);\n"
    "  vec2 p = (aPos.xy + uOffset - uZoomC) * uZoom + uZoomC;\n"
    "  float enc = aPos.z;\n"
    "  gl_Position = vec4(p.x/uGame.x*2.0-1.0, p.y/uGame.y*2.0-1.0,\n"
    "                     clamp(1.0 - enc/uDepthScale, 0.0, 1.0), 1.0);\n"
    "  vUV = aUV; vFC = aFC; vShade = aShade; vShQ = vec4(aShade); vWorld = aWorld; vEnc = aPos.z;\n"
    /* the engine's integer height, as tagpu_posedraw.c's VS gives it */
    "  vVY = floor(aVY); vNrm = aNrm;\n"
    /* Classic++ shadows: the vertex's SHADOW-SPACE point, derived here rather
       than carried (renderers.md 2.11): real z = projected z + (altitude +
       height)/2, the height the ground plus the throw plus the model height
       scaled by the length rule. The same expression tagpu_posedraw.c's
       vertex stage evaluates, and its shadow depth pass projects, so a unit's
       own shadow lookup lands on its own caster (self-shadowing, unit on
       unit). */
    "  vShW = vec3(aWorld.x, uCast.y + uCast.z * aVY, aWorld.y + (uCast.x + aVY) * 0.5);\n"
    "}\n";
static const char* FS =
    "#version 330 core\n"
    "in vec2 vUV; flat in vec2 vFC; in float vShade; flat in vec4 vShQ; in vec2 vWorld;\n"
    "in float vEnc; in float vVY; flat in vec3 vNrm; in vec3 vShW;\n"
    "flat in vec4 vLine; flat in int vLineOn;\n"
    "in vec2 vQH; flat in vec2 vQAB; flat in vec4 vQR;\n"
    "out vec4 frag;\n"
    "uniform sampler2D uPal;\n"              /* 256x1 RGBA, the engine's table */
    "uniform sampler2D uAtlasRGB;\n"         /* Classic++: the atlas's restored twin, mipped */
    "uniform int uRestored;\n"               /* 1 = sample it where its alpha says so */
    TAGPU_GLSL_SCAF_UNIFORMS                  /* scene scaffold, R8, viewport   */
    TAGPU_GLSL_FOG_SOURCE
    /* which of a unit's draws this is, TAGPU_GLSL_PASS_*: the default block is
       the frame's for one draw kind, and the unit's own numbers are `Unit`'s,
       the same block whatever the kind (tagpu_glsl.h) */
    "uniform int uPass;\n"
    TAGPU_GLSL_UNIT_BLOCK
    TAGPU_GLSL_FOG_FN
    TAGPU_GLSL_LIGHT_UNIFORMS
    TAGPU_GLSL_SHADOW_UNIFORMS
    /* the base atlas: the unit atlas expanded through the engine's table,
       alpha 0 at the frame's key (tagpu_vk_unit.c) */
    "uniform sampler2D uBase;\n"
    /* the face-shade multiplier by SHD row in row 0, the shade table under
       it (tagpu_render3do.h `tagpu_r3d_shade_k`) */
    "uniform sampler2D uShadeK;\n"
    /* game w, h and target w, h: the grid the line test runs on, read only
       when `vLineOn` is 1 (tagpu_posedraw.c WVS) */
    "uniform ivec4 uGrid;\n"
    /* the height test's (TAGPU_HEIGHT_DEPTH below): the depth scale the vertex
       stages divide a key by, and how far across its row a wire pixel can
       stand from its segment, in target pixels (tagpu_vk_unit.c `record`,
       RS_WIRE) */
    "uniform float uDepthScale;\n"
    "uniform float uHideR;\n"
    TAGPU_GLSL_LIGHT_FN
    TAGPU_GLSL_LINE_FN
    TAGPU_GLSL_ROWS_FN
    /* THE INVERSE OF A TEXTURED QUAD'S BILINEAR MAP, in the frame
       tagpu_posebake.c `quad_frame` builds, whose corners are (0,0) (1,0)
       (a,b) (0,1): the (s,t) whose bilinear point is h. With g = (a-1, b-1)
       that point is (s + s t gx, t + s t gy), so t solves
       gx t^2 + (1 + hx gy - hy gx) t - hy = 0. The quadratic's slope at a
       root is the map's Jacobian there, so the root on the face is the one
       with the positive square root, and a convex quad (all the bake hands
       over) has no other; written as 2 hy / (k1 + sqrt(D)) it stays finite
       as gx goes to 0 and is exactly hy on a parallelogram. The caller clamps
       it to the face. */
    "vec2 taQuadST(vec2 h, vec2 ab){\n"
    "  vec2 g = ab - 1.0;\n"
    "  float k1 = 1.0 + h.x * g.y - h.y * g.x;\n"
    "  float D = max(k1 * k1 + 4.0 * g.x * h.y, 0.0);\n"
    "  float qt = 2.0 * h.y / max(k1 + sqrt(D), 1e-6);\n"
    "  return vec2(h.x / max(1.0 + g.x * qt, 1e-6), qt);\n"
    "}\n"
    "void main(){\n"
    /* the shadow point's screen derivatives FIRST, while every fragment of
       the quad is still running -- the discards below end that (tagpu_glsl.h) */
    "  vec3 taSx = dFdx(vShW), taSy = dFdy(vShW);\n"
    /* THE ENGINE'S HIDDEN-LINE TEST, in the wire's three stencil draws alone
       (tagpu_native::WFS, the variant tools/spirv-gen.py compiles with this
       defined; tagpu_vk_unit.c `build_nano_pipelines`). 0x4C0A90 draws a wire
       pixel where the depth plane's byte is not above the edge's, and both
       are whole heights: the plane's floor(lerp(floor(y))), the highest of
       the model at the pixel (tagpu_vk_unit.c, bit 0x04), and the edge's its
       two ends' whole heights interpolated to the row and floored. So the key
       written here is the unit's md with the height replaced by that whole height -- md
       is 2.5 y + py over 256, and py, the pixel's own game row less the
       anchor's, is the same number for every draw at one pixel, so two draws
       compare on the whole heights alone. The wire stands half a step up: a
       tie is the wire's, as `plane <= edge` makes it, and the hiding model
       needs a whole step more, which a py that differs in the last float bits
       cannot carry it across.

       ONE GAME PIXEL, ONE ANSWER. The engine decides a whole game pixel at
       once; so does this: every sample of one game pixel's ss x ss block
       takes the pixel's row centre for the wire and its block centre for the
       face, through the line grid (`taLinePx`, the same map the row walk's
       test takes, whatever the target's scale). The wire's height is its
       ends' whole heights mixed at the row centre's place between the ends'
       exact posed rows (vQR.y, vQR.z; tagpu_posedraw.c WVS), as 0x4C0820
       steps the edge's height down its rows.

       A FACE IS LOWERED BY ITS SLOPE ACROSS THE ROW over uHideR, so that it
       does not hide its own edge. The engine's span starts at its edge's own
       walk with that edge's height; here the face is taken at the block
       centre, which stands off the exact segment across its row by as much as
       tools/line-band-check.py claim 5 measures, and uHideR is that distance
       for every edge steeper than one game pixel across a row. A face level
       across the screen -- the ground, a wall facing the viewer -- is lowered
       by nothing. Every value on the way to the key is `precise`, so the
       mark and the draw, two pipelines over one module, write one key and the
       draw's LEQUAL finds it. */
    "#ifdef TAGPU_HEIGHT_DEPTH\n"
    "  {\n"
    "    int hs = max(uGrid.x >> 16, 1);\n"
    "    ivec2 hg = taLinePx(gl_FragCoord.xy, uGrid) / hs;\n"
    "    precise vec2 hc = vec2(hg) + 0.5;\n"
    "    precise float hW;\n"
    "    if (uPass == " TAGPU_GLSL_STR(TAGPU_GLSL_PASS_WIRE) ") {\n"
    "      precise float hd = vQR.z - vQR.y;\n"
    "      precise float ht = abs(hd) > 1e-6 ? clamp((hc.y - vQR.y) / hd, 0.0, 1.0) : 0.0;\n"
    "      hW = floor(mix(vQAB.x, vQAB.y, ht)) + 0.5;\n"
    "    } else {\n"
    /* the block centre in target pixels, from the line grid's own scale */
    "      vec2 hk = vec2(uGrid.zw) / vec2(uGrid.x & 65535, uGrid.y) * float(hs);\n"
    "      vec2 ho = hc * hk - gl_FragCoord.xy;\n"
    "      float hx = dFdx(vVY), hy = dFdy(vVY);\n"
    "      hW = floor(vVY + hx * ho.x + hy * ho.y - abs(hx) * uHideR);\n"
    "    }\n"
    "    precise vec2 hq = (hc - uZoomCF) / uZoomF + uZoomCF;\n"
    "    precise float hEnc = uEnc + " TAGPU_GLSL_STR(TAGPU_GLSL_WIRE_NEAR) " +\n"
    "                 clamp((2.5 * hW + hq.y - uAnchor.y) / 256.0 + uMdBias, -1.8, 1.8);\n"
    /* gl_FragDepth is the WINDOW's depth, past the viewport transform the
       vertex stages' z goes through: the unit pass's viewport is
       [0.5, 1] (tagpu_vk_unit.c `record_stage`) and WebGL's (z + 1) / 2 is
       the same map, so the key written here compares with every other
       draw's in the shared buffer as the vertex stages' would */
    "    gl_FragDepth = 0.5 + 0.5 * clamp(1.0 - hEnc / uDepthScale, 0.0, 1.0);\n"
    "  }\n"
    "#endif\n"
    /* WHAT A DRAW KIND CHANGES OF THE UNIT'S OWN NUMBERS, in one place.

       THE HARD SHADOW paints `vec4(0, 0, 0, 0.5)` -- premultiplied black at
       half alpha, which against `ONE, ONE_MINUS_SRC_ALPHA` is `dst * 0.5` --
       and returns before the shade, the build-state recolour and the light.
       A completed unit's silhouette is erased below the water line and by the
       digger's clip exactly as its body is. A STRUCTURE'S SLANT IS BLITTED AS
       BUILT: 0x459319 and 0x4595E9 go straight from 0x45A790 to the blit, and
       the waterline erase 0x4BA1B0 belongs to the completed branch and the
       digger's inline branch only, so the slant takes neither threshold (a
       Kbot lab's shadow stays below the waterline).

       THE NANOFRAME WIRE is not re-classified by the recolour it traces, is
       never erased at the waterline (it is tinted there, as the unit's own
       are) and is opaque; the two thresholds stay the unit's. */
    "  bool hard = uPass == " TAGPU_GLSL_STR(TAGPU_GLSL_PASS_SHADOW) ";\n"
    "  bool wire = uPass == " TAGPU_GLSL_STR(TAGPU_GLSL_PASS_WIRE) ";\n"
    "  bool slant = hard && uSlant == 1;\n"
    "  float waterT = slant ? -1e9 : uWaterT;\n"
    "  float digT = slant ? -1e9 : uDigT;\n"
    "  float alpha = wire ? 1.0 : uAlpha;\n"
    /* THE TEXEL: a textured quad the bake gave a frame (vQR.x >= 0) is
       mapped per pixel through taQuadST, as the engine's own rasteriser
       spans the whole quad rather than two triangles; every other textured
       face keeps the uv interpolated across its triangle. (s,t) is clamped
       to the face, so the sample stays inside the frame's rect, whose border
       repeats the frame's edge (tagpu_gaf.c): no rounding past u1 or v1
       reaches a neighbour.
       Classic++: the twin is mipmapped, so it is read with explicit
       gradients, and the derivatives they come from are taken HERE, before
       any discard, while every fragment of the quad is still running (the
       base atlas has no mips and does not care). A mapped quad's gradient is
       d(s,t) = J^-1 dh: the inverse of the bilinear map's Jacobian at THIS
       fragment's clamped (s,t), times the screen derivatives of the frame
       point h. h is affine across the face, so its derivatives are exact on
       every lane of the 2x2 quad, and the Jacobian 1 + s(b-1) + t(a-1) is
       evaluated inside the face, where a convex quad keeps it above the
       bake's 1/64 margin. So the gradient is finite for every covered
       fragment and never comes from a helper lane past the face's edge,
       whose extrapolated h can land where the positive root is the other
       one. The twin reads zero for a flat face, and zero when the switch is
       off. The hole is the base's alpha, 0 exactly where the frame's index
       is its key (NEAREST, the texel the index was): it is what keeps a
       keyed texel out of the depth buffer, where the twin's own alpha 0 at a
       key would not. */
    "  vec2 hX = dFdx(vQH), hY = dFdy(vQH);\n"
    "  vec2 uv = vUV, uvX = dFdx(vUV), uvY = dFdy(vUV);\n"
    /* the unit shade's row (see tagpu_posedraw.c, and the engine's quad rasteriser it follows):
       a face with a frame blends its four corners' rows over the frame, any
       other keeps its triangle's interpolated one */
    "  float shd = vShade;\n"
    "  if (vQR.x >= 0.0) {\n"
    "    vec2 st = clamp(taQuadST(vQH, vQAB), 0.0, 1.0);\n"
    "    shd = mix(mix(vShQ.x, vShQ.y, st.x), mix(vShQ.w, vShQ.z, st.x), st.y);\n"
    "    vec2 g = vQAB - 1.0, span = vQR.zw - vQR.xy;\n"
    "    float jd = 1.0 + st.x * g.y + st.y * g.x;\n"
    "    mat2 Ji = mat2(1.0 + st.x * g.y, -st.y * g.y,\n"
    "                   -st.x * g.x, 1.0 + st.y * g.x) / jd;\n"
    "    uv = vQR.xy + span * st;\n"
    "    uvX = span * (Ji * hX); uvY = span * (Ji * hY);\n"
    "  }\n"
    "  vec4 t = vec4(0.0);\n"
    "  vec3 base = vec3(0.0);\n"
    "  if (vUV.x >= 0.0) {\n"
    "    vec4 b = texture(uBase, uv);\n"
    "    if (uRestored == 1) t = textureGrad(uAtlasRGB, uv, uvX, uvY);\n"
    "    if (b.a < 0.5 && uPass != " TAGPU_GLSL_STR(TAGPU_GLSL_PASS_ABOVE) ") discard;\n"
    "    base = b.rgb;\n"
    "  } else if (!wire && vFC.y < -0.5 && vFC.y > -2.5) {\n"
    /* A FLAT FACE ON THE KEY IS A HOLE, as a key texel is. The composite's
       allocators clear it to 1 and mark 1 its key (0x437B50 at
       0x437BB4..0x437BC7, 0x437BE0 at 0x437C5B..0x437C70); a flat face's span
       writes its index with no colour test (0x4C06E0, 0x4C0B10), and the blit
       and the build recolour 0x458D30 skip the key. The index is the face's
       own where the plain rasteriser draws it (vFC.y -2: an unlit unit, a
       finished unit's live dont-cache piece in the keyed scratch), else the
       shade table's at its row: the stock PALETTE.SHD maps colour 1 to 1 on
       rows 13..17 alone, so an Escalation `cover` piece in colour 1 is unseen
       on a finished structure and shows in a nanoframe's shaded bake. The
       image's row 1 + c is that table (tagpu_render3do.h). A live piece
       painted straight onto the frame (vFC.y -3, path A) meets no key and is
       not tested. */
    "    int fc = int(vFC.x * 255.0 + 0.5);\n"
    "    float ei = vFC.y < -1.5 ? float(fc)\n"
    "             : texelFetch(uShadeK, ivec2(min(int(floor(shd * 31.0 + 0.001)), 31), 1 + fc), 0).r;\n"
    "    if (ei == 1.0 && uPass != " TAGPU_GLSL_STR(TAGPU_GLSL_PASS_ABOVE) ") discard;\n"
    "  }\n"
    /* A NANOFRAME'S WHOLE MODEL, for the stencil alone (colour writes are
       off in every pipeline that draws this kind, tagpu_vk_unit.c
       `build_nano_pipelines`): every pixel the engine's composite holds --
       the full textured bake, whatever the build has reached, so no build
       recolour and no erase -- and none of its key texels, which the
       discard above has just taken out, as 0x4B9D70 skips them. */
    "  if (uPass == " TAGPU_GLSL_STR(TAGPU_GLSL_PASS_MASK) ") { frag = vec4(0.0); return; }\n"
    /* A LINE (the nanoframe wire): the band WVS drew keeps only the game
       pixels the polygon edge walk lights between its two ends, one a row,
       each its whole ss x ss block (tagpu_glsl.h `TAGPU_GLSL_ROWS_FN`) */
    "  if (vLineOn == 1 &&\n"
    "      !taRowKeeps(gl_FragCoord.xy, vLine, uGrid))\n"
    "    discard;\n"
    /* scaffold occlusion: nearer stamped rows hide this fragment (one copy
       of the rule, shared with the effects shader: tagpu_glsl.h) */
    TAGPU_GLSL_SCAF_TEST
    /* fog before the shadow return, or a hidden unit keeps its shadow */
    TAGPU_GLSL_FOG_DISCARD
    /* waterline / digger clipping (shadows-cloak.md §3 depth-bias rules):
       the engine erases or tints composite pixels whose depth (= vertex
       height + bias) is at or below the water line; shadows are always
       erased there, except a digger's: its inline branch (0x4594D8) clips
       the shadow at 0x7D alone, so `digT` set says the waterline is not
       tested. Our per-fragment height is the engine's integer one,
       floor(lerp(floor(y))) (tagpu_posedraw.c's VS says why). */
    "  if (floor(vVY) <= digT) discard;\n"
    "  if (hard) { if (digT < -1.0e8 && floor(vVY) <= waterT) discard;\n"
    "              frag = vec4(0.0, 0.0, 0.0, 0.5); return; }\n"
    /* ABOVE: only the fragments the recolour below erases as ABOVE the band
       (uNanoC.x, stages A to C), keyed texels included, for the stencil
       (tagpu_vk_unit.c `build_nano_pipelines`, bit 0x08) */
    "  if (uPass == " TAGPU_GLSL_STR(TAGPU_GLSL_PASS_ABOVE) ") {\n"
    "    if (uNanoOn == 1 && floor(vVY) + 50.0 >= uNanoT && uNanoC.x < -1.5) { frag = vec4(0.0); return; }\n"
    "    discard;\n"
    "  }\n"
    /* build-state (nanoframe) recolour, engine 0x458D30 semantics
       (build-state.md): classify the fragment by its composite DEPTH byte —
       the model height plus 0x32 — against the threshold that sweeps with the
       build (a Digger's plane is on 0x7D, so its threshold arrives moved onto
       0x32: tagpu_nanostage.h `tagpu_nanostage_on_base`), then erase it, keep the texture, or paint one of the two animated
       blues. An ERASED fragment is DISCARDED: it writes no depth, because
       ours is the world target's one shared depth buffer, and an erased
       fragment that wrote one would be an invisible occluder for everything
       drawn after it -- at p >= 201, the first fifth of every build, very
       nearly the whole model; the cargo on a factory's pad sorts against
       its far wall by md alone, and the nanolathe spray and later-indexed
       units would be culled the same way. What the engine still owes the
       erased model -- its pixels punched out of the slant shadow, its
       heights hiding the wire's back edges, since 0x458D30 never writes the
       depth plane, and the surfaces it covers, since the bake kept only the
       nearest -- is given back through the stencil, per unit, by the MASK
       and ABOVE draws (tagpu_vk_unit.c `build_nano_pipelines`). */
    /* a flat face's colour is an index, and so is a nanoframe band's */
    "  float idx = vFC.x;\n"
    "  bool band = false;\n"
    "  if (uNanoOn == 1 && !wire) {\n"
    "    float nd = floor(vVY) + 50.0;\n"
    "    float nc = (nd < uNanoT - 4.0) ? uNanoC.z\n"
    "             : (nd < uNanoT)       ? uNanoC.y : uNanoC.x;\n"
    "    if (nc < -1.5) discard;\n"
    "    if (nc > -0.5) { idx = nc; band = true; }\n"
    "  }\n"
    /* THE COLOUR, both presets: the restored texel where the lazy restore
       has painted it (alpha 1 -- tagpu_gaf.h; the twin sampled trilinear with
       its mips, the lab's LAB_UNIT_FS uUndither branch), the base atlas's for a
       texel not yet restored (and for every texel under Classic, whose
       `uRestored` is 0), the palette's for a flat face or a nanoframe band --
       whose colour is an index and not a texel. Then the face shade: the SHD
       row the vertex stage chose, as a multiplier (uShadeK), clamped to 1 --
       and not on a nanoframe band, which the engine paints over the shaded
       index. Then taLambert of the LEVEL normal: `uLambert` is published as 0
       (inc/tagpu_posedraw.h), so `vNrm` is never used and a unit has no slope
       shading in the game (tagpu_glsl.h on what the level normal leaves).
       Then the grey band as the RGB rule (renderers.md 2.6). The twin is divided
       by its alpha: a keyed texel is (0, 0, 0, 0), so a bilinear sample beside
       one is premultiplied by its coverage and would draw a dark ring where
       the lab's shader (which takes t.rgb as is) does. */
    "  vec3 rgb = (t.a > 0.5 && !band) ? t.rgb / t.a\n"
    "      : (band || vUV.x < 0.0) ? texelFetch(uPal, ivec2(int(idx*255.0+0.5), 0), 0).rgb : base;\n"
    "  if (!band)\n"
    "    rgb = min(rgb * texelFetch(uShadeK, ivec2(min(int(floor(shd * 31.0 + 0.001)), 31), 0), 0).r, vec3(1.0));\n"
    "  rgb *= taLambert(uLambert == 1 ? vNrm : vec3(0.0, 1.0, 0.0), vShW, taSx, taSy);\n"
    TAGPU_GLSL_FOG_GREY_RGB("rgb")
    /* engine water table (prog+0xD0): r/2, g/2, b/2+0x32 */
    "  if (floor(vVY) <= waterT) {\n"
    "    if (uWaterMode == 1 && !wire) discard;\n"
    "    rgb = rgb * 0.5 + vec3(0.0, 0.0, 50.0/255.0);\n"
    "  }\n"
    /* the world target is PREMULTIPLIED: additive content (effects flashes)
       can then ride the same composite as (rgb, alpha 0) */
    "  frag = vec4(rgb * alpha, alpha);\n"
    "}\n";

/* the resolve: the supersampled world target onto the frame
   (tagpu_vk_world.c), same orientation, LINEAR sampler -- at ss = 2 and k = 1
   each destination centre is a 2x2 block's corner, so the tap is the exact
   2:1 box filter; fractional edge alpha is the AA */
static const char* DVS =
    "#version 330 core\n"
    "layout(location=0) in vec2 p;\n"
    "out vec2 uv;\n"
    "void main(){ uv = p;\n"
    "  gl_Position = vec4(p.x*2.0-1.0, p.y*2.0-1.0, 0.0, 1.0); }\n";
static const char* DFS =
    "#version 330 core\n"
    "in vec2 uv; out vec4 frag; uniform sampler2D uTex;\n"
    "void main(){ frag = texture(uTex, uv); }\n";
/* ...and the same resolve with the engine's Gamma applied, ONCE, to the
   finished world image -- the world's every colour source is the engine's
   unscaled table (tagpu_pal.h). tagpu_vk_world.c draws this one only when the
   factor is not 1.0, so at the stock Gamma the world is DFS's, bit for bit.
   `uGam` is the engine's own curve, 256 x 1: texel e holds
   min(255, trunc(e x factor)) / 255, which is what 0x4BA200 hands DirectDraw
   for a palette entry of e -- built in double on the CPU because the engine
   truncates an exact x87 product, and a float product here can land on the
   integer above it. A level between two (the box filter's average at an edge)
   takes the line between their two outputs. The target is PREMULTIPLIED, so
   the curve is applied to the colour and the coverage put back; a texel with
   no coverage is additive light (the effects' flashes) and takes the curve as
   it is. */
static const char* GFS =
    "#version 330 core\n"
    "in vec2 uv; out vec4 frag; uniform sampler2D uTex; uniform sampler2D uGam;\n"
    "float gam(float x){\n"
    "  float v = clamp(x, 0.0, 1.0) * 255.0;\n"
    "  int i = int(floor(v)); int j = min(i + 1, 255);\n"
    "  return mix(texelFetch(uGam, ivec2(i, 0), 0).r, texelFetch(uGam, ivec2(j, 0), 0).r, v - float(i));\n"
    "}\n"
    "void main(){\n"
    "  vec4 c = texture(uTex, uv);\n"
    "  vec3 rgb = c.a > 0.0 ? c.rgb / c.a : c.rgb;\n"
    "  rgb = vec3(gam(rgb.r), gam(rgb.g), gam(rgb.b));\n"
    "  frag = vec4(c.a > 0.0 ? rgb * c.a : rgb, c.a);\n"
    "}\n";
/* ...and the Gamma on a frame with NO world target, where the world passes
   have drawn straight into the frame and there is no image to sample. The
   factor is applied by the BLEND, which is the one stage that reads the frame:
   this stage supplies the 1.0 the blend multiplies the frame by
   (tagpu_vk_world.c, `tagpu_vk_world_record_direct`). */
static const char* KFS =
    "#version 330 core\n"
    "out vec4 frag;\n"
    "void main(){ frag = vec4(1.0); }\n";
#pragma GCC diagnostic pop

static int name_ieq(const char* a, const char* b)
{
    int i;
    for (i = 0; i < 31 && a[i] && b[i]; i++) {
        char ca = a[i], cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca += 32;
        if (cb >= 'A' && cb <= 'Z') cb += 32;
        if (ca != cb) return 0;
    }
    return a[i] == 0 || a[i] <= ' ';
}

static int type_match(const char* def)
{
    if (name_ieq("all", s_type)) return 1;
    return name_ieq(def + 0x00, s_type) || name_ieq(def + 0x20, s_type) ||
           name_ieq(def + 0x80, s_type);
}

/* Is this unit natively owned RIGHT NOW? (armed + type)

   UNDER-CONSTRUCTION UNITS ARE OURS TOO, and that is not a detail: everything
   the engine still draws inside the viewport lands at the UNZOOMED projection,
   because the composite scales OUR fragments and passes its frame through 1:1.
   A nanoframe left on the composite path therefore sits at its 1x pixels while
   the world moves under it — it slides away from the factory or the commander
   building it the moment the zoom is not 1. (On a Vulkan launch the engine
   paints no unit at all: tagpu_owndraw.c.) */
/* Is this unit's ModelId one model_root() will resolve? The bound is
   UNITINFOCount, the count 0x42DBCA itself loops to. Factored out so
   `tagpu_native_owns_unit` and `model_root` cannot drift apart about it —
   they are two halves of one answer — and side-effect free, because
   model_root's BADMODELID counter is a render-thread diagnostic and
   owns_unit is called from the game thread. */
static int model_id_ok(const char* ta, const char* u, unsigned* out_mid)
{
    unsigned mid = 0, n;
    int ok = 0;
    if (ptr_ok(ta) && ptr_ok(u)) {
        mid = *(const unsigned short*)(u + U_MODELID);
        n   = *(const unsigned*)(ta + OFF_UDEFCOUNT);
        ok  = (mid != 0 && n != 0 && n <= 0x10000u && mid < n);
    }
    if (out_mid) *out_mid = mid;
    return ok;
}

int tagpu_native_owns_unit(const char* u)
{
    if (s_armed != 1) return 0;
    const char* def = *(const char* const*)(u + U_TYPE);
    if (!ptr_ok(def)) return 0;
    if (!type_match(def)) return 0;
    /* A UNIT WHOSE MODEL WE CANNOT RESOLVE IS NOT OURS — ALL of it stays the
       engine's. This predicate is the one place that decision is made: the
       gather skips what it refuses, tagpu_overlay.c leaves the engine's
       composite unwiped, tagpu_mark.c leaves the bar on the engine's anchor,
       and tagpu_markown.c leaves the engine's own selection rect alone. Get it
       wrong in one direction and a unit is drawn twice; wrong in the other and
       it is INVISIBLE, or it keeps its sprite and silently loses its
       selection box for ever.

       0x46A530 has NO ModelId test: its only early-out is the SelBoxes flag at
       0x46A544, and it indexes MODEL_PTRS[ModelId] at 0x46A56B and bounds it
       through 0x4CB650 unconditionally [BINARY-VERIFIED 2026-09-10]. So the
       engine DOES draw a box for a unit we cannot bound, and suppressing it
       while our own loop skips the unit leaves that unit unmarked every frame.
       A unit with no model is owed the engine's box, not nothing. */
    {
        const char* ta = *(const char* const*)TA_MAINPP;
        if (!model_id_ok(ta, u, NULL)) return 0;
    }
    /* A UNIT UNDER CONSTRUCTION IS OWNED LIKE ANY OTHER, unconditionally, and
       whatever `tagpu_nano.off` says: the engine paints no unit on a Vulkan
       launch (tagpu_owndraw.c), so a nanoframe declined here would draw nothing
       but its health bar. `tagpu_nano.off` means "draw it UNSTAGED", a
       finished-looking unit, rather than "hand it to nobody". */
    return 1;
}

/* THE UNIT'S MODEL TEMPLATE, BOUNDS-CHECKED — and the bound is the whole
   safety argument, deliberately, because a readability PROBE would not be one.

   `main+0x14377` is the array of Model3DONode* the engine indexes with the
   unit record's ModelId, and `UNITINFOCount` at `main+0x1438F` is its LENGTH,
   not merely a related number. [BINARY-VERIFIED 2026-09-09]: the count is set
   first and the table allocated as `count * 4` bytes at 0x42D68A/0x42D693; the
   load loop then runs `i = 1 .. count-1` and writes EVERY slot (0x42D7A2), so
   no slot in range is left holding the allocator's garbage ONCE THE LOAD HAS
   FINISHED -- 0x4D83B0 does not zero, and the count at main+0x1438F and the
   table pointer at 0x42D6AA are both live before that loop runs, so a pass
   reading during the load itself can see an uninitialised slot. That window is
   not closed by this bound; it is empty for a different reason, which is that
   no unit record exists to name a ModelId until the load is over; and the
   loop 0x42DBCA runs the same range, freeing each slot and nulling it
   (0x42DC15) before freeing the table and nulling the pointer (0x42DCB6 /
   0x42DCD8). The unit defs at `main+0x1439B` run alongside at stride 0x249,
   which is why one count serves both. Slot 0 is the "no model" entry the
   engine neither fills nor frees, and this file's dead-unit test already reads
   ModelId == 0 that way.

   So `1 <= mid < count` is not a heuristic: it is the exact set of slots the
   engine writes, and every one of them holds NULL or a template of the level
   that is loaded.

   NOTHING BOUNDS THE u16 IN THE UNIT RECORD, and it is read from a Mode B
   object (thread-safe-destruction.md §2): the unit array is a fixed array the
   engine recycles in place and never returns to the heap, so a slot that died
   between this frame's gather and this read is mapped but holds another unit's
   values — or, mid-rewrite, a torn one. That contract says a stale read is at
   worst a wrong frame, and it holds only if every value taken from such an
   object is validated AS DATA before it is used. Unbounded, an index into a
   bounded table addresses arbitrary memory, and the pointer read from there
   passes a range test about as often as not, so the caller would then walk
   bytes that are not a model at all.

   Bounded, the worst case is back inside the Mode B contract by construction
   rather than by luck: a stale index costs one frame of another type's AABB
   and can never fault. A live template has an internally consistent tree,
   which is why the walks over one need no per-node probing.

   THE ONE THING THIS RESTS ON that it does not itself establish: the templates
   must still be alive while we read them. They are freed by 0x42DB90 in the
   level-teardown cascade, and the render thread is held out of that window by
   tagpu_reclaim's teardown wrap — whose wait has a 1 s timeout, after which
   the cascade proceeds with a render pass still running. That hole is
   recorded in thread-safe-destruction.md §6a as an open item, and is the
   reason this function is not the last word on the subject. */
static unsigned s_badModelId;          /* refused here, reported with the frame */

/* THE MODEL ID ARRIVES BOUNDED. The
   publisher drops a unit's `model_id` unless it is inside UNITINFOCount, so
   what reaches here is already a slot the engine writes; the count is carried
   beside it and re-checked, because this is the one place an index becomes an
   address. The table itself, and the templates in it, are freed by the level
   teardown (0x42DBCA/0x42DCB6) and held out of that window by tagpu_reclaim's
   teardown wrap — the fence. */
static const char* model_root(const TAGPU_PACKET* pk, unsigned mid)
{
    /* THE TABLE'S BASE IS READ LIVE, EVERY CALL, and that is the point: the
       level teardown frees it at 0x42DCCB and NULLS main+0x14377 at 0x42DCD8,
       so the null is what refuses this walk once the cascade has run. A copy
       taken at publish time and held for a frame reads straight past it.
       The bound on `mid` is the packet's — the publisher dropped anything
       outside UNITINFOCount — and the LIFETIME is tagpu_reclaim's teardown
       wrap. */
    const char* ta = *(const char* const*)TA_MAINPP;
    const char* mptrs;
    unsigned n = pk->udef_count;
    if (!ptr_ok(ta)) return NULL;
    mptrs = *(const char* const*)(ta + OFF_MODELPTRS);
    if (!(mid && n && n <= 0x10000u && mid < n)) {
        if (mid) s_badModelId++;       /* 0 is "no model", not a refusal */
        return NULL;
    }
    if (!ptr_ok(mptrs)) return NULL;
    return *(const char* const*)(mptrs + (size_t)mid * 4);   /* in bounds */
}

/* The arena-full DEGRADATION. There is no fallback renderer (gpu-posing.md
   §4, "the refusal ledger"), so a unit past the frame's pose arena is not
   dropped: it is drawn AT REST for that frame — right geometry, material,
   position, fog, shadow and depth; only the animation frozen — from the one
   shared identity block below. Stock content never reaches it. No heartbeat
   field counts it, nor the pieces the pose walk cannot place (left at rest
   inside a unit that is otherwise posed). */
/* The block the arena-full degradation hands out: TAGPU_PBMAXPIECE identity
   matrices, every piece visible, shaded and casting. Filled ONCE and never
   written again, which is what makes it safe to hand the same pointer to
   every unit that takes it in a frame — and what makes the degradation
   allocation-free, so it cannot itself run out and need a degradation.
   `pvis` is 3 (visible AND cached) because that is what the overwhelming
   majority of pieces read, and because the only range that consults it for
   anything but visibility is the structure slant, whose casters do not
   animate in the first place. */
static float         s_poseRestPose[TAGPU_PBMAXPIECE * 12];
static unsigned char s_poseRestShaded[TAGPU_PBMAXPIECE];
static unsigned char s_poseRestVis[TAGPU_PBMAXPIECE];
static void pose_rest_block_init(void)
{
    static int filled = 0;              /* render thread only, like the pass */
    int i;
    if (filled) return;
    for (i = 0; i < TAGPU_PBMAXPIECE; i++) {
        float* m = s_poseRestPose + (size_t)i * 12;
        m[0] = m[5] = m[10] = 1.0f;
        s_poseRestShaded[i] = TAGPU_PD_SHADE_ROWS;
        s_poseRestVis[i] = 3;
    }
    filled = 1;
}

/* The selected look a unit is drawn with: its own bit 4, or, while smart select previews a box
   being dragged, the bit the release would leave (PK_UNIT.bsel, tagpu_smartsel.h). The rect and
   the strategic icon's white both read it, so a box shows what it would take before it is let go. */
static int shown_selected(const TAGPU_PK_UNIT* pu)
{
    if (pu->bsel != TAGPU_PK_BSEL_NONE) return pu->bsel == TAGPU_PK_BSEL_IN;
    return (pu->state & 0x10u) != 0;
}

/* ---- THE SELECTION RECT (`DrawUnitSelectBoxRect 0x46A530`, ui-markers.md §1) ----
   Drawn by tagpu_vk_mark.c out of tagpu_mark.c's bucket. The geometry below
   was measured against the engine's own box (ui-markers.md §1, "what it took
   to land on the engine's pixels").

   THE BOUNDS ARE THE ROOT PIECE'S, NOT THE WHOLE TREE'S -- ~11 px on a Stumpy.
   The engine asks `0x4CB650(model, &min, &max, 0)`, which seeds BOTH bounds
   with {0,0,0} (`0x4CB65D`..`0x4CB675`), takes only a node with THREE OR MORE
   vertices (`0x4CB6D9` `cmp $2,eax; jle`), and descends into child and sibling
   only on a non-zero flag (`0x4CB780`); the select box passes 0 (`push $0`
   @`0x46A55A`), so the walk never leaves the root.

   CACHED PER MODEL ID, ONE SLOT FOR EVERY UNIT TYPE THE LEVEL HAS: the table
   is sized to the packet's `udef_count`, the same count that bounds every
   model id (model_root), so it cannot fill and no type goes without a rect.
   A slot also keeps the root node it was taken from and is refilled when
   the id names another one. DROPPED ON THE LEVEL EDGE (`cache_gen_check`), so
   a template address reused by the next level cannot hand back the old
   model's bounds. WHY THE READ IS SAFE is model_root's argument, not a probe:
   the node came out of a bounded index into the live template table, and the
   templates are held alive for the length of this pass by tagpu_reclaim's
   teardown wrap (whose 1 s timeout is the pre-existing hole recorded in
   thread-safe-destruction.md §6a). A live template is internally consistent,
   so its vertex array holds `nvert` vertices; the count is still bounded as
   DATA before it sizes a loop. */
typedef struct { const char* node; float mn[3], mx[3]; } SELAABB;   /* node NULL: empty */
static SELAABB* s_sbox;               /* indexed by model id, s_sboxCap slots */
static unsigned s_sboxCap;
static int      s_nsbox;              /* slots filled this level */
static unsigned s_sboxFull;           /* rects refused because the table would not grow */

/* `mid` is below `n`, the packet's udef_count: model_root returned `nd` for it
   only behind that bound. */
static const SELAABB* selbox_aabb(const char* nd, unsigned mid, unsigned n)
{
    int nvert;
    const int* vb;
    SELAABB* a;
    if (mid >= s_sboxCap) {
        /* a grow keeps the old slots, but the stress lever's fresh block keeps nothing */
        const unsigned kept = tagpu_grow_stress() ? 0 : s_sboxCap;
        if (!grow_room((void**)&s_sbox, &s_sboxCap, n, sizeof *s_sbox)) { s_sboxFull++; return NULL; }
        memset(s_sbox + kept, 0, (size_t)(s_sboxCap - kept) * sizeof *s_sbox);
        if (!kept) s_nsbox = 0;
    }
    if (!ptr_ok(nd)) return NULL;          /* also what keeps an empty slot from matching */
    a = &s_sbox[mid];
    if (a->node == nd) return a;
    nvert = *(const int*)(nd + N_VCOUNT);
    vb = *(const int* const*)(nd + N_VERTS);
    /* past any stock model by an order of magnitude: not a template */
    if (nvert > 4096) return NULL;
    if (nvert > 2 && !ptr_ok(vb)) return NULL;
    if (!a->node) s_nsbox++;
    a->mn[0] = a->mn[1] = a->mn[2] = 0.0f;      /* the engine's {0,0,0} seed */
    a->mx[0] = a->mx[1] = a->mx[2] = 0.0f;
    if (nvert > 2) {                             /* 0x4CB6D9's threshold */
        const int* of = (const int*)(nd + N_OFF);
        int k, r;
        for (k = 0; k < nvert; k++)
            for (r = 0; r < 3; r++) {
                float v = (float)(of[r] + vb[k*3+r]) / 65536.0f;
                if (v < a->mn[r]) a->mn[r] = v;
                if (v > a->mx[r]) a->mx[r] = v;
            }
    }
    a->node = nd;
    return a;
}

/* One selected unit's rect into the marker pass, in palette index `colidx`.
   `ax`/`ay` are the gather's anchor (frame px, eye and viewport folded in),
   `alt` its altitude, `enc` the depth key its body is drawn at. Returns 1 when
   a rect was emitted. */
static int selbox_emit(const TAGPU_PACKET* pk, const TAGPU_PK_UNIT* pu,
                       float ax, float ay, float alt, float wx, float wz,
                       float enc, float depthScale, int vpL, int vpT, int colidx)
{
    const char* root;
    const SELAABB* a;
    const float K = 6.2831853f / 65536.0f;
    float c0, s0, c1, s1, c2, s2, px[4], py[4], y0, depth;
    float cx[4], cz[4];
    int k;
    if (!pu->model_id) return 0;
    root = model_root(pk, pu->model_id);
    a = root ? selbox_aabb(root, pu->model_id, pk->udef_count) : NULL;
    if (!a) return 0;
    /* ALL THREE ANGLES, in 0x4B6CC0's order and sense: Rz(+0x64) on (x,y),
       Rx(+0x68) on (y,z), Ry(+0x66) on (x,z), each `a' = a*cos - b*sin`. The
       tilt words are live on a slope (17.4 deg of bank, -22.1 of pitch measured on one
       hillside), and a TRANSPOSED heading turns the rect against its unit. */
    c0 = cosf((float)pu->rot[0] * K); s0 = sinf((float)pu->rot[0] * K);
    c1 = cosf((float)pu->rot[1] * K); s1 = sinf((float)pu->rot[1] * K);
    c2 = cosf((float)pu->rot[2] * K); s2 = sinf((float)pu->rot[2] * K);
    y0 = a->mn[1];                              /* flat, at the LOWEST model y */
    cx[0] = a->mn[0]; cx[1] = a->mx[0]; cx[2] = a->mx[0]; cx[3] = a->mn[0];
    cz[0] = a->mn[2]; cz[1] = a->mn[2]; cz[2] = a->mx[2]; cz[3] = a->mx[2];
    for (k = 0; k < 4; k++) {
        float x = cx[k], y = y0, z = cz[k];
        if (pu->rot[0]) rot2(c0, s0, &x, &y);
        if (pu->rot[2]) rot2(c2, s2, &y, &z);
        if (pu->rot[1]) rot2(c1, s1, &x, &z);
        /* THE ENGINE'S OWN PROJECTION (0x467A50), TERM BY TERM, because it
           truncates each one SEPARATELY and only then halves the height:

             sx = ((rot.x + pos.x) >> 16) + 0x80
             sy = ((pos.z - rot.z) >> 16) - (((rot.y + pos.y) >> 16) >> 1) + 0x20

           `>>` is arithmetic, so both are floors, and `sar 1` floors the
           ALREADY floored height -- folding them into one float expression
           lands a pixel out on some edges (46 of ~110 box pixels, measured).
           The anchor carries the eye and the altitude already:
           ax = wx - eyeX + vpL, ay = wz - alt/2 - eyeY + vpT. The +0.5 puts
           each corner on its engine pixel's CENTRE, which is what
           tagpu_line.h's rule takes for an end the engine draws from
           integers; the marker pass carries it through the wheel zoom. */
        {
            float zt = (ay - (float)vpT + alt * 0.5f) - z;
            float yt = floorf(floorf(y + alt) * 0.5f);
            px[k] = floorf(ax - (float)vpL + x) + (float)vpL + 0.5f;
            py[k] = floorf(zt) - yt + (float)vpT + 0.5f;
        }
    }
    /* HALF A KEY UNDER ITS OWN UNIT: `enc - 0.5` through the vertex stage's
       own mapping (`1 - enc/uDepthScale`). The body's keys run
       enc +- 1.8 with the model's depth, so the rect is hidden behind the part
       of its unit that stands above its base -- the engine draws the rect
       first and the sprite over it -- and stays over everything a whole row
       (4 keys) behind. */
    depth = 1.0f - (enc - 0.5f) / depthScale;
    if (depth < 0.0f) depth = 0.0f;
    if (depth > 1.0f) depth = 1.0f;
    return tagpu_mark_emit_selbox(px, py, colidx, wx, wz, depth);
}

/* ---------------------------------------------------------------- COB pose --
   One unit's COB pose: per piece a 4x3 (3 rows of 4) that carries a REST
   vertex of that piece to where the unit's script is holding it this frame.
   It serves `pose_accum_body` and `pose_dump`.

   The engine keeps the pose as explicit fields rather than only as posed
   vertices, so nothing here has to recover a transform from geometry. Per
   piece: the node's rest offset from its parent (N_OFF), a MOVE delta and a TURN triple in the PrimitiveStruct.
   Accumulated down the tree that is P = parent * T(off + move) * R(turn), and
   the REST transform is the same walk with move and turn zero, which collapses
   to a translation by the accumulated offset. The matrix we want is therefore
   P * T(-restOffset), and it is the identity for a piece the script has not
   touched -- so a model whose pieces never move renders exactly at rest.

   The conventions were measured against the engine's own posed vertex buffer
   (P_VBUF), which is the ground truth this cannot argue with, and the residual
   came out at 2e-5 model units over every piece of a walking Peewee:

     - turn[0] rotates about X, turn[1] about Y, turn[2] about Z, each the
       positive-angle rot2 (tagpu_posemath.h) at 65536 = 360 degrees. NOT the index order
       of the triple 0x4B6CC0 itself takes, whose FIRST word turns (x,y);
     - the ORDER is Z, then X, then Y -- read out of the engine, not guessed:
       UNITS_PieceOffset 0x43DEF0 composes through 0x4B6CC0, which rotates the
       (x,y) pair by the +0x14 word, then (y,z) by +0x10, then (x,z) by +0x12.
       (the sample alone cannot settle it: every piece in it turns about one
       axis only);
     - `pos` is a MOVE delta in the parent's frame, added to the rest offset
       BEFORE the rotation -- also read rather than inferred: 0x43DF2A..0x43DF55
       adds PrimitiveStruct+0x04/+0x08/+0x0C to the node's +0x10/+0x14/+0x18 and
       only then walks up the chain. It still reads zero in every sample here.
       `tools/tacob pose-check --all` is the standing check on both: it rebuilds
       the cobtrace fixtures' posed vertices from these rules and diffs them
       against P_VBUF, and its residual equals this pass's own err= per dump.

   research/notes/model-import.md carries the derivation and the numbers;
   tagpu_posemath.h holds the arithmetic, shared with the wiki's stage. */


/* ---- the level generation, and the caches keyed on a template -----------
   THE HAZARD IT EXISTS FOR. A model template tree is shared by every unit of
   a type, so it rightly outlives any unit -- but it does NOT outlive the
   LEVEL, and it is not freed through `FreeObjectState`, so `tagpu_reclaim`'s
   deferral does not cover it. Without this check nothing drops such entries
   at all: a second level whose allocator handed the same address to a
   different model would be served the first level's answer, for the rest of
   the process. That is not a fault -- it is a wrong shadow height, a wrong
   select box and a mis-bound pose, silently.

   The cure is THE PACKET'S level generation, which the publisher advances at
   every level end -- not tagpu_reclaim's own counter, which moves only when
   reclaim is armed, so with `reclaim.off` these caches would never drop. The
   publisher's bump is in the same
   place reclaim's is, the teardown `0x491B60`'s POST hook when reclaim is the
   provider, which matters: a bump in the pre hook is observed by a pass that is already
   past `tagpu_overlay.c`'s teardown gate and still running (the pre hook is
   waiting for exactly that pass), and that pass would drop these caches and
   refill them from templates about to be freed, stamping the new generation on
   stale entries. Checked once per frame rather than per lookup: every one of
   these caches is consulted only from tagpu_native_frame's own call tree.

   Such a cache holds no device objects, so dropping it clears host memory only and
   the entries rebuild on the next frame that asks. */
static unsigned s_cacheGen;              /* the level the template-keyed caches describe */
static unsigned s_lastLevelGen;          /* the last packet's, carried over a frame with none */

static void cache_gen_check(unsigned g)
{
    /* WHAT THIS DROPS: `s_sbox`, the selection rect's root-piece bounds,
       indexed by model id. */
    if (g == s_cacheGen) return;
    s_cacheGen = g;
    if (s_sbox) memset(s_sbox, 0, (size_t)s_sboxCap * sizeof *s_sbox);
    s_nsbox = 0;
}

/* Everything one unit's pose needs, accumulated down the piece tree. Shared
   with pose_dump, which checks it against the engine's own posed vertices. */
/* THE PIECE COUNT IS NOT CAPPED AT 64 (gpu-posing.md decision 7): nothing in
   the engine bounds a model's pieces. TAGPU_PBMAXPIECE and why it is 256 are
   in tagpu_model3do.h.
   The consequence HERE is that one HPOSE is ~17 kB, so it is held STATIC
   rather than on the stack. Its user, pose_dump, is render-thread only: it is
   reached only from tagpu_native_frame. */
typedef struct {
    const char* nd[TAGPU_PBMAXPIECE];  /* the TYPE's template nodes, from the run  */
    float acc[TAGPU_PBMAXPIECE][12];   /* rest vertex of that piece -> model space */
    float rest[TAGPU_PBMAXPIECE][3];   /* accumulated rest offset                  */
    unsigned char done[TAGPU_PBMAXPIECE]; /* 0 = tree link broken, piece at rest    */
} HPOSE;

/* `bt` non-NULL folds the body turn into the BASE piece's own turn, exactly
   where the compose adds it (0x45B0DB, only on the top-level call) -- the
   reconstruction needs it because P_VBUF holds the body-rotated pose. The
   only caller, `pose_dump`, passes `bt` NON-NULL. */
/* `pc` is this unit's PK_PIECE run out of the frame packet and `nparts` its
   length; `basePiece` the index the body turn folds into (0xFFFF = none). The
   per-piece POSE fields are the packet's copy, taken on the game thread; the
   per-piece NODE is the type's template, which the level teardown frees and
   tagpu_reclaim's fence covers, so it is still dereferenced here. */
static int pose_accum_body(const TAGPU_PK_PIECE* pc, int nparts, unsigned basePiece,
                           HPOSE* h, const unsigned short* bt)
{
    static short parent[TAGPU_PBMAXPIECE];   /* render thread only, as HPOSE is */
    const char** nd = h->nd;
    int i, g, left, pass;
    if (nparts <= 0 || nparts > TAGPU_PBMAXPIECE) return 0;
    if (!bt) basePiece = 0xFFFFu;
    for (i = 0; i < nparts; i++) {
        nd[i] = (const char*)(size_t)pc[i].node;
        if (!ptr_ok(nd[i]) || IsBadReadPtr(nd[i], N_CHILD + 4)) return 0;
        parent[i] = -1;
        h->done[i] = 0;
    }
    /* parent links out of the node tree: a node's children are its `child`
       and everything down that child's sibling chain */
    for (i = 0; i < nparts; i++) {
        const char* ch = *(const char* const*)(nd[i] + N_CHILD);
        int sib;
        for (sib = 0; sib < nparts && ptr_ok(ch); sib++) {
            for (g = 0; g < nparts; g++)
                if (nd[g] == ch) { if (parent[g] < 0) parent[g] = (short)i; break; }
            if (IsBadReadPtr(ch, N_SIB + 4)) break;
            ch = *(const char* const*)(ch + N_SIB);
        }
    }
    /* accumulate parents before children; a piece whose parent link is broken
       stays undone and falls back to its rest place */
    left = nparts;
    for (pass = 0; pass < nparts && left > 0; pass++) {
        for (i = 0; i < nparts; i++) {
            if (h->done[i] || (parent[i] >= 0 && !h->done[parent[i]])) continue;
            {
                const int* off = (const int*)(nd[i] + N_OFF);
                const int* mv  = pc[i].pos;
                const unsigned short* tn = pc[i].turn;
                unsigned short bturn[3];
                float d[3], loc[12];
                int k;
                for (k = 0; k < 3; k++)
                    d[k] = (float)off[k] / 65536.0f + (float)mv[k] / 65536.0f;
                if ((unsigned)i == basePiece) {
                    for (k = 0; k < 3; k++)
                        bturn[k] = (unsigned short)(tn[k] + bt[k]);
                    tn = bturn;
                }
                piece_local(tn, d, loc);
                if (parent[i] < 0) {
                    memcpy(h->acc[i], loc, sizeof loc);
                    for (k = 0; k < 3; k++)
                        h->rest[i][k] = (float)off[k] / 65536.0f;
                } else {
                    m43_mul(h->acc[parent[i]], loc, h->acc[i]);
                    for (k = 0; k < 3; k++)
                        h->rest[i][k] = h->rest[parent[i]][k] + (float)off[k] / 65536.0f;
                }
            }
            h->done[i] = 1;
            left--;
        }
    }
    return nparts;
}



/* ---- one unit's pose, off the type's CACHED topology ---------------------
   `pose_accum_body` rebuilds the parent links by scanning the node list for
   every sibling of every node. That is fine for a one-shot dump and not at
   200 units a frame, so gpu-posing.md §4 requires the walk to be cached per
   type — `parent[]` and `restOff[]` are in the bake entry, and this consumes
   them instead of walking again.

   THE ARITHMETIC IS pose_accum_body's, DELIBERATELY: same order of
   operations, same `piece_local`, same body-turn fold into the base piece at
   0x45B0DB's place. Only the parent array's SOURCE differs, so the two agree
   exactly.

   THERE IS NOWHERE TO FALL BACK TO, so this degrades instead of
   refusing (gpu-posing.md §3, "degrade inside the unit, never drop it", and
   §4's refusal ledger). A piece whose parent link never resolves takes the
   IDENTITY — it draws at its rest position while the rest of the unit poses.
   The only thing left that returns 0 is the object not being readable at all,
   which is a LIFETIME question rather than a per-unit refusal: the gather has
   already re-read `o3` against `unit+0x9E`, and `tagpu_reclaim` defers
   `FreeObjectState 0x45AAA0` and the model-template frees until the render
   thread has completed the pass. `ptr_ok` below is a cheap filter on a VALUE
   and is not the safety argument; the deferral is.

   The piece count is NOT re-checked against the bake's: `tagpu_posebake_unit`
   matched the cache entry on `nparts` one call earlier, so equality holds at
   every call site, and `g->nparts` is the loop bound. */
/* GATE ORACLE -- tagpu_posecrc.on, and the only thing that watches the
   matrices this pass hands the GPU. `tagpu_posedump.on` dumps the ENGINE's
   fields and `tools/tacob pose-check` diffs tacob's own reconstruction of
   them; neither ever looked at posed_pose's output.

   IT IS CONTENT-ADDRESSED, NOT TICK-ADDRESSED, AND THAT IS THE WHOLE POINT.
   Joining two runs on the sim tick would need the two to be tick-for-tick
   deterministic, which they are not: the walk fixture's move order is issued
   over the wire and lands on whatever tick it lands on, so run B's unit is
   several ticks out of phase with run A's and every CRC differs for a reason
   that has nothing to do with the code. Joining on the INPUT needs no
   determinism at all -- `in` is a CRC of every byte posed_pose reads, `out` a
   CRC of every byte it writes, and posed_pose is a pure function of the
   former. So for every `in` that appears in both logs the `out` must match,
   whatever tick each run saw it on, and a log that disagrees with ITSELF on
   one `in` says the function is not pure.

   smooth-motion.md gate 2 is exactly that join, with tagpu_lerp.on absent on
   both sides. Off by default; the two extra passes cost nothing when it is. */
static int s_poseCrcOn = 0;                 /* polled on the 30-frame cadence */
static unsigned long s_poseCrcIn = 0, s_poseCrcOut = 0;
static unsigned s_poseCrcRaced = 0;         /* samples the sim moved under */

/* Every byte posed_pose reads, in the order it reads them: the body turn, and
   per piece the rest offset, the two COB triples, the flag byte, the parent
   link, and whether the node resolved and whether it is the base piece.
   Deliberately the LIVE fields and not the blended ones -- `in` has to name
   the ENGINE state, so a lever-on run and a lever-off run that saw the same
   simulation join on the same key. */
static unsigned long pose_crc_in(unsigned basePiece, const TAGPU_PBGEOM* g,
                                 const TAGPU_PK_PIECE* pc, const char* const* nd,
                                 const unsigned short* bt, int nparts)
{
    unsigned long c = Crc32_ComputeBuf(0, bt, 3 * sizeof *bt);
    int i;
    for (i = 0; i < nparts; i++) {
        unsigned char fl = pc[i].flags;
        short par = g->parent[i];
        unsigned char link = (unsigned char)((nd[i] ? 1 : 0) |
                                             ((unsigned)i == basePiece ? 2 : 0));
        if (nd[i]) c = Crc32_ComputeBuf(c, nd[i] + N_OFF, 12);
        c = Crc32_ComputeBuf(c, pc[i].pos, 12);
        c = Crc32_ComputeBuf(c, pc[i].turn, 6);
        c = Crc32_ComputeBuf(c, &fl, 1);
        c = Crc32_ComputeBuf(c, &par, sizeof par);
        c = Crc32_ComputeBuf(c, &link, 1);
    }
    return c;
}

static int posed_pose(const TAGPU_PK_UNIT* pu, const TAGPU_PK_PIECE* pc,
                      const unsigned short* bturnSrc, unsigned basePiece,
                      const TAGPU_PBGEOM* g,
                      float* out, unsigned char* shaded, unsigned char* pvis)
{
    static float acc[TAGPU_PBMAXPIECE][12];      /* render thread only */
    static unsigned char done[TAGPU_PBMAXPIECE];
    static const char* nd[TAGPU_PBMAXPIECE];
    const unsigned short* bturn;
    unsigned short bt[3];
    int nparts, i, pass, left, anyShadeFlag = 0;
    const int finished = !pu || !(pu->nano != 0.0f && pu->nano == pu->nano);
    const unsigned char live = (unsigned char)(!pu || (pu->flags & TAGPU_PK_U_DEPTHPLANE)
                                               ? TAGPU_PD_SHADE_LIVE : TAGPU_PD_SHADE_PAINT);
    /* smooth-motion.md option A: NULL unless tagpu_lerp.on is armed AND this
       unit has two adjacent sim ticks of history. NULL is the blend weight of
       1.0 that invariant 2 requires the degradation to be, and it is spelled
       as the caller reading the live fields. */
    const int* lpos = NULL;
    const unsigned short* lturn = NULL;

    if (!pc) return 0;
    /* the bake's count, not a fresh read of the unit's: tagpu_posebake_unit
       keyed the entry on it, so the two agree by construction */
    nparts = g->nparts;
    if (nparts <= 0 || nparts > TAGPU_PBMAXPIECE) return 0;
    bturn = bturnSrc;
    bt[0] = bturn[2];                       /* +0x1C = unit+0x68, about X */
    bt[1] = bturn[1];                       /* +0x1A = unit+0x66, about Y */
    bt[2] = bturn[0];                       /* +0x18 = unit+0x64, about Z */
    for (i = 0; i < nparts; i++) {
        unsigned char fl;
        nd[i] = (const char*)(size_t)pc[i].node;
        /* a node that does not read leaves THAT PIECE at rest rather than
           dropping the unit: `done[i]` stays 0 and the identity is written
           for it below, the same degradation an unresolved parent takes.
           The template's lifetime is tagpu_reclaim's deferral plus the level
           generation the bake is keyed by; this is a value filter. */
        if (!ptr_ok(nd[i])) { nd[i] = NULL; }
        done[i] = 0;
        fl = pc[i].flags;
        if ((fl & 1) && (fl & 4)) anyShadeFlag = 1;
    }
    /* Before anything is composed: one call per unit per frame. It pairs this
       unit against the PREVIOUS packet by its stable id and blends the two
       piece runs; nothing engine-side is read or written -- invariant 1. */
    if (!pu || !tagpu_lerp_unit(pu, pc, nparts, &lpos, &lturn)) { lpos = NULL; lturn = NULL; }
    if (s_poseCrcOn) s_poseCrcIn = pose_crc_in(basePiece, g, pc, nd, bt, nparts);
    /* parents before children, exactly as pose_accum_body orders them; the
       links themselves come off the bake */
    left = nparts;
    for (pass = 0; pass < nparts && left > 0; pass++) {
        for (i = 0; i < nparts; i++) {
            short par = g->parent[i];
            const int* off;
            const int* mv;
            const unsigned short* tn;
            unsigned short bturn2[3];
            float d[3], loc[12];
            int k;
            if (done[i] || !nd[i] || (par >= 0 && !done[par])) continue;
            off = (const int*)(nd[i] + N_OFF);
            mv  = pc[i].pos;
            tn  = pc[i].turn;
            /* THE WHOLE OF OPTION A IS THESE TWO LINES. Everything below --
               the rest offset, the body-turn fold, piece_local, the parent
               multiply -- is the unblended arithmetic, on a blended pair of
               triples instead of the live ones. */
            if (lpos) { mv = lpos + i * 3; tn = lturn + i * 3; }
            for (k = 0; k < 3; k++)
                d[k] = (float)off[k] / 65536.0f + (float)mv[k] / 65536.0f;
            if ((unsigned)i == basePiece) {
                for (k = 0; k < 3; k++)
                    bturn2[k] = (unsigned short)(tn[k] + bt[k]);
                tn = bturn2;
            }
            piece_local(tn, d, loc);
            if (par < 0) memcpy(acc[i], loc, sizeof loc);
            else         m43_mul(acc[par], loc, acc[i]);
            done[i] = 1;
            left--;
        }
    }
    /* A PIECE THE WALK COULD NOT PLACE STAYS AT REST — the identity, which
       carries its rest vertices to where the model holds them unposed. That is
       §3's rule: the unit
       draws, with one piece unanimated, rather than not drawing. Nothing in
       stock content reaches it (Gate A measured `norecon` 0 over 82 types),
       so it is also counted, once per frame, on the `native:` line. */
    for (i = 0; i < nparts; i++) {
        if (!done[i]) {
            memset(acc[i], 0, sizeof acc[i]);
            acc[i][0] = acc[i][5] = acc[i][10] = 1.0f;
        }
    }
    /* out: the piece's matrix, or all zeros for a piece this unit is not
       showing — which collapses its triangles onto the model origin, the same
       vertices `emit_geom_at`'s `if (!(pflags & 1)) continue` never emitted */
    for (i = 0; i < nparts; i++) {
        unsigned char fl = pc[i].flags;
        if (fl & 1) memcpy(out + (size_t)i * 12, acc[i], 12 * sizeof(float));
        else        memset(out + (size_t)i * 12, 0, 12 * sizeof(float));
        /* a finished unit's dont-cache pieces are drawn live and unlit
           (tagpu_posedraw.h TAGPU_PD_SHADE_LIVE). `finished` is the builder's
           `fcomp [unit+0x104], 0.0; test ah,0x40` (0x459971..0x459985), whose C3
           a NaN sets as well; a wreck has no unit record and is drawn through a
           scratch unit that is finished and has a depth plane
           (engine/render.md, the husk's scratch fields). */
        shaded[i] = (unsigned char)(((fl & 3) == 1 && finished) ? live
                                    : !anyShadeFlag || (fl & 4) ? TAGPU_PD_SHADE_ROWS
                                                                : TAGPU_PD_SHADE_DEFAULT);
        /* the visibility word the slant and the wire ranges read.
           The SLANT casts from a piece only when bit0 AND bit1 are set —
           visible, and `cached`, which a COB's dont-cache clears
           (emit_slant_at's `(pflags & 3) != 3`); a separate flag rather than a
           zeroed matrix because such a piece still draws in the body range and
           needs its matrix there. The WIRE wants plain visibility, bit0, which
           is emit_wire's own test. Written as 0/1/3 rather than `fl & 3` so
           that a piece marked cached but NOT visible reads as hidden. */
        pvis[i] = (unsigned char)(!(fl & 1) ? 0 : ((fl & 2) ? 3 : 1));
    }
    if (s_poseCrcOn) {
        /* every byte it wrote */
        unsigned long c = Crc32_ComputeBuf(0, out, (size_t)nparts * 12 * sizeof *out);
        c = Crc32_ComputeBuf(c, shaded, (size_t)nparts);
        c = Crc32_ComputeBuf(c, pvis, (size_t)nparts);
        s_poseCrcOut = c;
        /* AND THE INPUT AGAIN, and `raced=` must read EXACTLY 0. The pose
           comes out of a packet the game thread finished writing before it
           handed the slot over, and the exchange forbids a fill that overlaps
           a consumer frame, so an input that moved between the hash above and
           the loop that read it is a race that cannot happen: a non-zero count
           means the exchange itself is broken (gpu-posing.md section 2). */
        if (pose_crc_in(basePiece, g, pc, nd, bt, nparts) != s_poseCrcIn) {
            s_poseCrcRaced++;
            s_poseCrcIn = 0;                /* 0 = "do not join on this one" */
        }
    }
    return nparts;
}


/* ---- the build ghost -----------------------------------------------------
   The translucent preview of a building under the placement cursor and of
   every queued build the order pass is showing a site rect for: the model's
   OWN colours at the ghost's alpha, through the posed program, as extra body
   draws. The squares themselves are not ours: they stay exactly as
   tagpu_mark.c and tagpu_order.c draw them, and they alone carry the
   green/blocked distinction — the ghost reads no colour at all.

   ALL THE DATA IS THE PACKET'S. The cursor's unit type, corners and mode
   bytes arrive in the header; the queue arrives as the PK_BUILD table the
   publisher copies out of tagpu_order.c's game-thread snapshot — the same
   snapshot the squares are drawn from and under the same lever gate, so the
   two can only differ by the copy's age: the squares read the arena as it
   stands at present time and the ghost reads the copy the previous draw made
   of it, one presented frame at most. The one engine read here is the
   per-type MODEL template through model_root, the same fenced read the whole
   unit pass stands on (thread-split.allow: `fenced`).

   IT DRAWS IN THE VIEW THE UNIT PASS SET UP, checked rather than assumed:
   the view (s_pv) must be THIS frame's — the unit pass fills it, so a frame
   that early-returned must not leave the ghost drawing against last frame's
   eye.

   The pose is a rest pose — per-piece translation by the bake's restOff,
   which is posed_pose's own output for a unit holding every piece at rest —
   built into render-thread scratch, so a ghost costs one draw call, a bake
   lookup and no pose arena.

   Armed by tagpu_ghost.on (tokens: `alpha=<f>`, default 0.40), and only
   useful with tagpu_native.on — the pass says so at runtime when armed
   without it. */
static int   s_ghostOn = 0;
static float s_ghostAlpha = 0.40f;
static unsigned s_ghostCheck = 0;
static int   s_ghostLogged = -1;     /* the armed state the log last named */
static unsigned s_ghostCurs = 0, s_ghostQueue = 0, s_ghostDrawn = 0;
static unsigned s_ghostSites = 0;    /* placement sites' ghosts recorded      */
static unsigned s_ghostNoBake = 0, s_ghostTrunc = 0;
static unsigned s_ghostMasked = 0;   /* ghosts drawn with a mask row          */
static unsigned s_ghostMaskMiss = 0; /* rows refused: another root or count   */
static unsigned s_ghostMaskCut = 0;  /* frames skipped: the mask table was cut */
static unsigned s_ghostBuilt = 0;    /* queue sites already under construction */
static int   s_ghostNoDraw = 0;      /* the missing prerequisite was logged */

/* THE BUILD GHOST'S STANDING REQUEST FOR THE PACKET'S BUILDS TABLE. Written on
   the render thread, read on the game thread inside fill_frame; one writer, no
   ordering owed — a frame either side of a change costs one frame of an unused
   or an empty table and nothing else. This is tagpu_fxown's `want` pattern and
   exists for the same reason: the table costs the GAME thread a walk of the
   order pass's arena and a copy of up to TAGPU_PK_MAX_BUILDS * 16 bytes into
   the packet, every frame, and nothing but this pass ever reads it.

   The 90-frame watchdog is fxown's too: a pass that has stopped asking stops
   being charged, so a render thread that dies or a lever turned off between
   polls cannot leave the publisher paying for ever. */
static volatile unsigned char g_wantBuilds;
static unsigned g_beatWantBuilds;
void tagpu_native_set_want_builds(int want, unsigned int frame_counter)
{
    g_wantBuilds = (unsigned char)(want != 0);
    if (want) g_beatWantBuilds = frame_counter;
}

/* THE WATCHDOG HAS TO LIVE OUTSIDE THE SETTER, which is the whole point of it:
   the case it is for is the render thread STOPPING CALLING the setter, which a
   decay inside the setter cannot see. As in tagpu_fxown, the decay runs from
   tagpu_overlay.c's unconditional flush run,
   which sits in front of the `tagpu_overlay.off` early-return, so a render
   thread that is STILL RUNNING but has stopped polling — `tagpu_overlay.off`
   — stops charging the publisher for a table nothing will
   read. What it does NOT cover, because it cannot: a render thread that has
   EXITED stops calling this flush too, so the flag keeps its last value. That
   is the same hole fxown's watchdog has and is not worth a second mechanism —
   with no render thread there is no renderer, and an unused table copy is the
   least of it. */
void tagpu_native_flush_want(unsigned int frame_counter)
{
    if (g_wantBuilds && (unsigned)(frame_counter - g_beatWantBuilds) > 90)
        g_wantBuilds = 0;
}
int tagpu_native_want_builds(void) { return g_wantBuilds != 0; }

static int ghost_armed(unsigned frame_counter)
{
    char buf[64];
    int n;
    if (frame_counter - s_ghostCheck < 30) return s_ghostOn;
    s_ghostCheck = frame_counter;
    n = tagpu_opt_read("tagpu_ghost.on", buf, sizeof buf);
    if (n < 0) {
        if (s_ghostLogged != 0) { nlog("ghost: off"); s_ghostLogged = 0; }
        s_ghostOn = 0;
        return 0;
    }
    s_ghostOn = 1;
    s_ghostAlpha = 0.40f;
    if (n > 0) {
        char* p = buf;
        while (p < buf + n) {
            while (*p && *p <= ' ') p++;
            char* q = p;
            while (*q && *q > ' ') q++;
            int last = (*q == 0);
            *q = 0;
            if (!_strnicmp(p, "alpha=", 6)) {
                float v = (float)atof(p + 6);
                if (v >= 0.05f && v <= 1.0f) s_ghostAlpha = v;
            }
            if (last) break;
            p = q + 1;
        }
    }
    /* THE PREREQUISITE IS ASKED BEFORE ANYTHING IS LOGGED, and that ORDER
       matters. The ghost draws through the unit pass — its view and its
       program — so with tagpu_native.on off it can never draw a pixel. The
       ghost IS a play default and carries `needs
       tagpu_native.on` in tagpu_opt.c's table like every other dependent
       lever, so the table's own resolution withholds the default when the unit
       pass is off. This test stays because `needs` governs the DEFAULT, not the
       lever: a hand-written `tagpu_ghost.on` file arms the pass whatever the
       table says, and that is the case this refusal is for.

       With the ARMED line logged FIRST, each 30-frame poll with the unit pass
       off would write both lines — ARMED setting the state to 1, the refusal
       finding it != 2 and setting 2, the next poll finding 2 != 1 and starting
       again. Two file opens every 30 frames for the life of the session, and a
       log that claims the pass is armed 15 lines before saying it is not. */
    if (!tagpu_opt_on("tagpu_native.on")) {
        if (s_ghostLogged != 2) {
            nlog("ghost: off — needs tagpu_native.on (it draws through the unit pass)");
            s_ghostLogged = 2;
        }
        s_ghostOn = 0;
        return 0;
    }
    if (s_ghostLogged != 1) {
        char b[96];
        _snprintf(b, sizeof b, "ghost: ARMED alpha=%.2f", s_ghostAlpha);
        nlog(b);
        s_ghostLogged = 1;
    }
    return 1;
}

/* the model's piece list, parents first, as the packet would carry it for a
   live unit: one TAGPU_PK_PIECE per template node, at rest (pos and turn 0,
   visible). The tree is the per-type template PK_PIECE.node already
   dereferences for units — the fenced read, nothing more. The order is
   tagpu_model_walk's, the one the game thread's ghost mask is written in.

   A MODEL THE WALK CANNOT HOLD IS REFUSED, NOT HALVED. Dropping what does not
   fit either cap — the piece count and the stack of pending siblings — and
   returning the rest would bake and draw cleanly as half a building with
   `nobake=0` reading healthy; the live unit path publishes zero pieces for the
   same condition and counts the refusal, so this one does too.

   NO PER-NODE READABILITY PROBE, for model_root's reason and by its argument.
   IsBadReadPtr is the shape of check CLAUDE.md rules out (its answer can go
   stale between the check and the read), and it would ALSO be a second way to
   halve a model, defeating the paragraph above — a failed probe that skips a
   node drops its whole subtree, and one that ends the sibling loop drops every
   sibling after it, both without setting `over`, so the caller reads
   `nobake=0 trunc=0` over half a building. What the walk rests on instead:
   `root` came through model_root behind the caller's `mid < udef_count` bound,
   so it is a slot of the engine's own model table and the tree hanging off a
   live template is internally consistent (the engine's own walk at 0x4CB650
   probes nothing either); the two caps are DATA bounds that stop a malformed
   model running away; and the lifetime is the LEVEL, the render thread held
   out of the teardown cascade by tagpu_reclaim's wrap. The `ptr_ok` in the
   sibling loop is a range test on a VALUE — the end-of-list test, not the
   safety argument. The residual is the one model_root names: the pre hook's
   1 s timeout (thread-safe-destruction.md §6a), which this walk cannot
   close.

   Every piece is marked visible here; which ones the ghost hides is the
   packet's TAGPU_PK_GHOSTMASK, applied by ghost_one. */
static int ghost_pieces(const char* root, TAGPU_PK_PIECE* out, int max)
{
    const char* nodes[TAGPU_PBMAXPIECE];
    int n, i;
    if (max > TAGPU_PBMAXPIECE) max = TAGPU_PBMAXPIECE;
    n = tagpu_model_walk(root, nodes, max);
    if (n < 0) { s_ghostTrunc++; return 0; }
    for (i = 0; i < n; i++) {
        out[i].pos[0] = 0; out[i].pos[1] = 0; out[i].pos[2] = 0;
        out[i].turn[0] = 0; out[i].turn[1] = 0; out[i].turn[2] = 0;
        out[i].flags = 1;                     /* visible; bit1 unused here    */
        out[i].node = (uint32_t)(size_t)nodes[i];
    }
    return n;
}

/* the packet's mask row for model id `mid`, or NULL: the rows are sorted by
   type, which the packet's validation checks */
static const TAGPU_PK_GHOSTMASK* ghost_mask_row(const TAGPU_PACKET* pk, unsigned mid)
{
    const TAGPU_PK_GHOSTMASK* gm = tagpu_pk_ghostmask(pk);
    unsigned lo = 0, hi = pk->n_ghostmask;
    if (!gm) return NULL;
    while (lo < hi) {
        unsigned m = lo + (hi - lo) / 2;
        if (gm[m].type == mid) return &gm[m];
        if (gm[m].type < mid) lo = m + 1; else hi = m;
    }
    return NULL;
}

/* one ghost: the type's bake, a rest pose, one posed body draw.
   `fx` and `fz` are world px — x, and z; `ay0` is the anchor's world-space
   screen y, `fz - half the altitude`, and it is COMPUTED BY THE CALLER with
   the same arithmetic as the square this ghost sits on. That is deliberate and
   it is not the unit pass's: the squares halve the altitude with the engine's
   own truncating `>> 1`, the unit pass halves it in float (its verified
   convention for a placed unit), and the two differ by up to half a world
   pixel — half a screen pixel at 1x and a visible few at the closest zoom
   (measured). The ghost is the square's twin while
   the player is placing, so it takes the square's arithmetic; the difference
   from where the building will actually stand is that same sub-pixel. */
static int ghost_one(const TAGPU_PACKET* pk, unsigned mid,
                      float fx, float fz, float ay0,
                      const TAGPU_PDVIEW* pv, int eyeX, int eyeY, int vpL,
                      int vpT, int r0)
{
    static TAGPU_PK_PIECE s_pc[TAGPU_PBMAXPIECE];
    static float s_pose[TAGPU_PBMAXPIECE * 12];
    static unsigned char s_shaded[TAGPU_PBMAXPIECE];
    static unsigned char s_pvis[TAGPU_PBMAXPIECE];
    const char* root;
    const TAGPU_PBGEOM* bg;
    const TAGPU_PBMAT* bm;
    const TAGPU_PK_GHOSTMASK* gm;
    TAGPU_PDUNIT q;
    int np, i;

    if (mid >= pk->udef_count) return 0;      /* the bound every model id takes */
    root = model_root(pk, mid);
    if (!root) { s_ghostNoBake++; return 0; }
    np = ghost_pieces(root, s_pc, TAGPU_PBMAXPIECE);
    if (np <= 0) { s_ghostNoBake++; return 0; }
    /* THE PIECES THE FINISHED BUILDING WILL NOT SHOW (the packet's mask). It
       is applied only to the model it was written for — the same template
       root and the same node count, both compared as values — so a row that
       does not describe this walk costs the ghost its mask, never a piece. */
    gm = ghost_mask_row(pk, mid);
    if (gm && (gm->root != (uint32_t)(size_t)root || gm->npieces != (unsigned)np)) {
        s_ghostMaskMiss++;
        gm = NULL;
    }
    if (gm) s_ghostMasked++;
    /* the human whose cursor this is, by the colour they play: the material's
       team-coloured frames, so the ghost shows the model exactly as the
       player's built unit will look. ghost=1 keys the bake APART from the units' entries:
       this run walks the template tree in ITS order, which is not the prim
       order a live unit's packet run carries, so sharing a slot would pose a
       placed building's parts with the wrong pieces' matrices. */
    if (!tagpu_posebake_unit(s_pc, np,
                             pk->local_logo != TAGPU_PK_LOGO_NONE ? pk->local_logo : pk->local_player,
                             1, NULL, &bg, &bm) ||
        bg->nparts <= 0 || bg->count[TAGPU_PB_BODY] <= 0) { s_ghostNoBake++; return 0; }
    /* THE HEADING THE BUILDING WILL ACTUALLY STAND AT, NOT THE MODEL'S REST
       ONE. A ghost posed at rest is half a turn away from every structure the
       engine places: the spawn `0x485A40` writes the new unit's three rotation
       words as bank 0, pitch 0 and

           unit+0x66 = 0x8000 - BuildAngle/2 + rand(BuildAngle)

       where `BuildAngle` is the FBI tag at `UnitDef+0x210` (parsed at
       `0x42C56D`) and `rand(n)` is the sim PRNG `0x4B6C30`, which returns 0
       for n < 2. So the CENTRE of what the engine will do is `0x8000` — the
       default facing, a half turn from the rest pose — and that is what the
       preview takes.

       THE SPREAD IS NOT PREDICTABLE AND IS DELIBERATELY NOT CHASED. The draw
       happens when the unit is created, out of the shared sim seed at
       `0x51FC88`; reading it here would tell us nothing (the number of draws
       between now and the creation is unknown) and drawing from it would
       desync a network game. Stock content sets `BuildAngle` on 105 of the
       278 unit types in the reference install's archives, so the residual is
       real and varies by type: absent (exact) on most mobile units, 0 on the
       two forts, +-11.25 deg on ARMSOLAR and ARMESTOR (4096), +-22.5 deg on
       ARMMEX and ARMWIN (8192), +-90 deg on CORSOLAR and both LLTs (32768).
       The preview is the centre of that distribution; the building lands
       somewhere in it.

       The arithmetic is posed_pose's with every piece turn zero and the body
       turn folded into the base piece — which, for a template walk, is the
       root: ghost_pieces emits parents before children, so piece 0 is it. A
       chain in which nothing but the base turns collapses to ONE rotation
       about the root's own rest point, which is what this loop writes
       directly rather than walking the tree a second time.

       A hidden piece takes posed_pose's form for one: an all-zero matrix,
       which collapses its triangles, and visibility 0. Its children keep
       their own matrices, as the engine keeps drawing a hidden piece's
       children. `bg->nparts` is the `np` pieces the bake was given, so bit
       i of the mask is part i. */
    {
        static const unsigned short bt[3] = { 0, 0x8000u, 0 };  /* X, Y, Z */
        const float* r0 = bg->restOff[0];
        float zero[3], rot[12];
        zero[0] = zero[1] = zero[2] = 0.0f;
        piece_local(bt, zero, rot);            /* the 3x3 only; t is ours */
        for (i = 0; i < bg->nparts; i++) {
            float* o = s_pose + (size_t)i * 12;
            float rel[3];
            int k;
            for (k = 0; k < 3; k++) rel[k] = bg->restOff[i][k] - r0[k];
            for (k = 0; k < 3; k++) {
                o[k*4+0] = rot[k*4+0];
                o[k*4+1] = rot[k*4+1];
                o[k*4+2] = rot[k*4+2];
                o[k*4+3] = rot[k*4+0]*rel[0] + rot[k*4+1]*rel[1] +
                           rot[k*4+2]*rel[2] + r0[k];
            }
            s_shaded[i] = TAGPU_PD_SHADE_ROWS;
            s_pvis[i] = 1;
            if (gm && (gm->bits[i >> 5] >> (i & 31) & 1)) {
                memset(o, 0, 12 * sizeof *o);
                s_pvis[i] = 0;
            }
        }
    }
    memset(&q, 0, sizeof q);
    q.geom = bg; q.mat = bm;
    q.pose = s_pose; q.shaded = s_shaded; q.pvis = s_pvis;
    q.npose = bg->nparts;
    /* the engine's dimetric anchor: screen y = world z - altitude/2, already
       halved by the caller into `ay0`. (The gather's own locals name the two
       the other way round — its `fz` IS the altitude — which is the trap this
       comment exists to stop.) */
    q.ax = fx - (float)eyeX + (float)vpL;
    q.ay = ay0 - (float)eyeY + (float)vpT;
    q.wx0 = fx; q.wz0 = ay0;
    /* a ground unit's depth row at the ghost's own row — the ghost is a
       preview of exactly that, and the row term keeps it in the plane's legal
       band. Drawn LAST in the pass, so it covers what it sits on. */
    q.enc = 1.0f + (float)(((int)fz >> 4) - r0) * 4.0f;
    q.alpha = s_ghostAlpha;
    q.fog = 0;                                /* never fog-dimmed, like the square */
    q.waterT = -1e9f; q.digT = -1e9f;         /* no waterline, no digger clip    */
    q.waterMode = 0;
    q.nanoOn = 0;
    q.cast[0] = 0.0f; q.cast[1] = 0.0f; q.cast[2] = 1.0f;
    q.ghost = 1;                              /* a preview, not a unit: TAGPU_PDUNIT */
    /* a build ghost is a preview of a STRUCTURE, so it takes the finished
       building's shade under the same option [INFERRED: the engine draws no
       model at the placement cursor to compare against] */
    q.lit = (pk->gfx_opt & 0x20u) != 0;
    /* AND IT IS NOT IN THE DEPTH MAP, WHICH THIS FIELD SAYS. The depth loop
       runs earlier in the frame and over the real units only; a ghost is drawn
       here, after it, with depth writes off. Left 0 by the memset above,
       `pd_record`'s `casts = (depthOn && !castSkip)` would hand every ghost
       over as a CASTER the map has no silhouette for. An extra caster is a
       wrong shadow map, not a missing one. */
    q.castSkip = 1;
    tagpu_posedraw_unit(&q);
    return 1;
}

static int ghost_offscreen(float ax, float ay, int evpL, int evpT, int evw, int evh);

/* The anchor of the ghost that stands on a build square `br` (two corners as
   {x, altitude, z}, world px, 0x4197D0's layout): 0 when the square is dropped
   or the anchor is off screen.

   THE SQUARE'S OWN SANITY BOUND, and its own halving. The marker pass
   (tagpu_mark.c, square_emit) projects the two corners and drops the rect when
   any of them lands past ±0x100000; a
   ghost averaged from a rect the square refuses would draw where the square
   does not. The same projection here also bounds the midpoint adds below, so a
   sentinel rect cannot overflow them. And the altitude is halved the way the
   square halves it — `>> 1` per corner, engine truncation, not the unit pass's
   float — so the ghost sits ON its square rather than up to half a world pixel
   above it. */
static int ghost_square_anchor(const int32_t* br, int eyeX, int eyeY, int vpL, int vpT,
                               int evpL, int evpT, int evw, int evh,
                               float* fx, float* fz, float* ay)
{
    float l = (float)br[0] - (float)eyeX + (float)vpL;
    float r = (float)br[3] - (float)eyeX + (float)vpL;
    float t = (float)(br[2] - (br[1] >> 1)) - (float)eyeY + (float)vpT;
    float b = (float)(br[5] - (br[4] >> 1)) - (float)eyeY + (float)vpT;
    if (!(l >= -1048576.0f && l <= 1048576.0f &&
          r >= -1048576.0f && r <= 1048576.0f &&
          t >= -1048576.0f && t <= 1048576.0f &&
          b >= -1048576.0f && b <= 1048576.0f)) return 0;
    *fx = (float)(br[0] + br[3]) * 0.5f;
    *fz = (float)(br[2] + br[5]) * 0.5f;
    /* the square's centre, in the WORLD-space half of the anchor (the part
       that has not had the eye subtracted yet): the mean of its two edges,
       each with the engine's own truncating halving */
    *ay = *fz - (float)((br[1] >> 1) + (br[4] >> 1)) * 0.5f;
    return !ghost_offscreen(*fx - (float)eyeX + (float)vpL, *ay - (float)eyeY + (float)vpT,
                            evpL, evpT, evw, evh);
}

/* THE BUILD GHOST'S RECORD, called once per frame from tagpu_native_frame
   after the units: collect the cursor ghost and the queue ghosts and record
   them. `ghost_pieces` walks the 3DO tree, `ghost_offscreen` is a cull in
   screen space, and `ghost_one` fills a TAGPU_PDUNIT and hands it to
   `tagpu_posedraw_unit`, which is the same entry point the units use. The
   Vulkan consumer takes depth-off with a second pipeline (`tagpu_vk_unit.c`'s
   ghost stage). Recording needs no program, so the one prerequisite is that
   the view belongs to THIS frame. */
static void ghost_record(const TAGPU_PACKET* pk, unsigned frame_counter,
                       int eyeX, int eyeY, int vpL, int vpT, int r0,
                       int evpL, int evpT, int evw, int evh)
{
    const TAGPU_PK_BUILD* bs;
    const TAGPU_PK_PLACE* pl = NULL;
    unsigned nb, np = 0, k;
    int haveCursor = 0, square;
    float cfx = 0.0f, cfz = 0.0f, cay = 0.0f;

    if (!s_ghostOn || !pk || !pk->in_game) return;
    /* THE DRAW'S PREREQUISITE, checked rather than assumed: the view this
       pass draws through (s_pv, filled only when the unit pass really ran) —
       without the check a frame that early-returned would draw against last
       frame's eye. `ghost_armed` says the lever-level half of this out loud,
       once. */
    if (s_pvFrame != frame_counter) {
        if (!s_ghostNoDraw) {
            nlog("ghost: armed, but the unit pass is not drawing this frame — nothing to draw in");
            s_ghostNoDraw = 1;
        }
        return;
    }
    s_ghostNoDraw = 0;
    /* THE HEARTBEAT GOES HERE, IN FRONT OF THE "nothing to draw" RETURN below.
       At the tail it would print only on a frame that was both a multiple of
       300 AND had a ghost on screen — which makes `nobake` and `trunc`, the two
       counters gpu-status §2.23 says must stay 0, almost never observable, and
       never at all in a session where something has gone wrong and no ghost
       draws. The counters are cumulative, so printing them on
       a frame that drew nothing is exactly as meaningful. */
    if ((frame_counter % 300) == 0) {
        char b[224];
        _snprintf(b, sizeof b,
                  "ghost: curs=%u sites=%u queue=%u drawn=%u built=%u nobake=%u trunc=%u"
                  " masked=%u maskmiss=%u maskcut=%u alpha=%.2f",
                  s_ghostCurs, s_ghostSites, s_ghostQueue, s_ghostDrawn, s_ghostBuilt,
                  s_ghostNoBake, s_ghostTrunc, s_ghostMasked, s_ghostMaskMiss,
                  s_ghostMaskCut, s_ghostAlpha);
        nlog(b);
    }
    /* THE MASKS ARE WHOLE OR THE FRAME HAS NO GHOST. A packet whose mask table
       was cut, or held more masked types than its cap, lacks rows for types
       that hide pieces, and a missing row reads as "hides nothing"; so no ghost
       draws from it rather than one drawing its hidden pieces. */
    if (pk->truncated & TAGPU_PK_TRUNC_GHOSTMASK) { s_ghostMaskCut++; return; }
    /* the cursor: the square's own gate — mode 14, and either the band bit or
       the mouse inside the rect the engine can NAME (gather_cursor's test).

       AND THE SQUARE MUST BE OURS AT ALL. This ghost is the twin of the build
       placement square, which lives in the marker pass's cursor layer, so it
       arms on that layer's own answer — `tagpu_mark_cursor_ours()`, the one
       gather_cursor asks — exactly as the QUEUE ghost below arms on the order
       pass's (tagpu_order_copy_builds returns 0 when that pass is disarmed).
       Asking nothing, with `tagpu_mark` off or `mark.on=nocursor` the
       translucent building would follow the pointer while our square did not,
       and the engine's own square is drawn at its UNZOOMED 1x projection, so
       at any zoom != 1 the building and its square would be in different
       places. */
    square = tagpu_mark_cursor_ours() && pk->cursor_mode == 0x0E &&
             (pk->region_flags & 8 ||
              (pk->mouse[0] >= pk->vp_addr[0] && pk->mouse[0] <= pk->vp_addr[2] &&
               pk->mouse[1] >= pk->vp_addr[1] && pk->mouse[1] <= pk->vp_addr[3]));
    /* A MULTI-BUILDING PLACEMENT'S SITES replace the cursor's square, so they
       replace its ghost too: one ghost per site, each on its own square exactly
       as the cursor ghost stands on the cursor's (gather_place draws the
       squares). Every site gets one, whatever its colour, as the cursor ghost
       does whatever bit 6 says. The acquire bounds `n_place` to its cap and
       every site's type under udef_count, the model id's own bound. */
    if (square && tagpu_pk_place_replaces(pk)) {
        pl = tagpu_pk_place(pk);
        np = pl ? pk->n_place : 0u;
    } else if (square && pk->build_unit_id != 0 && pk->build_unit_id < pk->udef_count) {
        haveCursor = ghost_square_anchor(pk->build_rect, eyeX, eyeY, vpL, vpT,
                                         evpL, evpT, evw, evh, &cfx, &cfz, &cay);
    }
    bs = tagpu_pk_builds(pk);
    nb = pk->n_builds;
    if (!haveCursor && !np && (!bs || !nb)) return;

    /* THE GHOST'S OWN WINDOW, and it says so: the A/B's capture must never be
       bracketed around it (tagpu_posedraw.h), and this window is not always the
       second -- with no posed unit on screen the unit window above is skipped
       and this is the first. */
    tagpu_posedraw_begin_ghost(&s_pv);
    /* THE GHOSTS BLEND WITH EACH OTHER. Depth writes are off for the ghost
       window: the normal case is the cursor ghost standing on a queued ghost's
       own site, and with writes on the second draw would fail the depth test
       against the first's and the overlap would simply vanish. The TEST stays
       on, so terrain and units still occlude a ghost in front of them; only
       ghost-against-ghost needs the writes off. */
    if (haveCursor) {
        s_ghostCurs++;
        s_ghostDrawn += ghost_one(pk, pk->build_unit_id, cfx, cfz, cay,
                  &s_pv, eyeX, eyeY, vpL, vpT, r0);
    }
    for (k = 0; k < np; k++) {
        float fx, fz, ay;
        if (!pl[k].type) continue;
        if (!ghost_square_anchor(pl[k].rect, eyeX, eyeY, vpL, vpT, evpL, evpT, evw, evh,
                                 &fx, &fz, &ay)) continue;
        s_ghostSites++;
        s_ghostDrawn += ghost_one(pk, pl[k].type, fx, fz, ay, &s_pv, eyeX, eyeY, vpL, vpT, r0);
    }
    for (k = 0; k < nb; k++) {
        float fx, fz;
        /* THE SITE THAT IS ALREADY A BUILDING. A build order keeps its node for
           the whole of the construction, so the queue table carries the site the
           builder is working on exactly as it carries the ones it has not
           reached -- and a ghost there stands a second, solid copy of the
           building inside the nanoframe that is really being built, which is
           what the player sees as the ghost's outline under the unit. The
           publisher answers it on the game thread from the node's own target
           (`started`), so this is a link the engine made and not a position
           match with a tolerance in it. The SQUARE stays: the engine draws its
           own over a frame under construction and the marker pass reproduces
           that. */
        if (bs[k].started) { s_ghostBuilt++; continue; }
        fx = (float)bs[k].pos[0] / 65536.0f;
        fz = (float)bs[k].pos[2] / 65536.0f;
        /* the same truncating halving draw_build projects with: it halves the
           whole world px `(foot + pos) >> 16`, and a footprint offset is a
           whole world px, so truncating the position alone lands on the same
           y. (The ghost draws at the site's centre either way — the offset
           cancels between the footprint's two corners.) */
        float alt = (float)((int)bs[k].pos[1] >> 16);
        float ay = fz - alt * 0.5f;
        if (ghost_offscreen(fx - (float)eyeX + (float)vpL, ay - (float)eyeY + (float)vpT,
                            evpL, evpT, evw, evh)) continue;
        s_ghostQueue++;
        s_ghostDrawn += ghost_one(pk, bs[k].type, fx, fz, ay, &s_pv, eyeX, eyeY, vpL, vpT, r0);
    }
    tagpu_posedraw_end();
}

/* is this anchor outside the rect the zoom can show? The unit gather's own
   test, margin included: it must never drop a ghost the pass would have drawn,
   so it is the widest view the lever allows, not the current viewport. */
static int ghost_offscreen(float ax, float ay, int evpL, int evpT, int evw, int evh)
{
    return ax < (float)(evpL - TAGPU_GATHER_MARGIN) ||
           ax > (float)(evpL + evw + TAGPU_GATHER_MARGIN) ||
           ay < (float)(evpT - TAGPU_GATHER_MARGIN) ||
           ay > (float)(evpT + evh + TAGPU_GATHER_MARGIN);
}



void tagpu_native_presented(unsigned int frame_counter)
{
    if (frame_counter != s_pendFrame) return;
    s_fogOut += s_pendOut; s_unitNoPieces += s_pendNoPieces;
    s_pendOut = s_pendNoPieces = 0;
}

void tagpu_native_frame(const TAGPU_FRAME* f)
{
    /* before the early-out and before any gather: a level that ended while this
       pass was disarmed still invalidates the template caches, and the check is
       one aligned load when nothing has changed */
    /* the level generation is THE PACKET'S: it is the only one that moves when
       tagpu_reclaim is not armed. A frame with no packet keeps the one it had,
       which is right — nothing has told us a level ended. */
    if (f->packet) s_lastLevelGen = f->packet->level_gen;
    cache_gen_check(s_lastLevelGen);
    /* a new frame's witnesses start from zero, on every path through here,
       and so does its fog source: a frame that returns before the fog block
       hands the Vulkan lane none (tagpu_native_fogsrc) */
    s_pendFrame = f->frame_counter;
    s_pendOut = s_pendNoPieces = 0;
    s_fogHave = 0;
    /* and the UNIT ATLAS, which keys on frame ADDRESSES the next level's loader
       may reuse, and recycles when full. Both move its generation, so both
       are here, before tagpu_posebake_frame latches tagpu_r3d_atlas_gen() on
       the next line: a move after the latch would leave this frame's cached
       materials matching a generation whose rects are being repainted. */
    tagpu_r3d_atlas_level(s_lastLevelGen);
    tagpu_r3d_atlas_recycle();
    /* the geometry bake's caches take the same three generations one frame
       later than they are bumped, for the same reason and on the same thread —
       and its drop frees the mirrors the Vulkan unit pass reads on the render
       thread, so it has to be here, and not wherever the generation moved */
    tagpu_posebake_frame(f->frame_counter, s_lastLevelGen);
    pose_rest_block_init();      /* the degradation's block, once per session */
    tagpu_mark_frame(f->frame_counter);       /* the marker hand-over's frame */
    tagpu_posedraw_frame(f->frame_counter);   /* this frame's counters, and the
                                              Vulkan hand-over's frame stamp */
    /* smooth-motion.md option A. BEFORE the gather, because posed_pose
       blends through it: it latches THIS FRAME'S PAIR — the packet and the
       previous one, which the exchange guarantees are two distinct sim ticks —
       and the wall-clock weight between their two tick stamps. Off by default
       and a no-op past its own early-out when tagpu_lerp.on is absent. */
    tagpu_lerp_frame(f->frame_counter, f->packet, f->packet_prev);
    if ((f->frame_counter % 30) == 0)
        s_poseCrcOn = GetFileAttributesA("tagpu_posecrc.on") != INVALID_FILE_ATTRIBUTES;
    /* THIS PASS GATHERS AND HANDS OVER; it draws nothing itself. The arm
       poll, the view, the fog and palette COPIES, the four gathers and the
       vertex emission are the pass. */
    if (s_armed < 0 || (f->frame_counter % 30) == 0) {
        int was = s_armed;
        /* NEVER PUBLISH "DISARMED" WHILE RE-READING. `tagpu_native_owns_unit()`
           opens `if (s_armed != 1) return 0;` and is called from the GAME thread
           by tagpu_markown.c's mark_selbox, so an `s_armed` zeroed across the
           FILE READ below would make every selected unit read as "not ours" for
           the length of that read, twice a second.
           The state is computed into locals and published in ONE store, and
           `s_armed` is volatile so that store cannot be hoisted above the state
           it publishes. That closes the periodic window, which is the one the
           shipped configuration hits twice a second.

           RESIDUAL, stated rather than papered over: `s_type` is written only
           when it has actually changed, and the pass is disarmed across that
           write -- which NARROWS a window rather than removing one, since
           nothing waits for the game thread to observe the disarm. It is
           reachable only while a human is editing the arm file, never in a
           steady configuration. Closing it properly wants the type published
           by index into a double buffer, which is its own piece of work. */
        char buf[64];
        char type[32];
        int wrecks = s_wrecks, armed = 0;
        lstrcpyA(type, s_type);
        int n = tagpu_opt_read("tagpu_native.on", buf, sizeof buf);
        if (n >= 0) {
            if (n > 0) {
                int i = 0; while (buf[i] && buf[i] > ' ') i++;
                wrecks = 0;
                if (i > 0 && i < 32) {
                    buf[i] = 0; lstrcpyA(type, buf);
                    /* extra tokens: "wrecks" arms the native husk pass */
                    char* p = buf + i + 1;
                    while (p < buf + n) {
                        while (*p && *p <= ' ') p++;
                        char* q = p;
                        while (*q && *q > ' ') q++;
                        int last = (*q == 0);
                        *q = 0;
                        if (!lstrcmpiA(p, "wrecks")) wrecks = 1;
                        if (last) break;
                        p = q + 1;
                    }
                }
            }
            armed = 1;
        }
        /* the type is what owns_unit reads AFTER the gate, so a change to it is
           the one case that has to disarm across the write */
        if (lstrcmpA(type, s_type) != 0) {
            s_armed = 0;
            lstrcpyA(s_type, type);
        }
        s_wrecks = wrecks;
        s_armed  = armed;                    /* the one store a reader can see */
        s_ss     = tagpu_settings_ss() == 2;
        /* THE DEVICE-RESOLUTION WORLD IS OPT-IN (`tagpu_devres.on`). The
           selection rect (`selbox_emit`, drawn by tagpu_vk_mark.c) does not
           thin under it: every line's fragment stage keeps whole GAME pixels
           on the engine's Bresenham path, so it resolves to the full colour at
           any `ss`, devres included (tagpu_line.h). ui-markers.md keeps the
           2026-09-11 coverage numbers.

           A refused supersampled target is not latched here: the lane that can
           see the target refuses it, and tagpu_vk.c names it in the log and
           captures nothing. */
        s_devres = (GetFileAttributesA("tagpu_devres.on") != INVALID_FILE_ATTRIBUTES);
        s_subpix = (GetFileAttributesA("tagpu_subpix.off") == INVALID_FILE_ATTRIBUTES);
        s_spxlog = (GetFileAttributesA("tagpu_spxlog.on")  != INVALID_FILE_ATTRIBUTES);
        s_nano   = (GetFileAttributesA("tagpu_nano.off")   == INVALID_FILE_ATTRIBUTES);
        {
            int m = tagpu_opt_on("tagpu_mirror.on");
            if (m != s_mirror) {
                nlog(m ? "native: map edge = mirror" : "native: map edge = black");
                s_mirror = m;
            }
        }
        /* tagpu_ghost.on, its own 30f poll — and the answer is PUBLISHED, because
           the packet's builds table is walked and copied by the game thread and
           is worth nothing to anyone but this pass. */
        tagpu_native_set_want_builds(ghost_armed(f->frame_counter), f->frame_counter);
        if (s_armed != was && was >= 0) {
            char b[96]; _snprintf(b, sizeof b, "native: %s (type=%s wrecks=%d ss=%d subpix=%d)",
                                  s_armed ? "ARMED" : "disarmed", s_type,
                                  s_wrecks, s_ss, s_subpix);
            nlog(b);
        }
    }
    /* View zoom — the level tagpu_zoom_read_lever() settled on at the top of
       THIS overlay frame (tagpu_overlay.c calls it once, before the scaffold,
       so every pass draws from the same level and the same predicted eye). It
       is re-read every frame there: a continuous control, so a 30-frame poll
       would quantise any ramp to 2 Hz and make a perfectly smooth renderer
       look like a staircase on video. The lever and the transform built on it
       live in tagpu_zoom.c, because the input path needs exactly the same
       numbers and the two must never disagree. */
    s_zoom = tagpu_zoom_lever();

    /* the effects pass (tagpu_fx.on) rides this frame: it needs the view,
       fog and palette set up here and draws into the same world target */
    int fxOn = tagpu_fx_armed(f->frame_counter);
    int sfxOn = tagpu_sfx_armed(f->frame_counter);
    /* the publisher fills the packet's effect tables only while a pass is
       asking for them: the walk costs it four engine arrays.
       Raised every frame, PASSIVE OR NOT — a passive pass still counts what it
       would have drawn — and dropped by fxown's watchdog after 90 silent
       frames. */
    tagpu_fxown_set_want(fxOn, sfxOn, f->frame_counter);
    int featOn = tagpu_feat_armed(f->frame_counter);
    /* THE MAP'S OWN FEATURES ARE ASKED FOR HERE, before the first early
       return below: the answer rides every packet the publisher fills while it
       is 1, so it must be this frame's and not the last frame that got as far
       as the gather (tagpu_feat.h `tagpu_feat_mapfeat_ask`). */
    tagpu_feat_mapfeat_ask(s_mirror > 0);
    int terrOn = tagpu_terr_armed(f->frame_counter);
    int markOn = tagpu_mark_armed(f->frame_counter);
    /* polled unconditionally, not behind markOn: tagpu_order.c hands the
       engine's driver back from its own disarm path, and it can only do that
       if it is still being asked */
    tagpu_order_armed(f->frame_counter);
    if (!s_armed && !fxOn && !sfxOn && !featOn && !terrOn && !markOn) return;
    /* THE 3DO ATLAS AND THE SHADE LUT ARE THE PASS'S, not the backend's, and
       are asked unconditionally: the unit pass needs the atlas laid out and the
       LUT mirrored, and the atlas's existence is its `made` flag
       (tagpu_gaf.h). */
    if (!tagpu_r3d_ensure()) return;

    char* ta = *(char**)TA_MAINPP;
    if (!ptr_ok(ta)) return;
    /* THE ENGINE'S TABLE, which every world colour source is built from --
       the Gamma factor is applied once, to the finished world image
       (tagpu_pal.h). No frame is drawn before a packet has carried it: every
       consumer of this pass's hand-overs refuses a NULL table anyway, and
       skipping here keeps the gathers from building work nothing can draw. */
    const unsigned char* pal = tagpu_pal_engine();
    if (!pal) return;
    /* the unit atlas's allowance frame, before any face asks it for a UV (a
       full atlas was recycled above, before the generation latch) */
    tagpu_r3d_atlas_frame();
    /* AND THE SHADE CALIBRATION, on the same beat and for the same reason: it
       is the pass's, and the hand-over carries its multipliers. */
    /* `tagpu_pk_shd` DEREFERENCES ITS ARGUMENT -- it reads `p->shd_len` with no
       null test of its own -- and a frame with no packet is ordinary (the shell
       before the first publish). NULL is a legitimate argument to `_want`: it
       builds the calibration from our own computed ramp. */
    tagpu_r3d_shade_want(f->packet ? tagpu_pk_shd(f->packet) : NULL);
    /* THE UNIT ARRAY IS NOT READ HERE, AND MUST NOT BE
       (cross-thread-engine-reads.md §5 row 2): `begin` and `end` are an
       unsynchronised pair. The level teardown 0x485980 frees the array and
       nulls `begin` (0x485A27) inside the cascade tagpu_reclaim fences, but the
       NEXT level's load, 0x4854A0 from 0x4918D4, runs with this thread live,
       stores `begin` at 0x485525, memsets the whole array, makes two more
       allocations and only then stores `end` at 0x4855D6, the ONLY store to
       main+0x1435B in the binary, so `end` is never nulled. For the length of
       that memset the pair is (new begin, last game's end) and a walk can run
       past the new allocation. No read-side gate can close that, and alignment
       plays no part in it. The ordering the publisher stands on does: every
       unit in the packet was copied on the GAME thread, during an in-play draw,
       at a point where the loader thread has finished — and the walk there
       runs to the engine's own SLOT COUNT, so it needs no pair at all.

       THE VIEW COMES FROM THE PACKET: the
       TRUE 1x rect — not the field, which tagpu_vpwide widens at zoom < 1 —
       as the game thread published it, and the eye this frame is drawn from:
       the packet's eye plus the cursor anchor's deltas the game thread has not
       applied yet (tagpu_zoom_predicted_eye). No packet, or an out-of-game
       one, is no world to draw. The composite key rect (uVp), the zoom's
       published view and the effective gather below all mean this rect. */
    const TAGPU_PACKET* pk = f->packet;
    if (!pk || !pk->in_game) return;
    /* A PACKET THAT DROPPED UNITS, PIECES OR WRECKS is a frame with units this
       pass cannot see, so the unit hand-over is refused whole: a frame drawn
       with some units missing is a different frame, not a slightly worse one. */
    if (pk->truncated & (TAGPU_PK_TRUNC_UNITS | TAGPU_PK_TRUNC_PIECES |
                         TAGPU_PK_TRUNC_WRECKS))
        tagpu_posedraw_uncarried();
    int vpL = pk->vp[0], vpT = pk->vp[1], vw = pk->vp[2], vh = pk->vp[3];
    int eyeX, eyeY;
    if (!tagpu_zoom_predicted_eye(&eyeX, &eyeY)) return;
    /* A SANITY BOUND ON ENGINE DATA, NOT A SUPPORTED-RESOLUTION LIMIT. The
       viewport is read out of engine memory and everything below sizes itself
       from it, so a garbage pair must not be believed — but nothing here
       assumes a number: the world target is the game's own size and the gather
       rect is the viewport over the zoom. 16384 is the largest 2D image common hardware will
       hold, which is the real ceiling on the target the frame is drawn into. */
    if (vw < 64 || vh < 64 || vw > 16384 || vh > 16384) return;

    int gw = f->game_width  > 0 ? f->game_width  : vpL + vw;
    int gh = f->game_height > 0 ? f->game_height : vpT + vh;

    /* ---- the viewport the zoom actually shows (see TAGPU_FXVIEW.evpL) ----
       Every gather below sizes itself from this rather than the engine's own
       viewport, so zooming out reaches further into the map instead of leaving
       the frame edge bare. At z >= 1 it IS the engine's viewport, bit for bit.
       The span is v/z + 64 below 1 (the 64 is the partial cells at the edge),
       taken at this frame's floor for a level below it and capped at
       TAGPU_GATHER_SPAN_MAX — a bound on the value and not on the resolution,
       so a level that somehow slipped below the floor cannot ask for an
       unbounded rect. The reach bound on the eye this frame is drawn from
       (tagpu_zoom.c) reads the same expression with the same floor. */
    int evpL, evpT;
    int evw = tagpu_zoom_gather_span(vw, s_zoom, tagpu_zoom_floor());
    int evh = tagpu_zoom_gather_span(vh, s_zoom, tagpu_zoom_floor());
    /* the effective rect is never NARROWER than the engine's -- a rect below
       the viewport would cull content that is plainly on screen. The span's
       cap sits past the 16384 bound above, so these two lines change nothing
       today; they are what keeps that true if either number moves. Then
       centre it: at z >= 1 the deltas are zero and this is the engine's own
       viewport, bit for bit. */
    if (evw < vw) evw = vw;
    if (evh < vh) evh = vh;
    evpL = vpL + (vw - evw) / 2;
    evpT = vpT + (vh - evh) / 2;

    int scafR0 = 0, scafRows = 0;
    int scafOn = tagpu_scaffold_frameinfo(f->frame_counter, &scafR0, &scafRows);
    int r0 = scafOn ? scafR0 : ((eyeY + (evpT - vpT)) >> 4) - 16;
    int rows = scafRows > 0 ? scafRows : (evh >> 4) + 32;
    /* this frame's depth bands (see ROW_SLACK) */
    float fxKey = 3.0f + (float)(rows + ROW_SLACK) * 4.0f + 4.0f;
    /* THE EFFECTS BAND, from `encFx` = fxKey - 1.5 (above every ground row's
       fxKey - 2.2 and the particle layers 5 and 6 at fxKey - 2) up. It holds
       the effects' paint order as a SEQUENCE of keys (tagpu_fx.c, "the
       effects band"): 2N + 2 steps for N models, where N is the packet's own
       bound on them, taken before any key is fixed.

       THE STEP IS NEVER BELOW 16 x 2^-23 OF THE SCALE THE BAND STARTS FROM,
       and the band grows to hold that rather than the step shrinking, so no
       frame refuses a model for want of keys. The bound it keeps: a vertex
       stage writes 1 - enc / depthScale into a [0.5, 1] depth range, so a
       step moves the stored depth by step / (2 depthScale); with the step at
       16 x 2^-23 x ds0 and the grown scale at most 2 ds0 (true while
       2N + 2 <= 2^19, and N is at most 10 000), that is 8 steps of the depth
       buffer's 2^-24 (D24's, or a float's over [0.5, 1)) and 8 float ulps of
       the key itself -- so adjacent keys stay apart through every rounding
       between the key and the buffer. At
       six keys wide, the default, the air band and the particle layers sit
       where they would with no band at all: airKey = fxKey + 12. */
    int fxBound = fxOn ? tagpu_fx_model_bound(pk) : 0;
    float encFx = fxKey - 1.5f, encStep, fxBand;
    {
        const double ds0 = (double)fxKey + 20.0;     /* the scale at six keys */
        const double stepMin = 16.0 * ds0 / 8388608.0;
        const double slots = 2.0 * (double)fxBound + 2.0;
        double band = 6.0;
        if (slots * stepMin > band) band = slots * stepMin;
        fxBand = (float)band;
        encStep = (float)(band / slots);
    }
    float airKey = encFx + fxBand + 7.5f;
    float depthScale = airKey + 8.0f;

    unsigned lostype = pk->los_type;
    int watched = pk->watched;

    /* ---- the fog of war: the whole map's source bits ----
       NOT the engine's screen grid, and not the LOS/MAPPED maps read per
       fragment: the packet carries the two bits the engine's builder 0x4843C0
       tests per map cell, for every cell, and every reader expands them as that
       builder does (inc/tagpu_fogsrc.h) -- the shaders through
       TAGPU_GLSL_FOG_FN, the gates below through tagpu_fog_at. A source that
       covers the whole map has no window, so every pixel and every anchor of any
       frame, at any level and from any eye, has its fog. */
    int fogMode = 0;
    s_fogHave = 0;
    {
        const uint32_t* words = tagpu_pk_fogsrc(pk);
        if (words) {
            /* the acquire proved `stride * h` words lie inside the record and
               that the stride is the width's (tagpu_packet.c) */
            size_t n = (size_t)pk->fogsrc_stride * (size_t)pk->fogsrc_h;
            int ok = 1;
            if (n > s_fogWordsCap) {
                uint32_t* nb = (uint32_t*)malloc(n * sizeof *nb);
                if (nb) {
                    free(s_fogWords);
                    s_fogWords = nb; s_fogWordsCap = n;
                    s_fogCopied = 0;
                } else {
                    ok = 0;
                }
            }
            if (ok) {
                if (!s_fogCopied || s_fogSrc.serial != pk->fogsrc_serial ||
                    s_fogSrc.w != pk->fogsrc_w || s_fogSrc.h != pk->fogsrc_h) {
                    memcpy(s_fogWords, words, n * sizeof *words);
                    s_fogSrc.words = s_fogWords;
                    s_fogSrc.w = pk->fogsrc_w; s_fogSrc.h = pk->fogsrc_h;
                    s_fogSrc.stride = pk->fogsrc_stride;
                    s_fogSrc.serial = pk->fogsrc_serial;
                    s_fogCopied = 1;
                }
                s_fogHave = tagpu_fog_src_ok(&s_fogSrc);
            }
        }
        /* "fog is on" is NOT LosType bit0 — that bit is only the MAPPING
           option. The overlay runs every frame and what it paints is decided
           entirely by the cells' bits: the grey bit is set only when LosType&2
           and the black one only where MAPPED is clear, so an inactive mode is
           already an all-zero source and costs nothing to sample. Gating on
           bit0 would drop the whole rule under true-LOS-without-mapping
           (LosType=14, a reachable skirmish setting) — and with the engine's
           overlay suppressed, that would delete the grey band outright instead
           of merely disagreeing with it. A frame whose packet carries no source
           (a pack, an append or a copy that failed) samples no fog; the unit
           gate below fails CLOSED on it instead. */
        if (s_fogHave) fogMode = 1 | (lostype & 2);
    }
    /* THE WITNESS: this frame's gather slab inside the rect the packet's
       tables were built over. Counted, never acted on: the bound is the eye's
       (tagpu_zoom.c, reach_bound), and this is how a regression in it shows. */
    {
        int x0 = eyeX + (evpL - vpL) - TAGPU_GATHER_MARGIN, x1 = eyeX + (evpL - vpL) + evw + TAGPU_GATHER_MARGIN;
        int y0 = eyeY + (evpT - vpT) - TAGPU_GATHER_MARGIN, y1 = eyeY + (evpT - vpT) + evh + TAGPU_GATHER_MARGIN;
        if (x0 < pk->reach_lo[0] || x1 > pk->reach_hi[0] ||
            y0 < pk->reach_lo[1] || y1 > pk->reach_hi[1]) s_pendOut++;
    }

    /* ---- the engine's palette (it does NOT cycle -- terr.c): each Vulkan
       pass uploads `tagpu_pal_engine()`'s bytes itself, which `tagpu_pal_frame`
       fills from this frame's packet before any pass runs. `pal` above is read
       only by the `if (!pal)` early-out. ---- */

    /* ---- gather native-owned on-screen units ---- */
    /* ONE GATHERED DRAWABLE. `pu`/`pw` point into THIS FRAME'S PACKET — our
       own memory for the length of the frame, so nothing here is re-read
       against the engine between the gather and the draw. `pc` is the entry's
       piece run in the same packet. */
    typedef struct { const TAGPU_PK_UNIT* pu; const TAGPU_PK_WRECK* pw;
                     const TAGPU_PK_PIECE* pc; int nparts; unsigned basePiece;
                     const unsigned short* bturn;
                     float ax, ay, wx0, wz0, wy, gnd, gy;
                     int rel, owner, team, cloaked, air, feat, sel, shadow, slant, lit, digSil; unsigned yaw;
                     float mdBias;
                     float waterT, digT; int waterMode;
                     int nanoOn; float nanoT, nanoC[3], nanoWire; } NU;
    /* every unit and every wreck the packet carries could be on screen at
       the widest zoom, so that is the size; see `grow_room` */
    static NU* units;
    static unsigned unitsCap;
    static int saidGrow, saidListGrow;
    unsigned ucap;
    if (!grow_room((void**)&units, &unitsCap, pk->n_units + pk->n_wrecks, sizeof(NU))) {
        if (!saidGrow) {
            saidGrow = 1;
            nlog("native: the unit gather would not grow to the packet's unit "
                 "count - the unit hand-over is refused while that is true");
        }
        tagpu_posedraw_uncarried();
    }
    ucap = unitsCap;
    /* sub-pixel motion: see the SPX block at the top of this file for the
       table, the read half and why both are file-static now */
    s_spxFrame = f->frame_counter;
    int nu = 0, nwr = 0, nsel = 0;
    unsigned uiGates = pk->ui_gates;
    const TAGPU_PK_UNIT* pkUnits = tagpu_pk_units(pk);
    /* THE STRATEGIC ICONS' DECISIONS for this frame, before the walk that reads
       them (tagpu_icon.h): which unit is an icon, which model is hidden under
       one. Only while this pass draws the units and the marker pass draws the
       icons, and its icon bucket has a quad for every unit and the hovered
       dot's ring -- a model is never hidden under an icon nothing would draw. */
    tagpu_icon_frame(pk, s_zoom, s_armed && markOn && tagpu_mark_draws() &&
                                 tagpu_mark_icon_room(pk->n_units + 1u));
    if (s_armed) {                 /* units are gathered only by the unit pass */
    for (unsigned pui = 0; pui < pk->n_units && (unsigned)nu < ucap; pui++) {
        const TAGPU_PK_UNIT* pu = &pkUnits[pui];
        unsigned st = pu->state;
        const TAGPU_PK_PIECE* pc;
        if (!(pu->flags & TAGPU_PK_U_NATIVE)) continue;
        pc = tagpu_pk_pieces(pk, pu->piece_off, pu->piece_n);
        short wx = (short)(pu->pos[0] >> 16), wz = (short)(pu->pos[1] >> 16), wy = (short)(pu->pos[2] >> 16);
        if (!pc && !(pu->flags & TAGPU_PK_U_INRECT)) {
            /* no pose to draw. A unit OUTSIDE the reach the packet was
               published over that lies inside this frame's slab is one the
               frame should have drawn — the reach covers every slab the reach
               bound accepts, so this counts a frame the bound could only
               centre (`out=`). One inside the reach with no pieces has none
               to carry (a model of 0 or more than TAGPU_PK_MAXPIECE) or lost
               them to a full arena, which the packet counts as a truncation. */
            int sx0 = wx - eyeX + vpL, sy0 = wy - wz / 2 - eyeY + vpT;
            if (sx0 >= evpL - TAGPU_GATHER_MARGIN && sx0 <= evpL + evw + TAGPU_GATHER_MARGIN &&
                sy0 >= evpT - TAGPU_GATHER_MARGIN && sy0 <= evpT + evh + TAGPU_GATHER_MARGIN)
                s_pendNoPieces++;
        }
        /* a unit with no pose can still be an icon: its anchor, the slab and
           the gates below need only its position, its type and its owner */
        if (!pc && !tagpu_icon_on()) continue;
        int ix = pu->pos[0], iz = pu->pos[1], iy = pu->pos[2];
        float fx = (float)ix / 65536.0f, fz = (float)iz / 65536.0f, fy = (float)iy / 65536.0f;
        if (s_subpix && pc) {
            unsigned slot = pu->slot;
            if (slot < SPX_SLOTS) {
                SPX* e = &s_spx[slot];
                if (e->tc == 0 || e->x != ix || e->z != iz || e->y != iy) {
                    e->px = e->x; e->pz = e->z; e->py = e->y; e->tp = e->tc;
                    e->x = ix; e->z = iz; e->y = iy; e->tc = f->frame_counter;
                }
                spx_sample(slot, f->frame_counter, &fx, &fz, &fy);
            }
        }
        float ax = fx - (float)eyeX + (float)vpL;
        float ay = fy - fz * 0.5f - (float)eyeY + (float)vpT;
        /* THE SLAB TEST, on the drawn anchor AND on the unit's own position:
           the sub-pixel anchor trails the position by up to a sim step
           (spx_sample), and the reach bound keeps only the slab inside the
           packet's reach (tagpu_zoom.c) -- the world points its tables were
           built over (tagpu_packet_pub.c, table_reach) -- so both points are
           held to it. */
        int sx = wx - eyeX + vpL, sy = wy - wz / 2 - eyeY + vpT;
        if (ax < evpL - TAGPU_GATHER_MARGIN || ax > evpL + evw + TAGPU_GATHER_MARGIN ||
            ay < evpT - TAGPU_GATHER_MARGIN || ay > evpT + evh + TAGPU_GATHER_MARGIN ||
            sx < evpL - TAGPU_GATHER_MARGIN || sx > evpL + evw + TAGPU_GATHER_MARGIN ||
            sy < evpT - TAGPU_GATHER_MARGIN || sy > evpT + evh + TAGPU_GATHER_MARGIN)
            continue;
        int owner = pu->owner;
        /* the frame of a team-coloured face: the owner's chosen colour, which
           is the slot number only in a game that never picked another */
        int team = pu->logo != TAGPU_PK_LOGO_NONE ? pu->logo : owner;
        int cloaked = (pu->cloak & 4) != 0;
        int refused = 0;
        /* NO SOURCE, NO FOREIGN UNITS. Fog is never off for a player -- an
           inactive mode is an all-zero source, not a missing one -- so a frame
           without the source cannot say where the watched player sees, and
           drawing every unit in the packet would reveal the whole map's
           armies. Only the watched player's own are drawn until a source
           arrives -- and no radar dot either. */
        if (!s_fogHave && owner != watched) continue;
        if (cloaked && owner != watched) refused = 1;   /* enemies never see cloak */
        /* THE ENGINE'S OWN DRAW-LIST TEST, asked on the game thread, and the
           only sight test a unit gets here: HotUnits lists a foreign unit when
           ANY of four box points is in sight (0x465AC0 from 0x48BC56), and the
           engine then draws it whole -- the fog overlay 0x4848E0, painted after
           the units (0x469D8E), blackens and greys what lies in unexplored and
           grey cells. The shader's fog block does that per pixel (`q->fog`), so
           no anchor-tile test may stand in for it: one would hide a building
           whose corner is in sight, or clip it at the fog edge. It also refuses
           a submerged unit with no sonar contact, structures included, which
           the waterline clip below (path B only) would not. */
        else if (pu->flags & TAGPU_PK_U_UNSEEN) refused = 1;
        if (refused) {
            /* A RADAR DOT is exactly the minimap's dot (0x466DC0) restricted to
               the units this gather refuses: a radar or sonar contact
               (`+0x110 & 0x300`) with a model -- drawn as the logo's dot, or as
               a mod set's NONE picture (tagpu_icon_push), at every level under
               `radardots=always`, else under the icon distance rule. The game
               thread's pick (tagpu_zoom_radar_pick) asks these same gates of
               the engine's records, so a dot is hovered and ordered on as the
               minimap's is. */
            if ((st & ST_RADARSEEN) && pu->model_id) tagpu_icon_push(pui, pu, ax, ay, 0, 1);
            continue;
        }
        /* A UNIT IN ITS CARRIER'S HOLD (tagpu_pk_held) has no picture: no
           model, no shadow, no icon (tagpu_icon_frame) and no selection rect,
           which would frame nothing: the engine deselects what is loaded
           (0x48C9B0), but for an air pad's. Its radar dot above stays, as the
           minimap's does. */
        if (tagpu_pk_held(pu)) continue;
        /* THE ICON, and the model it may hide: cargo of a hidden unit is
           neither; a unit past the rule's distance gets its class icon; one
           whose model is smaller than that icon gets no NU at all -- no model,
           no shadow, no selection rect (BAR draws no footprint for an icon). */
        if (tagpu_icon_suppressed(pui)) continue;
        if (tagpu_icon_alpha(pui))
            tagpu_icon_push(pui, pu, ax, ay, shown_selected(pu) && (uiGates & 4), 0);
        if (tagpu_icon_hidden(pui)) continue;
        if (!pc) continue;
        /* sub-pixel evidence: with tagpu_spxlog.on present, log the emitted
           anchor of every SELECTED unit each present frame (60 Hz numeric
           filmstrip: subpix on = smooth fractions between sim steps) */
        if ((st & 0x10) && s_spxlog) {
            char b[96];
            _snprintf(b, sizeof b, "spx: f=%u fix=(%d,%d) a=(%.3f,%.3f)",
                      f->frame_counter, ix, iy, ax, ay);
            nlog(b);
        }
        if (nu == 0) pose_dump(pk, pu, pc, pu->piece_n);
        NU* n2 = &units[nu++];
        n2->pu = pu; n2->pw = NULL; n2->pc = pc; n2->nparts = pu->piece_n;
        n2->basePiece = pu->base_piece; n2->bturn = pu->bturn;
        n2->ax = ax; n2->ay = ay;
        n2->wx0 = fx; n2->wz0 = fy - fz * 0.5f;
        n2->wy = fz; n2->gnd = fz;          /* the ground under it, refined below */
        n2->yaw = pu->rot[1];
        n2->shadow = 0; n2->slant = 0; n2->lit = 0; n2->digSil = 0;
        /* build state: the engine's own staging for a unit under construction
           (build-state.md), the formulas of its blit-time effect 0x458DD0. */
        n2->nanoOn = s_nano &&
                     tagpu_r3d_nano_state(pu->nano, pu->id, pk->tick,
                                          &n2->nanoT, n2->nanoC, &n2->nanoWire);
        n2->waterT = -1e9f; n2->digT = -1e9f; n2->waterMode = 0;
        unsigned mask = 0;                    /* FBI booleans, from the packet */
        {
            if (pu->type_row != 0xFFFFu) {
                /* mirror the engine's shadow branch in the blit 0x459200
                   (shadows-cloak.md §3). ST_STRUCT units take the CACHED
                   SLANT SHADOW branch (Object3do+0x14), under that branch's
                   own gates -- noshadow, and the model-0-under-water skip at
                   0x4592D5; canhover/floater are NOT tested there. The rest
                   get the composite-derived silhouette, under the engine's FBI
                   gates. Both are ours: the engine blits neither on a Vulkan
                   launch (tagpu_owndraw.c). */
                mask = pu->def_mask;
                /* a digger never reaches the cached branch: path A tests the
                   structure bit first and then sends a digger to the
                   COMPLETED branch at 0x459324 (the digger test itself is
                   0x4592C8), path B tests digger before the structure bit
                   (0x4594D0) and clips a silhouette inline */
                n2->slant = (st & ST_STRUCT) != 0 && !(mask & UD_DIGGER);
                /* THE ENGINE'S LIT RASTERISER: 0x459C70 bakes a unit only when
                   the structure bit is set AND the option word's Shading bit
                   (bit 5) is (0x45873C, 0x45874A); everything else bakes plain,
                   with no shade. A digger structure is still a structure here --
                   the digger test decides the shadow branch, not this one. */
                n2->lit = (st & ST_STRUCT) != 0 && (pk->gfx_opt & 0x20u) != 0;
                if (n2->nanoOn)
                    n2->nanoT = tagpu_nanostage_on_base(n2->nanoT, (mask & UD_DIGGER) != 0);
                if (n2->slant) {
                    /* Nothing about the engine's own slant enters here: no
                       composite shows it. This field feeds
                       the `shKind` the hand-over carries; `tagpu_vk_unit.c`'s
                       shadow stages draw it, and the engine's own cached slant
                       is suppressed for exactly the frames that painter
                       reports having drawn (the structure-shadow gate
                       above). */
                    n2->shadow = !(mask & 0x02000000u);    /* noshadow          */
                    if (n2->shadow && pu->model_id == 0 &&
                        fz < (float)pk->sea_level)
                        n2->shadow = 0;
                } else if ((mask & UD_DIGGER) &&
                           (pu->flags & TAGPU_PK_U_DEPTHPLANE)) {
                    /* PATH B'S DIGGER BRANCH, 0x4594D8..0x45951D: tested at
                       0x4594D0, before the structure bit and before the
                       COMPLETED branch's TShadow and canhover|floater tests,
                       neither of which it applies -- silhouette, the ground
                       clip 0x4BA1B0(scratch, 0x7D) and no waterline erase,
                       then the shared blit. It is how a mod gives its
                       hovercraft a shadow (digger=1 on every hovercraft of
                       Escalation and TA Zero); path A's digger takes the
                       COMPLETED branch, the `else` below. */
                    n2->shadow = !(mask & 0x02000000u);    /* noshadow          */
                    n2->digSil = 1;
                } else {
                    n2->shadow = !(mask & 0x02000000u) &&  /* noshadow          */
                                 !(mask & 0x00081000u);    /* canhover|floater  */
                }
            }
        }
        /* waterline + digger clipping, PATH B only (composite has a depth
           plane -- the engine splits on frame+0x14 at 0x45927E; stationary
           path-A buildings are never clipped). Threshold is in vertex-height
           units: depth = vy + 0x32 <= (sea - alt) + 0x32  <=>  vy <= sea - alt.
           The altitude is the position's high word, whole units
           (0x459257 `movsx edx,[esp+0x42]`, subtracted at 0x45959F), as the
           height it is compared with is (tagpu_posedraw.c's VS).
           Enemy without the sonar bit: erased; own / sonar-seen: tinted.
           Digger: everything below the unit origin is erased. */
        {
            if (pu->flags & TAGPU_PK_U_DEPTHPLANE) {
                int sub = pk->sea_level - (int)(short)((unsigned)pu->pos[1] >> 16);
                if (sub > 0) {
                    int local = pk->local_player;
                    n2->waterT = (float)sub;
                    n2->waterMode = (owner != local && !(st & ST_SONAR)) ? 1 : 2;
                }
                if (mask & UD_DIGGER) n2->digT = 0.0f;
            }
        }
        /* A UNIT UNDER CONSTRUCTION CASTS THE SHADOW OF ITS WHOLE MODEL.
           Path B tests no build state on either branch (0x4594A9..0x4595E9,
           DISASSEMBLED): a mobile's silhouette is the full composite copied
           and blackened (0x45A470, 0x4B96A0), so it shows through the erased
           model; a structure's slant 0x45A790 has that composite's every
           non-key pixel punched out (0x4B9D70), so the ground under the model
           stays bare and only the lobe outside it darkens. The punch is the
           Vulkan pass's, from the same unstaged body (tagpu_vk_unit.c
           `record_stage`, RS_SHADOW). */
        n2->air = ((st & 3) != 1);
        n2->feat = 0;
        n2->mdBias = 0.0f;                    /* the cargo loop sets it */
        n2->sel = shown_selected(pu) && (uiGates & 4);
        if (n2->sel) nsel++;
        /* GROUND height under the unit (engine: GetPosHeight); terrain height
           byte = PLOT_MEMORY tile +0x04 (16-px grid).

           `gy` IS THE SCREEN-SPACE GROUND LINE. The engine blits a unit's shadow at
           `(sx + 0x85, groundY)` -- the ground height UNDER the unit, not the
           unit's own y -- so an aircraft's shadow lands on the terrain below
           it rather than under its hull. `gy - ay` is that shift in frame
           pixels and is what the hand-over carries as `shOffY`. A structure at
           rest has `gy == ay` and the shift is 0 — on a SLOPE too, only because
           the packet publishes the engine's own bilinear ground height
           (`GetPosHeight 0x485070`'s blend) rather than the nearest cell, with
           which it would hold on flat ground alone.

           `gnd` is the raw height byte, not a projection of it, and has no
           reader. */
        {
            float gy = ay;
            if (pu->flags & TAGPU_PK_U_GROUND) {
                int th = pu->ground_h;
                gy = fy - (float)th * 0.5f - (float)eyeY + (float)vpT;
                n2->gnd = (float)th;
            }
            n2->gy = gy;
        }
        n2->rel = (wy >> 4) - r0;
        n2->owner = owner; n2->team = team; n2->cloaked = cloaked;
    }

    /* A CARGO UNIT IS PART OF ITS PARENT'S SPRITE -- a unit being built in a
       factory, or one carried by a transport. The engine does not sort it
       against the parent at all: the blit's cargo loop (0x459646..0x4596DD)
       rebuilds the cargo composite, scaffolds it and Z-MERGES it into the
       parent's own scratch through 0x4B90A0, per pixel, by the two height
       planes offset by the position delta. Sorted as a separate sprite it
       lands on ITS OWN tile row instead -- measured on an ARM lab at world y
       1072 building a Hammer at 1068, one 16-unit row apart, so four whole
       depth keys behind the lab, which then covered it at every pixel it
       filled. So the cargo takes the parent's row and band, and the two models
       sort against each other by md, our intra-model view depth, with the
       merge's height offset added to the cargo's (`cargo_md_bias`): a unit
       hanging under a transport sits below it and is covered by it, as in the
       engine, and a unit on a factory pad, level with its factory, gets none.
       It is an APPROXIMATION of the merge rather than a port: md's z term has
       no counterpart there. A held member, which the engine's walk steps
       over (tagpu_pk_held), was not gathered. */
    for (int a = 0; a < nu; a++) {
        const TAGPU_PK_UNIT* parent = units[a].pu;
        int ci, guard = 0;
        if (!parent) continue;
        /* the chain, as PACKET indices the publisher resolved: every hop is a
           bounded index into the units table. The engine walk's own 64-hop
           guard is KEPT and is what terminates: a chain that loops back on
           itself anywhere — not only to its head — costs 64 iterations and
           stops, where a head test alone would not. */
        for (ci = parent->cargo_first; ci >= 0 && guard < 64; guard++) {
            const TAGPU_PK_UNIT* c = &pkUnits[ci];
            if (!tagpu_pk_held(c)) {
                for (int b = 0; b < nu; b++)
                    if (units[b].pu == c) {
                        /* THE CARGO CASTS NO SHADOW AND TAKES ITS PARENT'S
                           CLIPS: both paths blit the parent's shadow before
                           they walk its cargo (path A 0x459319/0x459353, its
                           walk 0x459415; path B 0x4595E9, its walk 0x459646),
                           and path B's waterline and digger clip run on the
                           merged scratch after the walk (0x4596EB..), by the
                           parent's sea test and def +0x241 at the parent's
                           origin. Both clips compare the merged plane, where a
                           cargo pixel holds its height plus ITS base plus the
                           altitude delta (cargo_md_bias), against a threshold
                           built on the PARENT's base (0x45971C..0x459722, and
                           0x7D at 0x45976E for a digger parent); so the
                           thresholds move into the cargo's own frame by the
                           altitudes' difference and the bases' difference. */
                        const float dy = (float)(depth_base(parent) - depth_base(c) -
                                                 cargo_dalt(parent, c));
                        units[b].shadow = 0;
                        units[b].digSil = 0;
                        units[b].waterMode = units[a].waterMode;
                        units[b].waterT = units[a].waterT > -1.0e8f
                                        ? units[a].waterT + dy : -1e9f;
                        units[b].digT = units[a].digT > -1.0e8f
                                      ? units[a].digT + dy : -1e9f;
                        units[b].rel = units[a].rel;
                        units[b].air = units[a].air;
                        units[b].mdBias = units[a].mdBias + cargo_md_bias(parent, c);
                        break;
                    }
            }
            ci = c->cargo_next;
        }
    }
    }

    /* ---- gather 3D wrecks from the sweep-rect tiles ----
       anchor tile: flags bit0 + live def with FeatureMask bit0 CLEAR ->
       wreck record holds the husk's Object3do + world pos; drawn at FEATURE
       depth (3+rel*4). The engine's own scratch-fake-unit draw paints nothing
       on a Vulkan launch (tagpu_owndraw.c). */
    if (s_armed && s_wrecks) {
        int mapW = pk->map_w16, mapH = pk->map_h16;
        const TAGPU_PK_WRECK* pkWrecks = tagpu_pk_wrecks(pk);
        if (mapW > 0 && mapH > 0 && mapW <= 4096 && mapH <= 4096) {
            /* THE HUSKS COME OUT OF THE PACKET. The publisher walked the
               feature grid for anchors whose def is a 3D wreck and copied the
               record's pose, so this pass does not follow tile -> def ->
               record -> Object3do on the render thread. The rect takes both
               axes off the ZOOM's rect, like the row range and the cull below —
               columns on the engine's viewport would stop wrecks at the
               unzoomed left and right edges while terrain, features and units
               carried on past them. */
            int tx0 = ((eyeX + (evpL - vpL)) >> 4) - 8;
            int tx1 = tx0 + (evw >> 4) + 16;
            int ty0 = r0, ty1 = r0 + rows;
            unsigned wi;
            if (tx0 < 0) tx0 = 0;
            if (ty0 < 0) ty0 = 0;
            if (tx1 > mapW) tx1 = mapW;
            if (ty1 > mapH) ty1 = mapH;
            for (wi = 0; wi < pk->n_wrecks && (unsigned)nu < ucap; wi++) {
                const TAGPU_PK_WRECK* pw = &pkWrecks[wi];
                const TAGPU_PK_PIECE* wpc;
                /* wreck record positions are 16.16 fixed-point (the engine
                   copies them straight into the scratch unit's +0x6A/6E/72
                   16.16 pos fields, then projects from the high words) — shift
                   to whole world units, exactly what the projection below and
                   the fog/rel maths expect. */
                int rx = pw->pos[0] >> 16;
                int rz = pw->pos[1] >> 16;
                int ry = pw->pos[2] >> 16;
                /* BY THE ANCHOR TILE, not the position: a
                   record's own position is near its tile but not inside it, so
                   filtering on the position would take a different set at the
                   rect's edge */
                if (pw->col < tx0 || pw->col >= tx1) continue;
                if (pw->row < ty0 || pw->row >= ty1) continue;
                wpc = tagpu_pk_pieces(pk, pw->piece_off, pw->piece_n);
                if (!wpc) continue;
                float ax = (float)(rx - eyeX + vpL);
                float ay = (float)(ry - rz / 2 - eyeY + vpT);
                if (ax < evpL - TAGPU_GATHER_MARGIN ||
                    ax > evpL + evw + TAGPU_GATHER_MARGIN ||
                    ay < evpT - TAGPU_GATHER_MARGIN ||
                    ay > evpT + evh + TAGPU_GATHER_MARGIN) continue;
                /* wreckage is remembered furniture: hidden only where the
                   map is unexplored, visible (darkened) in grey -- and hidden
                   everywhere on a frame with no source, which cannot say where
                   the map is explored (the unit gate's rule, below) */
                if (!s_fogHave) continue;
                if ((fogMode & 1) &&
                    (tagpu_fog_at(&s_fogSrc, rx, ry - rz / 2) & 1))
                    continue;
                NU* n2 = &units[nu++];
                n2->pu = NULL; n2->pw = pw; n2->pc = wpc; n2->nparts = pw->piece_n;
                n2->basePiece = pw->base_piece; n2->bturn = pw->bturn;
                n2->ax = ax; n2->ay = ay;
                n2->wx0 = (float)rx; n2->wz0 = (float)(ry - rz / 2);
                n2->wy = (float)rz; n2->gnd = (float)rz;
                n2->gy = (float)(ry - pw->ground_h / 2 - eyeY + vpT);
                n2->rel = (ry >> 4) - r0;
                n2->owner = 0; n2->team = 0; n2->cloaked = 0; n2->air = 0; n2->feat = 1; n2->sel = 0;
                n2->mdBias = 0.0f;
                /* THE ENGINE DRAWS A HUSK AS A STRUCTURE, through a scratch
                   unit each level load sets up (0x421FD3, 0x421FE2,
                   0x421FF2, DISASSEMBLED): the structure bit, so the lit rasteriser and
                   the cached slant shadow; model id 0, so no shadow below the
                   sea; a depth plane, so the waterline below; and the sonar
                   bit, so what is under water is tinted, never erased. Its
                   def flags are UnitInfo[0]'s, neither noshadow nor digger: the
                   load zeroes that row and sets 0x800000 alone
                   (0x42AAB3, 0x42AB02), and real types start at row 1. */
                n2->slant = 1;
                n2->shadow = rz >= (int)pk->sea_level;
                n2->digSil = 0;
                n2->lit = (pk->gfx_opt & 0x20u) != 0;
                /* units[] is static and only nu resets per frame, so a field
                   left unwritten here is last frame's, and every field a wreck
                   does not set has to be cleared here rather than assumed. */
                n2->yaw = 0;
                n2->waterT = -1e9f; n2->digT = -1e9f; n2->waterMode = 0;
                if ((int)pk->sea_level > rz) {
                    n2->waterT = (float)((int)pk->sea_level - rz);
                    n2->waterMode = 2;
                }
                /* ...and the nanoframe group, for the same reason: a wreck on
                   an index that held a unit under construction would inherit
                   nanoOn = 1 and be staged and wire-drawn as one. */
                n2->nanoOn = 0; n2->nanoT = 0.0f; n2->nanoWire = 0.0f;
                n2->nanoC[0] = n2->nanoC[1] = n2->nanoC[2] = 0.0f;
                nwr++;
            }
        }
    }
    /* THE WORLD AT THE DEVICE'S RESOLUTION (gui-renderer.md 13.1).
       Otherwise the supersampled buffer is box-resolved back down to the GAME
       resolution and the composite then stretches that into the letterboxed
       viewport -- so at k > 1 the extra samples are thrown away and the world
       reaches the screen at the engine's resolution, upscaled.
       When the viewport is wider than the engine's screen, pick `ss` to reach
       the device resolution instead and composite from the supersampled buffer
       directly, skipping the resolve.

       DECIDED HERE, ABOVE `fv`, AND NOT LOWER DOWN. Every pass that draws into
       this frame has to agree about how many samples a game pixel is: the fx
       and marker passes take it from `fv.ss`, and `TAGPU_GLSL_SCAF_TEST`
       divides gl_FragCoord by it to find the game pixel. Raised AFTER `fv.ss` is set, at ceil(k) > 2 they would disagree
       and the scaffold test would address a texel 1.5x out (invisible at
       k = 1.5, where ceil(k) is 2 and the two happen to match).

       AT k = 1 NONE OF THIS APPLIES -- `devres` stays 0, `ss` stays 2, the
       resolve runs and the composite reads the resolved texture, so every
       measurement taken at 1:1 (the parity md5 included) is untouched.
       Past TAGPU_SS_MAX the source would fall BELOW the destination and the
       composite would blur it, so devres is refused there rather than capped
       into a stretch. */
    int ss = s_ss ? 2 : 1;
    int devres = 0;
    if (s_ss && s_devres && f->vp_w > gw && gw > 0) {
        int need = (f->vp_w + gw - 1) / gw;          /* ceil(vp_w / gw) = ceil(k) */
        if (need <= TAGPU_SS_MAX) {
            if (need > ss) ss = need;
            devres = 1;
        }
    }
    /* ...AND PUBLISHED HERE, ONE LINE BELOW THE DECISION, so that the Vulkan
       backend sizes its offscreen world target from the SAME number rather than
       recomputing `s_ss ? 2 : 1` on its own side. The paragraph above is the
       whole argument for why that matters, and it applies verbatim to the
       backend.

       THE RECT IS THE FRAME'S OWN VIEWPORT, TRANSLATED BY THE HUD SHIFT
       (gui-renderer.md 22.6). Under HUD scale the engine draws the world into
       [128, R] x [32, B] of its surface and the player sees it at
       [128s, W) x [32s, H - 32s): the pointer map subtracts that vector on the
       way in (tagpu_hud_to_engine) and the GUI composite subtracts it when it
       samples the world region, so the world block has to land by the same
       vector or every world thing -- the build square, a unit under a click --
       sits (128s - 128, 32s - 32) game px from the pointer. The vector is in
       game px and this rect is in device px, hence the k. The block's far
       edges then hang past the window by the same amount: that is the
       engine's own right inset and bottom bar, which hold no world, and
       tagpu_vk_world_record clips them with the scissor. */
    {
        TAGPU_WORLDTGT w;
        int hdx, hdy;
        /* zeroed: the game's world has no scissor of its own (`clip` 0) */
        memset(&w, 0, sizeof w);
        w.gw = gw; w.gh = gh; w.ss = ss; w.devres = devres;
        w.vx = f->vp_x; w.vy = f->vp_y; w.vw = f->vp_w; w.vh = f->vp_h;
        if (tagpu_hud_shift(&hdx, &hdy) && gw > 0 && gh > 0) {
            w.vx += (int)(((long long)hdx * f->vp_w + gw / 2) / gw);
            w.vy += (int)(((long long)hdy * f->vp_h + gh / 2) / gh);
        }
        w.frame = f->frame_counter;
        s_wt = w; s_wtHave = 1;
    }
    /* ---- effects gather (projectiles, explosions, debris, particles) ---- */
    TAGPU_FXVIEW fv;
    /* asked before the effects gather, which needs the answer (`modelsOn`) */
    int pdReady = tagpu_posedraw_ready();
    int nfx = 0, nfeat = 0, nterr = 0;
    /* THE VIEW IS FILLED WHATEVER IS ARMED, and only the GATHERS are gated:
       they read `fv` and each of them is gated separately, so a fill inside a
       gate is one re-gating away from a reader of UNINITIALISED STACK. Forty
       stores on a path that already walks every unit is not worth gating. */
    {
        fv.eyeX = eyeX; fv.eyeY = eyeY;
        fv.packet = f->packet;
        fv.vpL = vpL; fv.vpT = vpT; fv.vw = vw; fv.vh = vh; fv.scafOn = scafOn;
        fv.evpL = evpL; fv.evpT = evpT; fv.evw = evw; fv.evh = evh;
        fv.gw = gw; fv.gh = gh; fv.ss = ss; fv.fogMode = fogMode;
        fv.devPx = (gw > 0 && f->vp_w > 0) ? (float)f->vp_w / (float)gw : 1.0f;
        fv.devres = devres;
        /* THE MAP EDGE, one answer for every gather in the frame, and
           mirrored only while the feature pass holds the level's features
           when it draws features at all (tagpu_feat_mapfeat_sync): ground and
           trees appear together or not at all. */
        fv.mirror = s_mirror > 0 && tagpu_feat_mapfeat_sync(f->packet, s_mirror > 0);
        fv.zoom = s_zoom;
        fv.zoomCx = (float)vpL + (float)vw * 0.5f;
        fv.zoomCy = (float)vpT + (float)vh * 0.5f;
        fv.encFx = encFx; fv.encStep = encStep;
        fv.modelCap = fxBound;
        /* THE MODELS NEED THE POSED PASS AND THE VULKAN UNIT PASS, which
           records them with the units and draws them: where either cannot,
           every record with a model is taken back whole (tagpu_fx.c) rather
           than drawn without it, and every other effect draws. The unit pass
           is told what will stand this frame down, as far as it is known
           here, so a frame it will not draw loses its models alone. Asked
           only when the posed pass is ready. */
        fv.modelsOn = 0;
        if (pdReady) {
            TAGPU_VKFXASK ask;
            ask.shadowOn = tagpu_posedraw_shadow_on();
            ask.otherDraws = tagpu_posedraw_other_forecast();
            ask.fogWant = fogMode & 1;      /* a model samples it then (`q.fog`) */
            ask.fogCarried = s_fogHave;    /* the slot's fog image holds it */
            ask.scafOn = scafOn ? 1 : 0;
            tagpu_posedraw_mirrors(&ask.atlas, &ask.atlasDim, &ask.pal, &ask.shadeK);
            fv.modelsOn = tagpu_vk_unit_fx_ready(&ask);
        }
        fv.depthScale = depthScale;
        /* particle layer n -> depth key, from the ten 0x471F90 call sites
           (terrain-depth.md 3): 0..4 before any unit row (under everything
           the row sweep and the scaffold stamp), 5/6 after the row sweep and
           before the projectiles (above the last row key fxKey-2.2, below
           the effects band from fxKey-1.5), 7 after the explosions (above the
           band), 8 after the airborne sweep, 9 before the fog */
        {
            /* layers 0..2 are drawn before the flat-feature pre-pass and 3..4
               after it, so the flat band (0.40..0.50, tagpu_feat.c) sits
               between them */
            int L;
            for (L = 0; L <= 2; L++) fv.encLayer[L] = 0.30f;
            fv.encLayer[3] = fv.encLayer[4] = 0.60f;
            fv.encLayer[5] = fv.encLayer[6] = fxKey - 2.0f;
            fv.encLayer[7] = encFx + fxBand + 0.5f;
            fv.encLayer[8] = airKey + 3.0f;
            fv.encLayer[9] = airKey + 5.0f;
        }
        fv.fog = fogMode ? &s_fogSrc : NULL;
        fv.r0 = r0; fv.rows = rows;
        fv.frame_counter = f->frame_counter;
    }
    /* after tagpu_icon_frame: a unit this frame draws as an icon has no readout (tagpu_icon_hides) */
    tagpu_buildtime_frame(&fv, s_armed && markOn && s_wtHave ? &s_wt : NULL);
    if (fxOn || sfxOn || featOn || terrOn || markOn) {
        /* terrain first (the frame's far plane), then features: they own the
           depth the units are tested against */
        if (terrOn) nterr = tagpu_terr_gather(&fv);
        if (featOn) nfeat = tagpu_feat_gather(&fv);
        if (fxOn || sfxOn) nfx = tagpu_fx_gather(&fv);
        if (markOn) tagpu_mark_gather(&fv);   /* the CALL fills the hand-over */
    }
    /* NEVER return early while we own the terrain: the engine's frame is a
       flat key fill inside the viewport, and only the composite below turns it
       back into a picture. tagpu_terr_gather hands the draw back on any bail,
       so nterr == 0 usually means the engine is painting terrain again — but a
       hard bail (no atlas, bad map pointer) can leave a key-filled frame with
       nothing of ours to cover it, and that frame still has to be composited. */
    int terrOwned = tagpu_terrown_filled();
    if (nu == 0 && nfx == 0 && nfeat == 0 && nterr == 0 && !markOn && !terrOwned) return;

    /* THE POSE VIEW IS THE GATHER'S. Every number in it comes from a local
       assigned well above this line -- the viewport, `gw`/`gh`, `s_zoom`,
       `depthScale`, `ss`, `scafOn` and the Classic++ light.
       It is stored in `s_pv`, which the unit hand-over
       and the build ghost's dependency check both read. */
    {
        TAGPU_PDVIEW pv;
        const TAGPU_LIGHT* L = tagpu_classicpp_light();
        memset(&pv, 0, sizeof pv);
        pv.game[0] = (float)gw; pv.game[1] = (float)gh;
        pv.zoom = s_zoom;
        pv.zoomC[0] = (float)vpL + (float)vw * 0.5f;
        pv.zoomC[1] = (float)vpT + (float)vh * 0.5f;
        pv.depthScale = depthScale;
        pv.ss = (float)ss;
        pv.scafOn = scafOn ? 1 : 0;
        pv.scafP[0] = (float)vpL; pv.scafP[1] = (float)vpT;
        pv.scafP[2] = (float)vw;  pv.scafP[3] = (float)vh;
        pv.sun[0] = L->unitSun[0]; pv.sun[1] = L->unitSun[1]; pv.sun[2] = L->unitSun[2];
        pv.amb = L->amb;
        pv.norm = 1.0f / L->unitLevel;
        pv.shNeutral = tagpu_r3d_shade_neutral();
        s_pv = pv;
        /* the build ghost's dependency, made checkable: its pass may only draw
           in a frame this ran (see ghost_record) */
        s_pvFrame = f->frame_counter;
    }



    /* ---- build geometry (body); shadow reuses it with an offset ---- */




    int i;
    /* the units the POSED program draws, and their poses. `pdix[i]` is the
       unit's entry or -1; a posed unit contributes no vertices to the shared
       stream, so its firstv range is empty and every CPU draw over it is a
       no-op. */
    static TAGPU_PDUNIT* pdu;
    static unsigned pduCap;

    /* THE FRAME'S POSE ARENA, sized to the PIECES gathered this frame
       (gpu-posing.md §4, "the budget"): a posed unit's pose is `bg->nparts`
       pieces, and the bake matches its cache entry on the unit's own
       `nparts`, so the sum below is exactly what the loop can ask for. At the
       design point that is 15 001 units at stock's worst model (36 pieces,
       ARMSCORP/CORSCORP), 26 MB of pose. The rest-block degradation below is
       what an allocation that failed costs: the unit draws at rest, it never
       drops out of the scene. */
    static float* pdPose;
    static unsigned char* pdShaded;
    static unsigned char* pdPvis;
    static unsigned pdPoseCap, pdShadedCap, pdPvisCap;
    static int saidRest;
    int npd = 0, pdPoseN = 0, pdShadedN = 0;
    int pdPoseMax = 0, pdShadedMax = 0;
    /* the effects models the gather rasterised, drawn in the unit window
       below. `nfx` gates the count: a gather that did not run this frame left
       the previous frame's list standing. */
    const int nfxm = nfx ? tagpu_fx_nmodels() : 0;
    {
        unsigned pieces = 0;
        int ok;
        for (i = 0; i < nu; i++)
            if (units[i].nparts > 0) pieces += (unsigned)units[i].nparts;
        ok = grow_room((void**)&pdu, &pduCap, (unsigned)nu, sizeof(TAGPU_PDUNIT));
        if (!ok) {
            if (!saidListGrow) {
                saidListGrow = 1;
                nlog("native: the posed-unit list would not grow to the gather - "
                     "the unit hand-over is refused while that is true");
            }
            tagpu_posedraw_uncarried();
        }
        if (grow_room((void**)&pdPose, &pdPoseCap, pieces * 12u, sizeof(float)) &&
            grow_room((void**)&pdShaded, &pdShadedCap, pieces, 1) &&
            grow_room((void**)&pdPvis, &pdPvisCap, pieces, 1)) {
            pdPoseMax = (int)pdPoseCap;
            pdShadedMax = (int)(pdShadedCap < pdPvisCap ? pdShadedCap : pdPvisCap);
        }
    }
    /* ---- THE CLASSIC HARD SHADOW'S POLICY, DECIDED ONCE PER FRAME ----------
       Everything the decision reads is engine state or a lever, and a Vulkan
       pass may read neither (tagpu_vk_pass.h), so it is settled here and the
       hand-over carries one `shKind` per unit.

       THE ENGINE'S OWN OPTION WORD IS THE OUTER GATE, and it is read from the
       frame PACKET's copy rather than across the threads -- `pk->gfx_opt` is
       `TA+0x37F06` as the publisher took it (tagpu_packet.h), the same copy the
       marker pass reads `damagebars` out of. Bit 2 "Shadow" is the master: a
       player who turns Shadows off in TA's own Options gets none from us
       either. Bit 3 "TShadow" is the SILHOUETTE's alone -- the engine tests it
       only on the completed-unit branch, at `0x459324 shr al,0x3 / test al,1`,
       and never on the structure branch, so a structure's slant survives it. Bit 4 "FShadow" is the
       FEATURE pass's and is not touched here.

       THE SHADOWS KEY IS THE INNER ONE, in both presets. `shadows=2` (HARD)
       is the engine's own pair and is the shipped default; `shadows=1` (SOFT)
       asks for the map-anchored depth map instead, which has no producer --
       see `shadow_defaults()` in tagpu_classicpp.c, which says why and is why
       HARD is the default and a persisted `1` is read as HARD. `shadows=0`
       draws neither. The render-options menu's Shadows row writes this key
       and the engine's option bits together (tagpu_menu.c), so the two agree
       under either preset. */
    const TAGPU_LIGHT* cppL = tagpu_classicpp_light();
    const int hard = cppL->shadows == TAGPU_SHADOWS_HARD;
    /* `shadows=0` needs no term of its own: it makes `hard` false and
       `airDrop` false, so the test below admits nothing. */
    const int airDrop = cppL->airshadow == TAGPU_AIRSHADOW_DROP &&
                        cppL->shadows != TAGPU_SHADOWS_OFF;
    const unsigned gfx = pk->gfx_opt;
    /* tagpu_posecrc.on: one line per unit per SIM TICK. Per FRAME would be two
       identical lines per tick at 60 fps and sixteen on a fast machine, which
       buries the transitions the join is looking for. */
    static unsigned crcTick = 0xFFFFFFFFu;
    unsigned crcNow = 0;
    int crcLog = 0;
    if (s_poseCrcOn) {
        crcNow = pk->tick;
        if (crcNow != crcTick) { crcTick = crcNow; crcLog = 1; }
    }
    /* selection rects handed to the marker pass this frame -- the pass
       decides whether they are ours (`tagpu_mark_emit_selbox`) and says 0
       when not, so this reads 0 under `noselbox` or `passive` */
    int nselDrawn = 0;
    for (i = 0; i < nu; i++) {
        /* airborne units draw in a second, un-rowed sweep above everything
           (terrain-depth 3.3) -> the air band above the effects band; wrecks
           sit at FEATURE depth (3+rel*4, terrain-depth 3.4) */
        float encBase = units[i].air ? airKey
                      : (units[i].feat ? 3.0f : 1.0f) + (float)units[i].rel * 4.0f;
        /* THE SELECTION RECT, here because this is where the unit's depth key
           is decided, and ahead of every `continue` below: the engine draws
           the rect whether or not the body can be (0x46A530 has no model
           test, and a body the bake refuses is not a unit that was not
           selected). `sel` already carries the SelBoxes gate (ui_gates bit 2). */
        /* A REPLAY'S RECORDED SELECTION is the same rect in the recording
           player's colour (PK_UNIT.rsel, tagpu_replay.c THE OVERLAYS), the
           lowest player's when several selected the unit; the viewer's own
           selection keeps the engine's colour and wins. Not behind SelBoxes:
           the overlay has its own switch, which the game thread applied. The
           mask keeps the index inside ov_col's ten rows. */
        if (markOn && units[i].pu &&
            (units[i].sel || (units[i].pu->rsel & ((1u << TAGPU_PK_OV_PLAYERS) - 1u)))) {
            unsigned rs = units[i].pu->rsel & ((1u << TAGPU_PK_OV_PLAYERS) - 1u);
            int col = units[i].sel ? pk->gui_col[SELBOX_COLIDX]
                                   : pk->ov_col[__builtin_ctz(rs)];
            nselDrawn += selbox_emit(pk, units[i].pu, units[i].ax, units[i].ay,
                                     units[i].wy, units[i].wx0, units[i].wz0,
                                     encBase, depthScale, vpL, vpT, col);
        }
        /* NOTHING IS RE-READ: the pose, the composite rect and every field
           below are a COPY the game thread made, in our own memory, valid for
           the whole frame. */
        {
            /* THE POSED PROGRAM IS THE PATH. This unit is drawn out of its
               type's baked buffers with its pose in a uniform block, and no
               vertices are built for it here at all; nothing below reads
               `prim+0x22`.

               There is nowhere to fall back to, so every condition that would
               refuse DEGRADES inside the unit (gpu-posing.md §4, "the
               refusal ledger"):

                 - the frame's pose arena full  -> the unit draws AT REST, from
                   one shared identity block that costs no arena, so the
                   degradation cannot itself fail;
                 - a piece the walk cannot place -> that PIECE at rest, inside
                   a unit that is otherwise posed (`posed_pose`);
                 - the type will not bake at all -> nothing is drawn for it,
                   which is a model past TAGPU_PBMAXPIECE pieces or PB_MAXVERT
                   vertices, logged once per model by the bake, and the one honest drop.

               `pdu` was grown to `nu` above and every unit here takes
               exactly one slot, so `npd < nu <= pduCap`; the test is what
               holds that when the grow failed and the hand-over is refused. */
            if ((unsigned)npd >= pduCap) continue;
            const TAGPU_PBGEOM* bg; const TAGPU_PBMAT* bm;
            if (!pdReady) continue;
            /* which of its animated faces show their current frame: the unit's
               class out of the packet, against the packet's frame table. A wreck
               (no `pu`) takes frame 0 on every face */
            TAGPU_PBANIM an;
            an.flags = units[i].pu ? units[i].pu->flags : 0u;
            an.tab = tagpu_pk_anims(pk); an.n = pk->anim_n;
            if (!tagpu_posebake_unit(units[i].pc, units[i].nparts, units[i].team, 0, &an, &bg, &bm) ||
                bg->nparts <= 0 || bg->count[TAGPU_PB_BODY] <= 0) {
                continue;
            }
            {
                TAGPU_PDUNIT* q = &pdu[npd];
                int np = bg->nparts;
                /* THE DEGRADATION, and it is chosen before anything is
                   written: past the arena the unit takes the shared rest
                   block instead of a slice of it. `s_poseRestBlock` is
                   TAGPU_PBMAXPIECE identities, filled once, never written
                   again — so this path allocates nothing and the unit draws
                   with its animation frozen for the frame rather than not
                   drawing. */
                int fits = pdPoseN + np * 12 <= pdPoseMax &&
                           pdShadedN + np <= pdShadedMax;
                memset(q, 0, sizeof *q);
                q->geom = bg; q->mat = bm;
                if (fits &&
                    posed_pose(units[i].pu, units[i].pc, units[i].bturn, units[i].basePiece,
                               bg, pdPose + pdPoseN,
                               pdShaded + pdShadedN, pdPvis + pdShadedN)) {
                    q->pose   = pdPose + pdPoseN;
                    q->shaded = pdShaded + pdShadedN;
                    q->pvis   = pdPvis + pdShadedN;     /* same stride and slot */
                    pdPoseN += np * 12;
                    pdShadedN += np;
                    if (crcLog && s_poseCrcIn) {
                        char cb[128];
                        _snprintf(cb, sizeof cb,
                                  "posecrc: tick=%u o3=%08X np=%d in=%08lx out=%08lx raced=%u",
                                  crcNow, units[i].pu ? units[i].pu->o3_key
                                                      : (units[i].pw ? units[i].pw->o3_key : 0u), np,
                                  s_poseCrcIn, s_poseCrcOut, s_poseCrcRaced);
                        cb[sizeof cb - 1] = '\0';
                        nlog(cb);
                    }
                } else {
                    q->pose   = s_poseRestPose;
                    q->shaded = s_poseRestShaded;
                    q->pvis   = s_poseRestVis;
                    if (!fits && !saidRest) {
                        saidRest = 1;
                        nlog("native: the pose arena would not grow to this frame's "
                             "pieces - units past it draw at rest");
                    }
                }
                q->npose = np;
                q->ax = units[i].ax;   q->ay = units[i].ay;
                q->wx0 = units[i].wx0; q->wz0 = units[i].wz0;
                q->enc = encBase;
                q->mdBias = units[i].mdBias;
                q->alpha = units[i].cloaked ? 0.5f : 1.0f;
                /* greyed in grey cells and cut away in unexplored ones, as the
                   overlay 0x4848E0 paints over the engine's units: whether the
                   unit draws at all was the gather's per-unit question, so
                   uFog bit1 (hide in grey) is never set for one */
                q->fog = fogMode & 1;
                q->waterT = units[i].waterT;
                q->digT = units[i].digT;
                q->waterMode = units[i].waterMode;
                q->nanoOn = units[i].nanoOn;
                q->nanoT = units[i].nanoT;
                q->nanoC[0] = units[i].nanoC[0];
                q->nanoC[1] = units[i].nanoC[1];
                q->nanoC[2] = units[i].nanoC[2];
                q->nanoWire = units[i].nanoWire;
                q->cast[0] = 0.0f; q->cast[1] = 0.0f; q->cast[2] = 1.0f;
                q->lit = units[i].lit;
                /* THE HARD SHADOW. `units[i].shadow` already carries the
                   engine's per-unit refusals -- noshadow, canhover|floater for
                   a mobile, the model-0-under-water skip for a structure --
                   and `units[i].slant` says which of the blit's branches it
                   takes; `digSil` is path B's digger branch, which draws its
                   silhouette without the TShadow bit. What is added here is
                   the frame-level policy.

                   `hard || (air && airDrop)`, whole: under Classic++ at `shadows=1` the only Classic
                   shadow that still draws is an aircraft's silhouette under
                   `airshadow=drop`, and an aircraft is never a structure, so
                   that clause can only ever admit a silhouette. */
                q->shKind = TAGPU_PDSH_NONE;
                q->shOffY = 0.0f;
                if (units[i].shadow && (gfx & 4) &&
                    (hard || (units[i].air && airDrop))) {
                    if (units[i].slant) q->shKind = TAGPU_PDSH_SLANT;
                    else if ((gfx & 8) || units[i].digSil) q->shKind = TAGPU_PDSH_SIL;
                    if (q->shKind != TAGPU_PDSH_NONE)
                        q->shOffY = units[i].gy - units[i].ay;
                }
                npd++;   /* the count is live: the hand-over and the bail read it */
            }
        }
    }
    /* npd belongs in this test, and urgently: an ordinary unit is drawn out
       of its type's bake, so without it a frame of nothing but units -- every
       unit in the game, on a map with our terrain off -- would return here
       having drawn none of them. */
    if (npd == 0 && nfx == 0 && nfeat == 0 && nterr == 0 &&
        !markOn && !terrOwned) return;

    /* THE HAND-OVER IS THE END OF THIS FUNCTION, UNCONDITIONALLY. */

    /* WHETHER TERRAIN IS CLIPPED TO THE VIEWPORT IS THE PASS'S DECISION, and
       this line is where it is said. The engine clips unit blits to the
       viewport rect and this pass matches it; the hand-over carries that as
       `scissorOn` and tagpu_vk_terr.c's `terr_scissor` honours it. Left 0,
       that pass draws terrain over the whole frame instead of the viewport. */
    s_scissorOn = 1;
    /* IN THE WORLD'S ORDER: terrain is the bottom layer and the features
       follow it, which is the order tagpu_vk.c records the passes in. Each
       Vulkan pass owns its own blend state, so there is nothing to set here. */
    if (nterr) tagpu_terr_render(&fv);
    if (nfeat) tagpu_feat_render(&fv);
    /* the effects are the LAST of the world, after the features and the
       units -- the order tagpu_vk.c records in. */
    if (nfx) tagpu_fx_render(&fv);
    /* THE MARKERS ARE THE FRAME'S TOP LAYER, above the world and below the
       UI -- where tagpu_vk.c records them. `markOn` rather than a vertex count, because this pass's own
       heartbeat has to run even on a frame with no markers: without it the
       watchdog reads a dead pass and hands the draw back to the engine. */
    if (markOn) tagpu_mark_render(&fv);
    /* THE RANGE RINGS, recorded between the world and the markers
       (tagpu_vk_range.h); every frame, so a frame with none publishes none */
    tagpu_range_render(&fv);
    /* AND THE UNIT PASS, last of the world's five (below the heartbeat):
       `begin` opens the recording window and arms the A/B, `unit` records
       each pose, `end` publishes -- which is the whole of the hand-over. */
    /* THE PASS'S HEARTBEAT. It reports what was handed OVER rather than what
       was drawn, which is the only thing this pass decides. */
    if ((f->frame_counter % 300) == 0) {
        char hb[384];
        unsigned held, paused, back, levelHeld; int heldMax;
        tagpu_zoom_reach_held(&held, &heldMax, &paused, &back, &levelHeld);
        _snprintf(hb, sizeof hb,
                  "native: vulkan lane handed over frame %u: terr=%d feat=%d "
                  "fx=%d mark=%d units=%d posed=%d sel=%d/%d selcache=%d full=%u "
                  "fog=%dx%d out=%u held=%u/%dpx paused=%u back=%u reachheld=%u "
                  "floor=%.4f nopieces=%u",
                  f->frame_counter, nterr, nfeat, nfx, markOn ? 1 : 0, nu, npd,
                  nselDrawn, nsel, s_nsbox, s_sboxFull,
                  s_fogHave ? s_fogSrc.w : 0, s_fogHave ? s_fogSrc.h : 0,
                  s_fogOut, held, heldMax, paused, back, levelHeld,
                  (double)tagpu_zoom_floor(), s_unitNoPieces);
        hb[sizeof hb - 1] = 0;
        nlog(hb);
    }
    /* THE EFFECTS MODELS RIDE THE UNITS' WINDOW, after every unit: runs the
       effects gather rasterised (tagpu_fxmodel.h), drawn by the unit program
       in the Vulkan pass's effects stage. Everything that makes one an effect
       rather than a unit is here: the band key it was given, fog taken at its
       anchor and hiding in grey as the effects' sprites do, and nothing else
       -- no face shade (the neutral row, which is 1.0), no waterline, no
       digger clip, no nanoframe, and no shadow either cast or received:
       neither effects draw does any of that (0x46BAE0, 0x4211D0).

       A MODEL THE HAND-OVER CANNOT CARRY IS NOT DROPPED ALONE. The records are
       exactly the models the effects' hand-over counts (`nmodels`), and the
       Vulkan effects pass draws nothing on a frame the unit pass is not
       drawing all of them -- so a model lost here takes every effect of the
       frame with it rather than leaving its record's sprites standing
       without it. */
    if (npd || nfxm) {
        int k;
        unsigned nrun = 0;
        const TAGPU_FXRUN* runs = tagpu_fxmodel_runs(&nrun);
        tagpu_posedraw_begin(&s_pv);
        for (k = 0; k < npd; k++) tagpu_posedraw_unit(&pdu[k]);
        for (k = 0; k < nfxm; k++) {
            const TAGPU_FXMODEL* m = tagpu_fx_model(k);
            TAGPU_PDFX q;
            if (!m) break;
            q.runs = (const float*)runs; q.nrunAll = nrun;
            q.run0 = m->run0; q.nrun = m->nrun;
            q.wx0 = m->wx; q.wz0 = m->wz;
            q.enc = m->enc;
            q.fog = (fogMode & 1) | 2;
            tagpu_posedraw_fx(&q);
        }
        tagpu_posedraw_end();
    }
    /* AND THE BUILD GHOST, in its own window after the units'. It is AFTER
       on purpose and not merely by habit: ghosts blend with each other and
       with what they sit on, so they are recorded last. `_begin`/`_end` is a
       window
       rather than a frame (tagpu_posedraw.h), and with no posed unit on
       screen this is the first and only one. */
    ghost_record(pk, f->frame_counter, eyeX, eyeY, vpL, vpT, r0,
                 evpL, evpT, evw, evh);

    /* THE WORLD ON SCREEN IS OURS, AT OUR ZOOM -- SAY SO, so that the input
       path starts unzooming and the wheel has something to be live over
       (tagpu_zoom.h). Without this line `s_live` is never raised and every
       notch is refused with "no zoomed world on screen".

       THE RECT IS THE TRUE VIEWPORT AND NOT THE EFFECTIVE ONE. `pk->vp[]` is
       the engine's own 1x world rect as the GAME thread published it -- the
       screen region the world is drawn in, which does NOT move or grow with
       the zoom -- while `evpL/evw` is the wider slab the gathers read from at
       zoom < 1 and is not a screen rect at all. Publishing the true one is
       what gives the wheel its two halves for free: over the side panel or a
       dialog a notch is refused (`in_viewport` fails), and at zoom < 1 the
       outer ring is INSIDE this rect, so a notch out there still works.

       AND IT IS THE SPACE THE MESSAGE CARRIES. `tagpu_zoom_wheel` compares its
       `lparam` against this rect and that lparam is game-space, which is what
       `pk->vp[]` is too; the letterbox and any window scale are already off it
       by the time either door is reached. The Vulkan composite's own rect
       (`TAGPU_WORLDTGT.vx/vw`, frame pixels) is the same region in the OTHER
       space and must not be used here.

       THE GATE IS THIS FUNCTION'S OWN PREAMBLE, established rather than
       re-tested: reaching this line means a packet exists and `pk->in_game`
       is set, the viewport passed its 64..16384 bound, the predicted eye
       resolved, and at least one world pass was armed -- every one of those
       is an early `return` above. A menu, a game not yet loaded, a teardown
       and a fully disarmed pass therefore publish NOTHING, and
       `tagpu_zoom_frame_end` takes the transform back to 1:1 on the very next
       frame that does not reach here, or once a lane's rebuild has ended
       (`tagpu_zoom_lane_retrying`, bounded in frames). The claim cannot latch. */
    tagpu_zoom_publish_view(vpL, vpT, vw, vh);
}

/* The pose oracle, armed by tagpu_posedump.on (self-deleting): a one-shot
   numeric dump of the engine's per-piece pose for the first owned unit — its
   rest offset, MOVE delta and TURN triple, its raw node verts against the
   engine's own posed vbuf, and `err=`, the largest disagreement in model units
   between those posed verts and what pose_accum_body() reconstructs from the
   fields. That last number is the whole point: it is how the transform
   convention was solved in the first place (research/notes/model-import.md),
   and it is how a unit whose script does something no sample covered — a piece
   MOVEd, two turn axes at once — says so, instead of just rendering slightly
   wrong. err should read 0.00. */
/* THE ENGINE'S POSED VERTEX BUFFER IS NOT READ HERE: PrimitiveStruct+0x22 is
   rewritten in place, inside the Object3do that FreeObjectState can take away
   mid-frame. `tools/tacob pose-check` diffs tacob's own reconstruction against
   the FIELDS printed below (the rest offset, the COB move and turn, the
   visibility bit), and `tagpu_posecrc.on` watches the matrices this pass hands
   the GPU. The `err=` column is an open gap: recovering it wants the posed
   buffer copied into the packet under the trigger, which is a table nothing
   else would use. */
static void pose_dump(const TAGPU_PACKET* pk, const TAGPU_PK_UNIT* u,
                      const TAGPU_PK_PIECE* pc, int nparts)
{
    if (GetFileAttributesA("tagpu_posedump.on") == INVALID_FILE_ATTRIBUTES) return;
    DeleteFileA("tagpu_posedump.on");
    static HPOSE h;                        /* see HPOSE: not a 17 kB local */
    /* THE BODY TURN IS ALL THREE WORDS, AND IT IS THE CACHED COPY. The compose
       folds `o3+0x18/+0x1A/+0x1C` into the base piece's own turn at 0x45B0DB
       -- +0x18 onto the Z word, +0x1A (the heading) onto Y, +0x1C onto X -- so
       a reconstruction that applies the heading alone is short a bank and a
       pitch, and on ordinary ground the terrain's tilt puts tens of degrees
       there (three parked ARMSTUMPs read -22.1, -30.7 and +1.8 degrees of
       +0x68). Rotating model space by `unit+0x66` alone leaves exactly the
       residual the eight fixtures recorded -- not any staleness in the vertex
       buffer; recovered from the fixtures' own base pieces 2026-09-08, every
       class to exactly 0.
       `bt` is therefore built exactly as recon_begin builds it. `err=` is now
       built from the SAME RECONSTRUCTION recon_err uses -- not the same
       number: recon_err skips a piece whose visible bit is clear and compares
       recon_prim's 16.16-ROUNDED output, while this reports every piece,
       ` HIDDEN` ones included, differenced in float. */
    const unsigned short* bturn = u->bturn;
    unsigned short bt[3];
    int ok;
    char b[288];
    bt[0] = bturn[2];                       /* +0x1C = unit+0x68, about X */
    bt[1] = bturn[1];                       /* +0x1A = unit+0x66, about Y */
    bt[2] = bturn[0];                       /* +0x18 = unit+0x64, about Z */
    ok = pose_accum_body(pc, nparts, u->base_piece, &h, bt);
    /* tick and in-game index first, so the line joins tagpu_cobtrace.log's
       (tick, unit) columns; the tick is read here on the render thread, so
       it names the sim tick this pass sampled, which may be the one before
       the pose's last update or the one after */
    /* `body` and `live` are printed in AXIS order (x, y, z) -- the order a
       piece's own turn triple is indexed in, so `tacob pose-check` passes
       `body` through unchanged. `body` is the cached copy the compose actually
       folds; `live` is the unit's own `+0x68/+0x66/+0x64` beside it, because
       the two are NOT the same on an aircraft: the fixtures' recovered heading
       matched `yaw` to within 2 units on the kbot, tank, building, ship and
       sub and was 1.4, 91.1 and 148.0 degrees away from it on the fighter,
       gunship and bomber. Which of the two diverges, and why, is not
       established -- this line is what will say. `yaw=` is kept, and is the
       live heading, so older fixtures still parse. */
    _snprintf(b, sizeof b,
              "posedump: tick=%d idx=%d o3=%08X nparts=%d yaw=%u "
              "body=(%u,%u,%u) live=(%u,%u,%u)",
              (int)pk->tick, (int)u->id, u->o3_key, nparts,
              (unsigned)u->rot[1],
              (unsigned)bt[0], (unsigned)bt[1], (unsigned)bt[2],
              (unsigned)u->rot[2], (unsigned)u->rot[1], (unsigned)u->rot[0]);
    nlog(b);
    if (!ok) { nlog("posedump: pose_accum_body refused this unit"); return; }
    int p;
    for (p = 0; p < nparts && p < 32; p++) {
        const char* nd = h.nd[p];
        const int*  of = (const int*)(nd + N_OFF);
        const int*  mv = pc[p].pos;
        const unsigned short* tn = pc[p].turn;
        const char* nm = *(const char* const*)(nd + N_NAME);
        _snprintf(b, sizeof b,
                  "posedump: p%d %s%s off=(%d,%d,%d) move=(%d,%d,%d) "
                  "turn=(%u,%u,%u)",
                  p, ptr_ok(nm) ? nm : "?",
                  (pc[p].flags & 1) ? "" : " HIDDEN",
                  of[0], of[1], of[2], mv[0], mv[1], mv[2],
                  (unsigned)tn[0], (unsigned)tn[1], (unsigned)tn[2]);
        nlog(b);
    }
}

/* game-thread readable: the native husk pass is armed (tagpu_feat.c's wreck
   gates ask it) */
int tagpu_native_wrecks_armed(void)
{
    return s_armed > 0 && s_wrecks;
}

/* THE FOG SOURCE THIS FRAME DRAWS WITH: the native pass's own copy of the
   packet's (see `s_fogSrc`), checked by tagpu_fog_src_ok when it was taken.
   NULL on a frame whose packet carried none. Render thread only; valid until
   the next tagpu_native_frame, which is after this frame's `tagpu_vk_frame`. */
const TAGPU_FOGSRC* tagpu_native_fogsrc(void)
{
    return s_fogHave ? &s_fogSrc : NULL;
}

int tagpu_native_worldtgt(TAGPU_WORLDTGT* out)
{
    if (!s_wtHave || !out) return 0;
    if (s_wt.gw < 1 || s_wt.gh < 1 || s_wt.ss < 1) return 0;
    *out = s_wt;
    return 1;
}

int tagpu_native_scissor_on(void)
{
    return s_scissorOn;
}

int tagpu_native_selbox_complete(void) { return s_selComplete; }

/* One unit's world position for a pass that draws something ANCHORED to it —
   the interpolated sample when this frame's unit gather produced one, the raw
   16.16 otherwise. Outputs are world units: x = world x, y = ALTITUDE,
   z = map depth, i.e. the same triple the engine keeps at unit+0x6A and the
   same order its order-list walker copies into `pos`.

   Honours tagpu_subpix.off, because it goes through the same table the lever
   controls: with sub-pixel off nothing is ever written, `tp` stays 0 and every
   call falls through to the raw read.

   THE SLOT CHECK IS NOT OPTIONAL. `s_spx` is indexed by array slot, and a slot
   outlives the unit that filled it: a sample belonging to a dead unit would be
   handed to whatever the engine put in its place. `spx_sample`'s distance snap
   catches the large jump, and the equality test below catches the rest by
   refusing any sample that does not still describe THIS unit's current
   position. 0 means "no position" — callers must not use the outputs. */
int tagpu_native_unit_pos(const TAGPU_PK_UNIT* u, float* x, float* y, float* z)
{
    int ix, iz, iy;
    float fx, fz, fy;

    if (!u || !x || !y || !z) return 0;
    ix = u->pos[0];
    iz = u->pos[1];
    iy = u->pos[2];
    fx = (float)ix / 65536.0f;
    fz = (float)iz / 65536.0f;
    fy = (float)iy / 65536.0f;

    /* THE SLOT CHECK IS NOT OPTIONAL, and the packet does not retire it. The
       table is indexed by the engine's array slot and a slot outlives the unit
       that filled it, so a sample belonging to a dead unit would be handed to
       whatever took its place: the equality test refuses any sample that does
       not still describe THIS unit's current 16.16 position, and spx_sample's
       own distance snap catches the large jump. A slot is a number the
       publisher took out of its own walk, not an address to validate. */
    {
        unsigned slot = u->slot;
        if (slot < SPX_SLOTS && s_spx[slot].x == ix && s_spx[slot].z == iz &&
            s_spx[slot].y == iy)
            spx_sample(slot, s_spxFrame, &fx, &fz, &fy);
    }
    *x = fx; *y = fz; *z = fy;
    return 1;
}
