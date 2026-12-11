#ifndef TAGPU_BUILDTIME_H
#define TAGPU_BUILDTIME_H
/* tagpu_buildtime.h -- the time left over everything being built: a bar of how much is built and,
   under it, "ETA 00:13", as Beyond All Reason's build ETA widget shows it.
   Note: research/notes/modules/build-time.md.

   RENDER THREAD ONLY, and it reads the frame packet alone. tagpu_buildtime_frame runs once a frame
   in the native pass, before the marker gather, which asks tagpu_buildtime_covers; the HUD pass
   draws tagpu_buildtime_items in its base layer later in the same frame. One thread, so program
   order is the whole ordering. */
#include "tagpu_fx.h"
#include "tagpu_native.h"
#include "tagpu_huddraw.h"

/* This frame's readouts: from the view the world is drawn at and the target it lands on (NULL: no
   world this frame, so none). */
void tagpu_buildtime_frame(const TAGPU_FXVIEW* v, const TAGPU_WORLDTGT* w);

/* 1 when a readout stands for packet unit `ui` this frame, so no health bar is drawn for it: a
   build's health rises with the build, so the two bars would say one thing twice. Never while the
   HUD pass draws none, so that a build keeps one of them; that is known of the frame before. */
int tagpu_buildtime_covers(unsigned ui);

/* The HUD pass, once a frame: whether it drew its readouts. */
void tagpu_buildtime_drawn(int drawn);

/* The readouts of render-thread frame `frame`; *n 0 when tagpu_buildtime_frame did not run for it. */
const HUDREADOUT* tagpu_buildtime_items(unsigned frame, int* n);

#endif
