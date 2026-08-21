# SPDX-License-Identifier: GPL-3.0
import json
import os

from make_material import LOOP_END_MS, LOOP_START_MS
from scenarios.buffer import BufferScenario
from scenarios.envelopes import EnvelopeScenario
from scenarios.load import REGIONS_MS, LoadScenario
from scenarios.loop import LoopScenario
from scenarios.mix import MEMBER_REGIONS_MS, MixScenario
from scenarios.routing import FX_BUS, SENDS, RoutingScenario
from scenarios.streaming import REGION_MS, TURNS, StreamingScenario
from scenarios.video_sync import VideoSyncScenario
from suite_show import (BUSES, LIST_ID, audio_cue, build_show, group_cue,
                        verify_show, video_cue, write_show)


class Stub:
    """Un escenario de mentira: lo que el generador necesita y nada mas."""

    def __init__(self, cues):
        self._cues = cues
        self.buses = ["main"]

    def cues(self):
        return self._cues


def test_the_show_carries_the_three_buses_in_the_shapes_the_host_reads():
    # routing is an opaque blob (show_io.cpp:86) read key by key by
    # BusManager::apply_routing (bus_manager.cpp:50-58): a mistyped key falls
    # back to the manager's default instead of failing.
    show = build_show([])
    by_id = {b["id"]: b for b in show["buses"]}
    assert list(by_id) == ["main", "fx", "monitor"]
    assert by_id["main"]["name"] == "Main"
    assert by_id["fx"]["name"] == "FX"
    assert by_id["monitor"]["routing"] == {"monitoring": "monitor_only",
                                           "tracks": 2}
    assert by_id["main"]["routing"] == {}
    assert by_id["fx"]["routing"] == {}


def test_the_main_bus_id_is_the_one_the_host_defaults_sends_to():
    # kMainBusId is "main" (show.h:15) and audio_params_from_cue sends every
    # bus-less send there (audio_params.cpp:29-36).
    assert BUSES[0]["id"] == "main"


def test_the_buses_are_left_at_unity():
    # The tap sits upstream of the bus source's volume, so the bus fader cannot
    # move any measured number; saying so is cheaper than measuring it.
    for b in BUSES:
        assert b["volume"] == 1.0
        assert b["balance"] == 0.0
        assert b["mute"] is False


def test_the_cues_come_from_the_scenarios_in_order():
    a = audio_cue("a", "first", "x.wav", {"volume": 1.0})
    b = audio_cue("b", "second", "y.wav", {"volume": 0.5})
    show = build_show([Stub([a]), Stub([b])])
    assert [c["id"] for c in show["lists"][0]["cues"]] == ["a", "b"]


def test_every_cue_is_numbered_so_none_of_them_lands_on_zero():
    # Without a "number", cue_from_json parses "0" for every cue
    # (show_io.cpp:324) and the whole show shares one number.
    child = audio_cue("kid", "kid", "x.wav", {})
    show = build_show([Stub([audio_cue("a", "a", "x.wav", {}),
                             group_cue("g", "g", [child])])])
    top = show["lists"][0]["cues"]
    assert [c["number"] for c in top] == ["1", "2"]
    assert top[1]["children"][0]["number"] == "2.1"


def test_the_active_list_is_the_one_the_show_carries():
    show = build_show([])
    assert show["active_list_id"] == LIST_ID
    assert show["lists"][0]["id"] == LIST_ID


def test_the_format_version_is_the_one_this_build_reads():
    assert build_show([])["format_version"] == 3


def test_a_group_declares_its_mode_and_its_children_carry_a_prewait():
    # pre_wait_ms is a cue field, not a param (show_io.cpp), and in a timeline
    # group it is the child's offset.
    child = audio_cue("kid", "kid", "x.wav", {}, pre_wait_ms=0)
    g = group_cue("g", "g", [child])
    assert g["type"] == "group"
    assert g["group_mode"] == "timeline"
    assert g["params"] == {}
    assert g["target"] == ""
    assert g["children"][0]["pre_wait_ms"] == 0


def test_a_video_cue_declares_its_type():
    assert video_cue("v", "v", "clip.mp4", {})["type"] == "video"


