# JSON scenarios — a safe, text-based situation format for agent testing

*Outcome of the `/grill-me` interview, 2026-09-01. Goal: an agent drops one JSON file and
one CLI command, and lands in a **specific, reproducible in-game situation** — 200 units
fighting, a wreck of a chosen type on screen, the camera already pointing at it. Companion
references: `tacli-design.md` (the launcher/driver this extends), `gui-gadgets.md` (the
`ui` layer that replaces menu navigation), `cmdline-options.md` (the INI/registry knobs),
`file-formats.md` (asset formats), `runtime-injection.md` (hooking).*

Sources tagged `[VERIFIED]` were read this session from the vendored TADR corpus
(`vendor/TADR/src/DDraw/*`, `vendor/TADR/src/Recorder/TAMem/*`) or from this project's own
verified notes. `[CLAIMED]` = community assertion not yet A/B'd on a live instance.

---

## The one-paragraph summary

A scenario is a **strict JSON file describing a situation**, not a savegame. `tacli
scenario load` launches an instance, drives the shell menus by gadget name, waits for the
game, and then the fork **spawns the described units and features by calling the engine's
own creation functions** — the same ones TA itself uses. Nothing is ever addressed by
numeric id: units, features, orders and engine switches are all named, and the names are
resolved against the *live* game, so a mod that swaps what index 42 means cannot corrupt a
scenario. Validation happens three times (schema, catalogue, in-process) and the applier
**creates nothing at all** unless every entity resolves.

## Why not TA's own save format

TA's `.sav` is binary and index-keyed: it is fragile against exactly the mod-swap case
this format exists to survive, has never been fully reverse-engineered, and cannot express
"apply this on top of a game that is already running". Writing a JSON→`.sav` compiler
would mean re-deriving a format where every wrong field is a crash or silent corruption.
Runtime spawning rides machinery this project already owns and composes: a scenario is a
set of mutations, so an agent can stack "now add 50 more bombers" onto a live fight.

**Prior art that settles feasibility**: `vendor/TADR/src/DDraw/MultiplayerSchemaUnits.cpp`
already spawns units at runtime from a text schema in skirmish and multiplayer, resolving
unit names by scanning the live definition table. This design follows its recipe. [VERIFIED]

---

## Locked decisions

| Branch | Decision |
|---|---|
| Mechanism | **Runtime spawn from inside the fork**, calling the engine's own `UNITS_CreateUnit` / `SpawnFeatureOnMap` / `Order2Unit`. Not a `.sav` writer, not a generated `.ota` mission. |
| Menus | **No menu navigation by the agent**: `scenario load` drives `ui click SINGLE → Skirmish → Start` internally, each step auto-waiting and reporting the screen it landed on. Not an engine bypass — the Start button *is* map load, player setup and start positions, so it gets pressed rather than reimplemented. |
| File ownership | **Self-contained.** `setup` carries map, players, resolution, unit limit, switches; the entity list carries the situation. `load` = launch + apply (always a clean start); `apply` = mutate a live game, ignoring `setup`. Two verbs, two unambiguous meanings. |
| Scope | Units (type, owner, position, facing, health, nanoframe, stance, kills, fire state, stock, cloaked), features/wrecks, initial orders, player resources, camera, engine switches. **Out of v1**: projectiles, smoke, build queues, AI internal state, terrain edits — and they are a **schema error**, not a silent no-op. |
| Coordinates | **World units, one space**, exactly what `roster` / `eye` / `click` already speak: `pos: [x, y]` on the eye plane, optional `height` (default: engine snaps to terrain). No normalized space, no tile space. Out-of-map is a validation error. |
| Facing | **Degrees, `0` = TA's own default build facing** (heading word `0x8000`, *not* `0x0000`). Omitted = engine default. |
| Bulk authoring | **`groups` (count + composition + pattern) and a flat `units` array, both.** Expansion is **seeded and deterministic**, and happens in Python — the DLL only ever sees a flat list. `scenario expand` prints it without launching. |
| Transport | **CLI compiles JSON → a private, versioned, line-oriented wire format**; the DLL scans that. The DLL never parses JSON *in* (it does write JSON *out*). This is the safety property: one testable component decides what reaches the engine. |
| Identity | **Author-chosen string handles** → ordinals at compile time → `UnitStruct*` in a spawn table at apply time. Engine indices are never the public identity (`UnitInGameIndex` is recycled on death). |
| Validation | **Three layers**: strict schema (unknown keys are errors), catalogue check against the live unit/feature/map lists, and an in-process **resolve-before-create** pass that creates nothing if anything fails. `on_error: "skip"` opts into best-effort, and it acts in **layer 3**: layer 2 downgrades to a warning and passes the name through, because only the fork can drop entities one at a time. Layer 1 stays absolute — *not a name* is not *not in this game*. |
| Timing | **Detect** the trigger in the present path (existing idiom); **apply** from a detour at **`0x4969D2`** — five position-independent bytes inside the block `0x4969CB` (TADR's `GameTickHook` address) enters — never mid-render, where the sort-grid walk lives. All entities in **one visit**, so the situation is reproducible. |
| Existing units | `setup.clear_existing` defaults **true**, removing the skirmish's starting commanders silently via `UNITS_KillUnit(u, 0)` — a scenario contains exactly what the file says. It runs over a **snapshot** taken first, and **before** the create pass, for reasons phase C measured (below). An apply that clears also restarts every seat's weapon scan (the AI object's cursor `+0x39` set to 0, as on a level's first step: [tasim calibration](modules/tasim-calibration.md), *What a reload does not reset*); one that adds to a running game (`clear_existing: false`, `tacli order`, a camera-only wire) leaves the scans where the game has them. Both are withheld in a network game and on a puppet. |
| Camera | `at` and `center_on` both mean **the centre of the window**, never the eye origin. Group targets compile to a coordinate; entity handles resolve to the unit's *actual* post-snap position. `pin` defaults false. |
| Orders | The engine's own order **names**, compiled to TA's order constants and resolved per unit through **`ScriptAction_Type2Index`** (TADR's own path). TA has **no attack-move**; the idiom for a meeting engagement is `attack` a ground position. |
| Switches | `setup.switches` name-keyed to the `SoftwareDebugMode` bits. **`shootall` defaults on** (the universal player convention); always echoed in the result. |
| Assertions | **None.** The loader guarantees the setup and reports requested-vs-actual per entity; judging the outcome is the agent's job with `roster` / `shot` / `glshot`. |
| Round trip | The schema is **designed to be dumpable** (every field readable back out of the engine); `scenario dump` is the first follow-on, not a v1 gate. |
| Tests | The compiler is pure Python and gets tests in `tools/test_tacli.py` — the harness that already caught a real bug on its first day. |

---

## The file

```json
{
  "format": "ta-scenario/1",
  "description": "200 ARM vs 200 CORE meeting engagement on the Two Continents plateau",
  "seed": 20260901,
  "on_error": "abort",

  "setup": {
    "map": "Two Continents",
    "res": "1024x768",
    "unit_limit": 500,
    "clear_existing": true,
    "switches": {"shootall": true, "noshake": true},
    "players": [
      {"slot": 0, "controller": "human", "side": "arm",  "color": 0},
      {"slot": 1, "controller": "ai",    "side": "core", "color": 1}
    ]
  },

  "groups": [
    { "id": "arm_wave", "owner": 0, "at": [2200, 1200],
      "pattern": {"kind": "grid", "cols": 20, "spacing": 40, "jitter": 6},
      "composition": [{"type": "ARMPW", "count": 150}, {"type": "ARMROCK", "count": 50}],
      "facing": 90,
      "orders": [{"cmd": "attack", "to": [3800, 1200]}] },

    { "id": "core_wave", "owner": 1, "at": [3800, 1200],
      "pattern": {"kind": "grid", "cols": 20, "spacing": 40, "jitter": 6},
      "composition": [{"type": "CORAK", "count": 200}],
      "facing": 270,
      "orders": [{"cmd": "attack", "to": [2200, 1200]}] }
  ],

  "units": [
    { "id": "hero", "type": "ARMCOM", "owner": 0, "pos": [2000, 1200],
      "facing": 90, "health": 60, "stance": "hold" }
  ],

  "features": [
    { "id": "the_wreck", "type": "armlab_dead", "pos": [3000, 1200], "facing": 45 }
  ],

  "camera": { "center_on": "the_wreck" }
}
```

**Rules that are not obvious from the example**

- **Unknown keys are a hard error.** These files are written by agents; a typo'd `"unit"`
  for `"units"` under a permissive schema yields an empty map and a lost afternoon.
- `seed` is optional and defaults to a hash of the file content, so an unseeded scenario is
  still deterministic. `expand` reports the seed it used.
- `health` is a **percentage** (mirrors `HealthPerA`); `nanoframe` is separate, for a
  half-built look, and is the percentage **built** — `40` is a 40%-complete scaffold.
  The engine's own field is the fraction *remaining*, so the applier inverts it. A unit asked for
  below 100 is created as the engine's builder creates a build site (`0x485F50` with `finished`
  0, as at `0x403D5B`), so its script's `Create` sees a build in progress — a pop-up's cover stays
  hidden, an extractor's `Activate` waits for the build to finish — and no activation or `0x12`
  is sent; the applier then writes the fraction and the health.
- `stance` is a token (`hold` / `manoeuvre` / `roam`), never a raw mask. It is the MOVEMENT
  stance: a unit on `hold` still fires at what comes in range; what keeps a unit from firing is
  `fire`.
- `kills` (0..65 535) sets the unit's kill count, which veterancy reads. It is written on the peer
  that applies the scenario only: the engine's create message carries no kills, so another peer's
  copy of the unit starts at 0.
- **The weapon keys**, each refused in a network game and on a puppet, as the calibration keys
  below are:
  - `fire` is the FIRE state, a token: `hold` (hold fire), `return` (return fire), `at_will` (fire
    at will), `+0x110` bits 20–21 = 0, 1, 2; absent, the unit keeps its def's `standingfireorder`.
    The applier writes it as Standing_FireOrder `0x403100` does: the two bits, then for `hold` and
    `return` the clear of each slot whose `+0x1B` has bit 4 (`0x48A0F0`), which at a create finds
    no target, the create having just set each slot's to none (`0x485C50`). A unit on `hold`
    neither acquires nor retaliates; on `return` it retaliates but runs no scan; on `at_will` the
    scan and Standby's search run ([units](engine/units.md), the `+0x110` row). The result's
    `units[i].fire` reads it back (0, 1, 2).
  - `stock` (0..200) is slot 0's stockpile count, the byte BuildWeapon adds to (`unit+0x1E`); 200 is
    where BuildWeapon stops. Only for a type whose slot 0 weapon is a stockpile weapon (weapon
    `+0x111` bit 28): any other is an error naming the unit. The write is followed by the stock's
    build-menu relabel `0x41C150`, as each engine writer's is. The result's `units[i].stock` reads
    it back.
- `cloaked` (`true`) gives the unit the order the stock CLOAK button gives: the applier looks up
  `CLOAK_ON` by name (`0x438760`, the string at `0x502774` the button pushes at `0x41A77E`) and
  issues it through `0x43AFC0` without Shift, after the scenario's orders. Its handler sets `+0x110`
  bit 11 only for a type that can cloak (def `+0x245` bit 13); the owner's economy pass then sets
  `+0x10E` bit 2 when it can take the type's whole `CloakCost` (def `+0x1DA`; `CloakCostMoving`,
  `+0x1DE`, for a moving unit) out of the player's current energy at once, and clears it when it
  cannot (`0x401806..0x401872`), and `0x48B090` sends that byte to the other peers (`0x11`).
  DISASSEMBLED 2026-11-15. **The seat needs that much energy stored**: ARMSPY's 210 is more than a
  Guardian's 200 of storage, and a scenario that clears the commanders has no other storage
  (`clear_existing`, above), so `allied-sight.json` gives its spy's seat an energy storage and a
  fusion plant. In a network game a unit of a player another peer controls is refused by name: its
  orders run and its cloak is paid only on its owner's machine (`0x48AEC6..0x48AECD`, `0x4017CF`),
  and the order reaches no peer. `false` or absent leaves the engine's default (`init_cloaked`).
