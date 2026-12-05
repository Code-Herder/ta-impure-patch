/* tagpu_terrown.c — own the engine's terrain draw (and the fog overlay with it).

   Every terrain pixel in the 8bpp frame comes from ONE pass:

     0x483FA0(OFFSCREEN* ctx)        stdcall, ret 4 @ 0x4843B3
     called once per frame at 0x468DB0, immediately before the (normally
     no-op) map debug overlay 0x418310.

   It is a grid blit and nothing else: 32x32 8bpp tiles from TILE_SET indexed
   by TILE_MAP, at vp + col*32 - (eye & 31). No height, no LOS, no depth, no
   colour key (research/notes/terrain-depth.md 2). tagpu_terr.c reproduces it.

   Prologue: 83 EC 48 | 8B 0D E8 1D 51 00 = `sub esp,0x48; mov ecx,[0x511DE8]`
   — nine position-independent bytes ending on an instruction boundary, so the
   stub resumes at 0x483FA9 and the four bytes past our jmp are NOPped.

   THE SKIP PATH IS NOT EMPTY. The terrain repaint is why the engine's
   offscreen never needs clearing; drop it and the overlays the engine still
   draws (health bars, nanoframe wireframes, the build cursor, chat, dialogs)
   land on last frame's garbage. So in place of the blit we fill the viewport
   rect with one palette index, the KEY. Every other index in that rect is then
   by construction something the engine drew after us, and the composite in
   tagpu_native.c refuses to cover exactly those pixels — an inverted
   composite, which is what owning a full-viewport layer costs.

   THE FOG OVERLAY GOES WITH IT:

     0x4848E0(OFFSCREEN* ctx)        stdcall, ret 4 @ 0x484B48, site 0x469D8E
     prologue 83 EC 2C | 53 | 55 = `sub esp,0x2C; push ebx; push ebp`

   Two reasons. Its grey band is a shade-LUT remap of pixels already in the
   frame, so it would rewrite our key fill into flat grey blobs and every one
   of them would read as "the engine drew something here". And we reproduce
   the overlay exactly, so drawing it twice is wrong anyway.

   But its first act is a LAZY REBUILD of the screen fog grid — the grid our
   own fog rule samples every frame:

     4848f2  test byte [esi+0x14281],bl   ; bl = 8
     4848f8  jne  0x484911
     4848fa  call 0x4843c0                ; rebuild the grid
     484904  or   word [eax+0x14281],bx   ; LosType |= 8

   so the skip path replicates those five lines and nothing else. Dropping
   them would freeze the grid and take our fog parity with it. */

#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "tagpu_terrown.h"
#include "tagpu_zoom.h"
#include "tagpu_addr.h"   /* tagpu_user_top: the range filters' upper end */
#include "tagpu_opt.h"
#include "tagpu_terr.h"
#include "tagpu_detour.h"
#include "tagpu_vpwide.h"
#include "tagpu_fogwide.h"
#include "tagpu_packet_pub.h"
#include "tagpu_log.h"
#include "tagpu_tilespool.h"
#include "tagpu_patches.h"   /* tagpu_patches_terrain_window_armed */
#include "config.h"          /* g_config.gdi: the renderer chosen at attach */

#define TERRAIN_VA   0x00483FA0u   /* stdcall(ctx), ret 4  */
#define FOG_VA       0x004848E0u   /* stdcall(ctx), ret 4  */
#define FOGGRID_BUILD_VA 0x004843C0u
#define TA_MAINPP    0x00511DE8u
#define OFF_EYEX      0x1431F
#define OFF_EYEY      0x14323
#define OFF_LOSTYPE  0x14281       /* u16; bit3 = grid is current              */
#define OFF_VP_L     0x37E27
#define OFF_VP_T     0x37E2B
#define OFF_VIEW_W   0x37E37
#define OFF_VIEW_H   0x37E3B
/* OFFSCREEN (terrain-depth.md 4, re-read from 0x4CBEF1 / 0x4C6B10):
   +0x08 pitch, +0x0C pixel base, inclusive clip rect +0x1C..+0x28 */
