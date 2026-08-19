// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <fake_audio_source.h>

#include <vector>

using namespace spectra::host;

TEST_CASE("fake audio source reports each sample as its own index") {
    FakeAudioSource src(/*length=*/100, /*rate=*/48000, /*channels=*/2);
    std::vector<float> l(10), r(10);
    float* out[2] = {l.data(), r.data()};
    REQUIRE(src.read(10, out) == 10);
    REQUIRE(l[0] == 0.0f);
    REQUIRE(l[9] == 9.0f);
    REQUIRE(r[9] == 9.0f);
}

TEST_CASE("fake audio source seeks to an exact index") {
    FakeAudioSource src(100, 48000, 2);
    REQUIRE(src.seek(40));
    std::vector<float> l(5), r(5);
    float* out[2] = {l.data(), r.data()};
    REQUIRE(src.read(5, out) == 5);
    REQUIRE(l[0] == 40.0f);
}

TEST_CASE("fake audio source short reads at the end") {
    FakeAudioSource src(12, 48000, 2);
    std::vector<float> l(10), r(10);
    float* out[2] = {l.data(), r.data()};
    REQUIRE(src.read(10, out) == 10);
    REQUIRE(src.read(10, out) == 2);
    REQUIRE(src.read(10, out) == 0);
}
