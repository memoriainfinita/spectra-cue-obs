// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";
import { timelineContext, msToPx, pxToMs, clampOffset, clampDuration, snap } from "/timeline_geom.mjs";
import { isMedia, isLooping, mediaIn, rateOf, ownDuration, trimLeft } from "/media_window.mjs";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

export function timelineAvailable(st) {
  return !!timelineContext(st.show, st.playheads[st.activeListId]);
}

function Ruler({ pxPerSec, widthPx }) {
  const secs = Math.ceil(widthPx / pxPerSec);
  const ticks = [];
  for (let s = 0; s <= secs; s++) ticks.push(s);
  return html`<div class="tl-ruler" style=${`width:${widthPx}px`}>
    ${ticks.map((s) => html`<span class="tl-tick" style=${`left:${s * pxPerSec}px`}>${s}s</span>`)}
  </div>`;
}

// File name from a target path (last path segment), or "" when there is none.
function fileBase(target) {
  if (!target) return "";
  const parts = String(target).split(/[\\/]/);
  return parts[parts.length - 1] || "";
}

// Sibling block edges (ms), excluding this cue, for snapping.
function siblingEdges(children, st, selfId) {
  const edges = [];
  for (const c of children) {
    if (c.id === selfId) continue;
    const off = c.pre_wait_ms || 0;
    edges.push(off);
    const d = st.durations[c.id];
    if (d != null) edges.push(off + d);
  }
  return edges;
}

function Track({ cue, st, pxPerSec, siblings }) {
  const off = cue.pre_wait_ms || 0;
  const dur = st.durations[cue.id];              // null = open-ended
  const natural = st.naturalDurations[cue.id];   // null = image (free) ; only meaningful when dur != null
  const isGroup = cue.group_mode && cue.group_mode !== "none";
  const open = dur == null;
  const resizable = !open && !isGroup;           // groups derive duration; override ignored
  // A finite loop draws its total, and the edge would move every pass at once.
  const rightEdge = resizable && !isLooping(cue);
  const left = msToPx(off, pxPerSec);
  const width = open ? 40 : Math.max(6, msToPx(dur, pxPerSec));
  const sel = st.playheads[st.activeListId] === cue.id;
  const cls = ["tl-block", open ? "open" : "", sel ? "sel" : ""].join(" ");

  // Drag the body: move the offset. Commit pre_wait_ms on release.
  const onBodyDown = (e) => {
    if (e.target.classList.contains("tl-handle")) return;
    e.preventDefault(); e.stopPropagation();
    postCmd("select", { cue_id: cue.id });
    const startX = e.clientX;
    const el = e.currentTarget;
    const edges = siblingEdges(siblings, st, cue.id);
    let finalMs = off;
    const move = (ev) => {
      const deltaMs = pxToMs(ev.clientX - startX, pxPerSec);
      let ms = clampOffset(off + deltaMs);
      ms = snap(ms, edges, pxToMs(8, pxPerSec), !ev.altKey);
      finalMs = Math.round(ms);
      el.style.left = msToPx(finalMs, pxPerSec) + "px";
    };
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
      if (finalMs !== off) postCmd("edit_cue", { cue: { ...cue, pre_wait_ms: finalMs } });
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
  };

  // Drag the right handle: resize (shorten/extend). Commit duration_ms on release.
  const onHandleDown = (e) => {
    e.preventDefault(); e.stopPropagation();
    postCmd("select", { cue_id: cue.id });
    const startX = e.clientX;
    const el = e.currentTarget.parentElement;
    const base = dur;                              // finite (handle absent when open)
    const edges = siblingEdges(siblings, st, cue.id).map((x) => x - off);  // relative to block start
    let finalMs = base;
    const move = (ev) => {
      const deltaMs = pxToMs(ev.clientX - startX, pxPerSec);
      let ms = clampDuration(base + deltaMs, natural != null ? natural : null);
      ms = snap(ms, edges.filter((x) => x > 0), pxToMs(8, pxPerSec), !ev.altKey);
      ms = clampDuration(ms, natural != null ? natural : null);
      finalMs = Math.round(ms);
      el.style.width = Math.max(6, msToPx(finalMs, pxPerSec)) + "px";
    };
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
      if (finalMs !== base) postCmd("edit_cue", { cue: { ...cue, duration_ms: finalMs } });
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
  };

  // Drag the left handle: pinned model. The right edge stays
  // fixed and the content stays pinned to the timeline: the block starts later
  // and the media in-point advances by what plays in that time, so
  // trimming the left edge really skips the start of the file. Dragging back
  // left restores the in-point toward 0. An image has no media: it just trims
  // its window. Commits pre_wait_ms with params.media_in_ms (media) or
  // duration_ms (the rest) on release: one gesture, one undo.
  const onLeftDown = (e) => {
    e.preventDefault(); e.stopPropagation();
    postCmd("select", { cue_id: cue.id });
    const media = isMedia(cue);
    const startX = e.clientX;
    const el = e.currentTarget.parentElement;
    const end = off + dur;                         // right edge stays put
    // Media: the in-point floors at 0 (start of file). Image: free down to 0 offset.
    const minOff = media ? Math.max(0, off - mediaIn(cue) / rateOf(cue)) : 0;
    // Keep a min 100ms width. In a finite loop the block is every pass together
    // and the in-point cannot leave the first one.
    const pass = !isLooping(cue) ? dur
      : ownDuration(cue) != null ? ownDuration(cue) : dur / Math.max(1, cue.params.loop_count || 1);
    const maxOff = off + pass - 100;
    const edges = siblingEdges(siblings, st, cue.id);
    let finalOff = off;
    const clampO = (o) => (o < minOff ? minOff : o > maxOff ? maxOff : o);
    const move = (ev) => {
      const deltaMs = pxToMs(ev.clientX - startX, pxPerSec);
      let o = clampO(clampOffset(off + deltaMs));
      o = clampO(snap(o, edges, pxToMs(8, pxPerSec), !ev.altKey));
      finalOff = Math.round(o);
      el.style.left = msToPx(finalOff, pxPerSec) + "px";
      el.style.width = Math.max(6, msToPx(end - finalOff, pxPerSec)) + "px";
    };
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
      if (finalOff === off) return;
      const cueOut = media
        ? trimLeft(cue, off, finalOff - off)
        : { ...cue, pre_wait_ms: finalOff, duration_ms: end - finalOff };
      postCmd("edit_cue", { cue: cueOut });
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
  };

  const label = cue.name || fileBase(cue.target);
  return html`<div class="tl-track">
    <div class=${cls} style=${`left:${left}px;width:${width}px`} onPointerDown=${onBodyDown}>
      ${resizable ? html`<span class="tl-handle tl-handle-left" onPointerDown=${onLeftDown}></span>` : null}
      <span class="tl-label">${cue.number}${label ? " " + label : ""}</span>
      ${rightEdge ? html`<span class="tl-handle" onPointerDown=${onHandleDown}></span>` : null}
    </div>
  </div>`;
}

