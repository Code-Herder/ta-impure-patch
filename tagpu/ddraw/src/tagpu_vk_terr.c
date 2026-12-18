/* tagpu_vk_terr.c -- the terrain pass (the 32x32 pre-rendered map tiles)
   drawn by Vulkan. Contract: tagpu_vk_terr.h.

   TWO INSTANCES: compiled for the game's world and, under TAGPU_SCENE_WIKI, for
   the wiki's stage, each with its own statics; tagpu_scene.h names where the
   wiki's draws its hand-over from and what it may call.

   IT IS NOT A SECOND IMPLEMENTATION OF THE PASS. Everything arrives through
   `tagpu_terr_handover` (tagpu_terr.h): the grid and the uniforms are the
   numbers the gather computed, the texels are tagpu_terr.c's: the tile atlas
   a band at a time, and the height grid, the level's tile map and the
   neighbourhood keys whole -- the atlas's palette indices, which the shader
   expands through the palette -- and the shader is tagpu_terr.c's GLSL through
   tools/spirv-gen.py.

   ---- THE DESIGN, ITEM BY ITEM ----

   1. INSTANCING WITH NO INSTANCE BUFFER. One unit quad six vertices long and
      one INSTANCE per cell of the gather's grid, vkCmdDraw's `instanceCount`
      = cols x rows, `firstInstance` 0 so `gl_InstanceIndex` is the cell's
      index. Nothing per cell crosses the seam: the vertex stage derives each
      cell's tile, mirror and key from two MAP-SCOPED images, the level's tile
      map (R16_UINT, binding 8) and the neighbourhood keys (R32_UINT, binding
      9), which it texelFetches. So what crosses the seam a frame is the
      grid's numbers, whatever the zoom.

   2. THE TEXELS. The height grid, the tile map and the keys are built WHOLE,
      once per map or level, and their mirror is the build buffer kept rather
      than freed (tagpu_terr.c `s_mirrorWant`). The tile atlas is never whole
      in RAM: this pass fills its image a band of atlas rows a frame, asking
      the producer for each (tagpu_terr.h `band`, `tagpu_terr_atlas_want`), and
      samples it only once the last band has landed.

   3. SHARED IMAGES, AND SO A LIFETIME QUESTION §2.28 NAMED AND §2.29 DID
      NOT HAVE TO ANSWER. The base atlas is ~24 MB and the height grid up to a few;
      per-slot they would be eight copies of each, in a 32-bit address space
      whose largest free block is the number this phase spends its budget
      measuring. So each of them -- and the tile map and the keys -- is ONE
      image, uploaded when the mirror's serial says the bytes moved, behind
      the write-after-read barrier §2.29 established.

      Unlike §2.29's atlas, THEIR DIMENSIONS GENUINELY CHANGE -- an in-process
      map change gives the tile set a different count and the height grid a
      different size -- and a shared image that has to be replaced cannot have
      its descriptor rewritten under frames in flight. Two things make that safe
      BY CONSTRUCTION rather than by timing:

        * every slot's samplers are (re)written during THAT SLOT'S OWN
          `prepare`, which is the one instant the seam's fence proves nothing of
          ours is in flight for it. So no write in this file ever touches a set
          another frame may be using.
        * the replaced image is RETIRED behind a slot bitmask, not a timer:
          `pending` starts as every slot and a bit clears when that slot has
          been VISITED -- at the top of its own `prepare`, unconditionally, and
          NOT when its set is rewritten. Saying "when the set has been
          rewritten" would be the tidier invariant and it is not this one: the
          bit has to clear on the paths that return without binding, or the one
          resize that cannot be applied stalls the retire for ever (see the
          accounting at the top of `prepare`). What makes the clear safe is the
          pair of facts in `shared_slot_done`'s own comment -- the slot's last
          submit is complete, and `record` runs only after a `prepare` that
          returned 1, every one of which called `shared_bind`. The second of
          those is also a TEST, in `record`, against the views each slot was
          last bound to. `pending == 0` then means every submit that could name
          the old image has completed, and only then is it destroyed.
          A second change arriving while one is pending draws NOTHING for the
          frames it takes to clear rather than starting a second retire -- at
          most `slots` frames, and only for back-to-back map changes.

   4. DEPTH. Terrain is the frame's implicit far plane: it tests
      VK_COMPARE_OP_LESS and WRITES, and everything above it is tested against
      what it wrote. The range answer is §2.28's: a
      viewport with `minDepth 0.5` / `maxDepth 1.0`, which maps clip z in [0, 1]
      onto exactly GL's `(z+1)/2`, the values the OpenGL renderer this replaced
      wrote; every tested depth lies in (0.5, 1], where D24's conversion of
      a float32 never reverses two depths and, rounded to nearest or toward
      zero, keeps every pair apart, so the seam's float format tests as D24
      does (tagpu_vk.c above `vk_depth_format`). Never a shader edit -- tools/spirv-gen.py's
      transform is mechanical and touches no line of a shader body.
      The pass refuses to arm when the seam's render pass carries no depth
      attachment.

   5. NO BLENDING. Terrain is opaque with alpha 1 everywhere, so the colour
      blend attachment has blending OFF. The feature pass's premultiplied pair
      is its own and does not belong here.

   6. THE SCISSOR is §2.29's and is NOT mirrored: `offset.y = vpT`, because
      row 0 is the game's top row (item 7). Its ENABLE travels with it. It
      matters more here than it did there: terrain covers the whole gather
      rect, which at zoom < 1 reaches well past the viewport and over the side
      panel.

   7. NO Y FLIP. This pass writes `gl_Position.y = p.y/uGame.y*2 - 1` on the
      engine's screen-space y, which grows DOWNWARD, so clip -1 is the game
      frame's top row, and a POSITIVE viewport height puts it on row 0 -- the
      game's top row. A negative height turns the frame over a second time and
      presents the world upside down, and an A/B that compares two captures is
      blind to a flip they share. VK_KHR_maintenance1 is needed only for a
      negative height, so this pass does not require it.

   ---- WHAT IT REFUSES ----

   A frame whose hand-over reports the cast-shadow map on is refused when THIS
   frame's map was not drawn. tagpu_vk_shadow.c draws the map into an
   offscreen depth image of its own and this pass SAMPLES it, through bindings
   44 and 45, bound to that slot's view during this slot's own `prepare`; the
   shadow pass has no producer today (tagpu_vk_shadow.h) and tagpu_terr.c
   publishes `shadowOn` as 0, so no frame reaches this refusal. The 1x1 dummy
   stays, because
   the descriptors must still be valid on a frame with no map.

   The Classic++ restored tile atlas is NOT a refusal: a frame this lane has
   not restored draws the base atlas (see `prepare`).

   IT KNOWS NOTHING ABOUT A WINDOW. Everything arrives in TAGPU_VKPASS.
   A PASS READS NO ENGINE STATE: every value comes from the hand-over, so this
   file is not on thread-split.allow and must never be. */

#include "tagpu_scene.h"            /* first: the wiki instance's names and sizes */
#include "tagpu_vk_pass.h"
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "tagpu_vk_terr.h"
#include "tagpu_vk.h"                    /* tagpu_vk_max_image_dim */
#include "tagpu_terr.h"
#include "tagpu_vk_shadow.h"
#include "tagpu_vk_fog.h"               /* the slot's fog image, binding 43 */
#include "tagpu_vk_restore.h"
#include "tagpu_restore_guard.h"        /* tagpu_rguard_fault */
#include "tagpu_vk_stage.h"
#include "tagpu_pal.h"                  /* tagpu_pal_expand */
#include "tagpu_vk_chain.h"             /* the mip chains' reducer */
#include "tagpu_chain.h"                /* their format, level rule and C reference */
#include "spirv/tagpu_terr.spv.h"
#include "tagpu_restore_core.h"         /* TAGPU_R_MAXJOBS */

/* a job a page on top of the other consumers' and the probes' (tagpu_restore_core.h) */
typedef char terr_pages_have_restore_slots[TAGPU_R_MAXJOBS >= 9 + TAGPU_TERR_MAX_PAGES - 1 ? 1 : -1];

#define UBLK_VS  112                       /* std140, the generated header's   */
#define UBLK_FS  192
#define UOFF_LOD 176                       /* uLod's offset in the FS block, written at `record` */

/* ---- the entry points ----------------------------------------------------
   Resolved from the seam's `gdpa`/`gipa`, never linked, and this pass's own:
   the presentation table and a pass's barely overlap (tagpu_vk_pass.h). */
#define IFNS(X) \
    X(vkGetPhysicalDeviceMemoryProperties) X(vkGetPhysicalDeviceProperties) \
    X(vkGetPhysicalDeviceFormatProperties)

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
    X(vkCmdCopyBufferToImage) \
    X(vkCmdPipelineBarrier) X(vkCmdClearDepthStencilImage) \
    X(vkCmdFillBuffer) X(vkCmdCopyImageToBuffer)

#define DECL(n) static PFN_##n n;
IFNS(DECL)
DFNS(DECL)
#undef DECL

enum { ST_UNBUILT = 0, ST_READY = 1, ST_REFUSED = 2 };

static int s_state;
static int s_downOwed;                     /* a teardown the seam still owes us */
static int s_drawThis;                     /* `prepare` left a draw for `record` */
static int s_abFrame;
static int s_saidRestored;                 /* the latched-restorer line, said once */
static int s_saidShadow;
static int s_saidCmp;
static int s_saidNoMirror;

static VkDescriptorSetLayout s_dsl;
static VkPipelineLayout      s_plo;
static VkPipeline            s_pipe;
static VkDescriptorPool      s_dpool;
static VkSampler             s_samp, s_sampCmp;

static VkBuffer       s_ubuf;
static VkDeviceMemory s_umem;
static unsigned char* s_umap;
static VkDeviceSize   s_ustride;           /* both blocks, each device-aligned */
static VkDeviceSize   s_ublkF;             /* the fragment block's own offset  */

/* the unit quad, once: six vertices from tagpu_terr.h's literal, uploaded at
   build and never touched again -- it is the pass's fixed geometry */
static VkBuffer       s_qbuf;
static VkDeviceMemory s_qmem;

/* THE 1x1 DEPTH IMAGE THE TWO SHADOW SAMPLERS NAME on a frame with no map.
   D16 because it is the smallest depth format every device carries, and because
   this image is never sampled: taShadowAt returns 1.0 on `uShadowOn == 0`
   before it touches either sampler. It still has to be a VALID descriptor, and
   its format still has to be one the compare sampler is legal against, which is
   why `build_samplers` asks about this one as well as the map's. */
#define SHADOW_DUMMY_FMT VK_FORMAT_D16_UNORM
static int            s_cmpLinear;     /* the compare sampler filters LINEAR  */
static VkImage        s_shImg;
static VkDeviceMemory s_shMem;
static VkImageView    s_shView;
static int            s_shReady;           /* cleared and in SHADER_READ layout */

/* ---- A SHARED IMAGE, and the retire that makes replacing one safe ---------
   See item 3 of the file header. `pending` is a bitmask of slots whose
   descriptor set may still name `old*`; a bit clears only under that slot's own
   fence, and `pending == 0` is what licenses the destroy. */
typedef struct {
    VkImage        img;
    VkDeviceMemory mem;
    VkImageView    view;
    int            w, h;                   /* a layer's                        */
    /* A LAYERED IMAGE (the atlases, a layer a page: tagpu_terr.h): `view` is a
       2D_ARRAY view of every layer, what the shader's sampler2DArray reads, and
       `lview[p]` a 2D view of layer p alone, what the restorer and the reducer
       are handed. `layers` 1 and `array` 0 is a plain 2D image and `view` its
       2D view. */
    int            layers, array;
    VkImageView    lview[TAGPU_TERR_MAX_PAGES];
    unsigned       serial;                 /* the producer's serial it holds   */
    int            have;                   /* a copy has been recorded into it */
    /* THE BASE ATLAS'S FILL, a band at a time (tagpu_terr.h `band`): the atlas
       serial being filled and the next atlas row it needs. `have` is 0 from
       the first band of a fill until its last, so nothing that samples the
       image -- the draw, the restorer, the reducer -- reads a half-filled one. */
    unsigned       filling;
    int            next;
    /* the layers a copy has left in SHADER_READ_ONLY_OPTIMAL, a bit each: a
       copy into one of them keeps its contents and waits for the reads still
       in flight; a layer never written comes in UNDEFINED */
    unsigned       laid;

    VkImage        oldImg;
    VkDeviceMemory oldMem;
    VkImageView    oldView;
    VkImageView    oldLview[TAGPU_TERR_MAX_PAGES];
    uint32_t       pending;                /* slots yet to stop naming oldView */
} SHARED;
/* WHAT AN IMAGE HERE IS FOR. Everything this pass makes is uploaded and then
   sampled; the one exception is the restored atlas, which the Vulkan restorer
   WRITES under Classic++ `assets=1` -- and which therefore carries STORAGE
   unconditionally rather than only on the frames the lever is on. RGBA8
   optimal-tiling storage-image support is required of every Vulkan device,
   so the flag cannot be refused, and paying for it always is
   what keeps the image's identity independent of which path filled it: a
   session that flipped the lever would otherwise be asking for a resize of an
   image whose w and h had not changed, which `shared_resize` answers with
   "already right". */
#define IMG_SAMPLED   (VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT)
#define IMG_RESTORED  (IMG_SAMPLED | VK_IMAGE_USAGE_STORAGE_BIT)
static SHARED s_height;                    /* the height grid, R8             */
/* THE LEVEL'S TILE MAP, R16_UINT at the map's size, and THE NEIGHBOURHOOD
   KEYS, R32_UINT on the same grid while the hand-over carries keys -- and
   whatever it last held while it carries none, which the shader never reads
   (it fetches a key only under uNbhd, which `prepare` sets only with this
   hand-over's keys in the image).
   The vertex stage texelFetches both, bindings 8 and 9; each `serial` is the
   hand-over's `mapSerial` / `keySerial` it holds. */
static SHARED s_tmap;
static SHARED s_keys;
/* THE BASE ATLAS, R8 at the tile atlas's size: the tile atlas's palette
   indices as they are, a quarter of the memory an expanded RGBA8 copy takes
   (75 MB rather than 301 MB for 6P Wild Hunt's 65,029 tiles). The shader and
   both readers below look each texel up in the engine's table, so its colour
   is that entry exactly. It is what the terrain is drawn from, the restored
   atlas over it where that has been painted, the restorer's source (its R8
   form, `srcBase` 0) and the base chain's (the chain's table form 2).
   Binding 46. `serial` is the tile atlas's serial it was filled for, and a
   move of it fills the whole image again, a band a frame from row 0 -- a new
   serial is a new layout, so no row of the old one stands. */
static SHARED   s_base;
/* THE HAND-OVER'S PAGES (tagpu_terr.h): `s_pageRows` rows of 34-texel cells a
   page, `s_atlasRows` rows in all, so `s_pages` layers; page p holds rows
   [p * s_pageRows, min((p + 1) * s_pageRows, s_atlasRows)). Set by `prepare`
   from the hand-over it bounded, before any image is sized from them. */
static int      s_pages = 1, s_pageRows = 1, s_atlasRows = 1;
/* the fill in progress, for its one log line: the frame it began and its bands */
static unsigned s_baseFillFrame;
static int      s_baseFillBands;

/* the rows page `p` of a chain of `c->rows` rows a page really holds, out of
   `total`: a whole page but the last, and never below 0 */
#define PAGE_ROWS(rowsPerPage, p, total) \
    ((total) - (p) * (rowsPerPage) < (rowsPerPage) \
         ? ((total) - (p) * (rowsPerPage) > 0 ? (total) - (p) * (rowsPerPage) : 0) \
         : (rowsPerPage))
/* CLASSIC++'s RESTORED TILE ATLAS, RGBA8. A
   third shared image with the same retire discipline as the other two; binding
   41 names it instead of the placeholder `shared_bind` describes. It is
   only resized when the hand-over carries a restore list, so a session with
   Classic++ off never creates it.
   `SHARED::serial` IS UNUSED FOR THIS ONE. It is the mirror serial an upload
   latches, and `s_base`/`s_height` latch theirs; this image has no upload,
   and what says it holds a picture is `have`, written by the restore job
   alone. */
static SHARED s_rgbAtlas;
/* ---- ...AND THE RESTORE THAT FILLS IT --------------------------------------
   Under Classic++ `assets=1` the producer publishes the frame list
   (tagpu_terr.h, `restoreFrames`), and this pass paints `s_rgbAtlas` itself
   through tagpu_vk_restore.c.
   `s_rjSerial` is the hand-over serial the live job was built from: a change
   means the atlas stopped being the one the job's rectangles describe, so the
   job goes and a new one is built. `s_rjPal` is the engine palette serial it
   was built with, and a move of it is a new job too: the job keeps the
   palette it was made with and reads the base atlas's indices through it.
   `s_rjNb` is the layout it was built in (`s_nbMode`, below): the
   choice can move under a standing request when the restorer epoch does, and
   an atlas of either layout can have the other's size, so the layout is
   compared as the serial is rather than left to a resize. `s_rjTried` stops a
   device that refused from being asked once a frame for the rest of the
   session. */
/* ONE JOB A PAGE of the per-tile atlas (`s_rjN` of them, page p's at
   `s_rjobs[p]`, each painting its own layer from the base atlas's same layer
   through 2D views of exactly those layers, tagpu_vk_restore_job_layers), and
   one job for the neighbourhood atlas, `s_rjobs[0]`. The set is made, fed and
   given up together: painted is their sum, idle is all of them, failed is any. */
static TAGPU_VKRJOB* s_rjobs[TAGPU_TERR_MAX_PAGES];
static int           s_rjN;
static unsigned      s_rjSerial, s_rjPal;
static int           s_rjNb;
static int           s_rjTried;
static unsigned      s_rjEpoch;            /* the restorer epoch it was set in */
static int           s_rjPainted;          /* job_painted at the last report  */
/* WHICH LAYOUT THE RESTORED ATLAS TAKES FOR THE STANDING REQUEST: 1 the
   neighbourhood atlas (the hand-over's `nbFrames`, a cell per key), 0 the
   per-tile one. Chosen ONCE per request and restorer epoch (`s_nbFor` the
   serial, `s_nbEpoch` the epoch, `s_nbChosen` that there is a choice) --
   whether the atlas fits the device's memory (tagpu_vk_restore_fits, D10) is
   asked once, so a map does not flip between the two, each flip a restore
   started over; the render options' retry moves the epoch, and a map that
   was refused then chooses again. A device that refuses the image falls back
   to per-tile until one of the two moves. */
static int           s_nbMode, s_nbChosen;
static unsigned      s_nbFor, s_nbEpoch;

/* ---- THE MIP CHAINS (inc/tagpu_chain.h) ------------------------------------------------------
   Below a texel a target pixel the fragment stage reads a tile's prefiltered levels instead of
   one NEAREST texel of level 0, so a sub-pixel pan no longer changes which texel a pixel shows.
   Two chains, each a SHARED image with the same retire as the atlases (item 3 of the header) and
   one storage view per level besides its sampled view `sh.view` over all five: `s_chainB` of the
   base atlas, `s_chainR` of the restored one. A chain has its atlas's grid of 34-texel cells,
   16 texels a cell at image level 0: `cols` x `rows`. `laid` says the image has left UNDEFINED
   (it is GENERAL from then on, tagpu_vk_chain.c); `sh.have` that a reduction or a clear has been
   recorded into it since it was made. `srcSerial`/`srcPal` are the base atlas's serial and
   palette the base chain was reduced from; `gen` is the restore job generation (`s_rjGen`) the
   restored chain's ledger follows. `noCols`/`noRows`/`noLayers` is a size the device or the memory rule
   refused, which is not asked for again until the atlas's size moves or the device goes. */
#define CHAIN_USAGE (VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | \
                     VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT)
#define CELL_PITCH  TAGPU_TERR_CELL_PITCH  /* tagpu_terr.h, which both atlases are laid on */
#define CELL_BORDER 1
typedef struct {
    SHARED      sh;
    /* level L of page p, a storage view of that one level and layer; `sh.view` is the 2D_ARRAY
       view of every level and every page that the shader samples */
    VkImageView lvl[TAGPU_TERR_MAX_PAGES][TAGPU_CHAIN_LEVELS];
    VkImageView oldLvl[TAGPU_TERR_MAX_PAGES][TAGPU_CHAIN_LEVELS];
    int         cols, rows, noCols, noRows, noLayers;   /* a page's grid of cells; the refusal's pages */
    int         laid;
    unsigned    srcSerial, srcPal, gen;
} CHAIN;
static CHAIN     s_chainB, s_chainR;
static int       s_chainsOn;               /* tagpu_vk_chain_up said yes at build */
static VkSampler s_sampChain;
/* THE BASE CHAIN IS CURRENT, set at `prepare` and read at `record`: what `uLod` is gated on, and
   what binding 47 names. `s_restChain` is uRestChain, and what binding 48 names. */
static int       s_lodOk, s_restChain;
static float     s_hZoom;                  /* the uZoom of the frame `prepare` left to draw */
/* THE LEDGER (`chain_maintain`): the frames of the current job the restored chain covers, and
   for the neighbourhood job's done line, the keys reduced one by one and the pushes they took */
static int       s_rcDone, s_rcKeys, s_rcPushes;
static int       s_rcWhole;                /* the generation's first paint is still to reduce */
static int       s_rcSaidLate;             /* "painted is past what was queued", said once a job */
static unsigned  s_chkFrame;               /* the oracle's last check, in render-thread frames */
#define CHK_BYTES   (16 * TAGPU_CHAIN_TEXELS * 4)   /* 16 cells, every level: 21 824 bytes */


