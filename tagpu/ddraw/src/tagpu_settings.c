/* tagpu_settings.c -- the player's settings store (tagpu_settings.h,
   renderers.md 2.10b). */
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tagpu_log.h"

#include "tagpu_settings.h"
#include "tagpu_vkcap.h"         /* tagpu_vkcap_mib_ok: the caps gpumem= may name */

#define STORE      "impure.cfg"
#define STORE_TMP  "impure.cfg.tmp"
#define MASTER_OFF "tagpu_defaults.off"
#define MIGRATED   ".migrated"
#define RECORD     "impure-migration.txt"
#define EXTRA_LEN  1024
#define RETRY_MS   1000
#define GPU_LEN    128
#define MON_MAX    8
#define MON_LEN    40

static void slog(const char* fmt, ...)
{
    char b[1024];
    va_list ap;
    va_start(ap, fmt);
    _vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    b[sizeof b - 1] = 0;
    tagpu_logf("settings: %s", b);
}

static int exists(const char* p)
{
    return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES;
}

/* ---- the keys ------------------------------------------------------------
   Each key is a closed list of (spelling, value) pairs, and the list IS the
   bound: a value is valid exactly when it is one of the pairs' values. The
   first spelling is the one written; the others are read, so a hand-edited
   `shadows=2` or `ss=on` means what it looks like. */
typedef struct { const char* text; int value; } Opt;
typedef struct {
    const char* name;
    const Opt*  opts;
    int         nopts;
    int         def;
} Key;

static const Opt O_STYLE[]   = { {"classic++", TS_STYLE_PP}, {"classic", TS_STYLE_CLASSIC},
                                 {"custom", TS_STYLE_CUSTOM} };
static const Opt O_BOOL[]    = { {"1", 1}, {"0", 0}, {"on", 1}, {"off", 0} };
/* `soft` and 1 are READ as hard: the soft map has no producer on this lane, so
   honouring them would draw nothing (tagpu_classicpp.c's `shadow_defaults`). */
static const Opt O_SHADOWS[] = { {"hard", 2}, {"off", 0}, {"2", 2}, {"0", 0},
                                 {"soft", 2}, {"1", 2} };
static const Opt O_RES[]     = { {"2048", 2048}, {"512", 512}, {"1024", 1024}, {"4096", 4096} };
static const Opt O_SS[]      = { {"2", 2}, {"1", 1}, {"on", 2}, {"off", 1} };
static const Opt O_HUD[]     = { {"off", -1}, {"auto", 0}, {"100", 100}, {"150", 150},
                                 {"200", 200}, {"300", 300}, {"400", 400} };
static const Opt O_DISPLAY[] = { {"fullscreen", 1}, {"window", 0} };
static const Opt O_GAMMA[]   = { {"12", 12}, {"0", 0}, {"1", 1}, {"2", 2}, {"3", 3}, {"4", 4},
                                 {"5", 5}, {"6", 6}, {"7", 7}, {"8", 8}, {"9", 9}, {"10", 10},
                                 {"11", 11}, {"13", 13}, {"14", 14}, {"15", 15}, {"16", 16},
                                 {"17", 17}, {"18", 18}, {"19", 19}, {"20", 20} };
/* THE ENGINE'S TABLE IS THE BOUND. The sound object tracks at most 32 playing
   buffers (+0x38, +0xB8, +0x138, every loop `cmp 0x20`), and MixingBuffers is
   the count at which it evicts one (0x4CF570 -> 0x4CF180). Past 32 the
   eviction never fires and a 33rd sound plays untracked, where the stop-all
   0x4CF150 cannot reach it -- a looping one plays on. Below 2 the eviction
   can find no victim (only one looping sound is tracked at a time) and reads
   past the table. research/notes/tadr-port/limits-evidence.md §11. */
static const Opt O_MIXING[]  = { {"32", 32}, {"8", 8}, {"16", 16}, {"24", 24} };
/* The map edge: the world reflected past the map, or the black the engine
   leaves there (bar-camera-port.md 1.2). Not a render key: it is the
   player's under every style, as the shadows row is. */
static const Opt O_EDGE[]    = { {"mirror", 1}, {"black", 0}, {"1", 1}, {"0", 0},
                                 {"on", 1}, {"off", 0} };

/* The replay HUD's own scale, which its scale button steps through (art/hud/layout.json): one
   HUD unit is the screen height / 720 times this, whatever the game's HUD scale. */
static const Opt O_REPLAYHUD[] = { {"100", 100}, {"75", 75}, {"125", 125}, {"150", 150} };

/* Where leaving the mega map lands: `mouse` holds the point under the pointer as
   the zoom does, `tadr` puts that point at the view's centre (mega-map-plan.md). */
static const Opt O_MEGAZOOM[] = { {"mouse", 0}, {"tadr", 1} };

/* THE STRATEGIC ICONS (inc/tagpu_icon_rule.h), percents of BAR's own: the icon size (its
   UnitIconScaleUI 1.05), the distance they take over at (its 3000 elmos; 200 = icons only from
   twice as far) and the fade band (0 = BAR's hard switch, 67 = Recoil's own 1000/3000). 33 keeps
   1x the stock frame on every display up to 4K native; 67 fades icons in at 1x there. Read live
   by both threads, so no value needs a restart. */
static const Opt O_ICONSCALE[] = { {"100", 100}, {"75", 75}, {"125", 125}, {"150", 150}, {"200", 200} };
static const Opt O_ICONDIST[]  = { {"100", 100}, {"50", 50}, {"75", 75}, {"150", 150}, {"200", 200} };
static const Opt O_ICONFADE[]  = { {"33", 33}, {"0", 0}, {"67", 67} };

/* Formation move: a drag that lays the selection out along the drawn line
   (tagpu_formation.c). Read at each press, so no value needs a restart. */
static const Opt O_FORMATION[] = { {"on", 1}, {"off", 0}, {"1", 1}, {"0", 0} };

/* A radar contact's dot in the world view: at every level, or only where the icon distance rule
   brings the icons in, which keeps 1x the stock frame (tagpu_icon.c). Read live by both threads:
   the render thread's dot and the game thread's pick ask the same value. */
static const Opt O_RADARDOTS[] = { {"always", 1}, {"zoomed", 0}, {"1", 1}, {"0", 0} };
/* The weapon range rings (tagpu_rangeown.c): on, the attack rings only under Shift, the rings of
   the unit under the cursor -- BAR's gui_attackrange_gl4 options -- and the defense widget's
   classes per side, a list of class names (`rangeclass`, below). Read every frame by the game
   thread, so no value needs a restart. */
static const Opt O_ONOFF[] = { {"on", 1}, {"off", 0}, {"1", 1}, {"0", 0} };
static const char* const RC_NAME[5] = { "ground", "air", "nuke", "cannon", "lrpc" };
/* What plays a computer seat this peer adds in a network game's battle room (tagpu_impai.c). */
static const Opt O_NETAI[] = { {"ota", 0}, {"impai", 1} };
/* The drawing board's marks: faded after 60 s of game time, or kept until erased (the owner's
   choice of 2026-11-15; drawing-board-plan.md). Read every frame, so no value needs a restart. */
static const Opt O_MARKLIFE[] = { {"60", 60}, {"erased", 0} };

#define N(a) (int)(sizeof a / sizeof a[0])

/* TS_MONITOR and TS_RESOLUTION have no option list: the monitor is stored by
   device NAME and resolved to an index against the registered list
   (`tagpu_settings_monitors`), the resolution as `native` or `WxH`. */
