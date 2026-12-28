// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/video_cue.h>
#include <spectra_host/bus_manager.h>
#include "fake_obs_backend.h"

using namespace spectra;
using namespace spectra::host;

namespace {
struct BusFixture {
    FakeObsBackend obs;
    ChannelPool pool{50, 55};
    spectra::EventBus events;
    BusManager buses{obs, pool, events, MonitoringType::none};
    BusFixture() {
        spectra::Show s;
        s.buses.push_back(spectra::Bus::main());
        spectra::Bus fx; fx.id = "bus-fx"; fx.name = "FX";
        s.buses.push_back(fx);
        buses.reconcile(s);
    }
    FakeObsBackend::SourceRec* member() { return obs.sources.back().get(); }
};

Cue make_video(const std::string& file) {
    Cue c = Cue::make("1", "video");
    c.target = file;
    c.params = {{"opacity", 0.8}, {"rotation", 15.0}};
    return c;
}
}  // namespace

TEST_CASE("video cue type identity and descriptor") {
    BusFixture f;
    VideoCueType type(f.obs, f.pool, f.buses);
    REQUIRE(type.id() == "video");
    REQUIRE(type.descriptor().default_fade_param == std::string("opacity"));
    auto props = type.descriptor().properties;
    auto it = std::find_if(props.begin(), props.end(),
                           [](const auto& p) { return p.key == "media_in_ms"; });
    REQUIRE(it != props.end());
    REQUIRE(it->kind == "number");
    REQUIRE_FALSE(type.default_params().contains("media_in_ms"));   // absent = 0
}

