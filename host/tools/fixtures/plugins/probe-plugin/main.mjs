// SPDX-License-Identifier: GPL-3.0
// Fixture for the offline probe. It writes to window on purpose: those globals
// are the probe's instrument. A product plugin has no business doing this.
export function activate(ctx) {
  window.__probeActivations = (window.__probeActivations || 0) + 1;
  window.__probeTicks = 0;
  ctx.notice("probe plugin active", "info");
  ctx.addCommand({ id: "clear", label: "Clear", run: () => { window.__probeTicks = 0; } });
  // Each view paints identifiable text: a view returning null cannot tell
  // "the slot works" from "the slot is empty".
  const { html } = ctx.ui;
  ctx.addView({ id: "monitor", label: "Monitor", slot: "sidebar",
                render: () => html`<div class="probe-sidebar-view">probe sidebar view</div>` });
  ctx.addView({ id: "meter", label: "Meter", slot: "bottom",
                render: () => html`<div class="probe-bottom-view">probe bottom view</div>` });
  ctx.addView({ id: "setup", label: "Setup", slot: "settings",
                render: () => html`<div class="probe-settings-view">probe settings view</div>` });
  ctx.onEvent((ev) => { window.__probeLastEvent = ev.type; });
  // Registered, so the host clears it: if deactivate left it running, the tick
  // count would keep rising after the plugin is off.
  ctx.registerInterval(setInterval(() => { window.__probeTicks++; }, 50));
}

export function deactivate() {
  window.__probeDeactivations = (window.__probeDeactivations || 0) + 1;
}
