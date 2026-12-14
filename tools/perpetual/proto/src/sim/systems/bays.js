// The HQ's build bays. Each bay works down its own queue while the HQ is in base mode, paying
// for a unit as it is built: a stock that runs short slows the bay. Packing up pauses a bay and
// keeps its queue and what it had built.

import { localPoint, pay, say, spawnUnit } from '../world.js';
import { assistPower } from './mend.js';

export function baysSystem(world, dt) {
  for (const hq of world.units) {
    if (!hq.alive || !hq.def.isHq) continue;
    // builders on guard beside the HQ add their build power, shared by the bays at work
    const working = Object.values(hq.bays).filter((b) => b.queue.length).length;
    const power = world.cfg.hq.bayPower + (working ? assistPower(world, hq) / working : 0);
    for (const [key, bay] of Object.entries(hq.bays)) {
      bay.stalled = false;
      if (hq.mode !== 'base' || !bay.queue.length) continue;
      const type = bay.queue[0], def = world.types[type];
      const want = Math.min((dt * power) / def.buildTime, 1 - bay.progress);
      const got = pay(world.teams[hq.team], def.cost, want);
      bay.progress += got;
      bay.stalled = got < want * 0.99;
      if (bay.progress >= 1 - 1e-6) {
        if (bay.repeat) bay.queue.push(type);     // on repeat: what is built goes to the back of the queue
        bay.queue.shift();
        bay.progress = 0;
        rollOut(world, hq, bay, hq.def.bays[key].side, type);
      }
    }
  }
}

// Where a bay's door is, for the unit coming out of it and for drawing.
export const bayDoor = (hq, side) => localPoint(hq, 0, side * (hq.def.size / 2 + 24));

function rollOut(world, hq, bay, side, type) {
  const door = bayDoor(hq, side);
  const u = spawnUnit(world, type, hq.team, door.x, door.y);
  u.heading = hq.heading + (side * Math.PI) / 2;
  const n = bay.made++;
  const across = ((n % 5) - 2) * 40, deep = (Math.floor(n / 5) % 3) * 40;
  const to = hq.rally
    ? { x: hq.rally.x + across, y: hq.rally.y + deep }
    : localPoint(hq, across, side * (hq.def.size / 2 + 110 + deep));
  u.order = { kind: 'move', x: Math.max(10, Math.min(world.map.w - 10, to.x)), y: Math.max(10, Math.min(world.map.h - 10, to.y)) };
  say(world, `${u.def.name} ready`, 'good');
}
