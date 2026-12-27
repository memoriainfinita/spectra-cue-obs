// SPDX-License-Identifier: GPL-3.0
// Pure cue-selection model: no Preact, no DOM, no knowledge of the show tree.
// The caller passes the ids in visible order; this file only manipulates sets.
//
// The anchor is the cue the playhead sits on and the one the inspector, the
// waveform and the warp editor read, so it is always a member and the set is
// never empty while anything is selected.

export function emptySelection() {
  return { anchor: null, ids: [] };
}

export function selectOne(sel, id) {
  return { anchor: id, ids: [id] };
}

export function toggleOne(sel, id) {
  if (sel.ids.includes(id)) {
    const ids = sel.ids.filter((x) => x !== id);
    if (ids.length === 0) return sel;   // never leave the panel with no cue
    return { anchor: ids[ids.length - 1], ids };
  }
  return { anchor: id, ids: [...sel.ids, id] };
}

export function selectRange(sel, visibleIds, id) {
  const from = visibleIds.indexOf(sel.anchor);
  const to = visibleIds.indexOf(id);
  if (from < 0 || to < 0) return selectOne(sel, id);
  const [lo, hi] = from <= to ? [from, to] : [to, from];
  // The anchor stays where it was: shift-clicking again must redraw the range
  // from the same end, not from wherever the last click landed.
  return { anchor: sel.anchor, ids: visibleIds.slice(lo, hi + 1) };
}

export function isSelected(sel, id) {
  return sel.ids.includes(id);
}

// A group carries its children, so a list holding both is incoherent. Ctrl-click
// and Ctrl+A can build one, so the panel normalises what it sends; the same rule
// runs in the bridge for every other caller.
// descendantsOf(id) returns the ids hanging off id, not including it.
export function normalize(sel, descendantsOf) {
  const owned = new Set();
  for (const id of sel.ids) for (const d of descendantsOf(id)) owned.add(d);
  const ids = sel.ids.filter((id) => !owned.has(id));
  if (ids.length === 0) return emptySelection();
  return { anchor: ids.includes(sel.anchor) ? sel.anchor : ids[0], ids };
}

// show_edited arrives with no id and the panel answers with a full resync, so
// there is no delta to apply: the set is intersected with what the new snapshot
// actually holds. Without this, a cue deleted from the other panel stays in the
// set and the next command sends a ghost id to the host.
//
// existingIds must be EVERY id in the list, collapsed groups included. Passing
// only the visible ones would drop a selected cue the moment its group folds.
export function reconcile(sel, existingIds) {
  const alive = new Set(existingIds);
  const ids = sel.ids.filter((id) => alive.has(id));
  if (ids.length === 0) return emptySelection();
  return { anchor: ids.includes(sel.anchor) ? sel.anchor : ids[0], ids };
}

// The end of the range a shift-arrow step walks from. The anchor stays put by
// design, so stepping from it would redraw the same two-cue range on every
// press; the free end is whichever one the anchor is not.
export function movingEnd(sel) {
  if (sel.ids.length === 0) return null;
  const last = sel.ids[sel.ids.length - 1];
  return sel.anchor === last ? sel.ids[0] : last;
}

// Only an advance collapses. A select is someone moving the standby cue --
// possibly on another panel -- and must not touch this panel's working set.
export function onPlayheadMoved(sel, cueId, cause) {
  if (cause !== "advance") return sel;
  return selectOne(sel, cueId);
}
