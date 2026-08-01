// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { classifyKey } from "./key_gate.mjs";

test("typing targets keep their keys", () => {
  assert.equal(classifyKey({ key: " ", tag: "INPUT", modalOpen: false }), "ignore");
  assert.equal(classifyKey({ key: "Escape", tag: "textarea", modalOpen: false }), "ignore");
  assert.equal(classifyKey({ key: "z", tag: "SELECT", modalOpen: false }), "ignore");
});

test("an open dialog owns the keyboard", () => {
  assert.equal(classifyKey({ key: " ", tag: "BUTTON", modalOpen: true }), "ignore");
  assert.equal(classifyKey({ key: "Escape", tag: "BODY", modalOpen: true }), "ignore");
});

test("space and enter activate the focused control", () => {
  assert.equal(classifyKey({ key: " ", tag: "BUTTON", modalOpen: false }), "activate");
  assert.equal(classifyKey({ key: "Enter", tag: "button", modalOpen: false }), "activate");
  assert.equal(classifyKey({ key: " ", tag: "SUMMARY", modalOpen: false }), "activate");
});

test("global shortcuts run otherwise", () => {
  assert.equal(classifyKey({ key: " ", tag: "BODY", modalOpen: false }), "global");
  assert.equal(classifyKey({ key: "Escape", tag: "BUTTON", modalOpen: false }), "global");
  assert.equal(classifyKey({ key: "ArrowDown", tag: "BODY", modalOpen: false }), "global");
});

test("a missing tag is treated as non-typing", () => {
  assert.equal(classifyKey({ key: " ", tag: undefined, modalOpen: false }), "global");
});
