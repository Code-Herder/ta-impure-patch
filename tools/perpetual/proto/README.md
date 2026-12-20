# Perpetual Obliteration: rules prototype

A throwaway 2D browser game for trying the mode's rules before any of them is built for real. It
answers one question: are these rules fun? Nothing here is the game's code, art pipeline or
netcode, and none of it is meant to be kept.

## Run it

    tools/perpetual/proto/run.sh            # then open http://127.0.0.1:8791/

The page is plain ES modules with no build step and no dependencies; `run.sh` only serves the
folder, because a browser will not load modules from a `file://` address. Edit a file, reload.

## The demo

You spawn in the starting city, at the west end of a 13000 × 5000 map, with a Commander, five
Peewees, five Thuds and a mobile HQ. The road runs east through three metal fields, each held by
an enemy base one level harder than the last: Ridgefield (level 1: six Light Laser Towers, two
Gaat Guns), Black Gate (level 2, where the enemy keeps its own mobile HQ) and The Crucible
(level 3, with a long gun that outranges everything you have). A river runs between you and
Ridgefield, crossed on foot only at two fords. Destroying an enemy HQ leaves its field neutral;
have the Commander build a Field HQ in its middle to take it for your faction, towers and
extractors included. From then on the field runs itself, and the enemy comes for it. Bring its
metal home with a line of relay posts. Taking The Crucible ends the war. Nobody is beaten on the
way: a lost Commander or mobile HQ comes back at the starting city. Westwatch, an allied outpost
on the west bank by the southern ford, is of your faction and shares supply with you if both
sides choose to.


