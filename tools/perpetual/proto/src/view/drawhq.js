// Draws the mobile HQ: a square hull with wheels down both sides, a turret in the middle of
// each side, and the two build bays that slide out as it unfolds into base mode.
// Everything is drawn about the HQ's centre with its nose along +x and its right side along +y.

import { unfolded } from '../sim/world.js';

export function drawHq(g, world, u, colour, sprites) {
  const s = u.def.size / 2, k = unfolded(world, u);
  g.save();
  g.translate(u.x, u.y);
  g.rotate(u.heading);

  g.fillStyle = 'rgba(0,0,0,0.32)';
  box(g, -s + 4, -s + 8, s * 2, s * 2, 10); g.fill();
  for (const [key, bay] of Object.entries(u.def.bays)) drawBay(g, world, u, key, bay, k, colour, sprites);

  // wheels, drawn in under the hull as it settles; they turn with the ground it covers
  const tuck = k * 8, roll = u.moving ? (world.time * 60) % 6 : 0;
  for (const side of [-1, 1]) {
    for (const x of [-s * 0.68, -s * 0.23, s * 0.23, s * 0.68]) {
      const y = side * (s - 2 - tuck);
      g.fillStyle = '#17191b';
      box(g, x - 10, y - 7, 20, 14, 4); g.fill();
      g.strokeStyle = '#3b4043'; g.lineWidth = 1.5;
      g.beginPath();
      for (let t = -8 + roll; t < 10; t += 6) { g.moveTo(x + t, y - 6); g.lineTo(x + t, y + 6); }
      g.stroke();
    }
  }
  // feet that take the weight in base mode
  if (k > 0) {
    g.fillStyle = '#4b5256';
    for (const fx of [-1, 1]) for (const fy of [-1, 1]) {
      const x = fx * (s - 10 + k * 14), y = fy * (s - 10 + k * 14);
      g.strokeStyle = '#2d3235'; g.lineWidth = 6;
      g.beginPath(); g.moveTo(fx * (s - 14), fy * (s - 14)); g.lineTo(x, y); g.stroke();
      g.beginPath(); g.arc(x, y, 7, 0, Math.PI * 2); g.fill();
    }
  }

  // hull
  const h = s - 7;
  g.fillStyle = '#6f787d'; g.strokeStyle = '#23282b'; g.lineWidth = 2;
  box(g, -h, -h, h * 2, h * 2, 9); g.fill(); g.stroke();
  g.fillStyle = '#848d92'; box(g, -h + 6, -h + 6, h * 2 - 12, h * 2 - 12, 6); g.fill();
  g.strokeStyle = 'rgba(30,35,38,0.55)'; g.lineWidth = 1;
  g.beginPath();
  g.moveTo(-h + 6, -14); g.lineTo(h - 6, -14); g.moveTo(-h + 6, 14); g.lineTo(h - 6, 14);
  g.moveTo(-14, -h + 6); g.lineTo(-14, h - 6); g.moveTo(14, -h + 6); g.lineTo(14, h - 6);
  g.stroke();
  // team colour: corner plates, and a chevron for the nose
  g.fillStyle = colour;
  for (const fx of [-1, 1]) for (const fy of [-1, 1]) g.fillRect(fx * (h - 14) - 6, fy * (h - 14) - 6, 12, 12);
  g.beginPath(); g.moveTo(h - 24, -9); g.lineTo(h - 12, 0); g.lineTo(h - 24, 9); g.lineTo(h - 20, 0); g.closePath(); g.fill();

  // radar dish, always turning
  g.fillStyle = '#3c4347'; g.beginPath(); g.arc(0, 0, 13, 0, Math.PI * 2); g.fill();
  g.save();
  g.rotate(world.time * 1.8);
  g.strokeStyle = '#d6dee2'; g.lineWidth = 3;
  g.beginPath(); g.arc(-4, 0, 11, -0.9, 0.9); g.stroke();
  g.lineWidth = 1.5; g.beginPath(); g.moveTo(-4, 0); g.lineTo(7, 0); g.stroke();
  g.restore();

  for (const t of u.turrets) {
    g.save();
    g.translate(t.at[0], t.at[1]);
    g.fillStyle = '#2b3033'; g.beginPath(); g.arc(0, 0, 9, 0, Math.PI * 2); g.fill();
    g.rotate(t.aim);
    g.fillStyle = '#c9d1d5'; g.fillRect(0, -2, 17, 4);
    g.fillStyle = t.aimId ? '#9fe8ff' : colour;
    g.beginPath(); g.arc(0, 0, 5.5, 0, Math.PI * 2); g.fill();
    g.restore();
  }
  g.restore();
}

// A bay slides out of its side: `k` is how far, 0 to 1. What it is building fades in on it.
function drawBay(g, world, u, key, bay, k, colour, sprites) {
  if (k <= 0) return;
  const s = u.def.size / 2, deep = 50 * k, half = 36;
  const state = u.bays[key];
  g.save();
  g.scale(1, bay.side);                    // out is +y from here on
  g.fillStyle = 'rgba(0,0,0,0.3)'; g.fillRect(-half + 3, s - 10, half * 2, deep + 8);
  g.fillStyle = '#4a5155'; g.fillRect(-half, s - 12, half * 2, deep + 8);
  g.fillStyle = '#33393c'; g.fillRect(-half + 6, s - 12, half * 2 - 12, deep + 2);
  if (key === 'air') {
    g.strokeStyle = '#e8c64a'; g.lineWidth = 2;
    g.beginPath(); g.arc(0, s - 10 + deep * 0.55, Math.max(0, deep * 0.4), 0, Math.PI * 2); g.stroke();
  } else {
    g.fillStyle = '#e8c64a';
    for (let x = -half + 2; x < half - 6; x += 14) {
      g.beginPath(); g.moveTo(x, s + deep - 4); g.lineTo(x + 6, s + deep - 4);
      g.lineTo(x + 10, s + deep - 10); g.lineTo(x + 4, s + deep - 10); g.closePath(); g.fill();
    }
  }
  g.fillStyle = colour; g.fillRect(-half, s - 12, 4, deep + 8); g.fillRect(half - 4, s - 12, 4, deep + 8);

  const type = k === 1 && state.queue[0];
  if (type) {
    const def = world.types[type], img = sprites.get(def, u.team);
    g.translate(0, s - 10 + deep * 0.5);
    g.rotate(Math.PI);                     // nose up in the picture, outward on the bay
    g.globalAlpha = 0.15 + 0.85 * state.progress;
    if (img) g.drawImage(img, -def.size / 2, -def.size / 2, def.size, def.size);
    g.globalAlpha = 1;
    if (!state.stalled) {
      g.strokeStyle = `rgba(127,220,138,${0.35 + 0.35 * Math.sin(world.time * 30)})`;
      g.lineWidth = 2;
      for (const x of [-28, 28]) { g.beginPath(); g.moveTo(x, 14); g.lineTo(0, 0); g.stroke(); }
    }
  }
  g.restore();
}

function box(g, x, y, w, h, r) {
  g.beginPath();
  g.roundRect(x, y, w, h, r);
}
