// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <spectra/cue.h>
#include <spectra/show.h>   // kMainBusId
#include <spectra_host/envelope.h>
#include <spectra_host/obs_backend.h>

namespace spectra::host {

constexpr double kMinusInfDb = -96.0;

struct Send {
    std::string bus{spectra::kMainBusId};
    float level{1.0f};   // linear trim into the bus, 1.0 = unity
};

// One automation lane: a targeted parameter and its points over file ms.
struct AutomationLane {
    std::string target;
    std::vector<EnvPoint> points;
};

// Routing left the cue (spec 3b §A): monitoring and the level matrix are bus
// properties now. A cue carries its sends and its master volume inside the mix.
struct AudioParams {
    std::string file;
    int play_count{1};        // 0 = infinite loop; otherwise plays once
    double rate{1.0};         // varispeed; pitch shifts with speed (no time-stretch)
    std::vector<Send> sends;  // multi-bus sends; each with its own linear trim
    float volume{1.0f};       // master: multiplies every send
    std::optional<spectra::FadeSpec> fade_in;
    std::optional<spectra::FadeSpec> fade_out;
    spectra::Ms media_in{0};   // in-point into the file (spec 3c-3b)
    // Out-point into the file, absolute. Empty = play to the end of the file.
    std::optional<spectra::Ms> media_out{};
    // Loop region inside the clip, absolute file ms. Empty start = media_in,
    // empty end = media_out. Only honored when play_count == 0 (Loop on).
    std::optional<spectra::Ms> loop_start{};
    std::optional<spectra::Ms> loop_end{};
    // Finite loop-region repeats. 0 = infinite (vamp until devamp). Only honored
    // with play_count == 0 and an explicit region (loop_start && loop_end).
    int loop_count{0};
    // Automation lanes (spec 2026-07-27). Each lane targets a parameter; points
    // are absolute file ms. Empty = no automation. A legacy volume_envelope in
    // params is read as a volume lane (retrocompat).
    std::vector<AutomationLane> automation;
};

AudioParams audio_params_from_cue(const spectra::Cue& cue);

// Registry of automatable targets: {min, max} value range, or nullopt if the
// target is not known/wired. Future visual targets (opacity, position, scale)
// join here when implemented.
std::optional<std::pair<double, double>> automation_target_range(const std::string& target);

// Points of the lane with this target, or empty if absent.
std::vector<EnvPoint> lane_points(const std::vector<AutomationLane>& lanes, const std::string& target);

// Legacy v1 helpers: params written before buses carried a level matrix.
// The parser derives the master volume from it; the mask helper stays for
// its tests only.
std::uint32_t track_mask_from_levels(const std::vector<std::vector<double>>& levels);
float master_volume_from_levels(const std::vector<std::vector<double>>& levels);

}  // namespace spectra::host
