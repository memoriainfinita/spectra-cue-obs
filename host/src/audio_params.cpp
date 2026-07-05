// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/audio_params.h>

#include <algorithm>
#include <cmath>

namespace spectra::host {

static MonitoringType mon_parse(const std::string& s, MonitoringType fallback) {
    if (s == "none") return MonitoringType::none;
    if (s == "monitor_only") return MonitoringType::monitor_only;
    if (s == "monitor_and_output") return MonitoringType::monitor_and_output;
    return fallback;
}

AudioParams audio_params_from_cue(const spectra::Cue& cue, MonitoringType default_monitoring) {
    AudioParams p;
    p.file = cue.target;
    const auto& j = cue.params;
    p.play_count = j.value("play_count", 1);
    p.rate = j.value("rate", 1.0);
    p.preserve_pitch = j.value("preserve_pitch", true);
    if (j.contains("levels")) p.levels = j["levels"].get<std::vector<std::vector<double>>>();
    p.monitoring = mon_parse(j.value("monitoring", std::string()), default_monitoring);
    p.fade_in = cue.fade_in;  // FadeSpec lives on the Cue, not in params
    return p;
}

std::uint32_t track_mask_from_levels(const std::vector<std::vector<double>>& levels) {
    std::uint32_t mask = 0;
    for (const auto& row : levels)
        for (std::size_t col = 0; col < row.size() && col < 6; ++col)
            if (row[col] > kMinusInfDb) mask |= (1u << col);
    return mask;
}

float master_volume_from_levels(const std::vector<std::vector<double>>& levels) {
    double loudest = kMinusInfDb;
    for (const auto& row : levels)
        for (double db : row) loudest = std::max(loudest, db);
    if (loudest <= kMinusInfDb) return 1.0f;                 // no matrix: full volume
    return static_cast<float>(std::pow(10.0, loudest / 20.0));
}

}  // namespace spectra::host
