# SPDX-License-Identifier: GPL-3.0
# Live smoke of the mixed-type params rule, inside OBS.
#
# What the offline probe cannot reach: shared_param_keys() runs on the real
# CueTypeRegistry, over the descriptors audio_cue.cpp and video_cue.cpp
# register. The dev_server fake carries its own, so a rule that agreed with the
# fake and disagreed with the product would pass there and fail here.
#
# It reads the descriptors off /api/descriptors first and prints the shared
# list, so the "eight keys" of the TODO is measured and not quoted.
import json
import os
import sys
import time

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(REPO, "tools/debug"))
sys.path.insert(0, os.path.join(REPO, "tools/audio_bench"))

import obs_session
from spectra_bridge import CMD, Panel

SHOW = REPO + "/examples/shows/01-tour.spectra"

# Descriptors are their own endpoint, not part of the snapshot.
DESCS = """(async () => {
  const r = await fetch('/api/descriptors', {headers:{'x-spectra-token':window.SPECTRA_TOKEN}});
  return await r.json();
})()"""

# Cues hang off show.lists[].cues, and a group carries its own children.
CUES = """(async () => {
  const r = await fetch('/api/snapshot', {headers:{'x-spectra-token':window.SPECTRA_TOKEN}});
  const s = await r.json();
  const out = [];
  const walk = (cs) => (cs || []).forEach((c) => {
    out.push({id: c.id, type: c.type, params: c.params || {}}); walk(c.children); });
  (s.show.lists || []).forEach((l) => walk(l.cues));
  return out;
})()"""

fails = []


def check(label, got, want):
    ok = got == want
    print(f"{'OK  ' if ok else 'FAIL'} {label}: {got!r} (want {want!r})")
    if not ok:
        fails.append(label)


def raw(p, payload):
    """A command whose refusal is the measurement, so it must not raise."""
    r = p.ev(CMD % json.dumps(json.dumps(payload)))
    return json.loads(r["body"]) if r.get("body") else {}


def shared_keys(descriptors, types):
    ds = [descriptors.get(t) for t in types]
    if any(d is None for d in ds):
        return []
    def props(d):
        return d.get("properties", [])
    return [p["key"] for p in props(ds[0])
            if all(any(q["key"] == p["key"] and q.get("kind") == p.get("kind")
                       and q.get("extra") == p.get("extra") for q in props(d)) for d in ds)]


def aside_autosave():
    a = SHOW + ".autosave"
    if os.path.exists(a):
        kept = f"{a}.aside-{time.strftime('%Y%m%d-%H%M%S')}"
        os.rename(a, kept)
        print(f"autosave moved aside: {kept}")


def main():
    aside_autosave()
    proc, log = obs_session.launch("")
    print(f"OBS up, log {os.path.basename(log)}")
    made = []
    try:
        p = Panel()
        p.cmd({"cmd": "open_show", "path": SHOW, "force": True, "from_autosave": False})
        time.sleep(2)

        descs = p.ev(DESCS)
        av = shared_keys(descs, ["audio", "video"])
        print(f"descriptors audio+video share: {av}")
        # The TODO counted eight, `file` among them. The rule leaves it out on
        # purpose: both types declare it, with different filters in `extra`, and
        # one picker feeding both would offer video files to an audio cue.
        check("0 audio and video share seven params keys", sorted(av),
              sorted(["sends", "volume", "loop", "play_count", "loop_count",
                      "rate", "media_in_ms"]))
        fx = {t: next((q["extra"] for q in descs[t]["properties"] if q["key"] == "file"), None)
              for t in ("audio", "video")}
        check("0 and `file` is out because its filters differ, not because it is missing",
              (fx["audio"] is not None, fx["video"] is not None, fx["audio"] == fx["video"]),
              (True, True, False))
        print(f"file extra: audio={json.dumps(fx['audio'])} video={json.dumps(fx['video'])}")
        vi = shared_keys(descs, ["video", "image"])
        print(f"descriptors video+image share: {vi}")

        a = p.cmd({"cmd": "add_cue", "type": "audio"})["data"]["cue_id"]
        v = p.cmd({"cmd": "add_cue", "type": "video"})["data"]["cue_id"]
        a2 = p.cmd({"cmd": "add_cue", "type": "audio"})["data"]["cue_id"]
        made = [a, v, a2]
        print(f"cues {a} (audio), {v} (video), {a2} (audio)")

        # 1. A key both types declare the same way goes through and lands.
        r = raw(p, {"cmd": "edit_cues", "cue_ids": [a, v], "params_patch": {"volume": 0.25}})
        check("1 a shared key is accepted across types", r.get("ok"), True)
        cues = {c["id"]: c for c in p.ev(CUES)}
        check("1 and both cues took it",
              [cues[a]["params"].get("volume"), cues[v]["params"].get("volume")], [0.25, 0.25])

        # 2. A key only video declares is refused, and the audio cue is untouched.
        r = raw(p, {"cmd": "edit_cues", "cue_ids": [a, v], "params_patch": {"x": 100}})
        check("2 a video-only key is refused", (r.get("ok"), r.get("error")),
              (False, "params key not shared by the selected cue types"))
        after = {c["id"]: c for c in p.ev(CUES)}
        check("2 and the refusal left the video cue as it was",
              after[v]["params"].get("x"), cues[v]["params"].get("x"))

        # 3. Whole params stays refused in a mixed set: it replaces the section.
        r = raw(p, {"cmd": "edit_cues", "cue_ids": [a, v],
                    "patch": {"params": {"volume": 0.5}}})
        check("3 whole params is still refused across types", (r.get("ok"), r.get("error")),
              (False, "params patch across mixed cue types"))

        # 4. params_unset follows the same rule as params_patch.
        r = raw(p, {"cmd": "edit_cues", "cue_ids": [a, v], "params_unset": ["x"]})
        check("4 unsetting a non-shared key is refused", (r.get("ok"), r.get("error")),
              (False, "params key not shared by the selected cue types"))
        r = raw(p, {"cmd": "edit_cues", "cue_ids": [a, v], "params_unset": ["volume"]})
        check("4 unsetting a shared key is accepted", r.get("ok"), True)

        # 5. A homogeneous set still edits its own keys, shared or not.
        r = raw(p, {"cmd": "edit_cues", "cue_ids": [a, a2], "params_patch": {"rate": 1.5}})
        check("5 a homogeneous set is unaffected", r.get("ok"), True)
        r = raw(p, {"cmd": "edit_cues", "cue_ids": [v], "params_patch": {"x": 100}})
        check("5 and one video cue still takes a video-only key", r.get("ok"), True)
    finally:
        try:
            for c in made:
                raw(p, {"cmd": "remove_cue", "cue_id": c})
            print(f"removed {len(made)} cues")
        except Exception as e:
            print(f"cleanup skipped: {e}", file=sys.stderr)
        gone = obs_session.close(proc)
        print(f"OBS closed: {gone}")
        if not gone or obs_session.unclean_exits:
            fails.append("OBS closes cleanly")

    print("\n" + ("FAIL: " + ", ".join(fails) if fails else "PASS"))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
