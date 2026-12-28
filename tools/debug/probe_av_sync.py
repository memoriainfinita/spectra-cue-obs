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
(AudioClock::timestamp_for), and libobs buffers whenever a source's oldest unconsumed
sample is older than the window being mixed (obs-audio.c:673-675). Giving the
anchor a block of lead would stop that, and would move every bus 21.3 ms later
against everything OBS shows. Whether those 21.3 ms cancelled an offset already
there or added to one was the open question.

They add. Nine comparable takes in s128 gave a median of +15.0 ms with the audio
BEHIND the picture, over a range of -8.2 to +55.1. A block of lead would put the
median at +36 and the tail at +76, outside EBU R37 (+40/-60), to buy one block
off an event that shows up in about one launch in eight. The lead was discarded
on those numbers, and re-running this probe is how that decision gets revisited
-- not by re-deriving it.

What the same takes left open, and it is the more interesting half: the range is
63 ms wide. The median is comfortable; the fact that nobody can say which of
those 63 ms this take will get is not. One hypothesis is already dead -- half a
block of the foreign ring (10.7 ms) would have given a range of 0 to 21.3.

A session that buffered is NOT comparable, and the probe says so rather than
handing over the number: the global buffer is monotonic and delays the mix
against the picture by exactly the amount it holds, which is the same axis being
measured.

Everything it touches is put back: OBS is launched fresh and closed, the show is
a temporary file of its own, and nothing of the user's is opened or written.

Usage, from anywhere:
  python tools/debug/probe_av_sync.py             the video cue plays its own sound
  python tools/debug/probe_av_sync.py --control   an audio cue plays it instead
  python tools/debug/probe_av_sync.py --twice     two recordings in one launch
  python tools/debug/probe_av_sync.py --twofires  two fires in one recording
  python tools/debug/probe_av_sync.py --reference a plain OBS source goes first
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__))), "audio_bench"))

import json  # noqa: E402
import re  # noqa: E402

import make_material as mm  # noqa: E402
from av_picture import flash_frames, frame_luma, picture_offset  # noqa: E402
from obs_session import close, launch, unclean_exits  # noqa: E402
from scenarios.buffer import buffering_ms, our_buffering_ms  # noqa: E402
from spectra_bridge import ObsCap, Panel  # noqa: E402
from suite_show import (BUSES, audio_cue, group_cue, show_from_cues,  # noqa: E402
                        video_cue)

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


def _params(volume):
    return {"volume": volume, "sends": [{"bus": "main", "level": 1.0}],
            "loop": False, "play_count": 1, "media_in_ms": 0}


def write_show(path, control=False):
    """One video cue on one bus. The bus keeps the default routing, which is
    every mixer track and the manager's own monitoring: the recording is of the
    program mix, so a bus in monitor_only would record silence.

    The control swaps who plays the sound without moving the picture: the video
    cue goes to zero and an audio cue plays the same attacks off the wav the
    clip was built from, both children of a timeline group. Their audio is the
    same signal down two different paths -- a member libobs decodes and pushes
    into the foreign ring, against a voice this app reads and clocks itself --
    and s128 measured those two starting on the same output sample, 0 apart. So
    a spread that survives the swap is not in the foreign ring.
    """
    if control:
        cues = [group_cue(CUE, "av flash control",
                          [video_cue(CUE + "-pic", "picture", CLIP, _params(0.0)),
                           audio_cue(CUE + "-snd", "sound", WAV, _params(1.0))])]
    else:
        cues = [video_cue(CUE, "av flash", CLIP, _params(1.0))]
    show = show_from_cues(cues, buses=[dict(BUSES[0])], name="Spectra AV probe")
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


REF = "spectra-av-reference"


def play_reference(cap):
    """The same clip as a plain OBS source, in the program scene.

    The reference this probe was missing. Everything the number rides on except
    our audio path is shared with the cue that plays right after it in the same
    recording: the same file, the same session, the same encoders, the same two
    track starts, and even the same picture path, because a video cue's picture
    is an ffmpeg_source too. What differs is who carries the sound -- libobs
    straight into its mixer, against our capture callback, our ring, our clock
    and our timestamps. So the distance between the two halves is ours, and
    anything common to them cancels.
    """
    scene = cap.enumerate()["program_scene"]
    if REF in cap.source_names():
        cap.call("remove_source", name=REF)
    cap.call("create_source", scene=scene, name=REF, kind="ffmpeg_source",
             settings={"local_file": CLIP, "is_local_file": True, "looping": False,
                       "close_when_inactive": False, "restart_on_activate": False,
                       "clear_on_media_end": True})
    cap.call("restart_media", source=REF)


