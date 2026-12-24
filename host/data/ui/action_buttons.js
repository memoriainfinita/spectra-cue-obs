// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { postCmd } from "/api.js";
import { icon } from "/ui_icons.mjs";
import { slotAt, resolveButtonCue, activeSet } from "/action_buttons.mjs";
import { pressable } from "/a11y.mjs";
import { typeLabel, fill } from "/i18n.mjs";
import { rowColors } from "/cue_color.mjs";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

const DRAG_THRESHOLD = 4;

// Move/swap drag from a filled cell (Edit mode). On drop over another cell,
// post set_button move; a drop outside the grid is a no-op. While dragging,
// the hovered cell gets the same drop-target highlight as a cuelist drag.
function onCellPointerDown(e, setId, page, r, c, setUi) {
  if (e.button !== 0) return;
  if (e.target.closest(".ab-remove, .ab-create, .ab-typepick")) return;
  const startX = e.clientX, startY = e.clientY;
  let dragging = false;
  let overRC = null;
  const move = (ev) => {
    if (!dragging) {
      if (Math.hypot(ev.clientX - startX, ev.clientY - startY) < DRAG_THRESHOLD) return;
      dragging = true;
      document.body.classList.add("dragging");
    }
    const el = document.elementFromPoint(ev.clientX, ev.clientY);
    const dst = el && el.closest(".ab-cell");
    const rc = dst && !(+dst.dataset.r === r && +dst.dataset.c === c)
      ? { r: +dst.dataset.r, c: +dst.dataset.c } : null;
    if ((rc && overRC && rc.r === overRC.r && rc.c === overRC.c) || (!rc && !overRC)) return;
    overRC = rc;
    setUi({ drag: rc ? { abCell: rc } : null });
  };
  const up = (ev) => {
    cleanup();
    if (!dragging) return;
    const el = document.elementFromPoint(ev.clientX, ev.clientY);
    const dst = el && el.closest(".ab-cell");
    if (dst && !(+dst.dataset.r === r && +dst.dataset.c === c))
      postCmd("set_button", { action: "move", set_id: setId, page, row: r, col: c,
        to_page: page, to_row: +dst.dataset.r, to_col: +dst.dataset.c });
  };
  function cleanup() {
    document.body.classList.remove("dragging");
    document.removeEventListener("pointermove", move);
    document.removeEventListener("pointerup", up);
    setUi({ drag: null });
  }
  document.addEventListener("pointermove", move);
  document.addEventListener("pointerup", up);
}

export function ActionButtonsPanel({ st, ui, setUi }) {
  const show = st.show;
  if (!show) return html`<div class="ab-panel empty">${S.no_show || ""}</div>`;
  const set = activeSet(show, st.activeSetId);
  if (!set) return html`<div class="ab-panel empty">${S.no_show || ""}</div>`;
  const page = Math.min(ui.abPage || 0, (set.pages || 1) - 1);
  const rows = set.rows || 4, cols = set.cols || 6;
  const layout = set.layout || [];
  const editing = !!ui.abEdit;
  const types = Object.keys(st.descriptors || {});
  const cells = [];
  for (let r = 0; r < rows; r++)
    for (let c = 0; c < cols; c++) {
      const slot = slotAt(layout, page, r, c);
      const cue = slot ? resolveButtonCue(show, slot) : null;
      cells.push(cell(st, ui, setUi, set.id, page, r, c, slot, cue, editing, types));
    }
  const pages = set.pages || 1;
  const postGrid = (patch) => postCmd("set_button_grid",
    { set_id: set.id, rows, cols, pages, ...patch });
  // Button keys are handled by the global window keydown (app.js) so they fire
  // whenever the app is focused, not only when this panel has focus.
  return html`<div class=${"ab-panel" + (editing ? " editing" : "")}>
    <div key="ab-header" class="ab-header">
      <span class="ab-title">${S.panel_buttons}</span>
      <button class=${editing ? "" : "active"} aria-pressed=${String(!editing)}
        onClick=${() => setUi({ abEdit: false, abCreating: null, abSelected: null })}>${S.btn_play}</button>
      <button class=${editing ? "active" : ""} aria-pressed=${String(editing)}
        onClick=${() => setUi({ abEdit: true, bottomTab: "inspector" })}>${S.btn_edit}</button>
      <span class="ab-pages">
        ${Array.from({ length: pages }, (_, i) => html`
          <button key=${"pg-" + i} class=${i === page ? "active" : ""}
            aria-label=${fill(S.page_n, { n: i + 1 })} aria-pressed=${String(i === page)}
            onClick=${() => setUi({ abPage: i, abCreating: null, abSelected: null })}>${i + 1}</button>`)}
        ${editing ? html`<button key="ab-addpage" class="ab-addpage" title=${S.btn_add_page_title}
          onClick=${() => postGrid({ pages: pages + 1 })}>${S.btn_add_page}</button>` : null}
      </span>
    </div>
    ${editing ? html`<div key="ab-grid-config" class="ab-grid-config">
      <label>${S.btn_grid_rows}<input type="number" min="1" max="16" value=${rows}
        onChange=${(e) => { const v = parseInt(e.target.value, 10); if (v >= 1) postGrid({ rows: v }); }} /></label>
      <label>${S.btn_grid_cols}<input type="number" min="1" max="16" value=${cols}
        onChange=${(e) => { const v = parseInt(e.target.value, 10); if (v >= 1) postGrid({ cols: v }); }} /></label>
    </div>` : null}
    <div key="ab-grid" class="ab-grid" style=${`grid-template-columns:repeat(${cols},1fr);grid-template-rows:repeat(${rows},1fr)`}>
      ${cells}
    </div>
  </div>`;
}

