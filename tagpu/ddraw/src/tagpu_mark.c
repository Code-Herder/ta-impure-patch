/* tagpu_mark.c — the UI marker pass. See tagpu_mark.h for the split
   between re-drawn health bars and captured everything-else, and
   tagpu_markown.h for how the capture works.

   THE HEALTH BAR, byte for byte (DrawHealthBars 0x46A430, sole caller
   0x469CB9):

     if ((s16)unit->Health[+0x108] <= 0) return;
     DrawBar({x-0x11, y-2, x+0x11, y+2}, gui[0]);          // 35 x 5, black
     w = (u32)(Health << 5) / (u32)def[+0x1FA];            // UNSIGNED divide
     DrawBar({x-0x10, y-1, x-0x10 + w, y+1},               // up to 33 x 3
             Health > 2*(maxHP/3) ? gui[0xA]               // green
           : Health >   (maxHP/3) ? gui[0xE]               // yellow
           :                        gui[0xC]);             // red
     gui[i] = *(u8*)(main + 0xDCB + i);  DrawBar edges are INCLUSIVE.

   and the caller's projection, whose +0x80/+0x20 are baked immediates exactly
   as they are in the feature leaf:

     x = (s16)unit[+0x6C] - eyeX + 0x80
     y = (s16)unit[+0x74] - eyeY - ((s16)unit[+0x70] >> 1) + 0x20 + 0xA

   Which units: the engine walks HotUnits — screen-culled at 1x — and keeps the
   ones the WATCHED player owns with the `damagebars` registry option set. We
   walk the unit array instead and cull to the zoom's effective rect, which is
   the same set at zoom >= 1 and a superset when zoomed out. Enemy units never
   get a bar, in either version.

   Sub-pixel: the engine reads the ROSTER SHORTS (the high words of its 16.16
   positions), so ITS bar steps once per sim tick, while the native unit pass
   interpolates the body between ticks. A bar on the shorts slides against the
   body by up to a whole tick of motion — 1.68 px peak-to-peak at 1x on a
   walking commander at TA's NORMAL game speed, 2.95 px at `gamespeed` 20, and
   `zoom` times either on screen (both measured) — which is the health-bar
   wobble. Stock TA cannot show it, because there the bar and the body are the
   same shorts. The gather takes `tagpu_native_unit_pos()` — the body's own
   anchor, the same one the selection box and the unit-anchored order markers
   already use.

   AND IT DOES NOT FLOOR THAT ANCHOR in the frame's PRE-zoom units, which is
   the wrong grid. The vertex shader scales this pass by `zoom` about the zoom
   centre, so a one-unit quantisation here is `zoom * ss` DEVICE pixels on
   screen, and the bar steps 2-4 px diagonally at max zoom-in while the body
   glides underneath it. The anchor keeps its fraction to the last moment and
   `snap_device` puts it on the device grid, so the step is one device pixel
   at every zoom. (The selection box does not floor in these units either: it
   is a line, and a line's ends are quantised AFTER the zoom, on the line grid
   the walk runs on -- tagpu_line.h.)

   THE BUILD CURSOR and the drag band box are re-drawn for the same reason,
   and it is the reason a captured layer can never fix them: the capture is
   bounded by the OFFSCREEN, which is the size of the screen, while the engine
   projects these two rects at the coordinates `vpwide` made addressable. At
   zoom < 1 those run far past the surface, the engine's own clipper drops the
   rect whole, and nothing reaches our buffer. The band that survived is the
   surface mapped back through the zoom, which on a 1024x768 frame at 0.467x is
   screen [307,785]x[205,563] out of an 896x704 viewport (measured) — pick a
   metal extractor, zoom out, and the green footprint exists nowhere else.
   Both rects are re-derived here from the
   globals the engine reads at `0x469DB4..0x469F23`, byte for byte:

     if (!drawUnits) return;                      // movie recorder only
     if (!(main[0x2CC6] & 8)                      // bit3: band box forced on
         && !(main[0x2CC3] == 0x0E                // cursor mode 14 = placement
              && IsPositionInRect(main+0x37E27,   // the WIDENED viewport rect
                                  main[0x2C76], main[0x2C7A]))) return;
     l = main[0x2C92] - eyeX + 0x80;   r = main[0x2C9E] - eyeX + 0x80;
     t = main[0x2C9A] - (main[0x2C96] >> 1) - eyeY + 0x20;
     b = main[0x2CA6] - (main[0x2CA2] >> 1) - eyeY + 0x20;   // all six DWORDs
     if (r < l) swap;  if (b < t) swap;
     i = main[0x2CC3] == 0x0E ? ((main[0x2CC6] & 0x40) ? 0xA : 4) : 0xF;
     DrawTranspRectangle({l,t,r,b},                 gui[i]);
     DrawTranspRectangle({l+1,t+1,r-1,b-1}, main[0x2CC3] == 0x0E ? gui[i]
                                                                : gui[0]);

   `DrawTranspRectangle 0x4BF8C0` is named for its hollow centre: it is four
   1-px edges through `0x4CC7AB`, a store-only Bresenham whose axis-aligned
   runs count both endpoints, so each edge is one inclusive `put_bar`. The
   `drawUnits` arm is not reproduced — the only caller that passes 0 is TA's
   own movie recorder (`0x4962C2`), which this pass never runs under. */

#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "tagpu_opt.h"
#include "tagpu_mark.h"
#include "tagpu_markown.h"
#include "tagpu_native.h"
#include "tagpu_order.h"
#include "tagpu_text.h"
#include "tagpu_glsl.h"
#include "tagpu_line.h"
#include "tagpu_pal.h"
#include "tagpu_vk.h"      /* tagpu_vk_ab_arm, for the A/B claim */
#include "tagpu_packet.h"   /* the frame packet: the view, the tables */
#include "tagpu_recpov.h"   /* REC_CLICK_SHOW: how long a recorded click's ring lasts */
#include "tagpu_icontype.h" /* the icons' art atlas */
#include "tagpu_icon_rule.h" /* the icons' generated shapes, TAGPU_GLSL_ICON_FN */
#include "tagpu_icon.h"      /* the icons this frame queued, and the models they hide */
#include "tagpu_log.h"

/* ---- what the marker block reads, and where it comes from ----------------
   This file reads no engine memory at all.
   The unit array walk, the two player-id bytes, the damagebars option, the GUI
   colour table, the build cursor's corners and the dispatched mouse point all
   arrive in the packet, copied by the game thread inside the very draw whose
   markers these are.

   THE OWNER TEST'S PLAYER ID, and it is NOT the one the order driver uses.
   `DrawGameScreen` loads `main+0x2A43` into a local at `0x46967D`/`0x469689` and
   both the health bar (`0x469CA6`) and the group digit (`0x469CC9`) compare the
   unit's `owner->id` against THAT — while the order-marker driver `0x48CC30`
   picks its player range from `main+0x2A42` (`0x48CC3B`). Two different bytes,
   two loops, one block. They are written independently (`0x416B25` and
   `0x416B38`, from two separate reads in the same loader function), so they can
   differ, and a bar loop on `0x2A42` would draw our bars for a different
   player's units than the engine's whenever the two disagree. Which of the pair is "watched" and which "local" is NOT established
   here and the notes disagree with each other about it, so they are named by
   address. [BINARY-VERIFIED 2026-09-05] The packet carries both: `local_player`
   IS 0x2A43, the bar loop's, and `watched` is 0x2A42, the order driver's. */
#define CUR_BUILD    0x0E        /* the cursor mode the footprint belongs to   */

#define GUI_BLACK    0x00
#define GUI_BLOCKED  0x04
#define GUI_GREEN    0x0A
#define GUI_RED      0x0C
#define GUI_YELLOW   0x0E
#define GUI_WHITE    0x0F

#define MVST         8                       /* x,y, u,v, wx,wz, colour, z   */
#define QUADV        6
#define CURSBASE     0
#define MAXCURSV     (8 * QUADV)             /* two rects, four edges each    */
#define BARBASE      (CURSBASE + MAXCURSV)   /* and the bars after those      */
/* The placement's sites (tagpu_place.c, the packet's PK_PLACE): each the
   square's two rects. A bucket of its own, pushed only on a frame that has
   sites, rather than a larger MAXCURSV: the cursor region is pushed whole
   every frame, so a 256-site budget there would be uploaded every frame. */
#define MAXPLACEV    ((int)TAGPU_PK_MAX_PLACE * MAXCURSV)
/* The order-marker buckets (tagpu_order.c). Separate arrays rather than more
   regions of s_verts: the bar region's length is decided at gather time, so
   anything at a FIXED offset behind it would have to be uploaded across the
   whole unused bar budget every frame. Uploaded contiguously after the
   triangles instead, with the draw offsets computed at render. */
/* Sized for tagpu_order.c's MAXORD records at the design point; an overflow
   loses markers and is counted, never written past the end. */
#define MAXORDA      36000                   /* order art verts (6 a frame)  */
#define MAXORDL      18000                   /* order lines, one record each */
/* Text quads: the ShowRanges labels (up to twelve per SELECTED unit with the
   toggle on) and one group digit per watched unit, in ONE bucket — 2 400 quads,
   460 KB. The order gather runs first, so a frame that overruns this loses the
   digits rather than the labels; `s_xover` counts it and `mark: … over=N` says
   so. That ordering is deliberate (it is the engine's own draw order) but it is
   the failure mode to know: ShowRanges over a large selection is the only thing
   that can reach the cap, and it costs the digits first. The size is a digit
   for each of a design-point player's 1 500 units, and the labels besides. */
#define MAXORDX      14400                   /* text verts (6 per quad)      */

static void flog(const char* s)
{
    tagpu_log(s);
}

/* ---- arming ---- */
static int s_armed = -1;
static int s_log = 0, s_passive = 0, s_bars = 1, s_selbox = 1;
static int s_cursor = 1, s_digits = 1;
static unsigned s_armCheck = 0;

#define MK_ABFILE  "tagpu_mark.ab"
static int s_ab, s_abDone, s_abFrame;
static int s_abTaking;

int tagpu_mark_armed(unsigned frame_counter)
{
    int was;
    char buf[128];
    int n;
    if (s_armed >= 0 && frame_counter - s_armCheck < 30) return s_armed > 0;
    s_armCheck = frame_counter;
    was = s_armed;
    s_armed = 0;
    n = tagpu_opt_read("tagpu_mark.on", buf, sizeof buf);
    if (n < 0) {
        tagpu_markown_set_bars(0);
        tagpu_markown_set_selbox(0);
        tagpu_markown_set_cursor(0);
        tagpu_markown_set_digits(0);
        /* the order markers draw in THIS pass's buckets, so a disarmed mark
           pass has to hand them back at once rather than wait 90 frames for
           the watchdog to notice nothing is being drawn */
        tagpu_markown_set_orders(0);
        if (was > 0) flog("mark: disarmed");
        return 0;
    }
    /* the A/B lever, on the same beat as the arm (tagpu_fx.c's shape) */
    s_ab = GetFileAttributesA(MK_ABFILE) != INVALID_FILE_ATTRIBUTES;
    if (!s_ab) s_abDone = 0;
    {
        s_log = 0; s_passive = 0; s_bars = 1; s_selbox = 1;
        s_cursor = 1; s_digits = 1;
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
                else if (!lstrcmpiA(p, "nobars")) s_bars = 0;
                else if (!lstrcmpiA(p, "noselbox")) s_selbox = 0;
                else if (!lstrcmpiA(p, "nocursor")) s_cursor = 0;
                else if (!lstrcmpiA(p, "nodigits")) s_digits = 0;
                if (last) break;
                p = q + 1;
            }
        }
    }
    s_armed = 1;
    /* Arming only ever hands markers BACK — taking them is done from the render,
       which is the only place that knows the pass is really running. This
       function is reached at the menus too, where nothing draws, and turning the
       capture on from here would have the watchdog turn it off 90 frames later
       and this poll turn it on again, forever. (`passive` is the A/B lever:
       gather and count, but leave every marker to the engine; the capture and
       the bar skip are separate because taking the bars over without drawing
       them would simply lose them.) */
    if (s_passive || !s_bars) tagpu_markown_set_bars(0);
    if (s_passive || !s_selbox) tagpu_markown_set_selbox(0);
    if (s_passive || !s_cursor) tagpu_markown_set_cursor(0);
    if (s_passive || !s_digits) tagpu_markown_set_digits(0);
    if (was != 1) {
        char b[176];
        _snprintf(b, sizeof b, "mark: ARMED (log=%d passive=%d bars=%d "
                  "selbox=%d cursor=%d digits=%d patched=%d)", s_log, s_passive,
                  s_bars, s_selbox, s_cursor, s_digits,
                  tagpu_markown_installed());
        flog(b);
    }
    return 1;
}

/* ---- the gather's buckets ---- */

/* THE TWO BUCKETS THAT SCALE WITH THE UNIT COUNT ARE GROWN, NOT FIXED: the
   health bars (two quads per unit of the watched player) and the selection
   rects (four line records per selected unit). `tagpu_mark_gather` grows both to
   the packet's unit count before anything is emitted into them, and only the
   render thread touches either, so no pointer into one outlives a realloc.
   Each bucket is written from its own index 0; the render pushes the cursor
   rects' whole BARBASE vertices and then the bars, so in the pushed block
   the bars begin at BARBASE. */
static float  s_verts[BARBASE * MVST];  /* the cursor rects                   */
static float  s_place[MAXPLACEV * MVST]; /* the placement's sites' rects      */
static float* s_barv;  static unsigned s_barvCap;  /* bars, in vertices       */
static float  s_orda[MAXORDA * MVST];   /* order markers: art quads           */
static float  s_ordl[MAXORDL * MVST];   /* order markers: line records        */
static float  s_ordx[MAXORDX * MVST];   /* text quads: labels, then digits    */
static float* s_sel;   static unsigned s_selCap;   /* selection rects, lines  */
static float* s_icon;  static unsigned s_iconCap;  /* strategic icons, verts */
static int    s_nicon, s_iconover;     /* their verts / icons refused, a frame  */
static int    s_saidGrow;
static int   s_nsel, s_selover;        /* their lines / rects refused, a frame */
static int   s_lfar;                   /* lines past TAGPU_LINE_FAR           */
static int   s_nbar;                   /* bars gathered (2 quads each)        */
static int   s_cBar;                   /* counted, whether emitted or not     */
static int   s_ncurs;                  /* build cursor / band box verts       */
static int   s_nplace;                 /* placement site verts, this frame    */
static int   s_cPlace;                 /* placement sites drawn, this frame   */
static int   s_cPlaceRed, s_cPlaceTake; /* of them red, and yellow (tagpu_place.h) */
static int   s_cForm;                  /* formation dots drawn, this frame    */
static int   s_norda, s_nordl;         /* order art verts / lines, this frame */
static int   s_nordx;                  /* text verts, this frame              */
/* Where the ShowRanges labels end and the group digits begin. The engine draws
   the labels from inside the order driver at `0x469BFC` and the digit at
   `0x469CF9`, i.e. on either side of the health bars, so the bucket is drawn as
   two ranges rather than one. The order gather runs first, so the split is just
   the count after it. */
static int   s_nordxOrd;
static double s_px;                    /* one SCREEN pixel in game-frame units */
static double s_zoom, s_zcx, s_zcy;    /* the transform the text snap inverts  */
/* DrawLine's clip rect -- the viewport, inclusive -- and the surface, in
   line-grid pixels, latched by the gather for put_line (tagpu_line_clip) */
static int    s_clipL, s_clipT, s_clipR, s_clipB, s_clipW, s_clipH;
static TAGPU_LINE_AB s_lab;            /* an A/B frame's lines before the clip */
static int    s_ss;
static int    s_devres;               /* the composite reads the target unresolved */
static int   s_ntext, s_xover;         /* strings drawn / quads refused        */

/* THE SHADER SOURCES ARE A BUILD INPUT, NOT CODE THIS FILE RUNS -- this file
   references none of them. `tools/spirv-gen.py` reads
   them out of the PREPROCESSED translation unit, so they have to stay here, at
   file scope, spelled exactly `static const char* NAME =`: its `_DECL` regex
   wants the `=` straight after the name, which rules out an
   `__attribute__((unused))` and is why the warning is turned off around them
   instead. Deleting them is not an option either -- `make` fails with "the
   manifest names tagpu_mark::VS and the source does not have it". */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-variable"
