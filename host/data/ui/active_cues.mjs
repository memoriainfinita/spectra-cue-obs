// SPDX-License-Identifier: GPL-3.0
// Pure flatten of running cues for the Active Cues sidebar tab: no Preact, no DOM.

export function flattenActive(show, live) {
  const rows = [];
  // depth = number of live ancestors: a live child nests under a live parent,
  // but a child triggered directly (parent group stopped) still shows, at the
  // depth of its nearest live ancestor (0 if none).
  const walk = (cues, depth) => {
    for (const c of cues) {
      const isLive = !!live[c.id];
      if (isLive) rows.push({ cue: c, depth, listId: undefined,
                              vamping: !!(live[c.id] && live[c.id].vamping) });
      if (c.children && c.children.length) walk(c.children, isLive ? depth + 1 : depth);
    }
  };
  for (const l of (show.lists || [])) {
    const start = rows.length;
    walk(l.cues || [], 0);
    for (let i = start; i < rows.length; i++) rows[i].listId = l.id;
  }
  for (const set of (show.button_sets || [])) {
    for (const slot of (set.layout || [])) {
      if (slot.cue && live[slot.cue.id]) rows.push({ cue: slot.cue, depth: 0, listId: null });
    }
  }
  return rows;
}

export function listOfCue(show, id) {
  for (const l of (show.lists || [])) {
    const walk = (cues) => {
      for (const c of cues) {
        if (c.id === id) return true;
        if (walk(c.children || [])) return true;
      }
      return false;
    };
    if (walk(l.cues || [])) return l.id;
  }
  return null;
}
