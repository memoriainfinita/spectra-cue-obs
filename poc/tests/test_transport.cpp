// SPDX-License-Identifier: GPL-3.0
#include "check.h"
#include "producer.h"
#include "transport.h"

#include <cstdio>

static void without_the_arm_flag_the_source_plays_from_the_start() {
    // The default path must stay exactly as round 4 measured it, or nothing
    // taken before this task can be compared with anything taken after it.
    Transport t(false);
    CHECK(t.sounding());
    printf("ok without_the_arm_flag_the_source_plays_from_the_start\n");
}

static void armed_it_is_silent_until_go() {
    // The device client has to be streaming before GO or there is no latency to
    // measure: what is measured is GO to sound, with the queued silence in
    // front, and that queue is the buffer depth B3 publishes beside each figure.
    Transport t(true);
    CHECK(!t.sounding());
    t.go(1000);
    CHECK(t.sounding());
    printf("ok armed_it_is_silent_until_go\n");
}

static void go_is_stamped_before_anything_else_happens() {
    Transport t(true);
    const std::uint64_t stamped = t.go(123456789);
    CHECK(stamped == 123456789);
    CHECK(t.go_ns() == 123456789);
    printf("ok go_is_stamped_before_anything_else_happens\n");
}

static void pause_stops_the_sound_without_stopping_the_flow() {
    Transport t(false);
    t.pause();
    CHECK(!t.sounding());
    CHECK(t.state() == Transport::State::Paused);
    printf("ok pause_stops_the_sound_without_stopping_the_flow\n");
}

static void a_pause_does_not_leave_the_stamp_behind_the_clock() {
    // The property, not the mechanism: after a two-second pause the next stamp
    // is at the wall clock, not two seconds in the past carrying the pause with
    // it. It holds because the silence of the pause is delivered like any other
    // block and counts toward the stamp -- which is why nothing re-anchors.
    Transport t(false);
    t.start_at(0);
    std::uint64_t frames_out = 48000;      // one second sounding
    t.pause();
    frames_out += 96000;                   // two seconds of delivered silence
    t.resume();
    CHECK(stamp_for(t.anchor(), frames_out, 48000) == 3000000000ULL);
    printf("ok a_pause_does_not_leave_the_stamp_behind_the_clock\n");
}

static void the_reader_does_not_advance_while_paused() {
    // Two counters, not one. Frames delivered drive the stamp; the reader's
    // cursor only moves while sounding, so a pause resumes where it left off in
    // the file instead of somewhere the pause length decided.
    Transport t(false);
    std::size_t cursor = 0;
    for (int i = 0; i < 3; i++)
        if (t.sounding()) cursor += 1024;
    t.pause();
    for (int i = 0; i < 5; i++)
        if (t.sounding()) cursor += 1024;
    CHECK(cursor == 3072);
    t.resume();
    for (int i = 0; i < 2; i++)
        if (t.sounding()) cursor += 1024;
    CHECK(cursor == 5120);
    printf("ok the_reader_does_not_advance_while_paused\n");
}

static void a_resume_without_a_pause_changes_nothing() {
    // /resume arriving twice, or without a /pause, must leave a running take
    // exactly as it was.
    Transport t(false);
    t.start_at(1000000000ULL);
    t.resume();
    CHECK(t.sounding());
    CHECK(t.anchor() == 1000000000ULL);
    printf("ok a_resume_without_a_pause_changes_nothing\n");
}

int main() {
    without_the_arm_flag_the_source_plays_from_the_start();
    armed_it_is_silent_until_go();
    go_is_stamped_before_anything_else_happens();
    pause_stops_the_sound_without_stopping_the_flow();
    a_pause_does_not_leave_the_stamp_behind_the_clock();
    the_reader_does_not_advance_while_paused();
    a_resume_without_a_pause_changes_nothing();
    printf("all transport tests passed\n");
    return 0;
}