static const char* VS =
    "#version 330 core\n"
    "layout(location=0) in vec2 aPos;\n"
    "layout(location=1) in vec2 aUV;\n"
    "layout(location=2) in vec2 aWorld;\n"
    "layout(location=3) in float aCol;\n"
    "layout(location=4) in float aDepth;\n"
    "uniform vec2 uGame;\n"
    "uniform float uZoom;\n"
    "uniform vec2 uZoomC;\n"
    "out vec2 vUV; out vec2 vWorld; out float vCol;\n"
    "void main(){\n"
    /* the same scale-about-the-view-centre every world pass uses, so a marker
       tracks the unit it belongs to at any zoom */
    "  vec2 p = (aPos - uZoomC) * uZoom + uZoomC;\n"
    /* markers are the frame's top layer, drawn with the depth test off, and
       carry 0 here; the selection rects alone carry a real z and test it, and
       they are lines, drawn by LVS below -- see tagpu_mark_emit_selbox */
    "  gl_Position = vec4(p.x/uGame.x*2.0-1.0, p.y/uGame.y*2.0-1.0, aDepth, 1.0);\n"
    "  vUV = aUV; vWorld = aWorld; vCol = aCol;\n"
    "}\n";
static const char* FS =
    "#version 330 core\n"
    "in vec2 vUV; in vec2 vWorld; in float vCol;\n"
    "out vec4 frag;\n"
    "uniform sampler2D uLayer;\n"
    "uniform sampler2D uPal;\n"
    "uniform int uKey;\n"
    "uniform int uText;\n"
    TAGPU_GLSL_FOG_UNIFORMS
    /* the icons' markers and colours (TAGPU_MKHAND), declared after the fog's
       so spirv-gen lays them at 20, 24, 28, 32 and 36 of the block: LFS is
       not touched and keeps its uGrid at 32, which tagpu_vk_mark.c writes into
       a line draw's block alone */
    "uniform int uIconFill;\n"
    "uniform int uIconSel;\n"
    "uniform int uIconWhite;\n"
    "uniform int uIconInk;\n"
    "uniform int uIconSelCol;\n"
    TAGPU_GLSL_FOG_FN
    TAGPU_GLSL_ICON_FN
    "void main(){\n"
    /* Markers drawn before the engine's fog overlay are darkened by it and
       vanish where it paints solid black — terrain already paints that black,
       so discarding is what the engine's frame would show. The post-fog layer
       is drawn with uFog 0 and skips all of it, exactly as the engine never
       darkens the build cursor. */
    TAGPU_GLSL_FOG_DISCARD
    "  int pi;\n"
    "  float a = 1.0;\n"
    /* Text is a COVERAGE mask, not a palette image: tagpu_text.c rasterises TA's
       glyphs with (fg,bg,transparent) = (255,0,0), so the texel says only whether
       the glyph covers this fragment and the colour comes from the vertex — which
       keeps the atlas colour-free and lets the same string be drawn in any
       colour for one raster. */
    "  if (uText == 1) {\n"
    "    if (texture(uLayer, vUV).r < 0.5) discard;\n"
    "    pi = int(vCol * 255.0 + 0.5);\n"
    /* A STRATEGIC ICON (tagpu_mark_emit_icon). Its words ride the world slot,
       which an unfogged draw does not read: x = team + 256 * selected,
       y = alpha + 256 * shape, each under 2^12, so the interpolated value
       rounds back to the integer at every fragment. Shape 0 is art: the
       atlas's key is nothing, its SelectedColor marker shows only when
       selected, in the set's own SelectedColor, and its FillColor marker
       takes the team colour, or white.
       Any other shape is generated here, from the quad's own (+-1, +-1) and
       its edge in game pixels (the colour slot), so it needs no atlas and no
       re-raster when the size or the supersampling changes. It is decided once
       per GAME pixel, at that pixel's centre, so every supersampled fragment of
       one agrees and a line of ink is never averaged with the fill: the shape
       is the same at every ss. The centre is (2c + 1 - e) / e, the host test's
       own, so mirrored cells are exact negatives and the shape stays symmetric.
       taIconShape is tagpu_icon_shape() of
       inc/tagpu_icon_rule.h, which the host test checks. */
    "  } else if (uText == 2) {\n"
    "    int t = int(vWorld.x + 0.5), q = int(vWorld.y + 0.5);\n"
    "    int sh = q >> 8;\n"
    "    bool sel = (t & 256) != 0;\n"
    "    if (sh == 0) {\n"
    "      pi = int(texture(uLayer, vUV).r * 255.0 + 0.5);\n"
    "      if (pi == uKey) discard;\n"
    "      if (pi == uIconSel) { if (!sel) discard; pi = uIconSelCol; }\n"
    "      else if (pi == uIconFill) pi = sel ? uIconWhite : (t & 255);\n"
    "    } else {\n"
    "      float e = floor(vCol + 0.5);\n"
    "      vec2 p = (2.0 * floor((vUV + 1.0) * 0.5 * e) + 1.0 - e) / e;\n"
    "      int m = taIconShape(sh - 1, p, vec2(2.0 / e));\n"
    "      if (m == 0) discard;\n"
    "      pi = m == 2 ? uIconInk : (sel ? uIconWhite : (t & 255));\n"
    "    }\n"
    "    a = float(q & 255) / 255.0;\n"
    /* a negative u marks the flat path: the vertex carries a palette index
       instead of a texel (health bars) */
    "  } else if (vUV.x < 0.0) {\n"
    "    pi = int(vCol * 255.0 + 0.5);\n"
    "  } else {\n"
    "    pi = int(texture(uLayer, vUV).r * 255.0 + 0.5);\n"
    "    if (pi == uKey) discard;\n"
    /* the order art: a palette-index atlas whose vertices carry the opacity
       in the colour slot, the one draw this pass blends */
    "    a = vCol;\n"
    "  }\n"
    /* THE GREY BAND: the RGB rule every world pass takes (renderers.md 2.6).
       LFS below carries the same lines. */
    "  vec3 rgb = texelFetch(uPal, ivec2(pi, 0), 0).rgb;\n"
    TAGPU_GLSL_FOG_GREY_RGB("rgb")
    "  frag = vec4(rgb, a);\n"
    "}\n";
/* ---- THE LINE PROGRAM: one rule for every line ----
   Every line this pass draws -- the order lines, the range arcs, the build
   sites and the selection rects -- is tagpu_line.h's
   rule: `DrawLine`'s walk (`0x4CC7AB`) on the line grid, the world target's
   own pixels, thickened to ss pixels across its minor axis; at ss = 1 that is
   the engine's line exactly. A line primitive cannot promise any of it: even
   Vulkan's BRESENHAM mode lets an implementation deviate by one unit, so the
   pixels would be the GPU's.

   SO THE PRIMITIVE IS A BAND AND THE FRAGMENT STAGE DECIDES. One instance a
   line: `aPos` and `aUV` are its two ends, the CENTRES of their line-grid
   pixels in game units (tagpu_line.h, decided on the CPU by `put_line`
   below), and the vertex stage draws a quad around the segment between them
   (`taBand`, tagpu_glsl.h, which states the coverage bound). The fragment
   stage takes its line-grid pixel and keeps it only when `taLineKeeps` says
   the rule lights it -- integer arithmetic throughout, so the set cannot
   differ between two GPUs.

   `uGrid` is (line-grid width | ss << 16, line-grid height, target width,
   target height), set per draw by tagpu_vk_mark.c from the extent it records
   into: on a frame the offscreen target refused the world is drawn into the
   swapchain image at whatever scale that is. The samplers and the first five
   uniforms are FS's, in FS's order, so the two programs share one descriptor
   layout and one uniform window: `uGrid` lands after them at offset 32. */
static const char* LVS =
    "#version 330 core\n"
    "layout(location=0) in vec2 aPos;\n"     /* end A: its line-grid pixel centre */
    "layout(location=1) in vec2 aUV;\n"      /* end B                         */
    "layout(location=2) in vec2 aWorld;\n"
    "layout(location=3) in float aCol;\n"
    "layout(location=4) in float aDepth;\n"
    "uniform vec2 uGame;\n"
    "out vec2 vWorld; flat out float vCol; flat out vec4 vLine;\n"
    TAGPU_GLSL_BAND_FN
    "void main(){\n"
    "  float t;\n"
    "  vec2 p = taBand(aPos, aUV, gl_VertexID, t);\n"
    "  gl_Position = vec4(p.x/uGame.x*2.0-1.0, p.y/uGame.y*2.0-1.0, aDepth, 1.0);\n"
    "  vWorld = aWorld; vCol = aCol; vLine = vec4(aPos, aUV);\n"
    "}\n";
static const char* LFS =
    "#version 330 core\n"
    "in vec2 vWorld; flat in float vCol; flat in vec4 vLine;\n"
    "out vec4 frag;\n"
    "uniform sampler2D uLayer;\n"
    "uniform sampler2D uPal;\n"
    "uniform int uKey;\n"
    "uniform int uText;\n"
    TAGPU_GLSL_FOG_UNIFORMS
    "uniform ivec4 uGrid;\n"
    TAGPU_GLSL_FOG_FN
    TAGPU_GLSL_LINE_FN
    "void main(){\n"
    /* gl_FragCoord has its origin top-left under Vulkan, which is the
       engine's own y -- the lane draws with no flip */
    "  if (!taLineKeeps(gl_FragCoord.xy, vLine, uGrid))\n"
    "    discard;\n"
    TAGPU_GLSL_FOG_DISCARD
    "  int pi = int(vCol * 255.0 + 0.5);\n"
    /* the grey band exactly as FS takes it */
    "  vec3 rgb = texelFetch(uPal, ivec2(pi, 0), 0).rgb;\n"
    TAGPU_GLSL_FOG_GREY_RGB("rgb")
    "  frag = vec4(rgb, 1.0);\n"
    "}\n";
#pragma GCC diagnostic pop

/* THE SHADER SOURCES ABOVE ARE THE SOURCE OF TRUTH for the Vulkan shaders.
   The build reads them out of this file (tools/spirv-gen.py, the `mark` and `mark_line` entries
   of its PROGRAMS table), translates them, and `make` fails if
   `inc/spirv/tagpu_mark.spv.h` has drifted from them. They are GLSL strings
   and nothing compiles them at run time. The gather below fills
   the vertex arrays and `mk_push` / `mk_draw` publish them to
   `tagpu_vk_mark.c`, which is what draws them with exactly these shaders. */

/* ---- the health-bar gather ---- */

/* one vertex at index `i` of the bucket `base` */
static void put_at(float* base, int i, float x, float y, float u, float v,
                   float wx, float wz, float col)
{
    float* o = base + (size_t)i * MVST;
    o[0] = x; o[1] = y; o[2] = u; o[3] = v; o[4] = wx; o[5] = wz; o[6] = col;
    o[7] = 0.0f;                       /* the top layer: no depth test reads it */
}

static void put_ord(float* base, int i, float x, float y, float wx, float wz,
                    float col)
{
    /* u < 0 is the flat path — the vertex carries a palette index rather than
       a texel, the convention the health bars share */
    put_at(base, i, x, y, -1.0f, -1.0f, wx, wz, col);
}

/* ONE LINE RECORD, the instance LVS draws: the two ends' line-grid pixels
   AFTER the wheel zoom (tagpu_line.h's rule, with this frame's zoom and ss
   from the gather) and after DrawLine's clip to the viewport
   (tagpu_line_clip, the rect the gather latched), carried as their centres,
   then the fog cell, the colour and the depth. The ends go in the (x, y) and
   (u, v) slots of the vertex layout, so a line record and a triangle vertex
   share one stride and one buffer. 0 for a line the clip leaves nothing of,
   and for one past TAGPU_LINE_FAR, which is counted in `s_lfar`.

   `nudge` is {x0, y0, x1, y1} in whole GAME pixels of the zoomed frame, NULL
   for none: each end is moved by nudge * ss line-grid pixels AFTER the zoom
   has quantised it (tagpu_line.h, "the nudge"). The bound is tested after
   the move, so a nudged end is held to TAGPU_LINE_FAR like any other. */
static int put_line(float* o, double x0, double y0, double x1, double y1,
                    const int nudge[4], float wx, float wz, float col, float depth)
{
    int ax, ay, bx, by;
    if (!tagpu_line_px(x0, y0, s_zoom, s_zcx, s_zcy, s_ss, TAGPU_LINE_FAR, &ax, &ay) ||
        !tagpu_line_px(x1, y1, s_zoom, s_zcx, s_zcy, s_ss, TAGPU_LINE_FAR, &bx, &by) ||
        (nudge && !tagpu_line_nudge(&ax, &ay, &bx, &by, nudge, s_ss))) {
        s_lfar++;
        return 0;
    }
    tagpu_line_ab_add(&s_lab, ax, ay, bx, by, (int)(col * 255.0f + 0.5f));
    if (!tagpu_line_clip(&ax, &ay, &bx, &by, s_clipL, s_clipT, s_clipR, s_clipB,
                         s_clipW, s_clipH))
        return 0;
    o[0] = tagpu_line_centre(ax, s_ss); o[1] = tagpu_line_centre(ay, s_ss);
    o[2] = tagpu_line_centre(bx, s_ss); o[3] = tagpu_line_centre(by, s_ss);
    o[4] = wx; o[5] = wz; o[6] = col; o[7] = depth;
    return 1;
}

/* 0 only when the bucket is full, which the caller counts; a line the bound
   refuses is counted here and is not the caller's overflow */
int tagpu_mark_emit_line(float x0, float y0, float x1, float y1,
                         const int nudge[4], int colidx, float wx, float wz)
{
    if (s_nordl >= MAXORDL) return 0;
    if (put_line(s_ordl + (size_t)s_nordl * MVST, x0, y0, x1, y1, nudge, wx, wz,
                 (float)colidx / 255.0f, 0.0f))
        s_nordl++;
    return 1;
}

/* THE SELECTION RECT, emitted by the native pass's unit loop, which is the one
   place that knows both the unit's depth key and the engine's projection of its
   bounds -- the same division of labour as the order markers, whose geometry
   tagpu_order.c computes and this pass draws.

   OURS UNDER EXACTLY THE CONDITIONS markown's `mark_selbox` is told so
   (`tagpu_markown_set_selbox(s_selbox)` in tagpu_mark_render): armed, not
   passive, not `noselbox`. The engine's own box still lands in its reference
   surface -- `mark_selbox` suppresses it only when tagpu_native says every box
   was emitted, and nothing on this lane says so (see `s_selComplete` there) --
   but that surface reaches no screen, so the two cannot double-draw.

   `s_armed` is this module's own 30-frame poll and the caller runs between
   this frame's gather and its render, which is where the bucket is reset and
   published; `tagpu_mark_frame` resets it too, so a frame whose gather did not
   run cannot publish another frame's rects.

   The corners are engine pixel centres (tagpu_native.c `selbox_emit`), and
   four line records follow them round. A ZERO-LENGTH EDGE IS ONE PIXEL, NOT
   NOTHING: a root piece with fewer than three vertices bounds to the bare
   origin, so all four corners coincide, and the engine's DrawLine takes its
   dx == 0 column fill and plots the one pixel (`0x4CC83B`, `inc ecx`). Both
   ends then land on one line-grid pixel, `taOnLine` keeps it and its
   thickening, and `taBand` draws a square round it. */
int tagpu_mark_emit_selbox(const float px[4], const float py[4], int colidx,
                           float wx, float wz, float depth)
{
    float c = (float)colidx / 255.0f;
    int k;
    if (s_armed != 1 || s_passive || !s_selbox) return 0;
    if ((unsigned)s_nsel + 4u > s_selCap) { s_selover++; return 0; }
    for (k = 0; k < 4; k++) {
        int k2 = (k + 1) & 3;
        if (put_line(s_sel + (size_t)s_nsel * MVST, px[k], py[k], px[k2], py[k2],
                     NULL, wx, wz, c, depth))
            s_nsel++;
    }
    return 1;
}

/* SNAP A POINT ONTO THE DEVICE PIXEL GRID, THROUGH THE ZOOM — and do it by
   pre-image rather than by rounding the vertex.

   The vertex shader applies `(p - zoomC) * zoom + zoomC` and then a viewport
   `ss` device pixels to the game-frame unit, so the snap is: take the post-zoom
   position, round it onto the 1/ss grid, and hand back the point that
   transforms to it. Snapping the point we hand the shader instead quantises
   the marker in the
   frame's PRE-zoom units, so its step on screen is `zoom * ss` device pixels
   rather than one, and a marker anchored to a smoothly moving body then jerks
   against it by that much every time the anchor crosses a boundary. That is a
   whole 4 px at 4x with the body gliding underneath it.

   `tagpu_native.c`'s selection rect does the same thing for the same reason
   (its corners, "forward through the zoom, floor, and back"); this is the
   marker pass's copy of that rule. */
static void snap_device(float* x, float* y)
{
    double gx = ((double)*x - s_zcx) * s_zoom + s_zcx;
    double gy = ((double)*y - s_zcy) * s_zoom + s_zcy;
    gx = floor(gx * s_ss + 0.5) / s_ss;
    gy = floor(gy * s_ss + 0.5) / s_ss;
    *x = (float)((gx - s_zcx) / s_zoom + s_zcx);
    *y = (float)((gy - s_zcy) / s_zoom + s_zcy);
}

