// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/bridge_commands.h>

#include <algorithm>
#include <functional>

#include <spectra/commands.h>
#include <spectra/engine.h>
#include <spectra/show_io.h>
#include <spectra_host/bus_manager.h>

namespace spectra::host {

namespace {

spectra::CueLocation location_from(const nlohmann::json& body, spectra::Engine& engine) {
    spectra::CueLocation loc;
    spectra::CueList* active = engine.show().active_list();
    loc.list_id = active ? active->id : "";
    loc.index = active ? active->cues.size() : 0;   // default: end of active list
    if (!body.contains("location") || !body["location"].is_object()) return loc;
    const auto& jl = body["location"];
    loc.list_id = jl.value("list_id", loc.list_id);
    loc.parent_id = jl.value("parent_id", std::string());
    loc.index = jl.value("index", loc.index);
    return loc;
}

spectra::CueNumber next_auto_number(const spectra::Show& show) {
    // Max number across the WHOLE show (unique per show), integer part + 1.
    std::int64_t max_int = 0;
    std::function<void(const std::vector<spectra::Cue>&)> walk =
        [&](const std::vector<spectra::Cue>& cues) {
            for (const auto& c : cues) {
                std::string s = c.number.str();
                try {
                    max_int = std::max(max_int, std::stoll(s.substr(0, s.find('.'))));
                } catch (...) {}
                walk(c.children);
            }
        };
    for (const auto& l : show.lists) walk(l.cues);
    return *spectra::CueNumber::parse(std::to_string(max_int + 1));
}

nlohmann::json undo_labels(spectra::Engine& e) {
    nlohmann::json j;
    j["undo_label"] = e.undo_stack().next_undo()
                          ? nlohmann::json(e.undo_stack().next_undo()->label())
                          : nlohmann::json(nullptr);
    j["redo_label"] = e.undo_stack().next_redo()
                          ? nlohmann::json(e.undo_stack().next_redo()->label())
                          : nlohmann::json(nullptr);
    return j;
}

spectra::GroupMode group_mode_from_arg(const std::string& s) {
    if (s == "playlist") return spectra::GroupMode::playlist;
    if (s == "start_first_enter") return spectra::GroupMode::start_first_enter;
    if (s == "start_first_exit") return spectra::GroupMode::start_first_exit;
    return spectra::GroupMode::timeline;
}

}  // namespace

CommandResult apply_command(BridgeContext& ctx, const nlohmann::json& body) {
    spectra::Engine& engine = ctx.engine;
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
        if (cmd == "add_cue") {
            std::string type = body.value("type", std::string());
            if (type.empty()) return {false, "missing type"};
            spectra::CueLocation loc = location_from(body, engine);
            spectra::CueList* list = engine.show().find_list(loc.list_id);
            if (!list) return {false, "no such list"};
            spectra::Cue c = spectra::Cue::make(next_auto_number(engine.show()).str(), type);
            if (type == "group") {
                c.group_mode = group_mode_from_arg(body.value("mode", std::string()));
            } else {
                spectra::CueType* t = engine.registry().find(type);
                if (!t) return {false, "unknown cue-type: " + type};
                c.params = t->default_params();
            }
            std::string id = c.id;
            engine.execute_command(std::make_unique<spectra::AddCueCommand>(loc, std::move(c)));
            engine.select(id);   // a new cue is the natural next inspector target
            CommandResult r{true, {}};
            r.data = {{"cue_id", id}};
            return r;
        }
        if (cmd == "remove_cue") {
            std::string id = need_cue();
            if (id.empty()) return {false, "missing cue_id"};
            if (!engine.show().find_cue(id)) return {false, "no such cue"};
            engine.execute_command(std::make_unique<spectra::RemoveCueCommand>(id));
            return {true, {}};
        }
        if (cmd == "edit_cue") {
            if (!body.contains("cue") || !body["cue"].is_object())
                return {false, "missing cue"};
            spectra::Cue after = spectra::cue_from_json(body["cue"]);
            spectra::Cue* current = engine.show().find_cue(after.id);
            if (!current) return {false, "no such cue"};
            if (current->type != after.type)
                return {false, "cue type is immutable"};   // delete + create instead
            if (after.number != current->number) {
                bool taken = false;
                std::function<void(const std::vector<spectra::Cue>&)> walk =
                    [&](const std::vector<spectra::Cue>& cues) {
                        for (const auto& c : cues) {
                            if (c.id != after.id && c.number == after.number) taken = true;
                            walk(c.children);
                        }
                    };
                for (const auto& l : engine.show().lists) walk(l.cues);
                if (taken) return {false, "duplicate cue number"};
            }
            engine.execute_command(
                std::make_unique<spectra::EditCueCommand>(*current, std::move(after)));
            return {true, {}};
        }
        if (cmd == "move_cue") {
            std::string id = need_cue();
            if (id.empty() || !engine.show().find_cue(id)) return {false, "no such cue"};
            if (!body.contains("location")) return {false, "missing location"};
            engine.execute_command(std::make_unique<spectra::MoveCueCommand>(
                id, location_from(body, engine)));
            return {true, {}};
        }
        if (cmd == "renumber") {
            spectra::CueList* list = engine.show().active_list();
            if (body.contains("list_id"))
                list = engine.show().find_list(body["list_id"].get<std::string>());
            if (!list) return {false, "no such list"};
            engine.execute_command(std::make_unique<spectra::RenumberCommand>(
                list->id, body.value("start", 1), body.value("step", 1)));
            return {true, {}};
        }
        if (cmd == "undo") {
            if (!engine.undo()) return {false, "nothing to undo"};
            CommandResult r{true, {}};
            r.data = undo_labels(engine);
            return r;
        }
        if (cmd == "redo") {
            if (!engine.redo()) return {false, "nothing to redo"};
            CommandResult r{true, {}};
            r.data = undo_labels(engine);
            return r;
        }
        return {false, "unknown command"};
    } catch (const std::exception& ex) {
        return {false, ex.what()};   // no exception escapes the protocol layer (spec §5)
    } catch (...) {
        return {false, "unknown error"};
    }
}

CommandResult open_show_on_engine(BridgeContext& ctx, const std::filesystem::path& path,
                                  bool force, bool from_autosave) {
    (void)force; (void)from_autosave;   // guards land with the file-cycle commands
    auto res = spectra::load_show(path);
    if (!res.ok) return {false, res.error.empty() ? "load failed" : res.error};
    ctx.engine.load_show(std::move(res.show));
    if (ctx.session) ctx.session->show_path = path;
    if (auto* list = ctx.engine.show().active_list())
        if (!list->cues.empty()) ctx.engine.select(list->cues.front().id);
    return {true, {}};
}

nlohmann::json result_json(const CommandResult& r) {
    if (!r.ok) return {{"ok", false}, {"error", r.error}};
    nlohmann::json j = {{"ok", true}};
    if (!r.data.is_null()) j["data"] = r.data;
    return j;
}

}  // namespace spectra::host
