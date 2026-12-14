// Checks the supply areas' rules against the simulation, with no page:   node test/supply.mjs

import assert from 'node:assert/strict';
import { config } from '../src/config.js';
import { unitTypes } from '../src/data/units.js';
import { scenario } from '../src/data/scenario.js';
import { alive, createWorld, spawnUnit } from '../src/sim/world.js';
import { orderAttack, orderMove, orderShare } from '../src/sim/orders.js';
import { step } from '../src/sim/sim.js';

const DT = 1 / config.sim.hz;

// A world with no packs, its first tick already run.
function game() {
  const w = createWorld(structuredClone(config), unitTypes, { ...scenario, packs: [] });
  step(w, DT);
  return { w, cmd: alive(w, w.commanderId), hq: alive(w, w.hqId), me: w.teams.player, ally: w.teams.ally,
           allyHq: w.units.find((u) => u.type === 'allyhq'),
           run: (s) => { for (let t = 0; t < s - 1e-9; t += DT) step(w, DT); } };
}
const near = (a, b, tol, what) => assert.ok(Math.abs(a - b) <= tol, `${what}: ${a} is not ${b} ± ${tol}`);
const area = (g, u) => g.w.supplyAreas.find((a) => a.sourceId === u.id);
// Everything of the player's but the Commander and one unit leaves the map's middle.
function alone(g, type, x, y) {
  g.w.units = g.w.units.filter((u) => u === g.cmd || u.team !== 'player');
  g.w.sites.find((s) => s.id === 'anvil').owner = null;
  Object.assign(g.cmd, { x: 3000, y: 4300 });
  return spawnUnit(g.w, type, 'player', x, y);
}