- `orders` at group level apply to every member; a unit-level `orders` overrides. Targets
  are a coordinate (`to`) or a handle (`target`) — a unit **or a feature** (that is how a
  wreck gets reclaimed), never a group. An order whose handle names a unit that was not created
  or a feature that was not placed fails by name (`its target unit N was never created`, `its
  target feature N was never placed`) and is not issued, under `on_error: skip` too. The spawn
  `0x423C50` refuses a feature whose footprint covers an indestructible feature of the map, such
  as a metal rock ([map](engine/map.md), the `0x423C50` row): a scenario places its wrecks clear of
  them.
- **A list replaces, unless its later orders carry `queue`.** The applier issues an order
  without Shift (`shift = 0`), and `ORDERS_NewMainOrder2Unit`'s allocator then walks the unit's
  order list and destroys every entry lacking flag bit `0x4` before linking the new one, when the
  new order's own flags `+0x42` lack `0x40` (`0x43ADC0`, `0x43AE02..0x43AE59`, the test at
  `0x43AE0E..0x43AE12`; a move order's evidently do) — so of plain orders only the last takes
  effect. [BINARY-VERIFIED 2026-09-04.]
- **Queued orders: `"queue": true`** is TA's Shift. The applier issues the order with Shift, and
  `0x43ADC0` then skips the wipe and links it after the unit's last commanded node (the one marked
  `+0x42` bit `0x1000`, which it takes the mark from), or at the tail (`0x43AE5B..0x43AFB1`), so a
  plain order followed by queued ones is one queue in file order: when the head ends, the
  engine's controller starts the next. With Shift, `0x43AFC0` first walks the list for a node of
  the same action, of the same target when the order has one, and within 16 world units on x and
  z of a position the order has, and **removes that node and adds nothing** — the toggle a
  Shift-click on a waypoint makes (`0x43AFE0..0x43B087`, [orders](engine/orders.md), *The order
  module*). So `queue` is refused, by name, by `tacli` and again by the DLL's parser, unless:
  - it is not the first order of its list (it has an order to join);
  - its target is a unit handle (`"target"` naming a unit), with no `to` and no `count` — never a
    feature, a position or `buildweapon`, whose root `0x43B0B0` takes no Shift;
  - no earlier order of its list names the same target (`tacli` checks the whole list; the parser,
    which sees the wire, checks the chain back to its head without `queue`);
  - its `after` is not below the previous order's: an order issued before its predecessor would be
    wiped by the predecessor's plain issue.
  On the wire the order line ends ` queue`, after any ` after=<n>`; the parser takes it only for an
  ordinal subject and a `unit <ordinal>` target. A delayed chain reaches `0x43AFC0` in file order
  (*The delayed orders*, `tagpu_scenario.c`); an entry the watch cancels leaves the chain's later
  entries to join whatever list the unit holds.
- Every per-entity attribute (`facing`, `height`, `health`, `nanoframe`, `stance`, `kills`,
  `fire`, `stock`, `cloaked`, `orders`) may sit on a group, where it applies to every member.
- **`at` is the *centre* of a formation**, not its corner — the same thing `at` means for
  the camera, so there is one rule for the word.
- Patterns in v1: `grid`, `line`, `random` (in a rect). All seeded. A `line`'s optional
  `angle` is a **layout** direction in world degrees (`0` = +x, `90` = +y) and is
  deliberately *not* `facing`: laying units out and pointing them are two questions.
- **`null` means "unset — use the engine's default"** wherever a value may appear.
- `owner` and player `slot` use the **same numbering as `tacli --player`** — no third
  convention, and phase C measured what that numbering is: TA's own registry keys are
  `Player0Controller`..`Player9Controller` and the roster reports `own=0` for the first
  of them, so a slot **is** the engine's 0-based `Players[]` index, `0..9`. (Phase A
  bounded it `1..10` and so could not name the human seat a plain launch uses.)
  When `setup.players` is present, an `owner` outside it is an error.
- **`share_metal`, `share_energy`** on a player set its share levels as the share tick does, at
  `apply` and at `load`: the level at record `+0xE4`/`+0xE8` (at most the storage) and the bit in
  PlayerInfo `+0x97` (2 metal, 4 energy); `-1` turns sharing off. Any player this peer controls, an
  AI's too, since the auto-share runs on the peer that controls the giver; a remote player's
  (`+0x73` = 3) is refused with a log line. Nothing is broadcast, so in a network game the other
  peers' copies of the bits stay as they were. The share tick clears the controlled
  player's bits at the level's first in-play draw, so a fixture sets the controlled player's in a
  later step.
