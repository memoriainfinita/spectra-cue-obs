// SPDX-License-Identifier: GPL-3.0
// Fixture for the phase 5 live smoke. It writes to window on purpose: those
// globals are the smoke's instrument. A product plugin has no business doing
// this.
export function activate(ctx) {
  const S = {
    local: ctx.local,
    udp: [], tcp: [], fs: [], proc: [],
    errors: [], refs: {}, calls: {},
    // Counters rather than arrays for the rate test: 500 datagrams of payload
    // held in the page would be measuring the page's memory, not the batching.
    floodCount: 0, dropped: 0,
  };
  window.__s5 = S;

  const note = (list) => (p) => {
    list.push(p);
    if (p && typeof p.dropped === "number") S.dropped += p.dropped;
  };

  // --- udp
  window.__s5UdpSend = async (host, port, data, extra) =>
    ctx.capability("udp").send({ host, port, data, ...(extra || {}) });
  window.__s5UdpListen = async (port, key) => {
    const { ref } = await ctx.capability("udp").listen({ port }, note(S.udp));
    S.refs[key || "udp"] = ref;
    return ref;
  };
  // Separate handler: the flood must not grow an array the size of the flood.
  window.__s5UdpFlood = async (port) => {
    const { ref } = await ctx.capability("udp").listen({ port }, (p) => {
      if (p && typeof p.dropped === "number") S.dropped += p.dropped;
      else S.floodCount++;
    });
    S.refs.flood = ref;
    return ref;
  };
  window.__s5UdpTry = async (args) => {
    try { await ctx.capability("udp").listen(args, note(S.udp)); return "ok"; }
    catch (e) { return String(e.message || e); }
  };
  window.__s5UdpGroup = async (method, group) =>
    ctx.capability("udp")[method]({ ref: S.refs.udp, group });

  // --- tcp
  window.__s5TcpConnect = async (host, port, key) => {
    const { ref } = await ctx.capability("tcp").connect({ host, port }, note(S.tcp));
    S.refs[key || "tcp"] = ref;
    return ref;
  };
  window.__s5TcpWrite = async (data) =>
    ctx.capability("tcp").write({ ref: S.refs.tcp, data });

  // --- fs
  window.__s5FsWrite = async (path, data) => {
    try {
      S.calls.write = await ctx.capability("fs").write({ path, data }, note(S.fs));
      return "ok";
    } catch (e) { return String(e.message || e); }
  };
  window.__s5FsRead = async (path) => {
    try {
      await ctx.capability("fs").read({ path }, note(S.fs));
      return "ok";
    } catch (e) { return String(e.message || e); }
  };
  window.__s5FsList = async (path) => ctx.capability("fs").list({ path });

  // --- process
  window.__s5Spawn = async (program, args) => {
    const { ref } = await ctx.capability("process").spawn({ program, args }, note(S.proc));
    S.refs.proc = ref;
    return ref;
  };

  window.__s5Reset = (which) => { S[which] = []; };
}

export function deactivate() {
  window.__s5Deactivated = true;
}
