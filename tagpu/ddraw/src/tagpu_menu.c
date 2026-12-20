/* tagpu_menu.c -- the render-options screen (Phase F). API: tagpu_menu.h.

   THE ENGINE FACTS THIS RESTS ON, all read off pristine/TotalA.exe.pristine and
   written up in exe-reverse-engineering.md "The screen lifecycle":

   - `GUI_Load 0x4AA8F0(gi, name, flags)` -- __stdcall, ret 0xC -- turns `name`
     into the FILE PATH `<prefix at gi+0x9B6><name>`, and the prefix is the
     folder string at 0x502820 plus "\\" (0x4914CE through 0x49FBA0). Retail's
     is "guis"; a mod's exe or Patch Loader renames it ("guiE", "guiM", "guiP"),
     so our screens do not live there -- see GUI_DIR. The exe's screen-name
     table is never consulted, so a name we invent loads if the file exists.
   - It also STAMPS the name into `ControlsAry[0].name` (0x4AAC98:
     `strncpy(ctrls+2, name, 16)`), which is what `GUICONTROL_IsOnTop 0x4AB060`
     compares -- so the `name=` authored in the file is irrelevant, and ours has
     to match the string we leave in `main+0x37EA0`.
   - `flags & 0x400` suppresses GUI_Load's own closing repaint (0x4AACB5), which
     is what lets us place the panel BEFORE the screen is first drawn: it is
     centred, and the `.GUI` cannot know the resolution.
   - `UpdateIngameGUI 0x491D70` pops until `IsOnTop(gi, main+0x37EA0)`, at 21
     call sites -- so anything pushed over the world is popped again unless that
     buffer names it. We write the buffer, load that same string, and CLOSE by
     restoring the buffer and letting the engine pop us. We never call GUI_Pop.
   - `gi+0xCCA` is the screen's DEFERRED-REPAINT flag. Twenty-odd
     state-changing GUI calls set it (there are bare accessors at 0x49FA90
     set / 0x49FAB0 clear) and there is exactly
     ONE reader, 0x4AA0AF inside the GUI pump: `if (flag == 1) { flag = 0;
     GUI_StageUpdateDraw(gi, top->flags | 0x40); }`. So it is not a
     precondition of anything -- it is the engine's own way of asking for the
     repaint we would otherwise ask for by hand, and it repaints with the
     SCREEN'S flags rather than a bare 0x40. We set it and let the pump draw.
   - `GUIGADGET_SetStatus 0x4A1080(gi, name, value)` -- __stdcall, ret 0xC --
     is a name scan plus `mov [rec+0x137],cl`, no clamp, no callback, no
     redraw.
     THE ENGINE DOES ADVANCE THE CLICKED ROW ITSELF -- 0x4A6EC8, 0x4A9DB6 and
     0x4AA377 all `inc` +0x137, the last wrapping against the count at +0x136
     and skipped when `grayedout` bit 0 is set (0x4AA36A). So OnCommand
     advances OUR MODEL and push_stages re-writes EVERY row, which overwrites
     what the engine did. Do not also advance the gadget field, and do not drop
     the re-push: either way every click would move two stages.

   WHERE THE WORK RUNS. `before_update()` is an observer on DrawGameScreen
   0x468CF0 -- not UpdateIngameGUI 0x491D70, which starves, because all 21 of
   its call sites are transition handlers rather than the frame loop. So
   it is on the game thread and runs immediately before the engine reconsiders
   the GUI stack -- the one moment at which pushing a screen cannot race the
   pop loop. `OnCommand` is the engine calling us, also on the game thread, and
   it does NOT write the file: it records the value in the settings store and
   the store is written from the render thread in tagpu_menu_present(). */
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "tagpu_log.h"
#include "tagpu_restore_guard.h"

#include "dd.h"
#include "config.h"
#include "utils.h"
#include "hook.h"
#include "tagpu_detour.h"
#include "tagpu_classicpp.h"
#include "tagpu_ufo.h"
#include "tagpu_gaf.h"
#include "tagpu_menu.h"
#include "tagpu_hud.h"
#include "tagpu_vk.h"
#include "tagpu_settings.h"
#include "tagpu_board.h"
#include "tagpu_profiles.h"
#include "tagpu_resource.h"
#include "tagpu_opt.h"
#include "tagpu_art.h"
#include "tagpu_replays.h"
#include "tagpu_hudinput.h"
#include "tagpu_hudstate.h"
#include "tagpu_hudart.h"
#include "tagpu_wiki.h"
#include "tagpu_wikistate.h"
#include "tagpu_sharetick.h"
#include "tagpu_topbar.h"
#include "tagpu_packet_pub.h"
#include "tagpu_reclaim.h"
#include "tagpu_vpwide.h"
#include "tagpu_zoom.h"

/* the engine's Visuals options: the section "owned by the store" below */
static void eng_push(int what);
static int  eng_owned(void);
static int  eng_resolve(int stored, int* w, int* h);
static int  eng_shadows_bit(void);
static void eng_set_shadows(int on);
enum { ENG_GAMMA = 1, ENG_BITS = 2, ENG_RES = 4, ENG_ALL = 7 };
#define OFF_OPTWORD       0x37F06u      /* WORD                                 */
#define OFF_GAMMA         0x37F08u      /* signed dword, 0..20                  */
#define OFF_INGAME        0x2A44u       /* & 4: a game is in progress           */
#define OFF_BAKEHEAP      0x1437Bu      /* this for the re-bake 0x437C80        */
#define OFF_SOUND         0x10u         /* the sound object                     */
#define SND_MIXING        0x2Cu         /* its MixingBuffers, set by 0x4CF210   */
#define OPT_AA            0x0002u
#define OPT_SHADOWS       0x001Cu       /* Shadow | TShadow | FShadow           */
#define OPT_SHADING       0x0020u
#define OPT_DITHERFOG     0x0040u
#define VA_OPT_LOAD       0x0042F9A0u   /* registry options load, void          */
#define VA_OPT_STASHBACK  0x0045CAE0u   /* the stash -> main, void              */
#define VA_SETGAMMA       0x004BA590u   /* stdcall(float factor), ret 4         */
#define VA_REBAKE         0x00437C80u   /* thiscall, this = [main+0x1437B]      */
#define VA_GAMMA_CB       0x0045BD20u   /* GAMMA's slider callback, stdcall ret 8 */
#define VA_VIDSLDR_CB     0x0045BBF0u   /* VIDSLDR's, the same shape            */
#define G_SLIDER_CB       0x144u        /* a gadget's slider callback [DISASSEMBLED 0x4A42DF] */

/* ---- the engine ---------------------------------------------------------- */
#define TA_MAIN         0x00511DE8u     /* TAdynmemStruct**                    */
#define OFF_GUIINFO         0x519u      /* main + this = GUIInfo               */
#define OFF_TOPGUI          0x531u      /* main + this = gi->TheActive_GUIMEM  */
#define OFF_EXPECT        0x37EA0u      /* the screen the engine keeps on top  */
#define OFF_SELW          0x37F1Bu      /* the Screen Size row's own w and h,  */
#define OFF_SELH          0x37F1Fu      /* written by VIDSLDR's callback 0x45BBF0 */
#define VA_GUI_LOAD     0x004AA8F0u
#define VA_SETSTATUS    0x004A1080u
#define VA_SETGRAYED    0x004A1250u     /* (gi, name, grayed): see push_stages */
#define VA_STAGEDRAW    0x004A81E0u
#define VA_SETDIRTY     0x0049FA90u     /* gi+0xCCA = 1: repaint at the pump   */
#define VA_ACTDONE      0x004AB0A0u     /* gi->UIChange_f = -1: see menu_accept */
#define VA_DRAWLOCK     0x004C2470u     /* the counted pair GUI_Load draws under */
#define VA_DRAWUNLOCK   0x004C2870u
#define VA_UPDGUI       0x00491D70u
#define VA_GUI_POP      0x004A9660u     /* GUI_Pop(gi): also answers the pump  */
#define VA_DRAWSCREEN   0x00468CF0u     /* the per-frame game-thread function  */
#define VA_POSTGUI      0x0046A308u     /* DrawGameScreen, just past the GUI   */
#define VA_GAFBLIT      0x004B7F90u     /* CopyGafToContext(ctx, frame, x, y)  */
#define VA_FILEOPEN     0x004BBC40u     /* the engine's own path open          */
#define VA_GAFLOAD      0x004B8C60u     /* -> a bank                           */
#define VA_GAFFIND      0x004B8D40u     /* (bank, name) -> entry, or NULL      */
#define GI_COMMONGUI    0x04            /* gi + this = commongui's bank        */

#define GM_CTRLS  0x04
#define GM_ONCMD  0x08
#define GM_REBLIT 0x14                  /* int: 1 = 0x4AB0B0 blits the screen at the next compose */
#define GM_CTX    0x0C
#define G_NAME    0x02
#define G_XPOS    0x13
#define G_YPOS    0x15
#define G_WIDTH   0x17
#define G_HEIGHT  0x19
#define G_COLORF  0x1F                  /* an id=5's ink in a .fnt face        */
#define G_FONT    0x28                  /* which id=7 record of the screen     */
#define G_ACTIVE  0x29
#define G_SEQ     0x2F                  /* an id=1's picture: a GAF sequence   */
#define G_HELP    0x33
#define G_HELP_N  0x80
#define G_FRAME   0xB8                  /* an id=12's picture: a GAF frame     */
#define G_FONTPTR 0xD6                  /* an id=7's loaded font               */
#define G_PRESSED 0x138
#define G_BASEFRAME 0x13B
#define G_STATUS  0x137                 /* status_curnt                        */
#define G_GRAYED  0x13C
#define GI_UICHANGE 0x60                /* gi+0x60 = main+0x579                */
#define GI_BUTTON   0x58                /* int: the click's button, 1 left, 2 right */
#define STRIDE    0x15B
#define GUI_RECORDS 200                 /* GUI_Load 0x4AAA68/0x4AAA95: fixed allocation */

typedef void* (__stdcall *gui_load_fn)(void* gi, const char* name, int flags);
typedef int   (__stdcall *set_status_fn)(void* gi, const char* name, int value);
typedef int   (__stdcall *set_grayed_fn)(void* gi, const char* name, int grayed);
typedef int   (__stdcall *stage_draw_fn)(void* gi, int flags);
typedef void  (__stdcall *set_dirty_fn)(void* gi);
typedef void  (__stdcall *act_done_fn)(void* gi);
typedef int   (__stdcall *upd_gui_fn)(int);
typedef void  (__stdcall *gui_pop_fn)(void* gi);
typedef void  (__cdecl   *lock_fn)(void);
typedef void  (__stdcall *gaf_blit_fn)(void* ctx, const void* frame, int x, int y);
typedef int   (__stdcall *file_open_fn)(const char* path);
typedef void* (__stdcall *gaf_load_fn)(const char* path);
typedef void* (__stdcall *gaf_find_fn)(void* bank, const char* name);
typedef void  (__stdcall *set_label_fn)(void* gi, const char* name, const char* text);
typedef void  (__cdecl   *void_fn)(void);

/* the in-game menu over the world, as the engine itself tests it (0x37EBE, 0x2BEE: see
   tagpu_menu_modal), and Leave's question */
#define OFF_GUISTATE      0x37EBEu      /* u16: bit 0 the options stack, 2 TALK, 5, 6 SHARE, 11 */
#define OFF_GUISTATE2     0x2BEEu       /* u8: bits 5-7                        */
/* the in-game wiki's two engine facts (tagpu_menu_single_player, tagpu_menu_pause_hold) */
#define OFF_NETGAME       0x2A44u       /* u8: bit 0 a network game            */
#define OFF_PAUSE         0x38A51u      /* u16: bit 0 single player's pause    */
/* the player's sound settings, as 0x47F0C0 and 0x47FD70 test them (tagpu_menu_sound) */
#define OFF_FXVOL         0x37F0Cu      /* dword: 0 skips every play (0x47FEA8, 0x47F10C)       */
#define OFF_UNITCHAT      0x37F17u      /* u8: a reply passes when its priority > 10 - this     */
#define OFF_SOUNDBITS     0x37F19u      /* u8: & 7 Sound Mode, 0x40 speechfx                    */
#define VA_NODSOUND       0x0051E690u   /* int: the engine has no DirectSound                   */
#define VA_WINSOUND       0x0051E694u   /* int: plays through PlaySoundA, not DirectSound       */
#define VA_SETLABEL       0x004A07D0u   /* (gi, name, text): the TOP screen, by name; copies 0x80
                                           bytes and sets gi+0xCCA itself (0x4A085E) */
#define VA_YESORNO        0x00460680u   /* the in-game YESORNO opener, void cdecl */
#define VA_YESORNO_KIND   0x00512FF8u   /* int: which question it asks; 0 = quit to the menu */
#define YESORNO_SCREEN    "YESORNO.GUI"

/* DrawGameScreen's prologue: `sub esp,0x214`.

   THE TICK IS HERE AND NOT ON UpdateIngameGUI. UpdateIngameGUI has 21 call
   sites and NONE of them is the frame loop -- they
   are transition and teardown handlers (0x460630 calls the level teardown
   0x491B60 first) -- so an observer there is called on GUI events only, and a
   poll hung off it never runs. Measured: with the tick there, creating the
   trigger file did nothing at all and the module logged nothing, because
   `before` was never entered while the game just ran. DrawGameScreen 0x468CF0
   (tools/ta_symbols.txt, 4 call sites) is THE per-frame game-thread function,
   and its entry is before any of the frame's drawing -- so a screen pushed
   here is drawn by the same frame and nothing is done mid-composite. */
static const unsigned char DRAW_STOLEN[6] = { 0x81, 0xEC, 0x14, 0x02, 0x00, 0x00 };
/* 0x46A308: `mov edx,ds:0x511de8`, immediately after DrawGameScreen's own GUI
   draw (0x46A303 calls 0x4AB170) and before the flip. That is where the
   trigger goes: over the finished bar, through the engine's own blitter, so
   it lands in the back buffer every flip presents. On the Vulkan lane the
   wiki's layer draws it instead while the wiki is drawn (draw_trigger), and
   then the engine's surface and `tacli shot` do not show it. */
static const unsigned char POST_STOLEN[6] = { 0x8B, 0x15, 0xE8, 0x1D, 0x51, 0x00 };

/* ---- the geometry ------------------------------------------------------- */
/* A WINDOW IN THE MIDDLE OF THE VIEW, one tab of options at a time, at one of two sizes: the large
   one wherever the view holds it, the small one below that (panel_size). Its tabs, its help line
   and its two buttons sit at its edges; the rows between them belong to the tab shown
   (panel_layout), two columns of them under section headings.

   THE PANEL NEVER REACHES THE SIDE BAR. The strip of the side bar between the minimap and the
   ORDERS buttons belongs to no GUI window: the engine draws it once a level and never again, so a
   panel over it leaves its pixels there after it closes -- MEASURED 2026-11-09 at 640x480 with a
   608-px panel: two labels stayed through the close, a select and a deselect. The small window
   fits the smallest screen between its bars, which the two asserts below hold. */
#define PANEL_WS  496                   /* the small window                    */
#define PANEL_HS  404
#define PANEL_WL  640                   /* the large one: a GAF frame may be   */
#define PANEL_HL  424                   /* no wider (TAGPU_GAF_DECMAX)         */
#define SIDE_W    128                   /* the side bar's width at 640x480     */
#define MARGIN     16                   /* the trigger's, and the window's     */
#define BAR_H      32                   /* the top bar: rows 0..31             */
typedef char menu_panel_clears_bars[(2 * BAR_H + PANEL_HS <= 480) ? 1 : -1];
typedef char menu_panel_clears_side[(SIDE_W + PANEL_WS + MARGIN <= 640) ? 1 : -1];
typedef char menu_panel_is_a_frame[(PANEL_WL <= TAGPU_GAF_DECMAX && PANEL_HL <= TAGPU_GAF_DECMAX) ? 1 : -1];
#define PAD_X      14                   /* the window's own margins            */
#define PAD_Y      10
#define TAB_Y      35
#define TAB_H      31                   /* BUTTONS0's tall plate               */
#define TAB_GAP     4
#define BODY_Y     76                   /* the first section's heading         */
#define SECT_H     20                   /* a heading's height                  */
#define SECT_GAP    8                   /* under a section's last row          */
#define RULE_X     64                   /* a heading's rule starts past it     */
#define ROW_PITCH  24
#define ROW_H      20                   /* the stage plate, 120 x 20 whatever  */
#define CTL_W     120                   /* the gadget says (gui-gadgets 10.2)  */
#define STRIP_H    32                   /* the help line                       */
#define REST_W    156                   /* "Restore Tab Defaults" in its plate */
#define DONE_W     96
#define TRIG       28                   /* 2 px of bar above and below         */

/* ---- the rows ------------------------------------------------------------ */
/* Every row is live. There is no row that switches the mouse-wheel zoom
   itself: tagpu_zoom_init() installs byte patches once at attach, so such a
   row would light green and change no pixel until the next launch. The mega
   map wheel row is live: tagpu_zoom.c reads the binding at every notch. The
   menu keeps the invariant that NO ROW NEEDS A RESTART (renderers.md 2.10), and
   the FPS counter honours it: tagpu_fps.c polls its trigger on the render
   thread and tagpu_vk_fps.c builds its pipeline on first use. Vsync does too:
   the render thread reads the store every frame and the lane rebuilds its
   swapchain when the answer changes (render_vk.c). */
enum { R_STYLE, R_ASSETS, R_LIGHT, R_SHADOWS, R_SHADOWQ, R_SS, R_FPS, R_VSYNC, R_EDGE, R_RESOURCE, R_QUICK, R_BUILDTIME,
       R_FORMATION, R_SMARTSEL, R_WHEEL, R_MEGAZOOM, R_RADARDOTS, R_MARKLIFE, R_DRAWKEY,
       R_RANGES, R_RSHIFT, R_RCURSOR, R_RSVIEW, R_RSENSOR, R_RGROUND, R_RAIR, R_RNUKE, R_RCANNON, R_RLRPC,
       R_MODE, R_SIZE, R_SIZEGO, R_GPU, R_COUNT };

typedef struct {
    const char* name;                   /* the gadget name in the .GUI         */
    const char* label;                  /* its id=5 label, on the SAME line     */
    const char* text;                   /* pipe-separated stage labels          */
    int         stages;
    const char* help;                   /* the in-game panel's help line        */
} Row;

static Row s_row[R_COUNT] = {
    { "STYLE",   "Renderer",          "Classic|Classic++|Custom", 3,
      "Classic is the original look. Classic++ adds lighting." },
    /* the third stage is On as the player chose it and Off because the
       restorer turned itself off on this driver (tagpu_restore_guard.h); a
       click on it is the retry (tagpu_menu_oncommand) */
    { "ASSETS",  "Undithered assets", "Off|On|Off (driver)",      3,
      "Smooths out the dithering in the original artwork." },
    { "LIGHT",   "Dynamic lighting",  "Off|On",                   2,
      "Lights the ground and units by the way they face." },
    { "SHADOWS", "Shadows",           "Off|Hard",                 2,
      "Units and buildings cast shadows on the ground." },
    { "SHADOWQ", "Shadow quality",    "Low|Med|High|Ultra",       4,
      "Not available with hard shadows." },
    { "SS",      "Supersampling",     "Off|2x",                   2,
      "Draws the world at twice the size, then smooths it down." },
    { "FPS",     "FPS counter",       "Off|On",                   2,
      "Shows the frame rate in a corner." },
    /* FIFO or IMMEDIATE present (tagpu_vk.c) and the frame limiter's one cap
       (fps_limiter.c); the front-end screen shows it in the WINDOW column
       (build_visuals_gui) */
    { "VSYNC",   "Vsync",             "Off|On",                   2,
      "Stops the picture tearing." },
    /* what the view shows past the map: the world reflected, or the engine's
       black (bar-camera-port.md 1.2) */
    { "EDGE",    "Map edge",          "Black|Mirror",             2,
      "What you see past the edge of the map." },
    { "RESOURCE", "Resource snapping", "Off|1|2|3|4|5|6|7|8",      9,
      "How far an extractor jumps to reach a deposit." },
    { "QUICKBUILD", "Quick mex/geo",    "Off|On",                   2,
      "A click on a deposit or vent orders the extractor for it." },
    /* the time left over what is being built (tagpu_buildtime.c, read every frame). The in-game
       panel's alone, as Mega map zoom in is. */
    { "BUILDTIME", "Build time left",   "Off|On",                   2,
      "Shows how long each thing being built still needs." },
    /* the drag that lays the selection out along a line (tagpu_formation.c,
       read at each press). The in-game panel's alone, as Mega map zoom in is. */
    { "FORMATION", "Formation move",    "Off|On",                   2,
      "Drag an order to spread the selection along a line." },
    /* a box takes the army first, then builders, then buildings (tagpu_smartsel.c, read at each
       release). The in-game panel's alone, as Formation move is. */
    { "SMARTSEL",  "Smart select",      "Off|On",                   2,
      "A box takes the army first, then builders, then buildings." },
    /* which wheel engages the mega map; the other one zooms (tagpu_zoom.c,
       wheel_is_mega). The second stage is TADR's binding. A play option of
       the mod's, held per mod in profiles\<id>.ini as Quick Build is. */
    { "MEGAWHEEL", "Mega map wheel",    "Ctrl+wheel|Wheel",         2,
      "Which wheel opens the mega map. The other one zooms." },
    /* where leaving it lands (tagpu_zoom.c, NOTCH.tadr). The in-game panel's
       alone: the front-end screen has no slot left (vis_shown). */
    { "MEGAZOOM", "Mega map zoom in",   "Zoom to mouse|TADR default", 2,
      "Where the view lands when you leave the mega map." },
    /* a radar contact's dot in the world view at every level, or only where the
       icons come in (tagpu_icon.c, read every frame). The in-game panel's
       alone, as Mega map zoom in is. */
    { "RADARDOTS", "Radar dots",        "Zoomed out|Always",        2,
      "When radar contacts show as dots." },
    /* how long the drawing board's lines and markers stay (tagpu_board.c, read every frame). The
       in-game panel's alone, as Mega map zoom in is. */
    { "MARKLIFE",  "Board marks",       "Fade 60 s|Until erased",   2,
      "How long your drawings stay on the map." },
    /* the drawing board's key: a plain button whose caption is the key's name, rewritten on the
       open panel (drawkey_tick); a click arms the board's binding (tagpu_board_bind), and the next
       key pressed is the key. The in-game panel's alone, as Mega map zoom in is. */
    { "DRAWKEY",   "Draw key",          "",                         0,
      "Click, then press the key to draw with." },
    /* the weapon range rings (tagpu_rangeown.c, which reads the store every
       frame): on, the attack rings only under Shift, the rings of the unit
       under the cursor -- BAR's gui_attackrange_gl4 options --, the own and
       allied radar, sonar and jammer coverage (BAR's sensor range widgets),
       the coverage of a building being placed (BAR's sensor preview
       widgets), and per defense class the sides whose rings show, BAR's
       gui_defenseRange. The two sensor rows are the rings' neighbours and not
       their options. The in-game panel's alone, as Mega map zoom in is. */
    { "RANGES",    "Range rings",       "Off|On",                   2,
      "Shows weapon ranges as rings on the ground." },
    { "RSHIFT",    "Attack rings",      "Always|Shift held",        2,
      "When the rings of selected units show." },
    { "RCURSOR",   "Cursor range",      "Off|On",                   2,
      "Shows the range of the unit under the cursor." },
    { "RSVIEW",    "Sensor ranges",     "Off|On",                   2,
      "Radar, sonar and jammer cover, yours and your allies'." },
    { "RSENSOR",   "Sensor preview",    "Off|On",                   2,
      "The cover of a radar, sonar or jammer as you place it." },
    { "RGROUND",   "Ground defense",    "None|Enemy|Allied|Both",   4,
      "Whose ground defenses show their range." },
    { "RAIR",      "Air defense",       "None|Enemy|Allied|Both",   4,
      "Whose air defenses show their range." },
    { "RNUKE",     "Nuke defense",      "None|Enemy|Allied|Both",   4,
      "Whose anti-nukes show their range." },
    { "RCANNON",   "Cannon defense",    "None|Enemy|Allied|Both",   4,
      "Whose cannons show their range." },
    { "RLRPC",     "LRPC defense",      "None|Enemy|Allied|Both",   4,
      "Whose long range cannons show their range." },
    /* the screen: the front end's Display mode, Screen Size and GPU rows, in the game. The size is
       chosen on one row and put in force by the next, because putting it in force rebuilds the
       screen under the pointer; both are plain buttons, the first's caption rewritten on the open
       panel (caption_tick). The GPU row's stages are the front end's (tagpu_menu_init). */
    { "DISPMODE",  "Display mode",      "Window|Fullscreen",        2,
      "Plays in a window, or fills the monitor." },
    { "SCREENSIZE", "Screen size",      "",                         0,
      "Left click for a larger size, right click for a smaller one, then click Apply." },
    { "SIZEGO",    "Use this size",     "Apply",                    0,
      "Changes the game to the size chosen above." },
    { "GPUPICK",   "Graphics card",     "Auto",                     1,
      "Which graphics card draws the game." },
};

/* THE IN-GAME PANEL'S TABS AND SECTIONS. A new option is a row in s_row and its number in a section
   here; a new group is a section, or a tab. panel_layout refuses a table that leaves a row out,
   names one twice or overfills a column, and then the menu does not arm, saying so in the log. */
enum { T_GRAPHICS, T_CONTROLS, T_MAP, T_RANGES, T_COUNT };
static const struct { const char* name; const char* text; } s_tabs[T_COUNT] = {
    { "TABGRAPHICS", "Graphics" },
    { "TABCONTROLS", "Controls" },
    { "TABMAP",      "Map"      },
    { "TABRANGES",   "Ranges"   },
};
#define SECT_ROWS 10                    /* a column holds nine; -1 ends a list  */
static const struct { int tab, col; const char* title; signed char row[SECT_ROWS]; } s_sect[] = {
    { T_GRAPHICS, 0, "Picture",  { R_STYLE, R_ASSETS, R_LIGHT, R_SHADOWS, R_SHADOWQ, R_SS, -1 } },
    { T_GRAPHICS, 1, "Screen",   { R_MODE, R_SIZE, R_SIZEGO, R_GPU, R_VSYNC, -1 } },
    { T_GRAPHICS, 1, "Display",  { R_FPS, R_EDGE, -1 } },
    { T_CONTROLS, 0, "Orders",   { R_FORMATION, R_SMARTSEL, -1 } },
    { T_CONTROLS, 1, "Building", { R_RESOURCE, R_QUICK, R_BUILDTIME, -1 } },
    { T_MAP,      0, "Mega map", { R_WHEEL, R_MEGAZOOM, R_RADARDOTS, -1 } },
    { T_MAP,      1, "Drawing",  { R_MARKLIFE, R_DRAWKEY, -1 } },
    { T_RANGES,   0, "Rings",    { R_RANGES, R_RSHIFT, R_RCURSOR, -1 } },
    { T_RANGES,   0, "Sensors",  { R_RSVIEW, R_RSENSOR, -1 } },
    { T_RANGES,   1, "Defenses", { R_RGROUND, R_RAIR, R_RNUKE, R_RCANNON, R_RLRPC, -1 } },
};
#define SECT_N ((int)(sizeof s_sect / sizeof s_sect[0]))

/* every gadget of the panel but record 0, at its record's own index: what the .GUI is written from
   at attach and the loaded records are placed from at each open */
enum { K_GROUND, K_TITLE, K_PROFILE, K_TAB, K_SECT, K_RULE, K_LABEL, K_ROW, K_HELP, K_RESTORE, K_DONE, K_FONT };
typedef struct {
    int         kind, id, tab, arg;     /* tab -1: on every tab; arg: a tab, a row, a font */
    const char* name;
    const char* text;
    int         x, y, w, h;
} Gad;
#define GAD_MAX 160                     /* GUI_RECORDS bounds it               */
static Gad s_gad[GAD_MAX];
static int s_ngad;                      /* records 1..s_ngad                   */
static int s_pw = PANEL_WS, s_ph = PANEL_HS;   /* the size laid out            */
static int s_tab;                       /* the tab shown, kept between opens   */

/* A class row's stage is its class's two bits of the store's masks: 1 the
   enemies' (`rangeenemy`), 2 the allies' (`rangeally`). */
static const unsigned RCLASS_BIT[5] = {
    TS_RC_GROUND, TS_RC_AIR, TS_RC_NUKE, TS_RC_CANNON, TS_RC_LRPC
};
#define R_IS_CLASS(r) ((r) >= R_RGROUND && (r) <= R_RLRPC)

/* Renderer stages. Custom is DERIVED, never clicked into: clicking the row
   alternates Classic and Classic++, and touching any row below makes it read
   Custom (renderers.md 2.10). */
enum { STYLE_CLASSIC, STYLE_PP, STYLE_CUSTOM };

/* Shadows: the UI order and the cfg's are not the same number, because the
   cfg's is 0 none / 1 SOFT / 2 HARD and the row offers them in the order a
   player reads them in. This table is the mapping.

   THERE IS NO `Soft` STAGE, AND THAT IS HONESTY RATHER THAN A CHOICE.
   `shadows=1` is the map-anchored depth map, which has no producer
   (tagpu_vk_shadow.h), so the stage would be Off wearing another name. It
   comes back the day a producer does, and `shadows=1` in a hand-written cfg is
   still read -- it simply draws nothing, and `read_state` below then shows
   this row as Off, which is what the player is actually getting.
   [tagpu_classicpp.c's `shadow_defaults`.] */
static const int SHADOW_VAL[2] = { TAGPU_SHADOWS_OFF, TAGPU_SHADOWS_HARD };
#define SHADOWS_HARD_STAGE 1
/* Shadow quality -> shadowres=, whose own range is 256..4096 (tagpu_classicpp.c).
   IT SIZES THE SOFT MAP AND NOTHING ELSE, so with no soft map it changes no
   pixel and `row_greyed` greys it. */
static const int SHADOWQ_VAL[4] = { 512, 1024, 2048, 4096 };

/* ---- the panel's own art -------------------------------------------------
   NONE OF IT COMES FROM THE ARCHIVE. The ground, the tabs' plates, the wide
   plate and the sections' rules are frames of our own in this module's memory
   (a frame's header with +0x10 a real pointer, as the trigger's is), composed
   from the player's own install and given to the loaded records after stage 1
   (panel_dress): an id=12 draws the frame pointer at +0xB8 (0x4A5E86), an id=1
   the sequence at +0x2F (0x4A6062). Stage 1 looks both up by the gadget's name
   (0x4A8B44, 0x4A8DCD), finds neither in our screen's bank, which has no file,
   nor in commongui, and writes NULL to the one and a stock plate to the other;
   the teardown frees neither field (0x4A9562..0x4A95C0).

   THE DRAWN FALLBACK IS IN PALETTE INDICES, the dark warm ramp 55..63 of TA's
   palette, which is where tools/guipanel.py's colours already sit. */
