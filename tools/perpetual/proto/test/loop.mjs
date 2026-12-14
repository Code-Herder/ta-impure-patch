// Checks the base loop's rules against the simulation, with no page:
//   node test/loop.mjs [text]        only the checks whose name contains the text
// A wild base living on its store, a held field running itself, the dark site, the master AI's
// raids and its mobile HQ, a neighbour's retake, supply lines, the camp, the army AI, wrecks and
// reclaim, and the war with no defeat.

import assert from 'node:assert/strict';
import { config } from '../src/config.js';
import { unitTypes } from '../src/data/units.js';
import { scenario } from '../src/data/scenario.js';
import { alive, createWorld, dist, spawnUnit } from '../src/sim/world.js';
import { claimField } from '../src/sim/field.js';
import { noteStructure } from '../src/sim/layout.js';
import { siteUnits } from '../src/sim/site.js';
import { orderAreaReclaim, orderAreaRepair, orderArmyAi, orderBuild, orderCampPlan, orderGuard, orderLink, orderPatrol,
         orderPriority, orderQueue, orderReclaim, orderRegimentLoop, orderToggleMode, orderUpgradeLink } from '../src/sim/orders.js';
import { damage } from '../src/sim/systems/combat.js';
import { step } from '../src/sim/sim.js';

const DT = 1 / config.sim.hz;

// A world with no gangs and no garrisons unless `packs` says, the master AI off unless `master`,
// its first tick run. `cfg` is merged over config.js section by section.
function game({ cfg = {}, packs = [], master = false, sites = scenario.sites } = {}) {
  const c = structuredClone(config);
  c.master.enabled = master;
  for (const [k, v] of Object.entries(cfg)) Object.assign(c[k], v);
  const w = createWorld(c, unitTypes, { ...scenario, sites, packs });
  step(w, DT);
  const g = { w, cmd: alive(w, w.commanderId), hq: alive(w, w.hqId), me: w.teams.player,
              field: (id) => w.fieldById[id], city: w.siteById.anvil,
              run: (s) => { for (let t = 0; t < s - 1e-9; t += DT) step(w, DT); } };
  return g;
}
const until = (g, test, limit) => {
  const t0 = g.w.time;
  while (!test()) { g.run(DT); if (g.w.time - t0 > limit) return null; }
  return g.w.time - t0;
};
// The Commander and the HQ alone, away from the city, so that the stock touches no other store.
function apart(g, x = 1500, y = 1200) {
  g.w.units = g.w.units.filter((u) => u.team !== 'player' || u === g.cmd || u === g.hq);
  Object.assign(g.cmd, { x, y });
  Object.assign(g.hq, { x, y: y + 110 });
  g.run(2 * DT);
}
const kill = (g, u) => { u.shut = false; u.hp = 0; u.alive = false; g.run(2 * DT); };
const near = (a, b, tol, what) => assert.ok(Math.abs(a - b) <= tol, `${what}: ${a} is not ${b} ± ${tol}`);
const of = (g, f, type) => g.w.units.filter((u) => u.alive && u.areaId === f.id && u.type === type);
// Put a finished structure down as if it had been built.
function put(g, type, x, y, team = 'player', areaId = null) {
  const s = spawnUnit(g.w, type, team, x, y);
  s.areaId = areaId;
  noteStructure(g.w, s);
  return s;
}
// The field taken for the player's faction: its HQ gone, a Field HQ standing in its place.
function take(g, f, team = 'player') {
  const old = alive(g.w, f.hqId);
  if (old) kill(g, old);
  const hq = spawnUnit(g.w, 'fieldhq', team, f.x, f.y);
  Object.assign(hq, { mode: 'base' });
  claimField(g.w, f, hq);
  g.run(2 * DT);
  return hq;
}
// A unit of this type destroyed at a point: the wreck it leaves.
function wreck(g, type, x, y, team = 'wild') {
  damage(g.w, spawnUnit(g.w, type, team, x, y), 1e9, null);
  return g.w.wrecks.at(-1);
}
const regiment = (g, f) => g.w.packs[f.packId].members.map((id) => alive(g.w, id)).filter(Boolean);
const sitesWithout = (...ids) => scenario.sites.map((s) => (ids.includes(s.id) ? { ...s, base: undefined } : s));

