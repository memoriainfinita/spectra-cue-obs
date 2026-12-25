// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { isLocalHost } from "./is_local.mjs";

test("loopback hostnames are local", () => {
  assert.equal(isLocalHost("127.0.0.1"), true);
  assert.equal(isLocalHost("localhost"), true);
});

test("a LAN address is not local", () => {
  assert.equal(isLocalHost("192.168.1.20"), false);
});

// The host compares the peer address, not a name that merely looks like one.
test("a hostname that only contains a loopback name is not local", () => {
  assert.equal(isLocalHost("localhost.example.com"), false);
  assert.equal(isLocalHost("127.0.0.1.nip.io"), false);
});
