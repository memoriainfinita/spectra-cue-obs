// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <spectra/cue.h>
#include <spectra_host/obs_backend.h>

namespace spectra::host {

constexpr double kMinusInfDb = -96.0;

struct AudioParams {
    std::string file;
    int play_count{1};        // 0 = infinite loop; otherwise plays once (finite N>1 deferred)
    double rate{1.0};
    bool preserve_pitch{true};
    std::vector<std::vector<double>> levels;  // rows=file channels, cols=output tracks
    MonitoringType monitoring{MonitoringType::none};
    std::optional<spectra::FadeSpec> fade_in;  // ramp 0 -> master over start (design §1b)
};

AudioParams audio_params_from_cue(const spectra::Cue& cue, MonitoringType default_monitoring);
std::uint32_t track_mask_from_levels(const std::vector<std::vector<double>>& levels);
float master_volume_from_levels(const std::vector<std::vector<double>>& levels);

}  // namespace spectra::host
