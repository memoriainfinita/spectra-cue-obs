// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { flattenActive, listOfCue } from "./active_cues.mjs";

const show = {
  lists: [{
    id: "L", cues: [
      { id: "c1", number: "1", name: "Intro", children: [] },
      { id: "g1", number: "2", name: "Scene", group_mode: "timeline", children: [
        { id: "g1a", number: "2.1", name: "Bed", children: [] },
        { id: "g1b", number: "2.2", name: "Hit", children: [] },
      ] },
    ],
  }],
  button_sets: [{
    id: "SET1", layout: [
      { page: 0, row: 0, col: 0, cue_ref: "c1" },
      { page: 0, row: 1, col: 0, cue: { id: "own1", number: "9", name: "Blip", children: [] } },
    ],
  }],
};

test("flattenActive: only live cues, in show order", () => {
  const rows = flattenActive(show, { c1: {}, g1b: {} });
  assert.deepEqual(rows.map(r => r.cue.id), ["c1", "g1b"]);
});

test("flattenActive: live group nests live children with depth", () => {
  const rows = flattenActive(show, { g1: {}, g1a: {}, g1b: {} });
  assert.deepEqual(rows.map(r => [r.cue.id, r.depth]),
    [["g1", 0], ["g1a", 1], ["g1b", 1]]);
});

test("flattenActive: button-set embedded cue included, cue_ref skipped", () => {
  const rows = flattenActive(show, { own1: {} });
  assert.deepEqual(rows.map(r => r.cue.id), ["own1"]);
  assert.equal(rows[0].depth, 0);
  assert.equal(rows[0].listId, null);
});

test("flattenActive: empty live -> empty", () => {
  assert.deepEqual(flattenActive(show, {}), []);
});

test("flattenActive: carries the vamping flag from the live entry", () => {
  const rows = flattenActive(show, { c1: { vamping: true }, g1b: {} });
  assert.equal(rows[0].vamping, true);
  assert.equal(rows[1].vamping, false);
});

test("listOfCue: list cue -> list id; button-set cue -> null", () => {
  assert.equal(listOfCue(show, "g1b"), "L");
  assert.equal(listOfCue(show, "own1"), null);
  assert.equal(listOfCue(show, "nope"), null);
});
