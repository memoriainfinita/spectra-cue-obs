// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";
import { toDb, volToPos, posToVol } from "/fader.js";
import { formatMs, parseTime } from "/timefmt.mjs";
import { resolveButtonCue, activeSet } from "/action_buttons.mjs";
import { Dropdown } from "/dropdown.js";
import { obsOptions, stalePresent } from "/obs_fields.mjs";
import { parseArgs, addArg, removeArg, setType, setValue, TYPES } from "/osc_args.mjs";
import { parseHeaders, addHeader, removeHeader,
         setName as setHeaderName, setValue as setHeaderValue } from "/http_headers.mjs";
import { parseMessages, addMessage, removeMessage, setField, TYPES as MIDI_TYPES } from "/midi_messages.mjs";
import { chokeOptions } from "/choke_groups.mjs";
import { PALETTE, hex } from "/cue_color.mjs";
import { propLabel, enumLabel, typeLabel } from "/i18n.mjs";
import { intIn } from "/a11y.mjs";
import { icon } from "/ui_icons.mjs";
import { isMixed, commonOf, commonParam, homogeneousType, commonProperties,
         editBody } from "/multi_edit.mjs";
import { isLocalHost } from "/is_local.mjs";
import { mediaIn, ownDuration, outPoint } from "/media_window.mjs";

const html = htm.bind(h);

// Both file pickers open a native dialog on the machine that runs OBS, so the
// host refuses them off loopback (bridge_routes.cpp: pick_file, import_media).
// Off loopback the button says why instead of doing nothing.
const IS_LOCAL = isLocalHost(location.hostname);
let S = {};
export function setStrings(s) { S = s; }

// Curve shapes offered for per-cue fades (core presets; custom is not authored
// from the UI). Options read S at call time so labels follow the loaded locale.
const CURVE_SHAPES = ["linear", "ease_in", "ease_out", "s_curve"];
const curveOptions = () =>
  CURVE_SHAPES.map((v) => ({ value: v, label: S["curve_" + v] || v }));

function findCue(cues, id) {
  for (const c of cues) {
    if (c.id === id) return c;
    const hit = findCue(c.children || [], id);
    if (hit) return hit;
  }
  return null;
}

// Ids the funnel writes to: the whole selected set, or just the anchor when the
// field is per-cue. Module state and not a prop, so the field components can
// call commit with nothing but the anchor cue.
let TARGETS = [];
function setTargets(ids) { TARGETS = ids; }

// edit_cues is all-or-nothing and refuses the whole batch if one id is already
// gone (need_cue_ids), which is exactly what the other panel deleting a cue
// looks like. Without this the edit would fail in total silence.
let NOTIFY = () => {};
export function setNotifier(fn) { NOTIFY = fn; }

async function send(ids, sections) {
  const r = await postCmd("edit_cues", editBody(ids, sections));
  if (!r.ok) NOTIFY(S.edit_failed || "Edit failed", "error");
  return r;
}

// The single funnel every field edit goes through. unset names top-level keys
// to remove: an absent key is how the model says "no duration of its own", and
// a merge cannot express a deletion.
function commit(cue, patch, unset = []) {
  send(TARGETS.length ? TARGETS : [cue.id], { patch, unset });
}
function commitParams(cue, obj, unset = []) {
  send(TARGETS.length ? TARGETS : [cue.id], { paramsPatch: obj, paramsUnset: unset });
}
// Number is unique per show, so it stays a one-cue edit: edit_cues rejects it
// outright and edit_cue is where the duplicate check lives.
function commitNumber(cue, number) {
  postCmd("edit_cue", { cue: { ...cue, number } });
}

// Uncontrolled input that survives repaints while typing but remounts when
// the store value changes underneath (undo, external edit).
function Field({ id, value, onCommit, type = "text", extra, mixed }) {
  const ex = extra || {};   // a null extra (descriptor with no constraints) must not throw
  return html`<input key=${id + ":" + (mixed ? "~" : String(value))} type=${type}
    class=${mixed ? "mixed" : null}
    placeholder=${mixed ? (S.insp_mixed || "—") : null}
    title=${mixed ? S.insp_mixed_title : null}
    defaultValue=${mixed || value == null ? "" : value}
    min=${ex.min} max=${ex.max} step="any"
    onBlur=${(e) => {
      // An untouched mixed field must write nothing: blurring it would
      // otherwise clear the value on every cue in the set.
      if (mixed && e.target.value === "") return;
      onCommit(e.target.value);
    }}
    onKeyDown=${(e) => { if (e.key === "Enter") e.target.blur(); }} />`;
}

function num(v, fallback) {
  const n = parseFloat(v);
  return Number.isFinite(n) ? n : fallback;
}

