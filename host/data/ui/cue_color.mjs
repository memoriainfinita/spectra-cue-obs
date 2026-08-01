// SPDX-License-Identifier: GPL-3.0
// Cue colour arithmetic, shared by the cue rows, the Action Buttons and the
// inspector picker so all three agree on what a colour looks like.
//
// The row is not tinted with a translucent wash any more: the colour is mixed
// into the row base at full strength, which is why the text colour has to be
// computed instead of fixed -- a custom colour can be white.

export const ROW_BASE = "#23272f";   // --row in styles.css
const FG_LIGHT = "#f0f2f5";
const FG_DARK = "#101010";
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

export function rowColors(color, base = ROW_BASE) {
  if (!color) return null;
  const bg = mix(hex(color), base, MIX);
  const fg = contrast(bg, FG_DARK) >= contrast(bg, FG_LIGHT) ? FG_DARK : FG_LIGHT;
  return { bg, fg, dim: mix(bg, fg, DIM) };
}
