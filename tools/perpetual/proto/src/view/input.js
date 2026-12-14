// Mouse and keyboard. Turns what the player does into a selection, camera moves, and the
// orders of sim/orders.js. It gives no order any other way.

import { afield, alive, dist, say } from '../sim/world.js';
import { orderAreaReclaim, orderAreaRepair, orderAttack, orderBoard, orderBuild, orderGuard, orderLink, orderLoad, orderMove,
         orderPatrol, orderPickUp, orderRally, orderReclaim, orderRegimentLoop, orderStop, orderToggleMode, orderUnlink,
         orderUpgradeLink, orderUnload } from '../sim/orders.js';
import { wreckAt } from '../sim/wrecks.js';
import { fieldAt, patchAt, placeProblem } from '../sim/field.js';
import { clampCamera, minimapRect, toWorld } from './camera.js';

const PATCH_SNAP = 70;    // an extractor placed this near a patch goes on it
const LINK_PICK = 30;     // a press this near a link is on it

// What the player builds on the map by hand, and the modes that take a circle or a row of points.
export const BUILD_MODES = ['mex', 'solar', 'fieldhq', 'tower', 'post'];
const AREA_MODES = ['load', 'unload', 'repair', 'reclaim'];
const PATH_MODES = ['patrol', 'loop'];

// The link passing near a point, or null.
export function linkAt(world, w, reach = LINK_PICK) {
  let best = null, bestD = reach;
  for (const l of world.line.links) {
    const [a, b] = l.ends || [];
    if (!a || !b) continue;
    const dx = b.x - a.x, dy = b.y - a.y, k = Math.max(0, Math.min(1, ((w.x - a.x) * dx + (w.y - a.y) * dy) / (dx * dx + dy * dy || 1)));
    const d = Math.hypot(a.x + dx * k - w.x, a.y + dy * k - w.y);
    if (d < bestD) { best = l; bestD = d; }
  }
  return best;
}

// Where a structure of type `what` would go for a press at `w` (the pointer, by default).
// A Field HQ placed anywhere in a field goes in its middle.
export function buildSpot(state, what, w = toWorld(state.camera, state.view, state.pointer.x, state.pointer.y)) {
  const f = what === 'fieldhq' ? fieldAt(state.world, w.x, w.y) : null;
  if (f) return { x: f.x, y: f.y };
  const p = what === 'mex' ? patchAt(state.world, w.x, w.y, PATCH_SNAP) : null;
  return p ? { x: p.x, y: p.y } : { x: w.x, y: w.y };
}

const BUILD_KEYS = { b: 'mex', n: 'solar', g: 'fieldhq', t: 'tower', p: 'post' };

