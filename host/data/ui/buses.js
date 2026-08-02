// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";
import { icon } from "/ui_icons.mjs";
import { toDb, volToPos, posToVol } from "/fader.js";
import { Dropdown } from "/dropdown.js";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

const throttled = new Map();   // bus_id -> timeout; trailing-edge fader posts
function postLevel(busId, volume) {
  clearTimeout(throttled.get(busId));
  throttled.set(busId, setTimeout(
    () => postCmd("set_bus_level", { bus_id: busId, volume }), 80));
}
const balThrottled = new Map();
function postBalance(busId, balance) {
  clearTimeout(balThrottled.get(busId));
  balThrottled.set(busId, setTimeout(
    () => postCmd("set_bus_level", { bus_id: busId, balance }), 80));
}

const MONITORING = ["none", "monitor_only", "monitor_and_output"];

function BusRow({ bus, live }) {
  const volume = live ? live.volume : bus.volume;
  const mute = live ? live.mute : bus.mute;
  const balance = live && live.balance != null ? live.balance : (bus.balance || 0);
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
    <input class="bus-bal" type="range" min="-1" max="1" step="0.01" value=${balance}
      title=${S.balance} onInput=${(e) => postBalance(bus.id, parseFloat(e.target.value))}
      onDblClick=${(e) => { e.target.value = 0; postBalance(bus.id, 0); }} />
    <span class="bus-tracks">
      ${[0, 1, 2, 3, 4, 5].map((i) => html`<label class="track">
        <input type="checkbox" checked=${(tracks & (1 << i)) !== 0}
          onChange=${(e) => editRouting({ tracks: e.target.checked
            ? tracks | (1 << i) : tracks & ~(1 << i) })} />${i + 1}</label>`)}
    </span>
    <${Dropdown} id=${"busmon:" + bus.id} value=${routing.monitoring || "none"}
      options=${MONITORING.map((m) => ({ value: m, label: m.replaceAll("_", " ") }))}
      onChange=${(v) => editRouting({ monitoring: v })} />
    ${bus.id !== "main" ? html`<button
      onClick=${() => postCmd("remove_bus", { bus_id: bus.id })} title=${S.remove}
        dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>` : null}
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
