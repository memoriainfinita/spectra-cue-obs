// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>
#include <spectra/cue.h>

namespace spectra {

// The default bus every show carries. It cannot be removed (the protocol
// rejects remove_bus on it): it is the reassignment and fallback target.
inline constexpr const char* kMainBusId = "main";

// Persistent audio bus (spec 3b §A). The core knows id, name, volume and
// mute; `routing` is an opaque JSON blob the host interprets (same contract
// as Cue::params — the core never learns what OBS is).
struct Bus {
    std::string id;
    std::string name;
    double volume{1.0};
    bool mute{false};
    double balance{0.0};   // stereo balance: -1 full left .. +1 full right
    nlohmann::json routing = nlohmann::json::object();

    static Bus main() {
        Bus b;
        b.id = kMainBusId;
        b.name = "Main";
        return b;
    }
};

struct CueLocation {
    std::string list_id;
    std::string parent_id;  // empty = top level of the list
    std::size_t index{0};
};

// Action Buttons: where each button sits in the grid and what it fires (spec).
// A button references a list cue (cue_ref) or owns its own detached cue (cue).
struct ButtonSlot {
    int page{0};
    int row{0};
    int col{0};
    std::string key;         // local panel key binding; empty = unbound
    std::string cue_ref;     // non-empty => references a list cue by id
    std::optional<Cue> cue;  // engaged => owns a detached cue
};

struct CueList {
    std::string id;
    std::string name;
    std::vector<Cue> cues;
    std::string playhead_cue_id;  // empty = no cue standing by
};

// Pure data. Execution state (playhead aside) lives in the Engine and
// never persists: a show always opens cold (spec §3).
struct Show {
    int format_version{1};
    std::string name;
    std::vector<CueList> lists;
    std::string active_list_id;
    std::vector<Bus> buses;

    std::vector<ButtonSlot> button_layout;
    int button_rows{4};
    int button_cols{6};
    int button_pages{1};

    Cue* find_cue(const std::string& id);
    Bus* find_bus(const std::string& id);
    const Cue* find_cue(const std::string& id) const;
    bool erase_cue(const std::string& cue_id);
    CueList* find_list(const std::string& id);
    CueList* active_list();
    CueList* list_of(const std::string& cue_id);

    std::optional<CueLocation> locate(const std::string& cue_id) const;
    bool insert_cue(const CueLocation& loc, Cue cue);
    std::optional<Cue> take_cue(const std::string& cue_id);

    // Visits every list cue (recursive) then every owned button cue.
    void for_each_cue(const std::function<void(Cue&)>& fn);
    void for_each_cue(const std::function<void(const Cue&)>& fn) const;
    // Ids of cues whose number collides with another cue's (numbers are
    // unique per show, spec §1). A warning for the UI, not broken.
    std::vector<std::string> duplicate_numbers() const;
};

}  // namespace spectra
