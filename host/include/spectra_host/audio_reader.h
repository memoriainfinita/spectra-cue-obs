// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <memory>

#include <spectra_host/audio_source.h>

namespace spectra::host {

// All bounds are sample indices into the decoded stream. -1 means "not set":
// out defaults to the end of the source, and the loop handles default to the
// in point and the out point.
struct ReaderRegion {
    std::int64_t in{0};
    std::int64_t out{-1};
    std::int64_t loop_start{-1};
    std::int64_t loop_end{-1};
    int loop_count{0};    // finite region repeats; 0 = infinite
    int play_count{1};    // 0 = infinite
};

class AudioReader {
public:
    enum class ReadState { ok, exhausted, underrun };

    AudioReader(std::unique_ptr<AudioSource> src, ReaderRegion region);

    // Always fills `frames`, zero-padding what it has no material for. The seam
    // is resolved inside the block: a loop wrap is a concatenation, never a
    // partial block.
    ReadState read(std::size_t frames, float* const* out);

    std::int64_t position() const { return pos_; }
    int loops_done() const { return loops_done_; }
    void set_position(std::int64_t index);
    void devamp() { devamped_ = true; }
    bool vamping() const { return looping() && !devamped_; }
    const ReaderRegion& region() const { return region_; }
    AudioSource& source() { return *src_; }

private:
    bool looping() const;
    std::int64_t loop_start() const;
    std::int64_t loop_end() const;
    std::int64_t out_point() const;

    std::unique_ptr<AudioSource> src_;
    ReaderRegion region_;
    std::int64_t pos_{0};
    int loops_done_{0};
    bool devamped_{false};
    bool finished_{false};
};

}   // namespace spectra::host