// Time entry: shows "1:23.5" / "5.25s", accepts those plus plain ms (timefmt).
// onCommit receives ms or null (empty/invalid input). With clears, null is an
// instruction (drop the value), so it only comes from emptying the field: text
// that is no time, or leaving the field as it was, commits nothing.
function TimeField({ id, valueMs, onCommit, mixed, clears }) {
  return html`<${Field} id=${id} value=${formatMs(valueMs)} mixed=${mixed}
    onCommit=${(v) => {
      const ms = parseTime(v);
      if (clears && (v === formatMs(valueMs) || (ms == null && v.trim()))) return;
      onCommit(ms);
    }} />`;
}

// The mixed marker for a field that carries it on the label. The structure
// editors (sends, osc args, headers, midi messages) edit a shape, not a value,
// and editing any row replaces the whole shape on every cue.
function MixedTag({ on }) {
  return on ? html`<span class="mixed-tag"
    title=${S.insp_mixed_title}>${S.insp_mixed || "—"}</span>` : null;
}

// Module scope on purpose: a component defined inside a render function gets a
// new identity on every draw, and preact would unmount and remount the whole
// <details> subtree each time -- losing focus mid-typing in any field inside.
//
// The open state is driven entirely from props: the summary click is cancelled
// and the toggle reported instead. The native <details> toggle event would be
// the obvious route, but nothing else in this codebase relies on preact
// lower-casing an on* prop into a non-bubbling listener, and a silent miss there
// would mean the collapsed state simply never persists.
function Section({ id, title, open, onToggle, children }) {
  const isOpen = open !== false;
  return html`<details open=${isOpen}>
    <summary onClick=${(e) => { e.preventDefault(); onToggle && onToggle(id, !isOpen); }}>
      ${title}</summary>${children}
  </details>`;
}

// Colour goes through color_cue, not edit_cue: on a group the command carries
// the whole descendance, so clearing a twelve-cue group is one undo press.
function ColorField({ cue, colorIds }) {
  // Colouring one cue is the same command with a one-element list, so there is
  // no second code path to keep in step. The caller decides which ids those
  // are: with an Action Button selected they are not the list selection.
  const set = (color) => postCmd("color_cue", { cue_ids: colorIds, color });
  return html`<div class="color-field">
    <button type="button" class=${"color-swatch none" + (cue.color ? "" : " on")}
      title=${S.f_color_none} aria-pressed=${String(!cue.color)}
      onClick=${() => set(0)}></button>
    ${PALETTE.map((p) => html`<button type="button" key=${p.name}
      class=${"color-swatch" + (cue.color === p.value ? " on" : "")}
      style=${`background:${hex(p.value)}`} title=${S["color_" + p.name]}
      aria-pressed=${String(cue.color === p.value)}
      onClick=${() => set(p.value)}></button>`)}
    <input type="color" class="color-custom" title=${S.f_color_custom}
      key=${cue.id + ":color:" + cue.color} value=${hex(cue.color)}
      onChange=${(e) => set(parseInt(e.target.value.slice(1), 16))} />
  </div>`;
}

function IdentityFields({ cue, cues, colorIds }) {
  // Number and name stay on the anchor (a number is unique per show), so they
  // never read mixed: they are showing one cue on purpose.
  const notes = commonOf(cues, (c) => c.notes);
  return html`<div class="insp-fields">
    <label>${S.f_number}<${Field} id=${cue.id + ":number"} value=${cue.number}
      onCommit=${(v) => commitNumber(cue, v)} /></label>
    <label>${S.f_name}<${Field} id=${cue.id + ":name"} value=${cue.name}
      onCommit=${(v) => send([cue.id], { patch: { name: v } })} /></label>
    <label>${S.f_notes}<${Field} id=${cue.id + ":notes"}
      value=${isMixed(notes) ? null : notes} mixed=${isMixed(notes)}
      onCommit=${(v) => commit(cue, { notes: v })} /></label>
    <label>${S.f_color}<${ColorField} cue=${cue} colorIds=${colorIds} /></label>
  </div>`;
}

