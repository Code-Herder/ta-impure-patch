# The mod's rules — the plan

## Summary

TADR's Escalation build changes four simulation rules for that mod alone: the repair rate, a guard
against sharing abuse, aircraft wrecks that fall, and an anti-air margin past the map's edge. This
plan brings them into Impure as **rules a mod's catalog entry turns on**, our own code against the
exe, never TADR's. The module as it stands: [the mod's rules](../modules/mod-rules.html).

## Decisions (owner, 2026-11-14) [DECIDED]

- **Every rule is off unless a mod's entry turns it on.** The original game plays none of them; the
  built-in layer (stock, an unidentified mod) is all off, and every catalog entry names every rule.
- **Escalation plays as its 10.2.0 release ships.** Its `TAESC.dll` is byte-identical to TADR
  v2026.8.6, whose `config_escalation.h` compiles in `REPAIR_RATE_FIX_ENABLE` and
  `SHARE_ABUSE_GUARD` only, with no repair multiplier. So Escalation's entry turns on
  `proportional_repair` and `share_guard`; `air_wrecks_fall` and `offmap_air_margin` are off for
  every mod (the first built, the second not yet), ready for a later Escalation release that ships them (TADR's dev branch has
  them, and the ×3 repair multipliers, in no Escalation release).
- The port's standing rules hold ([overview](overview.md#standing-rules-decided-2026-09-23)):
  multiplayer as TADR, with no handshake beyond the exe hash; patches for the whole process; fail
  closed; no runtime opt-out for a simulation change; TADR's safety arguments re-checked.

## Design

- Rules in the catalog (`"rules"`, checked by `modpack.py` and `tagpu_modcat.c`), frozen with the
  profile's policy at the match's start, published as one word for the loader thread.
- **One set a level**: latched into `SIM_STATE` at the unit array's allocation (`hit_reset`), so a
  recording carries its rules and a replay never asks the local catalog.
- Folded into the exe hash when any is on, so peers with different rules do not match.
- Each rule's sites always installed, in the fail-closed table; off runs the image's own code.
- A test lever, `tagpu_rules.on`, turns a rule on over the stock game's units, so each rule's
  replay test group needs no mod installed (`tools/rules_fixture.py`).

## Landings

| # | what | state |
|---|---|---|
| 1 | the plumbing: catalog key, `MODGAME`, profile layer and lever, the level's latch, the exe hash | landed on the branch (5ccfcc8b, reviewed) |
| 2 | `proportional_repair`: `0x41BD10` replaced, carries per repairer and target; test group `rules-repair` | landed on the branch (5ccfcc8b, reviewed), measured |
| 3 | `share_guard`: TADR's structure rate limit (the `.take` half has nothing to guard under Impure, whose console has no `.take`) | landed on the branch (f204eb46, reviewed), measured in a network game |
| 4 | `air_wrecks_fall`: a wreck made in the air falls to the ground (`0x486434`) | landed on the branch (b324b5c6, reviewed); the fall itself not measured (stock content makes no air wreck) |
| 5 | `offmap_air_margin`: anti-air reaches aircraft that far past the map's edge (`0x465AFD`, `0x49BD88`, `0x49A12C`, beside B1/B2's edge fixes) | not built; open. Its catalog key is read, checked and latched, and nothing reads it |

Landings 1–4 land on main together (2026-12-04), with the replay gate over every test group the
rules name; landing 5 is left open and lands on its own when it is built.

## Open

- Whether the Mods screen should list a mod's rules for the player (not asked yet).
