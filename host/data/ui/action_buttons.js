// SPDX-License-Identifier: GPL-3.0
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { slotAt, buttonsOnPage, resolveButtonCue } from "/action_buttons.mjs";

const html = htm.bind(h);
let S = {};
export function setStrings(s) { S = s; }

export function ActionButtonsPanel({ st, ui, setUi }) {
  const show = st.show;
  if (!show) return html`<div class="ab-panel empty">${S.no_show || ""}</div>`;
  const page = Math.min(ui.abPage || 0, (show.button_pages || 1) - 1);
  const rows = show.button_rows || 4, cols = show.button_cols || 6;
  const layout = show.button_layout || [];
  const editing = !!ui.abEdit;
  const cells = [];
  for (let r = 0; r < rows; r++)
    for (let c = 0; c < cols; c++) {
      const slot = slotAt(layout, page, r, c);
      const cue = slot ? resolveButtonCue(show, slot) : null;
      cells.push(cell(st, r, c, slot, cue, editing));
    }
  return html`<div class=${"ab-panel" + (editing ? " editing" : "")}>
    <div class="ab-header">
      <span class="ab-title">${S.panel_buttons}</span>
      <button class=${editing ? "" : "active"} onClick=${() => setUi({ abEdit: false })}>${S.btn_play}</button>
      <button class=${editing ? "active" : ""} onClick=${() => setUi({ abEdit: true })}>${S.btn_edit}</button>
      <span class="ab-pages">
        ${Array.from({ length: show.button_pages || 1 }, (_, i) => html`
          <button class=${i === page ? "active" : ""} onClick=${() => setUi({ abPage: i })}>${i + 1}</button>`)}
      </span>
    </div>
    <div class="ab-grid" style=${`grid-template-columns:repeat(${cols},1fr);grid-template-rows:repeat(${rows},1fr)`}>
      ${cells}
    </div>
  </div>`;
}

function cell(st, r, c, slot, cue, editing) {
  const live = cue && st.live[cue.id];
  const color = cue && cue.color ? "#" + cue.color.toString(16).padStart(6, "0") : null;
  const cls = ["ab-cell", slot ? "filled" : "empty", live ? "running" : "",
               cue && st.broken.has(cue.id) ? "broken" : (slot && !cue ? "dangling" : "")].join(" ");
  return html`<div class=${cls} data-r=${r} data-c=${c}
      style=${color ? `--ab-tint:${color}` : ""}>
    ${cue ? html`<span class="ab-num">${cue.number || ""}</span>
                 <span class="ab-name">${cue.name || cue.type}</span>` : null}
    ${slot && slot.key ? html`<span class="ab-key">${slot.key}</span>` : null}
    ${live && live.progress > 0 ? html`<div class="ab-prog" style=${`width:${(live.progress*100).toFixed(1)}%`}></div>` : null}
  </div>`;
}
