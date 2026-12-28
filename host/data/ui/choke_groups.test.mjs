// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { chokeOptions } from "./choke_groups.mjs";

const show = (cues) => ({ lists: [{ id: "L", cues }] });
const cue = (id, choke, children) => ({ id, choke_group: choke, children });

test("an empty show offers None and the first group", () => {
  assert.deepEqual(chokeOptions(show([]), 0),
    [{ value: 0, kind: "none" }, { value: 1, kind: "new" }]);
});

test("used groups are listed in ascending order, without repeats", () => {
  const s = show([cue("a", 2), cue("b", 1), cue("c", 2), cue("d", 0)]);
  assert.deepEqual(chokeOptions(s, 0), [
    { value: 0, kind: "none" },
    { value: 1, kind: "group" },
    { value: 2, kind: "group" },
    { value: 3, kind: "new" },
  ]);
});

test("groups inside nested children count too", () => {
  const s = show([cue("g", 0, [cue("a", 5), cue("h", 0, [cue("b", 7)])])]);
  assert.deepEqual(chokeOptions(s, 0).map((o) => o.value), [0, 5, 7, 8]);
});

test("a cue owned by an Action Button counts too", () => {
  const s = { ...show([cue("a", 1)]),
              button_sets: [{ id: "S", layout: [{}, { cue: cue("b", 0, [cue("c", 4)]) }, { cue: cue("d", 2) }] }] };
  assert.deepEqual(chokeOptions(s, 0).map((o) => o.value), [0, 1, 2, 4, 5]);
});

test("the new group is always one past the highest used", () => {
  const s = show([cue("a", 4)]);
  const opts = chokeOptions(s, 0);
  assert.deepEqual(opts[opts.length - 1], { value: 5, kind: "new" });
});

test("the current value is offered even if no cue carries it", () => {
  const opts = chokeOptions(show([]), 9);
  assert.deepEqual(opts, [
    { value: 0, kind: "none" },
    { value: 9, kind: "group" },
    { value: 10, kind: "new" },
  ]);
});

test("a missing or malformed show does not throw", () => {
  assert.deepEqual(chokeOptions(null, 0), [{ value: 0, kind: "none" }, { value: 1, kind: "new" }]);
  assert.deepEqual(chokeOptions({}, 0), [{ value: 0, kind: "none" }, { value: 1, kind: "new" }]);
});
