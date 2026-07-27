// SPDX-License-Identifier: GPL-3.0
// Pure automation-lane point math: no DOM, no Preact. Points are [posMs, value]
// arrays, sorted by posMs ascending, value clamped to the target range.
export const RANGE = { volume: [0, 1], pan: [-1, 1] };

const clampV = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);
const clampMs = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);
const bySort = (a, b) => a[0] - b[0];

function normalize(raw, lo, hi) {
  if (!Array.isArray(raw)) return [];
  return raw
    .filter((p) => Array.isArray(p) && p.length >= 2)
    .map((p) => [Math.round(p[0]), clampV(p[1], lo, hi)])
    .sort(bySort);
}

// Points of the lane `target`. Reads params.automation; falls back to the legacy
// params.volume_envelope only for the volume target.
export function parseLane(cue, target, range) {
  const [lo, hi] = range;
  const lanes = cue && cue.params && cue.params.automation;
  if (Array.isArray(lanes)) {
    const lane = lanes.find((l) => l && l.target === target);
    return lane ? normalize(lane.points, lo, hi) : [];
  }
  if (target === "volume") return normalize(cue && cue.params && cue.params.volume_envelope, lo, hi);
  return [];
}

// New cue with the target lane replaced/inserted, other lanes preserved, and the
// legacy volume_envelope key retired.
export function writeLane(cue, target, points) {
  const src = (cue.params && Array.isArray(cue.params.automation)) ? cue.params.automation : [];
  const others = src.filter((l) => l && l.target !== target);
  const automation = [...others, { target, points }];
  const params = { ...(cue.params || {}), automation };
  delete params.volume_envelope;
  return { ...cue, params };
}

export function addPoint(points, posMs, value, fileMs, lo, hi) {
  const p = [clampMs(Math.round(posMs), 0, fileMs), clampV(value, lo, hi)];
  return [...points, p].sort(bySort);
}

// Move point `index`. posMs is clamped between its neighbors so the array stays
// ordered and the index stays valid; value clamped to [lo,hi].
export function movePoint(points, index, posMs, value, fileMs, lo, hi) {
  if (index < 0 || index >= points.length) return points;
  const loMs = index > 0 ? points[index - 1][0] : 0;
  const hiMs = index < points.length - 1 ? points[index + 1][0] : fileMs;
  const out = points.map((p) => [p[0], p[1]]);
  out[index] = [clampMs(Math.round(posMs), loMs, hiMs), clampV(value, lo, hi)];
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
