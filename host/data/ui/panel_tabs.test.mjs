// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { bottomTabIds, resolveBottomTab, sidebarTabIds, resolveSidebarTab } from "./panel_tabs.mjs";

test("bottom tabs: inspector always, the contextual ones only when available", () => {
  assert.deepEqual(bottomTabIds({}, []), ["inspector"]);
  assert.deepEqual(bottomTabIds({ timeline: true, waveform: true, warp: true }, []),
    ["inspector", "timeline", "waveform", "warp"]);
  assert.deepEqual(bottomTabIds({ waveform: true }, []), ["inspector", "waveform"]);
});

test("bottom tabs: plugin tabs come last and keep their given order", () => {
  assert.deepEqual(bottomTabIds({ timeline: true }, ["p:b", "q:a"]),
    ["inspector", "timeline", "p:b", "q:a"]);
});

test("sidebar tabs: the three fixed ones, then the plugins", () => {
  assert.deepEqual(sidebarTabIds([]), ["lists", "active", "log"]);
  assert.deepEqual(sidebarTabIds(["p:mon"]), ["lists", "active", "log", "p:mon"]);
});

test("a chosen tab is honoured when it is available", () => {
  assert.equal(resolveBottomTab("waveform", ["inspector", "waveform"]), "waveform");
  assert.equal(resolveBottomTab("p:x", ["inspector", "p:x"]), "p:x");
  assert.equal(resolveSidebarTab("log", ["lists", "active", "log"]), "log");
  assert.equal(resolveSidebarTab("p:x", ["lists", "active", "log", "p:x"]), "p:x");
});

test("a tab that is no longer there falls back to the fixed default", () => {
  // This is the deactivation case: the plugin whose tab was open is switched
  // off mid-show and the panel must land somewhere, not paint an empty body.
  assert.equal(resolveBottomTab("p:x", ["inspector"]), "inspector");
  assert.equal(resolveSidebarTab("p:x", ["lists", "active", "log"]), "lists");
  assert.equal(resolveBottomTab("timeline", ["inspector"]), "inspector");
});

test("garbage in, default out", () => {
  assert.equal(resolveBottomTab(undefined, ["inspector"]), "inspector");
  assert.equal(resolveBottomTab("inspector", null), "inspector");
  assert.equal(resolveSidebarTab(null, null), "lists");
  assert.deepEqual(bottomTabIds(null, null), ["inspector"]);
  assert.deepEqual(sidebarTabIds(null), ["lists", "active", "log"]);
});
