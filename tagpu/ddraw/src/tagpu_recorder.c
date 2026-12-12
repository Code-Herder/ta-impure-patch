/* tagpu_recorder.c -- the demo recorder's capture and its event hooks, on the game thread
   (research/notes/tadr-port/demo-recorder-skirmish-slice.md, S1 and S2a; the records are
   tagpu_recfmt.h's).

   WHERE IT RUNS. B2's stub at the sim step's call of the unit tick (0x4954ED, the only call of
   0x48AD30) calls tagpu_rec_capture before anything else: GameTime has just been incremented
   (0x4954C0) and every phase of the previous iteration has run, so a capture sees the world
   between two iterations, on the thread that owns it. Multiplayer file capture and mandatory
   contributions follow the step's network pump (0x4954C8) at the same B2 boundary. During play the
   game thread is the only writer of the engine records and of every SIM_STATE table the capture
   reads: the loader thread's writes end before the in-play entry (0x497F40 reads the loader's
   last store, bit 1 of main+0x38D75, before the first iteration). The event hooks (*The events*)
   record what the engine does between two captures, and only on that thread. The primary
   receive wrapper also runs on the loader's pump: it owns only its stack frame, private
   packet bytes and exact receive span, serializing receive/dispatch with the other pump.

   WHAT IT READS, AND WHY EACH READ IS IN BOUNDS.
   - The unit array [begin, begin + nslots * 0x118): nslots is the engine's own count
     (main+0x14351), checked against the array's last-slot pointer (main+0x1435B) before any use.
     The array lives from the level load (0x4854A0) to the teardown's first free (0x485980 at
     0x491B95); the recording ends on entry to the teardown (tagpu_rec_level_end), before it.
   - A live unit's mover, 0x2F bytes (the creates' allocation, 0x4860C4): a LIFETIME. The creates
     store it in the unit's +0x00 and only the destructor frees it, nulling +0x00 and clearing the
     live bit in the same call (0x486DB1..0x486DCE), all on this thread; so between two iterations
     a live unit's +0x00 is NULL or its own mover.
   - A live unit's two order lists, from their heads (+0x5C, +0x60) through each node's next
     (+0x4A): an ORDERING. Every node is made, linked, unlinked and freed by game-thread code (the
     54 allocations of 0x56 bytes, the linkers, 0x43A1F0 and MEM_Free), so between two iterations
     a list reached from a live unit holds live nodes. The vtable test on each node (0x4FD2C8) is
     a sanity filter on the value, and a failure ends the recording (REC_END_ORDERS) rather than
     reading on; so does a list past REC_ORDERS_MAX nodes. A node's owned object (+0x52) is read
     once, for its vtable: the node owns it (its installers 0x4388D0, 0x438930, 0x438A00 and
     0x438AD0 delete the one before, the node's destructor deletes it), so it is live while the
     node holds it -- for a unit of a type 1 or 2 owner, as every unit of a skirmish is. A type-3
     owner's air proxy (vtable 0x4FD9E0), to which each install hands the object (slot 1,
     0x44EF90), deletes it itself (0x490A10, and its destructor 0x4909A0).
   - The ten player records, in the main block, and their PlayerInfo blocks: 0xB9 bytes the
     constructor allocates (0x463BE0, called at 0x41D98B for main's eleven) and nothing frees in
     main's records -- the destructor 0x463C40 runs only on a stack-local record (0x454538,
     0x454607), and the reset keeps the pointer (0x464508).
   - The declared tables, each bounded by its own declaration: a static array's rows, a live
     prefix clamped to them, a heap table's counted rows. Their shadows are taken at the start,
     and grown once for a heap table that grows (table_grow).
   - The feature grid, the wreck pool and the feature defs: *The features* below.
   - The fields of the main block and .data replay-globals.tsv lists, and the projectile pool and
     its count: *The globals and the projectiles* below; for the harness's dump, the main block
     and .data whole.
   - The perspective of a skirmish's human seat, and in a multiplayer game of each local actor a
     human controls: the camera's scroll target, the view's size, the world point under the
     pointer, the region bits and, at the two click redirects, the armed order, the cursor index,
     the Interface Type and the click's own message; and the seat's unit block, walked within the
     bound *The perspective* states. All of it is game-thread state.
   - For the header, once: the unit-type definitions' names (UNITINFOCount of them), the weapons'
     names (the array's slots, tagpu_limits.h), the feature defs' names (their count), the
     skirmish settings and the game's options; and for the unit frame (header_codec) each def's
     air bit +0x241, sight height +0x170 and flight fields +0x192 and +0x19A..+0x1A9, and the main
     block's gravity, sea level and LosType.
   Every other id row's pointer is never dereferenced: its ID is one more than its row in its
   table, by arithmetic (tagpu_recfmt.h), and a pointer outside the table becomes REC_ID_BAD,
   counted and logged. Each event hook's reads are stated beside it.

   WHAT IT WRITES: its own memory -- the shadow images, contribution caches, ring and dump file --
   and the startup packet-length entry 0x512AF8, identified-text length/callback/mask
   entries 0x512B84/0x512ACC/0x512C6C through its redirected initializer. The primary
   receiver writes its dispatcher's stack pointer to privately owned packet storage;
   nested pumps restore their parent's main+0x4C9/+0x4CD transport metadata. Validated
   identified text replaces the first 65 bytes of that private receive allocation
   before entering the stock text case. The host's extended start retains the engine's
   original start action (mp_start_send / mp_start_receive). Native CreatePlayer receives
   the original 21-byte prefix plus a public key and the fingerprint through the redirect at
   0x4CA762, with this build's play revision in the prefix's WORD +0x11; the host's
   native-create size branch at 0x454315 takes only data that carries both at that revision
   (mp_join_admit), and sends any other joiner to the engine's own refusal. The event
   hooks write nothing the simulation reads; the one site that changes a path, the network tests
   of the five fire functions, builds a packet on the fire function's own stack while a skirmish
   is recorded (*The events*). */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tagpu_board.h"
#include "tagpu_boardwire.h"
#include "tagpu_recorder.h"
#include "tagpu_modgate.h"
#include "tagpu_modprint.h"
#include "tagpu_modload.h"
#include "tagpu_regstore.h"
#include "tagpu_recmp.h"
#include "tagpu_recmp_channel.h"
#include "tagpu_recmp_players.h"
#include "tagpu_recmp_units.h"
#include "tagpu_recmp_named.h"
#include "tagpu_recmp_roots.h"
#include "tagpu_recmp_explored.h"
#include "tagpu_recmp_chat_wire.h"
#include "tagpu_recmp_chat_inbox.h"
#include "tagpu_recmp_text.h"
#include "tagpu_recmp_pov.h"
#include "tagpu_persp.h"
#include "tagpu_cover.h"
#include "tagpu_recfmt.h"
#include "tagpu_recdiff.h"
#include "tagpu_reccodec.h"
#include "tagpu_replay_layout.h"
#include "tagpu_replay_globals.h"
#include "tagpu_simreg.h"
#include "tagpu_limits.h"
#include "tagpu_log.h"
#include "tagpu_reclaim.h"
#include "tagpu_opt.h"
#include "tagpu_detour.h"
#include "tagpu_patches.h"
#include "tagpu_puppet.h"
#include "tagpu_allysight.h"
#include "tagpu_refuse.h"
#include "tagpu_replay.h"
#include "tagpu_impai.h"
#include "tagpu_zoom.h"
#include "crc32.h"
#include "git.h"
#include "dd.h"
#include "tagpu_prof.h"

#define TA_MAINPP      0x00511DE8u
#define OFF_PLAYERS    0x1B63       /* the eleven player records, 0x14B apart                     */
#define PL_STRIDE      0x14B
#define PL_ALL         11
#define PL_SIGHT       0x7C         /* u8* the sight counters, one a cell, and their bytes at      */
#define PL_SIGHTLEN    0x88         /*   +0x88: the player init allocates +0x88 bytes there
                                         (0x464866..0x46487B), freed only at the level's end    */
#define PL_INFO        0x27         /* PlayerInfo*: +0x95 the side, +0x96 the logo (the saver's)  */
#define PL_NAME        0x2B         /* the long name the join stores (0x450BA3), 0x1E bytes         */
#define PL_NAMELEN     0x1E
#define PL_CONTROLLER  0x73
#define PL_ALLY        0x108        /* the alliance row, 11 bytes (the saver's `Alliances`)        */
#define PL_LIVE        0x144        /* u16: the player's live units; the destructor's decrement
                                       (0x486DFC) to 0 eliminates it (0x486E54)                  */
#define OFF_BUCKETS    0x1429F      /* the sort buckets, 10 bytes each                            */
#define OFF_BCOLS      0x142A3      /* u32 columns, and u32 rows at +0x142A7 (LoadMap, 0x482CA3)   */
#define OFF_BROWS      0x142A7
#define OFF_OFFMAP     0x142B7      /* the off-map bucket's address (compared at 0x412834)          */
#define BUCKET_STRIDE  10
#define OFF_NSLOTS     0x14351      /* u16: the unit array's slots, N * 10 + 1                     */
#define OFF_BEGIN      0x14357
#define OFF_LAST       0x1435B      /* the last slot's address, not one past it                   */
#define OFF_UCOUNT     0x1438F      /* UNITINFOCount                                              */
#define OFF_UDEFS      0x1439B
#define UD_STRIDE      0x249
#define UD_NAME        0x20         /* UnitName                                                   */
#define UD_NAMELEN     0x20
/* a def's fields the unit frame's air rules take as constants (RT_AIR; tagpu_reccodec.c) */
#define UD_AIRBITS     0x241        /* dword: bit 11 sends the unit to the air step 0x43D290, else
                                       0x43CD20 (0x43DD36..0x43DD44, DISASSEMBLED)               */
#define UD_AIRBIT      0x800u
#define UD_SIGHT_H     0x170        /* u8: the sight emit's height term (0x4827FB)                */
#define UD_MAXV        0x192        /* i32 16.16 maxvelocity (read at 0x43D301, DISASSEMBLED)     */
#define UD_BRAKE       0x19A        /* i32 16.16 brakerate                                       */
#define UD_ACC         0x19E        /* i32 16.16 acceleration (read at 0x43D2FB, DISASSEMBLED)    */
#define UD_BANK        0x1A2        /* i32 16.16 bankscale                                       */
#define UD_PITCH       0x1A6        /* i32 16.16 pitchscale; these three as the def loader writes
                                       them (0x42C129..0x42C243, DISASSEMBLED by the size
                                       research: research/sizelab/air-challenge/lib_int/airdefs.py) */
#define UD_MAXHP       0x1FA        /* u32 the hit points at most (read at 0x41BB26 and 0x48AE8D,
                                       DISASSEMBLED): the unit frame's HP rules (RT_TYPES)      */
_Static_assert(UD_PITCH + 4 <= UD_STRIDE && UD_AIRBITS + 4 <= UD_STRIDE && UD_MAXHP + 4 <= UD_STRIDE,
               "the air and type fields lie inside a def");
#define SLOPE_TABLE    0x00505200u  /* the ground step's slope bytes, read at 0x505205 + sl with sl
                                       in -5..5 (0x43CC61, DISASSEMBLED): REC_SLOPES of them in
                                       the executable's .data, which nothing writes            */
#define OFF_GRAVITY    0x14263      /* i32: gravity (replay-globals.tsv, a `leave` field)         */
#define OFF_SEALEVEL   0x1427F      /* u8: sea level; the sight emit raises an altitude to
                                       (it + 1) << 16 (0x48280B..0x482813: the byte read by
                                       `mov al` after `xor eax, eax`, DISASSEMBLED)              */
#define WPN_STRIDE     0x115        /* a weapon's record; its name is its first 0x20 bytes         */
#define WPN_NAMELEN    0x20
#define OFF_EACH       0x37EE6      /* u16: the units each player may have                        */
#define OFF_GAMETIME   0x38A47
#define OFF_GSTATE     0x391E9      /* GameingState*: +0 the mode (0x435100), +0x204 the TNT path  */
#define GS_TNT         0x204
#define OFF_CONTROLLED 0x2A42       /* u8: the player the local game commands                      */
#define OFF_VIEWED     0x2A43       /* u8: the player whose view it draws                         */
#define OFF_NETWORK    0x2A44       /* bit 0: network game, tested by Send_UnitDeath 0x4864B0 */
#define OFF_NPLAYERS   0x2A3C       /* u16: the player count the SKIRMISH screen set (0x47AF39)     */
#define OFF_LOSTYPE    0x14281      /* u16: bits 0-2 the options; bit 3 is the fog grid's own      */
#define OFF_CMDRDEATH  0x37EF6      /* u32: ActiveCommanderDeath                                  */
#define OFF_DIFFICULTY 0x37EEE      /* u32 (0x401441)                                             */
#define OFF_SETTINGS   0x29A0       /* the skirmish settings: +0x118 fixed starts, +0x11C the map  */
#define OFF_NPROJ      0x141F3      /* u32: the projectile pool's count                           */
#define OFF_PROJ       0x141F7      /* the projectile pool: TAGPU_LIM_PROJ records of 0x6B bytes   */
#define DATA_BEGIN     0x00501000u  /* .data, REC_DATA_BYTES from here (the section header)        */
#define OFF_MAPPED     0x14273      /* the explored map, REC_MAPPED_BYTES of the grid's columns
                                       and rows (LoadMap 0x483CF6..0x483D25)                    */
#define OFF_GRID_W     0x14233      /* the feature grid's columns and rows, i32                   */
#define OFF_GRID_H     0x14237
#define MODE_SKIRMISH  2
#define MODE_NETWORK   3
#define U_MOVER        0x00         /* the mover, a record of its own (the image's tail)           */
#define U_ORDERS       0x5C         /* the order lists' heads: the main list and the sub list      */
#define U_SUBORDERS    0x60
#define U_OWNER        0x96         /* the owning player's record                                 */
#define U_COB          0x9A
#define U_WATER        0x10A        /* the water state, a dword: 0x43DB50 alone writes it          */
#define U_STATEBYTE    0x10E
#define U_STATE        0x110
#define U_ALIVE        0x10000000u
#define U_TYPE         0x92         /* the type row: its ID says whether a slot changed type      */
#define U_POS          0x6A         /* x, altitude, z, as the set-position writes them (0x48AA5F) */
#define ORD_VTABLE     0x4FD2C8u    /* every live node's (0x43A0DA, 0x43A131)                      */
#define ORD_UNIT       0x0E
#define ORD_FLAGS      0x42
#define ORD_SUBLIST    0x40000u     /* the node belongs on the sub list (the linkers)              */
#define ORD_NEXT       0x4A

#define VERIFY_ROUND   30           /* iterations in which every unit slot is checked once        */
#define VERIFY_TABLE   16384        /* bytes of declared rows checked each iteration, at least a row */
#define VERIFY_CHUNK   0x7000       /* the most bytes of declared rows one verify record carries  */
#define SPAN_MAX       SIM_ROW_MAX  /* the most image bytes one RK_TABLE_SPAN carries; a declared
                                       row wider than this is refused, since a row goes whole, and
                                       the declaration macros fail the build on one (tagpu_simreg.h) */
#define SPAN_GAP       8            /* unchanged bytes a span bridges rather than splitting        */
#define HEADER_MAX     0xFF00       /* an RK_HEADER's body; its length is a u16                    */
#define IMG_DWORDS     (REC_PLAYER_DWORDS > REC_UNIT_DWORDS ? REC_PLAYER_DWORDS : REC_UNIT_DWORDS)
#define ORD_SCRATCH    (REC_ORDERS_MAX * REC_ORDER_IMAGE)
_Static_assert(RECMP_ORDER_BYTES == REC_ORDER_IMAGE && RECMP_ORDER_MAX == REC_ORDERS_MAX,
               "contributions carry the recorder's bounded order images");

/* ---- the layout, as masks ------------------------------------------------------------------- */

/* Per image dword, the bits that are values or id bytes; per id row, where it is in the image and
   its table. Four images: a unit's (its record, then its mover's), a player's (its record, then
   its PlayerInfo's), an order node's and a projectile's. Built once from the generated table, which
   the build keeps equal to replay-layout.tsv. */
#define RL_ROWS (sizeof tagpu_replay_layout / sizeof tagpu_replay_layout[0])
typedef struct { unsigned short off; unsigned char table; } IdRow;
/* the feature images' value bits: a cell's, and a wreck record's as each kind of def lays it out
   (*The features*) */
static unsigned char s_cmask[REC_CELL_BYTES];
static unsigned char s_w3mask[REC_WRECK_BYTES], s_wgmask[REC_WRECK_BYTES];
static void feat_masks_row(const ReplayLayoutRow* r);
enum { IMG_UNIT, IMG_PLAYER, IMG_ORDER, IMG_PROJ, IMG_KINDS };
static unsigned s_umask[REC_UNIT_DWORDS], s_pmask[REC_PLAYER_DWORDS];
static unsigned s_omask[REC_ORDER_IMAGE / 4], s_jmask[REC_PROJ_DWORDS];
static IdRow    s_ids[IMG_KINDS][RL_ROWS];           /* an image's id rows are at most every row */
static unsigned s_nids[IMG_KINDS], s_masked;

static void masks_init(void)
{
    static unsigned char b[IMG_KINDS][REC_PLAYER_IMAGE];
    unsigned i, k;
    if (s_masked) return;
    for (k = 0; k < IMG_KINDS; k++) memset(b[k], 0, sizeof b[k]);
    memset(b[IMG_UNIT], 0xFF, REC_MOVER_AT + REC_MOVER_BYTES);      /* the pads stay zero */
    memset(b[IMG_PLAYER], 0xFF, REC_PLAYER_BYTES);
    memset(b[IMG_PLAYER] + REC_INFO_AT, 0xFF, REC_INFO_BYTES);
    memset(b[IMG_ORDER], 0xFF, REC_ORDER_BYTES);
    memset(b[IMG_PROJ], 0xFF, REC_PROJ_BYTES);
    memset(s_cmask, 0xFF, sizeof s_cmask);
    memset(s_w3mask, 0xFF, sizeof s_w3mask);
    memset(s_wgmask, 0xFF, sizeof s_wgmask);
    for (i = 0; i < RL_ROWS; i++) {
        const ReplayLayoutRow* r = &tagpu_replay_layout[i];
        unsigned img = r->record == RL_PLAYER || r->record == RL_INFO ? IMG_PLAYER :
                       r->record == RL_ORDER ? IMG_ORDER : r->record == RL_PROJ ? IMG_PROJ :
                       IMG_UNIT;
        if (r->record == RL_CELL || r->record == RL_WRECK3DO || r->record == RL_WRECKGAF) {
            feat_masks_row(r);
            continue;
        }
        unsigned at = r->offset + (r->record == RL_MOVER ? REC_MOVER_AT :
                                   r->record == RL_INFO ? REC_INFO_AT : 0);
        if (r->target != RL_T_NONE) {
            s_ids[img][s_nids[img]].off = (unsigned short)at;
            s_ids[img][s_nids[img]].table = r->target;
            s_nids[img]++;
            continue;
        }
        if (r->cls == RL_PUPPET0 || r->cls == RL_PUPPET1) continue;   /* values */
        for (k = 0; k < r->size; k++)
            b[img][at + k] &= (unsigned char)(r->mask ? ~(r->mask >> (8 * k)) : 0);
    }
    memcpy(s_umask, b[IMG_UNIT], sizeof s_umask);
    memcpy(s_pmask, b[IMG_PLAYER], sizeof s_pmask);
    memcpy(s_omask, b[IMG_ORDER], sizeof s_omask);
    memcpy(s_jmask, b[IMG_PROJ], sizeof s_jmask);
    s_masked = 1;
}

/* ---- the level and its IDs ------------------------------------------------------------------ */

typedef struct Level {
    char*    ta;
    char*    begin;         /* the unit array                                    */
    unsigned nslots;
    char*    defs;          /* the unit-type definitions and how many             */
    unsigned ndefs;
    char*    buckets;       /* the sort buckets and how many                      */
    unsigned nbuckets;
    char*    offmap;
    char*    proj;          /* the projectile pool, TAGPU_LIM_PROJ records        */
} Level;

static char* ta_main(void)
{
    return *(char**)(size_t)TA_MAINPP;
}

static int game_mode(const char* ta)
{
    const char* gs = *(char* const*)(ta + OFF_GSTATE);
    return gs ? *(const int*)gs : 0;
}

static int level_read(char* ta, Level* L)
{
    unsigned short n = *(unsigned short*)(ta + OFF_NSLOTS);
    char* b = *(char**)(ta + OFF_BEGIN);
    char* last = *(char**)(ta + OFF_LAST);
    unsigned cols = *(unsigned*)(ta + OFF_BCOLS), rows = *(unsigned*)(ta + OFF_BROWS);
    if (!b || n < 2 || last != b + (size_t)(n - 1) * REC_UNIT_BYTES) return 0;
    L->ta = ta;
    L->begin = b;
    L->nslots = n;
    L->defs = *(char**)(ta + OFF_UDEFS);
    L->ndefs = *(unsigned*)(ta + OFF_UCOUNT);
    L->buckets = *(char**)(ta + OFF_BUCKETS);
    L->nbuckets = (cols && rows && cols < 0x10000 && rows < 0x10000) ? cols * rows : 0;
    L->offmap = *(char**)(ta + OFF_OFFMAP);
    L->proj = *(char**)(ta + OFF_PROJ);
    return 1;
}

static unsigned s_bad;                   /* pointers outside their tables, this recording      */
static unsigned s_badlog;                /* of them, the ones logged                           */
static unsigned s_smarks, s_sfulls;      /* script slices marked, and steps that marked every
                                            slice, this recording (THE SLICE MARKERS)          */
static unsigned s_queries;               /* the owner's queries recorded (THE OWNER'S QUERIES) */

static unsigned char s_mp_sites, s_mp_tried;
static unsigned char s_mp_as_stock;      /* the test's lever tagpu_modprint_stock.on, read at attach: this process's players carry
                                            stock's data and it sends as stock does (tools/mods/modmp.py, tools/mp_agree.py) */
static RecMpChatInbox* s_mp_chat_inbox;
static GUID s_mp_active_match;
static DWORD s_mp_local;
typedef struct {
    unsigned active, origin, tick;
    uint64_t event;
    GUID match;
    unsigned text_seen;
    RecMpTextEntry text;
} MpChatContext;
static MpChatContext s_mp_chat;
static uint64_t s_mp_chat_serial;
static RecMpText* s_mp_text;
static RecMpTextQueue* s_mp_text_queue;
static unsigned s_mp_text_failed;
static RecMpChannel* s_mp_channel;
/* Whether this game thread still applies what the channel delivers. Cleared for good by
   mp_relinquish, while s_mp_channel lives on for this peer's own contributions. */
static unsigned s_mp_consuming;
/* Borrowed by the game producer until file_end. The ring's writer owns its
   lifetime and cannot free it before that end publication. */
static RecMpFile* s_mp_file;
static void mp_record_begin(const Level* L, int tick, const RecMpConfig* config);
static void mp_record_end(int channel_ended);
static RecMpRoster s_mp_roster;
static unsigned s_mp_heard[RECMP_ACTORS];   /* by roster actor: the newest source tick whose packets are all taken */
static RecMpPlayers* s_mp_players;
static RecMpSeatMaps* s_mp_seats;
static RecMpUnits* s_mp_units;
static RecMpExplored* s_mp_explored;
static const unsigned char* s_mp_explored_map;
static unsigned char* s_mp_explored_image;
static unsigned s_mp_explored_w, s_mp_explored_h, s_mp_explored_cells, s_mp_explored_bytes;
static RecMpNamed* s_mp_named;
/* each local actor's perspective as contributed, and every remote one's as received
   (mp_pov_capture); s_mp_advanced: the channel has advanced once, so a click has a capture tick to
   be published at; s_mp_pov_failed: a click's publication was refused, which mp_capture turns into
   the contribution's refusal at its next B2 */
static RecMpPov* s_mp_pov;
static unsigned s_mp_advanced, s_mp_pov_failed, s_mp_clicks_odd;
/* the drawing board's RECMP_MARK bodies: the first applied, for its log line, and those refused */
static unsigned s_mp_marks_seen, s_mp_marks_bad;
static unsigned s_mp_marks_tick, s_mp_marks_sent;   /* the bodies sent at capture tick s_mp_marks_tick */
static unsigned char s_mp_pov_seen[RECMP_ACTORS];
static RecSelEntry s_mp_sel_now[REC_SEL_MAX], s_mp_sel_last[REC_SEL_MAX];
static int mp_pov_capture(const Level* L, unsigned tick);
static void mp_pov_log(const RecMpHeader* h, unsigned tick, const char* where);
static void mp_pov_end(void);
static RecMpRoots* s_mp_roots;
static RecMpRootsQueue* s_mp_roots_queue;
static const char* s_nano_unit;
static const void* s_nano_out;
static Level s_mp_level;
static DWORD s_mp_tid;
static unsigned s_mp_tick, s_mp_roots_failed;
static unsigned char s_mp_roots_seen[RECMP_ACTORS];
typedef struct { unsigned origin, tick, birth, before_capture; } MpRootRef;
static void mp_roots_end(void);
static int mp_events_flush(unsigned through);
static void mp_roots_push(const char* unit, unsigned kind, const void* image, unsigned bytes);
static int mp_roots_prepare(const char* unit, MpRootRef* out);
static void mp_roots_publish(const MpRootRef* ref, unsigned kind, const void* image, unsigned bytes);
static unsigned mp_roots_unit(const char* unit, unsigned cob, int check_cob);
static void mp_roots_log(const RecMpPacket* packet, unsigned applied_tick, const char* where);
static unsigned s_mp_logtick;
static RecMpOrderCache* s_mp_orders;
static unsigned char s_mp_order_scratch[ORD_SCRATCH];
static unsigned char s_mp_orders_seen[REC_PLAYERS];
static int mp_orders_capture(const Level* L, unsigned tick);
static int mp_units_capture(const Level* L, unsigned tick);
static void mp_units_log(const RecMpPacket* packet, unsigned tick, const char* where);
static int mp_orders_receive(const Level* L, const RecMpPacket* packet, unsigned tick);
static const unsigned* mp_births(const Level* L);
static unsigned id_in(const char* p, const char* base, unsigned stride, unsigned n);
static void player_image(const Level* L, unsigned i, unsigned* img);

static void mp_match_log(const char* action, DWORD origin, const GUID* match)
{
    tagpu_logf("recmp: %s match %08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X, host ID %u",
               action, (unsigned)match->Data1, match->Data2, match->Data3,
               match->Data4[0], match->Data4[1], match->Data4[2], match->Data4[3],
               match->Data4[4], match->Data4[5], match->Data4[6], match->Data4[7], (unsigned)origin);
}

/* The queued receiver copies a split message without checking its caller's
   capacity (0x46354F..0x463567). Every split length is a u16: a 0x2C's own
   16-bit size field (0x463919..0x463923, read by the call at 0x46391F) or the
   fixed table word at 0x463931. Reserve their full
   range before calling it. Raw/system messages use the SDK's size negotiation.
   Native sends continue to use main+0x2A38, so they cannot overwrite this input.
   The pump lock owns the transport's receive cursors and main+0x4C9/0x4CD from
   receive through dispatch. A recursive call gets distinct storage and restores
   its parent's metadata. Storage survives pump return: retail consumers may
   retain the last packet between receives. The receiver reuses or resizes it
   only on a subsequent receive at this depth; the retail shared buffer can
   already be reused or resized by any subsequent receive. Native dispatch
   retains its own packet mutations. */
#define MP_RX_BYTES 65536u
typedef struct MpReceiveStorage {
    struct MpReceiveStorage* nested;
    unsigned char* buffer;
    unsigned capacity;
} MpReceiveStorage;
typedef struct MpReceiveFrame {
    struct MpReceiveFrame* previous;
    MpReceiveStorage* storage;
    char* ta;
    unsigned char* buffer;
    unsigned capacity, bytes, from, to;
} MpReceiveFrame;
_Static_assert(sizeof(MpReceiveFrame)<=127, "receive frame fits the wrapper's stack instruction");
static DWORD s_mp_rx_tls = TLS_OUT_OF_INDEXES;
static CRITICAL_SECTION s_mp_rx_lock;
/* The serialized pump reuses one slot per recursion depth, across threads and
   levels. Only peak depth grows this process-lifetime chain; entering another
   frame or ending a level never invalidates the last packet's native aliases. */
static MpReceiveStorage s_mp_rx_storage;

unsigned tagpu_rec_wire_received(const void* message)
{
    MpReceiveFrame* frame;
    if (!message || s_mp_rx_tls==TLS_OUT_OF_INDEXES) return 0;
    frame=TlsGetValue(s_mp_rx_tls);
    return frame && message==frame->buffer ? frame->bytes : 0;
}

/* The wrapper reserves this frame on its own stack before entering the stock
   no-argument pump. All original registers/flags survive each callout. */
static int __cdecl mp_receive_enter(MpReceiveFrame* frame)
{
    /* A busy pump consumes no SDK message and adds no lock-wait edge to the
       engine's loading/game-thread locks. Its current owner keeps receiving;
       the other caller returns the pump's ordinary no-work result. */
    if (!TryEnterCriticalSection(&s_mp_rx_lock)) return 0;
    memset(frame,0,sizeof *frame);
    frame->previous=TlsGetValue(s_mp_rx_tls);
    if (frame->previous) {
        MpReceiveStorage* parent=frame->previous->storage;
        if (!parent->nested)
            parent->nested=HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,sizeof *parent->nested);
        frame->storage=parent->nested;
        if (!frame->storage) {
            LeaveCriticalSection(&s_mp_rx_lock);
            return 0;
        }
    } else frame->storage=&s_mp_rx_storage;
    frame->buffer=frame->storage->buffer;
    frame->capacity=frame->storage->capacity;
    frame->ta=ta_main();
    if (frame->ta) {
        memcpy(&frame->from,frame->ta+0x4C9,4);
        memcpy(&frame->to,frame->ta+0x4CD,4);
    }
    if (!TlsSetValue(s_mp_rx_tls,frame)) {
        LeaveCriticalSection(&s_mp_rx_lock);
        tagpu_logf("recmp: primary receive frame unavailable");
        return 0;
    }
    return 1;
}

static void __cdecl mp_receive_leave(MpReceiveFrame* frame)
{
    if (frame->previous && frame->ta) {
        memcpy(frame->ta+0x4C9,&frame->from,4);
        memcpy(frame->ta+0x4CD,&frame->to,4);
    }
    TlsSetValue(s_mp_rx_tls,frame->previous);
    LeaveCriticalSection(&s_mp_rx_lock);
}

/* Call-entered at 0x453D94: entry[5] is the stock pump's message pointer at
   esp+0x10. The SDK writes only into this frame's allocation. A too-small
   response must increase capacity; it has not consumed the pending message.
   Allocation failure leaves that message pending for a later pump visit. */
static int __cdecl mp_receive_packet(unsigned* entry)
{
    typedef HRESULT (__attribute__((thiscall)) *QueuedFn)(void*,void*,void*,DWORD*);
    typedef HRESULT (__stdcall *RawFn)(void*,void*,DWORD*);
    typedef void (__stdcall *StatsFn)(unsigned,unsigned,unsigned);
    MpReceiveFrame* frame=TlsGetValue(s_mp_rx_tls);
    unsigned raw=*(const unsigned*)0x506DBC==0;
    HRESULT result;
    DWORD bytes;
    if (!frame || !frame->ta || !((unsigned char)frame->ta[OFF_NETWORK]&1)) return 0;
    frame->bytes=0;
    if (!frame->buffer) {
        frame->buffer=HeapAlloc(GetProcessHeap(),0,MP_RX_BYTES);
        if (!frame->buffer) return 0;
        frame->capacity=MP_RX_BYTES;
        frame->storage->buffer=frame->buffer;
        frame->storage->capacity=frame->capacity;
    }
    for (;;) {
        bytes=frame->capacity;
        result=raw ? ((RawFn)(size_t)0x4C9840)(frame->ta+0x14,frame->buffer,&bytes) :
                     ((QueuedFn)(size_t)0x462F30)((void*)0x51E300,frame->ta+0x14,
                                                 frame->buffer,&bytes);
        if (result!=(HRESULT)0x8877001E) break;
        if (bytes<=frame->capacity) return 0;
        unsigned char* next=HeapReAlloc(GetProcessHeap(),0,frame->buffer,bytes);
        if (!next) return 0;
        frame->buffer=next; frame->capacity=bytes;
        frame->storage->buffer=next; frame->storage->capacity=bytes;
    }
    if (result!=S_OK || !bytes || bytes>frame->capacity) return 0;
    frame->bytes=bytes;
    entry[5]=(unsigned)(size_t)frame->buffer;
    ((StatsFn)(size_t)0x415EF0)(frame->buffer[0],bytes,0);
    if (raw) ((StatsFn)(size_t)0x415F40)(bytes,0,0);
    return 1;
}

/* DISASSEMBLED: only the host branch of 0x496CE0 reaches call 0x496D25;
   PlayerInfo+0x97 bit 0 selects it. 0x451DF0 copies this stack packet into
   the engine queue (0x462710/0x4628D0), or sends it before returning in raw
   mode. Keep its start action and stdcall ret 12, with a fresh ID per call. */
static int __stdcall mp_start_send(DWORD origin, const void* message, unsigned bytes)
{
    typedef int (__stdcall *SendFn)(DWORD, const void*, unsigned);
    RecMpStart start;
    GUID match;
    (void)message;
    (void)bytes;
    memset(&start, 0, sizeof start);
    start.code = 0x08;
    start.version = RECMP_START_VERSION;
    start.bytes = sizeof start;
    start.origin = origin;
    unsigned ready = SUCCEEDED(CoCreateGuid(&match));
    if (ready) {
        start.match = match;
        mp_match_log("send", origin, &match);
    } else {
        /* The splitter always expects the extended size. A zero ID preserves
           the engine start while every recorder refuses this match. */
        memset(&start.match, 0, sizeof start.match);
        tagpu_logf("recmp: no fresh match ID: no contributions");
    }
    tagpu_recmp_chat_inbox_start(s_mp_chat_inbox,ready ? &match : NULL,ready ? origin : 0);
    return ((SendFn)(size_t)0x451DF0)(origin, &start, sizeof start);
}

/* DISASSEMBLED: the 0x08 case enters at 0x4553BE with its message at esp+0x10
   and source player in EDI (esp+0x14 holds its row index). Only the game thread
   in lobby/start states 2/3 accepts
   metadata. tagpu_wire_received supplies the actual span, not buffer capacity.
   The ten-row bound precedes the process-lifetime PlayerInfo read. */
static void __cdecl mp_start_receive(void* frame)
{
    const void* message = ((const void* const*)frame)[4];
    const char* player = *(const char* const*)((const char*)frame - 0x24);
    char* ta = ta_main();
    const char* info;
    size_t off;
    unsigned state, id;
    DWORD from;
    GUID match;
    if (!ta || GetCurrentThreadId() != g_ddraw.gui_thread_id || game_mode(ta) != 3 ||
        !((unsigned char)ta[OFF_NETWORK] & 1)) return;
    memcpy(&state, ta + 0x391F1, sizeof state);
    if (state != 2 && state != 3) return;
    tagpu_recmp_chat_inbox_start(s_mp_chat_inbox,NULL,0);
    off = (size_t)player - (size_t)(ta + OFF_PLAYERS);
    if (off % PL_STRIDE || off / PL_STRIDE >= REC_PLAYERS) return;
    memcpy(&from, ta + 0x4C9, sizeof from);
    memcpy(&id, player + 4, sizeof id);
    memcpy(&info, player + PL_INFO, sizeof info);
    if (!info || !from || id != from || !((unsigned char)info[0x97] & 1) ||
        !tagpu_recmp_start_read(message, tagpu_wire_received(message), from, &match)) {
        tagpu_logf("recmp: start metadata refused: no contributions");
        return;
    }
    tagpu_recmp_chat_inbox_start(s_mp_chat_inbox,&match,from);
    mp_match_log("receive", from, &match);
}

/* The native player data: the engine's 21 bytes, the key, then Impure's tail. Stock takes exactly 21 at 0x454315, so a stock host refuses this. A
   host of this build takes the key with a tail up to the bound, so a tail's length is free to grow, and refuses the rest (mp_join_admit). */
#define MP_DATA_BASE     (RECMP_PRIMARY_BYTES + sizeof(RecMpPublic))
#define MP_DATA_TAIL_MAX 1024

/* The engine's 21 bytes end in two WORDs, +0x11 and +0x13, which stock sends as 0 and 0x50 (the pushes at 0x451375 and 0x45135F, stored at
   0x4CA740 and 0x4CA74B) and whose host takes no others (0x45435B, 0x454362). Impure sends in the first the revision of what its peers send
   each other in play, and its host takes only its own (mp_join_admit). A change to what a message carries, or to how a receiver acts on one,
   raises the number, and then neither build plays in the other's game: a host that knows no revision still tests the WORD for stock's 0.
   1: a tick's units arrive in up to four 0x2C messages and the receiver steps them on the last (tagpu_patches.c, unit_stream). */
#define MP_PLAY_REVISION    1u
#define MP_PLAY_REVISION_AT 0x11

/* DISASSEMBLED: native CreatePlayer at 0x4CA762 receives the engine's 21-byte
   initial data. Keep its password (bytes 0..0x10) and its WORD +0x13, put the play
   revision in its WORD +0x11, and add a public key and the fingerprint. The primary SDK
   binds the data to the actual native owner; a private peer cannot replace another
   owner's key. Private bindings are signed off-thread and require no extra
   primary-session send during play.

   THE REVISION IS IN EVERY PLAYER THIS PROCESS MAKES, or the process sends as stock does
   (tagpu_rec_mp_revision_held): under the lever the data is stock's own, and a player
   whose key could not be made still sends the 21 bytes at this revision, which every
   host refuses -- a current one by their size, any other by its test of the WORD for 0. */
static HRESULT __stdcall mp_create_player(IDirectPlay2A* dp, DWORD* id, DPNAME* name,
                                           HANDLE event, const void* data,
                                           DWORD bytes, DWORD flags)
{
    const RecMpKey* key;
    const MODPRINT* print;
    unsigned char extended[MP_DATA_BASE + MODPRINT_TAIL];
    RecMpPublic public;
    if (s_mp_as_stock) {
        tagpu_logf("recmp: tagpu_modprint_stock.on: stock's player data, no key and no fingerprint");
        return IDirectPlay2_CreatePlayer(dp, id, name, event, (void*)data, bytes, flags);
    }
    /* the call's arguments are the frame's buffer and 0x15, in the bytes mp_init matched at 0x4CA749: anything else makes no player */
    if (!data || bytes != RECMP_PRIMARY_BYTES) {
        tagpu_logf("recmp: CreatePlayer with %lu bytes of data: refused, no player made", (unsigned long)bytes);
        return DPERR_INVALIDPARAMS;
    }
    memcpy(extended, data, RECMP_PRIMARY_BYTES);
    extended[MP_PLAY_REVISION_AT] = (unsigned char)MP_PLAY_REVISION;
    extended[MP_PLAY_REVISION_AT + 1] = (unsigned char)(MP_PLAY_REVISION >> 8);
    if (!(key = tagpu_recmp_key())) {
        tagpu_logf("recmp: primary identity unavailable: this player sends the engine's 21 bytes at this play revision, which every host refuses");
        return IDirectPlay2_CreatePlayer(dp, id, name, event, extended, bytes, flags);
    }
    tagpu_recmp_public(key, &public);
    memcpy(extended + RECMP_PRIMARY_BYTES, &public, sizeof public);
    /* The print follows the key, so a peer reads both from one record, and a process's print never changes, so this one send serves the session.
       Waited for here: a player who would differ can never appear in the room without it. */
    if ((print = tagpu_modprint_wait())) {
        tagpu_modprint_tail_put(print, extended + MP_DATA_BASE);
        bytes = sizeof extended;
    } else {
        tagpu_logf("recmp: no fingerprint (its walk failed): a current host refuses this player as an older build");
        bytes = MP_DATA_BASE;
    }
    return IDirectPlay2_CreatePlayer(dp, id, name, event, extended, bytes, flags);
}

/* The joiner's short name, from DirectPlay's own record of the ID: the message's name pointers lead outside the frame the pump received. */
static void mp_join_name(DWORD id, char* out, size_t cap)
{
    const char* ta = ta_main();
    IDirectPlay2A* dp = NULL;
    union { DPNAME name; unsigned char bytes[256]; } got;
    DWORD bytes = sizeof got;
    size_t n = 0;
    if (ta) memcpy(&dp, ta + 0x4D9, sizeof dp);
    if (dp && IDirectPlay2_GetPlayerName(dp, id, &got, &bytes) == DP_OK && bytes <= sizeof got) {
        const char* at = got.name.lpszShortNameA;
        const char* end = (const char*)got.bytes + bytes;
        if (at >= (const char*)got.bytes + sizeof got.name && at < end)
            while (n + 1 < cap && at + n < end && at[n] >= 0x20 && at[n] < 0x7F) { out[n] = at[n]; n++; }
    }
    out[n] = 0;
    if (!n) snprintf(out, cap, "A player");
}

/* Call-entered at 0x454315 inside the pump, so on the thread that pumps and under s_mp_rx_lock. The engine reaches it on the host alone: the
   host's row is one this peer controls (0x456030 at 0x454289; the host row is the first with PlayerInfo +0x97 bit 0, 0x454240 [INFERRED: bit 0
   is the host's]) and the game has not begun (0x4542C6) [INFERRED]. It stands for the engine's size test and for the first of its two version
   tests, the WORD +0x11 at 0x45435B: 1 takes the joiner on to the second (0x454362, the WORD +0x13); 0 refuses it through the engine's refusal
   0x45431B, whose 0x453010(id, 8) sends the joiner back to Select Game. Every player of a network game runs Impure at this build's play
   revision: the rules it plays (the share module's, the recorder's channel, the unit stream) assume it (research/notes/modules/mods.md
   *The gate*).

   THE READ is one the engine makes itself: stock's test at 0x45435B reads the same two bytes through edi, which 0x4542B2 loads from the
   same message's +0x10, for a size of 21, and the size admitted here is over MP_DATA_BASE. Nothing is read that stock does not read. */
static int __cdecl mp_join_admit(const DPMSG_CREATEPLAYERORGROUP* m)
{
    char name[32];
    const unsigned char* data = m->lpData;
    unsigned revision = 0;
    MODGATE_REFUSAL why;
    if (data && m->dwDataSize > MP_DATA_BASE && m->dwDataSize <= MP_DATA_BASE + MP_DATA_TAIL_MAX) {
        revision = data[MP_PLAY_REVISION_AT] | (unsigned)data[MP_PLAY_REVISION_AT + 1] << 8;
        if (revision == MP_PLAY_REVISION) return 1;
        why = revision < MP_PLAY_REVISION ? MODGATE_OLDER : MODGATE_NEWER;
    } else {
        why = m->dwDataSize == MP_DATA_BASE ? MODGATE_OLDER : MODGATE_NOT_IMPURE;
    }
    mp_join_name(m->dpId, name, sizeof name);
    if (why == MODGATE_NOT_IMPURE)
        tagpu_logf("recmp: refused %s: %lu bytes of player data, not Impure's", name, (unsigned long)m->dwDataSize);
    else if (m->dwDataSize == MP_DATA_BASE)
        tagpu_logf("recmp: refused %s: %lu bytes of player data, an older Impure's (no fingerprint)", name, (unsigned long)m->dwDataSize);
    else
        tagpu_logf("recmp: refused %s: play revision %u, this build's is %u: %s Impure", name, revision, MP_PLAY_REVISION,
                   why == MODGATE_OLDER ? "an older" : "a newer");
    tagpu_modgate_refused(name, why);
    return 0;
}

/* 1 while every player this process makes carries the play revision and its host takes no joiner without it: the sites are in and the lever
   is off, both settled at attach. What only a peer of this revision reads right is sent under it alone (tagpu_patches.c, unit_stream). */
int tagpu_rec_mp_revision_held(void)
{
    return s_mp_sites && !s_mp_as_stock;
}

static int mp_public_key(IDirectPlay2A* dp, DWORD origin, RecMpPublic* public)
{
    unsigned char data[MP_DATA_BASE + MP_DATA_TAIL_MAX];
    DWORD bytes = sizeof data;
    return IDirectPlay2_GetPlayerData(dp, origin, data, &bytes, DPGET_REMOTE) == DP_OK &&
           bytes >= MP_DATA_BASE &&
           tagpu_recmp_public_read(data + RECMP_PRIMARY_BYTES, sizeof *public, public);
}

/* GAME THREAD. A seat's fingerprint, off the record DirectPlay keeps for its native ID. 0 when it carries none: a player with no Impure, or an older one. */
int tagpu_rec_player_print(unsigned native, MODPRINT* out)
{
    const char* ta = ta_main();
    unsigned char data[MP_DATA_BASE + MP_DATA_TAIL_MAX];
    DWORD bytes = sizeof data;
    IDirectPlay2A* dp = NULL;
    if (ta) memcpy(&dp, ta + 0x4D9, sizeof dp);
    return dp && IDirectPlay2_GetPlayerData(dp, native, data, &bytes, DPGET_REMOTE) == DP_OK &&
           bytes > MP_DATA_BASE && bytes <= sizeof data && tagpu_modprint_tail_read(data + MP_DATA_BASE, bytes - MP_DATA_BASE, out);
}

/* DISASSEMBLED: only the in-match GUI callback calls 0x463E50 at 0x493FAF.
   Scope one identity over formatting, every native target send and local echo.
   Its stack copy restores the outer identity if a callback nests. Only the
   owning game thread can enter this scope or read its mutable context. */
static int __stdcall mp_chat_gui_send(const char* player, const char* text,
                                      unsigned flags, const char* caption)
{
    typedef int (__stdcall *SendFn)(const char*,const char*,unsigned,const char*);
    if (GetCurrentThreadId()!=g_ddraw.gui_thread_id)
        return ((SendFn)(size_t)0x463E50)(player,text,flags,caption);
    MpChatContext previous=s_mp_chat;
    char* ta=ta_main();
    size_t offset=ta ? (size_t)player-(size_t)(ta+OFF_PLAYERS) : (size_t)-1;
    unsigned state=0;
    GUID match;
    int result;
    if (ta) memcpy(&state,ta+0x391F1,sizeof state);
    s_mp_chat.active=0;
    s_mp_chat.text_seen=0;
    memset(&s_mp_chat.text,0,sizeof s_mp_chat.text);
    /* The copied start survives loading reset until the first B2 claim.
       The game thread owns this GUI scope; loaders use only the copied inbox. */
    if (ta && (state==5 || state==6) &&
        tagpu_recmp_chat_inbox_match(s_mp_chat_inbox,&match) &&
        game_mode(ta)==3 && ((unsigned char)ta[OFF_NETWORK]&1) &&
        offset%PL_STRIDE==0 && offset/PL_STRIDE<REC_PLAYERS &&
        *(const unsigned*)player && (unsigned char)player[0x73]==1) {
        if (s_mp_chat_serial==UINT64_MAX) {
            tagpu_recmp_chat_inbox_fail(s_mp_chat_inbox);
            if (s_mp_channel) tagpu_recmp_abort(s_mp_channel,HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW));
            tagpu_logf("recmp: text identity exhausted: incomplete contributions");
        } else {
            s_mp_chat.active=1;
            memcpy(&s_mp_chat.origin,player+4,4);
            memcpy(&s_mp_chat.tick,ta+OFF_GAMETIME,4);
            s_mp_chat.event=++s_mp_chat_serial;
            s_mp_chat.match=match;
            s_mp_chat.text.phase=RECMP_TEXT_SOURCE;
            s_mp_chat.text.mode=(unsigned char)ta[0x2BF0];
            s_mp_chat.text.origin=s_mp_chat.text.recipient=s_mp_chat.origin;
            s_mp_chat.text.source_tick=s_mp_chat.tick;
            s_mp_chat.text.display=flags;
            s_mp_chat.text.event=s_mp_chat.event;
        }
    }
    result=((SendFn)(size_t)0x463E50)(player,text,flags,caption);
    /* The formatter returns after its unconditional local sink call at
       0x463ED4. Target calls and exact packet bytes are now copied facts. */
    if (s_mp_chat.active && s_mp_chat.text_seen &&
        !tagpu_recmp_chat_inbox_source(s_mp_chat_inbox,&s_mp_chat.match,
                                       s_mp_chat.tick,&s_mp_chat.text))
        tagpu_recmp_chat_inbox_fail(s_mp_chat_inbox);
    s_mp_chat=previous;
    return result;
}

/* 0x453360 constructs exactly 65 bytes before any target call. Its two target
   sites and its generic site remain the engine's audience/filter logic. The
   queue copies the enlarged packet before returning (0x462919..0x46292C). */
static int mp_chat_wire(RecMpChatWire* wire, DWORD origin, const void* message, unsigned bytes)
{
    if (GetCurrentThreadId()!=g_ddraw.gui_thread_id || !s_mp_chat.active) return 0;
    if (origin==s_mp_chat.origin &&
        tagpu_recmp_chat_wire_make(wire,&s_mp_chat.match,s_mp_chat.event,s_mp_chat.tick,message,bytes))
        return 1;
    tagpu_recmp_chat_inbox_fail(s_mp_chat_inbox);
    if (s_mp_channel) tagpu_recmp_abort(s_mp_channel,E_INVALIDARG);
    tagpu_logf("recmp: text sender/packet disagrees with GUI identity: incomplete contributions");
    return 0;
}

static int __stdcall mp_chat_send_all(DWORD origin, const void* message, unsigned bytes)
{
    typedef int (__stdcall *SendFn)(DWORD,const void*,unsigned);
    RecMpChatWire wire;
    if (mp_chat_wire(&wire,origin,message,bytes)) { message=&wire; bytes=sizeof wire; }
    return ((SendFn)(size_t)0x451DF0)(origin,message,bytes);
}

static int __stdcall mp_chat_send_one(DWORD origin, DWORD destination,
                                      const void* message, unsigned bytes)
{
    typedef int (__stdcall *SendFn)(DWORD,DWORD,const void*,unsigned);
    RecMpChatWire wire;
    if (mp_chat_wire(&wire,origin,message,bytes)) {
        unsigned i;
        message=&wire; bytes=sizeof wire;
        for (i=0;i<RECMP_ACTORS;i++) {
            if (s_mp_chat.text.target[i]==destination) break;
            if (!s_mp_chat.text.target[i]) { s_mp_chat.text.target[i]=destination; break; }
        }
        if (!destination || i==RECMP_ACTORS) {
            s_mp_text_failed=1;
            tagpu_recmp_chat_inbox_fail(s_mp_chat_inbox);
        }
    }
    return ((SendFn)(size_t)0x451BC0)(origin,destination,message,bytes);
}

static int __stdcall mp_chat_send_line(const char* line)
{
    typedef int (__stdcall *SendFn)(const char*);
    unsigned char stock[RECMP_CHAT_STOCK_BYTES];
    if (GetCurrentThreadId()==g_ddraw.gui_thread_id && s_mp_chat.active) {
        unsigned i;
        memset(stock,0,sizeof stock);
        stock[0]=5;
        for (i=0;i<sizeof stock-1 && line[i];i++) stock[i+1]=(unsigned char)line[i];
        if (s_mp_chat.text_seen) {
            s_mp_text_failed=1;
            tagpu_recmp_chat_inbox_fail(s_mp_chat_inbox);
        }
        memcpy(s_mp_chat.text.stock,stock,sizeof stock); s_mp_chat.text_seen=1;
        tagpu_logf("recmp: text source origin %u event %llu tick %u CRC %08X",
                   s_mp_chat.origin,(unsigned long long)s_mp_chat.event,s_mp_chat.tick,
                   (unsigned)Crc32_ComputeBuf(0,stock,sizeof stock));
    }
    return ((SendFn)(size_t)0x453360)(line);
}

/* Whether a received 0x2B line enters the recording: the metadata checks and the inbox, which
   copies what it records before the caller moves the stock packet over the envelope. */
static int mp_chat_record(void* frame, unsigned char* message, unsigned bytes)
{
    const char* sender=*(const char* const*)((const char*)frame-0x24);
    const char* destination=*(const char* const*)((const char*)frame-0x14);
    char* ta=ta_main();
    RecMpChatWire wire;
    size_t source_offset, target_offset;
    DWORD from, to, source_id, target_id;
    unsigned tick, state;
    if (!ta || game_mode(ta)!=3 || !((unsigned char)ta[OFF_NETWORK]&1)) return 0;
    memcpy(&state,ta+0x391F1,sizeof state);
    if (state!=5 && state!=6) return 0;
    source_offset=(size_t)sender-(size_t)(ta+OFF_PLAYERS);
    target_offset=(size_t)destination-(size_t)(ta+OFF_PLAYERS);
    if (source_offset%PL_STRIDE || source_offset/PL_STRIDE>=REC_PLAYERS ||
        target_offset%PL_STRIDE || target_offset/PL_STRIDE>=REC_PLAYERS) return 0;
    memcpy(&from,ta+0x4C9,4); memcpy(&to,ta+0x4CD,4);
    memcpy(&source_id,sender+4,4); memcpy(&target_id,destination+4,4);
    if (!from || from!=source_id || to!=target_id ||
        *((const unsigned char*)frame+0x14)!=source_offset/PL_STRIDE || !*(const unsigned*)sender ||
        (unsigned char)sender[0x73]!=3 || !*(const unsigned*)destination ||
        (unsigned char)destination[0x73]!=1 ||
        !tagpu_recmp_chat_inbox_receive(s_mp_chat_inbox,from,to,message,bytes,
            (const volatile unsigned*)(ta+OFF_GAMETIME),&wire,&tick)) return 0;
    tagpu_logf("recmp: text received origin %u event %llu source %u tick %u recipient %u CRC %08X",
               from,(unsigned long long)wire.event,wire.tick,tick,to,
               (unsigned)Crc32_ComputeBuf(0,wire.stock,sizeof wire.stock));
    return 1;
}

/* The new 0x2B case has the dispatcher's original frame and its private receive allocation.
   SHOWING A LINE NEVER DEPENDS ON RECORDING IT: every well-formed envelope moves its embedded
   stock packet to the front of that allocation and enters stock's 0x05 case unchanged, which
   checks its own destination (0x45522E..0x455250) and is admitted by the same state mask as the
   stock code (mask 7). Only entering the recording depends on the sender's identity, the level's
   state and the match (mp_chat_record), so a line refused there -- a sender row the engine has
   cleared at the game's end, an inbox that has closed -- is shown as the stock game shows it and
   is not recorded. A malformed envelope is dropped (0x455F50). */
static int __cdecl mp_chat_receive(void* frame)
{
    unsigned char* message=((unsigned char**)frame)[4];
    unsigned bytes=tagpu_wire_received(message);
    RecMpChatWire envelope;
    if (bytes!=sizeof envelope) return 0;
    memcpy(&envelope,message,sizeof envelope);
    if (envelope.code!=RECMP_CHAT_CODE || envelope.version!=RECMP_CHAT_WIRE_VERSION ||
        envelope.bytes!=sizeof envelope || envelope.stock[0]!=5) return 0;
    if (!mp_chat_record(frame,message,bytes))
        tagpu_logf("recmp: text event %llu shown and not recorded",
                   (unsigned long long)envelope.event);
    memcpy(message,envelope.stock,sizeof envelope.stock);
    return 1;
}

static void mp_init(void)
{
    static const unsigned char pump_entry[5]={0xA1,0xE8,0x1D,0x51,0x00};
    static const unsigned char pump_receive[5]={0xE8,0x47,0xF7,0xFF,0xFF};
    static const unsigned char split_variable[11]={0x6A,0x10,0x8D,0x4C,0x24,0x18,0xE8,0x9C,0x24,0xFB,0xFF};
    static const unsigned char split_fixed[8]={0x66,0x8B,0x04,0x85,0xD8,0x2A,0x51,0x00};
    static const unsigned char launch[] = {
        0xC6,0x44,0x24,0x07,0x08,0x8B,0x40,0x04,0x8D,0x54,0x24,0x07,
        0x6A,0x01,0x52,0x50,0xE8,0xC6,0xB0,0xFB,0xFF
    };
    static const unsigned char received[] = { 0xA1,0xE8,0x1D,0x51,0x00 };
    static const unsigned char length[] = { 0x89,0x35,0xF8,0x2A,0x51,0x00 };
    static const unsigned char created[] = {
        0x6A,0x00,0x66,0x89,0x44,0x24,0x2F,0x8B,0x0E,0x6A,0x15,0x52,
        0x8B,0x54,0x24,0x44,0x8D,0x44,0x24,0x14,0x6A,0x00,0x50,0x52,
        0x56,0xFF,0x51,0x18,0x33,0xC9
    };
    static const unsigned char data_size[] = { 0x83,0x7D,0x14,0x15,0x74,0x40 };
    /* cmp word [edi+0x11],0; jne 0x4543DD; cmp word [edi+0x13],0x50; jne 0x4543DD: the admit stub stands for the first and resumes at the second */
    static const unsigned char data_version[] = { 0x66,0x83,0x7F,0x11,0x00,0x75,0x7B,0x66,0x83,0x7F,0x13,0x50,0x75,0x74 };
    static const struct { unsigned va; unsigned char stock[5]; } chat_call[] = {
        { 0x493FAF, {0xE8,0x9C,0xFE,0xFC,0xFF} },
        { 0x463E9F, {0xE8,0xBC,0xF4,0xFE,0xFF} },
        { 0x4534B6, {0xE8,0x35,0xE9,0xFF,0xFF} },
        { 0x4533F9, {0xE8,0xC2,0xE7,0xFF,0xFF} },
        { 0x45348B, {0xE8,0x30,0xE7,0xFF,0xFF} }
    };
    struct { unsigned va, n; unsigned char now[6]; DWORD protection; } site[] = {
        { 0x496D25, 5 }, { 0x4553BE, 5 }, { 0x4520BE, 6 },
        { 0x4CA762, 5 }, { 0x454315, 6 }, { 0x493FAF,5 }, { 0x463E9F,5 },
        { 0x4534B6,5 }, { 0x4533F9,5 }, { 0x45348B,5 }, { 0x456028,4 },
        { 0x453D40,5 }, { 0x453D94,5 }
    };
    unsigned char *observe = NULL, *sized = NULL, *create = NULL, *accept = NULL, *chat = NULL, *p;
    unsigned char *pump=NULL, *receive=NULL, *tail;
    const unsigned sites = sizeof site / sizeof site[0];
    unsigned i, writable = 0, value, locked=0;
    if (memcmp((const void*)(size_t)0x496D15, launch, sizeof launch) ||
        memcmp((const void*)(size_t)0x4553BE, received, sizeof received) ||
        *(const unsigned*)(size_t)0x455F9C != 0x4553BE ||
        memcmp((const void*)(size_t)0x4520BE, length, sizeof length) ||
        memcmp((const void*)(size_t)0x4CA749, created, sizeof created) ||
        memcmp((const void*)(size_t)0x454315, data_size, sizeof data_size) ||
        memcmp((const void*)(size_t)0x45435B, data_version, sizeof data_version) ||
        *(const unsigned*)(size_t)0x456028!=0x455F50 ||
        tagpu_detour_landed(0x453D40,NULL,NULL) ||
        memcmp((const void*)0x453D40,pump_entry,sizeof pump_entry) ||
        memcmp((const void*)0x453D94,pump_receive,sizeof pump_receive) ||
        memcmp((const void*)0x463919,split_variable,sizeof split_variable) ||
        memcmp((const void*)0x463931,split_fixed,sizeof split_fixed)) goto refused;
    for (i=0;i<sizeof chat_call/sizeof chat_call[0];i++)
        if (memcmp((const void*)(size_t)chat_call[i].va,chat_call[i].stock,5)) goto refused;
    observe = tagpu_detour_stub();
    sized = tagpu_detour_stub();
    create = tagpu_detour_stub();
    accept = tagpu_detour_stub();
    chat = tagpu_detour_stub();
    pump = tagpu_detour_stub();
    receive = tagpu_detour_stub();
    if (!observe || !sized || !create || !accept || !chat || !pump || !receive) goto refused;
    s_mp_rx_tls=TlsAlloc();
    if (s_mp_rx_tls==TLS_OUT_OF_INDEXES) goto refused;
    s_mp_chat_inbox=tagpu_recmp_chat_inbox_begin();
    if (!s_mp_chat_inbox) goto refused;
    if (!InitializeCriticalSectionAndSpinCount(&s_mp_rx_lock,0)) goto refused;
    locked=1;
    p=pump;
    *p++=0x83; *p++=0xEC; *p++=sizeof(MpReceiveFrame);
    *p++=0x9C; *p++=0x60;
    *p++=0x8D; *p++=0x44; *p++=0x24; *p++=0x24;
    *p++=0x50; *p++=0xE8; tagpu_detour_rel(p,(unsigned)(size_t)mp_receive_enter); p+=4;
    *p++=0x83; *p++=0xC4; *p++=4;
    *p++=0x85; *p++=0xC0; *p++=0x61;
    *p++=0x0F; *p++=0x84; tail=p; p+=4;
    *p++=0x9D;
    *p++=0xE8; unsigned char* original=p; p+=4;
    *p++=0x9C; *p++=0x60;
    *p++=0x8D; *p++=0x44; *p++=0x24; *p++=0x24;
    *p++=0x50; *p++=0xE8; tagpu_detour_rel(p,(unsigned)(size_t)mp_receive_leave); p+=4;
    *p++=0x83; *p++=0xC4; *p++=4; *p++=0x61; *p++=0x9D;
    *p++=0x8D; *p++=0x64; *p++=0x24; *p++=sizeof(MpReceiveFrame); *p++=0xC3;
    tagpu_detour_rel(tail,(unsigned)(size_t)p);
    *p++=0x9D; *p++=0x83; *p++=0xC4; *p++=sizeof(MpReceiveFrame);
    *p++=0x33; *p++=0xC0; *p++=0xC3;
    tagpu_detour_rel(original,(unsigned)(size_t)p);
    memcpy(p,pump_entry,sizeof pump_entry); p+=sizeof pump_entry;
    *p++=0xE9; tagpu_detour_rel(p,0x453D45);
    p=receive;
    *p++=0x9C; *p++=0x60;
    *p++=0x8D; *p++=0x44; *p++=0x24; *p++=0x24;
    *p++=0x50; *p++=0xE8; tagpu_detour_rel(p,(unsigned)(size_t)mp_receive_packet); p+=4;
    *p++=0x83; *p++=0xC4; *p++=4;
    *p++=0x89; *p++=0x44; *p++=0x24; *p++=0x1C;
    *p++=0x61; *p++=0x9D; *p++=0xC3;
    p = observe;
    *p++ = 0x9C; *p++ = 0x60;                  /* flags and all registers */
    *p++ = 0x8D; *p++ = 0x44; *p++ = 0x24; *p++ = 0x24;
    *p++ = 0x50; *p++ = 0xE8;
    tagpu_detour_rel(p, (unsigned)(size_t)mp_start_receive); p += 4;
    *p++ = 0x83; *p++ = 0xC4; *p++ = 0x04;
    *p++ = 0x61; *p++ = 0x9D;
    memcpy(p, received, sizeof received); p += sizeof received;
    *p++ = 0xE9; tagpu_detour_rel(p, 0x4553C3);
    p = sized;
    *p++ = 0xC7; *p++ = 0x05;
    value = 0x512AF8; memcpy(p, &value, 4); p += 4;
    value = sizeof(RecMpStart); memcpy(p, &value, 4); p += 4;
    /* DISASSEMBLED: the initializer leaves code 0x2B's length/callback zero
       and its dispatch slot points to the loop. All three splitter walks use
       this length table. Mask 7 preserves stock text's state admission; the
       identified handler bounds itself to loading/play states 5/6. */
    { const unsigned entries[][2] = {
        {0x512B84,sizeof(RecMpChatWire)}, {0x512ACC,0x44FD40}, {0x512C6C,7}
      };
      for (i=0;i<sizeof entries/sizeof entries[0];i++) {
          *p++=0xC7; *p++=0x05;
          memcpy(p,&entries[i][0],4); p+=4;
          memcpy(p,&entries[i][1],4); p+=4;
      }
    }
    *p++ = 0xE9; tagpu_detour_rel(p, 0x4520C4);
    p = create;
    *p++ = 0xE8; tagpu_detour_rel(p, (unsigned)(size_t)mp_create_player); p += 4;
    *p++ = 0x33; *p++ = 0xC9;                 /* original HRESULT-to-BOOL scratch */
    *p++ = 0xE9; tagpu_detour_rel(p, 0x4CA767);
    /* ebp is the message (0x45429F); both targets set their own flags, so the stock compare's are not carried */
    p = accept;
    *p++ = 0x9C; *p++ = 0x60; *p++ = 0x55;
    *p++ = 0xE8; tagpu_detour_rel(p, (unsigned)(size_t)mp_join_admit); p += 4;
    *p++ = 0x83; *p++ = 0xC4; *p++ = 0x04;
    *p++ = 0x85; *p++ = 0xC0; *p++ = 0x61;
    *p++ = 0x74; *p++ = 0x06;
    *p++ = 0x9D; *p++ = 0xE9; tagpu_detour_rel(p, 0x454362); p += 4;
    *p++ = 0x9D; *p++ = 0xE9; tagpu_detour_rel(p, 0x45431B);
    p=chat;
    *p++=0x9C; *p++=0x60;
    *p++=0x8D; *p++=0x44; *p++=0x24; *p++=0x24;
    *p++=0x50; *p++=0xE8;
    tagpu_detour_rel(p,(unsigned)(size_t)mp_chat_receive); p+=4;
    *p++=0x83; *p++=0xC4; *p++=0x04;
    *p++=0x85; *p++=0xC0; *p++=0x61;
    *p++=0x74; *p++=0x06;
    *p++=0x9D; *p++=0xE9; tagpu_detour_rel(p,0x45522E); p+=4;
    *p++=0x9D; *p++=0xE9; tagpu_detour_rel(p,0x455F50);
    for (i = 0; i < sites; i++) {
        unsigned target = i == 0 ? (unsigned)(size_t)mp_start_send :
                          i == 1 ? (unsigned)(size_t)observe :
                          i == 2 ? (unsigned)(size_t)sized :
                          i == 3 ? (unsigned)(size_t)create :
                          i == 4 ? (unsigned)(size_t)accept :
                          i == 5 ? (unsigned)(size_t)mp_chat_gui_send :
                          i == 6 ? (unsigned)(size_t)mp_chat_send_line :
                          i == 7 ? (unsigned)(size_t)mp_chat_send_all :
                          i == 8 || i == 9 ? (unsigned)(size_t)mp_chat_send_one :
                          i == 10 ? (unsigned)(size_t)chat :
                          i == 11 ? (unsigned)(size_t)pump : (unsigned)(size_t)receive;
        if (i==10) { memcpy(site[i].now,&target,4); continue; }
        site[i].now[0] = i == 0 || (i>=5 && i!=11) ? 0xE8 : 0xE9;
        value = target - (site[i].va + 5);
        memcpy(site[i].now + 1, &value, 4);
        site[i].now[5] = 0x90;
    }
    /* Attach precedes engine startup. Acquire every page before changing any
       instruction, so a protection/allocation failure leaves the stock protocol. */
    for (i = 0; i < sites; i++) {
        if (!VirtualProtect((void*)(size_t)site[i].va, site[i].n, PAGE_EXECUTE_READWRITE,
                             &site[i].protection)) goto refused;
        writable++;
    }
    for (i = 0; i < sites; i++)
        memcpy((void*)(size_t)site[i].va, site[i].now, site[i].n);
    FlushInstructionCache(GetCurrentProcess(), NULL, 0);
    for (i = 0; i < sites; i++) {
        DWORD ignored;
        VirtualProtect((void*)(size_t)site[i].va, site[i].n, site[i].protection, &ignored);
    }
    s_mp_as_stock = GetFileAttributesA("tagpu_modprint_stock.on") != INVALID_FILE_ATTRIBUTES;
    s_mp_sites = 1;
    tagpu_modgate_install();
    tagpu_logf("recmp: ARMED %u-byte fresh start and %u-byte native player identity",
               (unsigned)sizeof(RecMpStart), (unsigned)(MP_DATA_BASE + MODPRINT_TAIL));
    tagpu_logf("recmp: ARMED %u-byte identified in-match text; native audience and display case",
               (unsigned)sizeof(RecMpChatWire));
    tagpu_logf("recmp: ARMED owned primary receive frames and serialized dispatch");
    return;
refused:
    for (i = 0; i < writable; i++) {
        DWORD ignored;
        VirtualProtect((void*)(size_t)site[i].va, site[i].n, site[i].protection, &ignored);
    }
    tagpu_detour_stub_free(observe);
    tagpu_detour_stub_free(sized);
    tagpu_detour_stub_free(create);
    tagpu_detour_stub_free(accept);
    tagpu_detour_stub_free(chat);
    tagpu_detour_stub_free(pump);
    tagpu_detour_stub_free(receive);
    if (locked) DeleteCriticalSection(&s_mp_rx_lock);
    tagpu_recmp_chat_inbox_end(s_mp_chat_inbox); s_mp_chat_inbox=NULL;
    if (s_mp_rx_tls!=TLS_OUT_OF_INDEXES) TlsFree(s_mp_rx_tls);
    s_mp_rx_tls=TLS_OUT_OF_INDEXES;
    tagpu_logf("recmp: start/player-data/text sites differ or cannot be patched: no contributions");
}

static void mp_explored_end(void)
{
    tagpu_recmp_explored_end(s_mp_explored); s_mp_explored=NULL;
    if (s_mp_explored_image) HeapFree(GetProcessHeap(),0,s_mp_explored_image);
    s_mp_explored_image=NULL; s_mp_explored_map=NULL;
    s_mp_explored_w=s_mp_explored_h=s_mp_explored_cells=s_mp_explored_bytes=0;
}

static void mp_pov_end(void)
{
    tagpu_recmp_pov_end(s_mp_pov); s_mp_pov=NULL;
    s_mp_advanced=s_mp_pov_failed=s_mp_clicks_odd=0;
    s_mp_marks_seen=s_mp_marks_bad=s_mp_marks_tick=s_mp_marks_sent=0;
    memset(s_mp_pov_seen,0,sizeof s_mp_pov_seen);
}

static int mp_explored_begin(const Level* L, const RecMpRoster* roster)
{
    unsigned w=*(const unsigned*)(L->ta+OFF_GRID_W), h=*(const unsigned*)(L->ta+OFF_GRID_H);
    unsigned cells=tagpu_recmp_explored_cells(w,h);
    const unsigned char* map=*(const unsigned char* const*)(L->ta+OFF_MAPPED);
    if (!cells || !map) return 0;
    s_mp_explored=tagpu_recmp_explored_begin(roster,w,h);
    s_mp_explored_bytes=(cells+7)/8;
    s_mp_explored_image=HeapAlloc(GetProcessHeap(),0,s_mp_explored_bytes);
    if (!s_mp_explored || !s_mp_explored_image) { mp_explored_end(); return 0; }
    s_mp_explored_w=w; s_mp_explored_h=h; s_mp_explored_cells=cells; s_mp_explored_map=map;
    return 1;
}

static void mp_explored_log(unsigned origin, unsigned tick, const char* where)
{
    RecMpExploreState state;
    if (tagpu_recmp_explored_get(s_mp_explored,origin,&state,s_mp_explored_image,s_mp_explored_bytes))
        tagpu_logf("recmp: %s explored map ID %u, source tick %u seq %u applied tick %u, "
                   "%u cells / %u bytes, lostype %u crc %08X",where,origin,state.source_tick,
                   state.sequence,tick,state.cells,state.bytes,state.lostype,
                   (unsigned)Crc32_ComputeBuf(0,s_mp_explored_image,state.bytes));
}

typedef struct { unsigned tick; } MpExploreEmit;
static int mp_explored_emit(void* ctx, unsigned origin, const void* body, unsigned bytes)
{
    MpExploreEmit* e=ctx;
    RecMpHeader header;
    RecMpExploreState state;
    int known=tagpu_recmp_explored_get(s_mp_explored,origin,&state,NULL,0);
    if (!tagpu_recmp_send_from(s_mp_channel,origin,RECMP_EXPLORED,e->tick,body,bytes,&header) ||
        !tagpu_recmp_explored_put(s_mp_explored,s_mp_seats,&header,body,bytes,e->tick)) return 0;
    if (!known) mp_explored_log(origin,e->tick,"local");
    return 1;
}

static int mp_explored_capture(const Level* L, unsigned tick)
{
    MpExploreEmit emit={tick};
    unsigned short lostype;
    if (*(const unsigned char* const*)(L->ta+OFF_MAPPED)!=s_mp_explored_map ||
        *(const unsigned*)(L->ta+OFF_GRID_W)!=s_mp_explored_w ||
        *(const unsigned*)(L->ta+OFF_GRID_H)!=s_mp_explored_h) return 0;
    memcpy(&lostype,L->ta+OFF_LOSTYPE,sizeof lostype);
    /* LoadMap owns exactly cells*2 bytes, with no 32-bit wrap, and only level
       teardown frees this frozen pointer. B2 and teardown share the game thread.
       Each bounded u16 contributes only this local controller's player bit. */
    for (unsigned seat=0;seat<REC_PLAYERS;seat++) {
        const char* player=L->ta+OFF_PLAYERS+seat*PL_STRIDE;
        unsigned controller=(unsigned char)player[PL_CONTROLLER], origin;
        if (controller!=1 && controller!=2) continue;
        memcpy(&origin,player+4,sizeof origin);
        memset(s_mp_explored_image,0,s_mp_explored_bytes);
        for (unsigned cell=0;cell<s_mp_explored_cells;cell++) {
            unsigned short word;
            memcpy(&word,s_mp_explored_map+(size_t)cell*2,sizeof word);
            s_mp_explored_image[cell>>3]|=((word>>seat)&1u)<<(cell&7);
        }
        if (!tagpu_recmp_explored_encode(s_mp_explored,origin,s_mp_explored_image,
                                          s_mp_explored_bytes,lostype,mp_explored_emit,&emit)) return 0;
    }
    return 1;
}

/* This peer stops applying remote contributions for the rest of the game: its own
   recording ends incomplete, and only that. Aborting the channel instead would also end
   this peer's sends, seals and receipts, on which every other recorder's completeness
   rests. MEASURED 2026-10-06, five peers: at the game's end each joiner's engine clears
   every other remote player's row (active 0, ID 0xFFFFFFFF, controller 0; the removal
   0x452CC0 [INFERRED]) while those players still contribute, so their next player image
   is refused here (mp_apply) on every joiner. */
static void mp_relinquish(unsigned tick)
{
    tagpu_logf("recmp: tick %u: this peer stops applying contributions; its own continue, its "
               "recording ends incomplete", tick);
    s_mp_consuming = 0;
    tagpu_recmp_relinquish(s_mp_channel);
    mp_record_end(0);
}

/* A remote packet this peer cannot apply, named; the caller relinquishes consumption. */
static int mp_refuse(const RecMpHeader* h, unsigned tick, const char* why)
{
    tagpu_logf("recmp: tick %u: cannot apply ID %u kind %u seq %u source tick %u: %s", tick,
               h->origin, h->kind, h->sequence, h->tick, why);
    return 0;
}

int tagpu_rec_mp_economy(unsigned native, TAGPU_REC_ECON* out)
{
    static const unsigned STORED[2] = { 0x98, 0x8C }, STORAGE[2] = { 0xA8, 0xA4 }, INCOME[2] = { 0x9C, 0x90 },
                          SPENDING[2] = { 0xA0, 0x94 }, SHARE_LEVEL[2] = { 0xE4, 0xE8 }, SHARE_BIT[2] = { 2, 4 };
    RecMpPlayerState st;
    const unsigned char* im = (const unsigned char*)st.image;
    unsigned k;
    if (!s_mp_players || !s_mp_consuming || !tagpu_recmp_source_live(s_mp_channel, native) ||
        !tagpu_recmp_players_get(s_mp_players, native, &st)) return 0;
    for (k = 0; k < 2; k++) {
        memcpy(&out->stored[k], im + STORED[k], 4);
        memcpy(&out->storage[k], im + STORAGE[k], 4);
        memcpy(&out->in[k], im + INCOME[k], 4);
        memcpy(&out->out[k], im + SPENDING[k], 4);
        memcpy(&out->level[k], im + SHARE_LEVEL[k], 4);
        out->share[k] = (im[REC_INFO_AT + 0x97] & SHARE_BIT[k]) != 0;
    }
    return 1;
}

unsigned tagpu_rec_mp_heard(unsigned native)
{
    unsigned i;
    if (!s_mp_units || !s_mp_consuming || !tagpu_recmp_source_live(s_mp_channel, native)) return 0;
    for (i = 0; i < s_mp_roster.count && i < RECMP_ACTORS; i++)
        if (s_mp_roster.actor[i].origin == native) return s_mp_heard[i];
    return 0;
}

int tagpu_rec_mp_built(unsigned native, unsigned slot, float* left)
{
    RecMpUnitState st;
    if (!s_mp_units || !s_mp_consuming || !tagpu_recmp_units_get(s_mp_units, s_mp_seats, slot, &st) ||
        st.origin != native) return 0;
    *left = 0.0f;
    if (st.live) memcpy(left, (const unsigned char*)st.image + 0x104, sizeof *left);
    return 1;
}

/* A RECMP_MARK body to the drawing board, as its seat's: a seat the roster gives this packet's
   origin. A body that is not one is dropped and counted, never refused: the board is display
   state, and refusing would end every other kind's consumption with it. */
static void mp_mark_apply(const RecMpPacket* packet, unsigned tick)
{
    static unsigned char body[RECMP_BODY_MAX];
    RecMpRoster source;
    uint8_t map[RECMP_ACTORS + 1];
    unsigned bytes = packet->h.bytes - (unsigned)sizeof packet->h, seat = TAGPU_BW_SEATS, i = 0, n = 0;
    /* THE SENDER'S NUMBERING. A body names its seat and its markers' owners as its sender numbers
       the players (each peer is its own record 0); the seat must be one the sender's own roster
       gives this origin, and the channel's seat map from that roster to this peer's renumbers it */
    if (tagpu_boardwire_check(packet->body, bytes, &seat) &&
        tagpu_recmp_seats_get(s_mp_seats, packet->h.origin, &source, NULL) &&
        tagpu_recmp_seat_map(&source, &s_mp_roster, map)) {
        for (i = 0; i < source.count; i++)
            if (source.actor[i].origin == packet->h.origin && source.actor[i].seat == seat) break;
        if (i < source.count) n = tagpu_boardwire_reseat(packet->body, bytes, map, body, sizeof body);
    }
    if (!n || !tagpu_board_apply(body, n)) {
        if (!n) tagpu_board_refused();
        if (!s_mp_marks_bad++)
            tagpu_logf("recmp: tick %u: a drawing-board body from ID %u seq %u is not one of its "
                       "seats' (the first; the level's count is in the board's line)", tick,
                       packet->h.origin, packet->h.sequence);
        return;
    }
    if (!s_mp_marks_seen++)
        tagpu_logf("recmp: remote marks ID %u seat %u source tick %u seq %u applied tick %u, %u bytes",
                   packet->h.origin, seat, packet->h.tick, packet->h.sequence, tick, bytes);
}

/* Everything the channel delivered by this capture point, applied in delivery order:
   1 when the queue is empty, 0 when a packet is refused or consumption has ended, -1
   when the channel failed. */
static int mp_apply(const Level* L, unsigned tick)
{
    RecMpPacket packet;
    unsigned i;
    int taken;
    while ((taken = tagpu_recmp_take_at(s_mp_channel, &packet, tick)) > 0) {
        RecMpPlayerState before, state;
        /* a source's stream is in order: a packet of tick T says every packet of T - 1 is taken, and
           a seal, published after its tick's last packet, says that of its own */
        const unsigned whole = packet.h.kind == RECMP_SEAL ? packet.h.tick : packet.h.tick - 1;
        for (i = 0; packet.h.tick && i < s_mp_roster.count && i < RECMP_ACTORS; i++)
            if (s_mp_roster.actor[i].origin == packet.h.origin && whole > s_mp_heard[i])
                s_mp_heard[i] = whole;
        if (packet.h.kind == RECMP_SEAL) {
            if (!tagpu_recmp_orders_idle(s_mp_orders, packet.h.origin) ||
                !tagpu_recmp_explored_idle(s_mp_explored,packet.h.origin) ||
                !tagpu_recmp_pov_idle(s_mp_pov,packet.h.origin))
                return mp_refuse(&packet.h,tick,"a seal closes a partial order, explored-map or "
                                 "selection transaction");
            continue;
        }
        if (packet.h.kind == RECMP_SEATS) {
            if (!tagpu_recmp_seats_put(s_mp_seats,&packet.h,packet.body,packet.h.bytes-sizeof packet.h))
                return mp_refuse(&packet.h,tick,"its source roster differs from this peer's");
            tagpu_logf("recmp: remote source roster ID %u seq %u, %u actors, applied tick %u, crc %08X",
                       packet.h.origin,packet.h.sequence,s_mp_roster.count,tick,
                       (unsigned)Crc32_ComputeBuf(0,packet.body,packet.h.bytes-sizeof packet.h));
            continue;
        }
        if (packet.h.kind == RECMP_EXPLORED) {
            RecMpExploreState state;
            int known=tagpu_recmp_explored_get(s_mp_explored,packet.h.origin,&state,NULL,0);
            if (!tagpu_recmp_explored_put(s_mp_explored,s_mp_seats,&packet.h,packet.body,
                                          packet.h.bytes-sizeof packet.h,tick))
                return mp_refuse(&packet.h,tick,"the explored-map cache refuses it");
            if (!known) mp_explored_log(packet.h.origin,tick,"remote");
            continue;
        }
        if (packet.h.kind == RECMP_POV || packet.h.kind == RECMP_CLICK ||
            packet.h.kind == RECMP_SELECT) {
            if (!tagpu_recmp_pov_put(s_mp_pov,s_mp_seats,&packet.h,packet.body,
                                     packet.h.bytes-sizeof packet.h,tick))
                return mp_refuse(&packet.h,tick,"the perspective cache refuses it");
            mp_pov_log(&packet.h,tick,"remote");
            continue;
        }
        if (packet.h.kind == RECMP_MARK) {
            mp_mark_apply(&packet, tick);
            continue;
        }
        if (packet.h.kind == RECMP_TEXT) {
            if (!tagpu_recmp_text_put(s_mp_text,s_mp_seats,&packet.h,packet.body,
                                      packet.h.bytes-sizeof packet.h,tick))
                return mp_refuse(&packet.h,tick,"the text cache refuses it");
            tagpu_logf("recmp: remote text batch ID %u source tick %u seq %u applied tick %u, %u bytes CRC %08X",
                       packet.h.origin,packet.h.tick,packet.h.sequence,tick,
                       packet.h.bytes-(unsigned)sizeof packet.h,
                       (unsigned)Crc32_ComputeBuf(0,packet.body,packet.h.bytes-sizeof packet.h));
            continue;
        }
        if (packet.h.kind == RECMP_UNITS) {
            if (!tagpu_recmp_units_put(s_mp_units,s_mp_seats,&packet.h,packet.body,
                                       packet.h.bytes-sizeof packet.h,tick))
                return mp_refuse(&packet.h,tick,"the unit cache refuses it");
            mp_units_log(&packet,tick,"remote");
            continue;
        }
        if (packet.h.kind == RECMP_ROOTS) {
            if (!tagpu_recmp_roots_put(s_mp_roots,s_mp_seats,&packet.h,packet.body,
                                       packet.h.bytes-sizeof packet.h,tick))
                return mp_refuse(&packet.h,tick,"the root cache refuses it");
            mp_roots_log(&packet,tick,"remote");
            continue;
        }
        if (packet.h.kind == RECMP_NAMED) {
            if (!tagpu_recmp_named_put(s_mp_named,s_mp_seats,&packet.h,packet.body,
                                       packet.h.bytes-sizeof packet.h,tick))
                return mp_refuse(&packet.h,tick,"the named-start cache refuses it");
            continue;
        }
        if (packet.h.kind == RECMP_ORDERS) {
            if (!tagpu_recmp_seats_get(s_mp_seats,packet.h.origin,NULL,NULL))
                return mp_refuse(&packet.h,tick,"orders precede the source's roster");
            if (!mp_orders_receive(L, &packet, tick))
                return mp_refuse(&packet.h,tick,"the order cache refuses it");
            continue;
        }
        if (packet.h.kind != RECMP_PLAYER) return mp_refuse(&packet.h,tick,"no recorder applies its kind");
        for (i = 0; i < s_mp_roster.count; i++) if (s_mp_roster.actor[i].origin == packet.h.origin) break;
        if (i == s_mp_roster.count) return mp_refuse(&packet.h,tick,"its origin is not in the roster");
        {
            unsigned seat = s_mp_roster.actor[i].seat, origin;
            unsigned mapped[REC_PLAYER_DWORDS];
            const char* player = L->ta + OFF_PLAYERS + seat * PL_STRIDE;
            int valid = tagpu_recmp_players_get(s_mp_players, packet.h.origin, &before);
            memcpy(&origin, player + 4, sizeof origin);
            if (origin != packet.h.origin || (unsigned char)player[PL_CONTROLLER] != 3) {
                tagpu_logf("recmp: seat %u holds ID %u controller %u", seat, origin,
                           (unsigned char)player[PL_CONTROLLER]);
                return mp_refuse(&packet.h,tick,"its seat no longer holds that remote player");
            }
            if (!tagpu_recmp_seats_get(s_mp_seats,origin,NULL,NULL))
                return mp_refuse(&packet.h,tick,"a player image precedes the source's roster");
            if (!tagpu_recmp_players_put(s_mp_players, &packet.h, packet.body,
                                         packet.h.bytes-sizeof packet.h, tick) ||
                !tagpu_recmp_players_get(s_mp_players,origin,&state) ||
                !tagpu_recmp_seats_image(s_mp_seats,origin,&state.stream,state.image,sizeof state.image,
                                         mapped,sizeof mapped))
                return mp_refuse(&packet.h,tick,"the player cache refuses it");
            if (!valid) {
                tagpu_logf("recmp: remote player image ID %u -> seat %u owner controller %u, "
                           "source tick %u seq %u, applied tick %u, %u image bytes crc %08X", origin,
                           seat, state.controller, state.source_tick, state.sequence, tick,
                           REC_PLAYER_IMAGE, (unsigned)Crc32_ComputeBuf(0,state.image,sizeof state.image));
                tagpu_logf("recmp: mapped player ID %u self %u -> %u, image crc %08X", origin,
                           ((const unsigned char*)state.image)[0x146],
                           ((const unsigned char*)mapped)[0x146],
                           (unsigned)Crc32_ComputeBuf(0,mapped,sizeof mapped));
            }
        }
    }
    if (taken == -2) {
        tagpu_logf("recmp: tick %u: the receive queue filled before this peer applied it", tick);
        return 0;
    }
    return taken < 0 ? -1 : 1;
}

static void mp_capture(const Level* L, unsigned tick)
{
    unsigned i;
    RecMpStats stats;
    const char* why;
    if (!s_mp_tried) {
        union { DPSESSIONDESC2 desc; unsigned char bytes[4096]; } session;
        IDirectPlay2A* dp;
        RecMpConfig config = {0};
        RecMpRoster roster = { .version=1, .slots=L->nslots };
        unsigned short each;
        DWORD bytes = sizeof session, origin, host = 0;
        unsigned seat = (unsigned char)L->ta[OFF_CONTROLLED];
        GUID zero = { 0 };
        GUID match = {0};
        unsigned ready = tagpu_recmp_chat_inbox_claim(s_mp_chat_inbox,&match,&host);
        s_mp_tried = 1;
        memset(&session, 0, sizeof session);
        memcpy(&dp, L->ta + 0x4D9, sizeof dp);
        if (!s_mp_sites || seat >= REC_PLAYERS || !dp) return;
        if (!ready) { tagpu_logf("recmp: no current engine-start match ID: no contributions"); return; }
        memcpy(&origin, L->ta + OFF_PLAYERS + seat * PL_STRIDE + 4, sizeof origin);
        if (IDirectPlay2_GetSessionDesc(dp, session.bytes, &bytes) != DP_OK ||
            bytes > sizeof session || bytes < sizeof session.desc ||
            session.desc.dwSize != sizeof session.desc ||
            !memcmp(&session.desc.guidInstance, &zero, sizeof zero) ||
            (session.desc.dwFlags & DPSESSION_NOMESSAGEID)) {
            tagpu_logf("recmp: no bounded session descriptor: no contributions");
            return;
        }
        config.net.match = match;
        config.net.host = host == origin;
        config.origin = origin;
        config.signer = tagpu_recmp_key();
        memcpy(&each, L->ta + OFF_EACH, sizeof each);
        roster.each = each;
        for (i = 0; i < REC_PLAYERS; i++) {
            const char* player = L->ta + OFF_PLAYERS + i * PL_STRIDE;
            unsigned active, ctl = (unsigned char)player[PL_CONTROLLER];
            DWORD native;
            DPCAPS caps = {0};
            RecMpPublic public;
            memcpy(&active, player, sizeof active);
            if (!active || ctl < 1 || ctl > 4) continue;
            memcpy(&native, player + 4, sizeof native);
            caps.dwSize = sizeof caps;
            if (!mp_public_key(dp, native, &public) ||
                IDirectPlay2_GetPlayerCaps(dp, native, &caps, 0) != DP_OK ||
                !!(caps.dwFlags & DPPLAYERCAPS_LOCAL) != (ctl == 1 || ctl == 2)) {
                tagpu_logf("recmp: primary-owned identity missing for native ID %u: no contributions", native);
                return;
            }
            config.actor[config.count].origin = native;
            config.actor[config.count].local = ctl == 1 || ctl == 2;
            config.actor[config.count++].public = public;
            {
                unsigned first = id_in(*(const char* const*)(player + 0x67), L->begin,
                                       REC_UNIT_BYTES, L->nslots);
                unsigned last = id_in(*(const char* const*)(player + 0x6B), L->begin,
                                      REC_UNIT_BYTES, L->nslots);
                if (first == REC_ID_BAD || last == REC_ID_BAD || first <= 1 || last <= 1) {
                    tagpu_logf("recmp: unbounded unit block for native ID %u: no contributions", native);
                    return;
                }
                roster.actor[roster.count++] = (RecMpSeat){native, i, first-1, last-1};
            }
            tagpu_logf("recmp: primary-owned key ID %u seat %u controller %u", native, i, ctl);
        }
        if (!tagpu_recmp_roster_valid(&roster)) {
            tagpu_logf("recmp: primary seat/unit blocks disagree with %u slots, each %u: no contributions",
                       roster.slots, roster.each);
            return;
        }
        bytes = sizeof config.net.address;
        if (!host || IDirectPlay2_GetPlayerAddress(dp, host, config.net.address, &bytes) != DP_OK ||
            !bytes || bytes > sizeof config.net.address) {
            tagpu_logf("recmp: no bounded primary host address: no contributions");
            return;
        }
        config.net.address_bytes = bytes;
        s_mp_players = tagpu_recmp_players_begin(&roster);
        s_mp_seats = tagpu_recmp_seats_begin(&roster);
        s_mp_units = tagpu_recmp_units_begin(&roster);
        memset(s_mp_heard, 0, sizeof s_mp_heard);
        s_mp_named = tagpu_recmp_named_begin(&roster);
        s_mp_roots = tagpu_recmp_roots_begin(&roster);
        s_mp_roots_queue = tagpu_recmp_roots_queue_begin();
        s_mp_text = tagpu_recmp_text_begin(&roster);
        s_mp_text_queue = tagpu_recmp_text_queue_begin();
        s_mp_orders = tagpu_recmp_orders_begin(L->nslots);
        s_mp_pov = tagpu_recmp_pov_begin(&roster, REC_POV_ZOOM_MIN);
        if (!mp_explored_begin(L,&roster) || !s_mp_players || !s_mp_seats || !s_mp_units || !s_mp_orders ||
            !s_mp_named || !s_mp_roots || !s_mp_roots_queue || !s_mp_text || !s_mp_text_queue ||
            !s_mp_pov) {
            tagpu_recmp_players_end(s_mp_players); s_mp_players = NULL;
            tagpu_recmp_seats_end(s_mp_seats); s_mp_seats = NULL;
            tagpu_recmp_units_end(s_mp_units); s_mp_units = NULL;
            mp_explored_end();
            mp_pov_end();
            mp_roots_end();
            tagpu_recmp_orders_end(s_mp_orders); s_mp_orders = NULL;
            tagpu_logf("recmp: no bounded player/order cache: no contributions");
            return;
        }
        s_mp_roster = roster;
        s_mp_channel = tagpu_recmp_begin(&config);
        if (!s_mp_channel) {
            tagpu_recmp_players_end(s_mp_players); s_mp_players = NULL;
            tagpu_recmp_seats_end(s_mp_seats); s_mp_seats = NULL;
            tagpu_recmp_units_end(s_mp_units); s_mp_units = NULL;
            mp_explored_end();
            mp_pov_end();
            mp_roots_end();
            tagpu_recmp_orders_end(s_mp_orders); s_mp_orders = NULL;
            tagpu_logf("recmp: contribution worker could not start%s",
                       tagpu_recmp_worker_running() ?
                       ": the previous match's worker has not ended" : "");
            return;
        }
        tagpu_logf("recmp: contributions begin at tick %u, transport ID %u", tick, origin);
        s_mp_consuming = 1;
        s_mp_logtick = tick;
        s_mp_level = *L;
        s_mp_active_match = match;
        s_mp_local = origin;
        s_mp_tick = tick;
        s_mp_roots_failed = 0;
        s_mp_tid = GetCurrentThreadId();
        /* Journal attachment precedes every publication and game consumption.
           The worker never touches the journal or the file producer pointer. */
        mp_record_begin(L,(int)tick,&config);
    }
    if (!s_mp_channel) return;
    if (!tagpu_recmp_chat_inbox_drain(s_mp_chat_inbox,&s_mp_active_match,s_mp_local,
                                      &s_mp_roster,s_mp_text_queue)) {
        why = "the copied chat inbox did not drain into the text queue";
        goto incomplete;
    }
    /* The pump at 0x4954C8 can start roots at T before B2. Post-B2 roots
       from T-1 must be sent before advance seals that source tick. */
    if (s_mp_roots_failed || s_mp_text_failed || s_mp_pov_failed || !mp_events_flush(s_mp_tick)) {
        why = "a root, text or click publication was refused";
        goto incomplete;
    }
    if (!tagpu_recmp_advance(s_mp_channel, tick) || !mp_events_flush(tick)) {
        why = "the source clock did not advance";
        goto incomplete;
    }
    s_mp_tick = tick;
    s_mp_advanced = 1;
    for (i = 0; i < REC_PLAYERS; i++) {
        const char* player = L->ta + OFF_PLAYERS + i * PL_STRIDE;
        unsigned img[REC_PLAYER_DWORDS], origin;
        unsigned char body[sizeof(RecMpPlayerDelta)+REC_PLAYER_IMAGE];
        RecMpHeader header;
        int bytes;
        unsigned ctl = (unsigned char)player[PL_CONTROLLER];
        if (ctl != 1 && ctl != 2) continue;
        memcpy(&origin, player + 4, sizeof origin);
        if (!tagpu_recmp_seats_get(s_mp_seats,origin,NULL,NULL)) {
            if (!tagpu_recmp_send_from(s_mp_channel,origin,RECMP_SEATS,tick,&s_mp_roster,
                                       sizeof s_mp_roster,&header) ||
                !tagpu_recmp_seats_put(s_mp_seats,&header,&s_mp_roster,sizeof s_mp_roster)) {
                why = "the local source roster was not published";
                goto incomplete;
            }
            tagpu_logf("recmp: local source roster ID %u seq %u, %u actors, crc %08X", origin,
                       header.sequence,s_mp_roster.count,
                       (unsigned)Crc32_ComputeBuf(0,&s_mp_roster,sizeof s_mp_roster));
        }
        player_image(L, i, img);
        {
            GUID stream;
            unsigned mapped[REC_PLAYER_DWORDS];
            if (!tagpu_recmp_seats_get(s_mp_seats,origin,NULL,&stream) ||
                !tagpu_recmp_seats_image(s_mp_seats,origin,&stream,img,sizeof img,mapped,sizeof mapped)) {
                why = "a local player image does not map through its seats";
                goto incomplete;
            }
        }
        bytes = tagpu_recmp_players_delta(s_mp_players, origin, ctl, img, body, sizeof body);
        if (bytes < 0) {
            why = "a local player image delta was refused";
            goto incomplete;
        }
        if (!bytes) continue;
        /* The accepted source envelope is the baseline's publication point.
           An unsent delta cannot suppress a later capture of those bytes. */
        if (!tagpu_recmp_send_from(s_mp_channel, origin, RECMP_PLAYER, tick, body, bytes, &header) ||
            !tagpu_recmp_players_put(s_mp_players, &header, body, bytes, tick)) {
            why = "a local player image was not published";
            goto incomplete;
        }
        if (((const RecMpPlayerDelta*)body)->full)
            tagpu_logf("recmp: local player image ID %u seat %u controller %u, source tick %u seq %u, "
                       "%u image bytes crc %08X", origin, i, ctl, tick, header.sequence,
                       REC_PLAYER_IMAGE, (unsigned)Crc32_ComputeBuf(0,img,sizeof img));
    }
    if (s_mp_consuming) {
        int applied = mp_apply(L, tick);
        if (applied < 0) { why = "the channel failed"; goto incomplete; }
        if (!applied) mp_relinquish(tick);
    }
    why = !mp_units_capture(L, tick) ? "the local unit capture was refused" :
          !mp_orders_capture(L, tick) ? "the local order capture was refused" :
          !mp_explored_capture(L, tick) ? "the local explored-map capture was refused" :
          !mp_pov_capture(L, tick) ? "the local perspective capture was refused" : NULL;
    if (why) goto incomplete;
    if (tick - s_mp_logtick >= 150) {
        tagpu_recmp_stats(s_mp_channel, &stats);
        tagpu_logf("recmp: tick=%u sent=%u bytes=%u received=%u queued=%u lost=%u failed=%08X "
                   "bound=%u/%u private=%u pending=%u completed=%u/%uB seals=%u final=%u", tick,
                   stats.sent, stats.bytes, stats.received, stats.queued, stats.lost, (unsigned)stats.failed,
                   stats.bound, stats.expected, stats.player, stats.pending, stats.completed, stats.completed_bytes,
                   stats.seals, stats.ended);
        s_mp_logtick = tick;
    }
    return;
incomplete:
    tagpu_recmp_stats(s_mp_channel, &stats);
    tagpu_logf("recmp: contribution refused at tick %u: %s (channel %08X): contributions end "
               "incomplete", tick, why, (unsigned)stats.failed);
    s_mp_consuming = 0;
    mp_roots_end();
    tagpu_recmp_abort(s_mp_channel, E_ABORT);
    tagpu_recmp_end(s_mp_channel);
    mp_record_end(1);
    s_mp_channel = NULL;
    tagpu_recmp_players_end(s_mp_players); s_mp_players = NULL;
    tagpu_recmp_seats_end(s_mp_seats); s_mp_seats = NULL;
    tagpu_recmp_units_end(s_mp_units); s_mp_units = NULL;
    mp_explored_end();
    mp_pov_end();
    tagpu_recmp_orders_end(s_mp_orders); s_mp_orders = NULL;
}

/* a row's ID: one more than its index, so NULL's ID is 0 (tagpu_recfmt.h) */
static unsigned id_in(const char* p, const char* base, unsigned stride, unsigned n)
{
    size_t off;
    if (!base || p < base) return REC_ID_BAD;
    off = (size_t)(p - base);
    if (off % stride || off / stride >= n) return REC_ID_BAD;
    return (unsigned)(off / stride) + 1;
}

/* The ID of `p` in the table the exclusion file names; never a dereference. */
static unsigned id_of(const Level* L, unsigned table, const char* p)
{
    unsigned id;
    int w;
    if (!p) return REC_ID_NULL;
    switch (table) {
    case RL_T_UNIT:   id = id_in(p, L->begin, REC_UNIT_BYTES, L->nslots); break;
    case RL_T_TYPE:   id = id_in(p, L->defs, UD_STRIDE, L->ndefs); break;
    case RL_T_PLAYER: id = id_in(p, L->ta + OFF_PLAYERS, PL_STRIDE, PL_ALL); break;
    case RL_T_WEAPON:
        w = tagpu_limits_weapon_index(p);
        id = w < 0 ? REC_ID_BAD : (unsigned)w + 1;
        break;
    case RL_T_BUCKET:
        /* one past the last bucket included: stock forms it for a footprint 0 wide at the east
           edge (the engine map, *The sort bucket is taken from the position*) */
        if (p == L->offmap) return REC_ID_OFFMAP;
        id = id_in(p, L->buckets, BUCKET_STRIDE, L->nbuckets + 1);
        break;
    case RL_T_PROJ:
        /* a record of the pool, which the allocation 0x499A30 sizes to TAGPU_LIM_PROJ records
           (tagpu_limits.h: the raise is installed whole or the process ends) */
        id = id_in(p, L->proj, REC_PROJ_BYTES, TAGPU_LIM_PROJ);
        break;
    case RL_T_OWNED:
        /* the one id row read through its pointer: an order node's own object, live while the
           node holds it (the head of this file); its class code by its vtable, the restore's
           table 0x43A918 */
        switch (*(const unsigned*)p) {
        case 0x4FD3B8u: id = 2; break;
        case 0x4FD3F8u: id = 3; break;
        case 0x4FD328u: id = 4; break;
        case 0x4FD358u: id = 5; break;
        case 0x4FD388u: id = 6; break;
        default:        id = REC_ID_BAD; break;
        }
        break;
    default:          id = REC_ID_BAD; break;
    }
    if (id == REC_ID_BAD) s_bad++;
    return id;
}

static unsigned id_of_sim(const Level* L, unsigned simid, const char* p)
{
    if (!p) return REC_ID_NULL;
    switch (simid) {
    case SIM_ID_UNIT_SLOT: return id_of(L, RL_T_UNIT, p);
    case SIM_ID_UNIT_TYPE: return id_of(L, RL_T_TYPE, p);
    case SIM_ID_PLAYER:    return id_of(L, RL_T_PLAYER, p);
    case SIM_ID_WEAPON:    return id_of(L, RL_T_WEAPON, p);
    default:               s_bad++; return REC_ID_BAD;
    }
}

static void bad_log(const char* what, unsigned off, const void* p)
{
    if (s_badlog >= 8) return;
    s_badlog++;
    tagpu_logf("recorder: %s +0x%X holds %p, outside its table", what, off, p);
}

/* ---- images --------------------------------------------------------------------------------- */

/* An image from a record's bytes as read, `raw`: its values, and each id row's ID in place of
   the pointer there. */
static void image(const Level* L, const unsigned char* raw, unsigned dwords, const unsigned* mask,
                  unsigned kind, unsigned* img)
{
    static const char* const what[IMG_KINDS] = { "a unit's", "a player's", "an order node's",
                                                 "a projectile's" };
    unsigned i;
    const char* p;
    memcpy(img, raw, (size_t)dwords * 4);
    for (i = 0; i < dwords; i++) img[i] &= mask[i];
    for (i = 0; i < s_nids[kind]; i++) {
        unsigned id;
        memcpy(&p, raw + s_ids[kind][i].off, sizeof p);
        id = id_of(L, s_ids[kind][i].table, p);
        if (id == REC_ID_BAD) bad_log(what[kind], s_ids[kind][i].off, p);
        memcpy((unsigned char*)img + s_ids[kind][i].off, &id, 4);
    }
}

static const unsigned char s_zero[SPAN_MAX];   /* a row of zeros, the widest a table may have */

/* A unit's bytes as its image takes them: its record, then its mover's 0x2F bytes, or zeros when
   it has none (the head of this file says why the read is sound). */
static void unit_raw(const Level* L, unsigned slot, unsigned char* raw)
{
    const unsigned char* rec = (const unsigned char*)L->begin + (size_t)slot * REC_UNIT_BYTES;
    const unsigned char* mv = *(const unsigned char* const*)(rec + U_MOVER);
    memcpy(raw, rec, REC_UNIT_BYTES);
    memset(raw + REC_MOVER_AT, 0, REC_UNIT_IMAGE - REC_MOVER_AT);
    if (mv) memcpy(raw + REC_MOVER_AT, mv, REC_MOVER_BYTES);
}

/* the mover row's dword says whether the tail is a mover's */
static void unit_image_raw(const Level* L, const unsigned char* raw, unsigned* img)
{
    image(L, raw, REC_UNIT_DWORDS, s_umask, IMG_UNIT, img);
    if (*(const unsigned*)(raw + U_MOVER)) img[U_MOVER / 4] = 1;
}

static void unit_image(const Level* L, unsigned slot, unsigned* img)
{
    unsigned char raw[REC_UNIT_IMAGE];
    unit_raw(L, slot, raw);
    unit_image_raw(L, raw, img);
}

/* A player's image: its record, the pad byte, then its PlayerInfo's 0xB9 bytes; the info row's
   dword holds 1 when the record has one. */
static void player_image(const Level* L, unsigned i, unsigned* img)
{
    unsigned char raw[REC_PLAYER_IMAGE];
    const unsigned char* rec = (const unsigned char*)L->ta + OFF_PLAYERS + (size_t)i * PL_STRIDE;
    const unsigned char* info = *(const unsigned char* const*)(rec + PL_INFO);
    unsigned one = 1;
    memset(raw, 0, sizeof raw);
    memcpy(raw, rec, REC_PLAYER_BYTES);
    if (info) memcpy(raw + REC_INFO_AT, info, REC_INFO_BYTES);
    image(L, raw, REC_PLAYER_DWORDS, s_pmask, IMG_PLAYER, img);
    if (info) memcpy((unsigned char*)img + PL_INFO, &one, 4);
}

static int unit_live(const Level* L, unsigned slot)
{
    unsigned st;
    memcpy(&st, L->begin + (size_t)slot * REC_UNIT_BYTES + U_STATE, 4);
    return (st & U_ALIVE) != 0;
}

/* A declared table: where its rows are and how many bytes of them are live now, by its own
   declaration -- a static array's rows, a live prefix clamped to them, a heap table's count. */
static const unsigned char* table_rows(const SimDesc* d, unsigned* bytes)
{
    const unsigned char* base = (d->flags & SIMD_HEAP) ? *(unsigned char* const*)d->addr
                                                       : (const unsigned char*)d->addr;
    unsigned rows = d->nrows;
    if (d->rows) rows = !d->nrows ? *d->rows : (*d->rows < d->nrows ? *d->rows : d->nrows);
    *bytes = base ? rows * d->stride : 0;
    return base;
}

/* One row's image: its values, the IDs of the addresses its layout names, zero for the rest. Every
   field lies inside the row: the registry's attach walk refuses a declaration with a field past its
   row's end, and only the declarations it accepted reach the recorder. A row of zeros images to
   zeros, its addresses being NULL, whose ID is 0 (tagpu_recfmt.h): row_emit passes such a row
   over without imaging it, and the rotating check images every row it checks. */
static void row_image(const Level* L, const SimDesc* d, const unsigned char* row,
                      unsigned char* img)
{
    const SimField* f;
    memcpy(img, row, d->stride);
    for (f = d->layout; f && f->size; f++) {
        unsigned k, n = f->repeat ? f->repeat : 1;
        for (k = 0; k < n; k++) {
            unsigned char* at = img + f->off + (size_t)k * f->step;
            switch (f->kind) {
            case SIMF_ADDR:
                if (f->id != SIM_ID_NONE && f->size == sizeof(char*)) {
                    const char* p;
                    unsigned id;
                    memcpy(&p, at, sizeof p);
                    id = id_of_sim(L, f->id, p);
                    if (id == REC_ID_BAD) bad_log(d->name, (unsigned)(at - img), p);
                    memcpy(at, &id, 4);
                } else {
                    memset(at, 0, f->size);
                }
                break;
            case SIMF_LOCAL: case SIMF_OWNED: case SIMF_COLUMN:
                memset(at, 0, f->size);
                break;
            default:
                break;
            }
        }
    }
}

/* The tables a recording carries: tagpu_simreg_recorded, the test the replay pairs by too */
static int table_recorded(const SimDesc* d)
{
    return tagpu_simreg_recorded(d);
}

/* 1 when a declaration's layout zeroes every byte of its row, as row_image does, so its image is
   zero whatever the row holds and there is nothing to compare */
static int image_zero(const SimDesc* d)
{
    static unsigned char z[SPAN_MAX];
    const SimField* f;
    unsigned i;
    if (!d->layout || d->stride > SPAN_MAX) return 0;
    memset(z, 0, d->stride);
    for (f = d->layout; f->size; f++) {
        unsigned k, n = f->repeat ? f->repeat : 1;
        if (!(f->kind == SIMF_LOCAL || f->kind == SIMF_OWNED || f->kind == SIMF_COLUMN ||
              (f->kind == SIMF_ADDR && (f->id == SIM_ID_NONE || f->size != sizeof(char*)))))
            continue;
        for (k = 0; k < n; k++) memset(z + f->off + (size_t)k * f->step, 1, f->size);
    }
    for (i = 0; i < d->stride; i++)
        if (!z[i]) return 0;
    return 1;
}

/* the first recorded table whose row is wider than a record carries, or NULL */
static const SimDesc* table_too_wide(void)
{
    unsigned i;
    for (i = 0; i < tagpu_simreg_count(); i++) {
        const SimDesc* d = tagpu_simreg_at(i);
        if (d && table_recorded(d) && d->stride > SPAN_MAX) return d;
    }
    return NULL;
}

/* ---- one recording -------------------------------------------------------------------------- */

typedef struct Table {
    const SimDesc* d;
    unsigned       index;       /* in the registry's list: what the records call it     */
    unsigned       cap, size;   /* bytes of room taken at the start, and of image now   */
    unsigned char* shadow;      /* the image as the ring last carried it                */
    unsigned char* raw;         /* a static table's bytes as last read, when its image is
                                   not its bytes (a layout); else the shadow serves      */
    const unsigned char* base;  /* where its rows were at the last capture              */
    unsigned       limit;       /* a heap table's allocation, from `base` (heap_limit)  */
    PVOID*         pages;       /* a heap table's written pages (GetWriteWatch)         */
    ULONG_PTR      npages;      /* their room                                           */
    int            unwatched;   /* GetWriteWatch refused it: diffed whole each time     */
    int            overcount;   /* its count has said more than its allocation holds    */
    int            zero;        /* its layout zeroes every byte: its image is all zero  */
    unsigned       lhash;       /* tagpu_simreg_layout_hash, for the header             */
} Table;

static int table_grow(Table* tb, unsigned bytes);

typedef struct Feat Feat;          /* *The features* */

/* An order list's image as the ring last carried it: its nodes' images, in order. */
typedef struct OList { unsigned n, cap; unsigned char img[]; } OList;

#define YHOLD_MAX 16    /* the yards a create's Create may open before the create records itself */
typedef struct Rec {
    RecRing*       ring;
    HANDLE         wake;        /* the capture's own duplicates of the ring's events     */
    HANDLE         done;
    int            fin;         /* the slot of s_fin its end hands `done` to            */
    unsigned       signalled;   /* w at the last signal                                 */
    unsigned       w;           /* bytes written, published or not                      */
    unsigned       high;        /* the most bytes the ring has held                     */
    char*          begin;       /* the level it records                                 */
    unsigned       nslots;
    unsigned       mode;
    int            tick;        /* the last GameTime captured                           */
    int            first;       /* the first iteration is still to be captured          */
    Level          L;           /* the level as the last capture read it: the events'   */
    DWORD          tid;         /* the game thread, the capture's                       */
    unsigned char* ushadow;     /* nslots images                                        */
    unsigned char* uraw;        /* nslots records and movers as the last capture read them */
    unsigned char* ulive;       /* nslots flags                                         */
    RecYardStep    ystep;       /* the step's creates and deaths, by THE YARD RULE      */
    struct { unsigned id; unsigned char yb; } yhold[YHOLD_MAX];    /* a create's own yards, +4 each */
    uint32_t*      ycallAt;     /* nslots: the step (its tick) a slot's ycalls counts in */
    unsigned char* ycalls;      /* nslots: THE YARD'S NUMBER, the slot's SET YARD_OPEN calls */
    uint32_t*      scallAt;     /* nslots: the step (its tick) a slot's scalls counts in */
    unsigned char* scalls;      /* nslots: THE STATE'S NUMBER, the slot's SET ACTIVATION and
                                   ARMORED calls */
    unsigned       nyhold;
    unsigned       ydropped;    /* yard events THE YARD RULE kept out of the file       */
    unsigned       unordered;   /* footprint and chain calls a playing cannot put in their
                                   order (THE CONTEST ORDER, tagpu_recfmt.h)               */
    unsigned       afterlink;   /* footprint events keyed past their turn unit's relink     */
    unsigned       pshadow[REC_PLAYERS][REC_PLAYER_DWORDS];
    unsigned char  ctl[REC_PLAYERS];             /* the controllers and the two players */
    unsigned char  view[2];                      /* as the ring last carried them        */
    HANDLE         oheap;       /* the order lists' images: this thread's alone           */
    OList**        olist;       /* nslots * 2, main then sub; NULL is an empty list     */
    unsigned char* oscratch;    /* one list's images as read now                        */
    unsigned       oodd;        /* nodes whose owner or list flag disagrees with the list holding them */
    unsigned       uncredited;  /* nano sprays no query preceded in their handler's call    */
    int            ev_full;     /* an event did not fit: the step's events are incomplete */
    Table*         tab;
    unsigned       ntab;
    unsigned char* rowbuf;      /* one row's image, the widest recorded stride          */
    unsigned       vslot, vplayer, vtab, voff;   /* where the rotating check is         */
    unsigned       iterations;                   /* captured, and their cost in QPC ticks: */
    LONGLONG       cost, cost_max, cost_first;   /* the first images everything             */
    int            max_tick;                     /* the costliest one's GameTime and bytes */
    unsigned       max_bytes;
    unsigned       pages, pages_now, pages_max;  /* heap-table pages written, as GetWriteWatch
                                                    counts them: after the first iteration,
                                                    in this one and in one at most         */
    Feat*          feat;        /* the grid's and the pool's copies (*The features*)      */
    unsigned       gshadow[REC_GLOBALS_DWORDS];  /* the globals image as the ring last carried it */
    const unsigned char* jpool; /* the projectile pool the recording began with (*The globals
                                   and the projectiles*)                                   */
    unsigned char* jraw;        /* its records' bytes as last imaged, TAGPU_LIM_PROJ of them */
    unsigned char* jshadow;     /* their images as the ring last carried them             */
    unsigned       jcount, jhw; /* the count and the written extent the ring last carried  */
    unsigned       vproj;       /* the next record the rotating check images              */
    unsigned       jimages;     /* records the stream carried, whole or as a delta        */
    const unsigned char* mmap;  /* the explored map the recording began with (*The explored
                                   map*), mbytes of it                                     */
    unsigned       mbytes;
    unsigned char* mshadow;     /* its bytes as the ring last carried them                */
    unsigned       mruns;       /* RK_MAPPED_RUNS the stream carried                       */
    unsigned long long mrun_bytes;   /* and the map's bytes in them                        */
    unsigned char  mrunbuf[REC_MAPPED_RUNS];    /* an RK_MAPPED_RUNS as it is built          */
    unsigned short seated;              /* bit i: the header seats record i (RT_PLAYER)          */
    unsigned       cmdr[REC_PLAYERS];   /* the GameTime each seat's last commander died, 0 none  */
    unsigned char  rewind_end[4 + 12 * REC_PLAYERS];
    unsigned       defeat[REC_PLAYERS]; /* the GameTime its live count last reached 0, 0 none:
                                           a seat ends defeated only while it is still 0       */
    unsigned       each;        /* the units a player may have, as the header states it    */
    RecPov         pov[REC_PLAYERS];      /* each seat's last RK_POV (*The perspective*)    */
    unsigned       pov_tick[REC_PLAYERS]; /* ... the GameTime it was sent                   */
    unsigned char  pov_in[REC_PLAYERS];   /* ... and whether there is one                    */
    unsigned short nsel[REC_PLAYERS];     /* each seat's last RK_SELECT                      */
    RecSelEntry    sel[REC_PLAYERS][REC_SEL_MAX];
    RecSelEntry    selnow[REC_SEL_MAX];   /* the walk's, this capture point                  */
    int            sel_refused;           /* the walk's refusal is logged                    */
    unsigned       clicks_odd;  /* clicks not recorded: an Interface Type above 1        */
} Rec;

static void olist_drop(Rec* r, unsigned slot);
static void feat_free(Feat* f);
static Feat* feat_start(const char* ta, RecRing* g);
static int cap_features(Rec* r, const Level* L);
static unsigned fdefs_hash(const char* ta, unsigned n);
static unsigned feat_unobserved(const Rec* r);
static void feat_log(const Rec* r);
static void dump_rec(unsigned kind, const void* pre, unsigned npre, const void* pay, unsigned npay);
static unsigned mapped_bytes(const char* ta);

enum { ST_IDLE, ST_RECORDING, ST_DONE };        /* DONE: the rest of this level is not recorded */
static Rec*     s_rec;
static int      s_state = ST_IDLE;
static int      s_suspended;
static RecFork  s_fork;         /* a fork armed for the next capture point; file NULL for none */

/* THE GAME THREAD'S RECORDING. s_tid is the recording's game thread while s_rec is set, and 0
   otherwise; only that thread writes either. An event hook compares s_tid with its own thread
   before it touches s_rec, so a call on another thread never reads the recording -- it counts
   itself in s_offthread and records nothing. */
static volatile DWORD s_tid;
static volatile LONG  s_offthread;               /* this recording's refused calls          */
/* 1 while a skirmish is recorded: the five fire functions then build their 0x0D (*The events*) */
static volatile unsigned char s_rec_fired;

/* ---- the ring ------------------------------------------------------------------------------- */

static unsigned ring_used(const Rec* r)
{
    return r->w - (unsigned)InterlockedCompareExchange(&r->ring->rpub, 0, 0);
}

/* Room for a record of `body` bytes at the write position, an RK_PAD first when it would cross
   the ring's end; returns where its header goes, or NULL when it would eat into the reserve. */
static unsigned char* ring_take(Rec* r, unsigned body)
{
    unsigned size = (4 + body + 3) & ~3u, pos = r->w & (REC_RING_BYTES - 1), pad = 0;
    if (pos + size > REC_RING_BYTES) pad = REC_RING_BYTES - pos;
    if (ring_used(r) + pad + size + REC_RING_RESERVE > REC_RING_BYTES) return NULL;
    if (pad) {
        RecHdr h = { RK_PAD, 0 };
        memcpy(r->ring->buf + pos, &h, 4);
        r->w += pad;
        pos = 0;
    }
    return r->ring->buf + pos;
}

static void ring_commit(Rec* r, unsigned char* at, unsigned kind, unsigned body)
{
    RecHdr h;
    unsigned used;
    h.kind = (uint16_t)kind;
    h.len = (uint16_t)body;
    memcpy(at, &h, 4);
    r->w += (4 + body + 3) & ~3u;
    used = ring_used(r);
    if (used > r->high) r->high = used;
}

/* a record of a fixed prefix and a payload; 0 when it does not fit */
static int ring_put(Rec* r, unsigned kind, const void* pre, unsigned npre, const void* pay,
                    unsigned npay)
{
    unsigned char* at = ring_take(r, npre + npay);
    if (!at) return 0;
    if (npre) memcpy(at + 4, pre, npre);
    if (npay) memcpy(at + 4 + npre, pay, npay);
    ring_commit(r, at, kind, npre + npay);
    return 1;
}

/* Publishes what the capture has written; signals the writer when REC_WAKE_BYTES have gone out
   since the last signal (tagpu_recorder.h, *Waking the writer*), or when `now`. */
static void ring_publish(Rec* r, int now)
{
    InterlockedExchange(&r->ring->wpub, (LONG)r->w);
    if (now || r->w - r->signalled >= REC_WAKE_BYTES) {
        SetEvent(r->wake);
        r->signalled = r->w;
    }
}

/* ---- the header ----------------------------------------------------------------------------- */

typedef struct Tlv { unsigned char* b; unsigned n, cap; int full; } Tlv;

/* An entry of `n` bytes, its tag, length and padding written: the body to fill in, or NULL when
   the header has no room for it (the header is then full) */
static unsigned char* tlv_room(Tlv* t, unsigned tag, unsigned n)
{
    unsigned size = (4 + n + 3) & ~3u;
    unsigned short h[2];
    unsigned char* body;
    if (t->full || n > 0xFFFF || size > t->cap - t->n) { t->full = 1; return NULL; }
    h[0] = (unsigned short)tag;
    h[1] = (unsigned short)n;
    memcpy(t->b + t->n, h, 4);
    body = t->b + t->n + 4;
    memset(body, 0, size - 4);
    t->n += size;
    return body;
}

static void tlv(Tlv* t, unsigned tag, const void* p, unsigned n)
{
    unsigned char* body = tlv_room(t, tag, n);
    if (body && n) memcpy(body, p, n);
}

static void tlv_u32(Tlv* t, unsigned tag, unsigned v) { tlv(t, tag, &v, 4); }

static size_t bounded_len(const char* s, size_t cap)
{
    size_t n = 0;
    while (n < cap && s[n]) n++;
    return n;
}

/* The map's stem, from GameingState's TNT path: "Maps\Two Continents.TNT" -> "Two Continents".
   The path is a buffer inside the object (its fields run past +0xDBC), read to MAX_PATH bytes. */
static void map_stem(const char* ta, char* out, size_t cap)
{
    const char* gs = *(char* const*)(ta + OFF_GSTATE);
    const char* s = gs + GS_TNT;
    const char* q;
    size_t n = 0;
    if (!gs) { snprintf(out, cap, "map"); return; }
    for (q = s; q < gs + GS_TNT + MAX_PATH && *q; q++)
        if (*q == '\\' || *q == '/' || *q == ':') s = q + 1;
    for (q = s; q < gs + GS_TNT + MAX_PATH && *q && *q != '.' && n + 1 < cap; q++)
        out[n++] = (*q >= 0x20 && *q < 0x7F && !strchr("<>\"|?*", *q)) ? *q : '_';
    out[n] = 0;
    if (!n) snprintf(out, cap, "map");
}

/* FNV-1a over names of at most `len` bytes, `n` of them `stride` apart; a zero byte ends each */
static unsigned names_hash(const char* base, unsigned n, unsigned stride, unsigned len)
{
    unsigned i, h = 2166136261u;
    for (i = 0; i < n; i++) {
        const char* name = base + (size_t)i * stride;
        size_t k, m = bounded_len(name, len);
        for (k = 0; k < m; k++) h = (h ^ (unsigned char)name[k]) * 16777619u;
        h *= 16777619u;
    }
    return h;
}

void tagpu_rec_map_stem(const char* ta, char* out, size_t cap) { map_stem(ta, out, cap); }

void tagpu_rec_defs_print(const char* ta, unsigned* n, unsigned* hash)
{
    const char* defs = *(const char* const*)(ta + OFF_UDEFS);
    *n = *(const unsigned*)(ta + OFF_UCOUNT);
    *hash = defs ? names_hash(defs + UD_NAME, *n, UD_STRIDE, UD_NAMELEN) : 0;
}

void tagpu_rec_weapons_print(unsigned* n, unsigned* hash)
{
    const char* w0 = tagpu_limits_weapon0();
    *n = w0 ? (unsigned)tagpu_limits_weapon_slots() : 0;
    *hash = w0 ? names_hash(w0, *n, WPN_STRIDE, WPN_NAMELEN) : 0;
}

void tagpu_rec_features_print(const char* ta, unsigned* w, unsigned* h, unsigned* ndefs,
                              unsigned* hash)
{
    *w = *(const unsigned*)(ta + 0x14233);
    *h = *(const unsigned*)(ta + 0x14237);
    *ndefs = *(const unsigned*)(ta + 0x14253);
    *hash = fdefs_hash(ta, *ndefs);
}

/* THE MOD. The engine's mounted archives are the list at [0x51FBD0]+0x618 (handles), +0x61C its
   count, each handle's +0x14 the archive's full path in a buffer of 0x104 bytes (OpenHAPIFile
   0x4BDD70). Only InitTAHPIAry 0x41D4C0 mounts, prunes or reallocates the list, from its eleven
   callers on the game thread (the skirmish's Start last, 0x47AF2E); this reads it on the game
   thread too, so the list cannot move under it. BOUND: the engine's count, which the allocation
   always holds (the mount reallocates to count+1, 0x4BE140), capped at ARC_SANE to bound the time;
   a path is read within its buffer. */
#define VERSION_TEXT 0x005031B4u    /* the main menu's version (0x4263B0 puts it into DebugString):
                                       "v3.1", or what a mod's patch wrote there; 7 characters fit */
#define GFX_PP       0x0051FBD0u    /* the graphics globals (0x4B6220 returns it)           */
#define ARC_LIST     0x618
#define ARC_COUNT    0x61C
#define ARC_PATH     0x14
#define ARC_PATHMAX  0x104
#define ARC_SANE     4096u
#define IMPURE_UFO   "impure-patch.ufo"   /* Impure's own archive: not the mod (tagpu_menu.c) */

typedef void (*ArcVisit)(void* ctx, const char* name, unsigned n, unsigned size, const FILETIME* t);

static unsigned fnv(unsigned h, const void* p, unsigned n)
{
    const unsigned char* b = (const unsigned char*)p;
    while (n--) h = (h ^ *b++) * 16777619u;
    return h;
}

/* Each mounted archive in mount order, its name without its folder, size and mtime (0 when the
   file cannot be asked), to `visit` for the first REC_ARCHIVES; the fingerprint of all but
   Impure's own, over their names and sizes: two installs of one mod agree whatever their files'
   times. `*n` the archives the engine holds. */
static unsigned archives_each(ArcVisit visit, void* ctx, unsigned* total)
{
    const char* gfx = *(const char* const*)GFX_PP;
    const char* const* list;
    unsigned count, i, h = 2166136261u;
    *total = 0;
    if (!gfx) return h;
    list = *(const char* const* const*)(gfx + ARC_LIST);
    count = *(const unsigned*)(gfx + ARC_COUNT);
    if (!list) return h;
    *total = count;
    if (count > ARC_SANE) count = ARC_SANE;
    for (i = 0; i < count; i++) {
        const char* path = list[i] ? list[i] + ARC_PATH : NULL;
        const char* name;
        char low[ARC_PATHMAX];
        unsigned n, k, size = 0;
        WIN32_FILE_ATTRIBUTE_DATA fa;
        FILETIME mt = { 0, 0 };
        if (!path) continue;
        n = (unsigned)bounded_len(path, ARC_PATHMAX);
        if (n == ARC_PATHMAX) continue;           /* a buffer the mount left unwritten */
        name = path + n;
        while (name > path && name[-1] != '\\' && name[-1] != '/') name--;
        n = (unsigned)(path + n - name);
        if (GetFileAttributesExA(path, GetFileExInfoStandard, &fa)) {
            size = fa.nFileSizeLow;
            mt = fa.ftLastWriteTime;
        }
        if (visit && i < REC_ARCHIVES) visit(ctx, name, n, size, &mt);
        for (k = 0; k < n; k++)
            low[k] = (char)(name[k] >= 'A' && name[k] <= 'Z' ? name[k] + 32 : name[k]);
        if (n == sizeof IMPURE_UFO - 1 && !memcmp(low, IMPURE_UFO, n)) continue;
        low[n] = 0;
        h = fnv(h, low, n + 1);
        h = fnv(h, &size, 4);
    }
    return h;
}

unsigned tagpu_rec_mod_print(void)
{
    unsigned n;
    return archives_each(NULL, NULL, &n);
}

static void archive_entry(void* ctx, const char* name, unsigned n, unsigned size, const FILETIME* t)
{
    unsigned char b[12 + ARC_PATHMAX];
    memcpy(b, &size, 4);
    memcpy(b + 4, t, 8);
    memcpy(b + 12, name, n);
    tlv((Tlv*)ctx, RT_ARCHIVE, b, 12 + n);
}

/* The local time's offset from UTC at `utc`, in minutes, east positive; 0 when the conversion
   fails. SystemTimeToTzSpecificLocalTime applies the active zone's rules to this instant, so the
   offset is the one in force when the recording starts, daylight saving included. The
   alternative, GetTimeZoneInformation's Bias plus the DaylightBias or StandardBias its return
   value picks, is a second sample of the clock beside `utc`, which a daylight-saving change
   between the two would split, and its TIME_ZONE_ID_UNKNOWN (a zone without daylight saving)
   and TIME_ZONE_ID_INVALID returns would each need their own case. Both sides are whole
   milliseconds (the SYSTEMTIME round trip), so the difference is a whole number of minutes. */
static int utc_offset_minutes(const FILETIME* utc)
{
    SYSTEMTIME u, l;
    FILETIME uf, lf;
    long long d;
    if (!FileTimeToSystemTime(utc, &u) || !SystemTimeToTzSpecificLocalTime(NULL, &u, &l) ||
        !SystemTimeToFileTime(&u, &uf) || !SystemTimeToFileTime(&l, &lf))
        return 0;
    d = (long long)(((unsigned long long)lf.dwHighDateTime << 32 | lf.dwLowDateTime) -
                    ((unsigned long long)uf.dwHighDateTime << 32 | uf.dwLowDateTime));
    return (int)(d / 600000000LL);          /* 100 ns units in a minute */
}

_Static_assert(REC_SIGHTCAP_ABSENT == TAGPU_SIGHTCAP_STOCK,
               "a header without RT_SIGHTCAP stands for the engine's own cap");

/* the header's entries; `fork`, for a fork's, adds RT_TIMELINE after RT_START */
static void header_build(const Level* L, int tick, const char* map, const FILETIME* now,
                         const RecFork* fork, const RecMpFile* mp, Tlv* t)
{
    unsigned i, n;
    unsigned char pl[16 + REC_INFO_BYTES + PL_NAMELEN];
    const char* ta = L->ta;
    const char* set = *(const char* const*)(ta + OFF_SETTINGS);

    tlv_u32(t, RT_FORMAT, REC_FORMAT);
    tlv(t, RT_BUILD, GIT_COMMIT, (unsigned)strlen(GIT_COMMIT));
    tlv_u32(t, RT_MODE, mp ? MODE_NETWORK : MODE_SKIRMISH);
    if (mp) {
        tlv(t, RT_MULTIPLAYER, tagpu_recmp_file_header(mp), sizeof(RecMpRecordHeader));
        tlv(t, RT_MP_SEATS, tagpu_recmp_file_roster(mp), sizeof(RecMpRoster));
    }
    tlv(t, RT_MAP, map, (unsigned)strlen(map));
    tlv_u32(t, RT_START, (unsigned)tick);
    if (fork) {
        unsigned d[3];
        d[0] = fork->id;
        d[1] = fork->parent;
        d[2] = fork->fork_at;
        tlv(t, RT_TIMELINE, d, 12);
    }
    {
        unsigned char w[12];
        int off = utc_offset_minutes(now);
        memcpy(w, now, 8);
        memcpy(w + 8, &off, 4);
        tlv(t, RT_WALLCLOCK, w, 12);
    }
    tlv_u32(t, RT_SLOTS, L->nslots);
    tlv_u32(t, RT_UNITS_EACH, *(const unsigned short*)(ta + OFF_EACH));
    {
        unsigned d[2];
        tagpu_rec_defs_print(ta, &d[0], &d[1]);
        tlv(t, RT_UNITDEFS, d, 8);
    }
    for (i = 0; i < REC_PLAYERS; i++) {
        const char* rec = ta + OFF_PLAYERS + (size_t)i * PL_STRIDE;
        const unsigned char* info = *(const unsigned char* const*)(rec + PL_INFO);
        if (!rec[PL_CONTROLLER]) continue;
        pl[0] = (unsigned char)i;
        pl[1] = (unsigned char)rec[PL_CONTROLLER];
        pl[2] = info ? info[0x95] : 0xFF;
        pl[3] = info ? info[0x96] : 0xFF;
        memcpy(pl + 4, rec + PL_ALLY, 11);
        pl[15] = (unsigned char)tagpu_impai_seat_ai(i);
        if (info) memcpy(pl + 16, info, REC_INFO_BYTES);
        else memset(pl + 16, 0xFF, REC_INFO_BYTES);
        n = (unsigned)bounded_len(rec + PL_NAME, PL_NAMELEN);
        memcpy(pl + 16 + REC_INFO_BYTES, rec + PL_NAME, n);
        tlv(t, RT_PLAYER, pl, 16 + REC_INFO_BYTES + n);
    }
    for (i = 0; i < tagpu_simreg_levers(); i++) {
        int set_, len;
        const char* text;
        const char* file = tagpu_simreg_lever_at(i, &set_, &text, &len);
        unsigned char b[4 + 64 + 256];
        unsigned nf = (unsigned)bounded_len(file, 64), nt = text ? (unsigned)strlen(text) : 0;
        if (nt > 256) nt = 256;
        b[0] = (unsigned char)set_;
        b[1] = (unsigned char)(text != NULL);
        b[2] = (unsigned char)nf;
        b[3] = 0;
        memcpy(b + 4, file, nf);
        if (nt) memcpy(b + 4 + nf, text, nt);
        tlv(t, RT_LEVER, b, 4 + nf + nt);
    }
    tlv(t, RT_LAYOUT, TAGPU_REPLAY_LAYOUT_SHA256, (unsigned)strlen(TAGPU_REPLAY_LAYOUT_SHA256));
    /* the settings are the SKIRMISH screen's: the loader has copied the options out of them
       (0x4973C1..0x497457) and reads the start mode from them (0x49790E) */
    {
        unsigned char o[20];
        unsigned v;
        unsigned short np = *(const unsigned short*)(ta + OFF_NPLAYERS);
        v = *(const unsigned short*)(ta + OFF_LOSTYPE) & 7u;   memcpy(o, &v, 4);
        v = *(const unsigned*)(ta + OFF_CMDRDEATH);            memcpy(o + 4, &v, 4);
        v = *(const unsigned*)(ta + OFF_DIFFICULTY);           memcpy(o + 8, &v, 4);
        v = set ? *(const unsigned*)(set + 0x118) : 0;         memcpy(o + 12, &v, 4);
        memcpy(o + 16, &np, 2);
        o[18] = (unsigned char)ta[OFF_CONTROLLED];
        o[19] = (unsigned char)ta[OFF_VIEWED];
        tlv(t, RT_OPTIONS, o, 20);
    }
    if (set) tlv(t, RT_SETTINGS_MAP, set + 0x11C, (unsigned)bounded_len(set + 0x11C, 64));
    {
        unsigned d[2];
        tagpu_rec_weapons_print(&d[0], &d[1]);
        tlv(t, RT_WEAPONS, d, 8);
    }
    {
        unsigned d[5];
        tagpu_rec_features_print(ta, &d[0], &d[1], &d[3], &d[4]);
        d[2] = TAGPU_LIM_WRECKS;
        tlv(t, RT_FEATURES, d, 20);
    }
    tlv(t, RT_GLOBALS, TAGPU_REPLAY_GLOBALS_SHA256, (unsigned)strlen(TAGPU_REPLAY_GLOBALS_SHA256));
    tlv_u32(t, RT_PROJECTILES, TAGPU_LIM_PROJ);
    {
        const char* v = (const char*)VERSION_TEXT;
        unsigned k = 0;
        while (k < 8 && v[k] >= 0x20 && v[k] < 0x7F) k++;
        if (k && k < 8 && !v[k]) tlv(t, RT_GAME_VERSION, v, k);
    }
    {
        unsigned d[2];
        d[0] = archives_each(archive_entry, t, &d[1]);
        tlv(t, RT_MODPRINT, d, 8);
    }
    if (tagpu_modload_mutators()[0]) tlv(t, RT_MUTATORS, tagpu_modload_mutators(), (unsigned)strlen(tagpu_modload_mutators()));
    /* the cap is a rule of the simulation the stream records: a death past it lights nothing */
    if (tagpu_sightcap() != REC_SIGHTCAP_ABSENT) tlv_u32(t, RT_SIGHTCAP, tagpu_sightcap());
}

/* The TNT's minimap picture as an RB_MINIMAP's payload into `b`: its size, or 0 when the map has
   none or it does not fit a ring record. The frame (main+0x1426B) lives for the whole level: LoadMap
   stores it (0x483900) and only the teardown frees it (0x483DFE). Its plane is uncompressed, w*h
   bytes at [frame+0x10] = frame+0x18, in a block the engine sized w*h+0x18 from the same w and h
   (0x4B8DA0): a plane anywhere else is not that frame's, and is not read. */
#define OFF_MINIMAP  0x1426B
#define OFF_MM_BOX   0x142EB        /* i16 columns, i16 rows: the part [0, 2*c) x [0, 2*r) shown */
static unsigned minimap_build(const char* ta, unsigned char* b)
{
    const unsigned char* g = *(const unsigned char* const*)(ta + OFF_MINIMAP);
    unsigned short w, h, box[2];
    const unsigned char* px;
    if (!g) return 0;
    memcpy(&w, g, 2);
    memcpy(&h, g + 2, 2);
    px = *(const unsigned char* const*)(g + 0x10);
    if (!w || !h || px != g + 0x18 || (unsigned)w * h > REC_MINIMAP_MAX) return 0;
    memcpy(box, ta + OFF_MM_BOX, 4);
    memcpy(b, &w, 2);
    memcpy(b + 2, &h, 2);
    memcpy(b + 4, box, 4);
    memcpy(b + REC_MINIMAP_HEAD, px, (size_t)w * h);
    return REC_MINIMAP_HEAD + (unsigned)w * h;
}

/* One RT_TABLE: the registry index the stream's table records carry, what the declaration is,
   and its layout's hash. The index is this build's registry order, which another build numbers
   otherwise, so a reader pairs two builds' tables by name. */
static void table_entry(Tlv* t, unsigned index, const SimDesc* d, unsigned lhash)
{
    unsigned char b[16 + 128];
    unsigned short ix = (unsigned short)index, fl = d->flags;
    unsigned n = (unsigned)bounded_len(d->name, 128);
    memcpy(b, &ix, 2);
    b[2] = d->cls;
    b[3] = d->key;
    memcpy(b + 4, &d->stride, 4);
    memcpy(b + 8, &fl, 2);
    b[10] = b[11] = 0;
    memcpy(b + 12, &lhash, 4);
    memcpy(b + 16, d->name, n);
    tlv(t, RT_TABLE, b, 16 + n);
}

static unsigned s_dllBase, s_dllSize;   /* Impure's DLL: its base and SizeOfImage (cnt_sinks_init) */

/* RT_FIELDS: a recorded table's layout, for `tarec scan`; nothing for a table without one */
static void table_fields(Tlv* t, unsigned index, const SimDesc* d)
{
    unsigned char b[4 + 12 * 64];
    unsigned short ix = (unsigned short)index, n = 0;
    const SimField* f;
    for (f = d->layout; f && f->size && n < 64; f++, n++) {
        unsigned char* e = b + 4 + 12 * n;
        memcpy(e, &f->off, 2);
        memcpy(e + 2, &f->size, 2);
        memcpy(e + 4, &f->repeat, 2);
        memcpy(e + 6, &f->step, 2);
        e[8] = f->kind;
        e[9] = f->id;
        e[10] = e[11] = 0;
    }
    if (!n) return;
    memcpy(b, &ix, 2);
    memcpy(b + 2, &n, 2);
    tlv(t, RT_FIELDS, b, 4 + 12u * n);
}

static void header_tables(const Rec* r, Tlv* t)
{
    unsigned i;
    for (i = 0; i < r->ntab; i++)
        table_entry(t, r->tab[i].index, r->tab[i].d, r->tab[i].lhash);
}

/* a def whose unit takes the air step (UD_AIRBITS) */
static int def_air(const char* d)
{
    unsigned bits;
    memcpy(&bits, d + UD_AIRBITS, 4);
    return (bits & UD_AIRBIT) != 0;
}

/* The unit frame's constants (tagpu_reccodec.c; tagpu_recfmt.h, RT_CODEC, RT_PHYSICS, RT_AIR and
   RT_TYPES): the lane table this build carries, the level's gravity, sea level, sight rule and
   sort bucket columns, each aircraft type's flight fields, the ground step's slope table and each
   type's hit points, speeds and sight height. They are a predictor's constants: a wrong one costs
   size, never data, since the writer writes a sectioned block only when it decodes back to its
   records.
   BOUND: a def's index runs below UNITINFOCount (main+0x1438F), the count the engine's own loops
   over the defs run to, and below 65536, the type lane's range, and every field read lies inside
   the def's UD_STRIDE bytes; the slope table is REC_SLOPES bytes of the executable's image.
   LIFETIME: the defs table lives for the level, whose teardown ends the recording first.
   ORDERING: read once, here, on the game thread, which owns them. */
static void header_codec(const Level* L, Tlv* t)
{
    const char* ta = L->ta;
    unsigned char* b;
    unsigned i, k, n, max, rows, all = 0;
    b = tlv_room(t, RT_CODEC, 4 + 4 * REC_LANES_N);
    if (b) {
        b[0] = (unsigned char)REC_LANES_N;
        b[1] = (unsigned char)(REC_LANES_N >> 8);
        for (i = 0; i < REC_LANES_N; i++) {
            unsigned char* row = b + 4 + 4 * i;
            row[0] = (unsigned char)rec_lanes[i].off;
            row[1] = (unsigned char)(rec_lanes[i].off >> 8);
            row[2] = rec_lanes[i].width;
            row[3] = rec_lanes[i].role;
        }
    }
    b = tlv_room(t, RT_PHYSICS, 12);
    if (b) {
        memcpy(b, ta + OFF_GRAVITY, 4);
        b[4] = (unsigned char)ta[OFF_SEALEVEL];
        b[5] = (unsigned char)(*(const unsigned short*)(ta + OFF_LOSTYPE) >> 2 & 1);
        memcpy(b + 8, ta + OFF_BCOLS, 4);
    }
    /* RT_AIR: the aircraft types, the rows the header has room for and RECC_AIR_MAX at most; a
       type without a row is predicted as a ground unit */
    if (t->full || t->cap - t->n < 4 + 8 + 64) return;
    max = (t->cap - t->n - 4 - 8 - 64) / sizeof(RecAirRow);
    if (max > RECC_AIR_MAX) max = RECC_AIR_MAX;
    n = L->defs ? L->ndefs : 0;
    if (n > 65536) n = 65536;
    for (i = 0; i < n; i++)
        if (def_air(L->defs + (size_t)i * UD_STRIDE)) all++;
    rows = all < max ? all : max;
    b = tlv_room(t, RT_AIR, 8 + rows * (unsigned)sizeof(RecAirRow));
    if (!b) return;
    memcpy(b, &rows, 4);
    for (i = 0, k = 0; i < n && k < rows; i++) {
        const char* d = L->defs + (size_t)i * UD_STRIDE;
        RecAirRow a;
        if (!def_air(d)) continue;
        a.type = (uint16_t)i;
        a.sight_h = (uint8_t)d[UD_SIGHT_H];
        a.zero = 0;
        memcpy(&a.maxv, d + UD_MAXV, 4);
        memcpy(&a.brake, d + UD_BRAKE, 4);
        memcpy(&a.acc, d + UD_ACC, 4);
        memcpy(&a.bank, d + UD_BANK, 4);
        memcpy(&a.pitch, d + UD_PITCH, 4);
        memcpy(b + 8 + k * sizeof a, &a, sizeof a);
        k++;
    }
    if (rows < all)
        tagpu_logf("recorder: the header holds %u aircraft types' rows, not the other %u: those "
                   "are predicted as ground units, which costs size only", rows, all - rows);
    /* RT_TYPES: every type from index 0, the rows the header has room for and RECC_TYPES_MAX at
       most; a type without a row has the per-type rules off */
    if (t->full || t->cap - t->n < 4 + REC_TYPES_HEAD + 64) return;
    max = (t->cap - t->n - 4 - REC_TYPES_HEAD - 64) / sizeof(RecTypeRow);
    if (max > RECC_TYPES_MAX) max = RECC_TYPES_MAX;
    rows = n < max ? n : max;
    b = tlv_room(t, RT_TYPES, REC_TYPES_HEAD + rows * (unsigned)sizeof(RecTypeRow));
    if (!b) return;
    memcpy(b, &rows, 4);
    memcpy(b + 4, (const void*)(size_t)SLOPE_TABLE, REC_SLOPES);
    b[4 + REC_SLOPES] = 0;
    for (i = 0; i < rows; i++) {
        const char* d = L->defs + (size_t)i * UD_STRIDE;
        RecTypeRow r;
        r.type = (uint16_t)i;
        r.sight_h = (uint8_t)d[UD_SIGHT_H];
        r.zero = 0;
        memcpy(&r.maxhp, d + UD_MAXHP, 4);
        memcpy(&r.maxv, d + UD_MAXV, 4);
        memcpy(&r.brake, d + UD_BRAKE, 4);
        memcpy(&r.acc, d + UD_ACC, 4);
        memcpy(b + REC_TYPES_HEAD + i * sizeof r, &r, sizeof r);
    }
    if (rows < n)
        tagpu_logf("recorder: the header holds %u unit types' rows, not the other %u: those have "
                   "the per-type rules off, which costs size only", rows, n - rows);
}

/* ---- the files still being finished --------------------------------------------------------- */

/* The `done` events of the recordings that have ended, which the exit waits for (tagpu_recorder.h,
   *The exit*). A recording takes a slot at its start and hands its event to it at its end, so an
   end always finds its slot: one recording is in progress at a time, and only its end fills a
   slot. The game thread takes and fills slots; tagpu_rec_exit may run on any thread, so the
   slots are read and written under s_fin_lock, which nothing holds across a wait. Once the exit
   has taken them, nothing closes their handles and no recording starts. */
#define REC_FINISHING 8
static HANDLE        s_fin[REC_FINISHING];
static volatile LONG s_fin_lock;
static int           s_fin_exiting;

static void fin_lock(void)
{
    while (InterlockedExchange(&s_fin_lock, 1)) Sleep(0);
}

static void fin_unlock(void)
{
    InterlockedExchange(&s_fin_lock, 0);
}

/* A free slot, after closing the events of the files already finished: -1 while the exit runs, or
   while REC_FINISHING files are still being written. It marks nothing: the slot is filled by the
   recording's end (rec_end). */
static int fin_take(void)
{
    int i, slot = -1;
    fin_lock();
    for (i = 0; i < REC_FINISHING && !s_fin_exiting; i++) {
        if (s_fin[i] && WaitForSingleObject(s_fin[i], 0) == WAIT_OBJECT_0) {
            CloseHandle(s_fin[i]);
            s_fin[i] = NULL;
        }
        if (!s_fin[i] && slot < 0) slot = i;
    }
    fin_unlock();
    return slot;
}

/* 1 when a recording could take a slot now (fin_take): what a fork's readiness asks */
static int fin_free(void)
{
    return fin_take() >= 0;
}

void tagpu_rec_exit(void)
{
    HANDLE h[REC_FINISHING];
    DWORD n = 0;
    int i;
    fin_lock();
    s_fin_exiting = 1;
    for (i = 0; i < REC_FINISHING; i++)
        if (s_fin[i] && WaitForSingleObject(s_fin[i], 0) != WAIT_OBJECT_0) h[n++] = s_fin[i];
    fin_unlock();
    if (n) {
        tagpu_logf("recorder: the exit waits for %lu recording file%s to be finished", n,
               n == 1 ? "" : "s");
        WaitForMultipleObjects(n, h, TRUE, INFINITE);
        tagpu_logf("recorder: the recording files are finished");
    }
    /* A writer enqueues compaction before its done event, so the complete maintenance set is
       published before this seal. Nothing can be lost between the two waits. */
    recfile_exit();
    tagpu_cover_flush();  /* the exit and the completed maintenance workers belong to the run */
}

/* ---- the start and the end ------------------------------------------------------------------ */

static void rec_free(Rec* r)
{
    unsigned i;
    if (!r) return;
    for (i = 0; r->tab && i < r->ntab; i++) {
        if (r->tab[i].shadow) VirtualFree(r->tab[i].shadow, 0, MEM_RELEASE);
        if (r->tab[i].raw) VirtualFree(r->tab[i].raw, 0, MEM_RELEASE);
        if (r->tab[i].pages) HeapFree(GetProcessHeap(), 0, r->tab[i].pages);
    }
    if (r->tab) HeapFree(GetProcessHeap(), 0, r->tab);
    if (r->rowbuf) HeapFree(GetProcessHeap(), 0, r->rowbuf);
    if (r->ushadow) VirtualFree(r->ushadow, 0, MEM_RELEASE);
    if (r->uraw) VirtualFree(r->uraw, 0, MEM_RELEASE);
    if (r->ulive) HeapFree(GetProcessHeap(), 0, r->ulive);
    if (r->ystep.st) HeapFree(GetProcessHeap(), 0, r->ystep.st);
    if (r->ystep.touched) HeapFree(GetProcessHeap(), 0, r->ystep.touched);
    if (r->ycallAt) HeapFree(GetProcessHeap(), 0, r->ycallAt);
    if (r->ycalls) HeapFree(GetProcessHeap(), 0, r->ycalls);
    if (r->scallAt) HeapFree(GetProcessHeap(), 0, r->scallAt);
    if (r->scalls) HeapFree(GetProcessHeap(), 0, r->scalls);
    if (r->oscratch) VirtualFree(r->oscratch, 0, MEM_RELEASE);
    if (r->oheap) HeapDestroy(r->oheap);             /* every list's image with it */
    feat_free(r->feat);
    if (r->jraw) VirtualFree(r->jraw, 0, MEM_RELEASE);
    if (r->jshadow) VirtualFree(r->jshadow, 0, MEM_RELEASE);
    if (r->mshadow) VirtualFree(r->mshadow, 0, MEM_RELEASE);
    if (r->wake) CloseHandle(r->wake);
    if (r->done) CloseHandle(r->done);
    HeapFree(GetProcessHeap(), 0, r);
}

static void ring_free(RecRing* g)
{
    if (!g) return;
    /* Only called before writer start: the game still owns the whole context. */
    if (g->mp) {
        tagpu_recmp_file_end(g->mp,0);
        tagpu_recmp_file_free(g->mp);
    }
    if (g->fork.file) CloseHandle(g->fork.file);    /* THE FORK'S HANDLE: the ring owned it */
    recfile_unlock(&g->fork.lock, g->fork.path);
    if (g->buf) VirtualFree(g->buf, 0, MEM_RELEASE);
    if (g->grid) VirtualFree(g->grid, 0, MEM_RELEASE);
    if (g->wake) CloseHandle(g->wake);
    if (g->done) CloseHandle(g->done);
    HeapFree(GetProcessHeap(), 0, g);
}

/* the capture's own duplicate of one of the ring's events, or NULL */
static HANDLE dup_event(HANDLE e)
{
    HANDLE d = NULL;
    if (e && !DuplicateHandle(GetCurrentProcess(), e, GetCurrentProcess(), &d, 0, FALSE,
                              DUPLICATE_SAME_ACCESS))
        d = NULL;
    return d;
}

static int s_decline;               /* tagpu_rec.decline, set at attach (tagpu_rec_lever_init) */
static int s_exact;                 /* tagpu_rec.exact, set at attach                           */
static unsigned s_refresh;          /* tagpu_rec.refresh's interval, 0 for REC_REFRESH_TICKS    */

/* Everything a recording will need, taken now. After this the capture allocates only from its own
   heap, for the order lists' images, and for a heap table that grows (table_grow). */
static unsigned keep_count(void);   /* the entry points' section, beside REC_ON */

static Rec* rec_start(const Level* L, int tick, const RecMpConfig* mp)
{
    HANDLE heap = GetProcessHeap();
    Rec* r = (Rec*)HeapAlloc(heap, HEAP_ZERO_MEMORY, sizeof *r);
    RecRing* g = (RecRing*)HeapAlloc(heap, HEAP_ZERO_MEMORY, sizeof *g);
    unsigned i, n = tagpu_simreg_count(), widest = 4;
    const SimDesc* wide = table_too_wide();
    char map[64];
    int fresh;
    SYSTEMTIME lt;
    FILETIME now;
    Tlv t;
    static unsigned char hb[HEADER_MAX];

    if (!r || !g) goto fail;
    g->decline = s_decline;
    g->exact = s_exact;
    g->refresh = s_refresh ? s_refresh : REC_REFRESH_TICKS;
    if (s_fork.file) {                  /* THE FORK'S HANDLE moves to the ring */
        g->fork = s_fork;
        s_fork.file = NULL;
        s_fork.lock = NULL;
    }
    if (wide) {
        tagpu_logf("recorder: FAILED %s has rows of %u bytes, past the %u a record carries: not "
                   "recording", wide->name, wide->stride, SPAN_MAX);
        goto fail;
    }
    r->fin = fin_take();
    if (r->fin < 0) {
        tagpu_logf("recorder: not recording: the process is exiting, or %u earlier recordings' "
                   "files are still being written", REC_FINISHING);
        goto fail;
    }
    g->buf = (unsigned char*)VirtualAlloc(NULL, REC_RING_BYTES, MEM_COMMIT | MEM_RESERVE,
                                          PAGE_READWRITE);
    g->wake = CreateEventA(NULL, FALSE, FALSE, NULL);
    g->done = CreateEventA(NULL, TRUE, FALSE, NULL);
    r->wake = dup_event(g->wake);
    r->done = dup_event(g->done);
    r->ring = g;
    r->begin = L->begin;
    r->nslots = L->nslots;
    r->each = *(const unsigned short*)(L->ta + OFF_EACH);
    r->mode = mp ? MODE_NETWORK : MODE_SKIRMISH;
    r->tick = tick - 1;
    r->first = 1;
    r->L = *L;
    r->tid = GetCurrentThreadId();
    r->ushadow = (unsigned char*)VirtualAlloc(NULL, (size_t)L->nslots * REC_UNIT_IMAGE,
                                              MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    r->uraw = (unsigned char*)VirtualAlloc(NULL, (size_t)L->nslots * REC_UNIT_IMAGE,
                                           MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    r->ulive = (unsigned char*)HeapAlloc(heap, HEAP_ZERO_MEMORY, L->nslots);
    r->ystep.st = (unsigned char*)HeapAlloc(heap, HEAP_ZERO_MEMORY, L->nslots);
    r->ystep.touched = (unsigned*)HeapAlloc(heap, HEAP_ZERO_MEMORY,
                                            (size_t)L->nslots * sizeof *r->ystep.touched);
    r->ycallAt = (uint32_t*)HeapAlloc(heap, HEAP_ZERO_MEMORY, (size_t)L->nslots * sizeof *r->ycallAt);
    r->ycalls = (unsigned char*)HeapAlloc(heap, HEAP_ZERO_MEMORY, L->nslots);
    r->scallAt = (uint32_t*)HeapAlloc(heap, HEAP_ZERO_MEMORY, (size_t)L->nslots * sizeof *r->scallAt);
    r->scalls = (unsigned char*)HeapAlloc(heap, HEAP_ZERO_MEMORY, L->nslots);
    r->tab = (Table*)HeapAlloc(heap, HEAP_ZERO_MEMORY, (n ? n : 1) * sizeof *r->tab);
    /* the lists' images live in a heap of their own, which only this thread uses and which the
       recording's end destroys whole */
    r->oheap = HeapCreate(HEAP_NO_SERIALIZE, 0, 0);
    r->olist = r->oheap ? (OList**)HeapAlloc(r->oheap, HEAP_ZERO_MEMORY,
                                             (size_t)L->nslots * 2 * sizeof *r->olist) : NULL;
    r->oscratch = (unsigned char*)VirtualAlloc(NULL, ORD_SCRATCH, MEM_COMMIT | MEM_RESERVE,
                                               PAGE_READWRITE);
    if (!g->buf || !g->wake || !r->wake || !g->done || !r->done || !r->ushadow || !r->uraw ||
        !r->ulive || !r->ystep.st || !r->ystep.touched || !r->ycallAt || !r->ycalls || !r->scallAt ||
        !r->scalls || !r->tab || !r->olist || !r->oscratch)
        goto fail;
    r->feat = feat_start(L->ta, g);
    if (!r->feat) goto fail;
    r->jpool = (const unsigned char*)L->proj;
    if (!r->jpool) {
        tagpu_logf("recorder: FAILED the level has no projectile pool: not recording");
        goto fail;
    }
    r->jraw = (unsigned char*)VirtualAlloc(NULL, (size_t)TAGPU_LIM_PROJ * REC_PROJ_BYTES,
                                           MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    r->jshadow = (unsigned char*)VirtualAlloc(NULL, (size_t)TAGPU_LIM_PROJ * REC_PROJ_IMAGE,
                                              MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!r->jraw || !r->jshadow) goto fail;
    r->mmap = *(const unsigned char* const*)(L->ta + OFF_MAPPED);
    r->mbytes = mapped_bytes(L->ta);
    if (!r->mmap || !r->mbytes) {
        tagpu_logf("recorder: FAILED the level has no explored map: not recording");
        goto fail;
    }
    r->mshadow = (unsigned char*)VirtualAlloc(NULL, r->mbytes, MEM_COMMIT | MEM_RESERVE,
                                              PAGE_READWRITE);
    if (!r->mshadow) goto fail;
    for (i = 0; i < REC_PLAYERS; i++)
        r->ctl[i] = (unsigned char)L->ta[OFF_PLAYERS + i * PL_STRIDE + PL_CONTROLLER];
    r->view[0] = (unsigned char)L->ta[OFF_CONTROLLED];
    r->view[1] = (unsigned char)L->ta[OFF_VIEWED];
    for (i = 0; i < n; i++) {
        const SimDesc* d = tagpu_simreg_at(i);
        Table* tb;
        unsigned bytes;
        if (!d || !table_recorded(d)) continue;
        if (r->ntab == REC_TABLE_MAX) {
            tagpu_logf("recorder: FAILED more than %u declared tables to record: not recording",
                       REC_TABLE_MAX);
            goto fail;
        }
        tb = &r->tab[r->ntab++];
        tb->d = d;
        tb->index = i;
        tb->zero = image_zero(d);
        tb->lhash = tagpu_simreg_layout_hash(d);
        table_rows(d, &bytes);
        /* the rows a declaration states, or for a heap table that counts its own, what it holds
           now: cap_tables grows the room when that table grows */
        if (!table_grow(tb, d->nrows ? d->stride * d->nrows : bytes)) goto fail;
        if (d->stride > widest) widest = d->stride;
    }
    r->rowbuf = (unsigned char*)HeapAlloc(heap, HEAP_ZERO_MEMORY, widest);
    if (!r->rowbuf) goto fail;
    if (mp) {
        g->mp=tagpu_recmp_file_begin(mp,s_mp_channel,&s_mp_roster);
        if (!g->mp) {
            tagpu_logf("recorder: FAILED contribution journal could not attach: not recording");
            goto fail;
        }
    }

    map_stem(L->ta, map, sizeof map);
    GetLocalTime(&lt);
    GetSystemTimeAsFileTime(&now);
    if (g->fork.file)
        snprintf(g->path, sizeof g->path, "%s", g->fork.path);
    else
        snprintf(g->path, sizeof g->path, "replays\\%04u-%02u-%02u %02u%02u%02u %s.imprec",
                 lt.wYear, lt.wMonth, lt.wDay, lt.wHour, lt.wMinute, lt.wSecond, map);
    t.b = hb;
    t.n = 0;
    t.cap = sizeof hb;
    t.full = 0;
    header_build(L, tick, map, &now, g->fork.file ? &g->fork : NULL, g->mp, &t);
    header_tables(r, &t);
    header_codec(L, &t);
    for (i = 0; i < REC_PLAYERS; i++)        /* the seats header_build names (RT_PLAYER) */
        if (L->ta[OFF_PLAYERS + i * PL_STRIDE + PL_CONTROLLER]) r->seated |= (unsigned short)(1u << i);
    if (t.full) {
        tagpu_logf("recorder: FAILED the header does not fit in %u bytes: not recording", t.cap);
        goto fail;
    }
    if (!ring_put(r, RK_HEADER, NULL, 0, hb, t.n)) goto fail;
    {
        unsigned n = minimap_build(L->ta, hb);
        if (n && !ring_put(r, RK_MINIMAP, NULL, 0, hb, n)) goto fail;
    }
    ring_publish(r, 1);
    fresh = !g->fork.file;
    if (!tagpu_recwriter_start(g)) {
        tagpu_logf("recorder: FAILED no writer thread (%lu): not recording", GetLastError());
        goto fail;
    }
    s_mp_file=g->mp;
    /* a new file, never a fork's (`fresh`, read before the writer starts: it takes the fork's
       handle and clears g->fork.file on its own thread): the prune runs on a file worker, and
       keeps this one, the newest */
    if (fresh && !recfile_request(g->path, REC_FILE_PRUNE, keep_count(), NULL, NULL))
        tagpu_logf("recorder: no prune at %s: no file worker", g->path);
    if (g->fork.id)
        tagpu_logf("recorder: recording timeline %u of %s from GameTime %d (parent %u): %u slots, "
                   "%u tables", g->fork.id, g->path, tick, g->fork.parent, L->nslots, r->ntab);
    else
        tagpu_logf("recorder: recording %s from GameTime %d: %u slots, %u tables", g->path, tick,
                   L->nslots, r->ntab);
    return r;

fail:
    ring_free(g);
    rec_free(r);
    return NULL;
}

/* The game's end (main+0x3923B, a u16 of flags: bit 4 won, bit 6 lost, bit 2 stop; the others
   are the frame's own) and each seat's RT_SEAT_END, by tagpu_recfmt.h's RecResult rule, into `b`.
   The flags still hold the result at the teardown's entry, where a level's recording ends (level
   init clears bits 2, 4, 5 and 6, 0x491A06..0x491A30); a recording that ends otherwise has none. */
#define OFF_GAME_END 0x3923B
#define GAME_END_BITS 0x74u
static void seats_end(const Rec* r, unsigned reason, unsigned char* b)
{
    const char* ta = r->L.ta;
    unsigned flags = reason == REC_END_TEARDOWN || reason == REC_END_RING
                         ? *(const unsigned short*)(ta + OFF_GAME_END) & GAME_END_BITS : 0, i;
    unsigned c = (unsigned char)ta[OFF_CONTROLLED];
    const char* crec = c < REC_PLAYERS ? ta + OFF_PLAYERS + (size_t)c * PL_STRIDE : NULL;
    memcpy(b, &flags, 4);
    for (i = 0; i < REC_PLAYERS; i++) {
        unsigned char* e = b + 4 + 12 * i;
        unsigned char res = REC_RESULT_UNKNOWN;
        /* a seat that was given units again (a scenario's load, a Deathmatch respawn) was not
           defeated: only a live count of 0 at the end is */
        unsigned defeat = *(const unsigned short*)(ta + OFF_PLAYERS + (size_t)i * PL_STRIDE + PL_LIVE)
                              ? 0 : r->defeat[i];
        if (!(r->seated >> i & 1)) res = REC_RESULT_NONE;
        else if (defeat) res = REC_RESULT_LOST;
        else if ((flags & 0x10) && crec && (i == c || crec[PL_ALLY + i])) res = REC_RESULT_WON;
        else if ((flags & 0x10) && crec) res = REC_RESULT_LOST;
        else if ((flags & 0x40) && i == c) res = REC_RESULT_LOST;
        e[0] = (unsigned char)i;
        e[1] = res;
        e[2] = e[3] = 0;
        memcpy(e + 4, &r->cmdr[i], 4);
        memcpy(e + 8, &defeat, 4);
    }
}

/* The capture's last act on a recording: RK_END, published; the ring is the writer's from here
   (the hand-over, tagpu_recorder.h), and the writer's `done` goes to the exit's list. What was
   never published is dropped: an unfinished iteration's records, and a step's events when the
   recording ends before the next capture's checks pass (a step's events are published by that
   capture, before its images, and by the teardown's end). The ring's reserve holds the end
   whatever the published part left. The event hooks are off before this runs (s_tid). */
static void rec_end(Rec* r, unsigned reason)
{
    unsigned char b[REC_END_BYTES], * at;
    unsigned short why = (unsigned short)reason, z = 0;
    unsigned pos, off = (unsigned)InterlockedCompareExchange(&s_offthread, 0, 0);
    unsigned unobserved = feat_unobserved(r);
    /* A local save failure detaches its journal while mandatory contributions
       continue. At teardown the channel already handed its sole consumer over. */
    mp_record_end(0);
    s_rec_fired = 0;
    r->w = (unsigned)InterlockedCompareExchange(&r->ring->wpub, 0, 0);
    memcpy(b, &why, 2);
    memcpy(b + 2, &z, 2);
    memcpy(b + 4, &s_bad, 4);
    memcpy(b + 8, &r->high, 4);
    memcpy(b + 12, &off, 4);
    memcpy(b + 16, &r->uncredited, 4);
    memcpy(b + 20, &unobserved, 4);
    if (s_suspended) memcpy(b + 24, r->rewind_end, sizeof r->rewind_end);
    else seats_end(r, reason, b + 24);
    pos = r->w & (REC_RING_BYTES - 1);
    at = r->ring->buf + pos;
    if (pos + 4 + sizeof b > REC_RING_BYTES) {
        RecHdr h = { RK_PAD, 0 };
        memcpy(at, &h, 4);
        r->w += REC_RING_BYTES - pos;
        at = r->ring->buf;
    }
    memcpy(at + 4, b, sizeof b);
    ring_commit(r, at, RK_END, sizeof b);
    InterlockedExchange(&r->ring->wend, (LONG)r->w);
    InterlockedExchange(&r->ring->ended, 1);
    InterlockedExchange(&r->ring->wpub, (LONG)r->w);    /* the last access to the ring */
    r->ring = NULL;
    SetEvent(r->wake);
    fin_lock();
    if (!s_fin_exiting) {
        s_fin[r->fin] = r->done;
        r->done = NULL;
    }
    fin_unlock();
    {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        tagpu_logf("recorder: %u iterations captured: the first in %u us, the rest in %u us on "
                   "average and %u us at most (GameTime %d, %u bytes into the ring); after the "
                   "first, the simulation wrote %u write-watched pages, at most %u in one "
                   "iteration", r->iterations, (unsigned)(r->cost_first * 1000000 / f.QuadPart),
                   r->iterations > 1 ? (unsigned)(r->cost * 1000000 / f.QuadPart
                   / (r->iterations - 1)) : 0, (unsigned)(r->cost_max * 1000000 / f.QuadPart),
                   r->max_tick, r->max_bytes, r->pages, r->pages_max);
    }
    tagpu_logf("recorder: ended after GameTime %d: %s; %u id rows outside their tables, %u events "
               "refused off the game thread, %u nano sprays uncredited, %u order nodes whose owner "
               "or list flag disagreed with the list holding them", r->tick,
               reason == REC_END_TEARDOWN ? "the level ended" :
               reason == REC_END_FORKED   ? "continued from a live rewind" :
               reason == REC_END_RING     ? "INCOMPLETE, the ring was full" :
               reason == REC_END_WRITE    ? "INCOMPLETE, the file could not be written" :
               reason == REC_END_TABLE    ? "INCOMPLETE, no memory for a declared table's growth" :
               reason == REC_END_LEVEL    ? "INCOMPLETE, the level changed without a teardown" :
               reason == REC_END_ORDERS   ? "INCOMPLETE, an order list could not be recorded" :
               reason == REC_END_FEATURES ? "INCOMPLETE, the features are not the ones it began "
                                            "with, or their calls nested deeper than it tracks" :
               reason == REC_END_PROJ     ? "INCOMPLETE, the projectile pool is not the one it "
                                            "began with, or its count is past its records" :
               reason == REC_END_MAPPED   ? "INCOMPLETE, the explored map is not the one it began "
                                            "with" :
                                            "INCOMPLETE, the recorded mode or contribution authority ended", s_bad,
               off, r->uncredited, r->oodd);
    tagpu_logf("recorder: %u script slices marked, %u steps marking every slice, %u owner's queries",
               s_smarks, s_sfulls, s_queries);
    tagpu_logf("recorder: %u yard events kept out of the file by THE YARD RULE (tagpu_recfmt.h)",
               r->ydropped + r->nyhold);
    tagpu_logf("recorder: %u footprint calls a playing cannot put in their order (THE CONTEST "
               "ORDER, tagpu_recfmt.h); %u footprint events made after their turn unit's relink",
               r->unordered, r->afterlink);
    feat_log(r);
    tagpu_logf("recorder: the projectiles: %u record images; the pool's written extent reached %u "
               "of its %u records", r->jimages, r->jhw, (unsigned)TAGPU_LIM_PROJ);
    tagpu_logf("recorder: the explored map: %u bytes; %u iterations changed it, %llu bytes in "
               "their runs", r->mbytes, r->mruns, r->mrun_bytes);
    rec_free(r);
}

/* ---- one iteration -------------------------------------------------------------------------- */

/* Every slot: a unit that died goes, with its order lists; a unit whose record's or mover's bytes
   moved is imaged, and its image's changed dwords go into the ring. A unit whose bytes did not move
   keeps the image it had: an image is a function of those bytes alone within a recording, since
   the tables its IDs index -- the unit array, the defs, the players, the weapons, the buckets -- do
   not move until the level ends, which ends the recording. */
static int cap_units(Rec* r, const Level* L)
{
    unsigned slot, img[REC_UNIT_DWORDS];
    for (slot = 1; slot < L->nslots; slot++) {
        unsigned* sh = (unsigned*)(r->ushadow + (size_t)slot * REC_UNIT_IMAGE);
        const unsigned char* rec = (const unsigned char*)L->begin + (size_t)slot * REC_UNIT_BYTES;
        const unsigned char* mv;
        unsigned char* raw = r->uraw + (size_t)slot * REC_UNIT_IMAGE;
        if (!unit_live(L, slot)) {
            if (r->ulive[slot]) {
                unsigned short pre[2] = { (unsigned short)slot, 0 };
                if (!ring_put(r, RK_UNIT_GONE, pre, 4, NULL, 0)) return 0;
                r->ulive[slot] = 0;
                olist_drop(r, slot);
            }
            continue;
        }
        mv = *(const unsigned char* const*)(rec + U_MOVER);
        if (r->ulive[slot] && rec_diff_from(rec, raw, 0, REC_UNIT_BYTES) == REC_UNIT_BYTES &&
            (!mv || rec_diff_from(mv, raw + REC_MOVER_AT, 0, REC_MOVER_BYTES) == REC_MOVER_BYTES))
            continue;
        unit_raw(L, slot, raw);
        unit_image_raw(L, raw, img);
        /* a new unit, or a slot whose type changed, goes whole: nothing of its past applies */
        if (!r->ulive[slot] ||
            memcmp((unsigned char*)img + U_TYPE, (unsigned char*)sh + U_TYPE, 4)) {
            unsigned short pre[2] = { (unsigned short)slot, 0 };
            if (!ring_put(r, RK_UNIT, pre, 4, img, REC_UNIT_IMAGE)) return 0;
        } else {
            unsigned char bits[REC_UNIT_DELTA_HEAD - 2] = { 0 }, * at;
            unsigned short s = (unsigned short)slot;
            unsigned i, k = 0, n = 0;
            for (i = 0; i < REC_UNIT_DWORDS; i++)
                if (img[i] != sh[i]) { bits[i >> 3] |= (unsigned char)(1u << (i & 7)); n++; }
            if (!n) continue;
            at = ring_take(r, REC_UNIT_DELTA_HEAD + 4 * n);
            if (!at) return 0;
            memcpy(at + 4, &s, 2);
            memcpy(at + 6, bits, sizeof bits);
            for (i = 0; i < REC_UNIT_DWORDS; i++)
                if (img[i] != sh[i]) memcpy(at + 4 + REC_UNIT_DELTA_HEAD + 4 * k++, &img[i], 4);
            ring_commit(r, at, RK_UNIT_DELTA, REC_UNIT_DELTA_HEAD + 4 * n);
        }
        memcpy(sh, img, REC_UNIT_IMAGE);
        r->ulive[slot] = 1;
    }
    return 1;
}

/* The ten players, and then their controllers and the two players the local game commands and
   views, which the images leave out, when they changed. */
static int cap_players(Rec* r, const Level* L)
{
    unsigned i, k, img[REC_PLAYER_DWORDS];
    unsigned char v[4];
    for (i = 0; i < REC_PLAYERS; i++) {
        unsigned* sh = r->pshadow[i];
        player_image(L, i, img);
        if (r->first) {
            unsigned short pre[2] = { (unsigned short)i, 0 };
            if (!ring_put(r, RK_PLAYER, pre, 4, img, sizeof img)) return 0;
        } else {
            unsigned char bits[REC_PLAYER_DELTA_HEAD - 2] = { 0 }, * at;
            unsigned short s = (unsigned short)i;
            unsigned j = 0, n = 0;
            for (k = 0; k < REC_PLAYER_DWORDS; k++)
                if (img[k] != sh[k]) { bits[k >> 3] |= (unsigned char)(1u << (k & 7)); n++; }
            if (!n) continue;
            at = ring_take(r, REC_PLAYER_DELTA_HEAD + 4 * n);
            if (!at) return 0;
            memcpy(at + 4, &s, 2);
            memcpy(at + 6, bits, sizeof bits);
            for (k = 0; k < REC_PLAYER_DWORDS; k++)
                if (img[k] != sh[k]) memcpy(at + 4 + REC_PLAYER_DELTA_HEAD + 4 * j++, &img[k], 4);
            ring_commit(r, at, RK_PLAYER_DELTA, REC_PLAYER_DELTA_HEAD + 4 * n);
        }
        memcpy(sh, img, sizeof img);
    }
    for (i = 0; i < REC_PLAYERS; i++) {
        unsigned char c = (unsigned char)L->ta[OFF_PLAYERS + i * PL_STRIDE + PL_CONTROLLER];
        if (c == r->ctl[i]) continue;
        v[0] = (unsigned char)i;
        v[1] = c;
        v[2] = v[3] = 0;
        if (!ring_put(r, RK_CONTROLLER, v, 4, NULL, 0)) return 0;
        r->ctl[i] = c;
    }
    v[0] = (unsigned char)L->ta[OFF_CONTROLLED];
    v[1] = (unsigned char)L->ta[OFF_VIEWED];
    v[2] = v[3] = 0;
    if (v[0] != r->view[0] || v[1] != r->view[1]) {
        if (!ring_put(r, RK_VIEWER, v, 4, NULL, 0)) return 0;
        r->view[0] = v[0];
        r->view[1] = v[1];
    }
    return 1;
}

/* ---- the order lists ------------------------------------------------------------------------ */

enum { OL_OK, OL_TOO_LONG, OL_NOT_A_NODE, OL_REMOTE_OWNER };

/* One of a live unit's lists (0 the main list, 1 the sub list), its nodes' images into `out`, and
   how many. The head of this file says why each read is sound; a node that fails the vtable test,
   or a list past REC_ORDERS_MAX, is refused rather than read on. A node whose owner or list flag
   disagrees with the list holding it is counted in `*odd`, when given: the engine's linkers keep
   both, so one is a fact about the engine to look into, not a reason to stop. */
static int olist_read(const Level* L, unsigned slot, unsigned list, unsigned char* out,
                      unsigned* count, unsigned* odd)
{
    const char* unit = L->begin + (size_t)slot * REC_UNIT_BYTES;
    const char* node;
    unsigned n = 0;
    unsigned char raw[REC_ORDER_IMAGE];
    /* A remote air proxy can delete the node's +0x52 object without clearing that pointer.
       Only the controlling peer has the node-owned lifetime stated above. Bound the owner
       before reading its controller, and refuse before following either list head. Puppet
       hosts have no network bit and restore +0x52 to zero (replay-layout.tsv). */
    if ((unsigned char)L->ta[OFF_NETWORK] & 1) {
        unsigned owner = id_in(*(const char* const*)(unit + U_OWNER),
                               L->ta + OFF_PLAYERS, PL_STRIDE, REC_PLAYERS);
        unsigned ctl;
        if (owner == REC_ID_BAD) return OL_REMOTE_OWNER;
        ctl = (unsigned char)L->ta[OFF_PLAYERS + (owner - 1) * PL_STRIDE + PL_CONTROLLER];
        if (ctl != 1 && ctl != 2) {
            RecMpOrderState state;
            const unsigned* birth = mp_births(L);
            unsigned origin;
            memcpy(&origin, L->ta + OFF_PLAYERS + (owner - 1) * PL_STRIDE + 4, sizeof origin);
            /* Copy only a complete queue for this exact incarnation. The owner's
               contribution replaces following remote nodes; an unknown/lower-bound
               stamp cannot authorize attaching an old queue to a recycled slot. */
            if (ctl != 3 || !s_mp_channel || !birth || (birth[slot] & 0x80000000u) ||
                !tagpu_recmp_orders_get(s_mp_orders, slot, list, &state, out, REC_ORDERS_MAX) ||
                state.origin != origin || state.birth != birth[slot]) return OL_REMOTE_OWNER;
            *count = state.count;
            return OL_OK;
        }
    }
    node = *(const char* const*)(unit + (list ? U_SUBORDERS : U_ORDERS));
    for (; node; node = *(const char* const*)(node + ORD_NEXT)) {
        unsigned flags;
        if (n == REC_ORDERS_MAX) return OL_TOO_LONG;
        if (*(const unsigned*)node != ORD_VTABLE) return OL_NOT_A_NODE;
        memcpy(&flags, node + ORD_FLAGS, 4);
        if (odd && (*(const char* const*)(node + ORD_UNIT) != unit ||
                    !(flags & ORD_SUBLIST) != !list))
            (*odd)++;
        memcpy(raw, node, REC_ORDER_BYTES);
        memset(raw + REC_ORDER_BYTES, 0, REC_ORDER_IMAGE - REC_ORDER_BYTES);
        image(L, raw, REC_ORDER_IMAGE / 4, s_omask, IMG_ORDER, (unsigned*)(out + (size_t)n * REC_ORDER_IMAGE));
        n++;
    }
    *count = n;
    return OL_OK;
}

/* hit_reset publishes this declared column during loading. Its allocation is never
   freed, its own count bounds every row, and capture runs after loading's last write.
   See tagpu_patches.c's hit_layout lifetime and ordering argument. */
static const unsigned* mp_births(const Level* L)
{
    unsigned i;
    for (i = 0; i < tagpu_simreg_count(); i++) {
        const SimDesc* d = tagpu_simreg_at(i);
        if (strcmp(d->name, "src/tagpu_patches.c:s_hitStamp")) continue;
        if (d->flags != SIMD_HEAP || d->stride != sizeof(unsigned) || !d->rows ||
            *d->rows < L->nslots || *d->rows > 65536u) return NULL;
        return *(const unsigned* const*)d->addr;
    }
    return NULL;
}

/* The unit cache has already validated every entry and the exact packet span.
   A full live image is contiguous here; deltas advance by their selected words. */
static void mp_units_log(const RecMpPacket* packet, unsigned tick, const char* where)
{
    unsigned count, at=4, i, word;
    memcpy(&count,packet->body,4);
    for (i=0;i<count;i++) {
        RecMpUnitDelta entry;
        memcpy(&entry,packet->body+at,sizeof entry); at+=sizeof entry;
        if (entry.live && entry.full) {
            RecMpUnitState state;
            if (tagpu_recmp_units_get(s_mp_units,s_mp_seats,entry.slot,&state))
                tagpu_logf("recmp: %s unit image ID %u slot %u birth %u, source tick %u seq %u, "
                           "applied tick %u, %u image bytes crc %08X mapped %08X", where,packet->h.origin,
                           entry.slot,entry.birth,packet->h.tick,packet->h.sequence,tick,REC_UNIT_IMAGE,
                           (unsigned)Crc32_ComputeBuf(0,packet->body+at,REC_UNIT_IMAGE),
                           (unsigned)Crc32_ComputeBuf(0,state.image,sizeof state.image));
        }
        for (word=0;word<REC_UNIT_DWORDS;word++) if (entry.bits[word>>3]>>(word&7)&1) at+=4;
    }
}

static int mp_units_send(unsigned origin, unsigned tick, RecMpPacket* packet, unsigned count, unsigned bytes)
{
    memcpy(packet->body,&count,4);
    if (!tagpu_recmp_send_from(s_mp_channel,origin,RECMP_UNITS,tick,packet->body,bytes,&packet->h) ||
        !tagpu_recmp_units_put(s_mp_units,s_mp_seats,&packet->h,packet->body,bytes,tick)) return 0;
    mp_units_log(packet,tick,"local");
    return 1;
}

static int mp_units_capture(const Level* L, unsigned tick)
{
    const unsigned* birth=mp_births(L);
    unsigned actor;
    if (!birth) return 0;
    for (actor=0;actor<s_mp_roster.count;actor++) {
        const RecMpSeat* seat=&s_mp_roster.actor[actor];
        const char* player=L->ta+OFF_PLAYERS+seat->seat*PL_STRIDE;
        unsigned ctl=(unsigned char)player[PL_CONTROLLER], origin, slot, count=0, bytes=4;
        RecMpPacket packet;
        if (ctl!=1 && ctl!=2) continue;
        memcpy(&origin,player+4,4);
        if (origin!=seat->origin) return 0;
        for (slot=seat->first;slot<=seat->last;slot++) {
            unsigned img[REC_UNIT_DWORDS], live=unit_live(L,slot), incarnation=birth[slot];
            unsigned char entry[sizeof(RecMpUnitDelta)+REC_UNIT_IMAGE];
            int n;
            if (live) {
                const char* unit=L->begin+(size_t)slot*REC_UNIT_BYTES;
                /* The frozen global block and bounded owner must agree before
                   following the mover of this locally controlled live unit. */
                unsigned owner=id_in(*(const char* const*)(unit+U_OWNER),
                                     L->ta+OFF_PLAYERS,PL_STRIDE,REC_PLAYERS);
                if (owner!=seat->seat+1 || (incarnation&0x80000000u)) return 0;
                unit_image(L,slot,img);
            } else if (incarnation&0x80000000u) {
                /* Never-created slots have no birth, but the bounded unit's
                   cleared live bit establishes their authoritative absence. */
                incarnation=0;
            }
            n=tagpu_recmp_units_delta(s_mp_units,origin,slot,incarnation,live,
                                      live ? img : NULL,live ? sizeof img : 0,entry,sizeof entry);
            if (n<0) return 0;
            if (!n) continue;
            if (bytes+(unsigned)n>sizeof packet.body) {
                if (!mp_units_send(origin,tick,&packet,count,bytes)) return 0;
                count=0; bytes=4;
            }
            memcpy(packet.body+bytes,entry,n); bytes+=n; count++;
        }
        if (count && !mp_units_send(origin,tick,&packet,count,bytes)) return 0;
    }
    return 1;
}

static int mp_orders_capture(const Level* L, unsigned tick)
{
    const unsigned* birth = mp_births(L);
    unsigned slot, list;
    if (!birth) { tagpu_logf("recmp: no declared incarnation column for %u slots", L->nslots); return 0; }
    for (slot = 1; slot < L->nslots; slot++) {
        const char* unit = L->begin + (size_t)slot * REC_UNIT_BYTES;
        unsigned owner, origin, ctl;
        const char* player;
        if (!unit_live(L, slot)) continue;
        owner = id_in(*(const char* const*)(unit + U_OWNER),
                       L->ta + OFF_PLAYERS, PL_STRIDE, REC_PLAYERS);
        if (owner == REC_ID_BAD || !owner) {
            tagpu_logf("recmp: live slot %u has no bounded player owner", slot);
            return 0;
        }
        player = L->ta + OFF_PLAYERS + (owner - 1) * PL_STRIDE;
        ctl = (unsigned char)player[PL_CONTROLLER];
        if (ctl != 1 && ctl != 2) continue;
        memcpy(&origin, player + 4, sizeof origin);
        if (!origin || (birth[slot] & 0x80000000u)) {
            tagpu_logf("recmp: local slot %u has transport ID %u, nonexact birth %08X",
                       slot, origin, birth[slot]);
            return 0;
        }
        for (list = 0; list < 2; list++) {
            unsigned count, first = 0;
            int why = olist_read(L, slot, list, s_mp_order_scratch, &count, NULL);
            if (why != OL_OK) {
                tagpu_logf("recmp: local slot %u list %u refused (%d)", slot, list, why);
                return 0;
            }
            if (tagpu_recmp_orders_same(s_mp_orders, slot, list, origin, birth[slot],
                                        s_mp_order_scratch, count)) continue;
            do {
                unsigned char body[RECMP_BODY_MAX];
                RecMpHeader header;
                RecMpOrders chunk = { .slot = slot, .list = list, .birth = birth[slot],
                                      .total = count, .first = first };
                unsigned n = count - first < RECMP_ORDER_CHUNK ? count - first : RECMP_ORDER_CHUNK;
                unsigned bytes = sizeof chunk + n * RECMP_ORDER_BYTES;
                chunk.count = n;
                memcpy(body, &chunk, sizeof chunk);
                memcpy(body + sizeof chunk, s_mp_order_scratch + (size_t)first * RECMP_ORDER_BYTES,
                       n * RECMP_ORDER_BYTES);
                if (!tagpu_recmp_send_from(s_mp_channel, origin, RECMP_ORDERS, tick,
                                          body, bytes, &header)) {
                    RecMpStats stats;
                    tagpu_recmp_stats(s_mp_channel, &stats);
                    tagpu_logf("recmp: local order send refused: ID %u slot %u list %u, "
                               "queued %u failed %08X", origin, slot, list, stats.queued,
                               (unsigned)stats.failed);
                    return 0;
                }
                if (tagpu_recmp_orders_put(s_mp_orders, &header, body, bytes, tick) < 0) {
                    tagpu_logf("recmp: local queue transaction refused: ID %u slot %u list %u, "
                               "tick %u seq %u, %u/%u+%u", origin, slot, list, tick,
                               header.sequence, first, count, n);
                    return 0;
                }
                first += n;
            } while (first < count);
        }
    }
    return 1;
}

static int mp_orders_receive(const Level* L, const RecMpPacket* packet, unsigned tick)
{
    RecMpOrders chunk;
    unsigned i, bytes = packet->h.bytes - sizeof packet->h;
    if (bytes < sizeof chunk) return 0;
    memcpy(&chunk, packet->body, sizeof chunk);
    for (i = 0; i < s_mp_roster.count; i++) {
        const RecMpSeat* seat = &s_mp_roster.actor[i];
        const char* player = L->ta + OFF_PLAYERS + seat->seat * PL_STRIDE;
        unsigned origin;
        int result;
        memcpy(&origin, player + 4, sizeof origin);
        if (seat->origin != packet->h.origin) continue;
        if (origin != seat->origin) return 0;
        if ((unsigned char)player[PL_CONTROLLER] == 1 ||
            (unsigned char)player[PL_CONTROLLER] == 2) return 1;
        if ((unsigned char)player[PL_CONTROLLER] != 3) continue;
        /* DISASSEMBLED: 0x4858A6..0x4858E0 assigns inclusive fixed blocks by
           native-ID rank. Bootstrap bounds and freezes them before use; a queue
           may precede its stock create, so the recycled slot is not authority. */
        if (chunk.slot < seat->first || chunk.slot > seat->last ||
            (chunk.birth & 0x80000000u)) {
            tagpu_logf("recmp: remote order authorization refused: ID %u slot %u, "
                       "block slots %u..%u birth %08X", origin, chunk.slot, seat->first, seat->last, chunk.birth);
            return 0;
        }
        result = tagpu_recmp_orders_put(s_mp_orders, &packet->h, packet->body, bytes, tick);
        if (result < 0) {
            RecMpOrderState state = { 0 };
            tagpu_recmp_orders_get(s_mp_orders, chunk.slot, chunk.list, &state,
                                    s_mp_order_scratch, REC_ORDERS_MAX);
            tagpu_logf("recmp: remote queue transaction refused: ID %u slot %u list %u, "
                       "tick %u seq %u, %u/%u+%u; committed tick %u seq %u", origin,
                       chunk.slot, chunk.list, packet->h.tick, packet->h.sequence,
                       chunk.first, chunk.total, chunk.count, state.source_tick, state.sequence);
            return 0;
        }
        if (result && chunk.total && !(s_mp_orders_seen[seat->seat] & (1u << chunk.list))) {
            tagpu_logf("recmp: remote orders ID %u -> seat %u, slot %u birth %u, "
                       "source tick %u seq %u, applied tick %u, list %u nodes %u", origin, seat->seat, chunk.slot,
                       chunk.birth, packet->h.tick, packet->h.sequence, tick, chunk.list, chunk.total);
            s_mp_orders_seen[seat->seat] |= 1u << chunk.list;
        }
        return 1;
    }
    tagpu_logf("recmp: remote order source ID %u has no active player", packet->h.origin);
    return 0;
}

/* a list's records: several when it is longer than one carries, one when it is empty */
static int olist_put(Rec* r, unsigned kind, unsigned slot, unsigned list, const unsigned char* img,
                     unsigned n)
{
    unsigned first = 0;
    do {
        unsigned char pre[8];
        unsigned short s = (unsigned short)slot, len = (unsigned short)n, f = (unsigned short)first;
        unsigned k = n - first < REC_ORDERS_CHUNK ? n - first : REC_ORDERS_CHUNK;
        memcpy(pre, &s, 2);
        pre[2] = (unsigned char)list;
        pre[3] = 0;
        memcpy(pre + 4, &len, 2);
        memcpy(pre + 6, &f, 2);
        if (!ring_put(r, kind, pre, 8, img + (size_t)first * REC_ORDER_IMAGE, k * REC_ORDER_IMAGE))
            return 0;
        first += k;
    } while (first < n);
    return 1;
}

static void olist_drop(Rec* r, unsigned slot)
{
    unsigned k;
    for (k = 0; k < 2; k++) {
        if (r->olist[slot * 2 + k]) HeapFree(r->oheap, 0, r->olist[slot * 2 + k]);
        r->olist[slot * 2 + k] = NULL;
    }
}

static void olist_fail(unsigned slot, unsigned list, int why)
{
    tagpu_logf("recorder: slot %u's %s list %s (%u nodes at most): the recording ends here", slot,
               list ? "sub" : "main",
               why == OL_TOO_LONG   ? "is too long to record" :
               why == OL_NOT_A_NODE ? "reaches a node whose vtable is not an order's" :
               why == OL_REMOTE_OWNER ? "requires its controlling peer's contribution" :
                                      "has no memory for its image", REC_ORDERS_MAX);
}

/* The native world's inline records are observed on this peer. Remote queues
   belong to the separate contribution ledger, with their exact owner birth;
   they cannot be attached to a replicated slot's unknown/lower-bound stamp.
   Bound the owner before its controller and never follow a remote list head. */
static int capture_lists(const Rec* r, const Level* L, unsigned slot)
{
    const char* unit;
    unsigned owner, ctl;
    if (r->mode!=MODE_NETWORK) return 1;
    unit=L->begin+(size_t)slot*REC_UNIT_BYTES;
    owner=id_in(*(const char* const*)(unit+U_OWNER),L->ta+OFF_PLAYERS,PL_STRIDE,REC_PLAYERS);
    if (!owner || owner==REC_ID_BAD) return -1;
    ctl=(unsigned char)L->ta[OFF_PLAYERS+(owner-1)*PL_STRIDE+PL_CONTROLLER];
    if (ctl<1 || ctl>4) return -1;
    return ctl==1 || ctl==2;
}

/* Every live unit's two lists: the whole list, when its image changed. 0 when the ring is full,
   -1 when a list cannot be recorded (REC_END_ORDERS). */
static int cap_orders(Rec* r, const Level* L)
{
    unsigned slot, list, n;
    for (slot = 1; slot < L->nslots; slot++) {
        int owned;
        if (!r->ulive[slot]) continue;
        owned=capture_lists(r,L,slot);
        if (owned<0) { olist_fail(slot,0,OL_REMOTE_OWNER); return -1; }
        if (!owned) continue;
        for (list = 0; list < 2; list++) {
            OList** at = &r->olist[slot * 2 + list];
            OList* ol = *at;
            int why = olist_read(L, slot, list, r->oscratch, &n, &r->oodd);
            if (why != OL_OK) { olist_fail(slot, list, why); return -1; }
            if (ol ? ol->n == n && !memcmp(ol->img, r->oscratch, (size_t)n * REC_ORDER_IMAGE) : !n)
                continue;
            if (!olist_put(r, RK_ORDERS, slot, list, r->oscratch, n)) return 0;
            if (!n) {
                HeapFree(r->oheap, 0, ol);
                *at = NULL;
                continue;
            }
            if (!ol || ol->cap < n) {
                unsigned cap = n < 4 ? 4 : n;
                size_t bytes = sizeof *ol + (size_t)cap * REC_ORDER_IMAGE;
                OList* g = ol ? (OList*)HeapReAlloc(r->oheap, 0, ol, bytes)
                              : (OList*)HeapAlloc(r->oheap, 0, bytes);
                if (!g) { olist_fail(slot, list, -1); return -1; }
                g->cap = cap;
                *at = ol = g;
            }
            ol->n = n;
            memcpy(ol->img, r->oscratch, (size_t)n * REC_ORDER_IMAGE);
        }
    }
    return 1;
}

static int put_span(Rec* r, unsigned table, unsigned off, const unsigned char* p, unsigned n)
{
    unsigned char pre[8];
    unsigned short ix = (unsigned short)table, z = 0;
    memcpy(pre, &ix, 2);
    memcpy(pre + 2, &z, 2);
    memcpy(pre + 4, &off, 4);
    return ring_put(r, RK_TABLE_SPAN, pre, 8, p, n);
}

/* A table's room: its shadow, its raw copy when it has one and a heap table's page list, grown to
   hold `bytes`. Taken at the start; after it, only a heap table that counts its own rows grows,
   at most once a level: the extra weapons' side table is allocated for the level's unit array at
   the first unit with more than three weapons (tagpu_weapons.c, side_row). */
static int table_grow(Table* tb, unsigned bytes)
{
    unsigned cap = (bytes + 0xFFFFu) & ~0xFFFFu;
    unsigned char *n, *w = NULL;
    PVOID* pg = NULL;
    if (!bytes || cap <= tb->cap) return 1;
    n = (unsigned char*)VirtualAlloc(NULL, cap, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (n && tb->d->layout && !(tb->d->flags & SIMD_HEAP) && !tb->zero)
        w = (unsigned char*)VirtualAlloc(NULL, cap, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (n && (tb->d->flags & SIMD_HEAP))
        pg = (PVOID*)HeapAlloc(GetProcessHeap(), 0, (cap / 4096 + 2) * sizeof *pg);
    if (!n || (tb->d->layout && !(tb->d->flags & SIMD_HEAP) && !tb->zero && !w) ||
        ((tb->d->flags & SIMD_HEAP) && !pg)) {
        tagpu_logf("recorder: no memory for %s's %u bytes", tb->d->name, bytes);
        if (n) VirtualFree(n, 0, MEM_RELEASE);
        if (w) VirtualFree(w, 0, MEM_RELEASE);
        if (pg) HeapFree(GetProcessHeap(), 0, pg);
        return 0;
    }
    if (tb->size) memcpy(n, tb->shadow, tb->size);
    if (tb->size && w) memcpy(w, tb->raw, tb->size);
    if (tb->shadow) VirtualFree(tb->shadow, 0, MEM_RELEASE);
    if (tb->raw) VirtualFree(tb->raw, 0, MEM_RELEASE);
    if (tb->pages) HeapFree(GetProcessHeap(), 0, tb->pages);
    tb->shadow = n;
    tb->raw = w;
    tb->pages = pg;
    tb->npages = pg ? cap / 4096 + 2 : 0;
    tb->cap = cap;
    return 1;
}

/* The bytes a heap table's allocation holds from `base`, by the OS's own account of the region:
   a bound on its rows besides its count, so a count that says more cannot take a read past it. */
static unsigned heap_limit(const unsigned char* base)
{
    MEMORY_BASIC_INFORMATION m;
    if (!base || !VirtualQuery(base, &m, sizeof m) || m.State != MEM_COMMIT) return 0;
    return (unsigned)((const unsigned char*)m.BaseAddress + m.RegionSize - base);
}

/* One row: its image against the shadow, and the image's changed runs into the ring, bridging
   unchanged gaps of up to SPAN_GAP bytes. With a raw copy, the image is taken from the copy, so
   it is the image of exactly the bytes the next capture compares with. */
static int row_emit(Rec* r, const Level* L, Table* tb, unsigned row)
{
    const SimDesc* d = tb->d;
    const unsigned char* src = tb->base + (size_t)row * d->stride;
    const unsigned char* img = s_zero;
    unsigned char* sh = tb->shadow + (size_t)row * d->stride;
    unsigned i = 0, off0 = row * d->stride;
    if (tb->raw) {
        memcpy(tb->raw + off0, src, d->stride);
        src = tb->raw + off0;
    }
    if (rec_diff_from(src, s_zero, 0, d->stride) < d->stride) {
        row_image(L, d, src, r->rowbuf);
        img = r->rowbuf;
    }
    if (!memcmp(img, sh, d->stride)) return 1;
    while (i < d->stride) {
        unsigned a, b, gap;
        if (img[i] == sh[i]) { i++; continue; }
        a = i;
        b = i + 1;
        for (gap = 0, i++; i < d->stride && gap <= SPAN_GAP; i++) {
            if (img[i] != sh[i]) { b = i + 1; gap = 0; } else gap++;
        }
        if (!put_span(r, tb->index, off0 + a, img + a, b - a)) return 0;
        i = b;
    }
    memcpy(sh, img, d->stride);
    return 1;
}

static int rows_emit(Rec* r, const Level* L, Table* tb, unsigned from, unsigned to)
{
    for (; from < to; from++)
        if (!row_emit(r, L, tb, from)) return 0;
    return 1;
}

/* The rows [0, rows) whose bytes differ from `was`, the copy the last capture read. */
static int rows_moved(Rec* r, const Level* L, Table* tb, const unsigned char* was, unsigned rows)
{
    unsigned at = 0, lim = rows * tb->d->stride;
    while ((at = rec_diff_from(tb->base, was, at, lim)) < lim) {
        unsigned row = at / tb->d->stride;
        if (!row_emit(r, L, tb, row)) return 0;
        at = (row + 1) * tb->d->stride;
    }
    return 1;
}

/* Every row, when a table's copies say nothing about it: the first capture, a heap table that
   moved or that GetWriteWatch refuses. A table without a layout is its own image, so its shadow
   is the copy to compare with. A row of zeros images to zeros without imaging, so against a
   shadow still zero nothing of it goes into the ring. */
static int table_whole(Rec* r, const Level* L, Table* tb, unsigned rows)
{
    return tb->d->layout ? rows_emit(r, L, tb, 0, rows) : rows_moved(r, L, tb, tb->shadow, rows);
}

/* The rows whose bytes may have moved since the last capture, and only those, are imaged:
   - a static table's, found by comparing its bytes with the copy the last capture read;
   - a heap table's, on the pages the OS says were written since the last capture: SIM_ALLOC
     gives every heap table MEM_WRITE_WATCH, and GetWriteWatch answers and resets in one call.
     Only the game thread writes these tables during play, the thread this runs on, so no write
     falls between the answer and the reset;
   - every row, at the first capture, when a heap table has moved and for rows a table's count
     has just taken in: their copies say nothing about them.
   An image is a function of its row's bytes alone (the tables IDs index do not move within a
   recording), so a row whose bytes did not move has the image it had. The rotating check
   compares fresh images against the writer's copy regardless, and names any row this missed. */
static int cap_table(Rec* r, const Level* L, Table* tb)
{
    const SimDesc* d = tb->d;
    unsigned bytes, rows, old, whole = r->first;
    const unsigned char* base = table_rows(d, &bytes);
    if (d->flags & SIMD_HEAP) {
        if (base != tb->base) {
            tb->limit = heap_limit(base);
            tb->unwatched = 0;
            whole = 1;
        }
        if (bytes > tb->limit) {
            if (!tb->overcount)
                tagpu_logf("recorder: %s counts %u bytes, its allocation holds %u: the rows past "
                           "it are not recorded", d->name, bytes, tb->limit);
            tb->overcount = 1;
            bytes = tb->limit - tb->limit % d->stride;
        }
    }
    tb->base = base;
    if (bytes > tb->cap && !table_grow(tb, bytes)) return -1;
    old = tb->size / d->stride;
    if (bytes != tb->size || r->first) {
        unsigned char pre[8];
        unsigned short ix = (unsigned short)tb->index, z = 0;
        memcpy(pre, &ix, 2);
        memcpy(pre + 2, &z, 2);
        memcpy(pre + 4, &bytes, 4);
        if (!ring_put(r, RK_TABLE_SIZE, pre, 8, NULL, 0)) return 0;
        if (bytes > tb->size) {
            memset(tb->shadow + tb->size, 0, bytes - tb->size);
            if (tb->raw) memset(tb->raw + tb->size, 0, bytes - tb->size);
        }
        tb->size = bytes;
    }
    rows = bytes / d->stride;
    if (old > rows) old = rows;
    if (tb->zero) return 1;              /* the shadow's zeros are its image */
    if (d->flags & SIMD_HEAP) {
        ULONG_PTR n = tb->npages, k;
        DWORD gran;
        unsigned next = 0;
        if (!bytes) return 1;
        /* the watch reports whole pages, and a reset clears a page for every table on it, so only
           rows that start on a page are watched: any other base is diffed whole */
        if (tb->unwatched || ((size_t)base & 0xFFFu) ||
            GetWriteWatch(WRITE_WATCH_FLAG_RESET, (PVOID)base, bytes, tb->pages, &n, &gran)) {
            if (!tb->unwatched)
                tagpu_logf("recorder: %s is not write-watched: it is diffed whole each time",
                           d->name);
            tb->unwatched = 1;
            return table_whole(r, L, tb, rows) ? 1 : 0;
        }
        r->pages_now += (unsigned)n;
        if (whole) return table_whole(r, L, tb, rows) ? 1 : 0;
        for (k = 0; k < n; k++) {
            unsigned lo = (unsigned)((const unsigned char*)tb->pages[k] - base);
            unsigned a = lo / d->stride, b = (lo + gran + d->stride - 1) / d->stride;
            if (a < next) a = next;
            if (b > old) b = old;
            if (a < b && !rows_emit(r, L, tb, a, b)) return 0;
            if (b > next) next = b;
        }
        return rows_emit(r, L, tb, old, rows) ? 1 : 0;
    }
    if (whole) return table_whole(r, L, tb, rows) ? 1 : 0;
    if (!rows_moved(r, L, tb, tb->raw ? tb->raw : tb->shadow, old)) return 0;
    return rows_emit(r, L, tb, old, rows) ? 1 : 0;
}

/* 1 captured, 0 the ring is full, -1 a table's shadow could not grow */
static int cap_tables(Rec* r, const Level* L)
{
    unsigned t;
    r->pages_now = 0;
    for (t = 0; t < r->ntab; t++) {
        int k = cap_table(r, L, &r->tab[t]);
        if (k <= 0) return k;
    }
    return 1;
}

/* The rotating check: fresh images, straight from engine memory, of the next thirtieth of the unit
   slots with a live unit's two order lists, one player and the next VERIFY_TABLE bytes of the
   declared tables' rows, so that every unit slot is checked once every VERIFY_ROUND iterations and
   every row in turn. The writer compares them with its own copy, which only the ring has built.
   0 when the ring is full, -1 when a list cannot be read (as cap_orders). */
static int cap_verify(Rec* r, const Level* L)
{
    unsigned k, per = (L->nslots - 1 + VERIFY_ROUND - 1) / VERIFY_ROUND, total = 0, budget, skips;
    unsigned img[IMG_DWORDS];
    for (k = 0; k < per; k++) {
        unsigned short pre[2];
        unsigned list, n;
        int live, owned;
        if (++r->vslot >= L->nslots) r->vslot = 1;
        live = unit_live(L, r->vslot);
        pre[0] = (unsigned short)r->vslot;
        pre[1] = (unsigned short)live;
        if (live) unit_image(L, r->vslot, img);
        if (!ring_put(r, RK_VERIFY_UNIT, pre, 4, img, live ? REC_UNIT_IMAGE : 0)) return 0;
        owned=live ? capture_lists(r,L,r->vslot) : 0;
        if (owned<0) { olist_fail(r->vslot,0,OL_REMOTE_OWNER); return -1; }
        for (list = 0; owned && list < 2; list++) {
            int why = olist_read(L, r->vslot, list, r->oscratch, &n, NULL);
            if (why != OL_OK) { olist_fail(r->vslot, list, why); return -1; }
            if (!olist_put(r, RK_VERIFY_ORDERS, r->vslot, list, r->oscratch, n)) return 0;
        }
    }
    {
        unsigned short pre[2] = { (unsigned short)r->vplayer, 0 };
        player_image(L, r->vplayer, img);
        if (!ring_put(r, RK_VERIFY_PLAYER, pre, 4, img, REC_PLAYER_DWORDS * 4)) return 0;
        r->vplayer = (r->vplayer + 1) % REC_PLAYERS;
    }
    for (k = 0; k < r->ntab; k++) total += r->tab[k].size;
    budget = total < VERIFY_TABLE ? total : VERIFY_TABLE;
    /* whole rows, at most VERIFY_CHUNK bytes a record; each record takes at least one row off
       the budget, and an empty table is passed over, at most once each round */
    for (skips = 0; budget && skips <= r->ntab; ) {
        Table* tb = &r->tab[r->vtab];
        const SimDesc* d = tb->d;
        unsigned bytes = tb->size, n, row;
        const unsigned char* base = tb->base;
        unsigned char* at;
        if (r->voff >= bytes) {
            r->vtab = (r->vtab + 1) % r->ntab;
            r->voff = 0;
            skips++;
            continue;
        }
        n = (budget < VERIFY_CHUNK ? budget : VERIFY_CHUNK) / d->stride;
        if (!n) n = 1;
        if (r->voff + n * d->stride > bytes) n = (bytes - r->voff) / d->stride;
        at = ring_take(r, 8 + n * d->stride);
        if (!at) return 0;
        {
            unsigned short ix = (unsigned short)tb->index, z = 0;
            memcpy(at + 4, &ix, 2);
            memcpy(at + 6, &z, 2);
            memcpy(at + 8, &r->voff, 4);
        }
        for (row = 0; row < n; row++)
            row_image(L, d, base + r->voff + (size_t)row * d->stride,
                      at + 12 + (size_t)row * d->stride);
        ring_commit(r, at, RK_VERIFY_TABLE, 8 + n * d->stride);
        r->voff += n * d->stride;
        budget -= n * d->stride < budget ? n * d->stride : budget;
    }
    return 1;
}

/* ---- the globals and the projectiles -------------------------------------------------------- */

/* THE GLOBALS AND THE PROJECTILES (the slice note's S3b).

   THE GLOBALS are the fields of the main block and .data that replay-globals.tsv lists, read into
   one image (tagpu_replay_globals.h): each slot at its dword, its bits outside its rows' masks
   zero. The generator checks every main slot inside the main block's REC_MAIN_BYTES and every data
   slot inside .data, so no read leaves either: the main block lives for the process (0x41D920
   allocates it, once, and nothing frees it) and .data is the image's own section. The image goes
   whole at the first iteration and as a delta of the dwords that changed after it.

   THE PROJECTILES are the pool *(main+0x141F7), TAGPU_LIM_PROJ records of 0x6B bytes (the
   allocation 0x499A30, which the limits table sizes whole or the process ends: tagpu_limits.h),
   and its count main+0x141F3. The count is DATA: one past the records ends the recording
   (REC_END_PROJ), as does a pool that is not the one the recording began with, whose records
   the shadows and the quarry IDs describe. A record is imaged through the layout's proj rows:
   every byte a value but the four pointers, each its table's ID by arithmetic, never a
   dereference.
   WHICH RECORDS: the written extent [0, hw). The allocation zeroes the pool (0x499A55), a record
   is written only at the count -- an append, then count++ -- or by the compaction 0x49AE20 below
   the old count, and every record written holds a non-NULL weapon at +0x00 (the init 0x49C740
   stores it at 0x49C752, and each append's only success path ends in the init: 0x49C9C0's at
   0x49CA32, the six other live builders' likewise; a burst copy copies a whole template, the
   compaction whole records). So the records ever written are [0, peak), peak the highest the count
   has been this level, and every record past them is zero. The count can peak inside a step and
   fall back before the next capture (the appends, then the compaction at the tick's end), so the
   extent is found by scanning on from the last hw while +0x00 is non-NULL, bounded by the pool:
   hw = max(count, that slot) -- exact, and usually one read. A record below hw goes out when its
   bytes moved since it was last imaged: whole the first time it is in the extent, else as a delta
   of its image unless that is no smaller; the count and hw (RK_PROJ_HEAD) when either changed.
   The stream codec's pool frame relies on this set (tagpu_reccodec.c, pool_check): an
   iteration's projectile records are one head at most, which never lowers hw, and the slots
   below hw whose image changed, ascending, each once, each body the one this rule makes; it
   declines any other set, and that block is written as records. */
static const unsigned char* global_at(const char* ta, const ReplayGlobalSlot* g)
{
    return g->where == RG_MAIN ? (const unsigned char*)ta + g->offset
                               : (const unsigned char*)(size_t)DATA_BEGIN + g->offset;
}

static void globals_image(const char* ta, unsigned* img)
{
    unsigned i;
    memset(img, 0, REC_GLOBALS_DWORDS * 4);
    for (i = 0; i < REC_GLOBALS_SLOTS; i++) {
        const ReplayGlobalSlot* g = &tagpu_replay_globals[i];
        if (g->size <= 4) {
            unsigned v = 0;
            memcpy(&v, global_at(ta, g), g->size);
            img[g->dword] = v & (g->write | g->hold | g->react);
        } else {
            memcpy(img + g->dword, global_at(ta, g), g->size);   /* one row: every byte */
        }
    }
}

/* 1 captured, 0 the ring is full */
static int cap_globals(Rec* r, const char* ta)
{
    unsigned img[REC_GLOBALS_DWORDS], i;
    globals_image(ta, img);
    if (r->first) {
        if (!ring_put(r, RK_GLOBALS, NULL, 0, img, sizeof img)) return 0;
    } else {
        unsigned char bits[REC_GLOBALS_DELTA_HEAD] = { 0 }, * at;
        unsigned k = 0, n = 0;
        for (i = 0; i < REC_GLOBALS_DWORDS; i++)
            if (img[i] != r->gshadow[i]) { bits[i >> 3] |= (unsigned char)(1u << (i & 7)); n++; }
        if (n) {
            at = ring_take(r, REC_GLOBALS_DELTA_HEAD + 4 * n);
            if (!at) return 0;
            memcpy(at + 4, bits, sizeof bits);
            for (i = 0; i < REC_GLOBALS_DWORDS; i++)
                if (img[i] != r->gshadow[i])
                    memcpy(at + 4 + REC_GLOBALS_DELTA_HEAD + 4 * k++, &img[i], 4);
            ring_commit(r, at, RK_GLOBALS_DELTA, REC_GLOBALS_DELTA_HEAD + 4 * n);
        }
    }
    memcpy(r->gshadow, img, sizeof img);
    /* the rotating check's: once each VERIFY_ROUND iterations, the image read afresh */
    if (r->iterations % VERIFY_ROUND == 0) {
        globals_image(ta, img);
        if (!ring_put(r, RK_VERIFY_GLOBALS, NULL, 0, img, sizeof img)) return 0;
    }
    return 1;
}

/* a record's image: its 0x6B bytes and a zero pad, the pointers as IDs */
static void proj_image(const Level* L, const unsigned char* rec, unsigned* img)
{
    unsigned char raw[REC_PROJ_IMAGE];
    memcpy(raw, rec, REC_PROJ_BYTES);
    raw[REC_PROJ_BYTES] = 0;
    image(L, raw, REC_PROJ_DWORDS, s_jmask, IMG_PROJ, img);
}

/* The written extent from `from`: the first record at or after it whose weapon is NULL, or the
   pool's end, and never below the count (*The globals and the projectiles*). */
static unsigned proj_extent(const unsigned char* pool, unsigned from, unsigned count)
{
    unsigned hw = from;
    for (; hw < TAGPU_LIM_PROJ; hw++) {
        unsigned weapon;
        memcpy(&weapon, pool + (size_t)hw * REC_PROJ_BYTES, 4);
        if (!weapon) break;
    }
    return hw < count ? count : hw;
}

/* 1 captured, 0 the ring is full, -1 the pool is not the recording's or its count is past it */
static int cap_proj(Rec* r, const Level* L)
{
    const unsigned char* pool = (const unsigned char*)L->proj;
    unsigned count, hw, i, img[REC_PROJ_DWORDS];
    if (pool != r->jpool) return -1;
    memcpy(&count, L->ta + OFF_NPROJ, 4);
    if (count > TAGPU_LIM_PROJ) return -1;
    hw = proj_extent(pool, r->jhw, count);
    if (r->first || count != r->jcount || hw != r->jhw) {
        unsigned head[2] = { count, hw };
        if (!ring_put(r, RK_PROJ_HEAD, head, sizeof head, NULL, 0)) return 0;
    }
    for (i = 0; i < hw; i++) {
        const unsigned char* rec = pool + (size_t)i * REC_PROJ_BYTES;
        unsigned char* raw = r->jraw + (size_t)i * REC_PROJ_BYTES;
        unsigned* sh = (unsigned*)(r->jshadow + (size_t)i * REC_PROJ_IMAGE);
        int fresh = i >= r->jhw;
        unsigned k, n = 0;
        if (!fresh && !memcmp(rec, raw, REC_PROJ_BYTES)) continue;
        memcpy(raw, rec, REC_PROJ_BYTES);
        proj_image(L, raw, img);
        for (k = 0; k < REC_PROJ_DWORDS; k++) n += img[k] != sh[k];
        if (!fresh && !n) continue;
        if (fresh || REC_PROJ_DELTA_HEAD + 4 * n >= 4 + REC_PROJ_IMAGE) {
            unsigned short pre[2] = { (unsigned short)i, 0 };
            if (!ring_put(r, RK_PROJ, pre, 4, img, REC_PROJ_IMAGE)) return 0;
        } else {
            unsigned char bits[REC_PROJ_DELTA_HEAD - 2] = { 0 }, * at;
            unsigned short ix = (unsigned short)i;
            unsigned j = 0;
            for (k = 0; k < REC_PROJ_DWORDS; k++)
                if (img[k] != sh[k]) bits[k >> 3] |= (unsigned char)(1u << (k & 7));
            at = ring_take(r, REC_PROJ_DELTA_HEAD + 4 * n);
            if (!at) return 0;
            memcpy(at + 4, &ix, 2);
            memcpy(at + 6, bits, sizeof bits);
            for (k = 0; k < REC_PROJ_DWORDS; k++)
                if (img[k] != sh[k]) memcpy(at + 4 + REC_PROJ_DELTA_HEAD + 4 * j++, &img[k], 4);
            ring_commit(r, at, RK_PROJ_DELTA, REC_PROJ_DELTA_HEAD + 4 * n);
        }
        memcpy(sh, img, REC_PROJ_IMAGE);
        r->jimages++;
    }
    r->jcount = count;
    r->jhw = hw;
    /* the rotating check's: the count, hw and the next records, read afresh, so that every record
       of the extent is checked once each VERIFY_ROUND iterations */
    {
        unsigned per = (hw + VERIFY_ROUND - 1) / VERIFY_ROUND, k, pre[3];
        unsigned char* at;
        if (r->vproj >= hw) r->vproj = 0;
        k = hw - r->vproj < per ? hw - r->vproj : per;
        if (k > VERIFY_CHUNK / REC_PROJ_IMAGE) k = VERIFY_CHUNK / REC_PROJ_IMAGE;
        at = ring_take(r, 12 + k * REC_PROJ_IMAGE);
        if (!at) return 0;
        pre[0] = count;
        pre[1] = hw;
        pre[2] = r->vproj;
        memcpy(at + 4, pre, 12);
        for (i = 0; i < k; i++)
            proj_image(L, pool + (size_t)(r->vproj + i) * REC_PROJ_BYTES,
                       (unsigned*)(at + 16 + (size_t)i * REC_PROJ_IMAGE));
        ring_commit(r, at, RK_VERIFY_PROJ, 12 + k * REC_PROJ_IMAGE);
        r->vproj += k;
    }
    return 1;
}

/* THE EXPLORED MAP *(main+0x14273): a u16 for each 2 x 2 cells of the feature grid, a bit a
   player (the setter 0x481930 sets 1 << [player+0x146]), REC_MAPPED_BYTES of the grid's columns
   and rows, allocated by LoadMap (0x483CF6..0x483D25) and freed only with the level. It only grows
   in play -- the setter stores 0 -> 1 after testing the bit (0x481A56, 0x481B64, 0x481CD1), and
   only the sight rebuild 0x4816A0 with Mapping on clears one -- so no iteration's state derives
   it, and the simulation reads it (the transport unload 0x47E37B, the AI's map, unit visibility
   0x465AC0 while LosType bit 1 is clear). So the recording carries it every iteration: whole at
   the first (RK_MAPPED), then the runs of bytes that changed (RK_MAPPED_RUNS), found by comparing
   the whole map with the copy the ring last carried -- one memcmp an iteration, and runs only when
   a bit was set. With Mapping off it is 0xFF everywhere from the load and never written. The map
   is the one the recording began with, at the size it began with, or the recording ends
   (REC_END_MAPPED). */
static unsigned mapped_bytes(const char* ta)
{
    unsigned w = *(const unsigned*)(ta + OFF_GRID_W), h = *(const unsigned*)(ta + OFF_GRID_H);
    return w && h && w <= 0xFFFF && h <= 0xFFFF ? REC_MAPPED_BYTES(w, h) : 0;
}

/* the map whole, as RK_MAPPED records from offset 0 (ring, or dump when `r` is NULL) */
static int mapped_whole(Rec* r, const unsigned char* map, unsigned bytes)
{
    unsigned off;
    for (off = 0; off < bytes; off += REC_MAPPED_CHUNK) {
        unsigned n = bytes - off < REC_MAPPED_CHUNK ? bytes - off : REC_MAPPED_CHUNK;
        if (r) {
            if (!ring_put(r, RK_MAPPED, &off, 4, map + off, n)) return 0;
        } else {
            dump_rec(RK_MAPPED, &off, 4, map + off, n);
        }
    }
    return 1;
}

#define MAPPED_GAP 8                /* unchanged bytes a run bridges rather than splitting       */

/* 1 captured, 0 the ring is full, -1 the map is not the recording's */
static int cap_mapped(Rec* r, const Level* L)
{
    unsigned char* runs = r->mrunbuf;
    const unsigned char* map = *(const unsigned char* const*)(L->ta + OFF_MAPPED);
    unsigned at = 0, n = 0, changed = 0;
    if (map != r->mmap || mapped_bytes(L->ta) != r->mbytes) return -1;
    if (r->first) {
        if (!mapped_whole(r, map, r->mbytes)) return 0;
        memcpy(r->mshadow, map, r->mbytes);
        return 1;
    }
    if (!memcmp(map, r->mshadow, r->mbytes)) return 1;
    while (at < r->mbytes) {
        unsigned end, len, room;
        if (map[at] == r->mshadow[at]) { at++; continue; }
        /* a run from `at`: on while a changed byte is within MAPPED_GAP of the last */
        for (end = at + 1; end < r->mbytes; end++) {
            unsigned k, more = 0;
            if (map[end] != r->mshadow[end]) continue;
            for (k = end; k < r->mbytes && k < end + MAPPED_GAP; k++)
                if (map[k] != r->mshadow[k]) { more = 1; break; }
            if (!more) break;
        }
        while (at < end) {
            room = REC_MAPPED_RUNS - n;
            if (room < 8 + 4) {
                if (!ring_put(r, RK_MAPPED_RUNS, runs, n, NULL, 0)) return 0;
                n = 0;
                continue;
            }
            len = end - at;
            if (len > room - 8) len = (room - 8) & ~3u;
            memcpy(runs + n, &at, 4);
            memcpy(runs + n + 4, &len, 4);
            memcpy(runs + n + 8, map + at, len);
            n += 8 + len;
            while (n & 3) runs[n++] = 0;
            memcpy(r->mshadow + at, map + at, len);
            changed += len;
            at += len;
        }
    }
    if (n && !ring_put(r, RK_MAPPED_RUNS, runs, n, NULL, 0)) return 0;
    r->mruns++;
    r->mrun_bytes += changed;
    return 1;
}

/* ---- the perspective ------------------------------------------------------------------------ */

/* THE PERSPECTIVE of the human seat a skirmish commands (tagpu_recpov.h; the plan,
   demo-recorder-perspective-streams.md): its camera and cursor, and its selection, at the capture
   point. None of it is simulation state: the simulation reads none of these records, and the
   copies below are the recorder's own.
   THE ORDERING (E1-E3) that makes the capture point read this frame's values: IdleTick 0x499890
   copies the frame's one mouse record into main+0x2C76 and calls the mode-6 handler 0x499200
   (0x499A1C); the handler fills the world point main+0x2CAA and the region bits main+0x2CC6
   through 0x498DA0 (0x499221), runs any click action, and then calls GameFrame 0x496790
   (0x4995B8) on every path, whose tick loop 0x495490 reaches this capture point (B2, 0x4954ED).
   So the world point is the one this frame's handler stored, and the scroll target is what the
   last draw's apply and this frame's stepper 0x41CA10 (inside the earlier ticks) left; the scroll
   poll 0x41CE90 runs after the ticks and lands in the next capture.
   ONE THREAD (E8): every field read here is written by game-thread code. The mouse thread
   0x4C2990 writes only the graphics object's 0x51F4B6 and 0x51F4D6 (replay-globals.tsv rows
   cursorpos and cursordrawn), and nothing here reads either. */
#define OFF_SCROLL_X   0x14327      /* i32: the scroll target, where the camera is heading        */
#define OFF_SCROLL_Y   0x1432B
#define OFF_VIEW_W     0x37E37      /* i32: the 1x view's width and height                        */
#define OFF_VIEW_H     0x37E3B
#define OFF_POINT_X    0x2CAC       /* i16: the integer halves of the world point main+0x2CAA's
                                       16.16 x, height and z (DrawGameScreen reads them as words,
                                       0x468DC4..0x468DD2)                                     */
#define OFF_POINT_H    0x2CB0
#define OFF_POINT_Z    0x2CB4
#define OFF_REGION     0x2CC6       /* u8: bit 0 the minimap, bit 1 the world viewport (E5)       */
#define OFF_ORDER      0x2CC3       /* u8: the armed order                                       */
#define OFF_CURSOR_IX  0x2CBE       /* u8: the cursor index (0x49925D, 0x4992AD)                  */
#define OFF_ITYPE      0x37EFA      /* u32: the Interface Type (0x499352, 0x499567)                */
#define PL_BLOCKFIRST  0x67         /* the player's unit block, first and last slot's address,    */
#define PL_BLOCKLAST   0x6B         /*   inclusive (E9)                                           */
#define U_SELECTED     0x10u        /* +0x110 bit 4, which the destructor clears (0x486DE8)        */

/* The sample this capture point would send, into `p`, for `player` (0xFF in a contribution) and
   a sampler `every` ticks apart; 0 when the view's size is no view's. */
static int pov_sample(const char* ta, unsigned player, unsigned every, RecPov* p)
{
    int w = *(const int*)(ta + OFF_VIEW_W), h = *(const int*)(ta + OFF_VIEW_H);
    unsigned seq, centre, epoch, region = (unsigned char)ta[OFF_REGION];
    int dx, dy;
    float level;
    if (w < 1 || w > (int)REC_POV_VIEW_MAX || h < 1 || h > (int)REC_POV_VIEW_MAX) return 0;
    tagpu_zoom_applied(&seq, &dx, &dy, &level, &epoch, &centre);
    if (!(level >= TAGPU_ZOOM_FLOOR_LO)) level = TAGPU_ZOOM_FLOOR_LO;
    if (level > TAGPU_ZOOM_MAX) level = TAGPU_ZOOM_MAX;
    memset(p, 0, sizeof *p);
    p->player = (uint8_t)player;
    p->every = (uint8_t)every;
    p->flags = (uint8_t)(((region & 2) ? REC_POV_WORLD : 0) | ((region & 1) ? REC_POV_MINIMAP : 0) |
                         (tagpu_zoom_cut_latched() ? REC_POV_CUT : 0));
    p->view_w = (uint16_t)w;
    p->view_h = (uint16_t)h;
    p->zoom = (uint32_t)(level * 65536.0f + 0.5f);
    /* unsigned, so a target the clamps never produce wraps rather than overflows */
    p->cam_x = (int32_t)(*(const uint32_t*)(ta + OFF_SCROLL_X) + (uint32_t)(w / 2));
    p->cam_y = (int32_t)(*(const uint32_t*)(ta + OFF_SCROLL_Y) + (uint32_t)(h / 2));
    p->cur_x = *(const int16_t*)(ta + OFF_POINT_X);
    p->cur_h = *(const int16_t*)(ta + OFF_POINT_H);
    p->cur_z = *(const int16_t*)(ta + OFF_POINT_Z);
    return 1;
}

/* The seat's live selected units, ascending, into `out`; their count, or -1 when the walk is
   refused. THE BOUND, the one tagpu_patches.c's player_units rests on: the block's first and last
   unit (the player record's +0x67, +0x6B) are slots of the unit array -- inside [begin, the last
   slot], whose count level_read checked against the array's own last-slot pointer -- aligned to
   its 0x118-byte stride and in order, and the block holds at most REC_SEL_MAX of them and at most
   the units a player may have, the readers' bound on a selection's total. Each slot
   is then an index below nslots by arithmetic, and the births column holds nslots rows at least
   (mp_births). A unit is read only at its own slot, during play, on this thread. */
static int sel_walk(const Level* L, unsigned player, unsigned each, const unsigned* birth,
                    RecSelEntry* out)
{
    const char* rec = L->ta + OFF_PLAYERS + player * PL_STRIDE;
    const char* first = *(const char* const*)(rec + PL_BLOCKFIRST);
    const char* last = *(const char* const*)(rec + PL_BLOCKLAST);
    const char* end = L->begin + (size_t)(L->nslots - 1) * REC_UNIT_BYTES;
    unsigned s, s0, s1;
    int n = 0;
    if (first < L->begin || last > end || first > last ||
        (size_t)(first - L->begin) % REC_UNIT_BYTES || (size_t)(last - L->begin) % REC_UNIT_BYTES)
        return -1;
    s0 = (unsigned)((size_t)(first - L->begin) / REC_UNIT_BYTES);
    s1 = (unsigned)((size_t)(last - L->begin) / REC_UNIT_BYTES);
    if (!s0 || s1 - s0 >= REC_SEL_MAX || s1 - s0 >= each || !birth) return -1;
    for (s = s0; s <= s1; s++) {
        unsigned state = *(const unsigned*)(L->begin + (size_t)s * REC_UNIT_BYTES + U_STATE);
        if ((state & U_ALIVE) && (state & U_SELECTED)) {
            out[n].slot = (uint16_t)s;
            out[n].birth = birth[s];
            n++;
        }
    }
    return n;
}

/* The selection changed other than by a death: the last record's `nlast` entries whose unit is
   still live with the same birth differ from the walk's. A death alone leaves the two equal, so a
   battle does not resend the set each tick. The last record's slots are the walk's of an earlier
   capture point, inside the same block, so below nslots. */
static int sel_changed(const RecSelEntry* last, unsigned nlast, const Level* L,
                       const unsigned* birth, const RecSelEntry* now, unsigned n)
{
    unsigned i, k = 0;
    for (i = 0; i < nlast; i++) {
        const RecSelEntry* e = &last[i];
        unsigned state = *(const unsigned*)(L->begin + (size_t)e->slot * REC_UNIT_BYTES + U_STATE);
        if (!(state & U_ALIVE) || birth[e->slot] != e->birth) continue;
        if (k == n || now[k].slot != e->slot || now[k].birth != e->birth) return 1;
        k++;
    }
    return k != n;
}

/* The seat's camera and cursor, at most every REC_POV_EVERY ticks and only when the sample differs
   from the last one sent; then its selection, every capture point, when it changed. The seat is
   the controlled player when a human controls it (+0x73 == 1). 0 when the ring is full. */
static int cap_pov(Rec* r, const Level* L, int tick)
{
    unsigned p = (unsigned char)L->ta[OFF_CONTROLLED];
    const unsigned* birth;
    RecPov pov;
    int n;
    if (r->mode != MODE_SKIRMISH || p >= REC_PLAYERS ||
        (unsigned char)L->ta[OFF_PLAYERS + p * PL_STRIDE + PL_CONTROLLER] != 1)
        return 1;
    if ((!r->pov_in[p] || (unsigned)tick - r->pov_tick[p] >= REC_POV_EVERY) &&
        pov_sample(L->ta, p, REC_POV_EVERY, &pov) &&
        (!r->pov_in[p] || memcmp(&pov, &r->pov[p], sizeof pov))) {
        if (!ring_put(r, RK_POV, &pov, sizeof pov, NULL, 0)) return 0;
        if (pov.flags & REC_POV_CUT) tagpu_zoom_cut_clear();
        r->pov[p] = pov;
        r->pov_tick[p] = (unsigned)tick;
        r->pov_in[p] = 1;
    }
    birth = mp_births(L);
    n = sel_walk(L, p, r->each, birth, r->selnow);
    if (n < 0) {
        if (!r->sel_refused)
            tagpu_logf("recorder: player %u's selection is not recorded at GameTime %d: its unit "
                       "block is not a run of at most %u slots of the array, or the births column "
                       "is missing", p, tick, r->each < REC_SEL_MAX ? r->each : REC_SEL_MAX);
        r->sel_refused = 1;
    } else if (sel_changed(r->sel[p], r->nsel[p], L, birth, r->selnow, (unsigned)n)) {
        RecSel head;
        head.player = (uint8_t)p;
        head.flags = REC_SEL_BEGIN | REC_SEL_END;
        head.total = head.count = (uint16_t)n;
        head.first = 0;
        if (!ring_put(r, RK_SELECT, &head, sizeof head, r->selnow, (unsigned)n * sizeof(RecSelEntry)))
            return 0;
        memcpy(r->sel[p], r->selnow, (size_t)n * sizeof(RecSelEntry));
        r->nsel[p] = (unsigned short)n;
    }
    return 1;
}

/* the first envelope of each perspective kind an origin publishes here or the channel delivers */
static void mp_pov_log(const RecMpHeader* h, unsigned tick, const char* where)
{
    static const char* const what[] = { "camera sample", "click", "selection" };
    unsigned row, k = h->kind - RECMP_POV;
    for (row = 0; row < s_mp_roster.count; row++)
        if (s_mp_roster.actor[row].origin == h->origin) break;
    if (row == s_mp_roster.count || k > 2 || (s_mp_pov_seen[row] & (1u << k))) return;
    s_mp_pov_seen[row] |= (unsigned char)(1u << k);
    tagpu_logf("recmp: %s %s ID %u source tick %u seq %u applied tick %u, %u bytes",
               where, what[k], h->origin, h->tick, h->sequence, tick,
               h->bytes - (unsigned)sizeof *h);
}

static int mp_pov_send(unsigned origin, unsigned kind, unsigned tick, const void* body,
                       unsigned bytes)
{
    RecMpHeader header;
    if (!tagpu_recmp_send_from(s_mp_channel, origin, kind, tick, body, bytes, &header) ||
        !tagpu_recmp_pov_put(s_mp_pov, s_mp_seats, &header, body, bytes, tick)) return 0;
    mp_pov_log(&header, tick, "local");
    return 1;
}

static int mp_select_emit(void* ctx, unsigned origin, const void* body, unsigned bytes)
{
    return mp_pov_send(origin, RECMP_SELECT, *(const unsigned*)ctx, body, bytes);
}

/* THE PERSPECTIVE of each local actor a human controls (+0x73 == 1), as its contributions
   RECMP_POV and RECMP_SELECT (the plan's *Multiplayer*): what cap_pov takes for a skirmish's seat,
   with cap_pov's ORDERING and ONE THREAD, at this capture point after the explored map. A camera
   sample goes at most every RECMP_POV_EVERY ticks and only when it changed, and is skipped while
   the transmit queue has fewer than RECMP_POV_ROOM free slots (tagpu_recmp_pov_due): the room can
   only grow before the publication, since this thread is the queue's only producer
   (tagpu_recmp_room). A selection is reliable: it goes whole, as one transaction, whenever it
   changed other than by a death. The BOUND is sel_walk's, under the roster's units per player;
   and every slot the walk names must lie in the actor's own roster block, the block the readers
   hold a selection to, or the contribution is refused. 0 refuses it. */
static int mp_pov_capture(const Level* L, unsigned tick)
{
    const unsigned* birth = mp_births(L);
    unsigned seat, i;
    for (seat = 0; seat < REC_PLAYERS; seat++) {
        const char* player = L->ta + OFF_PLAYERS + seat * PL_STRIDE;
        const RecMpSeat* actor = NULL;
        RecMpSelectState last;
        RecPov pov;
        unsigned origin, nlast;
        int n;
        if ((unsigned char)player[PL_CONTROLLER] != 1) continue;
        memcpy(&origin, player + 4, sizeof origin);
        for (i = 0; i < s_mp_roster.count; i++)
            if (s_mp_roster.actor[i].origin == origin) actor = &s_mp_roster.actor[i];
        if (!actor || actor->seat != seat) return 0;
        if (pov_sample(L->ta, RECMP_POV_PLAYER, RECMP_POV_EVERY, &pov)) {
            int due = tagpu_recmp_pov_due(s_mp_pov, origin, &pov, tick, tagpu_recmp_room(s_mp_channel));
            if (due < 0 || (due && !mp_pov_send(origin, RECMP_POV, tick, &pov, sizeof pov)))
                return 0;
            if (due && (pov.flags & REC_POV_CUT)) tagpu_zoom_cut_clear();
        }
        n = sel_walk(L, seat, s_mp_roster.each, birth, s_mp_sel_now);
        if (n < 0) {
            tagpu_logf("recmp: player %u's selection cannot be walked at tick %u: its unit block is "
                       "not a run of at most %u slots of the array, or the births column is missing",
                       seat, tick, s_mp_roster.each < REC_SEL_MAX ? s_mp_roster.each : REC_SEL_MAX);
            return 0;
        }
        for (i = 0; i < (unsigned)n; i++)
            if (s_mp_sel_now[i].slot < actor->first || s_mp_sel_now[i].slot > actor->last) {
                tagpu_logf("recmp: player %u selects slot %u at tick %u, outside its block %u..%u",
                           seat, s_mp_sel_now[i].slot, tick, actor->first, actor->last);
                return 0;
            }
        nlast = tagpu_recmp_pov_select(s_mp_pov, origin, &last, s_mp_sel_last, REC_SEL_MAX) ?
                last.count : 0;
        if (sel_changed(s_mp_sel_last, nlast, L, birth, s_mp_sel_now, (unsigned)n) &&
            !tagpu_recmp_select_encode(s_mp_pov, origin, s_mp_sel_now, (unsigned)n,
                                       mp_select_emit, &tick)) return 0;
    }
    return 1;
}

/* ---- the harness's dump --------------------------------------------------------------------- */

static FILE*         s_dump;
static unsigned      s_dump_raw;
static unsigned long s_dump_crc;
/* A dump armed for GameTime T is taken at the capture point of T, where the world holds iteration T
   (on a puppet host, after the replay's capture-point write), so its GameTime is exact by
   construction, whatever the game's speed or pauses. The table is the game thread's alone: the
   frame visit arms (tagpu_replay.c, the trigger), the capture point takes, the teardown wrap
   clears. It is bounded by its 32 entries, and each name by its 39 characters. */
#define DUMP_ARMED 32                      /* dumps armed at once; the trigger arms one a line */
#define DUMP_NAME  40
static struct {
    char     name[DUMP_NAME];
    unsigned at;                            /* 0: the next capture point                        */
} s_armed[DUMP_ARMED];
static unsigned s_narmed;
static void dump_features(const Level* L, const char* name);

#define DUMP_BODY_MAX 0xFFFFu       /* a record's body length is its header's u16                 */
static unsigned      s_dump_long;           /* this dump's records refused for a longer body   */
static unsigned char s_dump_stage[4 + DUMP_BODY_MAX + 3];

/* One read. The main block, .data, the explored map and the sight counters are read in place, and
   another thread writes .data while the dump runs: the engine's mouse thread 0x4C2990 takes and
   releases the tagged lock 0x52A4E8, with its owner tag 0x52A4EC, about every 33 ms and writes the
   cursor's position (0x51F4B6, 0x51F4BA, 0x51F4D6, 0x51F4DA) under it (DISASSEMBLED
   0x4C2990..0x4C2A74; MEASURED 2026-10-01: each of the 2 of 16 stock-fixture dumps whose sum
   differed from the file sums right with those 8 lock bytes in the lock's other state, and with
   nothing else changed). So each record is copied once
   into s_dump_stage, and the file and the sum both read that copy. The dump runs on the game
   thread alone, which nothing else shares the buffer with. What the copy holds of those bytes is
   whichever value it read, so two dumps of one GameTime can differ there; the recording carries
   none of them (replay-globals.tsv). THE BOUND: the buffer holds the longest body the
   header's u16 can name, and a longer one is refused and counted rather than truncated by the
   cast; the longest written today is an RK_ORDERS, 8 + 512 * 0x58 = 0xB008 bytes. */
static void dump_rec(unsigned kind, const void* pre, unsigned npre, const void* pay, unsigned npay)
{
    RecHdr h;
    unsigned body = npre + npay, n = (4 + body + 3) & ~3u;
    if (body > DUMP_BODY_MAX) {
        s_dump_long++;
        return;
    }
    h.kind = (uint16_t)kind;
    h.len = (uint16_t)body;
    memcpy(s_dump_stage, &h, 4);
    if (npre) memcpy(s_dump_stage + 4, pre, npre);
    if (npay) memcpy(s_dump_stage + 4 + npre, pay, npay);
    memset(s_dump_stage + 4 + body, 0, n - 4 - body);
    fwrite(s_dump_stage, 1, n, s_dump);
    s_dump_crc = Crc32_ComputeBuf(s_dump_crc, s_dump_stage, n);
    s_dump_raw += n;
}

/* a list's records, as olist_put makes them */
static void dump_olist(unsigned slot, unsigned list, const unsigned char* img, unsigned n)
{
    unsigned first = 0;
    do {
        unsigned char pre[8];
        unsigned short s = (unsigned short)slot, len = (unsigned short)n, f = (unsigned short)first;
        unsigned k = n - first < REC_ORDERS_CHUNK ? n - first : REC_ORDERS_CHUNK;
        memcpy(pre, &s, 2);
        pre[2] = (unsigned char)list;
        pre[3] = 0;
        memcpy(pre + 4, &len, 2);
        memcpy(pre + 6, &f, 2);
        dump_rec(RK_ORDERS, pre, 8, img + (size_t)first * REC_ORDER_IMAGE, k * REC_ORDER_IMAGE);
        first += k;
    } while (first < n);
}

/* The globals and the pool as a dump's records, read as the capture reads them. A dump is taken on
   a puppet host too, which records nothing, so the extent is scanned from the pool's first record:
   the same hw the capture's scan reaches, since every record below the peak holds a weapon. */
static void dump_globals_proj(const Level* L, const char* name)
{
    unsigned img[REC_GLOBALS_DWORDS > REC_PROJ_DWORDS ? REC_GLOBALS_DWORDS : REC_PROJ_DWORDS];
    unsigned head[2], i;
    const unsigned char* pool = (const unsigned char*)L->proj;
    globals_image(L->ta, img);
    dump_rec(RK_GLOBALS, NULL, 0, img, REC_GLOBALS_DWORDS * 4);
    if (!pool) {
        tagpu_logf("recorder: dump %s: the level has no projectile pool: the dump leaves it out",
                   name);
        return;
    }
    memcpy(&head[0], L->ta + OFF_NPROJ, 4);
    head[1] = proj_extent(pool, 0, head[0] < TAGPU_LIM_PROJ ? head[0] : TAGPU_LIM_PROJ);
    dump_rec(RK_PROJ_HEAD, head, sizeof head, NULL, 0);
    for (i = 0; i < head[1]; i++) {
        unsigned short pre[2] = { (unsigned short)i, 0 };
        proj_image(L, pool + (size_t)i * REC_PROJ_BYTES, img);
        dump_rec(RK_PROJ, pre, 4, img, REC_PROJ_IMAGE);
    }
}

/* Each player record's sight counters whole, as RK_SIGHT records, for `tarec compare-dumps`: what
   a seek's sight reset and refill rest on, and no other record carries them. After each, the
   record's wide counters as RK_SIGHTW records when allied sight keeps them (tagpu_allysight.h):
   SIM_REBUILT, so a dump is where the harness compares them, and where u8 = min(W, 255) is
   checked.
   THE BOUND: read within the block the player init allocated at the size it stored beside it
   (+0x88 at 0x464866, the block at 0x46487B, NULL when the allocation failed).
   THE LIFETIME: the level's teardown 0x464A00 frees every record's block and stores NULL and 0
   in the pointer and the size (0x464A24..0x464A38; DISASSEMBLED). The init, the teardown and the
   dump all run on the game thread, so a record outside the level reads as NULL and 0, and nothing
   is freed under the read. */
static void dump_sight(const char* ta)
{
    unsigned p, off, cells;
    const uint32_t* wide;
    for (p = 0; p < REC_PLAYERS; p++) {
        const char* rec = ta + OFF_PLAYERS + (size_t)p * PL_STRIDE;
        const unsigned char* cnt = *(const unsigned char* const*)(rec + PL_SIGHT);
        unsigned len = *(const unsigned*)(rec + PL_SIGHTLEN);
        if (!cnt) continue;
        for (off = 0; off < len; off += REC_IMAGE_CHUNK) {
            unsigned char pre[8];
            unsigned n = len - off < REC_IMAGE_CHUNK ? len - off : REC_IMAGE_CHUNK;
            pre[0] = (unsigned char)p;
            pre[1] = pre[2] = pre[3] = 0;
            memcpy(pre + 4, &off, 4);
            dump_rec(RK_SIGHT, pre, 8, cnt + off, n);
        }
        wide = tagpu_allysight_wide(p, &cells);
        if (!wide) continue;
        for (off = 0; off < cells; off += REC_IMAGE_CHUNK / 4) {
            unsigned char pre[8];
            unsigned n = cells - off < REC_IMAGE_CHUNK / 4 ? cells - off : REC_IMAGE_CHUNK / 4;
            pre[0] = (unsigned char)p;
            pre[1] = pre[2] = pre[3] = 0;
            memcpy(pre + 4, &off, 4);
            dump_rec(RK_SIGHTW, pre, 8, wide + off, n * 4);
        }
    }
}

/* The main block and .data whole, as RK_IMAGE records, for `tarec compare --images`: both are
   mapped for the process's life (the head of *The globals and the projectiles*). */
static void dump_images(const char* ta)
{
    unsigned which, off;
    for (which = 0; which < 2; which++) {
        const unsigned char* base = which ? (const unsigned char*)(size_t)DATA_BEGIN
                                          : (const unsigned char*)ta;
        unsigned bytes = which ? REC_DATA_BYTES : REC_MAIN_BYTES;
        for (off = 0; off < bytes; off += REC_IMAGE_CHUNK) {
            unsigned char pre[8];
            unsigned n = bytes - off < REC_IMAGE_CHUNK ? bytes - off : REC_IMAGE_CHUNK;
            pre[0] = (unsigned char)which;
            pre[1] = pre[2] = pre[3] = 0;
            memcpy(pre + 4, &off, 4);
            dump_rec(RK_IMAGE, pre, 8, base + off, n);
        }
    }
}

/* The live world's images as a stored RB_SNAPSHOT: what the recording must read back to at this
   GameTime, and the two images whole after it. Before it, a stored RB_HEADER with the format, the
   build, the globals list's hash and the tables, so that a dump taken by another build than the
   recording's (a playing, D8) is read with its own table names. Written on the game thread, which
   is tooling's price: a dump is the harness's. */
static void dump_counts(void);

static int dump_write(const Level* L, int tick, const char* name, int frame)
{
    char path[MAX_PATH];
    RecBlock b;
    unsigned slot, i, img[IMG_DWORDS], n = tagpu_simreg_count();
    static unsigned char rb[SPAN_MAX];
    static unsigned char hb[HEADER_MAX];
    Tlv t;
    long at;
    const SimDesc* wide = table_too_wide();
    unsigned char* lists;
    if (wide) {
        tagpu_logf("recorder: dump %s refused: %s has rows past %u bytes", name, wide->name,
                   SPAN_MAX);
        return 0;
    }
    t.b = hb;
    t.n = 0;
    t.cap = sizeof hb;
    t.full = 0;
    if (frame >= 0) {
        char map[64];
        FILETIME now;
        map_stem(L->ta, map, sizeof map);
        GetSystemTimeAsFileTime(&now);
        header_build(L, tick, map, &now, NULL, NULL, &t);
        tlv_u32(&t, RT_FRAME, (unsigned)frame);
    } else {
        tlv_u32(&t, RT_FORMAT, REC_FORMAT);
        tlv(&t, RT_BUILD, GIT_COMMIT, (unsigned)strlen(GIT_COMMIT));
        tlv(&t, RT_GLOBALS, TAGPU_REPLAY_GLOBALS_SHA256, (unsigned)strlen(TAGPU_REPLAY_GLOBALS_SHA256));
    }
    {
        unsigned v[2] = { s_dllBase, s_dllSize };
        tlv(&t, RT_DLL, v, 8);
    }
    for (i = 0; i < n; i++) {
        const SimDesc* d = tagpu_simreg_at(i);
        if (d && table_recorded(d)) {
            table_entry(&t, i, d, tagpu_simreg_layout_hash(d));
            table_fields(&t, i, d);
        }
    }
    if (t.full) {
        tagpu_logf("recorder: dump %s refused: its header does not fit in %u bytes", name, t.cap);
        return 0;
    }
    lists = (unsigned char*)VirtualAlloc(NULL, ORD_SCRATCH, MEM_COMMIT | MEM_RESERVE,
                                         PAGE_READWRITE);
    if (!lists) { tagpu_logf("recorder: dump %s: no memory for the order lists", name); return 0; }
    CreateDirectoryA("replays", NULL);
    snprintf(path, sizeof path, "replays\\dump-%s.bin", name);
    s_dump = fopen(path, "wb");
    if (!s_dump) {
        tagpu_logf("recorder: dump %s: cannot write %s", name, path);
        VirtualFree(lists, 0, MEM_RELEASE);
        return 0;
    }
    fwrite(REC_MAGIC, 1, 8, s_dump);
    memset(&b, 0, sizeof b);
    b.magic = REC_BLOCK_MAGIC;
    b.kind = RB_HEADER;
    b.flags = RBF_STORED;
    b.first = b.last = (uint32_t)tick;
    b.raw = b.packed = t.n;
    b.crc_body = (uint32_t)Crc32_ComputeBuf(0, hb, t.n);
    b.crc_head = (uint32_t)Crc32_ComputeBuf(0, &b, 28);
    fwrite(&b, sizeof b, 1, s_dump);
    fwrite(hb, 1, t.n, s_dump);
    at = ftell(s_dump);
    memset(&b, 0, sizeof b);
    fwrite(&b, sizeof b, 1, s_dump);                  /* rewritten once the body is known */
    s_dump_raw = 0;
    s_dump_crc = 0;
    s_dump_long = 0;
    dump_rec(RK_TICK, &tick, 4, NULL, 0);
    for (slot = 1; slot < L->nslots; slot++) {
        unsigned short pre[2] = { (unsigned short)slot, 0 };
        unsigned list, k;
        if (!unit_live(L, slot)) continue;
        unit_image(L, slot, img);
        dump_rec(RK_UNIT, pre, 4, img, REC_UNIT_IMAGE);
        for (list = 0; list < 2; list++) {
            int why = olist_read(L, slot, list, lists, &k, NULL);
            if (why != OL_OK) {
                tagpu_logf("recorder: dump %s: slot %u's %s list cannot be read (%d): the dump "
                           "leaves it out", name, slot, list ? "sub" : "main", why);
                continue;
            }
            if (k) dump_olist(slot, list, lists, k);
        }
    }
    for (i = 0; i < REC_PLAYERS; i++) {
        unsigned short pre[2] = { (unsigned short)i, 0 };
        unsigned char v[4];
        player_image(L, i, img);
        dump_rec(RK_PLAYER, pre, 4, img, REC_PLAYER_DWORDS * 4);
        v[0] = (unsigned char)i;
        v[1] = (unsigned char)L->ta[OFF_PLAYERS + i * PL_STRIDE + PL_CONTROLLER];
        v[2] = v[3] = 0;
        dump_rec(RK_CONTROLLER, v, 4, NULL, 0);
    }
    {
        unsigned char v[4];
        v[0] = (unsigned char)L->ta[OFF_CONTROLLED];
        v[1] = (unsigned char)L->ta[OFF_VIEWED];
        v[2] = v[3] = 0;
        dump_rec(RK_VIEWER, v, 4, NULL, 0);
    }
    for (i = 0; i < n; i++) {
        const SimDesc* d = tagpu_simreg_at(i);
        unsigned bytes, off;
        unsigned char pre[8];
        unsigned short ix = (unsigned short)i, z = 0;
        const unsigned char* base;
        if (!d || !table_recorded(d)) continue;
        base = table_rows(d, &bytes);
        if ((d->flags & SIMD_HEAP) && bytes > heap_limit(base))
            bytes = heap_limit(base) - heap_limit(base) % d->stride;
        memcpy(pre, &ix, 2);
        memcpy(pre + 2, &z, 2);
        memcpy(pre + 4, &bytes, 4);
        dump_rec(RK_TABLE_SIZE, pre, 8, NULL, 0);
        for (off = 0; off < bytes; off += d->stride) {
            row_image(L, d, base + off, rb);
            memcpy(pre + 4, &off, 4);
            dump_rec(RK_TABLE_SPAN, pre, 8, rb, d->stride);
        }
    }
    dump_features(L, name);
    dump_globals_proj(L, name);
    {
        const unsigned char* map = *(const unsigned char* const*)(L->ta + OFF_MAPPED);
        if (map && mapped_bytes(L->ta)) mapped_whole(NULL, map, mapped_bytes(L->ta));
        else tagpu_logf("recorder: dump %s: the level has no explored map: the dump leaves it out",
                        name);
    }
    dump_sight(L->ta);
    dump_images(L->ta);
    dump_counts();
    b.magic = REC_BLOCK_MAGIC;
    b.kind = RB_SNAPSHOT;
    b.flags = RBF_STORED;
    b.first = b.last = (uint32_t)tick;
    b.raw = b.packed = s_dump_raw;
    b.crc_body = (uint32_t)s_dump_crc;
    b.crc_head = (uint32_t)Crc32_ComputeBuf(0, &b, 28);
    fseek(s_dump, at, SEEK_SET);
    fwrite(&b, sizeof b, 1, s_dump);
    fclose(s_dump);
    s_dump = NULL;
    VirtualFree(lists, 0, MEM_RELEASE);
    if (frame >= 0)
        tagpu_logf("recorder: frame dump %s at GameTime %d (iteration %d) -> %s (%u bytes of "
                   "records); %u records with a body past 0xFFFF bytes not written", name, frame,
                   tick, path, s_dump_raw, s_dump_long);
    else
        tagpu_logf("recorder: dump %s at GameTime %d -> %s (%u bytes of records); %u records with "
                   "a body past 0xFFFF bytes not written", name, tick, path, s_dump_raw,
                   s_dump_long);
    return 1;
}

/* a dump's name: 1 to DUMP_NAME-1 letters, digits, - and _ (its file is replays\dump-<name>.bin);
   its length, or 0 with a line */
static size_t dump_name(const char* name)
{
    size_t i, n = bounded_len(name, DUMP_NAME);
    if (!n || n == DUMP_NAME) {
        tagpu_logf("recorder: dump: a name of 1 to %u characters, please", DUMP_NAME - 1);
        return 0;
    }
    for (i = 0; i < n; i++)
        if (!((name[i] >= 'a' && name[i] <= 'z') || (name[i] >= 'A' && name[i] <= 'Z') ||
              (name[i] >= '0' && name[i] <= '9') || name[i] == '-' || name[i] == '_')) {
            tagpu_logf("recorder: dump: the name %.*s is not letters, digits, - and _", (int)n, name);
            return 0;
        }
    return n;
}

int tagpu_rec_dump_now(const char* name)
{
    char* ta = ta_main();
    Level L;
    int now;
    if (!dump_name(name)) return 0;
    if (!ta || !level_read(ta, &L)) {
        tagpu_logf("recorder: frame dump %s refused: no level is in play", name);
        return 0;
    }
    masks_init();
    now = *(const int*)(ta + OFF_GAMETIME);
    return dump_write(&L, now + 1, name, now);
}

int tagpu_rec_dump_arm(const char* name, unsigned at)
{
    const char* ta = ta_main();
    size_t i, n = dump_name(name);
    unsigned now;
    if (!n) return 0;
    if (s_narmed == DUMP_ARMED) {
        tagpu_logf("recorder: dump %s refused: %u dumps are armed already", name, DUMP_ARMED);
        return 0;
    }
    for (i = 0; i < s_narmed; i++)
        if (!strcmp(s_armed[i].name, name)) {
            /* two dumps of one name would write one file */
            tagpu_logf("recorder: dump %s refused: a dump of that name is armed already", name);
            return 0;
        }
    if (at) {
        /* the next capture point is GameTime now + 1 */
        now = ta ? *(const unsigned*)(ta + OFF_GAMETIME) : 0;
        if (!ta || at <= now) {
            tagpu_logf("recorder: dump %s at GameTime %u refused: the level is at GameTime %u",
                       name, at, now);
            return 0;
        }
    }
    memcpy(s_armed[s_narmed].name, name, n);
    s_armed[s_narmed].name[n] = 0;
    s_armed[s_narmed].at = at;
    s_narmed++;
    if (at) tagpu_logf("recorder: dump %s armed for GameTime %u", name, at);
    return 1;
}

/* the armed dumps at the capture point of `tick`, in arm order: an untimed one or one for this
   GameTime taken, one for an earlier GameTime dropped (a forward seek passed it), the rest kept */
static void dumps_take(const Level* L, int tick)
{
    unsigned i, k = 0;
    /* While a playing waits at a timeline boundary for its seek (tagpu_replay.c, THE BOUNDARY)
       the world is the parent's last iteration, and the seek moves GameTime back to fork_at - 1,
       so every armed GameTime comes again: the dumps stay armed until then. */
    if (tagpu_replay_held()) return;
    for (i = 0; i < s_narmed; i++) {
        if (!s_armed[i].at || s_armed[i].at == (unsigned)tick) {
            dump_write(L, tick, s_armed[i].name, -1);
        } else if (s_armed[i].at < (unsigned)tick) {
            tagpu_logf("recorder: dump %s for GameTime %u not taken: the level is at GameTime %d",
                       s_armed[i].name, s_armed[i].at, tick);
        } else {
            s_armed[k++] = s_armed[i];
        }
    }
    s_narmed = k;
}

/* ---- the events ----------------------------------------------------------------------------- */

/* THE EVENTS. What the engine does in a step that the images after it cannot say -- a unit made or
   destroyed, a shot, a script started, a nano spray -- recorded where the engine does it, in the
   order it does it, after the images of the iteration before (tagpu_recfmt.h). Each hook observes
   an engine function, or a call of one, and changes nothing it does, with one exception: the
   network tests of the five fire functions, released while a skirmish is recorded so that they
   build their 0x0D. Between the test and the send each block writes only the packet on its own
   stack, and calls only the send -- which wpn_tx_fired skips when there is no network -- and,
   for the meteor, 0x44FDB0, which reads a netid (demo-recorder-s2-events.md §1.4). Four of them
   also run the extra weapons' slot-index splice, which writes no simulation state
   (tagpu_weapons.c, cb_slot_index, says why).

   Only the recording's game thread records (s_tid). An event that does not fit in the ring marks
   the step's events incomplete: the next capture ends the recording (REC_END_RING) without
   publishing them. The pointers a hook reads are the engine's own arguments or registers at the
   site, read no further than the engine reads them; a unit is named only once its pointer is a
   slot of the array by arithmetic (id_of), and a unit's own fields are read only after that. */

static unsigned char s_sites;           /* every hook is in: tagpu_rec_init                  */

/* the recording, when this is its game thread; NULL otherwise, a refusal counted */
static Rec* ev_rec(void)
{
    DWORD t = s_tid;
    if (!t) return NULL;
    if (t != GetCurrentThreadId()) { InterlockedIncrement(&s_offthread); return NULL; }
    return s_rec;
}

static void yard_step(Rec* r, unsigned kind, const unsigned char* b);
static int turn_put(Rec* r, unsigned kind, const unsigned char* b);

static void ev_put(Rec* r, unsigned kind, const void* b, unsigned n)
{
    /* These owner-only roots have one ordered source in a native file: the
       contribution ledger, including this peer's publications. */
    if (r->mode==MODE_NETWORK &&
        (kind==RK_EV_START_NAMED || kind==RK_EV_REPLY || kind==RK_EV_SPRAY)) return;
    /* a create's own yards first, then its key: nothing stands between the key and its event */
    if (kind == RK_EV_CREATE || kind == RK_EV_DEATH) yard_step(r, kind, (const unsigned char*)b);
    if (!r->ev_full && turn_put(r, kind, (const unsigned char*)b) &&
        ring_put(r, kind, b, n, NULL, 0))
        return;
    if (r->ev_full) return;
    r->ev_full = 1;
    tagpu_logf("recorder: an event did not fit in the ring after GameTime %d: the recording ends "
               "at the next iteration", r->tick);
}

/* a unit's ID, when `p` is a slot of the array; 0 otherwise (NULL, or counted as a bad ID) */
static unsigned ev_unit(const Rec* r, const char* p)
{
    unsigned id = id_of(&r->L, RL_T_UNIT, p);
    return id == REC_ID_BAD ? 0 : id;
}

/* the entry's registers, as the observer's pushad left them below the entry's esp */
#define REG_EDI(E) (*(const unsigned*)((const unsigned char*)(E) - 0x24))
#define REG_ESI(E) (*(const unsigned*)((const unsigned char*)(E) - 0x20))
#define REG_EBX(E) (*(const unsigned*)((const unsigned char*)(E) - 0x14))
#define REG_ECX(E) (*(const unsigned*)((const unsigned char*)(E) - 0x0C))
#define REG_EAX(E) (*(const unsigned*)((const unsigned char*)(E) - 0x08))
#define ARG(E, off) (*(const unsigned*)((const unsigned char*)(E) + (off)))
#define PTR(v) ((const char*)(size_t)(v))

/* THE COUNTS, for the harness's compare-counts (demo-recorder-completeness.md, *Also asserted*):
   how often each engine root, sink and observed site ran in a level that records or plays a
   recording, keyed (site, caller, aux), so that a live game and its playings can be compared call
   for call. A site is its VA (a root's or an observer's entry, a COB write's return address); the
   caller the return address, or 0 where the site is not a function's entry; aux what tells calls
   of one site apart (a sink's pool, a script's name hashed). A caller inside this DLL is
   (offset | REC_COUNT_DLL), which does not depend on where the DLL loaded.

   Counted on the level's game thread only (s_cnt.tid, set at its first capture point), never
   while a seek rebuilds (tagpu_puppet_rebuilding: its kills and creates are not the recording's),
   and reset at each level's first capture point. Open addressing in CNT_ROWS rows; a key that
   finds none is counted in `overflow`, which fails the comparison by name. Presentation state:
   nothing the simulation reads. */
#define CNT_ROWS  4096
#define CNT_NAMES 512
typedef struct { unsigned va, caller, aux, n; } CntRow;
static struct {
    DWORD    tid;
    Level    L;                         /* the level's unit array, for bounding a unit        */
    unsigned rows, overflow;            /* rows used; keys that found none                    */
    CntRow   row[CNT_ROWS];
    unsigned child_caller;               /* game-thread START/CALL diagnostic context */
    unsigned flare_caller;               /* a playing's teleport flare: the engine's call     */
    unsigned nnames;
    struct { unsigned aux; char name[REC_COUNT_NAME]; } name[CNT_NAMES];
} s_cnt;
static unsigned s_cntSinks;             /* the sinks whose observer is in, bit k of CNT_SINKS  */

static unsigned cnt_caller(unsigned ret)
{
    return ret - s_dllBase < s_dllSize ? (ret - s_dllBase) | REC_COUNT_DLL : ret;
}

/* 1 when this call is counted: the level's game thread, no seek rebuilding */
static int cnt_on(void)
{
    return s_cnt.tid && s_cnt.tid == GetCurrentThreadId() && !s_suspended &&
           !tagpu_puppet_rebuilding();
}

#ifndef TAGPU_LIMITS_STOCK
/* START/CALL allocations have the stock VM's semantic caller keys on both builds.
   The synchronous game-thread call brackets the context; allocator code cannot
   execute a simulation step or start another VM instruction before returning. */
int tagpu_rec_cob_child(char* cob, unsigned script, int call)
{
    typedef int (__attribute__((thiscall)) *Allocate)(char*, unsigned);
    unsigned saved = s_cnt.child_caller;
    int slot;
    s_cnt.child_caller = call ? 0x004B192Du : 0x004B18C0u;
    slot = ((Allocate)0x004B08C0u)(cob, script);
    s_cnt.child_caller = saved;
    return slot;
}
#endif

static void cnt_add(unsigned va, unsigned caller, unsigned aux)
{
    unsigned h = (va * 0x9E3779B1u) ^ (caller * 0x85EBCA77u) ^ (aux * 0xC2B2AE3Du), k;
    for (k = 0; k < CNT_ROWS; k++) {
        CntRow* c = &s_cnt.row[(h + k) & (CNT_ROWS - 1)];
        if (!c->n) {
            c->va = va;
            c->caller = caller;
            c->aux = aux;
            c->n = 1;
            s_cnt.rows++;
            return;
        }
        if (c->va == va && c->caller == caller && c->aux == aux) {
            c->n++;
            return;
        }
    }
    s_cnt.overflow++;
}

static void cnt(unsigned va, unsigned caller, unsigned aux)
{
    if (cnt_on()) cnt_add(va, caller, aux);
}

/* the counts' state at a level's first capture point: counting when it records or plays */
static void cnt_start(const Level* L, int counting)
{
    memset(&s_cnt, 0, sizeof s_cnt);
    if (!counting) return;
    s_cnt.L = *L;
    s_cnt.tid = GetCurrentThreadId();
}


/* AI activity is a harness observation, never simulation input. The context brackets
   0x408C40 on the game thread; only a live type-2 record can supply a seat. Orders
   constructed in that context are sampled until a normal dispatcher calls their handler.
   The destructor forgets a sample before the node can be freed or its address reused.
   Saved addresses are compared only with the engine's current live node; its owner
   is read only at that node's ordinary handler dispatch. */
#define AI_SAMPLES 32
static struct {
    DWORD tid;
    unsigned from, until, depth, bad;
    char name[40];
    struct { unsigned ret, seat; } stack[8];
    struct {
        unsigned orders, executed;
        const char* pending[AI_SAMPLES];
    } seat[REC_PLAYERS];
} s_ai;
static unsigned s_ai_hooks;

static int ai_window(void)
{
    unsigned now;
    if (!s_ai.tid || s_ai.tid != GetCurrentThreadId() || !cnt_on() ||
        tagpu_puppet_on() || s_ai.bad) return 0;
    now = *(unsigned*)(s_cnt.L.ta + OFF_GAMETIME);
    return now >= s_ai.from && now < s_ai.until;
}

static int __cdecl ai_enter(void* E)
{
    unsigned i, seat = REC_PLAYERS;
    if (!ai_window()) return 0;
    if (s_ai.depth == sizeof s_ai.stack / sizeof s_ai.stack[0]) {
        s_ai.bad = 1;
        return 0;
    }
    for (i = 0; i < REC_PLAYERS; i++) {
        const char* p = s_cnt.L.ta + OFF_PLAYERS + i * PL_STRIDE;
        if (*(const unsigned*)p && p[PL_CONTROLLER] == 2 &&
            *(const unsigned*)(p + 0x74) == REG_ECX(E)) {
            seat = i;
            break;
        }
    }
    s_ai.stack[s_ai.depth].ret = ARG(E, 0);
    s_ai.stack[s_ai.depth++].seat = seat;
    return 1;
}

static void* __cdecl ai_leave(unsigned* regs)
{
    (void)regs;
    return (void*)(size_t)s_ai.stack[--s_ai.depth].ret;
}

int tagpu_rec_ai_turn_enter(unsigned seat)
{
    if (seat >= REC_PLAYERS || !ai_window()) return 0;
    if (s_ai.depth == sizeof s_ai.stack / sizeof s_ai.stack[0]) {
        s_ai.bad = 1;
        return 0;
    }
    s_ai.stack[s_ai.depth].ret = 0;
    s_ai.stack[s_ai.depth++].seat = seat;
    return 1;
}

void tagpu_rec_ai_turn_leave(int pushed)
{
    if (pushed && s_ai.tid == GetCurrentThreadId() && s_ai.depth) s_ai.depth--;
}

/* The constructor returns the same ECX object in EAX (0x43A1C6). Its entry
   samples that address without reading it. No order is dispatched inside the
   constructor; a later dispatch therefore names a completed, linked node,
   including nodes whose callers use an inline insertion. */
static int __cdecl ai_order(void* E)
{
    unsigned seat, i;
    const char* node = PTR(REG_ECX(E));
    if (!ai_window() || !s_ai.depth) return 0;
    seat = s_ai.stack[s_ai.depth - 1].seat;
    if (seat >= REC_PLAYERS) return 0;
    s_ai.seat[seat].orders++;
    for (i = 0; i < AI_SAMPLES; i++)
        if (s_ai.seat[seat].pending[i] == node) return 0;
    for (i = 0; i < AI_SAMPLES; i++)
        if (!s_ai.seat[seat].pending[i]) {
            s_ai.seat[seat].pending[i] = node;
            break;
        }
    return 0;
}

/* 0x4089A0 is the final call on both exits of 0x408C40. Human seats run it too:
   automatic weapon retargeting is not evidence that the AI planner ran. */
void tagpu_rec_ai_planning_end(void)
{
    if (s_ai.tid == GetCurrentThreadId() && s_ai.depth)
        s_ai.stack[s_ai.depth - 1].seat = REC_PLAYERS;
}

static void ai_node(const char* node, int executed)
{
    unsigned i, k;
    if (!node || !s_ai.tid || s_ai.tid != GetCurrentThreadId()) return;
    for (i = 0; i < REC_PLAYERS; i++)
        for (k = 0; k < AI_SAMPLES; k++)
            if (s_ai.seat[i].pending[k] == node) {
                s_ai.seat[i].pending[k] = NULL;
                if (executed && ai_window()) {
                    const char* unit = *(const char* const*)(node + 0x0E);
                    unsigned id = id_in(unit, s_cnt.L.begin, REC_UNIT_BYTES, s_cnt.L.nslots);
                    if (id && id != REC_ID_BAD && unit_live(&s_cnt.L, id - 1) &&
                        (unsigned char)unit[0xFF] == i) s_ai.seat[i].executed++;
                }
            }
}

static int __cdecl ai_destroy(void* E)
{
    ai_node(PTR(REG_ECX(E)), 0);
    return 0;
}

int tagpu_rec_ai_arm(const char* name, unsigned from, unsigned until)
{
    if (!dump_name(name) || !s_ai_hooks || !cnt_on() || tagpu_puppet_on() ||
        s_ai.tid || from <= *(unsigned*)(s_cnt.L.ta + OFF_GAMETIME) || until <= from) {
        tagpu_logf("recorder: AI activity %s refused", name);
        return 0;
    }
    memset(&s_ai, 0, sizeof s_ai);
    s_ai.tid = GetCurrentThreadId();
    s_ai.from = from;
    s_ai.until = until;
    snprintf(s_ai.name, sizeof s_ai.name, "%s", name);
    tagpu_logf("recorder: AI activity %s armed [%u,%u)", name, from, until);
    return 1;
}

static void ai_finish(unsigned tick)
{
    unsigned i;
    if (!s_ai.tid || tick < s_ai.until) return;
    for (i = 0; i < REC_PLAYERS; i++)
        tagpu_logf("recorder: AI activity %s seat %u orders %u executed %u",
                   s_ai.name, i, s_ai.seat[i].orders, s_ai.seat[i].executed);
    tagpu_logf("recorder: AI activity %s done [%u,%u) bad %u", s_ai.name,
               s_ai.from, s_ai.until, s_ai.bad);
    s_ai.tid = 0;
}

static void create_image(const Level* L, const void* E, const char* unit, unsigned id,
                          unsigned char b[28])
{
    unsigned owner=id_of(L,RL_T_PLAYER,*(const char* const*)(unit+U_OWNER)), v;
    memcpy(b,&id,4);
    v=ARG(E,0x1C)&0xFFFF;
    memcpy(b+4,&v,2);
    b[6]=(unsigned char)(owner && owner!=REC_ID_BAD ? owner-1 : 0xFF);
    b[7]=(unsigned char)(ARG(E,0x30)&3);
    v=ARG(E,0x2C);
    memcpy(b+8,&v,4);
    memcpy(b+12,(const unsigned char*)E+0x20,12);
    b[24]=(unsigned char)unit[U_WATER];
    b[25]=b[26]=b[27]=0;
}

/* DISASSEMBLED: 0x486075 follows B4's slot reservation/stamp at 0x486036,
   before type store 0x486086 and init 0x485A40. ESI is the chosen fixed-array
   slot; its owner fields already belong to the unit-array allocation. Both
   observed sites have the same saved-register depth and argument offsets.
   Publishing here orders the incarnation before every constructor child root.
   No relative instruction is stolen: observe copies its span without relocation. */
static int __cdecl mp_create_begin(void* E)
{
    const char* unit=PTR(REG_ESI(E));
    MpRootRef ref;
    unsigned id=mp_roots_unit(unit,0,0);
    unsigned char b[28];
    if (!id || !mp_roots_prepare(unit,&ref)) return 0;
    cnt(0x00486075u,0,0);
    create_image(&s_mp_level,E,unit,id,b);
    mp_roots_publish(&ref,RECMP_ROOT_CREATE_BEGIN,b,sizeof b);
    return 0;
}

/* The create 0x485F50's success exit 0x4861B3 (`mov eax,esi`): esi is the unit it made, in the
   slot it actually took -- B4's hit_take may move a first-free create past its first choice. The
   function has pushed five registers, so its arguments start at +0x18; the first, the owner, is
   overwritten in the body (0x485F9C), so the owner is the unit's own +0x96. The water state +0x10A
   is still the slot's here: nothing in 0x485A40..0x4861BA stores to it, and 0x43DB50 alone writes
   it, from the unit tick (0x48AFAA) and the 0x2C receiver (0x48BA46) through 0x43DD20. */
static int __cdecl ev_create(void* E)
{
    Rec* r;
    const char* unit;
    unsigned id;
    unsigned char b[28];
    cnt(0x004861B3u, 0, 0);
    r = ev_rec();
    unit = PTR(REG_ESI(E));
    id = r ? ev_unit(r, unit) : mp_roots_unit(unit, 0, 0);
    if (!id) return 0;
    create_image(r ? &r->L : &s_mp_level,E,unit,id,b);
    if (r) ev_put(r, RK_EV_CREATE, b, sizeof b);
    mp_roots_push(unit, RK_EV_CREATE, b, sizeof b);
    return 0;
}

void tagpu_rec_network_created(const char* unit, const unsigned char* record, unsigned birth)
{
    Rec* r = ev_rec();
    RecNetCreate b;
    unsigned owner;
    if (!r || r->mode != MODE_NETWORK || !(b.unit = ev_unit(r, unit))) return;
    /* B4 bounds the slot before calling us. Its engine constructor reads exactly
       these type/position arguments; the game thread owns both through the return. */
    owner = id_of(&r->L, RL_T_PLAYER, *(const char* const*)(unit + U_OWNER));
    b.owner = (unsigned char)(owner && owner != REC_ID_BAD ? owner - 1 : 0xFF);
    memcpy(&b.type, record + 1, sizeof b.type);
    b.water = (unsigned char)unit[U_WATER];
    b.birth = birth;
    memcpy(b.position, record + 5, sizeof b.position);
    /* The carried create applies these fields before B4 reaches this observer.
       A bare constructor leaves every replica unfinished, so its arguments alone
       cannot reproduce a carried finished create (kill_apply_state). */
    memcpy(&b.unfinished, unit + 0x104, sizeof b.unfinished);
    memcpy(&b.hp, unit + 0x108, sizeof b.hp);
    b.reserved = 0;
    cnt(0x0048634Fu, 0, 0);
    ev_put(r, RK_EV_NET_CREATE, &b, sizeof b);
}

/* the player a netid names, by 0x44FE40's rule: the first seat with a controller whose netid it
   is, and 10 for none */
static unsigned player_of_netid(const char* ta, unsigned netid)
{
    unsigned i;
    if (netid == 0xFFFFFFFFu) return 10;
    for (i = 0; i < REC_PLAYERS; i++) {
        const char* rec = ta + OFF_PLAYERS + (size_t)i * PL_STRIDE;
        if (rec[PL_CONTROLLER] && *(const unsigned*)(rec + 4) == netid) return i;
    }
    return 10;
}

/* The destructor 0x4866D0(rec, mode)'s entry: the victim's u16 at rec+1, the killer's at +7, the
   killer's netid at +3, the severity at +9 and the death's kind at +0xA, all of which the
   destructor reads next. A call on a slot that is not a live unit's is inert -- the alive test at
   0x486706, and B3's bound at 0x4866E5 for 0 and past the array -- so it is not recorded. The
   killer is named as the engine resolves it: 0 for none (0x48675A), and B3's bound makes one past
   the array none too. The image is the victim's as the destructor finds it: the reaper runs after
   the unit's own movement step, so the iteration's image is a step early for the wreck and the
   blast. */
static int death_room(Rec* r);
static int death_enter(Rec* r, void* E, unsigned id, unsigned owner, const MpRootRef* mp);

#define OFF_SIDES      0x37F39      /* u32: the sides this game loaded; the lobby clamps a side at
                                       or above it (0x447EC0..0x447ECE)                          */
#define OFF_SIDE_TAB   0x37F5F      /* each side's commander name: +0x22 into its record, which the
                                       loader 0x431A60 lays out from main+0x37F3D (0x431AA6)     */
#define SIDE_STRIDE    0x232
#define SIDE_ROOM      5u           /* the engine's own sides: its free loop stops at five records
                                       (0x431A20, cmp edi,0xAFA), which end at main+0x38A37; the
                                       loader has no cap of its own on SIDE%d                    */

/* The index of the player record `owner` points at, or REC_PLAYERS when it is none of them. */
static unsigned owner_index(const char* ta, const char* owner)
{
    const char* recs = ta + OFF_PLAYERS;
    size_t d = (size_t)(owner - recs);
    if (owner < recs || d % PL_STRIDE || d / PL_STRIDE >= REC_PLAYERS) return REC_PLAYERS;
    return (unsigned)(d / PL_STRIDE);
}

/* Send_UnitDeath's commander test (0x4864CB..0x48650F): the unit's UnitName against its owner's
   side's commander name, case-insensitively. The def is bounded by the engine's own count
   (UNITINFOCount), the side by the count of sides loaded and by the table's room, so every byte
   read lies in the defs or the main block. The engine's _stricmp (0x4F8A70) and this compare of
   0x20 agree: the loader stores the name within 0x20 bytes, its NUL included (0x431B6D). */
static int is_commander(const Level* L, const char* unit, unsigned owner)
{
    const char* def = *(const char* const*)(unit + U_TYPE);
    const char* rec = L->ta + OFF_PLAYERS + (size_t)owner * PL_STRIDE;
    const unsigned char* info = *(const unsigned char* const*)(rec + PL_INFO);
    size_t d = (size_t)(def - L->defs);
    unsigned side;
    if (!info || def < L->defs || d % UD_STRIDE || d / UD_STRIDE >= L->ndefs) return 0;
    side = info[0x95];
    if (side >= *(const unsigned*)(L->ta + OFF_SIDES) || side >= SIDE_ROOM) return 0;
    return !_strnicmp(def + UD_NAME, L->ta + OFF_SIDE_TAB + (size_t)side * SIDE_STRIDE, 0x20);
}

static int __cdecl ev_death(void* E)
{
    Rec* r;
    const Level* L;
    const char* unit;
    MpRootRef mp={0};
    const unsigned char* msg = (const unsigned char*)PTR(ARG(E, 4));
    unsigned short slot, ks;
    unsigned id, kid;
    unsigned char b[12 + REC_UNIT_IMAGE];
    memcpy(&slot, msg + 1, 2);
    /* the destructor's own alive test (0x486706) on a slot bounded first */
    if (cnt_on() && slot && slot < s_cnt.L.nslots && unit_live(&s_cnt.L, slot))
        cnt_add(0x004866D0u, ARG(E, 0), 0);
    r = ev_rec();
    if (!r && (!s_mp_tid || GetCurrentThreadId()!=s_mp_tid || !s_mp_channel)) return 0;
    L = r ? &r->L : &s_mp_level;
    if (!slot || slot >= L->nslots || !unit_live(L, slot)) return 0;
    unit = L->begin + (size_t)slot * REC_UNIT_BYTES;
    mp_roots_prepare(unit, &mp);
    if (!r && !mp.origin) return 0;
    if (!death_room(r)) return 0;
    memcpy(&ks, msg + 7, 2);
    id = slot + 1u;
    kid = ks && ks < L->nslots ? ks + 1u : 0;
    memcpy(b, &id, 4);
    memcpy(b + 4, &kid, 4);
    b[8] = (unsigned char)player_of_netid(L->ta, *(const unsigned*)(msg + 3));
    b[9] = msg[9];
    b[10] = msg[0xA];
    b[11] = (unsigned char)tagpu_tx_carried(unit);
    /* The bounded victim's mover is still owned by this destructor at its
       entry. Its free occurs later in this same game-thread call, so the copied
       image needs no pointer probe. The return uses only the saved identity. */
    unit_image(L, slot, (unsigned*)(b + 12));
    if (r) ev_put(r, RK_EV_DEATH, b, sizeof b);
    if (mp.origin) mp_roots_publish(&mp, RK_EV_DEATH, b, sizeof b);
    {
        unsigned owner = owner_index(L->ta, *(const char* const*)(unit + U_OWNER));
        if (r && owner < REC_PLAYERS && is_commander(L, unit, owner))
            r->cmdr[owner] = *(const unsigned*)(L->ta + OFF_GAMETIME);
        return death_enter(r, E, id, owner, &mp);
    }
}

/* a unit slot of a packet as its ID, in a u16: 0 stays 0, and a slot past the array is 0xFFFF */
static void shot_id(const Rec* r, unsigned char* at)
{
    unsigned short v;
    memcpy(&v, at, 2);
    if (v) {
        if (v < r->L.nslots) v = (unsigned short)(v + 1);
        else { v = 0xFFFF; s_bad++; }
    }
    memcpy(at, &v, 2);
}

void tagpu_rec_shot(const unsigned char* pkt, int meteor, const unsigned char* start)
{
    Rec* r = ev_rec();
    unsigned char b[36];
    if (!r) return;
    memcpy(b, pkt, sizeof b);
    if (start) memcpy(b + 1, start, 12);
    if (meteor) {
        /* the stack's leftovers; only the raised build carries weapon bits 8-11 at +0x23 */
        memset(b + 0x1A, 0, 9);
        b[0x23] = (unsigned char)(TAGPU_LIM_WEAPONS > 256 ? b[0x23] & 0xF0 : 0);
    } else {
        b[0x1A] &= 1;                  /* the intercepting weapon's bit; the rest is the stack's */
        shot_id(r, b + 0x1F);
        shot_id(r, b + 0x21);
    }
    ev_put(r, RK_EV_SHOT, b, sizeof b);
}

void tagpu_rec_intercept(const unsigned char* point, unsigned weapon)
{
    Rec* r = ev_rec();
    unsigned char b[16];
    unsigned short w = (unsigned short)weapon, z = 0;
    if (!r) return;
    memcpy(b, point, 12);
    memcpy(b + 12, &w, 2);
    memcpy(b + 14, &z, 2);
    ev_put(r, RK_EV_INTERCEPT, b, sizeof b);
}

/* A broadcast start: the unit, the script's index and arguments as the 0x10 carries them -- the
   index an i16, argc a byte, four arguments. */
static void ev_start(const char* unit, unsigned idx, unsigned argc, const unsigned char* args)
{
    Rec* r = ev_rec();
    unsigned char b[28];
    unsigned id;
    int v;
    if (!r || !(id = ev_unit(r, unit))) return;
    memcpy(b, &id, 4);
    v = (short)(idx & 0xFFFF);
    memcpy(b + 4, &v, 4);
    v = (int)(argc & 0xFF);
    memcpy(b + 8, &v, 4);
    if (args) memcpy(b + 12, args, 16);
    else memset(b + 12, 0, 16);
    ev_put(r, RK_EV_START, b, sizeof b);
}

/* 0x456190(unit, idx): no arguments */
static int __cdecl ev_start_idx(void* E)
{
    cnt(0x00456190u, ARG(E, 0), 0);
    ev_start(PTR(ARG(E, 4)), ARG(E, 8), 0, NULL);
    return 0;
}

/* 0x456290(unit, idx, argc, a0..a3) */
static int __cdecl ev_start_args(void* E)
{
    cnt(0x00456290u, ARG(E, 0), 0);
    ev_start(PTR(ARG(E, 4)), ARG(E, 8), ARG(E, 0xC), (const unsigned char*)E + 0x10);
    return 0;
}

/* 0x456218, inside 0x456200(unit, name, argc, a0..a3) once 0x4B07C0 has turned the name into
   the index, which it broadcasts: esi the unit, eax the index, and the return address and the
   arguments 0x1C further up (`sub esp,0x18; push esi`). The broadcast from 0x411403 (returning to
   0x411408) is not recorded: it always follows BeginTransport's start at 0x4113EF on the same
   unit with the same name and argument -- the two calls are one straight-line block that no
   branch enters after 0x4113CB -- and that start is recorded as the owner made it (THE
   OWNER-ONLY STARTS). */
#define BEGIN_TRANSPORT_BC_RET 0x00411408u
static int __cdecl ev_start_named_bc(void* E)
{
    cnt(0x00456218u, 0, 0);
    if (ARG(E, 0x1C) == BEGIN_TRANSPORT_BC_RET) return 0;
    ev_start(PTR(REG_ESI(E)), REG_EAX(E), ARG(E, 0x28), (const unsigned char*)E + 0x2C);
    return 0;
}

/* THE SLICE MARKERS. The unit tick gives each unit it reaches one script slice, DoScriptsNow
   0x4B0D60 with dt 1 at 0x48ADEB (its only caller), and a playing's host gives that slice in its own
   unit tick, before the step's replayed events: a start the recording machine made on a unit's COB
   earlier in the same iteration -- AutoAim's AimPrimary in the unit's own turn, the Create of a
   unit an earlier turn made in a later slot -- would reach its first slice one tick late there, or
   never, for a unit the host makes after its tick. So the unit tick's stub calls tagpu_rec_slice
   just before a slice, and it writes RK_EV_SLICE {ID} when the unit's COB object had an engine
   start since this iteration's capture point; a playing gives that slice at the marker, after the
   events that came before it (tagpu_replay.c, THE SCRIPT SLICES).
   COMPLETENESS: outside a slice a COB object's threads are made only by the start by index 0x4B0B00
   and the start by name 0x4B0940 -- 0x4B0A70 calls 0x4B0B00 (0x4B0AEE), and the thread allocator
   0x4B08C0's other callers are a query, which runs to completion at dt 0, the VM's START and CALL,
   which run inside a slice and belong to that COB's own clock, and two functions with no caller --
   by a whole-file scan of every call into the COB module from outside it (exe-reverse-engineering.md,
   *The COB module's entries*). The two observers below see every one, Impure's and the replay's
   own starts included. A start by name of a script the COB lacks reaches the allocator with -1
   and starts nothing, and is noted anyway: an unneeded marker, which is exact, below.
   A SUPERSET IS EXACT: moving a slice whose COB had no start earlier in the window changes no COB
   state, since the only replayed events between the host's tick and the marker that touch a COB
   are starts, and a puppet's COB SET, ATTACH and DROP are inert (tagpu_puppet.c, THE GATES). So a
   COB address that recurs inside one window is exact too: an object at an address the set holds
   either had a start in the window or was made later in it at a freed object's address, and its
   setup 0x485D40 started Create (0x485DE6) unconditionally. And a step past SLICE_SET/2 keys marks
   every slice, counted (s_sfulls); more than 10 x TAGPU_LIM_UNITS + 1 COB objects in one step can
   come only from deaths and creates churning within it.
   The key is the COB object's address as the engine passes it in ecx, and it is never
   dereferenced. The epoch advances at every capture point, recorded or not, before anything else
   the capture does: that is what makes "since the capture point". Game thread only: the observers
   take ev_rec's recording, and the epoch is the capture's. */
#define SLICE_SET 32768u                /* a power of two; a step saturates at half */
typedef struct { const char* cob; unsigned epoch; } SliceKey;
static SliceKey s_skey[SLICE_SET];
static unsigned s_sepoch = 1, s_sn, s_sfull;
_Static_assert((SLICE_SET & (SLICE_SET - 1)) == 0 &&
               SLICE_SET / 2 > 10u * TAGPU_LIM_UNITS + 1, "the slice set holds a step's COBs");

/* the capture point's: every key of an older epoch is empty, so nothing is cleared a step */
static void slice_epoch(void)
{
    if (++s_sepoch == 0) {
        memset(s_skey, 0, sizeof s_skey);
        s_sepoch = 1;
    }
    s_sn = 0;
    s_sfull = 0;
}

static unsigned slice_hash(const char* cob)
{
    return ((unsigned)(size_t)cob >> 2) * 0x9E3779B1u >> 17;
}

/* The COB had a start this step. Below half full a probe always meets an empty key; a probe that
   meets none marks the step saturated, which is exact (A SUPERSET IS EXACT). */
static void slice_note(const char* cob)
{
    unsigned h = slice_hash(cob), k;
    if (s_sfull) return;
    for (k = 0; k < SLICE_SET; k++) {
        SliceKey* e = &s_skey[(h + k) & (SLICE_SET - 1)];
        if (e->epoch != s_sepoch) {
            if (s_sn >= SLICE_SET / 2) break;
            e->cob = cob;
            e->epoch = s_sepoch;
            s_sn++;
            return;
        }
        if (e->cob == cob) return;
    }
    s_sfull = 1;
    s_sfulls++;
}

/* 1: the COB had a start this step, or the step is saturated */
static int slice_has(const char* cob)
{
    unsigned h = slice_hash(cob), k;
    if (s_sfull) return 1;
    for (k = 0; k < SLICE_SET; k++) {
        const SliceKey* e = &s_skey[(h + k) & (SLICE_SET - 1)];
        if (e->epoch != s_sepoch) return 0;
        if (e->cob == cob) return 1;
    }
    return 1;
}

#ifdef TAGPU_LIMITS_STOCK
/* 0x4B0B00 and 0x4B0940's entries: their ecx is the COB object a start is made on, a key here,
   never dereferenced */
static int __cdecl ob_cob_start(void* E)
{
    if (ev_rec()) slice_note(PTR(REG_ECX(E)));
    return 0;
}
#endif

int tagpu_rec_slice(const char* unit, const char* cob)
{
    Rec* r = ev_rec();
    unsigned id;
    if (!r || !cob || !slice_has(cob)) return 0;
    if (!(id = ev_unit(r, unit))) return 0;            /* not a slot: id_of counts it */
    ev_put(r, RK_EV_SLICE, &id, 4);
    s_smarks++;
    return 1;
}

void tagpu_rec_slice_given(unsigned where)
{
    if (cnt_on()) cnt_add(0x0048ADEBu, 0, where);
}

/* THE OWNER'S QUERIES. A COB query, 0x4B0BC0(name, &a0, a1, a2, a3) thiscall on a unit's COB
   object, runs one thread of that object to its end at once (0x4B0C40) and can change the object's
   statics and pieces. Four of the engine's queries are made only in an order handler, which runs
   only on the machine of the handler's unit's owner:
   - QueryBuildInfo, whose only call is BuildingBuild's state dispatch at 0x4027FB, on the
     handler's unit;
   - QueryNanoPiece, whose only call is 0x4B0BC0 at 0x43E427 inside 0x43E400(unit, out), which
     fifteen order handlers call on the spray's source -- the handler's unit (order+0xE), or in
     SelfRepair 0x402430 the repairing pad, the order's target (order+0x16, 0x402525..0x40252E),
     which can be another player's;
   - QueryTransport, whose only call is VTOL_Pickup's state 2 at 0x4113B1, on the transport;
   - QueryLandingPad, called by VTOL_Landing's states 1 (0x411A35, and 0x411AA6 when the first
     answer has no free piece), 3 (0x411BF5) and 5 (0x411CF1) on the pad, the order's target
     (order+0x16), which can be an ally's; its fifth call, 0x41189C, is in 0x411840, which has no
     caller.
   (the engine map, *The owner's COB queries*). Each order handler runs from the unit tick's order
   runs, 0x43B7C0 at 0x48AF98 and 0x43BAD0 at 0x48AF9E, in its own unit's turn after that unit's
   slice (0x48ADEB), or with event 2 from the destructor's 0x43A1F0, which BuildingBuild and the
   four other build handlers return on before either of their queries (the engine map, *The nano
   spray*), and which never reaches VTOL_Pickup's states 2 and 3 or VTOL_Landing: the destructor
   calls a handler only when the order's +6 has bit 1, which VTOL_Pickup sets only at the end of
   state 3 (0x411464) and VTOL_Landing never. So a query is inside no death and no feature call,
   and a pad's query in an aircraft's turn can come before the pad's own slice in the same tick.
   A playing runs no order handler, so the
   recording carries each query as RK_EV_QUERY {ID, the query} at its place, and the playing makes
   it there through the same 0x4B0BC0 with the same arguments (tagpu_replay.c, THE OWNER'S
   QUERIES). A multiplayer recording carries the queries the recording machine's handlers made the
   same way; another machine's are made on its own copy of the unit, which no recording of this
   one holds. */
/* `ecx`, when the site has it, is the COB object the call is made on, which must be the unit's */
static void rec_query(Rec* r, const char* unit, const unsigned* ecx, unsigned query)
{
    unsigned char b[8] = { 0 };
    unsigned id = ev_unit(r, unit), cob;
    if (!id) return;                                   /* not a slot: id_of counts it */
    cob = *(const unsigned*)(unit + U_COB);
    if (ecx && *ecx != cob) {
        s_bad++;                                       /* not the unit the disassembly says */
        return;
    }
    /* THE INVARIANT this keeps, an ordering: a slice of this COB later in the step is marked, so
       a playing gives it after the query as the recording machine did. SelfRepair queries the
       pad in an aircraft's turn, before the pad's own slice when the pad's slot comes later; and
       every entry into a COB outside a slice that a playing makes from the recording is then
       noted (THE SLICE MARKERS, A SUPERSET IS EXACT). */
    slice_note(PTR(cob));
    memcpy(b, &id, 4);
    b[4] = (unsigned char)query;
    ev_put(r, RK_EV_QUERY, b, sizeof b);
    s_queries++;
}

/* The query calls but QueryNanoPiece's, each a stub in front of 0x4B0BC0 built like the owner-only
   starts' (THE OWNER-ONLY STARTS): `mov ecx,[reg+0x9A]` at `mov` loads the COB object from the unit
   that `reg` holds until the call, and `push name` at `push` names the query (DISASSEMBLED):
   QueryBuildInfo's edi is BuildingBuild's first argument (0x4027D9), QueryTransport's esi
   VTOL_Pickup's (0x41121A), and QueryLandingPad's ebx VTOL_Landing's order+0x16 (0x4118F2,
   reloaded at 0x411A62 and not written again before the four calls). */
/* a pushad frame's registers, in the order it pushes them */
enum { R_EDI, R_ESI, R_EBP, R_ESP, R_EBX, R_EDX, R_ECX, R_EAX };
typedef struct QuerySite {
    unsigned call, mov;       /* the call, and the mov that loads its ecx                         */
    unsigned push, name;      /* the `push imm32` of the query's name, and that name's address    */
    unsigned char reg;        /* the unit's register: pushad's order, EDI 0 .. EAX 7             */
    unsigned char query;      /* REC_QUERY_*                                                      */
} QuerySite;
static const QuerySite QUERY_SITES[] = {
    { 0x004027FBu, 0x004027E5u, 0x004027EEu, 0x00501330u, R_EDI, REC_QUERY_BUILDINFO },
    { 0x004113B1u, 0x004113A5u, 0x004113ACu, 0x00501BB4u, R_ESI, REC_QUERY_TRANSPORT },
    { 0x00411A35u, 0x00411A24u, 0x00411A30u, 0x00501C14u, R_EBX, REC_QUERY_LANDINGPAD },
    { 0x00411AA6u, 0x00411A8Bu, 0x00411A91u, 0x00501C14u, R_EBX, REC_QUERY_LANDINGPAD },
    { 0x00411BF5u, 0x00411BE9u, 0x00411BF0u, 0x00501C14u, R_EBX, REC_QUERY_LANDINGPAD },
    { 0x00411CF1u, 0x00411CE0u, 0x00411CECu, 0x00501C14u, R_EBX, REC_QUERY_LANDINGPAD },
};
#define QUERY_SITE_COUNT (sizeof QUERY_SITES / sizeof QUERY_SITES[0])

static int __cdecl ev_query_site(void* E, unsigned site)
{
    const QuerySite* q = &QUERY_SITES[site];
    Rec* r;
    unsigned ecx = REG_ECX(E);
    cnt(q->call, 0, 0);
    r = ev_rec();
    if (r) rec_query(r, PTR(((const unsigned*)((const unsigned char*)E - 0x24))[q->reg]), &ecx,
                     q->query);
    return 0;
}

/* The build-done 0x41B8D0(builder, built): its own tests make a call on a dead or absent unit
   inert, so every call is recorded as made. */
static int __cdecl ev_built(void* E)
{
    Rec* r;
    unsigned b[2];
    cnt(0x0041B8D0u, ARG(E, 0), 0);
    if (!(r = ev_rec())) return 0;
    b[0] = id_of(&r->L, RL_T_UNIT, PTR(ARG(E, 4)));
    b[1] = id_of(&r->L, RL_T_UNIT, PTR(ARG(E, 8)));
    if (b[0] == REC_ID_BAD || b[1] == REC_ID_BAD) return 0;
    ev_put(r, RK_EV_BUILT, b, sizeof b);
    return 0;
}

/* The state setter 0x48B090(mask, value), ecx the unit: the byte +0x10E as it will be, by the
   setter's own rule (0x48B09A..0x48B0D4), when it changes -- the setter returns at once when it
   does not (0x48B0DE). A call from SET (ACTIVATION's at 0x480B52, ARMORED's at 0x480BEC, which
   return to 0x480B57 and 0x480BF1) carries THE STATE'S NUMBER (tagpu_recfmt.h) at +5, the count
   tagpu_rec_state_called took at this call's SET. */
static int __cdecl ev_state(void* E)
{
    Rec* r;
    const char* unit = PTR(REG_ECX(E));
    unsigned id;
    unsigned char was, now, b[8];
    /* only a call that changes the byte, by the setter's own test (0x48B09A..0x48B0DE): a replayed
       root's nested call and its replayed event both reach it, and the second returns early */
    if (cnt_on() && id_of(&s_cnt.L, RL_T_UNIT, unit) - 1u < s_cnt.L.nslots) {
        was = (unsigned char)unit[U_STATEBYTE];
        now = ARG(E, 8) ? (unsigned char)(was | ARG(E, 4)) : (unsigned char)(was & ~ARG(E, 4));
        if (now != was) cnt_add(0x0048B090u, ARG(E, 0), 0);
    }
    if (!(r = ev_rec())) return 0;
    if (!(id = ev_unit(r, unit))) return 0;
    was = (unsigned char)unit[U_STATEBYTE];
    now = ARG(E, 8) ? (unsigned char)(was | ARG(E, 4)) : (unsigned char)(was & ~ARG(E, 4));
    if (now == was) return 0;
    memcpy(b, &id, 4);
    b[4] = now;
    b[5] = b[6] = b[7] = 0;
    if ((ARG(E, 0) == 0x00480B57u || ARG(E, 0) == 0x00480BF1u) && r->mode != MODE_NETWORK &&
        id - 1u < r->nslots && r->scallAt[id - 1u] == r->tick)
        b[5] = r->scalls[id - 1u];
    ev_put(r, RK_EV_STATE, b, sizeof b);
    return 0;
}

/* YARD_OPEN 0x47DAC0(unit, open)'s write of the yard, `mov [esi+0x10F],bl` at 0x47DAF1: its
   refusal 0x47D970 has passed (0x47DACC..0x47DAD3), esi is the structure and bl its new +0x10F,
   bit 2 the yard (0x47DAD5..0x47DAE4), and the re-claim 0x47DAFD follows. Every pass is written,
   one that leaves the yard as it was too, since the re-claim runs either way; its +4 carries above
   the yard THE YARD'S NUMBER (tagpu_recfmt.h), the count tagpu_rec_yard_called took at this call's
   SET, which a held yard keeps to its create. YARD_OPEN's one
   caller is the COB setter (0x480BAE), so this is wherever a script runs: a slice, a query, or a
   script another root runs at once -- a create's Create among them, before the create's exit
   records it; and the event goes in at that place, among the creates whose stamps it changes.
   Where that place may be is THE YARD RULE (tagpu_recfmt.h); the playing writes or checks it
   there (tagpu_replay.c, A RECORDED YARD_OPEN). A skirmish's: a multiplayer playing composes its
   yards from the owners' images. */
static int yard_framed(unsigned id);

/* THE YARD RULE on the recording machine (tagpu_recfmt.h). A yard of a unit live at its place goes
   in at once. One of a unit not live is its own create's Create slice: it is held until that
   create records itself and goes in just before it (yard_step), which is the place the readers
   ask of it -- before the create, after the slot's last death -- and the playing's check reads it
   there (tagpu_replay.c, yard_check). Whatever the rule would refuse -- a yard inside a feature
   call or inside its own unit's death, past YHOLD_MAX held, or held for a create that never came
   in the step -- is kept out of the file and counted (`ydropped`, logged at the recording's end
   and failed by the replay harness), so the writer, which refuses a malformed record by ending
   the file, never meets one. */
static int __cdecl ev_yard(void* E)
{
    Rec* r;
    unsigned id, slot;
    unsigned char st, b[8];
    if (!(r = ev_rec()) || r->mode == MODE_NETWORK) return 0;
    if (!(id = ev_unit(r, PTR(REG_ESI(E))))) return 0;
    memcpy(b, &id, 4);
    slot = id - 1u;
    b[4] = (unsigned char)(REG_EBX(E) >> 2 & 1);
    if (slot < r->nslots && r->ycallAt[slot] == r->tick) b[4] |= (unsigned char)(r->ycalls[slot] << 1);
    b[5] = b[6] = b[7] = 0;
    if (slot < 1 || slot >= r->nslots || yard_framed(id)) {
        r->ydropped++;
        return 0;
    }
    st = r->ystep.st[slot];
    if (st == RYS_MADE || (!st && r->ulive[slot])) {
        ev_put(r, RK_EV_YARD, b, sizeof b);
        return 0;
    }
    if (r->nyhold == YHOLD_MAX) {
        r->ydropped++;
        return 0;
    }
    r->yhold[r->nyhold].id = id;
    r->yhold[r->nyhold++].yb = b[4];
    return 0;
}

/* A create or a death of the step (ev_put): a create first puts the yards its Create held, in
   order; a death drops any held for its slot, whose create has not come. */
static void yard_step(Rec* r, unsigned kind, const unsigned char* b)
{
    unsigned id, slot, i, k = 0;
    memcpy(&id, b, 4);
    slot = id - 1u;
    if (slot < 1 || slot >= r->nslots) return;
    for (i = 0; i < r->nyhold; i++) {
        if (r->yhold[i].id != id) {
            r->yhold[k++] = r->yhold[i];
        } else if (kind == RK_EV_CREATE) {
            unsigned char y[8];
            memcpy(y, &id, 4);
            y[4] = r->yhold[i].yb;
            y[5] = y[6] = y[7] = 0;
            if (!r->ev_full && !ring_put(r, RK_EV_YARD, y, 8, NULL, 0)) r->ev_full = 1;
        } else {
            r->ydropped++;
        }
    }
    r->nyhold = k;
    rec_yard_mark(&r->ystep, slot, (unsigned char)(kind == RK_EV_CREATE ? RYS_MADE : RYS_GONE));
    r->ycallAt[slot] = r->tick;         /* THE YARD'S NUMBER counts again from here */
    r->ycalls[slot] = 0;
    r->scallAt[slot] = r->tick;         /* and THE STATE'S NUMBER */
    r->scalls[slot] = 0;
}

/* THE YARD'S NUMBER on the recording machine (tagpu_recfmt.h): SET's gate (tagpu_puppet.c,
   gate_set) calls this at SET's entry 0x480B26 for every SET YARD_OPEN, before 0x47DAC0 can
   refuse it, with the script's unit; ev_yard writes the count into the event the call makes.
   The unit is an index only by id_of's arithmetic against the level's array. Game thread. */
void tagpu_rec_yard_called(const char* unit)
{
    Rec* r;
    unsigned id, slot;
    if (!(r = ev_rec()) || r->mode == MODE_NETWORK || !(id = ev_unit(r, unit))) return;
    slot = id - 1u;
    if (slot >= r->nslots) return;
    if (r->ycallAt[slot] != r->tick) {
        r->ycallAt[slot] = r->tick;
        r->ycalls[slot] = 0;
    }
    if (r->ycalls[slot] < REC_YARD_CALLS_PAST) r->ycalls[slot]++;
}

/* THE STATE'S NUMBER on the recording machine (tagpu_recfmt.h): SET's gate calls this at SET's
   entry 0x480B26 for every SET ACTIVATION and SET ARMORED, with the script's unit; ev_state writes
   the count into the event the call makes when it changes the byte. As tagpu_rec_yard_called. */
void tagpu_rec_state_called(const char* unit)
{
    Rec* r;
    unsigned id, slot;
    if (!(r = ev_rec()) || r->mode == MODE_NETWORK || !(id = ev_unit(r, unit))) return;
    slot = id - 1u;
    if (slot >= r->nslots) return;
    if (r->scallAt[slot] != r->tick) {
        r->scallAt[slot] = r->tick;
        r->scalls[slot] = 0;
    }
    if (r->scalls[slot] < REC_STATE_CALLS_PAST) r->scalls[slot]++;
}

/* The two replies 0x47F780 and 0x47F850(unit, kind, text), before their viewer test: every
   player's. The text is the caller's string, NULL for the kind's own; it is copied no further than
   its end, as far as the engine's own copy reads it. */
static void ev_reply(void* E, unsigned root)
{
    Rec* r = ev_rec();
    const char* text;
    const char* unit=PTR(ARG(E,4));
    unsigned id, kind, n = 0;
    unsigned char b[12 + REC_TEXT_MAX];
    id=r ? ev_unit(r,unit) : mp_roots_unit(unit,0,0);
    if (!id) return;
    kind = ARG(E, 8);
    text = PTR(ARG(E, 0xC));
    memcpy(b, &id, 4);
    memcpy(b + 4, &kind, 4);
    b[8] = (unsigned char)root;
    b[9] = (unsigned char)(text != NULL);
    b[10] = b[11] = 0;
    if (text) {
        n = (unsigned)bounded_len(text, REC_TEXT_MAX);
        memcpy(b + 12, text, n);
    }
    if (r) ev_put(r, RK_EV_REPLY, b, 12 + n);
    mp_roots_push(unit,RK_EV_REPLY,b,12+n);
}

static int __cdecl ev_reply0(void* E) { cnt(0x0047F780u, ARG(E, 0), 0); ev_reply(E, 0); return 0; }
static int __cdecl ev_reply1(void* E) { cnt(0x0047F850u, ARG(E, 0), 0); ev_reply(E, 1); return 0; }

static void mp_roots_end(void)
{
    s_mp_tid=0;
    tagpu_recmp_chat_inbox_level_end(s_mp_chat_inbox);
    tagpu_recmp_named_end(s_mp_named); s_mp_named=NULL;
    tagpu_recmp_roots_end(s_mp_roots); s_mp_roots=NULL;
    tagpu_recmp_roots_queue_end(s_mp_roots_queue); s_mp_roots_queue=NULL;
    tagpu_recmp_text_end(s_mp_text); s_mp_text=NULL;
    tagpu_recmp_text_queue_end(s_mp_text_queue); s_mp_text_queue=NULL;
    s_mp_text_failed=0;
    s_nano_unit=NULL; s_nano_out=NULL;
    memset(&s_mp_level,0,sizeof s_mp_level);
    memset(s_mp_roots_seen,0,sizeof s_mp_roots_seen);
    s_mp_roots_failed=0;
}

static void mp_roots_log(const RecMpPacket* packet, unsigned applied_tick, const char* where)
{
    unsigned row, count, at=4;
    for (row=0;row<s_mp_roster.count;row++)
        if (s_mp_roster.actor[row].origin==packet->h.origin) break;
    if (row==s_mp_roster.count) return;
    memcpy(&count,packet->body,4);
    for (unsigned i=0;i<count;i++) {
        RecMpRootsEntry e;
        unsigned id, bit;
        memcpy(&e,packet->body+at,sizeof e); at+=sizeof e;
        memcpy(&id,packet->body+at,4);
        bit=e.kind==RK_EV_START_NAMED ? 1 : e.kind==RK_EV_REPLY ? 2 :
            e.kind==RK_EV_SPRAY ? 4 : e.kind==RK_EV_CREATE ? 8 :
            e.kind==RK_EV_DEATH ? 16 : e.kind==RECMP_ROOT_CREATE_BEGIN ? 64 : 32;
        if (!(s_mp_roots_seen[row]&bit)) {
            s_mp_roots_seen[row]|=bit;
            tagpu_logf("recmp: %s owned roots ID %u source tick %u seq %u applied tick %u, "
                       "%u calls %u bytes crc %08X, event %u kind %u unit %u birth %u before %u",
                       where,packet->h.origin,packet->h.tick,packet->h.sequence,applied_tick,
                       count,packet->h.bytes-(unsigned)sizeof packet->h,
                       (unsigned)Crc32_ComputeBuf(0,packet->body,packet->h.bytes-sizeof packet->h),
                       i,e.kind,id,e.birth,e.before_capture);
        }
        at+=e.bytes;
    }
}

static int mp_roots_send(void* context, unsigned origin, unsigned tick,
                          const void* body, unsigned bytes)
{
    RecMpPacket packet;
    (void)context;
    if (!tagpu_recmp_advance(s_mp_channel,tick) ||
        !tagpu_recmp_send_from(s_mp_channel,origin,RECMP_ROOTS,tick,body,bytes,&packet.h) ||
        !tagpu_recmp_roots_put(s_mp_roots,s_mp_seats,&packet.h,body,bytes,tick)) return 0;
    memcpy(packet.body,body,bytes);
    mp_roots_log(&packet,tick,"local");
    return 1;
}

static int mp_text_send(void* context, unsigned origin, unsigned tick,
                         const void* body, unsigned bytes)
{
    RecMpHeader header;
    (void)context;
    if (!tagpu_recmp_advance(s_mp_channel,tick) ||
        !tagpu_recmp_send_from(s_mp_channel,origin,RECMP_TEXT,tick,body,bytes,&header) ||
        !tagpu_recmp_text_put(s_mp_text,s_mp_seats,&header,body,bytes,tick)) return 0;
    tagpu_logf("recmp: local text batch ID %u source tick %u seq %u, %u bytes CRC %08X",
               origin,tick,header.sequence,bytes,(unsigned)Crc32_ComputeBuf(0,body,bytes));
    return 1;
}

/* Both copied queues share the producer's clock. Draining the earliest tick
   first prevents one feature from sealing a tick the other still owns, also
   during teardown when several ticks can remain. The game thread owns both. */
static int mp_events_flush(unsigned through)
{
    for (;;) {
        unsigned roots=0, text=0, tick;
        int r=tagpu_recmp_roots_queue_tick(s_mp_roots_queue,&roots);
        int t=tagpu_recmp_text_queue_tick(s_mp_text_queue,&text);
        if (r<0 || t<0) return 0;
        if (!r && !t) return 1;
        tick=r && (!t || roots<=text) ? roots : text;
        if (tick>through) return 1;
        if (r && roots==tick &&
            !tagpu_recmp_roots_queue_flush(s_mp_roots_queue,tick,mp_roots_send,NULL)) return 0;
        if (t && text==tick &&
            !tagpu_recmp_text_queue_flush(s_mp_text_queue,tick,mp_text_send,NULL)) return 0;
    }
}

/* A matching thread ID establishes ownership before following the level context.
   The fixed unit/player arrays live until level_end clears that ID on the same
   thread. Pointer arithmetic bounds the unit before reading its owner or COB;
   no COB object or remote-owned heap is followed. */
static unsigned mp_roots_unit(const char* unit, unsigned cob, int check_cob)
{
    unsigned id;
    if (!s_mp_tid || GetCurrentThreadId()!=s_mp_tid || !s_mp_channel) return 0;
    id=id_in(unit,s_mp_level.begin,REC_UNIT_BYTES,s_mp_level.nslots);
    if (id==REC_ID_BAD || id<2 || (check_cob && *(const unsigned*)(unit+U_COB)!=cob)) {
        s_mp_roots_failed=1; return 0;
    }
    {
        unsigned owner=id_in(*(const char* const*)(unit+U_OWNER),
                              s_mp_level.ta+OFF_PLAYERS,PL_STRIDE,REC_PLAYERS), ctl;
        if (owner==REC_ID_BAD || !owner) { s_mp_roots_failed=1; return 0; }
        ctl=(unsigned char)s_mp_level.ta[OFF_PLAYERS+(owner-1)*PL_STRIDE+PL_CONTROLLER];
        if (ctl==3 || ctl==4) return 0;
        if (ctl!=1 && ctl!=2) { s_mp_roots_failed=1; return 0; }
    }
    return id;
}

static int mp_roots_prepare(const char* unit, MpRootRef* out)
{
    unsigned id=mp_roots_unit(unit,0,0), owner, origin, row, tick, ctl;
    const char* player;
    const unsigned* birth;
    memset(out,0,sizeof *out);
    if (!id) return 0;
    owner=id_in(*(const char* const*)(unit+U_OWNER),
                s_mp_level.ta+OFF_PLAYERS,PL_STRIDE,REC_PLAYERS);
    if (owner==REC_ID_BAD || !owner) goto invalid;
    player=s_mp_level.ta+OFF_PLAYERS+(owner-1)*PL_STRIDE;
    ctl=(unsigned char)player[PL_CONTROLLER];
    if (ctl==3 || ctl==4) return 0;
    if (ctl!=1 && ctl!=2) goto invalid;
    memcpy(&origin,player+4,4);
    for (row=0;row<s_mp_roster.count;row++)
        if (s_mp_roster.actor[row].origin==origin) break;
    if (row==s_mp_roster.count || s_mp_roster.actor[row].seat!=owner-1 ||
        id-1<s_mp_roster.actor[row].first || id-1>s_mp_roster.actor[row].last) goto invalid;
    birth=mp_births(&s_mp_level);
    tick=*(const unsigned*)(s_mp_level.ta+OFF_GAMETIME);
    if (!birth || birth[id-1]&0x80000000u ||
        (tick!=s_mp_tick && (s_mp_tick==~0u || tick!=s_mp_tick+1))) goto invalid;
    *out=(MpRootRef){origin,tick,birth[id-1],tick!=s_mp_tick};
    return 1;
invalid:
    s_mp_roots_failed=1;
    return 0;
}

/* A destructor's return cannot reread its cleared slot or freed mover. Its
   game-thread entry saved the bounded source identity and exact incarnation. */
static void mp_roots_publish(const MpRootRef* ref, unsigned kind, const void* image, unsigned bytes)
{
    if (!tagpu_recmp_roots_queue_push(s_mp_roots_queue,ref->origin,ref->tick,ref->birth,
                                      ref->before_capture,kind,image,bytes)) s_mp_roots_failed=1;
}

static void mp_roots_push(const char* unit, unsigned kind, const void* image, unsigned bytes)
{
    MpRootRef ref;
    if (mp_roots_prepare(unit,&ref)) mp_roots_publish(&ref,kind,image,bytes);
}

/* A start of a script by name that only the owner's machine makes: the unit, the start's third
   argument (nonzero runs it at once, 0x4B0B84), its arguments and the name. */
static void ev_named(Rec* r, const char* unit, unsigned id, const char* name, unsigned now, unsigned argc,
                     const unsigned char* args)
{
    unsigned char b[24 + REC_NAME_MAX];
    unsigned n = (unsigned)bounded_len(name, REC_NAME_MAX);
    unsigned mp_valid=argc<=4 && n;
    memcpy(b, &id, 4);
    b[4] = (unsigned char)argc;
    b[5] = (unsigned char)(now != 0);
    b[6] = b[7] = 0;
    if (args) memcpy(b + 8, args, 16);
    else memset(b + 8, 0, 16);
    memcpy(b + 24, name, n);
    if (r) ev_put(r, RK_EV_START_NAMED, b, 24 + n);
    if (mp_valid) mp_roots_push(unit,RK_EV_START_NAMED,b,24+n);
    else if (s_mp_tid && GetCurrentThreadId()==s_mp_tid) s_mp_roots_failed=1;
}

void tagpu_rec_start_named(const char* unit, const char* name, int now, int argc, int a0)
{
    Rec* r = ev_rec();
    int a[4] = { 0, 0, 0, 0 };
    unsigned id;
    id=r ? ev_unit(r,unit) : mp_roots_unit(unit,0,0);
    if (!id) return;
    a[0] = a0;
    ev_named(r, unit, id, name, (unsigned)now, (unsigned)argc, (const unsigned char*)a);
}

/* THE OWNER-ONLY STARTS. Each site is a `call` of 0x4B0A70(name, 0, now, argc, a0..a3) or of
   0x4B0940(name, 0, now), both thiscall on the unit's COB object, and each loads that ecx from the
   unit's +0x9A just before, `mov ecx,[reg+0x9A]` at `mov`, with `reg` holding the unit until the
   call (DISASSEMBLED). The stub runs ev_start_site with the call's esp -- the return address, then
   the arguments -- and the registers under it, then jumps to the function as the call would.
   Two of them are made in a function a puppet never runs and also have a remote form:
   - BeginTransport 0x4113EF, VTOL_Pickup's state 3 on the transport (esi from 0x41121A), with
     run-now set, so its first part runs before the engine reads the link piece (0x411412). The
     broadcast that follows at 0x411403 starts it on a remote copy with run-now clear (the 0x10
     receiver, 0x455551), which is why the recording carries this start and not the broadcast
     (ev_start_named_bc).
   - setSFXoccupy 0x43DBE8, the water state 0x43DB50 on a change, run-now set. 0x43DB50 is called
     only by the movement pass 0x43DD20, from the owner-gated unit tick (0x48AFAA) and the 0x2C
     receiver (0x48BA46), neither of which runs on a puppet level; a playing writes +0x10A from the
     image instead (tagpu_replay.c, unit_put). */
typedef struct StartSite {
    unsigned call, mov;       /* the call, and the mov that loads its ecx                         */
    unsigned target;          /* 0x4B0A70, whose arguments are recorded, or 0x4B0940              */
    unsigned char reg;        /* the unit's register: pushad's order, EDI 0 .. EAX 7             */
    const char* what;
} StartSite;
static const StartSite START_SITES[] = {
    { 0x00489F43u, 0x00489F2Cu, 0x004B0A70u, R_ESI, "HitByWeapon" },
    { 0x00489F8Eu, 0x00489F76u, 0x004B0A70u, R_ESI, "TakeDamage" },
    { 0x00406834u, 0x00406823u, 0x004B0A70u, R_EDI, "TransportPickup" },
    { 0x004069BFu, 0x004069A6u, 0x004B0A70u, R_EDI, "TransportDrop" },
    { 0x00489898u, 0x00489880u, 0x004B0A70u, R_EDI, "TargetCleared, 0x489800" },
    { 0x00489948u, 0x00489930u, 0x004B0A70u, R_EDI, "TargetCleared, 0x4898B0" },
    { 0x0048A149u, 0x0048A131u, 0x004B0A70u, R_EDI, "TargetCleared, 0x48A0F0" },
    { 0x0048A2E0u, 0x0048A2C8u, 0x004B0A70u, R_EDI, "TargetCleared, 0x48A1E0" },
    { 0x0040F433u, 0x0040F424u, 0x004B0940u, R_EBP, "EndTransport" },
    { 0x0041148Du, 0x00411480u, 0x004B0940u, R_ESI, "EndTransport" },
    { 0x00411794u, 0x00411785u, 0x004B0940u, R_EBX, "EndTransport" },
    { 0x00411DA1u, 0x00411D92u, 0x004B0940u, R_EBX, "EndTransport" },
    { 0x00411E2Bu, 0x00411E1Eu, 0x004B0940u, R_EBP, "EndTransport" },
    { 0x004113EFu, 0x004113DDu, 0x004B0A70u, R_ESI, "BeginTransport" },
    { 0x0043DBE8u, 0x0043DBD0u, 0x004B0A70u, R_ESI, "setSFXoccupy" },
};
#define START_SITE_COUNT (sizeof START_SITES / sizeof START_SITES[0])

static int __cdecl ev_start_site(void* E, unsigned site)
{
    const StartSite* st = &START_SITES[site];
    Rec* r;
    const char* unit;
    unsigned id;
    cnt(st->call, 0, 0);
    r = ev_rec();
    unit = PTR(((const unsigned*)((const unsigned char*)E - 0x24))[st->reg]);
    id=r ? ev_unit(r,unit) : mp_roots_unit(unit,REG_ECX(E),1);
    if (!id) return 0;
    if (*(const unsigned*)(unit + U_COB) != REG_ECX(E)) {
        s_bad++;                                      /* not the unit the disassembly says */
        return 0;
    }
    ev_named(r, unit, id, PTR(ARG(E, 4)), ARG(E, 0xC), st->target == 0x004B0A70u ? ARG(E, 0x10) : 0,
             st->target == 0x004B0A70u ? (const unsigned char*)E + 0x14 : NULL);
    return 0;
}

/* THE NANO SPRAY. Its two emitters 0x4720D0(point, box, layer) and 0x472200(box, point, layer)
   are called only from fifteen order handlers, and each handler asks QueryNanoPiece 0x43E400(unit,
   out) for the point first, into a buffer on its own stack that it then passes to the emitter as
   the point (the engine map, *The nano spray*). A spray is credited to the unit of the last query
   whose out buffer is its point; the handler calls, the only way into an emitter, forget the last
   query, so a query cannot credit a spray of another handler's call. A spray with no such query is
   recorded with ID 0 and counted in skirmish; multiplayer refuses an uncredited spray. */
static int __cdecl ev_nano_query(void* E)
{
    Rec* r = ev_rec();
    cnt(0x0043E400u, ARG(E, 0), 0);
    if (r) rec_query(r, PTR(ARG(E, 4)), NULL, REC_QUERY_NANOPIECE);   /* 0x43E40B: [esi+0x9A] */
    if (r || (s_mp_tid && GetCurrentThreadId()==s_mp_tid)) {
        s_nano_unit = PTR(ARG(E, 4));
        s_nano_out = PTR(ARG(E, 8));
    }
    return 0;
}

/* the three handler calls, 0x43A21A, 0x43B87C and 0x43BB21 */
static int __cdecl ev_nano_handler(void* E)
{
    (void)E;
    if (ev_rec() || (s_mp_tid && GetCurrentThreadId()==s_mp_tid))
        s_nano_unit = NULL, s_nano_out = NULL;
    return 0;
}
static int __cdecl ev_nano_h0(void* E) { cnt(0x0043A216u, 0, 0); return ev_nano_handler(E); }
static int __cdecl ev_nano_h1(void* E) { ai_node(PTR(REG_ESI(E)), 1); cnt(0x0043B878u, 0, 0); return ev_nano_handler(E); }
static int __cdecl ev_nano_h2(void* E) { ai_node(PTR(REG_ESI(E)), 1); cnt(0x0043BB1Du, 0, 0); return ev_nano_handler(E); }

static void ev_spray(void* E, unsigned reverse)
{
    Rec* r = ev_rec();
    const void* point = PTR(ARG(E, reverse ? 8 : 4));
    const void* box = PTR(ARG(E, reverse ? 4 : 8));
    unsigned id = 0, layer = ARG(E, 0xC);
    unsigned char b[48];
    if (!r && (!s_mp_tid || GetCurrentThreadId()!=s_mp_tid)) return;
    if (s_nano_unit && point == s_nano_out)
        id=r ? ev_unit(r,s_nano_unit) : mp_roots_unit(s_nano_unit,0,0);
    else if (!r) { s_mp_roots_failed=1; return; }
    if (!id && r) r->uncredited++;
    if (!id && !r) return;
    memcpy(b, &id, 4);
    memcpy(b + 4, &reverse, 4);
    memcpy(b + 8, point, 12);
    memcpy(b + 20, box, 24);
    memcpy(b + 44, &layer, 4);
    if (r) ev_put(r, RK_EV_SPRAY, b, sizeof b);
    mp_roots_push(s_nano_unit,RK_EV_SPRAY,b,sizeof b);
}

static int __cdecl ev_spray0(void* E) { cnt(0x004720D0u, ARG(E, 0), 0); ev_spray(E, 0); return 0; }
static int __cdecl ev_spray1(void* E) { cnt(0x00472200u, ARG(E, 0), 0); ev_spray(E, 1); return 0; }

/* THE CLICKS (*The perspective*). Each of the engine's two click actions has exactly one call site
   in the image (DISASSEMBLED, the plan's E6, re-scanned 2026-10-06: every E8/E9 rel32 of the
   executable section reaching either entry, and no absolute dword anywhere in the file naming
   one, so no table or vtable calls them): the left
   action 0x498F70 only at 0x4995B3 (`e8 b8 f9 ff ff`), which a command-mode left press, a short
   still left release and an Interface-Type-0 minimap press all reach, and the right button's
   press 0x499100 only at 0x4993AC (`e8 4f fd ff ff`). Impure's order_check calls 0x499100 from
   the DLL as a cancel, which is no click and does not pass here. Both sites lie in the mode-6
   handler 0x499200 after 0x498DA0 (0x499221) stored this message's world point and region and
   after the cursor choice stored its cursor index (0x4992AD), so the fields read here are the
   ones the action acts on. Each action is stdcall(record), `ret 4`, and both start by saving ecx
   and reloading main (0x498F70, 0x499100): they read no register of their caller's. The record
   is the handler's own stack copy (0x499210..0x49921A), its wParam at +8 (0x498FA9, 0x49917A).
   The redirect records, then calls the action with the same argument. A skirmish recording's
   game thread records the click as RK_CLICK (ev_rec). A multiplayer game's contributing game
   thread (s_mp_tid) publishes it as RECMP_CLICK at the channel's capture tick, the last B2's,
   which send_from accepts until the next advance; the click runs before this frame's tick loop
   (E3), so no later tick has been advanced to. Not before the channel's first advance, which
   gives the capture tick. Everywhere else it only passes through. */
typedef void (__stdcall* PFN_Click)(void* msg);
#define E_ClickLeft      ((PFN_Click)0x00498F70u)
#define E_ClickRight     ((PFN_Click)0x00499100u)
#define CLICK_LEFT_CALL  0x004995B3u
#define CLICK_RIGHT_CALL 0x004993ACu

/* the click this message makes, for `player` (0xFF in a contribution) */
static void click_fill(const char* ta, const void* msg, unsigned button, unsigned player,
                       RecClick* c)
{
    c->player = (uint8_t)player;
    c->button = (uint8_t)button;
    c->order = (uint8_t)ta[OFF_ORDER];
    c->cursor = (uint8_t)ta[OFF_CURSOR_IX];
    c->region = (uint8_t)(ta[OFF_REGION] & 3);
    c->itype = (uint8_t)*(const unsigned*)(ta + OFF_ITYPE);
    c->keys = (uint16_t)(*(const unsigned*)((const char*)msg + 8) & REC_CLICK_KEYS);
    c->x = *(const int16_t*)(ta + OFF_POINT_X);
    c->h = *(const int16_t*)(ta + OFF_POINT_H);
    c->z = *(const int16_t*)(ta + OFF_POINT_Z);
}

#define BOARD_PER_TICK 2u      /* drawing-board bodies a capture tick                       */
#define BOARD_ROOM     128u    /* transmit slots a body leaves free: half the queue          */

void tagpu_rec_mp_board_frame(void)
{
    unsigned char body[RECMP_BODY_MAX];
    RecMpPacket packet;
    const char* ta;
    unsigned p, origin = 0, i, n;
    if (!s_mp_channel || s_mp_pov_failed) { tagpu_board_outbox_drop(); return; }
    /* the channel's own thread after its first advance, which gives the capture tick a send must
       carry (send_from refuses any other between two advances) */
    if (!s_mp_advanced || !s_mp_tid || GetCurrentThreadId() != s_mp_tid) return;
    ta = s_mp_level.ta;
    p = (unsigned char)ta[OFF_CONTROLLED];
    if (p < REC_PLAYERS) memcpy(&origin, ta + OFF_PLAYERS + p * PL_STRIDE + 4, sizeof origin);
    for (i = 0; i < s_mp_roster.count; i++)
        if (s_mp_roster.actor[i].origin == origin && s_mp_roster.actor[i].seat == p) break;
    if (i == s_mp_roster.count) tagpu_board_outbox_drop();     /* no actor of ours to send as */
    /* AT MOST BOARD_PER_TICK BODIES A CAPTURE TICK, by construction rather than by rate. A peer
       takes a mark between capture points only while it heads the delivered queue; behind any other
       kind it waits for the next capture point, which a pause holds off. Counted per tick, what one
       player's drawing adds to every peer's queue in a pause is BOARD_PER_TICK packets, however long
       the pause, so the 256-slot receive queue cannot fill with marks; the rest waits in the outbox,
       and past the outbox the pen draws nothing (tagpu_board.c, local). Half the transmit queue
       stays the capture point's own kinds'. What does not go now goes on a later frame. */
    else {
        if (s_mp_marks_tick != s_mp_tick) { s_mp_marks_tick = s_mp_tick; s_mp_marks_sent = 0; }
        while (s_mp_marks_sent < BOARD_PER_TICK && tagpu_recmp_room(s_mp_channel) > BOARD_ROOM &&
               (n = tagpu_board_outbox(body, sizeof body)) > 0) {
            if (!tagpu_recmp_send_from(s_mp_channel, origin, RECMP_MARK, s_mp_tick, body, n, NULL)) {
                s_mp_pov_failed = 1;
                return;
            }
            s_mp_marks_sent++;
        }
    }
    /* THE ORDER. Only the head is taken, and only while it is a mark: every packet still comes out
       in delivery order, and the capture point applies the rest as before. The application tick is
       the last capture point's, which no later take can be below. */
    while (tagpu_recmp_head_kind(s_mp_channel) == RECMP_MARK &&
           tagpu_recmp_take_at(s_mp_channel, &packet, s_mp_tick) == 1)
        mp_mark_apply(&packet, s_mp_tick);
}

unsigned tagpu_rec_mp_cursors(TAGPU_REC_CURSOR* out, unsigned cap)
{
    unsigned i, k, n = 0;
    if (!s_mp_channel || !s_mp_pov || !s_mp_advanced || !s_mp_tid || GetCurrentThreadId() != s_mp_tid)
        return 0;
    for (i = 0; i < s_mp_roster.count && n < cap; i++) {
        RecMpPovState st;
        RecPov pov[2], at;
        unsigned tick[2];
        if (!tagpu_recmp_pov_get(s_mp_pov, s_mp_roster.actor[i].origin, &st) || !st.count ||
            st.count > 2) continue;
        for (k = 0; k < st.count; k++) { pov[k] = st.sample[k].pov; tick[k] = st.sample[k].applied_tick; }
        if (persp_sample(st.count, pov, tick, s_mp_tick, &at) == PERSP_NONE ||
            !(at.flags & (REC_POV_WORLD | REC_POV_MINIMAP))) continue;
        out[n].seat = s_mp_roster.actor[i].seat;
        out[n].x = at.cur_x; out[n].h = at.cur_h; out[n].z = at.cur_z;
        n++;
    }
    return n;
}

/* The controlled player's click as its actor's RECMP_CLICK. A refused publication refuses the
   contribution at the next B2 (s_mp_pov_failed), since a hook cannot end the channel itself. */
static void mp_click(const void* msg, unsigned button)
{
    const char* ta = s_mp_level.ta;
    unsigned p = (unsigned char)ta[OFF_CONTROLLED], itype = *(const unsigned*)(ta + OFF_ITYPE);
    unsigned origin, i;
    RecClick c;
    if (p >= REC_PLAYERS || (unsigned char)ta[OFF_PLAYERS + p * PL_STRIDE + PL_CONTROLLER] != 1)
        return;
    if (itype > 1) {
        if (!s_mp_clicks_odd++)
            tagpu_logf("recmp: a click at tick %u is not contributed: the Interface Type "
                       "main+0x37EFA is %u, not 0 or 1", s_mp_tick, itype);
        return;
    }
    memcpy(&origin, ta + OFF_PLAYERS + p * PL_STRIDE + 4, sizeof origin);
    for (i = 0; i < s_mp_roster.count; i++)
        if (s_mp_roster.actor[i].origin == origin && s_mp_roster.actor[i].seat == p) break;
    click_fill(ta, msg, button, RECMP_POV_PLAYER, &c);
    if (i == s_mp_roster.count || !mp_pov_send(origin, RECMP_CLICK, s_mp_tick, &c, sizeof c))
        s_mp_pov_failed = 1;
}

static void __stdcall rec_click(void* msg, unsigned button)
{
    Rec* r = ev_rec();
    if (r && r->mode == MODE_SKIRMISH && !r->ev_full) {
        const char* ta = r->L.ta;
        unsigned p = (unsigned char)ta[OFF_CONTROLLED];
        unsigned itype = *(const unsigned*)(ta + OFF_ITYPE);
        if (p < REC_PLAYERS && (unsigned char)ta[OFF_PLAYERS + p * PL_STRIDE + PL_CONTROLLER] == 1) {
            if (itype > 1) {
                if (!r->clicks_odd++)
                    tagpu_logf("recorder: a click at GameTime %d is not recorded: the Interface "
                               "Type main+0x37EFA is %u, not 0 or 1", r->tick, itype);
            } else {
                RecClick c;
                click_fill(ta, msg, button, p, &c);
                ev_put(r, RK_CLICK, &c, sizeof c);
            }
        }
    } else if (s_mp_channel && s_mp_pov && s_mp_advanced && !s_mp_pov_failed && s_mp_tid &&
               GetCurrentThreadId() == s_mp_tid) {
        mp_click(msg, button);
    }
    (button == REC_CLICK_RIGHT ? E_ClickRight : E_ClickLeft)(msg);
}

/* ---- the features --------------------------------------------------------------------------- */

/* THE FEATURES: the feature grid, the wreck pool, the heads of the pool's three lists and the
   reproduction cursor (demo-recorder-skirmish-slice.md, S3a).

   WHAT IS READ, AND WHY IN BOUNDS. The grid [main+0x14287] is W x H cells of 13 bytes, row-major
   (0x481550), W and H the level's (main+0x14233, +0x14237): LoadMap allocates it (0x48399D) and
   the teardown frees it (0x483E7E, inside 0x491B60), whose entry ends the recording first. The
   pool *(main+0x1420B) holds TAGPU_LIM_WRECKS records, allocated by 0x421F20 at the level load
   and freed by the teardown (0x4221F8). The feature defs *(main+0x1426F), 0x100 bytes each, are
   read below their count main+0x14253, which only a load grows (LoadFeature 0x4224B0's callers:
   the unit defs' 0x42CCEB, the map's 0x422026 and 0x4918D9, the schema's 0x4231DE and a saved
   game's 0x424DE1). Each capture checks that the grid, W, H, the pool and the def count are the
   ones the recording began with, and ends it otherwise (REC_END_FEATURES). A cell an argument
   names is bounded by W and H, and a record by the pool's count, before anything is read there;
   a cell's back-offsets to its anchor are data, bounded again.

   WHICH CELLS CHANGED. Comparing the whole grid every iteration costs more than the capture's
   budget (7 MB on Two Continents, 21 MB on Seven Islands), and a write watch would see the draw
   write the flags of every cell it draws, every frame (0x4698A4..0x4698B0). So each writer marks
   the cells it may write, from its arguments, before it runs: the spawn 0x423C50, the destroy
   0x4246B0, FeatureDie 0x423550, the burn 0x4233A0, the damage 0x4244B0 and the swap 0x423710
   the footprint of the feature at the cell they name (and the spawn its new def's), the stamp
   0x47CC30, the clear 0x47D0E0 and the re-claim 0x47C790 the unit's footprint (+0x76, +0x78,
   +0x7E, +0x80, each an i16) -- all a cell wider each way. A search of .text for every operand
   naming the grid, and of the callers of the cell getters and the feature functions, found no
   other writer in play but the draw's bit 2 (the engine map, *The feature grid*). The capture
   compares the marked cells with its copy. A rotating sweep compares 1/SWEEP_DIV of the grid each
   iteration as well: a changed cell no writer marked is recorded when it finds it, late, and
   counted (RT_UNOBSERVED), which names a writer the search missed.

   THE POOL is compared whole each iteration: 0x18000 bytes in stock and 0x60000 raised, 7 and 26
   us under Wine with both copies cold (MEASURED 2026-09-30, a scratch program on the reference
   setup).

   THE EVENTS. A feature function called outside every other one, and outside a unit's death or
   inside its explosion (below), is a root: recorded at its entry with its arguments and the site
   that called it, and at its return with its result. The feature tick 0x424050, whose one
   caller is 0x495585, is a root at every call. Between the two
   come the simulation RNG's draws at the feature code's six calls of it (feat_draw), what the
   root nested (a COB start from a damage the tick's blast applies, 0x489CE0), and, for the tick,
   the cells that changed since the iteration's images: the unit slots the unit tick moved, which
   reproduction reads (0x424189). That is what a replay needs to run the same call to the same
   end (tagpu_replay.c). The depth is a LIFO of the return addresses the observers' `after`
   restores. Feature calls push only while this thread records; locally owned multiplayer
   deaths also push while recording is off so their return can close the contributed bracket.
   A call with neither recording nor contribution pushes nothing and has no `after`.
   A recording neither starts nor ends inside a feature call -- it starts
   and ends at a capture, at the unit tick's call, or on the teardown's entry, outside every one.

   A UNIT'S DEATH is a frame too, from the destructor's entry, where its RK_EV_DEATH is taken, to
   its return, RK_EV_DEATH_END (death_enter). A replay replays the death through the destructor,
   which makes on the host what every machine makes: the feature calls the destructor makes
   itself -- its corpse, 0x486360 at 0x486D6F -- are its own and not recorded. Its explosion,
   0x49B000 at 0x486D50, is a frame of its own (rec_blast): the explosion's damage is computed
   only on the owner's machine (the owner gate, 0x49A01B..0x49A047, passes a type-3 owner's
   explosion by: a picture), so the feature calls its area damage makes are roots, recorded
   inside the death, and a replay makes them where the host's destructor makes its explosion --
   before the corpse, in the engine's order. No feature function calls the destructor, so a
   death is never inside a feature call, and the writer refuses a recording that says otherwise.
   Deaths do not nest in stock either: a lethal hit, the cargo loop's (0x48680B) too, marks its
   unit dying (+0x110 bit 14, 0x489EE2) for the unit tick's reaper (0x48AFD1). */

#define OFF_GRID       0x14287      /* the feature grid                                          */
#define OFF_NFDEFS     0x14253      /* the feature defs' count, i32                              */
#define OFF_FDEFS      0x1426F      /* FeatureDef[]                                              */
#define OFF_WRECKS     0x1420B      /* the wreck pool                                            */
#define OFF_WR_HEADS   0x14213      /* i32 the active, settled and free lists' heads, in a row   */
#define OFF_CURSOR     0x14257      /* the reproduction cursor, a cell index the tick walks down  */
#define FD_STRIDE      0x100
#define FD_NAMELEN     0x20
#define FD_FOOTX       0x94         /* i16 the footprint, in cells                               */
#define FD_FOOTZ       0x96
#define FD_MASK        0xFE         /* bit 0: a GAF feature                                      */
#define CELL_DEF       0x08
#define CELL_DZ        0x0A         /* a footprint cell's rows and columns back to its anchor     */
#define CELL_DX        0x0B         /*   (0x4246C6..0x4246E6)                                     */
#define DEF_FOOTPRINT  0xFFFE
#define DEF_NONE       0xFFFB       /* a def at or above it is no feature: none, void, border     */
#define U_FOOT_X       0x76         /* the footprint's origin and size, i16 each (0x47CC57..0x47CCA3) */
#define U_FOOT_Z       0x78
#define U_FOOT_W       0x7E
#define U_FOOT_H       0x80
#define FOOT_MAX       64           /* a footprint is data: a larger one marks this much          */
#define SWEEP_DIV      64           /* the sweep covers the grid in this many iterations          */
#define FDEPTH_MAX     REC_DEATHS_MAX   /* the frames the capture tracks: deaths, explosions and
                                       feature calls. The deepest chain is seven: a death, its
                                       explosion, the damage, FeatureDie, the swap, the spawn and
                                       the destroy */
#define WR_POOL_BYTES  ((size_t)TAGPU_LIM_WRECKS * REC_WRECK_BYTES)

typedef unsigned (__stdcall* PFN_Rand)(unsigned n);
#define E_Rand ((PFN_Rand)0x004B6C30u)

struct Feat {
    const unsigned char* grid;  /* the level's grid, its columns and rows                     */
    unsigned       w, h;
    const unsigned char* pool;  /* the wreck pool                                             */
    unsigned       ndefs;       /* the feature defs at the start                              */
    unsigned char* gshadow;     /* the grid's bytes as last compared                          */
    unsigned char* pshadow;     /* the pool's                                                 */
    unsigned short* lo;         /* per row, the columns marked since the last compare;        */
    unsigned short* hi;         /*   lo > hi when none                                        */
    unsigned       sweep;       /* the row the rotating sweep compares next                   */
    int32_t        lists[4];    /* the heads and the cursor as the ring last carried them     */
    unsigned       unobserved;  /* cells the sweep found changed that no writer had marked    */
    unsigned       roots, draws, cells, wrecks;   /* this recording's, for its end's line     */
    int            broken;      /* the calls nested past FDEPTH_MAX                           */
};

static unsigned short s_wgids[4];                                 /* a GAF record's id rows     */
static unsigned s_nwgids;

/* the cell and wreck masks from the exclusion file, as masks_init builds the others */
static void feat_masks_row(const ReplayLayoutRow* r)
{
    unsigned char* m = r->record == RL_CELL ? s_cmask :
                       r->record == RL_WRECK3DO ? s_w3mask : s_wgmask;
    unsigned k;
    if (r->record == RL_WRECKGAF && r->target == RL_T_GAFSEQ && s_nwgids < 4)
        s_wgids[s_nwgids++] = r->offset;
    for (k = 0; k < r->size; k++)
        m[r->offset + k] &= (unsigned char)(r->mask ? ~(r->mask >> (8 * k)) : 0);
}

static const unsigned char* feat_defs(const char* ta)
{
    return *(const unsigned char* const*)(ta + OFF_FDEFS);
}

static void cell_image(const unsigned char* raw, unsigned char* img)
{
    unsigned k;
    for (k = 0; k < REC_CELL_BYTES; k++) img[k] = raw[k] & s_cmask[k];
}

/* the def field that holds `v`, as its ID (tagpu_recfmt.h, REC_SEQ_FIRST) */
static unsigned seq_id(const unsigned char* def, unsigned v)
{
    unsigned i;
    if (!v) return REC_ID_NULL;
    for (i = 0; i < REC_SEQ_FIELDS; i++)
        if (*(const unsigned*)(def + REC_SEQ_FIRST + 4 * i) == v) return i + 1;
    s_bad++;
    return REC_ID_BAD;
}

/* A record's image: laid out by its def, a GAF feature's or a 3DO one's; a def outside the defs
   is imaged as a 3DO one (replay-layout.tsv). */
static void wreck_image(const Feat* f, const unsigned char* defs, const unsigned char* raw,
                        unsigned char* img)
{
    unsigned short def;
    const unsigned char* d;
    unsigned k;
    memcpy(&def, raw + REC_WRECK_DEF, 2);
    d = defs && def < f->ndefs ? defs + (size_t)def * FD_STRIDE : NULL;
    if (!d || !(d[FD_MASK] & 1)) {
        for (k = 0; k < REC_WRECK_BYTES; k++) img[k] = raw[k] & s_w3mask[k];
        return;
    }
    for (k = 0; k < REC_WRECK_BYTES; k++) img[k] = raw[k] & s_wgmask[k];
    for (k = 0; k < s_nwgids; k++) {
        unsigned id = s_wgids[k] == REC_WRECK_SEQ2 && !(raw[REC_WRECK_FLAGS] & REC_WRECK_SHADOW)
                    ? REC_ID_NULL : seq_id(d, *(const unsigned*)(raw + s_wgids[k]));
        memcpy(img + s_wgids[k], &id, 4);
    }
}

/* a record's ID from its address: one more than its index, 0 for NULL */
static unsigned wreck_id(const Feat* f, unsigned p)
{
    size_t off;
    if (!p) return REC_ID_NULL;
    if ((const unsigned char*)(size_t)p < f->pool) return REC_ID_BAD;
    off = (size_t)((const unsigned char*)(size_t)p - f->pool);
    if (off % REC_WRECK_BYTES || off >= WR_POOL_BYTES) return REC_ID_BAD;
    return (unsigned)(off / REC_WRECK_BYTES) + 1;
}

/* the rect [x0, x1) x [z0, z1), clamped to the grid, into the rows' marks */
static void mark(Feat* f, int x0, int z0, int x1, int z1)
{
    int z;
    if (x0 < 0) x0 = 0;
    if (z0 < 0) z0 = 0;
    if (x1 > (int)f->w) x1 = (int)f->w;
    if (z1 > (int)f->h) z1 = (int)f->h;
    for (z = z0; z < z1 && x0 < x1; z++) {
        if (x0 < f->lo[z]) f->lo[z] = (unsigned short)x0;
        if (x1 - 1 > f->hi[z]) f->hi[z] = (unsigned short)(x1 - 1);
    }
}

static int clamp_foot(int v) { return v < 1 ? 1 : v > FOOT_MAX ? FOOT_MAX : v; }

/* a def's footprint at (x, z), a cell wider each way */
static void mark_def(Feat* f, const unsigned char* defs, int x, int z, unsigned def)
{
    int fw = 1, fh = 1;
    if (defs && def < f->ndefs) {
        fw = clamp_foot(*(const short*)(defs + (size_t)def * FD_STRIDE + FD_FOOTX));
        fh = clamp_foot(*(const short*)(defs + (size_t)def * FD_STRIDE + FD_FOOTZ));
    }
    mark(f, x - 1, z - 1, x + fw + 1, z + fh + 1);
}

/* the feature at (x, z): its anchor, through a footprint cell's back-offsets, and its footprint */
static void mark_feature(Feat* f, const unsigned char* defs, int x, int z)
{
    const unsigned char* c;
    unsigned short def;
    if (x < 0 || z < 0 || x >= (int)f->w || z >= (int)f->h) return;
    c = f->grid + ((size_t)z * f->w + (unsigned)x) * REC_CELL_BYTES;
    memcpy(&def, c + CELL_DEF, 2);
    if (def == DEF_FOOTPRINT) {
        x -= c[CELL_DX];
        z -= c[CELL_DZ];
        if (x < 0 || z < 0) return;
        c = f->grid + ((size_t)z * f->w + (unsigned)x) * REC_CELL_BYTES;
        memcpy(&def, c + CELL_DEF, 2);
    }
    mark_def(f, defs, x, z, def);
}

/* the column and row of a cell the engine names by address; 0 when it is not one */
static int cell_xz(const Feat* f, unsigned p, int* x, int* z)
{
    size_t off;
    if ((const unsigned char*)(size_t)p < f->grid) return 0;
    off = (size_t)((const unsigned char*)(size_t)p - f->grid);
    if (off % REC_CELL_BYTES || off / REC_CELL_BYTES >= (size_t)f->w * f->h) return 0;
    *x = (int)(off / REC_CELL_BYTES % f->w);
    *z = (int)(off / REC_CELL_BYTES / f->w);
    return 1;
}

static void put_xz(unsigned char* b, int ok, int x, int z)
{
    unsigned short v[2];
    v[0] = ok ? (unsigned short)x : 0xFFFF;
    v[1] = ok ? (unsigned short)z : 0xFFFF;
    memcpy(b, v, 4);
}

/* a run of `n` cells of row z from column x, images from `raw`; 0 when it does not fit */
static int cells_put(Rec* r, unsigned x, unsigned z, const unsigned char* raw, unsigned n)
{
    unsigned char* at = ring_take(r, 8 + n * REC_CELL_BYTES);
    unsigned short h[4];
    unsigned k;
    if (!at) return 0;
    h[0] = (unsigned short)x;
    h[1] = (unsigned short)z;
    h[2] = (unsigned short)n;
    h[3] = 0;
    memcpy(at + 4, h, 8);
    for (k = 0; k < n; k++)
        cell_image(raw + (size_t)k * REC_CELL_BYTES, at + 12 + (size_t)k * REC_CELL_BYTES);
    ring_commit(r, at, RK_CELLS, 8 + n * REC_CELL_BYTES);
    r->feat->cells += n;
    return 1;
}

static int cell_moved(const unsigned char* a, const unsigned char* b)
{
    unsigned k;
    for (k = 0; k < REC_CELL_BYTES; k++)
        if ((a[k] ^ b[k]) & s_cmask[k]) return 1;
    return 0;
}

/* Row z's columns [x0, x1]: each run of cells whose image moved goes into the ring; with `update`
   the copy takes the row's bytes. `found` counts the cells recorded. 0 when the ring is full. */
static int row_compare(Rec* r, Feat* f, unsigned z, unsigned x0, unsigned x1, int update,
                       unsigned* found)
{
    size_t at = ((size_t)z * f->w + x0) * REC_CELL_BYTES;
    const unsigned char* live = f->grid + at;
    unsigned char* sh = f->gshadow + at;
    unsigned n = x1 - x0 + 1, i = 0;
    if (!memcmp(live, sh, (size_t)n * REC_CELL_BYTES)) return 1;
    while (i < n) {
        unsigned j = i;
        while (j < n && j - i < REC_CELLS_MAX &&
               cell_moved(live + (size_t)j * REC_CELL_BYTES, sh + (size_t)j * REC_CELL_BYTES))
            j++;
        if (j > i) {
            if (!cells_put(r, x0 + i, z, live + (size_t)i * REC_CELL_BYTES, j - i)) return 0;
            if (found) *found += j - i;
        } else {
            j = i + 1;                          /* equal, or the draw's bit alone */
        }
        if (update)
            memcpy(sh + (size_t)i * REC_CELL_BYTES, live + (size_t)i * REC_CELL_BYTES,
                   (size_t)(j - i) * REC_CELL_BYTES);
        i = j;
    }
    return 1;
}

/* every marked row's marked columns, at an iteration's images; the marks are cleared as they are
   compared */
static int cells_marked(Rec* r, Feat* f)
{
    unsigned z;
    for (z = 0; z < f->h; z++) {
        if (f->lo[z] > f->hi[z]) continue;
        if (!row_compare(r, f, z, f->lo[z], f->hi[z], 1, NULL)) return 0;
        f->lo[z] = 0xFFFF;
        f->hi[z] = 0;
    }
    return 1;
}

/* The same cells at the feature tick's entry, for its event: what changed since the iteration's
   images, which the tick reads. The copy and the marks stay as they were, so the next iteration's
   images carry every cell that changed since this one's, and the images stay the world at their
   iteration: a snapshot is one (tagpu_recwriter.c). */
static int cells_tick(Rec* r, Feat* f)
{
    unsigned z;
    for (z = 0; z < f->h; z++)
        if (f->lo[z] <= f->hi[z] && !row_compare(r, f, z, f->lo[z], f->hi[z], 0, NULL)) return 0;
    return 1;
}

static int cells_sweep(Rec* r, Feat* f)
{
    unsigned k, rows = (f->h + SWEEP_DIV - 1) / SWEEP_DIV, was = f->unobserved;
    for (k = 0; k < rows; k++) {
        if (!row_compare(r, f, f->sweep, 0, f->w - 1, 1, &f->unobserved)) return 0;
        f->sweep = (f->sweep + 1) % f->h;
    }
    if (!was && f->unobserved)
        tagpu_logf("recorder: the sweep found %u grid cells changed that no writer marked, first "
                   "at GameTime %d: a writer the capture does not observe", f->unobserved,
                   r->tick + 1);
    return 1;
}

/* The grid's first image: every cell, into the ring's `grid`, which RK_GRID hands the writer. */
static int grid_first(Rec* r, Feat* f)
{
    size_t n = (size_t)f->w * f->h, k;
    unsigned char* img = r->ring->grid;
    unsigned short wh[2];
    memcpy(f->gshadow, f->grid, n * REC_CELL_BYTES);
    for (k = 0; k < n; k++)
        cell_image(f->gshadow + k * REC_CELL_BYTES, img + k * REC_CELL_BYTES);
    for (k = 0; k < f->h; k++) {
        f->lo[k] = 0xFFFF;
        f->hi[k] = 0;
    }
    wh[0] = (unsigned short)f->w;
    wh[1] = (unsigned short)f->h;
    if (!ring_put(r, RK_GRID, wh, 4, NULL, 0)) return 0;
    f->cells += (unsigned)n;
    return 1;
}

/* every record whose bytes moved since the copy; the copy starts zero, so the first iteration
   carries every record that is not */
static int wrecks_cap(Rec* r, Feat* f, const char* ta)
{
    const unsigned char* defs = feat_defs(ta);
    size_t i;
    if (!memcmp(f->pool, f->pshadow, WR_POOL_BYTES)) return 1;
    for (i = 0; i < TAGPU_LIM_WRECKS; i++) {
        const unsigned char* raw = f->pool + i * REC_WRECK_BYTES;
        unsigned char* sh = f->pshadow + i * REC_WRECK_BYTES;
        unsigned char* at;
        unsigned short ix[2];
        if (!memcmp(raw, sh, REC_WRECK_BYTES)) continue;
        at = ring_take(r, 4 + REC_WRECK_BYTES);
        if (!at) return 0;
        ix[0] = (unsigned short)i;
        ix[1] = 0;
        memcpy(at + 4, ix, 4);
        wreck_image(f, defs, raw, at + 8);
        ring_commit(r, at, RK_WRECK, 4 + REC_WRECK_BYTES);
        memcpy(sh, raw, REC_WRECK_BYTES);
        f->wrecks++;
    }
    return 1;
}

static int lists_cap(Rec* r, Feat* f, const char* ta)
{
    int32_t v[4];
    memcpy(v, ta + OFF_WR_HEADS, 12);
    memcpy(&v[3], ta + OFF_CURSOR, 4);
    if (!memcmp(v, f->lists, sizeof v)) return 1;
    if (!ring_put(r, RK_FEATURES, v, sizeof v, NULL, 0)) return 0;
    memcpy(f->lists, v, sizeof v);
    return 1;
}

/* the level's grid, pool and defs are still the ones the recording began with */
static int feat_same(const Feat* f, const char* ta)
{
    return !f->broken && *(const unsigned char* const*)(ta + OFF_GRID) == f->grid &&
           *(const unsigned*)(ta + OFF_GRID_W) == f->w &&
           *(const unsigned*)(ta + OFF_GRID_H) == f->h &&
           *(const unsigned char* const*)(ta + OFF_WRECKS) == f->pool &&
           *(const unsigned*)(ta + OFF_NFDEFS) == f->ndefs;
}

/* 1 done, 0 the ring is full, -1 the features are not the recording's */
static int cap_features(Rec* r, const Level* L)
{
    Feat* f = r->feat;
    if (!feat_same(f, L->ta)) return -1;
    if (r->first) {
        if (!grid_first(r, f)) return 0;
    } else if (!cells_marked(r, f) || !cells_sweep(r, f)) {
        return 0;
    }
    return wrecks_cap(r, f, L->ta) && lists_cap(r, f, L->ta);
}

static unsigned feat_unobserved(const Rec* r) { return r->feat ? r->feat->unobserved : 0; }

static void feat_log(const Rec* r)
{
    const Feat* f = r->feat;
    if (!f) return;
    tagpu_logf("recorder: the features: a %u x %u grid; %u cell images, %u wreck records, %u feature "
               "roots, %u draws recorded; %u cells the sweep found unmarked", f->w, f->h, f->cells,
               f->wrecks, f->roots, f->draws, f->unobserved);
}

/* FNV-1a over every def's name, as RT_FEATURES states it */
static unsigned fdefs_hash(const char* ta, unsigned n)
{
    return names_hash((const char*)feat_defs(ta), n, FD_STRIDE, FD_NAMELEN);
}

static void feat_free(Feat* f)
{
    if (!f) return;
    if (f->gshadow) VirtualFree(f->gshadow, 0, MEM_RELEASE);
    if (f->pshadow) VirtualFree(f->pshadow, 0, MEM_RELEASE);
    if (f->lo) HeapFree(GetProcessHeap(), 0, f->lo);
    if (f->hi) HeapFree(GetProcessHeap(), 0, f->hi);
    HeapFree(GetProcessHeap(), 0, f);
}

/* Everything the features' capture needs, taken with the rest at the start: the copies, the
   marks and the ring's first-image buffer. NULL, logged, when the level has no grid or pool, or
   no memory. */
static Feat* feat_start(const char* ta, RecRing* g)
{
    Feat* f = (Feat*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof *f);
    size_t cells;
    unsigned z;
    if (!f) return NULL;
    f->grid = *(const unsigned char* const*)(ta + OFF_GRID);
    f->w = *(const unsigned*)(ta + OFF_GRID_W);
    f->h = *(const unsigned*)(ta + OFF_GRID_H);
    f->pool = *(const unsigned char* const*)(ta + OFF_WRECKS);
    f->ndefs = *(const unsigned*)(ta + OFF_NFDEFS);
    if (!f->grid || !f->pool || !feat_defs(ta) || !f->w || !f->h || f->w > 0xFFFF ||
        f->h > 0xFFFF || f->ndefs > 0xFFFB) {
        tagpu_logf("recorder: FAILED the feature grid (%u x %u), the wreck pool or the feature "
                   "defs (%u) are not a level's: not recording", f->w, f->h, f->ndefs);
        feat_free(f);
        return NULL;
    }
    cells = (size_t)f->w * f->h;
    f->gshadow = (unsigned char*)VirtualAlloc(NULL, cells * REC_CELL_BYTES,
                                              MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    f->pshadow = (unsigned char*)VirtualAlloc(NULL, WR_POOL_BYTES, MEM_COMMIT | MEM_RESERVE,
                                              PAGE_READWRITE);
    f->lo = (unsigned short*)HeapAlloc(GetProcessHeap(), 0, f->h * sizeof *f->lo);
    f->hi = (unsigned short*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, f->h * sizeof *f->hi);
    g->grid = (unsigned char*)VirtualAlloc(NULL, cells * REC_CELL_BYTES, MEM_COMMIT | MEM_RESERVE,
                                           PAGE_READWRITE);
    if (!f->gshadow || !f->pshadow || !f->lo || !f->hi || !g->grid) {
        tagpu_logf("recorder: FAILED no memory for the feature grid's copies (%u x %u cells): "
                   "not recording", f->w, f->h);
        feat_free(f);
        return NULL;
    }
    for (z = 0; z < f->h; z++) f->lo[z] = 0xFFFF;
    f->lists[0] = f->lists[1] = f->lists[2] = f->lists[3] = INT32_MIN;
    return f;
}

/* ---- the features' hooks ---- */

/* A feature call, a unit's death or its explosion in progress. A feature call made inside a
   feature call is part of it, and inside a death the destructor's own; inside the death's
   explosion it is a root (*The features*, A UNIT'S DEATH). `id` is a death's unit's ID. */
#define FR_DEATH       FR_ROOTS
#define FR_BLAST       (FR_ROOTS + 1)
typedef struct FFrame { unsigned ret, id; unsigned char root, recorded, owner; MpRootRef mp; } FFrame;
static FFrame   s_fstack[FDEPTH_MAX];
static unsigned s_fdepth;           /* moved only by game-thread feature/death frames */

/* inside a recorded feature call, or inside the recorded death of unit `id` (THE YARD RULE) */
static int yard_framed(unsigned id)
{
    unsigned i;
    for (i = 0; i < s_fdepth; i++)
        if (s_fstack[i].recorded &&
            (s_fstack[i].root < FR_ROOTS || (s_fstack[i].root == FR_DEATH && s_fstack[i].id == id)))
            return 1;
    return 0;
}
static unsigned char s_fphase;      /* the step's phase (tagpu_rec_phase), on the game thread    */
static unsigned short s_turn;       /* the unit tick's turn: 0 before its first, a slot, then
                                       REC_TURN_AFTER from the projectile tick on (THE CONTEST
                                       ORDER, tagpu_recfmt.h); game thread                      */
static unsigned short s_key;        /* the key a playing holds: the step's last footprint event's */
static unsigned char s_relinked;    /* the turn unit has relinked in its turn (foot_order)       */

/* Only a timing accumulator runs between the unit tick's return 0x4954F2 and the projectile
   tick's call 0x495513 [DISASSEMBLED], so from the projectile phase on every call is after the
   tick's last turn. */
void __cdecl tagpu_rec_phase(unsigned phase)
{
    s_fphase = (unsigned char)phase;
    if (phase >= REC_PHASE_PROJ) {
        s_turn = REC_TURN_AFTER;
        s_relinked = 0;
    }
}

/* THE CONTEST ORDER's turn: the unit the unit tick's loop is on, at its slice site, before the
   slice (tagpu_patches.c, unit_slice), for every unit the loop reaches. A skirmish's turns ascend
   by slot (0x48AD30: each block ascending, the blocks with the records, 0x4854A0); one that does
   not is counted, since a playing places by slot. */
void tagpu_rec_turn(const char* unit)
{
    Rec* r = ev_rec();
    unsigned id;
    if (!r || r->mode == MODE_NETWORK) return;
    /* a new turn: the last one's relink no longer keys anything, whatever this unit is */
    s_relinked = 0;
    if (!(id = ev_unit(r, unit))) {
        r->unordered++;
        return;
    }
    if (s_turn && (s_turn == REC_TURN_AFTER || id - 1u <= s_turn)) r->unordered++;
    s_turn = (unsigned short)(id - 1u);
}

/* THE CONTEST ORDER on the recording machine: an RK_EV_TURN just before a top-level footprint
   event whose key is not the one a reader infers (rec_turn_implicit). ev_put's ring_put follows
   at once, so nothing stands between the two; yard_step has put a create's own yards before it,
   and those are checks, not calls, which take no key. Top-level here is the readers' top level:
   every frame on s_fstack is a recorded feature call or death, or nested in one. A turn that came
   back below the step's last key was counted where it came (tagpu_rec_turn), and the key stays
   where it was, so the stream never takes its keys back.
   An event made after the turn unit's own relink -- its walk class's run-now COB pass (0x43DD5D)
   or its water state's setSFXoccupy start (0x43DD65), whose threads can attach, drop or open a
   yard, and its death -- is keyed s+1, or REC_TURN_AFTER past the last slot: the playing then
   places s itself before it, where its relink put it, and no other unit, since none has a slot
   between. The next turn is above s, so the keys still ascend. 0: the record did not fit. */
static int turn_put(Rec* r, unsigned kind, const unsigned char* b)
{
    unsigned id, imp, key, turn = s_turn;
    if (r->mode == MODE_NETWORK || !(REC_SKIRMISH_HOLDS & RECL_CELLS) || s_fdepth ||
        !rec_turn_follows(kind))
        return 1;
    memcpy(&id, b, 4);
    imp = rec_turn_implicit(kind, id - 1u, s_key);
    if (s_relinked && turn != REC_TURN_AFTER) {
        turn = turn + 1u < r->nslots ? turn + 1u : REC_TURN_AFTER;
        r->afterlink++;
    }
    key = turn < s_key ? s_key : turn;
    s_key = (unsigned short)key;
    if (key != imp) {
        unsigned char t[4] = { (unsigned char)key, (unsigned char)(key >> 8), 0, 0 };
        if (!ring_put(r, RK_EV_TURN, t, 4, NULL, 0)) return 0;
    }
    return 1;
}

/* The root's arguments after its site, into `b`, and the cells it may write marked; the bytes
   written. A pointer argument is read no further than the function reads it. */
static unsigned root_args(Rec* r, Feat* f, void* E, unsigned root, unsigned char* b)
{
    const unsigned char* defs = feat_defs(r->L.ta);
    int x = 0, z = 0, ok;
    unsigned v;
    switch (root) {
    case FR_SPAWN: {
        unsigned short def = (unsigned short)ARG(E, 8), turn[3] = { 0, 0, 0 }, pad = 0;
        const int* pos = (const int*)PTR(ARG(E, 12));
        const unsigned short* tn = (const unsigned short*)PTR(ARG(E, 16));
        int p3[3] = { 0, 0, 0 };
        ok = cell_xz(f, ARG(E, 4), &x, &z);
        put_xz(b, ok, x, z);
        memcpy(b + 4, &def, 2);
        b[6] = (unsigned char)(ARG(E, 20) & 0xF);
        b[7] = (unsigned char)((pos ? 1 : 0) | (tn ? 2 : 0));
        if (pos) memcpy(p3, pos, 12);                  /* 0x423E28..0x423E38 */
        if (tn) memcpy(turn, tn, 6);                   /* 0x423E9B..0x423EA2 */
        memcpy(b + 8, p3, 12);
        memcpy(b + 20, turn, 6);
        memcpy(b + 26, &pad, 2);
        if (ok) {
            mark_feature(f, defs, x, z);
            mark_def(f, defs, x, z, def);
        }
        return 28;
    }
    case FR_DESTROY:
        ok = cell_xz(f, ARG(E, 4), &x, &z);
        put_xz(b, ok, x, z);
        v = ARG(E, 8);
        memcpy(b + 4, &v, 4);
        if (ok) mark_feature(f, defs, x, z);
        return 8;
    case FR_DAMAGE:
        ok = cell_xz(f, ARG(E, 4), &x, &z);
        put_xz(b, ok, x, z);
        v = ARG(E, 8);
        memcpy(b + 4, &v, 4);
        v = ARG(E, 12);
        memcpy(b + 8, &v, 4);
        v = id_of(&r->L, RL_T_WEAPON, PTR(ARG(E, 16)));
        memcpy(b + 12, &v, 4);
        if (ok) mark_feature(f, defs, x, z);
        return 16;
    case FR_DIE:
    case FR_BURN:
    case FR_SWAP:
        v = ARG(E, 4);
        memcpy(b, &v, 4);
        x = (int)v;
        v = ARG(E, 8);
        memcpy(b + 4, &v, 4);
        z = (int)v;
        v = ARG(E, 12);
        memcpy(b + 8, &v, 4);
        mark_feature(f, defs, x, z);
        return 12;
    case FR_CORPSE: {
        /* What 0x486360 reads of its unit, which it writes none of: the type +0x92 (0x486368,
           0x486404), the cell +0x76/+0x78 (0x4863B7, 0x4863BB), the position +0x6A and the turn
           +0x64 by address (0x4863D0, 0x4863F1, 0x48642C), and +0xFF (0x4863EB, 0x486426). Its
           spawn marks the cells it writes, a nested root of its own */
        const char* u = PTR(ARG(E, 4));
        unsigned id = REC_ID_BAD;
        memset(b, 0, 32);
        if (ev_unit(r, u)) {
            id = id_of(&r->L, RL_T_TYPE, *(const char* const*)(u + U_TYPE));
            b[6] = (unsigned char)u[0xFF];
            memcpy(b + 8, u + 0x76, 4);
            memcpy(b + 12, u + 0x6A, 12);
            memcpy(b + 24, u + 0x64, 6);
        }
        memcpy(b, &id, 4);
        b[4] = (unsigned char)ARG(E, 8);
        b[5] = (unsigned char)ARG(E, 12);
        return 32;
    }
    default:
        return 0;
    }
}

static int feat_enter(void* E, unsigned root)
{
    Rec* r = ev_rec();
    Feat* f;
    FFrame* fr;
    unsigned char b[8 + REC_ROOT_ARGS_MAX];
    unsigned n;
    if (!r || !(f = r->feat)) return 0;
    if (s_fdepth >= FDEPTH_MAX) {
        f->broken = 1;                  /* the next capture ends the recording */
        return 0;
    }
    n = root_args(r, f, E, root, b + 8);
    fr = &s_fstack[s_fdepth];
    fr->ret = ARG(E, 0);
    fr->id = 0;
    fr->root = (unsigned char)root;
    {
        const FFrame* up = s_fdepth ? &s_fstack[s_fdepth - 1] : NULL;
        /* the corpse is a root directly inside the death that is recorded; anything else is one
           outside every frame or inside an explosion */
        fr->recorded = root == FR_CORPSE ? (up && up->root == FR_DEATH && up->recorded)
                                         : (!up || up->root == FR_BLAST);
    }
    if (fr->recorded) {
        unsigned site = ARG(E, 0) - 5;
        b[0] = (unsigned char)root;
        b[1] = s_fphase;
        b[2] = b[3] = 0;
        memcpy(b + 4, &site, 4);
        ev_put(r, RK_EV_FEATURE, b, 8 + n);
        f->roots++;
        if (root == FR_TICK && !r->ev_full && !cells_tick(r, f)) {
            r->ev_full = 1;
            tagpu_logf("recorder: the feature tick's cells did not fit in the ring after GameTime "
                       "%d: the recording ends at the next iteration", r->tick);
        }
    }
    s_fdepth++;
    return 1;
}

static void* __cdecl feat_leave(unsigned* regs)
{
    FFrame* fr = &s_fstack[--s_fdepth];
    Rec* r;
    /* the corpse's spawn, nested in it: the record it took is the corpse's END */
    if (fr->root == FR_SPAWN && s_fdepth && s_fstack[s_fdepth - 1].root == FR_CORPSE &&
        s_fstack[s_fdepth - 1].recorded && (r = ev_rec()) != NULL && r->feat)
        s_fstack[s_fdepth - 1].id = wreck_id(r->feat, regs[7]);
    if (fr->recorded && (r = ev_rec()) != NULL && r->feat) {
        unsigned char b[8];
        unsigned v = regs[7];
        /* 0x423C50 hands back the record it took or 0, and 0x423710 its spawn's, or 0 for no
           cell, or a value that is no record for a cell holding no feature (0x423734 ->
           0x4237C3), which wreck_id makes REC_ID_BAD on both machines; 0x4246B0 a 0 or 1
           (0x4246F2, 0x42471E, 0x42482A); the others end on a network send's or a field's
           value; 0x486360's END is the record its spawn took, 0 for none */
        if (fr->root == FR_SPAWN || fr->root == FR_SWAP) v = wreck_id(r->feat, v);
        else if (fr->root == FR_CORPSE) v = fr->id;
        else if (fr->root != FR_DESTROY) v = 0;
        b[0] = fr->root;
        b[1] = b[2] = b[3] = 0;
        memcpy(b + 4, &v, 4);
        ev_put(r, RK_EV_FEATURE_END, b, 8);
    }
    return (void*)(size_t)fr->ret;
}

/* Reserve the return frame before publishing a death to either recording or
   contribution storage. Exhaustion makes the applicable capture incomplete. */
static int death_room(Rec* r)
{
    if (s_fdepth < FDEPTH_MAX) return 1;
    if (r) r->feat->broken = 1;
    if (s_mp_tid==GetCurrentThreadId()) s_mp_roots_failed=1;
    return 0;
}

/* The destructor's entry, once its RK_EV_DEATH is copied: the death is a frame, so the feature calls
   it makes itself are its own (*The features*, A UNIT'S DEATH). Nothing about the grid is marked
   here: each call it makes marks its own. */
static int death_enter(Rec* r, void* E, unsigned id, unsigned owner, const MpRootRef* mp)
{
    FFrame* fr = &s_fstack[s_fdepth++];
    fr->ret = ARG(E, 0);
    fr->id = id;
    fr->root = FR_DEATH;
    fr->recorded = r != NULL;
    fr->owner = (unsigned char)owner;
    fr->mp = *mp;
    return 1;
}

/* After the destructor: an owner whose live count it took to 0 was eliminated in this death
   (0x486DFC, 0x486E54). */
static void* __cdecl death_leave(unsigned* regs)
{
    FFrame* fr = &s_fstack[--s_fdepth];
    Rec* r = ev_rec();
    (void)regs;
    if (fr->recorded && r) {
        ev_put(r, RK_EV_DEATH_END, &fr->id, 4);
        if (fr->owner < REC_PLAYERS &&
            !*(const unsigned short*)(r->L.ta + OFF_PLAYERS + (size_t)fr->owner * PL_STRIDE + PL_LIVE))
            r->defeat[fr->owner] = *(const unsigned*)(r->L.ta + OFF_GAMETIME);
    }
    if (fr->mp.origin) mp_roots_publish(&fr->mp,RK_EV_DEATH_END,&fr->id,4);
    return (void*)(size_t)fr->ret;
}

/* The destructor's explosion, 0x49B000(unit, selfd), `ret 8`, whose call at 0x486D50 comes here
   (THE INSTALL): a frame while this thread records. Then, on a puppet host replaying the death,
   the replay makes the feature calls the recording's explosion made (tagpu_replay_blast). */
typedef void (__stdcall* PFN_Blast)(char* unit, unsigned selfd);
#define E_Blast    ((PFN_Blast)0x0049B000u)
#define BLAST_CALL 0x00486D50u

static void __stdcall rec_blast(char* unit, unsigned selfd)
{
    Rec* r = ev_rec();
    int framed = 0;
    if (r && r->feat) {
        if (s_fdepth < FDEPTH_MAX) {
            FFrame* fr = &s_fstack[s_fdepth++];
            fr->ret = fr->id = 0;
            fr->root = FR_BLAST;
            fr->recorded = 0;
            framed = 1;
        } else {
            r->feat->broken = 1;
        }
    }
    E_Blast(unit, selfd);
    if (framed) s_fdepth--;
    tagpu_replay_blast(unit);
}

/* the feature functions' entries, by RecRoot, for the counts */
static const unsigned FEAT_VA[FR_CORPSE] = { 0x00424050u, 0x00423C50u, 0x004246B0u, 0x00423550u,
                                            0x004233A0u, 0x004244B0u, 0x00423710u };
static int feat_counted(void* E, unsigned root)
{
    cnt(FEAT_VA[root], ARG(E, 0), 0);
    return feat_enter(E, root);
}
static int __cdecl ob_tick(void* E) { return feat_counted(E, FR_TICK); }
static int __cdecl ob_spawn(void* E) { return feat_counted(E, FR_SPAWN); }
static int __cdecl ob_destroy(void* E) { return feat_counted(E, FR_DESTROY); }
static int __cdecl ob_die(void* E) { return feat_counted(E, FR_DIE); }
static int __cdecl ob_burn(void* E) { return feat_counted(E, FR_BURN); }
static int __cdecl ob_damage(void* E) { return feat_counted(E, FR_DAMAGE); }
static int __cdecl ob_swap(void* E) { return feat_counted(E, FR_SWAP); }

/* The corpse helper 0x486360(unit, level, smoke), the destructor's only call of it (0x486D6F; no
   other call or stored address in the image). In a multiplayer recording it is a root of its own
   inside the death, FR_CORPSE: the host's destructor runs at its owner's time and makes no corpse,
   and the corpse comes from this root (tagpu_replay.c, THE DEATHS ON A MULTIPLAYER LEVEL). In a
   skirmish recording the replay's destructor makes it: no frame, and no count, which would add a
   row to every skirmish recording's counts. */
static int __cdecl ob_corpse(void* E)
{
    Rec* r = ev_rec();
    if (!r || !r->feat || r->mode != MODE_NETWORK) return 0;
    return feat_enter(E, FR_CORPSE);
}

/* THE CONTEST ORDER's closed list (tagpu_recfmt.h): every direct call of the three writers in the
   file, by its return, and none of them is stored as an address anywhere in the file
   (DISASSEMBLED, a call scan and a dword scan of the whole file). A playing orders a relink by
   its unit's turn, and the rest by their events; anything else is counted. */
static const struct { unsigned ra; unsigned char turn; } FOOT_SITES[] = {
    { 0x0043DA14u, 1 },  /* the relink's clear 0x43DA0F (0x43D6D0, the movement pass's 0x43DD55)  */
    { 0x0043DA46u, 1 },  /* the relink's stamp 0x43DA41                                         */
    { 0x0048AA70u, 1 },  /* set-position's clear 0x48AA6B: the carried relink's 0x43D775 is the
                            turn unit's; Teleport's 0x406BC0 is its RK_EV_PLACE's (s_place)     */
    { 0x0048AA9Fu, 1 },  /* set-position's stamp 0x48AA9A                                      */
    { 0x00486114u, 0 },  /* the create's stamp 0x48610F: its RK_EV_CREATE                      */
    { 0x0047CBDBu, 0 },  /* the death's clear 0x47CBD6 (0x47CBD0, the destructor's 0x48682D)   */
    { 0x0047DB02u, 0 },  /* YARD_OPEN's re-claim 0x47DAFD: its RK_EV_YARD                      */
    { 0x0047ED3Au, 0 },  /* the walk's callback 0x47ED35, inside a clear's or a re-claim's walk */
};

static unsigned s_place;   /* the ID rec_teleport's set-position moves, while it runs; else 0 */

/* One writer call by its return `ra`, on unit `id` (0: no slot). The returns the list does not
   hold -- CreateFromNetwork's 0x486311 and the 0x2C receiver's 0x48B68A and 0x48B6BE among them --
   run in no skirmish; a relink is ordered only as the turn unit's own, a set-position on another
   unit only as the RK_EV_PLACE just written for it (THE TELEPORT). */
static void foot_order(Rec* r, unsigned ra, unsigned id)
{
    unsigned i;
    for (i = 0; i < sizeof FOOT_SITES / sizeof FOOT_SITES[0]; i++)
        if (FOOT_SITES[i].ra == ra) break;
    if (i == sizeof FOOT_SITES / sizeof FOOT_SITES[0] ||
        (FOOT_SITES[i].turn && !(s_place && id == s_place) &&
         (!s_turn || s_turn == REC_TURN_AFTER || !id || id - 1u != s_turn)))
        r->unordered++;
    else if (FOOT_SITES[i].turn && !s_place)
        s_relinked = 1;                 /* the turn unit's own relink (turn_put) */
}

/* the stamp, the clear and the re-claim, each (unit): the unit's footprint, a cell wider. On a
   puppet level, where nothing records, the call's grid writes are undone at its return instead
   (tagpu_puppet.c, THE FOOTPRINT WRITERS), and foot_leave is that return. */
static int __cdecl ob_foot(void* E)
{
    Rec* r = ev_rec();
    const char* u = PTR(ARG(E, 4));
    unsigned id = r ? ev_unit(r, u) : 0;
    if (r && r->feat && id) {
        int x = *(const short*)(u + U_FOOT_X), z = *(const short*)(u + U_FOOT_Z);
        int fw = clamp_foot(*(const short*)(u + U_FOOT_W));
        int fh = clamp_foot(*(const short*)(u + U_FOOT_H));
        mark(r->feat, x - 1, z - 1, x + fw + 1, z + fh + 1);
    }
    if (r && r->mode != MODE_NETWORK) foot_order(r, ARG(E, 0), id);
    return tagpu_puppet_foot_enter(u, ARG(E, 0));
}
static int __cdecl ob_stamp(void* E) { cnt(0x0047CC30u, ARG(E, 0), 0); return ob_foot(E); }
static int __cdecl ob_clear(void* E) { cnt(0x0047D0E0u, ARG(E, 0), 0); return ob_foot(E); }
static int __cdecl ob_reclaim(void* E) { cnt(0x0047C790u, ARG(E, 0), 0); return ob_foot(E); }

static void* __cdecl foot_leave(unsigned* regs)
{
    (void)regs;
    return (void*)(size_t)tagpu_puppet_foot_leave();
}

/* The attach 0x48AB70(record), stdcall `ret 4`: +1 the child's slot, +3 the parent's (0 a
   detach), +5 the piece, +6 the layer, read no further than it reads them (0x48AB7D, 0x48ABA2,
   0x48AC63, 0x48ACE3). Its callers are 0x48AAC0's at 0x48AB62 (returning to 0x48AB67), the 0x0A
   receiver's 0x455403 and the 0x2C receiver's 0x48B58B and 0x48B5C5 -- in a skirmish 0x48AAC0's
   alone, from the order handlers, the build finish 0x41B8D0, COB's ATTACH and DROP (0x4813A6,
   0x481422) and the destructor (0x4867CB, 0x48681D, where tx_detach calls 0x48AB70 itself).
   Every attach that acts changes a chain: onto a carrier it pushes the child at the chain's front
   (0x48AC70..0x48AC82), and a detach puts it back at its bucket's front (0x47CB40 at 0x48ACDC),
   a carried child unlinked from its carrier's chain first, any other from its bucket (0x47CB00
   at 0x48AC5E). Inside a death it is the destructor's, which a playing's destructor makes again;
   elsewhere it is RK_EV_LINK at its place, only when the attach acts: its refusals
   (0x48ABC7..0x48AC1D) -- a zero child, a child not alive (+0x110 bit 28), a structure (bit 29)
   or one with cargo (+0x8A), a parent not alive, the child itself or carried (+0x86) -- are
   taken here on slots bounded first. Anything this cannot place is counted (THE CONTEST ORDER).
   No count row: the playing's own attaches would enter the compare-counts. */
static int __cdecl ob_link(void* E)
{
    Rec* r = ev_rec();
    const unsigned char* rec = (const unsigned char*)PTR(ARG(E, 4));
    unsigned short cs, ps;
    unsigned cid, pid;
    uint32_t c110, c8a, p110 = U_ALIVE, p86 = 0;
    const char *c, *p;
    unsigned char b[12];
    if (!r || r->mode == MODE_NETWORK) return 0;
    if (s_fdepth) {
        if (s_fstack[s_fdepth - 1].root != FR_DEATH) r->unordered++;
        return 0;
    }
    if (ARG(E, 0) != 0x0048AB67u) {
        r->unordered++;
        return 0;
    }
    memcpy(&cs, rec + 1, 2);
    memcpy(&ps, rec + 3, 2);
    if (!cs) return 0;
    if (cs >= r->nslots || ps >= r->nslots) {
        s_bad++;
        r->unordered++;
        return 0;
    }
    c = r->L.begin + (size_t)cs * REC_UNIT_BYTES;
    memcpy(&c110, c + U_STATE, 4);
    memcpy(&c8a, c + 0x8A, 4);
    if (ps) {
        p = r->L.begin + (size_t)ps * REC_UNIT_BYTES;
        memcpy(&p110, p + U_STATE, 4);
        memcpy(&p86, p + 0x86, 4);
    }
    if (!(c110 & U_ALIVE) || (c110 & 0x20000000u) || c8a || !(p110 & U_ALIVE) || ps == cs || p86)
        return 0;
    cid = cs + 1u;
    pid = ps ? ps + 1u : 0;
    memcpy(b, &cid, 4);
    memcpy(b + 4, &pid, 4);
    b[8] = rec[5];
    b[9] = rec[6];
    b[10] = b[11] = 0;
    ev_put(r, RK_EV_LINK, b, sizeof b);
    return 0;
}

/* THE TELEPORT. Teleport's handler 0x406AA0 (order type 11, `ret 0xC`) runs in its unit's turn,
   from the order run, and moves every other unit of the array whose position lies in the box its
   def gives about it (+0x15E..+0x172), with no alive test (0x406B11..0x406B66): for each, the
   flare 0x471FD0(&unit+0x6A, &target, 0x1E, 5) at 0x406B9F and then the set-position
   0x48A9F0(unit, target, 1) at 0x406BC0, nothing between them (DISASSEMBLED). It is the one
   set-position stock code makes in one unit's turn on another unit, so the call at 0x406BC0 comes
   here (a 5-byte `call` redirected through a stub, tagpu_rec_init): the move is RK_EV_PLACE at its
   place, before the engine's own call, whose clear and stamp foot_order then takes as that event's.
   The record carries both points, so a playing makes the flare and the move there (tagpu_replay.c,
   ev_place). A move this cannot put in order is counted (THE CONTEST ORDER): one inside a bracket,
   one of a pointer that is not a slot, one of a unit that is not alive -- the walk's stale records
   -- and a layer past +0x110's two bits. */
#define TELE_CALL 0x00406BC0u
typedef void (__stdcall* PFN_SetPos)(char* unit, int32_t x, int32_t alt, int32_t z,
                                     unsigned layer);
#define E_SetPos ((PFN_SetPos)0x0048A9F0u)

static void __stdcall rec_teleport(char* u, int32_t x, int32_t alt, int32_t z, unsigned layer)
{
    Rec* r = ev_rec();
    if (r && r->mode != MODE_NETWORK) {
        unsigned id = ev_unit(r, u);
        uint32_t st = 0;
        if (id) memcpy(&st, u + U_STATE, 4);
        if (s_fdepth || !id || !(st & U_ALIVE) || layer > 3) {
            r->unordered++;
        } else {
            unsigned char b[32];
            memcpy(b, &id, 4);
            memcpy(b + 4, u + U_POS, 12);
            memcpy(b + 16, &x, 4);
            memcpy(b + 20, &alt, 4);
            memcpy(b + 24, &z, 4);
            b[28] = (unsigned char)(st & 3u);
            b[29] = (unsigned char)layer;
            b[30] = b[31] = 0;
            ev_put(r, RK_EV_PLACE, b, sizeof b);
            s_place = id;
        }
    }
    E_SetPos(u, x, alt, z, layer);
    s_place = 0;
}

/* THE DRAWS. The feature code's six calls of the simulation RNG go through feat_draw
   (tagpu_rec_init). On a puppet host that is playing a root, the recording's value
   (tagpu_puppet_draw); otherwise the engine's own draw, recorded while this thread records. */
static unsigned __stdcall feat_draw(unsigned site, unsigned n)
{
    Rec* r;
    unsigned v;
    if (tagpu_puppet_draw(site, n, &v)) return v;
    v = E_Rand(n);
    if (s_fdepth && (r = ev_rec()) != NULL && r->feat) {
        unsigned char b[12];
        b[0] = (unsigned char)site;
        b[1] = b[2] = b[3] = 0;
        memcpy(b + 4, &n, 4);
        memcpy(b + 8, &v, 4);
        ev_put(r, RK_EV_DRAW, b, 12);
        r->feat->draws++;
    }
    return v;
}

static const unsigned DRAW_SITES[FS_RNG_SITES] = { 0x004234C2u, 0x00423A38u, 0x00423B40u,
                                                   0x00424113u, 0x00424159u, 0x00424167u };

/* THE SOURCE TEST. Reproduction spreads a feature only from a source cell no unit stands on:
   `cmp word [cell],0` at 0x424189, slot A of the cursor's cell [esp+0x10] (0x4240E5). It is the
   one value a feature call reads from outside the feature world: area damage's slot sums are
   never read by its feature branch (0x49A407, 0x49A40D), and the spawn, the destroy and the tick
   read no other unit slot (DISASSEMBLED). A playing's host keeps its own slots on a multiplayer
   recording, whose units follow their owners, and on a skirmish one, whose stream holds its
   cells' slots (REC_SKIRMISH_HOLDS's RECL_CELLS, tagpu_reclossy.c): so every recording records the
   slot the tick read (FS_SOURCE) and such a host answers from it (tagpu_replay_source). Everywhere
   else this is the stock test on the engine's own pointer. n is a key compared with the
   recording's, never an index. 1: a unit holds the source. */
static int __cdecl feat_source(const unsigned char* cell)
{
    const char* ta = *(const char* const*)(size_t)TA_MAINPP;
    const unsigned char* grid = ta ? *(const unsigned char* const*)(ta + OFF_GRID) : NULL;
    unsigned n = grid ? (unsigned)((size_t)(cell - grid) / REC_CELL_BYTES) : 0, v;
    uint16_t a;
    Rec* r;
    if (tagpu_replay_source(n, &v)) return v != 0;
    memcpy(&a, cell, 2);
    if (s_fdepth && (r = ev_rec()) != NULL && r->feat &&
        (r->mode == MODE_NETWORK || (REC_SKIRMISH_HOLDS & RECL_CELLS))) {
        unsigned char b[12];
        unsigned w = a;
        b[0] = FS_SOURCE;
        b[1] = b[2] = b[3] = 0;
        memcpy(b + 4, &n, 4);
        memcpy(b + 8, &w, 4);
        ev_put(r, RK_EV_DRAW, b, 12);
        r->feat->draws++;
    }
    return a != 0;
}

/* The features as a dump's records: every cell, every record whose image is not all zero, and
   the lists' heads and the cursor, read as the capture reads them and within the same counts. A
   dump is taken on a puppet host too, which records nothing, so this reads the level itself. */
static void dump_features(const Level* L, const char* name)
{
    static unsigned char img[REC_CELLS_MAX * REC_CELL_BYTES];
    static const unsigned char zero[REC_WRECK_BYTES];
    Feat f;
    unsigned x, z, i;
    int32_t v[4];
    memset(&f, 0, sizeof f);
    f.grid = *(const unsigned char* const*)(L->ta + OFF_GRID);
    f.w = *(const unsigned*)(L->ta + OFF_GRID_W);
    f.h = *(const unsigned*)(L->ta + OFF_GRID_H);
    f.pool = *(const unsigned char* const*)(L->ta + OFF_WRECKS);
    f.ndefs = *(const unsigned*)(L->ta + OFF_NFDEFS);
    if (!f.grid || !f.pool || !f.w || !f.h || f.w > 0xFFFF || f.h > 0xFFFF) {
        tagpu_logf("recorder: dump %s: the level has no feature grid or wreck pool: the dump leaves "
                   "them out", name);
        return;
    }
    for (z = 0; z < f.h; z++)
        for (x = 0; x < f.w; ) {
            unsigned n = f.w - x < REC_CELLS_MAX ? f.w - x : REC_CELLS_MAX, k;
            unsigned short pre[4];
            const unsigned char* raw = f.grid + ((size_t)z * f.w + x) * REC_CELL_BYTES;
            pre[0] = (unsigned short)x;
            pre[1] = (unsigned short)z;
            pre[2] = (unsigned short)n;
            pre[3] = 0;
            for (k = 0; k < n; k++)
                cell_image(raw + (size_t)k * REC_CELL_BYTES, img + (size_t)k * REC_CELL_BYTES);
            dump_rec(RK_CELLS, pre, 8, img, n * REC_CELL_BYTES);
            x += n;
        }
    for (i = 0; i < TAGPU_LIM_WRECKS; i++) {
        unsigned short pre[2] = { (unsigned short)i, 0 };
        wreck_image(&f, feat_defs(L->ta), f.pool + (size_t)i * REC_WRECK_BYTES, img);
        if (memcmp(img, zero, REC_WRECK_BYTES)) dump_rec(RK_WRECK, pre, 4, img, REC_WRECK_BYTES);
    }
    memcpy(v, L->ta + OFF_WR_HEADS, 12);
    memcpy(&v[3], L->ta + OFF_CURSOR, 4);
    dump_rec(RK_FEATURES, v, sizeof v, NULL, 0);
}

/* THE INSTALL, at DllMain's attach: every site byte-matched and every custom stub built before
   anything lands. A failure before that installs nothing; one while landing leaves what landed
   inert, since every hook records only during a recording and no recording starts without
   s_sites -- a released network test then reads a flag that stays 0. */
typedef struct ObserveSite {
    unsigned va;
    unsigned char n, stolen[10];
    tagpu_detour_before_fn fn;
    tagpu_detour_after_fn after;        /* the feature roots' depth (*The features*), and the
                                           footprint writers' undo on a puppet level             */
} ObserveSite;
static const ObserveSite OBSERVE_SITES[] = {
    { 0x00486075u, 9, { 0x8B, 0x7C, 0x24, 0x2C, 0x66, 0x8B, 0x54, 0x24, 0x1C }, mp_create_begin, NULL },
    { 0x004861B3u, 5, { 0x8B, 0xC6, 0x5F, 0x5E, 0x5D }, ev_create, NULL },
    { 0x004866D0u, 9, { 0x83, 0xEC, 0x68, 0x8B, 0x15, 0xE8, 0x1D, 0x51, 0x00 }, ev_death,
      death_leave },
    { 0x0041B8D0u, 6, { 0x56, 0x57, 0x8B, 0x7C, 0x24, 0x0C }, ev_built, NULL },
    { 0x0048B090u, 5, { 0x51, 0x8B, 0x44, 0x24, 0x0C }, ev_state, NULL },
    /* mid-function: no rel8/rel32 in the file branches into 0x47DAF2..0x47DAF6 (DISASSEMBLED) */
    { 0x0047DAF1u, 6, { 0x88, 0x9E, 0x0F, 0x01, 0x00, 0x00 }, ev_yard, NULL },
    { 0x00456190u, 5, { 0xA1, 0xE8, 0x1D, 0x51, 0x00 }, ev_start_idx, NULL },
    { 0x00456290u, 5, { 0xA1, 0xE8, 0x1D, 0x51, 0x00 }, ev_start_args, NULL },
    { 0x00456218u, 6, { 0x8B, 0x0D, 0xE8, 0x1D, 0x51, 0x00 }, ev_start_named_bc, NULL },
    { 0x0047F780u, 6, { 0x8B, 0x0D, 0xE8, 0x1D, 0x51, 0x00 }, ev_reply0, NULL },
    { 0x0047F850u, 5, { 0x57, 0x8B, 0x7C, 0x24, 0x08 }, ev_reply1, NULL },
    { 0x0043E400u, 8, { 0x83, 0xEC, 0x10, 0x56, 0x8B, 0x74, 0x24, 0x18 }, ev_nano_query, NULL },
    { 0x004720D0u, 7, { 0x83, 0xEC, 0x18, 0x8B, 0x44, 0x24, 0x1C }, ev_spray0, NULL },
    { 0x00472200u, 7, { 0x83, 0xEC, 0x18, 0x8B, 0x44, 0x24, 0x20 }, ev_spray1, NULL },
    { 0x0043A216u, 8, { 0x8B, 0x4E, 0x0E, 0x51, 0xFF, 0x54, 0x10, 0x04 }, ev_nano_h0, NULL },
    { 0x0043B878u, 8, { 0x8B, 0x4E, 0x0E, 0x51, 0xFF, 0x54, 0x10, 0x04 }, ev_nano_h1, NULL },
    { 0x0043BB1Du, 8, { 0x8B, 0x56, 0x0E, 0x52, 0xFF, 0x54, 0x08, 0x04 }, ev_nano_h2, NULL },
    /* the features: the seven onto the puppet gates (tagpu_puppet.c), whose bytes they match */
    { 0x00424050u, 5, { 0xA1, 0xE8, 0x1D, 0x51, 0x00 }, ob_tick, feat_leave },
    { 0x00423C50u, 5, { 0x83, 0xEC, 0x28, 0x53, 0x55 }, ob_spawn, feat_leave },
    { 0x004246B0u, 7, { 0x53, 0x8B, 0x0D, 0xE8, 0x1D, 0x51, 0x00 }, ob_destroy, feat_leave },
    { 0x00423550u, 5, { 0x83, 0xEC, 0x08, 0x53, 0x55 }, ob_die, feat_leave },
    { 0x004233A0u, 8, { 0x8B, 0x44, 0x24, 0x08, 0x8B, 0x4C, 0x24, 0x04 }, ob_burn, feat_leave },
    { 0x004244B0u, 6, { 0x8B, 0x0D, 0xE8, 0x1D, 0x51, 0x00 }, ob_damage, feat_leave },
    { 0x00423710u, 8, { 0x8B, 0x44, 0x24, 0x08, 0x8B, 0x4C, 0x24, 0x04 }, ob_swap, feat_leave },
    /* the corpse helper: no gate lands there */
    { 0x00486360u, 8, { 0x53, 0x55, 0x56, 0x57, 0x8B, 0x7C, 0x24, 0x14 }, ob_corpse, feat_leave },
    { 0x0047CC30u, 5, { 0x83, 0xEC, 0x18, 0x53, 0x55 }, ob_stamp, foot_leave },
    { 0x0047D0E0u, 10, { 0x83, 0xEC, 0x08, 0x53, 0x8B, 0x1D, 0xE8, 0x1D, 0x51, 0x00 }, ob_clear,
      foot_leave },
    { 0x0047C790u, 7, { 0x53, 0x55, 0x56, 0x8B, 0x74, 0x24, 0x10 }, ob_reclaim, foot_leave },
    /* the attach's `mov edx,[0x511DE8]`: no rel8/rel32 in the file branches into
       0x48AB71..0x48AB75 (DISASSEMBLED) */
    { 0x0048AB70u, 6, { 0x8B, 0x15, 0xE8, 0x1D, 0x51, 0x00 }, ob_link, NULL },
#ifdef TAGPU_LIMITS_STOCK
    /* the COB start entries (THE SLICE MARKERS): no relative instruction in either span, and no
       branch into bytes 1-4 of either (DISASSEMBLED, a rel8/rel32 scan of the whole file). The
       raised build's entries are the COB host's, which calls tagpu_rec_cob_started itself. */
    { 0x004B0B00u, 5, { 0x8B, 0x44, 0x24, 0x04, 0x57 }, ob_cob_start, NULL },
    { 0x004B0940u, 5, { 0x51, 0x53, 0x55, 0x56, 0x57 }, ob_cob_start, NULL },
#endif
};
#define OBSERVE_SITE_COUNT (sizeof OBSERVE_SITES / sizeof OBSERVE_SITES[0])

/* THE SINKS, counted only: where an effect leaves the simulation for the screen or the speakers,
   or a script thread or a pool slot is taken -- what a replay must reach through the engine's own
   roots (CLAUDE.md, *Simulation changes stay replayable*). Each observer reads its return address
   and, for two, an aux; it changes nothing. */
static int __cdecl sink_count(void* E, unsigned va, unsigned aux)
{
    if (cnt_on()) cnt_add(va, cnt_caller(ARG(E, 0)), aux);
    return 0;
}

static void cnt_name(unsigned aux, const char* name, unsigned n)
{
    unsigned i;
    for (i = 0; i < s_cnt.nnames; i++)
        if (s_cnt.name[i].aux == aux) return;
    if (s_cnt.nnames >= CNT_NAMES) return;
    s_cnt.name[s_cnt.nnames].aux = aux;
    memcpy(s_cnt.name[s_cnt.nnames].name, name, n);
    s_cnt.name[s_cnt.nnames].name[n] = 0;
    s_cnt.nnames++;
}

/* 0x4B08C0(cob, idx), thiscall, the COB thread allocation: aux is FNV-1a of the script's name.
   The engine's own reads, no further, on the unit's live COB object inside the engine's call on
   it: idx bounded by the header's count as the function bounds it (0x4B08C5..0x4B08D0), the name
   at [[hdr+0x1C] + 4 idx] as Name2Index reads it (0x4B07C0..0x4B07D3), to its NUL, at most 31 bytes. */
static void cob_alloc_count(const char* cob, int idx, unsigned caller)
{
    const char* hdr;
    const char* name;
    unsigned h = 0x811C9DC5u, n = 0;
    if (cob && (hdr = *(const char* const*)(cob + 8)) != NULL && idx >= 0 &&
        idx < *(const int*)(hdr + 4) &&
        (name = (*(const char* const* const*)(hdr + 0x1C))[idx]) != NULL) {
        while (n < REC_COUNT_NAME - 1 && name[n]) h = (h ^ (unsigned char)name[n++]) * 0x01000193u;
        cnt_name(h, name, n);
    } else {
        h = 0;
    }
    cnt_add(0x004B08C0u, caller, h);
}

static int __cdecl sink_cob(void* E)
{
    if (!cnt_on()) return 0;
    cob_alloc_count(PTR(REG_ECX(E)), (int)ARG(E, 4),
                    s_cnt.child_caller ? s_cnt.child_caller : cnt_caller(ARG(E, 0)));
    return 0;
}

#ifndef TAGPU_LIMITS_STOCK
/* The game's COB host (tagpu_patches.c, THE GAME'S COB INTERPRETER) allocates in tagpu_cobvm.c, where 0x4B08C0's sink never
   runs: it reports each allocation here with the key the sink would have counted -- the START and
   CALL keys, or the return address of the entry's own call of the allocator. */
void tagpu_rec_cob_alloc(const char* cob, int script, unsigned caller)
{
    if (cnt_on()) cob_alloc_count(cob, script, caller);
}

/* The host's 0x4B0B00 and 0x4B0940 entries, whose bytes the observers below take in the stock
   build: the same note of a start on `cob`, a key, never dereferenced. */
void tagpu_rec_cob_started(const char* cob)
{
    if (ev_rec()) slice_note(cob);
}
#endif

static int __cdecl sink_420A30(void* E) { return sink_count(E, 0x00420A30u, 0); }
/* 0x47F1A0 calls 0x47F0C0 at 0x47F1FA on every call, so that call is the same sound counted once */
static int __cdecl sink_47F0C0(void* E)
{
    return ARG(E, 0) == 0x0047F1FFu ? 0 : sink_count(E, 0x0047F0C0u, 0);
}
static int __cdecl sink_47F1A0(void* E) { return sink_count(E, 0x0047F1A0u, 0); }
static int __cdecl sink_47F210(void* E) { return sink_count(E, 0x0047F210u, 0); }
static int __cdecl sink_47F300(void* E) { return sink_count(E, 0x0047F300u, 0); }
static int __cdecl sink_49C740(void* E) { return sink_count(E, 0x0049C740u, 0); }
static int __cdecl sink_49CDE0(void* E) { return sink_count(E, 0x0049CDE0u, 0); }
static int __cdecl sink_49CC20(void* E) { return sink_count(E, 0x0049CC20u, 0); }
static int __cdecl sink_49C9C0(void* E) { return sink_count(E, 0x0049C9C0u, 0); }
static int __cdecl sink_499EB0(void* E) { return sink_count(E, 0x00499EB0u, 0); }
/* A playing's flare of a recorded move (tagpu_rec_teleport_flare) is keyed by the engine call it
   makes again, 0x406B9F's, as the COB children are by the VM's (tagpu_rec_cob_child) */
static int __cdecl sink_471FD0(void* E)
{
    if (cnt_on()) cnt_add(0x00471FD0u, s_cnt.flare_caller ? s_cnt.flare_caller
                                                          : cnt_caller(ARG(E, 0)), 0);
    return 0;
}

/* 0x471FD0(point, target, 0x1E, layer): the flare, stdcall `ret 0x10`. It copies both points into
   its particle object (0x4736F3..0x47371E, the init at vtable 0x4FD588 + 0x18), so they may be
   the caller's own. */
typedef void (__stdcall* PFN_Flare)(const int32_t* point, const int32_t* target, int size,
                                    int layer);
#define E_Flare ((PFN_Flare)0x00471FD0u)

void tagpu_rec_teleport_flare(const int32_t from[3], const int32_t to[3])
{
    unsigned saved = s_cnt.flare_caller;
    s_cnt.flare_caller = 0x00406BA4u;
    E_Flare(from, to, 0x1E, 5);
    s_cnt.flare_caller = saved;
}
static int __cdecl sink_472330(void* E) { return sink_count(E, 0x00472330u, 0); }
static int __cdecl sink_472430(void* E) { return sink_count(E, 0x00472430u, 0); }
static int __cdecl sink_472530(void* E) { return sink_count(E, 0x00472530u, 0); }
/* 0x472630, the explosion's smoke: a Smoke2 object (constructor 0x474CD0, "smoke 1"), three puffs
   seven ticks apart (interval 7, life 15) -- not a flare, though the counts' tools and logs say
   "flare" for it. Keyed by the caller of the explosion add 0x420A30 that emits it. The add emits it at
   0x420AE1 when its 4th argument is 0 and the point's y word +6 is above the sea level byte
   main+0x1427F (0x420ABE..0x420AD8), so each add's smoke is compared beside the add itself and
   replay-absent.tsv's rows for the flying pieces' adds reach their smoke and no other add's.
   THE BOUND on what the key means: a return to 0x420AE6 is the add's one call of 0x472630, and
   the add's frame there is fixed by its code (DISASSEMBLED): push edi 0x420A35, push esi 0x420A55,
   push ebx 0x420A58, the four arguments 0x420ADA..0x420AE0, and between them only 0x4B8B30, which
   returns `ret 0xC` on both exits (0x4B8B6B, 0x4B8B7E), and the sequence stub at 0x420AA2
   (tagpu_patches.c, which pushes and pops edx), so [esp+0x20] is the add's return address.
   cnt_sinks_init matches those bytes (s_flareAux); on a mismatch the smoke is counted with aux 0.
   The word is a count key read from this thread's own stack, never dereferenced. */
static const unsigned char ADD_EDI[1] = { 0x57 };                       /* 0x420A35 push edi */
static const unsigned char ADD_A[77] = {                                /* 0x420A55..0x420AA1 */
    0x56, 0x2B, 0xC1, 0x53, 0x8B, 0x5C, 0x24, 0x10, 0x41, 0x8D, 0x14, 0x40, 0x89, 0x0F, 0x8B, 0xCB,
    0x8D, 0x74, 0x97, 0x04, 0x8B, 0x11, 0x8D, 0x46, 0x1C, 0x89, 0x56, 0x1C, 0x8B, 0x51, 0x04, 0x89,
    0x50, 0x04, 0x8B, 0x49, 0x08, 0x89, 0x48, 0x08, 0x8B, 0x44, 0x24, 0x14, 0x85, 0xC0, 0x74, 0x0E,
    0x6A, 0x00, 0x8D, 0x56, 0x04, 0x50, 0x52, 0xE8, 0x9F, 0x80, 0x09, 0x00, 0xEB, 0x07, 0xC7, 0x46,
    0x0C, 0x00, 0x00, 0x00, 0x00, 0x8B, 0x44, 0x24, 0x18, 0x85, 0xC0, 0x7C, 0x15 };
static const unsigned char ADD_B[73] = {                                /* 0x420AA9..0x420AF1 */
    0x6A, 0x00, 0x8D, 0x4E, 0x10, 0x50, 0x51, 0xE8, 0x7B, 0x80, 0x09, 0x00, 0xEB, 0x07, 0xC7, 0x46,
    0x18, 0x00, 0x00, 0x00, 0x00, 0x8B, 0x44, 0x24, 0x1C, 0x85, 0xC0, 0x75, 0x20, 0x8B, 0x15, 0xE8,
    0x1D, 0x51, 0x00, 0x66, 0x0F, 0xB6, 0x82, 0x7F, 0x42, 0x01, 0x00, 0x66, 0x39, 0x43, 0x06, 0x7E,
    0x0C, 0x6A, 0x09, 0x6A, 0x0F, 0x6A, 0x07, 0x53, 0xE8, 0x4A, 0x1B, 0x05, 0x00, 0xC7, 0x06, 0x00,
    0x00, 0x00, 0x00, 0x5B, 0x5E, 0x5F, 0xC2, 0x10, 0x00 };
static const unsigned char RET_0C[3] = { 0xC2, 0x0C, 0x00 };           /* 0x4B8B6B, 0x4B8B7E */
static int s_flareAux;                  /* the add's frame matched at attach */

static int __cdecl sink_472630(void* E)
{
    unsigned aux = s_flareAux && ARG(E, 0) == 0x00420AE6u ? cnt_caller(ARG(E, 0x20)) : 0;
    return sink_count(E, 0x00472630u, aux);
}
static int __cdecl sink_472810(void* E) { return sink_count(E, 0x00472810u, 0); }
static int __cdecl sink_4728F0(void* E) { return sink_count(E, 0x004728F0u, 0); }
static int __cdecl sink_4729D0(void* E) { return sink_count(E, 0x004729D0u, 0); }
static int __cdecl sink_472AB0(void* E) { return sink_count(E, 0x00472AB0u, 0); }
static int __cdecl sink_472C50(void* E) { return sink_count(E, 0x00472C50u, 0); }

/* the sinks' entries [DISASSEMBLED]: the particle spawn 0x420A30; the COB thread 0x4B08C0; the
   sound entries 0x47F0C0, 0x47F1A0, 0x47F210 (an entry: 0x47F1A0 ends with its `ret 8` at
   0x47F202, then padding to 0x47F20F) and 0x47F300; 0x47F210 and 0x47F300 call 0x47F0C0 too
   (returning to 0x47F279, 0x47F31F), so one sound is counted under both keys, on both machines; the projectile init 0x49C740 and the three shot paths
   0x49CDE0, 0x49CC20, 0x49C9C0; the impact 0x499EB0; and the ten particle emitters with a caller
   besides the two nano emitters (roots above), keyed by their callers (the smoke 0x472630 from the
   add also by the add's caller, as aux): each makes exactly one pool
   allocation 0x470EB0 a call while the console's SFX byte 0x51E608 is clear (the only branch
   before it), so the emitters account for the pool's allocations call for call */
static const ObserveSite CNT_SINKS[] = {
    { 0x00420A30u, 5, { 0xA1, 0xE8, 0x1D, 0x51, 0x00 }, sink_420A30, NULL },
    { 0x004B08C0u, 5, { 0x56, 0x8B, 0x74, 0x24, 0x08 }, sink_cob, NULL },
    { 0x0047F0C0u, 7, { 0x8B, 0x4C, 0x24, 0x04, 0x83, 0xEC, 0x14 }, sink_47F0C0, NULL },
    { 0x0047F1A0u, 6, { 0x8B, 0x0D, 0xE8, 0x1D, 0x51, 0x00 }, sink_47F1A0, NULL },
    { 0x0047F210u, 6, { 0x8B, 0x0D, 0xE8, 0x1D, 0x51, 0x00 }, sink_47F210, NULL },
    { 0x0047F300u, 5, { 0xA1, 0x94, 0xE6, 0x51, 0x00 }, sink_47F300, NULL },
    { 0x0049C740u, 5, { 0x53, 0x8B, 0x5C, 0x24, 0x10 }, sink_49C740, NULL },
    { 0x0049CDE0u, 6, { 0x8B, 0x0D, 0xE8, 0x1D, 0x51, 0x00 }, sink_49CDE0, NULL },
    { 0x0049CC20u, 6, { 0x8B, 0x0D, 0xE8, 0x1D, 0x51, 0x00 }, sink_49CC20, NULL },
    { 0x0049C9C0u, 6, { 0x8B, 0x0D, 0xE8, 0x1D, 0x51, 0x00 }, sink_49C9C0, NULL },
    { 0x00499EB0u, 7, { 0x53, 0x55, 0x56, 0x8B, 0x74, 0x24, 0x10 }, sink_499EB0, NULL },
    { 0x00471FD0u, 5, { 0xA1, 0xE8, 0x1D, 0x51, 0x00 }, sink_471FD0, NULL },
    { 0x00472330u, 5, { 0xA1, 0xE8, 0x1D, 0x51, 0x00 }, sink_472330, NULL },
    { 0x00472430u, 5, { 0xA1, 0xE8, 0x1D, 0x51, 0x00 }, sink_472430, NULL },
    { 0x00472530u, 5, { 0xA1, 0xE8, 0x1D, 0x51, 0x00 }, sink_472530, NULL },
    { 0x00472630u, 5, { 0xA1, 0xE8, 0x1D, 0x51, 0x00 }, sink_472630, NULL },
    { 0x00472810u, 5, { 0xA1, 0xE8, 0x1D, 0x51, 0x00 }, sink_472810, NULL },
    { 0x004728F0u, 5, { 0xA1, 0xE8, 0x1D, 0x51, 0x00 }, sink_4728F0, NULL },
    { 0x004729D0u, 5, { 0xA1, 0xE8, 0x1D, 0x51, 0x00 }, sink_4729D0, NULL },
    { 0x00472AB0u, 7, { 0x83, 0xEC, 0x0C, 0x8B, 0x44, 0x24, 0x10 }, sink_472AB0, NULL },
    { 0x00472C50u, 5, { 0xA1, 0xE8, 0x1D, 0x51, 0x00 }, sink_472C50, NULL },
};
#define CNT_SINK_COUNT (sizeof CNT_SINKS / sizeof CNT_SINKS[0])

/* DISASSEMBLED entries, with no relative instruction in their stolen prefixes.
   The ordinary dispatch sites are already observed by ev_nano_h1/ev_nano_h2. */
static void ai_hooks_init(void)
{
    static const ObserveSite sites[] = {
        { 0x00408C40u, 5, { 0x53, 0x56, 0x57, 0x8B, 0xF9 }, ai_enter, ai_leave },
        { 0x0043A0C0u, 7, { 0x83, 0xEC, 0x0C, 0x8A, 0x44, 0x24, 0x10 }, ai_order, NULL },
        { 0x0043A1F0u, 5, { 0x53, 0x56, 0x8B, 0xF1, 0x57 }, ai_destroy, NULL },
    };
    unsigned i;
    for (i = 0; i < sizeof sites / sizeof sites[0]; i++) {
        const ObserveSite* o = &sites[i];
        if (!tagpu_detour_bytes_ok(o->va, o->stolen, o->n)) {
            tagpu_logf("recorder: AI activity observer 0x%06X holds other bytes", o->va);
            return;
        }
    }
    for (i = 0; i < sizeof sites / sizeof sites[0]; i++) {
        const ObserveSite* o = &sites[i];
        if (!tagpu_detour_observe(o->va, o->stolen, o->n, o->fn, o->after)) {
            tagpu_logf("recorder: AI activity observer 0x%06X unavailable", o->va);
            return;
        }
    }
    s_ai_hooks = 1;
}

/* each sink alone: one whose bytes are another's is left out, named, and its bit stays clear,
   which tarec reads as a site it cannot compare */
static void cnt_sinks_init(void)
{
    MEMORY_BASIC_INFORMATION mb;
    unsigned i, in = 0;
    if (VirtualQuery((const void*)cnt_sinks_init, &mb, sizeof mb)) {
        const IMAGE_DOS_HEADER* dos = (const IMAGE_DOS_HEADER*)mb.AllocationBase;
        const IMAGE_NT_HEADERS* nt = (const IMAGE_NT_HEADERS*)((const char*)dos + dos->e_lfanew);
        s_dllBase = (unsigned)(size_t)dos;
        s_dllSize = nt->OptionalHeader.SizeOfImage;
    }
    for (i = 0; i < CNT_SINK_COUNT; i++) {
        const ObserveSite* o = &CNT_SINKS[i];
        if (!tagpu_detour_bytes_ok(o->va, o->stolen, o->n) ||
            !tagpu_detour_observe(o->va, o->stolen, o->n, o->fn, NULL)) {
            tagpu_logf("recorder: the sink 0x%06X holds other bytes or refused its observer: its "
                       "counts are left out", o->va);
            continue;
        }
        s_cntSinks |= 1u << i;
        in++;
    }
    tagpu_logf("recorder: %u of %u sinks counted", in, (unsigned)CNT_SINK_COUNT);
    /* bit 0: the add's own entry observer, which keeps esp, is the only hook on the add */
    s_flareAux = (s_cntSinks & 1u) &&
                 tagpu_detour_bytes_ok(0x00420A35u, ADD_EDI, sizeof ADD_EDI) &&
                 tagpu_detour_bytes_ok(0x00420A55u, ADD_A, sizeof ADD_A) &&
                 tagpu_detour_bytes_ok(0x00420AA9u, ADD_B, sizeof ADD_B) &&
                 tagpu_detour_bytes_ok(0x004B8B6Bu, RET_0C, sizeof RET_0C) &&
                 tagpu_detour_bytes_ok(0x004B8B7Eu, RET_0C, sizeof RET_0C);
    tagpu_logf(s_flareAux ? "recorder: the flare 0x472630 is keyed by its explosion add's caller"
                          : "recorder: the explosion add 0x420A30 holds other bytes: its flare is "
                            "counted with aux 0");
}

/* the counts (THE COUNTS), the puppet's COB writes among them, and the names of the scripts */
static void dump_counts(void)
{
    static unsigned body[4 + REC_COUNTS_CHUNK * 4];
    unsigned i, k = 0, cob[TAGPU_PUPPET_COB_SITES], cobva[TAGPU_PUPPET_COB_SITES];
    unsigned ncob = tagpu_puppet_cob_writes(cobva, cob);
    body[0] = s_cnt.overflow;
    body[1] = s_cntSinks;
    body[2] = s_cnt.tid != 0;
    /* the rows, REC_COUNTS_CHUNK a record; the last record may hold none */
    for (i = 0; i < CNT_ROWS + ncob; i++) {
        unsigned* row = &body[4 + 4 * k];
        if (i < CNT_ROWS) {
            if (!s_cnt.row[i].n) continue;
            memcpy(row, &s_cnt.row[i], 16);
        } else {
            row[0] = cobva[i - CNT_ROWS];
            row[1] = row[2] = 0;
            row[3] = cob[i - CNT_ROWS];
        }
        if (++k == REC_COUNTS_CHUNK) {
            body[3] = k;
            dump_rec(RK_COUNTS, body, 16 + 16 * k, NULL, 0);
            k = 0;
        }
    }
    body[3] = k;
    dump_rec(RK_COUNTS, body, 16 + 16 * k, NULL, 0);
    for (i = 0; i < s_cnt.nnames; i++) {
        unsigned char b[4 + REC_COUNT_NAME];
        memcpy(b, &s_cnt.name[i].aux, 4);
        memcpy(b + 4, s_cnt.name[i].name, REC_COUNT_NAME);
        dump_rec(RK_COUNT_NAME, b, sizeof b, NULL, 0);
    }
}

/* Reproduction's source test (THE SOURCE TEST): `mov ecx,[esp+0x10]; cmp word [ecx],0; jne
   0x4241A8`, redirected whole to a stub that makes the test through feat_source. 0x42418F reads
   eax, the target cell, and 0x424197 ecx, the source cell, both as stock leaves them; 0x4241A8
   reads no flags. No branch lands inside the ten bytes (DISASSEMBLED 0x424050..0x4244B0). */
#define SOURCE_TEST 0x00424185u
#define SOURCE_SKIP 0x004241A8u     /* 0x42418D's target: a unit holds the source, no spread     */
#define SOURCE_ON   0x0042418Fu     /* the target cell's test                                    */
static const unsigned char SOURCE_BYTES[10] = { 0x8B, 0x4C, 0x24, 0x10, 0x66, 0x83, 0x39, 0x00,
                                                0x75, 0x19 };

/* the fire functions' network tests, `test byte [reg+0x2A44],1` then a je */
static const unsigned NET_TESTS[5] = { 0x0049D7A0u, 0x0049DA92u, 0x0049DC64u, 0x0049DE25u,
                                       0x0049DFAFu };

static int pristine(unsigned va, const unsigned char* bytes, unsigned n)
{
    return !tagpu_detour_landed(va, NULL, NULL) && memcmp(PTR(va), bytes, n) == 0;
}

int tagpu_rec_hooks_in(void) { return s_sites; }

void tagpu_rec_lever_init(void)
{
    char text[16];
    int decline = tagpu_sim_lever("tagpu_rec.decline"), exact = tagpu_sim_lever("tagpu_rec.exact");
    int n = tagpu_sim_lever_read("tagpu_rec.refresh", text, sizeof text);
    if (!decline && !exact && n < 0) return;
    if (!tagpu_regstore_active()) {
        tagpu_logf("recorder: the levers tagpu_rec.decline, tagpu_rec.exact and tagpu_rec.refresh "
                   "refused: not a test launch (tagpu_regstore.h)");
        return;
    }
    if (decline) {
        s_decline = 1;
        tagpu_logf("recorder: tagpu_rec.decline: the codec declines stream blocks 2, 7, 12, ...");
    }
    if (exact) {
        s_exact = 1;
        tagpu_logf("recorder: tagpu_rec.exact: every stream block is followed by the exact records "
                   "it was filtered from (RB_EXACT)");
    }
    if (n >= 0) {
        char* end;
        unsigned long v = strtoul(text, &end, 10);
        while (*end == ' ' || *end == '\r' || *end == '\n') end++;
        /* a multiple of the radar pass's 30-tick step, so every refresh stays 1 modulo 30 */
        if (end == text || *end || v < REC_REFRESH_MIN || v > REC_REFRESH_TICKS ||
            v % REC_REFRESH_MIN) {
            tagpu_logf("recorder: tagpu_rec.refresh refused: \"%s\" is not a multiple of %u from "
                       "%u to %u", text, REC_REFRESH_MIN, REC_REFRESH_MIN, REC_REFRESH_TICKS);
        } else {
            s_refresh = (unsigned)v;
            tagpu_logf("recorder: tagpu_rec.refresh: a refresh every %u ticks", s_refresh);
        }
    }
}

void tagpu_rec_init(void)
{
    unsigned char* net[5] = { 0 };
    unsigned char* calls[START_SITE_COUNT] = { 0 };
    unsigned char* queries[QUERY_SITE_COUNT] = { 0 };
    unsigned char* draws[FS_RNG_SITES] = { 0 };
    unsigned char* blast = NULL;
    unsigned char* tele = NULL;
    unsigned char* source = NULL;
    unsigned char* clicks[2] = { 0 };
    unsigned i, k;
    static const unsigned char regs[8] = { 0x8F, 0x8E, 0x8D, 0, 0x8B, 0, 0, 0 };
    /* THE CLICKS: the left action's and the right press's call sites, by REC_CLICK_* */
    static const unsigned CLICK_CALL[2] = { CLICK_LEFT_CALL, CLICK_RIGHT_CALL };
    static const PFN_Click CLICK_ACTION[2] = { E_ClickLeft, E_ClickRight };

    mp_init();

    /* every site first */
    for (i = 0; i < OBSERVE_SITE_COUNT; i++)
        if (!tagpu_detour_bytes_ok(OBSERVE_SITES[i].va, OBSERVE_SITES[i].stolen,
                                   OBSERVE_SITES[i].n)) {
            tagpu_logf("recorder: the event site 0x%06X holds other bytes: no event hooks, and "
                       "nothing will be recorded", OBSERVE_SITES[i].va);
            return;
        }
    for (i = 0; i < 5; i++) {
        const unsigned char* b = (const unsigned char*)PTR(NET_TESTS[i]);
        if (tagpu_detour_landed(NET_TESTS[i], NULL, NULL) || b[0] != 0xF6 ||
            (b[1] & 0xF8) != 0x80 || b[2] != 0x44 || b[3] != 0x2A || b[4] || b[5] || b[6] != 1) {
            tagpu_logf("recorder: the network test 0x%06X holds other bytes: no event hooks, and "
                       "nothing will be recorded", NET_TESTS[i]);
            return;
        }
    }
    for (i = 0; i < START_SITE_COUNT; i++) {
        const StartSite* st = &START_SITES[i];
        unsigned char c[5], m[6] = { 0x8B, 0, 0x9A, 0x00, 0x00, 0x00 };
        int32_t rel = (int32_t)(st->target - (st->call + 5));
        c[0] = 0xE8;
        memcpy(c + 1, &rel, 4);
        m[1] = regs[st->reg];
        if (!pristine(st->call, c, 5) || !pristine(st->mov, m, 6)) {
            tagpu_logf("recorder: the %s start at 0x%06X holds other bytes: no event hooks, and "
                       "nothing will be recorded", st->what, st->call);
            return;
        }
    }
    for (i = 0; i < QUERY_SITE_COUNT; i++) {
        const QuerySite* q = &QUERY_SITES[i];
        unsigned char c[5], m[6] = { 0x8B, 0, 0x9A, 0x00, 0x00, 0x00 }, n[5] = { 0x68 };
        int32_t rel = (int32_t)(0x004B0BC0u - (q->call + 5));
        c[0] = 0xE8;
        memcpy(c + 1, &rel, 4);
        m[1] = regs[q->reg];
        memcpy(n + 1, &q->name, 4);
        if (!pristine(q->call, c, 5) || !pristine(q->mov, m, 6) || !pristine(q->push, n, 5)) {
            tagpu_logf("recorder: the query at 0x%06X holds other bytes: no event hooks, and "
                       "nothing will be recorded", q->call);
            return;
        }
    }
    for (i = 0; i < FS_RNG_SITES; i++) {
        unsigned char c[5];
        int32_t rel = (int32_t)((unsigned)(size_t)E_Rand - (DRAW_SITES[i] + 5));
        c[0] = 0xE8;
        memcpy(c + 1, &rel, 4);
        if (!pristine(DRAW_SITES[i], c, 5)) {
            tagpu_logf("recorder: the feature draw at 0x%06X holds other bytes: no event hooks, "
                       "and nothing will be recorded", DRAW_SITES[i]);
            return;
        }
    }
    {
        unsigned char c[5];
        int32_t rel = (int32_t)((unsigned)(size_t)E_Blast - (BLAST_CALL + 5));
        c[0] = 0xE8;
        memcpy(c + 1, &rel, 4);
        if (!pristine(BLAST_CALL, c, 5)) {
            tagpu_logf("recorder: the destructor's explosion call 0x%06X holds other bytes: no "
                       "event hooks, and nothing will be recorded", BLAST_CALL);
            return;
        }
    }
    if (!pristine(SOURCE_TEST, SOURCE_BYTES, sizeof SOURCE_BYTES)) {
        tagpu_logf("recorder: reproduction's source test 0x%06X holds other bytes: no event hooks, "
                   "and nothing will be recorded", SOURCE_TEST);
        return;
    }
    {
        unsigned char c[5];
        int32_t rel = (int32_t)((unsigned)(size_t)E_SetPos - (TELE_CALL + 5));
        c[0] = 0xE8;
        memcpy(c + 1, &rel, 4);
        if (!pristine(TELE_CALL, c, 5)) {
            tagpu_logf("recorder: Teleport's set-position call 0x%06X holds other bytes: no event "
                       "hooks, and nothing will be recorded", TELE_CALL);
            return;
        }
    }
    for (i = 0; i < 2; i++) {
        unsigned char c[5];
        int32_t rel = (int32_t)((unsigned)(size_t)CLICK_ACTION[i] - (CLICK_CALL[i] + 5));
        c[0] = 0xE8;
        memcpy(c + 1, &rel, 4);
        if (!pristine(CLICK_CALL[i], c, 5)) {
            tagpu_logf("recorder: the click call 0x%06X holds other bytes: no event hooks, and "
                       "nothing will be recorded", CLICK_CALL[i]);
            return;
        }
    }

    /* the stubs of the custom sites */
    for (i = 0; i < 5; i++) {
        unsigned char* p = net[i] = tagpu_detour_stub();
        if (!p) goto fail;
        memcpy(p, PTR(NET_TESTS[i]), 7);                /* the network bit: ZF clear in a network game */
        p += 7;
        *p++ = 0x75; *p++ = 0x07;                       /* jnz over the next test               */
        p = tagpu_detour_cmp_flag(p, &s_rec_fired);     /* else ZF clear while recording        */
        *p++ = 0xE9;
        tagpu_detour_rel(p, NET_TESTS[i] + 7);          /* to the je, which reads ZF            */
    }
    for (i = 0; i < START_SITE_COUNT; i++) {
        unsigned char* p = calls[i] = tagpu_detour_stub();
        if (!p) goto fail;
        *p++ = 0x9C;                                    /* pushfd                               */
        *p++ = 0x60;                                    /* pushad                               */
        *p++ = 0x8D; *p++ = 0x44; *p++ = 0x24; *p++ = 0x24;   /* lea eax,[esp+0x24]: the call's esp */
        *p++ = 0x68; memcpy(p, &i, 4); p += 4;          /* push the site                        */
        *p++ = 0x50;                                    /* push eax                             */
        *p++ = 0xE8; tagpu_detour_rel(p, (unsigned)(size_t)ev_start_site); p += 4;
        *p++ = 0x83; *p++ = 0xC4; *p++ = 0x08;          /* add esp,8                            */
        *p++ = 0x61;                                    /* popad                                */
        *p++ = 0x9D;                                    /* popfd                                */
        *p++ = 0xE9; tagpu_detour_rel(p, START_SITES[i].target);
    }
    for (i = 0; i < QUERY_SITE_COUNT; i++) {
        unsigned char* p = queries[i] = tagpu_detour_stub();
        if (!p) goto fail;
        *p++ = 0x9C;                                    /* pushfd                               */
        *p++ = 0x60;                                    /* pushad                               */
        *p++ = 0x8D; *p++ = 0x44; *p++ = 0x24; *p++ = 0x24;   /* lea eax,[esp+0x24]: the call's esp */
        *p++ = 0x68; memcpy(p, &i, 4); p += 4;          /* push the site                        */
        *p++ = 0x50;                                    /* push eax                             */
        *p++ = 0xE8; tagpu_detour_rel(p, (unsigned)(size_t)ev_query_site); p += 4;
        *p++ = 0x83; *p++ = 0xC4; *p++ = 0x08;          /* add esp,8                            */
        *p++ = 0x61;                                    /* popad                                */
        *p++ = 0x9D;                                    /* popfd                                */
        *p++ = 0xE9; tagpu_detour_rel(p, 0x004B0BC0u);
    }
    for (i = 0; i < FS_RNG_SITES; i++) {
        unsigned char* p = draws[i] = tagpu_detour_stub();
        if (!p) goto fail;
        *p++ = 0xFF; *p++ = 0x74; *p++ = 0x24; *p++ = 0x04;   /* push dword [esp+4]: the n      */
        *p++ = 0x68; memcpy(p, &i, 4); p += 4;          /* push the site                        */
        *p++ = 0xE8; tagpu_detour_rel(p, (unsigned)(size_t)feat_draw); p += 4;
        *p++ = 0xC2; *p++ = 0x04; *p++ = 0x00;          /* ret 4, the RNG's own                 */
    }
    {
        unsigned char* p = blast = tagpu_detour_stub();
        if (!p) goto fail;
        *p++ = 0xFF; *p++ = 0x74; *p++ = 0x24; *p++ = 0x08;   /* push dword [esp+8]: selfd      */
        *p++ = 0xFF; *p++ = 0x74; *p++ = 0x24; *p++ = 0x08;   /* push dword [esp+8]: the unit   */
        *p++ = 0xE8; tagpu_detour_rel(p, (unsigned)(size_t)rec_blast); p += 4;
        *p++ = 0xC2; *p++ = 0x08; *p++ = 0x00;          /* ret 8, the explosion's own           */
    }
    {
        unsigned char* p = tele = tagpu_detour_stub();
        if (!p) goto fail;
        for (k = 0; k < 5; k++) {                       /* push dword [esp+0x14], five times:   */
            *p++ = 0xFF; *p++ = 0x74; *p++ = 0x24; *p++ = 0x14;   /* layer, z, alt, x, the unit */
        }
        *p++ = 0xE8; tagpu_detour_rel(p, (unsigned)(size_t)rec_teleport); p += 4;
        *p++ = 0xC2; *p++ = 0x14; *p++ = 0x00;          /* ret 0x14, the set-position's own      */
    }
    {
        unsigned char* p = source = tagpu_detour_stub();
        if (!p) goto fail;
        memcpy(p, SOURCE_BYTES, 4); p += 4;             /* mov ecx,[esp+0x10]: the source cell   */
        *p++ = 0x60;                                    /* pushad                               */
        *p++ = 0x51;                                    /* push ecx                             */
        *p++ = 0xE8; tagpu_detour_rel(p, (unsigned)(size_t)feat_source); p += 4;
        *p++ = 0x83; *p++ = 0xC4; *p++ = 0x04;          /* add esp,4                            */
        *p++ = 0x85; *p++ = 0xC0;                       /* test eax,eax                         */
        *p++ = 0x61;                                    /* popad, which leaves EFLAGS alone     */
        *p++ = 0x0F; *p++ = 0x85; tagpu_detour_rel(p, SOURCE_SKIP); p += 4;   /* jnz: no spread  */
        *p++ = 0xE9; tagpu_detour_rel(p, SOURCE_ON);    /* ecx and eax as stock left them       */
    }
    for (i = 0; i < 2; i++) {
        unsigned char* p = clicks[i] = tagpu_detour_stub();
        if (!p) goto fail;
        *p++ = 0x68; memcpy(p, &i, 4); p += 4;          /* push the button                      */
        *p++ = 0xFF; *p++ = 0x74; *p++ = 0x24; *p++ = 0x08;   /* push dword [esp+8]: the record */
        *p++ = 0xE8; tagpu_detour_rel(p, (unsigned)(size_t)rec_click); p += 4;
        *p++ = 0xC2; *p++ = 0x04; *p++ = 0x00;          /* ret 4, the action's own              */
    }

    /* then all of them */
    for (i = 0; i < OBSERVE_SITE_COUNT; i++)
        if (!tagpu_detour_observe(OBSERVE_SITES[i].va, OBSERVE_SITES[i].stolen,
                                  OBSERVE_SITES[i].n, OBSERVE_SITES[i].fn,
                                  OBSERVE_SITES[i].after)) {
            tagpu_logf("recorder: FAILED the event site 0x%06X after %u others were in: the hooks "
                       "that are in stay inert, and nothing will be recorded",
                       OBSERVE_SITES[i].va, i);
            goto fail;
        }
    for (i = 0; i < 5; i++) {
        if (!tagpu_detour_land(NET_TESTS[i], net[i], 7)) goto landfail;
        net[i] = NULL;
    }
    for (k = 0; k < START_SITE_COUNT; k++) {
        unsigned char c[5];
        int32_t rel = (int32_t)((unsigned)(size_t)calls[k] - (START_SITES[k].call + 5));
        c[0] = 0xE8;
        memcpy(c + 1, &rel, 4);
        if (!tagpu_detour_write(START_SITES[k].call, c, 5)) goto landfail;
        calls[k] = NULL;
    }
    for (k = 0; k < QUERY_SITE_COUNT; k++) {
        unsigned char c[5];
        int32_t rel = (int32_t)((unsigned)(size_t)queries[k] - (QUERY_SITES[k].call + 5));
        c[0] = 0xE8;
        memcpy(c + 1, &rel, 4);
        if (!tagpu_detour_write(QUERY_SITES[k].call, c, 5)) goto landfail;
        queries[k] = NULL;
    }
    for (k = 0; k < FS_RNG_SITES; k++) {
        unsigned char c[5];
        int32_t rel = (int32_t)((unsigned)(size_t)draws[k] - (DRAW_SITES[k] + 5));
        c[0] = 0xE8;
        memcpy(c + 1, &rel, 4);
        if (!tagpu_detour_write(DRAW_SITES[k], c, 5)) goto landfail;
        draws[k] = NULL;
    }
    {
        unsigned char c[5];
        int32_t rel = (int32_t)((unsigned)(size_t)blast - (BLAST_CALL + 5));
        c[0] = 0xE8;
        memcpy(c + 1, &rel, 4);
        if (!tagpu_detour_write(BLAST_CALL, c, 5)) goto landfail;
        blast = NULL;
    }
    {
        unsigned char c[5];
        int32_t rel = (int32_t)((unsigned)(size_t)tele - (TELE_CALL + 5));
        c[0] = 0xE8;
        memcpy(c + 1, &rel, 4);
        if (!tagpu_detour_write(TELE_CALL, c, 5)) goto landfail;
        tele = NULL;
    }
    if (!tagpu_detour_land(SOURCE_TEST, source, sizeof SOURCE_BYTES)) goto landfail;
    source = NULL;
    for (k = 0; k < 2; k++) {
        unsigned char c[5];
        int32_t rel = (int32_t)((unsigned)(size_t)clicks[k] - (CLICK_CALL[k] + 5));
        c[0] = 0xE8;
        memcpy(c + 1, &rel, 4);
        if (!tagpu_detour_write(CLICK_CALL[k], c, 5)) goto landfail;
        clicks[k] = NULL;
    }
    s_sites = 1;
    tagpu_logf("recorder: %u event sites in",
               (unsigned)(OBSERVE_SITE_COUNT + 5 + START_SITE_COUNT + QUERY_SITE_COUNT +
                          FS_RNG_SITES + 2 + 1 + 2));
    cnt_sinks_init();
    ai_hooks_init();
    return;

landfail:
    tagpu_logf("recorder: FAILED a site could not be written: the hooks that are in stay inert, "
               "and nothing will be recorded");
fail:
    for (i = 0; i < 5; i++) tagpu_detour_stub_free(net[i]);
    for (i = 0; i < START_SITE_COUNT; i++) tagpu_detour_stub_free(calls[i]);
    for (i = 0; i < QUERY_SITE_COUNT; i++) tagpu_detour_stub_free(queries[i]);
    for (i = 0; i < FS_RNG_SITES; i++) tagpu_detour_stub_free(draws[i]);
    tagpu_detour_stub_free(blast);
    tagpu_detour_stub_free(tele);
    tagpu_detour_stub_free(source);
    for (i = 0; i < 2; i++) tagpu_detour_stub_free(clicks[i]);
}

/* ---- the entry points ----------------------------------------------------------------------- */

/* A level is recorded when this lever is on at its first iteration: a play default
   (tagpu_opt.c), so every skirmish and multiplayer game is, unless `tagpu_recorder.off` or
   `tagpu_defaults.off` is in the game's folder and `tagpu_recorder.on` is not (a tacli
   instance's bare launch writes the second; `tacli arm <instance> recorder.on` records there). Its text may say `keep N`, how many
   recordings the prune keeps (tagpu_recfile.h, THE PRUNE). It decides whether a game is recorded,
   not what the simulation runs, so it is not a simulation lever and not in the header's lever list. */
#define REC_ON "tagpu_recorder.on"

/* the lever's `keep N`, or REC_KEEP when it names none */
static unsigned keep_count(void)
{
    char b[64];
    const char* k;
    unsigned long n;
    if (tagpu_opt_read(REC_ON, b, sizeof b) < 0 || !(k = strstr(b, "keep "))) return REC_KEEP;
    n = strtoul(k + 5, NULL, 10);
    return n ? (unsigned)n : REC_KEEP;
}

/* THE FORK'S HANDLE (a lifetime). A takeover's fork is written into the file it was played from,
   through a handle the takeover opened (tagpu_replay.c, TK0). Its owners, in order:
   1. the takeover, from TK0 to the arm (TK4b);
   2. s_fork, from tagpu_rec_fork_arm to the next capture point;
   3. the ring, from rec_start;
   4. the writer, from writer_main's start (tagpu_recwriter.c).
   Each move is a store on one thread and then a NULL where it came from; the one that crosses to
   the writer's thread is ordered by CreateThread, which the capture calls after the ring holds
   it. Each owner closes it on its own failure: the takeover when the arm refuses, the level's end
   for an arm no capture point took, ring_free before the writer starts, and the writer's fail and
   finish after. */

/* what a fork needs to be recorded at the next capture point, but the absence of a recording */
static int fork_ok(char* why, unsigned cap)
{
    if (!tagpu_reclaim_level_tracked())
        snprintf(why, cap, "the teardown wrap is not in (tagpu_reclaim.c), so nothing would end "
                 "it");
    else if (!tagpu_simreg_count())
        snprintf(why, cap, "the sim-state registry accepted nothing");
    else if (!s_sites)
        snprintf(why, cap, "the event hooks are not in (tagpu_rec_init)");
    else if (table_too_wide())
        snprintf(why, cap, "%s has rows wider than a record carries", table_too_wide()->name);
    else if (!fin_free())
        snprintf(why, cap, "the process is exiting, or %u earlier recordings' files are still "
                 "being written", REC_FINISHING);
    else
        return 1;
    return 0;
}

/* THE ORDERING that keeps a 1 true until the next capture point: only rec_start takes a finishing
   slot, on this thread, and a writer finishing on another thread only frees one; the other checks
   are fixed once DllMain's attach has run. The process's exit is the exception, and a fork then
   fails at rec_start, its handle closed there. */
int tagpu_rec_fork_ready(char* why, unsigned cap)
{
    if (s_state == ST_RECORDING) {
        snprintf(why, cap, "a recording is in progress");
        return 0;
    }
    return fork_ok(why, cap);
}

/* THE ORDERING of the arm (tagpu_replay.c, TK4b): it is the takeover's last act, after the puppet
   table is off and the replay has stepped down, and the capture that consumes it is the next
   capture point, GameTime T's. In a skirmish nothing runs between the GameTime store 0x4954C0 and
   the capture point 0x4954ED: 0x4954C6 skips the pump block when the step's argument is 0, and the
   skirmish loop passes 0 (0x49693C; DISASSEMBLED). So the timeline's first iteration is the world
   the takeover's rebuild made, complete as every recording's first is. */
int tagpu_rec_fork_arm(RecFork* f)
{
    if (s_state == ST_RECORDING || s_fork.file) return 0;
    s_fork = *f;
    f->file = NULL;
    f->lock = NULL;
    s_state = ST_IDLE;
    tagpu_logf("recorder: timeline %u of %s armed for GameTime %u (parent %u)", s_fork.id,
               s_fork.path, s_fork.fork_at, s_fork.parent);
    return 1;
}

int tagpu_rec_fork_armed(void)
{
    return s_state == ST_IDLE && s_fork.file != NULL;
}

/* the recording's start at this capture point: the counts kept since the level's last start are
   this recording's from here */
static void rec_begin(const Level* L, int tick, const RecMpConfig* mp)
{
    s_bad = s_badlog = 0;
    s_smarks = s_sfulls = s_queries = 0;
    InterlockedExchange(&s_offthread, 0);
    s_nano_unit = NULL;
    s_nano_out = NULL;
    s_rec = rec_start(L, tick, mp);
    if (s_rec) {
        s_state = ST_RECORDING;
        s_rec_fired = s_rec->mode==MODE_SKIRMISH;
        s_tid = s_rec->tid;
    }
}

static void mp_record_begin(const Level* L, int tick, const RecMpConfig* config)
{
    if (s_state!=ST_IDLE) return;
    s_state=ST_DONE;
    if (!tagpu_opt_on(REC_ON)) return;
    if (!tagpu_reclaim_level_tracked() || !tagpu_simreg_count() || !s_sites) {
        tagpu_logf("recorder: native file prerequisites unavailable: contributions continue");
        return;
    }
    cnt_start(L,1);
    rec_begin(L,tick,config);
    if (s_rec)
        tagpu_logf("recorder: native file retains observed world and owner contributions; "
                   "it plays forward from its start, with no seek");
}

static void mp_record_end(int channel_ended)
{
    RecMpFile* f=s_mp_file;
    if (!f) return;
    /* Clear the producer's borrow before the writer can acquire ended and free.
       The channel journal is game-thread-only, so detach closes every producer. */
    s_mp_file=NULL;
    tagpu_recmp_file_end(f,channel_ended);
}

static void rec_stop(unsigned reason)
{
    s_tid = 0;
    rec_end(s_rec, reason);
    s_rec = NULL;
    s_state = ST_DONE;
}

/* rec_end lets the ring go (`r->ring` NULL) before rec_stop and the teardown clear s_rec, all on
   this thread */
unsigned tagpu_rec_ring_used(void)
{
    Rec* r = s_rec;
    if (s_state != ST_RECORDING || !r || !r->ring || s_tid != GetCurrentThreadId()) return 0;
    return ring_used(r);
}

int tagpu_rec_rewind_ready(void)
{
    Rec* r = s_rec;
    return s_state == ST_RECORDING && r && r->mode == MODE_SKIRMISH && !s_suspended &&
           !r->ev_full && !InterlockedCompareExchange(&r->ring->failed, 0, 0);
}

int tagpu_rec_rewind_open(unsigned* timeline, char* why, unsigned whycap)
{
    Rec* r = s_rec;
    if (!tagpu_rec_rewind_ready()) {
        snprintf(why, whycap, "no healthy live recording");
        return 0;
    }
    *timeline = r->ring->fork.id;
    /* Published capture bytes precede this request. The writer reads the request before wpub,
       drains that prefix, then acknowledges only after writing its complete iterations. */
    InterlockedIncrement(&r->ring->flush_req);
    SetEvent(r->wake);
    return 1;
}

int tagpu_rec_rewind_flush(char* path, unsigned cap)
{
    Rec* r = s_rec;
    if (s_state != ST_RECORDING || !r || r->mode!=MODE_SKIRMISH || r->ev_full ||
        InterlockedCompareExchange(&r->ring->failed, 0, 0)) return -1;
    if (InterlockedCompareExchange(&r->ring->flush_done, 0, 0) !=
        InterlockedCompareExchange(&r->ring->flush_req, 0, 0)) return 0;
    /* The writer chooses a suffix when the requested filename already exists. Its
       immutable actual path is visible only after the acknowledged file writes. */
    if (path && cap) snprintf(path, cap, "%s", r->ring->opened_path);
    return 1;
}

int tagpu_rec_suspend(int on)
{
    unsigned z;
    Rec* r = s_rec;
    if (s_state != ST_RECORDING || !r || r->mode!=MODE_SKIRMISH) return 0;
    if (on) {
        if (tagpu_rec_rewind_flush(NULL, 0) != 1) return 0;
        seats_end(r, REC_END_FORKED, r->rewind_end);
        s_suspended = 1;
        s_tid = 0;
        s_rec_fired = 0;
    } else {
        /* Observers were inert during the rebuild. Compare every grid row against the original
           baseline; the pool, map, globals, units and tables already compare their whole image.
           The ring still holds step G's events; capture G+1 publishes them before its images. */
        for (z = 0; z < r->feat->h; z++) {
            r->feat->lo[z] = 0;
            r->feat->hi[z] = (unsigned short)(r->feat->w - 1);
        }
        s_suspended = 0;
        s_tid = r->tid;
        s_rec_fired = 1;
    }
    return 1;
}

void tagpu_rec_pending_events(RecPendingVisit visit, void* ctx)
{
    Rec* r = s_rec;
    unsigned at;
    if (!s_suspended || !r) return;
    /* [wpub,w) belongs only to the game thread: the writer cannot read or reclaim it. */
    at = (unsigned)InterlockedCompareExchange(&r->ring->wpub, 0, 0);
    while (at != r->w) {
        unsigned pos = at & (REC_RING_BYTES - 1);
        RecHdr h;
        memcpy(&h, r->ring->buf + pos, sizeof h);
        if (h.kind == RK_PAD) { at += REC_RING_BYTES - pos; continue; }
        visit(ctx, h.kind, r->ring->buf + pos + sizeof h, h.len);
        at += (sizeof h + h.len + 3) & ~3u;
    }
}

HANDLE tagpu_rec_rewind_end(void)
{
    HANDLE done;
    Rec* r = s_rec;
    if (!s_suspended || !r || !DuplicateHandle(GetCurrentProcess(), r->done,
        GetCurrentProcess(), &done, 0, FALSE, DUPLICATE_SAME_ACCESS)) return NULL;
    ring_publish(r, 0);
    rec_stop(REC_END_FORKED);
    s_suspended = 0;
    return done;
}

static void rec_capture(void);
void __cdecl tagpu_rec_capture(void)
{
    /* the frame profiler: the unit tick is what the stub calls after this, so its span opens
       here, and a mark inside the tick charges the tick and not the span before it */
    tagpu_prof_mark(TAGPU_PROF_GAME, TAGPU_PG_TICK_OURS);
    rec_capture();
    tagpu_prof_mark(TAGPU_PROF_GAME, TAGPU_PG_UNITS);
}

static void rec_capture(void)
{
    char* ta = ta_main();
    Level L;
    int tick, ok, mode, t;
    unsigned w0;
    LARGE_INTEGER t0, t1;
    Rec* r;

    slice_epoch();                      /* every capture point's, recorded or not */
    if (s_suspended) return;
    s_fphase = 0;
    s_turn = s_key = 0;                 /* the group's start: before 0x48AD30's first turn */
    s_relinked = 0;
    if (!ta || !level_read(ta, &L)) return;
    masks_init();
    tick = *(int*)(ta + OFF_GAMETIME);
    mode = game_mode(ta);
    /* a NOP of ours that a failed restore left at a contest site hands a contested cell to the
       incumbent where the engine hands it to a type-3 seat's unit, so this peer would stamp
       otherwise than the others; another module's bytes there are its own business */
    if (mode == MODE_NETWORK && tagpu_puppet_contest_kept())
        tagpu_refuse("This network game cannot start: a replay played earlier in this session "
                     "changed the game's rule for units sharing a cell and could not put it "
                     "back. Restart the game.");
    if (mode == MODE_NETWORK && ((unsigned char)ta[OFF_NETWORK] & 1)) mp_capture(&L, (unsigned)tick);
    ai_finish((unsigned)tick);

    if (s_state == ST_IDLE && s_fork.file) {
        /* a fork's first iteration (tagpu_rec_fork_arm): checked once more by value, since the
           arm, and recorded whatever REC_ON says */
        char why[160];
        s_state = ST_DONE;
        cnt_start(&L, mode == MODE_SKIRMISH && s_sites);
        if (mode != MODE_SKIRMISH) snprintf(why, sizeof why, "the game is not a skirmish");
        if (mode != MODE_SKIRMISH || !fork_ok(why, sizeof why)) {
            tagpu_logf("recorder: FAILED timeline %u of %s is not recorded: %s", s_fork.id,
                       s_fork.path, why);
            CloseHandle(s_fork.file);
            s_fork.file = NULL;
            recfile_unlock(&s_fork.lock, s_fork.path);
        } else {
            rec_begin(&L, tick, NULL);
            if (s_fork.file) {          /* rec_start failed before the ring took it */
                CloseHandle(s_fork.file);
                s_fork.file = NULL;
                recfile_unlock(&s_fork.lock, s_fork.path);
            }
        }
    } else if (s_state == ST_IDLE) {
        /* A recording starts at a level's first iteration, or at a fork's (tagpu_rec_fork_arm),
           or not at all, and only when its end is certain: the teardown wrap ends it
           (tagpu_rec_level_end), before the unit array is freed, and without the wrap nothing
           would. A level's starts only when REC_ON asks. */
        s_state = ST_DONE;
        cnt_start(&L, mode == MODE_SKIRMISH && s_sites &&
                      (tagpu_puppet_on() || tagpu_opt_on(REC_ON)));
        if (mode == MODE_SKIRMISH) {
            if (tagpu_puppet_on())
                tagpu_logf("recorder: not recording: this level plays a recording");
            else if (!tagpu_opt_on(REC_ON))
                tagpu_logf("recorder: not recording: %s is off (its .off file, tagpu_defaults.off)", REC_ON);
            else if (!tagpu_reclaim_level_tracked())
                tagpu_logf("recorder: not recording: the teardown wrap is not in (tagpu_reclaim.c), "
                           "so nothing would end a recording");
            else if (!tagpu_simreg_count())
                tagpu_logf("recorder: not recording: the sim-state registry accepted nothing");
            else if (!s_sites)
                tagpu_logf("recorder: not recording: the event hooks are not in (tagpu_rec_init)");
            else
                rec_begin(&L, tick, NULL);
        }
    }
    dumps_take(&L, tick);
    if (s_state != ST_RECORDING) return;

    r = s_rec;
    if (r->ev_full) { rec_stop(REC_END_RING); return; }
    if (InterlockedCompareExchange(&r->ring->failed, 0, 0)) { rec_stop(REC_END_WRITE); return; }
    if ((unsigned)mode != r->mode ||
        (r->mode==MODE_NETWORK && (!s_mp_channel || !((unsigned char)ta[OFF_NETWORK]&1)))) {
        rec_stop(REC_END_MODE); return;
    }
    if (L.begin != r->begin || L.nslots != r->nslots || tick <= r->tick) {
        rec_stop(REC_END_LEVEL);
        return;
    }
    /* the last step's events end its iteration: out they go, before this one starts; a yard
       still held met no create in its step (ev_yard) */
    ring_publish(r, 0);
    r->ydropped += r->nyhold;
    r->nyhold = 0;
    rec_yard_end(&r->ystep);
    r->L = L;
    QueryPerformanceCounter(&t0);
    w0 = r->w;
    ok = ring_put(r, RK_TICK, &tick, 4, NULL, 0) && cap_units(r, &L) && cap_players(r, &L);
    t = ok ? cap_orders(r, &L) : 0;
    if (t < 0) { r->w = w0; rec_stop(REC_END_ORDERS); return; }
    t = t ? cap_tables(r, &L) : 0;
    if (t < 0) { r->w = w0; rec_stop(REC_END_TABLE); return; }
    t = t ? cap_verify(r, &L) : 0;
    if (t < 0) { r->w = w0; rec_stop(REC_END_ORDERS); return; }
    t = t ? cap_features(r, &L) : 0;
    if (t < 0) { r->w = w0; rec_stop(REC_END_FEATURES); return; }
    t = t ? cap_globals(r, L.ta) : 0;
    t = t ? cap_proj(r, &L) : 0;
    if (t < 0) { r->w = w0; rec_stop(REC_END_PROJ); return; }
    t = t ? cap_mapped(r, &L) : 0;
    if (t < 0) { r->w = w0; rec_stop(REC_END_MAPPED); return; }
    t = t ? cap_pov(r, &L, tick) : 0;
    if (!t) {
        /* the iteration does not fit: the recording ends after the last whole one, and what this
           one wrote is dropped unpublished */
        r->w = w0;
        rec_stop(REC_END_RING);
        return;
    }
    ring_publish(r, 0);
    QueryPerformanceCounter(&t1);
    r->iterations++;
    if (r->first) {
        r->cost_first = t1.QuadPart - t0.QuadPart;
    } else {
        r->cost += t1.QuadPart - t0.QuadPart;
        if (t1.QuadPart - t0.QuadPart > r->cost_max) {
            r->cost_max = t1.QuadPart - t0.QuadPart;
            r->max_tick = tick;
            r->max_bytes = r->w - w0;
        }
        r->pages += r->pages_now;
        if (r->pages_now > r->pages_max) r->pages_max = r->pages_now;
    }
    r->tick = tick;
    r->first = 0;
}

/* The level's last step has run, so its events end its iteration, unless one of them did not fit. */
#ifdef TAGPU_COVER
/* The coverage build only: the writer's end of the file (finish) is part of what a level's
   coverage reports, so the level end waits for the file it has just ended, by the writer's own
   `done` event. Only the game thread takes or closes a slot (fin_take), so the handle stays open
   through the wait. */
static void cover_wait(int fin)
{
    HANDLE h;
    fin_lock();
    h = fin >= 0 && fin < REC_FINISHING ? s_fin[fin] : NULL;
    fin_unlock();
    if (h) WaitForSingleObject(h, INFINITE);
}
#endif

void tagpu_rec_level_end(void)
{
    unsigned i, k = 0;
    /* Teardown enters on the producer's game thread before the unit-array free.
       Copied final roots precede final source seals; no hook can retain this
       level context after it is cleared. */
    if (s_mp_channel) {
        const char* why =
            !tagpu_recmp_chat_inbox_finish(s_mp_chat_inbox,&s_mp_active_match,s_mp_local,
                                           &s_mp_roster,s_mp_text_queue)
                ? "the copied chat inbox did not finish into the text queue" :
            s_mp_roots_failed || s_mp_text_failed || s_mp_pov_failed
                ? "a root, text or click publication was refused" :
            !mp_events_flush(~0u) ? "the final events did not flush" : NULL;
        if (why) {
            tagpu_logf("recmp: final contributions refused at the level's end: %s", why);
            tagpu_recmp_abort(s_mp_channel,E_ABORT);
        }
    }
    mp_roots_end();
    tagpu_recmp_end(s_mp_channel);
    mp_record_end(1);
    s_mp_channel = NULL;
    s_mp_consuming = 0;
    tagpu_recmp_orders_end(s_mp_orders);
    s_mp_orders = NULL;
    tagpu_recmp_players_end(s_mp_players);
    s_mp_players = NULL;
    tagpu_recmp_seats_end(s_mp_seats);
    s_mp_seats = NULL;
    tagpu_recmp_units_end(s_mp_units);
    s_mp_units = NULL;
    mp_explored_end();
    mp_pov_end();
    memset(&s_mp_roster, 0, sizeof s_mp_roster);
    s_mp_tried = 0;
    memset(s_mp_orders_seen, 0, sizeof s_mp_orders_seen);
    /* a timed dump does not outlive its level, whose GameTime the next level starts again; an
       untimed one is taken at the next level's first capture point */
    for (i = 0; i < s_narmed; i++) {
        if (s_armed[i].at)
            tagpu_logf("recorder: dump %s for GameTime %u not taken: the level ended",
                       s_armed[i].name, s_armed[i].at);
        else
            s_armed[k++] = s_armed[i];
    }
    s_narmed = k;
    if (s_fork.file) {
        tagpu_logf("recorder: timeline %u of %s is not recorded: the level ended before its first "
                   "iteration", s_fork.id, s_fork.path);
        CloseHandle(s_fork.file);
        s_fork.file = NULL;
        recfile_unlock(&s_fork.lock, s_fork.path);
    }
    s_tid = 0;
    s_cnt.tid = 0;
    if (s_ai.tid) tagpu_logf("recorder: AI activity %s incomplete: level ended", s_ai.name);
    s_ai.tid = 0;
    if (s_state == ST_RECORDING && s_rec) {
        int fin = s_rec->fin;
        if (!s_rec->ev_full) ring_publish(s_rec, 0);
        rec_end(s_rec, s_rec->ev_full ? REC_END_RING : REC_END_TEARDOWN);
#ifdef TAGPU_COVER
        cover_wait(fin);
#else
        (void)fin;
#endif
    }
    s_rec = NULL;
    s_suspended = 0;
    s_state = ST_IDLE;
    tagpu_cover_flush();    /* after the recording's end, so its end is in the level's coverage */
}
