// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/media_import.h>

#include <filesystem>
#include <fstream>

using namespace spectra::host;
namespace fs = std::filesystem;

namespace {
int g_counter = 0;
fs::path fresh_dir() {
    fs::path p = fs::temp_directory_path() /
                 ("spectra_media_test_" + std::to_string(g_counter++));
    fs::remove_all(p);
    fs::create_directories(p);
    return p;
}
void write_file(const fs::path& p, const std::string& body) {
    fs::create_directories(p.parent_path());
    std::ofstream(p) << body;
}
}  // namespace

TEST_CASE("import copies an external file into media/") {
    fs::path show = fresh_dir();
    fs::path ext = fresh_dir() / "clip.wav";
    write_file(ext, "A");

    ImportResult r = import_into_show(ext, show);
    REQUIRE(r.ok);
    REQUIRE(r.copied);
    REQUIRE(r.name == "clip.wav");
    REQUIRE(r.target == fs::absolute(show / "media" / "clip.wav"));
    REQUIRE(fs::exists(show / "media" / "clip.wav"));
}

TEST_CASE("import references a file already under the show folder without copying") {
    fs::path show = fresh_dir();
    fs::path inside = show / "media" / "loop.wav";
    write_file(inside, "B");

    ImportResult r = import_into_show(inside, show);
    REQUIRE(r.ok);
    REQUIRE_FALSE(r.copied);
    REQUIRE(r.target == fs::absolute(inside));
}

TEST_CASE("show_bundle_path wraps a picked file in a folder named after the show") {
    fs::path r = show_bundle_path("C:/shows/gala.spectra");
    REQUIRE(r == fs::path("C:/shows/gala/gala.spectra"));
}

TEST_CASE("show_bundle_path leaves an already-bundled file unchanged") {
    fs::path r = show_bundle_path("C:/shows/gala/gala.spectra");
    REQUIRE(r == fs::path("C:/shows/gala/gala.spectra"));
}

TEST_CASE("import gives a colliding name a unique suffix") {
    fs::path show = fresh_dir();
    write_file(show / "media" / "clip.wav", "existing");
    fs::path ext = fresh_dir() / "clip.wav";
    write_file(ext, "new");

    ImportResult r = import_into_show(ext, show);
    REQUIRE(r.ok);
    REQUIRE(r.copied);
    REQUIRE(r.name == "clip-1.wav");
    REQUIRE(fs::exists(show / "media" / "clip.wav"));
    REQUIRE(fs::exists(show / "media" / "clip-1.wav"));
}
