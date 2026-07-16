// SPDX-License-Identifier: GPL-3.0
// Pure layout logic for the Action Buttons panel. No DOM, no network.

const sameCell = (s, p, r, c) => s.page === p && s.row === r && s.col === c;

export function slotAt(layout, page, row, col) {
  return layout.find((s) => sameCell(s, page, row, col)) || null;
}

export function buttonsOnPage(layout, page) {
  return layout.filter((s) => s.page === page);
}

function without(layout, p, r, c) {
  return layout.filter((s) => !sameCell(s, p, r, c));
}

export function computeAssign(layout, page, row, col, cueRef) {
  return [...without(layout, page, row, col), { page, row, col, key: "", cue_ref: cueRef }];
}

export function computeMove(layout, from, to) {
  const src = slotAt(layout, from.page, from.row, from.col);
  if (!src) return layout;
  const dst = slotAt(layout, to.page, to.row, to.col);
  let next = without(without(layout, from.page, from.row, from.col), to.page, to.row, to.col);
  next = [...next, { ...src, page: to.page, row: to.row, col: to.col }];
  if (dst) next = [...next, { ...dst, page: from.page, row: from.row, col: from.col }];
  return next;
}

export function computeSetKey(layout, page, row, col, key) {
  return layout.map((s) => {
    if (sameCell(s, page, row, col)) return { ...s, key };
    if (key && s.key === key) return { ...s, key: "" };
    return s;
  });
}

export function activeSet(show, activeSetId) {
  const sets = (show && show.button_sets) || [];
  return sets.find((s) => s.id === activeSetId) || sets[0] || null;
}

export function resolveButtonCue(show, slot) {
  if (!slot) return null;
  if (slot.cue) return slot.cue;
  if (slot.cue_ref) {
    for (const l of show.lists || []) {
      const hit = findInTree(l.cues || [], slot.cue_ref);
      if (hit) return hit;
    }
  }
  return null;
}

function findInTree(cues, id) {
  for (const c of cues) {
    if (c.id === id) return c;
    const hit = findInTree(c.children || [], id);
    if (hit) return hit;
  }
  return null;
}
