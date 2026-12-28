// SPDX-License-Identifier: GPL-3.0
// Asks the host for a cue's waveform. The host decodes with the same reader it
// plays with, so a transient sits at the same index in the drawing and in the
// delivery; a second decoder here could not promise that. Keyed by target so
// two cues on the same file share one request. Redraw is pushed via setRedraw
// (setStrings idiom) because the fetch is async and there are no Preact hooks.

const TOKEN = window.SPECTRA_TOKEN;
let redraw = () => {};
export function setRedraw(fn) { redraw = fn; }
let fileChanged = () => {};
export function setFileChanged(fn) { fileChanged = fn; }

const cache = new Map();     // target -> { status, sampleRate, channels, duration, version }
const windows = new Map();   // target|from|to|width|ch -> { data: Float32Array of min,max pairs }

async function getJson(url, fetchImpl) {
  const f = fetchImpl || fetch;
  const res = await f(url, { headers: { "X-Spectra-Token": TOKEN } });
  if (!res || !res.ok) throw new Error("peaks");
  return res.json();
}

const readyEntry = (j) => ({
  status: "ready",
  sampleRate: j.rate || 0,
  channels: j.channels || 0,
  duration: j.rate ? (j.length / j.rate) * 1000 : 0,
  version: j.version || "",
});

// The cue's format and length. One bin is asked for because the answer carries
// the metadata either way and a wider one would be thrown away.
export function requestPeaks(cueId, target, fetchImpl) {
  const key = target || "";
  const hit = cache.get(key);
  if (hit) return hit;
  const entry = { status: "loading", sampleRate: 0, channels: 0, duration: 0 };
  cache.set(key, entry);
  (async () => {
    let answer;
    try {
      answer = readyEntry(await getJson(
        "/api/peaks?cue=" + encodeURIComponent(cueId) + "&bins=1", fetchImpl));
    } catch (e) {
      answer = { status: "error", sampleRate: 0, channels: 0, duration: 0 };
    }
    if (cache.get(key) !== entry) return;   // forgotten while it was on its way
    cache.set(key, answer);
    redraw();
  })();
  return entry;
}

// One span of the file at one width. Null while it is on its way: the caller
// draws what it can and is called back through setRedraw.
export function requestWindow(cueId, target, from, to, width, channel, fetchImpl) {
  const key = (target || "") + "|" + from + "|" + to + "|" + width + "|" + channel;
  const hit = windows.get(key);
  if (hit) return hit.data;
  const slot = { data: null };   // an answer to a forgotten slot reaches nobody
  windows.set(key, slot);
  (async () => {
    try {
      const j = await getJson(
        "/api/peaks?cue=" + encodeURIComponent(cueId) +
        "&from=" + from + "&to=" + to + "&bins=" + width + "&ch=" + channel, fetchImpl);
      const flat = new Float32Array((j.bins || []).length * 2);
      (j.bins || []).forEach((b, i) => { flat[i * 2] = b[0]; flat[i * 2 + 1] = b[1]; });
      slot.data = flat;
    } catch (e) {
      slot.data = new Float32Array(0);
    }
    redraw();
  })();
  return null;
}

// Asks whether the file behind a drawn wave is still the same one, and starts
// over if it is not. An empty span, so the host opens the file without decoding
// it. No answer says nothing about the file, so what is drawn stays.
export async function checkPeaks(cueId, target, fetchImpl) {
  const key = target || "";
  const known = cache.get(key);
  if (!known || known.status === "loading") return;
  let now;
  try {
    now = readyEntry(await getJson(
      "/api/peaks?cue=" + encodeURIComponent(cueId) + "&bins=1&to=0", fetchImpl));
  } catch (e) { return; }
  if (cache.get(key) !== known) return;
  if (known.status === "ready" && now.version === known.version) return;
  forgetPeaks(key);
  cache.set(key, now);
  redraw();
  fileChanged();
}

// Drops the format and every window drawn from this file.
export function forgetPeaks(target) {
  const key = target || "";
  cache.delete(key);
  for (const k of Array.from(windows.keys()))
    if (k.startsWith(key + "|")) windows.delete(k);
}