static const Key s_key[TS_NKEYS] = {
    { "style",     O_STYLE,   N(O_STYLE),   TS_STYLE_PP },
    { "assets",    O_BOOL,    N(O_BOOL),    0 },
    { "light",     O_BOOL,    N(O_BOOL),    1 },
    { "shadows",   O_SHADOWS, N(O_SHADOWS), 2 },
    { "shadowres", O_RES,     N(O_RES),     2048 },
    { "ss",        O_SS,      N(O_SS),      2 },
    { "fps",       O_BOOL,    N(O_BOOL),    0 },
    /* OFF, not Auto: HUD scale is off the play defaults and whether it belongs
       on is the owner's call (tagpu_opt.c). Off is also what the pass reads when
       nothing has armed it, so the default changes nothing. */
    { "hudscale",  O_HUD,     N(O_HUD),     -1 },
    { "display",   O_DISPLAY, N(O_DISPLAY), 1 },
    { "monitor",   NULL,      0,            -1 },
    /* 12 is the engine's own default (0x4301C0) and its factor 1.0: the slider
       applies 0.5 + Gamma/24 (exe-reverse-engineering.md, SetGamma 0x4BA590) */
    { "gamma",     O_GAMMA,   N(O_GAMMA),   12 },
    { "resolution", NULL,     0,            0 },
    { "mixingbuffers", O_MIXING, N(O_MIXING), 32 },
    { "edge",      O_EDGE,    N(O_EDGE),    1 },
    /* ON: a player sees no tearing unless they ask for the lower latency
       (renderers.md 2.10b). */
    { "vsync",     O_BOOL,    N(O_BOOL),    1 },
    { "replayhud", O_REPLAYHUD, N(O_REPLAYHUD), 100 },
    { "megazoom",  O_MEGAZOOM, N(O_MEGAZOOM), 0 },
    { "iconscale", O_ICONSCALE, N(O_ICONSCALE), 100 },
    { "icondist",  O_ICONDIST,  N(O_ICONDIST),  100 },
    { "iconfade",  O_ICONFADE,  N(O_ICONFADE),  33 },
    { "formation", O_FORMATION, N(O_FORMATION), 1 },
    { "radardots", O_RADARDOTS, N(O_RADARDOTS), 1 },
    { "ranges",      O_ONOFF, N(O_ONOFF), 1 },
    { "rangeshift",  O_ONOFF, N(O_ONOFF), 0 },
    { "rangecursor", O_ONOFF, N(O_ONOFF), 1 },
    { "rangesensor", O_ONOFF, N(O_ONOFF), 1 },
    { "sensorview",  O_ONOFF, N(O_ONOFF), 1 },
    { "rangeally",   NULL,    0,          TS_RC_NUKE },
    { "rangeenemy",  NULL,    0,          TS_RC_GROUND | TS_RC_AIR | TS_RC_NUKE | TS_RC_CANNON },
    /* every seat ImpAI's: a skirmish's computer seats play ImpAI, OTA AI one click on (the seat
       button, tagpu_skirmish.c); a campaign mission's stay OTA AI (tagpu_impai.c, THE SEAT CHOICE) */
    { "seatai",      NULL,    0,          0x3FF },
    /* ImpAI's first step is ImpAI:Economy, as the seat button gives it */
    { "seatrush",    NULL,    0,          0 },
    /* ImpAI first in the battle room, as `seatai`'s default is */
    { "netai",       O_NETAI, N(O_NETAI), 1 },
    { "marklife",    O_MARKLIFE, N(O_MARKLIFE), 60 },
    { "drawkey",     NULL,       0,             0xDC },
    { "smartselect", O_ONOFF,    N(O_ONOFF),    1 },
    { "buildtime",   O_ONOFF,    N(O_ONOFF),    1 },
    { "shading",     O_ONOFF,    N(O_ONOFF),    1 },
    { "antialias",   O_ONOFF,    N(O_ONOFF),    1 },
};

static volatile LONG s_val[TS_NKEYS];
static volatile LONG s_gen;
/* A COUNT of changes, not a flag: the flush clears it only by the count it
   saw, and only once the write has landed (flush). */
static volatile LONG s_dirty;
static int  s_ignored;                  /* tagpu_defaults.off, latched at attach */
static int  s_attached;
/* The store exists and could not be read: the session runs at the defaults and
   NEVER writes, because a write would replace the player's file with them. */
static int  s_unreadable;
static DWORD s_retryAt;                 /* flushing thread only: see flush */
static int   s_failing;
static volatile LONG s_detaching;       /* process detach: see tagpu_settings_detaching */

/* The strings. Written at attach, then only under s_io, which every reader
   also takes -- so no half-written name is ever serialised. */
static CRITICAL_SECTION s_io;
static char s_gpu[GPU_LEN];
static char s_mod[33];                 /* mod=, "" for the folder's own setup */
static char s_restoreOff[GPU_LEN];     /* tagpu_restore_guard.h's record      */
static char s_restoreOffDisk[GPU_LEN]; /* ...as the file on disk has it        */
static char s_monName[MON_MAX][MON_LEN];
static int  s_monCount;
static char s_monStored[MON_LEN];      /* the name the file held            */
static int  s_win[4], s_winSet;
/* Keys this build does not know, verbatim, so a file an other build wrote
   keeps them. Filled at attach, read by serialise under s_io. */
static char s_extra[EXTRA_LEN];
/* The placement's spacing per building type (tagpu_place.c), `placespacing=NAME:n,...`: only
   types stepped above 0, in the order first stepped. Under s_io like the strings above. */
static TsSpacing s_spacing[TS_SPACING_SAVED];
static int s_nspacing;
/* The reclaim sweep's kind, 0..3, and whether the store carries it: only a kind the file named
   or the player chose is written. Under s_io like the spacing. */
#define RKINDS 4
static const char* const s_rkindName[RKINDS] = { "metal", "energy", "all", "structures" };
static int s_rkind = 2, s_rkindSet;
/* The range rings' per-type choice, `rangetoggle=`: under s_io like the spacing. */
static TsRangeToggle s_rtoggle[TS_RTOGGLE_SAVED];
static int s_nrtoggle;
/* `gpumem=`, MiB, 0 for none (tagpu_settings_gpumem). Set at attach, before any other thread
   exists, and never again. */
static int s_gpumem;
static int  s_extraLen;

/* A windowed frame: a position, and a client size that is either 0,0 -- the
   size the game asks for, cnc-ddraw's own meaning of a zero window_rect size --
   or at least TA's 320x240 floor. -32000 is the fork's "centre me"
   sentinel and is not a position anybody left. */
static int frame_ok(const int w[4])
{
    int sized = w[2] >= 320 && w[3] >= 240 && w[2] <= 16384 && w[3] <= 16384;
    int bare  = w[2] == 0 && w[3] == 0;
    return (sized || bare) &&
           w[0] > -32000 && w[1] > -32000 && w[0] < 32000 && w[1] < 32000;
}

/* A size TA can run at: its own 640x480 floor, and a ceiling far past any
   monitor. Whether the selected monitor offers it is tagpu_menu.c's `eng_resolve`. */
static int res_ok(int v)
{
    int w = TS_RES_W(v), h = TS_RES_H(v);
    return v == 0 || (w >= 640 && w <= 16384 && h >= 480 && h <= 16384);
}

static int valid(TagpuSetting k, int v)
{
    int i;
    if (k == TS_MONITOR) return v == -1 || (v >= 0 && v < s_monCount);
    if (k == TS_RESOLUTION) return res_ok(v);
    if (k == TS_RANGEALLY || k == TS_RANGEENEMY) return v >= 0 && v <= TS_RC_ALL;
    if (k == TS_SEATAI || k == TS_SEATRUSH) return v >= 0 && v < 1024;
    if (k == TS_DRAWKEY) return tagpu_settings_drawkey_ok(v);
    for (i = 0; i < s_key[k].nopts; i++)
        if (s_key[k].opts[i].value == v) return 1;
    return 0;
}

