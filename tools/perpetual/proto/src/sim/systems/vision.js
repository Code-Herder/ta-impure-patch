// What the player sees: a circle around each of their units and bases, and their allies'. An
// enemy outside every circle is hidden; an ally's unit is always seen. Radar shows one that is
// out of sight as a blip: where it is, and nothing of what it is. Sonar does the same for what
// is under water, which nothing else finds. With the fog off, everything is seen.
//
// The enemy sees too: a unit is `seenByEnemy` inside the sight of any unit or structure of a
// side hostile to it, and only such a unit can be shot at by that side: a weapon that reaches
// further than its own sight fires only where something spots for it.

import { friendly, hostile } from '../world.js';

export function visionSystem(world) {
  const cfg = world.cfg.fog;
  const sight = [];
  for (const u of world.units) {
    if (u.alive && friendly(world, u.team, 'player')) sight.push({ x: u.x, y: u.y, r: u.def.sight });
  }
  for (const s of world.sites) {
    if (s.kind === 'city' && s.owner === 'player') {
      sight.push({ x: s.x, y: s.y, r: s.radius + cfg.baseSightPad });
    }
  }
  world.sight = sight;
  const sensors = (key) => world.units
    .filter((u) => u.alive && u.team === 'player' && u.def[key])
    .map((u) => ({ x: u.x, y: u.y, r: u.def[key] }));
  world.radar = sensors('radar');
  world.sonar = sensors('sonar');
  const inside = (u, circles, pad = 0) => circles.some((c) => Math.hypot(u.x - c.x, u.y - c.y) <= c.r + pad);
  for (const u of world.units) {
    // a unit can change sides with its field: what is the player's faction's is always seen
    if (friendly(world, u.team, 'player')) { u.visible = true; u.blip = false; continue; }
    u.visible = !cfg.enabled || (!u.def.submerged && inside(u, sight, u.def.radius));
    u.blip = !u.visible && inside(u, u.def.submerged ? world.sonar : world.radar);
  }
  // a wreck once seen stays on the player's map until it is gone
  for (const w of world.wrecks) if (!w.seen) w.seen = !cfg.enabled || inside(w, sight, w.r);
  const watchers = world.units.filter((w) => w.alive);
  for (const u of world.units) {
    u.seenByEnemy = !cfg.enabled || watchers.some((w) => hostile(world, w.team, u.team)
      && Math.hypot(u.x - w.x, u.y - w.y) <= w.def.sight + u.def.radius);
  }
}
