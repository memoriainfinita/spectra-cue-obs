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
