#include <windows.h>
#include "ddraw.h"
#include <stdio.h>
#include "dllmain.h"
#include "directinput.h"
#include "IDirectDraw.h"
#include "dd.h"
#include "ddclipper.h"
#include "debug.h"
#include "config.h"
#include "hook.h"
#include "indeo.h"
#include "tagpu_wiki.h"
#include "tagpu_modsui.h"
#include "tagpu_perpetual.h"
#include "tagpu_takeover.h"
#include "tagpu_patches.h"
#include "tagpu_limits.h"
#include "tagpu_tracer.h"
#include "tagpu_suppress.h"
#include "tagpu_owndraw.h"
#include "tagpu_fxown.h"
#include "tagpu_featown.h"
#include "tagpu_terrown.h"
#include "tagpu_fogwide.h"
#include "tagpu_gui.h"
#include "tagpu_markown.h"
#include "tagpu_settings.h"
#include "tagpu_profiles.h"
#include "tagpu_modinst.h"
#include "tagpu_modmem.h"
#include "tagpu_modload.h"
#include "tagpu_zoom.h"
#include "tagpu_vpwide.h"
#include "tagpu_resource.h"
#include "tagpu_place.h"
#include "tagpu_worldq.h"
#include "tagpu_route.h"
#include "tagpu_sweep.h"
#include "tagpu_board.h"
#include "tagpu_factoryq.h"
#include "tagpu_formation.h"
#include "tagpu_datakeys.h"
#include "tagpu_reclaim.h"
#include "tagpu_recorder.h"
#include "tagpu_replay.h"
#include "tagpu_puppet.h"
#include "tagpu_allysight.h"
#include "tagpu_allypanel.h"
#include "tagpu_seatcontact.h"
#include "tagpu_impai.h"
#include "tagpu_income.h"
#include "tagpu_guard.h"
#include "tagpu_scatter.h"
#include "tagpu_pathfind.h"
#include "tagpu_skirmish.h"
#include "tagpu_cobtrace.h"
#include "tagpu_opt.h"
#include "tagpu_menu.h"
#include "tagpu_packet.h"
#include "tagpu_packet_pub.h"
#include "tagpu_hud.h"
#include "utils.h"
#include "versionhelpers.h"
#include "delay_imports.h"
#include "keyboard.h"
#include "tagpu_log.h"
#include "tagpu_addr.h"
#include "tagpu_simreg.h"
#include "tagpu_regstore.h"
#include "tagpu_restore_guard.h"


/* export for cncnet cnc games */
BOOL GameHandlesClose;

/* export for some warcraft II tools */
PVOID FakePrimarySurface;


HMODULE g_ddraw_module;
static BOOL g_screensaver_disabled;
/* Attach returned at once for cnc-ddraw's config tool; detach returns at once exactly
   then, since its steps close what the rest of attach opened. */
static BOOL g_config_tool_only;

