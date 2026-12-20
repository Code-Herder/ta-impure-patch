// The packs: the wild gangs, a field's regiment, an ally's guards. A pack roams its ground (a
// circle, or a patrol loop) until one of its members sees an enemy or is shot; then every member
// attacks what is nearest, as far as the pack's leash from its ground and no further. With
// nothing seen for a while it goes back to roaming.
//
// A pack given a `task` ({ x, y, leash, focusId }) leaves its ground for that place and fights
// there the same way; with nothing in sight it attacks the task's focus, if it has one. Who sets
// and clears the task: the master AI for a raid (master.js), a field for a retake (site.js).

import { alive, dist, hostile } from '../world.js';
import { orderAttack, orderMove } from '../orders.js';

export function aiSystem(world, dt) {
  const cfg = world.cfg.ai;
  for (const pack of world.packs) {
    pack.think -= dt;
    if (pack.think > 0) continue;
    pack.think = cfg.thinkEvery;

    const members = pack.members.map((id) => alive(world, id)).filter(Boolean);
    if (!members.length) continue;
    const ids = members.map((u) => u.id);

    const seen = [], side = members[0].team;
    const ground = pack.task || pack.anchor, leash = pack.task ? pack.task.leash : pack.leash;
    for (const e of world.units) {
      if (!e.alive || e.shut || !hostile(world, side, e.team)) continue;
      if (dist(e, ground) > leash) continue;
      if (members.some((m) => dist(m, e) <= m.def.sight)) seen.push(e);
    }

    if (seen.length) {
      pack.mode = 'engage';
      pack.lastSeen = world.time;
      for (const m of members) {
        let best = seen[0];
        for (const e of seen) if (dist(m, e) < dist(m, best)) best = e;
        if (m.order.kind !== 'attack' || m.order.targetId !== best.id) orderAttack(world, [m.id], best.id);
      }
      continue;
    }

    if (pack.task) {
      const cx = members.reduce((s, m) => s + m.x, 0) / members.length;
      const cy = members.reduce((s, m) => s + m.y, 0) / members.length;
      const focus = pack.task.focusId != null ? alive(world, pack.task.focusId) : null;
      if (Math.hypot(cx - ground.x, cy - ground.y) > Math.max(260, leash * 0.5)) {
        if (members.some((m) => m.order.kind !== 'move')) orderMove(world, ids, ground.x, ground.y);
      } else if (focus && !focus.shut) {
        for (const m of members) if (m.order.kind !== 'attack' || m.order.targetId !== focus.id) orderAttack(world, [m.id], focus.id);
      } else if (members.some((m) => m.order.kind === 'idle' && dist(m, ground) > 200)) {
        orderMove(world, ids, ground.x, ground.y);
      }
      pack.mode = 'engage';
      pack.lastSeen = world.time;
      continue;
    }

    // Shot from out of sight: go and look, if it came from ground the pack will fight on.
    if (pack.alert && world.time < pack.alert.until && dist(pack.alert, pack.anchor) <= pack.leash) {
      pack.mode = 'engage';
      pack.lastSeen = world.time;
      orderMove(world, ids, pack.alert.x, pack.alert.y);
      pack.alert = null;
      continue;
    }

    if (pack.mode === 'engage') {
      if (world.time - pack.lastSeen < cfg.forgetAfter) continue;
      pack.mode = 'roam';
      pack.wait = 0;
    }

    const settled = members.every((m) => m.order.kind === 'idle');
    if (!settled) continue;
    pack.wait -= cfg.thinkEvery;
    if (pack.wait > 0) continue;
    pack.wait = cfg.waitMin + world.rng() * (cfg.waitMax - cfg.waitMin);
    const [x, y] = nextWaypoint(world, pack);
    orderMove(world, ids, x, y);
  }
}

function nextWaypoint(world, pack) {
  if (pack.patrol) {
    pack.step = (pack.step + 1) % pack.patrol.length;
    const p = pack.patrol[pack.step];
    pack.anchor = { x: p[0], y: p[1] };
    return p;
  }
  const a = world.rng() * Math.PI * 2, r = Math.sqrt(world.rng()) * pack.roam.r;
  return [pack.roam.x + Math.cos(a) * r, pack.roam.y + Math.sin(a) * r];
}
