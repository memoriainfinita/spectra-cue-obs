// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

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

    // Priming is what separates "has not started" from "ran dry while playing".
    // The clock never reads an unprimed reader; a reader that has been primed
    // and then runs out is the only thing an underrun can mean.
    bool prime();
    bool primed() const { return primed_; }
    // A loop region no larger than the ring is held whole and read in a circle,
    // so the seam runs off RAM. Anything longer streams and is consumed.
    bool resident() const { return resident_; }
    void set_ring_capacity(std::size_t frames) { ring_cap_ = frames; }
    // Extends the window from the source, forgetting what the playhead passed.
    // Called only by the prefetch thread: it does I/O and it allocates nothing.
    std::size_t refill();
    // What the window still holds ahead of the playhead. This, not the window
    // length, is what running dry is measured against.
    std::size_t ring_ahead() const;
    bool needs_refill() const;
    std::size_t ring_fill() const { return ring_len_; }
    std::size_t ring_capacity() const { return ring_cap_; }
    std::int64_t ring_first() const { return ring_first_; }

    std::int64_t position() const { return pos_; }
    int loops_done() const { return loops_done_; }
    void set_position(std::int64_t index);
    void set_region(ReaderRegion region);
    void devamp() { devamped_ = true; }
    bool vamping() const { return looping() && !devamped_; }
    const ReaderRegion& region() const { return region_; }
    AudioSource& source() { return *src_; }
    bool looping() const;
    // The resolved bounds, with the -1 defaults applied. Public because a voice
    // has to undo a loop wrap to know which file position a sample came from.
    std::int64_t loop_start() const;
    std::int64_t loop_end() const;
    std::int64_t out_point() const;

private:
    // Serves absolute source indices out of the ring. Returns frames served,
    // which is short when the window ends before the request does.
    // How many frames the window still holds from `index` on, zero when it
    // holds none.
    std::size_t ring_read_possible(std::int64_t index) const;
    std::size_t ring_read(std::int64_t index, std::size_t frames,
                          float* const* out, std::size_t offset, std::size_t chans) const;
    // Appends `frames` from the source at absolute index `at`, splitting the
    // write where the circle wraps. Returns frames stored.
    std::size_t write_from_source(std::int64_t at, std::size_t frames, std::size_t chans);

    std::unique_ptr<AudioSource> src_;
    ReaderRegion region_;
    std::int64_t pos_{0};
    int loops_done_{0};
    bool devamped_{false};
    bool finished_{false};

    std::vector<float> ring_[8];
    std::size_t ring_cap_{2 * 48000};   // 2 s at 48 kHz; ~768 KB stereo
    std::int64_t ring_first_{0};        // source index of ring_[ch][0]
    std::size_t ring_len_{0};
    std::int64_t src_pos_{0};           // index the source will deliver next
    bool primed_{false};
    bool resident_{false};
};

}   // namespace spectra::host
