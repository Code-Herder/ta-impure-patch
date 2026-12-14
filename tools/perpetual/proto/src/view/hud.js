// The panels around the map: stock and clock, objectives, the metal fields, the war (set-backs,
// the army's AI, the stores a supply line serves), supply sharing, the log, the selection, the
// camp-plan screen, the Tuning panel and the end banner. Reads the world; the Tuning panel
// writes world.cfg, and the buttons give orders.

import { afield, alive, friendly, isPowered } from '../sim/world.js';
import { fieldState } from '../sim/field.js';
import { orderArmyAi, orderCampPlan, orderPriority, orderRegimentLoop, orderShare } from '../sim/orders.js';
import { shares } from '../sim/supply.js';
import { priorityOf } from '../sim/line.js';
import { siteUnits } from '../sim/site.js';
import { CAMP_TYPES, planProblem } from '../sim/systems/camp.js';
import { BUILD_MODES } from './input.js';
import { createHqPanel } from './hqpanel.js';

const $ = (id) => document.getElementById(id);
const get = (obj, path) => path.split('.').reduce((o, k) => o[k], obj);
const set = (obj, path, v) => {
  const keys = path.split('.'), last = keys.pop();
  keys.reduce((o, k) => o[k], obj)[last] = v;
};

// Switches the Tuning panel offers beside the sliders of config.js.
const switches = [
  { path: 'move.keepPace', label: 'Army keeps pace with its slowest' },
  { path: 'fuel.enabled', label: 'Fuel' },
  { path: 'supply.enemyGroundBlocksEnergy', label: 'No energy from supply on enemy ground' },
  { path: 'build.blockedWhileContested', label: 'No building with an enemy close by' },
  { path: 'combat.friendlyFire', label: 'Friendly fire' },
  { path: 'fog.enabled', label: 'Fog' },
  { path: 'hq.needsCommander', label: 'Command range holds the HQ too' },
  { path: 'hq.cargoDiesWithIt', label: 'Cargo dies with the HQ' },
  { path: 'site.ai', label: 'Fields run themselves (builders, regiment)' },
  { path: 'master.enabled', label: 'Enemy master AI (raids, mobile HQ)' },
];

