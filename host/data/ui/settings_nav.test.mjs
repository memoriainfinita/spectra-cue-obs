// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { SETTINGS_SECTIONS, settingsBlocks, resolveSettingsSection } from "./settings_nav.mjs";

test("every section declares a block and a string key", () => {
  for (const s of SETTINGS_SECTIONS) {
    assert.ok(s.id, "section without id");
    assert.ok(["show", "application"].includes(s.block), `bad block: ${s.block}`);
    assert.ok(s.stringKey, `section ${s.id} without stringKey`);
  }
});

test("the six show sections are the ones leaving the bottom panel", () => {
  const show = SETTINGS_SECTIONS.filter((s) => s.block === "show").map((s) => s.id);
  assert.deepEqual(show, ["buses", "osc", "http", "midi", "feedback", "control"]);
});

test("network is the application section", () => {
  const app = SETTINGS_SECTIONS.filter((s) => s.block === "application").map((s) => s.id);
  assert.deepEqual(app, ["network"]);
});

test("blocks keep show first and preserve section order", () => {
  const blocks = settingsBlocks();
  assert.deepEqual(blocks.map((b) => b.block), ["show", "application"]);
  assert.deepEqual(blocks[0].sections.map((s) => s.id),
    ["buses", "osc", "http", "midi", "feedback", "control"]);
});

test("an unknown or missing section falls back to the first one", () => {
  assert.equal(resolveSettingsSection("buses"), "buses");
  assert.equal(resolveSettingsSection("network"), "network");
  assert.equal(resolveSettingsSection("nope"), "buses");
  assert.equal(resolveSettingsSection(undefined), "buses");
  assert.equal(resolveSettingsSection(null), "buses");
});
