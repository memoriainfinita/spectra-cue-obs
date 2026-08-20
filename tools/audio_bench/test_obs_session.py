# SPDX-License-Identifier: GPL-3.0
from obs_session import bridge_ready


def test_the_marker_line_means_the_bridge_is_up():
    assert bridge_ready("07:00:26.000: spectra: bridge on 4470\n")


def test_a_log_without_the_marker_is_not_ready():
    # Waiting on a fixed sleep instead was tried and lost a take: the scene
    # collection load is what brings the bridge up and it takes no constant
    # time.
    assert not bridge_ready("07:00:24.329: CPU Name: whatever\n")


def test_a_partial_marker_does_not_count():
    assert not bridge_ready("07:00:26.000: spectra: bridge\n")
