// SPDX-License-Identifier: GPL-3.0
#include <algorithm>

#include <catch2/catch_amalgamated.hpp>
#include <spectra/commands.h>
#include <spectra/cue_number.h>
#include <spectra/show.h>

using namespace spectra;

namespace {
Show show_with_owned() {
    Show s;
    CueList l; l.id = "L";
    Cue a = Cue::make("1", "audio"); a.id = "c1";
    l.cues = {a}; s.lists = {l}; s.active_list_id = "L";
    ButtonSlot own; own.page = 0; own.row = 0; own.col = 0;
    own.cue = Cue::make("2", "audio"); own.cue->id = "own1";
    s.button_layout = {own};
    return s;
}
}  // namespace

TEST_CASE("for_each_cue visits list and owned cues", "[action-buttons]") {
    Show s = show_with_owned();
    std::vector<std::string> ids;
    s.for_each_cue([&](const Cue& c) { ids.push_back(c.id); });
    REQUIRE(std::find(ids.begin(), ids.end(), "c1") != ids.end());
    REQUIRE(std::find(ids.begin(), ids.end(), "own1") != ids.end());
}

TEST_CASE("find_cue resolves an owned button cue", "[action-buttons]") {
    Show s = show_with_owned();
    REQUIRE(s.find_cue("own1") != nullptr);
    REQUIRE(s.find_cue("own1")->number.str() == "2");
}

TEST_CASE("duplicate_numbers spans owned button cues", "[action-buttons]") {
    Show s = show_with_owned();
    s.button_layout[0].cue->number = *CueNumber::parse("1");  // collide with c1
    auto dups = s.duplicate_numbers();
    REQUIRE(std::find(dups.begin(), dups.end(), "c1") != dups.end());
    REQUIRE(std::find(dups.begin(), dups.end(), "own1") != dups.end());
}

TEST_CASE("SetButtonGridCommand sets and reverts grid dims", "[action-buttons]") {
    Show s; s.button_rows = 4; s.button_cols = 6; s.button_pages = 1;
    UndoStack st;
    st.execute(std::make_unique<SetButtonGridCommand>(3, 10, 4), s);
    REQUIRE(s.button_rows == 3);
    REQUIRE(s.button_cols == 10);
    REQUIRE(s.button_pages == 4);
    st.undo(s);
    REQUIRE(s.button_rows == 4);
    REQUIRE(s.button_cols == 6);
    REQUIRE(s.button_pages == 1);
}