#define UFO_FILE   "impure-patch.ufo"
#define SCREEN     "RENDER.GUI"
/* OUR SCREENS' FOLDER IN THE ARCHIVE, and the prefix GUI_Load reads them with.
   Not the engine's gui folder: a mod renames that one, at run time when a
   Patch Loader does it (Total Mayhem's patches "guis" into "guiM" after the
   exe is mapped), and ships its own VISUALS.GUI there, which an archive later
   in the engine's order would shadow ours with. A folder only we write has
   neither problem; `gui_redirect` points GUI_Load at it for our names only. */
#define GUI_DIR    "impure"
#define ON_FILE    "tagpu_menu.on"
#define OFF_FILE   "tagpu_menu.off"
#define OPEN_FILE  "tagpu_menu.open"    /* the spike's stand-in for the trigger */
/* The levers over the store's rows (tagpu_settings.h): a row one of these
   holds is greyed, showing the lever's value. */
#define SS_OFF     "tagpu_ss.off"
#define FPS_ON     "tagpu_fps.on"
#define CPP_ON     "tagpu_classicpp.on"
#define CPP_OFF    "tagpu_classicpp.off"
#define EDGE_ON    "tagpu_mirror.on"
#define EDGE_OFF   "tagpu_mirror.off"
#define FORM_ON    "tagpu_formation.on"
#define FORM_OFF   "tagpu_formation.off"
#define SMART_ON   "tagpu_smartsel.on"
#define SMART_OFF  "tagpu_smartsel.off"
#define POLL_MS    250

/* The trigger's ink walks the SAME ramp, re-hung around a lighter ground than
   the Cavedog logo's because the bar's own texture is index 62 and the logo's
   ink is 52 % that value -- laid on the bar it would be invisible. The body
   goes below the bar (63) and the outline above it. Three states, and the
   change is a slide along the ramp rather than a second picture, which is
   what the logo does (renderers.md 2.10). */
enum { TS_NORMAL, TS_OVER, TS_PRESSED, TS_COUNT };
static const unsigned char TRIG_INK[TS_COUNT][3] = {
    { 59, 61, 63 },                     /* outline, inner shade, core          */
    { 57, 60, 63 },
    { 60, 62, 63 },
};
/* Bumped whenever the generated .GUI changes, so a stale archive beside a new
   DLL is impossible: the archive is rewritten every launch anyway, and this is
   what says so in the log. */
#define UFO_STAMP  "tabs-2"

static int    s_installed;
static int    s_nrows = R_COUNT;
static void*  s_gm;                     /* our GUIMEMSTRUCT while open, else 0 */
static char   s_saved[16];              /* what main+0x37EA0 held              */
static int    s_stage[R_COUNT];
static volatile LONG s_vkDirty;         /* the GPU row moved: the store's gpu= */
static DWORD  s_lastPoll;
static int    s_want;
static int    s_fresh;                  /* the next open is the PLAYER'S open  */
static int    s_reblit;                 /* the next open marks the screens under it (reblit_under) */
static int    s_fileWas;                /* the trigger file, sampled on edges  */
static int    s_pressed;                /* the sprocket is held down           */
static int    s_drawTrigger;            /* the post-GUI observer is installed  */
static int    s_barCog;                 /* tagpu_menu_bar_cog: game thread     */
static unsigned char s_trigPix[TS_COUNT][TRIG * TRIG];
static unsigned char s_trigFrame[TS_COUNT][0x18];

static void mlog(const char* m)
{
    tagpu_log(m);
}

static int exists(const char* p)
{
    return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES;
}

/* The row indices, and what tools/guipanel.py calls each of them. */
#define IX_EDGE          63     /* the outer keyline, and a recess's sunken lip */
#define IX_BEVEL_HI      55
#define IX_BEVEL_LO      59
#define IX_GROUND_HI     58     /* the face, lit end of the vertical ramp       */
#define IX_GROUND_MID    59
#define IX_GROUND_LO     60     /* ...and its shaded end                        */
#define IX_RECESS_HI     61
#define IX_RECESS_LO     62
#define IX_RECESS_LIGHT  56     /* a recess's lit bottom/right lip              */
#define IX_RULE          91     /* a section rule's lit lower line              */
#define IX_BOLT_HI       55
#define IX_BOLT_LO       59
#define IX_KEY            0     /* the frame's transparency index -- never drawn */

#define PAD         2

/* THE FRAMES ARE NOT ALL ONE SIZE, so the pixel helpers carry their
   surface rather than reading a size of their own. */
typedef struct { unsigned char* p; int w, h; } Surf;

static void px(Surf* s, int x, int y, unsigned char v)
{
    if (x >= 0 && x < s->w && y >= 0 && y < s->h) s->p[y * s->w + x] = v;
}

static void hline(Surf* s, int x0, int x1, int y, unsigned char v)
{
    for (; x0 <= x1; x0++) px(s, x0, y, v);
}

static void vline(Surf* s, int x, int y0, int y1, unsigned char v)
{
    for (; y0 <= y1; y0++) px(s, x, y0, v);
}

static void fillrect(Surf* s, int x, int y, int w, int h, unsigned char v)
{
    int i, j;
    for (j = 0; j < h; j++) for (i = 0; i < w; i++) px(s, x + i, y + j, v);
}

/* A sunken band: dark lip above and left, lit lip below and right -- guipanel's
   recess(), which is what every stock runtime panel paints and what makes a
   stagebuttn plate sit IN the panel rather than on it. */
static void recess(Surf* s, int x, int y, int w, int h)
{
    int j;
    for (j = 1; j < h - 1; j++)
        fillrect(s, x + 1, y + j, w - 2, 1,
                 (unsigned char)(j * 2 < h ? IX_RECESS_HI : IX_RECESS_LO));
    hline(s, x, x + w - 1, y, IX_EDGE);
    vline(s, x, y, y + h - 1, IX_EDGE);
    hline(s, x, x + w - 1, y + h - 1, IX_RECESS_LIGHT);
    vline(s, x + w - 1, y, y + h - 1, IX_RECESS_LIGHT);
}

static void bolt(Surf* s, int cx, int cy)
{
    int i, j;
    for (j = -3; j <= 3; j++)
        for (i = -3; i <= 3; i++) {
            int r2 = i * i + j * j;
            if (r2 <= 9)  px(s, cx + i, cy + j, IX_BOLT_LO);
            if (r2 <= 2)  px(s, cx + i, cy + j, IX_BOLT_HI);
        }
}

/* The ground when the player's install has no panelling to compose it from: tools/guipanel.py's
   face -- a vertical ramp, a black keyline and a top-left-lit bevel. */
static void draw_panel(Surf* s)
{
    int y;
    for (y = 0; y < s->h; y++) {
        int t = y * 3 / s->h;               /* three steps is all the ramp has */
        fillrect(s, 0, y, s->w, 1,
                 (unsigned char)(t == 0 ? IX_GROUND_HI :
                                 t == 1 ? IX_GROUND_MID : IX_GROUND_LO));
    }
    for (y = 0; y < 2; y++) {
        hline(s, y, s->w - 1 - y, y, IX_EDGE);
        hline(s, y, s->w - 1 - y, s->h - 1 - y, IX_EDGE);
        vline(s, y, y, s->h - 1 - y, IX_EDGE);
        vline(s, s->w - 1 - y, y, s->h - 1 - y, IX_EDGE);
    }
    hline(s, 2, s->w - 3, 2, IX_BEVEL_HI);
    vline(s, 2, 2, s->h - 3, IX_BEVEL_HI);
    hline(s, 3, s->w - 3, s->h - 3, IX_BEVEL_LO);
    vline(s, s->w - 3, 3, s->h - 3, IX_BEVEL_LO);
}

/* ---- the front-end screen's own art ------------------------------------
   THE STOCK BACKGROUND CANNOT BE REUSED FOR TWO COLUMNS. STARTOPT's
   background PCX paints one column of recess bars, centred on the stock
   gadget column at x = 278, and it is the game's art -- we do not ship it and
   we cannot repaint it. Moving the stock controls left to make room therefore
   takes them OUT of their recesses and leaves our own column sitting on bare
   background: two columns of plates floating over a panel drawn for one.

   So the recesses come from us. These are small frames placed by an `id=12`
   gadget per row -- one frame per SIZE, reused by every row of that size,
   rather than one big slab -- so the stock background still shows everywhere
   between them and nothing of the game's art is touched or needed. */
/* One entry, one uncompressed frame (file-formats.md 3). Uncompressed is not
   laziness: the DLL repaints this plane in place at screen-load time, and a
   flat w*h copy is what makes that a memcpy rather than a re-encode. */
/* ONE ARCHIVE, SEVERAL ENTRIES, each a one-frame entry:

     header   u32 sig | u32 entries | u32 pad | u32 entryOffset[entries]
     entry    u16 frames | u32 sig | pad | char name[32]          (0x28)
     table    u32 frameHeaderOffset | u32 flag                    (8, per frame)
     frame    u16 w | u16 h | ... | u8 key | u8 raw | u32 pixels   (0x18)

   The frame table follows its entry immediately; with several entries that has
   to be laid out rather than assumed. */
typedef struct {
    const char* name;
    int         w, h;
    void      (*draw)(unsigned char* f, int w, int h);
} GafEnt;

static unsigned build_gaf(unsigned char* out, unsigned cap,
                          const GafEnt* ent, int n)
{
    const unsigned HDR = 12 + 4u * (unsigned)n;
    unsigned at = HDR, pix, need = 0;
    int i;
    unsigned v;

    /* the fixed part first, so the pixel offsets are known before anything is
       written into them */
    for (i = 0; i < n; i++) need += 0x28 + 8 + 0x18;
    pix = HDR + need;
    need = pix;
    for (i = 0; i < n; i++) need += (unsigned)ent[i].w * (unsigned)ent[i].h;
    if (cap < need) return 0;
    memset(out, 0, need);

    v = 0x00010100u;      memcpy(out + 0, &v, 4);    /* signature              */
    v = (unsigned)n;      memcpy(out + 4, &v, 4);

    for (i = 0; i < n; i++) {
        unsigned entoff = at, taboff = at + 0x28, frmoff = taboff + 8;
        v = entoff; memcpy(out + 12 + 4 * i, &v, 4);

        *(unsigned short*)(out + entoff + 0) = 1;    /* one frame per entry    */
        v = 1u;     memcpy(out + entoff + 2, &v, 4); /* entry signature        */
        lstrcpynA((char*)out + entoff + 8, ent[i].name, 32);

        v = frmoff; memcpy(out + taboff + 0, &v, 4);
        v = 10u;    memcpy(out + taboff + 4, &v, 4); /* flag 10 = a fixed frame */

        *(unsigned short*)(out + frmoff + 0x00) = (unsigned short)ent[i].w;
        *(unsigned short*)(out + frmoff + 0x02) = (unsigned short)ent[i].h;
        out[frmoff + 0x08] = IX_KEY;                 /* transparency index     */
        out[frmoff + 0x09] = 0;                      /* raw 8bpp               */
        v = pix;    memcpy(out + frmoff + 0x10, &v, 4);

        ent[i].draw(out + pix, ent[i].w, ent[i].h);
        pix += (unsigned)ent[i].w * (unsigned)ent[i].h;
        at = frmoff + 0x18;
    }
    return need;
}

/* ---- the composed ground -------------------------------------------------
   The ground the player sees is composed at run time from THEIR OWN install,
   and the composed pixels never leave their machine. `frontend.gaf`'s `back*`
   nine-slice is the shell's mottled panelling -- rather than TA's dialog kit
   (`diatile` is one colour, flat black, in a grey bevel) or a hybrid of the two.

   USE `backtile` FRAME 4, NOT 0: frame 0 carries a lit bottom edge that puts
   seams through a tiled centre (tools/guipanel.py NINE).

   Over it goes the help line's well, commongui's `lightbar`.

   The bank lookup is the engine's own: 0x4B8D40(bank, name) walks
   bank+0x0C as an array of entry POINTERS, bank+0x04 entries of them, and
   compares entry+0x08 -- read for this. If anything is missing the face
   of draw_panel stands in, so the failure mode is a plainer panel, not no panel. */
#define KIT_MAX 64                      /* the corner/edge frames are 64x64    */

static const char* const NINE[9] = {
    "backul", "backu",  "backur",
    "backl",  "backtile", "backr",
    "backll", "backbottom", "backlr",
};
static const int NINE_FRAME[9] = { 0, 0, 0, 0, 4, 0, 0, 0, 0 };

typedef struct { unsigned char px[KIT_MAX * KIT_MAX]; int w, h, ok; } Kit;

static void blit_tile(Surf* s, const Kit* k, int x0, int y0, int x1, int y1)
{
    int x, y, i, j;
    for (y = y0; y < y1; y += k->h)
        for (x = x0; x < x1; x += k->w)
            for (j = 0; j < k->h && y + j < y1; j++)
                for (i = 0; i < k->w && x + i < x1; i++)
                    px(s, x + i, y + j, k->px[j * k->w + i]);
}

/* A FAILURE LATCHES, and so does a success. The bank 0x4B8C60 hands back is a FRESH buffer every
   call -- it is 0x4BBE50's read, pointer-fixed in place, with no cache -- and nothing here gives it
   back. The engine rebuilds the in-game GUI stack on every world click, which re-pushes this
   screen, so the nine frames are decoded once for the life of the process. */
static Kit s_kit[9];
static int s_kitState;                  /* 0 not asked yet, 1 decoded, -1 cannot be */

static int kit_load_once(void)
{
    char path[128];
    void* bank;
    int i;

    lstrcpynA(path, "anims\\frontend.gaf", sizeof path);
    if (!((file_open_fn)VA_FILEOPEN)(path)) return 0;
    bank = ((gaf_load_fn)VA_GAFLOAD)(path);
    if (!bank) return 0;
    for (i = 0; i < 9; i++) {
        const unsigned char* fr;
        Kit* k = &s_kit[i];
        void* ent = ((gaf_find_fn)VA_GAFFIND)(bank, NINE[i]);
        if (!ent) return 0;
        fr = tagpu_gaf_seq_frame((const char*)ent, NINE_FRAME[i]);
        if (!fr) fr = tagpu_gaf_seq_frame((const char*)ent, 0);
        if (!fr) return 0;
        k->w = *(const unsigned short*)(fr + TAGPU_GF_W);
        k->h = *(const unsigned short*)(fr + TAGPU_GF_H);
        if (k->w <= 0 || k->h <= 0 || k->w > KIT_MAX || k->h > KIT_MAX) return 0;
        if (!tagpu_gaf_decode(fr, k->w, k->h, k->px)) return 0;
    }
    return 1;
}

/* A loaded frame's header: +0x10 is a real pointer here, not a file offset -- CopyGafToContext
   takes the loaded form (tagpu_gaf.h). */
static void frame_init(unsigned char* f, int w, int h, unsigned char key, const unsigned char* pix)
{
    memset(f, 0, 0x18);
    *(unsigned short*)(f + 0x00) = (unsigned short)w;
    *(unsigned short*)(f + 0x02) = (unsigned short)h;
    f[0x08] = key;                      /* the transparency index */
    f[0x09] = 0;                        /* raw 8bpp               */
    memcpy(f + 0x10, &pix, 4);
}

/* A PLATE OF OUR OWN WIDTH out of one of the game's, w x h texels into `dst`: its left half from
   the plate's left edge, its right half from the plate's right one, so both ends keep their bevel
   and the seam falls under the caption. 0, and nothing written, when the bank's frame is not the
   size this was drawn for -- another mod's art. */
#define PLATE_MAX 513
static int splice(void* bank, const char* name, int idx, int sw, int sh,
                  unsigned char* dst, int w, unsigned char* key)
{
    static unsigned char src[PLATE_MAX * 32];
    const unsigned char* fr;
    void* ent = bank ? ((gaf_find_fn)VA_GAFFIND)(bank, name) : NULL;
    int x, y;
    if (!ent || sw > PLATE_MAX || sh > 32 || w > 2 * sw) return 0;
    fr = tagpu_gaf_seq_frame((const char*)ent, idx);
    if (!fr || *(const unsigned short*)(fr + TAGPU_GF_W) != sw ||
        *(const unsigned short*)(fr + TAGPU_GF_H) != sh) return 0;
    if (!tagpu_gaf_decode(fr, sw, sh, src)) return 0;
    for (y = 0; y < sh; y++)
        for (x = 0; x < w; x++)
            dst[y * w + x] = src[y * sw + (x < w / 2 ? x : sw - (w - x))];
    *key = fr[TAGPU_GF_CK];
    return 1;
}

/* Two frames and the sequence an id=1 gadget's +0x2F holds: a u16 count at 0 and, from 0x28, eight
   bytes a frame of which the first four are its pointer (0x4B7F30). */
typedef struct {
    unsigned char seq[0x28 + 2 * 8];
    unsigned char frame[2][0x18];
    int           w, h, ok;
} Skin;

static void skin_init(Skin* k, int w, int h, const unsigned char key[2], unsigned char* const pix[2])
{
    int i;
    memset(k->seq, 0, sizeof k->seq);
    *(unsigned short*)k->seq = 2;
    for (i = 0; i < 2; i++) {
        void* f = k->frame[i];
        frame_init(k->frame[i], w, h, key[i], pix[i]);
        memcpy(k->seq + 0x28 + 8 * i, &f, 4);
    }
    k->w = w;
    k->h = h;
    k->ok = 1;
}

#define TAB_WL ((PANEL_WL - 2 * PAD_X - (T_COUNT - 1) * TAB_GAP) / T_COUNT)
static unsigned char s_ground[PANEL_WL * PANEL_HL], s_groundFrame[0x18];
static unsigned char s_rulePix[PANEL_WL * 2], s_ruleFrame[0x18];
/* a tab's plate: at rest, pressed, and -- the tab shown -- with its lamp lit */
static unsigned char s_tabPix[3][TAB_WL * TAB_H], s_widePix[2][REST_W * ROW_H];
static Skin s_tabSkin, s_tabOnSkin, s_wideSkin;
static int  s_composedW;                /* the panel width all of it is composed at */

static int tab_w(void) { return (s_pw - 2 * PAD_X - (T_COUNT - 1) * TAB_GAP) / T_COUNT; }
static int col_gap(void) { return s_pw == PANEL_WL ? 28 : 12; }
static int col_w(void) { return (s_pw - 2 * PAD_X - col_gap()) / 2; }
static int strip_y(void) { return s_ph - PAD_Y - ROW_H - 8 - STRIP_H; }

/* THE PANEL'S ART AT THE SIZE LAID OUT, composed once a size. Game thread, and read only there: the
   GUI's op capture copies what a blit draws as it is drawn. A part the player's install cannot
   give is left out, and its gadget keeps what stage 1 gave it. */
static void compose_panel(void* gi)
{
    void* common = *(void**)((char*)gi + GI_COMMONGUI);
    unsigned char key[2];
    unsigned char* pix[2];
    Surf s;
    int i, x, y, w, cw, ch;

    if (s_composedW == s_pw) return;
    s_composedW = s_pw;
    if (!s_kitState) {
        s_kitState = kit_load_once() ? 1 : -1;
        if (s_kitState < 0) mlog("menu: the frontend.gaf ground did not compose - the drawn panel stands");
    }

    s.p = s_ground; s.w = s_pw; s.h = s_ph;
    cw = s_kit[0].w;
    ch = s_kit[0].h;
    if (s_kitState < 0 || 2 * cw >= s_pw || 2 * ch >= s_ph) draw_panel(&s);
    else {
        memset(s_ground, IX_GROUND_LO, sizeof s_ground);
        blit_tile(&s, &s_kit[4], cw, ch, s_pw - cw, s_ph - ch);     /* centre */
        blit_tile(&s, &s_kit[1], cw, 0, s_pw - cw, ch);             /* edges  */
        blit_tile(&s, &s_kit[7], cw, s_ph - ch, s_pw - cw, s_ph);
        blit_tile(&s, &s_kit[3], 0, ch, cw, s_ph - ch);
        blit_tile(&s, &s_kit[5], s_pw - cw, ch, s_pw, s_ph - ch);
        blit_tile(&s, &s_kit[0], 0, 0, cw, ch);                     /* corners */
        blit_tile(&s, &s_kit[2], s_pw - cw, 0, s_pw, ch);
        blit_tile(&s, &s_kit[6], 0, s_ph - ch, cw, s_ph);
        blit_tile(&s, &s_kit[8], s_pw - cw, s_ph - ch, s_pw, s_ph);
    }
    {
        static unsigned char well[(PANEL_WL - 2 * PAD_X) * STRIP_H];
        w = s_pw - 2 * PAD_X;
        if (splice(common, "lightbar", 1, 507, STRIP_H, well, w, key)) {
            for (y = 0; y < STRIP_H; y++)
                for (x = 0; x < w; x++)
                    if (well[y * w + x] != key[0]) px(&s, PAD_X + x, strip_y() + y, well[y * w + x]);
        } else recess(&s, PAD_X, strip_y(), w, STRIP_H);
    }
    frame_init(s_groundFrame, s_pw, s_ph, IX_KEY, s_ground);

    w = col_w() - RULE_X;
    memset(s_rulePix, IX_EDGE, w);
    memset(s_rulePix + w, IX_RULE, w);
    frame_init(s_ruleFrame, w, 2, IX_KEY, s_rulePix);

    w = tab_w();
    s_tabSkin.ok = s_tabOnSkin.ok = 0;
    for (i = 0; i < 2 && splice(common, "BUTTONS0", 24 + i, 96, TAB_H, s_tabPix[i], w, &key[i]); i++)
        pix[i] = s_tabPix[i];
    if (i == 2) {
        unsigned char lamp[16 * 16], lk;
        skin_init(&s_tabSkin, w, TAB_H, key, pix);
        memcpy(s_tabPix[2], s_tabPix[1], sizeof s_tabPix[2]);
        if (splice(common, "checkbox", 1, 16, 16, lamp, 16, &lk))
            for (y = 0; y < 16; y++)
                for (x = 0; x < 16; x++)
                    if (lamp[y * 16 + x] != lk) s_tabPix[2][(y + 7) * w + x + 8] = lamp[y * 16 + x];
        key[0] = key[1];
        pix[0] = pix[1] = s_tabPix[2];
        skin_init(&s_tabOnSkin, w, TAB_H, key, pix);
    }
    s_wideSkin.ok = 0;
    for (i = 0; i < 2 && splice(common, "BUTTONS0", 4 + i, 321, ROW_H, s_widePix[i], REST_W, &key[i]); i++)
        pix[i] = s_widePix[i];
    if (i == 2) skin_init(&s_wideSkin, REST_W, ROW_H, key, pix);
}

/* ---- the trigger --------------------------------------------------------
   tools/guipanel.py sprocket(), ported. Generated rather than hand-gridded
   because the shape's whole argument is EIGHT teeth on 45 degree steps: every
   tooth is then a mirror of another across an axis or a diagonal, so the
   rasteriser cannot make one ragged without making its mirror ragged
   identically. `tooth` is the angular width as a fraction of the pitch, so
   0.5 is teeth and gaps of equal width -- square teeth, no taper, which is
   what reads as a sprocket rather than a gear at 28 px. */
static void sprocket(unsigned char* m)
{
    const double r_out = 13.4, r_root = 10.2, tooth = 0.5, bore = 4.6;
    const int teeth = 8;
    const double c = (TRIG - 1) / 2.0;
    const double half = 3.14159265358979323846 / teeth;
    int x, y;

    memset(m, 0, TRIG * TRIG);
    for (y = 0; y < TRIG; y++) {
        for (x = 0; x < TRIG; x++) {
            double dx = x - c, dy = y - c;
            double r = sqrt(dx * dx + dy * dy), ang, k;
            if (r <= bore || r > r_out) continue;   /* the bore is a hole */
            if (r <= r_root) { m[y * TRIG + x] = 1; continue; }
            /* phased so a tooth points straight up, which is what makes the
               thing read as upright at 28 px */
            ang = atan2(dy, dx) + 3.14159265358979323846 / 2 + half;
            while (ang < 0) ang += 2 * 3.14159265358979323846;
            while (ang >= 2 * 3.14159265358979323846) ang -= 2 * 3.14159265358979323846;
            k = fmod(ang, 2 * half) / (2 * half);
            if (fabs(k - 0.5) * 2 <= tooth) m[y * TRIG + x] = 1;
        }
    }
}

/* A mask split into its one-pixel 4-connected border and the rest. The border
   traces the teeth AND the bore, which is what makes the hole read at 28 px. */
static void boundary(const unsigned char* m, unsigned char* edge, unsigned char* inner)
{
    static const int DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };
    int x, y, k;
    for (y = 0; y < TRIG; y++) for (x = 0; x < TRIG; x++) {
        int i = y * TRIG + x, e = 0;
        edge[i] = inner[i] = 0;
        if (!m[i]) continue;
        for (k = 0; k < 4; k++) {
            int nx = x + DX[k], ny = y + DY[k];
            if (nx < 0 || nx >= TRIG || ny < 0 || ny >= TRIG || !m[ny * TRIG + nx]) { e = 1; break; }
        }
        edge[i] = (unsigned char)e;
        inner[i] = (unsigned char)!e;
    }
}

/* One in-memory GAF frame per state. */
static void build_trigger(void)
{
    unsigned char m[TRIG * TRIG], edge[TRIG * TRIG], inner[TRIG * TRIG];
    unsigned char ring[TRIG * TRIG], core[TRIG * TRIG];
    int st, i;

    sprocket(m);
    boundary(m, edge, inner);
    boundary(inner, ring, core);        /* one more ring a step down, so the
                                           body is not a flat plate against the
                                           outline -- the logo does this too */
    for (st = 0; st < TS_COUNT; st++) {
        unsigned char* p = s_trigPix[st];
        unsigned char* f = s_trigFrame[st];
        memset(p, IX_KEY, TRIG * TRIG);
        for (i = 0; i < TRIG * TRIG; i++) {
            if (edge[i])      p[i] = TRIG_INK[st][0];
            else if (ring[i]) p[i] = TRIG_INK[st][1];
            else if (core[i]) p[i] = TRIG_INK[st][2];
        }
        frame_init(f, TRIG, TRIG, IX_KEY, p);   /* transparent: the bore and the surround */
    }
}

/* The sprocket hangs off the frame's RIGHT edge, never a fixed coordinate, and the window is centred
   in the view.

   HUD SCALE (tagpu_hud.h, gui-renderer.md 22) MOVES THEM, and moves them
   differently, because they live in different regions of the composite:

     * the SPROCKET is in the top bar, which HUD scale magnifies. It is drawn
       into the engine's 1x bar and comes out s times bigger, so its x has to
       be taken against the BAR's own width, W/s -- at the screen's width it
       lands past the last source column the bar band samples and is simply not
       there. (Measured 2026-09-11 at s = 2.25: the icon vanished.)
     * the WINDOW is in the world region, which the composite leaves alone. It
       is placed in SCREEN pixels, between the bars and the side bar as they
       are on the screen -- which is also what keeps it out of the bands,
       where part of it would otherwise be magnified and the rest not.

   The point each is hit-tested against arrives in
   exactly the space it was placed in: tagpu_hud_to_engine divides inside a HUD
   region and does nothing outside one, which is the same division and the same
   nothing as here. At stock scale every line below is the unscaled
   arithmetic, to the character. */
static void trigger_rect(int* x, int* y)
{
    int q8 = 256, w;
    tagpu_hud_live(NULL, NULL, &q8);
    w = (int)g_ddraw.width * 256 / q8;       /* the bar's width in the bar's own px */
    if (w < TRIG + MARGIN) w = TRIG + MARGIN;
    *x = w - MARGIN - TRIG;
    *y = 2;
}

/* The window at the size laid out. `slot_open` writes this into the panel
   gadget and `tagpu_menu_owns_point` tests against it, so there is one rule.

   IT IS AN ENGINE-SURFACE RECT THAT NAMES A PLACE ON SCREEN, and under HUD
   scale (22.6) those are not the same point. The window is in the WORLD
   region, and the world region is not composited where the engine drew it: it
   is translated by (128s - 128, 32s - 32). So the screen rect is chosen first
   -- centred between the magnified bars -- and then moved back along that
   vector to say where the ENGINE has to draw for it to land there.

   At stock the inset is zero and both lines below are the unscaled
   arithmetic, to the character. */
static void view_box(int* l, int* t, int* w, int* h)
{
    int q8 = 256, sw = SIDE_W, bh = BAR_H;
    tagpu_hud_live(&sw, &bh, &q8);
    *l = sw;
    *t = bh;
    *w = (int)g_ddraw.width - sw;
    *h = (int)g_ddraw.height - 2 * bh;
}

static void panel_rect(int* x, int* y)
{
    int l, t, w, h, dx = 0, dy = 0;
    view_box(&l, &t, &w, &h);
    tagpu_hud_shift(&dx, &dy);               /* (0,0) whenever the pass is inert */
    *x = l + (w > s_pw ? (w - s_pw) / 2 : 0) - dx;   /* never over the side bar */
    *y = t + (h > s_ph ? (h - s_ph) / 2 : 0) - dy;
}

/* The larger of the two sizes the view holds with a margin around it. */
static int panel_large(void)
{
    int l, t, w, h;
    view_box(&l, &t, &w, &h);
    return w >= PANEL_WL + MARGIN && h >= PANEL_HL + MARGIN;
}

/* ---- the layout ---------------------------------------------------------- */
/* AN ID=5 LABEL'S FACE is the screen's n-th id=7 record's font, n its +0x28, drawn in its +0x1F; with
   no such record it is the engine's GUI font in its own colours (0x4A56F1..0x4A577D). */
enum { FONT_TITLE, FONT_SECT, FONT_HELP, FONT_N };
static const char* const FONT_FILE[FONT_N] = { "hatt14", "hatt12", "smlfont" };
#define FONT_NONE  0x7F                 /* more id=7 records than a screen has */
#define IX_TITLE    195                 /* amber                               */
#define IX_SECT     162                 /* green                               */
#define IX_HELP     161
#define IX_PROFILE   88                 /* grey                                */
#define HELP_IDLE "Point at an option to see what it does."

static int gad_add(int kind, int id, int tab, int arg, const char* name, const char* text,
                   int x, int y, int w, int h)
{
    Gad* g;
    if (s_ngad + 1 >= GAD_MAX) return 0;
    g = &s_gad[++s_ngad];
    g->kind = kind; g->id = id; g->tab = tab; g->arg = arg;
    g->name = name; g->text = text;
    g->x = x; g->y = y; g->w = w; g->h = h;
    return 1;
}

/* Fills s_gad, the panel at one of its two sizes: the same gadgets in the same order at either, so
   an index is the same record. 0 when the table does not place every row once, inside the body:
   the text names the fault. */
