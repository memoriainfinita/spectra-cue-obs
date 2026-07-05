// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/video_cue.h>
#include "fake_obs_backend.h"

using namespace spectra;
using namespace spectra::host;

static Cue make_video(const std::string& file) {
    Cue c = Cue::make("1", "video");
    c.target = file;
    c.params = {{"levels", {{0.0, 0.0}}}, {"opacity", 0.8}, {"rotation", 15.0}};
    return c;
}

TEST_CASE("video cue type identity and descriptor") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    VideoCueType type(obs, pool, MonitoringType::none);
    REQUIRE(type.id() == "video");
    REQUIRE(type.descriptor().default_fade_param == std::string("opacity"));
}

TEST_CASE("video start sets geometry before the channel and configures audio") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    VideoCueType type(obs, pool, MonitoringType::monitor_and_output);
    auto inst = type.create_instance(make_video("v.mp4"), CueTypeCallbacks{});
    REQUIRE(inst->start());
    REQUIRE_FALSE(obs.bad_geometry_order);
    auto h = obs.channels[50];
    REQUIRE(h);
    REQUIRE(obs.rec(h)->geometry_set);
    REQUIRE(obs.rec(h)->geometry.rotation == Catch::Approx(15.0));
    REQUIRE(obs.rec(h)->opacity == Catch::Approx(0.8));
    REQUIRE(obs.rec(h)->track_mask == 0x3);       // one file channel routed to tracks 1+2
    REQUIRE(obs.rec(h)->monitoring == MonitoringType::monitor_and_output);
}

TEST_CASE("video fade_to opacity couples opacity and volume to the same ramp") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    VideoCueType type(obs, pool, MonitoringType::none);
    Cue c = make_video("v.mp4");
    c.params["opacity"] = 1.0;                    // start fully opaque, master vol 1.0
    auto inst = type.create_instance(c, CueTypeCallbacks{});
    REQUIRE(inst->start());
    auto h = obs.channels[50];
    inst->fade_to("opacity", 0.0, Curve{}, std::chrono::milliseconds{100});
    inst->update(std::chrono::milliseconds{0});
    inst->update(std::chrono::milliseconds{50});
    REQUIRE(obs.rec(h)->opacity == Catch::Approx(0.5).margin(0.01));
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.5f).margin(0.01));
    inst->update(std::chrono::milliseconds{100});
    REQUIRE(obs.rec(h)->opacity == Catch::Approx(0.0).margin(0.01));
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.0f).margin(0.01));
}

TEST_CASE("video fade_to volume leaves opacity untouched") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    VideoCueType type(obs, pool, MonitoringType::none);
    Cue c = make_video("v.mp4");
    c.params["opacity"] = 0.8;
    auto inst = type.create_instance(c, CueTypeCallbacks{});
    REQUIRE(inst->start());
    auto h = obs.channels[50];
    inst->fade_to("volume", 0.0, Curve{}, std::chrono::milliseconds{100});
    inst->update(std::chrono::milliseconds{0});
    inst->update(std::chrono::milliseconds{100});
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.0f).margin(0.01));
    REQUIRE(obs.rec(h)->opacity == Catch::Approx(0.8).margin(0.01));   // unchanged
}
