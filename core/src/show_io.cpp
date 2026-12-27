// SPDX-License-Identifier: GPL-3.0
#include <spectra/show_io.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <optional>

#include <spectra/curve.h>

namespace spectra {
namespace fs = std::filesystem;
namespace {

const char* next_action_name(NextAction a) {
    switch (a) {
    case NextAction::do_nothing: return "do_nothing";
    case NextAction::trigger_after_postwait: return "trigger_after_postwait";
    case NextAction::trigger_after_end: return "trigger_after_end";
    }
    return "do_nothing";
}

NextAction next_action_from(const std::string& s) {
    if (s == "trigger_after_postwait") return NextAction::trigger_after_postwait;
    if (s == "trigger_after_end") return NextAction::trigger_after_end;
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

nlohmann::json bus_to_json(const Bus& b) {
    return {{"id", b.id}, {"name", b.name}, {"volume", b.volume},
            {"mute", b.mute}, {"balance", b.balance}, {"routing", b.routing}};
}

Bus bus_from_json(const nlohmann::json& j) {
    Bus b;
    b.id = j.value("id", new_id());
    b.name = j.value("name", "");
    b.volume = j.value("volume", 1.0);
    b.mute = j.value("mute", false);
    b.balance = j.value("balance", 0.0);
    b.routing = j.value("routing", nlohmann::json::object());
    return b;
}

nlohmann::json osc_dest_to_json(const OscDestination& d) {
    return {{"id", d.id}, {"name", d.name}, {"host", d.host}, {"port", d.port}};
}

nlohmann::json midi_dest_to_json(const MidiDestination& d) {
    return {{"id", d.id}, {"name", d.name}, {"port_name", d.port_name}};
}

MidiDestination midi_dest_from_json(const nlohmann::json& j) {
    MidiDestination d;
    d.id = j.value("id", new_id());
    d.name = j.value("name", "");
    d.port_name = j.value("port_name", "");
    return d;
}

OscDestination osc_dest_from_json(const nlohmann::json& j) {
    OscDestination d;
    d.id = j.value("id", new_id());
    d.name = j.value("name", "");
    d.host = j.value("host", "");
    d.port = j.value("port", 0);
    return d;
}

nlohmann::json http_dest_to_json(const HttpDestination& d) {
    nlohmann::json headers = nlohmann::json::array();
    for (const HttpHeader& h : d.headers)
        headers.push_back({{"name", h.name}, {"value", h.value}});
    return {{"id", d.id}, {"name", d.name}, {"base_url", d.base_url}, {"headers", headers}};
}

HttpDestination http_dest_from_json(const nlohmann::json& j) {
    HttpDestination d;
    d.id = j.value("id", new_id());
    d.name = j.value("name", "");
    d.base_url = j.value("base_url", "");
    for (const auto& jh : j.value("headers", nlohmann::json::array()))
        d.headers.push_back({jh.value("name", ""), jh.value("value", "")});
    return d;
}

nlohmann::json trigger_to_json(const TriggerBinding& t) {
    return {
        {"id", t.id},
        {"enabled", t.enabled},
        {"source", {{"kind", t.source.kind}, {"channel", t.source.channel},
                    {"number", t.source.number}, {"address", t.source.address}}},
        {"action", {{"kind", t.action.kind}, {"params", t.action.params}}},
    };
}

TriggerBinding trigger_from_json(const nlohmann::json& j) {
    TriggerBinding t;
    t.id = j.value("id", new_id());
    t.enabled = j.value("enabled", true);
    const auto& js = j.value("source", nlohmann::json::object());
    t.source.kind = js.value("kind", "");
    t.source.channel = js.value("channel", 0);
    t.source.number = js.value("number", 0);
    t.source.address = js.value("address", "");
    const auto& ja = j.value("action", nlohmann::json::object());
    t.action.kind = ja.value("kind", "");
    t.action.params = ja.value("params", nlohmann::json::object());
    return t;
}

nlohmann::json feedback_to_json(const FeedbackBinding& f) {
    return {
        {"id", f.id},
        {"enabled", f.enabled},
        {"state", {{"kind", f.state.kind}, {"params", f.state.params}}},
        {"output", {{"destination", f.output.destination}, {"type", f.output.type},
                    {"channel", f.output.channel}, {"number", f.output.number},
                    {"on_value", f.output.on_value}, {"off_value", f.output.off_value}}},
    };
}

FeedbackBinding feedback_from_json(const nlohmann::json& j) {
    FeedbackBinding f;
    f.id = j.value("id", new_id());
    f.enabled = j.value("enabled", true);
    const auto& st = j.value("state", nlohmann::json::object());
    f.state.kind = st.value("kind", "");
    f.state.params = st.value("params", nlohmann::json::object());
    const auto& o = j.value("output", nlohmann::json::object());
    f.output.destination = o.value("destination", "");
    f.output.type = o.value("type", "note_on");
    f.output.channel = o.value("channel", 1);
    f.output.number = o.value("number", 0);
    f.output.on_value = o.value("on_value", 127);
    f.output.off_value = o.value("off_value", 0);
    return f;
}

nlohmann::json migrate(nlohmann::json j) {
    int v = j.value("format_version", 1);
    if (v > kShowFormatVersion)
        throw std::runtime_error("show file format_version " + std::to_string(v) +
                                 " is newer than this build supports (" +
                                 std::to_string(kShowFormatVersion) + ")");
    if (v < 2) {
        // v1 -> v2: buses arrive. Structural only: cue params migrate lazily
        // in each cue-type's parser (the core never interprets params).
        if (!j.contains("buses")) j["buses"] = nlohmann::json::array({bus_to_json(Bus::main())});
        v = 2;
    }
    j["format_version"] = kShowFormatVersion;
    return j;
}

bool is_path_like(const std::string& target) {
    // Cue ids ("cue-42") never contain separators or drive colons.
    return target.find('/') != std::string::npos ||
           target.find('\\') != std::string::npos ||
           target.find(':') != std::string::npos;
}

// Every cue that carries media, wherever it lives: list cues with their groups,
// and the cues an Action Button owns. A button's own cue is not in any list, so
// walking show.lists alone leaves its media absolute and the show unportable.
void for_each_cue_deep(Show& show, const std::function<void(Cue&)>& fn) {
    std::function<void(std::vector<Cue>&)> walk = [&](std::vector<Cue>& cues) {
        for (Cue& c : cues) { fn(c); walk(c.children); }
    };
    for (CueList& l : show.lists) walk(l.cues);
    for (ButtonSet& set : show.button_sets)
        for (ButtonSlot& s : set.layout)
            if (s.cue) { fn(*s.cue); walk(s.cue->children); }
}

void relativize_media(Cue& c, const fs::path& dir) {
    if (!is_path_like(c.target)) return;
    fs::path t(c.target);
    std::error_code ec;
    if (t.is_absolute()) {
        fs::path rel = fs::relative(t, dir, ec);
        if (!ec && !rel.empty() && rel.native()[0] != '.')
            c.target = rel.generic_string();
    }
}

void resolve_media(Cue& c, const fs::path& dir) {
    if (!is_path_like(c.target)) return;
    fs::path t(c.target);
    std::error_code ec;
    if (t.is_relative() && fs::exists(dir / t, ec))
        c.target = (dir / t).lexically_normal().string();
}

namespace {

// Shallowest match wins; alphabetical (generic string) breaks depth ties.
std::optional<fs::path> find_by_filename(const fs::path& root, const fs::path& filename) {
    std::optional<fs::path> best;
    int best_depth = 0;
    std::error_code ec;
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
    for (fs::recursive_directory_iterator end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec) || it->path().filename() != filename) continue;
        int depth = it.depth();
        if (!best || depth < best_depth ||
            (depth == best_depth && it->path().generic_string() < best->generic_string())) {
            best = it->path();
            best_depth = depth;
        }
    }
    return best;
}

void relink_missing_media(Cue& c, const fs::path& dir, std::vector<RelinkEntry>& out) {
    if (!is_path_like(c.target)) return;
    fs::path t(c.target);
    std::error_code ec;
    if (fs::exists(t.is_absolute() ? t : dir / t, ec) || !t.has_filename()) return;
    if (auto found = find_by_filename(dir, t.filename())) {
        std::string fixed = found->lexically_normal().string();
        out.push_back({c.id, c.target, fixed});
        c.target = std::move(fixed);
    }
}

}  // namespace

bool write_atomic(const nlohmann::json& j, const fs::path& path) {
    fs::path tmp(path.string() + ".tmp");
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << j.dump(2);
        if (!out.good()) return false;
    }
    std::error_code ec;
    if (fs::exists(path, ec)) {
        fs::copy_file(path, fs::path(path.string() + ".bak"),
                      fs::copy_options::overwrite_existing, ec);
        // A failed backup must not block the save.
    }
    fs::rename(tmp, path, ec);
    return !ec;
}

}  // namespace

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
    if (c.choke_group != 0) j["choke_group"] = c.choke_group;
    if (c.playlist_repeat) j["playlist_repeat"] = true;
    if (c.playlist_shuffle) j["playlist_shuffle"] = true;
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
    c.choke_group = j.value("choke_group", 0);
    c.playlist_repeat = j.value("playlist_repeat", false);
    c.playlist_shuffle = j.value("playlist_shuffle", false);
    for (const auto& child : j.value("children", nlohmann::json::array()))
        c.children.push_back(cue_from_json(child));
    c.params = j.value("params", nlohmann::json::object());
    return c;
}

