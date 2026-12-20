#ifndef TAGPU_SETTINGS_H
#define TAGPU_SETTINGS_H
/* tagpu_settings -- the player's settings store, `impure.cfg` beside TotalA.exe.
   Design: renderers.md 2.10b.

   ONE STORE, AND THE MENU IS ITS ONLY WRITER. Every row of the render-options
   screens reads its value from here and writes it back here; nothing on those
   screens persists through the registry or a lever file.

   PRECEDENCE, per setting, and every consumer asks in this order:
     1. a LEVER -- the setting's own file (`tagpu_ss.off`, a key inside
        `tagpu_classicpp.cfg`, ...). The consumer owns that test; the menu
        greys a row a lever holds.
     2. this store -- `tagpu_settings_get` answers 1.
     3. the consumer's compiled default -- `tagpu_settings_get` answers 0.
   With `tagpu_defaults.off` (every tacli control launch) the store has no say
   and `tagpu_settings_get` always answers 0 -- except for the window's
   PLACEMENT and PRESENTATION -- display mode, vsync and windowed frame --
   which `tagpu_settings_placement` and `tagpu_settings_window` answer
   under every launch: the store is the only thing that places a window or
   says how it presents, and tacli writes those keys before every launch.
   The seats' AI choice is the other exception: `tagpu_settings_seatai`,
   `tagpu_settings_seatrush` and `tagpu_settings_netai` answer under every launch, as the engine's own
   SKIRMISH registry keys are honoured under every launch.

   THREADS. Every value a consumer reads is an aligned LONG, written by
   InterlockedExchange and BOUNDED against its key's own table on every read,
   so a racing read returns the old value or the new one and never an index
   nobody validated. `tagpu_settings_gen` is bumped AFTER the value, so a
   reader that caches can compare it. The strings -- the GPU name, the
   window frame, the keys another build wrote -- are written and serialised
   only under one lock; the monitor names are immutable after attach.

   WHO WRITES THE FILE. While the game runs, only the render thread
   (`tagpu_settings_flush`, from `tagpu_menu_present` on either lane): TA is
   lockstep, and a disk write on the game thread is an unbounded stall. At
   attach and at exit, when nothing is in lockstep, the loader and the exiting
   thread write it too (the first-run defaults, `tagpu_settings_final`). */

