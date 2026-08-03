// SPDX-License-Identifier: GPL-3.0
// Imports plugin code, runs its lifecycle and reverts everything it registered.
// Every call into plugin code is wrapped: a third party must not be able to
// take the panel down, and a plugin that throws stays enabled -- switching it
// off mid-show without being asked is worse than a broken widget.
import { activatablePlugins, entrypointUrl, pluginEntryProblem } from "/plugin_manifest.mjs";
import { createContext } from "/plugin_api.js";

export function createPluginHost(deps) {
  const { registry, onError } = deps;
  let entries = [];                 // last /api/plugins payload
  const active = new Map();         // id -> { dispose, module }
  const revisions = new Map();      // id -> import revision, rises on reload

  const report = (id, phase, err) =>
    onError(id, phase + ": " + (err && err.message ? err.message : String(err)));

  async function activate(id) {
    if (active.has(id)) return true;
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
    const { ctx, dispose } = createContext(id, deps);
    try {
      await mod.activate(ctx);
    } catch (e) {
      // Roll back whatever it managed to register before throwing: a half
      // activated plugin with live contributions is worse than none.
      dispose();
      report(id, "activate failed", e);
      return false;
    }
    active.set(id, { dispose, module: mod });
    return true;
  }

  async function deactivate(id) {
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
    activate,
    deactivate,
    async activateEnabled() {
      for (const e of activatablePlugins(entries)) await activate(e.id);
    },
    async reload(id) {
      await deactivate(id);
      revisions.set(id, (revisions.get(id) || 0) + 1);
      return activate(id);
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
