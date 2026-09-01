// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { MIXED, isMixed, commonValue, commonOf, commonParam,
         homogeneousType, commonProperties, editBody } from "./multi_edit.mjs";

const CUES = [
  { id: "c1", type: "audio", pre_wait_ms: 500, params: { file: "a.wav", volume: 0.5 } },
  { id: "c2", type: "audio", pre_wait_ms: 500, params: { file: "b.wav", volume: 0.5 } },
];

test("one value shared by all is the common value", () => {
  assert.equal(commonValue([3, 3, 3]), 3);
});

test("differing values read as mixed", () => {
  assert.equal(commonValue([3, 4]), MIXED);
  assert.ok(isMixed(commonValue([3, 4])));
});

test("no values at all is undefined and not mixed", () => {
  assert.equal(commonValue([]), undefined);
  assert.equal(isMixed(commonValue([])), false);
});

test("equal objects count as equal", () => {
  assert.deepEqual(commonValue([{ duration_ms: 200 }, { duration_ms: 200 }]), { duration_ms: 200 });
  assert.equal(commonValue([{ duration_ms: 200 }, { duration_ms: 300 }]), MIXED);
});

test("undefined on one side is a difference and not a coincidence", () => {
  // A cue with no fade and a cue with a fade must not read as agreeing.
  assert.equal(commonValue([undefined, { duration_ms: 200 }]), MIXED);
});

test("commonOf reads a top-level field across the set", () => {
  assert.equal(commonOf(CUES, (c) => c.pre_wait_ms), 500);
  assert.equal(commonOf(CUES, (c) => c.id), MIXED);
});

test("commonParam reads inside params and survives a cue with none", () => {
  assert.equal(commonParam(CUES, "volume"), 0.5);
  assert.equal(commonParam(CUES, "file"), MIXED);
  assert.equal(commonParam([{ id: "x" }], "volume"), undefined);
});

test("homogeneousType answers only when every cue agrees", () => {
  assert.equal(homogeneousType(CUES), "audio");
  assert.equal(homogeneousType([...CUES, { id: "c3", type: "video" }]), null);
  assert.equal(homogeneousType([]), null);
});

test("editBody carries only the sections it was given", () => {
  assert.deepEqual(editBody(["c1", "c2"], { patch: { pre_wait_ms: 0 } }),
                   { cue_ids: ["c1", "c2"], patch: { pre_wait_ms: 0 } });
});

test("editBody names the keys to delete", () => {
  assert.deepEqual(editBody(["c1"], { unset: ["duration_ms"] }),
                   { cue_ids: ["c1"], unset: ["duration_ms"] });
});

test("editBody passes a params merge through untouched", () => {
  assert.deepEqual(editBody(["c1"], { paramsPatch: { volume: 0.2 }, paramsUnset: ["rate"] }),
                   { cue_ids: ["c1"], params_patch: { volume: 0.2 }, params_unset: ["rate"] });
});

test("editBody with nothing to say still names the cues", () => {
  assert.deepEqual(editBody(["c1"], {}), { cue_ids: ["c1"] });
});

// Descriptors as the snapshot delivers them: { properties: [{ key, label, kind, extra }] }.
const DESCS = {
  audio: { properties: [
    { key: "file", label: "Audio file", kind: "file", extra: { filters: "*.wav" } },
    { key: "volume", label: "Volume", kind: "fader", extra: {} },
    { key: "rate", label: "Speed", kind: "number", extra: { min: 0.1, max: 2.0 } },
  ] },
  video: { properties: [
    { key: "file", label: "Video file", kind: "file", extra: { filters: "*.mp4" } },
    { key: "volume", label: "Volume", kind: "fader", extra: {} },
    { key: "rate", label: "Speed", kind: "number", extra: { min: 0.1, max: 2.0 } },
    { key: "x", label: "X (px)", kind: "number", extra: {} },
  ] },
  osc: { properties: [
    { key: "address", label: "Address", kind: "string", extra: {} },
  ] },
};

test("one type alone offers its whole descriptor", () => {
  assert.deepEqual(commonProperties(DESCS, ["audio"]).map((p) => p.key),
                   ["file", "volume", "rate"]);
});

test("two types offer the keys they agree on, in the first type's order", () => {
  assert.deepEqual(commonProperties(DESCS, ["audio", "video"]).map((p) => p.key),
                   ["volume", "rate"]);
});

test("the same key with different constraints is not a shared key", () => {
  // file carries per-type filters: offering one picker for both would let a
  // video land on an audio cue.
  assert.equal(commonProperties(DESCS, ["audio", "video"]).some((p) => p.key === "file"), false);
});

test("types with nothing in common offer nothing", () => {
  assert.deepEqual(commonProperties(DESCS, ["audio", "osc"]), []);
});

test("a type with no descriptor offers nothing", () => {
  // group, or a cue-type whose plugin is not loaded: unknown params, no edit.
  assert.deepEqual(commonProperties(DESCS, ["audio", "group"]), []);
  assert.deepEqual(commonProperties(DESCS, []), []);
});
