# GUI gadgets — the live menu/panel tree, and how to drive it from text

*Static map of TA's in-memory GUI system: where the active screen lives, how a gadget
record is laid out, what each gadget type is, and which engine functions can serve as
oracles. Written to back the **`tacli ui`** layer (Playwright-CLI-style snapshot +
act-by-name), specified in `tacli-design.md` §Phase 1.3. All addresses are VAs for our
pristine build (ImageBase `0x400000`, md5 `8e74a1dffa1f5988624c52048f5b20cd`);
disassembly via `objdump -d -M intel`.*

Evidence tags as in `ui-markers.md`: **[BINARY-VERIFIED]** = instructions read for this
build this session. **[CORPUS]** = `tools/tamem_ghidra.h` / TADR name, self-consistent
with the verified layout but not observed in code this session. **[LIVE]** = read off a
running instance and cross-checked against a `tacli shot` on 2026-09-01.
**[INFERRED]** = reading not yet confirmed.

Companion notes: `ui-markers.md` (per-unit *world* markers — a different subsystem),
`renderers.md` §2.10 (the render-options screen this backs),
`resolution.md` (the 640×480 front-end lock and the in-game view rect),
`tacli-design.md` (the CLI this serves).

---

## Summary — the six things to know

1. **One chain reaches every screen.** `main → +0x519 GUIInfo → +0x18 TheActive_GUIMEM
   → +0x04 ControlsAry`. Shell menus, modal dialogs and the **in-game side panel with its
   build buttons** are all the same structure — there is no second UI system to handle.
   [BINARY-VERIFIED]
2. **Gadget records are `pack(1)`, stride `0x15B` (347 bytes)**, packed immediately after
   the panel record. `ControlsAry[0]` is the panel (its `totalgadgets` at `+0xB6` is the
   count); gadget *i* is at `ControlsAry + i*0x15B`. [BINARY-VERIFIED]
3. **`id` is the type and `assoc` is a group id.** The draw dispatcher switches on
   `id-1` through a 13-entry table at `0x4A962C`: 1=button, 2=listbox, 3=textfield,
   4=slider, 5=label, 6=surface, 11=picture, 13=timer. `id 0` (the panel) is not in the
   table. `assoc` groups radio buttons (`0x4A6A40`) **and** binds a scrollbar to its
   listbox (`0x4A3EF0`) — every gadget carries one, so only a shared value means
   anything. [BINARY-VERIFIED]
4. **Gadget coordinates are relative to the panel record's origin**, in game space
   (the space `tacli click` takes) — no scaling anywhere. Shell menus are full-screen
   panels at `(0,0)`, so their gadgets read as absolute; the **in-game build panel sits
   at `(0,128)`**, below the minimap, and its gadgets are measured from that corner.
   `click point = (panel.xpos + xpos + width/2, panel.ypos + ypos + height/2)`. [LIVE]
5. **The engine hands us three oracles**: a name→index lookup (`0x49FE60`), a
   "is this screen on top" test (`0x4AB060`), and `GUIInfo->UIChange_f` (`main+0x579`) —
   the index of the gadget the engine itself considers last actuated, i.e. free
   confirmation that a synthesized click landed where we aimed.
6. **The type structs are a union over the same bytes.** `+0xB6` is `totalgadgets` in a
   panel and `text[128]` in a button. Any walker must switch on `id` before reading past
   `+0x33`.

---

## 1. The live chain

```c
TAdynmemStruct* main = *(void**)0x511DE8;
GUIInfo*        gi   = (GUIInfo*)((char*)main + 0x519);
GUIMEMSTRUCT*   top  = *(void**)((char*)main + 0x531);   /* gi->TheActive_GUIMEM */
GUI0IDControl*  ctrl = top->ControlsAry;                 /* top + 0x04 */
```

`main+0x531` is used verbatim by the engine at `0x49588B` (`ApplySelectUnitMenu`) and
`0x491DB3` (`UpdateIngameGUI`). [BINARY-VERIFIED]

### 1.1 `GUIMEMSTRUCT` — one loaded screen

| Off | Field | Evidence |
|---|---|---|
| `+0x00` | `per_active` → the GUI **below** this one (LIFO stack link) | [BINARY-VERIFIED] `0x4A969B` |
| `+0x04` | `ControlsAry` → panel record, gadgets follow | [BINARY-VERIFIED] `0x4AB06B`, `0x49FE7D` |
| `+0x08` | `OnCommand` — `__stdcall void(GUIInfo*)`; reads the actuated index from `gi->UIChange_f`, **not** an argument, **and writes its answer back to the same field** (clear it to `-1` or the pump pops the screen — see §1.3) | [BINARY-VERIFIED] `0x4A967F`, `0x4AA790` |
| `+0x10` | flags (bit `0x800` re-runs a stage on pop) | [BINARY-VERIFIED] `0x4A96B7` |
| `+0x14` | `Active_b` — 1 asks `0x4AB0B0` to blit the screen's surface into the frame at the next compose, which clears it (`0x4AB111`, `0x4AB13F`). Set on the GUI newly exposed by a pop (`0x4A96A7`), on the top screen at a gadget draw (`0x4A5F5E`), and on the screen a load with flag `0x800` covers, after its modal dim (`0x4AA975`); Impure's in-game panel sets it on the screens under it at its reopen after a size change (`tagpu_menu.c`, `reblit_under`) | [BINARY-VERIFIED] `0x4A96A7`, `0x4A5F5E`, `0x4AA975`, `0x4AB111` |
| `+0x20` | focused gadget index | [BINARY-VERIFIED] `0x4A9BA6`, chat opener and textfield click write it |
| `+0x24` | **background surface** — `GUI_StageUpdateDraw`'s `0x40` redraw repaints the WHOLE panel surface from it, `0x4C6B70(panel+0xBC, this, 0, 0)`, before it draws a single gadget; NULL falls back to the picture handler `0x4B0230(gi, 0, panel+0xC4)` | [BINARY-VERIFIED 2026-09-18] `0x4A90FE`, `0x4A9105` |
| `+0x4F` | `GUIName[16]` | [CORPUS] |

### 1.2 `GUIInfo` (at `main+0x519`)

| Off | Abs | Field | Evidence |
|---|---|---|---|
| `+0x18` | `main+0x531` | `TheActive_GUIMEM` (topmost = the only interactive screen) | [BINARY-VERIFIED] |
| `+0x3C` | `main+0x555` | cursor / rect block, 6 dwords; `[0]`,`[1]` are the pointer x,y | [BINARY-VERIFIED] `0x49FD20` |
| `+0x60` | `main+0x579` | `UIChange_f` — index of the last actuated gadget, or `-1`. **Bidirectional**: the pump writes the index before calling `OnCommand` (`0x4AA675`) and reads it back after (`0x4AA79A`) to decide whether the screen handled the click or should be popped | [BINARY-VERIFIED] `0x4A9673`, `0x4AB0A4`, `0x4AA675`/`0x4AA79A` |
| `+0x64` | `main+0x57D` | active textfield edit index, or `-1` | [BINARY-VERIFIED] `0x49FC50`, `0x4A74C8` |
| `+0x68` | `main+0x581` | mouse gadget index [INFERRED]; type-3 hit arm writes its gadget index here, also reset on pop | [BINARY-VERIFIED] `0x4A73D4` and pop reset |
| `+0x74` | `main+0x58D` | caret character offset | [BINARY-VERIFIED] `0x49FCD5`, `0x4AB720` |

### 1.3 The stack is real

`GUI_Pop 0x4A9660(GUIInfo*)` fires `top->OnCommand(gi)`, runs stage 2 of
`GUI_StageUpdateDraw 0x4A81E0`, then relinks `gi->TheActive_GUIMEM = top->per_active`,
marks the newly exposed GUI active (`+0x14 = 1`) and frees the old one via `0x4D85A0`.
[BINARY-VERIFIED]

`UpdateIngameGUI 0x491D70` is the clearest consumer: it loops
`while (main+0x531) { if (IsOnTop(gi, main+0x37EA0)) break; GUI_Pop(gi); }` — popping
until the expected in-game screen (name held at `main+0x37EA0`) is on top.
[BINARY-VERIFIED]

**But `GUI_Pop` is not the only way off the stack, and watching it is not enough**
[VERIFIED 2026-09-11]. The GUI pump carries its own **inlined copy** of that whole body at
`0x4AA7BC..0x4AA7FA` — same lock pair, same stage 2, same relink, same `0x4D85A0` free — and
runs it whenever a click's handler returns with `gi->UIChange_f` still set. An observer armed
on `0x4A9660` never fires for it, so a screen can vanish with the pop apparently never
happening. See *The pump's dispatch contract* in
[exe-reverse-engineering](exe-reverse-engineering.html): clearing `UIChange_f` — the engine's
own setter is `0x4AB0A0(gi)` — is how a handler says it consumed the click, and leaving it
set is a request to be popped.

**Consequence for tooling:** only the top GUI is interactive. A snapshot should report the
top screen's gadgets in full and the names beneath it as a breadcrumb — listing covered
gadgets would advertise affordances that cannot be actuated.

---

## 2. The gadget record

Stride **`0x15B`**, `pack(1)`. Proven by `GUI_FindGadgetByName 0x49FE60`, which starts at
`ControlsAry + 0x15D` (= record 1 + `name` at `+0x02`) and does `add edi,0x15B` per
iteration, bounded by `[ControlsAry+0xB6] + 1`. [BINARY-VERIFIED]

### 2.1 Common header (every type)