- **A skirmish seats as many players as the SKIRMISH screen's count** `main+0x38D81`, which the
  seat fill walks (engine map, *Seating a level*); its default is 4. `scenario load` sets the count
  (`NumSkirmishPlayers`) to the highest slot in `setup.players` plus one ([CLI surface](#cli-surface)). MEASURED 2026-10-06: `replay-tenseat-load.json`
  seats ten players on Core Prime Industrial Area, a ten-player map, each with its commander
  ("live with 10 units"). Before that (MEASURED 2026-09-24), with the count left at 4, the engine
  refused every unit of slots 4–9 as `player slot N is not in this game`. The count persists in the
  instance's registry store. A record that is active but was not seated at the level start
  (`+0x73` 0, so no control-group table `+0x78`) is refused as `player slot N has no seat in this
  game`: the create files every unit into its owner's groups and would fault at `0x4802DD`
  ([units](engine/units.md), the `+0x78` row).
- **A player's keys** are `slot` (required), `controller` (`human`, `ai`, `impai`, `off`; `ai`
  when absent), `side` (`arm`, `core`), `color` (0..9), `metal` and `energy` (the starting
  resources, a launch-time setting: see below) and `ally_group` (0..4), which compile to
  `--player`'s six fields in that order, `N:controller[:side[:color[:metal[:energy[:allygroup]]]]]`;
  and the apply's `share_metal`/`share_energy` (above), `ai` (`off`) and `storage` (below).
- **`ally_group`: seats with the same group start allied.** It is the skirmish key
  `Player<N>AllyGroup`, which the settings load reads into the settings entry's `+8`, 5 when the key
  is absent, and the seat fill allies two seats whose groups are equal when the other seat's
  controller is not 0 and the group is not 5, so **5 is "no group"** (DISASSEMBLED 2026-11-11:
  `0x430D03`, `0x430D3C`, `0x47A863..0x47A872`; [the simulation step](engine/sim.md), *The skirmish
  settings*). A scenario names 0..4, and **a declared player without a group is written as 5**,
  never left alone: the registry store persists across loads, so a seat left alone would inherit
  the previous scenario's alliance. A slot the scenario does not declare keeps whatever group it
  had, which matters only if a later launch seats it without declaring it. MEASURED 2026-11-11 on
  one instance: `scenarios/sensor-view.json`'s groups 1, 2, 1 gave the player records' alliance
  rows (`+0x108`) `01 00 01`, `00 01 00`, `01 00 01`; `scenarios/sensor-preview.json` loaded next,
  with no groups, gave each record its own byte only.
- Handles are `[A-Za-z0-9][A-Za-z0-9_.-]{0,31}`. An entity with no `id` gets a synthesized
  one containing `#`, which an author's cannot — so a file that names nothing is still
  reported entity by entity, with no chance of collision. Group members are
  `<group>#<n>`.
- Aliases accepted: `guard` → TA's `defend`; `maneuver` → `manoeuvre`.
- **Type names are matched case-insensitively and emitted in the game's own
  spelling.** TA's two tables disagree — units are `ARMPW`, wrecks are
  `armlab_dead` — so with a catalogue the file may write either and the wire carries
  what the engine calls it; with no catalogue the author's spelling is passed through
  untouched, because inventing a case would be inventing a name.
- Per-player unit counts are checked after expansion: over `setup.unit_limit` is an
  **error**, over the default cap of 1500 with no limit set is a **warning** (the engine
  would silently drop the rest).
- **The calibration keys** reset a level between runs of the calibration runner
  ([the calibration runner](modules/tasim-calibration.html)). Each writes engine state no other
  machine sees, so the applier refuses each in a network game and on a puppet, as an error
  naming the key that `on_error` then handles:
  - `setup.clear_features` (default `false`): every feature of the level burned through the
    engine's own BurnAll walker `0x424840`, after the unit clear and before the creates. It
    takes indestructible features and geothermal vents too, so a scenario that needs a vent
    cannot use it. The result says `"features_cleared": true`.
  - `setup.objective`: `"off"` disarms the level's end test (`0x4904B0`), so a level with no
    units runs on; `"on"` arms it again (`+0x88 = 1`, the takeover's write). A level with no
    objective is an error. The result says `"objective"`.
  - `setup.players[].ai: "off"`: the console's AI toggle on an AI seat (`0x463C60(rec, 1)`): the
    seat becomes type 1, its units keep their orders and no planner runs. Refused for a seat that
    is not an active AI seat or is the controlled one. The result's `players[s].ai` says `"off"`.
  - `setup.players[].storage: {"metal", "energy"}`: the seat's base storage, the seat setup's
    own writes (`+0x149` bit 0, `+0xE0` metal, `+0xDC` energy, the maxima raised to at least
    them). The economy pass adds it to the storage it recomputes, so a level set beside it
    survives the pass's clamp. Both numbers, 0 or more; the result's `players[s].storage` reads
    them back as `[metal, energy]`, or `null` when the apply wrote none. The engine ends a seat's
    base storage when a unit of its side's commander type dies (`0x486518`), so the applier
    writes it after the apply's own clear; a later apply whose clear kills a commander states the
    storage again.
  - **Every apply resets each listed active seat's economy-pass results** after its creates, asked by
    no key: income and expense to 0, and the storage maxima to what the next economy pass would
    compute from the seat's alive, finished units and its base storage (raised to a level the
    wire sets). The pass skips a seat with no live unit that has had one (`0x465525..0x465537`),
    so without the reset a seat emptied by a clear would carry the previous level's values into
    the next. Withheld in a network game and on a puppet, without an error (the calibration
    note, [tasim calibration](modules/tasim-calibration.md), *The seat's rates*).
  - `orders[].after` (0–255, default 0): the applier issues the order that many ticks after the
    apply, at the visit whose GameTime is the apply's plus `after`, through the same order path
    as an undelayed one. A watch cancels it if its unit (or a unit target) dies or a feature
    target's cell changes first (a unit whose death is pending, `+0x110` bit 14, counts as dead), if
    a later apply's clear kills it, if the level changes or becomes a puppet (whose state only
    the recorder writes), or, fail-closed, if GameTime
    advances by more than 1 between two visits (the game's own pacing batches up to 5 steps a
    frame, so delayed orders need the test turbo at k = 1). When the pending table empties the
    log says `scenario: delayed orders: issued N of M, refused R, cancelled K (deaths D, cleared
    C, skipped S)`, R the due orders the unit could not take. The result's `delayed` is the number pending after the apply, and `cleared_slots` lists
    the slots the apply's clear emptied.
- **The top-level `calib` object** is the calibration runner's: the scenario's kinds, metrics,
  runs, tick limit, end clauses and scoreboard area (`tools/tasim/calibref.py` validates it).
  The compiler accepts it as an object and never writes it to the wire.

## Order vocabulary

TA's own order names and the command types the fork hands the order mapper
`ScriptAction_Type2Index` `0x43F0E0` for them. The wire carries the name; the number is the
fork's. Every number is TADR's button/order table's [`TA_MemoryStructures.pas:6-21`] except
`stop`'s: TADR numbers it 1, and type 1 in the mapper is not Stop (below).

`stop`(10) `move`(2) `attack`(3) `blast`(4) `unload`(5) `load`(6) `defend`(7) `repair`(8)
`patrol`(9) `teleport`(11) `reclaim`(12) `capture`(13) `mobilebuild`(14) `buildweapon`(256)

`buildweapon` is no command of the mapper, whose types are 1–14; its 256 is the fork's own. It is
the stockpile build of slot 0's weapon, `{"cmd": "buildweapon", "count": n}` with n 1–200 and no
target, and the applier issues it as the build menu's MAKENUKE / MAKEANTI button does:
`0x43B0B0(BUILDWEAPON, unit, 0, n)` (`0x419B97..0x419BA8`), the action looked up by name through
`0x438760`, which adds n to the tail node of the unit's second list `+0x60` or appends one. The
node is BuildWeapon `0x402B70`'s, which builds into slot 0's stock up to 200, charging the unit's
ledger in steps of 5 ticks ([orders](engine/orders.md), *Which root for which order*). Only a unit
whose slot 0 weapon is a stockpile weapon takes it (BuildWeapon reads that weapon with no test);
another is `this unit cannot take that order`. Refused in a network game and on a puppet. The
result's `units[i].buildweapon` reads back what slot 0's BuildWeapon nodes still have to build
after the order, for an ordinal subject ordered at the apply. `tacli order <inst> buildweapon
count <n> --unit <idx>` gives it to a live unit.

Any order may carry `"after": n` (0–255): it is issued n ticks after the apply by the same path,
or cancelled when its unit or target goes first ([the file](#the-file), the calibration keys).

`stop` is the sidebar STOP button's own order: type 10 sends the mapper to `0x43F82C`, which looks
up the script action `"STOP"` with no test of the unit [DISASSEMBLED], the action the button
gives every selected unit through `0x43AFC0`; its handler `0x401C20` clears the unit's weapon
targets. TADR's type 1 (`BUTTON_ORDER_STOP`) is not Stop: in the mapper
it is the right click's contextual default, which with no target orders a move to the map's
corner. MEASURED 2026-10-27, an ARMCK walking on Comet Catcher: after `stop`, by `--unit` or
`--sel`, its chain is one Standby (action 41) and it does not move for 15 s, as after the button.
The button also disarms an armed build; the order does not, so an armed build stays armed
([exe-reverse-engineering](exe-reverse-engineering.html) §"STOP and ATTACK").

`teleport` is the engine's own Teleport, which no stock button issues (the order buttons' click
handler names `ATTACK` alone, [deep-total-mayhem.md](deep-total-mayhem.md)). For type 11
`ScriptAction_Type2Index` jumps (`0x43F14D`, table `0x4401EC`) to `0x43F813`, which names the
script action `"TELEPORT"` for any unit and tests nothing of its def, so no `teleporter` FBI tag
is needed. The action's handler `0x406AA0` walks every unit slot and moves each unit other than
the ordering one whose position lies inside the box its def's dwords `+0x15E..+0x172` give about
the ordering unit: to the order's position plus the unit's offset from the ordering unit, through
set-position `0x48A9F0` (`0x406BC0`, layer 1), after the teleport flare `0x471FD0` (`0x406B9F`).
It tests no alive bit and returns 5 [DISASSEMBLED]. MEASURED 2026-10-23 with
`scenarios/replay-teleport.json`: an ARMLAB ordered three times moved the four ARMPW standing
16 wu either side of its centre by exactly the order's position minus its own, in the next step, and
itself not at all (`tools/replay/fixtures.json`'s `teleport`).

`blast` is the commander's D-gun (the order panel's `ARMBLAST`, key `d`): `blast unit <n>` fires it
at that unit [MEASURED 2026-09-26, `scenarios/b7-dgun.json`]. A unit without a D-gun ignores it; it
is not self-destruct, which is `Ctrl+D` on a selected unit.

**There is no attack-move in Total Annihilation.** Units *do* fire while moving, but a
`move` order alone will not make a blob seek the enemy. Three idioms, all supported:

| Idiom | Shape | Behaviour |
|---|---|---|
| **`attack` a ground position** (recommended) | `{"cmd": "attack", "to": [x, y]}` | Units advance on the spot and engage what they meet. Closest thing to attack-move. |
| `attack` a handle | `{"cmd": "attack", "target": "enemy_king"}` | Precise and reproducible; they beeline, and stop when it dies. |
| `move` + `stance: "roam"` | | Most emergent, least explicit. |

A scenario asking for `"attack-move"` is rejected at compile time with *"no such order; TA
has none — use attack with a coordinate"*.

## Ordering units the wire did not create — `sel` and `@index`

[BUILT 2026-09-07 for `tacli order`, measured live on `one-unit` / Two Continents.]

An `order` line's first column was an ordinal, and an ordinal only names a unit this same
wire file created. That is right for a scenario and useless for "order what is already in
the game", which is what a live order verb needs. Two more subjects, both of which carry
their own answer to the identity problem the locked decisions raise:

```
order sel        move pos 1988 1716     # every unit the WATCHED player has selected
order @2         move pos 1988 1716     # the live unit in slot 2
order @2:ARMCOM  move pos 1988 1716     # ...and it had better still be an ARMCOM
order @2:ARMCOM  attack unit @251:CORCOM
```

- **`@<index>` is `UnitInGameIndex`, which is the slot in the unit array** — `unit = *(main
  +0x14357) + idx*0x118`, the same resolution `tagpu_order.c` already uses for the tracked
  and hovered units. `tacli roster` reports it as `engine_index`.
- **`:<TYPE>` is the guard the recycling makes necessary.** *Identity* above refuses engine
  indices as a public identity because the engine reuses a dead unit's slot; the guard makes
  that a caught error rather than an order to whatever moved in. The fork compares against
  `*(unit+0x92)`'s `UnitDefStruct` name (`+0x20`), case-insensitively, at the apply point —
  on the game thread, so the answer cannot go stale between the check and the order.
- **`sel` never names a slot at all.** It walks the watched player (`main+0x2A42`, **clamped to
  the ten `Players[]` slots** — the field is a byte and nothing bounds it) unit range
  `PlayerStruct+0x67..+0x6B` **inclusive**, stepping `0x118`, keeping units that are alive
  (`+0x110 & 0x10000000`), not excluded (`& 0x4000`) and selected (`& 0x10`) — the same three
  tests `CorretCursor_InGame` and our order overlay make. One `order sel` line issues to every
  one of them, and a selection at the 512 ceiling is reported **and counted as a failure**, so a
  truncated order cannot exit 0.
- **Both resolvers contain their result to the unit array**, because every pointer they return is
  handed to `ORDERS_NewMainOrder2Unit`: inside `[main+0x14357, main+0x1435B]` and on a `0x118`
  boundary. The walk that only *reads* (`tagpu_order.c`) can be looser; this one cannot.
  *[All three constraints — the player clamp, the containment and the excluded bit on the `@`
  path — are FROM REVIEW 2026-09-07, as is the bound below.]*

**`main+0x1435B` is INCLUSIVE, and the index bound must divide rather than multiply.** The
engine's own sweep at `0x48BD22` reads `add eax,0x118 / cmp eax,[main+0x1435B] / jbe`, so the
unit **at** `end` is a real unit and the array holds `(end−beg)/0x118 + 1` of them. Two
consequences, both caught in review:

- `(size_t)(idx + 1) * 0x118 > (size_t)(end − beg)` — the obvious bound — is wrong twice. It
  **wraps** at `idx ≥ 15339168` on this 32-bit build (the product exceeds 2³²), so a large index
  passed the test *and* `beg + idx*0x118` wrapped to a pointer below the array; and it refuses
  the last valid slot. `(size_t)idx > (size_t)(end − beg) / 0x118` is both overflow-free and
  correct at the end.
- The module's own `snapshot_existing` walks `u + UNIT_STRIDE <= end`, which stops one unit
  **short** of the array. Pre-existing and untouched by this landing; it means a
  `clear_existing` scenario can leave the last unit alive. Not fixed here, and recorded so it is
  not re-derived.
- Live references are resolved at **apply** time, not validate time, so the wire's static
  checks skip them; a live subject that does not resolve is one failed order with a reason,
  not a rejected file.
- **There is no `@` form for a feature target.** TA reclaims and attacks a feature through the
  map cell — `issue_orders` passes a position and a null target pointer for `feat` already —
  so a live feature is named by `pos <x> <y>` and reaches the identical engine path.

**`ScriptAction_Type2Index` refuses by writing action 0.** It returns its first argument's
buffer on every path and says "this unit cannot take that order" by storing 0 there
(`0x4401DC..0x4401E7`); action 0 is `Ready`, the descriptor with the empty name, which no command
maps to, and the engine's reaction attack tests the byte the same way (`0x43B24D`) [DISASSEMBLED].
The applier reports such an order as failed and issues nothing, an undelayed one in the result's
errors and a delayed one in the report line's `refused`. The mode-3 tests (`attack`) are in
[orders](engine/orders.md); a 2026-09-07 trial that found `capture`, `mobilebuild`, `unload`,
`blast`, `repair` and `load` all accepted on a commander with a bare position tested the
returned pointer, never the byte, so it says nothing about which of them the mapper refuses.
What the mapper accepts can still mean nothing to the unit: `issued` counts orders handed to the
engine, and the roster is the oracle. **There is no ownership check either**, by construction:
`issue_orders` passes whatever unit the subject resolved to, which is what lets a scenario
order units it spawned for another player. An order aimed at an enemy unit is accepted; whether
its AI immediately overrides it was not measured.

**Every scenario's orders against the mapper: `tools/tasim/applysweep.py`.** `plan` lists the levels it would play and what it would not; `run --dll PATH --j N` applies every `ta-scenario/1` file under `scenarios/` that carries an order once, on the level it is written for, set up as whatever plays it sets it up:

- a fixture's mid-level applies on the fixture's load at their GameTimes, with its content, LOS and unit limit as tareplay launches it;
- a calibration scenario on the arena;
- any other on its own map with its own setup's unit limit (1500 when it names none, always passed: an instance keeps the last limit any launch wrote), and with a fixture's content when its map or its types need one;
- a type the core's definitions of the stock install (`tasim_run defs`) lack needs a mod: the scenario takes the content of the first fixture whose content command installs every such type, read from the definitions of a scratch folder the command ran in. With none it is not played but named COULD NOT RUN, with the compatibility suite's setup when that plays it.

Scenarios with the same launch share a level, each applied two ticks after the one before, unless one of three things holds; then the scenario loads a level of its own:

- it turns a seat's AI off;
- it keeps what it finds (`clear_existing: false`);
- its creates would not fit. The stale-hits hold (`hit_take`, below) keeps the slots its clear frees from them, so an owner's units must fit in the limit less what the previous apply left. A scenario that does not fit even on a fresh load of its own launch (a 500-unit army on a limit of 500) is DOES NOT FIT, a failure.

The sweep follows each scenario past its last delayed order and names every refused order with its unit, command and target. An apply passes only when its result does: `ok` 1, no error, no create refused and something created. Any other is named as failed, so an `on_error: abort` that created nothing is never counted as played. It holds the run lock for the lanes it plays and runs `--j` tareplay Workers in parallel, no more than the lock's games. Its levels render with GDI and take no GPU token; `--gpu` renders them on the default renderer and takes a token a lane, and `applysweep.json` names the renderer. A scenario it flags is fixed in the scenario; a missing mod is a missing setup (exit 2).

## Engine switches

`SoftwareDebugMode`, a `u16` at `TAdynmemStruct + 0x37F2F` [VERIFIED, `tamem.h:598`],
cross-checked by this project's own work: `0x37F2F + 2 = 0x37F31`, already verified live as
the `-t` network timeout (`cmdline-options.md`). Readable today with no new code:

```bash
tools/tacli peek t1 '*0x511DE8+0x37F2F:2'
```

Bits [VERIFIED, `tamem.h:1862-1876`]:

| Name | Bit | Note |
|---|---|---|
| `drop` | `0x1` | |
| `cheats` | `0x2` | `CheatsEnabled` — try this first if a `+` command appears inert |
| `selboxes` | `0x4` | |
| `invulnfeatures` | `0x8` | **The reverse of its name**: features take damage only while it is set — the damage `0x4244B0` returns at once without it (`0x4244C2`) — and it is set in a normal game (MEASURED 2026-09-30: `0x000C` in a skirmish launched with `--defaults`). So `"invulnfeatures": false` makes features invulnerable |
| `noshake` | `0x10` | **Screen shake off — valuable for `ta-capture` frame comparison** |
| `clock` | `0x40` | |
| `doubleshot` | `0x80` | |
| `halfshot` | `0x100` | |
| `radar` | `0x200` | |
| `shootall` | `0x400` | **Default on.** The universal player command. |

`+shootall` is a **stock TA chat command**, not a TADR invention: TADR's share dialog emits
the literal string (`sharedialog.cpp:247`) and its preset button sends
`+setshareenergy 1000\r+setsharemetal 1000\r+shareall\r+shootall` (`dialog.cpp:129`).
`KeyboardHook.pas:144` toggles the **memory bit directly**, which is why a two-byte write is
an equivalent path with no chat plumbing. [VERIFIED]

Its precise effect is a measurement now, not lore. **[VERIFIED live, phase D]**
`scenarios/shootall-ab.json` is the A/B: six ARMPW on `hold` stance so they cannot walk
anywhere, an enemy CORSOLAR 130 world units away — in range, and unarmed, so it cannot
shoot back — and a second CORSOLAR far out of range so its owner still owns something and
the game keeps ticking (a player with no units is a defeat, and the applier stops). One
game, one bit, `tacli switches` between the halves:

| `shootall` | 45 seconds later |
|---|---|
| off (`0x001C`) | the Solar Collector stands, full health bar, `alive=8` |
| on (`0x041C`) | `Wreckage M:116` where it stood, `alive=7` — and every Peewee still on its spawn coordinate |

So **idle units engage an enemy *building* in range only with the bit set**: the community
meaning, confirmed, and the reason `shootall` defaults on here. `cheats` was not needed.
The engine's read site is still unfound, but the behaviour no longer waits on it.

Also exposed as a live verb on any instance, scenario or not:

```bash
tools/tacli switches t1 shootall=on noshake=on
```

---

## The engine recipe

Every call is `__stdcall` and every address is from the merged community symbol corpus
(`tools/ta_symbols.txt`, provenance in `ta_symbols_sources.tsv`).

| Step | Call / field | Address | Notes |
|---|---|---|---|
| name → type index | scan `taPtr->UnitDef[i].UnitName` over `UNITINFOCount` | — | What TADR's spawner does. `UNITINFO_Name2ID 0x488B10` exists but the scan is the proven path and needs no call. Case-insensitive here, so the wire may carry either spelling. |
| create a unit | `UNITS_CreateUnit(owner, typeIdx, x, height, y, fullHp, stateMask, unitNumber)` → `UnitStruct*` | `0x485F50` | Positions are **16.16 fixed point** in the 3-D convention `(x, altitude, depth)`. `unitNumber = 0` lets the engine allocate; `stateMask = 1`; `fullHp` 1 for a finished unit, as TADR's call, and 0 for a part-built one, as the builder's (`0x403D5B`). [VERIFIED live] |
| snap to ground | read `FeatureMap[(x>>20) + (z>>20)*FeatureMapSizeX].height` | `main+0x14287` | TADR's own height rule; feature cells are **16 world units**, `FeatureStruct` stride `0x0D`, `height` at `+0x04`. |
| feature name → id | `FeatureName2ID(name)` | `0x422DD0` | Only a feature the level loaded: a name it did not load is an error ("no feature named … in this game"). TADR's `TAMap.PlaceFeatureOnMap` falls back to `LoadFeature 0x4224B0`, which is not safe in a live game: it searches the TDF index `[0x511FB4]`, which the level load frees and zeroes (`0x4223E0` at `0x4918DE`, the store at `0x422452`), so it reads through NULL at `0x4224BB` (DISASSEMBLED). |
| feature grid cell | `GetGridPosPLOT(x/16, z/16)` → `PlotGrid*` | `0x481550` | `SpawnFeatureOnMap` wants the cell, not the coordinate. |
| place a feature | `SpawnFeatureOnMap(gridPlot, defIdx, position, volume, playerId)` | `0x423C50` | Silent and instant. `position` is 16.16 `(x, altitude, depth)`; `volume` is the turn, the `{bank, heading, pitch}` word triple; `playerId = 10` is what TADR passes for a map feature. [VERIFIED live] It returns the feature object for a 3-D def only: a 2-D (GAF) def such as a tree, `+0xFE` bit 0 set, gets no object and returns NULL on success, so the applier takes the anchor cell's `+8` word holding the def as the placement fact (`0x423C60` zeroes the return, `0x423EE5` writes the word) [DISASSEMBLED 2026-10-26] |
| order name → script index | `ScriptAction_Type2Index(&idx, orderType, unit, target, pos)` → `char*` | `0x43F0E0` | **Not** `ScriptAction_Name2Index`. TADR's `SendOrder` resolves the *per-unit* script index from the order type, the unit and its target; the returned `char*` points at the byte to pass on, and that byte at 0 means this unit cannot take that order (`0x4401DC..0x4401E7`; the pointer itself is never `NULL`, DISASSEMBLED). Its `ScriptAction_Index2Handler` (`0x438830`) call is dead — that function is a pure `base + *ecx*25` address computation whose result TADR discards. |
| issue an order | `ORDERS_NewMainOrder2Unit(*scriptIdx, shift, unit, target, position, 0, 0)` | `0x43AFC0` | `position` is **three 16.16 dwords in `(x, altitude, depth)`** — the SAME convention as the create call, no transpose. This row said the opposite until 2026-09-04 and every scenario's orders were wrong with it; see *There is no coordinate asymmetry*. **`shift = 0` also DELETES the unit's existing orders** before linking, when the new order's own flags `+0x42` lack `0x40` (`0x43ADC0`, `0x43AE02..0x43AE59`, the test at `0x43AE0E..0x43AE12`), so only the last plain order per entity survives; a `queue` order passes `shift = 1` and joins the list (*Queued orders*). [BINARY-VERIFIED] |
| remove a unit silently | `UNITS_KillUnit(unit, 0)` | `0x4864B0` | Mode `0` = the "recreate proc" path (no explosion). Mode `3` is a normal death **with** wreckage. Park `ActiveCommanderDeath` at 0 across the sweep — see below. |
| commander-death gate | `ActiveCommanderDeath` | `main+0x37EF6` | `0x486688` compares it against zero and only then calls `UNITS_KillAllForPlayer`. [VERIFIED, binary] |
| apply point | `Game_MainLoopTick` detour | `0x4969D2` | See *The apply point* below. |
| map extents | `MapWidth/Height` | `main+0x14223`/`0x14227` | World units. Bounds-checking source; `FeatureMapSizeX/Y` (`0x14233`/`0x14237`) is the same map in tiles. |
| per-player cap | `MaxUnitNumberPerPlayer` | `main+0x37EEC` | Whatever `setup.unit_limit` asks within **[20, 1500]** (phase D writes it to `totala.ini`), and **1500** when it is unset; the unit array is `10 · cap + 1` slots. Under stock limits the default is 250 and the ceiling 500 — see below. `ActualUnitLimit` (`0x37EEA`) reads 0 in single player and is not written. |
| loaded map | `GameingState.TNTFile` | `*(main+0x391E9) + 0x204` | The map the engine really has, `"Maps\Two Continents.TNT"`. TA falls back silently on a `SkirmishMap` it does not know, so this is the only honest answer [VERIFIED live, tamem.h:632,811]. |
| player resources | `PlayerStruct[10]`, stride `0x14B` | `main+0x1B63` | `fCurrentEnergy +0x8C`, `fCurrentMetal +0x98`, `fMaxEnergyStorage +0xA4`, `fMaxMetalStorage +0xA8` — all confirmed against a live read, and the stride with them (slot 1 at `+0x1CAE`). Writable, but not *settable* from the apply point: see the phase C notes. Set them **at launch** instead, `Player<N>Metal`/`Energy` in the skirmish registry key (phase D). |

### `UnitLimit` is clamped, to 1500 under this repo's DLL and 500 under stock

`0x491653` reads `UnitLimit` out of `totala.ini` with a default of `0xFA` (250) and
then clamps it **before** storing `MaxUnitNumberPerPlayer` [BINARY-VERIFIED
2026-09-10, `objdump` of the pristine build]. This repo's `ddraw.dll` rewrites the
default and both `0x1f4` operands to 1500 at startup (`tagpu_limits.h`, the TADR
port's landing 2); the floor stays 20. The stock code:

```
491653: call 0x49f5a0              ; GetPrivateProfileIntA("Preferences", "UnitLimit", 250, "<exe dir>\totala.ini")
491658: cmp  eax, 0x1f4            ; 500
49165d: jle  0x491678
49165f:   mov ecx, ds:0x511DE8
491665:   mov eax, 0x1f4           ; ANY larger value becomes exactly 500
49166a:   mov WORD PTR [ecx+0x37eec], ax
491671:   pop edi / pop esi / pop ebx / add esp, 0x24 / ret   ; this path RETURNS here
491678: cmp  eax, 0x14             ; 20
49167b: jge  0x491682
49167d:   mov eax, 0x14
491682: mov  ecx, ds:0x511DE8
49168b: mov  WORD PTR [ecx+0x37eec], ax
```

So **the per-player cap can never exceed the ceiling**, whatever the file says, and
asking for more is silent: the file's value is reported and the ceiling is what the
game gets. The schema is therefore bounded by `SCN_MAX_LIMIT = 1500`, and an
over-limit file is refused at `scenario validate` time rather than after a launch.
Under `ddraw-stocklimits.dll` (`--keep-dll`) the ceiling is 500 again and the schema
does not know it.

This is a cap per *player*, not per game: four players at 500 hold 2000 units between
them, and the index blocks confirm it — with the cap at 500 a fresh skirmish hands out
idx 1 to player 0, **501** to player 1 and **1001** to player 2 [MEASURED live
2026-09-10, `tacli roster`]. `scenarios/ball10.json` asks for 500 a player;
`scenarios/limits-tier1.json` asks for 1499.

The count the cap is compared against includes each player's commander even when
`clear_existing` kills it: the kill and the creates are one visit of the applier, and the
dying commander still holds its place for the whole of it. A scenario that asks for exactly
the cap gets one fewer, its last create refused [MEASURED 2026-10-30: `limits-tier1` at 1500 a
player, units 1499, 2999, 4499 and 5999 refused, `applied=5996 cleared=4`]. With
`clear_existing: false` the living commander occupies one of the cap in the same way.

**The `maxunits` keys.** A saved game's `[Summary]` (`0x432610`, writing
`MaxUnitNumberPerPlayer`) and a map's `.ota` `[GlobalHeader]` (`0x435DA0`, default
200, writing the array's own count `main+0x37EE6` directly) carry a `maxunits` key
that stock stores unclamped. Both are clamped to [20, 1500] here. A skirmish and a
network game overwrite the map's value at game start (`0x4971C7`: from
`MaxUnitNumberPerPlayer`, or in a network game from the host's player record at
`0x4973B5`); a campaign mission plays with it.

### The apply point

The note originally fixed this at `0x4969CB`, TADR's `GameTickHook` address. That is a
`push ebx; push ebx; call 0x468CF0` — seven bytes over three instructions, the last of
them **eip-relative**, so a stolen-bytes trampoline would have to re-encode the call.
Four bytes later, `0x4969D2` holds `A1 E8 1D 51 00` (`mov eax, ds:0x511DE8`): exactly five
position-independent bytes, an E9 fits with no NOP pad and nothing to relocate, and it is
straight-line code from `0x4969CB`, so it fires exactly as often. Incoming EFLAGS are dead
at the resume point (`lea`/`call`/`mov`/`mov`, and the first flag consumer at `0x4969E9`
writes them first), so `pushad`/`popad` alone bracket the call — the same argument
`tagpu_tracer.c` makes for its two sites. Two nearby branches jump to `0x4969CB` itself,
never into the middle of the patch.

TADR's own comment (`AreaDamageOverflow.cpp:481`) says this site fires **9-15x per
simulation tick**, not once, and sits *outside* the sim loop. The applier therefore gates
on a one-way state machine (`IDLE → ARMED → APPLYING → DONE`) with an interlocked
hand-off, not on a call count — and "one tick" in this design means **one visit**, which
is the stronger guarantee.

### There is no coordinate asymmetry — creating and ordering speak the same language

**Corrected 2026-09-04. What this section said before was wrong**, and every scenario's orders
were wrong with it: `ORDERS_NewMainOrder2Unit` takes **three 16.16 dwords in the 3-D convention
`{x, altitude, depth}`**, exactly as `UNITS_CreateUnit` does. `TA_MemUnits.pas`, which reads
the order position's high word, was right; TADR's C++ `ConstructionKickout` reading was not.

**Why the read-back probe could not catch it.** The order constructor `0x43A0C0` copies the
caller's three dwords into `UnitOrders->Pos` verbatim (`0x43A164..0x43A177`, no scaling and no
reordering), so `passed == stored` is a tautology and proves only that nothing mangled the
value on the way. The old reading — `passed [3800, 1200, 84]` back as `stored [3800, 1200,
84]` — is exactly that tautology, and it was recorded here as if it had settled the units.