function TimingFields({ cue, cues }) {
  // Every cue in the set has to admit fades, not just the anchor: a set holding
  // a group or a control cue would otherwise be offered fields that do not
  // apply to all of them, and the shared commit would write them anyway.
  const showFades = cues.every(
    (c) => (!c.group_mode || c.group_mode === "none") && c.type !== "control");
  const pre = commonOf(cues, (c) => c.pre_wait_ms);
  const dur = commonOf(cues, ownDuration);
  const post = commonOf(cues, (c) => c.post_wait_ms);
  const fin = commonOf(cues, (c) => c.fade_in);
  const fout = commonOf(cues, (c) => c.fade_out);
  return html`<div class="insp-fields">
    <label>${S.f_prewait}<${TimeField} id=${cue.id + ":pre"}
      valueMs=${isMixed(pre) ? null : pre} mixed=${isMixed(pre)}
      onCommit=${(ms) => commit(cue, { pre_wait_ms: ms == null ? 0 : ms })} /></label>
    <label>${S.f_duration}<${TimeField} id=${cue.id + ":dur"} clears=${true}
      valueMs=${isMixed(dur) ? null : dur} mixed=${isMixed(dur)}
      onCommit=${(ms) => ms == null ? commit(cue, {}, ["duration_ms"])
                                    : commit(cue, { duration_ms: ms })} /></label>
    <label>${S.f_postwait}<${TimeField} id=${cue.id + ":post"}
      valueMs=${isMixed(post) ? null : post} mixed=${isMixed(post)}
      onCommit=${(ms) => commit(cue, { post_wait_ms: ms == null ? 0 : ms })} /></label>
    ${showFades ? html`
      <label>${S.f_fade_in}<${TimeField} id=${cue.id + ":fin"}
        valueMs=${isMixed(fin) ? null : (fin ? fin.duration_ms : null)} mixed=${isMixed(fin)}
        onCommit=${(ms) => (ms != null && ms > 0)
          ? commit(cue, { fade_in: { duration_ms: ms,
              ...(cue.fade_in?.curve ? { curve: cue.fade_in.curve } : {}) } })
          : commit(cue, {}, ["fade_in"])} /></label>
      ${!isMixed(fin) && fin && fin.duration_ms > 0 ? html`
        <label>${S.f_fade_in_curve}<${Dropdown} id=${cue.id + ":fincurve"}
          value=${fin.curve?.shape || "linear"} options=${curveOptions()}
          onChange=${(shape) => commit(cue, {
            fade_in: { duration_ms: fin.duration_ms, curve: shape } })} /></label>` : null}
      <label>${S.f_fade_out}<${TimeField} id=${cue.id + ":fout"}
        valueMs=${isMixed(fout) ? null : (fout ? fout.duration_ms : null)} mixed=${isMixed(fout)}
        onCommit=${(ms) => (ms != null && ms > 0)
          ? commit(cue, { fade_out: { duration_ms: ms,
              ...(cue.fade_out?.curve ? { curve: cue.fade_out.curve } : {}) } })
          : commit(cue, {}, ["fade_out"])} /></label>
      ${!isMixed(fout) && fout && fout.duration_ms > 0 ? html`
        <label>${S.f_fade_out_curve}<${Dropdown} id=${cue.id + ":foutcurve"}
          value=${fout.curve?.shape || "linear"} options=${curveOptions()}
          onChange=${(shape) => commit(cue, {
            fade_out: { duration_ms: fout.duration_ms, curve: shape } })} /></label>` : null}` : null}
  </div>`;
}

// Choke group: an integer in the model, a pick list here. "New group" offers the
// first free number so creating one never means typing a number that might
// already be taken.
function ChokeField({ cue, cues, st }) {
  const current = cue.choke_group || 0;
  const mixed = isMixed(commonOf(cues, (c) => c.choke_group || 0));
  const label = (o) => {
    if (o.kind === "none") return S.choke_none || "None";
    if (o.kind === "new") return (S.choke_new || "New group") + " (" + o.value + ")";
    return (S.choke_group_n || "Group") + " " + o.value;
  };
  const options = chokeOptions(st.show, current)
    .map((o) => ({ value: String(o.value), label: label(o) }));
  return html`<label>${S.f_choke_group}<${Dropdown} id=${cue.id + ":choke"}
    value=${mixed ? undefined : String(current)} placeholder=${S.insp_mixed}
    options=${options}
    onChange=${(v) => commit(cue, { choke_group: parseInt(v, 10) || 0 })} /></label>`;
}

