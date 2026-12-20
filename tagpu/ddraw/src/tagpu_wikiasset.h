#ifndef TAGPU_WIKIASSET_H
#define TAGPU_WIKIASSET_H
/* tagpu_wikiasset -- the in-game wiki's 3D assets, read from the player's own archives by the
   engine's rules on a loader thread of their own, into one arena (research/notes/
   ingame-wiki-3d-stage-plan.md, sections 4, 5 and 8, landing 6e).

   WHAT IT LOADS. For every scene of every entry of the wiki's data, its stage description
   (art/wiki/stage/<entry>.<scene>.json in WIKIPAK): each source map's TNT opened by the engine's path rule and its header
   checked, its tile count compared, and only the tiles the description names read and their
   FNV-1a 32 compared; each feature section from the first features\**\*.tdf that holds it (in the
   engine's enumeration order), with its sequences (a 2D feature) or its model (a 3D one). And for
   every unit type any entry defines, and every layout side's type for each cast an entry's units
   name (the sidebar's casting, below): units\<name>.FBI by path, as a level opens it; the model
   objects3d\<Objectname, else UnitName>.3DO; the script scripts\<UnitName>.COB, and from it the
   pieces Create() hides (tagpu_cobscan_mask, the build ghost's rule). The folders' names are the
   running executable's (Escalation's `unitsE`, TA Zero's `ZUnits` and `logoz`). And the game's
   own cursors, <anims>\cursors.GAF's cursornormal and cursormove, which the stage draws its
   pointer with.

   THE MODELS ARE BUILT AS THE ENGINE HOLDS THEM (the scout's batch A4, DISASSEMBLED): the file's
   object and primitive structs with every offset turned into a pointer into the arena, the
   selection primitive swapped to face 0 with the node's +0x0C set to 0 (0x4CB370), faces 1.. sorted
   by their mean vertex Y as the engine's bubble sort leaves them, X and Z negated (0x4CB590), and
   every textured face bound as 0x42A140 binds it: the first texture GAF in the bank's order
   holding the name, else logos.GAF (FF_TEAM when that sequence has exactly 10 frames), else the
   flat colour 0xD1 with FF_FLAT; a sequence of more than one frame an anim state with FF_ANIM, one
   frame its GAFFrame. The sequences and frames a face or feature names are copied, not whole GAFs,
   each in the engine's in-memory form (0x4B8C60: the file's structs, rebased, nothing decoded). So
   tagpu_posebake.c, tagpu_render3do.c and tagpu_gaf.c read a model of the arena exactly as they read
   an engine template, with no line of theirs changed.

   THE INVARIANTS.
     - EVERY OFFSET IN A FILE IS DATA UNTIL IT IS BOUNDED AGAINST THAT FILE: the readers below it
       (tagpu_hpi.h, tagpu_tdf.h) and every structure built here check each offset, count and index
       against the blob it came from before reading through it; what fails is refused per element,
       named in the report, and logged.
     - THE ARENA IS ONE BLOCK, IMMUTABLE ONCE PUBLISHED AND NEVER FREED. It is reserved whole and
       refused unless it lies inside (0x600000, tagpu_user_top()], the readers' range filter
       (tagpu_m3_ptr_ok), so every pointer in it passes that filter by construction. Every pointer
       field in it is one the loader wrote, to a place inside it: a word of a file that a reader
       follows as a pointer (a face's texture state) is never copied. Everything the
       render thread may read -- the WIKI3D below, the stages, the models, the frames, the report --
       lives in it, written by the loader alone before the one interlocked store that publishes it.
     - THE LOADER READS NO ENGINE MEMORY AND PAINTS NOTHING. Its inputs arrive by value (the mount
       list, the current directory, the language and the folder names, copied on the game thread
       when the load starts -- the wiki's first open, or the parity check's trigger
       (tagpu_wiki.check), which starts it with the window closed; the wiki's data, immutable and never freed); it opens its own
       read-only handles; it touches no atlas and no device (tagpu_gaf.c decodes through static
       buffers, so painting is the render thread's).

   A missing map, tile or feature makes that stage's ground fall back whole (the plan's section 3);
   a unit type whose model does not resolve is drawn as its whitebox box. Nothing here crashes on a
   file: the fuzz pass of tests/wikiassettest.c holds that. */
#include <stddef.h>
#include <stdint.h>
#include "tagpu_vfs.h"
#include "tagpu_wav.h"
#include "tagpu_wikidata.h"
#include "tagpu_wikisim.h"

#define WIKI3D_NAMEMAX  32              /* a feature section, a unit type, a folder: the engine's 0x20 */

/* THE ENGINE'S NAMES FOR THE ASSET FOLDERS, as the running process spells them: a mod renames
   them in place in its .data, in the executable file (Escalation, TA Zero: the scout's batch D2)
   or at run time from its loader DLL's DllMain, before the engine reads them (Mayhem's and ProTA's
   gui, unitpics, gamedata and download: the sidebar scout's Q6), and the copy is taken from the
   running process, so it carries both. The language is 0x51FB50: a command-line argument that is
   no option, else the registry's value, else "english" (tagpu_replays.c says where each is
   written). Copied on the game thread (tagpu_replays_asset_names). The sidebar's are `gui` to
   `guipal`; `palette` is the palette files' base name and `guipal` the GUI palette's. The
   resource bars' are `fonts` and `fnt_ext`, the folder and extension a side's font is read with,
   and `logos_seq`, the badge's sequence in <textures>\<logos>.GAF. `weapons` is the weapon
   files' folder (Escalation's exe `weaponE`, TA Zero's `ZWeapon`; Mayhem's loader `WeaponM`,
   ProTA's `weaponP`). */
typedef struct WIKI3DNAMES {
    char language[64];
    char units[WIKI3D_NAMEMAX], textures[WIKI3D_NAMEMAX], logos[WIKI3D_NAMEMAX],
         logos_gaf[WIKI3D_NAMEMAX], objects3d[WIKI3D_NAMEMAX], scripts[WIKI3D_NAMEMAX],
         anims[WIKI3D_NAMEMAX], features[WIKI3D_NAMEMAX];
    char gui[WIKI3D_NAMEMAX], gamedata[WIKI3D_NAMEMAX], unitpics[WIKI3D_NAMEMAX],
         download[WIKI3D_NAMEMAX], commongui[WIKI3D_NAMEMAX], palettes[WIKI3D_NAMEMAX],
         palette[WIKI3D_NAMEMAX], guipal[WIKI3D_NAMEMAX];
    char fonts[WIKI3D_NAMEMAX], fnt_ext[WIKI3D_NAMEMAX], logos_seq[WIKI3D_NAMEMAX];
    char weapons[WIKI3D_NAMEMAX];
} WIKI3DNAMES;