BOOL WINAPI DllMain(HANDLE hDll, DWORD dwReason, LPVOID lpReserved)
{
    switch (dwReason)
    {
    case DLL_PROCESS_ATTACH:
    {
        g_ddraw_module = hDll;

        /* tagpu: the top of the address space, the upper end of every pointer range filter
           (tagpu_addr.h) -- before anything of ours that could read a pointer. */
        tagpu_addr_init();

        delay_imports_init();

        /* tagpu: whether this is a tacli test launch (tagpu_regstore.h),
           decided before the config tool's return below: an inherited
           cnc_ddraw_config_init must not run a test launch against the real registry. */
        int test_launch = tagpu_regstore_decide();

        /* cnc-ddraw's config tool loads the DLL to edit a ddraw.ini this DLL
           does not read: it gets nothing, and nothing of ours runs. */
        if (!test_launch && GetEnvironmentVariable("cnc_ddraw_config_init", NULL, 0))
        {
            g_config_tool_only = TRUE;
            return TRUE;
        }

        /* tagpu: a relaunch after a restorer crash waits for the crashed process
           to end (tagpu_restore_guard.h) -- before the log, which that process may
           still hold, rotates. */
        tagpu_rguard_attach();

        /* tagpu: the log sink (tagpu_log.h) before anything that logs -- cfg_load does.
           After the config tool's return above, so opening the tool never rotates the
           player's logs. */
        tagpu_log_init();

        /* tagpu: the in-game wiki's cursor lock (tagpu_wiki.h), which fake_GetCursorPos takes
           once a DirectDraw object exists -- long after this. */
        tagpu_wiki_init();
        tagpu_modsui_init();
        tagpu_perpetual_init();

        /* tagpu: in a tacli test launch, TotalA.exe's registry is a file (tagpu_regstore.h).
           Before anything else of ours, and long before TotalA.exe's entry point: the
           import tables are patched here, while no game code has run. */
        tagpu_regstore_init();

        /* tagpu: TADR's DLLs run none of their own code (tagpu_takeover.h). Every module the
           exe's imports pull in is mapped and bound by now and none of their DllMains has
           been called, so a TADR build's entry point can be made inert before the loader
           reaches it; then the exe's DirectPlay imports are pointed at Windows' own, so a
           recorder that no longer initialises is never called either. Both before the first
           DirectDraw call, where tagpu_takeover_verify_image compares what is left with the
           exe file on disk. */
        tagpu_takeover_tadr_init();
        tagpu_takeover_dplay_init();

#ifdef _DEBUG 
        dbg_init();
        g_dbg_exception_filter = real_SetUnhandledExceptionFilter((LPTOP_LEVEL_EXCEPTION_FILTER)dbg_exception_handler);
#endif

        cfg_load();

        /* tagpu: what the last run's mod install left, settled before anything looks in mods\ (tagpu_modinst.h). */
        tagpu_modinst_sweep_at_start();
        tagpu_modmem_sweep();

        /* tagpu: a mod chosen by mod= (tagpu_modload.h): its image in place before Impure's first patch */
        tagpu_modload_begin();

        /* tagpu: apply our engine byte-patches to the loaded exe before TA runs
           (e.g. skip the DirectX startup warning). Exe on disk stays pristine. */
        tagpu_apply_patches();

        /* tagpu: the raised engine limits, the simulation fixes (tagpu_limits.h) and
           the extra weapons (tagpu_weapons.h) -- all sites or none, before the exe's
           own startup code. After tagpu_apply_patches, which puts the fixes' sites
           and the extra weapons' in the table. A failure is reported, and the
           process ended, at the first DirectDraw call, outside the loader lock. */
        tagpu_limits_install();

        /* tagpu: the play defaults (tagpu_opt.h): the passes below that say
           "no-op unless <file> exists" ask tagpu_opt now, and an absent file
           means the table's default. One log line says which apply. */
        tagpu_opt_init();

        /* tagpu: the frame packet exchange's slots and cell (tagpu_packet.h)
           -- before either thread exists, never lazily: the four slots are
           reserved and the exchange put into its initial permutation here.
           No engine patch; `tagpu_packet.off` leaves it disarmed. */
        tagpu_packet_init();

        /* tagpu: install the render-suppressor. No-op unless "tagpu_suppress.on"
           exists next to the exe; byte-match guarded. Runs BEFORE the tracer so that
           when it is armed it owns DrawUnit 0x45AC20 and the tracer skips that hook
           (they must not double-detour the same bytes). */
        tagpu_suppress_init();

        /* tagpu: install the unit-draw tracer. No-op unless "tagpu_tracer.on"
           exists next to the exe; all detours are byte-match guarded. */
        tagpu_tracer_init();

        /* tagpu: on a Vulkan launch the engine draws no unit -- DrawUnit's call
           of the composite at 0x45AE73 is removed, byte-match guarded; after
           cfg_load, whose tagpu_gdi.on decides the backend. Disjoint from the
           suppress/tracer detours on DrawUnit's entry 0x45AC20. */
        tagpu_owndraw_init();

        /* tagpu: on a Vulkan launch the engine draws no effect -- the two
           effects-pass call sites in DrawGameScreen redirected and five draw
           leaves (0x46BAE0/0x4B8EC0/0x4211D0/0x4B7F90/0x471F90) detoured, all
           disjoint from the detours above; byte-match guarded. */
        tagpu_fxown_init();

        /* tagpu: on a Vulkan launch the engine draws no feature -- one leaf,
           0x46A610, disjoint from every other detour; byte-match guarded. */
        tagpu_featown_init();

        /* tagpu: own the engine's terrain draw and, with it, the fog overlay.
           No-op unless "tagpu_terrown.on" exists; byte-match guarded,
           all-or-nothing; 0x483FA0 and 0x4848E0, disjoint from every other
           detour. Unlike the others its skip path is not empty — it fills the
           viewport with the composite's key and replicates the fog grid's
           lazy rebuild. */
        tagpu_terrown_init();

        /* tagpu: on a Vulkan launch the engine holds no map tile: LoadTNTFile
           0x429660 replaced, byte-match guarded, only when the terrain window
           bound 0x484057 that tagpu_apply_patches installs is in. */
        tagpu_terrown_tiles_init();

        /* fogwide: the fog of war's source bits for the whole map
           (tagpu_fogwide.h). No engine patch of its own: it is ticked on the
           game thread, at terrown's fog-overlay call site when that is ours
           and otherwise, on the Vulkan renderer, in the packet publisher's
           `after`; the tick does nothing until this has run. There is no
           switch: a frame without the source hides every unit the watched
           player does not own (tagpu_native.c), so fog has no off. */
        tagpu_fogwide_init();

        /* tagpu: own the engine's world-space UI markers — health bars
           re-drawn natively, order markers / group digits / build cursor
           captured out of the engine's frame and replayed through the zoom.
           No-op unless "tagpu_markown.on" exists; byte-matched, all-or-nothing;
           four call-site redirects plus 0x46A430, disjoint from every detour
           above (the redirects CALL 0x471F90 and 0x4BF8C0, so whatever fxown
           installed on them still runs). */
        tagpu_markown_init();

        /* Nothing suppresses the engine's cursor BLIT: the engine draws its
           own cursor, into its own surface, which is where the reference frame
           wants it. */

        /* tagpu: the flip observer AND the UI renderer's leaves (Phase E,
           tagpu_gui.h). TWO INSTALLS: the observer of the flip 0x4C63A0 goes
           in whenever the engine's bytes match there, with NO trigger, because
           it hosts the on-demand trigger family and therefore every `tacli`
           verb and the key/click injection (a no-draw test's undrawn frames
           reach the family through tagpu_gui_nodraw_frame instead). "tagpu_gui.on"
           gates the 17 LEAVES, the arena and the census, and those are still
           byte-matched all-or-nothing. Every detour calls the original, so the
           engine draws exactly as before — we only watch. The leaves it
           watches are the GAF blits, the glyph blitter, the line drawers, the
           surface copy and the flip, and ONE of them collides with a detour
           above on purpose: leaf #1 is 0x4B7F90, which tagpu_fxown.c also
           takes, and the two are CHAINED -- tagpu_detour.c names that exact
           pair as the case the chain mechanism exists for. */
        tagpu_gui_init();

        /* zoom: the minimap's view rectangle, computed from the 1x view and so a
           lie at any other (tagpu_zoom.h). Inert at zoom 1. */
        tagpu_zoom_init();

        /* vpwide: two jobs on one redirect (tagpu_vpwide.h). It always carries
           the zoom's mouse->world repair at 0x498DA0 — which the zoom cannot go
           live without, so tagpu_zoom_read_lever() pins to 1.0 when it is
           absent — and with "tagpu_vpwide.on" it ALSO widens the engine's own
           addressable viewport rect to close the display-only ring at zoom < 1,
           redirecting the two readers that must not see it wide (the
           offscreen's clip, and the screen->world origin). Always captures
           resource input, with pristine conversion when neither arm enables
           repair; byte-matched; the widening half
           is all-or-nothing and the rect is only written while a zoomed-out
           view is live. MUST run after tagpu_zoom_init(). */
        tagpu_vpwide_init();

        /* tagpu: TADR section C's data keys (tagpu_datakeys.h). Always on,
           each site byte-matched; a mismatch skips that site and those
           resting on it, and logs.
           The unit keys: observers at the unit-data load 0x42D2E0, the FBI
           loader's entry 0x42BF40 and its read site 0x42BF97, and the COB
           checksum 0x4B6BA0. The fail-closed table has already installed them
           (tagpu_patches.c, fix_veterancy: the reader carries the veterancy
           keys), so the call here answers what that one did, and the
           extra-weapons module's own observers on 0x42D2E0 and 0x42BF40 are
           chained onto them there (fix_extra_weapons, right after); the
           extra-weapons loader site is 0x42CEF2. They read and write nothing
           into the engine.
           nomapweaponalert: the damage function's send 0x499E37 and the
           local apply 0x489C89, the calls at 0x489DA2 (0x406F80, which the
           extra-weapons module hooks at its entry, so the call reaches it
           either way), 0x4071D8 and 0x489D8E, the blink read at 0x466EB9, the
           unit saver's store 0x48797B and the restore's 0x4872CC, and an
           observer on the weapon loader's closing call 0x49E010. The
           targeting keys' engine sites are in tagpu_patches.c. */
        tagpu_datakeys_init();

        /* tagpu: the puppet host's gates (tagpu_puppet.c): twenty-one engine functions -- the
           damage apply, Send_UnitDeath, COB's SET, ATTACH and DROP, the two replies, the meteor
           shower, typed commands, the debug keys, the resource transfer, the save, the feature
           tick and the six feature functions, the skirmish elimination and the state setter
           0x48B090 -- each refused on a level that plays a recording, and inert on every other.
           Byte-matched, disjoint from every detour above. MUST run before tagpu_rec_init(): the
           recorder's observers on the two replies, on the seven feature entries and on the state
           setter chain onto these gates, and see only the calls a gate lets through. A recording
           plays only when all twenty-one are in. Then three observers counting COB's engine
           writes while a recording plays (the state setter, chained onto its gate, 0x47DAC0,
           0x48AAC0), installed whole or not at all. */
        tagpu_puppet_init();

        /* tagpu: allied sight (tagpu_allysight.h): allies share their sight, their death vision,
           their explored map and their radar and sonar contacts, their jammers spare each other
           and their cloaked and submerged units stay visible, and the sight counters never wrap.
           Prologue detours on the stamp 0x482270, the removal 0x481D50, the explored map's stamp
           0x481930, the sight rebuild 0x4816A0 and the players init 0x464990, three call stubs
           in the stamp's body and redirects of the calls 0x49555F and 0x486845; then the radar
           pass's four sites with the minimap's dot test, and UnitInPlayerLOS's owner test, each
           set byte-matched and all-or-nothing, disjoint from every detour above. */
        tagpu_allysight_init();

        /* tagpu: the unit panel shows an ally's unit as the player's own (tagpu_allypanel.h):
           the panel 0x46A860's five owner tests 0x46AC85, 0x46B013, 0x46B10E, 0x46B457 and
           0x46B611 also pass for an owner tagpu_allysight_shares names, byte-matched and all or
           none, disjoint from every site above; a remote ally's resource numbers stay hidden. */
        tagpu_allypanel_init();

        /* tagpu: every seat targets with its own and its allies' contacts (tagpu_seatcontact.h):
           the acquisition 0x40AA40's two calls 0x40AD3E and 0x40B2E9 redirected, its radar read
           0x40AB3F and UnitInPlayerLOS's sonar gate 0x465B30, byte-matched and all or none,
           disjoint from every site above. */
        tagpu_seatcontact_init();

        /* tagpu: the COB script-call oracle. No-op unless
           "tagpu_cobtrace.on" exists; five sites inside the COB engine
           (0x4B08C0, 0x4B0DA0, 0x4B19D0, 0x4B1A99 and the RNG call at
           0x4B15E0), byte-matched, all-or-nothing, disjoint from every detour
           above; reads only, writes tagpu_cobtrace.log on the game thread. */
        tagpu_cobtrace_init();

        /* tagpu: the replay harness's pacing levers (tagpu_replay.h, the turbo and the launch's
           hold), read before the registry closes its lever list, so a recording names the k it
           was paced at and whether its launch was held. */
        tagpu_replay_pacing_init();

        /* tagpu: the demo recorder's test lever tagpu_rec.decline (tagpu_recorder.h), read
           before the registry closes its lever list for the same reason. */
        tagpu_rec_lever_init();

        /* tagpu: ImpAI's test levers (tagpu_impai.h), read before the registry closes its lever list
           for the same reason; the install below acts on them. */
        tagpu_impai_levers();

        /* tagpu: the handicap ladder's income lever (tagpu_income.h): reads tagpu_impai_income.on before the
           registry closes its lever list, and redirects the economy pass's call 0x46555A, byte-matched,
           disjoint from every site above; with no lever every seat's pass runs as stock. */
        tagpu_income_init();

        /* tagpu: builders guarding a factory (tagpu_guard.h): the guard handler's assist 0x40654B,
           byte-matched, disjoint from every site above; a guard that is not a ground builder's of a
           finished plant runs as stock. */
        tagpu_guard_init();

        /* tagpu: clearing a build site (tagpu_scatter.h): MobileBuild's blocked-site branch 0x403CD0 and
           its VTOL twin 0x41400D, byte-matched, disjoint from every site above; a site with none of
           the builder's idle units on it is waited on and abandoned as stock. */
        tagpu_scatter_init();

        /* tagpu: the ground units' pathfinder (tagpu_pathfind.h): the players phase's call of the
           engine's scheduler 0x464F92 sent to ours, the step's call 0x4955E5 sent to the join that
           applies a tick's results, and set goal 0x44F2A0 observed -- the join and the observer
           inert unless the scheduler is ours -- byte-matched with the three engine functions ours
           calls; a failure is refused at the first DirectDraw call (tagpu_pathfind_report). It
           then makes up to three threads that search beside the game thread; made under
           the loader lock, they start when this attach returns and wait until the scheduler wakes
           them. With "tagpu_pathverify.on" the
           engine's scheduler stays and four observers at 0x40EB70, 0x40D900, 0x40E050 and 0x440BE0
           run our search beside it, reading only. Disjoint from every site above. */
        tagpu_pathfind_init();

        /* tagpu: the simulation-state registry (tagpu_simreg.h) -- after the last simulation
           module above has installed, so its line counts every declaration and every lever
           read, and closes the list: a lever or TLS index taken later is logged by name. */
        tagpu_simreg_attach();

        /* tagpu: deferred reclamation of the engine's Object3do (the render
           thread's cross-thread use-after-free, thread-safe-destruction.md).
           Two sites, disjoint from every detour above: FreeObjectState
           0x45AAA0 (the one funnel every Object3do free takes) and the level
           teardown 0x491B60. Byte-matched, all-or-nothing; on by default,
           `tagpu_reclaim.off` disables. Changes only WHEN a freed block
           returns to the heap; the sim reads nothing different. */
        tagpu_reclaim_init();

        /* tagpu: the demo recorder's event hooks (tagpu_recorder.c, *The events* and *The
           features*): thirty observers, the five fire functions' network tests, fifteen
           calls of the COB starts by name, the six owner's query calls (QUERY_SITES: 0x4027FB,
           0x4113B1, 0x411A35, 0x411AA6, 0x411BF5, 0x411CF1), the feature code's six calls of the
           simulation RNG and the destructor's explosion call, byte-matched, installed only whole,
           and disjoint from every detour above but the puppet gates on the two replies, the seven feature entries
           and the state setter 0x48B090, and the puppet's COB-write observer there, onto which
           those observers chain. Then the counts' 21 sink observers, each on its own: a sink
           whose bytes differ is left out of the counts and logged -- 0x4B08C0 when
           tagpu_cobtrace.on has armed the oracle there. Each records only while a skirmish is
           recorded (tagpu_recorder.on); the network tests then let the fire functions build the
           0x0D the recorder takes, and change no simulation state. On a level that plays a
           recording the draws answer from it, the explosion plays its feature calls, and the
           three footprint writers' grid writes are undone (tagpu_puppet.c); a recording plays
           only when every hook is in. */
        tagpu_rec_init();

        /* tagpu: playing a recording back (tagpu_replay.c): four call sites of the SKIRMISH
           Start and the loader -- the seat fill, the settings persist and the two start-unit
           calls -- byte-matched and installed only whole. Each is inert unless
           tagpu_replay.play asked for the level; the replay's step rides B2's stub. */
        tagpu_replay_init();

        /* tagpu: ImpAI's seam (tagpu_impai.h), only once replay's sites went in, the level
           init's PLAYERS call among them, which runs ImpAI's level init, and the teardown wrap
           (tagpu_reclaim_init above), which runs its level end: the players phase's call of the
           stock AI tick, 0x465031, is byte-matched and redirected to a wrapper that always calls
           the stock tick, so the recorder's observer on that tick's entry 0x408C40 still runs. */
        tagpu_impai_init();

        /* tagpu: the SKIRMISH seat button's ImpAI step (tagpu_skirmish.h), after the seam, whose
           availability it reads: two call-site redirects in the screen's handler and init. */
        tagpu_skirmish_init();

        /* tagpu: HUD scale (Phase F, gui-renderer.md 22) -- the in-game HUD
           magnified inside the player's Screen Size, with the world viewport
           shrunk by exactly as much. One observer on the background loader
           0x4288D0, acting only at the call 0x49823D makes, which is the first
           instruction after game entry has finished writing its viewport rect
           and before the loader thread that reads it exists. Byte-matched;
           disjoint from every detour above. At stock scale it writes nothing
           at all, so an install that never touches the row is byte-identical.
           MUST run before tagpu_menu_init(): the front-end row reads the
           store through it. */
        tagpu_hud_init();

        /* tagpu: the render-options screen (Phase F). Writes
           impure-patch.ufo unconditionally -- the engine globs *.UFO from the
           working directory at InitTAHPIAry 0x41D4C0, and DDRAW.dll is the
           FIRST static import of TotalA.exe, so DLL_PROCESS_ATTACH runs before
           the exe's entry point and therefore before any HAPI init: the archive
           is on disk in time by the loader's rules, not by luck. The screen
           itself is one observer on DrawGameScreen 0x468CF0, byte-matched,
           disjoint from every detour above; `tagpu_menu.off` disables it. */
        tagpu_menu_init();
        tagpu_resource_init();
        /* the in-play handler's shared hooks, before every one of their clients (tagpu_route.h) */
        tagpu_route_init();
        /* the build cursor's site-test call decoded, once the patches have written it (tagpu_worldq.h) */
        tagpu_worldq_init();
        /* after the resource module: its observer on 0x4197D0 must come first (tagpu_place.h) */
        tagpu_place_init();
        tagpu_sweep_init();
        tagpu_board_init();
        /* after tagpu_rec_init: it decodes the clicks' call sites the recorder rewrites */
        tagpu_formation_init();
        /* the build menu's queue call (tagpu_factoryq.h); no ordering need */
        tagpu_factoryq_init();

        /* tagpu: the frame packet's publisher (tagpu_packet_pub.h): ONE more
           observer on DrawGameScreen 0x468CF0, chained AFTER the menu's -- its
           `before` never hijacks the return, ours must for `after` (post-flip,
           the publish; in-play frames only, gated on the return address
           0x4969D2) -- plus an observer on the loader thread's entry 0x497C70
           that logs its identity. Byte-matched; nothing skipped, nothing
           written into the engine. MUST run after tagpu_menu_init(). */
        tagpu_packet_pub_init();

        PVOID(WINAPI * add_handler)(ULONG, PVECTORED_EXCEPTION_HANDLER) =
            (void*)real_GetProcAddress(GetModuleHandleA("Kernel32.dll"), "AddVectoredExceptionHandler");

        if (add_handler)
        {
            g_dbg_exception_handle = add_handler(1, (PVECTORED_EXCEPTION_HANDLER)dbg_vectored_exception_handler);
        }

        char buf[1024];

        if (GetEnvironmentVariable("__COMPAT_LAYER", buf, sizeof(buf)))
        {
            TRACE("__COMPAT_LAYER = %s\n", buf);

            char* s = strtok(buf, " ");

            while (s)
            {
                if (_strcmpi(s, "WIN95") == 0 || _strcmpi(s, "WIN98") == 0 || _strcmpi(s, "NT4SP5") == 0)
                {
                    char mes[280] = { 0 };

                    _snprintf(
                        mes,
                        sizeof(mes) - 1,
                        "Warning: Compatibility modes detected. \n\nIf there are issues with the game then try to "
                        "disable the '%s' compatibility mode for all game executables.",
                        s);

                    if (!g_config.no_compat_warning)
                        MessageBoxA(NULL, mes, "Compatibility modes detected - cnc-ddraw", MB_OK);

                    break;
                }

                s = strtok(NULL, " ");
            }
        }

        BOOL set_dpi_aware = FALSE;

        HMODULE shcore_dll = GetModuleHandle("shcore.dll");
        HMODULE user32_dll = GetModuleHandle("user32.dll");

        if (user32_dll)
        {
            SETPROCESSDPIAWARENESSCONTEXTPROC set_awareness_context =
                (SETPROCESSDPIAWARENESSCONTEXTPROC)real_GetProcAddress(user32_dll, "SetProcessDpiAwarenessContext");

            if (set_awareness_context)
            {
                set_dpi_aware = set_awareness_context(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
            }
        }

        if (!set_dpi_aware && shcore_dll)
        {
            SETPROCESSDPIAWERENESSPROC set_awareness =
                (SETPROCESSDPIAWERENESSPROC)real_GetProcAddress(shcore_dll, "SetProcessDpiAwareness");

            if (set_awareness)
            {
                HRESULT result = set_awareness(PROCESS_PER_MONITOR_DPI_AWARE);

                set_dpi_aware = result == S_OK || result == E_ACCESSDENIED;
            }
        }

        if (!set_dpi_aware && user32_dll)
        {
            SETPROCESSDPIAWAREPROC set_aware =
                (SETPROCESSDPIAWAREPROC)real_GetProcAddress(user32_dll, "SetProcessDPIAware");

            if (set_aware)
                set_aware();
        }

        /* Make sure screensaver will stay off and monitors will stay on */
        SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED);

        /* WINE does not support SetThreadExecutionState so we'll have to use SPI_SETSCREENSAVEACTIVE instead */
        BOOL screensaver_enabled = FALSE;
        SystemParametersInfoA(SPI_GETSCREENSAVEACTIVE, 0, &screensaver_enabled, 0);

        if (screensaver_enabled)
        {
            SystemParametersInfoA(SPI_SETSCREENSAVEACTIVE, FALSE, NULL, 0);
            g_screensaver_disabled = TRUE;
        }

        /* The Indeo codec entries go into the user's registry; in a test launch nothing
           does (tagpu_regstore.h). TotalA.exe loads no Video for Windows codec -- its
           movies are Smacker (smackw32.dll) -- so nothing of the game needs them there. */
        if (!tagpu_regstore_active())
            indeo_enable();
        timeBeginPeriod(1);
        hook_init();
        tagpu_modinst_lever();
        /* tagpu: last, so its snapshot holds all of Impure's attach (tagpu_modload.h) */
        tagpu_modload_end();

        break;
    }
    case DLL_PROCESS_DETACH:
    {
        if (g_config_tool_only)
            return TRUE;

        TRACE("cnc-ddraw DLL_PROCESS_DETACH\n");

        /* tagpu: every other thread is gone, so neither the log (tagpu_log.h) nor the
           store (tagpu_settings.h) waits on its lock from here */
        tagpu_log_detaching();
        tagpu_regstore_final();
        tagpu_settings_detaching();
        cfg_save();
        tagpu_settings_final();
        tagpu_profiles_final();

        if (!tagpu_regstore_active())
            indeo_disable();
        timeEndPeriod(1);
        keyboard_hook_exit();
        dinput_hook_exit();
        /* tagpu: in a test launch the module is pinned (tagpu_regstore.c), so no slot can outlive
           it, and putting the real GetProcAddress back would hand a folder DLL's last lookups
           ADVAPI32's own registry functions */
        if (!tagpu_regstore_active())
            hook_exit();

        SetThreadExecutionState(ES_CONTINUOUS);

        if (g_screensaver_disabled)
        {
            SystemParametersInfoA(SPI_SETSCREENSAVEACTIVE, TRUE, NULL, 0);
        }

        ULONG(WINAPI* remove_handler)(PVOID) =
            (void*)real_GetProcAddress(GetModuleHandleA("Kernel32.dll"), "RemoveVectoredExceptionHandler");

        if (g_dbg_exception_handle && remove_handler)
            remove_handler(g_dbg_exception_handle);

        if (g_config.terminate_process == 2)
            TerminateProcess(GetCurrentProcess(), 0);

        break;
    }
    case DLL_THREAD_ATTACH:
    {
        if (g_config.singlecpu && !IsWine() && IsWindows11Version24H2OrGreater())
        {
            util_set_thread_affinity(GetCurrentThreadId());
        }
    }
    }

    return TRUE;
}