#define CTX_PITCH    2
#define CTX_BASE     3
#define CTX_CLIP_L   7
#define CTX_CLIP_T   8
#define CTX_CLIP_R   9
#define CTX_CLIP_B   10

static const unsigned char TERR_STOLEN[9] =
    { 0x83, 0xEC, 0x48, 0x8B, 0x0D, 0xE8, 0x1D, 0x51, 0x00 };
static const unsigned char FOG_STOLEN[5] =
    { 0x83, 0xEC, 0x2C, 0x53, 0x55 };

volatile unsigned char g_terrown_skip = 0;
/* WHAT THE TWO STUBS TEST, and it is not `g_terrown_skip`. The skip is the
   RENDER thread's request and changes whenever that thread decides; this is
   the GAME thread's decision, written only by `tagpu_terrown_latch`, which the
   packet publisher calls at the top of every in-play `DrawGameScreen` (after
   the viewport rect has been settled for the draw) and at the level end. It
   exists for `tagpu_vpwide`: the engine's terrain blit places its unclipped
   32x32 copies (`0x4CBEF1`) from the rect's L/T, so a rect widened for
   zoom < 1 -- a negative origin -- reaching that blit writes far outside the
   offscreen, which is what a new skirmish entered while the last one's zoom
   is still live, before our terrain pass has taken the ground back, does.
   Stubs reading the skip directly would leave the rect (game thread) and the
   skip (render thread) with no ordering at all.

   THE INVARIANT IS "the rect is wide => this is set", and it is kept by what
   the latch is handed rather than by what the request says: `request || the
   rect is still wide`, taken AFTER `tagpu_vpwide_apply` has had its say. So a
   rect that could not be restored (its own `true_rect_of` refusing) keeps the
   engine's blit away too. The price is that a draw may
   key-fill on a latch the render thread has already withdrawn -- the rest of
   the draw in flight, and the non-in-play callers of `DrawGameScreen`
   (`0x495C76`/`0x495E66` in the screenshot routine, `0x4962C2` the movie
   recorder), which never latch and keep the last in-play draw's value until
   the level end latches again. None of those inverts the composite:
   `tagpu_terrown_filled()` reads the request, which is already down. */
static volatile unsigned char g_terrown_own = 0;
static int g_installed = 0;
static volatile int g_filled = 0;      /* the fill has run under this skip */
static unsigned g_beat = 0, g_last = 0;

static void flog(const char* s)
{
    tagpu_log(s);
}

static int ptr_ok(const void* p) { return (size_t)p > 0x10000u && (size_t)p <= tagpu_user_top(); }

/* In place of the terrain blit: paint the viewport rect of the engine's
   offscreen with the key. Runs on the GAME thread, inside DrawGameScreen. */
