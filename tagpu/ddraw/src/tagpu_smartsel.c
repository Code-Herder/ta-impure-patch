/* tagpu_smartsel.c -- smart box select and the double-click's type select (tagpu_smartsel.h).

   THE ENGINE'S BOX, 0x48C390 (stdcall, the mouse record, `ret 4`; DISASSEMBLED 0x48C390..0x48C692).
   Its one caller is the box release at 0x49944C; a 0 answer makes the caller deselect everything
   (0x48BD00, then 0x491D70(1), 0x499459). In order:
   - Without Shift (record +8 bit 2, the only modifier it reads) it clears bits 4, 6 and 7 of
     +0x110 on every slot of the unit array and calls 0x491D70(0).
   - It walks the controlled player's block (main+0x1B63 + 0x14B x main[0x2A42], slots +0x67 to
     +0x6B) and takes a unit that is selectable (+0x110 bit 5), fully built (the float +0x104, the
     fraction left to build, == 0.0), not give-locked (+0xFB == 0) and carried by nothing or by an
     air pad (+0x86 NULL, or its +0x110 bit 30), and whose anchor lies inside the box, edges
     included. A unit taken gets bit 4 set, or TOGGLED under Shift. It tests no type, no sight,
     no alive bit.
   - It counts the block's selected units among those passing the four tests, wherever they are.
   - Then: main+0x37E9C (the shown unit) = 0; bits 6 and 7 cleared on every slot; bit 6 set (and
     7 cleared) on the controlled player's units in HotUnits, the marks the `n` key 0x48D4D0
     cycles by; main+0x37EBE |= 0x10, the page router's request, when the box took any unit.
   - A count of 0 answers 0. One selected unit plays its own reply 0x47F780(unit, 1, 0), more the
     sound "SelectMultipleUnits" through 0x47F1A0(name, 0); either answers 1. Neither sends
     anything: 0x47F1A0 reaches the network only with a nonzero second argument (0x47F129..0x47F14C).

   THIS FILE IS THAT FUNCTION with the take decided per unit by the class rule below and the held
   keys, and the box's write made an OR (or a clear under Ctrl) rather than Shift's toggle. The
   tests, the walk, the count, the marks, the router's request and the sound are the engine's, in
   its order, so the GUI, the `n` key and the selection's readers see what a stock box leaves.

   THE BOX, WITHOUT THE EYE. The engine projects both box corners and each anchor into view units
   (x - eyeX + 0x80; z - altitude/2 - eyeY + 0x20) and compares inclusively; the eye and the
   offsets are added to both sides of every compare, so comparing x with x and z - altitude/2 with
   the same of the corners is the same test (input.md: 0x48C390 is zoom-independent). Altitude is
   halved by an arithmetic shift (`sar`), as here.

   THE PREVIEW. While the box is dragged, each draw's frame packet asks what the release would
   leave selected (tagpu_smartsel_preview_frame), from the same corners, the same keys and the same
   rule, and the renderer draws the selected look from that answer rather than from bit 4. It
   writes nothing of the engine's: the answer lives in this file and in the packet.

   The selected bit is the viewer's own: replay-layout.tsv drops it, the recorder writes the
   selection as a presentation stream (RK_SELECT), and the box sends nothing over the network. */
#include <windows.h>
#include <stdint.h>
#include <string.h>
#include "tagpu_smartsel.h"
#include "tagpu_route.h"
#include "tagpu_engine.h"
#include "tagpu_limits.h"
#include "tagpu_opt.h"
#include "tagpu_weapons.h"
#include "winapi_hooks.h"

#define SM_ON "tagpu_smartsel.on"

