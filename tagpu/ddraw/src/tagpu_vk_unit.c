/* tagpu_vk_unit.c -- the posed unit bodies and their cast-shadow depth twins,
   drawn by Vulkan. Contract: tagpu_vk_unit.h.

   TWO INSTANCES: compiled for the game's world and, under TAGPU_SCENE_WIKI, for
   the wiki's stage, each with its own statics; tagpu_scene.h names where the
   wiki's draws its hand-over from and what it may call.

   IT IS NOT A SECOND IMPLEMENTATION OF THE PASS. Everything arrives through
   `tagpu_posedraw_handover` (tagpu_posedraw.h): the vertices are the bake's
   two streams, reached through tagpu_posebake.h's mirrors; the draw ranges are
   the bake's `first`/`count`; the poses are the hand-over's three arenas,
   copied whole; the uniforms are the gather's numbers; the texels are the
   producers' CPU mirrors; and the shaders are tagpu_posedraw.c's and
   tagpu_native.c's GLSL through tools/spirv-gen.py.

   ---- WHAT THIS PASS HAS TO ANSWER, AND WHERE EACH ANSWER IS ----

   1. A PASS THAT BOTH FEEDS AND SAMPLES ANOTHER PASS'S TARGET. This one puts
      casters INTO the cast-shadow map and then samples the finished map in its
      own fragment shader. So it has four hooks rather than two and the seam
      calls three of them at three different points in the frame --
      tagpu_vk_unit.h lists them and the seam repeats the ordering at the call
      sites.

      AND THE CASTER DRAW BINDS A SET OF ITS OWN. A descriptor set may only be
      written during its own slot's `prepare`, which is after the map is drawn;
      at `cast` time this slot's set still names the map's image from the
      PREVIOUS frame -- the same image, because the views are per slot -- and
      that image is, at that moment, the render target being written. So `cast`
      binds a second, smaller set holding the two vertex-stage buffers and no
      image at all, and the question does not arise. Two layouts, two sets per
      slot, one pipeline each.

   2. PER-UNIT UNIFORMS, WHICH IS WHAT A UNIT PASS IS. Every draw a Vulkan
      command buffer records is submitted together, so nothing can be
      re-uploaded between two draws. Each unit therefore gets its own block
      in the slot's SMALL buffer, bound by a dynamic offset; every unit's
      pose shares one STORAGE buffer, and the unit's block carries its three
      base indices into it. That is the whole of the per-unit cost and it is
      the pass's memory story:

        the POSE buffer   the hand-over's `rows`, `flags` and `vis` copied
                          whole, in tagpu_posebake.h's layout, so a unit costs
                          what its model has: 48 bytes a piece plus two word
                          runs padded to a vec4 -- 2 016 bytes for stock's
                          worst, 36 pieces -- and after them the
                          effects models' runs, 32 bytes each
                          (tagpu_fxmodel.h). Its
                          size is checked every frame against the device's
                          `maxStorageBufferRange`, which the spec puts at
                          128 MB or more.
        the SMALL buffer  first what every unit of the frame shares, one
                          block a draw kind and stage (VP_*, FP_*), written
                          once a frame; then ONE block a unit, the `Unit`
                          both stages declare (tagpu_glsl.h), which every
                          draw of that unit binds -- its body, its hard
                          shadow, its wire, its cast -- and after every
                          unit's an effects model's, the same block. 112
                          bytes at a device-accepted offset: 128 a unit and a
                          model at the reference device's 64-byte alignment.

      Both grow to the frame's own size and are given back the moment a frame
      hands nothing over -- §2.28's rule. AT THE DESIGN POINT, 15 001 units
      (TAGPU_PK_DESIGN_SLOTS) all posed and on screen at stock's worst model,
      that is 30.2 MB of pose and 1.9 MB of blocks per frame slot, times the
      slot count in address space. Only a frame that large pays it.

   3. PER-TYPE VERTEX BUFFERS, AND A SERIAL RATHER THAN A POINTER. Every unit
      draws out of its TYPE's two baked streams, so this keeps one
      Vulkan buffer per baked stream and uploads it once. The table is keyed on
      tagpu_posebake.h's SERIAL, which is monotonic and never reused, because
      the bake's cache slots ARE reused -- key on the slot or on the entry
      pointer and a re-baked slot hands the new model the old model's vertices.
      A replaced or evicted buffer goes on the slot-bitmask retire the terrain
      pass established (§2.30): its last bit clears under its own slot's fence,
      so `pending == 0` means "no submitted command buffer names it and no
      future one will" by construction rather than by a timer.

   4. NO Y FLIP ON EITHER. The caster draws into the depth map, which is
      sampled and not presented, and its viewport is the shadow pass's own. The
      body writes `gl_Position.y = p.y/uGame.y*2 - 1` on the engine's
      screen-space y, which grows DOWNWARD, so clip +1 is the BOTTOM of the game
      frame. Nothing downstream turns the frame over -- the passes draw into
      the world target or the swapchain image, and neither is flipped after
      (tagpu_vk_world.h, ORIENTATION) -- so a negative viewport height would
      present the world upside down. The viewport is positive and clip -1 lands
      on row 0, the game's top row. The capture takes TAGPU_ABSHOT_TOPDOWN.
      VK_KHR_maintenance1 is needed only for a negative height, so this pass
      does not require it.

   5. THE CLASSIC HARD SHADOW, AND WHY IT IS TWO PIPELINES. The body range is
      not the only one drawn here: a third record stage,
      before the bodies, draws the Classic SILHOUETTE (the body range again,
      shifted) and the structure SLANT (the bake's own slant range) out of
      `TAGPU_PDUREC.shKind`. Both are one 50% blend PER PIXEL rather than per
      surface, which needs a stencil mask and therefore two pipelines and a
      stencil plane in the target -- `build_shadow_pipelines` is the whole
      argument. Nothing about the shadow is DECIDED here: the engine's option
      word, the unit-type bits and the Classic++ `shadows=` key are engine and
      lever state, and this file may read neither (see the last paragraph).

   ---- WHAT IT DOES NOT DO ----

   THE NANOFRAME WIRE IS ITS OWN VERTEX STAGE AND A SIXTH AND SEVENTH BLOCK.
   tagpu_posedraw.c's WVS reads the bake's WIRE range out of the unit's own
   streams, one edge an instance, poses both ends as VS poses a vertex, places
   them on the line grid by tagpu_line.h's rule, drops the edges of a face
   wound against the screen, and draws a band that the fragment stage cuts to
   0x4C0820's rows walked on the game grid, each pixel a whole ss x ss block,
   one game pixel wide at any `ss`; the
   unit's own whole model hides its back lines through the stencil
   (`build_nano_pipelines`). The CPU does one draw a nanoframe, as for its body; it
   places the ends itself only for the A/B frame's line list (`wire_ref`). Drawn
   after every body with uNanoOn 0 (the outline carries its own colour and
   must not be re-classified by the recolour it is drawn beside), uWaterMode 0,
   uAlpha 1, uCast (0, 0, 1). It needs no device feature, so no device draws
   it thinner or not at all.


   THE HARD SHADOW DOES NOT CHECK THAT THERE IS GROUND UNDER IT, which only
   shows under a partial arm. The blend is `ONE / ONE_MINUS_SRC_ALPHA` with
   `depthTest LESS` against a target cleared to 1.0, so it passes wherever the
   depth buffer is still clear -- and with `native.on` armed and `terr.on` not,
   that is everywhere the terrain would have been, leaving half-alpha
   silhouettes hanging over the clear colour. Under the play defaults the
   terrain always draws, so this is a bench artefact rather than a player's
   bug, and it is left as one deliberately: the alternative is a depth or
   stencil dependency between two passes that are otherwise independent, which
   costs more than it buys for a configuration that exists only to measure.

   AND NO PASS HERE DRAWS THE SOFT SHADOW. `tagpu_vk_shadow.c`'s map has no
   producer, so `uShadowOn` is 0 on every frame and
   the cast-shadow half of this file's fragment stage is unreachable; the pair
   above is what `shadows=` means today.

   CLASSIC++'s RESTORED ATLAS IS DRAWN: a frame whose hand-over reports
   `uRestored` 1 is DRAWN, through the twin's own colours at binding 41. It
   reaches this lane as the producer's frame LIST, which the restorer below
   paints into `s_arImg` here on the device. Until a restore has painted
   anything the frame draws the base atlas, and that is not latched for the
   session. MEASURED against the OpenGL renderer this pass replaced, on the
   fixture this pass's A/B uses: 0 px with the cast-shadow map off, 1 px with
   it on -- and that 1 px is the shadow PCF's
   (gpu-status §2.37).

   THERE ARE NO REPLACEMENT MESHES: glTF replacement models are disabled and
   out of scope, and nothing refuses this pass on their account.

   THE NATIVE 3DO STREAM HAS NO UNIT VERTICES. tagpu_native.c builds no
   vertices for an ordinary unit -- `nv` is 0 for the whole of its unit loop --
   so every unit body and every unit's hard-shadow silhouette comes from the
   posed hand-over this pass draws (no posed unit casts into the cast-shadow
   map: tagpu_posedraw.h).

   IT KNOWS NOTHING ABOUT A WINDOW. Everything arrives in TAGPU_VKPASS.
   A PASS READS NO ENGINE STATE: every value comes from the gather's
   hand-over, so this file is not on thread-split.allow and must never be. */

#include "tagpu_scene.h"            /* first: the wiki instance's names and sizes */
#include "tagpu_vk_pass.h"
#include "tagpu_vk_restore.h"   /* this lane restores the twin itself */
#include "tagpu_vk_stage.h"     /* the bounded upload of the base atlas */
#include "tagpu_vk_fog.h"       /* the slot's fog image, binding 43 */
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "tagpu_vk_unit.h"
#include "tagpu_vk_shadow.h"
#include "tagpu_vk_scaffold.h"
#include "tagpu_vk_fx.h"      /* tagpu_vk_fx_models_ok: the effects models' gate */
#include "tagpu_posedraw.h"
#include "tagpu_posebake.h"
#include "tagpu_line.h"     /* the wire's anchor on the line grid, and the A/B's line list */
#include "tagpu_packet.h"    /* tagpu_grow_stress, and nothing else of it */
#include "tagpu_classicpp.h" /* aniso=: the knob the producer publishes too */
#include "tagpu_gaf.h"       /* tagpu_gaf_rects_due */
#include "tagpu_pal.h"       /* tagpu_pal_expand */
#include "tagpu_fxmodel.h"   /* TAGPU_FXM_RUN_MAX, the runs' budget */
#include "tagpu_glsl.h"      /* `Unit`'s layout and TAGPU_GLSL_PASS_* */
#include "spirv/tagpu_posedraw.spv.h"
#include "spirv/tagpu_native.spv.h"

/* the two std140 blocks, at the sizes the generated SPIR-V headers print for
   them. The pose is a storage buffer sized per frame, so it has no size here. */
/* The three blocks, at the sizes and std140 offsets the generated headers print
   (`Unit`'s are tagpu_glsl.h's table, which the compiled modules were decoded
   against). */
#define VPASS_SZ 112                       /* tagpu_posedraw::VS  _Globals    */
#define FPASS_SZ 240                       /* tagpu_native::FS    _Globals    */
#define FPASS_GRID 208                     /* ...its `uGrid`, the line test's */
#define FPASS_HIDER 228                    /* ...its `uHideR`, the height test's */
#define UNIT_SZ  128                       /* both stages' `Unit`             */
/* WHAT A FRAME SHARES, ONE BLOCK A DRAW KIND. A draw binds the kind's block of
   each stage and the unit's own, so nothing a unit carries is written twice
   and nothing a frame carries is written a unit.
     vertex    the body's (every body, ghost, effects model and wire), the hard
               shadow's (uPass), the cast's (the light's matrix and uDepthPass),
               a nanoframe's whole model's (uPass MASK)
     fragment  the body's, the hard shadow's, the wire's and the whole model's
               (uPass), and an effects model's, which receives no shadow
               (uShadowOn 0) */
enum { VP_BODY = 0, VP_SHADOW, VP_CAST, VP_MASK, VP_HOLE, VP_N };
enum { FP_BODY = 0, FP_SHADOW, FP_WIRE, FP_FX, FP_MASK, FP_ABOVE, FP_N };

/* the two vertex bindings, which are the bake's two streams */
#define GEOM_STRIDE (TAGPU_PB_GEOMST * 4)  /* 56 */
#define MAT_STRIDE  (TAGPU_PB_MATST * 4)   /* 52 */

/* THIS FRAME'S uFogSize: the source the slot's fog image holds
   (tagpu_vk_fog_size), set by `upload_draw` before any fragment block is
   filled, so every block of the frame carries the size of the image its set
   names. Render thread only. */
static int s_fogW, s_fogH;

/* per-type vertex buffers: one per bake entry the bake can hold, so this
   table is never the binding limit on a frame the bake could serve, and
   recycling from the bake's two keeps (`vb_slot` has the rule) */
#define VB_MAX  (TAGPU_PB_MAXGEOM + TAGPU_PB_MAXMAT)
#define VB_KEEP (TAGPU_PB_KEEPGEOM + TAGPU_PB_KEEPMAT)

/* ---- the entry points ----------------------------------------------------
   Resolved from the seam's `gdpa`/`gipa`, never linked, and this pass's own:
   the presentation table and a pass's barely overlap (tagpu_vk_pass.h). */
#define IFNS(X) \
    X(vkGetPhysicalDeviceMemoryProperties) X(vkGetPhysicalDeviceProperties)

#define DFNS(X) \
    X(vkCreateShaderModule) X(vkDestroyShaderModule) \
    X(vkCreateDescriptorSetLayout) X(vkDestroyDescriptorSetLayout) \
    X(vkCreatePipelineLayout) X(vkDestroyPipelineLayout) \
    X(vkCreateGraphicsPipelines) X(vkDestroyPipeline) \
    X(vkCreateDescriptorPool) X(vkDestroyDescriptorPool) \
    X(vkAllocateDescriptorSets) X(vkUpdateDescriptorSets) \
    X(vkCreateBuffer) X(vkDestroyBuffer) X(vkGetBufferMemoryRequirements) \
    X(vkBindBufferMemory) \
    X(vkCreateImage) X(vkDestroyImage) X(vkGetImageMemoryRequirements) \
    X(vkBindImageMemory) X(vkCreateImageView) X(vkDestroyImageView) \
    X(vkCreateSampler) X(vkDestroySampler) \
    X(vkAllocateMemory) X(vkFreeMemory) X(vkMapMemory) X(vkUnmapMemory) \
    X(vkCmdBindPipeline) X(vkCmdBindVertexBuffers) X(vkCmdBindDescriptorSets) \
    X(vkCmdDraw) X(vkCmdSetViewport) X(vkCmdSetScissor) \
    X(vkCmdCopyBuffer) X(vkCmdCopyBufferToImage) X(vkCmdPipelineBarrier) \
    X(vkCmdClearColorImage) X(vkCmdClearDepthStencilImage)

#define DECL(n) static PFN_##n n;
IFNS(DECL)
DFNS(DECL)
#undef DECL

enum { ST_UNBUILT = 0, ST_READY = 1, ST_REFUSED = 2 };

static int s_state;
static int s_downOwed;                     /* a teardown the seam still owes us */
static int s_drawThis;                     /* `prepare` left a draw for `record` */
static int s_abFrame;
static int s_saidRestored, s_saidNoMirror, s_saidShadow, s_saidOther;
static int s_saidNoHand;                /* ...and the hand-over's own stand-down */
static int s_saidShort, s_saidCmp;      /* a latch each: one message each */
static int s_saidFxShort, s_saidFxRoom;
static int s_saidFog, s_saidScaf, s_saidVbFull;
static int s_saidRgbImg;                /* the restored twin's image was refused */
static int s_saidAniso;                 /* ...and its filter could not be matched */

static VkDescriptorSetLayout s_dslMain, s_dslCast;
static VkPipelineLayout      s_ploMain, s_ploCast;
static VkPipeline            s_pipeBody, s_pipeGhost, s_pipeFx, s_pipeCast;
/* the nanoframe wire: WVS's bands over the bake's WIRE pairs, into the body's
   depth. VK_NULL_HANDLE = refused, and then no wire is drawn */
static VkPipeline            s_pipeWire;
/* THE CLASSIC HARD SHADOW'S PAIR, and it is a pair because one blend per
   silhouette PIXEL is not one blend per surface the model has there. See
   `build_shadow_pipelines`. */
static VkPipeline            s_pipeShMark, s_pipeShDraw;
static int                   s_shOk;       /* the pair built, stencil and all */
/* A NANOFRAME'S STENCIL DRAWS (`build_nano_pipelines`): the hole its whole
   model punches in its slant, set, marked around and cleared -- and its
   wire, marked into the depth, hidden by its whole model, then drawn -- and
   its body, drawn only where nothing erased above the band covers it. Each
   group is built whole or not at all; `s_holeOk`, `s_hideOk` and `s_frontOk`
   say which. */
static VkPipeline            s_pipeHoleSet, s_pipeHoleClr, s_pipeShMarkHole;
static VkPipeline            s_pipeWireMark, s_pipeWireHide, s_pipeWireDraw;
static VkPipeline            s_pipeAboveSet, s_pipeFrontBody, s_pipeAboveClr;
static int                   s_holeOk, s_hideOk, s_frontOk;
static VkRenderPass          s_castRp;     /* what s_pipeCast was built against */
static VkDescriptorPool      s_dpool;
static VkSampler             s_samp, s_sampCmp, s_sampTwin;
/* what `s_sampTwin` asked for and what the device allowed, kept apart on
   purpose: the agreement test compares the two CONFIGURATIONS --
   `s_twinAnisoWant` against the producer's published knob -- and deliberately
   does NOT catch a device that cannot offer the feature, because standing
   down for that draws no unit at all on a machine that can do nothing about
   it. */
static float                 s_twinAniso;      /* what the device applied   */
static float                 s_twinAnisoWant;  /* what the knob asked for   */
static int                   s_cmpLinear;  /* the compare sampler is the twin's */
static VkDeviceSize          s_ualign;

/* ---- THE SHARED UNIT ATLAS. One image for every slot, as the feature pass's:
   2048 x 2048 RGBA8 is 16 MB, and per-slot it would be 64 MB of device-local in
   a 32-bit address space whose largest free block is the number this phase
   spends its budget measuring. `s_atDim` is its side. ---- */
static int            s_atDim;
/* THE BASE ATLAS, binding 46: every texel its index's colour through the
   hand-over's palette and alpha 0 at its frame's key (tagpu_pal_expand). Both
   presets draw it wherever the twin has not been painted, and it is the
   restorer's source -- so `s_bRows`, the rows it holds, is what `restore_want`
   bounds a frame by, and the difference between those rows and "uploaded at
   least once" is a whole shelf of black art. A move of the engine's table (its
   arrival) re-sends the whole used page; a paint only the tiles the atlas's
   dirty map says it wrote (tagpu_vk_feat.c `base_upload`). */
static VkImage        s_bImg;
static VkDeviceMemory s_bMem;
static VkImageView    s_bView;
static int            s_bHave, s_bRows;
static unsigned       s_bSerial, s_bPal;
/* CLASSIC++'s RESTORED TWIN, RGBA8.

   IT IS THE ATLAS'S FULL SQUARE, `dim x dim`, AND NOT THE ROWS A PRODUCER
   HAS COVERED. That is not a memory decision, it is the only extent that can
   be right: the UVs the vertex stream carries are normalised against the whole
   atlas (`tagpu_gaf.c`: `u0 = x / a->dim`, `v0 = y / a->dim`), and there is
   no scale uniform between them. An image of `dim x rows` makes `v = 1.0` mean
   row `rows` instead of row `dim`, so every restored texel is sampled from the
   wrong place -- by a factor of `dim / rows`, which on a half-filled shelf is
   two. An A/B cannot see a `dim x rows` image on a fixture where the restorer
   has painted nothing, because the branch then only ever reads alpha 0.
   tagpu_vk_feat.c and tagpu_vk_fx.c build the full square too.

   BUILT ONCE AND NEVER RESIZED, which is the second half of the same decision.
   An extent that never moves means `kill_image` is never called on it in the
   middle of a frame -- and this file's own `refuse:` label says why that
   matters: the seam waited on fence[slot] ALONE, so every OTHER slot's submit
   is still executing against this shared image. A rebuild on a high-water
   mark would come routinely, during play.

   It is built LAZILY -- on the first frame that carries a restore list
   rather than beside the base atlas as the feature pass does -- so a session
   with Classic++ off never pays the 16 MB. Lazy is safe here precisely because
   the extent does not depend on the frame that triggers it.

   NOTHING IS UPLOADED INTO IT. The restorer below is the only thing that
   writes this image, and it writes it with `vkCmdDraw`, not with a copy. */
static VkImage        s_arImg;
static VkDeviceMemory s_arMem;
static VkImageView    s_arView;
static int            s_arDim, s_arMips;
/* THE TWIN'S PER-LEVEL VIEWS, made only
   when this lane restores for itself. `s_arLvl[L]` names level L alone, and the
   restorer takes them in pairs -- level L as the attachment, level L-1 as the
   source -- which is what makes a reduction with no copy sound: the source view
   CANNOT reach the level being written. `s_arView` above still names the whole
   chain and is what the pass samples. */
static VkImageView    s_arLvl[TAGPU_VK_MAXMIP + 1];
static int            s_arLvlN;
/* THE RESTORE THIS LANE RUNS FOR ITSELF, from the frame LIST the producer
   publishes. The cursor into that list is `s_rjTaken`; the
   generation is the only thing a cursor cannot survive, so `s_rjGen` is
   compared and a move restarts from 0. `s_rjPal` is the engine palette serial
   the job was built with, and a move of it is a new job too --
   tagpu_vk_feat.c's `s_rjPal`. `s_rjChain` records that the twin's mip
   levels are reduced here too -- without it the twin has one defined level and
   a trilinear fetch reads the rest as whatever the driver left, which is why a
   chainless job is not a picture this pass may draw. */
static TAGPU_VKRJOB*  s_rjob;
static unsigned       s_rjGen, s_rjPal;
static int            s_rjTaken, s_rjPainted, s_rjTried, s_rjChain;
static unsigned       s_rjEpoch;           /* the restorer epoch s_rjTried was set in */
static VkImageView    s_rjSrcView, s_rjDstView;
static int            s_arHave;

/* the 1x1 stand-ins a descriptor names when there is nothing real for it: the
   scaffold on a frame with no overlay, and the depth map on a frame with none.
   A descriptor must be VALID whether or not the shader samples it. */
static VkImage        s_dumImg, s_dumDepth;
static VkDeviceMemory s_dumMem, s_dumDepthMem;
static VkImageView    s_dumView, s_dumDepthView;
static int            s_dumReady;

/* ---- the per-type vertex buffers ---------------------------------------- */
typedef struct {
    unsigned       serial;                 /* 0 = free; never reused           */
    VkBuffer       buf;
    VkDeviceMemory mem;
    VkDeviceSize   size;
    unsigned       lastFrame;
    /* the bake's entry this buffer is the stream of, and which table it is in: a key the
       bake checks against the serial (tagpu_posebake.h), never followed here */
    const void*    ent;
    int            mat;
} VBENT;
static VBENT s_vb[VB_MAX];
/* THE LOOKUP IS A HASH ON THE SERIAL: `vb_find` runs four times a unit a
   frame, so a scan is O(units x table). Chains hold index + 1, so 0 ends one
   and a zeroed table is empty. Beside it the free slots below the high-water
   mark `s_vbTop` and the live count the keep is tested on. */
#ifndef VB_HBITS                     /* the wiki's instance sets its own (tagpu_scene.h) */
#define VB_HBITS 16
#endif
#define VB_HSIZE (1u << VB_HBITS)
typedef char vb_chain_fits[(VB_MAX < 0xFFFF) ? 1 : -1];
static unsigned short s_vbHead[VB_HSIZE], s_vbNext[VB_MAX], s_vbFree[VB_MAX];
static int            s_vbTop, s_nvbFree, s_vbLive;

/* buffers waiting for every slot to turn over once before they are
   destroyed. A heap array that grows: a buffer stays here for as many frames
   as there are slots, so the most it can hold is the slot count times the
   buffers a frame can evict, and a fixed size below that would refuse an
   eviction. Nothing points into it, so a move is safe. */
typedef struct {
    VkBuffer       buf;
    VkDeviceMemory mem;
    unsigned       pending;                /* bit per slot still to turn over  */
} VBRET;
static VBRET*   s_ret;
static unsigned s_nret, s_retCap;

/* THE TABLE'S DEVICE ALLOCATIONS ARE BOUNDED, LIVE AND RETIRING TOGETHER. Each buffer is one
   allocation and a device counts them (`maxMemoryAllocationCount`, 4 096 at the
   specification's floor); an evicted buffer stays allocated until every slot has turned
   over, so a keep alone bounds nothing on a frame that brings in new streams with the table
   at its keep. The device's count is shared out, and each share is held where it is spent:

     VB_OTHERS      everything that is neither table. An allowance, not a bound: MEASURED, at
                    most 276 allocations a game, vertex buffers included, over the test
                    games whose `gpumem:` line the instances keep.
     VB_WIKI_SHARE  the wiki's copy of this pass, whose table is its stage's bound and never
                    less (asserted below).
     the rest       the game's table.

   `s_vbAlloc` is this copy's share and `vb_slot` makes no buffer past it. THE GAME'S COPY
   NEVER MEETS THAT REFUSAL, BY AN ORDERING WITH THE BAKE: a buffer is only ever made from a
   stream the bake owes, the bake owes no more streams than the room last said (`room_say`,
   tagpu_posebake_room), and the room is said again after every change to either count
   before the bake next runs. So a view that would pass the share is short of its newest
   types, where it was a refused allocation and the lane coming down. The wiki's bake keeps
   its streams and owes nothing, so its copy meets the refusal itself: a frame that would
   pass its share draws no unit until the retire has turned over.

   `s_vbKeep` IS THE KEEP THE SHARE AFFORDS: VB_KEEP, or the share less VB_RETIRING where
   that is smaller, so the buffers retiring have their room and an eviction always buys
   some. THE TABLE COMES BACK TO IT EVERY FRAME (`upload_draw`, after the frame's buffers
   are stamped): a view that names more buffers than the keep grows the table to the share,
   and nothing else would shrink it again -- an eviction is otherwise made by a new buffer,
   and at the share there is no room for one. A VIEW THAT NEEDS MORE THAN THE SHARE CHURNS,
   as any cache smaller than its working set does: MEASURED with the share forced to 1 500,
   a keep of 1 244, on a view that settles at 2 250 buffers (scenarios/zombie-kingdom-13k,
   the whole map in view): the table stands at 1 244, 19 778 entries baked and 18 534
   dropped in three and a half minutes, 344 banded frames, and no pass refused.

   A device that allows VB_UNCOUNTED allocations bounds neither table. */
#define VB_OTHERS      384u
#define VB_WIKI_SHARE 1024u
#define VB_UNCOUNTED 131072u
#if TAGPU_PB_KEEPSTREAMS
#define VB_RETIRING ((unsigned)(VB_WIKI_SHARE - VB_MAX))
typedef char vb_wiki_share_holds_its_table[(VB_MAX + 64 <= (int)VB_WIKI_SHARE) ? 1 : -1];
#else
#define VB_RETIRING 256u
/* at the specification's floor the game's share is 2 688 and its keep 2 432, over the 2 250
   buffers the widest view measured settles at (tagpu_posebake.h, the keeps) */
typedef char vb_floor_keep_covers_the_measured_view
    [(4096u - VB_OTHERS - VB_WIKI_SHARE - VB_RETIRING >= 2250u) ? 1 : -1];
#endif
typedef char vb_uncounted_holds_both[((unsigned)VB_MAX + VB_WIKI_SHARE + VB_OTHERS <= VB_UNCOUNTED) ? 1 : -1];
static unsigned s_vbAlloc, s_vbKeep;

/* ---- one of these per frame slot, and every field of it is ours for the
   duration of the hooks we are handed that slot on. ---- */
typedef struct {
    VkBuffer        ubuf;                  /* the three small blocks a unit    */
    VkDeviceMemory  umem;
    unsigned char*  umap;
    VkDeviceSize    ucap;

    VkBuffer        pbuf;                  /* the frame's poses, a storage buffer */
    VkDeviceMemory  pmem;
    unsigned char*  pmap;
    VkDeviceSize    pcap;

    TAGPU_VKSTAGE   vstage;                /* this frame's vertex uploads, when they
                                              fit it (`s_band` when they do not) */

    TAGPU_VKSTAGE   stage;                 /* the base atlas's, when one is due */

    VkImage         pal, shk;
    VkDeviceMemory  palMem, shkMem;
    VkImageView     palView, shkView;
    VkBuffer        smallStage;
    VkDeviceMemory  smallMem;
    unsigned char*  smallMap;

    VkDescriptorSet dsMain, dsCast;
    int             built;
} SLOT;
static SLOT s_slot[TAGPU_VK_SLOTS];

/* ONE STAGING BUFFER CARRIES THE TWO SMALL UPLOADS: the palette (256 x 1
   RGBA8) and the face-shade multiplier with the shade table under it (32 x 257
   R32F, tagpu_render3do.h `tagpu_r3d_shade_k`), two copy regions at two
   offsets, made with the slot's fixed half. Both offsets are a multiple of 4
   and of their image's texel block size, which is what vkCmdCopyBufferToImage
   requires of a bufferOffset. The fog image is the slot's in tagpu_vk_fog.c,
   shared with every world pass. */
#define SMALL_PALOFF 0                           /* 256 x 1  RGBA8            */
#define SMALL_SHKOFF (256 * 4)                   /* 32 x 257 R32F             */
#define SMALL_SHKBYTES (TAGPU_R3D_SHK_W * TAGPU_R3D_SHK_H * 4)
#define SMALL_FIXED  (SMALL_SHKOFF + SMALL_SHKBYTES)

/* this frame's draw list, filled by `upload` and read by `cast` and `record` */
typedef struct {
    VkBuffer geom, mat;
    uint32_t first, count;
    /* its `Unit` block's first byte in the slot's uniform buffer, which the
       block writer fills and every stage binds from -- one number for both, so
       the two cannot name different blocks -- and its record in the hand-over */
    uint32_t uoff;
    uint32_t rec;
    int      casts;
    int      ghost;                        /* depth writes OFF, and drawn last */
    int      fx;                           /* an effects model: its own stage  */
    /* the Classic hard shadow this unit casts, and the range it draws --
       TAGPU_PDSH_* and the `first`/`count` the hand-over already resolved */
    int      shKind;
    uint32_t shFirst, shCount;
    /* the nanoframe wire: the WIRE range's first vertex in the unit's streams
       and its edge count -- 0 = none -- and the anchor on the line grid,
       whole pixels and the fraction (`wire_anchor`) */
    uint32_t wireFirst, wireCount;
    int      wireKi[2];
    float    wireKf[2];
    int      nano;                         /* the hand-over's `nanoOn`         */
} DRAW;
static DRAW*    s_draw;
static unsigned s_drawCap, s_ndraw, s_ncast;
static int      s_scissorOn, s_vpL, s_vpT, s_vw, s_vh;
static float    s_gw, s_gh;            /* the game frame those four are in */
static int      s_ss = 1;              /* the ss the wire's ends were placed at */
static int      s_shadowOn;            /* the hand-over's `shadowOn`         */
/* this frame's packed pose, in bytes: the range both sets bind, and so what
   the shader's `uPose.length()` answers */