static const char* spelling(TagpuSetting k, int v)
{
    int i;
    for (i = 0; i < s_key[k].nopts; i++)
        if (s_key[k].opts[i].value == v) return s_key[k].opts[i].text;
    return "?";
}

int tagpu_settings_preset(TagpuSetting key)
{
    switch (key) {
    case TS_ASSETS:    return 0;           /* the game's own dithered art */
    case TS_LIGHT:     return 1;
    case TS_SHADOWRES: return 2048;
    default:           return s_key[key].def;
    }
}

static int is_render_key(TagpuSetting k)
{
    return k == TS_ASSETS || k == TS_LIGHT || k == TS_SHADOWRES;
}

/* BOUNDED ON EVERY READ, not only on the way in: the value crossed a thread,
   and an index that was valid when it was written is only trusted after this. */
static int read_val(TagpuSetting k)
{
    int v = (int)s_val[k];
    return valid(k, v) ? v : s_key[k].def;
}

int tagpu_settings_get(TagpuSetting key, int* out)
{
    int v;
    if (key < 0 || key >= TS_NKEYS || s_ignored || !s_attached) return 0;
    if (is_render_key(key) && read_val(TS_STYLE) != TS_STYLE_CUSTOM)
        v = tagpu_settings_preset(key);
    else
        v = read_val(key);
    if (out) *out = v;
    return 1;
}

int tagpu_settings_ignored(void) { return s_ignored; }

int tagpu_settings_placement(TagpuSetting key, int* out)
{
    if ((key != TS_DISPLAY && key != TS_VSYNC) || !s_attached) return 0;
    if (out) *out = read_val(key);
    return 1;
}

int tagpu_settings_seatai(void)
{
    return s_attached ? read_val(TS_SEATAI) : 0;
}

int tagpu_settings_netai(void)
{
    return s_attached ? read_val(TS_NETAI) : 0;
}

int tagpu_settings_seatrush(void)
{
    return s_attached ? read_val(TS_SEATRUSH) : 0;
}

static void set_seats(TagpuSetting key, int mask)
{
    if (!s_attached || mask < 0 || mask >= 1024 || (int)s_val[key] == mask) return;
    InterlockedExchange(&s_val[key], mask);
    InterlockedIncrement(&s_gen);
    InterlockedIncrement(&s_dirty);
}

void tagpu_settings_set_seatai(int mask) { set_seats(TS_SEATAI, mask); }
void tagpu_settings_set_seatrush(int mask) { set_seats(TS_SEATRUSH, mask); }

long tagpu_settings_gen(void) { return (long)s_gen; }

void tagpu_settings_set(TagpuSetting key, int value)
{
    /* no say, no write: under tagpu_defaults.off the menu greys every row, and
       a value written here would reach the next launch that does read it */
    if (key < 0 || key >= TS_NKEYS || s_ignored || !s_attached) return;
    if (!valid(key, value)) {
        slog("refused %s=%d: not one of its values", s_key[key].name, value);
        return;
    }
    if ((int)s_val[key] == value) return;
    InterlockedExchange(&s_val[key], value);
    /* the generation SECOND, and with a barrier: a reader that sees it has the
       value behind it */
    InterlockedIncrement(&s_gen);
    InterlockedIncrement(&s_dirty);
}

/* ---- the file ------------------------------------------------------------ */

static int serialise(char* b, int cap)
{
    int at = 0, i, k;
    k = _snprintf(b, cap,
        "# impure.cfg -- Total Annihilation: Impure's settings. The in-game menu\r\n"
        "# writes this file; a key that is missing takes its default.\r\n");
    if (k < 0) return -1;
    at = k;
    for (i = 0; i < TS_NKEYS; i++) {
        if (i == TS_MONITOR) {
            int m = read_val(TS_MONITOR);
            const char* name = m >= 0 ? s_monName[m] : s_monStored;
            if (!name[0]) continue;               /* nobody has chosen one */
            k = _snprintf(b + at, cap - at, "monitor=%s\r\n", name);
        } else if (i == TS_RESOLUTION) {
            int v = read_val(TS_RESOLUTION);
            k = v ? _snprintf(b + at, cap - at, "resolution=%dx%d\r\n", TS_RES_W(v), TS_RES_H(v))
                  : _snprintf(b + at, cap - at, "resolution=native\r\n");
        } else if (i == TS_DRAWKEY) {
            k = _snprintf(b + at, cap - at, "drawkey=0x%02X\r\n", (unsigned)read_val(TS_DRAWKEY));
        } else if (i == TS_RANGEALLY || i == TS_RANGEENEMY) {
            int v = read_val((TagpuSetting)i), c, n = 0;
            k = _snprintf(b + at, cap - at, "%s=", s_key[i].name);
            if (k < 0 || k >= cap - at) return -1;
            at += k;
            for (c = 0; c < 5; c++) {
                if (!(v & (1 << c))) continue;
                k = _snprintf(b + at, cap - at, "%s%s", n++ ? "," : "", RC_NAME[c]);
                if (k < 0 || k >= cap - at) return -1;
                at += k;
            }
            k = _snprintf(b + at, cap - at, "%s\r\n", n ? "" : "none");
        } else if (i == TS_SEATAI || i == TS_SEATRUSH) {
            int v = read_val((TagpuSetting)i), c, n = 0;
            k = _snprintf(b + at, cap - at, "%s=", s_key[i].name);
            if (k < 0 || k >= cap - at) return -1;
            at += k;
            for (c = 0; c < 10; c++) {
                if (!(v & (1 << c))) continue;
                k = _snprintf(b + at, cap - at, "%s%d", n++ ? "," : "", c);
                if (k < 0 || k >= cap - at) return -1;
                at += k;
            }
            k = _snprintf(b + at, cap - at, "%s\r\n", n ? "" : "none");
        } else {
            /* the value IN FORCE: under Classic or Classic++ a render key is the
               preset's, whatever a custom session left in the slot */
            int v = is_render_key((TagpuSetting)i) && read_val(TS_STYLE) != TS_STYLE_CUSTOM
                    ? tagpu_settings_preset((TagpuSetting)i) : read_val((TagpuSetting)i);
            k = _snprintf(b + at, cap - at, "%s=%s\r\n", s_key[i].name,
                          spelling((TagpuSetting)i, v));
        }
        if (k < 0 || k >= cap - at) return -1;
        at += k;
    }
    k = _snprintf(b + at, cap - at, "gpu=%s\r\n", s_gpu[0] ? s_gpu : "auto");
    if (k < 0 || k >= cap - at) return -1;
    at += k;
    /* only while there is a record: a player whose restorer works never sees
       the key */
    if (s_restoreOff[0]) {
        k = _snprintf(b + at, cap - at, "restoreoff=%s\r\n", s_restoreOff);
        if (k < 0 || k >= cap - at) return -1;
        at += k;
    }
    if (s_nspacing) {
        int i;
        k = _snprintf(b + at, cap - at, "placespacing=");
        if (k < 0 || k >= cap - at) return -1;
        at += k;
        for (i = 0; i < s_nspacing; i++) {
            k = _snprintf(b + at, cap - at, "%s%s:%d", i ? "," : "", s_spacing[i].name,
                          s_spacing[i].cells);
            if (k < 0 || k >= cap - at) return -1;
            at += k;
        }
        k = _snprintf(b + at, cap - at, "\r\n");
        if (k < 0 || k >= cap - at) return -1;
        at += k;
    }
    /* only while a harness launch set it: a player's store never carries the key */
    if (s_gpumem) {
        k = _snprintf(b + at, cap - at, "gpumem=%d\r\n", s_gpumem);
        if (k < 0 || k >= cap - at) return -1;
        at += k;
    }
    if (s_rkindSet) {
        k = _snprintf(b + at, cap - at, "reclaimkind=%s\r\n", s_rkindName[s_rkind]);
        if (k < 0 || k >= cap - at) return -1;
        at += k;
    }
    if (s_nrtoggle) {
        int i;
        k = _snprintf(b + at, cap - at, "rangetoggle=");
        if (k < 0 || k >= cap - at) return -1;
        at += k;
        for (i = 0; i < s_nrtoggle; i++) {
            k = _snprintf(b + at, cap - at, "%s%s:%d:%d:%d", i ? "," : "", s_rtoggle[i].name,
                          s_rtoggle[i].n, s_rtoggle[i].ally, s_rtoggle[i].enemy);
            if (k < 0 || k >= cap - at) return -1;
            at += k;
        }
        k = _snprintf(b + at, cap - at, "\r\n");
        if (k < 0 || k >= cap - at) return -1;
        at += k;
    }
    if (s_winSet) {
        k = _snprintf(b + at, cap - at, "window=%d,%d,%d,%d\r\n",
                      s_win[0], s_win[1], s_win[2], s_win[3]);
        if (k < 0 || k >= cap - at) return -1;
        at += k;
    }
    if (s_mod[0]) {
        k = _snprintf(b + at, cap - at, "mod=%s\r\n", s_mod);
        if (k < 0 || k >= cap - at) return -1;
        at += k;
    }
    if (s_extraLen) {
        if (s_extraLen >= cap - at) return -1;
        memcpy(b + at, s_extra, s_extraLen);
        at += s_extraLen;
    }
    return at;
}

