// SPDX-License-Identifier: GPL-3.0
// Pure layout persistence + size clamps: no Preact, no DOM, node-testable.

export const LAYOUT_KEY = "spectra.layout";
export const LAYOUT_DEFAULTS = {
  inspectorWidth: 320, bottomHeight: 220, inspectorHidden: false, bottomHidden: false,
  buttonsWidth: 360, buttonsHidden: false,
};

const INSP_MIN = 220, INSP_MAX = 600, CUELIST_MIN = 320;
const BOTTOM_MIN = 120, BOTTOM_MAX = 500;
const BTN_MIN = 240, BTN_MAX = 900;

// Absolute min/max only (M1): unlike the inspector, this does not reserve
// CUELIST_MIN against the window, so at extreme widths the cue list can be
// squeezed. Accepted for v1; the smoke test exercises real resizing.
export function clampButtonsWidth(w) {
  const v = Number.isFinite(w) ? w : LAYOUT_DEFAULTS.buttonsWidth;
  return Math.max(BTN_MIN, Math.min(BTN_MAX, v));
}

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
    buttonsWidth: clampButtonsWidth(o.buttonsWidth),
    buttonsHidden: o.buttonsHidden === true,
  };
}

export function serializeLayout(l) {
  return JSON.stringify({
    inspectorWidth: l.inspectorWidth, bottomHeight: l.bottomHeight,
    inspectorHidden: l.inspectorHidden, bottomHidden: l.bottomHidden,
    buttonsWidth: l.buttonsWidth, buttonsHidden: l.buttonsHidden,
  });
}

// Qué pestaña del panel inferior mostrar. Honra la elegida; cae a "inspector"
// cuando se eligió "timeline" pero no hay grupo timeline en contexto.
export function resolveBottomTab(chosen, canTimeline) {
  if (chosen === "timeline") return canTimeline ? "timeline" : "inspector";
  if (chosen === "buses") return "buses";
  return "inspector";
}
