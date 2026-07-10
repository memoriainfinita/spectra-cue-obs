// SPDX-License-Identifier: GPL-3.0
// Time display/entry. Milliseconds stay the model unit; these helpers only
// translate at the UI edge. Rules (round-trip safe):
//   formatMs:  < 60 s -> "5.25s"; >= 60 s -> "1:23.5"; >= 1 h -> "1:02:03.456"
//   parseTime: plain number -> ms; "s" suffix -> seconds; ":" -> m:ss / h:mm:ss

function fracPart(totalMs) {
  const msPart = totalMs % 1000;
  if (!msPart) return "";
  return "." + String(msPart).padStart(3, "0").replace(/0+$/, "");
}

export function formatMs(ms) {
  if (ms == null || !Number.isFinite(ms)) return "";
  const total = Math.round(ms);
  const s = Math.floor(total / 1000);
  const frac = fracPart(total);
  if (s < 60) return `${s}${frac}s`;
  const m = Math.floor(s / 60);
  if (m < 60) return `${m}:${String(s % 60).padStart(2, "0")}${frac}`;
  return `${Math.floor(m / 60)}:${String(m % 60).padStart(2, "0")}:${String(s % 60).padStart(2, "0")}${frac}`;
}

export function parseTime(str) {
  const t = String(str == null ? "" : str).trim();
  if (!t) return null;
  if (t.includes(":")) {
    const parts = t.split(":");
    if (parts.length > 3) return null;
    let seconds = 0;
    for (const p of parts) {
      if (!/^\d+(\.\d+)?$/.test(p)) return null;
      seconds = seconds * 60 + parseFloat(p);
    }
    return Math.round(seconds * 1000);
  }
  if (/^\d+(\.\d+)?s$/i.test(t)) return Math.round(parseFloat(t) * 1000);
  if (/^\d+(\.\d+)?$/.test(t)) return Math.round(parseFloat(t));
  return null;
}