/* Temporary and RENAME: CREATE_ALWAYS truncates first, so a write in place
   leaves the player an empty file if we die between the two. Under s_io.
   Returns 0 when STORE is left as it was. The failures are logged once per
   run of them, since the caller retries. */
static int write_store(void)
{
    char b[8192];
    HANDLE h;
    DWORD wrote = 0;
    const char* why = NULL;
    DWORD err = 0;
    int len = serialise(b, sizeof b);

    if (len < 0) why = "the store does not fit its buffer";
    else {
        h = CreateFileA(STORE_TMP, GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS,
                        FILE_ATTRIBUTE_NORMAL, 0);
        if (h == INVALID_HANDLE_VALUE) { why = "cannot create " STORE_TMP; err = GetLastError(); }
        else {
            int ok = WriteFile(h, b, (DWORD)len, &wrote, 0) && wrote == (DWORD)len;
            if (!ok) { why = "short write to " STORE_TMP; err = GetLastError(); }
            CloseHandle(h);
            if (!why && !MoveFileExA(STORE_TMP, STORE, MOVEFILE_REPLACE_EXISTING)) {
                why = "cannot replace " STORE;
                err = GetLastError();
            }
            if (why) DeleteFileA(STORE_TMP);
        }
    }
    if (why) {
        if (!s_failing) slog("%s (error %lu) - " STORE " left as it was, retried", why, err);
        s_failing = 1;
        return 0;
    }
    if (s_failing) slog(STORE " written after a failed attempt");
    s_failing = 0;
    return 1;
}

/* CLEARED ONLY BY WHAT WAS WRITTEN, AND ONLY AFTER IT WAS. The count is read
   before serialise reads the values, so everything it covers is in the file;
   it is then taken back with a compare-exchange, so a set that raced the write
   leaves the store marked. A write that fails -- or a thread killed inside
   one -- leaves the count where it was, for a later frame (at most once a
   second: a file a scanner holds should not be hammered at the frame rate) or
   the final flush. The file itself is only ever replaced whole (write_store). */
static void flush(int final)
{
    LONG seen;
    if (!s_attached || s_unreadable) return;
    if (!final && s_retryAt && (LONG)(GetTickCount() - s_retryAt) < 0) return;
    seen = s_dirty;
    if (!seen) return;
    if (final) {
        /* Only ever called once no other thread can be inside s_io: after the
           render thread is joined, or at process detach, when every other
           thread is gone. So a lock that is taken here is ORPHANED -- a thread
           killed inside a write -- and waiting on it would hang the exit. */
        if (!TryEnterCriticalSection(&s_io)) {
            slog("the store's lock was left held by a dead thread - the last change is NOT written");
            return;
        }
    } else {
        EnterCriticalSection(&s_io);
    }
    if (write_store()) {
        InterlockedCompareExchange(&s_dirty, 0, seen);
        s_retryAt = 0;
        /* still under s_io, so this is the value serialise just wrote */
        lstrcpynA(s_restoreOffDisk, s_restoreOff, sizeof s_restoreOffDisk);
    } else {
        s_retryAt = GetTickCount() + RETRY_MS;
        if (!s_retryAt) s_retryAt = 1;
    }
    LeaveCriticalSection(&s_io);
}

int tagpu_settings_mod(char* out, int cap)
{
    int found = 0;
    if (!s_attached || s_ignored || cap < 1) return 0;
    EnterCriticalSection(&s_io);
    if (s_mod[0]) {
        lstrcpynA(out, s_mod, cap);
        found = 1;
    }
    LeaveCriticalSection(&s_io);
    return found;
}

void tagpu_settings_set_mod(const char* id)
{
    if (!s_attached || s_ignored) return;
    EnterCriticalSection(&s_io);
    lstrcpynA(s_mod, id, sizeof s_mod);
    LeaveCriticalSection(&s_io);
    InterlockedIncrement(&s_dirty);
}

static char* extra_find(const char* key)
{
    size_t n = strlen(key);
    char* p = s_extra;
    while (*p) {
        char* e = strchr(p, '\n');
        if (!_strnicmp(p, key, n) && p[n] == '=') return p;
        if (!e) break;
        p = e + 1;
    }
    return NULL;
}

int tagpu_settings_extra(const char* key, char* value, int cap)
{
    char* p;
    int found = 0;
    if (!s_attached || cap < 1) return 0;
    EnterCriticalSection(&s_io);
    if ((p = extra_find(key))) {
        const char* v = p + strlen(key) + 1;
        int n = 0;
        while (v[n] && v[n] != '\r' && v[n] != '\n' && n < cap - 1) { value[n] = v[n]; n++; }
        value[n] = 0;
        found = 1;
    }
    LeaveCriticalSection(&s_io);
    return found;
}

void tagpu_settings_extra_drop(const char* key)
{
    char* p;
    if (!s_attached) return;
    EnterCriticalSection(&s_io);
    if ((p = extra_find(key))) {
        char* e = strchr(p, '\n');
        char* after = e ? e + 1 : p + strlen(p);
        memmove(p, after, strlen(after) + 1);
        s_extraLen = (int)strlen(s_extra);
        InterlockedIncrement(&s_dirty);
    }
    LeaveCriticalSection(&s_io);
}

void tagpu_settings_flush(void) { flush(0); }
int tagpu_settings_saved(void) { return !s_ignored && !s_unreadable && !s_dirty; }
void tagpu_settings_final(void) { flush(1); }
void tagpu_settings_detaching(void) { InterlockedExchange(&s_detaching, 1); }

static char* trim(char* s)
{
    char* e;
    while (*s == ' ' || *s == '\t') s++;
    e = s + strlen(s);
    while (e > s && (unsigned char)e[-1] <= ' ') *--e = 0;
    return s;
}

/* A unit name as the placement keys it: 1..TS_SPACING_NAME-1 bytes of [A-Za-z0-9_-], the
   characters TA's unit names use; anything else is not one, so a hand-edited line cannot put a
   separator or a control byte into the store. */
