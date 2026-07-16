// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { LAYOUT_DEFAULTS, clampInspectorWidth, clampBottomHeight, clampButtonsWidth, parseLayout, serializeLayout, resolveBottomTab } from "./layout.mjs";

test("clampInspectorWidth: absolute clamp 220..600", () => {
  assert.equal(clampInspectorWidth(100), 220);
  assert.equal(clampInspectorWidth(999), 600);
  assert.equal(clampInspectorWidth(400), 400);
});
test("clampInspectorWidth: window clamp keeps 320px for the cuelist", () => {
  // window 700 → inspector max = 700 - 320 = 380
  assert.equal(clampInspectorWidth(600, 700), 380);
  // narrow window can't go below the absolute min 220
  assert.equal(clampInspectorWidth(600, 400), 220);
});
test("clampBottomHeight: clamp 120..500", () => {
  assert.equal(clampBottomHeight(10), 120);
  assert.equal(clampBottomHeight(9999), 500);
  assert.equal(clampBottomHeight(300), 300);
});
test("parseLayout: null/garbage returns defaults", () => {
  assert.deepEqual(parseLayout(null), LAYOUT_DEFAULTS);
  assert.deepEqual(parseLayout("not json"), LAYOUT_DEFAULTS);
});
test("parseLayout: partial object fills + clamps", () => {
  const l = parseLayout(JSON.stringify({ inspectorWidth: 999, bottomHidden: true }));
  assert.equal(l.inspectorWidth, 600);
  assert.equal(l.bottomHeight, LAYOUT_DEFAULTS.bottomHeight);
  assert.equal(l.inspectorHidden, false);
  assert.equal(l.bottomHidden, true);
});
test("serializeLayout round-trips through parseLayout", () => {
  const l = { inspectorWidth: 400, bottomHeight: 300, inspectorHidden: true, bottomHidden: false,
              buttonsWidth: 360, buttonsHidden: false };
  assert.deepEqual(parseLayout(serializeLayout(l)), l);
});

test("layout carries Action Buttons width and hidden with defaults", () => {
  const d = parseLayout(null);
  assert.equal(d.buttonsWidth, 360);
  assert.equal(d.buttonsHidden, false);
  assert.equal(clampButtonsWidth(50), 240);   // min clamp
  assert.equal(clampButtonsWidth(2000), 900); // max clamp
});
test("resolveBottomTab: honra la pestaña elegida", () => {
  assert.equal(resolveBottomTab("inspector", true), "inspector");
  assert.equal(resolveBottomTab("buses", true), "buses");
  assert.equal(resolveBottomTab("timeline", true), "timeline");
});
test("resolveBottomTab: timeline sin contexto cae a inspector, no a buses", () => {
  assert.equal(resolveBottomTab("timeline", false), "inspector");
});
test("resolveBottomTab: valor desconocido cae a inspector", () => {
  assert.equal(resolveBottomTab("", true), "inspector");
  assert.equal(resolveBottomTab(undefined, false), "inspector");
});