| Off | Type | Field | Evidence |
|---|---|---|---|
| `+0x00` | `u8` | **`id`** — gadget type | [BINARY-VERIFIED] `0x4A916D`, `0x4A4DA4` |
| `+0x01` | `u8` | **`assoc`** — radio/group id | [BINARY-VERIFIED] `0x4A6A71` |
| `+0x02` | `char[16]` | **`name`** — the selector; not always terminated in the record | [BINARY-VERIFIED] `0x49FE7D` + `strstr` `0x4E49B0` (`0x49FE83..0x49FE8F`): a lookup finds the first record whose name **contains** the one asked for |
| `+0x13` | `i16` | **`xpos`** | [BINARY-VERIFIED] `0x49FD3D`, `0x4AD3BB` |
| `+0x15` | `i16` | **`ypos`** | [BINARY-VERIFIED] `0x49FD49` |
| `+0x17` | `i16` | **`width`** — a button's is rewritten at load to its face's (below) | [BINARY-VERIFIED] `0x4A1BB5`, `0x4A812E` |
| `+0x19` | `i16` | **`height`** — likewise | [BINARY-VERIFIED] `0x4A1B8F`, `0x4A8136` |
| `+0x1B` | `i32` | `attribs` | [BINARY-VERIFIED] `0x4A3F..` |
| `+0x1F` / `+0x23` | `i32` | `colorf` / `colorb` | [CORPUS] |
| `+0x27` | `u8` | `texturenumber` | [CORPUS] |
| `+0x28` | `u8` | `fontnumber` — really an **index into the screen's `id 7` resource gadgets**, not an absolute font id (§3) | [BINARY-VERIFIED] |
| `+0x29` | `u8` | **`active`** — zero ⇒ the draw loop skips the gadget entirely | [BINARY-VERIFIED] `0x4A915D` |
| `+0x2A` | `u8` | `commonattribs` | [CORPUS] |
| `+0x33` | `char[128]` | `help` — tooltip | [CORPUS] |

**`+0x29` is the gadget's own `active` flag, not a dirty bit.** A forced `0x40` redraw honours it
exactly as the engine's own redraws do, so a repaint re-issues the draws for every gadget the engine
would have drawn itself and for no others. [MEASURED 2026-09-18: one `(gi, 0x40)` on `MAINMENU.GUI`
produced 115 ops, 105 of them sprite blits; one on the in-game `ARMMAIN2.GUI` produced 1.]

The TDF keys these come from are parsed by `GUI_ParseCommonFields 0x4AD350`
(`COMMON` `0x509A8C`, `id` `0x509A88`, `assoc` `0x509A80`, `name` `0x503884`,
`xpos` `0x509A78`, …). [BINARY-VERIFIED]

### 2.2 Panel — `id 0`, `ControlsAry[0]`

| Off | Field | Evidence |
|---|---|---|
| `+0xB4` | `gaffile` | [CORPUS] |
| `+0xB6` | **`totalgadgets`** (`i16`) | [BINARY-VERIFIED] `0x49FE67`, `0x4A0C07` |
| `+0xBC` | `OFFSCREEN*` | [CORPUS] |
| `+0xCC` | **`crdefault[16]`** — gadget Enter activates (`Start` on SKIRMISH) | [LIVE] |
| `+0xDC` | **`escdefault[16]`** — gadget Escape activates (`PrevMenu`) | [LIVE] |
| `+0xEC` | **`defaultfocus[16]`** (`SINGLE` on MAINMENU) | [LIVE] |
| `+0xFC` | `panel[16]` — background art name | [CORPUS] |

`ControlsAry[0].name` is the **screen name** — `GUICONTROL_IsOnTop 0x4AB060` compares
exactly this against a 16-byte string. [BINARY-VERIFIED]

### 2.3 Button — `id 1`

| Off | Field | Evidence |
|---|---|---|
| `+0xB6` | `text[128]` | [CORPUS] |
| `+0x136` | `stages` — number of states (0/2 = plain button or toggle, >2 = cycle) | [LIVE] |
| `+0x137` | `status_curnt` — current stage | [LIVE] |
| `+0x138` | `status_init` (`i16`) | [BINARY-VERIFIED] `0x4A6A95` |
| `+0x13A` | `quickkey` — **`u8`**, the ASCII accelerator (`'S'` for SINGLE, `'E'` for EXIT, matching the underlined letter on screen). The corpus calls it an `i16`; the high byte is a separate field. The button handler `0x4A6AE0` matches the ring's key against `tolower` and `toupper` of it (`0x4A70FB..0x4A7129`), then flips a toggle's `status_init` (`+0x1B` bit `0x40`, `0x4A7132..0x4A713E`) or sets a radio's (`0x10`), resets its radio group (`0x4A0340`) and hands its index to the screen's handler, as a click's release does | [LIVE]; the match [DISASSEMBLED 2026-10-26] |
| `+0x13C` | `grayedout` — **`u16`, and only bit 0 is the flag**. The corpus calls it an `i32`; it is not. Both engine writers do a read-modify-write that preserves bits 1..15 — the `.GUI` parser at `0x4ADD3E` and `GUIGADGET_SetGrayed 0x4A1250` at `0x4A12D0`, each `xor/and 1/xor` then **`mov WORD`**. A 32-bit store clears those bits and `+0x13E`/`+0x13F` with them. | [BINARY-VERIFIED] `0x4ADD3E`, `0x4A12D0` |

