/* weapons.js -- the tech tree panel's weapons: what a weapon's TDF section says, read into the figures and traits a
   player can use, and three looks of the panel's Weapons section to choose between (the URL's `weapons=`: `cards`,
   `table`, `bars`; none is the panel as the game draws it today). A PROTOTYPE: nothing here is in the game yet.

   The data is the pack's (tools/wiki/gfx.py tech_weapons): each weapon of a unit carries `tdf`, every key of its
   section lowered, and `vs`, its [DAMAGE] section's keys other than `default` (a unit's name lowered: the damage dealt
   to it), and `slot`, its FBI slot (Weapon1..3 is 0..2). A unit carries `death` (its ExplodeAs and SelfDestructAs
   weapons), `badtarget` (BadTargetCategory, then WPri_, WSec_ and WTer_BadTargetCategory), `nochase`, `armour`
   (DamageModifier) and `aims`, whether its script has AimPrimary, AimSecondary and AimTertiary (null: no script).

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

  /* THE TRAITS: what the weapon does, each a short label and the sentence that explains it. Every one is a key of the
     weapon's own section, so a mod's weapon reads by the same rule as stock's. What nearly every weapon does is no
     trait: a turret (the trait is its absence, Fixed aim) and a chance to start fires (a figure in the details). */
  const TRAITS = [
    ['interceptor', 'Intercepts missiles', t => `Shoots down incoming missiles within ${num(t.coverage)} of the unit.`],
    ['paralyzer', 'Paralyses', () => 'Stuns instead of damaging: its damage is how long the target is frozen.'],
    ['commandfire', 'Manual fire', () => 'Fires only when ordered to.'],
    ['stockpile', 'Stockpiled', () => 'Each shot is built before it can be fired.'],
    ['toairweapon', 'Anti-air', () => 'Aims at aircraft.'],
    ['waterweapon', 'Underwater', () => 'Travels under water.'],
    ['dropped', 'Dropped', () => 'Dropped from the air.'],
    ['vlaunch', 'Vertical launch', () => 'Launches straight up, then turns to its target.'],
    ['beamweapon', 'Beam', () => 'Hits at once along a line.'],
    ['ballistic', 'Arcs', () => 'Fires in an arc: it can reach over hills and walls.'],
    ['selfprop', 'Self-propelled', () => 'A rocket or missile that drives itself.'],
    ['guidance', 'Homing', () => 'Steers towards its target.'],
    ['tracks', 'Homing', () => 'Steers towards its target.'],
    ['noexplode', 'Passes through', () => 'Keeps going through what it hits.'],
    ['unitsonly', 'Units only', () => 'Hits units, not the ground.'],
    ['burnblow', 'Bursts at range', () => 'Explodes at the end of its range.'],
    ['targetable', 'Can be shot down', () => 'Interceptors can destroy it in flight.'],
  ];

  /* THE FIGURES of one weapon of a unit; `slot` 0..2 for Weapon1..3, -1 for a death explosion */
  function read(w, unit, slot) {
    const t = w.tdf || {}, burst = Math.max(1, num(t.burst)), reload = num(t.reloadtime), dmg = w.damage ?? null;
    const known = !!w.tdf;
    const seen = new Set(), traits = [];
    for (const [k, label, why] of known ? TRAITS : [])
      if (num(t[k]) !== 0 && !seen.has(label)) { seen.add(label); traits.push({ label, why: why(t) }); }
    if (known && !num(t.turret) && !num(t.dropped) && !num(t.vlaunch) && !num(t.interceptor))
      traits.push({ label: 'Fixed aim', why: 'Aims by turning the whole unit towards its target.' });
    if (burst > 1) traits.push({ label: `Burst ×${burst}`, why: `Fires ${burst} shots ${num(t.burstrate)} s apart each time it fires.` });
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

  /* THE MOD'S SPREAD: every distinct weapon a unit of the pack carries, for the bars' "better than N % of its weapons" */
  function spread(units) {
    const all = new Map();
    for (const u of Object.values(units))
      for (const w of weapons(u)) if (w.known && !all.has(w.id.toLowerCase())) all.set(w.id.toLowerCase(), w);
    const ws = [...all.values()].filter(w => !w.intercept);
    const col = f => ws.map(f).filter(v => v != null && v > 0).sort((a, b) => a - b);
    return { n: ws.length, damage: col(w => w.paralyse ? null : w.damage), dps: col(w => w.paralyse ? null : w.dps),
      range: col(w => w.range), rate: col(w => w.reload ? 1 / w.reload : null), aoe: col(w => w.aoe), velocity: col(w => w.velocity) };
  }
  // the share of the column at or below v
  const rank = (col, v) => { if (v == null || !col.length) return null; let i = 0; while (i < col.length && col[i] <= v) i++; return i / col.length; };

  /* ---- the looks ---- */
  const f = (v, d = 0) => v == null ? '–' : v >= 10000 ? `${Math.round(v / 1000)}k` : (+v.toFixed(d)).toLocaleString('en');
  const sec = s => `${f(s, s < 1 ? 2 : 1)} s`;
  const slotName = w => w.slot >= 0 ? `W${w.slot + 1}` : '';
  const traitsHTML = w => w.traits.length ? `<div class="flags">${w.traits.map(t => `<span class="flag" title="${esc(t.why)}">${esc(t.label)}</span>`).join('')}</div>` : '';
  /* the damage it deals to particular units, most first: each unit the panel's chip labelled with that damage, in one
     row; a damage GROUP-many units share is a row of its own, the first few chips and how many more */
  const GROUP = 4;
  function vsHTML(w, chip, has) {
    if (!w.vs.length) return '';
    const groups = new Map();
    for (const [k, d] of w.vs) if (has(k)) (groups.get(d) || groups.set(d, []).get(d)).push(k);
    const x = d => w.damage && !w.paralyse ? ` (×${+(d / w.damage).toFixed(d < w.damage ? 2 : 1)})` : w.paralyse ? ' s' : '';
    const big = [...groups].filter(([, ks]) => ks.length >= GROUP), loose = [...groups].filter(([, ks]) => ks.length < GROUP);
    const rows = big.map(([d, ks]) => `<div class="wp-vs"><b>${f(d)}${x(d)}</b><span>against ${ks.length} units</span>`
      + `<div class="chips">${ks.slice(0, 6).map(k => chip(k)).join('')}${ks.length > 6 ? `<span class="wp-more">+${ks.length - 6} more</span>` : ''}</div></div>`);
    if (loose.length) rows.push(`<div class="chips">${loose.flatMap(([d, ks]) => ks.map(k => chip(k, f(d)))).join('')}</div>`);
    return `<div class="wp-sub">${w.paralyse ? `Stun against particular units (default ${f(w.damage)} s)` : `Damage against particular units (default ${f(w.damage)})`}</div>${rows.join('')}`;
  }
  const avoidHTML = w => w.avoid.length ? `<div class="wp-note">Holds fire on: ${w.avoid.map(esc).join(', ')}</div>` : '';
  const costHTML = w => [w.eshot && `${f(w.eshot)} energy a shot (${f(w.eshot / (w.reload || 1))}/s)`, w.mshot && `${f(w.mshot)} metal a shot`,
    w.stock && `each shot built for ${f(w.stock.metal)} metal, ${f(w.stock.energy)} energy`].filter(Boolean).join(' · ');
  const head = (w, n) => w.paralyse ? ['Stun', `${f(w.damage)} s`] : w.intercept ? ['Covers', f(w.coverage)] : [n, f(w.damage)];
  function details(w) {
    return [['Reload', w.reload && sec(w.reload)], ['Burst', w.burst > 1 && `${w.burst} × ${sec(w.burstrate)}`],
      ['Area', w.aoe && f(w.aoe)], ['Edge damage', w.edge != null && `${Math.round(w.edge * 100)} %`],
      ['Speed', w.velocity && f(w.velocity)], ['Turn rate', w.turnrate && f(w.turnrate)], ['Flight time', w.flight && sec(w.flight)],
      ['Aim tolerance', w.tolerance != null && `${f(w.tolerance, 1)}°`], ['Inaccuracy', w.accuracy != null && `${f(w.accuracy, 1)}°`],
      ['Spray', w.spray != null && `${f(w.spray, 1)}°`], ['Starts fires', w.fire && `${f(w.fire)} %`]].filter(([, v]) => v);
  }
  const dl = rows => `<dl>${rows.map(([a, b]) => `<dt>${a}</dt><dd>${b}</dd>`).join('')}</dl>`;

  /* A -- CARDS: each weapon a block of its own: the name, four big figures, its traits, then the rest folded */
  function cards(u, ctx) {
    const one = w => {
      const [hl, hv] = head(w, 'Damage'), cost = costHTML(w);
      return `<div class="wp-card"><div class="wp-h"><span class="wp-slot">${slotName(w)}</span><span class="wp-n">${esc(w.name)}</span></div>
        <div class="wp-big">${[[hl, hv], ['DPS', w.paralyse ? '–' : f(w.dps)], ['Range', f(w.range)], ['Reload', w.reload ? sec(w.reload) : '–']]
          .map(([a, b]) => `<div><b>${b}</b><span>${a}</span></div>`).join('')}</div>
        ${traitsHTML(w)}${cost ? `<div class="wp-note">${cost}</div>` : ''}${avoidHTML(w)}
        <details><summary>More</summary>${dl(details(w))}</details>${vsHTML(w, ctx.chip, ctx.has)}</div>`;
    };
    return weapons(u).map(one).join('') + markersHTML(u) + deathHTML(u);
  }

  /* B -- TABLE: the unit's weapons side by side, a row a figure, so two weapons of one unit compare at a glance */
  function table(u, ctx) {
    const ws = weapons(u);
    const rows = [['Damage', w => w.paralyse ? `${f(w.damage)} s stun` : w.intercept ? '–' : f(w.damage)], ['DPS', w => f(w.dps)],
      ['Range', w => f(w.range)], ['Reload', w => w.reload ? sec(w.reload) : '–'], ['Area', w => f(w.aoe)], ['Speed', w => f(w.velocity)],
      ['Per shot', w => costHTML(w) || '–'], ['Traits', w => w.traits.map(t => `<span title="${esc(t.why)}">${esc(t.label)}</span>`).join(', ') || '–'],
      ['Holds fire on', w => w.avoid.join(', ') || '–']];
    const used = rows.filter(([, g]) => ws.some(w => g(w) !== '–'));
    return `<table class="wp-t"><thead><tr><th></th>${ws.map(w => `<th><span class="wp-slot">${slotName(w)}</span> ${esc(w.name)}</th>`).join('')}</tr></thead>
      <tbody>${used.map(([a, g]) => `<tr><th>${a}</th>${ws.map(w => `<td>${g(w)}</td>`).join('')}</tr>`).join('')}</tbody></table>`
      + ws.map(w => vsHTML(w, ctx.chip, ctx.has) && `<div class="wp-card"><div class="wp-h"><span class="wp-slot">${slotName(w)}</span><span class="wp-n">${esc(w.name)}</span></div>${vsHTML(w, ctx.chip, ctx.has)}</div>`).join('')
      + markersHTML(u) + deathHTML(u);
  }

  /* C -- BARS: each figure as a bar of where it ranks among every weapon of the mod: "better than N % of them" */
  function bars(u, ctx) {
    const S = ctx.spread;
    const one = w => {
      const rows = [['Damage', w.paralyse ? null : w.damage, S.damage, f(w.damage)], ['DPS', w.paralyse ? null : w.dps, S.dps, f(w.dps)],
        ['Range', w.range, S.range, f(w.range)], ['Rate of fire', w.reload ? 1 / w.reload : null, S.rate, w.reload ? `${f(60 / w.reload, 1)}/min` : '–'],
        ['Area', w.aoe, S.aoe, f(w.aoe)], ['Speed', w.velocity, S.velocity, f(w.velocity)]]
        .filter(([, v]) => v != null && v > 0).map(([a, v, col, txt]) => {
          const r = rank(col, v);
          return `<div class="wp-bar"><span>${a}</span><i><s style="width:${Math.round((r ?? 0) * 100)}%"></s></i><b>${txt}</b></div>`;
        });
      const cost = costHTML(w);
      return `<div class="wp-card"><div class="wp-h"><span class="wp-slot">${slotName(w)}</span><span class="wp-n">${esc(w.name)}</span>
        ${w.paralyse ? `<em>stuns ${f(w.damage)} s</em>` : w.intercept ? `<em>covers ${f(w.coverage)}</em>` : ''}</div>${rows.join('')}
        ${traitsHTML(w)}${cost ? `<div class="wp-note">${cost}</div>` : ''}${avoidHTML(w)}${vsHTML(w, ctx.chip, ctx.has)}</div>`;
    };
    return `<div class="wp-note">Bars: where it ranks among the ${S.n} weapons of this mod.</div>` + weapons(u).map(one).join('') + markersHTML(u) + deathHTML(u);
  }

  // the markers: what each shows, and why it never fires
  function markersHTML(u) {
    const ms = markers(u);
    if (!ms.length) return '';
    return `<div class="wp-sub">Markers: never fired</div>` + ms.map(m => `<div class="wp-death" title="A ${m.slot >= 0 ? 'turret or vertical-launch' : ''} slot fires only once its ${m.aim} script says it may, and this unit's script has none.">`
      + `<span><span class="wp-slot">${slotName(m)}</span> ${esc(m.name)}</span><b>${m.intercept && m.coverage ? `shows a range of ${f(m.coverage)}` : ''}</b><em>no ${m.aim} in its script</em></div>`).join('');
  }

  // its death explosions, the same few figures for each, and the armour it has when closed
  function deathHTML(u) {
    const ds = deaths(u);
    const rows = ds.map(d => `<div class="wp-death"><span>${d.what}</span><b>${esc(d.name)}</b><em>${d.paralyse ? `stuns ${f(d.damage)} s` : `${f(d.damage)} damage`}${d.aoe ? ` · area ${f(d.aoe)}` : ''}</em></div>`);
    if (u.armour && u.armour !== 1) rows.push(`<div class="wp-death"><span>Armour closed</span><b>takes ${Math.round(u.armour * 100)} % damage</b><em></em></div>`);
    return rows.length ? `<div class="wp-sub">Explosions</div>${rows.join('')}` : '';
  }

  const LOOKS = { cards, table, bars };
  return { read, weapons, markers, deaths, spread, rank, LOOKS, TRAITS, AIM };
})();
if (typeof module !== 'undefined') module.exports = WikiWeapons;
