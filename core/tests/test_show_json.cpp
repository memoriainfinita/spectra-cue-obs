// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/show_io.h>

using namespace spectra;
using namespace std::chrono_literals;

namespace {
Show sample_show() {
    Show s;
    s.name = "demo";
    CueList list;
    list.id = "list-1";
    list.name = "Main";
    Cue a = Cue::make("1", "audio");
    a.name = "intro";
    a.notes = "fade the lights";
    a.color = 0x336699;
    a.target = "C:/media/intro.wav";
    a.pre_wait = 250ms;
    a.duration_override = 5000ms;
    a.post_wait = 100ms;
    a.next_action = NextAction::trigger_after_end;
    a.retrigger = RetriggerPolicy::new_instance;
    a.armed = false;
    a.fade_in = FadeSpec{200ms, Curve{}};
    Curve custom;
    custom.shape = Curve::Shape::custom;
    custom.points = {{0.0, 0.0}, {1.0, 1.0}};
    a.fade_out = FadeSpec{300ms, custom};
    a.params = {{"volume", 0.8}};
    Cue g = Cue::make("2", "group");
    g.group_mode = GroupMode::timeline;
    g.playlist_repeat = true;
    g.playlist_shuffle = true;
    g.children.push_back(Cue::make("2.1", "video"));
    list.cues.push_back(a);
    list.cues.push_back(g);
    list.playhead_cue_id = a.id;  // must NOT survive serialization
    s.lists.push_back(list);
    s.active_list_id = "list-1";
    return s;
}
}  // namespace

TEST_CASE("legacy select_after next actions load as do_nothing", "[show_json]") {
    Show s = sample_show();
    nlohmann::json j = show_to_json(s);
    j["lists"][0]["cues"][0]["next_action"] = "select_after_end";
    auto r1 = show_from_json(j);
    REQUIRE(r1.ok);
    REQUIRE(r1.show.lists[0].cues[0].next_action == NextAction::do_nothing);
    j["lists"][0]["cues"][0]["next_action"] = "select_after_postwait";
    auto r2 = show_from_json(j);
    REQUIRE(r2.ok);
    REQUIRE(r2.show.lists[0].cues[0].next_action == NextAction::do_nothing);
}

TEST_CASE("show json round-trip preserves everything but execution state", "[show_json]") {
    Show s = sample_show();
    auto result = show_from_json(show_to_json(s));
    REQUIRE(result.ok);
    const Show& r = result.show;
    REQUIRE(r.name == "demo");
    REQUIRE(r.active_list_id == "list-1");
    REQUIRE(r.lists.size() == 1);
    REQUIRE(r.lists[0].playhead_cue_id.empty());  // opens cold (spec)

    const Cue& a = r.lists[0].cues[0];
    REQUIRE(a.id == s.lists[0].cues[0].id);
    REQUIRE(a.number.str() == "1");
    REQUIRE(a.name == "intro");
    REQUIRE(a.notes == "fade the lights");
    REQUIRE(a.color == 0x336699);
    REQUIRE(a.type == "audio");
    REQUIRE(a.target == "C:/media/intro.wav");
    REQUIRE(a.pre_wait == 250ms);
    // A media cue's out-point migrates out of duration_override into
    // media_out_ms on load (spec 2026-07-21): the override would otherwise
    // schedule a hard stop that cuts a looping cue.
    REQUIRE_FALSE(a.duration_override.has_value());
    REQUIRE(a.params.value("media_out_ms", 0) == 5000);
    REQUIRE(a.post_wait == 100ms);
    REQUIRE(a.next_action == NextAction::trigger_after_end);
    REQUIRE(a.retrigger == RetriggerPolicy::new_instance);
    REQUIRE_FALSE(a.armed);
    REQUIRE(a.fade_in->duration == 200ms);
    REQUIRE(a.fade_out->curve.shape == Curve::Shape::custom);
    REQUIRE(a.params["volume"].get<double>() == Catch::Approx(0.8));

    const Cue& g = r.lists[0].cues[1];
    REQUIRE(g.group_mode == GroupMode::timeline);
    REQUIRE(g.playlist_repeat);
    REQUIRE(g.playlist_shuffle);
    REQUIRE(g.children.size() == 1);

    const Cue& plain = r.lists[0].cues[0];
    REQUIRE_FALSE(plain.playlist_repeat);   // default stays false
    REQUIRE_FALSE(plain.playlist_shuffle);
}

