/* tagpu_tilespool.c -- a map's terrain tiles in a paging-file section (tagpu_tilespool.h).

   Names no engine memory: the section, its views and the reference count are ours alone. */
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include "tagpu_tilespool.h"

#define TILE_BYTES 1024u

struct TAGPU_TILESPOOL {
    HANDLE section;
    int count;
    int refs;                /* under s_lock */
};

static SRWLOCK s_lock = SRWLOCK_INIT;
static TAGPU_TILESPOOL* s_current;      /* under s_lock; holds one reference */
static unsigned s_serial;               /* under s_lock; bumped by every publish of a spool */
static DWORD s_gran;                    /* the allocation granularity a view's offset is a multiple of */

TAGPU_TILESPOOL* tagpu_tilespool_make(int count)
{
    TAGPU_TILESPOOL* s;
    unsigned long long bytes;
    if (count < 1 || count > TAGPU_TILESPOOL_MAX) return NULL;
    if (!s_gran) {
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        s_gran = si.dwAllocationGranularity ? si.dwAllocationGranularity : 65536u;
    }
    s = (TAGPU_TILESPOOL*)calloc(1, sizeof *s);
    if (!s) return NULL;
    bytes = (unsigned long long)count * TILE_BYTES;
    s->section = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE,
                                    (DWORD)(bytes >> 32), (DWORD)bytes, NULL);
    if (!s->section) { free(s); return NULL; }
    s->count = count;
    s->refs = 1;
    return s;
}

/* A view of tiles [first, first + n) of `s`: the view starts at the granularity boundary at or
   below the range and ends at its end, so every byte the caller is handed is inside the section
   the view was opened on. */
static unsigned char* map_range(const TAGPU_TILESPOOL* s, int first, int n, DWORD access,
                                void** view)
{
    unsigned long long off, base;
    SIZE_T len;
    unsigned char* v;
    *view = NULL;
    if (!s || first < 0 || n < 1 || first > s->count || n > s->count - first) return NULL;
    off = (unsigned long long)first * TILE_BYTES;
    base = off - off % s_gran;
    len = (SIZE_T)(off - base + (unsigned long long)n * TILE_BYTES);
    v = (unsigned char*)MapViewOfFile(s->section, access, (DWORD)(base >> 32), (DWORD)base, len);
    if (!v) return NULL;
    *view = v;
    return v + (size_t)(off - base);
}

unsigned char* tagpu_tilespool_map_write(TAGPU_TILESPOOL* s, int first, int n, void** view)
{
    return map_range(s, first, n, FILE_MAP_WRITE, view);
}

void tagpu_tilespool_unmap(void* view)
{
    if (view) UnmapViewOfFile(view);
}

static void release_locked(TAGPU_TILESPOOL* s, TAGPU_TILESPOOL** dead)
{
    *dead = (s && --s->refs == 0) ? s : NULL;
}

static void destroy(TAGPU_TILESPOOL* s)
{
    if (!s) return;
    CloseHandle(s->section);
    free(s);
}

void tagpu_tilespool_publish(TAGPU_TILESPOOL* s)
{
    TAGPU_TILESPOOL* old;
    TAGPU_TILESPOOL* dead;
    AcquireSRWLockExclusive(&s_lock);
    old = s_current;
    s_current = s;
    if (s && ++s_serial == 0) s_serial = 1;
    release_locked(old, &dead);
    ReleaseSRWLockExclusive(&s_lock);
    destroy(dead);
}

TAGPU_TILESPOOL* tagpu_tilespool_take(unsigned* serial)
{
    TAGPU_TILESPOOL* s;
    AcquireSRWLockExclusive(&s_lock);
    s = s_current;
    if (s) s->refs++;
    *serial = s ? s_serial : 0u;
    ReleaseSRWLockExclusive(&s_lock);
    return s;
}

void tagpu_tilespool_drop(TAGPU_TILESPOOL* s)
{
    TAGPU_TILESPOOL* dead;
    if (!s) return;
    AcquireSRWLockExclusive(&s_lock);
    release_locked(s, &dead);
    ReleaseSRWLockExclusive(&s_lock);
    destroy(dead);
}

int tagpu_tilespool_count(const TAGPU_TILESPOOL* s)
{
    return s ? s->count : 0;
}

int tagpu_tilespool_read(const TAGPU_TILESPOOL* s, int first, int n, unsigned char* dst)
{
    void* view;
    const unsigned char* src = map_range(s, first, n, FILE_MAP_READ, &view);
    if (!src) {
        if (n > 0) memset(dst, 0, (size_t)n * TILE_BYTES);
        return 0;
    }
    memcpy(dst, src, (size_t)n * TILE_BYTES);
    UnmapViewOfFile(view);
    return 1;
}
