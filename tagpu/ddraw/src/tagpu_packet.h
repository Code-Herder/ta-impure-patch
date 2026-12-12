#ifndef TAGPU_PACKET_H
#define TAGPU_PACKET_H

#define TAGPU_RESOURCE_QUEUED 1u
#define TAGPU_RESOURCE_CANCEL 2u
/* tagpu_packet — the frame packet exchange, consumer side.

   Design: research/notes/frame-packet-exchange.html. The game thread publishes
   a COPY of the per-frame engine state it owns, once per presented frame at
   most, from the DrawGameScreen observer's `after` (post-flip, in-play frames
   only); the render thread takes the latest copy once at the top of its frame
   and reads nothing but that copy for the rest of it. The exchange is one
   aligned word and two `xchg`s — no lock, no wait on either side, four slots
   that are always a permutation of {W, cell, READ, PREV} (tagpu_packet.c).

   THE OTHER DIRECTION is the same primitive with the threads
   swapped: the render thread posts a COMMAND record — the zoom level in
   force, the cursor anchor's eye delta, the camera hold, the follow release,
   and what the render thread made of the replay's Follow —
   and the game thread takes the latest one at the top of every in-play draw
   (the observer's `before`, post-tick, pre-draw) and writes the engine's
   words there, on the thread that owns them. The render thread stores into
   no engine memory. The packet echoes what was applied (`cmd_ack_*`), and
   the render thread draws from the packet's eye PLUS the deltas not yet
   acknowledged — prediction reconciled by the next packet, so a wheel notch
   is drawn on the frame it happens and never wobbles.

   WHAT THIS HEADER IS. The two records' layouts and the consumer's calls. No
   engine address appears here: the fields say what they MEAN, and the one
   file that knows where each comes from is the publisher (tagpu_packet_pub.c,
   through inc/tagpu_engine.h). A module on the render thread receives the
   packet pointer from the driver, through TAGPU_FRAME / TAGPU_FXVIEW, and may
   not acquire on its own; the pointer is valid for THIS frame only.

   WHAT THE PACKET CARRIES. The header, the marker text's font as glyph
   bytes, and the view (the addressable rect, the palette and gamma, the
   command acknowledgement); the four world tables — units, pieces, wrecks and
   feature anchors — with the header fields they need (the GUI colours, the
   mouse and the build cursor, the engine's shade table); the three effect
   tables — projectiles, explosions and flying debris — and the particles'
   emitter events, with the LHT ramp, the ALP/LHT capability bits and
   the whole 256-byte GUI colour LUT they need; the fog of war's source bits; the UI
   layer's render half; and a playback's overlays, its recorded cursors and
   clicks with each recorded player's colour; the sites a multi-building
   placement previews; the reclaim sweep's ring; and the dots a held formation
   move would order. Every table has its `off`/`n` here. The acquire is
   tick-aware, so the two packets the consumer holds always span two distinct
   sim ticks. The effect tables' gather is CACHED PER SIM TICK in the
   publisher: the engine's two effect passes read their arrays and write
   nothing, so two publishes of one tick must produce the same table. */
#include <stdint.h>
#include "tagpu_limits.h"   /* the effect pools' sizes: the tables hold every record */
#include "tagpu_wikipk.h"   /* the in-game wiki's record and its part of the command record */
#include "tagpu_fogsrc.h"   /* the fog source's format and TAGPU_FOG_MAXDIM */
#include "tagpu_pevt.h"     /* the nano spray's emitter event, the packet's record of it */

/* One glyph of the marker font, as a self-contained one-glyph FONT OBJECT the
   engine's own blitter 0x4CCF60 accepts: [rows][0][yoff][code][u16 6][w][bits]
   — the same four header fields the blitter reads, a one-entry offset table,
   and the glyph's width byte and packed bit rows copied verbatim from the
   engine's font on the game thread. `off` is the object's byte offset inside
   the packet's font area; `w` the width, duplicated here so a measure never
   touches the bits. w == 0: the font has no such glyph (or it did not fit). */
typedef struct TAGPU_PK_GLYPH {
    uint16_t off;
    uint8_t  w;
    uint8_t  pad;
} TAGPU_PK_GLYPH;

#define TAGPU_PK_GLYPH_LO   0x20u
#define TAGPU_PK_GLYPH_HI   0x7Eu
#define TAGPU_PK_NGLYPH     (TAGPU_PK_GLYPH_HI - TAGPU_PK_GLYPH_LO + 1)   /* 95 */
#define TAGPU_PK_FONT_MAX   (16u * 1024u)   /* the font area's cap, bytes: a stock
                                               font is 1..2 KB; past this, glyphs
                                               are dropped and `truncated` says so */
#define TAGPU_PK_GLYPH_HDR  7u              /* header 4 + table entry 2 + width 1 */

/* truncated bits */
#define TAGPU_PK_TRUNC_FONT   0x1u
#define TAGPU_PK_TRUNC_STRESS 0x2u          /* the stress lever's dummy table   */


/* ---- THE WORLD TABLES ---------------------------------------------------
   One contiguous block per slot: this header, then the tables, 4-aligned, each
   named by an `off_`/`n_` pair below. Every field says where the publisher
   reads it (game thread, in-play frames only) and the bound it applies. A
   `_key` is an engine address that crosses as an OPAQUE IDENTITY — a cache key
   the render thread compares and never dereferences — with one stated
   exception, PK_PIECE.node, whose paragraph says why.

   NOTHING PER-UNIT IS DEREFERENCED ON THE RENDER THREAD. The unit array and
   every Object3do field the passes read are copied here by
   the thread that owns them, which is what closes the audit's open hazard
   (cross-thread-engine-reads.md §5 row 2: the unsynchronised begin/end pair). */

/* 104 B, one per LIVE unit, in engine slot order. The table's CAPACITY is the
   engine's own slot count (`unit_slots` above), so a unit is never cut: the
   engine allocates slots in per-player blocks and a walk stopped short would
   drop the highest-numbered players entirely (the plan's §5 card). */
typedef struct TAGPU_PK_UNIT {
    uint32_t state;          /* unit+0x110: bit28 alive, bit14 excluded,
                                bit4 selected, bit17 cargo-chain skip,
                                bit29 structure (cached-shadow blit), bit9 sonar */
    int32_t  pos[3];         /* unit+0x6A / +0x6E / +0x72, 16.16: x, altitude, depth */
    uint32_t squad;          /* unit+0xAC, read as a DWORD because 0x469C55 does */
    uint32_t o3_key;         /* unit+0x9E, the Object3do address, KEY: the pose
                                caches key on it and nothing dereferences it   */
    uint32_t piece_off;      /* byte offset of this unit's PK_PIECE run, 0 = none */
    uint32_t def_mask;       /* UnitDef+0x241, the FBI booleans (bit12 canhover,
                                bit19 floater, bit25 noshadow, bit30 digger)    */
    float    nano;           /* unit+0x104, the fraction of the build REMAINING */
    int32_t  max_health;     /* UnitDef+0x1FA, read as the engine's divisor does */
    uint16_t rot[3];         /* unit+0x64: bank, heading (+0x66), pitch         */
    uint16_t bturn[3];       /* Object3do+0x18 / +0x1A / +0x1C, the cached body
                                turn the compose folds into the base piece      */
    uint16_t slot;           /* index in the engine's unit array (stride 0x118) */
    uint16_t id;             /* unit+0xA8, the stable in-game id: the lerp's key
                                and the only thing two packets are matched on   */
    uint16_t model_id;       /* unit+0xA6; the entry is DROPPED unless
                                model_id < udef_count, so an index taken from a
                                recycled slot can never address the model table
                                out of bounds                                   */
    uint16_t type_row;       /* the UnitDef row of unit+0x92, bounded by
                                udef_count; 0xFFFF = the def did not resolve     */
    uint16_t nparts;         /* Object3do+0x00, <= TAGPU_PBMAXPIECE             */
    uint16_t piece_n;        /* nparts when the unit is inside the WIDEST zoom
                                rect plus a margin, else 0 — never the current
                                zoom level, which a held packet outlives        */
    uint16_t base_piece;     /* (Object3do+0x1E - prim0) / 0x36, the piece the
                                body turn folds into; 0xFFFF = none             */
    int16_t  health;         /* unit+0x108                                      */
    int16_t  cargo_first;    /* unit+0x8A / +0x8E resolved to PACKET indices,   */
    int16_t  cargo_next;     /* -1 = none                                        */
    int16_t  comp_w, comp_h; /* the unit composite's GAFFrame rect and hotspot  */
    int16_t  comp_hx, comp_hy;
    uint8_t  owner;          /* unit+0xFF, player id                            */
    uint8_t  cloak;          /* unit+0x10E, bit2 = actively cloaked             */
    uint8_t  flags;          /* TAGPU_PK_U_* below                              */
    uint8_t  ground_h;       /* the feature cell's height byte under the anchor */
    uint8_t  logo;           /* PlayerInfo+0x96 of the owner: the frame of a
                                team-coloured face (0x45861C). It is the
                                player's chosen colour and is NOT the owner id;
                                TAGPU_PK_LOGO_NONE when the read did not
                                validate                                        */
    uint8_t  bsel;           /* SMART SELECT'S PREVIEW while a box is dragged:
                                TAGPU_PK_BSEL_IN / _OUT, the selected bit the
                                release would leave; TAGPU_PK_BSEL_NONE outside
                                a preview, when the unit's own bit 4 is shown
                                (tagpu_smartsel.h)                              */
    uint16_t rsel;           /* THE REPLAY'S SELECTION OVERLAY: bit p set = the
                                recorded player p's selection holds this unit,
                                p in 0..9 (tagpu_replay.c, THE OVERLAYS); 0
                                outside a playback or with the overlay off    */
    char     name[16];       /* UnitDef+0x20 UnitName, LOWERCASED and NUL-padded:
                                what the roster and scaffold log lines print.
                                16 is the FBI
                                field's own width; a longer name is truncated    */
} TAGPU_PK_UNIT;

#define TAGPU_PK_BSEL_NONE    0u     /* PK_UNIT.bsel: no preview, the state's bit 4 */
#define TAGPU_PK_BSEL_OUT     1u     /* the release would leave the unit unselected  */
#define TAGPU_PK_BSEL_IN      2u     /* the release would leave it selected          */
#define TAGPU_PK_LOGO_NONE    0xFFu  /* PK_UNIT.logo / PACKET.local_logo: no colour read */
#define TAGPU_PK_U_DEPTHPLANE 0x01u  /* the composite has a depth plane (path B) */
#define TAGPU_PK_U_NATIVE     0x02u  /* tagpu_native_owns_unit() said yes, on the
                                        GAME thread, with the def in hand        */
#define TAGPU_PK_U_INRECT     0x04u  /* inside the tables' reach: pieces carried
                                        when the model has any and the arena has
                                        room                                     */
#define TAGPU_PK_U_GROUND     0x08u  /* ground_h is a real cell: the unit's anchor
                                        tile was inside the map                   */
#define TAGPU_PK_U_UNSEEN     0x10u  /* the engine's draw list leaves this unit out:
                                        not the viewed player's, and
                                        UnitInPlayerLOS 0x465AC0 refuses it
                                        (tagpu_packet_pub_unit_seen)              */
/* WHICH PIECES SHOW AN ANIMATED FACE'S CURRENT FRAME. A face whose texture is a
   sequence of more than one frame and not a team colour (FF_ANIM set, FF_TEAM
   clear) draws `0x4B7EE0(&face+0x10)`, the anim state's current frame, when the
   piece is drawn with mode 0, and frame 0 (`0x4B7F30(face+0x18, 0)`) otherwise
   (0x459B08..0x459B86, 0x458635..0x458656). The draw the engine took for the
   unit this frame decides the mode; the publisher reads it after that draw
   (tagpu_packet_pub.c, `anim_class`). At most one of the two is set; neither =
   every piece frame 0. */
#define TAGPU_PK_U_ANIMDC     0x20u  /* the dont-cache pieces (P_FLAGS bit1 clear) */
#define TAGPU_PK_U_ANIMALL    0x40u  /* every piece                               */

/* 8 B, one per entry of the engine's animated-face list (main+0x148EB, count
   main+0x148E7): the anim state the binder 0x42A140 registers for each face
   that takes a sequence of more than one frame and no team colour (0x42A21D..
   0x42A282: `face+0x10`), which 0x415B30 advances one step a game-loop pass
   through 0x4B8B90. Sorted by `state`, strictly increasing (the acquire checks
   it), so the bake finds a face's frame by binary search. `state` is a KEY
   compared against a template face's address + 0x10 and never dereferenced;
   `frame` is the state's u16 frame, already bounded on the game thread below the
   sequence's own count, or TAGPU_PK_ANIM_NONE when the state names no sequence
   or a frame past it (the engine then paints nothing for the face). */
typedef struct TAGPU_PK_ANIM {
    uint32_t state;
    uint16_t frame;
    uint16_t pad;
} TAGPU_PK_ANIM;
#define TAGPU_PK_ANIM_NONE    0xFFFFu
#define TAGPU_PK_MAX_ANIM     16384u

/* 8 B, one per UnitDef row, indexed by PK_UNIT.type_row: what the strategic icons
   need to know of a unit's TYPE (tagpu_icontype.h). Built once a level on the
   game thread and carried whole in every in-play packet. The consumer bounds
   `type_row < utype_n`; `utype_n == 0` -- no table this level, or it did not
   fit this packet (TAGPU_PK_TRUNC_UTYPE) -- means no icons this frame, and
   every unit is drawn as its model. `cls` is DATA to the consumer, which
   treats a value at or past TAGPU_ICLS_N as no icon. */
typedef struct TAGPU_PK_UTYPE {
    uint8_t  cls;            /* TAGPU_ICLS_* (inc/tagpu_icon_rule.h)            */
    uint8_t  layer;          /* the draw order: 0 structures, 1 ground, 2 air,
                                3 commanders (BAR's drawOrder)                  */
    uint8_t  icon;           /* a mod icon set's entry; TAGPU_ICON_NOSET = none */
    uint8_t  pad;
    uint16_t r_px;           /* the model's radius in world px, the hit guard's
                                R (tagpu_zoom.c): 0 = no model, 0xFFFF = past
                                the guard's limit                               */
    uint16_t top_px;         /* how far the model's top edge stands above the
                                unit's anchor on screen, in world px at the
                                heading a structure stands at, 0x8000 (so the
                                greatest y/2 - z of its vertices, in the
                                engine's own projection, 0x467A50): 0 = no model */
} TAGPU_PK_UTYPE;

/* 24 B, piece_n per unit, in the model's own order (parents first).
   `node` IS DEREFERENCED, and that is deliberate: it is the per-TYPE
   Model3DONode template, which the level teardown cascade frees (0x42DB90)
   and no unit's destructor touches, so its lifetime is tagpu_reclaim's
   teardown fence — the same argument tagpu_posebake.c stands on (the plan's
   row 3: "the template ones stay, they are the fence's"). What the packet
   carries instead is the per-UNIT read: the PrimitiveStruct lives inside the
   Object3do, which FreeObjectState 0x45AAA0 frees while the render thread may
   be mid-frame, and it is that read — not the template one — that the game
   thread makes on our behalf. */
typedef struct TAGPU_PK_PIECE {
    int32_t  pos[3];         /* prim+0x04 P_POS, the COB MOVE delta, 16.16      */
    uint16_t turn[3];        /* prim+0x10 P_TURN, 65536 = 360 degrees           */
    uint8_t  flags;          /* prim+0x28 P_FLAGS: bit0 visible                 */
    uint8_t  pad;
    uint32_t node;           /* prim+0x00 P_NODE, the type's template node      */
} TAGPU_PK_PIECE;

