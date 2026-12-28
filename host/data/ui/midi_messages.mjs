// SPDX-License-Identifier: GPL-3.0
// Pure logic for the MIDI messages editor. No DOM. Immutable-array style
// (mirrors osc_args.mjs / the sends editor).
export const TYPES = ["note_on", "note_off", "cc", "program_change"];

export function parseMessages(value) {
  return Array.isArray(value) ? value : [];
}

export function addMessage(msgs) {
  return [...msgs, { type: "note_on", channel: 1, number: 60, value: 100 }];
}

export function removeMessage(msgs, i) {
  return msgs.filter((_, k) => k !== i);
}

export function setField(msgs, i, field, value) {
  return msgs.map((m, k) => (k === i ? { ...m, [field]: value } : m));
}
