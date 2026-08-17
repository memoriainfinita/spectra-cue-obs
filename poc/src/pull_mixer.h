// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <cstdint>
#include <deque>
#include <vector>

#include "loop_reader.h"

// F2's mixer. The bus clock asks every member for exactly the same number of
// samples per block, so the members cannot drift apart: alignment is a property
// of the structure, not an agreement between clocks.
//
// No ring between a pulled member and the mix, and therefore no member ring to
// leave undrained when a cue ends -- which is the branch of E4 that F1 has and
// this does not.
//
// One exception, and it is the point of the foreign member: a source that is not
// ours -- a video cue, an OBS source -- cannot be pulled, because it arrives on
// OBS' audio thread whenever OBS decides. Those come in through push() and a
// ring, under the product's own consumption rule. F2 does not abolish the ring;
// it confines it to the members that were never going to be pullable.
class PullMixer {
public:
    void add_member(int id, LoopReader* reader) { members_.push_back({id, reader, 0, {}}); }

    // A member with no reader: it does not get asked, it arrives. Consumed with
    // min(frames, ring.size()) and capped, exactly as on_member_audio does
    // (real_obs_backend.cpp:592, :607), so a foreign member in F2 and the same
    // member in F1 are compared under one rule and not two.
    void add_pushed_member(int id) { members_.push_back({id, nullptr, 0, {}}); }

    void push(int id, const float* in, std::size_t n, std::size_t cap) {
        for (auto& m : members_) {
            if (m.id != id) continue;
            for (std::size_t i = 0; i < n; ++i) m.ring.push_back(in[i]);
            while (m.ring.size() > cap) m.ring.pop_front();
            return;
        }
    }

    // Departure keeps the member's sample count. Dropping it made the census
    // report zero for a member that had been sounding all along, and the guard
    // that discards a take with a silent member would have thrown away every E4
    // take in F2 -- the take failing on the event it exists to observe.
    void remove_member(int id) {
        for (auto it = members_.begin(); it != members_.end(); ++it) {
            if (it->id != id) continue;
            departed_.push_back({it->id, it->nonzero});
            members_.erase(it);
            return;
        }
    }

    void mix(std::size_t frames, float* out) {
        for (std::size_t i = 0; i < frames; ++i) out[i] = 0.0f;
        if (scratch_.size() < frames) scratch_.resize(frames);
        for (auto& m : members_) {
            if (m.reader) {
                m.reader->fill(scratch_.data(), frames);
                for (std::size_t i = 0; i < frames; ++i) {
                    out[i] += scratch_[i];
                    // Counted per member, and only when the sample is actually
                    // non-zero. Counting the frames ASKED FOR would rise
                    // identically for a member reading an empty file, and the
                    // census exists precisely to name that member.
                    if (scratch_[i] != 0.0f) ++m.nonzero;
                }
            } else {
                const std::size_t n = m.ring.size() < frames ? m.ring.size() : frames;
                for (std::size_t i = 0; i < n; ++i) {
                    out[i] += m.ring.front();
                    if (m.ring.front() != 0.0f) ++m.nonzero;
                    m.ring.pop_front();
                }
            }
        }
    }

    std::size_t members() const { return members_.size(); }

    std::size_t ring_size(int id) const {
        for (const auto& m : members_)
            if (m.id == id) return m.ring.size();
        return 0;
    }

    std::uint64_t nonzero(int id) const {
        for (const auto& m : members_)
            if (m.id == id) return m.nonzero;
        for (const auto& d : departed_)
            if (d.id == id) return d.nonzero;
        return 0;
    }

private:
    struct Entry {
        int id;
        LoopReader* reader;          // null for a foreign member: it is pushed
        std::uint64_t nonzero;
        std::deque<float> ring;      // empty for a pulled member
    };
    struct Departed { int id; std::uint64_t nonzero; };
    std::vector<Entry> members_;
    std::vector<Departed> departed_;
    std::vector<float> scratch_;
};