def test_no_cue_declares_duration_ms():
    # Loading moves it into params.media_out_ms and drops it
    # (show_io.cpp:346-356), so a declared duration_ms reads back as a
    # discrepancy that is not a defect.
    assert "duration_ms" not in audio_cue("a", "a", "x.wav", {})


def test_write_show_leaves_a_file_that_parses(tmp_path):
    path = str(tmp_path / "suite.spectra")
    assert write_show([Stub([audio_cue("a", "a", "x.wav", {})])], path) == path
    with open(path, encoding="utf-8") as f:
        assert json.load(f)["lists"][0]["cues"][0]["id"] == "a"
    assert os.path.splitext(path)[1] == ".spectra"


def _loaded(cues):
    return {"lists": [{"id": LIST_ID, "cues": cues}]}


def test_a_show_that_came_back_as_declared_has_nothing_to_say():
    declared = [audio_cue("a", "a", "x.wav", {"volume": 1.0, "loop": True})]
    assert verify_show(declared, _loaded(declared)) == []


def test_a_missing_cue_is_reported_by_id():
    declared = [audio_cue("a", "a", "x.wav", {})]
    problems = verify_show(declared, _loaded([]))
    assert len(problems) == 1
    assert "a" in problems[0]


def test_a_changed_target_is_reported():
    declared = [audio_cue("a", "a", "x.wav", {})]
    got = [audio_cue("a", "a", "otro.wav", {})]
    assert any("target" in p for p in verify_show(declared, _loaded(got)))


def test_a_changed_type_is_reported():
    declared = [audio_cue("a", "a", "x.wav", {})]
    got = [video_cue("a", "a", "x.wav", {})]
    assert any("type" in p for p in verify_show(declared, _loaded(got)))


def test_a_param_with_another_value_is_reported():
    declared = [audio_cue("a", "a", "x.wav", {"volume": 1.0})]
    got = [audio_cue("a", "a", "x.wav", {"volume": 0.5})]
    assert any("volume" in p for p in verify_show(declared, _loaded(got)))


def test_a_param_the_host_dropped_is_reported():
    declared = [audio_cue("a", "a", "x.wav", {"loop_end_ms": 2000})]
    got = [audio_cue("a", "a", "x.wav", {})]
    assert any("loop_end_ms" in p for p in verify_show(declared, _loaded(got)))


def test_a_param_the_host_added_is_not_a_discrepancy():
    # The comparison is one-directional on purpose: the host fills defaults the
    # suite never declared, and calling those a defect would leave every
    # scenario unmeasured.
    declared = [audio_cue("a", "a", "x.wav", {"volume": 1.0})]
    got = [audio_cue("a", "a", "x.wav", {"volume": 1.0, "rate": 1.0})]
    assert verify_show(declared, _loaded(got)) == []


def test_a_group_that_lost_a_child_is_reported():
    kid = audio_cue("kid", "kid", "x.wav", {})
    declared = [group_cue("g", "g", [kid])]
    got = [group_cue("g", "g", [])]
    assert any("hijos" in p for p in verify_show(declared, _loaded(got)))


def test_a_child_is_checked_like_any_other_cue():
    kid = audio_cue("kid", "kid", "x.wav", {"volume": 1.0})
    broken = audio_cue("kid", "kid", "x.wav", {"volume": 0.25})
    assert any("volume" in p
               for p in verify_show([group_cue("g", "g", [kid])],
                                    _loaded([group_cue("g", "g", [broken])])))


def test_a_float_that_survived_a_json_round_trip_is_not_a_discrepancy():
    declared = [audio_cue("a", "a", "x.wav", {"volume": 0.1 + 0.2})]
    got = [audio_cue("a", "a", "x.wav", {"volume": 0.30000000000000004})]
    assert verify_show(declared, _loaded(got)) == []


def test_the_buffer_scenario_declares_no_cue_and_fires_nothing():
    sc = BufferScenario()
    assert sc.cues() == []
    assert sc.fires() is None