/* What the load reads, all by value except `data`, which is immutable and never freed. */
typedef struct {
    char             cwd[TAGPU_VFS_PATHMAX];
    int              narc;
    char             arc[TAGPU_VFS_ARCMAX][TAGPU_VFS_PATHMAX];  /* the mount list, in mount order */
    WIKI3DNAMES      names;
    const WIKIDATA*  data;
    const unsigned char* pak;           /* WIKIPAK: the stage descriptions                      */
    size_t           npak;
    /* the wiki's sound (tagpu_wikisound.h), read on the game thread as the load starts: the game's
       window, and whether the player's settings muted every sound then (no object is made) */
    uintptr_t        hwnd;
    int              sound_off;
} WIKI3DIN;

/* A feature of a stage, resolved. The sequences are the engine's in-memory form (TAGPU_SQ_*,
   TAGPU_GF_*); `model` a Model3DONode tree (tagpu_model3do.h). */
typedef struct {
    char        name[WIKI3D_NAMEMAX];
    int         cx, cz;                 /* its anchor cell, as the description places it        */
    int         fx, fz, height;         /* footprintx, footprintz, height (LoadFeature 0x4224B0) */
    uint32_t    flags;                  /* the def's +0xFE bits as LoadFeature sets them: bit 0 a
                                           2D feature, 1 animating, 2 animtrans, 3 shadtrans,
                                           4 flamable, 5 geothermal, 6 blocking, 7 reclaimable,
                                           8 autoreclaimable, 9 indestructible, 10 nodisplayinfo,
                                           11 nodrawundergray                                   */
    const void* seq;                    /* seqname's sequence, or NULL                           */
    const void* seqshad;                /* seqnameshad's, or NULL                                */
    const char* model;                  /* a 3D feature's root node, else NULL                   */
    int         ok;
} WIKI3DFEAT;

/* A stage's ground, one per scene of an entry. When `ok` is 0 nothing of it is drawn in 3D: the
   whitebox's ground is. */
typedef struct {
    char              entry[WIKI_ID_MAX];
    char              scene[WIKI_SCENE_MAX];
    int               ok;
    int               w, h;             /* the ground's cells, w the scene's and h WIKI_GROUND_ROWS;
                                           the tiles are w/2 x h/2, and a map takes the top rows  */
    int               ntile;
    const unsigned char* tiles;         /* ntile x 1024 bytes, 32 x 32 palette indices each, in
                                           the description's tileset order                        */
    const uint16_t*   tilemap;          /* (w/2) x (h/2), row-major, indices of `tiles`          */
    int               nfeat, nfeat3d;
    const WIKI3DFEAT* feat;             /* in the description's order                            */
    /* THE SIDEBAR'S MINIMAP PICTURE of this stage (tagpu_wikiside_minimap), mm_w x mm_h palette
       indices at (mm_offx, mm_offy) of the 128 x 128 square, shrunk with the sidebar's `alp`; NULL
       when the ground did not resolve or the sidebar was refused (the minimap is the whitebox's) */
    const unsigned char* minimap;
    int               mm_w, mm_h, mm_offx, mm_offy;
    int               mm_rows;          /* the rows of the map it shows (tagpu_wiki_map_rows)  */
} WIKI3DSTAGE;

#define WIKI3D_MAXPIECE 256             /* TAGPU_PBMAXPIECE: the readers' piece bound            */

/* A unit type, resolved. `model` is NULL when it did not: its whitebox box is drawn.
   `hidden` is what its Create() hides (tagpu_cobscan_mask, the build ghost's rule): bit g set when
   node g of tagpu_model_walk's walk of `model` is hidden. `hides` is 1 with bits set, 0 when
   nothing is hidden (no script, no Create(), no hide), -1 when the script or the model is refused
   (then nothing is hidden either: every piece shows). */
typedef struct {
    char        name[WIKI_ID_MAX];
    const char* model;
    int         ok;
    int         hides;
    uint32_t    hidden[WIKI3D_MAXPIECE / 32];
    /* what Create() marks dont-cache (tagpu_cobscan_create_mask, TAGPU_COB_DONTCACHE), as
       `hidden` and with `uncaches` read as `hides`: a piece set here casts no structure shadow */
    int         uncaches;
    uint32_t    uncached[WIKI3D_MAXPIECE / 32];
    /* THE FBI'S FACTS the stage draws a unit by, read with the engine's integer rule:
       `mobile` unless BMcode is 0; `slant` -- the structure shadow's branch -- for a structure that
       is not a Digger [INFERRED: the unit's structure bit +0x110 0x20000000 follows BMcode 0, as
       tools/tascene takes it; tagpu_native.c `slant` tests that bit]; `shadow` unless NoShadow,
       and for a mobile unit unless CanHover or Floater (tagpu_native.c, the engine's FBI gates)
       or it takes `digsil`: a Digger with ZBuffer, whose finished composite has the depth plane
       (the builder 0x4586A0 gives one for unit +0x114 bit 0, the ZBuffer copy, 0x4586D6) that
       sends its blit down path B's digger branch, a silhouette cast without the TShadow bit or the
       CanHover/Floater test (tagpu_native.c `digSil`); `digger` for any Digger, whose bake puts
       its depth plane on the 0x7D base (tagpu_nanostage.h `tagpu_nanostage_on_base`). */
    uint8_t     mobile, slant, shadow, digsil, digger;
    /* ZBuffer: a depth plane on a finished unit, so its blit takes path B and
       draws its dont-cache pieces into a keyed scratch (tagpu_posedraw.h
       TAGPU_PD_SHADE_LIVE, _PAINT) */
    uint8_t     zbuffer;
    /* THE SCRIPT the wiki's COB host runs (tagpu_wikicob.h WIKICOBTYPE): the file's bytes, kept in
       the arena, NULL when the type has none or no model; and its posed model, `pieces` primitives
       in the order COB pieces drive them (tagpu_cobscan_posed: the engine's order for a new unit,
       then 0x45A950's swaps), each `visible` when it has three or more vertices (0x45AF1B).
       pieces 0 with a script: the swap refused the script or the model, which the host
       quarantines as it does a type with none. */
    const unsigned char* script;
    uint32_t    nscript;
    int         pieces;
    uint8_t     visible[WIKI3D_MAXPIECE];
    /* THE STAGE'S PIECE ORDER AGAINST THE POSED ONE: node g of tagpu_model_walk's walk (`nwalk`
       nodes, the order the stage bakes and draws) is posed primitive posed_of[g], -1 for a node
       the posed order does not hold. Set with `pieces`; the stage poses a unit only when its run
       has `nwalk` nodes, and bounds each entry by the unit's primitive count. */
    int         nwalk;
    int16_t     posed_of[WIKI3D_MAXPIECE];
    /* THE MODEL'S SHAPE (tagpu_wikicob.h WIKICOBTYPE), set with `pieces`: each posed primitive's
       node offset from its parent's in 16.16 as the arena holds it (X and Z negated, as the
       loader 0x4CB590 negates them), its parent's primitive index (-1 a root), and the model's
       height by 0x4CB5F0's rule, which the nano spray's target box rises to */
    int32_t     offset[WIKI3D_MAXPIECE][3];
    int16_t     parent[WIKI3D_MAXPIECE];
    int32_t     top;
    /* ITS SOUNDS (tagpu_wikisim.h WIKISNDTYPE), with its model only, as gfx.py gives a mesh one:
       its FBI's SoundCategory as def+0x20E holds it (0x42CC54..0x42CCB6: absent 0, else the first
       sound.TDF section whose name equals it without case, else its atoi), -1 for a category
       outside the file's sections -- the engine's read 0x47FD70 is unbounded, this one is not --
       and that section's variant count per kind (0x42F580) */
    int         sound_cat;
    int32_t     sound_count[WIKI_SND_KINDS];
    /* ITS DEATH'S SOUND, with its model only: the clip (WIKI3DSOUND.clip) of its ExplodeAs weapon's
       soundhit, -1 none (tagpu_wikiasset.c sound_load says the rule; gfx.py `death_wav` is its twin) */
    int         death_sound;
} WIKI3DUNIT;