/* 44 B (asserted in tagpu_packet_pub.c), one per live wreck record the anchor
   rect names. Posed exactly as a unit is — the engine draws a husk through a
   scratch fake unit — so it carries the same pose fields. */
typedef struct TAGPU_PK_WRECK {
    int32_t  pos[3];         /* record+0x08 / +0x0C / +0x10, 16.16              */
    uint32_t o3_key;         /* record+0x04, KEY                                */
    uint32_t piece_off;
    uint16_t bturn[3];       /* record+0x20 {bank, heading, pitch}; the
                                Object3do's copy is stale (tagpu_featown.c)    */
    uint16_t rec;            /* the record index (stride 0x30)                  */
    uint16_t def;            /* the FeatureDef row of the anchor that named it  */
    uint16_t nparts, piece_n;
    uint16_t base_piece;
    uint16_t col, row;       /* THE ANCHOR TILE, not the husk's own position: the
                                unit pass decides which wrecks are in its rect by
                                the tile, and only then culls by the projected
                                anchor                                           */
    uint16_t ground_h;       /* the ground's height under it, as a unit's        */
} TAGPU_PK_WRECK;

/* 16 B, one per feature-grid cell in the anchor rect that anchors a feature,
   row-major over that rect. PER FRAME, not per level: the def index, the flags
   and the wreck index are sim state the game thread rewrites every tick. The
   six height bytes are the cell's own and the five neighbours the two height
   rules need — the 2x2 corner average of the engine's projection (h, hr, hd,
   hrd) and the left/right/up/down gradient the Classic++ ground light uses
   (hl, h, hr and hu, h, hd) — so a consumer needs no second grid read. */
typedef struct TAGPU_PK_ANCHOR {
    uint16_t col, row;       /* the cell, in 16-px tiles                        */
    uint16_t def;            /* cell+0x08 FT_DEFIDX, live when < 0xFFFB and
                                inside the FeatureDef count; bounded here       */
    uint16_t wreck;          /* cell+0x0A FT_WIDX, valid when flags bit0        */
    uint8_t  flags;          /* cell+0x0C FT_FLAGS: bit0 wreckage present,
                                bits 3.. the seen-by-player nibble              */
    uint8_t  h;              /* cell+0x04, this cell's height byte              */
    uint8_t  hr, hd, hrd;    /* (col+1,row), (col,row+1), (col+1,row+1)         */
    uint8_t  hl, hu;         /* (col-1,row), (col,row-1)                        */
    uint8_t  pad;
} TAGPU_PK_ANCHOR;

/* 8 B, one per feature the MAP placed: the map as its TNT lays it out, before
   the game, a saved game or a scenario has done anything to it -- the anchors
   of the GAF features LoadMap places from the TNT's own feature list, row-major
   over the whole map, and never a 3D one (those are the wreck pool's). What the
   map edge's mirror draws past the map (tagpu_feat.c): a tree burnt, reclaimed
   or crushed during play stays in the mirror, and so does one a saved game had
   lost before it was saved.

   TAKEN ON THE LOADER THREAD, once a load (tagpu_packet_pub.c,
   `mapfeat_at_load`): LoadMap never
   places the TNT's features when it loads a saved game -- the save's own
   records replace them later -- so the grid never holds them there, and the
   list is rebuilt from the TNT by LoadMap's own placement rules. A fresh game
   takes the same path, so the two agree by construction. The publisher adopts
   the result at the level's first in-play draw (tagpu_packet_pub.c).

   PER LEVEL: carried in every packet only until the consumer says it holds
   this level's (`tagpu_feat_mapfeat_holds`), and only while it wants it
   (`tagpu_feat_mapfeat_want`: the feature pass draws, with the mirror on).
   `mapfeat_ok` says the packet carries the WHOLE list, so a map with no
   features at all is a list of none, and held like any other. A consumer
   copies it and keys the copy on `level_gen`. */
typedef struct TAGPU_PK_MAPFEAT {
    uint16_t col, row;       /* the anchor cell, in 16-px tiles, inside the map */
    uint16_t def;            /* cell+0x08 FT_DEFIDX, inside the count when taken */
    uint8_t  lift;           /* (h + hr + hd + hrd) >> 3: the projection's
                                height term, from the same four corners and the
                                same edge clamps as TAGPU_PK_ANCHOR's            */
    uint8_t  pad;
} TAGPU_PK_MAPFEAT;

/* 16 B, one per QUEUED build the order-marker driver would show a site rect
   for — the build-ghost pass draws these as translucent models. `type` is the
   UnitDef index the engine hands MODEL_PTRS, the same index space as
   PK_UNIT.model_id, so the same udef_count bound applies. The publisher copies
   it out of tagpu_order.c's game-thread snapshot under the same lever gate the
   squares are drawn with, so this table and the green squares it mirrors can
   differ only by one presented frame — the copy's age. */
typedef struct TAGPU_PK_BUILD {
    uint16_t type;            /* node+0x36, the build target's unit-type id     */
    uint16_t started;         /* node+0x16 (N_TARGET) resolved to a live unit:
                                 the nanoframe EXISTS and the builder is working
                                 on it, so the site is no longer empty ground.
                                 The square still draws over the frame -- that is
                                 the engine's own behaviour and the marker pass
                                 reproduces it -- but the GHOST must not, or the
                                 player sees a second, solid copy of the building
                                 standing inside the one being built. An exact
                                 link, not a position match: the engine hangs the
                                 created unit on the order node itself, so there
                                 is no tolerance to tune and nothing to race. */
    int32_t  pos[3];          /* node+0x22.., 16.16 x, altitude, z              */
} TAGPU_PK_BUILD;

/* 40 B, one per unit type a ghost is drawn for that HIDES a piece: the build
   cursor's type and every type in PK_BUILD, deduplicated, sorted by `type`.
   A type with nothing hidden has no row and its ghost shows every piece.

   `bits` is one bit per piece in THE GHOST'S OWN WALK ORDER
   (tagpu_model3do.h, tagpu_model_walk, the one function both threads call),
   bit i of bits[i >> 5] set = piece i hidden. What it hides: the pieces the
   type's COB `Create()` hides before its first opcode of uncertain length,
   read on the game thread and not run, and matched to the model the way the
   engine matches them (0x45A950); or, when the FBI sets `PreviewPieces=`,
   every piece that list does not name (tagpu_datakeys.c).

   A consumer applies a row only when `root` is the template it walked and
   `npieces` its own count — both VALUES, compared and never dereferenced —
   so a row can cost a ghost its mask, never a wrong piece. */
typedef struct TAGPU_PK_GHOSTMASK {
    uint16_t type;            /* the UnitDef index, as PK_BUILD.type            */
    uint16_t npieces;         /* the walk's node count, 1..TAGPU_PK_MAXPIECE    */
    uint32_t root;            /* MODEL_PTRS[type] as the game thread read it    */
    uint32_t bits[8];         /* TAGPU_PK_MAXPIECE bits                         */
} TAGPU_PK_GHOSTMASK;

/* 16 B, one per item of the replay's cursor and click overlays, at most
   TAGPU_PK_MAX_OVERLAY. Built at the replay's frame visit from the recording
   alone -- no engine memory -- and copied here BY VALUE (tagpu_replay.c, THE
   OVERLAYS). The coordinates are a world point as the recording names it: the
   integer halves of x, height and z, data and never an index; the marker pass
   projects them and its clip bounds them. The acquire checks `kind` and
   `player`, so a consumer reads both without a test of its own. */
typedef struct TAGPU_PK_OVERLAY {
    uint8_t  kind;            /* TAGPU_PK_OV_*                                  */
    uint8_t  player;          /* the recorded player, 0..9                       */
    uint8_t  colour;          /* the player's palette index (ov_col)             */
    uint8_t  age;             /* a click's ticks since it was made, 0..14; 0 for
                                 a cursor                                        */
    int32_t  x, h, z;         /* world x, height and z, world px                */
} TAGPU_PK_OVERLAY;

#define TAGPU_PK_OV_CURSOR    0u    /* a recorded seat's pointer                    */
#define TAGPU_PK_OV_CLICK     1u    /* a recorded click, as a ring that shrinks     */
#define TAGPU_PK_MAX_OVERLAY  128u
#define TAGPU_PK_OV_PLAYERS   10u   /* ov_col's rows and the players rsel names    */

/* 28 B, one per site of a multi-building placement, at most TAGPU_PK_MAX_PLACE:
   the sites that replace the build cursor's single square and its ghost this
   frame (tagpu_place.c, on the game thread, copied BY VALUE). The layout is
   tagpu_place.h's TagpuPlaceSite, which the publisher asserts field by field.
   `rect` is 0x4197D0's build rectangle (x0, altitude, z0, x1, altitude, z1,
   world px), data the marker pass projects as it projects the square. The
   acquire bounds every coordinate to +-TAGPU_PK_PLACE_COORD, `colour` to the
   three indices below and `type` under udef_count, so a consumer reads all
   three as given. */
typedef struct TAGPU_PK_PLACE {
    int32_t  rect[6];
    uint16_t type;            /* the UnitDef index the site's ghost draws       */
    uint8_t  colour;          /* an index into gui_col: TAGPU_PK_PLACE_*        */
    uint8_t  pad;
} TAGPU_PK_PLACE;

#define TAGPU_PK_PLACE_BLOCKED 0x04u   /* refused as a single click would be  */
#define TAGPU_PK_PLACE_OK      0x0Au   /* placed: the engine's green           */
#define TAGPU_PK_PLACE_TOGGLE  0x0Eu   /* removes a queued build instead       */
#define TAGPU_PK_MAX_PLACE     256u
#define TAGPU_PK_PLACE_COORD   0x100000  /* a world coordinate's sanity bound    */

/* THE RECLAIM SWEEP (tagpu_sweep.c, on the game thread, copied BY VALUE): at
   most one header, while RECLAIM is armed, and its items. The ring is drawn
   through its points, each target and the feature under the cursor bracketed,
   the readout written from the header's counts and sums, and the popup and
   the cursor's tag drawn from the header. The acquire
   bounds every field below (tagpu_packet.c), so a consumer reads them as
   given: the header's kind, style, hot row and flags to their enums, its rects
   ordered and within +-TAGPU_PK_SWEEP_RECT, its centre and radius within
   +-TAGPU_PK_PLACE_COORD and its sums finite and within [0, 1e9]; every item's
   kind to its enum, its point within +-TAGPU_PK_PLACE_COORD, its size within
   [1, TAGPU_PK_SWEEP_BOXMAX] world px; an item table only beside a header. */
typedef struct TAGPU_PK_SWEEP {
    uint8_t  flags;           /* TAGPU_PK_SW_*                                  */
    uint8_t  kind;            /* 0 METAL, 1 ENERGY, 2 ALL                       */
    int8_t   hot;             /* the popup row under the pointer, -1 none       */
    uint8_t  style;           /* the art style: 0 retail, 1 escalation, 2 twilight */
    int16_t  pop[4];          /* the popup's rect x0,y0,x1,y1, game-frame screen
                                 px with the HUD scale applied                  */
    int16_t  tongue[4];       /* the tongue's rect, the same space              */
    int32_t  c[3];            /* the ring's centre: world x, altitude, z (px)   */
    int32_t  r;               /* the ring's radius, world px                    */
    uint16_t nwreck, ntree;   /* the readout: targets returning metal, and
                                 energy only                                    */
    float    metal, energy;   /* the readout's sums                             */
    uint8_t  col[4];          /* palette indices: the kind's colour, the GUI
                                 green, the text, black                         */
} TAGPU_PK_SWEEP;

#define TAGPU_PK_SW_RING   1u   /* a drag is past its threshold: the ring stands */
#define TAGPU_PK_SW_POPUP  2u   /* the kind popup is shown                       */
#define TAGPU_PK_SW_HOVER  4u   /* a feature of the kind is under the cursor     */
#define TAGPU_PK_SW_ARMED  8u   /* RECLAIM is armed                              */
#define TAGPU_PK_SWEEP_RECT 8192  /* a popup rect's sanity bound, screen px      */

/* 20 B, at most TAGPU_PK_MAX_SWEEP. A point (RINGPT) is world x, altitude,
   z. A box (BOX, HOVER) is the rect a bracket frames, on the projected plane
   the marker pass draws on: its corner x, z with the altitude's half already
   taken (h 0) and its size w x d (tagpu_sweep.c `box_item`). */
typedef struct TAGPU_PK_SWEEPITEM {
    uint8_t  kind;            /* TAGPU_PK_SWI_*                                 */
    uint8_t  colour;          /* a palette index                                */
    uint16_t pad;
    int32_t  x, h, z;         /* a point, or a box's corner (world px)          */
    int16_t  w, d;            /* a box's size, world px: 1..BOXMAX; 16 a point  */
} TAGPU_PK_SWEEPITEM;

#define TAGPU_PK_SWI_RINGPT 0u  /* one point of the ring, in order              */
#define TAGPU_PK_SWI_BOX    1u  /* a target inside the ring                     */
#define TAGPU_PK_SWI_HOVER  2u  /* the feature of the kind under the cursor     */
/* a box's size bound, world px: a GAF frame's edge is at most 640
   (TAGPU_GAF_DECMAX), and a sub-frame list's union past this is framed by
   its footprint instead */
#define TAGPU_PK_SWEEP_BOXMAX 1024
/* THE ITEM BUDGET: the ring's points, the targets (SWEEP_MAX_TARGETS) and the
   hovered feature, each cut on its own, so one never starves another and the
   table never passes its sum. 256 points
   keep a ring of 4096 world px, the scan's bound, within a third of a pixel of
   round at zoom 2 (the sagitta r(1 - cos(pi/256)) = 0.3 px at r = 8192 screen
   px), the case a 3840 x 2160 screen reaches. */
#define TAGPU_PK_SWEEP_RINGPTS 256u   /* the ring's points, at most              */
#define TAGPU_PK_SWEEP_TARGETS 1024u  /* the targets bracketed, at most          */
#define TAGPU_PK_MAX_SWEEP  (TAGPU_PK_SWEEP_RINGPTS + TAGPU_PK_SWEEP_TARGETS + 1u)

/* 12 B, one per slot of a held formation move, at most TAGPU_PK_MAX_FORM: the
   dots the gesture would order this frame (tagpu_formation.c, on the game
   thread, copied BY VALUE). The layout is tagpu_formation.h's TagpuFormDot,
   which the publisher asserts field by field. World px; the acquire bounds
   every coordinate to +-TAGPU_PK_PLACE_COORD, so a consumer projects them as
   given. */
typedef struct TAGPU_PK_FORMDOT {
    int32_t  x, alt, z;
} TAGPU_PK_FORMDOT;

#define TAGPU_PK_MAX_FORM   1500u

/* ---- IMPAI'S DEBUG OVERLAY (tagpu_impai.c, THE OVERLAY; game thread, BY VALUE) ----
   What one ImpAI seat knows, drawn by the marker pass while the test lever tagpu_impaiov.on names the
   seat: one header, and the items -- the chosen map layer's nonzero cells, then the seat's rows in slot
   order (its own units, its contacts, its ghosts), then its metal patches. Built on the game thread from
   ImpAI's declared state and content alone, with the ground's height at each item, so a puppet shows
   what the live game showed. The acquire bounds the header's seat below 10 and its layer to its enum,
   every item's kind to its enum, its seat below 10, its point within +-TAGPU_PK_PLACE_COORD, a CELL's
   shade to 1..15 and its side to 1..TAGPU_PK_IMPAI_SIDE; items only beside a header. */
