// The demo: the road east. Spawn in the starting city, cross the river, take the Ridgefield
// metal field from the wild base that holds it, link it home with relay posts, then take Black
// Gate and The Crucible beyond it. Each field further east is a harder base.
//
// A scenario is data plus its objectives.
//   sides      the other sides beside 'player' and 'wild': a name, a starting store, and an
//              HQ standing deployed
//   factions   which sides belong together: sides of one faction do not fight, and share a
//              field one of them holds
//   stocks     what a side's stock starts with
//   sites      places on the map. A city is a supply area with a store of its own. A field has
//              metal patches ([x, y, richness]), a level, and may have a base: the side it is,
//              its HQ in the middle, its static defences ([type, x, y]), the patches it mines
//              (`mexes`, by index) and its solar collectors, the pack that is its garrison
//              (`guard`), what its builders add when its store is full (`extend`), and where
//              the enemy's mobile HQ is parked (`mobileHq`, from the middle).
//   campPlan   the camp a deployed HQ raises round itself, until the player draws another
//   features   the land (sim/terrain.js): rock, water, shallows, forest; craters and hills are
//              only drawn. A `blob` is a lumpy ellipse, a `line` a band along its points.
//   packs      groups of machines, wild unless `team` says: `roam` wanders inside a circle,
//              `patrol` walks a loop; `leash` is how far from that ground a pack will chase;
//              `home` is the wild base whose bay refills it.

import { fieldState } from '../sim/field.js';

const blob = (kind, x, y, rx, ry, extra = {}) => ({ kind, shape: 'blob', x, y, rx, ry, ...extra });
const line = (kind, width, points) => ({ kind, shape: 'line', width, points });
// n places on a circle
const round = (x, y, r, n, turn = 0) => Array.from({ length: n }, (_, i) => {
  const a = turn + (i / n) * Math.PI * 2;
  return [Math.round(x + Math.cos(a) * r), Math.round(y + Math.sin(a) * r)];
});
const towers = (type, x, y, r, n, turn) => round(x, y, r, n, turn).map(([px, py]) => [type, px, py]);

