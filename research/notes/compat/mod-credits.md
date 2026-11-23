# Who makes each mod

## Summary

The five mods Impure supports ([the setups](setups.md)) and the people behind each: who leads it,
who contributed, and where it lives. Use this page when writing credits for the Mods screen, when
asking a mod's authors something, and before searching the web again. The per-mod deep dives
hold the binary evidence; this page holds only the people.

Established 2026-11-22 from each mod's own site, the TAUniverse forum, the text the mods give
about themselves (`mods/<id>.json`, whose `show` block the Mods screen prints) and the deep dives
already in these notes. Every name below is a public handle as the mod or its forum gives it.

| mod | version Impure runs | lead | home |
|---|---|---|---|
| Total Mayhem | 11.3.0 | **gamma** (@gammata) | `mayhem.tauniverse.com` |
| ProTA | 4.8 | **TAG_Venom** | `prota.tauniverse.com` |
| Escalation | GOLD 10.2.0 | **Wotan** and **The Registered One** | `taesc.tauniverse.com` |
| TA Zero | Alpha 5 | **Vohvelieläin** | `zero.tauniverse.com` |
| TA Twilight | 2.0 Beta 98 | **Twilight** (the modder's handle) | `twilight.tauniverse.com` |

The catalog's `author` field credits TA Zero and TA Twilight only as "The TA Zero team" and "The
TA Twilight team", and neither entry has a `show` block.

## Total Mayhem

Lead and main author: **gamma** (@gammata), of Mayhem Inc. ([deep dive](../deep-total-mayhem.md)).
The mod's own text credits the following:

- **thaldren**: the TA ddraw patch developer, who carried on the recorder and megamap work.
- **keeper** (mnhebi): the colour mod and the music player.
- **m1garland** and **archdragon**: 3D models.
- **plasmoidthunder**: unit pictures and build-button art.
- The recorder and megamap's earlier authors (the SYs, Xon, Rime, Xpoy), and ProTA's team as the
  balance reference.

gamma also publishes gammata's drop-in (`github.com/gammata/TA-Unofficial-Patch-Install`), the one
setup where Impure never loads ([the setups](setups.md)).

## ProTA

Led by **TAG_Venom** ([deep dive](../deep-prota.md); the patch set is "by Venom"). The mod's own
text lists these main contributors: TAG_Venom, TAG_ROCK, PRO_rANDY, Tiptushi, TAG_Metn, timmyfred,
TAG_Sensation, FFAxPostal, TAG_Dominator, Gnug215, OZ_coolnick, BTU_Natas, TAG_Mastah and Gnug115.
The full list is at `prota.tauniverse.com/credits.html`.

## Escalation

Created and maintained by **Wotan** and **The Registered One** (TRO), with **WaRLOrD** (build
pictures, menus, missions, tilesets), **Losparkeros** (renders, art, guides) and **TAfan97** (AI)
([deep dive](../deep-ta-esc.md), *Project status, team, distribution*, from the readme). The 10.2.0
release text also credits the following:

- **Axle**: the TDRAW/TAESC.dll updates.
- **Losparkeros**: the build art, box art and intro video, and testing.
- **Rampage**, **Exe**, **Lemminkäinen**, **Harald** and **Stag_Jr.**: testing.

## TA Zero

- **Vohvelieläin**: the lead and principal author. They sign every release post on the mod's
  site, from 2013 to Alpha 5 and map pack 1f (2024-12-24). A copyright line in the mod's unit
  files names them too ([deep dive](../deep-ta-zero.md)).
- **N72**: until 2013, the build pictures, much of the technical work, the website and the news
  posts. The site's 2016 post *Breaking the silence* says so and says N72 has since disappeared.
  N72 also signed the Alpha 4 post (2013-10-02).
- **TaShadan**: a mapmaker and community contributor, not a developer of the mod. From 2013 to
  2016 they ran the *Mappack application* thread in TAUniverse's TA Zero forum. It holds fourteen
  maps offered "to be part of the next TA Zero mappack or a community mappack", **6P Wild Hunt**
  (2014-02-20, start positions for up to ten players) among them. The suite's `tazero-wildhunt`
  setup plays that map, taken from TA Forever's map vault. TaShadan also wrote a TA Zero beginner
  guide, ran a TA Zero YouTube channel and promotes the mod on Steam. On Steam they describe the
  mod in the third person and do not claim to have made it.
- **ajh2794**: ddraw fix version 10, bundled with Alpha 4d (2019).

The project began in January 2009 as *TA: Excess II* (the deep dive's XS_II) and was renamed TA
Zero in January 2012 (the site's *Timeline*).

## TA Twilight

Created by the modder **Twilight**. UberHack led to Caydr's **Absolute Annihilation**. When Caydr
moved to the Spring engine, Twilight took over the OTA version with Caydr's permission, in
November 2005, and released "Twilight Betas" up to 5.7. The mod was renamed and released as
TA: Twilight v1.0 in March 2007. The site was last updated for v1.9 (2011-03-12).

Nothing found ties TaShadan to TA Twilight.

## Gaps

- **Who made TA Twilight's 2.0 Betas** is not established. The mod's site predates them. The TA
  Forever and TAUniverse Twilight forums are where to ask.
- **Whether 6P Wild Hunt reached an official TA Zero map pack** (1c to 1f) is not established.
  Only the forum thread offering it was read.
- **ProTA's and Mayhem's own credits pages** were not re-read here. Their names come from the text
  the catalog carries.

## Reading these sources again

- ModDB's TA Zero page has been deleted (found 2026-11-22).
- `zero.tauniverse.com`, `twilight.tauniverse.com` and ModDB answer HTTP 403 to a scripted
  fetch. A real browser gets through their Cloudflare check, and that is how the pages above were
  read.
- TAUniverse forum threads are readable in a browser.

## Sources

- `zero.tauniverse.com`: the release posts on the home page, *Timeline* and *FAQ*.
- `tauniverse.com/forum/showthread.php?t=43725`: *Mappack application*, TaShadan's TA Zero map thread.
- `steamcommunity.com/app/298030/discussions/0/597403078453374443/`: TaShadan's TA Zero thread.
- `twilight.tauniverse.com`: the About page and its history of the mod.
- `mods/mayhem.json`, `mods/prota.json`, `mods/escalation.json`: each mod's own text, the `show` block.
- `mods/tazero.json`, `mods/twilight.json`: the `author` fields.