def take(show_path, recordings=1, fires=1, reference=False):
    """One launch, `recordings` recordings, the same cue fired inside each.

    More than one is the control that separates the product from the muxer.
    Everything a launch decides once -- the clock anchor, the buses, the source
    -- is the same for both recordings; everything a recording decides is not.
    So two recordings that agree put the per-launch spread inside the session,
    and two that disagree put it in what starts and stops around them.

    `fires` goes one level further in, and is the half that decides it: two
    fires inside ONE recording share the muxer, the encoders and the two track
    starts, and differ only in what firing the cue does. A difference there is
    the product; agreement there with a difference between recordings is the
    file, not the audio.
    """
    proc, log = launch("")          # no tap: nothing here reads a derivation
    outs = []
    try:
        panel = Panel()
        cap = ObsCap(panel)
        panel.cmd({"cmd": "open_show", "path": show_path, "force": True,
                   "from_autosave": False})
        time.sleep(SETTLE_S)
        panel.cmd({"cmd": "panic"})
        time.sleep(SETTLE_S)

        for n in range(recordings):
            before = cap.call("last_recording").get("path") or ""
            cap.call("set_recording", active=True)
            time.sleep(LEAD_S)
            if reference:
                play_reference(cap)
                print(f"grabacion {n + 1}: referencia de OBS", flush=True)
                time.sleep(mm.FLASH_DURATION_MS / 1000.0 + TAIL_S)
                cap.call("remove_source", name=REF)
                time.sleep(SETTLE_S)
            for f in range(fires):
                panel.cmd({"cmd": "play_cue", "cue_id": CUE})
                print(f"grabacion {n + 1}, disparo {f + 1}", flush=True)
                time.sleep(mm.FLASH_DURATION_MS / 1000.0 + TAIL_S)
                panel.cmd({"cmd": "panic"})
                if f + 1 < fires:
                    time.sleep(SETTLE_S)
            cap.call("set_recording", active=False)
            out = new_recording(cap, before)
            wait_for_file(out)
            outs.append(out)
            if n + 1 < recordings:
                time.sleep(SETTLE_S)
    finally:
        try:
            if REF in ObsCap(Panel()).source_names():
                ObsCap(Panel()).call("remove_source", name=REF)
        except Exception:
            pass       # OBS may already be gone; the source dies with it
        if not close(proc):
            print("AVISO: OBS sigue vivo", file=sys.stderr)
    # Read after the close and not before it: a bus reports what it handed over
    # while it is being destroyed, which is on the way out.
    return outs, open(log, errors="ignore").read()


DRAIN_RE = re.compile(
    r"foreign drain on '([^']*)': (\d+) frame\(s\) spliced in (\d+) gap\(s\), ([-\d.]+) ms; "
    r"held (\d+) frame\(s\) at most and (\d+) at the end, ([-\d.]+) ms and ([-\d.]+) ms")


def drain_lines(log_text):
    """What each video member's audio lost to the unevenness of its deliveries.

    The drain takes min(available, one block) and pads the rest with silence, so
    a block period that arrived short splices that silence into the stream and
    everything after it leaves later. The debt only goes up, so this is the
    candidate for why the offset lands somewhere different on every launch.
    """
    return [{"name": m.group(1), "frames": int(m.group(2)), "gaps": int(m.group(3)),
             "spliced_ms": float(m.group(4)), "held_max": int(m.group(5)),
             "held_last": int(m.group(6)), "held_max_ms": float(m.group(7)),
             "held_last_ms": float(m.group(8))}
            for m in DRAIN_RE.finditer(log_text)]


LEAD_RE = re.compile(
    r"bus lead on '([^']*)': ([-\d.]+) ms at least, ([-\d.]+) at most, "
    r"([-\d.]+) at the end, over (\d+) block")


