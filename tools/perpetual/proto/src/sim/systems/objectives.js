// Objectives and the end of the game. The scenario's objectives are ticked off in order; the
// last one wins. Nobody is beaten: a Commander or a mobile HQ that is destroyed comes back at the
// home city after `war.respawn` seconds, and the worst that happens is to be pushed back there.

import { alive, say, spawnUnit } from '../world.js';

// What is lost is sent out again from the home city.
function comeBack(world) {
  const city = world.sites.find((s) => s.isStart), wait = world.cfg.war.respawn;
  if (!city) return;
  const again = (key, lost, make) => {
    if (!lost) { delete world.respawn[key]; return; }
    if (world.respawn[key] === undefined) { world.respawn[key] = world.time + wait; world.setbacks++; return; }
    if (world.time < world.respawn[key]) return;
    delete world.respawn[key];
    make();
  };
  again('commander', !alive(world, world.commanderId), () => {
    const a = world.scenario.army;
    world.commanderId = spawnUnit(world, 'commander', 'player', city.x + a.dx, city.y + a.dy).id;
    say(world, `A new Commander steps out at ${city.name}: set back, not beaten`, 'good');
  });
  again('hq', world.scenario.hq && !alive(world, world.hqId), () => {
    const h = world.scenario.hq;
    world.hqId = spawnUnit(world, 'hq', 'player', city.x + h.dx, city.y + h.dy).id;
    say(world, `A new mobile HQ rolls out at ${city.name}: set back, not beaten`, 'good');
  });
}

export function objectivesSystem(world) {
  comeBack(world);
  if (world.outcome) return;
  const next = world.objectives.find((o) => !o.complete);
  if (next && next.done(world)) {
    next.complete = true;
    say(world, `Done: ${next.text}`, 'good');
  }
  if (world.objectives.every((o) => o.complete)) {
    world.outcome = 'won';
    say(world, world.scenario.won.title, 'good');
  }
}

// Drop the dead and age the things that are only drawn.
export function cleanupSystem(world, dt) {
  if (world.units.some((u) => !u.alive)) {
    for (const u of world.units) if (!u.alive) world.byId.delete(u.id);
    world.units = world.units.filter((u) => u.alive);
  }
  for (const f of world.fx) f.age += dt;
  world.fx = world.fx.filter((f) => f.age < f.ttl);
}