typedef struct TAGPU_PK_IMPAIHDR {
    uint8_t  seat;            /* the seat shown                                 */
    uint8_t  layer;           /* TAGPU_PK_IL_*: what the cells are              */
    uint16_t pad;
    uint32_t radar_age;       /* GameTime less the seat's last published radar
                                 pass; 0xFFFFFFFF before its first              */
    uint32_t known_gen;       /* the seat's knowledge generation               */
} TAGPU_PK_IMPAIHDR;

/* 16 B, at most TAGPU_PK_MAX_IMPAI */
typedef struct TAGPU_PK_IMPAI {
    uint8_t  kind;            /* TAGPU_PK_IM_*                                  */
    uint8_t  seat;
    uint8_t  level;           /* a CELL's shade 1..15, | TAGPU_PK_IM_NEG for a
                                 value below 0; a CONTACT's classes (impai.h's
                                 IMPAI_* bits)                                  */
    uint8_t  size;            /* a CELL's side in 32-px blocks; a CLUSTER's
                                 radius in 16-px map cells                      */
    int32_t  x, h, z;         /* world px: a CELL's corner, a point's centre;
                                 h the ground's height there                    */
} TAGPU_PK_IMPAI;

enum { TAGPU_PK_IM_CELL, TAGPU_PK_IM_CONTACT, TAGPU_PK_IM_GHOST, TAGPU_PK_IM_CLUSTER, TAGPU_PK_IM_OWN,
       TAGPU_PK_IM_LAST = TAGPU_PK_IM_OWN };
enum { TAGPU_PK_IL_GROUND, TAGPU_PK_IL_AIR, TAGPU_PK_IL_WATER, TAGPU_PK_IL_INFLUENCE, TAGPU_PK_IL_PRESENCE,
       TAGPU_PK_IL_REACH, TAGPU_PK_IL_LAST = TAGPU_PK_IL_REACH };
#define TAGPU_PK_IM_NEG      0x80u
#define TAGPU_PK_IMPAI_SIDE  64u      /* a CELL's side bound, 32-px blocks      */
#define TAGPU_PK_MAX_IMPAI   16384u

/* ---- THE WEAPON RANGE RINGS (tagpu_rangeown.c, game thread, BY VALUE) ----
   What tagpu_range.c draws (tagpu_range.h): one header and one record per
   ring. The game thread decides WHICH rings show and of what class -- the
   selection, the unit under the cursor, the builders while a build command
   is active, the defenses by side and class, the defense being placed, and
   the player's per-type toggles -- and resolves every weapon field to a
   number here, so the render thread reads no engine memory. The render
   thread decides how each one LOOKS (BAR's colours, widths and fades) and
   the reach compute pass (tagpu_range_comp.h) its shape over the terrain.

   The acquire bounds every coordinate to +-TAGPU_PK_PLACE_COORD, the range
   to [1, TAGPU_PK_RING_RMAX], `v` to (0, TAGPU_PK_RING_VMAX], `minbarrel`
   to [-pi, pi], gravity to (0, 1] world px a tick squared and every enum to
   its last value, and refuses records without their header. */
typedef struct TAGPU_PK_RANGE {
    uint8_t  flags;          /* TAGPU_PK_RG_*                                  */
    uint8_t  viewer;         /* the viewed player: a change restarts the
                                sensors' grow and shrink (tagpu_range.c),
                                compared, never an index                       */
    uint16_t nsel;           /* the selected units whose rings show (BAR's
                                inner-ring dimming counts them)                */
    uint16_t nbuild;         /* the builders whose build rings show            */
    uint16_t pad2;
    int32_t  mouse[3];       /* world x, altitude, z under the cursor, when
                                TAGPU_PK_RG_MOUSE                              */
    float    grav;           /* the engine's gravity, world px a tick squared  */
} TAGPU_PK_RANGE;

#define TAGPU_PK_RG_MOUSE   0x01u   /* `mouse` holds a point on the map        */
#define TAGPU_PK_RG_SVIEW   0x02u   /* the sensor view is on (`sensorview`): the
                                       sensor records not NEW are drawn as the
                                       coverage, and not only as the preview's */

/* 32 B, at most TAGPU_PK_MAX_RING. */
typedef struct TAGPU_PK_RING {
    uint16_t uidx;           /* the ring's unit in this packet's PK_UNIT table,
                                for the interpolated position; 0xFFFF = none
                                (a placement), and then `pos` is the centre    */
    uint16_t slot;           /* that unit's slot, which the render thread
                                matches against PK_UNIT.slot                   */
    int32_t  pos[3];         /* world x, altitude, z: the shooter's place      */
    float    v;              /* weapon+0x68, world px a tick                   */
    float    minbarrel;      /* weapon+0xC8, radians                           */
    uint16_t range;          /* world px: weapon+0xDC, +0xE0 for a nuke
                                ring, UnitDef+0x212 for a build ring, the
                                coverage radius for a sensor ring              */
    uint8_t  cls;            /* TAGPU_PK_RC_*                                  */
    uint8_t  layer;          /* TAGPU_PK_RL_*                                  */
    uint8_t  style;          /* TAGPU_PK_RS_*                                  */
    uint8_t  flags;          /* TAGPU_PK_RF_*                                  */
    uint16_t pad;
} TAGPU_PK_RING;

/* the classes, BAR's: an attack ring's for the two attack layers, a defense
   ring's for the two defense layers, a sensor's for the sensor layer (the
   coverage the radar pass 0x467440 tests: def +0x204 radar, +0x206 sonar,
   +0x20A radar jam, +0x20C sonar jam) */
enum {
    TAGPU_PK_RC_GROUND = 0, TAGPU_PK_RC_NANO, TAGPU_PK_RC_AA, TAGPU_PK_RC_CANNON,
    TAGPU_PK_RC_LRPC, TAGPU_PK_RC_AIR, TAGPU_PK_RC_NUKE,
    TAGPU_PK_RC_RADAR, TAGPU_PK_RC_SONAR, TAGPU_PK_RC_RADARJAM, TAGPU_PK_RC_SONARJAM,
    TAGPU_PK_RC_LAST = TAGPU_PK_RC_SONARJAM
};
/* the layers, in their draw order: the sensors under the defense
   widget's, the defense widget's under the attack widget's, allies before
   enemies */
enum {
    TAGPU_PK_RL_SENSOR = 0, TAGPU_PK_RL_DEF_ALLY, TAGPU_PK_RL_DEF_ENEMY, TAGPU_PK_RL_ATK_ALLY,
    TAGPU_PK_RL_ATK_ENEMY, TAGPU_PK_RL_LAST = TAGPU_PK_RL_ATK_ENEMY
};
/* the sub-styles that replace a class's colour */
enum {
    TAGPU_PK_RS_NONE = 0, TAGPU_PK_RS_EMP, TAGPU_PK_RS_DGUN, TAGPU_PK_RS_WATER,
    TAGPU_PK_RS_LAST = TAGPU_PK_RS_WATER
};
#define TAGPU_PK_RF_BALLISTIC 0x01u  /* the solver bounds the reach         */
#define TAGPU_PK_RF_NEW       0x02u  /* a sensor ring of the building being
                                        placed; every other sensor ring is
                                        the existing coverage of the viewed
                                        player and its allies              */
#define TAGPU_PK_RF_OFF       0x04u  /* a radar or sonar sensor ring whose unit
                                        is alive and switched off: drawn
                                        shrinking to nothing, as BAR's
                                        widgets show a radar going off      */

#define TAGPU_PK_MAX_RING    4096u
#define TAGPU_PK_RING_RMAX   32767   /* world px                             */
#define TAGPU_PK_RING_VMAX   4096.0f /* world px a tick                      */

/* ---- THE DRAWING BOARD (tagpu_board.c, game thread, BY VALUE) ----------
   The players' lines and markers, and this player's pen: at most one header
   while a level is in play, the segments and the markers. Text is the engine
   font's glyphs alone, 0x20..0x7E, NUL-terminated at `len`. The acquire
   bounds every coordinate to +-TAGPU_PK_PLACE_COORD, every `len` to
   TAGPU_PK_BD_TEXT with the text's bytes in the glyph range up to it and a
   NUL at it, and the flags to their bits, so the marker pass reads them as
   given; a colour is a palette index, which every byte is. */
#define TAGPU_PK_BD_TEXT     60u      /* a marker's text, bytes                */

typedef struct TAGPU_PK_BOARD {
    uint8_t  flags;           /* TAGPU_PK_BD_*                                  */
    uint8_t  colour;          /* this player's palette index                    */
    uint8_t  len;             /* the text box's length, 0..TAGPU_PK_BD_TEXT     */
    uint8_t  black;           /* the GUI's black, every outline's               */
    int32_t  pen[3];          /* the pointer's world point: x, altitude, z      */
    int32_t  box[3];          /* the text box's anchor, the same space          */
    int32_t  erase;           /* the eraser's radius, world px                  */
    char     text[TAGPU_PK_BD_TEXT + 4]; /* the text box's                      */
} TAGPU_PK_BOARD;

#define TAGPU_PK_BD_HELD   1u   /* the draw key is held                        */
#define TAGPU_PK_BD_PEN    2u   /* `pen` is on the world view                   */
#define TAGPU_PK_BD_BOX    4u   /* the text box is open at `box`                */
#define TAGPU_PK_BD_ERASE  8u   /* the eraser is held: its circle shows at `pen` */

/* 28 B, one line segment, at most TAGPU_PK_MAX_BDSEG */
typedef struct TAGPU_PK_BDSEG {
    int32_t  a[3], b[3];      /* its ends: x, altitude, z, world px             */
    uint8_t  colour;          /* its owner's palette index                      */
    uint8_t  pad[3];
} TAGPU_PK_BDSEG;

/* 80 B, one marker, at most TAGPU_PK_MAX_BDMARK */
typedef struct TAGPU_PK_BDMARK {
    int32_t  x, h, z;         /* where it stands, world px; an EDGE arrow's
                                 anchor, h 0                                    */
    uint8_t  colour;          /* its owner's palette index                      */
    uint8_t  flags;           /* TAGPU_PK_BDM_*                                 */
    uint8_t  len;             /* its text's length, 0..TAGPU_PK_BD_TEXT         */
    uint8_t  ping;            /* a marker's minimap ping, 0 none, else what is
                                 left of it in 1..TAGPU_PK_BD_PING              */
    char     text[TAGPU_PK_BD_TEXT + 1];
    uint8_t  dir;             /* EDGE: where the arrow points, 256ths of a turn
                                 from +x toward +z                              */
    uint8_t  pad[2];
} TAGPU_PK_BDMARK;

#define TAGPU_PK_BDM_EDIT   1u  /* the text box edits it: the box is its label  */
#define TAGPU_PK_BDM_CURSOR 2u  /* not a marker: an ally's pointer, its text the
                                   ally's name (tagpu_rec_mp_cursors); never with
                                   EDIT                                          */
#define TAGPU_PK_BDM_EDGE   4u  /* not a marker: the arrow at the view's edge
                                   toward a new marker off the view, at its
                                   anchor, pointing `dir`; alone                 */
#define TAGPU_PK_BD_PING    250u

#define TAGPU_PK_MAX_BDSEG  4096u
#define TAGPU_PK_BD_CURSORS 10u /* a pointer a seat, after every marker          */
#define TAGPU_PK_BD_RECENT  16u /* new markers kept for edge arrows and pings: at
                                   most this many records carry either           */
#define TAGPU_PK_MAX_BDMARK (256u + TAGPU_PK_BD_CURSORS + TAGPU_PK_BD_RECENT)

/* ---- THE EFFECTS AND THE PARTICLE EVENTS --------------------------------
   The engine's three per-frame effect arrays, copied by the thread that owns
   them, and the particles' emitter events (tagpu_patches.c). All are SIM
   STATE — the tick moves a projectile and advances an explosion's anim
   frame, and the two
   engine draw passes (0x49BE60 projectiles, 0x420B00 explosions) read and
   write nothing — so the gather is taken ONCE PER TICK and every packet of
   that tick carries the same table, exactly as the anchor scan is.

   EVERY ENGINE POINTER IS RESOLVED HERE, ON THE GAME THREAD. A sprite's GAF
   frame is looked up through its sequence and its frame number at copy time
   (the sequence is the one the effect names, live while the thread that
   wrote it is the thread reading it); a weapon's colour number goes through
   the GUI colour LUT here. An effect's 3DO MODEL crosses as data, not as an
   address: the publisher poses it with the engine's own rotation and copies
   its faces into the model tables below, so no consumer of these tables ever
   reads a model. */

/* THE MODEL A RECORD DRAWS, as an index into the model table
   (TAGPU_PK_FXMODEL): TAGPU_PK_NOMODEL when the engine draws none for it.
   Any other value at or past `n_fxmodel` is a model the engine draws and this
   packet could not carry -- a node that did not validate, or model tables
   that did not fit the slot -- so a consumer bounds the index by `n_fxmodel`
   and treats everything past it as lost. */
#define TAGPU_PK_NOMODEL    0xFFFFFFFFu

/* 44 B, one per live projectile, in the engine's own array order. The array
   is exactly TAGPU_LIM_PROJ slots (0x499A30 allocates TAGPU_LIM_PROJ x 0x6B)
   and all ten append sites refuse past it (0x49B6EE, 0x49B809, ... `cmp
   ...,imm32 / jge`; tagpu_limits.h raises the allocation and the ten caps
   together), so the walk's bound is the allocation itself rather than a
   sanity cap. */
typedef struct TAGPU_PK_PROJ {
    int32_t  pos[3];         /* proj+0x04/+0x08/+0x0C, 16.16: x, altitude, y */
    int32_t  start[3];       /* proj+0x10/+0x14/+0x18, the tail              */
    uint32_t model;          /* the weapon's model (rendertypes 1, 3 and 6)  */
    uint32_t cmodel;         /* its first child, the thrust flame, only while
                                the projectile is alive (rendertype 1)       */
    uint32_t frame;          /* the resolved sprite (rt 4) or flare (rt 5)
                                GAF frame, already indexed by this tick, 0 =
                                none: an address in the GAF banks, opaque to
                                every consumer but tagpu_gaf.c                */
    int32_t  shadow_y;       /* the ground-shadow blob's screen y in WORLD
                                terms: hi(y) - groundh/2 (the blob is drawn
                                at the terrain point under the projectile)    */
    uint8_t  rt;             /* WeaponStruct+0x10C RenderType, 0..7           */
    uint8_t  col, col2;      /* PALETTE INDICES: the weapon's colour numbers
                                are taken through main+0xDCB here             */
    uint8_t  flags;          /* TAGPU_PK_FX_* below                            */
} TAGPU_PK_PROJ;

#define TAGPU_PK_FX_SHADOW  0x01u   /* draw the ground-shadow blob            */
#define TAGPU_PK_FX_COL2    0x02u   /* the weapon's SECOND colour number is
                                       non-zero, so the laser is two lines.
                                       The test is on the NUMBER, before the
                                       LUT: `col2` below is already an index,
                                       and index 0 is a real colour           */

/* 24 B, one per live explosion. The records are at tagpu_limits_expl_pool()+4
   (stock: inline at main+0x1491F), stride 0x54, and the engine's own add site
   refuses past TAGPU_LIM_EXPL (0x420A42). */
