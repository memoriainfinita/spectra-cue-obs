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