/* The corner of a bitmap, by pre-image, on a whole GAME pixel: text, the order art, the strategic
   icons, whatever is laid out in whole game pixels. Half a game pixel is a target pixel at ss 2,
   and the box resolve to the game resolution then averages each texel with its neighbour: a 1-px
   stroke comes out half-covered over two pixels, the same string crisp at one position and fuzzy
   at the next. Under devres nothing resolves: a texel is ss target pixels wide and stays whole on
   any target pixel, so the snap is the target grid's and the bitmap keeps the finer step, as
   sw_widths' quantum does. On the engine's integers at zoom 1 this is the identity. */
static void snap_game_px(float* x, float* y)
{
    if (s_devres) { snap_device(x, y); return; }
    double gx = ((double)*x - s_zcx) * s_zoom + s_zcx;
    double gy = ((double)*y - s_zcy) * s_zoom + s_zcy;
    *x = (float)((floor(gx + 0.5) - s_zcx) / s_zoom + s_zcx);
    *y = (float)((floor(gy + 0.5) - s_zcy) / s_zoom + s_zcy);
}

/* One atlas rect's quad -- a string's or a glyph's, (ax, ay, w, h) in texels with the blitter's
   row offset `yoff` -- at the engine's anchor (x, y), into `base` at vertex `i`. Returns the x
   its right edge lands on, where the blitter's next glyph would start. */
static float text_quad(float* base, int i, float x, float y, int ax, int ay, int w, int h,
                       int yoff, int colidx, float wx, float wz)
{
    int aw = 1, ah = 1;
    float u0, v0, u1, v1, x1, y0, y1, c;
    tagpu_text_dims(&aw, &ah);
    u0 = (float)ax / (float)aw;          v0 = (float)ay / (float)ah;
    u1 = (float)(ax + w) / (float)aw;    v1 = (float)(ay + h) / (float)ah;
    y0 = y - (float)((double)yoff * s_px);

    /* SNAP TO THE GAME PIXEL GRID (`snap_game_px`). A glyph whose quad starts
       half a pixel off has each 1-px stroke resolved across two pixels and reads
       as a grey smear. (Measured against the engine's own label at 1x, ss=2: 66
       pure-white pixels in "build distance" against its 183, at the same position
       and size.) The quad's SIZE needs no such care — the text is constant screen
       size, so it is `w` game pixels after the zoom whatever the zoom is. */
    snap_game_px(&x, &y0);
    x1 = x + (float)((double)w * s_px);
    y1 = y0 + (float)((double)h * s_px);
    c  = (float)colidx / 255.0f;
    put_at(base, i + 0, x,  y0, u0, v0, wx, wz, c);
    put_at(base, i + 1, x1, y0, u1, v0, wx, wz, c);
    put_at(base, i + 2, x,  y1, u0, v1, wx, wz, c);
    put_at(base, i + 3, x1, y0, u1, v0, wx, wz, c);
    put_at(base, i + 4, x1, y1, u1, v1, wx, wz, c);
    put_at(base, i + 5, x,  y1, u0, v1, wx, wz, c);
    return x1;
}

/* One string, in the palette index the caller names, anchored at the (x, y) the
   engine would have passed `DrawTextCustomFont`.

   CONSTANT SCREEN SIZE, like the order art and unlike the health bars:
   the glyphs are a bitmap font, so scaling the quad with the zoom would be the
   magnified 1997 art this port exists to stop — a label two pixels tall at
   0.25x and a blocky one at 4x. `s_px` is one screen pixel in game-frame units,
   and the vertex shader's zoom multiplies it back out.

   The vertical anchor is the engine's: `0x4CCF60` puts the string's first pixel
   row at `y - (s8)font+0x02`, not at y. */
int tagpu_mark_emit_text(float x, float y, const char* s, int colidx,
                         float wx, float wz)
{
    int ax, ay, w, h, yoff;
    if (s_nordx + QUADV > MAXORDX) return 0;
    if (!tagpu_text_place(s, &ax, &ay, &w, &h, &yoff)) return 0;
    text_quad(s_ordx, s_nordx, x, y, ax, ay, w, h, yoff, colidx, wx, wz);
    s_nordx += QUADV;
    s_ntext++;
    return 1;
}

/* One frame of the order art, its hotspot at (x, y). CONSTANT SCREEN SIZE, as
   the text is: the frame is `w` game pixels after the zoom whatever the zoom,
   so one texel is one screen pixel and at 1x the frame is the engine's blit.
   Its corner goes on a whole game pixel (`snap_game_px`), for the text's reason.
   The colour slot carries the opacity (FS's art path). */
int tagpu_mark_emit_art(float x, float y, const struct TAGPU_ORDART_FRAME* f,
                        float alpha, float wx, float wz)
{
    float x0, y0, x1, y1, u0, v0, u1, v1;
    int i = s_norda;
    if (s_norda + QUADV > MAXORDA) return 0;
    x0 = x - (float)((double)f->hx * s_px);
    y0 = y - (float)((double)f->hy * s_px);
    snap_game_px(&x0, &y0);
    x1 = x0 + (float)((double)f->w * s_px);
    y1 = y0 + (float)((double)f->h * s_px);
    u0 = (float)f->x / (float)TAGPU_ORDART_W;          v0 = (float)f->y / (float)TAGPU_ORDART_H;
    u1 = (float)(f->x + f->w) / (float)TAGPU_ORDART_W; v1 = (float)(f->y + f->h) / (float)TAGPU_ORDART_H;
    put_at(s_orda, i + 0, x0, y0, u0, v0, wx, wz, alpha);
    put_at(s_orda, i + 1, x1, y0, u1, v0, wx, wz, alpha);
    put_at(s_orda, i + 2, x0, y1, u0, v1, wx, wz, alpha);
    put_at(s_orda, i + 3, x1, y0, u1, v0, wx, wz, alpha);
    put_at(s_orda, i + 4, x1, y1, u1, v1, wx, wz, alpha);
    put_at(s_orda, i + 5, x0, y1, u0, v1, wx, wz, alpha);
    s_norda += QUADV;
    return 1;
}

/* One strategic icon. CONSTANT SCREEN SIZE, as the order art: `edge` game
   px after the zoom whatever the zoom, centred on the unit's anchor, its
   corner on a whole game pixel (`snap_game_px`), so ink stays ink at every
   supersampling. The fill colour, the selection, the opacity and the shape ride
   the world slot as two small integers (FS's icon branch says why there). */
int tagpu_mark_emit_icon(float ax, float ay, const struct TAGPU_ICONRECT* r, int shape,
                         int edge_w, int edge_h, int team, int sel, int alpha)
{
    float x0, y0, x1, y1, u0, v0, u1, v1, tw, sa, ec;
    const int i = s_nicon;
    if ((unsigned)s_nicon + QUADV > s_iconCap) { s_iconover++; return 0; }
    x0 = ax - (float)((double)edge_w * 0.5 * s_px);
    y0 = ay - (float)((double)edge_h * 0.5 * s_px);
    snap_game_px(&x0, &y0);
    x1 = x0 + (float)((double)edge_w * s_px);
    y1 = y0 + (float)((double)edge_h * s_px);
    if (r) {
        u0 = (float)r->x / (float)TAGPU_ICONART_W;          v0 = (float)r->y / (float)TAGPU_ICONART_H;
        u1 = (float)(r->x + r->w) / (float)TAGPU_ICONART_W; v1 = (float)(r->y + r->h) / (float)TAGPU_ICONART_H;
        shape = 0;
    } else {
        u0 = v0 = -1.0f; u1 = v1 = 1.0f;
    }
    /* the colour slot: the edge a generated shape's cells are counted from */
    ec = r ? 0.0f : (float)edge_w;
    tw = (float)((team & 255) | (sel ? 256 : 0));
    sa = (float)((alpha & 255) | ((shape & 15) << 8));
    put_at(s_icon, i + 0, x0, y0, u0, v0, tw, sa, ec);
    put_at(s_icon, i + 1, x1, y0, u1, v0, tw, sa, ec);
    put_at(s_icon, i + 2, x0, y1, u0, v1, tw, sa, ec);
    put_at(s_icon, i + 3, x1, y0, u1, v0, tw, sa, ec);
    put_at(s_icon, i + 4, x1, y1, u1, v1, tw, sa, ec);
    put_at(s_icon, i + 5, x0, y1, u0, v1, tw, sa, ec);
    s_nicon += QUADV;
    return 1;
}

/* one DrawBar rect, edges INCLUSIVE — so the quad's far edge is +1.

   The float form is for the rects anchored to a UNIT, whose anchor is snapped
   onto the device grid by `snap_device` and is therefore not an integer in
   game-frame units at any zoom but 1x. `put_bar` keeps the integer signature
   for the rects that are the engine's own — the build-cursor footprint and the
   drag band — whose positions come from engine integers and stay bit-exact. */
static void put_barf(float* base, int* nv, float l, float t, float r, float b,
                     int colidx, float wx, float wz)
{
    float x0 = l, y0 = t, x1 = r + 1.0f, y1 = b + 1.0f;
    float c = (float)colidx / 255.0f;
    int i = *nv;
    put_at(base, i + 0, x0, y0, -1.0f, -1.0f, wx, wz, c);
    put_at(base, i + 1, x1, y0, -1.0f, -1.0f, wx, wz, c);
    put_at(base, i + 2, x0, y1, -1.0f, -1.0f, wx, wz, c);
    put_at(base, i + 3, x1, y0, -1.0f, -1.0f, wx, wz, c);
    put_at(base, i + 4, x1, y1, -1.0f, -1.0f, wx, wz, c);
    put_at(base, i + 5, x0, y1, -1.0f, -1.0f, wx, wz, c);
    *nv = i + QUADV;
}

static void put_bar(float* base, int* nv, int l, int t, int r, int b, int colidx,
                    float wx, float wz)
{
    put_barf(base, nv, (float)l, (float)t, (float)r, (float)b, colidx, wx, wz);
}

/* one DrawTranspRectangle: the four 1-px edges of the rect in one flat colour,
   every corner inclusive. Normalised because the inner rect is the outer inset
   by 1 and a footprint under 3 px across inverts it — which the engine's own
   line drawer also resolves by swapping the endpoints. */
static void put_outline(float* base, int* nv, int l, int t, int r, int b, int col,
                        float wx, float wz)
{
    int k;
    if (r < l) { k = l; l = r; r = k; }
    if (b < t) { k = t; t = b; b = k; }
    put_bar(base, nv, l, t, r, t, col, wx, wz);          /* top    */
    put_bar(base, nv, l, b, r, b, col, wx, wz);          /* bottom */
    put_bar(base, nv, l, t, l, b, col, wx, wz);          /* left   */
    put_bar(base, nv, r, t, r, b, col, wx, wz);          /* right  */
}

/* Does the cursor layer belong to US this frame? This is the ONE place that
   question is answered: gather_cursor asks it, and so does every client that
   draws a twin of something in that layer -- `tagpu_native.c`'s build ghost
   above all.

   `tagpu_markown_installed()` is NOT part of the answer, for the reason the
   bar gate below has no such test: the engine's own pair goes to the reference
   surface, not the screen, so it is not a second, differently placed one.
   `passive` is, because that lever's whole job is to hand the draw back. */
int tagpu_mark_draws(void)
{
    return s_armed == 1 && !s_passive;
}

int tagpu_mark_cursor_ours(void)
{
    return s_armed == 1 && s_cursor && !s_passive;
}

/* The square's gate, the head of `0x469DB4..0x469F23`: the band box bit, or
   cursor mode 14 with the dispatched mouse inside the rect the engine can NAME
   (the packet's vp_addr, the field 0x37E27 as the game thread left it after its
   own widening — inclusive L, T, R, B, exactly what IsPositionInRect 0x4B6720
   tests against). Not the true viewport: while zoomed out that rect is
   deliberately wider, and it is exactly that width which lets a placement in
   the outer ring pass the gate at all. */
static int square_gate(const TAGPU_PACKET* pk)
{
    const int* vp = pk->vp_addr;
    int mx = pk->mouse[0], my = pk->mouse[1];
    if (pk->region_flags & 8) return 1;
    if (pk->cursor_mode != CUR_BUILD) return 0;
    return mx >= vp[0] && mx <= vp[2] && my >= vp[1] && my <= vp[3];
}

/* One square, the rest of `0x469DB4..0x469F23`: the rect `rect` (two corners as {x,
   altitude, z}, the engine's own order at 0x2C92..0x2CA6) projected as the
   engine projects it, then the outer outline and the inner one inset by 1.
   0 for a rect that could not be one, which is dropped rather than turned into
   a quad. */
static int square_emit(const TAGPU_FXVIEW* v, float* base, int* nv, const int32_t* rect,
                       int outer, int inner)
{
    int l, t, r, b;
    float wx, wz;
    l = rect[0] - v->eyeX + 0x80;
    r = rect[3] - v->eyeX + 0x80;
    t = rect[2] - (rect[1] >> 1) - v->eyeY + 0x20;
    b = rect[5] - (rect[4] >> 1) - v->eyeY + 0x20;
    if (l < -0x100000 || l > 0x100000 || r < -0x100000 || r > 0x100000 ||
        t < -0x100000 || t > 0x100000 || b < -0x100000 || b > 0x100000) return 0;

    /* NORMALISE FIRST, THEN INSET — the engine's order, and the two are not
       interchangeable. `0x469E92`/`0x469EA0` swap the pairs and only then does
       `0x469ECA..0x469EDD` inc/dec the SWAPPED values for the inner rect. Insetting
       first and letting put_outline swap afterwards turns the inset into an
       OUTSET whenever the stored rect runs right-to-left or bottom-to-top —
       the black inner outline lands one pixel outside the white one. A band box
       dragged up-left is exactly that case. */
    if (r < l) { int k = l; l = r; r = k; }
    if (b < t) { int k = t; t = b; b = k; }

    /* the layer is drawn with the fog off, so this is only the world point the
       rect's own corner maps to — the same projection layer_quad uses */
    wx = (float)(l - v->vpL + v->eyeX);
    wz = (float)(t - v->vpT + v->eyeY);
    put_outline(base, nv, l, t, r, b, outer, wx, wz);
    put_outline(base, nv, l + 1, t + 1, r - 1, b - 1, inner, wx, wz);
    return 1;
}

/* the build-cursor footprint and the drag band box — the whole of
   `0x469DB4..0x469F23`, transcribed in the header comment */
static void gather_cursor(const TAGPU_FXVIEW* v)
{
    /* EVERY WORD HERE IS THE PACKET'S: the
       GUI colour bytes, the two mode bytes, the dispatched mouse point and the
       build cursor's two world corners, all copied by the game thread inside
       the draw that is about to use them.

       THE GATE IS tagpu_mark_cursor_ours(), NOT AN OPEN-CODED COPY OF IT, so
       that a client drawing a twin of the build square cannot arm on a
       different answer than the square itself. The build ghost is that client
       (tagpu_native.c, ghost_pass): on a different answer -- the marker pass
       off, or `mark.on=nocursor` -- the translucent building would track the
       pointer while our square did not, and the engine's own square is drawn
       at its UNZOOMED 1x projection, so at any zoom != 1 the two would be in
       different places. */
    const TAGPU_PACKET* pk = v->packet;
    const unsigned char* gui;
    int mode, outer, inner, nv = CURSBASE;

    s_ncurs = 0;
    if (!tagpu_mark_cursor_ours()) return;
    if (!pk || !square_gate(pk)) return;
    gui = pk->gui_col;
    mode = pk->cursor_mode;

    /* the colour pair keys off the MODE, not off which arm of the gate let it
       through — the engine picks it from main+0x2CC3 both times */
    if (mode == CUR_BUILD) {
        /* a multi-building placement's sites replace the square (gather_place) */
        if (tagpu_pk_place_replaces(pk)) return;
        /* yellow: accepted over the player's own idle units, which the builder's arrival moves off the
           site (tagpu_scatter.h) */
        outer = gui[!(pk->region_flags & 0x40) ? GUI_BLOCKED : pk->site_moves ? GUI_YELLOW : GUI_GREEN];
        inner = outer;
    } else {
        outer = gui[GUI_WHITE];
        inner = gui[GUI_BLACK];
    }
    if (square_emit(v, s_verts, &nv, pk->build_rect, outer, inner))
        s_ncurs = nv - CURSBASE;
}