TEST_CASE("legacy media out migrates from duration_ms to media_out_ms", "[show_json]") {
    Show s;
    CueList list;
    list.id = "l";
    Cue a = Cue::make("1", "audio");
    a.target = "a.wav";
    a.duration_override = 5000ms;
    a.params = {{"media_in_ms", 2000}};
    list.cues.push_back(a);
    s.lists.push_back(list);
    s.active_list_id = "l";

    auto result = show_from_json(show_to_json(s));
    REQUIRE(result.ok);
    const Cue& c = result.show.lists[0].cues[0];
    REQUIRE(c.params.value("media_out_ms", 0) == 7000);   // 5000 length + 2000 in
    REQUIRE_FALSE(c.duration_override.has_value());
}

TEST_CASE("media out migration is idempotent and spares non-media cues", "[show_json]") {
    Show s;
    CueList list;
    list.id = "l";
    Cue a = Cue::make("1", "audio");
    a.target = "a.wav";
    a.duration_override = 5000ms;
    a.params = {{"media_out_ms", 9000}};   // already migrated
    Cue img = Cue::make("2", "image");
    img.target = "i.png";
    img.duration_override = 3000ms;
    list.cues.push_back(a);
    list.cues.push_back(img);
    s.lists.push_back(list);
    s.active_list_id = "l";

    auto result = show_from_json(show_to_json(s));
    REQUIRE(result.ok);
    const Cue& c = result.show.lists[0].cues[0];
    REQUIRE(c.params.value("media_out_ms", 0) == 9000);   // untouched
    REQUIRE_FALSE(c.duration_override.has_value());        // still dropped
    REQUIRE(result.show.lists[0].cues[1].duration_override == 3000ms);  // image keeps it
}

TEST_CASE("unknown cue-type and unknown fields survive intact", "[show_json]") {
    Show s;
    CueList list;
    list.id = "l";
    Cue alien = Cue::make("1", "dmx-lights");  // no such type registered
    alien.params = {{"universe", 3}, {"channels", {1, 2, 3}}};
    list.cues.push_back(alien);
    s.lists.push_back(list);
    s.active_list_id = "l";

    auto j = show_to_json(s);
    j["lists"][0]["cues"][0]["future_field"] = "ignored";
    j["another_future_field"] = 42;

    auto result = show_from_json(j);
    REQUIRE(result.ok);
    REQUIRE(result.show.lists[0].cues[0].type == "dmx-lights");
    REQUIRE(result.show.lists[0].cues[0].params["universe"].get<int>() == 3);
}

TEST_CASE("newer format_version fails with a readable error", "[show_json]") {
    auto j = show_to_json(Show{});
    j["format_version"] = 999;
    auto result = show_from_json(j);
    REQUIRE_FALSE(result.ok);
    REQUIRE(result.error.find("999") != std::string::npos);
}

TEST_CASE("missing format_version is treated as version 1", "[show_json]") {
    auto j = show_to_json(Show{});
    j.erase("format_version");
    REQUIRE(show_from_json(j).ok);
}

TEST_CASE("malformed cue json fails cleanly, never throws", "[show_json]") {
    nlohmann::json j = {{"format_version", 1}, {"lists", "not-an-array"}};
    ShowParseResult result;
    REQUIRE_NOTHROW(result = show_from_json(j));
    REQUIRE_FALSE(result.ok);
    REQUIRE_FALSE(result.error.empty());
}

