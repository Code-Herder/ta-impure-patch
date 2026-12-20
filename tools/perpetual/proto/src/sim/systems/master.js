// The enemy's master AI: it gives the wild side's parts one aim at a time.
//
// A raid. On a held field of the player's faction, or on a supply line, it sends the nearest free
// gang and a party from the nearest wild base's garrison, the nearer of the two setting out
// later so that both arrive together. A raid stays a while, then goes home. A field captured
// from the enemy is raided `counterDelay` after it falls: the counter-attack. Everything it
// sends was built by a base from its own store, so the enemy does not grow with time.
//
// The mobile HQ. The enemy has one, parked at its home base. When a raid has shut a field
// (sim/site.js) the HQ drives up beside the field's HQ: after `breachTime` there the site is
// breached, its Field HQ is destroyed and the raid stays on. On a field nobody holds, it deploys
// beside the middle and raises its own Field HQ there, paid from the enemy's stock, as a
// player's Commander would. Then it packs up and drives home.

import { addFx, alive, dist, hostile, makePack, say } from '../world.js';
import { orderMove, orderToggleMode } from '../orders.js';
import { leaveWreck } from '../wrecks.js';

const living = (world, pack) => pack.members.map((id) => alive(world, id)).filter(Boolean);
const SIDE = 'wild';

export function masterSystem(world, dt) {
  const cfg = world.cfg.master;
  if (!cfg.enabled) return;
  const m = world.master ??= {};
  m.ops ??= [];
  m.nextRaidAt ??= cfg.firstRaid;
  m.held ??= {};
  m.think = (m.think ?? 0) - dt;
  if (m.think > 0) return;
  m.think = 1;

  const mine = world.factionOf[SIDE];
  for (const f of world.fields) {
    const was = m.held[f.id];
    m.held[f.id] = f.faction;
    // a field newly held against the enemy is answered
    if (was !== undefined && was !== f.faction && f.faction && f.faction !== mine) m.due = { fieldId: f.id, at: world.time + cfg.counterDelay };
  }

  runOps(world, m);
  const busy = m.ops.length > 0;
  if (m.due && world.time >= m.due.at && !busy) {
    const f = world.fieldById[m.due.fieldId];
    m.due = null;
    if (f.faction && f.faction !== mine) launch(world, m, fieldTarget(f), 'Counter-attack');
  } else if (world.time >= m.nextRaidAt && !busy) {
    m.nextRaidAt = world.time + cfg.raidEvery;
    const t = pickTarget(world, m);
    if (t) launch(world, m, t, 'Raid');
  }
  driveHq(world, m);
}

const fieldTarget = (f) => ({ x: f.x, y: f.y, r: f.radius, fieldId: f.id, name: f.name });

// Fields and supply lines by turns, each time the one nearest to a wild base.
function pickTarget(world, m) {
  const mine = world.factionOf[SIDE];
  const bases = world.fields.filter((f) => f.faction === mine);
  const from = bases.length ? bases : world.packs.filter((p) => p.side === SIDE && living(world, p).length).map((p) => p.anchor);
  if (!from.length) return null;
  const near = (p) => Math.min(...from.map((b) => dist(b, p)));
  const fields = world.fields.filter((f) => f.faction && f.faction !== mine && !f.shut).map(fieldTarget);
  const posts = world.outposts.filter((e) => e.id != null && e.type === 'post' && hostile(world, e.team, SIDE))
    .map((e) => ({ x: e.x, y: e.y, r: 260, name: 'the supply line' }));
  m.turn = !m.turn;
  const pool = (m.turn && posts.length) || !fields.length ? posts : fields;
  return pool.sort((a, b) => near(a) - near(b))[0] || null;
}