/* A MULTI-BUILDING PLACEMENT'S SITES, each drawn exactly as the build square
   would be drawn there: the square's own gate in mode 14, its projection, its
   drop, its normalise-then-inset, and both outlines in the GUI colour the site
   carries (green, red or yellow — tagpu_place.h), as the engine's mode-14 pair
   takes one colour for both. The packet's acquire bounds every site's colour
   to those three indices, its coordinates to +-TAGPU_PK_PLACE_COORD and the
   count to the bucket's TAGPU_PK_MAX_PLACE. */
static void gather_place(const TAGPU_FXVIEW* v)
{
    const TAGPU_PACKET* pk = v->packet;
    const TAGPU_PK_PLACE* pl;
    unsigned i;
    int nv = 0;

    s_nplace = 0; s_cPlace = 0; s_cPlaceRed = 0; s_cPlaceTake = 0;
    if (!tagpu_mark_cursor_ours()) return;
    if (!pk || pk->cursor_mode != CUR_BUILD || !square_gate(pk)) return;
    pl = tagpu_pk_place(pk);
    if (!pl) return;
    for (i = 0; i < pk->n_place && nv + MAXCURSV <= MAXPLACEV; i++) {
        int c = pk->gui_col[pl[i].colour];
        if (!square_emit(v, s_place, &nv, pl[i].rect, c, c)) continue;
        s_cPlace++;
        s_cPlaceRed += pl[i].colour == TAGPU_PK_PLACE_BLOCKED;
        s_cPlaceTake += pl[i].colour == TAGPU_PK_PLACE_TOGGLE;
    }
    s_nplace = nv;
}

/* ---- THE RECLAIM SWEEP --------------------------------------------------
   The ring, its targets' brackets, the feature under the cursor and the
   readout, out of the packet's PK_SWEEP header and items (tagpu_sweep.c, on
   the game thread, copied by value). Drawn in the cursor layer WITH THE FOG
   OFF, as the build cursor is: the ring is the player's own gesture.

   THE PROJECTION is the overlays' and the selection rect's: x - eyeX + vpL and
   z - floor(h / 2) - eyeY + vpT, in the frame's pre-zoom units. A bracket's
   item is already a rect on that plane, the altitude taken: the feature's
   visible sprite, or a 3-D wreck's footprint and height (tagpu_sweep.c,
   `box_item`).

   THE STROKES BELONG TO THE DEVICE. Every bracket, the ring and the queue
   paths are SW_COLOUR device px of colour with SW_EDGE device px of black on
   each side, fully opaque, at every zoom, resolution, HUD scale and ss: the
   owner's ruling, the reclaim UI mockup's HEAVY style. They are drawn with
   the one line rule of this pass (tagpu_line.h): records on the line grid,
   each `ss` line-grid px across its minor axis, decided per pixel by LFS. A
   wider stroke is several records side by side, each moved by a whole
   record across that axis, and the copies of one walk moved by `ss` abut
   exactly -- copy k covers [r + k ss - floor(ss/2), r + k ss - floor(ss/2) +
   ss - 1] -- so the stroke is solid by construction; the last copy overlaps
   the one before it when the width is no multiple of ss. Along the walk a
   record reaches floor(ss/2) before its first end and ss - 1 - floor(ss/2)
   past its last (tagpu_line.h, the major-axis window), so a dash stops
   within a game px of where it is cut, as the mockup's butt-capped dashes
   do; a bracket arm, which the mockup square-caps, is a filled rect that
   carries its cap itself.

   OPAQUE MEANS WHOLE QUANTA. Without devres the target is box-resolved to
   the game resolution before the composite stretches it by devPx, so a band
   that starts on an odd line-grid px at ss 2 resolves to two half-covered
   game px: a line that reads half transparent. So the widths are whole
   quanta -- `ss` line-grid px, one game px, without devres; one line-grid px
   with it, where the composite reads the target itself -- and every band
   starts on a quantum. A quantum is devPx * q / ss device px, so the widths
   are the nearest whole quanta to SW_COLOUR and SW_EDGE device px, at least
   one each: exact wherever a device px is a whole number of quanta, and the
   nearest the frame can carry where it is not (at a devPx of 1.5, two game
   px of colour are 3 device px and the one of black is 1.5). The colour is
   never narrower than one record.

   THE DASHES AND THE ARMS are device px as well: the ring 6 on / 4 off, and an
   arm 30 % of the box's shorter side on the screen, clamped to 7..20.

   What a commit queues is not this pass's: the order markers draw it, as they
   draw every other queued order (tagpu_order.c).

   BOUND: the acquire bounds every coordinate to +-TAGPU_PK_PLACE_COORD, a box
   to 1..TAGPU_PK_SWEEP_BOXMAX and the counts to TAGPU_PK_MAX_SWEEP, and
   devPx is clamped to [0.25, 16]. A line-grid end past SW_FAR is refused
   (sw_near), which leaves the copies' offsets, a few dozen px, far inside
   TAGPU_LINE_FAR, the bound tagpu_line_clip's arithmetic holds to. A box past SW_REACH screen px
   outside the zoom's effective rect makes no line, and a bucket that is full
   refuses the rest, counted in `s_swover`. */
#define SW_COLOUR    3.0                       /* device px of colour        */
#define SW_EDGE      1.0                       /* ...and of black each side   */
#define SW_MAXCOLQ   6                         /* quanta, at a devPx below 1  */
#define SW_MAXEDGEQ  2
#define SW_DASH_ON   6.0                       /* the ring: 6 px on, 4 off   */
#define SW_DASH_OFF  4.0
#define SW_ARM_SHARE 0.3                       /* a bracket's arm, of the box's */
#define SW_ARM_MIN   7.0                       /* shorter side, device px     */
#define SW_ARM_MAX   20.0
#define SW_REACH     32
#define SW_FAR       (TAGPU_LINE_FAR - 65536)
/* records: a bracket is 8 rects, each about W / ss colour and (W + 2B) / ss
   black records -- 24 and 40 at ss 2 and a devPx of 1 -- for 1024 targets and
   the hovered feature, then the ring's dashes; what the cap refuses is counted
   in `s_swover` */
#define MAXSWC       65536
#define MAXSWK       (2 * MAXSWC)              /* their black outline        */
#define MAXSWQ       (2 * QUADV)               /* the centre dot and its edge */
#define MAXSWX       (160 * QUADV)             /* the readout's glyphs       */
static float s_swc[MAXSWC * MVST];
static float s_swk[MAXSWK * MVST];
static float s_swq[MAXSWQ * MVST];
static float s_swx[MAXSWX * MVST];
static int   s_nswc, s_nswk, s_nswq, s_nswx;
static int   s_cSweep;                  /* targets bracketed, this frame      */
static int   s_swover;                  /* lines or glyphs refused, a frame   */
static int   s_swQ, s_swW, s_swB;       /* the quantum, the colour, the edge: line-grid px */
static double s_swDev;                  /* line-grid px a device px            */

/* this frame's widths, from the composite's scale (the header above) */
static void sw_widths(const TAGPU_FXVIEW* v)
{
    double k = v->devPx >= 0.25f && v->devPx <= 16.0f ? (double)v->devPx : 1.0;
    double cell;
    int wq, bq;
    s_swQ = v->devres ? 1 : s_ss;
    cell = k * s_swQ / s_ss;
    wq = (int)floor(SW_COLOUR / cell + 0.5);
    bq = (int)floor(SW_EDGE / cell + 0.5);
    wq = wq < 1 ? 1 : wq > SW_MAXCOLQ ? SW_MAXCOLQ : wq;
    bq = bq < 1 ? 1 : bq > SW_MAXEDGEQ ? SW_MAXEDGEQ : bq;
    s_swW = wq * s_swQ;
    if (s_swW < s_ss) s_swW = s_ss;
    s_swB = bq * s_swQ;
    s_swDev = (double)s_ss / k;
}

/* a pre-zoom point on the line grid, unrounded: ss * Z(p), tagpu_line_px's value before its floor */
static void sw_grid(double x, double y, double* gx, double* gy)
{
    *gx = ((x - s_zcx) * s_zoom + s_zcx) * s_ss;
    *gy = ((y - s_zcy) * s_zoom + s_zcy) * s_ss;
}

static int sw_near(double v) { return v >= -SW_FAR && v <= SW_FAR; }

/* ONE RECORD between two line-grid ends, put_line's tail: the A/B oracle's copy before the
   clip, DrawLine's clip, then the ends' centres. 0 when the bucket is full. */
static int sw_rec(float* bucket, int* n, int cap, int ax, int ay, int bx, int by, int col)
{
    float* o;
    if (*n >= cap) { s_swover++; return 0; }
    tagpu_line_ab_add(&s_lab, ax, ay, bx, by, col);
    if (!tagpu_line_clip(&ax, &ay, &bx, &by, s_clipL, s_clipT, s_clipR, s_clipB,
                         s_clipW, s_clipH))
        return 1;
    o = bucket + (size_t)*n * MVST;
    o[0] = tagpu_line_centre(ax, s_ss); o[1] = tagpu_line_centre(ay, s_ss);
    o[2] = tagpu_line_centre(bx, s_ss); o[3] = tagpu_line_centre(by, s_ss);
    o[4] = 0.0f; o[5] = 0.0f; o[6] = (float)col / 255.0f; o[7] = 0.0f;
    (*n)++;
    return 1;
}

/* A band `width` line-grid px across the minor axis of the walk from a to b (x-major when
   `xmajor`), its first px `rel` px from the walk's: copies of the walk moved by whole records, the
   last pulled back to end on the band's edge. A record whose walk is at r covers
   [r - floor(ss/2), r - floor(ss/2) + ss - 1] across it, hence the floor(ss/2). `width` >= ss. */
static void sw_copies(float* bucket, int* n, int cap, int ax, int ay, int bx, int by, int xmajor,
                      int rel, int width, int col)
{
    int off = 0;
    for (;;) {
        int d;
        if (off > width - s_ss) off = width - s_ss;
        d = rel + off + s_ss / 2;
        if (!(xmajor ? sw_rec(bucket, n, cap, ax, ay + d, bx, by + d, col)
                     : sw_rec(bucket, n, cap, ax + d, ay, bx + d, by, col)))
            return;
        if (off == width - s_ss) return;
        off += s_ss;
    }
}

/* a rect of line-grid px, [x0, x1] x [y0, y1] inclusive, filled with records along its longer
   side, each walk on its first row or column; each side is at least ss */
static void sw_fill(float* bucket, int* n, int cap, int x0, int y0, int x1, int y1, int col)
{
    int lo = s_ss / 2, hi = s_ss - 1 - s_ss / 2;
    if (x1 - x0 >= y1 - y0) sw_copies(bucket, n, cap, x0 + lo, y0, x1 - hi, y0, 1, 0, y1 - y0 + 1, col);
    else                    sw_copies(bucket, n, cap, x0, y0 + lo, x0, y1 - hi, 0, 0, x1 - x0 + 1, col);
}

/* a rect's black, grown by the edge on every side, then its colour */
static void sw_rect(int x0, int y0, int x1, int y1, int col, int black)
{
    sw_fill(s_swk, &s_nswk, MAXSWK, x0 - s_swB, y0 - s_swB, x1 + s_swB, y1 + s_swB, black);
    sw_fill(s_swc, &s_nswc, MAXSWC, x0, y0, x1, y1, col);
}

/* the band start nearest `c` - W / 2 that lies on a quantum: a band centred on `c` */
static int sw_start(double c)
{
    return s_swQ * (int)floor((c - s_swW * 0.5) / s_swQ + 0.5);
}

/* One stroke between two line-grid ends, centred on the walk across its minor axis, its band
   starting on a quantum at each end: the black into `kb`, the colour into `cb`, drawn over it. */
static void stroke_into(float* kb, int* nk, int capk, float* cb, int* nc, int capc,
                        int ax, int ay, int bx, int by, int col, int black)
{
    int xmajor = abs(by - ay) <= abs(bx - ax), h = s_swW / 2;
    if (xmajor) { ay = sw_start(ay + 0.5) + h; by = sw_start(by + 0.5) + h; }
    else        { ax = sw_start(ax + 0.5) + h; bx = sw_start(bx + 0.5) + h; }
    sw_copies(kb, nk, capk, ax, ay, bx, by, xmajor, -h - s_swB, s_swW + 2 * s_swB, black);
    sw_copies(cb, nc, capc, ax, ay, bx, by, xmajor, -h, s_swW, col);
}

static void sw_stroke(int ax, int ay, int bx, int by, int col, int black)
{
    stroke_into(s_swk, &s_nswk, MAXSWK, s_swc, &s_nswc, MAXSWC, ax, ay, bx, by, col, black);
}

static void bd_stroke(int ax, int ay, int bx, int by, int col, int black);

/* a polyline of pre-zoom points, closed or open, dashed `on` / `off` device px along its length
   on the line grid, into the sweep's buckets or, with `board`, the drawing board's */
static void dashed(const double* xs, const double* ys, int n, int closed, double on, double off,
                   int col, int black, int board)
{
    double phase = 0.0, lon = on * s_swDev, period = (on + off) * s_swDev;
    int i;
    for (i = 0; i < (closed ? n : n - 1); i++) {
        int j = (i + 1) % n;
        double x0, y0, x1, y1, dx, dy, len, t = 0.0;
        sw_grid(xs[i], ys[i], &x0, &y0);
        sw_grid(xs[j], ys[j], &x1, &y1);
        if (!sw_near(x0) || !sw_near(y0) || !sw_near(x1) || !sw_near(y1)) continue;
        dx = x1 - x0; dy = y1 - y0;
        len = sqrt(dx * dx + dy * dy);
        if (!(len > 0.0)) continue;
        while (t < len) {
            double step = phase < lon ? lon - phase : period - phase;
            if (step > len - t) step = len - t;
            if (phase < lon)
                (board ? bd_stroke : sw_stroke)((int)floor(x0 + dx * t / len),
                                                (int)floor(y0 + dy * t / len),
                                                (int)floor(x0 + dx * (t + step) / len),
                                                (int)floor(y0 + dy * (t + step) / len), col, black);
            t += step;
            phase += step;
            if (phase >= period) phase -= period;
        }
    }
}

/* A box's brackets: four L corners on the rect [x, x + w] x [z, z + d] of the item, each arm a
   filled rect from the corner's outer edge, square-capped as the mockup's. 1 when drawn. */
static int sw_bracket(const TAGPU_FXVIEW* v, const TAGPU_PK_SWEEPITEM* e, int col, int black)
{
    const double reach = SW_REACH * s_px;
    double l = (double)e->x - v->eyeX + v->vpL, r = l + e->w;
    double t = (double)e->z - v->eyeY + v->vpT, b = t + e->d;
    double gl, gt, gr, gb, side, arm;
    int L, T, R, B, W = s_swW, A;
    if (r < v->evpL - reach || l > v->evpL + v->evw + reach ||
        b < v->evpT - reach || t > v->evpT + v->evh + reach) return 0;
    sw_grid(l, t, &gl, &gt);
    sw_grid(r, b, &gr, &gb);
    if (!sw_near(gl) || !sw_near(gt) || !sw_near(gr) || !sw_near(gb)) return 0;
    L = sw_start(gl); R = sw_start(gr); T = sw_start(gt); B = sw_start(gb);
    side = (gr - gl < gb - gt ? gr - gl : gb - gt) / s_swDev;
    arm = side * SW_ARM_SHARE;
    arm = arm < SW_ARM_MIN ? SW_ARM_MIN : arm > SW_ARM_MAX ? SW_ARM_MAX : arm;
    A = s_swQ * (int)floor(arm * s_swDev / s_swQ + 0.5) + W;
    sw_rect(L, T, L + A - 1, T + W - 1, col, black);         sw_rect(L, T, L + W - 1, T + A - 1, col, black);
    sw_rect(R + W - A, T, R + W - 1, T + W - 1, col, black); sw_rect(R, T, R + W - 1, T + A - 1, col, black);
    sw_rect(L, B, L + A - 1, B + W - 1, col, black);         sw_rect(L, B + W - A, L + W - 1, B + W - 1, col, black);
    sw_rect(R + W - A, B, R + W - 1, B + W - 1, col, black); sw_rect(R, B + W - A, R + W - 1, B + W - 1, col, black);
    return 1;
}

/* a string starting at x, glyph by glyph: each is its own atlas entry, so a readout whose
   numbers change every frame never fills the atlas with strings; the
   glyphs sit where the blitter's own loop puts them, each at the sum of the widths before it */
static void sw_text_at(double x, double y, const char* str, int col)
{
    float gx = (float)x;
    for (; *str; str++) {
        char one[2];
        int ax, ay, w, h, yoff;
        one[0] = *str; one[1] = 0;
        if (s_nswx + QUADV > MAXSWX) { s_swover++; return; }
        if (!tagpu_text_place(one, &ax, &ay, &w, &h, &yoff)) continue;
        gx = text_quad(s_swx, s_nswx, gx, (float)y, ax, ay, w, h, yoff, col, 0.0f, 0.0f);
        s_nswx += QUADV;
    }
}