TEST_CASE("button slots round-trip inside a set at show level", "[action-buttons]") {
    Show s;
    CueList l; l.id = "L"; l.name = "Main";
    Cue a = Cue::make("1", "audio"); a.id = "c1";
    l.cues = {a};
    s.lists = {l}; s.active_list_id = "L";
    ButtonSet bs; bs.id = "S1"; bs.name = "Set 1";
    bs.rows = 5; bs.cols = 8; bs.pages = 2;
    ButtonSlot ref; ref.page = 0; ref.row = 1; ref.col = 2; ref.key = "q"; ref.cue_ref = "c1";
    ButtonSlot own; own.page = 1; own.row = 0; own.col = 0;
    own.cue = Cue::make("9", "audio"); own.cue->id = "own1";
    bs.layout = {ref, own};
    s.button_sets = {bs}; s.active_set_id = "S1";

    ShowParseResult r = show_from_json(show_to_json(s));
    REQUIRE(r.ok);
    REQUIRE(r.show.button_sets.size() == 1);
    const ButtonSet& out = r.show.button_sets[0];
    REQUIRE(out.rows == 5);
    REQUIRE(out.cols == 8);
    REQUIRE(out.pages == 2);
    REQUIRE(out.layout.size() == 2);
    REQUIRE(out.layout[0].cue_ref == "c1");
    REQUIRE(out.layout[0].key == "q");
    REQUIRE(out.layout[0].row == 1);
    REQUIRE(out.layout[1].cue.has_value());
    REQUIRE(out.layout[1].cue->id == "own1");
    REQUIRE(out.layout[1].cue_ref.empty());
}

TEST_CASE("legacy flat button layout migrates to a single Set 1", "[show_json][sets]") {
    nlohmann::json j = {
        {"name", "Legacy"},
        {"button_rows", 3}, {"button_cols", 5}, {"button_pages", 2},
        {"button_layout", nlohmann::json::array({
            {{"page", 0}, {"row", 1}, {"col", 2}, {"key", "a"}, {"cue_ref", "c1"}}
        })},
    };
    auto res = show_from_json(j);
    REQUIRE(res.ok);
    const Show& s = res.show;
    REQUIRE(s.button_sets.size() == 1);
    REQUIRE(s.button_sets[0].name == "Set 1");
    REQUIRE(s.button_sets[0].rows == 3);
    REQUIRE(s.button_sets[0].cols == 5);
    REQUIRE(s.button_sets[0].pages == 2);
    REQUIRE(s.button_sets[0].layout.size() == 1);
    REQUIRE(s.button_sets[0].layout[0].cue_ref == "c1");
    REQUIRE(s.active_set_id == s.button_sets[0].id);
}

TEST_CASE("button_sets round-trip through json", "[show_json][sets]") {
    Show s;
    ButtonSet a; a.id = "SA"; a.name = "Set 1"; a.rows = 2; a.cols = 2; a.pages = 1;
    ButtonSet b; b.id = "SB"; b.name = "Set 2";
    s.button_sets = {a, b}; s.active_set_id = "SB";
    auto res = show_from_json(show_to_json(s));
    REQUIRE(res.ok);
    REQUIRE(res.show.button_sets.size() == 2);
    REQUIRE(res.show.button_sets[1].id == "SB");
    REQUIRE(res.show.active_set_id == "SB");
}

TEST_CASE("choke_group round-trips and defaults to 0", "[show_json]") {
    Cue c = Cue::make("1", "fake");
    c.choke_group = 3;
    Cue back = cue_from_json(cue_to_json(c));
    REQUIRE(back.choke_group == 3);

    // absent in JSON => 0
    nlohmann::json j = cue_to_json(Cue::make("2", "fake"));
    REQUIRE(j.contains("choke_group") == false);       // not emitted when 0
    REQUIRE(cue_from_json(j).choke_group == 0);
}

TEST_CASE("legacy media out migration counts the speed, in groups and buttons too", "[show_json]") {
    Cue a = Cue::make("1", "audio");
    a.duration_override = 5000ms;
    a.params = {{"media_in_ms", 2000}, {"rate", 2.0}};
    Cue g = Cue::make("2", "group");
    g.group_mode = GroupMode::timeline;
    g.children.push_back(a);
    Show s;
    CueList list;
    list.id = "l";
    list.cues.push_back(g);
    s.lists.push_back(list);
    s.active_list_id = "l";
    ButtonSet set;
    set.id = "s";
    ButtonSlot slot;
    slot.cue = g;   // a group on a button: its children migrate too
    set.layout.push_back(slot);
    s.button_sets.push_back(set);

    auto result = show_from_json(show_to_json(s));
    REQUIRE(result.ok);
    for (const Cue* c : {&result.show.lists[0].cues[0].children[0],
                         &result.show.button_sets[0].layout[0].cue->children[0]}) {
        REQUIRE(c->params.value("media_out_ms", 0) == 12000);   // 2000 in + 5000 at x2
        REQUIRE_FALSE(c->duration_override.has_value());
    }
}
