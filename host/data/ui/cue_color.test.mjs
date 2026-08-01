// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { PALETTE, hex, rowColors, ROW_BASE } from "./cue_color.mjs";

test("the palette is the six spec colors, in order", () => {
  assert.deepEqual(PALETTE.map((p) => hex(p.value)),
    ["#d1495b", "#e07a3f", "#d9c04a", "#4aa96c", "#4a8fd1", "#8a6ad1"]);
});

test("hex pads short values to six digits", () => {
  assert.equal(hex(0), "#000000");
  assert.equal(hex(0x4a8fd1), "#4a8fd1");
});

test("no color means no custom properties at all", () => {
  assert.equal(rowColors(0), null);
  assert.equal(rowColors(null), null);
  assert.equal(rowColors(undefined), null);
});

test("the row background is the cue color mixed into the row base", () => {
  // Pure white at 70% over the #23272f base: 0.7*255 + 0.3*35 = 189 -> bd.
  assert.equal(rowColors(0xffffff, ROW_BASE).bg, "#bdbec1");
});

test("dark backgrounds get light text, light backgrounds get near-black", () => {
  assert.equal(rowColors(0xd1495b).fg, "#f0f2f5");   // red mix, luminance ~0.11
  assert.equal(rowColors(0xd9c04a).fg, "#101010");   // yellow mix, luminance ~0.29
  assert.equal(rowColors(0xffffff).fg, "#101010");
  assert.equal(rowColors(0x010101).fg, "#f0f2f5");
});

test("the dim variant sits between the text and its background", () => {
  const { bg, fg, dim } = rowColors(0x4a8fd1);
  assert.notEqual(dim, fg);
  assert.notEqual(dim, bg);
  // Halfway-ish: every channel is between the two, inclusive.
  const ch = (s) => [1, 3, 5].map((i) => parseInt(s.slice(i, i + 2), 16));
  const [b, f, d] = [ch(bg), ch(fg), ch(dim)];
  d.forEach((v, i) => assert.ok(v >= Math.min(b[i], f[i]) && v <= Math.max(b[i], f[i])));
});