**The face a button draws** [DISASSEMBLED 2026-10-01]. At load (`0x4A7F70`, the stretch
`0x4A7FC5..0x4A8111`) a button looks for a sequence of its own name in the screen's GAF, then in
commongui; failing both, a `CHECKBOX`-flagged one takes `CHECKBOX` (`0x509908`), a staged one
`stagebuttn%d` (`0x5098F8`, at most 4), and a plain one `BUTTONS0` (`0x5098EC`). Of a plain one's
frames 0, 4, 8, … it keeps the one with the least `|w − frame w| + |h − frame h|` (`0x4A80C5..
0x4A810F`) as its base frame (`+0x13B`) and zeroes every frame's hotspot (`0x4A80AC`), so the face
is drawn at the record's corner at the face's own size (`0x4A6188`). The loader then keeps the
face's sequence at `+0x2F` (`0x4A8113`) and writes the base frame's width and height
(`GAF_SequenceIndex2Frame 0x4B7F30(sequence, +0x13B)`, the frame's first two words) over the
record's `+0x17`/`+0x19` (`0x4A812B..0x4A8136`), so after the load a button's rect is its face's
and no longer the `.GUI` file's [DISASSEMBLED 2026-10-27].
Retail's `BUTTONS0` sizes, every fourth frame: 16×16, 321×20, 120×20, 96×20, 112×20, 80×20, 96×31
(MEASURED in `commongui.gaf`; Escalation's `TAESC.gp3` has the same). A button whose `.GUI` rect is
not one of these is drawn at the nearest one, over or short of that rect.

### 2.4 Listbox — `id 2`

| Off | Field | Evidence |
|---|---|---|
| `+0xBA` | `selected_i` (`i16`) | [LIVE] |
| `+0xBC` | **`top`** — index of the first visible row (scroll position) | [BINARY-VERIFIED] `0x4A1D0F` |
| `+0xBE` | **`maxtop`** — largest legal `top`, i.e. `count - visible` | [BINARY-VERIFIED] `0x4A3657`, and used as the scrollbar divisor at `0x4A3065` |
| `+0xC0` | **`count`** (`i16`) | [BINARY-VERIFIED] written by the setter at `0x4A332A`; gates drawing at `0x4A1C6A` |
| `+0xC2` | **`char* items`** — one flat blob, entries separated by `\0` or `\n` | [BINARY-VERIFIED] `0x4A1D09` + `0x4A3331` |
| `+0xC6` | `void* entries` — the *picture* flavour's records, stride `0x18` | [BINARY-VERIFIED] `0x4A3621`, `0x4A20B5` |
| `+0xDA` | `itemheight` (`i16`) — 0 means "use the font" | [LIVE] |

**There is no node structure.** `0x4B6AF0` is not a list-node accessor: it is
`char* NthEntry(char* buf, int n)`, walking a flat buffer and counting `\0` and `\n`
as separators. So the item text of a listbox is simply the blob at `+0xC2`, read
`count` entries deep. [BINARY-VERIFIED]

**Which flavour a listbox is, is a property of `attribs`, not of the pointer:**

| `attribs` bit | Set by | Items live at | Text? |
|---|---|---|---|
| `0x10` | `GUIGADGET_SetListText 0x4A32A0(gi, name, blob, count, flags)` | `+0xC2` blob | yes |
| `0x80` | `0x4A35A0(gi, name, entries, count)` | `+0xC6`, stride `0x18` | **no** |
| `0x20` | `0x4A36A0(gi, name, entries, count)` | `+0xC6`, pointer array | **no** |

The draw dispatcher tests `0x10` first (`0x4A1C54`) and falls through to `0xA0`
(`0x4A2052`). The `0x18` record is a **GAF frame header** — `u16 width @+0x00`,
`u16 height @+0x02`, `u8 transparency @+0x08`, `u16 subframes @+0x0A`,
`void* pixels @+0x10` (NULL ⇒ the row is skipped, `0x4A212C`) — with no name, no
filename and no caption anywhere in it; the branch contains no text-drawing call at all.
The `0x20` flavour's objects do carry a `char[32]` at `+0x08`, but every entry is a
`rep movsd` copy of the same GAF entry header, so all of them read the same string.
A picture list therefore has *no readable item text*, which is a different answer from
an empty list and must be reported as such. [BINARY-VERIFIED]

**In this binary only two screens are picture lists**: `RESTRICT2.GUI`'s `PICLIST`
(`0x44CCD9`) and `LOGOSEL.GUI`'s `LOGOS` (`0x4452CC`). Everything else is the text
flavour and reads out directly — including the ones previously assumed unreachable:
`SELMAP.GUI` `MAPNAMES` (`0x444FF4`, `0x47ABA6`), `NEWGAME.GUI` `Campaign` and
`Missions`, `SELGAME.GUI`'s ten parallel columns, `SELPROV.GUI` `DPLAY`,
`LOADGAME.GUI` / `SAVELIST` / `LOADLIST` `GAMES`, `SHARE.GUI` `PLYRLIST`,
`RESTRICT2.GUI` `DESCLIST`, `MODEM`/`SERIAL` port lists, `FILEREQ.GUI`. [BINARY-VERIFIED]
`RESTRICT2` even parks a full text list beside its picture list at the same indices, so
its rows can be identified through `DESCLIST` instead. Confirmed live: `SELMAP` reports
99 map names and `ui select` reaches any of them. [LIVE]

**Row geometry** — rows sit at a fixed pitch from the top of the gadget, not spread over
its height:

```
pitch = itemheight ? itemheight : glyph('I').height + 3      /* 0x4A1C21..0x4A1C4D */
row k occupies y = rect.y + 2 + (k - top) * pitch            /* 0x4A1D50 */
visible = (rect.height - 2) / pitch
```

The font is reached as `*(0x51FBA4) -> +0x14 -> +0x0C`, whose glyph *i* is
`*(void**)(font + i*8 + 0x28)` (`GetGlyph 0x4B7F30`) with the height in the glyph's
`i16` at `+0x02`. [BINARY-VERIFIED] Live, the engine sets `itemheight = 15` on
`LOADGAME`'s and `SELPROV`'s lists even though no `.GUI` in the stock corpus declares
one, so the font path is the fallback rather than the usual case. [LIVE]

A leading `&G` marks a **non-selectable separator**. The engine strips the two
characters before drawing (`0x4A1E17`) *and* refuses to leave the selection on such a
row (`0x4A39EA`, `0x4A3BA3`, `0x4A996A`), so a reader must strip it for display and
still report it: a select aimed at one of these rows silently does nothing.
[BINARY-VERIFIED]

`GUIGADGET_SetListText` takes a **fifth** argument — `(gi, name, blob, count, u8*
flags)`, `ret 0x14` — storing a one-byte-per-item array at `+0xD6` and setting attribs
bit `0x800` (`0x4A33A8`). Bit 0 of each byte enables the row; the draw path greys the
others (`0x4A21F4`). Only `RESTRICT2.GUI` uses it, and there it is what says which
units are available. [BINARY-VERIFIED] **Not exercised live**: `RESTRICT2` is reached
from the multiplayer lobby, which the `SELPROV` crash (§9) blocks, so the flag array is
read and reported but has never been seen non-null on a running instance.

### 2.4.1 Scrolling — what moves `top`, and by how much

Every writer of `+0xBC`, and this is the whole list: [BINARY-VERIFIED]

| VA | Moves `top` by | Trigger |
|---|---|---|
| `0x4A9947` / `0x4A9AFA` | **∓1 row** | `List_SelectPrev` / `List_SelectNext` — the **arrow keys** |
| `0x4A2F94` / `0x4A2FA4` | snaps to `selected` | `List_SelectByName 0x4A2E40`, when the selection leaves the view |
| `0x4A3D82` / `0x4A3E26` | ∓1 row per 2 ticks | drag auto-scroll: press inside the list, hold the pointer above `y+2` or below `y+h-4` |
| `0x4A2D61` | copies | another listbox with the same `assoc` |
| `0x4A2DF6` | `(count − h / itemheight) · (knobpos + pad) / (range−1)`, truncated; `pad` is `range / (maxtop+1)` when the list's attribs has bit `0x20`, else 0; `top` is left alone when `itemheight` is 0 (`0x4A2DB3`) | the bound scrollbar, through `Gadget_PropagateAssoc 0x4A2BE0` |

Both directions are computed on the x87 and truncated: `_ftol 0x4E43A0` ORs `0xC00` (chop)
into the control word before its `fistp`. [BINARY-VERIFIED]

The reverse sync (list → slider, `0x4A2C9D..0x4A2CC3`) is `knobpos = top * range / maxtop`,
truncated — 0 when `maxtop` is 0, and not run at all when the list has one row or none
(`0x4A2C83`) — **`range`, not `range-1`** — so a scrollbar at the bottom of its list reads
`knobpos == range`, one past the `[0, range-1]` the mouse path clamps to. Seen live on
`SELMAP`: `pos 159, range 159`. Do not treat it as corruption. [BINARY-VERIFIED, LIVE]

If the listbox's `itemheight` is 0 the scrollbar cannot move `top` at all (guard at
`0x4A2DB0`). `List_SetItems` forces it to at least `glyph('I').height + 3`
(`0x4A3366`), so a text list always has one — but a list filled by the picture setters
never does, and its scrollbar is inert. [BINARY-VERIFIED]

One more writer, which belongs with the table above and had drifted two paragraphs away from it
where it rendered as literal text [fixed 2026-09-18, in passing]:

| VA | Moves `top` by | Trigger |
|---|---|---|
| `0x4A30F0`, `0x4A33C7`, `0x4A3637`, `0x4A372B` | to 0 | the list setters |

**The scroll arrows are not in the `.GUI` file.** `GUI_StageUpdateDraw` synthesizes two
unnamed `id 1` buttons per slider at load (`0x4A8663`–`0x4A8979`), copying the slider's
`assoc`, and shrinks the slider to make room (`0x4A8947`–`0x4A8976`). That is why
`SELPROV.GUI` declares `totalgadgets=6` and a live snapshot shows 8. They are told apart
by **attribs bits, not position**: `0x1800` marks a scroll arrow at all, `0x1000` is
up/left (attribs exactly `0x3400`), `0x0800` is down/right (`0x2C00`) — read at
`0x4A6F97`/`0x4A6FE8`. [BINARY-VERIFIED]

**And an arrow finds its slider by `assoc`, FIRST MATCH WINS** [VERIFIED 2026-09-11].
`0x4A6FA4` takes the arrow's own `assoc` byte and scans the array from record 1 for the
first `id == 4` whose `assoc` equals it:

```asm
4a6fa4:  mov   cl,[ebp+0x01]       ; the arrow's assoc
4a6fc0:  cmp   BYTE PTR [eax],0x4  ; an id=4 slider?
4a6fc5:  cmp   BYTE PTR [eax+1],cl ; with my assoc?
4a6fc8:  je    0x4a6fd6            ; -> mine
4a6fca:  inc   esi / add eax,0x15b / loop
4a6fd4:  xor   esi,esi             ; no match -> gadget 0, the panel
```

**So two sliders on one screen MUST have different `assoc`**, or both arrow pairs drive
whichever is emitted first. `VISUALS.GUI` ships `GAMMA` at `assoc 0` and `VIDSLDR`,
`VIDVAL` and `VIDTEXT` at `assoc 243` for exactly this reason. A screen that re-emits the
file and flattens the field gets a Screen Size arrow that moves Gamma — and no fault,
because the miss at `0x4A6FD4` falls back to gadget 0 rather than running off the array.

**A click on an arrow moves `knobpos` by one *pixel*, not one row** (`0x4A7006`,
`0x4A7018`), and the row only follows through the truncated `knobpos / (range-1)` quotient
above — so it takes roughly `(range-1)/maxtop` clicks to move a single row, and usually
a click moves nothing at all. The same is true of clicking the scrollbar track
(`0x4A426B`: ±1 px per frame). **The engine has no page-up/page-down anywhere**, and **no
mouse wheel**: `WM_MOUSEWHEEL` (`0x20A`) does not appear in the binary. The wheel a player
has over a list is the DLL's (below).

So the only mechanism that moves the selection a known number of rows is the keyboard.
`GUI_HandleKey 0x4A9B90` dispatches on `key - 9` through a byte table at `0x4A9EE0`;
TA's internal arrow codes are `0xF4`–`0xF7` (`0x4C1DA9`…`0x4C1E48` translate
VK_LEFT/UP/RIGHT/DOWN), Up and Down act on the focused gadget when its `id == 2`
(`0x4A9DE0`, `0x4A9E21`) and fire the listbox's callback exactly as a click would.
Focus is `[guiobj+0x20]`, and **clicking inside a listbox sets it unconditionally**
(`0x4A3AFB`). Left/Right act only on a *horizontal* slider. There is no PgUp/PgDn/Home/
End. [BINARY-VERIFIED]

#### The mouse wheel scrolls a list — the DLL's, not the engine's

`tagpu_gui_hook.c`'s **list wheel** is one more writer of `+0xBC`, and the only one that is not
the engine's. It is always on (`tagpu_listwheel.off` at launch leaves it out) and does not depend
on `gui.on` or on the renderer.

- **Which notches.** Every notch the zoom declines — anywhere off a live world viewport, and
  anywhere while an in-game options screen owns input (`main+0x37EBE` bit 0) — is queued with
  the point it was aimed at, in the engine's own space ([gpu-status](gpu-status.html) §2.3).
- **What it scrolls.** On the game thread, at the entry of the GUI pump `0x4A9FD0`, the top
  screen's first active gadget under that point that is a list box, or a slider or scroll arrow
  bound to one. A slider or arrow finds its list the way `GUI_SliderUpdate 0x4A3EF0` does: the
  first `id 2` record with the same `assoc`. Over anything else — a button, the map preview, the
  panel — the notch does nothing and is counted as a miss.
- **By how much.** The system's lines-per-notch (`SPI_GETWHEELSCROLLLINES`, 3 by default; the
  one-screen setting scrolls `count − maxtop` rows, one page), a fraction of a notch kept for the
  next one on the same list. Wheel up scrolls up. `top` is clamped to `[0, maxtop]`.