typedef struct TAGPU_PK_EXPL {
    int32_t  pos[3];         /* expl+0x1C/+0x20/+0x24, 16.16                  */
    uint32_t model;          /* the body (+0x00), a piece-explosion record    */
    uint32_t frame;          /* anim state 1's current frame, the opaque
                                sprite, resolved here; 0 = none               */
    uint32_t flash;          /* anim state 2's, the LHT flash; 0 = none       */
} TAGPU_PK_EXPL;

/* 16 B, one per occupied debris particle slot. The slots are the
   TAGPU_LIM_PSYS dwords tagpu_limits_psys_begin() names (stock: 100 at
   0x511DF0..0x511F80); each names a system whose +0x2C is the piece. */
typedef struct TAGPU_PK_DEBRIS {
    int32_t  pos[3];         /* piece+0x16/+0x1A/+0x1E, 16.16                 */
    uint32_t model;          /* the piece's node (+0x00)                      */
} TAGPU_PK_DEBRIS;

/* ---- THE EFFECTS MODELS -------------------------------------------------
   Every 3DO model an effect draws -- a weapon's body and its thrust flame
   (0x46BAE0 from 0x49BE60), an explosion's body (0x46BAE0 from 0x420B00), a
   debris piece (0x4211D0 from 0x421550) -- as the engine is about to draw it:
   its vertices already rotated by the engine's own 0x4B6CC0 and offset by
   the effect's 16.16 position, and its faces with every frame already
   resolved by the draw's own rule. What is left to the consumer is the
   projection, which needs the eye it draws with, and the two rasterisers;
   tagpu_fxmodel.c has both.

   AN EXPLOSION'S BODY IS WHY THIS IS DATA RATHER THAN AN ADDRESS. It is not
   a template: it is a piece-explosion record out of a pool -- stock's 300 at
   main+0x1AB9F, 0x34 bytes each, laid out by 0x420620 at the level load;
   tagpu_patches.c's limits block gives both first-free scans (0x420920 and
   the inline one at 0x4217DE) a larger pool of its own -- which 0x421700
   takes and fills per explosion from one face of the dying unit's piece,
   and which the explosion's tick frees by writing 0xFF over its first byte
   (0x4210A3).
   Node-shaped, REWRITTEN per explosion, and with face indices that point
   into a table in the executable's .data (0x502BF8). DISASSEMBLED. Only the
   game thread can say what one holds at the instant the engine draws it.

   THE TABLES ARE INDEXED, NOT CHAINED, and the acquire checks every index
   in them (tagpu_packet.c `frame_valid`): a model names its first vertex and
   its shape, a shape its first face and its vertex count, a face its first
   index, and every index is below its shape's vertex count. A consumer
   follows them without a check of its own. */

/* 12 B: one vertex as the engine projects it -- the three sums its
   projection shifts, rotated x + X, rotated y + altitude and Y - rotated z,
   all 16.16 */
typedef struct TAGPU_PK_FXVERT {
    int32_t  x, alt, y;
} TAGPU_PK_FXVERT;

/* 12 B: one face of a shape, in the engine's draw order */
typedef struct TAGPU_PK_FXFACE {
    uint32_t frame;          /* the GAF frame a textured quad draws, resolved
                                by the draw's own rule; 0 for a flat face     */
    uint32_t idx;            /* its first vertex index in the index table     */
    uint8_t  n;              /* vertex count: 4 textured, 3..32 flat          */
    uint8_t  flat;           /* 1 = filled with `colour` (0x4C0330)           */
    uint8_t  colour;         /* the colour word's low byte: a palette index   */
    uint8_t  pad;
} TAGPU_PK_FXFACE;

/* 8 B: a node's faces, shared by every model of the gather that draws the
   same node with the same frames */
typedef struct TAGPU_PK_FXSHAPE {
    uint32_t face;           /* its first face in the face table              */
    uint16_t nface;
    uint16_t nvert;          /* the node's vertex count: every index is below */
} TAGPU_PK_FXSHAPE;

/* 8 B: one posed model */
typedef struct TAGPU_PK_FXMODEL {
    uint32_t vert;           /* its first vertex; the shape says how many     */
    uint32_t shape;
} TAGPU_PK_FXMODEL;

/* THE BOUNDS a node is copied under: sanity filters on counts read out of the
   engine, and what the copy and the consumer's loops are sized for. They are
   above the engine's own capacities, which neither draw checks (DISASSEMBLED):

     0x46BAE0 rotates into "TEMP XFORM PTS" (0x960 bytes, 200 vertices at 12,
       main+0x14383), projects into "TEMP PROJECTED PTS" (0x640, 200 at 8,
       +0x14387) and gathers a face into "ASSEM PTS" (0xA0, 20 points at 8,
       +0x1438B) -- three heap blocks 0x491908..0x49195C allocates at the
       level load;
     0x4211D0 gathers a face at esp+0x20..0xE8 (25 points) and projects the
       node from esp+0xE8 to the top of its 0x3F58-byte frame (2000 vertices,
       the next one over its return address).

   Past those the engine writes over the neighbouring heap or its own stack
   and draws whatever that leaves, which nothing can reproduce; no stock model
   reaches them. A node or face inside the bounds below is carried as the
   engine's arithmetic describes it, uncorrupted, and one past them is a model
   this packet does not carry (the record is taken back whole). 32 is the
   unit bake's own face ceiling (tagpu_posebake.c `pb_walk`). */
#define TAGPU_PK_FXMAXNV    2048u    /* vertices of one node                  */
#define TAGPU_PK_FXMAXNF    512u     /* faces of one node                     */
#define TAGPU_PK_FXMAXFV    32u      /* vertices of one face                  */

/* THE LONGEST TABLE A PACKET CARRIES, in rows. The acquire refuses a packet
   with any table longer (tagpu_packet.c `table_ok`: a count is a loop bound),
   and a refused packet costs the frame everything, so every table the
   publisher grows from engine counts stops here instead: what does not fit is
   dropped by the publisher, and the packet stays acceptable. */
#define TAGPU_PK_TABLE_MAX  0x100000u
/* THE ADDRESS SPACE OF ONE FRAME SLOT (tagpu_packet.c says what it is sized
   for); no fill can land more bytes than this, so it bounds the effects
   models' five tables together as well. Its front holds the fog source at its
   worst case, a 2048 x 2048-cell map's 1 MiB; Seven Islands uses 100 KB of it. */
#define TAGPU_PK_RESERVE    (21u << 20)
/* every model the records can name: a projectile's body and its flame, a
   debris piece, an explosion's body */
#define TAGPU_PK_MAX_FXMODEL (2u * (unsigned)TAGPU_LIM_PROJ + (unsigned)TAGPU_LIM_PSYS + \
                              (unsigned)TAGPU_LIM_EXPL)

#define TAGPU_PK_FXWANT_FX   0x1u    /* projectiles, explosions, debris        */
#define TAGPU_PK_FXWANT_SFX  0x2u    /* the particle events                    */

/* the engine's particle layers, the draw depth an event names */
#define TAGPU_PK_NLAYER     10u

/* the engine's own array sizes, so a table holds every record the engine can */
#define TAGPU_PK_MAX_PROJ    ((unsigned)TAGPU_LIM_PROJ)
#define TAGPU_PK_MAX_EXPL    ((unsigned)TAGPU_LIM_EXPL)
#define TAGPU_PK_MAX_DEBRIS  ((unsigned)TAGPU_LIM_PSYS)
/* The events a packet carries, in view: two layers' caps of them. The publisher's list holds
   six (tagpu_patches.c, PEVT_CAP), but a packet takes only the events whose particles can reach
   the view, and keeps the newest with TAGPU_PK_TRUNC_PEVT past this. */
#define TAGPU_PK_MAX_PEVT    (2u * ((unsigned)TAGPU_LIM_SFX + 1u))

/* The engine's LHT "lighten" table, TAProgram+0xC8: 32 rows of 256 bytes, the
   explosion flash's colour ramp. Copied whole, like the shade table. */
#define TAGPU_PK_LHT_ROWS    32u
#define TAGPU_PK_LHT_BYTES   (TAGPU_PK_LHT_ROWS * 256u)

/* The engine's ALP blend table, TAProgram+0xC0: 256 rows of 256, `0x4B8500`'s
   dst = T[src << 8 | dst] for the translucent sprites. Copied whole. */
#define TAGPU_PK_ALP_BYTES   65536u

/* ---- THE FOG SOURCE -----------------------------------------------------
   The fog of war as the bits the engine's builder 0x4843C0 tests per map cell,
   for the WHOLE map: two bits a 32-px LOS cell, sixteen cells a word, `stride =
   (w + 15) / 16` words a row (inc/tagpu_fogsrc.h, THE FORMAT). Packed on the game
   thread inside the draw by tagpu_fogwide.c and copied in after it, so there is
   one buffer, no lock and nothing to retire; every reader expands it as the
   builder would (tagpu_fogsrc.h, THE EXPANSION).

   THE BOUND IS THE ACQUIRE'S. `1 <= w, h <= TAGPU_FOG_MAXDIM`, `stride == (w +
   15) / 16`, the offset 4-aligned and `off + stride * h * 4` inside the record
   (tagpu_packet.c): every word `tagpu_fog_cell` can read, `stride * h` of them,
   is inside the bytes the consumer was handed. `fogsrc_serial` moves whenever the
   bits do, so a consumer that keeps a copy re-copies only then. */
/* THE TABLES' REACH. The world rect the publisher built the anchor table and
   the models' cull over, `[reach_lo, reach_hi]` per axis (x, then projected y):
   the window tagpu_zoom_pub_window publishes about the packet's eye -- the
   gather slab at `reach_level` grown by the lead. The render thread draws at
   no level below `reach_level` (tagpu_zoom.c, "the reach ladder"), and its
   reach bound holds the eye it draws from until its gather slab lies inside
   the rect, so no frame gathers past what the packet carries. */
/* ---- THE UI LAYER'S RENDER HALF -----------------------------------------
   The four engine reads tagpu_gui_surf.c's render half needs, every
   present: the cursor's sprite record through the graphics globals, the
   minimap's box, its three 8bpp surfaces and the view box drawn over them. The
   UI layer's op QUEUE is untouched and stays a queue — it carries an op stream
   into retained twins and a latest-wins snapshot cannot do that (the plan's
   §9). What crosses here is the per-frame STATE the render half reads beside it.

   THE CURSOR'S SPRITE IS A KEY, not a copy. `cur_rec` is the record at
   `graphics+0x1B2`, which IS a GAF frame header — size, hotspot, colour key and
   a pixel pointer — and it comes out of the cursor TABLE, a session asset
   loaded once and never rewritten (tagpu_gaf.c's class). Only tagpu_gaf.c
   dereferences it, which is where that argument lives.

   THE MINIMAP SURFACES ARE A COPY, and they are gated. The engine repaints the
   three at every draw; the publisher interleaves them and the packet carries
   the result — but only while the consumer asks for it (tagpu_gui_want_minimap),
   because at k = 1 the sharp minimap is deliberately the engine's own and the
   whole copy would be paid for nothing.

   THE PICTURE ARRIVES IN THE LEVEL'S FIRST IN-PLAY PACKET and in no other, so
   the consumer keeps its own copy keyed on the level generation. */
#define TAGPU_PK_MM_DIMCAP  512    /* A SANITY CEILING OF OURS on a minimap
                                      surface's dimension, and on the picture's.
                                      It is NOT an engine bound — the engine
                                      bounds only the BOX it fits the picture
                                      into (0x7E), and the surfaces' own
                                      dimensions are not bounded anywhere we
                                      have found. What actually bounds a consumer
                                      is `len == w * h * 3` (and `w * h` for the
                                      picture), checked once at acquire; this
                                      only keeps the product inside 32 bits and
                                      the scratch inside its array. The picture
                                      is a GAF frame, so TAGPU_GAF_DECMAX (640)
                                      is its own decoder's ceiling as well      */

/* truncation bits, one per table (TAGPU_PK_TRUNC_FONT/STRESS are above) */
#define TAGPU_PK_TRUNC_UNITS   0x4u
#define TAGPU_PK_TRUNC_PIECES  0x8u
#define TAGPU_PK_TRUNC_WRECKS  0x10u
#define TAGPU_PK_TRUNC_ANCHORS 0x20u
#define TAGPU_PK_TRUNC_SHD     0x40u
#define TAGPU_PK_TRUNC_PROJ    0x80u
#define TAGPU_PK_TRUNC_EXPL    0x100u
#define TAGPU_PK_TRUNC_DEBRIS  0x200u
#define TAGPU_PK_TRUNC_ALP     0x400u
#define TAGPU_PK_TRUNC_LHT     0x800u
#define TAGPU_PK_TRUNC_FOGSRC  0x1000u
#define TAGPU_PK_TRUNC_PEVT    0x2000u    /* the particle events, or the wind rows they reach: the oldest left out */
#define TAGPU_PK_TRUNC_PLACE   0x4000u    /* the placement's sites did not fit:
                                             they still replace the square   */
#define TAGPU_PK_TRUNC_MM      0x8000u
#define TAGPU_PK_TRUNC_MMPIC   0x10000u
#define TAGPU_PK_TRUNC_BUILDS  0x20000u
#define TAGPU_PK_TRUNC_FXMODEL 0x40000u   /* the five model tables, together  */
#define TAGPU_PK_TRUNC_MAPFEAT 0x80000u   /* did not fit this packet, OR the
                                            level's snapshot hit its own cap */
#define TAGPU_PK_TRUNC_GHOSTMASK 0x100000u /* did not fit, OR more masked types
                                             than the table's cap          */
#define TAGPU_PK_TRUNC_OVERLAY 0x200000u  /* the replay's overlay items did not
                                             fit this packet                */

#define TAGPU_PK_TRUNC_ANIM    (1u << 22) /* the animated-face table did not
                                             fit, or the engine's list was past
                                             its cap: every animated face shows
                                             frame 0 this frame              */
#define TAGPU_PK_TRUNC_HUD     0x800000u  /* the replay HUD's record          */
#define TAGPU_PK_TRUNC_WIKI    0x1000000u /* the in-game wiki's record        */
#define TAGPU_PK_TRUNC_SWEEP   0x2000000u /* the sweep's items did not fit this
                                             packet, or were more than its cap */
#define TAGPU_PK_TRUNC_UTYPE   0x4000000u /* the unit-type table did not fit:
                                             no icons this frame              */
#define TAGPU_PK_TRUNC_FORM    0x8000000u /* the formation's dots did not fit
                                             this packet, or were more than its
                                             cap                             */
#define TAGPU_PK_TRUNC_RING    0x10000000u /* the range rings did not fit this
                                              packet, or were more than its
                                              cap                            */
#define TAGPU_PK_TRUNC_IMPAI   0x20000000u /* ImpAI's overlay items did not
                                              fit this packet, or were more
                                              than its cap                   */
#define TAGPU_PK_TRUNC_BOARD   0x40000000u /* the drawing board's tables did not
                                              fit this packet                */

/* ---- THE REPLAY HUD (tagpu_hudstate.c) ----------------------------------
   What the replay HUD draws, in a level that plays a recording: the clock,
   each recorded player's image as the playback holds it, the timeline's
   markers, and the HUD's own state -- the pointer, the button held, the
   folds, the scroll, the switches and the toast -- which its input keeps on
   the game thread (tagpu_hudinput.c). The game thread takes it through the
   replay's own calls (inc/tagpu_replay.h) and the markers' walker
   (tagpu_hudmarks.h), so the fill names no engine address. One record, in the
   area `hud_off`/`hud_len`, whose length is exactly sizeof(TAGPU_PK_HUD); no
   area when no recording plays. */
