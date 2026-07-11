// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra/cue_number.h>

using spectra::CueNumber;

TEST_CASE("parses and normalizes decimal numbers", "[cue_number]") {
    REQUIRE(CueNumber::parse("1").has_value());
    REQUIRE(CueNumber::parse("1.5")->str() == "1.5");
    REQUIRE(CueNumber::parse("2.10")->str() == "2.1");   // trailing zeros dropped
    REQUIRE(CueNumber::parse("007")->str() == "7");
    REQUIRE_FALSE(CueNumber::parse("").has_value());
    REQUIRE_FALSE(CueNumber::parse("1.").has_value());
    REQUIRE_FALSE(CueNumber::parse("a").has_value());
    REQUIRE_FALSE(CueNumber::parse("-1").has_value());
    REQUIRE_FALSE(CueNumber::parse("1.2.3").has_value());
}

TEST_CASE("orders as decimal fractions, not as strings", "[cue_number]") {
    auto n = [](const char* s) { return *CueNumber::parse(s); };
    REQUIRE(n("1.5") < n("1.75"));
    REQUIRE(n("1.75") < n("2"));
    REQUIRE(n("2.9") < n("2.95"));
    REQUIRE(n("2.1") == n("2.10"));
    REQUIRE(n("10") > n("9"));      // numeric, not lexicographic
}

TEST_CASE("between finds an intermediate number", "[cue_number]") {
    auto n = [](const char* s) { return *CueNumber::parse(s); };
    auto mid = CueNumber::between(n("1"), n("2"));
    REQUIRE(mid.has_value());
    REQUIRE(n("1") < *mid);
    REQUIRE(*mid < n("2"));

    auto tight = CueNumber::between(n("1.1"), n("1.2"));
    REQUIRE(tight.has_value());
    REQUIRE(n("1.1") < *tight);
    REQUIRE(*tight < n("1.2"));

    REQUIRE_FALSE(CueNumber::between(n("2"), n("2")).has_value());
    REQUIRE_FALSE(CueNumber::between(n("3"), n("2")).has_value());
}

TEST_CASE("renumber generates an evenly spaced sequence", "[cue_number]") {
    auto seq = spectra::renumber(3, 10, 10);
    REQUIRE(seq.size() == 3);
    REQUIRE(seq[0].str() == "10");
    REQUIRE(seq[1].str() == "20");
    REQUIRE(seq[2].str() == "30");
}

TEST_CASE("child_suffix numbers children without trailing zeros", "[cue_number]") {
    // up to 9 siblings: single digits
    REQUIRE(spectra::child_suffix(1, 3) == "1");
    REQUIRE(spectra::child_suffix(3, 3) == "3");
    REQUIRE(spectra::child_suffix(9, 9) == "9");
    // 10+ siblings: two digits, skipping suffixes that end in 0 (decimal
    // normalization would strip them and merge branches when nesting)
    REQUIRE(spectra::child_suffix(1, 12) == "01");
    REQUIRE(spectra::child_suffix(9, 12) == "09");
    REQUIRE(spectra::child_suffix(10, 12) == "11");
    REQUIRE(spectra::child_suffix(12, 12) == "13");
}
