// Draws the world. Reads state, changes none.
// Layers, back to front: ground (with the land features painted in), sites, supply areas and
// what moves between them, command range,
// order lines, units, shots, effects, the build ghost, fog, radar contacts, then the
// screen-space parts (selection box, minimap).

import { afield, alive, friendly, isPowered, makeRng, unfolded } from '../sim/world.js';
import { linkCap } from '../sim/line.js';
import { factionOfAccount } from '../sim/supply.js';
import { cargoSlots } from '../sim/systems/hq.js';
import { fieldAt, fieldState, placeProblem } from '../sim/field.js';
import { minimapRect, toScreen } from './camera.js';
import { BUILD_MODES, buildSpot, linkAt } from './input.js';
import { paintFeatures } from './drawland.js';
import { drawHq } from './drawhq.js';
import { drawShape, teamColour } from './sprites.js';

export function createRenderer(canvas, sprites) {
  const g = canvas.getContext('2d');
  const fog = document.createElement('canvas');
  const fg = fog.getContext('2d');
  let ground = null, groundFor = null;

  function draw(state) {
    const { world, camera, view } = state;
    const dpr = window.devicePixelRatio || 1;
    const cfg = world.cfg;
    if (groundFor !== world.scenario) { ground = paintGround(world); groundFor = world.scenario; }

    g.setTransform(1, 0, 0, 1, 0, 0);
    g.fillStyle = '#0b0d10';
    g.fillRect(0, 0, canvas.width, canvas.height);
    const z = camera.zoom * dpr;
    g.setTransform(z, 0, 0, z, canvas.width / 2 - camera.x * z, canvas.height / 2 - camera.y * z);
    g.imageSmoothingEnabled = true;
    g.drawImage(ground, 0, 0, world.map.w, world.map.h);

    for (const s of world.sites) drawSite(world, s);
    drawSupply(world);
    drawLost(world);
    drawWrecks(state);
    drawLines(state);
    drawStanding(state);
    drawCommandRange(world);
    drawHqRings(state);
    drawOrders(state);
    const layer = (u) => (u.def.isStructure ? 0 : u.def.isHq ? 1 : u.def.air ? 3 : 2);
    for (const u of [...world.units].sort((a, b) => layer(a) - layer(b))) drawUnit(state, u);
    drawAreas(state);
    drawShots(world);
    drawFx(world);
    drawGhost(state);

    g.setTransform(dpr, 0, 0, dpr, 0, 0);
    if (cfg.fog.enabled) drawFog(state, dpr);
    drawBlips(state);
    for (const s of world.sites) drawSiteLabel(state, s);
    drawSelectionBox(state);
    drawMinimap(state);
  }

  // ---- ground ------------------------------------------------------------------------------

  function paintGround(world) {
    const scale = 0.5;
    const c = document.createElement('canvas');
    c.width = world.map.w * scale;
    c.height = world.map.h * scale;
    const t = c.getContext('2d');
    const rnd = makeRng(1234);
    t.fillStyle = '#46503a';
    t.fillRect(0, 0, c.width, c.height);
    const tones = ['rgba(92,104,70,', 'rgba(52,62,44,', 'rgba(110,98,70,', 'rgba(40,50,40,'];
    for (let i = 0; i < 2000; i++) {
      const x = rnd() * c.width, y = rnd() * c.height, r = 30 + rnd() * 150;
      const tone = tones[Math.floor(rnd() * tones.length)];
      const grad = t.createRadialGradient(x, y, 0, x, y, r);
      grad.addColorStop(0, tone + (0.10 + rnd() * 0.16) + ')');
      grad.addColorStop(1, tone + '0)');
      t.fillStyle = grad;
      t.fillRect(x - r, y - r, r * 2, r * 2);
    }
    for (let i = 0; i < 9000; i++) {
      t.fillStyle = rnd() < 0.5 ? 'rgba(20,26,18,0.35)' : 'rgba(150,160,130,0.22)';
      t.fillRect(rnd() * c.width, rnd() * c.height, 1 + rnd() * 2, 1 + rnd() * 2);
    }
    t.save();
    t.scale(scale, scale);
    paintFeatures(t, world.terrain.features);
    t.restore();
    return c;
  }

  // ---- sites -------------------------------------------------------------------------------

  function drawSite(world, s) {
    if (s.kind === 'city') {
      const col = s.owner ? teamColour[s.owner] : '#b9c2bb';
      g.fillStyle = hexA(col, 0.07);
      circle(s.x, s.y, s.radius); g.fill();
      g.strokeStyle = hexA(col, 0.55); g.lineWidth = 2;
      circle(s.x, s.y, s.radius); g.stroke();
      // paving and a few blocks, then the core fabricator
      const rnd = makeRng(s.x * 7 + s.y);
      g.fillStyle = 'rgba(70,76,80,0.75)';
      circle(s.x, s.y, s.radius * 0.42); g.fill();
      for (let i = 0; i < 9; i++) {
        const a = (i / 9) * Math.PI * 2 + rnd() * 0.3, r = s.radius * (0.26 + rnd() * 0.12);
        const w = 34 + rnd() * 26, h = 26 + rnd() * 22;
        g.save(); g.translate(s.x + Math.cos(a) * r, s.y + Math.sin(a) * r); g.rotate(a);
        g.fillStyle = 'rgba(0,0,0,0.35)'; g.fillRect(-w / 2 + 4, -h / 2 + 5, w, h);
        g.fillStyle = '#7d858a'; g.fillRect(-w / 2, -h / 2, w, h);
        g.fillStyle = '#5d6569'; g.fillRect(-w / 2 + 4, -h / 2 + 4, w - 8, h - 8);
        g.restore();
      }
      g.fillStyle = 'rgba(0,0,0,0.4)'; poly(s.x + 5, s.y + 6, 34, 8); g.fill();
      g.fillStyle = '#9aa3a8'; poly(s.x, s.y, 34, 8); g.fill();
      g.fillStyle = col; poly(s.x, s.y, 20, 8); g.fill();
      g.fillStyle = '#e9f3ff'; circle(s.x, s.y, 7 + Math.sin(world.time * 3) * 1.5); g.fill();
      return;
    }
    // a metal field: its edge in the colour of the side whose HQ holds it, dashed while it is
    // neutral, and its patches, dark ground with bright ore
    const hq = alive(world, s.hqId);
    g.strokeStyle = hq ? hexA(teamColour[hq.team], 0.7) : 'rgba(230,236,232,0.55)';
    g.lineWidth = 3; g.setLineDash(hq ? [] : [10, 12]);
    circle(s.x, s.y, s.radius); g.stroke(); g.setLineDash([]);
    for (const p of s.patches) {
      const rnd = makeRng(p.x * 3 + p.y), r0 = 30 + 6 * p.richness;
      g.fillStyle = 'rgba(18,20,22,0.75)';
      poly(p.x, p.y, r0, 10, rnd()); g.fill();
      g.strokeStyle = 'rgba(200,214,222,0.45)'; g.lineWidth = 2;
      g.stroke();
      for (let i = 0; i < 14; i++) {
        const a = rnd() * Math.PI * 2, r = rnd() * (r0 - 10), k = 3 + rnd() * 6;
        g.fillStyle = i % 3 ? '#9aa4a8' : '#e2eaee';
        poly(p.x + Math.cos(a) * r, p.y + Math.sin(a) * r, k, 5, rnd() * 3); g.fill();
      }
    }
  }

  function drawSiteLabel(state, s) {
    const p = toScreen(state.camera, state.view, s.x, s.y - s.radius);
    const kind = s.kind === 'city' ? (s.isStart ? 'starting city' : 'city') : 'metal field';
    let held = '';
    if (s.kind === 'field') {
      const f = fieldState(state.world, s);
      const w = state.world;
      held = s.faction === w.factionOf.player ? ` · your faction's · ${f.mexes}/${f.patches} extractors`
        : s.faction ? ' · enemy base' : ' · neutral';
      held = ` · level ${s.level}${held}${s.shut ? ' · SHUT' : ''}`;
    }
    g.font = '600 13px system-ui, sans-serif';
    g.textAlign = 'center';
    g.fillStyle = 'rgba(0,0,0,0.6)'; g.fillText(s.name, p.x + 1, p.y - 17);
    g.fillStyle = '#eef3ef'; g.fillText(s.name, p.x, p.y - 18);
    g.font = '11px system-ui, sans-serif';
    g.fillStyle = 'rgba(220,230,224,0.75)'; g.fillText(kind + held, p.x, p.y - 5);
  }

  // ---- command range -----------------------------------------------------------------------

  function drawCommandRange(world) {
    const held = world.units.some((u) => u.atLimit || (u.team === 'player' && !u.linked && !u.def.isStructure));
    g.strokeStyle = held ? 'rgba(240,183,74,0.9)' : 'rgba(74,163,255,0.5)';
    g.lineWidth = held ? 2.5 : 1.5;
    g.setLineDash([4, 9]);
    g.lineDashOffset = -world.time * 12;
    for (const r of world.commandRanges) { circle(r.x, r.y, r.r); g.stroke(); }
    g.setLineDash([]); g.lineDashOffset = 0;
  }

  // ---- supply areas ------------------------------------------------------------------------

  // The areas the Commander and the HQs carry (a city and a field draw their own edge), and
  // what moves between the stores of the player's side and its allies where their areas touch:
  // metal pale, energy yellow, marching from giver to taker.
  function drawSupply(world) {
    for (const a of world.supplyAreas) {
      const u = a.sourceId != null ? world.byId.get(a.sourceId) : null;
      if (!u || !u.visible) continue;
      const col = teamColour[a.account.side];
      g.fillStyle = hexA(col, 0.05); circle(a.x, a.y, a.r); g.fill();
      g.strokeStyle = hexA(col, 0.45); g.lineWidth = 2; g.stroke();
    }
    const ours = (acct) => factionOfAccount(world, acct) === world.factionOf.player;
    g.lineWidth = 3; g.setLineDash([8, 10]);
    for (const l of world.links) {
      if (!ours(l.a) || !ours(l.b)) continue;
      [['metal', '#d3dbff', -4], ['energy', '#ffef6a', 4]].forEach(([k, col, side]) => {
        const f = l.flow[k];
        if (Math.abs(f) < 0.05) return;
        const [p, q] = f > 0 ? l.at : [l.at[1], l.at[0]];
        const d = Math.hypot(q.x - p.x, q.y - p.y) || 1, nx = (-(q.y - p.y) / d) * side, ny = ((q.x - p.x) / d) * side;
        g.strokeStyle = hexA(col, 0.8); g.lineDashOffset = -world.time * 40;
        g.beginPath(); g.moveTo(p.x + nx, p.y + ny); g.lineTo(q.x + nx, q.y + ny); g.stroke();
      });
    }
    g.setLineDash([]); g.lineDashOffset = 0;
  }

  // ---- what a player laid out, and what keeps it ---------------------------------------------

  // Where a structure of the player's faction stood and stands no longer: a builder rebuilds it there.
  function drawLost(world) {
    const slots = [...world.outposts];
    for (const f of world.fields) if (f.faction === world.factionOf.player) slots.push(...f.layout);
    g.lineWidth = 1.5; g.setLineDash([5, 5]);
    for (const e of slots) {
      if (e.id != null || !friendly(world, e.team, 'player')) continue;
      const r = world.types[e.type].radius;
      g.strokeStyle = 'rgba(240,183,74,0.8)';
      g.strokeRect(e.x - r, e.y - r, r * 2, r * 2);
    }
    g.setLineDash([]);
  }

  // Wrecks the player has seen: a dark husk, a square for a structure. One under the pointer,
  // and every one while reclaim is being ordered, shows the metal left in it.
  function drawWrecks(state) {
    const { world } = state, p = state.pointer ? pointerWorld(state) : null;
    for (const k of world.wrecks) {
      if (!k.seen) continue;
      const left = k.until - world.time, a = Math.min(1, left / 45), r = k.r * 0.85;
      g.save();
      g.translate(k.x, k.y); g.rotate(k.heading + 0.5);
      g.globalAlpha = 0.35 + 0.55 * a;
      g.fillStyle = '#23201c'; g.strokeStyle = '#7a5a3a'; g.lineWidth = 1.5;
      g.beginPath();
      if (k.structure) g.rect(-r, -r, r * 2, r * 2); else g.ellipse(0, 0, r, r * 0.7, 0, 0, Math.PI * 2);
      g.fill(); g.setLineDash([5, 4]); g.stroke(); g.setLineDash([]);
      g.strokeStyle = '#4a3a2a';
      g.beginPath(); g.moveTo(-r * 0.6, -r * 0.3); g.lineTo(r * 0.5, r * 0.4); g.moveTo(-r * 0.2, r * 0.5); g.lineTo(r * 0.3, -r * 0.5); g.stroke();
      g.restore();
      if (state.mode === 'reclaim' || (p && Math.hypot(p.x - k.x, p.y - k.y) <= k.r + 8)) {
        g.font = '600 11px system-ui, sans-serif'; g.textAlign = 'center';
        g.fillStyle = 'rgba(0,0,0,0.7)'; g.fillText(`${Math.ceil(k.metal)} metal`, k.x + 1, k.y + k.r + 13);
        g.fillStyle = '#d6aa6e'; g.fillText(`${Math.ceil(k.metal)} metal`, k.x, k.y + k.r + 12);
      }
    }
  }

  // Supply lines: a link is green while it carries, amber when it is full, red and broken when a
  // post is gone. What it carries marches along it. Mk 2 is drawn double.
  function drawLines(state) {
    const { world } = state;
    const hover = state.mode === 'link' && state.pointer ? linkAt(world, pointerWorld(state)) : null;
    for (const l of world.line.links) {
      const [a, b] = l.ends || [];
      if (!a || !b) continue;
      const col = !l.whole ? '255,107,94' : l.load > 0.5 ? '240,183,74' : '127,220,138';
      const d = Math.hypot(b.x - a.x, b.y - a.y) || 1, nx = -(b.y - a.y) / d, ny = (b.x - a.x) / d;
      g.strokeStyle = `rgba(${col},${l === hover ? 1 : 0.75})`; g.lineWidth = l === hover ? 5 : 3;
      g.setLineDash(l.whole ? [] : [6, 12]);
      for (const off of l.mk >= 2 ? [-3.5, 3.5] : [0]) {
        g.beginPath(); g.moveTo(a.x + nx * off, a.y + ny * off); g.lineTo(b.x + nx * off, b.y + ny * off); g.stroke();
      }
      g.setLineDash([]);
      if (!l.whole) continue;
      const busy = Math.max(l.flow.metal / linkCap(world, l, 'metal'), l.flow.energy / linkCap(world, l, 'energy'));
      if (busy > 0.02) {
        g.strokeStyle = 'rgba(238,243,239,0.9)'; g.lineWidth = 2; g.setLineDash([3, 26]); g.lineDashOffset = -world.time * 60;
        g.beginPath(); g.moveTo(a.x, a.y); g.lineTo(b.x, b.y); g.stroke();
        g.setLineDash([]); g.lineDashOffset = 0;
      }
    }
    // the reach of a line's towers, while a tower or a post is being placed
    if (state.mode === 'tower' || state.mode === 'post') {
      g.strokeStyle = 'rgba(242,230,90,0.35)'; g.lineWidth = 1; g.setLineDash([2, 6]);
      for (const p of world.units) if (p.alive && p.def.isPost && p.team === 'player') { circle(p.x, p.y, world.cfg.line.towerReach); g.stroke(); }
      g.setLineDash([]);
    }
    // the link being made, and the loop being drawn
    const from = state.mode === 'link' ? alive(world, state.linkFrom) : null;
    if (from && state.pointer) {
      const w = pointerWorld(state), far = Math.hypot(w.x - from.x, w.y - from.y) > world.cfg.line.maxLink;
      g.strokeStyle = far ? 'rgba(255,107,94,0.9)' : 'rgba(127,220,138,0.9)'; g.lineWidth = 2; g.setLineDash([6, 6]);
      g.beginPath(); g.moveTo(from.x, from.y); g.lineTo(w.x, w.y); g.stroke(); g.setLineDash([]);
      circle(from.x, from.y, from.def.radius + 7); g.stroke();
    }
    if (state.path) loop(state.path, 'rgba(127,220,138,0.95)', state.pointer ? pointerWorld(state) : null);
  }

  // Standing orders: the loop a field's regiment walks, and for the selected builders their
  // repair circle, their loop, or the HQ they stand by.
  function drawStanding(state) {
    const { world, selection } = state;
    for (const f of world.fields) {
      const pack = f.packId != null ? world.packs[f.packId] : null;
      if (pack && pack.patrol && f.faction === world.factionOf.player) {
        loop(pack.patrol.map(([x, y]) => ({ x, y })), 'rgba(74,163,255,0.55)', null, true);
      }
    }
    for (const id of selection) {
      const u = afield(world, id), s = u && u.standing;
      if (!s) continue;
      if (s.kind === 'arearepair') area(s, 'repair', 0.6);
      else if (s.kind === 'patrol') loop(s.points, 'rgba(240,183,74,0.8)', null, true);
      else if (s.kind === 'guard') {
        const t = alive(world, s.targetId);
        if (t) { g.strokeStyle = 'rgba(240,183,74,0.8)'; g.lineWidth = 1.5; g.beginPath(); g.moveTo(u.x, u.y); g.lineTo(t.x, t.y); g.stroke(); }
      }
    }
    // where the camp would go: the plan round a mobile HQ that is selected and not yet deployed
    const hq = alive(world, world.hqId);
    if (hq && selection.has(hq.id) && hq.mode !== 'base') {
      g.strokeStyle = 'rgba(127,220,138,0.5)'; g.lineWidth = 1.5; g.setLineDash([4, 5]);
      for (const p of world.campPlan) { const r = world.types[p.type].radius; g.strokeRect(hq.x + p.dx - r, hq.y + p.dy - r, r * 2, r * 2); }
      g.setLineDash([]);
    }
  }

  function loop(points, col, to = null, closed = false) {
    if (!points.length) return;
    g.strokeStyle = col; g.lineWidth = 2; g.setLineDash([8, 7]);
    g.beginPath();
    points.forEach((p, i) => (i ? g.lineTo(p.x, p.y) : g.moveTo(p.x, p.y)));
    if (to) g.lineTo(to.x, to.y);
    if (closed || to) g.closePath();
    g.stroke(); g.setLineDash([]);
    g.fillStyle = col;
    for (const p of points) { circle(p.x, p.y, 5); g.fill(); }
  }

  const pointerWorld = (state) => ({
    x: state.camera.x + (state.pointer.x - state.view.w / 2) / state.camera.zoom,
    y: state.camera.y + (state.pointer.y - state.view.h / 2) / state.camera.zoom,
  });

  // ---- the mobile HQ's reach -----------------------------------------------------------------

  function drawHqRings({ world, selection }) {
    const hq = alive(world, world.hqId);
    if (!hq || !selection.has(hq.id)) return;
    const ring = (r, col, name) => {
      g.strokeStyle = col; g.lineWidth = 1.5; g.setLineDash([2, 10]);
      circle(hq.x, hq.y, r); g.stroke(); g.setLineDash([]);
      g.font = '12px system-ui, sans-serif'; g.textAlign = 'center'; g.fillStyle = col;
      g.fillText(name, hq.x, hq.y - r - 5);
    };
    ring(hq.def.turretWeapon.range, 'rgba(255,200,120,0.5)', 'turrets');
    ring(hq.def.radar, 'rgba(127,220,138,0.55)', 'radar');
    ring(hq.def.sonar, 'rgba(99,214,232,0.5)', 'sonar');
  }

  // The circle being dragged for a load or an unload, and the one the HQ is working on.
  function drawAreas(state) {
    const { world } = state;
    const hq = alive(world, world.hqId);
    if (hq && hq.order.r && (hq.order.kind === 'load' || hq.order.kind === 'unload')) area(hq.order, hq.order.kind, 0.35);
    if (state.area) {
      area(state.area, state.mode, 0.9);
      if (state.mode === 'load') {
        g.strokeStyle = '#7fdc8a'; g.lineWidth = 2;
        for (const u of world.units) {
          if (u.team !== 'player' || !u.def.cargo) continue;
          if (Math.hypot(u.x - state.area.x, u.y - state.area.y) > state.area.r + u.def.radius) continue;
          circle(u.x, u.y, u.def.radius + 6); g.stroke();
        }
      }
    }
  }

  function area(a, kind, strength) {
    const rgb = kind === 'load' ? '127,220,138' : kind === 'repair' ? '240,183,74' : kind === 'reclaim' ? '214,170,110' : '99,214,232';
    g.fillStyle = `rgba(${rgb},${0.14 * strength})`; circle(a.x, a.y, a.r); g.fill();
    g.strokeStyle = `rgba(${rgb},${strength})`; g.lineWidth = 2; g.stroke();
  }

  // ---- orders ------------------------------------------------------------------------------

  function drawOrders(state) {
    const { world, selection } = state;
    g.lineWidth = 1;
    for (const id of selection) {
      const u = afield(world, id);
      if (!u) continue;
      if (u.rally && u.mode !== 'transport') drawRally(u);
      const o = u.order;
      let to = null, col = 'rgba(127,220,138,0.55)';
      if (o.kind === 'move' || o.kind === 'unload') to = o;
      else if (o.kind === 'board') to = alive(world, o.hqId);
      else if (o.kind === 'attack') { to = alive(world, o.targetId); col = 'rgba(255,107,94,0.6)'; }
      else if (o.kind === 'build') { to = o; col = 'rgba(127,220,138,0.8)'; }
      else if (o.kind === 'reclaim') {
        to = world.wreckById.get(o.wreckId); col = 'rgba(214,170,110,0.85)';
        if (o.area) area(o.area, 'reclaim', 0.5);
      }
      if (!to) continue;
      g.strokeStyle = col;
      g.beginPath(); g.moveTo(u.x, u.y); g.lineTo(to.x, to.y); g.stroke();
      g.fillStyle = col; circle(to.x, to.y, 3); g.fill();
    }
  }

  function drawRally(hq) {
    const p = hq.rally;
    g.strokeStyle = 'rgba(127,220,138,0.45)'; g.setLineDash([6, 6]);
    g.beginPath(); g.moveTo(hq.x, hq.y); g.lineTo(p.x, p.y); g.stroke(); g.setLineDash([]);
    g.strokeStyle = '#dfe8e1'; g.lineWidth = 2;
    g.beginPath(); g.moveTo(p.x, p.y); g.lineTo(p.x, p.y - 24); g.stroke();
    g.fillStyle = '#7fdc8a';
    g.beginPath(); g.moveTo(p.x, p.y - 24); g.lineTo(p.x + 15, p.y - 18); g.lineTo(p.x, p.y - 12); g.fill();
    g.lineWidth = 1;
  }

  // ---- units -------------------------------------------------------------------------------

  function drawUnit(state, u) {
    if (!u.alive || !u.visible) return;
    const { world, selection } = state;
    const def = u.def, col = teamColour[u.team];

    if (selection.has(u.id)) {
      g.strokeStyle = '#7fdc8a'; g.lineWidth = 2;
      circle(u.x, u.y, def.radius + 6); g.stroke();
    }
    if (def.isHq) {
      g.save();
      if (u.built < 1) g.globalAlpha = 0.25 + 0.35 * u.built;     // a frame: see-through as it rises
      else if (u.shut) g.globalAlpha = 0.45;                      // a shut site: dark until it has mended
      drawHq(g, world, u, col, sprites);
      g.restore();
      drawHqState(world, u);
      if (u.built < 1) {
        g.strokeStyle = '#7fdc8a'; g.lineWidth = 5;
        g.beginPath(); g.arc(u.x, u.y, def.radius + 30, -Math.PI / 2, -Math.PI / 2 + u.built * Math.PI * 2); g.stroke();
      }
      return;
    }
    g.fillStyle = hexA(col, 0.28);
    circle(u.x, u.y, def.radius + 3); g.fill();
    if (u.siteId && u.team === 'player') {
      // a field's own builder or soldier: nobody orders it
      g.strokeStyle = 'rgba(238,243,239,0.55)'; g.lineWidth = 1; g.setLineDash([2, 3]);
      circle(u.x, u.y, def.radius + 4); g.stroke(); g.setLineDash([]);
    }
    g.fillStyle = 'rgba(0,0,0,0.3)';
    const lift = def.air ? 14 : 4;     // an aircraft's shadow falls clear of it
    g.beginPath(); g.ellipse(u.x + lift, u.y + lift + 1, def.radius, def.radius * 0.8, 0, 0, Math.PI * 2); g.fill();

    g.save();
    g.translate(u.x, u.y);
    g.rotate(u.heading + Math.PI / 2);
    if (u.built < 1) g.globalAlpha = 0.25 + 0.35 * u.built;     // a frame: see-through as it rises
    const img = sprites.get(def, u.team);
    if (img) g.drawImage(img, -def.size / 2, -def.size / 2, def.size, def.size);
    else drawShape(g, def, u.team);
    g.restore();
    if (u.built < 1) {
      g.strokeStyle = '#7fdc8a'; g.lineWidth = 4;
      g.beginPath(); g.arc(u.x, u.y, def.radius + 8, -Math.PI / 2, -Math.PI / 2 + u.built * Math.PI * 2); g.stroke();
    }

    // the Commander's nano spray
    if (u.building) {
      const s = alive(world, u.building);
      g.strokeStyle = `rgba(127,220,138,${0.45 + 0.4 * Math.sin(world.time * 40)})`;
      g.lineWidth = 3;
      g.beginPath(); g.moveTo(u.x, u.y); g.lineTo(s.x, s.y); g.stroke();
    }

    // reclaiming: the spray runs the other way, from the wreck
    const husk = u.reclaiming != null ? world.wreckById.get(u.reclaiming) : null;
    if (husk) {
      g.strokeStyle = `rgba(214,170,110,${0.5 + 0.4 * Math.sin(world.time * 40)})`;
      g.lineWidth = 3; g.setLineDash([4, 6]); g.lineDashOffset = world.time * 60;
      g.beginPath(); g.moveTo(u.x, u.y); g.lineTo(husk.x, husk.y); g.stroke();
      g.setLineDash([]); g.lineDashOffset = 0;
    }

    // bars: hit points always for the player, for the enemy once hurt; energy under it
    const w = Math.max(22, def.radius * 2.2), x = u.x - w / 2;
    let y = u.y - def.radius - 12;
    const hp = u.hp / def.hp;
    if (u.team === 'player' || hp < 1) {
      bar(x, y, w, hp, hp > 0.5 ? '#7fdc8a' : hp > 0.25 ? '#f0b74a' : '#ff6b5e');
      y += 5;
    }
    if (u.fuel !== null && world.cfg.fuel.enabled) {
      const f = u.fuel / def.fuel.cap;
      bar(x, y, w, f, f > world.cfg.fuel.lowWarning ? '#63d6e8' : '#ff6b5e');
    }

    // marks: shut down for want of energy or of command, held at the edge; an extractor short of energy
    let mark = null;
    if (u.power !== null && u.built >= 1 && u.power < 1) mark = ['⚡', u.power > 0 ? '#f0b74a' : '#ff6b5e'];
    else if (u.dark) mark = ['⚡', '#ff6b5e'];        // a tower with no energy to fire on
    else if (!isPowered(u)) mark = ['⚡', '#ff6b5e'];
    else if (u.team === 'player' && !u.linked && !def.isStructure) mark = ['◌', '#f0b74a'];
    else if (u.atLimit) mark = ['‖', '#f0b74a'];
    if (mark) {
      g.font = '700 13px system-ui, sans-serif'; g.textAlign = 'center';
      g.fillStyle = 'rgba(0,0,0,0.7)'; g.fillText(mark[0], u.x + def.radius + 7, u.y + 5);
      g.fillStyle = mark[1]; g.fillText(mark[0], u.x + def.radius + 6, u.y + 4);
    }
  }

  // The HQ's armour bar, what it is carrying, and the time left while it changes mode.
  function drawHqState(world, u) {
    const hp = u.hp / u.def.hp, w = 90;
    bar(u.x - w / 2, u.y - u.def.radius - 24, w, hp, hp > 0.5 ? '#7fdc8a' : hp > 0.25 ? '#f0b74a' : '#ff6b5e');
    const lines = [];
    if (u.shut) lines.push(`shut · mending ${Math.round(hp * 100)} %`);
    if (u.type === 'wildhq') lines.push('enemy mobile HQ');
    if (u.mode === 'deploying') lines.push(`deploying ${Math.ceil(u.modeLeft)} s`);
    if (u.mode === 'packing') lines.push(`packing up ${Math.ceil(u.modeLeft)} s`);
    if (u.cargo.length) lines.push(`${u.cargo.length} aboard · ${cargoSlots(world, u)}/${world.cfg.hq.capacity}`);
    g.font = '600 12px system-ui, sans-serif'; g.textAlign = 'center';
    lines.forEach((t, i) => {
      const y = u.y + u.def.radius + 26 + 34 * unfolded(world, u) + i * 15;   // clear of an open bay
      g.fillStyle = 'rgba(0,0,0,0.7)'; g.fillText(t, u.x + 1, y + 1);
      g.fillStyle = '#eef3ef'; g.fillText(t, u.x, y);
    });
    if (u.mode === 'deploying' || u.mode === 'packing') {
      const total = u.mode === 'deploying' ? world.cfg.hq.deployTime : world.cfg.hq.packTime;
      g.strokeStyle = '#f0b74a'; g.lineWidth = 5;
      g.beginPath(); g.arc(u.x, u.y, u.def.radius + 20, -Math.PI / 2, -Math.PI / 2 + (1 - u.modeLeft / total) * Math.PI * 2); g.stroke();
    }
  }

  function bar(x, y, w, frac, col) {
    g.fillStyle = 'rgba(0,0,0,0.6)'; g.fillRect(x - 1, y - 1, w + 2, 5);
    g.fillStyle = col; g.fillRect(x, y, w * Math.max(0, Math.min(1, frac)), 3);
  }

  // ---- shots and effects -------------------------------------------------------------------

  function drawShots(world) {
    for (const p of world.projectiles) {
      if (p.kind === 'bullet') {
        const a = Math.atan2(p.ty - p.y, p.tx - p.x);
        g.strokeStyle = '#ffe27a'; g.lineWidth = 2;
        g.beginPath(); g.moveTo(p.x, p.y); g.lineTo(p.x - Math.cos(a) * 9, p.y - Math.sin(a) * 9); g.stroke();
      } else if (p.kind === 'bomb') {
        g.fillStyle = '#20242a'; circle(p.x, p.y, 5); g.fill();
        g.fillStyle = '#ffb45a'; circle(p.x, p.y, 2); g.fill();
      } else if (p.kind === 'shell') {
        // drawn larger at the top of its arc
        const total = Math.hypot(p.tx - p.sx, p.ty - p.sy) || 1;
        const k = 1 - Math.hypot(p.tx - p.x, p.ty - p.y) / total;
        const lift = Math.sin(k * Math.PI);
        g.fillStyle = 'rgba(0,0,0,0.3)'; circle(p.x + 3, p.y + 4, 3); g.fill();
        g.fillStyle = '#f4e9c8'; circle(p.x, p.y - lift * 26, 3 + lift * 2.5); g.fill();
      } else {
        const a = Math.atan2(p.ty - p.y, p.tx - p.x);
        g.strokeStyle = 'rgba(255,170,90,0.7)'; g.lineWidth = 3;
        g.beginPath(); g.moveTo(p.x, p.y); g.lineTo(p.x - Math.cos(a) * 16, p.y - Math.sin(a) * 16); g.stroke();
        g.fillStyle = '#fff1d6'; circle(p.x, p.y, 3); g.fill();
      }
    }
  }

  function drawFx(world) {
    for (const f of world.fx) {
      const k = f.age / f.ttl;
      if (f.kind === 'beam') {
        g.strokeStyle = f.team === 'player' ? `rgba(120,220,255,${1 - k})` : `rgba(255,120,100,${1 - k})`;
        g.lineWidth = 2.5;
        g.beginPath(); g.moveTo(f.x, f.y); g.lineTo(f.x2, f.y2); g.stroke();
      } else if (f.kind === 'blast') {
        g.fillStyle = `rgba(255,190,90,${0.55 * (1 - k)})`;
        circle(f.x, f.y, f.r * (0.4 + k * 0.7)); g.fill();
      } else if (f.kind === 'hit') {
        g.fillStyle = `rgba(255,240,170,${1 - k})`;
        circle(f.x, f.y, 4 + k * 5); g.fill();
      } else if (f.kind === 'wreck') {
        g.fillStyle = `rgba(255,140,60,${0.7 * (1 - k)})`;
        circle(f.x, f.y, f.r * (0.5 + k)); g.fill();
        g.fillStyle = `rgba(30,30,30,${0.5 * (1 - k)})`;
        circle(f.x, f.y, f.r * (0.3 + k * 0.5)); g.fill();
      } else if (f.kind === 'ring') {
        g.strokeStyle = `rgba(127,220,138,${1 - k})`; g.lineWidth = 4;
        circle(f.x, f.y, f.r * (0.3 + k * 0.9)); g.stroke();
      }
    }
  }

  // ---- the build ghost -----------------------------------------------------------------------

  // What the next click would place, where it would go: green if it can, red with the reason.
  function drawGhost(state) {
    const { world } = state;
    if (!BUILD_MODES.includes(state.mode) || !state.pointer) return;
    const spot = buildSpot(state, state.mode);
    const def = world.types[state.mode];
    const problem = placeProblem(world, 'player', state.mode, spot.x, spot.y);
    const col = problem ? '255,107,94' : '127,220,138';
    g.save();
    g.globalAlpha = 0.55;
    g.translate(spot.x, spot.y);
    const img = sprites.get(def, 'player');
    if (img) g.drawImage(img, -def.size / 2, -def.size / 2, def.size, def.size);
    else if (def.isHq) { g.fillStyle = hexA(teamColour.player, 0.5); g.fillRect(-def.size / 2, -def.size / 2, def.size, def.size); }
    else drawShape(g, def, 'player');
    g.restore();
    g.strokeStyle = `rgba(${col},0.9)`; g.lineWidth = 2;
    circle(spot.x, spot.y, def.radius + 6); g.stroke();
    if (state.mode === 'post') {
      // how far a link reaches, and the posts it would reach
      const reach = world.cfg.line.maxLink;
      g.strokeStyle = 'rgba(127,220,138,0.3)'; g.lineWidth = 1.5; g.setLineDash([3, 9]);
      circle(spot.x, spot.y, reach); g.stroke();
      for (const p of world.units) {
        if (!p.alive || !p.def.isPost || p.team !== 'player' || Math.hypot(p.x - spot.x, p.y - spot.y) > reach) continue;
        g.beginPath(); g.moveTo(spot.x, spot.y); g.lineTo(p.x, p.y); g.stroke();
      }
      g.setLineDash([]);
    }
    if (def.weapon) { g.strokeStyle = `rgba(${col},0.3)`; g.lineWidth = 1; circle(spot.x, spot.y, def.weapon.range); g.stroke(); }
    if (problem) ghostNote(spot, problem, col, def);
    else if (state.mode === 'solar' && !fieldAt(world, spot.x, spot.y)) {
      ghostNote(spot, 'outside a field: feeds the stock, powers no extractor', '240,183,74', def);
    }
  }

  function ghostNote(spot, text, col, def) {
    g.font = '600 13px system-ui, sans-serif'; g.textAlign = 'center';
    g.fillStyle = 'rgba(0,0,0,0.7)'; g.fillText(text, spot.x + 1, spot.y + def.radius + 23);
    g.fillStyle = `rgb(${col})`; g.fillText(text, spot.x, spot.y + def.radius + 22);
  }

  // ---- fog ---------------------------------------------------------------------------------

  // A dark sheet over the screen with a soft hole cut at every circle the player sees into.
  function drawFog(state, dpr) {
    const { world, camera, view } = state;
    const q = 0.5;   // the sheet is drawn at half size
    const w = Math.ceil(view.w * q), h = Math.ceil(view.h * q);
    if (fog.width !== w || fog.height !== h) { fog.width = w; fog.height = h; }
    fg.globalCompositeOperation = 'source-over';
    fg.clearRect(0, 0, w, h);
    fg.fillStyle = 'rgba(6,8,10,0.62)';
    fg.fillRect(0, 0, w, h);
    fg.globalCompositeOperation = 'destination-out';
    for (const c of world.sight) {
      const p = toScreen(camera, view, c.x, c.y);
      const r = c.r * camera.zoom * q, x = p.x * q, y = p.y * q;
      if (x + r < 0 || y + r < 0 || x - r > w || y - r > h) continue;
      const grad = fg.createRadialGradient(x, y, r * 0.7, x, y, r);
      grad.addColorStop(0, 'rgba(0,0,0,1)');
      grad.addColorStop(1, 'rgba(0,0,0,0)');
      fg.fillStyle = grad;
      fg.beginPath(); fg.arc(x, y, r, 0, Math.PI * 2); fg.fill();
    }
    g.drawImage(fog, 0, 0, view.w, view.h);
  }

  // ---- radar contacts ------------------------------------------------------------------------

  function drawBlips({ world, camera, view }) {
    const pulse = 0.55 + 0.35 * Math.sin(world.time * 5);
    for (const u of world.units) {
      if (!u.alive || !u.blip) continue;
      const p = toScreen(camera, view, u.x, u.y);
      g.fillStyle = `rgba(255,90,74,${pulse})`;
      poly(p.x, p.y, 5, 4); g.fill();
    }
  }

  // ---- screen-space ------------------------------------------------------------------------

  function drawSelectionBox(state) {
    const b = state.dragBox;
    if (!b) return;
    g.strokeStyle = '#7fdc8a'; g.lineWidth = 1;
    g.fillStyle = 'rgba(127,220,138,0.12)';
    g.fillRect(b.x0, b.y0, b.x1 - b.x0, b.y1 - b.y0);
    g.strokeRect(b.x0 + 0.5, b.y0 + 0.5, b.x1 - b.x0, b.y1 - b.y0);
  }

  function drawMinimap(state) {
    const { world, camera, view } = state;
    const m = minimapRect(view, world.map);
    const k = m.w / world.map.w;
    g.fillStyle = 'rgba(14,18,22,0.9)'; g.fillRect(m.x - 1, m.y - 1, m.w + 2, m.h + 2);
    g.drawImage(ground, m.x, m.y, m.w, m.h);
    g.fillStyle = 'rgba(6,8,10,0.35)'; g.fillRect(m.x, m.y, m.w, m.h);
    for (const s of world.sites) {
      const holder = s.kind === 'city' ? s.owner : alive(world, s.hqId)?.team;
      g.strokeStyle = holder ? teamColour[holder] : '#dfe8e1'; g.lineWidth = 1.5;
      g.beginPath(); g.arc(m.x + s.x * k, m.y + s.y * k, Math.max(3, s.radius * k), 0, Math.PI * 2); g.stroke();
    }
    for (const l of world.line.links) {
      const [a, b] = l.ends || [];
      if (!a || !b) continue;
      g.strokeStyle = l.whole ? '#7fdc8a' : '#ff6b5e'; g.lineWidth = 1.5;
      g.beginPath(); g.moveTo(m.x + a.x * k, m.y + a.y * k); g.lineTo(m.x + b.x * k, m.y + b.y * k); g.stroke();
    }
    g.strokeStyle = 'rgba(74,163,255,0.7)'; g.lineWidth = 1;
    for (const r of world.commandRanges) {
      g.beginPath(); g.arc(m.x + r.x * k, m.y + r.y * k, r.r * k, 0, Math.PI * 2); g.stroke();
    }
    g.fillStyle = 'rgba(214,170,110,0.8)';
    for (const w of world.wrecks) if (w.seen) g.fillRect(m.x + w.x * k - 0.75, m.y + w.y * k - 0.75, 1.5, 1.5);
    for (const u of world.units) {
      if (!u.alive || (!u.visible && !u.blip)) continue;
      g.fillStyle = teamColour[u.team];
      const r = u.def.isHq ? 5 : u.def.isCommander ? 3 : 2;
      g.fillRect(m.x + u.x * k - r / 2, m.y + u.y * k - r / 2, r, r);
    }
    const vw = (view.w / camera.zoom) * k, vh = (view.h / camera.zoom) * k;
    g.save();
    g.beginPath(); g.rect(m.x, m.y, m.w, m.h); g.clip();
    g.strokeStyle = '#eef3ef'; g.lineWidth = 1;
    g.strokeRect(m.x + camera.x * k - vw / 2, m.y + camera.y * k - vh / 2, vw, vh);
    g.restore();
    g.strokeStyle = 'rgba(160,190,170,0.4)'; g.strokeRect(m.x - 0.5, m.y - 0.5, m.w + 1, m.h + 1);
  }

  // ---- small helpers -----------------------------------------------------------------------

  function circle(x, y, r) { g.beginPath(); g.arc(x, y, Math.max(0, r), 0, Math.PI * 2); }
  function poly(x, y, r, n, turn = 0) {
    g.beginPath();
    for (let i = 0; i < n; i++) {
      const a = turn + (i / n) * Math.PI * 2;
      g.lineTo(x + Math.cos(a) * r, y + Math.sin(a) * r);
    }
    g.closePath();
  }

  return { draw };
}

function hexA(hex, a) {
  const n = parseInt(hex.slice(1), 16);
  return `rgba(${n >> 16},${(n >> 8) & 255},${n & 255},${a})`;
}
