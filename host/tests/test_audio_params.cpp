// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/audio_params.h>
#include <spectra/cue.h>

#include <cmath>

using namespace spectra;
using namespace spectra::host;

TEST_CASE("audio_params carries the cue fade_out") {
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.fade_out = spectra::FadeSpec{spectra::Ms{750}, {}};
    AudioParams p = audio_params_from_cue(c);
    REQUIRE(p.fade_out.has_value());
    REQUIRE(p.fade_out->duration == spectra::Ms{750});
}

TEST_CASE("audio params parse from cue with defaults") {
    Cue c = Cue::make("1", "audio");
    c.target = "audio/foo.wav";
    c.params = {{"loop", true}, {"rate", 1.5}};
    AudioParams p = audio_params_from_cue(c);
    REQUIRE(p.file == "audio/foo.wav");
    REQUIRE(p.play_count == 0);
    REQUIRE(p.rate == Catch::Approx(1.5));
}

TEST_CASE("loop param maps to play_count") {
    Cue c = Cue::make("1", "audio");
    c.params = {{"loop", true}};
    REQUIRE(audio_params_from_cue(c).play_count == 0);   // looping
    c.params = {{"loop", false}};
    REQUIRE(audio_params_from_cue(c).play_count == 1);    // plays once
}

TEST_CASE("legacy play_count still maps to loop/once") {
    Cue c = Cue::make("1", "audio");
    c.params = {{"play_count", 0}};                       // legacy loop
    REQUIRE(audio_params_from_cue(c).play_count == 0);
    c.params = {{"play_count", 5}};                       // legacy N>1 was play-once
    REQUIRE(audio_params_from_cue(c).play_count == 1);
}

TEST_CASE("loop defaults to play-once when unset") {
    Cue c = Cue::make("1", "audio");
    REQUIRE(audio_params_from_cue(c).play_count == 1);
}

TEST_CASE("new schema honors finite play_count") {
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.params = {{"loop", false}, {"play_count", 3}};
    REQUIRE(audio_params_from_cue(c).play_count == 3);
    c.params = {{"loop", true}, {"play_count", 3}};   // loop wins
    REQUIRE(audio_params_from_cue(c).play_count == 0);
    c.params = {{"loop", false}};                     // absent count -> 1
    REQUIRE(audio_params_from_cue(c).play_count == 1);
    c.params = {{"loop", false}, {"play_count", 0}};  // 0 with loop off -> clamp to 1
    REQUIRE(audio_params_from_cue(c).play_count == 1);
}

TEST_CASE("params default to main bus at full volume") {
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    AudioParams p = audio_params_from_cue(c);
    REQUIRE(p.sends[0].bus == std::string(spectra::kMainBusId));
    REQUIRE(p.volume == Catch::Approx(1.0f));
    REQUIRE(p.file == "a.wav");
}

TEST_CASE("bus and volume parse from params") {
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.params = {{"bus", "bus-fx"}, {"volume", 0.4}};
    AudioParams p = audio_params_from_cue(c);
    REQUIRE(p.sends[0].bus == "bus-fx");
    REQUIRE(p.volume == Catch::Approx(0.4f));
}

TEST_CASE("legacy levels derive the master volume; legacy monitoring is ignored") {
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.params = {{"levels", {{-6.0, -12.0}}}, {"monitoring", "monitor_and_output"}};
    AudioParams p = audio_params_from_cue(c);
    REQUIRE(p.volume == Catch::Approx(std::pow(10.0, -6.0 / 20.0)).epsilon(0.001));
    REQUIRE(p.sends[0].bus == std::string(spectra::kMainBusId));
}

