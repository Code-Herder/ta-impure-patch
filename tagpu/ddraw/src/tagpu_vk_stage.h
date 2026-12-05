#ifndef TAGPU_VK_STAGE_H
#define TAGPU_VK_STAGE_H
/* THE BOUNDED UPLOAD: how a world pass copies host bytes into one of its
   shared images -- the base atlases of the unit, feature and effects passes,
   the terrain's base atlas and height grid -- through a staging buffer whose
   size a constant caps, whatever the size of the image.

   WHY A CAP. A full page of a base atlas is its used rows x 2048 x 4 bytes, up
   to 16 MiB for units, features and effects, and the terrain's is its whole
   R8 atlas, up to 8704 x 8704 = 75.8 MB (tagpu_terr.h). Staged whole, the
   pages of one teardown held 66.6 MiB of host-visible memory mapped at once
   in a 32-bit process when the terrain's was 46 MB (MEASURED, gpu-status
   §2.88), and one refused allocation is a pass down for the session.

   THE SHAPE. Each slot keeps one TAGPU_VKSTAGE, at most TAGPU_VK_STAGE_CAP
   bytes, allocated on a frame that uploads and given back on that slot's next
   frame with nothing to send. An image has two ways through it, and which one
   a caller takes is a question of WHEN, not of size; a buffer has one:

     * IN PLAY, AN UPLOAD IS IN THE FRAME'S OWN COMMAND BUFFER OR IT IS NOT
       MADE. `tagpu_vk_stage_expand_rects` -- the tiles an atlas painted since
       the copy the device holds -- records one copy into `cb` when its bytes
       fit what the slot mapped, and otherwise records nothing and answers 0:
       the caller skips the frame and asks again, and nothing waits (the effects
       pass sends its page through the bands instead, tagpu_vk_fx.c). The atlas
       side is what makes it fit: an atlas with an allowance (tagpu_gaf.h
       `budget`) never has more tiles due than TAGPU_VK_STAGE_CAP holds, and
       defers a paint past it to a later frame. A repack's move is recorded
       into `cb` too (tagpu_vk_stage_move).
     * OUTSIDE PLAY, A WHOLE PAGE GOES IN BANDS (`tagpu_vk_stage_expand`,
       `tagpu_vk_stage_copy`, `tagpu_vk_stage_copy_banded`) of whole rows through this module's own command
       buffer. Each band is written into the free part of the slot's buffer,
       copied by a submit of its own, and WAITED ON before the next band
       overwrites the same bytes. The fence is the ordering: no band is written
       while the device can still be reading the one before it. The events that
       send a whole page are a pass's first upload after it is built (the
       session's first level, and after every teardown or resize, which runs
       every pass's `_down`), the terrain's new atlas at a level's start, a
       palette move, an atlas or mirror made, lost or begun for a new
       level, and a consumer of an atlas with two (the wiki's unit atlas: the
       stage's unit pass and the tech tree's view) whose copy fell more than
       one frame's staging behind the other's acknowledgement, on a switch
       between the wiki's entries -- none of them a frame of play, and each caller logs the cause
       when it sends one. The one way play can reach it is a device that
       refused the repack's move buffer (tagpu_vk_stage_move_ready); the
       caller then takes that repack as a whole page and logs it as a wait in
       play.

     * A PASS'S NEW BUFFERS GO IN BANDS WHEN THEY PASS THE SLOT'S BUFFER
       (`tagpu_vk_stage_bufs_begin`, `_put`, `_end`): the vertex streams of
       the unit types a frame draws for the first time, which a full zoom-out
       or a lane just brought up asks for by the hundred megabytes (MEASURED:
       190 MB for 9 400 units of ten seats), a frame's share at a time
       (tagpu_posebake.h TAGPU_PB_OWEMAX). Each band is as many copies as
       the slot's buffer holds, submitted and waited on like a page's; a
       stream longer than the buffer is cut across bands. A destination is a
       buffer no submitted command names yet, so nothing is ordered against
       it. This one play does reach, on such a frame, and the caller logs the
       wait.

   WHAT A FRAME SAMPLES. Never a texel the device has not received. An
   in-frame copy is ordered before the frame's draws by its barriers. A banded
   upload is complete -- every band copied, the image back in
   SHADER_READ_ONLY_OPTIMAL -- before the call returns, so the frame that asked
   for it draws the whole page. Its submits reach the queue before the frame's
   own command buffer, so every command of that frame runs after the upload,
   including any recorded before the call; the image leaves in the layout they
   were recorded against. The price is a wait on the CPU: a fence on this queue
   completes only after everything submitted before it, so the first wait
   includes the frames still in flight -- which is why only the events above
   may take it.

   A REFUSAL NEVER LATCHES. `tagpu_vk_stage_begin` asks for what the frame needs
   up to the cap, and halves on a refusal down to one row of the widest upload.
   A slot that cannot map what an in-frame upload needs skips the frame without
   advancing its serials: the upload is still due, and the next frame asks
   again. Only a device that fails a submit or a fence is a refusal of the
   pass, and that is the device going away.

   ONE UPLOAD PER IMAGE PER FRAME, and the calls of one frame share the slot's
   buffer: an in-frame upload holds its bytes until the frame's submit, and a
   banded one after it bands through what is left. A repack's move comes
   before the upload, through a device buffer of its own.

   RENDER THREAD ONLY, like every pass. The queue is the seam's, and the seam
   submits from this thread too, so the two never race for it. */

