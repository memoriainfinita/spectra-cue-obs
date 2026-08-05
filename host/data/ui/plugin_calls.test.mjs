// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { callBody, createRefMinter, createEventRouter, existingRef } from "./plugin_calls.mjs";

test("callBody: the envelope carries the owner triple and nothing else", () => {
  const b = callBody({ client: "cli1", plugin: "probe-plugin", capability: "midi",
                       method: "send", ref: "", args: { port: "A" } });
  assert.deepEqual(b, { client: "cli1", plugin: "probe-plugin", capability: "midi",
                        method: "send", ref: "", args: { port: "A" } });
});

test("callBody: a missing args becomes an empty object, never undefined", () => {
  const b = callBody({ client: "c", plugin: "p", capability: "obs", method: "enumerate" });
  assert.deepEqual(b.args, {});
  assert.equal(b.ref, "");
});

test("refs are unique per plugin and readable in a log line", () => {
  const mint = createRefMinter("probe-plugin");
  assert.equal(mint(), "probe-plugin#1");
  assert.equal(mint(), "probe-plugin#2");
  assert.notEqual(createRefMinter("other")(), mint());
});

test("router: an event reaches only its ref's handler", () => {
  const router = createEventRouter(() => {});
  const seen = [];
  router.on("a#1", (p) => seen.push(["a", p]));
  router.on("a#2", (p) => seen.push(["b", p]));

  assert.equal(router.route({ type: "plugin_event", ref: "a#1", payload: { v: 1 } }), true);
  assert.deepEqual(seen, [["a", { v: 1 }]]);
});

test("router: an event for an unknown ref is reported unconsumed, not thrown", () => {
  const router = createEventRouter(() => {});
  assert.equal(router.route({ type: "plugin_event", ref: "ghost#9", payload: {} }), false);
  assert.equal(router.route(undefined), false);
});

test("router: off stops delivery, and a handler that throws does not stop the next one", () => {
  const router = createEventRouter(() => {});
  const seen = [];
  router.on("a#1", () => { throw new Error("plugin bug"); });
  router.on("a#2", () => seen.push("second"));
  router.route({ type: "plugin_event", ref: "a#1", payload: {} });   // must not escape
  router.route({ type: "plugin_event", ref: "a#2", payload: {} });
  assert.deepEqual(seen, ["second"]);

  router.off("a#2");
  assert.equal(router.route({ type: "plugin_event", ref: "a#2", payload: {} }), false);
});

test("router: a handler that throws is reported, not swallowed", () => {
  const errors = [];
  const router = createEventRouter((ref, e) => errors.push([ref, e.message]));
  router.on("a#1", () => { throw new Error("plugin bug"); });
  router.route({ type: "plugin_event", ref: "a#1", payload: {} });
  assert.deepEqual(errors, [["a#1", "plugin bug"]]);
});

test("router: refs() lists what is open, for the ledger to revert", () => {
  const router = createEventRouter(() => {});
  router.on("a#1", () => {});
  router.on("a#2", () => {});
  router.off("a#1");
  assert.deepEqual(router.refs(), ["a#2"]);
});

test("existingRef: a call that addresses a resource puts its ref in the envelope", () => {
  assert.equal(existingRef({ ref: "probe-plugin#1" }), "probe-plugin#1");
  assert.equal(existingRef({}), "");
  assert.equal(existingRef(undefined), "");
  assert.equal(existingRef({ ref: 7 }), "");
});
