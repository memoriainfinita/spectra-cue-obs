// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { anchoredGroup, liveTimelineGroup, timelineContext, msToPx, pxToMs, clampOffset, clampDuration, snap } from "./timeline_geom.mjs";

const show = { lists: [{ id: "L", cues: [
  { id: "plain", group_mode: "none", children: [] },
  { id: "g", group_mode: "timeline", children: [
    { id: "a", group_mode: "none", children: [] },
    { id: "sub", group_mode: "timeline", children: [
      { id: "leaf", group_mode: "none", children: [] },
    ] },
  ] },
] }] };

test("anchoredGroup: child of a timeline group returns that group", () => {
  assert.equal(anchoredGroup(show, "a").id, "g");
});
test("anchoredGroup: the group itself returns itself", () => {
  assert.equal(anchoredGroup(show, "g").id, "g");
});
test("anchoredGroup: a leaf inside a nested timeline returns the nearest (subgroup)", () => {
  assert.equal(anchoredGroup(show, "leaf").id, "sub");
});
test("anchoredGroup: a plain top-level cue returns null", () => {
  assert.equal(anchoredGroup(show, "plain"), null);
});
test("anchoredGroup: no selection returns null", () => {
  assert.equal(anchoredGroup(show, ""), null);
});

test("liveTimelineGroup: first live timeline group in document order", () => {
  assert.equal(liveTimelineGroup(show, ["g"]).id, "g");
  assert.equal(liveTimelineGroup(show, ["sub"]).id, "sub");   // nested, only it is live
  assert.equal(liveTimelineGroup(show, ["g", "sub"]).id, "g"); // parent precedes child
  assert.equal(liveTimelineGroup(show, ["a"]), null);          // "a" is not a timeline group
  assert.equal(liveTimelineGroup(show, []), null);             // nothing live
});
test("timelineContext: selection wins, else live fallback", () => {
  assert.equal(timelineContext(show, "a", []).id, "g");         // selection anchor
  assert.equal(timelineContext(show, "plain", ["g"]).id, "g");  // no anchor -> live fallback
  assert.equal(timelineContext(show, "plain", []), null);       // neither
});

test("ms/px conversions round-trip", () => {
  assert.equal(msToPx(1000, 100), 100);
  assert.equal(pxToMs(100, 100), 1000);
});

test("clampOffset floors at zero", () => {
  assert.equal(clampOffset(-50), 0);
  assert.equal(clampOffset(250), 250);
});

test("clampDuration floors at min and caps at natural when present", () => {
  assert.equal(clampDuration(50, 4000), 100);      // below min
  assert.equal(clampDuration(2500, 4000), 2500);   // within range
  assert.equal(clampDuration(9000, 4000), 4000);   // capped at natural (media)
  assert.equal(clampDuration(9000, null), 9000);   // no cap (image)
});

test("snap picks the nearest edge within tolerance, else leaves the value", () => {
  assert.equal(snap(1990, [2000, 3000], 20, true), 2000);
  assert.equal(snap(1950, [2000, 3000], 20, true), 1950);
  assert.equal(snap(15, [2000], 20, true), 0);       // snaps to zero
  assert.equal(snap(1990, [2000], 20, false), 1990); // disabled
});
