// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";
import { postNoticed } from "/cmd_notice.mjs";
import { icon } from "/ui_icons.mjs";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

// Every command in this panel speaks up when the host rejects it.
const post = (cmd, args, action) => postNoticed(postCmd, cmd, args, action, S);


// Named OSC output targets (host:port). Mold: buses.js, with host + port fields.
export function OscDestinationsPanel({ st }) {
  if (!st.show) return null;
  const dests = st.show.osc_destinations || [];
  const edit = (d, patch) =>
    post("edit_osc_destination", {
      destination: { id: d.id, name: d.name, host: d.host, port: d.port, ...patch },
    }, S.act_edit_destination);
  return html`<div class="osc-dests">
    ${dests.map((d) => html`
      <div class="osc-dest-row">
        <input type="text" value=${d.name} placeholder=${S.osc_name} title=${S.osc_name}
          onChange=${(e) => edit(d, { name: e.target.value })} />
        <input type="text" value=${d.host} placeholder=${S.osc_host} title=${S.osc_host}
          onChange=${(e) => edit(d, { host: e.target.value })} />
        <input type="number" min="1" max="65535" value=${d.port} placeholder=${S.osc_port} title=${S.osc_port}
          onChange=${(e) => edit(d, { port: parseInt(e.target.value, 10) })} />
        <button title=${S.remove || "Remove"}
          onClick=${() => post("remove_osc_destination", { destination_id: d.id }, S.act_remove_destination)}
          dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>
      </div>`)}
    <button onClick=${() => post("add_osc_destination", { name: S.default_destination, host: "127.0.0.1", port: 8000 }, S.act_add_destination)}>
      ${S.osc_add_dest || "Add destination"}</button>
  </div>`;
}