static VkDeviceSize s_poseBytes;
/* the device's `maxStorageBufferRange`, read in `build` */
static VkDeviceSize s_ssboMax;
static unsigned     s_nwire;            /* nanoframe wires recorded this frame */
/* effects models in this frame's draw list, and what `prepare` told the
   effects pass about them (tagpu_vk_unit_fx_count) */
static unsigned     s_nfx;
static unsigned     s_fxFrame = 0xFFFFFFFFu;
static int          s_fxWill = -1;
/* THE LAST HAND-OVER WAS NOT DRAWN, for a reason of the units' and not of
   the models' own (tagpu_vk_unit_fx_ready). Set the moment a hand-over with a
   record is taken and cleared only by `prepare` drawing it, so every
   stand-down, skip and gate of `upload` and `prepare` leaves it set without
   naming it; cleared as well by a frame with nothing to draw -- no hand-over,
   an empty one, or models alone that the pass dropped -- which is not a
   stand-down. */
static int          s_fxHold;
/* THE MODELS' SHARE A SLOT WOULD NOT GROW BY: its blocks, its runs and its
   draws, latched when the models' growth fails (`upload_draw`). While it is
   owed, `tagpu_vk_unit_fx_ready` answers no, so the frame it failed on is the
   only one that loses its effects and the frames after it take back only
   their model records. Every frame that draws units grows its own slot by the
   same share (`s_fxShortOk`, a bit a slot, cleared when a slot is given back
   or its growth fails), and once every slot holds it the models are asked for
   again -- no slot left that the share has not been allocated in. A view of
   models alone draws no unit, so there the models stay out until one is in
   view. */
static VkDeviceSize s_fxShortU, s_fxShortP;
static unsigned     s_fxShortN, s_fxShortOk;
static int          s_fxShort;
/* shadow casters recorded this frame, so the pass can REPORT having painted a
   structure slant rather than let the producer predict it (tagpu_posedraw.h) */
static unsigned     s_nsil, s_nslant;

static void plog(const TAGPU_VKPASS* d, const char* fmt, ...)
{
    char b[320];
    va_list ap;
    if (!d->log) return;
    va_start(ap, fmt);
    _vsnprintf(b, sizeof b - 1, fmt, ap);
    va_end(ap);
    b[sizeof b - 1] = 0;
    d->log(b);
}

static VkDeviceSize align_up(VkDeviceSize v, VkDeviceSize a)
{
    return a ? ((v + a - 1) / a) * a : v;
}

/* WHERE A FRAME'S SHARED BLOCKS ARE in the slot's uniform buffer: the vertex
   stage's VP_N from byte 0, the fragment stage's FP_N after them, every block
   at the device's alignment, and the units' blocks from `pass_bytes` on. They
   are the alignment applied to three sizes, read at `build` and fixed for the
   pass's life, so the writer and the three draw hooks compute them from the
   one place. */
static VkDeviceSize vp_off(int k) { return align_up(VPASS_SZ, s_ualign) * (VkDeviceSize)k; }
static VkDeviceSize fp_off(int k)
{
    return vp_off(VP_N) + align_up(FPASS_SZ, s_ualign) * (VkDeviceSize)k;
}
static VkDeviceSize pass_bytes(void) { return fp_off(FP_N); }

static int mem_type(const TAGPU_VKPASS* d, uint32_t bits, VkMemoryPropertyFlags want)
{
    VkPhysicalDeviceMemoryProperties mp;
    uint32_t i;
    vkGetPhysicalDeviceMemoryProperties(d->pd, &mp);
    for (i = 0; i < mp.memoryTypeCount; i++)
        if ((bits & (1u << i)) &&
            (mp.memoryTypes[i].propertyFlags & want) == want) return (int)i;
    return -1;
}

/* The allocation that last came back refused, for the refusal's log line: which call, what it
   answered and how large the request was. A refused frame is the lane coming down, and "the
   device would not" reads the same for a full device, a full address space and a full heap. */
static struct { const char* call; long answer; unsigned long long bytes; } s_short;

static void short_note(const char* call, long answer, unsigned long long bytes)
{
    s_short.call = call; s_short.answer = answer; s_short.bytes = bytes;
}

static int mk_buffer(const TAGPU_VKPASS* d, VkDeviceSize size, VkBufferUsageFlags use,
                     VkMemoryPropertyFlags props, VkBuffer* buf, VkDeviceMemory* mem,
                     unsigned char** map)
{
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    VkMemoryRequirements mr;
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    VkResult r;
    int mt;
    void* p = NULL;
    bi.size = size ? size : 1;
    bi.usage = use;
    bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if ((r = vkCreateBuffer(d->dev, &bi, NULL, buf)) != VK_SUCCESS) {
        short_note("vkCreateBuffer", (long)r, bi.size);
        return 0;
    }
    vkGetBufferMemoryRequirements(d->dev, *buf, &mr);
    mt = mem_type(d, mr.memoryTypeBits, props);
    if (mt < 0) {
        short_note("no memory type", 0, bi.size);
        vkDestroyBuffer(d->dev, *buf, NULL); *buf = VK_NULL_HANDLE; return 0;
    }
    ai.allocationSize = mr.size;
    ai.memoryTypeIndex = (uint32_t)mt;
    if ((r = vkAllocateMemory(d->dev, &ai, NULL, mem)) != VK_SUCCESS) {
        short_note("vkAllocateMemory", (long)r, mr.size);
        vkDestroyBuffer(d->dev, *buf, NULL); *buf = VK_NULL_HANDLE; return 0;
    }
    if ((r = vkBindBufferMemory(d->dev, *buf, *mem, 0)) != VK_SUCCESS) {
        short_note("vkBindBufferMemory", (long)r, mr.size);
        vkFreeMemory(d->dev, *mem, NULL); vkDestroyBuffer(d->dev, *buf, NULL);
        *buf = VK_NULL_HANDLE; *mem = VK_NULL_HANDLE; return 0;
    }
    if (map) {
        if ((r = vkMapMemory(d->dev, *mem, 0, VK_WHOLE_SIZE, 0, &p)) != VK_SUCCESS) {
            short_note("vkMapMemory", (long)r, mr.size);
            vkFreeMemory(d->dev, *mem, NULL); vkDestroyBuffer(d->dev, *buf, NULL);
            *buf = VK_NULL_HANDLE; *mem = VK_NULL_HANDLE; return 0;
        }
        *map = (unsigned char*)p;
    }
    return 1;
}

static void kill_buffer(const TAGPU_VKPASS* d, VkBuffer* buf, VkDeviceMemory* mem,
                        unsigned char** map)
{
    if (map && *map) { vkUnmapMemory(d->dev, *mem); *map = NULL; }
    if (*buf) { vkDestroyBuffer(d->dev, *buf, NULL); *buf = VK_NULL_HANDLE; }
    if (*mem) { vkFreeMemory(d->dev, *mem, NULL); *mem = VK_NULL_HANDLE; }
}

/* `mips` is the number of MIP LEVELS, not the top level index: 1 is an image
   with level 0 alone, which is what every caller but the Classic++ restored
   twin wants. The twin is mipped because the atlas is laid out for a chain
   (tagpu_gaf.h `mip`) and it is sampled trilinearly: a single level is a
   different picture wherever a unit is minified, which at ordinary zoom is
   everywhere. */
