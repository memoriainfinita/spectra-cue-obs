// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/audio_reader.h>

#include <algorithm>
#include <limits>

namespace spectra::host {

AudioReader::AudioReader(std::unique_ptr<AudioSource> src, ReaderRegion region)
    : src_(std::move(src)), region_(region) {
    pos_ = region_.in;
    src_->seek(pos_);
}

std::int64_t AudioReader::out_point() const {
    std::int64_t end = region_.out >= 0 ? region_.out : src_->length();
    if (end < 0) end = std::numeric_limits<std::int64_t>::max();
    return end;
}

std::int64_t AudioReader::loop_start() const {
    return region_.loop_start >= 0 ? region_.loop_start : region_.in;
}

std::int64_t AudioReader::loop_end() const {
    return region_.loop_end >= 0 ? region_.loop_end : out_point();
}

bool AudioReader::looping() const {
    if (devamped_) return false;
    if (region_.play_count != 0) return false;
    if (loop_end() <= loop_start()) return false;
    return region_.loop_count == 0 || loops_done_ < region_.loop_count - 1;
}

void AudioReader::set_position(std::int64_t index) {
    pos_ = index;
    finished_ = false;
    src_->seek(pos_);
}

AudioReader::ReadState AudioReader::read(std::size_t frames, float* const* out) {
    const std::size_t chans = src_->channels();
    std::size_t filled = 0;
    bool hit_end = false;

    while (filled < frames) {
        if (finished_) break;
        const std::int64_t stop = looping() ? loop_end() : out_point();
        std::int64_t room = stop - pos_;
        if (room <= 0) {
            if (looping()) {
                ++loops_done_;
                pos_ = loop_start();
                src_->seek(pos_);
                continue;
            }
            finished_ = true;
            hit_end = true;
            break;
        }
        std::size_t want = static_cast<std::size_t>(
            std::min<std::int64_t>(static_cast<std::int64_t>(frames - filled), room));
        // 8 is the widest layout libobs carries (SPEAKERS_7POINT1).
        float* dst[8];
        for (std::size_t ch = 0; ch < chans && ch < 8; ++ch) dst[ch] = out[ch] + filled;
        std::size_t got = src_->read(want, dst);
        pos_ += static_cast<std::int64_t>(got);
        filled += got;
        if (got < want) {   // the source ran out before the region did
            finished_ = true;
            hit_end = true;
            break;
        }
    }

    for (std::size_t ch = 0; ch < chans; ++ch)
        std::fill(out[ch] + filled, out[ch] + frames, 0.0f);

    return hit_end ? ReadState::exhausted : ReadState::ok;
}

}   // namespace spectra::host
