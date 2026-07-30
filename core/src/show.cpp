// SPDX-License-Identifier: GPL-3.0
#include <spectra/show.h>

#include <algorithm>
#include <functional>
#include <map>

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

bool locate_in(const std::vector<Cue>& cues, const std::string& id,
               const std::string& parent_id, std::string& out_parent, std::size_t& out_index) {
    for (std::size_t i = 0; i < cues.size(); ++i) {
        if (cues[i].id == id) {
            out_parent = parent_id;
            out_index = i;
            return true;
        }
        if (locate_in(cues[i].children, id, cues[i].id, out_parent, out_index)) return true;
    }
    return false;
}

}  // namespace

Cue* Show::find_cue(const std::string& id) {
    for (auto& l : lists)
        if (Cue* hit = find_in(l.cues, id)) return hit;
    for (auto& set : button_sets)
        for (auto& s : set.layout)
            if (s.cue && s.cue->id == id) return &*s.cue;
    return nullptr;
}

void Show::for_each_cue(const std::function<void(Cue&)>& fn) {
    std::function<void(std::vector<Cue>&)> walk = [&](std::vector<Cue>& cues) {
        for (Cue& c : cues) { fn(c); walk(c.children); }
    };
    for (auto& l : lists) walk(l.cues);
    for (auto& set : button_sets)
        for (auto& s : set.layout) if (s.cue) fn(*s.cue);
}

void Show::for_each_cue(const std::function<void(const Cue&)>& fn) const {
    const_cast<Show*>(this)->for_each_cue([&](Cue& c) { fn(c); });
}

const Cue* Show::find_cue(const std::string& id) const {
    return const_cast<Show*>(this)->find_cue(id);
}

Bus* Show::find_bus(const std::string& id) {
    for (Bus& b : buses)
        if (b.id == id) return &b;
    return nullptr;
}

OscDestination* Show::find_osc_destination(const std::string& id) {
    for (OscDestination& d : osc_destinations)
        if (d.id == id) return &d;
    return nullptr;
}

MidiDestination* Show::find_midi_destination(const std::string& id) {
    for (MidiDestination& d : midi_destinations)
        if (d.id == id) return &d;
    return nullptr;
}

HttpDestination* Show::find_http_destination(const std::string& id) {
    for (HttpDestination& d : http_destinations)
        if (d.id == id) return &d;
    return nullptr;
}

TriggerBinding* Show::find_trigger(const std::string& id) {
    for (TriggerBinding& t : triggers)
        if (t.id == id) return &t;
    return nullptr;
}

FeedbackBinding* Show::find_feedback(const std::string& id) {
    for (FeedbackBinding& f : feedback)
        if (f.id == id) return &f;
    return nullptr;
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

ButtonSet* Show::find_set(const std::string& id) {
    for (ButtonSet& s : button_sets)
        if (s.id == id) return &s;
    return nullptr;
}

ButtonSet* Show::active_set() { return find_set(active_set_id); }

CueList* Show::list_of(const std::string& cue_id) {
    for (auto& l : lists)
        if (find_in(l.cues, cue_id)) return &l;
    return nullptr;
}

std::optional<CueLocation> Show::locate(const std::string& cue_id) const {
    for (const auto& l : lists) {
        std::string parent;
        std::size_t index = 0;
        if (locate_in(l.cues, cue_id, "", parent, index))
            return CueLocation{l.id, parent, index};
    }
    return std::nullopt;
}

bool Show::insert_cue(const CueLocation& loc, Cue cue) {
    CueList* list = find_list(loc.list_id);
    if (!list) return false;
    std::vector<Cue>* target = &list->cues;
    if (!loc.parent_id.empty()) {
        Cue* parent = find_cue(loc.parent_id);
        if (!parent) return false;
        target = &parent->children;
    }
    std::size_t index = std::min(loc.index, target->size());
    target->insert(target->begin() + index, std::move(cue));
    return true;
}

std::optional<Cue> Show::take_cue(const std::string& cue_id) {
    auto loc = locate(cue_id);
    if (!loc) return std::nullopt;
    CueList* list = find_list(loc->list_id);
    std::vector<Cue>* source = &list->cues;
    if (!loc->parent_id.empty()) source = &find_cue(loc->parent_id)->children;
    Cue out = std::move((*source)[loc->index]);
    source->erase(source->begin() + loc->index);
    return out;
}

std::vector<std::string> Show::duplicate_numbers() const {
    // number string -> ids carrying it, across every list, group level and owned cue
    std::map<std::string, std::vector<std::string>> by_number;
    for_each_cue([&](const Cue& c) { by_number[c.number.str()].push_back(c.id); });
    std::vector<std::string> out;
    for (const auto& [number, ids] : by_number)
        if (ids.size() > 1) out.insert(out.end(), ids.begin(), ids.end());
    return out;
}

}  // namespace spectra
