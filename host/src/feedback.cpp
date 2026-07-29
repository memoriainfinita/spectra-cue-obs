// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/feedback.h>
#include <spectra/engine.h>

namespace spectra::host {

std::string resolve_button_cue(const spectra::Show& show, int page, int row, int col) {
    for (const spectra::ButtonSet& s : show.button_sets) {
        if (s.id != show.active_set_id) continue;
        for (const spectra::ButtonSlot& b : s.layout) {
            if (b.page == page && b.row == row && b.col == col)
                return !b.cue_ref.empty() ? b.cue_ref : (b.cue ? b.cue->id : std::string());
        }
    }
    return {};
}

bool feedback_active(spectra::Engine& engine, const spectra::FeedbackState& state) {
    if (state.kind == "cue")
        return engine.live_count(state.params.value("cue_id", std::string())) > 0;
    if (state.kind == "transport") {
        bool paused = engine.snapshot().transport_paused;
        std::string op = state.params.value("op", std::string("pause"));
        return (op == "resume" || op == "play") ? !paused : paused;
    }
    if (state.kind == "action_button") {
        std::string cue = resolve_button_cue(engine.show(),
            state.params.value("page", 0), state.params.value("row", 0),
            state.params.value("col", 0));
        return !cue.empty() && engine.live_count(cue) > 0;
    }
    return false;
}

}  // namespace spectra::host
