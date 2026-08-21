// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/derivation_tap.h>

#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>

using namespace spectra::host;

namespace {

std::vector<char> read_all(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::vector<char>((std::istreambuf_iterator<char>(in)),
                             std::istreambuf_iterator<char>());
}

std::uint32_t u32(const std::vector<char>& b, std::size_t at) {
    return static_cast<std::uint8_t>(b[at]) |
           (static_cast<std::uint8_t>(b[at + 1]) << 8) |
           (static_cast<std::uint8_t>(b[at + 2]) << 16) |
           (static_cast<std::uint8_t>(b[at + 3]) << 24);
}

std::int16_t s16(const std::vector<char>& b, std::size_t at) {
    return static_cast<std::int16_t>(static_cast<std::uint8_t>(b[at]) |
                                     (static_cast<std::uint8_t>(b[at + 1]) << 8));
}

struct TempFile {
    std::filesystem::path path;
    TempFile() : path(std::filesystem::temp_directory_path() /
                      "spectra-tap-test.wav") {
        std::filesystem::remove(path);
    }
    ~TempFile() { std::filesystem::remove(path); }
};

}  // namespace

// Measured, and it cost a take: the default bus is named "Spectra Bus: Main",
// and a colon in a Windows path opens an alternate data stream instead of a
// file. The derivation went into a stream nobody looks at, and what was left on
// disk was a zero-byte file with the wrong name -- which reads exactly like a
// tap that never wrote.
TEST_CASE("a bus name with a colon does not become an NTFS stream") {
    REQUIRE(derivation_file_name("base", "Spectra Bus: Main") ==
            "base-Spectra Bus_ Main-0092.wav");
}

TEST_CASE("every character Windows forbids in a name is replaced") {
    REQUIRE(derivation_file_name("b", "a<b>c:d\"e/f\\g|h?i*j") ==
            "b-a_b_c_d_e_f_g_h_i_j-5b0a.wav");
}

TEST_CASE("an ordinary bus name is left alone") {
    REQUIRE(derivation_file_name("/tmp/take", "Main") == "/tmp/take-Main-7928.wav");
}

// Measured in s123: a bus asked for as "fx" on a show that carried "FX" left
// two taps on one file, and the criterion read a peak of zero. The names differ
// and the paths have to differ with them, whatever Windows thinks of case.
TEST_CASE("two bus names that differ only in case get different files") {
    REQUIRE(derivation_file_name("b", "FX") == "b-FX-47b3.wav");
    REQUIRE(derivation_file_name("b", "fx") == "b-fx-c733.wav");
}

// The tag is written out rather than recomputed: the bench mirrors this
// function in Python (derivation_slice.derivation_path) and a shared formula is
// how the two drift apart with nothing failing on either side.
TEST_CASE("the tag of a name is a fixed string, not whatever the formula says") {
    REQUIRE(derivation_name_tag("Spectra Bus: Main") == "0092");
    REQUIRE(derivation_name_tag("Spectra Bus: FX") == "a6c5");
}

// The header is what makes or breaks a take: a wrong size field and the
// analyzer reads garbage AFTER the take has already been spent.
TEST_CASE("the derivation tap writes a wav the analyzers can read") {
    TempFile f;
    {
        DerivationTap tap(f.path.string(), 48000);
        const float block[] = {0.0f, 0.5f, -0.5f};
        tap.write(block, 3);
    }
    auto b = read_all(f.path);

    REQUIRE(b.size() == 44 + 3 * 2);
    REQUIRE(std::string(b.data(), 4) == "RIFF");
    REQUIRE(std::string(b.data() + 8, 4) == "WAVE");
    REQUIRE(u32(b, 4) == b.size() - 8);      // RIFF size = everything after it
    REQUIRE(u32(b, 40) == 3 * 2);            // data size in bytes
    REQUIRE(s16(b, 22) == 1);                // mono: compare_derived reads flat
    REQUIRE(u32(b, 24) == 48000);
    REQUIRE(s16(b, 34) == 16);
}

TEST_CASE("the derivation tap quantizes on the decoder's scale") {
    TempFile f;
    {
        DerivationTap tap(f.path.string(), 48000);
        // 32768, not 32767: the decoder divides by 32768, and scaling the
        // derivation by 32767 put 98% of the samples one LSB off and made an
        // exact loop look inexact (s108).
        const float block[] = {0.0f, 0.5f, -0.5f, 1.0f, -1.0f};
        tap.write(block, 5);
    }
    auto b = read_all(f.path);

    REQUIRE(s16(b, 44) == 0);
    REQUIRE(s16(b, 46) == 16384);
    REQUIRE(s16(b, 48) == -16384);
    REQUIRE(s16(b, 50) == 32767);    // clamped, not wrapped to -32768
    REQUIRE(s16(b, 52) == -32768);
}

// A take is expensive: OBS relaunched clean, the machine quiet, the buffer
// precondition checked. If OBS is killed rather than closed -- which is how it
// goes when a take hangs -- a header patched only on destruction loses all of
// it.
TEST_CASE("the derivation is readable without the tap being closed") {
    TempFile f;
    DerivationTap tap(f.path.string(), 48000);
    const float block[] = {0.5f, -0.5f};
    for (int i = 0; i < 50; ++i) tap.write(block, 2);

    auto b = read_all(f.path);
    REQUIRE(b.size() == 44 + 100 * 2);
    REQUIRE(u32(b, 40) == 100 * 2);
    REQUIRE(u32(b, 4) == b.size() - 8);
    REQUIRE(s16(b, 44) == 16384);
}

TEST_CASE("the derivation tap keeps the header right across several writes") {
    TempFile f;
    {
        DerivationTap tap(f.path.string(), 48000);
        const float block[] = {0.25f, 0.25f};
        for (int i = 0; i < 100; ++i) tap.write(block, 2);
    }
    auto b = read_all(f.path);

    REQUIRE(b.size() == 44 + 200 * 2);
    REQUIRE(u32(b, 40) == 200 * 2);
    REQUIRE(u32(b, 4) == b.size() - 8);
}