**What actually settles them** is the duplicate-order test inside `0x43AFC0`
(`0x43B006..0x43B029`): `sub ebp,[esi+0x22]; add ebp,0x100000; cmp ebp,0x200000` — a tolerance
of ±0x100000, which is ±16.0 in 16.16, **one map cell**. In whole world units that would be a
tolerance of ±1 048 576, wider than any map. The same block compares components 0 and 2 and
never component 1, which is what fixes the component ORDER too: 0 and 2 are the ground plane,
1 is the altitude. Full derivation:
[exe-reverse-engineering](exe-reverse-engineering.html) §"The order module".

**Measured live 2026-09-04** on Two Continents: with whole world units `1900 >> 16 == 0`, so
every ordered unit set off for the map origin — a Peewee told to `move` to `(1900, 1450)`
walked north-west, and five aircraft told to fly east ended stacked in the north-west corner,
one reading world `(1, 0)`. With the shift the Peewee stops at `1902` and every aircraft
reaches `4200`.

**What this means for the fixtures that already existed.** `200v200.json` and the
`warlordex-*` files have never had their `attack` orders land where the file says: their units
advanced toward the origin and fought whatever they met on the way, which looks enough like the
intended behaviour that nobody caught it for a month. Re-read any conclusion drawn from those
runs about *where* a fight happened. `patrol` had looked separately broken — it was the same
bug, and it loops its lane now.