static void __cdecl terr_fill(void* ctxv)
{
    const int* ctx = (const int*)ctxv;
    const char* ta = *(const char* const*)TA_MAINPP;
    unsigned char* base;
    int pitch, x0, y0, x1, y1, y, key;

    if (!ptr_ok(ctx) || !ptr_ok(ta)) return;
    pitch = ctx[CTX_PITCH];
    base  = (unsigned char*)(size_t)(unsigned)ctx[CTX_BASE];
    if (!ptr_ok(base) || pitch <= 0 || pitch > 16384) return;

    /* the TRUE 1x rect — tagpu_vpwide widens the engine's copy at zoom < 1 and
       a key fill taken from the wide one would erase the side panel */
    {
        int tw, th;
        tagpu_vpwide_true_rect(ta, &x0, &y0, &tw, &th);
        x1 = x0 + tw;
        y1 = y0 + th;
    }
    /* The engine's own blits are clipped to the context rect (inclusive), so
       intersecting with it can only shrink the fill to what the terrain pass
       would have covered — and that rect is the only bound this fill applies to
       the last row (the surface's own height at +0x04 is not compared). A
       context whose rect does not validate is therefore REFUSED, not filled on
       the viewport fields alone: failing here leaves g_filled clear, the
       composite does not invert, and our own opaque terrain covers the
       viewport. */
    {
        int cl = ctx[CTX_CLIP_L], ct = ctx[CTX_CLIP_T];
        int cr = ctx[CTX_CLIP_R], cb = ctx[CTX_CLIP_B];
        if (!(cl >= 0 && ct >= 0 && cr >= cl && cb >= ct && cr < pitch && cb < 8192))
            return;
        if (x0 < cl) x0 = cl;
        if (y0 < ct) y0 = ct;
        if (x1 > cr + 1) x1 = cr + 1;
        if (y1 > cb + 1) y1 = cb + 1;
    }
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > pitch) x1 = pitch;
    if (x1 <= x0 || y1 <= y0) return;

    key = tagpu_terr_key();
    for (y = y0; y < y1; y++)
        memset(base + (size_t)y * (size_t)pitch + x0, key, (size_t)(x1 - x0));
    /* only now: the composite inverts against this key, and a frame that did
       NOT get filled still holds a real terrain blit. Failing closed leaves our
       own FBO covering the viewport — the world is right and the engine's
       overlays are missing, which beats hiding the world. */
    g_filled = 1;
}

/* In place of the fog overlay: its lazy grid rebuild, and only that — plus the
   fog SOURCE, which is ours. The engine's grid spans the 1x viewport and no
   more, so a zoomed-out view falls off its lattice; tagpu_fogwide packs the
   bits the grid is built from for the whole map. It is ticked here, when this
   site is ours, because this is where the lazy rebuild decides whether the
   engine grid was current, and that is the same "the LOS state moved" signal
   the tick needs. What makes the maps it reads safe is not this site but the
   level's lifetime: any in-play draw falls inside it (tagpu_fogwide.h, WHERE
   IT RUNS). */
/* THE FOG SITE'S OWN LIVENESS, and it is a stamp rather than a flag. Our
   `terr_fogtick` runs only while `g_terrown_own` is set, and that falls on the
   next latch after the render thread drops its request on any path that hands
   terrain back — the lever removed, `passive`, `over`, a `key=` change, a
   bail-out, the 90-frame watchdog. When it does, this observer stops and the
   ENGINE calls `0x4848E0` itself, at the live eye. Its builds are still seen
   — the publisher reads them off LosType bit 3 — and the publisher ticks the
   source itself in that draw's `after` (`wide_tick`), since
   `tagpu_fogwide`'s "valid" flag is only ever cleared from inside a tick and
   cannot say that this one stopped. So this tick stamps the publisher's
   in-play draw counter, the publisher ticks only on a draw without the
   stamp, and it accepts the source only from a tick of this draw. */
static unsigned s_fogDrawSeq;
static int      s_fogDrawSeen;

int tagpu_terrown_fog_site_live(void)
{
    return s_fogDrawSeen && s_fogDrawSeq == tagpu_packet_pub_draw_seq();
}

