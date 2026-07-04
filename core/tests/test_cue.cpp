// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/cue.h>

using namespace spectra;
using namespace std::chrono_literals;

TEST_CASE("make creates a cue with unique id and sane defaults", "[cue]") {
    Cue a = Cue::make("1", "fake");
    Cue b = Cue::make("2", "fake");
    REQUIRE_FALSE(a.id.empty());
    REQUIRE(a.id != b.id);
    REQUIRE(a.id.rfind("cue-", 0) == 0);
    REQUIRE(a.id.size() > 20);  // session seed embedded: no cross-session collisions
    REQUIRE(a.number.str() == "1");
    REQUIRE(a.type == "fake");
    REQUIRE(a.pre_wait == 0ms);
    REQUIRE(a.post_wait == 0ms);
    REQUIRE_FALSE(a.duration_override.has_value());
    REQUIRE(a.next_action == NextAction::do_nothing);
    REQUIRE(a.retrigger == RetriggerPolicy::restart);
    REQUIRE(a.armed);
    REQUIRE(a.group_mode == GroupMode::none);
    REQUIRE(a.children.empty());
    REQUIRE(a.target.empty());
    REQUIRE_FALSE(a.fade_in.has_value());
    REQUIRE_FALSE(a.fade_out.has_value());
}

TEST_CASE("groups hold children recursively", "[cue]") {
    Cue g = Cue::make("1", "group");
    g.group_mode = GroupMode::timeline;
    Cue child = Cue::make("1.1", "fake");
    Cue inner = Cue::make("1.2", "group");
    inner.group_mode = GroupMode::playlist;
    inner.children.push_back(Cue::make("1.2.1", "fake"));
    g.children.push_back(child);
    g.children.push_back(inner);
    REQUIRE(g.children.size() == 2);
    REQUIRE(g.children[1].children.size() == 1);
}

TEST_CASE("params carry an opaque cue-type section", "[cue]") {
    Cue c = Cue::make("1", "fake");
    c.params["volume"] = 0.8;
    c.params["matrix"] = nlohmann::json::array();
    REQUIRE(c.params["volume"].get<double>() == Catch::Approx(0.8));
}
