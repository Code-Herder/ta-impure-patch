/* tagpu_route.c -- the in-play mouse handler's shared hooks (tagpu_route.h).

   The handler 0x499200 copies the record main+0x2C76 to its stack (0x499210..0x49921A), lets
   0x498DA0 make the world point main+0x2CAA and the region bits main+0x2CC6 (0x499221), runs the
   build cursor 0x4197D0 in mode 14 or else the hover query 0x48CD80 and the cursor chooser
   0x48D220 (0x499297), whose answer it stores in main+0x2CBE with its sprite (0x4992A2..0x4992C8),
   and then routes the click: a right press goes to 0x499100 (0x4993AC), mode 1 skips the route
   (0x4993BD), every other mode reaches 0x4993BF. The hooks here are shared, or sit on the
   routing itself:

   - the stub at 0x49939B, the right-press branch, which every record not diverted before it
     passes in every mode, and which asks tagpu_formation.c what to do with it, and
     tagpu_smartsel.c what to do with a left double-click;
   - the stub at 0x4993BF, which asks the armed mode's client what to do with the record;
   - a before-observer on the handler's entry, where each client ends its own gesture when a
     record is handled in another mode;
   - the cursor chooser's call 0x499297, which tagpu_sweep.c filters. Its one other call,
     0x491D36, lies in 0x491CC0, which nothing calls: no call or jump in .text and no four-byte
     value in the file inside it (DISASSEMBLED), so it is left alone;
   - the hover query's call 0x499278, whose answer the handler stores in main+0x2CBA
     (0x499283): when the engine finds no unit, the radar dot under the pointer answers
     (tagpu_zoom_radar_pick). Its other in-game call, 0x491D18, is in the same dead 0x491CC0;
   - the mouse ring's push 0x4B5F51 and IdleTick's peek 0x49999C and pop 0x4999C4, which tag
     each record with the window press it came from, so the handler can ask which press a
     record is and whether a double-click's first press is the press before it (THE RING'S TAGS).

   Cursor modes are exclusive, so each record has at most one client, and in every other mode the
   record is stock's. Everything here is game-thread state: the simulation never reads it. */
#include <windows.h>
#include <stdint.h>
#include <string.h>
#include "tagpu_route.h"
#include "tagpu_place.h"
#include "tagpu_sweep.h"
#include "tagpu_formation.h"
#include "tagpu_board.h"
#include "tagpu_smartsel.h"
#include "tagpu_zoom.h"
#include "tagpu_engine.h"
#include "tagpu_limits.h"
#include "tagpu_packet.h"
#include "tagpu_detour.h"
#include "tagpu_puppet.h"
#include "tagpu_log.h"
#include "lodepng.h"

#define D_STRIDE 0x249u
#define U_FLAGS  0x110
#define M_MODE   0x2CC3

#define VA_HANDLER     0x00499200u
#define VA_ROUTE       0x004993BFu
#define VA_ROUTE_CLICK 0x004993CBu
#define VA_ROUTE_FRAME 0x004995B8u
#define VA_RIGHT       0x0049939Bu
#define VA_RIGHT_PRESS 0x004993A7u   /* lea eax,[esp+0xc]; push eax; call 0x499100 */
#define VA_RIGHT_NOT   0x004993B6u   /* cmp byte [ecx+0x2cc3],1: the mode test       */
#define VA_CHOOSER     0x0048D220u
#define VA_CURSOR      0x00499296u   /* push eax; call 0x48D220 (0x499297) */
#define VA_HOVERQ      0x0048CD80u   /* GetUnitAtMouse: no argument, a unit's +0xA8 in AX */
#define VA_HOVER       0x00499278u   /* call 0x48CD80 */
#define VA_BOXSEL      0x0048C390u   /* the box's selection: the record, a selected count's verdict */
#define VA_BOX         0x0049944Cu   /* call 0x48C390 */
#define VA_RING_PUSH   0x004C2E30u   /* the mouse ring's push, stdcall(rec), `ret 4`  */
#define VA_RING_POP    0x004C2D60u   /* its pop: 1 for a ring entry, 0 for the move record */
#define VA_RING_PEEK   0x004C2DE0u   /* the pop without advancing the read index      */
#define VA_PUSH_CALL   0x004B5F51u   /* call 0x4C2E30: the button arms' one push      */
#define VA_PEEK_CALL   0x0049999Cu   /* call 0x4C2DE0: IdleTick's peek after its GUI pump */
#define VA_POP_CALL    0x004999C4u   /* call 0x4C2D60: IdleTick's pop into main+0x2C76 */
#define GFX_PP         0x0051FBD0u   /* the mouse object, the static 0x51F320          */
#define MR_WRITE       0x18E         /* i32: the write index                           */
#define MR_READ        0x192         /* i32: the read index                            */