typedef enum {
    TS_STYLE,       /* TS_STYLE_*                                         */
    TS_ASSETS,      /* 0 | 1                                              */
    TS_LIGHT,       /* 0 | 1                                              */
    TS_SHADOWS,     /* TAGPU_SHADOWS_OFF | TAGPU_SHADOWS_HARD             */
    TS_SHADOWRES,   /* 512 | 1024 | 2048 | 4096                           */
    TS_SS,          /* 1 | 2                                              */
    TS_FPS,         /* 0 | 1: the frame-rate readout                      */
    TS_HUDSCALE,    /* -1 off | 0 auto | 100 150 200 300 400              */
    TS_DISPLAY,     /* 0 window | 1 fullscreen (borderless)               */
    TS_MONITOR,     /* -1 none chosen | an index into the registered list */
    TS_GAMMA,       /* 0..20, the engine's own Gamma scale (12 = factor 1.0)  */
    TS_RESOLUTION,  /* 0 native | TS_RES(w, h): the in-game screen size       */
    TS_MIXING,      /* 8 | 16 | 24 | 32: sounds the engine plays at once      */
    TS_EDGE,        /* 1 mirror | 0 black: what the view shows past the map   */
    TS_VSYNC,       /* 1 | 0: present on the display's vertical blank          */
    TS_REPLAYHUD,   /* 100 | 75 | 125 | 150: the replay HUD's own scale, percent */
    TS_MEGAZOOM,    /* 0 mouse | 1 tadr: leaving the mega map holds the point under the pointer, or centres it */
    TS_ICONSCALE,   /* 100 | 75 | 125 | 150 | 200: the strategic icons' size, percent of BAR's */
    TS_ICONDIST,    /* 100 | 50 | 75 | 150 | 200: where they take over, percent of BAR's distance */
    TS_ICONFADE,    /* 33 | 0 | 67: their fade band, percent; 0 = BAR's hard switch */
    TS_FORMATION,   /* 1 on | 0 off: formation move (tagpu_formation.c) */
    TS_RADARDOTS,   /* 1 always | 0 zoomed: a radar contact's dot in the world view at every
                       level, or only past the icon distance as the icons are (tagpu_icon.c) */
    TS_RANGES,      /* 1 on | 0 off: the weapon range rings (tagpu_rangeown.c) */
    TS_RANGESHIFT,  /* 0 | 1: the attack rings only while Shift is held   */
    TS_RANGECURSOR, /* 1 | 0: the rings of the unit under the cursor      */
    TS_RANGESENSOR, /* 1 | 0: the radar, sonar and jammer coverage of a
                       building being placed                              */
    TS_SENSORVIEW,  /* 1 | 0: the own and allied radar, sonar and jammer
                       coverage, always (tagpu_rangeown.c)                */
    TS_RANGEALLY,   /* TS_RC_* bits: the allied defenses' classes shown   */
    TS_RANGEENEMY,  /* TS_RC_* bits: the enemy defenses' classes shown    */
    TS_SEATAI,      /* bit i: computer seat i plays ImpAI, else OTA AI (tagpu_impai.c);
                       `seatai=1,3` or `none`. Answered under tagpu_defaults.off too:
                       tagpu_settings_seatai, never tagpu_settings_get              */
    TS_SEATRUSH,    /* bit i: ImpAI's seat i plays the RUSH style, else ECONOMY (tagpu_impai.c);
                       `seatrush=1,3` or `none`, a bit counted only where `seatai` has it.
                       Answered under tagpu_defaults.off too: tagpu_settings_seatrush */
    TS_NETAI,       /* 1 impai | 0 ota: the battle room's first computer step for the
                       seats this peer adds (tagpu_skirmish.c). Answered under
                       tagpu_defaults.off too: tagpu_settings_netai                 */
    TS_MARKLIFE,    /* 60 | 0: the drawing board's marks fade after this many seconds of game
                       time, 0 until erased (tagpu_board.c) */
    TS_DRAWKEY,     /* a virtual key tagpu_settings_drawkey_ok takes: the drawing board's key,
                       0xDC (VK_OEM_5, `\` on a US layout) by default */
    TS_SMARTSEL,    /* 1 on | 0 off: smart box select (tagpu_smartsel.c) */
    TS_BUILDTIME,   /* 1 on | 0 off: the time left over what is being built (tagpu_buildtime.c) */
    TS_SHADING,     /* 1 on | 0 off: the engine's Shading option, the option word's bit 5, which
                       sends a structure through the lit rasteriser in both lanes (tagpu_menu.c,
                       the engine options). No row: the render check turns it off */
    TS_ANTIALIAS,   /* 1 on | 0 off: the engine's Anti-alias option, the option word's bit 1, which
                       bakes a structure at 2x and halves it through the blend table, GDI only
                       (tagpu_menu.c, the engine options). Impure's own is `ss`. No row: the
                       render check turns it off */
    TS_NKEYS
} TagpuSetting;

enum { TS_STYLE_CLASSIC, TS_STYLE_PP, TS_STYLE_CUSTOM };

/* The defense widget's classes, as TS_RANGEALLY / TS_RANGEENEMY hold them and
   the file spells them: `rangeenemy=ground,air,nuke,cannon`, `none` for no
   class. BAR's defaults: the enemies' ground, air, nuke and cannon rings, the
   allies' nuke rings. */
#define TS_RC_GROUND  0x01
#define TS_RC_AIR     0x02
#define TS_RC_NUKE    0x04
#define TS_RC_CANNON  0x08
#define TS_RC_LRPC    0x10
#define TS_RC_ALL     0x1F

/* A screen size packed into one LONG, so it crosses threads like every other
   value. 0 is "native": the selected monitor's own mode. */