/* what `record` was left to draw: the grid's cells, one instance each */
static uint32_t s_cells;
/* a copy into the tile map or the keys has not yet been made visible to the
   vertex stage (`prepare`, after the uploads) */
static int s_vsOwed;
static int s_scX, s_scY, s_scW, s_scH;     /* the scissor, in Vulkan framebuffer px */
/* The scissor's INPUTS, kept as numbers rather than as a copy of the hand-over.
   TAGPU_TERRHAND is full of pointers into the producer's frame memory, and a
   static holding those past the frame they were handed over on is a dangling
   read waiting for someone to add a line that follows one. */
static float s_hGw, s_hGh;
static int   s_hVpL, s_hVpT, s_hVw, s_hVh, s_hScissorOn;

/* ---- one of these per frame slot, and every field of it is ours for the
   duration of the `prepare`/`record` pair we are handed that slot on. ---- */
typedef struct {
    TAGPU_VKSTAGE   stage;                 /* the map-scoped uploads, when due  */

    VkImage         pal;                   /* the palette, per slot            */
    VkDeviceMemory  palMem;
    VkImageView     palView;
    VkBuffer        smallStage;            /* its staging                      */
    VkDeviceMemory  smallMem;
    unsigned char*  smallMap;
    unsigned        fogGen;                /* the fog image binding 43 names
                                              (tagpu_vk_fog_view's generation);
                                              0 = none written                 */

    VkDescriptorSet dset;
    int             built;                 /* the fixed-size half is made      */
    /* WHAT THIS SLOT'S SET WAS LAST BOUND TO, so that "the set names the image
       that still exists" is a fact this file can CHECK rather than an argument
       about two functions a hundred lines apart. `shared_bind` writes them,
       `record` refuses to draw unless they are still the live views, and
       `slot_free` clears them. See the retire's second rule. */
    VkImageView     boundBase, boundHeight, boundShadow, boundMap, boundKeys;
    VkImageView     boundChainB, boundChainR;

    /* THE REDUCER'S SETS, base and restored, one a page, from this pass's pool: written in this
       slot's `prepare` right before every use (`chain_set`), never on another slot's */
    VkDescriptorSet csB[TAGPU_TERR_MAX_PAGES], csR[TAGPU_TERR_MAX_PAGES];
    /* THE REDUCER'S BUFFER, CNT_BYTES, mapped: binding 6's four counters at 0 -- the oracle's,
       and otherwise the valid descriptor a writing dispatch never touches -- and at CNT_PALOFF
       the engine's table as 256 words, binding 7 of the base chain's set (table form 2) */
    VkBuffer        cnt;
    VkDeviceMemory  cntMem;
    unsigned char*  cntMap;
    /* THE ORACLE'S COPY of 16 base cells, every level, and what it was taken against; it exists
       only while tagpu_chaincheck.on does. `chkOwed`: a check was recorded on this slot and is
       read at its next `prepare`, after the fence. */
    VkBuffer        chk;
    VkDeviceMemory  chkMem;
    unsigned char*  chkMap;
    int             chkOwed, chkRest, chkCols, chkCells, chkRestCells, chkNb;
    unsigned        chkSerial, chkPal, chkGen;
    int             chkPainted;
} SLOT;
static SLOT s_slot[TAGPU_VK_SLOTS];

/* THE BOUNDS ARE RE-CHECKED HERE, because a bound that lives in the file that
   produced the number is a bound only while both files are read together
   (the scaffold's rule). Every one of these sizes an allocation or a memcpy.
   The tile atlas is the layout tagpu_terr.h names: a whole number of 34-texel
   columns, at most 256 of them, and of rows; each side within the device's own
   2D image limit; and as many cells as the tiles it says it holds, so that the
   column count the shader reads back (atlasW / 34) places every tile the
   tile map can name inside the image. The neighbourhood atlas is
   bounded by ATLAS_MAXDIM; the height grid is the map in 16-px cells, which
   tagpu_terr.c already refuses past 4096. */
#define ATLAS_MAXDIM 16384
#define HEIGHT_MAXDIM 4096
/* THE TILE MAP'S SIDE, in 32-px cells: `mapW16 <= 4096` in 16-px cells, and
   tagpu_terr.c's restore order bounds it the same way. The grid's side is
   TAGPU_TERR_MAX_SIDE (tagpu_terr.h): it sizes vkCmdDraw's instanceCount,
   and it is what keeps every column and row the vertex stage derives exact
   in float. */
#define TILEMAP_MAXDIM 2048
/* THE PALETTE'S STAGING (256 x 1 RGBA), made with the slot's fixed half. The
   fog image is the slot's in tagpu_vk_fog.c, shared with every world pass. */
#define SMALL_PALOFF 0                     /* 256 x RGBA8                      */
#define SMALL_FIXED  (256 * 4)             /* what the fixed upload takes      */
/* The two big uploads share one buffer, each at an offset that is a multiple
   of 4 and of its texel block size, which is what vkCmdCopyBufferToImage
   requires of a bufferOffset -- the height grid at 0 and the base atlas at the
   grid's size rounded up to 4. */
#define ALIGN4(n) (((n) + 3u) & ~(VkDeviceSize)3u)

static void plog(const TAGPU_VKPASS* d, const char* fmt, ...)
{
    char b[256];
    va_list ap;
    if (!d->log) return;
    va_start(ap, fmt);
    _vsnprintf(b, sizeof b - 1, fmt, ap);
    va_end(ap);
    b[sizeof b - 1] = 0;
    d->log(b);
}

/* THE MEMORY TYPE IS CHOSEN, NOT ASSUMED -- tagpu_vk_fps.c's reasoning. */
static int mem_type(const TAGPU_VKPASS* d, uint32_t bits, VkMemoryPropertyFlags want)
{
    VkPhysicalDeviceMemoryProperties mp;
    uint32_t i;
    vkGetPhysicalDeviceMemoryProperties(d->pd, &mp);
    for (i = 0; i < mp.memoryTypeCount; i++)
        if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want)
            return (int)i;
    return -1;
}

static int mk_buffer(const TAGPU_VKPASS* d, VkDeviceSize size, VkBufferUsageFlags use,
                     VkMemoryPropertyFlags want, VkBuffer* buf, VkDeviceMemory* mem,
                     unsigned char** map)
{
    VkBufferCreateInfo bci = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    VkMemoryAllocateInfo mai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    VkMemoryRequirements req;
    int type;
    void* p = NULL;

    bci.size = size;
    bci.usage = use;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(d->dev, &bci, NULL, buf) != VK_SUCCESS) return 0;
    vkGetBufferMemoryRequirements(d->dev, *buf, &req);
    type = mem_type(d, req.memoryTypeBits, want);
    if (type < 0) { plog(d, "terr: no memory type for a buffer"); return 0; }
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = (uint32_t)type;
    if (vkAllocateMemory(d->dev, &mai, NULL, mem) != VK_SUCCESS) return 0;
    if (vkBindBufferMemory(d->dev, *buf, *mem, 0) != VK_SUCCESS) return 0;
    if (map) {
        /* MAPPED ONCE AND LEFT MAPPED: the memory is HOST_COHERENT, so a write
           is visible to the device without a flush and a map per frame would be
           a driver call for an address that never moves. */
        if (vkMapMemory(d->dev, *mem, 0, VK_WHOLE_SIZE, 0, &p) != VK_SUCCESS) return 0;
        *map = (unsigned char*)p;
    }
    return 1;
}

/* `usage` is the caller's because one of these images is drawn INTO and the
   rest are only sampled: the Classic++ restored atlas is the Vulkan restorer's
   render target, and a colour attachment has to say so at create
   time. It is passed rather than added to every image here because the flag is
   not free -- a driver may pick a different tiling for an image that can be
   rendered to -- and the rest are never rendered to. `levels` is 1 for every image but the
   mip chains, whose view `view` then spans all of them. */
/* `layers` array layers; `array` makes `view` a 2D_ARRAY view of every layer
   (what a sampler2DArray reads), and otherwise it is a 2D view of layer 0 */
static int mk_image(const TAGPU_VKPASS* d, int w, int h, VkFormat fmt,
                    VkImageAspectFlags aspect, VkImageUsageFlags usage, int levels,
                    int layers, int array,
                    VkImage* img, VkDeviceMemory* mem, VkImageView* view)
{
    VkImageCreateInfo ici = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
    VkMemoryAllocateInfo mai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    VkImageViewCreateInfo ivi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    VkMemoryRequirements req;
    int type;

    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.format = fmt;
    ici.extent.width = (uint32_t)w;
    ici.extent.height = (uint32_t)h;
    ici.extent.depth = 1;
    ici.mipLevels = (uint32_t)levels;
    ici.arrayLayers = (uint32_t)layers;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = usage;
    ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(d->dev, &ici, NULL, img) != VK_SUCCESS) return 0;
    vkGetImageMemoryRequirements(d->dev, *img, &req);
    type = mem_type(d, req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (type < 0) { plog(d, "terr: no device-local memory for an image"); return 0; }
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = (uint32_t)type;
    if (vkAllocateMemory(d->dev, &mai, NULL, mem) != VK_SUCCESS) return 0;
    if (vkBindImageMemory(d->dev, *img, *mem, 0) != VK_SUCCESS) return 0;

    ivi.image = *img;
    ivi.viewType = array ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
    ivi.format = fmt;
    ivi.subresourceRange.aspectMask = aspect;
    ivi.subresourceRange.levelCount = (uint32_t)levels;
    ivi.subresourceRange.layerCount = array ? (uint32_t)layers : 1u;
    if (vkCreateImageView(d->dev, &ivi, NULL, view) != VK_SUCCESS) return 0;
    return 1;
}

static void kill_image(const TAGPU_VKPASS* d, VkImage* img, VkDeviceMemory* mem,
                       VkImageView* view)
{
    if (*view) { vkDestroyImageView(d->dev, *view, NULL); *view = VK_NULL_HANDLE; }
    if (*img)  { vkDestroyImage(d->dev, *img, NULL);      *img  = VK_NULL_HANDLE; }
    if (*mem)  { vkFreeMemory(d->dev, *mem, NULL);        *mem  = VK_NULL_HANDLE; }
}

static void kill_lviews(const TAGPU_VKPASS* d, VkImageView* v)
{
    int p;
    for (p = 0; p < TAGPU_TERR_MAX_PAGES; p++)
        if (v[p]) { vkDestroyImageView(d->dev, v[p], NULL); v[p] = VK_NULL_HANDLE; }
}

/* a 2D view of each of an array image's `layers`, `levels` levels from level 0 */
static int mk_lviews(const TAGPU_VKPASS* d, VkImage img, VkFormat fmt, int levels, int layers,
                     VkImageView* v)
{
    int p;
    for (p = 0; p < layers; p++) {
        VkImageViewCreateInfo ivi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
        ivi.image = img;
        ivi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        ivi.format = fmt;
        ivi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        ivi.subresourceRange.levelCount = (uint32_t)levels;
        ivi.subresourceRange.baseArrayLayer = (uint32_t)p;
        ivi.subresourceRange.layerCount = 1;
        if (vkCreateImageView(d->dev, &ivi, NULL, &v[p]) != VK_SUCCESS) return 0;
    }
    return 1;
}

static VkShaderModule mk_module(const TAGPU_VKPASS* d, const uint32_t* w, size_t words)
{
    VkShaderModuleCreateInfo sci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
    VkShaderModule m = VK_NULL_HANDLE;
    sci.codeSize = words * 4;
    sci.pCode = w;
    if (vkCreateShaderModule(d->dev, &sci, NULL, &m) != VK_SUCCESS) return VK_NULL_HANDLE;
    return m;
}

static int resolve(const TAGPU_VKPASS* d)
{
#define RES_I(n) n = (PFN_##n)d->gipa(d->inst, #n); if (!n) return 0;
#define RES_D(n) n = (PFN_##n)d->gdpa(d->dev, #n); if (!n) return 0;
    IFNS(RES_I)
    DFNS(RES_D)
#undef RES_I
#undef RES_D
    return 1;
}

/* ---- barriers ----------------------------------------------------------- */

static void img_barrier(VkCommandBuffer cb, VkImage img, VkImageAspectFlags aspect,
                        VkImageLayout from, VkImageLayout to,
                        VkPipelineStageFlags srcStage, VkAccessFlags srcAcc,
                        VkPipelineStageFlags dstStage, VkAccessFlags dstAcc)
{
    VkImageMemoryBarrier b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = img;
    b.subresourceRange.aspectMask = aspect;
    b.subresourceRange.levelCount = 1;
    b.subresourceRange.layerCount = 1;
    b.srcAccessMask = srcAcc;
    b.dstAccessMask = dstAcc;
    vkCmdPipelineBarrier(cb, srcStage, dstStage, 0, 0, NULL, 0, NULL, 1, &b);
}

/* one buffer->image copy of a w x h rect at the image's origin */
static void copy_rect(VkCommandBuffer cb, VkBuffer src, VkDeviceSize srcOff,
                      VkImage dst, int w, int h)
{
    VkBufferImageCopy rg;
    memset(&rg, 0, sizeof rg);
    rg.bufferOffset = srcOff;
    rg.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    rg.imageSubresource.layerCount = 1;
    rg.imageExtent.width = (uint32_t)w;
    rg.imageExtent.height = (uint32_t)h;
    rg.imageExtent.depth = 1;
    vkCmdCopyBufferToImage(cb, src, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &rg);
}

/* ---- the slot ----------------------------------------------------------- */

/* The oracle's copy buffer goes with the lever, and with the slot. An owed check goes with it:
   its numbers were never read, and the next check is 120 frames away. */
static void chk_free(const TAGPU_VKPASS* d, SLOT* s)
{
    if (s->chkMap) { vkUnmapMemory(d->dev, s->chkMem); s->chkMap = NULL; }
    if (s->chk) { vkDestroyBuffer(d->dev, s->chk, NULL); s->chk = VK_NULL_HANDLE; }
    if (s->chkMem) { vkFreeMemory(d->dev, s->chkMem, NULL); s->chkMem = VK_NULL_HANDLE; }
    s->chkOwed = 0;
}

static void slot_free(const TAGPU_VKPASS* d, SLOT* s)
{
    VkDevice dev = d->dev;
    tagpu_vk_stage_drop(d, &s->stage);
    /* THE UNMAP IS GUARDED BY THE MAP POINTER, NOT BY THE ALLOCATION: a
       vkMapMemory that failed leaves the allocation standing and unmapping it
       would be an error of its own. */
    if (s->smallMap) { vkUnmapMemory(dev, s->smallMem); s->smallMap = NULL; }
    if (s->smallStage) { vkDestroyBuffer(dev, s->smallStage, NULL); s->smallStage = VK_NULL_HANDLE; }
    if (s->smallMem) { vkFreeMemory(dev, s->smallMem, NULL); s->smallMem = VK_NULL_HANDLE; }
    kill_image(d, &s->pal, &s->palMem, &s->palView);
    /* the counters and the oracle's copy: the reducer's sets name the counters, and are written
       again before their next use (`chain_set`) */
    if (s->cntMap) { vkUnmapMemory(dev, s->cntMem); s->cntMap = NULL; }
    if (s->cnt) { vkDestroyBuffer(dev, s->cnt, NULL); s->cnt = VK_NULL_HANDLE; }
    if (s->cntMem) { vkFreeMemory(dev, s->cntMem, NULL); s->cntMem = VK_NULL_HANDLE; }
    chk_free(d, s);
    /* the set this slot holds names nothing live any more, and `record` tests
       exactly that before it draws */
    s->boundBase = s->boundHeight = s->boundShadow = VK_NULL_HANDLE;
    s->boundMap = s->boundKeys = VK_NULL_HANDLE;
    s->boundChainB = s->boundChainR = VK_NULL_HANDLE;
    s->fogGen = 0;
    s->built = 0;
}

/* THE REDUCER'S BUFFER (SLOT.cnt). The palette sits at 256 because a storage buffer's offset
   must be a multiple of minStorageBufferOffsetAlignment, which the specification caps at 256. */
#define CNT_PALOFF 256
#define CNT_BYTES  (CNT_PALOFF + 256 * 4)

/* The fixed-size half of a slot: the palette image and its staging, and the
   descriptor write that never changes again. The shared images' bindings are
   NOT here -- they are rewritten on every prepare (see `shared_bind`), and the
   fog image's whenever its generation moves (`fog_bind`). */
static int slot_build(const TAGPU_VKPASS* d, SLOT* s)
{
    VkDescriptorImageInfo ii;
    VkWriteDescriptorSet wr;

    if (s->built) return 1;
    if (!mk_image(d, 256, 1, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_ASPECT_COLOR_BIT, IMG_SAMPLED, 1, 1, 0,
                  &s->pal, &s->palMem, &s->palView)) return 0;
    if (!mk_buffer(d, (VkDeviceSize)SMALL_FIXED, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                   VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                   &s->smallStage, &s->smallMem, &s->smallMap)) return 0;
    /* THE REDUCER'S COUNTERS AND PALETTE. A refusal leaves `cnt` NULL and the slot draws at
       level 0 (`chain_maintain` returns on it): a chain that cannot stand never refuses a frame. */
    if (s_chainsOn &&
        !mk_buffer(d, CNT_BYTES, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                   VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                   &s->cnt, &s->cntMem, &s->cntMap)) {
        if (s->cntMap) { vkUnmapMemory(d->dev, s->cntMem); s->cntMap = NULL; }
        if (s->cnt) { vkDestroyBuffer(d->dev, s->cnt, NULL); s->cnt = VK_NULL_HANDLE; }
        if (s->cntMem) { vkFreeMemory(d->dev, s->cntMem, NULL); s->cntMem = VK_NULL_HANDLE; }
        plog(d, "terr: no reducer buffer for a frame slot - that slot draws at level 0");
    }

    memset(&ii, 0, sizeof ii); memset(&wr, 0, sizeof wr);
    ii.sampler = s_samp; ii.imageView = s->palView;
    ii.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    wr.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    wr.dstSet = s->dset; wr.dstBinding = 40; wr.descriptorCount = 1;
    wr.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; wr.pImageInfo = &ii;
    vkUpdateDescriptorSets(d->dev, 1, &wr, 0, NULL);
    s->built = 1;
    return 1;
}

/* Binding 43, the slot's fog image (tagpu_vk_fog.h), rewritten when the image
   it names is not the one the slot holds now -- legal here because this is
   the slot's own `prepare`, after the seam's wait on its fence and after
   tagpu_vk_fog_prepare for the same slot. Through `s_samp`, NEAREST: the image
   is R32_UINT and the shader only texelFetches it. 0 when there is no image. */
static int fog_bind(const TAGPU_VKPASS* d, SLOT* s, uint32_t slot)
{
    VkDescriptorImageInfo ii;
    VkWriteDescriptorSet wr;
    unsigned gen;
    VkImageView v = tagpu_vk_fog_view((int)slot, &gen);
    if (!v) return 0;
    if (s->fogGen == gen) return 1;
    memset(&ii, 0, sizeof ii); memset(&wr, 0, sizeof wr);
    ii.sampler = s_samp; ii.imageView = v;
    ii.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    wr.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    wr.dstSet = s->dset; wr.dstBinding = 43; wr.descriptorCount = 1;
    wr.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; wr.pImageInfo = &ii;
    vkUpdateDescriptorSets(d->dev, 1, &wr, 0, NULL);
    s->fogGen = gen;
    return 1;
}

/* ---- the shared images -------------------------------------------------- */

/* Retire what is there and put a new image of `w` x `h` in its place --
   `layers` layers of it with a 2D_ARRAY `view` and a 2D view a layer when
   `array`, else a plain 2D image. Returns 0 when a retire is still outstanding
   (the caller draws nothing this frame and tries again) or when the device
   refused the image. See item 3 of the header. */
static int shared_resize(const TAGPU_VKPASS* d, SHARED* sh, int w, int h, int layers, int array,
                         VkFormat fmt, VkImageUsageFlags usage)
{
    if (layers < 1 || layers > TAGPU_TERR_MAX_PAGES || (!array && layers != 1)) return 0;
    if (sh->img && sh->w == w && sh->h == h && sh->layers == layers && sh->array == array) return 1;
    if (sh->oldImg) return 0;              /* one retire at a time, by design  */
    if (sh->img) {
        sh->oldImg = sh->img; sh->oldMem = sh->mem; sh->oldView = sh->view;
        memcpy(sh->oldLview, sh->lview, sizeof sh->lview);
        memset(sh->lview, 0, sizeof sh->lview);
        sh->img = VK_NULL_HANDLE; sh->mem = VK_NULL_HANDLE; sh->view = VK_NULL_HANDLE;
        sh->pending = d->slots >= 32 ? 0xFFFFFFFFu : ((1u << d->slots) - 1u);
    }
    sh->w = sh->h = 0; sh->layers = 0; sh->array = 0; sh->serial = 0; sh->have = 0;
    sh->filling = 0; sh->next = 0; sh->laid = 0;
    if (!mk_image(d, w, h, fmt, VK_IMAGE_ASPECT_COLOR_BIT, usage, 1, layers, array,
                  &sh->img, &sh->mem, &sh->view) ||
        (array && !mk_lviews(d, sh->img, fmt, 1, layers, sh->lview))) {
        /* mk_image can fail after vkCreateImage succeeded, so the half-made
           object is given back here: the caller's "is there an image at all"
           test is what tells a device refusal from a retire still clearing, and
           a partial one would read as the second for ever. */
        kill_lviews(d, sh->lview);
        kill_image(d, &sh->img, &sh->mem, &sh->view);
        return 0;
    }
    sh->w = w; sh->h = h; sh->layers = layers; sh->array = array;
    return 1;
}

