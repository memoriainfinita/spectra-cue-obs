// SPDX-License-Identifier: GPL-3.0
#include "push_mixer.h"

#include <vector>

#include "check.h"

// A member whose ring is full contributes its whole block: the mix is the sum.
static void test_full_ring_sums_exactly() {
    PushMixer m(48000);
    m.add_member(0);
    m.add_member(1);
    std::vector<float> clock(8, 0.25f), other(8, 0.5f), out(8, 0.0f);
    m.push(1, other.data(), other.size());
    m.mix(0, clock.data(), clock.size(), out.data());
    for (float v : out) CHECK(v > 0.749f && v < 0.751f);
}

// A short ring is the first behaviour of the spec's E2 section: fewer samples
// are added now and the rest land in the NEXT block, so the member is displaced
// backwards for good. The second block must therefore start with the samples the
// first one could not take.
static void test_short_ring_displaces_the_member_permanently() {
    PushMixer m(48000);
    m.add_member(0);
    m.add_member(1);
    std::vector<float> clock(4, 0.0f), out(4, 0.0f);
    const float first[2] = {1.0f, 1.0f};
    m.push(1, first, 2);
    m.mix(0, clock.data(), 4, out.data());
    CHECK(out[0] > 0.99f);
    CHECK(out[1] > 0.99f);
    CHECK_EQ(static_cast<int>(out[2]), 0);
    CHECK_EQ(static_cast<int>(out[3]), 0);
    const float second[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    m.push(1, second, 4);
    m.mix(0, clock.data(), 4, out.data());
    CHECK(out[0] > 0.99f);   // the delayed samples, not silence
}

// The second behaviour: the ring is capped at one second and the OLDEST samples
// are dropped, which is a jump forward in that member's content.
static void test_ring_cap_drops_the_oldest() {
    PushMixer m(8);          // one-second cap = 8 samples
    m.add_member(0);
    m.add_member(1);
    const float ramp[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    m.push(1, ramp, 12);
    CHECK_EQ(static_cast<long long>(m.ring_size(1)), 8LL);
    std::vector<float> clock(4, 0.0f), out(4, 0.0f);
    m.mix(0, clock.data(), 4, out.data());
    CHECK_EQ(static_cast<int>(out[0]), 5);   // 1..4 were dropped
}

// E4's number: a member that leaves takes its ring with it, and what it held is
// audio that never sounds. The product does exactly this and says nothing.
static void test_removing_a_member_reports_what_its_ring_held() {
    PushMixer m(48000);
    m.add_member(0);
    m.add_member(1);
    const float pending[5] = {1, 2, 3, 4, 5};
    m.push(1, pending, 5);
    CHECK_EQ(static_cast<long long>(m.remove_member(1)), 5LL);
    CHECK_EQ(static_cast<long long>(m.ring_size(1)), 0LL);
    // Gone means gone: the next mix must not still be draining it.
    std::vector<float> clock(4, 0.0f), out(4, 9.0f);
    m.mix(0, clock.data(), 4, out.data());
    for (float v : out) CHECK_EQ(static_cast<int>(v), 0);
    CHECK_EQ(static_cast<long long>(m.remove_member(7)), 0LL);   // never existed
}

// Promotion: when the clock leaves, a survivor takes over and its backlog is
// cleared, which is what detach_from_bus does (real_obs_backend.cpp:483-486).
// Without the clear, the promoted member starts its turn as the clock a whole
// backlog behind, and that latency never comes back.
static void test_promoting_a_survivor_clears_its_backlog() {
    PushMixer m(48000);
    m.add_member(0);
    m.add_member(1);
    const float backlog[6] = {1, 1, 1, 1, 1, 1};
    m.push(1, backlog, 6);
    CHECK_EQ(static_cast<long long>(m.clear_ring(1)), 6LL);
    CHECK_EQ(static_cast<long long>(m.ring_size(1)), 0LL);
    // Member 1 is now the clock and mixes from its own block, not from a ring.
    std::vector<float> clock(4, 0.5f), out(4, 0.0f);
    m.mix(1, clock.data(), 4, out.data());
    for (float v : out) CHECK(v > 0.49f && v < 0.51f);
    CHECK_EQ(static_cast<long long>(m.clear_ring(7)), 0LL);   // never existed
}

// One "ok <name>" line per test: run_tests.ps1 counts those lines and reports
// them as the suite's check count (tools/run_tests.ps1:69). A suite that only
// prints a summary reports zero checks, which reads exactly like a suite that
// checks nothing -- the state s108 was actually in.
int main() {
    test_full_ring_sums_exactly();
    std::printf("ok full_ring_sums_exactly\n");
    test_short_ring_displaces_the_member_permanently();
    std::printf("ok short_ring_displaces_the_member_permanently\n");
    test_ring_cap_drops_the_oldest();
    std::printf("ok ring_cap_drops_the_oldest\n");
    test_removing_a_member_reports_what_its_ring_held();
    std::printf("ok removing_a_member_reports_what_its_ring_held\n");
    test_promoting_a_survivor_clears_its_backlog();
    std::printf("ok promoting_a_survivor_clears_its_backlog\n");
    std::printf("all push_mixer tests passed\n");
    return 0;
}