static void __cdecl terr_fogtick(void* ctxv)
{
    char* ta = *(char**)TA_MAINPP;
    unsigned short* los;
    int rebuilt = 0;
    (void)ctxv;
    if (!ptr_ok(ta)) return;
    los = (unsigned short*)(ta + OFF_LOSTYPE);
    /* we ran in this draw, rebuild or not: that is what the publisher tests */
    s_fogDrawSeq = tagpu_packet_pub_draw_seq();
    s_fogDrawSeen = 1;
    /* THE ENGINE'S OWN LAZY TEST, with nothing OR-ed into it. The
       screen fog grid is view-anchored, so an eye that moved must rebuild it,
       and every path that moves the eye says so by clearing LosType bit 3 —
       the engine's writers, and ours too:
       the cursor anchor, the camera range and the hold all move the eye from
       the GAME THREAD's command apply at the top of this same draw
       (tagpu_zoom_apply), which clears the bit exactly as `0x41CB6B` does,
       on the only thread that may (`0x484904` sets it with an unlocked
       read-modify-write, so a clear from any other thread could be lost).
       Nothing on the render thread writes the eye. */
    if (!(*(unsigned char*)los & 8)) {
        ((void (*)(void))(size_t)FOGGRID_BUILD_VA)();
        /* re-read: the builder reallocates nothing, but the engine reloads the
           TAdynmem pointer here and so do we */
        ta = *(char**)TA_MAINPP;
        if (!ptr_ok(ta)) return;
        /* set only here and at the engine's `0x484904`, each right after a
           build: the packet's publisher reads the grid's build record off
           this bit (tagpu_packet_pub.c, fog_rec_after) */
        *(unsigned short*)(ta + OFF_LOSTYPE) |= 8;
        rebuilt = 1;
    }
    tagpu_fogwide_tick(ta, rebuilt);
}

void tagpu_terrown_init(void)
{
    char b[192];
    int t = 0, g = 0;
    if (!tagpu_opt_on("tagpu_terrown.on")) return;
    if (memcmp((void*)TERRAIN_VA, TERR_STOLEN, sizeof TERR_STOLEN) != 0 ||
        memcmp((void*)FOG_VA, FOG_STOLEN, sizeof FOG_STOLEN) != 0) {
        flog("terrown: NOT armed — engine bytes differ at 0x483FA0 / 0x4848E0");
        return;
    }
    /* all-or-nothing: owning terrain without suppressing the fog overlay would
       let its shade remap rewrite the key fill, and suppressing the overlay
       without owning terrain would simply delete the fog */
    t = tagpu_detour_leaf_call(TERRAIN_VA, TERR_STOLEN, (int)sizeof TERR_STOLEN,
                               &g_terrown_own, 0x04, terr_fill);
    if (t)
        g = tagpu_detour_leaf_call(FOG_VA, FOG_STOLEN, (int)sizeof FOG_STOLEN,
                                   &g_terrown_own, 0x04, terr_fogtick);
    g_installed = (t && g);
    _snprintf(b, sizeof b,
        "terrown: %s terrain@0x483FA0=%d fog@0x4848E0=%d key=%d default "
        "(skip and key both follow tagpu_terr.on)",
        g_installed ? "ARMED" : "FAILED", t, g, tagpu_terr_key());
    flog(b);
}

void tagpu_terrown_set_skip(int on)
{
    /* A LANE BEING REBUILT STILL OWNS THE GROUND. The camera's range past the map's edge holds only
       while this skip does (tagpu_zoom.c, "the camera's range"), and the frames in the gap reach no
       screen, so the engine's terrain would be drawn for nobody and the eye moved for everybody. */
    if (!on && tagpu_zoom_live_held()) return;
    unsigned char v = (unsigned char)(on && g_installed);
    if (v != g_terrown_skip) {
        /* the engine's surface still holds a real terrain blit at this instant;
           the composite must not invert until a filled frame has gone through */
        g_filled = 0;
        g_terrown_skip = v;
        flog(v ? "terrown: engine terrain + fog overlay SKIPPED (ours live)"
               : "terrown: engine terrain + fog overlay restored");
    }
}

void tagpu_terrown_beat(unsigned int frame_counter) { g_beat = frame_counter; }

int tagpu_terrown_installed(void) { return g_installed; }

int tagpu_terrown_filled(void) { return g_terrown_skip && g_filled; }

int tagpu_terrown_request(void) { return g_terrown_skip != 0; }

void tagpu_terrown_latch(int own)
{
    g_terrown_own = (unsigned char)(own != 0);
}

