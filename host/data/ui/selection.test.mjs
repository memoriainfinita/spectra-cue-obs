// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { emptySelection, selectOne, toggleOne, selectRange, isSelected,
         normalize, reconcile, onPlayheadMoved, movingEnd } from "./selection.mjs";

const VIS = ["a", "b", "c", "d", "e"];

test("an empty selection has no anchor", () => {
  assert.deepEqual(emptySelection(), { anchor: null, ids: [] });
});

test("a plain click replaces the whole selection", () => {
  const sel = selectOne(selectRange(selectOne(emptySelection(), "a"), VIS, "d"), "c");
  assert.deepEqual(sel, { anchor: "c", ids: ["c"] });
});

test("ctrl-click adds and the anchor follows", () => {
  const sel = toggleOne(selectOne(emptySelection(), "a"), "d");
  assert.equal(sel.anchor, "d");
  assert.deepEqual(sel.ids, ["a", "d"]);
});

test("ctrl-click on a selected cue removes it", () => {
  const sel = toggleOne(toggleOne(selectOne(emptySelection(), "a"), "d"), "a");
  assert.deepEqual(sel.ids, ["d"]);
});

test("ctrl-click never empties the selection", () => {
  // The anchor is what the inspector, waveform and warp read; with nothing
  // selected the panel would have no cue to show.
  const sel = toggleOne(selectOne(emptySelection(), "a"), "a");
  assert.deepEqual(sel.ids, ["a"]);
});

test("shift-click takes the range in visible order both ways", () => {
  const down = selectRange(selectOne(emptySelection(), "b"), VIS, "d");
  assert.deepEqual(down.ids, ["b", "c", "d"]);
  assert.equal(down.anchor, "b", "the anchor stays put so the range can be redrawn");
  const up = selectRange(selectOne(emptySelection(), "d"), VIS, "b");
  assert.deepEqual(up.ids, ["b", "c", "d"]);
});

test("shift-click replaces the previous range instead of growing it", () => {
  const first = selectRange(selectOne(emptySelection(), "b"), VIS, "e");
  const second = selectRange(first, VIS, "c");
  assert.deepEqual(second.ids, ["b", "c"]);
});

test("isSelected answers for members and non-members", () => {
  const sel = selectRange(selectOne(emptySelection(), "b"), VIS, "c");
  assert.equal(isSelected(sel, "c"), true);
  assert.equal(isSelected(sel, "e"), false);
});

// group "g" holds "g1" and "g2"; everything else is a leaf
const KIDS = { g: ["g1", "g2"] };
const descendantsOf = (id) => KIDS[id] || [];

test("normalize drops children of a selected group", () => {
  const sel = { anchor: "g1", ids: ["g", "g1", "x"] };
  assert.deepEqual(normalize(sel, descendantsOf).ids, ["g", "x"]);
});

test("normalize moves the anchor when it was the pruned child", () => {
  const sel = { anchor: "g1", ids: ["g", "g1"] };
  assert.equal(normalize(sel, descendantsOf).anchor, "g");
});

test("normalize leaves a child selected without its group alone", () => {
  const sel = { anchor: "g1", ids: ["g1", "x"] };
  assert.deepEqual(normalize(sel, descendantsOf).ids, ["g1", "x"]);
});

test("reconcile drops ids the show no longer has", () => {
  const sel = { anchor: "a", ids: ["a", "b", "c"] };
  assert.deepEqual(reconcile(sel, ["a", "c"]).ids, ["a", "c"]);
});

test("reconcile rehomes the anchor when it was deleted elsewhere", () => {
  const sel = { anchor: "b", ids: ["a", "b"] };
  const out = reconcile(sel, ["a"]);
  assert.equal(out.anchor, "a");
  assert.deepEqual(out.ids, ["a"]);
});

test("reconcile empties when nothing survives", () => {
  assert.deepEqual(reconcile({ anchor: "b", ids: ["b"] }, ["z"]), emptySelection());
});

test("reconcile keeps a cue that is merely hidden inside a collapsed group", () => {
  // The caller must pass every id in the list, collapsed or not. Feeding it the
  // visible ones would evaporate the selection the moment a group is folded.
  const sel = { anchor: "g1", ids: ["g1", "g2"] };
  assert.deepEqual(reconcile(sel, ["g", "g1", "g2", "x"]).ids, ["g1", "g2"]);
});

test("an advance collapses the selection to the new playhead", () => {
  const sel = { anchor: "a", ids: ["a", "b", "c"] };
  assert.deepEqual(onPlayheadMoved(sel, "d", "advance"), { anchor: "d", ids: ["d"] });
});

test("a select from another panel leaves this panel's selection alone", () => {
  // The whole point of the cause field: an operator clicking a row in the booth
  // must not wipe the work of whoever is editing on the LAN panel.
  const sel = { anchor: "a", ids: ["a", "b", "c"] };
  assert.deepEqual(onPlayheadMoved(sel, "d", "select"), sel);
});

test("the moving end of a downward range is its last cue", () => {
  const sel = selectRange(selectOne(emptySelection(), "b"), VIS, "d");
  assert.equal(movingEnd(sel), "d");
});

test("the moving end of an upward range is its first cue", () => {
  const sel = selectRange(selectOne(emptySelection(), "d"), VIS, "b");
  assert.equal(movingEnd(sel), "b");
});

test("a single cue is its own moving end", () => {
  assert.equal(movingEnd(selectOne(emptySelection(), "c")), "c");
});

test("an anchor in the middle falls back to the last cue", () => {
  // toggleOne can leave the anchor between the ends; either end is defensible
  // and the last one keeps shift-arrow stepping downward.
  assert.equal(movingEnd({ anchor: "c", ids: ["b", "c", "d"] }), "d");
});

test("an empty selection has no moving end", () => {
  assert.equal(movingEnd(emptySelection()), null);
});
