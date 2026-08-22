# SPDX-License-Identifier: GPL-3.0
"""That the shared panel connection still carries what its callers call.

Why this exists. s127 merged the two probes' connections into one Panel and the
merged one lost `snap()`. Nothing went red: the only caller is run_suite, which
needs a live OBS, so the break stayed invisible until a batch was run -- and it
was found by a batch that was being taken for something else entirely.

These are not tests of behaviour; a live host is what would test that. They are
the cheap half: that the names the callers reach for are there, and that the
expressions they send are the panel's own endpoints rather than a second server.
"""
import inspect
import re

from spectra_bridge import CMD, SNAP, ObsCap, Panel

# Every attribute of Panel that something in the bench or the probes calls.
# Reached for by name, so a rename has to come here and be seen.
PANEL_CALLERS = {
    "ev": "run_suite.loaded_show, ObsCap.call",
    "cmd": "run_suite.run_batch, every scenario's during()",
    "snap": "run_suite.run_batch, to resolve each bus's derivation path",
}


def test_panel_still_has_what_its_callers_call():
    missing = [n for n in PANEL_CALLERS if not callable(getattr(Panel, n, None))]
    assert missing == [], f"Panel perdio {missing}; los llaman: " + \
        "; ".join(f"{n}: {PANEL_CALLERS[n]}" for n in missing)


def test_run_suite_calls_nothing_on_the_panel_that_is_not_declared_here():
    # The other direction: a new call site that this file does not know about
    # is a call site whose rename nobody would catch either.
    import run_suite
    src = inspect.getsource(run_suite)
    used = set(re.findall(r"panel\.(\w+)\(", src))
    assert used <= set(PANEL_CALLERS), f"sin declarar: {used - set(PANEL_CALLERS)}"


def test_the_snapshot_is_read_through_the_panels_own_endpoint():
    # Not obs-websocket on 4455, which is what these scripts used before s127
    # and what the whole obs capability was built to stop needing.
    assert "/api/snapshot" in SNAP
    assert "window.SPECTRA_TOKEN" in SNAP
    assert "4455" not in SNAP and "4455" not in CMD


def test_the_snapshot_projects_the_buses_run_suite_resolves_paths_from():
    # bus_paths reads id and name off each bus. A snapshot that stopped
    # carrying "buses" would leave every criterion unmeasured with no clue why.
    assert "buses" in SNAP


def test_the_capability_is_called_the_way_a_plugin_calls_it():
    assert callable(getattr(ObsCap, "call", None))
    assert callable(getattr(ObsCap, "enumerate", None))
