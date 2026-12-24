// SPDX-License-Identifier: GPL-3.0
// Control tab: MIDI/OSC input bindings. Each row maps a source (learned or typed)
// to an action. Mold: osc_destinations.js, with a Dropdown-based action editor.
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";
import { postNoticed } from "/cmd_notice.mjs";
import { icon } from "/ui_icons.mjs";
import { Dropdown } from "/dropdown.js";
import { formatSource, emptySource, SOURCE_KINDS } from "/trigger_source.mjs";
import { cueOptionsWith } from "/cue_options.mjs";
import { intIn } from "/a11y.mjs";
import { fill } from "/i18n.mjs";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

// Every command in this panel speaks up when the host rejects it.
const post = (cmd, args, action) => postNoticed(postCmd, cmd, args, action, S);

const ACTION_KINDS = ["transport", "cue", "action_button", "command"];
const TRANSPORT_OPS = ["go", "panic", "pause", "resume", "next", "prev"];

function actionDefault(kind) {
  if (kind === "transport") return { op: "go" };
  if (kind === "cue") return { cue_id: "", mode: "go" };
  if (kind === "action_button") return { page: 0, row: 0, col: 0 };
  if (kind === "command") return { command: "", args: {} };
  return {};
}

export function TriggersPanel({ st, learningId, onLearn }) {
  if (!st.show) return null;
  const triggers = st.show.triggers || [];

  const editTrigger = (t, patch) =>
    post("edit_trigger", { trigger: { ...t, ...patch } }, S.act_edit_trigger);
  const editSource = (t, patch) => editTrigger(t, { source: { ...t.source, ...patch } });
  const setActionKind = (t, kind) => editTrigger(t, { action: { kind, params: actionDefault(kind) } });
  const setParam = (t, patch) =>
    editTrigger(t, { action: { kind: t.action.kind, params: { ...(t.action.params || {}), ...patch } } });

  const sourceEditor = (t) => {
    const s = t.source || {};
    if (s.kind === "osc")
      return html`<input type="text" class="bind-text" value=${s.address || ""}
        placeholder=${S.osc_address} title=${S.trigger_address}
        onChange=${(e) => editSource(t, { address: e.target.value })} />`;
    return html`
      <input type="number" min="1" max="16" class="bind-num" value=${s.channel || 1}
        title=${S.trigger_channel}
        onChange=${(e) => editSource(t, { channel: intIn(e.target.value, 1, 16) })} />
      <input type="number" min="0" max="127" class="bind-num" value=${s.number || 0}
        title=${S["number_" + s.kind] || S.trigger_number}
        onChange=${(e) => editSource(t, { number: intIn(e.target.value, 0, 127) })} />`;
  };

  const actionEditor = (t) => {
    const a = t.action || {};
    const p = a.params || {};
    if (a.kind === "transport")
      return html`<${Dropdown} id=${t.id + "-op"} value=${p.op || "go"} ariaLabel=${S.action_transport}
        options=${TRANSPORT_OPS.map((o) => ({ value: o, label: S["op_" + o] || o }))}
        onChange=${(v) => setParam(t, { op: v })} />`;
    if (a.kind === "cue")
      return html`
        <${Dropdown} id=${t.id + "-cue"} value=${p.cue_id || ""} placeholder=${S.trigger_pick_cue}
          ariaLabel=${S.action_cue} options=${cueOptionsWith(st.show, p.cue_id, S.obs_missing)}
          onChange=${(v) => setParam(t, { cue_id: v })} />
        <${Dropdown} id=${t.id + "-mode"} value=${p.mode || "go"} ariaLabel=${S.trigger_mode}
          options=${[{ value: "go", label: S.trigger_go }, { value: "select", label: S.trigger_select }]}
          onChange=${(v) => setParam(t, { mode: v })} />`;
    if (a.kind === "action_button")
      return html`
        ${["page", "row", "col"].map((k) => html`<input type="number" min="0" class="bind-num"
          value=${p[k] || 0} title=${S["cell_" + k]}
          onChange=${(e) => setParam(t, { [k]: intIn(e.target.value, 0, 999) })} />`)}`;
    if (a.kind === "command")
      return html`
        <input type="text" class="bind-text" value=${p.command || ""} placeholder=${S.trigger_command}
          title=${S.action_command}
          onChange=${(e) => setParam(t, { command: e.target.value })} />
        <input type="text" class="bind-text" value=${JSON.stringify(p.args || {})} placeholder="{}"
          title=${S.trigger_args}
          onChange=${(e) => {
            let args = null;
            try { args = JSON.parse(e.target.value || "{}"); } catch { /* marked below */ }
            e.target.setAttribute("aria-invalid", String(args === null));
            if (args !== null) setParam(t, { args });
          }} />`;
    return null;
  };

  // The host binds the OSC port during startup, when no panel is connected to
  // hear about it. If the port was taken, every osc binding below is dead and
  // this is the only place that says so.
  const osc = (st.hostStatus || {}).osc_input;
  const oscDown = osc && osc.active === false;

  return html`<div class="bind-panel triggers">
    ${oscDown ? html`<div class="tg-warning" role="alert">
      ${fill(S.trigger_osc_down, { port: osc.port })}</div>` : null}
    ${triggers.map((t) => html`
      <div class="bind-row trigger-row" key=${t.id}>
        <input type="checkbox" checked=${t.enabled !== false}
          title=${S.trigger_enabled}
          onChange=${(e) => editTrigger(t, { enabled: e.target.checked })} />
        <button class=${"tg-learn" + (learningId === t.id ? " learning" : "")}
          title=${S.trigger_learn} aria-pressed=${learningId === t.id ? "true" : "false"}
          onClick=${() => onLearn(t)}>
          ${learningId === t.id ? S.trigger_learning : formatSource(t.source, S)}</button>
        <${Dropdown} id=${t.id + "-skind"} value=${(t.source || {}).kind} ariaLabel=${S.trigger_source}
          options=${SOURCE_KINDS.map((k) => ({ value: k, label: S["source_" + k] || k }))}
          onChange=${(v) => editTrigger(t, { source: emptySource(v) })} />
        ${sourceEditor(t)}
        <span class="bind-arrow" aria-hidden="true">→</span>
        <${Dropdown} id=${t.id + "-akind"} value=${(t.action || {}).kind || "transport"}
          ariaLabel=${S.trigger_action}
          options=${ACTION_KINDS.map((k) => ({ value: k, label: S["action_" + k] || k }))}
          onChange=${(v) => setActionKind(t, v)} />
        ${actionEditor(t)}
        <button class="bind-rm" title=${S.remove}
          onClick=${() => post("remove_trigger", { trigger_id: t.id }, S.act_remove_trigger)}
          dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>
      </div>`)}
    <button class="bind-add" onClick=${() => post("add_trigger", {
      source: emptySource("midi_note"),
      action: { kind: "transport", params: { op: "go" } },
    }, S.act_add_trigger)}>${S.add_trigger}</button>
  </div>`;
}
