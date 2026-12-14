// Wrecks and reclaim. A unit or a structure that is destroyed leaves a wreck where it stood,
// holding `wreck.share` of the metal it cost (a frame: of what had been put into it). What has
// no cost leaves none: the Commander and a mobile HQ come back at the home city instead.
//
// A wreck is nobody's. Any builder reclaims it, the Commander included, and the metal goes to
// whoever pays for that builder's work (systems/build.js `payerOf`): its side's stock, or the
// store of its field. A wreck gives metal only, so one lying on enemy ground is the one thing a
// siege there can be paid with.
//
//   by hand        a reclaim order on one wreck, or on a circle, emptied nearest first
//   with nobody    a builder on a standing order (systems/mend.js) reclaims what lies in its
//                  scope when nothing there needs mending, while its store has room. A wild
//                  base's builders are on the same order: an attack that fails feeds the base.
//   by building    a structure set where a wreck lies clears it, and the metal goes the same way
//
// A wreck blocks nothing, and rusts away after `wreck.lasts`.

import { dist } from './world.js';
import { payerOf } from './systems/build.js';

export function leaveWreck(world, v) {
  const cfg = world.cfg.wreck, cost = v.def.cost;
  if (!cost) return null;
  const metal = cost.metal * cfg.share * Math.min(1, v.built);
  if (metal < 1) return null;
  const w = { id: world.nextId++, x: v.x, y: v.y, r: v.def.radius, metal, full: metal, name: v.def.name,
              structure: !!(v.def.isStructure || v.def.isHq), heading: v.heading, until: world.time + cfg.lasts,
              seen: false };
  world.wrecks.push(w);
  world.wreckById.set(w.id, w);
  return w;
}

function drop(world, w) {
  world.wreckById.delete(w.id);
  world.wrecks = world.wrecks.filter((x) => x !== w);
}

// What a store can still take.
export const room = (acct) => Math.max(0, acct.storage.metal - acct.metal);

function credit(acct, metal) {
  const got = Math.min(metal, room(acct));
  acct.metal += got;
  acct.reclaimed += got;
  return got;
}

export const wrecksIn = (world, x, y, r) => world.wrecks.filter((w) => Math.hypot(w.x - x, w.y - y) <= r);

// The wreck under a point, or null.
export function wreckAt(world, p, pad = 8) {
  let best = null, bestD = Infinity;
  for (const w of world.wrecks) {
    const d = dist(w, p);
    if (d <= w.r + pad && d < bestD) { best = w; bestD = d; }
  }
  return best;
}

// The nearest wreck to `u` inside a circle that passes `ok`, or null.
export function nearestWreck(world, u, c, ok = null) {
  let best = null, bestD = Infinity;
  for (const w of world.wrecks) {
    if (Math.hypot(w.x - c.x, w.y - c.y) > c.r || (ok && !ok(w))) continue;
    const d = dist(u, w);
    if (d < bestD) { best = w; bestD = d; }
  }
  return best;
}

// A structure is set here: the wrecks under it go to whoever pays for it. What the store has no
// room for is lost.
export function clearWrecks(world, x, y, r, payer) {
  for (const w of wrecksIn(world, x, y, r)) { credit(payer, w.metal); drop(world, w); }
}

export function reclaimSystem(world, dt) {
  const cfg = world.cfg.wreck;
  for (const u of world.units) {
    u.reclaiming = null;
    if (!u.alive || !u.def.build || u.order.kind !== 'reclaim') continue;
    const o = u.order;
    let w = world.wreckById.get(o.wreckId);
    if (!w) {
      w = o.area ? nearestWreck(world, u, o.area) : null;
      if (!w) { u.order = { kind: 'idle' }; continue; }
      o.wreckId = w.id;
    }
    if (dist(u, w) > cfg.reach + w.r) continue;
    const payer = payerOf(world, u);
    const got = credit(payer, Math.min(w.metal, u.def.build.power * cfg.rate * dt));
    if (got <= 0) { u.buildBlocked = 'the store is full'; continue; }
    w.metal -= got;
    u.reclaiming = w.id;
    if (w.metal < 0.01) {
      drop(world, w);
      if (!o.area) u.order = { kind: 'idle' };
    }
  }
  if (world.wrecks.some((w) => world.time >= w.until)) {
    for (const w of world.wrecks) if (world.time >= w.until) world.wreckById.delete(w.id);
    world.wrecks = world.wrecks.filter((w) => world.time < w.until);
  }
}
