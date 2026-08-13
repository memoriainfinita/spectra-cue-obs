// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";
import { postNoticed } from "/cmd_notice.mjs";
import { icon } from "/ui_icons.mjs";
import { Dropdown } from "/dropdown.js";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

// Every command in this panel speaks up when the host rejects it.
const post = (cmd, args, action) => postNoticed(postCmd, cmd, args, action, S);


const STATE_KINDS = ["cue", "action_button", "transport"];
const OUT_TYPES = ["note_on", "cc"];

export function FeedbackPanel({ st }) {
  if (!st.show) return null;
  const rows = st.show.feedback || [];
  const dests = st.show.midi_destinations || [];
  const edit = (f, patch) =>
    post("edit_feedback", { feedback: { ...f, ...patch } }, S.act_edit_feedback);
  const editOut = (f, patch) => edit(f, { output: { ...f.output, ...patch } });
  const editState = (f, patch) => edit(f, { state: { ...f.state, ...patch } });
  const num = (e) => parseInt(e.target.value, 10);
  return html`<div class="feedback-panel">
    ${rows.map((f) => html`
      <div class="feedback-row">
        <input type="checkbox" checked=${f.enabled}
          onChange=${(e) => edit(f, { enabled: e.target.checked })} />
        <${Dropdown} id=${f.id + ":kind"} value=${f.state.kind}
          options=${STATE_KINDS.map((k) => ({ value: k, label: k }))}
          onChange=${(v) => editState(f, { kind: v, params: {} })} />
        ${f.state.kind === "cue"
          ? html`<input type="text" placeholder="cue id" value=${f.state.params.cue_id || ""}
              onChange=${(e) => editState(f, { params: { cue_id: e.target.value } })} />`
          : f.state.kind === "action_button"
          ? html`<input type="number" placeholder="page" value=${f.state.params.page || 0}
                onChange=${(e) => editState(f, { params: { ...f.state.params, page: num(e) } })} />
              <input type="number" placeholder="row" value=${f.state.params.row || 0}
                onChange=${(e) => editState(f, { params: { ...f.state.params, row: num(e) } })} />
              <input type="number" placeholder="col" value=${f.state.params.col || 0}
                onChange=${(e) => editState(f, { params: { ...f.state.params, col: num(e) } })} />`
          : html`<${Dropdown} id=${f.id + ":op"} value=${f.state.params.op || "pause"}
              options=${[{ value: "pause", label: "paused" },
                         { value: "resume", label: "running" }]}
              onChange=${(v) => editState(f, { params: { op: v } })} />`}
        <${Dropdown} id=${f.id + ":dest"} value=${f.output.destination}
          options=${dests.map((d) => ({ value: d.id, label: d.name }))}
          onChange=${(v) => editOut(f, { destination: v })} />
        <${Dropdown} id=${f.id + ":outtype"} value=${f.output.type}
          options=${OUT_TYPES.map((t) => ({ value: t, label: t }))}
          onChange=${(v) => editOut(f, { type: v })} />
        <input type="number" min="1" max="16" value=${f.output.channel}
          onChange=${(e) => editOut(f, { channel: num(e) })} title="ch" />
        <input type="number" min="0" max="127" value=${f.output.number}
          onChange=${(e) => editOut(f, { number: num(e) })} title="note/cc" />
        <input type="number" min="0" max="127" value=${f.output.on_value}
          onChange=${(e) => editOut(f, { on_value: num(e) })} title="on" />
        <input type="number" min="0" max="127" value=${f.output.off_value}
          onChange=${(e) => editOut(f, { off_value: num(e) })} title="off" />
        <button title=${S.remove || "Remove"}
          onClick=${() => post("remove_feedback", { feedback_id: f.id }, S.act_remove_feedback)}
          dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>
      </div>`)}
    <button onClick=${() => post("add_feedback", {
      state: { kind: "cue", params: {} },
      output: { destination: dests[0] ? dests[0].id : "", type: "note_on",
                channel: 1, number: 0, on_value: 127, off_value: 0 } }, S.act_add_feedback)}>
      ${S.feedback_add || "Add feedback"}</button>
  </div>`;
}
