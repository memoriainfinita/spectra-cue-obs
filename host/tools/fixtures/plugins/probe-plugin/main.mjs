// SPDX-License-Identifier: GPL-3.0
// Fixture for the offline probe. It writes to window on purpose: those globals
// are the probe's instrument. A product plugin has no business doing this.
export function activate(ctx) {
  window.__probeActivations = (window.__probeActivations || 0) + 1;
  window.__probeTicks = 0;
  ctx.notice("probe plugin active", "info");
  ctx.addCommand({ id: "clear", label: "Clear", run: () => { window.__probeTicks = 0; } });
  ctx.addView({ id: "monitor", label: "Monitor", slot: "sidebar", render: () => null });
  ctx.onEvent((ev) => { window.__probeLastEvent = ev.type; });
  // Registered, so the host clears it: if deactivate left it running, the tick
  // count would keep rising after the plugin is off.
  ctx.registerInterval(setInterval(() => { window.__probeTicks++; }, 50));
}

export function deactivate() {
  window.__probeDeactivations = (window.__probeDeactivations || 0) + 1;
}
