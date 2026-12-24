// SPDX-License-Identifier: GPL-3.0
// Shared dialog shell: backdrop, focus containment, Escape to close, and
// registration in modal_stack so global shortcuts stay inert while it is open.
// No preact hooks: element lifecycle is handled with a ref callback, the same
// idiom as EditCell in app.js. Preact calls the ref with null on unmount, which
// is where the registration and the previous focus are undone.
import { h } from "/vendor/preact.mjs";
import htm from "/vendor/htm.mjs";
import { pushModal, popModal, topModal } from "/modal_stack.mjs";

const html = htm.bind(h);
const FOCUSABLE = 'button, [href], input, select, textarea, [tabindex]:not([tabindex="-1"])';

// Where focus goes back to when each dialog closes.
const restoreTo = new Map();
// Ref callbacks MUST keep a stable identity across renders. An inline arrow is a
// new function every draw, and a changed ref makes preact call the old one with
// null and the new one with the element: the dialog would deregister, restore
// focus and re-focus its first control on every repaint. Cached per id instead.
const refs = new Map();

// tabIndex >= 0 is the real test, not the selector: a <button tabindex="-1">
// still matches `button`, and the dropdown's options are exactly that. Without
// this filter an open list inside a dialog would join the Tab cycle and the
// trap would wrap around an option instead of the dialog's last control.
function focusables(root) {
  return Array.from(root.querySelectorAll(FOCUSABLE))
    .filter((el) => !el.disabled && el.tabIndex >= 0);
}

function refFor(id) {
  if (!refs.has(id)) {
    refs.set(id, (el) => {
      if (el) {
        if (el.dataset.opened) return;
        el.dataset.opened = "1";
        restoreTo.set(id, document.activeElement);
        pushModal(id);
        const items = focusables(el);
        (items[0] || el).focus();
        return;
      }
      popModal(id);
      const prev = restoreTo.get(id);
      restoreTo.delete(id);
      if (prev && typeof prev.focus === "function") prev.focus();
    });
  }
  return refs.get(id);
}

const closers = new Map();

// A control that disappears while it has the focus (a picked dropdown option, a
// removed row) drops it on the body, outside the dialog: Escape would do
// nothing and Tab would walk the panel behind. On the body and not on the
// document, so that this runs before the global shortcuts: once the dialog is
// closed they are live again, and their Escape is PANIC.
document.body.addEventListener("keydown", (e) => {
  const id = topModal();
  if (!id || e.target !== document.body || (e.key !== "Escape" && e.key !== "Tab")) return;
  e.preventDefault();
  e.stopPropagation();
  if (e.key === "Escape") { closers.get(id)(); return; }
  const all = document.querySelectorAll(".modal");
  const el = all[all.length - 1];
  const items = focusables(el);
  (items[e.shiftKey ? items.length - 1 : 0] || el).focus();
});

// label names the dialog for assistive technology.
export function Modal({ id, label, onClose, closeOnBackdrop, className, children }) {
  closers.set(id, onClose);
  const onKeyDown = (e) => {
    if (e.key === "Escape") {
      e.preventDefault();
      e.stopPropagation();
      onClose();
      return;
    }
    if (e.key !== "Tab") return;
    const items = focusables(e.currentTarget);
    if (!items.length) return;
    const first = items[0], last = items[items.length - 1];
    if (e.shiftKey && document.activeElement === first) {
      e.preventDefault(); last.focus();
    } else if (!e.shiftKey && document.activeElement === last) {
      e.preventDefault(); first.focus();
    }
  };
  return html`<div class="modal-backdrop"
      onClick=${closeOnBackdrop ? (e) => { if (e.target === e.currentTarget) onClose(); } : null}>
    <div class=${"modal" + (className ? " " + className : "")}
      role="dialog" aria-modal="true" aria-label=${label} tabIndex="-1"
      onKeyDown=${onKeyDown} ref=${refFor(id)}>${children}</div>
  </div>`;
}