export const scenario = {
  name: 'Ridgefield',
  map: { w: 13000, h: 5000 },
  stocks: { wild: { metal: 1000, energy: 1000 } },
  campPlan: [{ type: 'tower', dx: 190, dy: -120 }, { type: 'tower', dx: 170, dy: 170 },
             { type: 'solar', dx: -190, dy: 110 }],

  // An allied outpost on the west bank, by the southern ford.
  sides: {
    ally: { name: 'Westwatch', metal: 400, energy: 900, hq: { type: 'allyhq', x: 1750, y: 3550 } },
  },
  factions: { arm: ['player', 'ally'], wild: ['wild'] },

  sites: [
    { id: 'anvil', kind: 'city', name: 'Anvil', x: 800, y: 2500, radius: 330, owner: 'player',
      isStart: true },
    { id: 'ridgefield', kind: 'field', name: 'Ridgefield', x: 4000, y: 2500, radius: 700, level: 1,
      patches: [[3460, 2420], [3600, 2900], [3780, 1990, 1.2], [4300, 1990], [4580, 2520, 0.8],
                [4380, 3000], [3980, 3120, 1.2]],
      base: {
        side: 'wild', hq: 'enemyhq', guard: 'field guard',
        defences: [['llt', 3740, 2380], ['llt', 3760, 2690], ['llt', 4000, 2230], ['llt', 4260, 2400],
                   ['llt', 4240, 2720], ['llt', 3990, 2790], ['hlt', 3620, 2560], ['hlt', 4390, 2580]],
        // level 1: one extractor. What a base earns is how fast it replaces what it loses.
        mexes: [2], solar: [[3880, 2440], [4120, 2440], [3900, 2600]],
        extend: [['llt', 3830, 2250]],
      } },
    { id: 'blackgate', kind: 'field', name: 'Black Gate', x: 7600, y: 2500, radius: 620, level: 2,
      patches: round(7600, 2500, 470, 6, 0.4),
      base: {
        side: 'wild', hq: 'enemyhq', guard: 'gate guard',
        defences: [...towers('llt', 7600, 2500, 290, 8, 0.2), ...towers('hlt', 7600, 2500, 360, 3, 1.1)],
        mexes: [0, 2, 3, 5], solar: round(7600, 2500, 170, 5, 0.9),
        extend: towers('llt', 7600, 2500, 400, 3, 2.2),
        mobileHq: [0, -520],
      } },
    { id: 'crucible', kind: 'field', name: 'The Crucible', x: 11000, y: 2500, radius: 700, level: 3,
      patches: round(11000, 2500, 520, 8, 0.2),
      base: {
        side: 'wild', hq: 'enemyhq', guard: 'crucible guard',
        defences: [...towers('llt', 11000, 2500, 300, 8, 0.4), ...towers('hlt', 11000, 2500, 390, 4, 0),
                   ['longgun', 11150, 2390]],
        mexes: [0, 1, 3, 5, 6], solar: round(11000, 2500, 180, 6, 0.3),
        extend: towers('llt', 11000, 2500, 440, 4, 1.2),
      } },
  ],

  features: [
    // the river, north to south, crossed on foot only at its two fords
    line('water', 130, [[2150, -60], [2300, 500], [2220, 1100], [2330, 1600], [2420, 2200],
                        [2300, 2800], [2380, 3400], [2260, 4000], [2350, 4600], [2300, 5060]]),
    blob('shallows', 2272, 1350, 125, 95, { seed: 3 }),
    blob('shallows', 2340, 3100, 125, 95, { seed: 4 }),
    blob('water', 1300, 4150, 430, 260, { rot: 0.2 }),
    blob('water', 5700, 950, 520, 330, { rot: -0.3 }),
    blob('water', 6650, 3450, 330, 520, { rot: 0.4 }),

    // the ridge along the field's north side, another to the south-east, and outcrops
    line('rock', 120, [[3300, 1530], [3800, 1380], [4400, 1440], [4900, 1680]]),
    line('rock', 110, [[4750, 3300], [5000, 3700], [5180, 4300]]),
    blob('rock', 3150, 2050, 150, 95, { rot: 0.5 }),
    blob('rock', 3120, 3020, 120, 170),
    blob('rock', 1700, 1700, 170, 110, { rot: -0.4 }),
    blob('rock', 5420, 2300, 130, 210),
    blob('rock', 6800, 1600, 190, 170),
    blob('rock', 1600, 3300, 130, 90),
    blob('rock', 7200, 4300, 210, 140),
    blob('rock', 3000, 620, 230, 120, { rot: 0.2 }),

    blob('forest', 1500, 1000, 380, 240),
    blob('forest', 2900, 3700, 330, 250, { rot: 0.3 }),
    blob('forest', 5300, 3000, 260, 330),
    blob('forest', 6900, 2400, 380, 260, { rot: -0.2 }),
    blob('forest', 1000, 3550, 250, 190),
    blob('forest', 4700, 4500, 400, 200),
    blob('forest', 3550, 820, 300, 180),

    // Ridgefield lies in an old crater
    blob('crater', 4000, 2500, 660, 610, { wobble: 0.08 }),
    blob('crater', 5850, 4300, 150, 140),
    blob('crater', 1750, 2480, 95, 90),
    blob('hill', 1300, 1900, 420, 330),
    blob('hill', 6050, 2000, 520, 400),
    blob('hill', 3000, 4600, 420, 260),

    // east of Ridgefield: the road to Black Gate and The Crucible
    blob('rock', 8700, 1500, 210, 150, { rot: 0.3 }),
    blob('rock', 8850, 3650, 180, 230),
    blob('rock', 9700, 2500, 120, 260),
    blob('rock', 12300, 1300, 240, 160),
    blob('rock', 12200, 3900, 200, 170, { rot: -0.4 }),
    blob('water', 9500, 800, 480, 300, { rot: 0.2 }),
    blob('water', 9900, 4300, 520, 330, { rot: -0.2 }),
    blob('forest', 8700, 2550, 330, 260),
    blob('forest', 10100, 1600, 300, 220, { rot: 0.4 }),
    blob('forest', 10150, 3400, 320, 240),
    blob('forest', 12350, 2500, 260, 380),
    blob('crater', 7600, 2500, 590, 560, { wobble: 0.08 }),
    blob('crater', 11000, 2500, 670, 640, { wobble: 0.08 }),
    blob('hill', 8800, 4500, 420, 280),
    blob('hill', 11500, 900, 480, 300),
  ],

  // The player's army, placed in the starting city, this far from its core.
  army: { at: 'anvil', dx: 215, dy: 20, units: { commander: 1, peewee: 5, thud: 5 } },
  hq: { at: 'anvil', dx: 175, dy: -165 },

  packs: [
    { name: 'ford patrol', units: { ak: 5 }, home: 'ridgefield',
      patrol: [[2000, 1350], [2600, 1450], [2650, 3100], [2050, 3150]], leash: 520 },
    { name: 'field guard', units: { ak: 6, storm: 3 },
      roam: { x: 4000, y: 2500, r: 520 }, leash: 950 },
    { name: 'north pack', units: { ak: 4, storm: 2 }, home: 'ridgefield',
      roam: { x: 2700, y: 950, r: 450 }, leash: 650 },
    { name: 'south pack', units: { ak: 4 }, home: 'ridgefield',
      roam: { x: 3300, y: 4200, r: 450 }, leash: 600 },
    { name: 'east pack', units: { ak: 5, storm: 3 }, home: 'blackgate',
      roam: { x: 5900, y: 2600, r: 600 }, leash: 800 },
    { name: 'gate guard', units: { ak: 8, storm: 4 },
      roam: { x: 7600, y: 2500, r: 430 }, leash: 870 },
    { name: 'far pack', units: { ak: 6, storm: 3 }, home: 'crucible',
      roam: { x: 9300, y: 2900, r: 600 }, leash: 800 },
    { name: 'crucible guard', units: { ak: 10, storm: 6 },
      roam: { x: 11000, y: 2500, r: 500 }, leash: 950 },
    { name: 'Westwatch guard', team: 'ally', units: { peewee: 3 },
      roam: { x: 1750, y: 3550, r: 150 }, leash: 300 },
  ],

  // Ticked off in order by sim/systems/objectives.js; each `done` reads the world.
  objectives: [
    { id: 'hq', text: 'Destroy the enemy HQ in the middle of Ridgefield: the field goes neutral',
      done: (w) => w.fieldById.ridgefield.faction !== 'wild' },
    { id: 'take', text: 'Take it for your faction: build a Field HQ in its middle (500 metal, 2000 energy)',
      done: (w) => w.fieldById.ridgefield.faction === w.factionOf.player },
    { id: 'mex', text: 'Have the Commander build a metal extractor on one of its patches',
      done: (w) => fieldState(w, w.fieldById.ridgefield).mexes > 0 },
    { id: 'power', text: 'Give the field power of its own: build a solar collector inside it',
      done: (w) => { const s = fieldState(w, w.fieldById.ridgefield); return s.mexes > 0 && s.supply >= s.demand; } },
    { id: 'line', text: 'Bring its metal home: build relay posts (P) from Ridgefield to Anvil and link them two by two (K)',
      done: (w) => w.line.components.some((c) => c.plugs.has(w.fieldById.ridgefield.stock) && c.plugs.has(w.siteById.anvil.stock)) },
    { id: 'gate', text: 'Take Black Gate, a level 2 base, the same way',
      done: (w) => w.fieldById.blackgate.faction === w.factionOf.player },
    { id: 'crucible', text: 'Take The Crucible, level 3: capturing the last core ends the war',
      done: (w) => w.fieldById.crucible.faction === w.factionOf.player },
  ],
  won: { title: 'The road east is yours',
         text: 'Every field is your faction\'s. You were never beaten on the way, only set back.' },
};
