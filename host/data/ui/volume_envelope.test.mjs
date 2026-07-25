// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { parseEnvelope, addPoint, movePoint, removePoint, pointIndexNear }
  from "./volume_envelope.mjs";

test("parseEnvelope: missing -> empty, present -> sorted+clamped", () => {
  assert.deepEqual(parseEnvelope({}), []);
  assert.deepEqual(parseEnvelope({ params: {} }), []);
  const pts = parseEnvelope({ params: { volume_envelope: [[2000, 0.5], [0, 1.4], [1000, -0.2]] } });
  assert.deepEqual(pts, [[0, 1], [1000, 0], [2000, 0.5]]);
});

test("addPoint: inserts sorted and clamps to domain", () => {
  const pts = addPoint([[0, 1], [2000, 0]], 1000, 0.5, 5000);
  assert.deepEqual(pts, [[0, 1], [1000, 0.5], [2000, 0]]);
  assert.deepEqual(addPoint([], 9999, 2, 3000), [[3000, 1]]);   // pos + level clamped
});

test("movePoint: clamps between neighbors, keeps order", () => {
  const base = [[0, 1], [1000, 0.5], [2000, 0]];
  // try to drag the middle point past the right neighbor -> clamped to 2000
  assert.deepEqual(movePoint(base, 1, 9000, 0.9, 5000), [[0, 1], [2000, 0.9], [2000, 0]]);
  // level clamps to [0,1]
  assert.deepEqual(movePoint(base, 0, -500, 5, 5000), [[0, 1], [1000, 0.5], [2000, 0]]);
});

test("removePoint: drops the index", () => {
  assert.deepEqual(removePoint([[0, 1], [1000, 0.5]], 0), [[1000, 0.5]]);
});

test("pointIndexNear: nearest within tolerance, else -1", () => {
  const pts = [[0, 1], [1000, 0.5], [2000, 0]];
  assert.equal(pointIndexNear(pts, 1040, 100), 1);
  assert.equal(pointIndexNear(pts, 1500, 100), -1);
});
