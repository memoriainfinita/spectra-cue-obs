// SPDX-License-Identifier: GPL-3.0
// What the Log tab remembers. Pure: no Preact, no DOM, no clock of its own --
// the caller stamps the time, so the tests are deterministic.

export const LOG_MAX = 200;

// The two events that arrive dozens of times a second. Without this filter one
// playing cue eats the whole buffer in seconds.
const SKIP = new Set(["cue_progress", "bus_level"]);
// plugin_error is synthesised by the panel's plugin host, not sent by the
// engine: a plugin that throws is a failure that has to be visible in the panel.
const ERRORS = new Set(["cue_error", "cue_broken", "plugin_error"]);

// null = not logged.
export function logEntry(ev, at) {
  if (!ev || !ev.type || SKIP.has(ev.type)) return null;
  return {
    at,
    type: ev.type,
    severity: ERRORS.has(ev.type) ? "error" : "info",
    cueId: ev.cue_id || "",
    message: ev.message || "",
  };
}

export function pushLog(buf, entry) {
  if (!entry) return buf;
  const out = buf.length >= LOG_MAX ? buf.slice(buf.length - LOG_MAX + 1) : buf.slice();
  out.push(entry);
  return out;
}

const pad = (n) => String(n).padStart(2, "0");

export function clockLabel(at) {
  const d = new Date(at);
  return `${pad(d.getHours())}:${pad(d.getMinutes())}:${pad(d.getSeconds())}`;
}
