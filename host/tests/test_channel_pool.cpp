// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/channel_pool.h>

using namespace spectra::host;

TEST_CASE("channel pool hands out lowest free and refuses when exhausted") {
    ChannelPool pool(50, 52);           // channels 50,51,52
    REQUIRE(pool.acquire() == 50);
    REQUIRE(pool.acquire() == 51);
    REQUIRE(pool.in_use(51));
    REQUIRE(pool.acquire() == 52);
    REQUIRE(pool.acquire() == std::nullopt);  // exhausted
    pool.release(51);
    REQUIRE_FALSE(pool.in_use(51));
    REQUIRE(pool.acquire() == 51);            // lowest free reused
}
