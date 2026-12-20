// Unit pictures. Each type names a sprite under renders/sprites/ (made by tools/make_sprites.py,
// nose up, never committed). A type whose file is missing is drawn as a plain shape instead, so
// the prototype runs with no sprites at all.

export const teamColour = { player: '#4aa3ff', wild: '#ff5a4a', ally: '#c08cff' };

export async function loadSprites(types) {
  const cache = new Map();   // "<sprite>:<team>" -> canvas
  // The HQ has no sprite: drawhq.js draws it.
  const names = [...new Set(Object.values(types).map((t) => t.sprite).filter(Boolean))];
  await Promise.all(names.map(async (name) => {
    const img = await load(`renders/sprites/${name}.png`);
    if (!img) return;
    for (const team of Object.keys(panels)) cache.set(`${name}:${team}`, toCanvas(img, panels[team]));
  }));
  const sides = Object.keys(panels).length;
  return { get: (def, team) => cache.get(`${def.sprite}:${team}`) || null, count: cache.size / sides };
}

function load(src) {
  return new Promise((resolve) => {
    const img = new Image();
    img.onload = () => resolve(img);
    img.onerror = () => resolve(null);
    img.src = src;
  });
}

// The models carry blue team panels. Each side's copy has them turned to its colour.
const panels = {
  player: null,
  wild: (r, g, b) => [b, g * 0.55, r],
  ally: (r, g, b) => [b * 0.78, g * 0.62, b],
};

function toCanvas(img, recolour) {
  const c = document.createElement('canvas');
  c.width = img.width;
  c.height = img.height;
  const g = c.getContext('2d');
  g.drawImage(img, 0, 0);
  if (!recolour) return c;
  const data = g.getImageData(0, 0, c.width, c.height);
  const p = data.data;
  for (let i = 0; i < p.length; i += 4) {
    const r = p[i], gr = p[i + 1], b = p[i + 2];
    if (b > 70 && b > r * 1.5 && b > gr * 1.3) [p[i], p[i + 1], p[i + 2]] = recolour(r, gr, b);
  }
  g.putImageData(data, 0, 0);
  return c;
}

// The stand-in shapes, drawn nose up inside a box of `size`, centred on the origin.
export function drawShape(g, def, team) {
  const s = def.size / 2;
  g.fillStyle = teamColour[team];
  g.strokeStyle = 'rgba(0,0,0,0.75)';
  g.lineWidth = 1.5;
  g.beginPath();
  if (def.shape === 'commander') {
    for (let i = 0; i < 6; i++) g.lineTo(Math.sin((i * Math.PI) / 3) * s, -Math.cos((i * Math.PI) / 3) * s);
  } else if (def.shape === 'artillery') {
    g.rect(-s * 0.7, -s * 0.5, s * 1.4, s * 1.3);
    g.rect(-s * 0.55, -s, s * 0.3, s * 0.6);
    g.rect(s * 0.25, -s, s * 0.3, s * 0.6);
  } else if (def.shape === 'structure') {
    g.rect(-s * 0.85, -s * 0.85, s * 1.7, s * 1.7);
  } else if (def.shape === 'post') {
    // a relay post: a pad with a mast
    g.moveTo(0, -s); g.lineTo(s, 0); g.lineTo(0, s); g.lineTo(-s, 0); g.closePath();
    g.fill(); g.stroke();
    g.fillStyle = '#eef3ef';
    g.beginPath(); g.arc(0, 0, s * 0.32, 0, Math.PI * 2);
  } else if (def.shape === 'builder') {
    // a construction unit: a square body with its arm ahead
    g.rect(-s * 0.7, -s * 0.45, s * 1.4, s * 1.25);
    g.rect(-s * 0.14, -s, s * 0.28, s * 0.6);
  } else {
    g.moveTo(0, -s); g.lineTo(s * 0.8, s * 0.8); g.lineTo(0, s * 0.4); g.lineTo(-s * 0.8, s * 0.8);
  }
  g.closePath();
  g.fill();
  g.stroke();
}
