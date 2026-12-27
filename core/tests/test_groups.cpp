// SPDX-License-Identifier: GPL-3.0
#include <algorithm>
#include <catch2/catch_amalgamated.hpp>
#include <spectra/engine.h>
#include "fake_cue_type.h"
#include "simulated_clock.h"

using namespace spectra;
using namespace std::chrono_literals;

namespace {
struct Fixture {
    SimulatedClock clock;
    CueTypeRegistry registry;
    EventBus bus;
    std::shared_ptr<FakeCueType> fake = std::make_shared<FakeCueType>();
    Engine engine{clock, registry, bus};
    Fixture() {
        registry.register_type(fake);
        // Tests hold Cue& into this vector; keep them stable across add_cue.
        engine.show().active_list()->cues.reserve(64);
    }

    // Builds group "1" with children "1.1", "1.2" and appends cue "2" after it.
    Cue* build_group(GroupMode mode, Ms child2_prewait = Ms{0}) {
        Cue g = Cue::make("1", "group");
        g.group_mode = mode;
        g.children.push_back(Cue::make("1.1", "fake"));
        Cue c2 = Cue::make("1.2", "fake");
        c2.pre_wait = child2_prewait;
        g.children.push_back(c2);
        auto* list = engine.show().active_list();
        list->cues.push_back(g);
        list->cues.push_back(Cue::make("2", "fake"));
        return &list->cues[0];
    }
    void step(Ms d) { clock.advance(d); engine.tick(); }
};
}  // namespace

TEST_CASE("timeline group starts children at their offsets", "[groups]") {
    Fixture f;
    Cue* g = f.build_group(GroupMode::timeline, 100ms);
    f.engine.trigger(g->id);
    REQUIRE(f.fake->created.size() == 1);  // child 1.1 at offset 0
    f.step(100ms);
    REQUIRE(f.fake->created.size() == 2);  // child 1.2 at offset 100

    // group is done only when every child is done
    f.fake->created[0]->finish();
    f.step(0ms);
    REQUIRE(f.engine.live_count(g->id) == 1);
    f.fake->created[1]->finish();
    f.step(0ms);
    REQUIRE(f.engine.live_count(g->id) == 0);
}

TEST_CASE("playlist group runs children sequentially", "[groups]") {
    Fixture f;
    Cue* g = f.build_group(GroupMode::playlist);
    f.engine.trigger(g->id);
    REQUIRE(f.fake->created.size() == 1);
    f.fake->created[0]->finish();
    f.step(0ms);
    REQUIRE(f.fake->created.size() == 2);
    f.fake->created[1]->finish();
    f.step(0ms);
    REQUIRE(f.engine.live_count(g->id) == 0);
}

TEST_CASE("start_first_enter fires first child and selects the second", "[groups]") {
    Fixture f;
    Cue* g = f.build_group(GroupMode::start_first_enter);
    f.engine.trigger(g->id);
    REQUIRE(f.fake->created.size() == 1);
    REQUIRE(f.engine.show().active_list()->playhead_cue_id == g->children[1].id);
}

TEST_CASE("start_first_exit fires first child and leaves the playhead alone", "[groups]") {
    Fixture f;
    Cue* g = f.build_group(GroupMode::start_first_exit);
    auto* list = f.engine.show().active_list();
    f.engine.select(g->id);
    f.engine.go();  // fires group, playhead moves past it to cue "2"
    REQUIRE(f.fake->created.size() == 1);
    REQUIRE(list->playhead_cue_id == list->cues[1].id);
}

TEST_CASE("group chains via its own next action when it finishes", "[groups]") {
    Fixture f;
    Cue* g = f.build_group(GroupMode::playlist);
    g->next_action = NextAction::trigger_after_end;
    f.engine.trigger(g->id);
    f.fake->created[0]->finish();
    f.step(0ms);
    f.fake->created[1]->finish();
    f.step(0ms);
    // cue "2" fired by the group's trigger_after_end
    auto* list = f.engine.show().active_list();
    REQUIRE(f.engine.live_count(list->cues[1].id) == 1);
}

TEST_CASE("stopping a group stops its running children", "[groups]") {
    Fixture f;
    Cue* g = f.build_group(GroupMode::timeline);
    f.engine.trigger(g->id);
    REQUIRE(f.fake->created.size() == 2);
    f.engine.stop(g->id);
    REQUIRE(f.fake->created[0]->stops == 1);
    REQUIRE(f.fake->created[1]->stops == 1);
}

TEST_CASE("pausing a group cascades to children", "[groups]") {
    Fixture f;
    Cue* g = f.build_group(GroupMode::timeline);
    f.engine.trigger(g->id);
    f.engine.pause(g->id);
    REQUIRE(f.fake->created[0]->pauses == 1);
    f.engine.resume(g->id);
    REQUIRE(f.fake->created[0]->resumes == 1);
}

TEST_CASE("empty group finishes immediately", "[groups]") {
    Fixture f;
    Cue g = Cue::make("9", "group");
    g.group_mode = GroupMode::timeline;
    f.engine.show().active_list()->cues.push_back(g);
    f.engine.trigger(g.id);
    f.step(0ms);
    REQUIRE(f.engine.live_count(g.id) == 0);
}