def test_the_loop_cue_declares_the_region_its_criteria_judge_against():
    # The anti-drift check: the params and the bounds that read them have to
    # keep saying the same thing, and nothing else makes that fail loudly.
    sc = LoopScenario()
    cue = sc.cues()[0]
    assert cue["id"] == sc.fires() == "suite-loop"
    assert cue["params"]["loop_start_ms"] == LOOP_START_MS
    assert cue["params"]["loop_end_ms"] == LOOP_END_MS
    assert cue["params"]["loop_count"] == sc.loops
    assert cue["params"]["loop"] is True


def test_the_envelope_cue_declares_the_automation_the_criterion_reads():
    sc = EnvelopeScenario()
    cue = sc.cues()[0]
    assert cue["id"] == sc.fires() == "suite-envelopes"
    assert cue["params"] == sc.cue_params()
    assert cue["params"]["automation"][0]["target"] == "volume"


def test_the_routing_cue_declares_both_sends_by_bus_id():
    # FX_BUS is the bus ID now, not its name: the show declares it, so there is
    # nothing left to resolve against the snapshot.
    sc = RoutingScenario()
    cue = sc.cues()[0]
    assert cue["id"] == sc.fires() == "suite-routing"
    assert FX_BUS == "fx"
    assert {s["bus"]: s["level"] for s in cue["params"]["sends"]} == SENDS


def test_the_streaming_cue_declares_the_region_past_the_ring_cap():
    sc = StreamingScenario()
    cue = sc.cues()[0]
    assert cue["id"] == sc.fires() == "suite-streaming"
    assert (cue["params"]["loop_start_ms"],
            cue["params"]["loop_end_ms"]) == REGION_MS
    assert cue["params"]["loop_count"] == TURNS


def test_the_mix_group_starts_every_member_at_the_same_offset():
    sc = MixScenario()
    group = sc.cues()[0]
    assert group["id"] == sc.fires() == "suite-mix"
    assert group["group_mode"] == "timeline"
    assert [c["id"] for c in group["children"]] == \
        [f"suite-mix-{n}" for n in range(sc.members)]
    # Zero is the default; it is declared because the whole question this
    # scenario asks is whether the children start together.
    assert {c["pre_wait_ms"] for c in group["children"]} == {0}


def test_each_mix_member_declares_the_region_its_criterion_judges():
    sc = MixScenario()
    for n, child in enumerate(sc.cues()[0]["children"]):
        ls, le = MEMBER_REGIONS_MS[n]
        assert (child["params"]["loop_start_ms"],
                child["params"]["loop_end_ms"]) == (ls, le)


def test_the_load_group_declares_one_cue_per_count():
    sc = LoadScenario()
    group = sc.cues()[0]
    assert group["id"] == sc.fires() == "suite-load"
    assert len(group["children"]) == sc.count


def test_the_load_cues_are_trimmed_so_their_sum_stays_inside_full_scale():
    # A clipped sum would answer the bus-peak criterion with the scenario's own
    # arithmetic instead of with the product's.
    sc = LoadScenario()
    children = sc.cues()[0]["children"]
    assert {c["params"]["volume"] for c in children} == {round(1.0 / sc.count, 4)}
    assert sum(c["params"]["volume"] for c in children) <= 1.0


def test_each_load_cue_declares_a_region_from_the_list():
    sc = LoadScenario()
    for n, child in enumerate(sc.cues()[0]["children"]):
        ls, le = REGIONS_MS[n % len(REGIONS_MS)]
        assert (child["params"]["loop_start_ms"],
                child["params"]["loop_end_ms"]) == (ls, le)


def test_video_declares_two_cues_panned_opposite_ways():
    # Two cues rather than one edited mid-stretch: the criterion reads the RMS
    # ratio between the two passes, not how they were asked for, so the editor
    # can leave the measured path entirely.
    sc = VideoSyncScenario()
    left, right = sc.cues()
    assert left["id"] == sc.fires() == "suite-video-left"
    assert right["id"] == "suite-video-right"
    assert left["params"] == sc.cue_params(sc.pan)
    assert right["params"] == sc.cue_params(-sc.pan)


def test_both_video_cues_point_at_the_same_clip():
    left, right = VideoSyncScenario().cues()
    assert left["target"] == right["target"]
    assert left["type"] == right["type"] == "video"
