// SPDX-License-Identifier: GPL-3.0
// Fetches a cue's media, decodes it, and caches its peaks. Keyed by target so
// two cues on the same file share one decode. The host stays the player; this
// only produces a static waveform. Redraw is pushed via setRedraw (setStrings
// idiom) because the decode is async and there are no Preact hooks.
import { mixdown, computePeaks } from "/waveform_peaks.mjs";

const TOKEN = window.SPECTRA_TOKEN;
const BUCKETS = 2000;
let redraw = () => {};
export function setRedraw(fn) { redraw = fn; }

let audioCtx = null;
const cache = new Map();   // target -> { status, peaks, duration }

export function requestPeaks(cueId, target) {
  const key = target || "";
  const hit = cache.get(key);
  if (hit) return hit;
  const entry = { status: "loading", peaks: null, channelPeaks: null, channels: 0,
                  rawChannels: null, mono: null, sampleRate: 0, duration: 0 };
  cache.set(key, entry);
  decode(cueId, key);
  return entry;
}

async function decode(cueId, key) {
  try {
    const res = await fetch("/api/media?cue=" + encodeURIComponent(cueId),
                            { headers: { "X-Spectra-Token": TOKEN } });
    if (!res.ok) throw new Error("media " + res.status);
    const bytes = await res.arrayBuffer();
    audioCtx = audioCtx || new (window.AudioContext || window.webkitAudioContext)();
    const audio = await audioCtx.decodeAudioData(bytes);
    const channels = [];
    for (let c = 0; c < audio.numberOfChannels; c++) channels.push(audio.getChannelData(c));
    const mono = mixdown(channels);
    const peaks = computePeaks(mono, BUCKETS);
    const channelPeaks = channels.map((ch) => computePeaks(ch, BUCKETS));
    cache.set(key, { status: "ready", peaks, channelPeaks, channels: channels.length,
                     rawChannels: channels, mono, sampleRate: audioCtx.sampleRate,
                     duration: audio.duration * 1000 });
  } catch (e) {
    cache.set(key, { status: "error", peaks: null, channelPeaks: null, channels: 0,
                     rawChannels: null, mono: null, sampleRate: 0, duration: 0 });
  }
  redraw();
}
