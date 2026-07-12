// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/show_io.h>

#include <filesystem>
#include <fstream>

using namespace spectra;
namespace fs = std::filesystem;

namespace {
struct TempDir {
    fs::path dir;
    TempDir() {
        dir = fs::temp_directory_path() / ("spectra-test-" + new_id());
        fs::create_directories(dir);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
};

Show one_cue_show(const std::string& name = "s") {
    Show s;
    s.name = name;
    CueList l;
    l.id = "l1";
    l.cues.push_back(Cue::make("1", "audio"));
    s.lists.push_back(l);
    s.active_list_id = "l1";
    return s;
}
}  // namespace

TEST_CASE("save and load round-trip", "[show_files]") {
    TempDir t;
    fs::path p = t.dir / "demo.spectra";
    REQUIRE(save_show(one_cue_show("demo"), p));
    auto r = load_show(p);
    REQUIRE(r.ok);
    REQUIRE(r.show.name == "demo");
    REQUIRE(r.show.lists[0].cues.size() == 1);
}

TEST_CASE("saving rotates the previous file to .bak", "[show_files]") {
    TempDir t;
    fs::path p = t.dir / "demo.spectra";
    save_show(one_cue_show("first"), p);
    save_show(one_cue_show("second"), p);
    auto bak = load_show(fs::path(p.string() + ".bak"));
    REQUIRE(bak.ok);
    REQUIRE(bak.show.name == "first");
    REQUIRE(load_show(p).show.name == "second");
}

TEST_CASE("a leftover tmp file does not break the next save", "[show_files]") {
    TempDir t;
    fs::path p = t.dir / "demo.spectra";
    std::ofstream(p.string() + ".tmp") << "{ crashed mid-write";
    REQUIRE(save_show(one_cue_show(), p));
    REQUIRE(load_show(p).ok);
}

TEST_CASE("corrupt or missing files load with an error, never throw", "[show_files]") {
    TempDir t;
    fs::path bad = t.dir / "bad.spectra";
    std::ofstream(bad) << "this is not json";
    LoadResult r;
    REQUIRE_NOTHROW(r = load_show(bad));
    REQUIRE_FALSE(r.ok);
    REQUIRE_NOTHROW(r = load_show(t.dir / "missing.spectra"));
    REQUIRE_FALSE(r.ok);
    REQUIRE_FALSE(r.error.empty());
}

TEST_CASE("autosave and recovery detection", "[show_files]") {
    TempDir t;
    fs::path p = t.dir / "demo.spectra";
    save_show(one_cue_show(), p);
    REQUIRE_FALSE(has_newer_autosave(p));

    REQUIRE(autosave_show(one_cue_show("newer"), p));
    fs::last_write_time(autosave_path(p),
                        fs::last_write_time(p) + std::chrono::seconds(2));
    REQUIRE(has_newer_autosave(p));
    REQUIRE(load_show(autosave_path(p)).show.name == "newer");

    // a successful save clears the autosave
    save_show(one_cue_show(), p);
    REQUIRE_FALSE(fs::exists(autosave_path(p)));
    REQUIRE_FALSE(has_newer_autosave(p));
}

TEST_CASE("media inside the show folder is stored relative and resolved on load", "[show_files]") {
    TempDir t;
    fs::path p = t.dir / "demo.spectra";
    fs::create_directories(t.dir / "media");
    std::ofstream(t.dir / "media" / "intro.wav") << "x";

    Show s = one_cue_show();
    s.lists[0].cues[0].target = (t.dir / "media" / "intro.wav").string();
    save_show(s, p);

    // Inspect the stored json directly: the target must be relative.
    auto stored = nlohmann::json::parse(std::ifstream(p));
    REQUIRE(stored["lists"][0]["cues"][0]["target"].get<std::string>() == "media/intro.wav");

    auto r = load_show(p);
    REQUIRE(r.ok);
    REQUIRE(fs::path(r.show.lists[0].cues[0].target).is_absolute());
    REQUIRE(fs::exists(r.show.lists[0].cues[0].target));
}

TEST_CASE("targets that are cue ids are never touched by path logic", "[show_files]") {
    TempDir t;
    fs::path p = t.dir / "demo.spectra";
    Show s = one_cue_show();
    Cue ctlCue = Cue::make("2", "control");
    ctlCue.target = s.lists[0].cues[0].id;
    s.lists[0].cues.push_back(ctlCue);
    save_show(s, p);
    auto r = load_show(p);
    REQUIRE(r.show.lists[0].cues[1].target == s.lists[0].cues[0].id);
}
