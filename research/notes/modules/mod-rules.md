# The mod's rules

Simulation rules a mod's catalog entry turns on. **Every rule is off** for the stock game, for an
unidentified mod and for every mod whose entry leaves it off: the original game plays none of
them, and a rule exists only so that a mod built for one can play as its authors meant. The plan,
its decisions and its landings: [the plan note](../tadr-port/mod-rules.html).

| rule | what it does | on in |
|---|---|---|
| `proportional_repair` | a repair heals maxHP·t/BuildTime a call, the remainder carried | Escalation |
| `share_guard` | the SHARE dialog gives at most 10 structures in 30 s; a larger block is held whole for 30 s | Escalation |
| `air_wrecks_fall` | a wreck made in the air over land falls to the ground | none |
| `offmap_air_margin` | not built yet | none |

## Where a rule comes from

- **The catalog.** `mods/<id>.json` carries `"rules"`, every key present: three switches and the
  margin, a whole number 0..32 (`MODRULES_MARGIN_MAX`). `tools/modpack/modpack.py` refuses an
  unknown key, a missing one, a value of the wrong type and a mutator with rules (a mutator plays
  by its base mod's). `tagpu_modcat.c` `game_rules` reads them into `MODGAME` and refuses the entry
  on any of the same.
- **The profile layer** (`tagpu_profiles.c`): the built-in layer (the stock game, an unidentified
  mod) is all off; a catalog mod's is its entry's. The test lever `tagpu_rules.on` (keys
  `proportional_repair`, `share_guard`, `air_wrecks_fall`, `offmap_air_margin`, one `key=value` a
  line) replaces the catalog's rules for a test; `tools/rules_fixture.py` writes it for a replay
  test group. The player's profile has no rules: they are not a play option.
- **Set at the main-menu selection** with the rest of the policy, on the game thread
  (`tagpu_profiles_game`; the test lever is re-read until the first game frame freezes the policy),
  and **published as one word** (`s_gameWord`, `InterlockedExchange`) for the loader thread
  (`tagpu_profiles_game_any`).
- **Latched once a level.** `rules_level` (`tagpu_patches.c`, THE MOD'S RULES) copies them into
  `s_rules` at every level's unit-array allocation, from `hit_reset` on the loader thread, before
  the level's first tick, and logs `rules: this level plays by …`. Every rule reads `s_rules` and
  nothing else: the latch, which comes before the policy's freeze at the first game frame, is what
  fixes a level's rules. `s_rules` is `SIM_STATE`, so a recording, a replay and a seek play by the rules the
  game was played by, whatever the catalog says on the machine that plays it back.
- **In a network game** the rules fold into the exe hash the peers compare (`fold_rules`,
  `tagpu_modprint.c`; [mods](mods.html)), so two peers with different rules for the same mod
  do not match, as with a different exe. With every rule off the hash is the exe's alone, so a
  stock game's is unchanged.

## The sites

Each rule's sites are written on every launch, in the fail-closed table, whatever the mod. A rule
that is off runs the image's own code — the stock exe's, or the mod's exe where Impure runs one
— so the only cost to a game without the rule is the jump. Rows: [the hook map](hook-map.html),
*Mods: the game rules*.

## Proportional repair

`0x41BD10` is every repair: the four repair orders and the unit tick's HealTime regeneration
([weapons](../engine/weapons.html), *The steps*). Stock asks ceil(maxHP·t/BuildTime) HP and then
caps it at 1 a call, so every repairer heals at one rate whatever its WorkerTime. Escalation's exe
reverses the cap (at least 1, the ceiling). The rule, `rule_heal`:

- **The energy** is the engine's own ceiling, at least 1, computed by the engine's x87 sequence
  and `_ftol` (`heal_energy`) and drawn through the ledger `0x401180`, as stock draws it. A
  refused draw heals nothing and returns 0, as stock.
- **The HP** is maxHP·t/BuildTime exactly, taken in 64 bits; the remainder is carried per
  repairer and target, so over many calls the heal is the true proportion. With t = 0 (a repairer
  with WorkerTime under 30) it draws the energy and heals nothing, as TAESC v2026.8.6 does; stock
  draws nothing, Escalation's exe alone heals 1. Two carries a
  repairer (a regeneration and a repair can both run in one tick); a third target takes the
  first carry, emptied. A unit slot outside the level's count, or outside the allocation (a
  recording restores the count), heals the ceiling, uncarried. The
  heal goes through `0x489BB0` with kind `0x0A`, so the cap at max HP and the network message are
  the engine's.
- **The table** `s_heal` is one row per unit slot, sized once for the build's most slots
  (`TAGPU_LIM_UNITS`·10 + 1), never freed, emptied and re-bounded by `rules_level` each level from
  the engine's own count. Its target column is an `SIMF_ID` unit slot.
- **Differences from TADR's** `RepairRateFix` (v2026.8.6, which Escalation 10.2.0 ships): the
  carries are emptied every level, the last slot of the array has its row (TADR's table is one
  short: `main+0x1435B` is the inclusive last slot), and a maxHP not above 0 heals nothing where
  TADR divides on.
- **On a puppet** it never runs: every caller sits inside the unit tick's owner-type-1/2 block.
  `SIM_FEATURE(mod_rule_repair, SIM_PUPPET_OWNER, "rules-repair stock-rules-repair")`: the same game
  on the raised build and on the stock-limits build, so the replay gate sees the rule run in both.

MEASURED on `scenarios/rules-repair.json` (gamespeed 10; two ARMLLT at 10 % health, maxHP 750,
BuildTime 4662; an ARMCOM, t = 10, and an ARMCK, t = 2; two ARMFUS for the energy): with the
rule off both towers heal 1.05 HP a tick; with it on the Commander's heals 1.66 a tick and the
construction kbot's 0.35, where 750·10/4662 = 1.61 and 750·2/4662 = 0.32 a call (the reads land a
few ticks either side of the window). Under the rule a weak repairer heals slower than stock and
a strong one faster.

