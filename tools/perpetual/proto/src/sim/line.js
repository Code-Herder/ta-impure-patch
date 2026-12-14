// Supply lines. A player builds relay posts and links them two by two, by hand. Posts joined by
// whole links are one line. A line plugs into every store that has a supply area with one of
// its posts inside: a field's store, the home city's, the stock of a side whose Commander or
// HQ stands there. Through a line, metal and energy go from the stores with a lower priority
// to those with a higher one, the highest served first, each link carrying no more than its
// cap a second. A field keeps `fieldKeep` of its store for itself.
//
// A link is whole while both its posts stand. A destroyed post keeps its place (sim/layout.js):
// rebuilt there, its links carry again. A link can be raised to Mk 2 for metal.
//
// A tower standing near a post draws its energy from the line (sim/power.js): from the fullest
// store the post's line plugs into. Cut the line off from every store and the tower is dark.

import { friendly, say } from './world.js';
import { factionOfAccount, inArea } from './supply.js';

const KINDS = ['metal', 'energy'];
const post = (world, slotId) => {
  const e = world.outposts.find((o) => o.slot === slotId) || fieldSlot(world, slotId);
  const u = e && e.id != null ? world.byId.get(e.id) : null;
  return { slot: e, unit: u && u.alive && u.built >= 1 ? u : null };
};
const fieldSlot = (world, slotId) => {
  for (const f of world.fields) { const e = f.layout.find((o) => o.slot === slotId); if (e) return e; }
  return null;
};

export const linkCap = (world, l, k) =>
  (k === 'metal' ? world.cfg.line.capMetal : world.cfg.line.capEnergy) * (l.mk >= 2 ? world.cfg.line.mk2 : 1);

// A store's place in the queue: 1 is served first. A side's stock (an HQ, a Commander) comes
// before the city, the city before the fields, unless the player says otherwise.
export const priorityOf = (world, account) =>
  world.line.prio[account.id] ?? (account.side ? 1 : world.siteById[account.siteId].kind === 'city' ? 2 : 3);

// Why two posts cannot be linked, or null.
export function linkProblem(world, a, b) {
  if (!a || !b || a === b || !a.def.isPost || !b.def.isPost) return 'a link joins two relay posts';
  if (a.built < 1 || b.built < 1) return 'both posts must be finished';
  if (!friendly(world, a.team, b.team)) return 'both posts must be yours';
  if (Math.hypot(a.x - b.x, a.y - b.y) > world.cfg.line.maxLink) return `too far apart: a link reaches ${world.cfg.line.maxLink}`;
  const sa = slotIdOf(world, a), sb = slotIdOf(world, b);
  if (world.line.links.some((l) => (l.a === sa && l.b === sb) || (l.a === sb && l.b === sa))) return 'they are linked already';
  return null;
}

const slotIdOf = (world, u) => {
  const slots = u.areaId ? world.fieldById[u.areaId].layout : world.outposts;
  return slots.find((e) => e.id === u.id)?.slot ?? null;
};

export function addLink(world, a, b) {
  const l = { id: world.line.nextId++, a: slotIdOf(world, a), b: slotIdOf(world, b), mk: 1, whole: true,
              used: { metal: 0, energy: 0 }, flow: { metal: 0, energy: 0 }, full: false };
  world.line.links.push(l);
  return l;
}

