// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { findCue, isSelfOrDescendant, computeMove, resolveDropTarget } from "./dnd_drop.mjs";

// Top level: c1, c2, g1(timeline: c3, c4), c5
const show = { lists: [{ id: "L", cues: [
  { id: "c1", group_mode: "none", children: [] },
  { id: "c2", group_mode: "none", children: [] },
  { id: "g1", group_mode: "timeline", children: [
    { id: "c3", group_mode: "none", children: [] },
    { id: "c4", group_mode: "none", children: [] },
  ] },
  { id: "c5", group_mode: "none", children: [] },
] }] };

test("findCue walks nested groups", () => {
  assert.equal(findCue(show, "c4").id, "c4");
  assert.equal(findCue(show, "nope"), null);
});
test("isSelfOrDescendant", () => {
  assert.equal(isSelfOrDescendant(findCue(show, "g1"), "g1"), true);
  assert.equal(isSelfOrDescendant(findCue(show, "g1"), "c3"), true);
  assert.equal(isSelfOrDescendant(findCue(show, "g1"), "c1"), false);
});
test("reorder DOWN within top level applies off-by-one", () => {
  // Move c1 (index 0) to after c2 (index 1). Visual insert = 2; take_cue removes c1
  // first, so the emitted index is 1.
  assert.deepEqual(computeMove(show, "c1", "c2", "after"),
    { list_id: "L", parent_id: "", index: 1 });
});
test("reorder UP within top level: no off-by-one", () => {
  // Move c5 (index 3) to before c2 (index 1) → index 1, target before source.
  assert.deepEqual(computeMove(show, "c5", "c2", "before"),
    { list_id: "L", parent_id: "", index: 1 });
});
test("drop INTO a group appends as last child", () => {
  assert.deepEqual(computeMove(show, "c1", "g1", "into"),
    { list_id: "L", parent_id: "g1", index: 2 });
});
test("drop OUT of a group to top level", () => {
  // Move c3 to after g1 (top level index 2) → after g1 → index 3.
  assert.deepEqual(computeMove(show, "c3", "g1", "after"),
    { list_id: "L", parent_id: "", index: 3 });
});
test("descendant guard: group into its own child → null", () => {
  assert.equal(computeMove(show, "g1", "c3", "before"), null);
  assert.equal(computeMove(show, "g1", "g1", "into"), null);
});
test("no-op drop returns null", () => {
  // c1 dropped before c2 → visual index 1, same parent, > source 0 → -1 → 0 = source.
  assert.equal(computeMove(show, "c1", "c2", "before"), null);
});
test("resolveDropTarget: before/after use the over cue's parent and index", () => {
  assert.deepEqual(resolveDropTarget(show, "c2", "before"), { list_id: "L", parent_id: "", index: 1 });
  assert.deepEqual(resolveDropTarget(show, "c2", "after"),  { list_id: "L", parent_id: "", index: 2 });
});
test("resolveDropTarget: into a group appends as last child", () => {
  assert.deepEqual(resolveDropTarget(show, "g1", "into"), { list_id: "L", parent_id: "g1", index: 2 });
});
test("resolveDropTarget: into a non-group is null", () => {
  assert.equal(resolveDropTarget(show, "c1", "into"), null);
});
test("resolveDropTarget: nested child keeps its parent", () => {
  assert.deepEqual(resolveDropTarget(show, "c3", "before"), { list_id: "L", parent_id: "g1", index: 0 });
});
