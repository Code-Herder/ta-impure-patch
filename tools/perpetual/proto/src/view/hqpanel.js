// The mobile HQ's panel: its mode, its cargo and its two build bays. Shown while the HQ is
// selected. The panel is made once and its values updated in place.

import { alive } from '../sim/world.js';
import { cargoSlots } from '../sim/systems/hq.js';
import { orderArmyAi, orderQueue, orderRepeat, orderToggleMode } from '../sim/orders.js';
import { drawShape } from './sprites.js';

export function createHqPanel(root, state, sprites, types, actions) {
  const hqDef = types.hq;
  const bayHtml = Object.entries(hqDef.bays).map(([key, bay]) => `
    <div class="bay" data-bay="${key}">
      <div class="bayhead"><span>${bay.label} <button data-act="repeat" data-bay="${key}" title="Build the queue again and again">repeat</button></span><span class="baystate num"></span></div>
      <div class="bar wide"><i></i></div>
      <div class="icons">${bay.builds.map((t) => `
        <button data-type="${t}" title="${tip(types[t])}">
          <canvas width="80" height="80"></canvas><em class="num"></em>
          <small>${types[t].name}</small><small class="cost num">${types[t].cost.metal} / ${types[t].cost.energy}</small>
        </button>`).join('')}</div>
    </div>`).join('');
  root.innerHTML = `
    <div class="hqside">
      <h2>Mobile HQ</h2>
      <div class="hqmode"></div><div class="bar wide hqbar"><i></i></div>
      <div class="hqcargo num"></div>
      <div class="row"><button data-act="mode"></button></div>
      <div class="row"><button data-act="load">Load (L)</button><button data-act="unload">Unload (U)</button></div>
      <div class="row"><button data-act="camp">Camp plan (Y)</button><button data-act="armyai"></button></div>
      <div class="hqcamp"></div>
    </div>${bayHtml}`;

  for (const b of root.querySelectorAll('button[data-type]')) {
    const def = types[b.dataset.type], c = b.querySelector('canvas'), g = c.getContext('2d');
    const img = sprites.get(def, 'player');
    g.translate(40, 40);
    if (img) g.drawImage(img, -38, -38, 76, 76);
    else { g.scale(64 / def.size, 64 / def.size); drawShape(g, def, 'player'); }
  }

  root.addEventListener('contextmenu', (e) => e.preventDefault());
  root.addEventListener('pointerdown', (e) => {
    e.preventDefault();
    const b = e.target.closest('button');
    const hq = alive(state.world, state.world.hqId);
    if (!b || !hq) return;
    if (b.dataset.type) orderQueue(state.world, hq.id, b.dataset.type, (e.button === 2 ? -1 : 1) * (e.shiftKey ? 5 : 1));
    if (b.dataset.act === 'mode') orderToggleMode(state.world, hq.id);
    if (b.dataset.act === 'load' || b.dataset.act === 'unload') state.mode = b.dataset.act;
    if (b.dataset.act === 'repeat') orderRepeat(state.world, hq.id, b.dataset.bay, !hq.bays[b.dataset.bay].repeat);
    if (b.dataset.act === 'camp') actions.campPlan();
    if (b.dataset.act === 'armyai') orderArmyAi(state.world, !state.world.army.on);
    update();
  });

  const $ = (q) => root.querySelector(q);

  function update() {
    const world = state.world, hq = alive(world, world.hqId);
    const show = !!hq && state.selection.has(hq.id);
    root.classList.toggle('show', show);
    if (!show) return;
    const cfg = world.cfg.hq, changing = hq.mode === 'deploying' || hq.mode === 'packing';

    text($('.hqmode'), { transport: 'Transport mode', base: 'Base mode',
      deploying: `Deploying: ${Math.ceil(hq.modeLeft)} s`, packing: `Packing up: ${Math.ceil(hq.modeLeft)} s` }[hq.mode]);
    const total = hq.mode === 'deploying' ? cfg.deployTime : cfg.packTime;
    fill($('.hqbar'), changing ? 1 - hq.modeLeft / total : 0, '#f0b74a');
    text($('.hqcargo'), `Cargo ${cargoSlots(world, hq)} / ${cfg.capacity}`);
    const modeButton = $('button[data-act=mode]');
    text(modeButton, hq.mode === 'transport' || hq.mode === 'deploying'
      ? `Deploy as base: ${cfg.deployTime} s (D)` : `Pack up: ${cfg.packTime} s (D)`);
    modeButton.disabled = changing;
    $('button[data-act=unload]').disabled = !hq.cargo.length;
    const ai = $('button[data-act=armyai]');
    text(ai, `ImpAI army: ${world.army.on ? 'on' : 'off'}`);
    ai.classList.toggle('on', world.army.on);
    const up = hq.camp.filter((c) => { const s = alive(world, c.id); return s && s.built >= 1; }).length;
    text($('.hqcamp'), hq.mode === 'base' ? `Camp: ${up} of ${hq.camp.length} standing${
      world.army.on ? ` · army ${{ form: 'forming up', attack: 'attacking', back: 'pulling back' }[world.army.state] || world.army.state}` : ''}`
      : `Camp plan: ${world.campPlan.length} structures, raised when it deploys`);

    for (const el of root.querySelectorAll('.bay')) {
      const bay = hq.bays[el.dataset.bay], now = bay.queue[0];
      el.classList.toggle('off', hq.mode !== 'base');
      text(el.querySelector('.baystate'), hq.mode !== 'base' ? (now ? 'paused' : 'needs base mode')
        : !now ? 'idle' : bay.stalled ? 'short of stock' : `${types[now].name} ${Math.round(bay.progress * 100)} %`);
      fill(el.querySelector('.bar'), now ? bay.progress : 0, bay.stalled ? '#f0b74a' : '#7fdc8a');
      el.querySelector('button[data-act=repeat]').classList.toggle('on', !!bay.repeat);
      for (const b of el.querySelectorAll('button[data-type]')) {
        const n = bay.queue.filter((t) => t === b.dataset.type).length;
        text(b.querySelector('em'), n ? String(n) : '');
      }
    }
  }

  return { update };
}

const tip = (d) => `${d.name}: ${d.cost.metal} metal, ${d.cost.energy} energy. Click adds one, right-click takes one off, Shift five.`;
const text = (el, s) => { if (el.textContent !== s) el.textContent = s; };
const fill = (el, frac, colour) => {
  const i = el.firstElementChild;
  i.style.width = `${Math.max(0, Math.min(1, frac)) * 100}%`;
  i.style.background = colour;
};
