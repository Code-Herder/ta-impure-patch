/* gen-smartselect.mjs -- writes art/wiki/entries/smartselect.json: the units table, the entry scene and its demos.

   usage: node tools/wiki/gen-smartselect.mjs        then node tools/wiki/simcheck.mjs and tools/wiki/stagemap.py build

   The demos are smart select's box (tagpu/ddraw/src/tagpu_smartsel.c, research/notes/modules/smart-select.md) played
   through the simulation host, whose box is the same rule (tagpu_wikisim.c, THE BOX IS SMART SELECT'S). The unit
   figures are the stock game's, read once from the retail unit files (each row's `from`); nothing of the game is
   copied. `canstop`, `canreclamate`, `armed` and `activatewhenbuilt` are written only for the types whose FBI sets them: the engine
   reads a missing key as 0, and so does the sim.

   A box is the left button at both Interface Types, so its press is `lmb`. Each demo holds the box open long enough to
   read what it would take -- the stage marks it, as the game does while a box is dragged -- before the release.

   Alt has no demo: it keeps the army's armed units, and the ten casts hold no unarmed army type for a demo to leave
   out. The text says what it does. */
import fs from 'node:fs';
const ROOT = new URL('../../', import.meta.url).pathname;

const units = {
  ARMPW: { cast: 'walker', footprint: [2, 2], buildTime: 1452, maxVelocity: 1.8, canstop: 1, armed: 1, name: 'Peewee',
    from: 'ARMPW.fbi' },
  ARMCK: { cast: 'builder', footprint: [2, 2], buildTime: 5597, workerTime: 80, buildDistance: 40, maxVelocity: 0.8, canstop: 1, canreclamate: 1,
    builds: ['ARMSOLAR', 'ARMWIN', 'ARMESTOR', 'ARMMSTOR', 'ARMMEX', 'ARMMAKR', 'ARMLAB', 'ARMVP', 'ARMAP', 'ARMSY', 'ARMLLT', 'ARMRAD',
      'ARMALAB', 'ARMGEO', 'ARMHLT', 'ARMRL', 'ARMDRAG', 'ARMGUARD', 'ARMHP'],
    name: 'Construction KBot', from: 'ARMCK.fbi; build list: the stock build menu, every button in page order' },
  ARMLLT: { cast: 'tower', footprint: [2, 2], buildTime: 4662, canstop: 1, armed: 1, name: 'L.L.T.', from: 'ARMLLT.fbi' },
  ARMSOLAR: { cast: 'solar', footprint: [5, 5], buildTime: 2495, activatewhenbuilt: 1, name: 'Solar Collector',
    from: 'ARMSOLAR.fbi' },
};

/* the map, 40 x 30 cells of plain ground. Left to right: three Peewees, two construction kbots, an L.L.T. (cells
   24..25 x 9..10) and a solar collector (cells 27..31 x 12..16), so a box from the left takes the army, one from the
   kbots on takes the kbots and one from the tower on the buildings. */
const scene = {
  map: { w: 40, h: 30, surfaceMetal: 0 },
  units: [
    { id: 'pw1', type: 'ARMPW', at: [184, 176] },
    { id: 'pw2', type: 'ARMPW', at: [216, 200] },
    { id: 'pw3', type: 'ARMPW', at: [184, 224] },
    { id: 'ck1', type: 'ARMCK', at: [296, 176] },
    { id: 'ck2', type: 'ARMCK', at: [296, 224] },
    { id: 'llt', type: 'ARMLLT', at: [400, 160] },
    { id: 'sol', type: 'ARMSOLAR', at: [472, 232] },
  ],
  selected: [],
  cursor: [330, 330],
};

// a timeline: the cursor glides with a move every 2 ticks, eased at both ends
function TL(start) {
  const inputs = []; let t = 0, cur = start.slice();
  const T = {
    inputs, get t() { return t; },
    wait(n) { t += n; return T; },
    to(p, n) {
      const [x0, z0] = cur, steps = Math.max(1, Math.round(n / 2));
      for (let i = 1; i <= steps; i++) {
        const u = i / steps, e = u * u * (3 - 2 * u);
        inputs.push({ at: t + Math.round(i * n / steps), move: [Math.round(x0 + (p[0] - x0) * e), Math.round(z0 + (p[1] - z0) * e)] });
      }
      t += n; cur = p.slice(); return T;
    },
    down(k) { inputs.push({ at: t, down: k }); return T; },
    up(k) { inputs.push({ at: t, up: k }); return T; },
    say(s) { inputs.push({ at: t, caption: s }); return T; },
    // a box from `a` to `b`: the press, the drag, held open `hold` ticks with the caption `held`, the release
    box(a, b, held, hold = 70) {
      return T.to(a, 40).wait(8).down('lmb').to(b, 50).say(held).wait(hold).up('lmb');
    },
  };
  return T;
}

