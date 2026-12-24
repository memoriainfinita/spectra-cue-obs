// SPDX-License-Identifier: GPL-3.0
import test from "node:test";
import assert from "node:assert/strict";
import { pressable, arrowStep, intIn, seekSlider } from "./a11y.mjs";

function key(name, extra = {}) {
  const el = {};
  const e = { key: name, target: el, currentTarget: el, stopped: false, prevented: false,
              preventDefault() { e.prevented = true; }, stopPropagation() { e.stopped = true; },
              ...extra };
  return e;
}

test("Enter and Space press, and never reach the global GO", () => {
  let n = 0;
  const p = pressable(() => n++);
  for (const k of ["Enter", " "]) {
    const e = key(k);
    p.onKeyDown(e);
    assert.equal(e.stopped, true);
    assert.equal(e.prevented, true);
  }
  assert.equal(n, 2);
});

test("other keys, and keys from a control inside, are left alone", () => {
  let n = 0;
  const p = pressable(() => n++);
  const esc = key("Escape");
  p.onKeyDown(esc);
  assert.equal(esc.stopped, false);   // Escape is PANIC and has to get through
  const inner = key("Enter", { target: {} });
  p.onKeyDown(inner);
  assert.equal(inner.stopped, false);
  assert.equal(n, 0);
});

test("holding the key down presses once", () => {
  let n = 0;
  const p = pressable(() => n++);
  p.onKeyDown(key(" "));
  p.onKeyDown(key(" ", { repeat: true }));
  assert.equal(n, 1);
});

test("focus left by a click is given back, keyboard focus stays", () => {
  const p = pressable(() => {});
  const el = (visible) => ({ blurred: false, matches: () => visible, blur() { this.blurred = true; } });
  const mouse = el(false), kbd = el(true);
  p.onFocus({ currentTarget: mouse });
  p.onFocus({ currentTarget: kbd });
  assert.equal(mouse.blurred, true);
  assert.equal(kbd.blurred, false);
});

test("arrowStep answers only for its axis", () => {
  assert.equal(arrowStep("ArrowLeft", "x"), -1);
  assert.equal(arrowStep("ArrowRight", "x"), 1);
  assert.equal(arrowStep("ArrowUp", "x"), null);
  assert.equal(arrowStep("ArrowUp", "y"), -1);
  assert.equal(arrowStep("Enter", "y"), null);
});

test("intIn clamps and never yields NaN", () => {
  assert.equal(intIn("20", 1, 16), 16);
  assert.equal(intIn("0", 1, 16), 1);
  assert.equal(intIn("7", 1, 16), 7);
  assert.equal(intIn("", 0, 127), 0);
});

test("a seek slider steps, clamps and goes home", () => {
  const at = [];
  const s = seekSlider({ label: "p", value: 4000, max: 10000, step: 5000, text: "4s",
                         onSeek: (ms) => at.push(ms) });
  for (const k of ["ArrowRight", "ArrowLeft", "Home", "ArrowUp"]) s.onKeyDown(key(k));
  assert.deepEqual(at, [9000, 0, 0]);
  assert.equal(s["aria-valuenow"], 4000);
});
