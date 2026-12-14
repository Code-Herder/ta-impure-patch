/* weapons.js -- the unit panel's Weapons section (wiki.js techPanel): each weapon a card of what its TDF section says,
   read into the figures and traits a player can use; then the slots that never fire, and the unit's death explosions.
   The game draws the same (tagpu_wikilay.c `unit_weapons`), rule for rule: every text is one of the window's roles
   (wiki.js ROLE), every box a solid or a 1 px frame.

   The data is the pack's (tools/wiki/gfx.py tech_weapons; the game's load, tagpu_wikiasset.c, is its twin): each weapon
   of a unit carries `tdf`, every key of its section lowered, `vs`, its [DAMAGE] section's keys other than `default` (a
   unit's name lowered: the damage dealt to it), and `slot`, its FBI slot (Weapon1..3 is 0..2). A unit carries `death`
   (its ExplodeAs and SelfDestructAs weapons), `badtarget` (BadTargetCategory, then WPri_, WSec_ and
   WTer_BadTargetCategory), `armour` (DamageModifier) and `aims`, whether its script has AimPrimary, AimSecondary and
   AimTertiary (null: no script).

   A SLOT THAT NEVER FIRES is the engine's rule, read from facts the mod's own files hold (gfx.py AIM_SCRIPTS, the
   addresses there; DISASSEMBLED 2026-12-09): a turret or vlaunch slot fires only once its Aim script has returned
   nonzero, and the unit's script lacking that script answers 0, so the slot never fires. Mods use such slots as
   markers: an interceptor's coverage is a radius the game shows (Escalation's Range Ring, TA Zero's Minimap
   Umbrella), and nothing is ever fired from it.

   Values are read as the engine reads a TDF number: C's atoi or strtod over the value. An angle is the engine's
   65536 to a turn [INFERRED for tolerance, accuracy and sprayangle: the unit the engine's headings use].

   Runs in a page (the global WikiWeapons) and under node (module.exports). */
