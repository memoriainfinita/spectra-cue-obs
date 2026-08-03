// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { LOG_MAX, logEntry, pushLog, clockLabel } from "./log_buffer.mjs";

test("logEntry: drops the two high-rate events", () => {
  assert.equal(logEntry({ type: "cue_progress", cue_id: "c1" }, 0), null);
  assert.equal(logEntry({ type: "bus_level", bus_id: "B" }, 0), null);
});

test("logEntry: keeps the rest, stamping the time it was given", () => {
  const e = logEntry({ type: "cue_started", cue_id: "c1" }, 1234);
  assert.deepEqual(e, { at: 1234, type: "cue_started", severity: "info",
                        cueId: "c1", message: "" });
});

test("a plugin error is logged with error severity", () => {
  const e = logEntry({ type: "plugin_error", message: "shot-log: activate failed" }, 1000);
  assert.equal(e.severity, "error");
  assert.equal(e.type, "plugin_error");
  assert.equal(e.message, "shot-log: activate failed");
  assert.equal(e.cueId, "");
});

test("logEntry: cue_error and cue_broken are errors", () => {
  assert.equal(logEntry({ type: "cue_error", message: "refused" }, 0).severity, "error");
  assert.equal(logEntry({ type: "cue_broken", cue_id: "c1" }, 0).severity, "error");
  assert.equal(logEntry({ type: "cue_stopped", cue_id: "c1" }, 0).severity, "info");
});

test("logEntry: carries the message and tolerates missing fields", () => {
  const e = logEntry({ type: "cue_error", message: "connection refused" }, 5);
  assert.equal(e.message, "connection refused");
  assert.equal(e.cueId, "");
});

test("logEntry: garbage in, null out", () => {
  assert.equal(logEntry(null, 0), null);
  assert.equal(logEntry({}, 0), null);
});

test("pushLog: appends without mutating the input", () => {
  const a = [];
  const b = pushLog(a, { at: 1, type: "panic", severity: "info", cueId: "", message: "" });
  assert.equal(a.length, 0);
  assert.equal(b.length, 1);
});

test("pushLog: a null entry leaves the buffer untouched, same reference", () => {
  const a = [{ at: 1 }];
  assert.equal(pushLog(a, null), a);
});

test("pushLog: drops the oldest past LOG_MAX", () => {
  let buf = [];
  for (let i = 0; i < LOG_MAX + 5; i++)
    buf = pushLog(buf, { at: i, type: "panic", severity: "info", cueId: "", message: "" });
  assert.equal(buf.length, LOG_MAX);
  assert.equal(buf[0].at, 5);
  assert.equal(buf[buf.length - 1].at, LOG_MAX + 4);
});

test("clockLabel: wall clock, zero-padded", () => {
  // Built from local components, so the expectation holds in any time zone.
  const at = new Date(2026, 7, 2, 14, 5, 9).getTime();
  assert.equal(clockLabel(at), "14:05:09");
});
