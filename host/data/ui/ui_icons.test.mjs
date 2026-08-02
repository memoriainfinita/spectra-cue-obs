// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { icon, UI_ICON_KEYS } from "./ui_icons.mjs";
import { rowMarkers } from "./cue_status.mjs";

test("every icon renders monochrome inline svg", () => {
  for (const k of UI_ICON_KEYS) {
    const s = icon(k);
    assert.match(s, /^<svg /, k);
    assert.match(s, /viewBox="0 0 24 24"/, k);
    assert.match(s, /currentColor/, k);
    assert.match(s, /aria-hidden="true"/, k);
  }
});

test("the size argument reaches the markup", () => {
  assert.match(icon("play", 12), /width="12" height="12"/);
  assert.match(icon("play"), /width="14" height="14"/);   // default
});

test("an unknown key renders nothing rather than throwing", () => {
  assert.equal(icon("no_such_icon"), "");
  assert.equal(icon(undefined), "");
});

test("every status marker has an icon", () => {
  // A marker with no icon would render an empty cell: the row would claim
  // nothing is happening while a cue is live.
  const markers = rowMarkers({
    playhead: true, live: { paused: false }, broken: true, armed: false,
  }).concat(rowMarkers({ live: { paused: true } }));
  for (const m of markers) assert.notEqual(icon(m), "", m);
});

test("the action keys the components call all exist", () => {
  for (const k of ["play", "pause", "stop", "devamp", "remove",
                   "collapsed", "expanded", "caret"])
    assert.notEqual(icon(k), "", k);
});