bool is_media_cue(const Cue& c) { return c.type == "audio" || c.type == "video"; }

void duration_to_media_out(Cue& c) {
    if (is_media_cue(c) && c.duration_override) {
        // The duration runs on the timeline and the out-point on the file, so
        // the speed stands between the two.
        double rate = c.params.value("rate", 1.0);
        if (rate <= 0.0) rate = 1.0;
        if (c.duration_override->count() > 0)
            c.params["media_out_ms"] =
                c.params.value("media_in_ms", std::int64_t{0}) +
                static_cast<std::int64_t>(std::llround(c.duration_override->count() * rate));
        c.duration_override.reset();
    }
    for (Cue& child : c.children) duration_to_media_out(child);
}

namespace {

// Schema migration: media cues stored their out-point as the duration override.
// Only on opening a file. An out-point already there wins over the leftover
// duration, which is right for an old show and would drop an edit.
void migrate_media_out(Cue& c) {
    if (is_media_cue(c) && c.params.contains("media_out_ms")) c.duration_override.reset();
    for (Cue& child : c.children) migrate_media_out(child);
}
Cue cue_from_file(const nlohmann::json& j) {
    Cue c = cue_from_json(j);
    migrate_media_out(c);
    duration_to_media_out(c);
    return c;
}

nlohmann::json slot_to_json(const ButtonSlot& s) {
    nlohmann::json js = {{"page", s.page}, {"row", s.row}, {"col", s.col}, {"key", s.key}};
    if (!s.cue_ref.empty()) js["cue_ref"] = s.cue_ref;
    else if (s.cue) js["cue"] = cue_to_json(*s.cue);
    return js;
}

ButtonSlot slot_from_json(const nlohmann::json& js) {
    ButtonSlot slot;
    slot.page = js.value("page", 0);
    slot.row = js.value("row", 0);
    slot.col = js.value("col", 0);
    slot.key = js.value("key", "");
    slot.cue_ref = js.value("cue_ref", "");
    if (js.contains("cue")) slot.cue = cue_from_file(js["cue"]);
    return slot;
}

}  // namespace