static unsigned s_ok;

int tagpu_route_ok(unsigned what)
{
    return (s_ok & what) == what;
}

int tagpu_route_world(TagpuWorld* w)
{
    char *end, *player;
    uintptr_t first, last, distance;
    memset(w, 0, sizeof *w);
    w->ta = *(char**)TA_MAIN_PP;
    if (!w->ta) return 0;
    w->player = *(unsigned char*)(w->ta + OFF_WATCHED);
    if (w->player >= 10 || tagpu_puppet_seat(w->player)) return 0;
    w->ndefs = *(unsigned*)(w->ta + OFF_UDEFCOUNT);
    if (!w->ndefs || w->ndefs > TAGPU_LIM_TYPES) return 0;
    w->defs = *(char**)(w->ta + OFF_UNITDEFS);
    w->units = *(char**)(w->ta + OFF_UNIT_BEGIN);
    end = *(char**)(w->ta + OFF_UNIT_END);
    if (!w->defs || !w->units || (uintptr_t)end < (uintptr_t)w->units) return 0;
    distance = (uintptr_t)end - (uintptr_t)w->units;
    if (distance % UNIT_STRIDE || distance / UNIT_STRIDE >= TAGPU_PK_DESIGN_SLOTS) return 0;
    w->nslots = *(unsigned short*)(w->ta + OFF_UNITSLOTS);
    if (w->nslots != (unsigned)(distance / UNIT_STRIDE) + 1) return 0;
    /* the player's block, validated against the array's own first and last slots */
    player = w->ta + 0x1B63 + w->player * 0x14B;
    first = (uintptr_t)*(char**)(player + 0x67); last = (uintptr_t)*(char**)(player + 0x6B);
    if (first < (uintptr_t)w->units || last < first || last > (uintptr_t)end ||
        (first - (uintptr_t)w->units) % UNIT_STRIDE ||
        (last - (uintptr_t)w->units) % UNIT_STRIDE) return 0;
    w->first = (unsigned)((first - (uintptr_t)w->units) / UNIT_STRIDE);
    w->last = (unsigned)((last - (uintptr_t)w->units) / UNIT_STRIDE);
    return 1;
}

char* tagpu_route_unit(const TagpuWorld* w, unsigned slot)
{
    char* u;
    unsigned flags;
    if (!slot || slot >= w->nslots) return NULL;
    u = w->units + slot * UNIT_STRIDE;
    flags = *(unsigned*)(u + U_FLAGS);
    return (flags & 0x10000000u) && !(flags & 0x4000u) ? u : NULL;
}

unsigned tagpu_route_def_id(const TagpuWorld* w, const char* u)
{
    uintptr_t d = (uintptr_t)*(char* const*)(u + U_TYPE), base = (uintptr_t)w->defs, offset;
    if (d < base) return 0;
    offset = d - base;
    if (offset % D_STRIDE || offset / D_STRIDE >= w->ndefs) return 0;
    return (unsigned)(offset / D_STRIDE);
}

/* The mouse object's current move record, six dwords at +0x196: the one an empty ring's peek and
   pop hand IdleTick. The object is the static 0x51F320 WinMain gives 0x4B5990, so it lives as long
   as the process; the window procedure writes the record on this thread (0x4C2360). */
void tagpu_route_stale_move(int out[6])
{
    const char* mouse = *(const char* const*)0x0051FBD0u;
    if (mouse) memcpy(out, mouse + 0x196, 6 * sizeof(int));
    else memset(out, 0, 6 * sizeof(int));
}

