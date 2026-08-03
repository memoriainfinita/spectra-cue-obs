// SPDX-License-Identifier: GPL-3.0
// The object a plugin receives in activate(). Everything registered through it
// is written to the ledger and undone by dispose(), so a plugin never has to
// clean up what it registered -- deactivate() is only for what it built itself.
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { icon } from "/ui_icons.mjs";
import { Dropdown } from "/dropdown.js";
import { Modal } from "/modal.js";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

// Where a view can be placed. Checked on registration so a typo fails at
// activate time with the slot named, instead of silently never being painted.
export const VIEW_SLOTS = ["sidebar", "bottom", "settings"];

export function createContext(pluginId, deps) {
  const { registry, postCmd, getState, notice, onError } = deps;
  const intervals = [];
  const domEvents = [];
  let eventSeq = 0;
  let disposed = false;

  const guard = (what, fn) => {
    if (disposed) throw new Error(what + " called after deactivate");
    return fn();
  };

  const ctx = {
    id: pluginId,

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

    // --- The show ---
    command(cmd, args) { return postCmd(cmd, args || {}); },
    show() { return getState().show; },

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
    registry.removePlugin(pluginId);
  }

  return { ctx, dispose };
}