export function createHud(state, defaults, tweakables, actions, sprites) {
  const hqPanel = createHqPanel($('hq'), state, sprites, state.world.types, actions);
  const camp = createCampScreen($('camp'), state);
  actions.campPlan = camp.toggle;
  actions.closeCamp = camp.close;
  buildTuning(state, defaults, tweakables, actions);
  $('tuning-toggle').addEventListener('click', () => {
    const closed = $('tuning').classList.toggle('closed');
    $('tuning-toggle').textContent = closed ? 'Tuning ▸' : 'Tuning ▾';
  });
  // Buttons act on the press: these panels redraw several times a second, and a click whose
  // button was replaced between press and release never arrives.
  $('selection').addEventListener('pointerdown', (e) => {
    const act = e.target.dataset.act;
    if (BUILD_MODES.includes(act) || ['link', 'repair', 'patrol', 'guard', 'reclaim'].includes(act)) actions.setMode(act);
    if (act === 'army') actions.selectAll();
  });
  $('fields').addEventListener('pointerdown', (e) => {
    const b = e.target.dataset;
    if (b.act === 'loop') actions.loopMode(b.field);
    if (b.act === 'unloop') orderRegimentLoop(state.world, b.field, null);
  });
  $('war').addEventListener('pointerdown', (e) => {
    const b = e.target.dataset;
    if (b.act === 'armyai') orderArmyAi(state.world, !state.world.army.on);
    if (b.act === 'camp') actions.campPlan();
    if (b.act === 'link') actions.setMode('link');
    if (b.act === 'prio') orderPriority(state.world, b.id, Number(b.n));
  });
  $('supply').addEventListener('pointerdown', (e) => {
    const b = e.target.dataset;
    if (b.act === 'share') orderShare(state.world, b.from, b.to, b.on === '1');
  });
  $('banner').addEventListener('pointerdown', (e) => {
    if (e.target.dataset.act === 'restart') actions.restart();
    if (e.target.dataset.act === 'continue') { state.bannerDismissed = true; }
  });

  let shownLog = -1, shownOutcome = null, shownSelection = null, shownFields = null, shownSupply = null, shownWar = null;

  function update() {
    const world = state.world;
    const team = world.teams.player;
    for (const k of ['metal', 'energy']) {
      const row = $(k), held = team.storage[k] || 1;
      row.querySelector('b').textContent = Math.floor(team[k]);
      row.querySelector('.of').textContent = `/ ${held}`;
      row.querySelector('.in').textContent = `+${team.income[k].toFixed(k === 'metal' ? 1 : 0)}`;
      row.querySelector('.out').textContent = `−${team.use[k].toFixed(k === 'metal' ? 1 : 0)}`;
      row.querySelector('i').style.width = `${Math.min(1, team[k] / held) * 100}%`;
    }
    const t = Math.floor(world.time);
    $('clock').textContent = `${Math.floor(t / 60)}:${String(t % 60).padStart(2, '0')}`;
    $('speed').textContent = state.paused ? 'paused' : `×${state.speed}`;

    const next = world.objectives.find((o) => !o.complete);
    $('objectives').innerHTML = world.objectives.map((o) =>
      `<li class="${o.complete ? 'done' : o === next ? 'next' : ''}">${o.text}</li>`).join('');

    const fields = world.fields.map((f) => fieldHtml(world, f)).join('');
    if (fields !== shownFields) { shownFields = fields; $('fields').innerHTML = fields; }
    const war = warHtml(world);
    if (war !== shownWar) { shownWar = war; $('war').innerHTML = war; }
    camp.update();
    const supply = supplyHtml(world);
    if (supply !== shownSupply) { shownSupply = supply; $('supply').innerHTML = supply; }

    const stamp = world.log.length ? world.log[world.log.length - 1].t + world.log.length : 0;
    if (stamp !== shownLog) {
      shownLog = stamp;
      $('log').innerHTML = world.log.slice(-5).map((l) => `<div class="${l.tone}">${l.text}</div>`).join('');
    }

    const sel = selectionHtml(state);
    if (sel !== shownSelection) { shownSelection = sel; $('selection').innerHTML = sel; }
    hqPanel.update();

    const mode = $('mode');
    mode.classList.toggle('show', !!state.mode);
    if (state.mode) {
      mode.textContent = {
        mex: 'Build an extractor: click a metal patch (Shift: keep placing)',
        solar: 'Build a solar collector: click open ground inside the field (Shift: keep placing)',
        fieldhq: 'Build a Field HQ: click a neutral field, it goes in the middle (500 metal, 2000 energy)',
        tower: 'Build a laser tower: in a field it fires on the field\'s energy, by a relay post on the line\'s (Shift: keep placing)',
        post: `Build relay posts: click a row of places, no more than ${world.cfg.line.maxLink} apart, then link them (K)`,
        link: 'Link: click a post, then the next one, and so on. Click a link to raise it to Mk 2; Shift-click removes it',
        repair: 'Area repair: drag a circle. The selected builders mend and rebuild what is inside it, until told otherwise',
        patrol: `Patrol: click the points of a loop${state.path?.length ? ` (${state.path.length})` : ''}, then Enter. The selected builders mend along it`,
        loop: `Regiment's patrol loop: click its points${state.path?.length ? ` (${state.path.length})` : ''}, then Enter`,
        reclaim: 'Reclaim: click a wreck, or drag a circle over several. The metal goes to your stock',
        load: 'Load: drag a circle over the units to take aboard, or click one',
        unload: 'Unload: drag a circle where the units should stand',
      }[state.mode] + ' (right-click cancels)';
    }

    const banner = $('banner');
    if (world.outcome !== shownOutcome) { shownOutcome = world.outcome; state.bannerDismissed = false; }
    const show = world.outcome && !state.bannerDismissed;
    banner.className = `panel ${show ? 'show ' + world.outcome : ''}`;
    if (show) {
      const won = world.scenario.won;
      banner.innerHTML = `<h1>${won.title}</h1><p>${won.text}</p>
        <p>Set back ${world.setbacks} time${world.setbacks === 1 ? '' : 's'} on the way.</p>
        <button data-act="continue">Keep playing</button> <button data-act="restart">Restart</button>`;
    }
  }

  return { update, syncTuning: () => syncTuning(state, defaults) };
}

