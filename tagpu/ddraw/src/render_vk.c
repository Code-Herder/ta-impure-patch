/* render_vk.c -- the Vulkan renderer backend. It owns a render thread of its
 * own, runs the seam (`tagpu_overlay_draw`) once per frame and presents into
 * `g_ddraw.hwnd` through `tagpu_vk_frame`. See
 * research/notes/vulkan-only-plan.md landing 4.
 *
 * WHY A VULKAN SURFACE ON THE GAME'S HWND PRESENTS. The coexistence probe's
 * "API ok, pixels dead" verdict on wine 9.0 was about an OpenGL context sharing
 * the HWND: the Vulkan half presented 10 of 10 frames. No OpenGL context exists
 * in this process. Measured as route E, 98.5 % of the window showing Vulkan's
 * own frame, the same 98.5 % as the GDI control -- roadmap Phase G / G19a has
 * the table.
 *
 * A LANE THAT CANNOT DRAW ENDS THE SESSION; it is never handed to GDI. GDI is
 * the oracle a test turns on with tagpu_gdi.on at launch (tagpu_cfg.h), and a
 * launch is one backend for its life: the engine's unit draw is removed on a
 * Vulkan launch (tagpu_owndraw.c), so a GDI picture of it would have no units.
 */

#include <windows.h>
#include "fps_limiter.h"
#include "dd.h"
#include "render_vk.h"
#include "tagpu_zoom.h"
#include "debug.h"
#include "config.h"
#include "tagpu.h"
#include "tagpu_overlay.h"
#include "tagpu_packet.h"
#include "tagpu_reclaim.h"
#include "tagpu_menu.h"
#include "tagpu_vk.h"
#include "tagpu_log.h"
#include "tagpu_settings.h"
#include "tagpu_ftime.h"
#include "tagpu_native.h"
#include "tagpu_prof.h"


/* THE FRAME NUMBER OUTLIVES THE THREAD, and it has to. `dd_SetDisplayMode`
   joins this thread (`dd.c:747`, INFINITE) and `dd.c:1459` creates a new one on
   the next mode change, so a counter in automatic storage would restart at 0 --
   and every hand-over in the tree tests freshness by EXACT EQUALITY on this
   number (`tagpu_terr.c`'s "THE STAMP IS WHAT MAKES THE POINTERS ABOVE SAFE",
   and the same test in tagpu_fx.c and tagpu_posedraw.c). Equality against a
   counter that restarts is not a freshness test: a record published on the
   frame the old thread died, never consumed, would match again the same number
   of frames into the new thread's life and hand a pass pointers into buffers
   that were freed and rebuilt in between.

   SO IT IS A FILE STATIC. */
static unsigned s_frames = 0;

/* THE END OF A SESSION WHOSE LANE CANNOT DRAW: the line, the box, and the
   process terminated rather than exited. ExitProcess would run the detaches,
   the graphics driver's among them, against a device that has just failed and
   a game thread still in its frame (tagpu_modsui.c measured a driver's detach
   holding the process for minutes); terminating runs none. The recorder is the
   game thread's and is not touched from here: a recording ends at its last
   written block. */
static void vk_give_up(void)
{
    static const char TEXT[] =
        "Total Annihilation: Impure could not draw the game with Vulkan on this "
        "computer, so it has to close.\n\nThe reason is in the log folder beside "
        "TotalA.exe (the newest tagpu log, its vk: lines).";
    tagpu_logf("vk: the lane cannot draw - the session ends");
    /* A title of its own: the compatibility suite reads a message box with this title, and
       no other, as the session's end (tools/compat/tacompat.py, END_BOX). */
    MessageBoxA(NULL, TEXT, "Total Annihilation: Impure cannot draw",
                MB_OK | MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST);
    TerminateProcess(GetCurrentProcess(), 1);
}