export function lineSystem(world, dt) {
  const L = world.line, parent = new Map();
  const find = (x) => { while (parent.get(x) !== x) { parent.set(x, parent.get(parent.get(x))); x = parent.get(x); } return x; };
  const posts = new Map();          // slot id -> its standing post
  for (const l of L.links) {
    const a = post(world, l.a), b = post(world, l.b);
    l.ends = [a.slot, b.slot];
    l.whole = !!(a.unit && b.unit);
    l.used = { metal: 0, energy: 0 };
    for (const p of [a, b]) if (p.unit) { posts.set(p.slot.slot, p.unit); if (!parent.has(p.slot.slot)) parent.set(p.slot.slot, p.slot.slot); }
    if (l.whole) parent.set(find(l.a), find(l.b));
  }
  const comps = new Map();
  for (const [slot, u] of posts) {
    const root = find(slot);
    if (!comps.has(root)) comps.set(root, { posts: [], links: [], plugs: new Map() });
    const c = comps.get(root);
    c.posts.push(u);
    u.lineOf = c;
    for (const a of world.supplyAreas) {
      if (!inArea(a, u.x, u.y) || factionOfAccount(world, a.account) !== world.factionOf[u.team]) continue;
      if (!c.plugs.has(a.account)) c.plugs.set(a.account, []);
      c.plugs.get(a.account).push(slot);
    }
  }
  for (const l of L.links) if (l.whole) comps.get(find(l.a)).links.push(l);
  L.components = [...comps.values()];
  for (const c of L.components) if (c.plugs.size >= 2) carry(world, c, dt);
  for (const l of L.links) {
    for (const k of KINDS) l.flow[k] = l.used[k] / dt;
    l.full = l.whole && KINDS.some((k) => l.used[k] >= linkCap(world, l, k) * dt * 0.98);
    l.load = (l.load || 0) + ((l.full ? 1 : 0) - (l.load || 0)) * Math.min(1, dt * 2);
  }
}

// The links between two sets of posts of one line, fewest first; [] when a post is in both.
function route(c, from, to) {
  const goal = new Set(to), seen = new Map(from.map((s) => [s, null])), queue = [...from];
  while (queue.length) {
    const s = queue.shift();
    if (goal.has(s)) {
      const path = [];
      for (let at = s; seen.get(at); at = seen.get(at).from) path.push(seen.get(at).link);
      return path;
    }
    for (const l of c.links) {
      const next = l.a === s ? l.b : l.b === s ? l.a : null;
      if (next === null || seen.has(next)) continue;
      seen.set(next, { from: s, link: l });
      queue.push(next);
    }
  }
  return null;
}

function carry(world, c, dt) {
  const cfg = world.cfg.line;
  const stores = [...c.plugs.keys()].sort((a, b) => priorityOf(world, a) - priorityOf(world, b));
  const keep = (a, k) => (a.fieldId ? a.storage[k] * cfg.fieldKeep : 0);
  for (let i = 0; i < stores.length; i++) {
    const taker = stores[i];
    for (let j = stores.length - 1; j > i; j--) {
      const giver = stores[j];
      if (priorityOf(world, giver) <= priorityOf(world, taker)) continue;
      const path = route(c, c.plugs.get(giver), c.plugs.get(taker));
      if (!path) continue;
      for (const k of KINDS) {
        const room = taker.storage[k] - taker[k], spare = giver[k] - keep(giver, k);
        const cap = Math.min(Infinity, ...path.map((l) => linkCap(world, l, k) * dt - l.used[k]));
        const x = Math.min(room, spare, cap);
        if (!(x > 0)) continue;
        giver[k] -= x;
        taker[k] += x;
        for (const l of path) l.used[k] += x;
      }
    }
  }
}

// The store a tower near a post draws on: the fullest its line plugs into, or null.
export function lineStore(world, u) {
  let best = null, bestD = world.cfg.line.towerReach;
  for (const c of world.line.components) {
    for (const p of c.posts) {
      const d = Math.hypot(p.x - u.x, p.y - u.y);
      if (d <= bestD && friendly(world, p.team, u.team)) { best = c; bestD = d; }
    }
  }
  if (!best) return null;
  let store = null;
  for (const a of best.plugs.keys()) if (!store || a.energy > store.energy) store = a;
  return store;
}

// Whether a tower stands near any post, live line or not: such a tower is the line's, and dark
// when the line gives nothing.
export const onLine = (world, u) => world.outposts.some((e) => e.type === 'post'
  && Math.hypot(e.x - u.x, e.y - u.y) <= world.cfg.line.towerReach);

export function upgradeLink(world, linkId, payer) {
  const l = world.line.links.find((x) => x.id === linkId), cost = world.cfg.line.mk2Cost;
  if (!l || l.mk >= 2) return false;
  if (payer.metal < cost) { say(world, `Mk 2 costs ${cost} metal`, 'warn'); return false; }
  payer.metal -= cost;
  payer.spent.metal += cost;
  l.mk = 2;
  say(world, 'Link raised to Mk 2', 'good');
  return true;
}