/* THE SOUND THE STAGE PLAYS (tagpu_wikisound.c), read on the loader's thread with the models and
   immutable once published with them: the WAVs of every category a resolved unit has, for the
   kinds the wiki says (tagpu_wikisim.h, THE SOUND), and of the button sounds' allsound names.
   A WAV opens as `sounds\<name>.WAV` by 0x4290F0's path, the language's folder first, and is
   kept only as tagpu_wav.h's rule accepts it: a variant whose file is missing or refused is
   silent. tools/wiki/gfx.py `write_sounds` is the mockup's twin.
   BOUNDED: at most WIKI3D_CLIPS distinct files, WIKI3D_SNDCATS categories and WIKI3D_SNDVARS
   variants over them all; past a bound the rest is silent and the load says so. Each clip's
   samples are a copy in the arena. */
#define WIKI3D_CLIPS    256
#define WIKI3D_SNDCATS  64
#define WIKI3D_SNDVARS  4096
#define WIKI3D_CLIPNAME 256             /* allsound's `sound` is read into 0x100 bytes, a variant's
                                           WAV name into 0x40 (0x4C48C0)                         */
typedef struct {
    char                 name[WIKI3D_CLIPNAME];
    int                  channels, bits, rate, align;
    const unsigned char* data;
    uint32_t             bytes;
} WIKI3DCLIP;
/* a category: its sound.TDF section and, per kind, its variants var[first .. first + n), each a
   clip index or -1; n is at most the unit's count for the kind */
typedef struct {
    int index;
    int first[WIKI_SND_KINDS], n[WIKI_SND_KINDS];
} WIKI3DSNDCAT;
typedef struct {
    int                 ncategory;      /* sound.TDF's sections                                  */
    int                 ncat;
    const WIKI3DSNDCAT* cat;
    const int16_t*      var;
    int                 named[WIKI_NSNDNAME];   /* a clip index, -1 none                          */
    int                 nclip;
    const WIKI3DCLIP*   clip;
} WIKI3DSOUND;

typedef struct {
    int                nstage, nunit;
    const WIKI3DSTAGE* stage;
    const WIKI3DUNIT*  unit;
    const char*        report;          /* the JSON tagpu_wiki3d.dump writes, NUL-terminated     */
    /* the game's cursor each shape shows, by WIKI_CURSOR_* (tagpu_wikisim.h): a sequence of the
       player's <anims>\cursors.GAF in the engine's form (cursornormal, cursormove, cursornormal,
       cursorreclamate; arrow and build share one copy), or NULL when it did not resolve */
    const void*        cursor[WIKI_CURSOR_N];
    WIKI3DSOUND        sound;
    uint32_t           base;            /* the arena's address as its pointer fields hold it     */
    uint32_t           bytes;           /* the arena's bytes in use, from `base`                 */
} WIKI3D;

