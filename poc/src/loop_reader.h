// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>

// Region loop by sample index.
//
// A block is always filled completely: when the cursor reaches loop_end it
// continues from loop_start inside the same block, so the seam never falls
// between two blocks. There is no gap to cover and no seek to wait for, which
// is the whole reason this bench exists -- the current path asks the media
// source to seek in milliseconds and cannot observe where it landed.
class LoopReader {
public:
    LoopReader(const float* data, std::size_t frames, std::size_t loop_start, std::size_t loop_end)
        : data_(data), frames_(frames), start_(loop_start), end_(loop_end) {}

    // Writes exactly n samples. Returns how many seams were crossed.
    std::size_t fill(float* out, std::size_t n) {
        const bool looping = end_ > start_;
        std::size_t seams = 0;
        for (std::size_t i = 0; i < n; ++i) {
            if (looping && cursor_ >= end_) {
                cursor_ = start_;
                ++loops_done_;
                ++seams;
            }
            if (cursor_ < frames_) {
                out[i] = data_[cursor_];
            } else {
                // Past the end of the material with no region to return to.
                // Counted, not merely silent: a take whose material runs out
                // mid-run keeps delivering blocks and passes every census, and
                // the silence deflates the noise floor that E3 compares its
                // seams against. Silence has to be visible as silence.
                out[i] = 0.0f;
                ++past_end_;
            }
            ++cursor_;
        }
        return seams;
    }

    std::size_t loops_done() const { return loops_done_; }
    std::size_t cursor() const { return cursor_; }
    std::size_t past_end() const { return past_end_; }

    // Jump to a file sample. The cheap questions of round 5 ask where a seek
    // lands, and the only way to answer that is to say where it was sent.
    void seek(std::size_t frame) { cursor_ = frame; }

private:
    const float* data_;
    std::size_t frames_;
    std::size_t start_;
    std::size_t end_;
    std::size_t cursor_{0};
    std::size_t loops_done_{0};
    std::size_t past_end_{0};
};
