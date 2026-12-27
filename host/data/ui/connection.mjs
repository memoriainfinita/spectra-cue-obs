// SPDX-License-Identifier: GPL-3.0
// Why the event stream dropped.
//
// The bridge mints a new token on every construction, i.e. on every OBS start,
// and injects it into index.html. A tab left open across a restart keeps
// sending the old one: every request is answered 403, the event stream included,
// and an EventSource does not retry after that. The panel used to show "Reconnecting…" for that, which names
// the wrong cause -- nothing is coming back, ever, until the page is reloaded.
//
// One request tells the two apart: an answer at all means the bridge is up and
// listening, so a 403 is the token and anything else is the network.
export const STALE_TOKEN = "stale_token";
export const RECONNECTING = "reconnecting";

// `check` is a zero-arg function returning a fetch Response promise.
export async function classifyDisconnect(check) {
  try {
    const res = await check();
    return res && res.status === 403 ? STALE_TOKEN : RECONNECTING;
  } catch (_) {
    // Refused, DNS, cable out: the bridge is not answering at all.
    return RECONNECTING;
  }
}
