// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { failureMessage, postNoticed, setNoticer } from "./cmd_notice.mjs";

const S = { cmd_failed: "Could not {action}: {reason}", cmd_failed_unknown: "no reason given" };

test("an accepted command says nothing", () => {
  assert.equal(failureMessage({ ok: true }, "add the bus", S), null);
});

test("a rejected command names the action and the reason", () => {
  assert.equal(failureMessage({ ok: false, error: "duplicate name" }, "add the bus", S),
               "Could not add the bus: duplicate name");
});

// postCmd returns {ok:false, error:"TypeError: ..."} when the fetch itself dies,
// but a host that answers ok:false with no error field is also possible.
test("a rejection with no reason still says something", () => {
  assert.equal(failureMessage({ ok: false }, "add the bus", S),
               "Could not add the bus: no reason given");
});

test("a cancelled command is an answer, not a failure", () => {
  assert.equal(failureMessage({ ok: false, error: "cancelled" }, "pick a file", S), null);
});

test("postNoticed passes the response through and notices the failure", async () => {
  const seen = [];
  setNoticer((message, severity) => seen.push({ message, severity }));
  const post = async (cmd, args) => ({ ok: false, error: "not_found", echo: [cmd, args] });
  const res = await postNoticed(post, "remove_bus", { bus_id: "b1" }, "remove the bus", S);
  assert.deepEqual(res.echo, ["remove_bus", { bus_id: "b1" }]);
  assert.deepEqual(seen, [{ message: "Could not remove the bus: not_found", severity: "error" }]);
  setNoticer(null);
});

test("postNoticed stays quiet when the command is accepted", async () => {
  const seen = [];
  setNoticer((m) => seen.push(m));
  await postNoticed(async () => ({ ok: true }), "add_bus", {}, "add the bus", S);
  assert.deepEqual(seen, []);
  setNoticer(null);
});
