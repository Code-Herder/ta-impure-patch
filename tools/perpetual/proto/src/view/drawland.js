// Paints the land features (sim/terrain.js) into the ground picture, once per map, in world
// coordinates. Back to front: hills, craters, water, shallows, forest, rock.

import { makeRng } from '../sim/world.js';
import { pointInPoly } from '../sim/terrain.js';

const ORDER = ['hill', 'crater', 'water', 'shallows', 'forest', 'rock'];

export function paintFeatures(t, features) {
  for (const kind of ORDER) {
    features.forEach((f, i) => { if (f.kind === kind) PAINT[kind](t, f, makeRng(i * 131 + 7)); });
  }
}

// A closed path through the polygon's points, rounded through their midpoints.
function outline(t, poly, dx = 0, dy = 0) {
  const n = poly.length;
  const mid = (i) => [(poly[i][0] + poly[(i + 1) % n][0]) / 2 + dx, (poly[i][1] + poly[(i + 1) % n][1]) / 2 + dy];
  t.beginPath();
  t.moveTo(...mid(n - 1));
  for (let i = 0; i < n; i++) t.quadraticCurveTo(poly[i][0] + dx, poly[i][1] + dy, ...mid(i));
  t.closePath();
}

// Random points inside the feature, about `gap` apart.
function scatter(f, gap, rnd, fn) {
  const b = f.box;
  for (let y = b.y0; y < b.y1; y += gap) {
    for (let x = b.x0; x < b.x1; x += gap) {
      const px = x + rnd() * gap, py = y + rnd() * gap;
      if (pointInPoly(px, py, f.poly)) fn(px, py);
    }
  }
}

