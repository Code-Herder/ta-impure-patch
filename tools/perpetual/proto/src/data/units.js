// The unit table. One entry per type; a scenario places units by these keys.
//
//   sprite   file name under renders/sprites/ (tools/make_sprites.py); a plain shape is drawn
//            when the file is missing
//   size     drawn width in world pixels          radius  body, for spacing and hits
//   speed    pixels per second (0: a structure)   sight   how far it sees
//   rank     place in a formation: 0 front, 2 back
//   fuel     { cap, idle, move } energy and its drain per second, or null for a unit with its
//            own reactor
//   weapon   kind 'bullet' | 'laser' | 'shell' | 'rocket'; range, minRange, damage, reload,
//            speed of the shot, splash radius, fuelPerShot
//   build    present on a unit that can build: { power }, its build speed
//   cost     { metal, energy }      buildTime  seconds to build = buildTime / the builder's power
//   kind     'kbot' | 'vehicle' | 'hover' | 'air', as the build bays sort them
//   cargo    slots it takes aboard the mobile HQ; a type without it cannot be loaded
//   air      flies: over everything, and out of reach of shells
//   storage  { metal, energy } it adds to its side's stock
//   supplies carries a supply area (sim/supply.js) of config.js `supply.radius`
//   hq       the mobile HQ's own figures (see the entry)
//   defence  a static defence: it pays `energyPerShot` from the store that powers it
//            (sim/power.js); an enemy's damage is scaled by config.js `enemy.defencePower`
//   isPost   a relay post of a supply line (sim/line.js)
//
// The first units' costs, build times and defence figures are Total Annihilation's own. The
// builder's, the towers' prices, the relay post, the wild machines' prices and the long gun are
// round figures of the prototype's. What an extractor and a solar collector make and use is in
// config.js `field`.