function selectionHtml(state) {
  const world = state.world;
  const units = [...state.selection].map((id) => afield(world, id)).filter(Boolean);
  if (!units.length) {
    return `<h2>Selection</h2><div style="color:var(--quiet)">Nothing selected.</div>
            <button data-act="army">Select the army (A)</button>`;
  }
  const groups = new Map();
  for (const u of units) {
    if (!groups.has(u.type)) groups.set(u.type, []);
    groups.get(u.type).push(u);
  }
  const lowAt = world.cfg.fuel.lowWarning;
  const rows = [...groups.values()].map((us) => {
    const hp = us.reduce((s, u) => s + u.hp / u.def.hp, 0) / us.length;
    const fuelled = us.filter((u) => u.fuel !== null);
    const fuel = fuelled.length ? fuelled.reduce((s, u) => s + u.fuel / u.def.fuel.cap, 0) / fuelled.length : null;
    return `<tr><td>${us.length} × ${us[0].def.name}</td>
      <td class="r">${meter(hp, hp > 0.5 ? 'var(--good)' : 'var(--warn)')}</td>
      <td class="r">${fuel === null ? '<span style="color:var(--quiet)">reactor</span>'
        : meter(fuel, fuel > lowAt ? '#63d6e8' : 'var(--bad)')}</td></tr>`;
  }).join('');

  const notes = [];
  const count = (f) => units.filter(f).length;
  const held = count((u) => u.atLimit), out = count((u) => !u.linked && !u.def.isCommander && !u.def.isStructure);
  const dry = count((u) => !isPowered(u)), charging = count((u) => u.supply && u.fuel !== null && u.fuel < u.def.fuel.cap);
  if (held) notes.push(`${held} held at the edge of command range`);
  if (out) notes.push(`${out} shut down: out of command range`);
  if (dry) notes.push(`${dry} shut down: out of energy`);
  const starved = count((u) => u.enemyGround && u.fuel !== null);
  if (starved) notes.push(`${starved} on enemy ground: no energy from supply`);
  if (charging) notes.push(`<span style="color:var(--good)">${charging} refuelling in a supply area</span>`);
  const builder = units.find((u) => u.def.build);
  const worker = units.find((u) => u.def.build && !u.def.isCommander && !u.def.isHq);
  const standing = worker && worker.standing
    ? { arearepair: 'area repair', patrol: 'on patrol', guard: 'guarding the HQ' }[worker.standing.kind] : null;
  if (builder && builder.order.kind === 'build') {
    const name = world.types[builder.order.what].name, frame = alive(world, builder.building);
    if (builder.buildBlocked) notes.push(`${name} halted: ${builder.buildBlocked}`);
    else if (frame) notes.push(`<span style="color:var(--good)">${name}: ${Math.round(frame.built * 100)} %</span>`);
    else notes.push(`<span style="color:var(--quiet)">${name}: on the way</span>`);
  }
  if (builder && builder.order.kind === 'reclaim') {
    const k = world.wreckById.get(builder.order.wreckId);
    if (builder.buildBlocked) notes.push(`Reclaim halted: ${builder.buildBlocked}`);
    else if (k) notes.push(`<span style="color:var(--good)">Reclaiming: ${Math.ceil(k.metal)} metal left in the wreck</span>`);
  }
  return `<h2>Selection</h2><table><tr><td></td><td class="r" style="color:var(--quiet)">armour</td>
    <td class="r" style="color:var(--quiet)">fuel</td></tr>${rows}</table>
    <div class="note">${notes.map((n) => `<div>${n}</div>`).join('')}</div>
    ${builder ? `<button data-act="fieldhq">Field HQ (G)</button> <button data-act="mex">Extractor (B)</button>
      <button data-act="solar">Solar (N)</button> <button data-act="tower">Tower (T)</button>
      <button data-act="post">Relay post (P)</button> <button data-act="link">Link posts (K)</button>
      <button data-act="reclaim">Reclaim (E)</button>` : ''}
    ${worker ? `<div style="color:var(--quiet);margin-top:6px">Standing orders${standing ? `: <span style="color:var(--good)">${standing}</span>` : ''}</div>
      <button data-act="repair">Area repair (R)</button> <button data-act="patrol">Patrol (O)</button>
      <button data-act="guard">Guard the HQ (V)</button>` : ''}`;
}