#include "tagpu_vk_pass.h"

/* Bytes one slot may map for its uploads, whatever the image: 2 MiB, which
   is TAGPU_GAF_BUDGET tiles of RGBA8 (asserted in tagpu_vk_stage.c) and so
   everything an atlas may have due at once. The largest single-frame paint
   measured in play is 1.20 MB, a camera jump at 4K (gpu-status §2.88).
   THE BOUND, IN ADDRESS SPACE: a pass holds at most one of these per frame
   slot, and only on frames that send. Units, features and terrain map at most
   this cap a slot; the effects pass maps at most its own FX_STAGE_CAP
   (tagpu_vk_fx.c: this cap, a quarter more for the ALP blend's index atlas,
   4 B a rect and the ALP table, 2 888 724 B), so the four world passes map at
   most about 26.3 MiB at the three slots the swapchain gives and 70.0 MiB at
   the TAGPU_VK_SLOTS ceiling of eight, whatever the atlases. A frame with
   nothing to send maps nothing. The unit pass's
   vertex staging is a second one a slot, and its band buffer one for the
   pass, to a cap of its own (tagpu_vk_unit.c `s_band`). */
#define TAGPU_VK_STAGE_CAP ((VkDeviceSize)2 << 20)

typedef struct {
    VkBuffer       buf;
    VkDeviceMemory mem;
    unsigned char* map;
    VkDeviceSize   cap;                    /* bytes mapped, <= the cap it began to */
    VkDeviceSize   used;                   /* held this frame by in-frame copies  */
} TAGPU_VKSTAGE;

/* Make room for this frame's uploads: `want` bytes, capped, and never less
   than `floor` -- one row of the widest upload -- or nothing. 1 when the slot
   has a buffer to upload through, 0 when not even `floor` could be mapped. */
int  tagpu_vk_stage_begin(const TAGPU_VKPASS* d, TAGPU_VKSTAGE* st,
                          VkDeviceSize want, VkDeviceSize floor);

/* The same with a cap of the caller's in place of TAGPU_VK_STAGE_CAP: the unit pass's banded
   vertex streams, which no allowance bounds (tagpu_vk_unit.c `s_band`, which carries the
   figure and what a band costs), and the effects pass's atlas tiles with their palette
   indices beside them (tagpu_vk_fx.c FX_STAGE_CAP). */
int  tagpu_vk_stage_begin_to(const TAGPU_VKPASS* d, TAGPU_VKSTAGE* st,
                             VkDeviceSize want, VkDeviceSize floor, VkDeviceSize cap);

/* Give the slot's buffer back. Legal where the slot is the pass's own -- the
   seam has waited on its fence -- and nowhere else. */
void tagpu_vk_stage_drop(const TAGPU_VKPASS* d, TAGPU_VKSTAGE* st);

/* The rect (x, y, w, h) of `img`, an RGBA8 image, from the palette indices
   `idx` (row pitch `pitch`), through tagpu_pal_expand with `key` and `alpha`
   as it documents. `had` says the image holds contents earlier frames may be
   sampling: 1 orders the copy after them and keeps what lies outside the rect,
   0 takes it from UNDEFINED.
   1 sent, 0 no staging this frame (nothing recorded, the image untouched),
   -1 the device failed a submit or a fence partway (the pass must come down). */
int  tagpu_vk_stage_expand(const TAGPU_VKPASS* d, VkCommandBuffer cb,
                           TAGPU_VKSTAGE* st, VkImage img, int had,
                           const unsigned char* idx, const unsigned char* key,
                           int pitch, int x, int y, int w, int h,
                           const unsigned char* pal, const unsigned char* alpha);

/* The most rects one tagpu_vk_stage_expand_rects call takes. A caller sizes
   its rect array by this and asks tagpu_gaf_dirty_since for no more. It is
   the allowance's tile count: every rect the dirty map names covers at least
   one due tile, so an atlas within its allowance never names more rects than
   this and never has one grown over tiles that were not due. */
#define TAGPU_VK_STAGE_MAXRECT 1024

