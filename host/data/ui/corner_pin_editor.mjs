// Pure corner-pin editor math: no DOM, no Preact. Corners are [[x,y]*4] in
// tl,tr,br,bl order, normalized to [0,1] of the source frame.
const clamp01 = (v) => (v < 0 ? 0 : v > 1 ? 1 : v);

export function identityCorners() {
  return [[0, 0], [1, 0], [1, 1], [0, 1]];
}

export function cornersEqual(a, b, eps = 1e-9) {
  for (let i = 0; i < 4; i++)
    if (Math.abs(a[i][0] - b[i][0]) > eps || Math.abs(a[i][1] - b[i][1]) > eps) return false;
  return true;
}

export function isIdentity(c) {
  return cornersEqual(c, identityCorners());
}

// Nearest corner within `radius` (normalized units); -1 if none.
export function hitTest(corners, px, py, radius) {
  let best = -1, bestD = radius * radius;
  for (let i = 0; i < 4; i++) {
    const dx = corners[i][0] - px, dy = corners[i][1] - py;
    const d = dx * dx + dy * dy;
    if (d <= bestD) { bestD = d; best = i; }
  }
  return best;
}

// Return a new corners array with corner `index` moved to (nx,ny), clamped.
export function dragCorner(corners, index, nx, ny) {
  return corners.map((p, i) => (i === index ? [clamp01(nx), clamp01(ny)] : [p[0], p[1]]));
}