/* THE SAME MOVE, WHEREVER IT NOW SAYS THE POINTER IS. Only the move arm's copy 0x4C2360 writes
   dwords 2..5 of +0x196 (wParam, the clock, the message, the double-click flag). Its x and y
   are rewritten without them, on this thread: by the three cursor polls from GetCursorPos
   (0x4C24F2, 0x4C2624, 0x4C28C0), and by vpwide's repair of main+0x2C76 under zoom
   (tagpu_vpwide.c). Zoomed, those disagree -- the move message carries the unzoomed position,
   the poll the screen one -- so a copy taken at the press and IdleTick's copy a frame later
   differ in x and y alone (MEASURED 2026-10-25 on the reference setup at about zoom 0.35:
   1573,1382 at the press, 1841,1185 after, the same clock 0x85E53). A new move message
   rewrites all six, the input reset 0x4B5A88 zeroes wParam; either differs here. */
int tagpu_route_same_move(const int a[6], const int b[6])
{
    return !memcmp(a + 2, b + 2, 4 * sizeof(int));
}

/* THE RING'S TAGS. Which window press a mouse record came from is not in the record: its clock
   counts thirtieths of a second, vpwide rewrites its x and y, and nothing else of it is unique. It
   is in the order of things on the game thread, which this follows:
   - fake_WndProc hands every message to tagpu_shield_wndproc first, real or injected, so
     tagpu_route_window_press counts each press the window has, whoever then consumes it;
   - TA's button arms push the record through the ring's one push call, 0x4B5F51, inside that
     message's own dispatch (DISASSEMBLED 0x4B5EB2..0x4B5F51: no other call of 0x4C2E30 in .text).
     The push takes it, or drops it when the next write index would meet the read index
     (0x4C2E4A..0x4C2E50); a write index that moved is a record taken, into the slot it was at;
   - every record taken gets a new id (never 0, never reused within 2^32 pushes) in that slot's
     tag. A 0x203 is tagged with the id of its first press when the last press the ring took was
     a 0x201 under the window's previous press: Windows sends a 0x203 only in place of the press
     after a press and its release, so then that 0x201 is its first press, and the ring holds the
     two in order. A second record under one window press pairs with nothing;
   - IdleTick runs the handler 0x499200 only from 0x499A1C (its one call), after its second peek
     0x49999C and, when the GUI pump left the head, the pop 0x4999C4 (DISASSEMBLED
     0x499982..0x499A1C, no branch in from outside). The handler's record is that peek's or that
     pop's, or a release the pump took (0x4999CB..0x4999D7), or the move record of an empty ring.
     The peek copies the tag of the slot it read; the pop keeps it only when it took the record
     that tag names (the same id), so a record moved between them is never misnamed.
   The read and write indices are bounded by MR_TAGS; a slot past it is never tagged. */
#define MR_TAGS 32u

typedef struct { unsigned id, msg, first; } RingTag;

static RingTag  s_tags[MR_TAGS];
static RingTag  s_handled;          /* the record IdleTick hands the handler this tick */
static unsigned s_lastId;           /* the last id given                                */
static unsigned s_windowPresses;    /* presses the window has had                       */
static struct { unsigned press, id, msg; } s_lastPush;   /* the last press the ring took */

typedef void (__stdcall* RingPush)(const int*);
typedef int  (__stdcall* RingRead)(int*);

static int is_press(unsigned msg)
{
    return msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK || msg == WM_RBUTTONDOWN ||
           msg == WM_RBUTTONDBLCLK;
}

static unsigned ring_index(unsigned off)
{
    return *(const unsigned*)(*(const char* const*)GFX_PP + off);
}

void tagpu_route_window_press(void)
{
    s_windowPresses++;
}