#define TAGPU_PK_HUD_SEATS  10u     /* REC_PLAYERS: the recorder's seats       */
#define TAGPU_PK_HUD_MARKS  320u    /* the walker's 256 markers + 64 bookmarks */
#define TAGPU_PK_HUD_KEY    24u     /* a control's key, HUD_KEYLEN             */
#define TAGPU_PK_HUD_TOAST  64u     /* HUD_TOASTLEN                            */
#define TAGPU_PK_HUD_POINTS 512u    /* a stats series' samples, HUD_MAXPT      */
#define TAGPU_PK_HUD_MEASURE 12u    /* a measure's key, HUD_MEASURE            */
enum { TAGPU_PK_MK_DEATH, TAGPU_PK_MK_DEFEAT, TAGPU_PK_MK_BOOKMARK };
typedef struct TAGPU_PK_HUDSEAT {
    char     name[32];          /* the recording header's, NUL-terminated       */
    float    m, mmax, mi, mo;   /* metal: stored, storage, income, spending      */
    float    e, emax, ei, eo;   /* energy, the same                              */
    uint32_t units;             /* units alive (+0x144)                          */
    uint16_t allies;            /* bit j: this player's alliance row (+0x108)
                                   marks recorded seat j                         */
    uint8_t  seat;              /* the recorded seat, < TAGPU_PK_HUD_SEATS       */
    uint8_t  pal;               /* the player's colour as a palette index: the
                                   middle pixel of its logo frame
                                   (tagpu_replay_players)                        */
    uint8_t  lost;              /* the commander has died at least once          */
    uint8_t  pov;               /* the seat's camera was recorded: Jump, Follow  */
    uint8_t  pad[2];
} TAGPU_PK_HUDSEAT;
typedef struct TAGPU_PK_HUDMARK {
    uint32_t t;                 /* GameTime                                      */
    uint8_t  kind;              /* TAGPU_PK_MK_*                                 */
    uint8_t  seat;              /* a recorded seat; 0xFF for a bookmark          */
    uint8_t  pad[2];
} TAGPU_PK_HUDMARK;
/* THE FORKS of the playing's file (inc/tagpu_replay.h, THE TIMELINES), the live
   ones by branch point, oldest first, as the mockup lists them (index.html,
   `forkList`) */
#define TAGPU_PK_HUD_FORKS 3u       /* REC_FORK_LIMIT: the live forks a file keeps */
/* ARMED: its Delete has had the first of its two clicks (tagpu_hudinput.c), a flag
   so the arm follows its fork when the list reorders */
enum { TAGPU_PK_FORK_WATCHED = 1, TAGPU_PK_FORK_CHAIN = 2, TAGPU_PK_FORK_ARMED = 4 };
typedef struct TAGPU_PK_HUDFORK {
    uint32_t id;
    uint32_t from, end;         /* its fork_at and its last GameTime             */
    uint32_t parent;            /* its parent's id                               */
    uint8_t  seat;              /* the seat it was played as (RT_OPTIONS
                                   controlled)                                   */
    uint8_t  flags;             /* TAGPU_PK_FORK_*: the one watched; a segment of
                                   the chain that plays; its Delete armed        */
    uint8_t  pad[2];
} TAGPU_PK_HUDFORK;
/* What the HUD shows: the replay's controls, a live recorded skirmish's
   rewind, or a network game's allies (tagpu_hudstate_mode). ALLIES carries
   `now`, `scale`, `held`, `toast`, the give panel and the allies as `seat`,
   each `seat` its player record's index and `lost` the ally out of the game
   (tagpu_share_allies), and the allies' rates; nothing else */
enum { TAGPU_PK_HUD_REPLAY = 1, TAGPU_PK_HUD_LIVE = 2, TAGPU_PK_HUD_ALLIES = 3 };
typedef struct TAGPU_PK_HUD {
    uint32_t now;               /* GameTime, which runs on past the recording    */
    uint32_t first, last;       /* the chain that plays: its root's first
                                   GameTime and its last timeline's last; in
                                   LIVE mode the rewind's span                   */
    uint16_t speed;             /* the replay's speed ceiling, 10 = 1x           */
    uint8_t  paused;
    uint8_t  nseat;             /* <= TAGPU_PK_HUD_SEATS                         */
    uint16_t nmark;             /* <= TAGPU_PK_HUD_MARKS                         */
    uint16_t scale;             /* the replay HUD's own scale, percent: 75, 100,
                                   125 or 150 (its scale button)                 */
    int16_t  px, py;            /* the pointer in the window's client pixels;
                                   px < 0: not known (mouse_last_client)         */
    uint16_t folded;            /* bit t: the t-th team, in the render thread's
                                   grouping of `seat`, is folded                 */
    uint8_t  toggles;           /* HUD_TOG_*: the overlay switches that are on   */
    uint8_t  scroll;            /* the column's first item, as asked             */
    int8_t   sight, follow;     /* the recorded seat Sight and Follow show; -1
                                   the full map, the free camera                 */
    uint8_t  stat_open;         /* the stats window is open                      */
    uint8_t  stat_team;         /* its split asks for the teams                  */
    char     stat_measure[TAGPU_PK_HUD_MEASURE];  /* its measure's key           */
    float    stat_x, stat_y;    /* its top left as asked, in HUD units           */
    char     held[TAGPU_PK_HUD_KEY];     /* the control held down; "" none       */
    char     toast[TAGPU_PK_HUD_TOAST];  /* UTF-8; "" none                       */
    TAGPU_PK_HUDSEAT seat[TAGPU_PK_HUD_SEATS];
    TAGPU_PK_HUDMARK mark[TAGPU_PK_HUD_MARKS];
    /* THE FORKS AND THE TAKEOVER (tagpu_hudstate.c, tagpu_hudinput.c) */
    uint32_t axis_last;         /* the track's end: the longest live chain's last
                                   while the lanes are open or a fork is watched,
                                   else the original's                           */
    uint32_t orig_last;         /* the original's last GameTime: the groove past
                                   it is shaded                                  */
    uint32_t fill_to;           /* where the watched chain leaves the original;
                                   orig_last when the original is watched        */
    uint32_t pick_R;            /* the picker's start: where the takeover begins */
    uint32_t pick_evict;        /* the fork the takeover would delete;
                                   UINT32_MAX none                               */
    uint8_t  pick;              /* 0 closed, 1 asked (the button down), 2 open   */
    uint8_t  lanes;             /* the Forks bay is open                         */
    uint8_t  nfork;             /* <= TAGPU_PK_HUD_FORKS                         */
    uint8_t  fork_max;          /* REC_FORK_LIMIT                                */
    TAGPU_PK_HUDFORK fork[TAGPU_PK_HUD_FORKS];
    /* THE LIVE REWIND (tagpu_hudstate.c, tagpu_hudinput.c) */
    uint8_t  mode;              /* TAGPU_PK_HUD_*: a replay plays, a live
                                   recorded skirmish, or a network game with
                                   allies                                        */
    uint8_t  rw_state;          /* TAGPU_REPLAY_RWS_*                            */
    uint8_t  rw_arm;            /* Play from here: 0, 1 snapping back to rw_R,
                                   2 armed                                       */
    uint8_t  pad4;
    uint32_t rw_G;              /* the GameTime the rewind opened at: now, the
                                   strip's end                                   */
    uint32_t rw_R;              /* where Play from here starts                   */
    uint32_t rw_evict;          /* the fork Play from here would delete;
                                   UINT32_MAX none                               */
    /* THE ALLIES' GIVE PANEL (tagpu_hudinput.c), ALLIES mode */
    int8_t   give;              /* the record index of the ally it is open on;
                                   -1 closed                                     */
    uint8_t  rewind;            /* ALLIES: the live rewind's button is offered     */
    uint8_t  pad5[2];
    float    give_amt[2];       /* metal, energy asked                           */
    float    give_max[2];       /* what the player can give: the sliders' ends   */
    /* THE ALLIES' RATES, ALLIES mode: bit i set when seat[i]'s stored values,
       storages and rates are the contribution channel's; their share levels,
       metal and energy, -1 when none is drawn: not sharing, no channel, or a
       level outside 0..storage (tagpu_share_allies) */
    uint16_t ally_rates;
    /* THE ALLIES' BOARD CONTROLS, ALLIES mode (tagpu_board_ally): bit i set when
       seat[i] is muted on this player's board, when its last marker is still on
       the board; its activity, TAGPU_PK_BDACT_* (any other value is none) */
    uint16_t ally_mute;
    float    ally_share[TAGPU_PK_HUD_SEATS][2];
    uint16_t ally_last;
    uint8_t  ally_act[TAGPU_PK_HUD_SEATS];
} TAGPU_PK_HUD;
enum { TAGPU_PK_BDACT_NONE, TAGPU_PK_BDACT_DRAW, TAGPU_PK_BDACT_ERASE };

/* The stats window's samples, while it is open: the chosen measure's, one row
   per seat in TAGPU_PK_HUD `seat` order, sample k at GameTime base + k * period
   (tagpu_hudmarks.h). One record in `hstat_off`/`hstat_len`, whose length is
   exactly sizeof(TAGPU_PK_HUDSTAT); no area when the window is closed. */
typedef struct TAGPU_PK_HUDSTAT {
    uint32_t period, base;
    uint16_t npt;               /* <= TAGPU_PK_HUD_POINTS                        */
    uint8_t  pad[2];
    float    v[TAGPU_PK_HUD_SEATS][TAGPU_PK_HUD_POINTS];
} TAGPU_PK_HUDSTAT;

#define TAGPU_PK_SHD_ROWS   32u      /* the engine's PALETTE.SHD shade table:  */
#define TAGPU_PK_SHD_BYTES  (TAGPU_PK_SHD_ROWS * 256u)   /* 32 x 256 bytes     */

/* The piece-count bound, the same number tagpu_model3do.h's TAGPU_PBMAXPIECE
   states as a fact about a model (the largest stock model has 36 pieces).
   Spelled again here so the packet's own bounds check needs no model header;
   tagpu_packet_pub.c compiles a static assertion that the two agree. */
#define TAGPU_PK_MAXPIECE   256u

/* THE DESIGN POINT: ten players of 1500 units each. The engine's unit array
   has 10 x MaxUnits + 1 slots (the u16 at main+0x14351), and tagpu_limits.h
   raises MaxUnits' ceiling to 1500 (stock clamps it to 500 at 0x491658), so
   15 001. Every cap in the exchange and in the passes it feeds that scales
   with the unit count is asserted against this where it is declared, so a cap
   below it fails the build rather than a large game; tagpu_packet_pub.c
   asserts that the installed limit fits it. Every engine write of the array's
   count is clamped to that limit, the host's in a network game included
   (tagpu_patches.c); should a slot count still exceed it, the tables below
   truncate and say so, they never overrun. */
#define TAGPU_PK_DESIGN_SLOTS (10u * 1500u + 1u)

/* The units table's own ceiling: the design point rounded up to a power of
   two. A slot count past it truncates the table (and says so, through
   TAGPU_PK_TRUNC_UNITS) rather than walking off the publisher's scratch. */
#define TAGPU_PK_MAX_UNITS    16384u
/* Every record the wreck pool holds, so the wreck table cannot truncate: a wreck
   in the table is a cell's record, and one record belongs to one cell. */
#define TAGPU_PK_MAX_WRECKS   ((unsigned)TAGPU_LIM_WRECKS)
#define TAGPU_PK_MAX_ANCHORS  65536u
#define TAGPU_PK_MAX_BUILDS   6144u    /* the order snapshot's own arena cap:
                                          one record per queued marker, and a
                                          build is a subset of those             */
#define TAGPU_PK_MAX_GHOSTMASK 1024u   /* distinct masked types in one frame's
                                          ghosts; a ghost past it shows every
                                          piece, and the truncation bit says so  */
/* The map's own features: the anchor table's cap, and 512 KB of scratch on
   each side. A ceiling, not a census -- a map past it is mirrored with its
   first 65 536 in row order, and TAGPU_PK_TRUNC_MAPFEAT says so. */
#define TAGPU_PK_MAX_MAPFEAT  TAGPU_PK_MAX_ANCHORS

#define TAGPU_PK_PLAYERS 10     /* the engine's player records */

/* 16 B, at most TAGPU_PK_MAX_JOBS: a reclaim or a resurrection the controlled player's constructors
   have in hand, and the game ticks until it is done by the engine's own count (tagpu_sweep.c,
   tagpu_sweep_jobs). A feature's readout stands over the rect its bracket frames (`box_item`): x the
   rect's middle and z its top edge, world px on the projected plane the marker pass draws on. A
   unit's stands over the unit, named by its slot. */
typedef struct TAGPU_PK_JOB {
    int32_t  x, z;
    uint32_t ticks;
    uint16_t slot;              /* the unit reclaimed; 0 for a feature          */
    uint16_t pad;
} TAGPU_PK_JOB;
#define TAGPU_PK_MAX_JOBS 32

/* 8 B, at most TAGPU_PK_MAX_TOLD, in slot order: a remote player's unit under construction, and the
   fraction of its build remaining as its owner's peer last published it (the recorder's
   contribution channel, tagpu_rec_mp_built), where the unit record's `nano` is the engine's copy,
   whole once a round of the owner's block. A value: the reader does arithmetic on it. */
typedef struct TAGPU_PK_TOLD {
    uint16_t slot;
    uint16_t pad;
    float    nano;
} TAGPU_PK_TOLD;
#define TAGPU_PK_MAX_TOLD 256

/* THE PRIMITIVE'S PREFIX AND SUFFIX. Every record the exchange carries — the
   frame packet below and the command record after it — starts with these
   three dwords and ends with `crc, tail_seq`; tagpu_packet.c stores the head
   before the fill and the tail after it, and validates every record against
   the slot's committed size, whatever the record's own layout is. */