function cell(st, ui, setUi, setId, page, r, c, slot, cue, editing, types) {
  const live = cue && st.live[cue.id];
  const paint = cue && cue.color ? rowColors(cue.color) : null;
  const selected = editing && ui.abSelected &&
    ui.abSelected.page === page && ui.abSelected.row === r && ui.abSelected.col === c;
  const dropTarget = ui.drag && ui.drag.abCell &&
    ui.drag.abCell.r === r && ui.drag.abCell.c === c;
  const cls = ["ab-cell", slot ? "filled" : "empty", live ? "running" : "", selected ? "selected" : "",
               dropTarget ? "drop-target" : "",
               cue && st.broken.has(cue.id) ? "broken" : (slot && !cue ? "dangling" : "")].join(" ");
  const creating = editing && ui.abCreating &&
    ui.abCreating.page === page && ui.abCreating.row === r && ui.abCreating.col === c;

  // Empty cell in Edit: a ＋ opens a type picker that posts set_button create.
  // key is stable per cell position (same key on the filled branch below) so
  // Preact updates a cell in place instead of tearing DOM down — without it,
  // keyless reconciliation desyncs and throws insertBefore in OBS's CEF.
  // The picker is plain buttons, NOT a native <select>: interacting with a
  // native select inside OBS's CEF corrupts the render commit (insertBefore
  // DOMException mid-diff) and the panel stays broken until a page reload.
  const cellKey = page + "-" + r + "-" + c;
  if (editing && !slot) {
    return html`<div key=${cellKey} class=${cls} data-r=${r} data-c=${c}>
      ${creating
        ? html`<div class="ab-typepick">
            ${types.map((t) => html`<button key=${"tp-" + t} class="ab-type" data-type=${t}
              onClick=${(e) => { e.stopPropagation();
                postCmd("set_button", { action: "create", set_id: setId, page, row: r, col: c, type: t });
                setUi({ abCreating: null }); }}>${typeLabel(S, t)}</button>`)}
            <button key="tp-cancel" class="ab-type ab-type-cancel"
              onClick=${(e) => { e.stopPropagation(); setUi({ abCreating: null }); }} title=${S.cancel}
              dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>
          </div>`
        : html`<button class="ab-create" title=${S.btn_create_action}
            onClick=${(e) => { e.stopPropagation(); setUi({ abCreating: { page, row: r, col: c } }); }}>＋</button>`}
    </div>`;
  }

  const onDown = editing && slot ? (e) => onCellPointerDown(e, setId, page, r, c, setUi) : null;
  // Play mode: left-click fires (dangling cells inert). Edit mode: click selects
  // the button so the inspector can configure it.
  const onClick = editing
    ? (slot ? () => setUi({ abSelected: { page, row: r, col: c } }) : null)
    : (cue ? () => postCmd("play_cue", { cue_id: cue.id }) : null);
  // The cell itself in Play mode; in Edit mode it holds a remove button, so the
  // name inside it takes the role instead of nesting one control in another.
  const press = onClick ? pressable(onClick) : {};
  const label = cue ? [cue.number, cue.name || typeLabel(S, cue.type)].filter(Boolean).join(" ") : null;
  const onContextMenu = !editing && slot
    ? (e) => { e.preventDefault(); if (cue) postCmd("stop_cue", { cue_id: cue.id }); } : null;
  return html`<div key=${cellKey} class=${cls} data-r=${r} data-c=${c}
      style=${paint ? `--ab-tint:${paint.bg};--ab-fg:${paint.fg};--ab-fg-dim:${paint.dim}` : ""} onPointerDown=${onDown}
      ...${editing ? {} : press} aria-label=${editing ? null : label}
      onClick=${onClick} onContextMenu=${onContextMenu}>
    ${editing && slot ? html`<button class="ab-remove" title=${S.btn_remove}
        onClick=${(e) => { e.stopPropagation(); postCmd("set_button", { action: "remove", set_id: setId, page, row: r, col: c }); }}
        dangerouslySetInnerHTML=${{ __html: icon("remove", 12) }}></button>` : null}
    ${cue ? html`<span class="ab-num">${cue.number || ""}</span>
                 <span class="ab-name" ...${editing ? press : {}}>${cue.name || typeLabel(S, cue.type)}</span>` : null}
    ${slot && slot.cue_ref ? html`<span class="ab-ref" title=${S.btn_ref}>⛓</span>` : null}
    ${slot && slot.key ? html`<span class="ab-key">${slot.key}</span>` : null}
    ${live && live.progress > 0 ? html`<div class="ab-prog" style=${`width:${(live.progress*100).toFixed(1)}%`}></div>` : null}
  </div>`;
}
