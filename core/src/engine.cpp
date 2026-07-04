// SPDX-License-Identifier: GPL-3.0
#include <spectra/engine.h>

#include <algorithm>

#include <spectra/sequence.h>

namespace spectra {

Engine::Engine(Clock& clock, CueTypeRegistry& registry, EventBus& bus)
    : clock_(clock), registry_(registry), bus_(bus), timeline_(clock) {
    CueList main;
    main.id = new_id();
    main.name = "Main";
    show_.lists.push_back(main);
    show_.active_list_id = show_.lists.front().id;
}

void Engine::tick() {
    timeline_.tick();
    reap();
}

void Engine::go() {
    CueList* list = show_.active_list();
    if (!list || list->playhead_cue_id.empty()) return;
    std::string fired = list->playhead_cue_id;
    list->playhead_cue_id = next_in_sequence(*list, fired);
    {
        Event e;
        e.type = EventType::playhead_moved;
        e.cue_id = list->playhead_cue_id;
        e.list_id = list->id;
        e.time = timeline_.now();
        bus_.emit(e);
    }
    trigger(fired);
}

void Engine::select(const std::string& cue_id) {
    CueList* list = show_.list_of(cue_id);
    if (!list) return;
    list->playhead_cue_id = cue_id;
    Event e;
    e.type = EventType::playhead_moved;
    e.cue_id = cue_id;
    e.list_id = list->id;
    e.time = timeline_.now();
    bus_.emit(e);
}

void Engine::set_active_list(const std::string& list_id) {
    if (show_.find_list(list_id)) show_.active_list_id = list_id;
}

void Engine::trigger(const std::string& cue_id) {
    Cue* cue = show_.find_cue(cue_id);
    if (!cue) return;
    if (live_count(cue_id) > 0) {
        switch (cue->retrigger) {
        case RetriggerPolicy::ignore:
            return;
        case RetriggerPolicy::restart:
            stop(cue_id);
            break;
        case RetriggerPolicy::new_instance:
            break;
        }
    }
    start_instance(*cue);
}

Engine::LivePtr Engine::start_instance(const Cue& cue, std::uint64_t parent_serial) {
    auto live = std::make_shared<Live>();
    live->serial = next_serial_++;
    live->cue_id = cue.id;
    live->snapshot = cue;  // instances never see later edits
    live->parent_serial = parent_serial;
    live_.push_back(live);

    if (cue.pre_wait > Ms{0}) {
        live->state = CueState::pre_waiting;
        std::uint64_t serial = live->serial;
        timeline_.schedule_in(cue.pre_wait, [this, serial] {
            if (auto l = by_serial(serial))
                if (l->state == CueState::pre_waiting) begin(l);
        }, serial);  // owner tag: per-cue pause suspends this timer
    } else {
        begin(live);
    }
    return live;
}

void Engine::begin(const LivePtr& live) {
    const Cue& cue = live->snapshot;
    std::uint64_t serial = live->serial;
    live->state = CueState::running;
    emit(EventType::cue_started, live->cue_id);

    // Post-wait clock starts when the cue starts (spec §1).
    live->postwait_done = false;
    if (cue.post_wait > Ms{0})
        timeline_.schedule_in(cue.post_wait, [this, serial] { postwait_elapsed(serial); },
                              serial);

    if (cue.group_mode != GroupMode::none) {
        begin_group(live);  // task 10; until then groups end immediately
    } else if (cue.armed) {
        if (CueType* type = registry_.find(cue.type)) {
            CueTypeCallbacks cb;
            cb.on_finished = [this, serial] {
                if (auto l = by_serial(serial)) handle_finished(l);
            };
            cb.on_progress = [this, serial](double p, Ms position) {
                if (auto l = by_serial(serial)) {
                    Event e;
                    e.type = EventType::cue_progress;
                    e.cue_id = l->cue_id;
                    e.progress = p;
                    e.position = position;
                    e.time = timeline_.now();
                    bus_.emit(e);
                }
            };
            cb.on_error = [this, serial](const std::string& m) {
                if (auto l = by_serial(serial)) emit(EventType::cue_error, l->cue_id, m);
            };
            live->media = type->create_instance(cue, std::move(cb));
            if (live->media) live->media->start();
        }
        if (live->media && cue.duration_override) {
            timeline_.schedule_in(*cue.duration_override, [this, serial] {
                if (auto l = by_serial(serial)) {
                    if (l->finished || l->state == CueState::done) return;
                    if (l->media) l->media->stop();
                    handle_finished(l);
                }
            }, serial);
        }
    }

    if (!live->media && cue.group_mode == GroupMode::none) {
        // Disarmed or typeless: nothing plays, the cue ends at once.
        handle_finished(live);
    }
    if (cue.post_wait == Ms{0}) postwait_elapsed(serial);
}

void Engine::begin_group(const LivePtr& live) {
    handle_finished(live);  // task 10 replaces this stub
}

void Engine::handle_finished(const LivePtr& live) {
    if (live->finished || live->state == CueState::done) return;
    live->finished = true;
    emit(EventType::cue_finished, live->cue_id);
    if (!live->preview) {
        const Cue& cue = live->snapshot;
        if (cue.next_action == NextAction::trigger_after_end) {
            std::string next = next_after(live->cue_id);
            if (!next.empty()) trigger(next);
        } else if (cue.next_action == NextAction::select_after_end) {
            std::string next = next_after(live->cue_id);
            if (!next.empty()) select(next);
        }
    }
    finish_if_complete(live);
}

void Engine::postwait_elapsed(std::uint64_t serial) {
    auto live = by_serial(serial);
    if (!live || live->state == CueState::done) return;
    live->postwait_done = true;
    if (!live->preview) {
        const Cue& cue = live->snapshot;
        if (cue.next_action == NextAction::trigger_after_postwait) {
            std::string next = next_after(live->cue_id);
            if (!next.empty()) trigger(next);
        } else if (cue.next_action == NextAction::select_after_postwait) {
            std::string next = next_after(live->cue_id);
            if (!next.empty()) select(next);
        }
    }
    finish_if_complete(live);
}

std::string Engine::next_after(const std::string& cue_id) {
    CueList* list = show_.list_of(cue_id);
    return list ? next_in_sequence(*list, cue_id) : std::string{};
}

void Engine::finish_if_complete(const LivePtr& live) {
    if (live->finished && live->postwait_done) {
        live->state = CueState::done;
    } else if (live->finished) {
        live->state = CueState::post_waiting;
    }
}

void Engine::stop_now(const LivePtr& live) {
    if (live->state == CueState::done) return;
    if (live->media) live->media->stop();
    live->finished = true;
    live->postwait_done = true;
    live->state = CueState::done;
    emit(EventType::cue_stopped, live->cue_id);
}

void Engine::stop(const std::string& cue_id) {
    for (auto& live : live_of(cue_id)) stop_now(live);
}

void Engine::pause(const std::string& cue_id) {
    for (auto& live : live_of(cue_id))
        if (live->media) live->media->pause();
}

void Engine::resume(const std::string& cue_id) {
    for (auto& live : live_of(cue_id))
        if (live->media) live->media->resume();
}

void Engine::fade_to(const std::string& cue_id, const std::string& param, double value,
                     const Curve& curve, Ms duration) {
    for (auto& live : live_of(cue_id))
        if (live->media) live->media->fade_to(param, value, curve, duration);
}

std::size_t Engine::live_count(const std::string& cue_id) const {
    return live_of(cue_id).size();
}

std::vector<CueState> Engine::live_states(const std::string& cue_id) const {
    std::vector<CueState> out;
    for (auto& live : live_of(cue_id)) out.push_back(live->state);
    return out;
}

Engine::LivePtr Engine::by_serial(std::uint64_t serial) const {
    for (auto& l : live_)
        if (l->serial == serial) return l;
    return nullptr;
}

std::vector<Engine::LivePtr> Engine::live_of(const std::string& cue_id) const {
    std::vector<LivePtr> out;
    for (auto& l : live_)
        if (l->cue_id == cue_id) out.push_back(l);
    return out;
}

void Engine::emit(EventType type, const std::string& cue_id, const std::string& msg) {
    Event e;
    e.type = type;
    e.cue_id = cue_id;
    e.message = msg;
    e.time = timeline_.now();
    bus_.emit(e);
}

void Engine::reap() {
    live_.erase(std::remove_if(live_.begin(), live_.end(),
                               [](const LivePtr& l) { return l->state == CueState::done; }),
                live_.end());
}

}  // namespace spectra