/* THE RETIRE, and why it is a lifetime rather than a timer. Called for every
   slot at the top of that slot's own `prepare` -- the one instant the seam's
   fence proves the submit that last used this slot's descriptor set has
   COMPLETED. Two facts then bound the old image's last reference:

     * no SUBMITTED command buffer can still name it through this slot, because
       that slot's submit is done;
     * no FUTURE one will, because `record` runs only when `prepare` returned 1,
       and every such `prepare` calls `shared_bind` before it returns.

   So when the last bit clears, the old image is unreferenced by construction,
   whatever the frame rate, whatever the driver, and whatever this pass decided
   to do on the frames in between. */
static void shared_slot_done(const TAGPU_VKPASS* d, SHARED* sh, uint32_t slot)
{
    if (!sh->oldImg) return;
    sh->pending &= ~(1u << slot);
    if (sh->pending == 0) {
        kill_lviews(d, sh->oldLview);
        kill_image(d, &sh->oldImg, &sh->oldMem, &sh->oldView);
    }
}

/* ---- build -------------------------------------------------------------- */

static int build_samplers(const TAGPU_VKPASS* d)
{
    VkSamplerCreateInfo sci = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    VkFormatProperties fp;
    int i;
    /* the formats this pass samples, asked for rather than assumed: the
       height grid's, the palette's and the base atlas's, the tile map's and
       the keys', and the shadow dummy's (the fog image's is tagpu_vk_fog.c's
       to ask) */
    static const VkFormat need[5] = { VK_FORMAT_R8_UNORM, VK_FORMAT_R8G8B8A8_UNORM,
                                      VK_FORMAT_R16_UINT, VK_FORMAT_R32_UINT,
                                      SHADOW_DUMMY_FMT };
    for (i = 0; i < 5; i++) {
        vkGetPhysicalDeviceFormatProperties(d->pd, need[i], &fp);
        if (!(fp.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)) {
            plog(d, "terr: this device cannot sample format %d - the pass stays down",
                 (int)need[i]);
            return 0;
        }
    }
    /* NEAREST AND CLAMP_TO_EDGE. The base atlas is the only one the shader
       reaches through this sampler at all -- the palette, the fog source, the
       height grid, the tile map and the keys are all texelFetch -- and NEAREST
       is the engine's own tile blit: every screen pixel one tile texel, never
       a blend of two. NEAREST is also what an integer format may be sampled
       with at all. */
    sci.magFilter = VK_FILTER_NEAREST;
    sci.minFilter = VK_FILTER_NEAREST;
    sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sci.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sci.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sci.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    sci.maxLod = 0.0f;
    if (vkCreateSampler(d->dev, &sci, NULL, &s_samp) != VK_SUCCESS) return 0;
    /* THE CHAINS' SAMPLER, bindings 47 and 48. The fragment stage only texelFetches them, which
       ignores the sampler; the levels are named because the lab's GL ES needs a mipmapped
       minification filter to fetch at a level above 0, and the two should say the same thing. */
    sci.maxLod = (float)(TAGPU_CHAIN_LEVELS - 1);
    if (vkCreateSampler(d->dev, &sci, NULL, &s_sampChain) != VK_SUCCESS) return 0;
    sci.maxLod = 0.0f;
    /* THE COMPARE SAMPLER: compare LESS_OR_EQUAL, with MIN and MAG **LINEAR**
       -- taShadowAt's 16-tap PCF is bilinear, and that filtering is half of what
       makes the penumbra smooth -- so this one is LINEAR too.
       LINEAR FILTERING OF A DEPTH FORMAT IS A FEATURE BIT, NOT A GIVEN, and it
       is asked of BOTH formats this sampler is ever used against: the map's
       (tagpu_vk_shadow.c chose it, and it is asked rather than assumed for the
       same reason the four above are) and the 1x1 dummy's, which the set names
       on every frame with no map. A device that will not filter either keeps a
       NEAREST compare sampler -- still a valid descriptor, which is all the
       dummy ever needed -- and `s_cmpLinear` 0 stands the pass down on a frame
       that would actually sample it, because a NEAREST PCF is a blockier
       penumbra than the one taShadowAt is written to draw. */
    {
        VkFormat mapfmt = tagpu_vk_shadow_format(d, NULL);
        int ok = 1;
        VkFormat both[2];
        int n = 0, j;
        both[n++] = SHADOW_DUMMY_FMT;
        if (mapfmt != VK_FORMAT_UNDEFINED) both[n++] = mapfmt;
        for (j = 0; j < n; j++) {
            vkGetPhysicalDeviceFormatProperties(d->pd, both[j], &fp);
            if (!(fp.optimalTilingFeatures &
                  VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT)) ok = 0;
        }
        /* THIS IS DELIBERATELY STRICTER THAN THE SPECIFICATION AND SAYS SO.
           VUID-vkCmdDraw-magFilter-04553 conditions the FILTER_LINEAR format
           feature on `compareEnable == VK_FALSE`, so a depth-COMPARE sampler is
           arguably entitled to LINEAR without it -- which would make this gate
           refuse Classic++ shadow frames on a device where the PCF is legal.
           The reference device offers the bit, so nothing is lost here today,
           and being wrong the other way is undefined behaviour rather than a
           stand-down. Revisit with a validation layer running, which this lane
           still does not have. */
        s_cmpLinear = ok && mapfmt != VK_FORMAT_UNDEFINED;
        if (ok) { sci.magFilter = VK_FILTER_LINEAR; sci.minFilter = VK_FILTER_LINEAR; }
        else
            plog(d, "terr: this device will not filter a depth format LINEARly, "
                    "so the cast-shadow PCF cannot be the twin's - frames with "
                    "the map on will stand down");
    }
    sci.compareEnable = VK_TRUE;
    sci.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    if (vkCreateSampler(d->dev, &sci, NULL, &s_sampCmp) != VK_SUCCESS) return 0;
    return 1;
}

