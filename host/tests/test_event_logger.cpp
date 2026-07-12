// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <nlohmann/json.hpp>
#include <spectra/cue.h>
#include <spectra/events.h>
#include <spectra/show.h>
#include <spectra_host/event_logger.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace spectra;
using namespace spectra::host;

namespace {
std::filesystem::path temp_log_path(const std::string& stem) {
    auto p = std::filesystem::temp_directory_path() /
             ("spectra-test-" + stem + ".log");
    std::error_code ec;
    std::filesystem::remove(p, ec);
    return p;
}
std::vector<std::string> read_lines(const std::filesystem::path& p) {
    std::vector<std::string> out;
    std::ifstream in(p);
    for (std::string line; std::getline(in, line);)
        if (!line.empty()) out.push_back(line);
    return out;
}
}  // namespace

TEST_CASE("EventLogger degrades to no-op on unopenable path") {
    EventBus bus;
    // A path whose parent directory does not exist and is not created.
    std::filesystem::path bad = std::filesystem::temp_directory_path() /
        "spectra-no-such-dir-xyz" / "nope" / "x.log";
    std::error_code ec;
    std::filesystem::remove_all(bad.parent_path().parent_path(), ec);
    EventLogger logger(bus, bad, {});
    REQUIRE_FALSE(logger.active());
    // Emitting must not crash.
    Event e; e.type = EventType::cue_started; e.cue_id = "c1";
    bus.emit(e);
}

TEST_CASE("EventLogger opens the file and is active") {
    EventBus bus;
    auto path = temp_log_path("active");
    {
        EventLogger logger(bus, path, {});
        REQUIRE(logger.active());
    }
    REQUIRE(std::filesystem::exists(path));
}

TEST_CASE("EventLogger writes one JSONL line per non-spam event") {
    EventBus bus;
    auto path = temp_log_path("jsonl");
    {
        EventLogger logger(bus, path, {});
        Event started; started.type = EventType::cue_started; started.cue_id = "c1";
        bus.emit(started);
        Event progress; progress.type = EventType::cue_progress; progress.cue_id = "c1";
        bus.emit(progress);                 // filtered
        Event level; level.type = EventType::bus_level; level.bus_id = "main";
        bus.emit(level);                    // filtered
        Event broken; broken.type = EventType::cue_broken; broken.cue_id = "c1";
        broken.message = "file missing";
        bus.emit(broken);
    }  // dtor flushes + joins the writer
    auto lines = read_lines(path);
    REQUIRE(lines.size() == 2);
    auto j0 = nlohmann::json::parse(lines[0]);
    REQUIRE(j0["ev"] == "cue_started");
    REQUIRE(j0.contains("t"));
    REQUIRE(j0.contains("rel"));
    auto j1 = nlohmann::json::parse(lines[1]);
    REQUIRE(j1["ev"] == "cue_broken");
    REQUIRE(j1["msg"] == "file missing");
}

TEST_CASE("EventLogger rel resets on show_loaded") {
    EventBus bus;
    auto path = temp_log_path("rel");
    {
        EventLogger logger(bus, path, {});
        Event loaded; loaded.type = EventType::show_loaded;
        bus.emit(loaded);
        Event started; started.type = EventType::cue_started; started.cue_id = "c1";
        bus.emit(started);
    }
    auto lines = read_lines(path);
    REQUIRE(lines.size() == 2);
    auto loaded = nlohmann::json::parse(lines[0]);
    auto started = nlohmann::json::parse(lines[1]);
    REQUIRE(loaded["rel"].get<long long>() >= 0);
    REQUIRE(started["rel"].get<long long>() >= loaded["rel"].get<long long>());
    // show_loaded resets t0, so its own rel is ~0.
    REQUIRE(loaded["rel"].get<long long>() <= 50);
}

TEST_CASE("EventLogger enriches events with cue number and name") {
    EventBus bus;
    auto path = temp_log_path("enrich");
    {
        EventLogger logger(bus, path, {});
        Cue c = Cue::make("3", "audio");
        c.name = "Intro music";
        const std::string id = c.id;
        Show show;
        CueList list;                       // Show holds lists, not a flat cues vector
        list.cues.push_back(c);
        show.lists.push_back(list);
        logger.refresh_index(show);         // direct call, no engine

        Event started; started.type = EventType::cue_started; started.cue_id = id;
        bus.emit(started);
    }
    auto lines = read_lines(path);
    REQUIRE(lines.size() == 1);
    auto j = nlohmann::json::parse(lines[0]);
    REQUIRE(j["cue"] == "3");
    REQUIRE(j["name"] == "Intro music");
}
