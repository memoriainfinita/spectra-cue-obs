// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { findCue } from "/dnd_drop.mjs";
import { channelBands, zoomWindow, clampWindow } from "/waveform_peaks.mjs";
import { requestPeaks, requestWindow, checkPeaks } from "/waveform_data.js";
import { envelopePoints } from "/curves.mjs";
import { RANGE, parseLane, writeLane, addPoint, movePoint, removePoint, pointIndexNear } from "/automation.mjs";
import { playingTime } from "/media_window.mjs";
import { postCmd } from "/api.js";
import { theme } from "/theme.mjs";

const html = htm.bind(h);
const MIN_WIN_MS = 10;         // deepest zoom: smallest visible window
const ZOOM_FACTOR = 1.5;       // per wheel notch / button press
let S = {};
export function setStrings(s) { S = s; }

// The cue on screen. A file can be replaced while the panel is open, so the wave
// is checked when a cue comes on screen and when the window gets the focus back,
// which is where someone returns from the editor that saved it.
let shown = null;
function show(cue) {
  if (shown && shown.id === cue.id && shown.target === cue.target) return;
  shown = { id: cue.id, target: cue.target };
  checkPeaks(shown.id, shown.target);
}
// One function for every render: a new one each time would be called on all of them.
const onPanel = (node) => { if (!node) shown = null; };
window.addEventListener("focus", () => { if (shown) checkPeaks(shown.id, shown.target); });

// The window comes from the host, which measures it with the reader that will
// play it. requestWindow caches per span and width, so playback (which
// re-renders the playhead many times a second) asks once and is answered from
// the cache after that. Empty lanes mean the answer is still on its way: the
// rest of the drawing goes ahead and setRedraw brings the wave in when it lands.
function windowLanes(pk, cueId, target, startMs, endMs, w, split) {
  const s0 = Math.round((startMs / 1000) * pk.sampleRate);
  const s1 = Math.round((endMs / 1000) * pk.sampleRate);
  const useSplit = split && pk.channels >= 2;
  const count = useSplit ? pk.channels : 1;
  const lanes = [];
  for (let c = 0; c < count; c++) {
    const lane = requestWindow(cueId, target, s0, s1, w, useSplit ? c : -1);
    if (!lane || lane.length === 0) return { lanes: [], useSplit };
    lanes.push(lane);
  }
  return { lanes, useSplit };
}

// The bottom-panel tab shows for a selected audio or video leaf cue. Guards the
// first render, when the snapshot has not loaded yet and st.show is null.
export function waveformAvailable(st) {
  if (!st.show) return false;
  const cue = findCue(st.show, st.playheads[st.activeListId]);
  return !!cue && (cue.type === "audio" || cue.type === "video");
}