void DDEnableZoom()
{
    TRACE("%s [%p]\n", __FUNCTION__, _ReturnAddress());

    g_ddraw.zoom.enabled = TRUE;
}

BOOL DDIsWindowed()
{
    TRACE("%s [%p]\n", __FUNCTION__, _ReturnAddress());

    return g_config.windowed && !g_config.fullscreen;
}

FARPROC WINAPI DDGetProcAddress(HMODULE hModule, LPCSTR lpProcName)
{
    TRACE("%s [%p]\n", __FUNCTION__, _ReturnAddress());

    /* tagpu: the store answers a registry function looked up here as it does through the
       kernel32 import (tagpu_regstore.h) */
    return (FARPROC)tagpu_regstore_proc((void*)real_GetProcAddress(hModule, lpProcName),
                                        __builtin_return_address(0));
}

HRESULT WINAPI DirectDrawCreate(GUID FAR* lpGUID, LPDIRECTDRAW FAR* lplpDD, IUnknown FAR* pUnkOuter)
{
    TRACE("-> %s(lpGUID=%p, lplpDD=%p, pUnkOuter=%p) [%p]\n", __FUNCTION__, lpGUID, lplpDD, pUnkOuter, _ReturnAddress());

    tagpu_limits_report();
    tagpu_pathfind_report();
    tagpu_modload_check();
    tagpu_takeover_verify_image();

    HRESULT ret;

    if (util_caller_is_ddraw_wrapper(_ReturnAddress()))
    {
        if (lplpDD)
            *lplpDD = NULL;

        ret = DDERR_GENERIC;
    }
    else
    {
        ret = dd_CreateEx(lpGUID, (LPVOID*)lplpDD, &IID_IDirectDraw, pUnkOuter);
    }

    TRACE("<- %s\n", __FUNCTION__);
    return ret;
}

