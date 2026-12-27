// SPDX-License-Identifier: GPL-3.0
#include <spectra/engine.h>

#include <algorithm>
#include <functional>
#include <numeric>

#include <spectra/events.h>
#include <spectra/sequence.h>
#include <spectra/show_io.h>

namespace spectra {

Engine::Engine(Clock& clock, CueTypeRegistry& registry, EventBus& bus)
    : clock_(clock), registry_(registry), bus_(bus), timeline_(clock) {
    CueList main;
    main.id = new_id();
    main.name = "Main";
    show_.lists.push_back(main);
    show_.active_list_id = show_.lists.front().id;
    show_.buses.push_back(Bus::main());
    ButtonSet set0;
    set0.id = new_id();
    set0.name = "Set 1";
    show_.button_sets.push_back(set0);
    show_.active_set_id = show_.button_sets.front().id;
}

void Engine::tick() {
    timeline_.tick();
    Ms t = timeline_.now();
    for (auto& l : live_) {
        if (l->media && !l->paused && l->state != CueState::done) {
            l->media->update(t);
        } else if (!l->media && l->snapshot.group_mode == GroupMode::timeline
                   && l->state == CueState::running) {
            // Timeline groups have no media; drive their playhead here. The
            // accumulator advances only while not paused (the transport clock
            // does not freeze on pause). Total comes from the instance
            // snapshot, so a live edit never jumps the playhead.
            if (!l->paused) l->elapsed += t - l->last_now;
            l->last_now = t;
            // Emit the playhead position (elapsed ms) every tick, even when the
            // total is indefinite (a broken, image or looping child): the timeline
            // playhead tracks absolute ms, so it must show regardless. The
            // fraction is 0 when there is no finite total to divide by.
            auto total = duration_of_cue(l->snapshot);
            double p = 0.0;
            if (total && total->count() > 0) {
                p = static_cast<double>(l->elapsed.count()) / total->count();
                if (p > 1.0) p = 1.0;
            }
            Event e;
            e.type = EventType::cue_progress;
            e.cue_id = l->cue_id;
            e.progress = p;
            e.position = l->elapsed;
            e.media_pos = l->elapsed;
            e.time = t;
            bus_.emit(e);
        }
    }
    reap();
}

void Engine::go() {
    CueList* list = show_.active_list();
    if (!list || list->playhead_cue_id.empty()) return;
    std::string fired = list->playhead_cue_id;
    list->playhead_cue_id = next_in_sequence(*list, fired);
    if (armed_ && armed_->first != fired) set_armed(std::nullopt);
    {
        Event e;
        e.type = EventType::playhead_moved;
        e.cue_id = list->playhead_cue_id;
        e.list_id = list->id;
        e.cause = PlayheadCause::advance;
        e.time = timeline_.now();
        bus_.emit(e);
    }
    trigger(fired);
}

void Engine::select(const std::string& cue_id) {
    // A warp preview belongs to one cue; only tear it down when the selection
    // moves to a different cue (re-selecting its own cue, e.g. during a corner
    // drag, must keep it alive).
    if (preview_.media && preview_.cue_id != cue_id) preview_stop();
    CueList* list = show_.list_of(cue_id);
    if (!list) return;
    list->playhead_cue_id = cue_id;
    if (armed_ && armed_->first != cue_id) set_armed(std::nullopt);
    Event e;
    e.type = EventType::playhead_moved;
    e.cue_id = cue_id;
    e.list_id = list->id;
    e.cause = PlayheadCause::select;
    e.time = timeline_.now();
    bus_.emit(e);
}

namespace {
// Depth-first flatten of the active list: group headers, then their children
// (the panel's arrow keys walk the same order).
void flatten_ids(const std::vector<Cue>& cues, std::vector<std::string>& out) {
    for (const Cue& c : cues) {
        out.push_back(c.id);
        flatten_ids(c.children, out);
    }
}
}  // namespace

void Engine::select_step(int step) {
    CueList* list = show_.active_list();
    if (!list || list->cues.empty()) return;
    std::vector<std::string> flat;
    flatten_ids(list->cues, flat);
    std::ptrdiff_t cur = -1;
    for (std::size_t i = 0; i < flat.size(); ++i)
        if (flat[i] == list->playhead_cue_id) { cur = static_cast<std::ptrdiff_t>(i); break; }
    std::ptrdiff_t next = cur < 0 ? 0 : cur + step;   // no playhead: start at the top
    if (next < 0) next = 0;
    if (next >= static_cast<std::ptrdiff_t>(flat.size()))
        next = static_cast<std::ptrdiff_t>(flat.size()) - 1;
    if (next != cur) select(flat[static_cast<std::size_t>(next)]);
}

void Engine::select_next() { select_step(1); }
void Engine::select_prev() { select_step(-1); }

void Engine::set_active_list(const std::string& list_id) {
    if (!show_.find_list(list_id)) return;
    show_.active_list_id = list_id;
    Event e;
    e.type = EventType::active_list_changed;
    e.list_id = list_id;
    e.time = timeline_.now();
    bus_.emit(e);
}

void Engine::set_active_set(const std::string& set_id) {
    if (!show_.find_set(set_id)) return;
    show_.active_set_id = set_id;
    Event e;
    e.type = EventType::active_set_changed;
    e.set_id = set_id;
    e.time = timeline_.now();
    bus_.emit(e);
}

void Engine::trigger(const std::string& cue_id, TriggerMode mode) {
    Cue* cue = show_.find_cue(cue_id);
    if (!cue) return;
    trigger_cue(*cue, mode);
}

// Sampler-style exclusivity: stopping every live instance of *other* cues
// that share this cue's non-zero choke group. Same-id retrigger is handled
// separately in trigger_cue, so it is excluded here. stop() honors each
// victim's fade_out (a group victim has no media and hard-cuts its subtree).
void Engine::choke(const Cue& cue) {
    if (cue.choke_group == 0) return;
    std::vector<std::string> victims;
    for (auto& l : live_) {
        if (l->state == CueState::done) continue;
        if (l->snapshot.choke_group != cue.choke_group) continue;
        if (l->snapshot.id == cue.id) continue;
        if (std::find(victims.begin(), victims.end(), l->cue_id) == victims.end())
            victims.push_back(l->cue_id);
    }
    for (const auto& id : victims) stop(id);
}

// The cue may be a modified copy (a control cue forcing a fade-in): the
// instance snapshots it, the show is never touched.
void Engine::trigger_cue(const Cue& cue, TriggerMode mode) {
    if (live_count(cue.id) > 0) {
        switch (cue.retrigger) {
        case RetriggerPolicy::ignore:
            return;
        case RetriggerPolicy::restart:
            hard_stop(cue.id);  // restart cuts, it never waits for fade_out
            break;
        case RetriggerPolicy::new_instance:
            break;
        }
    }
    choke(cue);
    start_instance(cue, 0, /*out_of_sequence=*/mode == TriggerMode::direct);
}

Engine::LivePtr Engine::start_instance(const Cue& cue, std::uint64_t parent_serial,
                                       bool out_of_sequence,
                                       std::optional<Ms> delay_override) {
    auto live = std::make_shared<Live>();
    live->serial = next_serial_++;
    live->cue_id = cue.id;
    live->snapshot = cue;  // instances never see later edits
    live->parent_serial = parent_serial;
    live->out_of_sequence = out_of_sequence;
    live_.push_back(live);

    Ms delay = delay_override.value_or(cue.pre_wait);
    if (delay > Ms{0}) {
        live->state = CueState::pre_waiting;
        std::uint64_t serial = live->serial;
        timeline_.schedule_in(delay, [this, serial] {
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
    } else if (cue.type == "control") {
        begin_control(live);
    } else if (cue.armed) {
        if (CueType* type = registry_.find(cue.type)) {
            CueTypeCallbacks cb;
            cb.on_finished = [this, serial] {
                marshal_([this, serial] {
                    if (auto l = by_serial(serial)) handle_finished(l);
                });
            };
            cb.on_progress = [this, serial](double p, Ms position) {
                marshal_([this, serial, p, position] {
                    if (auto l = by_serial(serial)) {
                        Event e;
                        e.type = EventType::cue_progress;
                        e.cue_id = l->cue_id;
                        e.progress = p;
                        e.position = position;
                        e.media_pos = position;
                        if (l->media) {
                            e.loops_done = l->media->loops_done();
                            e.loops_total = l->media->loops_total();
                            if (auto mpos = l->media->media_position()) e.media_pos = *mpos;
                        }
                        e.time = timeline_.now();
                        bus_.emit(e);
                    }
                });
            };
            cb.on_error = [this, serial](const std::string& m) {
                marshal_([this, serial, m] {
                    if (auto l = by_serial(serial)) emit(EventType::cue_error, l->cue_id, m);
                });
            };
            // The show never stops because of an error (spec §5): a cue-type
            // throwing or failing to start marks the cue broken; its waits and
            // next actions still run so the sequence continues.
            bool ok = false;
            try {
                live->media = type->create_instance(cue, std::move(cb));
                if (live->media) ok = live->media->start();
            } catch (const std::exception& ex) {
                mark_broken(live->cue_id, ex.what());
            } catch (...) {
                mark_broken(live->cue_id, "unknown error in cue-type");
            }
            if (!ok && live->media) {
                mark_broken(live->cue_id, "start failed");
                live->media.reset();
            }
        }
        if (live->media && armed_ && armed_->first == cue.id) {
            live->media->seek(armed_->second);
            set_armed(std::nullopt);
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

    if (!live->media && cue.group_mode == GroupMode::none && cue.type != "control") {
        // Disarmed or typeless: nothing plays, the cue ends at once.
        // Control cues have no media of their own; begin_control ends them.
        handle_finished(live);
    }
    if (cue.post_wait == Ms{0}) postwait_elapsed(serial);
}

// Play order for one full pass. Sequential unless the group shuffles; a
// reshuffle avoids starting the new pass with `boundary` (the child that
// just ended) so repeat never plays the same cue twice in a row.
void Engine::build_playlist_order(const LivePtr& live, const Cue& g,
                                  std::size_t boundary) {
    auto& order = live->playlist_order;
    order.resize(g.children.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    if (g.playlist_shuffle && order.size() > 1) {
        std::shuffle(order.begin(), order.end(), rng_);
        if (order.front() == boundary) {
            std::size_t other = 1 + rng_() % (order.size() - 1);
            std::swap(order.front(), order[other]);
        }
    }
}

void Engine::begin_group(const LivePtr& live) {
    const Cue& g = live->snapshot;
    if (g.children.empty()) {
        handle_finished(live);
        return;
    }
    switch (g.group_mode) {
    case GroupMode::timeline:
        // All children start together; each child's pre-wait is its offset.
        live->elapsed = Ms{0};
        live->last_now = timeline_.now();
        live->children_pending = static_cast<int>(g.children.size());
        for (const Cue& child : g.children)
            start_instance(child, live->serial, live->out_of_sequence);
        if (armed_ && armed_->first == g.id) {
            Ms at = armed_->second;
            set_armed(std::nullopt);
            seek_group(live, at);
        }
        break;
    case GroupMode::playlist:
        live->playlist_index = 0;
        build_playlist_order(live, g, g.children.size());  // no boundary to avoid yet
        start_instance(g.children[live->playlist_order[0]], live->serial, live->out_of_sequence);
        break;
    case GroupMode::start_first_enter:
        start_instance(g.children[0], live->serial, live->out_of_sequence);
        if (g.children.size() > 1 && !live->out_of_sequence) select(g.children[1].id);
        break;
    case GroupMode::start_first_exit:
    case GroupMode::none:
        start_instance(g.children[0], live->serial, live->out_of_sequence);
        break;
    }
}

void Engine::seek_group(const LivePtr& group, Ms T) {
    const Cue& g = group->snapshot;
    // Guard the pending count so a child_done during teardown can't finish the
    // group mid-reconciliation; the real count is set at the end.
    group->children_pending = static_cast<int>(g.children.size()) + 1;

    auto live_children = children_of(group->serial);
    auto find_live = [&](const std::string& id) -> LivePtr {
        for (auto& c : live_children)
            if (c->cue_id == id && c->state != CueState::done) return c;
        return nullptr;
    };

    int pending = 0;
    for (const Cue& child : g.children) {
        Ms off = child.pre_wait;
        auto d = duration_of_cue(child);
        bool past = d && (off + *d <= T);
        bool in_window = (T >= off) && (!d || T < off + *d);
        LivePtr inst = find_live(child.id);

        if (in_window) {
            if (inst && inst->media && inst->state == CueState::running) {
                inst->media->seek(T - off);            // playing: reposition in place
            } else {
                if (inst) stop_now(inst);              // pre-waiting/media-less: rebuild
                auto started = start_instance(child, group->serial,
                                              group->out_of_sequence, Ms{0});
                if (started->media) started->media->seek(T - off);
            }
            ++pending;
        } else if (past) {
            if (inst) stop_now(inst);
        } else {  // future: off > T
            if (inst) stop_now(inst);
            start_instance(child, group->serial, group->out_of_sequence, off - T);
            ++pending;
        }
    }

    group->elapsed = T;
    group->last_now = timeline_.now();
    group->children_pending = pending;
    if (pending == 0) handle_finished(group);
}

void Engine::begin_control(const LivePtr& live) {
    const Cue& cue = live->snapshot;
    // Transport actions on the target cue; "fade" (the default) ramps a
    // parameter below. The instant actions end the control cue at once.
    const std::string action = cue.params.value("action", "fade");
    if (action != "fade") {
        if (action == "start") {
            if (const Cue* t = show_.find_cue(cue.target)) {
                Cue copy = *t;
                // Duration on the control cue forces a fade-in on the target,
                // whether or not the target has one of its own.
                if (cue.duration_override && *cue.duration_override > Ms{0}) {
                    FadeSpec fs;
                    fs.duration = *cue.duration_override;
                    if (cue.params.contains("curve"))
                        fs.curve = curve_from_json(cue.params["curve"]);
                    copy.fade_in = fs;
                }
                trigger_cue(copy, TriggerMode::direct);
            }
        }
        else if (action == "stop") stop(cue.target);
        else if (action == "pause") pause(cue.target);
        else if (action == "resume") resume(cue.target);
        else if (action == "devamp") devamp(cue.target);
        handle_finished(live);
        return;
    }
    Ms duration = cue.duration_override.value_or(Ms{0});
    std::string param = cue.params.value("param", "");
    if (param.empty()) param = default_fade_param_of(cue.target);
    double to = cue.params.value("to", 0.0);
    bool stop_target = cue.params.value("stop_target", false);
    Curve curve = cue.params.contains("curve") ? curve_from_json(cue.params["curve"]) : Curve{};

    auto targets = live_of(cue.target);
    bool any = false;
    for (auto& t : targets) {
        if (t->media && !param.empty()) {
            t->media->fade_to(param, to, curve, duration);
            any = true;
        }
    }
    if (!any) {
        handle_finished(live);
        return;
    }
    std::uint64_t serial = live->serial;
    std::string target_id = cue.target;
    timeline_.schedule_in(duration, [this, serial, target_id, stop_target] {
        if (auto l = by_serial(serial)) {
            if (l->state == CueState::done) return;
            if (stop_target) stop(target_id);
            handle_finished(l);
        }
    }, serial);
}

std::string Engine::default_fade_param_of(const std::string& cue_id) const {
    const Cue* cue = show_.find_cue(cue_id);
    if (!cue) return {};
    CueType* type = registry_.find(cue->type);
    if (!type) return {};
    return type->descriptor().default_fade_param.value_or("");
}

void Engine::child_done(std::uint64_t group_serial) {
    auto group = by_serial(group_serial);
    if (!group || group->state == CueState::done || group->finished) return;
    const Cue& g = group->snapshot;
    switch (g.group_mode) {
    case GroupMode::timeline:
        if (--group->children_pending <= 0) handle_finished(group);
        break;
    case GroupMode::playlist:
        ++group->playlist_index;
        if (group->playlist_index < g.children.size()) {
            start_instance(g.children[group->playlist_order[group->playlist_index]],
                           group->serial, group->out_of_sequence);
        } else if (g.playlist_repeat) {
            std::size_t boundary = group->playlist_order.back();
            build_playlist_order(group, g, boundary);
            group->playlist_index = 0;
            start_instance(g.children[group->playlist_order[0]], group->serial,
                           group->out_of_sequence);
        } else {
            handle_finished(group);
        }
        break;
    case GroupMode::start_first_enter:
    case GroupMode::start_first_exit:
    case GroupMode::none:
        handle_finished(group);
        break;
    }
}

void Engine::mark_done(const LivePtr& live) {
    if (live->state == CueState::done) return;
    live->state = CueState::done;
    if (live->parent_serial) child_done(live->parent_serial);
}

std::vector<Engine::LivePtr> Engine::children_of(std::uint64_t group_serial) const {
    std::vector<LivePtr> out;
    for (auto& l : live_)
        if (l->parent_serial == group_serial && l->state != CueState::done) out.push_back(l);
    return out;
}

void Engine::pause_live(const LivePtr& live) {
    if (live->paused || live->state == CueState::done) return;
    live->paused = true;
    timeline_.suspend(live->serial);  // pre/post-wait, override end, fades freeze
    if (live->media) live->media->pause();
    for (auto& child : children_of(live->serial)) pause_live(child);
}

void Engine::resume_live(const LivePtr& live) {
    if (!live->paused) return;
    live->paused = false;
    timeline_.resume_owner(live->serial);
    if (live->media) live->media->resume();
    for (auto& child : children_of(live->serial)) resume_live(child);
}

std::optional<Ms> Engine::cue_duration(const std::string& cue_id) const {
    const Cue* cue = show_.find_cue(cue_id);
    if (!cue) return std::nullopt;
    return duration_of_cue(*cue);
}

std::optional<Ms> Engine::cue_natural_duration(const std::string& cue_id) const {
    const Cue* cue = show_.find_cue(cue_id);
    if (!cue) return std::nullopt;
    Cue bare = *cue;               // effective duration with the override removed
    bare.duration_override.reset();
    // Same for a media cue, whose trim is its out-point.
    if (is_media_cue(bare) && bare.params.is_object()) bare.params.erase("media_out_ms");
    return duration_of_cue(bare);
}

std::optional<Ms> Engine::duration_of_cue(const Cue& cue) const {
    if (cue.group_mode != GroupMode::none) {
        // Groups derive duration from children; their own override is ignored.
        if (cue.children.empty()) return Ms{0};
        switch (cue.group_mode) {
        case GroupMode::timeline: {
            Ms longest{0};
            for (const Cue& ch : cue.children) {
                auto d = duration_of_cue(ch);
                if (!d) return std::nullopt;
                Ms end = ch.pre_wait + *d;
                if (end > longest) longest = end;
            }
            return longest;
        }
        case GroupMode::playlist: {
            if (cue.playlist_repeat) return std::nullopt;  // loops until stopped
            Ms sum{0};
            for (const Cue& ch : cue.children) {
                auto d = duration_of_cue(ch);
                if (!d) return std::nullopt;
                sum += ch.pre_wait + *d;
            }
            return sum;
        }
        case GroupMode::start_first_enter:
        case GroupMode::start_first_exit:
        case GroupMode::none:
            return duration_of_cue(cue.children.front());
        }
    }
    if (cue.duration_override) return cue.duration_override;
    if (CueType* type = registry_.find(cue.type)) return type->duration_of(cue);
    return std::nullopt;
}

void Engine::handle_finished(const LivePtr& live) {
    if (live->finished || live->state == CueState::done) return;
    live->finished = true;
    emit(EventType::cue_finished, live->cue_id);
    if (!live->out_of_sequence) {
        const Cue& cue = live->snapshot;
        if (cue.next_action == NextAction::trigger_after_end) {
            std::string next = next_after(live->cue_id);
            if (!next.empty()) trigger(next);
        }
    }
    finish_if_complete(live);
}

void Engine::postwait_elapsed(std::uint64_t serial) {
    auto live = by_serial(serial);
    if (!live || live->state == CueState::done) return;
    live->postwait_done = true;
    if (!live->out_of_sequence) {
        const Cue& cue = live->snapshot;
        if (cue.next_action == NextAction::trigger_after_postwait) {
            std::string next = next_after(live->cue_id);
            if (!next.empty()) trigger(next);
        }
    }
    finish_if_complete(live);
}

std::string Engine::next_after(const std::string& cue_id) {
    CueList* list = show_.list_of(cue_id);
    return list ? next_in_sequence(*list, cue_id) : std::string{};
}

void Engine::finish_if_complete(const LivePtr& live) {
    if (live->finished && live->postwait_done)
        mark_done(live);
    else if (live->finished)
        live->state = CueState::post_waiting;
}

void Engine::stop_now(const LivePtr& live) {
    if (live->state == CueState::done) return;
    live->finished = true;      // set first: child_done must see a finished group
    live->postwait_done = true;
    for (auto& child : children_of(live->serial)) stop_now(child);
    if (live->media) live->media->stop();
    emit(EventType::cue_stopped, live->cue_id);
    mark_done(live);
}

void Engine::stop(const std::string& cue_id) {
    for (auto& live : live_of(cue_id)) {
        if (live->fading_out || live->state == CueState::done) {
            stop_now(live);  // second stop: cut immediately
            continue;
        }
        const Cue& cue = live->snapshot;
        std::string param = default_fade_param_of(cue.id);
        if (cue.fade_out && cue.fade_out->duration > Ms{0} && live->media &&
            live->state == CueState::running && !param.empty()) {
            live->fading_out = true;
            live->media->fade_to(param, 0.0, cue.fade_out->curve, cue.fade_out->duration);
            std::uint64_t serial = live->serial;
            timeline_.schedule_in(cue.fade_out->duration, [this, serial] {
                if (auto l = by_serial(serial)) stop_now(l);
            }, serial);
        } else {
            stop_now(live);
        }
    }
}

void Engine::hard_stop(const std::string& cue_id) {
    for (auto& live : live_of(cue_id)) stop_now(live);
}

void Engine::pause(const std::string& cue_id) {
    bool any = false;
    for (auto& live : live_of(cue_id)) {
        if (!live->paused && live->state != CueState::done) any = true;
        pause_live(live);
    }
    if (any) emit(EventType::cue_paused, cue_id);
}

void Engine::resume(const std::string& cue_id) {
    bool any = false;
    for (auto& live : live_of(cue_id)) {
        if (live->paused) any = true;
        resume_live(live);
    }
    if (any) emit(EventType::cue_resumed, cue_id);
}

void Engine::devamp(const std::string& cue_id) {
    bool any = false;
    for (auto& live : live_of(cue_id)) {
        if (live->media && live->media->vamping()) any = true;
        if (live->media) live->media->devamp();
    }
    if (any) emit(EventType::cue_devamped, cue_id);
}

void Engine::cut_all() {
    panic_until_ = Ms{0};
    auto snapshot = live_;   // stopping mutates live_
    for (auto& live : snapshot) stop_now(live);
    preview_stop();
}

void Engine::panic() {
    emit(EventType::panic, "");
    // Nothing survives a panic paused; leaving the transport in pause mode
    // would strand the UI's pause button with nothing to resume.
    if (transport_paused_) {
        transport_paused_ = false;
        emit(EventType::transport_resumed, "");
    }
    if (timeline_.now() < panic_until_) {
        // Second panic while the first is still fading: hard cut.
        cut_all();
        return;
    }
    // Snapshot: stopping mutates live_.
    auto snapshot = live_;
    bool any_fading = false;
    for (auto& live : snapshot) {
        if (live->state == CueState::done) continue;
        std::string param = default_fade_param_of(live->cue_id);
        // Paused cues hard-cut: their media is silent (nothing to fade) and
        // their timers are suspended (a scheduled stop would never fire).
        if (panic_fade_ > Ms{0} && live->media && !param.empty() &&
            live->state == CueState::running && !live->paused) {
            live->fading_out = true;
            live->media->fade_to(param, 0.0, Curve{}, panic_fade_);
            any_fading = true;
            std::uint64_t serial = live->serial;
            timeline_.schedule_in(panic_fade_, [this, serial] {
                if (auto l = by_serial(serial)) stop_now(l);
            }, serial);
        } else {
            stop_now(live);
        }
    }
    if (any_fading) panic_until_ = timeline_.now() + panic_fade_;
}

// Pause-all pauses the cues that are running (per-owner suspend freezes each
// one's waits and fades); the transport clock keeps running, so a GO fired
// while paused starts a new cue that runs normally.
void Engine::pause_all() {
    transport_paused_ = true;
    for (auto& live : live_)
        if (live->parent_serial == 0) pause_live(live);
    emit(EventType::transport_paused, "");
}

void Engine::resume_all() {
    transport_paused_ = false;
    for (auto& live : live_)
        if (live->parent_serial == 0) resume_live(live);
    emit(EventType::transport_resumed, "");
}

bool Engine::is_paused(const std::string& cue_id) const {
    for (auto& live : live_of(cue_id))
        if (live->paused) return true;
    return false;
}

void Engine::fade_to(const std::string& cue_id, const std::string& param, double value,
                     const Curve& curve, Ms duration) {
    for (auto& live : live_of(cue_id))
        if (live->media) live->media->fade_to(param, value, curve, duration);
}

void Engine::seek(const std::string& cue_id, Ms position) {
    const Cue* cue = show_.find_cue(cue_id);
    bool is_timeline = cue && cue->group_mode == GroupMode::timeline;
    auto total = cue_duration(cue_id);
    // A leaf needs a finite duration to place a seek; a timeline group reconciles
    // its children at an absolute position, so it stays seekable even when its
    // total is indefinite (a broken, image or looping child).
    if (!total && !is_timeline) return;
    if (position < Ms{0}) position = Ms{0};
    if (total && position > *total) position = *total;

    bool has_live = false;
    for (auto& l : live_of(cue_id))
        if (l->state != CueState::done) { has_live = true; break; }
    if (!has_live) { set_armed(std::make_pair(cue_id, position)); return; }   // Load to Time

    if (is_timeline) {
        for (auto& g : live_of(cue_id))
            if (g->state != CueState::done) seek_group(g, position);
        return;
    }
    for (auto& l : live_of(cue_id)) {
        if (l->state == CueState::done) continue;
        if (l->media) l->media->seek(position);
    }
}

void Engine::preview_stop() {
    if (preview_.media) { preview_.media->stop(); preview_.media.reset(); }
    preview_.cue_id.clear();
    preview_.playing = false;
}

void Engine::preview_corner_pin(const std::string& cue_id, bool on) {
    preview_stop();
    if (!on) return;
    if (live_count(cue_id) > 0) return;   // already visible; edit the live instance
    const Cue* cue = show_.find_cue(cue_id);
    if (!cue) return;
    CueType* type = registry_.find(cue->type);
    if (!type) return;
    auto inst = type->create_instance(*cue, CueTypeCallbacks{});
    if (!inst || !inst->start()) return;
    inst->pause();   // freeze the frame (and silence video); no-op for images
    preview_.cue_id = cue_id;
    preview_.media = std::move(inst);
}

void Engine::set_corner_pin(const std::string& cue_id, const std::array<double, 8>& corners) {
    if (preview_.media && preview_.cue_id == cue_id) preview_.media->set_corner_pin(corners);
    for (auto& l : live_of(cue_id))
        if (l->media) l->media->set_corner_pin(corners);
}

void Engine::preview_play() {
    if (!preview_.media) return;
    preview_.media->resume();
    preview_.playing = true;
}

void Engine::preview_pause() {
    if (!preview_.media) return;
    preview_.media->pause();
    preview_.playing = false;
}

void Engine::preview_seek(Ms position) {
    if (preview_.media) preview_.media->seek(position);
}

Engine::PreviewState Engine::preview_state() const {
    PreviewState s;
    if (!preview_.media) return s;   // active=false
    s.active = true;
    s.cue_id = preview_.cue_id;
    s.playing = preview_.playing;
    s.position = preview_.media->media_position();
    s.duration = preview_.media->duration();
    return s;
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
    if (logger_) {
        std::string line = std::string(event_type_name(type));
        if (!cue_id.empty()) line += " " + cue_id;
        if (!msg.empty()) line += " (" + msg + ")";
        logger_->log(timeline_.now(), line);
    }
}

void Engine::set_armed(std::optional<std::pair<std::string, Ms>> a) {
    armed_ = std::move(a);
    Event e;
    e.type = EventType::cue_armed;
    if (armed_) { e.cue_id = armed_->first; e.position = armed_->second; }
    e.time = timeline_.now();
    bus_.emit(e);   // empty cue_id = cleared
}

void Engine::emit_modified_if_changed(bool was_dirty) {
    bool now = undo_stack_.is_dirty();
    if (now == was_dirty) return;
    Event e;
    e.type = EventType::show_modified_changed;
    e.modified = now;
    e.time = timeline_.now();
    bus_.emit(e);
}

void Engine::mark_show_saved() {
    bool before = undo_stack_.is_dirty();
    undo_stack_.mark_saved();
    emit_modified_if_changed(before);
}

void Engine::mark_external_dirty() {
    bool before = undo_stack_.is_dirty();
    undo_stack_.set_external_dirty();
    emit_modified_if_changed(before);
}

void Engine::load_show(Show show) {
    bool before = undo_stack_.is_dirty();
    preview_stop();   // any warp preview belongs to the outgoing show
    // Hard stop, no fades: the old document ends here.
    auto snapshot = live_;
    for (auto& live : snapshot) stop_now(live);
    reap();
    show_ = std::move(show);
    if (!show_.find_list(show_.active_list_id) && !show_.lists.empty())
        show_.active_list_id = show_.lists.front().id;
    if (show_.button_sets.empty()) {
        ButtonSet set0; set0.id = new_id(); set0.name = "Set 1";
        show_.button_sets.push_back(set0);
    }
    if (!show_.find_set(show_.active_set_id))
        show_.active_set_id = show_.button_sets.front().id;
    undo_stack_ = UndoStack{};
    if (show_.buses.empty()) show_.buses.push_back(Bus::main());
    validate_all();
    emit_modified_if_changed(before);
    emit(EventType::show_loaded, "");
}

void Engine::update_cue(const Cue& edited) {
    Cue* cue = show_.find_cue(edited.id);
    if (!cue) return;
    *cue = edited;  // live snapshots are copies: next start picks this up
    emit(EventType::show_edited, edited.id);
    bool before = undo_stack_.is_dirty();
    undo_stack_.set_external_dirty();
    emit_modified_if_changed(before);
}

void Engine::remove_cue(const std::string& cue_id) {
    const Cue* doomed = show_.find_cue(cue_id);
    if (!doomed) return;
    // Deleting a cue stops its instances first (spec §1); a group takes its
    // children with it, so every one of them has to be stopped too.
    for (const auto& id : collect_subtree_ids(*doomed)) stop(id);
    if (CueList* list = show_.list_of(cue_id)) {
        if (list->playhead_cue_id == cue_id)
            list->playhead_cue_id = next_in_sequence(*list, cue_id);
    }
    show_.erase_cue(cue_id);
    emit(EventType::show_edited, cue_id);
    bool before = undo_stack_.is_dirty();
    undo_stack_.set_external_dirty();
    emit_modified_if_changed(before);
}

// The doomed ids go as a block, so stepping one place can land on another cue
// that is also about to disappear. Keep stepping until the candidate survives.
// The order of the id list is not ours to choose: it comes from the bridge.
void Engine::move_playhead_off(const std::vector<std::string>& doomed) {
    std::set<std::string> gone(doomed.begin(), doomed.end());
    for (const auto& id : doomed) {
        CueList* list = show_.list_of(id);
        if (!list || list->playhead_cue_id != id) continue;
        std::string next = next_in_sequence(*list, id);
        std::set<std::string> seen;   // a malformed list must not loop forever
        while (!next.empty() && gone.count(next) && seen.insert(next).second)
            next = next_in_sequence(*list, next);
        list->playhead_cue_id = gone.count(next) ? std::string{} : next;
    }
}

void Engine::execute_command(std::unique_ptr<Command> cmd) {
    if (!cmd) return;
    bool before = undo_stack_.is_dirty();
    {
        auto doomed = cmd->cues_removed_on_apply();
        for (const auto& id : doomed) stop(id);
        move_playhead_off(doomed);
    }
    undo_stack_.execute(std::move(cmd), show_);
    emit(EventType::show_edited, "");
    emit_modified_if_changed(before);
}

bool Engine::undo() {
    bool before = undo_stack_.is_dirty();
    if (Command* cmd = undo_stack_.next_undo()) {
        auto doomed = cmd->cues_removed_on_revert();
        for (const auto& id : doomed) stop(id);
        move_playhead_off(doomed);
    }
    bool ok = undo_stack_.undo(show_);
    if (ok) {
        emit(EventType::show_edited, "");
        emit_modified_if_changed(before);
    }
    return ok;
}

bool Engine::redo() {
    bool before = undo_stack_.is_dirty();
    if (Command* cmd = undo_stack_.next_redo()) {
        auto doomed = cmd->cues_removed_on_apply();
        for (const auto& id : doomed) stop(id);
        move_playhead_off(doomed);
    }
    bool ok = undo_stack_.redo(show_);
    if (ok) {
        emit(EventType::show_edited, "");
        emit_modified_if_changed(before);
    }
    return ok;
}

void Engine::mark_broken(const std::string& cue_id, const std::string& reason) {
    broken_.insert(cue_id);
    emit(EventType::cue_broken, cue_id, reason);
    emit(EventType::cue_error, cue_id, reason);
}

void Engine::report_error(const std::string& cue_id, const std::string& message) {
    emit(EventType::cue_error, cue_id, message);
}

void Engine::validate_all() {
    broken_.clear();
    show_.for_each_cue([&](Cue& c) {
        if (c.group_mode != GroupMode::none) return;  // groups carry no target
        if (c.type == "control") {
            if (!show_.find_cue(c.target)) mark_broken(c.id, "control target not found");
            return;
        }
        CueType* type = registry_.find(c.type);
        if (!type) {
            mark_broken(c.id, "unknown cue-type: " + c.type);
        } else {
            bool ok = false;
            try { ok = type->validate(c); } catch (...) {}
            if (!ok) mark_broken(c.id, "validation failed");
        }
    });
}

void Engine::revalidate_cue(const std::string& id) {
    const Cue* c = show_.find_cue(id);
    if (!c) return;
    bool ok = true;   // groups carry no target; treat as valid
    if (c->group_mode == GroupMode::none) {
        if (c->type == "control") {
            ok = show_.find_cue(c->target) != nullptr;
        } else if (CueType* type = registry_.find(c->type)) {
            try { ok = type->validate(*c); } catch (...) { ok = false; }
        } else {
            ok = false;
        }
    }
    if (ok) broken_.erase(id);
    else    broken_.insert(id);
}

EngineSnapshot Engine::snapshot() const {
    EngineSnapshot snap;
    for (const auto& l : live_)
        if (l->state != CueState::done) {
            LiveInfo li{l->cue_id, l->state, l->paused, l->media && l->media->vamping()};
            if (l->media) { li.loops_done = l->media->loops_done(); li.loops_total = l->media->loops_total(); }
            snap.live.push_back(li);
        }
    for (const auto& list : show_.lists)
        snap.playheads.emplace_back(list.id, list.playhead_cue_id);
    snap.active_list_id = show_.active_list_id;
    snap.active_set_id = show_.active_set_id;
    snap.broken.assign(broken_.begin(), broken_.end());
    snap.transport_paused = transport_paused_;
    snap.modified = undo_stack_.is_dirty();
    if (armed_) { snap.armed_cue_id = armed_->first; snap.armed_position = armed_->second; }
    return snap;
}

void Engine::reap() {
    live_.erase(std::remove_if(live_.begin(), live_.end(),
                               [](const LivePtr& l) { return l->state == CueState::done; }),
                live_.end());
}

}  // namespace spectra