TEST_CASE("an explicit volume wins over legacy levels") {
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.params = {{"levels", {{-6.0}}}, {"volume", 0.9}};
    AudioParams p = audio_params_from_cue(c);
    REQUIRE(p.volume == Catch::Approx(0.9f));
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

TEST_CASE("sends: explicit list is honored") {
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.params = {{"volume", 0.5},
                {"sends", {{{"bus", "main"}, {"level", 1.0}},
                           {{"bus", "bus-fx"}, {"level", 0.25}}}}};
    AudioParams p = audio_params_from_cue(c);
    REQUIRE(p.volume == Catch::Approx(0.5f));
    REQUIRE(p.sends.size() == 2);
    REQUIRE(p.sends[0].bus == "main");
    REQUIRE(p.sends[0].level == Catch::Approx(1.0f));
    REQUIRE(p.sends[1].bus == "bus-fx");
    REQUIRE(p.sends[1].level == Catch::Approx(0.25f));
}

TEST_CASE("sends: legacy single bus migrates to one send at unity") {
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    c.params = {{"bus", "bus-fx"}, {"volume", 0.4}};
    AudioParams p = audio_params_from_cue(c);
    REQUIRE(p.volume == Catch::Approx(0.4f));      // volume stays the master
    REQUIRE(p.sends.size() == 1);
    REQUIRE(p.sends[0].bus == "bus-fx");
    REQUIRE(p.sends[0].level == Catch::Approx(1.0f));
}

TEST_CASE("sends: no bus and no sends defaults to main") {
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    AudioParams p = audio_params_from_cue(c);
    REQUIRE(p.sends.size() == 1);
    REQUIRE(p.sends[0].bus == std::string(spectra::kMainBusId));
    REQUIRE(p.sends[0].level == Catch::Approx(1.0f));
}

TEST_CASE("audio params parse media in-point") {
    Cue c = Cue::make("1", "audio");
    c.params = {{"media_in_ms", 1500}};
    REQUIRE(audio_params_from_cue(c).media_in == Ms{1500});

    Cue d = Cue::make("2", "audio");                 // absent -> zero
    REQUIRE(audio_params_from_cue(d).media_in == Ms{0});
}

TEST_CASE("audio params parse the media out-point") {
    Cue c = Cue::make("1", "audio");
    c.params = {{"media_in_ms", 1000}, {"media_out_ms", 8000}};
    auto p = audio_params_from_cue(c);
    REQUIRE(p.media_in == Ms{1000});
    REQUIRE(p.media_out.has_value());
    REQUIRE(*p.media_out == Ms{8000});

    Cue d = Cue::make("2", "audio");                 // absent -> end of file
    REQUIRE_FALSE(audio_params_from_cue(d).media_out.has_value());
}

TEST_CASE("audio params parse the loop region") {
    Cue c = Cue::make("1", "audio");
    c.params = {{"loop_start_ms", 2000}, {"loop_end_ms", 6000}};
    auto p = audio_params_from_cue(c);
    REQUIRE(*p.loop_start == Ms{2000});
    REQUIRE(*p.loop_end == Ms{6000});

    Cue d = Cue::make("2", "audio");                 // absent -> nullopt
    REQUIRE_FALSE(audio_params_from_cue(d).loop_start.has_value());
    REQUIRE_FALSE(audio_params_from_cue(d).loop_end.has_value());
}

TEST_CASE("audio params read loop_count, defaulting to 0") {
    spectra::Cue c = spectra::Cue::make("1", "audio");
    c.target = "a.wav";
    REQUIRE(audio_params_from_cue(c).loop_count == 0);        // absent = 0
    c.params["loop_count"] = 4;
    // No region -> folds into play_count (see the fold test); read raw with a region.
    c.params["loop_start_ms"] = 1000;
    c.params["loop_end_ms"] = 3000;
    REQUIRE(audio_params_from_cue(c).loop_count == 4);
}

TEST_CASE("loop with a finite count and no region folds into play_count") {
    Cue c = Cue::make("1", "audio");
    c.params = {{"loop", true}, {"loop_count", 3}};   // whole clip, no region
    auto p = audio_params_from_cue(c);
    REQUIRE(p.play_count == 3);
    REQUIRE(p.loop_count == 0);

    // An explicit region keeps play_count 0 and a live loop_count (region loop).
    Cue d = Cue::make("2", "audio");
    d.params = {{"loop", true}, {"loop_count", 3}, {"loop_start_ms", 1000}, {"loop_end_ms", 3000}};
    auto q = audio_params_from_cue(d);
    REQUIRE(q.play_count == 0);
    REQUIRE(q.loop_count == 3);

    // An out (no handles) makes [in,out] a region -> also keeps play_count 0.
    Cue e = Cue::make("3", "audio");
    e.params = {{"loop", true}, {"loop_count", 3}, {"media_out_ms", 5000}};
    auto r = audio_params_from_cue(e);
    REQUIRE(r.play_count == 0);
    REQUIRE(r.loop_count == 3);
}

TEST_CASE("automation: parses lanes, clamps by target, sorts") {
    Cue c = Cue::make("4", "audio");
    c.target = "a.wav";
    c.params = {{"automation", {
        {{"target", "volume"}, {"points", {{2000, 0.5}, {0, 1.0}, {1000, 2.0}}}},
        {{"target", "pan"},    {"points", {{0, -2.0}, {1000, 0.5}}}}}}};
    auto p = audio_params_from_cue(c);
    auto vol = lane_points(p.automation, "volume");
    REQUIRE(vol.size() == 3);
    REQUIRE(vol[0].pos == Ms{0});                  // sorted ascending
    REQUIRE(vol[1].value == Catch::Approx(1.0));   // 2.0 at pos 1000, clamped to [0,1]
    REQUIRE(vol[2].pos == Ms{2000});
    REQUIRE(vol[2].value == Catch::Approx(0.5));
    auto pan = lane_points(p.automation, "pan");
    REQUIRE(pan.size() == 2);
    REQUIRE(pan[0].value == Catch::Approx(-1.0));   // -2.0 clamped to [-1,1]
}

TEST_CASE("automation: duplicate target first wins, unknown ignored") {
    Cue c = Cue::make("4b", "audio");
    c.target = "a.wav";
    c.params = {{"automation", {
        {{"target", "volume"}, {"points", {{0, 0.3}}}},
        {{"target", "volume"}, {"points", {{0, 0.9}}}},
        {{"target", "opacity"}, {"points", {{0, 0.5}}}}}}};
    auto p = audio_params_from_cue(c);
    REQUIRE(lane_points(p.automation, "volume").at(0).value == Catch::Approx(0.3));
    REQUIRE(lane_points(p.automation, "opacity").empty());   // unknown dropped
}

TEST_CASE("automation: legacy volume_envelope maps to a volume lane") {
    Cue c = Cue::make("4c", "audio");
    c.target = "a.wav";
    c.params = {{"volume_envelope", {{2000, 0.5}, {0, 1.0}, {1000, -0.3}}}};
    auto p = audio_params_from_cue(c);
    auto vol = lane_points(p.automation, "volume");
    REQUIRE(vol.size() == 3);
    REQUIRE(vol[0].pos == Ms{0});
    REQUIRE(vol[1].value == Catch::Approx(0.0));   // -0.3 clamped
}

TEST_CASE("automation: absent -> no lanes") {
    Cue c = Cue::make("5", "audio");
    c.target = "a.wav";
    c.params = {{"volume", 1.0}};
    auto p = audio_params_from_cue(c);
    REQUIRE(p.automation.empty());
}