static const char* panel_layout(int large)
{
    unsigned char seen[R_COUNT];
    int t, i, k, cw, tw, floor_y, ok = 1;

    s_pw = large ? PANEL_WL : PANEL_WS;
    s_ph = large ? PANEL_HL : PANEL_HS;
    s_ngad = 0;
    memset(seen, 0, sizeof seen);
    cw = col_w();
    tw = tab_w();
    floor_y = strip_y() - 4;

    ok &= gad_add(K_GROUND, 12, -1, 0, "PANELBG", NULL, 0, 0, s_pw, s_ph);
    ok &= gad_add(K_TITLE, 5, -1, 0, "TITLE", "Impure options", PAD_X, PAD_Y, 130, 18);
    ok &= gad_add(K_PROFILE, 5, -1, 0, "PROFILE", "Resource profile", PAD_X + REST_W + 8,
                  s_ph - PAD_Y - ROW_H + 4, s_pw - 2 * PAD_X - REST_W - DONE_W - 16, 14);
    for (t = 0; t < T_COUNT; t++)
        ok &= gad_add(K_TAB, 1, -1, t, s_tabs[t].name, s_tabs[t].text,
                      PAD_X + t * (tw + TAB_GAP), TAB_Y, tw, TAB_H);
    for (t = 0; t < T_COUNT; t++) {
        int y[2] = { BODY_Y, BODY_Y };
        for (k = 0; k < SECT_N; k++) {
            int col = s_sect[k].col, x = PAD_X + col * (cw + col_gap());
            if (s_sect[k].tab != t) continue;
            ok &= gad_add(K_SECT, 5, t, 0, "SECTION", s_sect[k].title, x, y[col], RULE_X, SECT_H);
            ok &= gad_add(K_RULE, 12, t, 0, "SECTRULE", NULL, x + RULE_X, y[col] + 8, cw - RULE_X, 2);
            y[col] += SECT_H;
            for (i = 0; i < SECT_ROWS && s_sect[k].row[i] >= 0; i++) {
                int r = s_sect[k].row[i];
                if (r >= R_COUNT || seen[r]) return "a row is in two sections";
                seen[r] = 1;
                if (r < s_nrows) {
                    ok &= gad_add(K_LABEL, 5, t, r, "TEXT", s_row[r].label, x, y[col] + 3, cw - CTL_W, 16);
                    ok &= gad_add(K_ROW, 1, t, r, s_row[r].name, s_row[r].text,
                                  x + cw - CTL_W, y[col], CTL_W, ROW_H);
                }
                y[col] += ROW_PITCH;
                if (y[col] > floor_y) return "a tab's column is full";
            }
            y[col] += SECT_GAP;
        }
    }
    for (i = 0; i < R_COUNT; i++) if (!seen[i]) return "a row is in no section";

    /* HELPTEXT is the engine's own name for it: the pump writes the hovered gadget's help string
       into the gadget so named (0x4AA5B5..0x4AA654). */
    ok &= gad_add(K_HELP, 5, -1, 0, "HELPTEXT", HELP_IDLE, PAD_X + 16, strip_y() + 10,
                  s_pw - 2 * PAD_X - 32, 14);
    ok &= gad_add(K_RESTORE, 1, -1, 0, "TABRESTORE", "Restore Tab Defaults",
                  PAD_X, s_ph - PAD_Y - ROW_H, REST_W, ROW_H);
    ok &= gad_add(K_DONE, 1, -1, 0, "MENUDONE", "Done",
                  s_pw - PAD_X - DONE_W, s_ph - PAD_Y - ROW_H, DONE_W, ROW_H);
    /* the screen's fonts, in the order FONT_* counts them */
    for (i = 0; i < FONT_N; i++) ok &= gad_add(K_FONT, 7, -1, i, "PANELFONT", FONT_FILE[i], 0, 0, 0, 0);
    return ok ? NULL : "too many gadgets";
}

/* ---- generating the .GUI ------------------------------------------------- */
/* TDF, CRLF and tabs like the stock screens. The panel's authored rect is a
   placeholder: slot_open() writes the real one, because it depends on the
   resolution and a file written at attach cannot know it. */
static int gput(char* b, int cap, int at, const char* fmt, ...)
{
    va_list ap;
    int k;
    if (at < 0 || at >= cap) return -1;
    va_start(ap, fmt);
    k = _vsnprintf(b + at, (size_t)(cap - at), fmt, ap);
    va_end(ap);
    if (k < 0 || at + k >= cap) return -1;          /* MSVCRT does not NUL-terminate */
    return at + k;
}

/* `commonattribs` is a field the .GUI parser reads and the stock screens use
   non-zero values of (VISUALS.GUI's own labels carry 104, its BSHADOWS 109), so
   a screen we re-emit has to carry it through rather than assume 0. Every
   RENDER.GUI call site passes 0.

   `assoc` IS THE SAME KIND OF FIELD, and getting it wrong has a symptom nobody
   would trace back to a re-emitted file: on the front-end screen the SCREEN
   SIZE arrows move the GAMMA slider.

   `assoc` is a group id (`gadget+0x01`), and for a slider it is the binding to
   everything that drives or displays it. The scroll arrows are not in the file
   at all -- `GUI_StageUpdateDraw` synthesizes two unnamed `id=1` buttons per
   slider at load (`0x4A8663..0x4A8979`) and COPIES THE SLIDER'S `assoc` into
   them -- and the arrow's click handler then finds its slider by a linear scan
   from record 1:

       4a6fa4:  mov   cl,[ebp+0x01]       ; the arrow's assoc
       4a6fc0:  cmp   BYTE PTR [eax],0x4  ; an id=4 slider?
       4a6fc5:  cmp   BYTE PTR [eax+1],cl ; with my assoc?
       4a6fc8:  je    0x4a6fd6            ; -> mine. FIRST match wins.

   The stock VISUALS.GUI gives VIDSLDR, VIDVAL and VIDTEXT `assoc=243` and
   leaves GAMMA at 0. Writing `assoc=0` for everything makes both sliders match
   every arrow, and the scan stops at the first one -- GAMMA, which we emit
   first. Nothing faults (a scan that matches nothing falls back to gadget 0 at
   `0x4A6FD4`), the wrong slider simply moves. So the field is carried through
   from the stock file like every other one. */
static int common(char* b, int cap, int at, int id, int assoc, const char* name,
                  int x, int y, int w, int h, int attribs, int colorf, int cattr)
{
    at = gput(b, cap, at,
        "\t[COMMON]\r\n\t\t{\r\n"
        "\t\tid=%d;\r\n\t\tassoc=%d;\r\n\t\tname=%s;\r\n"
        "\t\txpos=%d;\r\n\t\typos=%d;\r\n\t\twidth=%d;\r\n\t\theight=%d;\r\n"
        "\t\tattribs=%d;\r\n\t\tcolorf=%d;\r\n\t\tcolorb=0;\r\n"
        "\t\ttexturenumber=0;\r\n\t\tfontnumber=0;\r\n\t\tactive=1;\r\n"
        "\t\tcommonattribs=%d;\r\n\t\thelp=;\r\n\t\t}\r\n",
        id, assoc, name, x, y, w, h, attribs, colorf, cattr);
    return at;
}

/* THE DRAW KEY'S CAPTION: "Press a key" while the board's binding waits, else the key's name as
   the keyboard layout gives it, or its number; in the engine font's printable glyphs, without the
   .GUI's separators `;` and `|`, and at most 13 characters: the button's plate is drawn 120 px
   wide whatever its width (gui-gadgets.md), and about 13 characters fit it. */
static void drawkey_caption(char* out, int cap)
{
    unsigned vk = (unsigned)tagpu_settings_drawkey();
    UINT scan = MapVirtualKeyA(vk, 0 /* MAPVK_VK_TO_VSC */);
    LONG lp = (LONG)(scan << 16);
    char name[64];
    int n = 0, i;
    if (tagpu_board_binding()) { lstrcpynA(out, "Press a key", cap); return; }
    /* the navigation keys that share a scan code with the keypad's are the extended ones */
    switch (vk) {
    case VK_INSERT: case VK_DELETE: case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT:
    case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: case VK_DIVIDE: case VK_NUMLOCK:
        lp |= 1L << 24;
        break;
    }
    if (scan) n = GetKeyNameTextA(lp, name, sizeof name);
    if (n <= 0) _snprintf(name, sizeof name, "Key 0x%02X", vk);
    name[sizeof name - 1] = 0;
    for (i = 0; name[i] && i < 13 && i < cap - 1; i++)
        out[i] = name[i] < 0x20 || name[i] > 0x7E || name[i] == ';' || name[i] == '|' ? '?' : name[i];
    out[i] = 0;
}

/* RENDER.GUI out of s_gad. Its fonts are named here and given out only once they are known to have
   loaded (panel_dress). */
static int build_gui(char* b, int cap)
{
    char dk[128];
    int at = 0, i;
    drawkey_caption(dk, sizeof dk);

    at = gput(b, cap, at, "[GADGET0]\r\n\t{\r\n");
    at = common(b, cap, at, 0, 0, "RENDER", 0, BAR_H, s_pw, s_ph, 0, 0, 0);
    at = gput(b, cap, at,
        "\ttotalgadgets=%d;\r\n"
        "\t[VERSION]\r\n\t\t{\r\n\t\tmajor=1;\r\n\t\tminor=0;\r\n\t\trevision=1;\r\n\t\t}\r\n"
        "\tpanel=;\r\n\tcrdefault=;\r\n\tescdefault=;\r\n\tdefaultfocus=;\r\n\t}\r\n",
        s_ngad);

    for (i = 1; i <= s_ngad; i++) {
        const Gad* g = &s_gad[i];
        int plain = g->kind == K_TAB || g->kind == K_RESTORE || g->kind == K_DONE;
        at = gput(b, cap, at, "[GADGET%d]\r\n\t{\r\n", i);
        at = common(b, cap, at, g->id, 0, g->name, g->x, g->y, g->w, g->h,
                    g->id == 12 || g->id == 7 ? 0 : g->kind == K_PROFILE || plain ? 2 : 1,
                    g->id == 7 ? 0 : 15, 0);
        if (g->id == 7) at = gput(b, cap, at, "\tfilename=%s;\r\n", g->text);
        else if (g->id == 5) at = gput(b, cap, at, "\ttext=%s;\r\n", g->text);
        else if (g->id == 1)
            at = gput(b, cap, at,
                "\tstatus=0;\r\n\ttext=%s;\r\n\tquickkey=0;\r\n\tgrayedout=0;\r\n\tstages=%d;\r\n",
                g->kind == K_ROW && g->arg == R_DRAWKEY ? dk : g->text,
                g->kind == K_ROW ? s_row[g->arg].stages : 0);
        at = gput(b, cap, at, "\t}\r\n");
    }
    return at;
}

static int size_pending(void);
static int vrow_greyed(int row);
enum { VD_MODE, VD_MON, VD_SCALE, VD_GPU, VD_COUNT,
       /* not a row: a second message the Display mode row posts to itself, so
          the frame restore lands after the style restore the fork posts */
       VD_RESTORE_FRAME,
       /* not a row: Undo's UI scale, the exact value the screen opened with --
          a stage cannot carry "off" (s_scaleOpen) */
       VD_UNDO_SCALE };
static int s_vstage[VD_COUNT];          /* the WINDOW rows' stages             */
static int gpu_stage(void);
static void commit_display(int d);
static void apply_display(int row);

/* ---- reading what is in force --------------------------------------------- */
/* The plates show the value IN FORCE, read at open time: the store's, or a
   lever's where one holds the row (tagpu_settings.h). */
/* Classic++ is every row the switch OWNS at its Classic++ value; anything else
   is Custom, which is why Custom is derived and never chosen.

   R_SS AND R_SHADOWS ARE NOT AMONG THEM. Supersampling is orthogonal to the
   lane -- the native pass reads it under Classic as well as Classic++. Shadows
   is the ENGINE's shadow switch as well as ours (it drives the option word's
   bits 2..4, `eng_push`), so it has to work under Classic too. Both are
   exempt from `row_greyed`'s lane rule and left alone by the Classic++ preset;
   in this test either would make a player who turned it off see "Custom" with
   nothing in the lane customised. */
static int derive_style(void)
{
    return ((s_stage[R_ASSETS] != 0) != tagpu_settings_preset(TS_ASSETS) || s_stage[R_LIGHT] != 1 || s_stage[R_SHADOWQ] != 2)
           ? STYLE_CUSTOM : STYLE_PP;
}

/* R_ASSETS's stage for undithering chosen on or off: On as chosen, and "Off (driver)" while
   the restorer is recorded off here -- the player asked for it and the driver is what says no */
static int assets_stage(int on)
{
    return on ? (tagpu_rguard_off() ? 2 : 1) : 0;
}

/* the store's value, else the compiled default `def` (tagpu_rangeown.c's own) */
static int setting_or(TagpuSetting k, int def)
{
    int v;
    return tagpu_settings_get(k, &v) ? v : def;
}

static void read_state(void)
{
    const TAGPU_LIGHT* L = tagpu_classicpp_light();
    int i;

    s_stage[R_ASSETS]  = assets_stage(tagpu_classicpp_assets());
    s_stage[R_LIGHT]   = tagpu_classicpp_lit() ? 1 : 0;
    s_stage[R_SS]      = tagpu_settings_ss() == 2;
    s_stage[R_FPS]     = tagpu_settings_fps() ? 1 : 0;
    s_stage[R_VSYNC]   = tagpu_settings_vsync();
    /* the map edge in force: its lever, then the store, then the default --
       tagpu_opt.c answers in that order, and Black under tagpu_defaults.off */
    s_stage[R_EDGE]    = tagpu_opt_on(EDGE_ON) ? 1 : 0;
    s_stage[R_RESOURCE] = tagpu_profiles_radius();
    s_stage[R_QUICK] = tagpu_profiles_quick();
    /* formation move in force, in tagpu_opt.c's order as the map edge is: on
       by default, off under tagpu_defaults.off */
    s_stage[R_FORMATION] = tagpu_opt_on(FORM_ON) ? 1 : 0;
    s_stage[R_SMARTSEL] = tagpu_opt_on(SMART_ON) ? 1 : 0;
    s_stage[R_WHEEL] = tagpu_profiles_wheel();
    if (!tagpu_settings_get(TS_MEGAZOOM, &s_stage[R_MEGAZOOM]) ||
        s_stage[R_MEGAZOOM] < 0 || s_stage[R_MEGAZOOM] > 1) s_stage[R_MEGAZOOM] = 0;
    s_stage[R_RADARDOTS] = tagpu_settings_radardots() ? 1 : 0;
    s_stage[R_BUILDTIME] = tagpu_settings_buildtime() ? 1 : 0;
    s_stage[R_MARKLIFE] = tagpu_settings_marklife() ? 0 : 1;
    s_stage[R_RANGES]  = setting_or(TS_RANGES, 1) ? 1 : 0;
    s_stage[R_RSHIFT]  = setting_or(TS_RANGESHIFT, 0) ? 1 : 0;
    s_stage[R_RCURSOR] = setting_or(TS_RANGECURSOR, 1) ? 1 : 0;
    s_stage[R_RSVIEW]  = setting_or(TS_SENSORVIEW, 1) ? 1 : 0;
    s_stage[R_RSENSOR] = setting_or(TS_RANGESENSOR, 1) ? 1 : 0;
    {
        const int ally  = setting_or(TS_RANGEALLY, TS_RC_NUKE);
        const int enemy = setting_or(TS_RANGEENEMY,
                                     TS_RC_GROUND | TS_RC_AIR | TS_RC_NUKE | TS_RC_CANNON);
        for (i = 0; i < 5; i++)
            s_stage[R_RGROUND + i] = ((enemy & RCLASS_BIT[i]) ? 1 : 0) |
                                     ((ally & RCLASS_BIT[i]) ? 2 : 0);
    }

    /* 0 (Off) when the cfg names a value this row does not offer. That is not
       reachable for `shadows=1`, which tagpu_classicpp.c's parse migrates to
       HARD before it ever gets here; the fallback stands for a hand-edited
       value out of range. */
    s_stage[R_SHADOWS] = 0;
    for (i = 0; i < 2; i++) if (L && SHADOW_VAL[i] == L->shadows) s_stage[R_SHADOWS] = i;
    /* with no store, the row is the engine's own shadow switch alone */
    if (tagpu_settings_ignored()) s_stage[R_SHADOWS] = eng_shadows_bit();

    s_stage[R_SHADOWQ] = 2;
    for (i = 0; i < 4; i++) if (L && SHADOWQ_VAL[i] == L->shadowres) s_stage[R_SHADOWQ] = i;

    s_stage[R_STYLE] = tagpu_classicpp_on() ? derive_style() : STYLE_CLASSIC;

    s_stage[R_MODE] = s_vstage[VD_MODE] = g_config.fullscreen ? 1 : 0;
    s_stage[R_GPU]  = s_vstage[VD_GPU]  = gpu_stage();
}

/* ---- pushing the state at the engine ------------------------------------- */

/* A row that cannot bite is greyed rather than left looking live. Four of the
   six describe CLASSIC++'s behaviour and are inert under Classic -- leaving
   them reading `On` there is the menu telling the player something untrue.
   Supersampling is not one of them: the native pass reads it in both lanes. */
/* Is the row held by a lever, or is the store ignored altogether? Either way a
   click could not change what is drawn, so the row is greyed and shows the
   value in force (renderers.md 2.10b). */
static int row_held(int row)
{
    unsigned h;
    /* Shadows stays live: with the stock BSHADOWS toggle gone from the screen,
       it is the only switch left for the engine's shadows (eng_set_shadows) */
    if (tagpu_settings_ignored()) return row != R_SHADOWS;
    switch (row) {
    case R_STYLE: return exists(CPP_ON) || exists(CPP_OFF);
    case R_SS:    return exists(SS_OFF);
    case R_FPS:   return exists(FPS_ON);
    case R_EDGE:  return exists(EDGE_ON) || exists(EDGE_OFF);
    case R_FORMATION: return exists(FORM_ON) || exists(FORM_OFF);
    case R_SMARTSEL: return exists(SMART_ON) || exists(SMART_OFF);
    case R_RESOURCE: return !tagpu_resource_live() || !tagpu_profiles_policy()->manual;
    case R_QUICK: return !tagpu_resource_live() || !tagpu_profiles_policy()->quick;
    case R_WHEEL: return !tagpu_profiles_policy()->wheel;
    default:      break;
    }
    h = tagpu_classicpp_held();
    return (row == R_ASSETS  && (h & TAGPU_HELD_ASSETS))  ||
           (row == R_LIGHT   && (h & TAGPU_HELD_LIGHT))   ||
           (row == R_SHADOWS && (h & TAGPU_HELD_SHADOWS)) ||
           (row == R_SHADOWQ && (h & TAGPU_HELD_SHADOWRES));
}

static int row_greyed(int row)
{
    if (row_held(row)) return 1;
    /* R_SS, R_FPS, R_VSYNC, R_SHADOWS and R_EDGE are orthogonal to the
       Classic/Classic++ lane, so none is one of the switch's dependants:
       supersampling is a resolution choice, the FPS counter a diagnostic drawn
       OVER the finished frame, vsync how the frame is paced, Shadows is the
       engine's shadow switch too, and the map edge is drawn in full colour
       under either lane. Grey them with the lane and a player on Classic could
       not reach them. Vsync is live under the GDI backend as well: it has no
       present mode to pick there, but the frame limiter's backstop paces it
       (fps_limiter.c). */
    if (row == R_STYLE || row == R_SS || row == R_FPS || row == R_VSYNC ||
        row == R_SHADOWS || row == R_EDGE || row == R_RESOURCE || row == R_QUICK ||
        row == R_FORMATION || row == R_SMARTSEL || row == R_WHEEL || row == R_MEGAZOOM || row == R_RADARDOTS ||
        row == R_BUILDTIME ||
        row == R_MARKLIFE || row == R_DRAWKEY || row == R_RANGES || row == R_RSVIEW ||
        row == R_RSENSOR || row == R_MODE || row == R_SIZE) return 0;
    if (row == R_SIZEGO) return !size_pending();
    if (row == R_GPU) return vrow_greyed(VD_GPU);
    /* the rings' own options bite only while the rings are on; the sensor
       rows are drawn whether or not they are */
    if (row > R_RANGES && row <= R_RLRPC) return s_stage[R_RANGES] == 0;
    if (s_stage[R_STYLE] == STYLE_CLASSIC) return 1;
    /* ALWAYS GREY. `shadowres=` is the edge of
       the soft map's depth texture and reaches nothing else -- the hard pair is
       drawn from the unit bake at the frame's own resolution -- and nothing
       produces the soft map. Left in place rather than removed: it is one line
       to un-grey the day the map's producer is written, and a row that vanishes
       and comes back is worse for the player than one that is plainly
       unavailable. */
    if (row == R_SHADOWQ) return 1;
    return 0;
}

static void __stdcall tagpu_vis_oncommand(void* gi);
static void __stdcall tagpu_vrt_oncommand(void* gi);

void tagpu_menu_resource_refresh(void)
{
    int i, changed = 0;
    char *ta = *(char**)TA_MAIN, *top, *ctrls;
    s_stage[R_RESOURCE] = tagpu_profiles_radius();
    s_stage[R_QUICK] = tagpu_profiles_quick();
    s_stage[R_WHEEL] = tagpu_profiles_wheel();
    top = ta ? *(char**)(ta + OFF_TOPGUI) : NULL;
    ctrls = top ? *(char**)(top + GM_CTRLS) : NULL;
    /* Only our dispatchers own the profile label. GUI_Load allocates exactly
       200 records, including record zero; the engine's count excludes zero. */
    if (ctrls && (*(void**)(top + GM_ONCMD) == (void*)tagpu_menu_oncommand ||
                  *(void**)(top + GM_ONCMD) == (void*)tagpu_vis_oncommand ||
                  *(void**)(top + GM_ONCMD) == (void*)tagpu_vrt_oncommand)) {
        int count = *(short*)(ctrls + 0xB6);
        if (count > 0 && count < GUI_RECORDS) for (i = 1; i <= count; i++) {
            char* g = ctrls + i * STRIDE;
            if (g[0] == 5 && !memcmp(g + G_NAME, "PROFILE", 8)) {
                char status[128];
                tagpu_profiles_status(status, sizeof status);
                memcpy(g + 0xB6, status, strlen(status) + 1);
                changed = 1;
            }
        }
    }
    if (!changed) return;
    ((set_status_fn)VA_SETSTATUS)(ta + OFF_GUIINFO, "RESOURCE", s_stage[R_RESOURCE]);
    ((set_status_fn)VA_SETSTATUS)(ta + OFF_GUIINFO, "QUICKBUILD", s_stage[R_QUICK]);
    ((set_grayed_fn)VA_SETGRAYED)(ta + OFF_GUIINFO, "RESOURCE", row_held(R_RESOURCE));
    ((set_status_fn)VA_SETSTATUS)(ta + OFF_GUIINFO, "MEGAWHEEL", s_stage[R_WHEEL]);
    ((set_grayed_fn)VA_SETGRAYED)(ta + OFF_GUIINFO, "QUICKBUILD", row_held(R_QUICK));
    ((set_grayed_fn)VA_SETGRAYED)(ta + OFF_GUIINFO, "MEGAWHEEL", row_held(R_WHEEL));
    ((set_dirty_fn)VA_SETDIRTY)(ta + OFF_GUIINFO);
}

static void push_stages(void* gi)
{
    int i;
    tagpu_menu_resource_refresh();
    for (i = 0; i < s_nrows; i++)
        ((set_status_fn)VA_SETSTATUS)(gi, s_row[i].name, s_stage[i]);
    /* `grayedout` is the engine's own way of saying "this does not apply now"
       (gui-gadgets.md 7.1), and it refuses the click as well as dimming the
       plate: 0x4AA36A tests bit 0 and skips the stage advance outright.

       THROUGH THE ENGINE'S SETTER, and it has to be. `+0x13C` is a **u16 whose
       bit 0 is the flag**, and both of the engine's own writers -- the .GUI
       parser (0x4ADD3E) and this setter (0x4A12D0) -- read the word, replace
       bit 0 and store a WORD, deliberately preserving bits 1..15. Storing a
       32-bit 0/1 into the field directly would clear those bits and the two
       bytes at +0x13E/+0x13F as well.
       GUIGADGET_SetGrayed 0x4A1250 is the exact parallel of SetStatus above:
       the same by-name scan of ControlsAry (stride 0x15B, name at +0x15D),
       stdcall, ret 0xC. */
    for (i = 0; i < s_nrows; i++)
        ((set_grayed_fn)VA_SETGRAYED)(gi, s_row[i].name, row_greyed(i));
    ((set_dirty_fn)VA_SETDIRTY)(gi);       /* the pump repaints with 0x40 */
}

/* ---- open and close ------------------------------------------------------ */
static int on_stack(char* main_p, void* gm)
{
    void* p = *(void**)(main_p + OFF_TOPGUI);
    int n;
    for (n = 0; p && n < 32; n++) {
        if (p == gm) return 1;
        p = *(void**)p;                     /* +0x00 per_active, the LIFO link */
    }
    return 0;
}

/* `fresh` = the player just opened the menu, so the plates take the values in
   force. A re-open with fresh == 0 is a RECOVERY, and there the model is ours
   and must survive: the engine tears the whole in-game GUI stack down and
   rebuilds it (a new ARMMAIN2.GUI whose `under` is NULL) on a world click, and
   our panel hangs over the world. Re-reading there would put a plate back the
   moment it was clicked: Classic++ re-reads the store at most twice a second
   (tagpu_classicpp.c), so for up to half a second after a click the value in
   force is still the old one.

   An ordinary click on one of our own rows never reaches this path: it is
   answered by `menu_accept`. */
static unsigned s_dkShown;              /* the Draw key caption the panel shows (drawkey_tick) */

/* A loaded record of our own panel, or NULL: `ctrls` is the panel's array, and it holds our file's
   records when it holds as many (GUI_Load allocates GUI_RECORDS of them, which GAD_MAX is under). */
static char* panel_rec(char* ctrls, int i)
{
    if (!ctrls || *(short*)(ctrls + 0xB6) != s_ngad || i < 1 || i > s_ngad) return NULL;
    return ctrls + (size_t)i * STRIDE;
}

/* NO BUTTON OF THE PANEL HAS AN ACCELERATOR. The engine gives a plain button one: 0x4A05E0, which
   GUI_Load's build (0x4A8B83, 0x4A9038) and the label setter 0x4A07D0 (0x4A0868) call, clears a
   button's quickkey +0x13A when its stages +0x136 are not 0 and otherwise stores the first
   character of its caption no other button holds (0x4A06DA..0x4A07A2); the button handler acts on
   a typed character matching it as on a click's release (0x4A70FB..0x4A7129). So the draw key's
   caption -- `\`, `Q` -- would be a key that arms a binding, and `R` one that restores a tab. So
   every button's quickkey is zeroed after every writer this module causes: the panel's load and
   stage-1 build in slot_open and each caption in drawkey_tick, all on the game thread before its
   pump takes the next key; drawkey_tick also zeroes them at every frame the panel is up. */
static void panel_noaccel(char* gm)
{
    char* ctrls = gm ? *(char**)(gm + GM_CTRLS) : NULL;
    int i;
    for (i = 1; i <= s_ngad; i++) {
        char* g = panel_rec(ctrls, i);
        if (g && g[0] == 1) g[0x13A] = 0;
    }
}

/* SHOWS ONE TAB'S ROWS. +0x29 is the engine's own "this gadget is there": at 0 the draw loop skips
   the record (0x4A915D) and the pump skips it before its hover test, its click and its key
   (0x4AA1CE), so a hidden row is neither seen nor hit. A button going away lets go of a press.
   After panel_dress: stage 1 writes the plates (+0x2F) of its own. */
static void panel_show_tab(char* ctrls)
{
    int i;
    for (i = 1; i <= s_ngad; i++) {
        const Gad* k = &s_gad[i];
        char* g = panel_rec(ctrls, i);
        if (!g) return;
        g[G_ACTIVE] = (char)(k->tab < 0 || k->tab == s_tab);
        if (!g[G_ACTIVE] && g[0] == 1) *(short*)(g + G_PRESSED) = 0;
        if (k->kind == K_TAB) {
            /* the tab shown wears the lit plate, or with no plate of ours the engine's greyed one */
            const Skin* skin = k->arg == s_tab ? &s_tabOnSkin : &s_tabSkin;
            if (skin->ok) *(const void**)(g + G_SEQ) = skin->seq;
            else          g[G_GRAYED] = (char)((g[G_GRAYED] & ~1) | (k->arg == s_tab));
        }
    }
}

/* Between GUI_Load and stage 1: the size and place of every record, the help line each shows, and
   no fonts yet. */
static void panel_place(char* ctrls)
{
    int i, x, y;
    char* g;
    panel_rect(&x, &y);
    *(short*)(ctrls + G_XPOS) = (short)x;
    *(short*)(ctrls + G_YPOS) = (short)y;
    *(short*)(ctrls + G_WIDTH) = (short)s_pw;
    *(short*)(ctrls + G_HEIGHT) = (short)s_ph;
    for (i = 1; (g = panel_rec(ctrls, i)) != NULL; i++) {
        const Gad* k = &s_gad[i];
        char* help = g + G_HELP;
        *(short*)(g + G_XPOS) = (short)k->x;
        *(short*)(g + G_YPOS) = (short)k->y;
        *(short*)(g + G_WIDTH) = (short)k->w;
        *(short*)(g + G_HEIGHT) = (short)k->h;
        g[G_FONT] = FONT_NONE;
        if (k->kind == K_LABEL || k->kind == K_ROW)
            _snprintf(help, G_HELP_N, "%s: %s", s_row[k->arg].label, s_row[k->arg].help);
        else if (k->kind == K_RESTORE)
            lstrcpynA(help, "Puts the options on this tab back to their defaults.", G_HELP_N);
        else if (k->kind != K_FONT)
            lstrcpynA(help, HELP_IDLE, G_HELP_N);
        help[G_HELP_N - 1] = 0;
    }
}

/* After stage 1, which is what resolves every record's picture and font: ours in their place. A font
   the game's files do not hold leaves +0xD6 NULL, and the engine's label painter takes that pointer
   as it is, so a label is given a font only when all of them loaded. */
static void panel_dress(void* gi, char* ctrls)
{
    static const struct { int kind, font; unsigned char ink; } FACE[] = {
        { K_TITLE, FONT_TITLE, IX_TITLE }, { K_SECT, FONT_SECT, IX_SECT }, { K_HELP, FONT_HELP, IX_HELP },
        { K_PROFILE, FONT_HELP, IX_PROFILE },
    };
    int i, j, fonts = 1;
    char* g;
    compose_panel(gi);
    for (i = 1; (g = panel_rec(ctrls, i)) != NULL; i++)
        if (s_gad[i].kind == K_FONT && !*(void**)(g + G_FONTPTR)) fonts = 0;
    for (i = 1; (g = panel_rec(ctrls, i)) != NULL; i++) {
        const Skin* k = s_gad[i].kind == K_TAB ? &s_tabSkin : s_gad[i].kind == K_RESTORE ? &s_wideSkin : NULL;
        if (s_gad[i].kind == K_GROUND) *(void**)(g + G_FRAME) = s_groundFrame;
        if (s_gad[i].kind == K_RULE)   *(void**)(g + G_FRAME) = s_ruleFrame;
        if (k && k->ok) {
            *(const void**)(g + G_SEQ) = k->seq;
            g[G_BASEFRAME] = 0;
            *(short*)(g + G_WIDTH) = (short)k->w;
            *(short*)(g + G_HEIGHT) = (short)k->h;
            /* stage 1 drew the caption on its own plate and cut the text to it */
            ((set_label_fn)VA_SETLABEL)(gi, s_gad[i].name, s_gad[i].text);
        }
        for (j = 0; fonts && j < (int)(sizeof FACE / sizeof FACE[0]); j++)
            if (s_gad[i].kind == FACE[j].kind) {
                g[G_FONT] = (char)FACE[j].font;
                *(int*)(g + G_COLORF) = FACE[j].ink;
            }
    }
    panel_show_tab(ctrls);
}