static void __stdcall ring_push(const int* rec)
{
    const unsigned w = ring_index(MR_WRITE);
    const unsigned msg = (unsigned)rec[4];
    RingTag t;
    ((RingPush)VA_RING_PUSH)(rec);
    if (ring_index(MR_WRITE) == w) return;
    if (!++s_lastId) s_lastId = 1;
    t.id = s_lastId; t.msg = msg; t.first = 0;
    if (is_press(msg)) {
        if (msg == WM_LBUTTONDBLCLK && s_lastPush.msg == WM_LBUTTONDOWN &&
            s_lastPush.press + 1 == s_windowPresses)
            t.first = s_lastPush.id;
        s_lastPush.msg = s_lastPush.press == s_windowPresses ? 0 : msg;
        s_lastPush.press = s_windowPresses;
        s_lastPush.id = t.id;
    }
    if (w < MR_TAGS) s_tags[w] = t;
}

static int __stdcall ring_peek(int* out)
{
    const unsigned r = ring_index(MR_READ);
    const int real = ((RingRead)VA_RING_PEEK)(out);
    if (real && r < MR_TAGS && s_tags[r].msg == (unsigned)out[4]) s_handled = s_tags[r];
    else memset(&s_handled, 0, sizeof s_handled);
    return real;
}

static int __stdcall ring_pop(int* out)
{
    const unsigned r = ring_index(MR_READ);
    const int real = ((RingRead)VA_RING_POP)(out);
    if (!real || r >= MR_TAGS || s_tags[r].id != s_handled.id || s_handled.msg != (unsigned)out[4])
        memset(&s_handled, 0, sizeof s_handled);
    return real;
}

int tagpu_route_press_id(const int* rec, unsigned* first)
{
    const unsigned msg = (unsigned)rec[4];
    if (first) *first = 0;
    if (!tagpu_route_ok(TAGPU_ROUTE_RING) || !is_press(msg) || !s_handled.id || s_handled.msg != msg)
        return 0;
    if (first) *first = s_handled.first;
    return (int)s_handled.id;
}

/* The click routing's verdict for the record `rec` (the handler's stack copy) with message
   `msg`: 0 stock, 1 consumed, 2 run stock's click on this record. Modes are exclusive, so each
   record has at most one client, and every other mode is stock's. */
static int __cdecl route_button(const int* rec, unsigned msg)
{
    const unsigned char* ta = *(const unsigned char* const*)TA_MAIN_PP;
    if (!ta) return 0;
    switch (ta[M_MODE]) {
    case 14: return tagpu_place_button(rec, msg);
    case 12: return tagpu_sweep_button(rec, msg);
    case 2:  return tagpu_formation_button(rec, msg);
    default: return 0;
    }
}

/* THE IN-PLAY HANDLER'S ENTRY, 0x499200 (IdleTick's per-mode call at 0x499A1C, through
   main+0x391F5): each client ends its own gesture when the record is handled in another mode
   (tagpu_place_entry, tagpu_sweep_entry, tagpu_formation_entry, which say why that is enough
   for each). A before-observer: the handler runs unchanged. */
static int __cdecl handler_entry(void* entry_esp)
{
    (void)entry_esp;
    tagpu_place_entry();
    tagpu_sweep_entry();
    tagpu_formation_entry();
    return 0;
}

/* THE ROUTE AT 0x4993BF. The click routing's mode != 1 branch, DISASSEMBLED:
       0x4993BF  81 FA 01 02 00 00   cmp edx,0x201        ; edx: the record's message
       0x4993C5  0F 85 ED 01 00 00   jne 0x4995B8         ; the frame: anything but a press
       0x4993CB  8D 4C 24 0C         lea ecx,[esp+0xc]    ; the handler's record copy
       0x4993CF  51                  push ecx
       0x4993D0  E9 DE 01 00 00      jmp 0x4995B3         ; call 0x498F70, the click
   All 22 bytes are matched; the first 12 become `jmp stub` and seven NOPs. No branch in the
   image lands on 0x4993C0..0x4993CA and no absolute reference names them (a scan of the
   disassembly and of the file), so nothing enters the NOPs. The stub asks route_button and
   takes one of three ways: 1, consumed, to the frame 0x4995B8; 2, stock's click on this record,
   to 0x4993CB; 0, the two original instructions. pushad/popad keep every register; EFLAGS
   differ on ways 1 and 2 only, and neither target reads a flag before writing one (0x4995B8 is
   `call 0x496790`; 0x4993CB is `lea`, `push`, `jmp` to a call). Written at attach, before the
   game thread can run the handler. */
