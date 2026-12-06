/* gen-quickbuild.mjs -- writes art/wiki/entries/quickbuild.json: the units table, the entry scene and its demos.

   usage: node tools/wiki/gen-quickbuild.mjs        then node tools/wiki/simcheck.mjs

   A demo's cursor glides with a move every two ticks, so its inputs are generated here rather than written by hand;
   change a demo here and regenerate. The unit figures are the stock game's, read once from the retail unit files
   (each row's `from`); nothing of the game is copied. `canstop`, `canreclamate`, `armed` and `activatewhenbuilt` are written
   only for the types whose FBI sets them: the engine reads a missing key as 0, and so does the sim.

   Each unit names its `cast`, its place in the demos: where a side's casting applies, the sim plays that side's type
   for the cast, with its figures, and the authored type plays everywhere else. Text names units by cast tokens
   (`{builder}`, `{mex}`, ...) and buttons by `{order}`, `{select}` and `{cancel}` (capitalised to start a sentence),
   filled for the player's side and interface type when shown; the sim keeps the raw text. A `{` that starts no
   token is refused by both loaders. No `a` or `an` stands before a cast token, since the filled name decides the
   article. An input whose button depends on the interface type names its action (`order`; `select` for a box
   drag); `lmb` stays for a press that is the left button in both types and none of the actions, placing an armed
   building. research/notes/ingame-wiki.md, *The data format*.

   No demo writes `sidebar`, so each takes the simulation's default, the owner's decision 2
   in research/notes/ingame-wiki.md: the sidebar is shown when the scene gives the player a mobile builder.
   ARMCK and ARMACK stand in both of this entry's scenes, so every demo here shows it. */
import fs from 'node:fs';
import { createRequire } from 'node:module';
const { TRIP } = createRequire(import.meta.url)('./mockup/simhost.js');
const ROOT = new URL('../../', import.meta.url).pathname;
const C = c => c * 16 + 8;                  // a cell's centre in world units
const at = (cx, cz) => [C(cx), C(cz)];

const units = {
  ARMCK: { cast: 'builder', footprint: [2, 2], buildTime: 5597, workerTime: 80, buildDistance: 40, maxVelocity: 0.8, canstop: 1, canreclamate: 1,
    builds: ['ARMSOLAR', 'ARMWIN', 'ARMESTOR', 'ARMMSTOR', 'ARMMEX', 'ARMMAKR', 'ARMLAB', 'ARMVP', 'ARMAP', 'ARMSY', 'ARMLLT', 'ARMRAD',
      'ARMALAB', 'ARMGEO', 'ARMHLT', 'ARMRL', 'ARMDRAG', 'ARMGUARD', 'ARMHP'],
    name: 'Construction KBot', from: 'ARMCK.fbi; build list: the stock build menu, every button in page order' },
  ARMACK: { cast: 'advbuilder', footprint: [2, 2], buildTime: 13432, workerTime: 160, buildDistance: 60, maxVelocity: 0.6, canstop: 1, canreclamate: 1,
    builds: ['ARMLAB', 'ARMARAD', 'ARMFUS', 'ARMMOHO', 'ARMBRTHA', 'ARMSILO', 'ARMANNI', 'ARMAMD', 'ARMASP'],
    name: 'Adv. Construction Kbot', from: 'ARMACK.fbi; build list: the stock build menu, the first nine buttons in page order' },
  ARMMEX: { cast: 'mex', footprint: [3, 3], extracts: 0.001, buildTime: 1800, activatewhenbuilt: 1, name: 'Metal Extractor', from: 'ARMMEX.fbi' },
  ARMMOHO: { cast: 'moho', footprint: [5, 5], extracts: 0.003, buildTime: 35750, activatewhenbuilt: 1, name: 'Moho Mine', from: 'ARMMOHO.fbi' },
  ARMGEO: { cast: 'geo', footprint: [4, 4], energyMake: 250, vent: true, buildTime: 13078, activatewhenbuilt: 1,
    name: 'Geothermal Powerplant',
    from: 'ARMGEO.fbi (YardMap all G: one cell on a geothermal feature)' },
  ARMPW: { cast: 'walker', footprint: [2, 2], buildTime: 1452, maxVelocity: 1.8, canstop: 1, armed: 1, name: 'Peewee', from: 'ARMPW.fbi' },
};