export const unitTypes = {
  commander: {
    name: 'Commander', sprite: 'armcom', shape: 'commander', isCommander: true,
    size: 46, radius: 18, hp: 3000, speed: 38, sight: 430, rank: 1,
    fuel: null, cargo: 2, supplies: true,
    storage: { metal: 1000, energy: 1000 },
    build: { power: 130 },
    weapon: { kind: 'laser', range: 210, damage: 55, reload: 0.9, fuelPerShot: 0 },
  },

  peewee: {
    name: 'Peewee', sprite: 'armpw', shape: 'light', kind: 'kbot', cargo: 1,
    cost: { metal: 53, energy: 697 }, buildTime: 1452,
    size: 28, radius: 10, hp: 300, speed: 74, sight: 330, rank: 0,
    fuel: { cap: 100, move: 0.55 },
    weapon: { kind: 'bullet', range: 165, damage: 9, reload: 0.22, speed: 560, fuelPerShot: 0.1 },
  },

  thud: {
    name: 'Thud', sprite: 'corthud', shape: 'artillery', kind: 'kbot', cargo: 1,
    cost: { metal: 147, energy: 1161 }, buildTime: 2171,
    size: 32, radius: 12, hp: 420, speed: 50, sight: 330, rank: 2,
    fuel: { cap: 100, move: 0.55 },
    weapon: { kind: 'shell', range: 400, minRange: 70, damage: 70, splash: 38, reload: 2.4,
              speed: 250, fuelPerShot: 1.5 },
  },

  ak: {
    name: 'A.K.', sprite: 'corak', shape: 'light',
    cost: { metal: 50, energy: 650 }, buildTime: 1400,
    size: 28, radius: 10, hp: 260, speed: 80, sight: 320, rank: 0,
    fuel: null,
    weapon: { kind: 'laser', range: 150, damage: 14, reload: 0.55, fuelPerShot: 0 },
  },

  storm: {
    name: 'Storm', sprite: 'corstorm', shape: 'artillery',
    cost: { metal: 115, energy: 950 }, buildTime: 1900,
    size: 32, radius: 12, hp: 380, speed: 46, sight: 340, rank: 2,
    fuel: null,
    weapon: { kind: 'rocket', range: 270, damage: 60, splash: 22, reload: 3.0, speed: 210,
              fuelPerShot: 0 },
  },

  mex: {
    name: 'Metal Extractor', sprite: 'armmex', shape: 'structure', isStructure: true,
    size: 52, radius: 22, hp: 800, speed: 0, sight: 220, rank: 1,
    fuel: null,
    cost: { metal: 50, energy: 521 }, buildTime: 1800,
  },

  solar: {
    name: 'Solar Collector', sprite: 'armsolar', shape: 'structure', isStructure: true,
    size: 64, radius: 27, hp: 326, speed: 0, sight: 210, rank: 1,
    fuel: null,
    cost: { metal: 145, energy: 760 }, buildTime: 2495,
  },

  llt: {
    name: 'Light Laser Tower', sprite: 'corllt', shape: 'structure', isStructure: true, defence: true,
    size: 48, radius: 17, hp: 710, speed: 0, sight: 350, rank: 1,
    fuel: null,
    cost: { metal: 85, energy: 650 }, buildTime: 2900,
    weapon: { kind: 'laser', range: 300, damage: 60, reload: 0.52, fuelPerShot: 0, energyPerShot: 15 },
  },

  hlt: {
    name: 'Gaat Gun', sprite: 'corhlt', shape: 'structure', isStructure: true, defence: true,
    size: 54, radius: 19, hp: 1200, speed: 0, sight: 350, rank: 1,
    fuel: null,
    cost: { metal: 380, energy: 3000 }, buildTime: 9500,
    weapon: { kind: 'laser', range: 400, damage: 180, reload: 0.965, fuelPerShot: 0, energyPerShot: 75 },
  },

  // The long gun of a level 3 base: it shells what its side can see, far past its own sight.
  longgun: {
    name: 'Long Gun', sprite: 'corpun', shape: 'structure', isStructure: true, defence: true,
    size: 62, radius: 24, hp: 2800, speed: 0, sight: 350, rank: 1,
    fuel: null,
    cost: { metal: 900, energy: 6000 }, buildTime: 16000,
    weapon: { kind: 'shell', range: 1100, minRange: 260, damage: 130, splash: 46, reload: 4.2,
              speed: 300, fuelPerShot: 0, energyPerShot: 150 },
  },

  // A relay post: two posts linked by hand carry metal and energy between the stores they plug
  // into (sim/line.js).
  post: {
    name: 'Relay Post', sprite: 'post', shape: 'post', isStructure: true, isPost: true,
    size: 30, radius: 12, hp: 420, speed: 0, sight: 200, rank: 1,
    fuel: null,
    cost: { metal: 60, energy: 400 }, buildTime: 1500,
  },

  builder: {
    name: 'Construction Kbot', sprite: 'armck', shape: 'builder', kind: 'kbot', cargo: 1,
    cost: { metal: 110, energy: 1200 }, buildTime: 3400,
    size: 30, radius: 11, hp: 540, speed: 56, sight: 300, rank: 2,
    fuel: { cap: 100, move: 0.55 },
    build: { power: 80 },
  },

  rocko: {
    name: 'Rocko', sprite: 'armrock', shape: 'artillery', kind: 'kbot', cargo: 1,
    cost: { metal: 117, energy: 964 }, buildTime: 1946,
    size: 32, radius: 12, hp: 450, speed: 50, sight: 330, rank: 1,
    fuel: { cap: 100, move: 0.55 },
    weapon: { kind: 'rocket', range: 290, damage: 75, splash: 24, reload: 3.2, speed: 230,
              fuelPerShot: 1.5 },
  },

  flash: {
    name: 'Flash', sprite: 'armflash', shape: 'light', kind: 'vehicle', cargo: 2,
    cost: { metal: 106, energy: 870 }, buildTime: 1676,
    size: 36, radius: 14, hp: 620, speed: 88, sight: 300, rank: 0,
    fuel: { cap: 140, move: 0.7 },
    weapon: { kind: 'bullet', range: 165, damage: 11, reload: 0.22, speed: 560, fuelPerShot: 0.1 },
  },

  stumpy: {
    name: 'Stumpy', sprite: 'armstump', shape: 'artillery', kind: 'vehicle', cargo: 2,
    cost: { metal: 165, energy: 1246 }, buildTime: 2404,
    size: 40, radius: 15, hp: 990, speed: 68, sight: 310, rank: 0,
    fuel: { cap: 140, move: 0.7 },
    weapon: { kind: 'rocket', range: 235, damage: 55, splash: 20, reload: 1.5, speed: 420,
              fuelPerShot: 0.8 },
  },

  skimmer: {
    name: 'Skimmer', sprite: 'armsh', shape: 'light', kind: 'hover', cargo: 2,
    cost: { metal: 76, energy: 1169 }, buildTime: 3388,
    size: 34, radius: 13, hp: 260, speed: 140, sight: 360, rank: 0,
    fuel: { cap: 120, move: 0.8 },
    weapon: { kind: 'laser', range: 190, damage: 30, reload: 0.8, fuelPerShot: 0.5 },
  },

  anaconda: {
    name: 'Anaconda', sprite: 'armanac', shape: 'artillery', kind: 'hover', cargo: 2,
    cost: { metal: 272, energy: 2856 }, buildTime: 8115,
    size: 42, radius: 16, hp: 1150, speed: 100, sight: 330, rank: 0,
    fuel: { cap: 140, move: 0.8 },
    weapon: { kind: 'rocket', range: 290, damage: 80, splash: 22, reload: 1.2, speed: 440,
              fuelPerShot: 0.8 },
  },

  peeper: {
    name: 'Peeper', sprite: 'armpeep', shape: 'light', kind: 'air', air: true,
    cost: { metal: 40, energy: 1475 }, buildTime: 2585,
    size: 34, radius: 12, hp: 90, speed: 260, sight: 560, rank: 0,
    fuel: { cap: 160, move: 1.2 },
  },

  thunder: {
    name: 'Thunder', sprite: 'armthund', shape: 'light', kind: 'air', air: true,
    cost: { metal: 130, energy: 5496 }, buildTime: 10155,
    size: 46, radius: 16, hp: 330, speed: 220, sight: 400, rank: 1,
    fuel: { cap: 160, move: 1.2 },
    // A bomb falls on what is under the aircraft, so it flies over its target again and again.
    weapon: { kind: 'bomb', range: 34, damage: 190, splash: 60, reload: 2.6, fuelPerShot: 2 },
  },

  brawler: {
    name: 'Brawler', sprite: 'armbrawl', shape: 'artillery', kind: 'air', air: true,
    cost: { metal: 314, energy: 6249 }, buildTime: 14385,
    size: 46, radius: 16, hp: 900, speed: 150, sight: 400, rank: 1,
    fuel: { cap: 160, move: 0.9 },
    weapon: { kind: 'bullet', range: 260, damage: 14, reload: 0.14, speed: 640, fuelPerShot: 0.06 },
  },

  // The mobile HQ. Its rules are in sim/systems/hq.js and bays.js, its numbers in config.js `hq`.
  hq: {
    name: 'Mobile HQ', shape: 'hq', isHq: true, heavy: true,
    size: 100, radius: 54, hp: 5000, speed: 62, turn: 1.6, sight: 420, rank: 1,
    radar: 1400, sonar: 1180,
    fuel: null, supplies: true,
    storage: { metal: 1000, energy: 1000 },
    // A laser turret in the middle of each side; `facing` is measured from the HQ's nose and
    // `at` from its centre (forward, right). Each covers `arc` to either side of its facing.
    turrets: [
      { at: [42, 0], facing: 0 }, { at: [0, 42], facing: Math.PI / 2 },
      { at: [-42, 0], facing: Math.PI }, { at: [0, -42], facing: -Math.PI / 2 },
    ],
    turretArc: Math.PI * 0.55,
    turretWeapon: { kind: 'laser', range: 300, damage: 60, reload: 0.52, fuelPerShot: 0 },
    // The bays that unfold from its sides in base mode; `side` is +1 right, -1 left.
    bays: {
      ground: { label: 'Kbots, vehicles, hovercraft', side: -1,
                builds: ['peewee', 'thud', 'rocko', 'builder', 'flash', 'stumpy', 'skimmer', 'anaconda'] },
      air: { label: 'Aircraft', side: 1, builds: ['peeper', 'thunder', 'brawler'] },
    },
  },
};

