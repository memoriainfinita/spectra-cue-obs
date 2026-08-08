// SPDX-License-Identifier: GPL-3.0
// The pure half of the reference plugin: what to keep and in what order.
//
// It is separate from main.mjs on purpose, and the reason is worth copying into
// your own plugin: main.mjs receives ctx and imports the panel's Preact by
// absolute URL, so Node cannot load it and none of its logic can be unit
// tested. Anything that is a decision rather than a rendering belongs here,
// where `node --test` can reach it.

// Cue lifecycle events carry the cue id; nothing else in the stream does, and
// the log would otherwise fill with progress ticks.
export function isShot(event) {
  return !!event && event.type === "cue_started" && typeof event.cue_id === "string" &&
         event.cue_id !== "";
}

// Newest first, capped. Returns a new array: the caller holds the old one while
// the panel is mid-render, and mutating it under Preact is how a list ends up
// painting a state nobody chose.
export function append(entries, shot, limit) {
  const capped = Math.max(1, Math.floor(limit) || 1);
  return [shot, ...entries].slice(0, capped);
}

// Re-applied when the operator changes the setting: lowering the limit has to
// drop the oldest right away, not wait for the next cue to fire.
export function trim(entries, limit) {
  return entries.slice(0, Math.max(1, Math.floor(limit) || 1));
}

// Stored data is whatever was on disk last time, including nothing and
// including garbage a hand edit left behind. Every read goes through here so
// the view never has to defend itself.
export function limitFrom(stored, fallback = 20) {
  const n = stored && Number(stored.limit);
  return Number.isFinite(n) && n >= 1 ? Math.floor(n) : fallback;
}
