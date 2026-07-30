// SPDX-License-Identifier: GPL-3.0
// Pure map from a cue to a base-type icon key, plus the inline SVG dictionary.
// No Preact, no DOM. Base type only; groups win by group_mode. A cue-type may
// one day declare its own icon via its descriptor (descriptors[type].icon) —
// that override is honored here so the UI needs no change when it arrives.

const KNOWN = new Set(["audio", "video", "image", "control", "obs", "osc", "midi", "http"]);

// obs cues carry their verb in params.action; show it where an icon exists.
const OBS_ACTION_ICON = {
  set_scene: "obs_scene", transition: "obs_scene",
  show_source: "obs_show", hide_source: "obs_hide",
  mute: "obs_mute", unmute: "obs_mute",
};

export function iconForCue(cue, descriptors = {}) {
  const desc = descriptors[cue.type];
  if (desc && desc.icon) return desc.icon;
  if (cue.group_mode && cue.group_mode !== "none") return "group";
  if (cue.type === "obs") {
    const key = OBS_ACTION_ICON[(cue.params || {}).action];
    return key && ICONS[key] ? key : "obs";
  }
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
  obs: svg('<path d="M12 2a10 10 0 1 0 10 10"/><path d="M12 6v6l4 2"/>'),
  obs_scene: svg('<rect width="18" height="18" x="3" y="3" rx="2"/><path d="M3 9h18"/><path d="M9 21V9"/>'),
  obs_show: svg('<path d="M2 12s3-7 10-7 10 7 10 7-3 7-10 7-10-7-10-7Z"/><circle cx="12" cy="12" r="3"/>'),
  obs_hide: svg('<path d="M9.88 9.88a3 3 0 1 0 4.24 4.24"/>' +
                '<path d="M10.73 5.08A10.43 10.43 0 0 1 12 5c7 0 10 7 10 7a13.16 13.16 0 0 1-1.67 2.68"/>' +
                '<path d="M6.61 6.61A13.526 13.526 0 0 0 2 12s3 7 10 7a9.74 9.74 0 0 0 5.39-1.61"/>' +
                '<line x1="2" x2="22" y1="2" y2="22"/>'),
  obs_mute: svg('<polygon points="11 5 6 9 2 9 2 15 6 15 11 19 11 5"/>' +
                '<line x1="22" x2="16" y1="9" y2="15"/><line x1="16" x2="22" y1="9" y2="15"/>'),
  osc: svg('<path d="M4.9 19.1C1 15.2 1 8.8 4.9 4.9"/>' +
           '<path d="M7.8 16.2c-2.3-2.3-2.3-6.1 0-8.5"/>' +
           '<circle cx="12" cy="12" r="2"/>' +
           '<path d="M16.2 7.8c2.3 2.3 2.3 6.1 0 8.5"/>' +
           '<path d="M19.1 4.9C23 8.8 23 15.1 19.1 19"/>'),
  midi: svg('<circle cx="12" cy="12" r="10"/><circle cx="12" cy="17" r="1"/>' +
            '<circle cx="7" cy="12" r="1"/><circle cx="17" cy="12" r="1"/>' +
            '<circle cx="8.5" cy="8.5" r="1"/><circle cx="15.5" cy="8.5" r="1"/>'),
  http: svg('<circle cx="12" cy="12" r="10"/><path d="M2 12h20"/>' +
            '<path d="M12 2a15.3 15.3 0 0 1 4 10 15.3 15.3 0 0 1-4 10 15.3 15.3 0 0 1-4-10 15.3 15.3 0 0 1 4-10z"/>'),
};
