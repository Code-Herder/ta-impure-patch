#ifndef TAGPU_MENU_H
#define TAGPU_MENU_H
/* tagpu_menu — the render-options screen (Phase F, G18). Design: renderers.md
   §2.10 "How it is assembled"; the engine facts: exe-reverse-engineering.md
   "The screen lifecycle" and "Setting a gadget's state".

   THE SHAPE IN ONE LINE. `RENDER.GUI` is a real TA `.GUI` screen in a `.ufo`
   the DLL writes itself, pushed by copying Cavedog's own idiom at `0x495207`,
   its rows on four tabs, every one live and no Apply, non-modal, never pausing. The engine does
   the hit-testing, the dispatch, the plate art, the fonts and the save-under;
   we supply the gadgets' state, the panel's plates, one 28x28 trigger and
   one small archive.

   ARMING. The archive is written at `DLL_PROCESS_ATTACH` unconditionally, with
   a version stamp, so it can never be stale after a DLL upgrade. The screen
   itself is armed unless `tagpu_menu.off` exists; `tagpu_menu.on` may carry
   tokens (`rows=N` to build fewer rows, for bisecting). A `.ufo` the engine
   will not read is SILENT on screen and loud in `tagpu.log`: a rendering menu
   failing to appear must never cost a game. */

/* The engine calls this: __stdcall void(GUIInfo*), parked at GUIMEMSTRUCT+0x08.
   The actuated index arrives in gi->UIChange_f (main+0x579), not as an
   argument, and -1 is the pop path. */
void __stdcall tagpu_menu_oncommand(void* gi);

/* DLL_PROCESS_ATTACH: write the archive, install the observer. */
void tagpu_menu_init(void);

/* Game thread: refresh resource plates after a menu-time profile reload. */
void tagpu_menu_resource_refresh(void);

/* Is this GAME-space point one the render-options UI owns -- the sprocket, or
   the panel while it is open? The zoom asks, because a click inside the world
   viewport is UNZOOMED on its way to the engine (tagpu_zoom.h) and our panel
   hangs over the world: at any zoom != 1 every row click would be bent to a
   different point before the engine hit-tested it, and no row would work.
   The zoom cannot see GUI screens, so the screen has to say. */
int  tagpu_menu_owns_point(int gx, int gy);

/* The sprocket's hit-test, in GAME-space coordinates. Returns 1 when the
   trigger consumed the click, in which case the caller must not pass it on.
   Called from BOTH of the shield's input paths (tagpu_shield.c): the injected
   one sees only injected clicks and the real one only real ones, so a
   hit-test on either alone works for exactly half its users. */
int  tagpu_menu_click(int gx, int gy, int down);

/* 1 while the post-GUI observer is installed: the share tick draws, and an asked give runs, only
   from it (tagpu_sharetick_draw). */
int  tagpu_menu_postgui_armed(void);

/* The sprocket this frame left to the wiki's layer to draw, game thread: 0 the engine drew its
   own, 1 the wiki's layer draws it up, 2 down (held, or the panel open). Set by the post-GUI
   observer inside DrawGameScreen and read by the same frame's wiki fill, after the draw
   (tagpu_wiki.c), which carries it to the render thread in TAGPU_PK_WIKI.config. */
int  tagpu_menu_bar_cog(void);

/* The replay HUD's two questions about the engine's screens (tagpu_hudinput.c), game thread:
   modal -- a menu covers the world, as the engine's own test has it, or Leave's question is
   open; leave_ready -- the observer that opens Leave's question runs (the menu armed). */
int  tagpu_menu_modal(void);
int  tagpu_menu_leave_ready(void);
/* The in-game wiki's two engine facts (tagpu_wiki.c), game thread. single_player: the level in
   play is not a network game (main+0x2A44 bit 0 clear), which stays so for the rest of the level.
   pause_hold: single player's pause bit (main+0x38A51 bit 0) set (`on`) or cleared, its value
   before in `*was`; 0, writing nothing, when there is no main block or the level is a network
   game -- it tests single_player itself, so no caller can write the bit in one. Only the wiki
   calls it. */
