#ifndef TAGPU_SHOWN_H
#define TAGPU_SHOWN_H
/* tagpu_shown -- the newest engine flip whose picture is known to have reached the window.

   A harness that photographs the window (the render check's `import`) needs a picture of the
   world as the game thread last set it, and the game thread's state is not the window's: the
   render thread presents later, and a swapchain holds several frames. The count is in the unit
   of tagpu_gui_flips(), which the peek answers as `@flips`; this one it answers as `@shown`. A
   picture taken once `@shown` passes a flip F read at a peek is a picture of a frame drawn after
   that peek.

   ONE WRITER, THE RENDER THREAD; it only rises. Each renderer notes a flip only when its picture
   is on the window:
   - Vulkan (tagpu_vk.c): when vkAcquireNextImageKHR hands an image back, the presentation engine
     is done with what was last presented from it, which it has shown or replaced with a later
     present, so the window holds that frame's flip or a newer one. The flip is the frame
     packet's `gui_flips`.
   - GDI (render_gdi.c): the copy of the primary surface, after GdiFlush has handed the window's
     surface to the display [INFERRED from Wine 9.0's win32u, where NtGdiFlush flushes the
     window surfaces]. The primary then holds flip `tagpu_gui_flips() - 1` or a newer one,
     read before the copy: the game thread counts a flip in before_flip, after the flip before it
     has swapped.
   What neither can see is the display's own work after it took the picture: the X server
   composing the window. */

/* Render thread: the window now shows flip `flips` or a later one. */
void tagpu_shown_note(unsigned flips);

/* Any thread: the newest flip noted, 0 before the first. */
unsigned tagpu_shown(void);

#endif
