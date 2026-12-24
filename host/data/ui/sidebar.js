// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";
import { flattenActive } from "/active_cues.mjs";
import { formatMs } from "/timefmt.mjs";
import { clockLabel } from "/log_buffer.mjs";
import { findCue } from "/dnd_drop.mjs";
import { icon } from "/ui_icons.mjs";
import { sidebarTabIds, resolveSidebarTab } from "/panel_tabs.mjs";
import { pressable, seekSlider } from "/a11y.mjs";
import { typeLabel } from "/i18n.mjs";
import { PluginView } from "/plugin_view.js";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

function listName(l) { return l.name && l.name.length ? l.name : S.default_list; }

// The name is the row's keyboard handle: Enter activates, F2 renames.
function RowName({ text, active, onPress, onRename }) {
  const p = pressable(onPress);
  return html`<span class="list-name" ...${p} title=${S.rename_hint}
    aria-label=${text} aria-current=${active ? "true" : null}
    onKeyDown=${(e) => {
      if (e.key !== "F2") { p.onKeyDown(e); return; }
      e.preventDefault();
      e.stopPropagation();
      onRename();
    }}>${text}</span>`;
}

function ListRow({ l, active, editing, setEditingListId }) {
  const activate = () => { if (!editing) postCmd("set_active_list", { list_id: l.id }); };
  const commit = (el, cancelled) => {
    if (el.dataset.done) return;
    el.dataset.done = "1";
    const v = el.value;
    setEditingListId(null);
    if (!cancelled && v !== l.name) postCmd("rename_list", { list_id: l.id, name: v });
  };
  return html`<div class=${"list-row" + (active ? " active" : "")}
      draggable=${!editing}
      onClick=${activate}
      onDblClick=${(e) => { e.stopPropagation(); setEditingListId(l.id); }}
      onDragStart=${(e) => { e.dataTransfer.setData("text/list", l.id); }}
      onDragOver=${(e) => e.preventDefault()}
      onDrop=${(e) => {
        e.preventDefault();
        const src = e.dataTransfer.getData("text/list");
        if (src && src !== l.id) postCmd("reorder_list", { list_id: src, index: l.index });
      }}>
    ${editing
      ? html`<input class="list-edit" size="1" defaultValue=${l.name}
          ref=${(el) => { if (el && !el.dataset.focused) { el.dataset.focused = "1"; el.focus(); el.select(); } }}
          onClick=${(e) => e.stopPropagation()}
          onBlur=${(e) => commit(e.target, e.target.dataset.cancel === "1")}
          onKeyDown=${(e) => {
            if (e.key === "Enter") commit(e.target, false);
            else if (e.key === "Escape") { e.target.dataset.cancel = "1"; commit(e.target, true); }
          }} />`
      : html`<${RowName} text=${listName(l)} active=${active}
          onPress=${activate} onRename=${() => setEditingListId(l.id)} />`}
    <button class="list-del" title=${S.remove_list} disabled=${!l.removable}
      onClick=${(e) => { e.stopPropagation();
        if (l.removable) postCmd("remove_list", { list_id: l.id }); }}
      dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>
  </div>`;
}

function setName(s) { return s.name && s.name.length ? s.name : S.default_set; }

function SetRow({ s, active, editing, setEditingSetId }) {
  const activate = () => { if (!editing) postCmd("set_active_set", { set_id: s.id }); };
  const commit = (el, cancelled) => {
    if (el.dataset.done) return;
    el.dataset.done = "1";
    const v = el.value;
    setEditingSetId(null);
    if (!cancelled && v !== s.name) postCmd("rename_set", { set_id: s.id, name: v });
  };
  return html`<div class=${"list-row set-row" + (active ? " active" : "")}
      draggable=${!editing}
      onClick=${activate}
      onDblClick=${(e) => { e.stopPropagation(); setEditingSetId(s.id); }}
      onDragStart=${(e) => { e.dataTransfer.setData("text/set", s.id); }}
      onDragOver=${(e) => e.preventDefault()}
      onDrop=${(e) => {
        e.preventDefault();
        const src = e.dataTransfer.getData("text/set");
        if (src && src !== s.id) postCmd("reorder_set", { set_id: src, index: s.index });
      }}>
    ${editing
      ? html`<input class="list-edit" size="1" defaultValue=${s.name}
          ref=${(el) => { if (el && !el.dataset.focused) { el.dataset.focused = "1"; el.focus(); el.select(); } }}
          onClick=${(e) => e.stopPropagation()}
          onBlur=${(e) => commit(e.target, e.target.dataset.cancel === "1")}
          onKeyDown=${(e) => {
            if (e.key === "Enter") commit(e.target, false);
            else if (e.key === "Escape") { e.target.dataset.cancel = "1"; commit(e.target, true); }
          }} />`
      : html`<${RowName} text=${setName(s)} active=${active}
          onPress=${activate} onRename=${() => setEditingSetId(s.id)} />`}
    <button class="list-del" title=${S.remove_set} disabled=${!s.removable}
      onClick=${(e) => { e.stopPropagation();
        if (s.removable) postCmd("remove_set", { set_id: s.id }); }}
      dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>
  </div>`;
}

