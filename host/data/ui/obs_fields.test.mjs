// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { obsOptions, stalePresent, obsTargetLabel } from "./obs_fields.mjs";

const env = {
  scenes: ["Main", "Cam"],
  scene_sources: { Main: ["Cam1", "Logo"], Cam: ["Cam1"] },
  audio_sources: ["Mic"],
  source_filters: { Cam1: ["Blur", "Color"] },
  hotkeys: [{ name: "OBSBasic.StartRecording", description: "Start Recording" }],
};

test("obs_scene lists every scene", () => {
  assert.equal(obsOptions(env, { kind: "obs_scene" }, { params: {} }).length, 2);
});

test("obs_source depends on the chosen scene for visibility actions", () => {
  const srcMain = obsOptions(env, { kind: "obs_source", extra: { depends_on: "scene" } },
                             { params: { action: "show_source", scene: "Main" } });
  assert.equal(srcMain.map((o) => o.value).join(), "Cam1,Logo");
});

test("mute/unmute ignore the scene and list audio sources", () => {
  const audio = obsOptions(env, { kind: "obs_source", extra: { depends_on: "scene" } },
                           { params: { action: "mute" } });
  assert.equal(audio.map((o) => o.value).join(), "Mic");
});

test("obs_filter depends on the chosen source", () => {
  const filt = obsOptions(env, { kind: "obs_filter", extra: { depends_on: "source" } },
                          { params: { source: "Cam1" } });
  assert.equal(filt.map((o) => o.value).join(), "Blur,Color");
});

test("obs_hotkey uses description as label, name as value", () => {
  const hk = obsOptions(env, { kind: "obs_hotkey" }, { params: {} });
  assert.equal(hk[0].value, "OBSBasic.StartRecording");
  assert.equal(hk[0].label, "Start Recording");
});

test("stalePresent flags a stored value absent from the options", () => {
  assert.equal(stalePresent(env, { kind: "obs_scene" }, { params: { scene: "Gone" } }), true);
  assert.equal(stalePresent(env, { kind: "obs_scene" }, { params: { scene: "Main" } }), false);
});

test("obsTargetLabel renders the compound target per action", () => {
  assert.equal(obsTargetLabel({ params: { action: "set_scene", scene: "Main" } }), "Main");
  assert.equal(obsTargetLabel({ params: { action: "show_source", scene: "Main", source: "Cam1" } }), "Cam1 @ Main");
  assert.equal(obsTargetLabel({ params: { action: "hide_source", source: "Cam1" } }), "Cam1 @ (current)");
  assert.equal(obsTargetLabel({ params: { action: "mute", source: "Mic" } }), "Mic");
  assert.equal(obsTargetLabel({ params: { action: "enable_filter", source: "Cam1", filter: "Blur" } }), "Blur on Cam1");
  assert.equal(obsTargetLabel({ params: { action: "rec_start" } }), "");
});