/* ---- THE MOD'S LEFT SIDEBAR ----------------------------------------------------------------------
   The running mod's sidebar as the wiki's stage draws it: its layout (WIKILAYOUT, tagpu_wikidata.h)
   and its art, read from the mod's files by the engine's rules. tools/wiki/gfx.py's side pack
   (`--side-only`) is the same resolution in Python, and tools/wiki/assetcheck.py holds the two
   equal per compat setup; research/notes/ingame-wiki.md, *The left sidebar on the stage*,
   describes it.

   WHAT IT READS, every file by the engine's path rule (the language's folder first, a 0-byte file
   missing, as 0x4BBC40 answers):
     - <units>\*.FBI, each by position (tagpu_guifile.h): [UNITINFO]'s UnitName, canstop, the
       display name and the cast rule's figures (below). A "unit type" is a UnitName some FBI
       declares, compared without case (0x488B10's _stricmp over def+0x20); the first file listed
       wins a name.
     - <gamedata>\sidedata.TDF: [SIDE0], [SIDE1], ... up to the first missing one (0x431A60), each
       its `name`, `nameprefix`, `intgaf` and `commander`; at most WIKI_SIDE_SIDES are kept.
     - <download>\*.TDF in the enumeration's order (0x42DCF0), each section with a UNITMENU an
       entry (UNITMENU, MENU, BUTTON, UNITNAME), MENU and BUTTON 0 when missing.
     - per side's cast type: the page probe of the def load (0x42D800..0x42D8CB) over
       <gui>\<NAME>0.GUI, <NAME>1.GUI, ..., the count raised by the type's download entries' MENU
       (0x42DF60..0x42DFB4), and every page: its own file, else that side's <prefix>DL.GUI
       (0x41AD61..0x41AD94 takes the prefix of the unit's owner, the player whose side the tutorial
       plays); each page's download fill (0x41ACE0); each side's <prefix>MAIN2.GUI and
       <prefix>GEN.GUI.
     - the pictures, by the spec's picture rule (decision 5): <anims>\<SCREEN>.GAF, then
       <anims>\<commongui>.GAF, then commongui's generic picture, for an order, tab or pager; for a
       build button, <anims>\<UNIT>_gadget.GAF, then <unitpics>\<UNIT>.PCX, else a labelled button.
       PANELSIDE of every side from its <anims>\<intgaf>.GAF; the minimap dots from <anims>\fx.GAF.
     - the resource bars (WIKIBARART below): frame 0 of PANELTOP and PANELBOT from the same
       <intgaf>.GAF (0x429870, 0x429F2B..0x429FE1); [SIDEn]'s fifteen bar rects, `energycolor`,
       `metalcolor` and `font` (0x431A60), the font from <fonts>\<font>.<fnt_ext>
       (0x431BCF..0x431BF1); the badge frames, <textures>\<logos>.GAF's <logos_seq> (0x4318C0);
       and the GUI colour table, guipal matched into the palette (0x4AC7D0), kept whole.
       A GAF is read by the archive's 64 KiB page, only the pages its lookups touch: Escalation's
       fx.GAF is 82 MB.
     - <palettes>\<palette>.PAL, .ALP and .SHD and <palettes>\<guipal>.PAL.
     - <features>\**\*.TDF in the enumeration's order, only while a bound cast's wreck is still
       sought: the first file holding the section its FBI's `corpse` names.

   THE CASTING: every layout side's answer to each of the wiki's casts (WIKICASTING,
   tagpu_wikidata.h), by gfx.py's cast rule (`side_casting`), which names no mod, reads no unit's
   Side and lists no unit. From the side's commander it walks the build menus breadth first; a
   menu is the unit types of a type's live build buttons on its numbered pages, read for that
   side as the layout reads them (the page probe, else <prefix>DL, the download fill, the greyed
   pass), without pictures. Each cast is then the first unit in that order, or the strongest on
   the builder's menu, that the FBI's own figures qualify: BMcode, Builder, WorkerTime,
   MaxVelocity, CanFly, MinWaterDepth, the footprint, the yard's G cells, ExtractsMetal,
   EnergyMake, EnergyUse, Weapon1 and TEDClass. What pins the rule: on the stock game it gives
   ARM exactly the types the wiki's entries author (tools/wiki/sidepacks.py `stock_identity`).
   Every cast's unit is distinct, since one unit in two casts binds two of an entry's defs to one
   type, which the binding refuses for every demo of the entry: a cast skips a unit already picked
   for an earlier cast in WIKI_CAST_* order. Tower, wall and solar, the last three, are drawn from
   one list and skip in that order (a tower that makes energy is the tower, not the solar too); the
   other casts' tests already exclude one another, and a last pass makes it a fact whatever the
   tests: a pick that repeats an earlier cast's is left unbound, with the reason. The commander
   is the walk's root itself, when it is mobile; it comes off no menu, so no other cast can take it.
   Each cast also carries the economy's figures (BuildCostMetal, BuildCostEnergy, EnergyUse,
   MetalMake, MetalStorage, EnergyStorage) and its wreck, the feature section its `corpse` names
   (corpse_read in the .c states the rule), none when the section is missing or breaks a feature
   record's bounds.
   Each cast's display name is the FBI's `<language>name`, else `name` (0x4C58A0 tries the
   language's key first, 0x42BFAC..0x42BFBB reads it into def+0x00), cut to 31 bytes (def+0x00 is
   0x20 bytes) and converted from Windows-1252 [INFERRED: the game's code page] to UTF-8, the
   UnitName when it is empty: DISASSEMBLED, and MEASURED 2026-10-28 with language=french (M5).
   The language is WIKI3DNAMES.language, 0x51FB50, which is the value 0x4C54F0 copies to
   0x51FDC0, the key prefix 0x4C58A0 reads.

   Format strings the engine builds these names with (`%s%d.GUI` 0x502838, `%sGEN.GUI` 0x50282C,
   `%sMAIN2.GUI` 0x509570, `%sDL` 0x502818, `_gadget` 0x509970, `PANELSIDE` 0x5033D4, `sidedata`
   0x503410) are this file's constants, DISASSEMBLED from the retail executable: a mod that
   patches one of them is not followed (none of the six compat setups does, the Q6 scout answer).

   WHERE THIS DEPARTS FROM THE ENGINE, each as gfx.py does (the two are compared, not the engine):
     - a build button that only commongui's generic picture would picture skips it and keeps the
       .GUI's rect (the engine would shrink a 64 x 64 slot to a 96 x 20 BUTTONS0 frame);
     - a download entry whose BUTTON + 4 is no gadget of its page is skipped and reported: THE
       ENGINE HAS NO BOUND THERE (0x41AE5E..0x41AE73 indexes ControlsAry with it unchecked);
     - a type with more numbered pages than WIKI_SIDE_PAGES keeps none (the page is unit+0x110 bits
       23..25), and the router then shows GEN for it;
     - a side's types are its bound casts' types that have pages, read with that side's prefix; a
       type whose pages are other files than another side's gets screens of its own, named
       <TYPE><page>@<side>.
   And where it departs from gfx.py: a cast whose unit WIKICASTDEF cannot hold -- a UnitName past
   WIKI_ID_MAX - 1 bytes or all digits, a figure of the world's that is not a finite number >= 0,
   an economy figure that is not finite, a BuildTime that is not above 0 -- is left unbound and
   reported, as gfx.py leaves a footprint past
   WIKI_FP_MAX: tagpu_wikidata_casting's bounds, which the simulation's binding rests on, then hold
   for every casting this file makes. No unit of the six compat setups' castings meets one.

   And two bounds gfx.py does not hold, each a refusal of the bars alone, with a report line: the
   fonts of all sides past WIKI_FNT_BYTES, and a sheet that the bars' and the badge's frames would
   take past WIKISIDE_SHEET_MAXH rows (the sheet is then packed without them). No compat setup
   meets either: their fonts are one 2700-byte console.FNT, their sheets under 3100 rows.

   ONE BLOCK, IMMUTABLE ONCE PUBLISHED AND NEVER FREED: the WIKISIDE, its sheet and its report are
   one allocation the loader fills alone before the store that publishes it (tagpu_wikiside_get).
   Every pointer in it points into it. Its layout has passed tagpu_wikilayout_check, and every frame
   rect in its art lies inside the sheet (checked before the store), so a composer that reads a
   frame through its rect never reads outside the block. */