HRESULT WINAPI DirectDrawCreateClipper(DWORD dwFlags, LPDIRECTDRAWCLIPPER FAR* lplpDDClipper, IUnknown FAR* pUnkOuter)
{
    TRACE(
        "-> %s(dwFlags=%08X, DDClipper=%p, unkOuter=%p) [%p]\n", 
        __FUNCTION__,
        (int)dwFlags,
        lplpDDClipper, 
        pUnkOuter, 
        _ReturnAddress());

    HRESULT ret = dd_CreateClipper(dwFlags, (IDirectDrawClipperImpl**)lplpDDClipper, pUnkOuter);

    TRACE("<- %s\n", __FUNCTION__);
    return ret;
}

HRESULT WINAPI DirectDrawCreateEx(GUID* lpGuid, LPVOID* lplpDD, REFIID iid, IUnknown* pUnkOuter)
{
    TRACE(
        "-> %s(lpGUID=%p, lplpDD=%p, riid=%08X, pUnkOuter=%p) [%p]\n",
        __FUNCTION__, 
        lpGuid,
        lplpDD, 
        iid,
        pUnkOuter, 
        _ReturnAddress());

    tagpu_limits_report();
    tagpu_pathfind_report();
    tagpu_modload_check();
    tagpu_takeover_verify_image();

    HRESULT ret;

    if (util_caller_is_ddraw_wrapper(_ReturnAddress()))
    {
        if (lplpDD)
            *lplpDD = NULL;

        ret = DDERR_GENERIC;
    }
    else
    {
        ret = dd_CreateEx(lpGuid, lplpDD, &IID_IDirectDraw7, pUnkOuter);
    }

    TRACE("<- %s\n", __FUNCTION__);
    return ret;
}

