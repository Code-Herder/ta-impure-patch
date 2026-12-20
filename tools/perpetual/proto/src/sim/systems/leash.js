// Command range: a unit answers to command only inside the range of its Commander
// (cfg.command.range) or of a finished Field HQ of its faction (cfg.command.fieldHqRange).
//
// This system lists the ranges and marks who is linked. A linked unit may not step out of the
// ranges: the movement system holds it at the edge. One that command has left behind is shut
// down: it neither moves nor fires, keeps its order, and takes it up again when a range covers it.

import { alive, friendly, isPowered } from '../world.js';

// The units the range holds. The HQ is a base of its own unless the config says otherwise.
export const answersToCommander = (world, u) =>
  u.team === 'player' && !u.def.isCommander && !u.def.isStructure && !u.siteId
  && (!u.def.isHq || world.cfg.hq.needsCommander);

// A unit with no energy left, or outside every command range, is shut down.
export const isActive = (world, u) => isPowered(u) && (u.linked || !answersToCommander(world, u));

// The circles the player's units answer to command in.
export function commandRanges(world) {
  const c = world.cfg.command, out = [];
  const cmd = alive(world, world.commanderId);
  if (cmd) out.push({ x: cmd.x, y: cmd.y, r: c.range, sourceId: cmd.id });
  for (const u of world.units) {
    if (u.alive && u.type === 'fieldhq' && u.built >= 1 && friendly(world, u.team, 'player')) {
      out.push({ x: u.x, y: u.y, r: c.fieldHqRange, sourceId: u.id });
    }
  }
  return out;
}

// How far inside the range (x, y) is: negative outside it.
export const depthIn = (range, x, y) => range.r - Math.hypot(x - range.x, y - range.y);

export function leashSystem(world) {
  const ranges = world.commandRanges = commandRanges(world);
  for (const u of world.units) {
    if (!u.alive) continue;
    if (!answersToCommander(world, u)) { u.linked = true; continue; }
    // Leaves the link just past a range and has it back just inside: no flicker at the edge.
    const margin = u.linked ? -2 : 4;
    u.linked = ranges.some((r) => depthIn(r, u.x, u.y) >= margin);
  }
}
