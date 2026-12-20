// What stands where. A field remembers every structure built in it, and the map remembers every
// structure standing outside the fields, so that what is destroyed can be rebuilt where it
// stood: by a field's own builders, or by a builder a player has left on patrol or on an area
// repair order (systems/mend.js). A slot keeps its place when its structure is lost; `id` is the
// structure standing on it, or null.

const at = (slots, s) => slots.find((e) => e.type === s.type && Math.hypot(e.x - s.x, e.y - s.y) < 3);

// A finished structure takes its slot, or opens one. A camp's structures are the camp's.
export function noteStructure(world, s) {
  if (s.campOf != null || !(s.def.isStructure) || s.def.isHq) return null;
  const slots = s.areaId ? world.fieldById[s.areaId].layout : world.outposts;
  let e = at(slots, s);
  if (!e) {
    e = { id: null, type: s.type, x: s.x, y: s.y, team: s.team, slot: world.nextId++ };
    slots.push(e);
  }
  e.id = s.id;
  e.team = s.team;
  return e;
}

// Empty the slots whose structure is gone.
export function layoutSystem(world) {
  const gone = (e) => { const u = e.id != null ? world.byId.get(e.id) : null; return !u || !u.alive; };
  for (const f of world.fields) for (const e of f.layout) if (e.id != null && gone(e)) e.id = null;
  for (const e of world.outposts) if (e.id != null && gone(e)) e.id = null;
}

// The slot a structure stands on.
export const slotOf = (world, s) =>
  (s.areaId ? world.fieldById[s.areaId].layout : world.outposts).find((e) => e.id === s.id) || null;
