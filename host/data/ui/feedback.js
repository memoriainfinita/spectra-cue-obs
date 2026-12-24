// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";
import { postNoticed } from "/cmd_notice.mjs";
import { icon } from "/ui_icons.mjs";
import { Dropdown } from "/dropdown.js";
import { cueOptionsWith } from "/cue_options.mjs";
import { intIn } from "/a11y.mjs";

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

  const stateEditor = (f) => {
    const p = f.state.params || {};
    if (f.state.kind === "cue")
      return html`<${Dropdown} id=${f.id + ":cue"} value=${p.cue_id || ""}
        ariaLabel=${S.action_cue} placeholder=${S.trigger_pick_cue}
        options=${cueOptionsWith(st.show, p.cue_id, S.obs_missing)}
        onChange=${(v) => editState(f, { params: { cue_id: v } })} />`;
    if (f.state.kind === "action_button")
      return ["page", "row", "col"].map((k) => html`<input type="number" min="0" class="bind-num"
        title=${S["cell_" + k]} value=${p[k] || 0}
        onChange=${(e) => editState(f, { params: { ...p, [k]: intIn(e.target.value, 0, 999) } })} />`);
    return html`<${Dropdown} id=${f.id + ":op"} value=${p.op || "pause"} ariaLabel=${S.action_transport}
      options=${[{ value: "pause", label: S.feedback_paused },
                 { value: "resume", label: S.feedback_running }]}
      onChange=${(v) => editState(f, { params: { op: v } })} />`;
  };

  const outNum = (f, key, lo, hi, title) => html`<input type="number" min=${lo} max=${hi}
    class="bind-num" value=${f.output[key]} title=${title}
    onChange=${(e) => editOut(f, { [key]: intIn(e.target.value, lo, hi) })} />`;

  return html`<div class="bind-panel feedback-panel">
    ${rows.map((f) => html`
      <div class="bind-row feedback-row" key=${f.id}>
        <input type="checkbox" checked=${f.enabled} title=${S.trigger_enabled}
          onChange=${(e) => edit(f, { enabled: e.target.checked })} />
        <${Dropdown} id=${f.id + ":kind"} value=${f.state.kind} ariaLabel=${S.feedback_state}
          options=${STATE_KINDS.map((k) => ({ value: k, label: S["action_" + k] || k }))}
          onChange=${(v) => editState(f, { kind: v, params: {} })} />
        ${stateEditor(f)}
        <span class="bind-arrow" aria-hidden="true">→</span>
        <${Dropdown} id=${f.id + ":dest"} value=${f.output.destination}
          ariaLabel=${S.midi_pick_dest} placeholder=${S.midi_pick_dest}
          options=${dests.map((d) => ({ value: d.id, label: d.name || d.port_name }))}
          onChange=${(v) => editOut(f, { destination: v })} />
        <${Dropdown} id=${f.id + ":outtype"} value=${f.output.type} ariaLabel=${S.midi_msg_type}
          options=${OUT_TYPES.map((t) => ({ value: t, label: S["msg_" + t] || t }))}
          onChange=${(v) => editOut(f, { type: v })} />
        ${outNum(f, "channel", 1, 16, S.trigger_channel)}
        ${outNum(f, "number", 0, 127, S.trigger_number)}
        ${outNum(f, "on_value", 0, 127, S.feedback_on_value)}
        ${outNum(f, "off_value", 0, 127, S.feedback_off_value)}
        <button class="bind-rm" title=${S.remove}
          onClick=${() => post("remove_feedback", { feedback_id: f.id }, S.act_remove_feedback)}
          dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>
      </div>`)}
    <button class="bind-add" onClick=${() => post("add_feedback", {
      state: { kind: "cue", params: {} },
      output: { destination: dests[0] ? dests[0].id : "", type: "note_on",
                channel: 1, number: 0, on_value: 127, off_value: 0 } }, S.act_add_feedback)}>
      ${S.feedback_add}</button>
  </div>`;
}
