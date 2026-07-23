// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>
#include <spectra/clock.h>
#include <spectra/cue_number.h>
#include <spectra/curve.h>

namespace spectra {

// Next action; the classic auto-continue/follow pair (spec §1). The
// select_after_* variants were dropped (GO already advances the playhead);
// old shows carrying them load as do_nothing.
enum class NextAction {
    do_nothing,
    trigger_after_postwait,
    trigger_after_end,
};

// What firing an already-playing cue does (spec §1).
enum class RetriggerPolicy { restart, new_instance, ignore };

// Runtime state of one live instance (spec §1). `broken` is not an
// instance state: it is a per-cue validation flag owned by the Engine.
enum class CueState { idle, pre_waiting, running, post_waiting, done };

// Group modes; timeline is a first-class requirement (spec §1).
enum class GroupMode { none, timeline, start_first_enter, start_first_exit, playlist };

struct FadeSpec {
    Ms duration{0};
    Curve curve;
};

// Unique across sessions: a show saved by one process and reopened by
// another must never collide with ids minted later. A random 64-bit
// session seed plus a monotonic counter makes that collision negligible.
inline std::string new_id() {
    static const std::uint64_t session_seed = [] {
        std::random_device rd;
        return (static_cast<std::uint64_t>(rd()) << 32) ^ rd();
    }();
    static std::atomic<std::uint64_t> counter{1};
    char buf[40];
    std::snprintf(buf, sizeof buf, "cue-%016llx-%llx",
                  static_cast<unsigned long long>(session_seed),
                  static_cast<unsigned long long>(counter.fetch_add(1)));
    return buf;
}

// The universal primitive. Pure data: no behavior, no OBS, no locks.
// Live instances snapshot a copy at trigger time, so edits during
// execution apply on the next start (spec §1, edición durante ejecución).
struct Cue {
    std::string id;                 // unique, stable across renumbering
    CueNumber number;               // unique per show, orderable
    std::string name;
    std::string notes;
    std::uint32_t color{0};        // 0xRRGGBB
    std::string type;               // cue-type id; "group" reserved for groups
    std::string target;             // cue id, or resource the cue-type interprets
    Ms pre_wait{0};
    std::optional<Ms> duration_override;  // own duration; else from target/cue-type
    Ms post_wait{0};
    NextAction next_action{NextAction::do_nothing};
    RetriggerPolicy retrigger{RetriggerPolicy::restart};
    bool armed{true};
    std::optional<FadeSpec> fade_in;
    std::optional<FadeSpec> fade_out;
    GroupMode group_mode{GroupMode::none};
    int choke_group{0};             // sampler-style mute group; 0 = none
    bool playlist_repeat{false};    // playlist groups: loop until stopped
    bool playlist_shuffle{false};   // playlist groups: random order, one full pass at a time
    std::vector<Cue> children;      // groups only, recursive
    nlohmann::json params;          // opaque cue-type section (spec §3)

    static Cue make(const std::string& number, const std::string& type) {
        Cue c;
        c.id = new_id();
        if (auto n = CueNumber::parse(number)) c.number = *n;
        c.type = type;
        c.params = nlohmann::json::object();
        return c;
    }
};

}  // namespace spectra
