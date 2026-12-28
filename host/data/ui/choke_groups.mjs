// SPDX-License-Identifier: GPL-3.0
// Choke group options for the inspector. The model keeps an integer where 0
// means "no group"; this turns that into something pickable: the groups already
// in use, plus one free slot so a new group never needs typing a number.
//
// Labels are not built here: the caller owns the strings.

function collect(cues, out) {
  for (const c of cues || []) {
    const g = Number(c && c.choke_group);
    if (Number.isFinite(g) && g > 0) out.add(g);
    collect(c && c.children, out);
  }
}

export function chokeOptions(show, current) {
  const used = new Set();
  for (const list of (show && show.lists) || []) collect(list.cues, used);
  // A cue owned by an Action Button is in no list, and it chokes like the rest.
  for (const set of (show && show.button_sets) || [])
    collect((set.layout || []).map((slot) => slot.cue), used);
  const cur = Number(current);
  if (Number.isFinite(cur) && cur > 0) used.add(cur);
  const groups = [...used].sort((a, b) => a - b);
  const next = groups.length ? groups[groups.length - 1] + 1 : 1;
  return [
    { value: 0, kind: "none" },
    ...groups.map((value) => ({ value, kind: "group" })),
    { value: next, kind: "new" },
  ];
}
