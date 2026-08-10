// SPDX-License-Identifier: GPL-3.0
#include <algorithm>

#include <catch2/catch_amalgamated.hpp>
#include <spectra/commands.h>
#include <spectra/engine.h>
#include "fake_cue_type.h"
#include "simulated_clock.h"

using namespace spectra;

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
    std::string list_id() { return engine.show().active_list_id; }
};
}  // namespace

TEST_CASE("add, undo, redo", "[undo]") {
    Fixture f;
    Cue c = Cue::make("1", "fake");
    std::string id = c.id;
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, c));
    REQUIRE(f.engine.show().find_cue(id) != nullptr);

    REQUIRE(f.engine.undo());
    REQUIRE(f.engine.show().find_cue(id) == nullptr);

    REQUIRE(f.engine.redo());
    REQUIRE(f.engine.show().find_cue(id) != nullptr);
}

TEST_CASE("edit command restores the exact previous cue", "[undo]") {
    Fixture f;
    Cue c = Cue::make("1", "fake");
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, c));
    Cue after = c;
    after.name = "renamed";
    after.pre_wait = spectra::Ms{250};
    f.engine.execute_command(std::make_unique<EditCueCommand>(c, after));
    REQUIRE(f.engine.show().find_cue(c.id)->name == "renamed");
    f.engine.undo();
    REQUIRE(f.engine.show().find_cue(c.id)->name.empty());
    REQUIRE(f.engine.show().find_cue(c.id)->pre_wait == spectra::Ms{0});
}

TEST_CASE("remove stops live instances and undo restores position", "[undo]") {
    Fixture f;
    Cue a = Cue::make("1", "fake");
    Cue b = Cue::make("2", "fake");
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, a));
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 1}, b));
    f.engine.trigger(a.id);

    f.engine.execute_command(std::make_unique<RemoveCueCommand>(f.engine.show(), a.id));
    REQUIRE(f.fake->created[0]->stops == 1);
    REQUIRE(f.engine.show().find_cue(a.id) == nullptr);

    f.engine.undo();
    REQUIRE(f.engine.show().active_list()->cues[0].id == a.id);  // back at index 0
}

TEST_CASE("undoing an add stops live instances of the added cue", "[undo]") {
    Fixture f;
    Cue a = Cue::make("1", "fake");
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, a));
    f.engine.trigger(a.id);
    f.engine.undo();
    REQUIRE(f.fake->created[0]->stops == 1);
}

TEST_CASE("move command relocates and undo puts it back", "[undo]") {
    Fixture f;
    Cue a = Cue::make("1", "fake");
    Cue b = Cue::make("2", "fake");
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, a));
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 1}, b));
    f.engine.execute_command(
        std::make_unique<MoveCueCommand>(b.id, CueLocation{f.list_id(), "", 0}));
    REQUIRE(f.engine.show().active_list()->cues[0].id == b.id);
    f.engine.undo();
    REQUIRE(f.engine.show().active_list()->cues[0].id == a.id);
}

TEST_CASE("move down: to.index counts positions after removal", "[undo]") {
    Fixture f;
    Cue a = Cue::make("1", "fake");
    Cue b = Cue::make("2", "fake");
    Cue c = Cue::make("3", "fake");
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, a));
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 1}, b));
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 2}, c));

    // [a,b,c]: move a to index 2 (post-removal) -> [b,c,a]
    f.engine.execute_command(
        std::make_unique<MoveCueCommand>(a.id, CueLocation{f.list_id(), "", 2}));
    auto& cues = f.engine.show().active_list()->cues;
    REQUIRE(cues[0].id == b.id);
    REQUIRE(cues[1].id == c.id);
    REQUIRE(cues[2].id == a.id);

    f.engine.undo();
    REQUIRE(f.engine.show().active_list()->cues[0].id == a.id);
    REQUIRE(f.engine.show().active_list()->cues[2].id == c.id);
}

TEST_CASE("duplicate_numbers reports colliding cue numbers", "[undo]") {
    Fixture f;
    Cue a = Cue::make("1", "fake");
    Cue b = Cue::make("1", "fake");   // same number, different id
    Cue c = Cue::make("2", "fake");
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, a));
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 1}, b));
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 2}, c));

    auto dups = f.engine.show().duplicate_numbers();
    REQUIRE(dups.size() == 2);
    REQUIRE(std::count(dups.begin(), dups.end(), a.id) == 1);
    REQUIRE(std::count(dups.begin(), dups.end(), b.id) == 1);
}

TEST_CASE("renumber assigns the sequence and undo restores old numbers", "[undo]") {
    Fixture f;
    Cue a = Cue::make("3.5", "fake");
    Cue b = Cue::make("7", "fake");
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, a));
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 1}, b));
    f.engine.execute_command(std::make_unique<RenumberCommand>(f.list_id(), 10, 10));
    REQUIRE(f.engine.show().find_cue(a.id)->number.str() == "10");
    REQUIRE(f.engine.show().find_cue(b.id)->number.str() == "20");
    f.engine.undo();
    REQUIRE(f.engine.show().find_cue(a.id)->number.str() == "3.5");
    REQUIRE(f.engine.show().find_cue(b.id)->number.str() == "7");
}

