// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { formatMs, parseTime } from "./timefmt.mjs";

// --- formatMs ---
test("formatMs: null/undefined -> empty string", () => {
  assert.equal(formatMs(null), "");
  assert.equal(formatMs(undefined), "");
});
test("formatMs: under a minute uses seconds with ms precision", () => {
  assert.equal(formatMs(5000), "5s");
  assert.equal(formatMs(5250), "5.25s");
  assert.equal(formatMs(250), "0.25s");
  assert.equal(formatMs(5001), "5.001s");
  assert.equal(formatMs(0), "0s");
});
test("formatMs: a minute or more uses m:ss", () => {
  assert.equal(formatMs(60000), "1:00");
  assert.equal(formatMs(83500), "1:23.5");
  assert.equal(formatMs(83512), "1:23.512");
  assert.equal(formatMs(600000), "10:00");
});
test("formatMs: an hour or more uses h:mm:ss", () => {
  assert.equal(formatMs(3600000), "1:00:00");
  assert.equal(formatMs(3723456), "1:02:03.456");
});

// --- parseTime ---
test("parseTime: plain digits are milliseconds", () => {
  assert.equal(parseTime("5000"), 5000);
  assert.equal(parseTime("0"), 0);
  assert.equal(parseTime("1500.5"), 1501);
});
test("parseTime: s suffix means seconds", () => {
  assert.equal(parseTime("5s"), 5000);
  assert.equal(parseTime("5.25s"), 5250);
  assert.equal(parseTime("0.25s"), 250);
});
test("parseTime: colon means m:ss", () => {
  assert.equal(parseTime("1:23.5"), 83500);
  assert.equal(parseTime("1:00"), 60000);
  assert.equal(parseTime("0:05"), 5000);
});
test("parseTime: two colons mean h:mm:ss", () => {
  assert.equal(parseTime("1:02:03.456"), 3723456);
});
test("parseTime: whitespace tolerated", () => {
  assert.equal(parseTime(" 5s "), 5000);
});
test("parseTime: empty or garbage -> null", () => {
  assert.equal(parseTime(""), null);
  assert.equal(parseTime("   "), null);
  assert.equal(parseTime("abc"), null);
  assert.equal(parseTime("1:2:3:4"), null);
  assert.equal(parseTime("1:xx"), null);
});
test("round-trip: formatMs output parses back to the same ms", () => {
  for (const ms of [0, 250, 5000, 5250, 5001, 60000, 83500, 83512, 3723456]) {
    assert.equal(parseTime(formatMs(ms)), ms, `round-trip ${ms}`);
  }
});
