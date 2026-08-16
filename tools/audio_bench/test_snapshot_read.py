from snapshot_read import cue_params


def test_a_cue_is_found_inside_a_list():
    # Cues live in show.lists[].cues[], not in show.cues. Reading the wrong
    # place returned {} for a cue that was there, the gain guard called it a
    # missing field, and the take was refused -- correctly, for the wrong
    # reason.
    snap = {"show": {"lists": [
        {"id": "l1", "cues": [{"id": "c1", "params": {"volume": 1.0}}]}]}}
    assert cue_params(snap, "c1") == {"volume": 1.0}


def test_a_cue_in_the_second_list_is_found():
    snap = {"show": {"lists": [
        {"id": "l1", "cues": [{"id": "c1", "params": {"volume": 0.5}}]},
        {"id": "l2", "cues": [{"id": "c2", "params": {"volume": 1.0}}]}]}}
    assert cue_params(snap, "c2") == {"volume": 1.0}


def test_a_cue_nested_in_a_group_is_found():
    # Groups nest through children, and a cue added into one would otherwise
    # read as absent.
    snap = {"show": {"lists": [{"id": "l1", "cues": [
        {"id": "g1", "params": {}, "children": [
            {"id": "c9", "params": {"volume": 1.0}}]}]}]}}
    assert cue_params(snap, "c9") == {"volume": 1.0}


def test_an_absent_cue_returns_none_not_an_empty_dict():
    # An empty dict would flow into the gain guard and be reported as missing
    # fields, which is a different fault with a different fix. Say what
    # happened.
    snap = {"show": {"lists": [{"id": "l1", "cues": []}]}}
    assert cue_params(snap, "nope") is None


def test_a_snapshot_without_a_show_returns_none():
    assert cue_params({}, "c1") is None
