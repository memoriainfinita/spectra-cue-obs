// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/audio_faults.h>

using namespace spectra::host;

TEST_CASE("a sustained underrun is one entry with its length") {
    int voice = 0;
    FaultCollector f;
    for (std::uint64_t b = 100; b < 147; ++b) f.note_underrun(&voice, b);
    auto runs = f.drain();
    REQUIRE(runs.size() == 1);
    REQUIRE(runs[0].first_block == 100);
    REQUIRE(runs[0].blocks == 47);
}

TEST_CASE("a gap starts a new run") {
    int voice = 0;
    FaultCollector f;
    f.note_underrun(&voice, 10);
    f.note_underrun(&voice, 11);
    f.note_underrun(&voice, 40);
    auto runs = f.drain();
    REQUIRE(runs.size() == 2);
    REQUIRE(runs[0].blocks == 2);
    REQUIRE(runs[1].first_block == 40);
}

TEST_CASE("two voices are counted apart") {
    int a = 0, b = 0;
    FaultCollector f;
    f.note_underrun(&a, 10);
    f.note_underrun(&b, 10);
    f.note_underrun(&a, 11);
    auto runs = f.drain();
    REQUIRE(runs.size() == 2);
}

TEST_CASE("draining twice does not report the same run again") {
    int voice = 0;
    FaultCollector f;
    f.note_underrun(&voice, 10);
    REQUIRE(f.drain().size() == 1);
    REQUIRE(f.drain().empty());
}

TEST_CASE("a run still open is reported once it closes") {
    // A run in progress must not be reported half-measured every tick.
    int voice = 0;
    FaultCollector f;
    f.note_underrun(&voice, 10);
    f.drain();
    f.note_underrun(&voice, 11);
    REQUIRE(f.drain().empty());          // same run, already reported open
    f.close_open_runs(12);
    auto runs = f.drain();
    REQUIRE(runs.size() == 1);
    REQUIRE(runs[0].blocks == 2);
}

TEST_CASE("one voice does not consume another voice's reports") {
    // Each cue drains its own, or the first one to tick would swallow the rest.
    int a = 0, b = 0;
    FaultCollector f;
    f.note_underrun(&a, 10);
    f.note_underrun(&b, 10);
    auto mine = f.drain_for(&a);
    REQUIRE(mine.size() == 1);
    REQUIRE(mine[0].voice == &a);
    auto theirs = f.drain_for(&b);
    REQUIRE(theirs.size() == 1);
    REQUIRE(theirs[0].voice == &b);
}
