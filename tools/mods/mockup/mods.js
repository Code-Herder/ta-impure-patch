/* mods.js -- the Mods screen's mockup: the page as the game gives it (tagpu_modslay.h's MODSPAGE, field for field), drawn from
   a fixture of states. It lays out and draws only; what a click does is the game's (tagpu_modsui.c), so a click here says the
   control's key. tools/mods/modslaycheck.py reads window.ModsPage and pairs what this draws with tagpu_modslay.c. */
(async () => {
const $ = s => document.querySelector(s);
const ART = '../../../art/';
const LAY = await fetch(ART + 'mods/layout.json').then(r => { if (!r.ok) throw new Error(`layout.json: ${r.status}`); return r.json(); });
const esc = s => String(s ?? '').replace(/&/g, '&amp;').replace(/</g, '&lt;');

/* tagpu_modslay.h's enums */
const BADGE = { NONE: 0, ACTIVE: 1, UPDATE: 2, GREY: 3, CONFLICT: 4 };
/* ACTIVATE: a mod's button on Manage that starts the game on it */
const ACT = { NONE: 0, RADIO: 1, RADIO_ON: 2, INSTALL: 3, UPDATE: 4, BUSY: 5, CHECK: 6, CHECK_ON: 7, ACTIVATE: 8 };
const BADGE_PART = ['', 'badge_active', 'badge_update', 'badge_grey', 'badge_conflict'];
const TAB = ['Manage', 'Explore', 'Updates'];

/* ---- the fixture ---- */
const row = (name, detail, badge, badge_text, act, progress = -1) => ({ name, detail, badge, badge_text, act, progress });
/* a play option: the mod's value in force, shown and never set here */
const opt = (label, value, more = {}) => ({ label, value, reason: '', locked: 0, ...more });
/* The list is two sections, its mods and then its mutators, each under its header: rows [0, nmods) are mods, the rest mutators
   (nmods defaults to every row). A section with no row says so: `empty` for the mods, `mutempty` for the mutators, by tab
   (tagpu_modsui.c build_rows). */
const MUT_EMPTY = ['No mutator is installed for the selected mod.', 'No mutator is offered for the selected mod.', 'Every installed mutator is up to date.'];
const page = more => ({ tab: 0, updates: 0, selected: -1, row: [], nmods: (more.row || []).length, empty: '', mutempty: MUT_EMPTY[more.tab || 0],
  title: '', meta: '', summary: '', note: '', opt: [], held: '', update_all: 0, ...more });

const SHORT = 'Total Mayhem rebalances every unit of both sides and adds several hundred of its own, from cheap scouts to walking fortresses.';
const LONG = SHORT + ' Economies run larger and battles run longer than the original game allows, so a skirmish that took half an hour can '
  + 'hold an evening. It keeps the campaign maps playable and adds its own. A game of it with a stock player is refused.';

const MANAGE = {
  tab: 0, updates: 2, selected: 1,
  row: [row('Total Annihilation (Base Game Folder)', 'Version 3.1c', BADGE.NONE, '', ACT.NONE),
        row('Total Mayhem', 'Version 8.1', BADGE.UPDATE, 'Update Available', ACT.ACTIVATE),
        row('ProTA', 'Version 4.6', BADGE.NONE, '', ACT.ACTIVATE),
        row('TA Twilight', 'Needs the managed patch', BADGE.CONFLICT, 'Conflict', ACT.NONE),
        row('Escalation', 'Not installed', BADGE.GREY, 'Absent', ACT.NONE)],
  title: 'Total Mayhem', meta: 'By its authors, version 8.1', summary: SHORT,
  note: 'Confirm restarts the game with this mod.',
  opt: [opt('Resource snapping radius', '3'), opt('Quick Build', 'On'), opt('Mega map wheel', 'Wheel')],
};
const MUTATORS = {
  tab: 0, updates: 1, selected: 3,
  nmods: 2,
  row: [row('Total Annihilation (Base Game Folder)', 'Version 3.1c', BADGE.NONE, '', ACT.ACTIVATE),
        row('Total Mayhem', 'Version 8.1', BADGE.NONE, '', ACT.NONE),
        row('Commander skins', 'Mutator, version 1.2', BADGE.NONE, '', ACT.CHECK_ON),
        row('Old commander', 'Mutator, version 0.9', BADGE.GREY, 'Stale', ACT.NONE),
        row('Other skins', 'Mutator, version 2.0', BADGE.CONFLICT, 'Conflict', ACT.NONE),
        row('Quieter guns', 'Mutator, version 1.0', BADGE.NONE, '', ACT.CHECK)],
  title: 'Old commander', meta: 'By its author, version 0.9', summary: 'A plainer commander for both sides.',
  note: 'Needs an update for Total Mayhem: objects3d\\armcom.3do differs from the file it was built on.',
};
const EXPLORE = {
  tab: 1, updates: 0, selected: 2,
  row: [row('ProTA', 'Version 4.6, 180 MB', BADGE.NONE, '', ACT.INSTALL),
        row('TA Zero', 'Downloading, 64 of 210 MB', BADGE.NONE, '', ACT.BUSY, 305),
        row('TA Twilight', 'Version 2.1, 340 MB', BADGE.GREY, 'Failed', ACT.INSTALL),
        row('Escalation', 'Unpacking', BADGE.NONE, '', ACT.BUSY, -1),
        row('Total Mayhem', 'Installed', BADGE.ACTIVE, 'Installed', ACT.NONE)],
  title: 'TA Twilight', meta: 'By its authors, version 2.1', summary: 'A new side and a long campaign for it, built on the original game.',
  note: 'The download stopped: the file did not match its hash. Nothing was changed; press Install to try again.',
};
const UPDATES = {
  tab: 2, updates: 3, selected: 0,
  row: [row('Total Mayhem', '8.1 to 8.2', BADGE.UPDATE, 'Update Available', ACT.UPDATE),
        row('ProTA', '4.6 to 4.7', BADGE.UPDATE, 'Update Available', ACT.UPDATE),
        row('TA Zero', '1.2 to 1.3, downloading', BADGE.UPDATE, 'Update Available', ACT.BUSY, 720)],
  title: 'Total Mayhem', meta: 'Version 8.2', summary: 'Balance changes to the air units and three new maps. Your saved options are kept.',
  update_all: 1,
};
const EMPTY = { tab: 1, updates: 0, selected: -1, row: [], empty: 'No mods to show. The catalog could not be read; check your connection and open this screen again.' };
const SCROLLS = {
  tab: 0, updates: 0, selected: 0,
  row: [row('Total Mayhem', 'Version 8.1', BADGE.NONE, '', ACT.NONE)],
  title: 'Total Mayhem', meta: 'By its authors', summary: LONG, note: 'Confirm restarts the game with this mod.',
  opt: [opt('Resource snapping radius', '3'), opt('Quick Build', 'Off', { locked: 1, reason: 'This mod does not allow it.' })],
};
/* ---- the showcase look: a mod's own pictures, its authors, its website and its text, for the mods that have one ----
   The text is the catalog's (mods/<id>.json `show`, carried into mods/catalog.json by tools/modpack/modpack.py), as the game
   reads it. The pictures are the kit's whole parts logo_<id>, banner_<id> and backdrop_<id> (tools/mods/genparts.py), packed in
   the DLL like every other part; nothing is read from the web. */
const CATALOG = await fetch('../../../mods/catalog.json').then(r => r.json());
/* tagpu_modsui.c's MODSSHOW from a catalog entry: its id, which names its pictures, its name for a missing logo, its version */
const showOf = id => { const e = CATALOG.mods.find(m => m.id === id); return { id, name: e.name, version: `Version ${e.version}`, ...e.show }; };
const SHOW = { mayhem: showOf('mayhem'), prota: showOf('prota'), escalation: showOf('escalation') };
const PLAY = [opt('Resource snapping radius', '3'), opt('Quick Build', 'On'), opt('Mega map wheel', 'Wheel')];
const SHOWCASE_MANAGE = {
  tab: 0, updates: 0, selected: 1, show: SHOW.mayhem, note: 'Total Mayhem runs now.',
  row: [row('Total Annihilation (Base Game Folder)', 'Version 3.1c', BADGE.NONE, '', ACT.ACTIVATE),
        row('Total Mayhem', 'Version 11.3.0', BADGE.NONE, '', ACT.NONE)],
  opt: PLAY,
};
const SHOWCASE_EXPLORE = {
  tab: 1, updates: 0, selected: 0, show: SHOW.prota,
  row: [row('ProTA', 'Version 4.8, 6 MB', BADGE.NONE, '', ACT.INSTALL)],
  opt: PLAY,
};
/* a mod whose catalog entry forbids both play options: each row locked, with the entry's reason */
const SHOWCASE_LOCKED = {
  tab: 1, updates: 0, selected: 0, show: SHOW.escalation,
  row: [row('Escalation', 'Version 10.2.0, 160 MB', BADGE.NONE, '', ACT.INSTALL)],
  opt: [opt('Resource snapping radius', '0', { locked: 1, reason: 'Escalation does not allow it' }),
        opt('Quick Build', 'Off', { locked: 1, reason: 'Escalation does not allow it' })],
};
const W = (n, broken) => Array.from({ length: n }, (_, i) => broken && i % 2 && i < n - 1 ? ' ' : 'W').join('');
/* tagpu_modslay.c `fullest`: every array full, every text as long as its array holds, a word that cannot break or the most lines */
const fullest = (broken, locked) => ({
  tab: 2, updates: 999, selected: 0, update_all: 1,
  row: Array.from({ length: 16 }, (_, i) => row(W(47, broken), W(47, broken), 1 + i % 4, W(23, broken), 1 + i % 5, 500)),
  /* every row a mutator with the mods' line at its longest, or all locked every row a mod with the mutators' */
  nmods: locked ? 16 : 0, empty: W(119, broken), mutempty: W(119, broken),
  title: W(47, broken), meta: W(119, broken), summary: W(399, broken), note: W(199, broken),
  opt: Array.from({ length: 8 }, () => opt(W(47, broken), W(15, broken), { reason: W(119, broken), locked: +locked })),
});
const STATES = {
  manage: ['Manage: a selected mod and its play options', MANAGE],
  mutators: ['Manage: a base mod with its mutators, one stale', MUTATORS],
  explore: ['Explore: an Install, a busy row, a failure note', EXPLORE],
  updates: ['Updates: a count and Update all', UPDATES],
  empty: ['An empty list', EMPTY],
  long: ['A long summary, a locked option', SCROLLS],
  showcase_mayhem: ['Showcase: Total Mayhem, installed and running', SHOWCASE_MANAGE],
  showcase_prota: ['Showcase: ProTA, to install from Explore', SHOWCASE_EXPLORE],
  showcase_escalation: ['Showcase: Escalation, its banner, ground and bars, its options locked', SHOWCASE_LOCKED],
  fullest: ['The fullest page, words that cannot break', fullest(false, false)],
  fullest_broken: ['The fullest page, the most lines', fullest(true, false)],
  fullest_locked: ['The fullest page, all locked', fullest(false, true)],
  demo: ['Live demo: every control works', null],
};

/* ---- THE LIVE DEMO: tagpu_modsui.c's model played in the page, every control acting on its release as the game's do ----
   The rows, the pane and the footer are built by the game's rules (build_rows, build_pane, build_footer); the catalog's two
   hosted mods are real entries, the mutators are made up to show their rows. An install only pretends: it downloads nothing. */
/* The game folder is listed as what it holds, never as a folder: the original game as "Total Annihilation", a mod the
   catalog knows as that mod (its showcase and its options), anything else as "Unknown mod", its row and its pane's title marked
   BASE so the player sees which entry is the game folder. The header's switch picks which. */
const FOLDER = 'folder', BASE = ' (Base Game Folder)';
function folderAs(kind) {
  if (kind === 'mayhem') { const e = CATALOG.mods.find(m => m.id === 'mayhem'), v = '11.2.0';
    return { name: e.name, version: v, meta: e.author, summary: e.summary, show: showOf('mayhem'), opts: e.options }; }
  if (kind === 'unknown') return { name: 'Unknown mod', version: '', meta: '',
    summary: 'The game folder holds a mod Impure does not know. It runs as the folder has it.' };
  return { name: 'Total Annihilation', version: '3.1c', meta: 'Cavedog Entertainment', summary: 'The original game, as the game folder holds it.' };
}
/* the folder's version is what its menu showed, so it is known only while the folder's own game runs (folder_identity) */
const folderVersion = () => D.running === FOLDER ? D.folder.version : '';
const folderDetail = () => folderVersion() ? `Version ${folderVersion()}` : D.folderKind === 'unknown' ? 'Not in the catalog' : 'In the game folder';
function folderPane() {
  const v = folderVersion(), f = D.folder;
  const p = { title: f.name + BASE, meta: D.folderKind === 'retail' && v ? `${f.meta}, version ${v}` : f.meta, summary: f.summary };
  if (f.show) p.show = { ...f.show, version: v ? `Version ${v}` : '' };
  return p;
}
const NOT_INSTALLED_NOTE = 'The download stopped: the file did not match its hash. Nothing was changed; press Install to try again.';
const D = {};
function demoReset(kind = D.folderKind || 'retail') {
  const mod = id => { const e = CATALOG.mods.find(m => m.id === id);
    return { id, name: e.name, author: e.author, version: e.version, summary: e.summary, opts: e.options, show: e.show ? showOf(id) : null,
      offered: !!e.base_url, installed: '', ready: false, failed: '' }; };
  /* a folder that is Total Mayhem takes Mayhem's mutators, and no managed copy of it is installed beside it */
  const mbase = kind === 'mayhem' ? FOLDER : 'mayhem';
  const mut = (id, name, version, summary, more) => ({ id, name, author: 'Its author', version, summary, mutator: true, base: mbase,
    offered: true, installed: '', ready: false, failed: '', on: false, files: [], ...more, started: !!more?.on });
  Object.assign(D, {
    folderKind: kind, folder: folderAs(kind), running: FOLDER, chosen: FOLDER, tab: 0, sel: [FOLDER, null, null], note: '',
    queue: [], active: null, phase: '', done: 0, total: 0, failNext: false, screen: 'open',
    mods: [{ ...mod('mayhem'), installed: kind === 'mayhem' ? '' : '11.2.0' }, mod('prota'),
      mut('skins', 'Commander skins', '1.2', 'New paint for both commanders.', { installed: '1.2', on: true, files: ['objects3d\\armcom.3do'] }),
      mut('oldcom', 'Old commander', '0.9', 'A plainer commander for both sides.', { installed: '0.9', stale: 'objects3d\\armcom.3do' }),
      mut('otherskins', 'Other skins', '2.0', 'Another paint for the commanders.', { installed: '2.0', files: ['objects3d\\armcom.3do'] }),
      mut('quiet', 'Quieter guns', '1.0', 'Softer weapon sounds for every unit.')],
  });
}
const dm = id => D.mods.find(e => e.id === id);
const dname = m => m === FOLDER ? D.folder.name : dm(m).name;
const have = e => !!(e.installed || e.ready);
const hasUpdate = e => !!e.installed && e.installed !== e.version && !e.ready && e.offered;
const busy = () => !!D.active || D.queue.length > 0;
/* a mutator's verdict (tagpu_modsui.c verdict): stale, a file another one that is on also carries, or fit */
const clash = (a, b) => a.files.find(f => b.files.includes(f));
/* what the mount takes, in the list's order: a mutator that is on, installed and fit, unless one taken before it shares a file (walk_taken) */
function taken(e) {
  if (!e.mutator || !e.on || !have(e) || e.stale) return false;
  for (const o of D.mods) { if (o === e) return true; if (o.base === e.base && clash(e, o) && taken(o)) return false; }
  return false;
}
/* one that is on gives way only to what was taken before it, one that is off to anything taken */
function verdict(e) {
  if (e.stale) return ['stale', `Needs an update for ${dname(e.base)}: ${e.stale} differs from the file it was built on.`];
  const at = D.mods.indexOf(e);
  for (const [k, o] of D.mods.entries()) {
    if (o === e || o.base !== e.base || (e.on && k > at) || !taken(o)) continue;
    const f = clash(e, o);
    if (f) return ['clash', `${f} is also ${o.name}'s. Only one of them can be on.`];
  }
  return ['ok', ''];
}
const PHASE = { download: 'Downloading', check: 'Checking the download', unpack: 'Unpacking' };
function progress(r, e) {
  if (D.active === e.id) { r.act = ACT.BUSY; r.progress = D.total ? Math.min(1000, Math.round(D.done / D.total * 1000)) : -1; r.detail = PHASE[D.phase]; }
  else if (D.queue.includes(e.id)) { r.act = ACT.BUSY; r.progress = -1; r.detail = 'Waiting'; }
  return r;
}
/* a mod row's control on Manage: Activate on every mod but the one that runs, and none while an install runs, since
   activating restarts the game */
const activate = m => m === D.running || busy() ? ACT.NONE : ACT.ACTIVATE;
function demoRows() {
  const rows = [], mods = [];
  const add = (m, r) => { rows.push(r); mods.push(m); return r; };
  const mutatorsOf = base => { for (const e of D.mods) if (e.mutator && e.base === base && have(e)) {
    const [v] = verdict(e), r = row(e.name, `Mutator, version ${e.ready ? e.version : e.installed}`, BADGE.NONE, '',
      e.on ? ACT.CHECK_ON : v === 'ok' ? ACT.CHECK : ACT.NONE);
    if (v === 'stale') Object.assign(r, { badge: BADGE.GREY, badge_text: 'Stale' });
    if (v === 'clash') Object.assign(r, { badge: BADGE.CONFLICT, badge_text: 'Conflict' });
    add(e.id, progress(r, e));
  } };
  if (D.tab === 0) {
    add(FOLDER, row(D.folder.name + BASE, folderDetail(), BADGE.NONE, '', activate(FOLDER)));
  }
  for (const e of D.mods) {
    if (e.mutator) continue;
    if (D.tab === 0 && have(e)) {
      const r = row(e.name, `Version ${e.ready ? e.version : e.installed}`, BADGE.NONE, '', activate(e.id));
      if (hasUpdate(e)) Object.assign(r, { badge: BADGE.UPDATE, badge_text: 'Update Available' });
      add(e.id, progress(r, e));
    } else if (D.tab === 1 && !have(e) && e.offered) add(e.id, progress(row(e.name, `Version ${e.version}`, BADGE.NONE, '', ACT.INSTALL), e));
    else if (D.tab === 2 && hasUpdate(e)) add(e.id, progress(row(e.name, `${e.installed}, now ${e.version}`, BADGE.UPDATE, 'Update Available', ACT.UPDATE), e));
  }
  if (D.tab === 0) mutatorsOf(D.chosen);
  for (const e of D.mods) {
    if (!e.mutator) continue;
    if (D.tab === 1 && !have(e) && e.offered && e.base === D.chosen) add(e.id, progress(row(e.name, `For ${dname(e.base)}`, BADGE.NONE, '', ACT.INSTALL), e));
    else if (D.tab === 2 && hasUpdate(e)) add(e.id, progress(row(e.name, `${e.installed}, now ${e.version}`, BADGE.UPDATE, 'Update Available', ACT.UPDATE), e));
    else if (D.tab === 2 && have(e) && e.stale) add(e.id, progress(row(e.name, `Needs an update for ${dname(e.base)}`, BADGE.GREY, 'Stale', ACT.NONE), e));
  }
  return { rows, mods, nmods: mods.filter(m => m === FOLDER || !dm(m).mutator).length };
}
/* a mod's play options, as its catalog entry decides them (build_options); the game folder's only while its own game runs,
   as the mod it holds does, the defaults else (rules_of) */
function demoOpts(m) {
  const e = m === FOLDER ? D.folder : dm(m);
  if (e.mutator || (m === FOLDER && D.running !== FOLDER)) return [];
  if (!e.opts) return PLAY;
  const r = e.opts.resource_snapping, q = e.opts.quick_build, w = e.opts.mega_map_wheel;
  const lock = o => o.allowed ? {} : { locked: 1, reason: o.reason };
  return [opt('Resource snapping radius', String(r.allowed ? r.default : 0), lock(r)),
          opt('Quick Build', q.allowed && q.default ? 'On' : 'Off', lock(q)),
          opt('Mega map wheel', w.default === 'wheel' ? 'Wheel' : 'Ctrl+wheel', lock(w))];
}
let DEMO_ROWS = [];
function demoPage() {
  const { rows, mods, nmods } = demoRows(), m = D.sel[D.tab];
  DEMO_ROWS = mods;
  const p = { tab: D.tab, row: rows, nmods, selected: mods.indexOf(m), opt: [], note: '',
    updates: D.mods.filter(e => hasUpdate(e) || (e.mutator && have(e) && e.stale)).length,
    empty: ['', 'Every mod Impure offers is installed.', 'Every installed mod is up to date.'][D.tab], mutempty: MUT_EMPTY[D.tab] };
  if (p.selected < 0) p.note = D.note;
  else if (m === FOLDER) Object.assign(p, folderPane());
  else {
    const e = dm(m);
    Object.assign(p, { title: e.name, meta: `${e.author}, version ${e.version}`, summary: e.summary });
    if (e.show) p.show = e.show;
    if (e.failed) p.note = e.failed; else if (e.ready) p.note = 'Installed. It takes effect when the game next starts.';
    /* a mutator switched for the mod that runs waits for the game's next start, as an installed update does */
    if (e.mutator && !e.failed) { const [v, why] = verdict(e); p.note = v !== 'ok' ? why
      : e.base === D.running && e.on !== e.started ? 'It takes effect when the game next starts.' : p.note; }
  }
  if (p.selected >= 0) { if (D.note) p.note = D.note; p.opt = demoOpts(m); }
  if (D.tab === 2 && !busy() && D.mods.some(hasUpdate)) p.update_all = 1;
  return p;
}
/* an install pretends to download, check and unpack, a tick a tenth of a second; the queue runs one at a time */
let PUMP = 0;
function queueInstall(id) {
  const e = dm(id);
  if (D.active === id || D.queue.includes(id)) return;
  e.failed = '';
  D.queue.push(id);
  if (!PUMP) PUMP = setInterval(tick, 100);
}
function tick() {
  if (!D.active) {
    if (!D.queue.length) { clearInterval(PUMP); PUMP = 0; return render(); }
    D.active = D.queue.shift(); D.phase = 'download'; D.done = 0; D.total = 40;
  }
  const e = dm(D.active);
  D.done++;
  if (D.phase === 'download' && D.done >= D.total) {
    if (D.failNext) { D.failNext = false; $('#fail').checked = false; e.failed = NOT_INSTALLED_NOTE; D.active = null; }
    else { D.phase = 'check'; D.done = 0; D.total = 0; }
  } else if (D.phase === 'check' && D.done > 8) { D.phase = 'unpack'; D.done = 0; }
  else if (D.phase === 'unpack' && D.done > 12) { e.ready = true; D.active = null; }
  render();
}
function demoAct(key) {
  const [k, n] = key.split(':'), i = +n;
  if (k === 'tab') { D.tab = i; D.note = ''; for (const s of ['#list', '#detail']) $(s).scrollTop = 0; }
  else if (k === 'row') {
    const m = DEMO_ROWS[i]; D.sel[D.tab] = m; D.note = '';
    /* on Manage a mod selected shows its mutators; a mutator selected leaves it */
    if (D.tab === 0 && (m === FOLDER || !dm(m).mutator)) D.chosen = m;
  }
  else if (k === 'act') {
    const m = DEMO_ROWS[i]; D.sel[D.tab] = m; D.note = '';
    if (D.tab !== 0) queueInstall(m);
    else if (m === FOLDER || !dm(m).mutator) { D.chosen = m; restart(m); return; }
    else if (m !== FOLDER && dm(m).mutator) { const e = dm(m); e.on = !e.on; }
  }
  else if (k === 'updateall') D.mods.filter(hasUpdate).forEach(e => queueInstall(e.id));
  else if (k === 'back' || k === 'close') D.screen = 'menu';
  /* the screen opens on the mod that runs: a mod selected and not applied is forgotten when it closes */
  else if (k === 'open') { D.screen = 'open'; D.tab = 0; D.chosen = D.running; D.sel = [D.running, null, null]; }
  render();
}
/* Activate: the game saves the choice, starts itself again on mod `m` and comes back to its main menu */
function restart(m) {
  D.chosen = m;
  D.screen = 'restarting'; $('#menu .mm').textContent = `Restarting with ${dname(m)}...`; render();
  setTimeout(() => {
    D.running = m; D.note = '';
    for (const e of D.mods) e.started = e.on;
    for (const e of D.mods) if (e.ready) { e.installed = e.version; e.ready = false; }
    D.screen = 'menu'; render();
  }, 1800);
}
demoReset();

/* ---- the state, from the URL ---- */
const RES = [...$('#res').options].map(o => o.value);
const S = { res: '1920x1080', state: 'demo', held: '' };
{ const q = new URLSearchParams(location.search);
  if (RES.includes(q.get('res'))) S.res = q.get('res');
  if (q.get('state') in STATES) S.state = q.get('state');
  if (q.get('held')) S.held = q.get('held'); }
const P = () => page(S.state === 'demo' ? demoPage() : STATES[S.state][1]);
function syncURL() {
  const q = new URLSearchParams({ res: S.res, state: S.state });
  if (S.held) q.set('held', S.held);
  history.replaceState(null, '', '?' + q);
}

/* ---- the frame: the resolution fitted into the browser at its own aspect; G.k is the resolution's pixels a CSS pixel ---- */
const frame = $('#frame'), G = { k: 1, gh: 720 };
function layout() {
  const dpr = window.devicePixelRatio || 1;
  const vw = document.documentElement.clientWidth - 34, vh = Math.max(240, innerHeight - $('#controls').offsetHeight - 50);
  let gw, gh, cw, ch;
  if (S.res === 'fit') { cw = vw; ch = vh; gw = Math.round(cw * dpr); gh = Math.round(ch * dpr); }
  else { [gw, gh] = S.res.split('x').map(Number); const k = Math.min(vw / gw, vh / gh); cw = Math.floor(gw * k); ch = Math.floor(gh * k); }
  G.gh = gh; G.k = gw / cw;
  frame.style.width = cw + 'px'; frame.style.height = ch + 'px';
  frame.style.setProperty('--u', ch / 720 + 'px');
  fitBackdrops();
  fitPages();
}

/* ---- the screen: each rule's boxes, in tagpu_modslay.c's order ---- */
const on = (key, p) => key === p.held ? ' on' : '';
const tabs = p => TAB.map((t, i) => {
  const key = `tab:${i}`, label = i === 2 && p.updates > 0 ? `${t} (${p.updates})` : t;
  return `<button class="tab${on(key, p)}" data-key="${key}" data-part="${i === p.tab && key !== p.held ? 'tab_selected' : 'tab'}">${esc(label)}</button>`;
}).join('');
const button = (cls, key, label, p) => `<button class="${cls}${key ? on(key, p) : ''}" ${key ? `data-key="${key}"` : ''} data-part="button">${esc(label)}</button>`;
const text2 = (a, b, ca, cb) => `<div class="t">${a ? `<div class="${ca}">${esc(a)}</div>` : ''}${b ? `<div class="${cb}">${esc(b)}</div>` : ''}</div>`;

function action(r, i, p) {
  const key = `act:${i}`;
  switch (r.act) {
    case ACT.RADIO: case ACT.RADIO_ON:
      return `<i class="radio" data-key="${key}" data-part="${r.act === ACT.RADIO_ON || key === p.held ? 'radio_on' : 'radio_off'}"></i>`;
    case ACT.CHECK: case ACT.CHECK_ON:
      return `<i class="radio" data-key="${key}" data-part="${r.act === ACT.CHECK_ON || key === p.held ? 'check_on' : 'check_off'}"></i>`;
    case ACT.INSTALL: return button('ab', key, 'Install', p);
    case ACT.UPDATE: return button('ab', key, 'Update', p);
    case ACT.ACTIVATE: return button('ab', key, 'Activate', p);
    case ACT.BUSY:
      return r.progress >= 0 ? `<i class="track" data-part="progress_track"><i class="fill" data-part="progress_fill" style="width:calc((100% - 2 * var(--w-progress-inset) * var(--u)) * ${r.progress / 1000})"></i></i>` : '';
    default: return '';
  }
}
const listRow = (r, i, p) => `<div class="lrow${i === p.selected || `row:${i}` === p.held ? ' sel' : ''}" data-key="row:${i}" data-part="row">`
  + text2(r.name, r.detail, 'n', 'd')
  + (r.badge ? `<div class="bg" data-part="${BADGE_PART[r.badge]}">${esc(r.badge_text)}</div>` : '')
  + `<div class="act">${action(r, i, p)}</div></div>`;

/* A play option: the mod decides it, so the row shows its value and takes no click; nothing on this screen is a game setting.
   A locked row's disc lies over the space .sp keeps for it. */
function optRow(o) {
  const inner = (o.locked ? '<span class="sp"></span>' : '') + text2(o.label, o.locked ? o.reason : '', 'l', 'r')
    + `<div class="ctl"><div class="v">${esc(o.value)}</div></div>`;
  const row = `<div class="opt" data-part="row">${inner}</div>`;
  return o.locked ? `<div class="lockrow">${row}<i class="lock"></i></div>` : row;
}
/* THE SHOWCASE (tagpu_modslay.c show_rows), the kit's pictures sized by their own shape:
   the logo as large as fits layout.json `show_logo.w` percent of the pane (`hero_w` over a backdrop) and `show_logo.h` units high, centred,
   or left-aligned over a backdrop; under it the version and authors and the website, whose click opens the player's browser;
   a backdrop filling the head behind those, as CSS background-size cover anchored at its right (fitBackdrops); the rule; a
   banner the pane's width; then the text's blocks. A mod without a logo opens on its banner, which carries its name, or else
   shows its name as the pane's title.
   A mod's page_<id> is the ground of the whole pane, the picture the pane's width repeated down it (fitPages); its bar_<id>
   is the rule, and the glow each section's heading sits on, stretched to layout.json `show_bar`. */
const has = n => !!(KIT && KIT.parts[n]);
/* a heading on a mod's bar, in the screen's heading style */
const barHead = (bar, text) => `<div class="bsec"><i class="bbar" data-part="${bar}"></i><span class="bh">${esc(text)}</span></div>`;
const aspect = n => KIT.img[n].naturalWidth / KIT.img[n].naturalHeight;
function showcase(m) {
  const logo = `logo_${m.id}`, back = `backdrop_${m.id}`, banner = `banner_${m.id}`, bar = `bar_${m.id}`, hero = has(back), c = hero ? '' : ' c';
  const top = !has(logo) && has(banner), barred = has(bar);
  let links = 0;
  const link = (url, text) => `<a class="lnk" href="${url}" target="_blank" rel="noopener" data-key="link:${links++}">${esc(text)}</a>`;
  const head = (has(logo)
      ? `<div class="logo"><i data-part="${logo}" style="aspect-ratio: ${aspect(logo)}; width: min(${hero ? 'var(--w-show_logo-hero_w)' : 'var(--w-show_logo-w)'} * 1%, `
        + `var(--w-show_logo-h) * var(--u) * ${aspect(logo)})"></i></div>`
      : top ? `<div class="banner top"><i data-part="${banner}" style="aspect-ratio: ${aspect(banner)}"></i></div>`
      : `<h2 class="pt">${esc(m.name)}</h2>`)
    + `<div class="pa m${c}">${esc(m.version)} · ${esc(m.by)}</div>`
    + `<div class="pa m${c}">${link(m.site, new URL(m.site).host)}</div>`;
  return (hero ? `<div class="hero"><i class="bd" data-part="${back}" data-aspect="${aspect(back)}"></i>${head}</div>` : head)
    + (barred ? `<div class="brule"><i data-part="${bar}"></i></div>` : `<div class="rule"></div>`)
    + (has(banner) && !top ? `<div class="banner"><i data-part="${banner}" style="aspect-ratio: ${aspect(banner)}"></i></div>` : '')
    + m.about.map(b => typeof b === 'string' ? `<div class="pa s">${esc(b)}</div>`
      : b.section && barred ? barHead(bar, b.section)
      : b.section ? `<div class="pa s sec">${esc(b.section)}</div>`
      : b.list ? `<div class="pa s lst" style="--cols: ${b.cols || 1}; --rows: ${Math.ceil(b.list.length / (b.cols || 1))}">`
        + b.list.map(x => `<div class="li"><i class="bul" data-part="i_dot"></i>${esc(x)}</div>`).join('') + '</div>'
      : b.link ? `<div class="pa s">${esc(b.link[0])}${link(b.link[1], b.link[1].replace(/^https:\/\//, ''))}</div>` : '').join('');
}
/* a backdrop covers its head, its right edge on the head's and its middle on the head's middle */
function fitBackdrops() {
  for (const e of document.querySelectorAll('#detail .bd')) {
    /* the head's exact box, not clientWidth's whole pixels: the game sizes the picture from the same lengths */
    const r = e.parentElement.getBoundingClientRect(), w = r.width, hh = r.height, a = +e.dataset.aspect, s = Math.max(w / a, hh);
    Object.assign(e.style, { width: `${s * a}px`, height: `${s}px`, left: `${w - s * a}px`, top: `${(hh - s) / 2}px` });
  }
}
/* a page covers the pane from its top to the end of its text or the pane's foot, whichever is lower: as many copies of the
   picture as that takes, each the pane's width high by the picture's own shape, the last cut at the foot */
function fitPages() {
  for (const e of document.querySelectorAll('#detail .page')) {
    const t = e.querySelector('.tiles'), w = e.getBoundingClientRect().width, a = +t.dataset.aspect, h = w / a;
    const n = Math.max(1, Math.ceil(e.getBoundingClientRect().height / h));
    if (t.children.length !== n) t.innerHTML = Array.from({ length: n }, () => `<i data-part="${t.dataset.tile}"></i>`).join('');
    for (const i of t.children) Object.assign(i.style, { width: `${w}px`, height: `${h}px` });
  }
}
function detail(p) {
  let h = '';
  if (p.show) {
    const body = showcase(p.show) + (p.note ? `<div class="pa nt">${esc(p.note)}</div>` : '')
      + (p.opt.length ? (has(`bar_${p.show.id}`) ? barHead(`bar_${p.show.id}`, 'Play options') : `<div class="hdr">Play options</div>`) + p.opt.map(optRow).join('') : '');
    const pg = `page_${p.show.id}`;
    return has(pg) ? `<div class="page"><div class="tiles" data-tile="${pg}" data-aspect="${aspect(pg)}"></div>${body}</div>` : body;
  }
  if (p.title) h += `<h2 class="pt">${esc(p.title)}</h2>`;
  if (p.meta) h += `<div class="pa m">${esc(p.meta)}</div>`;
  if (p.summary) h += `<div class="pa s">${esc(p.summary)}</div>`;
  if (p.note) h += `<div class="pa nt">${esc(p.note)}</div>`;
  if (p.opt.length) h += `<div class="hdr">Play options</div>` + p.opt.map(optRow).join('');
  return h;
}
/* the footer: Back, and on Updates its Update all; a mod starts from its row's Activate */
const foot = p => button('fb', 'back', 'Back', p) + (p.update_all ? button('fb right', 'updateall', 'Update all', p) : '');

/* each part's markup replaced only when it changes, so a held control and a scroll survive a demo's progress ticks */
const put = (el, h) => { if (el._h !== h) { el.innerHTML = h; el._h = h; } };
function render() {
  const p = P();
  p.held = S.held;
  const demo = S.state === 'demo';
  document.body.classList.toggle('demo', demo);
  $('#win').hidden = demo && D.screen !== 'open';
  $('#menu').hidden = !demo || D.screen === 'open';
  if (demo) { $('#menu .run').textContent = `Running: ${dname(D.running)}`; $('#menu').classList.toggle('restarting', D.screen === 'restarting'); }
  $('#wx').classList.toggle('on', p.held === 'close');
  $('#menu .mb').classList.toggle('on', p.held === 'open');
  put($('#tabs'), tabs(p));
  /* the list's two sections (tagpu_modslay.c list_rows): a header, then the rows, or the line saying there are none */
  const section = (title, i0, i1, none) => `<div class="hdr">${title}</div>`
    + (i1 > i0 ? p.row.slice(i0, i1).map((r, j) => listRow(r, i0 + j, p)).join('') : none ? `<div class="empty">${esc(none)}</div>` : '');
  put($('#list'), section('Mods', 0, p.nmods, p.empty) + section('Mutators', p.nmods, p.row.length, p.mutempty));
  put($('#detail'), detail(p));
  fitBackdrops();
  fitPages();
  put($('#foot'), foot(p));
}

/* ---- text: the elements of each text role (uikit.js roleStyles) ---- */
const ROLE = {
  window_title: ['#win .wt'], tab: ['#win .tab'], name: ['#win .n'], detail: ['#win .d'], act: ['#win .ab'], badge: ['#win .bg'],
  empty: ['#win .empty'], pane_title: ['#win .pt'], meta: ['#win .m'], summary: ['#win .s'], note: ['#win .nt'], header: ['#win .hdr', '#win .bh'],
  option: ['#win .l'], reason: ['#win .r'], value: ['#win .v'], footer: ['#win .fb'],
};
UIKit.layoutVars(frame, LAY);
let KIT = null;
const STYLES = fetch(ART + 'hud/layout.json').then(r => r.json()).then(L => UIKit.roleStyles(ROLE, LAY.roles, L.styles));

/* ---- the controls strip, and what a click says ---- */
$('#state').innerHTML = Object.entries(STATES).map(([k, [t]]) => `<option value="${k}">${esc(t)}</option>`).join('');
$('#state').value = S.state; $('#state').onchange = e => { S.state = e.target.value; render(); syncURL(); };
$('#res').value = S.res; $('#res').onchange = e => { S.res = e.target.value; layout(); syncURL(); };
$('#held').value = S.held; $('#held').onchange = e => { S.held = e.target.value.trim(); render(); syncURL(); };
frame.addEventListener('click', e => { const k = e.target.closest('[data-key]'); $('#last').textContent = k ? `clicked ${k.dataset.key}` : ''; });
/* the demo: a press holds its control down, and the release on the same control acts, as the game's input does (press, act) */
const keyAt = e => document.elementFromPoint(e.clientX, e.clientY)?.closest('#frame [data-key]')?.dataset.key || '';
frame.addEventListener('pointerdown', e => {
  if (S.state !== 'demo' || e.button !== 0) return;
  const k = keyAt(e); if (!k || k.startsWith('link:')) return;
  S.held = k; render();
});
window.addEventListener('pointerup', e => {
  if (S.state !== 'demo' || !S.held) return;
  const k = S.held; S.held = '';
  if (keyAt(e) === k) demoAct(k); else render();
});
$('#fail').onchange = e => { D.failNext = e.target.checked; };
$('#reset').onclick = () => { clearInterval(PUMP); PUMP = 0; demoReset(); $('#fail').checked = false; render(); };
$('#folder').onchange = e => { clearInterval(PUMP); PUMP = 0; demoReset(e.target.value); $('#fail').checked = false; render(); };
window.addEventListener('resize', layout);

layout();
KIT = await UIKit.loadKit(ART + 'wiki/kit/');
render();
await STYLES;
(function loop() { UIKit.paintParts(KIT, 'kit', G.gh / 720, G.k); requestAnimationFrame(loop); })();

/* for scripted checks: the page as drawn, in MODSPAGE's fields; set() changes the state and draws it */
window.ModsPage = { state: S, page: P, set(k, v) { S[k] = v; render(); }, ready: true };
})();