// Remaining time for a live cue: finite duration -> duration - elapsed; else the
// elapsed position (open-ended cue). Blank if neither is known.
function remainingLabel(cue, live, durations) {
  const dur = durations[cue.id];
  if (dur != null && live.position != null) return formatMs(Math.max(0, dur - live.position));
  if (dur != null && live.progress != null) return formatMs(Math.max(0, dur * (1 - live.progress)));
  if (live.position != null) return formatMs(live.position);
  return "";
}

// A row is scrubbable only with a finite duration; loops/open-ended show a
// visual-only bar (matches the cuelist row behavior).
function acSeekable(cue, durations) { return durations[cue.id] != null; }

// Loop/play pass counter: "2/3" = on the 2nd of 3 passes. Infinite loop -> ∞.
// A single play (total 1) shows nothing.
function loopsLabel(live) {
  const total = live.loopsTotal;
  const done = live.loopsDone || 0;
  if (total === 0) return "∞";
  if (total == null || total <= 1) return "";
  return `${Math.min(done + 1, total)}/${total}`;
}
function acPct(live) {
  return live && live.progress != null ? (live.progress * 100).toFixed(1) : "0";
}

function onActiveSeekDown(cue, durations) {
  return (e) => {
    const dur = durations[cue.id];
    if (dur == null) return;
    e.preventDefault(); e.stopPropagation();
    const track = e.currentTarget;
    const bar = track.querySelector(".progress");
    const rect = track.getBoundingClientRect();
    let ratio = 0;
    const move = (ev) => {
      ratio = Math.min(1, Math.max(0, (ev.clientX - rect.left) / rect.width));
      if (bar) bar.style.width = (ratio * 100).toFixed(1) + "%";
    };
    move(e);
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
      postCmd("seek_cue", { cue_id: cue.id, position_ms: Math.round(ratio * dur) });
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
  };
}

function ActiveCueRow({ row, st }) {
  const { cue, depth, listId, vamping } = row;
  const live = st.live[cue.id] || {};
  const paused = !!live.paused;
  const seekable = acSeekable(cue, st.durations);
  const selectRow = () => {
    // Button-set embedded cues are not in any list -> no playhead to move.
    if (listId === null) return;
    if (listId && listId !== st.activeListId) postCmd("set_active_list", { list_id: listId });
    postCmd("select", { cue_id: cue.id });
  };
  return html`<div class=${"ac-row" + (paused ? " paused" : "")} onClick=${selectRow}>
    <div class="ac-main">
      <span class="ac-indent" style=${`width:${depth * 14}px`}></span>
      <span class=${"ac-state" + (paused ? " paused" : " running")}></span>
      <span class="ac-num">${cue.number}</span>
      <span class="ac-name" ...${pressable(selectRow)}>${cue.name || typeLabel(S, cue.type)}</span>
      <span class="ac-loops">${loopsLabel(live)}</span>
      <span class="ac-remain">${remainingLabel(cue, live, st.durations)}</span>
      <button class="ac-btn" title=${paused ? S.resume : S.pause}
        onClick=${(e) => { e.stopPropagation();
          postCmd(paused ? "resume_cue" : "pause_cue", { cue_id: cue.id }); }}
        dangerouslySetInnerHTML=${{ __html: icon(paused ? "play" : "pause") }}></button>
      ${vamping && html`<button class="ac-btn ac-devamp" title=${S.devamp}
        onClick=${(e) => { e.stopPropagation(); postCmd("devamp_cue", { cue_id: cue.id }); }}
        dangerouslySetInnerHTML=${{ __html: icon("devamp") }}></button>`}
      <button class="ac-btn" title=${S.stop}
        onClick=${(e) => { e.stopPropagation(); postCmd("stop_cue", { cue_id: cue.id }); }}
        dangerouslySetInnerHTML=${{ __html: icon("stop") }}></button>
    </div>
    <div class=${"ac-track" + (seekable ? "" : " loop")}
      ...${seekable ? seekSlider({
        label: S.seek_position, value: (live.progress || 0) * st.durations[cue.id],
        max: st.durations[cue.id], step: 5000,
        text: formatMs((live.progress || 0) * st.durations[cue.id]),
        onSeek: (ms) => postCmd("seek_cue", { cue_id: cue.id, position_ms: ms }) }) : {}}
      onPointerDown=${seekable ? onActiveSeekDown(cue, st.durations) : null}>
      <div class="progress" style=${`width:${acPct(live)}%`}></div>
    </div>
  </div>`;
}

