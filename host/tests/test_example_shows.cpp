// SPDX-License-Identifier: GPL-3.0
// Guards the generated example shows (examples/shows/). They are committed
// artifacts of host/tools/make_example_shows.cpp: if the format moves and they
// are not regenerated, this is what says so.
//
// What these tests cannot reach: cue params are opaque to the core, so a param
// written under the wrong key is invisible here. It falls back to a default in
// silence rather than failing. Walking the tour in OBS is the only check for
// that, and the plan's last task is exactly that walk.
#include <catch2/catch_amalgamated.hpp>
#include <spectra/show_io.h>
#include <spectra_host/audio_params.h>

#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

#ifndef SPECTRA_EXAMPLE_SHOWS_DIR
#define SPECTRA_EXAMPLE_SHOWS_DIR ""
#endif

using namespace spectra;
using namespace spectra::host;

namespace {
std::filesystem::path shows_dir() {
    return std::filesystem::path(SPECTRA_EXAMPLE_SHOWS_DIR);
}
}  // namespace

TEST_CASE("the tour show parses and its media resolves") {
    const auto path = shows_dir() / "01-tour.spectra";
    REQUIRE(std::filesystem::exists(path));

    auto res = load_show(path);
    REQUIRE(res.ok);
    REQUIRE(res.show.format_version == kShowFormatVersion);
    REQUIRE_FALSE(res.show.lists.empty());
    REQUIRE_FALSE(res.show.lists[0].cues.empty());

    // resolve_media only rewrites when the file is actually there, so an
    // existing absolute target is the proof that the relative path resolved.
    const Cue& first = res.show.lists[0].cues[0];
    REQUIRE(first.type == "audio");
    REQUIRE(std::filesystem::exists(first.target));
}

namespace {
const Cue* find_by_id(const std::vector<Cue>& cues, const std::string& id) {
    for (const Cue& c : cues)
        if (c.id == id) return &c;
    return nullptr;
}
}  // namespace

// No commas in TEST_CASE names anywhere in this file: Catch2 reads one as a
// filter separator and answers "No test cases matched" for each half, which
// looks exactly like a test that vanished.
TEST_CASE("the tour covers playback timing fades loop and automation") {
    auto res = load_show(shows_dir() / "01-tour.spectra");
    REQUIRE(res.ok);
    const auto& cues = res.show.lists[0].cues;

    const Cue* fade = find_by_id(cues, "tour-audio-fade");
    REQUIRE(fade != nullptr);
    REQUIRE(fade->fade_in.has_value());
    REQUIRE(fade->fade_out.has_value());
    REQUIRE(fade->fade_in->duration.count() == 2000);
    REQUIRE(fade->fade_in->curve.shape == Curve::Shape::s_curve);
    REQUIRE(fade->fade_out->curve.shape == Curve::Shape::ease_out);

    const Cue* loop = find_by_id(cues, "tour-audio-loop");
    REQUIRE(loop != nullptr);
    REQUIRE(loop->params.value("loop", false));
    REQUIRE(loop->params.value("loop_count", 0) == 3);

    // Asserted through the real parser, not by counting entries in the file:
    // points are opaque to the core, so a lane written in the wrong shape
    // would still be present and still be empty. audio_params_from_cue is
    // what the cue itself uses.
    AudioParams p = audio_params_from_cue(*loop);
    REQUIRE(p.automation.size() == 2);
    for (const auto& lane : p.automation) {
        REQUIRE((lane.target == "volume" || lane.target == "pan"));
        REQUIRE(lane.points.size() == 2);
    }
    REQUIRE(p.loop_start.has_value());
    REQUIRE(p.loop_end.has_value());
    REQUIRE(p.media_out.has_value());

    const Cue* vid = find_by_id(cues, "tour-video-geom");
    REQUIRE(vid != nullptr);
    REQUIRE(vid->type == "video");
    REQUIRE(vid->params.contains("corners"));          // warp
    REQUIRE(vid->params["corners"].size() == 4);
    REQUIRE(vid->params.value("anchor", std::string()) == "center");

    const Cue* img = find_by_id(cues, "tour-image-hold");
    REQUIRE(img != nullptr);
    REQUIRE(img->duration_override.has_value());

    // Timing: one cue waits before, one follows straight on.
    bool has_pre = false, has_follow = false;
    for (const Cue& c : cues) {
        if (c.pre_wait.count() > 0) has_pre = true;
        if (c.next_action == NextAction::trigger_after_end) has_follow = true;
    }
    REQUIRE(has_pre);
    REQUIRE(has_follow);

    for (const Cue& c : cues)
        if (c.type == "audio" || c.type == "video" || c.type == "image")
            REQUIRE(std::filesystem::exists(c.target));
}

