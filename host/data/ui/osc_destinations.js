// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";
import { icon } from "/ui_icons.mjs";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

// Named OSC output targets (host:port). Mold: buses.js, with host + port fields.
export function OscDestinationsPanel({ st }) {
  if (!st.show) return null;
  const dests = st.show.osc_destinations || [];
  const edit = (d, patch) =>
    postCmd("edit_osc_destination", {
      destination: { id: d.id, name: d.name, host: d.host, port: d.port, ...patch },
    });
  return html`<div class="osc-dests">
    ${dests.map((d) => html`
      <div class="osc-dest-row">
        <input type="text" value=${d.name} placeholder=${S.osc_name || "Name"}
          onChange=${(e) => edit(d, { name: e.target.value })} />
        <input type="text" value=${d.host} placeholder=${S.osc_host || "Host (IP)"}
          onChange=${(e) => edit(d, { host: e.target.value })} />
        <input type="number" min="1" max="65535" value=${d.port} placeholder=${S.osc_port || "Port"}
          onChange=${(e) => edit(d, { port: parseInt(e.target.value, 10) })} />
        <button title=${S.remove || "Remove"}
          onClick=${() => postCmd("remove_osc_destination", { destination_id: d.id })}
          dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>
      </div>`)}
    <button onClick=${() => postCmd("add_osc_destination", { name: "Destination", host: "127.0.0.1", port: 8000 })}>
      ${S.osc_add_dest || "Add destination"}</button>
  </div>`;
}
