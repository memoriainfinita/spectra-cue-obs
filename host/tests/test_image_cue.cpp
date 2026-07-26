// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/image_cue.h>
#include "fake_obs_backend.h"

using namespace spectra;
using namespace spectra::host;

static Cue make_image(const std::string& file) {
    Cue c = Cue::make("1", "image");
    c.target = file;
    c.params = {{"opacity", 0.7}, {"scale", 0.5}};
    return c;
}

TEST_CASE("image cue applies corner-pin corners on start") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    ImageCueType type(obs, pool);
    Cue c = Cue::make("1", "image");
    c.target = "s.png";
    c.params = {{"corners", {{0.2, 0.0}, {0.8, 0.0}, {1.0, 1.0}, {0.0, 1.0}}}};
    auto inst = type.create_instance(c, CueTypeCallbacks{});
    REQUIRE(inst->start());
    auto h = obs.channels[50];
    REQUIRE(obs.rec(h)->corner_pin_set);
    REQUIRE(obs.rec(h)->corner_pin.tr.x == Catch::Approx(0.8));
    inst->set_corner_pin({0.1, 0.0, 0.9, 0.0, 1.0, 1.0, 0.0, 1.0});
    REQUIRE(obs.rec(h)->corner_pin.tl.x == Catch::Approx(0.1));
}

TEST_CASE("image cue type identity, descriptor, duration deferred to the engine") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    ImageCueType type(obs, pool);
    REQUIRE(type.id() == "image");
    REQUIRE(type.descriptor().default_fade_param == std::string("opacity"));
    auto inst = type.create_instance(make_image("s.png"), CueTypeCallbacks{});
    REQUIRE(inst->start());
    REQUIRE_FALSE(inst->duration().has_value());   // engine uses duration_override
}

TEST_CASE("image start creates an image source with geometry before the channel") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    ImageCueType type(obs, pool);
    auto inst = type.create_instance(make_image("s.png"), CueTypeCallbacks{});
    REQUIRE(inst->start());
    REQUIRE_FALSE(obs.bad_geometry_order);
    auto h = obs.channels[50];
    REQUIRE(h);
    REQUIRE(obs.rec(h)->is_image);
    REQUIRE(obs.rec(h)->settings.file == "s.png");
    REQUIRE(obs.rec(h)->geometry_set);
    REQUIRE(obs.rec(h)->geometry.scale == Catch::Approx(0.5));
    REQUIRE(obs.rec(h)->opacity == Catch::Approx(0.7));
    inst->stop();
    REQUIRE_FALSE(pool.in_use(50));
    REQUIRE(obs.rec(h)->released);
}

TEST_CASE("image opacity fade ramps and freezes on pause") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    ImageCueType type(obs, pool);
    Cue c = make_image("s.png");
    c.params["opacity"] = 1.0;
    auto inst = type.create_instance(c, CueTypeCallbacks{});
    REQUIRE(inst->start());
    auto h = obs.channels[50];
    inst->fade_to("opacity", 0.0, Curve{}, std::chrono::milliseconds{100});
    inst->update(std::chrono::milliseconds{0});
    inst->update(std::chrono::milliseconds{50});
    REQUIRE(obs.rec(h)->opacity == Catch::Approx(0.5).margin(0.01));
    inst->pause();
    inst->update(std::chrono::milliseconds{90});
    inst->resume();
    inst->update(std::chrono::milliseconds{140});   // reseat: no gap
    REQUIRE(obs.rec(h)->opacity == Catch::Approx(0.5).margin(0.01));
    inst->update(std::chrono::milliseconds{190});
    REQUIRE(obs.rec(h)->opacity == Catch::Approx(0.0).margin(0.01));
}

TEST_CASE("image dims opacity over the last fade_out before duration_override") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    ImageCueType type(obs, pool);
    Cue c = make_image("s.png");
    c.params["opacity"] = 1.0;
    c.duration_override = std::chrono::milliseconds{1000};
    c.fade_out = spectra::FadeSpec{spectra::Ms{200}, {}};
    auto inst = type.create_instance(c, CueTypeCallbacks{});
    REQUIRE(inst->start());
    auto h = obs.channels[50];
    inst->update(std::chrono::milliseconds{0});
    inst->update(std::chrono::milliseconds{900});     // 100 into the 200ms window -> factor 0.5
    REQUIRE(obs.rec(h)->opacity == Catch::Approx(0.5).margin(0.02));
}

TEST_CASE("image with no duration_override never dims") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    ImageCueType type(obs, pool);
    Cue c = make_image("s.png");
    c.params["opacity"] = 1.0;
    c.fade_out = spectra::FadeSpec{spectra::Ms{200}, {}};   // but no duration_override
    auto inst = type.create_instance(c, CueTypeCallbacks{});
    REQUIRE(inst->start());
    auto h = obs.channels[50];
    inst->update(std::chrono::milliseconds{0});
    inst->update(std::chrono::milliseconds{100000});
    REQUIRE(obs.rec(h)->opacity == Catch::Approx(1.0).margin(0.02));
}

TEST_CASE("image fade-out elapsed freezes on pause") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    ImageCueType type(obs, pool);
    Cue c = make_image("s.png");
    c.params["opacity"] = 1.0;
    c.duration_override = std::chrono::milliseconds{1000};
    c.fade_out = spectra::FadeSpec{spectra::Ms{200}, {}};
    auto inst = type.create_instance(c, CueTypeCallbacks{});
    REQUIRE(inst->start());
    auto h = obs.channels[50];
    inst->update(std::chrono::milliseconds{0});
    inst->update(std::chrono::milliseconds{850});     // 150 into the window -> factor 0.75
    REQUIRE(obs.rec(h)->opacity == Catch::Approx(0.75).margin(0.02));
    inst->pause();
    inst->update(std::chrono::milliseconds{2000});    // ignored while paused
    inst->resume();
    inst->update(std::chrono::milliseconds{2050});    // reseat: no gap, elapsed still ~850
    REQUIRE(obs.rec(h)->opacity == Catch::Approx(0.75).margin(0.05));
}