int  tagpu_menu_single_player(void);
int  tagpu_menu_pause_hold(int on, int* was);
/* The player's sound settings as the engine's sound entries test them, for the in-game wiki's own
   mixer (tagpu_wikisound.c), game thread: fxvol (main+0x37F0C, the Options slider's 0..), Sound
   Mode (main+0x37F19 & 7: 0 off), speechfx (main+0x37F19 bit 0x40: unit replies on), unitchat
   (main+0x37F17, 0..10), NoDirectSound (0x51E690) and UseWindowsSound (0x51E694). 0 when there is
   no main block. */
typedef struct {
    int fxvol, mode, speech, unitchat, no_dsound, win_sound;
} TAGPU_SOUNDSET;
int  tagpu_menu_sound(TAGPU_SOUNDSET* out);
/* The Config panel, while it is open: 1 with its box on the screen the composite draws, in the
   frame's pixels, inclusive -- where panel_rect has the engine draw it, moved by the world
   region's shift as the composite moves it. 0 while it is closed. Game thread: the UI mirror
   takes it at each flip (tagpu_gui_hook.c), so the box travels with the frame that drew it. */
int  tagpu_menu_panel_box(int* l, int* t, int* r, int* b);

/* tagpu_reclaim's teardown wrap, on entry to 0x491B60, on the game thread: the screen slot lets
   its screen go without a pop, so the engine's own pops after the teardown find the stack and
   main+0x37EA0 as stock has them (tagpu_menu.c). */
void tagpu_menu_level_end(void);

/* A game frame that is not drawn (tagpu_nodraw.c, NO DRAW), where DrawGameScreen would have been
   entered: the per-frame tick its observer runs there, first, as the drawn frame runs it before
   the draw's commands -- so the Config panel opens and closes, and the replay HUD's Leave asks its
   question, on undrawn frames too. Game thread; only where the observer went in. */
void tagpu_menu_nodraw_frame(void);

/* The render thread's frame. Does the DEFERRED WRITE: a row click records its
   value in the settings store on the game thread (tagpu_settings.h) and the
   store's file is written here, off it. TA is lockstep and a synchronous write
   inside `OnCommand` is an unbounded stall — a slow disk, a scanner touching a
   just-written file, a network drive — which can drop a player from a session
   whatever the content was. Deferring also coalesces rapid clicks into one
   write. */
void tagpu_menu_present(void);

/* Three of the WINDOW column's rows -- Display mode, Monitor, UI scale --
   change the window the picture is presented in, not what is drawn into it,
   so each one ends in a window call; the GPU row rides the same message and
   touches no window (tagpu_menu.c, VD_GPU). A cross-thread window call is a
   wait on a message pump rather than a visible error, so a click POSTS this
   and the wndproc does the work: the thread that owns the window is the
   thread that changes it, by construction. Same contract as tagpu_shield.c's
   injected input, which is where the WM_TAGPU_* block comes from. */
#define WM_TAGPU_DISPLAY (WM_APP + 143)   /* wParam = the row index           */
BOOL tagpu_menu_wndproc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, LRESULT* result);

/* The monitor the Monitor row has selected, as a desktop rect. FALSE means
   nobody has chosen one yet -- the screen has never been opened -- and the
   caller falls back to `util_default_monitor` (`util_target_monitor`).

   The resolution list is built from this rather than from where the window
   actually is, because the two disagree for exactly as long as it matters: the
   window move behind the Monitor row is POSTED, so when the row rebuilds the
   list the window has not moved yet. Following the model is an ordering, not a
   delay -- the list is right on the first frame it is drawn, and stays right
   when the move lands. */
BOOL tagpu_menu_monitor(RECT* out);

#endif