def lead_lines(log_text):
    """How far ahead of the wall clock each bus stamped its blocks.

    The stamps are an anchor taken once plus a block number, so the grid never
    looks at the clock again: what this drifts to is the distance the audio
    carries against everything OBS times by the wall clock, its picture
    included.
    """
    return [{"name": m.group(1), "min": float(m.group(2)), "max": float(m.group(3)),
             "last": float(m.group(4)), "blocks": int(m.group(5))}
            for m in LEAD_RE.finditer(log_text)]


def report(path, log_text, fires=1, reference=False):
    total, ours = buffering_ms(log_text), our_buffering_ms(log_text)
    print(f"grabacion: {path}")
    print(f"bufer de la sesion: {total} ms en total, {ours} ms de los buses")
    drains = drain_lines(log_text)
    if not drains:
        print("deuda del miembro: NO REPORTADA (dll sin la instrumentacion)")
    for d in drains:
        print(f"deuda del miembro '{d['name']}': {d['frames']} muestras empalmadas en "
              f"{d['gaps']} hueco(s), {d['spliced_ms']:+.1f} ms; retenidas "
              f"{d['held_max']} como maximo y {d['held_last']} al final, "
              f"{d['held_max_ms']:+.1f} ms y {d['held_last_ms']:+.1f} ms")

    for l in lead_lines(log_text):
        print(f"ventaja del bus '{l['name']}': {l['min']:+.1f} ms minima, "
              f"{l['max']:+.1f} maxima, {l['last']:+.1f} al final, "
              f"{l['blocks']} bloques")

    groups = fires + (1 if reference else 0)
    got = picture_offset(path, expect=mm.FLASH_COUNT * groups)
    if got is None:
        luma = frame_luma(path)
        found = len(flash_frames(luma))
        lo, hi = (min(luma), max(luma)) if luma else (0, 0)
        print(f"NO MEDIDO: {found} destellos de {mm.FLASH_COUNT * groups}; "
              f"luma {lo}-{hi} en {len(luma)} fotogramas", file=sys.stderr)
        return 2

    print(f"fotogramas a {got.fps:g} fps, medio fotograma son "
          f"{got.half_frame_ms:.1f} ms")
    print(f"por evento (ms): " + ", ".join(f"{v:+.1f}" for v in got.per_event_ms))
    print(f"\n  DESFASE AUDIO CONTRA IMAGEN: {got.offset_ms:+.1f} ms "
          f"(+ = el audio llega tarde)")
    print(f"  dispersion entre eventos: {got.spread_ms:.1f} ms")
    if groups > 1:
        per = got.per_event_ms
        means = [sum(per[i * mm.FLASH_COUNT:(i + 1) * mm.FLASH_COUNT]) / mm.FLASH_COUNT
                 for i in range(groups)]
        if reference:
            ref, ours = means[0], means[1:]
            print(f"  referencia de OBS: {ref:+.1f} ms")
            print("  nuestras cues: " + ", ".join(f"{m:+.1f}" for m in ours))
            print("")
            print("  LO NUESTRO CONTRA LA REFERENCIA: "
                  + ", ".join(f"{m - ref:+.1f}" for m in ours) + " ms")
        else:
            print("  por disparo, dentro de esta misma grabacion: "
                  + ", ".join(f"{m:+.1f}" for m in means))
            print(f"  entre disparos: {max(means) - min(means):.1f} ms")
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
    control = "--control" in sys.argv
    recordings = 2 if "--twice" in sys.argv else 1
    fires = 2 if "--twofires" in sys.argv else 1
    reference = "--reference" in sys.argv
    import tempfile
    d = tempfile.mkdtemp(prefix="av-sync-")
    show = write_show(os.path.join(d, "probe.spectra"), control=control)
    print("modo: " + ("control (el sonido lo pone una cue de audio)"
                      if control else "cue de video")
          + (", dos grabaciones en un arranque" if recordings > 1 else "")
          + (", dos disparos en una grabacion" if fires > 1 else "")
          + (", con la referencia de OBS delante" if reference else ""))
    paths, log_text = take(show, recordings=recordings, fires=fires,
                           reference=reference)
    codes = [report(p, log_text, fires=fires, reference=reference) for p in paths]
    code = max(codes) if codes else 2
    return code or (1 if unclean_exits else 0)


if __name__ == "__main__":
    sys.exit(main())