const TAIL = 60;
const demos = [];
function demo(id, title, add, fn, tail = TAIL) {
  const T = TL(add.cursor || scene.cursor);
  fn(T);
  demos.push({ id, title, scene: add, inputs: T.inputs, end: T.t + tail });
}

// the corners: every unit; the kbots and the buildings; the buildings alone; the Peewees alone
const ALL = [[152, 128], [512, 280]], FROM_CK = [[264, 128], [512, 280]], FROM_LLT = [[368, 128], [512, 280]],
  ARMY = [[152, 144], [240, 256]];

demo('army', 'The army first', {}, T => T
  .say('Drag a box over everything.')
  .box(...ALL, 'The {walker}s are marked: a box with any army in it takes only the army.')
  .say('Released: the {walker}s are selected, the {builder}s and the buildings are not.').wait(60));

demo('builders', 'No army: the builders', {}, T => T
  .say('A box with no army in it...')
  .box(...FROM_CK, '...takes its {builder}s.')
  .say('The {tower} and the {solar} are left out.').wait(60));

demo('buildings', 'Only buildings', {}, T => T
  .say('A box with buildings alone...')
  .box(...FROM_LLT, '...takes the buildings.').wait(60));

demo('shift', 'Shift adds everything', { selected: ['pw1', 'pw2', 'pw3'] }, T => T
  .say('The {walker}s are selected. Hold Shift and drag a box over everything.')
  .down('shift').box(...ALL, 'With Shift every unit in the box is marked, whatever it is.').up('shift')
  .say('Added: nothing is left out, and the {walker}s stay selected.').wait(60));

demo('ctrl', 'Ctrl deselects', { selected: ['pw1', 'pw2', 'pw3', 'ck1', 'ck2', 'llt', 'sol'] }, T => T
  .say('Everything is selected. Hold Ctrl and drag a box over the {walker}s.')
  .down('ctrl').box(...ARMY, 'Ctrl takes what is in the box out of the selection.').up('ctrl')
  .say('The rest stays selected.').wait(60));

demo('same', 'Z: the same types', { selected: ['ck1'] }, T => T
  .say('One {builder} is selected. Hold Z and drag a box over everything.')
  .down('z').box(...ALL, 'With Z the box takes only the types already selected.').up('z')
  .say('Both {builder}s, and no army.').wait(60));

const entry = {
  format: 2, id: 'smartselect',
  title: 'Smart Select',
  subtitle: 'A box selects your army first: constructors and buildings only when there is no army in it.',
  text: [
    'Drag a box with the left button. When it holds any army (every unit that moves and does not build, scouts, radar units and transports included), it selects the army alone. A box with no army in it selects its constructors and commanders, and one with neither its buildings.',
    'While you drag, the units the box would select are marked, so you see what you will get before you let go.',
    'Hold Shift to add everything in the box to your selection, whatever it is: nothing is left out and nothing already selected is dropped. Hold Ctrl to take everything in the box out of the selection.',
    'Hold Alt to select only the army units that carry a weapon, and Z to select only units of the types already selected. Shift works with either.',
    'A click, Ctrl+Z, the group keys and the select-all keys work as before. Smart select is on by default; Smart select in the Impure options turns it off, and the box is then the stock game\'s.',
  ],
  lockedIn: [],
  units, scenes: { green: scene }, demos,
};
fs.mkdirSync(`${ROOT}art/wiki/entries`, { recursive: true });
// small values on one line, the rest expanded: an input per line
function fmt(v, ind = '') {
  const one = JSON.stringify(v);
  if (one.length <= 110 || v === null || typeof v !== 'object') return one;
  const ni = ind + '  ';
  if (Array.isArray(v)) return `[\n${v.map(x => ni + fmt(x, ni)).join(',\n')}\n${ind}]`;
  return `{\n${Object.entries(v).map(([k, x]) => `${ni}${JSON.stringify(k)}: ${fmt(x, ni)}`).join(',\n')}\n${ind}}`;
}
fs.writeFileSync(`${ROOT}art/wiki/entries/smartselect.json`, fmt(entry) + '\n');
console.log(demos.map(d => `${d.id}: ${d.inputs.length} inputs, end ${d.end}`).join('\n'));
