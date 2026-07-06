// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/bridge_commands.h>

#include <spectra/engine.h>
#include <spectra/show_io.h>

namespace spectra::host {

CommandResult apply_command(spectra::Engine& engine, const nlohmann::json& body) {
    try {
        if (!body.is_object() || !body.contains("cmd") || !body["cmd"].is_string())
            return {false, "missing cmd"};
        const std::string cmd = body["cmd"].get<std::string>();
        auto need_cue = [&]() -> std::string {
            return body.value("cue_id", std::string());
        };
        if (cmd == "go") { engine.go(); return {true, {}}; }
        if (cmd == "panic") { engine.panic(); return {true, {}}; }
        if (cmd == "pause") { engine.pause_all(); return {true, {}}; }
        if (cmd == "resume") { engine.resume_all(); return {true, {}}; }
        if (cmd == "select") {
            std::string id = need_cue();
            if (id.empty()) return {false, "missing cue_id"};
            engine.select(id);
            return {true, {}};
        }
        if (cmd == "stop_cue") {
            std::string id = need_cue();
            if (id.empty()) return {false, "missing cue_id"};
            engine.stop(id);
            return {true, {}};
        }
        if (cmd == "preview_cue") {
            std::string id = need_cue();
            if (id.empty()) return {false, "missing cue_id"};
            engine.preview(id);
            return {true, {}};
        }
        return {false, "unknown command"};
    } catch (const std::exception& ex) {
        return {false, ex.what()};   // no exception escapes the protocol layer (spec §5)
    } catch (...) {
        return {false, "unknown error"};
    }
}

CommandResult open_show_on_engine(spectra::Engine& engine, const std::filesystem::path& path) {
    auto res = spectra::load_show(path);
    if (!res.ok) return {false, res.error.empty() ? "load failed" : res.error};
    engine.load_show(std::move(res.show));
    if (auto* list = engine.show().active_list())
        if (!list->cues.empty()) engine.select(list->cues.front().id);
    return {true, {}};
}

nlohmann::json result_json(const CommandResult& r) {
    if (r.ok) return {{"ok", true}};
    return {{"ok", false}, {"error", r.error}};
}

}  // namespace spectra::host
