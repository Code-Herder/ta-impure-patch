#ifndef TAGPU_MODCAT_H
#define TAGPU_MODCAT_H
/* tagpu_modcat -- what a mod's entry in the catalog says (mods/catalog.json, written by
   tools/modpack/modpack.py and embedded as MODPAK; research/notes/mod-manager-plan.md).

   Pure C99 and the C library, so tools/modpack/test_modpack.py compiles it natively. */
#include <stddef.h>
#include "tagpu_modtar.h"

#define MODCAT_REASON 120

/* A mod's game rules: what the simulation does under it, the same for every player, whom nothing here lets choose. Every
   mod's entry names each one, so a mod that does not play by a rule says so (research/notes/tadr-port/mod-rules.md). */
typedef struct {
    int proportional_repair;    /* repair and HealTime regen in proportion to the builder's WorkerTime, as Escalation's TADR */
    int share_guard;            /* structure shares rate-limited, `.take` refused for a player whose commander is dead     */
    int air_wrecks_fall;        /* a wreck made in the air over land falls to the ground                                    */
    int offmap_air_margin;      /* tiles past the map's edge in which aircraft can still be seen, aimed at and hit; 0 none */
} MODGAME;

#define MODRULES_MARGIN_MAX 32

/* A mod's play options: whether it allows each and what its default is. A reason says why one is
   off, for the player. An option a mod does not allow is held at its default: off for the two
   resource options, whose default must then be off, and the mod's own binding for mega_map_wheel,
   which says which wheel engages the mega map ("wheel" or "ctrl+wheel"). */
typedef struct {
    int  manual, radius, maximum;       /* resource_snapping: allowed, default and most radius */
    int  quick, quick_default;          /* quick_build: allowed, default                        */
    int  wheel, wheel_default;          /* mega_map_wheel: allowed, default (1 the plain wheel) */
    char manual_reason[MODCAT_REASON];
    char quick_reason[MODCAT_REASON];
    char wheel_reason[MODCAT_REASON];
    MODGAME game;
} MODRULES;

#define MODRULES_RADIUS_MAX 8

/* Mod `id`'s options and rules from the catalog text. 1 with `out` filled, 0 when no entry names it,
   -1 with the reason in `err` when its options are missing or out of range: a radius beyond
   MODRULES_RADIUS_MAX, a default above its maximum, a wheel default that is neither "wheel" nor
   "ctrl+wheel", a resource option off with a default that is not, or an option off with no reason
   given; or when a rule is missing, not true or false, or a margin outside 0..MODRULES_MARGIN_MAX. */
int tagpu_modcat_rules(const char* catalog, size_t n, const char* id, MODRULES* out, char* err, size_t errn);

/* 1 when mod `id`'s `hide` list names the archive `name`, without case. */
int tagpu_modcat_hidden(const char* catalog, size_t n, const char* id, const char* name);

/* A mod's `memory`: what its exe needs of the large-address bit (tagpu_modmem.h). */
enum { MODCAT_MEMORY_LEAVE, MODCAT_MEMORY_4GB, MODCAT_MEMORY_BIT_OFF };

/* What the Mods screen says of a mod: UTF-8, each cut to its array. */
typedef struct {
    char name[48], author[48], version[32], summary[400];
    int  is_mutator;
    int  memory;                /* MODCAT_MEMORY_* */
    int  hosted;                /* the entry names its download place: its base_url */
    char base[32];              /* a mutator's base mod, "none" for the folder's own game */
} MODABOUT;

/* Mod `id`'s entry for the screen. 1 with `out` filled, 0 when no entry names it. */
int tagpu_modcat_about(const char* catalog, size_t n, const char* id, MODABOUT* out);

/* 64 lower-case hex digits and the end of the text into `out`; 0 for anything else. */
int tagpu_modcat_hash(const char* text, uint8_t out[32]);