#define WIKISIDE_SHEET_W    1024        /* the sheet's width; frames are packed in shelves        */
#define WIKISIDE_SHEET_MAXH 8192        /* a sheet taller than this refuses the sidebar           */
#define WIKISIDE_DOTS       32          /* radlogo frames kept, one per owner                     */
#define WIKISIDE_LABELS     16          /* a screen's labels (id 5) kept                          */
#define WIKISIDE_TEXT       128         /* a gadget's text, the engine's +0xB6 (0x80 bytes)       */

/* Where a button's picture came from, the spec's picture rule (section 2.3) step by step. */
enum {
    WIKISIDE_FROM_LABEL,                /* no picture: the stage draws a labelled button (ops)    */
    WIKISIDE_FROM_PAGE,                 /* its name in <anims>\<SCREEN>.GAF                       */
    WIKISIDE_FROM_COMMONGUI,            /* its name in <anims>\<commongui>.GAF                    */
    WIKISIDE_FROM_FALLBACK,             /* commongui's generic CHECKBOX/stagebuttnN/BUTTONS0      */
    WIKISIDE_FROM_DOWNLOAD,             /* <anims>\<UNIT>_gadget.GAF, the sequence <UNIT>         */
    WIKISIDE_FROM_UNITPICS              /* <unitpics>\<UNIT>.PCX, one frame, no key               */
};

/* A frame of the sheet: the w x h pixels at (sx, sy), palette indices. (hx, hy) is the hotspot
   the blit subtracts from its point; 0 for a button's frames, because GUI_ButtonDraw 0x4A5F40
   adds the hotspot back (0x4A6188..0x4A61BE) so a button's frame lands with its top left on the
   gadget's corner. A frame with sub-frames is composed into its own w x h box as CopyGafToContext
   0x4B7F90 draws it (each layer at the point minus its own hotspot). */
typedef struct { int sx, sy, w, h, hx, hy; } WIKISIDEFRAME;

/* A button's picture; pic[i] of a screen belongs to the layout screen's gadget[i]. */
typedef struct {
    int           from;                 /* WIKISIDE_FROM_*                                       */
    int           nframe;               /* 0 a label; 1 one frame (every state shows frame 0 but
                                           pressed, for which the engine draws NO picture:
                                           0x4B7F30 returns none past the count, 0x4A6176 skips);
                                           3 the frames below                                     */
    WIKISIDEFRAME frame[3];             /* at rest; pressed or the current tab; greyed -- as
                                           GUI_ButtonDraw picks them over the sequence: base,
                                           base + 1, and the last frame for attribs 0x100, else
                                           min(base + 2, n - 1), each clipped to the sequence   */
    int           key;                  /* the transparent index of frame 0, -1 none (a PCX)     */
    int           attribs;              /* the gadget's: 0x100 the last frame is the greyed one;
                                           0x80 or 0x100 the greyed tint is not drawn            */
    char          text[WIKISIDE_TEXT];  /* a label's text (the unit, or the gadget's name); the
                                           gadget's own text for a generic commongui picture    */
} WIKISIDEPIC;

typedef struct { int x, y, w, h; char text[WIKISIDE_TEXT]; } WIKISIDELABEL;

/* A screen's art, parallel to the layout's screen of the same index. */
typedef struct {
    int           has_panel;
    WIKISIDEFRAME panel;                /* drawn once with its top left at (-hx, screen.y - hy),
                                           clipped to the screen (0x4B0230 with one frame); a
                                           many-framed BackTile is composed here into one frame,
                                           the 3 x 3 nine-slice the engine tiles it as. Without
                                           one the engine fills the panel with a GUI colour this
                                           block does not carry                                  */
    int           panel_key;
    WIKISIDEPIC   pic[WIKI_SIDE_GADGETS];
    int           nlabel;               /* its labels (id 5), which nothing fills         */
    WIKISIDELABEL label[WIKISIDE_LABELS];
} WIKISIDESCREEN;

/* THE RESOURCE BARS' ART of one layout side, as 0x431A60 reads [SIDEn] into RaceSideData and
   0x429870 the side's PANELTOP and PANELBOT (research/notes/ingame-wiki-replay-plan.md, *What R0
   found*; tagpu_wikibar.h draws it). The rects are sidedata's {x1; y1; x2; y2} sub-sections in
   frame pixels, read with the engine's atoi; TOTALUNITS and TOTALTIME are read and never drawn. */
#define WIKI_FNT_BYTES  65536           /* every side's font, each file once                      */
#define WIKI_LOGOS      32              /* badge frames kept; a longer sequence gives no badge    */
#define WIKI_FNT_ROWS   32              /* a font's rows and a glyph's width at most              */
#define WIKIBAR_COORD_LO (-1024)        /* a rect coordinate's bounds: the composer clips what    */
#define WIKIBAR_COORD_HI 4096           /*   lands outside its picture                            */
typedef struct { int16_t x1, y1, x2, y2; } WIKIBARRECT;
enum { WB_LOGO, WB_ENERGYBAR, WB_ENERGYNUM, WB_ENERGYMAX, WB_ENERGY0, WB_METALBAR, WB_METALNUM,
       WB_METALMAX, WB_METAL0, WB_TOTALUNITS, WB_TOTALTIME, WB_ENERGYPRODUCED, WB_ENERGYCONSUMED,
       WB_METALPRODUCED, WB_METALCONSUMED, WB_N };
typedef struct {
    WIKISIDEFRAME top, bot;             /* frame 0 of PANELTOP / PANELBOT, in the sheet; each
                                           drawn with its top left at its point whatever its
                                           hotspot (0x467A20 adds it back)                      */
    int           top_key, bot_key;     /* their transparent indices                             */
    WIKIBARRECT   rect[WB_N];           /* each x1 <= x2, y1 <= y2, inside WIKIBAR_COORD_*       */
    uint8_t       ecol, mcol;           /* energycolor, metalcolor: palette indices              */
    uint32_t      font_off, font_len;   /* the side's .FNT image: fnt[font_off .. + font_len),
                                           checked whole at load (tagpu_wikiasset.c fnt_ok)       */
} WIKIBARART;