TEST_CASE("cue_duration: override, cue-type report, group derivation", "[groups]") {
    Fixture f;  // FakeCueType reports duration_of = 1000ms
    Cue* g = f.build_group(GroupMode::timeline, 100ms);
    auto* list = f.engine.show().active_list();

    REQUIRE(f.engine.cue_duration(list->cues[1].id) == Ms{1000});  // plain cue

    Cue& plain = list->cues[1];
    plain.duration_override = Ms{500};
    REQUIRE(f.engine.cue_duration(plain.id) == Ms{500});  // override wins

    // timeline group: max(offset + duration) = 100 + 1000
    REQUIRE(f.engine.cue_duration(g->id) == Ms{1100});

    // playlist group: sum(offset + duration) = (0+1000) + (100+1000)
    g->group_mode = GroupMode::playlist;
    REQUIRE(f.engine.cue_duration(g->id) == Ms{2100});

    // a group's own duration_override is ignored by design
    g->group_mode = GroupMode::timeline;
    g->duration_override = Ms{1};
    REQUIRE(f.engine.cue_duration(g->id) == Ms{1100});

    // unknown cue-type -> unknown duration
    Cue alien = Cue::make("9", "no-such-type");
    list->cues.push_back(alien);
    REQUIRE_FALSE(f.engine.cue_duration(alien.id).has_value());
}

TEST_CASE("cue_natural_duration ignores override; unknown when the type is indefinite", "[groups]") {
    Fixture f;
    f.build_group(GroupMode::timeline);
    auto* list = f.engine.show().active_list();
    Cue& plain = list->cues[1];  // cue "2", fake type, duration_of = 1000ms

    REQUIRE(f.engine.cue_natural_duration(plain.id) == Ms{1000});

    plain.duration_override = Ms{400};
    REQUIRE(f.engine.cue_duration(plain.id) == Ms{400});           // effective = override
    REQUIRE(f.engine.cue_natural_duration(plain.id) == Ms{1000});  // natural ignores it

    // image-like: type reports no intrinsic length, the override supplies it
    f.fake->instance_duration = std::nullopt;
    REQUIRE(f.engine.cue_duration(plain.id) == Ms{400});                 // override still drives effective
    REQUIRE_FALSE(f.engine.cue_natural_duration(plain.id).has_value());  // no natural cap -> free resize
}

TEST_CASE("playlist group with repeat restarts from the first child", "[groups]") {
    Fixture f;
    Cue* g = f.build_group(GroupMode::playlist);
    g->playlist_repeat = true;
    f.engine.trigger(g->id);
    f.fake->created[0]->finish();
    f.step(0ms);
    f.fake->created[1]->finish();
    f.step(0ms);
    // instead of finishing, the group loops back to its first child
    REQUIRE(f.fake->created.size() == 3);
    REQUIRE(f.engine.live_count(g->id) == 1);
    // stop still ends it
    f.engine.stop(g->id);
    REQUIRE(f.fake->created[2]->stops == 1);
}

TEST_CASE("playlist group with repeat has indefinite duration", "[groups]") {
    Fixture f;
    Cue* g = f.build_group(GroupMode::playlist);
    REQUIRE(f.engine.cue_duration(g->id).has_value());
    g->playlist_repeat = true;
    REQUIRE_FALSE(f.engine.cue_duration(g->id).has_value());
}

namespace {
// Builds a playlist group with `n` children and returns a pointer to it.
Cue* build_playlist(Fixture& f, int n, bool shuffle, bool repeat) {
    Cue g = Cue::make("1", "group");
    g.group_mode = GroupMode::playlist;
    g.playlist_shuffle = shuffle;
    g.playlist_repeat = repeat;
    for (int i = 0; i < n; ++i)
        g.children.push_back(Cue::make("1." + std::to_string(i + 1), "fake"));
    auto* list = f.engine.show().active_list();
    list->cues.push_back(std::move(g));
    return &list->cues[0];
}
}  // namespace

TEST_CASE("playlist shuffle plays every child exactly once per pass", "[groups]") {
    Fixture f;
    Cue* g = build_playlist(f, 5, /*shuffle=*/true, /*repeat=*/false);
    std::string gid = g->id;
    std::vector<std::string> started;
    f.bus.subscribe([&](const Event& e) {
        if (e.type == EventType::cue_started && e.cue_id != gid)
            started.push_back(e.cue_id);
    });
    f.engine.trigger(gid);
    for (int i = 0; i < 5; ++i) {
        REQUIRE(f.fake->created.size() == static_cast<std::size_t>(i + 1));
        f.fake->created.back()->finish();
        f.step(0ms);
    }
    REQUIRE(f.engine.live_count(gid) == 0);  // one pass, then done
    std::set<std::string> unique(started.begin(), started.end());
    REQUIRE(started.size() == 5);
    REQUIRE(unique.size() == 5);  // each child exactly once
}

