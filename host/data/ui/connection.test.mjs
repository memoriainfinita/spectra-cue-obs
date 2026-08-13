// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { classifyDisconnect, STALE_TOKEN, RECONNECTING } from "./connection.mjs";

test("a 403 is the token, not the network", async () => {
  assert.equal(await classifyDisconnect(async () => ({ status: 403, ok: false })), STALE_TOKEN);
});

test("an answer that is not 403 leaves it as a reconnect", async () => {
  assert.equal(await classifyDisconnect(async () => ({ status: 200, ok: true })), RECONNECTING);
  assert.equal(await classifyDisconnect(async () => ({ status: 404, ok: false })), RECONNECTING);
  assert.equal(await classifyDisconnect(async () => ({ status: 500, ok: false })), RECONNECTING);
});

test("no answer at all is a reconnect: the bridge is down, the token unknown", async () => {
  assert.equal(await classifyDisconnect(async () => { throw new TypeError("Failed to fetch"); }),
               RECONNECTING);
});

test("a check that returns nothing does not throw", async () => {
  assert.equal(await classifyDisconnect(async () => undefined), RECONNECTING);
});
