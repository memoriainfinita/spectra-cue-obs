// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";
import { postNoticed } from "/cmd_notice.mjs";
import { icon } from "/ui_icons.mjs";
import { toDb, volToPos, posToVol } from "/fader.js";
import { Dropdown } from "/dropdown.js";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

// Every command in this panel speaks up when the host rejects it.
const post = (cmd, args, action) => postNoticed(postCmd, cmd, args, action, S);

const throttled = new Map();   // bus_id -> timeout; trailing-edge fader posts
function postLevel(busId, volume) {
  clearTimeout(throttled.get(busId));
  throttled.set(busId, setTimeout(
    () => post("set_bus_level", { bus_id: busId, volume }, S.act_set_bus_level), 80));
}
const balThrottled = new Map();
function postBalance(busId, balance) {
  clearTimeout(balThrottled.get(busId));
  balThrottled.set(busId, setTimeout(
    () => post("set_bus_level", { bus_id: busId, balance }, S.act_set_bus_level), 80));
}

const MONITORING = ["none", "monitor_only", "monitor_and_output"];

function BusRow({ bus, live }) {
  const volume = live ? live.volume : bus.volume;
  const mute = live ? live.mute : bus.mute;
  const balance = live && live.balance != null ? live.balance : (bus.balance || 0);
  const routing = bus.routing || {};
  const tracks = routing.tracks == null ? 0x3F : routing.tracks;
  const editRouting = (patch) =>
    post("edit_bus", { bus: { id: bus.id, name: bus.name,
                               routing: { ...routing, ...patch } } }, S.act_edit_bus);
  return html`<div class="bus-row">
    <input class="bus-name" title=${S.f_name} key=${bus.id + ":" + bus.name} defaultValue=${bus.name}
      onBlur=${(e) => e.target.value !== bus.name &&
        post("edit_bus", { bus: { id: bus.id, name: e.target.value, routing } }, S.act_edit_bus)} />
    <input type="range" min="0" max="1" step="0.005" value=${volToPos(volume)}
      title=${S.bus_volume} aria-valuetext=${toDb(volume)}
      onInput=${(e) => postLevel(bus.id, posToVol(parseFloat(e.target.value)))} />
    <span class="bus-db">${toDb(volume)}</span>
    <button class=${mute ? "mute on" : "mute"} title=${S.mute} aria-label=${S.mute}
      aria-pressed=${String(!!mute)}
      onClick=${() => post("set_bus_level", { bus_id: bus.id, mute: !mute }, S.act_set_bus_level)}>M</button>
    <input class="bus-bal" type="range" min="-1" max="1" step="0.01" value=${balance}
      title=${S.balance} onInput=${(e) => postBalance(bus.id, parseFloat(e.target.value))}
      onDblClick=${(e) => { e.target.value = 0; postBalance(bus.id, 0); }} />
    <span class="bus-tracks" role="group" aria-label=${S.bus_tracks} title=${S.bus_tracks}>
      ${[0, 1, 2, 3, 4, 5].map((i) => html`<label class="track">
        <input type="checkbox" checked=${(tracks & (1 << i)) !== 0}
          onChange=${(e) => editRouting({ tracks: e.target.checked
            ? tracks | (1 << i) : tracks & ~(1 << i) })} />${i + 1}</label>`)}
    </span>
    <${Dropdown} id=${"busmon:" + bus.id} ariaLabel=${S.bus_monitoring} value=${routing.monitoring || "none"}
      options=${MONITORING.map((m) => ({ value: m, label: S["enum_" + m] }))}
      onChange=${(v) => editRouting({ monitoring: v })} />
    ${bus.id !== "main" ? html`<button
      onClick=${() => post("remove_bus", { bus_id: bus.id }, S.act_remove_bus)} title=${S.remove}
        dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>` : null}
  </div>`;
}

export function BusPanel({ st }) {
  if (!st.show) return null;
  return html`<div class="bus-panel">
    <div class="bus-panel-header">${S.buses}
      <button onClick=${() => post("add_bus", { name: S.default_bus }, S.act_add_bus)}>${S.add_bus}</button>
    </div>
    ${(st.show.buses || []).map((b) =>
      html`<${BusRow} bus=${b} live=${st.busLevels[b.id]} />`)}
  </div>`;
}
