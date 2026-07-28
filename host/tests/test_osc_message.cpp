// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/osc_message.h>

using namespace spectra::host;

static std::vector<unsigned char> bytes(const std::vector<std::byte>& v) {
    std::vector<unsigned char> out;
    for (std::byte b : v) out.push_back(static_cast<unsigned char>(b));
    return out;
}

TEST_CASE("encode address with no args pads address and emits comma type-tag", "[osc]") {
    auto b = bytes(osc_message::encode("/go", {}));
    // "/go\0" (4) + ",\0\0\0" (4)
    std::vector<unsigned char> want = {'/','g','o',0, ',',0,0,0};
    REQUIRE(b == want);
}

TEST_CASE("encode int32 is big-endian and 4-byte aligned", "[osc]") {
    OscArgs args = { OscArg{'i', 1, 0.0f, ""} };
    auto b = bytes(osc_message::encode("/x", args));
    // "/x\0\0" + ",i\0\0" + 00 00 00 01
    std::vector<unsigned char> want = {'/','x',0,0, ',','i',0,0, 0,0,0,1};
    REQUIRE(b == want);
}

TEST_CASE("encode float32 matches IEEE-754 big-endian", "[osc]") {
    OscArgs args = { OscArg{'f', 0, 1.0f, ""} };
    auto b = bytes(osc_message::encode("/x", args));
    // 1.0f = 0x3F800000
    std::vector<unsigned char> want = {'/','x',0,0, ',','f',0,0, 0x3F,0x80,0x00,0x00};
    REQUIRE(b == want);
}

TEST_CASE("encode string arg is padded to 4 bytes", "[osc]") {
    OscArgs args = { OscArg{'s', 0, 0.0f, "hi"} };
    auto b = bytes(osc_message::encode("/x", args));
    // "/x\0\0" + ",s\0\0" + "hi\0\0"
    std::vector<unsigned char> want = {'/','x',0,0, ',','s',0,0, 'h','i',0,0};
    REQUIRE(b == want);
}

TEST_CASE("T and F add only a type-tag char, no payload", "[osc]") {
    OscArgs args = { OscArg{'T',0,0.0f,""}, OscArg{'F',0,0.0f,""} };
    auto b = bytes(osc_message::encode("/x", args));
    // "/x\0\0" + ",TF\0"  (no payload bytes)
    std::vector<unsigned char> want = {'/','x',0,0, ',','T','F',0};
    REQUIRE(b == want);
}

TEST_CASE("parse_args maps json types and forces float even for integral value", "[osc]") {
    nlohmann::json j = nlohmann::json::array({
        {{"type","i"},{"value",5}},
        {{"type","f"},{"value",2}},          // integral JSON, must become float32
        {{"type","s"},{"value","hello"}},
        {{"type","T"}},
        {{"type","F"}},
    });
    OscArgs a = osc_message::parse_args(j);
    REQUIRE(a.size() == 5);
    REQUIRE(a[0].type == 'i'); REQUIRE(a[0].i == 5);
    REQUIRE(a[1].type == 'f'); REQUIRE(a[1].f == Catch::Approx(2.0f));
    REQUIRE(a[2].type == 's'); REQUIRE(a[2].s == "hello");
    REQUIRE(a[3].type == 'T');
    REQUIRE(a[4].type == 'F');
}