#define TS_RES(w, h)  (((w) << 16) | (h))
#define TS_RES_W(v)   ((v) >> 16)
#define TS_RES_H(v)   ((v) & 0xFFFF)

/* Called from cfg_load (config.c), before any other thread exists. With no
   `impure.cfg`, migrates -- once per directory, recorded in
   `impure-migration.txt` -- and writes the defaults; otherwise loads it. A
   store that exists and cannot be read is never written this session.
   Idempotent. */
void tagpu_settings_attach(void);

/* 1 and the value in *out when the store supplies one; 0 when it has no say
   (tagpu_defaults.off), in which case the caller's own default stands. Any
   thread. While style is Classic or Classic++, the three look keys (assets,
   light, shadowres) answer the Classic++ preset, whatever the file holds
   (renderers.md 2.10b). Shadows is not one of them: it is also the engine's
   shadow switch, so it is the player's under every style. */
int  tagpu_settings_get(TagpuSetting key, int* out);

/* 1 when the store has no say: tagpu_defaults.off is present. */
int  tagpu_settings_ignored(void);

/* TS_DISPLAY or TS_VSYNC, answered under tagpu_defaults.off too (the
   placement, above); 0 for any other key. The display mode is read at attach
   (tagpu_cfg.c), vsync every frame (`tagpu_settings_vsync`). */
int  tagpu_settings_placement(TagpuSetting key, int* out);

/* Any thread. Records the value (bounded: an invalid one is refused and
   logged) and marks the store for the next flush. */
void tagpu_settings_set(TagpuSetting key, int value);

/* The computer seats ImpAI plays, bit i for seat i (TS_SEATAI). A setup choice like the
   SKIRMISH screen's own registry keys, which the engine honours under every launch: read under
   tagpu_defaults.off too (research/notes/impai/player.md, The AI button). Any thread; the level
   init reads it on the loader thread. The SKIRMISH screen's seat button writes it
   (tagpu_settings_set_seatai); tacli and the player may edit impure.cfg too. */
int  tagpu_settings_seatai(void);
/* The seat button's write (tagpu_skirmish.c): the mask, bounded to ten seats, recorded for the next
   flush under every launch, as it is read under every launch. Any thread. */
void tagpu_settings_set_seatai(int mask);

/* The ImpAI seats that play the RUSH style, bit i for seat i (TS_SEATRUSH), every other ImpAI seat
   playing ECONOMY: the same kind of setup choice as `seatai`, read the same way. The SKIRMISH screen's seat
   button writes it (tagpu_settings_set_seatrush). Any thread. */
int  tagpu_settings_seatrush(void);
void tagpu_settings_set_seatrush(int mask);

/* The first computer step of this peer's AI rows in a network game's battle room (TS_NETAI): 1 ImpAI,
   0 OTA AI; the row's button steps to the other (tagpu_skirmish.c, THE BATTLE ROOM). The same kind of
   setup choice as `seatai`, answered under tagpu_defaults.off too, and read once at attach. Any thread. */
int  tagpu_settings_netai(void);

/* Bumped after every set, for readers that cache what they derived. */
long tagpu_settings_gen(void);

/* The Classic++ preset's value for one of the three look keys. */
int  tagpu_settings_preset(TagpuSetting key);

/* RENDER THREAD ONLY: writes `impure.cfg` if anything changed since the last
   write. Temporary file renamed over the target, so a reader never sees a
   stub. A failed write keeps the change and is retried, at most once a
   second. */
void tagpu_settings_flush(void);

/* The last write, from the exiting thread. ONLY once no other thread can be
   inside the store: after the render thread is joined (dd_Release), or at
   process detach. It never waits on the lock -- one still held then belongs
   to a dead thread. */
void tagpu_settings_final(void);

/* Process detach has begun: every other thread is gone, so the store's lock
   is only tried from here on, never waited on. */
void tagpu_settings_detaching(void);

/* The monitor list, by device name (`\\.\DISPLAY2`). Registered ONCE at
   attach, before any other thread exists, and immutable after -- which is
   what lets the flush turn TS_MONITOR's index back into a name on another
   thread. The stored name is resolved against it here. */
