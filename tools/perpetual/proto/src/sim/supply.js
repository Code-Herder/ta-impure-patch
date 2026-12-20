// Supply areas: the ground where a store feeds units.
//
// The Commander and every HQ carry one (cfg.supply.radius; a deployed HQ's is deployedFactor
// times as wide), a held city is one, and so is a held point of interest: a metal field, with a
// store of its own that holds what its extractors and collectors make.
//
// Inside a supply area that feeds it, a unit takes fuel (paid in energy) and is repaired (paid
// in metal); it spends no fuel there. An area feeds the side that owns it, and the sides that
// side shares with. A point of interest belongs to no side: it feeds every side of the faction
// that holds it, and shares with each of them both ways. A neutral one is no supply area.
//
// Enemy ground: inside a field an enemy faction holds, no supply area gives a unit fuel, whoever
// the area belongs to; repairs go on. It lasts until the field's HQ falls and the field goes
// neutral (field.js).
//
// Where two supply areas of different stores touch, a store that shares with the other gives it
// metal and energy until both are equally full: that is how a field's metal reaches the stock
// of its holder, and its holder's energy reaches the field.
//
// Sharing between sides is each side's own choice (`world.share`, orders.js orderShare).

import { say } from './world.js';

// The faction a store answers to: its side's, or the one holding a point of interest.
export const factionOfSite = (world, s) => (s.kind === 'city' ? (s.owner ? world.factionOf[s.owner] : null) : s.faction);
export const factionOfAccount = (world, account) =>
  (account.side ? world.factionOf[account.side] : factionOfSite(world, world.siteById[account.siteId]));

export const shares = (world, from, to) => from === to || !!world.share[`${from}>${to}`];

// Whether this store feeds units of `team`.
export function feeds(world, account, team) {
  if (account.side) return shares(world, account.side, team);
  const f = factionOfAccount(world, account);
  return !!f && world.factionOf[team] === f;
}

// Whether store `giver` passes metal and energy to store `taker` where their areas touch.
export function sharesWith(world, giver, taker) {
  if (giver.side && taker.side) return shares(world, giver.side, taker.side);
  if (!giver.side && !taker.side) return false;
  const f = factionOfAccount(world, giver);
  return !!f && f === factionOfAccount(world, taker);
}

export function supplyAreas(world) {
  const c = world.cfg.supply, out = [];
  // A unit aboard an HQ is out of `units`: the HQ's own area covers it.
  for (const u of world.units) {
    if (!u.alive || !u.def.supplies || u.built < 1) continue;
    const r = c.radius * (u.def.isHq && u.mode === 'base' ? c.deployedFactor : 1);
    out.push({ x: u.x, y: u.y, r, account: world.teams[u.team], sourceId: u.id });
  }
  for (const s of world.sites) {
    if (s.kind === 'city' && s.owner) out.push({ x: s.x, y: s.y, r: s.radius, account: s.stock, siteId: s.id });
    if (s.kind === 'field' && s.faction) out.push({ x: s.x, y: s.y, r: s.radius, account: s.stock, siteId: s.id });
  }
  return out;
}

export const inArea = (a, x, y) => Math.hypot(a.x - x, a.y - y) <= a.r;

// Whether `team` stands on enemy ground at a point.
export const onEnemyGround = (world, team, x, y) => world.cfg.supply.enemyGroundBlocksEnergy
  && world.fields.some((f) => f.faction && f.faction !== world.factionOf[team] && inArea({ x: f.x, y: f.y, r: f.radius }, x, y));

export function supplySystem(world, dt) {
  world.supplyAreas = supplyAreas(world);
  world.links = touching(world);
  for (const l of world.links) {
    for (const k of ['metal', 'energy']) l.flow[k] = level(world, l, k) / dt;
  }
  meet(world);
  feed(world, dt);
}

// Pairs of stores with areas that touch, each pair once, with the two areas that touch.
function touching(world) {
  const areas = world.supplyAreas, pairs = new Map();
  for (let i = 0; i < areas.length; i++) {
    for (let j = i + 1; j < areas.length; j++) {
      let a = areas[i], b = areas[j];
      if (a.account === b.account || Math.hypot(a.x - b.x, a.y - b.y) >= a.r + b.r) continue;
      if (a.account.id > b.account.id) [a, b] = [b, a];
      const key = `${a.account.id}|${b.account.id}`;
      if (!pairs.has(key)) pairs.set(key, { a: a.account, b: b.account, at: [a, b], flow: { metal: 0, energy: 0 } });
    }
  }
  return [...pairs.values()];
}

// Moves resource k between the two stores of a link until they are equally full, in the
// directions their sharing allows. Returns what moved from a to b (negative: b to a).
function level(world, l, k) {
  const { a, b } = l, sa = a.storage[k], sb = b.storage[k];
  if (!(sa > 0 && sb > 0)) return 0;
  const x = (a[k] * sb - b[k] * sa) / (sa + sb);
  if ((x > 0 && !sharesWith(world, a, b)) || (x < 0 && !sharesWith(world, b, a))) return 0;
  a[k] -= x;
  b[k] += x;
  return x;
}

// The first time the player's supply touches another side's, the log says sharing is open.
function meet(world) {
  world.met ??= new Set();
  for (const l of world.links) {
    const sides = [l.a.side, l.b.side];
    if (!sides.includes('player')) continue;
    const other = sides[0] === 'player' ? l.b : l.a;
    if (!other.side || other.side === 'player' || world.met.has(other.side)) continue;
    world.met.add(other.side);
    say(world, `Your supply area touches ${other.name}'s: you can share with them (Supply panel)`, 'good');
  }
}

// Fuel and repairs for every unit inside an area that feeds it, its own side's stock first.
function feed(world, dt) {
  const c = world.cfg.supply;
  for (const u of world.byId.values()) {      // byId also holds the units aboard an HQ
    u.supply = null;
    u.enemyGround = false;
    if (!u.alive) continue;
    u.enemyGround = onEnemyGround(world, u.team, u.x, u.y);
    const from = [];
    for (const a of world.supplyAreas) {
      if (!from.includes(a.account) && inArea(a, u.x, u.y) && feeds(world, a.account, u.team)) from.push(a.account);
    }
    if (!from.length) continue;
    const rank = (a) => (a.side === u.team ? 0 : !a.side ? 1 : 2);
    from.sort((p, q) => rank(p) - rank(q));

    if (u.fuel === null || !world.cfg.fuel.enabled) {
      u.supply = from[0].id;
    } else {
      // A store with no energy left feeds nobody: its units spend their own fuel again.
      const s = u.enemyGround ? null : from.find((a) => a.energy > 0);
      if (s) {
        u.supply = s.id;
        const take = Math.min(c.recharge * dt, u.def.fuel.cap - u.fuel, s.energy);
        u.fuel += take;
        s.energy -= take;
        s.spent.energy += take;
      }
    }

    if (u.hp < u.def.hp && u.built >= 1 && c.repair > 0) {
      const s = from.find((a) => a.metal > 0);
      if (!s) continue;
      let hp = Math.min(c.repair * u.def.hp * dt, u.def.hp - u.hp);
      if (hp * c.repairMetal > s.metal) hp = s.metal / c.repairMetal;
      u.hp += hp;
      s.metal -= hp * c.repairMetal;
      s.spent.metal += hp * c.repairMetal;
    }
  }
}