**Unit fields written after creation** (`vendor/TADR/src/DDraw/tamem.h:986-1103`):

| Field | Offset | Note |
|---|---|---|
| heading | `+0x66` | `Volume_Word{bank, heading, pitch}` at `+0x64`. Full circle `0x10000`, quarter `0x4000`, **default `0x8000`**, increases CCW from above. The engine's own spawn writes `0x8000 - BuildAngle/2 + rand(BuildAngle)` here, so `0x8000` is the CENTRE of what a built unit gets, not what every one of them gets ([exe-reverse-engineering](exe-reverse-engineering.html) §"`0x485A40`"); the applier writes the exact word and overwrites that. |
| position | `+0x6A` X, `+0x6E` **altitude**, `+0x72` map depth | Three 16.16 dwords. **Naming trap**: tamem uses the screen convention (`XPos/ZPos/YPos`), Ghidra transposes it. Same bytes; do not "fix" either. |
| type index | `+0xA6` `UnitID` | The unit **type**, not the instance. |
| instance slot | `+0xA8` `UnitInGameIndex` | **Recycled on death — never a public identity.** |
| health % | `+0xF6` `HealthPerA`, `+0xF7` `HealthPerB` | Write both; the second lags the first and the GUI reads it. |
| owner slot | `+0xFF` `cOwnerID` | |
| build fraction | `+0x104` `Nanoframe` | Fraction **REMAINING**, `0.0` = finished (`build-state.md`). The file's `nanoframe` is the percentage **built**, so the applier writes `1 - n/100`. |
| kills | `+0xB8` | u16, zero-extended by every engine reader; the one increment is the destructor's `0x4869CA`. |
| health | `+0x108` | The applier scales the def's health, `UnitDef+0x1FA` (u16, the HP a finished create writes, `0x485B17`); a build site is created with HP 0 (`0x485B37`). |
| state mask | `+0x110` | `0x10000000` alive, and `(mask & 0xC0000) >> 18` is the stance: **0 hold, 1 manoeuvre, 2 roam** [VERIFIED, TADR `dialog.cpp:409-417`]. The applier also sets `0x20` for a nanoframe, which **the draw path does not read** — measured 2026-09-03 (G13l): under construction is `Nanoframe != 0` at `+0x104` and nothing else, and `0x20000000` is the **structure** bit, set by the engine for any building whether finished or not. A scenario nanoframe therefore renders correctly on the strength of `+0x104` alone, and the `0x20` write is inert. |

