// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/bridge_snapshot.h>

#include <spectra/engine.h>
#include <spectra/show_io.h>

namespace spectra::host {

namespace {
const char* state_name(spectra::CueState s) {
    switch (s) {
    case spectra::CueState::idle: return "idle";
    case spectra::CueState::pre_waiting: return "pre_waiting";
    case spectra::CueState::running: return "running";
    case spectra::CueState::post_waiting: return "post_waiting";
    case spectra::CueState::done: return "done";
    }
    return "unknown";
}

void collect_durations(spectra::Engine& e, const std::vector<spectra::Cue>& cues,
                       nlohmann::json& out) {
    for (const auto& c : cues) {
        if (auto d = e.cue_duration(c.id)) out[c.id] = d->count();
        collect_durations(e, c.children, out);
    }
}
}  // namespace

nlohmann::json snapshot_json(spectra::Engine& engine) {
    auto snap = engine.snapshot();
    nlohmann::json j;
    j["show"] = spectra::show_to_json(engine.show());
    j["live"] = nlohmann::json::array();
    for (const auto& l : snap.live)
        j["live"].push_back({{"cue_id", l.cue_id},
                             {"state", state_name(l.state)},
                             {"paused", l.paused}});
    j["playheads"] = nlohmann::json::object();
    for (const auto& [list_id, cue_id] : snap.playheads) j["playheads"][list_id] = cue_id;
    j["active_list_id"] = snap.active_list_id;
    j["broken"] = snap.broken;
    j["transport_paused"] = snap.transport_paused;
    j["durations"] = nlohmann::json::object();
    for (const auto& list : engine.show().lists) collect_durations(engine, list.cues, j["durations"]);
    return j;
}

}  // namespace spectra::host
