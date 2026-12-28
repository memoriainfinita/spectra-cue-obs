// SPDX-License-Identifier: GPL-3.0
// The playing window of an audio or video cue, and the duration that comes from
// it. Pure: no Preact, no DOM, node-testable.
//
// A media cue stores no duration: it stores media_in_ms and media_out_ms,
// positions in the file, and the speed stands between those and the timeline.
// Writing duration_ms to the host moves the out-point (duration_to_media_out,
// core/src/show_io.cpp); this is the same conversion, for reading.

const param = (cue, key) => (cue.params || {})[key];

export function isMedia(cue) { return cue.type === "audio" || cue.type === "video"; }
export function mediaIn(cue) { return param(cue, "media_in_ms") || 0; }
export function rateOf(cue) { const r = param(cue, "rate"); return r > 0 ? r : 1; }
export function isLooping(cue) { return isMedia(cue) && !!param(cue, "loop"); }

// The duration set on this cue, or null when it plays its natural length. In a
// looping cue it is one pass, not the total of all of them.
export function ownDuration(cue) {
  if (!isMedia(cue)) return cue.duration_ms != null ? cue.duration_ms : null;
  const out = param(cue, "media_out_ms");
  return out != null ? Math.round((out - mediaIn(cue)) / rateOf(cue)) : null;
}

// Where the window ends in the file, or null when it cannot be told: without an
// out-point it comes from the natural duration, which for a looping cue is
// unknown or counts every pass.
export function outPoint(cue, naturalMs) {
  const out = param(cue, "media_out_ms");
  if (out != null) return out;
  if (naturalMs == null || isLooping(cue)) return null;
  return Math.round(mediaIn(cue) + naturalMs * rateOf(cue));
}

// A position in the file as playing time from the in-point.
export function playingTime(cue, fileMs) {
  return Math.max(0, Math.round((fileMs - mediaIn(cue)) / rateOf(cue)));
}

// The value a duration cell starts from when it is edited. A finite loop shows
// its total, which is not what gets written, so it starts empty instead.
export function editableDuration(cue, shownMs) {
  const own = ownDuration(cue);
  if (own != null) return own;
  return isLooping(cue) || shownMs == null ? null : shownMs;
}

// The timeline's left edge moved by deltaMs: the block starts later and the
// in-point advances by what plays in that time. The out-point does not move, so
// the right edge stays where it was.
export function trimLeft(cue, offMs, deltaMs) {
  return { ...cue, pre_wait_ms: offMs + deltaMs,
           params: { ...(cue.params || {}),
                     media_in_ms: Math.max(0, Math.round(mediaIn(cue) + deltaMs * rateOf(cue))) } };
}
