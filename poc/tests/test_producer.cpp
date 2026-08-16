// SPDX-License-Identifier: GPL-3.0
//
// The two rules of the device-driven producer that decide whether B1 measures
// anything: the same block reaches both sinks, and the timestamp counts frames.
#include "check.h"
#include "producer.h"

#include <cstdio>
#include <cstring>
#include <vector>

namespace {

struct RampSource : BlockSource {
    float next{0.0f};
    void fill(float* out, std::size_t frames) override {
        for (std::size_t i = 0; i < frames; ++i) out[i] = next++;
    }
};

struct FakeSink : BlockSink {
    std::vector<float> data;
    std::size_t frames{0};
    std::uint64_t ts{0};
    void take(const float* samples, std::size_t n, std::uint64_t t) override {
        data.assign(samples, samples + n);
        frames = n;
        ts = t;
    }
};

}  // namespace

static void the_same_samples_go_to_the_device_and_to_obs() {
    RampSource src;
    FakeSink dev, obs;
    std::vector<float> block(512);
    std::uint64_t done = 0;
    // NOT 1024: the device sets the size.
    produce_one_block(src, block.data(), 512, 1000, done, 48000, &dev, &obs);
    CHECK(dev.frames == 512);
    CHECK(obs.frames == 512);
    CHECK(std::memcmp(dev.data.data(), obs.data.data(), 512 * sizeof(float)) == 0);
    CHECK(dev.ts == obs.ts);
    printf("ok the_same_samples_go_to_the_device_and_to_obs\n");
}

static void the_reader_is_read_once_per_block_not_once_per_sink() {
    // Two reads of the same reader would diverge at the first seam and the two
    // sinks would be carrying different signals under the same timestamp.
    RampSource src;
    FakeSink dev, obs;
    std::vector<float> block(4);
    std::uint64_t done = 0;
    produce_one_block(src, block.data(), 4, 0, done, 48000, &dev, &obs);
    CHECK(dev.data[0] == 0.0f && dev.data[3] == 3.0f);
    produce_one_block(src, block.data(), 4, 0, done, 48000, &dev, &obs);
    CHECK(dev.data[0] == 4.0f && dev.data[3] == 7.0f);
    printf("ok the_reader_is_read_once_per_block_not_once_per_sink\n");
}

static void the_timestamp_counts_frames_not_blocks() {
    // Anchor plus accumulated frames at the nominal rate, even though the device
    // asks at its own crystal's pace. That divergence IS the B1 measurement;
    // stamping from the wall clock would hide the very thing being measured.
    CHECK(stamp_for(1000, 0, 48000) == 1000);
    CHECK(stamp_for(1000, 1024, 48000) == 1000 + 21333333);
    CHECK(stamp_for(1000, 512, 48000) == 1000 + 10666666);
    printf("ok the_timestamp_counts_frames_not_blocks\n");
}

static void an_odd_frame_count_does_not_accumulate_rounding() {
    // 480 frames is 10 ms exactly; 100 of them must land on 1 s, not near it.
    std::uint64_t t = 0;
    for (int i = 0; i < 100; i++) t = stamp_for(0, 480 * (i + 1), 48000);
    CHECK(t == 1000000000ULL);
    printf("ok an_odd_frame_count_does_not_accumulate_rounding\n");
}

static void variable_block_sizes_stay_on_the_nominal_clock() {
    // What the device actually does: 160 frames in exclusive, whatever is left
    // over in shared. After one second's worth, in any mixture of sizes, the
    // stamp is one second -- a block counter would be adrift by now.
    std::uint64_t done = 0, t = 0;
    const std::size_t sizes[] = {160, 1056, 512, 160, 1024, 480};
    while (done < 48000) {
        std::size_t n = sizes[done % 6];
        if (done + n > 48000) n = 48000 - done;
        done += n;
        t = stamp_for(0, done, 48000);
    }
    CHECK(done == 48000);
    CHECK(t == 1000000000ULL);
    printf("ok variable_block_sizes_stay_on_the_nominal_clock\n");
}

int main() {
    the_same_samples_go_to_the_device_and_to_obs();
    the_reader_is_read_once_per_block_not_once_per_sink();
    the_timestamp_counts_frames_not_blocks();
    an_odd_frame_count_does_not_accumulate_rounding();
    variable_block_sizes_stay_on_the_nominal_clock();
    printf("all producer tests passed\n");
    return 0;
}
