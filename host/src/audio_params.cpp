// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/audio_params.h>

#include <algorithm>
#include <cmath>

namespace spectra::host {

AudioParams audio_params_from_cue(const spectra::Cue& cue) {
    AudioParams p;
    p.file = cue.target;
    const auto& j = cue.params;
    // Playback is a bool "loop": ffmpeg_source has no native "play N times"
    // (finite N deferred), so only loop-vs-once is meaningful. Legacy shows
    // stored an int play_count where 0 meant loop and anything else meant once.
    bool loop = j.contains("loop") ? j.value("loop", false)
                                   : j.value("play_count", 1) == 0;
    p.play_count = loop ? 0 : 1;
    p.rate = j.value("rate", 1.0);
    p.preserve_pitch = j.value("preserve_pitch", true);
    p.bus = j.value("bus", std::string(spectra::kMainBusId));
    // Multi-bus sends (spec 2026-07-13). Migration: an explicit "sends" wins;
    // a legacy single "bus" becomes one send at unity (volume stays the master);
    // neither -> one send to main.
    if (j.contains("sends") && j["sends"].is_array()) {
        for (const auto& s : j["sends"]) {
            Send snd;
            snd.bus = s.value("bus", std::string(spectra::kMainBusId));
            snd.level = static_cast<float>(s.value("level", 1.0));
            p.sends.push_back(snd);
        }
    } else if (j.contains("bus")) {
        p.sends.push_back(Send{j.value("bus", std::string(spectra::kMainBusId)), 1.0f});
    }
    if (p.sends.empty())
        p.sends.push_back(Send{std::string(spectra::kMainBusId), 1.0f});
    if (j.contains("volume")) {
        p.volume = static_cast<float>(j["volume"].get<double>());
    } else if (j.contains("levels")) {
        // Legacy v1 matrix: derive the master volume; routing now lives in
        // the bus, so the mask is dropped and legacy monitoring is ignored.
        p.volume = master_volume_from_levels(
            j["levels"].get<std::vector<std::vector<double>>>());
    }
    p.fade_in = cue.fade_in;  // FadeSpec lives on the Cue, not in params
    p.media_in = Ms{j.value("media_in_ms", 0)};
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
