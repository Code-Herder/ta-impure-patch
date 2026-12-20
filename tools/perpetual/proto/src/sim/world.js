// The world: all the state a game has, and the small helpers every system uses.
// Nothing here touches the page, so the same world runs under node (test/headless.mjs).

import { buildTerrain } from './terrain.js';
import { noteStructure } from './layout.js';

export const dist = (a, b) => Math.hypot(a.x - b.x, a.y - b.y);
export const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v));

// mulberry32: a small seeded generator, so a run repeats.
export function makeRng(seed) {
  let s = seed >>> 0;
  return () => {
    s = (s + 0x6D2B79F5) >>> 0;
    let t = s;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

export function createWorld(cfg, types, scenario) {
  const world = {
    cfg, types, scenario,
    time: 0,
    rng: makeRng(cfg.sim.seed),
    map: scenario.map,
    terrain: buildTerrain(scenario.map, scenario.features),
    units: [],            // everything with hit points, structures included
    byId: new Map(),
    projectiles: [],
    wrecks: [],           // what the destroyed leave: { id, x, y, r, metal, full, name, until } (sim/wrecks.js)
    wreckById: new Map(),
    fx: [],               // short-lived things to draw: beams, blasts
    log: [],              // { t, text, tone }
    sites: scenario.sites.map((s) => ({ owner: null, ...s })),
    siteById: {},
    fields: [],           // the sites of kind 'field': metal patches, maybe an enemy base
    fieldById: {},
    patches: [],          // { id, fieldId, x, y, richness, structureId }
    patchById: {},
    packs: [],
    outposts: [],         // structures standing outside every field: { id, type, x, y, team, unitId }
    line: { links: [], components: [], prio: {}, nextId: 1 },   // supply lines (sim/line.js)
    campPlan: structuredClone(scenario.campPlan || []),          // { type, dx, dy } round a deployed HQ
    master: null,         // the enemy's master AI (systems/master.js)
    army: { on: true, state: 'form', think: 0, startN: 0 },     // the deployed HQ's army (systems/army.js)
    setbacks: 0,          // Commanders and HQs lost and sent out again, fields lost
    respawn: {},          // what comes back at the home city, and when
    // A side's stock of metal and energy. A point of interest keeps its own (f.stock); every
    // store is in `accounts`, keyed by id. sim/supply.js moves resources between them.
    teams: {
      player: makeAccount('player', 'You', cfg.economy.startMetal, cfg.economy.startEnergy),
      wild: makeAccount('wild', 'The wild', 0, 0),
    },
    accounts: {},
    factionOf: {},        // side -> faction: sides of one faction do not fight
    share: {},            // "from>to": true while side `from` shares its supply with `to`
    supplyAreas: [],      // this tick's: { x, y, r, account, sourceId }
    commandRanges: [],    // this tick's: { x, y, r, sourceId } (systems/leash.js)
    links: [],            // accounts whose supply areas touch, and what moved between them
    commanderId: null,
    hqId: null,           // the player's mobile HQ
    sight: [],            // circles the player sees into: { x, y, r }
    radar: [], sonar: [], // circles the player's sensors cover
    objectives: scenario.objectives.map((o) => ({ ...o, complete: false })),
    outcome: null,        // 'won' | 'lost'
    nextId: 1,
  };
  for (const s of world.sites) world.siteById[s.id] = s;
  for (const [side, a] of Object.entries(scenario.sides || {})) {
    world.teams[side] = makeAccount(side, a.name, a.metal, a.energy);
  }
  for (const [faction, sides] of Object.entries(scenario.factions)) for (const side of sides) world.factionOf[side] = faction;
  for (const [side, a] of Object.entries(scenario.stocks || {})) Object.assign(world.teams[side], a);
  // A city banks metal and energy in a store of its own, as a field does.
  for (const c of world.sites.filter((s) => s.kind === 'city')) {
    c.stock = makeAccount(`area:${c.id}`, c.name, cfg.war.cityStorage / 2, cfg.war.cityStorage / 2);
    c.stock.siteId = c.id;
  }
  for (const f of world.sites.filter((s) => s.kind === 'field')) {
    world.fields.push(f);
    world.fieldById[f.id] = f;
    f.hqId = null;
    f.faction ??= null;    // the faction whose HQ stands in it; null: neutral
    f.stock = makeAccount(`area:${f.id}`, f.name, 0, 0);
    f.stock.fieldId = f.stock.siteId = f.id;
    f.level ??= 1;         // how hard its base is: deeper fields are harder
    f.layout = [];         // what stands or stood in it: { type, x, y, id } (sim/layout.js)
    f.claimed = {};        // the factions that have held it
    f.packId = null;       // its regiment (sim/site.js)
    f.shut = false;        // a beaten site of the player's faction: dark until it has mended
    f.patches = f.patches.map(([x, y, richness = 1]) => {
      const p = { id: world.patches.length, fieldId: f.id, x, y, richness, structureId: null };
      world.patches.push(p);
      world.patchById[p.id] = p;
      return p;
    });
  }

  const start = world.siteById[scenario.army.at];
  const army = [];
  for (const [type, n] of Object.entries(scenario.army.units)) {
    for (let i = 0; i < n; i++) army.push(type);
  }
  ring(army.length, 46).forEach(([dx, dy], i) => {
    const u = spawnUnit(world, army[i], 'player', start.x + scenario.army.dx + dx, start.y + scenario.army.dy + dy);
    if (u.def.isCommander) world.commanderId = u.id;
  });

  if (scenario.hq) {
    const at = world.siteById[scenario.hq.at];
    const u = spawnUnit(world, 'hq', 'player', at.x + scenario.hq.dx, at.y + scenario.hq.dy);
    world.hqId = u.id;
  }

  for (const p of scenario.packs) {
    const home = p.roam ? [p.roam.x, p.roam.y] : p.patrol[0];
    const kinds = [];
    for (const [type, n] of Object.entries(p.units)) for (let i = 0; i < n; i++) kinds.push(type);
    const pack = makePack(world, { name: p.name, side: p.team || 'wild', roam: p.roam || null, patrol: p.patrol || null,
                                   leash: p.leash, x: home[0], y: home[1], home: p.home || null, roster: kinds });
    pack.think = world.rng() * cfg.ai.thinkEvery;
    ring(kinds.length, 40).forEach(([dx, dy], i) => {
      const u = spawnUnit(world, kinds[i], p.team || 'wild', home[0] + dx, home[1] + dy);
      u.packId = pack.id;
      pack.members.push(u.id);
    });
  }

  // A field's base: its HQ, deployed, its static defences, and the extractors and solar
  // collectors its store lives on. All of it is the field's. The HQ holds the field for its side's
  // faction; hitting any of the base calls the field's guard pack, which is its regiment.
  for (const f of world.fields) {
    if (!f.base) continue;
    const side = f.base.side, guard = world.packs.find((p) => p.name === f.base.guard);
    const hq = spawnUnit(world, f.base.hq, side, f.x, f.y);
    Object.assign(hq, { mode: 'base', heading: Math.PI });
    f.hqId = hq.id;
    f.faction = world.factionOf[side];
    f.claimed[f.faction] = true;
    Object.assign(f.stock, { metal: cfg.supply.areaStorage, energy: cfg.supply.areaStorage });
    const made = [...f.base.defences, ...(f.base.solar || []).map(([x, y]) => ['solar', x, y])]
      .map(([type, x, y]) => spawnUnit(world, type, side, x, y));
    for (const i of f.base.mexes || []) {
      const p = f.patches[i], m = spawnUnit(world, 'mex', side, p.x, p.y);
      Object.assign(m, { patchId: p.id, richness: p.richness });
      p.structureId = m.id;
      made.push(m);
    }
    for (const s of made) { s.areaId = f.id; noteStructure(world, s); }
    if (guard) {
      for (const u of [hq, ...made]) u.packId = guard.id;
      Object.assign(guard, { siteId: f.id, cap: guard.members.length });
      f.packId = guard.id;
    }
    if (f.base.mobileHq) {
      const m = spawnUnit(world, 'wildhq', side, f.x + f.base.mobileHq[0], f.y + f.base.mobileHq[1]);
      world.master = { hqId: m.id, hqHome: f.id };
    }
  }

  // A side's HQ standing deployed for good: an allied outpost.
  for (const [side, a] of Object.entries(scenario.sides || {})) {
    if (!a.hq) continue;
    const hq = spawnUnit(world, a.hq.type, side, a.hq.x, a.hq.y);
    Object.assign(hq, { mode: 'base', heading: Math.PI / 2 });
  }
  for (const t of Object.values(world.teams)) world.accounts[t.id] = t;
  for (const p of world.sites) if (p.stock) world.accounts[p.stock.id] = p.stock;
  return world;
}

// A pack: a group one AI moves together (systems/ai.js). `roster` is what it is made of at full
// strength, for whoever refills it.
export function makePack(world, { name, side, roam = null, patrol = null, leash, x, y, home = null, roster = [], siteId = null }) {
  const pack = { id: world.packs.length, name, side, roam, patrol, leash, home, roster, siteId, cap: roster.length,
                 step: 0, mode: 'roam', wait: 0, think: 0, anchor: { x, y }, lastSeen: -99, alert: null,
                 task: null, members: [] };
  world.packs.push(pack);
  return pack;
}

// n points spread on rings around the origin: a loose starting cluster.
function ring(n, gap) {
  const out = [[0, 0]];
  for (let r = 1; out.length < n; r++) {
    const count = r * 6;
    for (let i = 0; i < count && out.length < n; i++) {
      const a = (i / count) * Math.PI * 2;
      out.push([Math.cos(a) * r * gap, Math.sin(a) * r * gap]);
    }
  }
  return out.slice(0, n);
}

function makeAccount(id, name, metal, energy) {
  return {
    id, name, metal, energy,
    side: id.startsWith('area:') ? null : id,   // null: a point of interest's own store
    fieldId: null,                        // the field it is the store of
    siteId: null,                         // the field or city it is the store of
    storage: { metal: 0, energy: 0 },     // what the stock can hold
    income: { metal: 0, energy: 0 },      // per second
    use: { metal: 0, energy: 0 },         // per second, smoothed for display
    spent: { metal: 0, energy: 0 },       // this tick
    reclaimed: 0,                         // metal taken from wrecks, in all
  };
}

// Sides that do not fight each other: the same faction.
export const friendly = (world, a, b) => a === b || world.factionOf[a] === world.factionOf[b];
export const hostile = (world, a, b) => !friendly(world, a, b);

// Take `share` of a cost from a side's stock, or as much of that share as it can pay for.
// Returns the share paid.
export function pay(team, cost, share) {
  let f = share;
  for (const k of ['metal', 'energy']) if (cost[k] * f > team[k]) f = Math.max(0, team[k] / cost[k]);
  for (const k of ['metal', 'energy']) {
    const bill = cost[k] * f;
    team[k] -= bill;
    team.spent[k] += bill;
  }
  return f;
}

export function spawnUnit(world, type, team, x, y) {
  const def = world.types[type];
  const u = {
    id: world.nextId++, type, def, team, x, y,
    heading: team === 'wild' ? Math.PI : 0,     // radians, 0 = east
    hp: def.hp,
    fuel: def.fuel ? def.fuel.cap : null,
    order: { kind: 'idle' },
    cooldown: 0,
    alive: true,
    moving: false,
    linked: true,       // inside its Commander's range
    atLimit: false,     // held at the edge of that range this tick
    supply: null,       // the store feeding it this tick (sim/supply.js), or null
    enemyGround: false, // inside an enemy-held field this tick: no supply area gives it fuel
    visible: !hostile(world, 'player', team),
    aimId: null,        // what it is shooting at
    building: null,     // site id while its nano spray is on
    packId: null,
    lastHitAt: -99,
    blip: false,        // not seen, but on the player's radar or sonar
    aboard: null,       // id of the HQ carrying it; such a unit is in byId but not in `units`
    built: 1,           // under 1: a structure still being built, a frame
    patchId: null,      // the metal patch an extractor stands on
    areaId: null,       // the point of interest that owns it: what is built in a field is the field's
    power: null,        // an extractor's share of the energy it needs
    seenByEnemy: false, // inside the sight of a unit of a side hostile to it
    nav: null,          // the path it follows round the land features (movement.js)
    siteId: null,       // the field whose own AI runs it: a site builder, or one of its regiment
    job: null,          // 'builder' | 'regiment' | 'gang' for such a unit
    standing: null,     // a builder's standing order: site, patrol, area repair, guard (systems/mend.js)
    campOf: null,       // the HQ whose camp it is part of (systems/camp.js)
    shut: false,        // the Field HQ of a shut site: nothing can hurt it while it mends
    dark: false,        // a defence with no energy to fire
    refit: false,       // sent back by the army AI to refuel and be repaired
  };
  if (def.isHq) {
    u.mode = 'transport';   // 'transport' | 'deploying' | 'base' | 'packing'
    u.modeLeft = 0;         // seconds left of deploying or packing
    u.cargo = [];           // ids aboard, in boarding order
    u.boardIn = 0;
    u.rally = null;         // where units go when they leave a bay; null: beside the bay
    u.turrets = def.turrets.map((t) => ({ ...t, aim: t.facing, aimId: null, cooldown: 0 }));
    u.camp = [];            // its camp: { type, x, y, id }
    u.campLaid = false;
    u.bays = {};
    for (const key of Object.keys(def.bays)) u.bays[key] = { queue: [], progress: 0, stalled: false, made: 0 };
  }
  world.units.push(u);
  world.byId.set(u.id, u);
  return u;
}

export const isPowered = (u) => u.fuel === null || u.fuel > 0;

// The store a unit's production goes to: its point of interest's, or its side's stock.
export const accountOf = (world, u) => (u.areaId ? world.fieldById[u.areaId].stock : world.teams[u.team]);

export function alive(world, id) {
  const u = world.byId.get(id);
  return u && u.alive ? u : null;
}

// The unit if it is alive and on the ground or in the air, not inside a transport.
export function afield(world, id) {
  const u = alive(world, id);
  return u && u.aboard === null ? u : null;
}

// How far unfolded the HQ is: 0 in transport mode, 1 in base mode.
export function unfolded(world, u) {
  const c = world.cfg.hq;
  if (u.mode === 'base') return 1;
  if (u.mode === 'deploying') return 1 - u.modeLeft / Math.max(0.01, c.deployTime);
  if (u.mode === 'packing') return u.modeLeft / Math.max(0.01, c.packTime);
  return 0;
}

// A point given from a unit's own centre, `forward` along its nose and `right` of it.
export const localPoint = (u, forward, right) => ({
  x: u.x + Math.cos(u.heading) * forward - Math.sin(u.heading) * right,
  y: u.y + Math.sin(u.heading) * forward + Math.cos(u.heading) * right,
});

export const canMove = (u) => u.def.speed > 0 && u.aboard === null && (!u.def.isHq || u.mode === 'transport');

// Living units hostile to `team` within r of a point.
export function enemiesNear(world, team, x, y, r) {
  const out = [];
  for (const u of world.units) {
    if (u.alive && hostile(world, u.team, team) && Math.hypot(u.x - x, u.y - y) <= r) out.push(u);
  }
  return out;
}

export function say(world, text, tone = 'info') {
  world.log.push({ t: world.time, text, tone });
  if (world.log.length > 60) world.log.shift();
}

export function addFx(world, fx) {
  world.fx.push({ age: 0, ttl: 0.3, ...fx });
}