const PAINT = {
  hill(t, f) {
    const r = Math.max(f.rx, f.ry);
    const lit = t.createRadialGradient(f.x - r * 0.3, f.y - r * 0.35, 0, f.x, f.y, r * 1.05);
    lit.addColorStop(0, 'rgba(170,176,130,0.22)');
    lit.addColorStop(0.6, 'rgba(120,128,92,0.10)');
    lit.addColorStop(1, 'rgba(30,36,24,0)');
    t.fillStyle = lit;
    outline(t, f.poly); t.fill();
    const shade = t.createRadialGradient(f.x + r * 0.45, f.y + r * 0.5, 0, f.x + r * 0.45, f.y + r * 0.5, r * 0.8);
    shade.addColorStop(0, 'rgba(10,14,8,0.22)');
    shade.addColorStop(1, 'rgba(10,14,8,0)');
    t.fillStyle = shade;
    outline(t, f.poly); t.fill();
  },

  crater(t, f) {
    t.fillStyle = 'rgba(40,40,32,0.22)';
    outline(t, f.poly); t.fill();
    // the rim: dark on its inner face, lit on its outer one
    t.lineJoin = 'round';
    t.strokeStyle = 'rgba(20,20,16,0.45)'; t.lineWidth = Math.max(10, f.rx * 0.05);
    outline(t, f.poly, 3, 4); t.stroke();
    t.strokeStyle = 'rgba(176,168,130,0.30)'; t.lineWidth = Math.max(5, f.rx * 0.025);
    outline(t, f.poly, -3, -4); t.stroke();
  },

  water(t, f, rnd) {
    t.lineJoin = 'round';
    t.strokeStyle = '#6d6a4f'; t.lineWidth = 26;            // the shore
    outline(t, f.poly); t.stroke();
    t.strokeStyle = '#4c5a49'; t.lineWidth = 12;
    outline(t, f.poly); t.stroke();
    t.fillStyle = '#1f3a50';
    outline(t, f.poly); t.fill();
    t.save();
    outline(t, f.poly); t.clip();
    t.strokeStyle = 'rgba(60,110,140,0.55)'; t.lineWidth = 22;   // shallower near the edge
    outline(t, f.poly); t.stroke();
    t.strokeStyle = 'rgba(170,210,225,0.18)'; t.lineWidth = 2;
    scatter(f, 70, rnd, (x, y) => {
      const w = 10 + rnd() * 22;
      t.beginPath(); t.moveTo(x - w, y); t.quadraticCurveTo(x, y - 5, x + w, y); t.stroke();
    });
    t.restore();
  },

  shallows(t, f, rnd) {
    t.fillStyle = 'rgba(84,128,132,0.92)';
    outline(t, f.poly); t.fill();
    t.save();
    outline(t, f.poly); t.clip();
    scatter(f, 16, rnd, (x, y) => {
      t.fillStyle = rnd() < 0.5 ? 'rgba(150,146,112,0.55)' : 'rgba(60,70,62,0.5)';
      t.beginPath(); t.arc(x, y, 2 + rnd() * 4, 0, Math.PI * 2); t.fill();
    });
    t.strokeStyle = 'rgba(210,235,240,0.30)'; t.lineWidth = 2;
    scatter(f, 34, rnd, (x, y) => {
      t.beginPath(); t.moveTo(x - 9, y); t.quadraticCurveTo(x, y - 4, x + 9, y); t.stroke();
    });
    t.restore();
  },

  forest(t, f, rnd) {
    t.fillStyle = 'rgba(22,38,20,0.55)';
    outline(t, f.poly); t.fill();
    const trees = [];
    scatter(f, 21, rnd, (x, y) => trees.push([x, y, 9 + rnd() * 8]));
    for (const [x, y, r] of trees) {                           // shadows first, then crowns
      t.fillStyle = 'rgba(6,10,6,0.45)';
      t.beginPath(); t.arc(x + r * 0.45, y + r * 0.55, r, 0, Math.PI * 2); t.fill();
    }
    for (const [x, y, r] of trees) {
      const k = rnd();
      t.fillStyle = k < 0.33 ? '#2c4a26' : k < 0.66 ? '#36552c' : '#24401f';
      t.beginPath(); t.arc(x, y, r, 0, Math.PI * 2); t.fill();
      t.fillStyle = 'rgba(150,190,110,0.18)';
      t.beginPath(); t.arc(x - r * 0.3, y - r * 0.35, r * 0.5, 0, Math.PI * 2); t.fill();
    }
  },

  rock(t, f, rnd) {
    t.lineJoin = 'round';
    t.fillStyle = 'rgba(8,8,6,0.5)';                           // its shadow, cast down-right
    outline(t, f.poly, 14, 18); t.fill();
    const b = f.box;
    const face = t.createLinearGradient(b.x0, b.y0, b.x1, b.y1);
    face.addColorStop(0, '#8a8072');
    face.addColorStop(0.5, '#665d52');
    face.addColorStop(1, '#433c35');
    t.fillStyle = face;
    outline(t, f.poly); t.fill();
    t.strokeStyle = 'rgba(25,20,16,0.8)'; t.lineWidth = 3;
    outline(t, f.poly); t.stroke();
    t.save();
    outline(t, f.poly); t.clip();
    t.strokeStyle = 'rgba(200,190,170,0.35)'; t.lineWidth = 5;    // lit edge, up-left
    outline(t, f.poly, 4, 5); t.stroke();
    t.strokeStyle = 'rgba(28,24,20,0.55)'; t.lineWidth = 2;       // cracks
    scatter(f, 46, rnd, (x, y) => {
      t.beginPath(); t.moveTo(x, y);
      let px = x, py = y;
      for (let k = 0; k < 3; k++) { px += (rnd() - 0.5) * 34; py += (rnd() - 0.3) * 26; t.lineTo(px, py); }
      t.stroke();
    });
    t.restore();
    // loose boulders round its foot
    for (let k = 0; k < f.poly.length; k += 2) {
      const [x, y] = f.poly[k];
      if (rnd() < 0.5) continue;
      const r = 4 + rnd() * 7, ox = (rnd() - 0.5) * 30, oy = (rnd() - 0.5) * 30;
      t.fillStyle = 'rgba(8,8,6,0.45)'; t.beginPath(); t.arc(x + ox + 3, y + oy + 4, r, 0, Math.PI * 2); t.fill();
      t.fillStyle = '#6e665b'; t.beginPath(); t.arc(x + ox, y + oy, r, 0, Math.PI * 2); t.fill();
    }
  },
};
