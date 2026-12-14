// Checks the mobile HQ's rules against the simulation, with no page:   node test/hq.mjs

import assert from 'node:assert/strict';
import { config } from '../src/config.js';
import { unitTypes } from '../src/data/units.js';
import { scenario } from '../src/data/scenario.js';
import { alive, createWorld, dist, spawnUnit } from '../src/sim/world.js';
import { orderAttack, orderBoard, orderLoad, orderMove, orderQueue, orderToggleMode, orderUnload } from '../src/sim/orders.js';
import { step } from '../src/sim/sim.js';

const DT = 1 / config.sim.hz;

// A world with no wild machines unless asked, its first tick already run.
function game({ packs = [], cfg = {} } = {}) {
  const c = structuredClone(config);
  Object.assign(c.hq, cfg);
  // no camp plan: the camp has its own checks (test/loop.mjs)
  c.site.ai = false;    // no base builds anything meanwhile
  const w = createWorld(c, unitTypes, { ...scenario, packs, campPlan: [] });
  // the city banks nothing here: these checks are about the HQ's own stock
  w.siteById.anvil.stock.storage = { metal: 0, energy: 0 };
  c.war.cityStorage = 0;
  step(w, DT);
  return { w, hq: alive(w, w.hqId), cmd: alive(w, w.commanderId), me: w.teams.player,
           run: (s) => { for (let t = 0; t < s - 1e-9; t += DT) step(w, DT); } };
}
const until = (g, test, limit) => {
  const t0 = g.w.time;
  while (!test()) { g.run(DT); if (g.w.time - t0 > limit) return null; }
  return g.w.time - t0;
};
const near = (a, b, tol, what) => assert.ok(Math.abs(a - b) <= tol, `${what}: ${a} is not ${b} ± ${tol}`);
const aboard = (g) => g.hq.cargo.length;

