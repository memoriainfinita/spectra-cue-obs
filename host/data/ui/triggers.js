// SPDX-License-Identifier: GPL-3.0
// Control tab: MIDI/OSC input bindings. Each row maps a source (learned or typed)
// to an action. Mold: osc_destinations.js, with a Dropdown-based action editor.
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";
import { postNoticed } from "/cmd_notice.mjs";
import { icon } from "/ui_icons.mjs";
import { Dropdown } from "/dropdown.js";
import { formatSource, emptySource } from "/trigger_source.mjs";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

// Every command in this panel speaks up when the host rejects it.
const post = (cmd, args, action) => postNoticed(postCmd, cmd, args, action, S);


const SOURCE_KINDS = ["midi_note", "midi_cc", "midi_pc", "osc"];
const ACTION_KINDS = ["transport", "cue", "action_button", "command"];
const TRANSPORT_OPS = ["go", "panic", "pause", "resume", "next", "prev"];

function actionDefault(kind) {
  if (kind === "transport") return { op: "go" };
  if (kind === "cue") return { cue_id: "", mode: "go" };
  if (kind === "action_button") return { page: 0, row: 0, col: 0 };
  if (kind === "command") return { command: "", args: {} };
  return {};
}

function flattenCues(show) {
  const out = [];
  const walk = (cues) => {
    for (const c of cues || []) {
      out.push({ value: c.id, label: `${c.number || ""} ${c.name || ""}`.trim() || c.id });
      walk(c.children);
    }
  };
  for (const l of show.lists || []) walk(l.cues);
  return out;
}

function summarizeAction(a) {
  if (!a || !a.kind) return "—";
  const p = a.params || {};
  if (a.kind === "transport") return p.op || "go";
  if (a.kind === "cue") return `cue ${p.cue_id || "?"} (${p.mode || "go"})`;
  if (a.kind === "action_button") return `button ${p.page},${p.row},${p.col}`;
  if (a.kind === "command") return p.command || "command";
  return a.kind;
}

export function TriggersPanel({ st, learningId, onLearn }) {
  if (!st.show) return null;
  const triggers = st.show.triggers || [];
  const cueOptions = flattenCues(st.show);

  const editTrigger = (t, patch) =>
    post("edit_trigger", { trigger: { ...t, ...patch } }, S.act_edit_trigger);
  const editSource = (t, patch) => editTrigger(t, { source: { ...t.source, ...patch } });
  const setActionKind = (t, kind) => editTrigger(t, { action: { kind, params: actionDefault(kind) } });
  const setParam = (t, patch) =>
    editTrigger(t, { action: { kind: t.action.kind, params: { ...(t.action.params || {}), ...patch } } });

  const sourceEditor = (t) => {
    const s = t.source || {};
    if (s.kind === "osc")
      return html`<input type="text" class="tg-addr" value=${s.address || ""}
        placeholder=${S.osc_address || "/address"}
        onChange=${(e) => editSource(t, { address: e.target.value })} />`;
    return html`
      <input type="number" min="1" max="16" class="tg-num" value=${s.channel || 0}
        title=${S.trigger_channel || "Channel"}
        onChange=${(e) => editSource(t, { channel: parseInt(e.target.value, 10) || 0 })} />
      <input type="number" min="0" max="127" class="tg-num" value=${s.number || 0}
        title=${S.trigger_number || "Note / CC #"}
        onChange=${(e) => editSource(t, { number: parseInt(e.target.value, 10) || 0 })} />`;
  };

  const actionEditor = (t) => {
    const a = t.action || {};
    const p = a.params || {};
    if (a.kind === "transport")
      return html`<${Dropdown} id=${t.id + "-op"} value=${p.op || "go"}
        options=${TRANSPORT_OPS.map((o) => ({ value: o, label: o }))}
        onChange=${(v) => setParam(t, { op: v })} />`;
    if (a.kind === "cue")
      return html`
        <${Dropdown} id=${t.id + "-cue"} value=${p.cue_id || ""} placeholder=${S.trigger_pick_cue || "Cue"}
          options=${cueOptions} onChange=${(v) => setParam(t, { cue_id: v })} />
        <${Dropdown} id=${t.id + "-mode"} value=${p.mode || "go"}
          options=${[{ value: "go", label: S.trigger_go || "Go" }, { value: "select", label: S.trigger_select || "Standby" }]}
          onChange=${(v) => setParam(t, { mode: v })} />`;
    if (a.kind === "action_button")
      return html`
        ${["page", "row", "col"].map((k) => html`<input type="number" min="0" class="tg-num"
          value=${p[k] || 0} title=${k}
          onChange=${(e) => setParam(t, { [k]: parseInt(e.target.value, 10) || 0 })} />`)}`;
    if (a.kind === "command")
      return html`
        <input type="text" class="tg-cmd" value=${p.command || ""} placeholder=${S.trigger_command || "command"}
          onChange=${(e) => setParam(t, { command: e.target.value })} />
        <input type="text" class="tg-args" value=${JSON.stringify(p.args || {})} placeholder="{}"
          onChange=${(e) => { try { setParam(t, { args: JSON.parse(e.target.value || "{}") }); e.target.classList.remove("bad"); }
                              catch { e.target.classList.add("bad"); } }} />`;
    return null;
  };

  // The host binds the OSC port during startup, when no panel is connected to
  // hear about it. If the port was taken, every osc binding below is dead and
  // this is the only place that says so.
  const osc = (st.hostStatus || {}).osc_input;
  const oscDown = osc && osc.active === false;

  return html`<div class="triggers">
    ${oscDown ? html`<div class="tg-warning">
      ${(S.trigger_osc_down || "OSC input is off: port {port} is in use by another program.")
        .replace("{port}", String(osc.port))}</div>` : null}
    ${triggers.map((t) => html`
      <div class="trigger-row" key=${t.id}>
        <input type="checkbox" checked=${t.enabled !== false}
          title=${S.trigger_enabled || "On"}
          onChange=${(e) => editTrigger(t, { enabled: e.target.checked })} />
        <button class=${"tg-learn" + (learningId === t.id ? " learning" : "")}
          onClick=${() => onLearn(t)}>
          ${learningId === t.id ? (S.trigger_learning || "Listening…") : formatSource(t.source)}</button>
        ${sourceEditor(t)}
        <${Dropdown} id=${t.id + "-akind"} value=${(t.action || {}).kind || "transport"}
          options=${ACTION_KINDS.map((k) => ({ value: k, label: S["action_" + k] || k }))}
          onChange=${(v) => setActionKind(t, v)} />
        ${actionEditor(t)}
        <span class="tg-summary">${summarizeAction(t.action)}</span>
        <button title=${S.remove || "Remove"}
          onClick=${() => post("remove_trigger", { trigger_id: t.id }, S.act_remove_trigger)}
          dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>
      </div>`)}
    <button onClick=${() => post("add_trigger", {
      source: emptySource("midi_note"),
      action: { kind: "transport", params: { op: "go" } },
    }, S.act_add_trigger)}>${S.add_trigger || "Add binding"}</button>
  </div>`;
}
