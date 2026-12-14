// The ground: the scenario's land features, what each kind of unit may cross, and the paths
// around what it may not.
//
//   rock      cliffs and outcrops: nothing on the ground crosses them
//   water     lakes and the river: hovercraft cross, kbots and vehicles do not
//   shallows  a ford: everyone crosses, slowly
//   forest    everyone on the ground crosses, slowly
//   crater, hill   only drawn
//
// Aircraft ignore all of it. A feature is a `blob` (a lumpy ellipse) or a `line` (a band of a
// given width along points, for a river or a ridge); both become polygons here.
//
// Movement looks the ground up on a grid of CELL-pixel cells. A cell is closed to a class of
// unit when its centre lies inside a feature that class cannot cross, or closer to one than the
// class's `pad`: the half-width that keeps its body off the edge.

import { makeRng } from './world.js';

export const CELL = 32;

const CLASSES = {
  ground: { pad: 12, blockedBy: ['rock', 'water'] },
  heavy: { pad: 40, blockedBy: ['rock', 'water'] },    // the mobile HQ
  hover: { pad: 12, blockedBy: ['rock'] },
};

// Which grid a unit moves on, or null for one that flies.
export function moveClass(def) {
  if (def.air) return null;
  if (def.kind === 'hover') return 'hover';
  return def.heavy ? 'heavy' : 'ground';
}

export function buildTerrain(map, features = []) {
  const polys = features.map((f, i) => ({ ...f, poly: toPolygon(f, i) }));
  for (const f of polys) f.box = bounds(f.poly);
  const cols = Math.ceil(map.w / CELL), rows = Math.ceil(map.h / CELL);
  const n = cols * rows;
  const t = { map, cols, rows, features: polys, closed: {}, slow: new Uint8Array(n) };
  for (const cls of Object.keys(CLASSES)) t.closed[cls] = new Uint8Array(n);

  const reach = Math.max(...Object.values(CLASSES).map((c) => c.pad));
  for (let r = 0; r < rows; r++) {
    for (let c = 0; c < cols; c++) {
      const x = (c + 0.5) * CELL, y = (r + 0.5) * CELL, i = r * cols + c;
      for (const f of polys) {
        if (f.kind === 'crater' || f.kind === 'hill') continue;
        const b = f.box;
        if (x < b.x0 - reach || x > b.x1 + reach || y < b.y0 - reach || y > b.y1 + reach) continue;
        const inside = pointInPoly(x, y, f.poly);
        if (f.kind === 'forest' || f.kind === 'shallows') { if (inside) t.slow[i] = 1; continue; }
        const d = inside ? 0 : edgeDistance(x, y, f.poly);
        for (const [cls, rule] of Object.entries(CLASSES)) {
          if (rule.blockedBy.includes(f.kind) && d <= rule.pad) t.closed[cls][i] = 1;
        }
      }
    }
  }
  // Shallows open what the river around them closed.
  for (const f of polys) {
    if (f.kind !== 'shallows') continue;
    eachCellIn(t, f, (i) => { for (const cls of Object.keys(CLASSES)) t.closed[cls][i] = 0; });
  }
  return t;
}

function eachCellIn(t, f, fn) {
  const b = f.box;
  for (let r = Math.max(0, Math.floor(b.y0 / CELL)); r <= Math.min(t.rows - 1, Math.floor(b.y1 / CELL)); r++) {
    for (let c = Math.max(0, Math.floor(b.x0 / CELL)); c <= Math.min(t.cols - 1, Math.floor(b.x1 / CELL)); c++) {
      if (pointInPoly((c + 0.5) * CELL, (r + 0.5) * CELL, f.poly)) fn(r * t.cols + c);
    }
  }
}

// ---- shapes -------------------------------------------------------------------------------

function toPolygon(f, i) {
  if (f.shape === 'line') return band(f.points, f.width);
  // a blob: an ellipse whose radius wanders, the same each time for the same feature
  const rnd = makeRng(f.seed ?? i * 97 + 13);
  const n = 22, rot = f.rot || 0, wobble = f.wobble ?? 0.22;
  const k = Array.from({ length: n }, () => 1 - wobble / 2 + rnd() * wobble);
  const out = [];
  for (let j = 0; j < n; j++) {
    const a = (j / n) * Math.PI * 2;
    const s = (k[j] + k[(j + 1) % n] + k[(j + n - 1) % n]) / 3;   // smoothed
    const ex = Math.cos(a) * f.rx * s, ey = Math.sin(a) * f.ry * s;
    out.push([f.x + ex * Math.cos(rot) - ey * Math.sin(rot), f.y + ex * Math.sin(rot) + ey * Math.cos(rot)]);
  }
  return out;
}

