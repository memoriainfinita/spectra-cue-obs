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

// A named OSC output target (spec 2026-07-27). Pure data; the host resolves it
// to a socket endpoint. Referenced by an osc cue's params.destination.
struct OscDestination {
    std::string id;
    std::string name;
    std::string host;   // IP literal in v1
    int port{0};
};

// One HTTP header (name/value). Part of an HttpDestination's defaults or an http
// cue's per-request headers.
struct HttpHeader {
    std::string name;
    std::string value;
};

// A named HTTP output target (spec 2026-07-30). Pure data; the host fires the
// request. base_url is scheme://host[:port]; DNS hostnames are fine (the host
// resolves async, unlike OSC's IP literal). headers are defaults every http cue
// against this destination inherits (e.g. Authorization). Referenced by an http
// cue's params.destination.
struct HttpDestination {
    std::string id;
    std::string name;
    std::string base_url;
    std::vector<HttpHeader> headers;
};

// A named MIDI output target (spec 2026-07-29). Pure data; the host resolves
// port_name to a physical output port. Referenced by a midi cue's
// params.destination and by FeedbackOutput.destination.
struct MidiDestination {
    std::string id;
    std::string name;
    std::string port_name;   // matched against the enumerated output port names
};

// A control-surface message that activates a binding. Pure protocol data; the
// host opens the sockets / MIDI ports. `kind` is "midi_note" / "midi_cc" /
// "midi_pc" / "osc". MIDI uses channel (1..16) + number (note or cc/program #);
// OSC uses address.
struct TriggerSource {
    std::string kind;
    int channel{0};
    int number{0};
    std::string address;
};

// What a binding runs. Open catalog: "action_button" / "transport" / "cue" /
// "command". `params` is opaque per kind (the host executes it) — the core never
// learns the catalog, so adding a kind is host-only.
struct TriggerAction {
    std::string kind;
    nlohmann::json params = nlohmann::json::object();
};

// One input binding: a source maps to an action. Several may share a source.
struct TriggerBinding {
    std::string id;
    TriggerSource source;
    TriggerAction action;
    bool enabled{true};
};

// Feedback to control surfaces (spec 2026-07-29): a spectra state drives a MIDI
// output message so a surface LED reflects it. Reverse of TriggerBinding.
struct FeedbackState {
    std::string kind;   // "cue" / "action_button" / "transport"
    nlohmann::json params = nlohmann::json::object();   // opaque per kind
};
struct FeedbackOutput {
    std::string destination;   // MidiDestination id
    std::string type;          // "note_on" / "cc"
    int channel{1};            // 1..16
    int number{0};             // note or cc number
    int on_value{127};         // velocity / cc value when active
    int off_value{0};          // when inactive
};
struct FeedbackBinding {
    std::string id;
    FeedbackState state;
    FeedbackOutput output;
    bool enabled{true};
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

// A named, switchable button grid. The show holds several; one is active.
struct ButtonSet {
    std::string id;
    std::string name;
    int rows{4}, cols{6}, pages{1};
    std::vector<ButtonSlot> layout;
};

// Pure data. Execution state (playhead aside) lives in the Engine and
// never persists: a show always opens cold (spec §3).
struct Show {
    int format_version{1};
    std::string name;
    std::vector<CueList> lists;
    std::string active_list_id;
    std::vector<Bus> buses;
    std::vector<OscDestination> osc_destinations;
    std::vector<MidiDestination> midi_destinations;
    std::vector<HttpDestination> http_destinations;
    std::vector<TriggerBinding> triggers;
    std::vector<FeedbackBinding> feedback;

    std::vector<ButtonSet> button_sets;
    std::string active_set_id;

    Cue* find_cue(const std::string& id);
    Bus* find_bus(const std::string& id);
    OscDestination* find_osc_destination(const std::string& id);
    MidiDestination* find_midi_destination(const std::string& id);
    HttpDestination* find_http_destination(const std::string& id);
    TriggerBinding* find_trigger(const std::string& id);
    FeedbackBinding* find_feedback(const std::string& id);
    const Cue* find_cue(const std::string& id) const;
    bool erase_cue(const std::string& cue_id);
    CueList* find_list(const std::string& id);
    CueList* active_list();
    ButtonSet* find_set(const std::string& id);
    ButtonSet* active_set();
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
