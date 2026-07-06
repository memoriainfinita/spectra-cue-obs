// SPDX-License-Identifier: GPL-3.0
#include <spectra/commands.h>

#include <functional>

#include <spectra/cue_number.h>

namespace spectra {

namespace {
void for_each_cue(std::vector<Cue>& cues, const std::function<void(Cue&)>& fn) {
    for (Cue& c : cues) {
        fn(c);
        for_each_cue(c.children, fn);
    }
}
}  // namespace

void RemoveBusCommand::apply(Show& show) {
    reassigned_.clear();
    for (auto& list : show.lists)
        for_each_cue(list.cues, [this](Cue& c) {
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

void RenumberCommand::apply(Show& show) {
    CueList* list = show.find_list(list_id_);
    if (!list) return;
    old_numbers_.clear();
    for (const Cue& c : list->cues) old_numbers_.push_back(c.number);
    auto seq = renumber(list->cues.size(), start_, step_);
    for (std::size_t i = 0; i < list->cues.size(); ++i) list->cues[i].number = seq[i];
}

void RenumberCommand::revert(Show& show) {
    CueList* list = show.find_list(list_id_);
    if (!list) return;
    for (std::size_t i = 0; i < list->cues.size() && i < old_numbers_.size(); ++i)
        list->cues[i].number = old_numbers_[i];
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
