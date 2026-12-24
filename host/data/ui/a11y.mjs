// SPDX-License-Identifier: GPL-3.0
// Keyboard access for things that are not a <button>. Pure: returns props, or
// decides about a key; no DOM lookups.

// Makes a span or a div operable: spread it on the element.
//
// A click must not leave the focus behind. Space is GO for the whole panel
// except on a focused control, so a cell clicked with the mouse that kept the
// focus would swallow the next GO. Focus that came from the keyboard stays.
export function pressable(onPress) {
  return {
    role: "button",
    tabIndex: 0,
    onFocus: (e) => { if (!e.currentTarget.matches(":focus-visible")) e.currentTarget.blur(); },
    onKeyDown: (e) => {
      if (e.target !== e.currentTarget || (e.key !== "Enter" && e.key !== " ")) return;
      e.preventDefault();
      e.stopPropagation();   // or the document handler would fire GO as well
      if (!e.repeat) onPress(e);
    },
  };
}

// Arrow keys as a signed step along one axis, or null when the key is not ours.
export function arrowStep(key, axis) {
  const [less, more] = axis === "x" ? ["ArrowLeft", "ArrowRight"] : ["ArrowUp", "ArrowDown"];
  return key === less ? -1 : key === more ? 1 : null;
}

// Clamped integer out of an input. An emptied field reads as the lower bound,
// never as NaN, which JSON would send as null.
export function intIn(text, lo, hi) {
  const n = parseInt(text, 10);
  return Number.isFinite(n) ? Math.min(hi, Math.max(lo, n)) : lo;
}

// A scrub bar as a slider: arrows step, Home goes back to the start. Times in ms.
export function seekSlider({ label, value, max, step, text, onSeek }) {
  return {
    role: "slider",
    tabIndex: 0,
    "aria-label": label,
    "aria-valuemin": 0,
    "aria-valuemax": Math.round(max),
    "aria-valuenow": Math.round(value),
    "aria-valuetext": text,
    onFocus: (e) => { if (!e.currentTarget.matches(":focus-visible")) e.currentTarget.blur(); },
    onKeyDown: (e) => {
      const dir = arrowStep(e.key, "x");
      if (dir === null && e.key !== "Home") return;
      e.preventDefault();
      e.stopPropagation();
      onSeek(e.key === "Home" ? 0 : Math.round(Math.min(max, Math.max(0, value + dir * step))));
    },
  };
}
