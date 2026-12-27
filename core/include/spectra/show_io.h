// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <filesystem>
#include <string>
#include <vector>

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

// Audio and video hold no duration of their own: it is the length of the window
// between media_in_ms and media_out_ms. An override would also schedule a hard
// stop, which cuts a looping cue.
bool is_media_cue(const Cue& c);

// Turns the duration of a media cue into its out-point, replacing the one it had.
// Children included; any other cue keeps its override.
void duration_to_media_out(Cue& c);

// A broken media target that load_show fixed by finding the filename
// under the show folder (recursive, shallowest match then alphabetical).
struct RelinkEntry {
    std::string cue_id;
    std::string old_target;
    std::string new_target;
};

struct LoadResult {
    bool ok{false};
    Show show;
    std::string error;
    std::vector<RelinkEntry> relinked;
};

// Atomic: tmp + rename, previous file rotated to .bak, autosave cleared.
bool save_show(const Show& show, const std::filesystem::path& path);
LoadResult load_show(const std::filesystem::path& path);

std::filesystem::path autosave_path(const std::filesystem::path& show_path);
bool autosave_show(const Show& show, const std::filesystem::path& show_path);
bool has_newer_autosave(const std::filesystem::path& show_path);

}  // namespace spectra