void tagpu_settings_monitors(const char* const* names, int n);

/* The stored GPU name, "" for none. Read at attach only, before the name can
   change. */
const char* tagpu_settings_gpu(void);
/* RENDER THREAD ONLY: the GPU the lane will bind, by name. Under the store's
   lock, which the serialiser takes too. */
void tagpu_settings_set_gpu(const char* name);

/* The device, driver and build the restorer is recorded off for,
   `vendor:device:driver:build` (tagpu_restore_guard.h); "" for none, and
   always "" under tagpu_defaults.off. Render thread; copied under the store's
   lock, which the store's own write holds. */
void tagpu_settings_restoreoff(char* out, int cap);
void tagpu_settings_set_restoreoff(const char* key);
/* 1 when the store's FILE carries `key` as its record: read so at load, or
   written so by the last write that succeeded. The record is set in memory at
   once and reaches the file on the flushing thread's schedule; this is the
   answer to "is it on disk yet". 0 under tagpu_defaults.off. */
int  tagpu_settings_restoreoff_saved(const char* key);

/* The placement's spacing per building type, keyed by unit name (case-insensitive): empty cells
   between neighbouring sites, 1..TS_SPACING_MAX; a type at 0 has no entry. At most
   TS_SPACING_SAVED types, each name of [A-Za-z0-9_-]. Nothing is loaded or kept under
   tagpu_defaults.off. GAME THREAD (tagpu_place.c), under the store's lock: the load at attach,
   before the render thread exists; `put` hands over the module's whole table and, with `wait`
   0, never waits -- the render thread holds the lock across its file writes, and the game
   thread must not wait on one in play -- answering 0 when the lock was busy, for a later try.
   The render thread writes the change at its next flush. */
#include <stddef.h>
#define TS_SPACING_NAME  32
#define TS_SPACING_MAX   16
#define TS_SPACING_SAVED 64
typedef struct { char name[TS_SPACING_NAME]; int cells; } TsSpacing;
int  tagpu_settings_spacing_load(TsSpacing* out, int max);
int  tagpu_settings_put_spacing(const TsSpacing* table, int n, int wait);
int  tagpu_settings_spacing_name_ok(const char* name, size_t len);

/* The range rings' per-type choice (alt+. / alt+,, tagpu_rangeown.c), keyed by unit name as the
   spacing is: `rangetoggle=NAME:n:ally:enemy,...`, with `n` the type's ring count when chosen and
   `ally`/`enemy` the rings shown, one bit a ring. An entry whose `n` no longer matches the type
   is ignored by the module (BAR keeps its bitmap only while the weapon count is the same). At
   most TS_RTOGGLE_SAVED types; a type at "every ring on both sides" has no entry. GAME THREAD,
   the spacing's rules: the load at attach, `put` with `wait` 0 never waits. */
#define TS_RTOGGLE_SAVED 64
#define TS_RTOGGLE_RINGS 16
typedef struct { char name[TS_SPACING_NAME]; int n; int ally; int enemy; } TsRangeToggle;
int  tagpu_settings_rtoggle_load(TsRangeToggle* out, int max);
int  tagpu_settings_put_rtoggle(const TsRangeToggle* table, int n, int wait);

/* `mod=`, the mod a start runs (tagpu_modload.h): 1 with its name, 0 with none or under tagpu_defaults.off.
   The other sets it for the next start; "" for none. */
int  tagpu_settings_mod(char* out, int cap);
void tagpu_settings_set_mod(const char* id);
/* 1 when the file holds every change made so far: what a restart that rests on one asks after tagpu_settings_flush. */
int  tagpu_settings_saved(void);

/* A key this build does not own, as the file spelled it: 1 with its value, 0 when the file has none.
   The other drops it, so the next write leaves it out. For a move into another file, at attach. */
