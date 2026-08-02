// SPDX-License-Identifier: GPL-3.0
// Single decision point for the custom dropdown's keyboard. Kept pure so the
// rules are testable without a DOM: the component asks, it does not decide.
//   "open"   - the list was closed and should open on `index`
//   "move"   - the active option becomes `index`
//   "commit" - choose the option at `index` and close
//   "close"  - close without choosing
//   "none"   - not ours; leave the key alone
// `preventDefault` is returned rather than derived from the action because Tab
// closes the list and must still move focus on.

const OPEN_KEYS = ["Enter", " ", "ArrowDown", "ArrowUp"];

export function dropdownKey({ key, open, index, count }) {
  const none = { action: "none", index, preventDefault: false };
  if (!open)
    return OPEN_KEYS.includes(key)
      ? { action: "open", index, preventDefault: true }
      : none;
  if (key === "Escape") return { action: "close", index, preventDefault: true };
  if (key === "Tab") return { action: "close", index, preventDefault: false };
  if (count === 0) return none;
  const move = (i) => ({ action: "move", index: i, preventDefault: true });
  switch (key) {
    case "ArrowDown": return move(Math.min(index + 1, count - 1));
    case "ArrowUp": return move(Math.max(index - 1, 0));
    case "Home": return move(0);
    case "End": return move(count - 1);
    case "Enter":
    case " ": return { action: "commit", index, preventDefault: true };
    default: return none;
  }
}
