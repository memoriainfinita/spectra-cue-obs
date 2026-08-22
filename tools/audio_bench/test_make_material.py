import wave, os, shutil, subprocess, tempfile, array

import pytest
# Aliased: the module and one of its functions share a name, so a plain
# "import make_material" after the "from" import would be the function.
import make_material as mm
from make_material import make_material, make_plain, make_burst, expected_layout, tone_set


def read_samples(path):
    with wave.open(path) as w:
        a = array.array("h")
        a.frombytes(w.readframes(w.getnframes()))
    return a


def test_tones_are_whole_cycle_at_both_rates():
    for rate in (44100, 48000):
        for hz in tone_set(rate).values():
            assert rate % hz == 0, f"{hz} Hz no es ciclo entero a {rate}"


def test_layout_marks_are_inside_the_region():
    for rate in (44100, 48000):
        segs = expected_layout(rate)
        head = [s for s in segs if s[2] == tone_set(rate)["head"]]
        assert len(head) == 1
        start, end, _ = head[0]
        assert start == rate * 1000 // 1000
        assert end == start + rate * 100 // 1000


def test_written_wav_has_the_expected_zero_crossings_at_segment_borders():
    for rate in (44100, 48000):
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "m.wav")
            make_material(p, rate, "wav")
            # Closed explicitly: on Windows an open reader keeps a lock and the
            # TemporaryDirectory teardown fails with PermissionError, which
            # looks like a product failure and is not one.
            with wave.open(p) as w:
                assert w.getframerate() == rate
                assert w.getnframes() == rate * 5000 // 1000
                a = array.array("h")
                a.frombytes(w.readframes(w.getnframes()))
            for start, _, _ in expected_layout(rate):
                assert abs(a[start]) < 64, f"frontera en {start} no cruza por cero"


def test_plain_material_is_one_constant_tone():
    # A2 counts transients with a second-difference detector. A frequency change
    # at the seam breaks it even when the splice is perfect: measured in s109,
    # 23 transients on marked material against 0 on plain, same mechanism.
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "plain.wav")
        make_plain(p, 48000, 20000)
        a = read_samples(p)
        assert len(a) == 240000
        period = 48000 // 480
        for i in range(1000, 200000, 997):
            assert a[i] == a[i + period]        # exactly periodic, no marks


