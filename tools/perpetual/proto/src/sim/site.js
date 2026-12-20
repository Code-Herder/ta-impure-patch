// A held field runs itself. Its HQ's bay builds, from the field's own store and only while the
// store is above its floor: builders, which mend and rebuild the field as it was laid out
// (systems/mend.js), and a regiment, which guards the field and never chases past its edge
// (a pack: systems/ai.js). A player may give the regiment one patrol loop (orders.js).
//
// A wild base is a field run this way by the enemy. Its regiment is its garrison, as large as it
// started; its bay also refills the gangs that have their home there, and rebuilds the enemy's
// mobile HQ. Nothing of a wild base is free: all of it is paid from the store its extractors and
// solar collectors fill.
//
// A field of the player's faction is never lost to a raid alone. When its Field HQ is down to
// `darkAt` of its armour the site shuts: the HQ cannot be hurt, its extractors, collectors and
// bay stop, and it mends until `relightAt`. Only the enemy's mobile HQ takes a shut site
// (systems/master.js).
//
// Neighbours: when a field this faction once held is not its own any more, the nearest of its
// fields within reach retakes it. Its regiment musters at home at a larger size, waits until no
// raid is on the lost field, marches, clears it, and one of its builders raises the Field HQ.

import { addFx, alive, dist, enemiesNear, friendly, hostile, makePack, pay, say, spawnUnit } from './world.js';

const ROSTER = { ours: ['peewee', 'peewee', 'rocko', 'thud', 'peewee', 'rocko'], wild: ['ak', 'ak', 'storm'] };

export const siteUnits = (world, f, job) =>
  world.units.filter((u) => u.alive && u.siteId === f.id && u.job === job);

export function siteSystem(world, dt) {
  const cfg = world.cfg.site;
  if (!cfg.ai) return;
  for (const f of world.fields) {
    const hq = alive(world, f.hqId);
    if (!hq || hq.built < 1) continue;
    const ours = friendly(world, hq.team, 'player');
    if (ours) darkSite(world, f, hq, dt);
    const pack = regiment(world, f, hq);
    if (!f.shut) runBay(world, f, hq, pack, dt);
    f.thinkIn = (f.thinkIn || 0) - dt;
    if (f.thinkIn > 0) continue;
    f.thinkIn = 1;
    for (const b of siteUnits(world, f, 'builder')) b.standing ??= { kind: 'site', fieldId: f.id };
    if (ours) relief(world, f, hq, pack);
  }
}

function darkSite(world, f, hq, dt) {
  const cfg = world.cfg.site;
  if (!f.shut && hq.hp <= hq.def.hp * cfg.darkAt) {
    f.shut = hq.shut = true;
    addFx(world, { kind: 'ring', x: f.x, y: f.y, r: f.radius, ttl: 1.6 });
    say(world, `${f.name} is beaten: the site shuts and mends itself`, 'bad');
  }
  if (!f.shut) return;
  hq.hp = Math.min(hq.def.hp * cfg.relightAt, hq.hp + hq.def.hp * cfg.darkMend * dt);
  const besieged = world.units.some((u) => u.alive && u.type === 'wildhq' && hostile(world, u.team, hq.team)
    && dist(u, hq) <= world.cfg.master.breachRange);
  if (hq.hp >= hq.def.hp * cfg.relightAt - 1e-6 && !besieged) {
    f.shut = hq.shut = false;
    say(world, `${f.name} relights`, 'good');
  }
}

// The field's regiment: the pack of the side that holds it.
function regiment(world, f, hq) {
  let pack = f.packId != null ? world.packs[f.packId] : null;
  if (pack && pack.side === hq.team) return pack;
  const ours = friendly(world, hq.team, 'player');
  pack = makePack(world, { name: `${f.name} regiment`, side: hq.team, siteId: f.id, x: f.x, y: f.y,
                           roam: { x: f.x, y: f.y, r: f.radius * 0.45 }, leash: f.radius + 250 });
  pack.cap = ours ? null : (f.base?.garrison || 6);    // null: config.js site.regiment
  f.packId = pack.id;
  return pack;
}

const living = (world, pack) => pack.members.filter((id) => alive(world, id)).length;

