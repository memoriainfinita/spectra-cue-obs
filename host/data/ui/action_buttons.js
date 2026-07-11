// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";
import { slotAt, buttonsOnPage, resolveButtonCue } from "/action_buttons.mjs";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

const DRAG_THRESHOLD = 4;

// Move/swap drag from a filled cell (Edit mode). On drop over another cell,
// post set_button move; a drop outside the grid is a no-op.
function onCellPointerDown(e, page, r, c) {
  if (e.button !== 0) return;
  if (e.target.closest(".ab-remove, .ab-create, select")) return;
  const startX = e.clientX, startY = e.clientY;
  let dragging = false;
  const move = (ev) => {
    if (!dragging) {
      if (Math.hypot(ev.clientX - startX, ev.clientY - startY) < DRAG_THRESHOLD) return;
      dragging = true;
      document.body.classList.add("dragging");
    }
  };
  const up = (ev) => {
    cleanup();
    if (!dragging) return;
    const el = document.elementFromPoint(ev.clientX, ev.clientY);
    const dst = el && el.closest(".ab-cell");
    if (dst && !(+dst.dataset.r === r && +dst.dataset.c === c))
      postCmd("set_button", { action: "move", page, row: r, col: c,
        to_page: page, to_row: +dst.dataset.r, to_col: +dst.dataset.c });
  };
  function cleanup() {
    document.body.classList.remove("dragging");
    document.removeEventListener("pointermove", move);
    document.removeEventListener("pointerup", up);
  }
  document.addEventListener("pointermove", move);
  document.addEventListener("pointerup", up);
}

export function ActionButtonsPanel({ st, ui, setUi }) {
  const show = st.show;
  if (!show) return html`<div class="ab-panel empty">${S.no_show || ""}</div>`;
  const page = Math.min(ui.abPage || 0, (show.button_pages || 1) - 1);
  const rows = show.button_rows || 4, cols = show.button_cols || 6;
  const layout = show.button_layout || [];
  const editing = !!ui.abEdit;
  const types = Object.keys(st.descriptors || {});
  const cells = [];
  for (let r = 0; r < rows; r++)
    for (let c = 0; c < cols; c++) {
      const slot = slotAt(layout, page, r, c);
      const cue = slot ? resolveButtonCue(show, slot) : null;
      cells.push(cell(st, ui, setUi, page, r, c, slot, cue, editing, types));
    }
  const onPanelKey = (e) => {
    if (editing) return;
    if (e.key === " " || e.key === "Escape") return;   // reserved GO/Panic (global)
    const slot = layout.find((s) => s.page === page && s.key && s.key === e.key);
    if (!slot) return;
    const cue = resolveButtonCue(show, slot);
    if (!cue) return;
    e.preventDefault(); e.stopPropagation();
    postCmd("play_cue", { cue_id: cue.id });
  };
  const pages = show.button_pages || 1;
  const postGrid = (patch) => postCmd("set_button_grid",
    { rows, cols, pages, ...patch });
  return html`<div class=${"ab-panel" + (editing ? " editing" : "")} tabindex="0" onKeyDown=${onPanelKey}>
    <div class="ab-header">
      <span class="ab-title">${S.panel_buttons}</span>
      <button class=${editing ? "" : "active"} onClick=${() => setUi({ abEdit: false, abCreating: null, abSelected: null })}>${S.btn_play}</button>
      <button class=${editing ? "active" : ""} onClick=${() => setUi({ abEdit: true })}>${S.btn_edit}</button>
      <span class="ab-pages">
        ${Array.from({ length: pages }, (_, i) => html`
          <button class=${i === page ? "active" : ""} onClick=${() => setUi({ abPage: i, abCreating: null, abSelected: null })}>${i + 1}</button>`)}
        ${editing ? html`<button class="ab-addpage" title=${S.btn_add_page}
          onClick=${() => postGrid({ pages: pages + 1 })}>${S.btn_add_page}</button>` : null}
      </span>
    </div>
    ${editing ? html`<div class="ab-grid-config">
      <label>${S.btn_grid_rows}<input type="number" min="1" max="16" value=${rows}
        onChange=${(e) => { const v = parseInt(e.target.value, 10); if (v >= 1) postGrid({ rows: v }); }} /></label>
      <label>${S.btn_grid_cols}<input type="number" min="1" max="16" value=${cols}
        onChange=${(e) => { const v = parseInt(e.target.value, 10); if (v >= 1) postGrid({ cols: v }); }} /></label>
    </div>` : null}
    <div class="ab-grid" style=${`grid-template-columns:repeat(${cols},1fr);grid-template-rows:repeat(${rows},1fr)`}>
      ${cells}
    </div>
  </div>`;
}

