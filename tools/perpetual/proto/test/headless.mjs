// Plays the scenario with no page, under a simple scripted player, and prints how it went:
// a quick read on balance after a change to the numbers.
//
//   node test/headless.mjs [seeds] [walk] [ai] [key=value ...]
//   e.g.  node test/headless.mjs 5 enemy.defencePower=0.5
//
// The script: load the whole army into the mobile HQ, drive it over the south ford to a spot
// out of the towers' reach, set everyone down, deploy, and queue units in the ground bay.
// When the queue is done (or after BUILD_FOR seconds) send everyone at Ridgefield with the
// Commander a little behind; the bays go on building while the stock pays, and what they make
// joins as it leaves. Once the enemy HQ has fallen and the field is clear, have the Commander
// build a Field HQ in its middle, then an extractor and solar collectors, and stay there. From
// then on the field runs itself and the enemy's master AI raids it: the table says how the field
// fared until the end (the raids sent, the times it shut, whether it is still held). With `walk`
// the army marches there on foot from the city and nothing is built: the starting army alone.
// It is a careless player that orders its army by hand (the army AI is off) and builds no supply
// line. test/hq.mjs and test/loop.mjs check the rules themselves.

import { config } from '../src/config.js';
import { unitTypes } from '../src/data/units.js';
import { scenario } from '../src/data/scenario.js';
import { alive, createWorld, dist } from '../src/sim/world.js';
import { placeProblem } from '../src/sim/field.js';
import { orderAttack, orderBuild, orderLoad, orderMove, orderQueue, orderReclaim, orderToggleMode, orderUnload } from '../src/sim/orders.js';
import { nearestWreck } from '../src/sim/wrecks.js';
import { step } from '../src/sim/sim.js';

const args = process.argv.slice(2);
const seeds = Number(args.find((a) => /^\d+$/.test(a)) || 3);
const walk = args.includes('walk');
const overrides = args.filter((a) => a.includes('='));

function setPath(obj, path, value) {
  const keys = path.split('.');
  const last = keys.pop();
  keys.reduce((o, k) => o[k], obj)[last] = value;
}

const STAGE = { x: 2800, y: 2750 };
const QUEUE = { stumpy: 6, thud: 6 };
const BUILD_FOR = 120;
const END = 1500;

