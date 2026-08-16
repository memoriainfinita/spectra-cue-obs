// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include "loop_reader.h"

// F2's mixer. The bus clock asks every member for exactly the same number of
// samples per block, so the members cannot drift apart: alignment is a property
// of the structure, not an agreement between clocks.
//
// No ring between member and mix, and therefore no member ring to leave
// undrained when a cue ends -- which is the branch of E4 that F1 has and this
// does not.
class PullMixer {
public:
    void add_member(int id, LoopReader* reader) { members_.push_back({id, reader, 0}); }

    void remove_member(int id) {
        for (auto it = members_.begin(); it != members_.end(); ++it) {
            if (it->id == id) { members_.erase(it); return; }
        }
    }

    void mix(std::size_t frames, float* out) {
        for (std::size_t i = 0; i < frames; ++i) out[i] = 0.0f;
        if (scratch_.size() < frames) scratch_.resize(frames);
        for (auto& m : members_) {
            m.reader->fill(scratch_.data(), frames);
            for (std::size_t i = 0; i < frames; ++i) {
                out[i] += scratch_[i];
                // Counted per member, and only when the sample is actually
                // non-zero. Counting the frames ASKED FOR would rise identically
                // for a member reading an empty file, and the census exists
                // precisely to name that member.
                if (scratch_[i] != 0.0f) ++m.nonzero;
            }
        }
    }

    std::size_t members() const { return members_.size(); }

    std::uint64_t nonzero(int id) const {
        for (const auto& m : members_)
            if (m.id == id) return m.nonzero;
        return 0;
    }

private:
    struct Entry { int id; LoopReader* reader; std::uint64_t nonzero; };
    std::vector<Entry> members_;
    std::vector<float> scratch_;
};
