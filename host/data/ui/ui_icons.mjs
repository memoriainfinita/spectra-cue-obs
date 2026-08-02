// SPDX-License-Identifier: GPL-3.0
// Interface icons: actions (play, stop, remove) and row states (running,
// paused, broken). Deliberately separate from cue_icons.mjs, which is the
// catalogue of cue *types*: the two have different lifecycles, and a state
// marker is not a cue type.
//
// Unlike cue_icons.mjs this exports a function rather than fixed strings,
// because the same icon is drawn at three sizes: 12 in the status column,
// 14 in the row and Active Cues buttons, 16 next to normal text.
//
// The svg carries aria-hidden: every button that uses one already has a title
// from strings.json, and announcing both would read the control twice.

const PATHS = {
  play: '<polygon points="6 3 20 12 6 21 6 3"/>',
  pause: '<rect x="6" y="4" width="4" height="16" rx="1"/>' +
         '<rect x="14" y="4" width="4" height="16" rx="1"/>',
  stop: '<rect x="5" y="5" width="14" height="14" rx="2"/>',
  // Devamp: leave the loop and run to the end -- skip-forward, not a loop glyph.
  devamp: '<polygon points="5 4 15 12 5 20 5 4"/><line x1="19" x2="19" y1="5" y2="19"/>',
  remove: '<line x1="18" x2="6" y1="6" y2="18"/><line x1="6" x2="18" y1="6" y2="18"/>',
  collapsed: '<polyline points="9 18 15 12 9 6"/>',
  expanded: '<polyline points="6 9 12 15 18 9"/>',
  caret: '<polyline points="6 9 12 15 18 9"/>',
  // Row states, in the order rowMarkers emits them.
  playhead: '<polygon points="6 3 20 12 6 21 6 3"/>',
  running: '<circle cx="12" cy="12" r="7" fill="currentColor" stroke="none"/>',
  paused: '<rect x="6" y="4" width="4" height="16" rx="1"/>' +
          '<rect x="14" y="4" width="4" height="16" rx="1"/>',
  broken: '<path d="M12 9v4"/><path d="M12 17h.01"/>' +
          '<path d="M10.29 3.86 1.82 18a2 2 0 0 0 1.71 3h16.94a2 2 0 0 0 1.71-3L13.71 3.86' +
          'a2 2 0 0 0-3.42 0z"/>',
  disarmed: '<circle cx="12" cy="12" r="8"/><line x1="6" x2="18" y1="18" y2="6"/>',
};

export const UI_ICON_KEYS = Object.keys(PATHS);

export function icon(key, size = 14) {
  const inner = PATHS[key];
  if (!inner) return "";
  return `<svg viewBox="0 0 24 24" width="${size}" height="${size}" fill="none" ` +
    `stroke="currentColor" stroke-width="2" stroke-linecap="round" ` +
    `stroke-linejoin="round" aria-hidden="true">${inner}</svg>`;
}