TEST_CASE("the tour covers groups control cues and per-cue policies") {
    auto res = load_show(shows_dir() / "01-tour.spectra");
    REQUIRE(res.ok);
    const auto& cues = res.show.lists[0].cues;

    std::set<int> modes;
    bool playlist_flags = false;
    for (const Cue& c : cues) {
        if (c.group_mode == GroupMode::none) continue;
        modes.insert(static_cast<int>(c.group_mode));
        REQUIRE_FALSE(c.children.empty());
        if (c.playlist_repeat && c.playlist_shuffle) playlist_flags = true;
    }
    REQUIRE(modes.size() == 4);       // all four group modes appear
    REQUIRE(playlist_flags);

    // Every control cue points at a cue that exists in this show. This is the
    // check that catches a mistyped id; the engine uses the same rule
    // (core/src/engine.cpp:1042).
    int control_cues = 0;
    for (const Cue& c : cues) {
        if (c.type != "control") continue;
        ++control_cues;
        REQUIRE(res.show.find_cue(c.target) != nullptr);
    }
    REQUIRE(control_cues >= 2);

    // The fade length lives in duration_override, not in a param: begin_control
    // reads cue.duration_override (core/src/engine.cpp:431). A fade cue without
    // it snaps instead of fading, while its name promises seconds.
    const Cue* fade_cue = find_by_id(cues, "tour-control-fade");
    REQUIRE(fade_cue != nullptr);
    REQUIRE(fade_cue->duration_override.has_value());
    REQUIRE(fade_cue->duration_override->count() == 3000);
    REQUIRE(fade_cue->params.value("stop_target", false));   // engine default is false

    bool has_new_instance = false, has_ignore = false, has_disarmed = false;
    bool has_colour = false, has_choke = false;
    for (const Cue& c : cues) {
        if (c.retrigger == RetriggerPolicy::new_instance) has_new_instance = true;
        if (c.retrigger == RetriggerPolicy::ignore) has_ignore = true;
        if (!c.armed) has_disarmed = true;
        if (c.color != 0) has_colour = true;
        if (c.choke_group > 0) has_choke = true;
    }
    REQUIRE(has_new_instance);
    REQUIRE(has_ignore);
    REQUIRE(has_disarmed);
    REQUIRE(has_colour);
    REQUIRE(has_choke);
}

TEST_CASE("the tour covers buses sends buttons and a second list") {
    auto res = load_show(shows_dir() / "01-tour.spectra");
    REQUIRE(res.ok);

    // Three buses, and the monitor one carries routing or it does nothing
    // (host/src/bus_manager.cpp:50-55).
    REQUIRE(res.show.buses.size() == 3);
    const Bus* monitor = nullptr;
    for (const Bus& b : res.show.buses)
        if (b.name == "Monitor") monitor = &b;
    REQUIRE(monitor != nullptr);
    REQUIRE(monitor->routing.contains("monitoring"));

    // Every send names a bus that exists.
    bool multi_send = false;
    res.show.for_each_cue([&](const Cue& c) {
        auto it = c.params.find("sends");
        if (it == c.params.end() || !it->is_array()) return;
        if (it->size() > 1) multi_send = true;
        for (const auto& snd : *it) {
            const std::string bus = snd.value("bus", std::string());
            REQUIRE(res.show.find_bus(bus) != nullptr);
        }
    });
    REQUIRE(multi_send);

    REQUIRE(res.show.lists.size() == 2);
    REQUIRE_FALSE(res.show.active_list_id.empty());

    REQUIRE(res.show.button_sets.size() == 1);
    const ButtonSet& set = res.show.button_sets[0];
    REQUIRE(res.show.active_set_id == set.id);
    REQUIRE(set.layout.size() == 2);

    const ButtonSlot* owned = nullptr;
    const ButtonSlot* ref = nullptr;
    for (const ButtonSlot& slot : set.layout) {
        if (slot.cue.has_value()) owned = &slot;
        if (!slot.cue_ref.empty()) ref = &slot;
    }
    REQUIRE(owned != nullptr);
    REQUIRE(ref != nullptr);
    REQUIRE_FALSE(owned->key.empty());
    REQUIRE_FALSE(ref->key.empty());
    // The owned cue carries no media on purpose: save_show and load_show walk
    // show.lists only, so an owned media path would stay absolute and would
    // not resolve on another machine.
    REQUIRE(owned->cue->type == "control");
    REQUIRE_FALSE(owned->cue->target.empty());
    REQUIRE(res.show.find_cue(ref->cue_ref) != nullptr);
}

