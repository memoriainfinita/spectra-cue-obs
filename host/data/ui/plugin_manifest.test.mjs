// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { pluginEntryProblem, activatablePlugins, entrypointUrl, pluginsToSync } from "./plugin_manifest.mjs";

const entry = (over = {}) => ({
  id: "artnet-out", name: "Art-Net output", version: "1.0.0",
  author: "", description: "", entrypoint: "main.mjs",
  loadable: true, error: "", enabled: true, ...over,
});

test("a well-formed entry has no problem", () => {
  assert.equal(pluginEntryProblem(entry()), "");
});

test("an entry that is not an object is refused", () => {
  assert.notEqual(pluginEntryProblem(null), "");
  assert.notEqual(pluginEntryProblem("artnet-out"), "");
});

test("the fields the panel builds a URL from must be non-empty strings", () => {
  for (const key of ["id", "entrypoint"]) {
    assert.notEqual(pluginEntryProblem(entry({ [key]: "" })), "", key);
    assert.notEqual(pluginEntryProblem(entry({ [key]: undefined })), "", key);
    assert.notEqual(pluginEntryProblem(entry({ [key]: 7 })), "", key);
  }
});

test("the problem names the offending field", () => {
  assert.match(pluginEntryProblem(entry({ entrypoint: "" })), /entrypoint/);
});

test("only loadable, enabled and well-formed entries are activatable", () => {
  const list = [
    entry({ id: "yes" }),
    entry({ id: "off", enabled: false }),
    entry({ id: "broken", loadable: false, error: "manifest.json is not valid JSON" }),
    entry({ id: "malformed", entrypoint: "" }),
  ];
  assert.deepEqual(activatablePlugins(list).map((p) => p.id), ["yes"]);
});

test("activatablePlugins tolerates a missing or non-array payload", () => {
  // A bridge that answers 200 with something unexpected must not take the
  // panel down at boot.
  assert.deepEqual(activatablePlugins(undefined), []);
  assert.deepEqual(activatablePlugins({}), []);
});

test("activatable order is by id, so activation order is deterministic", () => {
  const list = [entry({ id: "zeta" }), entry({ id: "alpha" })];
  assert.deepEqual(activatablePlugins(list).map((p) => p.id), ["alpha", "zeta"]);
});

test("the entrypoint url is rooted at the plugin folder and cache-busted", () => {
  assert.equal(entrypointUrl(entry(), 0), "/plugins/artnet-out/main.mjs?v=1.0.0-0");
  assert.equal(entrypointUrl(entry(), 3), "/plugins/artnet-out/main.mjs?v=1.0.0-3");
});

test("a subfolder entrypoint keeps its path", () => {
  assert.equal(entrypointUrl(entry({ entrypoint: "src/main.mjs" }), 0),
    "/plugins/artnet-out/src/main.mjs?v=1.0.0-0");
});

test("the version is escaped, so it cannot inject query parameters", () => {
  assert.equal(entrypointUrl(entry({ version: "1&x=2" }), 0),
    "/plugins/artnet-out/main.mjs?v=1%26x%3D2-0");
});

test("a missing version still yields a usable url", () => {
  assert.equal(entrypointUrl(entry({ version: undefined }), 2),
    "/plugins/artnet-out/main.mjs?v=0-2");
});

test("pluginsToSync: activates the enabled ones that are not running", () => {
  const entries = [entry({ id: "a" }), entry({ id: "b", enabled: false })];
  assert.deepEqual(pluginsToSync(entries, [], false), { activate: ["a"], deactivate: [] });
});

test("pluginsToSync: deactivates what is running and no longer enabled", () => {
  assert.deepEqual(pluginsToSync([entry({ id: "a", enabled: false })], ["a"], false),
    { activate: [], deactivate: ["a"] });
});

test("pluginsToSync: deactivates what is running and is no longer installed", () => {
  // The folder was deleted between scans; without this the panel would keep
  // running code that is not there any more and claim it is enabled.
  assert.deepEqual(pluginsToSync([], ["ghost"], false), { activate: [], deactivate: ["ghost"] });
});

test("pluginsToSync: nothing to do when both sides already agree", () => {
  assert.deepEqual(pluginsToSync([entry({ id: "a" })], ["a"], false),
    { activate: [], deactivate: [] });
});

test("pluginsToSync: safe mode activates nothing and stops what is running", () => {
  const entries = [entry({ id: "a" })];
  assert.deepEqual(pluginsToSync(entries, ["a"], true), { activate: [], deactivate: ["a"] });
  assert.deepEqual(pluginsToSync(entries, [], true), { activate: [], deactivate: [] });
});

test("pluginsToSync: a broken plugin is never activated even if enabled", () => {
  assert.deepEqual(pluginsToSync([entry({ id: "a", loadable: false, error: "bad" })], [], false),
    { activate: [], deactivate: [] });
});
