// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <nlohmann/json.hpp>

#include <spectra/cue_type.h>

namespace spectra { class Engine; }

namespace spectra::host {

struct SessionState;
class BusManager;

// Full resync document (spec: Snapshot). Composed ON THE ENGINE THREAD.
// Null session -> empty show_path; null bus manager -> empty bus_levels.
nlohmann::json snapshot_json(spectra::Engine& engine, const SessionState* session = nullptr,
                             BusManager* buses = nullptr);

// Descriptors of every registered cue-type (spec 3b §B). Fetched once per
// connection; not part of the snapshot. Registry is immutable after startup,
// so this may compose on any thread.
nlohmann::json descriptors_json(const spectra::CueTypeRegistry& registry);

}  // namespace spectra::host
