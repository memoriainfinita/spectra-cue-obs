// SPDX-License-Identifier: GPL-3.0
// Cue colour arithmetic, shared by the cue rows, the Action Buttons and the
// inspector picker so all three agree on what a colour looks like.
//
// The row is not tinted with a translucent wash any more: the colour is mixed
// into the row base at full strength, which is why the text colour has to be
// computed instead of fixed -- a custom colour can be white.
//
// Relative, not the "/theme.mjs" the browser modules use: this file is imported
// straight off disk by its test, and only a relative specifier resolves both
// ways. theme.mjs touches no DOM until its function is called, so importing it
// here costs the test nothing.
import { theme } from "./theme.mjs";

// The row base and the two text candidates are tokens like every other colour:
// this file used to carry its own copy of --row, with a comment saying where it
// had been copied from. Cached because rowColors runs once per visible row and
// getComputedStyle is a style read; nothing changes these tokens while the panel
// is up, and anything that did would have to clear this.
let PALETTE_CACHE = null;
export function rowPalette() {
  if (!PALETTE_CACHE) {
    const T = theme();
    PALETTE_CACHE = { base: T("--row"), fgDark: T("--on-accent"), fgLight: T("--on-color") };
  }
  return PALETTE_CACHE;
}

const MIX = 0.7;    // how much of the cue colour survives over the row base
const DIM = 0.45;   // how far the dim variant travels from the text to the background

export const PALETTE = [
  { name: "red", value: 0xd1495b },
  { name: "orange", value: 0xe07a3f },
  { name: "yellow", value: 0xd9c04a },
  { name: "green", value: 0x4aa96c },
  { name: "blue", value: 0x4a8fd1 },
  { name: "violet", value: 0x8a6ad1 },
];

export function hex(color) {
  return "#" + ((color || 0) & 0xffffff).toString(16).padStart(6, "0");
}

const channels = (s) => [1, 3, 5].map((i) => parseInt(s.slice(i, i + 2), 16));
const toHex = (rgb) =>
  "#" + rgb.map((v) => Math.round(Math.min(255, Math.max(0, v)))
    .toString(16).padStart(2, "0")).join("");

const mix = (a, b, t) => {
  const [x, y] = [channels(a), channels(b)];
  return toHex(x.map((v, i) => v * t + y[i] * (1 - t)));
};

// WCAG relative luminance, then the candidate with the better contrast ratio.
// A fixed luminance threshold picks light text on the mixed yellow, where dark
// text is more than twice as legible.
const luminance = (s) => {
  const [r, g, b] = channels(s).map((v) => {
    const c = v / 255;
    return c <= 0.03928 ? c / 12.92 : Math.pow((c + 0.055) / 1.055, 2.4);
  });
  return 0.2126 * r + 0.7152 * g + 0.0722 * b;
};
const contrast = (a, b) => {
  const [x, y] = [luminance(a), luminance(b)];
  return (Math.max(x, y) + 0.05) / (Math.min(x, y) + 0.05);
};

// The palette is resolved after the null check, not in a default argument: a
// cue with no colour must answer without touching the DOM at all.
export function rowColors(color, palette) {
  if (!color) return null;
  const { base, fgDark, fgLight } = palette || rowPalette();
  const bg = mix(hex(color), base, MIX);
  const fg = contrast(bg, fgDark) >= contrast(bg, fgLight) ? fgDark : fgLight;
  return { bg, fg, dim: mix(bg, fg, DIM) };
}
