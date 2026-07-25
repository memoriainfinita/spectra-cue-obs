import { test } from "node:test";
import assert from "node:assert/strict";
import { identityCorners, isIdentity, hitTest, dragCorner, cornersEqual } from "./corner_pin_editor.mjs";

test("identityCorners is the unit quad", () => {
  assert.deepEqual(identityCorners(), [[0, 0], [1, 0], [1, 1], [0, 1]]);
  assert.equal(isIdentity(identityCorners()), true);
});

test("hitTest picks the nearest corner within radius", () => {
  const c = identityCorners();
  assert.equal(hitTest(c, 0.01, 0.01, 0.05), 0);   // near tl
  assert.equal(hitTest(c, 0.99, 0.99, 0.05), 2);   // near br
  assert.equal(hitTest(c, 0.5, 0.5, 0.05), -1);    // center: no hit
});

test("dragCorner moves one corner and clamps to [0,1]", () => {
  const c = identityCorners();
  const moved = dragCorner(c, 0, 0.3, 0.2);
  assert.deepEqual(moved[0], [0.3, 0.2]);
  assert.deepEqual(moved[1], [1, 0]);              // others untouched
  const clamped = dragCorner(c, 0, -0.5, 1.5);
  assert.deepEqual(clamped[0], [0, 1]);            // clamped
  assert.equal(isIdentity(moved), false);
});

test("cornersEqual compares with tolerance", () => {
  assert.equal(cornersEqual(identityCorners(), identityCorners()), true);
  assert.equal(cornersEqual(identityCorners(), dragCorner(identityCorners(), 0, 0.1, 0)), false);
});
