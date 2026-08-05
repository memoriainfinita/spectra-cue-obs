// SPDX-License-Identifier: GPL-3.0
// Imports plugin code, runs its lifecycle and reverts everything it registered.
// Every call into plugin code is wrapped: a third party must not be able to
// take the panel down, and a plugin that throws stays enabled -- switching it
// off mid-show without being asked is worse than a broken widget.
import { entrypointUrl, pluginEntryProblem, pluginsToSync } from "/plugin_manifest.mjs";
import { createContext } from "/plugin_api.js";

export function createPluginHost(deps) {
  const { registry, onError } = deps;
  // Safe mode: a plugin that breaks the panel would otherwise leave no way in,
  // because everything enabled is activated during boot.
  const safeMode = deps.safeMode === true;
  let entries = [];                 // last /api/plugins payload
  const active = new Map();         // id -> { dispose, module }
  const revisions = new Map();      // id -> import revision, rises on reload

  const report = (id, phase, err) =>
    onError(id, phase + ": " + (err && err.message ? err.message : String(err)));

  // One operation at a time per plugin. activate awaits a dynamic import, and
  // its "already running" guard sits before that await, so two callers landing
  // together both got through and activated the same plugin twice -- which is
  // exactly what happens now that a lifecycle command both activates directly
  // and comes back as plugins_changed. Reload is serialized as a whole, or a
  // sync arriving between its deactivate and its activate would start a second
  // instance.
  const chain = new Map();   // id -> promise of the last operation
  function serialize(id, fn) {
    const prev = chain.get(id) || Promise.resolve();
    const next = prev.then(fn, fn);
    chain.set(id, next.then(() => {}, () => {}));
    return next;
  }

  async function activateNow(id) {
    if (active.has(id)) return true;
    // No error row: safe mode is a state the plugins screen announces, not a
    // failure of this plugin. The switch still works, and has to -- turning the
    // offender off is the whole point of booting without plugins.
    if (safeMode) return false;
    const entry = entries.find((e) => e.id === id);
    if (!entry) { onError(id, "not installed"); return false; }
    const problem = pluginEntryProblem(entry);
    if (problem) { onError(id, problem); return false; }
    if (!entry.loadable) { onError(id, entry.error || "not loadable"); return false; }

    const rev = revisions.get(id) || 0;
    let mod;
    try {
      mod = await import(entrypointUrl(entry, rev));
    } catch (e) { report(id, "import failed", e); return false; }

    if (typeof mod.activate !== "function") {
      onError(id, "entrypoint exports no activate function");
      return false;
    }
    const { ctx, dispose, deliver } = createContext(id, deps);
    try {
      await mod.activate(ctx);
    } catch (e) {
      // Roll back whatever it managed to register before throwing: a half
      // activated plugin with live contributions is worse than none.
      dispose();
      report(id, "activate failed", e);
      return false;
    }
    active.set(id, { dispose, deliver, module: mod });
    return true;
  }

  async function deactivateNow(id) {
    const rec = active.get(id);
    if (!rec) return false;
    active.delete(id);
    if (typeof rec.module.deactivate === "function") {
      try { await rec.module.deactivate(); }
      catch (e) { report(id, "deactivate failed", e); }
    }
    // Runs even when deactivate() threw: the ledger is the host's promise, not
    // the plugin's.
    rec.dispose();
    return true;
  }

  return {
    setPlugins(list) { entries = Array.isArray(list) ? list : []; },
    list() { return entries; },
    entry(id) { return entries.find((e) => e.id === id) || null; },
    active() { return Array.from(active.keys()); },
    activate(id) { return serialize(id, () => activateNow(id)); },
    deactivate(id) { return serialize(id, () => deactivateNow(id)); },
    isSafeMode() { return safeMode; },
    // Go from what is running to what the enabled list says, in both
    // directions. Deactivate first: a plugin whose folder was replaced would
    // otherwise have two live instances for an instant, with their intervals
    // overlapping.
    async syncEnabled() {
      const plan = pluginsToSync(entries, Array.from(active.keys()), safeMode);
      for (const id of plan.deactivate) await serialize(id, () => deactivateNow(id));
      for (const id of plan.activate) await serialize(id, () => activateNow(id));
      return plan;
    },
    reload(id) {
      return serialize(id, async () => {
        await deactivateNow(id);
        revisions.set(id, (revisions.get(id) || 0) + 1);
        return activateNow(id);
      });
    },
    // plugin_event never goes through the store: logEntry would record every
    // one and appendLog repaints, so a 100 datagram/s listener would be 100
    // repaints per second and would flush the 200-entry Log in two seconds.
    dispatchPluginEvent(ev) {
      const rec = active.get(ev && ev.plugin);
      if (!rec) return false;
      return rec.deliver(ev);
    },
    dispatchEvent(ev) {
      for (const c of registry.byKind("event")) {
        try { c.value.handler(ev); }
        catch (e) { report(c.pluginId, "event handler failed", e); }
      }
    },
    contributions(kind) { return registry.byKind(kind); },
  };
}
