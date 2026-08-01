// SPDX-License-Identifier: GPL-3.0
// Custom dropdown: a button plus an absolutely-positioned list of options.
// Never a native <select> — interacting with one inside OBS's CEF can corrupt
// the Preact DOM commit (same pathology as the Action Buttons type picker).
// One dropdown open at a time; outside pointerdown or Escape closes it.
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";

const html = htm.bind(h);

let openId = null;
let redraw = () => {};
export function setDropdownRedraw(fn) { redraw = fn; }

function close() { if (openId !== null) { openId = null; redraw(); } }
document.addEventListener("pointerdown", (e) => {
  if (openId !== null && !e.target.closest(".dd")) close();
});
// Escape closes the open list and stops there: letting it through would reach
// the document-level shortcut handler, whose Escape is panic.
document.addEventListener("keydown", (e) => {
  if (e.key !== "Escape" || openId === null) return;
  e.preventDefault();
  e.stopPropagation();
  close();
}, true);

// Props: id (stable per call site), value, options [{value,label}], onChange,
// className, placeholder (label when no option matches), buttonLabel (overrides
// the button text), openOn: "click" (default) | "dblclick".
export function Dropdown({ id, value, options, onChange, className,
                           buttonLabel, placeholder, openOn }) {
  const open = openId === id;
  const current = options.find((o) => o.value === value);
  const label = buttonLabel !== undefined ? buttonLabel
    : current ? current.label : (placeholder || "");
  const toggle = (e) => {
    e.stopPropagation();
    openId = open ? null : id;
    redraw();
  };
  return html`<span class=${"dd" + (className ? " " + className : "")}>
    <button type="button" class="dd-btn"
      onClick=${openOn === "dblclick" ? null : toggle}
      onDblClick=${openOn === "dblclick" ? toggle : null}>
      <span class="dd-label">${label}</span><span class="dd-caret">▾</span>
    </button>
    ${open ? html`<div class="dd-list">
      ${options.map((o) => html`<button type="button" key=${o.value}
        class=${"dd-item" + (o.value === value ? " active" : "")}
        onClick=${(e) => { e.stopPropagation(); openId = null; redraw();
          if (o.value !== value) onChange(o.value); }}>${o.label}</button>`)}
    </div>` : null}
  </span>`;
}
