// Tests for the sample-domain loop logic. No libobs, no FFmpeg: this is the
// part that carries the sample-accuracy claim, so it has to run alone.
#include "../src/loop_reader.h"

#include "check.h"
#include <cstdio>
#include <vector>

static std::vector<float> ramp(std::size_t n) {
    std::vector<float> v(n);
    for (std::size_t i = 0; i < n; ++i) v[i] = static_cast<float>(i);
    return v;
}

static void seam_falls_inside_a_block() {
    auto src = ramp(1000);
    LoopReader r(src.data(), src.size(), 100, 300);
    std::vector<float> out(250);
    r.fill(out.data(), out.size());                    // 0..249, no seam yet
    std::vector<float> out2(100);
    std::size_t seams = r.fill(out2.data(), out2.size());   // 250..299 then 100..
    CHECK(seams == 1);
    CHECK(out2[49] == 299.0f);
    CHECK(out2[50] == 100.0f);                        // the seam is inside this block
    printf("ok seam_falls_inside_a_block\n");
}

static void every_block_is_completely_filled() {
    auto src = ramp(1000);
    LoopReader r(src.data(), src.size(), 100, 110);     // 10-sample region
    std::vector<float> out(1024, -1.0f);
    r.fill(out.data(), out.size());
    for (std::size_t i = 0; i < out.size(); ++i) CHECK(out[i] >= 0.0f);
    printf("ok every_block_is_completely_filled\n");
}

static void a_region_shorter_than_a_block_wraps_many_times() {
    auto src = ramp(1000);
    LoopReader r(src.data(), src.size(), 100, 110);
    std::vector<float> out(1024);
    r.fill(out.data(), out.size());
    CHECK(r.loops_done() >= 90);
    printf("ok a_region_shorter_than_a_block_wraps_many_times\n");
}

static void the_lead_in_before_the_region_plays_once() {
    auto src = ramp(1000);
    LoopReader r(src.data(), src.size(), 100, 300);
    std::vector<float> out(150);
    r.fill(out.data(), out.size());
    CHECK(out[0] == 0.0f);
    CHECK(out[99] == 99.0f);
    CHECK(out[100] == 100.0f);
    CHECK(r.loops_done() == 0);
    printf("ok the_lead_in_before_the_region_plays_once\n");
}

static void the_region_is_exactly_the_samples_asked_for() {
    // The defect this whole bench exists for: s107 asked for 1000..3000 and got
    // 1170..3048. Here the boundaries are indices, so the turn must contain
    // exactly loop_end - loop_start samples, first and last included.
    auto src = ramp(1000);
    LoopReader r(src.data(), src.size(), 100, 300);
    std::vector<float> out(500);
    r.fill(out.data(), out.size());     // lead-in 0..299, then 100..299, then 100..
    CHECK(out[300] == 100.0f);         // first sample of turn 1
    CHECK(out[499] == 299.0f);         // last sample of turn 1
    CHECK(r.loops_done() == 1);
    printf("ok the_region_is_exactly_the_samples_asked_for\n");
}

static void an_inverted_region_does_not_loop() {
    auto src = ramp(1000);
    LoopReader r(src.data(), src.size(), 300, 300);   // empty region
    std::vector<float> out(500);
    std::size_t seams = r.fill(out.data(), out.size());
    CHECK(seams == 0);
    CHECK(out[499] == 499.0f);
    printf("ok an_inverted_region_does_not_loop\n");
}

static void running_out_of_material_is_counted() {
    // A reader with no region walks off the end and keeps delivering silence.
    // Nothing downstream can tell that silence from a quiet passage: the blocks
    // keep coming, the census keeps its count, and E3's noise floor quietly
    // drops. The reader is the only place that knows.
    auto src = ramp(100);
    LoopReader r(src.data(), src.size(), 0, 0);
    std::vector<float> out(150);
    r.fill(out.data(), out.size());
    CHECK(out[99] == 99.0f);
    CHECK(out[100] == 0.0f);
    CHECK(r.past_end() == 50);
    printf("ok running_out_of_material_is_counted\n");
}

static void a_looping_reader_never_runs_out() {
    auto src = ramp(100);
    LoopReader r(src.data(), src.size(), 10, 50);
    std::vector<float> out(500);
    r.fill(out.data(), out.size());
    CHECK(r.past_end() == 0);
    printf("ok a_looping_reader_never_runs_out\n");
}

int main() {
    seam_falls_inside_a_block();
    every_block_is_completely_filled();
    a_region_shorter_than_a_block_wraps_many_times();
    the_lead_in_before_the_region_plays_once();
    the_region_is_exactly_the_samples_asked_for();
    an_inverted_region_does_not_loop();
    running_out_of_material_is_counted();
    a_looping_reader_never_runs_out();
    printf("all loop_reader tests passed\n");
    return 0;
}