/* ...and centred on x, with the atlas's own width */
static void sw_text(double x, double y, const char* str, int col)
{
    sw_text_at(x - (double)tagpu_text_width(str) * s_px / 2.0, y, str, col);
}

static void sw_square(double x, double y, double half, int col)
{
    float c = (float)col / 255.0f;
    float x0 = (float)(x - half), y0 = (float)(y - half), x1 = (float)(x + half), y1 = (float)(y + half);
    if (s_nswq + QUADV > MAXSWQ) return;
    put_at(s_swq, s_nswq + 0, x0, y0, -1.0f, -1.0f, 0.0f, 0.0f, c);
    put_at(s_swq, s_nswq + 1, x1, y0, -1.0f, -1.0f, 0.0f, 0.0f, c);
    put_at(s_swq, s_nswq + 2, x0, y1, -1.0f, -1.0f, 0.0f, 0.0f, c);
    put_at(s_swq, s_nswq + 3, x1, y0, -1.0f, -1.0f, 0.0f, 0.0f, c);
    put_at(s_swq, s_nswq + 4, x1, y1, -1.0f, -1.0f, 0.0f, 0.0f, c);
    put_at(s_swq, s_nswq + 5, x0, y1, -1.0f, -1.0f, 0.0f, 0.0f, c);
    s_nswq += QUADV;
}

/* The readout over the ring: `[KIND]`, the counts, the sums -- or that the ring holds none of
   the kind -- 22 px above the ring's highest point, or 16 px below its lowest when that would
   come within 30 px of the view's top, and kept 92 px inside its sides. */
static void sw_readout(const TAGPU_FXVIEW* v, const TAGPU_PK_SWEEP* h, double cx, double top,
                       double bottom)
{
    static const char* const KIND[TAGPU_PK_SWEEP_KINDS] = { "METAL", "ENERGY", "M + E", "STRUCTURES" };
    static const char* const NONE[TAGPU_PK_SWEEP_KINDS] = { "NO WRECKS HERE", "NO TREES HERE", "NO FEATURES HERE",
                                                            "NO STRUCTURES HERE" };
    char head[16], counts[48], sums[48];
    double lo = v->evpL + 92.0 * s_px, hi = v->evpL + v->evw - 92.0 * s_px;
    double ty = top - 22.0 * s_px, x = cx < lo ? lo : cx > hi ? hi : cx;
    if (ty < v->evpT + 30.0 * s_px) ty = bottom + 16.0 * s_px;
    if (lo > hi) x = v->evpL + v->evw / 2.0;
    _snprintf(head, sizeof head, "[%s]", KIND[h->kind]);
    head[sizeof head - 1] = 0;
    sw_text(x, ty - 13.0 * s_px, head, h->col[2]);
    if (!h->nwreck && !h->ntree) {
        sw_text(x, ty, NONE[h->kind], h->col[2]);
        return;
    }
    counts[0] = sums[0] = 0;
    if (h->kind == 3)
        _snprintf(counts, sizeof counts, "%u STRUCTURE%s", (unsigned)h->nwreck, h->nwreck > 1 ? "S" : "");
    else if (h->nwreck)
        _snprintf(counts, sizeof counts, "%u WRECK%s", (unsigned)h->nwreck, h->nwreck > 1 ? "S" : "");
    if (h->ntree) {
        size_t at = strlen(counts);
        _snprintf(counts + at, sizeof counts - at, "%s%u TREE%s", at ? "  " : "", (unsigned)h->ntree,
                  h->ntree > 1 ? "S" : "");
    }
    counts[sizeof counts - 1] = 0;
    if (h->metal >= 0.5f) _snprintf(sums, sizeof sums, "+%.0f METAL", (double)h->metal);
    if (h->energy >= 0.5f) {
        size_t at = strlen(sums);
        _snprintf(sums + at, sizeof sums - at, "%s+%.0f ENERGY", at ? "   " : "", (double)h->energy);
    }
    sums[sizeof sums - 1] = 0;
    sw_text(x, ty, counts, h->kind == 2 ? h->col[2] : h->col[0]);
    if (sums[0]) sw_text(x, ty + 13.0 * s_px, sums, h->col[2]);
}

static void gather_sweep(const TAGPU_FXVIEW* v)
{
    const TAGPU_PACKET* pk = v->packet;
    const TAGPU_PK_SWEEP* h = pk ? tagpu_pk_sweep(pk) : NULL;
    const TAGPU_PK_SWEEPITEM* it = h ? tagpu_pk_sweepitems(pk) : NULL;
    double xs[TAGPU_PK_SWEEP_RINGPTS], ys[TAGPU_PK_SWEEP_RINGPTS], top = 0.0, bottom = 0.0;
    int npt = 0;
    unsigned i;
    s_nswc = s_nswk = s_nswq = s_nswx = 0;
    s_cSweep = 0; s_swover = 0;
    if (!h) return;
    sw_widths(v);
    for (i = 0; i < pk->n_sweepitem; i++) {
        const TAGPU_PK_SWEEPITEM* e = &it[i];
        if (e->kind == TAGPU_PK_SWI_RINGPT && npt < (int)TAGPU_PK_SWEEP_RINGPTS) {
            xs[npt] = (double)e->x - v->eyeX + v->vpL;
            ys[npt] = (double)e->z - floor((double)e->h * 0.5) - v->eyeY + v->vpT;
            if (!npt || ys[npt] < top) top = ys[npt];
            if (!npt || ys[npt] > bottom) bottom = ys[npt];
            npt++;
        } else if (e->kind == TAGPU_PK_SWI_BOX) {
            if (sw_bracket(v, e, e->colour, h->col[3])) s_cSweep++;
        } else if (e->kind == TAGPU_PK_SWI_HOVER) {
            sw_bracket(v, e, e->colour, h->col[3]);
        }
    }
    if (!(h->flags & TAGPU_PK_SW_RING)) return;
    {
        double cx = (double)h->c[0] - v->eyeX + v->vpL;
        double cy = (double)h->c[2] - floor((double)h->c[1] * 0.5) - v->eyeY + v->vpT;
        if (npt >= 3) dashed(xs, ys, npt, 1, SW_DASH_ON, SW_DASH_OFF, h->col[1], h->col[3], 0);
        sw_square(cx, cy, 2.5 * s_px, h->col[3]);
        sw_square(cx, cy, 1.5 * s_px, h->col[1]);
        if (!npt) top = bottom = cy;
        sw_readout(v, h, cx, top, bottom);
    }
}

/* ---- THE DRAWING BOARD --------------------------------------------------
   The players' lines and markers and this player's pen, out of the packet's PK_BOARD tables
   (tagpu_board.c builds them on the game thread). Drawn in the sweep's layer, after it, and with
   the fog off: a mark an ally made is not a thing the viewer's sight hides.

   A LINE is the sweep's stroke (stroke_into), its colour band over a black edge, between the two
   ends projected as the engine projects a ground point: x - eyeX + vpL and z - floor(h / 2) -
   eyeY + vpT, in the frame's pre-zoom units. A MARKER is a pin of flat quads -- a stem and a
   head in its owner's colour -- standing on its ground point, and its text on a black plate to
   the right of the head, at a constant screen size: every offset is screen px times `s_px`, and
   the anchor goes on the device grid (`snap_device`). The text box is the plate of the marker
   it edits, or of a new one at its anchor, with a caret, framed in this player's colour. The
   eraser is a dashed ring of its radius around the pen.

   BOUND: the coordinates are data the acquire bounded. A segment whose two ends both lie more
   than BD_REACH screen px outside the zoom's effective rect, and a marker whose anchor does, make
   nothing; every line goes through sw_near and the viewport clip; a full bucket refuses the rest,
   counted in `s_bdover`. */
#define BD_REACH     48
#define BD_HEAD      6.0                       /* screen px: the head's half side           */
#define BD_STEM      20.0                      /* the stem's height                          */
#define BD_PLATE_H   15.0                      /* the plate's height                         */
#define BD_BOX_MIN   120.0                     /* the text box's least width                 */
#define BD_CUR_QUADS 16                        /* an ally's pointer: 5 arrows of 5 triangles, a plate;
                                                  also room for an edge arrow's 2 triangles     */
#define MAXBDC       65536
#define MAXBDK       (2 * MAXBDC)
#define MAXBDQ       (((int)TAGPU_PK_MAX_BDMARK * 6 + (int)TAGPU_PK_BD_CURSORS * BD_CUR_QUADS + 16) * QUADV)
#define MAXBDX       (8192 * QUADV)            /* glyphs, the markers' and the box's         */
static float s_bdc[MAXBDC * MVST];
static float s_bdk[MAXBDK * MVST];
static float s_bdq[MAXBDQ * MVST];
static float s_bdx[MAXBDX * MVST];
static int   s_nbdc, s_nbdk, s_nbdq, s_nbdx, s_bdover;

static void bd_stroke(int ax, int ay, int bx, int by, int col, int black)
{
    stroke_into(s_bdk, &s_nbdk, MAXBDK, s_bdc, &s_nbdc, MAXBDC, ax, ay, bx, by, col, black);
}

static void bd_rect(double x0, double y0, double x1, double y1, int col)
{
    float c = (float)col / 255.0f;
    float l = (float)x0, t = (float)y0, r = (float)x1, b = (float)y1;
    if (s_nbdq + QUADV > MAXBDQ) { s_bdover++; return; }
    put_at(s_bdq, s_nbdq + 0, l, t, -1.0f, -1.0f, 0.0f, 0.0f, c);
    put_at(s_bdq, s_nbdq + 1, r, t, -1.0f, -1.0f, 0.0f, 0.0f, c);
    put_at(s_bdq, s_nbdq + 2, l, b, -1.0f, -1.0f, 0.0f, 0.0f, c);
    put_at(s_bdq, s_nbdq + 3, r, t, -1.0f, -1.0f, 0.0f, 0.0f, c);
    put_at(s_bdq, s_nbdq + 4, r, b, -1.0f, -1.0f, 0.0f, 0.0f, c);
    put_at(s_bdq, s_nbdq + 5, l, b, -1.0f, -1.0f, 0.0f, 0.0f, c);
    s_nbdq += QUADV;
}

/* a string's glyphs from x, each its own atlas entry, as sw_text_at lays them */
static double bd_text(double x, double y, const char* str, unsigned len, int col)
{
    float gx = (float)x;
    unsigned k;
    for (k = 0; k < len; k++) {
        char one[2];
        int ax, ay, w, h, yoff;
        one[0] = str[k]; one[1] = 0;
        if (s_nbdx + QUADV > MAXBDX) { s_bdover++; break; }
        if (!tagpu_text_place(one, &ax, &ay, &w, &h, &yoff)) continue;
        gx = text_quad(s_bdx, s_nbdx, gx, (float)y, ax, ay, w, h, yoff, col, 0.0f, 0.0f);
        s_nbdx += QUADV;
    }
    return gx;
}

static double bd_text_w(const char* str, unsigned len)
{
    char buf[TAGPU_PK_BD_TEXT + 1];
    if (len > TAGPU_PK_BD_TEXT) len = TAGPU_PK_BD_TEXT;
    memcpy(buf, str, len);
    buf[len] = 0;
    return len ? (double)tagpu_text_width(buf) * s_px : 0.0;
}

/* which sides of the view, widened by BD_REACH, a point lies past: bits left, right, top, bottom */
static int bd_outcode(const TAGPU_FXVIEW* v, double x, double y)
{
    const double reach = BD_REACH * s_px;
    return (x < v->evpL - reach ? 1 : 0) | (x > v->evpL + v->evw + reach ? 2 : 0) |
           (y < v->evpT - reach ? 4 : 0) | (y > v->evpT + v->evh + reach ? 8 : 0);
}

/* a ground point's pre-zoom frame position; 0 past BD_REACH */
static int bd_anchor(const TAGPU_FXVIEW* v, int32_t x, int32_t h, int32_t z, double* px, double* py)
{
    const double reach = BD_REACH * s_px;
    *px = (double)x - v->eyeX + v->vpL;
    *py = (double)z - floor((double)h * 0.5) - v->eyeY + v->vpT;
    return !(*px < v->evpL - reach || *px > v->evpL + v->evw + reach ||
             *py < v->evpT - reach || *py > v->evpT + v->evh + reach);
}

/* the plate right of a pin's head at (x, y), its text over it; `frame` >= 0 frames it in that
   colour and adds the caret: the text box */
static void bd_plate(double x, double y, const char* text, unsigned len, int black, int white,
                     int frame, int blink)
{
    const double p = s_px;
    double l = x + (BD_HEAD + 3.0) * p, t = y - (BD_STEM + BD_HEAD + BD_PLATE_H * 0.5) * p;
    double w = bd_text_w(text, len) + 8.0 * p, tx;
    if (frame >= 0) {
        double cw = bd_text_w("_", 1);
        if (w + cw < BD_BOX_MIN * p) w = BD_BOX_MIN * p; else w += cw;
        bd_rect(l - p, t - p, l + w + p, t + BD_PLATE_H * p + p, frame);
    }
    bd_rect(l, t, l + w, t + BD_PLATE_H * p, black);
    tx = bd_text(l + 4.0 * p, t + 3.0 * p, text, len, white);
    if (frame >= 0 && blink) bd_text(tx, t + 3.0 * p, "_", 1, white);
}

static void bd_pin(double x, double y, int col, int black)
{
    const double p = s_px;
    bd_rect(x - 1.5 * p, y - (BD_STEM + 1.0) * p, x + 1.5 * p, y + 1.0 * p, black);
    bd_rect(x - 0.5 * p, y - BD_STEM * p, x + 0.5 * p, y, col);
    bd_rect(x - (BD_HEAD + 1.0) * p, y - (BD_STEM + 2.0 * BD_HEAD + 1.0) * p,
            x + (BD_HEAD + 1.0) * p, y - (BD_STEM - 1.0) * p, black);
    bd_rect(x - BD_HEAD * p, y - (BD_STEM + 2.0 * BD_HEAD) * p, x + BD_HEAD * p, y - BD_STEM * p, col);
}

/* the pointer arrow, its tip at (0, 0), in screen px: the replay's overlays and the board's
   allies draw it (gather_overlay, bd_cursor) */
#define OV_ARROW_N   7
static const float OV_ARROW[OV_ARROW_N][2] = {
    { 0, 0 }, { 0, 15 }, { 4, 11 }, { 7, 17 }, { 9, 16 }, { 6, 10 }, { 11, 10 } };
static const unsigned char OV_ARROW_TRI[5][3] = {
    { 0, 1, 2 }, { 0, 2, 5 }, { 0, 5, 6 }, { 2, 3, 4 }, { 2, 4, 5 } };

static void bd_tri(double ax, double ay, double bx, double by, double cx, double cy, int col)
{
    float c = (float)col / 255.0f;
    if (s_nbdq + 3 > MAXBDQ) { s_bdover++; return; }
    put_at(s_bdq, s_nbdq + 0, (float)ax, (float)ay, -1.0f, -1.0f, 0.0f, 0.0f, c);
    put_at(s_bdq, s_nbdq + 1, (float)bx, (float)by, -1.0f, -1.0f, 0.0f, 0.0f, c);
    put_at(s_bdq, s_nbdq + 2, (float)cx, (float)cy, -1.0f, -1.0f, 0.0f, 0.0f, c);
    s_nbdq += 3;
}

/* AN ALLY'S POINTER: the replay overlay's arrow (OV_ARROW, its tip at the world point), filled in
   the ally's colour over the same arrow in black at a screen pixel either way, and the ally's name
   in that colour on a black plate below and right of it. */
static void bd_cursor(double x, double y, int col, int black, const char* name, unsigned len)
{
    static const double off[5][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 }, { 0, 0 } };
    const double p = s_px;
    int k, j;
    for (j = 0; j < 5; j++)
        for (k = 0; k < 5; k++) {
            const float* a = OV_ARROW[OV_ARROW_TRI[k][0]];
            const float* b = OV_ARROW[OV_ARROW_TRI[k][1]];
            const float* c = OV_ARROW[OV_ARROW_TRI[k][2]];
            double ox = x + off[j][0] * p, oy = y + off[j][1] * p;
            bd_tri(ox + a[0] * p, oy + a[1] * p, ox + b[0] * p, oy + b[1] * p, ox + c[0] * p,
                   oy + c[1] * p, j < 4 ? black : col);
        }
    if (len) {
        double l = x + 12.0 * p, t = y + 14.0 * p, w = bd_text_w(name, len) + 8.0 * p;
        bd_rect(l, t, l + w, t + BD_PLATE_H * p, black);
        bd_text(l + 4.0 * p, t + 3.0 * p, name, len, col);
    }
}

