// Building. A Commander ordered to build walks into build range of the structure's edge, sets
// a frame there (a structure with `built` under 1) and raises it, paying metal and energy as the
// work advances. A frame can be shot; a destroyed frame ends the order. Two builders on one spot work
// on the same frame. Where things may go is sim/field.js `placeProblem`.

import { addFx, alive, dist, pay, say, spawnUnit } from '../world.js';
import { claimField, contested, fieldAt, patchAt, placeProblem } from '../field.js';
import { noteStructure } from '../layout.js';
import { clearWrecks } from '../wrecks.js';

// Who pays for a builder's work: its field's store for a field's own builder, else its side's stock.
export const payerOf = (world, u) => (u.siteId ? world.fieldById[u.siteId].stock : world.teams[u.team]);

export function buildSystem(world, dt) {
  const cfg = world.cfg;

  for (const u of world.units) {
    u.building = null;
    u.buildBlocked = null;
    if (!u.alive || !u.def.build || u.order.kind !== 'build') continue;
    const o = u.order;
    if (o.frameId != null && !alive(world, o.frameId)) {
      if (u.team === 'player') say(world, `${world.types[o.what].name} destroyed before it was finished`, 'bad');
      u.order = { kind: 'idle' };
      continue;
    }
    if (dist(u, o) > cfg.build.range + world.types[o.what].radius + (u.def.isHq ? u.def.radius : 0)) continue;

    let frame = frameAt(world, u.team, o);
    if (!frame) {
      const problem = placeProblem(world, u.team, o.what, o.x, o.y);
      if (problem) {
        // An enemy-held field may yet fall: wait. Anything else ends the order.
        if (problem.startsWith('enemy-held')) { u.buildBlocked = problem; continue; }
        if (u.team === 'player' && !u.siteId) say(world, `Cannot build there: ${problem}`, 'warn');
        u.order = { kind: 'idle' };
        continue;
      }
    }
    if (cfg.build.blockedWhileContested && contested(world, u.team, o.x, o.y)) {
      u.buildBlocked = 'an enemy is too close';
      continue;
    }
    const def = world.types[o.what];
    const want = Math.min((dt * u.def.build.power) / def.buildTime, 1 - (frame ? frame.built : 0));
    const got = pay(payerOf(world, u), def.cost, want);
    if (got < want * 0.05) { u.buildBlocked = 'not enough metal or energy'; continue; }
    if (!frame) {
      frame = setFrame(world, u.team, o);
      clearWrecks(world, o.x, o.y, def.radius, payerOf(world, u));
    }
    o.frameId = frame.id;
    frame.built += got;
    frame.hp = Math.min(def.hp, frame.hp + def.hp * got);
    u.building = frame.id;

    if (frame.built >= 1 - 1e-6) {
      frame.built = 1;
      u.order = { kind: 'idle' };
      if (def.isHq) claimField(world, fieldAt(world, frame.x, frame.y), frame);
      else noteStructure(world, frame);
      addFx(world, { kind: 'ring', x: frame.x, y: frame.y, r: def.radius * 2.4, ttl: 1.0 });
      if (u.team === 'player') say(world, `${def.name} finished`, 'good');
    }
  }
}

// The unfinished structure of this order's type standing on its spot, if there is one.
function frameAt(world, team, o) {
  for (const s of world.units) {
    if (s.alive && s.team === team && s.type === o.what && s.built < 1
        && Math.hypot(s.x - o.x, s.y - o.y) < 2) return s;
  }
  return null;
}

function setFrame(world, team, o) {
  const s = spawnUnit(world, o.what, team, o.x, o.y);
  Object.assign(s, { built: 0, hp: 1, heading: -Math.PI / 2 });
  const f = fieldAt(world, o.x, o.y);
  if (s.def.isHq) Object.assign(s, { mode: 'base', heading: Math.PI });   // the builder's side's
  else if (f) s.areaId = f.id;           // the field's, not the builder's side's
  if (o.what === 'mex') {
    const p = patchAt(world, o.x, o.y, 4);
    s.patchId = p.id;
    s.richness = p.richness;
    p.structureId = s.id;
  }
  return s;
}
