// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <filesystem>
#include <string>

#include <nlohmann/json.hpp>
#include <spectra/show.h>

namespace spectra {

constexpr int kShowFormatVersion = 3;

struct ShowParseResult {
    bool ok{false};
    Show show;
    std::string error;
};

// Execution state (playhead, running cues) is never serialized:
// a show always opens cold (spec §3).
nlohmann::json show_to_json(const Show& show);
ShowParseResult show_from_json(nlohmann::json j);  // migrates old versions forward

// Cue converters use the show-file schema; the bridge's edit_cue reuses them.
nlohmann::json cue_to_json(const Cue& c);
Cue cue_from_json(const nlohmann::json& j);

struct LoadResult {
    bool ok{false};
    Show show;
    std::string error;
};

// Atomic: tmp + rename, previous file rotated to .bak, autosave cleared.
bool save_show(const Show& show, const std::filesystem::path& path);
LoadResult load_show(const std::filesystem::path& path);

std::filesystem::path autosave_path(const std::filesystem::path& show_path);
bool autosave_show(const Show& show, const std::filesystem::path& show_path);
bool has_newer_autosave(const std::filesystem::path& show_path);

}  // namespace spectra
