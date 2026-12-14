// The camera and the two mappings between the screen and the world.
// `view` is the canvas size in CSS pixels: { w, h }.

export function createCamera(x, y) {
  return { x, y, zoom: 1 };
}

export const toWorld = (cam, view, sx, sy) => ({
  x: cam.x + (sx - view.w / 2) / cam.zoom,
  y: cam.y + (sy - view.h / 2) / cam.zoom,
});

export const toScreen = (cam, view, x, y) => ({
  x: (x - cam.x) * cam.zoom + view.w / 2,
  y: (y - cam.y) * cam.zoom + view.h / 2,
});

export function clampCamera(cam, view, map, cfg) {
  cam.zoom = Math.max(cfg.zoomMin, Math.min(cfg.zoomMax, cam.zoom));
  cam.x = Math.max(0, Math.min(map.w, cam.x));
  cam.y = Math.max(0, Math.min(map.h, cam.y));
}

// Where the minimap sits on the screen; the renderer draws it there and the input reads it.
export function minimapRect(view, map) {
  const w = 240, h = Math.round((w * map.h) / map.w);
  return { x: view.w - w - 12, y: view.h - h - 12, w, h };
}
