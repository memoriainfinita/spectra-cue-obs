// SPDX-License-Identifier: GPL-3.0
// The plugin_call envelope and the routing of what comes back. Pure: no fetch,
// no DOM. The ref is minted HERE, before the call goes out, so a listener's
// handler is registered before the first datagram can arrive -- with a
// host-minted handle there is a window where events have nowhere to go.

export function callBody({ client, plugin, capability, method, ref, args }) {
  return { client, plugin, capability, method, ref: ref || "", args: args || {} };
}

// A call either OPENS a resource (it passes a handler, and gets a fresh ref) or
// ADDRESSES one it already owns (capability.close({ ref })). In the second case
// the ref belongs in the envelope, where the host reads it -- leaving it buried
// in args means close silently closes nothing, which is exactly what happened
// the first time the probe ran.
export function existingRef(args) {
  return args && typeof args.ref === "string" ? args.ref : "";
}

export function createRefMinter(pluginId) {
  let n = 0;
  return () => pluginId + "#" + ++n;
}

// onHandlerError is not optional and has no default: a swallowed throw inside a
// plugin's event handler is invisible, and "someone else reports it" is how it
// ends up reported by nobody.
export function createEventRouter(onHandlerError) {
  const handlers = new Map();
  return {
    on(ref, fn) { handlers.set(ref, fn); },
    off(ref) { handlers.delete(ref); },
    // Returns whether anyone wanted it, so the caller can tell "not mine" from
    // "delivered". A throw inside plugin code stays inside: the next event, and
    // every other plugin, must still be delivered -- but it is reported.
    route(ev) {
      const fn = handlers.get(ev && ev.ref);
      if (!fn) return false;
      try { fn(ev.payload); }
      catch (e) { onHandlerError(ev.ref, e); }
      return true;
    },
    refs() { return Array.from(handlers.keys()); },
  };
}
