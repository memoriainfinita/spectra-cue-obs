// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/show.h>
#include <spectra/show_io.h>
#include <spectra/commands.h>

using namespace spectra;

static FeedbackBinding sample() {
    FeedbackBinding b;
    b.id = "f1";
    b.state = FeedbackState{"cue", {{"cue_id", "c9"}}};
    b.output = FeedbackOutput{"m1", "note_on", 1, 40, 127, 0};
    return b;
}

TEST_CASE("find_feedback returns the binding or null", "[feedback]") {
    Show s;
    s.feedback.push_back(sample());
    REQUIRE(s.find_feedback("f1") != nullptr);
    REQUIRE(s.find_feedback("f1")->output.number == 40);
    REQUIRE(s.find_feedback("nope") == nullptr);
}

TEST_CASE("feedback round-trips through show_io", "[feedback]") {
    Show s;
    s.feedback.push_back(sample());
    ShowParseResult r = show_from_json(show_to_json(s));
    REQUIRE(r.ok);
    REQUIRE(r.show.feedback.size() == 1);
    const FeedbackBinding& b = r.show.feedback[0];
    REQUIRE(b.state.kind == "cue");
    REQUIRE(b.state.params.value("cue_id", std::string()) == "c9");
    REQUIRE(b.output.type == "note_on");
    REQUIRE(b.output.channel == 1);
    REQUIRE(b.output.on_value == 127);
    REQUIRE(b.output.off_value == 0);
}

TEST_CASE("Add/Edit/Remove FeedbackCommand with undo", "[feedback][cmd]") {
    Show s;
    UndoStack stack;
    stack.execute(std::make_unique<AddFeedbackCommand>(sample()), s);
    REQUIRE(s.feedback.size() == 1);

    FeedbackBinding before = *s.find_feedback("f1");
    FeedbackBinding after = before; after.output.number = 41;
    stack.execute(std::make_unique<EditFeedbackCommand>(before, after), s);
    REQUIRE(s.find_feedback("f1")->output.number == 41);
    stack.undo(s);
    REQUIRE(s.find_feedback("f1")->output.number == 40);

    stack.execute(std::make_unique<RemoveFeedbackCommand>("f1"), s);
    REQUIRE(s.find_feedback("f1") == nullptr);
    stack.undo(s);
    REQUIRE(s.find_feedback("f1") != nullptr);
}
