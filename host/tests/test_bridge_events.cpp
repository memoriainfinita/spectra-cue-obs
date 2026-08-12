// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <nlohmann/json.hpp>
#include <spectra_host/bridge_events.h>

using namespace spectra;
using namespace spectra::host;

TEST_CASE("the SSE preamble sends a body byte before any event exists") {
    const std::string p = sse_open_preamble();

    // Asserting the exact bytes and not "a comment is somewhere in there":
    // what matters is that the body is non-empty the moment the stream opens.
    REQUIRE(p.find("Content-Type: text/event-stream\r\n") != std::string::npos);
    REQUIRE(p.find("Cache-Control: no-cache\r\n") != std::string::npos);

    const auto end_of_headers = p.find("\r\n\r\n");
    REQUIRE(end_of_headers != std::string::npos);
    const std::string body = p.substr(end_of_headers + 4);
    REQUIRE_FALSE(body.empty());

    // A comment line: inert for every conforming client, and it is the byte that
    // makes Firefox and Safari fire EventSource 'open'. The panel asks for its
    // first snapshot from onOpen, so without it those browsers show no show at
    // all until some unrelated event happens to arrive.
    REQUIRE(body.rfind(':', 0) == 0);
    REQUIRE(body.substr(body.size() - 2) == "\n\n");
}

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

TEST_CASE("cue_progress frames carry the loop pass counters") {
    Event e;
    e.type = EventType::cue_progress;
    e.cue_id = "c1";
    e.loops_done = 1;
    e.loops_total = 3;
    e.media_pos = Ms{700};
    std::string f = sse_frame(e, 1);
    auto j = nlohmann::json::parse(f.substr(f.find("data: ") + 6));
    REQUIRE(j["loops_done"] == 1);
    REQUIRE(j["loops_total"] == 3);
    REQUIRE(j["media_pos"] == 700);
}

TEST_CASE("sse_frame_json wraps an arbitrary payload with its id") {
    std::string f = sse_frame_json("{\"type\":\"plugins_changed\"}", 12);
    REQUIRE(f == "id: 12\ndata: {\"type\":\"plugins_changed\"}\n\n");
}

TEST_CASE("sse_frame builds on sse_frame_json") {
    // The event frame must keep the exact shape the panel already parses: same
    // envelope, same id line, whatever the internals are refactored into.
    Event e;
    e.type = EventType::playhead_moved;
    e.cue_id = "c1";
    std::string f = sse_frame(e, 4);
    REQUIRE(f.rfind("id: 4\ndata: {", 0) == 0);
    REQUIRE(f.substr(f.size() - 2) == "\n\n");
}

TEST_CASE("a payload with invalid UTF-8 does not throw on the way to the wire") {
    // It used to: dump() defaults to error_handler_t::strict and raises
    // type_error 316. Every call site is on the Qt thread inside a queued
    // lambda with nobody to catch it, so a filename in the local codepage
    // inside a cue_error -- or later a serial byte or a process's stdout --
    // took OBS down with it.
    Event e;
    e.type = EventType::cue_error;
    e.message = std::string("bad \xff\xfe byte");
    std::string f;
    REQUIRE_NOTHROW(f = sse_frame(e, 1));
    auto j = nlohmann::json::parse(f.substr(f.find("data: ") + 6));
    // The readable halves survive and the bad bytes become U+FFFD, one per
    // byte: asserting the exact string, because "the field is there" would
    // pass just as well on a message that lost everything after the first byte.
    REQUIRE(j["message"] == "bad \xEF\xBF\xBD\xEF\xBF\xBD byte");
}

TEST_CASE("dump_for_wire replaces bad bytes anywhere in the payload") {
    // Not only core events: the same helper serializes plugin_call replies and
    // the frames push_plugin_event writes, where the bytes are a plugin's or a
    // remote endpoint's, not ours.
    nlohmann::json j{{"body", std::string("\xff")}, {"nested", {{"k", std::string("ok\xfe")}}}};
    std::string s;
    REQUIRE_NOTHROW(s = dump_for_wire(j));
    auto back = nlohmann::json::parse(s);
    REQUIRE(back["body"] == "\xEF\xBF\xBD");
    REQUIRE(back["nested"]["k"] == "ok\xEF\xBF\xBD");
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

TEST_CASE("bus_level frames carry bus fields") {
    Event e;
    e.type = EventType::bus_level;
    e.bus_id = "main";
    e.volume = 0.5;
    e.mute = true;
    e.time = Ms{7};
    auto frame = sse_frame(e, 3);
    REQUIRE(frame.find("\"type\":\"bus_level\"") != std::string::npos);
    REQUIRE(frame.find("\"bus_id\":\"main\"") != std::string::npos);
    REQUIRE(frame.find("\"mute\":true") != std::string::npos);
}

TEST_CASE("bus_level throttles per bus like cue progress") {
    ProgressThrottle t;
    Event e;
    e.type = EventType::bus_level;
    e.bus_id = "main";
    e.time = Ms{0};
    REQUIRE(t.allow(e));
    e.time = Ms{50};
    REQUIRE_FALSE(t.allow(e));
    e.bus_id = "other";               // different bus: own key
    REQUIRE(t.allow(e));
    e.bus_id = "main";
    e.time = Ms{150};
    REQUIRE(t.allow(e));
}

TEST_CASE("playhead frames say whether the move was a select or an advance") {
    Event e;
    e.type = EventType::playhead_moved;
    e.cue_id = "c2"; e.list_id = "L";

    auto body = [](const Event& ev) {
        std::string f = sse_frame(ev, 1);
        return nlohmann::json::parse(f.substr(f.find("data: ") + 6));
    };

    REQUIRE(body(e)["cause"] == "select");   // the struct default
    e.cause = PlayheadCause::advance;
    REQUIRE(body(e)["cause"] == "advance");
}