| Rule | What the demo does |
|---|---|
| Travel | Units walk, or ride in the mobile HQ, and go round what they cannot cross. |
| The land | Rock stops everything on the ground. Water stops kbots, vehicles and the HQ; hovercraft cross it. A ford (shallow water) and forest slow whoever crosses. Aircraft ignore all of it. Craters and hills are only drawn. |
| Mobile HQ | A square transport on wheels with a laser turret on each side, radar and sonar. It has two modes. In **transport mode** it drives. In **base mode** it stands still, makes metal and builds units, and its supply area is twice as wide. Deploying takes 5 s and packing up 30 s. |
| Loading | Press L and drag a circle over units: they walk to the HQ, which drives to meet them. Press U and drag a circle: the HQ drives there and sets everyone down inside it. A Commander aboard still commands, from where the HQ is. Those aboard spend no fuel, and are lost if the HQ is. |
| Build bays | In base mode one bay builds kbots, vehicles and hovercraft, the other aircraft, each with its own queue. A unit is paid for as it is built, at the game's own cost, and a short stock slows the bay. |
| Stock | One side-wide stock of metal and energy. The Commander stores 1000 of each and the HQ 1000 more. The HQ makes 5 metal in base mode and 100 energy in both modes; driving uses 50 energy. A held field keeps a store of its own (500 of each). |
| Supply areas | The Commander and every HQ carry one, the blue disc (230; a deployed HQ's is 460), and a held city or a field held by a faction is one. Inside an area that feeds it a unit spends no fuel, refuels (paid in energy) and is repaired (paid in metal). An area feeds its own side, and the sides that side shares with. Where two areas of different stores touch, a store that shares gives the other metal and energy until both are equally full: the dashed lines on the map. |
| Sharing | Each side chooses whether to share its supply with an ally; the choice is offered while one of your areas touches theirs. In this prototype you set the ally's choice too. Only allies can share. |
| Command range | Units answer to command only inside a wide circle around the Commander or around a finished Field HQ of their faction (1200 each, against 460 for a deployed HQ's supply area). A unit cannot step out of the circles. One that command leaves behind shuts down: it neither moves nor fires, keeps its order, and takes it up again when a circle reaches it. |
| Fuel | A unit carries energy. Outside every supply area that feeds it, it spends it moving and on every shot, and none standing still. With none left it shuts down, as above, until a supply area reaches it. The Commander has its own reactor. |
| Enemy ground | Inside a field an enemy faction holds, no supply area gives a unit energy, whoever the area belongs to; repairs go on. It lasts until the field's HQ falls and the field goes neutral. |
| Wild machines | Packs roam or patrol, attack what they see, chase as far as their leash, then go back. |
| Enemy base | A field run by the enemy, and nothing in it is free. Its extractors and solar collectors fill the field's store (the enemy HQ makes no income of its own). From that store its bay keeps two builders and a garrison, refills the gangs that have their home there, and its towers pay for every shot (15 energy a Light Laser Tower, 75 a Gaat Gun, 150 a long gun): destroy the collectors and the towers go dark; destroy the extractors and nothing is replaced. The builders repair what is damaged, rebuild what is destroyed where it stood, and add towers from the base's plan while the store is nearly full. The garrison never chases past its leash. Bases further east are a level higher: more towers, a larger garrison, and at level 3 a long gun. The enemy shoots only what one of its units or towers can see. |
| Taking a field | A field is held by the faction whose HQ stands in its middle, never by one side. Destroying that HQ leaves the field neutral; its towers keep shooting while its store has energy, and what is left of its garrison fights on as a gang. A Commander takes a neutral field for its faction by building a Field HQ in its middle: 500 metal and 2000 energy. Everything standing in the field goes with it, towers included. Nothing else is built in a field until a faction holds it, and then only by that faction's sides. |
| Building | The Commander raises a frame where it is told, within build range of its edge, paid for as it rises; work halts while an enemy is close by. A frame can be shot, and a destroyed one ends the order. Extractors go on metal patches, solar collectors on open ground. |
| Extractors and solar | What is built in a field belongs to the field, never to a side, and changes hands with it. Its extractors take energy from the field's store and put their metal in it (the game's figures: 3 used; a solar collector makes 20). Short of energy, they run at the share the store can feed. A Field HQ carries no supply area of its builder's: what a field makes stays in its store until a supply line carries it away, or a Commander or mobile HQ of its faction stands in it. A collector outside any field feeds your stock. |
| Fog | Enemies show only near your units, your allies' and your base. One on radar is a red diamond. Nothing on the map is submerged, so sonar finds nothing yet. |
| A field runs itself | A field your faction holds keeps, from its own store, two builders and a regiment of five, built by its HQ's bay only while the store is above half. The builders repair and rebuild the field as it was laid out: every structure a player built there has its place, and a lost one is raised again on it. The regiment guards the field and never leaves it, unless a player gives it its one patrol loop (the field's panel). Nobody selects or orders a field's own units. |
| The dark site | A raid alone never takes a field of your faction. When its Field HQ is down to 20 % of its armour the site shuts: the HQ cannot be hurt, the extractors, collectors and bay stop, and it mends until 50 %, then relights. |
| The enemy's master AI | One AI directs the wild side. Every few minutes it sends a raid at a field you hold or at a supply line: the nearest free gang and a party from the nearest base's garrison, timed to arrive together, home again when it is over. A field you capture is counter-attacked 90 s later. The enemy has its own mobile HQ, parked at Black Gate: when a raid has shut one of your sites it drives there, breaches the Field HQ, deploys and raises an enemy HQ in its place. That is the only way you lose a field, and one set-back. Destroy the mobile HQ and its home base builds another. The enemy does not grow with time. |
| Neighbours | When a field your faction held is lost, the nearest field you still hold within reach retakes it by itself: its regiment musters at a larger size, marches, destroys the enemy HQ, and one of its builders raises the Field HQ. The field's builders then rebuild the lost field as it was laid out. |
| Supply lines | A builder raises relay posts (P), and a player links them two by two by hand (K), no more than 700 apart. Posts joined by whole links are a line; a line plugs into every store with a supply area one of its posts stands in: a field's, the home city's, your own stock where the Commander or the HQ is. Metal and energy go from the stores served last to the stores served first (your stock, then the city, then the fields, unless you change the order in the War panel), each link carrying 6 metal and 60 energy a second. A field keeps half its store. A full link shows amber: click it in link mode to raise it to Mk 2 (150 metal, 2.5 times as much). A destroyed post cuts its links, red; rebuilt on its place, they carry again. |
| Towers on a line | A tower built within 220 of a relay post fires on the line's energy, drawn from the fullest store the line reaches; cut off from every store it is dark. A tower inside a field fires on the field's store, and one in your own supply area on your stock. |
| Builders | The ground bay builds Construction Kbots. A builder takes build orders like the Commander (not a Field HQ), and three standing orders: area repair (R, drag a circle: it mends and rebuilds what is inside), patrol (O, click a loop: it mends along it), and guard the HQ (V: its build power is added to the HQ's bays). A bay set to repeat builds its queue again and again. |
| Wrecks and reclaim | Whatever is destroyed leaves a wreck holding 60 % of the metal it cost (a frame: of what had been put into it); the Commander and a mobile HQ leave none. A wreck is nobody's: any builder, the Commander included, reclaims it (E, then click a wreck or drag a circle; or right-click a wreck), at 0.15 metal a second for each point of its build power, and the metal goes to the store that pays for that builder: your stock, or its field's. A builder on a standing order reclaims the wrecks in its scope when nothing there needs mending and its store has room, so a held field clears its own ground, and so does a wild base: an attack that fails feeds it. A structure built where a wreck lies clears it. A wreck gives no energy, blocks nothing, and rusts away after ten minutes. |
| The camp | A deployed mobile HQ raises a camp round itself from one plan, drawn on the camp-plan screen (Y): up to eight towers and solar collectors within 300. It builds them itself from your stock, rebuilds what is destroyed, and takes them down when it packs, with 80 % of their metal back. |
| The army's AI | While the mobile HQ is deployed, a stand-in for ImpAI orders your fighting units: it defends the camp, forms up six strong, attacks the nearest enemy within reach, sends a unit low on energy or armour back to refill, and pulls back when a third is left. The switch is in the HQ's panel and the War panel; off, the army is yours. You always drive, deploy and pack the HQ and move the Commander yourself. |
| No defeat | A lost Commander or mobile HQ comes back at the starting city ten seconds later: a set-back, counted in the War panel. The home city has a store of its own (3000 of each) that its income fills. Taking the last field ends the war. |

Controls are listed along the bottom of the page.

## Where to change things

| To change | Edit |
|---|---|
| A rule's numbers (range, fuel, income, the HQ's times) | `src/config.js`, or the Tuning panel while playing |
| A unit: speed, armour, weapon, fuel tank, cost; what each bay builds | `src/data/units.js` |
| How the HQ loads, unloads and changes mode | `src/sim/systems/hq.js`; its bays are `bays.js` |
| The map, its land features, the fields with their levels and bases, the starting army, the packs and their homes, the default camp plan, the objectives | `src/data/scenario.js` |
| What each kind of unit can cross, and the paths round the rest | `src/sim/terrain.js` |
| Taking a field, the Field HQ, where things may be built, extractors and solar | `src/sim/field.js`; building is `src/sim/systems/build.js` |
| Supply areas, what they feed, what passes between stores | `src/sim/supply.js`; sharing is `orderShare` in `src/sim/orders.js` |
| How a field runs itself, the dark site, a neighbour's retake | `src/sim/site.js`; a structure's place in a layout is `src/sim/layout.js` |
| Builders' repairs and standing orders | `src/sim/systems/mend.js` |
| Wrecks, what they hold, reclaiming them | `src/sim/wrecks.js` |
| The enemy's raids, counter-attacks and its mobile HQ | `src/sim/systems/master.js` |
| Supply lines, link caps, priorities; what a tower fires on | `src/sim/line.js`, `src/sim/power.js` |
| The camp and the army's AI | `src/sim/systems/camp.js`, `src/sim/systems/army.js` |
| The other sides and their factions | `sides` and `factions` in `src/data/scenario.js` |
| How a rule works | its file under `src/sim/systems/` |
| Which rules run, and in what order | the list in `src/sim/sim.js` |
| What the player can order | `src/sim/orders.js` and `src/view/input.js` |
| How it looks | `src/view/`; the land is painted by `drawland.js` |

