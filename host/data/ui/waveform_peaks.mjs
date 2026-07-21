// SPDX-License-Identifier: GPL-3.0
// Pure waveform downsampling: no Web Audio, no DOM, node-testable.

// Average N channel arrays (Float32Array-like, equal length) into one mono
// array. Empty input -> empty Float32Array.
export function mixdown(channels) {
  if (!channels || channels.length === 0) return new Float32Array(0);
  const len = channels[0].length;
  const out = new Float32Array(len);
  for (const ch of channels)
    for (let i = 0; i < len; i++) out[i] += ch[i];
  const n = channels.length;
  for (let i = 0; i < len; i++) out[i] /= n;
  return out;
}

// Downsample mono samples to `buckets` [min,max] pairs. Returns a Float32Array
// of length buckets*2: [min0,max0,min1,max1,...]. Empty buckets are [0,0].
export function computePeaks(mono, buckets) {
  const out = new Float32Array(buckets * 2);
  if (mono.length === 0 || buckets <= 0) return out;
  const per = mono.length / buckets;
  for (let b = 0; b < buckets; b++) {
    const start = Math.floor(b * per);
    const end = Math.min(mono.length, Math.floor((b + 1) * per));
    let mn = 0, mx = 0, seen = false;
    for (let i = start; i < end; i++) {
      const v = mono[i];
      if (!seen) { mn = mx = v; seen = true; }
      else { if (v < mn) mn = v; if (v > mx) mx = v; }
    }
    out[b * 2] = mn; out[b * 2 + 1] = mx;
  }
  return out;
}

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

// Downsample mono samples over [startSample, endSample) to `buckets` [min,max]
// pairs. Indices are clamped to [0, mono.length]. Empty range or buckets<=0 ->
// zeros. computePeaks(mono, b) === computePeaksRange(mono, 0, mono.length, b).
export function computePeaksRange(mono, startSample, endSample, buckets) {
  const out = new Float32Array(buckets * 2);
  if (buckets <= 0) return out;
  const s0 = Math.max(0, Math.min(mono.length, Math.floor(startSample)));
  const s1 = Math.max(0, Math.min(mono.length, Math.floor(endSample)));
  const span = s1 - s0;
  if (span <= 0) return out;
  const per = span / buckets;
  for (let b = 0; b < buckets; b++) {
    const start = s0 + Math.floor(b * per);
    const end = Math.min(s1, s0 + Math.floor((b + 1) * per));
    let mn = 0, mx = 0, seen = false;
    for (let i = start; i < end; i++) {
      const v = mono[i];
      if (!seen) { mn = mx = v; seen = true; }
      else { if (v < mn) mn = v; if (v > mx) mx = v; }
    }
    out[b * 2] = mn; out[b * 2 + 1] = mx;
  }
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
