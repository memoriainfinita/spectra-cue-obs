// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <nlohmann/json.hpp>

namespace spectra { class Engine; }

namespace spectra::host {

// Full resync document (spec: Snapshot). Composed ON THE ENGINE THREAD.
nlohmann::json snapshot_json(spectra::Engine& engine);

}  // namespace spectra::host
