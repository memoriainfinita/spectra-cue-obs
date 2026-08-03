// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { createRegistry, qualify } from "./plugin_registry.mjs";

test("a contribution key is namespaced by its plugin", () => {
  assert.equal(qualify("artnet-out", "send"), "artnet-out:send");
});

test("two plugins may use the same local id", () => {
  const r = createRegistry();
  const a = r.add("one", "command", "clear", { label: "A" });
  const b = r.add("two", "command", "clear", { label: "B" });
  assert.equal(a, "one:clear");
  assert.equal(b, "two:clear");
  assert.equal(r.byKind("command").length, 2);
});

test("the same plugin cannot register one id twice", () => {
  const r = createRegistry();
  r.add("one", "command", "clear", {});
  assert.throws(() => r.add("one", "command", "clear", {}), /one:clear/);
});

test("the same local id in two kinds is still a collision", () => {
  // The key is the address of the contribution; two things answering to it
  // would make removal and lookup ambiguous.
  const r = createRegistry();
  r.add("one", "command", "x", {});
  assert.throws(() => r.add("one", "view", "x", {}), /one:x/);
});

test("byKind filters and keeps insertion order", () => {
  const r = createRegistry();
  r.add("one", "view", "b", { label: "B" });
  r.add("one", "command", "c", { label: "C" });
  r.add("one", "view", "a", { label: "A" });
  assert.deepEqual(r.byKind("view").map((c) => c.localId), ["b", "a"]);
  assert.deepEqual(r.byKind("command").map((c) => c.localId), ["c"]);
  assert.deepEqual(r.byKind("nothing"), []);
});

test("an entry carries its plugin, its local id and its value", () => {
  const r = createRegistry();
  r.add("one", "command", "clear", { label: "Clear", run: 1 });
  const [c] = r.byKind("command");
  assert.equal(c.key, "one:clear");
  assert.equal(c.pluginId, "one");
  assert.equal(c.localId, "clear");
  assert.equal(c.value.label, "Clear");
});

test("removePlugin takes out its own contributions and nobody else's", () => {
  const r = createRegistry();
  r.add("one", "command", "a", {});
  r.add("two", "command", "b", {});
  r.removePlugin("one");
  assert.equal(r.has("one:a"), false);
  assert.equal(r.has("two:b"), true);
  assert.equal(r.byKind("command").length, 1);
});

test("removing an unknown plugin is a no-op, not a throw", () => {
  const r = createRegistry();
  r.removePlugin("ghost");
  assert.deepEqual(r.snapshot(), []);
});

test("deactivating leaves the ledger identical to before activating", () => {
  // The property the whole auto-revert model rests on: what a plugin registered
  // is gone, and what everyone else registered is untouched, structurally.
  const r = createRegistry();
  r.add("other", "view", "keep", {});
  const before = r.snapshot();

  r.add("one", "command", "a", {});
  r.add("one", "view", "b", {});
  r.add("one", "event", "evt#1", {});
  assert.notDeepEqual(r.snapshot(), before);

  r.removePlugin("one");
  assert.deepEqual(r.snapshot(), before);
});

test("a plugin can register again after being removed", () => {
  // Reload is deactivate + activate: the second add must not collide with the
  // key the first one left behind.
  const r = createRegistry();
  r.add("one", "command", "a", {});
  r.removePlugin("one");
  assert.equal(r.add("one", "command", "a", {}), "one:a");
});
