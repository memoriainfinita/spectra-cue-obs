// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { slotAt, buttonsOnPage, computeAssign, computeMove, computeSetKey, resolveButtonCue,
         activeSet }
  from "./action_buttons.mjs";

test("slotAt finds by page/row/col", () => {
  const layout = [{ page: 0, row: 1, col: 2, cue_ref: "c1" }];
  assert.equal(slotAt(layout, 0, 1, 2).cue_ref, "c1");
  assert.equal(slotAt(layout, 0, 0, 0), null);
});

test("buttonsOnPage filters by page", () => {
  const layout = [{ page: 0, row: 0, col: 0 }, { page: 1, row: 0, col: 0 }];
  assert.equal(buttonsOnPage(layout, 1).length, 1);
  assert.equal(buttonsOnPage(layout, 1)[0].page, 1);
});

test("computeAssign replaces the occupant of a cell", () => {
  const layout = [{ page: 0, row: 0, col: 0, cue_ref: "old" }];
  const next = computeAssign(layout, 0, 0, 0, "new");
  assert.equal(next.length, 1);
  assert.equal(slotAt(next, 0, 0, 0).cue_ref, "new");
});

test("computeMove swaps two occupied cells", () => {
  const layout = [{ page: 0, row: 0, col: 0, cue_ref: "a" },
                  { page: 0, row: 0, col: 1, cue_ref: "b" }];
  const next = computeMove(layout, { page: 0, row: 0, col: 0 }, { page: 0, row: 0, col: 1 });
  assert.equal(slotAt(next, 0, 0, 1).cue_ref, "a");
  assert.equal(slotAt(next, 0, 0, 0).cue_ref, "b");
});

test("computeMove into an empty cell just relocates", () => {
  const layout = [{ page: 0, row: 0, col: 0, cue_ref: "a" }];
  const next = computeMove(layout, { page: 0, row: 0, col: 0 }, { page: 0, row: 1, col: 0 });
  assert.equal(slotAt(next, 0, 1, 0).cue_ref, "a");
  assert.equal(slotAt(next, 0, 0, 0), null);
});

test("computeSetKey releases the key from any other slot", () => {
  const layout = [{ page: 0, row: 0, col: 0, key: "q", cue_ref: "a" },
                  { page: 0, row: 0, col: 1, key: "", cue_ref: "b" }];
  const next = computeSetKey(layout, 0, 0, 1, "q");
  assert.equal(slotAt(next, 0, 0, 1).key, "q");
  assert.equal(slotAt(next, 0, 0, 0).key, "");
});

test("resolveButtonCue returns owned cue or resolves a reference", () => {
  const show = { lists: [{ cues: [{ id: "c1", name: "Ref" }] }] };
  assert.equal(resolveButtonCue(show, { cue_ref: "c1" }).name, "Ref");
  assert.equal(resolveButtonCue(show, { cue: { id: "own", name: "Own" } }).name, "Own");
  assert.equal(resolveButtonCue(show, { cue_ref: "missing" }), null);
});

test("activeSet selects by id, falls back to first, null when empty", () => {
  const show = { button_sets: [{ id: "A" }, { id: "B" }], active_set_id: "B" };
  assert.equal(activeSet(show, "B").id, "B");
  assert.equal(activeSet(show, "zzz").id, "A");   // fallback to first
  assert.equal(activeSet({ button_sets: [] }, "x"), null);
});
