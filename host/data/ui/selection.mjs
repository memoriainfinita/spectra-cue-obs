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