// What the bay builds next: { type, job, pack }, or null when the field has all it keeps.
function wanted(world, f, hq, pack) {
  const cfg = world.cfg.site, ours = friendly(world, hq.team, 'player');
  if (siteUnits(world, f, 'builder').length < cfg.builders) return { type: ours ? 'builder' : 'wildbuilder', job: 'builder' };
  const cap = f.relief ? cfg.reliefMuster : pack.cap ?? cfg.regiment;
  const n = living(world, pack), roster = ours ? ROSTER.ours : ROSTER.wild;
  if (n < cap) return { type: roster[pack.made % roster.length], job: 'regiment', pack };
  if (ours) return null;
  for (const gang of world.packs) {
    if (gang.home !== f.id || gang.side !== hq.team || gang.task) continue;
    const have = gang.members.map((id) => alive(world, id)).filter(Boolean);
    if (have.length >= gang.cap) continue;
    const type = gang.roster.find((t) => have.filter((u) => u.type === t).length < gang.roster.filter((r) => r === t).length);
    if (type) return { type, job: 'gang', pack: gang };
  }
  const m = world.master;
  if (m && m.hqHome === f.id && !alive(world, m.hqId)) return { type: 'wildhq', job: 'mobilehq' };
  return null;
}

const MOBILE_HQ = { cost: { metal: 1500, energy: 6000 }, buildTime: 20000 };

function runBay(world, f, hq, pack, dt) {
  const cfg = world.cfg.site, st = f.stock;
  pack.made ??= 0;
  const bay = f.bay ??= { want: null, progress: 0, stalled: false };
  if (!bay.want) { bay.want = wanted(world, f, hq, pack); bay.progress = 0; }
  if (!bay.want) return;
  bay.stalled = st.metal <= st.storage.metal * cfg.floor || st.energy <= st.storage.energy * 0.2;
  if (bay.stalled) return;
  const def = world.types[bay.want.type], price = def.cost ? def : MOBILE_HQ;
  const want = Math.min((dt * cfg.bayPower) / price.buildTime, 1 - bay.progress);
  bay.progress += pay(st, price.cost, want);
  if (bay.progress < 1 - 1e-6) return;
  const { type, job, pack: into } = bay.want;
  bay.want = null;
  const a = world.rng() * Math.PI * 2, out = hq.def.radius + 40;
  const u = spawnUnit(world, type, hq.team, hq.x + Math.cos(a) * out, hq.y + Math.sin(a) * out);
  if (job === 'mobilehq') { world.master.hqId = u.id; return; }
  u.job = job;
  if (job !== 'gang') u.siteId = f.id;
  if (into) { u.packId = into.id; into.members.push(u.id); into.made = (into.made || 0) + 1; }
  if (job === 'builder') u.standing = { kind: 'site', fieldId: f.id };
}

// A fallen neighbour within reach, that no nearer field is already retaking.
function relief(world, f, hq, pack) {
  const cfg = world.cfg.site, mine = world.factionOf[hq.team];
  let r = f.relief;
  if (!r) {
    const lost = world.fields.find((b) => b !== f && b.claimed[mine] && b.faction !== mine && b.reliefBy == null
      && dist(b, f) <= cfg.reliefReach);
    if (!lost) return;
    lost.reliefBy = f.id;
    r = f.relief = { targetId: lost.id, phase: 'muster', since: world.time };
    say(world, `${f.name} musters its regiment to retake ${lost.name}`, 'info');
  }
  const b = world.fieldById[r.targetId];
  const done = () => { f.relief = null; b.reliefBy = null; pack.task = null; };
  if (b.faction === mine) { say(world, `${b.name} is retaken by ${f.name}'s regiment`, 'good'); done(); return; }
  const n = living(world, pack);
  if (r.phase === 'muster') {
    pack.task = null;
    const raided = world.packs.some((p) => p.task && p.task.raidOf === b.id && hostile(world, p.side, hq.team) && living(world, p));
    const ready = n >= cfg.reliefMuster || (world.time - r.since > 180 && n >= cfg.reliefHold + 2);
    if (ready && !raided) {
      r.phase = 'march';
      say(world, `${f.name}'s regiment marches on ${b.name}`, 'info');
    }
    return;
  }
  if (n < cfg.reliefHold) {
    r.phase = 'muster';
    r.since = world.time;
    pack.task = null;
    say(world, `${f.name}'s regiment falls back to muster again`, 'warn');
    return;
  }
  pack.task = { x: b.x, y: b.y, leash: b.radius + 200, focusId: b.faction ? b.hqId : null };
  if (b.faction !== null || enemiesNear(world, hq.team, b.x, b.y, 420).length) return;
  // the ground is clear and nobody holds it: a builder of this field raises the Field HQ
  const builders = siteUnits(world, f, 'builder');
  if (builders.some((u) => u.order.kind === 'build' && u.order.what === 'fieldhq')) return;
  const one = builders.sort((p, q) => dist(p, b) - dist(q, b))[0];
  if (one) one.order = { kind: 'build', what: 'fieldhq', x: b.x, y: b.y };
}
