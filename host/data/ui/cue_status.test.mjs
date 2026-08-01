// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { rowMarkers } from "./cue_status.mjs";

test("a quiet row shows nothing", () => {
  assert.deepEqual(rowMarkers({}), []);
});

test("the playhead marker comes first", () => {
  assert.deepEqual(rowMarkers({ playhead: true, live: { paused: false } }),
    ["playhead", "running"]);
});

test("a paused instance is not a running one", () => {
  assert.deepEqual(rowMarkers({ live: { paused: true } }), ["paused"]);
});

test("broken and disarmed stack after playback", () => {
  assert.deepEqual(rowMarkers({ live: { paused: false }, broken: true, armed: false }),
    ["running", "broken", "disarmed"]);
});

test("armed defaults to true: only an explicit false disarms", () => {
  assert.deepEqual(rowMarkers({ armed: undefined }), []);
  assert.deepEqual(rowMarkers({ armed: false }), ["disarmed"]);
});
