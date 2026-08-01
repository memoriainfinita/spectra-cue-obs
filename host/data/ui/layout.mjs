// SPDX-License-Identifier: GPL-3.0
// Pure layout persistence + size clamps: no Preact, no DOM, node-testable.

export const LAYOUT_KEY = "spectra.layout";
export const LAYOUT_DEFAULTS = {
  bottomHeight: 220, bottomHidden: false,
  buttonsWidth: 360, buttonsHidden: false,
  sidebarWidth: 240, sidebarHidden: false,
  waveformStereo: false,
  // Which inspector sections are open. Behavior starts collapsed: it holds the
  // fields you set once and forget. Persisted, or collapsing it would be undone
  // by the next repaint.
  inspectorSections: { identity: true, type: true, timing: true, behavior: false, buttons: true },
};

const BOTTOM_MIN = 120, BOTTOM_MAX = 500;
const BTN_MIN = 240, BTN_MAX = 900;
const SIDEBAR_MIN = 180, SIDEBAR_MAX = 480;

export function clampSidebarWidth(w) {
  const v = Number.isFinite(w) ? w : LAYOUT_DEFAULTS.sidebarWidth;
  return Math.max(SIDEBAR_MIN, Math.min(SIDEBAR_MAX, v));
}

// Absolute min/max only (M1): unlike the inspector, this does not reserve
// CUELIST_MIN against the window, so at extreme widths the cue list can be
// squeezed. Accepted for v1; the smoke test exercises real resizing.
export function clampButtonsWidth(w) {
  const v = Number.isFinite(w) ? w : LAYOUT_DEFAULTS.buttonsWidth;
  return Math.max(BTN_MIN, Math.min(BTN_MAX, v));
}

export function clampBottomHeight(h) {
  const v = Number.isFinite(h) ? h : LAYOUT_DEFAULTS.bottomHeight;
  return Math.max(BOTTOM_MIN, Math.min(BOTTOM_MAX, v));
}

// Only known sections survive, and only as booleans: the value comes from
// localStorage, which anything can write.
export function clampInspectorSections(o) {
  const src = o && typeof o === "object" ? o : {};
  const out = {};
  for (const [k, def] of Object.entries(LAYOUT_DEFAULTS.inspectorSections))
    out[k] = typeof src[k] === "boolean" ? src[k] : def;
  return out;
}

export function parseLayout(raw) {
  let o = {};
  if (raw) { try { o = JSON.parse(raw) || {}; } catch { o = {}; } }
  return {
    bottomHeight: clampBottomHeight(o.bottomHeight),
    bottomHidden: o.bottomHidden === true,
    buttonsWidth: clampButtonsWidth(o.buttonsWidth),
    buttonsHidden: o.buttonsHidden === true,
    sidebarWidth: clampSidebarWidth(o.sidebarWidth),
    sidebarHidden: o.sidebarHidden === true,
    waveformStereo: o.waveformStereo === true,
    inspectorSections: clampInspectorSections(o.inspectorSections),
  };
}

export function serializeLayout(l) {
  return JSON.stringify({
    bottomHeight: l.bottomHeight, bottomHidden: l.bottomHidden,
    buttonsWidth: l.buttonsWidth, buttonsHidden: l.buttonsHidden,
    sidebarWidth: l.sidebarWidth, sidebarHidden: l.sidebarHidden,
    waveformStereo: l.waveformStereo,
    inspectorSections: l.inspectorSections,
  });
}

// Qué pestaña del panel inferior mostrar. Todo aquí es contextual a la cue
// seleccionada; la configuración global vive en el diálogo de ajustes. Honra la
// pestaña elegida y cae a "inspector" cuando no tiene contexto (timeline sin
// grupo, waveform sin media).
export function resolveBottomTab(chosen, canTimeline, canWaveform, canWarp) {
  if (chosen === "timeline") return canTimeline ? "timeline" : "inspector";
  if (chosen === "waveform") return canWaveform ? "waveform" : "inspector";
  if (chosen === "warp") return canWarp ? "warp" : "inspector";
  return "inspector";
}