const WikiWeapons = (() => {
  const num = v => { const m = /^\s*([+-]?(?:\d+\.?\d*|\.\d+)(?:e[+-]?\d+)?)/i.exec(v ?? ''); return m ? +m[1] : 0; };
  const deg = v => v * 360 / 65536;
  const esc = s => String(s).replace(/[&<>"]/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' })[c]);

  /* THE TRAITS: what the weapon does, each a key of the weapon's own section, so a mod's weapon reads by the same rule
     as stock's; one label once, in this order. What nearly every weapon does is no trait: a turret (the trait is its
     absence, Fixed aim) and a chance to start fires (a figure in the details). */
  const TRAITS = [
    ['interceptor', 'Intercepts missiles'], ['paralyzer', 'Paralyses'], ['commandfire', 'Manual fire'],
    ['stockpile', 'Stockpiled'], ['toairweapon', 'Anti-air'], ['waterweapon', 'Underwater'], ['dropped', 'Dropped'],
    ['vlaunch', 'Vertical launch'], ['beamweapon', 'Beam'], ['ballistic', 'Arcs'], ['selfprop', 'Self-propelled'],
    ['guidance', 'Homing'], ['tracks', 'Homing'], ['noexplode', 'Passes through'], ['unitsonly', 'Units only'],
    ['burnblow', 'Bursts at range'], ['targetable', 'Can be shot down'],
  ];

  /* THE FIGURES of one weapon of a unit; `slot` 0..2 for Weapon1..3, -1 for a death explosion */
  function read(w, unit, slot) {
    const t = w.tdf || {}, burst = Math.max(1, num(t.burst)), reload = num(t.reloadtime), dmg = w.damage ?? null;
    const known = !!w.tdf;
    const traits = [];
    for (const [k, label] of known ? TRAITS : []) if (num(t[k]) !== 0 && !traits.includes(label)) traits.push(label);
    if (known && !num(t.turret) && !num(t.dropped) && !num(t.vlaunch) && !num(t.interceptor)) traits.push('Fixed aim');
    if (burst > 1) traits.push(`Burst ×${burst}`);
    const aimed = num(t.turret) !== 0 || num(t.vlaunch) !== 0;
    const inert = known && aimed && slot >= 0 && slot < 3 && Array.isArray(unit?.aims) && !unit.aims[slot];
    const avoid = unit && slot >= 0 ? [unit.badtarget?.[0], unit.badtarget?.[slot + 1]].filter(Boolean).join(' ') : '';
    const paralyse = num(t.paralyzer) !== 0, intercept = num(t.interceptor) !== 0;
    return {
      id: w.id, name: w.name, known, slot, paralyse, intercept, traits, inert, aim: AIM[slot],
      damage: dmg, burst, burstrate: num(t.burstrate), reload: reload || null,
      dps: !intercept && dmg != null && reload > 0 ? dmg * burst / reload : null,
      range: w.range ?? null, aoe: num(t.areaofeffect) || null, edge: t.edgeeffectiveness != null ? num(t.edgeeffectiveness) : null,
      velocity: num(t.weaponvelocity) || null, turnrate: num(t.turnrate) || null, flight: num(t.flighttime) || null,
      eshot: num(t.energypershot) || null, mshot: num(t.metalpershot) || null,
      stock: num(t.stockpile) && (num(t.metal) || num(t.energy)) ? { metal: num(t.metal), energy: num(t.energy) } : null,
      tolerance: t.tolerance != null ? deg(num(t.tolerance)) : null, accuracy: t.accuracy != null ? deg(num(t.accuracy)) : null,
      spray: t.sprayangle != null ? deg(num(t.sprayangle)) : null, coverage: num(t.coverage) || null, fire: num(t.firestarter) || null,
      vs: Object.entries(w.vs || {}).filter(([, d]) => d !== dmg).sort((a, b) => b[1] - a[1]),
      avoid: [...new Set(avoid.split(/\s+/).filter(Boolean))],
    };
  }
  const AIM = ['AimPrimary', 'AimSecondary', 'AimTertiary'];
  const all = u => (u.weapons || []).map((w, i) => read(w, u, w.slot ?? i));
  // the slots that can fire, and the markers: the slots the engine never fires from
  const weapons = u => all(u).filter(w => !w.inert);
  const markers = u => all(u).filter(w => w.inert);
  const deaths = u => [['explodeas', 'When destroyed'], ['selfdestructas', 'Self-destruct']]
    .filter(([k]) => u.death?.[k]).map(([k, what]) => ({ what, ...read(u.death[k], u, -1) }));

  /* ---- the section ---- */
  // a figure: the HUD faces have no en dash, so a missing one is U+2212 (tools/hudart/fonts.py TEXT)
  const f = (v, d = 0) => v == null ? '−' : v >= 10000 ? `${Math.round(v / 1000)}k` : (+v.toFixed(d)).toLocaleString('en');
  const sec = s => `${f(s, s < 1 ? 2 : 1)} s`;
  const slotName = w => w.slot >= 0 ? `W${w.slot + 1}` : '';
  const flagsHTML = w => w.traits.length ? `<div class="flags">${w.traits.map(t => `<span class="flag">${esc(t)}</span>`).join('')}</div>` : '';
  /* the damage it deals to particular units, most first: each unit the panel's chip labelled with that damage, in one
     row; a damage GROUP-many units share is a row of its own, the first SHOWN chips and how many more */
  const GROUP = 4, SHOWN = 6;
  function vsHTML(w, chip, has) {
    const vs = w.vs.filter(([k]) => has(k));
    if (!vs.length) return '';
    const groups = new Map();
    for (const [k, d] of vs) (groups.get(d) || groups.set(d, []).get(d)).push(k);
    const x = d => w.damage && !w.paralyse ? ` (×${+(d / w.damage).toFixed(d < w.damage ? 2 : 1)})` : w.paralyse ? ' s' : '';
    const big = [...groups].filter(([, ks]) => ks.length >= GROUP), loose = [...groups].filter(([, ks]) => ks.length < GROUP);
    const rows = big.map(([d, ks]) => `<div class="wp-vs"><span>${f(d)}${x(d)}</span><span class="wp-dim">against ${ks.length} units</span></div>`
      + `<div class="chips">${ks.slice(0, SHOWN).map(k => chip(k)).join('')}${ks.length > SHOWN ? `<span class="wp-rest">+${ks.length - SHOWN} more</span>` : ''}</div>`);
    if (loose.length) rows.push(`<div class="chips">${loose.flatMap(([d, ks]) => ks.map(k => chip(k, f(d)))).join('')}</div>`);
    return `<div class="wp-dim">${w.paralyse ? `Stun against particular units (default ${f(w.damage)} s)` : `Damage against particular units (default ${f(w.damage)})`}</div>${rows.join('')}`;
  }
  const costText = w => [w.eshot && `${f(w.eshot)} energy a shot (${f(w.eshot / (w.reload || 1))}/s)`, w.mshot && `${f(w.mshot)} metal a shot`,
    w.stock && `each shot built for ${f(w.stock.metal)} metal, ${f(w.stock.energy)} energy`].filter(Boolean).join(' · ');
  const big = w => [w.paralyse ? ['Stun', `${f(w.damage)} s`] : w.intercept ? ['Covers', f(w.coverage)] : ['Damage', f(w.damage)],
    ['DPS', w.paralyse ? '−' : f(w.dps)], ['Range', f(w.range)], ['Reload', w.reload ? sec(w.reload) : '−']];
  function details(w) {
    return [['Reload', w.reload && sec(w.reload)], ['Burst', w.burst > 1 && `${w.burst} × ${sec(w.burstrate)}`],
      ['Area', w.aoe && f(w.aoe)], ['Edge damage', w.edge != null && `${Math.round(w.edge * 100)} %`],
      ['Speed', w.velocity && f(w.velocity)], ['Turn rate', w.turnrate && f(w.turnrate)], ['Flight time', w.flight && sec(w.flight)],
      ['Aim tolerance', w.tolerance != null && `${f(w.tolerance, 1)}°`], ['Inaccuracy', w.accuracy != null && `${f(w.accuracy, 1)}°`],
      ['Spray', w.spray != null && `${f(w.spray, 1)}°`], ['Starts fires', w.fire && `${f(w.fire)} %`]].filter(([, v]) => v);
  }
  const dl = rows => `<dl>${rows.map(([a, b]) => `<dt>${a}</dt><dd>${b}</dd>`).join('')}</dl>`;

  /* A WEAPON'S CARD: its slot and name, four big figures, its traits, what a shot costs, what it holds fire on, its
     details folded under More (`open`: unfolded), then the damage it deals to particular units */
  function card(w, open, chip, has) {
    const cost = costText(w), more = details(w);
    return `<div class="wp-card"><div class="wp-h"><span class="wp-slot">${slotName(w)}</span><span>${esc(w.name)}</span></div>
      <div class="wp-big">${big(w).map(([a, b]) => `<div><b>${b}</b><span>${a}</span></div>`).join('')}</div>
      ${flagsHTML(w)}${cost ? `<div class="wp-dim">${cost}</div>` : ''}${w.avoid.length ? `<div class="wp-dim">Holds fire on: ${w.avoid.map(esc).join(', ')}</div>` : ''}
      ${more.length ? `<div class="wp-fold" data-wfold="${w.slot}">${open ? '− Less' : '+ More'}</div>${open ? dl(more) : ''}` : ''}${vsHTML(w, chip, has)}</div>`;
  }

  // the markers: what each shows, and why it never fires
  function markersHTML(u) {
    const ms = markers(u);
    return ms.length ? `<div class="wp-dim">Markers: never fired</div>` + ms.map(m => `<div class="wp-row"><span class="wp-slot">${slotName(m)}</span>`
      + `<span>${esc(m.name)}</span><span class="wp-dim">${m.intercept && m.coverage ? `shows a range of ${f(m.coverage)} · ` : ''}no ${m.aim} in its script</span></div>`).join('') : '';
  }

  // its death explosions, the same few figures for each, and the armour it has when closed
  function deathHTML(u) {
    const rows = deaths(u).map(d => `<div class="wp-row"><span class="wp-dim">${d.what}</span><span>${esc(d.name)}</span><span class="wp-dim">${d.paralyse ? `stuns ${f(d.damage)} s` : `${f(d.damage)} damage`}${d.aoe ? ` · area ${f(d.aoe)}` : ''}</span></div>`);
    if (u.armour && u.armour !== 1) rows.push(`<div class="wp-row"><span class="wp-dim">Armour closed</span><span>takes ${Math.round(u.armour * 100)} % damage</span><span></span></div>`);
    return rows.length ? `<div class="wp-dim">Explosions</div>${rows.join('')}` : '';
  }

  /* THE SECTION: whether a unit has one, and its HTML; `open` the slots whose details are unfolded, `chip(k, label)` a
     unit's chip, `has(k)` whether a unit name is one the pack holds */
  const shown = u => (u.weapons || []).length > 0 || deaths(u).length > 0 || (u.armour && u.armour !== 1);
  const html = (u, open, chip, has) => weapons(u).map(w => card(w, open.has(w.slot), chip, has)).join('') + markersHTML(u) + deathHTML(u);

  return { read, weapons, markers, deaths, shown, html, TRAITS, AIM };
})();
if (typeof module !== 'undefined') module.exports = WikiWeapons;