function BehaviorFields({ cue, cues, st }) {
  const next = commonOf(cues, (c) => c.next_action);
  const rt = commonOf(cues, (c) => c.retrigger || "restart");
  const armed = commonOf(cues, (c) => c.armed !== false);
  const gm = commonOf(cues, (c) => c.group_mode);
  const plr = commonOf(cues, (c) => c.playlist_repeat === true);
  const pls = commonOf(cues, (c) => c.playlist_shuffle === true);
  return html`<div class="insp-fields">
    <label>${S.f_next}<${Dropdown} id=${cue.id + ":next"}
      value=${isMixed(next) ? undefined : next} placeholder=${S.insp_mixed}
      options=${["do_nothing", "trigger_after_postwait", "trigger_after_end"].map((v) =>
        ({ value: v, label: S["na_" + v] || v.replaceAll("_", " ") }))}
      onChange=${(v) => commit(cue, { next_action: v })} /></label>
    <label>${S.f_retrigger}<${Dropdown} id=${cue.id + ":retrigger"}
      value=${isMixed(rt) ? undefined : rt} placeholder=${S.insp_mixed}
      options=${["restart", "new_instance", "ignore"].map((v) =>
        ({ value: v, label: S["rt_" + v] || v }))}
      onChange=${(v) => commit(cue, { retrigger: v })} /></label>
    ${/* indeterminate is a DOM property with no attribute, so it goes through a
          ref rather than trusting preact to assign it */ ""}
    <label>${S.f_armed}<input type="checkbox" checked=${armed === true}
      ref=${(el) => { if (el) el.indeterminate = isMixed(armed); }}
      onChange=${(e) => commit(cue, { armed: e.target.checked })} /></label>
    <${ChokeField} cue=${cue} cues=${cues} st=${st} />
    ${cue.group_mode && cue.group_mode !== "none" ? html`<label>${S.f_group_mode}
      <${Dropdown} id=${cue.id + ":groupmode"}
        value=${isMixed(gm) ? undefined : cue.group_mode} placeholder=${S.insp_mixed}
        options=${["timeline", "start_first_enter", "start_first_exit", "playlist"].map((v) =>
          ({ value: v, label: S["gm_" + v] || v.replaceAll("_", " ") }))}
        onChange=${(v) => commit(cue, { group_mode: v })} /></label>` : null}
    ${cue.group_mode === "playlist" ? html`
      <label>${S.f_playlist_repeat}<input type="checkbox" class="pl-repeat"
        checked=${plr === true}
        ref=${(el) => { if (el) el.indeterminate = isMixed(plr); }}
        onChange=${(e) => commit(cue, { playlist_repeat: e.target.checked })} /></label>
      <label>${S.f_playlist_shuffle}<input type="checkbox" class="pl-shuffle"
        checked=${pls === true}
        ref=${(el) => { if (el) el.indeterminate = isMixed(pls); }}
        onChange=${(e) => commit(cue, { playlist_shuffle: e.target.checked })} /></label>` : null}
  </div>`;
}

// Non-group cues a fade can act on, excluding the fade itself.
function cueOptions(show, selfId) {
  const out = [];
  const walk = (cues) => cues.forEach((c) => {
    if ((!c.group_mode || c.group_mode === "none") && c.id !== selfId)
      out.push({ value: c.id, label: c.number + " · " + (c.name || typeLabel(S, c.type)) });
    if (c.children) walk(c.children);
  });
  (show.lists || []).forEach((l) => walk(l.cues));
  return out;
}

// show_when in a descriptor's extra hides the field unless the cue's params
// match (e.g. fade settings only while action == "fade"). A list value means
// any of those values.
function propVisible(cue, prop) {
  const sw = prop.extra && prop.extra.show_when;
  if (!sw) return true;
  return Object.entries(sw).every(([k, v]) => {
    const cur = (cue.params || {})[k];
    return Array.isArray(v) ? v.includes(cur) : cur === v;
  });
}

