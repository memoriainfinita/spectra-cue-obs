// SPDX-License-Identifier: GPL-3.0
// Single decision point for the document-level key handler. Kept pure so the
// rules are testable without a DOM: the handler asks, it does not decide.
//   "ignore"   - the key belongs to a text field, or a dialog owns the keyboard
//   "activate" - the focused control claims Space/Enter itself
//   "global"   - run the global shortcut

const TYPING_TAGS = ["input", "textarea", "select"];
const ACTIVATABLE_TAGS = ["button", "a", "summary"];

export function classifyKey({ key, tag, modalOpen }) {
  const t = String(tag || "").toLowerCase();
  if (modalOpen) return "ignore";
  if (TYPING_TAGS.includes(t)) return "ignore";
  if ((key === " " || key === "Enter") && ACTIVATABLE_TAGS.includes(t)) return "activate";
  return "global";
}