/* the main block */
#define M_BOX_A      0x2C92     /* i32 x, altitude, z: the press's world point            */
#define M_BOX_B      0x2C9E     /* i32 x, altitude, z: the last one before the release     */
#define M_PRESSED    0x2CB6     /* i32: the press's time on 0x4B6340's clock (0x4994BC)   */
#define M_HOVER      0x2CBA     /* u16: the slot under the pointer, the hover query's (0x499283) */
#define M_CURSOR     0x2CBE     /* u8: the cursor index the chooser gave this record (0x4992AD) */
#define M_MODE       0x2CC3     /* u8: the cursor mode, 1 = nothing armed                  */
#define M_REGION     0x2CC6     /* u8: bit 3 a box is open, bit 4 a button held on the minimap */
#define M_MOUSEMODE  0x2CDF     /* u32: nonzero while a view mode owns the mouse (0x499387)  */
#define M_SHOWN      0x37E9C    /* u16: the unit the page router shows alone              */
#define M_GUIREQ     0x37EBE    /* u8: bit 4, the page router's request (0x4969B4)        */
#define M_HOT        0x1435F    /* u16*: HotUnits, the slots the cull 0x48BAE0 keeps       */
#define M_NHOT       0x14367    /* i32: their count                                        */

/* the unit record */
#define U_ANCHOR_X   0x6C       /* s16: the integer word of the 16.16 x                   */
#define U_ANCHOR_ALT 0x70       /* s16: altitude                                          */
#define U_ANCHOR_Z   0x74       /* s16: map depth                                         */
#define U_GIVELOCK   0xFB       /* u32: nonzero while the unit is being given              */
#define ST_SELECTED  0x10u
#define ST_TAKEABLE  0x20u      /* "selectable": cleared by the destructor and the mission loader */
#define ST_MARK6     0x40u
#define ST_MARK7     0x80u
#define ST_AIRBASE   0x40000000u  /* on a carrier: def +0x241 bit 9, isairbase              */

/* the def: +0x241 bit 6, builder (keys.md, *Unit FBI keys*) */
#define UD_BUILDER   0x40u

#define CUR_SELECT   0x0F       /* cursorselect: the cursor of a click that selects (0x49902D) */
#define REG_WORLD    0x02       /* main+0x2CC6 bit 1: the pointer is on the world view (0x4994AC) */

#define MK_SHIFT_BIT 0x04       /* MK_SHIFT and MK_CONTROL in the record's wParam, +8 */
#define MK_CTRL_BIT  0x08

typedef int  (__stdcall* PFN_GuiPop)(int force);                       /* 0x491D70, `ret 4`   */
typedef void (__stdcall* PFN_UnitReply)(char* unit, int kind, int text); /* 0x47F780, `ret 0xC` */
typedef void (__stdcall* PFN_Sound)(const char* name, int send);       /* 0x47F1A0, `ret 8`   */
#define E_GuiPop    ((PFN_GuiPop)0x00491D70u)
#define E_UnitReply ((PFN_UnitReply)0x0047F780u)
#define E_Sound     ((PFN_Sound)0x0047F1A0u)
#define S_SELECT_MANY ((const char*)0x00508D8Cu)  /* "SelectMultipleUnits" */
/* the press's clock, cdecl, no argument: GetTickCount x (*0x51FBD0)+0xE8 / 1000 (0x4B6340..0x4B6361),
   reading through the mouse/UI object's pointer with no test of its own; the preview tests the
   pointer before calling it. Its one writer 0x4B5990 sets it at start-up and nothing clears it */
#define GFX_PP      0x0051FBD0u
#define E_Clock     ((int (__cdecl*)(void))0x004B6340u)

/* THE CLASS RULE, from the type's own data so that every mod's units are classed without a list
   (the owner's design, .data/smart-select/design.md). A building is what the engine itself calls
   one: +0x110 bit 29, set at creation from bmcode 0 (0x485A9E) -- so a mod's nano tower is one.
   A builder is the def's builder flag, which the commander carries. Everything else moves and is
   army: scouts, radar and jammer units, transports. */
enum { C_ARMY, C_BUILDER, C_BUILDING, C_COUNT };

typedef struct {
    TagpuWorld w;
    int ax, az, bx, bz;         /* the box, x and z - altitude/2, edges included */
    int shift, ctrl, alt, same;
} Box;

/* The types selected before the box being dragged, for Z. The engine's type count is held to TAGPU_LIM_TYPES
   by tagpu_route_world. */
