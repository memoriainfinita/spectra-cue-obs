// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/commands.h>
#include <spectra/show.h>

using namespace spectra;

namespace {
Show one_list_show() {
    Show s;
    CueList l;
    l.id = "L";
    s.lists = {l};
    s.active_list_id = "L";
    return s;
}
std::unique_ptr<Command> add_cmd(const std::string& id, const std::string& num) {
    Cue c = Cue::make(num, "audio");
    c.id = id;
    return std::make_unique<AddCueCommand>(CueLocation{"L", "", 0}, c);
}
}  // namespace

TEST_CASE("a fresh stack is clean") {
    UndoStack st;
    REQUIRE_FALSE(st.is_dirty());
}

TEST_CASE("execute dirties, undo back to the start cleans, redo dirties again") {
    UndoStack st;
    Show s = one_list_show();
    st.execute(add_cmd("c1", "1"), s);
    REQUIRE(st.is_dirty());
    st.undo(s);
    REQUIRE_FALSE(st.is_dirty());
    st.redo(s);
    REQUIRE(st.is_dirty());
}

TEST_CASE("mark_saved moves the clean point; undo/redo cross it") {
    UndoStack st;
    Show s = one_list_show();
    st.execute(add_cmd("c1", "1"), s);
    st.execute(add_cmd("c2", "2"), s);
    st.mark_saved();
    REQUIRE_FALSE(st.is_dirty());
    st.undo(s);
    REQUIRE(st.is_dirty());
    st.redo(s);
    REQUIRE_FALSE(st.is_dirty());
}

TEST_CASE("a new edit below the saved point makes it unreachable") {
    UndoStack st;
    Show s = one_list_show();
    st.execute(add_cmd("c1", "1"), s);
    st.execute(add_cmd("c2", "2"), s);
    st.mark_saved();
    st.undo(s);
    st.execute(add_cmd("c3", "3"), s);   // kills the redo branch holding the saved state
    REQUIRE(st.is_dirty());
    st.undo(s);
    REQUIRE(st.is_dirty());              // depth matches the old save, content does not
}

TEST_CASE("external dirty is sticky until mark_saved") {
    UndoStack st;
    Show s = one_list_show();
    st.execute(add_cmd("c1", "1"), s);
    st.mark_saved();
    st.set_external_dirty();
    REQUIRE(st.is_dirty());
    st.undo(s);
    st.redo(s);
    REQUIRE(st.is_dirty());              // history position cannot clear the flag
    st.mark_saved();
    REQUIRE_FALSE(st.is_dirty());
}