typedef struct WIKISIDE {
    WIKILAYOUT     layout;              /* checked by tagpu_wikilayout_check                      */
    const unsigned char* sheet;         /* sheet_w x sheet_h palette indices                      */
    int            sheet_w, sheet_h;
    unsigned char  pal[256 * 4];        /* <palette>.PAL as RGBA, alpha 255                       */
    /* PANELSIDE of each layout side (index-aligned with layout.side): frame 0 of its <intgaf>'s
       PANELSIDE, drawn with its top left at (0, 0) whatever its hotspot: 0x467D70 passes the
       hotspot as the point (0x467E30..0x467E3C). has_panelside[k] 0 for a side with none. */
    int            has_panelside[WIKI_SIDE_SIDES];
    WIKISIDEFRAME  panelside[WIKI_SIDE_SIDES];
    int            panelside_key[WIKI_SIDE_SIDES];
    int            nradlogo;            /* fx.GAF's radlogo, frame k for owner k (0x466DC0)       */
    WIKISIDEFRAME  radlogo[WIKISIDE_DOTS];
    int            has_high;            /* radlogohigh frame 0, over the unit under the pointer   */
    WIKISIDEFRAME  high;
    int            dot_key;
    int            unexplored, box;     /* the GUI colour table's entries 0 (unexplored fog,
                                           0x466C20) and 0x0E (the camera box, 0x466B70): guipal
                                           matched into the palette (0x4AC7D0); -1 without
                                           guipal.PAL, where the mockup's read() takes 0          */
    unsigned char  seen[256];           /* the explored-but-unseen remap (0x4BAD30)              */
    int            has_greyed;          /* the tint over a greyed button: the grey remap then the */
    unsigned char  greyed[256];         /*   box shader at level -20 (0x4A699B..0x4A69BA); none
                                           without a 32-row <palette>.SHD: drawn untinted         */
    unsigned char  alp[65536];          /* the 2:1 shrink's table, <palette>.ALP or generated
                                           (0x42E140, 0x4BA750); T[row * 256 + col]              */
    WIKISIDESCREEN screen[WIKI_SIDE_SCREENS];
    /* THE CASTING of each layout side, index-aligned with layout.side (the header's THE CASTING).
       Every bound cast holds tagpu_wikidata_casting's bounds: a type of 1..WIKI_ID_MAX - 1 bytes,
       not all digits, upper-case as the layout's build buttons spell it; a title below
       WIKI_TITLE_MAX bytes of UTF-8; a footprint of 1..WIKI_FP_MAX a side with its G cells inside
       it; every figure of the world's finite and >= 0, the build time above 0, and the economy's
       finite (a game holds them to its bounds, tagpu_wikidata_cast_economy); a wreck within a
       feature record's bounds. */
    WIKICASTING    casting[WIKI_SIDE_SIDES];
    /* sidedata's side s -- the byte the engine keeps at PlayerInfo+0x95 -- as a layout side:
       side_of_engine[s] is the index into layout.side and casting, or -1 for a side with no MAIN2
       and GEN screens or none at s. A reader holds s below WIKI_SIDE_SIDES before it indexes:
       sidedata's sides past it are not read. */
    int            side_of_engine[WIKI_SIDE_SIDES];
    /* THE RESOURCE BARS of each layout side, index-aligned with layout.side: has_bar[k] 0 for a
       side whose art failed a bound (the stage draws whitebox strips). The fonts every side's
       font_off/font_len point into are `fnt`; a reader holds a side below layout.nside. */
    int            has_bar[WIKI_SIDE_SIDES];
    WIKIBARART     bar[WIKI_SIDE_SIDES];
    unsigned char  fnt[WIKI_FNT_BYTES];
    /* the badge: frame c of the logos sequence for colour c, nlogo of them (0..WIKI_LOGOS). THE
       ENGINE HOLDS NO BOUND on c (record 10's colour 10 crashed at 0x4C74C7,
       research/notes/engine/recorder.md); a reader holds c below nlogo. */
    int            nlogo;
    WIKISIDEFRAME  logo[WIKI_LOGOS];
    int            logo_key[WIKI_LOGOS];
    /* THE GUI COLOUR TABLE main+0xDCB, guipal matched into the palette (0x4AC7D0); has_gui 0
       without guipal.PAL, and then no bar is drawn */
    int            has_gui;
    uint8_t        gui[256];
    const char*    report;              /* the JSON tagpu_wikiside.json holds, NUL-terminated     */
} WIKISIDE;

/* ---- THE TECH TREE'S DATA (research/notes/ingame-wiki.md, *The tech tree entry*;
   tools/wiki/gfx.py `tech_pack` is its twin, tools/wiki/assetcheck.py --side pairs the two) ----
   Every side of sidedata whose commander has an FBI: its walk from the commander over the build
   menus exactly as the sidebar reads them with that side's prefix (the cast rule's walk, taken to
   its end), and each walked unit's menu. Each unit walked by any side once, with the figures the
   tree and the unit panel show, and its picture: its build button's on the first menu of the walk
   that holds it, by the sidebar's rule (the page's bank or commongui, the download picture, the
   <unitpics> PCX), and the PCX alone for a unit on no button.
   ONE BLOCK, IMMUTABLE ONCE PUBLISHED AND NEVER FREED (the native test frees it). Every index in it
   is one the load made and is bounded by the count beside it: a side's `first` + `norder` is within
   `norder` of the block, an order entry's `mfirst` + `mcount` within `nmenu`, every unit index
   below `nunit`, every picture's `off` + w * h within `npx`, every slot's `weap` -1 or below
   `nweap`, every weapon's `vs` + `nvs` within `nvs` of the block. */
#define WIKITECH_NAME    32             /* a UnitName or a weapon's id, as the def's 0x20 bytes     */
#define WIKITECH_TITLE   32             /* a display name's code-page bytes: def+0x00's 0x20        */
#define WIKITECH_DESC    256            /* a description's code-page bytes and the terminator       */
#define WIKITECH_WNAME   64             /* a weapon's name                                         */
#define WIKITECH_WEAPONS 3              /* Weapon1..3                                              */
#define WIKITECH_SIDES   WIKI_SIDE_SIDES
#define WIKITECH_UNITS   4096           /* units walked over every side: the order's uint16 index   */
#define WIKITECH_PIC     256            /* a picture's side at most                                */
#define WIKITECH_CATS    128            /* a category list's bytes and the terminator               */

/* A WEAPON's section of <weapons>\*.tdf as the unit panel's cards read it (weapons.js `read`; gfx.py
   `tech_weapons` holds every key, these are the ones the cards show). A number is gfx.py's `strtod`
   of the key's value (weapons.js `num`), 0 for a missing key; `damage` and `range` are atoi's. Each
   WTW_ bit is its key's number other than 0; the WTW_HAS_ bits say the key is given at all. */
