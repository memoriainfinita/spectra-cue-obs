// SPDX-License-Identifier: GPL-3.0
// Pure geometry for the timeline editor: no Preact, node-testable.

// Nearest timeline-group ancestor of selectedId, inclusive. Returns the cue
// or null. Anchoring to the ancestor (not the raw selection) keeps the editor
// open when a child block is clicked (spec 3c-3 §1, H1).
export function anchoredGroup(show, selectedId) {
  if (!show || !selectedId) return null;
  for (const list of show.lists) {
    const path = [];
    const walk = (cues) => {
      for (const c of cues) {
        path.push(c);
        if (c.id === selectedId) return true;
        if (c.children && c.children.length && walk(c.children)) return true;
        path.pop();
      }
      return false;
    };
    if (walk(list.cues)) {
      for (let i = path.length - 1; i >= 0; i--)
        if (path[i].group_mode === "timeline") return path[i];
      return null;
    }
  }
  return null;
}

// First timeline group in document (pre-order) order whose id is live. The
// playback fallback for the panel context: keeps a playing group visible
// after a transport GO advances the selection past it (spec 3c-3 §1).
export function liveTimelineGroup(show, liveIds) {
  if (!show || !liveIds || !liveIds.length) return null;
  const live = new Set(liveIds);
  let found = null;
  const walk = (cues) => {
    for (const c of cues) {
      if (c.group_mode === "timeline" && live.has(c.id)) { found = c; return true; }
      if (c.children && c.children.length && walk(c.children)) return true;
    }
    return false;
  };
  for (const list of show.lists) if (walk(list.cues)) break;
  return found;
}

// The timeline group in context: the selection's nearest timeline ancestor,
// else the first live timeline group. Selection wins over playback (spec §1).
export function timelineContext(show, selectedId, liveIds) {
  return anchoredGroup(show, selectedId) || liveTimelineGroup(show, liveIds);
}

export function msToPx(ms, pxPerSec) { return (ms / 1000) * pxPerSec; }
export function pxToMs(px, pxPerSec) { return (px / pxPerSec) * 1000; }

export function clampOffset(ms) { return ms < 0 ? 0 : ms; }

// natural = ms cap (media) or null (image / no cap). minMs keeps a grabbable width.
export function clampDuration(ms, natural, minMs = 100) {
  let v = ms < minMs ? minMs : ms;
  if (natural != null && v > natural) v = natural;
  return v;
}

// Snap to 0 or the nearest edge within tolMs. edges are in ms.
export function snap(ms, edges, tolMs, enabled) {
  if (!enabled) return ms;
  let best = ms, bestD = tolMs;
  for (const e of [0, ...edges]) {
    const d = Math.abs(ms - e);
    if (d <= bestD) { best = e; bestD = d; }
  }
  return best;
}