const tests = {
  'it stands in the starting city, in transport mode'() {
    const g = game();
    assert.ok(dist(g.hq, g.w.siteById.anvil) < g.w.siteById.anvil.radius);
    assert.equal(g.hq.mode, 'transport');
  },

  'storage is 1000/1000 for the Commander and 1000/1000 more for the HQ'() {
    const g = game();
    assert.deepEqual(g.me.storage, { metal: 2000, energy: 2000 });
    g.run(60);
    assert.ok(g.me.energy <= 2000 && g.me.energy === g.me.storage.energy);
    g.hq.hp = 1; g.hq.alive = false;
    g.run(2 * DT);
    assert.deepEqual(g.me.storage, { metal: 1000, energy: 1000 });
    assert.ok(g.me.energy <= 1000);
  },

  'deploying takes 5 seconds, packing 30'() {
    const g = game();
    orderToggleMode(g.w, g.hq.id);
    near(until(g, () => g.hq.mode === 'base', 60), 5, 0.1, 'deploy');
    orderToggleMode(g.w, g.hq.id);
    near(until(g, () => g.hq.mode === 'transport', 60), 30, 0.1, 'pack');
  },

  'only transport mode drives'() {
    const g = game();
    const from = { x: g.hq.x, y: g.hq.y };
    for (const mode of ['deploying', 'base', 'packing']) {
      Object.assign(g.hq, { mode, modeLeft: 9 });
      orderMove(g.w, [g.hq.id], from.x + 400, from.y);
      g.run(2);
      near(dist(g.hq, from), 0, 0.01, mode);
    }
    g.hq.mode = 'transport';
    orderMove(g.w, [g.hq.id], from.x + 400, from.y);
    g.run(10);
    near(dist(g.hq, from), 400, 8, 'driven');
  },

  'base mode makes 5 metal and 100 energy'() {
    const g = game();
    orderToggleMode(g.w, g.hq.id);
    g.run(6);
    near(g.me.income.metal, 5, 1e-9, 'metal');     // the city's income goes to the city's own store
    near(g.me.income.energy, 100, 1e-9, 'energy');
  },

  'transport mode makes 100 energy and no metal, and uses 50 only while it moves'() {
    const g = game();
    near(g.me.income.metal, 0, 1e-9, 'metal');
    g.me.energy = 500;
    g.run(2);
    near(g.me.energy, 700, 5, 'parked');
    orderMove(g.w, [g.hq.id], g.hq.x + 2000, g.hq.y);
    g.run(1);
    g.me.energy = 500;
    g.run(4);
    near(g.me.energy, 700, 5, 'driving: 4 s of +100 -50');
  },

  'a circle load takes aboard every unit inside it and no other'() {
    const g = game();
    const far = spawnUnit(g.w, 'peewee', 'player', g.hq.x - 400, g.hq.y + 100);
    assert.equal(orderLoad(g.w, g.hq.id, g.cmd.x, g.cmd.y, 130), 11);
    const t = until(g, () => aboard(g) === 11, 30);
    assert.ok(t !== null, `only ${aboard(g)} aboard`);
    assert.ok(far.aboard === null && g.cmd.aboard === g.hq.id);
    assert.equal(g.hq.order.kind, 'idle');
  },

  'the Commander commands from inside, and the cargo rides free'() {
    const g = game();
    orderLoad(g.w, g.hq.id, g.cmd.x, g.cmd.y, 130);
    until(g, () => aboard(g) === 11, 30);
    orderMove(g.w, [g.hq.id], 1500, 1250);
    until(g, () => g.hq.order.kind === 'idle', 60);
    near(dist(g.cmd, g.hq), 0, 1, 'the Commander rides');
    for (const id of g.hq.cargo) { const u = alive(g.w, id); if (u.fuel !== null) assert.equal(u.fuel, 100); }
    assert.equal(g.w.outcome, null);
  },

  'a circle unload drives there and spreads the cargo inside it'() {
    const g = game();
    orderLoad(g.w, g.hq.id, g.cmd.x, g.cmd.y, 130);
    until(g, () => aboard(g) === 11, 30);
    const c = { x: 1400, y: 1250, r: 160 };
    orderUnload(g.w, g.hq.id, c.x, c.y, c.r);
    assert.ok(until(g, () => aboard(g) === 0, 60) !== null);
    g.run(8);
    const army = g.w.units.filter((u) => u.team === 'player' && u !== g.hq);
    assert.equal(army.length, 11);
    for (const u of army) assert.ok(dist(u, c) < c.r + 70, `${u.type} at ${dist(u, c)}`);
  },

  'in base mode it loads what comes to it and unloads beside itself'() {
    const g = game();
    orderToggleMode(g.w, g.hq.id);
    g.run(6);
    const at = { x: g.hq.x, y: g.hq.y };
    orderLoad(g.w, g.hq.id, g.cmd.x, g.cmd.y, 130);
    assert.ok(until(g, () => aboard(g) === 11, 30) !== null);
    orderUnload(g.w, g.hq.id, at.x + 1500, at.y, 100);
    assert.ok(until(g, () => aboard(g) === 0, 30) !== null);
    near(dist(g.hq, at), 0, 0.01, 'it did not move');
  },

  'a full HQ leaves the rest behind'() {
    const g = game({ cfg: { capacity: 5 } });
    orderBoard(g.w, g.w.units.map((u) => u.id), g.hq.id);
    g.run(30);
    const slots = g.hq.cargo.reduce((n, id) => n + alive(g.w, id).def.cargo, 0);
    assert.ok(slots <= 5 && slots >= 4, `${slots} slots`);
  },

  'the bays build only in base mode, side by side, for metal and energy'() {
    const g = game();
    orderQueue(g.w, g.hq.id, 'flash', 1);
    orderQueue(g.w, g.hq.id, 'peeper', 1);
    g.run(10);
    assert.equal(g.hq.bays.ground.progress, 0);
    g.me.metal = g.me.energy = 1900;
    orderToggleMode(g.w, g.hq.id);
    g.run(7);
    assert.ok(g.hq.bays.ground.progress > 0 && g.hq.bays.air.progress > 0);
    const before = g.w.units.length;
    assert.ok(until(g, () => g.w.units.length === before + 2, 60) !== null);
    const types = g.w.units.slice(-2).map((u) => u.type).sort();
    assert.deepEqual(types, ['flash', 'peeper']);
  },

  'each bay takes only its own kinds'() {
    const g = game();
    for (const t of ['peewee', 'stumpy', 'anaconda', 'thunder', 'commander', 'ak']) orderQueue(g.w, g.hq.id, t, 1);
    assert.deepEqual(g.hq.bays.ground.queue, ['peewee', 'stumpy', 'anaconda']);
    assert.deepEqual(g.hq.bays.air.queue, ['thunder']);
  },

  'a unit costs what its type says'() {
    const g = game();
    orderToggleMode(g.w, g.hq.id);
    g.run(6);
    g.me.metal = 1000; g.me.energy = 1000;
    orderQueue(g.w, g.hq.id, 'peewee', 1);
    const n = g.w.units.length;
    const t = until(g, () => g.w.units.length > n, 30);
    near(g.me.metal, 1000 + t * 5 - 53, 2, 'metal');
    near(g.me.energy, 1000 + t * 100 - 697, 15, 'energy');
  },

  'an empty stock slows a bay, and packing keeps what it built'() {
    const g = game();
    orderToggleMode(g.w, g.hq.id);
    g.run(6);
    g.me.metal = 0; g.me.energy = 0;
    orderQueue(g.w, g.hq.id, 'stumpy', 1);
    g.run(5);
    const p = g.hq.bays.ground.progress;
    assert.ok(g.hq.bays.ground.stalled && p > 0 && p < 0.3);
    orderToggleMode(g.w, g.hq.id);
    g.run(10);
    near(g.hq.bays.ground.progress, p, 0.02, 'kept');
  },

  'taking a unit off the queue pays back what it had cost'() {
    const g = game();
    orderToggleMode(g.w, g.hq.id);
    g.run(6);
    g.me.metal = g.me.energy = 800;
    orderQueue(g.w, g.hq.id, 'thud', 1);
    g.run(4);
    const m = g.me.metal, p = g.hq.bays.ground.progress;
    orderQueue(g.w, g.hq.id, 'thud', -1);
    near(g.me.metal - m, 147 * p, 1e-6, 'refund');
    assert.equal(g.hq.bays.ground.queue.length, 0);
  },

  'its turrets hit an enemy on any side, in every mode'() {
    for (const mode of ['transport', 'deploying', 'base', 'packing']) {
      for (let i = 0; i < 16; i++) {
        const g = game();
        Object.assign(g.hq, { mode, modeLeft: 20 });
        // the army out of the way, so that only the HQ can be what shoots
        g.w.units = g.w.units.filter((u) => u === g.hq);
        const a = (i / 16) * Math.PI * 2;
        const foe = spawnUnit(g.w, 'storm', 'wild', g.hq.x + Math.cos(a) * 250, g.hq.y + Math.sin(a) * 250);
        foe.def = { ...foe.def, weapon: null, speed: 0 };
        g.run(2);
        assert.ok(foe.hp < foe.def.hp, `${mode}, ${Math.round((a * 180) / Math.PI)} degrees`);
      }
    }
  },

  'radar shows what is out of sight, sonar what is under water'() {
    const g = game();
    const at = (d) => spawnUnit(g.w, 'ak', 'wild', g.hq.x + d, g.hq.y);
    const seen = at(300), heard = at(1200), far = at(1700), sub = at(600);
    sub.def = { ...sub.def, submerged: true };
    step(g.w, DT);
    assert.deepEqual([seen, heard, far, sub].map((u) => [u.visible, u.blip]),
      [[true, false], [false, true], [false, false], [false, true]]);
  },

  'deployed, its supply area is twice as wide'() {
    const g = game();
    const u = g.w.units.find((x) => x.type === 'peewee');
    // 400 from the HQ, 250 from the Commander: outside both areas of 230
    for (const [o, x] of [[g.hq, 1500], [g.cmd, 2150], [u, 1900]]) Object.assign(o, { x, y: 1250 });
    u.fuel = 20;
    g.run(1);
    assert.equal(u.fuel, 20);
    g.hq.mode = 'base';
    g.run(2);
    assert.ok(u.fuel > 40);
  },

  'a Thunder bombs what it is sent at, and shells pass aircraft by'() {
    const g = game();
    const still = (type, x) => {
      const u = spawnUnit(g.w, type, 'wild', x, 2000);
      u.def = { ...u.def, weapon: null, speed: 0 };
      return u;
    };
    const tank = still('storm', 900);
    const t = spawnUnit(g.w, 'thunder', 'player', g.cmd.x, g.cmd.y);
    g.cmd.x = 900; g.cmd.y = 1800;
    const hp = tank.hp;
    orderAttack(g.w, [t.id], tank.id);
    assert.ok(until(g, () => tank.hp < hp, 30) !== null, 'never bombed');
    const thud = g.w.units.find((u) => u.type === 'thud');
    const flyer = still('peeper', 1000);
    tank.alive = false;
    thud.x = 850; thud.y = 2000;
    // nothing left that could hit an aircraft but the Thud's shells
    g.w.units = g.w.units.filter((u) => u === thud || u === flyer || u === g.cmd);
    g.cmd.def = { ...g.cmd.def, weapon: null };
    g.run(6);
    assert.equal(flyer.hp, flyer.def.hp);
  },

  'losing it loses everyone aboard, and sets the player back to the city'() {
    const g = game();
    orderLoad(g.w, g.hq.id, g.cmd.x, g.cmd.y, 130);
    until(g, () => aboard(g) === 11, 30);
    g.hq.alive = false;
    g.run(3 * DT);
    assert.equal(g.w.units.filter((u) => u.team === 'player').length, 0);
    assert.equal(g.w.outcome, null);              // nobody is beaten
    g.run(config.war.respawn + 1);
    const city = g.w.siteById.anvil, cmd = alive(g.w, g.w.commanderId), hq = alive(g.w, g.w.hqId);
    assert.ok(cmd && hq && cmd !== g.cmd && hq !== g.hq);
    assert.ok(dist(cmd, city) < city.radius && dist(hq, city) < city.radius);
    assert.equal(g.w.setbacks, 2);
  },
};

let failed = 0;
for (const [name, test] of Object.entries(tests)) {
  try { test(); console.log(`ok    ${name}`); }
  catch (e) { failed++; console.log(`FAIL  ${name}\n      ${e.message.split('\n').slice(0, 6).join('\n      ')}`); }
}
console.log(`${Object.keys(tests).length - failed} passed, ${failed} failed`);
process.exit(failed ? 1 : 0);
