# SPDX-License-Identifier: GPL-3.0
import array
import wave

from make_material import make_member
from scenarios.mix import MixScenario, start_offsets

RATE = 48000
HZ = [400, 600, 1000]
OFFSETS = [0, 2048, 3072]


def test_offsets_of_a_take_we_built_come_back_as_we_built_them(tmp_path):
    # Built with known displacements, which is the only way this reads as a
    # measurement: in s120 locate_mix answered [0, -3072, -3072] with mismatch
    # 0 on a take built as [0, 2048, 3072], because a pure tone fits any shift
    # of whole periods exactly.
    members = []
    for i, hz in enumerate(HZ):
        p = tmp_path / f"m{i}.wav"
        make_member(str(p), RATE, hz, 0.3 * 32767, 4000)
        members.append(str(p))

    # A lead of silence in front, like every real stretch has: the tap is
    # created with the bus and the cues fire later, and locate_mix finds a
    # member by where the residual departs from silence.
    lead = 61_000
    total = lead + 4000 * RATE // 1000 + max(OFFSETS)
    mixed = [0] * total
    for path, off in zip(members, OFFSETS):
        with wave.open(path) as w:
            a = array.array("h")
            a.frombytes(w.readframes(w.getnframes()))
        for i, v in enumerate(a):
            mixed[lead + off + i] += v

    derived = tmp_path / "d.wav"
    with wave.open(str(derived), "w") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(array.array("h", mixed).tobytes())

    assert start_offsets(str(derived), members) == OFFSETS


def test_every_child_starting_in_the_same_pass_lands_on_the_same_block():
    # What s121 fixed: a voice became audible at the end of its own preparation,
    # and the children were launched in series. The product answered [0, 0, 0]
    # once the voices were published as a batch.
    sc = MixScenario(members=3)
    assert sc.bounds["start alignment samples"].limit == 0


def test_the_scenario_reads_from_one_bus():
    assert {c.bus for c in MixScenario(members=3).criteria} == {"main"}


def test_a_silent_stretch_places_nothing_rather_than_reading_as_aligned(tmp_path):
    # Zeros are what a perfectly aligned take looks like, so a silent one must
    # not answer with them.
    src = tmp_path / "m.wav"
    make_member(str(src), RATE, 400, 0.3 * 32767, 100)
    quiet = tmp_path / "d.wav"
    with wave.open(str(quiet), "w") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(array.array("h", [0] * RATE).tobytes())
    assert start_offsets(str(quiet), [str(src)]) is None
