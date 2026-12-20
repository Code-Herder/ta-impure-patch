// Movement: each mobile unit walks toward what its order asks for.
// Units go straight at the goal when nothing is in the way, and otherwise follow a path round
// the land features (sim/terrain.js); they are nudged apart when they overlap. Enough for a rules
// prototype, and nothing like the real game's movement.

import { afield, alive, canMove } from '../world.js';
import { clearLine, findPath, groundSlow, moveClass, passable } from '../terrain.js';
import { boardReach, loadPoint } from './hq.js';
import { answersToCommander, depthIn, isActive } from './leash.js';

const ARRIVE = 5;

// Where the unit wants to be this tick and how close is close enough, or null to stand.
function goalOf(world, u) {
  const cfg = world.cfg;
  if (!isActive(world, u)) return null;
  const o = u.order;
  if (o.kind === 'move') return { x: o.x, y: o.y, stop: ARRIVE, arrive: true, pace: o.pace };
  if (o.kind === 'attack') {
    const t = afield(world, o.targetId);
    if (!t) { u.order = { kind: 'idle' }; return null; }
    if (u.def.weapon.kind === 'bomb') return bombRun(u, t);
    return { x: t.x, y: t.y, stop: u.def.weapon.range * 0.85 };
  }
  if (o.kind === 'repair') {
    const t = alive(world, o.targetId);
    return t ? { x: t.x, y: t.y, stop: cfg.site.mendReach * 0.85 + t.def.radius } : null;
  }
  if (o.kind === 'reclaim') {
    const w = world.wreckById.get(o.wreckId);
    return w ? { x: w.x, y: w.y, stop: cfg.wreck.reach * 0.85 + w.r } : null;
  }
  if (o.kind === 'build') return { x: o.x, y: o.y, stop: cfg.build.range * 0.85 + world.types[o.what].radius };
  if (o.kind === 'board') {
    const hq = alive(world, o.hqId);
    return hq ? { x: hq.x, y: hq.y, stop: boardReach(hq, u) - 3 } : null;
  }
  if (o.kind === 'load') {
    const p = loadPoint(world, u);
    return p && { ...p, stop: u.def.radius + 60 };
  }
  if (o.kind === 'unload') return { x: o.x, y: o.y, stop: cfg.hq.unloadReach * 0.95 };
  return null;
}

// Over the target, on past it while the next bomb is made ready, then round again.
function bombRun(u, t) {
  if (u.cooldown > u.def.weapon.reload * 0.45) {
    return { x: u.x + Math.cos(u.heading) * 300, y: u.y + Math.sin(u.heading) * 300, stop: 0 };
  }
  return { x: t.x, y: t.y, stop: 2 };
}

// Where to head for this tick on the way to the goal: the goal itself when the way is clear,
// else the next waypoint of a path. `{ arrived }` when the path ends short of a goal this unit
// cannot reach (in a lake, say) and it stands at that end; null when it has nowhere to go.
function steer(world, u, goal, cls) {
  const T = world.terrain;
  if (!cls || (passable(T, cls, goal.x, goal.y) && clearLine(T, cls, u.x, u.y, goal.x, goal.y))) {
    u.nav = null;
    return goal;
  }
  let nav = u.nav;
  const moved = nav && Math.hypot(nav.gx - goal.x, nav.gy - goal.y) > 40;
  if (!nav || (moved && world.time - nav.at > 0.6)) {
    const path = findPath(T, cls, u, goal);
    if (!path || !path.length) return null;
    nav = u.nav = { gx: goal.x, gy: goal.y, at: world.time, path, i: 0 };
  }
  const { path } = nav;
  while (nav.i < path.length - 1) {
    const p = path[nav.i], q = path[nav.i + 1];
    if (Math.hypot(p.x - u.x, p.y - u.y) > 12 && !clearLine(T, cls, u.x, u.y, q.x, q.y)) break;
    nav.i++;
  }
  const p = path[nav.i];
  if (nav.i === path.length - 1 && Math.hypot(p.x - goal.x, p.y - goal.y) > 4
      && Math.hypot(p.x - u.x, p.y - u.y) < 8) return { arrived: true };
  return p;
}