static int s_sizeShown = -1;            /* the Screen size caption the panel shows, an index */
static void size_list(char* main_p);

static void slot_open(char* main_p, int fresh)
{
    void* gi = main_p + OFF_GUIINFO;
    char* expect = main_p + OFF_EXPECT;
    char* ctrls;
    void* gm;

    s_dkShown = 0;                          /* the panel loads the caption written at attach */
    s_sizeShown = -1;
    lstrcpynA(s_saved, expect, sizeof s_saved);
    lstrcpynA(expect, SCREEN, 16);
    /* 0x20 is what 0x495207 passes; 0x400 additionally suppresses GUI_Load's
       own repaint so the panel is never drawn at the placeholder xpos. */
    gm = ((gui_load_fn)VA_GUI_LOAD)(gi, expect, 0x20 | 0x400);
    if (!gm) {
        lstrcpynA(expect, s_saved, 16);
        mlog("menu: GUI_Load returned NULL - " GUI_DIR "\\" SCREEN " not readable");
        return;
    }

    ctrls = *(char**)((char*)gm + GM_CTRLS);
    panel_layout(panel_large());
    if (ctrls) panel_place(ctrls);
    *(void**)((char*)gm + GM_ONCMD) = (void*)tagpu_menu_oncommand;
    *(void**)((char*)gm + GM_CTX)   = main_p;
    s_gm = gm;

    if (fresh) { read_state(); size_list(main_p); }
    push_stages(gi);

    /* STAGE 1 IS WHAT BUILDS THE PANEL'S OWN SURFACE, and 0x400 suppressed it
       along with the draw -- so this is not a repaint, it is the call GUI_Load
       would have made, reproduced exactly: the same `flags | 1` (0x400 is
       never passed on; 0x4AACB5 tests it and skips) under the same counted
       lock pair. Getting this wrong is not subtle and not silent: with only a
       0x40 repaint the panel has no surface, and the engine composites the
       frame's own pixels at our rect -- the game drawn a second time
       there. Stage 1 also reads the rect (0x4A8238: xpos -1 is the
       centre-me sentinel), which is why panel_place runs BEFORE this and not
       after. Then the panel is dressed, which needs what stage 1 resolved, and
       drawn over with a redraw (0x40), so no frame shows it undressed. */
    ((lock_fn)VA_DRAWLOCK)();
    ((stage_draw_fn)VA_STAGEDRAW)(gi, 0x20 | 0x1);
    panel_dress(gi, ctrls);
    panel_noaccel((char*)gm);
    ((stage_draw_fn)VA_STAGEDRAW)(gi, 0x20 | 0x40);
    ((lock_fn)VA_DRAWUNLOCK)();
}

/* the slot holds nothing any more */
static void slot_forget(void)
{
    s_gm = 0;
}

/* THE SCREENS UNDER THE PANEL ARE COMPOSITED AGAIN, by the engine's own mark. `0x4AB0B0(screen,
   dst, dirty)` recurses down the `+0` links first and then blits each screen's surface into the
   frame when its `+0x14` is 1, clearing it, or when its rect overlaps `dirty` (DISASSEMBLED
   0x4AB0C5..0x4AB15D); DrawGameScreen calls it once a frame through `0x4AB170` (`0x46A303`) with
   the viewport as `dirty`. The panel overlaps the viewport and is blitted every frame; the side
   panel and its build menu do not, and reach a frame only when marked -- as the engine marks the
   screen a pop uncovers (GUI_Pop, `0x4A96A7`), the top one at a gadget draw (`0x4A5F5E`), and the
   one a load with flag 0x800 covers (`0x4AA975`). The back buffer a size change makes anew holds
   none of them, and the mark gets them back under the panel, bottom to top, at the next compose,
   each from its own surface's copy. A RESET DEFEATS IT, which is why only the size change marks:
   a reset throws every copy away, a blit out of a copy lost to it empties its box
   (tagpu_gui_hook.c, "THE BOX GOES EMPTY FIRST"), and the redraw that refills it reaches the top
   screen alone -- so after one the screens under the panel are dark until it closes, and the pop
   puts them back. Bounded at the 32 screens size_switch walks. */
static void reblit_under(void)
{
    char* gm = s_gm ? *(char**)s_gm : NULL;
    int n;
    for (n = 0; gm && n < 32; n++, gm = *(char**)gm) *(int*)(gm + GM_REBLIT) = 1;
}

/* UpdateIngameGUI IS NOT A POP, IT IS A COLLAPSE, and closing with it takes
   the player's build menu down with us.

   `0x491D70` loops `GUI_Pop` until the top screen's name matches the 16-byte
   buffer at `main+0x37EA0` (the compare is `0x4AB060`, `strncmp([top+4]+2,
   buf, 16)`). That buffer names the BASE in-game screen and nothing else: with
   a commander selected the stack is ARMMAIN2 -> ARMCOM1 -> ours and the buffer
   still reads "ARMMAIN2.GUI" [MEASURED 2026-09-12 by peeking it]. So restoring
   it and calling UpdateIngameGUI pops TWO screens -- ours and the unit's
   build page -- while leaving the unit's selected flag alone: the build menu
   disappears with the selection rect still drawn round the commander.

   `GUI_Pop` is the single pop the loop itself calls, and it is already this
   module's idiom on the front end (`vis_relist`). It answers the pump too --
   `0x4A9673` writes -1 into `gi->UIChange_f` -- so there is no `menu_accept`
   to do, and `tagpu_menu_oncommand` returns on a negative row.

   IT IS GUARDED ON BEING ON TOP rather than assumed: pop is positional, so
   popping while something else sits above us would take that screen instead of
   ours. The tick re-asserts our name every frame precisely to keep us on top,
   so the guard is expected to hold; when it does not, the collapse is still the
   honest fallback, because leaving our screen on the stack with the buffer
   restored would let it linger until the player next moved the stack. */
static void slot_close(char* main_p)
{
    void* gm = s_gm;

    lstrcpynA((char*)main_p + OFF_EXPECT, s_saved, 16);
    slot_forget();

    if (gm && *(void**)(main_p + OFF_TOPGUI) == gm)
        ((gui_pop_fn)VA_GUI_POP)((void*)(main_p + OFF_GUIINFO));
    else
        ((upd_gui_fn)VA_UPDGUI)(1);
}

/* THE TEARDOWN LETS THE SLOT GO, on entry to 0x491B60 (tagpu_reclaim.c), on the game thread.
   The in-game quit is the tail at 0x460630: the teardown 0x491B60, then UpdateIngameGUI(1), then
   GUI_Pop, then 0x4257A0 and SetInputMode(1); the teardown itself never reads or writes
   main+0x37EA0. With the buffer naming the base screen again before the two pops, they do what
   they do in stock -- UpdateIngameGUI pops down to ARMMAIN2 (the dialog and ours on the way, ours
   called with -1), GUI_Pop takes ARMMAIN2 -- and the buffer reaches the shell naming ARMMAIN2.
   Held across the teardown, the buffer stops UpdateIngameGUI at ours and GUI_Pop takes ours
   instead; the shell's stack still ends as MAINMENU alone, but the buffer reaches the shell
   naming our screen (MEASURED 2026-10-01, RENDER open at Exit -> Main Menu -> Yes: "RENDER.GUI"
   in the shell without this release, "ARMMAIN2.GUI" with it). So the buffer is restored and the
   screen forgotten WITHOUT a pop: the engine's own pops follow. */
void tagpu_menu_level_end(void)
{
    char* main_p = *(char**)TA_MAIN;
    if (s_installed && s_gm && main_p) {
        lstrcpynA(main_p + OFF_EXPECT, s_saved, 16);
        slot_forget();
    }
}

/* ---- the engine calls this ----------------------------------------------- */
/* __stdcall void(GUIInfo*): the actuated index arrives in gi->UIChange_f, not
   as an argument (GUIMEMSTRUCT+0x08, 0x4A967F). -1 is the pop path. */
/* Which of OUR rows the actuated gadget is, or -1 for anything else -- the
   engine's, or nothing actuated at all. Shared by both screens: the lookup is
   by NAME, so it is the same question on RENDER.GUI and on VISUALS.GUI, and on
   the front end it is also the test for whether the engine's own handler must
   be allowed to run (see tagpu_vis_oncommand). */
static int menu_row_of(void* gi)
{
    char* main_p = *(char**)TA_MAIN;
    char* top;
    char* ctrls;
    int idx, i;

    if (!gi || !main_p) return -1;
    idx = *(int*)((char*)gi + GI_UICHANGE);
    /* -1 MEANS THIS SCREEN IS BEING DESTROYED, not that a row was clicked:
       both callers that pass it -- GUI_Pop (0x4A9673) and the pump's inlined
       pop (0x4AA7AC) -- free the GUIMEMSTRUCT immediately afterwards. It is
       still not the signal to throw the model away: the front-end screen is
       rebuilt from `s_stage` on the next visit, and in game the panel is
       re-opened with `fresh == 0` precisely so a recovery keeps it. `on_stack`
       in the tick is the authority on whether our screen is still there. */
    if (idx < 0) return -1;

    top   = *(char**)(main_p + OFF_TOPGUI);
    ctrls = top ? *(char**)(top + GM_CTRLS) : 0;
    if (!ctrls || idx < 1 || idx > *(short*)(ctrls + 0xB6)) return -1;

    /* index -> row, by the gadget's own name: the .GUI's layout is ours but a
       name lookup cannot go wrong if the layout ever changes. */
    for (i = 0; i < s_nrows; i++)
        if (!memcmp(ctrls + (size_t)idx * STRIDE + G_NAME, s_row[i].name,
                    strlen(s_row[i].name) + 1)) return i;
    return -1;
}

/* SAY THE CLICK WAS HANDLED, or the pump destroys the screen under us.

   `gi->UIChange_f` is not only the inbound argument -- it is also the ANSWER
   the GUI pump reads back, and leaving it set means "not mine". The pump's
   dispatch tail is explicit about it (0x4AA78D, the only site that calls a
   screen's `OnCommand` for a click):

       mov  edx,[ebp+0x18]        ; gi->TheActive_GUIMEM
       mov  eax,[edx+0x08]        ; its OnCommand
       test eax,eax
       je   0x4AA79A
       push ebp
       call eax                   ; <- us
       cmp  [ebp+0x60],edi        ; UIChange_f still != -1 ?
       je   0x4AA7FA              ; -1: handled, done
       ...                        ; else: UIChange_f = -1, call OnCommand
                                  ; AGAIN, stage 2, then relink
                                  ; gi->TheActive_GUIMEM = top->per_active
                                  ; and free(top)

   That tail (0x4AA7BC..0x4AA7FA) is `GUI_Pop 0x4A9660`'s body INLINED,
   instruction for instruction -- the draw-lock pair, stage 2, the relink, the
   `0x4D85A0` free and the `flags & 0x800` repaint. So the screen is popped and
   freed WITHOUT `GUI_Pop` ever being entered, which is why an observer armed on
   `0x4A9660` sat there and never fired while the screen vanished on every
   click (measured 2026-09-11).

   Every one of the engine's own handlers ends by calling `0x4AB0A0(gi)` --
   `0x45E2F0` and `0x45E27C` in the visual-options handler, `0x45E48C` on the
   fall-through it does not recognise -- and the ones that deliberately want the
   pop (the tab buttons at `0x45E46A`, OK at `0x45E457`) are exactly the ones
   that return without it. It is a protocol, not a courtesy: clearing the field
   IS how a screen says "I consumed this".

   The in-game RENDER.GUI screen needs it too: without it its GUIMEMSTRUCT is
   popped and freed on every click, and `before_update`'s `on_stack` check
   re-opens it with `fresh == 0`, so it LOOKS like it works. That recovery path
   exists for a real reason -- the engine tears the in-game GUI stack down on
   a world click -- but it is not on the path of an ordinary click. */
static void menu_accept(void* gi)
{
    ((act_done_fn)VA_ACTDONE)(gi);
}

/* ---- the model into the store --------------------------------------------
   Any thread may record a value; the file is written by `tagpu_menu_present`.
   ONLY WHAT THE PLAYER TOUCHED is recorded, never a row a lever holds: a held
   row shows the lever's value, and copying that into the store would outlive
   the lever. */
static int style_value(void)
{
    return s_stage[R_STYLE] == STYLE_CLASSIC ? TS_STYLE_CLASSIC :
           s_stage[R_STYLE] == STYLE_PP      ? TS_STYLE_PP : TS_STYLE_CUSTOM;
}

static void commit_one(int row)
{
    if (row_held(row)) return;
    switch (row) {
    case R_ASSETS:  tagpu_settings_set(TS_ASSETS, s_stage[R_ASSETS] != 0); break;
    case R_LIGHT:   tagpu_settings_set(TS_LIGHT, s_stage[R_LIGHT]); break;
    case R_SHADOWS:
        tagpu_settings_set(TS_SHADOWS, SHADOW_VAL[s_stage[R_SHADOWS]]);
        /* the engine's shadows are this row too: through the store when it
           owns them, otherwise as the stock toggle set them */
        if (eng_owned()) eng_push(ENG_BITS);
        else eng_set_shadows(s_stage[R_SHADOWS] != 0);
        break;
    case R_SHADOWQ: tagpu_settings_set(TS_SHADOWRES, SHADOWQ_VAL[s_stage[R_SHADOWQ]]); break;
    case R_SS:      tagpu_settings_set(TS_SS, s_stage[R_SS] ? 2 : 1); break;
    case R_FPS:     tagpu_settings_set(TS_FPS, s_stage[R_FPS]); break;
    case R_VSYNC:   tagpu_settings_set(TS_VSYNC, s_stage[R_VSYNC]); break;
    case R_EDGE:    tagpu_settings_set(TS_EDGE, s_stage[R_EDGE]); break;
    case R_RESOURCE: tagpu_profiles_set_radius(s_stage[R_RESOURCE]); break;
    case R_QUICK: tagpu_profiles_set_quick(s_stage[R_QUICK]); break;
    case R_FORMATION: tagpu_settings_set(TS_FORMATION, s_stage[R_FORMATION]); break;
    case R_SMARTSEL: tagpu_settings_set(TS_SMARTSEL, s_stage[R_SMARTSEL]); break;
    case R_WHEEL:   tagpu_profiles_set_wheel(s_stage[R_WHEEL]); break;
    case R_MEGAZOOM: tagpu_settings_set(TS_MEGAZOOM, s_stage[R_MEGAZOOM]); break;
    case R_RADARDOTS: tagpu_settings_set(TS_RADARDOTS, s_stage[R_RADARDOTS]); break;
    case R_BUILDTIME: tagpu_settings_set(TS_BUILDTIME, s_stage[R_BUILDTIME]); break;
    case R_MARKLIFE: tagpu_settings_set(TS_MARKLIFE, s_stage[R_MARKLIFE] ? 0 : 60); break;
    case R_MODE: case R_SIZE: case R_SIZEGO: case R_GPU: break;   /* their own clicks (screen_row) */
    case R_DRAWKEY: break;                  /* a binding writes the key (tagpu_board_bind) */
    case R_RANGES:  tagpu_settings_set(TS_RANGES, s_stage[R_RANGES]); break;
    case R_RSHIFT:  tagpu_settings_set(TS_RANGESHIFT, s_stage[R_RSHIFT]); break;
    case R_RCURSOR: tagpu_settings_set(TS_RANGECURSOR, s_stage[R_RCURSOR]); break;
    case R_RSVIEW:  tagpu_settings_set(TS_SENSORVIEW, s_stage[R_RSVIEW]); break;
    case R_RSENSOR: tagpu_settings_set(TS_RANGESENSOR, s_stage[R_RSENSOR]); break;
    default:
        /* a class row writes both masks whole, from all five rows: what the
           plates show is what the store holds */
        if (R_IS_CLASS(row)) {
            int i, ally = 0, enemy = 0;
            for (i = 0; i < 5; i++) {
                if (s_stage[R_RGROUND + i] & 1) enemy |= (int)RCLASS_BIT[i];
                if (s_stage[R_RGROUND + i] & 2) ally  |= (int)RCLASS_BIT[i];
            }
            tagpu_settings_set(TS_RANGEALLY, ally);
            tagpu_settings_set(TS_RANGEENEMY, enemy);
        }
        break;
    }
}

/* THE RENDER KEYS FIRST AND THE STYLE LAST. Leaving a preset for Custom, the
   store answers the preset for the render keys until the style changes, so
   writing them first changes nothing a reader sees, and the style's one store
   is the moment the pinned values take over. Going back from Custom to a
   preset, a reader can see one generation of a mixed custom set; every set
   bumps the generation after its value and marks the store again, so the
   renderer and the file both end on the full set.

   A render row carries the style with it even when a lever holds the Renderer
   row: `tagpu_classicpp.on` decides on or off, and the store's `custom` is
   what pins the row the player just changed. Under `.off` those rows are greyed
   (row_greyed), so no click reaches here to write Classic over the store. */
/* A LOOK ROW COMMITS ALL THREE (assets, light, shadow quality), not only
   itself. The store's render slots
   keep whatever the last Custom session left in them while the style is a
   preset, so going Custom on one click would bring the others' old values back
   to life under plates that show the preset's. The plates are what the player
   is looking at, so they are what is committed. */
static void commit_row(int row)
{
    if (row == R_STYLE || row == R_ASSETS || row == R_LIGHT || row == R_SHADOWQ) {
        commit_one(R_ASSETS);
        commit_one(R_LIGHT);
        commit_one(R_SHADOWQ);
        if (row == R_STYLE && row_held(R_STYLE)) return;
        tagpu_settings_set(TS_STYLE, style_value());
        return;
    }
    commit_one(row);
}

/* The tab a row is on (panel_layout has checked that it is on one). */
static int row_tab(int row)
{
    int k, i;
    for (k = 0; k < SECT_N; k++)
        for (i = 0; i < SECT_ROWS && s_sect[k].row[i] >= 0; i++)
            if (s_sect[k].row[i] == row) return s_sect[k].tab;
    return -1;
}

/* Every row of a tab, or of all of them (-1), but the mod's play options, which hold a per-mod value
   of their own. */
static void commit_rows(int tab)
{
    int i;
    for (i = 0; i < R_COUNT; i++)
        if (i != R_STYLE && i != R_RESOURCE && i != R_QUICK && i != R_WHEEL &&
            (tab < 0 || row_tab(i) == tab)) commit_one(i);
    if ((tab < 0 || row_tab(R_STYLE) == tab) && !row_held(R_STYLE))
        tagpu_settings_set(TS_STYLE, style_value());
}

/* The stage a row's default shows: Classic++ with every row it owns at its Classic++ value,
   supersampling on, the FPS counter off, vsync on, the map edge mirrored. */
static int row_default(int row)
{
    switch (row) {
    case R_STYLE:    return STYLE_PP;
    case R_ASSETS:   return assets_stage(tagpu_settings_preset(TS_ASSETS));
    case R_SHADOWS:  return SHADOWS_HARD_STAGE;
    case R_SHADOWQ:  return 2;
    case R_RESOURCE: return tagpu_profiles_policy()->radius;
    case R_QUICK:    return tagpu_profiles_policy()->quick_default;
    case R_WHEEL:    return tagpu_profiles_policy()->wheel_default;
    case R_RNUKE:    return 3;          /* BAR's defaults: enemies ground, air, */
    case R_LIGHT: case R_SS: case R_VSYNC: case R_EDGE: case R_FORMATION: case R_SMARTSEL:
    case R_BUILDTIME: case R_RADARDOTS: case R_RANGES: case R_RCURSOR: case R_RSVIEW: case R_RSENSOR:
    case R_RGROUND: case R_RAIR: case R_RCANNON:    /* nuke and cannon; allies nuke alone */
        return 1;
    default:         return 0;          /* FPS, MEGAZOOM, MARKLIFE, RSHIFT, RLRPC */
    }
}

/* THE STORE'S DEFAULTS (renderers.md 2.10b), for a tab's rows or all of them (-1). A row a lever
   holds keeps the lever's value: this changes the store, and the store is not what draws that
   row. */
static void restore_rows(int tab)
{
    static const struct { int row, choice; } MOD[3] = {
        { R_RESOURCE, TAGPU_CHOICE_RADIUS }, { R_QUICK, TAGPU_CHOICE_QUICK }, { R_WHEEL, TAGPU_CHOICE_WHEEL },
    };
    int i;
    /* not the screen's rows: a button that says defaults must not move the player's window, rebuild
       the picture on another card or change the screen's size (vis_restore) */
    for (i = 0; i < R_MODE; i++)
        if ((tab < 0 || row_tab(i) == tab) && !row_held(i)) s_stage[i] = row_default(i);
    commit_rows(tab);
    if ((tab < 0 || row_tab(R_DRAWKEY) == tab) && !row_held(R_DRAWKEY))
        tagpu_settings_set(TS_DRAWKEY, tagpu_settings_preset(TS_DRAWKEY));
    /* the mod's default again, by removing the key: a value written here would stay when the mod's
       default changes */
    for (i = 0; i < 3; i++)
        if ((tab < 0 || row_tab(MOD[i].row) == tab) && !row_held(MOD[i].row))
            tagpu_profiles_restore_choice(MOD[i].choice, -1);
}

/* The panel's own buttons -- a tab, Restore Tab Defaults, Done. The record actuated is ours by its
   index: the screen on top is the one this module opened. */
static int menu_own_button(void* gi)
{
    char* main_p = *(char**)TA_MAIN;
    char* ctrls = s_gm ? *(char**)((char*)s_gm + GM_CTRLS) : NULL;
    int idx = *(int*)((char*)gi + GI_UICHANGE);

    if (!main_p || !s_gm || *(void**)(main_p + OFF_TOPGUI) != s_gm || !panel_rec(ctrls, idx)) return 0;
    switch (s_gad[idx].kind) {
    case K_TAB:
        s_tab = s_gad[idx].arg;
        break;
    case K_RESTORE:
        restore_rows(s_tab);
        push_stages(gi);
        break;
    case K_DONE:
        s_want = 0;                     /* the tick closes it */
        break;
    default:
        return 0;
    }
    /* a binding waits for a key on the Draw key's row: leaving the row ends it */
    if (tagpu_board_binding()) tagpu_board_bind(0);
    panel_show_tab(ctrls);
    ((set_dirty_fn)VA_SETDIRTY)(gi);
    menu_accept(gi);
    return 1;
}

/* ---- the screen's own rows: its mode, its size and the card that draws it --------------------- */

/* THE SIZES OFFERED: the engine's own list, as the front end's slider has it -- 0x4B5370 asks our
   EnumDisplayModes, capped to the monitor, and 0x45E4C0 sorts it and drops what is under 640x480.
   Both write only the header and the array handed to them [DISASSEMBLED], which holds the 100
   entries tagpu_cfg.c bounds the list by. */
#define SIZE_MAX_N 100
typedef struct { int w, h, hz; } EngMode;
static EngMode s_size[SIZE_MAX_N];
static int s_nsizes, s_sizeSel;         /* the list, and the plate's place in it */
static int s_sizeGo;                    /* 1 + the size Apply asked for: the tick's, game thread */
typedef int  (__stdcall *mode_list_fn)(void* list);
typedef void (__stdcall *mode_sort_fn)(void* list);
#define VA_MODELIST     0x004B5370u
#define VA_MODESORT     0x0045E4C0u
#define OFF_SCRW        0x37E1Fu        /* the logical screen, W then H         */
#define OFF_SCRH        0x37E23u

static int size_at(int w, int h)
{
    int i;
    for (i = 0; i < s_nsizes; i++) if (s_size[i].w == w && s_size[i].h == h) return i;
    return -1;
}

static void size_list(char* main_p)
{
    struct { int n; EngMode* modes; int rest[6]; } list;
    int w = *(int*)(main_p + OFF_SCRW), h = *(int*)(main_p + OFF_SCRH), i, j;
    memset(&list, 0, sizeof list);
    list.modes = s_size;
    s_nsizes = s_sizeSel = s_sizeGo = 0;
    if (((mode_list_fn)VA_MODELIST)(&list) && list.n > 0 && list.n <= SIZE_MAX_N) {
        ((mode_sort_fn)VA_MODESORT)(&list);
        s_nsizes = list.n;
    }
    /* the size in force is always on the list, whatever the monitor offers */
    if (size_at(w, h) < 0 && s_nsizes < SIZE_MAX_N) {
        s_size[s_nsizes].w = w;
        s_size[s_nsizes].h = h;
        s_nsizes++;
    }
    /* smallest first, so a left click goes up the sizes and a right click down */
    for (i = 1; i < s_nsizes; i++) {
        EngMode m = s_size[i];
        for (j = i; j > 0 && (s_size[j - 1].w > m.w || (s_size[j - 1].w == m.w && s_size[j - 1].h > m.h)); j--)
            s_size[j] = s_size[j - 1];
        s_size[j] = m;
    }
    s_sizeSel = size_at(w, h);
    if (s_sizeSel < 0) s_sizeSel = 0;
}

static int size_pending(void)
{
    const char* m = *(const char* const*)TA_MAIN;
    return m && s_sizeSel < s_nsizes && (s_size[s_sizeSel].w != *(const int*)(m + OFF_SCRW) ||
                                         s_size[s_sizeSel].h != *(const int*)(m + OFF_SCRH));
}

/* A SCREEN SIZE CHANGED IN A GAME, which the engine has no path for: it sizes everything at game
   entry, 0x497F40 and the LoadMap it starts. This is that entry's own work for a level already
   loaded, in its order, on its thread, at the top of a frame's draw with nothing drawn yet:

     the desired and the logical screen      0x4981A7..0x4981BE
     the viewport rect and the view's size   0x4981C9..0x498237, then the HUD's share of it
     the view in cells, the draw's sort and the fog grid, all sized by the view:
                                             LoadMap 0x483BB8..0x483CA6, 0x483D27..0x483D7A
     the back buffer and the display         0x49838C..0x49842A

   WHAT IT RESTS ON. Every buffer a reader walks to the screen's or the view's size is one of the
   four below or the back buffer (resolution.md 8 has the scan). Each is read on this thread alone
   and through its pointer in main, and the dimensions its readers loop to are written in the same
   call as the pointer -- so no reader can see one without the other. The unit frames' ring
   (0x42D3E9) takes its size from the screen too, once a level, and keeps it here: its allocator
   0x437A30 bounds every block by the ring's own size, so on a larger screen it holds fewer frames
   and no more.

   A REFUSED ALLOCATION CHANGES NOTHING: the view's buffers are made, and the back buffer's memory
   tried, before anything is freed (mem_try), and the rect is put back. 0x4C69F0 makes the back
   buffer itself, with the memory tried given back: were it taken in between, by a driver's thread,
   the engine's own out-of-memory handler ends the game there, as it does at any allocation. */
#define VA_MEMFREE      0x004D85A0u     /* cdecl(ptr)                           */
#define VA_OBJFREE      0x004B4F20u     /* cdecl(ptr)                           */
#define RET_INPLAY      0x004969D2u     /* DrawGameScreen's return in a game's own frame */
#define VA_NEWSCREEN    0x004B5940u     /* stdcall(w, h): the DirectDraw mode   */
#define VA_NEWSURFACE   0x004C69F0u     /* stdcall(tag, w, h)                   */
#define VA_SETBACK      0x004C61F0u     /* stdcall(surface): the flip's source  */
#define VA_DDRESTORE    0x004C62C0u     /* void: lost DirectDraw surfaces       */
#define VA_CHROME       0x00467D70u     /* void: the bars and the side panel    */
#define VA_EYECLAMP     0x0041C3C0u     /* void: the eye into the map, and the minimap's box */
#define TAG_BACK        0x005091D4u     /* "OFFSCREEN"                          */
#define OFF_BACK        0x37E1Bu
#define OFF_VPRECT      0x37E27u        /* L, T, R, B, then the view's W, H     */
#define OFF_VIEWBOX     0x142F1u        /* u16: bit 1, the minimap's view box moved */
#define OFF_EYE_X       0x1431Fu        /* the eye X, Y, then the target X, Y  */
#define OFF_SORTLIST    0x141FBu        /* list, cursors, counts                */
#define OFF_CELLS16     0x1423Bu        /* the view in 16-px cells, W then H    */
#define OFF_CELLS32     0x14243u        /* ... in 32-px cells                   */
#define OFF_SORTDIM     0x1424Bu        /* the sort's slots a row, its rows     */
#define OFF_FOGGRID     0x1421Fu        /* -> {u16* buf; int cols, rows, cells} */
#define OFF_LOSBITS     0x14281u        /* u16: bit 3, the fog grid is current  */

typedef void  (__cdecl   *mem_free_fn)(void* p);
typedef void  (__stdcall *new_screen_fn)(int w, int h);
typedef void* (__stdcall *new_surface_fn)(const char* tag, int w, int h);
typedef void  (__stdcall *set_back_fn)(void* surface);

/* A block the engine's MEM_Free takes, or NULL: its malloc's own success path, and not the handler
   that ends the process when there is none (tagpu_patches.c, THE ALLOCATOR). */
static void* mem_try(size_t bytes)
{
    CRITICAL_SECTION* lock = ((CRITICAL_SECTION* (__cdecl*)(void))0x004DA780)();
    void* p = NULL;
    EnterCriticalSection(lock);
    if (!((char (__cdecl*)(void))0x004D80D0)()) {
        p = ((void* (__cdecl*)(size_t))0x004E8890)(bytes);
        if (p) ((void (__cdecl*)(size_t))0x004DA7D0)(bytes);
    }
    LeaveCriticalSection(lock);
    return p;
}