export function attachInput(canvas, state, actions) {
  const keys = new Set();
  let drag = null;        // left button: { x0, y0 } on the screen
  let pan = null;         // middle button: last pointer position
  let onMinimap = false;
  const CLICK_RADIUS = 90;   // the circle a load or unload click stands for when it is not dragged
  let lastClick = { t: 0, id: null };

  const pos = (e) => {
    const r = canvas.getBoundingClientRect();
    return { x: e.clientX - r.left, y: e.clientY - r.top };
  };
  const worldAt = (p) => toWorld(state.camera, state.view, p.x, p.y);
  const inMinimap = (p) => {
    const m = minimapRect(state.view, state.world.map);
    return p.x >= m.x && p.x <= m.x + m.w && p.y >= m.y && p.y <= m.y + m.h ? m : null;
  };
  const jumpTo = (p, m) => {
    state.camera.x = ((p.x - m.x) / m.w) * state.world.map.w;
    state.camera.y = ((p.y - m.y) / m.h) * state.world.map.h;
  };

  // A field's own builders and regiment are the field's: nobody selects them.
  const mine = () => state.world.units.filter((u) => u.alive && u.team === 'player' && !u.siteId);
  const unitAt = (w, team, pick = null) => {
    let best = null, bestD = Infinity;
    for (const u of state.world.units) {
      if (!u.alive || (!u.visible && !u.blip) || (team && u.team !== team) || (pick && !pick(u))) continue;
      const d = dist(u, w);
      if (d <= u.def.radius + 8 && d < bestD) { best = u; bestD = d; }
    }
    return best;
  };
  const selected = () => [...state.selection].filter((id) => afield(state.world, id));
  const hq = () => afield(state.world, state.world.hqId);

  // The army: everything that moves but the HQ, which is driven on its own.
  function selectAll() {
    state.selection = new Set(mine().filter((u) => u.def.speed > 0 && !u.def.isHq).map((u) => u.id));
  }

  function selectHq() {
    const u = hq();
    if (!u) return null;
    if (state.selection.size === 1 && state.selection.has(u.id)) { state.camera.x = u.x; state.camera.y = u.y; }
    state.selection = new Set([u.id]);
    return u;
  }

  // Load and unload work on a circle: press at its middle, drag out to its edge.
  function areaMode(mode) {
    const u = hq();
    if (!u) return;
    if (state.mode === mode) { state.mode = null; return; }
    if (mode === 'unload' && !u.cargo.length) { say(state.world, 'The HQ carries nothing', 'warn'); return; }
    if (!state.selection.has(u.id)) state.selection = new Set([u.id]);
    state.mode = mode;
  }

  const selectedBuilders = () => selected().filter((id) => { const u = alive(state.world, id); return u.def.build && !u.def.isCommander; });
  // A standing order is for construction units: say so when none is selected.
  function builderMode(mode) {
    if (state.mode === mode) { cancel(); return; }
    if (!selectedBuilders().length) { say(state.world, 'Select construction units first (the ground bay builds them)', 'warn'); return; }
    cancel();
    state.mode = mode;
    if (mode === 'patrol') state.path = [];
  }
  // Reclaim is for anything that builds, the Commander included.
  const selectedReclaimers = () => selected().filter((id) => alive(state.world, id).def.build);
  function reclaimMode() {
    if (state.mode === 'reclaim') { cancel(); return; }
    if (!selectedReclaimers().length) { say(state.world, 'Select the Commander or construction units first', 'warn'); return; }
    cancel();
    state.mode = 'reclaim';
  }
  // A wreck the player has seen, under a point.
  const seenWreckAt = (w) => { const k = wreckAt(state.world, w); return k && k.seen ? k : null; };
  function cancel() { state.mode = null; state.area = null; state.path = null; state.linkFrom = null; state.loopField = null; }

  // A patrol loop is two points or more: Enter or a right-click ends it.
  function finishPath() {
    const pts = state.path || [], mode = state.mode, field = state.loopField;
    cancel();
    if (pts.length < 2) { say(state.world, 'A loop needs two points or more', 'warn'); return; }
    if (mode === 'loop') orderRegimentLoop(state.world, field, pts);
    else if (orderPatrol(state.world, selectedBuilders(), pts)) say(state.world, 'Builders on patrol: they mend along the loop', 'good');
  }

  function linkClick(w, e) {
    const world = state.world;
    const p = unitAt(w, null, (u) => u.def.isPost && u.team === 'player');
    if (p) {
      if (state.linkFrom != null && state.linkFrom !== p.id) orderLink(world, state.linkFrom, p.id);
      state.linkFrom = p.id;
      return;
    }
    const l = linkAt(world, w);
    if (!l) { state.linkFrom = null; return; }
    if (e.shiftKey) { orderUnlink(world, l.id); say(world, 'Link removed', 'warn'); }
    else if (l.mk >= 2) say(world, 'That link is Mk 2 already', 'warn');
    else orderUpgradeLink(world, l.id);
  }

  function finishArea() {
    const a = state.area, u = hq(), mode = state.mode;
    state.area = null;
    state.mode = null;
    if (mode === 'repair') {
      const r = a.r * state.camera.zoom > 8 ? a.r : 260;
      if (orderAreaRepair(state.world, selectedBuilders(), a.x, a.y, r)) say(state.world, 'Builders on area repair: they mend and rebuild what is in the circle', 'good');
      return;
    }
    if (mode === 'reclaim') {
      const world = state.world, ids = selectedReclaimers();
      if (a.r * state.camera.zoom > 8) {
        if (orderAreaReclaim(world, ids, a.x, a.y, a.r)) say(world, 'Reclaiming every wreck in the circle', 'good');
        else say(world, 'No wreck in that circle', 'warn');
        return;
      }
      const k = seenWreckAt(a);
      if (!k || !orderReclaim(world, ids, k.id)) say(world, 'No wreck there: click one, or drag a circle over several', 'warn');
      return;
    }
    if (!u) return;
    const dragged = a.r * state.camera.zoom > 8, r = dragged ? a.r : CLICK_RADIUS;
    if (mode === 'unload') { orderUnload(state.world, u.id, a.x, a.y, r); return; }
    const one = !dragged && unitAt(a, 'player');
    const n = one && one.def.cargo ? orderPickUp(state.world, u.id, [one.id]) : orderLoad(state.world, u.id, a.x, a.y, r);
    if (!n) say(state.world, 'Nothing there to load', 'warn');
  }

  // Order a structure where the player pressed. The selected builders take it, or every
  // builder when none is selected.
  function buildAt(what, w) {
    const world = state.world;
    const spot = buildSpot(state, what, w);
    const problem = placeProblem(world, 'player', what, spot.x, spot.y);
    if (problem) { say(world, `Cannot build there: ${problem}`, 'warn'); return false; }
    // a Field HQ is the Commander's to build; the rest any builder afield takes
    const can = (u) => u.def.build && u.aboard === null && (what !== 'fieldhq' || u.def.isCommander);
    const builders = mine().filter(can).map((u) => u.id);
    if (!builders.length) {
      say(world, what === 'fieldhq' ? 'The Commander builds a Field HQ: unload it first (U)' : 'No builder afield: unload the Commander or a construction unit (U)', 'warn');
      return false;
    }
    const fromSelection = selected().filter((id) => can(alive(world, id)));
    return orderBuild(world, fromSelection.length ? fromSelection : builders, what, spot.x, spot.y);
  }

  canvas.addEventListener('contextmenu', (e) => e.preventDefault());

  canvas.addEventListener('mousedown', (e) => {
    const p = pos(e);
    if (e.button === 1) { pan = p; e.preventDefault(); return; }
    if (e.button === 0) {
      const m = inMinimap(p);
      if (m) { onMinimap = true; jumpTo(p, m); return; }
      if (AREA_MODES.includes(state.mode)) { state.area = { ...worldAt(p), r: 0 }; return; }
      drag = { x0: p.x, y0: p.y };
    }
  });

  window.addEventListener('mousemove', (e) => {
    const p = pos(e);
    state.pointer = p;
    if (pan) {
      state.camera.x -= (p.x - pan.x) / state.camera.zoom;
      state.camera.y -= (p.y - pan.y) / state.camera.zoom;
      pan = p;
    }
    if (onMinimap) { const m = minimapRect(state.view, state.world.map); jumpTo(p, m); }
    if (state.area) state.area.r = dist(worldAt(p), state.area);
    if (drag && (Math.abs(p.x - drag.x0) > 4 || Math.abs(p.y - drag.y0) > 4)) {
      state.dragBox = { x0: Math.min(drag.x0, p.x), y0: Math.min(drag.y0, p.y),
                        x1: Math.max(drag.x0, p.x), y1: Math.max(drag.y0, p.y) };
    }
  });

  window.addEventListener('mouseup', (e) => {
    const p = pos(e);
    if (e.button === 1) { pan = null; return; }
    if (e.button === 2) { if (e.target === canvas) rightClick(p); return; }
    if (e.button !== 0) return;
    if (onMinimap) { onMinimap = false; return; }
    if (state.area) { finishArea(); return; }
    if (!drag) return;
    const box = state.dragBox;
    drag = null;
    state.dragBox = null;

    if (box) {
      const a = worldAt({ x: box.x0, y: box.y0 }), b = worldAt({ x: box.x1, y: box.y1 });
      const hit = mine().filter((u) => u.def.speed > 0 && u.x >= a.x && u.x <= b.x && u.y >= a.y && u.y <= b.y);
      if (!e.shiftKey) state.selection = new Set();
      for (const u of hit) state.selection.add(u.id);
      return;
    }
    const w = worldAt(p);
    if (BUILD_MODES.includes(state.mode)) {
      // posts are laid in a row: the mode stays until it is cancelled
      if (buildAt(state.mode, w) && !e.shiftKey && state.mode !== 'post') state.mode = null;
      return;
    }
    if (PATH_MODES.includes(state.mode)) { state.path.push({ x: w.x, y: w.y }); return; }
    if (state.mode === 'link') { linkClick(w, e); return; }
    const u = unitAt(w, 'player', (x) => !x.siteId);
    if (!u) { if (!e.shiftKey) state.selection = new Set(); return; }
    const now = performance.now();
    if (lastClick.id === u.id && now - lastClick.t < 350) {
      // double click: every unit of that type
      state.selection = new Set(mine().filter((x) => x.type === u.type).map((x) => x.id));
    } else if (e.shiftKey) {
      if (state.selection.has(u.id)) state.selection.delete(u.id); else state.selection.add(u.id);
    } else {
      state.selection = new Set([u.id]);
    }
    lastClick = { t: now, id: u.id };
  });

  function rightClick(p) {
    if (PATH_MODES.includes(state.mode) && state.path.length >= 2) { finishPath(); return; }
    if (state.mode) { cancel(); return; }
    const ids = selected();
    if (!ids.length) return;
    const m = inMinimap(p);
    if (m) {
      // on the minimap a right-click is a plain move to that place
      orderMove(state.world, ids, ((p.x - m.x) / m.w) * state.world.map.w, ((p.y - m.y) / m.h) * state.world.map.h);
      return;
    }
    const w = worldAt(p);
    const base = hq(), withHq = base && ids.includes(base.id);
    const friend = unitAt(w, 'player');
    if (base && friend === base) {
      orderBoard(state.world, ids.filter((id) => id !== base.id), base.id);
      return;
    }
    // the HQ alone: a right-click picks a unit up, or places the rally point of a deployed HQ
    if (withHq && ids.length === 1) {
      if (friend && friend.def.cargo) { orderPickUp(state.world, base.id, [friend.id]); return; }
      if (base.mode === 'base' || base.mode === 'deploying') { orderRally(state.world, base.id, w.x, w.y); return; }
      if (base.mode === 'packing') { say(state.world, `The HQ is packing up: ${Math.ceil(base.modeLeft)} s`, 'warn'); return; }
    }
    const foe = unitAt(w, 'wild');
    if (foe) { orderAttack(state.world, ids, foe.id); return; }
    const builders = ids.filter((id) => alive(state.world, id).def.build);
    // a builder right-clicked onto a wreck reclaims it
    const wreck = builders.length ? seenWreckAt(w) : null;
    if (wreck) {
      orderReclaim(state.world, builders, wreck.id);
      const rest = ids.filter((id) => !builders.includes(id));
      if (rest.length) orderMove(state.world, rest, w.x, w.y);
      return;
    }
    // a builder right-clicked onto a free metal patch builds an extractor on it
    const patch = patchAt(state.world, w.x, w.y, 40);
    if (patch && builders.length && !placeProblem(state.world, 'player', 'mex', patch.x, patch.y)) {
      orderBuild(state.world, builders, 'mex', patch.x, patch.y);
      const rest = ids.filter((id) => !builders.includes(id));
      if (rest.length) orderMove(state.world, rest, w.x, w.y);
      return;
    }
    orderMove(state.world, ids, w.x, w.y);
  }

  canvas.addEventListener('wheel', (e) => {
    e.preventDefault();
    const p = pos(e), before = worldAt(p);
    state.camera.zoom *= Math.exp(-e.deltaY * 0.0012);
    clampCamera(state.camera, state.view, state.world.map, state.world.cfg.view);
    const after = worldAt(p);
    state.camera.x += before.x - after.x;
    state.camera.y += before.y - after.y;
  }, { passive: false });

  window.addEventListener('keydown', (e) => {
    if (e.target instanceof HTMLInputElement) return;
    const k = e.key.toLowerCase();
    keys.add(k);
    if (k === ' ') { actions.togglePause(); e.preventDefault(); }
    else if (k === '+' || k === '=') actions.speed(+1);
    else if (k === '-' || k === '_') actions.speed(-1);
    else if (k === 'a') { selectAll(); e.preventDefault(); }
    else if (k === 's') orderStop(state.world, selected());
    else if (k === 'h') selectHq();
    else if (k === 'd') { const u = hq(); if (u) orderToggleMode(state.world, u.id); }
    else if (k === 'l') areaMode('load');
    else if (k === 'u') areaMode('unload');
    else if (BUILD_KEYS[k]) { const m = BUILD_KEYS[k], on = state.mode === m; cancel(); if (!on) state.mode = m; }
    else if (k === 'k') { const on = state.mode === 'link'; cancel(); if (!on) state.mode = 'link'; }
    else if (k === 'r') builderMode('repair');
    else if (k === 'e') reclaimMode();
    else if (k === 'o') builderMode('patrol');
    else if (k === 'v') guardHq();
    else if (k === 'y') actions.campPlan();
    else if (k === 'enter' && PATH_MODES.includes(state.mode)) finishPath();
    else if (k === 'escape') { if (state.mode) cancel(); else state.selection = new Set(); actions.closeCamp(); }
    else if (k === 'c') {
      const c = alive(state.world, state.world.commanderId);
      if (c) { state.camera.x = c.x; state.camera.y = c.y; }
    }
    if (k.startsWith('arrow')) e.preventDefault();
  });
  window.addEventListener('keyup', (e) => keys.delete(e.key.toLowerCase()));
  window.addEventListener('blur', () => keys.clear());

  // Held keys pan the camera; called once a frame with the real time that passed.
  function update(dt) {
    const v = (state.world.cfg.view.panSpeed * dt) / state.camera.zoom;
    if (keys.has('arrowleft')) state.camera.x -= v;
    if (keys.has('arrowright')) state.camera.x += v;
    if (keys.has('arrowup')) state.camera.y -= v;
    if (keys.has('arrowdown')) state.camera.y += v;
    clampCamera(state.camera, state.view, state.world.map, state.world.cfg.view);
  }

  // The selected construction units stand by the mobile HQ: their power is added to its bays.
  function guardHq() {
    const u = hq();
    if (!u) return;
    if (orderGuard(state.world, selectedBuilders(), u.id)) say(state.world, 'Builders guard the HQ: they speed its bays and mend round it', 'good');
    else say(state.world, 'Select construction units first (the ground bay builds them)', 'warn');
  }

  // The regiment of a field gets its patrol loop: the next presses on the map are its points.
  function loopMode(fieldId) { cancel(); state.mode = 'loop'; state.loopField = fieldId; state.path = []; }
  function setMode(mode) {
    if (mode === 'repair' || mode === 'patrol') { builderMode(mode); return; }
    if (mode === 'guard') { guardHq(); return; }
    if (mode === 'reclaim') { reclaimMode(); return; }
    const on = state.mode === mode;
    cancel();
    if (!on) state.mode = mode;
  }

  return { update, selectAll, areaMode, loopMode, setMode };
}