static int mk_image(const TAGPU_VKPASS* d, int w, int h, int mips, VkFormat fmt,
                    VkImageUsageFlags use, VkImageAspectFlags aspect,
                    VkImage* img, VkDeviceMemory* mem, VkImageView* view)
{
    VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
    VkMemoryRequirements mr;
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    int mt;
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = fmt;
    ii.extent.width = (uint32_t)w; ii.extent.height = (uint32_t)h; ii.extent.depth = 1;
    ii.mipLevels = (uint32_t)(mips > 0 ? mips : 1); ii.arrayLayers = 1;
    ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = use;
    ii.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    /* ON FAILURE, ALL THREE OUT-PARAMS ARE NULL, from every exit: a guarantee
       that is a property of the CALLER is the kind that a new call site does
       not inherit. */
    if (vkCreateImage(d->dev, &ii, NULL, img) != VK_SUCCESS) {
        *img = VK_NULL_HANDLE; *mem = VK_NULL_HANDLE; *view = VK_NULL_HANDLE;
        return 0;
    }
    vkGetImageMemoryRequirements(d->dev, *img, &mr);
    mt = mem_type(d, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (mt < 0) {
        vkDestroyImage(d->dev, *img, NULL);
        *img = VK_NULL_HANDLE; *mem = VK_NULL_HANDLE; *view = VK_NULL_HANDLE;
        return 0;
    }
    ai.allocationSize = mr.size;
    ai.memoryTypeIndex = (uint32_t)mt;
    if (vkAllocateMemory(d->dev, &ai, NULL, mem) != VK_SUCCESS) {
        vkDestroyImage(d->dev, *img, NULL);
        *img = VK_NULL_HANDLE; *mem = VK_NULL_HANDLE; *view = VK_NULL_HANDLE;
        return 0;
    }
    if (vkBindImageMemory(d->dev, *img, *mem, 0) != VK_SUCCESS) goto bad;
    vi.image = *img;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = fmt;
    vi.subresourceRange.aspectMask = aspect;
    vi.subresourceRange.levelCount = (uint32_t)(mips > 0 ? mips : 1);
    vi.subresourceRange.layerCount = 1;
    if (vkCreateImageView(d->dev, &vi, NULL, view) != VK_SUCCESS) goto bad;
    return 1;
bad:
    vkFreeMemory(d->dev, *mem, NULL); vkDestroyImage(d->dev, *img, NULL);
    /* AND THE VIEW. vkCreateImageView's out-param is undefined on failure,
       every caller's `kill_image` destroys `*view` on the strength of it being
       non-NULL, and three of the EIGHT call sites here hand it an out-param
       that has held a live handle earlier in the session. Nulling it here
       covers all eight. */
    *img = VK_NULL_HANDLE; *mem = VK_NULL_HANDLE; *view = VK_NULL_HANDLE;
    return 0;
}

static void kill_image(const TAGPU_VKPASS* d, VkImage* img, VkDeviceMemory* mem,
                       VkImageView* view)
{
    if (*view) { vkDestroyImageView(d->dev, *view, NULL); *view = VK_NULL_HANDLE; }
    if (*img)  { vkDestroyImage(d->dev, *img, NULL);  *img = VK_NULL_HANDLE; }
    if (*mem)  { vkFreeMemory(d->dev, *mem, NULL);    *mem = VK_NULL_HANDLE; }
}

static VkShaderModule mk_module(const TAGPU_VKPASS* d, const uint32_t* w, size_t words)
{
    VkShaderModuleCreateInfo ci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
    VkShaderModule m = VK_NULL_HANDLE;
    ci.codeSize = words * 4;
    ci.pCode = w;
    if (vkCreateShaderModule(d->dev, &ci, NULL, &m) != VK_SUCCESS) return VK_NULL_HANDLE;
    return m;
}

static int resolve(const TAGPU_VKPASS* d)
{
#define GETI(n) n = (PFN_##n)d->gipa(d->inst, #n); if (!n) return 0;
#define GETD(n) n = (PFN_##n)d->gdpa(d->dev,  #n); if (!n) return 0;
    IFNS(GETI)
    DFNS(GETD)
#undef GETI
#undef GETD
    return 1;
}

/* ---- barriers ----------------------------------------------------------- */
static void img_barrier(VkCommandBuffer cb, VkImage img, VkImageAspectFlags aspect,
                        uint32_t levels, VkImageLayout from, VkImageLayout to,
                        VkPipelineStageFlags srcStage, VkAccessFlags srcAcc,
                        VkPipelineStageFlags dstStage, VkAccessFlags dstAcc)
{
    VkImageMemoryBarrier b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
    b.oldLayout = from; b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = img;
    b.subresourceRange.aspectMask = aspect;
    b.subresourceRange.levelCount = levels ? levels : 1;
    b.subresourceRange.layerCount = 1;
    b.srcAccessMask = srcAcc; b.dstAccessMask = dstAcc;
    vkCmdPipelineBarrier(cb, srcStage, dstStage, 0, 0, NULL, 0, NULL, 1, &b);
}

static void copy_rect(VkCommandBuffer cb, VkBuffer src, VkDeviceSize srcOff,
                      VkImage dst, int level, int w, int h)
{
    VkBufferImageCopy rg;
    memset(&rg, 0, sizeof rg);
    rg.bufferOffset = srcOff;
    rg.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    rg.imageSubresource.mipLevel = (uint32_t)level;
    rg.imageSubresource.layerCount = 1;
    rg.imageExtent.width = (uint32_t)w;
    rg.imageExtent.height = (uint32_t)h;
    rg.imageExtent.depth = 1;
    vkCmdCopyBufferToImage(cb, src, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &rg);
}

/* ---- the per-type buffer table ------------------------------------------ */
/* THE RETIRE'S ACCOUNTING, FIRST AND UNCONDITIONALLY in `upload` -- the
   terrain pass's rule and the reason it is that rule: every path below can
   return early, and the path that returns early is exactly the path that must
   still clear this slot's bit, or the retire stalls for ever. */
static void ret_slot_done(const TAGPU_VKPASS* d, uint32_t slot)
{
    unsigned i = 0;
    while (i < s_nret) {
        s_ret[i].pending &= ~(1u << slot);
        if (s_ret[i].pending == 0) {
            kill_buffer(d, &s_ret[i].buf, &s_ret[i].mem, NULL);
            s_ret[i] = s_ret[--s_nret];
        } else {
            i++;
        }
    }
}

/* Hand a buffer to the retire, or -- if the list cannot grow -- say so. A
   refusal is not a reason to destroy it here: this is the middle of a frame
   and other slots' submitted command buffers may still name it. */
static int ret_push(const TAGPU_VKPASS* d, VkBuffer buf, VkDeviceMemory mem)
{
    if (s_nret == s_retCap) {
        unsigned cap = s_retCap ? s_retCap * 2u : 64u;
        VBRET* r = (VBRET*)realloc(s_ret, (size_t)cap * sizeof *r);
        if (!r) return 0;
        s_ret = r; s_retCap = cap;
    }
    s_ret[s_nret].buf = buf; s_ret[s_nret].mem = mem;
    /* EVERY SLOT, not only the live ones: `d->slots` can only shrink at a
       swapchain rebuild, which goes through vkDeviceWaitIdle anyway, and a bit
       for a slot that never comes round again would hold the buffer for ever.
       So the mask is exactly the slots the seam drives. */
    s_ret[s_nret].pending = (d->slots >= 32) ? 0xFFFFFFFFu
                                             : ((1u << d->slots) - 1u);
    s_nret++;
    return 1;
}

static unsigned vb_bucket(unsigned serial)
{
    return (serial * 0x9E3779B9u) >> (32 - VB_HBITS);
}

static VBENT* vb_find(unsigned serial)
{
    unsigned k;
    if (!serial) return NULL;
    for (k = s_vbHead[vb_bucket(serial)]; k; k = s_vbNext[k - 1])
        if (s_vb[k - 1].serial == serial) return &s_vb[k - 1];
    return NULL;
}

/* THE SERIALS A FRAME'S STAGING PRE-PASS HAS COUNTED. A type's stream is staged once however
   many of its units the frame carries: `upload_draw` links the entry at the type's first unit,
   stamped with the frame so `vb_slot` cannot evict it, and every later unit of the type finds
   it. Counting the miss at every unit instead reserves the type's vertices once a unit: a
   frame that brings a whole map of units into view with none of their types uploaded -- a full
   zoom-out, and every frame after the lane comes back up -- asked for over 1 GB of staging,
   MEASURED on a 9 400-unit frame, which no 32-bit process maps.

   An open-addressed set, emptied by moving the generation on. It takes VB_HSIZE / 2 serials,
   so a probe always ends at a free cell; one past that is counted at each of its units, which
   reserves too much and never too little. */
static unsigned       s_missSerial[VB_HSIZE];
static unsigned short s_missGen[VB_HSIZE];
static unsigned short s_missNow;
static unsigned       s_missCount;

static void miss_begin(void)
{
    if (++s_missNow == 0) { memset(s_missGen, 0, sizeof s_missGen); s_missNow = 1; }
    s_missCount = 0;
}

/* 1 the first time this pre-pass asks about the serial, 0 every time after */
static int miss_first(unsigned serial)
{
    unsigned k = vb_bucket(serial);
    for (;;) {
        if (s_missGen[k] != s_missNow) {
            if (s_missCount >= VB_HSIZE / 2) return 1;
            s_missGen[k] = s_missNow; s_missSerial[k] = serial; s_missCount++;
            return 1;
        }
        if (s_missSerial[k] == serial) return 0;
        k = (k + 1) & (VB_HSIZE - 1);
    }
}

/* a new entry, once its buffer exists and its serial is set */
static void vb_link(VBENT* e)
{
    const int k = (int)(e - s_vb);
    const unsigned b = vb_bucket(e->serial);
    s_vbNext[k] = s_vbHead[b];
    s_vbHead[b] = (unsigned short)(k + 1);
    s_vbLive++;
}

static void room_say(void)
{
    const unsigned held = (unsigned)s_vbLive + s_nret;
    tagpu_posebake_room(held < s_vbAlloc ? s_vbAlloc - held : 0u);
}

/* an entry back to the free slots: a live one leaves its chain first; one
   `vb_slot` handed out and whose buffer was never made has no chain to leave */
static void vb_release(VBENT* e)
{
    const int k = (int)(e - s_vb);
    if (e->serial) {
        unsigned short* at = &s_vbHead[vb_bucket(e->serial)];
        while (*at && *at != (unsigned short)(k + 1)) at = &s_vbNext[*at - 1];
        if (*at) *at = s_vbNext[k];
        s_vbNext[k] = 0;
        s_vbLive--;
    }
    memset(e, 0, sizeof *e);
    s_vbFree[s_nvbFree++] = (unsigned short)k;
}

/* The least recently drawn entry no record of `frame` names goes to the retire. 0 when there
   is none, or the retire cannot take it. */
static int vb_evict(const TAGPU_VKPASS* d, unsigned frame)
{
    int i, worst = -1;
    for (i = 0; i < s_vbTop; i++)
        if (s_vb[i].serial && s_vb[i].lastFrame != frame &&
            (worst < 0 || s_vb[i].lastFrame < s_vb[worst].lastFrame)) worst = i;
    if (worst < 0 || !ret_push(d, s_vb[worst].buf, s_vb[worst].mem)) return 0;
    /* THE BAKE'S ENTRY GOES WITH THE BUFFER (tagpu_posebake.h, A STREAM IS HELD UNTIL IT IS
       SENT): where its stream was freed when this buffer took it, an entry left behind would
       answer a later frame with a serial nothing holds. Dropped here, that frame bakes it
       again and this table takes the new stream. A bake that keeps its streams drops
       nothing, and the stream is sent again. */
    if (s_vb[worst].mat)
        tagpu_posebake_mat_lost((const TAGPU_PBMAT*)s_vb[worst].ent, s_vb[worst].serial);
    else
        tagpu_posebake_geom_lost((const TAGPU_PBGEOM*)s_vb[worst].ent, s_vb[worst].serial);
    vb_release(&s_vb[worst]);
    return 1;
}

/* THE SLOT A NEW BUFFER TAKES, on tagpu_posebake.h's rule and for its reason:
   never an entry this frame has drawn -- the frame in hand has already
   recorded draws naming it, and `upload_draw` stamps every buffer the frame's
   records name before the first is made -- and at the keep the least recently
   drawn of the rest is evicted first. A unit record names two serials and the bake hands a
   frame at most TAGPU_PB_FRAMEMAX of each, which is what the table holds, so a
   table with every slot live has one this frame has not drawn. An eviction
   also needs the retire to take the buffer; when it cannot, the table grows
   instead, so the retire never bounds what a frame can draw. Nothing drops the
   table at a level change: the last level's buffers are the least recently
   drawn, so they are the first recycled. The NULL is this copy's share of the
   device's allocations spent (`s_vbAlloc`), or the table full with the retire
   unable to grow: host memory, not the frame. */
static VBENT* vb_slot(const TAGPU_VKPASS* d, unsigned frame)
{
    if ((unsigned)s_vbLive + s_nret >= s_vbAlloc) return NULL;
    if ((unsigned)s_vbLive >= s_vbKeep || (!s_nvbFree && s_vbTop >= VB_MAX)) vb_evict(d, frame);
    if (s_nvbFree) return &s_vb[s_vbFree[--s_nvbFree]];
    if (s_vbTop < VB_MAX) return &s_vb[s_vbTop++];
    return NULL;
}

/* ---- the slot ----------------------------------------------------------- */
static void slot_free_sized(const TAGPU_VKPASS* d, SLOT* s)
{
    kill_buffer(d, &s->ubuf, &s->umem, &s->umap);
    kill_buffer(d, &s->pbuf, &s->pmem, &s->pmap);
    tagpu_vk_stage_drop(d, &s->vstage);
    tagpu_vk_stage_drop(d, &s->stage);
    s->ucap = s->pcap = 0;
    /* the models' share went with the buffers (`s_fxShort`) */
    s_fxShortOk &= ~(1u << (unsigned)(s - s_slot));
}

static void slot_free(const TAGPU_VKPASS* d, SLOT* s)
{
    slot_free_sized(d, s);
    kill_image(d, &s->pal, &s->palMem, &s->palView);
    kill_image(d, &s->shk, &s->shkMem, &s->shkView);
    kill_buffer(d, &s->smallStage, &s->smallMem, &s->smallMap);
    s->built = 0;
}

/* the two fixed-size images and the staging buffer that feeds both */
static int slot_build(const TAGPU_VKPASS* d, SLOT* s)
{
    if (s->built) return 1;
    if (!mk_image(d, 256, 1, 1, VK_FORMAT_R8G8B8A8_UNORM,
                  VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                  VK_IMAGE_ASPECT_COLOR_BIT, &s->pal, &s->palMem, &s->palView))
        return 0;
    /* R32_SFLOAT: a multiplier above 1 with no quantisation, and a sampled
       format every Vulkan device must support */
    if (!mk_image(d, TAGPU_R3D_SHK_W, TAGPU_R3D_SHK_H, 1, VK_FORMAT_R32_SFLOAT,
                  VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                  VK_IMAGE_ASPECT_COLOR_BIT, &s->shk, &s->shkMem, &s->shkView))
        return 0;
    if (!mk_buffer(d, (VkDeviceSize)SMALL_FIXED, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                   VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                   &s->smallStage, &s->smallMem, &s->smallMap))
        return 0;
    s->built = 1;
    return 1;
}

/* One of the slot's sized buffers grown to `need`. `keep` holds the buffer it
   has until the larger one exists and gives it back only then, so a failure
   leaves the slot as it was; without it the old one goes first, which is the
   smaller address-space footprint. */
static int slot_grow(const TAGPU_VKPASS* d, VkBuffer* buf, VkDeviceMemory* mem,
                     unsigned char** map, VkDeviceSize* cap, VkDeviceSize need,
                     VkBufferUsageFlags use, int keep)
{
    VkBuffer nb = VK_NULL_HANDLE;
    VkDeviceMemory nm = VK_NULL_HANDLE;
    unsigned char* nmap = NULL;
    if (*cap >= need) return 1;
    if (!keep) { kill_buffer(d, buf, mem, map); *cap = 0; }
    if (!mk_buffer(d, need, use,
                   VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                   &nb, &nm, &nmap)) return 0;
    kill_buffer(d, buf, mem, map);
    *buf = nb; *mem = nm; *map = nmap; *cap = need;
    return 1;
}

/* Grow the slot's uniform and pose buffers to what this frame needs. They are
   grown, never shrunk within a session of drawing, and given back whole the
   first frame the pass is handed nothing -- §2.28's rule. `keep` is
   `slot_grow`'s: the growth the effects models ask for keeps what the units
   already hold (`upload_draw`). Replacing a buffer here is safe because the
   seam waited on fence[slot] and nothing recorded this frame names it yet. */
static int slot_sized(const TAGPU_VKPASS* d, SLOT* s,
                      VkDeviceSize ubytes, VkDeviceSize pbytes, int keep)
{
    return slot_grow(d, &s->ubuf, &s->umem, &s->umap, &s->ucap, ubytes,
                     VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, keep) &&
           slot_grow(d, &s->pbuf, &s->pmem, &s->pmap, &s->pcap, pbytes,
                     VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, keep);
}

/* A FRAME'S NEW VERTEX STREAMS GO UP ONE OF TWO WAYS, by size (tagpu_vk_stage.h).

   WITHIN TAGPU_VK_STAGE_CAP they are copied into the slot's own staging and the copies ride
   this frame's command buffer: nothing waits. That buffer lives until the slot's next frame,
   so it is one a slot, and it is small for that reason.

   PAST IT they go in bands through `s_band`, ONE buffer for the pass: each band is submitted
   and waited on, so when the last has gone nothing submitted reads the buffer and it is
   given back before the frame goes on. The pass holds it only for the length of that wait,
   whatever the slot count. Its cap is a preference -- `tagpu_vk_stage_begin_to` halves a
   refused map down to VSTAGE_FLOOR, and a band of that size still carries every stream, cut
   across bands -- so a process short of address space sends the same bytes more slowly.

   WHAT A BANDED FRAME COSTS, MEASURED on scenarios/zombie-kingdom-13k: a frame of 46 to 63
   streams, 16 to 20 MB, waited 124 to 206 ms, most of it the frames in flight -- 793 streams
   and 117.5 MB sent as one frame waited 234 ms. The bake hands a frame no more than
   TAGPU_PB_OWEMAX and one stream of what it has not sent, so a first sight of many types
   is several such frames; a live battle with the whole map in view then banded 31 to 51
   frames in two minutes, as animated faces reached frames not yet baked. */
static TAGPU_VKSTAGE s_band;
#define VBAND_CAP    ((VkDeviceSize)16 << 20)
#define VSTAGE_FLOOR ((VkDeviceSize)64 << 10)

/* ---- build -------------------------------------------------------------- */
static int build_samplers(const TAGPU_VKPASS* d)
{
    VkSamplerCreateInfo si = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    /* NEAREST AND CLAMP_TO_EDGE for every texture this shader looks up by an
       exact texel -- the base atlas, the palette, the face-shade multipliers,
       the scaffold and the fog source. The base atlas is the engine's own
       texels in colour, and a filtered fetch would blend a texel with its
       neighbour and with the key's alpha 0.
       THE RESTORED TWIN IS THE EXCEPTION AND GETS ITS OWN SAMPLER BELOW: it
       is filtered by design. */
    si.magFilter = VK_FILTER_NEAREST;
    si.minFilter = VK_FILTER_NEAREST;
    si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    si.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    si.addressModeV = si.addressModeU;
    si.addressModeW = si.addressModeU;
    si.maxLod = 0.25f;
    si.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    if (vkCreateSampler(d->dev, &si, NULL, &s_samp) != VK_SUCCESS) return 0;

    /* THE COMPARE SAMPLER IS THE SHADOW MAP'S -- LESS_OR_EQUAL -- and it is
       LINEAR: the bilinear filtering is half of what makes the penumbra
       smooth. Linear
       filtering of a DEPTH format is a feature bit, so it is asked of the
       format the shadow pass actually chose rather than assumed -- and a device
       that will not offer it keeps a NEAREST sampler and stands the pass down
       on a frame that would really sample the map. The reasoning, and the VUID
       this is deliberately stricter than, is tagpu_vk_terr.c's. */
    {
        int linear = 0;
        VkFormat mapfmt = tagpu_vk_shadow_format(d, &linear);
        s_cmpLinear = linear && mapfmt != VK_FORMAT_UNDEFINED;
    }
    si.magFilter = s_cmpLinear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    si.minFilter = si.magFilter;
    si.compareEnable = VK_TRUE;
    si.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    if (vkCreateSampler(d->dev, &si, NULL, &s_sampCmp) != VK_SUCCESS) return 0;

    /* THE CLASSIC++ RESTORED TWIN'S SAMPLER. That image is the only one here
       holding true colour instead of palette indices, so it is sampled with
       LINEAR magnification, LINEAR mipmapped minification over its own chain
       (tagpu_gaf.h `mip`), anisotropy at the `aniso=` ratio where the device
       offers it, and CLAMP_TO_EDGE.

       MEASURED WHAT NEAREST COSTS, against the OpenGL renderer this pass
       replaced: 2 126 of 2 132 unit pixels differing at
       1024x768 and 1 523 of 1 528 at 640x480 -- the same ~99.7 %, the same
       worst channel 155, the same first pixel -- which is the signature of a
       MAGNIFICATION filter and not of a mip level, because it does not move
       with the sampling rate.

       THE LOD IS NOT CLAMPED HERE, AND THAT IS DELIBERATE. The bound is the
       IMAGE's own level count, which is exactly the levels this lane's
       restorer reduces, and Vulkan clamps sampling to it. Putting the same
       number in the sampler as well would be two places to keep in step for no
       gain -- and the wrong one of the two would be silent.

       ANISOTROPY IS ASKED FOR AT THE TWIN'S OWN RATIO, and what this sampler
       actually got is remembered SEPARATELY from what was asked for. `prepare`
       compares the producer's published knob against `s_twinAnisoWant`, the
       value read here -- not against `s_twinAniso`, the value the device
       allowed. The difference matters: a device without `samplerAnisotropy`
       clamps the applied value to 0.0f, and a test against that would stand
       every frame down on such a machine. */
    si.compareEnable = VK_FALSE;
    si.magFilter = VK_FILTER_LINEAR;
    si.minFilter = VK_FILTER_LINEAR;
    si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    si.minLod = 0.0f;
    si.maxLod = VK_LOD_CLAMP_NONE;
    {
        /* THE SAME KNOB THE PRODUCER PUBLISHES (`aniso=`, tagpu_classicpp.h;
           tagpu_gaf.h `rgbAniso`), so the two ends cannot be configured apart
           by accident. It is read ONCE,
           here, because a sampler cannot be rebuilt mid-frame for the reason
           the shared images cannot -- every other slot's submit still names it.
           A knob changed mid-session therefore makes the two disagree, and that
           is caught rather than ignored: the hand-over carries the knob the
           producer read, and `prepare` stands the frame down when it is not
           the one read here. */
        float want = tagpu_classicpp_light()->aniso;
        s_twinAniso = 0.0f;
        /* THE KNOB AS READ, KEPT SEPARATELY FROM WHAT THE DEVICE ALLOWED.
           `s_twinAniso` below is the applied value and is 0.0f
           wherever the extension is absent or the device's ceiling is lower;
           `s_twinAnisoWant` is what the configuration asked for. The producer
           publishes the same knob, so the agreement test compares the two
           CONFIGURATIONS and stands a frame down only when they have been
           edited apart -- never because a machine lacks a feature, which it
           can do nothing about and for which standing down means drawing no
           unit at all. */
        s_twinAnisoWant = want;
        if (want > 1.0f && d->anisook && d->maxAniso >= want) {
            si.anisotropyEnable = VK_TRUE;
            si.maxAnisotropy = want;
            s_twinAniso = want;
        }
    }
    if (vkCreateSampler(d->dev, &si, NULL, &s_sampTwin) != VK_SUCCESS) return 0;
    return 1;
}

static int build_layouts(const TAGPU_VKPASS* d)
{
    VkDescriptorSetLayoutBinding b[13];
    VkDescriptorSetLayoutCreateInfo dli = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    VkPipelineLayoutCreateInfo pli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    int n = 0, i;

    memset(b, 0, sizeof b);
    /* the body's: the vertex stage's shared block, the pose and `Unit`; the
       fragment stage's shared block and `Unit` again, at the binding that stage
       gives it; and the eight samplers inc/spirv/tagpu_native.spv.h names for
       tagpu_native::FS. The pose is NOT dynamic: every unit binds the whole
       buffer and reaches its own slice through the base indices in its block.
       THE FOUR DYNAMIC OFFSETS A BIND PASSES ARE IN THIS ORDER, the bindings'
       own: 0, 2, 32, 33 -- and the cast's two are the first two. */
    b[n].binding = 0;  b[n].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    b[n].descriptorCount = 1; b[n].stageFlags = VK_SHADER_STAGE_VERTEX_BIT; n++;
    b[n].binding = 1;  b[n].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    b[n].descriptorCount = 1; b[n].stageFlags = VK_SHADER_STAGE_VERTEX_BIT; n++;
    b[n].binding = 2;  b[n].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    b[n].descriptorCount = 1; b[n].stageFlags = VK_SHADER_STAGE_VERTEX_BIT; n++;
    b[n].binding = 32; b[n].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    b[n].descriptorCount = 1; b[n].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT; n++;
    b[n].binding = 33; b[n].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    b[n].descriptorCount = 1; b[n].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT; n++;
    for (i = 40; i <= 47; i++) {
        b[n].binding = (uint32_t)i;
        b[n].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        b[n].descriptorCount = 1;
        b[n].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        n++;
    }
    dli.bindingCount = (uint32_t)n; dli.pBindings = b;
    if (vkCreateDescriptorSetLayout(d->dev, &dli, NULL, &s_dslMain) != VK_SUCCESS) return 0;
    pli.setLayoutCount = 1; pli.pSetLayouts = &s_dslMain;
    if (vkCreatePipelineLayout(d->dev, &pli, NULL, &s_ploMain) != VK_SUCCESS) return 0;

    /* THE CASTER'S NAMES NO IMAGE AT ALL -- the file header says why. Its
       fragment stage is tagpu_posedraw::DFS, which is `void main(){}`: the
       vertex stage's three bindings, which are the first three above. */
    dli.bindingCount = 3;
    if (vkCreateDescriptorSetLayout(d->dev, &dli, NULL, &s_dslCast) != VK_SUCCESS) return 0;
    pli.pSetLayouts = &s_dslCast;
    if (vkCreatePipelineLayout(d->dev, &pli, NULL, &s_ploCast) != VK_SUCCESS) return 0;
    return 1;
}

/* The two vertex bindings, which are the bake's two streams (GEOM_STRIDE,
   MAT_STRIDE), and the thirteen attributes at the locations the shaders declare
   (tagpu_posebake.h spells both streams' floats). Locations 10-12 are the
   geometry stream's twelve SNORM16 corner normals, four to an attribute. */
#define NATTR 13
static void vertex_layout(VkVertexInputBindingDescription* vb,
                          VkVertexInputAttributeDescription* va,
                          VkPipelineVertexInputStateCreateInfo* vi)
{
    memset(vb, 0, sizeof vb[0] * 2);
    vb[0].binding = 0; vb[0].stride = GEOM_STRIDE; vb[0].inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    vb[1].binding = 1; vb[1].stride = MAT_STRIDE;  vb[1].inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    memset(va, 0, sizeof va[0] * NATTR);
    va[0].location = 0; va[0].binding = 0; va[0].format = VK_FORMAT_R32G32B32_SFLOAT; va[0].offset = 0;
    va[1].location = 1; va[1].binding = 0; va[1].format = VK_FORMAT_R32G32B32_SFLOAT; va[1].offset = 12;
    va[2].location = 2; va[2].binding = 0; va[2].format = VK_FORMAT_R32_SFLOAT;       va[2].offset = 24;
    va[3].location = 3; va[3].binding = 0; va[3].format = VK_FORMAT_R32_SFLOAT;       va[3].offset = 28;
    va[4].location = 4; va[4].binding = 1; va[4].format = VK_FORMAT_R32G32_SFLOAT;    va[4].offset = 0;
    va[5].location = 5; va[5].binding = 1; va[5].format = VK_FORMAT_R32G32_SFLOAT;    va[5].offset = 8;
    va[6].location = 6; va[6].binding = 1; va[6].format = VK_FORMAT_R32_SFLOAT;       va[6].offset = 16;
    va[7].location = 7; va[7].binding = 1; va[7].format = VK_FORMAT_R32G32_SFLOAT;    va[7].offset = 20;
    va[8].location = 8; va[8].binding = 1; va[8].format = VK_FORMAT_R32G32_SFLOAT;    va[8].offset = 28;
    va[9].location = 9; va[9].binding = 1; va[9].format = VK_FORMAT_R32G32B32A32_SFLOAT; va[9].offset = 36;
    va[10].location = 10; va[10].binding = 0; va[10].format = VK_FORMAT_R16G16B16A16_SNORM; va[10].offset = 32;
    va[11].location = 11; va[11].binding = 0; va[11].format = VK_FORMAT_R16G16B16A16_SNORM; va[11].offset = 40;
    va[12].location = 12; va[12].binding = 0; va[12].format = VK_FORMAT_R16G16B16A16_SNORM; va[12].offset = 48;
    vi->sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vi->pNext = NULL; vi->flags = 0;
    vi->vertexBindingDescriptionCount = 2;   vi->pVertexBindingDescriptions = vb;
    vi->vertexAttributeDescriptionCount = NATTR; vi->pVertexAttributeDescriptions = va;
}

/* THE WIRE'S INPUT: the geometry stream at INSTANCE rate, two vertices a
   step, so one instance is one of the bake's WIRE pairs -- both ends' rest
   position and piece, at the offsets vertex_layout reads them from (0, 24),
   and the face's vector area out of the first end's normal slots (12).
   `record_stage` binds the stream from the WIRE range's first vertex. */
#define NWATTR 5
static void wire_layout(VkVertexInputBindingDescription* vb,
                        VkVertexInputAttributeDescription* va,
                        VkPipelineVertexInputStateCreateInfo* vi)
{
    memset(vb, 0, sizeof vb[0]);
    vb[0].binding = 0; vb[0].stride = 2 * GEOM_STRIDE; vb[0].inputRate = VK_VERTEX_INPUT_RATE_INSTANCE;
    memset(va, 0, sizeof va[0] * NWATTR);
    va[0].location = 0; va[0].binding = 0; va[0].format = VK_FORMAT_R32G32B32_SFLOAT; va[0].offset = 0;
    va[1].location = 1; va[1].binding = 0; va[1].format = VK_FORMAT_R32_SFLOAT; va[1].offset = 24;
    va[2].location = 2; va[2].binding = 0; va[2].format = VK_FORMAT_R32G32B32_SFLOAT; va[2].offset = GEOM_STRIDE;
    va[3].location = 3; va[3].binding = 0; va[3].format = VK_FORMAT_R32_SFLOAT; va[3].offset = GEOM_STRIDE + 24;
    va[4].location = 4; va[4].binding = 0; va[4].format = VK_FORMAT_R32G32B32_SFLOAT; va[4].offset = 12;
    vi->sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vi->pNext = NULL; vi->flags = 0;
    vi->vertexBindingDescriptionCount = 1;   vi->pVertexBindingDescriptions = vb;
    vi->vertexAttributeDescriptionCount = NWATTR; vi->pVertexAttributeDescriptions = va;
}

static int build_body_pipeline(const TAGPU_VKPASS* d)
{
    VkPipelineShaderStageCreateInfo st[2];
    VkVertexInputBindingDescription vb[2];
    VkVertexInputAttributeDescription va[NATTR];
    VkPipelineVertexInputStateCreateInfo vi;
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    VkPipelineViewportStateCreateInfo vp = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    VkPipelineDepthStencilStateCreateInfo ds;
    VkPipelineColorBlendAttachmentState cba;
    VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dy = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    VkGraphicsPipelineCreateInfo gp = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    VkShaderModule vs = VK_NULL_HANDLE, fs = VK_NULL_HANDLE;
    int ok = 0;

    vs = mk_module(d, tagpu_spv_tagpu_posedraw_VS,
                   sizeof tagpu_spv_tagpu_posedraw_VS / 4);
    fs = mk_module(d, tagpu_spv_tagpu_native_FS,
                   sizeof tagpu_spv_tagpu_native_FS / 4);
    if (!vs || !fs) goto done;

    memset(st, 0, sizeof st);
    st[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    st[0].stage = VK_SHADER_STAGE_VERTEX_BIT;   st[0].module = vs; st[0].pName = "main";
    st[1] = st[0];
    st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT; st[1].module = fs;

    vertex_layout(vb, va, &vi);
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    vp.viewportCount = 1; vp.scissorCount = 1;

    rs.polygonMode = VK_POLYGON_MODE_FILL;
    /* BACK FACES CULLED, because the engine paints none. Every rasteriser the
       unit bakes use (0x4C8760 and 0x4C1000 in 0x459830, 0x4C8BB0 and
       0x4C0C70 in 0x459C70) walks a face's left edge chain BACKWARDS from its
       top vertex and its right chain forwards, and fills a row only when
       xr - xl > 0 (0x4C8B6F, 0x4C12E2, 0x4C9078, 0x4C0FBC): a face whose
       vertices, in index order, do not run clockwise on the engine's y-down
       screen paints nothing. DISASSEMBLED. Modellers relied on it: 209 of the
       608 stock models close a surface with two faces over the same vertices,
       wound apart and textured apart -- ARMCV's doors are grey plating one
       way and machinery the other -- and with both drawn the depth tie
       decides which side shows.

       CLOCKWISE, because nothing between the engine's screen and ours
       reverses a winding: the bake emits each face's fan in index order, as
       0x459830 copies it (0x459AD5), the vertex stage projects to the
       engine's own screen position, and this pass's viewport keeps the
       engine's y growing downward (`record_stage`, "NO Y FLIP") -- and a
       negative Vulkan area is a clockwise face on a y-down framebuffer. */
    rs.cullMode = VK_CULL_MODE_BACK_BIT;
    rs.frontFace = VK_FRONT_FACE_CLOCKWISE;
    rs.lineWidth = 1.0f;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    memset(&ds, 0, sizeof ds);
    ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    /* depth tested LESS and WRITTEN for the bodies */
    ds.depthTestEnable = VK_TRUE;
    ds.depthWriteEnable = VK_TRUE;
    ds.depthCompareOp = VK_COMPARE_OP_LESS;
    ds.maxDepthBounds = 1.0f;

    /* ONE / ONE_MINUS_SRC_ALPHA on both factor pairs: the target is
       premultiplied. */
    memset(&cba, 0, sizeof cba);
    cba.blendEnable = VK_TRUE;
    cba.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
    cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    cba.colorBlendOp = VK_BLEND_OP_ADD;
    cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    cba.alphaBlendOp = VK_BLEND_OP_ADD;
    cba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                         VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    cb.attachmentCount = 1; cb.pAttachments = &cba;

    dy.dynamicStateCount = 2; dy.pDynamicStates = dyn;

    gp.stageCount = 2; gp.pStages = st;
    gp.pVertexInputState = &vi;
    gp.pInputAssemblyState = &ia;
    gp.pViewportState = &vp;
    gp.pRasterizationState = &rs;
    gp.pMultisampleState = &ms;
    gp.pDepthStencilState = &ds;
    gp.pColorBlendState = &cb;
    gp.pDynamicState = &dy;
    gp.layout = s_ploMain;
    gp.renderPass = d->rp;
    gp.subpass = 0;
    ok = vkCreateGraphicsPipelines(d->dev, VK_NULL_HANDLE, 1, &gp, NULL,
                                   &s_pipeBody) == VK_SUCCESS;
    /* NOTHING BUILT BELOW CULLS. The ghost, the effects models and the wire
       share this create-info with the body, and each has its own reason. */
    rs.cullMode = VK_CULL_MODE_NONE;
    /* THE GHOST PIPELINE, AND IT DIFFERS IN TWO BITS. Build ghosts are drawn
       with depth WRITES off -- so ghosts blend with each other (the usual case
       is the cursor ghost standing on a queued ghost's own site) while units
       drawn earlier still occlude them, because the depth TEST stays on. And
       they are NOT CULLED: the engine draws no ghost, and its look is every
       face blended at `uAlpha`, back faces included, so a closed hull reads
       about 0.64 opaque at 0.40 -- culling alone would lighten every ghost to
       0.40. Same shaders, same blend, same layout. */
    if (ok) {
        ds.depthWriteEnable = VK_FALSE;
        ok = vkCreateGraphicsPipelines(d->dev, VK_NULL_HANDLE, 1, &gp, NULL,
                                       &s_pipeGhost) == VK_SUCCESS;
        ds.depthWriteEnable = VK_TRUE;
    }
    /* THE EFFECTS MODELS' PIPELINE: tagpu_posedraw.c's `FXVS` with this
       fragment stage, and it differs in three things.

       NO VERTEX INPUT. A run is read out of the pose buffer by its vertex
       index (`pose_fx`), so there is nothing to bind.

       NO CULL. The runs are the pixels the engine's rasterisers painted, and
       those already decided which faces paint: on a face wound the other way
       round the two edge chains cross and every span comes out empty
       (tagpu_fxmodel.c). A run is a rectangle, and its winding says nothing.

       LESS_OR_EQUAL, WRITTEN. A model's runs all carry its one key, so each
       ties with the ones drawn before it and a later run wins -- the engine's
       own painting order, face by face; the key sits above every ground row
       and above the models before it in the sequence, so the test still keeps
       the model under what the engine draws later.

       NOT A REASON TO REFUSE THE PASS, as the wire is not: without it the
       units draw, `tagpu_vk_unit_fx_ready` answers 0, and the native pass
       takes back every record that carries a model while the rest of the
       effects draw. */
    if (ok) {
        VkShaderModule fxvs = mk_module(d, tagpu_spv_tagpu_posedraw_FXVS,
                                        sizeof tagpu_spv_tagpu_posedraw_FXVS / 4);
        VkPipelineVertexInputStateCreateInfo vin;
        memset(&vin, 0, sizeof vin);
        vin.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        s_pipeFx = VK_NULL_HANDLE;
        if (fxvs) {
            st[0].module = fxvs;
            gp.pVertexInputState = &vin;
            ds.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
            if (vkCreateGraphicsPipelines(d->dev, VK_NULL_HANDLE, 1, &gp, NULL,
                                          &s_pipeFx) != VK_SUCCESS)
                s_pipeFx = VK_NULL_HANDLE;
            ds.depthCompareOp = VK_COMPARE_OP_LESS;
            gp.pVertexInputState = &vi;
            st[0].module = vs;
            vkDestroyShaderModule(d->dev, fxvs, NULL);
        }
        if (!s_pipeFx)
            plog(d, "unit: the effects models' pipeline would not build - every "
                    "effect with a model is not drawn, the other effects are");
    }
    /* THE WIRE PIPELINE: tagpu_posedraw.c's `WVS` with this fragment stage,
       fed the bake's WIRE pairs one an instance (`wire_layout`). Triangles,
       six an edge, each a band the fragment stage cuts to 0x4C0820's pixels.
       Depth is the body's own -- tested LESS and WRITTEN -- and the records'
       one-notch-nearer keys (TAGPU_GLSL_WIRE_NEAR) are what let an edge win
       against the surface it traces. NOT CULLED: a band's winding says
       nothing about its face; WVS drops the edges of a face wound against the
       screen itself. This is the wire of a device with no stencil plane,
       which keeps the edges the erased model would hide
       (`build_nano_pipelines` has the one that hides them). NOT A REASON TO
       REFUSE THE PASS: without it a nanoframe keeps its recolour and loses
       only the outline. */
    if (ok) {
        VkShaderModule wvs = mk_module(d, tagpu_spv_tagpu_posedraw_WVS,
                                       sizeof tagpu_spv_tagpu_posedraw_WVS / 4);
        VkVertexInputBindingDescription wvb[1];
        VkVertexInputAttributeDescription wva[NWATTR];
        VkPipelineVertexInputStateCreateInfo vin;
        wire_layout(wvb, wva, &vin);
        s_pipeWire = VK_NULL_HANDLE;
        if (wvs) {
            st[0].module = wvs;
            gp.pVertexInputState = &vin;
            if (vkCreateGraphicsPipelines(d->dev, VK_NULL_HANDLE, 1, &gp, NULL,
                                          &s_pipeWire) != VK_SUCCESS)
                s_pipeWire = VK_NULL_HANDLE;
            gp.pVertexInputState = &vi;
            st[0].module = vs;
            vkDestroyShaderModule(d->dev, wvs, NULL);
        }
    }
done:
    if (vs) vkDestroyShaderModule(d->dev, vs, NULL);
    if (fs) vkDestroyShaderModule(d->dev, fs, NULL);
    return ok;
}

/* ---- THE CLASSIC HARD SHADOW'S TWO PIPELINES ------------------------------
   ONE 50% BLEND PER SILHOUETTE PIXEL, NOT ONE PER SURFACE THE RAY CROSSES, and
   that is why there are two of them rather than one. The engine blackens a copy
   of the unit's COMPOSITE and blits that once (shadows-cloak.md 3), so a pixel
   the model covers twice is still darkened once. We re-use the body's 3-D
   geometry, and without a mask the blend compounds -- from above an aircraft is
   a two-sided shell over its whole area, and a building's slant projection
   overlaps itself wherever two faces land on the same ground. MEASURED
   2026-09-04 on the OpenGL renderer this pass replaced, engine against ours on
   one fixture and camera: the
   engine's shadow is a single sharp mode at 0.44-0.52 of bare ground, ours was
   BIMODAL at 0.25 (two surfaces) and 0.50 (one) with a 0.125 tail for three,
   and four airframes read 0.252-0.255 against the engine's 0.487.

   THE FIX IS A STENCIL MASK. Draw the silhouette into
   the stencil with colour writes off, then blend where the mark is with the op
   that ZEROES it, so a second fragment on that pixel fails EQUAL 1. Both draws
   see the same depth buffer -- depth writes are off for both -- so they cover
   exactly the same fragments and no mark survives the unit that made it. The
   mark is per unit and cleared by that unit's own second draw, so two DIFFERENT
   units' shadows still stack, exactly as the engine's two separate blits do.

   THE STENCIL PLANE IS THE TARGET'S, AND IT IS NOT A GIVEN. `tagpu_vk_world.c`
   clears its depth attachment's stencil to 0 every frame and names the stencil
   aspect in the view; the seam's own attachment does the same. A device with no
   stencil-carrying depth format has neither, and `d->stencilok` is 0 there --
   the pair is not built and the pass draws no hard shadow at all rather than a
   compounded one, which is a stated gap and not a different picture.

   EVERYTHING ELSE IS build_body_pipeline's, deliberately: same modules, same
   vertex layout, same blend, same layout, same render pass. What moves is the
   depth WRITE (off: a shadow must not occlude the body drawn over it), the
   colour mask on the marking half, and the stencil state. */
static int build_shadow_pipelines(const TAGPU_VKPASS* d)
{
    VkPipelineShaderStageCreateInfo st[2];
    VkVertexInputBindingDescription vb[2];
    VkVertexInputAttributeDescription va[NATTR];
    VkPipelineVertexInputStateCreateInfo vi;
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    VkPipelineViewportStateCreateInfo vp = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    VkPipelineDepthStencilStateCreateInfo ds;
    VkStencilOpState so;
    VkPipelineColorBlendAttachmentState cba;
    VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dy = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    VkGraphicsPipelineCreateInfo gp = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    VkShaderModule vs = VK_NULL_HANDLE, fs = VK_NULL_HANDLE;
    int ok = 0;

    if (!d->stencilok) return 0;

    vs = mk_module(d, tagpu_spv_tagpu_posedraw_VS,
                   sizeof tagpu_spv_tagpu_posedraw_VS / 4);
    fs = mk_module(d, tagpu_spv_tagpu_native_FS,
                   sizeof tagpu_spv_tagpu_native_FS / 4);
    if (!vs || !fs) goto done;

    memset(st, 0, sizeof st);
    st[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    st[0].stage = VK_SHADER_STAGE_VERTEX_BIT;   st[0].module = vs; st[0].pName = "main";
    st[1] = st[0];
    st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT; st[1].module = fs;

    vertex_layout(vb, va, &vi);
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    vp.viewportCount = 1; vp.scissorCount = 1;

    rs.polygonMode = VK_POLYGON_MODE_FILL;
    /* THE BODY PIPELINE'S CULL, AND FOR BOTH OF THE ENGINE'S BRANCHES. The
       silhouette is the blackened composite, which holds only the faces the
       body bake painted; the slant is 0x45A610's fill through 0x4C1000, which
       drops the faces that do not run clockwise under ITS projection. The
       vertex stage puts each range on the same y-down framebuffer under its
       own projection, so one rule reproduces both (build_body_pipeline has
       the argument). */
    rs.cullMode = VK_CULL_MODE_BACK_BIT;
    rs.frontFace = VK_FRONT_FACE_CLOCKWISE;
    rs.lineWidth = 1.0f;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    memset(&ds, 0, sizeof ds);
    ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    ds.depthTestEnable = VK_TRUE;
    ds.depthWriteEnable = VK_FALSE;           /* see the block above            */
    ds.depthCompareOp = VK_COMPARE_OP_LESS;
    ds.maxDepthBounds = 1.0f;
    ds.stencilTestEnable = VK_TRUE;
    /* THE MARK AND THE CLEAR SHARE `rs`, so they cull the same faces and still
       cover exactly the same fragments. Both stencil faces carry the same
       ops; only the front one is reached. */
    memset(&so, 0, sizeof so);
    so.failOp = VK_STENCIL_OP_KEEP;
    so.depthFailOp = VK_STENCIL_OP_KEEP;
    so.passOp = VK_STENCIL_OP_REPLACE;        /* mark the pixel with 1          */
    so.compareOp = VK_COMPARE_OP_ALWAYS;      /* whatever it held before        */
    so.compareMask = 0xFF; so.writeMask = 0xFF; so.reference = 1;
    ds.front = so; ds.back = so;

    memset(&cba, 0, sizeof cba);
    cba.blendEnable = VK_TRUE;
    cba.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
    cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    cba.colorBlendOp = VK_BLEND_OP_ADD;
    cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    cba.alphaBlendOp = VK_BLEND_OP_ADD;
    cba.colorWriteMask = 0;                   /* the mark draws no colour       */
    cb.attachmentCount = 1; cb.pAttachments = &cba;

    dy.dynamicStateCount = 2; dy.pDynamicStates = dyn;

    gp.stageCount = 2; gp.pStages = st;
    gp.pVertexInputState = &vi;
    gp.pInputAssemblyState = &ia;
    gp.pViewportState = &vp;
    gp.pRasterizationState = &rs;
    gp.pMultisampleState = &ms;
    gp.pDepthStencilState = &ds;
    gp.pColorBlendState = &cb;
    gp.pDynamicState = &dy;
    gp.layout = s_ploMain;
    gp.renderPass = d->rp;
    gp.subpass = 0;
    ok = vkCreateGraphicsPipelines(d->dev, VK_NULL_HANDLE, 1, &gp, NULL,
                                   &s_pipeShMark) == VK_SUCCESS;
    if (ok) {
        /* the blending half: only where the mark is, and it takes the mark down
           with it -- EQUAL 1, then ZERO on pass, colour writes back on */
        so.passOp = VK_STENCIL_OP_ZERO;
        so.compareOp = VK_COMPARE_OP_EQUAL;
        ds.front = so; ds.back = so;
        cba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                             VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        ok = vkCreateGraphicsPipelines(d->dev, VK_NULL_HANDLE, 1, &gp, NULL,
                                       &s_pipeShDraw) == VK_SUCCESS;
        if (!ok) {
            vkDestroyPipeline(d->dev, s_pipeShMark, NULL);
            s_pipeShMark = VK_NULL_HANDLE;
        }
    }
done:
    if (vs) vkDestroyShaderModule(d->dev, vs, NULL);
    if (fs) vkDestroyShaderModule(d->dev, fs, NULL);
    return ok;
}

/* ---- A NANOFRAME'S STENCIL DRAWS --------------------------------------------
   THE ENGINE DRAWS A NANOFRAME AS ONE SPRITE WITH ITS OWN DEPTH PLANE, and two
   things it does follow from the WHOLE model while the scaffold shows only part
   of it (engine/build-state.md):
     - the slant 0x45A790 punches every non-key pixel of the full composite out
       of the shadow (0x4B9D70), so the ground under the model is never
       shadowed, erased or not;
     - the wire 0x4C0A90 tests each pixel against the depth plane, which holds
       the full model's heights because the recolour 0x458D30 never writes it,
       so an erased face still hides the edges behind it.
   Our depth buffer is the world's, shared, so the erased model cannot be put
   in it (tagpu_native.c, the build-state recolour). These draws carry the
   whole model in the STENCIL instead, per unit, and return every bit they set
   to 0 before the next unit's draws, as the hard shadow's pair does:

     bit 0x02  the hole. The whole model (the fragment stage's MASK: every
               face it paints, its key texels out; the vertex stage's HOLE:
               stood on the shadow's ground line, where the punch lays it)
               sets it, depth untested; the slant's mark passes only where it
               is clear; the model clears it again.
     bit 0x04  the wire. The wire is marked with its depth WRITTEN, the whole
               model (MASK) is drawn against that depth and clears the bit
               where it stands a whole height above, and the wire is drawn
               where the bit survives, taking it down as it goes -- each draw
               keyed on the engine's whole heights (THE HEIGHTS ARE THE
               ENGINE'S WHOLE ONES, below).
     bit 0x08  the body's nearest surface. The engine bakes the whole model
               into the composite first, keeping at each pixel the surface
               whose height byte is highest -- the depth plane IS the height,
               floor(vy) + 0x32, and the bake's spans (0x4C7A20 unlit, one
               copy per texture width, and the lit 0x4C8020) skip a pixel
               only when the plane's byte is above the new one (`cmp dl,al;
               ja`, e.g. 0x4C7B53 and 0x4C8187; DISASSEMBLED), with no key
               test, so a keyed texel takes its pixel too -- and recolours
               that one pixel afterwards (0x458D30): an erased surface takes
               the pixel with it, and what it covered never shows. Ours
               recolours every fragment, so the model's fragments that the
               recolour erases as ABOVE the band (uNanoC.x, stages A to C),
               keyed texels included, set the bit first, depth untested, the
               body is drawn only where it is clear, and the same draw's
               fragments clear it. No depth is needed, by class: an
               erased-above fragment has a height at or over the band's top
               and every kept one lies below it, so the erased one is the
               higher and the engine keeps it; the erased-below ones of
               stages A and B lie under every kept one and cannot cover it.
               Neither draw writes depth, so an erased surface still hides
               nothing that another unit or the effects draw. The body's own
               keyed texels are discarded, as for a finished unit, where the
               engine's bake would keep them over what lies below.

   WHAT THE MARK LEAVES: the depth of every wire pixel it wrote, the hidden
   ones too. A hidden back edge of an erased model therefore stays in the
   depth buffer at its own key + 0.15, and a later draw of the same depth band
   behind it -- another nanoframe's wire, a ghost, an effects model -- loses
   that pixel where the engine, whose erased pixels are transparent, shows
   it. Restoring it needs the depth from before the mark, which the shared
   buffer does not keep.

   THE HEIGHTS ARE THE ENGINE'S WHOLE ONES. The wire's three draws take WFS,
   which writes each fragment's key from a whole height: the model's
   floor(lerp(floor(y))), the byte the depth plane holds, and the wire's the
   same along its segment, half a step up so that a tie is the wire's
   (tagpu_native.c FS, TAGPU_HEIGHT_DEPTH). The model hides a wire pixel where
   it stands a whole height above it, as the plane does.

   A FACE IS LOWERED BY ITS SLOPE ACROSS THE ROW before it may hide an edge
   (`uHideR`, written per frame in `record_stage`). The engine's wire and its
   depth plane come out of the same edge walks: a row's span starts at the
   walk's x with the edge's height, so a face ties with its own edges exactly.
   Ours takes the face at the lit game pixel's centre and the edge on its exact
   segment at that pixel's row centre, so the two differ by the face's slope
   across the row over the distance between them: under two game pixels for
   an edge that crosses at most one game pixel a row (tools/line-band-check.py
   claim 5 measures 1.86 at most over ss 1..4). A face level across the
   screen -- the ground, a wall facing the viewer -- is lowered by nothing.

   WHAT IS NOT REPRODUCED: a shallower edge's lit pixel can stand further off
   its segment (13 game pixels for the flattest the check draws), so a face
   sloped across the row can hide its own edge there on some rows; a face
   sloped across the row that stands one height above an edge of another
   face within the reach keeps the edge, where the engine hides it; and the
   ends are the posed fractional ones, not the engine's integer vertices
   (tagpu_glsl.h), so an edge's height at a row can differ from the engine's
   by one. */
static VkPipeline nano_pipeline(const TAGPU_VKPASS* d, VkShaderModule vs,
                                VkShaderModule fs, int wire, int colour,
                                VkBool32 dtest, VkBool32 dwrite, VkCompareOp dop,
                                const VkStencilOpState* so)
{
    VkPipelineShaderStageCreateInfo st[2];
    VkVertexInputBindingDescription vb[2];
    VkVertexInputAttributeDescription va[NATTR];
    VkPipelineVertexInputStateCreateInfo vi;
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    VkPipelineViewportStateCreateInfo vp = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    VkPipelineDepthStencilStateCreateInfo ds;
    VkPipelineColorBlendAttachmentState cba;
    VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dy = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    VkGraphicsPipelineCreateInfo gp = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    VkPipeline pipe = VK_NULL_HANDLE;

    memset(st, 0, sizeof st);
    st[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    st[0].stage = VK_SHADER_STAGE_VERTEX_BIT;   st[0].module = vs; st[0].pName = "main";
    st[1] = st[0];
    st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT; st[1].module = fs;

    if (wire) wire_layout(vb, va, &vi);
    else      vertex_layout(vb, va, &vi);
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    vp.viewportCount = 1; vp.scissorCount = 1;
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    /* the whole model culls as the body does, so it holds the faces the bake
       paints; the wire's bands are never culled (build_body_pipeline) */
    rs.cullMode = wire ? VK_CULL_MODE_NONE : VK_CULL_MODE_BACK_BIT;
    rs.frontFace = VK_FRONT_FACE_CLOCKWISE;
    rs.lineWidth = 1.0f;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    memset(&ds, 0, sizeof ds);
    ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    ds.depthTestEnable = dtest;
    ds.depthWriteEnable = dwrite;
    ds.depthCompareOp = dop;
    ds.maxDepthBounds = 1.0f;
    ds.stencilTestEnable = VK_TRUE;
    ds.front = *so; ds.back = *so;

    memset(&cba, 0, sizeof cba);
    cba.blendEnable = VK_TRUE;
    cba.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
    cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    cba.colorBlendOp = VK_BLEND_OP_ADD;
    cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    cba.alphaBlendOp = VK_BLEND_OP_ADD;
    cba.colorWriteMask = colour ? (VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                   VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT) : 0;
    cb.attachmentCount = 1; cb.pAttachments = &cba;

    dy.dynamicStateCount = 2; dy.pDynamicStates = dyn;

    gp.stageCount = 2; gp.pStages = st;
    gp.pVertexInputState = &vi;
    gp.pInputAssemblyState = &ia;
    gp.pViewportState = &vp;
    gp.pRasterizationState = &rs;
    gp.pMultisampleState = &ms;
    gp.pDepthStencilState = &ds;
    gp.pColorBlendState = &cb;
    gp.pDynamicState = &dy;
    gp.layout = s_ploMain;
    gp.renderPass = d->rp;
    gp.subpass = 0;
    if (vkCreateGraphicsPipelines(d->dev, VK_NULL_HANDLE, 1, &gp, NULL, &pipe) != VK_SUCCESS)
        pipe = VK_NULL_HANDLE;
    return pipe;
}

static void nano_drop(const TAGPU_VKPASS* d, VkPipeline* p)
{
    if (*p) { vkDestroyPipeline(d->dev, *p, NULL); *p = VK_NULL_HANDLE; }
}

static void build_nano_pipelines(const TAGPU_VKPASS* d)
{
    VkShaderModule vs, wvs, fs, wfs;
    VkStencilOpState so;
    s_holeOk = s_hideOk = s_frontOk = 0;
    if (!d->stencilok) return;
    vs = mk_module(d, tagpu_spv_tagpu_posedraw_VS, sizeof tagpu_spv_tagpu_posedraw_VS / 4);
    wvs = mk_module(d, tagpu_spv_tagpu_posedraw_WVS, sizeof tagpu_spv_tagpu_posedraw_WVS / 4);
    fs = mk_module(d, tagpu_spv_tagpu_native_FS, sizeof tagpu_spv_tagpu_native_FS / 4);
    wfs = mk_module(d, tagpu_spv_tagpu_native_WFS, sizeof tagpu_spv_tagpu_native_WFS / 4);
    if (vs && wvs && fs && wfs) {
        memset(&so, 0, sizeof so);
        so.failOp = VK_STENCIL_OP_KEEP;
        so.depthFailOp = VK_STENCIL_OP_KEEP;

        /* the hole: set, the slant's mark around it, cleared */
        so.compareOp = VK_COMPARE_OP_ALWAYS; so.passOp = VK_STENCIL_OP_REPLACE;
        so.compareMask = 0xFF; so.writeMask = 0x02; so.reference = 0x02;
        s_pipeHoleSet = nano_pipeline(d, vs, fs, 0, 0, VK_FALSE, VK_FALSE,
                                      VK_COMPARE_OP_ALWAYS, &so);
        so.passOp = VK_STENCIL_OP_ZERO;
        s_pipeHoleClr = nano_pipeline(d, vs, fs, 0, 0, VK_FALSE, VK_FALSE,
                                      VK_COMPARE_OP_ALWAYS, &so);
        /* the shadow's own mark, EQUAL on the hole bit alone: (1 & 2) is 0,
           so it passes where the hole is clear, and writes the 1 the shadow's
           blending half then tests for and zeroes */
        so.compareOp = VK_COMPARE_OP_EQUAL; so.passOp = VK_STENCIL_OP_REPLACE;
        so.compareMask = 0x02; so.writeMask = 0xFF; so.reference = 1;
        s_pipeShMarkHole = nano_pipeline(d, vs, fs, 0, 0, VK_TRUE, VK_FALSE,
                                         VK_COMPARE_OP_LESS, &so);
        s_holeOk = s_pipeHoleSet && s_pipeHoleClr && s_pipeShMarkHole;
        if (!s_holeOk) {
            nano_drop(d, &s_pipeHoleSet); nano_drop(d, &s_pipeHoleClr);
            nano_drop(d, &s_pipeShMarkHole);
        }

        /* the wire: marked into the depth, hidden by the whole model, drawn.
           All three take WFS, which writes the key from the engine's whole
           heights (tagpu_native.c FS, TAGPU_HEIGHT_DEPTH), so the model hides
           a wire pixel where it is a whole height above it, as 0x4C0A90's
           depth plane does. The draw tests LESS_OR_EQUAL against the depth
           its own mark left, so the nearest of its pixels at a spot passes; a
           farther one fails and KEEPS the bit, so the nearest still finds it
           whichever is drawn first. */
        so.compareOp = VK_COMPARE_OP_ALWAYS; so.passOp = VK_STENCIL_OP_REPLACE;
        so.compareMask = 0xFF; so.writeMask = 0x04; so.reference = 0x04;
        s_pipeWireMark = nano_pipeline(d, wvs, wfs, 1, 0, VK_TRUE, VK_TRUE,
                                       VK_COMPARE_OP_LESS, &so);
        so.compareOp = VK_COMPARE_OP_EQUAL; so.passOp = VK_STENCIL_OP_ZERO;
        so.compareMask = 0x04;
        s_pipeWireHide = nano_pipeline(d, vs, wfs, 0, 0, VK_TRUE, VK_FALSE,
                                       VK_COMPARE_OP_LESS, &so);
        s_pipeWireDraw = nano_pipeline(d, wvs, wfs, 1, 1, VK_TRUE, VK_FALSE,
                                       VK_COMPARE_OP_LESS_OR_EQUAL, &so);
        s_hideOk = s_pipeWireMark && s_pipeWireHide && s_pipeWireDraw;
        if (!s_hideOk) {
            nano_drop(d, &s_pipeWireMark); nano_drop(d, &s_pipeWireHide);
            nano_drop(d, &s_pipeWireDraw);
        }

        /* the body's nearest surface: the erased-above fragments set the bit,
           the body is drawn as s_pipeBody draws it where the bit is clear,
           and the whole model clears it */
        so.compareOp = VK_COMPARE_OP_ALWAYS; so.passOp = VK_STENCIL_OP_REPLACE;
        so.compareMask = 0xFF; so.writeMask = 0x08; so.reference = 0x08;
        s_pipeAboveSet = nano_pipeline(d, vs, fs, 0, 0, VK_FALSE, VK_FALSE,
                                       VK_COMPARE_OP_ALWAYS, &so);
        /* the clear draws the setter's own fragments (FP_ABOVE), so it
           covers every bit the setter set */
        so.passOp = VK_STENCIL_OP_ZERO;
        s_pipeAboveClr = nano_pipeline(d, vs, fs, 0, 0, VK_FALSE, VK_FALSE,
                                       VK_COMPARE_OP_ALWAYS, &so);
        so.compareOp = VK_COMPARE_OP_EQUAL; so.passOp = VK_STENCIL_OP_KEEP;
        so.compareMask = 0x08; so.writeMask = 0; so.reference = 0;
        s_pipeFrontBody = nano_pipeline(d, vs, fs, 0, 1, VK_TRUE, VK_TRUE,
                                        VK_COMPARE_OP_LESS, &so);
        s_frontOk = s_pipeAboveSet && s_pipeAboveClr && s_pipeFrontBody;
        if (!s_frontOk) {
            nano_drop(d, &s_pipeAboveSet); nano_drop(d, &s_pipeAboveClr);
            nano_drop(d, &s_pipeFrontBody);
        }
    }
    if (vs) vkDestroyShaderModule(d->dev, vs, NULL);
    if (wvs) vkDestroyShaderModule(d->dev, wvs, NULL);
    if (fs) vkDestroyShaderModule(d->dev, fs, NULL);
    if (wfs) vkDestroyShaderModule(d->dev, wfs, NULL);
}

/* The caster pipeline, built against the SHADOW pass's render pass. Every piece
   of state here is tagpu_vk_shadow.c's own, because the two draw into the same
   attachment in the same render pass and a caster that tested depth differently
   from the heightfield would make a different map. */
static int build_cast_pipeline(const TAGPU_VKPASS* d, VkRenderPass rp)
{
    VkPipelineShaderStageCreateInfo st[2];
    VkVertexInputBindingDescription vb[2];
    VkVertexInputAttributeDescription va[NATTR];
    VkPipelineVertexInputStateCreateInfo vi;
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    VkPipelineViewportStateCreateInfo vp = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    VkPipelineDepthStencilStateCreateInfo ds;
    VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dy = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    VkGraphicsPipelineCreateInfo gp = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    VkShaderModule vs = VK_NULL_HANDLE, fs = VK_NULL_HANDLE;
    int ok = 0;

    vs = mk_module(d, tagpu_spv_tagpu_posedraw_VS,
                   sizeof tagpu_spv_tagpu_posedraw_VS / 4);
    fs = mk_module(d, tagpu_spv_tagpu_posedraw_DFS,
                   sizeof tagpu_spv_tagpu_posedraw_DFS / 4);
    if (!vs || !fs) goto done;

    memset(st, 0, sizeof st);
    st[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    st[0].stage = VK_SHADER_STAGE_VERTEX_BIT;   st[0].module = vs; st[0].pName = "main";
    st[1] = st[0];
    st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT; st[1].module = fs;

    vertex_layout(vb, va, &vi);
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    /* No clip-control state: the vertex stage's `uDepthPass == 1` path remaps
       the light matrix's [-1, 1] z into Vulkan's clip volume itself, as the
       heightfield's does (tagpu_vk_shadow.c item 2). */
    vp.viewportCount = 1; vp.scissorCount = 1;

    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    memset(&ds, 0, sizeof ds);
    ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    ds.depthTestEnable = VK_TRUE;
    ds.depthWriteEnable = VK_TRUE;
    ds.depthCompareOp = VK_COMPARE_OP_LESS;
    ds.maxDepthBounds = 1.0f;

    cb.attachmentCount = 0;                 /* the subpass has no colour one   */
    dy.dynamicStateCount = 2; dy.pDynamicStates = dyn;

    gp.stageCount = 2; gp.pStages = st;
    gp.pVertexInputState = &vi;
    gp.pInputAssemblyState = &ia;
    gp.pViewportState = &vp;
    gp.pRasterizationState = &rs;
    gp.pMultisampleState = &ms;
    gp.pDepthStencilState = &ds;
    gp.pColorBlendState = &cb;
    gp.pDynamicState = &dy;
    gp.layout = s_ploCast;
    gp.renderPass = rp;
    gp.subpass = 0;
    ok = vkCreateGraphicsPipelines(d->dev, VK_NULL_HANDLE, 1, &gp, NULL,
                                   &s_pipeCast) == VK_SUCCESS;
done:
    if (vs) vkDestroyShaderModule(d->dev, vs, NULL);
    if (fs) vkDestroyShaderModule(d->dev, fs, NULL);
    return ok;
}

static int build_descriptors(const TAGPU_VKPASS* d)
{
    VkDescriptorPoolSize ps[3];
    VkDescriptorPoolCreateInfo pi = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
    VkDescriptorSetLayout lay[TAGPU_VK_SLOTS];
    VkDescriptorSet sets[TAGPU_VK_SLOTS];
    VkDescriptorSetAllocateInfo ai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    uint32_t i;

    memset(ps, 0, sizeof ps);
    ps[0].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    ps[0].descriptorCount = d->slots * 6;          /* 4 in main, 2 in cast     */
    ps[1].type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    ps[1].descriptorCount = d->slots * 2;          /* the pose, in each set    */
    ps[2].type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    ps[2].descriptorCount = d->slots * 8;
    pi.maxSets = d->slots * 2;
    pi.poolSizeCount = 3; pi.pPoolSizes = ps;
    if (vkCreateDescriptorPool(d->dev, &pi, NULL, &s_dpool) != VK_SUCCESS) return 0;

    for (i = 0; i < d->slots; i++) lay[i] = s_dslMain;
    ai.descriptorPool = s_dpool;
    ai.descriptorSetCount = d->slots;
    ai.pSetLayouts = lay;
    if (vkAllocateDescriptorSets(d->dev, &ai, sets) != VK_SUCCESS) return 0;
    for (i = 0; i < d->slots; i++) s_slot[i].dsMain = sets[i];

    for (i = 0; i < d->slots; i++) lay[i] = s_dslCast;
    if (vkAllocateDescriptorSets(d->dev, &ai, sets) != VK_SUCCESS) return 0;
    for (i = 0; i < d->slots; i++) s_slot[i].dsCast = sets[i];
    return 1;
}

/* THE RESTORED TWIN'S IMAGE: the atlas's full square, made once. See the
   declarations above for why both halves of that are forced rather than chosen.
   The only rebuild is a new ATLAS DIMENSION, which for this atlas is the
   compile-time ATLAS_DIM and therefore never happens after the first build --
   the test is kept as the assertion that it does not.

   A FAILURE HERE IS NOT FATAL AND MUST NOT BE. The view stays NULL, binding 41
   falls back to the base atlas's view -- so a device
   that will not give us 16 MB of RGBA8 loses restored frames rather than the
   pass. That is why it does not join the `goto refuse` family, whose label
   stops the pass.

   WHAT HOLDS THAT PROMISE is stated where it is enforced: `prepare` clears
   `h.restored` whenever the twin is not painted, and the binding below names
   the twin only when `s_arHave` says it has left UNDEFINED. The two are
   computed from the same pair, so the flag and the descriptor agree by
   construction. */
/* THE REQUEST, AND WHAT THIS LANE DOES WITH IT. `restore_want` in
   tagpu_vk_feat.c and tagpu_vk_fx.c is the shape and every comment there
   applies here; what the UNITS add is the mip chain, which is registered with
   the job and without which the twin is not a picture this pass may draw.

   Called AFTER the base atlas's upload, because the job reads `s_bView` and
   that upload is what gives it contents. */
/* HOW MANY OF THE LIST'S FRAMES THIS LANE'S SOURCE ACTUALLY HOLDS, counted
   from `first`. A frame names a rect of the atlas, and this lane reads that
   atlas out of the base image IT uploaded -- `s_bRows` rows of it. A frame
   below that line is read out of texels no upload wrote, so the restore
   paints a wrong cell over art the atlas does hold: the producer queues a
   frame the moment `atlas_paint` writes it, before this lane's upload has
   reached its rows.

   MEASURED, and it is the whole reason this function exists: an A/B against
   the OpenGL renderer this pass replaced, with the unit chain differing in rows
   0..71 -- the first shelf -- the Vulkan side holding (0,0,0,255) in 55 213
   texels and the other side holding art. Those were the 25 frames of the first
   batch, queued in the same frame as an upload that had covered fewer rows than
   they sit in.

   The count is a PREFIX because the producer appends in shelf order, so the
   first uncovered frame bounds every frame after it. Stopping there rather than
   skipping past it is what keeps the cursor meaning "everything before this is
   queued": the frames left behind are offered again on the next frame, by which
   time the atlas upload has caught up. */
static int covered_prefix(const TAGPU_RGLSL_FRAME* f, int n, int rows)
{
    int i;
    for (i = 0; i < n; i++)
        if (f[i].ay < 0 || f[i].ay + f[i].h > rows) return i;
    return n;
    /* A DEGENERATE FRAME IS NOT AN UNCOVERED ONE: testing `h <= 0` here would
       make one such entry a permanent coverage boundary, so every frame behind
       it would stay unpainted for the life of the generation while `s_arHave`
       still said the twin was a picture. The restorer already
       refuses a degenerate frame by name and `restore_want` advances the cursor
       by what was OFFERED, which is what makes "a frame the core can never
       queue is skipped for good" true -- so this function answers the coverage
       question alone and lets `job_add` answer the other one. */
}

/* A REFUSED PASS GIVES ITS RESTORE JOB BACK AT ONCE -- tagpu_vk_feat.c's
   `refuse_job`, which has the argument: a banded upload the device failed
   partway leaves the base atlas half written in a transfer layout, and the
   job's FILL would sample it. */
static void refuse_job(const TAGPU_VKPASS* d)
{
    if (s_rjob) { tagpu_vk_restore_job_free(d, s_rjob); s_rjob = NULL; }
    s_rjGen = 0; s_rjTaken = 0; s_rjPainted = 0;
    s_rjChain = 0; s_rjSrcView = VK_NULL_HANDLE; s_rjDstView = VK_NULL_HANDLE;
    s_arHave = 0;
}

static void restore_want(const TAGPU_VKPASS* d, const TAGPU_PDHAND* h)
{
    int n;

    if (!h->restoreFrames || h->restoreGen == 0) {
        /* no request: the lever was never on, or the producer's list died. */
        if (s_rjob) {
            tagpu_vk_restore_job_free(d, s_rjob);
            s_rjob = NULL; s_rjGen = 0; s_rjTaken = 0; s_rjPainted = 0;
            s_rjChain = 0; s_rjSrcView = VK_NULL_HANDLE; s_rjDstView = VK_NULL_HANDLE;
            /* AND WHAT IT PAINTED IS NO LONGER A PICTURE -- the list dying is
               the producer's out-of-memory drop, and nothing but this job
               paints the twin. */
            s_arHave = 0;
        }
        return;
    }
    /* the source moved under a live job: `atlas_build` re-creates the base
       image only on a dimension change, so this is the narrow case -- and the
       one that reads from a destroyed view if nothing checks */
    /* THE TWIN MOVING IS THE SAME HAZARD AS THE SOURCE MOVING, one image over:
       `atlas_rgb_build` destroys the per-level views it hands the job, so a
       rebuild under a live job leaves it painting through destroyed handles.
       The rebuild is unreachable today -- the dimensions are compile-time and
       the accessor refuses a depth that moves -- which is exactly why the check
       is here rather than trusted. */
    if (s_rjob && s_rjDstView && (!s_arImg || s_rjDstView != s_arLvl[0])) {
        plog(d, "unit: the restored twin moved under a live restore - dropping it "
                "and starting over on the new one");
        tagpu_vk_restore_job_free(d, s_rjob);
        s_rjob = NULL; s_rjGen = 0; s_rjTaken = 0; s_rjPainted = 0;
        s_rjChain = 0; s_rjSrcView = VK_NULL_HANDLE; s_rjDstView = VK_NULL_HANDLE;
        s_arHave = 0;
    }
    if (s_rjob && s_rjSrcView && s_bView && s_rjSrcView != s_bView) {
        plog(d, "unit: the base atlas moved under a live restore - dropping it "
                "and starting over on the new one");
        tagpu_vk_restore_job_free(d, s_rjob);
        s_rjob = NULL; s_rjGen = 0; s_rjTaken = 0; s_rjPainted = 0;
        s_rjChain = 0; s_rjSrcView = VK_NULL_HANDLE; s_rjDstView = VK_NULL_HANDLE;
        s_arHave = 0;
    }
    if (s_rjob && s_rjGen == h->restoreGen && s_rjPal == h->palSerial) {
        int painted = tagpu_vk_restore_job_painted(s_rjob);
        /* ONE PAINTED FRAME MAKES THIS A PICTURE -- but only with the chain,
           because the pass samples the twin trilinearly and the levels below 0
           are undefined until something reduces them. */
        if (painted > 0 && s_rjChain) s_arHave = 1;
        if (painted != s_rjPainted) {
            s_rjPainted = painted;
            if (tagpu_vk_restore_job_idle(s_rjob))
                plog(d, "unit: restored twin painted here - %d frames of generation "
                        "%u, %d mip level(s) reduced here too, no mirror and no "
                        "read-back", painted, h->restoreGen, s_arMips);
        }
        if (tagpu_vk_restore_job_failed(s_rjob)) {
            plog(d, "unit: the restore failed on this lane - the twin stops being "
                    "drawn from, because the next atlas layout would sample it at "
                    "rects it was never painted for");
            tagpu_vk_restore_job_free(d, s_rjob);
            s_rjob = NULL; s_rjGen = 0; s_rjTaken = 0; s_rjChain = 0;
            s_rjTried = 1;
            s_arHave = 0;
            return;
        }
        n = h->restoreN - s_rjTaken;
        /* ...AND ONLY WHAT THIS LANE'S SOURCE HOLDS */
        if (n > 0) n = covered_prefix(h->restoreFrames + s_rjTaken, n, s_bRows);
        if (n > 0) {
            int took = tagpu_vk_restore_job_add(s_rjob, h->restoreFrames + s_rjTaken, n);
            /* the cursor advances by what was OFFERED, not by what was taken:
               a frame the core can never queue is skipped for good, and
               advancing by `took` would re-offer the tail for ever. A whole-call
               failure (`took` 0 with frames offered) is the queue's own realloc
               and is transient, so the cursor stays. */
            if (took > 0) {
                s_rjTaken += n;
                if (took < n)
                    plog(d, "unit: %d of %d new restore frames were refused by the "
                            "restorer (degenerate or larger than a slot) - they stay "
                            "on the base atlas until the next generation", n - took, n);
            }
        }
        return;
    }
    if (s_rjob) { tagpu_vk_restore_job_free(d, s_rjob); s_rjob = NULL; s_rjTaken = 0; s_rjChain = 0; }
    /* a refusal holds for the epoch of its attempt (tagpu_vk_restore.h) */
    if (s_rjTried && s_rjEpoch != tagpu_vk_restore_epoch()) s_rjTried = 0;
    if (s_rjTried) { s_arHave = 0; return; }
    s_rjEpoch = tagpu_vk_restore_epoch();
    if (!s_arImg || !s_arView || !s_bView || !s_bHave) return;
    /* THE CHAIN IS A PREREQUISITE, NOT AN EXTRA. Without per-level views this
       lane cannot reduce, and a twin whose levels 1.. are undefined is a wrong
       picture wherever a unit is minified -- which is ordinary play. Standing
       the restore down leaves the pass on the base atlas, which is the
       shipped fallback and looks like Classic++ off rather than like a bug. */
    /* UNCONDITIONALLY, so a gap stands down LOUDLY instead of falling into
       `job_new`'s silent refusal of a null view. `s_arMips + 1` is the whole
       chain including level 0, which is the one every twin has. */
    if (s_arLvlN < s_arMips + 1) {
        plog(d, "unit: the restored twin has no per-level views, so this lane "
                "cannot reduce its own mip chain - staying on the base atlas rather than "
                "sampling levels nothing has written");
        s_rjTried = 1;
        return;
    }
    if (!tagpu_vk_restore_up(d)) { s_rjTried = 1; return; }
    /* EVERY GENERATION BLANKS, for tagpu_vk_feat.c's reason: nothing the
       restore reads moves in play. */
    s_rjob = tagpu_vk_restore_job_new(d, "unit", 3, 0, TAGPU_RM_FULL, 0,
                                      s_bImg, s_bView, s_atDim, s_atDim, 1,
                                      h->pal,
                                      s_arImg, s_arLvl[0], s_arDim, s_arDim);
    if (!s_rjob) {
        /* IT SAYS SO. `job_new` refuses a bad argument without a word of its
           own, and `s_rjTried` is cleared only by a teardown, so a silent
           refusal here is a pass that draws nothing for the rest of the
           session and never explains why. */
        plog(d, "unit: the restorer would not take a job for the twin "
                "(%dx%d, %d mip level(s), %d per-level view(s)) - staying "
                "on the base atlas for this session",
             s_arDim, s_arDim, s_arMips, s_arLvlN);
        s_rjTried = 1;
        return;
    }
    /* OUT PAINTS LEVEL 0 THROUGH `s_arLvl[0]`, not through the whole-chain
       view: a storage image view names exactly one level, and the whole-chain
       view names more than one. */
    s_rjChain = 1;
    if (s_arMips > 0) {
        s_rjChain = tagpu_vk_restore_job_chain(d, s_rjob, s_arMips, s_arDim,
                                               &s_arLvl[1], &s_arLvl[0]);
        if (!s_rjChain) {
            /* the reason is in the log. A level-0-only twin is not a picture
               this pass may sample, so the whole restore stands down rather
               than draw from levels nothing wrote. */
            tagpu_vk_restore_job_free(d, s_rjob);
            s_rjob = NULL; s_rjTried = 1; s_arHave = 0;
            return;
        }
    }
    {
        int want = covered_prefix(h->restoreFrames, h->restoreN, s_bRows);
        s_rjTaken = want > 0 ? tagpu_vk_restore_job_add(s_rjob, h->restoreFrames, want) : 0;
        if (want < h->restoreN)
            plog(d, "unit: %d of %d listed frames sit below the %d base atlas rows "
                    "this lane has uploaded - they are queued when the upload reaches "
                    "them, rather than restored from texels it does not have yet",
                 h->restoreN - want, h->restoreN, s_bRows);
    }
    s_rjGen = h->restoreGen;
    s_rjPal = h->palSerial;
    s_rjSrcView = s_bView;
    s_rjDstView = s_arLvl[0];
    s_rjPainted = 0;
    s_arHave = 0;
    plog(d, "unit: restoring the twin HERE - %d of %d frames over %dx%d, "
            "generation %u", s_rjTaken, h->restoreN, s_arDim, s_arDim,
         h->restoreGen);
}

static int atlas_rgb_build(const TAGPU_VKPASS* d, int dim, int mips)
{
    int i;
    if (s_arImg && s_arDim == dim && s_arMips == mips) return 1;
    /* A LIVE JOB NAMES WHAT THE NEXT FOUR LINES DESTROY, so it goes FIRST and
       it goes from here rather than from `restore_want`. The job's descriptor
       sets name `dstView` and every chain view over this image, and
       `job_free` retires them on the mask a submitted command buffer is bound
       by; `kill_image` below does not defer. `restore_want`'s "the twin moved"
       check is the backstop and cannot be the fix: it runs LATER in the frame,
       when the handles are already dead. Reachable only if the producer
       publishes a different `restoreDim` or `restoreMips`; both are constants
       of tagpu_render3do.c's atlas (ATLAS_DIM, ATLAS_MIP), so this is a guard
       rather than a path. */
    if (s_arImg && s_rjob) {
        plog(d, "unit: the restored twin is being rebuilt (%dx%d mip %d -> %dx%d "
                "mip %d) and a restore is live on the old one - dropping the job "
                "before the image it paints into goes away",
             s_arDim, s_arDim, s_arMips, dim, dim, mips);
        tagpu_vk_restore_job_free(d, s_rjob);
        s_rjob = NULL; s_rjGen = 0; s_rjTaken = 0; s_rjPainted = 0;
        s_rjChain = 0; s_rjSrcView = VK_NULL_HANDLE; s_rjDstView = VK_NULL_HANDLE;
        s_arHave = 0;
    }
    for (i = 0; i <= TAGPU_VK_MAXMIP; i++)
        if (s_arLvl[i]) { vkDestroyImageView(d->dev, s_arLvl[i], NULL); s_arLvl[i] = VK_NULL_HANDLE; }
    s_arLvlN = 0;
    kill_image(d, &s_arImg, &s_arMem, &s_arView);
    s_arDim = 0; s_arMips = 0; s_arHave = 0;
    /* STORAGE: the restorer paints level 0 into this image from a compute
       shader and reduces the rest into it the same way, so every level is a
       storage image at some point. The usage flag does not change how the
       image is sampled. */
    if (!mk_image(d, dim, dim, mips + 1, VK_FORMAT_R8G8B8A8_UNORM,
                  VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                  VK_IMAGE_USAGE_STORAGE_BIT,
                  VK_IMAGE_ASPECT_COLOR_BIT, &s_arImg, &s_arMem, &s_arView))
        /* every out-param is NULL on this path, from EVERY exit of `mk_image`
           and not merely because a `kill_image` ran before this call -- see its
           contract. */
        return 0;
    s_arDim = dim; s_arMips = mips;
    /* THE PER-LEVEL VIEWS, ALL OF THEM OR NONE. A chain the restorer can only
       half address is not a chain it may reduce, so a failure here leaves
       `s_arLvlN` 0 and the twin is restored at level 0 only -- which the
       consumer then refuses to draw from, because a trilinear fetch into
       undefined levels is a wrong picture rather than a missing one. The image
       itself is kept. */
    /* `mips >= 0`, NOT `>= 1`. The caller admits `restoreMips == 0` by name
       (`h.restoreMips >= 0` at the build site): an atlas laid out with `mip`
       0 is a valid producer (tagpu_gaf.h), though the unit atlas's ATLAS_MIP
       is 2. A level-0-only twin needs no chain, but the OUT pass
       still paints THROUGH `s_arLvl[0]`, so it needs that one view -- starting
       this loop at 1 would leave none, `job_new` would refuse the null
       `dstView` silently, `s_rjTried` would latch for the session and the unit
       pass would stand down on EVERY frame: no units drawn at all. */
    if (mips >= 0 && mips <= TAGPU_VK_MAXMIP) {
        for (i = 0; i <= mips; i++) {
            VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
            vi.image = s_arImg;
            vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
            vi.format = VK_FORMAT_R8G8B8A8_UNORM;
            vi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            vi.subresourceRange.baseMipLevel = (uint32_t)i;
            vi.subresourceRange.levelCount = 1;
            vi.subresourceRange.layerCount = 1;
            if (vkCreateImageView(d->dev, &vi, NULL, &s_arLvl[i]) != VK_SUCCESS) {
                int k;
                for (k = 0; k < i; k++) {
                    vkDestroyImageView(d->dev, s_arLvl[k], NULL);
                    s_arLvl[k] = VK_NULL_HANDLE;
                }
                s_arLvl[i] = VK_NULL_HANDLE;
                plog(d, "unit: no per-level view for the restored twin at level %d - "
                        "this lane cannot reduce its own chain", i);
                return 1;
            }
        }
        s_arLvlN = mips + 1;
    }
    return 1;
}

static int atlas_build(const TAGPU_VKPASS* d, int dim)
{
    if (s_bImg && s_atDim == dim) return 1;
    /* THE SQUARE IS FIXED FOR THE LIFE OF THE PASS. `bind_main` writes this
       view into the slot's set every frame, and the OTHER slots' submits are
       still executing against the image, so re-creating it here would free an
       image a pending command buffer samples. tagpu_render3do.c's ATLAS_DIM is
       a compile-time constant, so this cannot fire; it is the guard that keeps
       that true, as the feature and effects passes' `base_upload` is, and the
       refusal is paid behind the seam's vkDeviceWaitIdle. */
    if (s_bImg) {
        plog(d, "unit: the atlas changed from %d texels square to %d - the pass "
                "comes down rather than free an image frames in flight are "
                "sampling", s_atDim, dim);
        return 0;
    }
    kill_image(d, &s_bImg, &s_bMem, &s_bView);
    s_atDim = 0;
    s_bHave = 0; s_bRows = 0; s_bSerial = 0; s_bPal = 0;
    tagpu_posedraw_atlas_ack(0, 0);        /* this copy holds nothing yet */
    /* the base atlas is what both presets draw wherever the twin is not
       painted and what the restorer reads, so without it the pass does not
       draw */
    if (!mk_image(d, dim, dim, 1, VK_FORMAT_R8G8B8A8_UNORM,
                  VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                  VK_IMAGE_ASPECT_COLOR_BIT, &s_bImg, &s_bMem, &s_bView)) {
        kill_image(d, &s_bImg, &s_bMem, &s_bView);
        plog(d, "unit: no %d MB device image for the base atlas", (dim * dim * 4) >> 20);
        return 0;
    }
    s_atDim = dim;
    return 1;
}

/* The two 1x1 stand-ins, cleared once and left in SHADER_READ_ONLY_OPTIMAL.
   Nothing samples them -- the shader reaches uScaf only on the `uScafOn`
   branch and the map only on `uShadowOn` -- but a descriptor has to be valid
   whether or not it is read, and an image whose contents are undefined is one
   more thing to reason about for the price of one call. */
static void dummies_ready(const TAGPU_VKPASS* d, VkCommandBuffer cb)
{
    VkClearColorValue cv;
    VkImageSubresourceRange rg;
    (void)d;
    if (s_dumReady || !s_dumImg) return;
    memset(&cv, 0, sizeof cv);
    memset(&rg, 0, sizeof rg);
    rg.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    rg.levelCount = 1; rg.layerCount = 1;
    img_barrier(cb, s_dumImg, VK_IMAGE_ASPECT_COLOR_BIT, 1,
                VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0,
                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
    vkCmdClearColorImage(cb, s_dumImg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &cv, 1, &rg);
    img_barrier(cb, s_dumImg, VK_IMAGE_ASPECT_COLOR_BIT, 1,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
    /* The depth stand-in is CLEARED rather than merely transitioned, which is
       tagpu_vk_terr.c's answer to the same question: nothing samples it --
       taShadowAt returns 1.0 on `uShadowOn == 0` before it touches either
       sampler -- but an image whose contents are undefined is one more thing to
       reason about for the price of one call. */
    {
        VkClearDepthStencilValue dv;
        VkImageSubresourceRange drg;
        memset(&drg, 0, sizeof drg);
        drg.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        drg.levelCount = 1; drg.layerCount = 1;
        dv.depth = 1.0f; dv.stencil = 0;
        img_barrier(cb, s_dumDepth, VK_IMAGE_ASPECT_DEPTH_BIT, 1,
                    VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0,
                    VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
        vkCmdClearDepthStencilImage(cb, s_dumDepth,
                                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &dv, 1, &drg);
        img_barrier(cb, s_dumDepth, VK_IMAGE_ASPECT_DEPTH_BIT, 1,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
    }
    s_dumReady = 1;
}

static int build(const TAGPU_VKPASS* d)
{
    VkPhysicalDeviceProperties props;
    VkFormat dfmt;

    if (d->slots == 0 || d->slots > TAGPU_VK_SLOTS) {
        plog(d, "unit: %u frame slots is outside what this pass carries (%d)",
             (unsigned)d->slots, TAGPU_VK_SLOTS);
        return 0;
    }
    if (!resolve(d)) {
        plog(d, "unit: an entry point this pass needs did not resolve");
        return 0;
    }
    /* UNITS DEPTH-TEST AND DEPTH-WRITE. Drawing them untested would put an
       aircraft behind the hill it is over. */
    if (d->dfmt == VK_FORMAT_UNDEFINED) {
        plog(d, "unit: the seam's render pass carries no depth attachment and "
                "these draws both test and write depth - the pass stays down");
        return 0;
    }
    vkGetPhysicalDeviceProperties(d->pd, &props);
    s_ualign = props.limits.minUniformBufferOffsetAlignment;
    if (s_ualign == 0) s_ualign = 1;
    {
        const unsigned n = props.limits.maxMemoryAllocationCount;
        if (n >= VB_UNCOUNTED) {
            s_vbAlloc = ~0u;
            s_vbKeep = (unsigned)VB_KEEP;
        } else {
#if TAGPU_PB_KEEPSTREAMS
            s_vbAlloc = VB_WIKI_SHARE;
#else
            s_vbAlloc = n > VB_OTHERS + VB_WIKI_SHARE ? n - VB_OTHERS - VB_WIKI_SHARE : 0u;
#endif
            s_vbKeep = s_vbAlloc > VB_RETIRING ? s_vbAlloc - VB_RETIRING : 0u;
            if (s_vbKeep > (unsigned)VB_KEEP) s_vbKeep = (unsigned)VB_KEEP;
        }
    }
    /* THE BOUND THE DRIVER SETS ON A STORAGE RANGE, read rather than assumed.
       `upload` checks every frame's packed pose against it; here the pass
       refuses a device that could not bind even one unit at the piece
       ceiling, which the spec's 128 MB floor rules out on a conformant one. */
    s_ssboMax = props.limits.maxStorageBufferRange;
    if (s_ssboMax < (VkDeviceSize)TAGPU_PD_UNITMAX) {
        plog(d, "unit: maxStorageBufferRange is %u and one unit's pose can need "
                "%d - the pass stays down",
             (unsigned)props.limits.maxStorageBufferRange, TAGPU_PD_UNITMAX);
        return 0;
    }
    if (!build_samplers(d) || !build_layouts(d) || !build_body_pipeline(d) ||
        !build_descriptors(d))
        return 0;
    /* ONE LINE PER DEVICE, as every other ported pass writes: the numbers a
       later reader needs to check a memory figure against are the device's
       uniform alignment and what it makes the frame's blocks and a unit's,
       and neither is knowable from the source alone. */
    /* NOT A REASON TO REFUSE THE PASS. A device with no stencil plane draws
       every unit and every ghost and only the Classic hard shadow is missing,
       which is a stated gap rather than a wrong picture -- and the alternative,
       drawing it without the mask, is the wrong picture. */
    s_shOk = build_shadow_pipelines(d);
    build_nano_pipelines(d);
    plog(d, "unit: up - %u frame slots, uniform offset alignment %u, %u bytes "
            "of blocks a frame and %u per unit and per effects model, pose storage "
            "limit %u, compare sampler %s, hard shadows %s, nanoframe wire %s, "
            "nanoframe slant hole %s, nanoframe nearest surface %s",
         (unsigned)d->slots, (unsigned)s_ualign,
         (unsigned)pass_bytes(), (unsigned)align_up(UNIT_SZ, s_ualign),
         (unsigned)(s_ssboMax > 0xFFFFFFFFu ? 0xFFFFFFFFu : s_ssboMax),
         s_cmpLinear ? "LINEAR" : "NEAREST (the map cannot be sampled)",
         s_shOk ? "on (stencil-masked)"
                : (d->stencilok ? "OFF - the pipelines were refused"
                                : "OFF - no stencil plane on this device"),
         !s_pipeWire ? "OFF - the pipeline was refused"
                     : s_hideOk ? "on (hidden lines)"
                                : "on (no hidden lines: the stencil pipelines were refused)",
         s_holeOk ? "on" : "OFF - a nanoframe structure casts no slant",
         s_frontOk ? "on" : "OFF - a part erased above the band shows what it covers");
    /* the stand-ins, in the map's own format so that one compare sampler is
       valid against both (tagpu_vk_shadow_format, and tagpu_vk_terr.c's note) */
    dfmt = tagpu_vk_shadow_format(d, NULL);
    if (dfmt == VK_FORMAT_UNDEFINED) dfmt = d->dfmt;
    if (!mk_image(d, 1, 1, 1, VK_FORMAT_R8_UNORM,
                  VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                  VK_IMAGE_ASPECT_COLOR_BIT, &s_dumImg, &s_dumMem, &s_dumView))
        return 0;
    if (!mk_image(d, 1, 1, 1, dfmt,
                  VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                  VK_IMAGE_ASPECT_DEPTH_BIT, &s_dumDepth, &s_dumDepthMem, &s_dumDepthView))
        return 0;
    return 1;
}

/* ---- the frame ---------------------------------------------------------- */
/* THE BASE ATLAS, on the serial and not per frame, into the one image every
   slot shares. The write-after-read barrier orders the copy after every earlier
   frame's sampling of it: a barrier's first synchronisation scope includes
   everything submitted to this queue before it, and a write-after-read hazard
   needs only an execution dependency.
   Into its own staging rather than the vertex buffer's tail: the tiles it
   sends are sized by the paints, not by the page -- tagpu_vk_feat.c
   `base_upload`, the same two ways (in this frame's command buffer or not at
   all while the copy is kept; the whole page, banded, only for the causes it
   names), the same answers and the same acknowledgement to the atlas. This
   atlas never repacks, so there is no move. */
static int s_rect[TAGPU_VK_STAGE_MAXRECT][4];      /* render thread only */
static unsigned s_upFrame;                         /* the frame base_upload last ran in */
static unsigned s_saidSkip;                        /* the skip's line, once a 300 frames */
static int base_upload(const TAGPU_VKPASS* d, VkCommandBuffer cb, SLOT* s,
                       const TAGPU_PDHAND* h)
{
    int rows = h->atlasRows, n, rc, keep;
    const char* why = NULL;
    VkDeviceSize bytes;

    s_upFrame = d->frame;
    if (s_bHave && s_bSerial == h->atlasSerial && s_bPal == h->palSerial) {
        tagpu_vk_stage_drop(d, &s->stage);
        tagpu_posedraw_atlas_ack(s_bSerial, 1);
        return 1;
    }
    if (rows < 1) rows = 1;
    if (rows > h->atlasDim) rows = h->atlasDim;
    keep = s_bHave && s_bPal == h->palSerial && (int)(h->atlasWhole - s_bSerial) <= 0;
    if (!keep)
        why = !s_bHave ? "the first upload since the image was made"
            : s_bPal != h->palSerial ? "the engine's table moved"
            : "the atlas is new (made, lost, a new level, its mirror armed)";
    n = tagpu_gaf_rects_due(h->atlasDirty, h->atlasSerial, s_bSerial, keep,
                            h->atlasDim, rows, s_rect, TAGPU_VK_STAGE_MAXRECT);
    bytes = (VkDeviceSize)tagpu_gaf_rects_area((const int (*)[4])s_rect, n) * 4;
    /* THE ALLOWANCE BOUNDS WHAT IS DUE SINCE THE LAST ACKNOWLEDGED COPY, which is this pass's only
       while it is the atlas's one consumer. The wiki's instance shares its atlas with the tech
       tree's unit view (tagpu_wikiview.h), which acknowledges its own copy on the frames it draws,
       so this copy can come back further behind than one frame sends: then it takes the page. */
    if (keep && bytes > TAGPU_VK_STAGE_CAP) {
        keep = 0;
        why = "the tiles due since this copy pass what one frame sends";
        n = tagpu_gaf_rects_due(h->atlasDirty, h->atlasSerial, s_bSerial, 0,
                                h->atlasDim, rows, s_rect, TAGPU_VK_STAGE_MAXRECT);
        bytes = (VkDeviceSize)tagpu_gaf_rects_area((const int (*)[4])s_rect, n) * 4;
    }
    if (keep) {
        if (n > 0 && (!tagpu_vk_stage_begin(d, &s->stage, bytes, (VkDeviceSize)h->atlasDim * 4) ||
                      !tagpu_vk_stage_fits(&s->stage, bytes))) {
            if (!s_saidSkip || d->frame - s_saidSkip >= 300u) {
                s_saidSkip = d->frame ? d->frame : 1u;
                plog(d, "unit: %u KB of tiles due and no staging that holds them - the "
                        "frame is skipped and they go on the next; nothing waited on",
                     (unsigned)(bytes >> 10));
            }
            return 0;
        }
        if (n > 0 &&
            !tagpu_vk_stage_expand_rects(d, cb, &s->stage, s_bImg, s_bHave, h->atlas, h->atlasKey,
                                         h->atlasDim, (const int (*)[4])s_rect, n, h->pal, NULL))
            return 0;
        if (n == 0) tagpu_vk_stage_drop(d, &s->stage);
    } else {
        plog(d, "unit: the whole base atlas, %u KB, through the banded path - %s",
             (unsigned)(bytes >> 10), why);
        if (!tagpu_vk_stage_begin(d, &s->stage, bytes, (VkDeviceSize)h->atlasDim * 4))
            return 0;
        rc = tagpu_vk_stage_expand(d, cb, &s->stage, s_bImg, s_bHave, h->atlas, h->atlasKey,
                                   h->atlasDim, 0, 0, h->atlasDim, rows, h->pal, NULL);
        if (rc <= 0) return rc;
    }
    s_bSerial = h->atlasSerial; s_bPal = h->palSerial; s_bRows = rows;
    s_bHave = 1;
    tagpu_posedraw_atlas_ack(s_bSerial, 1);
    return 1;
}

/* THE RESTORED TWIN IS NOT STAGED AND NOT COPIED. `restore_want` below writes
   `s_arImg`, through the restore job, on the device, from the base atlas. There
   is no host-side source for it, so there is no staging
   share to reserve and no serial to compare -- `s_arHave` alone says whether
   it is a picture. */

/* The blocks, at the std140 offsets the generated SPIR-V headers print. A
   UNION, NOT A CAST: every block mixes `int` and `float` members, and writing
   an int through a float array is the aliasing rule broken at -O2. */
/* THE LINE GRID'S SCALE, one float for WVS and `wire_ref` both: the wheel
   zoom times the grid's ss (tagpu_line.h), rounded to single once, here. */
static int line_ss(const TAGPU_PDHAND* h)
{
    return h->ss >= 1.0f ? (int)(h->ss + 0.5f) : 1;
}
static float line_s(const TAGPU_PDHAND* h)
{
    volatile float s = (h->zoom > 0.0f ? h->zoom : 1.0f) * (float)line_ss(h);
    return s;
}

/* THE ANCHOR ON THE LINE GRID, ss * Z(anchor) in tagpu_line.h's terms, in
   double, split into whole pixels and a fraction in [0, 1), so WVS adds a
   posed end's offset to a small number and the rule's floor of the sum is the
   floor of the fraction plus the offset, moved by the whole part. 0, and no
   wire, for an anchor past TAGPU_LINE_FAR, which no unit in view reaches. */
static int wire_anchor(const TAGPU_PDHAND* h, const TAGPU_PDUREC* r, int ki[2], float kf[2])
{
    const double zoom = h->zoom > 0.0f ? h->zoom : 1.0;
    const int ss = line_ss(h);
    int k;
    for (k = 0; k < 2; k++) {
        const double c = k ? h->zoomCy : h->zoomCx;
        const double K = (((double)r->anchor[k] - c) * zoom + c) * ss;
        double whole;
        if (!(K >= -TAGPU_LINE_FAR && K <= TAGPU_LINE_FAR)) return 0;
        whole = floor(K);
        ki[k] = (int)whole;
        kf[k] = (float)(K - whole);
        if (kf[k] >= 1.0f) { ki[k]++; kf[k] = 0.0f; }
    }
    return 1;
}

typedef union { float f[60]; int i[60]; } UBLK;

/* THE FRAME'S SHARED BLOCKS, every draw kind's of both stages, at byte 0 of
   the slot's uniform buffer (`vp_off`, `fp_off`). The wire's line grid and
   the hiding model's reach are not written here: only `record` knows them
   (FPASS_GRID, FPASS_HIDER). */
static void pass_blocks(unsigned char* ub, const TAGPU_PDHAND* h)
{
    UBLK b;

    /* ---- the vertex stage ---- */
    memset(&b, 0, sizeof b);
    b.f[0] = h->gw;  b.f[1] = h->gh;                   /* uGame       vec2 @0  */
    b.f[2] = h->zoom;                                  /* uZoom      float @8  */
    b.f[4] = h->zoomCx; b.f[5] = h->zoomCy;            /* uZoomC      vec2 @16 */
    b.f[6] = h->depthScale;                            /* uDepthScale float @24*/
    b.f[7] = h->shNeutral;                             /* uShNeutral float @28 */
    b.i[8] = 0;                                        /* uDepthPass   int @32 */
    b.i[9] = TAGPU_GLSL_PASS_BODY;                     /* uPass        int @36 */
    b.f[10] = line_s(h);                               /* uLineS     float @40 */
    b.f[11] = (float)line_ss(h);                       /* uLineSs    float @44 */
    /* uShadowMat @48 stays at the memset's zero: the shader reaches it only
       on the uDepthPass branch. */
    memcpy(ub + vp_off(VP_BODY), b.f, VPASS_SZ);
    b.i[9] = TAGPU_GLSL_PASS_SHADOW;
    memcpy(ub + vp_off(VP_SHADOW), b.f, VPASS_SZ);
    b.i[9] = TAGPU_GLSL_PASS_MASK;
    memcpy(ub + vp_off(VP_MASK), b.f, VPASS_SZ);
    b.i[9] = TAGPU_GLSL_PASS_HOLE;
    memcpy(ub + vp_off(VP_HOLE), b.f, VPASS_SZ);

    /* THE CAST: the light's matrix, uDepthPass 1, the body's range, and the
       projection pinned at something finite because the vertex shader still
       evaluates the discarded branch. uShNeutral stays zero: nothing the
       caster writes reads a shade.

       NOTHING REACHES THIS TODAY. `tagpu_vk_unit_cast` returns at `!s_ncast`
       every frame, because `h.castMat` and `w->casts` have no producer -- see
       tagpu_posedraw.h for the chain. The block is correct and unexercised. */
    memset(&b, 0, sizeof b);
    b.f[0] = 1.0f; b.f[1] = 1.0f;                      /* uGame                */
    b.f[2] = 1.0f;                                     /* uZoom                */
    b.f[6] = 1.0f;                                     /* uDepthScale          */
    b.i[8] = 1;                                        /* uDepthPass           */
    b.i[9] = TAGPU_GLSL_PASS_BODY;
    memcpy(&b.f[12], h->castMat, 64);                  /* uShadowMat  mat4 @48 */
    memcpy(ub + vp_off(VP_CAST), b.f, VPASS_SZ);

    /* ---- the fragment stage ---- */
    memset(&b, 0, sizeof b);
    b.i[0] = h->restored;                              /* uRestored   int @0   */
    b.i[1] = h->scafOn;                                /* uScafOn     int @4   */
    b.f[4] = h->scafP[0]; b.f[5] = h->scafP[1];
    b.f[6] = h->scafP[2]; b.f[7] = h->scafP[3];        /* uScafP     vec4 @16  */
    b.f[8]  = h->ss;                                   /* uSS       float @32  */
    b.f[9]  = h->zoom;                                 /* uZoomF    float @36  */
    b.f[10] = h->zoomCx; b.f[11] = h->zoomCy;          /* uZoomCF    vec2 @40  */
    b.i[12] = s_fogW; b.i[13] = s_fogH;                /* uFogSize  ivec2 @48  */
    b.i[14] = TAGPU_GLSL_PASS_BODY;                    /* uPass       int @56  */
    b.i[15] = h->lambert;                              /* uLambert    int @60  */
    b.f[16] = h->sun[0]; b.f[17] = h->sun[1];
    b.f[18] = h->sun[2];                               /* uSun       vec3 @64  */
    b.f[19] = h->amb;                                  /* uAmb      float @76  */
    b.f[20] = h->norm;                                 /* uNorm     float @80  */
    b.i[21] = h->shadowOn;                             /* uShadowOn   int @84  */
    b.f[24] = h->shadowSun[0]; b.f[25] = h->shadowSun[1];
    b.f[26] = h->shadowSun[2];                         /* uShadowSun vec3 @96  */
    memcpy(&b.f[28], h->shadowMat, 64);                /* uShadowMat mat4 @112 */
    b.f[44] = h->shScale[0]; b.f[45] = h->shScale[1];
    b.f[46] = h->shScale[2];                           /* uShScale   vec3 @176 */
    b.f[47] = h->penumbra;                             /* uPenumbra float @188 */
    b.f[48] = h->shade;                                /* uShade    float @192 */
    /* uGrid @208 and uHideR @228 are the wire's and its hiding model's, and
       `record`'s to write */
    b.f[56] = h->depthScale;                           /* uDepthScale float @224 */
    memcpy(ub + fp_off(FP_BODY), b.f, FPASS_SZ);
    /* THE HARD SHADOW reads this block as far as the fog discard and the
       scaffold test, which come before its return (tagpu_native.c FS) */
    b.i[14] = TAGPU_GLSL_PASS_SHADOW;
    memcpy(ub + fp_off(FP_SHADOW), b.f, FPASS_SZ);
    b.i[14] = TAGPU_GLSL_PASS_WIRE;
    memcpy(ub + fp_off(FP_WIRE), b.f, FPASS_SZ);
    b.i[14] = TAGPU_GLSL_PASS_MASK;
    memcpy(ub + fp_off(FP_MASK), b.f, FPASS_SZ);
    b.i[14] = TAGPU_GLSL_PASS_ABOVE;
    memcpy(ub + fp_off(FP_ABOVE), b.f, FPASS_SZ);
    /* an effects model receives no shadow: neither effects draw reads one */
    b.i[14] = TAGPU_GLSL_PASS_BODY;
    b.i[21] = 0;
    memcpy(ub + fp_off(FP_FX), b.f, FPASS_SZ);
}

/* ONE UNIT'S BLOCK, `Unit` of tagpu_glsl.h, which is that table's offsets as
   word indices. `base` is the record's first row, first shaded word and first
   visibility word in the pose buffer, in vec4 -- for an effects model, its
   first run and two zeros -- and `w` its draw, whose wire anchor only a unit
   with a wire draw has read. */
static void unit_block(unsigned char* ub, const TAGPU_PDUREC* r,
                       const int base[3], const DRAW* w)
{
    UBLK b;
    memset(&b, 0, sizeof b);
    b.f[0] = r->anchor[0]; b.f[1] = r->anchor[1];
    b.f[2] = r->anchor[2]; b.f[3] = r->anchor[3];      /* uAnchor     vec4 @0  */
    b.f[4] = r->cast[0]; b.f[5] = r->cast[1];
    b.f[6] = r->cast[2];                               /* uCast       vec3 @16 */
    b.f[7] = r->enc;                                   /* uEnc       float @28 */
    b.f[8] = r->mdBias;                                /* uMdBias    float @32 */
    b.f[9] = r->lit ? 1.0f : 0.0f;                     /* uLit       float @36 */
    b.f[10] = r->shOffY;                               /* uShOffY    float @40 */
    b.f[11] = r->wire;                                 /* uWire      float @44 */
    b.i[12] = (r->shKind == TAGPU_PDSH_SLANT) ? 1 : 0; /* uSlant       int @48 */
    b.i[13] = base[0];                                 /* uRowBase     int @52 */
    b.i[14] = base[1];                                 /* uFlagBase    int @56 */
    b.i[15] = base[2];                                 /* uVisBase     int @60 */
    b.i[16] = r->fog;                                  /* uFog         int @64 */
    b.i[17] = r->waterMode;                            /* uWaterMode   int @68 */
    b.i[18] = r->nanoOn;                               /* uNanoOn      int @72 */
    b.f[19] = r->alpha;                                /* uAlpha     float @76 */
    b.f[20] = r->waterT;                               /* uWaterT    float @80 */
    b.f[21] = r->digT;                                 /* uDigT      float @84 */
    b.f[22] = r->nanoT;                                /* uNanoT     float @88 */
    b.f[24] = r->nanoC[0]; b.f[25] = r->nanoC[1];
    b.f[26] = r->nanoC[2];                             /* uNanoC      vec3 @96 */
    b.i[28] = w->wireKi[0]; b.i[29] = w->wireKi[1];    /* uWireKi    ivec2 @112 */
    b.f[30] = w->wireKf[0]; b.f[31] = w->wireKf[1];    /* uWireKf     vec2 @120 */
    memcpy(ub, b.f, UNIT_SZ);
}

/* THE STAND-DOWNS A FRAME'S OWN SETTINGS DECIDE, the first that holds, in
   the order `upload_draw` reports them: a frame that samples the shadow map
   on a device that will not filter it, posed units the hand-over does not
   carry, a record that samples the fog overlay with no fog source, and the
   scaffold overlay asked for. One test for its two callers -- `upload_draw`
   on the hand-over, `tagpu_vk_unit_fx_ready` on the effects gather's
   forecast of the same four facts -- so what the models are gathered on and
   what the frame then meets cannot drift apart. The compare sampler is known
   only once the pass is built, so an unbuilt pass is not held to it here;
   its first frame is. */
enum { FD_DRAW = 0, FD_CMP, FD_OTHER, FD_FOG, FD_SCAF, FD_MIRROR };
/* THE TEXEL MIRRORS THIS PASS SAMPLES, all there and the atlas's side one an
   image can take: the unit atlas's indices, the engine's palette and the
   face-shade table. */
static int mirrors_there(const unsigned char* atlas, int atlasDim,
                         const unsigned char* pal, const float* shadeK)
{
    return atlas && atlasDim >= 1 && atlasDim <= 8192 && pal && shadeK;
}
/* Last, because `upload_draw` meets the mirrors after the pose and the
   models' checks and says which one is missing there. */
static int frame_down(int shadowOn, int otherDraws, int fogWant, int fogHeld, int scafOn,
                      int mirrors)
{
    if (shadowOn && s_state == ST_READY && !s_cmpLinear) return FD_CMP;
    if (otherDraws > 0) return FD_OTHER;
    if (fogWant && !fogHeld) return FD_FOG;
    if (scafOn) return FD_SCAF;
    if (!mirrors) return FD_MIRROR;
    return FD_DRAW;
}

/* THE NANOFRAME WIRE'S ENDS ON THE CPU, as tagpu_posedraw.c's WVS places
   them on the device, for the A/B frame's line list alone: the list is what
   tools/line-oracle.py walks and compares with the capture, so it has to be
   the reference the device's ends are held to, computed apart from them.
   Every float operation is WVS's, in WVS's order, each rounded once to single
   precision -- this file is built for the x87, which carries more, and `rf`
   is the store that rounds; one rounding of an x87 sum or product to single is
   the correctly rounded single result, because the x87's 64-bit significand
   is more than twice single's 24 plus two. WVS is `precise`, so the device
   rounds each of the same operations once as well.

   An edge is not drawn when its face is wound against the screen, on a
   hidden piece, or with an end past TAGPU_LINE_MAXC, as in WVS; an end past
   the bound is counted in `*nfar`. The list holds the edges the device is
   given; which of their pixels its whole model then hides is the stencil's
   (`build_nano_pipelines`), so a capture of a model that hides some differs
   from the list by exactly those.

   THE BOUNDS: `pi < npose` and the unit's slice inside the copied arenas
   (checked by the caller before a unit is drawn), and the wire range's length
   against the record's, which bound every `e + k` below. */
static float rf(float x)
{
    volatile float v = x;
    return v;
}
static int wire_end_ref(const TAGPU_PDHAND* h, const TAGPU_PDUREC* r, const DRAW* w,
                        const float* gv, float S, int e[2], unsigned* nfar)
{
    const int pi = (int)rf(gv[3] + 0.5f);
    const float* row;
    float m[3], qx, qy;
    int j;
    if (pi < 0 || pi >= r->npose) return 0;
    if (h->vis[r->flagOff + (unsigned)pi] < 0.5f) return 0;
    row = h->rows + ((size_t)r->rowOff + (size_t)pi * 3) * 4;
    for (j = 0; j < 3; j++) {
        const float* q = row + j * 4;
        float v = rf(rf(rf(q[0] * gv[0]) + rf(q[1] * gv[1])) + rf(q[2] * gv[2]));
        v = rf(v + q[3]);
        m[j] = floorf(rf(v * 65536.0f + 0.5f)) * (1.0f / 65536.0f);
    }
    qx = m[0];
    qy = rf(-m[2] - rf(m[1] * 0.5f));
    e[0] = w->wireKi[0] + (int)floorf(rf(w->wireKf[0] + rf(qx * S)));
    e[1] = w->wireKi[1] + (int)floorf(rf(w->wireKf[1] + rf(qy * S)));
    if (e[0] < -TAGPU_LINE_MAXC || e[0] > TAGPU_LINE_MAXC ||
        e[1] < -TAGPU_LINE_MAXC || e[1] > TAGPU_LINE_MAXC) {
        (*nfar)++;
        return 0;
    }
    return 1;
}

/* One unit's wire into the A/B line list `f`, every drawn edge in WVS's
   instance order, as tagpu_line.h's line-grid pixels. */
static void wire_ref(FILE* f, const TAGPU_PDHAND* h, const TAGPU_PDUREC* r, const DRAW* w,
                     unsigned* nfar)
{
    int nvw = 0;
    uint32_t i;
    const float* geo = tagpu_posebake_geom_wire((const TAGPU_PBGEOM*)r->geom,
                                                r->geomSerial, &nvw);
    const float S = line_s(h);
    const int col = (int)(r->wire * 255.0f + 0.5f);
    if (!f || !geo || r->wireCount > nvw || r->wireFirst < 0 ||
        r->wireFirst > r->nvert - r->wireCount)
        return;
    for (i = 0; i < w->wireCount; i++) {
        const float* ga = geo + (size_t)(2 * i) * TAGPU_PB_WIREST;
        const int pi = (int)rf(ga[3] + 0.5f);
        int a[2], b[2], j;
        float n[3];
        if (pi < 0 || pi >= r->npose) continue;
        /* WVS's facing test: the face's vector area, posed by the piece */
        for (j = 0; j < 3; j++) {
            const float* q = h->rows + ((size_t)r->rowOff + (size_t)pi * 3 + (size_t)j) * 4;
            n[j] = q[0] * ga[4] + q[1] * ga[5] + q[2] * ga[6];
        }
        if (n[1] - 0.5f * n[2] <= 0.0f) continue;
        if (!wire_end_ref(h, r, w, ga, S, a, nfar) ||
            !wire_end_ref(h, r, w, ga + TAGPU_PB_WIREST, S, b, nfar))
            continue;
        tagpu_line_list_add(f, a[0], a[1], b[0], b[1], col);
    }
}

static int draw_room(unsigned n)
{
    DRAW* q;
    unsigned want;
    if (n <= s_drawCap) return 1;
    want = s_drawCap ? s_drawCap * 2 : 128;
    while (want < n) want *= 2;
    q = (DRAW*)realloc(s_draw, (size_t)want * sizeof(DRAW));
    if (!q) { short_note("the draw list's realloc", 0, (unsigned long long)want * sizeof(DRAW)); return 0; }
    s_draw = q; s_drawCap = want;
    return 1;
}

static int upload_draw(const TAGPU_VKPASS* d, VkCommandBuffer cb, uint32_t slot)
{
    TAGPU_PDHAND h;
    SLOT* s;
    VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER };
    VkDeviceSize ustride, poseBytes;
    VkDeviceSize poseBase, ubase, stageNeed, bandBytes = 0;
    int fogW = 0, fogH = 0, i, fd, anyUpload = 0, fogWanted = 0;
    /* the frame's vertex streams pass the slot's staging and go in bands; how many went */
    int banded = 0;
    unsigned bandStreams = 0, bandCapKB = 0;
    LARGE_INTEGER bandT0;
    unsigned fxDrawn = 0, k;
    /* the records that are effects models and the rest, whether this frame
       drops the models (`dropFx`), and the runs it then copies (`nrun`) */
    unsigned nfxAll = 0, nbase, nrun, kBase, kFx;
    int dropFx = 0;

    s_ndraw = 0; s_ncast = 0; s_drawThis = 0;
    s_nsil = 0; s_nslant = 0; s_nwire = 0; s_nfx = 0;

    if (s_state == ST_REFUSED) return 0;
    if (slot >= d->slots || slot >= TAGPU_VK_SLOTS) return 0;
    s = &s_slot[slot];

    /* THE RETIRE'S ACCOUNTING, FIRST AND UNCONDITIONALLY: every path below can
       return early, and the path that returns early is exactly the path that
       must still clear this slot's bit. */
    ret_slot_done(d, slot);
    if (s_state == ST_READY) room_say();

    /* NOTHING IS BUILT UNTIL THERE IS SOMETHING TO DRAW, AND NOTHING IS KEPT
       ONCE THERE IS NOT. The two sized buffers scale with the units on screen
       and are the largest thing this pass owns after the atlas; giving slot
       `slot` back at this point needs no new argument and no timer, because it
       is the same instant, and the same ownership, that the rest of this
       function writes it in. */
    if (!tagpu_posedraw_handover(&h, d->frame)) {
        /* AND IT SAYS SO, ONCE. This is the stand-down that fires most, and
           every other refusal below carries a `plog` with a one-shot latch, so
           a silent one here would leave an absent capture with an empty log.
           Throttled the same way they are: the ordinary case is a frame with
           no posed unit, which is most frames in the shell. */
        if (!s_saidNoHand) {
            s_saidNoHand = 1;
            plog(d, "unit: no hand-over for frame %u - the pass published "
                    "nothing, or published it for another frame",
                 (unsigned)d->frame);
        }
        if (s_state == ST_READY) slot_free(d, s);
        s_fxHold = 0;
        return 0;
    }
    s_saidNoHand = 0;
    /* A HAND-OVER THE PASS HAS NOT DRAWN, until `prepare` draws it */
    s_fxHold = 1;

    s_short.call = NULL;                      /* a refusal names a request of its own frame */
    if (s_state == ST_UNBUILT) {
        if (!build(d)) { tagpu_vk_unit_down(d); s_state = ST_REFUSED; s_downOwed = 1; return 0; }
        s_state = ST_READY;
        /* THE TABLE IS EMPTY HERE, BY CONSTRUCTION: ST_UNBUILT is left only through this
           build and reached only through `tagpu_vk_unit_down`, which empties it. So every
           stream the bake freed on this table's word is on no device, and the bake is told
           before a record of this frame is read: an entry nothing asks for until minutes
           later would otherwise answer then with a serial neither side holds
           (tagpu_posebake.h, A STREAM IS HELD UNTIL IT IS SENT). This frame's records name
           entries that are gone, so it draws no unit; the next bakes what it asks for. */
        tagpu_posebake_lost_all();
        room_say();
    }

    /* ---- every reason not to draw, before a byte is written ---- */

    /* EVERY REFUSAL BELOW LEAVES THROUGH `standdown`, WHICH GIVES THE SLOT
       BACK. They are all taken before `slot_build`, so not a byte has been
       recorded into `cb` that names any of this slot's buffers or images, and
       the seam waited on fence[slot] -- the same ownership argument the
       hand-over-failed path above makes, at the same instant. Without it a
       refusal that holds for a session (the scaffold armed, a device that will
       not filter the map) would keep this slot's sized buffers for the life of
       the process, in the 32-bit address space whose largest free block this
       phase spends its budget measuring. §2.28's rule is "nothing is kept once
       there is nothing to draw", and this is where it holds for a refused frame
       as well as an empty one. */

    /* A HAND-OVER WITH NO RECORD HAS NOTHING TO DRAW -- a window that opened
       and recorded nothing, as the build ghosts' does with every queued site
       off screen. The slot goes back as on any frame with nothing to draw,
       and it is not a stand-down (`s_fxHold`). */
    if (h.nunit == 0) { s_fxHold = 0; goto standdown; }

    /* THREE MORE STAND-DOWNS, AND THEY SAY SO: without a message, a hand-over
       that succeeds and then stands down here is indistinguishable from one
       that never arrived. Periodic rather than latched: a one-shot spent on an
       ordinary frame points at the wrong function. */
    /* A FRAME OF EFFECTS ALONE IS A FRAME: its records are all effects models
       and it has no pose at all, so the three pose arenas are asked for only
       when there is a pose, and the runs only when there are runs. */
    if (h.nunit < 1 || h.nunit > TAGPU_PD_MAXHAND || !h.units ||
        (h.nrow && (!h.rows || !h.flags || !h.vis))) {
        if ((d->frame % 300u) == 0u)
            plog(d, "unit: frame %u: the hand-over carries nunit=%d (cap %d) "
                    "units=%d rows=%d flags=%d vis=%d - nothing drawn",
                 (unsigned)d->frame, h.nunit, TAGPU_PD_MAXHAND,
                 h.units ? 1 : 0, h.rows ? 1 : 0, h.flags ? 1 : 0, h.vis ? 1 : 0);
        goto standdown;
    }

    /* THE FRAME'S OWN STAND-DOWNS, IN ONE TEST, `frame_down`, which
       `tagpu_vk_unit_fx_ready` asks of the effects gather's forecast of the
       same five facts before this frame was gathered -- so the answer the
       models were gathered on and the test the frame meets here are one
       function. Each reason's argument and its line follow; the mirrors'
       is below, after the pose. */
    for (i = 0; i < h.nunit; i++) if (h.units[i].fog & 1) { fogWanted = 1; break; }
    /* the source the slot's fog image holds this frame: the seam prepared it
       before this call (tagpu_vk_fog.h) */
    tagpu_vk_fog_size((int)slot, &fogW, &fogH);
    fd = frame_down(h.shadowOn, h.otherDraws, fogWanted, fogW > 0 && fogH > 0, h.scafOn,
                    mirrors_there(h.atlas, h.atlasDim, h.pal, h.shadeK));

    /* A COMPARE SAMPLER THAT IS NOT LINEAR, AND THE DECISION IS TAKEN HERE.
       The PCF is meant to be bilinear, and linear filtering of a depth format
       is a feature bit; a device that will not offer it would draw a harder
       penumbra, so a frame that samples the map must not be drawn.

       IT IS DECIDED IN `upload` AND NOT IN `prepare` BECAUSE OF WHEN THE MAP IS
       DRAWN. `prepare` runs AFTER `cast` has put this frame's posed casters
       into the map and after the shadow pass has published it -- so a refusal
       taken there stands the BODIES down while the terrain pass goes on
       sampling a map those bodies are in, and the frame shows unit shadows
       lying on terrain with no units above them. Refusing here instead makes
       `tagpu_vk_unit_casters` answer 0, which is what the census subtracts, so
       the map is refused and the terrain stands down with it -- one decision,
       taken before anything downstream can depend on the other answer.
       `s_cmpLinear` is a device property settled in `build`, so it is knowable
       at this instant. */
    if (fd == FD_CMP) {
        if (!s_saidCmp) {
            s_saidCmp = 1;
            plog(d, "unit: this device will not filter a depth format linearly "
                    "and the shadow PCF is bilinear - nothing drawn "
                    "on a frame that samples the map");
        }
        goto standdown;
    }
    s_saidCmp = 0;

    /* THE FRAME HAS UNITS THIS PASS DOES NOT CARRY -- past the hand-over's
       cap, an arena that would not grow, or a packet that was truncated. The
       build ghost is carried and is not among them. tagpu_posedraw.h says why
       the count is narrow. */
    if (fd == FD_OTHER) {
        if (!s_saidOther) {
            s_saidOther = 1;
            plog(d, "unit: the frame has %d posed unit(s) this hand-over does "
                    "not carry (past its cap, an arena that would not grow, or "
                    "a truncated packet) - nothing drawn while that is true",
                 h.otherDraws);
        }
        goto standdown;
    }
    s_saidOther = 0;

    /* A RECORD THAT SAMPLES THE FOG OVERLAY ON A FRAME WITH NO SOURCE is a
       refusal rather than a frame drawn without fog. */
    if (fd == FD_FOG) {
        if (!s_saidFog) {
            s_saidFog = 1;
            plog(d, "unit: a unit this frame samples the fog overlay and the "
                    "slot's fog image holds no source - nothing drawn while that is true");
        }
        goto standdown;
    }
    s_saidFog = 0;

    /* ---- THE SCAFFOLD, AND THE HALF OF IT THAT IS STILL OPEN ----

       Half the question IS answered, and the mechanism is in place: the
       overlay is another pass's image, and tagpu_vk_scaffold.h exposes a
       FRAME-STAMPED per-slot view in exactly the shape tagpu_vk_shadow.h
       settled on, which `bind_main` points binding 42 at. That is the part
       any other consumer of the overlay would reuse.

       THE `gl_FragCoord` HALF IS CLOSED.

       TAGPU_GLSL_SCAF_TEST (tagpu_glsl.h) locates the fragment in the game
       frame with `gl_FragCoord.xy / uSS`, and Vulkan measures that from the
       UPPER left -- `OriginUpperLeft` is the only execution mode it permits.
       The VS maps game row 0 to clip -1 and this pass takes a positive
       viewport height (item 4), so game row g lands on image row g and reads
       `g + 0.5`: the game-frame pixel, as tagpu_glsl.h assumes. A NEGATIVE
       height would mirror it. The same is true of any later pass that reads
       `gl_FragCoord`.

       WHAT STILL STANDS THE PASS DOWN IS THE OTHER HALF, and it is a real
       bound rather than a restatement. `tagpu_vk_scaffold_view` hands back
       VK_NULL_HANDLE for a frame or slot that is not its own, and `bind_main`
       then points binding 42 at the 1x1 stand-in. A frame whose gather asks
       for a real overlay while this lane samples one texel is a DIFFERENT
       PICTURE, so it is refused. Turning the refusal into
       `scafOn && !scaffold_view(...)` is now a small, bounded change -- but it
       enables a drawing path this lane has never measured, and it needs its
       own A/B, which is awkward because the overlay's own Vulkan pass draws in
       the same frame. Left open until something measures it.

       It costs nothing in play either way: `scaffold.on` is not in the default
       arm set and its own note says to leave it disarmed. */
    if (fd == FD_SCAF) {
        if (!s_saidScaf) {
            s_saidScaf = 1;
            plog(d, "unit: the gather asks for the scaffold overlay, and "
                    "this lane has never measured that path - binding 42 falls "
                    "back to a 1x1 stand-in on any frame the overlay's own pass "
                    "did not hand over, which would be a different picture, so "
                    "nothing is drawn while the overlay is armed");
        }
        goto standdown;
    }
    s_saidScaf = 0;

    for (i = 0; i < h.nunit; i++) if (h.units[i].fx) nfxAll++;
    nbase = (unsigned)h.nunit - nfxAll;

    /* THE PACKED POSE'S SIZE, from the hand-over's own two counts, before
       anything is sized from it. `nflag` is in floats and each unit's word run
       is a whole vec4, so a count that is not a multiple of 4 is not a
       hand-over this file understands. The limit is the device's own, a 32-bit
       field, so a frame under it keeps every base index below 2^28 vec4 and
       the `int` bases the shader takes cannot overflow. */
    /* THE EFFECTS MODELS' RUNS FOLLOW THE WORDS, two vec4 a run. A frame that
       has a pose has at least one unit's (3 rows, 4 words), and one that has
       runs at least one run, so every vertex stage's clamp has a range to
       clamp into; a unit record on a frame with no pose, or a model record on
       one with no runs, is refused with its record below. */
    poseBase = ((VkDeviceSize)h.nrow + (VkDeviceSize)(h.nflag / 4) * 2) * 16;
    if ((h.nflag & 3u) || (h.nrow && (h.nrow < 3 || h.nflag < 4)) ||
        (!h.nrow && h.nflag) || poseBase > s_ssboMax) {
        if ((d->frame % 300u) == 0u)
            plog(d, "unit: frame %u: the packed pose is %u rows and %u words, "
                    "%.1f MB against the device's %.1f MB storage range - "
                    "nothing drawn", (unsigned)d->frame, h.nrow, h.nflag,
                 (double)poseBase / 1048576.0, (double)s_ssboMax / 1048576.0);
        goto standdown;
    }
    /* A UNIT IS NEVER REFUSED FOR AN EFFECT. The models are drawn all or
       none, so they are checked whole before anything is sized for them:
       runs past the budget every holder of them shares (tagpu_fxmodel.h
       TAGPU_FXM_RUN_MAX) or past what the device binds on top of the pose, a
       count with no array, more models than the effects pass takes
       (TAGPU_PD_MAXFX), no effects pipeline, or one record whose runs do not
       lie inside the array drop the frame's models and keep its units. Their
       records are then not drawn, `s_nfx` disagrees with the records carried,
       and the effects pass draws none of this frame's effects (the hand-shake
       below), so the drop is whole -- and a frame that keeps them draws every
       one, so the blocks sized for them are the blocks drawn. */
    if (nfxAll) {
        int bad = h.nrun > TAGPU_FXM_RUN_MAX || !h.nrun || !h.runs ||
                  nfxAll > (unsigned)TAGPU_PD_MAXFX || !s_pipeFx ||
                  poseBase + (VkDeviceSize)h.nrun * 32 > s_ssboMax;
        for (i = 0; !bad && i < h.nunit; i++) {
            const TAGPU_PDUREC* r = &h.units[i];
            if (r->fx && (r->first < 0 || r->count < 1 || (unsigned)r->first > h.nrun ||
                          (unsigned)r->count > h.nrun - (unsigned)r->first)) bad = 1;
        }
        if (bad) {
            if ((d->frame % 300u) == 0u)
                plog(d, "unit: frame %u: %u effects models in %u runs (budget %u, "
                        "%.1f MB with the pose against the device's %.1f MB, "
                        "pipeline %s) - the effects are not drawn, the units are",
                     (unsigned)d->frame, nfxAll, h.nrun, TAGPU_FXM_RUN_MAX,
                     (double)(poseBase + (VkDeviceSize)h.nrun * 32) / 1048576.0,
                     (double)s_ssboMax / 1048576.0, s_pipeFx ? "built" : "none");
            dropFx = 1;
        }
    }
    /* MODELS ALONE, DROPPED: nothing is left to draw, and the drop is the
       models' own rather than a stand-down (`s_fxHold`) */
    if (!nbase && dropFx) { s_fxHold = 0; goto standdown; }
    nrun = (dropFx || !nfxAll) ? 0u : h.nrun;       /* no model, no run copied */
    poseBytes = poseBase + (VkDeviceSize)nrun * 32;
    if (!poseBytes) goto standdown;

    /* THE TEXELS. The mirrors are asked for on the producer's beat and cannot
       be there before the atlas has its dimensions, so the first frames of a
       session legitimately arrive without one. Said once. The effects gather
       asked the same test (`mirrors_there`) of the same three before this
       frame was gathered, and each of them, once there, stays for the
       process's life (the unit atlas's mirror is never freed, the palette and
       the shade table are only ever set), so a frame that fails it here
       gathered no model. */
    if (fd == FD_MIRROR) {
        /* WHICH mirror, periodically: four terms behind one latched message
           would say only that one of them was missing, and only once. */
        if ((d->frame % 300u) == 0u)
            plog(d, "unit: frame %u: mirrors atlas=%d dim=%d pal=%d "
                    "shadeK=%d - nothing drawn until all are there",
                 (unsigned)d->frame, h.atlas ? 1 : 0, h.atlasDim,
                 h.pal ? 1 : 0, h.shadeK ? 1 : 0);
        if (!s_saidNoMirror) {
            s_saidNoMirror = 1;
            plog(d, "unit: a texel mirror this pass needs is not there yet - "
                    "nothing drawn until it is (the unit atlas is asked for on "
                    "the twin's publish and converges over the next frames)");
        }
        goto standdown;
    }
    s_saidNoMirror = 0;

    /* ---- CLASSIC++'s RESTORED ATLAS ----

       IT SITS HERE, BELOW THE TEXEL BOUNDS. The image has to be sized to
       `atlasDim`, and that number is not trustworthy until the block above
       has bounded it -- a bound that lives in the file that produced the
       number is a bound only while both files are read together.

       THE ROWS ARE BOUNDED AGAINST THE ATLAS'S OWN SQUARE. The mirror IS the
       atlas's rows, so the atlas's dimension is the ceiling; over it the mirror
       is taken as absent and the frame stands down rather than size an image
       and a memcpy from a number nothing checked.

       AND THE REFUSAL IS NOT A STATEMENT ABOUT THE SESSION: gpu-status 2.35
       measured what that costs -- a pass that refuses once stays dark for the
       process after the condition has cleared. This one clears by itself within
       a few frames of the restorer starting, so `s_saidRestored` gates the LOG
       LINE and not the refusal. */
    /* BUILT BEFORE THE REFUSAL THAT TESTS IT, and that order is the whole of
       it: `prepare` returning 0 skips everything below, so a build placed after
       the refusal never runs -- the pass cannot make the image because it
       refuses, and refuses because there is no image (the terrain pass has
       shown exactly that shape: a perfect hand-over against img=0 view=0). A
       failure is non-fatal: the
       view stays NULL and the refusal below then holds. */
    /* ...AND BECAUSE A LIST WAS PUBLISHED, which is the only reason there is.
       The twin is the thing this lane PAINTS INTO, so it has to exist BEFORE
       there is anything to put in it: without it `restore_want` has no
       destination, makes no job, nothing ever paints, and the pass stands down
       for the session with the list sitting there full. The shape comes from
       the producer (`restoreDim`/`restoreMips`) for the same reason the aniso
       does: nothing else carries it. */
    if (h.restoreFrames && h.restoreDim > 0 &&
        h.restoreMips >= 0 && h.restoreMips <= TAGPU_VK_MAXMIP) {
        if (!atlas_rgb_build(d, h.restoreDim, h.restoreMips)) {
            if (!s_saidRgbImg) {
                s_saidRgbImg = 1;
                plog(d, "unit: no %d MB device image to restore the Classic++ twin "
                        "into - restored frames stand down while that is true",
                     (h.restoreDim * h.restoreDim * 4) >> 20);
            }
        }
    }
    /* AND THE FILTER HAS TO BE THE CONFIGURED ONE, not merely a filter. The
       restored atlas is the only texture this pass samples that holds true
       colour rather than palette indices, so it is the only one filtered --
       trilinear over its own chain, with anisotropy where the device offers
       it. The chain depth comes from the producer (`restoreMips`), so it
       matches by construction; the ANISOTROPY is carried as the CONFIGURED
       ratio on both ends, so it matches unless the two have been edited
       apart. A ratio that differs is
       a different picture wherever a unit is minified at an angle, which is
       ordinary play, so the frame stands down rather than draw one. Same rule,
       and the same shape, as `s_cmpLinear` above.

       WHAT THIS TEST DOES NOT CATCH, said plainly: a device whose ceiling is
       below the knob. The producer cannot know this device's ceiling, and
       standing down for it means drawing no units at all rather than slightly
       differently filtered ones. */
    /* `atlasRgbAniso` IS THE RATIO the producer read off the knob, published
       on the list path, so a restore this lane runs for itself is held to the
       filter test. */
    if (h.restored && h.restoreFrames && h.atlasRgbAniso != s_twinAnisoWant) {
        if (!s_saidAniso) {
            s_saidAniso = 1;
            plog(d, "unit: the Classic++ restored atlas is published for %.1fx "
                    "anisotropic and this lane's sampler was built for %.1fx - the "
                    "knob changed after the sampler was made, and a sampler cannot "
                    "be rebuilt mid-frame, so this frame draws the base atlas "
                    "rather than differently filtered art "
                    "(the device applied %.1fx)",
                 (double)h.atlasRgbAniso, (double)s_twinAnisoWant, (double)s_twinAniso);
        }
        /* AND THE PENALTY IS THE TWIN, NOT THE PASS. Standing the whole frame
           down would make a knob edited mid-session -- `tagpu_classicpp.cfg` is
           re-read whenever its mtime moves -- draw NO UNIT AT ALL for the rest
           of the session. Dropping to the base atlas is the shipped fallback and
           is what `atlas_rgb_build`'s own header promises: "a device that will
           not give us 16 MB of RGBA8 loses restored frames rather than the
           pass". */
        h.restored = 0;
    } else s_saidAniso = 0;   /* the latch: the branch above falls through
                                 rather than returning, so without it its log
                                 line would fire EVERY frame */

    /* THE FOG IMAGE THE MAIN SET NAMES (`bind_main`): with none -- the device
       refused it -- the set would have a hole, so the frame stands down */
    if (!tagpu_vk_fog_view((int)slot, NULL)) goto standdown;
    s_fogW = fogW; s_fogH = fogH;

    /* ---- the slot is ours: the seam waited on fence[slot] at the top of this
       frame, so the submit that last used these buffers, these images and these
       descriptor sets has completed. ---- */
    if (!slot_build(d, s)) goto refuse;
    if (!atlas_build(d, h.atlasDim)) goto refuse;

    /* THE FRAME'S SHARED BLOCKS, THEN ONE BLOCK A UNIT, THEN ONE A MODEL, each
       at a device-accepted offset. The units' come in record order and the
       models' after every one of them (`ubase`), so the units' run is one
       whatever the models do. */
    ustride = align_up(UNIT_SZ, s_ualign);
    ubase = pass_bytes() + ustride * (VkDeviceSize)nbase;

    /* THE UNITS' SIZE FIRST, EXACTLY AS A FRAME WITH NO MODELS SIZES IT, and
       a failure there is the units' own: it refuses the pass as it always
       has. THE MODELS' SIZE SECOND, GROWN WITH THE UNITS' BUFFERS KEPT until
       the larger ones exist (`slot_grow`'s `keep`, and `realloc` keeps the
       draw list), so a failure there leaves the slot holding what the units
       need: no allocation the units need is ever lost to the models. It still
       costs the frame EVERY effect -- the effects pass draws none of a frame
       whose models this pass drops -- so the share is owed (`s_fxShort`) and
       the frames after it take back only their model records. Above
       the vertex staging, so a stand-down below is still safe. */
    if (tagpu_grow_stress()) s->ucap = s->pcap = 0;   /* the lever: rebuilt every frame */
    if (!slot_sized(d, s, ubase, poseBase, 0) || !draw_room(nbase)) goto refuse;
    if (!dropFx && nfxAll) {
        const VkDeviceSize fxBytes = ustride * (VkDeviceSize)nfxAll;
        if (!slot_sized(d, s, ubase + fxBytes, poseBytes, 1) ||
            !draw_room(nbase + nfxAll)) {
            if (!s_saidFxRoom) {
                s_saidFxRoom = 1;
                plog(d, "unit: the slot would not take %u effects models' blocks and "
                        "%u runs (%u KB) - this frame's effects are not drawn, its "
                        "units are, and the models are left out until every slot "
                        "takes them", nfxAll, nrun,
                     (unsigned)((fxBytes + (VkDeviceSize)nrun * 32 + 1023) >> 10));
            }
            s_fxShort = 1;
            s_fxShortU = fxBytes;
            s_fxShortP = (VkDeviceSize)nrun * 32;
            s_fxShortN = nfxAll;
            s_fxShortOk = 0;
            dropFx = 1;
            nrun = 0;
            poseBytes = poseBase;
            if (!nbase) { s_fxHold = 0; goto standdown; }
        } else s_saidFxRoom = 0;
    } else if (s_fxShort) {
        /* THE SHARE OWED, GROWN INTO THIS SLOT with the units' buffers kept
           as above, so a failure again costs nothing but the attempt. A slot
           that already holds it grows nothing; one whose units' growth has
           just replaced its buffers loses its bit until it holds it again.
           Only the slots this pass draws (`upload_draw`'s own bound) count. */
        const uint32_t n = d->slots < TAGPU_VK_SLOTS ? d->slots : TAGPU_VK_SLOTS;
        const unsigned all = (1u << n) - 1u;
        if (slot_sized(d, s, ubase + s_fxShortU, poseBase + s_fxShortP, 1) &&
            draw_room(nbase + s_fxShortN))
            s_fxShortOk |= 1u << slot;
        else
            s_fxShortOk &= ~(1u << slot);
        if ((s_fxShortOk & all) == all) { s_fxShort = 0; s_fxShortOk = 0; s_saidFxRoom = 0; }
    }
    /* THE POSE, ONE COPY OF EACH ARENA, laid out as tagpu_posebake.h states:
       rows, then the shaded words, then the visibility words, then the runs. */
    {
        size_t rb = (size_t)h.nrow * 16, fb = (size_t)h.nflag * sizeof(float);
        if (rb) {
            memcpy(s->pmap, h.rows, rb);
            memcpy(s->pmap + rb, h.flags, fb);
            memcpy(s->pmap + rb + fb, h.vis, fb);
        }
        if (nrun) memcpy(s->pmap + (size_t)poseBase, h.runs, (size_t)nrun * 32);
    }

    /* ---- what has to be uploaded this frame, and the staging to carry it ---- */
    stageNeed = 0;
    miss_begin();
    for (i = 0; i < h.nunit; i++) {
        const TAGPU_PDUREC* r = &h.units[i];
        if (r->fx) continue;                /* runs, not vertices */
        /* once a serial, not once a unit: `miss_first` has why */
        /* EVERY BUFFER THIS FRAME NAMES IS STAMPED HERE, before one is made: `vb_slot` then
           evicts none of them, so a buffer found now is found by its unit below. That is
           what the bake's side rests on -- an evicted buffer's stream is gone, and a unit
           that met the eviction of its own would have nothing to draw from. */
        {
            VBENT* eg = vb_find(r->geomSerial);
            VBENT* em = vb_find(r->matSerial);
            if (eg) eg->lastFrame = d->frame;
            else if (miss_first(r->geomSerial)) stageNeed += (VkDeviceSize)r->nvert * GEOM_STRIDE;
            if (em) em->lastFrame = d->frame;
            else if (miss_first(r->matSerial)) stageNeed += (VkDeviceSize)r->nvert * MAT_STRIDE;
        }
    }
    /* the table back to its keep, now that every buffer this frame names is stamped
       (`s_vbKeep` has why) */
    while ((unsigned)s_vbLive > s_vbKeep && vb_evict(d, d->frame)) {}
    /* THE ATLASES RESERVE NOTHING HERE: the base atlas has a staging buffer
       of its own (`base_upload`), and nothing is copied into the restored twin
       from the host -- the restorer paints it on the device. */
    if (stageNeed) {
        /* THE STAGING IS BOUNDED, WHATEVER THE FRAME BRINGS INTO VIEW (`s_band`, above): the
           slot's own when the streams fit it, the pass's one band buffer when they do not --
           a map of units zoomed out onto at once, every frame after the lane comes up -- or
           when the slot's came back smaller than they need. Banded streams are all on the
           device before this frame's draws are submitted. */
        banded = stageNeed > TAGPU_VK_STAGE_CAP ||
                 !tagpu_vk_stage_begin(d, &s->vstage, stageNeed, VSTAGE_FLOOR) ||
                 !tagpu_vk_stage_fits(&s->vstage, stageNeed);
        if (banded) {
            /* the slot's is not this frame's: the seam waited on fence[slot], so nothing
               submitted reads it */
            tagpu_vk_stage_drop(d, &s->vstage);
            if (!tagpu_vk_stage_begin_to(d, &s_band, stageNeed, VSTAGE_FLOOR, VBAND_CAP)) {
                short_note("the vertex band's map", 0, VSTAGE_FLOOR);
                goto refuse;
            }
            if (!tagpu_vk_stage_bufs_begin(d, &s_band)) {
                tagpu_vk_stage_drop(d, &s_band);      /* nothing was submitted from it */
                short_note("the banded upload's command buffer", 0, stageNeed);
                goto refuse;
            }
            bandCapKB = (unsigned)(s_band.cap >> 10);
            QueryPerformanceCounter(&bandT0);
        }
    } else if (s->vstage.buf) {
        /* nothing to upload this frame: give the staging back, as the feature
           pass gives its atlas staging back -- a settled scene holds none */
        tagpu_vk_stage_drop(d, &s->vstage);
    }

    kBase = 0; kFx = 0;
    for (i = 0; i < h.nunit; i++) {
        const TAGPU_PDUREC* r = &h.units[i];
        VBENT* g;
        VBENT* m;
        DRAW* w;
        uint32_t uoff;
        int j;

        /* AN EFFECTS MODEL: its runs, checked whole above against the copied
           arena, and nothing else to resolve -- no vertex buffer, no pose, no
           shadow, no wire. Counted apart from the units: the effects are all
           drawn or none of them are, and that is the hand-shake with the
           effects pass (`s_nfx` below), not the every-unit gate. Its window is
           the next of the models' own, after every unit's. */
        if (r->fx) {
            if (dropFx) continue;
            w = &s_draw[s_ndraw];
            memset(w, 0, sizeof *w);
            w->first = (uint32_t)r->first; w->count = (uint32_t)r->count;
            w->uoff = (uint32_t)(ubase + ustride * (VkDeviceSize)kFx++);
            w->rec = (uint32_t)i;
            w->fx = 1;
            w->shKind = TAGPU_PDSH_NONE;
            s_nfx++;
            s_ndraw++;
            continue;
        }
        uoff = (uint32_t)(pass_bytes() + ustride * (VkDeviceSize)kBase++);
        g = vb_find(r->geomSerial);
        m = vb_find(r->matSerial);

        /* THE BOUNDS, RE-CHECKED IN THIS FILE'S OWN TERMS. Each of these sizes
           an allocation or a memcpy, and a bound that lives in the file that
           produced the number is a bound only while both files are read
           together. */
        if (r->nvert < 1 || r->nvert > 262144) continue;
        if (r->count < 1 || r->first < 0 || r->first + r->count > r->nvert) continue;
        /* The pose slices are bounded here too: a unit whose slice does not
           lie inside the copied arenas is not drawn, and the every-unit-or-none
           gate refuses the frame. The shader's clamps then never bind on data
           that reached a draw. */
        if (r->npose < 1 || r->npose > TAGPU_PBMAXPIECE) continue;
        if ((size_t)r->rowOff + (size_t)r->npose * 3 > (size_t)h.nrow) continue;
        if ((r->flagOff & 3u) ||
            (size_t)r->flagOff + (size_t)((r->npose + 3) / 4) * 4 > (size_t)h.nflag)
            continue;

        /* STAMPED THE MOMENT THEY RESOLVE, AND NOT AFTER THE LOOP BELOW.
           `vb_slot` refuses to evict an entry stamped with the frame in hand,
           and that is the ONLY thing keeping this unit's two entries alive
           across its own second allocation. Stamped after the loop instead, a
           unit whose geometry
           is cached and whose material is not hands `vb_slot` its own geometry
           entry as the least recently drawn: `ret_push` retires the buffer,
           the entry is memset and handed back for the MATERIAL, and `g` and
           `m` now name the SAME entry. The `if (*e) continue` above would then
           leave `w->geom` and `w->mat` both pointing at it, and binding 0
           would fetch GEOM_STRIDE vertices out of the material upload, laid
           out at MAT_STRIDE -- every position wrong, and past the buffer's end
           whenever MAT_STRIDE is the smaller -- on a draw that still passes
           the every-unit-or-none gate because the unit WAS drawn. */
        if (g) g->lastFrame = d->frame;
        if (m) m->lastFrame = d->frame;

        for (j = 0; j < 2; j++) {
            VBENT** e = j ? &m : &g;
            unsigned serial = j ? r->matSerial : r->geomSerial;
            int st = j ? MAT_STRIDE : GEOM_STRIDE;
            const float* src;
            int nv = 0;
            VkDeviceSize bytes, stageOff = 0;
            unsigned char* staged = NULL;
            VkBufferCopy cp;
            if (*e) continue;
            /* THE MIRROR IS ASKED FOR WITH THE SERIAL, at the instant of the
               read and by the module that owns it -- tagpu_posebake.h. A type
               whose entry has been evicted and re-baked answers NULL, and this
               unit is then simply not drawn, which the caster census turns into
               a refusal of the whole map.

               NO BUFFER HERE AND NO STREAM THERE is an entry the bake could not give a
               stream (a refused malloc), or one dropped since the record was made: a table
               torn down with the lane told the bake so when it was built again. Saying so
               drops the entry, and the next frame bakes it again. */
            src = j ? tagpu_posebake_mat_mirror((const TAGPU_PBMAT*)r->mat, serial, &nv)
                    : tagpu_posebake_geom_mirror((const TAGPU_PBGEOM*)r->geom, serial, &nv);
            if (!src) {
                if (j) tagpu_posebake_mat_lost((const TAGPU_PBMAT*)r->mat, serial);
                else   tagpu_posebake_geom_lost((const TAGPU_PBGEOM*)r->geom, serial);
                break;
            }
            if (nv != r->nvert) break;
            bytes = (VkDeviceSize)nv * st;
            /* THE COPY IS BOUNDED BY THE ALLOCATION IT GOES INTO, and not by
               the pre-pass that sized it: the mapped capacity is the number
               that is a fact, whatever the sum above came to.

               IT IS TAKEN BEFORE `vb_slot`, NOT AFTER, and that placement is
               the whole of it: `vb_slot` RETIRES the buffer it evicts and
               memsets the entry before handing it back, so a `break` below it
               would leave `g` or `m` pointing at a zeroed entry -- non-NULL,
               so the `if (!g || !m) continue` below lets the unit through, and
               `w->geom` would be VK_NULL_HANDLE on a recorded draw. Breaking
               here consumes nothing: the pointer is still NULL, the unit is
               not drawn, and the every-unit-or-none gate turns that into a
               refused frame. */
            if (!banded) {
                staged = tagpu_vk_stage_take(&s->vstage, bytes, 4, &stageOff);
                if (!staged) break;
            }
            *e = vb_slot(d, d->frame);
            if (!*e) {
                if (!s_saidVbFull) {
                    s_saidVbFull = 1;
                    plog(d, "unit: the per-type vertex buffer table has no room for "
                            "another buffer - nothing drawn this frame (%d live and "
                            "%u retiring of %u, VB_MAX %d)",
                         s_vbLive, s_nret, s_vbAlloc, VB_MAX);
                }
                break;
            }
            if (!mk_buffer(d, bytes,
                           VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                           VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                           VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                           &(*e)->buf, &(*e)->mem, NULL)) {
                vb_release(*e);
                goto refuse;
            }
            (*e)->serial = serial;
            (*e)->size = bytes;
            (*e)->ent = j ? r->mat : r->geom;
            (*e)->mat = j;
            vb_link(*e);
            room_say();
            /* STAMPED AT CREATION, not only when the unit is finally drawn. The
               copy below is already recorded into `cb`, so an entry left at
               frame 0 could be chosen by `vb_slot` for the NEXT unit of this
               same frame -- `vb_slot` skips only entries this frame has
               touched. The retire would still keep the buffer alive (nothing is
               destroyed until every slot has turned over), so this is not a
               use-after-free; it is a buffer uploaded and then immediately
               thrown away, which is worth one store to prevent. */
            (*e)->lastFrame = d->frame;
            if (banded) {
                /* the entry is linked and its bytes are in a band not yet submitted: the
                   flush below the loop is what makes the link true, and a device that fails
                   one takes the table with the lane */
                if (tagpu_vk_stage_bufs_put(d, &s_band, (*e)->buf, src, bytes) < 0) {
                    short_note("a banded vertex upload", 0, bytes);
                    goto refuse;
                }
                bandBytes += bytes;
                bandStreams++;
                anyUpload = 1;
            } else {
                memcpy(staged, src, (size_t)bytes);
                memset(&cp, 0, sizeof cp);
                cp.srcOffset = stageOff; cp.dstOffset = 0; cp.size = bytes;
                vkCmdCopyBuffer(cb, s->vstage.buf, (*e)->buf, 1, &cp);
                anyUpload = 1;
            }
            /* THE BYTES ARE OUT OF THE BAKE'S STREAM -- in the staging or the band, by a
               memcpy that has returned -- and this table holds the buffer they go to, so
               the bake may free it (tagpu_posebake.h, A STREAM IS HELD UNTIL IT IS SENT).
               A frame refused below takes the table with the lane, and the next finds
               neither, which is the case above. */
            if (j) tagpu_posebake_mat_sent((const TAGPU_PBMAT*)r->mat, serial);
            else   tagpu_posebake_geom_sent((const TAGPU_PBGEOM*)r->geom, serial);
        }
        if (!g || !m) continue;     /* both are stamped above, either way */

        w = &s_draw[s_ndraw];
        w->geom = g->buf; w->mat = m->buf;
        w->first = (uint32_t)r->first; w->count = (uint32_t)r->count;
        w->uoff = uoff;
        w->rec = (uint32_t)i;
        w->ghost = r->ghost ? 1 : 0;
        w->fx = 0;
        w->casts = (h.depthOn && r->casts) ? 1 : 0;
        if (w->casts) s_ncast++;
        /* THE HARD SHADOW, AND THE ONE PLACE THIS FILE REFUSES IT. `s_shOk` is
           the pipelines; everything else was decided by the producer and
           resolved into a range there. A unit whose kind is NONE, or whose
           range came out empty, simply has no shadow draw -- it is not a reason
           to refuse the unit or the frame. */
        w->shKind = s_shOk ? r->shKind : TAGPU_PDSH_NONE;
        w->shFirst = (uint32_t)r->shFirst;
        w->shCount = (uint32_t)r->shCount;
        /* AND THE RANGE IS BOUNDED AGAINST THE BUFFER THIS DRAW READS, which
           was sized from `r->nvert` a few lines up. The body range is trusted
           because the bake lays both down together; this one is checked because
           it is a SECOND range out of the same buffer and the two arrive from
           different fields, so a mismatch would read past the allocation rather
           than draw the wrong triangles. Costs two compares a unit. */
        if (r->shFirst < 0 || r->shCount < 0 ||
            r->shFirst + r->shCount > r->nvert) w->shKind = TAGPU_PDSH_NONE;
        if (w->shCount == 0) w->shKind = TAGPU_PDSH_NONE;
        /* A NANOFRAME STRUCTURE'S SLANT NEEDS ITS HOLE: without it the slant
           shows through every pixel the build has erased, where the engine
           shows bare ground (`build_nano_pipelines`) */
        w->nano = r->nanoOn ? 1 : 0;
        if (w->nano && w->shKind == TAGPU_PDSH_SLANT && !s_holeOk) w->shKind = TAGPU_PDSH_NONE;
        if (w->shKind == TAGPU_PDSH_SLANT)    s_nslant++;
        else if (w->shKind == TAGPU_PDSH_SIL) s_nsil++;
        /* THE WIRE'S RANGE, BOUNDED THE SAME WAY AND FOR THE SAME REASON: a
           third range out of the one bake, from its own two fields, read by WVS
           out of the buffers this unit's body draws from, one pair an
           instance, so the pairs it reads lie inside `r->nvert`. An
           out-of-range one loses the outline, never the unit. */
        w->wireFirst = 0;
        w->wireCount = 0;
        w->wireKi[0] = w->wireKi[1] = 0;
        w->wireKf[0] = w->wireKf[1] = 0.0f;
        if (s_pipeWire && !(r->wireFirst < 0 || r->wireCount < 2 ||
                             r->wireFirst + r->wireCount > r->nvert) &&
            wire_anchor(&h, r, w->wireKi, w->wireKf)) {
            w->wireFirst = (uint32_t)r->wireFirst;
            w->wireCount = (uint32_t)r->wireCount / 2u;
        }
        if (w->wireCount) s_nwire++;
        s_ndraw++;
    }

    /* THE LAST BAND, BEFORE ANYTHING BELOW CAN RETURN. Every entry the loop linked answers
       `vb_find` from now on, so its bytes must be on the device on every path that keeps the
       table: nothing between the first put and here leaves the function but `refuse`, whose
       teardown empties the table. The copies ran in submits of their own, ahead of this
       frame's command buffer and each waited on; the barrier below orders this frame's
       vertex reads after them as it does after the in-frame copies.

       THE BAND BUFFER GOES BACK HERE, and only here: every band that read it has been waited
       on. A band the device failed may still be reading it, so the paths to `refuse` leave
       it for the teardown, which frees it behind the device's idle. */
    if (banded) {
        LARGE_INTEGER t1, hz;
        if (tagpu_vk_stage_bufs_end(d) < 0) {
            short_note("a banded vertex upload's last band", 0, bandBytes);
            goto refuse;
        }
        tagpu_vk_stage_drop(d, &s_band);
        QueryPerformanceCounter(&t1);
        QueryPerformanceFrequency(&hz);
        /* a frame that sized bands for streams the bake then had none of sent nothing */
        if (bandStreams)
            plog(d, "unit: %u vertex stream(s), %.1f MB, came into view on one frame and went "
                    "up in bands through %u KB of staging - a wait of %u ms in this frame",
                 bandStreams, (double)bandBytes / 1048576.0, bandCapKB,
                 (unsigned)((t1.QuadPart - bandT0.QuadPart) * 1000 /
                            (hz.QuadPart ? hz.QuadPart : 1)));
    }

    /* ONE BARRIER FOR EVERY VERTEX BUFFER WRITTEN THIS FRAME, AND IT IS
       RECORDED BEFORE THE GATE BELOW CAN RETURN. A buffer created this frame
       has no prior access to order against, so the hazard is this transfer
       against the reads the caster draw and the body draw are about to make
       out of the SAME command buffer -- one TRANSFER_WRITE ->
       VERTEX_ATTRIBUTE_READ dependency whatever the count.

       A banded copy ran in an earlier submit, and a fence that signalled says it
       completed, not that a later submit's vertex reads see it: the barrier's first scope
       reaches commands submitted before it, so the one barrier covers both roads.

       IT MUST NOT SIT BELOW THE EVERY-UNIT-OR-NONE GATE. That gate returns
       without drawing, but the copies are already in `cb` and `cb` is submitted
       either way, and the buffers stay in the table with their serials -- so a
       LATER frame finds them, uploads nothing, sets no `anyUpload`, and reads
       vertices that no barrier ever ordered against the write that filled them.
       Recording it here costs one barrier on a frame that draws nothing and
       closes that for good. */
    if (anyUpload) {
        mb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        mb.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT;
        vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, 0,
                             1, &mb, 0, NULL, 0, NULL);
    }

    /* THE EFFECTS, ALL OR NONE: checked whole above, so a frame that kept its
       models has a draw for every one and a frame that dropped them has none.
       `s_nfx` short of the records carried is what tells the effects pass to
       draw none of their sprites either (it asks `tagpu_vk_unit_fx_count`,
       which answers `s_nfx`). */
    fxDrawn = s_nfx;
    if (s_nfx != nfxAll) {
        if (!s_saidFxShort) {
            s_saidFxShort = 1;
            plog(d, "unit: %u of %u effects models could be drawn this frame - "
                    "no effect is drawn while that is true", s_nfx, nfxAll);
        }
        s_nfx = 0;
    } else s_saidFxShort = 0;

    /* EVERY UNIT OR NONE. A frame drawn with one type missing is a frame the
       A/B reports as a port failure, and the shadow map would be missing a
       caster besides. The effects models were settled above. */
    if (s_ndraw - fxDrawn != nbase) {
        if (!s_saidShort) {
            s_saidShort = 1;
            plog(d, "unit: %u of %d posed units could be drawn this frame - the "
                    "rest have no bake mirror (a type evicted and re-baked). "
                    "Nothing drawn while that is true",
                 s_ndraw, h.nunit);
        }
        s_ndraw = 0; s_ncast = 0; s_nsil = 0; s_nslant = 0; s_nwire = 0; s_nfx = 0;
        return 0;
    }

    s_saidShort = 0;

    /* A FRAME WITH NO STAGING IS SKIPPED, NOT REFUSED: the atlas this frame
       samples has not reached the device, and the next frame sends it. It
       is below the vertex staging, so it returns without freeing the slot -- the
       rule `standdown` states -- exactly as the every-unit-or-none gate above
       does. */
    switch (base_upload(d, cb, s, &h)) {
    case -1: goto refuse;
    case 0:
        s_ndraw = 0; s_ncast = 0; s_nsil = 0; s_nslant = 0; s_nwire = 0; s_nfx = 0;
        return 0;
    default: break;
    }

    /* THE REQUEST, AFTER THE BASE EXISTS. `restore_want` reads `s_bView`, and
       the upload above is what fills it -- so asking earlier would ask over an
       image with no contents and paint undefined texels over the art. What a
       stand-down from below this point would risk is recorded at `standdown`,
       because that is where the hazard is. */
    restore_want(d, &h);

    /* CAN THIS FRAME DRAW RESTORED? DECIDED HERE, AFTER THE UPLOAD AND AFTER
       `restore_want`, for tagpu_vk_feat.c's reason: `restore_want` can take the
       twin away in this very frame -- a new generation, the list dying, the
       base atlas or the twin moving, a failed job -- and `s_arHave`, which
       each of those clears, is what `bind_main` names binding 41 from. Read
       here, the flag and the binding are one fact.

       AN UNPAINTED TWIN DRAWS THE BASE ATLAS, it does not stand the frame
       down. There is no painted twin until a job exists and has painted, and
       the job is made by the `restore_want` above; a stand-down here, with
       five one-way `s_rjTried` latches in it, would blank every unit for the
       rest of the SESSION on any restorer refusal, and -- because every
       generation blanks the twin (`restore_want` clears `s_arHave` on each
       one) -- for the length of a repaint on every level boundary, recycle
       and map change.

       NOTHING ELSE DRAWS THESE UNITS: `render_vk.c` is the only caller of
       `tagpu_overlay_draw`. The base atlas is not a disagreement with
       anybody, it is Classic++ restore off for one frame. A bound on what
       the flag may promise, not a timing fix. */
    if (h.restored && !(s_arView && h.restoreFrames && s_arHave)) {
        if (!s_saidRestored) {
            s_saidRestored = 1;
            plog(d, "unit: a Classic++ restore is armed and this lane's twin is not "
                    "painted yet - drawing the base atlas until it is");
        }
        h.restored = 0;
    } else s_saidRestored = 0;

    /* THE BLOCKS, WRITTEN ONCE THE FLAG IS FINAL: the fragment stage's shared
       blocks carry `uRestored`. One `Unit` block per draw, at the offset the
       draw loop gave it and every stage binds from (`uoff`), so the writer and
       the draws cannot name different blocks. Every unit passed the
       every-unit-or-none gate above, and a frame that dropped its models has
       no draw, and no block, for them. */
    pass_blocks(s->umap, &h);
    for (k = 0; k < s_ndraw; k++) {
        const DRAW* w = &s_draw[k];
        const TAGPU_PDUREC* r = &h.units[w->rec];
        int base[3];
        if (w->fx) {
            /* its first run, after the rows and both word sections
               (tagpu_posedraw.h `runs`) */
            base[0] = (int)(h.nrow + h.nflag / 2 + (unsigned)r->first * 2u);
            base[1] = base[2] = 0;
            unit_block(s->umap + w->uoff, r, base, w);
            continue;
        }
        base[0] = (int)r->rowOff;
        base[1] = (int)(h.nrow + r->flagOff / 4);
        base[2] = (int)(h.nrow + h.nflag / 4 + r->flagOff / 4);
        unit_block(s->umap + w->uoff, r, base, w);
    }

    /* THE TWO SMALL IMAGES, per slot, so the one-line invariant covers them:
       UNDEFINED in, because the whole of each is re-sent every frame and there
       are therefore no contents to preserve and no layout to carry. */
    memcpy(s->smallMap + SMALL_PALOFF, h.pal, 256 * 4);
    memcpy(s->smallMap + SMALL_SHKOFF, h.shadeK, SMALL_SHKBYTES);

    img_barrier(cb, s->pal, VK_IMAGE_ASPECT_COLOR_BIT, 1,
                VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0,
                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
    img_barrier(cb, s->shk, VK_IMAGE_ASPECT_COLOR_BIT, 1,
                VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0,
                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
    copy_rect(cb, s->smallStage, SMALL_PALOFF, s->pal, 0, 256, 1);
    copy_rect(cb, s->smallStage, SMALL_SHKOFF, s->shk, 0, TAGPU_R3D_SHK_W, TAGPU_R3D_SHK_H);
    img_barrier(cb, s->shk, VK_IMAGE_ASPECT_COLOR_BIT, 1,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
    img_barrier(cb, s->pal, VK_IMAGE_ASPECT_COLOR_BIT, 1,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);

    dummies_ready(d, cb);

    s_scissorOn = h.scissorOn;
    s_vpL = h.vpL; s_vpT = h.vpT; s_vw = h.vw; s_vh = h.vh;
    s_gw = h.gw; s_gh = h.gh;       /* the frame those four are measured in */
    s_ss = h.ss >= 1.0f ? (int)(h.ss + 0.5f) : 1;
    s_shadowOn = h.shadowOn;

    /* THE A/B FRAME IS CLAIMED LAST, AFTER EVERY REASON NOT TO DRAW IS PAST. A
       frame claimed and then not drawn would have the seam capture a bare
       clear, and a diff against another build's capture would report every
       unit pixel as differing: a failure of this pass that is really a failure
       of the capture. */
    s_abFrame = h.ab;
    s_drawThis = 1;
    /* and the A/B frame's wire, as tagpu_line.h's line list: every edge in
       draw order, in its unit's colour, placed on the CPU by `wire_ref` -- the
       reference tools/line-oracle.py holds the device's ends to */
    if (h.ab) {
        const int ss = line_ss(&h);
        unsigned wireFar = 0;
        FILE* f = tagpu_line_list_open("posedraw", (int)(h.gw + 0.5f) * ss,
                                       (int)(h.gh + 0.5f) * ss, ss);
        for (k = 0; k < s_ndraw; k++) {
            const DRAW* w = &s_draw[k];
            if (w->wireCount) wire_ref(f, &h, &h.units[w->rec], w, &wireFar);
        }
        if (f) fclose(f);
        if (wireFar)
            plog(d, "unit: the A/B frame has %u nanoframe wire edge(s) past the line "
                    "bound (tagpu_line.h) - not drawn", wireFar);
    }
    s_poseBytes = poseBytes;
    return 1;


standdown:
    /* NOT A REFUSAL OF THE PASS: a frame this pass will not draw, and the slot
       given back because the next one may not draw either.

       SAFE ONLY ABOVE THE STAGING -- a property of every caller, not of this
       label. Every `goto standdown` is above the vertex staging's
       `tagpu_vk_stage_begin`, so no copy out of `s->vstage` has been recorded
       when control reaches here. Below it:

         by the time control is below it, the vertex loop has
         memcpy'd every missing type's streams into `s->vstage` and recorded a
         `vkCmdCopyBuffer` out of it for each. `cb` is submitted whether this
         pass draws or not, so those copies WILL run -- and `slot_free` here is
         `tagpu_vk_stage_drop(&s->vstage)`, the SOURCE buffer of copies the GPU has not
         executed yet.

       What that looks like, because the shape is worth recognising rather than
       the rule reciting: each entry's `serial` is set at RECORD time, so after
       the lost copy `vb_find` answers a hit for a type whose device buffer
       never received its vertices, and every later frame draws that type from
       undefined contents until the entry is evicted.

       SO: a new stand-down added BELOW the vertex staging must `return 0` without
       freeing the slot -- never `goto standdown`. */
    if (s_state == ST_READY) slot_free(d, s);
    return 0;

refuse:
    /* NOTHING IS DESTROYED HERE, AND THAT IS THE WHOLE POINT. This is the
       middle of a frame. The seam waited on fence[slot] ALONE, so every OTHER
       slot's submit is still executing against this pass's pipelines, its
       descriptor pool, its shared atlas and its per-slot buffers -- and `cb`,
       which this function has already recorded uploads into, is submitted
       whether this pass draws or not. Destroying any of it from here is a
       use-after-free on the FIRST refusal, not a rare one. So the pass stops
       drawing at once and OWES a teardown; the seam brings the lane down at the top of a
       later frame, behind the vkDeviceWaitIdle that makes "no submit names
       these objects" a fact rather than a hope. */
    plog(d, "unit: slot %u would not take this frame's resources - the pass "
            "stops drawing and owes a teardown", (unsigned)slot);
    if (s_short.call)
        plog(d, "unit: the refused request: %s of %u KB answered %ld", s_short.call,
             (unsigned)(s_short.bytes >> 10), s_short.answer);
    else
        plog(d, "unit: the refused request was no buffer's (an image, a set or a view)");
    s_short.call = NULL;
    refuse_job(d);
    s_state = ST_REFUSED;
    s_downOwed = 1;
    s_ndraw = 0; s_ncast = 0; s_drawThis = 0;
    s_nsil = 0; s_nslant = 0; s_nwire = 0; s_nfx = 0;
    return 0;
}

/* THE UPLOAD THIS PASS OWES ON A FRAME IT DID NOT MAKE ONE --
   tagpu_vk_feat.c's `atlas_owed`, which has the argument, and sharper here:
   this pass has a hand-over only while a unit or a build ghost is posed, so a
   frame whose every unit waits on the allowance has none, and would never
   upload the tiles in the way. After `upload_draw`, so every `slot_free` and
   `standdown` of this frame is behind it: the staging it records a copy out
   of lives until this slot's next frame. */
static void atlas_owed(const TAGPU_VKPASS* d, VkCommandBuffer cb, uint32_t slot)
{
    TAGPU_PDHAND h;
    if (s_state != ST_READY || s_downOwed || !s_bImg || s_upFrame == d->frame) return;
    if (slot >= d->slots || slot >= TAGPU_VK_SLOTS) return;
    if (!tagpu_posedraw_atlas_owed()) return;
    memset(&h, 0, sizeof h);
    if (!tagpu_posedraw_atlas_hand(&h) || !h.pal || h.atlasDim != s_atDim) return;
    if (base_upload(d, cb, &s_slot[slot], &h) < 0) {
        plog(d, "unit: the owed atlas upload failed on the device - the pass stops "
                "drawing and owes a teardown");
        refuse_job(d);
        s_state = ST_REFUSED;
        s_downOwed = 1;
    }
}

int tagpu_vk_unit_upload(const TAGPU_VKPASS* d, VkCommandBuffer cb, uint32_t slot)
{
    const int r = upload_draw(d, cb, slot);
    atlas_owed(d, cb, slot);
    return r;
}

int tagpu_vk_unit_casters(void)
{
    return (s_state == ST_READY && s_drawThis) ? (int)s_ncast : 0;
}

int tagpu_vk_unit_cast(const TAGPU_VKPASS* d, VkCommandBuffer cb, uint32_t slot,
                       VkRenderPass rp)
{
    VkDeviceSize zero = 0;
    unsigned i, drew = 0;

    if (s_state != ST_READY || !s_drawThis || !s_ncast) return 0;
    if (slot >= d->slots || slot >= TAGPU_VK_SLOTS) return 0;

    if (!s_pipeCast || s_castRp != rp) {
        if (s_pipeCast) { vkDestroyPipeline(d->dev, s_pipeCast, NULL); s_pipeCast = VK_NULL_HANDLE; }
        if (!build_cast_pipeline(d, rp)) {
            plog(d, "unit: the caster pipeline would not build against the "
                    "shadow pass's render pass - the map is incomplete and the "
                    "pass says so rather than leaving a caster out of it");
            s_castRp = VK_NULL_HANDLE;
            return -1;
        }
        s_castRp = rp;
    }

    /* THE CASTER SET, WRITTEN HERE, and this is the one place in this file that
       writes a descriptor outside `prepare`. It is legal for the same reason
       `prepare`'s is: the seam waited on fence[slot], so nothing of ours is in
       flight for this slot and no submitted command buffer names this set.
       What it may NOT name is an image, and it names none -- see the file
       header on why the map itself is out of reach at this instant. */
    {
        VkDescriptorBufferInfo bi[3];
        VkWriteDescriptorSet wr[3];
        memset(bi, 0, sizeof bi); memset(wr, 0, sizeof wr);
        bi[0].buffer = s_slot[slot].ubuf; bi[0].offset = 0; bi[0].range = VPASS_SZ;
        bi[1].buffer = s_slot[slot].pbuf; bi[1].offset = 0; bi[1].range = s_poseBytes;
        bi[2].buffer = s_slot[slot].ubuf; bi[2].offset = 0; bi[2].range = UNIT_SZ;
        wr[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        wr[0].dstSet = s_slot[slot].dsCast; wr[0].dstBinding = 0;
        wr[0].descriptorCount = 1;
        wr[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        wr[0].pBufferInfo = &bi[0];
        wr[1] = wr[0]; wr[1].dstBinding = 1; wr[1].pBufferInfo = &bi[1];
        wr[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        wr[2] = wr[0]; wr[2].dstBinding = 2; wr[2].pBufferInfo = &bi[2];
        vkUpdateDescriptorSets(d->dev, 3, wr, 0, NULL);
    }

    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_pipeCast);
    for (i = 0; i < s_ndraw; i++) {
        const DRAW* w = &s_draw[i];
        VkBuffer vbs[2];
        VkDeviceSize offs[2];
        uint32_t dyn[2];
        if (!w->casts) continue;
        dyn[0] = (uint32_t)vp_off(VP_CAST);
        dyn[1] = w->uoff;
        vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_ploCast,
                                0, 1, &s_slot[slot].dsCast, 2, dyn);
        vbs[0] = w->geom; vbs[1] = w->mat;
        offs[0] = zero;   offs[1] = zero;
        vkCmdBindVertexBuffers(cb, 0, 2, vbs, offs);
        vkCmdDraw(cb, w->count, 1, w->first, 0);
        drew++;
    }
    return (int)drew;
}

/* Point this slot's main set at everything it samples, as those things stand
   NOW. On every prepare, and that is the point: it is the one instant the
   seam's fence proves this set is not in use, so another pass's image -- the
   shadow map, the scaffold -- is picked up here rather than by a write that
   would reach a set some other frame is still reading. */
static void bind_main(const TAGPU_VKPASS* d, uint32_t slot)
{
    SLOT* s = &s_slot[slot];
    VkDescriptorBufferInfo bi[5];
    VkDescriptorImageInfo ii[8];
    VkWriteDescriptorSet wr[13];
    static const uint32_t bufBinding[5] = { 0, 1, 2, 32, 33 };
    VkImageView shadow = tagpu_vk_shadow_view(d->frame, slot);
    VkImageView scaf = tagpu_vk_scaffold_view(d->frame, slot);
    int i, n = 0;

    memset(bi, 0, sizeof bi); memset(ii, 0, sizeof ii); memset(wr, 0, sizeof wr);
    if (!shadow) shadow = s_dumDepthView;
    if (!scaf) scaf = s_dumView;

    /* every uniform range starts at byte 0: the bind's dynamic offsets say
       which block of the buffer each binding reads (`build_layouts`) */
    bi[0].buffer = s->ubuf; bi[0].offset = 0; bi[0].range = VPASS_SZ;
    bi[1].buffer = s->pbuf; bi[1].offset = 0; bi[1].range = s_poseBytes;
    bi[2].buffer = s->ubuf; bi[2].offset = 0; bi[2].range = UNIT_SZ;
    bi[3].buffer = s->ubuf; bi[3].offset = 0; bi[3].range = FPASS_SZ;
    bi[4].buffer = s->ubuf; bi[4].offset = 0; bi[4].range = UNIT_SZ;
    for (i = 0; i < 5; i++) {
        wr[n].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        wr[n].dstSet = s->dsMain;
        wr[n].dstBinding = bufBinding[i];
        wr[n].descriptorCount = 1;
        wr[n].descriptorType = i == 1 ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER
                                      : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        wr[n].pBufferInfo = &bi[i];
        n++;
    }

    /* 40 uPal, 41 uAtlasRGB, 42 uScaf, 43 uFogSrc, 44 uShadowCmp,
       45 uShadowRaw, 46 uBase, 47 uShadeK -- the order
       inc/spirv/tagpu_native.spv.h prints for tagpu_native::FS.
       BINDING 41 IS uAtlasRGB AND IT NAMES THE RESTORED TWIN'S OWN IMAGE.
       The fragment stage reads it on the `uRestored == 1` branch, which this
       pass draws. It FALLS BACK to the base atlas's view when there is no
       painted restored image, and that is not a picture: a descriptor must be
       VALID for the set to be bound, naming the image already here costs no
       memory and no second object, and `upload` clears `uRestored` on every
       frame the fallback is in place. */
    ii[0].sampler = s_samp; ii[0].imageView = s->palView;
    /* THE RESTORED TWIN TAKES ITS OWN SAMPLER WITH ITS OWN VIEW. The fallback
       is the base image AND the nearest sampler together, the pair binding 46
       names, and it only ever stands in on frames `uRestored` is 0 on. */
    /* `s_arHave`, NOT JUST `s_arView` -- A LAYOUT QUESTION BEFORE A PICTURE
       ONE. `mk_image` creates the twin UNDEFINED and
       only the restorer's own job transitions it; on a path where the image is
       made and no job ever runs it stays UNDEFINED, and naming it here with
       `imageLayout = SHADER_READ_ONLY_OPTIMAL` is a descriptor-layout mismatch
       on a statically-used binding. `s_arHave` comes from
       `painted > 0`, so testing it is exactly "this image has left UNDEFINED",
       and `upload` decides `uRestored` from the same pair after the last
       change it can make this frame (`restore_want`) -- which makes the flag
       and this descriptor agree BY CONSTRUCTION rather than by a refusal placed
       somewhere else. `tagpu_vk_terr.c` `shared_bind` gives the whole
       argument, for its binding 41. */
    ii[1].sampler   = (s_arView && s_arHave) ? s_sampTwin : s_samp;
    ii[1].imageView = (s_arView && s_arHave) ? s_arView   : s_bView;
    /* BINDING 42 NAMES THE REAL OVERLAY WHEN THERE IS ONE, even though this
       pass refuses every frame that samples it (see `upload`): the mechanism
       is what the next landing needs, and a descriptor that names the actual
       image is the one that will still be right when the `gl_FragCoord`
       question is answered. Until then it is a valid descriptor nothing
       reads. */
    ii[2].sampler = s_samp; ii[2].imageView = scaf;
    /* the slot's fog image (tagpu_vk_fog.h), live: `upload` stood the frame
       down without one, and this is the slot's own prepare, after the seam's
       tagpu_vk_fog_prepare for the same slot */
    ii[3].sampler = s_samp; ii[3].imageView = tagpu_vk_fog_view((int)slot, NULL);
    ii[4].sampler = s_sampCmp; ii[4].imageView = shadow;
    ii[5].sampler = s_samp;    ii[5].imageView = shadow;
    /* the base with the NEAREST sampler: one engine texel per fetch, and the
       key's alpha 0 never blended into a neighbour */
    ii[6].sampler = s_samp;    ii[6].imageView = s_bView;
    ii[7].sampler = s_samp;    ii[7].imageView = s->shkView;
    for (i = 0; i < 8; i++) {
        ii[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        wr[n].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        wr[n].dstSet = s->dsMain;
        wr[n].dstBinding = (uint32_t)(40 + i);
        wr[n].descriptorCount = 1;
        wr[n].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        wr[n].pImageInfo = &ii[i];
        n++;
    }
    vkUpdateDescriptorSets(d->dev, (uint32_t)n, wr, 0, NULL);
}

int tagpu_vk_unit_prepare(const TAGPU_VKPASS* d, VkCommandBuffer cb, uint32_t slot)
{
    (void)cb;
    /* THIS FRAME'S ANSWER TO THE EFFECTS PASS, "none" until the one path
       below that draws (tagpu_vk_unit_fx_count) */
    s_fxFrame = d->frame;
    s_fxWill = -1;
    if (s_state != ST_READY || !s_drawThis) return 0;
    if (slot >= d->slots || slot >= TAGPU_VK_SLOTS) return 0;

    /* A UNIT DRAWN AGAINST A MAP NEEDS THIS FRAME'S MAP. If the hand-over's
       `uShadowOn` is 1 and this frame's map is not complete, every shadowed
       fragment would sample a map that is not this frame's. The terrain pass
       stands down on exactly this. */
    if (s_shadowOn && !tagpu_vk_shadow_ready(d->frame)) {
        if (!s_saidShadow) {
            s_saidShadow = 1;
            plog(d, "unit: these units are drawn against a cast-shadow map "
                    "and the Vulkan lane has none this frame - nothing drawn "
                    "while that is true");
        }
        s_drawThis = 0;
        s_abFrame = 0;
        return 0;
    }
    s_saidShadow = 0;

    /* The compare sampler is checked in `upload`, which is the only instant a
       refusal for it can still reach the census -- see the block there. */

    bind_main(d, slot);
    s_fxWill = (int)s_nfx;
    s_fxHold = 0;
    return 1;
}

int tagpu_vk_unit_fx_count(unsigned frame)
{
    return s_fxFrame == frame ? s_fxWill : -1;
}

/* FOUR ANSWERS OF NO, AND BETWEEN THEM A STAND-DOWN COSTS AT MOST ONE FRAME
   OF EFFECTS. The pass cannot draw models at all (refused, owed a teardown,
   no effects pipeline). The frame's own state will stand it down
   (`frame_down` on the forecast): known before the gather, so no frame is
   lost to it. A slot would not grow by the models' share (`s_fxShort`): that
   frame's effects were lost, and until every slot holds the share only the
   records that carry a model are taken back. Or the last hand-over was not
   drawn (`s_fxHold`) for any other reason: likewise, until the pass draws a
   hand-over again. The header states what a view of models alone costs.
   RENDER THREAD, before `upload_draw` of the same frame, so the hold and
   the share are the previous frame's. */
int tagpu_vk_unit_fx_ready(const TAGPU_VKFXASK* q)
{
    if (!q || s_state == ST_REFUSED || s_downOwed || s_fxShort) return 0;
    if (s_state == ST_READY && (s_pipeFx == VK_NULL_HANDLE || s_fxHold)) return 0;
    return frame_down(q->shadowOn, q->otherDraws, q->fogWant, q->fogCarried, q->scafOn,
                      mirrors_there(q->atlas, q->atlasDim, q->pal, q->shadeK)) == FD_DRAW;
}

/* the world scissor, the viewport rect itself rather than its vertical
   mirror: this pass's framebuffer row 0 is the game frame's top row
   (tagpu_vk_feat.c argues it at length). Getting it wrong shows
   up as the world clipped against the wrong edge rather than as anything
   subtle. */
static void unit_scissor(uint32_t w, uint32_t h, VkRect2D* sc)
{
    int x = 0, y = 0, cw = (int)w, ch = (int)h;
    /* AND IT IS SCALED, by the attachment's extent over the game frame's, for
       the same reason tagpu_vk_feat.c's is: the rect arrives in GAME-FRAME
       pixels -- it is the viewport rect the gather hands over -- while this
       pass's viewport covers the whole attachment and its vertex shader
       divides by `uGame`. At the 1:1 sizes an A/B is run at the two are the
       same number, so a measurement there cannot see this; the
       Vulkan window tracks the client rect, which need not match the game
       frame. Unscaled, a 640x480 game frame in a 1920x1080 window
       clips every unit to the left third of the bottom quarter of the world. */
    float sx = s_gw > 0.0f ? (float)w / s_gw : 1.0f;
    float sy = s_gh > 0.0f ? (float)h / s_gh : 1.0f;
    if (s_scissorOn && s_vw > 0 && s_vh > 0) {
        int ytop = (int)((float)s_vpT * sy + 0.5f);
        x  = (int)((float)s_vpL * sx + 0.5f);
        cw = (int)((float)s_vw  * sx + 0.5f);
        ch = (int)((float)s_vh  * sy + 0.5f);
        y  = ytop;                      /* NOT mirrored: see above  */
    }
    if (x < 0) { cw += x; x = 0; }
    if (y < 0) { ch += y; y = 0; }
    if (x > (int)w) x = (int)w;
    if (y > (int)h) y = (int)h;
    if (cw < 0) cw = 0;
    if (ch < 0) ch = 0;
    if (x + cw > (int)w) cw = (int)w - x;
    if (y + ch > (int)h) ch = (int)h - y;
    sc->offset.x = x; sc->offset.y = y;
    sc->extent.width = (uint32_t)cw; sc->extent.height = (uint32_t)ch;
}

/* ONE STAGE OF THIS PASS: the bodies, or the build ghosts. They are separate
   calls because the two are recorded at DIFFERENT POINTS OF THE FRAME and
   both blend -- the world is units, then effects, then ghosts (tagpu_vk.c
   `world_records`). Recording the ghosts inside the body stage would put them
   BEFORE the effects, and premultiplied `over` is not commutative: any
   translucent effect overlapping a ghost (nano spray on a queued site, an
   explosion under the placement cursor) composites to a different colour, by
   up to the ghost's own alpha share of the effect. The seam's own comment
   states that rule as the reason the body stage sits where it does. */
/* THE STAGES, and the numbers are the order they are recorded in.
   RS_SHADOW is first inside `tagpu_vk_unit_record` because the engine draws a
   unit's shadow before its body (0x459200 blits the blackened composite and
   then the model), and because the shadow does not write depth: recorded after
   the bodies it would still land under them by the depth TEST, but a shadow
   belonging to a unit in FRONT would then be tested against that unit's own
   body depth and vanish where it overlaps. RS_FX, the effects models, follows
   every unit and precedes the effects pass's sprites, which is where the
   engine draws them: between its ground sweep and its airborne one, and the
   effects band's keys put them over the one and under the other whatever
   order the draws are in. */
enum { RS_SHADOW = 0, RS_BODY, RS_WIRE, RS_FX, RS_GHOST };

static void record_stage(const TAGPU_VKPASS* d, VkCommandBuffer cb, uint32_t slot,
                         uint32_t w, uint32_t h, int stage)
{
    VkViewport vp;
    VkRect2D sc;
    VkPipeline bound;
    unsigned i;

    (void)d;

    /* NO Y FLIP: this pass writes the engine's screen-space y,
       which grows downward, so clip -1 is the game frame's top row and a
       POSITIVE height puts it on row 0 -- where the game's top row is.
       minDepth 0.5 / maxDepth 1.0 maps clip z in [0, 1] onto [0.5, 1], the
       range every world pass shares (tagpu_vk_feat.c item 1) -- the vertex
       shader writes `clamp(1.0 - enc/uDepthScale, 0,
       1)`, which is already in [0, 1], so this needs no extension and must not
       use one. Both stages set it: the effects pass runs between them and sets
       its own. */
    vp.x = 0.0f;
    vp.y = 0.0f;
    vp.width = (float)w;
    vp.height = (float)h;
    vp.minDepth = 0.5f;
    vp.maxDepth = 1.0f;
    vkCmdSetViewport(cb, 0, 1, &vp);
    unit_scissor(w, h, &sc);
    vkCmdSetScissor(cb, 0, 1, &sc);

    /* THE PIPELINE IS BOUND PER DRAW KIND, NOT ONCE. The records arrive in the
       gather's order -- every unit, then every effects model, then every
       ghost, because tagpu_native.c appends the models after its unit loop
       and calls `ghost_record` after both, and `pd_record` appends as each is
       recorded -- so in practice each stage binds once. It is written as a
       compare rather than as one loop per kind so that it stays correct if
       that order ever stops holding. */
    bound = VK_NULL_HANDLE;

    /* ---- the Classic hard shadow ----
       TWO DRAWS PER CASTER, AND THEY MUST INTERLEAVE PER UNIT. The first marks
       the stencil with colour writes off, the second blends where the mark is
       and takes the mark down with it, so a pixel this unit covers twice is
       darkened once -- `build_shadow_pipelines` has the measurement. The mark
       has to be cleared by the unit that made it BEFORE the next caster marks,
       or the second unit's own shadow would find the first's mark already there
       and refuse the pixel; drawing every mark and then every blend would fuse
       overlapping units into one shadow, where the engine's two separate blits
       stack. So this is per unit and the pipeline alternates -- two binds a
       caster, which is what the state change costs when it is not dynamic.

       THE SILHOUETTES GO BEFORE THE SLANTS (the `kind` loop below). Both blend
       the same constant black at the same alpha, so the order is visible only
       where a mobile's silhouette and a building's slant overlap -- and
       premultiplied `over` of two identical colours is not commutative in the
       alpha channel.

       A NANOFRAME STRUCTURE'S SLANT goes round its whole model: the model sets
       the hole bit, the mark passes only outside it, and the model clears it
       again before the next caster (`build_nano_pipelines`). */
    if (stage == RS_SHADOW) {
        int kind;
        for (kind = TAGPU_PDSH_SIL; kind <= TAGPU_PDSH_SLANT; kind++) {
            for (i = 0; i < s_ndraw; i++) {
                const DRAW* q = &s_draw[i];
                VkBuffer vbs[2];
                VkDeviceSize offs[2];
                uint32_t dyn[4];
                const int hole = q->nano && kind == TAGPU_PDSH_SLANT;
                if (q->shKind != kind) continue;
                vbs[0] = q->geom; vbs[1] = q->mat;
                offs[0] = 0;      offs[1] = 0;
                vkCmdBindVertexBuffers(cb, 0, 2, vbs, offs);
                if (hole) {
                    dyn[0] = (uint32_t)vp_off(VP_HOLE); dyn[1] = q->uoff;
                    dyn[2] = (uint32_t)fp_off(FP_MASK); dyn[3] = q->uoff;
                    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_ploMain,
                                            0, 1, &s_slot[slot].dsMain, 4, dyn);
                    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_pipeHoleSet);
                    vkCmdDraw(cb, q->count, 1, q->first, 0);
                }
                dyn[0] = (uint32_t)vp_off(VP_SHADOW); dyn[1] = q->uoff;
                dyn[2] = (uint32_t)fp_off(FP_SHADOW); dyn[3] = q->uoff;
                vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_ploMain,
                                        0, 1, &s_slot[slot].dsMain, 4, dyn);
                vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                  hole ? s_pipeShMarkHole : s_pipeShMark);
                vkCmdDraw(cb, q->shCount, 1, q->shFirst, 0);
                vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_pipeShDraw);
                vkCmdDraw(cb, q->shCount, 1, q->shFirst, 0);
                if (hole) {
                    dyn[0] = (uint32_t)vp_off(VP_HOLE); dyn[1] = q->uoff;
                    dyn[2] = (uint32_t)fp_off(FP_MASK); dyn[3] = q->uoff;
                    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_ploMain,
                                            0, 1, &s_slot[slot].dsMain, 4, dyn);
                    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_pipeHoleClr);
                    vkCmdDraw(cb, q->count, 1, q->first, 0);
                }
            }
        }
        return;
    }

    /* ---- the nanoframe wires ----
       After every body, so that every body is in the depth buffer first.
       Depth-tested against the bodies and writing its own, so an edge behind
       another unit is hidden and one on its own model wins by its ends'
       TAGPU_GLSL_WIRE_NEAR. The unit's geometry stream is bound from the WIRE
       range's first vertex, one of the bake's pairs an instance
       (`wire_layout`), six vertices a band. With the stencil pipelines, each
       unit's wire is marked, hidden by its own whole model and drawn before
       the next unit's (`build_nano_pipelines`), so one nanoframe's erased
       model hides nothing of another's wire, as one sprite's depth plane
       hides nothing of another's; the depth its mark leaves at its own
       hidden edges can (the same comment, WHAT THE MARK LEAVES).

       THE GRID IS WRITTEN HERE, into the wire's fragment block (`uGrid`,
       FPASS_GRID, tagpu_line.h `tagpu_line_grid`): the line grid the ends
       are placed on, and THIS target's extent, which only `record` knows --
       on a frame the offscreen target refused, the world goes into the
       swapchain image at whatever scale that is. The block is host-coherent
       and read only when `cb` executes. So is THE HIDING MODEL'S REACH
       (`uHideR`, FPASS_HIDER, into the wire's block and the model's): how far
       across its row a lit wire pixel can stand from its segment, which WFS
       multiplies by the model's slope across the row to keep a face from
       hiding its own edge. */
    if (stage == RS_WIRE) {
        int g[4];
        const int gw = (int)(s_gw + 0.5f);
        /* the reach: two game pixels, how far across its row a lit game
           pixel's centre stands from its edge's exact segment for every edge
           that crosses at most one game pixel a row (tools/line-band-check.py
           claim 5), in THIS target's pixels, which hold gw game pixels
           across w */
        const float reach = 2.0f * (float)w / (float)(gw > 0 ? gw : 1);
        int k;
        tagpu_line_grid(g, gw, (int)(s_gh + 0.5f), s_ss, (int)w, (int)h);
        for (k = 0; k < 2; k++) {
            unsigned char* fb = s_slot[slot].umap + fp_off(k ? FP_MASK : FP_WIRE);
            memcpy(fb + FPASS_GRID, g, sizeof g);
            memcpy(fb + FPASS_HIDER, &reach, sizeof reach);
        }
        if (!s_hideOk) vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_pipeWire);
        for (i = 0; i < s_ndraw; i++) {
            const DRAW* q = &s_draw[i];
            uint32_t dyn[4];
            VkBuffer vbs[2];
            VkDeviceSize offs[2];
            if (!q->wireCount) continue;
            dyn[0] = (uint32_t)vp_off(VP_BODY); dyn[1] = q->uoff;
            dyn[2] = (uint32_t)fp_off(FP_WIRE); dyn[3] = q->uoff;
            vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_ploMain,
                                    0, 1, &s_slot[slot].dsMain, 4, dyn);
            vbs[0] = q->geom;
            offs[0] = (VkDeviceSize)q->wireFirst * GEOM_STRIDE;
            vkCmdBindVertexBuffers(cb, 0, 1, vbs, offs);
            if (!s_hideOk) {
                vkCmdDraw(cb, 6u, q->wireCount, 0, 0);
                continue;
            }
            vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_pipeWireMark);
            vkCmdDraw(cb, 6u, q->wireCount, 0, 0);
            /* the whole model, against the depth the mark just wrote */
            dyn[0] = (uint32_t)vp_off(VP_MASK); dyn[2] = (uint32_t)fp_off(FP_MASK);
            vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_ploMain,
                                    0, 1, &s_slot[slot].dsMain, 4, dyn);
            vbs[0] = q->geom; vbs[1] = q->mat;
            offs[0] = 0;      offs[1] = 0;
            vkCmdBindVertexBuffers(cb, 0, 2, vbs, offs);
            vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_pipeWireHide);
            vkCmdDraw(cb, q->count, 1, q->first, 0);
            /* and the wire where it survived */
            dyn[0] = (uint32_t)vp_off(VP_BODY); dyn[2] = (uint32_t)fp_off(FP_WIRE);
            vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_ploMain,
                                    0, 1, &s_slot[slot].dsMain, 4, dyn);
            vbs[0] = q->geom;
            offs[0] = (VkDeviceSize)q->wireFirst * GEOM_STRIDE;
            vkCmdBindVertexBuffers(cb, 0, 1, vbs, offs);
            vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_pipeWireDraw);
            vkCmdDraw(cb, 6u, q->wireCount, 0, 0);
        }
        return;
    }

    for (i = 0; i < s_ndraw; i++) {
        const DRAW* q = &s_draw[i];
        VkPipeline want;
        /* EACH DRAW HAS EXACTLY ONE STAGE, named rather than negated: a test
           written as `!q->ghost` against the stage would draw every unit body
           in the ghost stage -- after the effects, over every particle and
           projectile, with nothing failing. */
        const int kind = q->fx ? RS_FX : q->ghost ? RS_GHOST : RS_BODY;
        if (kind != stage) continue;
        want = kind == RS_FX ? s_pipeFx : kind == RS_GHOST ? s_pipeGhost : s_pipeBody;
        VkBuffer vbs[2];
        VkDeviceSize offs[2];
        uint32_t dyn[4];
        if (kind == RS_BODY && q->nano && s_frontOk) want = VK_NULL_HANDLE;
        else if (want != bound) { vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, want); bound = want; }
        /* the body's shared blocks, but for a model's fragment stage, which
           is the one that receives no shadow */
        dyn[0] = (uint32_t)vp_off(VP_BODY); dyn[1] = q->uoff;
        dyn[2] = (uint32_t)fp_off(kind == RS_FX ? FP_FX : FP_BODY); dyn[3] = q->uoff;
        vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_ploMain,
                                0, 1, &s_slot[slot].dsMain, 4, dyn);
        /* AN EFFECTS MODEL BINDS NO VERTEX BUFFER: six vertices a run, found
           by index from its block's first run. `firstVertex` stays 0 -- the
           shader's gl_VertexIndex is the run's position in the model, which
           tools/spirv-gen.py's item 7 relies on. */
        if (kind == RS_FX) {
            vkCmdDraw(cb, q->count * 6u, 1, 0, 0);
            continue;
        }
        vbs[0] = q->geom; vbs[1] = q->mat;
        offs[0] = 0;      offs[1] = 0;
        vkCmdBindVertexBuffers(cb, 0, 2, vbs, offs);
        if (kind == RS_BODY && q->nano && s_frontOk) {
            /* the body where nothing erased above the band covers it
               (`build_nano_pipelines`, bit 0x08): set, drawn, cleared */
            dyn[2] = (uint32_t)fp_off(FP_ABOVE);
            vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_ploMain,
                                    0, 1, &s_slot[slot].dsMain, 4, dyn);
            vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_pipeAboveSet);
            vkCmdDraw(cb, q->count, 1, q->first, 0);
            dyn[2] = (uint32_t)fp_off(FP_BODY);
            vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_ploMain,
                                    0, 1, &s_slot[slot].dsMain, 4, dyn);
            vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_pipeFrontBody);
            vkCmdDraw(cb, q->count, 1, q->first, 0);
            dyn[2] = (uint32_t)fp_off(FP_ABOVE);
            vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_ploMain,
                                    0, 1, &s_slot[slot].dsMain, 4, dyn);
            vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_pipeAboveClr);
            vkCmdDraw(cb, q->count, 1, q->first, 0);
            bound = VK_NULL_HANDLE;
            continue;
        }
        vkCmdDraw(cb, q->count, 1, q->first, 0);
    }
}