void tagpu_terrown_flush(unsigned int frame_counter)
{
    if (!g_installed) return;
    /* if the native pass stops running (overlay off, a level teardown, a
       frame path that never reaches it) the engine's terrain comes back
       rather than the viewport going flat key-colour; a lane being rebuilt has no
       viewport to show and holds the skip, with its own bound (tagpu_zoom.c) */
    if (g_terrown_skip && frame_counter - g_beat > 90 && !tagpu_zoom_live_held()) {
        flog("terrown: terrain pass silent for 90 frames");
        tagpu_terrown_set_skip(0);
    }
    if (frame_counter - g_last >= 300) {
        char b[64];
        g_last = frame_counter;
        _snprintf(b, sizeof b, "TERROWN skip=%u filled=%d",
                  (unsigned)g_terrown_skip, g_filled);
        flog(b);
    }
}

/* ---- THE TILE SPOOL: the engine holds no tile pixels on Vulkan --------------

   LoadTNTFile 0x429660(path), stdcall `ret 4`, one caller (0x483633 in LoadMap 0x483610, on the
   LOADER thread), reads the whole .tnt into one MEM_Alloc block (0x42969E, tagged with the path)
   in ten sequential reads 0x4BB7C0 of size/10, writing the loading byte main+0x38D70 = 9, 18,
   ..., 90 after each (0x4296C5), then one of the remainder (0x4296DB), and returns it; LoadMap frees it at 0x483BA6 [DISASSEMBLED]. LoadMap
   then allocates the tile set, count * 1024 + 8 (0x483B5A/0x483B63), and copies every tile into
   it (0x483B9C/0x483BA4) -- a map's tiles, up to 64 MB, held twice during the load and once
   for the level, in a 2 GB process whose own draw of them reaches no screen on this backend.

   ON A VULKAN LAUNCH tnt_load replaces it, on the same thread through the same file layer: the
   file is read sequentially as stock reads it, but its tile range [+0x14, +0x14 + count*1024)
   goes into a tile spool (tagpu_tilespool.h) instead of the block, and the block holds the rest
   of the file with its header rewritten to match -- every section offset past the tiles moved
   down by their size, and the count +0x18 set to 0. LoadMap then makes a tile set of no tiles
   (an 8-byte block, count 0) and copies nothing, and the terrain pass reads the spool
   (tagpu_terr.c).

   EVERY SECTION LOADMAP READS IS IN THE BLOCK [the reads, DISASSEMBLED, 0x48363A..0x483784]:
   the offsets are +0x0C (mapdata, (pxW/32)*(pxH/32)*2 bytes), +0x10 (mapattr, W*H*4 bytes in v2
   0x2000 and *8 in v1 0x1020), +0x20 (the feature names, +0x1C records of 0x84 bytes, 0x421F20)
   and the minimap, v2 +0x28 / v1 +0x38 ({u32 w, u32 h, w*h pixels}); W and H are +0x04/+0x08
   in 16-px cells. Each must lie inside the file and outside the tile range, and the minimap's
   picture flag (bit 0 of v2 +0x2C / v1 +0x3C) must be set; anything else is handed to the stock
   function, which reads the file again and leaves the tiles in the engine.

   WHO READS A SET OF NO TILES, and why each is safe [DISASSEMBLED]:
   - the stock terrain body 0x483FA0, reached only through the 0x484057 stub, which never hands
     a set of no tiles to it (tagpu_patches.c, terrain_window_on_map) -- so the spool is armed
     only when that stub is (tagpu_patches_terrain_window_armed, decided at attach);
   - the minimap build 0x466780, which reads tiles only when main+0x1426B, the map's picture,
     is NULL (0x46684F..0x466857). With the flag set, LoadMap stores 0x4B8DA0's result there
     (0x483900) and passes it to 0x4B8A80, whose first act is to read it (0x4B8A8B): the level
     either has a picture or faults before the minimap build runs. Only the teardown 0x483DD0
     writes it otherwise (0x483E0B);
   - our own readers, which take the pixels from the spool (tagpu_terr.c).

   A FALLBACK PUBLISHES NO SPOOL, so the spool the terrain pass sees is this map's or none:
   tnt_load publishes on every call, NULL when the map's tiles stay the engine's. A fallback
   after some tiles were read has moved the loading bar, and the stock function starts it again
   from 9: the bar steps back once, here and on the peers the load-progress packet tells. */

