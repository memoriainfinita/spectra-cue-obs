// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { findCue } from "/dnd_drop.mjs";
import { channelBands, computePeaksRange } from "/waveform_peaks.mjs";
import { requestPeaks } from "/waveform_data.js";
import { envelopePoints } from "/curves.mjs";
import { postCmd } from "/api.js";

const html = htm.bind(h);
const ENV_COLOR = "#ff9f7f";   // fade envelope: distinct from wave blue / playhead yellow
let S = {};
export function setStrings(s) { S = s; }

// Memoize the per-window downsample so playback (which re-renders the playhead
// many times a second) does not recompute the peaks every frame.
let peaksMemo = { key: "", lanes: null };
function windowLanes(pk, target, startMs, endMs, w, split) {
  const s0 = Math.round((startMs / 1000) * pk.sampleRate);
  const s1 = Math.round((endMs / 1000) * pk.sampleRate);
  const useSplit = split && pk.channels >= 2 && pk.rawChannels;
  const key = (target || "") + "|" + s0 + "|" + s1 + "|" + w + "|" + (useSplit ? "s" : "m") + "|" + pk.channels;
  if (peaksMemo.key === key && peaksMemo.lanes) return { lanes: peaksMemo.lanes, useSplit };
  const lanes = useSplit
    ? pk.rawChannels.map((ch) => computePeaksRange(ch, s0, s1, w))
    : [computePeaksRange(pk.mono, s0, s1, w)];
  peaksMemo = { key, lanes };
  return { lanes, useSplit };
}

// The bottom-panel tab shows for a selected audio or video leaf cue. Guards the
// first render, when the snapshot has not loaded yet and st.show is null.
export function waveformAvailable(st) {
  if (!st.show) return false;
  const cue = findCue(st.show, st.playheads[st.activeListId]);
  return !!cue && (cue.type === "audio" || cue.type === "video");
}

// Draw peaks to the canvas. Axis = the file (0..durationMs). In split mode
// (stereo && >=2 channels) one stacked band per channel is drawn; otherwise a
// single mono band. The region outside [inMs, outMs] is dimmed. The fade
// envelope and playhead are stroked full-height over the stack. Called from a
// callback ref on every render.
function paint(canvas, pk, target, startMs, endMs, inMs, outMs, playheadMs,
               fadeInMs, fadeOutMs, curveIn, curveOut, split) {
  const w = canvas.clientWidth, hgt = canvas.clientHeight;
  if (canvas.width !== w) canvas.width = w;
  if (canvas.height !== hgt) canvas.height = hgt;
  const ctx = canvas.getContext("2d");
  ctx.clearRect(0, 0, w, hgt);
  const spanMs = endMs - startMs;
  const msToPx = (ms) => ((ms - startMs) / spanMs) * w;
  const inPx = msToPx(inMs), outPx = msToPx(outMs);
  const { lanes, useSplit } = windowLanes(pk, target, startMs, endMs, w, split);
  const bands = channelBands(hgt, lanes.length);
  for (let li = 0; li < lanes.length; li++) {
    const peaks = lanes[li], n = peaks.length / 2;
    const mid = bands[li].mid, half = bands[li].half;
    for (let i = 0; i < n; i++) {
      const x = (i / n) * w;
      const mn = peaks[i * 2], mx = peaks[i * 2 + 1];
      ctx.strokeStyle = (x >= inPx && x <= outPx) ? "#7fb0ff" : "#3a4353";
      ctx.beginPath();
      ctx.moveTo(x, mid - mx * half);
      ctx.lineTo(x, mid - mn * half);
      ctx.stroke();
    }
    if (useSplit && li < lanes.length - 1) {   // thin separator between channels
      ctx.strokeStyle = "#2a323e";
      ctx.beginPath(); ctx.moveTo(0, mid + half); ctx.lineTo(w, mid + half); ctx.stroke();
    }
  }
  const env = envelopePoints({ inMs, outMs, fadeInMs, fadeOutMs, curveIn, curveOut,
                               fileMs: pk.duration, width: w, height: hgt,
                               viewStartMs: startMs, viewSpanMs: spanMs });
  if (env.length > 1 && (fadeInMs > 0 || fadeOutMs > 0)) {
    ctx.strokeStyle = ENV_COLOR;
    ctx.lineWidth = 2;
    ctx.beginPath();
    ctx.moveTo(env[0][0], env[0][1]);
    for (let i = 1; i < env.length; i++) ctx.lineTo(env[i][0], env[i][1]);
    ctx.stroke();
    ctx.lineWidth = 1;
    canvas.dataset.hasEnvelope = "1";
  } else {
    canvas.dataset.hasEnvelope = "0";
  }
  if (playheadMs != null) {
    const px = msToPx(playheadMs);
    ctx.strokeStyle = "#ffd479";
    ctx.beginPath(); ctx.moveTo(px, 0); ctx.lineTo(px, hgt); ctx.stroke();
  }
  canvas.dataset.view = useSplit ? "split" : "mono";
  canvas.dataset.channels = String(pk.channels);
  canvas.dataset.viewStart = String(Math.round(startMs));
  canvas.dataset.viewEnd = String(Math.round(endMs));
}

