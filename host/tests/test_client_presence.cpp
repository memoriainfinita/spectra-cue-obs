// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/client_presence.h>

using namespace spectra::host;
using ms = std::chrono::milliseconds;

TEST_CASE("a client with a live stream never expires") {
    ClientPresence p{ms{15000}};
    p.stream_opened("cli1");
    REQUIRE(p.expired(ms{999999}).empty());
}

TEST_CASE("a reconnect inside the grace window keeps the client's resources") {
    ClientPresence p{ms{15000}};
    p.stream_opened("cli1");
    p.stream_closed("cli1", ms{1000});
    REQUIRE(p.expired(ms{5000}).empty());     // still within grace: a blip, not a departure
    p.stream_opened("cli1");                  // EventSource reconnected on its own
    REQUIRE(p.expired(ms{100000}).empty());   // and the pending expiry is cancelled
}

TEST_CASE("a client that stays gone past the grace window expires once") {
    ClientPresence p{ms{15000}};
    p.stream_opened("cli1");
    p.stream_closed("cli1", ms{1000});
    REQUIRE(p.expired(ms{16001}) == std::vector<std::string>{"cli1"});
    REQUIRE(p.expired(ms{99999}).empty());    // reported once, then forgotten
}

TEST_CASE("a client seen only through calls expires too") {
    // A plugin can open a resource in activate(), which runs before the panel
    // connects its stream (app.js). Without this, that resource would have no
    // disconnect to be freed by, ever.
    ClientPresence p{ms{15000}};
    p.seen("cli1", ms{0});
    REQUIRE(p.expired(ms{1000}).empty());
    REQUIRE(p.expired(ms{16000}) == std::vector<std::string>{"cli1"});
}

TEST_CASE("two clients expire independently") {
    ClientPresence p{ms{15000}};
    p.stream_opened("cli1");
    p.stream_opened("cli2");
    p.stream_closed("cli2", ms{0});
    REQUIRE(p.expired(ms{20000}) == std::vector<std::string>{"cli2"});
    REQUIRE(p.expired(ms{40000}).empty());
}

TEST_CASE("a call from a client with a live stream does not start its clock") {
    // seen() must not overwrite a healthy entry, or a panel that keeps calling
    // would be reaped while its stream is wide open.
    ClientPresence p{ms{15000}};
    p.stream_opened("cli1");
    p.seen("cli1", ms{0});
    REQUIRE(p.expired(ms{999999}).empty());
}