`src/sim/` never touches the page. `src/view/` reads the world and gives orders only through
`src/sim/orders.js`.

The Tuning panel's **Copy changes** puts every changed value on the clipboard as
`{ "path": value }`, ready to carry back into `src/config.js`.

## A balance check with no page

    node tools/perpetual/proto/test/headless.mjs 8                           # eight seeds
    node tools/perpetual/proto/test/headless.mjs 8 enemy.defencePower=0.5    # with a value overridden
    node tools/perpetual/proto/test/headless.mjs 4 walk                      # the starting army on foot
    TRACE=1 node tools/perpetual/proto/test/headless.mjs 1                   # one line a minute: the siege as it goes
    node tools/perpetual/proto/test/hq.mjs                                   # the mobile HQ's rules
    node tools/perpetual/proto/test/field.mjs                                # the land and the field's rules
    node tools/perpetual/proto/test/supply.mjs                               # supply areas and sharing
    node tools/perpetual/proto/test/loop.mjs                                 # the base loop: bases, held fields, raids, lines, camp, wrecks
    node tools/perpetual/proto/test/loop.mjs raid                            # only the checks named so

A scripted, careless player plays the scenario for 25 minutes and a table says how each game
went: when the enemy HQ fell, when Ridgefield was taken, the raids sent at it, the times it shut,
the set-backs, whether it is still held, its regiment and towers at the end, and the metal each
side reclaimed from wrecks. It rides the HQ to
the river, deploys it, builds twelve units and attacks by hand (the army's AI is off), and keeps
building while the stock pays; its Commander reclaims a wreck within reach when nothing is close
enough to shoot it. Once the field is clear its Commander builds the Field HQ, an
extractor and solar collectors, and stays. It builds no supply line and goes no further east.
With `walk` it marches the starting army in on foot and builds nothing. It leaves Westwatch
alone.

## Unit pictures

`tools/make_sprites.py` renders top-down sprites of the units from the installed game through
`tools/ta3do`, into `renders/sprites/`. That folder is ignored by git and must stay so: the
pictures show the game's own models. Run it with the project's Python environment. Without the
sprites every unit is drawn as a plain shape and the prototype plays the same.

## Not in it yet

The real ImpAI (the army's AI and the enemy's are stand-ins written for this page), wrecks that
block movement or shots, wrecks shot down to a heap, reclaiming anything but a wreck, capturing
a city's core fabricator, spawning at a held city, more than one Commander,
other players, relay posts or towers better than the first tier, an enemy that targets the
camp, and any balance beyond a first pass: the costs of the builder, the towers, the relay post
and the enemy's machines are round figures.