#define LOADTNT_VA    0x00429660u      /* stdcall(path), ret 4 */
#define TNT_HDR       0x40u            /* v1's header ends at +0x40, v2's at +0x30 */
#define TNT_CHUNK     1024             /* tiles a read: 1 MB, one view of the spool */
#define OFF_LOADBYTE  0x38D70
static const unsigned char LOADTNT_STOLEN[8] = {
    0x51, 0x53, 0x55, 0x56,             /* push ecx; push ebx; push ebp; push esi */
    0x8B, 0x74, 0x24, 0x14,             /* mov esi,[esp+0x14]                     */
};
/* THE READERS THE BLOCK IS SHAPED FOR. What tnt_load hands back is safe only for the code that
   reads it as retail 3.1 does: LoadMap's call and header reads (0x483633..0x483784), its tile-set
   build (0x483B5A..0x483BA6, after the map-feature join tagpu_packet_pub.c lands at 0x483B53),
   and the minimap build's early-out on the picture (0x46684F..0x466859), which is what keeps it
   off the set's missing pixels. An image that differs in any of them -- a patched exe, a mod's
   own image -- keeps its tiles in the engine. Each range's FNV-1a over the pristine exe's bytes,
   DISASSEMBLED and hashed 2026-12-03. */
static const struct { unsigned va, len, fnv; } TNT_READERS[] = {
    { 0x00483633u, 0x151u, 0x629F80DAu },
    { 0x00483B5Au, 0x04Cu, 0x98CE7A72u },
    { 0x0046684Fu, 0x00Au, 0xADF62CEAu },
};
static unsigned fnv1a(const unsigned char* p, unsigned n)
{
    unsigned h = 0x811C9DC5u;
    while (n--) h = (h ^ *p++) * 0x01000193u;
    return h;
}
typedef void* (__stdcall *tnt_load_fn)(const char*);
/* the file layer as 0x429660 calls it (stdcall; tagpu_resource.c names the `ret` sizes) */
typedef void* (__stdcall *eng_open_fn)(const char*);          /* 0x4BB5B0: handle or NULL */
typedef int   (__stdcall *eng_length_fn)(void*);              /* 0x4BBD00 */
typedef int   (__stdcall *eng_read_fn)(void*, void*, int);    /* 0x4BB7C0: bytes read */
typedef int   (__stdcall *eng_close_fn)(void*);               /* 0x4BB5D0 */
typedef void* (__cdecl *eng_alloc_fn)(const char*, unsigned); /* 0x4D83B0 MEM_Alloc */
typedef void  (__cdecl *eng_free_fn)(void*);                  /* 0x4D85A0 MEM_Free */
#define ENG_OPEN   ((eng_open_fn)(size_t)0x004BB5B0u)
#define ENG_LENGTH ((eng_length_fn)(size_t)0x004BBD00u)
#define ENG_READ   ((eng_read_fn)(size_t)0x004BB7C0u)
#define ENG_CLOSE  ((eng_close_fn)(size_t)0x004BB5D0u)
#define ENG_ALLOC  ((eng_alloc_fn)(size_t)0x004D83B0u)
#define ENG_FREE   ((eng_free_fn)(size_t)0x004D85A0u)

/* the stolen prologue, then 0x429668: the stock function. Written once at attach. */
static tnt_load_fn s_tntStock;

/* [off, off + len) inside [0, size) and outside the tiles [g0, g1) */
static int tnt_section_ok(unsigned long long off, unsigned long long len,
                          unsigned long long size, unsigned long long g0, unsigned long long g1)
{
    if (off > size || len > size - off) return 0;
    return off + len <= g0 || off >= g1;
}

