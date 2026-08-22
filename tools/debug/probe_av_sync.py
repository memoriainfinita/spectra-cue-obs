# SPDX-License-Identifier: GPL-3.0
"""How far the product's audio lands from its own picture.

The one quantity the audio suite cannot reach. Its criteria are read off the bus
derivation, where a video cue's audio and an audio cue's both leave through the
same sink with the same timestamp -- so anything that moves our buses in time
moves both, and the difference between them stays where it was (measured in
s128: 0 samples). The picture is not in the derivation at all.

What decides it is one file. make_material.make_flash_clip writes a clip that is
black but for a full-frame flash at each instant where its audio track has an
attack, aligned in the file by construction. Played as a video cue, the picture
goes out through an OBS channel and the audio through our bus, our clock and our
timestamp, and the two meet again in a recording of the program. Whatever
distance is between them there, the product put it there.

What it was built for, and what it answered. Our buses hand libobs audio with no
lead at all: block N is stamped for the wall time it is rendered at
(audio_clock.cpp:35-38), and libobs buffers whenever a source's oldest unconsumed
sample is older than the window being mixed (obs-audio.c:673-675). Giving the
anchor a block of lead would stop that, and would move every bus 21,3 ms later
against everything OBS shows. Whether those 21,3 ms cancelled an offset already
there or added to one was the open question.

They add. Nine comparable takes in s128 gave a median of +15,0 ms with the audio
BEHIND the picture, over a range of -8,2 to +55,1. A block of lead would put the
median at +36 and the tail at +76, outside EBU R37 (+40/-60), to buy one block
off an event that shows up in about one launch in eight. The lead was discarded
on those numbers, and re-running this probe is how that decision gets revisited
-- not by re-deriving it.

What the same takes left open, and it is the more interesting half: the range is
63 ms wide. The median is comfortable; the fact that nobody can say which of
those 63 ms this take will get is not. One hypothesis is already dead -- half a
block of the foreign ring (10,7 ms) would have given a range of 0 to 21,3.

A session that buffered is NOT comparable, and the probe says so rather than
handing over the number: the global buffer is monotonic and delays the mix
against the picture by exactly the amount it holds, which is the same axis being
measured.

Everything it touches is put back: OBS is launched fresh and closed, the show is
a temporary file of its own, and nothing of the user's is opened or written.

Usage, from anywhere:
  python tools/debug/probe_av_sync.py
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__))), "audio_bench"))

import json  # noqa: E402

import make_material as mm  # noqa: E402
from av_picture import flash_frames, frame_luma, picture_offset  # noqa: E402
from obs_session import close, launch  # noqa: E402
from scenarios.buffer import buffering_ms, our_buffering_ms  # noqa: E402
from spectra_bridge import ObsCap, Panel  # noqa: E402
from suite_show import BUSES, show_from_cues, video_cue  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CLIP = os.path.join(ROOT, "poc", "tools", "flash.mkv")
WAV = os.path.join(ROOT, "poc", "tools", "flash.wav")
CUE = "probe-av-flash"
LEAD_S = 3.0        # recording rolls before the cue, so nothing is clipped off
TAIL_S = 3.0
SETTLE_S = 2.0


def ensure_material():
    """Writes the clip if it is not there. The generator is tracked, its output
    is not, so a fresh clone has to be able to make it."""
    if os.path.exists(CLIP) and os.path.exists(WAV):
        return
    at = mm.flash_times_ms()
    mm.make_attacks(WAV, 48000, mm.ATTACK_HZ, 20000, at, mm.FLASH_TONE_MS,
                    mm.FLASH_DURATION_MS)
    mm.make_flash_clip(CLIP, WAV, at)
    print(f"material escrito: {CLIP}")


def write_show(path):
    """One video cue on one bus. The bus keeps the default routing, which is
    every mixer track and the manager's own monitoring: the recording is of the
    program mix, so a bus in monitor_only would record silence."""
    params = {"volume": 1.0, "sends": [{"bus": "main", "level": 1.0}],
              "loop": False, "play_count": 1, "media_in_ms": 0}
    show = show_from_cues([video_cue(CUE, "av flash", CLIP, params)],
                          buses=[dict(BUSES[0])], name="Spectra AV probe")
    with open(path, "w", encoding="utf-8") as f:
        json.dump(show, f, indent=2)
    return path


def wait_for_file(path, timeout=30.0):
    last, stable, t0 = -1, 0, time.time()
    while time.time() - t0 < timeout:
        try:
            size = os.path.getsize(path)
        except OSError:
            size = -1
        stable = stable + 1 if size == last and size > 0 else 0
        if stable >= 3:
            return True
        last = size
        time.sleep(0.4)
    print("la grabacion no se ha estabilizado; la lectura puede no valer",
          file=sys.stderr)
    return False


def new_recording(cap, before, timeout=20.0):
    """The path OBS names AFTER it has closed the file.

    The stop answers before the muxer has finished, and reading straight away
    gives a truncated take that decodes with errors (learnt in s127 on the
    clicks probe). It must also differ from the previous one.
    """
    deadline = time.time() + timeout
    while time.time() < deadline:
        path = cap.call("last_recording").get("path") or ""
        if path and path != before:
            return path
        time.sleep(0.5)
    raise RuntimeError("OBS nunca ha nombrado una grabacion nueva")


def take(show_path):
    proc, log = launch("")          # no tap: nothing here reads a derivation
    try:
        panel = Panel()
        cap = ObsCap(panel)
        panel.cmd({"cmd": "open_show", "path": show_path, "force": True,
                   "from_autosave": False})
        time.sleep(SETTLE_S)
        panel.cmd({"cmd": "panic"})
        time.sleep(SETTLE_S)

        before = cap.call("last_recording").get("path") or ""
        cap.call("set_recording", active=True)
        time.sleep(LEAD_S)
        panel.cmd({"cmd": "play_cue", "cue_id": CUE})
        print(f"cue disparada {LEAD_S:.1f} s dentro de la grabacion", flush=True)
        time.sleep(mm.FLASH_DURATION_MS / 1000.0 + TAIL_S)
        panel.cmd({"cmd": "panic"})
        cap.call("set_recording", active=False)
        out = new_recording(cap, before)
        wait_for_file(out)
        return out, open(log, errors="ignore").read()
    finally:
        if not close(proc):
            print("AVISO: OBS sigue vivo", file=sys.stderr)


def report(path, log_text):
    total, ours = buffering_ms(log_text), our_buffering_ms(log_text)
    print(f"grabacion: {path}")
    print(f"bufer de la sesion: {total} ms en total, {ours} ms de los buses")

    got = picture_offset(path, expect=mm.FLASH_COUNT)
    if got is None:
        luma = frame_luma(path)
        found = len(flash_frames(luma))
        lo, hi = (min(luma), max(luma)) if luma else (0, 0)
        print(f"NO MEDIDO: {found} destellos de {mm.FLASH_COUNT}; "
              f"luma {lo}-{hi} en {len(luma)} fotogramas", file=sys.stderr)
        return 2

    print(f"fotogramas a {got.fps:g} fps, medio fotograma son "
          f"{got.half_frame_ms:.1f} ms")
    print(f"por evento (ms): " + ", ".join(f"{v:+.1f}" for v in got.per_event_ms))
    print(f"\n  DESFASE AUDIO CONTRA IMAGEN: {got.offset_ms:+.1f} ms "
          f"(+ = el audio llega tarde)")
    print(f"  dispersion entre eventos: {got.spread_ms:.1f} ms")
    if got.spread_ms > 2 * got.half_frame_ms * 2:
        print("\n  AVISO: la dispersion pasa de un fotograma. Algo se ha leido "
              "mal y la media no es de fiar.", file=sys.stderr)
    if total:
        print("\n  AVISO: esta sesion ha buffereado. El bufer global retrasa la "
              "mezcla contra la imagen en justo la cantidad que retiene, que es "
              "el mismo eje que se esta midiendo: la toma NO es comparable.",
              file=sys.stderr)
        return 2
    return 0


def main():
    ensure_material()
    import tempfile
    d = tempfile.mkdtemp(prefix="av-sync-")
    show = write_show(os.path.join(d, "probe.spectra"))
    path, log_text = take(show)
    return report(path, log_text)


if __name__ == "__main__":
    sys.exit(main())