**Catalogue sources**: `UnitDefStruct` gives `UnitName` `+0x20`, `UnitDescription` `+0x40`,
`Side` `+0xA0`, `FootX/FootY` `+0x14A/0x14C` (so Python can warn when a group's `spacing` is
tighter than the units' footprint). `FeatureDefStruct` gives `Name` `+0x00`,
`Description`, `FootprintX/Z`, `Metal`, `Energy`; count at `main+0x14253`.

**Not available**: the FBI `Corpse=` value is inside `UnitDefStruct`'s unnamed
`data5` blob (`0xA8..0x13D`), so unit → its corpse cannot be mapped mechanically. Wrecks are
therefore placed by **feature name** in v1, discovered from `tacli features`. Finding that
offset is a clean v1.1 addition that would enable `{"type": "ARMCOM", "as": "wreck"}`.

`UNITS_CreateCorpse` (`0x4863D0`) is not a usable alternative: TADR only ever hooks it from
inside the death path, never calls it, so "make a corpse" really means "kill something" —
with the explosion, splash damage and settle delay that implies.

---

## Transport

Trigger files live next to the exe in the instance gamedir, so they are already
per-instance. Two established idioms, both followed:

- **In**: `tagpu_scenario.trigger` — a private, versioned, line-oriented text file the CLI
  writes and the DLL scans with a small fixed-vocabulary parser, then deletes
  (`tagpu_peek` idiom). No user hand-writes it; **no compatibility promise** — it changes
  freely whenever the DLL does. The parser is the shared core's `tasim_wire.c`, one copy for
  the applier (`tagpu_scenario.c`) and tasim ([layers and modules](impai/shared-core.html));
  `tagpu/ddraw/tests/tasim_wire_test.py` holds its native, sanitized and i686 builds to one
  dump of every scenario's wire and names each malformed case's error.
- **Out**: `tagpu_scenario.json` — written **tmp + rename** so a reader never sees a
  half-built file, polled by the CLI in an auto-wait loop (`tagpu_ui` idiom,
  `inc/tagpu_ui.h`).

As emitted by `scenario expand --wire` (phase A). Blank lines and `#` comments are
skipped; `-` is "unset, use the engine's default"; columns are positional:

```
# tagpu scenario wire v1 — written by `tacli scenario`, read once by the fork.
v1 seed=20260901 clear=1 onerror=abort units=401 feats=1
map Two Continents
limit 500
sw noshake=1 shootall=1
clearfeat 1
objective off
player 1 metal=5000 energy=5000 ai=off mstore=5000 estore=5000
# unit <ord> <type> <owner> <x> <y> <height> <facing> <hp%> <stance> <nano%> <kills> <fire> <stock>
unit 0 ARMPW 1 775 1098 - 90 - - - - hold -
feat 0 ARMCOM_DEAD 1700 1200 - 45
order 0 attack pos 2400 1200 after=7
order 0 buildweapon count 2
cam feat 0 pin=0
end
```

The calibration keys ride on their own lines and columns: `clearfeat 1` and `objective off|on`
when the file asks; on the `player` line `ai=off` and the storage pair `mstore=`/`estore=` (floats,
both or neither), beside `metal=`/`energy=` and the share levels `share_metal=`/`share_energy=`
(`-` unchanged, below 0 sharing off); and ` after=<n>` (1–255) last on an `order` line, or
before a closing ` queue` (*Queued orders*). The
weapon keys are the unit line's last two columns, `<fire>` a token (`hold` / `return` / `at_will`)
and `<stock>` 0–200, each `-` when unset, and `buildweapon`'s amount is its target, `count <n>`
(1–200), which no other order takes. The parser refuses an unknown `player` key and any column
past an order's or a unit's end.

Three optional keys may follow `<stock>` on a unit line, in this order: ` at=<n>` (0–65535), the
ticks after the apply at which the unit is created, ` slot=<p>` (0–65535), the position in its
owner's unit block it is created in, and ` cloak=1`, a unit's `cloaked`, refused with an `at` other
than 0 since the cloak is issued at the apply. `cloak` is a key and not a column so that a wire
without it keeps its bytes, which the calibration's references are keyed by. `at` and `slot` are
the packed calibration lane's
([tasim-calibration](modules/tasim-calibration.html), *The packed lane*): `tacli` writes them only
when an expanded unit carries them, the JSON schema has neither, and the `tasim_run` interface
refuses a wire that uses them (*The tasim_run interface* there: tasim takes it on in T1, and its
stand-in `fake_tasim.py` refuses so until then). The parser refuses a value out of range, a key repeated or out of order, two units
of one owner asking for one slot, and an order whose subject and ordinal unit target have
different `at` (a live or selected subject counting as `at=0`).

The numbers are read as the DLL's C runtime reads them, in every build. An integer column is a
32-bit `strtol`: a value out of range saturates, so a `v1 seed=` above 2147483647 — which `tacli`
writes for some scenarios (33 of the 201 in `scenarios/`, counted 2026-11-12) — comes back in the
result as 2147483647, and a column saturated at the low end is −2147483648, the value `-`
stands for: the engine's default where `-` is allowed, refused where a number is required. A
storage is a `strtod` double from 0 up to, and not including, the double nearest 3e38, rounded
once to the float the seat stores.

Three details the sketch above did not have. The map gets **its own line** — the rest of
the line is the name — so a map with spaces needs no escaping. An order names its target
in a fixed vocabulary (`pos <x> <y>` / `unit <ord>` / `feat <ord>` / `count <n>`, for
`buildweapon` / nothing, for `stop`),
which is cheaper to parse than guessing from the argument count. And **every entity line
precedes every order line**, because the fork creates the whole situation before issuing
anything — so an order can name a unit spawned later in the same tick. `end` closes the
file: a truncated one is visible rather than half-applied.

Ordinals are **per kind** (`unit 0` and `feat 0` coexist) and follow emission order: group
members first, in composition order, then the explicit `units`. Handle *strings* never
reach the engine — the fork keys its result by ordinal and the CLI maps it back.

The DLL re-validates every field regardless of what the CLI promised — bounds against the
live map extents, name lookups that can fail, a hard ceiling on entity count — because the
file is on disk and can be stale or truncated.

**Result JSON**, keyed by ordinal because that is all the fork knows; `tacli` puts the
handles back before an agent sees it:

```json
{"ok": 1, "frame": 630, "gametime": 279, "seed": 20260901,
 "requested": {"units": 401, "features": 1, "orders": 400},
 "applied": 402, "failed": 0, "cleared": 2,
 "orders": {"issued": 400, "failed": 0},
 "delayed": 0, "features_cleared": false, "cleared_slots": [1, 2],
 "map": {"name": "Two Continents", "world": [10752, 12800], "tiles": [672, 800]},
 "limit": {"total": 0, "per_player": 250, "array_slots": 2500},
 "switches": {"before": 12, "after": 1052, "bits": {"shootall": true, "noshake": true}},
 "units": {"0": {"engine_index": 3, "owner": 0, "type": "ARMPW",
                 "requested": [1823, 1026], "actual": [1823, 1026, 85], "fire": 0}},
 "features": {"0": {"def": 87, "type": "armlab_dead",
                    "requested": [3000, 1200], "actual": [3000, 1200, 85]}},
 "order_probe": {"passed": [3800, 1200, 84], "stored": [3800, 1200, 84]},
 "camera": [3000, 1200], "pin": 0, "eye": [2616, 806], "errors": []}
```

`actual` carries three components — the two the file asked for plus the terrain snap the
engine chose. A unit's `fire`, `stock` and `buildweapon` appear only when the file asked for
them, each read back on the game thread right after the write or the order; `null` for a fire or
stock the applier did not write. `order_probe` is the applier reading `UnitOrders->Pos` straight back after the
first order, **reported in whole world units**. It does NOT check the coordinate convention and
never could: the order constructor copies the caller's three dwords verbatim, so `passed ==
stored` is a tautology — which is exactly how the wrong convention survived a month of
"measured" results. What it is still good for is catching the engine RELOCATING or clamping a
target. `errors` is capped at 24 entries with an `errors_dropped` count, and
a failure that names no entity (a truncated file, a tick that never came) reports there
with `applied: 0`.

---

## CLI surface

Built today (phase A) — the three that need no game:

```bash
tools/tacli scenario list
tools/tacli scenario validate 200v200                  # schema + catalogue, no game
tools/tacli scenario expand  200v200 --json            # the flat entity list, no game
tools/tacli scenario expand  200v200 --wire            # the file the fork will read
```

A scenario from a game somebody played: `tools/roster2scenario.py LOG... --map NAME -o
scenarios/NAME.json` writes one unit dump of a `tagpu.log` (the roster the DLL logs every 5 s) as
a scenario file: the same units, of the same seats, where they stood. Health, facing, orders,
wrecks and resources are not in the log; `--catalogue` leaves out and counts the types an
instance does not have, and a seat past its free slots is cut and counted.

Built in phase C, and needing a running **game** (not the menus):

```bash
tools/tacli scenario apply   t1 200v200 --json   # mutate a live game; ignores setup's launch half
tools/tacli switches t1                          # report the SoftwareDebugMode bits
tools/tacli switches t1 shootall=on noshake=on   # set them live, on any instance
```

`apply` checks names against the target instance's own cached catalogue by default
(`--instance`/`--catalogue` override it), writes the wire, polls for the result, and puts
the author's handles back over the fork's ordinals before anything is printed. With
`camera.pin` it also writes the eye-hold file, using the eye the fork actually wrote
rather than re-deriving the projection in a second place.

Built 2026-09-07 on the same pipeline, needing a running game — one order, no file:

```bash
tools/tacli order t1 --sel move pos 1988 1716
tools/tacli order t1 --unit 2 --expect ARMCOM attack pos 3160 1200
tools/tacli order t1 --unit 2 --expect-target CORCOM attack unit 251
tools/tacli order t1 --unit 2 stop
```

`order` composes a two-line wire (`v1 … units=0 feats=0`, one `order` line) and sends it
through `_scn_apply` like everything else, so it inherits the trigger, the poll, the crash
watch and the result JSON without a second path to the engine. It is the **preferred way to
command units** — see the `ta-drive` skill: no screen coordinates, no camera, no selection
dance and no `Interface Type`, against a `click --right` that has all four. Clicking remains
how the *interface* is tested.

Built in phase D, and needing **nothing** — this is the one that starts from a stopped
instance, or from no instance at all:

```bash
tools/tacli scenario load  t1 200v200            # launch → menus → live → applied → camera
tools/tacli scenario load  t1 200v200 --restart  # ...on an instance that is already running
tools/tacli scenario load  t1 200v200 --res 1280x960 --map 'Comet Catcher'
```

`load` carries `setup`'s launch half — map, resolution, players, unit limit — into the
launch, drives `SINGLE → Skirmish → Start` by gadget name, waits for a world, reads back
the map the engine *actually* loaded, and only then applies. It is a clean start by
definition, so on a running instance it refuses unless `--restart` says otherwise, and
`--any-map` is the escape hatch for the map check. `launch --unit-limit` exposes the same
INI knob on its own.

When `setup.players` is explicit, `load` also writes `NumSkirmishPlayers` as the
highest declared slot plus one, through the instance's locked registry store
before launch. The schema bounds slots to 0..9; an omitted roster leaves the
saved seat preset alone. Controller keys alone are insufficient: playback writes
its recorded seat extent, which can be smaller than the next scenario's roster.
With ten slots declared it seats ten (the seating rule under the schema's notes).

**A player's `controller`** is `human`, `ai` (OTA AI, the stock AI), `impai` or `off`. `impai`
is a computer seat to the engine, written to the registry as `ai` is (controller 2); what makes
ImpAI play it is the store: `load` writes `seatai=<the impai slots>` into the instance's
`impure.cfg` before every launch, and `seatai=none` for a scenario with no `impai` seat; every
other tacli launch writes `seatai=none`, so a line an earlier launch left never seats ImpAI. Every launch
writes `seatrush=none` too, so an `impai` seat plays the ECONOMY style unless the style lever names another. The
DLL reads the key at each level's init under every launch, `--defaults` included ([ImpAI in the
engine](modules/impai.html)). A network game's computer seats are ImpAI's by their names, which the
battle room's button sets; the store's `netai` is the button's first step, which every tacli launch
writes too: `ota`, or `impai` with `tacli launch --netai impai`.

**`setup.difficulty`**, `easy`, `medium` or `hard`, sets the SKIRMISH screen's `Difficulty`
gadget before Start, the way `mapping` sets `Mapping`, and then reads the engine's own value
`main+0x37EEE` back; a value other than the one asked for stops the load. Omitted, the screen
keeps the player's remembered `SkirmishDifficulty`. The Difficulty scales an OTA AI seat's
resources and not an ImpAI seat's ([sim](engine/sim.html), *Difficulty and the AI handicap*).

**`setup.starts`**, `fixed` or `random`, sets the SKIRMISH screen's `StartLocation` gadget before
Start. The stage is found by the engine's own value, not the gadget's label: after each stage the
load reads the settings block's `+0x118` (`[main+0x29A0]+0x118`, the choice the loader reads at
`0x49790E`), nonzero for fixed, and stops when no stage gives the value asked for. With fixed
starts seat i takes the map's `StartPos(i+1)` ([sim](engine/sim.html), *Seating a level*).
Omitted, the screen keeps its own choice.

**One `ally_group` for every seat is refused.** The SKIRMISH Start refuses a game
whose enabled seats all share one group other than 5 ("All players may not be in the same allied
group.", `0x479760`; [sim](engine/sim.html), *Seating a level*): two seats cannot be allies. `load`
reads the settings block just before it clicks Start and dies naming that refusal rather than
waiting out its live-map bound.

**`setup.commander_death`**, `true` or `false`, sets the SKIRMISH screen's commander toggle before
Start: `true` is "Game ends when commander is destroyed." and `false` "Game continues after
Commander is destroyed.". The `CommanderDeath` button flips the settings' `+0x108` and the skirmish
load copies it into ActiveCommanderDeath `main+0x37EF6` (`0x4973ED`), so `load` reads the setting,
clicks only when it differs, reads it again, and after the level is live reads `main+0x37EF6`
back; a value other than the one asked for stops the load. The load's steps and
`loaded.commander_death` report the level's value whether or not the file asked. With 1, a
commander's death kills every other unit of its side that is alive and not already dying, when
the side's record is active and of type 1 or 2 (`0x48667E..0x4866B3`, [units](engine/units.md)); the apply's
own clear sets it to 0 for its kills, so clearing a skirmish's commanders takes nothing with them.
It is a launch key, set where a player sets it, so the level holds it from its first step: the
demo recording leaves it out as a level constant (`replay-globals.tsv`), and an apply never
writes it. `--commander-death 0|1` overrides the file. `scenarios/commander-death.json` shows it,
and `tools/replay/killall_check.py` reads the level's recording to check it tick-exactly: the
commander's death (`tarec.py deaths`) in the step from GameTime T, each other unit of its side in
the step from T when its slot is later than the commander's and from T + 1 when it is earlier,
as the unit tick's walk in slot order and its reaper give.

MEASURED 2026-10-05 on the stock-limits coverage DLL: with saved count 2,
`replay-battle-load.json` launched two commanders and the battle applier refused
all 1428 units (715 resolution errors, including inactive slots 2/3). With count
4 it launched four commanders and created all 1428 units without errors. The
corrected `load`, starting from count 2, produces the latter result. The offline
regression checks the actual launch's registry-value payload, and driver changes
select every replay fixture for the landing gate.

Still waiting on the fork:

```bash
tools/tacli scenario dump    t1 -o /tmp/captured.json  # (phase E)
```

Built in phase B, and needing only a running instance:

```bash
tools/tacli units     t1 --json     # live unit catalogue -> the instance's cache
tools/tacli features  t1 --json     # live feature catalogue (wreck names)
tools/tacli maps      t1 --json     # SELMAP's MAPNAMES, read and put back
tools/tacli catalogue t1            # what this instance has cached
tools/tacli scenario validate 200v200 --instance t1    # layer 2 against that cache
```

Scenarios live in **`scenarios/` at the repo root**, tracked in git, plain `.json`. A bare
name resolves to `scenarios/<name>.json`; anything with a `/` or a `.json` suffix is a path.
Every verb takes `--json` and exits non-zero on failure. `setup` may carry launch options;
explicit CLI flags win, so a scenario re-runs at a different resolution without editing.
`validate` and `expand` take **`--instance <name>`** (that instance's cached catalogue)
or **`--catalogue <file>`** (a JSON `{"units": [...], "features": [...], "maps": [...]}`,
entries either names or objects with a `name` and a `footprint`). With neither, layer 2
does not run — which the human output says out loud rather than implying the names were
checked.

**Deliberately not added**: an inline `tacli spawn t1 ARMPW 1200,900`. It would be a second
path into the engine with its own validation story, and `scenario apply /tmp/one.json`
already covers it through the safe one.

**Known crash: a type whose script is null.** Placing ProTA 4.8's `MAKEANTICOR` kills the game in
`COBEngine_QueryScript` at `0x4B0BC1` (`mov eax,[ecx+8]` with `ecx` 0), MEASURED 2026-11-05 one type
at a time on two builds; the other ProTA types tried placed cleanly. The applier does not refuse such
a type [INFERRED: it has no script to start, like the mod's other `MAKE*` build-menu entries].

---

## Phases and DoD

**A — the compiler (Python only). BUILT 2026-09-01.** Schema, strict validation, seeded
expansion, patterns, handle resolution, wire writer. `list` / `validate` / `expand`, all in
`tools/tacli` (one file, stdlib only, like the rest of it); `scenarios/200v200.json` is the
example above, shipped.
*DoD, met*: `expand 200v200 --json` yields 401 units + 1 feature byte-identical across
runs; unknown unit (with `--catalogue`), out-of-map coord — before *and* after expansion,
so a group shoved off the edge is caught too — duplicate handle, unknown key and
`"attack-move"` each produce one clear error naming the exact path that is wrong;
`python3 tools/test_tacli.py` passes (140 tests, no wine, no game, 0.02s).

Determinism is stronger than the DoD asked: expansion draws from a **six-line xorshift32**
rather than `random`, because an expansion is a published artifact — two runs, two
machines, months apart — and the stdlib makes no promise about its stream. An unseeded
file hashes its own content *minus the seed field*, so reformatting does not reshuffle the
jitter.

**B — catalogues (fork + CLI). BUILT 2026-09-01.** `tagpu_cat.c` walks both definition
tables on demand (`tagpu_units.trigger` → `tagpu_units.json`, the same for features), and
`tacli units` / `features` / `maps` fold the answers into a per-instance
`catalogue.json` that `scenario validate|expand --instance <name>` checks against.
*DoD, met — and one line of it was wrong*: stock TA lists `ARMCOM`, `CORAK` and 277 other
unit types; layer 2 is live; the footprint warning fires. **`ARMCOM_DEAD` does not
exist** — see below. `tacli maps` reads 99 names off `SELMAP` and leaves the shell back
on `MAINMENU`.

**What the live tables corrected.** Every one of these was a claim before this phase and
is a measurement now:

- **The commander leaves no corpse.** Stock TA's 570 features contain no name with `com`
  in it at all: every other unit has `<name>_dead` (the wreck) and `<name>_heap` (the
  rubble), but `armcom_dead` is not among them — the Commander explodes and leaves
  nothing. The example above named it, and layer 2 caught it the first time it ran, with
  *"did you mean 'ARMCROC_DEAD'?"*. Fixed here to `armlab_dead` (5x6, 564 metal).
- **Unit table indices move between the menu and a game.** `ARMCOM` is index 162 at the
  shell and 34 in a skirmish, with the same 279 entries both times — the table is
  rebuilt, not extended. This is the case for name-keyed identity, measured: a scenario
  compiled against menu indices would spawn the wrong units.
- **Only the names load at startup.** At the menu `UnitName`, `Name` and `Side` read
  correctly while `UnitDescription` and `FootX/FootY` are empty — TA parses enough of
  each FBI to fill the menus and the rest when a game loads. `tacli units` says so out
  loud when it caches a menu-time read, because a catalogue with no footprints silently
  cannot run the spacing check.
- **The unit table's base and stride are verified, not claimed.** The walk proves them
  itself: a live unit's `UnitDefStruct*` (`unit+0x92`) must equal `defs + UnitID*0x249`,
  and `stride_check` reports `ok` / `MISMATCH` / *no units to check against*. It read
  `ok` in a live skirmish, which pins `UNITINFOCount` at `main+0x1438F` and `UnitDef` at
  `main+0x1439B` [VERIFIED]. On `MISMATCH` the CLI refuses to cache — a plausible-looking
  table in the wrong place is worse than none.
- **The map list is a shell-only read.** `MAPNAMES` is a listbox on `SELMAP`, so `maps`
  works before `Start` and says exactly that in a game. The screen push and the list's
  fill are separate frames, so the walk waits for the list instead of snapshotting once.

**C — the applier (fork). BUILT 2026-09-01.** `tagpu_scenario.c`: wire scanner,
resolve-before-create, the `0x4969D2` detour, create pass, orders, switches, camera,
result JSON. `tacli scenario apply` and `tacli switches`; `roster` gained
`UnitInGameIndex` as `idx=`.
*DoD, met in order, on `dojo1` / Two Continents*: one ARMCOM at exactly `1600,1600`,
`engine_index 2`, dead centre of the window → one `armlab_dead` on screen with TA's own
status line reading `Wreckage M:564`, the catalogue's metal value → 402 entities and 400
orders in one visit, `failed 0`, and the two waves meeting in the middle under
`Peewee: Under Attack` → **every** `actual [x,y]` equal to `requested`, the third
component the terrain snap → an unknown unit name caught twice, by the catalogue
(`units[1].type: no unit named 'ARMNOPE' — did you mean 'ARMSNIPE'?`) and, from a
hand-written wire file, by the fork (`applied 0`, naming the ordinal and the reason).

Everything else in phase C's scope was exercised the same way rather than assumed:
`on_error: "skip"` (2 of 3 created, the third named), an order targeting a **unit** handle
(the ARMROCK left its spawn and closed on the CORAK), an order targeting a **feature**
handle, `stance`, `health` (a short red bar), `nanoframe` (a translucent scaffold and a
split build bar), and `camera.pin` (which writes the eye the fork chose into
`tagpu_eye.txt`). The one thing that does not work is player resources — see below.

**What the live runs corrected.** Every one of these was a design claim before this phase:

- **Player slots are 0-based, and they are the engine's own.** TA's registry keys are
  `Player0Controller`..`Player9Controller`, `--player 0:1` lands in `Players[0]`, and the
  roster reports `own=0` for it. Phase A's schema bounded `slot` and `owner` to `1..10`
  and so could not name the human seat a plain launch uses. Now `0..9`, and the shipped
  example moved with it.
- **`clear_existing` must run BEFORE the create pass, over a snapshot.** Creating first
  looked safer — no window with an empty world — and cost 302 of a 401-unit scenario:
  `MaxUnitNumberPerPlayer` counts units that are about to die, and the engine refuses
  silently, one unit at a time. Clearing first is safe precisely because the apply point
  is *outside* the sim loop, so the simulation never observes the empty world. The
  snapshot stays: it means the sweep kills exactly what was there and can never reach a
  unit the same visit created.
- **The slots the clear frees are not the creates' to take.** The stale-hits fix holds a unit
  slot in the tick it is freed: a create never takes it then, and in the next tick takes it only
  when its block has no slot free for longer (`tagpu_patches.c`, `hit_take` at first-free's test
  `0x486036`, `hit_held`). So the creates of an apply that clears fit in the free slots its owner's
  block had BEFORE the clear, less any freed earlier in the same tick. The applier counts them
  before it creates anything and refuses an owner that does not fit, naming its block, the
  occupied slots, the slots held by the clear and those freed earlier in the tick. A full block
  cleared and refilled in one apply therefore does not fit: a 500-unit army on a 500 limit loses
  the start commander's slot to the hold.
- **A scenario that leaves a player with no units ends the game**, and then
  `Game_MainLoopTick` stops and the applier is never called again. That is the engine
  being right, not a bug — but the first version reported it as a silent 30-second CLI
  timeout. There is now a 600-frame watchdog in the present path that gives up and says
  *"the game's main loop never reached the apply point — apply needs a level in play, not the
  menus or the mission-end screen"*. A pause does not stop it: a pause skips only the tick, the
  frame still reaches the apply point (the watchdog comment in `tagpu_scenario.c`), and an apply
  on paused frames is measured — a test launch held at GameTime 1 applied `resource-mex`'s 8
  units there (2026-10-09).
- **Order positions are 16.16 in the 3-D convention `{x, altitude, depth}`** — the same
  language `UNITS_CreateUnit` speaks. This line used to say the opposite ("whole world units
  in the screen convention, stored verbatim — measured"), and the measurement behind it was a
  tautology: the constructor copies the caller's dwords unchanged, so a read-back can never
  check the scale. Corrected 2026-09-04 off the duplicate-order tolerance; see *There is no
  coordinate asymmetry*. **Lesson worth more than the fix**: a probe that reads back what it
  just wrote tests the plumbing, not the units — the check has to be whether the unit went
  where the file said.
- **The camera must subtract half the target's altitude.** `sy = wy - altitude/2 - eyeY
  + 32`, so a target on 90-unit ground sat 45 px above the middle of the window until the
  inverse carried the height term. With it, `roster` reports the target at exactly
  `512,384` in a 1024x768 window.
- **A trigger file that outlives its game is a live hazard.** A leftover
  `tagpu_scenario.trigger` fired itself into the *next* launch's skirmish. `tacli launch`
  now deletes every stale trigger and result alongside the log rotation: triggers are
  requests, not state.
- **No spawn hitch at 400 units** (open question 4). 402 creations and 400 orders in one
  visit, 0.2 s of CLI round trip including the poll, no visible stall and no dropped
  frame. `stagger_ticks` is not needed.
- **The result file is ASCII.** The fork `\u`-escapes every byte over 0x7F one byte at a
  time, so a UTF-8 em-dash in a C string literal reaches the agent as mojibake. Comments
  may be typographic; runtime strings may not.
- **`on_error: "skip"` never reached the fork.** The fork's skip path was right from the
  start — a hand-written wire with one bad name creates the other two and reports the
  ordinal that failed — but layer 2 refused the whole file first, so no author could ever
  get there. Layer 2 now warns and passes the name through untouched. Dropping the entity
  in Python instead would mean renumbering ordinals and orphaning any order or camera that
  named it; the fork already re-checks every name, so per-entity best effort belongs
  exactly where it can be per-entity.
- **`setup.players[].metal/energy` hold at the apply point only beside a `storage`.** The offsets
  are right (confirmed against a live read: `PlayerStruct` stride `0x14B` at `main+0x1B63`,
  `fCurrentEnergy +0x8C`, `fCurrentMetal +0x98`, storage at `+0xA4`/`+0xA8`) and the write
  lands — the result's `players.wrote` shows the figure back. But TA's economy pass
  `0x401360`, which runs once every 30 ticks for each local player (`0x46507D..0x465092`,
  `0x465539..0x46555A`), recomputes storage from the units a player owns and clamps the level
  to it (`0x401AB3..0x401B27`) [DISASSEMBLED]: 4321 against 50 storage read 50 again within a
  second. So did 12, which the clamp does not explain: the pass carries the level forward —
  the old level plus production (`0x401A1D`, `0x401A25`), less expense (`0x401A4D..0x401AB1`)
  — rather than overwriting it, so why 12 rose to 50 is open. A candidate for the storage of
  50 [INFERRED, unmeasured]: `clear_existing` kills the commanders, a commander's death clears
  player `+0x149` bit 0 (`0x486512..0x48651F`), and without that bit the pass stops adding the
  launch-time base storage `+0xDC`/`+0xE0` (`0x401941`, `0x401988..0x4019AA`). Every setter of
  the bit but the saved-game loader (`0x466200`, which restores it) makes that storage at least
  200: the skirmish seat setup (`0x496F5D`), the network setup (`0x4977D8`), `0x496E90`
  (`0x496EA1`), whose callers are `0x465F42` and the Deathmatch respawn (`0x46540F`), and
  `0x497080` (`0x497114`), which nothing calls. **The `storage` key is that base storage**: the
  applier makes the seat setup's own writes (`0x496EE0`: the bit at `0x496F5D`, the floats at
  `0x496F64..0x496F97`) before the level writes, so the pass adds it to the storage it
  recomputes and a level at or below it survives the clamp. The compiler's warning fires only
  for a level with no `storage` beside it. Launch-time resources still come from `scenario
  load` (phase D, below).

**D — `scenario load` end to end. BUILT 2026-09-01.** `cmd_scenario_load` composes the
verbs that already worked: launch carrying `setup`'s launch half, the shell path by gadget
name, a wait for a world, a read-back of the map the engine really loaded, then `apply`.
**No fork change was needed** — phase D is composition plus the launch half `apply` drops,
and the C side is untouched.
*DoD, met on `dojo1` / Two Continents*: `tacli scenario load dojo1 200v200` goes from a
stopped instance to 402 entities, 400 orders, `failed 0` and the camera on the wreck
between the two waves in **6.4 seconds**; `glshot` shows the collision with TA's own status
line reading `Wreckage M:564` and `Rocko: Under Attack`. The `shootall` A/B is **VERIFIED**
— see *Engine switches* above; `scenarios/shootall-ab.json` ships so it can be re-run.

**What phase D added, and what the live runs corrected:**

- **`setup.unit_limit` is real, and it is a launch-time key.** `write_totala_ini` now
  composes `[Preferences]` from what is asked for instead of branching on sound alone, so
  `NoDirectSound` and `UnitLimit` coexist and neither drops the other. With
  `unit_limit: 500` the engine reads `MaxUnitNumberPerPlayer` **500** (250 unset) and sizes
  its array to `array_slots` 5000 (2500 unset) — which is exactly why raising the limit in
  a running game cannot work, and why this belongs to `load` and not to the applier.
  `launch --unit-limit` exposes the same knob on its own.
- **Unit indices are handed out in per-player blocks of the limit.** Player 0's units are
  `idx=1..500` and player 1's start at `501`, so `roster` reads back whether the limit took
  without a peek. (TAF's protocol notes say the same: a commander is `unitId % maxUnits == 1`.)
- **Open question 5 is answered: the loaded map is readable, and the fallback is real.**
  `*(main+0x391E9) + 0x204` reads `"Maps\Two Continents.TNT"` in a live game — the offsets
  from `tamem.h` are right. Asked for a map that does not exist, TA silently loaded
  **`Maps\Canal Crossing.TNT`** instead and said nothing, and with `--any-map` all 402
  entities applied to it *without one out-of-bounds error*: Canal Crossing is large enough
  that the Two Continents coordinates are all in bounds, just on the wrong terrain. That is
  precisely the silent wrongness the check exists for, so `load` compares the stem,
  case-folded, against `setup.map` and **refuses to apply on a mismatch**; `--any-map`
  overrides. Layer 2 already catches an unknown map *name* before anything launches, so
  this check covers what layer 2 cannot see: a map the shell lists and the engine then
  declines to load, and any name that reaches the registry past validation (`--map`).
- **`--player`'s fields are positional, and an empty one now means "leave that key
  alone"** — `--player 0:1::3` sets a colour without inventing a side. `setup.players`
  compiles straight to these strings rather than writing the registry a second way, so a
  scenario and a hand-typed launch cannot disagree about what slot 0 means.
- **`load` is a clean start, and refuses rather than assuming.** On an instance that is
  already running it stops nothing unless `--restart` is given, and the refusal names
  `apply` as the other thing the author might have meant.
- **A menu click is confirmed before the screen changes.** TA answers a click through its
  own `UIChange_f` on the frame the click arrives and pushes the new screen a frame or two
  later, so a settle window sized for the transition is wasted: `load` reports the screen
  it clicked *on* plus the engine's confirmation, and the next step's screen says where
  that click went. Widening the settle to 5 s changed nothing and was reverted.
- **The overlay's own `units: alive=N` is the live signal.** A non-zero count is proof of a
  world in memory. Zero is not: that line also appears at the *menu*, where the struct is
  readable and the world is not there yet, so waiting on the bare word would apply into
  nothing.
- **Starting resources are a launch-time setting, and the knob was hiding in plain
  sight.** The skirmish registry key carries `Player<N>Metal` and `Player<N>Energy`
  alongside the `Controller`/`Side`/`Color` this tool already wrote — six values a seat,
  defaulting to 1000 — and they set the player's **storage** as well as their level: 3000
  metal asked for reads `fCurrentMetal` 3000 *and* `fMaxMetalStorage` 3000, TA's own bar
  reads `3000/3000`, and it is still 3000 half a minute later. So phase C's finding was
  right and incomplete: the engine recomputes storage from owned units *in a running
  game*, which is why the applier's write evaporates, but at game start the skirmish
  setting establishes both, and the storage lasts while the commander lives: its death
  clears `+0x149` bit 0 (`0x486518`), after which the economy pass stops adding the base
  storage `+0xDC`/`+0xE0` the setting wrote (`0x401941`). `setup.players[].metal/energy` now
  works through `load`, `--player` grew the two fields
  (`N:controller[:side[:color[:metal[:energy]]]]`), and the compiler's warning fires for
  every verb *except* the one that can honour it. Details and the whole key:
  `cmdline-options.md`.
- **Skirmish registry state is sticky, by design.** What a run does not name it inherits
  from the run before — that is TA's own model (the setup screen remembers), and it is
  already true of `side` and `color`. A scenario that wants a specific figure has to say
  so. The ally group is the exception: a declared player always writes one, 5 when the
  scenario names none, because an inherited alliance changes what every seat sees; `load --json` reports the exact `--player` flags it launched with, in
  `loaded.players`, so the answer is never a guess.
- **"From nothing" includes the instance.** `scenario load dojoD one-unit` on a name that
  had never existed cloned the prefix, mirrored the gamedir, launched, drove the shell and
  put the commander at exactly `1600,1600`, dead centre of the window, in **7.8 seconds**.
  Its player 1 came back as `idx=251` — the stock 250-block, next to the 501 the
  `unit_limit: 500` run produced, which is the control for that reading.

**E — `scenario dump`.** Live game → JSON: units, features, camera, setup. Orders are **not**
dumped in v1 (`UnitOrders` at `+0x5C` is an un-RE'd linked list); a dumped file is marked
`"source": "dump"` with an explicit note of what was not captured, so nobody mistakes a
situation snapshot for a savegame.

## Open questions

1. ~~**`shootall` semantics**~~ — **ANSWERED, phase D.** Six idle Peewees and an enemy
   Solar Collector in range: untouched for 45 s with the bit off, a wreck within 45 s with
   it on, and nothing moved either way. Idle units engage enemy *buildings* in range only
   with `0x400` set. `cheats` was not needed. The A/B ships as `scenarios/shootall-ab.json`.
2. **The FBI `Corpse=` offset** inside `UnitDefStruct+0xA8..0x13D` — unlocks
   `{"type": "ARMCOM", "as": "wreck"}` without a corpse-name lookup.
3. **`UnitOrders` layout** (`+0x5C`) — gates order round-tripping in `scenario dump`.
   `Pos` is three 16.16 dwords at `+0x22`/`+0x26`/`+0x2A` in `(x, altitude, depth)`, written
   verbatim from the order call (corrected 2026-09-04; phase C had recorded whole world units
   in the screen convention, which was wrong). The flag word at `+0x42` is the other field
   that matters and only two of its bits are known: `0x40000` picks the `unit+0x60` list head
   over `+0x5C` when an order is unlinked, and `0x4` exempts an order from the wipe `0x43ADC0`
   does on a `shift = 0` call. Neither is named.
4. ~~**Spawn hitch at 400 units**~~ — **ANSWERED, phase C.** 402 creations and 400 orders
   in one visit to the detour: no visible stall, no dropped frame, 0.2 s of CLI round trip
   including the poll. `stagger_ticks` is not needed and is not being added.
5. ~~**Registry map name vs reality**~~ — **ANSWERED, phase D.** `GameingState.TNTFile`
   (`*(main+0x391E9) + 0x204`) reads `"Maps\Two Continents.TNT"` live, and `load` refuses to
   apply when its stem is not the map the file asked for (`--any-map` overrides).
6. **`load`/`unload` order constants disagree between the two corpora.** TA's Delphi table
   has `unload`(5) `load`(6); TADR's C++ `ordertype` enum has `LOAD = 5` `UNLOAD = 6`. The
   compiler follows the Delphi table. Neither is exercised by anything built so far, and
   one transport unit settles it.
7. **`ActualUnitLimit` (`main+0x37EEA`) reads 0** in a stock skirmish while
   `MaxUnitNumberPerPlayer` (`+0x37EEC`) reads the expected 250 — and still reads 0 with
   `UnitLimit=500` in `totala.ini`, where `MaxUnitNumberPerPlayer` reads 500 and the unit
   array grows to match. So the field is not the live limit under any setting reached so
   far; phase D's launch path made the question sharper rather than answering it.
8. **`clear_existing` never reaches the unit array's last slot.** `snapshot_existing` in
   `tagpu_scenario.c` walks while `u + 0x118 <= end`, reading `main+0x1435B` as one past the
   array, but it is the last slot itself (inclusive, `0x4855D6`; engine map), so a unit there is
   not cleared. That slot is the last of seat 9's block, used only once a tenth player's block is
   full. Found 2026-09-29, not fixed.
