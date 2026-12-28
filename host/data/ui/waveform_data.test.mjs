// SPDX-License-Identifier: GPL-3.0
import { test } from "node:test";
import assert from "node:assert";

globalThis.window = { SPECTRA_TOKEN: "T" };
const { requestPeaks, requestWindow, forgetPeaks, checkPeaks, setRedraw, setFileChanged } =
  await import("./waveform_data.js");

const settle = () => new Promise((r) => setTimeout(r, 0));

test("peaks come from the host endpoint, not from a browser decode", async () => {
  const calls = [];
  const fetchStub = async (url) => {
    calls.push(url);
    return { ok: true, json: async () => ({ rate: 48000, length: 96000, channels: 2, bins: [[-0.5, 0.5]] }) };
  };
  forgetPeaks("a.wav");
  const first = requestPeaks("cue-1", "a.wav", fetchStub);
  assert.equal(first.status, "loading");
  await settle();
  const entry = requestPeaks("cue-1", "a.wav", fetchStub);
  assert.ok(calls[0].startsWith("/api/peaks?cue=cue-1"));
  assert.equal(entry.status, "ready");
  assert.equal(entry.sampleRate, 48000);
  assert.equal(entry.channels, 2);
  assert.equal(entry.duration, 2000);
  // One request per target, however many cues point at it.
  requestPeaks("cue-2", "a.wav", fetchStub);
  assert.equal(calls.length, 1);
});

test("a failed fetch leaves the entry empty instead of throwing", async () => {
  forgetPeaks("bad.wav");
  requestPeaks("cue-1", "bad.wav", async () => ({ ok: false }));
  await settle();
  const entry = requestPeaks("cue-1", "bad.wav", async () => ({ ok: false }));
  assert.equal(entry.status, "error");
  assert.equal(entry.sampleRate, 0);
  assert.equal(entry.duration, 0);
});

test("a window asks for its span, its width and its channel", async () => {
  let seen = "";
  const fetchStub = async (url) => {
    seen = url;
    return { ok: true, json: async () => ({ bins: [[-1, 1], [-0.5, 0.5]] }) };
  };
  forgetPeaks("b.wav");
  assert.equal(requestWindow("cue-1", "b.wav", 100, 200, 2, 1, fetchStub), null);
  await settle();
  assert.ok(seen.includes("from=100"));
  assert.ok(seen.includes("to=200"));
  assert.ok(seen.includes("bins=2"));
  assert.ok(seen.includes("ch=1"));
  const flat = requestWindow("cue-1", "b.wav", 100, 200, 2, 1, fetchStub);
  assert.deepEqual(Array.from(flat), [-1, 1, -0.5, 0.5]);
});

test("the same window is fetched once", async () => {
  let calls = 0;
  const fetchStub = async () => { calls++; return { ok: true, json: async () => ({ bins: [] }) }; };
  forgetPeaks("c.wav");
  requestWindow("cue-1", "c.wav", 0, 10, 4, -1, fetchStub);
  requestWindow("cue-1", "c.wav", 0, 10, 4, -1, fetchStub);
  await settle();
  requestWindow("cue-1", "c.wav", 0, 10, 4, -1, fetchStub);
  assert.equal(calls, 1);
});

test("a redraw is pushed when an answer lands", async () => {
  let redraws = 0;
  setRedraw(() => { redraws++; });
  forgetPeaks("d.wav");
  requestPeaks("cue-1", "d.wav", async () => ({
    ok: true, json: async () => ({ rate: 48000, length: 48000, channels: 1, bins: [] }) }));
  await settle();
  assert.ok(redraws >= 1);
  setRedraw(() => {});
});

// A host whose file can be swapped under the same path.
const fakeHost = (file) => {
  const calls = [];
  const fetchStub = async (url) => {
    calls.push(url);
    return { ok: true, json: async () => ({ rate: 48000, length: file.length, channels: 1,
                                            version: file.version, bins: [[-file.peak, file.peak]] }) };
  };
  return { calls, fetchStub };
};

test("a file replaced at the same path is drawn again", async () => {
  const file = { length: 48000, version: "1", peak: 0.5 };
  const { fetchStub } = fakeHost(file);
  let changes = 0;
  setFileChanged(() => { changes++; });
  requestPeaks("cue-1", "e.wav", fetchStub);
  requestWindow("cue-1", "e.wav", 0, 10, 1, -1, fetchStub);
  await settle();

  Object.assign(file, { length: 96000, version: "2", peak: 1 });
  assert.equal(requestPeaks("cue-1", "e.wav", fetchStub).duration, 1000);
  await checkPeaks("cue-1", "e.wav", fetchStub);
  assert.equal(requestPeaks("cue-1", "e.wav", fetchStub).duration, 2000);
  assert.equal(requestWindow("cue-1", "e.wav", 0, 10, 1, -1, fetchStub), null);
  await settle();
  assert.deepEqual(Array.from(requestWindow("cue-1", "e.wav", 0, 10, 1, -1, fetchStub)), [-1, 1]);
  assert.equal(changes, 1);
  setFileChanged(() => {});
});

test("an unchanged file keeps its drawing", async () => {
  const { calls, fetchStub } = fakeHost({ length: 48000, version: "1", peak: 0.5 });
  requestPeaks("cue-1", "f.wav", fetchStub);
  requestWindow("cue-1", "f.wav", 0, 10, 1, -1, fetchStub);
  await settle();
  await checkPeaks("cue-1", "f.wav", fetchStub);
  assert.ok(requestWindow("cue-1", "f.wav", 0, 10, 1, -1, fetchStub));
  assert.equal(calls.length, 3);
});

test("a check the host does not answer leaves the drawing alone", async () => {
  const { fetchStub } = fakeHost({ length: 48000, version: "1", peak: 0.5 });
  requestPeaks("cue-1", "g.wav", fetchStub);
  await settle();
  await checkPeaks("cue-1", "g.wav", async () => ({ ok: false }));
  assert.equal(requestPeaks("cue-1", "g.wav", fetchStub).status, "ready");
});

test("a wave that failed is asked again by the check", async () => {
  requestPeaks("cue-1", "h.wav", async () => ({ ok: false }));
  await settle();
  const { fetchStub } = fakeHost({ length: 48000, version: "1", peak: 0.5 });
  await checkPeaks("cue-1", "h.wav", fetchStub);
  assert.equal(requestPeaks("cue-1", "h.wav", fetchStub).status, "ready");
});

test("an answer about the old file does not land after the change", async () => {
  let release;
  const slow = async () => {
    await new Promise((r) => { release = r; });
    return { ok: true, json: async () => ({ bins: [[-0.1, 0.1]] }) };
  };
  requestWindow("cue-1", "i.wav", 0, 10, 1, -1, slow);
  forgetPeaks("i.wav");
  const { fetchStub } = fakeHost({ length: 48000, version: "2", peak: 1 });
  requestWindow("cue-1", "i.wav", 0, 10, 1, -1, fetchStub);
  await settle();
  release();
  await settle();
  assert.deepEqual(Array.from(requestWindow("cue-1", "i.wav", 0, 10, 1, -1, fetchStub)), [-1, 1]);
});