static void size_switch(char* m, int W, int H)
{
    int* vp = (int*)(m + OFF_VPRECT);
    int wasW = *(int*)(m + OFF_SCRW), wasH = *(int*)(m + OFF_SCRH), vw0, vh0, vw, vh;
    int cap, rows, cols, frows, cells;
    int old[6];
    void *list, *index, *count, *grid, *back;
    unsigned fol, folLevel, folLast;
    int* eye;
    char** fog;
    char* gm;
    DWORD t0 = GetTickCount();
    int n;

    if (!tagpu_packet_pub_level_open() || tagpu_reclaim_level_closing()) return;
    if (W < 640 || H < 480 || (W == wasW && H == wasH)) return;
    fog = *(char***)(m + OFF_FOGGRID);
    if (!fog) return;

    tagpu_vpwide_level_end(m);          /* the rect is the true one while it is rewritten */
    memcpy(old, vp, sizeof old);
    vw0 = old[4];
    vh0 = old[5];
    *(int*)(m + OFF_SCRW) = W;
    *(int*)(m + OFF_SCRH) = H;
    vp[0] = 0x80;
    vp[1] = 0x20;
    vp[2] = W - 1;
    vp[3] = H - 0x21;
    vp[4] = vp[2] - vp[0] + 1;
    vp[5] = vp[3] - vp[1] + 1;
    tagpu_hud_rect();
    vw = vp[4];
    vh = vp[5];

    cap = vw / 16 + 0xC;
    rows = vh / 16 + 0x20;
    cols = vw / 32 + (vw % 32 ? 3 : 2);
    frows = vh / 32 + (vh % 32 ? 3 : 2);
    cells = (cols * frows + 7) & ~7;
    list  = mem_try((size_t)rows * cap * 4);
    index = mem_try((size_t)rows * 4);
    count = mem_try((size_t)rows * 2);
    grid  = mem_try((size_t)cells * 2);
    back  = mem_try((size_t)W * H + 0x30);
    if (!list || !index || !count || !grid || !back) {
        if (list)  ((mem_free_fn)VA_MEMFREE)(list);
        if (index) ((mem_free_fn)VA_MEMFREE)(index);
        if (count) ((mem_free_fn)VA_MEMFREE)(count);
        if (grid)  ((mem_free_fn)VA_OBJFREE)(grid);
        if (back)  ((mem_free_fn)VA_MEMFREE)(back);
        *(int*)(m + OFF_SCRW) = wasW;
        *(int*)(m + OFF_SCRH) = wasH;
        memcpy(vp, old, sizeof old);
        mlog("menu: screen size NOT changed - no memory for the view's buffers");
        return;
    }
    ((mem_free_fn)VA_MEMFREE)(back);
    memset(grid, 0, (size_t)cells * 2);

    for (n = 0; n < 3; n++) ((mem_free_fn)VA_MEMFREE)(((void**)(m + OFF_SORTLIST))[n]);
    ((void**)(m + OFF_SORTLIST))[0] = list;
    ((void**)(m + OFF_SORTLIST))[1] = index;
    ((void**)(m + OFF_SORTLIST))[2] = count;
    ((int*)(m + OFF_CELLS16))[0] = vw / 16;
    ((int*)(m + OFF_CELLS16))[1] = vh / 16;
    ((int*)(m + OFF_CELLS32))[0] = vw / 32;
    ((int*)(m + OFF_CELLS32))[1] = vh / 32;
    ((int*)(m + OFF_SORTDIM))[0] = cap;
    ((int*)(m + OFF_SORTDIM))[1] = rows;
    ((mem_free_fn)VA_OBJFREE)(fog[0]);
    fog[0] = (char*)grid;
    ((int*)fog)[1] = cols;
    ((int*)fog)[2] = frows;
    ((int*)fog)[3] = cells;
    *(unsigned short*)(m + OFF_LOSBITS) &= (unsigned short)~8u;

    /* the same ground in the middle of the view, from where the camera is going. A replay's follow
       writes the eye and the target every draw, and takes a target moved by anyone else for the
       player's scroll. */
    eye = (int*)(m + OFF_EYE_X);
    tagpu_zoom_follow_pub(&fol, &folLevel, &folLast);
    if (!fol) {
        eye[0] = eye[2] + (vw0 - vw) / 2;
        eye[1] = eye[3] + (vh0 - vh) / 2;
    }

    /* what a game entry from here on starts at, and what the store keeps */
    *(int*)(m + OFF_SELW) = W;
    *(int*)(m + OFF_SELH) = H;
    {
        int nw, nh;
        tagpu_settings_set(TS_RESOLUTION, eng_resolve(0, &nw, &nh) && nw == W && nh == H ? 0 : TS_RES(W, H));
    }

    ((lock_fn)VA_DRAWLOCK)();
    ((mem_free_fn)VA_MEMFREE)(*(void**)(m + OFF_BACK));
    *(void**)(m + OFF_BACK) = NULL;
    ((set_back_fn)VA_SETBACK)(NULL);
    ((void_fn)VA_DDRESTORE)();
    ((new_screen_fn)VA_NEWSCREEN)(W, H);
    *(void**)(m + OFF_BACK) = ((new_surface_fn)VA_NEWSURFACE)((const char*)TAG_BACK, W, H);
    ((set_back_fn)VA_SETBACK)(*(void**)(m + OFF_BACK));
    ((void_fn)VA_CHROME)();
    /* as the engine's own camera moves end: the eye clamped, the target the eye, the minimap's box
       due. The two in one range is what keeps the stepper 0x41CA10, which eases the one to the
       other and dirties the fog grid on every frame they differ, from doing so for good. */
    ((void_fn)VA_EYECLAMP)();
    if (!fol) {
        eye[2] = eye[0];
        eye[3] = eye[1];
    }
    *(unsigned short*)(m + OFF_VIEWBOX) |= 2;
    ((lock_fn)VA_DRAWUNLOCK)();

    /* A window of the engine's that the new screen does not hold is closed as the engine closes
       everything over the game, so that none draws or puts its save-under back outside the back
       buffer. */
    gm = *(char**)(m + OFF_TOPGUI);
    for (n = 0; gm && n < 32; n++, gm = *(char**)gm) {
        const char* c = *(char**)(gm + GM_CTRLS);
        if (c && (*(const short*)(c + G_XPOS) + *(const short*)(c + G_WIDTH) > W ||
                  *(const short*)(c + G_YPOS) + *(const short*)(c + G_HEIGHT) > H)) {
            ((upd_gui_fn)VA_UPDGUI)(1);
            break;
        }
    }
    ((set_dirty_fn)VA_SETDIRTY)(m + OFF_GUIINFO);
    tagpu_logf("menu: screen size %dx%d -> %dx%d, the view %dx%d -> %dx%d, in %lu ms",
               wasW, wasH, W, H, vw0, vh0, vw, vh, (unsigned long)(GetTickCount() - t0));
}

/* A click on one of them. */
static void screen_row(int row)
{
    switch (row) {
    case R_MODE:
        s_stage[R_MODE] = s_vstage[VD_MODE] = !s_stage[R_MODE];
        commit_display(VD_MODE);
        apply_display(VD_MODE);
        break;
    case R_GPU:
        if (row_greyed(R_GPU)) break;
        s_stage[R_GPU] = s_vstage[VD_GPU] = (s_stage[R_GPU] + 1) % s_row[R_GPU].stages;
        apply_display(VD_GPU);
        break;
    case R_SIZE:
        /* the button of the click: gi+0x58, 1 left and 2 right, recorded at the press (0x4A6AE0
           through 0x4AB690) and read by the engine's build menu through 0x4AB6B0 */
        if (s_nsizes) {
            const char* m = *(const char* const*)TA_MAIN;
            int back = m && *(const int*)(m + OFF_GUIINFO + GI_BUTTON) == 2;
            s_sizeSel = (s_sizeSel + (back ? s_nsizes - 1 : 1)) % s_nsizes;
        }
        break;
    case R_SIZEGO:
        if (size_pending()) s_sizeGo = 1 + s_sizeSel;
        break;
    }
}

void __stdcall tagpu_menu_oncommand(void* gi)
{
    int row = menu_row_of(gi);
    if (row < 0 && *(int*)((char*)gi + GI_UICHANGE) >= 0 && menu_own_button(gi)) return;
    if (row < 0 || row_held(row)) return;

    /* the draw key's row binds rather than cycles: a click arms the binding, a second ends it */
    if (row == R_DRAWKEY) {
        tagpu_board_bind(!tagpu_board_binding());
        menu_accept(gi);
        return;
    }
    if (row >= R_MODE) {
        screen_row(row);
        push_stages(gi);
        menu_accept(gi);
        return;
    }
    if (row == R_STYLE) {
        /* alternates Classic and Classic++; Custom is derived, so it is never
           a destination -- from Custom the click goes to Classic++ */
        s_stage[R_STYLE] = (s_stage[R_STYLE] == STYLE_PP) ? STYLE_CLASSIC : STYLE_PP;
        if (s_stage[R_STYLE] == STYLE_PP) {
            /* NOT R_SS OR R_SHADOWS: both are orthogonal to the lane (see
               derive_style), so the preset must not silently undo a player
               who turned either off. */
            s_stage[R_ASSETS] = assets_stage(tagpu_settings_preset(TS_ASSETS));
            s_stage[R_LIGHT] = 1; s_stage[R_SHADOWQ] = 2;
        }
    } else if (row == R_ASSETS) {
        /* Off and On alternate, and "Off (driver)" goes to On. Every way to
           On is the retry while the driver is recorded off: the record is
           forgotten and the restorer asked again, and a second crash or
           failed check turns it off again (D12). */
        s_stage[R_ASSETS] = s_stage[R_ASSETS] == 1 ? 0 : 1;
        if (s_stage[R_ASSETS] == 1 && tagpu_rguard_off()) tagpu_rguard_clear();
        if (s_stage[R_STYLE] != STYLE_CLASSIC) s_stage[R_STYLE] = derive_style();
    } else {
        s_stage[row] = (s_stage[row] + 1) % (row == R_RESOURCE ?
            tagpu_profiles_policy()->maximum + 1 : s_row[row].stages);
        /* DERIVED, not forced to Custom. A row clicked back to its Classic++
           value leaves nothing customised, and saying "Custom" there is the
           screen telling the player something untrue -- the same test
           `read_state` applies on the way in, so the label a visit opens with
           and the label a click produces are one rule.

           THAT RULE SUBSUMES AN R_FPS EXEMPTION. The counter is not part of
           the look -- it draws a diagnostic OVER the frame and changes no
           pixel the game rendered -- and neither is supersampling; deriving
           from the three rows that ARE the lane leaves both out by
           construction, on the way in and on the way out, instead of by a list
           that has to be kept in step in two places. */
        if (s_stage[R_STYLE] != STYLE_CLASSIC) s_stage[R_STYLE] = derive_style();
    }

    commit_row(row);
    push_stages(gi);
    menu_accept(gi);
}

/* ---- the render thread's half ------------------------------------------- */
/* The store is written HERE, off the game thread: TA is lockstep and a disk
   write inside OnCommand is an unbounded stall, which can drop a player from a
   session whatever it was writing. A click only records a value
   (`commit_row`); this coalesces any number of them into one write. */
void tagpu_menu_present(void)
{
    /* THE RESTORER GUARD'S RETRY AND ITS CRASH MARKER, here because this is
       the one per-frame call on the render thread under either backend: a
       retry picked while the Vulkan lane is down for good must still clear
       the record. Before the flush, so that it writes the cleared record. */
    tagpu_rguard_tick();
    /* THE GPU ROW HAS ITS OWN FLAG: its value is a device NAME, and the name
       is handed to the store on this thread so that no string crosses one
       (tagpu_vk.h). */
    if (s_installed && InterlockedExchange(&s_vkDirty, 0))
        tagpu_vk_gpu_store();
    /* whether or not the menu is armed: the guard's record is the store's
       too, and its crash marker goes only once the record is written */
    tagpu_settings_flush();
    tagpu_profiles_flush();
}

/* ---- the trigger's two jobs: it is drawn, and it is hit-tested ----------- */

/* THE HIT-TEST SITS ON BOTH INPUT PATHS, and that is not tidiness. The shield
   handles injected WM_TAGPU_MOUSE through deliver_mouse() BEFORE its own
   armed check, and then, with the shield on, swallows every real
   WM_LBUTTONDOWN. So a tacli instance sees only injected clicks and a player
   sees only real ones: a hit-test hung off one path passes its own tests and
   does not work for players, or the reverse. This is the one function, and
   both callers hand it the same thing -- g_ddraw.cursor, which the injected
   path has just written and which the real path's preceding WM_MOUSEMOVE
   wrote.

   The press toggles and the RELEASE is consumed too. Letting the release
   through would leave the engine holding a button it never saw pressed, and
   that costs the rest of the session. */
/* The sprocket always, and the panel while it is open. Both rects are computed
   the same way the drawing and the push do, so there is one source of truth. */
int tagpu_menu_owns_point(int gx, int gy)
{
    int x, y;

    if (!s_installed) return 0;
    /* the share ticks are drawn by the same observer (tagpu_sharetick.c) */
    if (s_drawTrigger && tagpu_sharetick_owns(gx, gy)) return 1;

    /* s_drawTrigger, to match tagpu_menu_click's own guard: if the post-GUI
       observer did not install there is no sprocket, and claiming its rect
       would leave a 28x28 patch that the zoom transform skips and the click
       path refuses -- an invisible dead zone. */
    if (s_drawTrigger) {
        trigger_rect(&x, &y);
        if (gx >= x && gx < x + TRIG && gy >= y && gy < y + TRIG) return 1;
    }

    if (!s_gm) return 0;
    panel_rect(&x, &y);
    return gx >= x && gx < x + s_pw && gy >= y && gy < y + s_ph;
}

int tagpu_menu_postgui_armed(void)
{
    return s_installed && s_drawTrigger;
}

int tagpu_menu_click(int gx, int gy, int down)
{
    char* main_p = *(char**)TA_MAIN;
    int x, y;

    if (!s_installed || !s_drawTrigger) return 0;
    if (!main_p) return 0;
    if (tagpu_sharetick_click(gx, gy, down)) {
        if (down) s_pressed = 0;        /* the sprocket's rule below: a press elsewhere ends its press */
        return 1;
    }

    if (!down) {                        /* a release we own, and nothing else */
        int was = s_pressed;
        s_pressed = 0;
        return was;
    }

    trigger_rect(&x, &y);
    if (gx < x || gx >= x + TRIG || gy < y || gy >= y + TRIG) {
        /* A press we do NOT own ends any press we do. Without this, a press on
           the sprocket whose release never arrives -- dragged off the window
           (the trigger sits 16 px from the right edge), or alt-tabbed away --
           leaves s_pressed set, and then the next unrelated button-UP is
           swallowed by the branch above and never reaches the engine, which
           goes on holding the button for the rest of the session. That is the
           failure this guard exists to prevent, and the release path alone
           does not prevent it. */
        s_pressed = 0;
        return 0;
    }

    s_pressed = 1;
    s_want = !s_want;
    if (s_want) s_fresh = 1;            /* the player's open reads what is in force */
    return 1;
}

/* Drawn over the finished bar, inside DrawGameScreen and before the flip, with
   the engine's own GAF blitter -- ctx NULL is the back buffer (0x4B7FA5 ->
   0x4C5E70). No GUI screen owns the top bar (every in-game panel is the side
   panel at (0,128) 128x352) and a gadget is drawn into its panel's own w*h
   surface at panel-relative coordinates, so a gadget at x=980 has nowhere to
   be drawn. That is why this is ours and not a gadget.

   ON THE VULKAN LANE THE WIKI'S LAYER DRAWS IT INSTEAD, as the emblem its wiki button and the
   rewind button share (tagpu_wikilay.c, wiki_button), and the engine's sprocket is not blitted.
   The blit is skipped only while the last published packet carried a wiki record
   (tagpu_wiki_shown), the HUD's pass stands, the wiki has not refused and its art is loaded, and
   every record filled after a skipping draw carries the skip (TAGPU_PK_WIKI.config, set by this
   frame's fill after this draw on this thread). Every state that keeps the wiki's layer off the
   screen for good -- a refusal, a publisher that fills nothing, records that do not fit the
   packet -- fails one of those tests, so the engine draws the sprocket again from the next draw.
   WHAT IS NOT PAIRED: these pixels reach the screen through the GUI's op ring and the skip
   through the frame packet, which publishes only fresh frames, so at a change -- a press, the
   panel opening, a refusal -- the screen can show the engine's sprocket and the emblem, or
   neither, for one frame. The press stays here: the hit-test above is on this rect, whoever
   draws it. */
static void draw_trigger(void)
{
    int x, y, st, cx, cy;

    s_barCog = 0;
    if (!s_drawTrigger) return;
    if (tagpu_wiki_shown() && tagpu_hudstate_on() && !tagpu_wikistate_refused() && tagpu_wikiart_get()) {
        s_barCog = s_pressed || s_gm ? 2 : 1;
        return;
    }
    trigger_rect(&x, &y);
    cx = (int)InterlockedExchangeAdd((LONG*)&g_ddraw.cursor.x, 0);
    cy = (int)InterlockedExchangeAdd((LONG*)&g_ddraw.cursor.y, 0);
    st = s_pressed ? TS_PRESSED
       : (cx >= x && cx < x + TRIG && cy >= y && cy < y + TRIG) ? TS_OVER
       : TS_NORMAL;
    ((gaf_blit_fn)VA_GAFBLIT)(NULL, s_trigFrame[st], x, y);
}

int tagpu_menu_bar_cog(void)
{
    return s_barCog;
}

static int __cdecl before_postgui(void* entry_esp)
{
    (void)entry_esp;
    tagpu_topbar_frame();       /* first: whether the block repainted for a drawer on the bar */
    tagpu_sharetick_draw();
    tagpu_topbar_draw();
    draw_trigger();
    return 0;
}

/* ---- the replay HUD's two engine questions ------------------------------- */

/* Is a screen named `name` anywhere on the stack? From the top down its +0 links, at most 32 steps
   (on_stack's bound); a screen's name is its record 0's, the one the engine's own compare 0x4AB060
   reads ([top+4]+2, 16 bytes). */
static int named_on_stack(char* main_p, const char* name)
{
    char* p = *(char**)(main_p + OFF_TOPGUI);
    int n;
    for (n = 0; p && n < 32; n++) {
        const char* ctrls = *(const char* const*)(p + GM_CTRLS);
        if (ctrls && !strncmp(ctrls + G_NAME, name, 16)) return 1;
        p = *(char**)p;
    }
    return 0;
}

/* THE ENGINE'S OWN TEST FOR A MENU OVER THE WORLD, as its order check makes it (tagpu_patches.c,
   order_check): main+0x37EBE & 0x865 -- bit 0 the options stack F2/Tab opens (ARMOPT, EXITMENU,
   YESORNO, the preferences), bit 2 TALK.GUI, bit 6 SHARE.GUI -- or main+0x2BEE & 0xE0. The build
   pages stack on the base screen without either, so a name compare would not do. Leave's question
   is opened outside that stack, by its opener alone, and is named. */
int tagpu_menu_modal(void)
{
    char* main_p = *(char**)TA_MAIN;
    if (!main_p) return 0;
    return (*(const unsigned short*)(main_p + OFF_GUISTATE) & 0x865) ||
           (*(const unsigned char*)(main_p + OFF_GUISTATE2) & 0xE0) ||
           named_on_stack(main_p, YESORNO_SCREEN);
}

int tagpu_menu_leave_ready(void)
{
    return s_installed;
}

/* ---- the in-game wiki's two engine facts --------------------------------------------------

   A NETWORK GAME IS BIT 0 OF THE BYTE main+0x2A44. The frame callback takes its network branch on
   it (`test byte [eax+0x2a44],bl; je 0x496918` at 0x4967E7, bl = 1), and that branch calls the
   scheduler (0x4967F3) and the step (0x49680C) without ever reaching the pause test at 0x496920.
   Front-end code alone sets the bit (0x426D34, 0x42700C, 0x4277DF, 0x427B02, 0x427C0F, 0x428478)
   and play only ever clears it (0x41EFEC, 0x450E10, 0x4523D2, 0x496AB4, 0x496B38): every store
   whose operand carries the displacement 0x2A44, DISASSEMBLED 2026-10-25; the `or word, di` at
   0x49982F stores 4 (edi = 4 at 0x499603). So a level that is single player at one moment of play
   is single player at every later one. */
int tagpu_menu_single_player(void)
{
    char* main_p = *(char**)TA_MAIN;
    return main_p && !(*(const unsigned char*)(main_p + OFF_NETGAME) & 1);
}

/* THE SOUND SETTINGS, read where the engine's own entries read them (DISASSEMBLED: the reply player
   0x47FD70 at 0x47FDEC, 0x47FE18, 0x47FE75, 0x47FEA8..0x47FEC2; the named player 0x47F0C0). Plain
   reads of the engine's own fields on its own thread; nothing is written. */
int tagpu_menu_sound(TAGPU_SOUNDSET* out)
{
    char* main_p = *(char**)TA_MAIN;
    unsigned char bits;
    memset(out, 0, sizeof *out);
    if (!main_p) return 0;
    bits = *(const unsigned char*)(main_p + OFF_SOUNDBITS);
    out->fxvol = *(const int*)(main_p + OFF_FXVOL);
    out->mode = bits & 7;
    out->speech = (bits & 0x40) != 0;
    out->unitchat = *(const unsigned char*)(main_p + OFF_UNITCHAT);
    out->no_dsound = *(const int*)VA_NODSOUND != 0;
    out->win_sound = *(const int*)VA_WINSOUND != 0;
    return 1;
}

/* SINGLE PLAYER'S PAUSE IS BIT 0 OF main+0x38A51. A skirmish frame tests it at 0x496920
   (`test byte [eax+0x38a51],bl; jne 0x496969`) and a set bit skips only the scheduler 0x495230 and
   the step 0x495490; the draw at 0x4969CD still runs. The Pause key flips it with a word
   read-modify-write at 0x4960AA..0x4960BC and broadcasts message 0x19; the in-game menu's open sets
   it with `or byte [eax+0x38a51],1` at 0x460E00. DISASSEMBLED 2026-10-25. This is that byte's
   read-modify-write, bit 0 alone, without the 0x19 broadcast, so it is made only in single
   player, where there is no peer to tell: the test is here, beside the write. */
int tagpu_menu_pause_hold(int on, int* was)
{
    char* main_p = *(char**)TA_MAIN;
    unsigned char* b;
    if (!main_p || !tagpu_menu_single_player()) return 0;
    b = (unsigned char*)(main_p + OFF_PAUSE);
    if (was) *was = *b & 1;
    if (on) *b = (unsigned char)(*b | 1u);
    else *b = (unsigned char)(*b & ~1u);
    return 1;
}

int tagpu_menu_panel_box(int* l, int* t, int* r, int* b)
{
    int x, y, dx = 0, dy = 0;
    if (!s_installed || !s_gm) return 0;
    panel_rect(&x, &y);
    tagpu_hud_shift(&dx, &dy);
    *l = x + dx;
    *t = y + dy;
    *r = *l + s_pw - 1;
    *b = *t + s_ph - 1;
    return 1;
}

/* THE LEAVE GUARD. Leave calls the engine's YESORNO opener and leaves the rest to its OnCommand
   and the quit tail it jumps to (0x460630: the teardown, UpdateIngameGUI(1), GUI_Pop, the menu).
   Both are compared by FNV-1a against the retail exe's bytes at every Leave; on a mismatch Leave
   is refused, and the engine's own menu still leaves. */
static const struct { unsigned first, last, fnv; } LEAVE_GUARD[2] = {
    { 0x460680, 0x4607F1, 0x8B2B971Eu },     /* the opener, to its ret                           */
    { 0x4605C0, 0x46065C, 0x9EF8B480u },     /* its OnCommand, through the quit tail's ret 4     */
};

static int leave_guard(void)
{
    int i;
    for (i = 0; i < 2; i++) {
        unsigned h = 0x811C9DC5u, va;
        for (va = LEAVE_GUARD[i].first; va <= LEAVE_GUARD[i].last; va++)
            h = (h ^ *(const unsigned char*)(size_t)va) * 0x01000193u;
        if (h != LEAVE_GUARD[i].fnv) {
            char b[160];
            _snprintf(b, sizeof b, "menu: Leave refused - 0x%06X..0x%06X holds other bytes than it "
                      "was made against", LEAVE_GUARD[i].first, LEAVE_GUARD[i].last);
            b[sizeof b - 1] = 0;
            mlog(b);
            return 0;
        }
    }
    return 1;
}

/* LEAVE'S QUESTION, OPENED WHERE THIS OBSERVER OPENS THE ENGINE'S SCREENS: the engine's own Exit ->
   Main Menu path, EXITMENU's handler at 0x46082B..0x46083A -- question 0, "return to the main
   menu", then the opener -- with our title. Its OnCommand 0x4605C0 runs the quit tail on Yes and
   pops itself on No. Outside the pump's dispatch no click is waiting on an answer, so nothing is
   answered with ActDone here. */
static int leave_open(char* main_p)
{
    if (named_on_stack(main_p, YESORNO_SCREEN) || !leave_guard()) return 0;
    *(int*)VA_YESORNO_KIND = 0;
    ((void_fn)VA_YESORNO)();
    if (!named_on_stack(main_p, YESORNO_SCREEN)) {
        mlog("menu: Leave - the YESORNO opener pushed no question");
        return 0;
    }
    ((set_label_fn)VA_SETLABEL)(main_p + OFF_GUIINFO, "TITLE", "Leave this replay?");
    return 1;
}

/* ---- the per-frame tick, on the game thread ------------------------------ */

/* THE DRAW KEY'S ROW ON THE OPEN PANEL: its caption (drawkey_caption) written through the
   engine's own label setter whenever the key or the binding changes -- the panel is loaded from
   the file written at attach, so a key bound since then, or a binding, is only ever shown this
   way -- and a binding ended when the panel is not up, so a key pressed after it closes plays.
   s_dkShown is what the panel shows: the key, bit 16 a binding, 0 nothing written yet. */
static void drawkey_tick(char* main_p)
{
    char* top;
    char cap[128];
    unsigned want;
    if (!s_gm) {
        if (tagpu_board_binding()) tagpu_board_bind(0);
        s_dkShown = 0;
        s_sizeShown = -1;
        return;
    }
    want = (unsigned)tagpu_settings_drawkey() | (tagpu_board_binding() ? 0x10000u : 0u);
    top = *(char**)(main_p + OFF_TOPGUI);
    /* only on our own screen while it is the top one: the setter writes the TOP screen */
    if (want != s_dkShown && top && *(void**)(top + GM_ONCMD) == (void*)tagpu_menu_oncommand) {
        memset(cap, 0, sizeof cap);
        drawkey_caption(cap, sizeof cap);
        ((set_label_fn)VA_SETLABEL)(main_p + OFF_GUIINFO, "DRAWKEY", cap);
        s_dkShown = want;
    }
    /* the Screen size row's caption, the same way */
    if (s_sizeShown != s_sizeSel && top && *(void**)(top + GM_ONCMD) == (void*)tagpu_menu_oncommand) {
        memset(cap, 0, sizeof cap);
        if (s_sizeSel < s_nsizes)
            _snprintf(cap, sizeof cap - 1, "%dx%d", s_size[s_sizeSel].w, s_size[s_sizeSel].h);
        ((set_label_fn)VA_SETLABEL)(main_p + OFF_GUIINFO, "SCREENSIZE", cap);
        s_sizeShown = s_sizeSel;
    }
    panel_noaccel((char*)s_gm);
}

/* `inplay`: the draw is the game's own (0x4969CD). The poster 0x495A30 draws too, with the back
   buffer's address on its stack, and a frame not drawn has read the sort's dimensions. */
static void menu_tick(int inplay)
{
    static int s_firstTick;
    char* main_p = *(char**)TA_MAIN;
    DWORD now;

    if (!main_p) return;
    if (!s_firstTick) { s_firstTick = 1; mlog("menu: first frame tick (DrawGameScreen)"); }

    /* Popped behind our back -- the game ended, the map changed, or something
       else took the stack down. Put the buffer back before the engine's own
       screen name is compared against ours forever. */
    if (s_gm && !on_stack(main_p, s_gm)) {
        slot_forget();
        lstrcpynA(main_p + OFF_EXPECT, s_saved, 16);
    }

    now = GetTickCount();
    if (now - s_lastPoll >= POLL_MS) {
        /* The file is a LEVEL sampled on its EDGES, not a level polled: the
           sprocket owns s_want too, and a file read every 250 ms would undo
           every click the moment it was made. */
        int f = exists(OPEN_FILE);
        s_lastPoll = now;
        if (f != s_fileWas) {
            s_fileWas = f;
            s_want = f;
            if (f) s_fresh = 1;
        }
    }
    if (s_sizeGo && inplay) {
        /* The panel comes down for the switch, its surface and its place being the old screen's,
           and goes back up at the new size, on the tab it was on, below. */
        int go = s_sizeGo - 1;
        s_sizeGo = 0;
        if (s_gm) slot_close(main_p);
        s_fresh = 1;                    /* the list and the rows read again at the new size */
        s_reblit = 1;
        if (go < s_nsizes) size_switch(main_p, s_size[go].w, s_size[go].h);
    }
    if (s_gm && !s_want) slot_close(main_p);
    if (!s_gm && s_want) {
        slot_open(main_p, s_fresh);
        s_fresh = 0;
        /* the debt stays until an open succeeds: a load that failed has nothing to mark under */
        if (s_reblit && s_gm) { reblit_under(); s_reblit = 0; }
    }
    else if (s_gm) {
        /* Re-assert the name every frame. The engine rebuilds the in-game stack
           on its own account, and the buffer is the only thing that keeps a
           screen over the world from being popped at the next of 21 sites. */
        lstrcpynA(main_p + OFF_EXPECT, SCREEN, 16);
    }
    if (tagpu_hudinput_leave_due()) tagpu_hudinput_leave_opened(leave_open(main_p));
    tagpu_hudinput_leave_shown(named_on_stack(main_p, YESORNO_SCREEN));
    drawkey_tick(main_p);
}

static int __cdecl before_update(void* entry_esp)
{
    menu_tick(((void**)entry_esp)[0] == (void*)RET_INPLAY);
    return 0;                           /* never hijack the return */
}

void tagpu_menu_nodraw_frame(void)
{
    if (s_installed) menu_tick(0);
}

/* ---- init ---------------------------------------------------------------- */
static void read_tokens(void)
{
    HANDLE h;
    char buf[256];
    DWORD n = 0;
    const char* k;

    h = CreateFileA(ON_FILE, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                    0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) return;
    if (!ReadFile(h, buf, sizeof buf - 1, &n, 0)) n = 0;
    CloseHandle(h);
    buf[n] = 0;
    k = strstr(buf, "rows=");
    if (k) {
        int r = atoi(k + 5);
        if (r >= 1 && r <= R_COUNT) s_nrows = r;
    }
}

