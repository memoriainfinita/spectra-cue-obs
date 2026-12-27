// SPDX-License-Identifier: GPL-3.0
// Pure waveform view geometry (channel bands, zoom window): no DOM, node-testable.

// Split a canvas height into `n` equal stacked bands (top-to-bottom). Each band
// carries its vertical center `mid` and half-height `half` (amplitude scale).
// n===1 reproduces the mono geometry (mid=height/2, half=height/2).
export function channelBands(height, n) {
  const out = [];
  if (n <= 0 || height <= 0) return out;
  const bandH = height / n;
  for (let i = 0; i < n; i++) out.push({ mid: bandH * i + bandH / 2, half: bandH / 2 });
  return out;
}

// New visible window after applying `factor` (>1 zoom in, <1 zoom out) while
// keeping `anchorMs` at the same relative x. Not clamped: callers compose
// clampWindow(zoomWindow(...)).
export function zoomWindow({ startMs, endMs }, fileMs, factor, anchorMs) {
  const span = endMs - startMs;
  const newSpan = span / factor;
  const rel = span > 0 ? (anchorMs - startMs) / span : 0;
  const s = anchorMs - rel * newSpan;
  return { startMs: s, endMs: s + newSpan };
}

// Force 0 <= startMs < endMs <= fileMs with minWinMs <= span <= fileMs. On
// overflow the window is anchored to the nearest edge, preserving the span.
export function clampWindow({ startMs, endMs }, fileMs, minWinMs) {
  let span = endMs - startMs;
  if (span > fileMs) span = fileMs;
  if (span < minWinMs) span = Math.min(minWinMs, fileMs);
  let s = startMs;
  if (s < 0) s = 0;
  if (s + span > fileMs) s = fileMs - span;
  if (s < 0) s = 0;
  return { startMs: s, endMs: s + span };
}
