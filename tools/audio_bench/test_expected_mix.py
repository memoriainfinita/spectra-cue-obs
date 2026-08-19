import array
import wave

import expected_mix


def _write(path, samples, rate=48000):
    w = wave.open(path, "w")
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(rate)
    w.writeframes(array.array("h", samples).tobytes())
    w.close()


def test_sums_two_members_sample_for_sample(tmp_path):
    a = str(tmp_path / "a.wav")
    b = str(tmp_path / "b.wav")
    _write(a, [100] * 96000)
    _write(b, [30] * 96000)
    out = expected_mix.expected_mix([(a, 0, 1000), (b, 0, 1000)], 200)
    assert len(out) == 200
    assert set(out) == {130}


def test_quantizes_the_sum_and_not_the_parts(tmp_path):
    # Each member sits below half an LSB in float terms. Quantizing first gives
    # 0+0; summing first crosses the LSB. This is the G5 gap of the spec, made
    # executable.
    a = str(tmp_path / "a.wav")
    b = str(tmp_path / "b.wav")
    _write(a, [0] * 4800)
    _write(b, [0] * 4800)
    out = expected_mix.expected_mix(
        [(a, 0, 100), (b, 0, 100)], 10, float_offsets=[0.4 / 32768, 0.4 / 32768])
    assert list(out) == [0] * 10
    out = expected_mix.expected_mix(
        [(a, 0, 100), (b, 0, 100)], 10, float_offsets=[0.7 / 32768, 0.7 / 32768])
    assert list(out) == [1] * 10


def test_truncates_to_the_requested_length(tmp_path):
    a = str(tmp_path / "a.wav")
    _write(a, [50] * 96000)
    out = expected_mix.expected_mix([(a, 0, 500)], 33)
    assert len(out) == 33


def test_members_with_different_regions_stay_independent(tmp_path):
    # The tanda's whole point: members do not share a region, so the mix is the
    # sum of two sequences whose seams fall in different places.
    a = str(tmp_path / "a.wav")
    b = str(tmp_path / "b.wav")
    # A ramp that stays inside int16, so the sample value names its own index.
    _write(a, [i % 30000 for i in range(96000)])
    _write(b, [0] * 96000)
    out = expected_mix.expected_mix([(a, 0, 1000), (b, 0, 500)], 96000 + 10)
    # a's region is 1000 ms = 48000 samples, so sample 48000 restarts at a[0].
    assert out[47999] == 47999 % 30000
    assert out[48000] == 0


def test_compare_mix_is_exact_on_the_sum_of_two_members(tmp_path):
    a = str(tmp_path / "a.wav")
    b = str(tmp_path / "b.wav")
    _write(a, [100] * 96000)
    _write(b, [30] * 96000)
    members = [(a, 0, 1000), (b, 0, 1000)]
    der = str(tmp_path / "d.wav")
    _write(der, list(expected_mix.expected_mix(members, 5000)))
    r = expected_mix.compare_mix(der, members)
    assert r.exact
    assert r.differing == 0
    assert r.compared == 5000


def test_compare_mix_names_the_first_disagreement(tmp_path):
    a = str(tmp_path / "a.wav")
    _write(a, [100] * 96000)
    members = [(a, 0, 1000)]
    body = list(expected_mix.expected_mix(members, 5000))
    body[1234] += 7
    der = str(tmp_path / "d.wav")
    _write(der, body)
    r = expected_mix.compare_mix(der, members)
    assert not r.exact
    assert r.first_mismatch == 1234
    assert r.differing == 1
    assert r.worst == 7


def test_compare_mix_judges_only_the_shared_prefix(tmp_path):
    # The derivation keeps growing while OBS is open. Demanding equal lengths
    # would fail every real take.
    a = str(tmp_path / "a.wav")
    _write(a, [100] * 96000)
    members = [(a, 0, 1000)]
    der = str(tmp_path / "d.wav")
    _write(der, list(expected_mix.expected_mix(members, 9000)))
    r = expected_mix.compare_mix(der, members, length=3000)
    assert r.exact
    assert r.compared == 3000


def test_a_member_that_runs_out_of_material_is_named_not_blamed(tmp_path):
    # A member with no region stops at the end of its file, and everything after
    # that is silence. The sum would differ there for a reason that is about the
    # material and not about the mixer, so the take has to be named short rather
    # than reported as a mix defect.
    a = str(tmp_path / "a.wav")
    _write(a, [100] * 1000)
    members = [(a, 0, 0)]
    der = str(tmp_path / "d.wav")
    _write(der, list(expected_mix.expected_mix(members, 4000)))
    r = expected_mix.compare_mix(der, members)
    assert r.short_members == [0]
    assert not r.exact
    assert r.differing == 0     # the arithmetic agrees; the material did not last


def test_a_member_that_starts_late_contributes_nothing_before_it_starts(tmp_path):
    # In the product two cues are fired through the engine, and whether they
    # land on the same block is what the take measures. Assuming they do would
    # report the block difference as a mixer defect.
    a = str(tmp_path / "a.wav")
    b = str(tmp_path / "b.wav")
    _write(a, [100] * 96000)
    _write(b, [30] * 96000)
    members = [(a, 0, 1000), (b, 0, 1000)]
    out = expected_mix.expected_mix(members, 3000, start_offsets=[0, 1024])
    assert out[1023] == 100
    assert out[1024] == 130


def test_the_region_phase_travels_with_the_start(tmp_path):
    # A late member's seams are late by the same amount. Shifting only the entry
    # would put its seams where the punctual member's are, which is the easy
    # case the tanda exists to avoid.
    a = str(tmp_path / "a.wav")
    _write(a, [i % 30000 for i in range(96000)])
    members = [(a, 0, 1000)]
    out = expected_mix.expected_mix(members, 96000, start_offsets=[500])
    assert out[500] == 0
    assert out[500 + 47999] == 47999 % 30000
    assert out[500 + 48000] == 0        # its region restarts 500 samples late


def test_compare_mix_is_exact_given_the_measured_starts(tmp_path):
    a = str(tmp_path / "a.wav")
    b = str(tmp_path / "b.wav")
    _write(a, [100] * 96000)
    _write(b, [30] * 96000)
    members = [(a, 0, 1000), (b, 0, 1000)]
    starts = [0, 1024]
    der = str(tmp_path / "d.wav")
    _write(der, list(expected_mix.expected_mix(members, 5000, start_offsets=starts)))

    assert expected_mix.compare_mix(der, members, start_offsets=starts).exact
    # And without them the same take reads as broken, which is the failure this
    # parameter exists to keep separate from a real mixer defect.
    blind = expected_mix.compare_mix(der, members)
    assert not blind.exact
    assert blind.differing == 1024


def test_a_late_member_runs_out_of_material_that_much_later(tmp_path):
    a = str(tmp_path / "a.wav")
    _write(a, [100] * 1000)
    members = [(a, 0, 0)]
    assert expected_mix.covered_by(members[0], 1500) == 1000
    assert expected_mix.covered_by(members[0], 1500, start=400) == 1400
