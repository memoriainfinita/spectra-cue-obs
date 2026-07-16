// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

function listName(l) { return l.name && l.name.length ? l.name : "Cue List"; }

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
      : html`<span class="list-name">${listName(l)}</span>`}
    <button class="list-del" title=${S.remove_list} disabled=${!l.removable}
      onClick=${(e) => { e.stopPropagation();
        if (l.removable) postCmd("remove_list", { list_id: l.id }); }}>✕</button>
  </div>`;
}

function setName(s) { return s.name && s.name.length ? s.name : "Set"; }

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
      : html`<span class="list-name">${setName(s)}</span>`}
    <button class="list-del" title=${S.remove_set} disabled=${!s.removable}
      onClick=${(e) => { e.stopPropagation();
        if (s.removable) postCmd("remove_set", { set_id: s.id }); }}>✕</button>
  </div>`;
}

export function Sidebar({ st, tab, setTab, editingListId, setEditingListId,
                          editingSetId, setEditingSetId }) {
  const lists = (st.show && st.show.lists) || [];
  const sets = (st.show && st.show.button_sets) || [];
  const removable = lists.length > 1;
  return html`<div class="sidebar">
    <div class="sidebar-tabs">
      <button class=${tab === "lists" ? "active" : ""}
        onClick=${() => setTab("lists")}>${S.tab_lists}</button>
      <button class=${tab === "active" ? "active" : ""}
        onClick=${() => setTab("active")}>${S.tab_active}</button>
    </div>
    ${tab === "active"
      ? html`<div class="sidebar-body sidebar-empty">${S.active_cues_soon}</div>`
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