/* THE GREEN SCENE, every demo's but one: a 40 x 30-cell map, 480 rows, as tall as stock TA's sidebar beside it (the
   owner's decision 9 in research/notes/ingame-wiki.md). Every deposit is 3x3, one greenworld metal rock's footprint, and its
   value is that rock's `metal=` (RockMetal2 86, RockMetal1 127, RockMetal 187, RockMetal3 223, totala1.hpi), so the
   stage draws the rock whose value the deposit holds (tools/wiki/stagemap.py refuses any other value). Deposits: A
   with room round it for a Moho, B C E, S between the map's unbuildable top row and a finished ARMGEO (no Moho site
   over it is legal), D under the player's finished ARMMEX, R on the open right side, one deposit in the black corner
   and one under grey fog. Vents: a free one, and the one under the ARMGEO. The fog covers whole tiles (even cells):
   the stage's fog is drawn in the engine's 32-unit blocks, so a rect off that grid has no picture
   (research/notes/ingame-wiki-3d-stage-plan.md, section 4). Every demo plays in rows 0..23; rows 24..29 hold only
   plain ground. */
const green = {
  map: { w: 40, h: 30, surfaceMetal: 0 },
  metal: [
    { rect: [14, 16, 3, 3], v: 223 },                                    // A
    { rect: [22, 3, 3, 3], v: 187 },                                     // B
    { rect: [9, 7, 3, 3], v: 127 },                                      // C
    { rect: [3, 10, 3, 3], v: 86 },                                      // E
    { rect: [15, 1, 3, 3], v: 127 },                                     // S
    { rect: [26, 15, 3, 3], v: 86 },                                     // D
    { rect: [29, 19, 3, 3], v: 187 },                                    // R
    { rect: [2, 2, 3, 3], v: 127 },                                      // in the black corner
    { rect: [3, 18, 3, 3], v: 86 },                                      // under grey fog
  ],
  vents: [at(28, 9), at(16, 5)],
  fog: [{ rect: [0, 0, 8, 8], kind: 'black' }, { rect: [0, 16, 10, 8], kind: 'grey' }],
  units: [
    { id: 'pw', type: 'ARMPW', at: [256, 176] },
    { id: 'ck', type: 'ARMCK', at: [304, 176] },
    { id: 'ack', type: 'ARMACK', at: [352, 176] },
    { id: 'geo', type: 'ARMGEO', at: [272, 96] },
    { id: 'mex', type: 'ARMMEX', at: [440, 264] },
  ],
  selected: [],
  cursor: [304, 140],
};

/* THE METAL SCENE, the Metal maps demo's: the same map size, metal ground everywhere at Over Crude Water's
   SurfaceMetal of 255 (totala2.hpi), as on a metal map, so there is no deposit anywhere; the constructor stands where
   it stands in the green scene. Its ground is that map's own (tools/wiki/stagemap.py). */
const metal = {
  map: { w: 40, h: 30, surfaceMetal: 255 },
  units: [{ id: 'ck', type: 'ARMCK', at: [304, 176] }],
  selected: [],
  cursor: [304, 140],
};
const scenes = { green, metal };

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
    path(ps, n) { const each = Math.round(n / ps.length); for (const p of ps) T.to(p, each); return T; },
    down(k) { inputs.push({ at: t, down: k }); return T; },
    up(k) { inputs.push({ at: t, up: k }); return T; },
    click(k) { T.down(k); t += 3; return T.up(k); },
    /* a build input with the sidebar shown plays out as the simulation's trip: the glide to the button, through the pagers
       when they are needed, the press, the arm at t + TRIP_UP and the glide back to where the cursor stood. Nothing
       but a caption may stand in its TRIP ticks (tagpu_wikidata_trips), so the timeline moves past them; the trip ends
       with the cursor where it started, so `cur` still holds. Without the sidebar the build arms at once and the
       timeline is the same. A caption meant for the trip is given before the build, on its tick. */
    build(b) { inputs.push({ at: t, build: b }); t += TRIP; return T; },
    say(s) { inputs.push({ at: t, caption: s }); return T; },
    /* the demo's clock stops until the state holds, at most `max` ticks (WIKI_UNTIL_*): 'idle', no unit of the
       player's holds a build or a reclaim order; 'arrived', none holds a move order. The wait takes a tick of its
       own, after the last input's, which no other input shares */
    until(max, state = 'idle') { t += 1; inputs.push({ at: t, until: state, max }); t += 1; return T; },
  };
  return T;
}

/* EVERY DEMO ENDS ON ITS WORK DONE: after its last input the clock waits until the player's builds and reclaims are
   finished, then plays TAIL ticks, so how long a side's builder takes -- its walk, its script's build stance, the
   build -- is the demo's own and no tail is sized for the slowest mod. WAIT_MAX, 60 seconds, is far past the slowest
   build measured: Twilight's CORE geothermal plant, finished on tick 542 of the geo demo without the scripts
   (MEASURED 2026-10-28). */
