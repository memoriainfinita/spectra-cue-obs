// SPDX-License-Identifier: GPL-3.0
#include <spectra/show_io.h>

#include <spectra/curve.h>

namespace spectra {
namespace {

const char* next_action_name(NextAction a) {
    switch (a) {
    case NextAction::do_nothing: return "do_nothing";
    case NextAction::trigger_after_postwait: return "trigger_after_postwait";
    case NextAction::trigger_after_end: return "trigger_after_end";
    case NextAction::select_after_postwait: return "select_after_postwait";
    case NextAction::select_after_end: return "select_after_end";
    }
    return "do_nothing";
}

NextAction next_action_from(const std::string& s) {
    if (s == "trigger_after_postwait") return NextAction::trigger_after_postwait;
    if (s == "trigger_after_end") return NextAction::trigger_after_end;
    if (s == "select_after_postwait") return NextAction::select_after_postwait;
    if (s == "select_after_end") return NextAction::select_after_end;
    return NextAction::do_nothing;
}

const char* retrigger_name(RetriggerPolicy p) {
    switch (p) {
    case RetriggerPolicy::restart: return "restart";
    case RetriggerPolicy::new_instance: return "new_instance";
    case RetriggerPolicy::ignore: return "ignore";
    }
    return "restart";
}

RetriggerPolicy retrigger_from(const std::string& s) {
    if (s == "new_instance") return RetriggerPolicy::new_instance;
    if (s == "ignore") return RetriggerPolicy::ignore;
    return RetriggerPolicy::restart;
}

const char* group_mode_name(GroupMode m) {
    switch (m) {
    case GroupMode::none: return "none";
    case GroupMode::timeline: return "timeline";
    case GroupMode::start_first_enter: return "start_first_enter";
    case GroupMode::start_first_exit: return "start_first_exit";
    case GroupMode::playlist: return "playlist";
    }
    return "none";
}

GroupMode group_mode_from(const std::string& s) {
    if (s == "timeline") return GroupMode::timeline;
    if (s == "start_first_enter") return GroupMode::start_first_enter;
    if (s == "start_first_exit") return GroupMode::start_first_exit;
    if (s == "playlist") return GroupMode::playlist;
    return GroupMode::none;
}

nlohmann::json fade_to_json(const FadeSpec& f) {
    return {{"duration_ms", f.duration.count()}, {"curve", curve_to_json(f.curve)}};
}

FadeSpec fade_from_json(const nlohmann::json& j) {
    FadeSpec f;
    f.duration = Ms{j.value("duration_ms", 0)};
    if (j.contains("curve")) f.curve = curve_from_json(j["curve"]);
    return f;
}

nlohmann::json cue_to_json(const Cue& c) {
    nlohmann::json j;
    j["id"] = c.id;
    j["number"] = c.number.str();
    j["name"] = c.name;
    j["notes"] = c.notes;
    j["color"] = c.color;
    j["type"] = c.type;
    j["target"] = c.target;
    j["pre_wait_ms"] = c.pre_wait.count();
    if (c.duration_override) j["duration_ms"] = c.duration_override->count();
    j["post_wait_ms"] = c.post_wait.count();
    j["next_action"] = next_action_name(c.next_action);
    j["retrigger"] = retrigger_name(c.retrigger);
    j["armed"] = c.armed;
    if (c.fade_in) j["fade_in"] = fade_to_json(*c.fade_in);
    if (c.fade_out) j["fade_out"] = fade_to_json(*c.fade_out);
    j["group_mode"] = group_mode_name(c.group_mode);
    j["children"] = nlohmann::json::array();
    for (const Cue& child : c.children) j["children"].push_back(cue_to_json(child));
    j["params"] = c.params;
    return j;
}

Cue cue_from_json(const nlohmann::json& j) {
    Cue c;
    c.id = j.value("id", new_id());
    if (auto n = CueNumber::parse(j.value("number", "0"))) c.number = *n;
    c.name = j.value("name", "");
    c.notes = j.value("notes", "");
    c.color = j.value("color", 0u);
    c.type = j.value("type", "");
    c.target = j.value("target", "");
    c.pre_wait = Ms{j.value("pre_wait_ms", 0)};
    if (j.contains("duration_ms")) c.duration_override = Ms{j["duration_ms"].get<int64_t>()};
    c.post_wait = Ms{j.value("post_wait_ms", 0)};
    c.next_action = next_action_from(j.value("next_action", "do_nothing"));
    c.retrigger = retrigger_from(j.value("retrigger", "restart"));
    c.armed = j.value("armed", true);
    if (j.contains("fade_in")) c.fade_in = fade_from_json(j["fade_in"]);
    if (j.contains("fade_out")) c.fade_out = fade_from_json(j["fade_out"]);
    c.group_mode = group_mode_from(j.value("group_mode", "none"));
    for (const auto& child : j.value("children", nlohmann::json::array()))
        c.children.push_back(cue_from_json(child));
    c.params = j.value("params", nlohmann::json::object());
    return c;
}

nlohmann::json migrate(nlohmann::json j) {
    int v = j.value("format_version", 1);
    if (v > kShowFormatVersion)
        throw std::runtime_error("show file format_version " + std::to_string(v) +
                                 " is newer than this build supports (" +
                                 std::to_string(kShowFormatVersion) + ")");
    // Future migrations chain here: while (v < kShowFormatVersion) { ...; ++v; }
    j["format_version"] = kShowFormatVersion;
    return j;
}

}  // namespace

nlohmann::json show_to_json(const Show& show) {
    nlohmann::json j;
    j["format_version"] = kShowFormatVersion;
    j["name"] = show.name;
    j["active_list_id"] = show.active_list_id;
    j["lists"] = nlohmann::json::array();
    for (const CueList& l : show.lists) {
        nlohmann::json jl;
        jl["id"] = l.id;
        jl["name"] = l.name;
        jl["cues"] = nlohmann::json::array();
        for (const Cue& c : l.cues) jl["cues"].push_back(cue_to_json(c));
        jl["cart_layout"] = nlohmann::json::array();
        for (const CartSlot& s : l.cart_layout)
            jl["cart_layout"].push_back(
                {{"page", s.page}, {"row", s.row}, {"col", s.col}, {"cue_id", s.cue_id}});
        j["lists"].push_back(jl);
        // playhead_cue_id intentionally not serialized
    }
    return j;
}

ShowParseResult show_from_json(nlohmann::json j) {
    ShowParseResult result;
    try {
        j = migrate(std::move(j));
        Show s;
        s.format_version = kShowFormatVersion;
        s.name = j.value("name", "");
        s.active_list_id = j.value("active_list_id", "");
        for (const auto& jl : j.value("lists", nlohmann::json::array())) {
            CueList l;
            l.id = jl.value("id", new_id());
            l.name = jl.value("name", "");
            for (const auto& jc : jl.value("cues", nlohmann::json::array()))
                l.cues.push_back(cue_from_json(jc));
            for (const auto& js : jl.value("cart_layout", nlohmann::json::array()))
                l.cart_layout.push_back({js.value("page", 0), js.value("row", 0),
                                         js.value("col", 0), js.value("cue_id", "")});
            s.lists.push_back(std::move(l));
        }
        result.show = std::move(s);
        result.ok = true;
    } catch (const std::exception& ex) {
        result.error = ex.what();
    } catch (...) {
        result.error = "unknown error parsing show json";
    }
    return result;
}

}  // namespace spectra