export function ActiveCuesPanel({ st }) {
  const rows = flattenActive(st.show || { lists: [], button_sets: [] }, st.live || {});
  const anyLive = rows.length > 0;
  return html`<div class="sidebar-body ac-body">
    <div class="ac-header">
      <button disabled=${!anyLive} onClick=${() => postCmd("pause")}>${S.pause_all}</button>
      <button disabled=${!anyLive} onClick=${() => postCmd("resume")}>${S.resume_all}</button>
      <button disabled=${!anyLive} onClick=${() => postCmd("panic")}>${S.stop_all}</button>
    </div>
    ${anyLive
      ? rows.map((row) => html`<${ActiveCueRow} key=${row.cue.id} row=${row} st=${st} />`)
      : html`<div class="sidebar-empty">${S.active_none}</div>`}
  </div>`;
}

// findCue only walks the cue lists, so a cue that lives inside a button set
// falls back to its raw id. Better a raw id than a blank line.
function cueLabel(show, cueId) {
  if (!cueId) return "";
  // findCue walks show.lists unguarded, and a render that throws tears the whole
  // root down through the error boundary.
  const c = show && show.lists ? findCue(show, cueId) : null;
  return c ? `${c.number} ${c.name}` : cueId;
}

function LogRow({ e, show }) {
  const what = [cueLabel(show, e.cueId), e.message].filter(Boolean).join(" — ");
  return html`<div class=${"log-row " + e.severity}>
    <span class="log-time">${clockLabel(e.at)}</span>
    <span class="log-type">${S["log_" + e.type] || e.type}</span>
    <span class="log-what" title=${what}>${what}</span>
  </div>`;
}

export function LogPanel({ st, onClear }) {
  const log = st.log || [];
  // Newest first, and no autoscroll: what is being read is the thing that just
  // went wrong, not the bottom of a list.
  const rows = log.slice().reverse();
  return html`<div class="sidebar-body log-body">
    <div class="log-header">
      <button disabled=${!log.length} onClick=${onClear}>${S.log_clear}</button>
    </div>
    ${rows.length
      ? rows.map((e) => html`<${LogRow} key=${e.id} e=${e} show=${st.show} />`)
      : html`<div class="sidebar-empty">${S.log_none}</div>`}
  </div>`;
}

export function Sidebar({ st, tab, setTab, editingListId, setEditingListId,
                          editingSetId, setEditingSetId, onClearLog,
                          pluginViews, onPluginError }) {
  const lists = (st.show && st.show.lists) || [];
  const sets = (st.show && st.show.button_sets) || [];
  const removable = lists.length > 1;
  const views = pluginViews || [];
  // The chosen tab can name a plugin that is no longer active, from a switch
  // pressed here or in another panel, so every comparison below is against the
  // resolved value: against the raw one no tab would look active while the body
  // painted the lists.
  const cur = resolveSidebarTab(tab, sidebarTabIds(views.map((c) => c.key)));
  const pv = views.find((c) => c.key === cur);
  return html`<div class="sidebar">
    <div class="sidebar-tabs" role="tablist" aria-label=${S.toggle_sidebar}>
      <button role="tab" aria-selected=${String(cur === "lists")}
        class=${cur === "lists" ? "active" : ""}
        onClick=${() => setTab("lists")}>${S.tab_lists}</button>
      <button role="tab" aria-selected=${String(cur === "active")}
        class=${cur === "active" ? "active" : ""}
        onClick=${() => setTab("active")}>${S.tab_active}</button>
      <button role="tab" aria-selected=${String(cur === "log")}
        class=${cur === "log" ? "active" : ""}
        onClick=${() => setTab("log")}>${S.tab_log}</button>
      ${views.map((c) => html`<button key=${c.key}
        role="tab" aria-selected=${String(cur === c.key)}
        class=${cur === c.key ? "active" : ""} title=${c.value.label || c.localId}
        onClick=${() => setTab(c.key)}>${c.value.label || c.localId}</button>`)}
    </div>
    ${pv
      ? html`<${PluginView} contribution=${pv} st=${st} onError=${onPluginError} />`
      : cur === "active"
      ? html`<${ActiveCuesPanel} st=${st} />`
      : cur === "log"
      ? html`<${LogPanel} st=${st} onClear=${onClearLog} />`
      : html`<div class="sidebar-body">
          <div class="sidebar-section-label">${S.section_cue_lists}</div>
          ${lists.map((l, i) => html`<${ListRow}
            l=${{ ...l, index: i, removable }}
            active=${l.id === st.activeListId}
            editing=${editingListId === l.id}
            setEditingListId=${setEditingListId} />`)}
          <button class="sidebar-new" onClick=${() => postCmd("add_list")}>${S.new_list}</button>
          <div class="sidebar-section-label">${S.section_sets}</div>
          ${sets.map((s, i) => html`<${SetRow}
            s=${{ ...s, index: i, removable: sets.length > 1 }}
            active=${s.id === st.activeSetId}
            editing=${editingSetId === s.id}
            setEditingSetId=${setEditingSetId} />`)}
          <button class="sidebar-new" onClick=${() => postCmd("add_set")}>${S.new_set}</button>
        </div>`}
  </div>`;
}