static int install_route(void)
{
    static const unsigned char want[22] = {
        0x81,0xFA,0x01,0x02,0x00,0x00, 0x0F,0x85,0xED,0x01,0x00,0x00,
        0x8D,0x4C,0x24,0x0C, 0x51, 0xE9,0xDE,0x01,0x00,0x00 };
    unsigned char patch[12];
    unsigned char *s, *p;
    int32_t rel;
    if (memcmp((const void*)(uintptr_t)VA_ROUTE, want, sizeof want)) return 0;
    if (!(s = p = tagpu_detour_stub())) return 0;
    *p++ = 0x60;                                            /* pushad                    */
    *p++ = 0x8D; *p++ = 0x44; *p++ = 0x24; *p++ = 0x2C;     /* lea eax,[esp+0x2C]: the record, [esp+0xc] before pushad */
    *p++ = 0x52;                                            /* push edx: the message     */
    *p++ = 0x50;                                            /* push eax: the record      */
    *p++ = 0xE8; tagpu_detour_rel(p, (unsigned)(uintptr_t)route_button); p += 4;
    *p++ = 0x83; *p++ = 0xC4; *p++ = 0x08;                  /* add esp,8                 */
    *p++ = 0x83; *p++ = 0xF8; *p++ = 0x01;                  /* cmp eax,1                 */
    *p++ = 0x61;                                            /* popad: the flags stand    */
    *p++ = 0x0F; *p++ = 0x84; tagpu_detour_rel(p, VA_ROUTE_FRAME); p += 4;  /* je: consumed   */
    *p++ = 0x0F; *p++ = 0x87; tagpu_detour_rel(p, VA_ROUTE_CLICK); p += 4;  /* ja: the click  */
    memcpy(p, want, 6); p += 6;                             /* cmp edx,0x201             */
    *p++ = 0x0F; *p++ = 0x85; tagpu_detour_rel(p, VA_ROUTE_FRAME); p += 4;  /* jne           */
    *p++ = 0xE9; tagpu_detour_rel(p, VA_ROUTE_CLICK);                       /* jmp           */
    rel = (int32_t)((unsigned)(uintptr_t)s - (VA_ROUTE + 5));
    patch[0] = 0xE9;
    memcpy(patch + 1, &rel, 4);
    memset(patch + 5, 0x90, sizeof patch - 5);
    if (!tagpu_detour_write(VA_ROUTE, patch, sizeof patch)) { tagpu_detour_stub_free(s); return 0; }
    return 1;
}

/* The drawing board reads the record's world point first and never consumes it: the buttons it
   takes never reach the handler (tagpu_board.c). A left double-click that formation move leaves
   and a left press, the type select's first, are smart select's (tagpu_smartsel_button). */
static int __cdecl right_button(const int* rec, unsigned msg)
{
    int r;
    tagpu_board_record(rec, msg);
    r = tagpu_formation_right(rec, msg);
    if (!r) r = tagpu_smartsel_button(rec, msg);
    return r;
}

/* THE RIGHT-PRESS BRANCH AT 0x49939B. The click routing's first test, DISASSEMBLED:
       0x49939B  8B 54 24 1C          mov edx,[esp+0x1c]   ; the record's message
       0x49939F  81 FA 04 02 00 00    cmp edx,0x204        ; WM_RBUTTONDOWN
       0x4993A5  75 0F                jne 0x4993B6         ; the mode test
       0x4993A7  8D 44 24 0C          lea eax,[esp+0xc]    ; the handler's record copy
       0x4993AB  50                   push eax
       0x4993AC  E8 <rel32>           call 0x499100        ; the right press
       0x4993B1  E9 02 02 00 00       jmp 0x4995B8         ; the frame
   The only branch to it is 0x49938F `je 0x49939B`, after the unconditional `jmp 0x4995B8` at
   0x499396; no branch lands on 0x49939C..0x4993A6 and no absolute reference names them (a scan
   of the disassembly and of the file), so nothing enters the NOPs. Every record the handler does
   not divert before it -- the minimap held (main+0x2CC6 bit 4, 0x499348) and Type 0's Ctrl+right
   scroll (main+0x2CDF, 0x499387) -- passes here, in every mode. The 18 bytes up to the call's
   E8 are matched, not its rel32, which the recorder rewrites (tagpu_recorder.c, THE CLICKS); the
   jmp at 0x4993B1 is matched too. The first 12 bytes -- the three instructions to the jne --
   become `jmp stub` and seven NOPs. The stub asks right_button: 1, consumed, to the frame
   0x4995B8; 0, the three original instructions, `mov edx` reloading the message. pushad/popad
   keep every register, ecx (main, read at 0x4993B6) among them; EFLAGS differ on the consumed
   way only, where 0x4995B8 is a call. Written at attach, before the game thread can run the
   handler. */