// A band `width` wide along the points: one side out, the other back.
function band(points, width) {
  const left = [], right = [];
  for (let j = 0; j < points.length; j++) {
    const [x, y] = points[j];
    const [ax, ay] = points[Math.max(0, j - 1)], [bx, by] = points[Math.min(points.length - 1, j + 1)];
    const len = Math.hypot(bx - ax, by - ay) || 1;
    const nx = -(by - ay) / len, ny = (bx - ax) / len;
    const w = (Array.isArray(width) ? width[j] : width) / 2;
    left.push([x + nx * w, y + ny * w]);
    right.push([x - nx * w, y - ny * w]);
  }
  return [...left, ...right.reverse()];
}

function bounds(poly) {
  let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity;
  for (const [x, y] of poly) { x0 = Math.min(x0, x); y0 = Math.min(y0, y); x1 = Math.max(x1, x); y1 = Math.max(y1, y); }
  return { x0, y0, x1, y1 };
}

export function pointInPoly(x, y, poly) {
  let inside = false;
  for (let i = 0, j = poly.length - 1; i < poly.length; j = i++) {
    const [xi, yi] = poly[i], [xj, yj] = poly[j];
    if ((yi > y) !== (yj > y) && x < ((xj - xi) * (y - yi)) / (yj - yi) + xi) inside = !inside;
  }
  return inside;
}

function edgeDistance(x, y, poly) {
  let best = Infinity;
  for (let i = 0, j = poly.length - 1; i < poly.length; j = i++) {
    const [ax, ay] = poly[j], [bx, by] = poly[i];
    const dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy || 1;
    const k = Math.max(0, Math.min(1, ((x - ax) * dx + (y - ay) * dy) / l2));
    best = Math.min(best, Math.hypot(x - ax - k * dx, y - ay - k * dy));
  }
  return best;
}

// ---- lookups ------------------------------------------------------------------------------

const cellOf = (t, x, y) => {
  const c = Math.floor(x / CELL), r = Math.floor(y / CELL);
  return c < 0 || r < 0 || c >= t.cols || r >= t.rows ? -1 : r * t.cols + c;
};

export function passable(t, cls, x, y) {
  if (!cls) return true;
  const i = cellOf(t, x, y);
  return i >= 0 && !t.closed[cls][i];
}

// The speed factor of the ground under a point: forest and shallows slow whoever crosses.
export const groundSlow = (t, cls, x, y) => (cls && t.slow[cellOf(t, x, y)] ? 1 : 0);

// Whether a class can go straight from one point to the other. A start inside closed ground
// does not count against the line, so a unit pushed onto an edge can still walk off it.
export function clearLine(t, cls, x0, y0, x1, y1) {
  if (!cls) return true;
  const d = Math.hypot(x1 - x0, y1 - y0), n = Math.ceil(d / (CELL / 2));
  let leaving = !passable(t, cls, x0, y0);
  for (let k = 1; k <= n; k++) {
    const ok = passable(t, cls, x0 + ((x1 - x0) * k) / n, y0 + ((y1 - y0) * k) / n);
    if (ok) leaving = false;
    else if (!leaving) return false;
  }
  return true;
}

// ---- paths --------------------------------------------------------------------------------

// The open cell nearest to a point, searched outward ring by ring.
function nearestOpen(t, cls, x, y) {
  const c0 = Math.max(0, Math.min(t.cols - 1, Math.floor(x / CELL)));
  const r0 = Math.max(0, Math.min(t.rows - 1, Math.floor(y / CELL)));
  const closed = t.closed[cls];
  if (!closed[r0 * t.cols + c0]) return r0 * t.cols + c0;
  for (let ring = 1; ring < Math.max(t.cols, t.rows); ring++) {
    let best = -1, bestD = Infinity;
    for (let dr = -ring; dr <= ring; dr++) {
      for (let dc = -ring; dc <= ring; dc++) {
        if (Math.max(Math.abs(dr), Math.abs(dc)) !== ring) continue;
        const r = r0 + dr, c = c0 + dc;
        if (r < 0 || c < 0 || r >= t.rows || c >= t.cols || closed[r * t.cols + c]) continue;
        const d = dr * dr + dc * dc;
        if (d < bestD) { bestD = d; best = r * t.cols + c; }
      }
    }
    if (best >= 0) return best;
  }
  return -1;
}

