// Combat: every armed unit shoots the nearest enemy in reach, or the one it was ordered onto.
// Shots are projectiles (or an instant beam) that the same file flies and lands. The mobile HQ
// shoots through its turrets, each on its own target.

import { addFx, afield, friendly, hostile, localPoint, say } from '../world.js';
import { isActive } from './leash.js';
import { turnToward } from './movement.js';
import { powerStore } from '../power.js';
import { leaveWreck } from '../wrecks.js';

const canFire = isActive;

const fallsOnGround = (w) => w.kind === 'shell' || w.kind === 'bomb';

// Whether a weapon standing at `from` can hit the target.
function inReach(from, w, t) {
  if (t.def.air && fallsOnGround(w)) return false;
  const d = Math.hypot(t.x - from.x, t.y - from.y);
  return d <= w.range && d >= (w.minRange || 0);
}

// The nearest enemy of `team` the weapon can hit, among those `allow` lets through.
function nearest(world, team, from, w, allow = () => true) {
  let best = null, bestD = Infinity;
  for (const t of world.units) {
    if (!t.alive || t.shut || !hostile(world, team, t.team)) continue;
    // the player's side and its allies see together; the others see for themselves
    if (friendly(world, team, 'player') ? !t.visible && !t.blip : !t.seenByEnemy) continue;
    if (!inReach(from, w, t) || !allow(t)) continue;
    const d = Math.hypot(t.x - from.x, t.y - from.y);
    if (d < bestD) { best = t; bestD = d; }
  }
  return best;
}

function pickTarget(world, u) {
  const ordered = u.order.kind === 'attack' ? afield(world, u.order.targetId) : null;
  if (ordered && inReach(u, u.def.weapon, ordered)) return ordered;
  return nearest(world, u.team, u, u.def.weapon);
}

export function combatSystem(world, dt) {
  for (const u of world.units) {
    u.dark = false;
    if (!u.alive || u.built < 1) continue;     // a frame does not shoot
    if (u.turrets) workTurrets(world, u, dt);
    if (!u.def.weapon) continue;
    u.cooldown -= dt;
    const t = pickTarget(world, u);
    u.aimId = t ? t.id : null;
    if (!t) continue;
    if (!u.moving && u.def.weapon.kind !== 'bomb') u.heading = turnToward(u.heading, Math.atan2(t.y - u.y, t.x - u.x), 6 * dt);
    if (u.cooldown > 0 || !canFire(world, u)) continue;
    // A defence pays for each shot from the store that powers it, and stays dark without.
    const cost = u.def.defence ? u.def.weapon.energyPerShot || 0 : 0;
    if (cost) {
      const store = powerStore(world, u);
      if (!store || store.energy < cost) { u.dark = true; continue; }
      store.energy -= cost;
      store.spent.energy += cost;
    }
    fire(world, u, u.def.weapon, u, t);
    u.cooldown = reload(world, u.def.weapon);
  }
  flyProjectiles(world, dt);
}

const reload = (world, w) => w.reload * (0.9 + 0.2 * world.rng());

// Each turret covers an arc about its own side of the HQ, wherever the HQ points.
function workTurrets(world, u, dt) {
  const base = u.def.turretWeapon;
  const w = { ...base, damage: base.damage * world.cfg.hq.turretPower };
  const off = (a, b) => Math.abs(((a - b + Math.PI * 5) % (Math.PI * 2)) - Math.PI);
  for (const g of u.turrets) {
    g.cooldown -= dt;
    const from = localPoint(u, g.at[0], g.at[1]);
    const rest = u.heading + g.facing;
    const bearing = (t) => Math.atan2(t.y - from.y, t.x - from.x);
    const t = nearest(world, u.team, from, w, (e) => off(bearing(e), rest) <= u.def.turretArc);
    g.aimId = t ? t.id : null;
    // `aim` is kept relative to the HQ, so a turret turns with it
    g.aim = t ? bearing(t) - u.heading : g.facing;
    if (!t || g.cooldown > 0) continue;
    fire(world, u, w, from, t);
    g.cooldown = reload(world, w);
  }
}

function fire(world, u, w, from, t) {
  if (u.fuel !== null && world.cfg.fuel.enabled) {
    u.fuel = Math.max(0, u.fuel - w.fuelPerShot * world.cfg.fuelScale.shot);
  }
  const hit = w.damage * (u.def.defence && hostile(world, u.team, 'player') ? world.cfg.enemy.defencePower : 1);
  if (w.kind === 'laser') {
    addFx(world, { kind: 'beam', x: from.x, y: from.y, x2: t.x, y2: t.y, team: u.team, ttl: 0.12 });
    damage(world, t, hit, u);
    return;
  }
  const p = { kind: w.kind, team: u.team, fromId: u.id, x: from.x, y: from.y, speed: w.speed || 120,
              damage: hit, splash: w.splash || 0, targetId: t.id, tx: t.x, ty: t.y };
  if (fallsOnGround(w)) {
    // Aimed at the ground where the target stands: it does not follow it.
    const a = world.rng() * Math.PI * 2, r = world.rng() * world.cfg.combat.shellScatter;
    p.tx = t.x + Math.cos(a) * r;
    p.ty = t.y + Math.sin(a) * r;
    p.targetId = null;
    p.sx = from.x; p.sy = from.y;
  }
  world.projectiles.push(p);
}

function flyProjectiles(world, dt) {
  for (const p of world.projectiles) {
    const t = p.targetId != null ? afield(world, p.targetId) : null;
    if (t) { p.tx = t.x; p.ty = t.y; }
    const dx = p.tx - p.x, dy = p.ty - p.y;
    const d = Math.hypot(dx, dy), step = p.speed * dt;
    if (d > step) {
      p.x += (dx / d) * step;
      p.y += (dy / d) * step;
      continue;
    }
    p.done = true;
    const from = world.byId.get(p.fromId);
    if (p.splash > 0) {
      addFx(world, { kind: 'blast', x: p.tx, y: p.ty, r: p.splash, ttl: 0.35 });
      for (const v of world.units) {
        if (!v.alive || (v.def.air && fallsOnGround(p))) continue;
        if (friendly(world, v.team, p.team) && !world.cfg.combat.friendlyFire) continue;
        const dv = Math.hypot(v.x - p.tx, v.y - p.ty) - v.def.radius;
        if (dv > p.splash) continue;
        damage(world, v, p.damage * (dv <= p.splash * 0.4 ? 1 : 1 - (dv / p.splash) * 0.6), from);
      }
    } else if (t) {
      addFx(world, { kind: 'hit', x: t.x, y: t.y, ttl: 0.12 });
      damage(world, t, p.damage, from);
    }
  }
  world.projectiles = world.projectiles.filter((p) => !p.done);
}

export function damage(world, v, amount, from) {
  if (!v.alive || v.shut) return;
  v.hp -= amount;
  v.lastHitAt = world.time;
  if (from && v.packId != null && world.packs[v.packId]) {
    world.packs[v.packId].alert = { x: from.x, y: from.y, until: world.time + 6 };
  }
  if (v.hp > 0) return;
  v.alive = false;
  leaveWreck(world, v);
  addFx(world, { kind: 'wreck', x: v.x, y: v.y, r: v.def.radius * 2.2, ttl: 0.7 });
  if (v.team === 'player') say(world, `${v.def.name} lost`, 'bad');
  else if (friendly(world, v.team, 'player')) say(world, `${world.teams[v.team].name}'s ${v.def.name} lost`, 'warn');
  else say(world, `${v.def.isStructure || v.def.isHq ? v.def.name : `Wild ${v.def.name}`} destroyed`, 'info');
}