function play(seed) {
  const cfg = structuredClone(config);
  cfg.sim.seed = seed;
  for (const o of overrides) { const [k, v] = o.split('='); setPath(cfg, k, v === 'true' || v === 'false' ? v === 'true' : Number(v)); }
  const world = createWorld(cfg, unitTypes, scenario);
  world.army.on = args.includes('ai');     // `ai`: the army's AI is left on beside the script
  const dt = 1 / cfg.sim.hz;
  const field = world.fieldById.ridgefield;
  const army = () => world.units.filter((u) => u.team === 'player' && u.def.speed > 0 && !u.def.isHq && !u.siteId);
  let takenAt = null, raids = 0, ops = 0, shuts = 0, wasShut = false;
  let phase = walk ? 'march' : 'board', next = 0, hqDownAt = null, wonAt = null, fuelLow = 100, dry = 0;
  let deployedAt = null;
  const built = [], hq = world.byId.get(world.hqId);
  const start = army().length;

  if (walk) orderMove(world, army().map((u) => u.id), STAGE.x, STAGE.y);
  else orderLoad(world, hq.id, hq.x + 40, hq.y + 185, 200);
  while (world.time < END && !world.outcome) {
    step(world, dt);
    if (takenAt === null && field.faction === world.factionOf.player) takenAt = world.time;
    const n = world.master ? world.master.ops.length : 0;
    if (n > ops) raids += n - ops;
    ops = n;
    if (field.shut && !wasShut) shuts++;
    wasShut = field.shut;
    for (const u of world.units) {
      if (u.team !== 'player' || u.fuel === null) continue;
      fuelLow = Math.min(fuelLow, u.fuel);
      if (u.fuel === 0) dry += dt;
    }
    if (field.faction !== 'wild' && hqDownAt === null) hqDownAt = world.time;
    if (world.time < next) continue;
    next = world.time + 1;
    if (process.env.TRACE && Math.round(world.time) % 60 === 0) {
      const inF = (t) => world.units.filter((u) => u.alive && u.areaId === field.id && u.type === t).length;
      console.log(Math.round(world.time), phase, 'army', army().length, 'stock', Math.round(world.teams.player.metal),
        '| base store', Math.round(field.stock.metal), Math.round(field.stock.energy), 'mex', inF('mex'), 'solar', inF('solar'),
        'llt', inF('llt'), 'hlt', inF('hlt'), 'garrison', field.packId != null ? world.packs[field.packId].members.filter((id) => alive(world, id)).length : '-',
        'wild near', world.units.filter((u) => u.alive && u.team === 'wild' && !u.def.isStructure && dist(u, field) < 1500).length,
        'hq', Math.round(alive(world, field.hqId)?.hp ?? 0), 'setbacks', world.setbacks);
    }

    const cmd = alive(world, world.commanderId);
    if (!cmd) continue;      // set back: it comes back at the city
    const fighters = army().filter((u) => !u.def.isCommander);
    // what it fights: whatever it sees near the army, and every structure of the base, whose
    // places the player can learn from the HQ's radar
    const foes = world.units.filter((u) => u.team === 'wild' && dist(u, field) < field.radius + 900
      && (u.def.isStructure || u.def.isHq ? phase === 'assault' || phase === 'build'
        : (u.visible || u.blip) && (phase !== 'march' || dist(u, cmd) < 700)));

    if (phase === 'board' && hq.cargo.length === start) { phase = 'drive'; orderUnload(world, hq.id, STAGE.x, STAGE.y, 110); }
    if (phase === 'drive' && !hq.cargo.length && hq.order.kind === 'idle') {
      phase = 'build-up';
      orderToggleMode(world, hq.id);
      for (const [type, n] of Object.entries(QUEUE)) orderQueue(world, hq.id, type, n);
    }
    if (phase === 'build-up' && hq.mode === 'base' && deployedAt === null) deployedAt = world.time;
    if (phase === 'build-up' && deployedAt !== null
        && (Object.values(hq.bays).every((b) => !b.queue.length) || world.time - deployedAt > BUILD_FOR)) {
      phase = 'assault';
    }
    if (phase === 'build-up' && foes.length) fight(world, fighters, foes);
    if (phase === 'march' && army().every((u) => u.order.kind === 'idle' || dist(u, STAGE) < 150)) phase = 'assault';
    if (phase === 'march' && foes.length) fight(world, fighters, foes);
    // while the assault goes on, the bays keep building whatever the stock pays for
    if ((phase === 'assault' || phase === 'build') && hq.alive && hq.mode === 'base'
        && Object.values(hq.bays).every((b) => !b.queue.length) && world.teams.player.metal > 400) {
      for (const [type, n] of Object.entries(QUEUE)) orderQueue(world, hq.id, type, n / 3);
    }
    if (phase === 'assault') {
      if (foes.length) {
        fight(world, fighters, foes);
        // the Commander keeps a little behind the army, so it stays in range
        const cx = fighters.reduce((s, u) => s + u.x, 0) / Math.max(1, fighters.length);
        const cy = fighters.reduce((s, u) => s + u.y, 0) / Math.max(1, fighters.length);
        if (fighters.length && cmd.order.kind !== 'reclaim' && dist(cmd, { x: cx, y: cy }) > 180) orderMove(world, [cmd.id], cx - 140, cy);
      } else if (field.faction !== 'wild') {
        phase = 'build';
        orderMove(world, fighters.map((u) => u.id), field.x - 150, field.y);
      } else {
        orderMove(world, army().map((u) => u.id), field.x - 200, field.y);
      }
    }
    // the enemy's mobile HQ can retake a field left neutral: then the assault is on again
    if (phase === 'build' && field.faction && field.faction !== world.factionOf.player) phase = 'assault';
    if (phase === 'build' && cmd.order.kind === 'idle' && !foes.length) {
      // what the field lacks: its HQ, then two extractors, then two collectors
      const has = (t) => world.units.filter((u) => u.alive && u.areaId === field.id && u.type === t).length;
      const want = field.faction === null ? 'fieldhq' : field.faction !== world.factionOf.player ? null
        : has('mex') < 2 ? 'mex' : has('solar') < 2 ? 'solar' : null;
      const spot = want === 'fieldhq' ? field : want === 'mex' ? freePatch(world, cmd) : want ? solarSpot(world, field) : null;
      if (spot) { orderBuild(world, [cmd.id], want, spot.x, spot.y); built.push(want); }
    }
    if (phase === 'build' && foes.length) fight(world, fighters, foes);
    // the Commander reclaims a wreck within reach while nothing is near enough to shoot it; in the
    // build phase only once it has nothing left to build
    if ((phase === 'assault' || phase === 'build') && (phase === 'assault' ? cmd.order.kind !== 'reclaim' : cmd.order.kind === 'idle')
        && !foes.some((f) => !f.def.isStructure && dist(f, cmd) < 300)) {
      // never one inside the reach of an enemy gun: the base's towers are known from the radar
      const covered = (k) => world.units.some((f) => f.alive && f.team === 'wild' && f.def.weapon && dist(f, k) < f.def.weapon.range + 60);
      const w = nearestWreck(world, cmd, { x: cmd.x, y: cmd.y, r: 320 }, (k) => k.seen && !covered(k));
      if (w) orderReclaim(world, [cmd.id], w.id);
    }
  }
  if (world.outcome === 'won') wonAt = world.time;

  const left = army();
  const count = (t) => left.filter((u) => u.type === t).length;
  const cmd = alive(world, world.commanderId);
  return {
    seed, outcome: world.outcome || 'unfinished',
    hqDownAt: hqDownAt && Math.round(hqDownAt), wonAt: wonAt && Math.round(wonAt),
    takenAt: takenAt && Math.round(takenAt), heldAtEnd: field.faction === world.factionOf.player,
    raids, shuts, setbacks: world.setbacks,
    regiment: field.packId != null ? world.packs[field.packId].members.filter((id) => alive(world, id)).length : 0,
    fieldTowers: world.units.filter((u) => u.alive && u.areaId === field.id && u.def.defence).length,
    army: left.length,
    built: hq.bays ? Object.values(hq.bays).reduce((s, b) => s + b.made, 0) : 0,
    commanderHp: cmd ? Math.round(cmd.hp) : 0,
    fuelLow: Math.round(fuelLow), drySeconds: Math.round(dry),
    metal: Math.round(world.teams.player.metal),
    reclaimed: Math.round(world.teams.player.reclaimed), baseReclaimed: Math.round(field.stock.reclaimed),
  };
}