/* ===================== the front-end screen (VISUALS.GUI) =================
   The render options reachable before a game starts, on the screen TA already
   ships for display settings: Single Player -> Options -> Visuals.

   WHY WE MAY REPLACE IT AT ALL. GUI_Load reads VISUALS.GUI out of our own
   folder while the observers are in (`gui_redirect`), so neither the stock
   file nor a mod's is consulted, whatever the engine's gui folder is called.
   The screen ships as a third file in the archive the DLL already writes at
   attach, with no gadget-array surgery and no patched stock archive. It
   replaces a mod's Visuals screen as it replaces the stock one.

   WHAT THE STOCK FILE ACTUALLY IS, and it is not what the screenshot suggests:
   VISUALS.GUI carries ONLY the right-hand column -- eleven gadgets, the five
   video controls and their captions. The tab column (SOUND / MUSIC / INTERFACE
   / VISUALS) and the action column (OK / Cancel / Restore / Undo) are
   STARTOPT.GUI's. So re-emitting this file cannot break the tabs or the
   buttons, and the space we may lay out in is what STARTOPT leaves free: x from
   about 200 to 470, between its tabs (68..188) and its actions (478..598).

   AND IT IS NOT A SCREEN OF ITS OWN. `0x45E5E0` loads STARTOPT.GUI with flags
   `0x80` (which pushes) and then loads VISUALS.GUI with flags **`0x200`**, and
   `0x200` is GUI_Load's MERGE flag: `0x4AAA2F` branches on it and parses the
   file straight into the tail of the CURRENT top screen's `ControlsAry`
   (`0x4AAA31`: `edi = gi->TheActive_GUIMEM`, `ebp = ctrls + (count+1)*0x15B`),
   sums the counts into `ctrls+0xB6` (`0x4AABE6`), skips the stack push
   entirely (`0x4AAC54`), and then stamps the LOADED file's name over
   `ControlsAry[0].name` (`0x4AAC98`). So the screen `tacli ui` calls
   VISUALS.GUI is one GUIMEMSTRUCT holding STARTOPT's tabs and actions, the
   stock video controls and our rows, all in one array -- which is exactly what
   a snapshot of it shows, and why our rows and the tab buttons are
   indistinguishable to `0x45E100`. The STARTOPT.GUI that `tacli` reports
   *under* it is the earlier, un-merged one the Options click pushed; a tab
   switch pops the merged screen and that one rebuilds the next tab the same
   way.

   THE LAYOUT is two columns, WINDOW and RENDERER (the geometry block below).
   The stock gadgets the store still leaves the engine keep their names, their
   sizes and their stock ORDER -- only x and y move -- so anything in the
   engine that dispatches by index rather than by name sees them as before.

   THE ROWS ARE THE IN-GAME SCREEN'S, the same `s_row` table and the same
   `s_stage` model: one model, two views. A player who sets Classic++ here has
   set it for the game, and the in-game screen opens agreeing with them.

   TWO OBSERVERS, AND NEITHER SKIPS ANYTHING (tagpu_detour.h: an observer is
   byte-identical to the engine running alone, which is what makes replacing a
   stock screen's behaviour safe):
     - `0x45E5E0`, the visual-options dialog build, on RETURN: the gadgets exist
       by then, so the plates are set from the values in force there.
     - `0x45E100`, OnCommand_VISUALRT_GUI, on ENTRY: the click is ours if the
       actuated gadget carries one of our names, and `tagpu_menu_oncommand` is
       already exactly that test -- it maps the index to a row BY NAME and
       returns silently otherwise, so the front end reuses it unchanged. The
       engine's own handler then runs and finds none of its gadgets actuated. */

#define VA_VIS_BUILD    0x0045E5E0u     /* dialog build, stdcall(int selvmode) */
typedef void (__stdcall *vis_build_fn)(int selvmode);
/* 0x45E100 (OnCommand_VISUALRT_GUI) is NOT detoured -- see tagpu_vis_oncommand */
static const unsigned char VIS_BUILD_STOLEN[7] =
    { 0x8B, 0x44, 0x24, 0x04, 0x83, 0xEC, 0x10 };   /* mov eax,[esp+4]; sub esp,0x10 */

#define VIS_FILE      GUI_DIR "/visuals.gui"

/* ---- the layout, in screen coordinates ----------------------------------
   TWO COLUMNS, in the space STARTOPT leaves free: x 200..470, between its tab
   column (68..188) and its action column (478..598). The left column is the
   WINDOW -- what the picture is displayed in -- and the right one the
   RENDERER; the stock controls are folded into whichever column they belong
   to rather than kept as a third.

   THE RECESSES ARE OURS (see `draw_recess_frame`). STARTOPT's background PCX
   paints one column of them, centred on the stock gadget column at x = 278,
   and it is the game's art: we cannot repaint it and do not ship it. Two
   columns therefore cannot sit in it, so every control here gets an `id=12`
   recess frame of its own placed behind it, and the stock background shows
   through everywhere between them. */
#define VP_X      200           /* the ground panel, in screen coordinates     */
/* VP_Y clears the background's own "VISUAL" title, whose glyphs end at y = 50
   -- at 46 the panel would eat the bottom of the L. */
#define VP_Y       54
#define VP_W      270
#define VP_H      420
#define VC0_X     207           /* the WINDOW column                           */
#define VC1_X     342           /* the RENDERER column, clear of the actions   */
#define VCOL_W    120
#define VHDR_Y     56           /* the column heading                          */
#define VRULE_Y    72
#define VROW_Y0    80           /* the first row's caption                     */
#define VPITCH     36
#define VLBL_H     14
#define VCTL_DY    16           /* caption -> control                          */
#define VCTL_H     20
#define VSLD_W    122           /* both stock sliders, so one recess fits both */
#define VSLD_H     16
#define VPAD        2           /* the recess's margin around its control      */

/* The screen's own GAF is `anims\\<panel gadget's name>.GAF` -- `0x4A8537`
   strncpy's `ControlsAry[0].name` into the path and `0x4A8565` sets the
   extension -- and `GUI_Load` stamps that name with the file it loaded. The
   merge renames the screen VISUALS.GUI, so ours is `anims/visuals.gaf`. The
   stock game ships no such file, so nothing is shadowed. */
#define VIS_GAF       "anims/visuals.gaf"
#define ART_VISBG     "VISBG"       /* the one ground frame, VP_W x VP_H       */

/* the control positions, in screen coordinates: the WINDOW column's four
   buttons and two sliders, then the RENDERER column's rows on one pitch */
/* The Gamma slider ends at 352 and the panel runs to VP_Y + VP_H = 474, so the
   GPU row's caption at 364 and its control at 380 sit in free space -- no
   stock control moves and the panel does not grow.

   A WIDER CONTROL IS NOT AVAILABLE [MEASURED 2026-09-15]. A device name is
   ~23 characters ("NVIDIA GeForce RTX 4070") and this plate shows about
   thirteen, and giving the row the panel's full 255 px as a footer under both
   columns changes nothing: a stage button's art is `commongui.stagebuttnN`
   and that art is **120x20** (gui-gadgets.md 10.2), so the engine draws the
   same plate and clips the caption to it whatever `w` says -- a 255-px row
   renders exactly the same "NVIDIA GeForce" with the stage bars over its
   tail. The caption's width is not ours to set, so the row sits where it fits
   and `build_gpu_text` drops the part of the name that
   distinguishes nothing instead. */
static const short VC0_BTN[4] = { 96, 140, 184, 380 };
#define VC0_BTN_N (int)(sizeof VC0_BTN / sizeof VC0_BTN[0])
static const short VC0_SLD[2] = { 244, 336 };

/* THE VSYNC ROW IS A RENDERER ROW SHOWN IN THE WINDOW COLUMN. It is `s_row`'s,
   because the in-game panel carries it too, and it is found by name like every
   row of that table, so where the .GUI puts it is free. The RENDERER column
   has no room for a ninth: its slot would be 80 + 44 * 8 = 432, a control at
   448..468 whose recess meets the panel's bottom-right bolt at 465 -- and the
   panel cannot grow, the screen ends at 480. The WINDOW column has a slot
   between its two sliders: Screen Size ends at 260 and Gamma's caption is at
   320, and the row takes 276..312. The RENDERER column closes up over the gap
   (`vis_pos`). */
#define VSYNC_Y   276
/* THE MEGA MAP WHEEL ROW is a control setting, and the RENDERER column is
   full, so it takes the WINDOW column's last slot: under the GPU row (caption
   364, control 380..400), one 44-px pitch down, its control at 420..440 and
   its recess to 442 -- clear of the Resource profile caption at 452. */
#define WHEEL_Y   404

/* Where a row of s_row sits on the front-end screen: the caption's top-left.
   The RENDERER column takes every row but the two the WINDOW column carries,
   one slot each, top down, closing up over the gaps they leave. */
static int vis_shown(int row)
{
    return row != R_BUILDTIME && row != R_FORMATION && row != R_SMARTSEL && row != R_MEGAZOOM && row != R_RADARDOTS && row != R_MARKLIFE &&
           row != R_DRAWKEY && row < R_RANGES;
}

/* how many of the first `rows` rows the front-end screen shows */
static int vis_count(int rows)
{
    int i, n = 0;
    for (i = 0; i < rows; i++) n += vis_shown(i);
    return n;
}

static void vis_pos(int row, int* x, int* y)
{
    int slot = row - (row > R_VSYNC) - (row > R_WHEEL);
    if (row == R_VSYNC || row == R_WHEEL) {
        *x = VC0_X;
        *y = row == R_VSYNC ? VSYNC_Y : WHEEL_Y;
        return;
    }
    *x = VC1_X;
    *y = VROW_Y0 + VPITCH * slot;
}

/* ONE GROUND, NOT FIFTEEN RECESSES. A small recess frame behind each control,
   with the stock background showing between them, cannot work: STARTOPT's
   background paints its own row of recess bars across x 267..405 -- the middle
   of the space, because it was drawn for ONE centred column -- so between two
   columns those bars show through as stripes behind our captions. They are the
   game's art and we neither ship nor repaint it, so the only way to be rid of
   them is to cover them. This panel does, and carries our own recesses on its
   face. */
static void draw_visbg(unsigned char* f, int w, int h)
{
    Surf s; int y, i;
    s.p = f; s.w = w; s.h = h;

    for (y = 0; y < h; y++) {
        int t = y * 3 / h;
        fillrect(&s, 0, y, w, 1,
                 (unsigned char)(t == 0 ? IX_GROUND_HI :
                                 t == 1 ? IX_GROUND_MID : IX_GROUND_LO));
    }
    hline(&s, 0, w - 1, 0, IX_EDGE);
    hline(&s, 0, w - 1, h - 1, IX_EDGE);
    vline(&s, 0, 0, h - 1, IX_EDGE);
    vline(&s, w - 1, 0, h - 1, IX_EDGE);
    hline(&s, 1, w - 2, 1, IX_BEVEL_HI);
    vline(&s, 1, 1, h - 2, IX_BEVEL_HI);
    hline(&s, 1, w - 2, h - 2, IX_BEVEL_LO);
    vline(&s, w - 2, 1, h - 2, IX_BEVEL_LO);

    bolt(&s, 8, 8);
    bolt(&s, w - 9, 8);
    bolt(&s, 8, h - 9);
    bolt(&s, w - 9, h - 9);

    /* a rule under each column heading */
    for (i = 0; i < 2; i++) {
        int x = (i ? VC1_X : VC0_X) - VP_X;
        hline(&s, x, x + VCOL_W - 1, VRULE_Y - VP_Y,     IX_EDGE);
        hline(&s, x, x + VCOL_W - 1, VRULE_Y - VP_Y + 1, IX_BEVEL_HI);
    }

    /* one recess per control, at the position the .GUI puts the control */
    for (i = 0; i < VC0_BTN_N; i++)
        recess(&s, VC0_X - VP_X - VPAD, VC0_BTN[i] - VP_Y - VPAD,
               VCOL_W + 2 * VPAD, VCTL_H + 2 * VPAD);
    for (i = 0; i < 2; i++)
        recess(&s, VC0_X - VP_X - VPAD, VC0_SLD[i] - VP_Y - VPAD,
               VSLD_W + 2 * VPAD, VSLD_H + 2 * VPAD);
    for (i = 0; i < s_nrows; i++) {     /* the rows of s_row: one recess each */
        int x, y;
        if (!vis_shown(i)) continue;
        vis_pos(i, &x, &y);
        recess(&s, x - VP_X - VPAD, y + VCTL_DY - VP_Y - VPAD,
               VCOL_W + 2 * VPAD, VCTL_H + 2 * VPAD);
    }
}


#define VIS_STOCK_N    5

typedef struct {
    int         id, assoc, x, y, w, h, attribs, colorf, cattr;
    const char* name;
    const char* text;           /* label/button caption, or NULL           */
    int         a, b;           /* button: quickkey, stages. slider: range, thick */
} VisStock;

/* The stock gadgets the store still leaves the engine, verbatim from the
   shipped VISUALS.GUI (extracted with tools/hpipack.py) except for x and y, in
   their own order. SHADING, ANTI and BSHADOWS and their captions are GONE:
   their bits are the store's (the engine options section), and `0x45E5E0`
   looks each up with `0x49FDF0`, which answers -1 for a missing name and is
   skipped [DISASSEMBLED 0x45E96A, 0x45E99E, 0x45E9D3]. GAMMA and VIDSLDR must
   stay, under those names: their lookup, `0x4A0200`, ends the process on a
   miss.

   ONLY x AND y MOVE. Every other field is the stock one, `assoc` included:
   243 is what binds the synthesized scroll arrows to VIDSLDR rather than to
   GAMMA (see `common` above), and `commonattribs` is what picks each caption's
   face. VIDSLDR's width goes 121 -> 122 so that it and GAMMA share one recess
   frame; that moves its knob track by one pixel and nothing else. */
static const VisStock s_visStock[VIS_STOCK_N] = {
    /* id  asc      x    y       w       h  att  cf  ca   name        text            a    b   */
    { 4,   0, VC0_X, 336, VSLD_W, VSLD_H,  1,  4,   0, "GAMMA",    NULL,          114, 20 },
    { 5,   0, VC0_X, 320, VCOL_W, VLBL_H, 18, 15, 104, "TEXT",     "Gamma",         0, 0 },
    { 4, 243, VC0_X, 244, VSLD_W, VSLD_H,  1,  4,   0, "VIDSLDR",  NULL,          114, 26 },
    { 5, 243, VC0_X, 228, VCOL_W, VLBL_H, 18, 15,   0, "VIDVAL",   "640x480",       0, 0 },
    { 5, 243, VC0_X, 212, VCOL_W, VLBL_H, 18, 15, 104, "VIDTEXT",  "Screen Size",   0, 0 },
};

/* ---- the WINDOW rows ----------------------------------------------------
   These four are the FORK's settings, not the engine's: they change the window
   the picture is presented in rather than what is drawn into it. That is why
   they are not in `s_row` and never appear on the in-game panel -- and why
   every one of them is applied on the thread that owns the window (below)
   rather than wherever the click happened to land. */
static volatile LONG s_scaleOpen = -1;  /* the UI scale in force at open, -1 off */
/* Game thread: the window rows clicked since the screen opened, and the
   store's Monitor then (-1 none) -- what Undo puts back (vis_undo). */
static int s_vtouched[VD_COUNT];
static int s_monOpen = -1;
/* the store's Gamma and screen size at open: what Undo puts back */
static int s_gammaOpen = 12, s_resOpen;
static int vrow_held(int row);

#define VD_MONMAX 8
static char s_monText[VD_MONMAX * 20];
static RECT s_monRect[VD_MONMAX];
static char s_monDev[VD_MONMAX][CCHDEVICENAME + 1];  /* the device name the store keeps */
static int  s_monCount;
/* Is `s_vstage[VD_MON]` a CHOICE, or just the zero the array was born with?
   The difference matters to `tagpu_menu_monitor`, whose caller needs to fall
   back to the live window while the answer is "nobody has said". Set where the
   row is seeded from the window, and where the player actuates it. */
static int  s_monChosen;

/* HUD SCALE (tagpu_hud.h, gui-renderer.md 22), 0 = Auto. These are
   percentages of the HUD's stock size, and Auto is the ceiling H/480, where
   the panel exactly fills the screen height.

   SIX STAGES BECAUSE THE ROW CYCLES. A 25%-step ladder to 450% would be
   fifteen clicks to cross; these five stops span every surface a player can
   pick (the ceiling is 1.00 at 640x480, 1.60 at 1024x768, 2.25 at 1080p and
   4.50 at 4K). Stages past a
   screen's ceiling are SKIPPED as the row cycles rather than greyed: the
   engine's VA_SETGRAYED is per gadget, not per stage, so a greyed row would
   take the honourable stages down with the dishonourable ones. */
static const int SCALE_VAL[6] = { 0, 100, 150, 200, 300, 400 };

typedef struct {
    const char* name;
    const char* label;
    const char* text;
    int         stages;
} VisRow;

/* THE GPU ROW'S LABEL SAYS "(Vulkan)" AND THAT IS THE STATED LIMIT, not a
   decoration. The row binds the VULKAN device and nothing else, and under
   the GDI backend there is no device for it to bind.
   `vrow_greyed` greys the row whenever the Vulkan lane is not armed, so it
   never looks live while it cannot bite -- which is also what keeps the
   one-stage "(not listed yet)" row inert, since the engine REWRITES a
   `stages=1` button to 2 at `0x4A803C` and would otherwise have a second,
   captionless stage to cycle into. */
static char s_gpuText[TAGPU_VK_MAXGPU * (TAGPU_VK_NAMELEN + 1) + 24];

static VisRow s_vrow[VD_COUNT] = {
    { "VMODE",  "Display mode", "Window|Fullscreen",          2 },
    { "VMON",   "Monitor",      s_monText,                    0 },
    { "VSCALE", "UI scale",     "Auto|100%|150%|200%|300%|400%", 6 },
    { "VGPU",   "GPU (Vulkan)", s_gpuText,                    0 },
};

static BOOL CALLBACK mon_cb(HMONITOR h, HDC dc, LPRECT clip, LPARAM p)
{
    MONITORINFOEXA mi;
    (void)dc; (void)clip; (void)p;
    if (s_monCount >= VD_MONMAX) return FALSE;
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoA(h, (MONITORINFO*)&mi)) return TRUE;
    lstrcpynA(s_monDev[s_monCount], mi.szDevice, sizeof s_monDev[0]);
    s_monRect[s_monCount++] = mi.rcMonitor;
    return TRUE;
}

/* Built once at attach, because the `.GUI` is written then and a stage button's
   captions live in the file. A monitor hot-plugged afterwards is not offered
   until the next launch, which is the same bargain every other caption makes. */
static void enum_monitors(void)
{
    int i, at = 0;
    s_monCount = 0;
    s_monText[0] = 0;
    EnumDisplayMonitors(NULL, NULL, mon_cb, 0);
    for (i = 0; i < s_monCount; i++) {
        at += _snprintf(s_monText + at, sizeof s_monText - at - 1, "%s%d: %ldx%ld",
                        i ? "|" : "", i + 1,
                        s_monRect[i].right - s_monRect[i].left,
                        s_monRect[i].bottom - s_monRect[i].top);
        if (at >= (int)sizeof s_monText - 1) break;
    }
    s_monText[sizeof s_monText - 1] = 0;
    if (s_monCount < 1) { lstrcpynA(s_monText, "1: default", sizeof s_monText); s_monCount = 1; }
    s_vrow[VD_MON].stages = s_monCount;

    /* The store keeps the monitor BY DEVICE NAME, because the enumeration order
       is not stable across a hot-plug; the list is handed over once, here,
       before any other thread exists, and never changes. A stored monitor that
       is attached is the choice from the first frame -- which is what places a
       fullscreen window on it (`util_target_monitor`). */
    {
        const char* names[VD_MONMAX];
        int m;
        for (i = 0; i < s_monCount; i++) names[i] = s_monDev[i];
        tagpu_settings_monitors(names, s_monCount);
        if (tagpu_settings_get(TS_MONITOR, &m) && m >= 0 && m < s_monCount) {
            s_vstage[VD_MON] = m;
            s_monChosen = 1;
        }
    }
}

/* The GPU row's captions, from the cache `tagpu_vk.gpus` -- which the previous
   launch's enumeration worker wrote, because this runs at DLL attach and a
   Vulkan instance may not be created there (tagpu_vk.h). Same shape as
   `enum_monitors`, same bargain: a card added since the last launch is offered
   at the next one.

   A machine with no cache yet, or with no Vulkan at all, gets ONE stage saying
   so -- never a zero-stage button, which the engine would divide by. */
/* THE PLATE SHOWS ABOUT THIRTEEN CHARACTERS and a device name is twice that,
   so the caption drops the longest LEADING RUN OF WHOLE WORDS THAT EVERY
   DEVICE SHARES. That is not a vendor table and not a guess: it is exactly the
   text that distinguishes none of them, computed from the list in front of us.
   Two NVIDIA cards would otherwise both plate as "NVIDIA GeForce" -- the row
   would look broken and be useless -- and stripping that prefix leaves
   "RTX 4070" and "RTX 3060", which is the whole of what the player is
   choosing between. A list whose names differ from the first character (the
   reference setup's 4070 beside llvmpipe) has no common prefix and is left
   alone, and the engine clips the long one; the full name reaches `tagpu.log`
   and the stored cfg either way. Never applied to a single-device list, where
   the "shared" prefix would be the entire name. */
static int gpu_common_prefix(int n)
{
    int k = 0, i;
    if (n < 2) return 0;
    for (;;) {
        char c = tagpu_vk_gpu_name(0)[k];
        if (!c) break;
        for (i = 1; i < n; i++)
            if (tagpu_vk_gpu_name(i)[k] != c) c = 0;
        if (!c) break;
        k++;
    }
    while (k && tagpu_vk_gpu_name(0)[k - 1] != ' ') k--;   /* whole words only */
    /* and never so far that some device is left with nothing to show */
    for (i = 0; i < n; i++)
        if (!tagpu_vk_gpu_name(i)[k]) return 0;
    return k;
}

static void build_gpu_text(void)
{
    int n = tagpu_vk_gpu_count(), i, at = 0, cut;

    /* stage 0 is Auto: the lane ranks the devices itself (tagpu_vk.c) */
    lstrcpynA(s_gpuText, "Auto", sizeof s_gpuText);
    at = 4;
    if (n > TAGPU_VK_MAXGPU) n = TAGPU_VK_MAXGPU;
    cut = gpu_common_prefix(n);
    for (i = 0; i < n; i++) {
        int k = _snprintf(s_gpuText + at, sizeof s_gpuText - at - 1, "|%s",
                          tagpu_vk_gpu_name(i) + cut);
        /* `_snprintf` returns -1 on truncation AND leaves no terminator, so a
           break has to put one back -- otherwise the tail of a half-written
           caption would run on into whatever the buffer held. It cannot
           truncate at today's bounds; it is written this way so that it still
           cannot the day TAGPU_VK_MAXGPU or NAMELEN moves. */
        if (k < 0 || k >= (int)(sizeof s_gpuText - at - 1)) { s_gpuText[at] = 0; n = i; break; }
        at += k;
    }
    s_gpuText[sizeof s_gpuText - 1] = 0;
    /* NEVER A ZERO-STAGE BUTTON: the engine's own advance wraps against the
       stage count and would divide by it. One stage saying why is the answer
       to "no cache yet" and to "no Vulkan runtime installed" alike. */
    if (!n) lstrcpynA(s_gpuText, "(not listed yet)", sizeof s_gpuText);
    s_vrow[VD_GPU].stages = n + 1;
}

/* Declared in tagpu_menu.h, called by `util_target_monitor`.

   READ FROM A THREAD THAT IS NOT THE ONE THAT WRITES, and safe by construction
   rather than by the two being the same thread today. `s_monRect` and
   `s_monCount` are written once, in `enum_monitors` at DLL attach, before any
   other thread exists, and never again -- a monitor hot-plugged later is not
   offered until the next launch, which is the bargain the captions already make.
   `s_vstage[VD_MON]` is a naturally aligned int, so the read cannot tear, and it
   is BOUNDED against `s_monCount` here before it indexes anything: the worst a
   racing click can do is hand back the monitor selected one click ago. A stale
   `s_monChosen` reads as "nobody has chosen", whose answer is
   `util_default_monitor` -- the correct fallback, not a wrong rect. */
BOOL tagpu_menu_monitor(RECT* out)
{
    int i = s_vstage[VD_MON];
    if (!out || !s_monChosen || i < 0 || i >= s_monCount) return FALSE;
    if (s_monRect[i].right <= s_monRect[i].left ||
        s_monRect[i].bottom <= s_monRect[i].top) return FALSE;
    *out = s_monRect[i];
    return TRUE;
}

static int build_visuals_gui(char* b, int cap, int rows)
{
    int at = 0, i, g = 1;

    at = gput(b, cap, at, "[GADGET0]\r\n\t{\r\n");
    at = common(b, cap, at, 0, 0, "visuals.GUI", 0, 0, 639, 480, 0, 0, 1);
    at = gput(b, cap, at,
        "\ttotalgadgets=%d;\r\n"
        "\t[VERSION]\r\n\t\t{\r\n\t\tmajor=1;\r\n\t\tminor=0;\r\n\t\trevision=1;\r\n\t\t}\r\n"
        "\tpanel=;\r\n\tcrdefault=;\r\n\tescdefault=;\r\n\tdefaultfocus=;\r\n\t}\r\n",
        1 + VIS_STOCK_N + 3 +
        (vis_count(rows) + VD_COUNT) * 2);

    /* THE GROUND FIRST, so every caption and control is drawn on top of it --
       gadgets are drawn in array order, and ours are appended to STARTOPT's,
       so this covers the background's own recess bars and nothing else. */
    at = gput(b, cap, at, "[GADGET%d]\r\n\t{\r\n", g++);
    at = common(b, cap, at, 12, 0, ART_VISBG, VP_X, VP_Y, VP_W, VP_H, 0, 15, 0);
    at = gput(b, cap, at, "\t}\r\n");

    /* ---- the stock gadgets, moved but otherwise verbatim ----------------- */
    for (i = 0; i < VIS_STOCK_N; i++) {
        const VisStock* s = &s_visStock[i];
        at = gput(b, cap, at, "[GADGET%d]\r\n\t{\r\n", g++);
        at = common(b, cap, at, s->id, s->assoc, s->name, s->x, s->y, s->w, s->h,
                    s->attribs, s->colorf, s->cattr);
        if (s->id == 1)
            at = gput(b, cap, at, "\tstatus=0;\r\n\ttext=%s;\r\n\tquickkey=%d;\r\n"
                                  "\tgrayedout=0;\r\n\tstages=%d;\r\n\t}\r\n",
                      s->text, s->a, s->b);
        else if (s->id == 4)
            at = gput(b, cap, at, "\trange=%d;\r\n\tthick=%d;\r\n\tknobpos=0;\r\n"
                                  "\tknobsize=10;\r\n\t}\r\n", s->a, s->b);
        else
            at = gput(b, cap, at, "\ttext=%s;\r\n\tlink=;\r\n\t}\r\n", s->text);
    }

    /* ---- the two column headings ----------------------------------------- */
    at = gput(b, cap, at, "[GADGET%d]\r\n\t{\r\n", g++);
    at = common(b, cap, at, 5, 0, "TEXT", VC0_X, VHDR_Y, VCOL_W, VLBL_H, 18, 15, 104);
    at = gput(b, cap, at, "\ttext=%s;\r\n\tlink=;\r\n\t}\r\n", "Window");
    at = gput(b, cap, at, "[GADGET%d]\r\n\t{\r\n", g++);
    at = common(b, cap, at, 5, 0, "TEXT", VC1_X, VHDR_Y, VCOL_W, VLBL_H, 18, 15, 104);
    at = gput(b, cap, at, "\ttext=%s;\r\n\tlink=;\r\n\t}\r\n", "Impure options");

    /* ---- the WINDOW rows -------------------------------------------------- */
    {
        static const short dy[VD_COUNT] = { 80, 124, 168, 364 };
        for (i = 0; i < VD_COUNT; i++) {
            at = gput(b, cap, at, "[GADGET%d]\r\n\t{\r\n", g++);
            at = common(b, cap, at, 5, 0, "TEXT", VC0_X, dy[i], VCOL_W, VLBL_H, 18, 15, 104);
            at = gput(b, cap, at, "\ttext=%s;\r\n\tlink=;\r\n\t}\r\n", s_vrow[i].label);

            at = gput(b, cap, at, "[GADGET%d]\r\n\t{\r\n", g++);
            at = common(b, cap, at, 1, 0, s_vrow[i].name, VC0_X, dy[i] + VCTL_DY,
                        VCOL_W, VCTL_H, 1, 0, 0);
            at = gput(b, cap, at, "\tstatus=0;\r\n\ttext=%s;\r\n\tquickkey=0;\r\n"
                                  "\tgrayedout=0;\r\n\tstages=%d;\r\n\t}\r\n",
                      s_vrow[i].text, s_vrow[i].stages);
        }
    }

    /* ---- the rows of s_row: the RENDERER column, Vsync and the wheel aside -- */
    for (i = 0; i < rows; i++) {
        int x, y;
        if (!vis_shown(i)) continue;
        vis_pos(i, &x, &y);
        at = gput(b, cap, at, "[GADGET%d]\r\n\t{\r\n", g++);
        at = common(b, cap, at, 5, 0, "TEXT", x, y, VCOL_W, VLBL_H, 18, 15, 104);
        at = gput(b, cap, at, "\ttext=%s;\r\n\tlink=;\r\n\t}\r\n", s_row[i].label);

        at = gput(b, cap, at, "[GADGET%d]\r\n\t{\r\n", g++);
        at = common(b, cap, at, 1, 0, s_row[i].name, x, y + VCTL_DY,
                    VCOL_W, VCTL_H, 1, 0, 0);
        at = gput(b, cap, at, "\tstatus=0;\r\n\ttext=%s;\r\n\tquickkey=0;\r\n"
                              "\tgrayedout=0;\r\n\tstages=%d;\r\n\t}\r\n",
                  s_row[i].text, s_row[i].stages);
    }
    at = gput(b, cap, at, "[GADGET%d]\r\n\t{\r\n", g++);
    at = common(b, cap, at, 5, 0, "PROFILE", VC0_X, 452, VP_W - 14, 18, 1, 15, 0);
    at = gput(b, cap, at, "\ttext=Resource profile;\r\n\t}\r\n");
    return at;
}



/* ---- the in-game Visuals screen, VISUALRT.GUI -----------------------------
   The stock screen is Gamma, three toggles and Restore/Undo on the shared
   `commongui.visualsrt` art, whose recesses ARE its layout (gui-gadgets.md
   10.3). The three toggles are the store's now -- Shadows is the sprocket
   panel's row, Shading and Anti-alias follow keys with no row (the engine
   options section) -- so the screen keeps Gamma and the two actions, on a ground of our own:
   left on the stock art, their three recesses would be empty bands.

   THE SAME RECT AND THE SAME NAMES as stock: the header at (128,128) 150x352,
   GAMMA, RESTORE and UNDO where the stock file puts them. `0x45E5E0` finds
   GAMMA by name through `0x4A0200`, which is FATAL on a miss ("Error in GUI
   layout"), so that name is not ours to change; the three it skips when
   absent (`0x49FDF0` returns -1) are simply not here. The ground is `id=12`
   VRTBG in `anims/visualrt.gaf` -- the screen's own GAF, which stock does not
   ship, so nothing is shadowed. */
#define VRT_W      150
#define VRT_H      352
#define ART_VRTBG  "VRTBG"
#define VRT_FILE   GUI_DIR "/visualrt.gui"
#define VRT_GAF    "anims/visualrt.gaf"

