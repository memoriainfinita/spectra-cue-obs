// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { cueOptions, cueOptionsWith } from "./cue_options.mjs";

const show = {
  lists: [{ cues: [{ id: "g", number: "1", name: "Group", children: [{ id: "a", number: "1.1", name: "" }] }] },
          { cues: [{ id: "b", number: "2", name: "Rain" }] }],
  button_sets: [{ layout: [{ cue_ref: "b" }, { cue: { id: "own", number: "", name: "Horn" } }] }],
};

test("every cue once: nested, from every list, and owned by a button", () => {
  assert.deepEqual(cueOptions(show), [
    { value: "g", label: "1 Group" }, { value: "a", label: "1.1" },
    { value: "b", label: "2 Rain" }, { value: "own", label: "Horn" }]);
  assert.deepEqual(cueOptions(null), []);
});

test("an id that names no cue stays visible", () => {
  assert.deepEqual(cueOptionsWith(show, "gone", "(missing)")[0],
                   { value: "gone", label: "gone (missing)" });
  assert.equal(cueOptionsWith(show, "a", "(missing)").length, 4);
  assert.equal(cueOptionsWith(show, "", "(missing)").length, 4);
});
