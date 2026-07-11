// SPDX-License-Identifier: GPL-3.0
#include <spectra/commands.h>

#include <spectra/cue_number.h>

namespace spectra {

void RemoveBusCommand::apply(Show& show) {
    reassigned_.clear();
    show.for_each_cue([this](Cue& c) {
        if (c.params.contains("bus") && c.params["bus"] == bus_id_) {
            c.params["bus"] = kMainBusId;
            reassigned_.push_back(c.id);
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
    for (const std::string& id : reassigned_)
        if (Cue* c = show.find_cue(id)) c->params["bus"] = bus_id_;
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