## The share guard

The SHARE dialog (network games only) gives units through GiveSelectUnits `0x4933E0`
([units](../engine/units.html), *Giving units away*). With the rule on, a structure (def
`+0x22F` 0) it gives is held instead (`share_give`, at `0x493486`); when the dialog's give ends
(`share_finish`, at its list's free `0x49349C`) the block is given at once if the structures given
in the last 900 ticks plus the block are at most 10, else held whole for 900 ticks with the local
chat line *Sharing N structures - transfer will complete in 30 seconds.* Mobile units are given at
once, as stock. TADR v2026.8.6's ShareGuard rule 1, as Escalation 10.2.0 ships it; its rule 2,
refusing the `.take` chat command, has nothing to guard, since `.take` is Escalation's
`eplayx.dll`, which never runs under Impure.

- **Held rows**: one per unit slot (`s_share`), the GameTime due, the slot's birth stamp (the
  stale-hit fix's `s_hitStamp`, raised by every create of the slot), the type `+0xA6`, the giver's
  and the target's record index. At the give each is checked again — the same birth, type and giver
  (its `+0x96` among the ten records), alive and not pending death, the target active — so a unit
  that died or was given meanwhile, or whose slot another unit took, is dropped. A unit held twice
  keeps the later block. A give to the giver's own record is given as stock, and only a give that
  took the unit from its giver counts against the window.
- **The window**: 64 entries of {GameTime, count}; when full the two oldest merge at the newer
  time, which can only hold a later block longer.
- **Given in the step**: `share_tick` runs in the stub at `0x4954ED`, after the recorder's capture
  and before the unit tick, and gives the due rows in slot order through GiveUnit, as the capture
  order gives in the unit tick. A local target's unit is made by the engine's create, a remote one's
  goes as the engine's `0x14`. On a level that plays a recording it writes nothing (the recording
  carries the rows and the gives' creates); a giver whose record is not of type 1 or 2 gives nothing.
- **All of it is `SIM_STATE`** — the rows, their count, the window — so a seek or a takeover of the
  giver's own recording holds and gives what the game held. `SIM_FEATURE(mod_rule_share, SIM_PUPPET_OWNER, "rules-share")`.

MEASURED in a two-peer network game (Two Continents, allied, the rule on both through the lever,
gamespeed 10), 2026-11-14: twelve structures shared at GameTime 2547 were held, the line was in the
host's chat ring, and all twelve were given by the step (the counters: 0 at once, 12 held, 12 late).
Later, 8 shared went at once, and 4 shared straight after them (12 in the window) were held and
given at GameTime 16914, 900 ticks after their share (between 15929 and 16040 by the reads). Both
peers showed the same owner for every slot.

## Air wrecks fall

The corpse helper `0x486360` spawns a land wreck through `0x486434` and gives it no velocity, and
the feature tick settles a wreck with none where it is ([map](../engine/map.html), the corpse
helper). With the rule on, `wreck_land` takes that call: after the spawn, the wreck of a unit
that can fly (its type's `+0x241` bit `0x800`), a 3DO wreck (def `+0xFE` bit 0 clear, the def index
bounded by NumFeatureDefs `main+0x14253`) whose velocity is all zero and whose `+0x0C` is above the
ground under it by both of the engine's measures — `0x485070` of its own position, as TADR tests
(that ground above the sea byte), and `0x485140`, the tick's own — gets `+0x18 = -1`, so the tick
keeps it and its gravity brings it down to `0x485140`'s ground. A ground unit's wreck is never
given a fall: its altitude is the mean of its footprint's corners, a hovercraft's with a wave on it,
so it can stand above one measure and below the other, and a fall there would be the tick snapping
it up. TADR tests the height alone. TADR's AirCorpseFall (its dev branch, in no Escalation release),
taken on the land path's call alone rather than at the join of all three paths. The replay makes a
recording's corpses by calling `0x486360`, so it runs on a puppet too, by the recorded rules:
`SIM_FEATURE(mod_rule_wreck, SIM_PUPPET_RUNS, "rules-wreck")`.

MEASURED on `scenarios/rules-wreck.json` with the rule on, 2026-11-14: the site is in the table,
it takes the land spawns (two, an ARMPW's and the CORLLT's), and it gives them no fall (`kicked`
0).

## Gaps

- **The fall itself is not measured.** Stock content makes no wreck in the air: a crashing
  aircraft dies on the ground, and a transport's cargo and two synthetic flyers (one
  self-destructed at height 247) made no land-path spawn. The case is a mod's own aircraft whose
  death leaves a corpse in the air; the rule is off for every mod until one ships it. So no replay
  test group runs the line that writes the fall either: `rules-wreck` reaches `wreck_land` and its
  refusals only.
- The off-map margin is not built: its key is read and latched, and nothing reads it.
- The share guard's give is reached only in a network game, and no replay test group plays one
  through the SHARE dialog: `rules-share` (a skirmish) reaches its per-level reset and its step
  hook, not `share_give`, `share_finish` or `share_release`. Its live measurement is the evidence.
- The guard runs on the giver's machine only: a network recording made by another peer carries
  no held rows, so a takeover of it inside a hold leaves the held structures with the giver's seat.
- No replay test group plays a held block's gives, which the step makes after the recorder's
  capture (creates and deaths in the unit phase, before the tick's first turn): the gate names
  them UNCOVERED, and landing past that is the owner's decision.
- A held block's chat line is shown at the share, on the game thread, and is not recorded: a replay
  does not show it.
- The rules are not shown to the player anywhere (the Mods screen does not list them).
- A network game launched by a lobby without a visit to the main menu is not checked: if the
  exe hash is taken before any selection, it folds the attach-time rules (all off) while a later
  selection could latch the mod's.
- The exe hash folds which rules are on, not the version of each rule's code: two Impure builds
  whose code for one rule differs are not told apart by it.
