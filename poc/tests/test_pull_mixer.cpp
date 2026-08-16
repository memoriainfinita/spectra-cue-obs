// SPDX-License-Identifier: GPL-3.0
#include "pull_mixer.h"

#include <vector>

#include "check.h"
#include "loop_reader.h"

// Every member advances exactly frames per block, so the mix equals the sum of
// each reader run independently. This is the property F1 cannot have.
static void test_mix_equals_independent_sum() {
    std::vector<float> a(16), b(16);
    for (std::size_t i = 0; i < 16; ++i) { a[i] = 0.1f * i; b[i] = -0.05f * i; }
    LoopReader ra(a.data(), a.size(), 4, 12), rb(b.data(), b.size(), 0, 8);
    LoopReader ca(a.data(), a.size(), 4, 12), cb(b.data(), b.size(), 0, 8);

    PullMixer m;
    m.add_member(0, &ra);
    m.add_member(1, &rb);

    std::vector<float> mixed(40), ea(40), eb(40);
    for (int block = 0; block < 5; ++block) {
        m.mix(8, mixed.data() + block * 8);
        ca.fill(ea.data() + block * 8, 8);
        cb.fill(eb.data() + block * 8, 8);
    }
    for (std::size_t i = 0; i < 40; ++i) {
        const float want = ea[i] + eb[i];
        CHECK(mixed[i] - want < 1e-6f && want - mixed[i] < 1e-6f);
    }
}

// Alignment does not decay: after many blocks the members are still exactly in
// step, because the pull gives each of them the same count every time.
static void test_alignment_holds_over_many_blocks() {
    std::vector<float> a(1000, 1.0f), b(1000, 2.0f);
    LoopReader ra(a.data(), a.size(), 0, 500), rb(b.data(), b.size(), 0, 300);
    PullMixer m;
    m.add_member(0, &ra);
    m.add_member(1, &rb);
    std::vector<float> out(64);
    for (int block = 0; block < 1000; ++block) m.mix(64, out.data());
    CHECK_EQ(static_cast<long long>(ra.cursor() % 500),
             static_cast<long long>((1000 * 64) % 500));
    for (float v : out) CHECK(v > 2.99f && v < 3.01f);
}

// A member leaving mid-run: the remaining members keep their own continuity, so
// the mix drops that member's contribution and nothing else. There is no ring to
// leave undrained, which is the E4 branch that F2 removes by construction.
static void test_removing_a_member_leaves_the_rest_continuous() {
    std::vector<float> a(200, 1.0f), b(200, 2.0f);
    LoopReader ra(a.data(), a.size(), 0, 100), rb(b.data(), b.size(), 0, 100);
    PullMixer m;
    m.add_member(0, &ra);
    m.add_member(1, &rb);
    std::vector<float> out(8);
    m.mix(8, out.data());
    CHECK(out[0] > 2.99f);
    m.remove_member(1);
    CHECK_EQ(static_cast<long long>(m.members()), 1LL);
    m.mix(8, out.data());
    for (float v : out) CHECK(v > 0.99f && v < 1.01f);
}

// The census must count sound, not requests. A member reading silence has to be
// distinguishable from one reading its file, or the guard that exists to catch a
// mute member passes it through.
static void test_nonzero_counts_sound_and_not_requests() {
    std::vector<float> loud(64, 1.0f), mute(64, 0.0f);
    LoopReader rl(loud.data(), loud.size(), 0, 64), rm(mute.data(), mute.size(), 0, 64);
    PullMixer m;
    m.add_member(0, &rl);
    m.add_member(1, &rm);
    std::vector<float> out(32);
    m.mix(32, out.data());
    CHECK_EQ(static_cast<long long>(m.nonzero(0)), 32LL);
    CHECK_EQ(static_cast<long long>(m.nonzero(1)), 0LL);
}

int main() {
    test_mix_equals_independent_sum();
    std::printf("ok mix_equals_independent_sum\n");
    test_alignment_holds_over_many_blocks();
    std::printf("ok alignment_holds_over_many_blocks\n");
    test_removing_a_member_leaves_the_rest_continuous();
    std::printf("ok removing_a_member_leaves_the_rest_continuous\n");
    test_nonzero_counts_sound_and_not_requests();
    std::printf("ok nonzero_counts_sound_and_not_requests\n");
    std::printf("all pull_mixer tests passed\n");
    return 0;
}
