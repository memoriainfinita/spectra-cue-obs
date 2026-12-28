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
    // An out point trims and never extends: past the end there are no samples to
    // wait for, and a reader told to reach it would never finish.
    const std::int64_t len = src_->length();
    if (region_.out >= 0) return len >= 0 ? std::min(region_.out, len) : region_.out;
    return len >= 0 ? len : std::numeric_limits<std::int64_t>::max();
}

std::int64_t AudioReader::loop_start() const {
    return region_.loop_start >= 0 ? region_.loop_start : region_.in;
}

std::int64_t AudioReader::loop_end() const {
    const std::int64_t out = out_point();
    return region_.loop_end >= 0 ? std::min(region_.loop_end, out) : out;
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
    head_len_ = 0;
    head_from_ = -1;
    if (!resident_ && looping() && loop_end() > loop_start()) {
        load_head(chans);
        // The head is served from its own buffer, so the window starts where
        // the head ends rather than holding the same frames twice.
        if (start >= head_from_ && start < head_end()) start = head_end();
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

void AudioReader::load_head(std::size_t chans) {
    const std::int64_t span = loop_end() - loop_start();
    const std::size_t want = static_cast<std::size_t>(std::min<std::int64_t>(
        static_cast<std::int64_t>(ring_cap_ / kLoopHeadDivisor), span));
    if (want == 0) return;
    for (std::size_t ch = 0; ch < chans; ++ch)
        if (head_[ch].size() != want) head_[ch].assign(want, 0.0f);
    src_->seek(loop_start());
    float* dst[kMaxChannels];
    for (std::size_t ch = 0; ch < chans; ++ch) dst[ch] = head_[ch].data();
    const std::size_t got = src_->read(want, dst);
    if (got == 0) return;
    head_from_ = loop_start();
    head_len_ = got;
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
    std::size_t total = 0;
    std::int64_t at = pos_;
    // A reader just past a wrap is living off the head, and what it holds
    // ahead is that plus whatever the window has brought back.
    if (in_head(at) && !ring_covers(at)) {
        total += static_cast<std::size_t>(head_end() - at);
        at = head_end();
    }
    const std::int64_t ahead = ring_first_ + static_cast<std::int64_t>(ring_len_) - at;
    if (at >= ring_first_ && ahead > 0) total += static_cast<std::size_t>(ahead);
    return total;
}

bool AudioReader::region_fits_ring() const {
    return vamping() && loop_end() > loop_start() &&
           loop_end() - loop_start() <= static_cast<std::int64_t>(ring_cap_);
}

bool AudioReader::holds_whole_region() const {
    return region_fits_ring() && ring_first_ <= loop_start() &&
           ring_first_ + static_cast<std::int64_t>(ring_len_) >= loop_end();
}

bool AudioReader::needs_refill() const {
    // A reader circling inside its own window needs nothing: refilling would
    // slide that window away. That covers both a resident reader and a
    // streaming one whose window has settled on its region -- the second would
    // otherwise be picked as the neediest reader for ever, its ring_ahead
    // falling to zero at every wrap, and starve the readers that do need the
    // disk.
    //
    // WHILE VAMPING, and not after. Residency is a fact about the loop, and a
    // reader that has run out of turns is on its way out of the region, into
    // material its window was never asked to hold. It has to rejoin the
    // streaming path there or it falls off the end of the window: measured as
    // one dry block per cue, at the moment each one finished its last turn,
    // once the ring was sized to the region and left no room past it. looping()
    // goes false on the final turn, so the refill has a whole turn of warning.
    const bool circling = (resident_ && vamping()) || holds_whole_region();
    return primed_ && !circling && !finished_ && pos_ < out_point();
}

std::size_t AudioReader::refill() {
    if (!needs_refill()) return 0;
    const std::size_t chans = std::min(src_->channels(), kMaxChannels);
    // Just past a wrap the playhead is being served from the head and the
    // window is still where the region ended. It starts again where the head
    // does, which is the seek the wrap no longer has to wait for.
    if (in_head(pos_) && !ring_covers(pos_) && ring_first_ != head_end()) {
        ring_first_ = head_end();
        ring_len_ = 0;
    }
    if (pos_ > ring_first_) {
        // Residency is decided at prime time, and a cue is primed with its head
        // at the in point -- BEFORE the region when there is a lead-in. So a
        // region that would fit the ring is primed as streaming, and its first
        // wrap finds a window that only ever moved forward: one block of
        // silence, once per cue, measured in the product as a dry block at the
        // first seam and nowhere else.
        //
        // Rather than re-prime while playing -- which is I/O, and would reset a
        // window the clock thread is reading from -- the window is kept from
        // sliding past the region it will wrap back to. It then converges onto
        // the region by itself and the wrap costs nothing, with no second
        // decision and no lock.
        std::int64_t keep = pos_;
        if (region_fits_ring()) keep = std::min(pos_, loop_start());
        const std::int64_t drop = std::min<std::int64_t>(
            keep - ring_first_, static_cast<std::int64_t>(ring_len_));
        if (drop > 0) {
            ring_first_ += drop;
            ring_len_ -= static_cast<std::size_t>(drop);
        }
    }
    const std::int64_t next = ring_first_ + static_cast<std::int64_t>(ring_len_);
    // Reading past the region would fill the window with material the wrap has
    // to give back. Devamping clears vamping(), and with it this clamp, which is
    // what lets the reader walk out of the region. A region too long to be held
    // whole is clamped just the same: what the wrap needs is kept in the head,
    // so there is nothing to gain by streaming past the end of the region.
    const std::int64_t stop =
        (region_fits_ring() || (head_len_ > 0 && vamping())) ? loop_end() : out_point();
    const std::int64_t span = stop - next;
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
    std::size_t total = 0;
    std::int64_t at = index;
    // The window first: before the first wrap it holds these frames itself, and
    // the head is a copy of the same material.
    if (ring_covers(at)) {
        const std::int64_t avail = ring_first_ + static_cast<std::int64_t>(ring_len_) - at;
        total += static_cast<std::size_t>(avail);
        at += avail;
    }
    if (in_head(at)) {
        total += static_cast<std::size_t>(head_end() - at);
        at = head_end();
        if (ring_covers(at))
            total += static_cast<std::size_t>(
                ring_first_ + static_cast<std::int64_t>(ring_len_) - at);
    }
    return total;
}

std::size_t AudioReader::ring_read(std::int64_t index, std::size_t frames,
                                   float* const* out, std::size_t offset,
                                   std::size_t chans) const {
    const std::int64_t cap = static_cast<std::int64_t>(ring_cap_);
    std::size_t served = 0;
    while (served < frames) {
        const std::int64_t at = index + static_cast<std::int64_t>(served);
        std::size_t n = 0;
        if (ring_covers(at)) {
            const std::int64_t avail = ring_first_ + static_cast<std::int64_t>(ring_len_) - at;
            n = static_cast<std::size_t>(
                std::min<std::int64_t>(static_cast<std::int64_t>(frames - served), avail));
            // Storage is anchored at absolute index 0, not at the window start,
            // so dropping the front of the window moves no data.
            for (std::size_t ch = 0; ch < chans; ++ch)
                for (std::size_t i = 0; i < n; ++i)
                    out[ch][offset + served + i] =
                        ring_[ch][static_cast<std::size_t>(
                            (at + static_cast<std::int64_t>(i)) % cap)];
        } else if (in_head(at)) {
            const std::int64_t avail = head_end() - at;
            n = static_cast<std::size_t>(
                std::min<std::int64_t>(static_cast<std::int64_t>(frames - served), avail));
            const std::size_t from = static_cast<std::size_t>(at - head_from_);
            for (std::size_t ch = 0; ch < chans; ++ch)
                for (std::size_t i = 0; i < n; ++i)
                    out[ch][offset + served + i] = head_[ch][from + i];
        }
        if (n == 0) break;
        served += n;
    }
    return served;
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
    // dropped and recomputed by the next prime rather than assumed to hold. The
    // head belonged to the old region and goes with it.
    resident_ = false;
    head_len_ = 0;
    head_from_ = -1;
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
                // wrap on.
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

    ++reads_;
    // Sampled after the block was served, and only while the reader depends on
    // the disk arriving in time: that is the only state where the number means
    // anything. See min_slack().
    //
    // The last ring's worth of material is excluded, and that exclusion is
    // load-bearing rather than tidy. Approaching the end of the file the window
    // holds less and less ahead because there is no more to hold, not because
    // anything arrived late -- measured, a take whose streaming phase was
    // comfortable reported 5.3 ms, and the moment it named was the walk out of
    // the loop on the last turn.
    //
    // What is still ahead of the playhead before it depends on the disk again.
    // For a streaming loop that is the rest of the region plus the head held
    // aside, because the seam itself is served from RAM: without the head in
    // this sum the last blocks before every wrap read as a reader about to
    // starve, which is the same artefact the file end produces.
    const std::int64_t left = (head_len_ > 0 && vamping())
        ? (loop_end() - pos_) + static_cast<std::int64_t>(head_len_)
        : out_point() - pos_;
    if (primed_ && !resident_ && !holds_whole_region() && !finished_ &&
        left > static_cast<std::int64_t>(ring_cap_)) {
        const std::size_t ahead = ring_ahead();
        if (!slack_seen_ || ahead < min_slack_) {
            min_slack_ = ahead;
            min_slack_read_ = reads_;
        }
        slack_seen_ = true;
    }

    if (hit_end) return ReadState::exhausted;
    return dry ? ReadState::underrun : ReadState::ok;
}

}   // namespace spectra::host
