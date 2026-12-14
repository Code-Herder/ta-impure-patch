// Metal fields: points of interest with metal patches on them, held by the faction whose HQ
// stands in the middle.
//
// Destroying a field's HQ leaves the field neutral; the defences that still stand keep
// shooting. A Commander takes a neutral field for its faction by building a Field HQ in its
// middle. Nothing else is built in a field until a faction holds it, and then only by that
// faction's sides. A field never belongs to one side: every side of the faction that holds it
// draws on it alike.
//
// What is built in a field belongs to the field, never to a side: it changes hands with it.
// The field keeps its own store (f.stock). Its solar collectors put energy in it, its extractors
// take their energy from it and put their metal in it; short of energy, they run at the
// fraction it can feed. Its supply area is the field itself, and sim/supply.js moves the store's
// metal and energy to and from its holder wherever their supply areas touch.

import { addFx, alive, enemiesNear, friendly, say } from './world.js';
import { passable } from './terrain.js';

export const fieldAt = (world, x, y) =>
  world.fields.find((f) => Math.hypot(f.x - x, f.y - y) <= f.radius) || null;

// The patch within `r` of a point, nearest first.
export function patchAt(world, x, y, r) {
  let best = null, bestD = Infinity;
  for (const p of world.patches) {
    const d = Math.hypot(p.x - x, p.y - y);
    if (d <= r && d < bestD) { best = p; bestD = d; }
  }
  return best;
}

const done = (u) => u && u.alive && u.built >= 1;

// Why `team` cannot put a structure of type `what` at a point, or null when it can. Enemies
// close by are not checked here: they halt the work (build.js) but do not stop the order.
export function placeProblem(world, team, what, x, y) {
  const def = world.types[what];
  if (!passable(world.terrain, 'ground', x, y)) return 'the ground is not buildable';
  const field = fieldAt(world, x, y);
  const held = (f) => (f.faction === null ? 'neutral: build a Field HQ in its middle first'
    : f.faction !== world.factionOf[team] ? 'enemy-held: destroy its HQ first' : null);
  let patch = null, own = null;
  if (def.isHq) {
    if (!field) return 'a Field HQ goes in a metal field';
    if (Math.hypot(field.x - x, field.y - y) > 4) return 'a Field HQ goes in the middle of the field';
    const hq = alive(world, field.hqId);
    if (hq) return friendly(world, hq.team, team) ? 'it has an HQ already' : 'enemy-held: destroy its HQ first';
    own = world.units.find((s) => s.alive && s.type === what && s.team === team && s.built < 1
                                  && Math.hypot(s.x - x, s.y - y) < 2);
  } else if (what === 'mex') {
    patch = patchAt(world, x, y, 4);
    if (!patch) return 'an extractor goes on a metal patch';
    if (held(field)) return held(field);
    const s = alive(world, patch.structureId);
    if (s && (s.team !== team || s.built >= 1)) return 'that patch is taken';
  } else if (field && held(field)) {
    return held(field);
  }
  if (what !== 'mex' && patchAt(world, x, y, def.radius + 24)) return 'too close to a metal patch';
  for (const s of world.units) {
    if (!s.alive || s === own || !(s.def.isStructure || s.def.isHq) || (patch && s.patchId === patch.id)) continue;
    if (s.def.speed > 0 && s.def.isHq && s.mode === 'transport') continue;    // it drives off
    if (Math.hypot(s.x - x, s.y - y) < s.def.radius + def.radius + 6) return 'something is in the way';
  }
  return null;
}

export const contested = (world, team, x, y) =>
  enemiesNear(world, team, x, y, world.cfg.build.contestRadius).length > 0;