/* The bodies. `s_drawThis` is NOT cleared here: the ghost stage below closes the
   frame, and the seam calls both or neither. */
void tagpu_vk_unit_record(const TAGPU_VKPASS* d, VkCommandBuffer cb, uint32_t slot,
                          uint32_t w, uint32_t h)
{
    if (s_state != ST_READY || !s_drawThis) return;
    if (s_nsil || s_nslant) record_stage(d, cb, slot, w, h, RS_SHADOW);
    record_stage(d, cb, slot, w, h, RS_BODY);
    if (s_nwire) record_stage(d, cb, slot, w, h, RS_WIRE);
    /* the effects models, only on a frame the effects pass draws too: an
       effect is drawn whole or not at all (tagpu_fx.h `nmodels`) */
    if (s_nfx && tagpu_vk_fx_models_ok(d->frame))
        record_stage(d, cb, slot, w, h, RS_FX);
}

/* The build ghosts, AFTER the effects (tagpu_vk.c `world_records`), and the
   whole reason this is a second entry point. It also ends the pass's frame. */
void tagpu_vk_unit_record_ghosts(const TAGPU_VKPASS* d, VkCommandBuffer cb,
                                 uint32_t slot, uint32_t w, uint32_t h)
{
    if (s_state != ST_READY || !s_drawThis) return;
    record_stage(d, cb, slot, w, h, RS_GHOST);
    s_drawThis = 0;
}

