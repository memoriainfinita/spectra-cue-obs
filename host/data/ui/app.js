// SPDX-License-Identifier: GPL-3.0
import { h, render } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd, fetchSnapshot, connectEvents, loadStrings, getDescriptors } from "/api.js";
import { createStore } from "/store.js";
import { Inspector, setStrings as setInspectorStrings } from "/inspector.js";

const html = htm.bind(h);
const store = createStore();
let S = {};   // strings

function fmtMs(ms) {
  if (ms == null) return "";
  const s = ms / 1000;
  return s >= 60 ? `${Math.floor(s / 60)}:${String((s % 60).toFixed(1)).padStart(4, "0")}`
                 : s.toFixed(1) + "s";
}

function showDisplayName(st) {
  if (st.showPath) {
    const base = st.showPath.split(/[\\/]/).pop();
    return base.replace(/\.spectra$/, "");
  }
  return st.show ? st.show.name : S.no_show;
}

// New/Open must not silently drop unsaved changes: confirm, optionally saving
// first. The engine re-guards server-side (force flag), the modal is UX only.
function guarded(message, run) {
  if (!store.getState().modified) { run(false); return; }
  store.setConfirm({ message, action: run });
}

function ConfirmModal({ st }) {
  if (!st.confirm) return null;
  const { message, action, saveButton } = st.confirm;   // saveButton: false hides Save
  const close = () => store.setConfirm(null);
  return html`<div class="modal-backdrop">
    <div class="modal">
      <p>${message}</p>
      <div class="modal-buttons">
        ${saveButton !== false ? html`<button onClick=${async () => {
          const r = await postCmd("save_show");
          if (r.ok) { close(); action(false); }
        }}>${S.save_and_continue}</button>` : null}
        <button onClick=${() => { close(); action(true); }}>${S.discard}</button>
        <button onClick=${close}>${S.cancel}</button>
      </div>
    </div>
  </div>`;
}

function Transport({ st }) {
  const paused = st.transportPaused;
  return html`<div class="transport">
    <button class="go" onClick=${() => postCmd("go")}>${S.go}</button>
    <button class="panic" onClick=${() => postCmd("panic")}>${S.panic}</button>
    <button class=${paused ? "paused-on" : ""}
      onClick=${() => postCmd(paused ? "resume" : "pause")}>
      ${paused ? S.resume : S.pause}</button>
    <span class="file-group">
      <button onClick=${() => guarded(S.confirm_new, (force) => postCmd("new_show", force ? { force: true } : {}))}>${S.new_show}</button>
      <button onClick=${() => guarded(S.confirm_open, (force) => postCmd("open_show", force ? { force: true } : {}))}>${S.open_show}</button>
      <button onClick=${() => postCmd("save_show")}>${S.save_show}</button>
      <button onClick=${() => postCmd("save_show", { save_as: true })}>${S.save_as}</button>
    </span>
    <span class="show-name">${showDisplayName(st)}
      ${st.modified ? html`<span class="modified-dot" title=${S.unsaved}>●</span>` : null}
    </span>
    ${st.connected ? null : html`<span class="conn">${S.reconnecting}</span>`}
  </div>`;
}

function CueRow({ cue, st, depth }) {
  const live = st.live[cue.id];
  const isPlayhead = st.playheads[st.activeListId] === cue.id;
  const isGroup = cue.group_mode && cue.group_mode !== "none";
  const collapsed = st.collapsed.has(cue.id);
  const cls = ["cue", isPlayhead ? "playhead" : "", live ? "running" : ""].join(" ");
  return html`
    <tr class=${cls} onClick=${() => postCmd("select", { cue_id: cue.id })}>
      <td>
        <span class="indent" style=${`width:${depth * 16}px`}></span>
        ${isGroup ? html`<span class="group-toggle"
            onClick=${(e) => { e.stopPropagation(); store.toggleCollapsed(cue.id); }}>
            ${collapsed ? "▸" : "▾"}</span>` : null}
        ${cue.number}
        ${live && live.progress > 0 ? html`<div class="progress"
            style=${`width:${(live.progress * 100).toFixed(1)}%`}></div>` : null}
      </td>
      <td>${cue.name}
        ${st.broken.has(cue.id) ? html`<span class="badge broken">${S.badge_broken}</span>` : null}
        ${cue.armed === false ? html`<span class="badge disarmed">${S.badge_disarmed}</span>` : null}
      </td>
      <td>${cue.target || ""}</td>
      <td>${fmtMs(cue.pre_wait_ms)}</td>
      <td>${fmtMs(st.durations[cue.id])}</td>
      <td>${fmtMs(cue.post_wait_ms)}</td>
      <td>${(cue.next_action || "").replaceAll("_", " ")}</td>
      <td class="actions">
        <button title=${S.preview}
          onClick=${(e) => { e.stopPropagation(); postCmd("preview_cue", { cue_id: cue.id }); }}>▶</button>
        <button title=${S.stop}
          onClick=${(e) => { e.stopPropagation(); postCmd("stop_cue", { cue_id: cue.id }); }}>■</button>
      </td>
    </tr>
    ${isGroup && !collapsed
      ? cue.children.map((ch) => html`<${CueRow} cue=${ch} st=${st} depth=${depth + 1} />`)
      : null}`;
}