function launch(world, m, target, word) {
  const cfg = world.cfg.master, mine = world.factionOf[SIDE];
  const leash = target.r + 250, sent = [];
  const gang = world.packs.filter((p) => p.side === SIDE && p.siteId == null && !p.task && !p.party
      && living(world, p).length >= 2 && dist(p.anchor, target) <= cfg.reach)
    .sort((a, b) => dist(a.anchor, target) - dist(b.anchor, target))[0];
  if (gang) sent.push({ pack: gang, d: dist(gang.anchor, target) });
  const base = world.fields.filter((f) => f.faction === mine && f.packId != null && dist(f, target) <= cfg.reach
      && living(world, world.packs[f.packId]).length >= 4)
    .sort((a, b) => dist(a, target) - dist(b, target))[0];
  if (base) {
    const garrison = world.packs[base.packId], all = living(world, garrison);
    const go = all.slice(0, Math.floor(all.length * cfg.partyShare));
    const party = makePack(world, { name: `${base.name} raid party`, side: SIDE, x: base.x, y: base.y,
                                    roam: { x: base.x, y: base.y, r: 200 }, leash });
    party.party = garrison.id;
    for (const u of go) { u.packId = party.id; party.members.push(u.id); }
    garrison.members = garrison.members.filter((id) => !party.members.includes(id));
    sent.push({ pack: party, d: dist(base, target) });
  }
  if (!sent.length) return;
  // each walks at the pace of its slowest: the one with the shorter walk sets out later
  for (const s of sent) s.walk = Math.max(0, s.d - leash) / Math.min(...living(world, s.pack).map((u) => u.def.speed));
  const longest = Math.max(...sent.map((s) => s.walk));
  m.ops.push({ target, leash, word, startedAt: world.time, arrivedAt: null, allIn: false,
               packs: sent.map((s) => ({ id: s.pack.id, startAt: world.time + longest - s.walk })) });
  const who = [gang && 'a gang', base && `a party from ${base.name}`].filter(Boolean).join(' and ');
  say(world, `${word}: ${who} set out for ${target.name}`, 'bad');
  addFx(world, { kind: 'ring', x: target.x, y: target.y, r: target.r, ttl: 2 });
}

function runOps(world, m) {
  const cfg = world.cfg.master;
  for (const op of m.ops) {
    const f = op.target.fieldId ? world.fieldById[op.target.fieldId] : null;
    let left = 0;
    for (const p of op.packs) {
      const pack = world.packs[p.id], here = living(world, pack);
      left += here.length;
      if (world.time >= p.startAt && !pack.task) {
        pack.task = { x: op.target.x, y: op.target.y, leash: op.leash, raidOf: op.target.fieldId || null,
                      focusId: f && f.faction && f.faction !== world.factionOf[SIDE] ? f.hqId : null };
      }
      if (op.arrivedAt === null && here.some((u) => dist(u, op.target) <= op.leash)) op.arrivedAt = world.time;
    }
    const hq = alive(world, m.hqId);
    op.allIn = !!(f && hq && m.hq && m.hq.fieldId === f.id && m.hq.state !== 'home' && m.hq.state !== 'return');
    const over = !left || world.time - op.startedAt > 600
      || (op.arrivedAt !== null && !op.allIn && world.time - op.arrivedAt > cfg.raidFor)
      || (f && f.faction === world.factionOf[SIDE]);
    if (!over) continue;
    op.done = true;
    for (const p of op.packs) {
      const pack = world.packs[p.id];
      pack.task = null;
      if (pack.party == null) continue;
      // a base's party goes back into its garrison
      const home = world.packs[pack.party];
      for (const u of living(world, pack)) { u.packId = home.id; home.members.push(u.id); }
      pack.members = [];
    }
    if (left) say(world, `${op.word} on ${op.target.name} is over: the enemy goes home`, 'info');
  }
  m.ops = m.ops.filter((op) => !op.done);
}

