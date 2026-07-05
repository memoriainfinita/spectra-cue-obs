// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/audio_params.h>
#include <spectra/cue.h>

using namespace spectra;
using namespace spectra::host;

TEST_CASE("audio params parse from cue with defaults") {
    Cue c = Cue::make("1", "audio");
    c.target = "audio/foo.wav";
    c.params = {{"play_count", 0}, {"rate", 1.5}, {"preserve_pitch", false}};
    AudioParams p = audio_params_from_cue(c, MonitoringType::none);
    REQUIRE(p.file == "audio/foo.wav");
    REQUIRE(p.play_count == 0);
    REQUIRE(p.rate == Catch::Approx(1.5));
    REQUIRE(p.preserve_pitch == false);
}

TEST_CASE("level matrix maps to track mask and master volume") {
    // 2 file channels x 3 output tracks. Column 0 and 2 active, column 1 muted.
    std::vector<std::vector<double>> levels = {
        {0.0, kMinusInfDb, -6.0},
        {-3.0, kMinusInfDb, -6.0},
    };
    REQUIRE(track_mask_from_levels(levels) == 0x5);        // bits 0 and 2
    REQUIRE(master_volume_from_levels(levels) == Catch::Approx(1.0));  // loudest is 0 dB
}