// The HQ that holds an enemy field: the same machine, deployed for good.
// `fixed`: it never packs up.
unitTypes.enemyhq = { ...unitTypes.hq, name: 'Enemy HQ', fixed: true };
// An ally's outpost: the same again.
unitTypes.allyhq = { ...unitTypes.hq, name: 'Allied HQ', fixed: true };
// The HQ a Commander builds in the middle of a neutral field, which takes the field for its
// side's faction. Its cost is the design's; it has no counterpart in the game.
// It carries no supply area of its builder's stock: the field's own area is the field's store,
// and what the field makes reaches home through a supply line or a Commander or HQ standing there.
unitTypes.fieldhq = { ...unitTypes.hq, name: 'Field HQ', fixed: true, supplies: false,
                      cost: { metal: 500, energy: 2000 }, buildTime: 5850 };

// The player's own Light Laser Tower: the same gun.
unitTypes.tower = { ...unitTypes.llt, sprite: 'armllt' };
// A wild base's construction machine, and the enemy's own mobile HQ: it drives, deploys and
// raises a Field HQ on a neutral field, as a player's does through its Commander.
unitTypes.wildbuilder = { ...unitTypes.builder, name: 'Construction Machine', sprite: 'corck', fuel: null, cargo: undefined };
// Neither enemy HQ carries a supply area: a wild base's units are fed by its field's store alone.
unitTypes.wildhq = { ...unitTypes.hq, name: 'Enemy Mobile HQ', build: { power: 130 }, supplies: false };
unitTypes.enemyhq = { ...unitTypes.enemyhq, cost: { metal: 500, energy: 2000 }, buildTime: 5850, supplies: false };
