// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { curveValue, envelopePoints } from "./curves.mjs";

test("curveValue: linear is identity", () => {
  assert.equal(curveValue("linear", 0), 0);
  assert.equal(curveValue("linear", 0.5), 0.5);
  assert.equal(curveValue("linear", 1), 1);
});

test("curveValue: presets match core formulas", () => {
  assert.equal(curveValue("ease_in", 0.5), 0.25);              // t*t
  assert.equal(curveValue("ease_out", 0.5), 0.75);             // 1-(1-t)^2
  assert.equal(curveValue("s_curve", 0.5), 0.5);               // t*t*(3-2t)
});

test("curveValue: accepts a {shape} object", () => {
  assert.equal(curveValue({ shape: "ease_in" }, 0.5), 0.25);
});

test("curveValue: clamps t to [0,1]", () => {
  assert.equal(curveValue("linear", -1), 0);
  assert.equal(curveValue("linear", 2), 1);
});

test("curveValue: custom interpolates its points", () => {
  const c = { shape: "custom", points: [[0, 0], [0.5, 0.8], [1, 1]] };
  assert.equal(curveValue(c, 0.25), 0.4);   // halfway from 0 to 0.8
  assert.equal(curveValue(c, 0.5), 0.8);
});

test("curveValue: unknown / missing shape falls back to linear", () => {
  assert.equal(curveValue(undefined, 0.5), 0.5);
  assert.equal(curveValue({ shape: "nope" }, 0.5), 0.5);
});

// Geometry. fileMs=1000, width=1000 -> 1px per ms. height=100 -> gain 0 at y=100, gain 1 at y=0.
const BASE = { inMs: 0, outMs: 1000, fileMs: 1000, width: 1000, height: 100 };

test("envelopePoints: empty when window is non-positive", () => {
  assert.deepEqual(envelopePoints({ ...BASE, outMs: 0, fadeInMs: 0, fadeOutMs: 0 }), []);
});

test("envelopePoints: fade-in rises from bottom to top over the fade", () => {
  const pts = envelopePoints({ ...BASE, fadeInMs: 200, fadeOutMs: 0, curveIn: "linear" });
  const first = pts[0];
  assert.equal(first[0], 0);                       // x at inMs
  assert.equal(first[1], 100);                      // g=0 -> y=bottom
  const atEnd = pts.find(p => p[0] === 200);         // inMs+fadeIn
  assert.equal(atEnd[1], 0);                         // g=1 -> y=top
  const last = pts[pts.length - 1];
  assert.equal(last[0], 1000);                       // x at outMs
  assert.equal(last[1], 0);                          // stays at top (no fade-out)
});

test("envelopePoints: fade-out falls from top to bottom over the fade", () => {
  const pts = envelopePoints({ ...BASE, fadeInMs: 0, fadeOutMs: 200, curveOut: "linear" });
  assert.equal(pts[0][1], 0);                        // g=1 at inMs -> top
  const knee = pts.find(p => p[0] === 800);          // outMs-fadeOut
  assert.equal(knee[1], 0);
  const last = pts[pts.length - 1];
  assert.equal(last[0], 1000);
  assert.equal(last[1], 100);                         // g=0 -> bottom
});

test("envelopePoints: overlapping fades never reach full gain (peak clipped)", () => {
  const pts = envelopePoints({ ...BASE, fadeInMs: 700, fadeOutMs: 700,
                               curveIn: "linear", curveOut: "linear" });
  // The fades overlap, so one of the two is below 1 at every point.
  assert.ok(Math.min(...pts.map(p => p[1])) > 0, "gain < 1 everywhere (y never at top)");
  assert.ok(pts.every((p, i) => i === 0 || p[0] >= pts[i - 1][0]), "x monotonic");
});

test("envelopePoints: clamps fades to the window", () => {
  const pts = envelopePoints({ ...BASE, fadeInMs: 5000, fadeOutMs: 0, curveIn: "linear" });
  // fadeIn clamped to 1000; top reached at outMs.
  assert.equal(pts[pts.length - 1][0], 1000);
  assert.equal(pts[pts.length - 1][1], 0);
});

test("envelopePoints: window params rescale x", () => {
  const args = { inMs: 0, outMs: 1000, fadeInMs: 200, fadeOutMs: 0,
                 curveIn: "linear", curveOut: "linear",
                 fileMs: 1000, width: 100, height: 50 };
  const full = envelopePoints(args);
  // Same window as the file -> identical to defaults.
  const same = envelopePoints({ ...args, viewStartMs: 0, viewSpanMs: 1000 });
  assert.deepEqual(same, full);
  // Zoomed to [0,500]: x of a given ms doubles (span halved).
  const zoomed = envelopePoints({ ...args, viewStartMs: 0, viewSpanMs: 500 });
  const mid = full.find(([x]) => x > 0);
  const midZ = zoomed.find(([, y], i) => zoomed[i][1] === mid[1]);
  assert.ok(midZ[0] > mid[0]);
});
