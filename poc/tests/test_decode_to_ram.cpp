// Tests for decoding and resampling. Links FFmpeg but not libobs, so it runs
// without OBS: the plan originally proposed dumping samples from the plugin's
// module load, which would have made a decoder bug need a whole OBS launch to
// see.
#include "../src/decode_to_ram.h"
#include "../src/loop_reader.h"

#include "check.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

static std::string dir_of_material() {
    const char* p = std::getenv("POC_MATERIAL_DIR");
    return p ? std::string(p) : std::string("../tools");
}

static void a_wav_decodes_to_its_declared_length_and_rate() {
    DecodedFile f;
    const std::string path = dir_of_material() + "/material-48000.wav";
    CHECK(decode_to_ram(path.c_str(), f));
    CHECK(f.rate == 48000);
    CHECK(f.channels == 1);
    CHECK(f.samples.size() == 240000);   // 5.000 s
    printf("ok a_wav_decodes_to_its_declared_length_and_rate\n");
}

static void the_44100_wav_keeps_its_own_rate_and_is_not_resampled() {
    DecodedFile f;
    const std::string path = dir_of_material() + "/material-44100.wav";
    CHECK(decode_to_ram(path.c_str(), f));
    CHECK(f.rate == 44100);
    CHECK(f.samples.size() == 220500);
    printf("ok the_44100_wav_keeps_its_own_rate_and_is_not_resampled\n");
}

static void segment_borders_are_still_zero_crossings_after_decoding() {
    // The material is built so every tone segment starts at phase 0. If the
    // decoder picked the wrong sample format branch the values would be
    // garbage, and this is the cheapest way to catch it.
    DecodedFile f;
    const std::string path = dir_of_material() + "/material-48000.wav";
    CHECK(decode_to_ram(path.c_str(), f));
    for (std::size_t at : {std::size_t(0), std::size_t(48000), std::size_t(52800),
                           std::size_t(139200), std::size_t(144000)})
        CHECK(std::fabs(f.samples[at]) < 0.002f);
    printf("ok segment_borders_are_still_zero_crossings_after_decoding\n");
}

static void an_mp3_decodes_but_is_not_sample_identical_to_its_wav() {
    // Not a defect: encoder delay and padding mean a compressed file cannot
    // reproduce the source sample for sample. A5 measures how much, and whether
    // it is constant.
    DecodedFile wav, mp3;
    CHECK(decode_to_ram((dir_of_material() + "/material-44100.wav").c_str(), wav));
    CHECK(decode_to_ram((dir_of_material() + "/material-44100.mp3").c_str(), mp3));
    CHECK(mp3.rate == 44100);
    CHECK(!mp3.samples.empty());
    printf("ok an_mp3_decodes_but_is_not_sample_identical_to_its_wav (wav %zu, mp3 %zu)\n",
           wav.samples.size(), mp3.samples.size());
}

static void a_passthrough_resampler_copies_exactly() {
    Resampler r(48000, 48000, 1);
    CHECK(r.passthrough());
    std::vector<float> in{0.25f, -0.5f, 0.75f}, out(3, 0.0f);
    CHECK(r.process(in.data(), in.size(), out.data(), out.size()) == 3);
    CHECK(out[0] == 0.25f && out[1] == -0.5f && out[2] == 0.75f);
    printf("ok a_passthrough_resampler_copies_exactly\n");
}

static void a_real_resampler_keeps_state_across_calls() {
    // The seam property: the filter must not be reset between blocks, so the
    // second call must not restart from silence.
    Resampler r(44100, 48000, 1);
    CHECK(!r.passthrough());
    std::vector<float> in(1000, 0.5f), out(2000, 0.0f);
    const std::size_t first = r.process(in.data(), in.size(), out.data(), out.size());
    const std::size_t second = r.process(in.data(), in.size(), out.data(), out.size());
    CHECK(first > 0 && second > 0);
    // A reset filter would ramp up from zero again; a continuous one sits at
    // the steady-state value it already reached.
    CHECK(std::fabs(out[0] - 0.5f) < 0.05f);
    printf("ok a_real_resampler_keeps_state_across_calls\n");
}

static void a_missing_file_fails_instead_of_returning_silence() {
    DecodedFile f;
    CHECK(!decode_to_ram("does-not-exist.wav", f));
    printf("ok a_missing_file_fails_instead_of_returning_silence\n");
}

int main() {
    a_wav_decodes_to_its_declared_length_and_rate();
    the_44100_wav_keeps_its_own_rate_and_is_not_resampled();
    segment_borders_are_still_zero_crossings_after_decoding();
    an_mp3_decodes_but_is_not_sample_identical_to_its_wav();
    a_passthrough_resampler_copies_exactly();
    a_real_resampler_keeps_state_across_calls();
    a_missing_file_fails_instead_of_returning_silence();
    printf("all decode_to_ram tests passed\n");
    return 0;
}
