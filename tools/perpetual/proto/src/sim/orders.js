// Orders: the only way the player (or a test, or a pack) tells units what to do.
// An order is a small record on the unit; the systems carry it out.

import { alive, canMove, friendly, say } from './world.js';
import { addLink, linkProblem, upgradeLink } from './line.js';
import { planProblem } from './systems/camp.js';
import { wrecksIn } from './wrecks.js';

const mobile = (world, ids) =>
  ids.map((id) => alive(world, id)).filter((u) => u && canMove(u));

// Move as a block: rows across the line of travel, front rank first.
export function orderMove(world, ids, x, y) {
  const units = mobile(world, ids);
  if (!units.length) return;
  for (const u of units) u.standing = null;
  const gap = world.cfg.view.spacing;
  const cx = units.reduce((s, u) => s + u.x, 0) / units.length;
  const cy = units.reduce((s, u) => s + u.y, 0) / units.length;
  const a = Math.atan2(y - cy, x - cx);
  const fx = Math.cos(a), fy = Math.sin(a);     // forward
  const sx = -fy, sy = fx;                      // sideways

  const pace = world.cfg.move.keepPace ? Math.min(...units.map((u) => u.def.speed)) : Infinity;

  const perRow = Math.max(1, Math.ceil(Math.sqrt(units.length * 1.6)));
  const ranked = [...units].sort((p, q) => p.def.rank - q.def.rank);
  const rows = Math.ceil(ranked.length / perRow);
  ranked.forEach((u, i) => {
    const row = Math.floor(i / perRow);
    const inRow = Math.min(perRow, ranked.length - row * perRow);
    const col = (i % perRow) - (inRow - 1) / 2;
    const back = row - (rows - 1) / 2;
    u.order = {
      kind: 'move', pace,
      x: clampTo(x + sx * col * gap - fx * back * gap, 0, world.map.w),
      y: clampTo(y + sy * col * gap - fy * back * gap, 0, world.map.h),
    };
  });
}

const clampTo = (v, lo, hi) => Math.max(lo + 10, Math.min(hi - 10, v));

export function orderAttack(world, ids, targetId) {
  for (const u of mobile(world, ids)) {
    if (u.def.weapon) u.order = { kind: 'attack', targetId };
  }
}

// A structure of type `what` at a point (an extractor: the middle of a patch). Only units that
// can build take it; the rest of the selection is left alone.
export function orderBuild(world, ids, what, x, y) {
  let given = false;
  for (const u of mobile(world, ids)) {
    if (u.def.build) { u.order = { kind: 'build', what, x, y }; u.standing = null; given = true; }
  }
  return given;
}

export function orderStop(world, ids) {
  for (const u of mobile(world, ids)) { u.order = { kind: 'idle' }; u.standing = null; }
}

// ---- builders' standing orders (systems/mend.js) ---------------------------------------------

const builders = (world, ids) => mobile(world, ids).filter((u) => u.def.build && !u.def.isCommander);

// Mend whatever is inside the circle, and rebuild what is destroyed there, until told otherwise.
export function orderAreaRepair(world, ids, x, y, r) {
  const us = builders(world, ids);
  for (const u of us) { u.standing = { kind: 'arearepair', x, y, r: Math.max(r, 120) }; u.order = { kind: 'idle' }; }
  return us.length;
}

// Walk a loop and mend whatever is near.
export function orderPatrol(world, ids, points) {
  const us = points.length >= 2 ? builders(world, ids) : [];
  for (const u of us) { u.standing = { kind: 'patrol', points: points.map((p) => ({ x: p.x, y: p.y })), i: 0 }; u.order = { kind: 'idle' }; }
  return us.length;
}

// Stand by an HQ: the builder's power is added to its bays, and it mends round it.
export function orderGuard(world, ids, targetId) {
  const t = alive(world, targetId);
  const us = t && t.def.isHq ? builders(world, ids) : [];
  for (const u of us) { u.standing = { kind: 'guard', targetId }; u.order = { kind: 'idle' }; }
  return us.length;
}