HRESULT WINAPI DirectDrawEnumerateA(LPDDENUMCALLBACK lpCallback, LPVOID lpContext)
{
    TRACE("-> %s(lpCallback=%p, lpContext=%p) [%p]\n", __FUNCTION__, lpCallback, lpContext, _ReturnAddress());

    if (lpCallback)
        lpCallback(NULL, "Primary Display Driver", "display", lpContext);

    TRACE("<- %s\n", __FUNCTION__);
    return DD_OK;
}

HRESULT WINAPI DirectDrawEnumerateExA(LPDDENUMCALLBACKEXA lpCallback, LPVOID lpContext, DWORD dwFlags)
{
    TRACE(
        "-> %s(lpCallback=%p, lpContext=%p, dwFlags=%d) [%p]\n", 
        __FUNCTION__, 
        lpCallback, 
        lpContext, 
        dwFlags, 
        _ReturnAddress());

    if (lpCallback)
        lpCallback(NULL, "Primary Display Driver", "display", lpContext, NULL);

    TRACE("<- %s\n", __FUNCTION__);
    return DD_OK;
}

HRESULT WINAPI DirectDrawEnumerateExW(LPDDENUMCALLBACKEXW lpCallback, LPVOID lpContext, DWORD dwFlags)
{
    TRACE(
        "-> %s(lpCallback=%p, lpContext=%p, dwFlags=%d) [%p]\n", __FUNCTION__, 
        lpCallback, 
        lpContext, 
        dwFlags, 
        _ReturnAddress());

    if (lpCallback)
        lpCallback(NULL, L"Primary Display Driver", L"display", lpContext, NULL);

    TRACE("<- %s\n", __FUNCTION__);
    return DD_OK;
}

