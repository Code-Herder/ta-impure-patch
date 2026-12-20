// What powers a static defence. A tower pays energy for every shot:
//   in a field, from the field's own store, whoever holds the field;
//   near a relay post, from the stores its supply line plugs into (sim/line.js);
//   otherwise from its own side's stock, while it stands in one of that side's supply areas
//   (a camp's tower, round a deployed HQ).
// With nothing to draw on, or nothing left in it, the tower is dark.

import { lineStore, onLine } from './line.js';
import { inArea } from './supply.js';

export function powerStore(world, u) {
  if (u.areaId) return world.fieldById[u.areaId].stock;
  // a tower by a relay post is the line's: dark when the line reaches no store
  if (onLine(world, u)) return lineStore(world, u);
  for (const a of world.supplyAreas) if (a.account.side === u.team && inArea(a, u.x, u.y)) return a.account;
  return null;
}