static uint32_t s_types[TAGPU_LIM_TYPES / 32];

static int key_held(int vk) { return (fake_GetAsyncKeyState(vk) & 0x8000) != 0; }

static uint32_t flags_of(const char* u) { return *(const uint32_t*)(u + U_STATE); }

static char* slot_unit(const TagpuWorld* w, unsigned slot)
{
    return w->units + (size_t)slot * UNIT_STRIDE;
}

/* the unit's def, or NULL when +0x92 is not one of the level's defs */
static const char* def_of(const TagpuWorld* w, const char* u)
{
    const uintptr_t d = (uintptr_t)*(char* const*)(u + U_TYPE), base = (uintptr_t)w->defs;
    if (d < base || (d - base) % UDEF_STRIDE || (d - base) / UDEF_STRIDE >= w->ndefs) return NULL;
    return (const char*)d;
}

/* The engine's four tests before the box test (0x48C4AD..0x48C4EF). The carrier pointer is
   bounded to a slot of the array before it is read; one that is not a slot fails the test, where
   the engine would read it. */
static int takeable(const TagpuWorld* w, const char* u)
{
    const uint32_t f = flags_of(u);
    const uintptr_t c = (uintptr_t)*(char* const*)(u + U_CARRIER), base = (uintptr_t)w->units;
    if (!(f & ST_TAKEABLE) || *(const float*)(u + U_NANO) != 0.0f ||
        *(const uint32_t*)(u + U_GIVELOCK)) return 0;
    if (!c) return 1;
    if (c < base || (c - base) % UNIT_STRIDE || (c - base) / UNIT_STRIDE >= w->nslots) return 0;
    return (flags_of((const char*)c) & ST_AIRBASE) != 0;
}

static int in_box(const Box* b, const char* u)
{
    const int x = *(const int16_t*)(u + U_ANCHOR_X);
    const int z = *(const int16_t*)(u + U_ANCHOR_Z) - (*(const int16_t*)(u + U_ANCHOR_ALT) >> 1);
    return x >= b->ax && x <= b->bx && z >= b->az && z <= b->bz;
}

static int class_of(const char* u, const char* def)
{
    if (flags_of(u) & ST_STRUCTURE) return C_BUILDING;
    if (!def) return C_BUILDING;
    return (*(const uint32_t*)(def + UD_TYPEMASK) & UD_BUILDER) ? C_BUILDER : C_ARMY;
}

/* Any weapon the type names, the extra slots 4 and up included: the engine's own armed bit
   (+0x241 bit 16, copied to +0x110 bit 31) covers weapon1..3 alone (extra-weapons.md, *Known
   gaps*). An unnamed slot holds the no-weapon entry, index 0. */
static int armed(const char* def)
{
    unsigned i;
    const char* wp;
    if (!def) return 0;
    for (i = 0; (wp = tagpu_weapons_type_weapon(def, i)) != NULL; i++)
        if (tagpu_limits_weapon_index(wp) > 0) return 1;
    return 0;
}

static int same_type(const Box* b, const char* def)
{
    unsigned id;
    if (!def) return 0;
    id = (unsigned)((def - b->w.defs) / UDEF_STRIDE);
    return (s_types[id >> 5] >> (id & 31)) & 1;
}

/* A unit the box catches before the class rule: the engine's tests, the box, and Z's type. */
static int caught(const Box* b, const char* u, const char* def)
{
    return takeable(&b->w, u) && in_box(b, u) && (!b->same || same_type(b, def));
}

/* the types of the controlled player's selected units, before the box changes anything */
static void note_selected_types(Box* b)
{
    unsigned s;
    memset(s_types, 0, sizeof s_types);
    for (s = b->w.first; s <= b->w.last; s++) {
        const char* u = slot_unit(&b->w, s);
        const char* def;
        unsigned id;
        if (!(flags_of(u) & ST_SELECTED) || !(def = def_of(&b->w, u))) continue;
        id = (unsigned)((def - b->w.defs) / UDEF_STRIDE);
        s_types[id >> 5] |= 1u << (id & 31);
    }
}

