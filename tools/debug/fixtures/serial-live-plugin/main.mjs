// SPDX-License-Identifier: GPL-3.0
// Fixture for the serial live smoke. It writes to window on purpose: those
// globals are the smoke's instrument. A product plugin has no business doing
// this.
//
// Errors are captured as strings rather than thrown on: the smoke asserts the
// exact word the host chose (busy, not_found, timeout, bad_args), and a check
// that only knew something threw would pass on the wrong one.
export function activate(ctx) {
  const S = { events: [], errors: [], refs: {}, lastError: "" };
  window.__sl = S;

  const cap = () => ctx.capability("serial");

  window.__slList = async () => {
    try { return await cap().list(); }
    catch (e) { S.lastError = String(e.message || e); return { error: S.lastError }; }
  };

  window.__slOpen = async (args, key) => {
    try {
      const { ref } = await cap().open(args, (p) => S.events.push(p));
      S.refs[key || "port"] = ref;
      return ref;
    } catch (e) {
      S.lastError = String(e.message || e);
      S.errors.push(S.lastError);
      return "ERR:" + S.lastError;
    }
  };

  // Timed here rather than in the smoke's HTTP client: this is the number that
  // says how long the caller was held, and the caller is the panel.
  window.__slWrite = async (bytes, key) => {
    const t0 = performance.now();
    try {
      await cap().write({ ref: S.refs[key || "port"], data: bytes });
      return { ok: true, ms: Math.round(performance.now() - t0) };
    } catch (e) {
      S.lastError = String(e.message || e);
      S.errors.push(S.lastError);
      return { ok: false, error: S.lastError, ms: Math.round(performance.now() - t0) };
    }
  };

  window.__slClose = async (key) => {
    try { await cap().close({ ref: S.refs[key || "port"] }); return "closed"; }
    catch (e) { S.lastError = String(e.message || e); return "ERR:" + S.lastError; }
  };

  // Bytes only, so the smoke can assert the payload without decoding rules.
  window.__slTake = () => { const e = S.events.slice(); S.events.length = 0; return e; };
  window.__slReset = () => { S.events.length = 0; S.errors.length = 0; };
}

export function deactivate() {
  window.__slDeactivated = true;
}
