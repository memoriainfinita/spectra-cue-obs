// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

const STATE_KINDS = ["cue", "action_button", "transport"];
const OUT_TYPES = ["note_on", "cc"];

export function FeedbackPanel({ st }) {
  if (!st.show) return null;
  const rows = st.show.feedback || [];
  const dests = st.show.midi_destinations || [];
  const edit = (f, patch) =>
    postCmd("edit_feedback", { feedback: { ...f, ...patch } });
  const editOut = (f, patch) => edit(f, { output: { ...f.output, ...patch } });
  const editState = (f, patch) => edit(f, { state: { ...f.state, ...patch } });
  const num = (e) => parseInt(e.target.value, 10);
  return html`<div class="feedback-panel">
    ${rows.map((f) => html`
      <div class="feedback-row">
        <input type="checkbox" checked=${f.enabled}
          onChange=${(e) => edit(f, { enabled: e.target.checked })} />
        <select value=${f.state.kind}
          onChange=${(e) => editState(f, { kind: e.target.value, params: {} })}>
          ${STATE_KINDS.map((k) => html`<option value=${k}>${k}</option>`)}
        </select>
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
          : html`<select value=${f.state.params.op || "pause"}
              onChange=${(e) => editState(f, { params: { op: e.target.value } })}>
                <option value="pause">paused</option><option value="resume">running</option>
              </select>`}
        <select value=${f.output.destination}
          onChange=${(e) => editOut(f, { destination: e.target.value })}>
          ${dests.map((d) => html`<option value=${d.id}>${d.name}</option>`)}
        </select>
        <select value=${f.output.type} onChange=${(e) => editOut(f, { type: e.target.value })}>
          ${OUT_TYPES.map((t) => html`<option value=${t}>${t}</option>`)}
        </select>
        <input type="number" min="1" max="16" value=${f.output.channel}
          onChange=${(e) => editOut(f, { channel: num(e) })} title="ch" />
        <input type="number" min="0" max="127" value=${f.output.number}
          onChange=${(e) => editOut(f, { number: num(e) })} title="note/cc" />
        <input type="number" min="0" max="127" value=${f.output.on_value}
          onChange=${(e) => editOut(f, { on_value: num(e) })} title="on" />
        <input type="number" min="0" max="127" value=${f.output.off_value}
          onChange=${(e) => editOut(f, { off_value: num(e) })} title="off" />
        <button title=${S.remove || "Remove"}
          onClick=${() => postCmd("remove_feedback", { feedback_id: f.id })}>✕</button>
      </div>`)}
    <button onClick=${() => postCmd("add_feedback", {
      state: { kind: "cue", params: {} },
      output: { destination: dests[0] ? dests[0].id : "", type: "note_on",
                channel: 1, number: 0, on_value: 127, off_value: 0 } })}>
      ${S.feedback_add || "Add feedback"}</button>
  </div>`;
}