/* Which caught units the box takes: under Alt the armed army; under Shift every one; else the
   first class the box holds any of, army before builders before buildings. Returns a mask of
   classes taken, with ALL_CLASSES meaning no class test. */
#define ALL_CLASSES ((1u << C_COUNT) - 1)
#define ARMED_ONLY  0x100u

static unsigned take_rule(const Box* b)
{
    unsigned s, held = 0;
    if (b->alt) return (1u << C_ARMY) | ARMED_ONLY;
    if (b->shift) return ALL_CLASSES;
    for (s = b->w.first; s <= b->w.last; s++) {
        const char* u = slot_unit(&b->w, s);
        const char* def = def_of(&b->w, u);
        if (caught(b, u, def)) held |= 1u << class_of(u, def);
    }
    for (s = 0; s < C_COUNT; s++)
        if (held & (1u << s)) return 1u << s;
    return 0;
}

static int taken(const char* u, const char* def, unsigned rule)
{
    if (!(rule & (1u << class_of(u, def)))) return 0;
    return !(rule & ARMED_ONLY) || armed(def);
}

static void clear_all_slots(const TagpuWorld* w, uint32_t bits)
{
    unsigned s;
    for (s = 0; s < w->nslots; s++) *(uint32_t*)(slot_unit(w, s) + U_STATE) &= ~bits;
}

/* The engine's marks after a box (0x48C5A2..0x48C639): every slot's bits 6 and 7 cleared, then
   bit 6 on the controlled player's units HotUnits lists. HotUnits is the cull's list of slot
   numbers, allocated with the unit array at 10 x MaxUnits words (0x485568..0x485596) -- one
   fewer than the slot count, 10 x MaxUnits + 1 (0x4854E3..0x4854EF) -- so its count is held
   below the slot count, and each slot number to the array before it addresses anything. */
static void mark_on_screen(const TagpuWorld* w)
{
    const int n = *(const int*)(w->ta + M_NHOT);
    const uint16_t* hot = *(const uint16_t* const*)(w->ta + M_HOT);
    int i;
    clear_all_slots(w, ST_MARK6 | ST_MARK7);
    if (n <= 0 || (unsigned)n >= w->nslots || !hot) return;
    for (i = 0; i < n; i++) {
        char* u;
        if (hot[i] >= w->nslots) continue;
        u = slot_unit(w, hot[i]);
        if (*(const uint8_t*)(u + U_OWNER) == (uint8_t)w->player)
            *(uint32_t*)(u + U_STATE) = (flags_of(u) & ~ST_MARK7) | ST_MARK6;
    }
}

/* The box from its two corners, the keys, Z's types and the take rule; the world view already in
   b->w. Ctrl deselects everything in the box: no class rule, no key narrows it. Z's types come from
   the selection the box replaces, so they are read before anything changes it. */
static unsigned box_setup(Box* b, int shift, int ctrl)
{
    const int* pa = (const int*)(b->w.ta + M_BOX_A);
    const int* pb = (const int*)(b->w.ta + M_BOX_B);
    b->shift = shift;
    b->ctrl = ctrl;
    b->alt = !ctrl && key_held(VK_MENU);
    b->same = !ctrl && key_held('Z');
    b->ax = pa[0]; b->bx = pb[0];
    b->az = pa[2] - (pa[1] >> 1); b->bz = pb[2] - (pb[1] >> 1);
    if (b->ax > b->bx) { const int t = b->ax; b->ax = b->bx; b->bx = t; }
    if (b->az > b->bz) { const int t = b->az; b->az = b->bz; b->bz = t; }
    if (b->same) note_selected_types(b);
    return ctrl ? 0 : take_rule(b);
}

