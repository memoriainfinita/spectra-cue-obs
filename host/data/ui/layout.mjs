// SPDX-License-Identifier: GPL-3.0
// Pure layout persistence + size clamps: no Preact, no DOM, node-testable.

export const LAYOUT_KEY = "spectra.layout";
export const LAYOUT_DEFAULTS = {
  inspectorWidth: 320, bottomHeight: 220, inspectorHidden: false, bottomHidden: false,
};

const INSP_MIN = 220, INSP_MAX = 600, CUELIST_MIN = 320;
const BOTTOM_MIN = 120, BOTTOM_MAX = 500;

// Absolute clamp always; if windowWidth is given, also keep CUELIST_MIN free
// for the cue list (but never below the absolute minimum).
export function clampInspectorWidth(w, windowWidth) {
  let v = Number.isFinite(w) ? w : LAYOUT_DEFAULTS.inspectorWidth;
  v = Math.max(INSP_MIN, Math.min(INSP_MAX, v));
  if (Number.isFinite(windowWidth))
    v = Math.min(v, Math.max(INSP_MIN, windowWidth - CUELIST_MIN));
  return v;
}

export function clampBottomHeight(h) {
  const v = Number.isFinite(h) ? h : LAYOUT_DEFAULTS.bottomHeight;
  return Math.max(BOTTOM_MIN, Math.min(BOTTOM_MAX, v));
}

export function parseLayout(raw) {
  let o = {};
  if (raw) { try { o = JSON.parse(raw) || {}; } catch { o = {}; } }
  return {
    inspectorWidth: clampInspectorWidth(o.inspectorWidth),
    bottomHeight: clampBottomHeight(o.bottomHeight),
    inspectorHidden: o.inspectorHidden === true,
    bottomHidden: o.bottomHidden === true,
  };
}

export function serializeLayout(l) {
  return JSON.stringify({
    inspectorWidth: l.inspectorWidth, bottomHeight: l.bottomHeight,
    inspectorHidden: l.inspectorHidden, bottomHidden: l.bottomHidden,
  });
}
