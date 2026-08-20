# SPDX-License-Identifier: GPL-3.0
import array
import wave

from expected_loop import expected_concat
from make_material import LOOP_END_MS, LOOP_START_MS, make_material
from scenarios.loop import LoopScenario, period_ms

RATE = 48000


def test_the_period_of_a_concatenation_we_built_is_the_one_we_asked_for(tmp_path):
    # The instrument is judged against a take whose answer is known by
    # construction, never against its own output: locate_mix passed its tests
    # and answered backwards (s121).
    src = tmp_path / "m.wav"
    make_material(str(src), RATE, "wav")
    samples = expected_concat(str(src), LOOP_START_MS, LOOP_END_MS, 3)
    derived = tmp_path / "d.wav"
    with wave.open(str(derived), "w") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(array.array("h", samples).tobytes())
    got = period_ms(str(derived), str(src))
    # Two turns of 2000 ms, to the instrument's own resolution: mark_runs steps
    # 48 samples, and on this very concatenation the first period reads 2001.0.
    # Asserting exact equality would be asserting a precision the reader does
    # not have.
    assert len(got) == 2
    assert all(abs(p - 2000.0) <= 1.0 for p in got)


def test_the_scenario_declares_a_bound_for_every_criterion_it_reads():
    sc = LoopScenario(loops=5)
    for c in sc.criteria:
        assert c.name in sc.bounds


def test_the_duration_follows_the_number_of_turns():
    assert LoopScenario(loops=5).duration() < LoopScenario(loops=20).duration()


def test_a_period_that_falls_short_fails_as_hard_as_one_that_overruns():
    # The old path's 1963 ms was a defect and reads as a pass against any bound
    # that only caps the period from above.
    sc = LoopScenario(loops=5)
    bound = sc.bounds["C2 period drift ms"]
    from bounds import judge
    assert judge(abs(1963.0 - 2000.0), bound).status == "fail"
    assert judge(abs(2000.4 - 2000.0), bound).status == "pass"