const tests = {
  'the Commander and the HQ carry a supply area; a deployed HQ\'s is twice as wide'() {
    const g = game();
    const r = g.w.cfg.supply.radius;
    assert.equal(area(g, g.cmd).r, r);
    assert.equal(area(g, g.hq).r, r);
    g.hq.mode = 'base';
    g.run(DT);
    assert.equal(area(g, g.hq).r, r * g.w.cfg.supply.deployedFactor);
  },

  'inside one a unit refuels from the stock; outside it spends only moving and firing'() {
    const g = game();
    const u = alone(g, 'peewee', 3000, 4100);      // 200 from the Commander
    u.fuel = 50;
    g.me.energy = 1000;
    g.run(1);
    const got = g.w.cfg.supply.recharge;
    near(u.fuel, 50 + got, 0.01, 'fuel');
    near(g.me.energy, 1000 + g.w.cfg.hq.energyIncome - got, 0.5, 'energy');   // the HQ's +100, less the fuel
    u.y = 3800;                                      // 500 away
    const f = u.fuel;
    g.run(1);
    assert.equal(u.fuel, f, 'standing costs nothing');
    orderMove(g.w, [u.id], 3300, 3800);
    g.run(1);
    near(u.fuel, f - u.def.fuel.move, 0.05, 'a second of walking');
    const foe = spawnUnit(g.w, 'ak', 'wild', u.x + 60, u.y);
    foe.def = { ...foe.def, weapon: null, speed: 0 };
    orderAttack(g.w, [u.id], foe.id);
    const f2 = u.fuel;
    g.run(u.def.weapon.reload + 0.5);
    assert.ok(u.fuel <= f2 - u.def.weapon.fuelPerShot + 1e-9, 'a shot costs energy');
  },

  'a unit with no energy shuts down until a supply area reaches it'() {
    const g = game();
    const u = alone(g, 'peewee', 3000, 3800);       // 500 from the Commander: outside its area
    const foe = spawnUnit(g.w, 'ak', 'wild', 3060, 3800);
    foe.def = { ...foe.def, weapon: null, speed: 0 };
    u.fuel = 0;
    g.me.energy = 1000;
    orderAttack(g.w, [u.id], foe.id);
    g.run(3);
    assert.equal(foe.hp, foe.def.hp, 'it does not fire');
    orderMove(g.w, [u.id], 3300, 3800);
    g.run(3);
    assert.deepEqual([u.x, u.y], [3000, 3800], 'it does not move');
    Object.assign(g.cmd, { x: 3000, y: 3900 });     // the Commander's area now covers it
    g.run(3);
    assert.ok(u.fuel > 0 && u.x > 3000, 'refuelled, it takes its order up again');
  },

  'a unit outside command range shuts down until the range reaches it again'() {
    const g = game();
    const far = g.w.cfg.command.range + 300;
    const u = alone(g, 'peewee', 3000, 4300 - far);
    const foe = spawnUnit(g.w, 'ak', 'wild', 3060, 4300 - far);
    foe.def = { ...foe.def, weapon: null, speed: 0 };
    orderAttack(g.w, [u.id], foe.id);
    g.run(3);
    assert.equal(u.linked, false);
    assert.equal(foe.hp, foe.def.hp, 'it does not fire');
    orderMove(g.w, [u.id], 3300, 4300 - far);
    g.run(3);
    assert.deepEqual([u.x, u.y], [3000, 4300 - far], 'it does not move');
    assert.equal(u.fuel, u.def.fuel.cap, 'and spends nothing');
    g.cmd.y -= 400;                                  // the range covers it; no supply area does
    g.run(3);
    assert.ok(u.linked && u.x > 3000, 'it takes its order up again');
  },

  'command range is wider than any supply area'() {
    const c = config;
    assert.ok(c.command.range > c.supply.radius * c.supply.deployedFactor);
  },

  'a store with no energy feeds nobody'() {
    const g = game();
    const u = alone(g, 'peewee', 3000, 4100);
    g.w.units = g.w.units.filter((x) => x !== g.hq);   // no HQ: no income
    g.w.byId.delete(g.hq.id);
    g.me.energy = 0;
    u.fuel = 50;
    g.run(1);
    assert.equal(u.fuel, 50);
    assert.equal(u.supply, null);
  },

  'it repairs, for metal'() {
    const g = game();
    const u = alone(g, 'peewee', 3000, 4100);
    u.hp = 100;
    g.me.metal = 500;
    g.run(1);
    const c = g.w.cfg.supply, got = c.repair * u.def.hp;
    near(u.hp, 100 + got, 0.01, 'armour');
    near(g.me.metal, 500 - got * c.repairMetal, 0.01, 'metal');
  },

  'an ally feeds your units only once it shares with you'() {
    const g = game();
    const u = alone(g, 'peewee', g.allyHq.x + 300, g.allyHq.y);   // inside its deployed area only
    u.fuel = 50;
    g.run(1);
    assert.equal(u.fuel, 50);
    orderShare(g.w, 'ally', 'player', true);
    const e = g.ally.energy;
    g.run(1);
    assert.ok(u.fuel > 50);
    assert.equal(u.supply, 'ally');
    assert.ok(g.ally.energy < e + 100);
  },

  'where areas touch, a store that shares gives until both are equally full'() {
    const g = game();
    alone(g, 'peewee', 3000, 4100);
    Object.assign(g.cmd, { x: g.allyHq.x + 600, y: g.allyHq.y });      // 230 + 460 > 600
    g.run(DT);
    g.ally.metal = 1000; g.me.metal = 0;
    g.run(DT);
    assert.equal(g.me.metal < 1, true);                  // nobody shares yet
    orderShare(g.w, 'ally', 'player', true);
    g.run(DT);
    near(g.me.metal / g.me.storage.metal, g.ally.metal / g.ally.storage.metal, 1e-6, 'equally full');
    assert.ok(g.me.metal > 300);
    // one way only: the player, fuller now, gives nothing back
    g.ally.metal = 0;
    const m = g.me.metal;
    g.run(DT);
    assert.ok(g.me.metal >= m - 1e-9);
    orderShare(g.w, 'player', 'ally', true);
    g.run(DT);
    assert.ok(g.ally.metal > 100);
  },

  'only allies can share'() {
    const g = game();
    orderShare(g.w, 'player', 'wild', true);
    assert.equal(g.w.share['player>wild'], undefined);
  },
};

let failed = 0;
for (const [name, fn] of Object.entries(tests)) {
  try { fn(); console.log(`ok    ${name}`); } catch (e) { failed++; console.log(`FAIL  ${name}\n      ${e.message.split('\n').join('\n      ')}`); }
}
console.log(`${Object.keys(tests).length - failed} passed, ${failed} failed`);
process.exit(failed ? 1 : 0);