typedef struct TAGPU_PACKET {
    uint32_t head_seq;          /* the publish counter, stored BEFORE the fill;
                                   0 = this slot never held a packet            */
    uint32_t cap_bytes;         /* this slot's committed capacity; a canary sits
                                   at exactly this offset                       */
    uint32_t used_bytes;        /* header + areas, 4-aligned, <= cap_bytes      */
    uint32_t in_game;           /* 1 = an in-play frame; 0 = published by the
                                   level teardown: draw no world                */
    uint32_t tick;              /* the sim tick (GameTime)                      */
    uint32_t tick_start_lo;     /* QueryPerformanceCounter when the publisher   */
    uint32_t tick_start_hi;     /* first saw this tick (the lerp's clock, L3)   */
    uint32_t level_gen;         /* tagpu_reclaim's level generation: caches key
                                   on it, and `prev` is withheld across it      */
    uint32_t cmd_ack_seq;       /* the last command record applied before this
                                   draw (its cmd_seq); 0 = none yet             */
    int32_t  cmd_ack_dx;        /* the cursor anchor's CUMULATIVE eye delta the */
    int32_t  cmd_ack_dy;        /* game thread had applied by this draw: the
                                   render thread's own cumulative minus these
                                   is what it draws ahead of `eye` (prediction) */
    uint32_t gui_flips;         /* the UI layer's count of engine flips, so the
                                   twin-to-packet skew can be counted           */
    uint32_t draw_seq;          /* the observer's in-play draw count            */
    int32_t  eye[2];            /* the camera's eye, world px, as this frame
                                   was drawn with it                            */
    int32_t  scroll_to[2];      /* where the camera is heading                  */
    int32_t  vp[4];             /* the TRUE 1x viewport: L, T, W, H (never the
                                   widened rect)                                */
    int32_t  vp_addr[4];        /* the rect the engine can NAME right now, as
                                   its field holds it: L, T, R, B inclusive —
                                   the true rect, or the widened one at zoom<1 */
    int32_t  screen[2];         /* screen W, H                                  */
    int32_t  map_pxw, map_pxh;  /* the scroll extent: map px less 32 and 128    */
    int32_t  map_w16, map_h16;  /* the map in 16-px cells                       */
    int32_t  view_cells[2];     /* the view in map cells (the minimap box)      */
    uint32_t udef_count;        /* UNITINFOCount: the bound on every model id   */
    uint32_t unit_slots;        /* the unit array's slot count, 10 x MaxUnits+1 */
    uint16_t los_type;          /* bit1 true LOS, bit3 the screen fog grid is current */
    uint16_t gfx_opt;           /* bit2 Shadow, bit3 TShadow                    */
    uint16_t ui_gates;          /* bit2 SelBoxes                                */
    uint16_t load_flags;        /* the loader's flag word (bit0 started, bit1
                                   done, bit2/3 the handshake): for the level log */
    uint16_t allies;            /* bit p: the local player's own alliance row
                                   (+0x108) marks player p, p in 0..9           */
    uint16_t sim_here;          /* bit p: player p's units are exact here every
                                   tick: a local human's or AI's, and in a replay
                                   a seat that was one where it was recorded    */
    /* THE COPY OF A REMOTE PLAYER'S UNIT IS WHOLE ONCE A ROUND OF ITS BLOCK: the
       owner's stream carries the full state of slot `GameTime % block_slots`
       (engine/network.md, *The round robin's carrier*), so the copy in slot s holds
       its owner's state as of the last such GameTime below stream_time (0 for a
       seat a recording drives, whose +0x18 is the replay's pacing stamp). The three
       are DATA: the reader does arithmetic on them and indexes nothing. */
    uint16_t block_slots;       /* MaxUnits: the slots of each player's block   */
    uint16_t block_first[TAGPU_PK_PLAYERS];  /* player p's +0x6F: its block's
                                   first slot, in the units' `id`               */
    uint16_t n_jobs;            /* jobs[0 .. n_jobs)                            */
    TAGPU_PK_JOB jobs[TAGPU_PK_MAX_JOBS];
    /* A REMOTE PLAYER WHOSE PEER PUBLISHES ITS UNITS HERE EVERY TICK has its builds in `told`, and
       its own tick of the newest it published in told_time: the clock those fractions are of. */
    uint16_t told_owners;       /* bit p: player p's builds are in `told`       */
    uint16_t n_told;            /* told[0 .. n_told)                            */
    uint32_t told_time[TAGPU_PK_PLAYERS];
    TAGPU_PK_TOLD told[TAGPU_PK_MAX_TOLD];
    uint32_t stream_time[TAGPU_PK_PLAYERS];  /* player p's +0x18: the GameTime of
                                   its last unit-stream message, the owner's own
                                   clock: sent for a local player, taken in for
                                   a remote one                                 */
    uint8_t  local_player;      /* the id the marker block compares owners to   */
    uint8_t  watched;           /* the order-marker driver's player             */
    uint8_t  sea_level;
    uint8_t  paused;            /* bit 0 of the engine's pause byte             */
    int32_t  game_speed;        /* the LIVE speed: ticks/s = 3 x this           */
    int32_t  text_fg;           /* the marker block's text colour, a palette
                                   index; -1 = never seen                       */
    float    zoom_applied;      /* the level the game thread applied before this
                                   draw (1.0 = none): a diagnostic, not a source */
    uint32_t cmd_epoch;         /* the command apply's epoch: bumped at every
                                   level end, with the applied cumulative delta
                                   reset to zero. A record from an older epoch
                                   carries no delta; the render thread resets
                                   its own sum when it sees a new one, so a
                                   notch in a level's last frames can never be
                                   applied to the next level's camera         */
    uint32_t cam_centre;        /* 1 = the apply held the camera to the centre
                                   range for this draw (its ground is ours);
                                   0 = the engine's own [0, extent - W]. The
                                   render thread's anchor and prediction clamp
                                   with the same range from this              */
    uint32_t follow_epoch;      /* the replay's Follow or Jump the apply wrote
                                   the camera for before this draw (its epoch,
                                   unique in the process); 0 = none           */
    uint32_t follow_level;      /* ... and the level it fits, x 65536: the
                                   render thread pins the wheel to it while
                                   the epoch is in force (tagpu_zoom.c, "the
                                   follow lever")                             */
    uint32_t follow_last;       /* the Follow or Jump whose reach cap is in
                                   force, ended or not ("the reach
                                   ladder"); 0 = no cap in force               */
    uint32_t pal_ok;            /* 1 = pal[] and gamma below were copied        */
    float    gamma;             /* the engine's gamma factor, bounded 0.05..8.0 */
    uint8_t  pal[1024];         /* the engine's own palette table, 256 x RGBA,
                                   NOT what the screen shows (tagpu_pal.h)     */
    uint32_t font_gen;          /* bumped when the glyph copy below changed;
                                   0 = no font yet                              */
    uint8_t  font_rows;         /* the font's header, as the blitter reads it   */
    int8_t   font_yoff;
    uint8_t  font_first;
    uint8_t  font_pad;
    TAGPU_PK_GLYPH font_glyph[TAGPU_PK_NGLYPH];   /* index = code - 0x20     */
    uint32_t font_off;          /* the font area: [font_off, font_off+font_len) */
    uint32_t font_len;          /* inside the slot; 0 = no font in this packet  */
    uint32_t stress_off;        /* the stress lever's dummy table (grows the   */
    uint32_t stress_len;        /* slot on purpose); 0 otherwise                */

    /* ---- the world tables and what reads them ---- */
    uint32_t n_units,   off_units;    /* PK_UNIT,   live units in slot order    */
    uint32_t n_pieces,  off_pieces;   /* PK_PIECE,  the arena the runs index    */
    uint32_t n_wrecks,  off_wrecks;   /* PK_WRECK                               */
    uint32_t n_anchors, off_anchors;  /* PK_ANCHOR, row-major over the rect     */
    int32_t  anch_c0, anch_r0;        /* the anchor rect, in 16-px cells, already */
    int32_t  anch_cols, anch_rows;    /* clamped to the map: the WIDEST zoom rect
                                         plus a margin, so a consumer at any zoom
                                         asks for a sub-rect of it               */
    uint32_t unit_dup;                /* live units sharing a stable id in THIS
                                         packet: the collision oracle, and a gate */
    uint32_t utype_off, utype_n;      /* PK_UTYPE, one per UnitDef row; 0 = no
                                         icons this frame                        */
    uint32_t anim_off, anim_n;        /* PK_ANIM, sorted by state; 0 = every
                                         animated face shows frame 0             */
    /* THE PER-MAP ARRAY BASES ARE NOT HERE, AND THAT IS DELIBERATE. FeatureDef
       `main+0x1426F`, the wreck records `+0x1420B` and `MODEL_PTRS` `+0x14377`
       are POINTERS the level teardown frees AND THEN NULLS — `0x4221F8` then
       `0x422214`, `0x42227D` then `0x42228B`, `0x42DCCB` then `0x42DCD8`, all
       inside the cascade `0x491B60`. That null is the only invalidation the
       fenced passes have, and a copy in a packet that outlives the
       frame it was made in reads past it: with `tagpu_reclaim` unarmed —
       which is a supported configuration, the publisher has a second level-end
       provider for exactly that case — the render thread would walk a freed
       FeatureDef or a freed model template for the whole cascade. So those
       three stay a LIVE read in the `fenced` files that index them, where the
       engine's own null still refuses them. The packet carries values, and a
       pointer whose lifetime it cannot state is not one. */
    /* NumFeatureDefs at publish time. It is the bound on a def row only
       TOGETHER with the live count: `main+0x1426F`'s array is grown one record
       at a time and `main+0x14253` is incremented LAST (0x422543 reallocs,
       0x422558 stores the base, 0x422DAC counts), so the live count never
       over-describes the live base — where this one belongs to the packet's
       level and would over-describe the next map's smaller array. Consumers
       take the smaller of the two. */
    int32_t  feat_defcount;
    int32_t  sweep_cols, sweep_rows;  /* the engine's own feature sweep rect size */
    int32_t  mouse[2];                /* the dispatched mouse point, screen px    */
    int32_t  build_rect[6];           /* the build cursor's two corners as
                                         x, altitude, z (0x2C92..0x2CA6)          */
    /* main+0xDCB, the whole 256-byte LUT the engine rebuilds from `guipal` at
       startup (0x4AC7D0 writes exactly 0x100 bytes). All of it: a weapon's
       colour NUMBER indexes this table and nothing bounds it below 256. */
    uint8_t  gui_col[256];
    uint8_t  cursor_mode;             /* 0x2CC3: 0x0E = build placement           */
    uint8_t  region_flags;            /* 0x2CC6: bit3 band box, bit6 site OK      */
    uint16_t build_unit_id;           /* 0x2CC4: what the build cursor is placing,
                                         a UnitDef index; 0 = none. VERIFIED
                                         2026-09-12 (tagpu_engine.h): 78 =
                                         ARMMEX after a build-menu click       */
    uint8_t  game_opt;                /* 0x37F06 low byte: bit0 damagebars,
                                         bit2 Shadow, bit3 TShadow, bit4 FShadow  */
    uint8_t  resource_queued;         /* TAGPU_RESOURCE_QUEUED / TAGPU_RESOURCE_CANCEL */
    uint8_t  site_moves;              /* the build cursor's site was accepted over units
                                         the builder's arrival moves off it
                                         (tagpu_scatter.h): the square is yellow      */
    uint16_t hovered_id;              /* 0x2CBA: the unit under the pointer, its
                                         +0xA8 as the hover query answered it; 0 =
                                         none. The radar dot it names is drawn
                                         with radlogohigh, as the minimap's is   */
    uint32_t shd_off, shd_len;        /* the engine's 32x256 shade table
                                         (PALETTE.SHD at graphics+0xC4), copied
                                         whole: the Gouraud LUT the unit pass
                                         builds its shading from                  */

    /* ---- the build-orders table (the ghost pass) ---- */
    uint32_t n_builds, off_builds;    /* PK_BUILD: the queued builds whose site
                                         rect the order pass is showing          */
    uint32_t n_ghostmask, off_ghostmask; /* PK_GHOSTMASK: the hidden pieces of
                                         the ghosts' types, sorted by type       */

    /* ---- the map's own features (the map edge's mirror) ---- */
    uint32_t n_mapfeat, off_mapfeat;  /* PK_MAPFEAT, row-major over the map, in
                                         a level's packets until the consumer
                                         holds them                              */
    uint32_t mapfeat_ok;              /* 1: this packet carries the level's whole
                                         list, n_mapfeat entries -- 0 of them on a
                                         map with no features; 0: no list rides  */

    /* ---- the replay's overlays (tagpu_replay.c, THE OVERLAYS) ---- */
    uint32_t n_overlay, off_overlay;  /* PK_OVERLAY: the recorded cursors and
                                         clicks this frame shows, at most
                                         TAGPU_PK_MAX_OVERLAY; 0 outside a
                                         playback                               */
    uint8_t  ov_col[TAGPU_PK_OV_PLAYERS]; /* each recorded player's palette
                                         index, the colour PK_UNIT.rsel's
                                         rectangles take                        */
    uint8_t  ov_pad[2];

    /* ---- the multi-building placement (tagpu_place.c) ---- */
    uint32_t n_place, off_place;      /* PK_PLACE: the sites that replace the
                                         build cursor's square and its ghost,
                                         at most TAGPU_PK_MAX_PLACE; 0 when the
                                         square stands (tagpu_pk_place_replaces) */

    /* ---- the reclaim sweep (tagpu_sweep.c) ---- */
    uint32_t n_sweep, off_sweep;      /* PK_SWEEP: 1 while it has something to
                                         show, else 0                            */
    uint32_t n_sweepitem, off_sweepitem; /* PK_SWEEPITEM, at most
                                         TAGPU_PK_MAX_SWEEP; none without the
                                         header                                  */

    /* ---- the formation move (tagpu_formation.c) ---- */
    uint32_t n_form, off_form;        /* PK_FORMDOT, at most TAGPU_PK_MAX_FORM;
                                         0 when no formation gesture shows dots */

    /* ---- the weapon range rings (tagpu_rangeown.c) ---- */
    uint32_t n_range, off_range;      /* PK_RANGE: 1 while a ring shows, else 0 */
    uint32_t n_ring, off_ring;        /* PK_RING, at most TAGPU_PK_MAX_RING;
                                         none without the header               */

    /* ---- ImpAI's debug overlay (tagpu_impai.c) ---- */
    uint32_t n_impaihdr, off_impaihdr; /* PK_IMPAIHDR: 1 while the overlay
                                         shows, else 0                          */
    uint32_t n_impai, off_impai;      /* PK_IMPAI, at most TAGPU_PK_MAX_IMPAI;
                                         none without the header               */
    /* ---- the drawing board (tagpu_board.c) ---- */
    uint32_t n_board, off_board;      /* PK_BOARD: 1 in a level in play, else 0 */
    uint32_t n_bdseg, off_bdseg;      /* PK_BDSEG, at most TAGPU_PK_MAX_BDSEG    */
    uint32_t n_bdmark, off_bdmark;    /* PK_BDMARK, at most TAGPU_PK_MAX_BDMARK;
                                         neither table without the header      */

    /* ---- the effects and the particle layers ---- */
    uint32_t n_proj,   off_proj;      /* PK_PROJ,   the live projectiles        */
    uint32_t n_expl,   off_expl;      /* PK_EXPL,   the live explosions         */
    uint32_t n_debris, off_debris;    /* PK_DEBRIS, the occupied debris slots   */
    /* the effects models the three tables above name (TAGPU_PK_FXMODEL). All
       five land or none does, so a model never names a vertex, a shape, a
       face or an index this packet does not carry */
    uint32_t n_fxmodel, off_fxmodel;  /* PK_FXMODEL                             */
    uint32_t n_fxshape, off_fxshape;  /* PK_FXSHAPE                             */
    uint32_t n_fxface,  off_fxface;   /* PK_FXFACE                              */
    uint32_t n_fxidx,   off_fxidx;    /* u16 vertex indices                     */
    uint32_t n_fxvert,  off_fxvert;   /* PK_FXVERT                              */
    /* THE PARTICLES' EMITTER EVENTS (inc/tagpu_pevt.h): on a Vulkan launch that draws the
       particles from events (`pevt_on`), the live ones whose particles can reach this packet's
       reach, in emission order, the newest when the slot holds fewer than met it
       (TAGPU_PK_TRUNC_PEVT). The particles are drawn at `tick`, the GameTime whose walk the
       engine's objects would have had last. `pevt_frame` row s * TAGPU_PEVT_NFRAME + i is frame i of sequence s (the
       flare sequence fire and the flare draw from, "smoke 1", "smoke 2": tagpu_pevt.h), resolved
       here for the first `pevt_nframe[s]` of its frames, opaque handles like `shadow_frame`.
       `pwind` the wind's prefix sums from tick `pwind_base` on that the smoke events reach back
       to, 4 words a row (TAGPU_PEVT_WIND). */
    uint32_t n_pevt,   off_pevt;      /* TAGPU_PEVT                              */
    uint32_t pevt_on;                 /* 1: those classes are drawn from events  */
    uint32_t pevt_nframe[TAGPU_PEVT_NSEQ];   /* each <= TAGPU_PEVT_NFRAME        */
    uint32_t pevt_frame[TAGPU_PEVT_NSEQ * TAGPU_PEVT_NFRAME];
    uint32_t n_pwind,  off_pwind;     /* int32[4] rows, <= TAGPU_PEVT_WIND       */
    uint32_t pwind_base;
    uint32_t fx_caps;                 /* TAProgram+0xF0: bit5 the ALP alpha
                                         table is enabled, bit7 the LHT one      */
    uint32_t fx_want;                 /* what the gather actually ran with: bit0
                                         the three effect tables, bit1 the
                                         particle events. A consumer must not claim
                                         the engine's draw until this says the
                                         publisher was filling for it — the
                                         request crosses on the render thread's
                                         clock and the fill on the game
                                         thread's, so the first armed frames see
                                         empty tables                            */
    uint32_t fx_gen;                  /* bumped whenever any of the three tables
                                         was re-gathered (once per sim tick):
                                         the consumer's own "is this the same
                                         gather" test, and the heartbeat's       */
    uint32_t shadow_frame;            /* the projectile ground-shadow blob, frame
                                         0 of main+0x1480F's sequence, resolved
                                         here; 0 = the sequence is not there     */
    uint32_t lht_off, lht_len;        /* the engine's 32x256 LHT lighten table
                                         (TAProgram+0xC8), the explosion flash's
                                         colour ramp                             */
    uint32_t alp_off, alp_len;        /* the engine's 256x256 ALP blend table
                                         (TAProgram+0xC0), the translucent
                                         sprites' rule                           */

    /* ---- the fog source ---- */
    int32_t  fogsrc_w, fogsrc_h;      /* cells; 0 = none this frame: the module is
                                         off, has packed nothing, or the copy did
                                         not fit                                 */
    int32_t  fogsrc_stride;           /* words a row, (fogsrc_w + 15) / 16       */
    uint32_t fogsrc_off;              /* stride * h words from here              */
    uint32_t fogsrc_serial;           /* moves whenever the bits do              */
    /* ---- the tables' reach ---- */
    int32_t  reach_lo[2], reach_hi[2];/* world x, projected y: the rect the anchor
                                         table and the models' cull cover        */
    float    reach_level;             /* the level the rect was taken at: the
                                         command's reach rung, clamped to the
                                         game thread's floor                     */
    float    zoom_floor;              /* the game thread's floor at this draw: the
                                         render thread's floor for the frames it
                                         draws from this packet                  */

    /* ---- the UI layer's render half ---- */
    uint32_t cur_rec;                 /* graphics+0x1B2, the sprite record — a
                                         GAF frame header in the SESSION cursor
                                         table. A KEY: only tagpu_gaf.c reads it.
                                         0 = no cursor this frame, in play and in
                                         the shell alike (tagpu_packet_pub.c) */
    int32_t  mm_box[4];               /* main+0x142E7/E9/EB/ED, the box the
                                         engine fitted the minimap into, ITS px */
    int32_t  mm_view[4];              /* main+0x142CB, the view box, screen px,
                                         edges inclusive                         */
    int32_t  mm_w, mm_h;              /* the three surfaces' size               */
    uint32_t mm_off, mm_len;          /* mm_w * mm_h * 3 bytes: the fog base,
                                         the unshaded base and the composite,
                                         interleaved as an RGB texture           */
    uint8_t  mm_live;                 /* the engine's minimap exists this frame
                                         (its composite pointer is non-NULL) —
                                         the render half's "in a game" gate      */
    uint8_t  mm_viewcol;              /* main+0xDD9, the view box's palette index */
    uint8_t  local_logo;              /* the logo colour of local_player, as
                                         PK_UNIT.logo is the owner's: the build
                                         ghost's team frame                     */
    uint8_t  mm_pad;
    int32_t  mmpic_w, mmpic_h;        /* the decoded minimap picture, in the
                                         LEVEL'S FIRST in-play packet only       */
    uint32_t mmpic_off, mmpic_len;    /* mmpic_w * mmpic_h palette indices       */

    /* ---- the replay HUD ---- */
    uint32_t hud_off, hud_len;        /* one TAGPU_PK_HUD; 0 = no recording plays */
    uint32_t hstat_off, hstat_len;    /* one TAGPU_PK_HUDSTAT; 0 = no stats window */
    /* ---- the in-game wiki (tagpu_wikipk.h): its area is the packet's last ---- */
    uint32_t wiki_off, wiki_len;      /* one TAGPU_PK_WIKI; 0 = the wiki cannot draw */
    uint32_t truncated;         /* TAGPU_PK_TRUNC_* bits: what did not fit      */
    uint32_t crc;               /* CRC-32 of the slot with these two fields as
                                   zero, under `tagpu_packet.check`; else 0     */
    uint32_t tail_seq;          /* stored LAST, after the fill: equals head_seq
                                   or the consumer's frame_end counts a violation */
} TAGPU_PACKET;