// ---- wrecks (sim/wrecks.js) -------------------------------------------------------------------

const reclaimers = (world, ids) => mobile(world, ids).filter((u) => u.def.build);

export function orderReclaim(world, ids, wreckId) {
  const us = world.wreckById.has(wreckId) ? reclaimers(world, ids) : [];
  for (const u of us) { u.order = { kind: 'reclaim', wreckId, area: null }; u.standing = null; }
  return us.length;
}

// Every wreck inside the circle, nearest first, until it is empty.
export function orderAreaReclaim(world, ids, x, y, r) {
  const area = { x, y, r: Math.max(r, 60) };
  const us = wrecksIn(world, x, y, area.r).length ? reclaimers(world, ids) : [];
  for (const u of us) { u.order = { kind: 'reclaim', wreckId: null, area }; u.standing = null; }
  return us.length;
}

// ---- supply lines (sim/line.js) ---------------------------------------------------------------

export function orderLink(world, aId, bId) {
  const a = alive(world, aId), b = alive(world, bId), problem = linkProblem(world, a, b);
  if (problem) { say(world, `Cannot link: ${problem}`, 'warn'); return null; }
  say(world, 'Posts linked', 'good');
  return addLink(world, a, b);
}

export function orderUnlink(world, linkId) {
  world.line.links = world.line.links.filter((l) => l.id !== linkId);
}

export const orderUpgradeLink = (world, linkId, side = 'player') => upgradeLink(world, linkId, world.teams[side]);

// A store's place in the queue of a supply line: 1 is served first.
export function orderPriority(world, accountId, n) {
  if (world.accounts[accountId]) world.line.prio[accountId] = Math.max(1, Math.min(3, Math.round(n)));
}

// ---- fields, the camp, the army ---------------------------------------------------------------

// The one patrol loop of a field's regiment; no points: back to guarding the field.
export function orderRegimentLoop(world, fieldId, points) {
  const f = world.fieldById[fieldId], pack = f && f.packId != null ? world.packs[f.packId] : null;
  if (!pack || !friendly(world, pack.side, 'player')) return false;
  const loop = points && points.length >= 2;
  pack.patrol = loop ? points.map((p) => [p.x, p.y]) : null;
  pack.roam = loop ? null : { x: f.x, y: f.y, r: f.radius * 0.45 };
  pack.step = 0;
  if (!loop) pack.anchor = { x: f.x, y: f.y };
  say(world, loop ? `${f.name}'s regiment has its patrol loop` : `${f.name}'s regiment guards the field`, 'good');
  return true;
}

// The camp plan: [{ type, dx, dy }] round the HQ. It takes effect the next time the HQ deploys.
export function orderCampPlan(world, plan) {
  const problem = planProblem(world, plan);
  if (problem) return problem;
  world.campPlan = plan.map((p) => ({ type: p.type, dx: Math.round(p.dx), dy: Math.round(p.dy) }));
  return null;
}

export function orderArmyAi(world, on) {
  world.army.on = !!on;
  world.army.state = 'form';
  say(world, on ? 'ImpAI runs the army of the deployed HQ' : 'The army is yours to order', 'info');
}

export function orderRepeat(world, hqId, key, on) {
  const hq = hqOf(world, hqId);
  if (hq && hq.bays[key]) hq.bays[key].repeat = !!on;
}

// ---- the mobile HQ -------------------------------------------------------------------------

const hqOf = (world, id) => {
  const u = alive(world, id);
  return u && u.def.isHq ? u : null;
};

// Units walk to the HQ and go aboard.
export function orderBoard(world, ids, hqId) {
  const hq = hqOf(world, hqId);
  if (!hq) return 0;
  let n = 0;
  for (const u of mobile(world, ids)) {
    if (!u.def.cargo || u.team !== hq.team) continue;
    u.order = { kind: 'board', hqId };
    n++;
  }
  return n;
}