function TypeField({ cue, cues, prop, buses, st, store }) {
  // Conventions: kind "file" on key "file" and kind "cue" both edit cue.target.
  const label = propLabel(S, cue.type, prop);
  const isTarget = prop.key === "file" || prop.kind === "cue";
  const common = isTarget ? commonOf(cues, (c) => c.target) : commonParam(cues, prop.key);
  const mixed = isMixed(common);
  const value = mixed ? undefined : common;
  const set = (v) => isTarget ? commit(cue, { target: v })
                              : commitParams(cue, { [prop.key]: v });
  switch (prop.kind) {
    case "number": {
      const ex = prop.extra || {};
      const clamp = (n) => {
        if (ex.min != null && n < ex.min) n = ex.min;
        if (ex.max != null && n > ex.max) n = ex.max;
        return n;
      };
      if (prop.key.endsWith("_ms"))   // millisecond params get time entry (timefmt)
        return html`<label>${label}<${TimeField} id=${cue.id + ":" + prop.key}
          valueMs=${mixed ? null : value} mixed=${mixed}
          onCommit=${(ms) => set(clamp(ms == null ? 0 : ms))} /></label>`;
      return html`<label>${label}<${Field} id=${cue.id + ":" + prop.key} type="number"
        value=${mixed ? null : value} mixed=${mixed} extra=${prop.extra}
        onCommit=${(v) => set(clamp(num(v, mixed ? 0 : value)))} /></label>`;
    }
    case "fader": {
      // Cubic fader + dB readout, matching the bus panel. Tops out at unity
      // (0 dB): the slider cannot over-amplify. Commits linear volume on release;
      // the dB label tracks the drag imperatively (no per-frame edit_cue).
      // A slider cannot be blank, so a mixed set shows the anchor's position
      // and says mixed in the dB readout. Moving it commits to every cue.
      const anchorV = (cue.params || {})[prop.key];
      const v = mixed ? (anchorV == null ? 1 : anchorV) : (value == null ? 1 : value);
      return html`<label>${label}<${MixedTag} on=${mixed} />
        <span class="fader-field">
          <input type="range" min="0" max="1" step="0.005" value=${volToPos(v)}
            onInput=${(e) => { const s = e.target.nextElementSibling;
              if (s) s.textContent = toDb(posToVol(parseFloat(e.target.value))); }}
            onChange=${(e) => set(posToVol(parseFloat(e.target.value)))} />
          <span class="fader-db">${mixed ? (S.insp_mixed || "—") : toDb(v)}</span>
        </span></label>`;
    }
    case "bool":
      return html`<label>${label}<input type="checkbox" checked=${value === true}
        ref=${(el) => { if (el) el.indeterminate = mixed; }}
        onChange=${(e) => set(e.target.checked)} /></label>`;
    case "string":
      return html`<label>${label}<${Field} id=${cue.id + ":" + prop.key}
        value=${mixed ? null : value} mixed=${mixed} onCommit=${set} /></label>`;
    case "enum": {
      // The values come from the cue type's C++ descriptor; one with no label in
      // the strings (a third-party type) is shown as it is. An unset param falls
      // back to the first value.
      const values = prop.extra?.values || [];
      return html`<label>${label}<${Dropdown} id=${cue.id + ":" + prop.key}
        value=${mixed ? undefined : (value || values[0] || "")}
        placeholder=${mixed ? S.insp_mixed : null}
        options=${values.map((v) => ({ value: v, label: enumLabel(S, v) }))}
        onChange=${set} /></label>`;
    }
    case "file":
      return html`<label>${label}<${MixedTag} on=${mixed} />
        <span class="file-field">
          <${Field} id=${cue.id + ":" + prop.key} value=${mixed ? null : value}
            mixed=${mixed} onCommit=${set} />
          <button disabled=${!IS_LOCAL} title=${IS_LOCAL ? "" : S.file_local_only}
            onClick=${async () => {
            if (!isTarget) {                       // non-target file field: plain pick
              const r = await postCmd("pick_file", { filters: prop.extra?.filters || "" });
              if (r.ok && r.data && r.data.path) set(r.data.path);
              // Cancelling is an answer, not a failure; anything else was silent.
              // dialog_busy is neither: the dialog this asked for is already on
              // screen (the host opens one at a time), so nothing went wrong.
              else if (r.error && r.error !== "cancelled" && r.error !== "dialog_busy")
                store.setNotice(S.notice_pick_failed, "error");
              return;
            }
            if (!st.showPath) {                    // no folder yet: save first (Save As)
              store.setConfirm({ message: S.confirm_save_before_import,
                                 discardButton: false, saveAs: true, action: () => {} });
              return;
            }
            const r = await postCmd("import_media",
              { show_path: st.showPath, filters: prop.extra?.filters || "" });
            if (r.ok && r.data && r.data.target) {
              set(r.data.target);
              store.setNotice((r.data.copied ? S.notice_copied : S.notice_linked)
                              + " " + r.data.name);
            } else if (r.error && r.error !== "cancelled" && r.error !== "dialog_busy") {
              store.setNotice(S.notice_import_failed, "error");
            }
          }}>${S.browse}</button>
        </span></label>`;
    case "duration":
      // Edits the cue's duration override (same value as Duration in Timing),
      // surfaced in the type section (e.g. control's fade/ramp time).
      const dur = commonOf(cues, ownDuration);
      return html`<label>${label}<${TimeField} id=${cue.id + ":" + prop.key} clears=${true}
        valueMs=${isMixed(dur) ? null : (dur != null ? dur : null)} mixed=${isMixed(dur)}
        onCommit=${(ms) => ms == null ? commit(cue, {}, ["duration_ms"])
                                      : commit(cue, { duration_ms: ms })} /></label>`;
    case "cue":
      // Custom dropdown, never a native <select> (CEF corrupts its commit).
      return html`<label>${label}<${Dropdown} id=${cue.id + ":" + prop.key}
        value=${mixed ? undefined : (value || "")}
        placeholder=${mixed ? S.insp_mixed : S.pick_cue}
        options=${cueOptions(st.show, cue.id)} onChange=${set} /></label>`;
    case "bus":
      return html`<label>${label}<${Dropdown} id=${cue.id + ":" + prop.key}
        value=${mixed ? undefined : (value || "main")}
        placeholder=${mixed ? S.insp_mixed : null}
        options=${buses.map((b) => ({ value: b.id, label: b.name }))}
        onChange=${set} /></label>`;
    case "sends": {
      // One row per send: a bus Dropdown (never a native <select>, CEF corrupts
      // its commit) + a unity dB fader. The whole array commits through set.
      const sends = Array.isArray(value) ? value : [];
      const used = new Set(sends.map((s) => s.bus));
      const free = buses.find((b) => !used.has(b.id));
      const commitSends = (next) => set(next);   // the whole array, every cue
      const addRow = () => free && commitSends([...sends, { bus: free.id, level: 1.0 }]);
      const rmRow = (i) => commitSends(sends.filter((_, k) => k !== i));
      const setBus = (i, id) => commitSends(sends.map((s, k) => (k === i ? { ...s, bus: id } : s)));
      const setLvl = (i, v) => commitSends(sends.map((s, k) => (k === i ? { ...s, level: v } : s)));
      return html`<label>${label}<${MixedTag} on=${mixed} />
        <div class="sends">
          ${sends.map((s, i) => html`
            <div class="send-row">
              <${Dropdown} id=${cue.id + ":send:" + i}
                ariaLabel=${S.pick_bus} value=${s.bus} placeholder=${S.pick_bus || "Bus"}
                options=${buses.map((b) => ({ value: b.id, label: b.name }))}
                onChange=${(id) => setBus(i, id)} />
              <span class="fader-field">
                <input type="range" min="0" max="1" step="0.005"
                  aria-label=${S.send_level} aria-valuetext=${toDb(s.level == null ? 1 : s.level)}
                  value=${volToPos(s.level == null ? 1 : s.level)}
                  onInput=${(e) => { const d = e.target.nextElementSibling;
                    if (d) d.textContent = toDb(posToVol(parseFloat(e.target.value))); }}
                  onChange=${(e) => setLvl(i, posToVol(parseFloat(e.target.value)))} />
                <span class="fader-db">${toDb(s.level == null ? 1 : s.level)}</span>
              </span>
              <button class="send-rm" title=${S.remove} onClick=${() => rmRow(i)}
                dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>
            </div>`)}
          <button class="send-add" disabled=${!free} onClick=${addRow}>${S.add_send}</button>
        </div>
      </label>`;
    }
    case "obs_scene":
    case "obs_source":
    case "obs_filter":
    case "obs_hotkey": {
      const env = st.obsEnv || {};
      const opts = obsOptions(env, prop, cue);
      const stale = stalePresent(env, prop, cue);
      // Changing the parent (scene/source) does NOT clear a now-invalid child:
      // the stored value is kept and shown as missing until the user re-picks.
      const shown = stale
        ? [{ value: value, label: (value || "") + " " + (S.obs_missing || "(missing)") }, ...opts]
        : opts;
      return html`<label>${label}<${Dropdown} id=${cue.id + ":" + prop.key}
        value=${mixed ? undefined : (value || "")}
        placeholder=${mixed ? S.insp_mixed : (S.obs_pick || "—")}
        options=${shown} onChange=${set} /></label>`;
    }
    case "osc_destination": {
      const dests = (st.show && st.show.osc_destinations) || [];
      return html`<label>${label}<${Dropdown} id=${cue.id + ":dest"}
        value=${mixed ? undefined : (value || "")}
        placeholder=${mixed ? S.insp_mixed : (S.osc_pick_dest || "Destination")}
        options=${dests.map((d) => ({ value: d.id, label: d.name || d.host }))}
        onChange=${set} /></label>`;
    }
    case "osc_args": {
      const args = parseArgs(mixed ? (cue.params || {})[prop.key] : value);
      return html`<label>${label}<${MixedTag} on=${mixed} />
        <div class="osc-args">
          ${args.map((a, i) => html`
            <div class="osc-arg-row">
              <${Dropdown} id=${cue.id + ":arg:" + i}
                ariaLabel=${S.osc_arg_type} value=${a.type}
                options=${TYPES.map((t) => ({ value: t, label: S["osc_type_" + t] }))}
                onChange=${(t) => set(setType(args, i, t))} />
              ${a.type === "s"
                ? html`<input type="text" aria-label=${S.http_header_value} value=${a.value == null ? "" : a.value}
                    onChange=${(e) => set(setValue(args, i, e.target.value))} />`
                : a.type === "i" || a.type === "f"
                ? html`<input type="number" aria-label=${S.http_header_value} step=${a.type === "f" ? "any" : "1"}
                    value=${a.value == null ? 0 : a.value}
                    onChange=${(e) => set(setValue(args, i,
                      a.type === "i" ? parseInt(e.target.value, 10) : parseFloat(e.target.value)))} />`
                : null}
              <button class="osc-arg-rm" title=${S.remove || "Remove"}
                onClick=${() => set(removeArg(args, i))}
                dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>
            </div>`)}
          <button class="osc-arg-add" onClick=${() => set(addArg(args))}>${S.osc_add_arg || "+ arg"}</button>
        </div>
      </label>`;
    }
    case "http_destination": {
      const dests = (st.show && st.show.http_destinations) || [];
      return html`<label>${label}<${Dropdown} id=${cue.id + ":httpdest"}
        value=${mixed ? undefined : (value || "")}
        placeholder=${mixed ? S.insp_mixed : (S.http_pick_dest || "Destination")}
        options=${dests.map((d) => ({ value: d.id, label: d.name || d.base_url }))}
        onChange=${set} /></label>`;
    }
    case "http_headers": {
      const headers = parseHeaders(mixed ? (cue.params || {})[prop.key] : value);
      return html`<label>${label}<${MixedTag} on=${mixed} />
        <div class="http-headers">
          ${headers.map((hd, i) => html`
            <div class="http-header-row">
              <input type="text" value=${hd.name} placeholder=${S.http_header_name || "Name"}
                onChange=${(e) => set(setHeaderName(headers, i, e.target.value))} />
              <input type="text" value=${hd.value} placeholder=${S.http_header_value || "Value"}
                onChange=${(e) => set(setHeaderValue(headers, i, e.target.value))} />
              <button class="http-header-rm" title=${S.remove || "Remove"}
                onClick=${() => set(removeHeader(headers, i))}
                dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>
            </div>`)}
          <button class="http-header-add"
            onClick=${() => set(addHeader(headers))}>${S.http_add_header || "+ header"}</button>
        </div>
      </label>`;
    }
    case "text":
      return html`<label>${label}<${MixedTag} on=${mixed} />
        <textarea class="http-body" rows="4"
          value=${mixed ? ((cue.params || {})[prop.key] || "") : (value || "")}
          onChange=${(e) => set(e.target.value)}></textarea></label>`;
    case "midi_destination": {
      const dests = (st.show && st.show.midi_destinations) || [];
      return html`<label>${label}<${Dropdown} id=${cue.id + ":mdest"}
        value=${mixed ? undefined : (value || "")}
        placeholder=${mixed ? S.insp_mixed : (S.midi_pick_dest || "Destination")}
        options=${dests.map((d) => ({ value: d.id, label: d.name || d.port_name }))}
        onChange=${set} /></label>`;
    }
    case "midi_messages": {
      const msgs = parseMessages(mixed ? (cue.params || {})[prop.key] : value);
      return html`<label>${label}<${MixedTag} on=${mixed} />
        <div class="midi-messages">
          ${msgs.map((m, i) => html`
            <div class="midi-msg-row">
              <${Dropdown} id=${cue.id + ":midimsg:" + i}
                ariaLabel=${S.midi_msg_type} value=${m.type}
                options=${MIDI_TYPES.map((t) => ({ value: t, label: S["msg_" + t] || t }))}
                onChange=${(t) => set(setField(msgs, i, "type", t))} />
              <input type="number" min="1" max="16" title=${S.trigger_channel} value=${m.channel == null ? 1 : m.channel}
                onChange=${(e) => set(setField(msgs, i, "channel", intIn(e.target.value, 1, 16)))} />
              <input type="number" min="0" max="127" title=${S["number_" + m.type]} value=${m.number == null ? 0 : m.number}
                onChange=${(e) => set(setField(msgs, i, "number", intIn(e.target.value, 0, 127)))} />
              ${m.type === "program_change" ? null : html`
                <input type="number" min="0" max="127" title=${S.midi_value} value=${m.value == null ? 0 : m.value}
                  onChange=${(e) => set(setField(msgs, i, "value", intIn(e.target.value, 0, 127)))} />`}
              <button class="midi-msg-rm" title=${S.remove || "Remove"}
                onClick=${() => set(removeMessage(msgs, i))}
                dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>
            </div>`)}
          <button class="midi-msg-add" onClick=${() => set(addMessage(msgs))}>${S.midi_add_msg || "+ message"}</button>
        </div>
      </label>`;
    }
    default:
      // Unknown kind (third-party cue-type): show, never break.
      return html`<label>${label}<pre class="ro-json">${JSON.stringify(value, null, 1)}</pre></label>`;
  }
}

