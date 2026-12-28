// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <spectra_host/file_stamp.h>

using spectra::host::file_stamp;
namespace fs = std::filesystem;

namespace {
void write(const fs::path& p, const std::string& text) {
    std::ofstream(p, std::ios::binary | std::ios::trunc) << text;
}
}   // namespace

TEST_CASE("the stamp of a file changes when its content is replaced") {
    // Not ASCII on purpose: the path travels as UTF-8.
    const std::string name = "spectra_stamp_\xC3\xB1.wav";
    const fs::path p = fs::temp_directory_path() / fs::u8path(name);
    const std::string file = p.u8string();
    write(p, "one");
    const auto when = fs::last_write_time(p);
    const std::string first = file_stamp(file);
    REQUIRE_FALSE(first.empty());
    REQUIRE(file_stamp(file) == first);

    // Same length, later date.
    write(p, "two");
    fs::last_write_time(p, when + std::chrono::seconds(2));
    REQUIRE(file_stamp(file) != first);

    // Same date, other length: a copy that keeps the date of its original.
    write(p, "longer");
    fs::last_write_time(p, when);
    REQUIRE(file_stamp(file) != first);

    fs::remove(p);
    REQUIRE(file_stamp(file).empty());
}
