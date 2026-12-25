// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert/strict";
import { copyText } from "./clipboard.mjs";

// Minimal stand-in for the bits of the DOM the fallback touches.
function fakeDoc({ execResult = true, throwOnExec = false } = {}) {
  const created = [];
  const body = {
    children: [],
    appendChild(el) { this.children.push(el); },
    removeChild(el) { this.children = this.children.filter((c) => c !== el); },
  };
  return {
    created,
    body,
    createElement() {
      const el = { style: {}, attrs: {}, selected: false,
                   setAttribute(k, v) { this.attrs[k] = v; },
                   select() { this.selected = true; } };
      created.push(el);
      return el;
    },
    execCommand(cmd) {
      if (throwOnExec) throw new Error("blocked");
      this.lastCmd = cmd;
      return execResult;
    },
  };
}

test("uses the async clipboard when it exists", async () => {
  let written = null;
  const ok = await copyText("http://192.168.1.20:4470/", {
    clipboard: { writeText: async (t) => { written = t; } },
  });
  assert.equal(ok, true);
  assert.equal(written, "http://192.168.1.20:4470/");
});

test("falls back to the textarea when there is no clipboard API (plain HTTP)", async () => {
  const doc = fakeDoc();
  const ok = await copyText("http://192.168.1.20:4470/", { doc });
  assert.equal(ok, true);
  assert.equal(doc.lastCmd, "copy");
  assert.equal(doc.created[0].value, "http://192.168.1.20:4470/");
  assert.equal(doc.created[0].selected, true);
});

test("the textarea is always removed, copy or no copy", async () => {
  const doc = fakeDoc({ execResult: false });
  assert.equal(await copyText("x", { doc }), false);
  assert.equal(doc.body.children.length, 0);

  const boom = fakeDoc({ throwOnExec: true });
  assert.equal(await copyText("x", { doc: boom }), false);
  assert.equal(boom.body.children.length, 0);
});

test("a rejecting clipboard falls through to the fallback instead of reporting success", async () => {
  const doc = fakeDoc();
  const ok = await copyText("x", {
    clipboard: { writeText: async () => { throw new Error("denied"); } },
    doc,
  });
  assert.equal(ok, true);
  assert.equal(doc.lastCmd, "copy");
});

test("reports failure when there is no way to copy at all", async () => {
  assert.equal(await copyText("x", {}), false);
  assert.equal(await copyText("x", { doc: { body: {} } }), false);
});
