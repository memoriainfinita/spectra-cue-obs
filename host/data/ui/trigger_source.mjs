// SPDX-License-Identifier: GPL-3.0
// Pure formatting/helpers for trigger sources. No DOM.
const NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"];

export function noteName(number) {
  const n = ((number % 12) + 12) % 12;
  const octave = Math.floor(number / 12) - 2;   // 60 -> C3
  return NAMES[n] + octave;
}

export const SOURCE_KINDS = ["midi_note", "midi_cc", "midi_pc", "osc"];

export function formatSource(s, S = {}) {
  if (!s || !s.kind) return "—";
  const ch = `${S.ch_short || "ch"} ${s.channel}`;
  switch (s.kind) {
    case "midi_note": return `${S.src_note || "Note"} ${noteName(s.number)} · ${ch}`;
    case "midi_cc": return `CC ${s.number} · ${ch}`;
    case "midi_pc": return `${S.src_program || "Program"} ${s.number} · ${ch}`;
    case "osc": return `OSC ${s.address}`;
    default: return "—";
  }
}

// MIDI channels are 1-16 as the host reports them, and it matches them exactly:
// a source left on channel 0 would never fire.
export function emptySource(kind) {
  return { kind, channel: kind === "osc" ? 0 : 1, number: 0, address: "" };
}
