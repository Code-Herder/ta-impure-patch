#include <windows.h>
#include "tagpu_shown.h"

/* Written by the render thread alone, read by the game thread's peek: an aligned LONG, so a read
   sees a whole value, and one writer, so the test and the store cannot race. */
static volatile LONG s_shown;

void tagpu_shown_note(unsigned flips)
{
    if (flips > (unsigned)s_shown)
        InterlockedExchange(&s_shown, (LONG)flips);
}

unsigned tagpu_shown(void)
{
    return (unsigned)s_shown;
}