- **How.** It writes `top`, calls the listbox handler `0x4A1B40(gi, idx)` as `List_SelectPrev`
  does after its own write, and then moves every other gadget with the list's `assoc` as
  `Gadget_PropagateAssoc 0x4A2BE0` would — a list gets the same `top` and its own `0x4A1B40`; a
  slider, when the list has more than one row, gets `knobpos = top · range / maxtop`, truncated,
  and the slider painter `0x4A2580` when that changed — but not through `0x4A2BE0` itself, which
  from a list also copies the selected row into a bound textfield: a selection's consequence.
  **The selection `+0xBA` is not touched**, so what is selected (and SELMAP's preview) changes
  only on a click, as in any list view.
- **When.** A notch waits behind every click queued before it. TA's window procedure queues
  each button message on the engine's event ring and the pump takes at most one per call — none
  while the record at the head is a held button off the top screen, which holds the engine's own
  clicks as well — so a notch applied at once could overtake a click still in the ring, and the
  click would land on the scrolled rows. Each notch records how far the ring had been filled when it arrived, and is
  applied at the first pump entry where the engine has taken that far — counted from the
  ring's read index, which moves at most two slots between entries — or where the ring is
  empty, which also covers the flush that discards the ring when a game starts. A notch that
  arrives while no pump runs (a load, a movie) waits for the next one and scrolls whatever list
  is under its point then, as a Windows list does with a wheel message queued while its
  application is busy. Engine map:
  *The pump's entry, the pointer it reads, and what a list scroll is*.

MEASURED 2026-09-26 on `SELMAP.GUI`'s 99-map list (`maxtop` 87, the scrollbar's `range` 56): from
top 1, two notches down → 7 with the knob at 4, ten more → 37 (knob 23), forty more → 87 (knob
56, the clamp), fifty up → 0 (knob 0); over the slider and both arrows it scrolls the list; over
LOAD, Cancel and the preview nothing moves; the selection held throughout, and a click on a row
after a scroll selects that row. Each knob is the engine's truncated `top · range / maxtop`
(`30 · 56 / 87` = 19.3 read 19). **Order**: a click and three notches in one burst selected the
row under the click in the unscrolled view and then scrolled; three notches and a click selected
the row under the click in the scrolled view. The battle room's map list is the same gadget
(`0x444A20`'s callers) and was not run. No in-game list with more rows than it shows was
available (no saved games), so the in-game side was not exercised. The `GUI flips=` heartbeat,
logged while the op capture (`gui.on`) is armed, counts them in `wheel=`: notches, rows moved,
misses, and notches dropped — by a full queue, or arriving on a thread that is not the game's.

### 2.5 Textfield — `id 3`

| Off | Field | Evidence |
|---|---|---|
| `+0xB6` | `text[128]` | [LIVE] |
| `+0x138` | `maxchars` (`i16`) | [BINARY-VERIFIED] serializer `0x4AE8D7` |

**Editing and painting are separate.** `0x4A7290` handles the type-3 input;
`0x4A4D70` paints it. GUIInfo `+0x64` is the active edit index, `+0x74` the
caret; the GUI object's `+0x20` is focus. `0x49FC50` establishes the edit index
and initializes the caret. A field click sets both indices, initializes its
inline text through `0x4AB6C0`, then resets the engine's character ring. The
editor `0x4AB720` consumes characters and updates the inline buffer.
[DISASSEMBLED 2026-10-05; full addresses and guards in the engine map's
*Textfield input beneath the chat GUI*.]

**A requested snapshot can precede a requested edit.** The trigger family posts
input from the flip and snapshots the GUI there; posted messages have not been
dispatched yet. MEASURED 2026-10-05, normal build, native two-peer game on the
reference setup: TALK's first snapshot after one character is empty while a
later caret read is 1; the next snapshot contains the character. `tacli ui fill`
waits for exact prefix acknowledgement in batches of at most four characters.
The engine ring holds at most 29 queued entries; a long direct character batch
can overflow it. A short read is not enough to distinguish validation from
unprocessed input. Snapshots also publish `edit_index` and `caret` from the
inline main block on its owning game thread. `focus` remains the panel's
default-focus name; it is not the active editor. A fill keeps an already active
editor and acknowledges a changed edit index before sending keys, because
clicking the active field resets its character ring.

### 2.6 Slider — `id 4`

The corpus has no `GUI3IDControl` or `GUI4IDControl` — `tamem_ghidra.h` defines
`GUI0/1/2/5/6/9` only — but the TDF reader and writer pin every field exactly.

| Off | Field | TDF key | Evidence |
|---|---|---|---|
| `+0x136` | `range` (`i16`) | `range` | [BINARY-VERIFIED] `0x4AE191` |
| `+0x13C` | `thick` (`i32`) | `thick` | [BINARY-VERIFIED] `0x4AE1A3` |
| `+0x140` | **`knobpos` (`i16`) — the value** | `knobpos` | [BINARY-VERIFIED] `0x4AE1B8` |
| `+0x142` | `knobsize` (`i16`) | `knobsize` | [BINARY-VERIFIED] `0x4AE1DE` |

Read the slider parser at `0x4AE170` and the writer at `0x4AE050`; they agree in both
directions. **Neither of the two offsets previously guessed was the value**: `+0x136` is
`range` and `+0x142` is `knobsize`. `GUI_SliderUpdate 0x4A3EF0` touching them is the
scrollbar doing arithmetic, not storing a position.

**`knobpos` is a pixel offset; the *value* is derived from it.** The engine's own pair:

```c
int  GUI_SliderGetValue(g)        /* 0x45BA20 */ { return g->knobpos * g->thick / (g->range - 1); }   /* truncates */
void GUI_SliderSetValue(g, v)     /* 0x45B9B0 */ { g->knobpos = ceil(min(v, g->thick) * (g->range - 1) / g->thick); }
```

so `value ∈ [0, thick]` is the number the game acts on and `knobpos ∈ [0, range-1]` is
where the knob sits. [BINARY-VERIFIED] **`range`, `thick` and `knobsize` are routinely
rewritten at screen-load time** — `SOUNDS`' `FXVOL` gets `thick = 64` at `0x45DEF2`,
`SHARE`'s sliders get `range` and `knobsize` recomputed from the gadget's own width and
height at `0x49378C` — so none of them may be taken from the `.GUI` file. Live on
`SOUNDS`, `FXVOL` reads `range=89 thick=64` against the file's `range=107 thick=26`.
[LIVE]

### 2.6.1 Driving a slider

`Slider_HandleMouse 0x4A4170` is the actuator. Orientation is **`attribs & 1`** — set is
horizontal, clear is vertical — never width versus height; `attribs & 0x10`, or a
non-zero byte at `+0x157`, makes it ignore the mouse entirely (`0x4A41A0`, `0x4A41A9`).
The knob rect is `x + knobpos + 1` wide by `knobsize` when horizontal, and
`y + knobpos + **2**` when vertical (`0x4A2407` / `0x4A2438` — the 1/2 asymmetry is
real). Two gestures, and only two:

- **Press on the knob and move** → `knobpos = knobpos_at_grab + (mouse_now −
  mouse_at_grab)` along the live axis (`0x4A422C`), clamped to `[0, range-1]`. One pixel
  per unit, no proportional mapping, and the only jump-to-position there is.
- **Press anywhere else on the track** → ±1 pixel per frame toward the cursor
  (`0x4A424A`), stopping when the knob covers it. A single click is worth exactly one
  step; there is no paging.

The press frame itself changes nothing — it only captures (`0x4A4301`) — so a gesture
posted as one batch of input leaves the engine looking at a released button and moves
nothing. It has to be spread across frames. [BINARY-VERIFIED]

A change fires the slider's own callback at `+0x144` (`0x4A42EF`), which is what makes
the value live: `FXVOL`'s (`0x45BDE0`) writes `main+0x37F0C` and reprograms the mixer,
`GAMMA`'s (`0x45BD20`) writes `main+0x37F08` and reloads the gamma ramp, `SPEEDS`'
`GAME` (`0x45C070`) writes `main+0x38A4B`. Confirmed live: `ui set FXVOL 48` then
`ui set FXVOL 7` leaves `main+0x37F0C` reading 48 and then 7. [LIVE]

**`SPEEDS`' `SCREEN` is the scroll speed** [DISASSEMBLED]. Its callback `0x45C170` (installed
at `0x45EF2E` by the page's set-up `0x45ED50`) stores `max(1, pos·thick/(range−1))` into the
byte `main+0x1434D` (`ScrollSpeed`, `0x45C20C`) and calls `0x49FA90` (`0x45C212`). Its `thick`
is **0x41 = 65** (`0x45EEBB..0x45EEC2`) and the knob shows `min(byte, 65)` (`0x45EECE`,
`0x45EED4`), so the slider writes 1..65 and only the typed command `ScrollSpeed` reaches
66..255 ([input](engine/input.html), *Fields this module owns*). The byte is snapshotted
into `0x512F71` by `0x460160` (at `0x4602B6`; called from ARMOPT's handler `0x4609B0` at
`0x460ABD` and from four shell sites, [INFERRED] as `PREFS` opens) and at `0x45CE48`. `SPEEDS`' `UNDO` (`0x45EBA7`) puts the snapshot
back at `0x45EC0A`; its `RESTORE` (`0x45EC65`) writes the default 0x20 at `0x45ECC2`, with the
speed ceiling and the live speed at 10 and the interface defaults; `SPEEDS`' handler `0x45EAD0`
saves nothing. `PREFS`' `PREV` (labelled OK, `0x45FD45`) saves every setting through `0x430F00`
at `0x45FD5F`; its `Cancel` (`0x45FD73`) restores the byte from the snapshot at `0x45FECB`.

**A slider bound to a listbox is not a value.** `0x4A3EF0` scans the panel for the
`id 2` gadget sharing the slider's `assoc`; when it finds one the slider becomes that
list's scrollbar and `Gadget_PropagateAssoc 0x4A2BE0` recomputes it from `top` — so
setting it is pointless. Drive the list instead.

TA's sliders are **scrollbars bound to a listbox by `assoc`**: `0x4A3EF0` scans the panel
for the `id 2` gadget whose `assoc` byte matches the slider's, and `0x4A3053` then writes
`knobpos = range * list.top / list.maxtop`. [BINARY-VERIFIED] Live on `SELPROV`, the
`DPLAY` list, its `SLIDER` and its two unnamed arrow buttons all carry `assoc 50`. [LIVE]

---

## 3. The type table

`0x4A9176`: `cmp eax, 0xC; ja default; jmp [eax*4 + 0x4A962C]` where `eax = id - 1`
(`0x4A9173..0x4A9175`), i.e. **valid ids are 1..13**; `id 0` falls through to the default
and is never drawn. The gadget is skipped outright if `active (+0x29)` is zero
(`0x4A915D`). [BINARY-VERIFIED]

| `id` | Branch | Handler | Type |
|---|---|---|---|
| 0 | — (default) | — | **panel/window** (`ControlsAry[0]`) |
| 1 | `0x4A91A5` | `GUI_ButtonDraw 0x4A5F40` | **button** |
| 2 | `0x4A91C7` | `GUI_ListboxBuild 0x4A1B40` | **listbox** |
| 3 | `0x4A92DF` | `0x4A4D70` | **textfield** |
| 4 | `0x4A9301` | `GUI_SliderUpdate 0x4A3EF0` | **slider / scrollbar** |
| 5 | `0x4A9345` | `GUI_LabelDraw 0x4A56B0` | **label** |
| 6 | `0x4A9367` | `0x4A4980` | surface |
| 7 | `0x4A940C` | — | **resource declaration** — never drawn; see below |
| 8–9 | `0x4A940C` | — | not drawn, and absent from the stock corpus |
| 10 | `0x4A93EB` | `0x4A4C90` | [INFERRED] |
| 11 | `0x4A9186` | `GUI_BlitToFramebuffer 0x4B0230` | picture |
| 12 | `0x4A9199` | `0x4A5E50` — **corrected 2026-09-07**: this row said `0x4A5F40` (the button handler); the table at `0x4A962C` entry 11 holds `0x4A5E50` ([engine map](exe-reverse-engineering.html), "The UI surfaces and their writers") | button-like |
| 13 | `0x4A93AB` | `GUI_TimerState 0x4A4660` | timer / animation |

**`id 6`, the surface gadget, draws one of three things** (`0x4A4980`) [DISASSEMBLED 2026-10-02]:
a frame of the GAF sequence at `+0xBE`, number `+0xC6` (`0x4A4A1A..0x4A4A31`); else the frame
pointer at `+0xC2`, stamped by `GAF_DrawTransformed 0x4C7580` over the record's rect less its last
column and row, from the frame's texels `[1, w − 1) × [1, h − 1)` (`0x4A4ABD..0x4A4B1B`) — so
a frame two texels larger, on a record one pixel larger, lands 1:1 on a box; else a fill of the
rect with the byte at `gi+0x8B9` (`0x4A4B2A..0x4A4B3F`). SKIRMISH's map preview is the `+0xC2`
case, and the screen frees that frame itself (`0x47A94A..0x47A95D`): the teardown's stage 2 frees
a gadget's `+0x2B` when its `+0xB4` bit 0 is set, a panel's `+0xC0` and the `+0xD6` of ids 7
and 8, and nothing else (`0x4A9562..0x4A95C0`). The Replays browser's minimap is a frame of its
own at `+0xC2` (`tagpu_replays.c`, THE MINIMAP).

**`id 7` is how a screen declares its fonts and button art.** It is never drawn;
instead twelve separate routines walk the gadget array counting `id == 7` records and
stop when the running ordinal equals the *consuming* gadget's `+0x28`
(`0x4A1839`, `0x4A1C9B`, `0x4A25D7`, `0x4A2ED8`, `0x4A3110`, `0x4A3864`, `0x4A3F98`,
`0x4A4DA4`, `0x4A5402`, `0x4A56F9`, `0x4A5FEF`, `0x4A71F2` — all the same loop).
So `+0x28` is not a font *number* in any absolute sense: it is an index into the
screen's own list of `id 7` gadgets. [BINARY-VERIFIED] **For a label** (`0x4A56F1..0x4A577D`,
DISASSEMBLED 2026-12-11), a match draws the text with that record's font `+0xD6` through `0x4C14F0`
in the palette index `+0x1F`, and no match draws it in the GUI font; `+0xD6` is the `.FNT` stage 1
loaded from the record's `filename` (`0x4A8EF3`, NULL when the file is missing) and the painter
takes it unchecked. Stage 1 zeroes a label's `+0x1F` (`0x4A903D`), so an ink is written after it. In the stock corpus they are
named `FONT` / `ARMFONT` / `CORFONT` and `ARMBUTT` / `CORBUTT` — 68 of them, the
third most common type. [CORPUS]