const TAIL = 60, WAIT_MAX = 1800;
const demos = [];
function demo(id, title, add, fn, on = 'green') {
  const T = TL(add.cursor || scenes[on].cursor);
  fn(T);
  T.until(WAIT_MAX);
  demos.push({ id, title, ...(on === 'green' ? {} : { on }), scene: add, inputs: T.inputs, end: T.t + TAIL });
}

demo('snap', 'Snap onto the deposit', { selected: ['ck'] }, T => T
  .say('{builder} selected. Pick the {mex} in the build menu.').wait(20).build('ARMMEX').wait(5)
  .to([344, 120], 50).say('Near a deposit the ghost jumps onto it, not under the cursor.').wait(30)
  .to([408, 104], 40).wait(15).to([344, 40], 40).wait(20).to([340, 112], 30).wait(15)
  .click('lmb').say('{Select}: it is placed on the deposit and the {builder} builds it.'));

demo('alt', 'Hold Alt to place exactly', { selected: ['ck'] }, T => T
  .say('{builder} selected, {mex} picked from the build menu.').wait(20).build('ARMMEX').wait(5)
  .to([344, 120], 50).say('The ghost snaps onto the deposit...').wait(35)
  .down('alt').say('...hold Alt and it stays exactly under the cursor.').wait(45)
  .up('alt').say('Let go of Alt and it snaps again.').wait(40)
  .down('alt').say('Hold Alt and {select}: built exactly under the cursor.').wait(30).click('lmb').wait(5).up('alt'));

demo('click', '{Order} a deposit to build', { selected: ['ck'] }, T => T
  .say('{builder} selected. No build menu: just point at a deposit.').wait(25)
  .to([240, 120], 40).wait(10).to([330, 128], 40).say('Over a deposit the ghost of the extractor appears.').wait(30)
  .to([372, 76], 30).wait(25).click('order').say('{Order} builds it. The mode stays on for the next one.'));

demo('bestfit', 'The best extractor that fits', { selected: ['ck', 'ack'], cursor: [330, 150] }, T => T
  .say('{builder} and {advbuilder} selected: together they can build both extractors.').wait(25)
  .to([248, 284], 50).say('The {moho} fits this deposit, and it is the strongest: the {advbuilder} will build it.').wait(55)
  .path([[210, 150], [266, 40]], 60).say('This deposit is wedged against the edge: no room for the {moho}, so the {mex}.').wait(55)
  .click('order').say('{Order}: the {builder} builds the {mex}, the {advbuilder} helps.').wait(20).until(WAIT_MAX).wait(30)
  .to([248, 284], 60).wait(10).click('order').say('Back on the big deposit: the {moho}, and the {builder} helps.'));

/* The claim is that the builder holds all three at once, so the third click must land before the first extractor is
   finished, and a mod's builder walks and builds faster than stock's. The first click goes to the grey-fogged
   deposit, the farthest one explored from the builder, and the third lands 63 ticks after it (66 at Interface Type
   0, where an order lands at the release). MEASURED with the six packs, 2026-10-28: the first extractor is finished
   69 ticks after its click by TA Zero's GOK and CORE builders, 105 by Escalation's, 153 by Mayhem's, 239 by stock
   CORE's. The opening caption says what the clicks will do, so nothing needs reading between them. */
demo('queue', 'Queue several with Shift', { selected: ['ck'] }, T => T
  .say('{builder} selected. Hold Shift and {order} one deposit after another.').wait(25).down('shift')
  .to([72, 312], 50).wait(10).click('order').say('Shift+{order}: queued. The mode stays on.').wait(3)
  .to([72, 184], 25).wait(3).click('order').say('The next deposit gives its own ghost: queued after the first.').wait(3)
  .to([168, 136], 20).wait(3).click('order').say('And a third. The {builder} works through them in order.').wait(20).up('shift'));

/* the grey-fogged deposit, the farthest one explored from the builder: the cancel must land before the builder
   starts the extractor. It lands 71 ticks after the queuing click (74 at Interface Type 0); MEASURED 2026-10-28,
   Escalation's builder starts it 87 ticks after that click, and TA Zero's builders 51 to 69, before it (simcheck
   --pack names those) */
demo('cancel', 'Cancel a queued one', { selected: ['ck'] }, T => T
  .say('{builder} selected.').wait(20).to([72, 312], 60).down('shift').wait(5).click('order').up('shift')
  .say('Shift+{order}: the extractor is queued.').wait(30)
  .click('order').say('A plain {order} on the queued site changes nothing.').wait(30)
  .down('shift').wait(5).click('order').up('shift').say('Shift+{order} it again: the plan is cancelled and the {builder} stops.'));

