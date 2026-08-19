// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/sample_index.h>

using namespace spectra;
using namespace spectra::host;

TEST_CASE("sample index converts whole milliseconds exactly") {
    REQUIRE(samples_from_ms(Ms{1000}, 48000) == 48000);
    REQUIRE(samples_from_ms(Ms{1000}, 44100) == 44100);
    REQUIRE(samples_from_ms(Ms{0}, 48000) == 0);
}

TEST_CASE("sample index truncates toward zero on a fractional boundary") {
    // 1 ms at 44100 is 44.1 samples. Truncating keeps the mark inside the
    // requested region instead of one sample past its start.
    REQUIRE(samples_from_ms(Ms{1}, 44100) == 44);
    REQUIRE(samples_from_ms(Ms{3}, 44100) == 132);
}

TEST_CASE("sample index round trips whole milliseconds") {
    REQUIRE(ms_from_samples(48000, 48000) == Ms{1000});
    REQUIRE(ms_from_samples(44100, 44100) == Ms{1000});
    REQUIRE(ms_from_samples(44, 44100) == Ms{0});
}

TEST_CASE("sample index survives a long file without overflow") {
    // Three hours at 48 kHz is past what 32 bits holds.
    REQUIRE(samples_from_ms(Ms{3 * 60 * 60 * 1000}, 48000) == 518400000);
}
