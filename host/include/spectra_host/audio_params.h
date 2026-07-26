// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <optional>
#include <string>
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
    // Volume automation, absolute file ms, 0..1 multiplier of the master
    // (spec 2026-07-25). Empty = flat unity. Sorted by pos ascending.
    std::vector<EnvPoint> volume_envelope;
};

AudioParams audio_params_from_cue(const spectra::Cue& cue);

// Legacy v1 helpers: params written before buses carried a level matrix.
// The parser derives the master volume from it; the mask helper stays for
// its tests only.
std::uint32_t track_mask_from_levels(const std::vector<std::vector<double>>& levels);
float master_volume_from_levels(const std::vector<std::vector<double>>& levels);

}  // namespace spectra::host
