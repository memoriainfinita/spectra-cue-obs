// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";
import { icon } from "/ui_icons.mjs";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

// Named MIDI output targets (port_name). Mold: osc_destinations.js. `ports` is
// the enumerated output-port name list (from /api/midi_ports via app.js).
export function MidiDestinationsPanel({ st, ports = [] }) {
  if (!st.show) return null;
  const dests = st.show.midi_destinations || [];
  const edit = (d, patch) =>
    postCmd("edit_midi_destination", {
      destination: { id: d.id, name: d.name, port_name: d.port_name, ...patch },
    });
  return html`<div class="midi-dests">
    ${dests.map((d) => html`
      <div class="midi-dest-row">
        <input type="text" value=${d.name} placeholder=${S.midi_name || "Name"}
          onChange=${(e) => edit(d, { name: e.target.value })} />
        <input type="text" list="midi-port-list" value=${d.port_name}
          placeholder=${S.midi_port || "Output port"}
          onChange=${(e) => edit(d, { port_name: e.target.value })} />
        <button title=${S.remove || "Remove"}
          onClick=${() => postCmd("remove_midi_destination", { destination_id: d.id })}
          dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>
      </div>`)}
    <datalist id="midi-port-list">
      ${ports.map((p) => html`<option value=${p}></option>`)}
    </datalist>
    <button onClick=${() => postCmd("add_midi_destination", { name: "Destination", port_name: ports[0] || "" })}>
      ${S.midi_add_dest || "Add destination"}</button>
  </div>`;
}
