// SPDX-License-Identifier: GPL-3.0
#pragma once

namespace spectra::host {

// Parses what SPECTRA_C1 holds. Split from the reading so the decision can be
// tested without an environment: unset, empty and "0" keep the old chain, and
// only an explicit value opens the new one.
bool c1_tap_from_env(const char* value);

// Reads SPECTRA_C1 once, at first call. The chain is chosen for the whole
// session and never per cue: two cues on different engines would mean two
// clocks pulling the same buses.
bool c1_enabled();

}   // namespace spectra::host
