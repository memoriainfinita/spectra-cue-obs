// SPDX-License-Identifier: GPL-3.0
import assert from "node:assert";
import test from "node:test";
import { parseHeaders, addHeader, removeHeader, setName, setValue } from "./http_headers.mjs";

test("parseHeaders coerces non-arrays to empty", () => {
  assert.deepEqual(parseHeaders(undefined), []);
  assert.deepEqual(parseHeaders([{ name: "A", value: "1" }]), [{ name: "A", value: "1" }]);
});

test("add/remove/setName/setValue are immutable", () => {
  let h = [];
  h = addHeader(h);
  assert.deepEqual(h, [{ name: "", value: "" }]);
  h = setName(h, 0, "Content-Type");
  h = setValue(h, 0, "application/json");
  assert.deepEqual(h, [{ name: "Content-Type", value: "application/json" }]);
  h = removeHeader(h, 0);
  assert.deepEqual(h, []);
});