/* AN EDGE ARROW: a triangle 18 screen px long pointing `dir` (256ths of a turn from +x toward +y,
   the projected plane's z), in the marker's colour on a black one 2 px larger, its centre at the
   anchor the fill placed inside the view's edge. */
static void bd_edge(double x, double y, unsigned dir, int col, int black)
{
    const double p = s_px, a = 6.283185307179586 * (double)(dir & 255u) / 256.0;
    const double ux = cos(a), uy = sin(a), nx = -uy, ny = ux;
    int j;
    for (j = 0; j < 2; j++) {
        const double g = j ? 0.0 : 2.0;
        bd_tri(x + ux * (11.0 + g) * p, y + uy * (11.0 + g) * p,
               x - ux * (7.0 + g) * p + nx * (8.0 + g) * p, y - uy * (7.0 + g) * p + ny * (8.0 + g) * p,
               x - ux * (7.0 + g) * p - nx * (8.0 + g) * p, y - uy * (7.0 + g) * p - ny * (8.0 + g) * p,
               j ? col : black);
    }
}

static void gather_board(const TAGPU_FXVIEW* v)
{
    const TAGPU_PACKET* pk = v->packet;
    const TAGPU_PK_BOARD* h = pk ? tagpu_pk_board(pk) : NULL;
    const TAGPU_PK_BDSEG* sg = h ? tagpu_pk_bdsegs(pk) : NULL;
    const TAGPU_PK_BDMARK* mk = h ? tagpu_pk_bdmarks(pk) : NULL;
    const int white = pk ? pk->gui_col[GUI_WHITE] : 0;
    const int blink = (v->frame_counter / 20u) & 1u;
    unsigned i;
    int black;
    s_nbdc = s_nbdk = s_nbdq = s_nbdx = 0;
    s_bdover = 0;
    if (!h) return;
    black = h->black;
    sw_widths(v);
    for (i = 0; i < pk->n_bdseg; i++) {
        const TAGPU_PK_BDSEG* e = &sg[i];
        double ax, ay, bx, by, gax, gay, gbx, gby;
        /* a segment is skipped only when both ends lie past the same side: one crossing the
           view with both ends off it is drawn, cut by sw_near and the viewport clip */
        bd_anchor(v, e->a[0], e->a[1], e->a[2], &ax, &ay);
        bd_anchor(v, e->b[0], e->b[1], e->b[2], &bx, &by);
        if (bd_outcode(v, ax, ay) & bd_outcode(v, bx, by)) continue;
        sw_grid(ax, ay, &gax, &gay);
        sw_grid(bx, by, &gbx, &gby);
        if (!sw_near(gax) || !sw_near(gay) || !sw_near(gbx) || !sw_near(gby)) continue;
        bd_stroke((int)floor(gax), (int)floor(gay), (int)floor(gbx), (int)floor(gby), e->colour, black);
    }
    for (i = 0; i < pk->n_bdmark; i++) {
        const TAGPU_PK_BDMARK* m = &mk[i];
        double x, y;
        float fx, fy;
        if ((m->flags & (TAGPU_PK_BDM_CURSOR | TAGPU_PK_BDM_EDGE)) ||
            !bd_anchor(v, m->x, m->h, m->z, &x, &y)) continue;
        fx = (float)x; fy = (float)y;
        snap_device(&fx, &fy);
        bd_pin(fx, fy, m->colour, black);
        if (m->flags & TAGPU_PK_BDM_EDIT)
            bd_plate(fx, fy, h->text, h->len, black, white, h->colour, blink);
        else if (m->len)
            bd_plate(fx, fy, m->text, m->len, black, white, -1, 0);
    }
    if (h->flags & TAGPU_PK_BD_BOX) {
        int edits = 0;
        double x, y;
        for (i = 0; i < pk->n_bdmark; i++) if (mk[i].flags & TAGPU_PK_BDM_EDIT) edits = 1;
        if (!edits && bd_anchor(v, h->box[0], h->box[1], h->box[2], &x, &y)) {
            float fx = (float)x, fy = (float)y;
            snap_device(&fx, &fy);
            bd_pin(fx, fy, h->colour, black);
            bd_plate(fx, fy, h->text, h->len, black, white, h->colour, blink);
        }
    }
    for (i = 0; i < pk->n_bdmark; i++) {
        const TAGPU_PK_BDMARK* m = &mk[i];
        double x, y;
        float fx, fy;
        if (!(m->flags & TAGPU_PK_BDM_CURSOR) || !bd_anchor(v, m->x, m->h, m->z, &x, &y)) continue;
        fx = (float)x; fy = (float)y;
        snap_device(&fx, &fy);
        bd_cursor(fx, fy, m->colour, black, m->text, m->len);
    }
    for (i = 0; i < pk->n_bdmark; i++) {
        const TAGPU_PK_BDMARK* m = &mk[i];
        double x, y;
        float fx, fy;
        if (!(m->flags & TAGPU_PK_BDM_EDGE) || !bd_anchor(v, m->x, 0, m->z, &x, &y)) continue;
        fx = (float)x; fy = (float)y;
        snap_device(&fx, &fy);
        bd_edge(fx, fy, m->dir, m->colour, black);
    }
    if ((h->flags & TAGPU_PK_BD_ERASE) && (h->flags & TAGPU_PK_BD_PEN)) {
        double cx, cy, xs[32], ys[32];
        int k;
        if (bd_anchor(v, h->pen[0], h->pen[1], h->pen[2], &cx, &cy)) {
            for (k = 0; k < 32; k++) {
                double a = 6.283185307179586 * k / 32;
                xs[k] = cx + h->erase * cos(a);
                ys[k] = cy + h->erase * sin(a);
            }
            dashed(xs, ys, 32, 1, SW_DASH_ON, SW_DASH_OFF, white, black, 1);
        }
    }
}

/* ---- THE REPLAY'S OVERLAYS ----------------------------------------------
   A playback's recorded cursors and clicks, out of the packet's PK_OVERLAY table
   (tagpu_replay.c, THE OVERLAYS, builds it on the game thread from the
   recording; the selections are the native pass's rectangles, from
   PK_UNIT.rsel). Drawn last and WITH THE FOG OFF, as the build cursor is: a
   recorded player's pointer is not a thing the viewer's sight hides.

   THE PROJECTION is the engine's, selbox_emit's: x - eyeX + vpL and
   z - floor(h / 2) - eyeY + vpT, in the frame's pre-zoom units. Each shape's
   offsets are multiplied by `s_px`, one screen pixel in those units, so it
   keeps its screen size at every zoom, and its anchor goes on the device grid
   by `snap_device`. A cursor is a filled arrow, 18 screen px tall, with a
   one-pixel outline in the GUI's black; a click a 16-segment ring in its
   player's colour whose radius shrinks from 16 to 4 screen px over the
   REC_CLICK_SHOW ticks it lasts.

   BOUND: the coordinates are data. An item whose anchor lies more than
   OV_REACH screen px outside the zoom's effective rect is dropped before any
   vertex is made, so no triangle carries a far coordinate, and every line
   goes through put_line's TAGPU_LINE_FAR bound and the viewport clip. The
   buckets hold the acquire's TAGPU_PK_MAX_OVERLAY items of either kind. */
#define OV_SEG       16
#define OV_REACH     32
#define MAXOVT       ((int)TAGPU_PK_MAX_OVERLAY * 5 * 3)      /* arrow triangle verts     */
#define MAXOVL       ((int)TAGPU_PK_MAX_OVERLAY * OV_SEG)     /* rings or arrow outlines  */
static float s_ovt[MAXOVT * MVST];
static float s_ovl[MAXOVL * MVST];
static int   s_novt, s_novl, s_novlRing;   /* the rings' lines come first in s_ovl */

static void ov_line(double x0, double y0, double x1, double y1, int col, float wx, float wz)
{
    if (s_novl < MAXOVL &&
        put_line(s_ovl + (size_t)s_novl * MVST, x0, y0, x1, y1, NULL, wx, wz,
                 (float)col / 255.0f, 0.0f))
        s_novl++;
}

/* An item's anchor in the frame's pre-zoom units, on the device grid, and the world point the
   vertex carries; 0 for one past OV_REACH, which makes no vertex. */
static int ov_anchor(const TAGPU_FXVIEW* v, const TAGPU_PK_OVERLAY* o, float* x, float* y,
                     float* wz)
{
    const double reach = OV_REACH * s_px;
    const double z = (double)o->z - floor((double)o->h * 0.5);
    const double px = (double)o->x - v->eyeX + v->vpL, py = z - v->eyeY + v->vpT;
    if (px < v->evpL - reach || px > v->evpL + v->evw + reach ||
        py < v->evpT - reach || py > v->evpT + v->evh + reach)
        return 0;
    *x = (float)px;
    *y = (float)py;
    *wz = (float)z;
    snap_device(x, y);
    return 1;
}

static void gather_overlay(const TAGPU_FXVIEW* v)
{
    const TAGPU_PACKET* pk = v->packet;
    const TAGPU_PK_OVERLAY* ov = tagpu_pk_overlay(pk);
    unsigned i;
    int k, j;
    float x, y, wz;
    s_novt = s_novl = s_novlRing = 0;
    if (!ov) return;
    /* the rings first, so a cursor is drawn over a click it has just made */
    for (i = 0; i < pk->n_overlay; i++) {
        const TAGPU_PK_OVERLAY* o = &ov[i];
        unsigned age = o->age < REC_CLICK_SHOW ? o->age : REC_CLICK_SHOW - 1;
        double r = (4.0 + 12.0 * (double)(REC_CLICK_SHOW - age) / REC_CLICK_SHOW) * s_px;
        if (o->kind != TAGPU_PK_OV_CLICK || !ov_anchor(v, o, &x, &y, &wz)) continue;
        for (k = 0; k < OV_SEG; k++) {
            double a0 = 6.283185307179586 * k / OV_SEG, a1 = 6.283185307179586 * (k + 1) / OV_SEG;
            ov_line(x + r * cos(a0), y + r * sin(a0), x + r * cos(a1), y + r * sin(a1), o->colour,
                    (float)o->x, wz);
        }
    }
    s_novlRing = s_novl;
    for (i = 0; i < pk->n_overlay; i++) {
        const TAGPU_PK_OVERLAY* o = &ov[i];
        if (o->kind != TAGPU_PK_OV_CURSOR || !ov_anchor(v, o, &x, &y, &wz)) continue;
        for (k = 0; k < 5 && s_novt + 3 <= MAXOVT; k++)
            for (j = 0; j < 3; j++) {
                const float* c = OV_ARROW[OV_ARROW_TRI[k][j]];
                put_ord(s_ovt, s_novt++, x + (float)(c[0] * s_px), y + (float)(c[1] * s_px),
                        (float)o->x, wz, (float)o->colour / 255.0f);
            }
        for (k = 0; k < OV_ARROW_N; k++) {
            const float* a = OV_ARROW[k];
            const float* b = OV_ARROW[(k + 1) % OV_ARROW_N];
            ov_line(x + a[0] * s_px, y + a[1] * s_px, x + b[0] * s_px, y + b[1] * s_px,
                    pk->gui_col[GUI_BLACK], (float)o->x, wz);
        }
    }
}

/* ---- IMPAI'S DEBUG OVERLAY ---------------------------------------------
   One ImpAI seat's knowledge out of the packet's PK_IMPAI table (tagpu_impai.c, THE OVERLAY, builds it on
   the game thread from ImpAI's recorded state), drawn over the world with the fog off, after the sweep:
   a cell of the chosen map layer as a filled square centred in its 256-px cell whose side grows with its
   shade; each row as a small square in its class's colour -- own blue, line of sight red, an ally's
   shared radar cyan, radar or sonar yellow, a ghost grey; a metal patch as a green ring; and a white
   readout line. A cell's colour is its layer's: ground red, air cyan, water blue, influence green (red
   where negative), presence yellow; a reach cell cycles its label through 249..254. The colours are the
   standard palette's system entries 248..255 (MEASURED from PALETTE.PAL: 248 grey 808080, 249 red FF0000,
   250 green 00FF00, 251 yellow FFFF00, 252 blue 0000FF, 253 magenta FF00FF, 254 cyan 00FFFF, 255 white
   FFFFFF). Projected as the engine projects, as the replay's overlays are. Reads only the packet.

   BOUND: the acquire holds every item's kind, shade, side and point (tagpu_packet.c); an item whose
   anchor lies more than IM_REACH screen px outside the zoom's effective rect makes no vertex, and the
   buckets hold every item of the table's cap. */
#define IM_REACH   32
#define IM_SEG     16
#define MAXIMQ     ((int)TAGPU_PK_MAX_IMPAI * QUADV)
#define MAXIML     (256 * IM_SEG)
#define MAXIMX     (64 * QUADV)
static float s_imq[MAXIMQ * MVST];
static float s_iml[MAXIML * MVST];
static float s_imx[MAXIMX * MVST];
static int   s_nimq, s_niml, s_nimx;

/* every layer's but reach's, which IM_REACH_COL colours by label */
static const unsigned char IM_LAYER_COL[TAGPU_PK_IL_REACH] = { 249, 254, 252, 250, 251 };
static const unsigned char IM_REACH_COL[6] = { 249, 250, 251, 252, 253, 254 };

static void im_quad(double x0, double y0, double x1, double y1, int col, float wx, float wz)
{
    const float c = (float)col / 255.0f;
    if (s_nimq + QUADV > MAXIMQ) return;
    put_ord(s_imq, s_nimq + 0, (float)x0, (float)y0, wx, wz, c);
    put_ord(s_imq, s_nimq + 1, (float)x1, (float)y0, wx, wz, c);
    put_ord(s_imq, s_nimq + 2, (float)x0, (float)y1, wx, wz, c);
    put_ord(s_imq, s_nimq + 3, (float)x1, (float)y0, wx, wz, c);
    put_ord(s_imq, s_nimq + 4, (float)x1, (float)y1, wx, wz, c);
    put_ord(s_imq, s_nimq + 5, (float)x0, (float)y1, wx, wz, c);
    s_nimq += QUADV;
}

static int im_seen(const TAGPU_FXVIEW* v, double x, double y, double reach)
{
    return x >= v->evpL - reach && x <= v->evpL + v->evw + reach &&
           y >= v->evpT - reach && y <= v->evpT + v->evh + reach;
}

static void gather_impai(const TAGPU_FXVIEW* v)
{
    static const char* const LAYER[TAGPU_PK_IL_LAST + 1] = {
        "GROUND", "AIR", "WATER", "INFLUENCE", "PRESENCE", "REACH" };
    const TAGPU_PACKET* pk = v->packet;
    const TAGPU_PK_IMPAIHDR* h = pk ? tagpu_pk_impaihdr(pk) : NULL;
    const TAGPU_PK_IMPAI* it = h ? tagpu_pk_impai(pk) : NULL;
    const double reach = IM_REACH * s_px;
    char text[80];
    unsigned i;
    int k;
    float gx;
    s_nimq = s_niml = s_nimx = 0;
    if (!h) return;
    for (i = 0; i < pk->n_impai; i++) {
        const TAGPU_PK_IMPAI* e = &it[i];
        const double px = (double)e->x - v->eyeX + v->vpL;
        const double py = (double)e->z - floor((double)e->h * 0.5) - v->eyeY + v->vpT;
        if (e->kind == TAGPU_PK_IM_CELL) {
            const double side = (double)e->size * 32.0, s = side * ((e->level & 0x7Fu) + 1) / 16.0;
            int col = h->layer == TAGPU_PK_IL_REACH ? IM_REACH_COL[(e->level & 0x7Fu) % 6u]
                                                    : IM_LAYER_COL[h->layer];
            if (h->layer == TAGPU_PK_IL_INFLUENCE && (e->level & TAGPU_PK_IM_NEG)) col = 249;
            if (!im_seen(v, px + side / 2.0, py + side / 2.0, side + reach)) continue;
            im_quad(px + (side - s) / 2.0, py + (side - s) / 2.0, px + (side + s) / 2.0, py + (side + s) / 2.0,
                    col, (float)e->x, (float)e->z);
        } else if (e->kind == TAGPU_PK_IM_CLUSTER) {
            const double r = (double)e->size * 16.0 + 8.0;
            if (!im_seen(v, px, py, r + reach)) continue;
            for (k = 0; k < IM_SEG && s_niml < MAXIML; k++) {
                const double a0 = 6.283185307179586 * k / IM_SEG, a1 = 6.283185307179586 * (k + 1) / IM_SEG;
                if (put_line(s_iml + (size_t)s_niml * MVST, px + r * cos(a0), py + r * sin(a0),
                             px + r * cos(a1), py + r * sin(a1), NULL, (float)e->x, (float)e->z, 250.0f / 255.0f,
                             0.0f))
                    s_niml++;
            }
        } else {
            const int col = e->kind == TAGPU_PK_IM_OWN ? 252 : e->kind == TAGPU_PK_IM_GHOST ? 248
                          : (e->level & 0x02u) ? 249 : (e->level & 0x04u) ? 254 : 251;
            const double half = 2.0 * s_px;
            if (!im_seen(v, px, py, reach)) continue;
            im_quad(px - half, py - half, px + half, py + half, col, (float)e->x, (float)e->z);
        }
    }
    if (h->radar_age == 0xFFFFFFFFu)
        _snprintf(text, sizeof text, "IMPAI SEAT %u - %s - NO RADAR PASS YET", (unsigned)h->seat, LAYER[h->layer]);
    else
        _snprintf(text, sizeof text, "IMPAI SEAT %u - %s - RADAR AGE %u", (unsigned)h->seat, LAYER[h->layer],
                  (unsigned)h->radar_age);
    text[sizeof text - 1] = 0;
    gx = (float)(v->evpL + 8.0 * s_px);
    for (k = 0; text[k]; k++) {
        char one[2];
        int ax, ay, w, hh, yoff;
        one[0] = text[k]; one[1] = 0;
        if (s_nimx + QUADV > MAXIMX) break;
        if (!tagpu_text_place(one, &ax, &ay, &w, &hh, &yoff)) continue;
        gx = text_quad(s_imx, s_nimx, gx, (float)(v->evpT + 40.0 * s_px), ax, ay, w, hh, yoff, 255, 0.0f, 0.0f);
        s_nimx += QUADV;
    }
}

