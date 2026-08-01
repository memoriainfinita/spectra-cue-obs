// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { pushModal, popModal, anyModalOpen, topModal, resetModals } from "./modal_stack.mjs";

test("empty by default", () => {
  resetModals();
  assert.equal(anyModalOpen(), false);
  assert.equal(topModal(), null);
});

test("push and pop track the top dialog", () => {
  resetModals();
  pushModal("confirm");
  assert.equal(anyModalOpen(), true);
  assert.equal(topModal(), "confirm");
  pushModal("renumber");
  assert.equal(topModal(), "renumber");
  popModal("renumber");
  assert.equal(topModal(), "confirm");
  popModal("confirm");
  assert.equal(anyModalOpen(), false);
});

test("pushing the same id twice does not stack it twice", () => {
  resetModals();
  pushModal("confirm");
  pushModal("confirm");
  popModal("confirm");
  assert.equal(anyModalOpen(), false);
});

test("popping an unknown id is a no-op", () => {
  resetModals();
  pushModal("confirm");
  popModal("nope");
  assert.equal(topModal(), "confirm");
});