function cell(st, ui, setUi, page, r, c, slot, cue, editing, types) {
  const live = cue && st.live[cue.id];
  const color = cue && cue.color ? "#" + cue.color.toString(16).padStart(6, "0") : null;
  const selected = editing && ui.abSelected &&
    ui.abSelected.page === page && ui.abSelected.row === r && ui.abSelected.col === c;
  const cls = ["ab-cell", slot ? "filled" : "empty", live ? "running" : "", selected ? "selected" : "",
               cue && st.broken.has(cue.id) ? "broken" : (slot && !cue ? "dangling" : "")].join(" ");
  const creating = editing && ui.abCreating &&
    ui.abCreating.page === page && ui.abCreating.row === r && ui.abCreating.col === c;

  // Empty cell in Edit: a ＋ opens a type picker that posts set_button create.
  if (editing && !slot) {
    return html`<div class=${cls} data-r=${r} data-c=${c}>
      ${creating
        ? html`<select class="ab-typepick" ref=${(el) => el && el.focus()}
            onChange=${(e) => { const t = e.target.value; setUi({ abCreating: null });
              if (t) postCmd("set_button", { action: "create", page, row: r, col: c, type: t }); }}
            onBlur=${() => setUi({ abCreating: null })}>
            <option value="" selected disabled>${S.btn_create_action}</option>
            ${types.map((t) => html`<option value=${t}>${t}</option>`)}
          </select>`
        : html`<button class="ab-create" title=${S.btn_create_action}
            onClick=${(e) => { e.stopPropagation(); setUi({ abCreating: { page, row: r, col: c } }); }}>＋</button>`}
    </div>`;
  }

  const onDown = editing && slot ? (e) => onCellPointerDown(e, page, r, c) : null;
  // Play mode: left-click fires (dangling cells inert). Edit mode: click selects
  // the button so the inspector can configure it.
  const onClick = editing
    ? (slot ? () => setUi({ abSelected: { page, row: r, col: c } }) : null)
    : (cue ? () => postCmd("play_cue", { cue_id: cue.id }) : null);
  const onContextMenu = !editing && slot
    ? (e) => { e.preventDefault(); if (cue) postCmd("stop_cue", { cue_id: cue.id }); } : null;
  return html`<div class=${cls} data-r=${r} data-c=${c}
      style=${color ? `--ab-tint:${color}` : ""} onPointerDown=${onDown}
      onClick=${onClick} onContextMenu=${onContextMenu}>
    ${editing && slot ? html`<button class="ab-remove" title=${S.btn_remove}
        onClick=${(e) => { e.stopPropagation(); postCmd("set_button", { action: "remove", page, row: r, col: c }); }}>×</button>` : null}
    ${cue ? html`<span class="ab-num">${cue.number || ""}</span>
                 <span class="ab-name">${cue.name || cue.type}</span>` : null}
    ${slot && slot.key ? html`<span class="ab-key">${slot.key}</span>` : null}
    ${live && live.progress > 0 ? html`<div class="ab-prog" style=${`width:${(live.progress*100).toFixed(1)}%`}></div>` : null}
  </div>`;
}