/* Grow one of the two unit-scaled buckets to `need` vertices. Grow only,
   doubling; 0 leaves the bucket and its capacity as they were. */
static int grow_verts(float** p, unsigned* cap, unsigned need)
{
    float* q;
    unsigned want;
    if (tagpu_grow_stress()) {
        /* the lever: a fresh block every frame, exactly `need` long */
        free(*p); *p = NULL; *cap = 0;
        if (!need) return 1;
        *p = (float*)malloc((size_t)need * MVST * sizeof(float));
        if (!*p) return 0;
        *cap = need;
        return 1;
    }
    if (need <= *cap) return 1;
    want = *cap ? *cap : 1024;
    while (want < need) {
        if (want > 0x7FFFFFFFu / 2u / MVST / sizeof(float)) return 0;
        want *= 2;
    }
    q = (float*)realloc(*p, (size_t)want * MVST * sizeof(float));
    if (!q) return 0;
    *p = q; *cap = want;
    return 1;
}

/* THE ICON BUCKET IS GROWN HERE, BEFORE THE ICONS ARE DECIDED, and nowhere
   else: tagpu_icon_frame hides a model only on a frame this answered 1 for,
   and a frame queues at most one icon a packet unit (its class icon or its
   radar contact, never both) and one hover ring, which the caller counts
   (tagpu_native.c asks for n_units + 1), so every icon of a frame with hidden
   models has its quad -- tagpu_mark_emit_icon's capacity test can refuse none. The
   bucket is not touched again until the next frame's call. */
int tagpu_mark_icon_room(unsigned n_units)
{
    if (n_units > 0xFFFFFFFFu / QUADV) return 0;
    return grow_verts(&s_icon, &s_iconCap, n_units * QUADV);
}

int tagpu_mark_gather(const TAGPU_FXVIEW* v)
{
    const TAGPU_PACKET* pk = v->packet;
    const TAGPU_PK_UNIT* uu;
    const unsigned char* gui;
    unsigned ui;
    int watched, nv = 0;

    s_nbar = 0; s_cBar = 0; s_norda = 0; s_nordl = 0; s_nordx = 0;
    s_nsel = 0; s_selover = 0; s_lfar = 0;
    s_nicon = 0; s_iconover = 0;
    s_nordxOrd = 0; s_ntext = 0; s_xover = 0;
    s_novt = 0; s_novl = 0; s_novlRing = 0;
    s_nplace = 0; s_cPlace = 0; s_cPlaceRed = 0; s_cPlaceTake = 0;
    s_nswc = s_nswk = s_nswq = s_nswx = 0; s_cSweep = 0; s_swover = 0;
    s_nbdc = s_nbdk = s_nbdq = s_nbdx = 0; s_bdover = 0;
    s_cForm = 0;
    s_nimq = s_niml = s_nimx = 0;
    if (!pk || !pk->in_game) return 0;
    /* BEFORE ANYTHING EMITS: a bar per unit at most, a selection rect per unit
       at most, and the unit count is bounded by the packet's own table. A
       bucket that would not grow keeps its old size, and the caps below then
       count what they refuse. */
    if (!grow_verts(&s_barv, &s_barvCap, pk->n_units * 2u * QUADV) ||
        !grow_verts(&s_sel, &s_selCap, pk->n_units * 4u)) {
        if (!s_saidGrow) {
            s_saidGrow = 1;
            flog("mark: a unit-scaled marker bucket would not grow to the packet's "
                 "unit count - markers past its old size are refused and counted");
        }
    }
    /* before anything emits: tagpu_order.c's labels come through
       tagpu_mark_emit_text, which sizes its quads with this */
    /* one font for the whole frame, before anything asks the atlas for a string:
       the packet's glyph copy, keyed on its generation (tagpu_text.h) */
    tagpu_text_frame(v->packet);
    s_px  = 1.0 / (double)(v->zoom > 0.0f ? v->zoom : 1.0f);
    s_zoom = v->zoom > 0.0f ? (double)v->zoom : 1.0;
    s_zcx = (double)v->zoomCx; s_zcy = (double)v->zoomCy;
    s_ss  = v->ss > 0 ? v->ss : 1;
    s_devres = v->devres != 0;
    /* the viewport and the surface on the line grid (tagpu_line.h) */
    tagpu_line_rect(v->vpL, v->vpT, v->vw, v->vh, s_ss,
                    &s_clipL, &s_clipT, &s_clipR, &s_clipB);
    s_clipW = v->gw * s_ss; s_clipH = v->gh * s_ss;
    /* the lines of a frame the A/B may claim, kept before the clip for the
       oracle; the claim in tagpu_mark_render writes them */
    tagpu_line_ab_begin(&s_lab, s_ab && !s_abDone);
    /* the strategic icons the unit gather queued, in BAR's order: they need
       the zoom and the device grid latched above */
    tagpu_icon_emit();
    /* first, and outside every gate below: neither the cursor nor the order
       markers are health bars, and neither `damagebars` nor `nobars` has
       anything to say about them */
    gather_cursor(v);
    gather_place(v);
    /* the formation move's dots: the player's gesture, so the cursor layer's
       gate, which is placement's -- the engine's GDI frame draws them instead
       while that layer is not ours (tagpu_markown.c, hook 9) */
    s_cForm = tagpu_mark_cursor_ours() ? tagpu_order_formation_gather(v) : 0;
    if (s_armed == 1 && !s_passive) gather_sweep(v);
    if (s_armed == 1 && !s_passive) gather_impai(v);
    if (s_armed == 1 && !s_passive) gather_board(v);
    if (s_armed == 1 && !s_passive) gather_overlay(v);
    if (s_armed == 1 && !s_passive) tagpu_order_gather(v);
    else if (s_passive) tagpu_markown_set_orders(0);
    tagpu_order_frame_done(v);
    /* everything emitted so far is a ShowRanges label, and the engine draws
       those UNDER the health bars */
    s_nordxOrd = s_nordx;
    /* One walk for both: the engine draws the bar and the group digit from the
       SAME loop (`0x469CB9` then `0x469CF9`), behind the same `damagebars`
       gate, so `nobars` may not take the digits with it. */
    if (s_armed != 1 || (!s_bars && !s_digits)) return 0;
    /* NO DOUBLE-DRAW REFUSAL, for the reason the terrain pass's emit gate has
       none (gpu-status 2.81): nothing of the engine's reaches the screen --
       its bars land in the reference surface and nowhere else -- so there is
       no pair to make. `markown` is still WANTED here, and it is on the
       defaults table, but as the PRODUCER of the snapshots this pass and
       `tagpu_order.c` draw from, not as the thing that earns us the right to
       draw. */
    if (!(pk->game_opt & 1)) return 0;                  /* damagebars */

    watched = pk->local_player;      /* 0x2A43: the bar loop's, see the header */
    gui = pk->gui_col;
    uu = tagpu_pk_units(pk);

    for (ui = 0; ui < pk->n_units && (unsigned)s_cBar < s_barvCap / (2u * QUADV); ui++) {
        const TAGPU_PK_UNIT* u = &uu[ui];
        int hp, maxhp, third, w, col;
        float x, y;                     /* the anchor, in game-frame units     */
        float fpx, fpa, fpd;            /* world x, ALTITUDE, map depth        */
        float wx, wz;
        if (u->owner != (unsigned)watched) continue;
        /* no model on screen, no bar and no digit: BAR fades both out where
           its icons take over */
        if (tagpu_icon_hides(ui)) continue;
        /* an opaque icon over a model it does not hide reads as an icon too: a
           bar drawn over the marker's quad would cross the picture. A fading
           icon keeps the bar, so the health stays until the icon has taken over */
        if (tagpu_icon_alpha(ui) == 255) continue;

        /* THE BAR SITS ON WHOEVER DREW THE BODY. That is the invariant, and it needs
           two branches because two different things draw units.

           OURS. `tagpu_native_owns_unit` is the very predicate the unit pass gathers
           on (`tagpu_native.c`, "units are gathered only by the unit pass"), so when
           it holds the body was placed from `tagpu_native_unit_pos` — the
           interpolated sub-pixel sample when there is one, that unit's own raw
           fractional 16.16 when there is not (`tagpu_subpix.off`, or a slot the walk
           skipped). Either way the bar takes the same number as the model under it.

           THE ENGINE'S. When it does not hold, the unit pass skipped this unit and
           the ENGINE drew the body, from `(s16)` reads of the same 16.16 — a floor.
           The bar has to floor with it, or it sits up to a whole game pixel off a
           body we did not place. `markown` has suppressed the engine's own bars
           globally by then, so this is not a rare path: a unit the type filter
           rejects still needs a bar from us. (A nanoframe is not one: the native
           pass owns every nanoframe.)

           THE BRANCH IS ON THE OWNERSHIP BIT, NOT ON THE ACCESSOR'S RESULT. The
           accessor returns 1 whenever its POINTER checks pass and hands back the
           raw fraction when the table holds no sample — it never reports "no
           sample" — so a branch on it alone would never reach the integer arm,
           and every engine-drawn unit would get a bar up to a pixel off its body.

           NEITHER CALL READS ENGINE MEMORY. The ownership answer is the PUBLISHER's — one bit in the
           packet, taken on the game thread with the def in hand — so the unit
           pass, this loop and the composite wipe act on one answer instead of
           three reads of the same bytes. `tagpu_mark_gather` is still called
           from inside the unit pass's own gather, on the same thread, in the
           same frame, AFTER the walk that fills the sub-pixel table, so the
           sample it finds is this frame's; the accessor refuses any sample that
           does not still describe this unit's current 16.16 position, so a
           recycled slot falls through to its own fraction.

           AND THE ANCHOR KEEPS ITS FRACTION TO THE LAST MOMENT. Flooring it
           quantises the bar in the frame's PRE-zoom units, so the bar steps `zoom`
           game pixels at a time while the body glides continuously underneath it:
           4 px at 4x, 8 px at ZOOM_MAX, a diagonal twitch at max zoom-in.
           `snap_device` puts the anchor on the
           DEVICE grid instead, the same rule the selection rect follows,
           so the step is 1/ss of a displayed pixel at every zoom.
           It runs on BOTH branches: on the engine's integers it is the identity at
           1x, so engine parity there is exact, and away from 1x it only makes an
           already sim-rate anchor land crisply. */
        if ((u->flags & TAGPU_PK_U_NATIVE) &&
            tagpu_native_unit_pos(u, &fpx, &fpa, &fpd)) {
            x  = fpx - (float)v->eyeX + 128.0f;
            y  = fpd - (float)v->eyeY - fpa * 0.5f + 32.0f + 10.0f;
            wx = fpx;
            wz = fpd - fpa * 0.5f;
        } else {
            /* the engine reads these as the HIGH WORD of the 16.16 triple —
               a floor — and the bar has to floor with it */
            int px = (int)(short)(u->pos[0] >> 16);   /* world x   */
            int pa = (int)(short)(u->pos[1] >> 16);   /* altitude  */
            int pd = (int)(short)(u->pos[2] >> 16);   /* map depth */
            x  = (float)(px - v->eyeX + 0x80);
            y  = (float)(pd - v->eyeY - (pa >> 1) + 0x20 + 0x0A);
            wx = (float)px;
            wz = (float)(pd - (pa >> 1));
        }
        /* cull to the ZOOM's rect, not the engine's: at zoom < 1 the frame
           shows units the engine's own HotUnits list has already dropped */
        if (x + 0x12 < v->evpL || x - 0x12 > v->evpL + v->evw ||
            y + 3 < v->evpT || y - 3 > v->evpT + v->evh) continue;

        /* one snap for the bar and the group digit both, so the two stay within half
           a game pixel of each other. (The digit's own snap inside
           `tagpu_mark_emit_text` is over the glyph's baseline, four rows below this,
           on the coarser grid a bitmap needs.) The fog is sampled at the UNSNAPPED anchor, in the
           projected world space the engine's screen grid is built in (tagpu_fx.h) —
           it is a world lookup, and the snap is a screen-space concern. */
        snap_device(&x, &y);

        /* THE GROUP DIGIT, `0x469CD1..0x469CF9`. Two things about it are the
           engine's and neither is obvious: the squad tag is tested as a DWORD
           (`mov ecx,[edi+0xac]; test ecx,ecx`) and only then used as a byte, so
           a unit whose 0xAD..0xAF are set shows a '0'; and the digit sits at
           `sy + 0x0E` where the BAR is at `sy + 0x0A`, i.e. four rows lower
           than `y` here. No health test — the engine's leaf returns early on a
           dead unit but the digit is drawn from the caller. */
        if (s_digits && !s_passive) {
            unsigned squad = u->squad;
            if (squad) {
                char d[2];
                int tc = tagpu_text_colour();
                d[0] = (char)('0' + (unsigned char)squad);
                d[1] = 0;
                if (!tagpu_mark_emit_text(x, y + 4.0f, d,
                                          (tc >= 0 && tc < 256) ? tc : gui[GUI_WHITE],
                                          wx, wz))
                    s_xover++;
            }
        }
        if (!s_bars) continue;

        hp = u->health;
        if (hp <= 0) continue;
        if (u->type_row == 0xFFFFu) continue;     /* no def resolved for it     */
        maxhp = u->max_health;
        if (maxhp <= 0) continue;                 /* the engine's div would trap */
        s_cBar++;
        if (s_passive) continue;      /* the A/B lever: count, let the engine draw */

        put_barf(s_barv, &nv, x - 17.0f, y - 2.0f, x + 17.0f, y + 2.0f, gui[GUI_BLACK],
                 wx, wz);
        /* (Health << 5) / maxHP as an UNSIGNED divide, and the thirds through
           the same maxHP/3 the engine's reciprocal multiply produces */
        w = (int)(((unsigned)(hp << 5)) / (unsigned)maxhp);
        third = (int)((unsigned)maxhp / 3u);
        col = hp > 2 * third ? gui[GUI_GREEN]
            : hp > third     ? gui[GUI_YELLOW]
            :                  gui[GUI_RED];
        put_barf(s_barv, &nv, x - 16.0f, y - 1.0f, x - 16.0f + (float)w, y + 1.0f, col,
                 wx, wz);
    }
    s_nbar = nv;
    return s_cBar;
}

/* ---- render ---- */

/* ---- THE HAND-OVER ------------------------------------------------------
   Built by `tagpu_mark_render` as it walks the buckets. The vertex block is
   ONE concatenation in one order, so every `first` recorded here indexes that
   block directly rather than being re-derived from the counts and left free to
   disagree with it. */
static float*        s_mkV;    static int s_mkVn, s_mkVcap;
static TAGPU_MKDRAW  s_mkD[TAGPU_MK_MAXDRAW]; static int s_mkDn;
static TAGPU_MKHAND  s_mkPub;
static int           s_mkHave, s_mkDropped;
static unsigned      s_mkFrame;

static int mk_room(int need)
{
    float* q;
    int c = s_mkVcap;
    if (need <= c) return 1;
    c = c ? c * 2 : 4096;
    while (c < need) c *= 2;
    q = (float*)realloc(s_mkV, (size_t)c * sizeof(float));
    if (!q) return 0;
    s_mkV = q; s_mkVcap = c;
    return 1;
}

/* append `n` vertices of MVST floats, returning the FIRST vertex index -- which
   is what the matching `mk_draw` records as its own `first` */
