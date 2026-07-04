// SPDX-License-Identifier: GPL-3.0
#include <spectra/commands.h>

#include <spectra/cue_number.h>

namespace spectra {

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
