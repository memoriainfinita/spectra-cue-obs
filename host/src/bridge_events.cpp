// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/bridge_events.h>

#include <nlohmann/json.hpp>

namespace spectra::host {

std::string sse_frame(const spectra::Event& e, std::uint64_t id) {
    nlohmann::json j = {
        {"type", spectra::event_type_name(e.type)},
        {"cue_id", e.cue_id},
        {"list_id", e.list_id},
        {"message", e.message},
        {"progress", e.progress},
        {"position", e.position.count()},
        {"time", e.time.count()},
    };
    return "id: " + std::to_string(id) + "\ndata: " + j.dump() + "\n\n";
}

bool ProgressThrottle::allow(const spectra::Event& e) {
    if (e.type != spectra::EventType::cue_progress) return true;
    auto it = last_.find(e.cue_id);
    if (it != last_.end() && e.time - it->second < spectra::Ms{100}) return false;
    last_[e.cue_id] = e.time;
    return true;
}

}  // namespace spectra::host