static int mk_push(const float* v, int n)
{
    int at = s_mkVn;
    if (n <= 0) return at;
    if (!mk_room((s_mkVn + n) * MVST)) { s_mkDropped = 1; return at; }
    memcpy(s_mkV + (size_t)s_mkVn * MVST, v, (size_t)n * MVST * sizeof(float));
    s_mkVn += n;
    return at;
}

static void mk_draw(int first, int count, int lines, int text, int fog, int tex,
                    int depth)
{
    if (count <= 0) return;
    if (s_mkDn >= TAGPU_MK_MAXDRAW) { s_mkDropped = 1; return; }
    s_mkD[s_mkDn].first = first; s_mkD[s_mkDn].count = count;
    s_mkD[s_mkDn].lines = lines; s_mkD[s_mkDn].text = text;
    s_mkD[s_mkDn].fog = fog;     s_mkD[s_mkDn].tex = tex;
    s_mkD[s_mkDn].depth = depth;
    s_mkD[s_mkDn].blend = tex == TAGPU_MK_TEX_ART || tex == TAGPU_MK_TEX_ICON;
    s_mkDn++;
}

void tagpu_mark_frame(unsigned frame_counter)
{
    s_mkFrame = frame_counter;
    s_mkHave = 0;
    s_nsel = 0;           /* emitted after the gather, so reset here as well */
}

int tagpu_mark_handover(TAGPU_MKHAND* out, unsigned now)
{
    if (!s_mkHave || !out || s_mkPub.frame != now) return 0;
    *out = s_mkPub;
    s_mkHave = 0;
    return 1;
}

/* NO ENGINE PIXEL: every marker this pass draws (the bars, the selection and
   band-box rects, the order lines and dots, the range circles, the group
   digit, the labels) is re-derived from engine STATE and drawn as our own
   geometry out of our own atlas. */


void tagpu_mark_render(const TAGPU_FXVIEW* v)
{
    int total, textBase = 0, selBase = 0, iconBase, ovtBase, ovlBase, placeBase, swBase, imBase, bdBase;

    /* THIS PASS BUILDS THE RECORD THE TWIN DRAWS FROM, and nothing else:
       `mk_push` and `mk_draw` are the record and are pure CPU. */

    s_mkVn = 0; s_mkDn = 0; s_mkDropped = 0;
    if (s_armed != 1) return;
    /* The heartbeat says "this pass ran", NOT "this pass drew something": a
       frame with no bars and no markers is the ordinary case, and letting the
       watchdog read that as a dead pass would hand the draw back and take it
       again 30 frames later, forever. */
    tagpu_markown_beat(v->frame_counter);
    if (!s_passive) {
        tagpu_markown_set_bars(s_bars);
        tagpu_markown_set_selbox(s_selbox);
        tagpu_markown_set_cursor(s_cursor);
        tagpu_markown_set_digits(s_digits);
    }

    if (s_nbar == 0 && s_ncurs == 0 && s_nplace == 0 && s_nsel == 0 && s_nicon == 0 &&
        s_norda == 0 && s_nordl == 0 && s_nordx == 0 && s_novt == 0 && s_novl == 0 &&
        s_nswk == 0 && s_nswc == 0 && s_nswq == 0 && s_nswx == 0 &&
        s_nimq == 0 && s_niml == 0 && s_nimx == 0 &&
        s_nbdk == 0 && s_nbdc == 0 && s_nbdq == 0 && s_nbdx == 0) return;

    /* ---- the A/B's lever ---- */
    {
        int taking = s_ab && !s_abDone;
        /* NO `ss` BOUND ON THIS A/B. The Vulkan lane captures its gw*ss by
           gh*ss world target, so this pass is measurable at every `ss`, including
           the configuration it actually ships in. The refusal belongs to the lane
           that can see the target: if there is none that frame, tagpu_vk.c says
           so by name and captures nothing. [tagpu_vk_world.h.] */
        /* THE ARMING, which is the whole of it. */
        s_abTaking = taking;
    }

    total = BARBASE + s_nbar;
    textBase = total + s_norda + s_nordl;

    /* ONE CONCATENATION, PUSHED ONCE, so every `first` below indexes the block
       tagpu_vk_mark.c receives. Pushed here rather than per draw because the
       buckets are contiguous and re-slicing them per draw is how the offsets
       and the geometry drift apart. The record IS the vertex block. */
    mk_push(s_verts, BARBASE);
    if (s_nbar) mk_push(s_barv, s_nbar);
    if (s_norda) mk_push(s_orda, s_norda);
    if (s_nordl) mk_push(s_ordl, s_nordl);
    if (s_nordx) mk_push(s_ordx, s_nordx);
    selBase = textBase + s_nordx;
    if (s_nsel) mk_push(s_sel, s_nsel);
    iconBase = selBase + s_nsel;
    if (s_nicon) mk_push(s_icon, s_nicon);
    ovtBase = iconBase + s_nicon;
    if (s_novt) mk_push(s_ovt, s_novt);
    ovlBase = ovtBase + s_novt;
    if (s_novl) mk_push(s_ovl, s_novl);
    placeBase = ovlBase + s_novl;
    if (s_nplace) mk_push(s_place, s_nplace);
    swBase = placeBase + s_nplace;
    if (s_nswk) mk_push(s_swk, s_nswk);
    if (s_nswc) mk_push(s_swc, s_nswc);
    if (s_nswq) mk_push(s_swq, s_nswq);
    if (s_nswx) mk_push(s_swx, s_nswx);
    imBase = swBase + s_nswk + s_nswc + s_nswq + s_nswx;
    if (s_nimq) mk_push(s_imq, s_nimq);
    if (s_niml) mk_push(s_iml, s_niml);
    if (s_nimx) mk_push(s_imx, s_nimx);
    bdBase = imBase + s_nimq + s_niml + s_nimx;
    if (s_nbdk) mk_push(s_bdk, s_nbdk);
    if (s_nbdc) mk_push(s_bdc, s_nbdc);
    if (s_nbdq) mk_push(s_bdq, s_nbdq);
    if (s_nbdx) mk_push(s_bdx, s_nbdx);

    /* THE SELECTION RECTS FIRST, and depth-tested: the engine draws each one
       inside the unit sweep, immediately before its own unit (`0x4699EB`,
       `0x469B8A`), so it is under that unit and every later row and over what
       came before -- which is what the unit pass's depth keys already encode,
       so the test reproduces the order the sweep had. Everything after it in
       this list is drawn over the finished world, as the engine draws it after
       the sweeps. Fogged like the bars: the fog overlay comes after the sweep. */
    if (s_nsel) {
        mk_draw(selBase, s_nsel, 1, 0, v->fogMode & 1, TAGPU_MK_TEX_NONE, 1);
    }
    /* THE STRATEGIC ICONS, second: over the world and the selection rects,
       under the orders, the bars, the digits and every UI layer, as BAR draws
       them. Not fogged -- the gather placed each over a unit it judged
       visible, or a radar contact -- and not depth-tested. */
    if (s_nicon) mk_draw(iconBase, s_nicon, 0, 2, 0, TAGPU_MK_TEX_ICON, 0);

    /* The engine's own order inside the block: order markers and their
       ShowRanges labels first (`0x469BFC`), then the health bars over them
       (`0x469CB9`), then the group digit over those (`0x469CF9`), and the build
       cursor last of all — after the fog overlay, which is why it carries no
       fog. */
    if (s_norda || s_nordl) {
        /* the art first, under every order line. The engine interleaves them
           per record in mask-bit order (`0x439B30`: build rect, dots, target
           circle, sprite), so its lines can fall either side of its art; one
           art draw cannot, and art under lines is the order that hides the
           least of a waypoint (ui-markers.md §6.5). The lines are LVS's
           instances, `ss` target pixels wide -- the rule the effects lines and
           the nanoframe wire follow too (tagpu_line.h) */
        if (s_norda) {
            mk_draw(total, s_norda, 0, 0, v->fogMode & 1, TAGPU_MK_TEX_ART, 0);
        }
        if (s_nordl) {
            mk_draw(total + s_norda, s_nordl, 1, 0, v->fogMode & 1, TAGPU_MK_TEX_NONE, 0);
        }
    }
    if (s_nordx) {
        /* tagpu_vk_mark.c gets the atlas bytes through the hand-over
           (`text`/`textGen`/`textW`/`textH`) and uploads its own */
        if (s_nordxOrd) {
            mk_draw(textBase, s_nordxOrd, 0, 1, v->fogMode & 1, TAGPU_MK_TEX_TEXT, 0);
        }
    }
    if (s_nbar) {
        mk_draw(BARBASE, s_nbar, 0, 0, v->fogMode & 1, TAGPU_MK_TEX_NONE, 0);
    }
    if (s_nordx > s_nordxOrd) {
        /* the digits, over the bars, out of the same atlas — a SECOND record
           rather than one widened range because the bars are drawn between the
           two, which is the engine's own order (the labels come out of the
           order driver at 0x469BFC and the digit at 0x469CF9). */
        mk_draw(textBase + s_nordxOrd, s_nordx - s_nordxOrd, 0, 1,
                v->fogMode & 1, TAGPU_MK_TEX_TEXT, 0);
    }
    /* last, and with the fog off: the engine draws these two rects after its
       fog overlay and never darkens them, and a placement's sites are the
       squares that replace its build square */
    if (s_ncurs) {
        mk_draw(CURSBASE, s_ncurs, 0, 0, 0, TAGPU_MK_TEX_NONE, 0);
    }
    if (s_nplace) {
        mk_draw(placeBase, s_nplace, 0, 0, 0, TAGPU_MK_TEX_NONE, 0);
    }
    /* the reclaim sweep in the same layer: every outline, then the lines over them, the
       centre dot, the readout */
    if (s_nswk) mk_draw(swBase, s_nswk, 1, 0, 0, TAGPU_MK_TEX_NONE, 0);
    if (s_nswc) mk_draw(swBase + s_nswk, s_nswc, 1, 0, 0, TAGPU_MK_TEX_NONE, 0);
    if (s_nswq) mk_draw(swBase + s_nswk + s_nswc, s_nswq, 0, 0, 0, TAGPU_MK_TEX_NONE, 0);
    if (s_nswx) mk_draw(swBase + s_nswk + s_nswc + s_nswq, s_nswx, 0, 1, 0, TAGPU_MK_TEX_TEXT, 0);
    /* ImpAI's overlay, a test lever's: its cells and points, its patch rings, its readout */
    if (s_nimq) mk_draw(imBase, s_nimq, 0, 0, 0, TAGPU_MK_TEX_NONE, 0);
    if (s_niml) mk_draw(imBase + s_nimq, s_niml, 1, 0, 0, TAGPU_MK_TEX_NONE, 0);
    if (s_nimx) mk_draw(imBase + s_nimq + s_niml, s_nimx, 0, 1, 0, TAGPU_MK_TEX_TEXT, 0);
    /* the drawing board over the sweep, fog off: the lines' edges, their colour, the pins and
       plates, the text */
    if (s_nbdk) mk_draw(bdBase, s_nbdk, 1, 0, 0, TAGPU_MK_TEX_NONE, 0);
    if (s_nbdc) mk_draw(bdBase + s_nbdk, s_nbdc, 1, 0, 0, TAGPU_MK_TEX_NONE, 0);
    if (s_nbdq) mk_draw(bdBase + s_nbdk + s_nbdc, s_nbdq, 0, 0, 0, TAGPU_MK_TEX_NONE, 0);
    if (s_nbdx) mk_draw(bdBase + s_nbdk + s_nbdc + s_nbdq, s_nbdx, 0, 1, 0, TAGPU_MK_TEX_TEXT, 0);
    /* the replay's overlays, over everything and with the fog off: the click rings, then the
       cursor arrows' fills, then their outlines */
    if (s_novlRing) mk_draw(ovlBase, s_novlRing, 1, 0, 0, TAGPU_MK_TEX_NONE, 0);
    if (s_novt) mk_draw(ovtBase, s_novt, 0, 0, 0, TAGPU_MK_TEX_NONE, 0);
    if (s_novl > s_novlRing)
        mk_draw(ovlBase + s_novlRing, s_novl - s_novlRing, 1, 0, 0, TAGPU_MK_TEX_NONE, 0);

    if (s_abTaking) {
        /* THE A/B CLAIM. `tagpu_vk_ab_arm` unlinks the target `_vk.ppm` at the instant the claim latches, which
           is what makes the file on the disk this arming's rather than an
           earlier run's; diff it against a capture from another BUILD. */
        s_abFrame = tagpu_vk_ab_arm("mark");
        s_abDone = 1;
        s_abTaking = 0;
        /* and the frame's lines as put_line had them before the clip, with
           the rect it clipped to (tagpu_line.h) */
        tagpu_line_ab_write(&s_lab, "mark", s_clipW, s_clipH, s_ss,
                            s_clipL, s_clipT, s_clipR, s_clipB);
    }

    /* PUBLISHED ONLY IF THE RECORD IS THE WHOLE DRAW. A list short of what the
       gather above found would have the Vulkan lane draw a marker layer missing
       a bucket, which is a different picture rather than an absent one. */
    if (!s_mkDropped && s_mkDn > 0) {
        memset(&s_mkPub, 0, sizeof s_mkPub);
        s_mkPub.frame = s_mkFrame;
        s_mkPub.verts = s_mkV; s_mkPub.nvert = s_mkVn;
        s_mkPub.draws = s_mkD; s_mkPub.ndraw = s_mkDn;
        s_mkPub.text = tagpu_text_atlas(&s_mkPub.textGen);
        tagpu_text_dims(&s_mkPub.textW, &s_mkPub.textH);
        s_mkPub.art = tagpu_order_art(&s_mkPub.artKey);
        s_mkPub.artW = TAGPU_ORDART_W; s_mkPub.artH = TAGPU_ORDART_H;
        {
            const TAGPU_ICONART* ia = tagpu_icontype_art();
            const unsigned char* gui = v->packet ? v->packet->gui_col : NULL;
            if (ia) {
                s_mkPub.icon = ia->pix; s_mkPub.iconW = ia->w; s_mkPub.iconH = ia->h;
                s_mkPub.iconKey = ia->key; s_mkPub.iconFill = ia->fill; s_mkPub.iconSel = ia->sel;
                s_mkPub.iconSelCol = ia->selcol;
            }
            s_mkPub.iconWhite = gui ? gui[GUI_WHITE] : GUI_WHITE;
            s_mkPub.iconInk = gui ? gui[GUI_BLACK] : GUI_BLACK;
        }
        /* the palette tagpu_vk_mark.c binds, as bytes -- the shape tagpu_fx.h
           uses for it */
        s_mkPub.pal = tagpu_pal_engine(); s_mkPub.palSerial = tagpu_pal_engine_serial();
        s_mkPub.key = tagpu_markown_key();
        s_mkPub.gw = (float)v->gw; s_mkPub.gh = (float)v->gh;
        s_mkPub.zoom = v->zoom > 0.0f ? v->zoom : 1.0f;
        s_mkPub.zoomCx = v->zoomCx; s_mkPub.zoomCy = v->zoomCy;
        s_mkPub.ss = v->ss > 0 ? v->ss : 1.0f;
        s_mkPub.vpL = v->vpL; s_mkPub.vpT = v->vpT;
        s_mkPub.vw = v->vw;   s_mkPub.vh = v->vh;
        s_mkPub.scissorOn = tagpu_native_scissor_on();
        s_mkPub.ab = s_abFrame; s_abFrame = 0;
        s_mkHave = 1;
    }

    if (s_log) {
        static unsigned last = 0;
        if (v->frame_counter - last >= 120) {
            char b[400];
            int nstr = 0, ndrop = 0;
            last = v->frame_counter;
            tagpu_text_stats(&nstr, &ndrop);
            _snprintf(b, sizeof b,
                "mark: bars=%d sel=%d selover=%d icons=%d iconover=%d cursor=%d place=%d placered=%d placetake=%d "
                "sweep=%d swover=%d form=%d ordart=%d "
                "ordline=%d far=%d text=%d(lab=%d) "
                "atlas=%d/%d over=%d key=%d vp=(%d,%d %dx%d) "
                "zoom=%.2f%s",
                s_cBar, s_nsel / 4, s_selover, s_nicon / QUADV, s_iconover, s_ncurs / QUADV, s_cPlace,
                s_cPlaceRed, s_cPlaceTake,
                s_cSweep, s_swover, s_cForm, s_norda / QUADV,
                s_nordl, s_lfar,
                s_ntext, s_nordxOrd / QUADV, nstr, ndrop, s_xover,
                tagpu_markown_key(), v->vpL, v->vpT, v->vw, v->vh, v->zoom,
                s_passive ? " (passive: engine still drawing)" : "");
            b[sizeof b - 1] = 0;
            flog(b);
        }
    }
}