function CueList({ st }) {
  const list = st.show && st.show.lists.find((l) => l.id === st.activeListId);
  if (!list) return html`<div class="empty">
      <div>${S.no_show}</div>
      <button onClick=${() => postCmd("open_show")}>${S.open_show}</button>
    </div>`;
  return html`<div class="cuelist"><table>
    <thead><tr>
      <th>${S.col_number}</th><th>${S.col_name}</th><th>${S.col_target}</th>
      <th>${S.col_prewait}</th><th>${S.col_duration}</th>
      <th>${S.col_postwait}</th><th>${S.col_next}</th><th></th>
    </tr></thead>
    <tbody>${list.cues.map((c) => html`<${CueRow} cue=${c} st=${st} depth=${0} />`)}</tbody>
  </table></div>`;
}

function App({ st }) {
  return html`<div class="app">
    <${Transport} st=${st} />
    <div class="main-row">
      <${CueList} st=${st} />
      <${Inspector} st=${st} />
    </div>
    <${ConfirmModal} st=${st} />
  </div>`;
}

function draw(st) { render(html`<${App} st=${st} />`, document.getElementById("root")); }

function currentFlatCues(st) {
  const list = st.show && st.show.lists.find((l) => l.id === st.activeListId);
  if (!list) return [];
  const out = [];
  const walk = (cues) => cues.forEach((c) => {
    out.push(c);
    if (c.group_mode !== "none" && !st.collapsed.has(c.id)) walk(c.children);
  });
  walk(list.cues);
  return out;
}

document.addEventListener("keydown", (e) => {
  if (e.repeat) return;
  if (e.code === "Space") { e.preventDefault(); postCmd("go"); }
  else if (e.code === "Escape") { postCmd("panic"); }
  else if (e.code === "ArrowDown" || e.code === "ArrowUp") {
    e.preventDefault();
    const st = store.getState();
    const flat = currentFlatCues(st);
    const cur = flat.findIndex((c) => c.id === st.playheads[st.activeListId]);
    const next = e.code === "ArrowDown" ? Math.min(cur + 1, flat.length - 1)
                                        : Math.max(cur - 1, 0);
    if (flat[next] && next !== cur) postCmd("select", { cue_id: flat[next].id });
  }
});

// Resync cycle (spec order): (1) SSE connected, (2) snapshot, (3) replay the
// events that arrived in between. Events between snapshot-compose (engine
// thread) and snapshot-apply are buffered so they are never clobbered.
let pendingEvents = null;   // non-null while a snapshot fetch is in flight

async function resync() {
  pendingEvents = [];
  try {
    const snap = await fetchSnapshot();
    store.applySnapshot(snap);
    for (const ev of pendingEvents) store.applyEvent(ev);   // spec step (3)
    store.setConnected(true);
  } catch (e) {
    console.error("snapshot failed", e);
  } finally {
    pendingEvents = null;
  }
}

function onEvent(ev) {
  if (ev.type === "show_loaded" || ev.type === "show_edited") { resync(); return; }
  if (pendingEvents) { pendingEvents.push(ev); return; }
  store.applyEvent(ev);
}

async function boot() {
  S = await loadStrings();
  setInspectorStrings(S);
  try { store.setDescriptors(await getDescriptors()); } catch (e) { console.error(e); }
  store.subscribe(draw);
  draw(store.getState());
  connectEvents(
    onEvent,
    () => resync(),                       // onOpen: initial connect AND reconnect
    () => store.setConnected(false));     // onError: EventSource retries alone
}
boot();