def test_burst_material_starts_in_true_silence():
    # B3 locates an attack. A continuous tone has none: the first sample over a
    # threshold depends on the threshold, not on the instant.
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "burst.wav")
        make_burst(p, 48000, silence_ms=500, tone_ms=1500, amplitude=20000)
        a = read_samples(p)
        assert set(a[:48000 * 500 // 1000]) == {0}
        assert max(a[48000 * 500 // 1000:]) > 19000


def test_the_quiet_plain_keeps_the_amplitude_that_was_measured_with():
    # 8000, measured on the file s109 recorded the second-device replica with.
    # That is -12.3 dBFS of full scale, which is what "-12 dBFS" meant there --
    # not 12 dB under the other material, which would be 5024 and would make
    # this generator produce a file that is not the one already measured.
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "quiet.wav")
        make_plain(p, 48000, 8000)
        assert max(read_samples(p)) == 8000


def test_member_tones_are_whole_cycles_at_48k():
    for hz in mm.MEMBER_TONES:
        assert 48000 % hz == 0
        # A region in whole 10 ms steps must be a whole number of cycles.
        assert 480 % (48000 // hz) == 0


def test_member_tones_are_not_harmonics_of_each_other():
    for a in mm.MEMBER_TONES:
        for b in mm.MEMBER_TONES:
            if a != b:
                assert max(a, b) % min(a, b) != 0


def test_make_member_writes_requested_amplitude_and_length(tmp_path):
    p = str(tmp_path / "m.wav")
    mm.make_member(p, 48000, 600, 5000, 2000)
    with wave.open(p) as w:
        assert w.getframerate() == 48000
        assert w.getnchannels() == 1
        a = array.array("h")
        a.frombytes(w.readframes(w.getnframes()))
    assert len(a) == 96000
    assert max(a) == 5000
    assert a[0] == 0          # starts at a zero crossing


def test_attacks_are_silent_everywhere_but_the_bursts(tmp_path):
    p = str(tmp_path / "a.wav")
    mm.make_attacks(p, 48000, 400, 20000, [300, 2300], 200, 5000)
    a = read_samples(p)
    assert len(a) == 48000 * 5 
    for start_ms in (300, 2300):
        s = 48000 * start_ms // 1000
        assert a[s - 1] == 0                      # true silence right before
        assert max(a[s:s + 48000 * 200 // 1000]) == 20000
        e = s + 48000 * 200 // 1000
        assert set(a[e:e + 4800]) == {0}          # and right after


def test_the_two_attack_materials_never_sound_at_the_same_time(tmp_path):
    # The pairing that reads them is by position, and it only works while each
    # attack lands on a floor the other member is not sounding over.
    audio = [(ms, ms + mm.ATTACK_TONE_MS) for ms in mm.AUDIO_ATTACKS_MS]
    video = [(ms, ms + mm.ATTACK_TONE_MS) for ms in mm.VIDEO_ATTACKS_MS]
    for a0, a1 in audio:
        for v0, v1 in video:
            assert a1 <= v0 or v1 <= a0, f"{a0}-{a1} solapa con {v0}-{v1}"


def test_attack_materials_share_one_frequency(tmp_path):
    # Deliberate: the sub-sample lag between phase 0 and the floor crossing is
    # then identical on both sides and cancels in the subtraction. Two tones
    # would leave a bias of about a sample, small but invented.
    a = str(tmp_path / "a.wav")
    v = str(tmp_path / "v.wav")
    mm.make_attacks(a, 48000, mm.ATTACK_HZ, 20000, mm.AUDIO_ATTACKS_MS,
                    mm.ATTACK_TONE_MS, mm.ATTACK_DURATION_MS)
    mm.make_attacks(v, 48000, mm.ATTACK_HZ, 20000, mm.VIDEO_ATTACKS_MS,
                    mm.ATTACK_TONE_MS, mm.ATTACK_DURATION_MS)
    sa = read_samples(a)[48000 * mm.AUDIO_ATTACKS_MS[0] // 1000:][:480]
    sv = read_samples(v)[48000 * mm.VIDEO_ATTACKS_MS[0] // 1000:][:480]
    assert list(sa) == list(sv)


@pytest.mark.skipif(shutil.which("ffmpeg") is None, reason="sin ffmpeg")
def test_the_clip_carries_the_wav_sample_for_sample(tmp_path):
    # The premise the whole AV offset rests on: what OBS decodes out of the clip
    # is the material, not a resampled or recoded cousin of it. Asserted by
    # decoding it back and comparing values -- "there is an audio track at
    # 48000" would pass on a file that had been through AAC.
    src = str(tmp_path / "v.wav")
    clip = str(tmp_path / "v.mkv")
    back = str(tmp_path / "back.wav")
    mm.make_attacks(src, 48000, mm.ATTACK_HZ, 20000, mm.VIDEO_ATTACKS_MS,
                    mm.ATTACK_TONE_MS, mm.ATTACK_DURATION_MS)
    mm.make_marked_clip(clip, src)
    subprocess.run(["ffmpeg", "-y", "-i", clip, "-map", "0:a", "-c:a",
                    "pcm_s16le", back], check=True, capture_output=True)
    with wave.open(back) as w:
        assert w.getframerate() == 48000
        assert w.getnchannels() == 1
    assert list(read_samples(back)) == list(read_samples(src))


@pytest.mark.skipif(shutil.which("ffmpeg") is None, reason="sin ffmpeg")
def test_the_clip_has_a_video_track(tmp_path):
    # A video cue with no picture would still play its audio, and the scenario
    # would measure something true about a case that is not the one asked about.
    src = str(tmp_path / "v.wav")
    clip = str(tmp_path / "v.mkv")
    mm.make_attacks(src, 48000, mm.ATTACK_HZ, 20000, [300], 200, 1000)
    mm.make_marked_clip(clip, src)
    out = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "v",
                          "-show_entries", "stream=codec_type", "-of", "csv=p=0",
                          clip], check=True, capture_output=True, text=True)
    assert "video" in out.stdout
