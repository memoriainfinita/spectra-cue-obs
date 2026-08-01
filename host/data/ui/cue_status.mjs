// SPDX-License-Identifier: GPL-3.0
// What the status column shows for a row. State used to be spread over the row
// background, the number cell's text colour and badges beside the name, all of
// which compete with a user-chosen row colour; here it is one ordered list of
// markers and the row background is left to the user.

export function rowMarkers({ playhead, live, broken, armed } = {}) {
  const out = [];
  if (playhead) out.push("playhead");
  if (live) out.push(live.paused ? "paused" : "running");
  if (broken) out.push("broken");
  if (armed === false) out.push("disarmed");
  return out;
}