const tests = {
  'a wild base lives on its extractors and solar: destroy them and its store earns nothing'() {
    const g = game({ cfg: { site: { ai: false } } }), f = g.field('ridgefield');
    g.run(1);
    const rich = f.base.mexes.reduce((s, i) => s + f.patches[i].richness, 0);
    near(f.stock.income.metal, config.field.mexIncome * rich, 1e-9, 'metal from its extractors');
    near(f.stock.income.energy, f.base.solar.length * config.field.solarEnergy, 1e-9, 'energy from its collectors');
    assert.equal(g.w.teams.wild.income.metal, 0);      // its HQ makes nothing
    for (const s of [...of(g, f, 'mex'), ...of(g, f, 'solar')]) kill(g, s);
    g.run(1);
    assert.equal(f.stock.income.metal, 0);
    assert.equal(f.stock.income.energy, 0);
  },

  'a tower pays its field for every shot, and is dark when the store is empty'() {
    const g = game({ cfg: { site: { ai: false }, fog: { enabled: false } } }), f = g.field('ridgefield');
    for (const s of of(g, f, 'solar')) kill(g, s);
    const t = of(g, f, 'llt')[0];
    const bait = spawnUnit(g.w, 'stumpy', 'player', t.x - 200, t.y);
    bait.def = { ...bait.def, hp: 1e7 }; bait.hp = 1e7;
    f.stock.energy = 100;
    const e0 = f.stock.energy;
    until(g, () => f.stock.energy < e0 - 1, 5);
    assert.ok(f.stock.energy < e0, 'a shot was paid for');
    until(g, () => g.w.units.some((u) => u.dark), 30);
    assert.ok(f.stock.energy < 75, `the store is drained: ${f.stock.energy}`);
    const hp = bait.hp;
    f.stock.energy = 0;
    g.run(3);
    assert.equal(bait.hp, hp);                         // nothing fires on an empty store
    assert.ok(t.dark);
  },

  'a base refills its garrison and its builders from its store, and only above the floor'() {
    const g = game(), f = g.field('ridgefield');
    f.stock.metal = 100;                                // under half of 500
    const n0 = g.w.units.length;
    for (const s of of(g, f, 'mex')) kill(g, s);        // no income
    g.run(20);
    assert.equal(siteUnits(g.w, f, 'builder').length, 0);
    assert.ok(f.bay.stalled);
    f.stock.metal = 500;
    assert.ok(until(g, () => siteUnits(g.w, f, 'builder').length === 2, 120) !== null, 'two builders');
    assert.ok(f.stock.metal < 500 - 200, `paid from the store: ${f.stock.metal}`);
    const more = () => { f.stock.metal = 500; f.stock.energy = 500; };
    assert.ok(until(g, () => { more(); return regiment(g, f).length === 6; }, 400) !== null, 'a garrison of six');
    g.run(30);
    assert.equal(regiment(g, f).length, 6);             // no more than it keeps
    assert.ok(g.w.units.length > n0);
  },

  'a base builders repair what is damaged and rebuild what is destroyed, where it stood'() {
    const g = game(), f = g.field('ridgefield');
    until(g, () => siteUnits(g.w, f, 'builder').length === 2, 200);
    const [a, b] = of(g, f, 'llt');
    a.hp = 200;
    const spot = { x: b.x, y: b.y };
    kill(g, b);
    assert.ok(until(g, () => a.hp >= a.def.hp * 0.97, 200) !== null, 'repaired');
    assert.ok(until(g, () => of(g, f, 'llt').some((t) => t.built >= 1 && dist(t, spot) < 2), 300) !== null, 'rebuilt');
    assert.equal(f.layout.filter((e) => e.id == null).length, 0);
  },

  'a base extends its perimeter from its plan while its store is nearly full'() {
    const g = game(), f = g.field('ridgefield');
    const before = of(g, f, 'llt').length;
    assert.ok(until(g, () => { f.stock.metal = 500; f.stock.energy = 500; return of(g, f, 'llt').filter((t) => t.built >= 1).length === before + f.base.extend.length; }, 500) !== null);
    g.run(60);
    assert.equal(of(g, f, 'llt').length, before + f.base.extend.length);   // the plan is its cap
  },

  'what stands in a field goes with it, and a field you hold raises builders and a regiment'() {
    const g = game(), f = g.field('ridgefield');
    const towers = of(g, f, 'llt').length;
    take(g, f);
    assert.equal(g.w.units.filter((u) => u.alive && u.areaId === f.id && u.team !== 'player').length, 0);
    assert.equal(of(g, f, 'llt').length, towers);
    const fill = () => { f.stock.metal = 500; f.stock.energy = 500; };
    assert.ok(until(g, () => { fill(); return siteUnits(g.w, f, 'builder').length === 2 && regiment(g, f).length === config.site.regiment; }, 600) !== null);
    for (const u of [...siteUnits(g.w, f, 'builder'), ...regiment(g, f)]) {
      assert.equal(u.team, 'player');
      assert.ok(u.siteId === f.id && u.linked);         // the field's, and command range does not hold it
    }
    // lose one: the bay replaces it
    kill(g, regiment(g, f)[0]);
    assert.ok(until(g, () => { fill(); return regiment(g, f).length === config.site.regiment; }, 200) !== null);
  },

  'a regiment guards its field, and walks the one loop a player gives it'() {
    const g = game(), f = g.field('ridgefield');
    take(g, f);
    until(g, () => { f.stock.metal = 500; f.stock.energy = 500; return regiment(g, f).length >= 3; }, 600);
    g.run(30);
    for (const u of regiment(g, f)) assert.ok(dist(u, f) < f.radius, 'at home');
    const loop = [{ x: f.x - 1100, y: f.y }, { x: f.x - 1100, y: f.y + 500 }];
    assert.ok(orderRegimentLoop(g.w, f.id, loop));
    assert.ok(until(g, () => regiment(g, f).some((u) => dist(u, loop[0]) < 200 || dist(u, loop[1]) < 200), 200) !== null);
    orderRegimentLoop(g.w, f.id, null);
    assert.ok(until(g, () => regiment(g, f).every((u) => dist(u, f) < f.radius), 300) !== null, 'home again');
  },

  'a beaten site shuts, cannot be destroyed, mends and relights'() {
    const g = game({ sites: sitesWithout('ridgefield') }), f = g.field('ridgefield');
    const hq = take(g, f);
    const m = put(g, 'mex', f.patches[0].x, f.patches[0].y, 'player', f.id);
    Object.assign(m, { patchId: f.patches[0].id, richness: 1 });
    put(g, 'solar', f.x + 200, f.y, 'player', f.id);
    g.run(1);
    assert.ok(f.stock.income.metal > 0);
    hq.hp = hq.def.hp * 0.19;
    g.run(1);
    assert.ok(f.shut && hq.shut);
    assert.equal(f.stock.income.metal, 0);              // its extractors stop
    assert.equal(f.stock.income.energy, 0);
    const foe = spawnUnit(g.w, 'storm', 'wild', f.x + 180, f.y + 180);
    foe.def = { ...foe.def, hp: 1e7 }; foe.hp = 1e7;
    g.run(20);
    assert.ok(hq.alive && hq.hp > hq.def.hp * 0.19, 'nothing hurts a shut HQ');
    assert.equal(f.faction, g.w.factionOf.player);
    assert.ok(until(g, () => !f.shut, 120) !== null, 'relit');
    near(hq.hp / hq.def.hp, config.site.relightAt, 0.02, 'armour at relight');
    g.run(1);
    assert.ok(f.stock.income.metal > 0);
  },

  'the master AI sends a gang and a base party at a held field so that both arrive together'() {
    const packs = scenario.packs.filter((p) => ['east pack', 'gate guard'].includes(p.name));
    const g = game({ packs, master: true, cfg: { master: { firstRaid: 5, raidFor: 20 }, site: { regiment: 0, builders: 0 } } });
    const f = g.field('ridgefield');
    take(g, f);
    for (const t of g.w.units.filter((u) => u.areaId === f.id && u.def.defence)) kill(g, t);
    assert.ok(until(g, () => g.w.master.ops.length === 1, 20) !== null, 'a raid is launched');
    const op = g.w.master.ops[0];
    assert.equal(op.packs.length, 2);
    const arrive = op.packs.map(() => null);
    until(g, () => {
      op.packs.forEach((p, i) => {
        const us = g.w.packs[p.id].members.map((id) => alive(g.w, id)).filter(Boolean);
        if (arrive[i] === null && us.some((u) => dist(u, f) < f.radius + 250)) arrive[i] = g.w.time;
      });
      return arrive.every((t) => t !== null);
    }, 300);
    assert.ok(arrive.every((t) => t !== null), `both arrive: ${arrive}`);
    assert.ok(Math.abs(arrive[0] - arrive[1]) < 25, `together: ${arrive.map(Math.round)}`);
    const party = g.w.packs[op.packs[1].id];
    assert.ok(until(g, () => g.w.master.ops.length === 0, 400) !== null, 'the raid ends');
    assert.equal(party.members.length, 0);              // the party is back in its garrison
    const gate = g.field('blackgate');
    assert.ok(until(g, () => regiment(g, gate).every((u) => dist(u, gate) < gate.radius + 300), 400) !== null, 'and home');
  },

  'a captured field is counter-attacked after the delay'() {
    const packs = scenario.packs.filter((p) => ['gate guard'].includes(p.name));
    const g = game({ packs, master: true, cfg: { master: { firstRaid: 9999, counterDelay: 30 } } });
    const f = g.field('ridgefield');
    g.run(2);
    take(g, f);
    g.run(25);
    assert.equal(g.w.master.ops.length, 0);
    assert.ok(until(g, () => g.w.master.ops.length === 1, 10) !== null);
    assert.equal(g.w.master.ops[0].target.fieldId, 'ridgefield');
    assert.equal(g.w.master.ops[0].word, 'Counter-attack');
  },

  'only the enemy mobile HQ takes a shut site: it breaches it, then raises its own HQ there'() {
    const packs = scenario.packs.filter((p) => ['gate guard'].includes(p.name));
    // with no repairs from supply: a Field HQ mended at 1 % a second outlasts this small raid
    const g = game({ packs, master: true, cfg: { master: { firstRaid: 1, raidFor: 600 }, site: { regiment: 0, builders: 0 },
                                                 supply: { repair: 0 } } });
    const f = g.field('ridgefield');
    const hq = take(g, f);
    for (const t of g.w.units.filter((u) => u.areaId === f.id && u.def.defence)) kill(g, t);
    // the raid has little left to do
    hq.hp = hq.def.hp * 0.22;
    const mobile = alive(g.w, g.w.master.hqId);
    assert.equal(mobile.type, 'wildhq');
    assert.ok(until(g, () => f.shut, 400) !== null, 'the raid shuts the site');
    assert.ok(hq.alive);
    assert.ok(until(g, () => f.faction === null, 300) !== null, 'the mobile HQ breaches it');
    assert.ok(dist(mobile, f) < 500);
    assert.ok(until(g, () => f.faction === g.w.factionOf.wild, 200) !== null, 'and raises its own HQ');
    assert.equal(alive(g.w, f.hqId).type, 'enemyhq');
    assert.ok(g.w.setbacks >= 1);
    const home = g.field('blackgate');
    assert.ok(until(g, () => mobile.mode === 'transport' && dist(mobile, home) < 500, 300) !== null, 'then goes home');
  },

  'a neighbour retakes a fallen field: its regiment clears it and a builder raises the Field HQ'() {
    const g = game({ sites: sitesWithout('ridgefield', 'blackgate'), cfg: { site: { reliefMuster: 6, reliefHold: 2 } } });
    const a = g.field('ridgefield'), b = g.field('blackgate');
    take(g, a);
    const lostHq = take(g, b);
    const tower = put(g, 'tower', b.x + 200, b.y + 100, 'player', b.id);
    const spot = { x: tower.x, y: tower.y };
    until(g, () => { a.stock.metal = 500; a.stock.energy = 500; return regiment(g, a).length >= 5; }, 600);
    // the enemy takes Black Gate: its HQ and everything of the field's is destroyed, an enemy HQ stands there
    for (const u of g.w.units.filter((u) => u.siteId === b.id || u.areaId === b.id)) kill(g, u);
    kill(g, lostHq);
    const foe = spawnUnit(g.w, 'enemyhq', 'wild', b.x, b.y);
    Object.assign(foe, { mode: 'base', hp: 900 });
    claimField(g.w, b, foe);
    // the field it took has nothing left in its store: its HQ cannot mend
    const fill = () => { a.stock.metal = 500; a.stock.energy = 500; const ours = b.faction === g.w.factionOf.player;
                         b.stock.metal = ours ? 500 : 0; if (ours) b.stock.energy = 500; };
    assert.ok(until(g, () => { fill(); return a.relief?.phase === 'march'; }, 600) !== null, 'it musters, then marches');
    assert.ok(regiment(g, a).length >= 6, 'at the larger size');
    assert.ok(until(g, () => { fill(); return b.faction === null; }, 600) !== null, 'the regiment destroys the enemy HQ');
    assert.ok(until(g, () => { fill(); return b.faction === g.w.factionOf.player; }, 900) !== null, 'a builder raises the Field HQ');
    assert.ok(until(g, () => a.relief === null, 5) !== null, 'the relief is over');
    assert.ok(until(g, () => { fill(); return of(g, b, 'tower').some((t) => t.built >= 1 && dist(t, spot) < 2); }, 900) !== null,
              'and the layout comes back');
  },

  'two posts linked by hand carry a field store to the city, up to the cap of the link'() {
    const g = game({ sites: sitesWithout('ridgefield'), cfg: { site: { ai: false }, line: { maxLink: 4000 } } });
    const f = g.field('ridgefield');
    take(g, f);
    apart(g);
    const p1 = put(g, 'post', g.city.x + 100, g.city.y), p2 = put(g, 'post', f.x - 500, f.y);
    g.run(1);
    f.stock.metal = 500; g.city.stock.metal = 0; f.stock.energy = 500; g.city.stock.energy = 0;
    g.run(1);
    near(g.city.stock.metal, 0.5, 0.6, 'nothing passes without a link');
    const l = orderLink(g.w, p1.id, p2.id);
    assert.ok(l);
    g.run(10);
    near(l.flow.metal, config.line.capMetal, 0.01, 'metal a second');
    near(g.city.stock.metal, 10 * (config.line.capMetal + 0.5), 4, 'in the city after 10 s');
    assert.ok(l.full);
    assert.ok(orderUpgradeLink(g.w, l.id));
    g.run(1);
    near(l.flow.metal, config.line.capMetal * config.line.mk2, 0.01, 'Mk 2');
    f.stock.metal = 500;
    until(g, () => l.flow.metal === 0, 200);
    near(f.stock.metal, 500 * config.line.fieldKeep, 2, 'the field keeps its share');
  },

  'a link reaches only so far, and joins posts'() {
    const g = game({ cfg: { site: { ai: false } } });
    const p1 = put(g, 'post', 1500, 2500), p2 = put(g, 'post', 1500 + config.line.maxLink + 50, 2500);
    assert.equal(orderLink(g.w, p1.id, p2.id), null);
    assert.equal(orderLink(g.w, p1.id, g.cmd.id), null);
    const p3 = put(g, 'post', 1500 + config.line.maxLink - 50, 2500);
    assert.ok(orderLink(g.w, p1.id, p3.id));
    assert.equal(orderLink(g.w, p3.id, p1.id), null);    // once
  },

  'the store with the higher priority is served first'() {
    const g = game({ sites: sitesWithout('ridgefield'), cfg: { site: { ai: false }, line: { maxLink: 4000 } } });
    const f = g.field('ridgefield');
    take(g, f);
    // the Commander stands apart with a post in its own supply area: a second store to feed
    Object.assign(g.cmd, { x: 2000, y: 4000 });
    g.w.units = g.w.units.filter((u) => u.team !== 'player' || u === g.cmd || u.def.isHq);
    Object.assign(g.hq, { x: 2000, y: 4100 });
    const posts = [put(g, 'post', g.city.x + 100, g.city.y), put(g, 'post', 2000, 3900), put(g, 'post', f.x - 500, f.y)];
    g.run(1);
    orderLink(g.w, posts[0].id, posts[1].id);
    orderLink(g.w, posts[1].id, posts[2].id);
    const reset = () => { f.stock.metal = 500; g.city.stock.metal = 0; g.me.metal = 0; };
    reset(); g.run(5);
    assert.ok(g.me.metal > 5 * config.line.capMetal - 2, `your stock first: ${g.me.metal}`);
    near(g.city.stock.metal, 2.5, 3, 'the city waits');
    orderPriority(g.w, g.city.stock.id, 1);
    orderPriority(g.w, g.me.id, 2);
    reset(); g.run(5);
    assert.ok(g.city.stock.metal > 5 * config.line.capMetal - 2, `the city first: ${g.city.stock.metal}`);
  },

  'a destroyed post cuts its link; a builder on area repair rebuilds it and the line carries again'() {
    const g = game({ sites: sitesWithout('ridgefield'), cfg: { site: { ai: false }, line: { maxLink: 4000 }, command: { range: 9000 } } });
    const f = g.field('ridgefield');
    take(g, f);
    apart(g);
    const p1 = put(g, 'post', g.city.x + 100, g.city.y), p2 = put(g, 'post', 2700, 3000);
    const p3 = put(g, 'post', f.x - 500, f.y);
    g.run(1);
    const l1 = orderLink(g.w, p1.id, p2.id), l2 = orderLink(g.w, p2.id, p3.id);
    const b = spawnUnit(g.w, 'builder', 'player', 2650, 3050);
    assert.equal(orderAreaRepair(g.w, [b.id], 2700, 3000, 200), 1);
    f.stock.metal = 500; g.city.stock.metal = 0;
    g.run(2);
    assert.ok(l1.whole && l1.flow.metal > 0);
    kill(g, p2);
    g.run(1);
    assert.ok(!l1.whole && !l2.whole && l1.flow.metal === 0, 'cut');
    assert.ok(until(g, () => l1.whole && l2.whole, 120) !== null, 'rebuilt where it stood');
    f.stock.metal = 500; g.city.stock.metal = 0;
    g.run(2);
    assert.ok(l1.flow.metal > 0, 'and it carries again');
    assert.equal(b.standing.kind, 'arearepair');
  },

  'a tower by a post draws on the line, and is dark when the line is cut off'() {
    const g = game({ sites: sitesWithout('ridgefield'), cfg: { site: { ai: false }, line: { maxLink: 4000 }, fog: { enabled: false } } });
    const p1 = put(g, 'post', g.city.x + 100, g.city.y), p2 = put(g, 'post', 2700, 3000);
    const t = put(g, 'tower', 2760, 3060);
    g.run(1);
    orderLink(g.w, p1.id, p2.id);
    const foe = spawnUnit(g.w, 'ak', 'wild', 2900, 3100);
    foe.def = { ...foe.def, hp: 1e7, weapon: null }; foe.hp = 1e7;
    const e0 = g.city.stock.energy;
    g.run(4);
    assert.ok(foe.hp < 1e7, 'it fires');
    assert.ok(g.city.stock.energy < e0 + 4 * 30 - 20, 'on the city store, through the line');
    kill(g, p1);
    const hp = foe.hp;
    g.run(4);
    assert.equal(foe.hp, hp);
    assert.ok(t.dark, 'dark with the line cut off from every store');
  },

  'a builder on patrol mends along its loop'() {
    const g = game({ cfg: { site: { ai: false }, command: { range: 9000 } } });
    const t = put(g, 'tower', 1900, 2500);
    t.hp = 100;
    const b = spawnUnit(g.w, 'builder', 'player', 1300, 2500);
    assert.equal(orderPatrol(g.w, [b.id], [{ x: 1300, y: 2500 }, { x: 1800, y: 2500 }]), 1);
    assert.ok(until(g, () => t.hp >= t.def.hp * 0.97, 200) !== null);
    assert.ok(until(g, () => dist(b, { x: 1300, y: 2500 }) < 40, 200) !== null, 'and goes on round its loop');
  },

  'a deployed HQ builds its camp from the plan, rebuilds what is lost, and reclaims it when it packs'() {
    const g = game({ cfg: { site: { ai: false }, hq: { packTime: 2 } } });
    apart(g, 1800, 1890);
    assert.equal(orderCampPlan(g.w, [{ type: 'tower', dx: 0, dy: 10 }]), 'too close to the HQ and its bays');
    assert.equal(orderCampPlan(g.w, [{ type: 'tower', dx: 200, dy: 0 }, { type: 'solar', dx: -200, dy: 0 }]), null);
    orderToggleMode(g.w, g.hq.id);
    const camp = () => g.w.units.filter((u) => u.alive && u.campOf === g.hq.id);
    const fill = () => { g.me.metal = 1500; g.me.energy = 1500; };
    assert.ok(until(g, () => { fill(); return camp().length === 2 && camp().every((s) => s.built >= 1); }, 200) !== null, 'built');
    assert.ok(dist(camp()[0], { x: 2000, y: 2000 }) < 2);
    kill(g, camp()[0]);
    assert.ok(until(g, () => { fill(); return camp().length === 2 && camp().every((s) => s.built >= 1); }, 200) !== null, 'rebuilt');
    g.me.metal = 0;
    orderToggleMode(g.w, g.hq.id);
    g.run(1);
    assert.equal(camp().length, 0);
    near(g.me.metal, (unitTypes.tower.cost.metal + unitTypes.solar.cost.metal) * config.camp.refund, 1, 'metal back');
  },

  'the army AI forms up, attacks, and sends a dry unit back to refill'() {
    const g = game({ sites: sitesWithout('ridgefield'), cfg: { site: { ai: false }, army: { muster: 4 }, command: { range: 9000 }, fog: { enabled: false } } });
    g.w.campPlan = [];
    Object.assign(g.hq, { x: 3000, y: 2500 });
    Object.assign(g.cmd, { x: 2950, y: 2650 });
    const army = g.w.units.filter((u) => u.team === 'player' && u.def.weapon && !u.def.isCommander && !u.def.isHq);
    army.forEach((u, i) => Object.assign(u, { x: 2800 + (i % 5) * 40, y: 2300 + Math.floor(i / 5) * 40 }));
    const foe = spawnUnit(g.w, 'llt', 'wild', 4100, 2500);
    foe.def = { ...foe.def, hp: 1e7, weapon: null }; foe.hp = 1e7;
    g.run(5);
    assert.ok(army.every((u) => u.order.kind === 'idle'), 'nothing while the HQ is packed');
    orderToggleMode(g.w, g.hq.id);
    assert.ok(until(g, () => g.w.army.state === 'attack', 90) !== null, 'formed up');
    assert.ok(until(g, () => foe.hp < 1e7, 90) !== null, 'and attacks');
    const u = army[0];
    u.fuel = 5;
    assert.ok(until(g, () => u.refit && dist(u, g.hq) < 200, 120) !== null, 'a dry unit goes back');
    assert.ok(until(g, () => !u.refit && u.fuel > 90, 120) !== null, 'and joins again when full');
    orderArmyAi(g.w, false);
    for (const x of army) x.order = { kind: 'idle' };
    g.run(5);
    assert.ok(army.every((x) => x.order.kind === 'idle'), 'yours again with the switch off');
  },

  'builders on guard beside the HQ speed its bays'() {
    const time = (n) => {
      const g = game({ cfg: { site: { ai: false }, command: { range: 9000 }, army: { ai: false } } });
      g.w.campPlan = [];
      orderToggleMode(g.w, g.hq.id);
      g.run(6);
      const bs = Array.from({ length: n }, (_, i) => spawnUnit(g.w, 'builder', 'player', g.hq.x - 120, g.hq.y + i * 30));
      assert.equal(orderGuard(g.w, bs.map((b) => b.id), g.hq.id), n);
      g.run(8);
      g.me.metal = 2000; g.me.energy = 2000;
      orderQueue(g.w, g.hq.id, 'stumpy', 1);
      const count = g.w.units.length;
      return until(g, () => { g.me.energy = 2000; return g.w.units.length > count; }, 120);
    };
    const alone = time(0), helped = time(2);
    near(alone, unitTypes.stumpy.buildTime / config.hq.bayPower, 0.2, 'alone');
    near(helped, unitTypes.stumpy.buildTime / (config.hq.bayPower + 2 * unitTypes.builder.build.power), 0.3, 'with two builders');
  },

  'what is destroyed leaves a wreck with a share of its metal; a Commander leaves none; a wreck rusts away'() {
    const g = game({ cfg: { site: { ai: false }, wreck: { lasts: 5 } } }), share = config.wreck.share;
    const thud = wreck(g, 'thud', 1500, 1500, 'player');
    near(thud.metal, unitTypes.thud.cost.metal * share, 1e-9, 'a unit');
    const frame = spawnUnit(g.w, 'tower', 'player', 1700, 1500);
    frame.built = 0.5;
    damage(g.w, frame, 1e9, null);
    near(g.w.wrecks.at(-1).metal, unitTypes.tower.cost.metal * share * 0.5, 1e-9, 'a frame: what was put into it');
    damage(g.w, g.cmd, 1e9, null);
    assert.equal(g.w.wrecks.length, 2, 'the Commander leaves none');
    g.run(4);
    assert.equal(g.w.wrecks.length, 2);
    g.run(1.5);
    assert.equal(g.w.wrecks.length, 0, 'rusted away');
  },

  'a builder ordered to reclaim brings the metal of a wreck to its stock, and waits while the stock is full'() {
    const g = game({ cfg: { site: { ai: false }, command: { range: 9000 } } });
    apart(g);
    const w = wreck(g, 'thud', 2100, 1200), full = w.metal;
    const b = spawnUnit(g.w, 'builder', 'player', 1800, 1200);
    g.run(2 * DT);
    g.me.metal = g.me.storage.metal;
    assert.equal(orderReclaim(g.w, [b.id], w.id), 1);
    g.run(12);
    assert.equal(w.metal, full, 'a full stock takes nothing');
    assert.equal(b.buildBlocked, 'the store is full');
    g.me.metal = 100;
    assert.ok(until(g, () => b.reclaiming === w.id, 5) !== null);
    const m0 = w.metal;
    g.run(1);
    near(m0 - w.metal, b.def.build.power * config.wreck.rate, 0.5, 'metal a second');
    assert.ok(until(g, () => !g.w.wreckById.has(w.id), 30) !== null, 'the wreck is gone');
    near(g.me.metal, 100 + full, 0.01, 'all of it reached the stock');
    near(g.me.reclaimed, full, 0.01, 'and is counted');
    assert.equal(b.order.kind, 'idle');
  },

  'an area reclaim empties the circle, nearest first, and leaves what lies outside it'() {
    const g = game({ cfg: { site: { ai: false } } });
    apart(g);
    g.me.metal = 0;
    const inside = [wreck(g, 'ak', 1900, 1200), wreck(g, 'storm', 1650, 1200), wreck(g, 'ak', 1750, 1300)];
    const outside = wreck(g, 'ak', 2600, 1200);
    const gone = [];
    assert.equal(orderAreaReclaim(g.w, [g.cmd.id], 1750, 1200, 260), 1);
    assert.ok(until(g, () => {
      for (const w of inside) if (!g.w.wreckById.has(w.id) && !gone.includes(w)) gone.push(w);
      return g.cmd.order.kind === 'idle';
    }, 120) !== null);
    assert.deepEqual(gone, [inside[1], inside[2], inside[0]], 'nearest first');
    assert.ok(g.w.wreckById.has(outside.id));
    near(g.me.reclaimed, inside.reduce((s, w) => s + w.full, 0), 0.01, 'the metal of the three');
    assert.equal(orderAreaReclaim(g.w, [g.cmd.id], 1750, 1200, 260), 0, 'an empty circle is no order');
  },

  'a field builder reclaims the wrecks in its field into the field store, while the store has room'() {
    const g = game({ cfg: { site: { ai: false } } }), f = g.field('ridgefield');
    take(g, f);
    const b = spawnUnit(g.w, 'builder', 'player', f.x + 150, f.y + 110);
    Object.assign(b, { siteId: f.id, job: 'builder', standing: { kind: 'site', fieldId: f.id } });
    const w = wreck(g, 'storm', f.x + 300, f.y), far = wreck(g, 'storm', f.x + f.radius + 300, f.y);
    f.stock.metal = f.stock.storage.metal;
    g.run(6);
    assert.equal(w.metal, w.full, 'a full store: the builder leaves it');
    assert.ok(until(g, () => { f.stock.metal = 100; return !g.w.wreckById.has(w.id); }, 60) !== null);
    near(f.stock.reclaimed, w.full, 0.01, 'into the field store');
    assert.equal(g.me.reclaimed, 0);
    g.run(20);
    assert.ok(g.w.wreckById.has(far.id), 'outside the field is not its work');
  },

  'a wild base reclaims what dies in its field: an attack that fails feeds the base'() {
    const g = game(), f = g.field('ridgefield');
    until(g, () => siteUnits(g.w, f, 'builder').length === 2, 200);
    const w = wreck(g, 'stumpy', f.x - 260, f.y + 120, 'player');
    assert.ok(until(g, () => { f.stock.metal = Math.min(f.stock.metal, 200); return !g.w.wreckById.has(w.id); }, 120) !== null);
    near(f.stock.reclaimed, w.full, 0.01, 'into the base store');
  },

  'a structure built where a wreck lies clears it, and the metal goes to the builder stock'() {
    const g = game({ cfg: { site: { ai: false } } });
    apart(g);
    g.me.metal = 300;
    const w = wreck(g, 'storm', 1700, 1200);
    orderBuild(g.w, [g.cmd.id], 'tower', 1705, 1200);
    assert.ok(until(g, () => !g.w.wreckById.has(w.id), 30) !== null);
    near(g.me.reclaimed, w.full, 0.01, 'counted');
    assert.ok(g.w.units.some((u) => u.type === 'tower' && u.built < 1), 'as the frame is set');
  },

  'nobody is beaten: the last field taken ends the war'() {
    const g = game({ cfg: { site: { ai: false } } });
    kill(g, g.cmd);
    assert.equal(g.w.outcome, null);
    g.run(config.war.respawn + 1);
    assert.ok(alive(g.w, g.w.commanderId));
    for (const o of g.w.objectives) o.complete = o.id !== 'crucible';
    take(g, g.field('crucible'));
    g.run(1);
    assert.equal(g.w.outcome, 'won');
  },
};

const only = process.argv[2];
let failed = 0, ran = 0;
for (const [name, test] of Object.entries(tests)) {
  if (only && !name.includes(only)) continue;
  ran++;
  const t0 = Date.now();
  try { test(); console.log(`ok    ${name}  (${((Date.now() - t0) / 1000).toFixed(1)} s)`); }
  catch (e) { failed++; console.log(`FAIL  ${name}\n      ${e.message.split('\n').slice(0, 6).join('\n      ')}`); }
}
console.log(`${ran - failed} passed, ${failed} failed`);
process.exitCode = failed ? 1 : 0;
