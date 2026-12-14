// The stores of metal and energy: each side's stock, and each point of interest's own. What
// each can hold, what it earns, what it has spent. Extractors are worked out in sim/field.js;
// what moves between stores, and what feeds units, in sim/supply.js.

import { accountOf, friendly } from '../world.js';
import { fieldEconomy } from '../field.js';

export function economySystem(world, dt) {
  const cfg = world.cfg;
  const accounts = Object.values(world.accounts);
  for (const a of accounts) {
    a.income = { metal: 0, energy: 0 };
    a.storage = { metal: 0, energy: 0 };
  }
  for (const f of world.fields) f.stock.storage = { metal: cfg.supply.areaStorage, energy: cfg.supply.areaStorage };
  for (const s of world.sites) if (s.kind === 'city') s.stock.storage = { metal: cfg.war.cityStorage, energy: cfg.war.cityStorage };

  for (const u of world.byId.values()) {     // byId also holds the units aboard an HQ
    if (!u.alive || u.built < 1) continue;
    const t = world.teams[u.team];
    if (u.def.storage) {
      t.storage.metal += u.def.storage.metal;
      t.storage.energy += u.def.storage.energy;
    }
    if (u.type === 'solar' && !(u.areaId && world.fieldById[u.areaId].shut)) accountOf(world, u).income.energy += cfg.field.solarEnergy;
    // A base's own HQ makes nothing: a wild base lives on its extractors and solar.
    if (u.def.isHq && !(u.def.fixed && !friendly(world, u.team, 'player'))) {
      t.income.energy += cfg.hq.energyIncome;
      if (u.mode === 'base') t.income.metal += cfg.hq.metalIncome;
      if (u.moving) {
        const used = Math.min(t.energy, cfg.hq.driveEnergy * dt);
        t.energy -= used;
        t.spent.energy += used;
      }
    }
  }
  for (const s of world.sites) {
    if (s.kind === 'city' && s.owner) { s.stock.income.metal += cfg.economy.cityIncome; s.stock.income.energy += cfg.economy.cityEnergy; }
  }

  for (const a of accounts) {
    for (const k of ['metal', 'energy']) a[k] = Math.min(a.storage[k], a[k] + a.income[k] * dt);
  }
  fieldEconomy(world, dt);

  for (const a of accounts) {
    for (const k of ['metal', 'energy']) {
      a.use[k] += (a.spent[k] / dt - a.use[k]) * Math.min(1, dt * 3);
      a.spent[k] = 0;
    }
  }
}
