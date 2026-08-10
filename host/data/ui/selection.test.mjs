// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { emptySelection, selectOne, toggleOne, selectRange, isSelected } from "./selection.mjs";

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