static void draw_vrtbg(unsigned char* f, int w, int h)
{
    Surf s; int y;
    s.p = f; s.w = w; s.h = h;
    for (y = 0; y < h; y++) {
        int t = y * 3 / h;
        fillrect(&s, 0, y, w, 1,
                 (unsigned char)(t == 0 ? IX_GROUND_HI :
                                 t == 1 ? IX_GROUND_MID : IX_GROUND_LO));
    }
    hline(&s, 0, w - 1, 0, IX_EDGE);
    hline(&s, 0, w - 1, h - 1, IX_EDGE);
    vline(&s, 0, 0, h - 1, IX_EDGE);
    vline(&s, w - 1, 0, h - 1, IX_EDGE);
    hline(&s, 1, w - 2, 1, IX_BEVEL_HI);
    vline(&s, 1, 1, h - 2, IX_BEVEL_HI);
    hline(&s, 1, w - 2, h - 2, IX_BEVEL_LO);
    vline(&s, w - 2, 1, h - 2, IX_BEVEL_LO);
    bolt(&s, 6, 6);
    bolt(&s, w - 7, 6);
    bolt(&s, 6, h - 7);
    bolt(&s, w - 7, h - 7);
    recess(&s, 13 - VPAD, 24 - VPAD, 120 + 2 * VPAD, 16 + 2 * VPAD);    /* GAMMA   */
    recess(&s, 13 - VPAD, 269 - VPAD, 120 + 2 * VPAD, 20 + 2 * VPAD);   /* RESTORE */
    recess(&s, 13 - VPAD, 304 - VPAD, 120 + 2 * VPAD, 20 + 2 * VPAD);   /* UNDO    */
}

static int build_visualrt_gui(char* b, int cap)
{
    int at = 0, g = 1;
    at = gput(b, cap, at, "[GADGET0]\r\n\t{\r\n");
    at = common(b, cap, at, 0, 0, "HEADER", 128, 128, VRT_W, VRT_H, 0, 0, 1);
    at = gput(b, cap, at,
        "\ttotalgadgets=%d;\r\n"
        "\t[VERSION]\r\n\t\t{\r\n\t\tmajor=1;\r\n\t\tminor=0;\r\n\t\trevision=1;\r\n\t\t}\r\n"
        "\tpanel=;\r\n\tcrdefault=;\r\n\tescdefault=;\r\n\tdefaultfocus=;\r\n\t}\r\n", 7);

    at = gput(b, cap, at, "[GADGET%d]\r\n\t{\r\n", g++);
    at = common(b, cap, at, 12, 0, ART_VRTBG, 0, 0, VRT_W, VRT_H, 0, 15, 0);
    at = gput(b, cap, at, "\t}\r\n");

    at = gput(b, cap, at, "[GADGET%d]\r\n\t{\r\n", g++);
    at = common(b, cap, at, 5, 0, "TEXT", 13, 8, 114, 14, 1, 15, 0);
    at = gput(b, cap, at, "\ttext=Gamma;\r\n\tlink=;\r\n\t}\r\n");
    at = gput(b, cap, at, "[GADGET%d]\r\n\t{\r\n", g++);
    at = common(b, cap, at, 4, 0, "GAMMA", 13, 24, 120, 16, 1, 4, 0);
    at = gput(b, cap, at, "\trange=104;\r\n\tthick=20;\r\n\tknobpos=0;\r\n\tknobsize=10;\r\n\t}\r\n");

    /* where the rest went: the render rows live on the sprocket panel */
    at = gput(b, cap, at, "[GADGET%d]\r\n\t{\r\n", g++);
    at = common(b, cap, at, 5, 0, "TEXT", 13, 60, 120, 14, 1, 15, 0);
    at = gput(b, cap, at, "\ttext=Rendering:;\r\n\tlink=;\r\n\t}\r\n");
    at = gput(b, cap, at, "[GADGET%d]\r\n\t{\r\n", g++);
    at = common(b, cap, at, 5, 0, "TEXT", 13, 76, 120, 14, 1, 15, 0);
    at = gput(b, cap, at, "\ttext=the cog, top right;\r\n\tlink=;\r\n\t}\r\n");

    at = gput(b, cap, at, "[GADGET%d]\r\n\t{\r\n", g++);
    at = common(b, cap, at, 1, 0, "RESTORE", 13, 269, 120, 20, 2, 15, -56);
    at = gput(b, cap, at, "\tstatus=0;\r\n\ttext=Restore Defaults;\r\n\tquickkey=99;\r\n"
                          "\tgrayedout=0;\r\n\tstages=0;\r\n\t}\r\n");
    at = gput(b, cap, at, "[GADGET%d]\r\n\t{\r\n", g++);
    at = common(b, cap, at, 1, 0, "UNDO", 13, 304, 120, 20, 2, 15, -56);
    at = gput(b, cap, at, "\tstatus=0;\r\n\ttext=Undo Changes;\r\n\tquickkey=99;\r\n"
                          "\tgrayedout=0;\r\n\tstages=0;\r\n\t}\r\n");
    return (g == 8) ? at : -1;
}

/* ---- applying a WINDOW row ----------------------------------------------
   ON THE THREAD THAT OWNS THE WINDOW, ALWAYS. Every one of these ends in a
   window call -- `SetWindowPos`, or `dd_SetDisplayMode`, which tears the
   presentation down and rebuilds it -- and a cross-thread window call is not an
   error you see, it is a wait for a message pump that is not running. OnCommand
   runs wherever the engine's GUI pump runs; rather than rest on that being the
   window's thread (it is today, and nothing promises it stays), the click POSTS
   and the wndproc does the work. That is the contract `tagpu_shield.c` already
   uses for injected input, and it holds by construction rather than by
   measurement. */
static void apply_display(int row)
{
    if (g_ddraw.hwnd) PostMessageA(g_ddraw.hwnd, WM_TAGPU_DISPLAY, (WPARAM)row, 0);
}

static void move_to_monitor(int i)
{
    const RECT* m;
    if (i < 0 || i >= s_monCount || !g_ddraw.hwnd) return;
    m = &s_monRect[i];
    if (g_config.fullscreen)
        /* Borderless fullscreen: the window IS the monitor, so its position,
           its size AND the render target all come from the monitor -- and
           `dd_SetDisplayMode(0, 0, 0, 0)`, the fork's own "re-apply the current
           mode", does all three from `util_target_monitor`, which already reads
           the row the player just changed. Moving the window here as well only
           fights it: measured 2026-09-11, a `SetWindowPos` to the monitor rect
           followed by the re-apply left the window one pixel taller than the
           screen and back at the primary's origin, because the re-apply places
           it last. Leaving the render target alone is not an option either --
           4K -> the portrait screen then kept a 3840x2160 framebuffer inside a
           1080x1920 window. */
        dd_SetDisplayMode(0, 0, 0, 0);
    else
        real_SetWindowPos(g_ddraw.hwnd, HWND_TOP, m->left + 32, m->top + 32,
                          0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
}

/* THE SCALE IS AGAINST THE SCREEN SIZE ROW, NOT THE LIVE SURFACE. This screen
   is the SHELL's, and the shell's surface is atom-locked at 640x480 whatever
   the player's Screen Size says -- so a scale resolved against the live
   `g_ddraw.width` would be answered here for a 640x480 screen and mean
   something else entirely the moment a game started.
   `main+0x37F1B/+0x37F1F` is the mode the Screen Size slider writes
   (`0x45BBF0`, and `0x45E3AD` restores 640x480 into it), which is the number
   the player just chose one row up, and it is also the number game entry
   copies into the engine's screen dimensions -- so it is the screen HUD
   scale's ceiling has to be taken against.
   The live surface is the fallback for the case where the field has not been
   written. */
static void sel_mode(int* w, int* h)
{
    char* main_p = *(char**)TA_MAIN;
    int sw = 0, sh = 0;
    if (main_p) {
        sw = *(int*)(main_p + OFF_SELW);
        sh = *(int*)(main_p + OFF_SELH);
    }
    if (sw < 320 || sh < 240 || sw > 8192 || sh > 8192) { sw = g_ddraw.width; sh = g_ddraw.height; }
    *w = sw; *h = sh;
}

/* Can this stage be honoured on the mode the player has chosen? Auto always
   can -- it IS the ceiling -- and 100% always can, because tagpu_hud_geom
   never resolves below stock. */
static int scale_stage_ok(int stage)
{
    int sw, sh;
    if (stage <= 0 || stage >= (int)(sizeof SCALE_VAL / sizeof SCALE_VAL[0])) return 1;
    sel_mode(&sw, &sh);
    return SCALE_VAL[stage] <= tagpu_hud_ceiling_pct(sw, sh);
}

/* The windowed client, remembered across a trip to fullscreen. MEASURED
   2026-09-11: `util_toggle_fullscreen`'s borderless path leaves the window at
   the monitor's size on the way BACK -- 1024x768 -> 3840x2160 -> 3840x2160 --
   so the row would be a one-way door. The size is ours to put back, and this is
   a value we saved rather than a timing guess. */
static RECT s_winFrame;         /* the frame's own screen rect */
static int  s_winSaved;

BOOL tagpu_menu_wndproc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, LRESULT* result)
{
    (void)hwnd; (void)lparam;
    if (msg != WM_TAGPU_DISPLAY) return FALSE;
    switch ((int)wparam) {
    case VD_MODE:
        if (!!g_config.fullscreen != !!s_vstage[VD_MODE]) {
            if (s_vstage[VD_MODE])                    /* window -> fullscreen */
                s_winSaved = GetWindowRect(g_ddraw.hwnd, &s_winFrame) ? 1 : 0;
            util_toggle_fullscreen();
            /* PUT THE FRAME BACK, RECT AND ALL -- and LATER, not here.
               `g_config.window_rect` is no good for it: the wndproc re-derives
               that field from the frame on every move ("save new window
               position") and un-adjusts it by the CURRENT style, so a size
               written while the window is still borderless comes back one
               caption short -- measured 2026-09-11, three round trips walked
               the window 118 -> 155 -> 192 -> 229 down the screen, losing 37 px
               of height each time with its bottom edge pinned.

               And a `SetWindowPos` right here loses too: `dd_SetDisplayMode`
               POSTS `WM_RESTORE_STYLE` (wndproc.c) rather than restoring the
               style inline, so that handler runs after we return and re-applies
               its own geometry over ours -- which left the window stuck at the
               monitor's size. Posting puts our restore BEHIND it in the same
               queue, which is an ordering rather than a delay. */
            if (!s_vstage[VD_MODE] && s_winSaved)
                PostMessageA(g_ddraw.hwnd, WM_TAGPU_DISPLAY, (WPARAM)VD_RESTORE_FRAME, 0);
        }
        break;

    /* KNOWN GAP UNDER WINE, and this is the correct Win32 either way: leaving
       borderless fullscreen should put the frame back where it was. On the
       reference setup it does not, and the cause is outside the process --
       measured 2026-09-11, the X window still carries `_NET_WM_STATE_FULLSCREEN`
       after the return even though its caption is back (`_NET_FRAME_EXTENTS`
       reads 0,0,37,0), and a WM-fullscreen window ignores SetWindowPos. Three
       things were tried and none dropped that state: restoring through
       `g_config.window_rect` + `dd_SetDisplayMode`, a direct SetWindowPos
       inline, and `SW_RESTORE` before the move. Posting is still right (the
       fork posts `WM_RESTORE_STYLE`, so an inline move is overwritten), and the
       call is kept because it is what a native Windows build needs; the
       residue is that the window comes back the monitor's size rather than its
       own. The PICTURE is correct either way -- the viewport is centred and the
       mouse scale matches it -- so this is ergonomics, not corruption. */
    case VD_RESTORE_FRAME:
        if (s_winSaved && !g_config.fullscreen)
            real_SetWindowPos(g_ddraw.hwnd, NULL,
                              s_winFrame.left, s_winFrame.top,
                              s_winFrame.right - s_winFrame.left,
                              s_winFrame.bottom - s_winFrame.top,
                              SWP_NOZORDER | SWP_NOACTIVATE);
        break;
    case VD_MON:
        move_to_monitor(s_vstage[VD_MON]);
        break;
    case VD_UNDO_SCALE:
        if (!tagpu_hud_held()) tagpu_hud_store_pct((int)s_scaleOpen);
        break;
    /* HUD scale touches no window, and it touches no engine memory either --
       the store puts it in force as it writes it, so the next composited frame
       is already at the new scale. Writing it on the window thread keeps every
       row of this screen on one thread, which is the contract the comment
       above apply_display states. */
    case VD_SCALE:
        if (!tagpu_hud_held()) tagpu_hud_store_pct(SCALE_VAL[s_vstage[VD_SCALE]]);
        break;
    /* THE GPU ROW TOUCHES NO WINDOW AND NO VULKAN OBJECT. It records the
       request and bumps a generation counter; the RENDER thread, which is the
       only owner of the device, notices the counter on its next frame and
       rebuilds. That is an ordering rather than a hand-off: nothing here can
       reach an object the other thread is using, because nothing here reaches
       an object at all. It rides this message with the rest for the reason the
       comment above `apply_display` gives -- one screen, one thread. */
    /* The store's flag is raised AFTER the select, so the render thread's
       exchange of it orders its read of the chosen name after the choice. */
    case VD_GPU:
        /* stage 0 is Auto, stage k the cache's device k-1 */
        tagpu_vk_gpu_select(s_vstage[VD_GPU] ? s_vstage[VD_GPU] - 1 : TAGPU_VK_GPU_AUTO);
        if (!vrow_held(VD_GPU)) InterlockedExchange(&s_vkDirty, 1);
        break;
    }
    *result = 0;
    return TRUE;
}

/* AUTO PLATES AUTO; A NAMED CHOICE PLATES THE DEVICE IN USE, so the row
   can be verified rather than trusted. `tagpu_vk_gpu_active` is what the
   render thread actually bound; it is -1 while the lane is down, and only
   then does a named row show the request. So a choice that could not be
   honoured shows as the device that was. */
static int gpu_stage(void)
{
    int k = tagpu_vk_gpu_stored();
    if (k != TAGPU_VK_GPU_AUTO) {
        int a = tagpu_vk_gpu_active();
        if (a >= 0) k = a;
    }
    return (k >= 0 && k < tagpu_vk_gpu_count()) ? k + 1 : 0;
}

/* The plates are read from the fork's live settings on the way in, which is
   what the store put in force at attach or a click has put in force since. */
static void read_display_state(void)
{
    int i, k;
    HMONITOR h;

    s_vstage[VD_MODE] = g_config.fullscreen ? 1 : 0;

    s_vstage[VD_MON] = 0;
    h = g_ddraw.hwnd ? MonitorFromWindow(g_ddraw.hwnd, MONITOR_DEFAULTTONEAREST) : NULL;
    if (h) {
        MONITORINFO mi;
        mi.cbSize = sizeof mi;
        if (GetMonitorInfoA(h, &mi))
            for (i = 0; i < s_monCount; i++)
                if (s_monRect[i].left == mi.rcMonitor.left &&
                    s_monRect[i].top  == mi.rcMonitor.top) {
                    s_vstage[VD_MON] = i; s_monChosen = 1; break;
                }
    }

    /* HUD scale is read back out of what the next game entry will read -- the
       lever, else the store -- not out of anything live, because a game may not
       have started yet. OFF plates as 100%, the stock size it draws at, and an
       unrecognised percentage as Auto rather than inventing a stage. */
    {
        int pct = tagpu_hud_stored_pct();
        s_vstage[VD_SCALE] = pct < 0 ? 1 : 0;
        for (k = 1; pct > 0 && k < (int)(sizeof SCALE_VAL / sizeof SCALE_VAL[0]); k++)
            if (SCALE_VAL[k] == pct) { s_vstage[VD_SCALE] = k; break; }
    }

    s_vstage[VD_GPU] = gpu_stage();
}

/* A row that cannot bite is greyed rather than left looking live -- the same
   rule `row_greyed` applies to the render column. */
/* GREYED FROM THE MODEL, NOT FROM `g_config`. The window work is POSTED, so
   `g_config.fullscreen` still holds the old value when `push_display` runs
   immediately after a click -- greying from it would leave the plate saying
   "Window" and UI scale greyed at the same time, one click behind.
   `s_vstage[VD_MODE]` is what the player just asked for. */
/* A row a lever file holds, or every row when the store is ignored: a click
   there could not outlive the launch, so it is greyed (renderers.md 2.10b). */
static int vrow_held(int row)
{
    if (tagpu_settings_ignored()) return 1;
    return row == VD_SCALE && tagpu_hud_held();
}

static int vrow_greyed(int row)
{
    if (vrow_held(row))  return 1;
    if (row == VD_MON)   return s_monCount < 2;
    /* Greyed unless there is a choice to make AND something that would act on
       it. `tagpu_vk_armed()` is 0 under the GDI backend with no `tagpu_vk.on`
       (tagpu_vk.h), where the row retargets nothing, and a live-looking row
       that changes no pixel is exactly what this rule exists to prevent. */
    if (row == VD_GPU)   return tagpu_vk_gpu_count() < 2 || !tagpu_vk_armed();
    /* VD_SCALE IS LIVE IN BOTH MODES: HUD scale is inside the picture and
       means the same thing windowed or not (gui-renderer.md 22.2, "Row"). */
    return 0;
}

static void push_display(void* gi)
{
    int i;
    for (i = 0; i < VD_COUNT; i++)
        ((set_status_fn)VA_SETSTATUS)(gi, s_vrow[i].name, s_vstage[i]);
    for (i = 0; i < VD_COUNT; i++)
        ((set_grayed_fn)VA_SETGRAYED)(gi, s_vrow[i].name, vrow_greyed(i));
    ((set_dirty_fn)VA_SETDIRTY)(gi);
}

/* The WINDOW rows into the store. UI scale is not here: `tagpu_hud_store_pct`
   records it as it puts it in force, on the window thread. Nor is the GPU: its
   value is a name, handed over by the render thread (`tagpu_menu_present`)
   once the window thread's select has run. */
static void commit_display(int d)
{
    if (vrow_held(d)) return;
    switch (d) {
    case VD_MODE: tagpu_settings_set(TS_DISPLAY, s_vstage[VD_MODE] ? 1 : 0); break;
    case VD_MON:  tagpu_settings_set(TS_MONITOR, s_vstage[VD_MON]); break;
    default:      break;
    }
}

/* ---- Restore Default and Undo Changes ------------------------------------
   Both are STARTOPT's own buttons. The engine's branches -- RESTORE
   (`0x45E331`) and UNDO (`0x45E2FD`) -- reset the engine's options from its
   own defaults or the Options stash, which the store owns now, so neither is
   forwarded: we set the model and the store, push the engine's values, and
   end the way those branches end, `GUI_Pop` then `0x45E5E0(0)` (`vis_relist`).

   That rebuild runs `vis_build_after`, which would normally re-read the
   values in force -- and those still hold the OLD values, because Classic++
   re-reads the store on its own poll and the window rows are applied by a
   POSTED message. `s_visKeep` is how the rebuild is told the model is
   authoritative this once; it is the same bargain `slot_open(fresh = 0)`
   makes for the in-game panel's recovery. */
static int s_visKeep;
static int s_stageOpen[R_COUNT];
static int s_vstageOpen[VD_COUNT];
static int s_resourceModOpen, s_resourceOpen[TAGPU_CHOICES];

/* The actuated gadget's name, or NULL. */
static const char* vis_actuated(void* gi)
{
    char* main_p = *(char**)TA_MAIN;
    char* top;
    char* ctrls;
    int idx;

    if (!gi || !main_p) return 0;
    idx = *(int*)((char*)gi + GI_UICHANGE);
    if (idx < 0) return 0;
    top   = *(char**)(main_p + OFF_TOPGUI);
    ctrls = top ? *(char**)(top + GM_CTRLS) : 0;
    if (!ctrls || idx < 1 || idx > *(short*)(ctrls + 0xB6)) return 0;
    return ctrls + (size_t)idx * STRIDE + G_NAME;
}

/* UNDO -- back to what the screen opened with, the two rows that move the
   window included. This is the escape hatch for a Display mode or Monitor the
   player cannot see the menu on any more, so it is the one place those two ARE
   put back.

   ONLY THE WINDOW ROWS THE VISIT TOUCHED, AND TO WHAT THE STORE HELD. A plate
   shows a resolved value -- the window's monitor for a store that names
   none, the device that came up for a stored GPU that could not -- so putting
   an untouched row back from its plate would pin what the player never chose.
   The Monitor goes back as the store's own value, "none" included; UI scale as
   its exact value, off included. A row a lever holds is never put in force. */
static void vis_undo(void)
{
    int i;
    memcpy(s_stage,  s_stageOpen,  sizeof s_stage);
    memcpy(s_vstage, s_vstageOpen, sizeof s_vstage);
    /* A mod's cap changes the plate, not the saved value: Undo puts back the raw
       one, a higher radius included, and a missing key as a missing key. */
    commit_rows(-1);
    if (tagpu_profiles_mod() == s_resourceModOpen)
        for (i = 0; i < TAGPU_CHOICES; i++)
            tagpu_profiles_restore_choice(i, s_resourceOpen[i]);
    for (i = 0; i < VD_COUNT; i++) {
        if (!s_vtouched[i] || vrow_held(i)) continue;
        apply_display(i == VD_SCALE ? VD_UNDO_SCALE : i);
        if (i == VD_MON) tagpu_settings_set(TS_MONITOR, s_monOpen);
        else commit_display(i);
    }
    memset(s_vtouched, 0, sizeof s_vtouched);
    /* the engine's two, as the store held them at open, and in force before
       the rebuild seeds their sliders from memory */
    tagpu_settings_set(TS_GAMMA, s_gammaOpen);
    tagpu_settings_set(TS_RESOLUTION, s_resOpen);
    eng_push(ENG_ALL);
    s_visKeep = 1;
}

/* RESTORE -- the store's defaults (renderers.md 2.10b): Classic++ with every
   row it owns at its Classic++ value, supersampling on, the FPS counter off,
   vsync on, the map edge mirrored and UI scale off. A row a lever holds keeps the
   lever's value: Restore changes the store, and the store is not what draws
   that row.

   DISPLAY MODE AND MONITOR ARE DELIBERATELY NOT RESTORED. "Restore defaults"
   would otherwise move the player's window to another monitor, or into
   fullscreen, in one click -- and if the default lands where they cannot see
   the screen, the button that would put it back is on the screen. Undo is the
   row that moves the window, because there the player has just moved it
   themselves and is asking for it back. */
static void vis_restore(void)
{
    restore_rows(-1);
    /* UI scale back to OFF, the store's default: HUD scale is off the play
       defaults (tagpu_opt.c), so "Restore defaults" must not be what arms it.
       No stage of the row means off, so the pass is turned off here directly,
       and the row plates 100% -- stock size, which is what off draws. */
    if (!vrow_held(VD_SCALE)) {
        tagpu_hud_store_pct(-1);
        s_vstage[VD_SCALE] = 1;
    }
    /* The engine's own defaults, as its RESTORE had them (0x45E331) -- Gamma
       12 and, off the front end's screen only, dithered fog off -- except the
       screen size, which is the store's `native` rather than 640x480. */
    tagpu_settings_set(TS_GAMMA, 12);
    tagpu_settings_set(TS_RESOLUTION, 0);
    {
        char* m = *(char**)TA_MAIN;
        if (m) *(unsigned short*)(m + OFF_OPTWORD) &= (unsigned short)~OPT_DITHERFOG;
    }
    eng_push(ENG_ALL);
    s_visKeep = 1;
}

/* ---- the Monitor row rebuilds the screen ---------------------------------
   THE SCREEN SIZE LIST BELONGS TO A MONITOR. The engine builds it once per
   visit, in `0x45E5E0` (`0x45E6B0` allocates the header into GUIMEMSTRUCT+0x0C
   and hangs the table off VIDSLDR at `0x45E726`), out of whatever our
   `EnumDisplayModes` serves at that moment -- and what we serve is capped to
   the monitor (`util_target_monitor`, dd.c). So a Monitor row that changed
   the monitor and left the list alone would be offering the OTHER screen's
   sizes.

   There is no engine call for "re-enumerate in place", and there does not need
   to be: `GUI_Pop` + `0x45E5E0(0)` is the engine's own idiom for "this screen's
   contents are stale, build it again", used verbatim by both UNDO (`0x45E31E`)
   and RESTORE. Calling it from OnCommand is calling it from exactly where the
   engine does. `GUI_Pop` also writes -1 into `gi->UIChange_f` (`0x4A9673`), so
   the pump is answered and there is no `menu_accept` to do -- the same reason
   the engine's own two branches do not answer it either.

   `s_visKeep` is what keeps the model across the rebuild: `vis_build_after`
   would otherwise run `read_display_state`, which re-derives the Monitor row
   from the window -- and the window has not moved yet, because that move is
   posted. With it, the rebuilt plates show the row the player just chose. */
static void vis_relist(void* gi)
{
    s_visKeep = 1;
    ((gui_pop_fn)VA_GUI_POP)(gi);
    ((vis_build_fn)VA_VIS_BUILD)(0);
}

/* Which WINDOW row was actuated, or -1. `menu_row_of`'s twin, by name for the
   same reason. */
static int vis_row_of(void* gi)
{
    char* main_p = *(char**)TA_MAIN;
    char* top;
    char* ctrls;
    int idx, i;

    if (!gi || !main_p) return -1;
    idx = *(int*)((char*)gi + GI_UICHANGE);
    if (idx < 0) return -1;
    top   = *(char**)(main_p + OFF_TOPGUI);
    ctrls = top ? *(char**)(top + GM_CTRLS) : 0;
    if (!ctrls || idx < 1 || idx > *(short*)(ctrls + 0xB6)) return -1;
    for (i = 0; i < VD_COUNT; i++)
        if (!memcmp(ctrls + (size_t)idx * STRIDE + G_NAME, s_vrow[i].name,
                    strlen(s_vrow[i].name) + 1)) return i;
    return -1;
}

/* ---- the engine's Visuals options, owned by the store --------------------
   renderers.md 2.10b; every address in exe-reverse-engineering.md, "The
   Visuals options the store owns".

   FOUR FIELDS OF `main`:
     +0x37F08  Gamma, a signed dword 0..20; the option screens apply
               0.5 + Gamma/24 through SetGamma 0x4BA590 [DISASSEMBLED 0x45BD86]
     +0x37F06  the option WORD. Bits 2..4 (Shadow, TShadow, FShadow) follow the
               Shadows row -- one stock click set all three (0x45E1CB). Bit 1
               (Anti-alias) follows the store's `antialias`, on by default (the
               stock default) and with no row: its only readers that draw are
               the engine's own unit bakes (0x459830, 0x459C70), which bake a
               structure at 2x into a scratch filled with the key, palette 1, and
               halve it through the blend table (0x4B95A0), so a hole averaged
               with a texel beside it becomes a colour that is not the key: a red
               fringe. No Vulkan pass presents that bake. The engine's registry
               saver mirrors the pushed bit (engine/ui.md).
               Bit 5 (Shading) follows the store's `shading`, on by default and
               with no row: it sends a structure through the lit rasteriser
               0x459C70 (0x45873C, 0x45874A), and the unit pass follows the
               same bit (tagpu_native.c `lit`), so off draws every unit
               unshaded in both lanes.
     +0x37F1B / +0x37F1F  the in-game screen size, dwords at odd offsets;
               written on the front end, as every stock writer does, and by size_switch.
   The registry is only a mirror: the engine loads it (0x42F9A0) and writes it
   back on its own (0x430F00 -- game entry, Options Done, the console toggles).

   WHEN. After the FIRST registry load the store is pushed: that is startup,
   0x4913F6 inside UIPipelinesInit, whose SetGamma at 0x4914A7 then applies
   ours. The two later loads (0x4273E8 reloads WITHOUT saving; 0x47BB52 saves
   first) put back what memory held before them, so a reload never changes an
   owned value. The battleroom's screen size and a `+gamma` are written to
   memory and saved to the registry (0x4462FC, 0x4172CE) but never reach the
   store, so they last until the next launch pushes it: session-only, which
   stock is not. CANCEL restores the engine's stash through 0x45CAE0 (taken
   when Options opened); the store is pushed again after it, because a Visuals
   row commits on its click, as ours always have.

   GAME THREAD ONLY: the loader, the slider callbacks, OnCommand and 0x45CAE0
   all run on it. Installed only with the menu's screens (tagpu_menu_init),
   which are the only way to write the store's copy; under tagpu_defaults.off,
   or without them, nothing here is. */

static const unsigned char OPT_LOAD_STOLEN[6]  = { 0x81, 0xEC, 0x24, 0x01, 0x00, 0x00 }; /* sub esp,0x124 */
static const unsigned char STASHBACK_STOLEN[6] = { 0x8B, 0x0D, 0xE8, 0x1D, 0x51, 0x00 }; /* mov ecx,[0x511DE8] */

typedef void (__stdcall *setgamma_fn)(float factor);
typedef void (__fastcall *rebake_fn)(void* self);   /* thiscall: ecx = self, no stack args */
typedef void (__stdcall *slider_cb_fn)(void* gi, int arg);
/* plays a sound by name [role INFERRED]; stdcall, ret 8. The engine's UNDO and
   RESTORE branches call it with "Options" first (0x45E313, 0x45E34B). */
typedef void (__stdcall *opt_sound_fn)(const char* name, int arg);
#define VA_OPT_SOUND 0x0047F1A0u

static int  s_engArmed;                 /* the loader observer is in            */
static int  s_engLoads;                 /* registry loads seen                  */
static void* s_engRet[4];
static int   s_engRetDepth;
/* what memory held before a reload, put back after it */
static unsigned short s_snapOpt;
static int  s_snapGamma, s_snapW, s_snapH;

static char* eng_main(void) { return *(char**)TA_MAIN; }
static int eng_owned(void) { return s_engArmed; }

static int eng_in_game(const char* m) { return (*(const unsigned char*)(m + OFF_INGAME) & 4) != 0; }

static int rd32(const char* p) { int v; memcpy(&v, p, 4); return v; }
static void wr32(char* p, int v) { memcpy(p, &v, 4); }

static int eng_injected(int stored)
{
    char* p = g_config.inject_resolution;
    unsigned long w = strtoul(p, &p, 0), h = (*p ? strtoul(p + 1, &p, 0) : 0);
    return w && h && (int)w == TS_RES_W(stored) && (int)h == TS_RES_H(stored);
}

static int eng_resolve(int stored, int* w, int* h)
{
    RECT r;
    int nw, nh;
    if (!util_target_monitor(&r)) return 0;
    nw = r.right - r.left;
    nh = r.bottom - r.top;
    if (nw < 640 || nh < 480) return 0;
    /* a stored size the selected monitor cannot show falls back to its own --
       except the injected entry, which the picker offers whatever the monitor
       (dd.c) */
    if (stored && ((TS_RES_W(stored) <= nw && TS_RES_H(stored) <= nh) || eng_injected(stored))) {
        *w = TS_RES_W(stored);
        *h = TS_RES_H(stored);
    } else {
        *w = nw;
        *h = nh;
    }
    return 1;
}

/* The Shadows row's value IN FORCE: the store's, or the lever's where
   `tagpu_classicpp.cfg` names `shadows=` -- the value the row shows. */
