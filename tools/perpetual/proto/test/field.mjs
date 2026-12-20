// Checks the land and the metal field's rules against the simulation, with no page:
//   node test/field.mjs

import assert from 'node:assert/strict';
import { config } from '../src/config.js';
import { unitTypes } from '../src/data/units.js';
import { scenario } from '../src/data/scenario.js';
import { alive, createWorld, dist, spawnUnit } from '../src/sim/world.js';
import { claimField, fieldState, placeProblem } from '../src/sim/field.js';
import { passable } from '../src/sim/terrain.js';
import { orderBuild, orderMove } from '../src/sim/orders.js';
import { step } from '../src/sim/sim.js';

const DT = 1 / config.sim.hz;

// A world with no wild packs, its first tick already run. `base: false` leaves the enemy base
// out, and the field neutral.
function game({ cfg = {}, base = true } = {}) {
  const c = structuredClone(config);
  for (const [k, v] of Object.entries(cfg)) Object.assign(c[k], v);
  const sites = base ? scenario.sites : scenario.sites.map((s) => ({ ...s, base: undefined }));
  const w = createWorld(c, unitTypes, { ...scenario, sites, packs: [] });
  step(w, DT);
  return { w, cmd: alive(w, w.commanderId), field: w.fieldById.ridgefield, me: w.teams.player,
           run: (s) => { for (let t = 0; t < s - 1e-9; t += DT) step(w, DT); } };
}
const until = (g, test, limit) => {
  const t0 = g.w.time;
  while (!test()) { g.run(DT); if (g.w.time - t0 > limit) return null; }
  return g.w.time - t0;
};
// One unit alone with the Commander beside it, so the command range holds nobody back.
function alone(g, type, x, y) {
  g.w.units = g.w.units.filter((u) => u === g.cmd);
  Object.assign(g.cmd, { x, y });
  return spawnUnit(g.w, type, 'player', x + 30, y);
}
const kill = (g, u) => { u.hp = 0; u.alive = false; g.run(2 * DT); };
const near = (a, b, tol, what) => assert.ok(Math.abs(a - b) <= tol, `${what}: ${a} is not ${b} ± ${tol}`);
const open = (w, x, y) => passable(w.terrain, 'ground', x, y);
// The field held by the player's faction with no HQ of its own standing in it (no supply area
// of the player's touches it), as a Field HQ would leave it but for the HQ.
const hold = (g) => { g.field.faction = g.w.factionOf.player; };

