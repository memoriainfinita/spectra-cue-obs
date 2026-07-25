// SPDX-License-Identifier: GPL-3.0
// Pure volume-envelope point math: no DOM, no Preact. Points are [posMs, level]
// arrays, sorted by posMs ascending, level in [0,1], pos in [0, fileMs].
const clamp01 = (v) => (v < 0 ? 0 : v > 1 ? 1 : v);
const clampMs = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);
const bySort = (a, b) => a[0] - b[0];

export function parseEnvelope(cue) {
  const raw = cue && cue.params && cue.params.volume_envelope;
  if (!Array.isArray(raw)) return [];
  return raw
    .filter((p) => Array.isArray(p) && p.length >= 2)
    .map((p) => [Math.round(p[0]), clamp01(p[1])])
    .sort(bySort);
}

export function addPoint(points, posMs, level, fileMs) {
  const p = [clampMs(Math.round(posMs), 0, fileMs), clamp01(level)];
  return [...points, p].sort(bySort);
}

// Move point `index`. posMs is clamped between its neighbors so the array stays
// ordered and the index stays valid; level clamped to [0,1].
export function movePoint(points, index, posMs, level, fileMs) {
  if (index < 0 || index >= points.length) return points;
  const lo = index > 0 ? points[index - 1][0] : 0;
  const hi = index < points.length - 1 ? points[index + 1][0] : fileMs;
  const out = points.map((p) => [p[0], p[1]]);
  out[index] = [clampMs(Math.round(posMs), lo, hi), clamp01(level)];
  return out;
}

export function removePoint(points, index) {
  return points.filter((_, i) => i !== index);
}

// Index of the nearest point within tolMs of posMs; -1 if none. Routes a
// double-click to delete (near a point) vs add (empty).
export function pointIndexNear(points, posMs, tolMs) {
  let best = -1, bestD = tolMs;
  for (let i = 0; i < points.length; i++) {
    const d = Math.abs(points[i][0] - posMs);
    if (d <= bestD) { bestD = d; best = i; }
  }
  return best;
}