// Load every unit of the HQ's side inside the circle. The HQ drives to meet them when it can.
export function orderLoad(world, hqId, x, y, r) {
  const hq = hqOf(world, hqId);
  if (!hq) return 0;
  const inside = world.units.filter((u) => u.alive && u.team === hq.team && u.def.cargo
    && Math.hypot(u.x - x, u.y - y) <= r + u.def.radius);
  return orderPickUp(world, hqId, inside.map((u) => u.id), { x, y, r });
}

// Load these units. `area` is the circle they were picked with, kept to be drawn.
export function orderPickUp(world, hqId, ids, area = null) {
  const hq = hqOf(world, hqId);
  const n = orderBoard(world, ids, hqId);
  if (hq && n) hq.order = { kind: 'load', ...area };
  return n;
}

// Set everything aboard down inside the circle. The HQ drives there first when it can; in base
// mode the circle is brought within its reach instead.
export function orderUnload(world, hqId, x, y, r) {
  const hq = hqOf(world, hqId);
  if (!hq || !hq.cargo.length) return 0;
  if (!canMove(hq)) {
    const d = Math.hypot(x - hq.x, y - hq.y), reach = world.cfg.hq.unloadReach;
    if (d > reach) { x = hq.x + ((x - hq.x) / d) * reach; y = hq.y + ((y - hq.y) / d) * reach; }
  }
  hq.order = { kind: 'unload', x, y, r, put: 0, of: hq.cargo.length };
  return hq.cargo.length;
}

// Transport mode to base mode, or back. Ignored while it is already changing.
export function orderToggleMode(world, hqId) {
  const hq = hqOf(world, hqId);
  if (!hq || hq.def.fixed) return;
  if (hq.mode === 'transport') {
    hq.mode = 'deploying';
    hq.modeLeft = world.cfg.hq.deployTime;
    hq.order = { kind: 'idle' };
  } else if (hq.mode === 'base') {
    hq.mode = 'packing';
    hq.modeLeft = world.cfg.hq.packTime;
  }
}

export function orderRally(world, hqId, x, y) {
  const hq = hqOf(world, hqId);
  if (hq) hq.rally = { x, y };
}

// Add units of a type to the bay that builds it, or with a negative count take them off again.
export function orderQueue(world, hqId, type, count) {
  const hq = hqOf(world, hqId);
  if (!hq) return;
  const key = Object.keys(hq.def.bays).find((k) => hq.def.bays[k].builds.includes(type));
  if (!key) return;
  const bay = hq.bays[key];
  for (; count > 0; count--) bay.queue.push(type);
  for (; count < 0; count++) {
    const i = bay.queue.lastIndexOf(type);
    if (i < 0) break;
    if (i === 0) refund(world, hq, bay);
    bay.queue.splice(i, 1);
  }
}

// What the unit being built has cost so far goes back to the stock.
function refund(world, hq, bay) {
  const cost = world.types[bay.queue[0]].cost, team = world.teams[hq.team];
  for (const k of ['metal', 'energy']) team[k] = Math.min(team.storage[k], team[k] + cost[k] * bay.progress);
  bay.progress = 0;
}

// Side `from` shares its supply with side `to`, or stops: units of `to` inside `from`'s supply
// areas are fed, and where their areas touch `from`'s stores give to `to`'s (sim/supply.js).
// Only allies share.
export function orderShare(world, from, to, on) {
  if (from === to || !friendly(world, from, to)) return;
  world.share[`${from}>${to}`] = !!on;
  const name = (side) => (side === 'player' ? 'You' : world.teams[side].name);
  const verb = from === 'player' ? (on ? 'now share' : 'stop sharing') : (on ? 'now shares' : 'stops sharing');
  say(world, `${name(from)} ${verb} supply with ${to === 'player' ? 'you' : name(to)}`,
      on ? 'good' : 'warn');
}