enum {
    WTW_INTERCEPTOR = 1u << 0, WTW_PARALYZER = 1u << 1, WTW_COMMANDFIRE = 1u << 2, WTW_STOCKPILE = 1u << 3,
    WTW_TOAIR = 1u << 4, WTW_WATER = 1u << 5, WTW_DROPPED = 1u << 6, WTW_VLAUNCH = 1u << 7,
    WTW_BEAM = 1u << 8, WTW_BALLISTIC = 1u << 9, WTW_SELFPROP = 1u << 10, WTW_GUIDANCE = 1u << 11,
    WTW_TRACKS = 1u << 12, WTW_NOEXPLODE = 1u << 13, WTW_UNITSONLY = 1u << 14, WTW_BURNBLOW = 1u << 15,
    WTW_TARGETABLE = 1u << 16, WTW_TURRET = 1u << 17,
    WTW_HAS_EDGE = 1u << 24, WTW_HAS_TOLERANCE = 1u << 25, WTW_HAS_ACCURACY = 1u << 26, WTW_HAS_SPRAY = 1u << 27
};
#define WIKITECH_TRAITS 17              /* WTW_INTERCEPTOR .. WTW_TARGETABLE: weapons.js TRAITS' keys, in order */

typedef struct {
    char     name[WIKITECH_WNAME];      /* the section's name=, else its own name                   */
    int32_t  range, damage;             /* atoi of range= and [DAMAGE] default=                     */
    uint32_t flags;                     /* WTW_*                                                    */
    double   burst, burstrate, reload, aoe, edge, velocity, turnrate, flight;
    double   eshot, mshot, metal, energy;          /* energypershot, metalpershot; stockpile's metal, energy */
    double   tolerance, accuracy, spray, coverage, fire;
    uint32_t vs, nvs;                   /* its damage against particular units: vs[vs .. vs + nvs)  */
} WIKITECHWEAP;

/* one entry of a weapon's [DAMAGE] section other than `default`: a walked unit and the damage dealt
   to it. A weapon's entries are those whose damage is not its default's, most damage first, entries
   of one damage in the section's order (weapons.js `read` `vs`, less the units no side walks). */
typedef struct { uint16_t unit; int32_t damage; } WIKITECHVS;

typedef struct {
    char    id[WIKITECH_NAME];          /* the FBI's key, trimmed; empty: none                      */
    int8_t  slot;                       /* 0..2 Weapon1..3, -1 a death explosion                    */
    int32_t weap;                       /* its section, an index of `weap`; -1 none has the id      */
} WIKITECHWEAPON;

typedef struct {
    char          name[WIKITECH_NAME];  /* UnitName as its FBI spells it                            */
    unsigned char title[WIKITECH_TITLE];/* the display name's code-page bytes, NUL-terminated;
                                           empty: the name                                          */
    unsigned char desc[WIKITECH_DESC];  /* Description's code-page bytes, NUL-terminated           */
    uint8_t       structure, mobile, builder, canfly, water, cloaked, stealth, hidedamage;
    int8_t        level;                /* the category's first LEVELn, -1 none                     */
    int32_t       fx, fz;               /* the footprint, the engine's atoi saturated to int32      */
    int32_t       health, sight, radar; /* MaxDamage (saturated), Sight/RadarDistance (a word)      */
    double        metal, energy, buildtime, speed, workertime;
    double        energymake;           /* EnergyMake less EnergyUse                               */
    double        metalmake, extracts, mstore, estore;
    int32_t       nweapon;
    WIKITECHWEAPON weapon[WIKITECH_WEAPONS];           /* Weapon1..3 given, in slot order           */
    WIKITECHWEAPON death[2];            /* ExplodeAs, SelfDestructAs                                */
    char          badtarget[4][WIKITECH_CATS];         /* BadTargetCategory, WPri_, WSec_, WTer_ ...  */
    double        armour;               /* DamageModifier, gfx.py `strtod`                          */
    int8_t        aims;                 /* bit i: its script names Aim{Primary,Secondary,Tertiary}
                                           (gfx.py AIM_SCRIPTS); -1 it has no script the engine reads */
    int32_t       pic;                  /* its picture, an index of `pic`; -1 none                  */
} WIKITECHUNIT;

typedef struct {
    int32_t w, h;                       /* 1..WIKITECH_PIC each                                     */
    int32_t tkey;                       /* its transparent index, -1 none                          */
    uint32_t off;                       /* its w * h palette indices at px + off, row-major          */
} WIKITECHPIC;

typedef struct {
    char     name[WIKI_SIDE_NAME], prefix[WIKI_SIDE_NAME];
    int32_t  commander;                 /* a unit index: the walk's first entry                     */
    uint32_t first, norder;             /* its walk: order[first .. first + norder)                 */
} WIKITECHSIDE;

typedef struct WIKITECH {
    int32_t             nside;
    WIKITECHSIDE        side[WIKITECH_SIDES];
    int8_t              of_engine[WIKITECH_SIDES];  /* the engine's side index (sidedata.tdf's) ->
                                           its side here; -1 a side the load refused             */
    uint32_t            norder, nmenu;
    const uint16_t*     order;          /* every side's walk, a unit index each                     */
    const uint32_t*     mfirst;         /* index-aligned with `order`: its menu's first entry ...   */
    const uint16_t*     mcount;         /* ... and its length, 0 when it has none                   */
    const uint16_t*     menu;           /* the menus' unit indices, in (page, gadget) order         */
    int32_t             nunit;
    const WIKITECHUNIT* unit;
    int32_t             nweap;
    const WIKITECHWEAP* weap;           /* every weapon a unit's slot or death names               */
    uint32_t            nvs;
    const WIKITECHVS*   vs;
    int32_t             npic;
    const WIKITECHPIC*  pic;
    uint32_t            npx;
    const unsigned char* px;
    unsigned char       pal[256 * 4];   /* <palette>.PAL as RGBA, alpha 255                          */
    const char*         report;         /* the load's JSON report, NUL-terminated                    */
} WIKITECH;

/* The tech tree's load, on the calling thread, over `vfs` opened on `in`'s sources: the block, or
   NULL when there is no tree (no palette, no sidedata, no side whose commander has an FBI, a bound
   passed, memory). `*report` as tagpu_wikiside_load's. One allocation; the DLL never frees it. */
const WIKITECH* tagpu_wikitech_load(const WIKI3DIN* in, TAGPU_VFS* vfs, char** report);

/* The sidebar's load, on the calling thread, over `vfs` opened on `in`'s sources: the block, or
   NULL when the sidebar is refused (no sidedata, no side with MAIN2 and GEN screens, no palette, a layout tagpu_wikilayout_check refuses, a sheet past WIKISIDE_SHEET_MAXH, memory).
   `*report` gets the report either way, malloc'd, or NULL when memory ran out; the block keeps its
   own copy. The block is one allocation; the DLL never frees it, the native test frees it. */