// A field: its level and who holds it. Once the player's faction does: its extractors, its
// store, what its bay keeps, and whether a supply line carries what it makes.
function fieldHtml(world, f) {
  const s = fieldState(world, f);
  const quiet = (t) => `<span style="color:var(--quiet)">${t}</span>`;
  let body;
  if (f.faction === world.factionOf.player) {
    const power = s.power === null ? '' : s.power >= 1 ? '<span style="color:var(--good)">powered</span>'
      : `<span style="color:${s.power > 0 ? 'var(--warn)' : 'var(--bad)'}">${Math.round(s.power * 100)} % powered</span>`;
    const st = s.stock, of = (k) => `${Math.floor(st[k])}/${st.storage[k]}`;
    const pack = f.packId != null ? world.packs[f.packId] : null;
    const reg = pack ? pack.members.filter((id) => alive(world, id)).length : 0;
    const builders = siteUnits(world, f, 'builder').length;
    const line = world.line.components.find((c) => c.plugs.has(f.stock) && c.plugs.size >= 2);
    const reach = line ? '<span style="color:var(--good)">on a supply line</span>'
      : s.linked ? '<span style="color:var(--good)">touches your supply</span>'
      : '<span style="color:var(--warn)">no supply line: what it makes stays here</span>';
    const state = f.shut ? `<span style="color:var(--bad)">shut: mending, ${Math.round((s.hq.hp / s.hq.def.hp) * 100)} % armour (relights at ${Math.round(world.cfg.site.relightAt * 100)} %)</span>`
      : f.relief ? `<span style="color:var(--warn)">its regiment ${f.relief.phase === 'march' ? 'marches on' : 'musters for'} ${world.fieldById[f.relief.targetId].name}</span>`
      : f.bay?.stalled ? quiet('bay waits: store under its floor') : '';
    body = `<span style="color:var(--good)">yours</span> · ${s.mexes}/${s.patches} mined${power ? ` · ${power}` : ''}
      <br>${quiet(`store: metal ${of('metal')} · energy ${of('energy')}`)}
      <br>${quiet(`builders ${builders}/${world.cfg.site.builders} · regiment ${reg}/${world.cfg.site.regiment}`)}
      <button data-act="${pack?.patrol ? 'unloop' : 'loop'}" data-field="${f.id}" style="padding:0 6px">${pack?.patrol ? 'guard the field' : 'patrol loop'}</button>
      <br>${reach}${state ? `<br>${state}` : ''}`;
  } else if (f.faction) {
    const hq = s.hq;
    body = `<span style="color:var(--bad)">enemy base</span> · destroy its HQ${
      hq && hq.visible ? ` (armour ${Math.round((hq.hp / hq.def.hp) * 100)} %)` : ''}`;
  } else {
    const frame = world.units.find((u) => u.def.isHq && u.def.fixed && u.alive && u.built < 1 && Math.hypot(u.x - f.x, u.y - f.y) < 2);
    body = `<span style="color:var(--warn)">neutral</span> · ${frame
      ? `${frame.team === 'player' ? 'Field HQ' : frame.def.name} going up: ${Math.round(frame.built * 100)} %`
      : 'build a Field HQ in its middle (G): 500 metal, 2000 energy'}`;
  }
  return `<h2>${f.name} · level ${f.level}</h2><div>${body}</div>`;
}

