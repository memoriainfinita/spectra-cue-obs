// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/audio_cue.h>
#include "fake_obs_backend.h"

#include <filesystem>
#include <fstream>

using namespace spectra;
using namespace spectra::host;

static Cue make_audio(const std::string& file) {
    Cue c = Cue::make("1", "audio");
    c.target = file;
    c.params = {{"levels", {{0.0, kMinusInfDb, 0.0}}}};  // tracks 0 and 2 on
    return c;
}

TEST_CASE("audio cue validates file existence and reports descriptor") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    AudioCueType type(obs, pool, MonitoringType::none);
    REQUIRE(type.id() == "audio");
    REQUIRE(type.descriptor().default_fade_param == std::string("volume"));

    auto tmp = std::filesystem::temp_directory_path() / "spectra_test_audio.wav";
    { std::ofstream f(tmp); f << "x"; }
    REQUIRE(type.validate(make_audio(tmp.string())));       // exists
    REQUIRE_FALSE(type.validate(make_audio("")));           // empty target
    REQUIRE_FALSE(type.validate(make_audio("no_such_file_98765.wav")));  // missing
    std::filesystem::remove(tmp);
}

TEST_CASE("looping audio cue does not fire on_finished at a loop boundary") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    AudioCueType type(obs, pool, MonitoringType::none);
    Cue c = make_audio("a.wav");
    c.params["play_count"] = 0;  // infinite loop
    CueTypeCallbacks cb;
    bool finished = false;
    cb.on_finished = [&] { finished = true; };
    auto inst = type.create_instance(c, std::move(cb));
    REQUIRE(inst->start());
    obs.end_media(obs.channels[50]);   // OBS would signal media_ended each loop
    REQUIRE_FALSE(finished);           // suppressed for looping cues
}

TEST_CASE("audio instance start acquires a channel and configures the source") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    AudioCueType type(obs, pool, MonitoringType::none);
    Cue c = make_audio("a.wav");
    CueTypeCallbacks cb;
    auto inst = type.create_instance(c, std::move(cb));
    REQUIRE(inst->start());

    REQUIRE(pool.in_use(50));
    auto h = obs.channels[50];
    REQUIRE(h);
    REQUIRE(obs.rec(h)->track_mask == 0x5);
    REQUIRE(obs.rec(h)->settings.file == "a.wav");

    inst->stop();
    REQUIRE_FALSE(pool.in_use(50));
    REQUIRE(obs.rec(h)->released == true);
    REQUIRE_FALSE(obs.channels[50]);   // channel cleared
}

TEST_CASE("audio instance start fails cleanly when the pool is exhausted") {
    FakeObsBackend obs; ChannelPool pool(50, 50);
    (void)pool.acquire();  // occupy the only channel
    AudioCueType type(obs, pool, MonitoringType::none);
    auto inst = type.create_instance(make_audio("a.wav"), CueTypeCallbacks{});
    REQUIRE_FALSE(inst->start());  // engine marks the cue broken; show continues
}

TEST_CASE("audio instance ramps volume across update ticks and freezes on pause") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    AudioCueType type(obs, pool, MonitoringType::none);
    auto inst = type.create_instance(make_audio("a.wav"), CueTypeCallbacks{});
    REQUIRE(inst->start());
    auto h = obs.channels[50];
    obs.rec(h)->volume = 1.0f;

    inst->fade_to("volume", 0.0, spectra::Curve{}, std::chrono::milliseconds{100});

    inst->update(std::chrono::milliseconds{0});     // t=0
    REQUIRE(obs.rec(h)->volume == Catch::Approx(1.0f));
    inst->update(std::chrono::milliseconds{50});     // t=0.5 linear
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.5f).margin(0.01));

    inst->pause();
    inst->update(std::chrono::milliseconds{80});      // ignored: paused
    inst->resume();
    inst->update(std::chrono::milliseconds{130});      // reseat tick: no advance, t stays 0.5
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.5f).margin(0.01));
    inst->update(std::chrono::milliseconds{180});      // +50 active -> t=1.0
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.0f).margin(0.01));
}

TEST_CASE("audio cue with fade_in ramps up from silence on start") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    AudioCueType type(obs, pool, MonitoringType::none);
    Cue c = make_audio("a.wav");                 // master volume = 1.0 (0 dB crosspoint)
    c.fade_in = spectra::FadeSpec{std::chrono::milliseconds{100}, spectra::Curve{}};
    auto inst = type.create_instance(c, CueTypeCallbacks{});
    REQUIRE(inst->start());
    auto h = obs.channels[50];
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.0f));   // starts silent

    inst->update(std::chrono::milliseconds{0});
    inst->update(std::chrono::milliseconds{50});           // t=0.5 -> 0.5
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.5f).margin(0.01));
    inst->update(std::chrono::milliseconds{100});          // t=1.0 -> master 1.0
    REQUIRE(obs.rec(h)->volume == Catch::Approx(1.0f).margin(0.01));
}

TEST_CASE("audio instance reports progress from media time") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    AudioCueType type(obs, pool, MonitoringType::none);
    CueTypeCallbacks cb;
    double last_progress = -1; Ms last_pos{0};
    cb.on_progress = [&](double p, Ms pos) { last_progress = p; last_pos = pos; };
    // Probe table so effective duration is known (1000 ms).
    obs.probe_table["a.wav"] = std::chrono::milliseconds{1000};
    auto inst = type.create_instance(make_audio("a.wav"), std::move(cb));
    REQUIRE(inst->start());
    auto h = obs.channels[50];
    obs.set_time(h, std::chrono::milliseconds{250});
    inst->update(std::chrono::milliseconds{10});
    REQUIRE(last_pos == std::chrono::milliseconds{250});
    REQUIRE(last_progress == Catch::Approx(0.25).margin(0.01));
}