int tagpu_vk_unit_ab_frame(void)
{
    int a = s_abFrame;
    s_abFrame = 0;
    return a;
}

void tagpu_vk_unit_down(const TAGPU_VKPASS* d)
{
    uint32_t i;
    int k;
    s_downOwed = 0;
    s_drawThis = 0; s_abFrame = 0; s_ndraw = 0; s_ncast = 0;
    s_nsil = 0; s_nslant = 0; s_nwire = 0; s_nfx = 0;
    s_fxHold = 0;
    s_fxShort = 0; s_fxShortOk = 0; s_fxShortU = s_fxShortP = 0; s_fxShortN = 0;
    s_shadowOn = 0;

    if (!d->dev || !vkDestroyPipeline) {
        s_state = ST_UNBUILT;
        return;
    }
    tagpu_vk_stage_drop(d, &s_band);          /* a refused frame's, left for here */
    for (i = 0; i < TAGPU_VK_SLOTS; i++) {
        slot_free(d, &s_slot[i]);
        s_slot[i].dsMain = VK_NULL_HANDLE;   /* both go back with the pool */
        s_slot[i].dsCast = VK_NULL_HANDLE;
    }
    for (k = 0; k < s_vbTop; k++)
        if (s_vb[k].buf) kill_buffer(d, &s_vb[k].buf, &s_vb[k].mem, NULL);
    memset(s_vb, 0, sizeof s_vb);
    memset(s_vbHead, 0, sizeof s_vbHead);
    memset(s_vbNext, 0, sizeof s_vbNext);
    s_vbTop = s_nvbFree = s_vbLive = 0;
    for (k = 0; k < (int)s_nret; k++)
        kill_buffer(d, &s_ret[k].buf, &s_ret[k].mem, NULL);
    s_nret = 0;
    /* THE RESTORE JOB GOES BACK BEFORE THE IMAGES IT NAMES, and before the
       per-level views: it holds a framebuffer over each of them, and a view
       still named by a live framebuffer may not be destroyed. Every caller of
       this function is past the seam's vkDeviceWaitIdle, so none of it is in a
       queue. `s_rjTried` is a fact about a device that refused, so it does not
       survive the device either. tagpu_vk_feat.c carries the same block for the
       same reason. */
    if (s_rjob) { tagpu_vk_restore_job_free(d, s_rjob); s_rjob = NULL; }
    s_rjGen = 0; s_rjTaken = 0; s_rjPainted = 0;
    s_rjTried = 0; s_rjChain = 0;
    s_rjSrcView = VK_NULL_HANDLE; s_rjDstView = VK_NULL_HANDLE;
    for (k = 0; k <= TAGPU_VK_MAXMIP; k++)
        if (s_arLvl[k]) { vkDestroyImageView(d->dev, s_arLvl[k], NULL);
                          s_arLvl[k] = VK_NULL_HANDLE; }
    s_arLvlN = 0;
    kill_image(d, &s_bImg, &s_bMem, &s_bView);
    s_bHave = 0; s_bRows = 0; s_bSerial = 0; s_bPal = 0;
    tagpu_posedraw_atlas_ack(0, 0);        /* the copy went with the device */
    kill_image(d, &s_arImg, &s_arMem, &s_arView);
    kill_image(d, &s_dumImg, &s_dumMem, &s_dumView);
    kill_image(d, &s_dumDepth, &s_dumDepthMem, &s_dumDepthView);
    s_atDim = 0; s_dumReady = 0;
    s_arDim = 0; s_arMips = 0; s_arHave = 0;
    if (s_dpool) { vkDestroyDescriptorPool(d->dev, s_dpool, NULL); s_dpool = VK_NULL_HANDLE; }
    if (s_pipeBody) { vkDestroyPipeline(d->dev, s_pipeBody, NULL); s_pipeBody = VK_NULL_HANDLE; }
    if (s_pipeGhost) { vkDestroyPipeline(d->dev, s_pipeGhost, NULL); s_pipeGhost = VK_NULL_HANDLE; }
    if (s_pipeFx) { vkDestroyPipeline(d->dev, s_pipeFx, NULL); s_pipeFx = VK_NULL_HANDLE; }
    if (s_pipeWire) { vkDestroyPipeline(d->dev, s_pipeWire, NULL); s_pipeWire = VK_NULL_HANDLE; }
    if (s_pipeShMark) { vkDestroyPipeline(d->dev, s_pipeShMark, NULL); s_pipeShMark = VK_NULL_HANDLE; }
    if (s_pipeShDraw) { vkDestroyPipeline(d->dev, s_pipeShDraw, NULL); s_pipeShDraw = VK_NULL_HANDLE; }
    s_shOk = 0;
    nano_drop(d, &s_pipeHoleSet); nano_drop(d, &s_pipeHoleClr); nano_drop(d, &s_pipeShMarkHole);
    nano_drop(d, &s_pipeWireMark); nano_drop(d, &s_pipeWireHide); nano_drop(d, &s_pipeWireDraw);
    nano_drop(d, &s_pipeAboveSet); nano_drop(d, &s_pipeAboveClr); nano_drop(d, &s_pipeFrontBody);
    s_holeOk = s_hideOk = s_frontOk = 0;
    if (s_pipeCast) { vkDestroyPipeline(d->dev, s_pipeCast, NULL); s_pipeCast = VK_NULL_HANDLE; }
    s_castRp = VK_NULL_HANDLE;
    if (s_ploMain) { vkDestroyPipelineLayout(d->dev, s_ploMain, NULL); s_ploMain = VK_NULL_HANDLE; }
    if (s_ploCast) { vkDestroyPipelineLayout(d->dev, s_ploCast, NULL); s_ploCast = VK_NULL_HANDLE; }
    if (s_dslMain) { vkDestroyDescriptorSetLayout(d->dev, s_dslMain, NULL); s_dslMain = VK_NULL_HANDLE; }
    if (s_dslCast) { vkDestroyDescriptorSetLayout(d->dev, s_dslCast, NULL); s_dslCast = VK_NULL_HANDLE; }
    if (s_samp) { vkDestroySampler(d->dev, s_samp, NULL); s_samp = VK_NULL_HANDLE; }
    if (s_sampCmp) { vkDestroySampler(d->dev, s_sampCmp, NULL); s_sampCmp = VK_NULL_HANDLE; }
    if (s_sampTwin) { vkDestroySampler(d->dev, s_sampTwin, NULL); s_sampTwin = VK_NULL_HANDLE; }
    s_cmpLinear = 0;
    /* ST_UNBUILT, always: this runs behind the device's drain, and a pass refused its
       resources comes back with the lane that replaces this one (tagpu_vk.c, the seam). */
    s_state = ST_UNBUILT;
}

#ifdef TAGPU_SCENE_WIKI
/* THE WIKI STAGE'S REFUSAL COSTS ITS OWN IMAGE. `wiki_image` is whole-or-nothing, so a page with
   no stage still shows the rest, and the game's picture is not this copy's to take down. The seam
   drains the device and calls this; a `vk_down` or `vk_resize` lets the pass try again. */
void tagpu_vk_unit_down_refused(const TAGPU_VKPASS* d)
{
    tagpu_vk_unit_down(d);
    s_state = ST_REFUSED;
}
#endif

int tagpu_vk_unit_down_owed(void) { return s_downOwed; }

