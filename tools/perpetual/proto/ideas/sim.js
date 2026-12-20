// THROWAWAY PROTOTYPE. A toy top-down battle used only to SHOW gameplay variants side by side.
// Its numbers are made up for legibility; the rules prototype one folder up holds the real ones.
// Pure: no DOM. index.html beside it draws the result.
const Sim = (() => {
  const W = 960, H = 540;
  const U = {
    tank:     { hp: 70,  range: 78,  dmg: 7,  rof: 0.9, speed: 60, role: 'fighter', fuel: 6, cost: 30, time: 3.0, sight: 230, wreck: 12 },
    arty:     { hp: 45,  range: 195, dmg: 15, rof: 2.8, speed: 42, role: 'fighter', fuel: 6, cost: 40, time: 4.0, sight: 260, splash: 22, prio: ['tower', 'battery', 'radar', 'ehq', 'gunframe', 'foundry'], wreck: 14 },
    raider:   { hp: 55,  range: 66,  dmg: 6,  rof: 0.9, speed: 64, role: 'fighter', fuel: 0, cost: 24, time: 4.0, sight: 200, wreck: 10 },
    con:      { hp: 55,  speed: 56, role: 'con', cost: 25, time: 3, wreck: 8 },
    truck:    { hp: 45,  speed: 72, role: 'truck', cap: 50, cost: 20, time: 2.5, wreck: 8 },
    hq:       { hp: 900, speed: 46, role: 'hq', wreck: 0 },
    tower:    { hp: 180, range: 125, dmg: 9, rof: 1.0, role: 'tower', shotE: 5, cost: 60, time: 4.5, wreck: 20 },
    mex:      { hp: 90,  role: 'static', cost: 40, time: 3.5, wreck: 14 },
    solar:    { hp: 70,  role: 'static', cost: 30, time: 3.0, wreck: 10 },
    radar:    { hp: 60,  role: 'static', cost: 25, time: 2.5, wreck: 6 },
    battery:  { hp: 220, role: 'static', wreck: 30 },
    ehq:      { hp: 520, role: 'static', wreck: 60 },
    foundry:  { hp: 280, role: 'factory', wreck: 40 },
    fieldhq:  { hp: 520, role: 'factory', cost: 120, time: 9, wreck: 0 },
    city:     { hp: 1e9, role: 'factory', wreck: 0 },
    pylon:    { hp: 60,  role: 'static', cost: 12, time: 1.2, wreck: 4 },
    gunframe: { hp: 520, role: 'static', wreck: 80 },
  };
  const RATE = { mex: 2.2, solar: 5, hqM: 1.5, hqE: 6 };
  const NAME = { mex: 'extractor', solar: 'solar collector', tower: 'laser tower', pylon: 'relay post', radar: 'radar tower', con: 'builder', truck: 'truck' };

  const dist = (a, b) => Math.hypot(a.x - b.x, a.y - b.y);
  const hostile = (a, b) => (a.team === 1) !== (b.team === 1);
  function rng(seed) { let a = seed >>> 0; return () => { a |= 0; a = a + 0x6D2B79F5 | 0; let t = Math.imul(a ^ a >>> 15, 1 | a); t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t; return ((t ^ t >>> 14) >>> 0) / 4294967296; }; }

  function E(w, kind, team, x, y, o) {
    const s = U[kind];
    const e = Object.assign({ id: w.nid++, kind, team, x, y, hp: s.hp, max: s.hp, alive: true, cd: w.rnd() * 0.6, fuel: 100, head: team === 1 ? Math.PI : 0, role: s.role, born: w.t }, o || {});
    w.ents.push(e); return e;
  }
  function S(w, id, o) { w.stores[id] = Object.assign({ id, metal: 0, energy: 0, capM: 300, capE: 300, inM: 0, inE: 0, spill: 0, recv: 0, made: 0, net: 0, last: 0 }, o); w.stores[id].last = w.stores[id].metal; return w.stores[id]; }
  function ghost(w, kind, team, x, y, store, props, onDone, by) { const g = { kind, team, x, y, store, prog: 0, props: props || {}, onDone, by }; w.ghosts.push(g); return g; }
  function say(w, who, text, at) { w.feed.push({ who, text, t: w.t }); if (w.feed.length > 60) w.feed.shift(); if (at) w.fx.push({ k: 'ping', x: at.x, y: at.y, t: 0, who }); }
  function order(w, text, at) { w.orders++; say(w, 'you', text, at); }
  function auto(w, text, at) { w.autos++; say(w, 'auto', text, at); }
  function once(w, key) { if (w.flags[key]) return false; w.flags[key] = 1; return true; }
  function finish(w, title, good) { if (w.done) return; w.done = true; w.doneT = 0; w.result = { title, good, t: w.t }; }

  function moveTo(e, p, spd, dt) {
    const dx = p.x - e.x, dy = p.y - e.y, d = Math.hypot(dx, dy); if (d < 0.5) return true;
    const m = Math.min(d, spd * dt); e.x += dx / d * m; e.y += dy / d * m; e.head = Math.atan2(dy, dx); e.moving = true; return d <= m + 0.5;
  }

  function areas(w) {
    const a = [];
    for (const e of w.ents) {
      if (!e.alive || e.team === 1) continue;
      if (e.kind === 'hq') a.push({ x: e.x, y: e.y, r: (e.supR || w.rules.hqR || 300) * (e.deployed ? 1 : 0.5), store: e.store, e });
      else if (e.kind === 'fieldhq') a.push({ x: e.x, y: e.y, r: 120, store: e.store, e });
      else if (e.kind === 'city') a.push({ x: e.x, y: e.y, r: 120, store: e.store, e });
    }
    return a;
  }
  function supplyAt(w, e, anyGround) {
    if (!anyGround && w.zone && dist(e, w.zone) < w.zone.r) return null;
    for (const a of w.areas) if (a.store && w.stores[a.store] && dist(e, a) <= a.r) return a;
    return null;
  }
  function resupPoint(w, e) {
    const hq = w.v.hq; if (!hq || !hq.alive) return { x: e.x, y: e.y };
    const off = ((e.id % 7) - 3) * 13;
    if (w.zone) { const dx = hq.x - w.zone.x, dy = hq.y - w.zone.y, d = Math.hypot(dx, dy) || 1, k = (w.zone.r + 30) / d; return { x: w.zone.x + dx * k, y: w.zone.y + dy * k + off }; }
    return { x: hq.x + 70, y: hq.y + off };
  }

  function findTarget(w, e, sight, pr) {
    let best = null, bd = 1e9, bp = null, bpd = 1e9;
    for (const o of w.ents) {
      if (!o.alive || !hostile(e, o) || o.untarget) continue;
      const d = dist(e, o); if (d > sight) continue;
      if (d < bd) { bd = d; best = o; }
      if (pr && pr.includes(o.kind) && d < bpd) { bpd = d; bp = o; }
    }
    return bp || best;
  }
  function fire(w, e, t, s) { w.shots.push({ x: e.x, y: e.y, t, tx: t.x, ty: t.y, spd: s.splash ? (s.big ? 170 : 190) : 480, dmg: s.dmg, team: e.team, splash: s.splash || 0, big: s.big, from: e, x0: e.x, y0: e.y }); e.flash = 0.08; }
  function damage(w, o, dmg, from) {
    if (!o.alive || o.invuln) return;
    if (o.floor) dmg = Math.min(dmg, Math.max(0, o.hp - o.floor));
    o.hp -= dmg; o.hitT = w.t;
    if (o.role === 'fighter' && from && from.alive) { o.aggro = from; o.aggroT = w.t + 4; }
    if (o.hp <= 0) {
      o.alive = false; w.fx.push({ k: 'boom', x: o.x, y: o.y, t: 0, big: U[o.kind].hp > 150 });
      const wm = U[o.kind].wreck; if (wm) w.wrecks.push({ x: o.x, y: o.y, m: wm, max: wm, team: o.team, rot: w.rnd() * 6 });
      const mobile = ['fighter', 'con', 'truck'].includes(o.role);
      if (o.team === 1) w.kills++; else if (mobile) w.lost++; else w.lostB++;
      if (w.onDeath) w.onDeath(w, o);
    }
  }

  function fighter(w, e, dt) {
    const s = U[e.kind]; e.cd -= dt; let slow = 1;
    if (e.team !== 1 && (w.rules.fuel || w.rules.repair)) {
      const a = supplyAt(w, e), st = a && w.stores[a.store], b = supplyAt(w, e, true), sb = b && w.stores[b.store];
      if (w.rules.fuel) {
        if (a && st.energy > 1) { if (e.fuel < 100) { const g = Math.min(55 * dt, 100 - e.fuel); e.fuel += g; st.energy -= g * 0.14; } }
        else e.fuel = Math.max(0, e.fuel - s.fuel * dt);
        e.dry = e.fuel <= 0.5; if (e.dry) slow = 0.4;
      }
      if (w.rules.repair && b && e.hp < e.max && sb.metal > 2) { const h = Math.min(10 * dt, e.max - e.hp); e.hp += h; sb.metal -= h * 0.2; e.mend = true; } else e.mend = false;
      if (e.auto && !e.resup && (e.fuel < 28 || e.hp < e.max * 0.4)) { e.resup = true; e.resupT = w.t; }
      if (e.resup) { if ((e.fuel >= 96 && e.hp >= e.max * 0.9) || w.t - e.resupT > 14) e.resup = false; else { moveTo(e, resupPoint(w, e), s.speed * slow, dt); return; } }
    }
    let t = null;
    if (e.aggro && e.aggro.alive && w.t < e.aggroT) t = e.aggro;
    if (!t && (e.sight == null || e.sight > 0)) t = findTarget(w, e, e.sight || s.sight, e.prio || s.prio);
    if (t && e.hold && e.home && dist(t, e.home) > (e.leash || 230) && dist(e, t) > s.range) t = null;
    if (t) {
      const d = dist(e, t); e.aim = Math.atan2(t.y - e.y, t.x - e.x);
      if (d <= s.range) { if (e.cd <= 0 && !e.dry) { fire(w, e, t, s); e.cd = s.rof * (0.85 + w.rnd() * 0.3); } if (d > s.range * 0.8) moveTo(e, t, s.speed * 0.4 * slow, dt); }
      else moveTo(e, t, s.speed * slow, dt);
      return;
    }
    e.aim = null;
    if (e.obj && e.obj.alive === false) e.obj = e.nextObj ? e.nextObj(w, e) : null;
    let d = null;
    if (e.path && e.path.length) { d = e.path[0]; if (dist(e, d) < 16) { e.path.shift(); if (e.loop) e.path.push(d); } }
    else if (e.obj) d = e.obj; else if (e.home) d = e.home;
    if (d && dist(e, d) > 6) moveTo(e, d, s.speed * slow * (e.loop ? 0.75 : 1), dt);
    if (e.free && (e.x < -30 || e.x > W + 30 || (e.exit && dist(e, e.exit) < 20))) e.alive = false;
  }

  function tower(w, e, dt) {
    const s = U.tower, st = w.stores[e.store]; e.cd -= dt;
    if (e.off) { e.dark = true; return; }
    const need = e.power ? s.shotE : 0;
    e.dark = (need > 0 && (!st || st.energy < need)) || !!(e.line && !e.line.ok);
    if (e.regen && e.hp < e.max) e.hp = Math.min(e.max, e.hp + e.regen * dt);
    const t = findTarget(w, e, s.range); e.aim = t ? Math.atan2(t.y - e.y, t.x - e.x) : e.aim;
    if (t && e.cd <= 0 && !e.dark) { if (need) st.energy -= need; fire(w, e, t, s); e.cd = s.rof; }
  }

  function gunner(w, e, dt) {
    const g = e.gun; e.gcd = (e.gcd || 0) - dt; e.gaim = null; e.gon = !g.when || g.when(w, e); if (!e.gon) return;
    let t = null, bd = g.range;
    for (const o of w.ents) { if (!o.alive || !hostile(e, o) || o.untarget) continue; if (g.only && (!g.only.includes(o.kind) || (o.kind === 'hq' && !o.deployed))) continue; const d = dist(e, o); if (d < bd) { bd = d; t = o; } }
    if (!t) return; e.gaim = Math.atan2(t.y - e.y, t.x - e.x);
    if (e.gcd <= 0) { fire(w, e, t, g); e.gcd = g.rof; }
  }

  function buildOn(w, e, g, dt, power) {
    const st = w.stores[g.store], c = U[g.kind], need = c.cost / c.time * dt * (power || 1), got = st ? Math.min(need, Math.max(0, st.metal)) : need;
    if (st) st.metal -= got; g.prog += got / c.cost; e.beam = g;
    if (g.prog >= 1) { w.ghosts.splice(w.ghosts.indexOf(g), 1); const n = E(w, g.kind, g.team, g.x, g.y, g.props); if (g.onDone) g.onDone(n, w); }
  }

  function factory(w, e, dt) {
    const p = e.prod; e.building = false; if (!p) return;
    if (e.kind === 'hq' && !e.deployed) return;
    if (e.shut) return;
    if (!p.repeat && p.left <= 0) return;
    if (p.cap) { let n = 0; for (const o of w.ents) if (o.alive && o.tag === p.tag) n++; if (n >= p.cap) return; }
    const kind = p.kinds[p.i % p.kinds.length], s = U[kind], st = w.stores[e.store];
    let boost = p.boost || 1; e.helpers = 0;
    for (const o of w.ents) if (o.alive && o.role === 'con' && o.guard === e && dist(o, e) < 70) { boost += 0.6; e.helpers++; o.beam = { x: e.x + (p.ox == null ? 30 : p.ox), y: e.y + (p.oy || 0) }; }
    const need = s.cost / s.time * dt * boost, got = st ? Math.min(need, Math.max(0, st.metal - (p.keep || 0))) : need; if (st) st.metal -= got;
    e.prog = (e.prog || 0) + got / s.cost; e.building = got > 0; e.stall = got < need * 0.6; e.bkind = kind;
    if (e.prog >= 1) {
      e.prog = 0; p.i++; if (!p.repeat) p.left--;
      const u = E(w, kind, p.team == null ? e.team : p.team, e.x + (p.ox == null ? 30 : p.ox), e.y + (p.oy || 0), { tag: p.tag });
      w.built[kind] = (w.built[kind] || 0) + 1; if (p.onSpawn) p.onSpawn(u, w);
    }
  }

  function con(w, e, dt) {
    const s = U.con; e.beam = null;
    let g = null, gd = 1e9; for (const q of w.ghosts) { if (q.team !== e.team || q.by) continue; if (e.zone && dist(q, e.zone) > e.zone.r) continue; const d = dist(e, q); if (d < gd) { gd = d; g = q; } }
    if (g) { if (gd > 28) moveTo(e, g, s.speed, dt); else buildOn(w, e, g, dt); return; }
    let r = null, rd = 1e9; for (const o of w.ents) { if (!o.alive || o === e || hostile(o, e) || o.hp >= o.max || o.max > 1e6) continue; if (e.zone && dist(o, e.zone) > e.zone.r) continue; const d = dist(e, o); if (d < rd && d < (e.reach || 240)) { rd = d; r = o; } }
    if (r) { if (rd > 26) moveTo(e, r, s.speed, dt); else { r.hp = Math.min(r.max, r.hp + 20 * dt); e.beam = r; } return; }
    if (e.reclaim) {
      let k = null, kd = 1e9; for (const q of w.wrecks) { const d = dist(e, q); if (d < kd && d < (e.reach || 220) && (!e.zone || dist(q, e.zone) < e.zone.r) && !(w.zone && dist(q, w.zone) < w.zone.r)) { kd = d; k = q; } }
      if (k) { if (kd > 20) moveTo(e, k, s.speed, dt); else { const take = Math.min(8 * dt, k.m); k.m -= take; const st = w.stores[e.store]; if (st) st.metal = Math.min(st.capM, st.metal + take); w.reclaimed += take; e.beam = k; if (k.m <= 0.01) w.wrecks.splice(w.wrecks.indexOf(k), 1); } return; }
    }
    if (e.guard && e.guard.alive) { const p = { x: e.guard.x + (e.gx || 0), y: e.guard.y + (e.gy || 40) }; if (dist(e, p) > 8) moveTo(e, p, s.speed, dt); }
    else if (e.path && e.path.length) { const d = e.path[0]; if (dist(e, d) < 12) e.path.push(e.path.shift()); else moveTo(e, d, s.speed * 0.8, dt); }
    if (e.free && e.x < -30) e.alive = false;
  }

  function truck(w, e, dt) {
    const s = U.truck, stop = e.route[e.ri]; if (dist(e, stop) > 12) { moveTo(e, stop, s.speed, dt); e.wait = 0; return; }
    const st = w.stores[stop.store]; e.wait = (e.wait || 0) + dt;
    const next = () => { e.ri = (e.ri + 1) % e.route.length; e.wait = 0; };
    if (stop.act === 'load') { const take = Math.min(70 * dt, s.cap - e.cargo, Math.max(0, st.metal - (stop.keep || 0))); e.cargo += take; st.metal -= take; if (e.cargo >= s.cap - 0.5) next(); }
    else { const give = Math.min(90 * dt, e.cargo, st.capM - st.metal); e.cargo -= give; st.metal += give; st.recv += give; if (e.cargo <= 0.5 || e.wait > 3) next(); }
  }

  function step(w, dt) {
    if (w.done) { w.doneT += dt; return; }
    w.t += dt;
    for (const id in w.stores) { const s = w.stores[id]; s.inM = 0; s.inE = 0; }
    for (const e of w.ents) {
      if (!e.alive) continue; e.moving = false; if (e.flash > 0) e.flash -= dt;
      const s = w.stores[e.store]; if (!s) continue;
      if (e.kind === 'mex') s.inM += (e.rate || RATE.mex) * (e.off ? 0 : 1);
      else if (e.kind === 'solar') s.inE += (e.rate || RATE.solar) * (e.off ? 0 : 1);
      else if (e.kind === 'hq' && e.team !== 1) { s.inM += w.rules.hqM == null ? RATE.hqM : w.rules.hqM; s.inE += RATE.hqE; }
      else if (e.kind === 'city') s.inE += 20;
    }
    for (const id in w.stores) {
      const s = w.stores[id]; s.made += s.inM * dt; s.metal += s.inM * dt; s.energy += s.inE * dt;
      if (s.metal > s.capM) { s.spill += s.metal - s.capM; s.metal = s.capM; }
      if (s.energy > s.capE) s.energy = s.capE; if (s.energy < 0) s.energy = 0; if (s.metal < 0) s.metal = 0;
    }
    w.areas = areas(w);
    w.scene.direct(w, dt);
    for (const e of w.ents.slice()) {
      if (!e.alive) continue;
      if (e.role === 'fighter') fighter(w, e, dt);
      else if (e.role === 'tower') tower(w, e, dt);
      else if (e.role === 'factory') factory(w, e, dt);
      else if (e.role === 'hq') {
        if (e.dest && !e.deployed) { if (moveTo(e, e.dest, U.hq.speed, dt)) e.arrived = true; if (e.free && (e.x < -50 || e.x > W + 50)) e.alive = false; }
        e.beam = null;
        if (e.deployed) { const g = w.ghosts.find(q => q.by === e); if (g) buildOn(w, e, g, dt, 1.6); }
        factory(w, e, dt);
      }
      else if (e.role === 'con') con(w, e, dt);
      else if (e.role === 'truck') truck(w, e, dt);
      if (e.gun && e.alive) gunner(w, e, dt);
      if (e.kind === 'mex') e.spin = (e.spin || 0) + dt * 2.4 * (e.off ? 0 : 1);
    }
    const mob = w.ents.filter(e => e.alive && U[e.kind].speed && e.kind !== 'hq');
    for (let i = 0; i < mob.length; i++) for (let j = i + 1; j < mob.length; j++) {
      const a = mob[i], b = mob[j], dx = b.x - a.x, dy = b.y - a.y, d = Math.hypot(dx, dy);
      if (d < 12 && d > 0.01) { const k = (12 - d) / d * 0.5; a.x -= dx * k; a.y -= dy * k; b.x += dx * k; b.y += dy * k; }
    }
    for (const L of w.links) {
      L.ok = L.sites.length > 0 && L.sites.every(p => p.e && p.e.alive);
      L.cut = L.sites.some(p => !p.e && p.deadT != null);
      L.taken = L.sites.some(p => p.e && p.e.alive && p.e.captured);
      L.flow = 0;
      if (L.ok) {
        const a = w.stores[L.a], b = w.stores[L.taken ? 'den' : L.b];
        let want = L.rate * dt; if (L.share != null) want = Math.min(want, (a.recvRate || 0) * L.share * dt + 0.0001);
        const amt = Math.min(want, Math.max(0, a.metal - (L.keep || 0)), b.capM - b.metal);
        a.metal -= amt; b.metal += amt; b.recv += amt; if (L.taken) w.siphoned += amt; L.flow = amt / dt; L.phase = (L.phase || 0) + dt * (0.35 + L.flow * 0.1);
        L.full = L.flow >= L.rate * 0.97;
        L.fullT = L.full ? (L.fullT || 0) + dt : 0;
      }
    }
    for (const id in w.stores) { const s = w.stores[id]; s.recvRate = (s.recvRate || 0) + ((s.recv - (s.lastRecv || 0)) / dt - (s.recvRate || 0)) * Math.min(1, dt * 0.8); s.lastRecv = s.recv; s.net += ((s.metal - s.last) / dt - s.net) * Math.min(1, dt * 1.5); s.last = s.metal; }
    for (let i = w.shots.length - 1; i >= 0; i--) {
      const sh = w.shots[i]; const live = !sh.splash && sh.t.alive; const tx = live ? sh.t.x : sh.tx, ty = live ? sh.t.y : sh.ty;
      const dx = tx - sh.x, dy = ty - sh.y, d = Math.hypot(dx, dy), mv = sh.spd * dt;
      if (d <= mv) {
        if (sh.splash) { for (const o of w.ents) { if (!o.alive || (o.team === 1) === (sh.team === 1)) continue; const dd = Math.hypot(o.x - tx, o.y - ty); if (dd < sh.splash) damage(w, o, sh.dmg * (1 - dd / sh.splash * 0.5), sh.from); } w.fx.push({ k: 'boom', x: tx, y: ty, t: 0, big: !!sh.big, shell: true }); }
        else if (sh.t.alive) { damage(w, sh.t, sh.dmg, sh.from); w.fx.push({ k: 'hit', x: tx, y: ty, t: 0 }); }
        w.shots.splice(i, 1);
      } else { sh.x += dx / d * mv; sh.y += dy / d * mv; }
    }
    for (let i = w.fx.length - 1; i >= 0; i--) { w.fx[i].t += dt; if (w.fx[i].t > (w.fx[i].k === 'ping' ? 1.1 : 0.5)) w.fx.splice(i, 1); }
    w.ents = w.ents.filter(e => e.alive);
  }

  // ------------------------------------------------------------------ scene 1: take a site
  const assault = {
    id: 'assault', max: 170,
    init(w, p) {
      const R = w.rules, v = w.v; R.fuel = true; R.repair = true; R.hqR = 470; R.hqM = 5;
      S(w, 'hq', { metal: 160, energy: 300, capM: 300, capE: 400 });
      S(w, 'base', { metal: 80, energy: 160, capM: 160, capE: 160 });
      v.rally = { x: 486, y: 290 }; v.wave = 6; v.slot = 0;
      v.hq = E(w, 'hq', 0, 80, 300, { store: 'hq', dest: { x: 300, y: 300 }, label: 'Your mobile HQ', gun: { range: 105, dmg: 6, rof: 0.5 } });
      v.ehq = E(w, 'ehq', 1, 780, 270, { store: 'base', label: 'Enemy HQ' });
      const store = p.base === 'store';
      v.towers = [[650, 185], [650, 355], [700, 270]].map(([x, y]) => E(w, 'tower', 1, x, y, { store: 'base', power: store, regen: store ? 0 : 3 }));
      v.gslots = [[745, 215], [745, 325], [800, 200], [800, 340], [745, 270], [820, 300]];
      v.gslots.forEach(([x, y]) => E(w, 'raider', 1, x, y, { hold: true, home: { x, y }, leash: 170, sight: 150, tag: 'gar' }));
      if (store) {
        [[862, 116], [866, 424], [925, 270]].forEach(([x, y]) => E(w, 'mex', 1, x, y, { store: 'base' }));
        [[908, 196], [908, 344]].forEach(([x, y]) => E(w, 'solar', 1, x, y, { store: 'base', rate: 8 }));
        v.bay = E(w, 'foundry', 1, 850, 270, { store: 'base', label: 'Bay', prod: { kinds: ['raider'], repeat: true, cap: 6, tag: 'gar', i: 0, ox: -30, onSpawn: (u, w) => { const k = v.gslots[u.id % 6]; Object.assign(u, { hold: true, home: { x: k[0], y: k[1] }, leash: 170, sight: 150 }); if (once(w, 'refill')) say(w, 'enemy', 'The bay refills the garrison from the base store', u); } } });
      }
      if (p.garrison === 'gun') {
        v.radar = E(w, 'radar', 1, 590, 96, { label: 'Radar' });
        v.batt = E(w, 'battery', 1, 842, 196, { label: 'Long gun', gun: { range: 640, dmg: 42, rof: 4.2, splash: 30, big: true, only: ['hq'], when: (w) => w.v.radar.alive } });
      }
      v.nextSortie = 26;
      if (p.garrison === 'ai') {
        v.leash = { x: v.ehq.x, y: v.ehq.y, r: 285 }; v.dead = []; v.rally = { x: 440, y: 290 }; v.wave = 8; v.grow = [[612, 270], [640, 110], [640, 430]]; v.growT = 30;
        for (const e of w.ents) if (e.tag === 'gar') { e.leash = 285; e.sight = 330; e.home = { x: e.home.x, y: e.home.y }; }
        E(w, 'con', 1, 800, 250, { store: 'base', zone: { x: v.ehq.x, y: v.ehq.y, r: 230 }, reach: 230, path: [{ x: 700, y: 230 }, { x: 700, y: 320 }, { x: 830, y: 330 }, { x: 830, y: 215 }] });
        w.onDeath = (w, o) => { if (o.team === 1 && ['tower', 'mex', 'solar'].includes(o.kind)) v.dead.push({ kind: o.kind, x: o.x, y: o.y, t: w.t, props: { store: 'base', power: o.power, rate: o.rate, regen: o.regen } }); };
      }
    },
    direct(w, dt) {
      const p = w.picks, v = w.v, hq = v.hq, ehq = v.ehq, base = w.stores.base, store = p.base === 'store';
      const powered = store ? ehq.alive && base.energy >= 5 : ehq.alive;
      w.zone = (p.feed === 'ground' || p.feed === 'handground') && ehq.alive ? { x: ehq.x, y: ehq.y, r: 215 } : null;
      if (store && !powered && ehq.alive && once(w, 'dark')) say(w, 'auto', 'The base store is out of energy: its towers stop', v.towers[2]);
      if (!ehq.alive) return finish(w, 'Enemy HQ destroyed', true);
      if (!hq.alive) return finish(w, 'Your HQ was destroyed', false);
      if (w.t > this.max) return finish(w, 'Base still standing', false);
      if (once(w, 'go')) order(w, 'Drive the HQ toward the site', hq.dest);
      if (hq.arrived && !hq.deployed) { hq.deployed = true; order(w, 'Deploy the HQ', hq); v.depT = w.t; }
      if (!hq.deployed) return;
      const loop = p.feed === 'loop' || p.feed === 'ground';
      const mine = w.ents.filter(e => e.team === 0 && e.role === 'fighter');
      const main = mine.filter(e => !e.flank && !e.escort);
      const home = main.filter(e => !e.out && !e.resup && dist(e, e.home) < 46);
      const spawn = (u, w) => {
        if (loop && p.garrison === 'sorties' && (v.esc = v.esc || 0) < 2 && u.kind === 'tank') { v.esc++; u.escort = true; u.hold = true; u.leash = 150; u.home = { x: hq.x + 46, y: hq.y - 40 + v.esc * 34 }; return; }
        const k = v.slot++ % 9; u.hold = true; u.leash = 150; u.auto = loop;
        if (v.fwd) { u.hold = false; u.out = true; u.obj = ehq; u.home = { x: 690, y: 240 + (k % 3) * 30 }; }
        else u.home = { x: v.rally.x + (k % 3) * 22 - 22, y: v.rally.y + Math.floor(k / 3) * 22 - 22 };
      };
      const mix = ['tank', 'tank', 'arty'];
      if (!loop) {
        if (!v.out && (!hq.prod || hq.prod.left <= 0) && main.length < v.wave) { hq.prod = { kinds: [mix[(v.n = (v.n || 0) + 1) % 3]], left: 1, i: 0, onSpawn: spawn }; order(w, 'Build one more ' + (hq.prod.kinds[0] === 'arty' ? 'artillery piece' : 'tank'), hq); }
      } else if (once(w, 'queue')) {
        hq.prod = { kinds: mix, repeat: true, cap: 11, tag: 'army', i: 0, onSpawn: (u, w) => { u.tag = 'army'; spawn(u, w); } };
        order(w, 'Bays: tank, tank, artillery, on repeat', hq); order(w, 'Rally point just outside tower range', v.rally);
        order(w, 'Units come back at 25 % fuel or 40 % armour', hq);
        const lp = [{ x: 360, y: 300 }, { x: 470, y: 250 }, { x: 520, y: 300 }, { x: 470, y: 345 }];
        for (let i = 0; i < 2; i++) E(w, 'con', 0, hq.x + 20, hq.y + 30 + i * 14, { store: 'hq', reclaim: true, reach: 170, path: lp.map(q => ({ x: q.x, y: q.y + i * 10 })) });
        order(w, 'Two builders on Patrol: repair and reclaim along the line', lp[1]);
        if (p.garrison === 'sorties') order(w, 'Two tanks Guard the HQ', hq);
      }
      // the enemy garrison
      const gar = w.ents.filter(e => e.team === 1 && e.tag === 'gar');
      if (p.garrison === 'once') {
        if (!v.alarm && [...v.towers, ehq, ...gar].some(e => e.hitT)) { v.alarm = true; gar.forEach(e => { e.hold = false; e.obj = hq; e.nextObj = () => null; }); say(w, 'enemy', 'The guard pack comes out, once', ehq); }
      } else if (p.garrison === 'sorties') {
        if (!v.gatherT && w.t > v.nextSortie && gar.length >= 4) { v.gatherT = w.t + 5; v.sortie = gar.slice(0, Math.ceil(gar.length / 2)); v.sortie.forEach((e, i) => { e.tag = 'sortie'; e.home = { x: 588 + (i % 2) * 16, y: 250 + i * 16 }; e.leash = 60; }); say(w, 'enemy', 'A sortie gathers at the edge of the base', { x: 590, y: 270 }); }
        if (v.gatherT && w.t > v.gatherT) { v.gatherT = 0; v.nextSortie = w.t + 26; v.sortie.forEach(e => { e.hold = false; e.obj = hq; e.nextObj = () => null; }); say(w, 'enemy', 'The sortie runs at your HQ', hq); }
      } else if (p.garrison === 'ai') {
        if ([...v.towers, ehq, ...gar].some(e => e.hitT) && once(w, 'ai')) say(w, 'enemy', 'The base AI answers in force, and will not chase past its line', ehq);
        for (const e of gar) if (e.aggro && e.aggro.alive && dist(e.aggro, v.leash) > v.leash.r) e.aggroT = 0;
        for (let i = v.dead.length - 1; i >= 0; i--) { const q = v.dead[i]; if (w.t - q.t > 4 && ehq.alive) { v.dead.splice(i, 1); const g = ghost(w, q.kind, 1, q.x, q.y, store ? 'base' : null, q.props, (n) => { if (n.kind === 'tower') v.towers.push(n); }); if (once(w, 'airebuild')) say(w, 'enemy', 'The base AI rebuilds what it lost, from its own store', q); } }
        if (v.grow.length && w.t > v.growT && ehq.alive && (!store || base.metal > 60)) { v.growT = w.t + 26; const [x, y] = v.grow.shift(); ghost(w, 'tower', 1, x, y, store ? 'base' : null, { store: 'base', power: store, regen: store ? 0 : 3 }, (n) => v.towers.push(n)); say(w, 'enemy', 'The base AI has its builder add a tower to the perimeter', { x, y }); }
      } else if (p.garrison === 'gun') {
        if (v.radar.alive && w.t - v.depT > 2 && once(w, 'shell')) say(w, 'enemy', 'The radar sees your HQ: the long gun opens fire', v.batt);
        if (v.radar.alive && !v.radarRaid && home.filter(e => e.kind === 'tank').length >= 2) { v.radarRaid = true; home.filter(e => e.kind === 'tank').slice(0, 2).forEach(e => { e.flank = true; e.out = true; e.hold = false; e.prio = ['radar']; e.sight = 120; e.obj = v.radar; e.nextObj = (w, e) => { e.flank = false; e.out = false; e.hold = true; e.prio = null; e.sight = null; return null; }; }); order(w, 'Send 2 tanks to kill the radar', v.radar); }
        if (!v.radar.alive && once(w, 'blind')) say(w, 'auto', 'Radar down: the long gun cannot see the HQ', v.radar);
      }
      // cut the rim first when the base lives on a store
      if (store && !v.flanked && home.filter(e => e.kind === 'tank').length >= 3) {
        v.flanked = true; v.flankT = w.t;
        home.filter(e => e.kind === 'tank').slice(0, 3).forEach((e, i) => { e.flank = true; e.out = true; e.hold = false; e.prio = ['solar', 'mex']; e.sight = 135; e.path = [{ x: 470, y: 46 + i * 8 }, { x: 660, y: 24 + i * 6 }, { x: 815, y: 36 }, { x: 905, y: 150 }, { x: 940, y: 300 }, { x: 890, y: 400 }]; e.obj = ehq; });
        order(w, 'Send 3 tanks round the back: kill its solar, keep or kill its extractors', { x: 905, y: 170 });
      }
      const towersUp = v.towers.filter(t => t.alive && !t.dark).length;
      if (loop) {
        if (!v.fwd && (towersUp === 0 || w.t > 115) && home.length >= 4) {
          v.fwd = true; order(w, 'Move the rally point onto the base', ehq);
          main.forEach((e, i) => { e.hold = false; e.out = true; e.obj = ehq; e.home = { x: 690, y: 240 + (i % 3) * 30 }; });
        }
      } else {
        const softened = !store || !powered || !v.flanked || w.t - v.flankT > 30 || !mine.some(e => e.flank);
        if (!v.out && (main.length >= v.wave || (home.length >= 4 && w.t > 120)) && softened) { v.out = true; main.forEach(e => { e.out = true; e.hold = false; e.obj = ehq; }); order(w, 'Attack the base', ehq); }
        if (v.out && main.filter(e => e.out && e.kind !== 'arty').length <= 1) v.out = false;
        const hurt = mine.filter(e => (e.fuel < 12 || e.hp < e.max * 0.35) && !e.resup);
        if (hurt.length >= 2 && w.t > (v.pullT || 0)) { v.pullT = w.t + 6; hurt.forEach(e => { e.resup = true; e.resupT = w.t; }); order(w, 'Pull ' + hurt.length + ' damaged units back by hand', hurt[0]); }
      }
      if (loop && mine.some(e => e.resup) && once(w, 'autoresup')) auto(w, 'A hurt unit walks back to supply by itself', mine.find(e => e.resup));
      if (loop && w.reclaimed > 4 && once(w, 'recl')) auto(w, 'Builders reclaim the wrecks: metal back into the HQ', v.rally);
    },
    stats(w) { return [['Orders you gave', w.orders], ['Done by itself', w.autos + Math.round(w.reclaimed / 12)], ['Units lost', w.lost], ['Wrecks reclaimed', Math.round(w.reclaimed) + ' metal']]; },
  };

  // ------------------------------------------------------------------ scene 2: hold a site
  const hold = {
    id: 'hold', max: 95,
    init(w, p) {
      const R = w.rules, v = w.v; R.fuel = false; R.hqR = 150;
      const ai = p.defend === 'ai', towers = p.defend === 'towers' || ai, bay = p.mend === 'bay' || p.mend === 'ai';
      R.repair = ai;
      v.max = p.enemy === 'master' ? 240 : this.max;
      S(w, 'site', { metal: 120, energy: 260, capM: 300, capE: towers ? 520 : 300 }); S(w, 'hq', { metal: 150, energy: 300 }); S(w, 'den', { metal: 20, capM: p.enemy === 'master' ? 100 : 70, energy: 0 });
      S(w, 'west', { metal: 260, energy: 300 });
      v.site = { x: 440, y: 300, r: 280 };
      v.loop = [{ x: 560, y: 220 }, { x: 600, y: 300 }, { x: 520, y: 400 }, { x: 380, y: 390 }, { x: 330, y: 260 }, { x: 450, y: 180 }];
      const crew = (u, i) => Object.assign(u, { store: 'site', reclaim: true, tag: 'sitecon', zone: v.site, path: v.loop.slice(i * 3).concat(v.loop.slice(0, i * 3)).map(q => ({ x: q.x, y: q.y })) });
      // the Field HQ's properties: the first one's, and those of one raised again after a loss
      v.fhqProps = () => {
        const o = { store: 'site', label: 'Field HQ', gun: { range: 100, dmg: 4, rof: 0.6 }, floor: p.enemy === 'nothing' ? 0 : 100 };
        if (bay) o.prod = { kinds: ['con'], repeat: true, cap: 2, tag: 'sitecon', i: 0, keep: 150, onSpawn: (u, w) => { crew(u, u.id % 2); auto(w, p.mend === 'ai' ? 'Site AI: the bay replaces a lost builder' : 'The site bay builds a replacement builder', u); } };
        return o;
      };
      v.fhq = E(w, 'fieldhq', 0, 440, 300, v.fhqProps());
      v.plan = [];
      [[360, 240], [520, 240], [360, 360], [520, 360]].forEach(([x, y]) => v.plan.push({ kind: 'mex', x, y }));
      [[440, 212], [322, 300], [558, 300]].forEach(([x, y]) => v.plan.push({ kind: 'solar', x, y }));
      if (towers) [[592, 205], [612, 332], [505, 160], [665, 262]].forEach(([x, y]) => v.plan.push({ kind: 'tower', x, y }));
      for (const q of v.plan) q.e = E(w, q.kind, 0, q.x, q.y, { store: 'site', power: true, plan: q });
      // the site's own garrison, built by its bay and directed by its AI
      v.slots = ai ? [[474, 264], [406, 264], [474, 336], [406, 336]].map(([x, y]) => ({ x, y, e: null })) : [];
      v.join = (slot, x, y) => { slot.e = E(w, 'tank', 0, x, y, { hold: true, home: { x: slot.x, y: slot.y }, leash: 255, tag: 'garrison' }); return slot.e; };
      for (const s of v.slots) v.join(s, s.x, s.y);
      // a neighbouring held site, with a garrison of its own
      v.west = E(w, 'fieldhq', 0, 96, 92, { store: 'west', label: 'Neighbouring site', invuln: true, untarget: true });
      [[50, 52], [146, 50], [30, 100]].forEach(([x, y]) => E(w, 'mex', 0, x, y, { store: 'west', untarget: true })); E(w, 'solar', 0, 46, 138, { store: 'west', untarget: true });
      v.relief = [[150, 118], [172, 136], [150, 156], [128, 140], [194, 118], [196, 158]].map(([x, y], i) => E(w, i < 5 ? 'tank' : 'arty', 0, x, y, { hold: true, home: { x, y }, leash: 110, tag: 'relief' }));
      // what the neighbour's AI has its garrison do: stay home, muster, retake
      v.brief = (e) => { const go = v.rmode === 'retake'; e.hold = !go; e.obj = go ? { x: 420, y: 285 } : null; e.nextObj = () => null; e.prio = v.rmode === 'retake' ? ['hq', 'fieldhq'] : null; };
      v.sendRelief = (mode) => { v.rmode = mode; v.relief = v.relief.filter(e => e.alive); v.relief.forEach(v.brief); };
      if (p.neigh === 'relief') v.west.prod = { kinds: ['tank'], repeat: true, cap: 6, tag: 'relief', i: 0, onSpawn: (u) => { u.home = { x: 128 + (u.id % 5) * 18, y: 150 + (u.id % 2) * 18 }; u.leash = 110; v.relief.push(u); v.brief(u); } };
      v.leave = () => { for (const e of w.ents) if (e.leaveT && w.t > e.leaveT && !e.free) { e.free = true; e.exit = { x: 870, y: 90 }; e.obj = e.exit; e.sight = 0; e.aggroT = 0; e.prio = null; } };
      v.den = E(w, 'ehq', 1, 890, 66, { invuln: true, untarget: true, store: 'den', label: 'Neighbouring enemy base' });
      if (p.enemy !== 'nothing') [[812, 40], [930, 140], [836, 132]].forEach(([x, y]) => E(w, 'mex', 1, x, y, { store: 'den', rate: 1.5 }));
      v.hq = E(w, 'hq', 0, 215, 462, { store: 'hq', deployed: true, label: 'Your mobile HQ', gun: { range: 105, dmg: 6, rof: 0.5 } });
      v.guards = [[300, 410], [330, 430], [360, 410], [390, 432]].map(([x, y]) => E(w, 'tank', 0, x, y, { hold: true, home: { x: x + 150, y: y - 160 }, leash: 240 }));
      v.pcon = E(w, 'con', 0, 260, 430, { store: 'site', guard: v.hq, gx: 44, gy: -24 });
      if (p.mend !== 'nobody') for (let i = 0; i < 2; i++) crew(E(w, 'con', 0, 470 + i * 20, 330), i);
      w.onDeath = (w, o) => { if (o.plan) { o.plan.e = null; o.plan.deadT = w.t; } };
      v.raids = 0; v.clock = 0;
    },
    direct(w, dt) {
      const p = w.picks, v = w.v, here = p.presence === 'here', fhq = v.fhq, den = w.stores.den, site = w.stores.site;
      const ai = p.defend === 'ai', master = p.enemy === 'master', relief = p.neigh === 'relief';
      if (v.lost) return this.lost(w, dt);
      if (!fhq.alive) { if (!master) return finish(w, 'Site lost', false); v.lost = { t: w.t }; return; }
      if (v.retakenT && w.t - v.retakenT > 12) return finish(w, 'Site lost, then retaken', true);
      if (w.t > v.max) return finish(w, v.retakenT ? 'Site lost, then retaken' : fhq.shut ? 'Site dark, not lost' : 'Site held', true);
      if (once(w, 'setup')) {
        if (p.defend === 'towers') order(w, 'Lay out 4 towers and a battery, once', v.plan[9]);
        if (ai) order(w, 'Lay out the site once: where each tower, extractor and collector goes', v.plan[9]);
        if (ai) auto(w, 'Site AI takes over: it runs the garrison and keeps your layout standing', fhq);
        if (p.mend === 'patrol' || p.mend === 'bay') order(w, 'Draw a Patrol loop for 2 builders', v.loop[1]);
        if (p.mend === 'bay') order(w, 'Site bay: builders on repeat, spend only above half the store', fhq);
        if (p.mend === 'ai') auto(w, 'Site AI: two builders from the bay mend and rebuild to your layout', v.loop[1]);
      }
      if (!here && w.t > 2.5 && once(w, 'leave')) {
        say(w, 'you', 'You drive on to the next site', v.hq); v.hq.deployed = false; v.hq.free = true; v.hq.dest = { x: -90, y: 462 };
        v.guards.forEach((e, i) => { e.hold = false; e.free = true; e.home = null; e.obj = { x: -60, y: 430 + i * 12 }; e.sight = 0; });
        v.pcon.free = true; v.pcon.guard = null; v.pcon.path = [{ x: -60, y: 440 }];
      }
      const foes = w.ents.filter(e => e.alive && e.team === 1 && e.role === 'fighter' && dist(e, v.site) < v.site.r + 20);
      // the site's AI: the garrison meets what comes in and stays inside the site; the bay refills it
      if (ai) {
        if (foes.length && !v.alarm) { v.alarm = true; auto(w, 'Site AI: garrison to the threatened side; it does not chase past the site edge', foes[0]); }
        if (!foes.length) v.alarm = false;
        const free = v.slots.find(s => !s.e || !s.e.alive);
        if (free && !fhq.shut && site.metal > 150) {
          const take = Math.min(11 * dt, site.metal - 150); site.metal -= take; v.gprog = (v.gprog || 0) + take / U.tank.cost;
          if (v.gprog >= 1) { v.gprog = 0; auto(w, 'Site AI: the bay replaces a lost garrison tank', v.join(free, fhq.x + 24, fhq.y)); }
        }
      }
      // the enemy pays for its raids out of its own extractors
      if (p.enemy !== 'nothing') {
        if (!v.gatherT && den.metal >= den.capM - 0.5) {
          den.metal = 0; v.raids++; v.gatherT = w.t + 5; const n = Math.min(master ? 11 : 8, 5 + v.raids);
          v.pack = []; for (let i = 0; i < n; i++) v.pack.push(E(w, 'raider', 1, 836 + (i % 3) * 16, 96 + Math.floor(i / 3) * 16, { hold: true, home: { x: 800 + (i % 3) * 16, y: 150 + Math.floor(i / 3) * 16 }, leash: 50, sight: 120 }));
          say(w, 'enemy', 'The enemy store is full: raid ' + v.raids + ' gathers, ' + n + ' strong', { x: 815, y: 160 });
          if (master) {
            const m = Math.min(8, 2 + v.raids);
            for (let i = 0; i < m; i++) v.pack.push(E(w, 'raider', 1, 985 + (i % 2) * 16, 440 + Math.floor(i / 2) * 16, { hold: true, home: { x: 800 + (i % 2) * 16, y: 440 + Math.floor(i / 2) * 16 }, leash: 50, sight: 120 }));
            say(w, 'enemy', 'Master AI: a roving gang of ' + m + ' is called in from the south-east to strike with it', { x: 810, y: 450 });
          }
        }
        if (v.gatherT && w.t > v.gatherT) {
          // with its mobile HQ on the ground the master AI stops raiding for income and goes for the site
          const allIn = master && v.ehq && v.ehq.alive && v.ehq.deployed;
          v.gatherT = 0; v.pack.forEach(e => { e.hold = false; e.prio = allIn ? ['tower', 'fieldhq'] : ['mex', 'solar']; e.sight = 230; e.obj = fhq; if (allIn) e.strike = true; else e.leaveT = w.t + 30; e.nextObj = () => null; });
          say(w, 'enemy', allIn ? 'Master AI: all in. Both go for the towers and the Field HQ, and stay' : master ? 'Master AI: both strike at the same moment, from two sides' : 'The raid marches on the rim extractors', v.plan[1]);
        }
        v.leave();
        // a beaten site shuts, mends itself and relights: a raid alone never takes it
        if (!fhq.shut && fhq.hp <= fhq.max * 0.2 + 1) { fhq.shut = true; fhq.untarget = true; for (const q of v.plan) if (q.e && q.kind !== 'tower') q.e.off = true; say(w, 'auto', 'Field HQ at 20 % armour: the site shuts and mends itself', fhq); }
        if (fhq.shut && !v.breach) { fhq.hp += 16 * dt; if (fhq.hp >= fhq.max * 0.5 && !(v.ehq && v.ehq.alive)) { fhq.shut = false; fhq.untarget = false; for (const q of v.plan) if (q.e) q.e.off = false; say(w, 'auto', 'The site relights at 50 % armour', fhq); } if (fhq.hp > fhq.max * 0.5) fhq.hp = fhq.max * 0.5; }
      }
      if (p.enemy === 'siege' || master) {
        if (v.raids >= 2 && once(w, 'siege')) { v.ehq = E(w, 'hq', 1, 880, 100, { dest: { x: 748, y: 150 }, label: 'Enemy mobile HQ', hp: 420, max: 420, gun: { range: 105, dmg: 6, rof: 0.5 }, prod: { kinds: ['raider'], repeat: true, cap: 7, tag: 'siege', i: 0, ox: -34, onSpawn: (u, w) => { u.obj = w.v.fhq; u.prio = ['tower', 'fieldhq']; u.nextObj = () => null; } } }); say(w, 'enemy', (master ? 'Master AI: its' : 'The enemy sends its') + ' own mobile HQ sets out to retake the site', v.ehq); }
        if (v.ehq && v.ehq.alive) {
          if (v.ehq.arrived && !v.ehq.deployed) { v.ehq.deployed = true; say(w, 'enemy', 'It unfolds outside tower range and starts building', v.ehq); if (here) { order(w, 'Break the siege: attack the enemy HQ', v.ehq); v.guards.forEach(e => { e.hold = false; e.obj = v.ehq; e.nextObj = () => null; }); } }
          if (fhq.shut && v.ehq.deployed) {
            v.clock += dt;
            if (master) {
              if (once(w, 'clock')) say(w, 'enemy', 'The site is shut with an enemy HQ beside it: its units close on the Field HQ', fhq);
              if (v.clock > 8 && !v.breach) { v.breach = true; fhq.floor = 0; fhq.untarget = false; say(w, 'enemy', 'Nothing relieved it: the shut Field HQ can now be destroyed', fhq); }
            } else {
              if (once(w, 'clock')) say(w, 'enemy', 'A clock runs over the shut site: relieve it or lose it', fhq);
              if (v.clock > 20) { fhq.alive = false; return finish(w, 'Site retaken by the enemy', false); }
            }
          }
        } else { v.clock = 0; if (v.breach) { v.breach = false; fhq.floor = 100; fhq.untarget = fhq.shut; } }
      }
      // mending
      for (const q of v.plan) {
        if (q.e || q.ghost || q.deadT == null) continue;
        const done = (n) => { q.e = n; q.ghost = null; q.deadT = null; n.off = v.fhq.shut && q.kind !== 'tower'; };
        if (p.mend !== 'nobody') { if (w.t - q.deadT > 1.5) { q.ghost = ghost(w, q.kind, 0, q.x, q.y, 'site', { store: 'site', power: true, plan: q }, (n) => { done(n); w.rebuilt++; }); auto(w, (p.mend === 'ai' ? 'Site AI: rebuild the ' + NAME[q.kind] + ' where you laid it out' : 'Rebuild ordered where the ' + NAME[q.kind] + ' stood'), q); } }
        else if (here && w.t - q.deadT > 4 && v.pcon.alive) { v.pcon.guard = null; v.pcon.path = [{ x: 300, y: 420 }]; q.ghost = ghost(w, q.kind, 0, q.x, q.y, 'site', { store: 'site', power: true, plan: q }, done); order(w, 'Rebuild the lost ' + NAME[q.kind] + ' by hand', q); }
      }
      if (p.mend !== 'nobody' && !w.ents.some(e => e.tag === 'sitecon') && w.ghosts.length && once(w, 'nocrew')) say(w, 'auto', 'No builders left: wrecks pile up and nothing is mended', v.site);
      const tw = v.plan.filter(q => q.kind === 'tower' && q.e);
      if (tw.length && tw.filter(q => q.e.dark).length >= 2 && w.t > (v.darkT || 0)) { v.darkT = w.t + 20; say(w, 'auto', 'Energy short: the towers fire only as fast as the solar feeds them', tw[0]); }
    },
    // The Field HQ has fallen. The enemy's mobile HQ takes the ground as a player would; a
    // neighbouring site's garrison, or the player's own force if it is there, takes it back.
    lost(w, dt) {
      const p = w.picks, v = w.v, L = v.lost, ehq = v.ehq, here = p.presence === 'here', relief = p.neigh === 'relief';
      const force = relief ? v.relief : here ? v.guards : null;
      if (once(w, 'lost')) {
        say(w, 'enemy', 'The Field HQ falls: the site is nobody\'s, and your layout goes dark', v.site);
        for (const q of v.plan) if (q.e) { q.e.off = true; q.e.untarget = true; }
        for (const g of w.ghosts.slice()) if (g.team === 0) { w.ghosts.splice(w.ghosts.indexOf(g), 1); for (const q of v.plan) if (q.ghost === g) q.ghost = null; }
        if (ehq && ehq.alive) { ehq.deployed = false; ehq.arrived = false; ehq.dest = { x: 500, y: 296 }; }
        if (force) {
          if (relief) { auto(w, 'The neighbouring site\'s AI: the site next door is lost. It musters 10 at home and waits for the gangs to move on', v.west); v.west.prod.cap = 10; v.west.prod.boost = 2.2; v.sendRelief('muster'); }
          else { order(w, 'Retake the site: destroy the enemy HQ, then rebuild the Field HQ', v.site); force.forEach(e => { if (e.alive) { e.hold = false; e.prio = ['hq', 'fieldhq']; e.obj = { x: 420, y: 290 }; e.nextObj = () => null; } }); }
        }
      }
      v.leave();
      if (relief) {
        const n = v.relief.filter(e => e.alive).length, gangs = w.ents.filter(e => e.alive && e.strike && !e.free).length;
        if (v.rmode === 'muster' && n >= 10 && gangs < 4) { v.sendRelief('retake'); auto(w, 'Mustered, and the gangs are gone: ' + n + ' march together on the lost site', v.west); }
        else if (v.rmode === 'retake' && n < 4) { v.sendRelief('muster'); auto(w, 'Beaten back: the neighbour\'s AI musters again before it returns', v.west); }
      }
      const holds = v.efhq && v.efhq.alive, hqUp = ehq && ehq.alive;
      if (hqUp && !holds && !v.eghost && ehq.arrived && !ehq.deployed) {
        ehq.deployed = true;
        v.eghost = ghost(w, 'fieldhq', 1, 440, 300, null, { label: 'Enemy Field HQ', store: 'den', gun: { range: 100, dmg: 4, rof: 0.6 } }, (n) => { v.efhq = n; v.eghost = null; L.takenT = w.t; say(w, 'enemy', 'The enemy\'s own Field HQ stands: the site is theirs. The gangs rove on; a garrison stays', n); for (const e of w.ents) if (e.strike) e.leaveT = w.t + 3; }, ehq);
        say(w, 'enemy', 'Its mobile HQ unfolds in the middle and raises a Field HQ, as a player would', ehq);
      }
      if (!hqUp && v.eghost) { w.ghosts.splice(w.ghosts.indexOf(v.eghost), 1); v.eghost = null; }
      if (w.t > v.max + (force ? 60 : 0)) return finish(w, holds ? 'Site lost: the enemy holds it' : 'Site lost: nobody holds it', false);
      if (!force) {
        if (holds && w.t - L.takenT > 4) return finish(w, 'Site lost: the enemy holds it', false);
        if (!hqUp && !holds && w.t - L.t > 6) return finish(w, 'Site lost: nobody holds it', false);
        return;
      }
      if (!relief && !force.some(e => e.alive)) return finish(w, holds ? 'Site lost: the enemy holds it' : 'Site lost: nobody holds it', false);
      // the ground cleared, a builder raises the Field HQ again and the layout comes back with it
      if (v.rghost && relief && !v.wcon.alive) v.wcon = E(w, 'con', 0, v.west.x + 30, v.west.y + 24, { store: 'west' });
      if (v.rghost && (hqUp || holds)) { w.ghosts.splice(w.ghosts.indexOf(v.rghost), 1); v.rghost = null; }
      if (!hqUp && !holds && !v.rghost) {
        v.rghost = ghost(w, 'fieldhq', 0, 440, 300, relief ? 'west' : 'hq', v.fhqProps(), (n) => {
          v.fhq = n; v.lost = null; v.rghost = null; v.efhq = null; v.retakenT = w.t; v.clock = 0; v.breach = false; w.flags.lost = 0; w.flags.clock = 0;
          for (const q of v.plan) if (q.e) { q.e.off = false; q.e.untarget = false; }
          if (relief) { v.west.prod.cap = 6; v.west.prod.boost = 1; v.sendRelief('home'); } else force.forEach(e => { e.hold = true; e.obj = null; e.prio = null; });
          auto(w, relief ? 'Retaken: the site\'s AI relights your layout and rebuilds what is missing' : 'Retaken: the site relights with your layout', n);
        });
        if (relief) { v.wcon = E(w, 'con', 0, v.west.x + 30, v.west.y + 24, { store: 'west' }); auto(w, 'The ground is clear: a builder from the neighbouring site raises a new Field HQ', v.wcon); }
        else { v.pcon.guard = null; v.pcon.path = [{ x: 300, y: 420 }]; order(w, 'Build a new Field HQ in the middle', v.site); }
      }
    },
    stats(w) { return [['Orders you gave', w.orders], ['Done by itself', w.autos], ['Buildings lost', w.lostB], ['Rebuilt by itself', w.rebuilt], ['Metal produced', Math.round(w.stores.site.made)]]; },
  };

  // ------------------------------------------------------------------ scene 3: supply network
  const supply = {
    id: 'supply', max: 110,
    init(w, p) {
      const R = w.rules, v = w.v; R.fuel = false; R.hqR = 150; R.hqM = 2;
      S(w, 'city', { metal: 20, energy: 900, capM: 99999, capE: 999 }); S(w, 'den', { metal: 0, capM: 99999 });
      S(w, 'A', { metal: 160, energy: 200 }); S(w, 'B', { metal: 160, energy: 200 }); S(w, 'hq', { metal: 40, energy: 300 });
      v.city = E(w, 'city', 0, 95, 280, { store: 'city', label: 'City' });
      const site = (id, x, y, lab) => { const f = E(w, 'fieldhq', 0, x, y, { store: id, label: lab }); [[-62, -34], [62, -34], [0, 62]].forEach(([dx, dy]) => E(w, 'mex', 0, x + dx, y + dy, { store: id })); E(w, 'solar', 0, x - 70, y + 40, { store: id }); return f; };
      v.A = site('A', 430, 112, 'Site A'); v.B = site('B', 430, 438, 'Site B');
      v.hq = E(w, 'hq', 0, 770, 280, { store: 'hq', deployed: true, label: 'Your HQ at the front', floor: 300, gun: { range: 105, dmg: 6, rof: 0.5 } });
      const front = (u) => { const k = v.fs = (v.fs || 0) + 1; u.tag = 'front'; u.hold = true; u.leash = 190; u.home = { x: 850 + (k % 2) * 20, y: 190 + (k % 6) * 34 }; };
      v.hq.prod = { kinds: ['tank'], repeat: true, cap: 16, tag: 'front', i: 0, onSpawn: front };
      for (let i = 0; i < 4; i++) front(E(w, 'tank', 0, 830, 220 + i * 30));
      v.den = E(w, 'ehq', 1, 640, 34, { invuln: true, untarget: true, store: 'den', label: p.enemy === 'chance' ? 'Enemy camp' : 'Enemy base' });
      v.lost = []; v.nextFront = 5; v.nextRaid = 16; v.cuts = 0; v.dtow = 0;
      w.onDeath = (w, o) => { if (o.kind === 'truck') v.lost.push({ o, t: w.t }); if (o.kind === 'pylon' && o.site) { o.site.e = null; o.site.deadT = w.t; v.cuts++; say(w, 'auto', 'ALERT: a link is cut', o); } };
      if (p.enemy === 'chance') { const lp = [{ x: 600, y: 120 }, { x: 700, y: 170 }, { x: 610, y: 215 }, { x: 540, y: 150 }]; for (let i = 0; i < 3; i++) E(w, 'raider', 1, 620 + i * 14, 80, { path: lp.map(q => ({ x: q.x, y: q.y })), loop: true, sight: 110 }); }
    },
    trucks(w, f, a, b, n) { f.prod = { kinds: ['truck'], repeat: true, cap: n, tag: 'trk' + a.store, i: 0, ox: 26, oy: 22, onSpawn: (u) => { u.cargo = 0; u.ri = 0; u.route = [{ x: a.x + 26, y: a.y + 22, store: a.store, act: 'load', keep: a.keep || 0 }, { x: b.x + (b.ox || 30), y: b.y + (b.oy || 0), store: b.store, act: 'unload' }]; } }; },
    line(w, a, b, share) {
      const n = Math.max(2, Math.round(dist(a, b) / 64)), sites = [];
      for (let i = 1; i < n; i++) sites.push({ x: a.x + (b.x - a.x) * i / n, y: a.y + (b.y - a.y) * i / n, e: null });
      const L = { a: a.store, b: b.store, ax: a.x, ay: a.y, bx: b.x, by: b.y, rate: 5, tier: 1, sites, flow: 0, share };
      w.links.push(L); E(w, 'con', 0, a.x + 20, a.y + 20, { store: a.store, tag: 'layer', free: false });
      for (const q of sites) q.ghost = ghost(w, 'pylon', 0, q.x, q.y, a.store, { site: q, link: L }, (n) => { q.e = n; q.ghost = null; q.deadT = null; });
      return L;
    },
    direct(w, dt) {
      const p = w.picks, v = w.v, city = { x: 95, y: 280, store: 'city' }, hqp = { x: 770, y: 280, store: 'hq', ox: -30, oy: 26 };
      const A = { x: 430, y: 112, store: 'A' }, B = { x: 430, y: 438, store: 'B' };
      const steer = p.steer === 'tiers', guard = p.enemy === 'guard', crews = p.enemy === 'raids' || guard;
      if (w.t > this.max) return finish(w, 'After ' + this.max + ' seconds of play', true);
      if (w.t > 1 && once(w, 'carry')) {
        if (p.carry === 'line') { order(w, 'Builders raise relay posts: Site A to the city', A); this.line(w, A, city); order(w, 'Relay posts: Site B to the city', B); this.line(w, B, city); }
        if (p.carry === 'trucks') { order(w, 'Site A bay: trucks on repeat, looping to the city', A); this.trucks(w, v.A, A, city, 2); order(w, 'Site B bay: trucks on repeat, looping to the city', B); this.trucks(w, v.B, B, city, 2); }
        if (p.carry === 'touch') say(w, 'auto', 'WASTE: no HQ is parked at the sites, so their stores fill and spill', A);
      }
      if (w.t > 3 && p.front === 'feed' && once(w, 'front')) {
        if (p.carry === 'line') { order(w, 'Plug the HQ in: relay posts from the city to the front', hqp); v.hqLine = this.line(w, { x: 95, y: 280, store: 'city' }, { x: 770, y: 280, store: 'hq' }, steer ? null : 0.5); }
        else { order(w, 'City bay: trucks on repeat, looping to my HQ', hqp); this.trucks(w, v.city, { x: 100, y: 262, store: 'city', keep: steer ? 0 : 60 }, hqp, 2); }
        for (let i = 0; i < 2; i++) E(w, 'con', 0, 740, 250 + i * 20, { store: 'hq', guard: v.hq, gx: 12 + i * 22, gy: -34, tag: 'help' });
        order(w, 'Two builders Guard the HQ: they assist its bays', v.hq);
      }
      if (steer && w.t > 4 && once(w, 'prio')) { order(w, 'Priorities: 1 my HQ, 2 the city', v.hq); }
      if (steer) for (const L of w.links) if (L.tier < 2 && L.fullT > 6 && w.t > (v.upT || 0)) { v.upT = w.t + 5; L.tier = 2; L.rate = 10; L.fullT = 0; order(w, 'The amber link is the bottleneck: upgrade it to Mk 2', { x: (L.ax + L.bx) / 2, y: (L.ay + L.by) / 2 }); }
      // pressure on the front, so the HQ always wants metal
      if (w.t > v.nextFront) { v.nextFront = w.t + 6.5; for (let i = 0; i < 5; i++) E(w, 'raider', 1, 975, 180 + w.rnd() * 200, { obj: v.hq, nextObj: () => null, sight: 170 }); }
      // what the enemy does to the network
      const net = () => w.ents.filter(e => e.team === 0 && (e.kind === 'truck' || (e.kind === 'pylon' && !e.captured)));
      if (p.enemy !== 'chance' && w.t > v.nextRaid) {
        v.nextRaid = w.t + 22; const t = net(); let obj = v.A;
        if (t.length) { const busy = w.links.slice().sort((a, b) => b.flow - a.flow)[0]; const on = busy ? t.filter(e => e.link === busy) : []; obj = (on.length ? on : t)[Math.floor(w.rnd() * (on.length || t.length))]; }
        const cap = p.enemy === 'siphon' && obj.kind === 'pylon';
        for (let i = 0; i < 4; i++) E(w, 'raider', 1, 626 + i * 14, 70, cap ? { obj, sight: 0, taker: obj, nextObj: () => null } : { obj, prio: ['truck', 'pylon', 'con'], sight: 150, leaveT: w.t + 26, nextObj: (w, e) => { const t = net(); return t.length ? t.sort((a, b) => dist(a, e) - dist(b, e))[0] : null; } });
        say(w, 'enemy', cap ? 'Raiders leave to capture a relay post' : 'Raiders leave for the busiest link', v.den);
      }
      for (const e of w.ents) {
        if (e.leaveT && w.t > e.leaveT && !e.free) { e.free = true; e.exit = { x: 640, y: 50 }; e.obj = e.exit; e.sight = 0; e.aggroT = 0; e.prio = null; }
        if (e.taker && e.taker.alive && !e.taker.captured && dist(e, e.taker) < 30) { e.taker.captured = true; e.taker.untarget = true; v.capT = w.t; v.capPost = e.taker; say(w, 'enemy', 'A relay post is captured: the line now feeds the enemy base', e.taker); }
        if (e.taker && e.taker.captured) { e.sight = 150; e.hold = true; e.home = { x: e.taker.x + ((e.id % 3) - 1) * 16, y: e.taker.y - 16 + (e.id % 2) * 30 }; e.leash = 90; }
      }
      if (v.capPost && v.capPost.captured) {
        if (w.t - v.capT > 6 && once(w, 'retake' + v.capPost.id)) { v.relief = w.ents.filter(e => e.tag === 'front').slice(0, 4); v.relief.forEach(e => { e.hold = false; e.obj = { x: v.capPost.x, y: v.capPost.y + 20 }; e.sight = 200; }); order(w, 'Retake the captured post: 4 tanks leave the front', v.capPost); }
        const near = w.ents.some(e => e.team === 1 && dist(e, v.capPost) < 110), mineNear = w.ents.some(e => e.team === 0 && e.role === 'fighter' && dist(e, v.capPost) < 60);
        if (!near && mineNear) { v.capPost.captured = false; v.capPost.untarget = false; say(w, 'auto', 'Post retaken: the line feeds the city again', v.capPost); (v.relief || []).forEach(e => { if (e.alive) { e.obj = null; e.hold = true; } }); }
        const d = w.stores.den; if (d.recv - v.dtow * 45 > 45 && v.dtow < 4) { const k = v.dtow++; E(w, 'tower', 1, 560 + k * 44, 86 + (k % 2) * 30, {}); say(w, 'enemy', 'The siphoned metal buys the enemy a tower', v.den); }
      }
      // towers along the line draw on the line: a cut link's towers go dark. A builder stationed
      // at each mends what stands inside its circle.
      if (guard && w.t > 6 && once(w, 'guard')) {
        const at = [{ x: 262, y: 170, L: w.links.find(L => L.a === 'A') }, { x: 262, y: 390, L: w.links.find(L => L.a === 'B') }];
        if (v.hqLine) at.push({ x: 330, y: 254, L: v.hqLine }, { x: 560, y: 254, L: v.hqLine });
        for (const q of at) { ghost(w, 'tower', 0, q.x, q.y, 'city', { store: 'city', power: true, line: q.L }); E(w, 'con', 0, 120, 290, { store: 'city', reclaim: true, tag: 'crew', area: true, zone: { x: q.x, y: q.y + 24, r: 135 }, reach: 135, path: [{ x: q.x + 18, y: q.y + 30 }] }); }
        order(w, 'Place ' + at.length + ' towers along the line: they draw on the line\'s energy', at[0]);
        order(w, 'Station a builder at each on an area repair order', at[1]);
      }
      const dark = w.ents.find(e => e.kind === 'tower' && e.team === 0 && e.line && !e.line.ok);
      if (dark && w.t > (v.darkT || 0)) { v.darkT = w.t + 12; say(w, 'auto', 'The link is cut: its towers go dark until the post is back', dark); }
      // crews on Patrol mend the line; without them every break is a job for you
      if (crews && !guard && w.t > 6 && once(w, 'crew')) {
        const lp = p.carry === 'touch' ? [{ x: 430, y: 170 }, { x: 430, y: 380 }] : [{ x: 400, y: 150 }, { x: 250, y: 215 }, { x: 150, y: 280 }, { x: 250, y: 345 }, { x: 400, y: 410 }, { x: 520, y: 285 }];
        for (let i = 0; i < 2; i++) { E(w, 'con', 0, 150 + i * 16, 300, { store: 'city', reclaim: true, tag: 'crew', path: lp.slice(i * 3).concat(lp.slice(0, i * 3)).map(q => ({ x: q.x, y: q.y })) }); }
        order(w, 'Two builders on Patrol along the line: repair, rebuild, reclaim', lp[1]);
      }
      for (let i = v.lost.length - 1; i >= 0; i--) if (w.t - v.lost[i].t > 0.1) { v.lost.splice(i, 1); if (once(w, 'trk')) auto(w, 'The bay replaces a lost truck from its repeat queue', v.A); }
      for (const L of w.links) for (const q of L.sites) {
        if (q.e || q.ghost || q.deadT == null) continue;
        if (w.t - q.deadT > (crews ? 1.5 : 8)) {
          q.ghost = ghost(w, 'pylon', 0, q.x, q.y, L.a, { site: q, link: L }, (n) => { q.e = n; q.ghost = null; q.deadT = null; });
          if (crews) auto(w, guard ? 'The local builder rebuilds the post inside its repair area' : 'The Patrol crew walks up and rebuilds the post', q); else order(w, 'Send a builder to rebuild the broken post', q);
          if (crews && !guard && v.cuts >= 2 && once(w, 'tw' + w.links.indexOf(L))) { ghost(w, 'tower', 0, q.x + 26, q.y - 22, 'city', { store: 'city' }); order(w, 'Raids recur here: add a tower beside the post', q); }
        }
      }
      for (const e of w.ents) if (e.kind === 'pylon' && !e.link && e.site) e.link = w.links.find(L => L.sites.includes(e.site));
    },
    stats(w) { const s = w.stores; return [['Orders you gave', w.orders], ['Done by itself', w.autos], ['Metal brought home', Math.round(s.city.recv)], ['Spilled at the sites', Math.round(s.A.spill + s.B.spill)], ['Tanks built at the front', w.built.tank || 0], ['Lost to the enemy', Math.round(w.siphoned)]]; },
  };

  // ------------------------------------------------------------------ scene 4: the war
  const war = {
    id: 'war', max: 230,
    init(w, p) {
      const R = w.rules, v = w.v; R.fuel = false; R.repair = true; R.hqR = 135; R.hqM = 7;
      S(w, 'hq', { metal: 220, energy: 300, capM: 400 }); S(w, 'city', { metal: 0, capM: 9999, energy: 900, capE: 999 });
      v.city = E(w, 'city', 0, 70, 285, { store: 'city', label: 'Home city' });
      v.held = []; v.fields = [];
      v.own = p.goal === 'setback'; v.setbacks = 0;
      v.hq = this.mkHq(w, p, 330, 290);
      this.take(w, { x: 215, y: 135 }, true); this.take(w, { x: 235, y: 440 }, true);
      [[520, 125], [610, 415], [800, 265]].forEach(([x, y], i) => { const f = { x, y, i }; this.raise(w, f); v.fields.push(f); });
      E(w, 'hq', 2, 120, 470, { deployed: true, supR: 80, label: 'Westwatch (AI ally)' });
      v.ww = [0, 1, 2, 3].map(i => E(w, 'tank', 2, 150 + (i % 2) * 18, 430 + Math.floor(i / 2) * 18, { hold: true, home: { x: 150 + (i % 2) * 18, y: 430 + Math.floor(i / 2) * 18 }, leash: 90 }));
      if (p.goal === 'gun') v.gun = E(w, 'gunframe', 1, 905, 82, { label: 'The Gun', prog: 0, untarget: true });
      v.stage = 0; v.state = 'move'; v.camp = []; v.nextRaid = 18; v.rep = 0;
      w.onDeath = (w, o) => { if (o.camp) { o.camp.e = null; o.camp.deadT = w.t; } };
    },
    mkHq(w, p, x, y) {
      const v = w.v, mods = p.hq === 'modules';
      const hq = E(w, 'hq', 0, x, y, { store: 'hq', label: 'Your mobile HQ', gun: mods ? { range: 250, dmg: 16, rof: 2.2, splash: 22 } : { range: 105, dmg: 6, rof: 0.5 }, pods: mods });
      hq.prod = { kinds: ['tank', 'tank', 'arty'], repeat: true, cap: 8, tag: 'army', i: 0, boost: mods ? 1.5 : 1, onSpawn: (u) => { u.army = true; u.hold = true; u.leash = 150; u.k = v.ak = (v.ak || 0) + 1; } };
      return hq;
    },
    // an enemy field. Under "set back, never beaten" its strength is its depth: the further east, the harder
    raise(w, f) {
      const lvl = w.v.own ? f.i : 0, x = f.x, y = f.y;
      f.hq = E(w, 'ehq', 1, x, y, { hp: 300 + lvl * 250, max: 300 + lvl * 250, gun: lvl > 1 ? { range: 235, dmg: 12, rof: 2.4, splash: 20 } : undefined, label: w.v.own ? 'Enemy field, level ' + (lvl + 1) : 'Enemy field' });
      f.parts = [[-46, 30], [-30, -44], [-62, -8], [-8, 54]].slice(0, 2 + lvl).map(([dx, dy]) => E(w, 'tower', 1, x + dx, y + dy, {}));
      for (let k = 0; k < 3 + lvl * 2; k++) { const hx = x - 20 + (k % 4) * 22, hy = y + 44 + Math.floor(k / 4) * 18; f.parts.push(E(w, 'raider', 1, hx, hy, { hold: true, home: { x: hx, y: hy }, leash: 130, sight: 140 })); }
      [[40, -30], [44, 30]].forEach(([dx, dy]) => f.parts.push(E(w, 'mex', 1, x + dx, y + dy, {})));
    },
    take(w, f, quiet) {
      const v = w.v, id = 'f' + v.held.length; S(w, id, { metal: 100, energy: 200 });
      const h = { x: f.x, y: f.y, id, fhq: E(w, 'fieldhq', 0, f.x, f.y, { store: id, label: 'Held field', gun: { range: 100, dmg: 4, rof: 0.6 } }) };
      [[40, -30], [44, 30], [-44, -22]].forEach(([dx, dy]) => E(w, 'mex', 0, f.x + dx, f.y + dy, { store: id }));
      v.held.push(h);
      if (w.picks.allies === 'regiments') {
        const prev = v.held.length > 1 ? v.held[v.held.length - 2] : { x: 70, y: 285 };
        const lp = [{ x: f.x - 30, y: f.y + 50 }, { x: (f.x + prev.x) / 2 + 30, y: (f.y + prev.y) / 2 }, { x: prev.x + 40, y: prev.y + 40 }, { x: (f.x + prev.x) / 2 - 30, y: (f.y + prev.y) / 2 + 20 }];
        h.loop = lp;
        h.fhq.prod = { kinds: ['tank'], repeat: true, cap: 5, tag: 'reg' + id, team: 2, i: 0, ox: -28, oy: 26, keep: 30, onSpawn: (u) => { u.path = lp.map(q => ({ x: q.x, y: q.y })); u.loop = true; u.sight = 190; } };
        if (!quiet) auto(w, 'The new field raises its own regiment and sends it on its loop', f);
      }
      return h;
    },
    direct(w, dt) {
      const p = w.picks, v = w.v, ai = p.hq === 'campai', plan = p.hq === 'camp' || ai;
      if (v.own && w.t > 300) return finish(w, 'The war goes on: ' + v.fields.filter(q => q.h && q.h.fhq.alive).length + ' of 3 enemy fields are yours', true);
      if (!v.own && w.t > this.max) return finish(w, 'Out of time', false);
      if (!v.hq.alive) {
        if (!v.own) return finish(w, 'Your HQ was destroyed', false);
        // no defeat: the HQ is lost, a new one leaves the home city
        if (v.hqDeadT == null) { v.hqDeadT = w.t; v.setbacks++; say(w, 'enemy', 'Your HQ is destroyed', v.hq); for (const c of v.camp) { if (c.ghost) w.ghosts.splice(w.ghosts.indexOf(c.ghost), 1); if (c.e) c.e.camp = null; } v.camp = []; }
        if (w.t - v.hqDeadT > 4) { v.hq = this.mkHq(w, p, 120, 285); v.hqDeadT = null; v.state = 'move'; v.sent = false; v.go = false; v.pack = []; w.stores.hq.metal = Math.max(w.stores.hq.metal, 150); w.ents.forEach(e => { if (e.army) { e.out = false; e.hold = true; e.obj = null; } }); auto(w, 'A new HQ rolls out of the home city: set back, not beaten', v.hq); }
      }
      const hq = v.hq;
      if (p.allies === 'regiments' && once(w, 'reg')) { order(w, 'Draw one Patrol loop for the field regiments', v.held[0].loop[1]); }
      const army = w.ents.filter(e => e.army);
      const campPlan = (c) => [['tower', -60, -56], ['tower', 70, -40], ['tower', 60, 62], ['solar', -66, 34], ['solar', -20, -74], ['radar', -10, 76]].map(([kind, dx, dy]) => ({ kind, x: c.x + dx, y: c.y + dy }));
      // enemy pressure on the held fields: this is the work nobody is online to do
      if (w.t > v.nextRaid) {
        v.nextRaid = w.t + 24; const src = v.fields.filter(q => q.hq.alive).pop() || (v.gun && v.gun.alive ? v.gun : null);
        if (src) { const tgt = v.held[Math.floor(w.rnd() * Math.min(2, v.held.length))]; for (let i = 0; i < 4; i++) E(w, 'raider', 1, src.x - 40 - i * 12, src.y + 60, { obj: tgt.fhq, prio: ['mex'], sight: 170, leaveT: w.t + 40, nextObj: () => null }); say(w, 'enemy', 'A raid leaves for a field nobody is watching', tgt); }
      }
      for (const e of w.ents) if (e.leaveT && w.t > e.leaveT && !e.free) { e.free = true; e.exit = { x: 940, y: 300 }; e.obj = e.exit; e.sight = 0; e.prio = null; }
      // set back, never beaten: a field whose Field HQ falls goes back to the enemy, and the front moves west
      // the next base east answers a capture once you have moved on: sized by its level, and it needs time to raise another
      if (v.own && v.counter && w.t > v.counter.t) {
        const c = v.counter, n = [6, 10][c.at.i]; v.counter = null;
        if (c.from.hq.alive && c.at.h && c.at.h.fhq.alive) { c.from.cdT = w.t + 100; for (let i = 0; i < n; i++) E(w, 'raider', 1, c.from.x - 50 - (i % 3) * 14, c.from.y + 30 + Math.floor(i / 3) * 14, { obj: c.at.h.fhq, sight: 200, counterAt: c.at, nextObj: () => null }); say(w, 'enemy', 'Counter-attack: the level ' + (c.from.i + 1) + ' base sends ' + n + ' to retake the field behind you', c.from); }
      }
      if (v.own) for (const q of v.fields) {
        const h = q.h; if (!h || h.fhq.alive) continue;
        if (h.deadT == null) { h.deadT = w.t; say(w, 'enemy', 'A field falls: its Field HQ is destroyed', q); continue; }
        if (w.t - h.deadT < 5) continue;
        w.ents.forEach(e => { if (e.alive && e.store === h.id) e.alive = false; });
        this.raise(w, q); q.h = null; q.lostOnce = true; v.setbacks++;
        w.ents.forEach(e => { if (e.alive && e.counterAt === q) { e.counterAt = null; e.hold = true; e.home = { x: e.x, y: e.y }; e.leash = 130; e.obj = null; } });
        say(w, 'enemy', 'The enemy raises its base again on the field: you are set back', q);
        if (q.i < v.stage) {
          v.stage = q.i; v.go = false; army.forEach(e => { e.out = false; e.hold = true; e.obj = null; });
          if (v.state === 'move') v.sent = false;
          else if (v.state !== 'pack' && hq.alive) { if (v.at === q.i) { v.state = 'camp'; v.campT = w.t; } else { v.state = 'hold'; } }
        }
      }
      if (!hq.alive) return;
      const f = v.fields[v.stage], target = f ? f.hq : (v.gun || null);
      // the Gun: a frame the enemy fills from the fields it still holds
      if (v.gun && v.gun.alive) {
        const alive = v.fields.filter(q => q.hq.alive).length;
        v.gun.prog = Math.min(1, v.gun.prog + alive * dt / 360);
        if (v.gun.prog >= 1) { if (once(w, 'fire')) { say(w, 'enemy', 'The Gun is finished: it shells the home city', v.city); v.fireT = w.t; v.gun.gun = { range: 2000, dmg: 0, rof: 1.1, splash: 30, big: true, only: ['city'] }; } if (w.t - v.fireT > 5) return finish(w, 'The Gun was finished: the city is shelled', false); }
      }
      if (v.state === 'move') {
        if (!target) return finish(w, p.goal === 'none' ? 'All fields taken. Nothing ends the war' : 'Last enemy core captured: the war is won', true);
        if (!target.alive) return finish(w, 'The Gun is destroyed: the war is won', true);
        if (!v.sent) { v.sent = true; hq.deployed = false; hq.arrived = false; const ang = Math.atan2(290 - target.y, 300 - target.x); hq.dest = { x: target.x + Math.cos(ang) * 170, y: target.y + Math.sin(ang) * 170 }; order(w, !f ? 'Drive the HQ to the Gun' : f.lostOnce ? 'Drive the HQ back to the field the enemy retook' : 'Drive the HQ to the next enemy field', hq.dest); if (v.gun && !f) v.gun.untarget = false; }
        army.forEach(e => { e.home = { x: hq.x - 30 - (e.k % 3) * 18, y: hq.y - 18 + (e.k % 4) * 14 }; e.hold = true; e.obj = null; });
        if (hq.arrived) { hq.deployed = true; v.state = 'camp'; v.at = f ? f.i : 3; v.sent = false; v.campT = w.t; v.placed = 0; order(w, 'Deploy the HQ', hq); if (ai && once(w, 'plan')) order(w, 'Draw the camp plan once, on the camp-plan screen', hq); v.camp = p.hq === 'modules' ? [] : campPlan(hq); if (plan) { for (const c of v.camp) c.ghost = ghost(w, c.kind, 0, c.x, c.y, 'hq', { store: 'hq', power: false, camp: c }, (n) => { c.e = n; c.ghost = null; c.deadT = null; }, hq); auto(w, 'Camp plan: the HQ lays out its 6 structures and builds them', hq); } if (p.hq === 'modules' && once(w, 'mods')) say(w, 'auto', 'Bolt-on modules: a third bay and a long gun travel with the HQ', hq); }
      } else if (v.state === 'camp') {
        if (p.hq === 'fixed' && v.placed < v.camp.length && w.t - v.campT > 1 + v.placed * 1.6) { const c = v.camp[v.placed++]; c.ghost = ghost(w, c.kind, 0, c.x, c.y, 'hq', { store: 'hq', power: false, camp: c }, (n) => { c.e = n; c.ghost = null; c.deadT = null; }, hq); order(w, 'Place a ' + NAME[c.kind] + ' by hand', c); }
        for (const c of v.camp) if (!c.e && !c.ghost && c.deadT != null && w.t - c.deadT > 1.5) { c.ghost = ghost(w, c.kind, 0, c.x, c.y, 'hq', { store: 'hq', power: false, camp: c }, (n) => { c.e = n; c.ghost = null; c.deadT = null; }, hq); if (plan) auto(w, 'The camp plan rebuilds the lost ' + NAME[c.kind], c); else order(w, 'Re-place the lost ' + NAME[c.kind], c); }
        const ang = Math.atan2(target.y - hq.y, target.x - hq.x);
        army.forEach(e => { if (!e.out) e.home = { x: hq.x + Math.cos(ang) * 60 + ((e.k % 3) - 1) * 20, y: hq.y + Math.sin(ang) * 60 + ((e.k % 4) - 1.5) * 16 }; });
        const ready = army.filter(e => !e.out && dist(e, e.home) < 40).length;
        if (!v.go && (ready >= 5 || w.t - v.campT > (ai ? 40 : 22))) { v.go = true; v.goT = w.t; if (ai) auto(w, 'ImpAI has the army formed up: it attacks', target); else order(w, f ? 'Attack the field' : 'Attack the Gun', target); }
        if (v.go) army.forEach(e => { e.out = true; e.hold = false; e.obj = target; });
        // ImpAI does not feed a lost fight: under three left, it pulls back to the camp and forms up again
        if (ai && v.go && target.alive && w.t - v.goT > 6 && army.length < 3) { v.go = false; v.campT = w.t; army.forEach(e => { e.out = false; e.hold = true; e.obj = null; }); auto(w, 'ImpAI pulls the army back to the camp to refill', hq); }
        if (!target.alive && !f) return finish(w, 'The Gun is destroyed: the war is won', true);
        if (!target.alive) {
          v.go = false; army.forEach(e => { e.out = false; e.hold = true; e.obj = null; });
          if (f) { f.parts.forEach(q => { if (q.alive) q.alive = false; }); order(w, 'The Commander builds a Field HQ: the field is yours', f); f.h = this.take(w, f); v.stage++; while (v.own && v.fields[v.stage] && v.fields[v.stage].h) v.stage++;
            if (v.own) { const nx = v.fields[f.i + 1]; if (nx && nx.hq.alive && !(nx.cdT > w.t)) v.counter = { t: w.t + 16, from: nx, at: f }; }
            if (p.goal === 'road') { const nx = v.fields[v.stage]; const n = [4, 6, 9][f.i]; const sx = nx ? nx.x : 950, sy = nx ? nx.y : 270; v.pack = []; for (let i = 0; i < n; i++) v.pack.push(E(w, 'raider', 1, sx - 50 - (i % 3) * 14, sy + 30 + Math.floor(i / 3) * 14, { obj: v.held[v.held.length - 1].fhq, sight: 200, nextObj: () => null })); say(w, 'enemy', 'Reprisal: ' + n + ' walk west from the next base, half again as many as last time', { x: sx, y: sy }); }
          }
          v.state = 'hold';
        }
      } else if (v.state === 'hold') {
        if (!(v.pack || []).some(e => e.alive)) {
          v.state = 'pack'; v.packT = w.t; order(w, 'Pack up the HQ', hq);
          if (plan) { let back = 0; for (const c of v.camp) { if (c.e && c.e.alive) { back += U[c.kind].cost * 0.8; c.e.alive = false; w.fx.push({ k: 'melt', x: c.x, y: c.y, t: 0 }); } if (c.ghost) w.ghosts.splice(w.ghosts.indexOf(c.ghost), 1); } w.stores.hq.metal = Math.min(w.stores.hq.capM, w.stores.hq.metal + back); auto(w, 'Packing reclaims the camp: ' + Math.round(back) + ' metal back', hq); }
          else if (p.hq === 'fixed') { const n = v.camp.filter(c => c.e && c.e.alive).length; if (n) say(w, 'auto', n + ' hand-placed structures are left behind', hq); for (const c of v.camp) { if (c.ghost) w.ghosts.splice(w.ghosts.indexOf(c.ghost), 1); if (c.e) c.e.camp = null; } }
          v.camp = [];
        }
      } else if (v.state === 'pack') { if (w.t - v.packT > 3) v.state = 'move'; }
    },
    stats(w) { const v = w.v; return [['Orders you gave', w.orders], ['Done by itself', w.autos], ['Fields held', v.held.filter(h => h.fhq.alive).length + ' of 5'], ['Buildings lost', w.lostB], v.own ? ['Times set back', v.setbacks] : ['The Gun', v.gun ? Math.round(v.gun.prog * 100) + ' %' : 'none']]; },
  };

  const SCENES = { assault, hold, supply, war };
  function make(sceneId, picks, seed) {
    const w = { t: 0, nid: 1, ents: [], shots: [], fx: [], wrecks: [], ghosts: [], links: [], stores: {}, areas: [], zone: null, rules: {}, v: {}, flags: {}, feed: [], orders: 0, autos: 0, lost: 0, lostB: 0, kills: 0, rebuilt: 0, reclaimed: 0, siphoned: 0, built: {}, done: false, doneT: 0, result: null, picks: Object.assign({}, picks), scene: SCENES[sceneId], rnd: rng(seed || 7) };
    w.scene.init(w, w.picks); w.areas = areas(w); return w;
  }
  return { W, H, U, make, step, SCENES, dist };
})();
if (typeof module !== 'undefined') module.exports = Sim;
