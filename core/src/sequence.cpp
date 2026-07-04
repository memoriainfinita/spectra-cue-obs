// SPDX-License-Identifier: GPL-3.0
#include <spectra/sequence.h>

namespace spectra {
namespace {

// Depth-first search; on match returns the id of the next sibling, or
// signals the caller (via `climb`) to use the parent's next sibling.
bool find_next(const std::vector<Cue>& cues, const std::string& id,
               std::string& out, bool& climb) {
    for (size_t i = 0; i < cues.size(); ++i) {
        if (cues[i].id == id) {
            if (i + 1 < cues.size()) {
                out = cues[i + 1].id;
            } else {
                climb = true;  // last at this level: parent decides
            }
            return true;
        }
        if (find_next(cues[i].children, id, out, climb)) {
            if (climb) {
                climb = false;
                if (i + 1 < cues.size())
                    out = cues[i + 1].id;
                else
                    climb = true;
            }
            return true;
        }
    }
    return false;
}

}  // namespace

std::string next_in_sequence(const CueList& list, const std::string& cue_id) {
    std::string out;
    bool climb = false;
    find_next(list.cues, cue_id, out, climb);
    return out;
}

}  // namespace spectra
