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
  // --- Phase 5 capabilities. Additive: the phase 4 hooks above are what
  // probe_capabilities.py measures and must keep behaving identically.
  //
  // ctx.local is read here rather than in the probe because the probe can only
  // see what the plugin was given -- reading location.hostname from the page
  // would measure the browser, not the context.
  window.__probe5 = { local: ctx.local, udp: [], tcp: [], fs: [], proc: [],
                      errors: [], refs: {} };
  window.__probe5Udp = async () => {
    const p5 = window.__probe5;
    const { ref } = await ctx.capability("udp").listen({ port: 5568 },
                                                       (d) => p5.udp.push(d));
    p5.refs.udp = ref;
  };
  window.__probe5UdpBad = async () => {
    try { await ctx.capability("udp").send({ host: "h", port: 1, data: "not a list" }); }
    catch (e) { window.__probe5.errors.push(String(e.message || e)); }
  };
  window.__probe5UdpClose = async () => {
    await ctx.capability("udp").close({ ref: window.__probe5.refs.udp });
  };
  window.__probe5Tcp = async () => {
    const p5 = window.__probe5;
    const { ref } = await ctx.capability("tcp").connect({ host: "127.0.0.1", port: 7000 },
                                                        (d) => p5.tcp.push(d));
    p5.refs.tcp = ref;
  };
  window.__probe5FsList = async () => {
    window.__probe5.list = await ctx.capability("fs").list({ path: "/tmp" });
  };
  window.__probe5FsRead = async () => {
    const p5 = window.__probe5;
    // The call resolving with no data is half the point: a chunked read answers
    // on the ref, so anything in the return value would be the wrong shape.
    p5.readReturn = await ctx.capability("fs").read({ path: "/tmp/x" },
                                                    (d) => p5.fs.push(d));
  };
  window.__probe5Spawn = async () => {
    const p5 = window.__probe5;
    const { ref } = await ctx.capability("process").spawn({ program: "echo", args: ["hi"] },
                                                          (d) => p5.proc.push(d));
    p5.refs.proc = ref;
  };
  // --- Phase 5b: serial. Additive, like the block above.
  window.__probeSerial = { ports: null, events: [], refs: {}, errors: [] };
  window.__probeSerialList = async () => {
    window.__probeSerial.ports = await ctx.capability("serial").list({});
  };
  // Catches, because the probe calls this hook again after the plugin has been
  // deactivated: an uncaught rejection there would leave the probe with nothing
  // to read and the failure would look like silence.
  window.__probeSerialOpen = async () => {
    const ps = window.__probeSerial;
    try {
      const { ref } = await ctx.capability("serial").open(
        { path: "COM3", baud: 115200 }, (d) => ps.events.push(d));
      ps.refs.serial = ref;
    } catch (e) { ps.errors.push(String(e.message || e)); }
  };
  window.__probeSerialBad = async () => {
    try { await ctx.capability("serial").open({ path: "PhysicalDrive0" }, () => {}); }
    catch (e) { window.__probeSerial.errors.push(String(e.message || e)); }
  };
  window.__probeSerialClose = async () => {
    await ctx.capability("serial").close({ ref: window.__probeSerial.refs.serial });
  };

  // --- Phase 6: declarations and the store sugar. Additive again.
  //
  // hasDeclare is product state: with no phase 6 in the panel ctx.declareTrigger
  // is undefined and the probe reports that, instead of passing on a global the
  // fixture itself set.
  window.__probe6 = { hasDeclare: typeof ctx.declareTrigger === "function",
                      errors: [], store: null };
  window.__probe6Declare = async () => {
    await ctx.declareTrigger({
      id: "go-on-60",
      source: { kind: "midi_note", channel: 1, number: 60 },
      action: { kind: "transport", params: { op: "go" } },
    });
  };
  // Same id, different note: the host must overwrite rather than append, or two
  // panels running this plugin would fire twice per note.
  window.__probe6Redeclare = async () => {
    await ctx.declareTrigger({
      id: "go-on-60",
      source: { kind: "midi_note", channel: 1, number: 72 },
      action: { kind: "transport", params: { op: "go" } },
    });
  };
  window.__probe6DeclareBad = async () => {
    try {
      await ctx.declareTrigger({
        id: "bad-kind",
        source: { kind: "note", channel: 1, number: 60 },
        action: { kind: "transport", params: { op: "go" } },
      });
    } catch (e) { window.__probe6.errors.push(String(e.message || e)); }
  };
  window.__probe6Feedback = async () => {
    await ctx.declareFeedback({
      id: "pause-lamp",
      state: { kind: "transport", params: { op: "pause" } },
      port: "Fixture Port", type: "note_on", channel: 2, number: 40,
    });
  };
  window.__probe6Undeclare = async (id) => {
    try { await ctx.undeclare(id); }
    catch (e) { window.__probe6.errors.push(String(e.message || e)); }
  };
  window.__probe6Flood = async () => {
    // One past the cap. Declared serially on purpose: the budget is charged at
    // validation, so a burst has to be refused at the same point a trickle is.
    for (let i = 0; i < 70; i++) {
      try {
        await ctx.declareTrigger({
          id: "flood-" + i,
          source: { kind: "midi_note", channel: 1, number: 1 },
          action: { kind: "transport", params: { op: "go" } },
        });
      } catch (e) { window.__probe6.errors.push(String(e.message || e)); return; }
    }
  };
  window.__probe6Store = async () => {
    await ctx.store.set({ seen: 7 });
    window.__probe6.store = await ctx.store.get();
  };

  // Registered, so the host clears it: if deactivate left it running, the tick
  // count would keep rising after the plugin is off.
  ctx.registerInterval(setInterval(() => { window.__probeTicks++; }, 50));
}

export function deactivate() {
  window.__probeDeactivations = (window.__probeDeactivations || 0) + 1;
}