// The war: how often the players were set back, what the enemy's master AI is doing, who runs
// the army, and the stores a supply line serves, the first in the list first.
function warHtml(world) {
  const m = world.master, lines = [];
  const op = m && m.ops && m.ops[0];
  const enemy = op ? `<span style="color:var(--warn)">${op.word}: ${op.target.name}</span>`
    : m && m.hq && m.hq.state !== 'home' ? `<span style="color:var(--bad)">enemy mobile HQ: ${
        { breach: 'breaching', claim: 'raising its HQ at', pack: 'leaving', return: 'going home from' }[m.hq.state] || m.hq.state} ${
        m.hq.fieldId ? world.fieldById[m.hq.fieldId].name : ''}</span>`
    : '<span style="color:var(--quiet)">enemy: quiet</span>';
  lines.push(`Set back <b>${world.setbacks}</b> time${world.setbacks === 1 ? '' : 's'} · ${enemy}`);
  const seen = world.wrecks.filter((k) => k.seen);
  lines.push(`<span style="color:var(--quiet)">Wrecks: ${seen.length} · ${Math.round(seen.reduce((s, k) => s + k.metal, 0))} metal on the ground · ${
    Math.round(world.teams.player.reclaimed)} reclaimed</span>`);
  lines.push(`<div class="row"><button data-act="armyai" class="${world.army.on ? 'on' : ''}">ImpAI runs the army: ${world.army.on ? 'on' : 'off'}</button>
    <button data-act="camp">Camp plan (Y)</button></div>`);
  const stores = Object.values(world.accounts).filter((a) => a === world.teams.player
    || (!a.side && world.siteById[a.siteId] && factionOfStore(world, a) === world.factionOf.player));
  stores.sort((a, b) => priorityOf(world, a) - priorityOf(world, b));
  const rows = stores.map((a) => {
    const p = priorityOf(world, a), name = a === world.teams.player ? 'Your stock (HQ, Commander)' : a.name;
    const on = world.line.components.some((c) => c.plugs.has(a) && c.plugs.size >= 2);
    return `<tr><td>${name}${on ? '' : ' <span style="color:var(--quiet)">· off line</span>'}</td><td class="r">${[1, 2, 3].map((n) =>
      `<button data-act="prio" data-id="${a.id}" data-n="${n}" class="${n === p ? 'on' : ''}" style="padding:0 5px">${n}</button>`).join('')}</td></tr>`;
  }).join('');
  const links = world.line.links, cut = links.filter((l) => !l.whole).length, full = links.filter((l) => l.whole && l.full).length;
  lines.push(`<div style="color:var(--quiet);margin-top:5px">Supply lines: ${links.length} link${links.length === 1 ? '' : 's'}${
    cut ? ` · <span style="color:var(--bad)">${cut} cut</span>` : ''}${full ? ` · <span style="color:var(--warn)">${full} full</span>` : ''}
    · served first to last <button data-act="link" style="padding:0 6px">link (K)</button></div>
    <table style="width:100%">${rows}</table>`);
  return `<h2>The war</h2>${lines.join('')}`;
}
const factionOfStore = (world, a) => { const s = world.siteById[a.siteId]; return s.kind === 'city' ? (s.owner ? world.factionOf[s.owner] : null) : s.faction; };

