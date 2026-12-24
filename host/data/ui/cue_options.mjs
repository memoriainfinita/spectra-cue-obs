// SPDX-License-Identifier: GPL-3.0
// Every cue of the show as dropdown options, for the bindings that name one.
// Pure: no DOM.
export function cueOptions(show) {
  const out = [];
  const walk = (cues) => {
    for (const c of cues || []) {
      out.push({ value: c.id, label: [c.number, c.name].filter(Boolean).join(" ") || c.id });
      walk(c.children);
    }
  };
  for (const l of (show && show.lists) || []) walk(l.cues);
  // Cues owned by a button live in their set, not in any list.
  for (const s of (show && show.button_sets) || [])
    walk((s.layout || []).map((slot) => slot.cue).filter(Boolean));
  return out;
}

// The same, keeping a stored id that names no cue any more visible instead of
// blank.
export function cueOptionsWith(show, id, missing) {
  const opts = cueOptions(show);
  return !id || opts.some((o) => o.value === id)
    ? opts : [{ value: id, label: id + " " + missing }, ...opts];
}
