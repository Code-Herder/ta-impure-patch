#ifndef TAGPU_SHOWN_H
#define TAGPU_SHOWN_H
/* tagpu_shown -- the newest engine flip whose picture is known to have reached the window.

   A harness that photographs the window (the render check's `import`) needs a picture of the
   world as the game thread last set it, and the game thread's state is not the window's: the
   render thread presents later, and a swapchain holds several frames. The count is in the unit
   of tagpu_gui_flips(), which the peek answers as `@flips`; this one it answers as `@shown`. A
   picture taken once `@shown` passes a flip F read at a peek is a picture of a frame drawn after
   that peek.

   ONE WRITER, THE RENDER THREAD; it only rises. Each renderer notes a flip only once its picture
   has left the renderer for the display:
   - Vulkan (tagpu_vk.c): once the image it was presented from has been acquired again AND the
     fence of the submit that waited on that acquire's semaphore has been waited on. The acquire
     returning proves nothing; its semaphore signalling is what says the presentation engine has
     released the image. Released means shown or replaced by a later present only because the
     present mode is FIFO or IMMEDIATE (vk_swapchain): MAILBOX would release a present it skipped.
     The flip is the frame packet's `gui_flips`.
   - GDI (render_gdi.c): the copy of the primary surface, after GdiFlush has handed the window's
     surface to the display [INFERRED from Wine 9.0's win32u, where NtGdiFlush flushes the
     window surfaces]. The primary then holds flip `tagpu_gui_flips() - 1` or a newer one,
     read before the copy: the game thread counts a flip in before_flip, after the flip before it
     has swapped.
   THE LAST HOP IS NOT ORDERED. Both prove the pixels have been sent to the X server (Wine's
   XPutImage and XFlush; the Vulkan WSI's copy out of the released image), not that the server has
   carried the request out before another client's XGetImage, which comes over its own connection
   and nothing in the protocol orders against them. It holds in practice because the server's
   single dispatch loop serves a client whose request is already queued before a new client's
   connection, and the peek's round trip adds at least 16 ms; that is an argument from timing. */

/* Render thread: the window now shows flip `flips` or a later one. */
void tagpu_shown_note(unsigned flips);

/* Any thread: the newest flip noted, 0 before the first. */
unsigned tagpu_shown(void);

#endif
