// The mobile HQ: changing between transport and base mode, taking units aboard and setting
// them down. Its bays are in bays.js, its turrets in combat.js, its income in economy.js.
//
//   transport --(deployTime)--> base --(packTime)--> transport
//
// Only in transport mode can it drive; only in base mode does it build and make metal, and its
// supply area (sim/supply.js) is wider. It loads, unloads and shoots in every mode.
//
// A unit aboard is out of `world.units`, so no other system sees it. It stays in `world.byId`
// at the HQ's position: a Commander aboard still commands, from wherever the HQ is.

import { addFx, alive, canMove, dist, say } from '../world.js';

const GOLDEN = Math.PI * (3 - Math.sqrt(5));

export const boardReach = (hq, u) => hq.def.radius + u.def.radius + 16;

export const cargoSlots = (world, hq) =>
  hq.cargo.reduce((n, id) => n + (alive(world, id)?.def.cargo || 0), 0);

// The units on their way to this HQ.
export const boarders = (world, hq) =>
  world.units.filter((u) => u.alive && u.order.kind === 'board' && u.order.hqId === hq.id);

export function hqSystem(world, dt) {
  for (const hq of world.units.filter((u) => u.def.isHq)) {
    if (!hq.alive) { loseCargo(world, hq); continue; }
    changeMode(world, hq, dt);
    hq.boardIn -= dt;
    if (hq.boardIn <= 0) {
      const acted = hq.order.kind === 'unload' ? unloadOne(world, hq) : loadOne(world, hq);
      if (acted) hq.boardIn = world.cfg.hq.boardEvery;
    }
    if (hq.order.kind === 'load' && !boarders(world, hq).length) hq.order = { kind: 'idle' };
    carry(world, hq);
  }
  // A unit walking to an HQ that is gone stops.
  for (const u of world.units) {
    if (u.order.kind === 'board' && !alive(world, u.order.hqId)) u.order = { kind: 'idle' };
  }
}

function changeMode(world, hq, dt) {
  if (hq.mode !== 'deploying' && hq.mode !== 'packing') return;
  hq.modeLeft -= dt;
  if (hq.modeLeft > 0) return;
  hq.modeLeft = 0;
  hq.mode = hq.mode === 'deploying' ? 'base' : 'transport';
  say(world, hq.mode === 'base' ? 'Mobile HQ deployed: base mode' : 'Mobile HQ packed: ready to drive', 'good');
  const c = world.cfg.supply;
  if (hq.mode === 'base') addFx(world, { kind: 'ring', x: hq.x, y: hq.y, r: c.radius * c.deployedFactor, ttl: 1.0 });
}

function loadOne(world, hq) {
  const here = boarders(world, hq).find((u) => dist(u, hq) <= boardReach(hq, u));
  if (!here) return false;
  if (cargoSlots(world, hq) + here.def.cargo > world.cfg.hq.capacity) {
    here.order = { kind: 'idle' };
    say(world, `Mobile HQ is full: ${here.def.name} left behind`, 'warn');
    return false;
  }
  world.units = world.units.filter((u) => u !== here);
  hq.cargo.push(here.id);
  Object.assign(here, { aboard: hq.id, order: { kind: 'idle' }, moving: false, atLimit: false,
                        linked: true, building: null, aimId: null });
  return true;
}

// The slots of an unload order fill its circle from the middle out.
function unloadOne(world, hq) {
  const o = hq.order;
  if (!hq.cargo.length) { hq.order = { kind: 'idle' }; return false; }
  if (canMove(hq) && Math.hypot(hq.x - o.x, hq.y - o.y) > world.cfg.hq.unloadReach) return false;
  const u = world.byId.get(hq.cargo.shift());
  const a = o.put * GOLDEN, r = Math.max(o.r, 60) * Math.sqrt((o.put + 0.5) / o.of);
  o.put++;
  setDown(world, hq, u, o.x + Math.cos(a) * r, o.y + Math.sin(a) * r);
  return true;
}

// Out through the side nearest the place it is bound for, then a walk the rest of the way.
function setDown(world, hq, u, x, y) {
  const out = hq.def.radius + u.def.radius + 4;
  let dx = x - hq.x, dy = y - hq.y, d = Math.hypot(dx, dy);
  if (d < 1) { dx = 1; dy = 0; d = 1; }
  u.aboard = null;
  u.heading = Math.atan2(dy, dx);
  u.x = clampTo(hq.x + (dx / d) * out, world.map.w);
  u.y = clampTo(hq.y + (dy / d) * out, world.map.h);
  u.order = d > out + 8 ? { kind: 'move', x: clampTo(x, world.map.w), y: clampTo(y, world.map.h) } : { kind: 'idle' };
  world.units.push(u);
}

const clampTo = (v, hi) => Math.max(10, Math.min(hi - 10, v));

function carry(world, hq) {
  for (const id of hq.cargo) {
    const u = world.byId.get(id);
    u.x = hq.x;
    u.y = hq.y;
  }
}

function loseCargo(world, hq) {
  for (const id of hq.cargo.splice(0)) {
    const u = world.byId.get(id);
    if (world.cfg.hq.cargoDiesWithIt) {
      u.alive = false;
      world.byId.delete(id);
      say(world, `${u.def.name} lost aboard the HQ`, 'bad');
    } else {
      const a = world.rng() * Math.PI * 2;
      setDown(world, hq, u, hq.x + Math.cos(a) * 80, hq.y + Math.sin(a) * 80);
    }
  }
  world.hqId = world.hqId === hq.id ? null : world.hqId;
}

// Where the HQ heads for while loading: the middle of the units still coming.
export function loadPoint(world, hq) {
  const us = boarders(world, hq);
  if (!us.length) return null;
  return { x: us.reduce((s, u) => s + u.x, 0) / us.length, y: us.reduce((s, u) => s + u.y, 0) / us.length };
}
