// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";
import { icon } from "/ui_icons.mjs";
import { parseHeaders, addHeader, removeHeader, setName, setValue } from "/http_headers.mjs";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

// Named HTTP output targets (base_url + default headers). Mold: osc_destinations.js.
export function HttpDestinationsPanel({ st }) {
  if (!st.show) return null;
  const dests = st.show.http_destinations || [];
  const edit = (d, patch) =>
    postCmd("edit_http_destination", {
      destination: { id: d.id, name: d.name, base_url: d.base_url, headers: d.headers || [], ...patch },
    });
  return html`<div class="http-dests">
    ${dests.map((d) => {
      const headers = parseHeaders(d.headers);
      return html`
      <div class="http-dest-row">
        <input type="text" value=${d.name} placeholder=${S.http_name || "Name"}
          onChange=${(e) => edit(d, { name: e.target.value })} />
        <input type="text" value=${d.base_url} placeholder=${S.http_base_url || "Base URL"}
          onChange=${(e) => edit(d, { base_url: e.target.value })} />
        <button title=${S.remove || "Remove"}
          onClick=${() => postCmd("remove_http_destination", { destination_id: d.id })}
          dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>
        <div class="http-dest-headers">
          ${headers.map((hd, i) => html`
            <div class="http-header-row">
              <input type="text" value=${hd.name} placeholder=${S.http_header_name || "Name"}
                onChange=${(e) => edit(d, { headers: setName(headers, i, e.target.value) })} />
              <input type="text" value=${hd.value} placeholder=${S.http_header_value || "Value"}
                onChange=${(e) => edit(d, { headers: setValue(headers, i, e.target.value) })} />
              <button onClick=${() => edit(d, { headers: removeHeader(headers, i) })}
                title=${S.remove} dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>
            </div>`)}
          <button onClick=${() => edit(d, { headers: addHeader(headers) })}>${S.http_add_header || "+ header"}</button>
        </div>
      </div>`;
    })}
    <button onClick=${() => postCmd("add_http_destination", { name: "Destination", base_url: "https://" })}>
      ${S.http_add_dest || "Add destination"}</button>
  </div>`;
}
