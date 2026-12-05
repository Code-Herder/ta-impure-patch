#ifndef TAGPU_TILESPOOL_H
#define TAGPU_TILESPOOL_H
/* tagpu_tilespool.h -- a map's terrain tiles, held OUTSIDE the process's address space.

   On a Vulkan launch the engine never holds the map's tile pixels: LoadTNTFile 0x429660 is
   replaced (tagpu_terrown.c, THE TILE SPOOL) by a reader that hands LoadMap the file without its
   tiles and writes the tiles here instead, and the terrain pass (tagpu_terr.c) reads them back a
   band at a time. A map's tiles are up to 64 MB of a 2 GB process; here they cost the address
   space of one small view while it is read.

   THE STORE is an unnamed section backed by the paging file (CreateFileMapping on
   INVALID_HANDLE_VALUE): committed memory the system holds, mapped into this process only
   through short-lived views -- the write views `tagpu_tilespool_map_write` opens and the loader
   closes with `tagpu_tilespool_unmap` a megabyte later, and the read views
   `tagpu_tilespool_read` opens and closes inside one call. No file on disk carries it, and the system frees it with its last handle.

   THE LIFETIME IS A COUNT under one lock. The loader thread makes a spool and publishes it; the
   render thread takes a reference to the published one and reads it for as long as it holds
   that; a newer publish never frees a spool someone holds -- the last drop does. So a read never
   meets a closed section, whichever thread publishes or drops in between. Every call is
   thread-safe; a spool's tiles are written only before it is published. */

typedef struct TAGPU_TILESPOOL TAGPU_TILESPOOL;

/* LOADER THREAD. A spool for `count` tiles of 1024 bytes, 1 <= count <= TAGPU_TILESPOOL_MAX, or
   NULL when the system will not commit that much. Unpublished: only the maker holds it. */
#define TAGPU_TILESPOOL_MAX 65536
TAGPU_TILESPOOL* tagpu_tilespool_make(int count);
/* LOADER THREAD, before publishing. A writable view of tiles [first, first + n), or NULL; every
   byte of it is inside the spool. Close it with tagpu_tilespool_unmap. */
unsigned char* tagpu_tilespool_map_write(TAGPU_TILESPOOL* s, int first, int n, void** view);
void tagpu_tilespool_unmap(void* view);
/* The newest published spool replaced by `s` (NULL: none is current any more). The maker's
   reference passes to the publish. */
void tagpu_tilespool_publish(TAGPU_TILESPOOL* s);
/* A reference to the current spool and its serial (never 0 for a spool; 0 with NULL for none). */
TAGPU_TILESPOOL* tagpu_tilespool_take(unsigned* serial);
/* Gives back a reference from tagpu_tilespool_take or an unpublished tagpu_tilespool_make; NULL
   is a no-op. */
void tagpu_tilespool_drop(TAGPU_TILESPOOL* s);
int tagpu_tilespool_count(const TAGPU_TILESPOOL* s);
/* Tiles [first, first + n) copied to `dst`, 1024 bytes each. 1 on success; 0, with `dst`
   zeroed, when the range is not inside the spool or the view cannot be opened. */
int tagpu_tilespool_read(const TAGPU_TILESPOOL* s, int first, int n, unsigned char* dst);
#endif