export function TimelinePanel({ st, zoom, setZoom }) {
  const group = timelineContext(st.show, st.playheads[st.activeListId]);
  if (!group) return null;
  const children = group.children || [];
  const pxPerSec = zoom;
  const contentMs = Math.max(1000,
    ...children.map((ch) => (ch.pre_wait_ms || 0) + (st.durations[ch.id] || 1000)));
  const widthPx = msToPx(contentMs, pxPerSec) + 40;
  const live = st.live[group.id];
  const total = st.durations[group.id];
  // Playhead position in absolute ms: the live elapsed while running (works even
  // when total is indefinite -- a broken/image/loop child), else the armed offset
  // when this stopped group is the Load-to-Time target (feedback before GO).
  const armedMs = (st.armed && st.armed.cueId === group.id) ? st.armed.positionMs : null;
  const phMs = (live && live.position != null) ? live.position : armedMs;
  const playheadPx = phMs != null ? msToPx(phMs, pxPerSec) : null;
  // Scrub the timeline: click/drag anywhere on the canvas not on a block (blocks
  // stopPropagation) maps x -> ms and seeks the focused group on release.
  const onRulerDown = (e) => {
    e.preventDefault();
    // Clamp to the total when finite; otherwise to the drawn content width, so a
    // group with an indefinite child (broken/image/loop) is still scrubbable.
    const maxMs = total != null ? total : contentMs;
    const canvas = e.currentTarget;             // .tl-canvas
    const rect = canvas.getBoundingClientRect();
    let ms = 0;
    const move = (ev) => {
      const x = Math.max(0, ev.clientX - rect.left);
      ms = Math.min(maxMs, Math.max(0, pxToMs(x, pxPerSec)));
    };
    move(e);
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
      postCmd("seek_cue", { cue_id: group.id, position_ms: Math.round(ms) });
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
  };
  return html`<div class="timeline">
    <div class="tl-toolbar">
      <span class="tl-title">${group.number} · ${group.name || S.tab_timeline}</span>
      <button title=${S.tl_zoom_out} onClick=${() => setZoom(zoom / 1.5)}>−</button>
      <button title=${S.tl_zoom_in} onClick=${() => setZoom(zoom * 1.5)}>+</button>
    </div>
    <div class="tl-scroll">
      <div class="tl-canvas" style=${`width:${widthPx}px`} onPointerDown=${onRulerDown}>
        <${Ruler} pxPerSec=${pxPerSec} widthPx=${widthPx} />
        <div class="tl-tracks">
          ${children.map((ch) => html`<${Track} cue=${ch} st=${st} pxPerSec=${pxPerSec} siblings=${children} />`)}
        </div>
        ${playheadPx != null
          ? html`<div class="tl-playhead" style=${`left:${playheadPx}px`}></div>` : null}
      </div>
    </div>
  </div>`;
}
