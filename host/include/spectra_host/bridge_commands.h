// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <filesystem>
#include <string>

#include <nlohmann/json.hpp>

namespace spectra { class Engine; }

namespace spectra::host {

struct CommandResult {
    bool ok{false};
    std::string error;
};

// Runs ON THE ENGINE THREAD (the transport posts it). ok=true means accepted
// and executed against the engine's queue semantics; outcomes still travel as
// events (spec: the UI never assumes success). open_show is transport-only
// (needs the Qt file dialog) and is rejected here.
CommandResult apply_command(spectra::Engine& engine, const nlohmann::json& body);

// Load + Engine::load_show + playhead to the first cue of the active list
// (user decision: QLab behavior). Runs on the engine thread.
CommandResult open_show_on_engine(spectra::Engine& engine, const std::filesystem::path& path);

nlohmann::json result_json(const CommandResult& r);

}  // namespace spectra::host