static int install_right(void)
{
    static const unsigned char want[18] = {
        0x8B,0x54,0x24,0x1C, 0x81,0xFA,0x04,0x02,0x00,0x00, 0x75,0x0F,
        0x8D,0x44,0x24,0x0C, 0x50, 0xE8 };
    static const unsigned char jmp_frame[5] = {0xE9,0x02,0x02,0x00,0x00};
    unsigned char patch[12];
    unsigned char *s, *p;
    int32_t rel;
    if (memcmp((const void*)(uintptr_t)VA_RIGHT, want, sizeof want) ||
        memcmp((const void*)(uintptr_t)0x004993B1u, jmp_frame, sizeof jmp_frame)) return 0;
    if (!(s = p = tagpu_detour_stub())) return 0;
    *p++ = 0x60;                                            /* pushad                    */
    *p++ = 0x8D; *p++ = 0x44; *p++ = 0x24; *p++ = 0x2C;     /* lea eax,[esp+0x2C]: the record, [esp+0xc] before pushad */
    *p++ = 0xFF; *p++ = 0x74; *p++ = 0x24; *p++ = 0x3C;     /* push dword [esp+0x3C]: the message, [esp+0x1c] before */
    *p++ = 0x50;                                            /* push eax: the record      */
    *p++ = 0xE8; tagpu_detour_rel(p, (unsigned)(uintptr_t)right_button); p += 4;
    *p++ = 0x83; *p++ = 0xC4; *p++ = 0x08;                  /* add esp,8                 */
    *p++ = 0x83; *p++ = 0xF8; *p++ = 0x01;                  /* cmp eax,1                 */
    *p++ = 0x61;                                            /* popad: the flags stand    */
    *p++ = 0x0F; *p++ = 0x84; tagpu_detour_rel(p, VA_ROUTE_FRAME); p += 4;  /* je: consumed   */
    memcpy(p, want, 10); p += 10;                           /* mov edx,[esp+0x1c]; cmp edx,0x204 */
    *p++ = 0x0F; *p++ = 0x85; tagpu_detour_rel(p, VA_RIGHT_NOT); p += 4;    /* jne the mode test */
    *p++ = 0xE9; tagpu_detour_rel(p, VA_RIGHT_PRESS);                       /* jmp the press  */
    rel = (int32_t)((unsigned)(uintptr_t)s - (VA_RIGHT + 5));
    patch[0] = 0xE9;
    memcpy(patch + 1, &rel, 4);
    memset(patch + 5, 0x90, sizeof patch - 5);
    if (!tagpu_detour_write(VA_RIGHT, patch, sizeof patch)) { tagpu_detour_stub_free(s); return 0; }
    return 1;
}

/* THE CURSOR CHOOSER'S CALL. 0x48D220(order) is stdcall, `ret 4`, and reads only the low byte
   of its argument (DISASSEMBLED); the handler pushes the cursor mode main+0x2CC3 as that
   argument, reads nothing after the call but EAX, and reloads main from 0x511DE8 at once
   (0x49929C) -- so a stdcall function of one dword returning in EAX, which preserves what the C
   ABI preserves, stands in for it exactly. The wrapper calls the chooser itself and hands its
   answer to tagpu_sweep_cursor, which returns it unchanged outside the sweep. */
typedef int (__stdcall* Chooser)(int);