// The enemy's mobile HQ: home, to a shut field to breach it, or to a neutral one to take it.
function driveHq(world, m) {
  const cfg = world.cfg.master, hq = alive(world, m.hqId);
  if (!hq || m.hqHome == null) { m.hq = null; return; }
  const home = world.fieldById[m.hqHome], mine = world.factionOf[SIDE];
  const s = m.hq ??= { state: 'home', fieldId: null, since: 0 };
  const go = (x, y) => { if (hq.mode === 'transport' && (hq.order.kind !== 'move' || Math.hypot(hq.order.x - x, hq.order.y - y) > 20)) orderMove(world, [hq.id], x, y); };
  const park = { x: home.x + 190, y: home.y + 150 };
  const f = s.fieldId ? world.fieldById[s.fieldId] : null;
  const toward = (p, d) => { const a = Math.atan2(home.y - p.y, home.x - p.x); return { x: p.x + Math.cos(a) * d, y: p.y + Math.sin(a) * d }; };

  if (s.state === 'home') {
    if (hq.mode === 'base') { orderToggleMode(world, hq.id); return; }
    if (hq.mode !== 'transport') return;
    if (home.faction !== mine) return;       // its base has fallen: it stays where it is
    const shut = world.fields.find((b) => b.shut && dist(b, home) <= cfg.reach
      && m.ops.some((op) => op.target.fieldId === b.id && op.arrivedAt !== null));
    const free = world.fields.find((b) => b.faction === null && b.claimed[mine] && dist(b, home) <= cfg.reach
      && !world.units.some((u) => u.alive && u.def.isHq && u.built < 1 && dist(u, b) < 4));
    const to = shut || free;
    if (to) {
      Object.assign(s, { state: shut ? 'breach' : 'claim', fieldId: to.id, since: world.time, beside: 0 });
      say(world, `The enemy's mobile HQ sets out for ${to.name}`, 'bad');
    } else if (dist(hq, park) > 60) go(park.x, park.y);
    return;
  }
  if (hq.hp < hq.def.hp * 0.25 && hq.mode === 'transport') { s.state = 'return'; }

  if (s.state === 'breach') {
    const fhq = alive(world, f.hqId);
    if (!fhq || f.faction === null) { s.state = 'claim'; return; }
    if (!f.shut && world.time - s.since > 40 && !m.ops.some((op) => op.target.fieldId === f.id)) { s.state = 'return'; return; }
    const spot = toward(fhq, cfg.breachRange * 0.8);
    go(spot.x, spot.y);
    s.beside = f.shut && dist(hq, fhq) <= cfg.breachRange ? s.beside + 1 : 0;
    if (s.beside >= cfg.breachTime) {
      fhq.shut = false;
      fhq.hp = 0;
      fhq.alive = false;
      leaveWreck(world, fhq);
      addFx(world, { kind: 'wreck', x: fhq.x, y: fhq.y, r: fhq.def.radius * 2.2, ttl: 0.7 });
      say(world, `${f.name} is breached: the enemy's mobile HQ has taken the shut site`, 'bad');
      s.state = 'claim';
    }
    return;
  }
  if (s.state === 'claim') {
    if (f.faction === mine) { s.state = 'pack'; return; }
    if (f.faction !== null) { s.state = 'return'; return; }
    const spot = { x: f.x + 150, y: f.y };
    if (hq.mode === 'transport') {
      if (dist(hq, spot) > 12) go(spot.x, spot.y);
      else orderToggleMode(world, hq.id);
    } else if (hq.mode === 'base' && hq.order.kind !== 'build') {
      hq.order = { kind: 'build', what: 'enemyhq', x: f.x, y: f.y };
    }
    return;
  }
  if (s.state === 'pack') {
    if (hq.mode === 'base') orderToggleMode(world, hq.id);
    if (hq.mode === 'transport') s.state = 'return';
    return;
  }
  if (s.state === 'return') {
    if (hq.mode === 'base') { orderToggleMode(world, hq.id); return; }
    go(park.x, park.y);
    if (dist(hq, park) <= 60) Object.assign(s, { state: 'home', fieldId: null });
  }
}

export const enemyMobileHq = (world) => alive(world, world.master?.hqId);