/* `n` rects of `img` at once, each x0, y0, x1, y1 (exclusive), from the same
   indices, key, palette and alpha as above -- the tiles an atlas's paints
   touched since the copy the device holds. ONE copy of `n` regions, in the
   frame's own command buffer, and NEVER BANDED: 1 recorded (or nothing to
   send), 0 when the bytes do not fit what the slot mapped -- nothing is
   recorded and the image is untouched, and the caller skips the frame. */
int  tagpu_vk_stage_expand_rects(const TAGPU_VKPASS* d, VkCommandBuffer cb,
                                 TAGPU_VKSTAGE* st, VkImage img, int had,
                                 const unsigned char* idx, const unsigned char* key,
                                 int pitch, const int (*r)[4], int n,
                                 const unsigned char* pal, const unsigned char* alpha);

/* The same `n` rects copied from `src` as they are, `bpp` bytes a texel (row pitch `pitch`
   bytes), into an image of that texel size: an atlas's palette indices, unexpanded. Each
   rect's bytes start on four. Same answers as above. */
int  tagpu_vk_stage_copy_rects(const TAGPU_VKPASS* d, VkCommandBuffer cb,
                               TAGPU_VKSTAGE* st, VkImage img, int had,
                               const unsigned char* src, int pitch, const int (*r)[4], int n,
                               int bpp);

/* 1 when `bytes` more would go in-frame through the slot's buffer as it
   stands -- the test tagpu_vk_stage_expand_rects makes, so a caller that must
   know which path its rects take asks the same question. */
int  tagpu_vk_stage_fits(const TAGPU_VKSTAGE* st, VkDeviceSize bytes);

/* `bytes` of the slot's buffer for a caller's own in-frame copy, at an offset aligned to `align`
   (a power of two: 16 takes any format's texel block): the pointer to fill and `*off`, the offset
   its vkCmdCopy* names, held until the frame's submit like any in-frame upload; NULL when they do
   not fit what the slot mapped, and then nothing is held. */
unsigned char* tagpu_vk_stage_take(TAGPU_VKSTAGE* st, VkDeviceSize bytes, VkDeviceSize align,
                                   VkDeviceSize* off);

/* THE MOVE: an atlas repack's cells carried across `img` ON THE DEVICE, so a
   consumer whose copy was current before the repack takes nothing from the
   host but the paints it lacked (tagpu_gaf.h `moves`). The rows the old cells
   occupy go into a device-local buffer in one copy, and each cell comes back
   from its old place to its new one, so cells whose old and new rects overlap
   cannot read each other's new texels. The buffer is device-local memory the
   process never maps, unlike the staging above.
   THE BUFFER IS MADE ONCE, for the pass's `dim`, and lives until the pass
   comes down (tagpu_vk_stage_move_drop, behind the seam's vkDeviceWaitIdle).
   It is never re-made under a frame in flight, which is what lets every frame
   reuse it with only a barrier. */
struct TAGPU_GAFMOVE;
typedef struct {
    VkBuffer       buf;
    VkDeviceMemory mem;
    VkDeviceSize   size;
    int            refused;                /* refused: not asked again on this device */
} TAGPU_VKMOVEBUF;

/* 1 when `mb` holds a buffer for a `dim` square RGBA8 image (made on the first
   call) and every one of the `n` moves lies inside that square; 0 otherwise,
   and the caller sends the whole page instead. */
int  tagpu_vk_stage_move_ready(const TAGPU_VKPASS* d, TAGPU_VKMOVEBUF* mb, int dim,
                               const struct TAGPU_GAFMOVE* m, int n);

/* Move the `n` cells of `img` (TRANSFER_SRC and TRANSFER_DST usage, in
   SHADER_READ_ONLY_OPTIMAL, and left there), in the frame's command buffer.
   1 moved, 0 nothing recorded (the image untouched: the caller keeps its
   serials and asks again). */
int  tagpu_vk_stage_move(const TAGPU_VKPASS* d, VkCommandBuffer cb, TAGPU_VKMOVEBUF* mb,
                         VkImage img, int dim, const struct TAGPU_GAFMOVE* m, int n);

/* THE SAME MOVE FOR A RESTORED TWIN (tagpu_vk_feat.c): an image a render pass
   writes -- the restorer's OUT pass -- and whose texels the host cannot send
   again, since they exist only on the device. The cells move exactly as the
   base atlas's did, by the same list and through the same buffer, and
   EVERYTHING NO CELL LANDS ON IS CLEARED TO 0 in between: alpha 0 is what the
   draw reads as "not restored, take the base atlas" (tagpu_feat.c), and the
   rects a repack frees are handed to other entries, which must not sample
   what the old ones left there. `img` needs TRANSFER_SRC and TRANSFER_DST
   usage and is in SHADER_READ_ONLY_OPTIMAL, where the OUT pass leaves it, and
   is left there. Called after tagpu_vk_stage_move in the same command buffer,
   it reuses the buffer behind the barrier that orders every move's writes of
   it after the last one's reads. 1 moved, 0 nothing recorded. */