HRESULT WINAPI DirectDrawEnumerateW(LPDDENUMCALLBACKW lpCallback, LPVOID lpContext)
{
    TRACE("-> %s(lpCallback=%p, lpContext=%p) [%p]\n", __FUNCTION__, lpCallback, lpContext, _ReturnAddress());

    if (lpCallback)
        lpCallback(NULL, L"Primary Display Driver", L"display", lpContext);

    TRACE("<- %s\n", __FUNCTION__);
    return DD_OK;
}

DWORD WINAPI CompleteCreateSysmemSurface(DWORD a)
{
    TRACE("NOT_IMPLEMENTED -> %s() [%p]\n", __FUNCTION__, _ReturnAddress());
    DWORD ret = 0;
    TRACE("NOT_IMPLEMENTED <- %s\n", __FUNCTION__);
    return ret;
}

HRESULT WINAPI D3DParseUnknownCommand(LPVOID lpCmd, LPVOID* lpRetCmd)
{
    TRACE("NOT_IMPLEMENTED -> %s(lpCmd=%p, lpRetCmd=%p) [%p]\n", __FUNCTION__, lpCmd, lpRetCmd, _ReturnAddress());
    HRESULT ret = E_FAIL;
    TRACE("NOT_IMPLEMENTED <- %s\n", __FUNCTION__);
    return ret;
}