TEST_CASE("the integrations show names destinations that exist in it") {
    const auto path = shows_dir() / "02-integrations.spectra";
    REQUIRE(std::filesystem::exists(path));

    auto res = load_show(path);
    REQUIRE(res.ok);
    REQUIRE(res.show.format_version == kShowFormatVersion);

    int osc = 0, midi = 0, http = 0, obs = 0;
    res.show.for_each_cue([&](const Cue& c) {
        const std::string dest = c.params.value("destination", std::string());
        if (c.type == "osc") {
            ++osc;
            REQUIRE(res.show.find_osc_destination(dest) != nullptr);
        } else if (c.type == "midi") {
            ++midi;
            REQUIRE(res.show.find_midi_destination(dest) != nullptr);
        } else if (c.type == "http") {
            ++http;
            REQUIRE(res.show.find_http_destination(dest) != nullptr);
        } else if (c.type == "obs") {
            ++obs;
            REQUIRE(c.params.contains("action"));
        }
    });
    REQUIRE(osc >= 1);
    REQUIRE(midi >= 1);
    REQUIRE(http >= 1);
    REQUIRE(obs >= 1);

    REQUIRE_FALSE(res.show.triggers.empty());
    REQUIRE_FALSE(res.show.feedback.empty());
    // Feedback drives a MIDI destination that has to exist.
    for (const FeedbackBinding& f : res.show.feedback)
        REQUIRE(res.show.find_midi_destination(f.output.destination) != nullptr);
}

TEST_CASE("every cue type registered by the plugin appears in an example show") {
    // A reminder, not a proof: the registry is built in plugin_main.cpp with the
    // OBS backend, and this test does not link OBS, so the list is by hand.
    // Keep it in step with host/src/plugin_main.cpp:199-216. A type added there
    // and nowhere else slips past this.
    const std::vector<std::string> expected = {
        "audio", "video", "image", "control", "obs", "osc", "midi", "http"};

    std::set<std::string> seen;
    for (const char* file : {"01-tour.spectra", "02-integrations.spectra"}) {
        auto res = load_show(shows_dir() / file);
        REQUIRE(res.ok);
        res.show.for_each_cue([&](const Cue& c) { seen.insert(c.type); });
    }

    for (const std::string& t : expected) {
        INFO("cue type missing from both example shows: " << t);
        REQUIRE(seen.count(t) == 1);
    }
}

namespace {
// Takes every "name" out, except those of buses and of HTTP headers, which are
// not translated. Returns how many it took.
int strip_names(nlohmann::json& j, const std::string& key = "") {
    int n = 0;
    if (j.is_object() && key != "buses" && key != "headers" && j.contains("name")) {
        j.erase("name");
        ++n;
    }
    if (j.is_object())
        for (auto& [k, v] : j.items()) n += strip_names(v, k);
    else if (j.is_array())
        for (auto& v : j) n += strip_names(v, key);
    return n;
}
nlohmann::json show_json(const char* file) {
    std::ifstream in(shows_dir() / file, std::ios::binary);
    REQUIRE(in.good());
    return nlohmann::json::parse(in);   // throws on anything but UTF-8
}
}  // namespace

TEST_CASE("the Spanish example shows differ from the English ones only in names") {
    const std::vector<std::pair<const char*, const char*>> pairs = {
        {"01-tour.spectra", "01-recorrido.spectra"},
        {"02-integrations.spectra", "02-integraciones.spectra"}};
    for (const auto& [en, es] : pairs) {
        INFO(es);
        nlohmann::json a = show_json(en), b = show_json(es);
        REQUIRE(a != b);
        REQUIRE(strip_names(a) > 5);
        strip_names(b);
        REQUIRE(a == b);

        auto res = load_show(shows_dir() / es);
        REQUIRE(res.ok);
        res.show.for_each_cue([&](const Cue& c) {
            if (c.type == "audio" || c.type == "video" || c.type == "image")
                REQUIRE(std::filesystem::exists(c.target));
        });
    }
}