TEST_CASE("a video cue keeps its visual channel and sends audio to the bus") {
    BusFixture f;
    VideoCueType type(f.obs, f.pool, f.buses);
    spectra::Cue c = spectra::Cue::make("1", "video");
    c.target = "v.mp4";
    c.params = {{"volume", 0.5}, {"scale", 0.5},
                {"sends", {{{"bus", "bus-fx"}, {"level", 1.0}}}}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    auto* member = f.member();
    REQUIRE(member->channel_assigned);              // visual path unchanged
    REQUIRE(member->geometry_set);
    REQUIRE(member->sends.at(f.buses.resolve("bus-fx").ptr) == Catch::Approx(1.0f));
    REQUIRE(member->master == Catch::Approx(0.5f));
}

TEST_CASE("video start sets geometry before the channel") {
    BusFixture f;
    VideoCueType type(f.obs, f.pool, f.buses);
    auto inst = type.create_instance(make_video("v.mp4"), CueTypeCallbacks{});
    REQUIRE(inst->start());
    REQUIRE_FALSE(f.obs.bad_geometry_order);
    auto* member = f.member();
    REQUIRE(member->geometry_set);
    REQUIRE(member->geometry.rotation == Catch::Approx(15.0));
    REQUIRE(member->opacity == Catch::Approx(0.8));
}

TEST_CASE("video cue applies corner-pin corners on start") {
    BusFixture f;
    VideoCueType type(f.obs, f.pool, f.buses);
    Cue c = Cue::make("1", "video");
    c.target = "v.mp4";
    c.params = {{"corners", {{0.2, 0.0}, {0.8, 0.0}, {1.0, 1.0}, {0.0, 1.0}}}};
    auto inst = type.create_instance(c, CueTypeCallbacks{});
    REQUIRE(inst->start());
    auto* member = f.member();   // = obs.sources.back(): the media source
    REQUIRE(member->corner_pin_set);
    REQUIRE(member->corner_pin.tr.x == Catch::Approx(0.8));
}

TEST_CASE("video cue set_corner_pin updates the live warp") {
    BusFixture f;
    VideoCueType type(f.obs, f.pool, f.buses);
    Cue c = Cue::make("1", "video");
    c.target = "v.mp4";
    auto inst = type.create_instance(c, CueTypeCallbacks{});
    REQUIRE(inst->start());
    inst->set_corner_pin({0.1, 0.0, 0.9, 0.0, 1.0, 1.0, 0.0, 1.0});
    auto* member = f.member();
    REQUIRE(member->corner_pin.tl.x == Catch::Approx(0.1));
    REQUIRE(member->corner_pin.bl.y == Catch::Approx(1.0));
}

TEST_CASE("coupled opacity fade ramps opacity and member gain together") {
    BusFixture f;
    VideoCueType type(f.obs, f.pool, f.buses);
    spectra::Cue c = spectra::Cue::make("1", "video");
    c.target = "v.mp4";
    c.params = {{"volume", 1.0}, {"opacity", 1.0}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    inst->fade_to("opacity", 0.0, spectra::Curve{}, spectra::Ms{100});
    inst->update(spectra::Ms{0});
    inst->update(spectra::Ms{100});
    auto* member = f.member();
    REQUIRE(member->opacity == Catch::Approx(0.0));
    REQUIRE(member->master == Catch::Approx(0.0f));
}

TEST_CASE("video fade_to volume leaves opacity untouched") {
    BusFixture f;
    VideoCueType type(f.obs, f.pool, f.buses);
    Cue c = make_video("v.mp4");
    c.params["opacity"] = 0.8;
    c.params["volume"] = 1.0;
    auto inst = type.create_instance(c, CueTypeCallbacks{});
    REQUIRE(inst->start());
    auto* member = f.member();
    inst->fade_to("volume", 0.0, Curve{}, std::chrono::milliseconds{100});
    inst->update(std::chrono::milliseconds{0});
    inst->update(std::chrono::milliseconds{100});
    REQUIRE(member->master == Catch::Approx(0.0f).margin(0.01));
    REQUIRE(member->opacity == Catch::Approx(0.8).margin(0.01));   // unchanged
}

TEST_CASE("finite play_count video cue finishes after N passes") {
    BusFixture f;
    VideoCueType type(f.obs, f.pool, f.buses);
    Cue c = make_video("v.mp4");
    c.params = {{"loop", false}, {"play_count", 2}};
    CueTypeCallbacks cb;
    int finished = 0;
    cb.on_finished = [&] { ++finished; };
    auto inst = type.create_instance(c, std::move(cb));
    REQUIRE(inst->start());
    SourceHandle h{f.member()};
    f.obs.end_media(h); inst->update(std::chrono::milliseconds{0});
    REQUIRE(finished == 0);
    f.obs.end_media(h); inst->update(std::chrono::milliseconds{0});
    REQUIRE(finished == 1);
}

TEST_CASE("infinite loop video reports per-pass progress that resets each pass") {
    BusFixture f;
    VideoCueType type(f.obs, f.pool, f.buses);
    using ms = std::chrono::milliseconds;
    f.obs.probe_table["v.mp4"] = ms{1000};
    Cue c = make_video("v.mp4");
    c.params = {{"loop", true}, {"media_in_ms", 200}};   // pass window = 800
    CueTypeCallbacks cb;
    double last = -1;
    cb.on_progress = [&](double p, Ms) { last = p; };
    auto inst = type.create_instance(c, std::move(cb));
    REQUIRE(inst->duration() == std::nullopt);
    REQUIRE(inst->start());
    SourceHandle h{f.member()};
    f.obs.set_time(h, ms{600});
    inst->update(ms{10});
    REQUIRE(last == Catch::Approx(0.5).margin(0.02));    // 400/800
    f.obs.end_media(h); inst->update(ms{20});
    REQUIRE(last == Catch::Approx(0.0).margin(0.02));
}

TEST_CASE("video in-point past the end marks the cue broken") {
    BusFixture f;
    VideoCueType type(f.obs, f.pool, f.buses);
    f.obs.probe_table["v.mp4"] = std::chrono::milliseconds{1000};
    Cue c = make_video("v.mp4");
    c.params = {{"media_in_ms", 1000}};
    auto inst = type.create_instance(c, {});
    REQUIRE_FALSE(inst->start());
}

TEST_CASE("video finite loop_count progress is monotonic") {
    BusFixture f;
    VideoCueType type(f.obs, f.pool, f.buses);
    using ms = std::chrono::milliseconds;
    f.obs.probe_table["v.mp4"] = ms{10000};
    Cue c = Cue::make("1", "video");
    c.target = "v.mp4";
    c.params = {{"loop", true}, {"loop_start_ms", 2000}, {"loop_end_ms", 6000}, {"loop_count", 2}};
    CueTypeCallbacks cb;
    std::vector<double> ps;
    cb.on_progress = [&](double p, Ms) { ps.push_back(p); };
    auto inst = type.create_instance(c, std::move(cb));
    REQUIRE(inst->duration() == ms{14000});
    REQUIRE(inst->start());
    SourceHandle h{f.member()};
    f.obs.set_time(h, ms{4000}); inst->update(ms{10});
    f.obs.set_time(h, ms{6100}); inst->update(ms{20});
    f.obs.set_time(h, ms{4000}); inst->update(ms{30});
    f.obs.set_time(h, ms{6100}); inst->update(ms{40});
    f.obs.set_time(h, ms{10000}); inst->update(ms{50});
    for (size_t i = 1; i < ps.size(); ++i) REQUIRE(ps[i] >= ps[i - 1] - 0.001);
    REQUIRE(ps.back() == Catch::Approx(1.0).margin(0.02));
}

TEST_CASE("video opacity couples with the auto fade-out near the end") {
    BusFixture f;
    VideoCueType type(f.obs, f.pool, f.buses);
    f.obs.probe_table["v.mp4"] = std::chrono::milliseconds{5000};
    spectra::Cue c = spectra::Cue::make("1", "video");
    c.target = "v.mp4";
    c.params = {{"opacity", 1.0}};
    c.fade_out = spectra::FadeSpec{spectra::Ms{1000}, {}};
    auto inst = type.create_instance(c, {});
    REQUIRE(inst->start());
    auto* m = f.member();
    m->time = std::chrono::milliseconds{4500};        // 500 before the file end, half the window
    inst->update(std::chrono::milliseconds{0});
    REQUIRE(m->opacity == Catch::Approx(0.5).margin(0.02));   // 1.0 * 0.5
    m->time = std::chrono::milliseconds{1000};        // seek back out of the window
    inst->update(std::chrono::milliseconds{10});
    REQUIRE(m->opacity == Catch::Approx(1.0).margin(0.02));   // restored
}

TEST_CASE("a video cue at another speed counts playing time", "[video_cue]") {
    using ms = std::chrono::milliseconds;
    BusFixture f;
    VideoCueType type(f.obs, f.pool, f.buses);
    f.obs.probe_table["v.mp4"] = ms{10000};
    spectra::Cue c = spectra::Cue::make("1", "video");
    c.target = "v.mp4";
    c.params = {{"bus", "main"}, {"rate", 2.0}, {"media_in_ms", 2000}};   // 4 s to listen to
    double prog = -1; ms pos{-1};
    spectra::CueTypeCallbacks cb;
    cb.on_progress = [&](double p, ms t) { prog = p; pos = t; };
    auto inst = type.create_instance(c, cb);
    REQUIRE(inst->start());
    inst->seek(ms{1000});                        // one second in is 2 s of the file
    REQUIRE(f.member()->time == ms{4000});
    inst->update(ms{0});
    REQUIRE(prog == Catch::Approx(0.25));
    REQUIRE(pos == ms{1000});
}
