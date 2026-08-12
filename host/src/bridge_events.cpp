// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/bridge_events.h>

#include <nlohmann/json.hpp>

namespace spectra::host {

std::string dump_for_wire(const nlohmann::json& j) {
    return j.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

std::string sse_open_preamble() {
    return "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
           "Cache-Control: no-cache\r\nConnection: keep-alive\r\n\r\n"
           ": ok\n\n";
}

std::string sse_frame_json(const std::string& data, std::uint64_t id) {
    return "id: " + std::to_string(id) + "\ndata: " + data + "\n\n";
}

std::string sse_frame(const spectra::Event& e, std::uint64_t id) {
    nlohmann::json j = {
        {"type", spectra::event_type_name(e.type)},
        {"cue_id", e.cue_id},
        {"list_id", e.list_id},
        {"set_id", e.set_id},
        {"message", e.message},
        {"progress", e.progress},
        {"position", e.position.count()},
        {"loops_done", e.loops_done},
        {"loops_total", e.loops_total},
        {"media_pos", e.media_pos.count()},
        {"bus_id", e.bus_id},
        {"volume", e.volume},
        {"mute", e.mute},
        {"modified", e.modified},
        {"cause", e.cause == spectra::PlayheadCause::advance ? "advance" : "select"},
        {"time", e.time.count()},
    };
    return sse_frame_json(dump_for_wire(j), id);
}

bool ProgressThrottle::allow(const spectra::Event& e) {
    std::string key;
    if (e.type == spectra::EventType::cue_progress) key = "c:" + e.cue_id;
    else if (e.type == spectra::EventType::bus_level) key = "b:" + e.bus_id;
    else return true;
    auto it = last_.find(key);
    if (it != last_.end() && e.time - it->second < spectra::Ms{100}) return false;
    last_[key] = e.time;
    return true;
}

}  // namespace spectra::host
