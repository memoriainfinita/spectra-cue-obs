// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

const throttled = new Map();   // bus_id -> timeout; trailing-edge fader posts
function postLevel(busId, volume) {
  clearTimeout(throttled.get(busId));
  throttled.set(busId, setTimeout(
    () => postCmd("set_bus_level", { bus_id: busId, volume }), 80));
}

function toDb(v) { return v <= 0 ? "-inf" : (20 * Math.log10(v)).toFixed(1) + " dB"; }

// Fader mapping: cubic, matching the OBS mixer's default (position^3 = linear
// volume), so the fader POSITION coincides on both surfaces, not just the value.
function volToPos(v) { return Math.cbrt(Math.max(0, v)); }
function posToVol(p) { return p * p * p; }

const MONITORING = ["none", "monitor_only", "monitor_and_output"];

function BusRow({ bus, live }) {
  const volume = live ? live.volume : bus.volume;
  const mute = live ? live.mute : bus.mute;
  const routing = bus.routing || {};
  const tracks = routing.tracks == null ? 0x3F : routing.tracks;
  const editRouting = (patch) =>
    postCmd("edit_bus", { bus: { id: bus.id, name: bus.name,
                                 routing: { ...routing, ...patch } } });
  return html`<div class="bus-row">
    <input class="bus-name" key=${bus.id + ":" + bus.name} defaultValue=${bus.name}
      onBlur=${(e) => e.target.value !== bus.name &&
        postCmd("edit_bus", { bus: { id: bus.id, name: e.target.value, routing } })} />
    <input type="range" min="0" max="1" step="0.005" value=${volToPos(volume)}
      onInput=${(e) => postLevel(bus.id, posToVol(parseFloat(e.target.value)))} />
    <span class="bus-db">${toDb(volume)}</span>
    <button class=${mute ? "mute on" : "mute"}
      onClick=${() => postCmd("set_bus_level", { bus_id: bus.id, mute: !mute })}>M</button>
    <span class="bus-tracks">
      ${[0, 1, 2, 3, 4, 5].map((i) => html`<label class="track">
        <input type="checkbox" checked=${(tracks & (1 << i)) !== 0}
          onChange=${(e) => editRouting({ tracks: e.target.checked
            ? tracks | (1 << i) : tracks & ~(1 << i) })} />${i + 1}</label>`)}
    </span>
    <select value=${routing.monitoring || "none"}
      onChange=${(e) => editRouting({ monitoring: e.target.value })}>
      ${MONITORING.map((m) => html`<option value=${m}>${m.replaceAll("_", " ")}</option>`)}
    </select>
    ${bus.id !== "main" ? html`<button
      onClick=${() => postCmd("remove_bus", { bus_id: bus.id })}>✕</button>` : null}
  </div>`;
}

export function BusPanel({ st }) {
  if (!st.show) return null;
  return html`<div class="bus-panel">
    <div class="bus-panel-header">${S.buses}
      <button onClick=${() => postCmd("add_bus", { name: "Bus" })}>${S.add_bus}</button>
    </div>
    ${(st.show.buses || []).map((b) =>
      html`<${BusRow} bus=${b} live=${st.busLevels[b.id]} />`)}
  </div>`;
}
