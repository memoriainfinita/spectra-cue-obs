// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/bridge_snapshot.h>

#include <spectra/engine.h>
#include <spectra/show_io.h>
#include <spectra_host/bridge_commands.h>
#include <spectra_host/bus_manager.h>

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

void collect_naturals(spectra::Engine& e, const std::vector<spectra::Cue>& cues,
                      nlohmann::json& out) {
    for (const auto& c : cues) {
        if (auto d = e.cue_natural_duration(c.id)) out[c.id] = d->count();
        collect_naturals(e, c.children, out);
    }
}
}  // namespace

nlohmann::json descriptors_json(const spectra::CueTypeRegistry& registry) {
    nlohmann::json out = nlohmann::json::object();
    for (spectra::CueType* t : registry.all()) {
        auto d = t->descriptor();
        nlohmann::json jd;
        jd["schema_version"] = d.schema_version;
        jd["default_fade_param"] =
            d.default_fade_param ? nlohmann::json(*d.default_fade_param)
                                 : nlohmann::json(nullptr);
        jd["properties"] = nlohmann::json::array();
        for (const auto& p : d.properties)
            jd["properties"].push_back({{"key", p.key}, {"label", p.label},
                                        {"kind", p.kind}, {"extra", p.extra}});
        out[t->id()] = std::move(jd);
    }
    return out;
}

nlohmann::json snapshot_json(spectra::Engine& engine, const SessionState* session,
                             BusManager* buses) {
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
    j["natural_durations"] = nlohmann::json::object();
    for (const auto& list : engine.show().lists) collect_naturals(engine, list.cues, j["natural_durations"]);
    j["modified"] = snap.modified;
    auto* u = engine.undo_stack().next_undo();
    auto* r = engine.undo_stack().next_redo();
    j["undo_label"] = u ? nlohmann::json(u->label()) : nlohmann::json(nullptr);
    j["redo_label"] = r ? nlohmann::json(r->label()) : nlohmann::json(nullptr);
    j["show_path"] = session ? session->show_path.string() : std::string();
    j["bus_levels"] = buses ? buses->live_levels() : nlohmann::json::object();
    return j;
}

}  // namespace spectra::host
