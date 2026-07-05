// SPDX-License-Identifier: GPL-3.0
// Guards the hand-authored smoke-test fixture (host/data/test-show.spectra):
// it must parse to one armed audio cue whose media path resolves to a file
// that exists next to the show. The plugin's smoke harness loads this show,
// so a broken fixture would only surface as a silent GO in OBS.
#include <catch2/catch_amalgamated.hpp>
#include <spectra/show_io.h>

#include <filesystem>

#ifndef SPECTRA_HOST_DATA_DIR
#define SPECTRA_HOST_DATA_DIR ""
#endif

using namespace spectra;

TEST_CASE("bundled smoke-test show parses and resolves its media") {
    std::filesystem::path show = std::filesystem::path(SPECTRA_HOST_DATA_DIR) / "test-show.spectra";
    REQUIRE(std::filesystem::exists(show));

    auto res = load_show(show);
    REQUIRE(res.ok);
    REQUIRE(res.show.lists.size() == 1);
    REQUIRE(res.show.lists[0].cues.size() == 1);

    const Cue& c = res.show.lists[0].cues[0];
    REQUIRE(c.type == "audio");
    REQUIRE(c.armed);

    // load_show resolves a path-like relative target against the show dir.
    REQUIRE_FALSE(c.target.empty());
    REQUIRE(std::filesystem::exists(c.target));
}