let scratch = null;
function buffers(n) {
  if (!scratch || scratch.g.length !== n) {
    scratch = { g: new Float32Array(n), from: new Int32Array(n), seen: new Uint32Array(n), done: new Uint32Array(n), stamp: 0 };
  }
  scratch.stamp++;
  return scratch;
}

const NEIGHBOURS = [[1, 0, 1], [-1, 0, 1], [0, 1, 1], [0, -1, 1],
                    [1, 1, Math.SQRT2], [1, -1, Math.SQRT2], [-1, 1, Math.SQRT2], [-1, -1, Math.SQRT2]];

// Waypoints from `from` toward `to` for a class, the last one where it will stop: `to` itself,
// or the open ground nearest to it when `to` is closed to the class or cut off from `from`.
// Returns null when there is no open ground to stand on at all.
export function findPath(t, cls, from, to) {
  const goal = nearestOpen(t, cls, to.x, to.y);
  if (goal < 0) return null;
  const { cols, rows } = t, closed = t.closed[cls];
  let start = cellOf(t, from.x, from.y);
  if (start < 0) start = nearestOpen(t, cls, from.x, from.y);
  const buf = buffers(cols * rows), { g, from: came, seen, done } = buf, stamp = buf.stamp;
  const gc = goal % cols, gr = Math.floor(goal / cols);
  const h = (i) => {
    const dc = Math.abs((i % cols) - gc), dr = Math.abs(Math.floor(i / cols) - gr);
    return Math.max(dc, dr) + (Math.SQRT2 - 1) * Math.min(dc, dr);
  };
  const heap = new Heap();
  g[start] = 0; came[start] = -1; seen[start] = stamp;
  heap.push(start, h(start));
  let best = start, bestH = h(start);
  while (heap.size) {
    const i = heap.pop();
    if (done[i] === stamp) continue;
    done[i] = stamp;
    const hi = h(i);
    if (hi < bestH) { best = i; bestH = hi; }
    if (i === goal) break;
    const c = i % cols, r = Math.floor(i / cols);
    for (const [dc, dr, cost] of NEIGHBOURS) {
      const nc = c + dc, nr = r + dr;
      if (nc < 0 || nr < 0 || nc >= cols || nr >= rows) continue;
      const j = nr * cols + nc;
      if (closed[j] || done[j] === stamp) continue;
      if (dc && dr && (closed[r * cols + nc] || closed[nr * cols + c])) continue;   // no corner cutting
      const ng = g[i] + cost * (t.slow[j] ? 1.6 : 1);
      if (seen[j] === stamp && ng >= g[j]) continue;
      seen[j] = stamp; g[j] = ng; came[j] = i;
      heap.push(j, ng + h(j));
    }
  }
  // Cut off from the goal: as near to it as this side can get.
  const end = done[goal] === stamp ? goal : best;
  const cells = [];
  for (let i = end; i !== -1; i = came[i]) cells.push(i);
  cells.reverse();
  const pts = cells.map((i) => ({ x: ((i % cols) + 0.5) * CELL, y: (Math.floor(i / cols) + 0.5) * CELL }));
  if (end === goal && passable(t, cls, to.x, to.y)) pts[pts.length - 1] = { x: to.x, y: to.y };
  return smooth(t, cls, from, pts);
}

// Drop every waypoint that can be skipped by walking straight past it.
function smooth(t, cls, from, pts) {
  const out = [];
  let at = from, i = 0;
  while (i < pts.length) {
    let j = pts.length - 1;
    while (j > i && !clearLine(t, cls, at.x, at.y, pts[j].x, pts[j].y)) j--;
    out.push(pts[j]);
    at = pts[j];
    i = j + 1;
  }
  return out;
}

class Heap {
  constructor() { this.items = []; this.keys = []; }
  get size() { return this.items.length; }
  push(item, key) {
    const a = this.items, k = this.keys;
    let i = a.length;
    a.push(item); k.push(key);
    while (i > 0) {
      const p = (i - 1) >> 1;
      if (k[p] <= key) break;
      a[i] = a[p]; k[i] = k[p]; i = p;
    }
    a[i] = item; k[i] = key;
  }
  pop() {
    const a = this.items, k = this.keys, top = a[0];
    const item = a.pop(), key = k.pop();
    if (a.length) {
      let i = 0;
      for (;;) {
        let c = 2 * i + 1;
        if (c >= a.length) break;
        if (c + 1 < a.length && k[c + 1] < k[c]) c++;
        if (k[c] >= key) break;
        a[i] = a[c]; k[i] = k[c]; i = c;
      }
      a[i] = item; k[i] = key;
    }
    return top;
  }
}