TEST_CASE("renumber is hierarchical: children inherit the group prefix", "[undo]") {
    Fixture f;
    Cue a = Cue::make("9", "fake");
    Cue g = Cue::make("5", "group");
    g.group_mode = GroupMode::playlist;
    g.children.push_back(Cue::make("5.9", "fake"));
    Cue sub = Cue::make("5.8", "group");
    sub.group_mode = GroupMode::timeline;
    sub.children.push_back(Cue::make("5.81", "fake"));
    g.children.push_back(sub);
    Cue b = Cue::make("77", "fake");
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, a));
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 1}, g));
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 2}, b));

    f.engine.execute_command(std::make_unique<RenumberCommand>(f.list_id(), 1, 1));
    const Show& s = f.engine.show();
    REQUIRE(s.find_cue(a.id)->number.str() == "1");
    REQUIRE(s.find_cue(g.id)->number.str() == "2");
    REQUIRE(s.find_cue(g.children[0].id)->number.str() == "2.1");
    REQUIRE(s.find_cue(sub.id)->number.str() == "2.2");
    REQUIRE(s.find_cue(sub.children[0].id)->number.str() == "2.21");
    REQUIRE(s.find_cue(b.id)->number.str() == "3");

    f.engine.undo();
    REQUIRE(f.engine.show().find_cue(g.children[0].id)->number.str() == "5.9");
    REQUIRE(f.engine.show().find_cue(sub.children[0].id)->number.str() == "5.81");
}

TEST_CASE("a new command clears the redo branch", "[undo]") {
    Fixture f;
    Cue a = Cue::make("1", "fake");
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, a));
    f.engine.undo();
    Cue b = Cue::make("2", "fake");
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, b));
    REQUIRE_FALSE(f.engine.redo());
}

TEST_CASE("transport does not enter the history", "[undo]") {
    Fixture f;
    Cue a = Cue::make("1", "fake");
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, a));
    REQUIRE(f.engine.undo_stack().can_undo());
    f.engine.undo();
    REQUIRE_FALSE(f.engine.undo_stack().can_undo());
    f.engine.trigger(a.id);
    f.engine.panic();
    REQUIRE_FALSE(f.engine.undo_stack().can_undo());  // GO/panic are not commands
}

TEST_CASE("colouring a group reaches every descendant and undoes in one step", "[undo]") {
    Fixture f;
    Cue g = Cue::make("1", "group");
    g.group_mode = GroupMode::playlist;
    g.color = 0x111111;
    Cue child = Cue::make("1.1", "fake");
    child.color = 0x222222;
    Cue sub = Cue::make("1.2", "group");
    sub.group_mode = GroupMode::timeline;
    Cue grandchild = Cue::make("1.21", "fake");
    grandchild.color = 0x333333;
    sub.children.push_back(grandchild);
    g.children.push_back(child);
    g.children.push_back(sub);
    Cue other = Cue::make("2", "fake");
    other.color = 0x444444;
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, g));
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 1}, other));

    f.engine.execute_command(std::make_unique<ColorCuesCommand>(g.id, 0xd1495bu));
    const Show& s = f.engine.show();
    REQUIRE(s.find_cue(g.id)->color == 0xd1495bu);
    REQUIRE(s.find_cue(child.id)->color == 0xd1495bu);
    REQUIRE(s.find_cue(sub.id)->color == 0xd1495bu);
    REQUIRE(s.find_cue(grandchild.id)->color == 0xd1495bu);
    REQUIRE(s.find_cue(other.id)->color == 0x444444u);   // outside the subtree

    f.engine.undo();
    REQUIRE(f.engine.show().find_cue(g.id)->color == 0x111111u);
    REQUIRE(f.engine.show().find_cue(child.id)->color == 0x222222u);
    REQUIRE(f.engine.show().find_cue(sub.id)->color == 0u);
    REQUIRE(f.engine.show().find_cue(grandchild.id)->color == 0x333333u);
}

TEST_CASE("colouring a leaf cue touches only that cue", "[undo]") {
    Fixture f;
    Cue a = Cue::make("1", "fake");
    Cue b = Cue::make("2", "fake");
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 0}, a));
    f.engine.execute_command(
        std::make_unique<AddCueCommand>(CueLocation{f.list_id(), "", 1}, b));

    f.engine.execute_command(std::make_unique<ColorCuesCommand>(a.id, 0x4aa96cu));
    REQUIRE(f.engine.show().find_cue(a.id)->color == 0x4aa96cu);
    REQUIRE(f.engine.show().find_cue(b.id)->color == 0u);
    f.engine.undo();
    REQUIRE(f.engine.show().find_cue(a.id)->color == 0u);
}

TEST_CASE("colouring an unknown cue is a no-op, not a crash", "[undo]") {
    Fixture f;
    f.engine.execute_command(std::make_unique<ColorCuesCommand>("nope", 0xd1495bu));
    REQUIRE(f.engine.undo());
}
