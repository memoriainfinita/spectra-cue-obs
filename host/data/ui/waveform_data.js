// SPDX-License-Identifier: GPL-3.0
// Asks the host for a cue's waveform. The host decodes with the same reader it
// plays with, so a transient sits at the same index in the drawing and in the
// delivery; a second decoder here could not promise that. Keyed by target so
// two cues on the same file share one request. Redraw is pushed via setRedraw
// (setStrings idiom) because the fetch is async and there are no Preact hooks.

const TOKEN = window.SPECTRA_TOKEN;
let redraw = () => {};
export function setRedraw(fn) { redraw = fn; }

const cache = new Map();     // target -> { status, sampleRate, channels, duration }
const windows = new Map();   // target|from|to|width|ch -> Float32Array of min,max pairs

async function getJson(url, fetchImpl) {
  const f = fetchImpl || fetch;
  const res = await f(url, { headers: { "X-Spectra-Token": TOKEN } });
  if (!res || !res.ok) throw new Error("peaks");
  return res.json();
}

// The cue's format and length. One bin is asked for because the answer carries
// the metadata either way and a wider one would be thrown away.
export function requestPeaks(cueId, target, fetchImpl) {
  const key = target || "";
  const hit = cache.get(key);
  if (hit) return hit;
  const entry = { status: "loading", sampleRate: 0, channels: 0, duration: 0 };
  cache.set(key, entry);
  (async () => {
    try {
      const j = await getJson("/api/peaks?cue=" + encodeURIComponent(cueId) + "&bins=1", fetchImpl);
      cache.set(key, {
        status: "ready",
        sampleRate: j.rate || 0,
        channels: j.channels || 0,
        duration: j.rate ? (j.length / j.rate) * 1000 : 0,
      });
    } catch (e) {
      cache.set(key, { status: "error", sampleRate: 0, channels: 0, duration: 0 });
    }
    redraw();
  })();
  return entry;
}

// One span of the file at one width. Null while it is on its way: the caller
// draws what it can and is called back through setRedraw.
export function requestWindow(cueId, target, from, to, width, channel, fetchImpl) {
  const key = (target || "") + "|" + from + "|" + to + "|" + width + "|" + channel;
  const hit = windows.get(key);
  if (hit !== undefined) return hit;
  windows.set(key, null);
  (async () => {
    try {
      const j = await getJson(
        "/api/peaks?cue=" + encodeURIComponent(cueId) +
        "&from=" + from + "&to=" + to + "&bins=" + width + "&ch=" + channel, fetchImpl);
      const flat = new Float32Array((j.bins || []).length * 2);
      (j.bins || []).forEach((b, i) => { flat[i * 2] = b[0]; flat[i * 2 + 1] = b[1]; });
      windows.set(key, flat);
    } catch (e) {
      windows.set(key, new Float32Array(0));
    }
    redraw();
  })();
  return null;
}

// A file whose peaks were drawn before it changed has to be asked again.
export function forgetPeaks(target) {
  const key = target || "";
  cache.delete(key);
  for (const k of Array.from(windows.keys()))
    if (k.startsWith(key + "|")) windows.delete(k);
}
