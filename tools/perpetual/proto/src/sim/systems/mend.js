// Mending: what a builder does with a standing order, and the `repair` order itself.
//
// A builder repairs a damaged structure by standing next to it: armour comes back at the speed
// it would be built, paid in metal by whoever pays for the builder's work (build.js payerOf).
//
// A standing order keeps a builder at work with nobody ordering it:
//   site        a field's own builder: everything of its field
//   arearepair  everything inside a circle the player drew
//   patrol      a loop the player drew: everything near where the builder is on it
//   guard       beside an HQ: its build power is added to the HQ's bays, and it mends round it
// Work is, nearest first: a damaged structure, a frame left unfinished, and a structure that
// was destroyed, rebuilt where it stood (sim/layout.js). With none of that to do, the builder
// reclaims the nearest wreck in its scope (sim/wrecks.js). A wild base's builders also extend its
// perimeter while its store is nearly full.

import { alive, dist, enemiesNear, friendly } from '../world.js';
import { placeProblem } from '../field.js';
import { payerOf } from './build.js';
import { nearestWreck } from '../wrecks.js';

const NEAR_PATROL = 280, NEAR_GUARD = 340;

export function mendSystem(world, dt) {
  for (const u of world.units) {
    if (!u.alive || !u.def.build) continue;
    if (u.order.kind === 'repair') repair(world, u, dt);
    if (!u.standing || u.aboard !== null) continue;
    u.mendIn = (u.mendIn || 0) - dt;
    if (u.mendIn > 0 || u.order.kind !== 'idle') continue;
    u.mendIn = 0.5;
    const task = nextTask(world, u);
    if (task) u.order = task;
    else rest(world, u);
  }
}

function repair(world, u, dt) {
  const cfg = world.cfg, t = alive(world, u.order.targetId);
  if (!t || t.hp >= t.def.hp || t.built < 1) { u.order = { kind: 'idle' }; return; }
  if (dist(u, t) > cfg.site.mendReach + t.def.radius) return;
  const payer = payerOf(world, u);
  let hp = Math.min(t.def.hp - t.hp, (t.def.hp * u.def.build.power * dt) / (t.def.buildTime || 6000));
  if (hp * cfg.supply.repairMetal > payer.metal) hp = payer.metal / cfg.supply.repairMetal;
  t.hp += hp;
  payer.metal -= hp * cfg.supply.repairMetal;
  payer.spent.metal += hp * cfg.supply.repairMetal;
  u.building = t.id;
}

// The circle a standing order covers, or the field for a site builder.
function scope(world, u) {
  const s = u.standing;
  if (s.kind === 'site') { const f = world.fieldById[s.fieldId]; return { x: f.x, y: f.y, r: f.radius, field: f }; }
  if (s.kind === 'arearepair') return { x: s.x, y: s.y, r: s.r };
  if (s.kind === 'guard') { const t = alive(world, s.targetId); return t ? { x: t.x, y: t.y, r: NEAR_GUARD } : null; }
  return { x: u.x, y: u.y, r: NEAR_PATROL };
}

function nextTask(world, u) {
  const c = scope(world, u);
  if (!c) { u.standing = null; return null; }
  const inside = (p) => Math.hypot(p.x - c.x, p.y - c.y) <= c.r;
  const safe = (p) => !enemiesNear(world, u.team, p.x, p.y, world.cfg.build.contestRadius).length;
  let best = null, bestD = Infinity;
  const offer = (p, order) => { const d = dist(u, p); if (d < bestD && safe(p)) { best = order; bestD = d; } };

  for (const s of world.units) {
    if (!s.alive || !(s.def.isStructure || s.def.isHq) || !friendly(world, s.team, u.team) || !inside(s)) continue;
    if (c.field && s.areaId !== c.field.id && s.id !== c.field.hqId) continue;
    if (s.built < 1) { if (s.campOf == null) offer(s, { kind: 'build', what: s.type, x: s.x, y: s.y }); continue; }
    if (s.hp < s.def.hp * 0.97 && !s.shut) offer(s, { kind: 'repair', targetId: s.id });
  }
  const lost = (e) => {
    if (e.id != null || !inside(e) || placeProblem(world, u.team, e.type, e.x, e.y)) return;
    offer(e, { kind: 'build', what: e.type, x: e.x, y: e.y });
  };
  for (const f of world.fields) {
    if (f.faction !== world.factionOf[u.team] || (c.field && f !== c.field)) continue;
    f.layout.forEach(lost);
  }
  if (!c.field) for (const e of world.outposts) if (friendly(world, e.team, u.team)) lost(e);
  if (best) return best;

  // nothing to mend: the nearest wreck in its scope, while its store has room
  const payer = payerOf(world, u);
  if (payer.metal < payer.storage.metal * world.cfg.wreck.autoBelow) {
    const w = nearestWreck(world, u, c, safe);
    if (w) return { kind: 'reclaim', wreckId: w.id };
  }

  // a wild base extends its perimeter from its plan, one structure at a time, while its store is nearly full
  const f = c.field;
  if (f && f.base && f.base.extend && f.faction === world.factionOf[f.base.side] && f.stock.metal > f.stock.storage.metal * 0.8) {
    const next = f.base.extend.find(([type, x, y]) => !f.layout.some((e) => e.type === type && Math.hypot(e.x - x, e.y - y) < 3)
      && !placeProblem(world, u.team, type, x, y));
    if (next && safe({ x: next[1], y: next[2] })) return { kind: 'build', what: next[0], x: next[1], y: next[2] };
  }
  return null;
}

// Nothing to do: where the builder waits.
function rest(world, u) {
  const s = u.standing;
  let to = null, slack = 60;
  if (s.kind === 'site') { const f = world.fieldById[s.fieldId]; to = { x: f.x + 150, y: f.y + 110 }; slack = 220; }
  else if (s.kind === 'arearepair') to = { x: s.x, y: s.y };
  else if (s.kind === 'guard') { const t = alive(world, s.targetId); if (t) { to = { x: t.x - t.def.radius - 60, y: t.y + 40 }; slack = 90; } }
  else if (s.kind === 'patrol' && s.points.length) {
    if (dist(u, s.points[s.i]) < 30) s.i = (s.i + 1) % s.points.length;
    to = s.points[s.i]; slack = 20;
  }
  if (to && dist(u, to) > slack) u.order = { kind: 'move', x: to.x, y: to.y };
}

// The build power builders on guard add to an HQ's bays.
export function assistPower(world, hq) {
  let p = 0;
  for (const u of world.units) {
    if (u.alive && u.def.build && u.standing?.kind === 'guard' && u.standing.targetId === hq.id
        && u.order.kind === 'idle' && dist(u, hq) <= NEAR_GUARD) p += u.def.build.power;
  }
  return p;
}