/* The box is dragged from the walk's end back over the constructors, so it holds the walker wherever its walk has
   brought it: a mod's walker is up to twice as fast as the Peewee (TA Zero's scouts, maxvelocity 3.5). The {order}
   lands on tick 143 (146 at Interface Type 0), before the fastest one ends its walk (tick 154, MEASURED 2026-10-28), so
   it is still walking then. */
demo('helpers', 'Helpers assist', { selected: ['pw'], cursor: [300, 210] }, T => T
  .say('The {walker} is sent off on a walk.').wait(10).to([596, 468], 15).click('order').wait(5)
  .to([280, 140], 25).down('shift').down('select').to([384, 204], 30).up('select').up('shift')
  .say('Hold Shift and box both constructors: Shift adds everything in the box to it.').wait(15)
  .to([248, 284], 35).say('The {advbuilder} can build the {moho}; the {builder} cannot.').wait(25)
  .click('order').say('{Order}: the {advbuilder} builds, the {builder} guards it and helps, the {walker} keeps walking.'));

demo('upgrade', 'Upgrade your extractor', { selected: ['ack'] }, T => T
  .say('{advbuilder} selected. Point at your finished {mex}.').wait(25)
  .to([440, 266], 55).say('It offers the stronger {moho} in its place.').wait(40)
  .click('order').say('{Order}: the {mex} is reclaimed, then the {moho} is built.'));

demo('geo', 'Geothermal vents', { selected: ['ck'] }, T => T
  .say('{builder} selected. Point at a geothermal vent.').wait(25)
  .to([456, 154], 55).say('Over a vent the ghost is the {geo}.').wait(35)
  .click('order').say('{Order} builds it on the vent.'));

/* the deposit half of the lesson, a deposit with plain ground round it, is every other demo's */
demo('metalmap', 'Metal maps', { selected: ['ck'] }, T => T
  .say('{builder} selected. On a metal map the ground is metal everywhere.').wait(25)
  .to([472, 120], 55).say('Metal ground is not a deposit: no ghost, the cursor says move.').wait(35)
  .click('order').say('{Order}: the {builder} just moves there.').wait(5).until(WAIT_MAX, 'arrived'), 'metal');

demo('fog', 'Fog', { selected: ['ck'] }, T => T
  .say('{builder} selected, {mex} picked from the build menu.').wait(20).build('ARMMEX').wait(5)
  .path([[200, 120], [104, 88]], 70).say('Unexplored ground (black): a deposit you have not seen does not pull the ghost.').wait(60)
  .path([[136, 220], [40, 280]], 60).say('Under grey fog the deposit is known: the ghost snaps onto it.').wait(45)
  .click('lmb').say('{Select}: placed on the deposit.'));

const entry = {
  format: 2, id: 'quickbuild',
  title: 'Quick Build: Resource Extractors',
  subtitle: 'Extractors and geothermal plants land on their deposit or vent, and a constructor builds one with a single {order}.',
  text: [
    'Placing a metal extractor from the build menu near a metal deposit puts it on the deposit: the ghost jumps to the spot within three squares that covers the most metal. A geothermal powerplant jumps onto a nearby vent the same way.',
    'With a constructor selected you need no build menu at all. Point at a deposit or a vent: the ghost of the best extractor or powerplant your selection can build there appears, and a {order} orders it. Constructors that cannot build it help the ones that can. Broad metal ground that runs across the map is not a deposit, and neither is a patch joined to it, so a {order} there is still a move; place an extractor there from the build menu.',
    'Hold Shift to queue one deposit after another; the mode stays on. Shift+{order} a queued site again to cancel it. Hold Alt to place exactly where the cursor is, with no snapping and no Quick Build.',
    'Point at one of your finished extractors with a constructor that can build a stronger one, such as the {advbuilder} over the {mex}: a {order} reclaims the old one and builds the {moho} in its place.',
    'Only deposits you have explored count. Escalation, TA Zero and unrecognised mods turn the feature off; both parts can be switched off separately in Impure\'s options.',
  ],
  lockedIn: ['escalation', 'tazero', 'unknown'],
  pace: { build: 32 },
  units, scenes, demos,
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
fs.writeFileSync(`${ROOT}art/wiki/entries/quickbuild.json`, fmt(entry) + '\n');
console.log(demos.map(d => `${d.id}: ${d.inputs.length} inputs, end ${d.end}`).join('\n'));
