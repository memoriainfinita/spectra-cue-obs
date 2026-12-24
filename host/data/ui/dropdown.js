// SPDX-License-Identifier: GPL-3.0
// Custom dropdown: a button plus an absolutely-positioned list of options.
// Never a native <select> — interacting with one inside the host's CEF can
// corrupt the Preact DOM commit (same pathology as the Action Buttons type
// picker). One dropdown open at a time; outside pointerdown or Escape closes it.
//
// Keyboard follows the combobox pattern: focus stays on the button while the
// list is open and the active option is named by aria-activedescendant. Moving
// focus into the list instead would fight the document-level pointerdown that
// closes on click-outside, and would owe a focus restore on close.
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { dropdownKey } from "/dropdown_keys.mjs";
import { icon } from "/ui_icons.mjs";

const html = htm.bind(h);

let openId = null;
let activeIdx = -1;      // keyboard-active option while open; -1 = none
let redraw = () => {};
export function setDropdownRedraw(fn) { redraw = fn; }

function close() { if (openId !== null) { openId = null; activeIdx = -1; redraw(); } }
document.addEventListener("pointerdown", (e) => {
  if (openId !== null && !e.target.closest(".dd")) close();
});
// Escape closes the open list and stops there: letting it through would reach
// the document-level shortcut handler, whose Escape is panic. This listener is
// in the capture phase, so it runs before the component's own handler and owns
// Escape outright.
document.addEventListener("keydown", (e) => {
  if (e.key !== "Escape" || openId === null) return;
  e.preventDefault();
  e.stopPropagation();
  close();
}, true);

// Scrolls the keyboard-active option into view. An inline ref is fine here,
// unlike modal.js: this is idempotent and has no registration or focus side
// effect, so preact re-invoking it on every draw costs nothing.
const scrollActive = (el) => { if (el) el.scrollIntoView({ block: "nearest" }); };

// Props: id (stable per call site), value, options [{value,label}], onChange,
// className, placeholder (label when no option matches), buttonLabel (overrides
// the button text), ariaLabel (names it where no <label> wraps it), openOn: "click" (default) | "dblclick".
export function Dropdown({ id, value, options, onChange, className,
                           buttonLabel, placeholder, openOn, ariaLabel, disabled }) {
  const open = openId === id;
  const currentIdx = options.findIndex((o) => o.value === value);
  const current = currentIdx >= 0 ? options[currentIdx] : null;
  const label = buttonLabel !== undefined ? buttonLabel
    : current ? current.label : (placeholder || "");
  const optId = (i) => "ddo-" + id + "-" + i;
  const choose = (i) => {
    const o = options[i];
    openId = null;
    activeIdx = -1;
    redraw();
    if (o && o.value !== value) onChange(o.value);
  };
  const toggle = (e) => {
    e.stopPropagation();
    openId = open ? null : id;
    activeIdx = open ? -1 : currentIdx;
    redraw();
  };
  // Every key this control consumes must stop propagating: the document-level
  // handler in app.js treats an arrow on a focused <button> as a global
  // shortcut and would move the playhead while the user walks the list.
  const onKeyDown = (e) => {
    const r = dropdownKey({ key: e.key, open, index: activeIdx, count: options.length });
    if (r.action === "none") return;
    if (r.preventDefault) { e.preventDefault(); e.stopPropagation(); }
    switch (r.action) {
      case "open": openId = id; activeIdx = currentIdx; redraw(); break;
      case "move": activeIdx = r.index; redraw(); break;
      case "commit": choose(r.index); break;
      case "close": close(); break;
    }
  };
  return html`<span class=${"dd" + (className ? " " + className : "")}>
    <button type="button" class="dd-btn" disabled=${!!disabled}
      aria-haspopup="listbox" aria-expanded=${open ? "true" : "false"}
      aria-controls=${open ? "ddl-" + id : null}
      aria-label=${ariaLabel ? [ariaLabel, label || (current && current.label)].filter(Boolean).join(": ") : null}
      title=${ariaLabel || null}
      aria-activedescendant=${open && activeIdx >= 0 ? optId(activeIdx) : null}
      onKeyDown=${onKeyDown}
      onClick=${openOn === "dblclick" ? null : toggle}
      onDblClick=${openOn === "dblclick" ? toggle : null}>
      <span class="dd-label">${label}</span><span class="dd-caret"
        dangerouslySetInnerHTML=${{ __html: icon("caret", 12) }}></span>
    </button>
    ${open ? html`<div class="dd-list" role="listbox" id=${"ddl-" + id}
      aria-label=${ariaLabel || null}>
      ${options.map((o, i) => html`<button type="button" key=${o.value}
        id=${optId(i)} role="option" tabIndex="-1"
        aria-selected=${o.value === value ? "true" : "false"}
        ref=${i === activeIdx ? scrollActive : null}
        class=${"dd-item" + (o.value === value ? " active" : "")
          + (i === activeIdx ? " kbd" : "")}
        onClick=${(e) => { e.stopPropagation(); choose(i); }}>${o.label}</button>`)}
    </div>` : null}
  </span>`;
}
