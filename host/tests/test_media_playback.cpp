// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/media_playback.h>
#include "fake_obs_backend.h"

using namespace spectra;
using namespace spectra::host;

TEST_CASE("effective media duration: infinite for loop, scaled by rate otherwise") {
    using ms = std::chrono::milliseconds;
    REQUIRE(effective_media_duration(ms{1000}, 1.0, 1) == ms{1000});
    REQUIRE(effective_media_duration(ms{1000}, 2.0, 1) == ms{500});
    REQUIRE_FALSE(effective_media_duration(ms{1000}, 1.0, 0).has_value());   // loop
    REQUIRE_FALSE(effective_media_duration(std::nullopt, 1.0, 1).has_value());
}

TEST_CASE("media playback: create acquires a channel and configures, attach assigns it") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    MediaPlayback mp(obs, pool);
    MediaSettings s; s.file = "a.wav";
    REQUIRE(mp.create("spectra_audio", s, 0.5f, 0x5, MonitoringType::monitor_only, {}));
    REQUIRE(pool.in_use(50));
    REQUIRE_FALSE(obs.channels[50]);            // not attached yet
    mp.attach_to_channel();
    auto h = obs.channels[50];
    REQUIRE(h);
    REQUIRE(obs.rec(h)->track_mask == 0x5);
    REQUIRE(obs.rec(h)->monitoring == MonitoringType::monitor_only);
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.5f));
    mp.stop();
    REQUIRE_FALSE(pool.in_use(50));
    REQUIRE(obs.rec(h)->released);
}

TEST_CASE("media playback: create fails cleanly when the pool is exhausted") {
    FakeObsBackend obs; ChannelPool pool(50, 50);
    (void)pool.acquire();
    MediaPlayback mp(obs, pool);
    REQUIRE_FALSE(mp.create("spectra_audio", MediaSettings{}, 1.0f, 0, MonitoringType::none, {}));
}

TEST_CASE("media playback: volume fade advances and freezes on pause") {
    FakeObsBackend obs; ChannelPool pool(50, 55);
    MediaPlayback mp(obs, pool);
    REQUIRE(mp.create("spectra_audio", MediaSettings{}, 1.0f, 0, MonitoringType::none, {}));
    mp.attach_to_channel();
    auto h = obs.channels[50];
    mp.arm_volume_fade(1.0f, 0.0f, Curve{}, std::chrono::milliseconds{100});
    mp.update(std::chrono::milliseconds{0});
    mp.update(std::chrono::milliseconds{50});
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.5f).margin(0.01));
    mp.pause();
    mp.update(std::chrono::milliseconds{90});          // ignored while paused
    mp.resume();
    mp.update(std::chrono::milliseconds{140});          // reseat: no gap, still 0.5
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.5f).margin(0.01));
    mp.update(std::chrono::milliseconds{190});          // +50 -> done
    REQUIRE(obs.rec(h)->volume == Catch::Approx(0.0f).margin(0.01));
}