// Each fighter takes what is closest, with one rule of siege: while the base still has
// extractors, they come first, unless an enemy unit is on top of the fighter. A base with no
// income replaces nothing.
function fight(world, fighters, foes) {
  const mexes = foes.filter((f) => f.type === 'mex');
  for (const u of fighters) {
    const close = foes.filter((f) => !f.def.isStructure && !f.def.isHq && dist(u, f) < 260);
    const from = close.length ? close : mexes.length ? mexes : foes;
    let best = from[0];
    for (const f of from) if (dist(u, f) < dist(u, best)) best = f;
    if (u.order.kind !== 'attack' || u.order.targetId !== best.id) orderAttack(world, [u.id], best.id);
  }
}

function freePatch(world, cmd) {
  const open = world.patches.filter((p) => !placeProblem(world, 'player', 'mex', p.x, p.y));
  open.sort((a, b) => dist(a, cmd) - dist(b, cmd));
  return open[0] || null;
}

function solarSpot(world, field) {
  for (let r = 120; r < field.radius; r += 60) {
    for (let a = 0; a < Math.PI * 2; a += 0.5) {
      const p = { x: field.x + Math.cos(a) * r, y: field.y + Math.sin(a) * r };
      if (!placeProblem(world, 'player', 'solar', p.x, p.y)) return p;
    }
  }
  return null;
}

const rows = [];
for (let s = 1; s <= seeds; s++) rows.push(play(s));
console.table(rows);
