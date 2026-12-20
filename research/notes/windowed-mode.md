# Windowed mode — the black-window bug and the desktop-blackout bug, both root-caused

*Two independent defects stood between us and "run TA in a normal window while a human
keeps using the PC". Both were diagnosed and fixed on 2026-09-01 (tacli track). Neither
was where the earlier notes guessed. Companion pages: `tacli-design.md` (why windowed),
`cmdline-options.md` (launch knobs), `frame-composition.md` (the render path).*

## Bug 1 — windowed renders BLACK (fixed in our fork)

**Symptom** (recorded since the G2 era as "windowed mode renders BLACK — must use
fullscreen"): with `windowed=true fullscreen=false`, the window shows nothing but our
overlay's markers. Game audio/logic run normally.

**Diagnosis chain** (each step discriminated, not guessed):

1. `tagpu_shot.trigger` surface shot = **perfect main menu** → TA draws fine; the fault
   is in cnc-ddraw's presentation, not the engine.
2. `tagpu_glshot.trigger` GL readback = black **except our overlay marker** → the GL
   context, the swap and the window are all healthy; only the game quad is missing.
3. `tagpu_overlay.off` → still black → not caused by our overlay's drawing.
4. Instrumented `gldbg_state()`/`gldbg_pixel()` in `render_ogl.c`: geometry all correct
   (`surf=640x480 render=640x480 vp=(0,0 640x480) scale=(0.625,0.938)`), texture and
   palette uploaded every frame (`uploads`/`palup` climbing, `srcsum` changing), no GL
   errors, `fbo=0`, correct texture bound — but the post-draw pixel was `(0,0,0)` and
   **`prog=0`**.

**Root cause.** `ogl_render()` binds the main program **once, before the render loop**
(`glUseProgram(g_ogl.main_program)` above `while (...)`). Our overlay pass ends every
frame with `glUseProgram(0)`. The two shader-filter branches rebind the program inside
the loop, so they are immune; the plain GL3 branch (`g_oglu_got_version3 &&
g_ogl.main_program`) never rebinds. Fullscreen/upscaled runs take a filter branch →
worked. Windowed 1:1 takes the plain branch → every frame after the first drew with no
program bound → black.

**Fix**: rebind the program per frame in the plain branch, matching what the other
branches already do (`render_ogl.c`, `gldbg_state("v3path")` site). Verified: GL
framebuffer 0.02% → **89.85% non-black**, `prog=3`, real pixel colour, with the normal
config (no `minfps=-2` crutch) and with all GPU passes (`native`/`owndraw`/`writeback`/
`scaffold`) armed.

**Lesson**: our overlay unbinding to program 0 is a state change the fork must tolerate;
any render path that relies on setup-time GL state is a latent bug of this shape.

## Bug 2 — all monitors blank for seconds at launch (fixed by prefix config)

**Symptom** (user-reported, present in fullscreen too): starting the game blanks every
physical monitor for a few seconds before the window appears — unusable when a human
shares the desktop.

**Diagnosis**: X screen dimensions never changed (sampled at 2.5 Hz through a launch) and
the X framebuffer never darkened (`x11grab` brightness flat at 243.7) → not a resolution
change and not a content blank, i.e. a **physical modeset**. `WINEDEBUG=+xrandr` showed
no mode-set calls but repeated `X11DRV_XRandR_Init` + Vulkan GPU probes per wine process.
`~/.local/share/xorg/Xorg.1.log` showed the smoking gun: **full NVIDIA output re-probe
(EDID detection on every DFP) at each launch**.

**A/B proof** (probe count = `grep -c 'DFP-3): connected'` in the Xorg log across a
cold start, wineserver killed first):

| `HKCU\Software\Wine\X11 Driver` `UseXRandR` | probes per launch |
|---|---|
| `Y` (wine default) | **70** |
| `N` | **0** |

**Fix**: set `UseXRandR=N` in each instance prefix:

```
wine reg add 'HKCU\Software\Wine\X11 Driver' /v UseXRandR /t REG_SZ /d N /f
```

Game still launches and renders identically (89.85% non-black GL framebuffer, all passes
armed). Safe here because we never want wine to change the real display mode: TA's
resolution comes from its own registry keys (`resolution.md`) and cnc-ddraw presents into
a window.

**tacli requirement**: every instance prefix gets `UseXRandR=N` at creation.

## Bug 2b — all monitors blank *again*, once per launch and once per exit (2026-09-01)

**Symptom** (user-reported, mid-session): with `UseXRandR=N` in place, all three monitors
still blanked and came back — once when a game started, once when it stopped.

**What it was not** (measured, not assumed): the Xorg output-probe count
(`grep -c '(DFP-3): connected'`) stayed flat at 5969 across a launch *and* the stop that
blanked, so bug 2 had not regressed; `journalctl -k` logged no drm/nvidia modeset. Nor is
it wine or GL in general — three controls, each a single event the user watched for:

| control | blanks? |
|---|---|
| bare wine process (`wine cmd /c exit`) | no |
| bare GL context, no wine (`glxinfo -B`) | no |
| wine window, no GL (`wine notepad`, mapped then killed) | no |
| the game | **yes** |

**Root cause**: `dd_SetDisplayMode` (`dd.c`) calls **`ChangeDisplaySettings(NULL, 0)`
unconditionally** on the first mode set — "restore the registry display mode". Under wine
that is a *real modeset*, and because wine then remembers this process changed the mode,
it restores again at process exit: one blank at launch, one at exit. Every other
`ChangeDisplaySettings` site in the fork is already guarded by `!g_config.windowed`; this
one was not.

**Fix**: guard it with `!g_config.windowed`. Windowed, we never change the display mode,
so there is nothing to restore. Verified by the user: no blank on launch, none on stop.

**Lesson**: "the display blanked" has more than one cause in this stack. Check the Xorg
probe count *first* — flat count means it is not bug 2 and the search should move into our
own `ChangeDisplaySettings` call sites. Beware anchoring wall-clock times onto
`Xorg.1.log`: its relative timestamps did not line up with the running server here, and an
early read of it produced a confident but wrong attribution. The probe **count** is the
reliable signal; the timestamps are not.

## Bug 3 — the game steals the human's mouse pointer (mitigated; root cause is wine)

**Symptom** (user-reported): starting the game snaps the real pointer to a screen or
monitor origin, which is disruptive when the human is working elsewhere.

**What was fixed in our fork.** cnc-ddraw's `mouse_lock()` warps the pointer into the
window and `ClipCursor`s it there, `mouse_unlock()` warps it again, and
`fake_ClipCursor`/`fake_SetCursorPos` re-apply the game's own requests. All of these are
now suppressed behind the trigger file **`tagpu_nowarp.on`** (helper
`tagpu_mouse_nowarp()` in `mouse.c`, cached; honoured in `mouse.c` and
`winapi_hooks.c`). tacli arms it on every instance.

**What is left.** With every warp path in the DLL swallowed *and logged*, a launch still
produced one jump to the screen origin and **zero** swallowed calls — so TA never calls
`SetCursorPos` and the warp happens inside wine's own window setup
(`WINEDEBUG=+cursor` shows no warp/grab either, only `ungrab_clipping_window` and the
game's 700-odd `GetCursorPos` polls). Not root-caused yet.

**Mitigation in tacli**: `launch` records the pointer position, and once the window is
up puts it back (`pointer_restored` in the JSON result; `--no-restore-pointer` opts out).
Measured: the pointer now leaves its place for ~0.6 s and returns, instead of staying.

## Current known-good windowed config

There is no `ddraw.ini` ([removing ddraw.ini](ddraw-ini-removal.html)). The window is placed by
the instance's `impure.cfg`, which `tacli` rewrites on every launch (`write_placement`) and the
DLL reads under every launch, `tagpu_defaults.off` included:

```
display=window        ; fullscreen here = borderless fullscreen, NOT a window
window=<tile x>,<tile y>,0,0   ; 0,0 = the game's size; --window WxH gives a k != 1 client
vsync=on              ; the only pacing; off = uncapped (renderers.md 2.10c)
```

Everything else is set in code (`config.c`, `tagpu_cfg.c`): the Vulkan backend (`tagpu_gdi.on`
forces GDI), `maintas`, `adjmouse`, a border, `lock_surfaces`, `singlecpu` off,
`max_resolutions` 90, `maxgameticks` 0 (never raise: it perturbs the sim), and `center_window`
never for a placed window — at cnc-ddraw's `auto` the shell-to-game mode switch re-centres it off
its tile; a placed window the switch would leave with a corner on no monitor is moved into the work area of
the monitor it overlaps most instead.

Two X windows carry the game's title: the outer frame (client + decoration, e.g. 668×546)
and the 640×480 client. Match on geometry, and remember the user's Discord and browser
windows also match the *name substring* — the exact-title rule from `ta-capture` still
applies.

**The title is no longer the constant `Total Annihilation`.** `tagpu_title.c` appends the
label in `tagpu_title.txt`, written by every `tacli launch`:

```
Total Annihilation - wt:worktree-gpu_render | tacli:play1
```

`wt:` is the branch of the tree tacli ran from — the tree whose `ddraw.dll` it pinned, so
it names the *build*, not just the checkout — and `tacli:` is the instance name, the id
every other tacli command takes. Several instances of the same 1997 binary on one desktop
therefore say which build each is and what to type to drive it. It is
set in `dd_SetCooperativeLevel` (dd.c), *after* the `GetWindowText` into `g_ddraw.title`
that cnc-ddraw's per-game detection and `screenshot.c`'s filenames read, and measured to
survive the 640×480 menu → in-game resolution switch (logged once, `title: "…"`). With no
file — a game launched outside tacli, an instance created before this, or `--no-title` —
the title is untouched, which is why `Instance.window()` keeps the bare title in its
search list alongside the exact one the launch recorded in `window_title`.

## Resizing and maximizing: the window manager's size is final

Under Wine the window manager sizes the frame: there is no `WM_SIZING` loop to veto a size
before it happens, only the `WM_SIZE` that reports it. The size it reports is **final**
(`wndproc.c` `WM_SIZE` → `dd_SetDisplayMode(0, 0, 0, SDM_WINDOW_MANAGER_SIZE)`): the render
target becomes that client, and `maintas` fits the game into it — larger than the game's
screen (scaled up), or smaller (scaled down, as borderless fullscreen already does when the
game's screen is larger than the monitor; the GUI layer's ramp is plain bilinear below
k = 1, `gui-renderer.md` §15). A **maximized** window's client is final the same way at
every `dd_SetDisplayMode`, the game's own mode changes included (`IsZoomed`, under Wine), and
maximizing leaves `window_rect` — origin and size, `WM_MOVE` does not write it while maximized —
as the restored frame, so restoring and `impure.cfg` keep it. The fork's own maximize hotkey
(`util_toggle_maximize`) restores a window the window manager maximized rather than computing
a frame over the restored one.

**Why no minimum is enforced on Linux.** cnc-ddraw raised a reported size below the game's
screen back up to it, and set a one-second timer to raise it again. A window manager that
does not grant that size — every one, for a maximized window — answers with its own size
again, and each answer stops and restarts the render thread: **4K windowed on a 4K monitor,
maximized, flickers black for as long as it stays maximized**, because the maximized client
loses the title bar and the panel. MEASURED 2026-12-17 on a private 3840×2160 Xvfb under
xfwm4, a 3840×2160 skirmish: maximized to a 3840×2136 client, 5 render-thread restarts a
second without end; a restore the WM answered with a 640×480 frame it remembered, the same.
With the size final, every window-manager action — maximize, restore, vertical-only
maximize, a resize to 2000×1200, leaving the game for the shell and starting another, each
maximized and restored — costs exactly one restart, then none.

The floor is TA's 320×240 frame floor (the mouse scale divides by the viewport less one
pixel): a client below it is not adopted and the game's size is asked for, as for any frame
the window manager did not size — so a window manager that holds a client below the floor
*and* refuses the game's size would still bounce (none measured does). On Windows nothing
changes, by construction: both `WM_SIZE` branches and the `IsZoomed` rule are Wine-only,
`WM_SIZING` enforces the game's size as the minimum, and every maximize goes through
`util_toggle_maximize`.

**Not verified:** the picture in a scaled-down window on a live display (a capture of the
private Xvfb reads black at k = 1 as well, so it shows nothing either way), and GNOME's own
maximize and edge tiling (the measurements above are xfwm4's).

## Borderless shell-to-game handoff

TA releases and recreates DirectDraw on a logical shell/game mode change. The actual game
window survives. `tagpu_window.c` keeps the window lifetime and resize policy attached
through that interval, even while the proxy resets `g_ddraw`. A ready Vulkan lane keeps its
presented image and GPU resources while the old render thread is stopped and joined; the
replacement thread takes ownership after the join. Actual window destruction tears it down.

The [fullscreen handoff note](fullscreen-handoff.html) records the original same-window
shrink, desktop flash and 0.5–0.6 s presentation restart, and Wine verification of the fix.
Recorded fixed transitions expose no desktop pixels and create no replacement Vulkan child.
Brief blank frames remain (0.117 s at end of loading in the Greenhaven run).
Live compositor timing and Windows presentation behaviour remain unmeasured.

## Movies in the DLL's window

TA refuses to play Smacker movies when it believes it is windowed (string: *"You must be in
full-screen mode to play a movie"*). The DLL's window does not make it believe that: the game
is told it is fullscreen, and the intro plays in a tacli window (`tacli create <i> --intro`,
MEASURED 2026-09-26). What would trip the refusal is TA's own `-d` switch [INFERRED: not run]. Instances skip the intro by
leaving `Data/1.ZRB`/`2.zrb` out of the mirror (`cmdline-options.md`).

## Debug tooling left in the tree

**GONE, AND THE LEVER WITH IT.** `render_ogl.c` carried `gldbg_state()` (geometry/program
dump) and `gldbg_pixel()` (post-draw pixel + CPU-side surface/palette checksums +
FBO/program/texture bindings), both gated by `tagpu_gldbg.on` and rate-limited to every
64th frame; that file was deleted by the vulkan-only plan's landing 11-2. The last reader
of `tagpu_gldbg.on` anywhere in the tree was a five-site `glGetError` probe in
`tagpu_overlay.c`, deleted in 11-5e-1 — it was probing a context no source of this build
creates. Nothing polls the lever now, so **a `tagpu_gldbg.on` file does nothing**.

The trap it was written around outlives it and is why this paragraph stays: **GL 1.1 entry
points must not be resolved through `wglGetProcAddress` ALONE — every lookup needs the
`GetProcAddress(opengl32)` fallback** (the surviving `getgl` helpers try
`xwglGetProcAddress` first and then fall back, which is the shape to copy) — the
fork's `wglGetProcAddress` returns NULL for them under wine, and calling the NULL pointer
crashes TA (it cost one run; the crash surfaces as the usual secondary fault at
`0x4d94e0`). Every `getgl`-shaped helper still in the tree has that fallback for this
reason.

## Gotcha re-confirmed the hard way

`pkill -f TotalA.exe` matches the agent's own wrapper shell and kills the session's
command (exit 144). Use `pkill -x TotalA.exe` / `pgrep -x TotalA.exe`.
