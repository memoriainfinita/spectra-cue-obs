// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <string>

#include <nlohmann/json.hpp>
#include <spectra/show.h>

namespace spectra {

constexpr int kShowFormatVersion = 1;

struct ShowParseResult {
    bool ok{false};
    Show show;
    std::string error;
};

// Execution state (playhead, running cues) is never serialized:
// a show always opens cold (spec §3).
nlohmann::json show_to_json(const Show& show);
ShowParseResult show_from_json(nlohmann::json j);  // migrates old versions forward

}  // namespace spectra