int tagpu_smartsel_box(const int* rec)
{
    Box b;
    unsigned s, rule, count = 0;
    char* last = NULL;
    int any = 0;

    if (!tagpu_opt_on(SM_ON) || !tagpu_route_world(&b.w)) return -1;
    rule = box_setup(&b, (rec[2] & MK_SHIFT_BIT) != 0, (rec[2] & MK_CTRL_BIT) != 0);
    if (!b.shift && !b.ctrl) {
        clear_all_slots(&b.w, ST_SELECTED | ST_MARK6 | ST_MARK7);
        E_GuiPop(0);
    }

    for (s = b.w.first; s <= b.w.last; s++) {
        char* u = slot_unit(&b.w, s);
        const char* def;
        if (!takeable(&b.w, u)) continue;
        def = def_of(&b.w, u);
        /* `any` as the engine's flag: set by a write only (0x48C55A..0x48C560) */
        if (caught(&b, u, def) && (b.ctrl || taken(u, def, rule))) {
            any = 1;
            if (b.ctrl) *(uint32_t*)(u + U_STATE) &= ~ST_SELECTED;
            else *(uint32_t*)(u + U_STATE) |= ST_SELECTED;
        }
        if (flags_of(u) & ST_SELECTED) { count++; last = u; }
    }

    *(uint16_t*)(b.w.ta + M_SHOWN) = 0;
    mark_on_screen(&b.w);
    if (any) *(uint8_t*)(b.w.ta + M_GUIREQ) |= 0x10;
    if (!count) return 0;
    if (count == 1) E_UnitReply(last, 1, 0);
    else E_Sound(S_SELECT_MANY, 0);
    return 1;
}

/* ---- the double-click ---- */

/* THE ENGINE'S CLICK ON A UNIT, 0x48C7F0 (stdcall, the mouse record, `ret 4`; DISASSEMBLED
   0x48C7F0..0x48C9AC), which a left click reaches through 0x498F70 when the cursor index is
   cursorselect (0x49902D). It takes the slot main+0x2CBA only when its owner byte is the
   controlled player main+0x2A42 and it passes the box's four tests. Under Shift it toggles the
   unit's bit 4, plays its reply when that set it, zeroes the shown unit and sets main+0x37EBE
   bit 4. Without Shift it clears bits 4, 6 and 7 on every slot, calls 0x491D70(0), sets bit 6
   on the controlled player's units in HotUnits, sets the unit's bit 4, plays its reply and sets
   main+0x37EBE bit 4.

   TA's window class has CS_DBLCLKS (the style 8 stored at 0x4B5B89), so Windows sends the second
   press of a double-click as WM_LBUTTONDBLCLK, and the in-play handler drops it: in mode 1 only
   a 0x201 opens a box (0x4994A0), and in every other mode the route sends anything but a 0x201
   to the frame (0x4993C5). The first press has clicked by the time the 0x203 arrives, and taking
   the record leaves nothing undone that stock would do.

   The double-click is that click widened to the type: the unit the same cursor and the same
   tests take, then every unit of its type that HotUnits lists -- what the last draw culled into
   view -- and that passes them too. HotUnits is bounded as mark_on_screen bounds it.

   ITS FIRST PRESS DECIDES. The 0x203's own state does not tell what the first press did: with an
   order armed the press is the click, which places the order and, without Shift, sets the mode
   back to 1 (0x4990AE), so the 0x203 arrives in mode 1 under cursorselect like any other. So the
   stub judges each left press it sees and keeps the verdict with the press's ring id
   (tagpu_route_press_id): the slot it was over when it came in mode 1, on the world, under
   cursorselect -- a press that opens a box whose short release is the click 0x48C7F0 -- else 0.
   A 0x203 acts only when the ring names that very press as its first. The id is never reused, so
   a press the stub never saw -- one the GUI pump took, one an Impure control consumed, one the full
   ring dropped, one diverted at 0x499350 or 0x49938F -- cannot lend its verdict to another: the
   0x203 after it names a press with no verdict, or none. The handler can see a record twice (the
   peek path and then the pop, 0x4999CB..0x499A04); the verdict is the first sighting's, because
   by the second the first has opened the box (main+0x2CC6 bit 3, 0x4994B4) and the press no longer looks
   like one that selects. A 0x203 acts once, which consumes the verdict. */
static struct { unsigned id, slot; } s_press;

