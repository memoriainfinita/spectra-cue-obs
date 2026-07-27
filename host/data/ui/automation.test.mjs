// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert";
import { RANGE, parseLane, writeLane, addPoint, movePoint } from "./automation.mjs";

test("parseLane reads an automation lane by target, clamped and sorted", () => {
  const cue = { params: { automation: [
    { target: "pan", points: [[2000, 0.5], [0, -2], [1000, 0.2]] } ] } };
  const pts = parseLane(cue, "pan", RANGE.pan);
  assert.deepEqual(pts, [[0, -1], [1000, 0.2], [2000, 0.5]]);   // -2 clamped to -1
});

test("parseLane falls back to legacy volume_envelope for volume", () => {
  const cue = { params: { volume_envelope: [[0, 1.0], [1000, 0.0]] } };
  assert.deepEqual(parseLane(cue, "volume", RANGE.volume), [[0, 1], [1000, 0]]);
});

test("parseLane prefers automation over legacy volume_envelope", () => {
  const cue = { params: {
    automation: [{ target: "volume", points: [[0, 0.4]] }],
    volume_envelope: [[0, 0.9]] } };
  assert.deepEqual(parseLane(cue, "volume", RANGE.volume), [[0, 0.4]]);
});

test("writeLane replaces one lane, preserves others, drops legacy key", () => {
  const cue = { params: {
    volume_envelope: [[0, 0.9]],
    automation: [{ target: "volume", points: [[0, 0.4]] }] } };
  const out = writeLane(cue, "pan", [[0, -0.5]]);
  assert.equal(out.params.volume_envelope, undefined);
  const vol = out.params.automation.find((l) => l.target === "volume");
  const pan = out.params.automation.find((l) => l.target === "pan");
  assert.deepEqual(vol.points, [[0, 0.4]]);
  assert.deepEqual(pan.points, [[0, -0.5]]);
});

test("addPoint/movePoint clamp value to the given range", () => {
  let pts = addPoint([], 500, 5, 2000, -1, 1);
  assert.deepEqual(pts, [[500, 1]]);                 // clamped to hi=1
  pts = movePoint([[0, 0], [1000, 0]], 0, 1500, -9, 2000, -1, 1);
  assert.deepEqual(pts[0], [1000, -1]);              // pos clamped to upper neighbor, value to lo=-1
});