nlohmann::json show_to_json(const Show& show) {
    nlohmann::json j;
    j["format_version"] = kShowFormatVersion;
    j["name"] = show.name;
    j["active_list_id"] = show.active_list_id;
    j["buses"] = nlohmann::json::array();
    for (const Bus& b : show.buses) j["buses"].push_back(bus_to_json(b));
    j["osc_destinations"] = nlohmann::json::array();
    for (const OscDestination& d : show.osc_destinations) j["osc_destinations"].push_back(osc_dest_to_json(d));
    j["midi_destinations"] = nlohmann::json::array();
    for (const MidiDestination& d : show.midi_destinations) j["midi_destinations"].push_back(midi_dest_to_json(d));
    j["http_destinations"] = nlohmann::json::array();
    for (const HttpDestination& d : show.http_destinations) j["http_destinations"].push_back(http_dest_to_json(d));
    j["triggers"] = nlohmann::json::array();
    for (const TriggerBinding& t : show.triggers) j["triggers"].push_back(trigger_to_json(t));
    j["feedback"] = nlohmann::json::array();
    for (const FeedbackBinding& f : show.feedback) j["feedback"].push_back(feedback_to_json(f));
    j["lists"] = nlohmann::json::array();
    for (const CueList& l : show.lists) {
        nlohmann::json jl;
        jl["id"] = l.id;
        jl["name"] = l.name;
        jl["cues"] = nlohmann::json::array();
        for (const Cue& c : l.cues) jl["cues"].push_back(cue_to_json(c));
        j["lists"].push_back(jl);
        // playhead_cue_id intentionally not serialized
    }
    j["active_set_id"] = show.active_set_id;
    j["button_sets"] = nlohmann::json::array();
    for (const ButtonSet& set : show.button_sets) {
        nlohmann::json js = {{"id", set.id}, {"name", set.name},
                             {"rows", set.rows}, {"cols", set.cols}, {"pages", set.pages}};
        js["layout"] = nlohmann::json::array();
        for (const ButtonSlot& s : set.layout) js["layout"].push_back(slot_to_json(s));
        j["button_sets"].push_back(std::move(js));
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
                l.cues.push_back(cue_from_file(jc));
            s.lists.push_back(std::move(l));
        }
        if (j.contains("button_sets") && j["button_sets"].is_array()) {
            for (const auto& js : j["button_sets"]) {
                ButtonSet set;
                set.id = js.value("id", new_id());
                set.name = js.value("name", "");
                set.rows = js.value("rows", 4);
                set.cols = js.value("cols", 6);
                set.pages = js.value("pages", 1);
                for (const auto& jslot : js.value("layout", nlohmann::json::array()))
                    set.layout.push_back(slot_from_json(jslot));
                s.button_sets.push_back(std::move(set));
            }
        } else {
            // Legacy flat grid: fold it into a single default set.
            ButtonSet set;
            set.id = new_id();
            set.name = "Set 1";
            set.rows = j.value("button_rows", 4);
            set.cols = j.value("button_cols", 6);
            set.pages = j.value("button_pages", 1);
            for (const auto& jslot : j.value("button_layout", nlohmann::json::array()))
                set.layout.push_back(slot_from_json(jslot));
            s.button_sets.push_back(std::move(set));
        }
        s.active_set_id = j.value("active_set_id", "");
        if (!s.find_set(s.active_set_id) && !s.button_sets.empty())
            s.active_set_id = s.button_sets.front().id;
        for (const auto& jb : j.value("buses", nlohmann::json::array()))
            s.buses.push_back(bus_from_json(jb));
        if (s.buses.empty()) s.buses.push_back(Bus::main());  // every show has a default bus
        for (const auto& jd : j.value("osc_destinations", nlohmann::json::array()))
            s.osc_destinations.push_back(osc_dest_from_json(jd));
        for (const auto& jd : j.value("midi_destinations", nlohmann::json::array()))
            s.midi_destinations.push_back(midi_dest_from_json(jd));
        for (const auto& jd : j.value("http_destinations", nlohmann::json::array()))
            s.http_destinations.push_back(http_dest_from_json(jd));
        for (const auto& jt : j.value("triggers", nlohmann::json::array()))
            s.triggers.push_back(trigger_from_json(jt));
        for (const auto& jf : j.value("feedback", nlohmann::json::array()))
            s.feedback.push_back(feedback_from_json(jf));
        result.show = std::move(s);
        result.ok = true;
    } catch (const std::exception& ex) {
        result.error = ex.what();
    } catch (...) {
        result.error = "unknown error parsing show json";
    }
    return result;
}

