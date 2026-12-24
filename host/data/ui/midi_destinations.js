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


// Named MIDI output targets (port_name). Mold: osc_destinations.js. `ports` is
// the enumerated output-port name list (from /api/midi_ports via app.js).
export function MidiDestinationsPanel({ st, ports = [] }) {
  if (!st.show) return null;
  const dests = st.show.midi_destinations || [];
  const edit = (d, patch) =>
    post("edit_midi_destination", {
      destination: { id: d.id, name: d.name, port_name: d.port_name, ...patch },
    }, S.act_edit_destination);
  return html`<div class="midi-dests">
    ${dests.map((d) => html`
      <div class="midi-dest-row">
        <input type="text" value=${d.name} placeholder=${S.midi_name} title=${S.midi_name}
          onChange=${(e) => edit(d, { name: e.target.value })} />
        <input type="text" list="midi-port-list" value=${d.port_name}
          placeholder=${S.midi_port} title=${S.midi_port}
          onChange=${(e) => edit(d, { port_name: e.target.value })} />
        <button title=${S.remove || "Remove"}
          onClick=${() => post("remove_midi_destination", { destination_id: d.id }, S.act_remove_destination)}
          dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>
      </div>`)}
    <datalist id="midi-port-list">
      ${ports.map((p) => html`<option value=${p}></option>`)}
    </datalist>
    <button onClick=${() => post("add_midi_destination", { name: S.default_destination, port_name: ports[0] || "" }, S.act_add_destination)}>
      ${S.midi_add_dest || "Add destination"}</button>
  </div>`;
}
