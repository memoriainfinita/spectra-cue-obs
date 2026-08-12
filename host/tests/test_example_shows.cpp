// SPDX-License-Identifier: GPL-3.0
// Guards the generated example shows (examples/shows/). They are committed
// artifacts of host/tools/make_example_shows.cpp: if the format moves and they
// are not regenerated, this is what says so.
//
// What these tests cannot reach: cue params are opaque to the core, so a param
// written under the wrong key is invisible here. It falls back to a default in
// silence rather than failing. Walking the tour in OBS is the only check for
// that, and the plan's last task is exactly that walk.
#include <catch2/catch_amalgamated.hpp>
#include <spectra/show_io.h>
#include <spectra_host/audio_params.h>

#include <filesystem>
#include <set>
#include <string>
#include <vector>

#ifndef SPECTRA_EXAMPLE_SHOWS_DIR
#define SPECTRA_EXAMPLE_SHOWS_DIR ""
#endif

using namespace spectra;
using namespace spectra::host;

namespace {
std::filesystem::path shows_dir() {
    return std::filesystem::path(SPECTRA_EXAMPLE_SHOWS_DIR);
}
}  // namespace

TEST_CASE("the tour show parses and its media resolves") {
    const auto path = shows_dir() / "01-tour.spectra";
    REQUIRE(std::filesystem::exists(path));

    auto res = load_show(path);
    REQUIRE(res.ok);
    REQUIRE(res.show.format_version == kShowFormatVersion);
    REQUIRE_FALSE(res.show.lists.empty());
    REQUIRE_FALSE(res.show.lists[0].cues.empty());

    // resolve_media only rewrites when the file is actually there, so an
    // existing absolute target is the proof that the relative path resolved.
    const Cue& first = res.show.lists[0].cues[0];
    REQUIRE(first.type == "audio");
    REQUIRE(std::filesystem::exists(first.target));
}
