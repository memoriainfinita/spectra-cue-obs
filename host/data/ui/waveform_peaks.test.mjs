// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { mixdown, computePeaks, channelBands,
         computePeaksRange, zoomWindow, clampWindow } from "./waveform_peaks.mjs";

test("mixdown: averages channels", () => {
  const l = Float32Array.from([1, -1, 0.5]);
  const r = Float32Array.from([-1, 1, 0.5]);
  assert.deepEqual(Array.from(mixdown([l, r])), [0, 0, 0.5]);
});

test("mixdown: single channel is unchanged", () => {
  const m = Float32Array.from([0.2, -0.4]);
  // Compare against the Float32-roundtripped input: "unchanged" means the same
  // samples, not the double literals (0.2 is not exactly representable in f32).
  assert.deepEqual(Array.from(mixdown([m])), Array.from(m));
});

test("mixdown: empty input -> empty", () => {
  assert.equal(mixdown([]).length, 0);
});

test("computePeaks: min/max per bucket", () => {
  const mono = Float32Array.from([0, 1, -1, 0.5, -0.5, 0.25]);
  const pk = computePeaks(mono, 3);            // 2 samples per bucket
  assert.deepEqual(Array.from(pk), [0, 1, -1, 0.5, -0.5, 0.25]);
});

test("computePeaks: fewer samples than buckets still yields buckets pairs", () => {
  const pk = computePeaks(Float32Array.from([0.5]), 4);
  assert.equal(pk.length, 8);
});

test("computePeaks: empty mono -> all zero pairs", () => {
  const pk = computePeaks(new Float32Array(0), 2);
  assert.deepEqual(Array.from(pk), [0, 0, 0, 0]);
});

test("channelBands: single band spans full height (mono geometry)", () => {
  assert.deepEqual(channelBands(200, 1), [{ mid: 100, half: 100 }]);
});

test("channelBands: two stacked bands split the height", () => {
  assert.deepEqual(channelBands(200, 2), [
    { mid: 50, half: 50 },
    { mid: 150, half: 50 },
  ]);
});

test("channelBands: n<=0 or height<=0 -> empty", () => {
  assert.deepEqual(channelBands(200, 0), []);
  assert.deepEqual(channelBands(0, 2), []);
});

test("computePeaksRange: sub-range min/max per bucket", () => {
  const mono = Float32Array.from([0, 1, -1, 0.5, -0.5, 0.25]);
  // range [2,6) = [-1, 0.5, -0.5, 0.25], 2 buckets -> 2 samples each
  const pk = computePeaksRange(mono, 2, 6, 2);
  assert.deepEqual(Array.from(pk), [-1, 0.5, -0.5, 0.25]);
});

test("computePeaksRange: full range equals computePeaks", () => {
  const mono = Float32Array.from([0, 1, -1, 0.5, -0.5, 0.25]);
  const a = computePeaksRange(mono, 0, mono.length, 3);
  const b = computePeaks(mono, 3);
  assert.deepEqual(Array.from(a), Array.from(b));
});

test("computePeaksRange: clamps out-of-bounds indices", () => {
  const mono = Float32Array.from([0.5, -0.5]);
  const pk = computePeaksRange(mono, -10, 999, 1);
  assert.deepEqual(Array.from(pk), [-0.5, 0.5]);
});

test("computePeaksRange: empty range -> zero pairs", () => {
  const mono = Float32Array.from([0.5, -0.5]);
  assert.deepEqual(Array.from(computePeaksRange(mono, 1, 1, 2)), [0, 0, 0, 0]);
  assert.deepEqual(Array.from(computePeaksRange(mono, 0, 2, 0)), []);
});

test("zoomWindow: zoom in keeps anchor fixed", () => {
  const v = zoomWindow({ startMs: 0, endMs: 1000 }, 1000, 2, 500);
  assert.deepEqual(v, { startMs: 250, endMs: 750 });   // span 1000 -> 500, centered on 500
});

test("zoomWindow: zoom out widens (unclamped)", () => {
  const v = zoomWindow({ startMs: 250, endMs: 750 }, 1000, 0.5, 500);
  assert.deepEqual(v, { startMs: 0, endMs: 1000 });
});

test("zoomWindow: anchor off-center recolocates start", () => {
  const v = zoomWindow({ startMs: 0, endMs: 1000 }, 1000, 2, 0);
  assert.deepEqual(v, { startMs: 0, endMs: 500 });      // anchor at 0 stays at left edge
});

test("clampWindow: span floored to minWinMs", () => {
  const v = clampWindow({ startMs: 500, endMs: 502 }, 1000, 10);
  assert.equal(v.endMs - v.startMs, 10);
});

test("clampWindow: span capped to fileMs", () => {
  const v = clampWindow({ startMs: -200, endMs: 1400 }, 1000, 10);
  assert.deepEqual(v, { startMs: 0, endMs: 1000 });
});

test("clampWindow: anchors to right edge when overflowing", () => {
  const v = clampWindow({ startMs: 800, endMs: 1200 }, 1000, 10);
  assert.deepEqual(v, { startMs: 600, endMs: 1000 });   // span 400 preserved, pinned to end
});

test("clampWindow: anchors to left edge when underflowing", () => {
  const v = clampWindow({ startMs: -100, endMs: 300 }, 1000, 10);
  assert.deepEqual(v, { startMs: 0, endMs: 400 });
});
