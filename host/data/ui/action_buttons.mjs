// SPDX-License-Identifier: GPL-3.0
// Pure layout logic for the Action Buttons panel. No DOM, no network.

const sameCell = (s, p, r, c) => s.page === p && s.row === r && s.col === c;

export function slotAt(layout, page, row, col) {
  return layout.find((s) => sameCell(s, page, row, col)) || null;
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
