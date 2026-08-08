// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";

import { isShot, append, trim, limitFrom } from "./shot_list.mjs";

test("isShot keeps cue starts and nothing else", () => {
  assert.equal(isShot({ type: "cue_started", cue_id: "c1" }), true);
  assert.equal(isShot({ type: "cue_progress", cue_id: "c1" }), false);
  assert.equal(isShot({ type: "cue_started", cue_id: "" }), false);
  assert.equal(isShot({ type: "cue_started" }), false);
  assert.equal(isShot(null), false);
});

test("append puts the newest first and caps the length", () => {
  let list = [];
  list = append(list, { cue_id: "a" }, 3);
  list = append(list, { cue_id: "b" }, 3);
  assert.deepEqual(list.map((e) => e.cue_id), ["b", "a"]);

  list = append(list, { cue_id: "c" }, 3);
  list = append(list, { cue_id: "d" }, 3);
  assert.deepEqual(list.map((e) => e.cue_id), ["d", "c", "b"]);
});

test("append does not mutate the array it was given", () => {
  // The panel holds the previous array while it renders; mutating it under
  // Preact paints a state nobody chose.
  const before = [{ cue_id: "a" }];
  const after = append(before, { cue_id: "b" }, 5);
  assert.equal(before.length, 1);
  assert.notEqual(before, after);
});

test("trim applies a lowered limit at once", () => {
  const list = [1, 2, 3, 4, 5].map((n) => ({ cue_id: String(n) }));
  assert.equal(trim(list, 2).length, 2);
  assert.equal(trim(list, 99).length, 5);
});

test("a limit of zero or nonsense still keeps one entry", () => {
  // Better one than none: an empty view reads as "nothing fired", which is a
  // different and wrong statement.
  assert.equal(append([], { cue_id: "a" }, 0).length, 1);
  assert.equal(trim([{ cue_id: "a" }], -3).length, 1);
});

test("limitFrom survives whatever was on disk", () => {
  assert.equal(limitFrom({ limit: 5 }), 5);
  assert.equal(limitFrom({ limit: "8" }), 8);
  assert.equal(limitFrom({ limit: 2.7 }), 2);
  assert.equal(limitFrom({}), 20);
  assert.equal(limitFrom(null), 20);
  assert.equal(limitFrom({ limit: 0 }), 20);
  assert.equal(limitFrom({ limit: "many" }), 20);
});