/* A package of a mod, as the catalog declares it: where to fetch it and what the download and each file in it must be. */
typedef struct {
    char*        url;
    uint32_t     size;
    uint8_t      sha256[32];
    MODTAR_FILE* files;
    int          nfiles;
} MODPKG;

typedef struct {
    char*   id;
    char*   version;
    char*   base_url;           /* the entry's own: where its relative package URLs resolve, "" when it names none */
    MODPKG* packages;
    int     npackages;
    int     is_mutator;         /* its package is one archive: no recipe runs */
} MODINSTALL;

/* What it takes to install mod `id`. 1 with `out` filled, for tagpu_modcat_install_free; 0 with the reason in `err`
   when no entry names it or the entry is not one to act on: an id that is not a plain name, no version, no package, a hash that
   is not 64 hex digits, a size past 2 GB, or a file whose path tagpu_modtar would refuse. */
int  tagpu_modcat_install(const char* catalog, size_t n, const char* id, MODINSTALL* out, char* err, size_t errn);
void tagpu_modcat_install_free(MODINSTALL* m);

/* `fn` with each entry's id that is a plain name; 0 when the catalog does not parse. */
int  tagpu_modcat_each_id(const char* catalog, size_t n, void (*fn)(void* ctx, const char* id), void* ctx);

/* ---- a mutator ----------------------------------------------------------------------------------

   Game files layered over one base mod, ahead of everything it mounts. Every path here has '\\' for its
   separators, as the engine's own lookup splits at (0x4BB4E0); the catalog spells them with '/'. */
#define MODCAT_PATH 96

typedef struct {
    char    path[MODCAT_PATH];
    int     replaces;           /* the base holds this path, and `sha` is that file's when packed */
    uint8_t sha[32];
} MODMUTFILE;

typedef struct {
    char        id[32], base[32];
    MODMUTFILE* files;
    int         nfiles;
    char      (*hides)[MODCAT_PATH];    /* the base's files it takes away */
    int         nhides;
} MODMUTATOR;

/* A file a mod's package holds different bytes of from its drop-in folder, and the game finds the same in: settle_places renames a section so the engine's
   order reaches the drop-in's winners. The fingerprint counts `here` as `dropin`, so one mod has one print however it is installed. */
typedef struct {
    char    path[MODCAT_PATH];
    uint8_t here[32], dropin[32];
} MODSAMEAS;

/* Mod `id`'s, malloc'd, with the count in `count`. NULL with none, or if any of them is one nothing here could act on. */
MODSAMEAS* tagpu_modcat_same_as(const char* catalog, size_t n, const char* id, int* count);

/* Mutator `id`, for tagpu_modcat_mutator_free. 1 with `out` filled, 0 when no entry names it, it is no mutator, or a
   path or hash in it is one nothing here could act on: too long, unsafe, or with a character a profile's key cannot hold. */
int  tagpu_modcat_mutator(const char* catalog, size_t n, const char* id, MODMUTATOR* out);
void tagpu_modcat_mutator_free(MODMUTATOR* m);

/* The same path as the engine's lookup takes it: without case, '/' and '\\' alike. */
int  tagpu_modcat_same_path(const char* a, const char* b);

/* The file the base answers for a path: 1 with its SHA-256, 0 when it holds none. */
typedef int (*MODCAT_HASH)(void* ctx, const char* path, uint8_t out[32]);

/* Every file `m` replaces that the base no longer holds as it was packed against: into `out`, up to `max`; returns how many
   there are, the first being the one a verdict names. New files and hides are not checked. */
int  tagpu_modcat_stale(const MODMUTATOR* m, MODCAT_HASH hash, void* ctx, char (*out)[MODCAT_PATH], int max);
/* The first path two mutators of one base cannot both have, or NULL: a file both carry, or one's file the other hides. */
const char* tagpu_modcat_clash(const MODMUTATOR* a, const MODMUTATOR* b);

#endif
