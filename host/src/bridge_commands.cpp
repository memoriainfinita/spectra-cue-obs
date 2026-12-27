// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/bridge_commands.h>

#include <algorithm>
#include <array>
#include <functional>
#include <set>

#include <spectra/commands.h>
#include <spectra/engine.h>
#include <spectra/show_io.h>
#include <spectra_host/bus_manager.h>
#include <spectra_host/feedback.h>   // resolve_button_cue

namespace spectra::host {

namespace {

// The params keys a mixed selection may edit: a key counts as shared only when
// every selected type declares it with the same kind and the same constraints.
// Same rule the panel builds its type section with (multi_edit.mjs
// commonProperties), applied again here because the bridge is public. Equal
// constraints is what keeps `file` out of an audio+video selection, where the
// filters differ. A type with no registered cue-type has unknown params and
// shares nothing.
std::set<std::string> shared_param_keys(const spectra::CueTypeRegistry& registry,
                                        const std::vector<std::string>& types) {
    std::vector<spectra::PropertyDescriptor> ds;
    for (const auto& t : types) {
        spectra::CueType* ct = registry.find(t);
        if (!ct) return {};
        ds.push_back(ct->descriptor());
    }
    if (ds.empty()) return {};
    std::set<std::string> keys;
    for (const auto& p : ds.front().properties) {
        const bool all = std::all_of(ds.begin(), ds.end(),
            [&](const spectra::PropertyDescriptor& d) {
                return std::any_of(d.properties.begin(), d.properties.end(),
                    [&](const spectra::PropertySpec& q) {
                        return q.key == p.key && q.kind == p.kind && q.extra == p.extra;
                    });
            });
        if (all) keys.insert(p.key);
    }
    // The out-point has no property of its own: the panel draws it next to the
    // in-point, for the types that declare one.
    if (keys.count("media_in_ms")) keys.insert("media_out_ms");
    return keys;
}

// A media cue takes a duration as its out-point, which cannot sit on the in-point.
bool take_duration(spectra::Cue& c) {
    if (spectra::is_media_cue(c) && c.duration_override && c.duration_override->count() <= 0)
        return false;
    spectra::duration_to_media_out(c);
    return true;
}
constexpr const char* kBadDuration = "a media cue needs a duration above zero";

// Reads cue_ids[], fails if any id is unknown, and drops any id that already
// travels inside another one. Every plural command is all-or-nothing, and a
// group listed next to one of its own children is an incoherent request the
// panel never sends -- but the bridge is public and must not trust its caller.
std::optional<std::vector<std::string>> need_cue_ids(
        const nlohmann::json& body, const spectra::Show& show, std::string& err) {
    if (!body.contains("cue_ids") || !body["cue_ids"].is_array()) {
        err = "missing cue_ids";
        return std::nullopt;
    }
    std::vector<std::string> ids;
    for (const auto& j : body["cue_ids"]) {
        if (!j.is_string()) { err = "cue_ids must be strings"; return std::nullopt; }
        std::string id = j.get<std::string>();
        if (!show.find_cue(id)) { err = "no such cue: " + id; return std::nullopt; }
        ids.push_back(id);
    }
    if (ids.empty()) { err = "empty cue_ids"; return std::nullopt; }

    std::set<std::string> owned;   // descendants of any selected id
    for (const auto& id : ids) {
        std::vector<std::string> sub = spectra::collect_subtree_ids(*show.find_cue(id));
        for (std::size_t i = 1; i < sub.size(); ++i) owned.insert(sub[i]);
    }
    std::vector<std::string> out;
    for (const auto& id : ids)
        if (!owned.count(id)) out.push_back(id);
    return out;
}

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
    show.for_each_cue([&](const spectra::Cue& c) {
        std::string s = c.number.str();
        try {
            max_int = std::max<std::int64_t>(max_int, std::stoll(s.substr(0, s.find('.'))));
        } catch (...) {}
    });
    return *spectra::CueNumber::parse(std::to_string(max_int + 1));
}

void collect_cue_ids(const std::vector<spectra::Cue>& cues, std::vector<std::string>& out) {
    for (const auto& c : cues) {
        out.push_back(c.id);
        collect_cue_ids(c.children, out);
    }
}

std::string unique_list_name(const spectra::Show& show) {
    for (int n = 1; ; ++n) {
        std::string cand = "Cue List " + std::to_string(n);
        bool taken = false;
        for (const auto& l : show.lists)
            if (l.name == cand) { taken = true; break; }
        if (!taken) return cand;
    }
}

std::string unique_set_name(const spectra::Show& show) {
    for (int n = 1; ; ++n) {
        std::string cand = "Set " + std::to_string(n);
        bool taken = false;
        for (const auto& s : show.button_sets)
            if (s.name == cand) { taken = true; break; }
        if (!taken) return cand;
    }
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

// OSC destinations are pure data (no native object), so syncing the sender is a
// plain reassign from the show. Runs on the engine thread, same as sends.
void sync_osc(BridgeContext& ctx) {
    if (ctx.osc) ctx.osc->set_destinations(ctx.engine.show().osc_destinations);
}

void sync_http(BridgeContext& ctx) {
    if (ctx.http) ctx.http->set_destinations(ctx.engine.show().http_destinations);
}

// MIDI destinations are pure data; syncing the sender is a plain reassign from
// the show. Runs on the engine thread, same as sends.
void sync_midi(BridgeContext& ctx) {
    if (ctx.midi) ctx.midi->set_destinations(ctx.engine.show().midi_destinations);
}

spectra::TriggerBinding trigger_from_body(const nlohmann::json& j) {
    spectra::TriggerBinding t;
    t.id = j.value("id", spectra::new_id());
    t.enabled = j.value("enabled", true);
    const auto& js = j.value("source", nlohmann::json::object());
    t.source = spectra::TriggerSource{js.value("kind", std::string()), js.value("channel", 0),
                                      js.value("number", 0), js.value("address", std::string())};
    const auto& ja = j.value("action", nlohmann::json::object());
    t.action = spectra::TriggerAction{ja.value("kind", std::string()),
                                      ja.value("params", nlohmann::json::object())};
    return t;
}

spectra::FeedbackBinding feedback_from_body(const nlohmann::json& j, std::string id) {
    spectra::FeedbackBinding f;
    f.id = std::move(id);
    f.enabled = j.value("enabled", true);
    const auto& st = j.value("state", nlohmann::json::object());
    f.state.kind = st.value("kind", std::string());
    f.state.params = st.value("params", nlohmann::json::object());
    const auto& o = j.value("output", nlohmann::json::object());
    f.output.destination = o.value("destination", std::string());
    f.output.type = o.value("type", std::string("note_on"));
    f.output.channel = o.value("channel", 1);
    f.output.number = o.value("number", 0);
    f.output.on_value = o.value("on_value", 127);
    f.output.off_value = o.value("off_value", 0);
    return f;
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
        if (cmd == "next") { engine.select_next(); return {true, {}}; }
        if (cmd == "prev") { engine.select_prev(); return {true, {}}; }
        if (cmd == "press_button") {
            int page = body.value("page", 0), row = body.value("row", 0), col = body.value("col", 0);
            std::string cue_id = resolve_button_cue(engine.show(), page, row, col);
            if (cue_id.empty()) return {false, "no button/cue at cell"};
            engine.trigger(cue_id, spectra::TriggerMode::direct);
            return {true, {}};
        }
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
        if (cmd == "seek_cue") {
            std::string id = need_cue();
            if (id.empty()) return {false, "missing cue_id"};
            engine.seek(id, spectra::Ms{body.value("position_ms", 0)});
            return {true, {}};
        }
        // Per-row transport: play fires the cue directly (out of sequence,
        // respecting the cue's retrigger policy), pause/resume act on that
        // cue's live instances only, without touching the transport.
        if (cmd == "play_cue") {
            std::string id = need_cue();
            if (id.empty()) return {false, "missing cue_id"};
            engine.trigger(id, spectra::TriggerMode::direct);
            return {true, {}};
        }
        if (cmd == "pause_cue") {
            std::string id = need_cue();
            if (id.empty()) return {false, "missing cue_id"};
            engine.pause(id);
            return {true, {}};
        }
        if (cmd == "resume_cue") {
            std::string id = need_cue();
            if (id.empty()) return {false, "missing cue_id"};
            engine.resume(id);
            return {true, {}};
        }
        if (cmd == "devamp_cue") {
            std::string id = need_cue();
            if (id.empty()) return {false, "missing cue_id"};
            engine.devamp(id);
            return {true, {}};
        }
        if (cmd == "preview_corner_pin") {
            std::string id = need_cue();
            if (id.empty()) return {false, "missing cue_id"};
            bool on = body.value("on", false);
            const spectra::Cue* c = engine.show().find_cue(id);
            bool visual = c && (c->type == "video" || c->type == "image");
            if (visual) engine.preview_corner_pin(id, on);
            // non-visual: nothing to preview, still a success.
            return {true, {}};
        }
        if (cmd == "set_corner_pin_live") {
            std::string id = need_cue();
            if (id.empty()) return {false, "missing cue_id"};
            const auto& jc = body.value("corners", nlohmann::json::array());
            if (!jc.is_array() || jc.size() != 4) return {false, "corners must be 4 points"};
            std::array<double, 8> corners{};
            for (std::size_t i = 0; i < 4; ++i) {
                if (!jc[i].is_array() || jc[i].size() != 2) return {false, "bad corner"};
                corners[i * 2] = jc[i][0].get<double>();
                corners[i * 2 + 1] = jc[i][1].get<double>();
            }
            engine.set_corner_pin(id, corners);
            return {true, {}};
        }
        if (cmd == "preview_play") { engine.preview_play(); return {true, {}}; }
        if (cmd == "preview_pause") { engine.preview_pause(); return {true, {}}; }
        if (cmd == "preview_seek") {
            engine.preview_seek(spectra::Ms{body.value("position_ms", 0)});
            return {true, {}};
        }
        if (cmd == "preview_state") {
            auto s = engine.preview_state();
            CommandResult r{true, {}};
            r.data = {{"active", s.active}, {"cue_id", s.cue_id}, {"playing", s.playing}};
            if (s.position) r.data["position_ms"] = s.position->count();
            if (s.duration) r.data["duration_ms"] = s.duration->count();
            return r;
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
            engine.execute_command(
                std::make_unique<spectra::RemoveCueCommand>(engine.show(), id));
            return {true, {}};
        }
        if (cmd == "add_cues") {
            if (!body.contains("cues") || !body["cues"].is_array())
                return {false, "missing cues"};
            spectra::CueLocation loc = location_from(body, engine);
            if (!engine.show().find_list(loc.list_id)) return {false, "no such list"};
            // Numbers are unique per show and edit_cue enforces that, so paste
            // must not be the one door that lets a duplicate in. The set grows
            // as the body is walked, which also catches two cues in one call
            // claiming the same number.
            std::set<std::string> taken;
            engine.show().for_each_cue(
                [&](const spectra::Cue& c) { taken.insert(c.number.str()); });
            std::function<bool(const spectra::Cue&)> numbers_free =
                [&](const spectra::Cue& c) -> bool {
                    if (c.number.str().empty() || !taken.insert(c.number.str()).second)
                        return false;
                    for (const spectra::Cue& ch : c.children)
                        if (!numbers_free(ch)) return false;
                    return true;
                };

            std::vector<spectra::Cue> cues;
            std::vector<std::string> ids;
            for (const auto& j : body["cues"]) {
                spectra::Cue c = spectra::cue_from_json(j);
                if (!take_duration(c)) return {false, kBadDuration};
                // Rejecting a clash here is what forces paste to re-mint its
                // ids before calling, instead of quietly making two cues one.
                if (c.id.empty() || engine.show().find_cue(c.id))
                    return {false, "cue id missing or already in the show"};
                if (!numbers_free(c))
                    return {false, "cue number missing or already in the show"};
                ids.push_back(c.id);
                cues.push_back(std::move(c));
            }
            if (cues.empty()) return {false, "empty cues"};
            // Every id that is about to exist, descendants included: the
            // revalidate below has to reach a pasted group's children too.
            std::vector<std::string> inserted;
            collect_cue_ids(cues, inserted);
            engine.execute_command(
                std::make_unique<spectra::AddCuesCommand>(loc, std::move(cues)));
            // Same courtesy edit_cues does (see below): a cue whose target did
            // not travel with it has to read as broken now, not at the next edit.
            for (const auto& id : inserted) engine.revalidate_cue(id);
            CommandResult r{true, {}};
            r.data = {{"cue_ids", ids}};
            return r;
        }
        if (cmd == "remove_cues") {
            std::string err;
            auto ids = need_cue_ids(body, engine.show(), err);
            if (!ids) return {false, err};
            engine.execute_command(
                std::make_unique<spectra::RemoveCuesCommand>(engine.show(), *ids));
            return {true, {}};
        }
        if (cmd == "edit_cues") {
            std::string err;
            auto ids = need_cue_ids(body, engine.show(), err);
            if (!ids) return {false, err};
            const nlohmann::json patch = body.value("patch", nlohmann::json::object());
            if (!patch.is_object()) return {false, "patch must be an object"};

            const nlohmann::json params_patch =
                body.value("params_patch", nlohmann::json::object());
            if (!params_patch.is_object()) return {false, "params_patch must be an object"};
            const bool has_params_unset =
                body.contains("params_unset") && body["params_unset"].is_array();

            // Whole-params and per-key params in one body would both write the
            // same section with no defined order between them.
            if (patch.contains("params") && (!params_patch.empty() || has_params_unset))
                return {false, "params and params_patch are exclusive"};

            // params is an opaque per-type section. Across mixed types the only
            // keys that survive are the ones every selected type declares the
            // same way; whole-params replaces the section wholesale, so no
            // per-key rule can make it safe.
            if (patch.contains("params") || !params_patch.empty() || has_params_unset) {
                std::vector<std::string> types;
                for (const auto& id : *ids) {
                    const std::string& ty = engine.show().find_cue(id)->type;
                    if (std::find(types.begin(), types.end(), ty) == types.end())
                        types.push_back(ty);
                }
                if (types.size() > 1) {
                    if (patch.contains("params"))
                        return {false, "params patch across mixed cue types"};
                    const auto shared = shared_param_keys(engine.registry(), types);
                    const char* err_key = "params key not shared by the selected cue types";
                    for (auto it = params_patch.begin(); it != params_patch.end(); ++it)
                        if (!shared.count(it.key())) return {false, err_key};
                    if (has_params_unset)
                        for (const auto& k : body["params_unset"])
                            if (!shared.count(k.get<std::string>())) return {false, err_key};
                }
            }

            std::vector<std::pair<spectra::Cue, spectra::Cue>> pairs;
            for (const auto& id : *ids) {
                const spectra::Cue* current = engine.show().find_cue(id);
                nlohmann::json j = spectra::cue_to_json(*current);
                for (auto it = patch.begin(); it != patch.end(); ++it) j[it.key()] = it.value();
                if (body.contains("unset") && body["unset"].is_array())
                    for (const auto& k : body["unset"]) {
                        const std::string key = k.get<std::string>();
                        j.erase(key);
                        // "No duration of its own" is, for a media cue, no out-point.
                        if (key == "duration_ms" && spectra::is_media_cue(*current) &&
                            j.contains("params") && j["params"].is_object())
                            j["params"].erase("media_out_ms");
                    }
                // Per-key merge inside params: what the panel does for one cue,
                // so a shared edit cannot copy the anchor's file path over every
                // other cue in the block.
                if (!params_patch.empty() || has_params_unset) {
                    nlohmann::json p = j.value("params", nlohmann::json::object());
                    if (!p.is_object()) p = nlohmann::json::object();
                    for (auto it = params_patch.begin(); it != params_patch.end(); ++it)
                        p[it.key()] = it.value();
                    if (has_params_unset)
                        for (const auto& k : body["params_unset"])
                            p.erase(k.get<std::string>());
                    j["params"] = std::move(p);
                }
                spectra::Cue after = spectra::cue_from_json(j);
                if (!take_duration(after)) return {false, kBadDuration};
                after.id = current->id;   // a patch may not move a cue elsewhere
                if (after.type != current->type) return {false, "cue type is immutable"};
                // Numbers are unique per show, so they stay a one-cue edit:
                // edit_cue is where the duplicate check lives.
                if (after.number != current->number) return {false, "cue number is per-cue"};
                pairs.emplace_back(*current, std::move(after));
            }
            engine.execute_command(std::make_unique<spectra::EditCuesCommand>(std::move(pairs)));
            for (const auto& id : *ids) engine.revalidate_cue(id);
            return {true, {}};
        }
        if (cmd == "move_cues") {
            std::string err;
            auto ids = need_cue_ids(body, engine.show(), err);
            if (!ids) return {false, err};
            if (!body.contains("location")) return {false, "missing location"};
            engine.execute_command(
                std::make_unique<spectra::MoveCuesCommand>(*ids, location_from(body, engine)));
            return {true, {}};
        }
        if (cmd == "edit_cue") {
            if (!body.contains("cue") || !body["cue"].is_object())
                return {false, "missing cue"};
            spectra::Cue after = spectra::cue_from_json(body["cue"]);
            if (!take_duration(after)) return {false, kBadDuration};
            spectra::Cue* current = engine.show().find_cue(after.id);
            if (!current) return {false, "no such cue"};
            if (current->type != after.type)
                return {false, "cue type is immutable"};   // delete + create instead
            if (after.number != current->number) {
                bool taken = false;
                engine.show().for_each_cue([&](const spectra::Cue& c) {
                    if (c.id != after.id && c.number == after.number) taken = true;
                });
                if (taken) return {false, "duplicate cue number"};
            }
            const std::string cue_id = after.id;
            engine.execute_command(
                std::make_unique<spectra::EditCueCommand>(*current, std::move(after)));
            engine.revalidate_cue(cue_id);   // relinking a media target clears broken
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
        if (cmd == "color_cue") {
            const auto color = static_cast<std::uint32_t>(body.value("color", 0)) & 0xFFFFFFu;
            if (body.contains("cue_ids")) {
                std::string err;
                auto ids = need_cue_ids(body, engine.show(), err);
                if (!ids) return {false, err};
                engine.execute_command(std::make_unique<spectra::ColorCuesCommand>(*ids, color));
                return {true, {}};
            }
            std::string id = need_cue();
            if (id.empty() || !engine.show().find_cue(id)) return {false, "no such cue"};
            engine.execute_command(std::make_unique<spectra::ColorCuesCommand>(id, color));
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
        if (cmd == "new_show") {
            if (engine.show_modified() && !body.value("force", false))
                return {false, "unsaved_changes"};
            spectra::Show s;
            s.name = "Untitled";
            spectra::CueList l;
            l.id = spectra::new_id();
            l.name = "Main";
            s.lists.push_back(std::move(l));
            s.active_list_id = s.lists.front().id;
            s.buses.push_back(spectra::Bus::main());
            engine.load_show(std::move(s));
            if (ctx.session) ctx.session->show_path.clear();
            return {true, {}};
        }
        if (cmd == "save_show") {
            std::optional<std::filesystem::path> p;
            if (body.contains("path")) p = body["path"].get<std::string>();
            return save_show_on_engine(ctx, p);
        }
        if (cmd == "add_bus") {
            spectra::Bus b;
            b.id = spectra::new_id();
            b.name = body.value("name", std::string("Bus"));
            std::string id = b.id;
            engine.execute_command(std::make_unique<spectra::AddBusCommand>(std::move(b)));
            CommandResult r{true, {}};
            r.data = {{"bus_id", id}};
            return r;
        }
        if (cmd == "edit_bus") {
            if (!body.contains("bus") || !body["bus"].is_object())
                return {false, "missing bus"};
            const auto& jb = body["bus"];
            spectra::Bus* current = engine.show().find_bus(jb.value("id", std::string()));
            if (!current) return {false, "no such bus"};
            spectra::Bus after = *current;   // volume/mute stay native-owned while live
            after.name = jb.value("name", after.name);
            if (jb.contains("routing")) after.routing = jb["routing"];
            engine.execute_command(
                std::make_unique<spectra::EditBusCommand>(*current, std::move(after)));
            return {true, {}};
        }
        if (cmd == "remove_bus") {
            std::string id = body.value("bus_id", std::string());
            if (id.empty()) return {false, "missing bus_id"};
            if (id == spectra::kMainBusId) return {false, "the default bus cannot be removed"};
            if (!engine.show().find_bus(id)) return {false, "no such bus"};
            std::vector<std::string> affected;
            engine.show().for_each_cue([&](const spectra::Cue& c) {
                auto it = c.params.find("sends");
                if (it == c.params.end() || !it->is_array()) return;
                for (const auto& s : *it)
                    if (s.contains("bus") && s["bus"] == id) { affected.push_back(c.id); return; }
            });
            engine.execute_command(
                std::make_unique<spectra::RemoveBusCommand>(id, std::move(affected)));
            return {true, {}};
        }
        if (cmd == "add_osc_destination") {
            std::string host = body.value("host", std::string());
            int port = body.value("port", 0);
            if (host.empty()) return {false, "missing host"};
            if (port < 1 || port > 65535) return {false, "port out of range (1..65535)"};
            spectra::OscDestination d;
            d.id = spectra::new_id();
            d.name = body.value("name", std::string("Destination"));
            d.host = host;
            d.port = port;
            std::string id = d.id;
            engine.execute_command(std::make_unique<spectra::AddOscDestinationCommand>(std::move(d)));
            sync_osc(ctx);
            CommandResult r{true, {}};
            r.data = {{"destination_id", id}};
            return r;
        }
        if (cmd == "edit_osc_destination") {
            if (!body.contains("destination") || !body["destination"].is_object())
                return {false, "missing destination"};
            const auto& jd = body["destination"];
            spectra::OscDestination* cur = engine.show().find_osc_destination(jd.value("id", std::string()));
            if (!cur) return {false, "no such destination"};
            std::string host = jd.value("host", cur->host);
            int port = jd.value("port", cur->port);
            if (host.empty()) return {false, "missing host"};
            if (port < 1 || port > 65535) return {false, "port out of range (1..65535)"};
            spectra::OscDestination after = *cur;
            after.name = jd.value("name", after.name);
            after.host = host;
            after.port = port;
            engine.execute_command(
                std::make_unique<spectra::EditOscDestinationCommand>(*cur, std::move(after)));
            sync_osc(ctx);
            return {true, {}};
        }
        if (cmd == "remove_osc_destination") {
            std::string id = body.value("destination_id", std::string());
            if (id.empty()) return {false, "missing destination_id"};
            if (!engine.show().find_osc_destination(id)) return {false, "no such destination"};
            engine.execute_command(std::make_unique<spectra::RemoveOscDestinationCommand>(id));
            sync_osc(ctx);
            return {true, {}};
        }
        if (cmd == "add_http_destination") {
            std::string base = body.value("base_url", std::string());
            if (base.rfind("http://", 0) != 0 && base.rfind("https://", 0) != 0)
                return {false, "base_url must start with http:// or https://"};
            spectra::HttpDestination d;
            d.id = spectra::new_id();
            d.name = body.value("name", std::string("Destination"));
            d.base_url = base;
            for (const auto& jh : body.value("headers", nlohmann::json::array()))
                d.headers.push_back({jh.value("name", ""), jh.value("value", "")});
            std::string id = d.id;
            engine.execute_command(std::make_unique<spectra::AddHttpDestinationCommand>(std::move(d)));
            sync_http(ctx);
            CommandResult r{true, {}};
            r.data = {{"destination_id", id}};
            return r;
        }
        if (cmd == "edit_http_destination") {
            if (!body.contains("destination") || !body["destination"].is_object())
                return {false, "missing destination"};
            const auto& jd = body["destination"];
            spectra::HttpDestination* cur =
                engine.show().find_http_destination(jd.value("id", std::string()));
            if (!cur) return {false, "no such destination"};
            std::string base = jd.value("base_url", cur->base_url);
            if (base.rfind("http://", 0) != 0 && base.rfind("https://", 0) != 0)
                return {false, "base_url must start with http:// or https://"};
            spectra::HttpDestination after = *cur;
            after.name = jd.value("name", after.name);
            after.base_url = base;
            if (jd.contains("headers")) {
                after.headers.clear();
                for (const auto& jh : jd["headers"])
                    after.headers.push_back({jh.value("name", ""), jh.value("value", "")});
            }
            engine.execute_command(
                std::make_unique<spectra::EditHttpDestinationCommand>(*cur, std::move(after)));
            sync_http(ctx);
            return {true, {}};
        }
        if (cmd == "remove_http_destination") {
            std::string id = body.value("destination_id", std::string());
            if (id.empty()) return {false, "missing destination_id"};
            if (!engine.show().find_http_destination(id)) return {false, "no such destination"};
            engine.execute_command(std::make_unique<spectra::RemoveHttpDestinationCommand>(id));
            sync_http(ctx);
            return {true, {}};
        }
        if (cmd == "add_midi_destination") {
            spectra::MidiDestination d;
            d.id = spectra::new_id();
            d.name = body.value("name", std::string("Destination"));
            d.port_name = body.value("port_name", std::string());
            std::string id = d.id;
            engine.execute_command(std::make_unique<spectra::AddMidiDestinationCommand>(std::move(d)));
            sync_midi(ctx);
            CommandResult r{true, {}};
            r.data = {{"destination_id", id}};
            return r;
        }
        if (cmd == "edit_midi_destination") {
            if (!body.contains("destination") || !body["destination"].is_object())
                return {false, "missing destination"};
            const auto& jd = body["destination"];
            spectra::MidiDestination* cur = engine.show().find_midi_destination(jd.value("id", std::string()));
            if (!cur) return {false, "no such destination"};
            spectra::MidiDestination after = *cur;
            after.name = jd.value("name", after.name);
            after.port_name = jd.value("port_name", after.port_name);
            engine.execute_command(
                std::make_unique<spectra::EditMidiDestinationCommand>(*cur, std::move(after)));
            sync_midi(ctx);
            return {true, {}};
        }
        if (cmd == "remove_midi_destination") {
            std::string id = body.value("destination_id", std::string());
            if (id.empty()) return {false, "missing destination_id"};
            if (!engine.show().find_midi_destination(id)) return {false, "no such destination"};
            engine.execute_command(std::make_unique<spectra::RemoveMidiDestinationCommand>(id));
            sync_midi(ctx);
            return {true, {}};
        }
        if (cmd == "add_feedback") {
            spectra::FeedbackBinding f = feedback_from_body(body, spectra::new_id());
            if (f.state.kind.empty()) return {false, "missing state.kind"};
            std::string id = f.id;
            engine.execute_command(std::make_unique<spectra::AddFeedbackCommand>(std::move(f)));
            CommandResult r{true, {}};
            r.data = {{"feedback_id", id}};
            return r;
        }
        if (cmd == "edit_feedback") {
            if (!body.contains("feedback") || !body["feedback"].is_object())
                return {false, "missing feedback"};
            const auto& jf = body["feedback"];
            spectra::FeedbackBinding* cur = engine.show().find_feedback(jf.value("id", std::string()));
            if (!cur) return {false, "no such feedback"};
            spectra::FeedbackBinding after = feedback_from_body(jf, cur->id);
            engine.execute_command(std::make_unique<spectra::EditFeedbackCommand>(*cur, std::move(after)));
            return {true, {}};
        }
        if (cmd == "remove_feedback") {
            std::string id = body.value("feedback_id", std::string());
            if (id.empty()) return {false, "missing feedback_id"};
            if (!engine.show().find_feedback(id)) return {false, "no such feedback"};
            engine.execute_command(std::make_unique<spectra::RemoveFeedbackCommand>(id));
            return {true, {}};
        }
        if (cmd == "add_trigger") {
            spectra::TriggerBinding t = trigger_from_body(body);
            t.id = spectra::new_id();
            std::string id = t.id;
            engine.execute_command(std::make_unique<spectra::AddTriggerCommand>(std::move(t)));
            CommandResult r{true, {}};
            r.data = {{"trigger_id", id}};
            return r;
        }
        if (cmd == "edit_trigger") {
            if (!body.contains("trigger") || !body["trigger"].is_object())
                return {false, "missing trigger"};
            spectra::TriggerBinding after = trigger_from_body(body["trigger"]);
            spectra::TriggerBinding* cur = engine.show().find_trigger(after.id);
            if (!cur) return {false, "no such trigger"};
            engine.execute_command(
                std::make_unique<spectra::EditTriggerCommand>(*cur, std::move(after)));
            return {true, {}};
        }
        if (cmd == "remove_trigger") {
            std::string id = body.value("trigger_id", std::string());
            if (id.empty()) return {false, "missing trigger_id"};
            if (!engine.show().find_trigger(id)) return {false, "no such trigger"};
            engine.execute_command(std::make_unique<spectra::RemoveTriggerCommand>(id));
            return {true, {}};
        }
        if (cmd == "learn_start") {
            if (ctx.session) {
                ctx.session->learning = true;
                ctx.session->learn_seen = std::chrono::steady_clock::now();
                ctx.session->last_captured.reset();
            }
            return {true, {}};
        }
        if (cmd == "learn_stop") {
            if (ctx.session) ctx.session->learning = false;
            return {true, {}};
        }
        if (cmd == "learn_poll") {
            CommandResult r{true, {}};
            const auto now = std::chrono::steady_clock::now();
            const bool learning = ctx.session && ctx.session->learn_active(now);
            if (learning) ctx.session->learn_seen = now;
            if (ctx.session && ctx.session->last_captured) {
                const auto& s = ctx.session->last_captured->source;
                r.data = {{"captured", true},
                          {"source", {{"kind", s.kind}, {"channel", s.channel},
                                      {"number", s.number}, {"address", s.address}}}};
            } else {
                r.data = {{"captured", false}};
            }
            r.data["learning"] = learning;
            return r;
        }
        if (cmd == "add_list") {
            std::string id = spectra::new_id();
            std::string name = unique_list_name(engine.show());
            engine.execute_command(std::make_unique<spectra::AddListCommand>(id, name));
            CommandResult r{true, {}};
            r.data = {{"list_id", id}, {"name", name}};
            return r;
        }
        if (cmd == "rename_list") {
            std::string id = body.value("list_id", std::string());
            spectra::CueList* l = engine.show().find_list(id);
            if (!l) return {false, "no such list"};
            std::string name = body.value("name", l->name);
            engine.execute_command(
                std::make_unique<spectra::RenameListCommand>(id, l->name, name));
            return {true, {}};
        }
        if (cmd == "reorder_list") {
            std::string id = body.value("list_id", std::string());
            if (!engine.show().find_list(id)) return {false, "no such list"};
            std::size_t index = body.value("index", std::size_t{0});
            engine.execute_command(
                std::make_unique<spectra::ReorderListCommand>(id, index));
            return {true, {}};
        }
        if (cmd == "set_active_list") {
            std::string id = body.value("list_id", std::string());
            if (!engine.show().find_list(id)) return {false, "no such list"};
            engine.set_active_list(id);
            return {true, {}};
        }
        if (cmd == "remove_list") {
            std::string id = body.value("list_id", std::string());
            if (engine.show().lists.size() <= 1)
                return {false, "a show keeps at least one list"};
            spectra::CueList* l = engine.show().find_list(id);
            if (!l) return {false, "no such list"};
            std::vector<std::string> ids;
            collect_cue_ids(l->cues, ids);
            engine.execute_command(
                std::make_unique<spectra::RemoveListCommand>(id, std::move(ids)));
            return {true, {}};
        }
        if (cmd == "add_set") {
            std::string id = spectra::new_id();
            std::string name = unique_set_name(engine.show());
            engine.execute_command(std::make_unique<spectra::AddSetCommand>(id, name));
            CommandResult r{true, {}};
            r.data = {{"set_id", id}, {"name", name}};
            return r;
        }
        if (cmd == "rename_set") {
            std::string id = body.value("set_id", std::string());
            spectra::ButtonSet* s = engine.show().find_set(id);
            if (!s) return {false, "no such set"};
            std::string name = body.value("name", s->name);
            engine.execute_command(std::make_unique<spectra::RenameSetCommand>(id, s->name, name));
            return {true, {}};
        }
        if (cmd == "reorder_set") {
            std::string id = body.value("set_id", std::string());
            if (!engine.show().find_set(id)) return {false, "no such set"};
            std::size_t index = body.value("index", std::size_t{0});
            engine.execute_command(std::make_unique<spectra::ReorderSetCommand>(id, index));
            return {true, {}};
        }
        if (cmd == "set_active_set") {
            std::string id = body.value("set_id", std::string());
            if (!engine.show().find_set(id)) return {false, "no such set"};
            engine.set_active_set(id);
            return {true, {}};
        }
        if (cmd == "remove_set") {
            std::string id = body.value("set_id", std::string());
            if (engine.show().button_sets.size() <= 1)
                return {false, "a show keeps at least one set"};
            spectra::ButtonSet* s = engine.show().find_set(id);
            if (!s) return {false, "no such set"};
            std::vector<std::string> ids;
            for (const auto& slot : s->layout)
                if (slot.cue) { ids.push_back(slot.cue->id); collect_cue_ids(slot.cue->children, ids); }
            engine.execute_command(std::make_unique<spectra::RemoveSetCommand>(id, std::move(ids)));
            return {true, {}};
        }
        if (cmd == "set_bus_level") {
            if (!ctx.buses) return {false, "no bus manager"};
            std::string id = body.value("bus_id", std::string());
            std::optional<double> vol;
            std::optional<bool> mute;
            std::optional<double> balance;
            if (body.contains("volume")) vol = body["volume"].get<double>();
            if (body.contains("mute")) mute = body["mute"].get<bool>();
            if (body.contains("balance"))
                balance = std::clamp(body["balance"].get<double>(), -1.0, 1.0);
            if (!ctx.buses->set_level(id, vol, mute, balance)) return {false, "no such bus"};
            return {true, {}};
        }
        if (cmd == "set_button") {
            const std::string action = body.value("action", std::string());
            int page = body.value("page", 0), row = body.value("row", 0), col = body.value("col", 0);
            std::string set_id = body.value("set_id", engine.show().active_set_id);
            spectra::ButtonSet* set = engine.show().find_set(set_id);
            if (!set) return {false, "no such set"};
            std::vector<spectra::ButtonSlot> before = set->layout;
            std::vector<spectra::ButtonSlot> layout = before;   // mutated below
            auto at = [&](int p, int r, int c) -> spectra::ButtonSlot* {
                for (auto& s : layout)
                    if (s.page == p && s.row == r && s.col == c) return &s;
                return nullptr;
            };
            auto erase_at = [&](int p, int r, int c) {
                layout.erase(std::remove_if(layout.begin(), layout.end(),
                    [&](const spectra::ButtonSlot& s) {
                        return s.page == p && s.row == r && s.col == c; }),
                    layout.end());
            };
            std::string label = "Edit buttons";
            if (action == "assign_ref") {
                std::string cue_id = body.value("cue_id", std::string());
                if (cue_id.empty() || !engine.show().find_cue(cue_id))
                    return {false, "no such cue"};
                erase_at(page, row, col);
                spectra::ButtonSlot s; s.page = page; s.row = row; s.col = col; s.cue_ref = cue_id;
                layout.push_back(std::move(s)); label = "Assign button";
            } else if (action == "create") {
                std::string type = body.value("type", std::string());
                spectra::CueType* t = engine.registry().find(type);
                if (!t) return {false, "unknown cue-type: " + type};
                spectra::Cue c = spectra::Cue::make(next_auto_number(engine.show()).str(), type);
                c.params = t->default_params();
                erase_at(page, row, col);
                spectra::ButtonSlot s; s.page = page; s.row = row; s.col = col; s.cue = std::move(c);
                layout.push_back(std::move(s)); label = "Create button";
            } else if (action == "remove") {
                erase_at(page, row, col); label = "Remove button";
            } else if (action == "set_key") {
                spectra::ButtonSlot* s = at(page, row, col);
                if (!s) return {false, "no button at cell"};
                std::string key = body.value("key", std::string());
                if (!key.empty())
                    for (auto& other : layout)
                        if (&other != s && other.key == key) other.key.clear();
                s->key = key; label = "Set button key";
            } else if (action == "move") {
                int tp = body.value("to_page", 0), tr = body.value("to_row", 0), tc = body.value("to_col", 0);
                spectra::ButtonSlot* src = at(page, row, col);
                if (!src) return {false, "no button at cell"};
                spectra::ButtonSlot moved = *src;
                spectra::ButtonSlot* dst = at(tp, tr, tc);
                std::optional<spectra::ButtonSlot> swapped;
                if (dst) { swapped = *dst; swapped->page = page; swapped->row = row; swapped->col = col; }
                moved.page = tp; moved.row = tr; moved.col = tc;
                erase_at(page, row, col); erase_at(tp, tr, tc);
                layout.push_back(std::move(moved));
                if (swapped) layout.push_back(std::move(*swapped));
                label = "Move button";
            } else {
                return {false, "unknown action"};
            }
            engine.execute_command(std::make_unique<spectra::SetButtonCommand>(
                set_id, label, std::move(before), std::move(layout)));
            return {true, {}};
        }
        if (cmd == "set_button_grid") {
            std::string set_id = body.value("set_id", engine.show().active_set_id);
            spectra::ButtonSet* set = engine.show().find_set(set_id);
            if (!set) return {false, "no such set"};
            int rows = body.value("rows", set->rows);
            int cols = body.value("cols", set->cols);
            int pages = body.value("pages", set->pages);
            engine.execute_command(
                std::make_unique<spectra::SetButtonGridCommand>(set_id, rows, cols, pages));
            return {true, {}};
        }
        return {false, "unknown command"};
    } catch (const std::exception& ex) {
        return {false, ex.what()};   // no exception escapes the protocol layer (spec §5)
    } catch (...) {
        return {false, "unknown error"};
    }
}

CommandResult open_show_on_engine(BridgeContext& ctx, const std::filesystem::path& path,
                                  bool force, bool from_autosave,
                                  std::vector<spectra::RelinkEntry>* relinked) {
    if (ctx.engine.show_modified() && !force) return {false, "unsaved_changes"};
    auto res = spectra::load_show(from_autosave ? spectra::autosave_path(path) : path);
    if (!res.ok) return {false, res.error.empty() ? "load failed" : res.error};
    ctx.engine.load_show(std::move(res.show));
    sync_osc(ctx);   // the loaded show's OSC destinations reach the sender's map
    sync_midi(ctx);  // and the MIDI destinations reach the MIDI sender's map
    sync_http(ctx);  // and the HTTP destinations reach the HTTP sender's map
    if (ctx.session) ctx.session->show_path = path;   // the real path, not the autosave
    if (from_autosave || !res.relinked.empty())
        ctx.engine.mark_external_dirty();   // differs from the saved file
    if (relinked) *relinked = std::move(res.relinked);
    if (auto* list = ctx.engine.show().active_list())
        if (!list->cues.empty()) ctx.engine.select(list->cues.front().id);
    return {true, {}};
}

CommandResult save_show_on_engine(BridgeContext& ctx,
                                  std::optional<std::filesystem::path> path) {
    std::filesystem::path target;
    if (path && !path->empty()) target = *path;
    else if (ctx.session && !ctx.session->show_path.empty()) target = ctx.session->show_path;
    else return {false, "need_path"};
    // Bus faders live natively in OBS; the show learns them at save time.
    if (ctx.buses) ctx.buses->sync_native_to_show(ctx.engine.show());
    if (!spectra::save_show(ctx.engine.show(), target))
        return {false, "save failed: " + target.string()};
    if (ctx.session) ctx.session->show_path = target;
    ctx.engine.mark_show_saved();
    CommandResult r{true, {}};
    r.data = {{"path", target.string()}};
    return r;
}

void autosave_on_engine(BridgeContext& ctx) {
    if (!ctx.session || ctx.session->show_path.empty()) return;
    if (!ctx.engine.show_modified()) return;
    if (ctx.buses) ctx.buses->sync_native_to_show(ctx.engine.show());
    spectra::autosave_show(ctx.engine.show(), ctx.session->show_path);
}

nlohmann::json result_json(const CommandResult& r) {
    // `data` rides on failures too: a refusal that asks the caller for something
    // has to hand back what the caller needs in order to answer.
    nlohmann::json j = {{"ok", r.ok}};
    if (!r.ok) j["error"] = r.error;
    if (!r.data.is_null()) j["data"] = r.data;
    return j;
}

}  // namespace spectra::host
