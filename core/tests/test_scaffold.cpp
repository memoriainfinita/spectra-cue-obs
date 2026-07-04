// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

TEST_CASE("toolchain compiles and json parses", "[scaffold]") {
    auto j = nlohmann::json::parse(R"({"format_version": 1})");
    REQUIRE(j["format_version"].get<int>() == 1);
}
