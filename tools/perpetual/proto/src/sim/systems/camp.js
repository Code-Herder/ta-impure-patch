// The camp: the structures a deployed mobile HQ raises round itself.
//
// A player draws one camp plan (world.campPlan: a type and a place measured from the HQ). Each
// time the HQ is in base mode it lays the plan out where it stands and builds it itself, one
// structure at a time, from its side's stock; what is destroyed it builds again. When the HQ
// packs up the camp is reclaimed: every structure is taken down and `refund` of its metal goes
// back to the stock. A camp's structures belong to the camp, not to a field they stand in.

import { addFx, alive, pay, say, spawnUnit } from '../world.js';
import { clearWrecks } from '../wrecks.js';
import { placeProblem } from '../field.js';

export const CAMP_TYPES = ['tower', 'solar'];

// Why a camp plan is not valid, or null.
export function planProblem(world, plan) {
  const cfg = world.cfg.camp, hq = world.types.hq;
  if (plan.length > cfg.max) return `a camp holds ${cfg.max} structures`;
  for (const [i, p] of plan.entries()) {
    const def = world.types[p.type];
    if (!CAMP_TYPES.includes(p.type)) return 'a camp is towers and solar collectors';
    const d = Math.hypot(p.dx, p.dy);
    if (d > cfg.reach) return `no further than ${cfg.reach} from the HQ`;
    if (d < hq.radius + def.radius + 46) return 'too close to the HQ and its bays';
    for (const q of plan.slice(0, i)) {
      if (Math.hypot(p.dx - q.dx, p.dy - q.dy) < def.radius + world.types[q.type].radius + 8) return 'two structures overlap';
    }
  }
  return null;
}

export function campSystem(world, dt) {
  const cfg = world.cfg.camp;
  for (const hq of world.units) {
    if (!hq.alive || !hq.def.isHq || hq.def.fixed || hq.team !== 'player') continue;
    if (hq.mode === 'packing' && hq.campLaid) { reclaim(world, hq); continue; }
    if (hq.mode !== 'base') continue;
    if (!hq.campLaid) lay(world, hq);
    for (const e of hq.camp) if (e.id != null && !alive(world, e.id)) e.id = null;
    // one structure at a time: the first that is not standing finished
    const e = hq.camp.find((c) => { const s = alive(world, c.id); return !s || s.built < 1; });
    hq.campWork = null;
    if (!e) continue;
    const def = world.types[e.type], team = world.teams[hq.team];
    let s = alive(world, e.id);
    if (!s && placeProblem(world, hq.team, e.type, e.x, e.y)) continue;
    const want = Math.min((dt * cfg.buildPower) / def.buildTime, 1 - (s ? s.built : 0));
    const got = pay(team, def.cost, want);
    if (got < want * 0.05) continue;
    if (!s) {
      s = spawnUnit(world, e.type, hq.team, e.x, e.y);
      Object.assign(s, { built: 0, hp: 1, heading: -Math.PI / 2, campOf: hq.id });
      clearWrecks(world, e.x, e.y, def.radius, team);
      e.id = s.id;
    }
    s.built = Math.min(1, s.built + got);
    s.hp = Math.min(def.hp, s.hp + def.hp * got);
    if (s.built >= 1 - 1e-6) { s.built = 1; say(world, `Camp: ${def.name} finished`, 'good'); }
    hq.campWork = s.id;
  }
}

function lay(world, hq) {
  hq.campLaid = true;
  hq.camp = [];
  let skipped = 0;
  for (const p of world.campPlan) {
    const x = hq.x + p.dx, y = hq.y + p.dy;
    if (x < 20 || y < 20 || x > world.map.w - 20 || y > world.map.h - 20 || placeProblem(world, hq.team, p.type, x, y)) { skipped++; continue; }
    hq.camp.push({ type: p.type, x, y, id: null });
  }
  if (hq.camp.length) say(world, `The HQ lays out its camp: ${hq.camp.length} structures${skipped ? `, ${skipped} with no room` : ''}`, 'good');
}

function reclaim(world, hq) {
  const team = world.teams[hq.team];
  let back = 0;
  for (const e of hq.camp) {
    const s = alive(world, e.id);
    if (!s) continue;
    back += world.types[e.type].cost.metal * s.built * world.cfg.camp.refund;
    s.alive = false;
    addFx(world, { kind: 'ring', x: s.x, y: s.y, r: s.def.radius * 2, ttl: 0.8 });
  }
  team.metal = Math.min(team.storage.metal, team.metal + back);
  hq.camp = [];
  hq.campLaid = false;
  if (back) say(world, `Packing reclaims the camp: ${Math.round(back)} metal back`, 'good');
}
