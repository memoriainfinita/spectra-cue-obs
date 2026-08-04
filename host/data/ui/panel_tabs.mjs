// SPDX-License-Identifier: GPL-3.0
// Which tabs exist and which one is showing, for the sidebar and for the bottom
// panel. Pure: no DOM, no Preact.
//
// Both lists are now "the fixed ones plus whatever plugins registered", and both
// need the same fallback: a plugin can be switched off while its tab is the one
// on screen, from this panel or from another one, and the answer cannot be an
// empty body. Keeping the pair here rather than one in layout.mjs and the other
// inlined in sidebar.js is the point of the module.

export const BOTTOM_DEFAULT = "inspector";
export const SIDEBAR_DEFAULT = "lists";

const list = (v) => (Array.isArray(v) ? v : []);

// caps: { timeline, waveform, warp } -- context the selected cue does or does
// not give. pluginKeys: qualified contribution keys, in registry order.
export function bottomTabIds(caps, pluginKeys) {
  const c = caps && typeof caps === "object" ? caps : {};
  const ids = [BOTTOM_DEFAULT];
  if (c.timeline) ids.push("timeline");
  if (c.waveform) ids.push("waveform");
  if (c.warp) ids.push("warp");
  return ids.concat(list(pluginKeys));
}

export function sidebarTabIds(pluginKeys) {
  return [SIDEBAR_DEFAULT, "active", "log"].concat(list(pluginKeys));
}

export function resolveBottomTab(chosen, ids) {
  return list(ids).includes(chosen) ? chosen : BOTTOM_DEFAULT;
}

export function resolveSidebarTab(chosen, ids) {
  return list(ids).includes(chosen) ? chosen : SIDEBAR_DEFAULT;
}
