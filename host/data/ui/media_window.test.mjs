// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { ownDuration, outPoint, editableDuration, trimLeft, isLooping, playingTime } from "./media_window.mjs";

const audio = (params) => ({ id: "a", type: "audio", params });

test("ownDuration: the window of a media cue, at its speed", () => {
  assert.equal(ownDuration(audio({ media_in_ms: 1000, media_out_ms: 7000 })), 6000);
  assert.equal(ownDuration(audio({ media_in_ms: 1000, media_out_ms: 7000, rate: 2 })), 3000);
  assert.equal(ownDuration(audio({ media_in_ms: 1000 })), null);
  assert.equal(ownDuration({ type: "audio" }), null);
});

test("ownDuration: any other cue keeps its duration_ms", () => {
  assert.equal(ownDuration({ type: "image", duration_ms: 3000 }), 3000);
  assert.equal(ownDuration({ type: "image" }), null);
});

test("outPoint: the stored one, else the end of the file", () => {
  assert.equal(outPoint(audio({ media_out_ms: 7000 }), 9000), 7000);
  assert.equal(outPoint(audio({ media_in_ms: 1000, rate: 2 }), 4500), 10000);
  assert.equal(outPoint(audio({}), null), null);
  assert.equal(outPoint(audio({ loop: true, loop_count: 3 }), 30000), null);
});

test("editableDuration: a finite loop never offers its total as the value to edit", () => {
  assert.equal(editableDuration(audio({}), 9000), 9000);
  assert.equal(editableDuration(audio({ loop: true, loop_count: 3 }), 27000), null);
  assert.equal(editableDuration(audio({ loop: true, media_out_ms: 4000 }), 12000), 4000);
  assert.equal(isLooping({ type: "image", params: { loop: true } }), false);
});

test("trimLeft: the in-point advances at the cue's speed and the out stays", () => {
  const c = trimLeft(audio({ media_in_ms: 1000, media_out_ms: 9000, rate: 2 }), 500, 1000);
  assert.equal(c.pre_wait_ms, 1500);
  assert.deepEqual(c.params, { media_in_ms: 3000, media_out_ms: 9000, rate: 2 });
  assert.equal(ownDuration(c), 3000);   // 4000 before, 1000 less
  assert.equal(trimLeft(audio({ media_in_ms: 100 }), 500, -200).params.media_in_ms, 0);
});

test("playingTime: a point of the file, counted from the in-point at the speed", () => {
  assert.equal(playingTime(audio({}), 5000), 5000);
  assert.equal(playingTime(audio({ media_in_ms: 1000 }), 5000), 4000);
  assert.equal(playingTime(audio({ media_in_ms: 1000, rate: 2 }), 5000), 2000);
  assert.equal(playingTime(audio({ media_in_ms: 1000 }), 400), 0);
});