/* THE REPLAY HUD'S HIT MAP, in the command record: the controls of the last
   frame the HUD was drawn on, for the game thread to hit-test a click against
   what the player saw (tagpu_hudinput.c). A LEVEL: a frame that did not draw the
   HUD posts n = 0, and `pass` tells a frame whose HUD pass ran and drew nothing
   from one where no pass ran at all. Topmost first, in the window's client pixels, each key as
   the layout makes it: a row's index ("jump:2") is the drawn frame's, which
   `seat` turns into the recorded seat, and a team's the t-th of its grouping. */
#define TAGPU_CMD_HUDHITS 128u    /* HUD_MAXHOT: the layout's bound is checked at
                                     its load (tagpu_hudlay_max_hot)              */
typedef struct TAGPU_CMD_HUDHIT {
    int16_t  x0, y0, x1, y1;    /* [x0, x1) x [y0, y1)                           */
    char     key[TAGPU_PK_HUD_KEY];
} TAGPU_CMD_HUDHIT;
typedef struct TAGPU_CMD_HUD {
    uint32_t n;                 /* <= TAGPU_CMD_HUDHITS                          */
    int16_t  track_x0, track_x1;/* the run the playhead travels, start to end    */
    uint32_t t_first, t_last;   /* the GameTime span the track was drawn with: a
                                   click is mapped on it                         */
    uint8_t  nlane;             /* <= TAGPU_PK_HUD_FORKS: the lanes this frame
                                   drew                                          */
    uint8_t  pad3[3];
    uint32_t lane_id[TAGPU_PK_HUD_FORKS];  /* lane k's timeline: "lane:k",
                                   "export:k" and "delete:k" name the drawn
                                   frame's lane, as a row's index names its seat */
    uint8_t  first, last;       /* the column's first item as drawn, and the
                                   greatest it can be                            */
    uint8_t  nseat;             /* <= TAGPU_PK_HUD_SEATS                         */
    uint8_t  pass;              /* 1: the Vulkan pass's HUD prepare ran for the
                                   frame this map is, so the controls are that
                                   frame's, none when it drew none; 0: no prepare
                                   ran since the last record (tagpu_vk_frame
                                   returned before vk_present prepared), and the
                                   map says nothing about the screen             */
    uint8_t  seat[TAGPU_PK_HUD_SEATS];  /* row i's recorded seat                 */
    uint8_t  pad2[2];
    float    u;                 /* the client pixels of a HUD unit, and the      */
    float    W, H;              /* screen in units: the window drag's frame      */
    TAGPU_CMD_HUDHIT hit[TAGPU_CMD_HUDHITS];
} TAGPU_CMD_HUD;

/* THE RECLAIM SWEEP'S POPUP AS IT WAS DRAWN, in the command record: the rects
   the sharp layer drew it at (tagpu_gui_surf.c, sharp_sweep), in the game
   frame's screen px with the HUD scale applied, for the game thread to
   hit-test a click against what the player saw (tagpu_sweep.c). A LEVEL, as
   the HUD's hit map is: a frame that drew no popup posts drawn = 0, and `pass`
   tells a frame whose sharp layer ran from one where none ran since the last
   record, whose rects say nothing about the screen. */
typedef struct TAGPU_CMD_SWEEP {
    uint8_t  drawn;             /* the popup was drawn, at the rects below      */
    uint8_t  pass;              /* the sharp layer ran for this record          */
    uint8_t  pad[2];
    int16_t  pop[4];            /* x0, y0, x1, y1: [x0, x1) x [y0, y1)          */
    int16_t  row[3][4];         /* METAL, ENERGY, ALL                           */
} TAGPU_CMD_SWEEP;

/* THE COMMAND RECORD — render thread to game thread. One record
   per render frame, latest wins: every quantity in it is either a LEVEL (the
   game thread re-applies it before every in-play draw for as long as it
   stands) or a CUMULATIVE sum (the game thread applies the difference from
   what it last applied, so a record overwritten before it was taken loses
   nothing and a delta is consumed exactly once). Nothing in it is an
   absolute camera position except the hold, which is what a hold means. */
typedef struct TAGPU_CMD {
    uint32_t head_seq;          /* the primitive's prefix, as above            */
    uint32_t cap_bytes;
    uint32_t used_bytes;
    uint32_t cmd_seq;           /* the render thread's post counter, monotone  */
    uint32_t epoch;             /* the cmd_epoch of the last packet the render
                                   thread saw: the game thread applies the delta
                                   below only when it matches its own epoch    */
    int32_t  cum_dx, cum_dy;    /* the cursor anchor's cumulative eye delta,
                                   world px, since the epoch began — the game
                                   thread applies `cum - applied` and clamps   */
    float    zoom;              /* the zoom level in force this frame          */
    uint32_t cut_gen;           /* the mega map's cuts so far (tagpu_zoom_cut_gate) */
    float    reach_zoom;        /* the lowest level this view may draw before
                                   its next record is applied, as a rung of the
                                   reach ladder (tagpu_zoom_rung): the game
                                   thread takes the tables' reach at it       */
    uint32_t live;              /* a zoomed world is on screen: the level above
                                   is what the picture is drawn at; 0 = the
                                   game thread applies 1.0 (the engine's own
                                   rect and scroll rate)                       */
    uint32_t hold_on;          /* tagpu_eye.txt holds the camera at hold_x/y  */
    int32_t  hold_x, hold_y;
    uint32_t drop_follow;       /* the delta above came from a gesture that
                                   wants the camera: release the follow when
                                   applying it (the engine's own rule for a
                                   manual camera move)                         */
    uint32_t follow_broken;     /* the follow epoch a wheel notch ended: the
                                   render thread took the level back for the
                                   wheel, and the apply stops writing         */
    uint32_t follow_seen;       /* the latest follow epoch the render thread
                                   drew at its level: a Jump ends there       */
    uint32_t follow_free;       /* this frame is not following, and its packet's
                                   follow_last is this: the Follow's reach cap
                                   ends ("the reach ladder"); 0 when following */
    uint32_t icons;             /* this frame drew the strategic icons
                                   (tagpu_icon_on): the game thread answers a
                                   pick by an icon only while it is 1, a level */
    TAGPU_CMD_HUD hud;          /* the replay HUD's controls, a level         */
    TAGPU_CMD_SWEEP sweep;      /* the reclaim popup as drawn, a level        */
    TAGPU_CMD_WIKI wiki;        /* the in-game wiki's controls, a level       */
    uint32_t crc;               /* the primitive's suffix, as above            */
    uint32_t tail_seq;
} TAGPU_CMD;

/* ---- the tables, by name ------------------------------------------------
   Every offset in the header was checked against `used_bytes` at acquire
   (tagpu_packet.c's frame_valid), so these are plain adds; a consumer bounds
   its INDEX by the matching `n_` and nothing else. */
static __inline const TAGPU_PK_UNIT* tagpu_pk_units(const TAGPU_PACKET* p)
{ return p->n_units ? (const TAGPU_PK_UNIT*)(const void*)((const unsigned char*)p + p->off_units) : (const TAGPU_PK_UNIT*)0; }
/* A UNIT IN ITS CARRIER'S HOLD, attached at point 0xFF (a script's `attach-unit
   to -1`): drawn by nobody. DrawUnit 0x45AC20 leaves a carried unit to its
   carrier's blit, and every walk of the carrier's cargo chain steps over this
   bit (0x458A2B, 0x459423, 0x459657, 0x45AD43). The attach and detach 0x48AB70
   writes the bit with the carrier +0x86 (0x48AC70..0x48ACA7, 0x48ACAF..0x48ACD2),
   so it names a carried unit. */
static __inline int tagpu_pk_held(const TAGPU_PK_UNIT* u)
{ return (u->state & 0x20000u) != 0; }
static __inline const TAGPU_PK_WRECK* tagpu_pk_wrecks(const TAGPU_PACKET* p)
{ return p->n_wrecks ? (const TAGPU_PK_WRECK*)(const void*)((const unsigned char*)p + p->off_wrecks) : (const TAGPU_PK_WRECK*)0; }
static __inline const TAGPU_PK_ANCHOR* tagpu_pk_anchors(const TAGPU_PACKET* p)
{ return p->n_anchors ? (const TAGPU_PK_ANCHOR*)(const void*)((const unsigned char*)p + p->off_anchors) : (const TAGPU_PK_ANCHOR*)0; }
/* the unit-type table, `utype_n` entries indexed by PK_UNIT.type_row, or NULL */
static __inline const TAGPU_PK_UTYPE* tagpu_pk_utypes(const TAGPU_PACKET* p)
{ return p->utype_n ? (const TAGPU_PK_UTYPE*)(const void*)((const unsigned char*)p + p->utype_off) : (const TAGPU_PK_UTYPE*)0; }
/* the animated-face table, `anim_n` entries sorted by state, or NULL */
static __inline const TAGPU_PK_ANIM* tagpu_pk_anims(const TAGPU_PACKET* p)
{ return p->anim_n ? (const TAGPU_PK_ANIM*)(const void*)((const unsigned char*)p + p->anim_off) : (const TAGPU_PK_ANIM*)0; }
/* One unit's or wreck's piece run, or NULL when the entry carries none: it sat
   outside the tables' reach (TAGPU_PK_U_INRECT clear), its model has no pieces or
   more than TAGPU_PK_MAXPIECE, or the arena was full. `piece_off` was
   checked to lie inside the pieces area with room for `piece_n` entries. */
static __inline const TAGPU_PK_PIECE* tagpu_pk_pieces(const TAGPU_PACKET* p, unsigned off, unsigned n)
{ return (n && off) ? (const TAGPU_PK_PIECE*)(const void*)((const unsigned char*)p + off) : (const TAGPU_PK_PIECE*)0; }
/* The engine's shade table, 32 rows of 256 bytes, or NULL if it did not fit. */
static __inline const unsigned char* tagpu_pk_shd(const TAGPU_PACKET* p)
{ return p->shd_len == TAGPU_PK_SHD_BYTES ? (const unsigned char*)p + p->shd_off : (const unsigned char*)0; }
/* The LHT lighten table, same shape, or NULL. */
static __inline const unsigned char* tagpu_pk_lht(const TAGPU_PACKET* p)
{ return p->lht_len == TAGPU_PK_LHT_BYTES ? (const unsigned char*)p + p->lht_off : (const unsigned char*)0; }
/* The ALP blend table, row-major by source index, or NULL. */
static __inline const unsigned char* tagpu_pk_alp(const TAGPU_PACKET* p)
{ return p->alp_len == TAGPU_PK_ALP_BYTES ? (const unsigned char*)p + p->alp_off : (const unsigned char*)0; }
/* ---- the fog source: NULL, or `fogsrc_stride * fogsrc_h` words -- the acquire
   proved they lie inside the record and that the stride is the width's, so every
   word tagpu_fog_cell reads for a cell of the map is inside the bytes. ---- */
