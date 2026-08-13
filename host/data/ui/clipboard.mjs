// SPDX-License-Identifier: GPL-3.0
// Copying text to the system clipboard, and saying whether it worked.
//
// The panel is served over plain HTTP on the LAN, where navigator.clipboard
// does not exist at all (it is a secure-context API and http://192.168.x.x is
// not one). The old textarea + execCommand route is deprecated but still the
// only one that works there, so it is the fallback, not the first choice.
//
// Everything comes in through env so this is testable without a browser.
export async function copyText(text, env = {}) {
  const { clipboard, doc } = env;
  if (clipboard && clipboard.writeText) {
    try {
      await clipboard.writeText(text);
      return true;
    } catch (_) { /* denied or blocked: try the fallback */ }
  }
  if (!doc || !doc.execCommand || !doc.body) return false;
  const ta = doc.createElement("textarea");
  ta.value = text;
  // Off-screen but focusable: display:none or hidden cannot be selected.
  ta.setAttribute("readonly", "");
  ta.style.position = "fixed";
  ta.style.top = "-1000px";
  doc.body.appendChild(ta);
  let ok = false;
  try {
    ta.select();
    ok = doc.execCommand("copy") === true;
  } catch (_) {
    ok = false;
  }
  doc.body.removeChild(ta);
  return ok;
}