static int __stdcall cursor_handler(int mode)
{
    return tagpu_sweep_cursor(mode & 0xFF, ((Chooser)VA_CHOOSER)(mode));
}

/* The site: the push of the mode and the call, `50 E8 84 3F FF FF` at 0x499296, decoded to
   0x48D220 before anything is written; then the call's rel32 (the four bytes after E8) is
   rewritten to reach `fn`, relative to the call's own end. Nothing else in the tree writes the
   call (a grep of src/). */
static int cursor_matches(unsigned va)
{
    const unsigned char* p = (const unsigned char*)(uintptr_t)va;
    int32_t rel;
    if (p[0] != 0x50 || p[1] != 0xE8) return 0;
    memcpy(&rel, p + 2, 4);
    return va + 6 + (unsigned)rel == VA_CHOOSER;
}

static int cursor_write(unsigned va, void* fn)
{
    int32_t rel = (int32_t)((unsigned)(uintptr_t)fn - (va + 6));
    return tagpu_detour_write(va + 2, (const unsigned char*)&rel, 4);
}

/* THE HOVER QUERY'S CALL. 0x48CD80 takes nothing, pushes and pops EBX, EBP, ESI and EDI, and
   answers in AX (DISASSEMBLED 0x48CD80..0x48CF2B); the handler reads only AX after it (0x499283,
   a word store) and reloads main from 0x511DE8 at once (0x49927D). So a cdecl function of no
   argument returning an unsigned short stands in for it exactly. The engine's answer stands
   whenever it names a unit: a unit in sight always wins over a dot. */
typedef unsigned short (__cdecl* HoverQuery)(void);

static unsigned short __cdecl hover_handler(void)
{
    const unsigned short id = ((HoverQuery)VA_HOVERQ)();
    return id ? id : tagpu_zoom_radar_pick();
}

/* A redirected call site: `E8 rel32` at `va`, decoded to `target` before anything is written; then
   the rel32 is rewritten to reach `fn`, relative to the call's own end. The sites are the
   hover query's `E8 03 3B FF FF` at 0x499278 (to 0x48CD80), the box release's
   `E8 3F 2F FF FF` at 0x49944C (to 0x48C390, its only caller, input.md) and the mouse ring's
   three (THE RING'S TAGS). Nothing else in the tree writes any of them (a grep of src/). */
static int call_matches(unsigned va, unsigned target)
{
    const unsigned char* p = (const unsigned char*)(uintptr_t)va;
    int32_t rel;
    if (p[0] != 0xE8) return 0;
    memcpy(&rel, p + 1, 4);
    return va + 5 + (unsigned)rel == target;
}

static int call_write(unsigned va, void* fn)
{
    int32_t rel = (int32_t)((unsigned)(uintptr_t)fn - (va + 5));
    return tagpu_detour_write(va + 1, (const unsigned char*)&rel, 4);
}

/* THE BOX RELEASE'S CALL. 0x48C390(rec) is stdcall, `ret 4`; the release pushes the handler's
   record copy and reads no register but EAX after the call (0x499451 `test eax,eax`; the
   deselect 0x48BD00 and the frame's 0x4995B8 load main from 0x511DE8 themselves), so a
   stdcall function of one pointer returning in EAX, which preserves what the C ABI preserves,
   stands in for it exactly (DISASSEMBLED 0x499447..0x499465). tagpu_smartsel.c answers the box,
   or -1 to have the engine's function answer it. */
typedef int (__stdcall* BoxSelect)(const int*);

static int __stdcall box_handler(const int* rec)
{
    const int r = tagpu_smartsel_box(rec);
    return r >= 0 ? r : ((BoxSelect)VA_BOXSEL)(rec);
}

/* Smart select replaces 0x48C390 whole, so the box is redirected only onto the function it was
   written from: its 0x305 bytes 0x48C390..0x48C694, entry to `ret 4`, are the retail exe's (their
   CRC-32 read from pristine/TotalA.exe.pristine). An exe whose box differs -- a mod's, another
   patch's -- keeps its own. Nothing in the tree writes inside the function (a grep of src/). */
#define BOXSEL_BYTES 0x305u
#define BOXSEL_CRC   0xD74D0B8Eu