**What the stock corpus actually contains** — 1907 records across 144 `.GUI` files,
counted binary-safe (the files carry NUL padding, so a plain `grep` over a
concatenation silently drops most of them): [CORPUS]

| `id` | count | |
|---|---|---|
| 0 | 144 | one panel per file |
| 1 | 1311 | buttons |
| 2 | 40 | listboxes |
| 3 | 17 | textfields |
| 4 | 63 | sliders |
| 5 | 200 | labels |
| 6 | 54 | surfaces |
| 7 | 68 | resources |
| 12 | 10 | button-like |

Ids 8, 9, 10, 11 and 13 are handled by the dispatcher but never appear in a stock
screen.

---

## 4. Coordinates

**Gadget coordinates are panel-relative, in game space.** No scaling is involved
anywhere; the only transform is the panel origin.

```
screen = (panel.xpos + gadget.xpos, panel.ypos + gadget.ypos)
click  = screen + (width/2, height/2)
```

Where `panel` is `ControlsAry[0]`'s own rect. Measured live:

| Screen | Panel rect | Consequence |
|---|---|---|
| `MAINMENU.GUI` (and every shell menu) | `[0, 0, 640, 480]` | gadget coords *are* screen coords |
| `ARMCOM1.GUI` (in-game build panel) | `[0, 128, 128, 352]` | everything shifts down by 128 |

[LIVE] `ARMSOLAR`'s raw rect is `[0,27,64,64]`; plus the panel origin its centre is
`(32,187)`, which lands on the solar icon in a `tacli shot`. Reading the raw value as
absolute puts the click at `(32,59)` — inside the minimap, where it does nothing. This
was the one thing the static reading got wrong, and only a pixel cross-check caught it:
`0x49FD20` subtracts the *gadget's* xpos/ypos from the cursor block, which is true but
says nothing about the panel term.

The claim still holds that no *scaling* is needed. Both confirmations of the shared
space stand:

1. `0x49FD20(GUIInfo*, gadget*, out rect6*)` copies the cursor block from `gi+0x3C` and
   subtracts the gadget's `xpos`/`ypos` — gadget and pointer share one space.
   [BINARY-VERIFIED]
2. `resolution.md` puts the in-game view rect at `{128,32,639,447}` for 640x480, i.e.
   the left **128 px is the side panel** — exactly the `ARMCOM1` panel width measured
   above, and exactly the strip Total Mayhem's 2x6 grid of 64x64 build gadgets tiles
   (`deep-total-mayhem.md`).

The injected-click path takes the same space: `tagpu_shield.c:242` clamps to
`g_ddraw.width/height` with the comment *"the game expects game-space coordinates in
lParam"*.

**The front end is atom-locked to 640x480 regardless of `--res`** (`resolution.md` §3)
while the in-game panel uses the requested mode — confirmed live: `MAINMENU.GUI` reports
a 640x480 surface in an instance launched at 1024x768, and `ARMCOM1.GUI` reports
1024x768. A snapshot must print the surface size so the two are never confused.

## 5. Engine helpers — oracles and models

| VA | Signature (verified) | Use to us |
|---|---|---|
| `0x49FE60` | `stdcall int GUI_FindGadgetByName(GUI0IDControl* ctrls, const char* name)` → index or `-1`; `ret 8` | The name→index rule. **A substring search, case-sensitive**: records 1..`[ctrls+0xB6]` in order, each name the haystack of `strstr(record name, name)` (`0x4E49B0`, a byte compare), the first match wins (`0x49FE7D..0x49FEA2`). So `"STOP"` finds the first gadget whose name contains STOP, and the in-game orders menu arms reclaim for any gadget whose name contains RECLAIM by the same test (`0x419F56`). [DISASSEMBLED 2026-10-26] |
| `0x4AB060` | `stdcall BOOL IsOnTop(GUIInfo*, const char* name)`; `ret 8` | "Am I on screen X" — the breadcrumb/`wait --gui` semantic |
| `0x4A9660` | `stdcall void GUI_Pop(GUIInfo*)` | Why the stack is a stack |
| `0x49FD20` | `stdcall void ToGadgetLocal(GUIInfo*, gadget*, rect6* out)`; `ret 0xC` | Proves the coordinate space |
| `0x4A0BF0` | `GUIGADGET_SetText(GUIInfo*, const char* name, …)` | The direct-write `fill` we deliberately did **not** take |
| `0x4A6A40` | `stdcall void(GUIInfo*, int idx)`; clears `status_init` on every `id==1` gadget sharing `assoc`, redrawing each | TA's radio-group reset — why clicking one button silently clears another |
| `0x4B6AF0` | `stdcall char* NthEntry(char* buf, int n)`; `ret 8` | Walks a flat blob counting `\0`/`\n` — the whole of "listbox items" (§2.4) |
| `0x4A32A0` | `stdcall void SetListText(GUIInfo*, const char* name, char* blob, int count)`; `ret 0x14` | Sets `+0xC2`/`+0xC0` and `attribs |= 0x10`; puts the top `+0xBC` and the selection `+0xBA` back to 0 (`0x4A33C7`, `0x4A33CE`) and calls no selection callback [DISASSEMBLED 2026-10-02] |
| `0x4A35A0` | `stdcall void SetListEntries(GUIInfo*, const char* name, void* recs, int count)`; `ret 0x10` | The picture flavour: `+0xC6`, `attribs |= 0x80` |
| `0x4A3EF0` | `stdcall void GUI_SliderUpdate(GUIInfo*, int idx)` | Finds the listbox with the slider's `assoc` and writes `knobpos` |
| `0x4B7F30` | `stdcall glyph* GetGlyph(font*, int ch)`; `ret 8` | Row pitch, via glyph `'I'` height at `+0x02` |
| `0x4AD350` / `0x4AD2xx` | `GUI_ParseCommonFields` / its serializer | Where `help` is written and then zeroed (§7) |
| `0x4AE170` / `0x4AE050` | slider TDF reader / writer | Pins `range`/`thick`/`knobpos`/`knobsize` (§2.6) |
| `0x495010` | `void ToggleTabMenu(void)` | What `Tab` reaches in game (§9) |
| `0x4A4170` | `Slider_HandleMouse(ctx, idx)` | The only way a slider moves (§2.6.1) |
| `0x45BA20` / `0x45B9B0` | `GUI_SliderGetValue` / `SetValue` | pixels ⇄ value (§2.6) |
| `0x4A3780` | `Listbox_HandleMouse(ctx, idx, ?)` | Click-to-select, drag auto-scroll |
| `0x4A2BE0` | `Gadget_PropagateAssoc(ctx, idx)` | Syncs everything sharing an `assoc` |
| `0x4A9830` / `0x4A99C0` | `List_SelectPrev` / `Next` | ±1 row — the arrow keys (§2.4.1) |
| `0x4A9B90` | `GUI_HandleKey(ctx, key)` | Key dispatch; focus is `[guiobj+0x20]` |
| `0x4A8663` | arrow synthesis inside `0x4A81E0` | Where the unnamed scroll arrows come from |
| `0x495860` | `ApplySelectUnitMenu` — presses gadget `"STOP"` (`0x502714`) on the top GUI | Confirms in-game order buttons are ordinary named gadgets |

