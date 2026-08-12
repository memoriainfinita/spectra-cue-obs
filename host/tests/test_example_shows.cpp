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
