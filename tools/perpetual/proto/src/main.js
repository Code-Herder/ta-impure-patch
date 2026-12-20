// The page: builds the world from the config, the unit table and the scenario, then runs the
// fixed-step simulation and draws it each frame. `window.po` exposes the state for the console.

import { config, tweakables } from './config.js';
import { unitTypes } from './data/units.js';
import { scenario } from './data/scenario.js';
import { alive, createWorld } from './sim/world.js';
import { step } from './sim/sim.js';
import { createCamera } from './view/camera.js';
import { loadSprites } from './view/sprites.js';
import { createRenderer } from './view/render.js';
import { attachInput } from './view/input.js';
import { createHud } from './view/hud.js';

const SPEEDS = [0.5, 1, 2, 4];
const defaults = structuredClone(config);
let live = structuredClone(config);   // what the Tuning panel edits; kept across a restart

const canvas = document.getElementById('map');
const state = {
  world: createWorld(live, unitTypes, scenario),
  camera: null,
  view: { w: 0, h: 0 },
  selection: new Set(),
  dragBox: null,
  mode: null,           // what the next press on the map is for: a structure to build (input.js
                        // BUILD_MODES), 'load' | 'unload' | 'repair' (a circle), 'patrol' | 'loop'
                        // (a row of points), 'link' (two posts)
  area: null,           // the circle being dragged: { x, y, r } in the world
  path: null,           // the points of the loop being drawn
  linkFrom: null,       // the post a link starts from
  loopField: null,      // the field whose regiment gets the loop
  paused: false,
  speed: 1,
  bannerDismissed: false,
};

function frameStart() {
  const c = alive(state.world, state.world.commanderId);
  state.camera = createCamera(c.x + 60, c.y - 40);
  state.selection = new Set();
  state.mode = null;
  state.area = null;
  state.path = null;
  state.linkFrom = null;
  state.loopField = null;
}

const actions = {
  togglePause: () => { state.paused = !state.paused; },
  speed: (dir) => {
    const i = Math.max(0, Math.min(SPEEDS.length - 1, SPEEDS.indexOf(state.speed) + dir));
    state.speed = SPEEDS[i];
  },
  restart: () => {
    state.world = createWorld(live, unitTypes, scenario);
    state.paused = false;
    frameStart();
  },
  resetConfig: () => {
    live = structuredClone(defaults);
    state.world.cfg = live;
  },
  selectAll: () => input.selectAll(),
  setMode: (m) => input.setMode(m),
  loopMode: (fieldId) => input.loopMode(fieldId),
  campPlan: () => {},       // the HUD fills these in
  closeCamp: () => {},
};

function resize() {
  const dpr = window.devicePixelRatio || 1;
  state.view = { w: window.innerWidth, h: window.innerHeight };
  canvas.width = Math.round(state.view.w * dpr);
  canvas.height = Math.round(state.view.h * dpr);
}
window.addEventListener('resize', resize);
resize();
frameStart();

const sprites = await loadSprites(unitTypes);
const renderer = createRenderer(canvas, sprites);
const input = attachInput(canvas, state, actions);
const hud = createHud(state, defaults, tweakables, actions, sprites);
window.po = { state, actions, config: live, sprites };

let last = performance.now(), bank = 0, hudAt = 0;
function frame(now) {
  const real = Math.min(0.1, (now - last) / 1000);
  last = now;
  const dt = 1 / state.world.cfg.sim.hz;
  if (!state.paused) {
    bank += real * state.speed;
    while (bank >= dt) { step(state.world, dt); bank -= dt; }
  }
  input.update(real);
  renderer.draw(state);
  if (now - hudAt > 100) { hud.update(); hudAt = now; }
  requestAnimationFrame(frame);
}
requestAnimationFrame(frame);