export function movementSystem(world, dt) {
  const cfg = world.cfg;
  const T = world.terrain;

  for (const u of world.units) {
    u.moving = false;
    u.atLimit = false;
    if (!u.alive || !canMove(u)) continue;
    const goal = goalOf(world, u);
    if (!goal) { u.nav = null; continue; }

    const toGoal = Math.hypot(goal.x - u.x, goal.y - u.y);
    if (toGoal <= goal.stop) {
      if (goal.arrive) u.order = { kind: 'idle' };
      continue;
    }
    // A place it cannot stand on, a structure's say: near enough and getting no nearer is arrived.
    if (goal.arrive) {
      const p = u.progress;
      if (!p || p.order !== u.order || toGoal < p.d - 2) u.progress = { order: u.order, d: toGoal, at: world.time };
      else if (toGoal < 90 && world.time - p.at > 1.5) { u.order = { kind: 'idle' }; continue; }
    }
    const cls = moveClass(u.def);
    const aim = steer(world, u, goal, cls);
    if (!aim) continue;
    if (aim.arrived) {
      if (goal.arrive) u.order = { kind: 'idle' };
      continue;
    }
    const dx = aim.x - u.x, dy = aim.y - u.y;
    const d = Math.hypot(dx, dy) || 0.01;
    const speed = Math.min(u.def.speed, goal.pace || Infinity)
      * (groundSlow(T, cls, u.x, u.y) ? cfg.terrain.slowSpeed : 1);
    let step = Math.min(speed * dt, aim === goal ? toGoal - goal.stop + 0.01 : d + 0.01);

    // A type with a turn rate swings round before it drives off.
    const way = Math.atan2(dy, dx), turn = u.def.turn || 8;
    if (u.def.turn) {
      u.heading = turnToward(u.heading, way, turn * dt);
      step *= Math.max(0, Math.cos(u.heading - way) * 2 - 1);
      if (step <= 0) continue;
    }
    let nx = u.x + (dx / d) * step;
    let ny = u.y + (dy / d) * step;

    // The edge of command range: a linked unit slides along the range it stands deepest in,
    // never out of all of them.
    if (u.linked && answersToCommander(world, u) && !world.commandRanges.some((r) => depthIn(r, nx, ny) >= 0)) {
      let home = null;
      for (const r of world.commandRanges) if (!home || depthIn(r, u.x, u.y) > depthIn(home, u.x, u.y)) home = r;
      if (home && depthIn(home, nx, ny) < depthIn(home, u.x, u.y)) {
        const nd = Math.hypot(nx - home.x, ny - home.y);
        nx = home.x + ((nx - home.x) / nd) * home.r;
        ny = home.y + ((ny - home.y) / nd) * home.r;
        u.atLimit = true;
      }
    }

    // Ground it may not cross: slide along it if one of the two axes is open.
    if (!passable(T, cls, nx, ny) && passable(T, cls, u.x, u.y)) {
      if (passable(T, cls, nx, u.y)) ny = u.y;
      else if (passable(T, cls, u.x, ny)) nx = u.x;
      else { nx = u.x; ny = u.y; }
    }

    const moved = Math.hypot(nx - u.x, ny - u.y);
    if (moved > 0.02) {
      u.heading = turnToward(u.heading, Math.atan2(ny - u.y, nx - u.x), turn * dt);
      u.moving = moved > step * 0.25;
    }
    u.x = Math.max(8, Math.min(world.map.w - 8, nx));
    u.y = Math.max(8, Math.min(world.map.h - 8, ny));
  }

  separate(world);
}

// Overlapping bodies push each other apart. A structure does not move, a heavy unit gives way
// only to another heavy one, and an aircraft meets only aircraft. No push puts a unit onto
// ground it may not cross.
function separate(world) {
  const us = world.units, T = world.terrain;
  const shove = (u, x, y) => {
    const cls = moveClass(u.def);
    if (passable(T, cls, x, y) || !passable(T, cls, u.x, u.y)) { u.x = x; u.y = y; }
  };
  for (let i = 0; i < us.length; i++) {
    const a = us[i];
    if (!a.alive) continue;
    for (let j = i + 1; j < us.length; j++) {
      const b = us[j];
      if (!b.alive) continue;
      if (!!a.def.air !== !!b.def.air) continue;
      const min = a.def.radius + b.def.radius;
      let dx = b.x - a.x, dy = b.y - a.y;
      const d2 = dx * dx + dy * dy;
      if (d2 >= min * min) continue;
      let d = Math.sqrt(d2);
      if (d < 0.01) { dx = 1; dy = 0; d = 1; }
      const push = (min - d) * 0.5;
      const gives = (u, other) => canMove(u) && (!u.def.heavy || !!other.def.heavy);
      const ax = gives(a, b), bx = gives(b, a);
      if (!ax && !bx) continue;
      const wa = ax ? (bx ? 0.5 : 1) : 0, wb = bx ? (ax ? 0.5 : 1) : 0;
      if (wa) shove(a, a.x - (dx / d) * push * 2 * wa, a.y - (dy / d) * push * 2 * wa);
      if (wb) shove(b, b.x + (dx / d) * push * 2 * wb, b.y + (dy / d) * push * 2 * wb);
    }
  }
}

export function turnToward(from, to, maxStep) {
  let diff = ((to - from + Math.PI * 3) % (Math.PI * 2)) - Math.PI;
  if (Math.abs(diff) <= maxStep) return to;
  return from + Math.sign(diff) * maxStep;
}