int tagpu_settings_spacing_name_ok(const char* n, size_t len)
{
    size_t i;
    if (!len || len >= TS_SPACING_NAME) return 0;
    for (i = 0; i < len; i++) {
        char c = n[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
              c == '_' || c == '-')) return 0;
    }
    return 1;
}

/* One range-toggle entry's numbers: a ring count 1..TS_RTOGGLE_RINGS and two masks inside it. */
static int rtoggle_ok(int n, int ally, int enemy)
{
    int lim = n >= 1 && n <= TS_RTOGGLE_RINGS ? (1 << n) - 1 : -1;
    return lim > 0 && ally >= 0 && ally <= lim && enemy >= 0 && enemy <= lim;
}

/* `ground,air,...` or `none` into TS_RC_* bits; -1 when a word is not a class */
static int parse_rclass(const char* v)
{
    char b[96];
    char* w;
    char* e;
    int m = 0, c;
    lstrcpynA(b, v, sizeof b);
    if (!lstrcmpiA(trim(b), "none")) return 0;
    for (w = b; w && *w; w = e) {
        e = strchr(w, ',');
        if (e) *e++ = 0;
        w = trim(w);
        for (c = 0; c < 5 && lstrcmpiA(w, RC_NAME[c]); c++) {}
        if (c == 5) return -1;
        m |= 1 << c;
    }
    return m;
}

/* `none`, or seats 0-9 separated by commas (`1,3`), into a bit per seat; -1 for anything else */
static int parse_seats(const char* v)
{
    char b[64];
    char* w;
    char* e;
    int m = 0;
    lstrcpynA(b, v, sizeof b);
    if (!lstrcmpiA(trim(b), "none")) return 0;
    for (w = b; w; w = e) {
        e = strchr(w, ',');
        if (e) *e++ = 0;
        w = trim(w);
        if (w[0] < '0' || w[0] > '9' || w[1]) return -1;
        m |= 1 << (w[0] - '0');
    }
    return m;
}

/* `NAME:n:ally:enemy,...`, skipped entry by entry as the spacing's are */
static void parse_rtoggle(char* v)
{
    char* e;
    for (; v && *v; v = e) {
        char* colon;
        int n = 0, a = 0, en = 0, j;
        e = strchr(v, ',');
        if (e) *e++ = 0;
        v = trim(v);
        colon = strchr(v, ':');
        if (!colon || !tagpu_settings_spacing_name_ok(v, (size_t)(colon - v)) ||
            sscanf(colon + 1, "%d:%d:%d", &n, &a, &en) != 3 || !rtoggle_ok(n, a, en) ||
            s_nrtoggle >= TS_RTOGGLE_SAVED) {
            slog("rangetoggle entry \"%s\" skipped", v);
            continue;
        }
        *colon = 0;
        for (j = 0; j < s_nrtoggle && lstrcmpiA(s_rtoggle[j].name, v); j++) {}
        if (j < s_nrtoggle) { slog("rangetoggle names %s twice: the first stands", v); continue; }
        memset(&s_rtoggle[s_nrtoggle], 0, sizeof s_rtoggle[s_nrtoggle]);
        lstrcpynA(s_rtoggle[s_nrtoggle].name, v, TS_SPACING_NAME);
        s_rtoggle[s_nrtoggle].n = n;
        s_rtoggle[s_nrtoggle].ally = a;
        s_rtoggle[s_nrtoggle].enemy = en;
        s_nrtoggle++;
    }
}

/* `NAME:n,NAME:n`: each entry that is not a name and a spacing 1..TS_SPACING_MAX is skipped and
   named in the log; the rest stand. Attach only, before any other thread reads the table. */
static void parse_spacing(char* v)
{
    char* e;
    for (; v && *v; v = e) {
        char* colon;
        long n;
        e = strchr(v, ',');
        if (e) *e++ = 0;
        v = trim(v);
        colon = strchr(v, ':');
        n = colon ? strtol(colon + 1, NULL, 10) : 0;
        if (!colon || !tagpu_settings_spacing_name_ok(v, (size_t)(colon - v)) || n < 1 || n > TS_SPACING_MAX ||
            s_nspacing >= TS_SPACING_SAVED) {
            slog("placespacing entry \"%s\" skipped", v);
            continue;
        }
        *colon = 0;
        {
            int j;
            for (j = 0; j < s_nspacing && lstrcmpiA(s_spacing[j].name, v); j++) {}
            if (j < s_nspacing) { slog("placespacing names %s twice: the first stands", v); continue; }
        }
        memset(&s_spacing[s_nspacing], 0, sizeof s_spacing[s_nspacing]);
        lstrcpynA(s_spacing[s_nspacing].name, v, TS_SPACING_NAME);
        s_spacing[s_nspacing].cells = (int)n;
        s_nspacing++;
    }
}

static void parse_line(char* line)
{
    char* eq = strchr(line, '=');
    char* k;
    char* v;
    int i, j;

    if (!eq) return;
    *eq = 0;
    k = trim(line);
    v = trim(eq + 1);
    if (!*k || *k == '#' || *k == ';') return;

    if (!lstrcmpiA(k, "gpu"))     { lstrcpynA(s_gpu, v, sizeof s_gpu); return; }
    if (!lstrcmpiA(k, "restoreoff")) {
        lstrcpynA(s_restoreOff, v, sizeof s_restoreOff);
        lstrcpynA(s_restoreOffDisk, v, sizeof s_restoreOffDisk);
        return;
    }
    if (!lstrcmpiA(k, "monitor")) { lstrcpynA(s_monStored, v, sizeof s_monStored); return; }
    if (!lstrcmpiA(k, "mod")) { lstrcpynA(s_mod, v, sizeof s_mod); return; }
    if (!lstrcmpiA(k, "placespacing")) { parse_spacing(v); return; }
    if (!lstrcmpiA(k, "rangetoggle")) { parse_rtoggle(v); return; }
    if (!lstrcmpiA(k, "rangeally") || !lstrcmpiA(k, "rangeenemy")) {
        TagpuSetting t = !lstrcmpiA(k, "rangeally") ? TS_RANGEALLY : TS_RANGEENEMY;
        int m = parse_rclass(v);
        if (m >= 0) s_val[t] = m;
        else slog("%s=%s is not a list of ground, air, nuke, cannon, lrpc or none - "
                  "the default stands", s_key[t].name, v);
        return;
    }
    if (!lstrcmpiA(k, "seatai") || !lstrcmpiA(k, "seatrush")) {
        TagpuSetting t = !lstrcmpiA(k, "seatai") ? TS_SEATAI : TS_SEATRUSH;
        int m = parse_seats(v);
        if (m >= 0) s_val[t] = m;
        else {
            s_val[t] = 0;
            slog("%s: %s not understood - %s", s_key[t].name, v,
                 t == TS_SEATAI ? "no seat plays ImpAI" : "every ImpAI seat plays ECONOMY");
        }
        return;
    }
    if (!lstrcmpiA(k, "gpumem")) {
        char* end;
        long mib = strtol(v, &end, 10);
        if (end != v && !*end && tagpu_vkcap_mib_ok(mib)) s_gpumem = (int)mib;
        else {
            s_gpumem = 0;
            slog("gpumem=%s is not a cap of %d..%ld MiB - the GPU memory is not capped", v,
                 TAGPU_VKCAP_MIN_MIB, TAGPU_VKCAP_MAX_MIB);
        }
        return;
    }
    if (!lstrcmpiA(k, "drawkey")) {
        int vk, n;
        char end;
        /* a virtual key as a number, 0xDC or 220; a leading 0 is not octal */
        n = (v[0] == '0' && (v[1] == 'x' || v[1] == 'X')) ? sscanf(v + 2, "%x%c", (unsigned*)&vk, &end)
                                                          : sscanf(v, "%d%c", &vk, &end);
        if (n == 1 && tagpu_settings_drawkey_ok(vk)) s_val[TS_DRAWKEY] = vk;
        else slog("drawkey=%s is not a key the drawing board can take - the default 0xDC stands", v);
        return;
    }
    if (!lstrcmpiA(k, "reclaimkind")) {
        for (i = 0; i < RKINDS && lstrcmpiA(v, s_rkindName[i]); i++) {}
        if (i < RKINDS) { s_rkind = i; s_rkindSet = 1; }
        else slog("reclaimkind=%s is not metal, energy, all or structures: the sweep starts at all", v);
        return;
    }
    if (!lstrcmpiA(k, "window")) {
        int w[4];
        /* refused when it is not a frame, so the fork's default placement
           stands */
        if (sscanf(v, "%d,%d,%d,%d", &w[0], &w[1], &w[2], &w[3]) == 4 && frame_ok(w)) {
            memcpy(s_win, w, sizeof s_win);
            s_winSet = 1;
        } else {
            slog("window=%s ignored: not a frame", v);
        }
        return;
    }
    if (!lstrcmpiA(k, "resolution")) {
        int w, h;
        if (!lstrcmpiA(v, "native")) { s_val[TS_RESOLUTION] = 0; return; }
        if (sscanf(v, "%dx%d", &w, &h) == 2 && w > 0 && h > 0 && w < 32768 && h < 32768 &&
            res_ok(TS_RES(w, h))) {
            s_val[TS_RESOLUTION] = TS_RES(w, h);
            return;
        }
        slog("resolution=%s is not a screen size - native stands", v);
        return;
    }
    for (i = 0; i < TS_NKEYS; i++) {
        if (!s_key[i].opts || lstrcmpiA(k, s_key[i].name)) continue;
        for (j = 0; j < s_key[i].nopts; j++)
            if (!lstrcmpiA(v, s_key[i].opts[j].text)) {
                s_val[i] = s_key[i].opts[j].value;
                return;
            }
        slog("%s=%s is not one of its values - the default %s stands",
             s_key[i].name, v, spelling((TagpuSetting)i, s_key[i].def));
        return;
    }
    /* kept verbatim: another build wrote it, and this one does not own it */
    {
        int n = _snprintf(s_extra + s_extraLen, sizeof s_extra - s_extraLen, "%s=%s\r\n", k, v);
        if (n > 0 && n < (int)sizeof s_extra - s_extraLen) {
            s_extraLen += n;
            slog("unknown key \"%s\" kept as it is", k);
        } else {
            s_extra[s_extraLen] = 0;
            slog("unknown key \"%s\" DROPPED: no room to keep it", k);
        }
    }
}

