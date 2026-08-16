// SPDX-License-Identifier: GPL-3.0
//
// The sample conversion of the device path, on its own. Opening an endpoint
// needs an endpoint; this is the part that can be wrong silently, because a
// hidden quantisation would show up as transients in B2 and be blamed on the
// seam.
#include "check.h"
#include "wasapi_output.h"

#include <cstdint>
#include <cstdio>

static void float_to_int16_uses_the_same_divisor_as_the_decoder() {
    // 32768, matching the decoder. Scaling by 32767 moved 98% of samples by one
    // LSB in round 4 and made an exact loop look inexact.
    float in[3] = {0.0f, 1.0f, -1.0f};
    std::int16_t out[3];
    convert_to_int16(in, out, 3);
    CHECK(out[0] == 0);
    CHECK(out[1] == 32767);     // clamped, not wrapped
    CHECK(out[2] == -32768);
    printf("ok float_to_int16_uses_the_same_divisor_as_the_decoder\n");
}

static void float_passthrough_does_not_touch_the_samples() {
    float in[2] = {0.123456f, -0.7f}, out[2];
    convert_passthrough(in, out, 2);
    CHECK(out[0] == in[0]);
    CHECK(out[1] == in[1]);
    printf("ok float_passthrough_does_not_touch_the_samples\n");
}

static void float_to_int32_clamps_at_full_scale() {
    // Exclusive mode does not negotiate: an endpoint that only takes int32 gets
    // int32 or nothing. Same divisor rule, one bit depth up.
    float in[3] = {0.0f, 1.0f, -1.0f};
    std::int32_t out[3];
    convert_to_int32(in, out, 3);
    CHECK(out[0] == 0);
    CHECK(out[1] == 2147483647);
    CHECK(out[2] == -2147483647 - 1);
    printf("ok float_to_int32_clamps_at_full_scale\n");
}

static void mono_is_spread_over_every_negotiated_channel() {
    // The material is mono and the device almost certainly is not. Without this
    // it would play out of one channel and the recorded level would not be
    // comparable with any take before it.
    const float mono[2] = {0.5f, -0.25f};
    float out[4] = {9.0f, 9.0f, 9.0f, 9.0f};
    spread_to_channels(mono, out, 2, 2);
    CHECK(out[0] == 0.5f);
    CHECK(out[1] == 0.5f);
    CHECK(out[2] == -0.25f);
    CHECK(out[3] == -0.25f);
    printf("ok mono_is_spread_over_every_negotiated_channel\n");
}

int main() {
    float_to_int16_uses_the_same_divisor_as_the_decoder();
    float_passthrough_does_not_touch_the_samples();
    float_to_int32_clamps_at_full_scale();
    mono_is_spread_over_every_negotiated_channel();
    printf("all wasapi_format tests passed\n");
    return 0;
}
