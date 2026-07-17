// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { findCue } from "/dnd_drop.mjs";
import { requestPeaks } from "/waveform_data.js";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

// The bottom-panel tab shows for a selected audio or video leaf cue.
export function waveformAvailable(st) {
  const cue = findCue(st.show, st.playheads[st.activeListId]);
  return !!cue && (cue.type === "audio" || cue.type === "video");
}

// Draw peaks to the canvas. Axis = the file (0..durationMs). The region outside
// [inMs, outMs] is dimmed. Called from a callback ref on every render.
function paint(canvas, pk, inMs, outMs) {
  const w = canvas.clientWidth, hgt = canvas.clientHeight;
  if (canvas.width !== w) canvas.width = w;
  if (canvas.height !== hgt) canvas.height = hgt;
  const ctx = canvas.getContext("2d");
  ctx.clearRect(0, 0, w, hgt);
  const peaks = pk.peaks, n = peaks.length / 2, mid = hgt / 2;
  const pxPerMs = w / pk.duration;
  const inPx = inMs * pxPerMs, outPx = outMs * pxPerMs;
  for (let i = 0; i < n; i++) {
    const x = (i / n) * w;
    const mn = peaks[i * 2], mx = peaks[i * 2 + 1];
    ctx.strokeStyle = (x >= inPx && x <= outPx) ? "#7fb0ff" : "#3a4353";  // dim outside
    ctx.beginPath();
    ctx.moveTo(x, mid - mx * mid);
    ctx.lineTo(x, mid - mn * mid);
    ctx.stroke();
  }
}

export function WaveformPanel({ st }) {
  const cue = findCue(st.show, st.playheads[st.activeListId]);
  if (!cue) return null;
  const pk = requestPeaks(cue.id, cue.target);
  if (pk.status === "loading")
    return html`<div class="wf"><div class="wf-empty">${S.wf_loading}</div></div>`;
  if (pk.status !== "ready" || pk.duration <= 0)
    return html`<div class="wf"><div class="wf-empty">${S.wf_none}</div></div>`;
  const inMs = (cue.params && cue.params.media_in_ms) || 0;
  const durMs = st.durations[cue.id] || 0;
  const outMs = Math.min(pk.duration, inMs + durMs);   // clamp to the file axis
  const onCanvas = (node) => { if (node) paint(node, pk, inMs, outMs); };
  return html`<div class="wf">
    <div class="wf-title">${cue.number}${cue.name ? " " + cue.name : ""}</div>
    <canvas class="wf-canvas" ref=${onCanvas}></canvas>
  </div>`;
}