// A finished Field HQ takes its field for its side's faction; what stands in the field goes
// with it.
export function claimField(world, f, hq) {
  f.hqId = hq.id;
  f.faction = world.factionOf[hq.team];
  f.claimed[f.faction] = true;
  f.shut = false;
  f.bay = null;
  for (const u of world.units) if (u.areaId === f.id) u.team = hq.team;
  addFx(world, { kind: 'ring', x: f.x, y: f.y, r: f.radius, ttl: 1.6 });
  say(world, friendly(world, hq.team, 'player') ? `${f.name} is your faction's: build extractors on its patches`
    : `${f.name} is enemy-held again`, friendly(world, hq.team, 'player') ? 'good' : 'bad');
}

// The builders and the regiment of a field whose HQ is gone are the field's no longer. The
// enemy's fight on as a band of their side; the player's faction's answer to their Commander.
function release(world, f) {
  for (const u of world.units) if (u.siteId === f.id) { u.siteId = null; u.job = null; u.standing = null; }
  const pack = f.packId != null ? world.packs[f.packId] : null;
  if (pack) {
    pack.siteId = null;
    pack.task = null;
    if (friendly(world, pack.side, 'player')) pack.members = [];
  }
  f.packId = null;
  f.bay = null;
  f.relief = null;
}

// A field whose HQ is destroyed goes neutral; patches whose extractor is gone are free.
export function fieldSystem(world) {
  for (const f of world.fields) {
    if (f.hqId != null && !alive(world, f.hqId)) {
      const ours = f.faction === world.factionOf.player;
      if (ours) world.setbacks++;
      f.faction = null;
      f.hqId = null;
      f.shut = false;
      release(world, f);
      addFx(world, { kind: 'ring', x: f.x, y: f.y, r: f.radius, ttl: 1.6 });
      say(world, ours ? `${f.name}'s HQ is lost: the field is neutral`
        : `${f.name} is neutral: build a Field HQ in its middle to take it`, ours ? 'bad' : 'good');
    }
    for (const p of f.patches) {
      if (p.structureId == null || alive(world, p.structureId)) continue;
      p.structureId = null;
      say(world, `A patch at ${f.name} is free again`, 'bad');
    }
  }
}

// Called by economy.js once each store has its income: the extractors take their energy from
// their field's store and put their metal in it. Sets each field's supply (what its own
// collectors make), demand and power, and each extractor's `power`.
export function fieldEconomy(world, dt) {
  const cfg = world.cfg.field;
  for (const f of world.fields) { f.supply = 0; f.demand = 0; f.power = 1; f.mexes = 0; }
  for (const u of world.units) {
    if (!done(u)) continue;
    if (u.type === 'solar' && u.areaId) world.fieldById[u.areaId].supply += cfg.solarEnergy;
    if (u.type === 'mex' && fieldOf(world, u)) { const f = fieldOf(world, u); f.mexes++; if (!f.shut) f.demand += cfg.mexEnergy; }
  }
  for (const f of world.fields) {
    if (!f.demand) continue;
    const store = f.stock, need = f.demand * dt;
    f.power = Math.min(1, store.energy / need);
    store.energy -= need * f.power;
    store.spent.energy += need * f.power;
  }
  for (const m of world.units) {
    if (m.type !== 'mex' || !done(m)) continue;
    const f = fieldOf(world, m);
    m.power = f && !f.shut ? f.power : 0;
    if (!f || f.shut) continue;
    const made = cfg.mexIncome * (m.richness || 1) * m.power;
    f.stock.income.metal += made;
    f.stock.metal = Math.min(f.stock.storage.metal, f.stock.metal + made * dt);
  }
}

const fieldOf = (world, u) => (u.patchId != null ? world.fieldById[world.patchById[u.patchId].fieldId] : null);

// A field's stand-in for the HUD and the objectives.
export function fieldState(world, f) {
  const own = f.patches.filter((p) => done(alive(world, p.structureId)));
  const me = world.teams.player;
  return { patches: f.patches.length, mexes: own.length, supply: f.supply || 0, demand: f.demand || 0,
           power: f.demand ? f.power : null, hq: alive(world, f.hqId), stock: f.stock,
           linked: world.links.some((l) => (l.a === f.stock && l.b === me) || (l.b === f.stock && l.a === me)) };
}