`main+0x37EA0` holds the name of the expected in-game screen. [BINARY-VERIFIED]

---

## 6. The screen inventory

Every `.GUI` the binary can load, from its string table — this is the complete navigable
surface. [BINARY-VERIFIED, strings]

**Front end:** `MAINMENU` `SINGLE` `NEWGAME` `SKIRMISH` `SELMAP` `VIEWMAP` `LOADGAME`
`SAVELIST` `LOADLIST` `MSNBRIEF` `BRIEFING` `ENDMSN` `LOGOSEL` `STARTOPT` `RESTRICT2`
**Options:** `PREFS` `VISUALS` `SELVMODE` `VISUALRT` `SOUNDSRT` `MUSICRT` `SPEEDS`
`SPEEDSRT` `CONTROL` `ARMOPT` `GAMEOPTIONS`
**Multiplayer:** `NEWMULTI` `TCP` `SERIAL` `MODEM` `SELGAME` `SELPROV` `LOUNGE2`
`ENDMULTI` `ALLIES` `SHARE` `TALK` `TALK2` `REPORT` `TIMEOUT`
**Dialogs:** `MSGBOX` `YESORNO` `CONFIRM` `CHOICE3` `INPUT` `FILEREQ` `NOTEXIST`
`CDCHECK` `EXITMENU` `RESTART` `HELP`
**In game:** `%sMAIN2.GUI` (`0x509570`, used at `0x497BA4`) · `%sGEN.GUI` (`0x50282C`) ·
`BUILDER.GUI` (`0x502844`) · `TABMENU` · `UNITINFOx`

SKIRMISH's handler, its seat button `Player<N>` and its Difficulty gadget are mapped in
[the GUI](engine/ui.html), *The SKIRMISH screen's handler `0x47AE60`*.

**Build pages are `<UNITNAME><page>.GUI`** — `sprintf` at `0x41B286` with the format
`%s%d.GUI` (`0x502838`), the `%s` being a unit-name buffer built immediately above. So a
builder's menu is per-unit and paged, and page *n+1*'s gadgets live in a **file that is
not loaded** while page *n* is up. [BINARY-VERIFIED]

---

## 7. `help` is parsed and then wiped, and what shows it

`help` really is `char[128] @ +0x33` — both the reader (`0x4AD485`) and TA's own
serializer (`0x4AD30A`) name that offset — but **the value from the `.GUI` never
survives loading**. `GUI_ParseCommonFields` reads it and then zeroes the field before
running it through the string table:

```asm
4ad485  lea ebp,[esi+0x33]          ; dest = gadget->help
4ad496  call 0x4C48C0               ; TdfGetString(dest, "help", 0x80, "")
4ad4a9  rep stos DWORD [edi],eax    ; edi = ebp, ecx = 0x20 -> 128 bytes of zero
4ad4ad  call 0x4C5740               ; Translate(dest) — on the buffer just cleared
4ad4b4  call 0x4E4760               ; strncpy(dest, result, 0x80)
```

`0x4C5740` is a binary search over the translation table at `ds:0x51FDB8` that returns
its argument unchanged when the table is absent, so the net effect is an empty string
either way. [BINARY-VERIFIED]

That matches the corpus and the live reads exactly. Of the 615 gadgets in the stock
`.GUI` files that declare a `help` key at all, only 11 give it a value — one on `SKIRMISH.GUI` (`Difficulty`,
*"Adjust skirmish difficulty."*) and ten on `SELGAME.GUI` [CORPUS] — and reading
`Difficulty`'s `+0x33` on a live SKIRMISH screen returns 128 zero bytes. [LIVE]

**Some screens write `help` at runtime, and those do read back.** `0x47A519` and its
neighbours `strncpy` a translated sentence into `gadget->help` while setting the
gadget's stage, for `SKIRMISH.GUI`'s toggles. Live on SKIRMISH: [LIVE]

| Gadget | `text` | `help` |
|---|---|---|
| `StartLocation` | `Fixed` | `Commanders are randomly placed on the battle field.` |
| `CommanderDeath` | `Game ends` | `Game ends when commander is destroyed.` |
| `Difficulty` | `Easy` | *(empty)* |

So a reader should keep reporting `help`: it is empty far more often than not, but when
it is populated it is real. Note `StartLocation`'s help describes the *other* stage —
observed, not explained.

**What shows it: the gadget named `HELPTEXT`** [DISASSEMBLED 2026-12-11, `0x4AA573..0x4AA654`;
MEASURED on the in-game panel]. Whenever the hovered gadget (`gi+0x68`, the last active one in
file order holding the pointer) changes, the pump looks on the top screen for a gadget whose name is
exactly `HELPTEXT` (16 bytes, the string at `0x5098C4`) and copies the hovered gadget's `+0x33`,
through Translate, into its text `+0xB6`, or the empty string (`0x5119B8`) with nothing hovered, and
sets `gi+0xCCA` for the redraw. The copy is the string's own length (`0x4AA632..0x4AA648`), so a help
string written at run time must end inside its 128 bytes. A screen without that gadget shows nothing, which is
every in-game stock panel. The Impure options panel has one ([settings](modules/settings.html), *The
in-game panel*) and writes every record's `+0x33` after the load, since the `.GUI`'s value does not
survive it.

## 7.1 `grayedout` is used, and is not the same as `active`

`grayedout (u16 @ +0x13C, bit 0 — see §2.3)` on a button is set by 58 gadgets across 24 stock `.GUI` files
— every one of them a **builder's** build page (`ARMLAB1`, `ARMVP1`, `ARMSY1`,
`ARMSILO1`, `ARMAMD1`, their CORE twins…), plus `LOUNGE2`. [CORPUS] The commander's own
pages (`ARMCOM1/2`) declare none, which is why the first live pass — which only ever
selected a commander — never saw the flag set.

Building an `ARMLAB` and selecting it settles it: [LIVE]

```
gui ARMLAB1.GUI    9  button  IGPATCH    grayed
                  15  button  ARMATTACK  grayed
                  16  button  ARMDEFEND  grayed
                  17  button  ARMBLAST   grayed
```

`IGPATCH` reads `active=1, grayed=1` — so TA expresses unavailability **both** ways and
an actionability check needs both tests. `SINGLE.GUI`'s `AnyMsn` is the `active=0` case.

## 8. What the first live run settled

[LIVE, 2026-09-01, instance launched at 1024x768]

- **The in-game screen is a stack, and the build menu is pushed onto it.** With nothing
  selected the top GUI is `ARMMAIN2.GUI` — three labels (`KILLS`, `LOSSES`,
  `TOTALUNITS`), no buttons. Selecting a builder pushes `ARMCOM1.GUI` on top of it, and
  the breadcrumb reads `under: ARMMAIN2.GUI`. So "top GUI's gadgets + names beneath" is
  the right model for in-game as well as for menus.
- **Build gadgets are named after the buildable unit**: `ARMSOLAR`, `ARMWIN`,
  `ARMESTOR`, `ARMMSTOR`, `ARMMEX`, `ARMMAKR` on page 1; `ARMLAB`, `ARMVP`, `ARMAP`,
  `ARMSY` on page 2.
- **Order buttons live in the same GUI** as the build grid: `ARMMOVE`, `ARMSTOP`,
  `ARMPATROL`, `ARMATTACK`, `ARMDEFEND`, `ARMBLAST`, with quickkeys `m s p a g d`, plus
  the two tabs `ARMORDERS` / `ARMBUILD`.
- **The pagers are `ARMPREV` / `ARMNEXT`**, and clicking one swaps the whole screen
  (`ARMCOM1.GUI -> ARMCOM2.GUI`), which is why the page number can be read off the
  screen name but the page *total* cannot: page 3 is a file that is not loaded.
- **`%sMAIN2.GUI` ends in a digit** and is not a build page — page detection has to
  exclude it by name.
- **A build button changes no GUI state.** Clicking `ARMSOLAR` leaves the screen, the
  stage and `UIChange_f` alone; what moves is the cursor-mode byte `main+0x2CC3`
  (`1 -> 14`), and the engine draws a placement footprint. Absence of a GUI-visible
  consequence is normal for this class of gadget, not a failed click.
- Placement itself is **left**-click; a right-click cancels the mode
  (`14 -> 1`). The footprint box draws red on an invalid site, which is what a
  refused placement looks like.

## 9. What the second live run settled

[LIVE, 2026-09-01, second pass — the run that closed phase C]