static void load(void)
{
    char buf[8192];
    HANDLE h;
    DWORD n = 0;
    char* p;

    h = CreateFileA(STORE, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0,
                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE || !ReadFile(h, buf, sizeof buf - 1, &n, 0)) {
        s_unreadable = 1;
        slog(STORE " exists and could NOT be read (error %lu) - this session runs at the "
             "defaults and will not write it", GetLastError());
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        return;
    }
    CloseHandle(h);
    buf[n] = 0;
    if (n >= sizeof buf - 1) slog(STORE " is larger than the read buffer - the tail was IGNORED");

    p = buf;
    while (*p) {
        char* e = p;
        while (*e && *e != '\n') e++;
        if (*e) *e++ = 0;
        parse_line(p);
        p = e;
    }
}

/* ---- the first-run migration ---------------------------------------------
   Everything an earlier menu wrote is a lever under the new precedence, and a
   lever holds its row greyed -- so a file v0.2..v0.2.2 left behind would pin a
   row for good. Renamed, never deleted: a bad migration is undone by hand.
   Nothing is IMPORTED; the store starts at the defaults (renderers.md 2.10b).

   ONCE PER DIRECTORY, BY RECORD. A missing store is not proof of a first run --
   a player resets by deleting it -- and anything they have typed since is
   theirs. So the migration leaves RECORD behind, listing what it did, and a
   directory that has one only gets the defaults written. No backup is ever
   overwritten either: a backup that already exists means the thing it would
   back up is not the original, and the step is refused. */
static char s_rec[1024];
static int  s_recLen;

static void record(const char* fmt, ...)
{
    va_list ap;
    int n, room = (int)sizeof s_rec - s_recLen - 3;   /* CR, LF and the NUL */
    if (room <= 0) return;
    va_start(ap, fmt);
    n = _vsnprintf(s_rec + s_recLen, room, fmt, ap);
    va_end(ap);
    if (n < 0 || n >= room) { s_rec[s_recLen] = 0; return; }
    s_recLen += n;
    s_rec[s_recLen++] = '\r';
    s_rec[s_recLen++] = '\n';
    s_rec[s_recLen] = 0;
}

static void rename_aside(const char* path)
{
    char to[MAX_PATH];
    if (!exists(path)) return;
    _snprintf(to, sizeof to, "%s" MIGRATED, path);
    to[sizeof to - 1] = 0;
    if (MoveFileExA(path, to, 0)) {
        slog("migrated: %s -> %s", path, to);
        record("renamed %s -> %s", path, to);
    }
    else
        slog("migration could not rename %s (error %lu) - it still holds its row",
             path, GetLastError());
}

/* The four keys the menu used to write into tagpu_classicpp.cfg, and `sun=off`,
   the legacy spelling of `light=0` it also owned. Every other token is a
   developer knob with no row and stays. */
static int menu_token(const char* t)
{
    return !_strnicmp(t, "assets=", 7) || !_strnicmp(t, "light=", 6) ||
           !_strnicmp(t, "shadows=", 8) || !_strnicmp(t, "shadowres=", 10) ||
           !lstrcmpiA(t, "sun=off");
}

static void strip_classicpp_cfg(void)
{
    static const char* CFG = "tagpu_classicpp.cfg";
    char in[4096], out[4096];
    HANDLE h;
    DWORD n = 0, wrote = 0;
    int at = 0, dropped = 0;
    char* p;

    h = CreateFileA(CFG, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING,
                    FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) return;
    if (!ReadFile(h, in, sizeof in - 1, &n, 0)) n = 0;
    CloseHandle(h);
    in[n] = 0;
    if (n >= sizeof in - 1) {
        slog("migration: %s is larger than its buffer - left untouched", CFG);
        return;
    }
    for (p = in; *p; ) {
        char* q;
        while (*p && (unsigned char)*p <= ' ') p++;
        if (!*p) break;
        q = p;
        while (*q && (unsigned char)*q > ' ') q++;
        if (*q) *q++ = 0;
        if (menu_token(p)) dropped++;
        else {
            int k = _snprintf(out + at, sizeof out - at, "%s\r\n", p);
            if (k < 0 || k >= (int)sizeof out - at) {
                slog("migration: %s does not fit its buffer - left untouched", CFG);
                return;
            }
            at += k;
        }
        p = q;
    }
    if (!dropped) return;

    if (!CopyFileA(CFG, "tagpu_classicpp.cfg" MIGRATED, TRUE)) {
        slog("migration: could not back up %s - left untouched", CFG);
        return;
    }
    if (!at) {
        DeleteFileA(CFG);
        slog("migration: %s held only menu keys - removed (backup %s" MIGRATED ")", CFG, CFG);
        record("removed %s, which held only the menu's keys (backup %s" MIGRATED ")", CFG, CFG);
        return;
    }
    h = CreateFileA("tagpu_classicpp.cfg.tmp", GENERIC_WRITE, 0, 0, CREATE_ALWAYS,
                    FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) return;
    if (!WriteFile(h, out, (DWORD)at, &wrote, 0) || wrote != (DWORD)at) {
        CloseHandle(h);
        DeleteFileA("tagpu_classicpp.cfg.tmp");
        return;
    }
    CloseHandle(h);
    if (MoveFileExA("tagpu_classicpp.cfg.tmp", CFG, MOVEFILE_REPLACE_EXISTING)) {
        slog("migration: %d menu key(s) stripped from %s, its knobs kept (backup %s" MIGRATED ")",
             dropped, CFG, CFG);
        record("stripped the menu's keys from %s (backup %s" MIGRATED ")", CFG, CFG);
    }
    else
        DeleteFileA("tagpu_classicpp.cfg.tmp");
}

