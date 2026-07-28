// Pure formatting/helpers for trigger sources. No DOM.
const NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"];

export function noteName(number) {
  const n = ((number % 12) + 12) % 12;
  const octave = Math.floor(number / 12) - 2;   // 60 -> C3
  return NAMES[n] + octave;
}

export function formatSource(s) {
  if (!s || !s.kind) return "—";
  switch (s.kind) {
    case "midi_note": return `Note ${noteName(s.number)} · ch ${s.channel}`;
    case "midi_cc": return `CC ${s.number} · ch ${s.channel}`;
    case "midi_pc": return `Program ${s.number} · ch ${s.channel}`;
    case "osc": return `OSC ${s.address}`;
    default: return "—";
  }
}

export function emptySource(kind) {
  return { kind, channel: 0, number: 0, address: "" };
}
