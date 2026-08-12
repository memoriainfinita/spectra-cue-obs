// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <spectra/show.h>

namespace spectra {

// Every show edit is a reversible command (spec §2). Transport is not.
class Command {
public:
    virtual ~Command() = default;
    virtual void apply(Show& show) = 0;
    virtual void revert(Show& show) = 0;
    virtual std::string label() const = 0;
    // Cues that disappear from the show; the Engine stops their
    // instances before applying/reverting (spec §1).
    virtual std::vector<std::string> cues_removed_on_apply() const { return {}; }
    virtual std::vector<std::string> cues_removed_on_revert() const { return {}; }
};

// A group carries its children: take_cue() removes the whole subtree, so the
// Engine has to be told about every id that disappears, not just the root, or
// a child's instance keeps playing with no cue behind it.
inline void collect_subtree_ids(const Cue& c, std::vector<std::string>& out) {
    out.push_back(c.id);
    for (const Cue& child : c.children) collect_subtree_ids(child, out);
}
inline std::vector<std::string> collect_subtree_ids(const Cue& c) {
    std::vector<std::string> out;
    collect_subtree_ids(c, out);
    return out;
}

class AddCueCommand : public Command {
public:
    AddCueCommand(CueLocation loc, Cue cue) : loc_(std::move(loc)), cue_(std::move(cue)) {}
    void apply(Show& show) override { show.insert_cue(loc_, cue_); }
    void revert(Show& show) override { show.take_cue(cue_.id); }
    std::string label() const override { return "Add cue " + cue_.number.str(); }
    std::vector<std::string> cues_removed_on_revert() const override {
        return collect_subtree_ids(cue_);
    }

private:
    CueLocation loc_;
    Cue cue_;
};

class RemoveCueCommand : public Command {
public:
    // Takes the show because cues_removed_on_apply() is asked BEFORE apply()
    // runs: the subtree has to be resolved up front. There is deliberately no
    // id-only constructor -- it could only report the root, and under-reporting
    // leaves a removed group's children playing with no cue behind them.
    RemoveCueCommand(const Show& show, std::string cue_id) : cue_id_(std::move(cue_id)) {
        if (const Cue* c = show.find_cue(cue_id_)) doomed_ = collect_subtree_ids(*c);
        else doomed_ = {cue_id_};
    }
    void apply(Show& show) override {
        loc_ = show.locate(cue_id_);
        removed_ = show.take_cue(cue_id_);
    }
    void revert(Show& show) override {
        if (loc_ && removed_) show.insert_cue(*loc_, *removed_);
    }
    std::string label() const override { return "Remove cue"; }
    std::vector<std::string> cues_removed_on_apply() const override { return doomed_; }

private:
    std::string cue_id_;
    std::vector<std::string> doomed_;
    std::optional<CueLocation> loc_;
    std::optional<Cue> removed_;
};

// Removes N cues as one undo step. Each location is recorded as its cue is
// taken, so it indexes a tree the earlier takes have already shrunk; revert
// therefore walks the takes BACKWARDS, which is what makes every saved index
// valid again. Sorting by index instead interleaves them: [a,b,c,d,e] minus a
// and c would come back as [a,c,b,d,e].
class RemoveCuesCommand : public Command {
public:
    RemoveCuesCommand(const Show& show, std::vector<std::string> ids)
        : ids_(std::move(ids)) {
        for (const auto& id : ids_) {
            if (const Cue* c = show.find_cue(id)) collect_subtree_ids(*c, doomed_);
            else doomed_.push_back(id);
        }
    }
    void apply(Show& show) override {
        taken_.clear();
        for (const auto& id : ids_) {
            auto loc = show.locate(id);
            auto cue = show.take_cue(id);
            if (loc && cue) taken_.emplace_back(*loc, std::move(*cue));
        }
    }
    void revert(Show& show) override {
        for (auto it = taken_.rbegin(); it != taken_.rend(); ++it)
            show.insert_cue(it->first, it->second);
    }
    std::string label() const override {
        return "Remove " + std::to_string(ids_.size()) + " cues";
    }
    std::vector<std::string> cues_removed_on_apply() const override { return doomed_; }

private:
    std::vector<std::string> ids_;
    std::vector<std::string> doomed_;
    std::vector<std::pair<CueLocation, Cue>> taken_;
};

class EditCueCommand : public Command {
public:
    EditCueCommand(Cue before, Cue after)
        : before_(std::move(before)), after_(std::move(after)) {}
    void apply(Show& show) override {
        if (Cue* c = show.find_cue(after_.id)) *c = after_;
    }
    void revert(Show& show) override {
        if (Cue* c = show.find_cue(before_.id)) *c = before_;
    }
    std::string label() const override { return "Edit cue " + after_.number.str(); }

private:
    Cue before_, after_;
};

// N cues, one undo entry. A cue that vanished between capture and apply is
// skipped rather than resurrected: find_cue returning null is the guard.
class EditCuesCommand : public Command {
public:
    explicit EditCuesCommand(std::vector<std::pair<Cue, Cue>> pairs)
        : pairs_(std::move(pairs)) {}
    void apply(Show& show) override {
        for (auto& [before, after] : pairs_)
            if (Cue* c = show.find_cue(after.id)) *c = after;
    }
    void revert(Show& show) override {
        for (auto& [before, after] : pairs_)
            if (Cue* c = show.find_cue(before.id)) *c = before;
    }
    std::string label() const override {
        // Every inspector edit goes through this command now, one cue included.
        if (pairs_.size() == 1) return "Edit cue " + pairs_[0].second.number.str();
        return "Edit " + std::to_string(pairs_.size()) + " cues";
    }

private:
    std::vector<std::pair<Cue, Cue>> pairs_;
};

// Paste and duplicate. Unlike AddCueCommand the cues can be groups with
// children, so the revert hook reports the whole subtree or the engine leaves
// their instances playing.
class AddCuesCommand : public Command {
public:
    AddCuesCommand(CueLocation at, std::vector<Cue> cues)
        : at_(std::move(at)), cues_(std::move(cues)) {}
    void apply(Show& show) override {
        CueLocation at = at_;
        for (const Cue& c : cues_) { show.insert_cue(at, c); ++at.index; }
    }
    void revert(Show& show) override {
        for (const Cue& c : cues_) show.take_cue(c.id);
    }
    std::string label() const override {
        return "Add " + std::to_string(cues_.size()) + " cues";
    }
    std::vector<std::string> cues_removed_on_revert() const override {
        std::vector<std::string> out;
        for (const Cue& c : cues_) collect_subtree_ids(c, out);
        return out;
    }

private:
    CueLocation at_;
    std::vector<Cue> cues_;
};

// to.index is the insertion index AFTER the cue is removed from its
// source (take-then-insert): moving [a,b,c]'s a to index 2 -> [b,c,a].
class MoveCueCommand : public Command {
public:
    MoveCueCommand(std::string cue_id, CueLocation to)
        : cue_id_(std::move(cue_id)), to_(std::move(to)) {}
    void apply(Show& show) override {
        from_ = show.locate(cue_id_);
        if (auto cue = show.take_cue(cue_id_)) show.insert_cue(to_, std::move(*cue));
    }
    void revert(Show& show) override {
        if (!from_) return;
        if (auto cue = show.take_cue(cue_id_)) show.insert_cue(*from_, std::move(*cue));
    }
    std::string label() const override { return "Move cue"; }

private:
    std::string cue_id_;
    CueLocation to_;
    std::optional<CueLocation> from_;
};

// Moves N cues as one undo step. to.index is read against the tree WITHOUT the
// moved cues -- the panel computes it that way -- so take-then-insert needs no
// off-by-one correction here. Revert walks backwards for the same reason as
// RemoveCuesCommand: each recorded location belongs to the tree as it stood at
// that point of the removal.
class MoveCuesCommand : public Command {
public:
    MoveCuesCommand(std::vector<std::string> ids, CueLocation to)
        : ids_(std::move(ids)), to_(std::move(to)) {}
    void apply(Show& show) override {
        from_.clear();
        std::vector<Cue> block;
        for (const auto& id : ids_) {
            auto loc = show.locate(id);
            auto cue = show.take_cue(id);
            if (loc && cue) {
                from_.emplace_back(*loc, cue->id);
                block.push_back(std::move(*cue));
            }
        }
        CueLocation at = to_;
        for (auto& cue : block) { show.insert_cue(at, cue); ++at.index; }
    }
    void revert(Show& show) override {
        for (auto it = from_.rbegin(); it != from_.rend(); ++it)
            if (auto cue = show.take_cue(it->second))
                show.insert_cue(it->first, std::move(*cue));
    }
    std::string label() const override {
        return "Move " + std::to_string(ids_.size()) + " cues";
    }

private:
    std::vector<std::string> ids_;
    CueLocation to_;
    std::vector<std::pair<CueLocation, std::string>> from_;
};

// Renumbers a list hierarchically: top level start, start+step, ...;
// group children inherit the group number as prefix (2 -> 2.1, 2.2, ...),
// recursively, appending one digit run per depth (child_suffix).
class RenumberCommand : public Command {
public:
    RenumberCommand(std::string list_id, std::int64_t start, std::int64_t step)
        : list_id_(std::move(list_id)), start_(start), step_(step) {}
    void apply(Show& show) override;
    void revert(Show& show) override;
    std::string label() const override { return "Renumber list"; }

private:
    std::string list_id_;
    std::int64_t start_, step_;
    std::vector<std::pair<std::string, CueNumber>> old_numbers_;  // cue id -> number
};

// Colours a cue and, when it is a group, its whole descendance in one
// undoable step: N edit_cue commands would mean N undo entries, so removing
// a group's colour would cost one undo press per child.
class ColorCuesCommand : public Command {
public:
    ColorCuesCommand(std::string cue_id, std::uint32_t color)
        : ids_{std::move(cue_id)}, color_(color) {}
    ColorCuesCommand(std::vector<std::string> ids, std::uint32_t color)
        : ids_(std::move(ids)), color_(color) {}
    void apply(Show& show) override;
    void revert(Show& show) override;
    std::string label() const override {
        return ids_.size() == 1 ? "Color cue"
                                : "Color " + std::to_string(ids_.size()) + " cues";
    }

private:
    std::vector<std::string> ids_;
    std::uint32_t color_;
    std::vector<std::pair<std::string, std::uint32_t>> old_colors_;  // cue id -> color
};

// Action Buttons grid dimensions (rows/cols/pages), undoable (spec §3).
class SetButtonGridCommand : public Command {
public:
    SetButtonGridCommand(std::string set_id, int rows, int cols, int pages)
        : set_id_(std::move(set_id)), rows_(rows), cols_(cols), pages_(pages) {}
    void apply(Show& show) override {
        if (ButtonSet* s = show.find_set(set_id_)) {
            br_ = s->rows; bc_ = s->cols; bp_ = s->pages;
            s->rows = rows_; s->cols = cols_; s->pages = pages_;
        }
    }
    void revert(Show& show) override {
        if (ButtonSet* s = show.find_set(set_id_)) {
            s->rows = br_; s->cols = bc_; s->pages = bp_;
        }
    }
    std::string label() const override { return "Set button grid"; }

private:
    std::string set_id_;
    int rows_, cols_, pages_;
    int br_{0}, bc_{0}, bp_{0};
};

// Full-replace of the Action Buttons layout, undoable (spec §3, §4). Owned
// button cues that disappear (removed or overwritten) are reported so the
// Engine stops their live instances. before/after are supplied by the caller
// (mirrors RemoveBusCommand's affected list) because the Engine queries
// cues_removed_on_apply() before apply() runs.
class SetButtonCommand : public Command {
public:
    SetButtonCommand(std::string set_id, std::string label,
                     std::vector<ButtonSlot> before, std::vector<ButtonSlot> after)
        : set_id_(std::move(set_id)), label_(std::move(label)),
          before_(std::move(before)), after_(std::move(after)) {}
    void apply(Show& show) override { if (ButtonSet* s = show.find_set(set_id_)) s->layout = after_; }
    void revert(Show& show) override { if (ButtonSet* s = show.find_set(set_id_)) s->layout = before_; }
    std::string label() const override { return label_; }
    std::vector<std::string> cues_removed_on_apply() const override {
        return owned_lost(before_, after_);
    }
    std::vector<std::string> cues_removed_on_revert() const override {
        return owned_lost(after_, before_);
    }

private:
    static std::vector<std::string> owned_lost(const std::vector<ButtonSlot>& from,
                                               const std::vector<ButtonSlot>& to) {
        std::set<std::string> kept;
        for (const auto& s : to) if (s.cue) kept.insert(s.cue->id);
        std::vector<std::string> lost;
        for (const auto& s : from)
            if (s.cue && kept.find(s.cue->id) == kept.end()) lost.push_back(s.cue->id);
        return lost;
    }
    std::string set_id_;
    std::string label_;
    std::vector<ButtonSlot> before_;
    std::vector<ButtonSlot> after_;
};

class AddBusCommand : public Command {
public:
    explicit AddBusCommand(Bus bus) : bus_(std::move(bus)) {}
    void apply(Show& show) override { show.buses.push_back(bus_); }
    void revert(Show& show) override {
        show.buses.erase(std::remove_if(show.buses.begin(), show.buses.end(),
                                        [this](const Bus& b) { return b.id == bus_.id; }),
                         show.buses.end());
    }
    std::string label() const override { return "Add bus " + bus_.name; }

private:
    Bus bus_;
};

class EditBusCommand : public Command {
public:
    EditBusCommand(Bus before, Bus after)
        : before_(std::move(before)), after_(std::move(after)) {}
    void apply(Show& show) override {
        if (Bus* b = show.find_bus(after_.id)) *b = after_;
    }
    void revert(Show& show) override {
        if (Bus* b = show.find_bus(before_.id)) *b = before_;
    }
    std::string label() const override { return "Edit bus " + after_.name; }

private:
    Bus before_, after_;
};

// Removing a bus reassigns its cues to the default bus. The affected cue ids
// are captured by the caller (who sees the Show) so the Engine can stop their
// instances first, and apply() records the reassignments for revert().
class RemoveBusCommand : public Command {
public:
    RemoveBusCommand(std::string bus_id, std::vector<std::string> affected_cue_ids)
        : bus_id_(std::move(bus_id)), affected_(std::move(affected_cue_ids)) {}
    void apply(Show& show) override;
    void revert(Show& show) override;
    std::string label() const override { return "Remove bus"; }
    std::vector<std::string> cues_removed_on_apply() const override { return affected_; }

private:
    std::string bus_id_;
    std::vector<std::string> affected_;
    std::optional<Bus> removed_;
    std::size_t index_{0};
    struct RemovedSend { std::string cue_id; std::size_t index; nlohmann::json entry; };
    std::vector<RemovedSend> removed_sends_;   // sends dropped on apply, for revert
};

class AddOscDestinationCommand : public Command {
public:
    explicit AddOscDestinationCommand(OscDestination dest) : dest_(std::move(dest)) {}
    void apply(Show& show) override { show.osc_destinations.push_back(dest_); }
    void revert(Show& show) override {
        show.osc_destinations.erase(
            std::remove_if(show.osc_destinations.begin(), show.osc_destinations.end(),
                           [this](const OscDestination& d) { return d.id == dest_.id; }),
            show.osc_destinations.end());
    }
    std::string label() const override { return "Add OSC destination " + dest_.name; }

private:
    OscDestination dest_;
};

class EditOscDestinationCommand : public Command {
public:
    EditOscDestinationCommand(OscDestination before, OscDestination after)
        : before_(std::move(before)), after_(std::move(after)) {}
    void apply(Show& show) override {
        if (OscDestination* d = show.find_osc_destination(after_.id)) *d = after_;
    }
    void revert(Show& show) override {
        if (OscDestination* d = show.find_osc_destination(before_.id)) *d = before_;
    }
    std::string label() const override { return "Edit OSC destination " + after_.name; }

private:
    OscDestination before_, after_;
};

// No default destination to reassign to (unlike buses): removing just drops the
// destination and revert re-inserts it (same id, same index); cues that
// referenced it keep a dangling id and degrade to broken until re-pointed.
class RemoveOscDestinationCommand : public Command {
public:
    explicit RemoveOscDestinationCommand(std::string id) : id_(std::move(id)) {}
    void apply(Show& show) override;
    void revert(Show& show) override;
    std::string label() const override { return "Remove OSC destination"; }

private:
    std::string id_;
    std::optional<OscDestination> removed_;
    std::size_t index_{0};
};

class AddHttpDestinationCommand : public Command {
public:
    explicit AddHttpDestinationCommand(HttpDestination dest) : dest_(std::move(dest)) {}
    void apply(Show& show) override { show.http_destinations.push_back(dest_); }
    void revert(Show& show) override {
        show.http_destinations.erase(
            std::remove_if(show.http_destinations.begin(), show.http_destinations.end(),
                           [this](const HttpDestination& d) { return d.id == dest_.id; }),
            show.http_destinations.end());
    }
    std::string label() const override { return "Add HTTP destination " + dest_.name; }

private:
    HttpDestination dest_;
};

class EditHttpDestinationCommand : public Command {
public:
    EditHttpDestinationCommand(HttpDestination before, HttpDestination after)
        : before_(std::move(before)), after_(std::move(after)) {}
    void apply(Show& show) override {
        if (HttpDestination* d = show.find_http_destination(after_.id)) *d = after_;
    }
    void revert(Show& show) override {
        if (HttpDestination* d = show.find_http_destination(before_.id)) *d = before_;
    }
    std::string label() const override { return "Edit HTTP destination " + after_.name; }

private:
    HttpDestination before_, after_;
};

// No default destination to reassign to (like OSC): removing drops it and revert
// re-inserts at the same index; cues keep a dangling id and degrade to broken.
class RemoveHttpDestinationCommand : public Command {
public:
    explicit RemoveHttpDestinationCommand(std::string id) : id_(std::move(id)) {}
    void apply(Show& show) override;
    void revert(Show& show) override;
    std::string label() const override { return "Remove HTTP destination"; }

private:
    std::string id_;
    std::optional<HttpDestination> removed_;
    std::size_t index_{0};
};

class AddMidiDestinationCommand : public Command {
public:
    explicit AddMidiDestinationCommand(MidiDestination dest) : dest_(std::move(dest)) {}
    void apply(Show& show) override { show.midi_destinations.push_back(dest_); }
    void revert(Show& show) override {
        show.midi_destinations.erase(
            std::remove_if(show.midi_destinations.begin(), show.midi_destinations.end(),
                           [this](const MidiDestination& d) { return d.id == dest_.id; }),
            show.midi_destinations.end());
    }
    std::string label() const override { return "Add MIDI destination " + dest_.name; }

private:
    MidiDestination dest_;
};

class EditMidiDestinationCommand : public Command {
public:
    EditMidiDestinationCommand(MidiDestination before, MidiDestination after)
        : before_(std::move(before)), after_(std::move(after)) {}
    void apply(Show& show) override {
        if (MidiDestination* d = show.find_midi_destination(after_.id)) *d = after_;
    }
    void revert(Show& show) override {
        if (MidiDestination* d = show.find_midi_destination(before_.id)) *d = before_;
    }
    std::string label() const override { return "Edit MIDI destination " + after_.name; }

private:
    MidiDestination before_, after_;
};

// No default to reassign to (like OSC destinations): remove drops the destination,
// revert re-inserts it (same id, same index); cues/feedback that referenced it keep
// a dangling id until re-pointed.
class RemoveMidiDestinationCommand : public Command {
public:
    explicit RemoveMidiDestinationCommand(std::string id) : id_(std::move(id)) {}
    void apply(Show& show) override;
    void revert(Show& show) override;
    std::string label() const override { return "Remove MIDI destination"; }

private:
    std::string id_;
    std::optional<MidiDestination> removed_;
    std::size_t index_{0};
};

class AddTriggerCommand : public Command {
public:
    explicit AddTriggerCommand(TriggerBinding t) : trigger_(std::move(t)) {}
    void apply(Show& show) override { show.triggers.push_back(trigger_); }
    void revert(Show& show) override {
        show.triggers.erase(
            std::remove_if(show.triggers.begin(), show.triggers.end(),
                           [this](const TriggerBinding& t) { return t.id == trigger_.id; }),
            show.triggers.end());
    }
    std::string label() const override { return "Add trigger"; }

private:
    TriggerBinding trigger_;
};

class EditTriggerCommand : public Command {
public:
    EditTriggerCommand(TriggerBinding before, TriggerBinding after)
        : before_(std::move(before)), after_(std::move(after)) {}
    void apply(Show& show) override {
        if (TriggerBinding* t = show.find_trigger(after_.id)) *t = after_;
    }
    void revert(Show& show) override {
        if (TriggerBinding* t = show.find_trigger(before_.id)) *t = before_;
    }
    std::string label() const override { return "Edit trigger"; }

private:
    TriggerBinding before_, after_;
};

// No default to reassign to (like OSC destinations): remove drops the binding,
// revert re-inserts it (same id, same index).
class RemoveTriggerCommand : public Command {
public:
    explicit RemoveTriggerCommand(std::string id) : id_(std::move(id)) {}
    void apply(Show& show) override;
    void revert(Show& show) override;
    std::string label() const override { return "Remove trigger"; }

private:
    std::string id_;
    std::optional<TriggerBinding> removed_;
    std::size_t index_{0};
};

class AddFeedbackCommand : public Command {
public:
    explicit AddFeedbackCommand(FeedbackBinding f) : fb_(std::move(f)) {}
    void apply(Show& show) override { show.feedback.push_back(fb_); }
    void revert(Show& show) override {
        show.feedback.erase(
            std::remove_if(show.feedback.begin(), show.feedback.end(),
                           [this](const FeedbackBinding& f) { return f.id == fb_.id; }),
            show.feedback.end());
    }
    std::string label() const override { return "Add feedback"; }

private:
    FeedbackBinding fb_;
};

class EditFeedbackCommand : public Command {
public:
    EditFeedbackCommand(FeedbackBinding before, FeedbackBinding after)
        : before_(std::move(before)), after_(std::move(after)) {}
    void apply(Show& show) override {
        if (FeedbackBinding* f = show.find_feedback(after_.id)) *f = after_;
    }
    void revert(Show& show) override {
        if (FeedbackBinding* f = show.find_feedback(before_.id)) *f = before_;
    }
    std::string label() const override { return "Edit feedback"; }

private:
    FeedbackBinding before_, after_;
};

class RemoveFeedbackCommand : public Command {
public:
    explicit RemoveFeedbackCommand(std::string id) : id_(std::move(id)) {}
    void apply(Show& show) override;
    void revert(Show& show) override;
    std::string label() const override { return "Remove feedback"; }

private:
    std::string id_;
    std::optional<FeedbackBinding> removed_;
    std::size_t index_{0};
};

class AddListCommand : public Command {
public:
    AddListCommand(std::string id, std::string name)
        : id_(std::move(id)), name_(std::move(name)) {}
    void apply(Show& show) override {
        prev_active_ = show.active_list_id;
        CueList l; l.id = id_; l.name = name_;
        show.lists.push_back(std::move(l));
        show.active_list_id = id_;
    }
    void revert(Show& show) override {
        show.lists.erase(std::remove_if(show.lists.begin(), show.lists.end(),
                             [this](const CueList& l) { return l.id == id_; }),
                         show.lists.end());
        show.active_list_id = prev_active_;
    }
    std::string label() const override { return "Add list " + name_; }

private:
    std::string id_, name_, prev_active_;
};

class RenameListCommand : public Command {
public:
    RenameListCommand(std::string id, std::string before, std::string after)
        : id_(std::move(id)), before_(std::move(before)), after_(std::move(after)) {}
    void apply(Show& show) override {
        if (CueList* l = show.find_list(id_)) l->name = after_;
    }
    void revert(Show& show) override {
        if (CueList* l = show.find_list(id_)) l->name = before_;
    }
    std::string label() const override { return "Rename list " + after_; }

private:
    std::string id_, before_, after_;
};

class ReorderListCommand : public Command {
public:
    ReorderListCommand(std::string id, std::size_t to_index)
        : id_(std::move(id)), to_(to_index) {}
    void apply(Show& show) override { move_to(show, to_, from_, true); }
    void revert(Show& show) override { std::size_t dummy; move_to(show, from_, dummy, false); }
    std::string label() const override { return "Reorder lists"; }

private:
    void move_to(Show& show, std::size_t dest, std::size_t& record_from, bool record) {
        auto& v = show.lists;
        auto it = std::find_if(v.begin(), v.end(),
                               [this](const CueList& l) { return l.id == id_; });
        if (it == v.end()) return;
        if (record) record_from = static_cast<std::size_t>(it - v.begin());
        CueList moved = std::move(*it);
        v.erase(it);
        std::size_t at = std::min(dest, v.size());
        v.insert(v.begin() + static_cast<std::ptrdiff_t>(at), std::move(moved));
    }
    std::string id_;
    std::size_t to_{0}, from_{0};
};

class RemoveListCommand : public Command {
public:
    RemoveListCommand(std::string list_id, std::vector<std::string> removed_cue_ids)
        : list_id_(std::move(list_id)), removed_(std::move(removed_cue_ids)) {}
    void apply(Show& show) override;
    void revert(Show& show) override;
    std::string label() const override { return "Remove list"; }
    std::vector<std::string> cues_removed_on_apply() const override { return removed_; }

private:
    std::string list_id_;
    std::vector<std::string> removed_;
    std::optional<CueList> removed_list_;
    std::size_t index_{0};
    std::string prev_active_;
};

class AddSetCommand : public Command {
public:
    AddSetCommand(std::string id, std::string name)
        : id_(std::move(id)), name_(std::move(name)) {}
    void apply(Show& show) override {
        prev_active_ = show.active_set_id;
        ButtonSet s; s.id = id_; s.name = name_;
        show.button_sets.push_back(std::move(s));
        show.active_set_id = id_;
    }
    void revert(Show& show) override {
        show.button_sets.erase(std::remove_if(show.button_sets.begin(), show.button_sets.end(),
                                   [this](const ButtonSet& s) { return s.id == id_; }),
                               show.button_sets.end());
        show.active_set_id = prev_active_;
    }
    std::string label() const override { return "Add set " + name_; }

private:
    std::string id_, name_, prev_active_;
};

class RenameSetCommand : public Command {
public:
    RenameSetCommand(std::string id, std::string before, std::string after)
        : id_(std::move(id)), before_(std::move(before)), after_(std::move(after)) {}
    void apply(Show& show) override { if (ButtonSet* s = show.find_set(id_)) s->name = after_; }
    void revert(Show& show) override { if (ButtonSet* s = show.find_set(id_)) s->name = before_; }
    std::string label() const override { return "Rename set " + after_; }

private:
    std::string id_, before_, after_;
};

class ReorderSetCommand : public Command {
public:
    ReorderSetCommand(std::string id, std::size_t to_index)
        : id_(std::move(id)), to_(to_index) {}
    void apply(Show& show) override { move_to(show, to_, from_, true); }
    void revert(Show& show) override { std::size_t dummy; move_to(show, from_, dummy, false); }
    std::string label() const override { return "Reorder sets"; }

private:
    void move_to(Show& show, std::size_t dest, std::size_t& record_from, bool record) {
        auto& v = show.button_sets;
        auto it = std::find_if(v.begin(), v.end(),
                               [this](const ButtonSet& s) { return s.id == id_; });
        if (it == v.end()) return;
        if (record) record_from = static_cast<std::size_t>(it - v.begin());
        ButtonSet moved = std::move(*it);
        v.erase(it);
        std::size_t at = std::min(dest, v.size());
        v.insert(v.begin() + static_cast<std::ptrdiff_t>(at), std::move(moved));
    }
    std::string id_;
    std::size_t to_{0}, from_{0};
};

class RemoveSetCommand : public Command {
public:
    RemoveSetCommand(std::string set_id, std::vector<std::string> removed_cue_ids)
        : set_id_(std::move(set_id)), removed_(std::move(removed_cue_ids)) {}
    void apply(Show& show) override;
    void revert(Show& show) override;
    std::string label() const override { return "Remove set"; }
    std::vector<std::string> cues_removed_on_apply() const override { return removed_; }

private:
    std::string set_id_;
    std::vector<std::string> removed_;
    std::optional<ButtonSet> removed_set_;
    std::size_t index_{0};
    std::string prev_active_;
};

class UndoStack {
public:
    void execute(std::unique_ptr<Command> cmd, Show& show);
    bool can_undo() const { return !done_.empty(); }
    bool can_redo() const { return !undone_.empty(); }
    bool undo(Show& show);
    bool redo(Show& show);
    Command* next_undo() const { return done_.empty() ? nullptr : done_.back().get(); }
    Command* next_redo() const { return undone_.empty() ? nullptr : undone_.back().get(); }

    // Modified flag (spec 3b §B): positional marker against the history plus a
    // sticky flag for mutations outside it (bus faders). Asymmetry is by design:
    // after an external mutation, undoing back to the saved point stays dirty.
    void mark_saved() { saved_depth_ = done_.size(); external_dirty_ = false; }
    void set_external_dirty() { external_dirty_ = true; }
    bool is_dirty() const { return external_dirty_ || done_.size() != saved_depth_; }

private:
    static constexpr std::size_t kUnreachable = static_cast<std::size_t>(-1);
    std::vector<std::unique_ptr<Command>> done_;
    std::vector<std::unique_ptr<Command>> undone_;
    std::size_t saved_depth_{0};
    bool external_dirty_{false};
};

}  // namespace spectra