export function WaveformPanel({ st, stereo, onToggleStereo }) {
  const cue = findCue(st.show, st.playheads[st.activeListId]);
  if (!cue) return null;
  const pk = requestPeaks(cue.id, cue.target);
  if (pk.status === "loading")
    return html`<div class="wf"><div class="wf-empty">${S.wf_loading}</div></div>`;
  if (pk.status !== "ready" || pk.duration <= 0)
    return html`<div class="wf"><div class="wf-empty">${S.wf_none}</div></div>`;

  const fileMs = pk.duration;
  const inMs = (cue.params && cue.params.media_in_ms) || 0;
  const durMs = st.durations[cue.id] || 0;
  const outMs = Math.min(fileMs, inMs + durMs);
  const winMs = outMs - inMs;                 // playing window on the file axis
  const fadeInMs = cue.fade_in ? cue.fade_in.duration_ms : 0;
  const fadeOutMs = cue.fade_out ? cue.fade_out.duration_ms : 0;
  const live = st.live[cue.id];
  const playheadMs = (live && live.position != null) ? inMs + live.position : null;

  const view = { cueId: cue.id, startMs: 0, endMs: fileMs };   // Task 4 makes this dynamic
  const spanMs = view.endMs - view.startMs;
  const pct = (ms) => ((ms - view.startMs) / spanMs) * 100 + "%";

  // Drag helper: track pointer, map dx to ms on the file axis, commit on release.
  const drag = (e, onMove) => {
    e.preventDefault(); e.stopPropagation();
    postCmd("select", { cue_id: cue.id });
    const track = e.currentTarget.parentElement;    // .wf-lane
    const wPx = track.getBoundingClientRect().width;
    const msPerPx = spanMs / wPx;
    const startX = e.clientX;
    let commit = null;
    const move = (ev) => { commit = onMove((ev.clientX - startX) * msPerPx); };
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
      if (commit) postCmd("edit_cue", { cue: commit });
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
  };

  const clampMs = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);

  // Left handle: pinned in-point. Out edge fixed -> duration compensates.
  const onIn = (e) => drag(e, (dMs) => {
    const ni = clampMs(inMs + dMs, 0, outMs - 100);
    return { ...cue, duration_ms: outMs - ni,
             params: { ...(cue.params || {}), media_in_ms: Math.round(ni) } };
  });
  // Right handle: out-point -> duration.
  const onOut = (e) => drag(e, (dMs) => {
    const no = clampMs(outMs + dMs, inMs + 100, fileMs);
    return { ...cue, duration_ms: Math.round(no - inMs) };
  });
  // Fade handles: length clamped to the playing window. Preserve the curve so
  // dragging the marker does not reset the shape to linear.
  const onFadeIn = (e) => drag(e, (dMs) => {
    const f = Math.round(clampMs(fadeInMs + dMs, 0, winMs));
    const c = { ...cue };
    if (f > 0) c.fade_in = { duration_ms: f, ...(cue.fade_in?.curve ? { curve: cue.fade_in.curve } : {}) };
    else delete c.fade_in;
    return c;
  });
  const onFadeOut = (e) => drag(e, (dMs) => {
    const f = Math.round(clampMs(fadeOutMs - dMs, 0, winMs));   // drag left = longer
    const c = { ...cue };
    if (f > 0) c.fade_out = { duration_ms: f, ...(cue.fade_out?.curve ? { curve: cue.fade_out.curve } : {}) };
    else delete c.fade_out;
    return c;
  });

  // Click/drag on the canvas: seek. Commit absolute file ms on release.
  const onSeek = (e) => {
    if (e.target.classList.contains("wf-handle")) return;
    const lane = e.currentTarget;
    const rect = lane.getBoundingClientRect();
    let ms = 0;
    const move = (ev) => {
      const x = Math.max(0, Math.min(rect.width, ev.clientX - rect.left));
      ms = view.startMs + (x / rect.width) * spanMs;
    };
    move(e);
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
      postCmd("seek_cue", { cue_id: cue.id, position_ms: Math.round(ms) });
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
  };

  const onCanvas = (node) => {
    if (node) paint(node, pk, cue.target, view.startMs, view.endMs, inMs, outMs, playheadMs,
                    fadeInMs, fadeOutMs, cue.fade_in?.curve, cue.fade_out?.curve, stereo);
  };
  return html`<div class="wf">
    <div class="wf-head">
      <span class="wf-title">${cue.number}${cue.name ? " " + cue.name : ""}</span>
      <button class=${"wf-toggle " + (stereo ? "on" : "off")}
        disabled=${pk.channels < 2}
        onClick=${onToggleStereo}>${stereo ? S.wf_channels : S.wf_mono}</button>
    </div>
    <div class="wf-lane" onPointerDown=${onSeek}>
      <canvas class="wf-canvas" ref=${onCanvas}></canvas>
      <span class="wf-handle wf-in" style=${`left:${pct(inMs)}`} onPointerDown=${onIn}></span>
      <span class="wf-handle wf-out" style=${`left:${pct(outMs)}`} onPointerDown=${onOut}></span>
      <span class="wf-handle wf-fadein" style=${`left:${pct(inMs + fadeInMs)}`} onPointerDown=${onFadeIn}></span>
      <span class="wf-handle wf-fadeout" style=${`left:${pct(outMs - fadeOutMs)}`} onPointerDown=${onFadeOut}></span>
    </div>
  </div>`;
}
