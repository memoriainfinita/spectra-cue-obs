// SPDX-License-Identifier: GPL-3.0
// Shared fader math for volume surfaces (bus panel and cue inspector).

export function toDb(v) { return v <= 0 ? "-inf" : (20 * Math.log10(v)).toFixed(1) + " dB"; }

// Fader mapping: cubic, matching the OBS mixer's default (position^3 = linear
// volume), so the fader POSITION coincides across surfaces, not just the value.
// The slider tops out at position 1 -> linear volume 1 (unity, 0 dB): no boost.
export function volToPos(v) { return Math.cbrt(Math.max(0, v)); }
export function posToVol(p) { return p * p * p; }
