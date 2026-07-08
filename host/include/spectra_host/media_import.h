// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <filesystem>
#include <string>

namespace spectra::host {

// Result of importing a picked media file into a show. `target` is absolute
// (the in-memory cue target convention); save relativizes it under the show.
struct ImportResult {
    std::filesystem::path target;
    std::string name;
    bool copied{false};
    bool ok{true};
};

// Copy `src` into `show_dir/media/` and return an absolute target, unless the
// file already lives under `show_dir` (then reference it in place). Names that
// collide with a different existing file get a `-N` suffix; never overwrites.
ImportResult import_into_show(const std::filesystem::path& src,
                              const std::filesystem::path& show_dir);

// Given a user-picked .spectra path, return the path inside a per-show bundle
// folder named after the show, so each show owns its folder (with media/). If
// the file already sits in a folder of its own name, it is returned unchanged
// (no double-nesting on re-save).
std::filesystem::path show_bundle_path(const std::filesystem::path& picked);

}  // namespace spectra::host
