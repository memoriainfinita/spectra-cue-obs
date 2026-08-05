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
  // Capabilities are exercised on demand, not in activate: a failure here would
  // break every other probe that only cares about the lifecycle.
  window.__probeCaps = { events: [], errors: [], httpReplies: [],
                         // Product state, not fixture state: with no
                         // capability support this is false, and the
                         // probe says so instead of passing on a global
                         // the fixture itself defined.
                         hasCapability: typeof ctx.capability === "function" };
  // One listener, minted once: calling this twice would be two listeners and
  // every injected message would arrive twice, which is correct behaviour and
  // useless to measure.
  window.__probeListen = async () => {
    const caps = window.__probeCaps;
    const { ref } = await ctx.capability("midi").listen({}, (p) => caps.events.push(p));
    caps.ref = ref;
  };
  window.__probeRun = async () => {
    const caps = window.__probeCaps;
    const store = ctx.capability("store");
    const midi = ctx.capability("midi");
    const before = await store.get();
    await store.set({ data: { runs: (before.runs || 0) + 1 } });
    caps.store = await store.get();
    caps.scenes = (await ctx.capability("obs").enumerate()).scenes;
    caps.ports = (await midi.ports()).ports;
    try { await midi.send({ port: "Fixture Port", bytes: [999] }); }
    catch (e) { caps.errors.push(String(e.message || e)); }
    await midi.send({ port: "Fixture Port", bytes: [144, 60, 64] });
  };
  window.__probeHttp = async () => {
    await ctx.capability("http").request({ url: "http://fixture/hook" },
                                         (p) => window.__probeCaps.httpReplies.push(p));
  };
  window.__probeCloseListener = async () => {
    await ctx.capability("midi").close({ ref: window.__probeCaps.ref });
  };
  // Registered, so the host clears it: if deactivate left it running, the tick
  // count would keep rising after the plugin is off.
  ctx.registerInterval(setInterval(() => { window.__probeTicks++; }, 50));
}

export function deactivate() {
  window.__probeDeactivations = (window.__probeDeactivations || 0) + 1;
}
