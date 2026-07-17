// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { mixdown, computePeaks } from "./waveform_peaks.mjs";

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
