// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { iconForCue, ICONS } from "./cue_icons.mjs";

const D = { audio: {}, video: {}, image: {}, control: {} }; // descriptors, no icon field

test("base types map to their own key", () => {
  assert.equal(iconForCue({ type: "audio", group_mode: "none" }, D), "audio");
  assert.equal(iconForCue({ type: "video", group_mode: "none" }, D), "video");
  assert.equal(iconForCue({ type: "image", group_mode: "none" }, D), "image");
  assert.equal(iconForCue({ type: "control", group_mode: "none" }, D), "control");
});

test("any cue with a group mode maps to group, regardless of type", () => {
  assert.equal(iconForCue({ type: "group", group_mode: "timeline" }, D), "group");
  assert.equal(iconForCue({ type: "audio", group_mode: "playlist" }, D), "group");
});

test("descriptor icon override wins over type and group", () => {
  const d = { audio: { icon: "waveform2" } };
  assert.equal(iconForCue({ type: "audio", group_mode: "none" }, d), "waveform2");
});

test("unknown type falls back to 'unknown'", () => {
  assert.equal(iconForCue({ type: "frobnicate", group_mode: "none" }, D), "unknown");
  assert.equal(iconForCue({ type: "audio", group_mode: "none" }, {}), "audio"); // no descriptors ok
});

test("ICONS has an SVG for every key the mapper can return", () => {
  for (const k of ["audio", "video", "image", "control", "group", "unknown"]) {
    assert.ok(ICONS[k] && ICONS[k].includes("<svg"), `missing ICON ${k}`);
    assert.ok(ICONS[k].includes('stroke="currentColor"'), `ICON ${k} not currentColor`);
  }
});

test("obs cue maps to a per-action icon, falling back to the base", () => {
  assert.equal(iconForCue({ type: "obs", params: { action: "set_scene" } }), "obs_scene");
  assert.equal(iconForCue({ type: "obs", params: { action: "show_source" } }), "obs_show");
  assert.equal(iconForCue({ type: "obs", params: { action: "hide_source" } }), "obs_hide");
  assert.equal(iconForCue({ type: "obs", params: { action: "rec_start" } }), "obs");
  assert.ok(typeof ICONS.obs === "string" && ICONS.obs.startsWith("<svg"));
});
