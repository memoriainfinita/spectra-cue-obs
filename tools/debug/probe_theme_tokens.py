# SPDX-License-Identifier: GPL-3.0
# Live probe against the CEF inside OBS: the panel reads its colours out of
# :root instead of carrying copies. Nothing offline can check this -- the Node
# suite has no DOM, so getComputedStyle, the module graph with theme.mjs in it,
# and the cache inside cue_color.mjs are only exercised by a real page.
#
# Run with OBS up on --remote-debugging-port=9222 and the panel open.
import json
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from spectra_bridge import Panel

# The tokens the painters read, with the value :root declares. Written out
# rather than parsed from the stylesheet on purpose: a probe that reads the
# same file the code reads would agree with itself no matter what shipped.
EXPECT = {
    "--row": "#23272f",
    "--bg": "#16181d",
    "--on-color": "#ffffff",
    "--on-accent": "#101010",
    "--border-strong": "#3a4353",
    "--wave": "#7fb0ff",
    "--wave-split": "#2a323e",
    "--wave-center": "#4a5361",
    "--wf-playhead": "#ffd479",
    "--env-fade": "#ff9f7f",
    "--env-vol": "#7fe0a0",
    "--env-pan": "#7fd0e0",
}


def main():
    p = Panel()
    # CEF serves the panel without cache headers, so a plain reload can keep
    # running the JS that was deployed last week (build-notes).
    p.ws.send(json.dumps({"id": 9001, "method": "Page.enable"}))
    p.ws.send(json.dumps({"id": 9002, "method": "Runtime.enable"}))
    p.ws.send(json.dumps({"id": 9003, "method": "Page.reload",
                          "params": {"ignoreCache": True}}))
    time.sleep(3.0)

    ready = False
    for _ in range(50):
        try:
            if p.ev("document.readyState === 'complete' && !!document.querySelector('.transport')"):
                ready = True
                break
        except RuntimeError:
            pass
        time.sleep(0.3)
    assert ready, "panel never finished loading"

    # 1. Every token resolves, and to the digits the stylesheet declares. An
    # undefined custom property answers "" through getComputedStyle, which is
    # exactly what a painter would silently paint with.
    got = p.ev("(() => { const s = getComputedStyle(document.documentElement);"
               "return %s.reduce((o,n) => (o[n] = s.getPropertyValue(n).trim(), o), {}); })()"
               % json.dumps(list(EXPECT)))
    bad = {k: (v, got.get(k)) for k, v in EXPECT.items() if got.get(k) != v}
    assert not bad, f"tokens wrong or empty: {bad}"

    # 2. theme.mjs is reachable as a module from the served root and hands the
    # same values back. This is the import the two canvas painters make.
    themed = p.ev("(async () => { const { theme } = await import('/theme.mjs');"
                  "const T = theme(); return { wave: T('--wave'), split: T('--wave-split') }; })()")
    assert themed == {"wave": EXPECT["--wave"], "split": EXPECT["--wave-split"]}, \
        f"theme.mjs disagrees with :root: {themed}"

    # 3. cue_color.mjs no longer holds its own copy of --row: the arithmetic has
    # to land on the same mix the Node suite pins. White at 70% over #23272f.
    mixed = p.ev("(async () => { const m = await import('/cue_color.mjs');"
                 "const r = m.rowColors(0xffffff); return [r.bg, r.fg, r.dim]; })()")
    assert mixed[0] == "#bdbec1", f"row mix moved: {mixed}"
    assert mixed[1] == EXPECT["--on-accent"], f"text on a light row is not the dark token: {mixed}"
    assert mixed[2].startswith("#") and len(mixed[2]) == 7, f"dim is not a six-digit hex: {mixed}"

    # 4. Nothing threw while the page came up. A missing module or a bad
    # specifier shows here and nowhere else.
    errs = []
    p.ws.settimeout(1.5)
    try:
        while True:
            m = json.loads(p.ws.recv())
            if m.get("method") in ("Runtime.exceptionThrown",):
                errs.append(str(m.get("params"))[:200])
            if m.get("method") == "Runtime.consoleAPICalled" \
                    and m.get("params", {}).get("type") == "error":
                errs.append(str(m.get("params", {}).get("args"))[:200])
    except Exception:
        pass
    assert not errs, "page reported errors:\n" + "\n".join(errs)

    print("theme tokens OK:", len(EXPECT), "tokens,",
          "row mix", mixed[0], "text", mixed[1], "dim", mixed[2])


if __name__ == "__main__":
    main()