const tests = {
  'kbots cross the river only at a ford, and never stand in closed ground'() {
    const g = game({ cfg: { command: { range: 9000 } } });
    const u = alone(g, 'peewee', 1900, 2200);
    orderMove(g.w, [u.id], 2700, 2200);
    let wet = 0, crossedAt = null;
    until(g, () => {
      if (!open(g.w, u.x, u.y)) wet++;
      if (crossedAt === null && u.x > 2400) crossedAt = { x: u.x, y: u.y };
      return u.order.kind === 'idle';
    }, 200);
    assert.ok(dist(u, { x: 2700, y: 2200 }) < 10, `ended at ${Math.round(u.x)},${Math.round(u.y)}`);
    assert.equal(wet, 0);
    // the straight line is water: it went round by a ford, north or south
    assert.ok(Math.abs(crossedAt.y - 1350) < 250 || Math.abs(crossedAt.y - 3100) < 250, `crossed at y ${Math.round(crossedAt.y)}`);
  },

  'hovercraft cross the water straight; aircraft cross everything'() {
    for (const type of ['skimmer', 'peeper']) {
      const g = game({ cfg: { command: { range: 9000 } } });
      const u = alone(g, type, 1900, 2200);
      orderMove(g.w, [u.id], 2700, 2200);
      let maxOff = 0;
      until(g, () => { maxOff = Math.max(maxOff, Math.abs(u.y - 2200)); return u.order.kind === 'idle'; }, 60);
      assert.ok(maxOff < 40, `${type} strayed ${Math.round(maxOff)} off the line`);
    }
  },

  'an order into a lake ends at its shore'() {
    const g = game({ cfg: { command: { range: 9000 } } });
    const u = alone(g, 'peewee', 1300, 3700);
    orderMove(g.w, [u.id], 1300, 4150);
    assert.ok(until(g, () => u.order.kind === 'idle', 60) !== null, 'never stopped');
    assert.ok(open(g.w, u.x, u.y) && u.y < 4000, `stopped at ${Math.round(u.x)},${Math.round(u.y)}`);
  },

  'forest slows whoever walks through it'() {
    const g = game({ cfg: { command: { range: 9000 } } });
    const u = alone(g, 'peewee', 1250, 1000);
    g.cmd.y = 1100;
    const x0 = u.x;
    orderMove(g.w, [u.id], x0 + 100, 1000);
    g.run(0.5);
    assert.ok(Math.abs(u.x - x0 - 0.5 * u.def.speed * g.w.cfg.terrain.slowSpeed) < 2, `moved ${u.x - x0}`);
  },

  'an enemy-held field takes nothing; its HQ falling leaves it neutral'() {
    const g = game();
    const p = g.field.patches[0], f = g.field;
    for (const what of ['mex', 'fieldhq']) {
      assert.match(placeProblem(g.w, 'player', what, what === 'mex' ? p.x : f.x, what === 'mex' ? p.y : f.y), /enemy-held/);
    }
    assert.match(placeProblem(g.w, 'player', 'solar', f.x - 500, f.y), /enemy-held/);
    kill(g, alive(g.w, f.hqId));
    assert.equal(f.faction, null);
    assert.match(placeProblem(g.w, 'player', 'mex', p.x, p.y), /neutral/);
    assert.match(placeProblem(g.w, 'player', 'fieldhq', f.x + 50, f.y), /middle/);
    assert.equal(placeProblem(g.w, 'player', 'fieldhq', f.x, f.y), null);
    // the defences still standing keep firing
    assert.ok(g.w.units.some((u) => u.team === 'wild' && u.def.defence));
  },

  'a Field HQ, built for 500 metal and 2000 energy, takes a neutral field for the faction'() {
    const g = game({ base: false });
    const f = g.field;
    Object.assign(g.cmd, { x: f.x - 60, y: f.y });
    g.me.metal = 1000;
    orderBuild(g.w, [g.cmd.id], 'fieldhq', f.x, f.y);
    let paid = { metal: 0, energy: 0 };
    const t = until(g, () => {
      const frame = g.w.units.find((u) => u.type === 'fieldhq');
      if (frame) paid = { metal: frame.built * 500, energy: frame.built * 2000 };
      return f.faction !== null;
    }, 120);
    const want = unitTypes.fieldhq.buildTime / unitTypes.commander.build.power;
    assert.ok(t !== null && Math.abs(t - want) < 2, `took ${t} s, not ${want}`);
    assert.deepEqual(paid, { metal: 500, energy: 2000 });
    assert.equal(f.faction, g.w.factionOf.player);
    const hq = alive(g.w, f.hqId);
    assert.equal(hq.team, 'player');
    assert.equal(hq.mode, 'base');
    // the field is the faction's, not the player's: an ally builds in it as well
    const p = f.patches[0];
    assert.equal(placeProblem(g.w, 'player', 'mex', p.x, p.y), null);
    assert.equal(placeProblem(g.w, 'ally', 'mex', p.x, p.y), null);
    assert.match(placeProblem(g.w, 'wild', 'mex', p.x, p.y), /enemy-held/);
  },

  'a fallen Field HQ leaves the field neutral; what stands in it goes with the next HQ'() {
    const g = game({ base: false });
    const f = g.field, p = f.patches[0];
    const hq = Object.assign(spawnUnit(g.w, 'fieldhq', 'player', f.x, f.y), { mode: 'base' });
    claimField(g.w, f, hq);
    const m = Object.assign(spawnUnit(g.w, 'mex', 'player', p.x, p.y), { areaId: f.id, patchId: p.id });
    kill(g, hq);
    assert.equal(f.faction, null);
    assert.equal(m.team, 'player');
    const theirs = Object.assign(spawnUnit(g.w, 'enemyhq', 'wild', f.x, f.y), { mode: 'base' });
    claimField(g.w, f, theirs);
    assert.equal(m.team, 'wild');
  },

  'an extractor goes only on a patch, a collector only clear of one'() {
    const g = game({ base: false });
    const p = g.field.patches[0];
    hold(g);
    assert.equal(placeProblem(g.w, 'player', 'mex', p.x, p.y), null);
    assert.match(placeProblem(g.w, 'player', 'mex', p.x + 60, p.y), /metal patch/);
    assert.match(placeProblem(g.w, 'player', 'solar', p.x + 20, p.y), /patch/);
    assert.match(placeProblem(g.w, 'player', 'solar', 2420, 2200), /not buildable/);   // the river
  },

  'the Commander builds an extractor as a frame that rises, paid as it goes'() {
    const g = game({ base: false });
    hold(g);
    const p = g.field.patches[0];
    Object.assign(g.cmd, { x: p.x - 50, y: p.y });
    const m0 = g.me.metal;
    orderBuild(g.w, [g.cmd.id], 'mex', p.x, p.y);
    g.run(2);
    const frame = alive(g.w, p.structureId);
    assert.ok(frame && frame.built > 0 && frame.built < 1);
    assert.ok(g.me.metal < m0);
    const t = until(g, () => frame.built >= 1, 60);
    const want = unitTypes.mex.buildTime / unitTypes.commander.build.power;
    assert.ok(Math.abs(t + 2 - want) < 1, `took ${t + 2} s, not ${want}`);
    assert.equal(frame.hp, frame.def.hp);
  },

  'what is built in a field belongs to it: it runs on the field\'s store, and fills it'() {
    const g = game({ base: false });
    const p = g.field.patches[0], f = g.field, store = f.stock;
    hold(g);
    const put = (type, x, y) => Object.assign(spawnUnit(g.w, type, 'player', x, y), { areaId: f.id });
    const m = Object.assign(put('mex', p.x, p.y), { patchId: p.id, richness: p.richness });
    p.structureId = m.id;
    g.run(1);
    assert.equal(m.power, 0);                         // no energy in the field's store
    assert.equal(fieldState(g.w, f).linked, false);   // the Commander and the HQ are in the city
    const s = put('solar', f.x, f.y);
    g.run(1);
    assert.equal(m.power, 1);
    assert.equal(g.me.income.metal, 0);               // nothing of it reaches the stock
    assert.equal(store.income.metal, g.w.cfg.field.mexIncome * p.richness);
    assert.ok(store.metal > 1.5 && store.energy > 15);
    // 20 made for 30 needed: two thirds, once the store has run dry
    g.w.cfg.field.mexEnergy = 30;
    store.energy = 0;
    g.run(DT);
    assert.ok(Math.abs(fieldState(g.w, f).power - 2 / 3) < 1e-9);
    kill(g, s);
    assert.equal(m.power, 0);
  },

  'a field shares with every side of its faction, both ways, where their supply areas touch'() {
    const g = game({ base: false });
    const p = g.field.patches[0], f = g.field, store = f.stock;
    hold(g);
    const m = Object.assign(spawnUnit(g.w, 'mex', 'player', p.x, p.y), { areaId: f.id, patchId: p.id, richness: 1 });
    p.structureId = m.id;
    store.metal = 400;
    g.me.metal = 200;
    g.run(1);
    assert.equal(m.power, 0);
    assert.ok(store.metal > 400 - 1e-9);
    Object.assign(g.cmd, { x: f.x - f.radius - 100, y: f.y });     // its area reaches into the field
    g.run(1);
    assert.equal(fieldState(g.w, f).linked, true);
    // equally full: the stock's 2000 and the field's 500
    near(store.metal / store.storage.metal, g.me.metal / g.me.storage.metal, 0.01, 'metal');
    assert.equal(m.power, 1);                          // on the stock's energy
    // an ally's unit in the field is fed from the field's store
    const u = spawnUnit(g.w, 'peewee', 'ally', f.x, f.y + 300);
    u.fuel = 50;
    store.energy = 100;
    g.run(DT);
    assert.equal(u.supply, store.id);
  },

  'a destroyed extractor frees its patch'() {
    const g = game({ base: false });
    hold(g);
    const p = g.field.patches[0];
    Object.assign(g.cmd, { x: p.x - 50, y: p.y });
    orderBuild(g.w, [g.cmd.id], 'mex', p.x, p.y);
    g.run(1);
    kill(g, alive(g.w, p.structureId));
    assert.equal(p.structureId, null);
    assert.equal(g.cmd.order.kind, 'idle');
  },

  'the enemy shoots only what it sees'() {
    const g = game();
    const hlt = g.w.units.find((u) => u.type === 'hlt');
    // in the Gaat Gun's reach (400) but past its sight (350), with nothing else of its side near
    const u = alone(g, 'thud', hlt.x - 380 - 30, hlt.y);
    g.w.units.push(hlt);
    Object.assign(u.def = { ...u.def, weapon: null, speed: 0 });
    g.run(3);
    assert.equal(u.hp, u.def.hp);
    u.x = hlt.x - 300;
    g.run(3);
    assert.ok(u.hp < u.def.hp);
  },

  'a Field HQ carries a command range of its own, for as long as it stands'() {
    const g = game({ base: false });
    const f = g.field, r = g.w.cfg.command.fieldHqRange;
    assert.ok(dist(g.cmd, f) > g.w.cfg.command.range + r, 'the Commander is nowhere near');
    const u = spawnUnit(g.w, 'peewee', 'player', f.x + 300, f.y);
    const out = spawnUnit(g.w, 'peewee', 'player', f.x + r + 200, f.y);
    g.run(DT);
    assert.deepEqual([u.linked, out.linked], [false, false]);
    const frame = Object.assign(spawnUnit(g.w, 'fieldhq', 'player', f.x, f.y), { mode: 'base', built: 0.5 });
    g.run(DT);
    assert.equal(u.linked, false, 'a frame commands nobody');
    frame.built = 1;
    claimField(g.w, f, frame);
    orderMove(g.w, [u.id, out.id], f.x + 300, f.y + 200);
    g.run(2);
    assert.deepEqual([u.linked, out.linked], [true, false]);
    assert.ok(u.y > f.y && out.y === f.y, 'the one in range walks, the other stays shut down');
    // it may not walk out of the range
    orderMove(g.w, [u.id], f.x + r + 400, f.y);
    g.run(60);
    assert.ok(dist(u, f) <= r + 2 && u.linked, `it stopped at the edge, ${dist(u, f)} out`);
    kill(g, frame);
    assert.equal(u.linked, false);
  },

  'on enemy ground no supply area gives energy, until the field\'s HQ falls'() {
    const g = game({ base: false });
    const f = g.field;
    const theirs = Object.assign(spawnUnit(g.w, 'enemyhq', 'wild', f.x, f.y), { mode: 'base' });
    theirs.def = { ...theirs.def, turrets: [] };
    claimField(g.w, f, theirs);
    Object.assign(g.cmd, { x: f.x - 500, y: f.y });
    const u = spawnUnit(g.w, 'peewee', 'player', f.x - 450, f.y);      // in the Commander's area
    const edge = spawnUnit(g.w, 'peewee', 'player', f.x - f.radius - 10, f.y);   // the same, off the field
    for (const x of [u, edge]) { x.fuel = 50; x.hp = 100; }
    Object.assign(g.me, { energy: 1000, metal: 500 });
    g.run(1);
    assert.equal(u.enemyGround, true);
    assert.equal(u.fuel, 50, 'no energy on enemy ground');
    assert.ok(u.hp > 100, 'repairs go on');
    assert.ok(edge.fuel > 50, 'beside the field it refuels');
    orderMove(g.w, [u.id], f.x - 400, f.y);
    g.run(1);
    assert.ok(u.fuel < 50, 'and what it spends there is its own');
    kill(g, theirs);
    assert.equal(f.faction, null);
    const had = u.fuel;
    g.run(1);
    assert.ok(u.fuel > had, 'the HQ fallen, the ground is no longer the enemy\'s');
  },
};

let failed = 0;
for (const [name, fn] of Object.entries(tests)) {
  try { fn(); console.log(`ok    ${name}`); } catch (e) { failed++; console.log(`FAIL  ${name}\n      ${e.message.split('\n').join('\n      ')}`); }
}
console.log(`${Object.keys(tests).length - failed} passed, ${failed} failed`);
process.exit(failed ? 1 : 0);
