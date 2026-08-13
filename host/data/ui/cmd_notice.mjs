// SPDX-License-Identifier: GPL-3.0
// Turning a rejected command into something the panel says out loud.
//
// The six Settings editors posted their commands and dropped the answer, so a
// rejected add/edit/remove looked exactly like a slow one: nothing happened and
// nobody said why. The transport (api.js) stays free of the store; the noticer
// is injected once from app.js, which is also what keeps this module testable
// in Node.

let noticer = null;

// fn(message, severity). Injected once at startup; unset in tests.
export function setNoticer(fn) { noticer = fn; }

// The message for a failed command, or null when there is nothing to say.
// A cancelled command is an answer, not a failure: the file dialogs return it
// when the dialog is dismissed.
export function failureMessage(res, action, strings = {}) {
  if (res && res.ok) return null;
  const reason = (res && res.error) || strings.cmd_failed_unknown || "unknown error";
  if (reason === "cancelled") return null;
  const template = strings.cmd_failed || "{action} failed: {reason}";
  return template.replace("{action}", action).replace("{reason}", reason);
}

// Post and speak up if it failed. Returns the response, so a caller that wants
// to do more with it still can. Severity is "error" on purpose: a failed edit
// that clears itself after three seconds is the defect this replaces.
export async function postNoticed(post, cmd, args, action, strings) {
  const res = await post(cmd, args);
  const msg = failureMessage(res, action, strings);
  if (msg && noticer) noticer(msg, "error");
  return res;
}