- **The in-game menu is `Tab`.** The key dispatcher at `0x495E90` indexes a byte table at
  `0x496694` with `key - 9`; `VK_TAB` maps to case 0, which reaches the TABMENU toggle at
  `0x495010`. [BINARY-VERIFIED] Live it pushes **`ARMOPT.GUI`** (`GAME OPTIONS`) with
  `SAVEGAME` / `LOADGAME` / `PREFS` / `MISSION` / `HELP` / `EXIT` / `OK`, over
  `ARMMAIN2.GUI`. `Esc` does nothing in game, held or tapped.
- **`SAVEGAME` and `LOADGAME` both open `LOADGAME.GUI`** — one screen with the listbox
  `GAMES`, the scrollbar `SLIDER`, the textfield `GAMENAME` and `LOAD` / `CANCEL` /
  `DELETE`. It is the only screen reachable without multiplayer that carries all three
  deferred surfaces at once, which makes it the test bed for them.
  `SAVEGAME.GUI`, `OPTION.GUI` and `CMENU.GUI` ship in `totala1.hpi` but
  **no string in the exe names them** — they are dead files, and reading them as the live
  save UI wastes a session. `SAVELIST.GUI` is named (`0x505F64`), but by the unit-restrictions
  screen `RESTRICT2.GUI`'s `Save` button (`0x44B990`, from `0x44C5D9`), not by the save game
  (exe map, *A level starts paused*) [DISASSEMBLED 2026-10-26]. The same is true of `SELCAMP` / `SELCAMPX` / `NEWCAMP` /
  `MISSION` / `MISSIONX` / `SIDESEL` / `SELSIDE` / `METAL` / `ENERGY` / `GAMMA`: the
  campaign screen this binary loads is `NEWGAME.GUI`, and the gamma slider lives in
  `VISUALS.GUI`. Check a `.GUI` name against the exe's string table before spending a
  session trying to reach it. [BINARY-VERIFIED, strings]
- **Textfields validate their own content.** `GAMENAME` (`maxchars=20`) keeps letters,
  digits, space and `_`, and silently drops `- . , ! # @`. `ui fill` waits for exact
  prefix acknowledgement; a differing result requires checking focus and validation.
  One early snapshot can also precede an edit (§2.5).
- **A held modifier bleeds across a batch.** The shield holds `shift` for 150 ms because
  TA polls it, so a `shift+c` token in a `fill` batch capitalises every character behind
  it — `Claude` arrived as `CLAUDE`. Typing through the `char:` (WM_CHAR) token instead
  carries no modifier state and round-trips exactly, mixed case included.
- **Only clicking `SELECT` on `SELPROV` crashes**, not touching its list. Moving the
  `DPLAY` selection by clicking a row (`#0 -> #2 -> #1`) is safe and the screen keeps
  working; the null call in `ErrorLog.txt` comes from the provider handshake behind the
  `SELECT` button. That is the difference between reading the providers and using one.
- **`assoc` binds a scrollbar to its list.** `SELPROV`'s `DPLAY`, `SLIDER` and its two
  unnamed arrow buttons all carry `assoc 50`; `LOADGAME`'s carry `assoc 1`.

---

## 10. The gadget ART, and the recesses that are the layout  [MEASURED 2026-09-09]

§2–§4 say where a gadget record lives and what its fields mean. This section says what
the engine *draws* for one, because that turned out to constrain a screen's design far
more than the record does. Everything here was read off `anims/commongui.gaf` and three
`.GUI` files pulled out of the HPI with `ta3do.Assets()`; **`tools/guiart.py` extracts
them all and re-derives every number below**, and `tools/ta-guiscreen.html` is the lab
that draws a proposed screen with them. Neither the art nor the `.GUI` files are — or
can be — tracked; the extractor writes them to a gitignored directory.

### 10.1 A screen picks its background by naming a GAF frame

`VISUALRT.GUI`'s gadget 1 is `id=12`, `name=VISUALSRT`, `(0,0) 150×352` — and
`VISUALSRT` is an entry in `commongui.gaf`. **The `name` of an `id=12` gadget is the
frame.** So a new screen chooses its panel art by naming one, and reusing a stock panel
costs nothing. [MEASURED]

**But the `id=12` gadget does not LOAD anything** [VERIFIED 2026-09-09, G18 gate 3]. The
`GUI_StageUpdateDraw` dispatch (`jmp [eax*4+0x4A95F4]`, indexed by `id`) sends only **`id 0`
and `id 11`** to the branch that builds `anims\<gadget name>.GAF` and loads it; `id 12` looks
its frame up in a bank it did not open. **The panel is the loader** — and its name is the one
`GUI_Load` stamped, i.e. the screen name — so a screen's own art is `anims\<screen>.GAF` and
an `id=12` names a frame inside it, falling back to the shared `commongui` bank. `ARMOPT.GUI`
is the clean case: its `id=12` is `OPTBG` and `anims/armopt.gaf` holds exactly `OPTBG`.
`PREFS.GUI`'s `IGOPT` comes from `commongui` while its own `prefs.gaf` holds `PREFSBG`, and
`VISUALRT` has no `anims/visualrt.gaf` at all. Full reading, and the bank layout
`0x4B8D40` walks: [engine map](exe-reverse-engineering.html) *A screen's own GAF*. The two
instructions that build the path are **`0x4A8537`** (`strncpy` of `ControlsAry[0].name` into
`anims\…`) and **`0x4A8565`** (the extension), so the name that decides the file is the one
`GUI_Load` stamped and nothing else. [VERIFIED 2026-09-11]

**`GUI_Load`'s flag `0x200` is MERGE, and a merged file is not a screen of its own**
[VERIFIED 2026-09-11]. `0x4AAA2F` branches on it; `0x4AAA31` then parses the file straight into
the tail of the CURRENT top screen's array (`edi = gi->TheActive_GUIMEM`,
`ebp = ctrls + (count+1)*0x15B`), sums the counts into `ctrls+0xB6` (`0x4AABE6`), skips the
stack push entirely (`0x4AAC54`) and stamps the LOADED file's name over `ControlsAry[0].name`
(`0x4AAC98`). That is how `0x45E5E0` composes the front end's option screens: STARTOPT.GUI is
pushed with flags `0x80`, then VISUALS.GUI is merged into it with `0x200`, so the one
GUIMEMSTRUCT `tacli ui` reports as `VISUALS.GUI` holds STARTOPT's tabs **and** the visual rows.

The panel itself is `id=0` at `xpos=128 ypos=128`, `150×352` — over the world, hard
against the side panel, which is the rect every in-game options screen uses.

### 10.2 The stage button: `text` is pipe-separated, and the art has one frame per stage

A button with `stages > 0` carries **every stage label in one string**, separated by
`|` — `VISUALRT`'s `SHADING` is `text=Off|On; stages=2;`. The art is
`commongui.stagebuttnN`, 120×20, and its frame list is: [MEASURED, over all four entries]

| frame | what it is |
|---|---|
| `0 .. N−1` | stage 0..N−1, **that bar lit green**, left to right |
| `N` | every bar dark |
| `N+1` | pressed — body luminance 196 against 161 |
| `N+2` | greyed out — 112, which is what `grayedout` (§7.1) renders as |

`stagebuttn2/3/4` carry 2/3/4 bars. **`stagebuttn1` also carries two bars, but paints
stage 0 RED and stage 1 green** — the on/off variant, where `stagebuttn2` is the neutral
two-choice one. **ANSWERED 2026-09-09 (G18 gate 3): a `stages=2` button with
`texturenumber=0` gets `stagebuttn1`, the red/green plate** — read straight off the
render-options screen, whose two-stage rows show a red bar at stage 0 and a green one at
stage 1 while its `stages=3` and `stages=4` rows are green throughout. What selects
`stagebuttn2` instead is still unmeasured; `texturenumber` remains the suspect and the
screen that would settle it has to carry a non-zero one.

**There is no `stagebuttn5` or `6` — but a button with more than four stages still works, and
this note used to say it could not.** [CORRECTED 2026-09-15, from the disassembly, after a
landing review challenged it.] The art index is **clamped before the name is built**:

```
4a7ff9:  mov   al,[ebp+0x136]        ; stages
4a7fff:  test  al,al
4a8001:  je    0x4a8052              ; 0 stages -> a different name entirely
4a8003:  cmp   al,0x4
4a8005:  jae   0x4a800e
4a8007:  and   eax,0xff              ; 1..3 -> that many
4a800c:  jmp   0x4a8013
4a800e:  mov   eax,0x4               ; 4 OR MORE -> four
4a8013:  push  eax
4a8018:  push  0x5098f8              ; "stagebuttn%d"
4a801e:  call  0x4e42b0              ; sprintf
4a802f:  call  0x4b8d40              ; GAF find
```

So a five-stage row draws `stagebuttn4` — four bars for five stages, which is a wrong bar count
and a correct caption, not a missing picture. **The shipped `UI scale` row has carried six
stages since G18f**, which is the same fact from the other end and is what should have caught
this the first time. Paging with `commongui.armprev` / `armnext` (45×17, three frames: normal,
pressed, greyed) is still the right answer when the *list* is long; it is not forced at five.

**A `stages=1` button is rewritten to 2** at `0x4A803C` — `cmp al,1; jne` past
`mov byte [ebp+0x136],2` and `or ah,0x40` into the flags at `[ebp+0x1b]` — so a row emitted with
one stage gains a second, captionless one. Grey it (the engine skips the advance on a greyed
gadget, `0x4AA36A`) rather than relying on the stage count to keep it inert; G19b's
"(not listed yet)" row is the case in the tree.

**The 120×20 IS THE DRAWN SIZE, whatever `w` the gadget carries, and the caption is clipped to
the PLATE and not to the gadget** [MEASURED 2026-09-15, building that row]. A device name is
about 23 characters ("NVIDIA GeForce RTX 4070") and a `VCOL_W` row shows about thirteen, so the
row was given the front-end panel's full 255 px as a footer spanning both columns. It changed
nothing: the same 120-px plate was drawn at the same place and the same `NVIDIA GeForce` was
clipped with the stage bars over its tail. **A caption that does not fit cannot be made to fit by
widening the gadget** — the text has to be shortened instead. What `tagpu_menu.c` does is drop
the longest leading run of whole words that *every* listed device shares, which is exactly the
text that distinguishes none of them (two NVIDIA cards plate as `RTX 4070` and `RTX 3060` rather
than as `NVIDIA GeForce` twice).

