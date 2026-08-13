// SPDX-License-Identifier: GPL-3.0
// The object a plugin receives in activate(). Everything registered through it
// is written to the ledger and undone by dispose(), so a plugin never has to
// clean up what it registered -- deactivate() is only for what it built itself.
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { icon } from "/ui_icons.mjs";
import { Dropdown } from "/dropdown.js";
import { Modal } from "/modal.js";
import { CLIENT_ID } from "/api.js";
import { callBody, createRefMinter, createEventRouter, existingRef } from "/plugin_calls.mjs";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

// Where a view can be placed. Checked on registration so a typo fails at
// activate time with the slot named, instead of silently never being painted.
export const VIEW_SLOTS = ["sidebar", "bottom", "settings"];

export function createContext(pluginId, deps) {
  const { registry, postCmd, getState, notice, onError, local } = deps;
  const intervals = [];
  const domEvents = [];
  let eventSeq = 0;
  let disposed = false;

  const guard = (what, fn) => {
    if (disposed) throw new Error(what + " called after deactivate");
    return fn();
  };

  const mintRef = createRefMinter(pluginId);
  // The plugin id is known here and nowhere downstream, so this is the only
  // place that can name the offender in the Log.
  const router = createEventRouter((ref, e) =>
    onError(pluginId, "capability event handler failed (" + ref + "): " +
                      (e && e.message ? e.message : String(e))));

  async function invoke(capability, method, args, onEvent) {
    if (disposed) throw new Error("capability called after deactivate");
    const opening = typeof onEvent === "function";
    const ref = opening ? mintRef() : existingRef(args);
    if (opening) router.on(ref, onEvent);   // before the call: events can beat the reply
    const body = callBody({ client: CLIENT_ID, plugin: pluginId, capability, method, ref, args });

    // Checked here rather than left to the host, because the host cannot answer
    // legibly: its request buffer trips the moment the body passes the limit,
    // mid-upload, so it writes 413 and closes while the browser is still
    // sending -- and fetch reports a torn connection, never the status. The
    // ceiling is the bridge's (bridge_http.h). A byte costs up to four
    // characters as a JSON integer, so this bites around 250 KB of payload.
    const serialized = JSON.stringify(body);
    if (serialized.length > 1024 * 1024) {
      if (opening) router.off(ref);
      onError(pluginId, capability + "." + method + ": too_large");
      throw new Error("too_large");
    }

    const r = await postCmd("plugin_call", body);
    if (!r || !r.ok) {
      if (opening) router.off(ref);
      const why = (r && r.error) || "plugin_call failed";
      // Reported AND thrown. Throwing alone leaves an unhandled rejection when
      // the plugin does not catch, which is invisible to whoever is running the
      // show; reporting alone would let the plugin carry on as if it worked.
      onError(pluginId, capability + "." + method + ": " + why);
      throw new Error(why);
    }
    // Closing is also the end of the panel-side subscription: leaving the
    // handler registered would keep a dead ref in the ledger forever.
    if (!opening && method === "close" && ref) router.off(ref);
    return opening ? { ref, result: r.result } : r.result;
  }

  const ctx = {
    id: pluginId,

    // True when the panel is served from the machine that runs OBS. fs and
    // process are loopback-only at the bridge, so from anywhere else those calls
    // answer "local only" -- a plugin that checks this can degrade on purpose instead of
    // learning where it is by failing. Deliberately NOT the list of capability
    // names: what exists is a question the manifest answers later.
    local: local === true,

    // --- Contributions: all reverted by dispose() ---
    addCommand({ id, label, run }) {
      return guard("addCommand", () => {
        if (typeof run !== "function") throw new Error("addCommand needs a run function");
        return registry.add(pluginId, "command", id, { label, run });
      });
    },
    addView({ id, label, slot, render }) {
      return guard("addView", () => {
        if (!VIEW_SLOTS.includes(slot))
          throw new Error("unknown view slot: " + slot);
        if (typeof render !== "function") throw new Error("addView needs a render function");
        return registry.add(pluginId, "view", id, { label, slot, render });
      });
    },
    onEvent(handler) {
      return guard("onEvent", () => {
        if (typeof handler !== "function") throw new Error("onEvent needs a function");
        return registry.add(pluginId, "event", "evt#" + ++eventSeq, { handler });
      });
    },
    registerInterval(handle) {
      // Takes the handle setInterval returned, so the plugin keeps using the
      // platform timer it already knows and still gets it cleared on unload.
      intervals.push(handle);
      return handle;
    },
    registerDomEvent(target, type, fn, opts) {
      target.addEventListener(type, fn, opts);
      domEvents.push({ target, type, fn, opts });
    },

    // --- Capabilities ---
    // Called by name: midi.send({...}). A method that takes a handler as its
    // second argument is asynchronous and returns { ref }, which is what closes
    // it later with the same capability's close({ ref }).
    capability(name) {
      return guard("capability", () => new Proxy({}, {
        get(_, method) {
          // Awaiting the proxy itself must not look like a thenable, or
          // `await ctx.capability('x')` would call a method named "then".
          if (typeof method !== "string" || method === "then") return undefined;
          return (args, onEvent) => invoke(name, method, args, onEvent);
        },
      }));
    },

    // --- Declarations: host-side, and the one thing here dispose() does NOT
    // undo ---
    // Everything else on this object is written to the ledger and reverted when
    // the plugin is switched off or reloaded. These three are the exception, on
    // purpose: a trigger that stopped working the moment the dock was closed
    // would be useless for the only job it has. The host owns them, keyed
    // by (plugin, id), and only disable_plugin / reload_plugin clear them.
    //
    // The price of surviving the panel is that the action cannot come back into
    // it: a declared trigger runs show commands, never plugin JS. If you want to
    // react with your own logic, that is ctx.onEvent, and it is panel-lifetime.
    declareTrigger({ id, source, action }) {
      return invoke("declare", "trigger", { id, source, action });
    },
    declareFeedback(spec) {
      return invoke("declare", "feedback", spec || {});
    },
    undeclare(id) {
      return invoke("declare", "undeclare", { id });
    },

    // --- The show ---
    command(cmd, args) { return postCmd(cmd, args || {}); },
    show() { return getState().show; },

    // --- Per-plugin data ---
    // data.json inside the plugin's own folder. Sugar over the store capability
    // rather than a second mechanism: one spelling, so the documentation has one
    // thing to describe and there is one place to fix.
    store: Object.freeze({
      get() { return invoke("store", "get", {}); },
      set(data) { return invoke("store", "set", { data }); },
    }),

    // --- Panel surface ---
    notice(message, severity) { notice(message, severity || "info"); },
    ui: Object.freeze({ h, html, icon, Dropdown, Modal, strings: () => S }),
    report(message) { onError(pluginId, String(message)); },
  };

  function dispose() {
    disposed = true;
    for (const id of intervals) clearInterval(id);
    intervals.length = 0;
    for (const d of domEvents) d.target.removeEventListener(d.type, d.fn, d.opts);
    domEvents.length = 0;
    // The host closes the native side on deactivate; this is the JS half of the
    // same leak, a live handler pointing into code that is being unloaded.
    for (const ref of router.refs()) router.off(ref);
    registry.removePlugin(pluginId);
  }

  return { ctx, dispose, deliver: (ev) => router.route(ev) };
}
