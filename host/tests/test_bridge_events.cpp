// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <nlohmann/json.hpp>
#include <spectra_host/bridge_events.h>

using namespace spectra;
using namespace spectra::host;

TEST_CASE("sse_frame carries id and the full event as json") {
    Event e;
    e.type = EventType::playhead_moved;
    e.cue_id = "c2"; e.list_id = "L"; e.time = Ms{1500};
    std::string f = sse_frame(e, 7);
    REQUIRE(f.rfind("id: 7\ndata: ", 0) == 0);
    REQUIRE(f.substr(f.size() - 2) == "\n\n");
    auto j = nlohmann::json::parse(f.substr(f.find("data: ") + 6));
    REQUIRE(j["type"] == "playhead_moved");
    REQUIRE(j["cue_id"] == "c2");
    REQUIRE(j["list_id"] == "L");
    REQUIRE(j["time"] == 1500);
}

TEST_CASE("progress throttles to 10 Hz per cue, independent per cue") {
    ProgressThrottle th;
    auto prog = [](const char* id, long long t) {
        Event e; e.type = EventType::cue_progress; e.cue_id = id; e.time = Ms{t};
        return e;
    };
    REQUIRE(th.allow(prog("a", 0)));
    REQUIRE_FALSE(th.allow(prog("a", 50)));
    REQUIRE(th.allow(prog("b", 50)));      // other cue: own budget
    REQUIRE(th.allow(prog("a", 100)));
    Event started; started.type = EventType::cue_started; started.cue_id = "a";
    REQUIRE(th.allow(started));             // non-progress always passes
}
