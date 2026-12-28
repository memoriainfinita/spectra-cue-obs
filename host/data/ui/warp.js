// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { findCue } from "/dnd_drop.mjs";
import { rateOf } from "/media_window.mjs";
import { postCmd } from "/api.js";
import { icon } from "/ui_icons.mjs";
import { arrowStep, seekSlider } from "/a11y.mjs";
import { formatMs } from "/timefmt.mjs";
import { theme } from "/theme.mjs";
import { identityCorners, isIdentity, dragCorner } from "/corner_pin_editor.mjs";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }
const PAD = 0.1;   // fractional margin so corners at [0,1] sit inside the canvas

// The bottom-panel Warp tab shows for a selected video or image leaf cue.
export function warpAvailable(st) {
  if (!st.show) return false;
  const cue = findCue(st.show, st.playheads[st.activeListId]);
  return !!cue && (cue.type === "video" || cue.type === "image");
}

function cornersOf(cue) {
  const c = cue.params && cue.params.corners;
  return (Array.isArray(c) && c.length === 4) ? c : identityCorners();
}

// Draw the source frame (dashed identity border + diagonals) and the warped
// quad connecting the four corners.
function paint(canvas, corners) {
  const w = canvas.clientWidth, hgt = canvas.clientHeight;
  if (canvas.width !== w) canvas.width = w;
  if (canvas.height !== hgt) canvas.height = hgt;
  const ctx = canvas.getContext("2d");
  const T = theme();
  ctx.clearRect(0, 0, w, hgt);
  const X = (nx) => (PAD + nx * (1 - 2 * PAD)) * w;
  const Y = (ny) => (PAD + ny * (1 - 2 * PAD)) * hgt;
  // Reference: the un-warped source frame + diagonals.
  ctx.strokeStyle = T("--border-strong");
  ctx.setLineDash([4, 4]);
  ctx.strokeRect(X(0), Y(0), X(1) - X(0), Y(1) - Y(0));
  ctx.beginPath();
  ctx.moveTo(X(0), Y(0)); ctx.lineTo(X(1), Y(1));
  ctx.moveTo(X(1), Y(0)); ctx.lineTo(X(0), Y(1));
  ctx.stroke();
  ctx.setLineDash([]);
  // The warped quad: tl -> tr -> br -> bl.
  ctx.strokeStyle = T("--wave");
  ctx.lineWidth = 2;
  ctx.beginPath();
  ctx.moveTo(X(corners[0][0]), Y(corners[0][1]));
  ctx.lineTo(X(corners[1][0]), Y(corners[1][1]));
  ctx.lineTo(X(corners[2][0]), Y(corners[2][1]));
  ctx.lineTo(X(corners[3][0]), Y(corners[3][1]));
  ctx.closePath();
  ctx.stroke();
  ctx.lineWidth = 1;
}

