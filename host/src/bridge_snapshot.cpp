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
                             {"paused", l.paused},
                             {"vamping", l.vamping},
                             {"loops_done", l.loops_done},
                             {"loops_total", l.loops_total}});
    j["playheads"] = nlohmann::json::object();
    for (const auto& [list_id, cue_id] : snap.playheads) j["playheads"][list_id] = cue_id;
    j["active_list_id"] = snap.active_list_id;
    j["active_set_id"] = snap.active_set_id;
    j["broken"] = snap.broken;
    j["transport_paused"] = snap.transport_paused;
    j["armed"] = snap.armed_cue_id
        ? nlohmann::json{{"cue_id", *snap.armed_cue_id}, {"position_ms", snap.armed_position.count()}}
        : nlohmann::json(nullptr);
    j["durations"] = nlohmann::json::object();
    engine.show().for_each_cue([&](const spectra::Cue& c) {
        if (auto d = engine.cue_duration(c.id)) j["durations"][c.id] = d->count();
    });
    j["natural_durations"] = nlohmann::json::object();
    engine.show().for_each_cue([&](const spectra::Cue& c) {
        if (auto d = engine.cue_natural_duration(c.id)) j["natural_durations"][c.id] = d->count();
    });
    j["modified"] = snap.modified;
    auto* u = engine.undo_stack().next_undo();
    auto* r = engine.undo_stack().next_redo();
    j["undo_label"] = u ? nlohmann::json(u->label()) : nlohmann::json(nullptr);
    j["redo_label"] = r ? nlohmann::json(r->label()) : nlohmann::json(nullptr);
    j["show_path"] = session ? session->show_path.string() : std::string();
    j["bus_levels"] = buses ? buses->live_levels() : nlohmann::json::object();
    return j;
}

nlohmann::json obs_environment_json(ObsBackend& obs) {
    ObsEnvironment e = obs.enumerate_environment();
    nlohmann::json hk = nlohmann::json::array();
    for (auto& h : e.hotkeys) hk.push_back({{"name", h.name}, {"description", h.description}});
    return {{"scenes", e.scenes},
            {"scene_sources", e.scene_sources},
            {"audio_sources", e.audio_sources},
            {"source_filters", e.source_filters},
            {"hotkeys", hk}};
}

}  // namespace spectra::host
