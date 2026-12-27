// SPDX-License-Identifier: GPL-3.0
import { pickLanguage, mergeStrings } from "/i18n.mjs";

const TOKEN = window.SPECTRA_TOKEN;

// One id per open panel, minted here and never persisted: two tabs are two
// clients, and a reload is a new one. It tags every native resource this panel
// opens through a capability, so the host can close exactly what this panel
// owns once it is gone for good. Alphabet kept to [A-Za-z0-9-]: the host
// validates it with the same rule (client_id_valid).
export const CLIENT_ID = (() => {
  const rnd = new Uint8Array(16);
  crypto.getRandomValues(rnd);
  return Array.from(rnd, (b) => b.toString(16).padStart(2, "0")).join("");
})();

export async function postCmd(cmd, args = {}) {
  try {
    const res = await fetch("/api/cmd", {
      method: "POST",
      headers: { "Content-Type": "application/json", "X-Spectra-Token": TOKEN },
      body: JSON.stringify({ cmd, ...args }),
    });
    return await res.json();
  } catch (e) {
    return { ok: false, error: String(e) };
  }
}

export async function fetchSnapshot() {
  const res = await fetch("/api/snapshot", { headers: { "X-Spectra-Token": TOKEN } });
  if (!res.ok) throw new Error("snapshot " + res.status);
  return res.json();
}

// One request against a token-checked route, for telling a dead bridge from a
// stale token when the stream drops. Returns the Response; never throws on a
// non-2xx, because the status IS the answer (403 = this tab's token is old).
export function authCheck() {
  return fetch("/api/snapshot", { headers: { "X-Spectra-Token": TOKEN } });
}

// Order matters: connect SSE FIRST, then snapshot, then apply buffered events.
// Events are absolute states, so replay over the snapshot is idempotent.
export function connectEvents(onEvent, onOpen, onError) {
  const es = new EventSource("/api/events?token=" + encodeURIComponent(TOKEN) +
                             "&client=" + encodeURIComponent(CLIENT_ID));
  es.onmessage = (m) => onEvent(JSON.parse(m.data));
  es.onopen = onOpen;
  es.onerror = onError;   // a lost connection reconnects alone (onopen fires again); a 403 does not
  return es;
}

export async function getDescriptors() {
  const res = await fetch("/api/descriptors", { headers: { "X-Spectra-Token": TOKEN } });
  if (!res.ok) throw new Error("descriptors " + res.status);
  return res.json();
}

export async function getObsEnvironment() {
  const res = await fetch("/api/obs_environment", { headers: { "X-Spectra-Token": TOKEN } });
  if (!res.ok) throw new Error("obs_environment " + res.status);
  return res.json();
}

export async function getMidiPorts() {
  const res = await fetch("/api/midi_ports", { headers: { "X-Spectra-Token": TOKEN } });
  if (!res.ok) throw new Error("midi_ports " + res.status);
  return res.json();   // { ports: [...] }
}

// What the host could not do at startup, plus the settings of the installation.
// Asked for on every resync: a failure with nobody connected to hear it has to
// survive until someone asks.
export async function getHostStatus() {
  const res = await fetch("/api/host_status", { headers: { "X-Spectra-Token": TOKEN } });
  if (!res.ok) throw new Error("host_status " + res.status);
  return res.json();   // { osc_input: { active, port }, settings: {…} }
}

export async function getPlugins() {
  const res = await fetch("/api/plugins", { headers: { "X-Spectra-Token": TOKEN } });
  if (!res.ok) throw new Error("plugins " + res.status);
  return res.json();   // [{id,name,version,author,description,entrypoint,loadable,error,enabled},…]
}

export async function loadStrings() {
  const base = await (await fetch("/strings.json")).json();
  // The panel speaks the language OBS runs in, which the bridge writes into the
  // page. English is both the fallback and the base of every translation.
  const lang = pickLanguage(window.SPECTRA_LOCALE);
  if (lang === "en") return base;
  try {
    const res = await fetch(`/strings.${lang}.json`);
    if (!res.ok) throw new Error("strings " + res.status);
    const merged = mergeStrings(base, await res.json());
    document.documentElement.lang = lang;
    return merged;
  } catch (e) {
    console.error("translation not loaded", e);
    return base;
  }
}