int  tagpu_vk_stage_move_twin(const TAGPU_VKPASS* d, VkCommandBuffer cb, TAGPU_VKMOVEBUF* mb,
                              VkImage img, int dim, const struct TAGPU_GAFMOVE* m, int n);

/* The buffer, given back. Where the pass's images are: behind the seam's
   vkDeviceWaitIdle. */
void tagpu_vk_stage_move_drop(const TAGPU_VKPASS* d, TAGPU_VKMOVEBUF* mb);

/* The whole of a `w` x `h` image of `bpp` bytes a texel, from `src` (row pitch
   `pitch` bytes). Same arguments and answers as above. */
int  tagpu_vk_stage_copy(const TAGPU_VKPASS* d, VkCommandBuffer cb,
                         TAGPU_VKSTAGE* st, VkImage img, int had,
                         const unsigned char* src, int pitch, int w, int h, int bpp);

/* The same whole image, ALWAYS BANDED, however small: never an in-frame copy,
   so the slot's buffer is left as it was found and every band of the next
   call goes through the same free part. For a caller that sends many images
   at one of the whole-page events and needs all of them on the device before
   its frame draws: in-frame copies would fill the buffer after a few, and
   every image after them would band through the scraps they left. One submit
   and one wait per band, so it is for those events only. Same answers. */
int  tagpu_vk_stage_copy_banded(const TAGPU_VKPASS* d, TAGPU_VKSTAGE* st,
                                VkImage img, int had, const unsigned char* src,
                                int pitch, int w, int h, int bpp);

/* Both of the above into array layer `layer` of `img`, which they otherwise
   leave at 0: the barriers, the copy and `had` are about that layer alone, so
   the other layers keep their contents and their layout. A layered atlas
   (the terrain's pages, tagpu_terr.h) sends each page this way. */
int  tagpu_vk_stage_copy_layer(const TAGPU_VKPASS* d, VkCommandBuffer cb,
                               TAGPU_VKSTAGE* st, VkImage img, int layer, int had,
                               const unsigned char* src, int pitch, int w, int h, int bpp);
/* Rows [y, y + h) of layer `layer` alone, from `src`, the rest of the layer
   untouched: `had` says whether the layer's contents are to be kept (it is in
   SHADER_READ_ONLY_OPTIMAL and may be sampled by frames in flight) or the
   layer was never written (UNDEFINED, nothing to wait for). The terrain's
   base atlas is filled this way a band at a time (tagpu_terr.h). */
int  tagpu_vk_stage_copy_rows(const TAGPU_VKPASS* d, VkCommandBuffer cb,
                              TAGPU_VKSTAGE* st, VkImage img, int layer, int had,
                              const unsigned char* src, int pitch, int y, int w, int h, int bpp);
int  tagpu_vk_stage_copy_banded_layer(const TAGPU_VKPASS* d, TAGPU_VKSTAGE* st,
                                      VkImage img, int layer, int had, const unsigned char* src,
                                      int pitch, int w, int h, int bpp);

/* HOST BYTES INTO BUFFERS, IN BANDS, through the banded path's own command buffer and the
   whole of the slot's buffer, so the slot must hold no in-frame copy (`used` 0). `_begin`: 1
   when a band can be recorded, 0 when not (nothing is submitted; the caller's frame is as it
   was). `_put`: `bytes` from `src` to offset 0 of `dst`, a buffer with TRANSFER_DST usage that
   no command submitted so far names; it submits a band and waits whenever the buffer fills.
   `_end`: the last band, submitted and waited on -- EVERY PUT IS ON THE DEVICE WHEN IT
   RETURNS, AND NOT BEFORE: a caller that records which buffers hold their bytes must reach
   `_end` on every path that keeps those buffers. `_put` and `_end` answer 1, or -1 when the
   device failed a submit or a fence, which is the pass coming down. */
int  tagpu_vk_stage_bufs_begin(const TAGPU_VKPASS* d, const TAGPU_VKSTAGE* st);
int  tagpu_vk_stage_bufs_put(const TAGPU_VKPASS* d, const TAGPU_VKSTAGE* st, VkBuffer dst,
                             const void* src, VkDeviceSize bytes);
int  tagpu_vk_stage_bufs_end(const TAGPU_VKPASS* d);

/* This module's command pool and fence, with the device. Called by the seam
   after every pass's `_down`, behind its vkDeviceWaitIdle. */
void tagpu_vk_stage_down(const TAGPU_VKPASS* d);

#endif