static int build_pipeline(const TAGPU_VKPASS* d)
{
    VkDescriptorSetLayoutBinding b[13];
    VkDescriptorSetLayoutCreateInfo dli = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    VkPipelineLayoutCreateInfo pli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkPipelineShaderStageCreateInfo st[2];
    VkVertexInputBindingDescription vb;
    VkVertexInputAttributeDescription va;
    VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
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
    VkResult r;
    int i, ok = 0;

    /* THE BINDINGS ARE THE GENERATOR'S, NOT THIS FILE'S: tools/spirv-gen.py
       allocates them BY STAGE, so set 0 binding 0 is the vertex stage's uniform
       block, 8.. its samplers in declaration order -- uTileMap, uKeys -- 32
       the fragment stage's block, and 40.. its samplers -- uPal, uAtlasRGB,
       uHeight, uFogSrc, uShadowCmp, uShadowRaw, uBase, uChainBase,
       uChainRest. The std140 offsets are printed in the generated header and
       are the contract for what goes into those buffers. */
    memset(b, 0, sizeof b);
    b[0].binding = 0;  b[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    b[0].descriptorCount = 1; b[0].stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    b[1].binding = 32; b[1].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    b[1].descriptorCount = 1; b[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    for (i = 2; i < 11; i++) {
        b[i].binding = (uint32_t)(40 + (i - 2));
        b[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        b[i].descriptorCount = 1;
        b[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    for (i = 11; i < 13; i++) {
        b[i].binding = (uint32_t)(8 + (i - 11));
        b[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        b[i].descriptorCount = 1;
        b[i].stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    }
    dli.bindingCount = 13; dli.pBindings = b;
    if (vkCreateDescriptorSetLayout(d->dev, &dli, NULL, &s_dsl) != VK_SUCCESS) return 0;

    pli.setLayoutCount = 1; pli.pSetLayouts = &s_dsl;
    if (vkCreatePipelineLayout(d->dev, &pli, NULL, &s_plo) != VK_SUCCESS) return 0;

    vs = mk_module(d, tagpu_spv_tagpu_terr_VS,
                   sizeof tagpu_spv_tagpu_terr_VS / sizeof(uint32_t));
    fs = mk_module(d, tagpu_spv_tagpu_terr_FS,
                   sizeof tagpu_spv_tagpu_terr_FS / sizeof(uint32_t));
    if (!vs || !fs) { plog(d, "terr: a shader module was refused"); goto out; }

    memset(st, 0, sizeof st);
    st[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    st[0].stage = VK_SHADER_STAGE_VERTEX_BIT;   st[0].module = vs; st[0].pName = "main";
    st[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT; st[1].module = fs; st[1].pName = "main";

    /* ONE BINDING (item 1): the unit quad at VERTEX rate -- six corners,
       uploaded once. The cell is the instance index, not an attribute. */
    memset(&vb, 0, sizeof vb);
    vb.binding = 0; vb.stride = 2 * sizeof(float);
    vb.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    memset(&va, 0, sizeof va);
    va.location = 0; va.binding = 0; va.format = VK_FORMAT_R32G32_SFLOAT;
    va.offset = 0;
    vi.vertexBindingDescriptionCount = 1; vi.pVertexBindingDescriptions = &vb;
    vi.vertexAttributeDescriptionCount = 1; vi.pVertexAttributeDescriptions = &va;

    /* A LIST: TAGPU_TERR_QUAD is six corners
       in the engine's own vertex order, with the shared edge on (1,0)-(0,1). */
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    vp.viewportCount = 1; vp.scissorCount = 1;     /* both dynamic, set per frame */

    rs.polygonMode = VK_POLYGON_MODE_FILL;
    /* NO CULLING. Nothing here culls and nothing here should. */
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;

    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    /* LESS AND DEPTH WRITES ON, which is what makes terrain the frame's far
       plane: everything above it is tested against what it wrote. */
    memset(&ds, 0, sizeof ds);
    ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    ds.depthTestEnable = VK_TRUE;
    ds.depthWriteEnable = VK_TRUE;
    ds.depthCompareOp = VK_COMPARE_OP_LESS;
    ds.depthBoundsTestEnable = VK_FALSE;
    ds.stencilTestEnable = VK_FALSE;

    memset(&cba, 0, sizeof cba);
    /* NO BLENDING (item 5): terrain is opaque with alpha 1 everywhere. */
    cba.blendEnable = VK_FALSE;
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
    gp.layout = s_plo;
    gp.renderPass = d->rp;
    gp.subpass = 0;
    r = vkCreateGraphicsPipelines(d->dev, VK_NULL_HANDLE, 1, &gp, NULL, &s_pipe);
    if (r != VK_SUCCESS) { plog(d, "terr: the pipeline was refused (%d)", (int)r); goto out; }
    ok = 1;

out:
    if (vs) vkDestroyShaderModule(d->dev, vs, NULL);
    if (fs) vkDestroyShaderModule(d->dev, fs, NULL);
    return ok;
}

static int build_descriptors(const TAGPU_VKPASS* d)
{
    VkDescriptorPoolSize ps[4];
    VkDescriptorPoolCreateInfo dpi = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
    VkDescriptorSetLayout lay[(1 + 2 * TAGPU_TERR_MAX_PAGES) * TAGPU_VK_SLOTS];
    VkDescriptorSet sets[(1 + 2 * TAGPU_TERR_MAX_PAGES) * TAGPU_VK_SLOTS];
    VkDescriptorSetAllocateInfo dai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    uint32_t i, p, chains = s_chainsOn ? 1u : 0u, rsets = 2 * TAGPU_TERR_MAX_PAGES * chains;

    /* per slot: the graphics set (two blocks, eleven samplers), and with the chains up the
       reducer's two sets a page (one sampler, five storage images and two storage buffers each) */
    memset(ps, 0, sizeof ps);
    ps[0].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;         ps[0].descriptorCount = d->slots * 2;
    ps[1].type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    ps[1].descriptorCount = d->slots * (11 + rsets);
    ps[2].type = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;          ps[2].descriptorCount = d->slots * 5 * rsets;
    ps[3].type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;         ps[3].descriptorCount = d->slots * 2 * rsets;
    dpi.maxSets = d->slots * (1 + rsets);
    dpi.poolSizeCount = chains ? 4 : 2; dpi.pPoolSizes = ps;
    if (vkCreateDescriptorPool(d->dev, &dpi, NULL, &s_dpool) != VK_SUCCESS) return 0;

    for (i = 0; i < d->slots; i++) lay[i] = s_dsl;
    for (i = d->slots; i < d->slots * (1 + rsets); i++) lay[i] = tagpu_vk_chain_dsl();
    dai.descriptorPool = s_dpool;
    dai.descriptorSetCount = d->slots * (1 + rsets);
    dai.pSetLayouts = lay;
    if (vkAllocateDescriptorSets(d->dev, &dai, sets) != VK_SUCCESS) return 0;
    for (i = 0; chains && i < d->slots; i++)
        for (p = 0; p < TAGPU_TERR_MAX_PAGES; p++) {
            s_slot[i].csB[p] = sets[d->slots + rsets * i + 2 * p];
            s_slot[i].csR[p] = sets[d->slots + rsets * i + 2 * p + 1];
        }

    /* The two uniform blocks are written now and never again -- they name a
       fixed range of a buffer whose CONTENTS change per frame. The samplers are
       written when there is an image to name: 40 by `slot_build`, 43 by
       `fog_bind`, 44 and 45 by `shadow_build`, and 8/9/41/42/46/47/48 (and
       44/45 again) on every prepare by `shared_bind`. */
    for (i = 0; i < d->slots; i++) {
        VkDescriptorBufferInfo bi[2];
        VkWriteDescriptorSet w[2];
        s_slot[i].dset = sets[i];
        memset(bi, 0, sizeof bi); memset(w, 0, sizeof w);
        bi[0].buffer = s_ubuf; bi[0].offset = i * s_ustride;             bi[0].range = UBLK_VS;
        bi[1].buffer = s_ubuf; bi[1].offset = i * s_ustride + s_ublkF;   bi[1].range = UBLK_FS;
        w[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w[0].dstSet = sets[i]; w[0].dstBinding = 0; w[0].descriptorCount = 1;
        w[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER; w[0].pBufferInfo = &bi[0];
        w[1] = w[0]; w[1].dstBinding = 32; w[1].pBufferInfo = &bi[1];
        vkUpdateDescriptorSets(d->dev, 2, w, 0, NULL);
    }
    return 1;
}

/* The 1x1 depth image bindings 44 and 45 name, and the two writes that name it.
   Done once, at build, before any set has been bound. */
static int shadow_build(const TAGPU_VKPASS* d)
{
    uint32_t i;
    if (!mk_image(d, 1, 1, SHADOW_DUMMY_FMT, VK_IMAGE_ASPECT_DEPTH_BIT, IMG_SAMPLED, 1, 1, 0,
                  &s_shImg, &s_shMem, &s_shView)) return 0;
    for (i = 0; i < d->slots; i++) {
        VkDescriptorImageInfo ii[2];
        VkWriteDescriptorSet wr[2];
        memset(ii, 0, sizeof ii); memset(wr, 0, sizeof wr);
        ii[0].sampler = s_sampCmp; ii[0].imageView = s_shView;
        ii[0].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        ii[1].sampler = s_samp;    ii[1].imageView = s_shView;
        ii[1].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        wr[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        wr[0].dstSet = s_slot[i].dset; wr[0].dstBinding = 44; wr[0].descriptorCount = 1;
        wr[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        wr[0].pImageInfo = &ii[0];
        wr[1] = wr[0]; wr[1].dstBinding = 45; wr[1].pImageInfo = &ii[1];
        vkUpdateDescriptorSets(d->dev, 2, wr, 0, NULL);
    }
    return 1;
}

/* Clear it once and leave it in SHADER_READ_ONLY_OPTIMAL. Nothing samples it --
   `shared_bind` names it only on a frame with no Vulkan map, and taShadowAt
   returns 1.0 on `uShadowOn == 0` before it touches either sampler -- but an
   image whose contents are undefined is one more thing to reason about for the
   price of one call. */
static void shadow_ready(VkCommandBuffer cb)
{
    VkClearDepthStencilValue cv;
    VkImageSubresourceRange rg;
    if (s_shReady || !s_shImg) return;
    memset(&rg, 0, sizeof rg);
    rg.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    rg.levelCount = 1; rg.layerCount = 1;
    cv.depth = 1.0f; cv.stencil = 0;
    img_barrier(cb, s_shImg, VK_IMAGE_ASPECT_DEPTH_BIT,
                VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0,
                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
    vkCmdClearDepthStencilImage(cb, s_shImg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                &cv, 1, &rg);
    img_barrier(cb, s_shImg, VK_IMAGE_ASPECT_DEPTH_BIT,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
    s_shReady = 1;
}

/* Point this slot's 8, 9, 41, 42, 46, 47 and 48 -- and the shadow pair, 44 and 45 --
   at the shared images as they stand now.
   ON EVERY PREPARE, and that is the point: it is the one instant the seam's
   fence proves this set is not in use, so a shared image that had to be
   replaced is picked up here rather than by a write that reaches every slot. */
static void shared_bind(const TAGPU_VKPASS* d, uint32_t slot)
{
    VkDescriptorImageInfo ii[9];
    VkWriteDescriptorSet wr[9];
    memset(ii, 0, sizeof ii); memset(wr, 0, sizeof wr);
    /* 46 is uBase, NEAREST: the tile texel as the engine blits it */
    ii[0].sampler = s_samp; ii[0].imageView = s_base.view;
    ii[0].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    /* BINDING 41 IS uAtlasRGB, AND IT NAMES THE RESTORED ATLAS -- the
       ordinary case with Classic++ on. The fragment stage reads it on the
       `uRestored == 1` branch, which this pass draws.
       IT FALLS BACK TO THE BASE ATLAS'S VIEW when there is no restored image,
       and that is not a picture: a descriptor has to be VALID for the set to be
       bound, and naming the image already here costs no memory and no second
       object. Nothing samples it through this binding while the fallback is in
       place, because `uRestored` is computed from `s_rgbAtlas.view` and
       `s_rgbAtlas.have` -- the same two facts that decide which view lands
       here (see the test itself, just below), so the flag and the descriptor
       cannot disagree. */
    ii[1] = ii[0];
    /* ...AND ONLY ONCE SOMETHING HAS PAINTED IT, which is a LAYOUT question
       before it is a picture one. `shared_resize` creates this image
       UNDEFINED and nothing transitions it but the restorer's own job, whose
       clear runs UNDEFINED -> TRANSFER_DST -> SHADER_READ_ONLY. On the
       declined-restorer path the image is created and no job is ever built, so
       it stays UNDEFINED -- and naming it here with
       `imageLayout = SHADER_READ_ONLY_OPTIMAL` is a descriptor-layout mismatch
       on a statically-used binding, which the validation layers report and
       which the spec leaves undefined if the shader's `uRestored == 1 ? … : …`
       is compiled as a select rather than a branch. `have` is set once every
       page's job has painted (`rjobs_all_painted`; one job on a map of one
       page), and a job paints only after its clear of its own layer, so
       testing it is exactly "every layer of this image has left UNDEFINED".
       It is also the pair that computes `uRestored` below, which is what makes
       the flag and this descriptor agree by construction rather than by a
       refusal placed somewhere else. */
    if (s_rgbAtlas.view && s_rgbAtlas.have) ii[1].imageView = s_rgbAtlas.view;
    /* 42 is uHeight; with no grid it names the base atlas's layer-0 view, which the
       shader never samples -- its `uHDim.x > 0.5` test is what gates it */
    ii[2].sampler = s_samp;
    ii[2].imageView = s_height.view ? s_height.view : s_base.lview[0];
    ii[2].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    wr[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    wr[0].dstSet = s_slot[slot].dset; wr[0].dstBinding = 46; wr[0].descriptorCount = 1;
    wr[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    wr[0].pImageInfo = &ii[0];
    wr[1] = wr[0]; wr[1].dstBinding = 41; wr[1].pImageInfo = &ii[1];
    wr[2] = wr[0]; wr[2].dstBinding = 42; wr[2].pImageInfo = &ii[2];
    /* BINDINGS 44 AND 45 ARE ANOTHER PASS'S IMAGE, and this is
       the one instant it may be written: the seam's fence has proved this set
       is not in flight, and tagpu_vk_shadow.c's `prepare` for this same slot
       has already run this frame -- the seam calls it first, and says why. The
       view it hands back is that slot's own, so it cannot be replaced again
       until this slot comes round, which is after this frame's draw.
       With no map this frame it is the 1x1 dummy: the descriptor must be valid whether or not anything samples it. */
    {
        VkImageView sv = tagpu_vk_shadow_view(d->frame, slot);
        if (!sv) sv = s_shView;
        ii[3].sampler = s_sampCmp; ii[3].imageView = sv;
        ii[3].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        ii[4].sampler = s_samp;    ii[4].imageView = sv;
        ii[4].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        wr[3] = wr[0]; wr[3].dstBinding = 44; wr[3].pImageInfo = &ii[3];
        wr[4] = wr[0]; wr[4].dstBinding = 45; wr[4].pImageInfo = &ii[4];
        s_slot[slot].boundShadow = sv;
    }
    /* 8 and 9 are the vertex stage's uTileMap and uKeys, texelFetched, so the
       sampler is only the descriptor's; `prepare` reaches this only with both
       images made, which `record` re-checks against these views */
    ii[5].sampler = s_samp; ii[5].imageView = s_tmap.view;
    ii[5].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    ii[6].sampler = s_samp; ii[6].imageView = s_keys.view;
    ii[6].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    wr[5] = wr[0]; wr[5].dstBinding = 8; wr[5].pImageInfo = &ii[5];
    wr[6] = wr[0]; wr[6].dstBinding = 9; wr[6].pImageInfo = &ii[6];
    /* 47 AND 48 ARE THE CHAINS, uChainBase and uChainRest, GENERAL for life
       (tagpu_vk_chain.c). Each names its chain exactly when the flag that
       lets the shader fetch from it is set -- `s_lodOk` (uLod > 0 at all) and
       `s_restChain` (uRestChain), both computed in this `prepare` before this
       call, from the same facts -- and otherwise the base atlas's view in its
       own layout: a valid descriptor that nothing samples. Both flags require
       the chain `laid`, so a chain is never named while it is still UNDEFINED:
       a statically-used binding in the wrong layout is the mismatch binding 41's
       comment describes. */
    ii[7].sampler = s_sampChain;
    ii[7].imageView = s_lodOk ? s_chainB.sh.view : s_base.view;
    ii[7].imageLayout = s_lodOk ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    ii[8].sampler = s_sampChain;
    ii[8].imageView = s_restChain ? s_chainR.sh.view : s_base.view;
    ii[8].imageLayout = s_restChain ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    wr[7] = wr[0]; wr[7].dstBinding = 47; wr[7].pImageInfo = &ii[7];
    wr[8] = wr[0]; wr[8].dstBinding = 48; wr[8].pImageInfo = &ii[8];
    vkUpdateDescriptorSets(d->dev, 9, wr, 0, NULL);
    s_slot[slot].boundBase   = ii[0].imageView;
    s_slot[slot].boundHeight = ii[2].imageView;
    s_slot[slot].boundMap    = ii[5].imageView;
    s_slot[slot].boundKeys   = ii[6].imageView;
    s_slot[slot].boundChainB = ii[7].imageView;
    s_slot[slot].boundChainR = ii[8].imageView;
}

static int build(const TAGPU_VKPASS* d)
{
    VkPhysicalDeviceProperties props;
    VkDeviceSize ualign;
    static const float quad[TAGPU_TERR_QUADV * 2] = TAGPU_TERR_QUAD;
    unsigned char* qmap = NULL;

    if (d->slots == 0 || d->slots > TAGPU_VK_SLOTS) {
        plog(d, "terr: %u frame slots is outside what this pass carries (%d)",
             (unsigned)d->slots, TAGPU_VK_SLOTS);
        return 0;
    }
    /* TERRAIN IS THE FRAME'S FAR PLANE: it writes the depth everything above it
       is tested against, so it refuses rather than draws untested. */
    if (d->dfmt == VK_FORMAT_UNDEFINED) {
        plog(d, "terr: the seam's render pass carries no depth attachment, and "
                "this pass writes the depth every later pass is tested against "
                "- it stays down");
        return 0;
    }
    if (!resolve(d)) { plog(d, "terr: an entry point is missing"); return 0; }

    vkGetPhysicalDeviceProperties(d->pd, &props);
    /* TWO BLOCKS PER SLOT, EACH AT AN OFFSET THE DEVICE ACCEPTS.
       `minUniformBufferOffsetAlignment` is 16 on some devices and 256 on
       others, and a bound buffer offset that is not a multiple of it is
       undefined behaviour rather than a slow path. The two blocks are 64 and
       192 bytes (the generated header prints the std140 offsets), so each is
       rounded up to that alignment in turn. */
    ualign = props.limits.minUniformBufferOffsetAlignment;
    if (ualign < 1) ualign = 1;
    s_ublkF = ((VkDeviceSize)UBLK_VS + ualign - 1) / ualign * ualign;
    s_ustride = s_ublkF + ((VkDeviceSize)UBLK_FS + ualign - 1) / ualign * ualign;

    if (!mk_buffer(d, s_ustride * d->slots, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                   VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                   &s_ubuf, &s_umem, &s_umap)) return 0;
    /* the unit quad, once: tagpu_terr.h's literal. */
    if (!mk_buffer(d, sizeof quad, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                   VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                   &s_qbuf, &s_qmem, &qmap)) return 0;
    memcpy(qmap, quad, sizeof quad);
    if (!build_samplers(d)) return 0;
    if (!build_pipeline(d)) return 0;
    /* THE REDUCER IS ASKED HERE, ONCE PER BUILD: its answer sizes the pool. A device that will
       not reduce draws every zoom from the atlases' level 0, the picture without chains. */
    s_chainsOn = tagpu_vk_chain_up(d);
    if (!build_descriptors(d)) return 0;
    if (!shadow_build(d)) return 0;

    plog(d, "terr: the Vulkan edition is up - %u frame slots, uniform stride %u, "
            "depth format %d",
         (unsigned)d->slots, (unsigned)s_ustride, (int)d->dfmt);
    return 1;
}

/* ---- the frame ---------------------------------------------------------- */

/* THE SCISSOR, in Vulkan framebuffer pixels. Item 6 of the file header: the
   rect arrives in GAME-FRAME pixels measured from the TOP of the frame (the
   engine's own viewport rect, as the native pass publishes it), and under this
   pass's positive viewport height (item 7) a framebuffer's row 0 is the game
   frame's top row too. So the rect goes in unmirrored.

   It is SCALED, by the attachment's extent over the game frame's. The
   attachment is the world target (`gw*ss`) or, without one, the swapchain
   image at client resolution, and neither need be the game frame's size;
   scaling here keeps the clip on the same part of the world, which is the same
   thing the vertex shader's division by uGame does. */
static void terr_scissor(uint32_t w, uint32_t h)
{
    float sx = s_hGw > 0.0f ? (float)w / s_hGw : 1.0f;
    float sy = s_hGh > 0.0f ? (float)h / s_hGh : 1.0f;
    int x0 = (int)(s_hVpL * sx + 0.5f);
    int ww = (int)(s_hVw * sx + 0.5f);
    int ytop = (int)(s_hVpT * sy + 0.5f);
    int hh = (int)(s_hVh * sy + 0.5f);
    int y0 = ytop;                          /* NOT mirrored: item 6 */

    /* NO CLIP WHERE THE NATIVE PASS HAS NONE. `scissorOn` is what the native pass
       actually did, not what it would have liked to. */
    if (!s_hScissorOn || ww <= 0 || hh <= 0) {
        s_scX = 0; s_scY = 0; s_scW = (int)w; s_scH = (int)h;
        return;
    }
    if (x0 < 0) { ww += x0; x0 = 0; }
    if (y0 < 0) { hh += y0; y0 = 0; }
    if (x0 > (int)w) x0 = (int)w;
    if (y0 > (int)h) y0 = (int)h;
    if (ww < 0) ww = 0;
    if (hh < 0) hh = 0;
    if (x0 + ww > (int)w) ww = (int)w - x0;
    if (y0 + hh > (int)h) hh = (int)h - y0;
    s_scX = x0; s_scY = y0; s_scW = ww; s_scH = hh;
}

static void rjobs_free(const TAGPU_VKPASS* d)
{
    int p;
    for (p = 0; p < TAGPU_TERR_MAX_PAGES; p++)
        if (s_rjobs[p]) { tagpu_vk_restore_job_free(d, s_rjobs[p]); s_rjobs[p] = NULL; }
    s_rjN = 0;
}

static int rjobs_painted(void)
{
    int p, n = 0;
    for (p = 0; p < s_rjN; p++) if (s_rjobs[p]) n += tagpu_vk_restore_job_painted(s_rjobs[p]);
    return n;
}

/* EVERY PAGE HAS PAINTED: each job's first paint follows its clear of its own
   layer (the restorer's `dst_ready`), so this is "every layer of the image has
   left UNDEFINED" -- the condition for naming the whole array in a sampled
   layout, which `have` is (see binding 41 in `shared_bind`) */
static int rjobs_all_painted(void)
{
    int p;
    if (s_rjN < 1) return 0;
    for (p = 0; p < s_rjN; p++)
        if (!s_rjobs[p] || tagpu_vk_restore_job_painted(s_rjobs[p]) < 1) return 0;
    return 1;
}

static int rjobs_idle(void)
{
    int p;
    for (p = 0; p < s_rjN; p++) if (s_rjobs[p] && !tagpu_vk_restore_job_idle(s_rjobs[p])) return 0;
    return 1;
}

/* THE PAGES TAKE TURNS. Jobs of one priority are served in slot order
   (tagpu_restore_core.c `pick_job`), so uncapped the first page's whole queue
   would drain before the second's began, and the picture -- which needs every
   page's first paint (`rjobs_all_painted`) -- would wait for the last page.
   Each page with frames queued is capped at an equal share of the slice, so
   every page paints in every slice, each centre-out as its list is ordered;
   the last page left runs uncapped. Called every frame the set stands, so the
   share follows the pages as they drain. */
static void rjobs_share(void)
{
    int p, n = 0;
    double cap;
    if (s_rjN < 2) return;
    for (p = 0; p < s_rjN; p++)
        if (s_rjobs[p] && tagpu_vk_restore_job_queued(s_rjobs[p]) > 0) n++;
    cap = n > 1 ? tagpu_vk_restore_budget_ms() / n : 0.0;
    for (p = 0; p < s_rjN; p++)
        if (s_rjobs[p]) tagpu_vk_restore_job_budget(s_rjobs[p], 0, cap);
}

static int rjobs_failed(void)
{
    int p;
    for (p = 0; p < s_rjN; p++) if (s_rjobs[p] && tagpu_vk_restore_job_failed(s_rjobs[p])) return 1;
    return 0;
}

/* A REFUSED PASS GIVES ITS RESTORE JOB BACK AT ONCE -- tagpu_vk_feat.c's
   `refuse_job`, which has the argument: a banded upload the device failed
   partway leaves `s_base` half written in a transfer layout, and the job's
   FILL would sample it. */
static void refuse_job(const TAGPU_VKPASS* d)
{
    rjobs_free(d);
    s_rjSerial = 0; s_rjPainted = 0;
    s_rgbAtlas.have = 0;
}

/* WHETHER THE STANDING REQUEST TAKES THE NEIGHBOURHOOD ATLAS: published, in
   bounds, and fitting the device's memory (D10). 0 is the per-tile atlas,
   which is the fallback and not a fault; said once per request. */
static int nb_choose(const TAGPU_VKPASS* d, const TAGPU_TERRHAND* t)
{
    char why[160];
    if (!t->nbFrames || t->nbN < 1) return 0;
    /* A REFUSAL THAT STANDS paints nothing this epoch, so the neighbourhood
       atlas -- up to half the memory the driver calls free -- would be held
       for nothing: the per-tile layout keeps its size. The restorer is asked
       HERE, before the atlas is sized, and not first in `restore_want`: a
       device recorded off answers now (tagpu_vk_restore_up latches its
       verdict per epoch, and a request is standing, so this costs what
       `restore_want` would pay this same frame). */
    if (s_rjTried && s_rjEpoch == tagpu_vk_restore_epoch()) return 0;
    if (!tagpu_vk_restore_up(d)) return 0;
    /* ONE IMAGE, NOT PAGES: a neighbourhood's frame reads any tile of the base atlas, so the
       mode needs the base atlas on one page too. A paged map has more tiles than the device's
       square holds, and its neighbourhood atlas -- as many cells, in a square -- would not fit
       either; such a map restores per tile, page by page. */
    if (s_pages != 1 || t->nbW < 1 || t->nbH < 1 || t->nbW > ATLAS_MAXDIM || t->nbH > ATLAS_MAXDIM ||
        t->nbW > tagpu_vk_max_image_dim() || t->nbH > tagpu_vk_max_image_dim()) {
        plog(d, "terr: a %dx%d neighbourhood atlas over %d page(s) is outside what this pass "
                "carries - the terrain restores per tile", t->nbW, t->nbH, s_pages);
        return 0;
    }
    /* `nbfit` refuses this atlas alone, so the per-tile layout it drives keeps
       its restored chain, which asks tagpu_vk_restore_fits for itself */
    if (tagpu_rguard_fault("nbfit")) {
        _snprintf(why, sizeof why, "tagpu_restorefault.on's nbfit says no");
        why[sizeof why - 1] = 0;
        plog(d, "terr: the %dx%d neighbourhood atlas (%d keys) does not fit: %s - "
                "the terrain restores per tile", t->nbW, t->nbH, t->nbN, why);
        return 0;
    }
    if (!tagpu_vk_restore_fits(d, (unsigned long long)t->nbW * (unsigned long long)t->nbH * 4ull,
                               why, sizeof why)) {
        plog(d, "terr: the %dx%d neighbourhood atlas (%d keys) does not fit: %s - "
                "the terrain restores per tile", t->nbW, t->nbH, t->nbN, why);
        return 0;
    }
    plog(d, "terr: the terrain restores by neighbourhood - %d keys in a %dx%d atlas: %s",
         t->nbN, t->nbW, t->nbH, why);
    return 1;
}

/* ---- THE NEIGHBOURHOOD FEED (D8) ------------------------------------------
   The neighbourhood job is FED rather than handed its list. Each frame the
   keys of the cells this frame draws -- the cells on screen -- that are not
   queued yet go in; while any key on screen is not painted, the job runs
   at prio 0 with the whole budget. Otherwise the rest of the map follows
   centre-out (`nbOrder`), topped up to one batch waiting behind the one in
   flight, after every other job and at NB_TRICKLE_MS a frame -- the cap can
   spend its 2 ms on both batches rather than on one a frame, since the feed
   comes round once a frame.
   "A KEY ON SCREEN IS NOT PAINTED" IS EXACT: every neighbourhood is one size
   class, so the queue is FIFO and a key is painted exactly when the job has
   painted more frames than its place in the queue (`s_nbPos`). That holds for
   a key the trickle queued as much as for one queued on screen, so a key
   scrolled onto the screen is at prio 0 however it was queued, behind at most
   the keys queued before it: the two trickle batches and the screen's own.
   THE STATE IS ONE JOB'S. `s_nbGen` is the generation of the job it was built
   for (`s_rjGen`, bumped at every terrain job made), so a new job starts from
   nothing whichever table slot it lands in. */
#define NB_TRICKLE       64     /* keys a trickle feed: one batch (TAGPU_R_BATCH) */
#define NB_TRICKLE_PRIO  6      /* after the UI's pictures (5), the last job      */
#define NB_TRICKLE_MS    2.0
static unsigned        s_rjGen, s_nbGen;
static int*            s_nbPos;             /* per key: its place, -1 unqueued */
static int*            s_nbAt;              /* per place: its key, the inverse of
                                               s_nbPos over [0, s_nbAdded) -- the
                                               restored chain's ledger reads it */
static int             s_nbQN;              /* its length, the request's keys  */
static int             s_nbCursor;          /* the next place in `nbOrder`     */
static int             s_nbAdded;           /* keys queued, in queue order     */
static int             s_nbLastSeen;        /* one past the last unpainted key
                                               seen on screen, in queue places */
static TAGPU_RNBFRAME* s_nbTmp;
static int             s_nbTmpCap;
static DWORD           s_nbT0;
static int             s_nbSaidDone;
/* THE DONE LINE IS SAID AFTER THE CHAIN'S LEDGER of the same `prepare` (`chain_maintain`), so it
   can say what the ledger reduced for it: `s_nbDoneOwed` holds it from `nb_feed` until then, with
   the milliseconds it measured */
static int             s_nbDoneOwed;
static unsigned long   s_nbDoneMs;
/* THE LAST SCREEN SCAN'S INPUTS: the map cells it covered and everything a
   cell's key is read from. A scan whose inputs equal these finds nothing to
   do -- every key of those cells went in last time, and `s_nbLastSeen` is
   already at least one past each of their places -- so it is skipped. */
static struct {
    int ok, x0, x1, y0, y1, mapW, atlasN;
    const unsigned short* tileMap;
    const unsigned* keys;
    unsigned mapSerial, keySerial;
} s_nbScan;

static void nb_feed_free(void)
{
    free(s_nbPos); s_nbPos = NULL; s_nbQN = 0;
    free(s_nbAt); s_nbAt = NULL;
    free(s_nbTmp); s_nbTmp = NULL; s_nbTmpCap = 0;
    s_nbCursor = s_nbAdded = s_nbLastSeen = 0;
    s_nbSaidDone = 0; s_nbDoneOwed = 0;
    s_nbScan.ok = 0;
}

static int nb_room(int n)
{
    TAGPU_RNBFRAME* g;
    int cap;
    if (n <= s_nbTmpCap) return 1;
    cap = s_nbTmpCap ? s_nbTmpCap : 256;
    while (cap < n) cap *= 2;
    g = (TAGPU_RNBFRAME*)realloc(s_nbTmp, (size_t)cap * sizeof *g);
    if (!g) return 0;
    s_nbTmp = g; s_nbTmpCap = cap;
    return 1;
}

/* The staged frames into the job. ALL OR THE JOB IS GIVEN UP: the keys already
   have their places, and one the job did not take would be a cell nothing ever
   paints. */
static int nb_push(int n, int onScreen)
{
    if (n == 0) return 1;
    if (tagpu_vk_restore_job_add_nbhd(s_rjobs[0], s_nbTmp, n) != n) return 0;
    s_nbAdded += n;
    if (onScreen) s_nbLastSeen = s_nbAdded;
    return 1;
}

/* THE MAP CELLS ONE AXIS OF THE GRID DRAWS: [*lo, *hi], the image of grid
   cells [0, n) from `first`, or 0 when it draws none. The vertex stage's rule
   (tagpu_terr.c, above the VS) on the CPU: a cell past the area (`area`
   cells) is not drawn while the mirror is off, and takes the cell
   tagpu_edge_reflect folds it to while it is on. The image is an interval:
   without the mirror it is [first, first + n) clipped to the area, and the
   fold of consecutive integers moves by 0 or 1 a step (a triangle wave on
   [0, area)), so the image of a run is the run between its least and its
   greatest value. Every value is inside the hand-over's tile map: `prepare`
   has refused an area outside it, and the fold answers in [0, area). */
static int nb_axis(int first, int n, int area, int mirror, int* lo, int* hi)
{
    int i, flip;
    if (!mirror) {
        *lo = first > 0 ? first : 0;
        *hi = first + n - 1 < area - 1 ? first + n - 1 : area - 1;
        return *lo <= *hi;
    }
    *lo = area; *hi = -1;
    for (i = 0; i < n; i++) {
        int m = first + i;
        if (m < 0 || m >= area) m = tagpu_edge_reflect(m, area, &flip);
        if (m < *lo) *lo = m;
        if (m > *hi) *hi = m;
    }
    return *lo <= *hi;
}

/* THE KEY OF MAP CELL (mx, my), inside the tile map, or -1 when the cell
   draws nothing: a tile past the atlas is not drawn. */
static int nb_cell_key(const TAGPU_TERRHAND* t, int mx, int my)
{
    size_t at = (size_t)my * (size_t)t->mapW + (size_t)mx;
    if ((int)t->tileMap[at] >= t->atlasN) return -1;
    return t->keys[at] < 0x80000000u ? (int)t->keys[at] : -1;
}

/* This frame's feed of the live neighbourhood job; 0 when it could not be fed
   and is to be given up. Every index read out of the hand-over is bounded by
   the request's own key count before it is used. */
static int nb_feed(const TAGPU_VKPASS* d, const TAGPU_TERRHAND* t)
{
    int i, n, mx, my, x0, x1, y0, y1, pending, painted;
    if (s_nbGen != s_rjGen || s_nbQN != t->nbN) {
        nb_feed_free();
        if (t->nbN < 1 || !(s_nbPos = (int*)malloc((size_t)t->nbN * sizeof *s_nbPos)) ||
            !(s_nbAt = (int*)malloc((size_t)t->nbN * sizeof *s_nbAt))) return 0;
        for (i = 0; i < t->nbN; i++) s_nbPos[i] = -1;
        s_nbQN = t->nbN; s_nbGen = s_rjGen; s_nbT0 = GetTickCount();
    }
    painted = tagpu_vk_restore_job_painted(s_rjobs[0]);
    /* THE CELLS ON SCREEN: a cell's key is its frame's index (tagpu_terr.h,
       `nbFrames`). An unqueued key goes in; a queued one not painted yet
       raises the mark to its place. A grid cell's map cell is the pair of its
       two axes' folds, so the map cells the grid draws are the product of the
       two axes' images (nb_axis), and walking that product, in map order,
       visits exactly the keys a walk of every grid cell does, each once --
       at the floor the grid's reflected border strips add none -- and
       nothing when the inputs are the last scan's (s_nbScan). */
    if (painted < s_nbQN && t->nbOn && t->keys &&
        nb_axis(t->tile0X, t->cols, t->areaW, t->mirror, &x0, &x1) &&
        nb_axis(t->tile0Y, t->rows, t->areaH, t->mirror, &y0, &y1) &&
        !(s_nbScan.ok && s_nbScan.x0 == x0 && s_nbScan.x1 == x1 && s_nbScan.y0 == y0 &&
          s_nbScan.y1 == y1 && s_nbScan.mapW == t->mapW && s_nbScan.atlasN == t->atlasN &&
          s_nbScan.tileMap == t->tileMap && s_nbScan.keys == t->keys &&
          s_nbScan.mapSerial == t->mapSerial && s_nbScan.keySerial == t->keySerial)) {
        n = 0;
        for (my = y0; my <= y1; my++)
            for (mx = x0; mx <= x1; mx++) {
                int k = nb_cell_key(t, mx, my);
                if (k < 0 || k >= s_nbQN) continue;
                if (s_nbPos[k] >= 0) {
                    if (s_nbPos[k] >= painted && s_nbPos[k] >= s_nbLastSeen) s_nbLastSeen = s_nbPos[k] + 1;
                    continue;
                }
                if (!nb_room(n + 1)) return 0;
                s_nbPos[k] = s_nbAdded + n;
                s_nbAt[s_nbAdded + n] = k;
                s_nbTmp[n++] = t->nbFrames[k];
            }
        if (!nb_push(n, 1)) return 0;
        s_nbScan.ok = 1;
        s_nbScan.x0 = x0; s_nbScan.x1 = x1; s_nbScan.y0 = y0; s_nbScan.y1 = y1;
        s_nbScan.mapW = t->mapW; s_nbScan.atlasN = t->atlasN;
        s_nbScan.tileMap = t->tileMap; s_nbScan.keys = t->keys;
        s_nbScan.mapSerial = t->mapSerial; s_nbScan.keySerial = t->keySerial;
    }
    pending = painted < s_nbLastSeen;
    /* THE REST OF THE MAP, topped up to a batch waiting */
    if (!pending && s_nbCursor < s_nbQN && tagpu_vk_restore_job_queued(s_rjobs[0]) < NB_TRICKLE) {
        if (!nb_room(NB_TRICKLE)) return 0;
        for (n = 0; s_nbCursor < s_nbQN && n < NB_TRICKLE; ) {
            int k = t->nbOrder[s_nbCursor++];
            if (k < 0 || k >= s_nbQN || s_nbPos[k] >= 0) continue;
            s_nbPos[k] = s_nbAdded + n;
            s_nbAt[s_nbAdded + n] = k;
            s_nbTmp[n++] = t->nbFrames[k];
        }
        if (!nb_push(n, 0)) return 0;
    }
    tagpu_vk_restore_job_budget(s_rjobs[0], pending ? 0 : NB_TRICKLE_PRIO, pending ? 0.0 : NB_TRICKLE_MS);
    tagpu_vk_restore_job_feeding(s_rjobs[0], s_nbAdded < s_nbQN);
    if (!s_nbSaidDone && s_nbAdded == s_nbQN && tagpu_vk_restore_job_idle(s_rjobs[0])) {
        s_nbSaidDone = 1;
        s_nbDoneOwed = 1;
        s_nbDoneMs = (unsigned long)(GetTickCount() - s_nbT0);
    }
    return 1;
}

/* THE JOB GOES BEFORE AN IMAGE IT USES IS RETIRED. `shared_resize` retires
   the image it replaces, and `shared_slot_done`'s count covers every command
   buffer submitted until then -- the restorer's dispatches among them. What
   makes that the image's LAST use is that nothing names it after the retire
   begins: this pass guarantees it for its own descriptor sets (`shared_bind`),
   but the restorer records its dispatches after every pass's prepare, reading
   the base atlas and writing the restored one, and a job left alive would name
   the retired image again on the next frame. So a resize that will retire an
   image the job uses frees the job first (tagpu_vk_restore.h: the consumer
   keeps its images until after `job_free`), whatever the frames in between do;
   `restore_want` makes a new job on the new image. Exactly `shared_resize`'s
   retire condition. */
static void rjob_release_for(const TAGPU_VKPASS* d, const SHARED* sh, int w, int h, int layers)
{
    if (!s_rjN || !sh->img || sh->oldImg || (sh->w == w && sh->h == h && sh->layers == layers))
        return;
    rjobs_free(d);
    s_rjSerial = 0; s_rjPainted = 0;
    s_rgbAtlas.have = 0;
}

/* ---- THE RESTORE REQUEST, TAKEN --------------------------------------------
   Called once per `prepare`, AFTER the base atlas's upload and before the
   refusal that asks whether the restored atlas holds a picture. The order is
   not cosmetic: the restorer samples `s_base`, the upload that fills it is
   recorded into THIS frame's command buffer a few lines above, and the slice
   that reads it is recorded into the same buffer a few lines later by the
   seam -- so the source is a fact by the time the first FILL runs, and no
   frame is spent waiting for it.

   A CHANGE OF SERIAL IS A NEW JOB, not a re-feed. The serial moves when the
   atlas stopped being the one the frame list describes -- a new map or a
   dropped list -- and in both cases the rectangles or the destination are
   different. */
/* THE PER-TILE LIST, split by page: each frame to the job of the page its
   cell is on, in the producer's order within the page, with its source and
   destination rows made the page's own. 1 when every frame queued. A frame
   whose cell is past the atlas's pages, or whose two origins are on different
   pages, is refused here -- it would address a layer it does not own. */
static TAGPU_RGLSL_FRAME* s_pgTmp;
static int                s_pgCap;

static int feed_pages(const TAGPU_TERRHAND* t)
{
    const int pageH = s_base.h;
    int pg, i;
    if (pageH < CELL_PITCH) return 0;
    if (t->restoreN > s_pgCap) {
        TAGPU_RGLSL_FRAME* g = (TAGPU_RGLSL_FRAME*)realloc(s_pgTmp, (size_t)t->restoreN * sizeof *g);
        if (!g) return 0;
        s_pgTmp = g; s_pgCap = t->restoreN;
    }
    for (pg = 0; pg < s_rjN; pg++) {
        int n = 0;
        for (i = 0; i < t->restoreN; i++) {
            const TAGPU_RGLSL_FRAME* f = &t->restoreFrames[i];
            int fp = f->ay / pageH;
            if (f->ay < 0 || f->dy < 0 || fp >= s_rjN || f->dy / pageH != fp) return 0;
            if (fp != pg) continue;
            s_pgTmp[n] = *f;
            s_pgTmp[n].ay -= fp * pageH;
            s_pgTmp[n].dy -= fp * pageH;
            n++;
        }
        if (n > 0 && tagpu_vk_restore_job_add(s_rjobs[pg], s_pgTmp, n) != n) return 0;
    }
    return 1;
}

static void restore_want(const TAGPU_VKPASS* d, const TAGPU_TERRHAND* t)
{
    if (!t->restoreFrames || t->restoreN < 1) {
        /* The request went away: a drop (the atlas is not this map's) or the
           lever was never on. Either way the job describes nothing now. */
        if (s_rjN) {
            rjobs_free(d);
            s_rgbAtlas.have = 0;           /* what it holds is the old map's   */
        }
        return;
    }
    if (s_rjN && s_rjSerial == t->restoreSerial && s_rjPal == t->palSerial &&
        s_rjNb == s_nbMode) {
        /* Live. `painted` is the only thing that changes the pass's own view of
           the atlas: a painted frame on every page is what makes it a picture
           (one frame on a map of one page), and it is what `uRestored` and
           binding 41 are both computed from, below. */
        int painted;
        /* fed only on a frame whose hand-over carries keys, and never once the job
           failed: the failure is said below, as the failure it is */
        if (s_nbMode && t->nbOn && !rjobs_failed() && !nb_feed(d, t)) {
            plog(d, "terr: the neighbourhood job could not be fed; what it painted "
                    "stands until the request changes, and nothing more is queued");
            /* the count of what stands, for the restored chain's ledger: the job's last word */
            s_rjPainted = rjobs_painted();
            rjobs_free(d);
            s_rjTried = 1;
            return;
        }
        rjobs_share();
        painted = rjobs_painted();
        if (rjobs_all_painted()) s_rgbAtlas.have = 1;
        if (painted != s_rjPainted) {
            s_rjPainted = painted;
            if (!s_nbMode && rjobs_idle())
                plog(d, "terr: restored atlas painted here - %d frames over %d page(s), no mirror "
                        "and no read-back", painted, s_rjN);
        }
        if (rjobs_failed()) {
            /* WHAT IT PAINTED STANDS UNTIL THE REQUEST CHANGES, and not past
               that: `s_rjSerial` keeps this request's serial, and the line
               below that drops `have` fires only when the serial moves, on a
               map change -- what the image holds was painted for the OLD
               request. */
            plog(d, "terr: the restore of the tile atlas failed on this lane; "
                    "what it painted stands until the request changes, and "
                    "nothing more is queued");
            rjobs_free(d);
            s_rjTried = 1;                 /* it will fail the same way again  */
        }
        return;
    }
    rjobs_free(d);
    /* PAST THIS POINT NO JOB IS PAINTING THIS REQUEST. When the serial has
       moved, `have` drops here and every path below starts from it: what the
       image holds was painted for the PREVIOUS request, over the previous map's
       rectangles, and `have` is what tells the shader to sample it. Leaving it
       set is a silently WRONG picture rather than a missing one -- the old
       map's colours over this one -- which is the failure class this stack is
       worst at. Dropping it falls back to the base atlas, which is the
       documented Classic++ fallback. The palette serial moving is the same
       fact about colour: the picture was painted in the old table's, and the
       layout moving is the same fact about addressing: the shader would read
       the picture's cells in the other layout. All three unmoved is a job that
       failed on this request, and its picture stands (above). */
    if (s_rjSerial != t->restoreSerial || s_rjPal != t->palSerial || s_rjNb != s_nbMode)
        s_rgbAtlas.have = 0;
    /* a refusal holds for the epoch of its attempt (tagpu_vk_restore.h) */
    if (s_rjTried && s_rjEpoch != tagpu_vk_restore_epoch()) s_rjTried = 0;
    if (s_rjTried) return;
    s_rjEpoch = tagpu_vk_restore_epoch();
    /* THE DESTINATION AND THE SOURCE BOTH HAVE TO BE THERE. `img` absent means
       the device refused the image (the resize above reads that way); `have`
       absent on the base atlas means its upload has not been recorded yet,
       and a FILL over an image with no contents would paint undefined texels
       over the world. Neither is an error -- the next frame asks again. */
    if (!s_rgbAtlas.img || !s_rgbAtlas.view || !s_base.view || !s_base.have) return;
    /* THE PER-TILE ATLAS IS THE BASE ATLAS'S PAGES, layer for layer; the neighbourhood atlas is
       one image, over a base atlas of one page (`nb_choose`) */
    if (s_nbMode ? (s_rgbAtlas.layers != 1 || s_base.layers != 1)
                 : (s_rgbAtlas.layers != s_base.layers || s_rgbAtlas.h != s_base.h)) return;
    /* a neighbourhood job starts on a frame whose hand-over carries its keys */
    if (s_nbMode && !t->nbOn) return;
    /* THE CONSUMER IS WHAT ASKS THE DEVICE, and that is deliberate: `up`
       loads the model off disk, so a session that never publishes a request
       never pays for it. It latches its verdict, so this is one integer
       compare on every frame after the first. */
    if (!tagpu_vk_restore_up(d)) { s_rjTried = 1; return; }
    /* A FED JOB IS NOT A ONE-SHOT: its queue drains between feeds, and the
       feed says when it is finished */
    {
        int pg, ok = 1;
        s_rjN = s_nbMode ? 1 : s_base.layers;
        for (pg = 0; pg < s_rjN && ok; pg++) {
            char tag[16];
            if (s_rjN == 1) _snprintf(tag, sizeof tag, "terr");
            else _snprintf(tag, sizeof tag, "terr%d", pg);
            tag[sizeof tag - 1] = 0;
            s_rjobs[pg] = tagpu_vk_restore_job_new(d, tag, 0, !s_nbMode, TAGPU_RM_TINY, 0,
                                                   s_base.img, s_base.lview[pg], s_base.w, s_base.h, 0,
                                                   t->pal,
                                                   s_rgbAtlas.img, s_rgbAtlas.lview[pg],
                                                   s_rgbAtlas.w, s_rgbAtlas.h);
            if (!s_rjobs[pg]) ok = 0;
            else tagpu_vk_restore_job_layers(s_rjobs[pg], pg, pg);
        }
        if (!ok) {
            rjobs_free(d);
            s_rjTried = 1;                 /* the reason is already in the log */
            return;
        }
    }
    s_rjGen++;
    /* THE LIST IN THE LAYOUT THE IMAGE WAS SIZED FOR: `s_nbMode` chose the
       image's size in this frame's `prepare`, and a later change of it is a
       new job (`s_rjNb`, above), so the frames and the image agree. Per tile,
       each frame goes to the job of the page its cell is on, its two origins
       moved into that page -- a tile's frame reads and writes its own cell
       alone, so no frame crosses a page */
    if (!(s_nbMode ? nb_feed(d, t) : feed_pages(t))) {
        plog(d, "terr: %d restore frames would not queue - nothing restored here",
             s_nbMode ? t->nbN : t->restoreN);
        rjobs_free(d);
        s_rjTried = 1;
        return;
    }
    rjobs_share();
    s_rjSerial = t->restoreSerial;
    s_rjPal = t->palSerial;
    s_rjNb = s_nbMode;
    s_rjPainted = 0;
    plog(d, "terr: restoring the tile atlas HERE - %d %s over %dx%d x%d, "
            "serial %u", s_nbMode ? t->nbN : t->restoreN,
         s_nbMode ? "neighbourhoods" : "tiles", s_rgbAtlas.w, s_rgbAtlas.h, s_rjN,
         t->restoreSerial);
}

/* ---- THE MIP CHAINS, maintained ---------------------------------------------------------- */

static void chain_kill_views(const TAGPU_VKPASS* d, VkImageView v[][TAGPU_CHAIN_LEVELS])
{
    int i, p;
    for (p = 0; p < TAGPU_TERR_MAX_PAGES; p++)
        for (i = 0; i < TAGPU_CHAIN_LEVELS; i++)
            if (v[p][i]) { vkDestroyImageView(d->dev, v[p][i], NULL); v[p][i] = VK_NULL_HANDLE; }
}

static void chain_kill(const TAGPU_VKPASS* d, CHAIN* c)
{
    chain_kill_views(d, c->lvl);
    chain_kill_views(d, c->oldLvl);
    kill_image(d, &c->sh.img, &c->sh.mem, &c->sh.view);
    kill_image(d, &c->sh.oldImg, &c->sh.oldMem, &c->sh.oldView);
    memset(c, 0, sizeof *c);
}

/* `shared_resize` for a chain of `cols` x `rows` cells a page and `layers` pages, and its level
   views retire with it: the same one-retire-at-a-time rule and the same `pending` mask, cleared
   by `chain_slot_done` at the top of each slot's `prepare`. 0 when a retire is still clearing or
   the device refused the image (and then `sh.img` is NULL); either way the frame draws on, at
   level 0 for this chain. */
static int chain_resize(const TAGPU_VKPASS* d, CHAIN* c, int cols, int rows, int layers)
{
    SHARED* sh = &c->sh;
    int i, p;
    if (layers < 1 || layers > TAGPU_TERR_MAX_PAGES) return 0;
    if (sh->img && c->cols == cols && c->rows == rows && sh->layers == layers) return 1;
    if (sh->oldImg) return 0;
    if (sh->img) {
        sh->oldImg = sh->img; sh->oldMem = sh->mem; sh->oldView = sh->view;
        memcpy(c->oldLvl, c->lvl, sizeof c->lvl);
        memset(c->lvl, 0, sizeof c->lvl);
        sh->img = VK_NULL_HANDLE; sh->mem = VK_NULL_HANDLE; sh->view = VK_NULL_HANDLE;
        sh->pending = d->slots >= 32 ? 0xFFFFFFFFu : ((1u << d->slots) - 1u);
    }
    sh->w = sh->h = 0; sh->layers = 0; sh->have = 0;
    c->cols = c->rows = 0; c->laid = 0; c->srcSerial = c->srcPal = c->gen = 0;
    if (!mk_image(d, cols * TAGPU_CHAIN_CELL, rows * TAGPU_CHAIN_CELL, VK_FORMAT_R8G8B8A8_UNORM,
                  VK_IMAGE_ASPECT_COLOR_BIT, CHAIN_USAGE, TAGPU_CHAIN_LEVELS, layers, 1,
                  &sh->img, &sh->mem, &sh->view))
        goto fail;
    for (p = 0; p < layers; p++)
        for (i = 0; i < TAGPU_CHAIN_LEVELS; i++) {
            VkImageViewCreateInfo ivi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
            ivi.image = sh->img;
            ivi.viewType = VK_IMAGE_VIEW_TYPE_2D;
            ivi.format = VK_FORMAT_R8G8B8A8_UNORM;
            ivi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            ivi.subresourceRange.baseMipLevel = (uint32_t)i;
            ivi.subresourceRange.levelCount = 1;
            ivi.subresourceRange.baseArrayLayer = (uint32_t)p;
            ivi.subresourceRange.layerCount = 1;
            if (vkCreateImageView(d->dev, &ivi, NULL, &c->lvl[p][i]) != VK_SUCCESS) goto fail;
        }
    c->cols = cols; c->rows = rows;
    sh->w = cols * TAGPU_CHAIN_CELL; sh->h = rows * TAGPU_CHAIN_CELL; sh->layers = layers;
    sh->array = 1;
    return 1;
fail:
    chain_kill_views(d, c->lvl);
    kill_image(d, &sh->img, &sh->mem, &sh->view);
    return 0;
}

/* `shared_slot_done` for a chain, and the argument is the same: see it. */
static void chain_slot_done(const TAGPU_VKPASS* d, CHAIN* c, uint32_t slot)
{
    if (!c->sh.oldImg) return;
    c->sh.pending &= ~(1u << slot);
    if (c->sh.pending == 0) {
        chain_kill_views(d, c->oldLvl);
        kill_image(d, &c->sh.oldImg, &c->sh.oldMem, &c->sh.oldView);
    }
}

/* Size `c` for the atlas of `layers` pages of `w` x `h` on CELL_PITCH, unless that size was
   refused. `fits` asks the memory rule first (D10, the restored chain's), and a refusal of either
   kind is said once per size. 1 when the chain stands at the atlas's grid. */
static int chain_for(const TAGPU_VKPASS* d, CHAIN* c, int w, int h, int layers, int fits,
                     const char* what)
{
    int cols = w / CELL_PITCH, rows = h / CELL_PITCH;
    char why[160];
    if (cols < 1 || rows < 1 || cols * CELL_PITCH != w || rows * CELL_PITCH != h) return 0;
    if (c->sh.img && c->cols == cols && c->rows == rows && c->sh.layers == layers) return 1;
    if (c->noCols == cols && c->noRows == rows && c->noLayers == layers) return 0;
    if (c->sh.oldImg) return 0;                /* a retire is clearing: the next frame */
    if (fits && !tagpu_vk_restore_fits(d, (unsigned long long)cols * (unsigned long long)rows *
                                          (unsigned long long)layers * TAGPU_CHAIN_TEXELS * 4ull,
                                       why, sizeof why)) {
        c->noCols = cols; c->noRows = rows; c->noLayers = layers;
        plog(d, "terr: the restored chain does not fit: %s - the far zoom draws the base chain "
                "under Classic++", why);
        return 0;
    }
    if (!chain_resize(d, c, cols, rows, layers)) {
        if (c->sh.oldImg) return 0;
        c->noCols = cols; c->noRows = rows; c->noLayers = layers;
        plog(d, "terr: the device refused the %s chain of %dx%d cells - the far zoom draws %s",
             what, cols, rows, fits ? "the base chain under Classic++" : "level 0");
        return 0;
    }
    return 1;
}

/* THE REDUCER'S SET, written in this slot's `prepare` before its first use in this command
   buffer and not again in it: a set may not be updated once a command buffer being recorded has
   bound it. `src` is the atlas's level 0, sampled in SHADER_READ_ONLY_OPTIMAL, its layout between
   uploads and between the restorer's slices. Binding 7 is the palette words at CNT_PALOFF when
   `pal` (the base chain, whose source is indices: table form 2), and otherwise the counters: the
   plain grid form never reads it, and the set needs a valid buffer there. */
static void chain_set(const TAGPU_VKPASS* d, const SLOT* s, VkDescriptorSet set, VkImageView src,
                      const CHAIN* c, int page, int pal)
{
    VkDescriptorBufferInfo bp;
    VkDescriptorImageInfo ii[1 + TAGPU_CHAIN_LEVELS];
    VkDescriptorBufferInfo bi;
    VkWriteDescriptorSet wr[3 + TAGPU_CHAIN_LEVELS];
    int i;
    memset(ii, 0, sizeof ii); memset(&bi, 0, sizeof bi); memset(wr, 0, sizeof wr);
    ii[0].sampler = s_samp; ii[0].imageView = src;
    ii[0].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    wr[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    wr[0].dstSet = set; wr[0].dstBinding = 0; wr[0].descriptorCount = 1;
    wr[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; wr[0].pImageInfo = &ii[0];
    for (i = 0; i < TAGPU_CHAIN_LEVELS; i++) {
        ii[1 + i].imageView = c->lvl[page][i];
        ii[1 + i].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
        wr[1 + i] = wr[0];
        wr[1 + i].dstBinding = (uint32_t)(1 + i);
        wr[1 + i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        wr[1 + i].pImageInfo = &ii[1 + i];
    }
    bi.buffer = s->cnt; bi.offset = 0; bi.range = 16;
    wr[6] = wr[0];
    wr[6].dstBinding = 6;
    wr[6].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    wr[6].pImageInfo = NULL; wr[6].pBufferInfo = &bi;
    bp.buffer = s->cnt; bp.offset = pal ? CNT_PALOFF : 0; bp.range = pal ? 256 * 4 : 16;
    wr[7] = wr[6];
    wr[7].dstBinding = 7;
    wr[7].pBufferInfo = &bp;
    vkUpdateDescriptorSets(d->dev, 3 + TAGPU_CHAIN_LEVELS, wr, 0, NULL);
}

/* the neighbourhood ledger's cells, x | y << 16, grown as a slice needs and kept */
static uint32_t* s_rcCells;
static int       s_rcCap;

/* THE ORACLE'S HALF AT THE NEXT `prepare` of the slot that recorded a check: its fence has
   signalled, so the counters and the copy are the device's finished words. The copy is compared
   with tagpu_chain_ref over the same cells, from the hand-over's atlas expanded through its
   palette as the reducer's table form 2 reads it -- only while the atlas and the palette are
   still the ones the chain was reduced from. */
/* the GPU side packs 16 cells (below and at the record); the producer copies
   TAGPU_TERR_SAMPLES tiles for them, at the same c_j */
typedef char chain_samples_are_16[TAGPU_TERR_SAMPLES == 16 ? 1 : -1];

static void chain_check_read(const TAGPU_VKPASS* d, SLOT* s, const TAGPU_TERRHAND* t)
{
    const uint32_t* n = (const uint32_t*)s->cntMap;
    char cpu[24], rest[96];
    if (!s->chkOwed) return;
    s->chkOwed = 0;
    if (!n || !s->chkMap) return;
    if (t->samples && t->sampleCells == s->chkCells && t->pal &&
        t->atlasSerial == s->chkSerial && t->palSerial == s->chkPal) {
        unsigned char tile[32 * 32 * 4], ref[TAGPU_CHAIN_TEXELS * 4];
        int j, i, bad = 0;
        for (j = 0; j < 16; j++) {
            int c = (int)((long long)j * s->chkCells / 16);
            int cx = c % s->chkCols, cy = c / s->chkCols;
            const unsigned char* got = s->chkMap + (size_t)j * TAGPU_CHAIN_TEXELS * 4;
            if ((cx + 1) * CELL_PITCH > t->atlasW || (cy + 1) * CELL_PITCH > t->atlasH) { bad = -1; break; }
            tagpu_pal_expand(tile, t->samples + (size_t)j * 1024, NULL, 32, 0, 0, 32, 32, t->pal, NULL);
            tagpu_chain_ref(tile, 32 * 4, 0, 0, 32, 32, ref);
            for (i = 0; i < TAGPU_CHAIN_TEXELS; i++)
                if (memcmp(ref + i * 4, got + i * 4, 4)) bad++;
        }
        if (bad < 0) _snprintf(cpu, sizeof cpu, "outside");
        else _snprintf(cpu, sizeof cpu, "%d", bad);
    } else {
        _snprintf(cpu, sizeof cpu, "skipped");
    }
    cpu[sizeof cpu - 1] = 0;
    if (s->chkRest)
        _snprintf(rest, sizeof rest, "rest gpu-differ=%u/%u job=%u painted=%d mode=%s",
                  n[2], n[3], s->chkGen, s->chkPainted, s->chkNb ? "nbhd" : "tile");
    else
        _snprintf(rest, sizeof rest, "rest none");
    rest[sizeof rest - 1] = 0;
    plog(d, "terr: chain check: base cells=16 cpu-differ=%s gpu-differ=%u/%u | %s",
         cpu, n[0], n[1], rest);
}

/* THE LEDGER'S INVARIANT. After `chain_maintain` the restored chain is reduce(level 0) for every
   cell, where level 0 is as the previous frame's restore slice left it -- the slice of THIS frame
   runs after every `prepare` (tagpu_vk.c), so the chain trails level 0 by one slice: an ordering,
   not a race, and exact for the paints it covers; a cell not reduced yet shows its base chain for
   that frame. Three facts make it hold:

     (a) A NEW TERRAIN JOB CLEARS ITS DESTINATION AT ITS FIRST OUT, not when it is made: every
         terrain job is made with `repaint` 0 (`restore_want`'s tagpu_vk_restore_job_new), and
         the restorer's `dst_ready` clears at the first OUT, which is also what moves `painted`.
         So until `painted` moves, level 0 is what the previous job left: a job made again on an
         unchanged request -- after a failure, once the restorer epoch moves -- keeps `have`, and
         the chain is KEPT, not cleared; and the generation's first paint is reduced WHOLE, never
         through the list, because that OUT cleared level 0 first. The rule is
         tagpu_chain_rest_step (inc/tagpu_chain.h), which tools/replay/chain_test.c drives through
         a restart.
     (b) THE NEIGHBOURHOOD QUEUE IS FIFO: every neighbourhood frame is one size class, and
         `form_batch` takes the head's class in queue order (tagpu_restore_core.c;
         compute-restorer.md "Not painted is exact"). So painted = P means places [0, P) are
         painted, and each place's key is `s_nbAt[place]`.
         IF NEIGHBOURHOOD FRAMES EVER GET A SECOND SIZE CLASS, (b) FAILS; the oracle's
         `rest gpu-differ` names it.
     (c) PER-TILE FRAMES ARE NOT FIFO -- two size classes, wrapping and not -- so that chain is
         reduced whole whenever `painted` moves: bounded by the atlas's cells (at most 256 x 256),
         and only for the one-shot list (226-258 ms on the reference setup, MEASURED,
         compute-restorer.md).

   `painted` is the job's count while the picture stands (`s_rgbAtlas.have`, which also says the
   atlas has left UNDEFINED and may be sampled) and 0 otherwise; a job given up keeps its last
   count in `s_rjPainted`, so the paints of its last slice are still reduced. The generation key is
   `s_rjGen`, moved by every terrain job made, and uRestChain requires `gen == s_rjGen`.

   IT RUNS HERE, IN THE PASS'S `prepare`, AND NOT AS A CALLBACK IN THE RESTORER'S SLICE: a crash
   inside tagpu_vk_restore_step is blamed on the restorer and turns it off for the driver
   (compute-restorer.md D14), and the chain's code must not run there.

   Called once per `prepare`, after `restore_want` (so the job and its count are this frame's) and
   before `shared_bind`, which names what this decides. */
static void chain_maintain(const TAGPU_VKPASS* d, VkCommandBuffer cb, uint32_t slot,
                           const TAGPU_TERRHAND* t)
{
    SLOT* s = &s_slot[slot];
    VkImage fresh[2];
    int nFresh = 0, baseOk, restOk, doB = 0, clrR = 0, keepR = 0, wholeR = 0, nList = 0, newGen = 0;
    int painted = 0, check = 0, checkR = 0, P = 0, i, p, totB, totR;
    s_lodOk = 0;
    if (!s_chainsOn || !s->cnt || !s->csB[0] || !s->csR[0]) return;

    /* 1. THE SIZES, the atlases' grids. A chain that cannot stand forces its consumer to
          level 0 (or to the base chain) and never refuses a frame. */
    baseOk = s_base.img && s_base.view &&
             chain_for(d, &s_chainB, s_base.w, s_base.h, s_base.layers, 0, "base");
    restOk = s_rgbAtlas.img && s_rgbAtlas.view &&
             chain_for(d, &s_chainR, s_rgbAtlas.w, s_rgbAtlas.h, s_rgbAtlas.layers, 1, "restored");
    /* THE ROWS EACH CHAIN REALLY HAS: a paged atlas's are the tile atlas's, and one page's are
       its image's -- the neighbourhood atlas, or a map on one page */
    totB = s_base.layers > 1 ? s_atlasRows : s_chainB.rows;
    totR = s_rgbAtlas.layers > 1 ? s_atlasRows : s_chainR.rows;

    /* 2. THE BASE CHAIN: once per map and per palette move -- its texels are colours, the
          base atlas's are indices -- after the banded upload, which is complete before its call
          returned (tagpu_vk_stage.h) */
    if (baseOk && s_base.have &&
        (!s_chainB.sh.have || s_chainB.srcSerial != s_base.serial || s_chainB.srcPal != t->palSerial))
        doB = 1;

    /* 3. THE RESTORED CHAIN, the ledger above: the action is tagpu_chain_rest_step's, and it
          updates the chain's state as the action is recorded below. A list the queue cannot
          back becomes a whole reduction, which leaves the same state. */
    if (restOk) {
        const int from = s_rcDone;
        int act;
        painted = s_rgbAtlas.have ? s_rjPainted : 0;
        newGen = !s_chainR.sh.have || s_chainR.gen != s_rjGen;
        act = tagpu_chain_rest_step(&s_chainR.sh.have, &s_chainR.gen, &s_rcDone, &s_rcWhole,
                                    s_rjGen, s_rgbAtlas.have, s_rjPainted, s_nbMode);
        clrR = act == TAGPU_RC_CLEAR;
        keepR = act == TAGPU_RC_KEEP;
        wholeR = act == TAGPU_RC_WHOLE;
        /* the ledger's list is the neighbourhood atlas's, one image: a paged chain is reduced
           whole, which leaves the same state */
        if (act == TAGPU_RC_LIST && s_rgbAtlas.layers != 1) { act = TAGPU_RC_WHOLE; wholeR = 1; }
        if (act == TAGPU_RC_LIST) {
            if (s_nbGen != s_rjGen || !s_nbAt || painted > s_nbAdded) {
                /* the count is data that does not hold against the queue it counts */
                if (!s_rcSaidLate) {
                    s_rcSaidLate = 1;
                    plog(d, "terr: the restored chain's ledger cannot follow the queue (painted %d, "
                            "queued %d) - it reduces the whole chain", painted, s_nbAdded);
                }
                wholeR = 1;
            } else {
                int cells = s_chainR.cols * s_chainR.rows;
                P = painted;
                if (P - from > s_rcCap) {
                    int cap = s_rcCap ? s_rcCap : 256;
                    uint32_t* g;
                    while (cap < P - from) cap *= 2;
                    g = (uint32_t*)realloc(s_rcCells, (size_t)cap * sizeof *g);
                    if (g) { s_rcCells = g; s_rcCap = cap; }
                }
                if (P - from > s_rcCap) {
                    wholeR = 1;
                } else {
                    for (i = from; i < P; i++) {
                        int k = s_nbAt[i];
                        /* a key is bounded by the chain's own cells before it names one */
                        if (k < 0 || k >= cells) { wholeR = 1; break; }
                        s_rcCells[nList++] = (uint32_t)(k % s_chainR.cols) |
                                             (uint32_t)(k / s_chainR.cols) << 16;
                    }
                    if (wholeR) nList = 0;
                }
            }
        }
    }

    /* 4. THE ORACLE (tagpu_chaincheck.on), every 120 frames, on a slot whose last check was read,
          and only of a chain that is current once the work above is recorded (`s_lodOk`, below).
          Decided here because the sets are written once, before their first use. */
    if (!tagpu_vk_chaincheck_armed(d->frame)) {
        chk_free(d, s);
    } else if (!s->chkOwed && d->frame - s_chkFrame >= 120 && baseOk && s_base.have) {
        if (!s->chk && !mk_buffer(d, CHK_BYTES, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                  VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                  VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                  &s->chk, &s->chkMem, &s->chkMap))
            chk_free(d, s);
        else
            check = 1;
        /* the restored chain whenever the atlas is a picture -- the kept window of a restart
           included, where it mirrors the previous job's level 0 */
        checkR = check && restOk && s_rgbAtlas.have;
    }

    /* the table the base chain reads its indices through, the engine's entry with alpha 255 as
       tagpu_pal_expand gives it: written here, where the slot's fence says its last reader is
       done */
    if (doB || check) {
        uint32_t* w = (uint32_t*)(s->cntMap + CNT_PALOFF);
        for (i = 0; i < 256; i++)
            w[i] = (uint32_t)t->pal[4 * i] | (uint32_t)t->pal[4 * i + 1] << 8 |
                   (uint32_t)t->pal[4 * i + 2] << 16 | 0xFF000000u;
        for (p = 0; p < s_chainB.sh.layers; p++)
            chain_set(d, s, s->csB[p], s_base.lview[p], &s_chainB, p, 1);
    }
    if (wholeR || nList || checkR)
        for (p = 0; p < s_chainR.sh.layers; p++)
            chain_set(d, s, s->csR[p], s_rgbAtlas.lview[p], &s_chainR, p, 0);
    if (doB || clrR || wholeR || nList) {
        TAGPU_CHAINJOB j;
        if (doB && !s_chainB.laid) { fresh[nFresh++] = s_chainB.sh.img; s_chainB.laid = 1; }
        if (!s_chainR.laid && (clrR || wholeR || nList)) { fresh[nFresh++] = s_chainR.sh.img; s_chainR.laid = 1; }
        tagpu_vk_chain_begin(cb, fresh, nFresh);
        memset(&j, 0, sizeof j);
        j.pitch = CELL_PITCH; j.border = CELL_BORDER;
        if (doB) {
            int all = 0;
            j.first = 0; j.cols = s_chainB.cols; j.table = 2;
            for (p = 0; p < s_chainB.sh.layers; p++) {
                j.count = s_chainB.cols * PAGE_ROWS(s_chainB.rows, p, totB);
                if (j.count > 0) tagpu_vk_chain_record(cb, s->csB[p], &j);
                all += j.count;
            }
            j.table = 0;
            s_chainB.sh.have = 1;
            s_chainB.srcSerial = s_base.serial; s_chainB.srcPal = t->palSerial;
            plog(d, "terr: chain base %dx%d x%d (5 levels) reduced, %d cells, atlas serial %u",
                 s_chainB.sh.w, s_chainB.sh.h, s_chainB.sh.layers, all, s_base.serial);
        }
        if (clrR) {
            tagpu_vk_chain_clear(cb, s_chainR.sh.img);
        } else if (wholeR) {
            j.first = 0; j.cols = s_chainR.cols; j.cells = NULL;
            for (p = 0; p < s_chainR.sh.layers; p++) {
                j.count = s_chainR.cols * PAGE_ROWS(s_chainR.rows, p, totR);
                if (j.count > 0) tagpu_vk_chain_record(cb, s->csR[p], &j);
            }
        } else if (nList) {
            j.first = 0; j.count = nList; j.cols = s_chainR.cols; j.cells = s_rcCells;
            tagpu_vk_chain_record(cb, s->csR[0], &j);
            s_rcKeys += nList;
            s_rcPushes += (nList + 23) / 24;
        }
        tagpu_vk_chain_end(cb);
    }
    if (newGen && (clrR || keepR || wholeR)) {
        plog(d, "terr: chain rest %dx%d x%d %s %d cells, job %u", s_chainR.sh.w, s_chainR.sh.h,
             s_chainR.sh.layers,
             clrR ? "cleared" : keepR ? "kept (level 0 stands until the job's first paint)"
                  : "reduced whole", s_chainR.cols * totR, s_rjGen);
        s_rcKeys = 0; s_rcPushes = 0; s_rcSaidLate = 0;
    }

    s_lodOk = baseOk && s_chainB.laid && s_chainB.sh.have &&
              s_chainB.srcSerial == s_base.serial && s_chainB.srcPal == t->palSerial;

    if (check && s_lodOk) {
        VkBufferImageCopy rg[16 * TAGPU_CHAIN_LEVELS];
        TAGPU_CHAINJOB j;
        int n = 0, cells = s_chainB.cols * totB, L;
        int restNow = checkR && s_chainR.laid && s_chainR.sh.have && s_chainR.gen == s_rjGen;
        vkCmdFillBuffer(cb, s->cnt, 0, 16, 0);
        tagpu_vk_chain_check_begin(cb);
        memset(&j, 0, sizeof j);
        j.pitch = CELL_PITCH; j.border = CELL_BORDER;
        j.first = 0; j.cols = s_chainB.cols; j.check = 1; j.table = 2;
        for (p = 0; p < s_chainB.sh.layers; p++) {
            j.count = s_chainB.cols * PAGE_ROWS(s_chainB.rows, p, totB);
            if (j.count > 0) tagpu_vk_chain_record(cb, s->csB[p], &j);
        }
        if (restNow) {
            j.cols = s_chainR.cols; j.check = 2; j.table = 0;
            for (p = 0; p < s_chainR.sh.layers; p++) {
                j.count = s_chainR.cols * PAGE_ROWS(s_chainR.rows, p, totR);
                if (j.count > 0) tagpu_vk_chain_record(cb, s->csR[p], &j);
            }
        }
        /* 16 cells c_j = j * cells / 16 of the whole atlas, every level, packed as tagpu_chain_ref
           lays one out; cell row cy is row cy % rows of page cy / rows */
        memset(rg, 0, sizeof rg);
        for (i = 0; i < 16; i++) {
            int c = (int)((long long)i * cells / 16), cx = c % s_chainB.cols, cy = c / s_chainB.cols;
            VkDeviceSize at = (VkDeviceSize)i * TAGPU_CHAIN_TEXELS * 4;
            for (L = 0; L < TAGPU_CHAIN_LEVELS; L++) {
                int side = TAGPU_CHAIN_CELL >> L;
                rg[n].bufferOffset = at;
                rg[n].imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                rg[n].imageSubresource.mipLevel = (uint32_t)L;
                rg[n].imageSubresource.baseArrayLayer = (uint32_t)(cy / s_chainB.rows);
                rg[n].imageSubresource.layerCount = 1;
                rg[n].imageOffset.x = cx * side; rg[n].imageOffset.y = (cy % s_chainB.rows) * side;
                rg[n].imageExtent.width = (uint32_t)side; rg[n].imageExtent.height = (uint32_t)side;
                rg[n].imageExtent.depth = 1;
                at += (VkDeviceSize)side * side * 4;
                n++;
            }
        }
        vkCmdCopyImageToBuffer(cb, s_chainB.sh.img, VK_IMAGE_LAYOUT_GENERAL, s->chk, (uint32_t)n, rg);
        tagpu_vk_chain_check_end(cb);
        s->chkOwed = 1;
        s->chkRest = restNow;
        s->chkCols = s_chainB.cols; s->chkCells = cells;
        s->chkSerial = s_chainB.srcSerial; s->chkPal = s_chainB.srcPal;
        s->chkGen = s_rjGen; s->chkPainted = s_rcDone; s->chkNb = s_nbMode;
        s_chkFrame = d->frame;
    }
}

int tagpu_vk_terr_prepare(const TAGPU_VKPASS* d, VkCommandBuffer cb, uint32_t slot)
{
    TAGPU_TERRHAND t;
    SLOT* s;
    int restored;                       /* what the SHADER is told, see below */
    VkDeviceSize heightBytes, baseBytes, mapBytes, keyBytes;
    int doBase, doMap, doKeys, keysIn, rc;
    /* A UNION, NOT A CAST. Both blocks mix `int` and `float` members and
       writing an int through a float array is the aliasing rule broken at -O2,
       which is not a place to find out that the fog branch took a garbage
       uFog. */
    union { float f[UBLK_FS / 4]; int i[UBLK_FS / 4]; } ub;
    int fogW = 0, fogH = 0, hW = 1, hH = 1;
    int doHeight;

    if (s_state == ST_REFUSED) return 0;
    if (slot >= d->slots || slot >= TAGPU_VK_SLOTS) return 0;

    /* THE RETIRE ACCOUNTING, FIRST AND UNCONDITIONALLY, because from here on
       every path either draws or returns and both leave this slot's set unused
       until the next `shared_bind`. Doing it inside `shared_bind` instead would
       stall for ever on the one path that matters: a resize that cannot be
       applied because a retire is outstanding returns before binding, so the
       bit that would end the retire would never clear. See `shared_slot_done`. */
    if (s_state == ST_READY) {
        shared_slot_done(d, &s_height, slot);
        shared_slot_done(d, &s_rgbAtlas, slot);
        shared_slot_done(d, &s_base, slot);
        shared_slot_done(d, &s_tmap, slot);
        shared_slot_done(d, &s_keys, slot);
        chain_slot_done(d, &s_chainB, slot);
        chain_slot_done(d, &s_chainR, slot);
    }

    /* NOTHING IS BUILT UNTIL THERE IS SOMETHING TO DRAW, AND NOTHING PER-SLOT
       IS KEPT ONCE THERE IS NOT -- §2.28's rule. The SHARED images stay:
       they belong to every slot at once, so one slot going idle says nothing
       about them, and they come back only with the map. Giving slot `slot` back
       needs no new argument and no timer, because it is the same instant, and
       the same ownership, that the rest of this function writes it in. */
    if (!tagpu_terr_handover(&t, d->frame)) {
        if (s_state == ST_READY) slot_free(d, &s_slot[slot]);
        return 0;
    }

    if (s_state == ST_UNBUILT) {
        if (!build(d)) { tagpu_vk_terr_down(d); s_state = ST_REFUSED; s_downOwed = 1; return 0; }
        s_state = ST_READY;
    }
    shadow_ready(cb);

    /* THE CLASSIC++ RESTORED TILE ATLAS IS NOT A REASON TO REFUSE A FRAME.
       "Has this lane got the restored atlas YET" decides only whether
       `uRestored` is set and which view binding 41 names -- so a frame this
       lane has not restored draws the base atlas rather than not drawing. */
    /* THE CAST-SHADOW MAP IS DRAWN BY tagpu_vk_shadow.c, so the question is
       "is there a map for THIS frame". It is asked with our own frame number, which is what stops a
       map left standing from an earlier frame being sampled as though it were
       this one's -- and the shadow pass refuses any frame whose map holds a
       caster it has no copy of, so this refusal also carries every frame with a
       unit on screen until the unit pass lands.
       NOT LATCHED: `uShadowOn` follows the
       map, the map follows the casters, and a fixture walks in and out of both
       -- so a refusal here is a per-frame answer and the message is said once
       per run of them rather than once per session. */
    if (t.shadowOn && !tagpu_vk_shadow_ready(d->frame)) {
        if (!s_saidShadow) {
            s_saidShadow = 1;
            plog(d, "terr: the gather asks for the Classic++ cast-shadow map "
                    "and this frame's Vulkan map was not drawn (its casters are "
                    "not all on this side of the seam yet) - nothing drawn "
                    "rather than a different picture from our own oracle");
        }
        return 0;
    }
    if (!t.shadowOn || tagpu_vk_shadow_ready(d->frame)) s_saidShadow = 0;
    /* AND THE PCF HAS TO BE THE TWIN'S. `build_samplers` asked the device
       whether it will filter a depth format LINEARly and kept a NEAREST compare
       sampler when it will not; a 16-tap PCF through a NEAREST sampler is a
       different picture, so the frame stands down rather than draw one. */
    if (t.shadowOn && !s_cmpLinear) {
        if (!s_saidCmp) {
            s_saidCmp = 1;
            plog(d, "terr: the cast-shadow map is on and this device's compare "
                    "sampler could not be made LINEAR - nothing drawn while it "
                    "is, because a NEAREST PCF is not the twin's picture");
        }
        return 0;
    }

    /* THE BOUNDS, RE-CHECKED. Every one of these sizes an allocation or a
       memcpy, and a bound that lives in the file that produced the number is a
       bound only while both files are read together. */
    if (!t.atlasSerial) {
        /* SAID ONCE. The hand-over is published on tagpu_terr.c's 30-frame
           poll and the atlas cannot be laid out before the tile set is loaded,
           so the first frames of a session legitimately arrive without one. */
        if (!s_saidNoMirror) {
            s_saidNoMirror = 1;
            plog(d, "terr: no tile atlas laid out yet - nothing drawn until there is");
        }
        return 0;
    }
    s_saidNoMirror = 0;
    if (!t.pal) return 0;
    /* THE GRID SIZES THE DRAW, and its side is what keeps every column and row
       the vertex stage derives exact in float (tagpu_terr.c, above the VS) */
    if (t.cols < 1 || t.rows < 1 || t.cols > TAGPU_TERR_MAX_SIDE || t.rows > TAGPU_TERR_MAX_SIDE) {
        plog(d, "terr: a %dx%d grid is outside what this pass carries - nothing drawn",
             t.cols, t.rows);
        return 0;
    }
    /* THE TILE MAP SIZES AN IMAGE AND AN UPLOAD, and THE AREA IS WHAT KEEPS
       EVERY texelFetch INSIDE IT: a cell is fetched where it lies inside the
       area or where tagpu_edge_reflect folds it, in [0, area) -- so an area
       inside the tile map is the bound, and no other is needed */
    if (!t.tileMap || t.mapW < 1 || t.mapH < 1 || t.mapW > TILEMAP_MAXDIM || t.mapH > TILEMAP_MAXDIM) {
        plog(d, "terr: a %dx%d tile map is outside what this pass carries - nothing drawn",
             t.mapW, t.mapH);
        return 0;
    }
    if (t.areaW < 1 || t.areaH < 1 || t.areaW > t.mapW || t.areaH > t.mapH) {
        plog(d, "terr: an area of %dx%d cells is outside the %dx%d tile map - nothing drawn",
             t.areaW, t.areaH, t.mapW, t.mapH);
        return 0;
    }
    if (t.atlasW < CELL_PITCH || t.atlasW > TAGPU_TERR_ATLAS_W || t.atlasW % CELL_PITCH != 0 ||
        t.atlasPageH < CELL_PITCH || t.atlasPageH > TAGPU_TERR_ATLAS_W ||
        t.atlasPageH % CELL_PITCH != 0 ||
        t.atlasW > tagpu_vk_max_image_dim() || t.atlasPageH > tagpu_vk_max_image_dim() ||
        t.atlasH < CELL_PITCH || t.atlasH % CELL_PITCH != 0 ||
        t.atlasH > TAGPU_TERR_MAX_PAGES * t.atlasPageH ||
        t.atlasN < 0 || t.atlasN > (t.atlasW / CELL_PITCH) * (t.atlasH / CELL_PITCH)) {
        plog(d, "terr: a %dx%d tile atlas in pages of %d is outside what this pass carries - "
                "nothing drawn", t.atlasW, t.atlasH, t.atlasPageH);
        return 0;
    }
    s_pageRows = t.atlasPageH / CELL_PITCH;
    s_atlasRows = t.atlasH / CELL_PITCH;
    s_pages = (s_atlasRows + s_pageRows - 1) / s_pageRows;   /* 1..MAX_PAGES, above */
    /* A BAND IS ROWS OF THE ATLAS ABOVE, at most the band buffer's: what the
       copy below reads is bandRows * 34 rows of atlasW, inside both */
    if (t.band && (t.bandRows < 1 || t.bandRows > TAGPU_TERR_BAND_ROWS || t.bandRow < 0 ||
                   t.bandRow > s_atlasRows - t.bandRows)) {
        plog(d, "terr: a band of %d rows from row %d is outside the %d-row atlas - not taken",
             t.bandRows, t.bandRow, s_atlasRows);
        t.band = NULL;
    }
    if (t.height) {
        if (t.hW < 1 || t.hH < 1 || t.hW > HEIGHT_MAXDIM || t.hH > HEIGHT_MAXDIM) {
            plog(d, "terr: a %dx%d height grid is outside what this pass carries - nothing drawn",
                 t.hW, t.hH);
            return 0;
        }
        hW = t.hW; hH = t.hH;
    }
    /* FOG ON WITH NO SOURCE IS NOT A FRAME THIS PASS MAY DRAW: unfogged ground
       where the engine's frame is fogged would be a silent difference, so the
       frame stands down -- the answer this file gives for the restored atlas
       and the shadow map. The size is the slot's own image's, so uFogSize and
       the image the shader fetches from are one source (tagpu_vk_fog.c). */
    tagpu_vk_fog_size((int)slot, &fogW, &fogH);
    if ((t.fog & 1) && (fogW < 1 || fogH < 1)) return 0;

    s = &s_slot[slot];
    /* THIS SLOT IS OURS -- the seam waited on fence[slot] at the top of this
       frame, so the submit that last used these buffers, these images and this
       descriptor set has completed. That is what makes every write below safe
       with no device-wide wait. */

    /* THE SHARED IMAGES FIRST, because a resize that cannot be applied yet
       (one retire at a time) means this frame draws nothing at all rather than
       sampling the previous map's texels. */
    rjob_release_for(d, &s_base, t.atlasW, t.atlasPageH, s_pages);
    if (!shared_resize(d, &s_base, t.atlasW, t.atlasPageH, s_pages, 1, VK_FORMAT_R8_UNORM,
                       IMG_SAMPLED)) {
        if (!s_base.img) goto refuse;
        return 0;                          /* a retire is still clearing       */
    }
    /* WITH NO HEIGHT GRID THE IMAGE IS ONE TEXEL AND uHDim IS 0: the shader's `uHDim.x > 0.5` test is what keeps it
       unsampled, and a 1x1 image keeps the descriptor valid meanwhile. */
    if (!shared_resize(d, &s_height, hW, hH, 1, 0, VK_FORMAT_R8_UNORM, IMG_SAMPLED)) {
        if (!s_height.img) goto refuse;
        return 0;
    }
    /* THE TILE MAP AND THE KEYS, the level's. The keys image is the tile
       map's size while the hand-over carries keys. While it carries none,
       nothing reads the image (uNbhd is 0, below), so it is left as it is --
       an earlier map's keys, or one texel when there was never an image --
       and is not resized away and back each time the keys come and go: every
       resize is a retire, and a second one pending blanks the terrain. */
    keysIn = t.keys != NULL;
    if (!shared_resize(d, &s_tmap, t.mapW, t.mapH, 1, 0, VK_FORMAT_R16_UINT, IMG_SAMPLED)) {
        if (!s_tmap.img) goto refuse;
        return 0;
    }
    if ((keysIn || !s_keys.img) &&
        !shared_resize(d, &s_keys, keysIn ? t.mapW : 1, keysIn ? t.mapH : 1, 1, 0,
                       VK_FORMAT_R32_UINT, IMG_SAMPLED)) {
        if (!s_keys.img) goto refuse;
        return 0;
    }
    /* THE RESTORED ATLAS IS THE THIRD SHARED IMAGE, and it is sized HERE: after
       the bounds above and before `shared_bind` names its view. The frame LIST
       is the only thing that asks for it. The size is the ATLAS's, because
       terrain restores all of it.

       THE RETURN IS READ LIKE THE OTHER TWO IMAGES': an image still there means
       a retire is clearing and the frame waits; no image means the device
       refused, the view stays NULL, binding 41 keeps the base atlas's view,
       `uRestored` is 0 and `restore_want` below finds no destination. A device
       refusal is NOT fatal to the pass, which is why it does not `goto refuse`:
       the terrain draws the base atlas, which is what tagpu_vk_restore.h calls
       the shipped fallback.

       THE ORDERING IS FORCED: it has to come after the bounds, whose return it
       honours, and before `restore_want`, which needs the destination to
       exist before it can make a job. */
    if (t.restoreFrames && (!s_nbChosen || s_nbFor != t.restoreSerial ||
                            s_nbEpoch != tagpu_vk_restore_epoch())) {
        s_nbMode = nb_choose(d, &t);
        s_nbChosen = 1; s_nbFor = t.restoreSerial; s_nbEpoch = tagpu_vk_restore_epoch();
    }
    /* A FRAME WHOSE HAND-OVER CARRIES NO KEYS DOES NOT SIZE THE NEIGHBOURHOOD
       ATLAS: it has no size to give (`nbW` 0), and it draws its base atlas
       (`restored` below) while the atlas and its job stand. */
    if (t.restoreFrames && !(s_nbMode && !t.nbOn)) {
        /* THE PER-TILE ATLAS IS THE TILE ATLAS'S PAGES; the neighbourhood atlas is one image,
           which `nb_choose` only takes on a map of one page */
        const int rw = s_nbMode ? t.nbW : t.atlasW, rh = s_nbMode ? t.nbH : t.atlasPageH;
        const int rl = s_nbMode ? 1 : s_pages;
        rjob_release_for(d, &s_rgbAtlas, rw, rh, rl);
        /* tagpu_restorefault.on's `nballoc` stands in for the device refusing
           the neighbourhood atlas, where no image is there yet -- on the first
           map after the lane comes up: the state a refusal leaves once
           `shared_resize` has retired the old one */
        if ((s_nbMode && !s_rgbAtlas.img && tagpu_rguard_fault("nballoc")) ||
            !shared_resize(d, &s_rgbAtlas, rw, rh, rl, 1, VK_FORMAT_R8G8B8A8_UNORM, IMG_RESTORED)) {
            if (s_rgbAtlas.img) return 0;
            /* A REFUSED ALLOCATION FALLS BACK (D10): the per-tile atlas, sized
               on a later frame once the retire of the image this one replaced
               has cleared -- meanwhile the terrain draws its base atlas */
            if (s_nbMode) {
                plog(d, "terr: the device refused the %dx%d neighbourhood atlas - "
                        "the terrain restores per tile", t.nbW, t.nbH);
                s_nbMode = 0;
            }
        }
    }
    if (!slot_build(d, s)) goto refuse;
    if (!fog_bind(d, s, slot)) goto refuse;

    /* THE MAP-SCOPED UPLOADS SHARE THE SLOT'S BOUNDED STAGING
       (tagpu_vk_stage.h), allocated on the frame one of them is due and GIVEN
       BACK at this slot's next prepare on which none is -- the same fence,
       one turn of the slots later -- so a settled map holds none of it. The
       base atlas comes a band of atlas rows a frame, each past the cap on a wide
       atlas, so each goes through the staging's banded path.
       A FRAME WITH NO STAGING IS SKIPPED, NOT REFUSED: the serials are not
       advanced, and the next frame sends what this one could not. */
    doHeight = t.height ? (!s_height.have || s_height.serial != t.heightSerial)
                        : !s_height.have;
    /* THE BASE ATLAS COMES A BAND A FRAME (tagpu_terr.h `band`). A fill
       starts when the image does not hold this atlas and is not already being
       filled with it: an image `shared_resize` made or this pass's `down`
       zeroed has no fill, so a lost image is filled again from row 0 with
       nothing to detect but that. `have` drops for the whole fill. */
    if (!(s_base.have && s_base.serial == t.atlasSerial) && s_base.filling != t.atlasSerial) {
        /* A RESTORE JOB STILL RUNNING samples the image the bands are about
           to overwrite, and `tagpu_vk_restore_step` steps it every frame
           whatever this returns: it goes back here, as `rjob_release_for`
           sends one back for a resized image, and the next request after
           the fill starts a new one on the whole atlas. */
        if (s_rjN) {
            rjobs_free(d);
            s_rjSerial = 0; s_rjPainted = 0;
            s_rgbAtlas.have = 0;
        }
        s_base.filling = t.atlasSerial;
        s_base.next = 0;
        s_base.have = 0; s_base.serial = 0;
        s_baseFillFrame = d->frame;
        s_baseFillBands = 0;
    }
    doBase = !s_base.have && s_base.filling == t.atlasSerial && t.band &&
             t.bandRow == s_base.next;
    /* THE ASK FOR THE NEXT FRAME'S BAND, made here so that a frame which
       returns before its upload still leaves one standing, and made again
       below once this frame's band has moved `next` */
    tagpu_terr_atlas_want(t.atlasSerial, s_base.have ? -1 : s_base.next);
    doMap = !s_tmap.have || s_tmap.serial != t.mapSerial;
    doKeys = keysIn ? (!s_keys.have || s_keys.serial != t.keySerial) : !s_keys.have;
    if (doHeight || doBase || doMap || doKeys) {
        VkDeviceSize row = (VkDeviceSize)t.atlasW;
        if ((VkDeviceSize)t.mapW * 4 > row) row = (VkDeviceSize)t.mapW * 4;
        heightBytes = doHeight ? (VkDeviceSize)hW * hH : 0;
        baseBytes = doBase ? (VkDeviceSize)t.atlasW * t.bandRows * CELL_PITCH : 0;
        mapBytes = doMap ? (VkDeviceSize)t.mapW * t.mapH * 2 : 0;
        keyBytes = doKeys ? (keysIn ? (VkDeviceSize)t.mapW * t.mapH * 4 : 4) : 0;
        if (!tagpu_vk_stage_begin(d, &s->stage, ALIGN4(heightBytes) + ALIGN4(baseBytes) +
                                  ALIGN4(mapBytes) + keyBytes, row))
            return 0;
        /* ALL ARE WAITS (tagpu_vk_stage.h), so each says why it is here: a
           level's new atlas, grid, tile map or keys, or the pass's first
           upload -- none of them a frame of play */
        if (doHeight || doMap || doKeys || (doBase && s_base.next == 0))
            plog(d, "terr: %s%s%s%s, %u KB, through the banded path - %s",
                 doBase ? "the base atlas's first band " : "", doHeight ? "the height grid " : "",
                 doMap ? "the tile map " : "", doKeys ? "the keys " : "",
                 (unsigned)((ALIGN4(heightBytes) + ALIGN4(baseBytes) + ALIGN4(mapBytes) + keyBytes) >> 10),
                 !s_height.have || !s_tmap.have || !s_keys.have
                     ? "the first upload since the images were made"
                 : doHeight || doMap || doKeys
                     ? "a new level's atlas, height grid, tile map or keys"
                 : "the base atlas from row 0: a new level's, or its image was made again");
        if (doHeight) {
            /* no grid: one zero texel, which the shader never reads */
            static const unsigned char zero = 0;
            rc = t.height
                ? tagpu_vk_stage_copy(d, cb, &s->stage, s_height.img, s_height.have,
                                      t.height, hW, hW, hH, 1)
                : tagpu_vk_stage_copy(d, cb, &s->stage, s_height.img, s_height.have,
                                      &zero, 1, 1, 1, 1);
            if (rc < 0) goto refuse;
            if (rc == 0) return 0;
            s_height.have = 1;
            s_height.serial = t.height ? t.heightSerial : 0;
        }
        if (doBase) {
            /* THE BAND INTO ITS PAGES: atlas row r is row r % pageRows of
               layer r / pageRows, so a band crossing a page boundary is two
               copies. A frame that could not send the whole band leaves `next`
               where it was, and the band is asked for and sent again. */
            int r = t.bandRow, left = t.bandRows;
            while (left > 0) {
                const int pg = r / s_pageRows, inPage = r % s_pageRows;
                const int k = left < s_pageRows - inPage ? left : s_pageRows - inPage;
                rc = tagpu_vk_stage_copy_rows(d, cb, &s->stage, s_base.img, pg,
                                              (int)((s_base.laid >> pg) & 1u),
                                              t.band + (size_t)(r - t.bandRow) * CELL_PITCH * t.atlasW,
                                              t.atlasW, inPage * CELL_PITCH, t.atlasW,
                                              k * CELL_PITCH, 1);
                if (rc < 0) goto refuse;
                if (rc == 0) return 0;
                s_base.laid |= 1u << pg;
                r += k; left -= k;
            }
            s_base.next = r;
            s_baseFillBands++;
            if (s_base.next >= s_atlasRows) {
                s_base.have = 1;
                s_base.serial = t.atlasSerial;
                plog(d, "terr: the base atlas filled - %d rows in %d band(s) over %u frame(s)",
                     s_atlasRows, s_baseFillBands, d->frame - s_baseFillFrame + 1);
            }
            tagpu_terr_atlas_want(t.atlasSerial, s_base.have ? -1 : s_base.next);
        }
        /* THE TWO THE VERTEX STAGE READS. Each copy is ordered after every
           earlier frame's reads of the same image by the stage's own barrier:
           its source scope is the FRAGMENT and COMPUTE stages, and a source
           stage mask takes in every logically earlier stage, the vertex stage
           among them, which is all a write-after-read needs. What the stage's barrier does
           not give is the other direction -- it makes the copy and its layout
           transition visible to the FRAGMENT stage only -- so `s_vsOwed` owes
           the vertex stage its own, recorded below on the frame that draws. */
        if (doMap) {
            rc = tagpu_vk_stage_copy(d, cb, &s->stage, s_tmap.img, s_tmap.have,
                                     (const unsigned char*)t.tileMap, t.mapW * 2, t.mapW, t.mapH, 2);
            if (rc < 0) goto refuse;
            if (rc == 0) return 0;
            s_tmap.have = 1;
            s_tmap.serial = t.mapSerial;
            s_vsOwed = 1;
        }
        if (doKeys) {
            /* no keys, and an image never filled: one zero texel at its
               origin, which the shader never reads -- what the copy is for is
               the layout, SHADER_READ_ONLY_OPTIMAL as binding 9 names it,
               which the barriers around it give the whole image */
            static const unsigned zero = 0;
            rc = keysIn
                ? tagpu_vk_stage_copy(d, cb, &s->stage, s_keys.img, s_keys.have,
                                      (const unsigned char*)t.keys, t.mapW * 4, t.mapW, t.mapH, 4)
                : tagpu_vk_stage_copy(d, cb, &s->stage, s_keys.img, s_keys.have,
                                      (const unsigned char*)&zero, 4, 1, 1, 4);
            if (rc < 0) goto refuse;
            if (rc == 0) return 0;
            s_keys.have = 1;
            s_keys.serial = keysIn ? t.keySerial : 0;
            s_vsOwed = 1;
        }
    } else {
        tagpu_vk_stage_drop(d, &s->stage);
    }
    /* THE VERTEX STAGE'S VISIBILITY, recorded in the frame that draws and
       after every copy into the tile map or the keys -- in this command
       buffer, or in a banded submit, which reached the queue before it. A
       pipeline barrier's first scope is everything earlier in submission
       order on the queue and its second everything later, so this one makes
       each of those copies visible to every vertex stage that follows, this
       frame's and every later frame's, on any slot. Owed until recorded:
       a copy made on a frame that then returned without drawing is covered
       by the next frame that draws.
       ITS SOURCE STAGES ARE TRANSFER AND FRAGMENT. The copy's own barrier
       (tagpu_vk_stage.c, barrier_out) carries the layout transition to
       SHADER_READ_ONLY_OPTIMAL, and a transition is ordered only before that
       barrier's second scope, the FRAGMENT stage. TRANSFER alone orders the
       vertex stage after the copy but not after the transition; FRAGMENT in
       this first scope chains through barrier_out's second, so the vertex
       stage's texelFetch also follows the transition. */
    if (s_vsOwed) {
        VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER };
        mb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                             VK_PIPELINE_STAGE_VERTEX_SHADER_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
        s_vsOwed = 0;
    }

    /* A FILL STILL IN PROGRESS DRAWS NOTHING: rows not yet sent are another
       map's or nothing, and the frames it takes are few (at most 35 bands, one a
       frame: tagpu_terr.h `TAGPU_TERR_BAND_ROWS`). */
    if (!s_base.have || s_base.serial != t.atlasSerial) return 0;

    /* AND THE REQUEST, if the producer published one --
       after the uploads for the reason stated at `restore_want`, and before
       the `restored` computation below, which is what its `have` feeds. */
    restore_want(d, &t);

    /* THE MIP CHAINS, after the request (the ledger follows this frame's job and count) and
       before the set names them: the oracle's last check first, then this frame's work */
    chain_check_read(d, s, &t);
    chain_maintain(d, cb, slot, &t);
    if (s_nbDoneOwed) {
        s_nbDoneOwed = 0;
        if (s_chainR.gen == s_rjGen && s_chainR.sh.have)
            plog(d, "terr: every neighbourhood painted here - %d keys, %lu ms since the job began, "
                    "chain reduced %d keys in %d pushes", s_nbQN, s_nbDoneMs, s_rcKeys, s_rcPushes);
        else
            plog(d, "terr: every neighbourhood painted here - %d keys, %lu ms since the job began",
                 s_nbQN, s_nbDoneMs);
    }

    /* WHETHER THE SHADER SAMPLES THE RESTORED ATLAS IS THIS LANE'S OWN FACT,
       NOT THE PRODUCER'S REQUEST. `t.restored` says a restore request STANDS
       for this atlas; `s_rgbAtlas.have` says THIS LANE HAS PAINTED AT LEAST ONE
       CELL of it on every page, and `s_rgbAtlas.view` is what binding 41 names.
       Until both hold, the base atlas is the picture -- which is the documented
       Classic++ fallback and, during a restore, is exactly the centre-out
       reveal: the fragment shader's alpha test picks restored or base PER
       CELL, so the cells show as they land (on a paged map from the frame every
       page has its first paint, the pages painting together: `rjobs_share`).

       IT MUST NOT STAND THE WHOLE PASS DOWN. Every way the restorer can
       decline -- `tagpu_vk_restore_up` refusing a format or failing to load
       the model, `job_new` returning NULL, `job_add` refusing, a job that
       failed before its first slice -- latches `s_rjTried`, which is one-way
       for the device's life (cleared only in `tagpu_vk_terr_down`). After that
       `have` can never become 1, so a stand-down here would be PERMANENT: no
       terrain at all for the session, said once and silent after that.
       `tagpu_vk_restore.h` promises that a refusal leaves Classic++ on the base
       atlas on this lane, "the shipped fallback, not a fault"; drawing the base
       atlas is what keeps that promise. */
    restored = t.restored && s_rgbAtlas.view && s_rgbAtlas.have;
    /* AND THE VERTEX STAGE MUST HAVE THE KEYS TO NAME CELLS IN THE IMAGE'S
       LAYOUT: a neighbourhood atlas is sampled at the key's cell, which a frame
       whose hand-over carries no keys cannot give -- that frame draws its base
       atlas instead. The keys image holds this hand-over's keys here: the
       upload above either sent them or returned. */
    if (s_nbMode && (!t.nbOn || !keysIn)) restored = 0;
    /* uRestChain: the restored atlas is sampled at all, and its chain is laid out, holds this
       job's ledger (`chain_maintain`) and has its atlas's grid. A restored chain that could not
       stand leaves it 0, and the far zoom draws the base chain under Classic++. */
    s_restChain = restored && s_chainR.sh.view && s_chainR.laid && s_chainR.sh.have &&
                  s_chainR.gen == s_rjGen &&
                  s_chainR.cols * CELL_PITCH == s_rgbAtlas.w && s_chainR.rows * CELL_PITCH == s_rgbAtlas.h;
    /* SAID ONCE, AND ONLY FOR THE CASE WAITING CANNOT FIX: a request stands and
       this lane has latched a refusal, so the terrain draws the base atlas for
       the rest of the session. The ordinary not-yet-painted frames say nothing --
       that is the reveal working, not a fault. */
    if (t.restored && !restored && s_rjTried && !s_saidRestored) {
        s_saidRestored = 1;
        plog(d, "terr: a Classic++ restore request stands but this lane refused "
                "the restorer - the terrain draws the base atlas for this session");
    }

    /* THE SET IS WRITTEN AFTER `restore_want`, because `s_rgbAtlas.have` is
       what binding 41's choice and `restored` both read and `restore_want` is
       what moves it. Bound earlier, the frame on which the first cell is painted
       would say `uRestored` and `uNbhd` -- the neighbourhood layout's cell
       coordinates -- while binding 41 still named the base atlas, and the shader
       would read the tile atlas at keys' cells: one frame of the wrong tiles.
       And after `chain_maintain` and `s_restChain`, which decide 47 and 48. */
    shared_bind(d, slot);

    /* THE PALETTE, per slot, so the one-line invariant covers it: UNDEFINED
       in, because the whole of it is re-sent every frame and there are
       therefore no contents to preserve and no layout to carry. */
    memcpy(s->smallMap + SMALL_PALOFF, t.pal, 256 * 4);
    img_barrier(cb, s->pal, VK_IMAGE_ASPECT_COLOR_BIT,
                VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0,
                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
    copy_rect(cb, s->smallStage, SMALL_PALOFF, s->pal, 256, 1);
    img_barrier(cb, s->pal, VK_IMAGE_ASPECT_COLOR_BIT,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);

    /* The two uniform blocks, at the std140 offsets the generated header
       prints. */
    memset(&ub, 0, sizeof ub);
    ub.f[0]  = t.gw;     ub.f[1]  = t.gh;        /* uGame        vec2 @0  */
    ub.f[2]  = t.zoom;                           /* uZoom       float @8  */
    ub.f[4]  = t.zoomCx; ub.f[5]  = t.zoomCy;    /* uZoomC       vec2 @16 */
    ub.f[6]  = t.depthScale;                     /* uDepthScale float @24 */
    ub.f[7]  = t.enc;                            /* uEnc        float @28 */
    ub.f[8]  = t.origX;  ub.f[9]  = t.origY;     /* uOrigin      vec2 @32 */
    ub.i[10] = t.tile0X; ub.i[11] = t.tile0Y;    /* uTile0      ivec2 @40 */
    ub.f[12] = t.texelW; ub.f[13] = t.texelH;    /* uTexel       vec2 @48 */
    ub.i[14] = restored && s_nbMode;             /* uNbhd         int @56 */
    ub.f[16] = t.nbTexelW; ub.f[17] = t.nbTexelH; /* uTexelN     vec2 @64 */
    ub.i[18] = t.cols;                           /* uCols         int @72 */
    ub.i[20] = t.areaW;  ub.i[21] = t.areaH;     /* uArea       ivec2 @80 */
    ub.i[22] = t.mirror ? 1 : 0;                 /* uMirror       int @88 */
    ub.i[23] = t.atlasN > 0 ? t.atlasN : 0;      /* uAtlasN       int @92 */
    ub.i[24] = t.nbCols > 0 ? t.nbCols : 1;      /* uNbCols       int @96 */
    ub.i[25] = t.atlasW / CELL_PITCH;            /* uAtlasCols    int @100, >= 1 above */
    ub.i[26] = s_pageRows;                       /* uPageRows     int @104, >= 1 above */
    memcpy(s_umap + (size_t)slot * s_ustride, ub.f, UBLK_VS);

    memset(&ub, 0, sizeof ub);
    ub.i[0]  = restored;                         /* uRestored     int @0   */
    ub.f[2]  = t.hDimW;  ub.f[3]  = t.hDimH;     /* uHDim        vec2 @8   */
    ub.i[4]  = fogW;     ub.i[5]  = fogH;        /* uFogSize    ivec2 @16  */
    ub.i[6]  = t.fog;                            /* uFog          int @24  */
    ub.i[7]  = t.lambert;                        /* uLambert      int @28  */
    ub.f[8]  = t.sun[0]; ub.f[9]  = t.sun[1];
    ub.f[10] = t.sun[2];                         /* uSun         vec3 @32  */
    ub.f[11] = t.amb;                            /* uAmb        float @44  */
    ub.f[12] = t.norm;                           /* uNorm       float @48  */
    ub.i[13] = t.shadowOn;                       /* uShadowOn     int @52  */
    /* THE REST OF THE CAST-SHADOW BLOCK, and only when the map is on. With it
       off they stay ZERO, in a block nothing reads. The offsets are the
       generated header's. */
    if (t.shadowOn) {
        ub.f[16] = t.shadowSun[0];               /* uShadowSun   vec3 @64  */
        ub.f[17] = t.shadowSun[1];
        ub.f[18] = t.shadowSun[2];
        memcpy(&ub.f[20], t.shadowMat, 16 * sizeof(float));  /* mat4 @80   */
        ub.f[36] = t.shScale[0];                 /* uShScale     vec3 @144 */
        ub.f[37] = t.shScale[1];
        ub.f[38] = t.shScale[2];
        ub.f[39] = t.penumbra;                   /* uPenumbra   float @156 */
        ub.f[40] = t.shade;                      /* uShade      float @160 */
    }
    ub.f[42] = t.mapPxW; ub.f[43] = t.mapPxH;    /* uMapPx       vec2 @168 */
    ub.i[44] = 0;                                /* uLod          int @176, `record`'s */
    ub.i[45] = s_restChain;                      /* uRestChain    int @180 */
    ub.f[46] = t.sea;                            /* uSea        float @184 */
    memcpy(s_umap + (size_t)slot * s_ustride + s_ublkF, ub.f, UBLK_FS);

    s_cells = (uint32_t)t.cols * (uint32_t)t.rows;
    s_hGw = t.gw; s_hGh = t.gh; s_hZoom = t.zoom;
    s_hVpL = t.vpL; s_hVpT = t.vpT; s_hVw = t.vw; s_hVh = t.vh;
    s_hScissorOn = t.scissorOn;

    /* THE A/B FRAME IS CLAIMED LAST, AFTER EVERY REASON NOT TO DRAW IS PAST. A
       frame claimed and then not drawn would have the seam capture a bare
       clear, and a diff against another build's capture would report every
       terrain pixel as differing: a pass failure that is really a capture
       failure. */
    s_abFrame = t.ab;
    s_drawThis = 1;
    return 1;

refuse:
    /* NOTHING IS DESTROYED HERE, AND THAT IS THE WHOLE POINT. This is the
       middle of a frame. The seam waited on fence[slot] ALONE (tagpu_vk.c), so
       every OTHER slot's submit is still executing against this pass's
       pipeline, its descriptor pool, its shared images and its per-slot
       buffers -- and `cb`, which this function has already recorded uploads
       and a depth clear into, is submitted whether this pass draws or not.
       Destroying any of it from here is a use-after-free on the FIRST
       refusal, not a rare one.

       So the pass stops drawing at once and OWES a teardown. The seam brings the
       lane down at the top of a later frame, and vk_down's vkDeviceWaitIdle makes "no
       submit names these objects" a fact rather than a hope. The memory is still given back, which
       is what this path existed to do; it is given back where that is legal. */
    plog(d, "terr: slot %u would not take this frame's resources - the pass stops "
            "drawing and owes a teardown", (unsigned)slot);
    refuse_job(d);
    s_state = ST_REFUSED;
    s_downOwed = 1;
    return 0;
}

void tagpu_vk_terr_record(const TAGPU_VKPASS* d, VkCommandBuffer cb, uint32_t slot,
                          uint32_t w, uint32_t h)
{
    VkViewport vp;
    VkRect2D sc;
    VkDeviceSize off = 0;

    if (s_state != ST_READY || !s_drawThis) return;
    s_drawThis = 0;

    /* THE RETIRE'S SECOND RULE, ASSERTED WHERE IT IS USED -- AND IT CANNOT FIRE
       TODAY, WHICH IS THE POINT AND ALSO THE LIMIT OF IT. The destroy is
       licensed by `pending == 0`, and a slot's bit is cleared at the top of its
       own `prepare` -- BEFORE `shared_bind` runs, and on paths that return
       without ever reaching it. What makes that safe is not the bit: it is that
       `record` only ever runs after a `prepare` that returned 1, and every such
       path passes through `shared_bind`, so the set in hand names the CURRENT
       images.
       THE LICENSING FACT IS THE `pending` BITMASK. This test does not replace
       that argument and cannot: `prepare` has exactly one `return 1` and
       `shared_bind` is on the straight-line path before it, so the comparison
       below is a tautology on every path that exists. It is a GUARD AGAINST A
       FUTURE `prepare` that returns 1 without binding, which is a thing a
       reader of this file might well add. Cheap, and it turns a silent sample
       of freed memory into a dropped frame. */
    if (slot >= TAGPU_VK_SLOTS ||
        s_slot[slot].boundBase != s_base.view ||
        s_slot[slot].boundHeight != (s_height.view ? s_height.view : s_base.lview[0]) ||
        s_slot[slot].boundMap != s_tmap.view || s_slot[slot].boundKeys != s_keys.view ||
        s_slot[slot].boundChainB != (s_lodOk ? s_chainB.sh.view : s_base.view) ||
        s_slot[slot].boundChainR != (s_restChain ? s_chainR.sh.view : s_base.view))
        return;
    {
        VkImageView sv = tagpu_vk_shadow_view(d->frame, slot);
        if (s_slot[slot].boundShadow != (sv ? sv : s_shView)) return;
    }

    /* THE LEVEL, HERE AND NOWHERE EARLIER: the extent the pass records into is this function's
       argument, and the level is the footprint on it (tagpu_chain_level, which has the proof
       that 1x and above are level 0). Gated on the base chain being current, the fact binding 47
       was written from. The block is this slot's own, host-coherent, and read only by this slot's
       submit, which comes after this call. */
    {
        int L = s_lodOk ? tagpu_chain_level(s_hZoom, s_hGw, s_hGh, w, h) : 0;
        memcpy(s_umap + (size_t)slot * s_ustride + s_ublkF + UOFF_LOD, &L, sizeof L);
    }

    /* NO Y FLIP, AND THE DEPTH RANGE, AND THEY ARE TWO SEPARATE QUESTIONS.
       This pass writes `gl_Position.y = p.y/uGame.y*2 - 1` on the engine's
       screen-space y, which grows DOWNWARD, so clip -1 is the game frame's top
       row and a POSITIVE height puts it on row 0, the framebuffer's top row.
       A NEGATIVE height would turn the frame over a second time (item 7).
       minDepth 0.5 / maxDepth 1.0 maps clip z in [0, 1]
       onto (z+1)/2 -- see item 4 of the file header. Every world pass maps
       depth the same way; without it every depth VALUE here would be on a
       different scale from theirs and the far plane terrain writes would not
       be the one the passes above it are tested against. */
    vp.x = 0.0f;
    vp.y = 0.0f;
    vp.width = (float)w;
    vp.height = (float)h;
    vp.minDepth = 0.5f;
    vp.maxDepth = 1.0f;
    vkCmdSetViewport(cb, 0, 1, &vp);

    terr_scissor(w, h);
    sc.offset.x = s_scX; sc.offset.y = s_scY;
    sc.extent.width = (uint32_t)s_scW; sc.extent.height = (uint32_t)s_scH;
    vkCmdSetScissor(cb, 0, 1, &sc);

    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_pipe);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_plo, 0, 1,
                            &s_slot[slot].dset, 0, NULL);
    vkCmdBindVertexBuffers(cb, 0, 1, &s_qbuf, &off);   /* the quad, per vertex */
    /* one instance a cell of the grid, from instance 0: the vertex stage
       reads gl_InstanceIndex as the cell's index, so `firstInstance` is 0 */
    vkCmdDraw(cb, TAGPU_TERR_QUADV, s_cells, 0, 0);
}

VkImageView tagpu_vk_terr_height(uint32_t slot, int* w, int* h, unsigned* serial)
{
    if (slot >= TAGPU_VK_SLOTS || !s_height.view || !s_height.have ||
        s_height.w < 2 || s_height.h < 2 ||   /* 1x1 is the no-grid stand-in */
        s_slot[slot].boundHeight != s_height.view) return VK_NULL_HANDLE;
    if (w) *w = s_height.w;
    if (h) *h = s_height.h;
    if (serial) *serial = s_height.serial;
    return s_height.view;
}

int tagpu_vk_terr_ab_frame(void)
{
    int a = s_abFrame;
    s_abFrame = 0;
    return a;
}

void tagpu_vk_terr_down(const TAGPU_VKPASS* d)
{
    VkDevice dev = d->dev;
    uint32_t i;
    s_downOwed = 0;
    if (!dev || !vkDestroyBuffer) { s_state = ST_UNBUILT; return; }

    for (i = 0; i < TAGPU_VK_SLOTS; i++) {
        slot_free(d, &s_slot[i]);
        s_slot[i].dset = VK_NULL_HANDLE;   /* goes back with the pool below */
        memset(s_slot[i].csB, 0, sizeof s_slot[i].csB); memset(s_slot[i].csR, 0, sizeof s_slot[i].csR);
    }
    /* THE RESTORE JOB GOES BACK BEFORE THE IMAGE IT NAMES. The job holds a
       framebuffer over `s_rgbAtlas.view`, and a view still named by a live
       framebuffer may not be destroyed. The seam's vkDeviceWaitIdle is above
       both, so neither is still in a queue. */
    rjobs_free(d);
    s_rjSerial = 0; s_rjPainted = 0;
    /* ...AND THE VERDICT DOES NOT SURVIVE THE DEVICE. `s_rjTried` is a fact
       about a device that refused, so a new one gets asked again -- the same
       reasoning as ST_UNBUILT below, and the restorer's own `up` latch is
       cleared by its `down` for the same reason. */
    s_rjTried = 0;
    s_saidRestored = 0;                 /* ...and so does the line it printed */
    s_nbChosen = 0; s_nbMode = 0;       /* ...and the layout a new device picks */
    nb_feed_free();
    /* THE CHAINS, with their sampler and the ledger: a new device starts them from nothing, and
       their sets went with the pool below */
    chain_kill(d, &s_chainB);
    chain_kill(d, &s_chainR);
    if (s_sampChain) { vkDestroySampler(dev, s_sampChain, NULL); s_sampChain = VK_NULL_HANDLE; }
    free(s_rcCells); s_rcCells = NULL; s_rcCap = 0;
    s_rcDone = s_rcKeys = s_rcPushes = s_rcSaidLate = s_rcWhole = 0;
    s_lodOk = s_restChain = 0;
    s_chainsOn = 0;
    s_chkFrame = 0;
    kill_lviews(d, s_rgbAtlas.lview); kill_lviews(d, s_rgbAtlas.oldLview);
    kill_image(d, &s_rgbAtlas.img, &s_rgbAtlas.mem, &s_rgbAtlas.view);
    kill_image(d, &s_rgbAtlas.oldImg, &s_rgbAtlas.oldMem, &s_rgbAtlas.oldView);
    memset(&s_rgbAtlas, 0, sizeof s_rgbAtlas);
    kill_lviews(d, s_base.lview); kill_lviews(d, s_base.oldLview);
    kill_image(d, &s_base.img, &s_base.mem, &s_base.view);
    kill_image(d, &s_base.oldImg, &s_base.oldMem, &s_base.oldView);
    memset(&s_base, 0, sizeof s_base);
    kill_image(d, &s_height.img, &s_height.mem, &s_height.view);
    kill_image(d, &s_height.oldImg, &s_height.oldMem, &s_height.oldView);
    memset(&s_height, 0, sizeof s_height);
    kill_image(d, &s_tmap.img, &s_tmap.mem, &s_tmap.view);
    kill_image(d, &s_tmap.oldImg, &s_tmap.oldMem, &s_tmap.oldView);
    memset(&s_tmap, 0, sizeof s_tmap);
    kill_image(d, &s_keys.img, &s_keys.mem, &s_keys.view);
    kill_image(d, &s_keys.oldImg, &s_keys.oldMem, &s_keys.oldView);
    memset(&s_keys, 0, sizeof s_keys);
    kill_image(d, &s_shImg, &s_shMem, &s_shView);
    s_shReady = 0;
    if (s_pipe)  { vkDestroyPipeline(dev, s_pipe, NULL); s_pipe = VK_NULL_HANDLE; }
    if (s_plo)   { vkDestroyPipelineLayout(dev, s_plo, NULL); s_plo = VK_NULL_HANDLE; }
    if (s_dpool) { vkDestroyDescriptorPool(dev, s_dpool, NULL); s_dpool = VK_NULL_HANDLE; }
    if (s_dsl)   { vkDestroyDescriptorSetLayout(dev, s_dsl, NULL); s_dsl = VK_NULL_HANDLE; }
    if (s_samp)    { vkDestroySampler(dev, s_samp, NULL); s_samp = VK_NULL_HANDLE; }
    if (s_sampCmp) { vkDestroySampler(dev, s_sampCmp, NULL); s_sampCmp = VK_NULL_HANDLE; }
    if (s_qbuf)  { vkDestroyBuffer(dev, s_qbuf, NULL); s_qbuf = VK_NULL_HANDLE; }
    if (s_qmem)  { vkFreeMemory(dev, s_qmem, NULL); s_qmem = VK_NULL_HANDLE; }
    if (s_umap)  { vkUnmapMemory(dev, s_umem); s_umap = NULL; }
    if (s_ubuf)  { vkDestroyBuffer(dev, s_ubuf, NULL); s_ubuf = VK_NULL_HANDLE; }
    if (s_umem)  { vkFreeMemory(dev, s_umem, NULL); s_umem = VK_NULL_HANDLE; }
    s_drawThis = 0;
    s_abFrame = 0;
    s_cells = 0;
    s_vsOwed = 0;
    /* ST_UNBUILT, always: this runs behind the device's drain, and a pass refused its
       resources comes back with the lane that replaces this one (tagpu_vk.c, the seam). */
    s_state = ST_UNBUILT;
}

/* EVERYTHING BUT THE BASE ATLAS, for a swapchain rebuild the seam has waited the device idle
   for. The base atlas is a device image of the map's, with no part sized by the swapchain or
   the slot count; re-sending it would cost a fill of up to 35 frames of no terrain on every
   resize, a drag's every frame. It is kept whole: the image, its views and its fill
   (`have`, `serial`, `filling`, `next`, `laid`), so a fill in progress goes on from its row.
   Nothing names it any more once `down` has run -- every descriptor set that did went back
   with the pool, the restore jobs and the chains with their own `down` -- and nothing reads it
   in the meantime, by the drain. A retired image still pending (`oldImg`) is destroyed with
   the rest: the drain is what its pending mask was waiting for.
   ONLY A PASS IN GOOD STANDING KEEPS IT. A pass that refused -- a banded copy whose wait failed
   after a band was submitted leaves a layer in TRANSFER_DST while its `laid` bit says it is
   sampled -- owes the whole teardown (`s_downOwed`, ST_REFUSED), and a resize that comes before
   the seam pays it pays it in full. */
void tagpu_vk_terr_down_keep_atlas(const TAGPU_VKPASS* d)
{
    SHARED keep;
    if (s_downOwed || s_state == ST_REFUSED) { tagpu_vk_terr_down(d); return; }
    keep = s_base;
    memset(s_base.lview, 0, sizeof s_base.lview);
    s_base.img = VK_NULL_HANDLE; s_base.mem = VK_NULL_HANDLE; s_base.view = VK_NULL_HANDLE;
    tagpu_vk_terr_down(d);
    if (!keep.img) return;
    s_base = keep;
    s_base.oldImg = VK_NULL_HANDLE; s_base.oldMem = VK_NULL_HANDLE; s_base.oldView = VK_NULL_HANDLE;
    memset(s_base.oldLview, 0, sizeof s_base.oldLview);
    s_base.pending = 0;
}

#ifdef TAGPU_SCENE_WIKI
/* THE WIKI STAGE'S REFUSAL COSTS ITS OWN IMAGE. `wiki_image` is whole-or-nothing, so a page with
   no stage still shows the rest, and the game's picture is not this copy's to take down. The seam
   drains the device and calls this; a `vk_down` or `vk_resize` lets the pass try again. */
void tagpu_vk_terr_down_refused(const TAGPU_VKPASS* d)
{
    tagpu_vk_terr_down(d);
    s_state = ST_REFUSED;
}
#endif

/* 1 while this pass has stopped drawing and is waiting for the seam -- see
   `prepare`'s refusal path and the header. */
int tagpu_vk_terr_down_owed(void)
{
    return s_downOwed;
}