static int boxsel_is_stock(void)
{
    return lodepng_crc32((const unsigned char*)(uintptr_t)VA_BOXSEL, BOXSEL_BYTES) == BOXSEL_CRC;
}

void tagpu_route_init(void)
{
    /* mov eax,[0x511DE8]; sub esp,0x18 */
    static const unsigned char handler[] = {0xA1,0xE8,0x1D,0x51,0x00,0x83,0xEC,0x18};
    /* the stub first: route_button answers stock until each client arms */
    if (install_route()) s_ok |= TAGPU_ROUTE_STUB;
    else tagpu_logf("route: the click routing (0x4993BF) holds other bytes; not installed");
    /* right_button answers stock until tagpu_formation_init arms */
    if (install_right()) s_ok |= TAGPU_ROUTE_RIGHT;
    else tagpu_logf("route: the right-press branch (0x49939B) holds other bytes; not installed");
    if (tagpu_detour_bytes_ok(VA_HANDLER, handler, sizeof handler) &&
        tagpu_detour_observe(VA_HANDLER, handler, sizeof handler, handler_entry, NULL))
        s_ok |= TAGPU_ROUTE_ENTRY;
    else tagpu_logf("route: the in-play handler's entry (0x499200) holds other bytes or refused "
                    "its observer; not installed");
    if (!cursor_matches(VA_CURSOR))
        tagpu_logf("route: the cursor chooser's call (0x499297) holds other bytes; not installed");
    else if (!cursor_write(VA_CURSOR, (void*)cursor_handler))
        tagpu_logf("route: the cursor chooser's call could not be written; not installed");
    else s_ok |= TAGPU_ROUTE_CURSOR;
    if (!call_matches(VA_HOVER, VA_HOVERQ))
        tagpu_logf("route: the hover query's call (0x499278) holds other bytes; not installed");
    else if (!call_write(VA_HOVER, (void*)hover_handler))
        tagpu_logf("route: the hover query's call could not be written; not installed");
    else s_ok |= TAGPU_ROUTE_HOVER;
    if (!call_matches(VA_BOX, VA_BOXSEL))
        tagpu_logf("route: the box release's call (0x49944C) holds other bytes; not installed");
    else if (!boxsel_is_stock())
        tagpu_logf("route: the box selection (0x48C390) is not the retail function; smart select "
                   "not installed");
    else if (!call_write(VA_BOX, (void*)box_handler))
        tagpu_logf("route: the box release's call could not be written; not installed");
    else s_ok |= TAGPU_ROUTE_BOX;
    /* the three ring calls matched together, and armed only once all three are written: a tag is
       only as good as the peek that reads it. A call written before a later write failed stays
       redirected and harmless -- each wrapper calls the original and returns its answer -- and
       tagpu_route_press_id answers 0 without TAGPU_ROUTE_RING. */
    if (!call_matches(VA_PUSH_CALL, VA_RING_PUSH) || !call_matches(VA_PEEK_CALL, VA_RING_PEEK) ||
        !call_matches(VA_POP_CALL, VA_RING_POP))
        tagpu_logf("route: the mouse ring's calls (0x4B5F51, 0x49999C, 0x4999C4) hold other bytes; "
                   "not installed");
    else if (!call_write(VA_PUSH_CALL, (void*)ring_push) || !call_write(VA_PEEK_CALL, (void*)ring_peek) ||
             !call_write(VA_POP_CALL, (void*)ring_pop))
        tagpu_logf("route: the mouse ring's calls could not be written; not installed");
    else s_ok |= TAGPU_ROUTE_RING;
    if (s_ok == (TAGPU_ROUTE_STUB | TAGPU_ROUTE_ENTRY | TAGPU_ROUTE_CURSOR | TAGPU_ROUTE_RIGHT |
                 TAGPU_ROUTE_HOVER | TAGPU_ROUTE_BOX | TAGPU_ROUTE_RING))
        tagpu_logf("route: armed (stub 0x4993BF, right 0x49939B, entry 0x499200, cursor 0x499297, "
                   "hover 0x499278, box 0x49944C, ring 0x4B5F51 0x49999C 0x4999C4)");
}
