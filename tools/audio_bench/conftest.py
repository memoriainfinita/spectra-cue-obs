# SPDX-License-Identifier: GPL-3.0
"""Puts tools/debug on the path, the same way run_suite does at import time.

The bench shares the panel connection with the probes it runs alongside
(tools/debug/spectra_bridge.py), and run_suite inserts that directory itself.
Under pytest nothing does, so a test about the shared module could not import
it -- and the one break this file was written for lived exactly there.
"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__))), "debug"))