static void migrate(void)
{
    static const char* const LEVERS[] = {
        "tagpu_classicpp.on", "tagpu_classicpp.off", "tagpu_ss.off", "tagpu_fps.on",
        "tagpu_hud.on", "tagpu_hud.off", "tagpu_vk.cfg",
    };
    int i;
    HANDLE h;
    DWORD wrote = 0;

    InterlockedIncrement(&s_dirty);     /* written by attach: every key, at its default */
    if (exists(RECORD)) {
        slog("no " STORE ", and " RECORD " says this directory was migrated - writing the defaults");
        return;
    }
    slog("no " STORE " - first run: moving the files an earlier menu wrote aside, "
         "and writing the defaults");
    record("# The first launch with impure.cfg moved these aside. Every setting");
    record("# starts at its default; rename a file back to undo its step.");
    for (i = 0; i < N(LEVERS); i++) rename_aside(LEVERS[i]);
    strip_classicpp_cfg();
    h = CreateFileA(RECORD, GENERIC_WRITE, 0, 0, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE || !WriteFile(h, s_rec, (DWORD)s_recLen, &wrote, 0))
        slog("could not write " RECORD " (error %lu) - a later launch with no " STORE
             " refuses any step whose backup exists", GetLastError());
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
}

void tagpu_settings_attach(void)
{
    int i, first;
    /* the attach line names every key: about 500 characters with a 4K resolution and a monitor
       name, and 175 more for the tagpu_defaults.off preamble */
    char b[768];
    int at;

    if (s_attached) return;
    InitializeCriticalSection(&s_io);
    for (i = 0; i < TS_NKEYS; i++) s_val[i] = s_key[i].def;

    s_ignored = exists(MASTER_OFF);
    first = !exists(STORE);
    /* NEVER under tagpu_defaults.off. That file means a tacli control launch,
       and tacli creates the store before every launch -- so a missing store
       there is a tacli that did not, and renaming a measurement's levers aside
       would silently change what it measures. */
    if (first && !s_ignored) migrate();
    else if (!first) load();
    s_attached = 1;
    /* The defaults are written now; if that fails the flag stays set and the
       render thread retries, as for any click. */
    if (first && !s_ignored) flush(0);

    at = _snprintf(b, sizeof b, "%s%s:", STORE,
                   s_ignored ? " IGNORED but for display, vsync, window, seatai, seatrush, netai and gpumem (" MASTER_OFF
                               " present: every other setting is the lever's or the compiled "
                               "default)" : "");
    for (i = 0; i < TS_NKEYS && at > 0 && at < (int)sizeof b; i++) {
        int k;
        if (i == TS_MONITOR)
            k = _snprintf(b + at, sizeof b - at, " monitor=%s", s_monStored[0] ? s_monStored : "-");
        else if (i == TS_RESOLUTION) {
            int v = read_val(TS_RESOLUTION);
            k = v ? _snprintf(b + at, sizeof b - at, " resolution=%dx%d", TS_RES_W(v), TS_RES_H(v))
                  : _snprintf(b + at, sizeof b - at, " resolution=native");
        } else if (i == TS_RANGEALLY || i == TS_RANGEENEMY || i == TS_SEATAI || i == TS_SEATRUSH ||
                   i == TS_DRAWKEY)
            k = _snprintf(b + at, sizeof b - at, " %s=0x%x", s_key[i].name,
                          (unsigned)read_val((TagpuSetting)i));
        else
            k = _snprintf(b + at, sizeof b - at, " %s=%s", s_key[i].name,
                          spelling((TagpuSetting)i, read_val((TagpuSetting)i)));
        if (k < 0) break;
        at += k;
    }
    b[sizeof b - 1] = 0;
    slog("%s gpu=%s window=%s gpumem=%d", b, s_gpu[0] ? s_gpu : "auto", s_winSet ? "set" : "-",
         s_gpumem);
}

/* ---- the monitors, the GPU and the window -------------------------------- */

void tagpu_settings_monitors(const char* const* names, int n)
{
    int i;
    if (n > MON_MAX) n = MON_MAX;
    for (i = 0; i < n; i++) lstrcpynA(s_monName[i], names[i] ? names[i] : "", MON_LEN);
    s_monCount = n;
    /* the stored name, resolved here and nowhere else: a monitor that is no
       longer attached reads as "none chosen", and util_default_monitor
       answers -- the name is kept, so plugging it back in restores it */
    s_val[TS_MONITOR] = -1;
    if (s_monStored[0])
        for (i = 0; i < n; i++)
            if (!lstrcmpiA(s_monName[i], s_monStored)) { s_val[TS_MONITOR] = i; break; }
    if (s_monStored[0] && s_val[TS_MONITOR] < 0)
        slog("monitor=%s is not attached - none is chosen (util_target_monitor)", s_monStored);
}

const char* tagpu_settings_gpu(void)
{
    return s_ignored ? "" : s_gpu;
}

void tagpu_settings_set_gpu(const char* name)
{
    if (!s_attached || s_ignored || !name) return;
    EnterCriticalSection(&s_io);
    if (lstrcmpiA(s_gpu, name)) {
        lstrcpynA(s_gpu, name, sizeof s_gpu);
        InterlockedIncrement(&s_dirty);
    }
    LeaveCriticalSection(&s_io);
}

void tagpu_settings_restoreoff(char* out, int cap)
{
    if (!out || cap <= 0) return;
    out[0] = 0;
    if (!s_attached || s_ignored) return;
    EnterCriticalSection(&s_io);
    lstrcpynA(out, s_restoreOff, cap);
    LeaveCriticalSection(&s_io);
}

int tagpu_settings_restoreoff_saved(const char* key)
{
    int yes;
    if (!s_attached || s_ignored || !key) return 0;
    EnterCriticalSection(&s_io);
    yes = !lstrcmpiA(s_restoreOffDisk, key);
    LeaveCriticalSection(&s_io);
    return yes;
}

void tagpu_settings_set_restoreoff(const char* key)
{
    if (!s_attached || s_ignored || !key) return;
    EnterCriticalSection(&s_io);
    if (lstrcmpiA(s_restoreOff, key)) {
        lstrcpynA(s_restoreOff, key, sizeof s_restoreOff);
        InterlockedIncrement(&s_dirty);
    }
    LeaveCriticalSection(&s_io);
}

int tagpu_settings_spacing_load(TsSpacing* out, int max)
{
    int n;
    if (!s_attached || s_ignored || !out || max <= 0) return 0;
    EnterCriticalSection(&s_io);
    n = s_nspacing < max ? s_nspacing : max;
    memcpy(out, s_spacing, (size_t)n * sizeof *out);
    LeaveCriticalSection(&s_io);
    return n;
}