DWORD WINAPI vk_render_main(void)
{
    /* HOW MANY TIMES A LANE THAT HAD COME UP MAY FAIL AND BE BROUGHT BACK
       before the session ends. A BOUND, not a timeout: each retry is a real
       re-bring-up (~400 ms measured), so a device that is genuinely gone ends
       the session in about a second and a transient stall costs one rebuild. See the loop for why the two cases are not the same case. */
#define VK_RETRY_BUDGET 3
/* WHAT EARNS THE BUDGET BACK: this many frames on the screen since the lane last failed, about five
   minutes at 60 Hz. A count of frames, so a lane that keeps failing at once spends the budget in a
   second whatever the clock says, and four refusals an hour apart cost four rebuilds and not the
   session. */
#define VK_RETRY_EARNED_FRAMES 18000

    unsigned fc = 0;
    unsigned flips = 0;     /* the engine flip this frame shows (tagpu_shown.h), 0 with no packet */
    int gave_up = 0, retries = 0;
    /* the process's, not the thread's: a mode change starts a thread in the middle of a rebuild, and
       a lane that has presented keeps its retries. One render thread at a time: the last is joined. */
    static int came_up;
    unsigned presented = 0;
    DWORD timeout;

    came_up |= tagpu_vk_ready();
    fpsl_init();

    /* THE LATCH FIRST, BEFORE ANYTHING IN THE SEAM RUNS. After it the surface
       goes on the window handed to `tagpu_vk_frame`, route D's window is never
       created, and the levers stop deciding because the backend choice already
       did. See tagpu_vk.h.

       IT MUST PRECEDE `tagpu_vk_enum_start`, and that is an ordering rather
       than a preference: the enumeration's own `tagpu_vk.off` check asks the
       latch whether that file is allowed to stop anything, so a latch set
       afterwards would let a stale OFF file skip the device list AND log that
       it had stopped the whole module -- on a launch where the lane then runs. */
    tagpu_vk_own_present();

    /* The GPU row, once per launch and on a thread of its own: it runs whether
       or not this backend is the one selected, because the row outlives the
       lane, and it must not happen under the loader lock (tagpu_vk.h). */
    tagpu_vk_enum_start();

    timeout = g_config.minfps > 0 ? g_ddraw.minfps_tick_len : INFINITE;

    while (g_ddraw.render.run &&
        (g_config.minfps < 0 || WaitForSingleObject(g_ddraw.render.sem, timeout) != WAIT_FAILED) &&
        g_ddraw.render.run)
    {
#if _DEBUG
        dbg_draw_frame_info_start();
#endif

        fpsl_frame_start();

        /* `g_ddraw.render.clear_screen` IS DELIBERATELY NOT TOUCHED. Only
           `render_gdi.c` consumes that flag, because a backend that clears its
           own target every frame has nothing to do with it -- and the seam
           clears the whole swapchain image on every frame it presents. */

        /* ONE NUMBER FOR THE WHOLE FRAME, TAKEN BEFORE ANYTHING USES IT. Every
           pass's hand-over is stamped with `TAGPU_FRAME::frame_counter` and the
           Vulkan pass refuses one published on any other frame -- a safety
           property and not tidiness (tagpu_vk_pass.h) -- so the driver below
           and the present call must be given the SAME value, and a
           post-increment inside either call would silently differ by one. */
        fc = s_frames++;
        /* the frame profiler's render lane: this loop's turn is its frame (tagpu_prof.h) */
        tagpu_prof_frame(TAGPU_PROF_RENDER, TAGPU_PR_LOOP, fc);

        /* THE DRIVER. `tagpu_overlay_draw` is the single per-frame entry point
           for everything this fork adds: input injection, the trigger-file
           readers, the own-draw flushes, the palette, the zoom's one read of
           the eye, the roster logs. */
        {
            TAGPU_FRAME f;
            f.struct_size   = sizeof(f);
            f.abi           = TAGPU_ABI;
            f.game_width    = g_ddraw.width;
            f.game_height   = g_ddraw.height;
            f.vp_x          = g_ddraw.render.viewport.x;
            f.vp_y          = g_ddraw.render.viewport.y;
            f.vp_w          = g_ddraw.render.viewport.width;
            f.vp_h          = g_ddraw.render.viewport.height;
            f.win_width     = g_ddraw.render.width;
            f.win_height    = g_ddraw.render.height;
            f.hwnd          = g_ddraw.hwnd;
            f.hdc           = g_ddraw.render.hdc;
            f.frame_counter = fc;
            f.bpp           = g_ddraw.bpp;
            /* The frame packet, taken ONCE here and handed to every pass
               through the struct; both pointers die at `frame_end`, which is
               unconditional for the reason the reclaim bracket's is. */
            tagpu_prof_enter(TAGPU_PROF_RENDER, TAGPU_PR_GATHER);
            f.packet        = tagpu_packet_acquire(&f.packet_prev);
            tagpu_reclaim_pass_begin();
            tagpu_overlay_draw(&f);
            tagpu_reclaim_pass_end(f.frame_counter);
            flips = f.packet ? f.packet->gui_flips : 0;
            tagpu_packet_frame_end(f.frame_counter);
            tagpu_prof_leave(TAGPU_PROF_RENDER);
            /* The render-options screen's deferred cfg write, off the game
               thread because TA is lockstep. Nothing happens on a frame with
               no click. */
            tagpu_menu_present();
        }

        /* THE FRAME-TIME LEVER IS POLLED HERE OR NOWHERE. `tagpu_ftime_poll`
           is what sets the module's `s_on`, and this is its one caller: without
           it the whole instrument is inert for the session -- no Vulkan
           timestamps written (`tagpu_vk.c` gates them on
           `tagpu_ftime_armed()`), every sample discarded, and not one line in
           the log.

           WHAT IT CAN AND CANNOT ANSWER is in tagpu_ftime.h: this build's GPU
           time against a previous build's. */
        tagpu_ftime_poll();
        /* VSYNC IS READ EVERY FRAME, so the menu's toggle takes effect on the
           next one: the lane rebuilds its swapchain when the answer changes,
           and fpsl_frame_start reads the same key for its backstop. */
        if (tagpu_vk_frame(g_ddraw.hwnd, g_ddraw.render.width, g_ddraw.render.height,
                           tagpu_settings_vsync(), fc, flips)) {
            came_up = 1;
            /* the world's fog witnesses count what reached the screen */
            tagpu_native_presented(fc);
            tagpu_zoom_presented();
            if (retries && ++presented >= VK_RETRY_EARNED_FRAMES) {
                tagpu_logf("vk: %u frames presented since the lane last failed - its %d spent "
                           "retries are earned back", presented, retries);
                retries = 0;
            }
        }

        /* THE LOOP'S OWN EXIT WINS OVER A FAILURE, and the order is free. A
           frame that both fails and finds `render.run` clear is a shutdown or a
           mode change, not a verdict on the lane -- and honouring the failure
           first would end the session on a MODE CHANGE. */
        if (!g_ddraw.render.run)
            break;

        /* A LANE THAT HAS GIVEN UP IS A FACT, NOT A FRAME COUNT -- but WHICH
           fact matters. ST_FAILED covers both "the bring-up cannot work" and "a
           live lane hit an error", and only the first is a reason to end the
           session: the second includes a one-second fence
           or acquire timeout and a single refused allocation, either of which
           can happen to a lane that has been presenting for ten minutes.

           `gave_up` is latched rather than re-asked because
           `tagpu_vk_render_stop` below takes the lane back to ST_OFF and the
           answer would be lost. */
        if (tagpu_vk_failed()) {
            if (!came_up || retries >= VK_RETRY_BUDGET) {
                /* A CARD THE PLAYER CHOSE IS NOT WORTH THE SESSION: Auto is tried before it ends,
                   with a budget of its own. At most once a choice (tagpu_vk_gpu_fall_back). */
                if (!tagpu_vk_gpu_fall_back()) {
                    if (came_up)
                        tagpu_logf("vk: the lane failed %d times after coming up - the session ends",
                                   retries + 1);
                    gave_up = 1;
                    break;
                }
                retries = 0;
            }
            retries++;
            presented = 0;
            tagpu_zoom_lane_retrying();
            tagpu_vk_retry();
        }

#if _DEBUG
        dbg_draw_frame_info_end();
#endif

        fpsl_frame_end();
    }

    /* The caller joins this thread before resetting DirectDraw state. A ready
       lane on the same live window keeps its last image and GPU objects; the
       next joined-in render thread becomes their sole CPU owner. No thread
       remains reading the critical section or primary surface being released. */
    if (gave_up) tagpu_vk_render_stop();
    else tagpu_vk_render_pause(g_ddraw.hwnd);

    if (gave_up)
        vk_give_up();

    return TRUE;
}