const WIKISIDE* tagpu_wikiside_load(const WIKI3DIN* in, TAGPU_VFS* vfs, char** report);

/* THE MINIMAP PICTURE the engine generates for a map with no TNT picture (0x466780), over a
   resolved stage's map of its ground's top `rows` rows: the map's extent W x H (cells x 16), not
   the engine's scroll extent, which would cut the stage's bottom rows off; the long side 126 pixels, the short one trunc(126 * short
   / long), centred on the short axis. A 2w x 2h surface sampled from the tiles, shrunk 2:1 by
   0x4B95A0 through `alp`: out = T[T[a][b]][T[c][d]], a, b the top pair and c, d the bottom pair.
   Writes w * h indices to `out` (at most 126 * 126) and the geometry; 0 when the stage has no
   resolved ground, odd cells, or `rows` odd or past its ground. Pure. */
int tagpu_wikiside_minimap(const WIKI3DSTAGE* st, int rows, const unsigned char* alp, unsigned char* out,
                           int* w, int* h, int* offx, int* offy);

#ifdef _WIN32
/* The load, started once on a thread of its own with `in`, which it takes and frees; later calls
   free `in` and return. The game thread, at the wiki's first open or at the parity check's
   trigger (tagpu_wiki.check), whichever comes first. The thread loads the sidebar
   first and publishes it (tagpu_wikiside_get), then the 3D assets (tagpu_wiki3d_get). */
void          tagpu_wikiasset_start(WIKI3DIN* in);

/* THE SIDEBAR'S PUBLICATION. WIKISIDE_PENDING until the loader has decided, then for good either
   WIKISIDE_READY with `*out` the block, or WIKISIDE_REFUSED (the sidebar is refused, the loader
   could not start, or the sources did not open): the wiki then uses the fixture layout.
   ORDERING: the block is written whole before the one interlocked store that publishes it, and
   this read is an interlocked one, a full barrier, so every byte read through `*out` after a
   WIKISIDE_READY was written before that store. The sidebar is published BEFORE the 3D assets
   are loaded, so a reader that waits for this answer before it starts a demo never starts one on
   a layout that arrives later. Any thread; the block is never written or freed after. */
enum { WIKISIDE_PENDING, WIKISIDE_READY, WIKISIDE_REFUSED };
int           tagpu_wikiside_get(const WIKISIDE** out);

/* THE TECH TREE'S PUBLICATION, as the sidebar's (WIKISIDE_*): PENDING until the loader, after the
   3D assets, has decided; then READY with `*out` the block, or REFUSED for good. ORDERING as
   tagpu_wikiside_get's. Any thread; the block is never written or freed after. */
int           tagpu_wikitech_get(const WIKITECH** out);

/* The tech tree refused for good when no loader thread will ever run (the game thread could not
   make its input): stored only over nothing published, by an interlocked compare, so a load that
   did run keeps its answer. Any thread. */
void          tagpu_wikitech_refuse(void);

/* The published load, or NULL while it runs and for good when it failed before publishing (the
   log says why). Any thread; immutable once returned and never freed. */
const WIKI3D* tagpu_wiki3d_get(void);

/* The stage demo `demo` of entry `e` plays on -- its `on` scene; the first scene for -1 or any
   index that is not one of the entry's demos -- or NULL when `w` holds none. Any thread: `w` and
   `e` are immutable. */
const WIKI3DSTAGE* tagpu_wiki3d_stage(const WIKI3D* w, const WIKIENTRY* e, int demo);

/* THE LOAD'S ANSWER, as the sidebar's (WIKISIDE_*): PENDING while the loader runs, READY with
   `*out` the load, or REFUSED for good when it failed. PENDING too before the load is started
   (tagpu_wikiasset_start, which publishes REFUSED if its thread cannot start). The wiki starts no demo
   before it, so a demo's units have their scripts from its first tick or never. ORDERING as
   tagpu_wikiside_get's: one interlocked store publishes the answer, and this read is interlocked. */
int           tagpu_wiki3d_answer(const WIKI3D** out);

/* TRIGGER: `tagpu_wiki3d.dump` in the game's folder writes the report to `tagpu_wiki3d.json` once
   the load is published (until then the trigger waits), and the sidebar's to `tagpu_wikiside.json`
   when it was published. The game thread, from the wiki's fill. */
void          tagpu_wikiasset_poll(void);
#endif

/* The load itself, on the calling thread, into an arena at `base` of `cap` bytes whose pointer
   fields hold `base32` + offset: the DLL passes its reserved block and its own address; the native
   test passes host memory and a stand-in address, since its pointers are not 32-bit. `commit`
   makes the block usable up to `upto` bytes and answers how far it now is, 0 when it cannot; NULL
   when the whole block already is. `vfs` is the sources opened on `in`, or NULL to open them here.
   `side` is the published sidebar, or NULL for none: its `alp` makes each resolved stage's minimap
   picture, and its castings add their types to the unit types (tools/wiki/gfx.py `stage_types`). Returns the WIKI3D, which lies inside the arena past its first bytes, or NULL
   when not even the report fit. */
const WIKI3D* tagpu_wiki3d_load(const WIKI3DIN* in, TAGPU_VFS* vfs, const WIKISIDE* side, unsigned char* base,
                                uint32_t base32, uint32_t cap, uint32_t (*commit)(unsigned char* base, uint32_t upto));

/* THE TECH TREE'S MODELS: every unit of `t` (every side's) resolved as tagpu_wiki3d_load resolves a
   stage's unit types -- its FBI, model, script, hides and posed order, its textures searched in
   the bank and bound -- into an arena of its own at `base`, on the same terms: every pointer in it
   points inside it, and it is immutable and never freed once published. A WIKI3D with no stages,
   cursors or sound, `unit` in `t->unit`'s order (unit i is t->unit[i]'s; a type that did not
   resolve has model NULL and draws nothing); its report lists the units as the 3D load's does.
   NULL when `t` is NULL or not even the report fit. */
const WIKI3D* tagpu_wikitech3d_load(const WIKI3DIN* in, TAGPU_VFS* vfs, const WIKITECH* t, unsigned char* base,
                                    uint32_t base32, uint32_t cap, uint32_t (*commit)(unsigned char* base, uint32_t upto));

/* ITS PUBLICATION, as the tech tree's (WIKISIDE_*): PENDING until the loader, after the tech tree,
   has decided; then READY with `*out` the block, or REFUSED for good (no tech tree, no address
   space, the sources did not open). ORDERING as tagpu_wikiside_get's. Any thread; never written or
   freed after. */
int           tagpu_wikitech3d_get(const WIKI3D** out);

#endif