int tagpu_settings_put_spacing(const TsSpacing* table, int n, int wait)
{
    TsSpacing kept[TS_SPACING_SAVED];
    int i, k = 0;
    if (!s_attached || s_ignored) return 1;            /* no say, nothing to hand over */
    for (i = 0; i < n && k < TS_SPACING_SAVED; i++) {
        const char* end = memchr(table[i].name, 0, TS_SPACING_NAME);
        size_t len = end ? (size_t)(end - table[i].name) : TS_SPACING_NAME;
        if (len < TS_SPACING_NAME && tagpu_settings_spacing_name_ok(table[i].name, len) &&
            table[i].cells >= 1 && table[i].cells <= TS_SPACING_MAX) {
            memset(&kept[k], 0, sizeof kept[k]);
            memcpy(kept[k].name, table[i].name, len);
            kept[k].cells = table[i].cells;
            k++;
        }
    }
    if (wait) EnterCriticalSection(&s_io);
    else if (!TryEnterCriticalSection(&s_io)) return 0;
    if (k != s_nspacing || memcmp(kept, s_spacing, (size_t)k * sizeof *kept)) {
        memset(s_spacing, 0, sizeof s_spacing);
        memcpy(s_spacing, kept, (size_t)k * sizeof *kept);
        s_nspacing = k;
        InterlockedIncrement(&s_dirty);
    }
    LeaveCriticalSection(&s_io);
    return 1;
}

int tagpu_settings_rtoggle_load(TsRangeToggle* out, int max)
{
    int n;
    if (!s_attached || s_ignored || !out || max <= 0) return 0;
    EnterCriticalSection(&s_io);
    n = s_nrtoggle < max ? s_nrtoggle : max;
    memcpy(out, s_rtoggle, (size_t)n * sizeof *out);
    LeaveCriticalSection(&s_io);
    return n;
}

int tagpu_settings_put_rtoggle(const TsRangeToggle* table, int n, int wait)
{
    TsRangeToggle kept[TS_RTOGGLE_SAVED];
    int i, k = 0;
    if (!s_attached || s_ignored) return 1;            /* no say, nothing to hand over */
    for (i = 0; i < n && k < TS_RTOGGLE_SAVED; i++) {
        const char* end = memchr(table[i].name, 0, TS_SPACING_NAME);
        size_t len = end ? (size_t)(end - table[i].name) : TS_SPACING_NAME;
        if (len < TS_SPACING_NAME && tagpu_settings_spacing_name_ok(table[i].name, len) &&
            rtoggle_ok(table[i].n, table[i].ally, table[i].enemy)) {
            memset(&kept[k], 0, sizeof kept[k]);
            memcpy(kept[k].name, table[i].name, len);
            kept[k].n = table[i].n;
            kept[k].ally = table[i].ally;
            kept[k].enemy = table[i].enemy;
            k++;
        }
    }
    if (wait) EnterCriticalSection(&s_io);
    else if (!TryEnterCriticalSection(&s_io)) return 0;
    if (k != s_nrtoggle || memcmp(kept, s_rtoggle, (size_t)k * sizeof *kept)) {
        memset(s_rtoggle, 0, sizeof s_rtoggle);
        memcpy(s_rtoggle, kept, (size_t)k * sizeof *kept);
        s_nrtoggle = k;
        InterlockedIncrement(&s_dirty);
    }
    LeaveCriticalSection(&s_io);
    return 1;
}

int tagpu_settings_reclaim_kind(void)
{
    int k;
    if (!s_attached || s_ignored) return 2;
    EnterCriticalSection(&s_io);
    k = s_rkind;
    LeaveCriticalSection(&s_io);
    return k >= 0 && k < RKINDS ? k : 2;
}

int tagpu_settings_put_reclaim_kind(int kind, int wait)
{
    if (!s_attached || s_ignored || kind < 0 || kind >= RKINDS) return 1;  /* no say, nothing to hand over */
    if (wait) EnterCriticalSection(&s_io);
    else if (!TryEnterCriticalSection(&s_io)) return 0;
    if (!s_rkindSet || s_rkind != kind) {
        s_rkind = kind;
        s_rkindSet = 1;
        InterlockedIncrement(&s_dirty);
    }
    LeaveCriticalSection(&s_io);
    return 1;
}

int tagpu_settings_window(int* x, int* y, int* w, int* h)
{
    if (!s_winSet) return 0;
    *x = s_win[0]; *y = s_win[1]; *w = s_win[2]; *h = s_win[3];
    return 1;
}

/* Records only: the write is the final flush's, once the render thread is
   joined (dd_Release) or at detach. */
void tagpu_settings_save_window(int x, int y, int w, int h)
{
    int f[4];
    f[0] = x; f[1] = y; f[2] = w; f[3] = h;
    if (!s_attached || s_ignored || !frame_ok(f)) return;
    /* at detach a held lock is an orphan (tagpu_settings_final) */
    if (s_detaching) {
        if (!TryEnterCriticalSection(&s_io)) return;
    } else {
        EnterCriticalSection(&s_io);
    }
    if (!s_winSet || memcmp(s_win, f, sizeof f)) {
        memcpy(s_win, f, sizeof f);
        s_winSet = 1;
        InterlockedIncrement(&s_dirty);
        slog("the windowed frame %d,%d %dx%d is kept for the next launch", x, y, w, h);
    }
    LeaveCriticalSection(&s_io);
}

/* ---- the two rows whose lever is a bare file ----------------------------- */

int tagpu_settings_ss(void)
{
    int v;
    if (exists("tagpu_ss.off")) return 1;
    return tagpu_settings_get(TS_SS, &v) ? v : 2;
}

void tagpu_settings_icons(int* scale, int* dist, int* fade)
{
    if (!tagpu_settings_get(TS_ICONSCALE, scale)) *scale = 100;
    if (!tagpu_settings_get(TS_ICONDIST, dist)) *dist = 100;
    if (!tagpu_settings_get(TS_ICONFADE, fade)) *fade = 33;
}

int tagpu_settings_radardots(void)
{
    int v;
    if (s_ignored) return 0;
    return tagpu_settings_get(TS_RADARDOTS, &v) ? v : s_key[TS_RADARDOTS].def;
}

int tagpu_settings_buildtime(void)
{
    int v;
    if (s_ignored) return 0;
    return tagpu_settings_get(TS_BUILDTIME, &v) ? v : s_key[TS_BUILDTIME].def;
}

int tagpu_settings_marklife(void)
{
    int v;
    return tagpu_settings_get(TS_MARKLIFE, &v) ? v : s_key[TS_MARKLIFE].def;
}

int tagpu_settings_drawkey(void)
{
    int v;
    return tagpu_settings_get(TS_DRAWKEY, &v) ? v : s_key[TS_DRAWKEY].def;
}

int tagpu_settings_drawkey_ok(int vk)
{
    if (vk < 0x08 || vk > 0xFE) return 0;
    switch (vk) {
    case VK_ESCAPE: case VK_TAB: case VK_RETURN: case VK_BACK:
    case VK_SHIFT: case VK_CONTROL: case VK_MENU: case VK_LSHIFT: case VK_RSHIFT:
    case VK_LCONTROL: case VK_RCONTROL: case VK_LMENU: case VK_RMENU: case VK_LWIN: case VK_RWIN:
    case VK_CAPITAL: case VK_NUMLOCK: case VK_SCROLL:
    case VK_F10: case VK_SNAPSHOT:
        return 0;
    }
    return 1;
}

int tagpu_settings_fps(void)
{
    int v;
    if (exists("tagpu_fps.on")) return 1;
    return tagpu_settings_get(TS_FPS, &v) ? v : 0;
}

int tagpu_settings_vsync(void)
{
    int v;
    return tagpu_settings_placement(TS_VSYNC, &v) ? v : s_key[TS_VSYNC].def;
}

int tagpu_settings_gpumem(void)
{
    return s_attached ? s_gpumem : 0;
}
