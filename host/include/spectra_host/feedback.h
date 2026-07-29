// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <string>
#include <spectra/show.h>

namespace spectra { class Engine; }

namespace spectra::host {

// Resolve an Action Buttons cell (in the active set) to its cue id, or "".
// Shared by press_button and feedback (spec 2026-07-29).
std::string resolve_button_cue(const spectra::Show& show, int page, int row, int col);

// True when the feedback state is currently "on": cue -> a live instance;
// transport -> paused (op "resume"/"play" inverts); action_button -> the cell's
// cue is live.
bool feedback_active(spectra::Engine& engine, const spectra::FeedbackState& state);

}  // namespace spectra::host