// Draw peaks to the canvas. Axis = the visible span of the file
// (startMs..endMs). In split mode
// (stereo && >=2 channels) one stacked band per channel is drawn; otherwise a
// single mono band. The region outside [inMs, outMs] is dimmed. The fade
// envelope and playhead are stroked full-height over the stack. Called from a
// callback ref on every render.
function paint(canvas, pk, cueId, target, startMs, endMs, inMs, outMs, playheadMs,
               fadeInMs, fadeOutMs, curveIn, curveOut, split, envPoints, envMode, envLane) {
  const w = canvas.clientWidth, hgt = canvas.clientHeight;
  if (canvas.width !== w) canvas.width = w;
  if (canvas.height !== hgt) canvas.height = hgt;
  const ctx = canvas.getContext("2d");
  const T = theme();
  ctx.clearRect(0, 0, w, hgt);
  const spanMs = endMs - startMs;
  const msToPx = (ms) => ((ms - startMs) / spanMs) * w;
  const inPx = msToPx(inMs), outPx = msToPx(outMs);
  const { lanes, useSplit } = windowLanes(pk, cueId, target, startMs, endMs, w, split);
  const bands = channelBands(hgt, lanes.length);
  for (let li = 0; li < lanes.length; li++) {
    const peaks = lanes[li], n = peaks.length / 2;
    const mid = bands[li].mid, half = bands[li].half;
    for (let i = 0; i < n; i++) {
      const x = (i / n) * w;
      const mn = peaks[i * 2], mx = peaks[i * 2 + 1];
      ctx.strokeStyle = (x >= inPx && x <= outPx) ? T("--wave") : T("--border-strong");
      ctx.beginPath();
      ctx.moveTo(x, mid - mx * half);
      ctx.lineTo(x, mid - mn * half);
      ctx.stroke();
    }
    if (useSplit && li < lanes.length - 1) {   // thin separator between channels
      ctx.strokeStyle = T("--wave-split");
      ctx.beginPath(); ctx.moveTo(0, mid + half); ctx.lineTo(w, mid + half); ctx.stroke();
    }
  }
  const env = envelopePoints({ inMs, outMs, fadeInMs, fadeOutMs, curveIn, curveOut,
                               fileMs: pk.duration, width: w, height: hgt,
                               viewStartMs: startMs, viewSpanMs: spanMs });
  if (env.length > 1 && (fadeInMs > 0 || fadeOutMs > 0)) {
    ctx.strokeStyle = T("--env-fade");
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
  // Automation lane: value over the file axis. Bright while editing, faint
  // otherwise. Held flat before the first / after the last point.
  const isPan = envLane === "pan";
  const laneLo = isPan ? -1 : 0, laneHi = 1;
  const laneColor = isPan ? T("--env-pan") : T("--env-vol");
  const yOfVal = (val) => ((laneHi - val) / (laneHi - laneLo)) * hgt;
  if (isPan && envMode) {   // center (value 0) reference
    ctx.strokeStyle = T("--wave-center"); ctx.setLineDash([4, 4]);
    ctx.beginPath(); ctx.moveTo(0, yOfVal(0)); ctx.lineTo(w, yOfVal(0)); ctx.stroke();
    ctx.setLineDash([]);
  }
  if (envPoints && envPoints.length) {
    ctx.strokeStyle = laneColor;
    ctx.globalAlpha = envMode ? 1 : 0.35;
    ctx.lineWidth = 2;
    ctx.beginPath();
    ctx.moveTo(0, yOfVal(envPoints[0][1]));
    for (let i = 0; i < envPoints.length; i++)
      ctx.lineTo(msToPx(envPoints[i][0]), yOfVal(envPoints[i][1]));
    ctx.lineTo(w, yOfVal(envPoints[envPoints.length - 1][1]));
    ctx.stroke();
    ctx.globalAlpha = 1; ctx.lineWidth = 1;
    canvas.dataset.envPoints = String(envPoints.length);
  } else {
    if (envMode) {   // implicit flat line at the lane default (unity for vol, center for pan)
      ctx.strokeStyle = laneColor; ctx.lineWidth = 2;
      const defV = isPan ? 0 : 1;
      ctx.beginPath(); ctx.moveTo(0, yOfVal(defV)); ctx.lineTo(w, yOfVal(defV)); ctx.stroke();
      ctx.lineWidth = 1;
    }
    canvas.dataset.envPoints = "0";
  }
  if (playheadMs != null) {
    const px = msToPx(playheadMs);
    ctx.strokeStyle = T("--wf-playhead");
    ctx.beginPath(); ctx.moveTo(px, 0); ctx.lineTo(px, hgt); ctx.stroke();
  }
  canvas.dataset.view = useSplit ? "split" : "mono";
  canvas.dataset.channels = String(pk.channels);
  canvas.dataset.viewStart = String(Math.round(startMs));
  canvas.dataset.viewEnd = String(Math.round(endMs));
}

export function WaveformPanel({ st, stereo, onToggleStereo, view, setView, envMode, envLane, setEnvLane, envLive, setEnvLive }) {
  const cue = findCue(st.show, st.playheads[st.activeListId]);
  if (!cue) return null;
  const pk = requestPeaks(cue.id, cue.target);
  show(cue);
  if (pk.status === "loading")
    return html`<div class="wf" ref=${onPanel}><div class="wf-empty">${S.wf_loading}</div></div>`;
  if (pk.status !== "ready" || pk.duration <= 0)
    return html`<div class="wf" ref=${onPanel}><div class="wf-empty">${S.wf_none}</div></div>`;

  const fileMs = pk.duration;
  const inMs = (cue.params && cue.params.media_in_ms) || 0;
  // The out-point is a media param. A cue without one plays to the end of the
  // file, and its window comes from the snapshot durations.
  const paramOut = cue.params && cue.params.media_out_ms;
  const durMs = st.durations[cue.id] || 0;
  const outMs = Math.min(fileMs, paramOut != null ? paramOut : inMs + durMs);
  const winMs = outMs - inMs;                 // playing window on the file axis
  const fadeInMs = cue.fade_in ? cue.fade_in.duration_ms : 0;
  const fadeOutMs = cue.fade_out ? cue.fade_out.duration_ms : 0;
  // Loop region: only meaningful with Loop on. Defaults to
  // [in, out] so an untouched cue shows the region spanning the whole window.
  const looping = !!(cue.params && cue.params.loop);
  const loopStartMs = (cue.params && cue.params.loop_start_ms != null)
    ? cue.params.loop_start_ms : inMs;
  const loopEndMs = (cue.params && cue.params.loop_end_ms != null)
    ? cue.params.loop_end_ms : outMs;
  const live = st.live[cue.id];
  // Real media position: unlike the monotonic .position (loop passes
  // accumulate for the bar), it jumps back so the playhead rides the loop.
  const playheadMs = (live && live.position != null)
    ? inMs + (live.mediaPos != null ? live.mediaPos : live.position) : null;

  const [rLo, rHi] = RANGE[envLane] || RANGE.volume;
  const envPoints = (envLive && envLive.cueId === cue.id)
    ? envLive.points : parseLane(cue, envLane, [rLo, rHi]);
  const withEnv = (pts) => writeLane(cue, envLane, pts);
  // Map y (top..bottom) to value (rHi..rLo).
  const valueFromY = (clientY, rect) => {
    const y = Math.max(0, Math.min(rect.height, clientY - rect.top));
    return rHi - (y / rect.height) * (rHi - rLo);
  };
  // Map value to top fraction (0 at rHi, 1 at rLo).
  const topFrac = (val) => (rHi - val) / (rHi - rLo);

  const full = { cueId: cue.id, startMs: 0, endMs: fileMs };
  // Clamped again: the file may be shorter now than when the view was set.
  const v = (view && view.cueId === cue.id) ? clampWindow(view, fileMs, MIN_WIN_MS) : full;
  const spanMs = v.endMs - v.startMs;
  const pct = (ms) => ((ms - v.startMs) / spanMs) * 100 + "%";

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

  // Left handle: pinned in-point. Out edge fixed -> only the in moves.
  const onIn = (e) => drag(e, (dMs) => {
    const ni = clampMs(inMs + dMs, 0, outMs - 100);
    return { ...cue,
             params: { ...(cue.params || {}), media_in_ms: Math.round(ni),
                       media_out_ms: Math.round(outMs) } };
  });
  // Right handle: out-point.
  const onOut = (e) => drag(e, (dMs) => {
    const no = clampMs(outMs + dMs, inMs + 100, fileMs);
    return { ...cue,
             params: { ...(cue.params || {}), media_out_ms: Math.round(no) } };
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
  // Loop handles: clamped within [in, out], start before end.
  const onLoopStart = (e) => drag(e, (dMs) => {
    const n = clampMs(loopStartMs + dMs, inMs, loopEndMs - 100);
    return { ...cue, params: { ...(cue.params || {}), loop_start_ms: Math.round(n) } };
  });
  const onLoopEnd = (e) => drag(e, (dMs) => {
    const n = clampMs(loopEndMs + dMs, loopStartMs + 100, outMs);
    return { ...cue, params: { ...(cue.params || {}), loop_end_ms: Math.round(n) } };
  });

  // Automation lane editing, volume or pan (envMode). Add on double-click of empty lane; drag a
  // point in 2D redrawing locally through envLive; double-click a point removes it.
  const onEnvAdd = (e) => {
    if (!envMode) return;
    const rect = e.currentTarget.getBoundingClientRect();
    const ms = v.startMs + ((e.clientX - rect.left) / rect.width) * spanMs;
    if (pointIndexNear(envPoints, ms, spanMs * 0.015) >= 0) return;
    const value = valueFromY(e.clientY, rect);
    postCmd("edit_cue", { cue: withEnv(addPoint(envPoints, ms, value, fileMs, rLo, rHi)) });
  };
  const onEnvPointDown = (idx) => (e) => {
    e.preventDefault(); e.stopPropagation();
    postCmd("select", { cue_id: cue.id });
    const rect = e.currentTarget.parentElement.getBoundingClientRect();   // .wf-lane
    let pts = envPoints, moved = false;
    const move = (ev) => {
      moved = true;
      const ms = v.startMs + ((ev.clientX - rect.left) / rect.width) * spanMs;
      pts = movePoint(envPoints, idx, ms, valueFromY(ev.clientY, rect), fileMs, rLo, rHi);
      setEnvLive({ cueId: cue.id, points: pts });
    };
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
      setEnvLive(null);
      if (moved) postCmd("edit_cue", { cue: withEnv(pts) });
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
  };
  const onEnvPointDelete = (idx) => (e) => {
    e.preventDefault(); e.stopPropagation();
    postCmd("edit_cue", { cue: withEnv(removePoint(envPoints, idx)) });
  };

  // Click/drag on the canvas: seek. The lane is file time and seek_cue takes
  // playing time from the in-point.
  const onSeek = (e) => {
    if (envMode) return;   // envelope editing owns the lane while the mode is on
    if (e.target.classList.contains("wf-handle")) return;
    const lane = e.currentTarget;
    const rect = lane.getBoundingClientRect();
    let ms = 0;
    const move = (ev) => {
      const x = Math.max(0, Math.min(rect.width, ev.clientX - rect.left));
      ms = v.startMs + (x / rect.width) * spanMs;
    };
    move(e);
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
      postCmd("seek_cue", { cue_id: cue.id, position_ms: playingTime(cue, ms) });
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
  };

  const onCanvas = (node) => {
    if (node) paint(node, pk, cue.id, cue.target, v.startMs, v.endMs, inMs, outMs, playheadMs,
                    fadeInMs, fadeOutMs, cue.fade_in?.curve, cue.fade_out?.curve, stereo,
                    envPoints, envMode, envLane);
  };

  // Zoom/scroll: mutate the ephemeral window. All map the file axis.
  const applyView = (win) =>
    setView({ cueId: cue.id, ...clampWindow(win, fileMs, MIN_WIN_MS) });
  const zoomBy = (factor, anchorMs) => applyView(zoomWindow(v, fileMs, factor, anchorMs));

  const onWheel = (e) => {
    e.preventDefault();
    const rect = e.currentTarget.getBoundingClientRect();
    if (e.shiftKey) {
      const dMs = (e.deltaY / rect.width) * spanMs;
      applyView({ startMs: v.startMs + dMs, endMs: v.endMs + dMs });
    } else {
      const anchorMs = v.startMs + ((e.clientX - rect.left) / rect.width) * spanMs;
      zoomBy(e.deltaY < 0 ? ZOOM_FACTOR : 1 / ZOOM_FACTOR, anchorMs);
    }
  };

  // Scroll thumb: drag maps px on the track to ms on the file axis, span kept.
  const onThumb = (e) => {
    e.preventDefault(); e.stopPropagation();
    const track = e.currentTarget.parentElement;         // .wf-scroll
    const wPx = track.getBoundingClientRect().width;
    const msPerPx = fileMs / wPx;
    const startX = e.clientX, s0 = v.startMs;
    const move = (ev) => {
      const dMs = (ev.clientX - startX) * msPerPx;
      applyView({ startMs: s0 + dMs, endMs: s0 + dMs + spanMs });
    };
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
  };

  const atFull = spanMs >= fileMs;
  const atMin = spanMs <= MIN_WIN_MS;
  return html`<div class="wf" ref=${onPanel}>
    <div class="wf-head">
      <span class="wf-title">${cue.number}${cue.name ? " " + cue.name : ""}</span>
      <span class="wf-zoom">
        <button class="wf-zoom-out" title=${S.tl_zoom_out} aria-label=${S.tl_zoom_out} disabled=${atFull} onClick=${() => zoomBy(1 / ZOOM_FACTOR, (v.startMs + v.endMs) / 2)}>${S.wf_zoom_out}</button>
        <button class="wf-zoom-in" title=${S.tl_zoom_in} aria-label=${S.tl_zoom_in} disabled=${atMin} onClick=${() => zoomBy(ZOOM_FACTOR, (v.startMs + v.endMs) / 2)}>${S.wf_zoom_in}</button>
        <button class=${"wf-toggle " + (stereo ? "on" : "off")}
          disabled=${pk.channels < 2}
          onClick=${onToggleStereo}>${stereo ? S.wf_channels : S.wf_mono}</button>
        <button class=${"wf-toggle " + (envMode && envLane === "volume" ? "on" : "off")}
          aria-pressed=${String(!!envMode && envLane === "volume")}
          onClick=${() => setEnvLane("volume")}>${S.wf_vol}</button>
        <button class=${"wf-toggle " + (envMode && envLane === "pan" ? "on" : "off")}
          aria-pressed=${String(!!envMode && envLane === "pan")}
          onClick=${() => setEnvLane("pan")}>${S.wf_pan}</button>
      </span>
    </div>
    <div class="wf-lane" onPointerDown=${onSeek} onWheel=${onWheel} onDblClick=${onEnvAdd}>
      <canvas class="wf-canvas" ref=${onCanvas}></canvas>
      ${looping && html`<span class="wf-loop-region"
        style=${`left:${pct(loopStartMs)};width:${((loopEndMs - loopStartMs) / spanMs) * 100}%`}></span>`}
      <span class="wf-handle wf-in" style=${`left:${pct(inMs)}`} onPointerDown=${onIn}></span>
      <span class="wf-handle wf-out" style=${`left:${pct(outMs)}`} onPointerDown=${onOut}></span>
      <span class="wf-handle wf-fadein" style=${`left:${pct(inMs + fadeInMs)}`} onPointerDown=${onFadeIn}></span>
      <span class="wf-handle wf-fadeout" style=${`left:${pct(outMs - fadeOutMs)}`} onPointerDown=${onFadeOut}></span>
      ${looping && html`<span class="wf-handle wf-loopstart"
        style=${`left:${pct(loopStartMs)}`} onPointerDown=${onLoopStart}></span>`}
      ${looping && html`<span class="wf-handle wf-loopend"
        style=${`left:${pct(loopEndMs)}`} onPointerDown=${onLoopEnd}></span>`}
      ${envMode && envPoints.map((p, i) => html`<span class=${"wf-env-pt wf-env-" + envLane} data-i=${i}
        style=${`left:${pct(p[0])};top:${topFrac(p[1]) * 100}%`}
        onPointerDown=${onEnvPointDown(i)} onDblClick=${onEnvPointDelete(i)}></span>`)}
    </div>
    <div class="wf-scroll">
      <span class="wf-scroll-thumb" style=${`left:${(v.startMs / fileMs) * 100}%;width:${(spanMs / fileMs) * 100}%`}
        onPointerDown=${onThumb}></span>
    </div>
  </div>`;
}