// The camp-plan screen: the mobile HQ in the middle, the ring it builds in, and the structures
// the plan holds. A press on empty ground adds one of the chosen type; a press on one removes it.
function createCampScreen(root, state) {
  const SIZE = 340;
  root.innerHTML = `<h2>Camp plan</h2>
    <div style="color:var(--quiet);margin-bottom:6px">What the mobile HQ raises round itself each time it deploys,
      and takes down when it packs. Click to place, click a structure to remove it.</div>
    <canvas width="${SIZE}" height="${SIZE}" style="width:${SIZE}px;height:${SIZE}px;cursor:crosshair;background:rgba(0,0,0,0.3);border-radius:4px"></canvas>
    <div class="row types"></div><div class="msg" style="min-height:18px;margin-top:5px"></div>
    <div class="row"><button data-act="apply">Use this plan</button><button data-act="clear">Clear</button><button data-act="close">Close</button></div>`;
  const canvas = root.querySelector('canvas'), g = canvas.getContext('2d');
  let plan = [], type = CAMP_TYPES[0];
  const scale = () => (SIZE / 2 - 14) / state.world.cfg.camp.reach;
  const typeRow = () => {
    const t = state.world.types;
    root.querySelector('.types').innerHTML = CAMP_TYPES.map((k) =>
      `<button data-type="${k}" class="${k === type ? 'on' : ''}">${t[k].name} · ${t[k].cost.metal} metal</button>`).join('');
  };
  const cost = () => plan.reduce((s, p) => s + state.world.types[p.type].cost.metal, 0);

  function paint() {
    const world = state.world, k = scale(), c = SIZE / 2, hq = world.types.hq;
    g.clearRect(0, 0, SIZE, SIZE);
    g.strokeStyle = 'rgba(160,190,170,0.5)'; g.setLineDash([4, 6]);
    g.beginPath(); g.arc(c, c, world.cfg.camp.reach * k, 0, Math.PI * 2); g.stroke(); g.setLineDash([]);
    g.fillStyle = 'rgba(255,107,94,0.10)';
    g.beginPath(); g.arc(c, c, (hq.radius + 60) * k, 0, Math.PI * 2); g.fill();
    g.fillStyle = '#4aa3ff'; g.fillRect(c - hq.radius * k * 0.8, c - hq.radius * k * 0.8, hq.radius * k * 1.6, hq.radius * k * 1.6);
    g.fillStyle = '#dfe8e1'; g.font = '11px system-ui, sans-serif'; g.textAlign = 'center'; g.fillText('HQ', c, c + 4);
    for (const p of plan) {
      const def = world.types[p.type], r = Math.max(6, def.radius * k * 1.3), x = c + p.dx * k, y = c + p.dy * k;
      g.fillStyle = p.type === 'solar' ? '#f2e65a' : '#7fdc8a';
      if (p.type === 'solar') g.fillRect(x - r, y - r, r * 2, r * 2);
      else { g.beginPath(); g.arc(x, y, r, 0, Math.PI * 2); g.fill(); }
      if (def.weapon) { g.strokeStyle = 'rgba(127,220,138,0.25)'; g.beginPath(); g.arc(x, y, def.weapon.range * k, 0, Math.PI * 2); g.stroke(); }
    }
    const problem = planProblem(world, plan), msg = root.querySelector('.msg');
    msg.style.color = problem ? 'var(--bad)' : 'var(--quiet)';
    msg.textContent = problem || `${plan.length} of ${world.cfg.camp.max} structures · ${cost()} metal each time it deploys, ${
      Math.round(world.cfg.camp.refund * 100)} % back when it packs`;
    root.querySelector('[data-act=apply]').disabled = !!problem;
  }

  canvas.addEventListener('pointerdown', (e) => {
    const r = canvas.getBoundingClientRect(), k = scale();
    const dx = (e.clientX - r.left - SIZE / 2) / k, dy = (e.clientY - r.top - SIZE / 2) / k;
    const hit = plan.findIndex((p) => Math.hypot(p.dx - dx, p.dy - dy) < state.world.types[p.type].radius + 14);
    if (hit >= 0) plan.splice(hit, 1); else plan.push({ type, dx: Math.round(dx), dy: Math.round(dy) });
    paint();
  });
  root.addEventListener('pointerdown', (e) => {
    const b = e.target.dataset;
    if (b.type) { type = b.type; typeRow(); }
    if (b.act === 'clear') { plan = []; paint(); }
    if (b.act === 'close') close();
    if (b.act === 'apply' && !orderCampPlan(state.world, plan)) {
      const hq = alive(state.world, state.world.hqId);
      root.querySelector('.msg').textContent = hq && hq.mode !== 'transport' ? 'Kept. It takes effect the next time the HQ deploys.' : 'Kept. The HQ builds it when it deploys.';
    }
  });

  function open() { plan = state.world.campPlan.map((p) => ({ ...p })); typeRow(); paint(); root.classList.add('show'); }
  function close() { root.classList.remove('show'); }
  let forWorld = state.world;
  return {
    toggle: () => (root.classList.contains('show') ? close() : open()), close,
    update: () => { if (forWorld !== state.world) { forWorld = state.world; close(); } },
  };
}