static __inline const uint32_t* tagpu_pk_fogsrc(const TAGPU_PACKET* p)
{ return p->fogsrc_w ? (const uint32_t*)(const void*)((const unsigned char*)p + p->fogsrc_off) : (const uint32_t*)0; }
/* ---- the UI layer's render half ---- */
/* the three minimap surfaces interleaved, mm_w * mm_h RGB triples, or NULL */
static __inline const unsigned char* tagpu_pk_minimap(const TAGPU_PACKET* p)
{ return p->mm_len ? (const unsigned char*)p + p->mm_off : (const unsigned char*)0; }
/* the level's decoded minimap picture, mmpic_w * mmpic_h palette indices —
   present in the level's FIRST in-play packet and in no other, so a consumer
   that needs it across frames copies it and keys the copy on `level_gen`. */
static __inline const unsigned char* tagpu_pk_minimap_pic(const TAGPU_PACKET* p)
{ return p->mmpic_len ? (const unsigned char*)p + p->mmpic_off : (const unsigned char*)0; }
/* ---- the effects tables ---- */
static __inline const TAGPU_PK_PROJ* tagpu_pk_proj(const TAGPU_PACKET* p)
{ return p->n_proj ? (const TAGPU_PK_PROJ*)(const void*)((const unsigned char*)p + p->off_proj) : (const TAGPU_PK_PROJ*)0; }
static __inline const TAGPU_PK_EXPL* tagpu_pk_expl(const TAGPU_PACKET* p)
{ return p->n_expl ? (const TAGPU_PK_EXPL*)(const void*)((const unsigned char*)p + p->off_expl) : (const TAGPU_PK_EXPL*)0; }
static __inline const TAGPU_PK_DEBRIS* tagpu_pk_debris(const TAGPU_PACKET* p)
{ return p->n_debris ? (const TAGPU_PK_DEBRIS*)(const void*)((const unsigned char*)p + p->off_debris) : (const TAGPU_PK_DEBRIS*)0; }
static __inline const TAGPU_PK_FXMODEL* tagpu_pk_fxmodel(const TAGPU_PACKET* p)
{ return p->n_fxmodel ? (const TAGPU_PK_FXMODEL*)(const void*)((const unsigned char*)p + p->off_fxmodel) : (const TAGPU_PK_FXMODEL*)0; }
static __inline const TAGPU_PK_FXSHAPE* tagpu_pk_fxshape(const TAGPU_PACKET* p)
{ return p->n_fxshape ? (const TAGPU_PK_FXSHAPE*)(const void*)((const unsigned char*)p + p->off_fxshape) : (const TAGPU_PK_FXSHAPE*)0; }
static __inline const TAGPU_PK_FXFACE* tagpu_pk_fxface(const TAGPU_PACKET* p)
{ return p->n_fxface ? (const TAGPU_PK_FXFACE*)(const void*)((const unsigned char*)p + p->off_fxface) : (const TAGPU_PK_FXFACE*)0; }
static __inline const uint16_t* tagpu_pk_fxidx(const TAGPU_PACKET* p)
{ return p->n_fxidx ? (const uint16_t*)(const void*)((const unsigned char*)p + p->off_fxidx) : (const uint16_t*)0; }
static __inline const TAGPU_PK_FXVERT* tagpu_pk_fxvert(const TAGPU_PACKET* p)
{ return p->n_fxvert ? (const TAGPU_PK_FXVERT*)(const void*)((const unsigned char*)p + p->off_fxvert) : (const TAGPU_PK_FXVERT*)0; }
static __inline const TAGPU_PEVT* tagpu_pk_pevt(const TAGPU_PACKET* p)
{ return p->n_pevt ? (const TAGPU_PEVT*)(const void*)((const unsigned char*)p + p->off_pevt) : (const TAGPU_PEVT*)0; }
static __inline const int32_t* tagpu_pk_pwind(const TAGPU_PACKET* p)
{ return p->n_pwind ? (const int32_t*)(const void*)((const unsigned char*)p + p->off_pwind) : (const int32_t*)0; }
/* the queued builds the order pass is showing site rects for, or NULL */
static __inline const TAGPU_PK_BUILD* tagpu_pk_builds(const TAGPU_PACKET* p)
{ return p->n_builds ? (const TAGPU_PK_BUILD*)(const void*)((const unsigned char*)p + p->off_builds) : (const TAGPU_PK_BUILD*)0; }
/* the ghost masks, sorted by type, or NULL */
static __inline const TAGPU_PK_GHOSTMASK* tagpu_pk_ghostmask(const TAGPU_PACKET* p)
{ return p->n_ghostmask ? (const TAGPU_PK_GHOSTMASK*)(const void*)((const unsigned char*)p + p->off_ghostmask) : (const TAGPU_PK_GHOSTMASK*)0; }
/* the replay's cursor and click overlay items, or NULL */
static __inline const TAGPU_PK_OVERLAY* tagpu_pk_overlay(const TAGPU_PACKET* p)
{ return p->n_overlay ? (const TAGPU_PK_OVERLAY*)(const void*)((const unsigned char*)p + p->off_overlay) : (const TAGPU_PK_OVERLAY*)0; }
/* the placement's sites, or NULL */
static __inline const TAGPU_PK_PLACE* tagpu_pk_place(const TAGPU_PACKET* p)
{ return p->n_place ? (const TAGPU_PK_PLACE*)(const void*)((const unsigned char*)p + p->off_place) : (const TAGPU_PK_PLACE*)0; }
/* Do the placement's sites replace the build cursor's square and its ghost?
   Also when their table was cut: the sites existed, and the square would
   preview one building where the release lays several. */
static __inline int tagpu_pk_place_replaces(const TAGPU_PACKET* p)
{ return p->n_place != 0 || (p->truncated & TAGPU_PK_TRUNC_PLACE) != 0; }
/* the reclaim sweep's header and its items, or NULL */
static __inline const TAGPU_PK_SWEEP* tagpu_pk_sweep(const TAGPU_PACKET* p)
{ return p->n_sweep ? (const TAGPU_PK_SWEEP*)(const void*)((const unsigned char*)p + p->off_sweep) : (const TAGPU_PK_SWEEP*)0; }
static __inline const TAGPU_PK_SWEEPITEM* tagpu_pk_sweepitems(const TAGPU_PACKET* p)
{ return p->n_sweepitem ? (const TAGPU_PK_SWEEPITEM*)(const void*)((const unsigned char*)p + p->off_sweepitem) : (const TAGPU_PK_SWEEPITEM*)0; }
/* the formation move's dots, or NULL */
static __inline const TAGPU_PK_FORMDOT* tagpu_pk_form(const TAGPU_PACKET* p)
{ return p->n_form ? (const TAGPU_PK_FORMDOT*)(const void*)((const unsigned char*)p + p->off_form) : (const TAGPU_PK_FORMDOT*)0; }
/* the range rings' header and records, or NULL */
static __inline const TAGPU_PK_RANGE* tagpu_pk_range(const TAGPU_PACKET* p)
{ return p->n_range ? (const TAGPU_PK_RANGE*)(const void*)((const unsigned char*)p + p->off_range) : (const TAGPU_PK_RANGE*)0; }
static __inline const TAGPU_PK_RING* tagpu_pk_rings(const TAGPU_PACKET* p)
{ return p->n_ring ? (const TAGPU_PK_RING*)(const void*)((const unsigned char*)p + p->off_ring) : (const TAGPU_PK_RING*)0; }
/* ImpAI's overlay header and items, or NULL */
static __inline const TAGPU_PK_IMPAIHDR* tagpu_pk_impaihdr(const TAGPU_PACKET* p)
{ return p->n_impaihdr ? (const TAGPU_PK_IMPAIHDR*)(const void*)((const unsigned char*)p + p->off_impaihdr) : (const TAGPU_PK_IMPAIHDR*)0; }
static __inline const TAGPU_PK_IMPAI* tagpu_pk_impai(const TAGPU_PACKET* p)
{ return p->n_impai ? (const TAGPU_PK_IMPAI*)(const void*)((const unsigned char*)p + p->off_impai) : (const TAGPU_PK_IMPAI*)0; }
/* the drawing board's header, segments and markers, or NULL */
static __inline const TAGPU_PK_BOARD* tagpu_pk_board(const TAGPU_PACKET* p)
{ return p->n_board ? (const TAGPU_PK_BOARD*)(const void*)((const unsigned char*)p + p->off_board) : (const TAGPU_PK_BOARD*)0; }
static __inline const TAGPU_PK_BDSEG* tagpu_pk_bdsegs(const TAGPU_PACKET* p)
{ return p->n_bdseg ? (const TAGPU_PK_BDSEG*)(const void*)((const unsigned char*)p + p->off_bdseg) : (const TAGPU_PK_BDSEG*)0; }
static __inline const TAGPU_PK_BDMARK* tagpu_pk_bdmarks(const TAGPU_PACKET* p)
{ return p->n_bdmark ? (const TAGPU_PK_BDMARK*)(const void*)((const unsigned char*)p + p->off_bdmark) : (const TAGPU_PK_BDMARK*)0; }
/* the map's own features, or NULL: see TAGPU_PK_MAPFEAT for when it rides */
static __inline const TAGPU_PK_MAPFEAT* tagpu_pk_mapfeat(const TAGPU_PACKET* p)
{ return p->n_mapfeat ? (const TAGPU_PK_MAPFEAT*)(const void*)((const unsigned char*)p + p->off_mapfeat) : (const TAGPU_PK_MAPFEAT*)0; }

/* the replay HUD's record, or NULL: see TAGPU_PK_HUD */
static __inline const TAGPU_PK_HUD* tagpu_pk_hud(const TAGPU_PACKET* p)
{ return p->hud_len ? (const TAGPU_PK_HUD*)(const void*)((const unsigned char*)p + p->hud_off) : (const TAGPU_PK_HUD*)0; }
static __inline const TAGPU_PK_HUDSTAT* tagpu_pk_hudstat(const TAGPU_PACKET* p)
{ return p->hstat_len ? (const TAGPU_PK_HUDSTAT*)(const void*)((const unsigned char*)p + p->hstat_off) : (const TAGPU_PK_HUDSTAT*)0; }
/* the in-game wiki's record, or NULL: see TAGPU_PK_WIKI */
static __inline const TAGPU_PK_WIKI* tagpu_pk_wiki(const TAGPU_PACKET* p)
{ return p->wiki_len ? (const TAGPU_PK_WIKI*)(const void*)((const unsigned char*)p + p->wiki_off) : (const TAGPU_PK_WIKI*)0; }
/* its stage, or NULL: carried only by a record of the whole length (TAGPU_PK_WIKI_HEAD) */
static __inline const WIKISTAGEVIEW* tagpu_pk_wiki_stage(const TAGPU_PACKET* p)
{ return p->wiki_len == sizeof(TAGPU_PK_WIKI) ? &tagpu_pk_wiki(p)->stage : (const WIKISTAGEVIEW*)0; }
/* its frame record, or NULL: carried exactly with the stage (TAGPU_PK_WIKI) */
static __inline const WIKIFRAMEREC* tagpu_pk_wiki_frame(const TAGPU_PACKET* p)
{ return p->wiki_len == sizeof(TAGPU_PK_WIKI) ? &tagpu_pk_wiki(p)->frame : (const WIKIFRAMEREC*)0; }

/* ---- lifetime ---- */
/* DLL attach, before either thread exists — never lazily: reserves the slots
   of both exchanges and puts each into its initial permutation. A zeroed cell
   would put both threads on slot 0. Disarms itself if the reservation fails. */
void tagpu_packet_init(void);
int  tagpu_packet_armed(void);

/* THE GROWTH-STRESS LEVER, `tagpu_grow.stress` in the gamedir, read once at
   attach like the packet's own. The arrays whose caps this sizes for the
   design point move on every frame under it: the native gather's and the
   marker pass's are freed and allocated again at exactly the size asked for,
   the posed hand-over's arenas grow to the exact size on every append, and
   the Vulkan unit pass rebuilds its two slot buffers. Other growable arrays
   (the unit pass's draw list and staging, the marker hand-over) keep their
   ordinary doubling. A pointer that outlives a move then reads freed memory at the
   unit counts a stock game reaches, rather than only in a game large enough to
   grow the arrays for real. A measurement lever: it costs an allocation per
   array per frame. */
int  tagpu_grow_stress(void);

/* ---- render thread ---- */
/* Exactly once per frame, at the top of the overlay frame, by the driver
   (render_vk.c) and nobody else. Takes the fresh packet if there is one,
   else keeps the one it holds. Returns NULL when no packet has ever arrived,
   when the module is off, or when the packet fails its structural bounds
   (counted as a violation).

   `*prev` is the previously taken packet when it is from the same level, in
   game, and of a DIFFERENT sim tick — so the pair the interpolation blends
   over always spans two ticks, never one. The engine publishes
   several packets per tick, so a consumer that handed PREV back on every take
   would soon hold two of the same tick and the blend would refuse: stepped
   motion, always. The give-back is therefore tick-aware, and the way it is
   made so is the frame instance holding THREE slots rather than two — READ,
   PREV and a SPARE — so the choice is made AFTER the exchange, out of records
   the consumer already owns, instead of peeking at a slot the producer may be
   refilling (tagpu_packet.c, "the rotation"). Both pointers are valid until
   tagpu_packet_frame_end(); caching either across frames is the bug the poison
   lever exists to expose. */
const TAGPU_PACKET* tagpu_packet_acquire(const TAGPU_PACKET** prev);
/* After the frame's LAST read of either packet, unconditionally — every path
   out of the overlay. Verifies the held slot was not rewritten during the
   frame (tail == the head latched at acquire; the CRC under `check`) and
   writes the heartbeat every 300 frames. */
void tagpu_packet_frame_end(unsigned frame_counter);

/* The command record, posted once per render frame from the end of the
   overlay frame (tagpu_zoom_frame_end, every exit path) — the primitive fills
   the prefix and suffix, the caller fills everything between. Latest wins: a
   record the game thread has not taken yet is replaced, not queued, which the
   cumulative fields make lossless. Returns 1 when posted; 0 when the exchange
   is off (nothing is then applied on the game thread either: the engine keeps
   its own camera range, rect and scroll rate). */
int  tagpu_cmd_post(const TAGPU_CMD* c);

/* The cmd_seq of the last record tagpu_cmd_post posted, which a packet's
   cmd_ack_seq names once the game thread has applied it. Render thread: the
   poster's own state. */
unsigned tagpu_cmd_posted_seq(void);

/* The per-frame counters the heartbeat needs from the publisher's side, so
   that one log line carries both halves. Registered once by the publisher. */
typedef void (*tagpu_packet_extra_fn)(char* buf, unsigned cap, double seconds);
void tagpu_packet_set_extra(tagpu_packet_extra_fn fn);

/* A second heartbeat line, logged right after the packet: line in the same interval: fn
   writes one whole line of fewer than TAGPU_PACKET_LINE2 bytes, or nothing, and its producer
   proves that bound, so this line is never cut. Registered once by the publisher. */
#define TAGPU_PACKET_LINE2 1024
void tagpu_packet_set_extra_line(tagpu_packet_extra_fn fn);
#endif