// Out-point, a position in the file. Rendered only for types whose descriptor
// carries media_in_ms (audio/video). Without one it shows the end of the file,
// or nothing in a looping cue; clearing it plays to the end again.
function MediaOutField({ cue, cues, st }) {
  const out = commonOf(cues, (c) => outPoint(c, st.naturalDurations[c.id]));
  // One out-point for the whole set, so it has to clear the latest in-point.
  const minOut = Math.max(...cues.map(mediaIn)) + 100;
  return html`<label>${S.f_media_out}<${TimeField} id=${cue.id + ":media_out"} clears=${true}
    valueMs=${isMixed(out) ? null : out} mixed=${isMixed(out)}
    onCommit=${(ms) => ms == null
      ? commitParams(cue, {}, ["media_out_ms"])
      : commitParams(cue, { media_out_ms: Math.max(minOut, ms) })} /></label>`;
}

export function Inspector({ st, store, abSelected, sections, onToggleSection, selectedIds }) {
  let cue = null, slot = null;
  if (abSelected && st.show) {
    const set = activeSet(st.show, st.activeSetId);
    slot = ((set && set.layout) || []).find(
      (s) => s.page === abSelected.page && s.row === abSelected.row && s.col === abSelected.col);
    cue = slot ? resolveButtonCue(st.show, slot) : null;
  }
  const list = st.show && st.show.lists.find((l) => l.id === st.activeListId);
  if (!cue) {
    cue = list && findCue(list.cues, st.playheads[st.activeListId]);
  }
  if (!cue) return html`<div class="inspector empty">${S.no_selection}</div>`;
  // With an Action Button selected the inspector shows that button's cue, which
  // is not the list selection: everything below must follow what is on screen.
  const ids = (!slot && selectedIds && selectedIds.length > 1) ? selectedIds : [cue.id];
  // Fall back to the cue in hand: a button's owned cue lives in no list at all,
  // so a lookup restricted to the active list would come back empty and blank
  // out every field on screen.
  const found = ids.map((id) => (list ? findCue(list.cues, id) : null)).filter(Boolean);
  const cues = found.length ? found : [cue];
  setTargets(cues.map((c) => c.id));
  const multi = cues.length > 1;
  const commonType = homogeneousType(cues);
  const colorIds = cues.map((c) => c.id);
  // A mixed selection edits what its types agree on: the same key with the same
  // kind and the same constraints in every descriptor. Types that agree on
  // nothing (and any type with no descriptor) leave the section off the screen.
  const types = [...new Set(cues.map((c) => c.type))];
  const props = commonProperties(st.descriptors, types);
  const isGroup = cue.group_mode && cue.group_mode !== "none";
  const abSection = slot ? html`<div class="insp-fields insp-ab">
      <div>${slot.cue_ref ? (S.btn_ref || "Reference") : (S.btn_owned || "Owned")}</div>
      <label>${S.btn_key}<input class="ab-key-capture" value=${slot.key || ""} readonly
        onKeyDown=${(e) => {
          if (e.key === " " || e.key === "Escape") return;   // reserved / cancel
          e.preventDefault();
          postCmd("set_button", { action: "set_key", page: slot.page, row: slot.row, col: slot.col, key: e.key });
        }} /></label>
      <button onClick=${() => postCmd("set_button", { action: "remove", page: slot.page, row: slot.row, col: slot.col })}>${S.btn_remove}</button>
    </div>` : null;
  const open = sections || {};
  return html`<div class="inspector">
    <div class="insp-header">${multi
      ? (S.insp_multi || "{n} cues selected").replace("{n}", cues.length)
      : cue.number + " · " + (cue.name || typeLabel(S, cue.type))}</div>
    <${Section} id="identity" title=${S.insp_identity}
      open=${open.identity} onToggle=${onToggleSection}>
      <${IdentityFields} cue=${cue} cues=${cues} colorIds=${colorIds} /><//>
    ${multi && !commonType && !props.length
      ? html`<div class="insp-type-mixed">${S.insp_type_mixed}</div>` : null}
    ${!isGroup && props.length ? html`<${Section} id="type"
      title=${types.map((t) => typeLabel(S, t)).join(" + ")}
      open=${open.type} onToggle=${onToggleSection}>
      <div class="insp-fields">
        ${props.filter((p) => propVisible(cue, p)).map((p) =>
          html`<${TypeField} cue=${cue} cues=${cues} prop=${p} buses=${st.show.buses || []}
                             st=${st} store=${store} />`)}
        ${props.some((p) => p.key === "media_in_ms")
          ? html`<${MediaOutField} cue=${cue} cues=${cues} st=${st} />` : null}
        ${commonType === "obs" ? html`<button class="obs-refresh"
          onClick=${() => store.refreshObsEnv && store.refreshObsEnv()}>${S.obs_refresh || "Refresh OBS"}</button>` : null}
      </div><//>` : null}
    <${Section} id="timing" title=${S.insp_timing}
      open=${open.timing} onToggle=${onToggleSection}>
      <${TimingFields} cue=${cue} cues=${cues} /><//>
    <${Section} id="behavior" title=${S.insp_behavior}
      open=${open.behavior} onToggle=${onToggleSection}>
      <${BehaviorFields} cue=${cue} cues=${cues} st=${st} /><//>
    ${slot ? html`<${Section} id="buttons" title=${S.panel_buttons}
      open=${open.buttons} onToggle=${onToggleSection}>${abSection}<//>` : null}
  </div>`;
}
