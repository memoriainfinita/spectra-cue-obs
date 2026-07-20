// SPDX-License-Identifier: GPL-3.0
// Pure map from a cue to a base-type icon key, plus the inline SVG dictionary.
// No Preact, no DOM. Base type only; groups win by group_mode. A cue-type may
// one day declare its own icon via its descriptor (descriptors[type].icon) —
// that override is honored here so the UI needs no change when it arrives.

const KNOWN = new Set(["audio", "video", "image", "control"]);

export function iconForCue(cue, descriptors = {}) {
  const desc = descriptors[cue.type];
  if (desc && desc.icon) return desc.icon;
  if (cue.group_mode && cue.group_mode !== "none") return "group";
  if (KNOWN.has(cue.type)) return cue.type;
  return "unknown";
}

// 16px line icons, monochrome via currentColor. Lucide (ISC).
const svg = (inner) =>
  `<svg viewBox="0 0 24 24" width="16" height="16" fill="none" ` +
  `stroke="currentColor" stroke-width="2" stroke-linecap="round" ` +
  `stroke-linejoin="round">${inner}</svg>`;

export const ICONS = {
  audio: svg('<polygon points="11 5 6 9 2 9 2 15 6 15 11 19 11 5"/>' +
             '<path d="M15.54 8.46a5 5 0 0 1 0 7.07"/>' +
             '<path d="M19.07 4.93a10 10 0 0 1 0 14.14"/>'),
  video: svg('<rect width="18" height="18" x="3" y="3" rx="2"/>' +
             '<path d="M7 3v18"/><path d="M3 7.5h4"/><path d="M3 12h18"/>' +
             '<path d="M3 16.5h4"/><path d="M17 3v18"/><path d="M17 7.5h4"/>' +
             '<path d="M17 16.5h4"/>'),
  image: svg('<rect width="18" height="18" x="3" y="3" rx="2" ry="2"/>' +
             '<circle cx="9" cy="9" r="2"/>' +
             '<path d="m21 15-3.086-3.086a2 2 0 0 0-2.828 0L6 21"/>'),
  control: svg('<line x1="21" x2="14" y1="4" y2="4"/><line x1="10" x2="3" y1="4" y2="4"/>' +
               '<line x1="21" x2="12" y1="12" y2="12"/><line x1="8" x2="3" y1="12" y2="12"/>' +
               '<line x1="21" x2="16" y1="20" y2="20"/><line x1="12" x2="3" y1="20" y2="20"/>' +
               '<line x1="14" x2="14" y1="2" y2="6"/><line x1="8" x2="8" y1="10" y2="14"/>' +
               '<line x1="16" x2="16" y1="18" y2="22"/>'),
  group: svg('<path d="M20 20a2 2 0 0 0 2-2V8a2 2 0 0 0-2-2h-7.9a2 2 0 0 1-1.69-.9' +
             'L9.6 3.9A2 2 0 0 0 7.93 3H4a2 2 0 0 0-2 2v13a2 2 0 0 0 2 2Z"/>'),
  unknown: svg('<circle cx="12" cy="12" r="10"/>'),
};
