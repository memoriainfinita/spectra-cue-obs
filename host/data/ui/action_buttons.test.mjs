// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { slotAt, resolveButtonCue, activeSet } from "./action_buttons.mjs";

test("slotAt finds by page/row/col", () => {
  const layout = [{ page: 0, row: 1, col: 2, cue_ref: "c1" }];
  assert.equal(slotAt(layout, 0, 1, 2).cue_ref, "c1");
  assert.equal(slotAt(layout, 0, 0, 0), null);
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