int  tagpu_settings_extra(const char* key, char* value, int cap);
void tagpu_settings_extra_drop(const char* key);
/* The reclaim sweep's kind (tagpu_sweep.c), `reclaimkind=metal|energy|all|structures`: 0 METAL,
   1 ENERGY, 2 ALL (the popup's M + E), the default, 3 STRUCTURES. A malformed value leaves ALL and is logged once; nothing is loaded or kept
   under tagpu_defaults.off. GAME THREAD, as the spacing: the load at attach, before the render
   thread exists; `put` with `wait` 0 never waits and answers 0 when the lock was busy, for a
   later try; the render thread writes the change at its next flush. */
int  tagpu_settings_reclaim_kind(void);
int  tagpu_settings_put_reclaim_kind(int kind, int wait);

/* The windowed frame: x, y and the client size, 0,0 for the size the game
   asks for. 0 when the store has none; answered under tagpu_defaults.off too.
   Read at attach (tagpu_cfg.c). */
int  tagpu_settings_window(int* x, int* y, int* w, int* h);
/* At shutdown (cfg_save): remember the windowed frame. It only records; the
   write is `tagpu_settings_final`'s. */
void tagpu_settings_save_window(int x, int y, int w, int h);

/* Supersampling (1 | 2) and the frame-rate readout (0 | 1), in precedence
   order: `tagpu_ss.off` / `tagpu_fps.on`, then the store, then 2 and 0. A
   file-attribute read each, so a caller polls them on its own cadence. */
int  tagpu_settings_ss(void);
int  tagpu_settings_fps(void);

/* The strategic icons' three settings, percents (TS_ICONSCALE, TS_ICONDIST,
   TS_ICONFADE): the store's, else the compiled 100, 100 and 33. Any thread;
   the render thread asks every frame, the pick every hit test. */
void tagpu_settings_icons(int* scale, int* dist, int* fade);
/* Radar dots (TS_RADARDOTS): 1 = a contact's dot at every level, 0 = only past the icon
   distance. The store's, else 1; 0 under tagpu_defaults.off, whose frame is the stock one at 1x.
   Any thread; the render thread asks every frame, the pick every hover query. */
int  tagpu_settings_radardots(void);
/* Build time (TS_BUILDTIME): 1 = the time left is drawn over what is being built. The store's, else
   1; 0 under tagpu_defaults.off. Any thread; the render thread asks every frame. */
int  tagpu_settings_buildtime(void);
/* The drawing board's lifetime (TS_MARKLIFE), seconds of game time, 0 until erased: the store's;
   60 when the store is ignored (tagpu_defaults.off) or not read. Each player's own: nothing sends
   it, so allies can keep marks for different times. Game thread, every frame. */
int  tagpu_settings_marklife(void);
/* The drawing board's key (TS_DRAWKEY), a virtual key: the store's; 0xDC when the store is ignored
   or not read. Any thread. */
int  tagpu_settings_drawkey(void);
/* Whether `vk` may be the draw key: a keyboard key (0x08..0xFE) other than Esc, which ends a
   binding; Tab, which opens the options; Return and Backspace, which the board's text box reads;
   the modifiers (Shift, Ctrl, Alt, the Windows keys), which a held key's combinations need; Caps,
   Num and Scroll Lock, which toggle; F10, which arrives as WM_SYSKEYDOWN; and Print Screen, which
   sends no key-down. */
int  tagpu_settings_drawkey_ok(int vk);
/* Vsync (0 | 1): the store under every launch, as the placement is, then 1.
   No lever: the harness sets it through the store. It is the only frame pacing
   there is -- on, the present waits for the vertical blank and the limiter
   keeps a backstop just above the refresh rate (fps_limiter.c); off, nothing
   holds the frame rate. Any thread; the render thread asks every frame. */
int  tagpu_settings_vsync(void);

/* The GPU memory cap (`gpumem=`, MiB), 0 for none. A harness key: tacli writes it for a launch
   inside a run-lock hold, so a game holds no more device memory than the run lock's GPU token
   was sized on (tools/runlock-vram.cfg); a player's store has none, and no menu row writes it.
   Answered under tagpu_defaults.off too, like the placement. A figure tagpu_vkcap_mib_ok
   refuses is logged and is no cap. Read once at attach, so any thread. */
int  tagpu_settings_gpumem(void);

#endif
