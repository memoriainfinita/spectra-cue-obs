// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/audio_params.h>

#include <algorithm>
#include <cmath>

namespace spectra::host {

AudioParams audio_params_from_cue(const spectra::Cue& cue) {
    AudioParams p;
    p.file = cue.target;
    const auto& j = cue.params;
    // Playback count. New schema: an explicit "loop" bool (infinite = 0) plus an
    // optional finite "play_count" (>=1). Legacy shows (no "loop" key) stored an
    // int play_count where 0 meant loop and anything else meant a single play;
    // that mapping is preserved so old shows are unchanged.
    if (j.contains("loop")) {
        p.play_count = j.value("loop", false) ? 0 : std::max(1, j.value("play_count", 1));
    } else {
        p.play_count = j.value("play_count", 1) == 0 ? 0 : 1;
    }
    p.rate = j.value("rate", 1.0);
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
    p.fade_out = cue.fade_out;
    p.media_in = Ms{j.value("media_in_ms", 0)};
    if (j.contains("media_out_ms")) p.media_out = Ms{j["media_out_ms"].get<int64_t>()};
    if (j.contains("loop_start_ms")) p.loop_start = Ms{j["loop_start_ms"].get<int64_t>()};
    if (j.contains("loop_end_ms")) p.loop_end = Ms{j["loop_end_ms"].get<int64_t>()};
    p.loop_count = j.value("loop_count", 0);
    // Loop on + a finite loop_count with no loop region == play the whole clip N
    // times. Fold it into play_count so the finite-play machinery (duration,
    // progress, counting) applies. A real region (explicit handles or an out that
    // makes [in,out] a loop) keeps play_count 0 and uses the region loop. Mirrors
    // MediaPlayback::setup_region's has_region test (loop_end defaults to out).
    Ms r_ls = p.loop_start.value_or(p.media_in);
    Ms r_le = p.loop_end.value_or(p.media_out.value_or(Ms{0}));
    if (p.play_count == 0 && p.loop_count >= 1 && !(r_le > r_ls)) {
        p.play_count = p.loop_count;
        p.loop_count = 0;
    }
    // Automation lanes (spec 2026-07-27). One lane per known target (first wins),
    // unknown targets dropped, points clamped to the target range and sorted.
    // Legacy volume_envelope (no automation key) is read as a volume lane.
    auto parse_points = [](const nlohmann::json& arr, double lo, double hi) {
        std::vector<EnvPoint> pts;
        for (const auto& pt : arr) {
            if (!pt.is_array() || pt.size() < 2) continue;
            long long ms = pt[0].get<long long>();
            double v = pt[1].get<double>();
            if (ms < 0) ms = 0;
            v = v < lo ? lo : v > hi ? hi : v;
            pts.push_back(EnvPoint{Ms{ms}, v});
        }
        std::sort(pts.begin(), pts.end(),
                  [](const EnvPoint& a, const EnvPoint& b) { return a.pos < b.pos; });
        return pts;
    };
    auto has_lane = [&p](const std::string& t) {
        for (const auto& l : p.automation) if (l.target == t) return true;
        return false;
    };
    if (j.contains("automation") && j["automation"].is_array()) {
        for (const auto& lane : j["automation"]) {
            if (!lane.is_object() || !lane.contains("target") || !lane.contains("points")) continue;
            std::string target = lane["target"].get<std::string>();
            auto range = automation_target_range(target);
            if (!range || has_lane(target)) continue;   // unknown or duplicate
            p.automation.push_back(
                AutomationLane{target, parse_points(lane["points"], range->first, range->second)});
        }
    } else if (j.contains("volume_envelope") && j["volume_envelope"].is_array()) {
        auto range = *automation_target_range("volume");
        p.automation.push_back(
            AutomationLane{"volume", parse_points(j["volume_envelope"], range.first, range.second)});
    }
    return p;
}

std::optional<std::pair<double, double>> automation_target_range(const std::string& target) {
    // Registry of automatable targets. Future visual targets (opacity, position,
    // scale) join here when wired; for now only audio lanes are live.
    if (target == "volume") return std::make_pair(0.0, 1.0);
    if (target == "pan") return std::make_pair(-1.0, 1.0);
    return std::nullopt;
}

std::vector<EnvPoint> lane_points(const std::vector<AutomationLane>& lanes,
                                  const std::string& target) {
    for (const auto& l : lanes) if (l.target == target) return l.points;
    return {};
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
