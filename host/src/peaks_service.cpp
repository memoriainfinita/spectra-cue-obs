// SPDX-License-Identifier: GPL-3.0
#include <peaks_service.h>

#include <algorithm>

namespace spectra::host {

namespace {
constexpr std::size_t kMaxChannels = 8;
constexpr std::size_t kChunk = 4096;
}   // namespace

std::vector<PeakBin> compute_peaks(AudioSource& src, std::size_t bins, std::size_t channel) {
    const std::int64_t length = src.length();
    if (length <= 0) return {};
    return compute_peaks_range(src, 0, length, bins, static_cast<int>(channel));
}

std::vector<PeakBin> compute_peaks_range(AudioSource& src, std::int64_t from, std::int64_t to,
                                         std::size_t bins, int channel) {
    if (bins == 0) return {};
    const std::size_t chans = std::min(src.channels(), kMaxChannels);
    if (chans == 0) return {};
    const std::int64_t end = src.length();
    if (from < 0) from = 0;
    if (to <= from) return {};
    if (end > 0 && to > end) to = end;
    const std::int64_t length = to - from;
    if (length <= 0) return {};
    // Below zero, or past what the file has, means the average of every channel:
    // that is the single lane the unsplit view draws.
    const bool mix = channel < 0 || static_cast<std::size_t>(channel) >= chans;
    const std::size_t ch_index = mix ? 0 : static_cast<std::size_t>(channel);
    if (!src.seek(from)) return {};

    std::vector<PeakBin> out(bins, PeakBin{0.0f, 0.0f});
    std::vector<float> buf[kMaxChannels];
    float* planes[kMaxChannels];
    for (std::size_t ch = 0; ch < chans; ++ch) {
        buf[ch].assign(kChunk, 0.0f);
        planes[ch] = buf[ch].data();
    }

    std::int64_t pos = 0;
    while (pos < length) {
        const std::size_t want = static_cast<std::size_t>(
            std::min<std::int64_t>(static_cast<std::int64_t>(kChunk), length - pos));
        const std::size_t got = src.read(want, planes);
        if (got == 0) break;
        for (std::size_t i = 0; i < got; ++i) {
            float v = buf[ch_index][i];
            if (mix) {
                float sum = 0.0f;
                for (std::size_t ch = 0; ch < chans; ++ch) sum += buf[ch][i];
                v = sum / static_cast<float>(chans);
            }
            // Which column this sample belongs to, from its absolute index, so
            // the last bin is not short by a rounding.
            const std::size_t bin = static_cast<std::size_t>(
                (pos + static_cast<std::int64_t>(i)) * static_cast<std::int64_t>(bins) / length);
            if (bin >= bins) continue;
            PeakBin& b = out[bin];
            b.min = std::min(b.min, v);
            b.max = std::max(b.max, v);
        }
        pos += static_cast<std::int64_t>(got);
    }
    return out;
}

}   // namespace spectra::host
