// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { dropdownKey } from "./dropdown_keys.mjs";

test("a closed list opens on the keys that mean open", () => {
  for (const key of ["Enter", " ", "ArrowDown", "ArrowUp"]) {
    const r = dropdownKey({ key, open: false, index: 2, count: 4 });
    assert.equal(r.action, "open", key);
    assert.equal(r.index, 2, key);        // opens on the current value
    assert.equal(r.preventDefault, true, key);
  }
});

test("a closed list ignores everything else", () => {
  const r = dropdownKey({ key: "a", open: false, index: 0, count: 4 });
  assert.equal(r.action, "none");
  assert.equal(r.preventDefault, false);
});

test("arrows walk the open list and stop at the ends", () => {
  assert.deepEqual(dropdownKey({ key: "ArrowDown", open: true, index: 0, count: 3 }),
    { action: "move", index: 1, preventDefault: true });
  assert.deepEqual(dropdownKey({ key: "ArrowDown", open: true, index: 2, count: 3 }),
    { action: "move", index: 2, preventDefault: true });
  assert.deepEqual(dropdownKey({ key: "ArrowUp", open: true, index: 2, count: 3 }),
    { action: "move", index: 1, preventDefault: true });
  assert.deepEqual(dropdownKey({ key: "ArrowUp", open: true, index: 0, count: 3 }),
    { action: "move", index: 0, preventDefault: true });
});

test("no current option: the first arrow lands on the first option", () => {
  assert.equal(dropdownKey({ key: "ArrowDown", open: true, index: -1, count: 3 }).index, 0);
  assert.equal(dropdownKey({ key: "ArrowUp", open: true, index: -1, count: 3 }).index, 0);
});

test("Home and End jump to the ends", () => {
  assert.equal(dropdownKey({ key: "Home", open: true, index: 2, count: 4 }).index, 0);
  assert.equal(dropdownKey({ key: "End", open: true, index: 0, count: 4 }).index, 3);
});

test("Enter and Space commit the active option", () => {
  for (const key of ["Enter", " "]) {
    const r = dropdownKey({ key, open: true, index: 1, count: 3 });
    assert.equal(r.action, "commit", key);
    assert.equal(r.index, 1, key);
    assert.equal(r.preventDefault, true, key);
  }
});

test("Escape closes and consumes the key", () => {
  assert.deepEqual(dropdownKey({ key: "Escape", open: true, index: 1, count: 3 }),
    { action: "close", index: 1, preventDefault: true });
});

test("Tab closes but lets focus move on", () => {
  const r = dropdownKey({ key: "Tab", open: true, index: 1, count: 3 });
  assert.equal(r.action, "close");
  assert.equal(r.preventDefault, false);
});

test("an empty list only answers to the keys that close it", () => {
  assert.equal(dropdownKey({ key: "ArrowDown", open: true, index: -1, count: 0 }).action, "none");
  assert.equal(dropdownKey({ key: "Enter", open: true, index: -1, count: 0 }).action, "none");
  assert.equal(dropdownKey({ key: "Escape", open: true, index: -1, count: 0 }).action, "close");
  assert.equal(dropdownKey({ key: "Tab", open: true, index: -1, count: 0 }).action, "close");
});
