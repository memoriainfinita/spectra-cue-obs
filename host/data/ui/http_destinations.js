// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";
import { postNoticed } from "/cmd_notice.mjs";
import { icon } from "/ui_icons.mjs";
import { parseHeaders, addHeader, removeHeader, setName, setValue } from "/http_headers.mjs";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

// Every command in this panel speaks up when the host rejects it.
const post = (cmd, args, action) => postNoticed(postCmd, cmd, args, action, S);


// Named HTTP output targets (base_url + default headers). Mold: osc_destinations.js.
export function HttpDestinationsPanel({ st }) {
  if (!st.show) return null;
  const dests = st.show.http_destinations || [];
  const edit = (d, patch) =>
    post("edit_http_destination", {
      destination: { id: d.id, name: d.name, base_url: d.base_url, headers: d.headers || [], ...patch },
    }, S.act_edit_destination);
  return html`<div class="http-dests">
    ${dests.map((d) => {
      const headers = parseHeaders(d.headers);
      return html`
      <div class="http-dest-row">
        <input type="text" value=${d.name} placeholder=${S.http_name} title=${S.http_name}
          onChange=${(e) => edit(d, { name: e.target.value })} />
        <input type="text" value=${d.base_url} placeholder=${S.http_base_url} title=${S.http_base_url}
          onChange=${(e) => edit(d, { base_url: e.target.value })} />
        <button title=${S.remove || "Remove"}
          onClick=${() => post("remove_http_destination", { destination_id: d.id }, S.act_remove_destination)}
          dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>
        <div class="http-dest-headers">
          ${headers.map((hd, i) => html`
            <div class="http-header-row">
              <input type="text" value=${hd.name} placeholder=${S.http_header_name} title=${S.http_header_name}
                onChange=${(e) => edit(d, { headers: setName(headers, i, e.target.value) })} />
              <input type="text" value=${hd.value} placeholder=${S.http_header_value} title=${S.http_header_value}
                onChange=${(e) => edit(d, { headers: setValue(headers, i, e.target.value) })} />
              <button onClick=${() => edit(d, { headers: removeHeader(headers, i) })}
                title=${S.remove} dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>
            </div>`)}
          <button onClick=${() => edit(d, { headers: addHeader(headers) })}>${S.http_add_header || "+ header"}</button>
        </div>
      </div>`;
    })}
    <button onClick=${() => post("add_http_destination", { name: S.default_destination, base_url: "https://" }, S.act_add_destination)}>
      ${S.http_add_dest || "Add destination"}</button>
  </div>`;
}
