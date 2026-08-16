// SPDX-License-Identifier: GPL-3.0
//
// The part of the latency probe that does not need a device: where a threshold
// crossing lands in time, and that the capture clock and the GO clock are the
// same one.
#include "check.h"
#include "loopback_probe.h"

#include <cstdio>

static void the_threshold_is_crossed_at_the_first_sample_over_it() {
    float block[4] = {0.001f, 0.002f, 0.9f, 0.9f};
    // 48 kHz: sample 2 is 41666 ns after the block's own timestamp.
    CHECK(first_over(block, 4, 0.5f, 1000000000ULL, 48000) == 1000000000ULL + 41666ULL);
    printf("ok the_threshold_is_crossed_at_the_first_sample_over_it\n");
}

static void a_block_under_the_threshold_reports_nothing() {
    // A silent take must not produce a latency figure. Zero transients over
    // silence is a failed take, not a pass -- the same rule the recorder already
    // states, applied here.
    float block[3] = {0.01f, -0.02f, 0.0f};
    CHECK(first_over(block, 3, 0.5f, 0, 48000) == 0);
    printf("ok a_block_under_the_threshold_reports_nothing\n");
}

static void a_negative_going_attack_counts_too() {
    // The burst material starts from a zero crossing, so which way the first
    // excursion goes is a property of the phase, not of the instant. Comparing
    // the raw value against the threshold would miss half the cases.
    float block[3] = {0.0f, -0.9f, 0.0f};
    CHECK(first_over(block, 3, 0.5f, 1000000000ULL, 48000) == 1000000000ULL + 20833ULL);
    printf("ok a_negative_going_attack_counts_too\n");
}

static void qpc_hundred_nanosecond_units_become_nanoseconds() {
    CHECK(qpc100_to_ns(12345) == 1234500);
    printf("ok qpc_hundred_nanosecond_units_become_nanoseconds\n");
}

int main() {
    the_threshold_is_crossed_at_the_first_sample_over_it();
    a_block_under_the_threshold_reports_nothing();
    a_negative_going_attack_counts_too();
    qpc_hundred_nanosecond_units_become_nanoseconds();
    printf("all loopback_probe tests passed\n");
    return 0;
}