/* the loading bar, as 0x4296C5 writes it: 9 after the first read, 90 after the last */
static void tnt_progress(int done, int total)
{
    char* ta = *(char**)(size_t)TA_MAINPP;
    if (ptr_ok(ta) && total > 0)
        *(unsigned char*)(ta + OFF_LOADBYTE) = (unsigned char)(9 + (81 * done) / total);
}

/* The rest of the file after `h`'s header, read into `buf` and the spool as the header says.
   1 when every read returned what it asked for and the minimap lies where the header says. */
static int tnt_fill(void* h, unsigned char* buf, TAGPU_TILESPOOL* spool, const unsigned* hdr,
                    unsigned size, unsigned mmIdx)
{
    const unsigned gfx = hdr[5], count = hdr[6], tiles = count * 1024u;
    const unsigned rest = size - gfx - tiles;
    unsigned mm, w, hh;
    int t;
    if (gfx > TNT_HDR && ENG_READ(h, buf + TNT_HDR, (int)(gfx - TNT_HDR)) != (int)(gfx - TNT_HDR))
        return 0;
    for (t = 0; t < (int)count; t += TNT_CHUNK) {
        const int n = (int)count - t < TNT_CHUNK ? (int)count - t : TNT_CHUNK;
        void* view;
        unsigned char* p = tagpu_tilespool_map_write(spool, t, n, &view);
        int got;
        if (!p) return 0;
        got = ENG_READ(h, p, n * 1024);
        tagpu_tilespool_unmap(view);
        if (got != n * 1024) return 0;
        tnt_progress(t + n, (int)count);
    }
    if (rest && ENG_READ(h, buf + gfx, (int)rest) != (int)rest) return 0;
    /* the minimap's size is in the file: its offset was checked against the tiles with the 8
       bytes of its header, and now its pixels are */
    mm = hdr[mmIdx] >= gfx + tiles ? hdr[mmIdx] - tiles : hdr[mmIdx];
    memcpy(&w, buf + mm, 4);
    memcpy(&hh, buf + mm + 4, 4);
    if (w > 0x10000u || hh > 0x10000u) return 0;
    return tnt_section_ok(hdr[mmIdx], 8ull + (unsigned long long)w * hh, size, gfx,
                          (unsigned long long)gfx + tiles);
}

/* LOADER THREAD, in place of 0x429660: see THE TILE SPOOL above. */
static void* __stdcall tnt_load(const char* path)
{
    unsigned hdr[TNT_HDR / 4];
    unsigned size, gfx, count, tiles, mmIdx, flags, i;
    unsigned long long g1, W, H;
    unsigned char* buf = NULL;
    TAGPU_TILESPOOL* spool = NULL;
    void* h = ENG_OPEN(path);
    char b[224];

    if (!h) goto stock;                 /* the stock function reports the missing file */
    {
        const int len = ENG_LENGTH(h);
        size = len > 0 ? (unsigned)len : 0u;
    }
    if (size < TNT_HDR || ENG_READ(h, hdr, (int)TNT_HDR) != (int)TNT_HDR) goto stock;
    if (hdr[0] == 0x2000u)      { mmIdx = 0x28 / 4; flags = hdr[0x2C / 4]; }
    else if (hdr[0] == 0x1020u) { mmIdx = 0x38 / 4; flags = hdr[0x3C / 4]; }
    else goto stock;
    W = hdr[1]; H = hdr[2]; gfx = hdr[5]; count = hdr[6];
    if (!(flags & 1u) || W == 0 || H == 0 || W > 0x10000u || H > 0x10000u) goto stock;
    if (count < 1 || count > TAGPU_TILESPOOL_MAX || gfx < TNT_HDR) goto stock;
    tiles = count * 1024u;
    g1 = (unsigned long long)gfx + tiles;
    if (g1 > size) goto stock;
    if (!tnt_section_ok(hdr[3], (W * 16 / 32) * (H * 16 / 32) * 2, size, gfx, g1) ||
        !tnt_section_ok(hdr[4], W * H * (hdr[0] == 0x2000u ? 4u : 8u), size, gfx, g1) ||
        !tnt_section_ok(hdr[8], (unsigned long long)hdr[7] * 0x84u, size, gfx, g1) ||
        !tnt_section_ok(hdr[mmIdx], 8, size, gfx, g1))
        goto stock;

    spool = tagpu_tilespool_make((int)count);
    if (!spool) goto stock;
    buf = (unsigned char*)ENG_ALLOC(path, size - tiles);
    if (!buf) goto stock;
    memcpy(buf, hdr, TNT_HDR);
    if (!tnt_fill(h, buf, spool, hdr, size, mmIdx)) goto stock;
    ENG_CLOSE(h);

    /* the block's header, as LoadMap will read it: no tiles, and every offset past them moved
       down by their size (each was checked to lie before or after them) */
    {
        static const unsigned moved[4] = { 0x0C / 4, 0x10 / 4, 0x20 / 4, 0 };
        unsigned* bh = (unsigned*)buf;
        for (i = 0; i < 4; i++) {
            const unsigned k = moved[i] ? moved[i] : mmIdx;
            if (bh[k] >= g1) bh[k] -= tiles;
        }
        bh[6] = 0;
    }
    tagpu_tilespool_publish(spool);
    _snprintf(b, sizeof b, "terrown: %u tiles (%u KB) held outside the process; LoadMap reads "
                           "%u KB of %s", count, tiles >> 10, (size - tiles) >> 10, path);
    b[sizeof b - 1] = 0;                /* msvcrt's _snprintf leaves a cut line unterminated */
    flog(b);
    return buf;

stock:
    tagpu_tilespool_publish(NULL);
    tagpu_tilespool_drop(spool);
    if (buf) ENG_FREE(buf);
    if (h) ENG_CLOSE(h);
    return s_tntStock(path);
}