bool save_show(const Show& show, const fs::path& path) {
    Show copy = show;
    for_each_cue_deep(copy, [&](Cue& c) { relativize_media(c, path.parent_path()); });
    if (!write_atomic(show_to_json(copy), path)) return false;
    std::error_code ec;
    fs::remove(autosave_path(path), ec);  // saved state supersedes the autosave
    return true;
}

LoadResult load_show(const fs::path& path) {
    LoadResult result;
    std::error_code ec;
    if (!fs::exists(path, ec)) {
        result.error = "file not found: " + path.string();
        return result;
    }
    std::ifstream in(path);
    nlohmann::json j = nlohmann::json::parse(in, nullptr, /*allow_exceptions=*/false);
    if (j.is_discarded()) {
        result.error = "invalid json: " + path.string();
        return result;
    }
    ShowParseResult parsed = show_from_json(std::move(j));
    if (!parsed.ok) {
        result.error = parsed.error;
        return result;
    }
    result.show = std::move(parsed.show);
    for_each_cue_deep(result.show, [&](Cue& c) {
        resolve_media(c, path.parent_path());
        relink_missing_media(c, path.parent_path(), result.relinked);
    });
    result.ok = true;
    return result;
}

fs::path autosave_path(const fs::path& show_path) {
    return fs::path(show_path.string() + ".autosave");
}

bool autosave_show(const Show& show, const fs::path& show_path) {
    Show copy = show;
    for_each_cue_deep(copy, [&](Cue& c) { relativize_media(c, show_path.parent_path()); });
    fs::path ap = autosave_path(show_path);
    fs::path tmp(ap.string() + ".tmp");
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << show_to_json(copy).dump(2);
        if (!out.good()) return false;
    }
    std::error_code ec;
    fs::rename(tmp, ap, ec);
    return !ec;
}

bool has_newer_autosave(const fs::path& show_path) {
    std::error_code ec;
    fs::path ap = autosave_path(show_path);
    if (!fs::exists(ap, ec)) return false;
    if (!fs::exists(show_path, ec)) return true;
    return fs::last_write_time(ap, ec) > fs::last_write_time(show_path, ec);
}

}  // namespace spectra
