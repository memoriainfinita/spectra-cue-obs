// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/audio_reader.h>

#include <algorithm>
#include <limits>

namespace spectra::host {

namespace {
// The widest layout libobs carries (SPEAKERS_7POINT1).
constexpr std::size_t kMaxChannels = 8;
}   // namespace

AudioReader::AudioReader(std::unique_ptr<AudioSource> src, ReaderRegion region)
    : src_(std::move(src)), region_(region) {
    pos_ = region_.in;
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

bool AudioReader::prime() {
    const std::size_t chans = std::min(src_->channels(), kMaxChannels);
    if (ring_cap_ == 0 || chans == 0) return false;
    for (std::size_t ch = 0; ch < chans; ++ch)
        if (ring_[ch].size() != ring_cap_) ring_[ch].assign(ring_cap_, 0.0f);

    const bool inside = looping() && pos_ >= loop_start() && pos_ < loop_end();
    std::int64_t start = pos_;
    if (inside && loop_end() - loop_start() <= static_cast<std::int64_t>(ring_cap_)) {
        // The whole loop lives in RAM, so the seam costs nothing. Load past the
        // loop end as far as the ring reaches: devamp walks out of the region
        // and would otherwise fall off the end of the window.
        start = loop_start();
        resident_ = true;
    } else {
        resident_ = false;
    }
    const std::int64_t span = out_point() - start;
    if (span <= 0) { primed_ = false; resident_ = false; ring_len_ = 0; return false; }
    const std::size_t want = static_cast<std::size_t>(
        std::min<std::int64_t>(static_cast<std::int64_t>(ring_cap_), span));

    src_->seek(start);
    src_pos_ = start;
    ring_first_ = start;
    ring_len_ = 0;
    const std::size_t got = write_from_source(start, want, chans);

    primed_ = got > 0;
    if (!primed_) resident_ = false;
    return primed_;
}

std::size_t AudioReader::write_from_source(std::int64_t at, std::size_t frames,
                                           std::size_t chans) {
    std::size_t total = 0;
    while (total < frames) {
        const std::int64_t abs = at + static_cast<std::int64_t>(total);
        const std::size_t slot = static_cast<std::size_t>(abs % static_cast<std::int64_t>(ring_cap_));
        const std::size_t chunk = std::min(frames - total, ring_cap_ - slot);
        float* dst[kMaxChannels];
        for (std::size_t ch = 0; ch < chans; ++ch) dst[ch] = ring_[ch].data() + slot;
        const std::size_t got = src_->read(chunk, dst);
        total += got;
        ring_len_ += got;
        src_pos_ += static_cast<std::int64_t>(got);
        if (got < chunk) break;   // the source ran out
    }
    return total;
}

std::size_t AudioReader::ring_ahead() const {
    const std::int64_t ahead = ring_first_ + static_cast<std::int64_t>(ring_len_) - pos_;
    return ahead > 0 ? static_cast<std::size_t>(ahead) : 0;
}

bool AudioReader::needs_refill() const {
    // A resident reader never refills: its window is the whole loop and the
    // playhead circles inside it. Refilling would slide that window away.
    return primed_ && !resident_ && !finished_ && pos_ < out_point();
}

std::size_t AudioReader::refill() {
    if (!needs_refill()) return 0;
    const std::size_t chans = std::min(src_->channels(), kMaxChannels);
    if (pos_ > ring_first_) {
        const std::int64_t drop = std::min<std::int64_t>(
            pos_ - ring_first_, static_cast<std::int64_t>(ring_len_));
        ring_first_ += drop;
        ring_len_ -= static_cast<std::size_t>(drop);
    }
    const std::int64_t next = ring_first_ + static_cast<std::int64_t>(ring_len_);
    const std::int64_t span = out_point() - next;
    if (span <= 0 || ring_len_ >= ring_cap_) return 0;
    const std::size_t want = static_cast<std::size_t>(
        std::min<std::int64_t>(static_cast<std::int64_t>(ring_cap_ - ring_len_), span));
    if (src_pos_ != next) {
        src_->seek(next);
        src_pos_ = next;
    }
    return write_from_source(next, want, chans);
}

std::size_t AudioReader::ring_read_possible(std::int64_t index) const {
    if (index < ring_first_) return 0;
    const std::int64_t avail = ring_first_ + static_cast<std::int64_t>(ring_len_) - index;
    return avail > 0 ? static_cast<std::size_t>(avail) : 0;
}

std::size_t AudioReader::ring_read(std::int64_t index, std::size_t frames,
                                   float* const* out, std::size_t offset,
                                   std::size_t chans) const {
    if (index < ring_first_) return 0;
    const std::int64_t avail = ring_first_ + static_cast<std::int64_t>(ring_len_) - index;
    if (avail <= 0) return 0;
    const std::size_t n = static_cast<std::size_t>(
        std::min<std::int64_t>(static_cast<std::int64_t>(frames), avail));
    // Storage is anchored at absolute index 0, not at the window start, so
    // dropping the front of the window moves no data.
    const std::int64_t cap = static_cast<std::int64_t>(ring_cap_);
    for (std::size_t ch = 0; ch < chans; ++ch)
        for (std::size_t i = 0; i < n; ++i)
            out[ch][offset + i] =
                ring_[ch][static_cast<std::size_t>((index + static_cast<std::int64_t>(i)) % cap)];
    return n;
}

void AudioReader::set_position(std::int64_t index) {
    pos_ = index;
    finished_ = false;
    if (primed_ && index >= ring_first_ &&
        index < ring_first_ + static_cast<std::int64_t>(ring_len_))
        return;
    ring_len_ = 0;
    primed_ = false;
    resident_ = false;
}

void AudioReader::set_region(ReaderRegion region) {
    region_ = region;
    loops_done_ = 0;
    devamped_ = false;
    // The window that was loaded may span the wrong region now, so residency is
    // dropped and recomputed by the next prime rather than assumed to hold.
    resident_ = false;
    set_position(pos_);
}

AudioReader::ReadState AudioReader::read(std::size_t frames, float* const* out) {
    const std::size_t chans = std::min(src_->channels(), kMaxChannels);
    std::size_t filled = 0;
    bool hit_end = false;
    bool dry = false;

    if (!primed_) {
        dry = true;
    } else {
        while (filled < frames) {
            if (finished_) break;
            if (looping() && pos_ == loop_end()) {
                // Exact equality, not "past the end": a seek that lands outside
                // the region is a move, not a wrap.
                ++loops_done_;
                pos_ = loop_start();
                // A resident ring holds the whole region, so the wrap is free.
                // A streaming one holds a window ahead of where the playhead
                // just jumped back from, and refilling only ever moves forward:
                // without dropping it here the reader is silent from the first
                // wrap on, which is what the smoke in s119 heard.
                if (!resident_ && ring_read_possible(pos_) == 0) {
                    ring_len_ = 0;
                    primed_ = false;
                    dry = true;
                    break;
                }
                continue;
            }
            const bool inside = looping() && pos_ >= loop_start() && pos_ < loop_end();
            const std::int64_t stop = inside ? loop_end() : out_point();
            const std::int64_t room = stop - pos_;
            if (room <= 0) {
                finished_ = true;
                hit_end = true;
                break;
            }
            const std::size_t want = static_cast<std::size_t>(
                std::min<std::int64_t>(static_cast<std::int64_t>(frames - filled), room));
            const std::size_t got = ring_read(pos_, want, out, filled, chans);
            pos_ += static_cast<std::int64_t>(got);
            filled += got;
            if (got < want) {   // the ring ran out before the region did
                dry = true;
                break;
            }
        }
    }

    for (std::size_t ch = 0; ch < chans; ++ch)
        std::fill(out[ch] + filled, out[ch] + frames, 0.0f);

    if (hit_end) return ReadState::exhausted;
    return dry ? ReadState::underrun : ReadState::ok;
}

}   // namespace spectra::host