void tagpu_terrown_tiles_init(void)
{
    unsigned char* tr;
    int i;
    if (g_config.gdi) return;
    if (!tagpu_patches_terrain_window_armed()) {
        flog("terrown: the map's tiles stay in the engine -- the terrain window bound 0x484057 "
             "is not installed");
        return;
    }
    if (memcmp((const void*)(size_t)LOADTNT_VA, LOADTNT_STOLEN, sizeof LOADTNT_STOLEN) != 0) {
        flog("terrown: the map's tiles stay in the engine -- engine bytes differ at 0x429660");
        return;
    }
    for (i = 0; i < (int)(sizeof TNT_READERS / sizeof TNT_READERS[0]); i++) {
        if (fnv1a((const unsigned char*)(size_t)TNT_READERS[i].va, TNT_READERS[i].len) !=
            TNT_READERS[i].fnv) {
            char b[160];
            _snprintf(b, sizeof b, "terrown: the map's tiles stay in the engine -- engine bytes "
                      "differ in 0x%06X..0x%06X", TNT_READERS[i].va,
                      TNT_READERS[i].va + TNT_READERS[i].len);
            b[sizeof b - 1] = 0;
            flog(b);
            return;
        }
    }
    tr = tagpu_detour_stub();
    if (!tr) {
        flog("terrown: the map's tiles stay in the engine -- no stub for 0x429660");
        return;
    }
    memcpy(tr, LOADTNT_STOLEN, sizeof LOADTNT_STOLEN);
    tr[8] = 0xE9;
    tagpu_detour_rel(tr + 9, LOADTNT_VA + sizeof LOADTNT_STOLEN);
    s_tntStock = (tnt_load_fn)(void*)tr;
    if (!tagpu_detour_land(LOADTNT_VA, (const unsigned char*)(size_t)tnt_load,
                           (int)sizeof LOADTNT_STOLEN)) {
        tagpu_detour_stub_free(tr);
        s_tntStock = NULL;
        flog("terrown: the map's tiles stay in the engine -- 0x429660 could not be written");
        return;
    }
    flog("terrown: LoadTNTFile 0x429660 replaced -- a map's tiles are held outside the process "
         "(Vulkan)");
}
