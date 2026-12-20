// The army of a deployed HQ, run by a stand-in for ImpAI. While the player's mobile HQ is in
// base mode and the switch is on (world.army.on), the player's fighting units take their orders
// from here: the player still drives, deploys and packs the HQ, and moves the Commander.
//
//   form     everyone fit gathers in front of the HQ, toward what there is to attack
//   attack   with `muster` formed up, each attacks what is nearest to it within `reach` of the HQ
// A unit low on fuel or armour walks back to the HQ to refill and joins again when full. When
// too few of those that set out are left, everyone pulls back and forms up again. Whatever
// comes near the HQ is fought at once. It does not move the Commander: units stop at the edge
// of command range.
//
// It is a stand-in: the real ImpAI is the mod's own skirmish AI, which this prototype cannot run.

import { afield, canMove, dist, hostile, say } from '../world.js';
import { orderAttack, orderMove } from '../orders.js';

export const armyUnits = (world) => world.units.filter((u) => u.alive && u.team === 'player' && canMove(u)
  && u.def.weapon && !u.def.isCommander && !u.def.isHq && !u.siteId && u.order.kind !== 'board');

export function armySystem(world, dt) {
  const cfg = world.cfg.army, a = world.army;
  a.active = false;
  if (!cfg.ai || !a.on) return;
  const hq = afield(world, world.hqId);
  if (!hq || hq.mode !== 'base') { a.state = 'form'; return; }
  a.active = true;
  a.think -= dt;
  if (a.think > 0) return;
  a.think = 0.7;

  const units = armyUnits(world);
  for (const u of units) {
    const fuel = u.fuel === null ? 1 : u.fuel / u.def.fuel.cap, hp = u.hp / u.def.hp;
    if (!u.refit && (fuel < cfg.retreatFuel || hp < cfg.retreatArmour)) u.refit = true;
    else if (u.refit && fuel > 0.9 && hp > 0.8) u.refit = false;
    if (u.refit && dist(u, hq) > 150) u.order = { kind: 'move', x: hq.x - 110, y: hq.y + ((u.id % 7) - 3) * 26 };
  }
  const fit = units.filter((u) => !u.refit && u.linked);
  const known = world.units.filter((e) => e.alive && !e.shut && hostile(world, 'player', e.team) && (e.visible || e.blip));
  const fight = (us, foes) => {
    for (const u of us) {
      let best = foes[0];
      for (const f of foes) if (dist(u, f) < dist(u, best)) best = f;
      if (u.order.kind !== 'attack' || u.order.targetId !== best.id) orderAttack(world, [u.id], best.id);
    }
  };

  const close = known.filter((e) => dist(e, hq) <= 560 && e.def.speed > 0);
  if (close.length) { fight(fit, close); return; }

  const targets = known.filter((e) => dist(e, hq) <= cfg.reach);
  if (a.state === 'attack') {
    if (!targets.length) { a.state = 'form'; return; }
    if (fit.length < Math.max(2, Math.ceil(a.startN * cfg.pullBack))) {
      a.state = 'form';
      say(world, 'The army pulls back to the HQ to refill', 'warn');
      return;
    }
    fight(fit, targets);
    return;
  }
  // form up in front of the HQ, toward the nearest thing to attack
  const toward = targets.length ? targets.reduce((p, q) => (dist(q, hq) < dist(p, hq) ? q : p)) : { x: hq.x + 1, y: hq.y };
  const ang = Math.atan2(toward.y - hq.y, toward.x - hq.x);
  const at = { x: hq.x + Math.cos(ang) * 190, y: hq.y + Math.sin(ang) * 190 };
  const away = fit.filter((u) => dist(u, at) > 150 && !(u.order.kind === 'move' && Math.hypot(u.order.x - at.x, u.order.y - at.y) < 160));
  if (away.length) orderMove(world, away.map((u) => u.id), at.x, at.y);
  const ready = fit.filter((u) => dist(u, at) <= 170).length;
  if (targets.length && ready >= cfg.muster) {
    a.state = 'attack';
    a.startN = fit.length;
    say(world, `The army has formed up, ${ready} strong: it attacks`, 'info');
  }
}
