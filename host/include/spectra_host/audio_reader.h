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
    // Decided at prime time, and only prime can set it: a cue primed with its
    // head before the region is primed as streaming even when the region would
    // fit.
    bool resident() const { return resident_; }
    // Whether the region would fit the ring at all, and whether the window has
    // come to hold it. The second is what actually decides that a wrap costs
    // nothing, and a streaming reader reaches it by refilling -- see refill().
    bool region_fits_ring() const;
    bool holds_whole_region() const;
    void set_ring_capacity(std::size_t frames) { ring_cap_ = frames; }
    // A region too long to be held whole keeps its HEAD aside instead, so the
    // wrap is served from RAM while the window seeks back to it. Sized from the
    // ring rather than given a knob of its own: a quarter of it is half a second
    // at the 2 s default, which is a hundred prefetch turns of slack.
    static constexpr std::size_t kLoopHeadDivisor = 4;
    std::size_t loop_head_fill() const { return head_len_; }
    // Extends the window from the source, forgetting what the playhead passed.
    // Called only by the prefetch thread: it does I/O and it allocates nothing.
    std::size_t refill();
    // What the window still holds ahead of the playhead. This, not the window
    // length, is what running dry is measured against.
    std::size_t ring_ahead() const;
    // The least it ever held while the reader was RACING THE DISK, and the
    // block where that happened. A resident reader, and a streaming one whose
    // window has settled on its region, are racing nothing: their ahead falls to
    // zero at every wrap by construction, and counting that would report a
    // healthy cue as one about to fail.
    //
    // Why the minimum and not the count of failures: "it did not run dry" is a
    // fact about this machine under this load and does not transfer. "It never
    // came closer than 1,8 s" does. A take that passes with a few milliseconds
    // of slack is telling you it will fail on a slower disk.
    std::size_t min_slack() const { return slack_seen_ ? min_slack_ : 0; }
    bool slack_measured() const { return slack_seen_; }
    std::uint64_t min_slack_read() const { return min_slack_read_; }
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
    bool in_head(std::int64_t index) const {
        return head_from_ >= 0 && index >= head_from_ &&
               index < head_from_ + static_cast<std::int64_t>(head_len_);
    }
    bool ring_covers(std::int64_t index) const {
        return index >= ring_first_ &&
               index < ring_first_ + static_cast<std::int64_t>(ring_len_);
    }
    std::int64_t head_end() const {
        return head_from_ + static_cast<std::int64_t>(head_len_);
    }
    // Loads the region's head. Only prime calls it, and only for a loop that
    // streams: a resident reader already holds the head and everything else.
    void load_head(std::size_t chans);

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
    std::vector<float> head_[8];
    std::size_t head_len_{0};
    std::int64_t head_from_{-1};        // source index of head_[ch][0]; -1: none
    bool primed_{false};
    bool resident_{false};
    // Written on the clock thread by read(), read on the engine thread when the
    // cue stops. Plain values, like primed_ and resident_ above: one writer, and
    // a reader that only looks once the writer is gone.
    std::size_t min_slack_{0};
    std::uint64_t min_slack_read_{0};
    std::uint64_t reads_{0};
    bool slack_seen_{false};
};

}   // namespace spectra::host