static int same_kind(const TagpuWorld* w, const char* u, const char* def)
{
    return *(const uint8_t*)(u + U_OWNER) == (uint8_t)w->player && takeable(w, u) && def_of(w, u) == def;
}

/* The hovered slot when the record is one a click would select from: nothing armed, the pointer
   on the world and no box open, the chooser's cursorselect for this very record; else 0. */
static unsigned selecting_slot(const TagpuWorld* w)
{
    const unsigned slot = *(const uint16_t*)(w->ta + M_HOVER);
    if (*(const uint8_t*)(w->ta + M_MODE) != 1 || *(const uint8_t*)(w->ta + M_CURSOR) != CUR_SELECT ||
        (*(const uint8_t*)(w->ta + M_REGION) & (REG_WORLD | 0x08)) != REG_WORLD) return 0;
    return slot < w->nslots ? slot : 0;
}

static int double_click(const int* rec, unsigned pressed)
{
    TagpuWorld w;
    const uint16_t* hot;
    const char* def;
    char* clicked;
    char* last = NULL;
    unsigned slot, s, count = 0;
    int n, i, adds;
    const int shift = (rec[2] & MK_SHIFT_BIT) != 0;

    /* the unit the first press selected, and a click on it now would select it too */
    if (!pressed || !tagpu_route_world(&w) || (slot = selecting_slot(&w)) != pressed) return 0;
    clicked = slot_unit(&w, slot);
    if (!(def = def_of(&w, clicked)) || !same_kind(&w, clicked, def)) return 0;

    n = *(const int*)(w.ta + M_NHOT);
    hot = *(const uint16_t* const*)(w.ta + M_HOT);
    if (n <= 0 || (unsigned)n >= w.nslots || !hot) n = 0;

    /* what the double-click adds to the click's selection, read before it changes anything: the
       sound answers a selection that changed, so a type with one unit in view stays silent */
    adds = !(flags_of(clicked) & ST_SELECTED);
    for (i = 0; i < n && !adds; i++)
        adds = hot[i] < w.nslots && same_kind(&w, slot_unit(&w, hot[i]), def) &&
               !(flags_of(slot_unit(&w, hot[i])) & ST_SELECTED);

    if (!shift) {
        clear_all_slots(&w, ST_SELECTED | ST_MARK6 | ST_MARK7);
        E_GuiPop(0);
    }
    *(uint32_t*)(clicked + U_STATE) |= ST_SELECTED;
    for (i = 0; i < n; i++) {
        char* u;
        if (hot[i] >= w.nslots) continue;
        u = slot_unit(&w, hot[i]);
        if (same_kind(&w, u, def)) *(uint32_t*)(u + U_STATE) |= ST_SELECTED;
    }
    for (s = w.first; s <= w.last; s++) {
        char* u = slot_unit(&w, s);
        if (takeable(&w, u) && (flags_of(u) & ST_SELECTED)) { count++; last = u; }
    }

    *(uint16_t*)(w.ta + M_SHOWN) = 0;
    mark_on_screen(&w);
    *(uint8_t*)(w.ta + M_GUIREQ) |= 0x10;
    if (adds && last) {
        if (count == 1) E_UnitReply(last, 1, 0);
        else E_Sound(S_SELECT_MANY, 0);
    }
    return 1;
}

int tagpu_smartsel_button(const int* rec, unsigned msg)
{
    TagpuWorld w;
    unsigned first, pressed;
    const unsigned id = (unsigned)tagpu_route_press_id(rec, &first);
    if (msg == WM_LBUTTONDOWN) {
        if (id && id == s_press.id) return 0;
        s_press.id = id;
        s_press.slot = id && tagpu_route_world(&w) ? selecting_slot(&w) : 0;
        return 0;
    }
    if (msg != WM_LBUTTONDBLCLK || !id || !first || first != s_press.id) return 0;
    pressed = s_press.slot;
    s_press.id = 0;
    return double_click(rec, pressed);
}

/* ---- the preview ---- */

/* The slots a preview covers: the largest unit array this build allows (10 x MaxUnits + 1). A world
   whose slot count is larger shows no preview. */
