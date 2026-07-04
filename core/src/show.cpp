// SPDX-License-Identifier: GPL-3.0
#include <spectra/show.h>

namespace spectra {
namespace {

Cue* find_in(std::vector<Cue>& cues, const std::string& id) {
    for (auto& c : cues) {
        if (c.id == id) return &c;
        if (Cue* hit = find_in(c.children, id)) return hit;
    }
    return nullptr;
}

bool erase_in(std::vector<Cue>& cues, const std::string& id) {
    for (auto it = cues.begin(); it != cues.end(); ++it) {
        if (it->id == id) {
            cues.erase(it);
            return true;
        }
        if (erase_in(it->children, id)) return true;
    }
    return false;
}

}  // namespace

Cue* Show::find_cue(const std::string& id) {
    for (auto& l : lists)
        if (Cue* hit = find_in(l.cues, id)) return hit;
    return nullptr;
}

const Cue* Show::find_cue(const std::string& id) const {
    return const_cast<Show*>(this)->find_cue(id);
}

bool Show::erase_cue(const std::string& cue_id) {
    for (auto& l : lists)
        if (erase_in(l.cues, cue_id)) return true;
    return false;
}

CueList* Show::find_list(const std::string& id) {
    for (auto& l : lists)
        if (l.id == id) return &l;
    return nullptr;
}

CueList* Show::active_list() { return find_list(active_list_id); }

CueList* Show::list_of(const std::string& cue_id) {
    for (auto& l : lists)
        if (find_in(l.cues, cue_id)) return &l;
    return nullptr;
}

}  // namespace spectra
