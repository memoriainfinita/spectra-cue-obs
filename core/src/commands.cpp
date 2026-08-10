// SPDX-License-Identifier: GPL-3.0
#include <spectra/commands.h>

#include <spectra/cue_number.h>

namespace spectra {

void RemoveBusCommand::apply(Show& show) {
    removed_sends_.clear();
    show.for_each_cue([this](Cue& c) {
        auto it = c.params.find("sends");
        if (it == c.params.end() || !it->is_array()) return;
        auto& arr = *it;
        for (std::size_t i = arr.size(); i > 0; --i) {
            const auto& s = arr[i - 1];
            if (s.contains("bus") && s["bus"] == bus_id_) {
                removed_sends_.push_back({c.id, i - 1, s});
                arr.erase(arr.begin() + static_cast<std::ptrdiff_t>(i - 1));
            }
        }
    });
    for (std::size_t i = 0; i < show.buses.size(); ++i) {
        if (show.buses[i].id == bus_id_) {
            index_ = i;
            removed_ = show.buses[i];
            show.buses.erase(show.buses.begin() + static_cast<std::ptrdiff_t>(i));
            break;
        }
    }
}

void RemoveBusCommand::revert(Show& show) {
    if (removed_) {
        std::size_t at = std::min(index_, show.buses.size());
        show.buses.insert(show.buses.begin() + static_cast<std::ptrdiff_t>(at), *removed_);
    }
    // apply erased per cue from the back, so removed_sends_ is descending index
    // per cue; reverse to ascending so reinsertion positions land back correctly.
    std::vector<RemovedSend> asc(removed_sends_.rbegin(), removed_sends_.rend());
    for (const auto& rs : asc) {
        if (Cue* c = show.find_cue(rs.cue_id)) {
            if (!c->params.contains("sends") || !c->params["sends"].is_array())
                c->params["sends"] = nlohmann::json::array();
            auto& arr = c->params["sends"];
            std::size_t at = std::min(rs.index, arr.size());
            arr.insert(arr.begin() + static_cast<std::ptrdiff_t>(at), rs.entry);
        }
    }
}

void RemoveOscDestinationCommand::apply(Show& show) {
    for (std::size_t i = 0; i < show.osc_destinations.size(); ++i) {
        if (show.osc_destinations[i].id == id_) {
            index_ = i;
            removed_ = show.osc_destinations[i];
            show.osc_destinations.erase(show.osc_destinations.begin() + static_cast<std::ptrdiff_t>(i));
            break;
        }
    }
}

void RemoveOscDestinationCommand::revert(Show& show) {
    if (removed_) {
        std::size_t at = std::min(index_, show.osc_destinations.size());
        show.osc_destinations.insert(show.osc_destinations.begin() + static_cast<std::ptrdiff_t>(at), *removed_);
    }
}

void RemoveHttpDestinationCommand::apply(Show& show) {
    for (std::size_t i = 0; i < show.http_destinations.size(); ++i) {
        if (show.http_destinations[i].id == id_) {
            index_ = i;
            removed_ = show.http_destinations[i];
            show.http_destinations.erase(show.http_destinations.begin() + static_cast<std::ptrdiff_t>(i));
            break;
        }
    }
}

void RemoveHttpDestinationCommand::revert(Show& show) {
    if (removed_) {
        std::size_t at = std::min(index_, show.http_destinations.size());
        show.http_destinations.insert(show.http_destinations.begin() + static_cast<std::ptrdiff_t>(at), *removed_);
    }
}

void RemoveMidiDestinationCommand::apply(Show& show) {
    for (std::size_t i = 0; i < show.midi_destinations.size(); ++i) {
        if (show.midi_destinations[i].id == id_) {
            index_ = i;
            removed_ = show.midi_destinations[i];
            show.midi_destinations.erase(show.midi_destinations.begin() + static_cast<std::ptrdiff_t>(i));
            break;
        }
    }
}

void RemoveMidiDestinationCommand::revert(Show& show) {
    if (removed_) {
        std::size_t at = std::min(index_, show.midi_destinations.size());
        show.midi_destinations.insert(show.midi_destinations.begin() + static_cast<std::ptrdiff_t>(at), *removed_);
    }
}

void RemoveTriggerCommand::apply(Show& show) {
    for (std::size_t i = 0; i < show.triggers.size(); ++i) {
        if (show.triggers[i].id == id_) {
            index_ = i;
            removed_ = show.triggers[i];
            show.triggers.erase(show.triggers.begin() + static_cast<std::ptrdiff_t>(i));
            break;
        }
    }
}

void RemoveTriggerCommand::revert(Show& show) {
    if (removed_) {
        std::size_t at = std::min(index_, show.triggers.size());
        show.triggers.insert(show.triggers.begin() + static_cast<std::ptrdiff_t>(at), *removed_);
    }
}

void RemoveFeedbackCommand::apply(Show& show) {
    for (std::size_t i = 0; i < show.feedback.size(); ++i) {
        if (show.feedback[i].id == id_) {
            index_ = i;
            removed_ = show.feedback[i];
            show.feedback.erase(show.feedback.begin() + static_cast<std::ptrdiff_t>(i));
            break;
        }
    }
}

void RemoveFeedbackCommand::revert(Show& show) {
    if (removed_) {
        std::size_t at = std::min(index_, show.feedback.size());
        show.feedback.insert(show.feedback.begin() + static_cast<std::ptrdiff_t>(at), *removed_);
    }
}

void RemoveListCommand::apply(Show& show) {
    prev_active_ = show.active_list_id;
    for (std::size_t i = 0; i < show.lists.size(); ++i) {
        if (show.lists[i].id != list_id_) continue;
        index_ = i;
        removed_list_ = show.lists[i];
        if (show.active_list_id == list_id_ && show.lists.size() > 1) {
            // Neighbour: the previous by index; the new front if we removed the first.
            std::size_t n = i > 0 ? i - 1 : 1;
            show.active_list_id = show.lists[n].id;
        }
        show.lists.erase(show.lists.begin() + static_cast<std::ptrdiff_t>(i));
        break;
    }
}

void RemoveListCommand::revert(Show& show) {
    if (!removed_list_) return;
    std::size_t at = std::min(index_, show.lists.size());
    show.lists.insert(show.lists.begin() + static_cast<std::ptrdiff_t>(at), *removed_list_);
    show.active_list_id = prev_active_;
}

void RemoveSetCommand::apply(Show& show) {
    prev_active_ = show.active_set_id;
    for (std::size_t i = 0; i < show.button_sets.size(); ++i) {
        if (show.button_sets[i].id != set_id_) continue;
        index_ = i;
        removed_set_ = show.button_sets[i];
        if (show.active_set_id == set_id_ && show.button_sets.size() > 1) {
            std::size_t n = i > 0 ? i - 1 : 1;
            show.active_set_id = show.button_sets[n].id;
        }
        show.button_sets.erase(show.button_sets.begin() + static_cast<std::ptrdiff_t>(i));
        break;
    }
}

void RemoveSetCommand::revert(Show& show) {
    if (!removed_set_) return;
    std::size_t at = std::min(index_, show.button_sets.size());
    show.button_sets.insert(show.button_sets.begin() + static_cast<std::ptrdiff_t>(at), *removed_set_);
    show.active_set_id = prev_active_;
}

namespace {
// Children get the group number plus a digit run per depth (2 -> 2.1; a
// nested group 2.2 -> 2.21). Saves every replaced number for revert.
void renumber_children(Cue& group,
                       std::vector<std::pair<std::string, CueNumber>>& saved) {
    const std::size_t n = group.children.size();
    for (std::size_t i = 0; i < n; ++i) {
        Cue& ch = group.children[i];
        saved.emplace_back(ch.id, ch.number);
        std::string num = group.number.str();
        if (num.find('.') == std::string::npos) num += '.';
        num += child_suffix(i + 1, n);
        if (auto parsed = CueNumber::parse(num)) ch.number = *parsed;
        if (!ch.children.empty()) renumber_children(ch, saved);
    }
}

void color_subtree(Cue& c, std::uint32_t color,
                   std::vector<std::pair<std::string, std::uint32_t>>& old) {
    old.emplace_back(c.id, c.color);
    c.color = color;
    for (Cue& child : c.children) color_subtree(child, color, old);
}
}  // namespace

void RenumberCommand::apply(Show& show) {
    CueList* list = show.find_list(list_id_);
    if (!list) return;
    old_numbers_.clear();
    auto seq = renumber(list->cues.size(), start_, step_);
    for (std::size_t i = 0; i < list->cues.size(); ++i) {
        Cue& c = list->cues[i];
        old_numbers_.emplace_back(c.id, c.number);
        c.number = seq[i];
        if (!c.children.empty()) renumber_children(c, old_numbers_);
    }
}

void RenumberCommand::revert(Show& show) {
    for (const auto& [id, num] : old_numbers_)
        if (Cue* c = show.find_cue(id)) c->number = num;
}

void ColorCuesCommand::apply(Show& show) {
    old_colors_.clear();
    for (const auto& id : ids_)
        if (Cue* c = show.find_cue(id)) color_subtree(*c, color_, old_colors_);
}

void ColorCuesCommand::revert(Show& show) {
    for (const auto& [id, color] : old_colors_)
        if (Cue* c = show.find_cue(id)) c->color = color;
}

void UndoStack::execute(std::unique_ptr<Command> cmd, Show& show) {
    cmd->apply(show);
    // Executing after undoing past the saved point kills the redo branch that
    // held the saved state: that depth can never be reached again.
    if (saved_depth_ != kUnreachable && saved_depth_ > done_.size())
        saved_depth_ = kUnreachable;
    done_.push_back(std::move(cmd));
    undone_.clear();  // a new edit kills the redo branch
}

bool UndoStack::undo(Show& show) {
    if (done_.empty()) return false;
    done_.back()->revert(show);
    undone_.push_back(std::move(done_.back()));
    done_.pop_back();
    return true;
}

bool UndoStack::redo(Show& show) {
    if (undone_.empty()) return false;
    undone_.back()->apply(show);
    done_.push_back(std::move(undone_.back()));
    undone_.pop_back();
    return true;
}

}  // namespace spectra