static int eng_shadows_on(void)
{
    const TAGPU_LIGHT* L = tagpu_classicpp_light();
    int v;
    if (tagpu_classicpp_held() & TAGPU_HELD_SHADOWS) return L && L->shadows != TAGPU_SHADOWS_OFF;
    return tagpu_settings_get(TS_SHADOWS, &v) ? v != 0 : 1;
}

/* Set `pin` and clear `unpin` in the option word, and the three shadow bits
   together as the stock BSHADOWS click does (0x45E1CB). The engine re-bakes
   after a stock toggle in game (0x45E26B); a unit baked under the old bits
   would otherwise keep them. */
static void eng_write_word(char* m, unsigned short pin, unsigned short unpin, int shadows)
{
    unsigned short was = *(unsigned short*)(m + OFF_OPTWORD),
                   now = (unsigned short)((was | pin) & ~unpin);
    now = shadows ? (unsigned short)(now | OPT_SHADOWS) : (unsigned short)(now & ~OPT_SHADOWS);
    *(unsigned short*)(m + OFF_OPTWORD) = now;
    if (now != was && eng_in_game(m)) {
        void* heap = *(void**)(m + OFF_BAKEHEAP);
        if (heap) ((rebake_fn)VA_REBAKE)(heap);
    }
}

/* The Shadows row where the store does not own the engine's options -- under
   tagpu_defaults.off, or with the loader observer not in: the stock toggle's
   write and nothing else, and the engine's own saver keeps it, as stock. */
static int eng_shadows_bit(void)
{
    char* m = eng_main();
    return m ? (*(unsigned short*)(m + OFF_OPTWORD) & 4) != 0 : 1;
}

static void eng_set_shadows(int on)
{
    char* m = eng_main();
    if (m) eng_write_word(m, 0, 0, on);
}

static void eng_push(int what)
{
    char* m = eng_main();
    int v;
    if (!s_engArmed || !m || tagpu_settings_ignored()) return;

    if ((what & ENG_GAMMA) && tagpu_settings_get(TS_GAMMA, &v)) {
        wr32(m + OFF_GAMMA, v);
        ((setgamma_fn)VA_SETGAMMA)(0.5f + (float)v / 24.0f);
    }
    if (what & ENG_BITS) {
        const int shading = tagpu_settings_get(TS_SHADING, &v) ? v != 0 : 1;
        const int aa = tagpu_settings_get(TS_ANTIALIAS, &v) ? v != 0 : 1;
        eng_write_word(m, (unsigned short)((aa ? OPT_AA : 0) | (shading ? OPT_SHADING : 0)),
                       (unsigned short)((aa ? 0 : OPT_AA) | (shading ? 0 : OPT_SHADING)),
                       eng_shadows_on());
    }
    if ((what & ENG_RES) && !eng_in_game(m) && tagpu_settings_get(TS_RESOLUTION, &v)) {
        int w, h;
        if (eng_resolve(v, &w, &h)) {
            wr32(m + OFF_SELW, w);
            wr32(m + OFF_SELH, h);
        }
    }
}

/* MixingBuffers is not a Visuals value: the registry load reads it (0x42FE4F)
   and stores it through the sound object's setter 0x4CF210 with no check, so
   the store's value goes in after EVERY load, the first and the reloads alike.
   The pointer is the one that setter has just written through on this thread;
   the engine reads the field only on this thread too (the play 0x4CF570). The
   engine saves it back to the registry with its other options (0x4310AB). */
static int eng_push_mixing(char* m)
{
    char* snd;
    int v;
    if (!tagpu_settings_get(TS_MIXING, &v)) return 0;
    snd = *(char**)(m + OFF_SOUND);
    if (!snd) return 0;
    wr32(snd + SND_MIXING, v);
    return v;
}

static int __cdecl opt_load_before(void* esp)
{
    char* m = eng_main();
    if (s_engRetDepth >= 4) return 0;
    if (s_engLoads && m) {
        s_snapOpt   = *(unsigned short*)(m + OFF_OPTWORD);
        s_snapGamma = rd32(m + OFF_GAMMA);
        s_snapW     = rd32(m + OFF_SELW);
        s_snapH     = rd32(m + OFF_SELH);
    }
    s_engRet[s_engRetDepth++] = ((void**)esp)[0];
    return 1;
}

static void* __cdecl opt_load_after(unsigned int* regs)
{
    char* m = eng_main();
    (void)regs;
    if (m && s_engArmed) {
        if (!s_engLoads) {
            /* no SetGamma here: UIPipelinesInit applies +0x37F08 next */
            int v;
            char b[160];
            if (tagpu_settings_get(TS_GAMMA, &v)) wr32(m + OFF_GAMMA, v);
            eng_push(ENG_BITS | ENG_RES);
            v = eng_push_mixing(m);
            _snprintf(b, sizeof b, "menu: engine options from the store: gamma=%d optword=0x%04X screen=%dx%d "
                      "mixingbuffers=%d",
                      rd32(m + OFF_GAMMA), *(unsigned short*)(m + OFF_OPTWORD),
                      rd32(m + OFF_SELW), rd32(m + OFF_SELH), v);
            b[sizeof b - 1] = 0;
            mlog(b);
        } else {
            /* THE WHOLE WORD, not only the owned bits: memory is the value in
               force and the registry at best its last save. Not every writer
               saves -- the bit-7 hotkey at 0x4963B8 does not -- so a reload
               that took the rest of the word from the registry would undo an
               unsaved toggle, as stock's does. */
            char b[200];
            _snprintf(b, sizeof b, "menu: registry reload %d: the engine read gamma=%d optword=0x%04X "
                      "screen=%dx%d; memory's kept (gamma=%d optword=0x%04X screen=%dx%d)",
                      s_engLoads, rd32(m + OFF_GAMMA), *(unsigned short*)(m + OFF_OPTWORD),
                      rd32(m + OFF_SELW), rd32(m + OFF_SELH),
                      s_snapGamma, s_snapOpt, s_snapW, s_snapH);
            b[sizeof b - 1] = 0;
            mlog(b);
            *(unsigned short*)(m + OFF_OPTWORD) = s_snapOpt;
            wr32(m + OFF_GAMMA, s_snapGamma);
            wr32(m + OFF_SELW, s_snapW);
            wr32(m + OFF_SELH, s_snapH);
            eng_push_mixing(m);
        }
        s_engLoads++;
    }
    return s_engRetDepth > 0 ? s_engRet[--s_engRetDepth] : NULL;
}

static void* s_stashRet[4];
static int   s_stashDepth;

static int __cdecl stashback_before(void* esp)
{
    if (s_stashDepth >= 4) return 0;
    s_stashRet[s_stashDepth++] = ((void**)esp)[0];
    return 1;
}

static void* __cdecl stashback_after(unsigned int* regs)
{
    (void)regs;
    eng_push(ENG_ALL);
    return s_stashDepth > 0 ? s_stashRet[--s_stashDepth] : NULL;
}

/* ---- the two sliders into the store --------------------------------------
   A slider has no OnCommand branch: a move fires the gadget's own callback at
   +0x144 [DISASSEMBLED 0x4A42F5], which writes the field and applies it. The
   builder stores the callback per visit (GAMMA's at 0x45EA29), so it is wrapped
   per visit, and only when it is still the engine's own. */
static void __stdcall gamma_moved(void* gi, int arg)
{
    char* m;
    ((slider_cb_fn)VA_GAMMA_CB)(gi, arg);
    m = eng_main();
    if (m) tagpu_settings_set(TS_GAMMA, rd32(m + OFF_GAMMA));   /* bounded by the set */
}

static void __stdcall vidsldr_moved(void* gi, int arg)
{
    char* m;
    int w, h, nw, nh;
    ((slider_cb_fn)VA_VIDSLDR_CB)(gi, arg);
    m = eng_main();
    if (!m) return;
    w = rd32(m + OFF_SELW);
    h = rd32(m + OFF_SELH);
    /* the monitor's own mode is stored as `native`, so it follows the monitor */
    if (eng_resolve(0, &nw, &nh) && w == nw && h == nh)
        tagpu_settings_set(TS_RESOLUTION, 0);
    else if (w > 0 && h > 0 && w < 32768 && h < 32768)
        tagpu_settings_set(TS_RESOLUTION, TS_RES(w, h));
}

static void eng_wrap_sliders(void)
{
    char* m = eng_main();
    char* top = m ? *(char**)(m + OFF_TOPGUI) : 0;
    char* ctrls = top ? *(char**)(top + GM_CTRLS) : 0;
    int n, i;
    if (!s_engArmed || !ctrls) return;
    n = *(short*)(ctrls + 0xB6);
    for (i = 1; i <= n && i < 256; i++) {
        char* g = ctrls + (size_t)i * STRIDE;
        void** cb = (void**)(g + G_SLIDER_CB);
        if (!memcmp(g + G_NAME, "GAMMA", 6) && *cb == (void*)VA_GAMMA_CB)
            *cb = (void*)gamma_moved;
        else if (!memcmp(g + G_NAME, "VIDSLDR", 8) && *cb == (void*)VA_VIDSLDR_CB)
            *cb = (void*)vidsldr_moved;
    }
}

static void engopt_install(void)
{
    if (tagpu_settings_ignored()) {
        mlog("menu: engine options NOT taken over (tagpu_defaults.off: the registry's, as stock)");
        return;
    }
    int stash;
    /* armed FIRST: the observer's after-hook tests it, and the first load is
       the one that must see it */
    s_engArmed = 1;
    if (!tagpu_detour_bytes_ok(VA_OPT_LOAD, OPT_LOAD_STOLEN, sizeof OPT_LOAD_STOLEN) ||
        !tagpu_detour_observe(VA_OPT_LOAD, OPT_LOAD_STOLEN, sizeof OPT_LOAD_STOLEN,
                              opt_load_before, opt_load_after)) {
        s_engArmed = 0;
        mlog("menu: engine options NOT taken over - the registry load 0x42F9A0 is not as expected");
        return;
    }
    stash = tagpu_detour_bytes_ok(VA_OPT_STASHBACK, STASHBACK_STOLEN, sizeof STASHBACK_STOLEN) &&
            tagpu_detour_observe(VA_OPT_STASHBACK, STASHBACK_STOLEN, sizeof STASHBACK_STOLEN,
                                 stashback_before, stashback_after);
    mlog(stash ? "menu: engine options owned by the store (the registry load 0x42F9A0, the stash restore 0x45CAE0)"
               : "menu: engine options owned by the store, but NOT after CANCEL - the stash restore 0x45CAE0 is not as expected");
}

/* ---- the two observers --------------------------------------------------- */

static int s_visArmed = 0;
static void* s_visRet[8];
static int   s_visRetDepth = 0;

/* Is the screen on top one of ours? Asked by NAME, off the live ControlsAry,
   because `0x45E5E0` also builds VISUALRT and SELVMODE and neither carries our
   rows. The count is at +0xB6 and records are 1-based, exactly as the
   OnCommand index is. */
static int screen_has_row(void)
{
    char* main_p = *(char**)TA_MAIN;
    char* top    = main_p ? *(char**)(main_p + OFF_TOPGUI) : 0;
    char* ctrls  = top ? *(char**)(top + GM_CTRLS) : 0;
    int n, i;
    size_t len;
    if (!ctrls) return 0;
    n = *(short*)(ctrls + 0xB6);
    len = strlen(s_row[0].name) + 1;
    for (i = 1; i <= n && i < 256; i++)
        if (!memcmp(ctrls + (size_t)i * STRIDE + G_NAME, s_row[0].name, len))
            return 1;
    return 0;
}

typedef void (__stdcall *oncmd_fn)(void* gi);
static oncmd_fn s_visPrevOnCmd = 0;

/* Is the screen on top our VISUALRT? By its ground's name, which no stock
   screen carries. */
static int screen_is_vrt(void)
{
    char* main_p = *(char**)TA_MAIN;
    char* top    = main_p ? *(char**)(main_p + OFF_TOPGUI) : 0;
    char* ctrls  = top ? *(char**)(top + GM_CTRLS) : 0;
    int n, i;
    if (!ctrls) return 0;
    n = *(short*)(ctrls + 0xB6);
    for (i = 1; i <= n && i < 256; i++)
        if (!memcmp(ctrls + (size_t)i * STRIDE + G_NAME, ART_VRTBG, sizeof ART_VRTBG))
            return 1;
    return 0;
}

/* THE IN-GAME SCREEN'S OnCommand, chained the way the front end's is. Its
   RESTORE and UNDO are Gamma's alone -- the sprocket panel has its own -- and
   they are not forwarded while the store owns Gamma, for the reason
   tagpu_vis_oncommand gives. The
   rebuild is the engine's own idiom again: `0x45E5E0` builds VISUALRT while
   `main+0x37EBE & 1` stands, which only the screen's -1 branch clears. */
static oncmd_fn s_vrtPrevOnCmd = 0;
static int      s_vrtKeep;
static int      s_vrtGammaOpen = 12;

static void vrt_rebuild(void* gi)
{
    s_vrtKeep = 1;
    ((gui_pop_fn)VA_GUI_POP)(gi);
    ((vis_build_fn)VA_VIS_BUILD)(0);
}

static void __stdcall tagpu_vrt_oncommand(void* gi)
{
    const char* n = vis_actuated(gi);
    if (eng_owned() && n && (!memcmp(n, "RESTORE", 8) || !memcmp(n, "UNDO", 5))) {
        ((opt_sound_fn)VA_OPT_SOUND)("Options", 0);
        tagpu_settings_set(TS_GAMMA, n[0] == 'R' ? 12 : s_vrtGammaOpen);
        eng_push(ENG_GAMMA);
        vrt_rebuild(gi);
        return;
    }
    if (s_vrtPrevOnCmd) s_vrtPrevOnCmd(gi);
}

static int __cdecl vis_build_before(void* esp)
{
    if (s_visRetDepth >= 8) return 0;          /* recursion guard, not a queue */
    s_visRet[s_visRetDepth++] = ((void**)esp)[0];
    return 1;                                   /* ask for the return trampoline */
}

/* On RETURN from the dialog build: the gadgets exist, so the plates can be set.
   `read_state` reads the values in force, so the plates show what is drawn. */
static void* __cdecl vis_build_after(unsigned int* regs)
{
    (void)regs;
    eng_wrap_sliders();
    if (screen_is_vrt()) {
        char* main_p = *(char**)TA_MAIN;
        char* top    = *(char**)(main_p + OFF_TOPGUI);
        oncmd_fn cur = top ? *(oncmd_fn*)(top + GM_ONCMD) : 0;
        if (cur && cur != tagpu_vrt_oncommand) {
            s_vrtPrevOnCmd = cur;
            *(oncmd_fn*)(top + GM_ONCMD) = tagpu_vrt_oncommand;
        }
        if (s_vrtKeep) s_vrtKeep = 0;
        else if (!tagpu_settings_get(TS_GAMMA, &s_vrtGammaOpen)) s_vrtGammaOpen = 12;
    }
    if (screen_has_row()) {
        char* main_p = *(char**)TA_MAIN;
        char* top    = *(char**)(main_p + OFF_TOPGUI);
        oncmd_fn cur = top ? *(oncmd_fn*)(top + GM_ONCMD) : 0;
        /* Take the dispatch slot, remembering whose it was so the engine's own
           handler still runs for its own gadgets. The screen is rebuilt every
           time the player enters it, so this is re-taken per visit and the
           saved pointer is never a stale one from a previous screen -- the
           guard is that we never chain to OURSELVES. */
        if (cur && cur != tagpu_vis_oncommand) {
            s_visPrevOnCmd = cur;
            *(oncmd_fn*)(top + GM_ONCMD) = tagpu_vis_oncommand;
        }
        if (s_visKeep) {
            s_visKeep = 0;              /* the model is already what we want */
        } else {
            read_state();
            read_display_state();
            memcpy(s_stageOpen,  s_stage,  sizeof s_stageOpen);
            memcpy(s_vstageOpen, s_vstage, sizeof s_vstageOpen);
            s_resourceModOpen = tagpu_profiles_mod();
            for (int i = 0; i < TAGPU_CHOICES; i++) s_resourceOpen[i] = tagpu_profiles_choice(i);
            InterlockedExchange(&s_scaleOpen, tagpu_hud_stored_pct());
            memset(s_vtouched, 0, sizeof s_vtouched);
            if (!tagpu_settings_get(TS_MONITOR, &s_monOpen)) s_monOpen = -1;
            if (!tagpu_settings_get(TS_GAMMA, &s_gammaOpen)) s_gammaOpen = 12;
            if (!tagpu_settings_get(TS_RESOLUTION, &s_resOpen)) s_resOpen = 0;
        }
        push_stages(main_p + OFF_GUIINFO);
        push_display(main_p + OFF_GUIINFO);
    }
    return s_visRetDepth > 0 ? s_visRet[--s_visRetDepth] : NULL;
}

/* OUR OnCommand for the front-end screen, installed in the engine's own
   dispatch slot rather than over its handler.

   WHY THE HANDLER CANNOT SIMPLY BE OBSERVED, measured 2026-09-11. An observer
   never skips, so the engine's `0x45E100` would run after ours -- and its
   fall-through
   at `0x45E46A` is not the no-op it looks like:

       mov  eax,[esi+0x60]        ; the actuated index
       cmp  eax,-1                ; nothing actuated -> return
       je   0x45E4AB
       ...                        ; ebx + index*0x15B
       cmpb $1,(%ebx,%edx,2)      ; is the gadget id == 1, i.e. a BUTTON?
       je   0x45E499              ; YES -> GUI_Pop 0x4A9660, then call the
                                  ;        UNDERLYING screen's OnCommand

   That is how the tab buttons work. SOUND / MUSIC / INTERFACE / VISUALS and
   OK / Cancel / Restore / Undo came from STARTOPT.GUI and sit in the SAME
   gadget array as the video controls (the `0x200` merge above), so the handler
   cannot tell them apart by position: a click it does not recognise by name
   means "one of STARTOPT's own", and the answer is to pop this merged screen
   and hand the click to the plain STARTOPT underneath, which rebuilds around
   the tab that was hit. Our rows are `id=1` stage buttons in that same array
   and are therefore indistinguishable from a tab.

   So we take `GUIMEMSTRUCT+0x08`, the engine's own extension point and the
   same field RENDER.GUI owns outright, and chain: ours when the actuated
   gadget is one of our rows, the engine's for everything else, which keeps the
   tabs, the buttons and the stock controls behaving exactly as they did.

   THE -1 CALL IS FORWARDED, and must be. It arrives from exactly two places --
   `GUI_Pop 0x4A9673` and the pump's inlined pop at `0x4AA7AC` -- and BOTH free
   this GUIMEMSTRUCT within a dozen instructions of the call returning. So the
   -1 branch of `0x45E100` is not a teardown running mid-screen; it is the
   screen's own destructor arriving on time, and it is the only thing that frees
   the display-mode list hanging off `GUIMEMSTRUCT+0x0C` (`0x45E11B`: the entry
   table, the list, the block) and clears `main+0x37EBE` bit 0. Declining it
   leaks those three allocations on every visit to this tab, and leaves the bit
   alone -- which is the bit `0x45E5E0` reads to decide between VISUALS.GUI and
   VISUALRT.GUI. The -1 is not a second call for the same click: see
   `menu_accept` for what takes the screen down. */
static void __stdcall tagpu_vis_oncommand(void* gi)
{
    int d;
    if (menu_row_of(gi) >= 0) { tagpu_menu_oncommand(gi); return; }
    d = vis_row_of(gi);
    if (d >= 0) {
        int n = s_vrow[d].stages > 0 ? s_vrow[d].stages : 1;
        int guard = n;
        do { s_vstage[d] = (s_vstage[d] + 1) % n; }
        while (d == VD_SCALE && !scale_stage_ok(s_vstage[d]) && --guard > 0);
        if (d == VD_MON) s_monChosen = 1;
        commit_display(d);
        s_vtouched[d] = 1;
        apply_display(d);       /* posts; the wndproc does the window work */
        /* The Monitor row changes what the Screen Size list may contain, so it
           rebuilds the screen instead of just re-plating it. Nothing after the
           call may touch `gi`'s screen: the old GUIMEMSTRUCT is freed inside. */
        if (d == VD_MON) {
            eng_push(ENG_RES);      /* `native` is the NEW monitor's mode */
            vis_relist(gi);
            return;
        }
        push_display(gi);
        menu_accept(gi);
        return;
    }
    {
        /* UNDO AND RESTORE ARE OURS AND NOT FORWARDED while the store owns
           the engine's options: every value the engine's two branches reset
           (0x45E2FD, 0x45E331) is the store's, so forwarding would put the
           engine's copies -- the stash, 640x480 -- back over it. The screen is
           rebuilt the way both branches end. Where the store does not own
           them, the engine's branch is what resets them, and its rebuild
           keeps our model (`s_visKeep`). */
        const char* n = vis_actuated(gi);
        int undo = n && !memcmp(n, "UNDO", 5), restore = n && !memcmp(n, "RESTORE", 8);
        if (undo || restore) {
            if (undo) vis_undo(); else vis_restore();
            if (eng_owned()) {
                ((opt_sound_fn)VA_OPT_SOUND)("Options", 0);
                vis_relist(gi);
                return;
            }
        }
    }
    if (s_visPrevOnCmd) s_visPrevOnCmd(gi);
}

/* ---- the redirect: GUI_Load reads our screens out of GUI_DIR ------------
   `0x4AA99A` is GUI_Load's `strncpy(path, gi+0x9B6, 0x100)`, the read that
   names the .GUI file; the name is appended to that local copy next. The one
   other read, in the stage drawer `0x4A81E0` that GUI_Load calls at
   `0x4AACC4`, prefixes a gadget's own file name (`0x4A8FA0`), and no gadget
   of ours names one -- so that read stays the mod's folder, correctly.
   At `0x4AA99F`, just after it returns, `[esp]` is still the copy's address
   and `[esp+0x240]` the caller's `name` (entry esp - 0x22C after the prologue,
   name at entry+8, the three strncpy arguments not yet popped). For our names
   only, the copy is rewritten to GUI_DIR -- the engine's own prefix string is
   never written, so every other file it names, and the mod's gui folder, stay
   the engine's. Game thread only: GUI_Load has no other caller.
   A name is redirected only where its file is in the archive and its
   handlers are armed -- a missing file faults GUI_Load (`0x4AAC43`) and a
   Visuals screen without its handlers routes Restore and Undo to nothing.
   So the observer lands only after the archive was written, and `s_redirVis`
   is raised only once the dialog-build observer is in. Both are set in
   `tagpu_menu_init`, at DLL_PROCESS_ATTACH on the thread that becomes the
   game thread, before it can reach any GUI_Load. */
#define VA_GUI_PATHCOPY 0x004AA99Fu
static const unsigned char PATHCOPY_STOLEN[7] =
    { 0x8B, 0x94, 0x24, 0x40, 0x02, 0x00, 0x00 };   /* mov edx,[esp+0x240]    */
static int s_redirected;
static int s_redirVis;

static int __cdecl gui_redirect(void* esp)
{
    char* path = ((char**)esp)[0];
    const char* name = *(const char**)((char*)esp + 0x240);
    /* the site's own stack shape, re-checked: `path` is the buffer GUI_Load
       lea'd at `0x4AA994` (`esp+0x30` after one push, so `esp+0x38` here, and
       `0x4AA9B0` addresses it as `esp+0x2C` after the `add esp,0xC`) --
       anything else means this is not that call */
    if (path != (char*)esp + 0x38 || !name) return 0;
    if (!lstrcmpiA(name, SCREEN) || tagpu_replays_redirects(name) ||
        (s_redirVis && (!lstrcmpiA(name, "VISUALS.GUI") || !lstrcmpiA(name, "VISUALRT.GUI"))))
        lstrcpynA(path, GUI_DIR "\\", 0x100);
    return 0;
}

static int gui_redirect_install(void)
{
    if (s_redirected) return 1;
    s_redirected =
        tagpu_detour_bytes_ok(VA_GUI_PATHCOPY, PATHCOPY_STOLEN, sizeof PATHCOPY_STOLEN) &&
        tagpu_detour_observe(VA_GUI_PATHCOPY, PATHCOPY_STOLEN, sizeof PATHCOPY_STOLEN,
                             gui_redirect, NULL);
    return s_redirected;
}

static void vis_install(void)
{
    s_visArmed =
        tagpu_detour_bytes_ok(VA_VIS_BUILD, VIS_BUILD_STOLEN, sizeof VIS_BUILD_STOLEN) &&
        tagpu_detour_observe(VA_VIS_BUILD, VIS_BUILD_STOLEN, sizeof VIS_BUILD_STOLEN,
                             vis_build_before, vis_build_after);
}

void tagpu_menu_init(void)
{
    static char gui[GAD_MAX * 450];     /* about 400 bytes a gadget */
    static char vgui[49152];
    /* a screen's GAF is named after it (`0x4A8537`): anims\\VISUALS.GAF */
    static unsigned char vgaf[64 + 0x28 + 8 + 0x18 + VP_W * VP_H];
    static char rtgui[4096];
    static unsigned char rtgaf[64 + 0x28 + 8 + 0x18 + VRT_W * VRT_H];
    static const GafEnt RTENTS[1] = { { ART_VRTBG, VRT_W, VRT_H, draw_vrtbg } };
    static const GafEnt VENTS[1] = { { ART_VISBG, VP_W,    VP_H,    draw_visbg       } };
    TAGPU_UFO_FILE f[10];             /* ours, five at most, and the Replays screen's five */
    char b[300];
    int len, vlen, rtlen, wrote, armed, visOk, redirected, nf, nrep;
    unsigned vglen, rtglen;
    const char* fault;

    read_tokens();
    /* Impure's own UI art, inflated once for the life of the process, before any
       screen of ours is built or drawn (tagpu_art.h) */
    tagpu_art_init();
    enum_monitors();        /* the Monitor row's captions go into the file */
    /* The GPU row's captions likewise, out of the cache the LAST launch's
       enumeration worker wrote -- this runs under the loader lock and a Vulkan
       instance may not be created here (tagpu_vk.h). */
    tagpu_vk_names_init();
    build_gpu_text();
    s_row[R_GPU].text   = s_gpuText;
    s_row[R_GPU].stages = s_vrow[VD_GPU].stages;

    /* The archive is written UNCONDITIONALLY every launch, arm file or not:
       staleness after a DLL upgrade is the one failure here that would be
       genuinely confusing, and it costs a few ms. */
    fault = panel_layout(0);
    if (fault) { mlog("menu: NOT armed - the panel's table:"); mlog(fault); return; }
    len = build_gui(gui, sizeof gui);
    if (len < 0) { mlog("menu: NOT armed - the generated .GUI does not fit"); return; }
    vglen = build_gaf(vgaf, sizeof vgaf, VENTS, 1);
    if (!vglen) { mlog("menu: NOT armed - the front-end ground does not fit"); return; }
    /* The front-end screen is a THIRD entry in the same archive. It is written
       whether or not the observers arm: a half-written archive after a DLL
       upgrade is the confusing failure, exactly as for render.gui above. */
    vlen = build_visuals_gui(vgui, sizeof vgui, s_nrows);
    if (vlen < 0) { mlog("menu: NOT armed - the generated VISUALS.GUI does not fit"); return; }
    rtlen = build_visualrt_gui(rtgui, sizeof rtgui);
    if (rtlen < 0) { mlog("menu: NOT armed - the generated VISUALRT.GUI does not fit"); return; }
    rtglen = build_gaf(rtgaf, sizeof rtgaf, RTENTS, 1);
    if (!rtglen) { mlog("menu: NOT armed - the in-game Visuals ground does not fit"); return; }
    f[0].path = GUI_DIR "/render.gui";
    f[0].data = gui;
    f[0].size = (unsigned)len;
    f[1].path = VIS_FILE;
    f[1].data = vgui;
    f[1].size = (unsigned)vlen;
    f[2].path = VIS_GAF;
    f[2].data = vgaf;
    f[2].size = vglen;
    f[3].path = VRT_FILE;
    f[3].data = rtgui;
    f[3].size = (unsigned)rtlen;
    f[4].path = VRT_GAF;
    f[4].data = rtgaf;
    f[4].size = rtglen;
    /* THE TWO VISUALS SCREENS LOAD ONLY WITH THEIR HANDLERS. They drop the
       stock toggles and route Restore/Undo to us, so without the dialog-build
       observer (tagpu_menu.off, or an exe whose bytes differ) the engine must
       keep finding its own files: `gui_redirect` sends it to ours only once
       that observer is in. And nothing of ours loads without the redirect,
       nor the redirect without the archive -- GUI_Load does not return NULL
       for a file it cannot find, it faults (`0x4AAC43`, a null write,
       MEASURED on TA:ESC before the redirect existed). */
    visOk = !exists(OFF_FILE) &&
            tagpu_detour_bytes_ok(VA_DRAWSCREEN, DRAW_STOLEN, sizeof DRAW_STOLEN) &&
            tagpu_detour_bytes_ok(VA_VIS_BUILD, VIS_BUILD_STOLEN, sizeof VIS_BUILD_STOLEN);
    /* The Replays screen and its grounds ride the same archive and the same redirect
       (tagpu_replays.h); its hooks go in only once both are. */
    nf = visOk ? 5 : 1;
    nrep = exists(OFF_FILE) ? 0 : tagpu_replays_files(f + nf, (int)(sizeof f / sizeof f[0]) - nf);
    wrote = tagpu_ufo_write(UFO_FILE, f, nf + nrep);
    tagpu_replays_files_free();
    redirected = wrote && !exists(OFF_FILE) && gui_redirect_install();
    tagpu_replays_install(redirected && nrep > 0);

    armed = redirected &&
            tagpu_detour_bytes_ok(VA_DRAWSCREEN, DRAW_STOLEN, sizeof DRAW_STOLEN) &&
            tagpu_detour_observe(VA_DRAWSCREEN, DRAW_STOLEN, sizeof DRAW_STOLEN,
                                 before_update, NULL);
    s_installed = armed;

    if (armed) {
        build_trigger();
        s_drawTrigger =
            tagpu_detour_bytes_ok(VA_POSTGUI, POST_STOLEN, sizeof POST_STOLEN) &&
            tagpu_detour_observe(VA_POSTGUI, POST_STOLEN, sizeof POST_STOLEN,
                                 before_postgui, NULL);
        vis_install();
        s_redirVis = visOk && s_visArmed;
        /* the store owns the engine's options only where the screens that
           write it are in; the first registry load is still ahead */
        if (s_visArmed) engopt_install();
    }

    _snprintf(b, sizeof b,
              "menu: %s " UFO_STAMP " ufo=%d redirect=%d (" GUI_DIR "\\ at 0x4AA99F) rows=%d gui=%d gadgets=%d vis=%d vgaf=%u trigger=%d bytes "
              "(RENDER.GUI over DrawGameScreen 0x468CF0, open with " OPEN_FILE "; "
              "VISUALS.GUI over the dialog build 0x45E5E0, OnCommand chained at GUIMEMSTRUCT+8, front end=%d)",
              armed ? "ARMED" : "NOT armed", wrote, redirected, s_nrows, len, s_ngad, vlen, vglen,
              s_drawTrigger, s_visArmed);
    b[sizeof b - 1] = 0;
    mlog(b);
}
