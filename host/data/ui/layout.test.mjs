// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { LAYOUT_DEFAULTS, clampBottomHeight, clampButtonsWidth, clampSidebarWidth, parseLayout, serializeLayout, resolveBottomTab } from "./layout.mjs";

test("clampBottomHeight: clamp 120..500", () => {
  assert.equal(clampBottomHeight(10), 120);
  assert.equal(clampBottomHeight(9999), 500);
  assert.equal(clampBottomHeight(300), 300);
});
test("parseLayout: null/garbage returns defaults", () => {
  assert.deepEqual(parseLayout(null), LAYOUT_DEFAULTS);
  assert.deepEqual(parseLayout("not json"), LAYOUT_DEFAULTS);
});
test("parseLayout: partial object fills + clamps", () => {
  const l = parseLayout(JSON.stringify({ bottomHeight: 9999, bottomHidden: true }));
  assert.equal(l.bottomHeight, 500);
  assert.equal(l.bottomHidden, true);
  assert.equal(l.buttonsWidth, LAYOUT_DEFAULTS.buttonsWidth);
});
test("parseLayout: ignora claves viejas del inspector sin romper", () => {
  const l = parseLayout(JSON.stringify({ inspectorWidth: 999, inspectorHidden: true, bottomHeight: 300 }));
  assert.equal(l.bottomHeight, 300);
  assert.equal("inspectorWidth" in l, false);
  assert.equal("inspectorHidden" in l, false);
});
test("serializeLayout round-trips through parseLayout", () => {
  const l = { bottomHeight: 300, bottomHidden: false, buttonsWidth: 360, buttonsHidden: false,
              sidebarWidth: 240, sidebarHidden: false, waveformStereo: true,
              inspectorSections: { identity: true, type: false, timing: true,
                                   behavior: true, buttons: false } };
  assert.deepEqual(parseLayout(serializeLayout(l)), l);
});
test("layout carries waveformStereo, default false", () => {
  assert.equal(parseLayout(null).waveformStereo, false);
  const l = parseLayout(JSON.stringify({ waveformStereo: true }));
  assert.equal(l.waveformStereo, true);
});
test("layout carries sidebar width and hidden with defaults", () => {
  const d = parseLayout(null);
  assert.equal(d.sidebarWidth, 240);
  assert.equal(d.sidebarHidden, false);
  assert.equal(clampSidebarWidth(50), 180);
  assert.equal(clampSidebarWidth(2000), 480);
  assert.equal(clampSidebarWidth(300), 300);
});
test("parseLayout: sidebarHidden true survives", () => {
  const l = parseLayout(JSON.stringify({ sidebarHidden: true, sidebarWidth: 400 }));
  assert.equal(l.sidebarHidden, true);
  assert.equal(l.sidebarWidth, 400);
});
test("layout carries Action Buttons width and hidden with defaults", () => {
  const d = parseLayout(null);
  assert.equal(d.buttonsWidth, 360);
  assert.equal(d.buttonsHidden, false);
  assert.equal(clampButtonsWidth(50), 240);
  assert.equal(clampButtonsWidth(2000), 900);
});
test("resolveBottomTab: honra la pestaña elegida", () => {
  assert.equal(resolveBottomTab("inspector", true), "inspector");
  assert.equal(resolveBottomTab("timeline", true), "timeline");
});
test("resolveBottomTab: timeline sin contexto cae a inspector", () => {
  assert.equal(resolveBottomTab("timeline", false), "inspector");
});
test("resolveBottomTab: valor desconocido cae a inspector", () => {
  assert.equal(resolveBottomTab("", true), "inspector");
  assert.equal(resolveBottomTab(undefined, false), "inspector");
});
test("resolveBottomTab: waveform honored when available, else inspector", () => {
  assert.equal(resolveBottomTab("waveform", false, true), "waveform");
  assert.equal(resolveBottomTab("waveform", false, false), "inspector");
  assert.equal(resolveBottomTab("timeline", true, false), "timeline");
  assert.equal(resolveBottomTab("buses", false, false), "inspector");
  assert.equal(resolveBottomTab("inspector", false, false), "inspector");
});
test("resolveBottomTab: warp honored when available, else inspector", () => {
  assert.equal(resolveBottomTab("warp", false, false, true), "warp");
  assert.equal(resolveBottomTab("warp", false, false, false), "inspector");
});
test("resolveBottomTab: las pestañas de configuración ya no viven aquí", () => {
  for (const tab of ["buses", "osc", "http", "midi", "feedback", "control"])
    assert.equal(resolveBottomTab(tab, false, false, false), "inspector");
});
test("parseLayout: secciones del inspector por defecto, behavior plegado", () => {
  const l = parseLayout(null);
  assert.deepEqual(l.inspectorSections,
    { identity: true, type: true, timing: true, behavior: false, buttons: true });
});

test("parseLayout: respeta las secciones guardadas y descarta claves desconocidas", () => {
  const raw = JSON.stringify({ inspectorSections: { timing: false, behavior: true, nope: true } });
  const l = parseLayout(raw);
  assert.equal(l.inspectorSections.timing, false);
  assert.equal(l.inspectorSections.behavior, true);
  assert.equal(l.inspectorSections.identity, true);   // ausente -> default
  assert.equal("nope" in l.inspectorSections, false);
});

test("parseLayout: un valor no booleano cae al default de esa sección", () => {
  const raw = JSON.stringify({ inspectorSections: { timing: "yes", behavior: 1 } });
  const l = parseLayout(raw);
  assert.equal(l.inspectorSections.timing, true);
  assert.equal(l.inspectorSections.behavior, false);
});

test("serializeLayout: las secciones sobreviven al round-trip", () => {
  const l = parseLayout(null);
  l.inspectorSections.behavior = true;
  l.inspectorSections.timing = false;
  const back = parseLayout(serializeLayout(l));
  assert.equal(back.inspectorSections.behavior, true);
  assert.equal(back.inspectorSections.timing, false);
});