export function WarpPanel({ st, preview, setPreview, previewState }) {
  const cue = findCue(st.show, st.playheads[st.activeListId]);
  if (!cue) return null;
  const corners = cornersOf(cue);
  const previewOn = preview === cue.id;

  const handleStyle = (i) =>
    `left:${(PAD + corners[i][0] * (1 - 2 * PAD)) * 100}%;` +
    `top:${(PAD + corners[i][1] * (1 - 2 * PAD)) * 100}%`;

  const commitCorners = (next) => {
    const params = { ...(cue.params || {}) };
    if (isIdentity(next)) delete params.corners; else params.corners = next;
    postCmd("edit_cue", { cue: { ...cue, params } });
  };

  // Drag a corner: throttle live updates to one per frame, commit on release.
  const onCorner = (idx) => (e) => {
    e.preventDefault(); e.stopPropagation();
    // No select here: the panel's cue is already the playhead.
    const box = e.currentTarget.parentElement.getBoundingClientRect();  // .warp-lane
    const innerW = box.width * (1 - 2 * PAD), innerH = box.height * (1 - 2 * PAD);
    let latest = corners;
    let raf = 0;
    const move = (ev) => {
      const nx = (ev.clientX - box.left - box.width * PAD) / innerW;
      const ny = (ev.clientY - box.top - box.height * PAD) / innerH;
      latest = dragCorner(corners, idx, nx, ny);
      if (!raf) raf = requestAnimationFrame(() => {
        raf = 0;
        postCmd("set_corner_pin_live", { cue_id: cue.id, corners: latest });
      });
    };
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
      if (raf) cancelAnimationFrame(raf);
      commitCorners(latest);
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
  };

  // The same move from the keyboard: 1% of the frame per press, 10% with Shift.
  const onCornerKey = (idx) => (e) => {
    const dx = arrowStep(e.key, "x"), dy = arrowStep(e.key, "y");
    if (dx === null && dy === null) return;
    e.preventDefault(); e.stopPropagation();
    const by = e.shiftKey ? 0.1 : 0.01;
    commitCorners(dragCorner(corners, idx, corners[idx][0] + (dx || 0) * by,
                             corners[idx][1] + (dy || 0) * by));
  };

  const onReset = () => commitCorners(identityCorners());

  const onPreview = () => {
    const next = !previewOn;
    setPreview(next ? cue.id : null);
    postCmd("preview_corner_pin", { cue_id: cue.id, on: next });
  };

  const onCanvas = (node) => { if (node) paint(node, corners); };

  // Preview transport (video only): play/pause + a scrub bar whose head shows
  // and sets the playback position. previewState is polled by the app while the
  // preview is on ({ active, playing, position_ms, duration_ms }).
  const ps = previewState || {};
  const durMs = ps.duration_ms || 0;
  const posMs = Math.round((ps.position_ms || 0) / rateOf(cue));   // file time, over a playing one
  const playing = !!ps.playing;
  const scrubPct = durMs > 0 ? Math.max(0, Math.min(100, (posMs / durMs) * 100)) : 0;

  const onPlayPause = () => postCmd(playing ? "preview_pause" : "preview_play", {});
  const onScrub = (e) => {
    e.preventDefault(); e.stopPropagation();
    if (durMs <= 0) return;
    const rect = e.currentTarget.getBoundingClientRect();
    const seekTo = (clientX) => {
      const x = Math.max(0, Math.min(rect.width, clientX - rect.left));
      postCmd("preview_seek", { position_ms: Math.round((x / rect.width) * durMs) });
    };
    seekTo(e.clientX);
    const move = (ev) => seekTo(ev.clientX);
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
  };

  const dot = "position:absolute;width:12px;height:12px;margin:-6px 0 0 -6px;" +
    "border-radius:50%;background:var(--wave);border:1px solid var(--bg);cursor:grab;touch-action:none";

  const showTransport = previewOn && cue.type === "video";

  return html`<div class="warp">
    <div class="warp-head">
      <span class="warp-title">${cue.number}${cue.name ? " " + cue.name : ""}</span>
      <span class="warp-actions">
        <button class="warp-reset" onClick=${onReset} disabled=${isIdentity(corners)}>${S.warp_reset}</button>
        <button class=${"warp-preview " + (previewOn ? "on" : "off")} aria-pressed=${String(previewOn)}
          onClick=${onPreview}>${S.warp_preview}</button>
      </span>
    </div>
    <div class="warp-stage">
      <div class="warp-lane">
        <canvas class="warp-canvas" ref=${onCanvas}></canvas>
        ${corners.map((_, i) => html`<span class="warp-handle" data-corner=${i}
          role="button" tabIndex="0" onKeyDown=${onCornerKey(i)}
          aria-label=${S["corner_" + i] + " " + corners[i].map((v) => Math.round(v * 100) + "%").join(", ")}
          style=${dot + ";" + handleStyle(i)} onPointerDown=${onCorner(i)}></span>`)}
      </div>
    </div>
    ${showTransport ? html`<div class="warp-transport">
      <button class="warp-playpause" title=${playing ? S.pause : S.play}
        onClick=${onPlayPause}
        dangerouslySetInnerHTML=${{ __html: icon(playing ? "pause" : "play", 12) }}></button>
      <div class="warp-scrub" ...${seekSlider({
          label: S.seek_position, value: posMs, max: durMs, step: 1000, text: formatMs(posMs),
          onSeek: (ms) => postCmd("preview_seek", { position_ms: ms }) })}
        onPointerDown=${onScrub}
        style="position:relative;flex:1;height:14px;background:var(--wave-split);border-radius:3px;cursor:pointer;touch-action:none">
        <span class="warp-scrub-fill"
          style=${`position:absolute;left:0;top:0;bottom:0;width:${scrubPct}%;background:var(--border-strong);border-radius:3px`}></span>
        <span class="warp-scrub-head"
          style=${`position:absolute;top:-2px;bottom:-2px;width:2px;background:var(--wf-playhead);left:${scrubPct}%`}></span>
      </div>
    </div>` : null}
  </div>`;
}