#define PV_SLOTS (10u * TAGPU_LIM_UNITS + 1u)
static uint32_t s_pvIn[(PV_SLOTS + 31u) / 32u];   /* the player's block: selected after the release */
static unsigned s_pvFirst, s_pvLast;
static int      s_pvOn;
static int      s_pvClearsRest;                   /* the release clears every slot outside the block */

/* The release would run the box, not a click and not another mode's handling: the handler's own
   order at a left release (0x499348..0x499441) -- no minimap drag (main+0x2CC6 bit 4), no view
   mode owning the mouse (+0x2CDF), nothing armed (+0x2CC3 == 1), a box open (+0x2CC6 bit 3) --
   and outside the click window, which is a press 25 ticks old or more on 0x4B6340's clock, or 32
   world units of travel or more on x or on z between the press's corner and the last one
   (0x4993F7..0x499441, signed compares, the distances absolute). */
static int box_would_release(const char* ta)
{
    const uint8_t region = *(const uint8_t*)(ta + M_REGION);
    const int* pa = (const int*)(ta + M_BOX_A);
    const int* pb = (const int*)(ta + M_BOX_B);
    int dx, dz;
    if ((region & 0x10) || *(const uint32_t*)(ta + M_MOUSEMODE) || *(const uint8_t*)(ta + M_MODE) != 1 ||
        !(region & 0x08) || !*(void* const*)GFX_PP) return 0;
    dx = pa[0] - pb[0]; if (dx < 0) dx = -dx;
    dz = pa[2] - pb[2]; if (dz < 0) dz = -dz;
    return *(const int*)(ta + M_PRESSED) + 0x19 <= E_Clock() || dx >= 0x20 || dz >= 0x20;
}

int tagpu_smartsel_preview_frame(void)
{
    Box b;
    unsigned s, rule, count = 0;
    s_pvOn = 0;
    /* the release runs smart select only where the router installed it over the retail box; the
       memory tests come before the option's, which asks the file system, so a frame with no box
       open asks it nothing */
    if (!tagpu_route_ok(TAGPU_ROUTE_BOX) || !tagpu_route_world(&b.w) || b.w.nslots > PV_SLOTS ||
        !box_would_release(b.w.ta) || !tagpu_opt_on(SM_ON)) return 0;
    /* the keys the release's record will carry, read the way Alt and Z are */
    rule = box_setup(&b, key_held(VK_SHIFT), key_held(VK_CONTROL));
    memset(s_pvIn, 0, sizeof s_pvIn);
    for (s = b.w.first; s <= b.w.last; s++) {
        const char* u = slot_unit(&b.w, s);
        const char* def = def_of(&b.w, u);
        const int was = (flags_of(u) & ST_SELECTED) != 0;
        const int hit = caught(&b, u, def);
        int after;
        if (b.ctrl) after = was && !hit;
        else if (b.shift) after = was || (hit && taken(u, def, rule));
        else after = hit && taken(u, def, rule);
        if (after) s_pvIn[s >> 5] |= 1u << (s & 31);
        if (after && takeable(&b.w, u)) count++;
    }
    s_pvFirst = b.w.first;
    s_pvLast = b.w.last;
    s_pvClearsRest = !b.shift && !b.ctrl;
    /* a box that leaves no takeable unit selected answers 0, and the release then deselects every
       slot (0x48BD00, 0x499451): what is left selected but cannot be taken goes too */
    if (!count) {
        memset(s_pvIn, 0, sizeof s_pvIn);
        s_pvClearsRest = 1;
    }
    s_pvOn = 1;
    return 1;
}

unsigned tagpu_smartsel_preview_slot(unsigned slot)
{
    if (!s_pvOn || slot >= PV_SLOTS) return SMARTSEL_PV_NONE;
    if (slot >= s_pvFirst && slot <= s_pvLast)
        return ((s_pvIn[slot >> 5] >> (slot & 31)) & 1u) ? SMARTSEL_PV_IN : SMARTSEL_PV_OUT;
    return s_pvClearsRest ? SMARTSEL_PV_OUT : SMARTSEL_PV_NONE;
}