TEST_CASE("playlist shuffle+repeat reshuffles each pass without repeating the boundary cue", "[groups]") {
    Fixture f;
    Cue* g = build_playlist(f, 5, /*shuffle=*/true, /*repeat=*/true);
    std::string gid = g->id;
    std::vector<std::string> started;
    f.bus.subscribe([&](const Event& e) {
        if (e.type == EventType::cue_started && e.cue_id != gid)
            started.push_back(e.cue_id);
    });
    std::vector<std::string> sequential;
    for (const Cue& ch : g->children) sequential.push_back(ch.id);
    f.engine.trigger(gid);
    const int passes = 10;
    for (int i = 0; i < passes * 5; ++i) {
        f.fake->created.back()->finish();
        f.step(0ms);
    }
    REQUIRE(f.engine.live_count(gid) == 1);  // still looping
    REQUIRE(started.size() >= passes * 5);
    bool any_nonsequential = false;
    for (int p = 0; p < passes; ++p) {
        auto begin = started.begin() + p * 5;
        std::set<std::string> unique(begin, begin + 5);
        REQUIRE(unique.size() == 5);  // every pass is a full permutation
        if (p > 0) REQUIRE(*begin != *(begin - 1));  // boundary rule
        if (!std::equal(begin, begin + 5, sequential.begin()))
            any_nonsequential = true;
    }
    // 10 shuffled passes of 5 children all in child order happens with p ~ (1/120)^10
    REQUIRE(any_nonsequential);
    f.engine.stop(gid);
}

TEST_CASE("timeline group emits progress that freezes on pause", "[groups]") {
    Fixture f;
    std::vector<Event> progress;
    f.bus.subscribe([&](const Event& e) {
        if (e.type == EventType::cue_progress) progress.push_back(e);
    });
    Cue* g = f.build_group(GroupMode::timeline, 100ms);  // total = max(0+1000, 100+1000) = 1100
    std::string gid = g->id;
    f.engine.trigger(gid);

    f.step(300ms);
    double p1 = -1;
    for (auto& e : progress) if (e.cue_id == gid) p1 = e.progress;
    REQUIRE(p1 == Catch::Approx(300.0 / 1100.0).margin(0.01));

    f.engine.pause(gid);
    progress.clear();
    f.step(400ms);   // clock advances but the group is paused: elapsed frozen
    double p2 = p1;
    for (auto& e : progress) if (e.cue_id == gid) p2 = e.progress;
    REQUIRE(p2 == Catch::Approx(300.0 / 1100.0).margin(0.01));

    f.engine.resume(gid);
    progress.clear();
    f.step(200ms);   // resumes: elapsed = 300 + 200 = 500
    double p3 = -1;
    for (auto& e : progress) if (e.cue_id == gid) p3 = e.progress;
    REQUIRE(p3 == Catch::Approx(500.0 / 1100.0).margin(0.01));
}

TEST_CASE("timeline group with an indefinite child still ticks the playhead position", "[groups]") {
    Fixture f;
    f.fake->instance_duration = std::nullopt;  // children have no finite duration
    std::vector<Event> progress;
    f.bus.subscribe([&](const Event& e) {
        if (e.type == EventType::cue_progress) progress.push_back(e);
    });
    Cue* g = f.build_group(GroupMode::timeline);
    std::string gid = g->id;
    f.engine.trigger(gid);
    f.step(300ms);
    // Total is indefinite, so the fraction stays 0 -- but the playhead position
    // (elapsed ms) must still be reported so the timeline can draw the red line
    // even when a child is broken, an image or a loop.
    Event last{};
    bool any = false;
    for (auto& e : progress) if (e.cue_id == gid) { any = true; last = e; }
    REQUIRE(any);
    REQUIRE(last.position == 300ms);
    REQUIRE(last.progress == 0.0);
}

TEST_CASE("cue_natural_duration ignores the out-point: it is the cap for extending", "[groups]") {
    // Reports the out-point as its duration, the file's end without one.
    class WindowType : public CueType {
    public:
        std::string id() const override { return "audio"; }
        PropertyDescriptor descriptor() const override { return {}; }
        bool validate(const Cue&) const override { return true; }
        std::optional<Ms> duration_of(const Cue& c) const override {
            return Ms{c.params.value("media_out_ms", 9000)};
        }
        std::unique_ptr<CueInstance> create_instance(const Cue&, CueTypeCallbacks) override {
            return nullptr;
        }
    };
    SimulatedClock clock;
    CueTypeRegistry registry;
    registry.register_type(std::make_shared<WindowType>());
    EventBus bus;
    Engine engine{clock, registry, bus};
    Show s;
    CueList l;
    l.id = "l";
    Cue c = Cue::make("1", "audio");
    c.params = {{"media_out_ms", 4000}};
    l.cues.push_back(c);
    s.lists.push_back(l);
    s.active_list_id = "l";
    engine.load_show(s);
    REQUIRE(engine.cue_duration(c.id) == Ms{4000});
    REQUIRE(engine.cue_natural_duration(c.id) == Ms{9000});
}
