// Fuel: a unit carries energy. Outside every supply area that feeds it, it spends it moving and
// on each shot (combat.js), and none standing; inside one it spends none, and sim/supply.js
// refills it. A unit with none left is shut down (leash.js: isActive) until a supply area reaches
// it. A unit whose type has `fuel: null` runs on its own reactor and is skipped.

import { say } from '../world.js';

export function fuelSystem(world, dt) {
  const cfg = world.cfg.fuel, scale = world.cfg.fuelScale;
  if (!cfg.enabled) return;
  for (const u of world.units) {
    if (!u.alive || u.fuel === null || u.supply) continue;
    const f = u.def.fuel, before = u.fuel;
    if (u.moving) u.fuel -= f.move * scale.move * dt;
    u.fuel = Math.max(0, Math.min(f.cap, u.fuel));
    if (before > 0 && u.fuel === 0 && u.team === 'player') say(world, `${u.def.name} is out of energy and has shut down`, 'warn');
  }
}