// Sharing with each allied side: offered while one of your supply areas touches theirs.
function supplyHtml(world) {
  const rows = [];
  for (const [side, t] of Object.entries(world.teams)) {
    if (side === 'player' || !friendly(world, 'player', side)) continue;
    const link = world.links.find((l) => [l.a.side, l.b.side].includes('player') && [l.a.side, l.b.side].includes(side));
    const mine = shares(world, 'player', side), theirs = shares(world, side, 'player');
    const button = (from, to, on, text) =>
      `<button data-act="share" data-from="${from}" data-to="${to}" data-on="${on ? 0 : 1}" class="${on ? 'on' : ''}">${text}: ${on ? 'on' : 'off'}</button>`;
    let body;
    if (link) {
      const gets = (k) => (link.a.side === 'player' ? -1 : 1) * link.flow[k];
      const flows = ['metal', 'energy'].map((k) => { const f = gets(k); return Math.abs(f) < 0.05 ? '' : `${k} ${f > 0 ? '+' : '−'}${Math.abs(f).toFixed(1)}/s`; }).filter(Boolean);
      body = `<span style="color:var(--good)">touches your supply</span>${flows.length ? ` · to you: ${flows.join(', ')}` : ''}
        <div class="row">${button('player', side, mine, 'You share')} ${button(side, 'player', theirs, 'They share')}</div>
        <div style="color:var(--quiet);font-size:12px">Theirs is their choice; set it here to try it.</div>`;
    } else {
      body = `<span style="color:var(--quiet)">not touching your supply · you share ${mine ? 'on' : 'off'}, they share ${theirs ? 'on' : 'off'}
        <br>Bring the Commander or the HQ to their area to choose.</span>`;
    }
    rows.push(`<h2>${t.name} · ally</h2><div>${body}</div>`);
  }
  return rows.join('');
}

const meter = (frac, colour) =>
  `<span class="bar"><i style="width:${Math.round(Math.max(0, Math.min(1, frac)) * 100)}%;background:${colour}"></i></span>`;

// ---- the Tuning panel ----------------------------------------------------------------------

function buildTuning(state, defaults, tweakables, actions) {
  const body = $('tuning-body');
  const sliders = tweakables.map((t) =>
    `<label data-path="${t.path}"><span>${t.label}</span><span class="num r"></span>
       <input type="range" min="${t.min}" max="${t.max}" step="${t.step}"></label>`).join('');
  const checks = switches.map((s) =>
    `<label class="check" data-path="${s.path}"><input type="checkbox"><span>${s.label}</span></label>`).join('');
  body.innerHTML = `${sliders}${checks}
    <div class="row"><button data-act="restart">Restart</button><button data-act="reset">Defaults</button>
    <button data-act="copy">Copy changes</button></div>
    <div class="row" style="color:var(--quiet);font-size:12px">Applied at once, kept across a restart.
    The files: src/config.js, src/data/.</div>`;

  body.addEventListener('input', (e) => {
    const label = e.target.closest('label');
    if (!label) return;
    const cfg = state.world.cfg;
    set(cfg, label.dataset.path, e.target.type === 'checkbox' ? e.target.checked : Number(e.target.value));
    syncTuning(state, defaults);
  });
  body.addEventListener('click', (e) => {
    const act = e.target.dataset.act;
    if (act === 'restart') actions.restart();
    if (act === 'reset') { actions.resetConfig(); syncTuning(state, defaults); }
    if (act === 'copy') {
      const text = JSON.stringify(changes(state, defaults, tweakables), null, 2);
      navigator.clipboard?.writeText(text);
      e.target.textContent = 'Copied';
      setTimeout(() => { e.target.textContent = 'Copy changes'; }, 1200);
    }
  });
  syncTuning(state, defaults);
}

function syncTuning(state, defaults) {
  const cfg = state.world.cfg;
  for (const label of $('tuning-body').querySelectorAll('label')) {
    const path = label.dataset.path, v = get(cfg, path), input = label.querySelector('input');
    if (input.type === 'checkbox') input.checked = v;
    else { input.value = v; label.children[1].textContent = v; }
    label.classList.toggle('changed', v !== get(defaults, path));
  }
}

// What differs from config.js, as { path: value }: paste it back into the file.
function changes(state, defaults, tweakables) {
  const out = {};
  for (const { path } of [...tweakables, ...switches]) {
    const v = get(state.world.cfg, path);
    if (v !== get(defaults, path)) out[path] = v;
  }
  return out;
}
