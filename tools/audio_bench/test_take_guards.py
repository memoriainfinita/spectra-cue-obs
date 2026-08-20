import pytest

from take_guards import blocks_exactness, buffering_count, unity_gain_problems


def test_a_clean_log_counts_zero():
    log = "12:00:00.000: Loaded scenes:\n12:00:01.000: [spectra] bridge on 4470\n"
    assert buffering_count(log) == 0


def test_every_buffering_line_is_counted():
    # The precondition of a valid take: the global audio buffer of OBS is
    # monotonic, so a session that already buffered cannot say anything about
    # buffering afterwards, and with the cap reached it stops logging at all.
    log = ("12:00:00.000: Loaded scenes:\n"
           "12:00:03.000: adding 21 milliseconds of audio buffering, total 21 "
           "milliseconds (source: Mic)\n"
           "12:00:09.000: adding 43 milliseconds of audio buffering, total 64 "
           "milliseconds (source: spectra_audio)\n")
    assert buffering_count(log) == 2


def test_a_restart_line_is_not_a_buffering_line():
    # They travel together and mean different things: one says the buffer grew,
    # the other says a source was reset. Counting the second as the first would
    # throw away good takes.
    log = ("12:00:09.000: Source spectra_audio audio is lagging (over by 910.17 ms) "
           "at max audio buffering. Restarting source audio\n")
    assert buffering_count(log) == 0


def test_unity_gain_accepts_the_configuration_the_comparison_needs():
    params = {"volume": 1.0, "sends": [{"bus": "main", "level": 1.0}]}
    assert unity_gain_problems(params) == []


def test_a_volume_off_unity_is_reported():
    # Every sample would be scaled, and the sample-for-sample comparison would
    # report "not exact" for a reason that has nothing to do with position.
    params = {"volume": 0.8, "sends": [{"bus": "main", "level": 1.0}]}
    assert unity_gain_problems(params) == ["volume is 0.8, not 1.0"]


def test_a_send_level_off_unity_is_reported():
    params = {"volume": 1.0, "sends": [{"bus": "main", "level": 0.5}]}
    assert unity_gain_problems(params) == ["send to main is 0.5, not 1.0"]


def test_a_missing_field_is_a_problem_not_a_pass():
    # The failure this guard exists to prevent: an absent key reading as
    # compliant, so the take is spent before anyone finds out.
    assert unity_gain_problems({"sends": [{"bus": "main", "level": 1.0}]}) == \
        ["no volume in the cue params"]
    assert unity_gain_problems({"volume": 1.0}) == ["no sends in the cue params"]
    assert unity_gain_problems({}) == ["no volume in the cue params",
                                       "no sends in the cue params"]


def test_an_empty_send_list_is_a_problem():
    # A cue attached to no bus reaches no tap: the derivation would be silent
    # and silence reads as a mute take, not as a misconfiguration.
    assert unity_gain_problems({"volume": 1.0, "sends": []}) == \
        ["the cue sends to no bus"]


def test_unity_gain_blocks_nothing():
    assert blocks_exactness({"volume": 1.0, "sends": [{"bus": "main", "level": 1.0}]}) == []


def test_a_volume_below_unity_blocks_exactness():
    out = blocks_exactness({"volume": 0.5, "sends": [{"bus": "main", "level": 1.0}]})
    assert len(out) == 1
    assert "0.5" in out[0]


def test_a_send_trim_blocks_exactness():
    out = blocks_exactness({"volume": 1.0, "sends": [{"bus": "main", "level": 0.25}]})
    assert len(out) == 1
    assert "0.25" in out[0]


def test_an_automation_lane_on_volume_blocks_exactness():
    # A fade is a gain that moves. The take is valid; what it cannot carry is a
    # sample-for-sample comparison against the file.
    out = blocks_exactness({"volume": 1.0, "sends": [{"bus": "main", "level": 1.0}],
                            "automation": [{"target": "volume", "points": [[0, 0.0]]}]})
    assert len(out) == 1
    assert "volume" in out[0]


def test_an_automation_lane_on_another_target_does_not_block_it():
    out = blocks_exactness({"volume": 1.0, "sends": [{"bus": "main", "level": 1.0}],
                            "automation": [{"target": "rate", "points": [[0, 1.0]]}]})
    assert out == []


def test_the_legacy_envelope_key_blocks_it_too():
    # The parser still reads volume_envelope as a volume lane, so a cue written
    # that way moves the gain while looking like it has no automation at all.
    out = blocks_exactness({"volume": 1.0, "sends": [{"bus": "main", "level": 1.0}],
                            "volume_envelope": [[0, 0.0], [1000, 1.0]]})
    assert len(out) == 1
    assert "volume" in out[0]


def test_absent_keys_are_problems_rather_than_passes():
    # The configuration that looks compliant because nobody set it.
    assert blocks_exactness({}) != []