Other shared controls in the same GAF: `checkbox` (16×16, four frames — a dark and a lit
green lamp, twice), `sliders` (20 frames: a vertical knob 0–2, thin track pieces 3–5,
up/down arrows 6–9, **the horizontal knob 10–12**, small boxes 13–15, left/right arrows
16–19), `listbox` (16×16 × 9 — a nine-slice frame), `textinput` (16×32 × 3).

### 10.3 Panel art: the recesses ARE the layout

A runtime options panel paints dark inset bands, and **every VISUALRT gadget sits in
one**. Measured over `x = 13..133`: [MEASURED]

| frame | recesses | `h ≥ 20` | at |
|---|---|---|---|
| `commongui.visualsrt` | 6 | 5 | y=23 h16 · 63 · 107 · 151 · 268 · 303 |
| `commongui.soundsrt` | 6 | 5 | y=23 · 67 h16 · 107 · 151 · 268 · 303 |
| `commongui.musicrt` | 8 | 5 | y=23 · 67 h16 · 107 · 151 h15 · 175 h15 · 201 · 268 · 303 |
| `commongui.speedsrt` | 8 | 4 | y=23 h16 · 62 h16 · 100 · 142 h16 · 180 h16 · 218 · 268 · 303 |
| `commongui.igopt` | 6 | 6 (h33) | y=20 · 62 · 104 · 146 · 247 · 289 |

`VISUALRT.GUI` fills `visualsrt` exactly: `GAMMA` (`id=4` slider, `(13,24) 120×16`) in the
h16 recess, `SHADING` / `ANTI` / `BSHADOWS` (`id=1 stages=2`, `120×20`) in the next three,
`RESTORE` / `UNDO` (`stages=0`) in the last two. All at `x=13 w=120`; each `id=5` label
sits **16 px above** its control. So a stock runtime screen is **four option slots and two
action slots** — the art sets that, not the record.

**That is the stock file; the patch ships its own.** With the settings store owning the
engine's Visuals options ([renderers](renderers.html) §2.10b), `impure-patch.ufo` carries a
`impure/visualrt.gui` and an `anims/visualrt.gaf` of its own, and GUI_Load is pointed at that
folder for this name ([GPU status](gpu-status.html) §2.12, the redirect at `0x4AA99F`), so it
replaces the stock file and a mod's alike.
It keeps `GAMMA`, `RESTORE` and `UNDO` under their stock names and at their stock rects —
`0x45E5E0`'s seeding looks `GAMMA` up with a lookup that is fatal on a miss (`0x4A0200`,
"Error in GUI layout"), and so does the slider's own callback `0x45BD20` — drops the three
toggles, and puts a caption pointing at the cog in the freed recesses. Its `id=12` is
`VRTBG`, a frame of its own GAF with the three recesses the kept gadgets need, since
`visualsrt`'s six would show three empty bands. `tagpu_menu.c`, `build_visualrt_gui`.

`PREFS.GUI` is the same story one level up: `128×354` at `(0,126)`, art `IGOPT`, six
`96×31` buttons at y=24/66/108/150/251/293 — `SOUND`, `MUSIC`, `INTERFACE` (named
`SPEEDS`), `VISUALS`, `OK` (named `PREV`), `Cancel`. **All six recesses are used.**

`ARMOPT.GUI` (the Tab menu) is `128×352` at `(0,128)`, art `OPTBG`, seven `96×31` buttons
at y=22/64/105/147/189/231/291: `LOADGAME`, `SAVEGAME`, `PREFS` (“Options”), `MISSION`
(“Briefing”), `HELP`, `EXIT`, `OK` (“Resume”). **There is a gap between Exit (y=231 h=31)
and Resume (y=291); whether `OPTBG` paints a recess there is [OPEN]** — that frame is not
in `commongui.gaf`.

**The consequence for anything new:** a screen needing more than five `h20` rows has no
stock panel to sit on, and adding an entry point to `PREFS` has no free recess. Both need
art drawn for it. `tools/guiart.py` splices a seven-recess panel out of `visualsrt`'s own
pixels so the lab can show the layout, but that output is a derivative of the game's art
and exists only to be looked at.

**How a screen of ours does it.** The in-game panel's records get frames and sequences of the DLL's
own after stage 1, which no archive holds: `+0xB8` of an `id=12`, `+0x2F`, `+0x13B`, `+0x17` and
`+0x19` of an `id=1` ([settings](modules/settings.html), *The in-game panel*). Stage 1 writes those
fields from the art it finds and the teardown frees none of them, so the write stands until the
next stage 1. The frames are raw 8bpp (`+9 == 0`) with a real pointer at `+0x10`, composed from the
player's own install, so nothing of the game's ships. The two front-end screens still carry a drawn
frame each in their own GAF.
A panel with no `id=12` at all gets the engine's own composed dialog ground instead — which
is what `MSGBOX`/`YESORNO`/`EXITMENU` are, and what the screen looked like before its `id=12`
existed.

---

## Appendix — addresses

### Functions
```
0x41B286  sprintf "%s%d.GUI"      build page name
0x491D70  UpdateIngameGUI         pop until main+0x37EA0 on top
0x495860  ApplySelectUnitMenu     presses "STOP"
0x497BA4  uses "%sMAIN2.GUI"
0x49FD20  ToGadgetLocal           screen point -> gadget-local
0x49FE60  GUI_FindGadgetByName    (ctrls, name) -> idx | -1
0x4A0BF0  GUIGADGET_SetText
0x4A1B40  GUI_ListboxBuild        id 2 handler
0x4A3EF0  GUI_SliderUpdate        id 4 handler
0x4A4660  GUI_TimerState          id 13 handler
0x4A4980  surface handler         id 6
0x4A4D70  textfield handler       id 3
0x4A56B0  GUI_LabelDraw           id 5
0x4A5F40  GUI_ButtonDraw          id 1, id 12
0x4A6A40  assoc radio-group reset
0x4A81E0  GUI_StageUpdateDraw
0x4A9176  type switch (id-1)
0x4A9660  GUI_Pop
0x4AA8F0  GUI_LoadAndParse
0x4AB060  GUICONTROL_IsOnTop
0x4AD350  GUI_ParseCommonFields
0x4B0230  GUI_BlitToFramebuffer   id 11
0x4B6AF0  NthEntry(buf, n)        listbox item locator, \0/\n separated
0x4A32A0  SetListText             blob flavour  (+0xC2/+0xC0, attribs|0x10)
0x4A35A0  SetListEntries          picture flavour (+0xC6,   attribs|0x80)
0x4AE050  slider TDF writer
0x4AE170  slider TDF reader
0x4B7F30  GetGlyph(font, ch)
0x495010  ToggleTabMenu           what Tab reaches in game
0x495E90  in-game key dispatcher  byte table 0x496694, jump table 0x4965F4
0x47A519  runtime help writer     SKIRMISH toggles
0x4A4170  Slider_HandleMouse      drag on the knob, +-1px on the track
0x45BA20  GUI_SliderGetValue      knobpos*thick/(range-1), truncating
0x45B9B0  GUI_SliderSetValue      the ceil inverse
0x4A3780  Listbox_HandleMouse     click-to-select + drag auto-scroll
0x4A2BE0  Gadget_PropagateAssoc   slider <-> list, radio groups
0x4A9830  List_SelectPrev         up arrow, -1 row
0x4A99C0  List_SelectNext         down arrow, +1 row
0x4A9B90  GUI_HandleKey           table 0x4A9EE0 -> jumps 0x4A9EBC
0x4A8663  scroll-arrow synthesis  inside GUI_StageUpdateDraw
0x4C1DA9  VK_UP -> 0xF5           TA's internal arrow codes are 0xF4..0xF7
```

### Data
```
0x511DE8  main (TAdynmemStruct*)
main+0x519   GUIInfo desktopGUI
main+0x531   GUIInfo.TheActive_GUIMEM
main+0x555   GUIInfo cursor/rect block
main+0x579   GUIInfo.UIChange_f
main+0x37EA0 expected in-game screen name
0x4A962C  gadget type jump table, 13 entries
0x502714  "STOP"      0x502838  "%s%d.GUI"    0x50282C  "%sGEN.GUI"
0x502844  "BUILDER.GUI"          0x509570  "%sMAIN2.GUI"
```

### Record offsets at a glance
```
stride 0x15B, pack(1); gadget i at ControlsAry + i*0x15B
common: id +00  assoc +01  name +02[16]  xpos +13  ypos +15  width +17  height +19
        attribs +1B  active +29  help +33[128]
panel:  totalgadgets +B6  crdefault +CC[16]  escdefault +DC[16]  defaultfocus +EC[16]
button: text +B6[128]  stages +136  status_curnt +137  status_init +138  quickkey +13A
        grayedout +13C
list:   selected +BA  top +BC  maxtop +BE  count +C0  items* +C2  entries* +C6
        itemheight +DA   (text flavour iff attribs & 0x10; picture iff & 0xA0)
field:  text +B6[128]  maxchars +138
slider: range +136  thick +13C  knobpos +140  knobsize +142  altproc +157
        horizontal iff attribs & 1; deaf to the mouse if attribs & 0x10
        value = knobpos*thick/(range-1)   [0..thick]
arrows: synthesized id 1, assoc = slider's, attribs & 0x1800
        0x1000 = up/left (0x3400)   0x0800 = down/right (0x2C00)
```

### Data (runtime globals)
```
0x51FBA4  GUI draw context   ->+0x14 font set ->+0x0C font (glyphs at +0x28, stride 8)
0x51FDB8  translation table  (NULL => Translate() returns its argument)
```