DWORD WINAPI AcquireDDThreadLock()
{
    TRACE("NOT_IMPLEMENTED -> %s() [%p]\n", __FUNCTION__, _ReturnAddress());
    DWORD ret = 0;
    TRACE("NOT_IMPLEMENTED <- %s\n", __FUNCTION__);
    return ret;
}

DWORD WINAPI ReleaseDDThreadLock()
{
    TRACE("NOT_IMPLEMENTED -> %s() [%p]\n", __FUNCTION__, _ReturnAddress());
    DWORD ret = 0;
    TRACE("NOT_IMPLEMENTED <- %s\n", __FUNCTION__);
    return ret;
}

DWORD WINAPI DDInternalLock(DWORD a, DWORD b)
{
    TRACE("NOT_IMPLEMENTED -> %s() [%p]\n", __FUNCTION__, _ReturnAddress());
    DWORD ret = 0;
    TRACE("NOT_IMPLEMENTED <- %s\n", __FUNCTION__);
    return ret;
}

DWORD WINAPI DDInternalUnlock(DWORD a)
{
    TRACE("NOT_IMPLEMENTED -> %s() [%p]\n", __FUNCTION__, _ReturnAddress());
    DWORD ret = 0;
    TRACE("NOT_IMPLEMENTED <- %s\n", __FUNCTION__);
    return ret;
}
