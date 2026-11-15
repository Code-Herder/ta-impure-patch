# The mod's rules

Simulation rules a mod's catalog entry turns on. **Every rule is off** for the stock game, for an
unidentified mod and for every mod whose entry leaves it off: the original game plays none of
them, and a rule exists only so that a mod built for one can play as its authors meant. The plan,
its decisions and its landings: [the plan note](../tadr-port/mod-rules.html).

| rule | what it does | on in |
|---|---|---|
| `proportional_repair` | a repair heals maxHP·t/BuildTime a call, the remainder carried | Escalation |
| `share_guard` | not built yet | Escalation (the entry; no code reads it yet) |
| `air_wrecks_fall` | not built yet | none |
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
  `SIM_FEATURE(mod_rule_repair, SIM_PUPPET_OWNER, "rules-repair")`.

MEASURED on `scenarios/rules-repair.json` (gamespeed 10; two ARMLLT at 10 % health, maxHP 750,
BuildTime 4662; an ARMCOM, t = 10, and an ARMCK, t = 2; two ARMFUS for the energy): with the
rule off both towers heal 1.05 HP a tick; with it on the Commander's heals 1.66 a tick and the
construction kbot's 0.35, where 750·10/4662 = 1.61 and 750·2/4662 = 0.32 a call (the reads land a
few ticks either side of the window). Under the rule a weak repairer heals slower than stock and
a strong one faster.

## Gaps

- The share guard, air wrecks falling and the off-map margin are not built: their keys are read
  and latched, and nothing reads them.
- The rules are not shown to the player anywhere (the Mods screen does not list them).
- A network game launched by a lobby without a visit to the main menu is not checked: if the
  exe hash is taken before any selection, it folds the attach-time rules (all off) while a later
  selection could latch the mod's.
- The exe hash folds which rules are on, not the version of each rule's code: two Impure builds
  whose code for one rule differs are not told apart by it.
