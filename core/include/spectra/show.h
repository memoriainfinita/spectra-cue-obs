// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <optional>
#include <string>
#include <vector>

#include <spectra/cue.h>

namespace spectra {

struct CueLocation {
    std::string list_id;
    std::string parent_id;  // empty = top level of the list
    std::size_t index{0};
};

// Cart layout: where each cue's button sits in the grid (spec §3, §4).
struct CartSlot {
    int page{0};
    int row{0};
    int col{0};
    std::string cue_id;
};

struct CueList {
    std::string id;
    std::string name;
    std::vector<Cue> cues;
    std::string playhead_cue_id;  // empty = no cue standing by
    std::vector<CartSlot> cart_layout;
};

// Pure data. Execution state (playhead aside) lives in the Engine and
// never persists: a show always opens cold (spec §3).
struct Show {
    int format_version{1};
    std::string name;
    std::vector<CueList> lists;
    std::string active_list_id;

    Cue* find_cue(const std::string& id);
    const Cue* find_cue(const std::string& id) const;
    bool erase_cue(const std::string& cue_id);
    CueList* find_list(const std::string& id);
    CueList* active_list();
    CueList* list_of(const std::string& cue_id);

    std::optional<CueLocation> locate(const std::string& cue_id) const;
    bool insert_cue(const CueLocation& loc, Cue cue);
    std::optional<Cue> take_cue(const std::string& cue_id);
    // Ids of cues whose number collides with another cue's (numbers are
    // unique per show, spec §1). A warning for the UI, not broken.
    std::vector<std::string> duplicate_numbers() const;
};

}  // namespace spectra
