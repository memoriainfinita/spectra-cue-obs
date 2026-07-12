// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/events.h>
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
