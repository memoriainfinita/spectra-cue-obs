// SPDX-License-Identifier: GPL-3.0
// Live smoke fixture. Writes to window on purpose: those globals are the
// probe's instrument. A product plugin has no business doing this.
export function activate(ctx) {
  const caps = { events: [], http: [], errors: [] };
  window.__smoke = caps;
  caps.hasCapability = typeof ctx.capability === "function";
  window.__smokeStore = async (v) => {
    const s = ctx.capability("store");
    await s.set({ data: { marker: v } });
    return await s.get();
  };
  window.__smokeObs = async () => (await ctx.capability("obs").enumerate());
  window.__smokeScene = async (scene) => ctx.capability("obs").set_scene({ scene });
  window.__smokePorts = async () => (await ctx.capability("midi").ports()).ports;
  window.__smokeSend = async (port, bytes) => ctx.capability("midi").send({ port, bytes });
  window.__smokeListen = async (port) => {
    const { ref } = await ctx.capability("midi").listen(
      port ? { port } : {}, (p) => caps.events.push(p));
    caps.ref = ref;
    return ref;
  };
  window.__smokeHttp = async (url) => {
    try {
      await ctx.capability("http").request({ url, method: "GET" }, (p) => caps.http.push(p));
    } catch (e) { caps.errors.push(String(e.message || e)); }
  };
  // Opened during activate, on purpose: activate runs before the panel connects
  // its stream, which is the ordering the grace period exists for.
  window.__smokeEarlyRef = null;
  ctx.capability("midi").listen({}, (p) => caps.events.push(p))
     .then((r) => { window.__smokeEarlyRef = r.ref; })
     .catch((e) => caps.errors.push("early: " + String(e.message || e)));
}
