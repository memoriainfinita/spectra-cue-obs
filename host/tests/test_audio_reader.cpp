// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <fake_audio_source.h>
#include <spectra_host/audio_reader.h>

#include <memory>
#include <vector>

using namespace spectra::host;

namespace {
struct Buf {
    std::vector<float> l, r;
    float* out[2];
    explicit Buf(std::size_t n) : l(n, -1.0f), r(n, -1.0f) { out[0] = l.data(); out[1] = r.data(); }
};
std::unique_ptr<AudioSource> src(std::int64_t len) {
    return std::make_unique<FakeAudioSource>(len, 48000, 2);
}
}   // namespace

TEST_CASE("reader without a region reads straight through") {
    ReaderRegion rg;
    AudioReader r(src(1000), rg);
    r.set_ring_capacity(4096);
    REQUIRE(r.prime());
    Buf b(10);
    REQUIRE(r.read(10, b.out) == AudioReader::ReadState::ok);
    REQUIRE(b.l[0] == 0.0f);
    REQUIRE(b.l[9] == 9.0f);
    REQUIRE(r.position() == 10);
}

TEST_CASE("reader starts at the in point") {
    ReaderRegion rg;
    rg.in = 100;
    AudioReader r(src(1000), rg);
    r.set_ring_capacity(4096);
    REQUIRE(r.prime());
    Buf b(4);
    REQUIRE(r.read(4, b.out) == AudioReader::ReadState::ok);
    REQUIRE(b.l[0] == 100.0f);
    REQUIRE(b.l[3] == 103.0f);
}

TEST_CASE("the loop seam falls inside one block with no gap") {
    // Region 100..108 looping forever. A block of 12 must read 100..107 then
    // 100..103 again, all inside the same block.
    ReaderRegion rg;
    rg.in = 100;
    rg.loop_start = 100;
    rg.loop_end = 108;
    rg.play_count = 0;
    AudioReader r(src(1000), rg);
    r.set_ring_capacity(4096);
    REQUIRE(r.prime());
    Buf b(12);
    REQUIRE(r.read(12, b.out) == AudioReader::ReadState::ok);
    const float want[12] = {100, 101, 102, 103, 104, 105, 106, 107, 100, 101, 102, 103};
    for (int i = 0; i < 12; ++i) REQUIRE(b.l[i] == want[i]);
    REQUIRE(r.loops_done() == 1);
}

TEST_CASE("a finite loop count leaves the region and plays to the out point") {
    ReaderRegion rg;
    rg.in = 100;
    rg.loop_start = 100;
    rg.loop_end = 104;
    rg.loop_count = 2;
    rg.out = 110;
    rg.play_count = 0;
    AudioReader r(src(1000), rg);
    r.set_ring_capacity(4096);
    REQUIRE(r.prime());
    Buf b(16);
    // The 16-frame block reaches the out point, so this same call reports the end.
    REQUIRE(r.read(16, b.out) == AudioReader::ReadState::exhausted);
    // Two passes of 100..103, then out of the region and on to 104..109.
    const float want[14] = {100, 101, 102, 103, 100, 101, 102, 103,
                            104, 105, 106, 107, 108, 109};
    for (int i = 0; i < 14; ++i) REQUIRE(b.l[i] == want[i]);
    REQUIRE(b.l[14] == 0.0f);   // past the out point: silence, not stale material
}

TEST_CASE("the reader reports exhausted once and fills with silence") {
    ReaderRegion rg;
    rg.out = 4;
    AudioReader r(src(1000), rg);
    r.set_ring_capacity(4096);
    REQUIRE(r.prime());
    Buf b(8);
    REQUIRE(r.read(8, b.out) == AudioReader::ReadState::exhausted);
    REQUIRE(b.l[3] == 3.0f);
    REQUIRE(b.l[4] == 0.0f);
    REQUIRE(b.l[7] == 0.0f);
}

TEST_CASE("devamp leaves the loop at the end of the current pass") {
    ReaderRegion rg;
    rg.in = 100;
    rg.loop_start = 100;
    rg.loop_end = 104;
    rg.out = 108;
    rg.play_count = 0;
    AudioReader r(src(1000), rg);
    r.set_ring_capacity(4096);
    REQUIRE(r.prime());
    Buf b(2);
    REQUIRE(r.read(2, b.out) == AudioReader::ReadState::ok);   // 100, 101
    r.devamp();
    Buf c(8);
    REQUIRE(c.l.size() == 8);
    r.read(8, c.out);
    // Finishes 102..103 and then continues past the loop end instead of wrapping.
    REQUIRE(c.l[0] == 102.0f);
    REQUIRE(c.l[2] == 104.0f);
    REQUIRE(c.l[5] == 107.0f);
}

TEST_CASE("set position moves the reader without touching the region") {
    ReaderRegion rg;
    rg.in = 100;
    AudioReader r(src(1000), rg);
    r.set_ring_capacity(4096);
    REQUIRE(r.prime());
    r.set_position(500);
    Buf b(3);
    REQUIRE(r.read(3, b.out) == AudioReader::ReadState::ok);
    REQUIRE(b.l[0] == 500.0f);
}

TEST_CASE("a reader is not primed until it holds a block") {
    ReaderRegion rg;
    AudioReader r(src(1000), rg);
    r.set_ring_capacity(64);
    REQUIRE_FALSE(r.primed());
    REQUIRE(r.prime());
    REQUIRE(r.primed());
}

TEST_CASE("a short loop region becomes resident and stops reading the source") {
    ReaderRegion rg;
    rg.in = 100;
    rg.loop_start = 100;
    rg.loop_end = 140;      // 40 frames, well under the ring
    rg.play_count = 0;
    auto s = std::make_unique<FakeAudioSource>(1000, 48000, 2);
    FakeAudioSource* raw = s.get();
    AudioReader r(std::move(s), rg);
    r.set_ring_capacity(256);
    REQUIRE(r.prime());
    REQUIRE(r.resident());
    int seeks_after_prime = raw->seeks;
    Buf b(200);
    for (int i = 0; i < 5; ++i) r.read(200, b.out);
    // Residency means the loop runs off RAM: no further seeking of the source.
    REQUIRE(raw->seeks == seeks_after_prime);
}

TEST_CASE("a region larger than the ring is not resident") {
    ReaderRegion rg;
    rg.in = 0;
    rg.loop_start = 0;
    rg.loop_end = 900;
    rg.play_count = 0;
    AudioReader r(src(1000), rg);
    r.set_ring_capacity(256);
    REQUIRE(r.prime());
    REQUIRE_FALSE(r.resident());
}

TEST_CASE("a seek inside the resident window does not reload") {
    ReaderRegion rg;
    rg.in = 100;
    rg.loop_start = 100;
    rg.loop_end = 140;
    rg.play_count = 0;
    auto s = std::make_unique<FakeAudioSource>(1000, 48000, 2);
    FakeAudioSource* raw = s.get();
    AudioReader r(std::move(s), rg);
    r.set_ring_capacity(256);
    REQUIRE(r.prime());
    int before = raw->seeks;
    r.set_position(120);        // inside the resident region
    REQUIRE(raw->seeks == before);
    Buf b(2);
    REQUIRE(r.read(2, b.out) == AudioReader::ReadState::ok);
    REQUIRE(b.l[0] == 120.0f);
}

TEST_CASE("a seek outside the resident window reloads and reports underrun once") {
    ReaderRegion rg;
    rg.in = 100;
    rg.loop_start = 100;
    rg.loop_end = 140;
    rg.play_count = 0;
    AudioReader r(src(1000), rg);
    r.set_ring_capacity(256);
    REQUIRE(r.prime());
    r.set_position(700);        // outside: the ring holds nothing for this
    Buf b(4);
    REQUIRE(r.read(4, b.out) == AudioReader::ReadState::underrun);
    REQUIRE(b.l[0] == 0.0f);    // silence, not stale material
    REQUIRE(r.prime());
    REQUIRE(r.read(4, b.out) == AudioReader::ReadState::ok);
    REQUIRE(b.l[0] == 700.0f);
}

TEST_CASE("moving a loop handle while playing re-evaluates residency") {
    // The user drags a handle in the inspector mid-show. The spec requires the
    // reader to re-evaluate; without this it keeps looping the old region and
    // the edit appears to do nothing.
    ReaderRegion rg;
    rg.in = 0;
    rg.loop_start = 0;
    rg.loop_end = 40;
    rg.play_count = 0;
    AudioReader r(src(100000), rg);
    r.set_ring_capacity(256);
    REQUIRE(r.prime());
    REQUIRE(r.resident());

    ReaderRegion wide = rg;
    wide.loop_end = 90000;          // now far larger than the ring
    r.set_region(wide);
    REQUIRE_FALSE(r.resident());
    REQUIRE(r.prime());
    Buf b(4);
    REQUIRE(r.read(4, b.out) == AudioReader::ReadState::ok);
}

TEST_CASE("an unprimed reader refuses to pretend it is playing") {
    // The distinction the bench got wrong in s116. An unprimed reader must not
    // answer ok with silence, which would read as a cue playing nothing. It says
    // underrun, and the clock's contract is that it never gets asked: a voice
    // enters the clock only once primed, so underrun in the log always means
    // "ran dry while playing".
    ReaderRegion rg;
    AudioReader r(src(1000), rg);
    r.set_ring_capacity(64);
    REQUIRE_FALSE(r.primed());
    Buf b(4);
    REQUIRE(r.read(4, b.out) == AudioReader::ReadState::underrun);
    REQUIRE(b.l[0] == 0.0f);
    REQUIRE_FALSE(r.primed());
}

TEST_CASE("a cue with a lead-in does not run dry at its first wrap") {
    // The defect this covers, measured in the product before it was understood:
    // priming happens with the head at the in point, so a region that would fit
    // the ring is primed as streaming, and the window then slides forward with
    // the playhead until the region's first sample has fallen out of it. The
    // wrap finds nothing to read: one block of silence, once per cue, at the
    // first seam and nowhere else.
    //
    // The layout matters. Lead-in plus region has to exceed the ring, or
    // priming alone leaves the whole region in the window and the wrap is
    // served whatever refill does -- a test on those numbers passes with the
    // defect in place.
    ReaderRegion rg;
    rg.in = 0;
    rg.loop_start = 200;
    rg.loop_end = 400;          // 200 frames: fits the 256 ring
    rg.play_count = 0;
    AudioReader r(src(2000), rg);
    r.set_ring_capacity(256);   // lead-in + region = 400, over the ring
    REQUIRE(r.prime());
    REQUIRE_FALSE(r.resident());    // primed outside the region
    REQUIRE(r.region_fits_ring());

    // The prefetch thread runs alongside the clock, so the reads are
    // interleaved with refills rather than followed by them.
    Buf b(50);
    for (int i = 0; i < 7; ++i) {          // 350 frames: past the lead-in, deep
        REQUIRE(r.read(50, b.out) == AudioReader::ReadState::ok);
        while (r.needs_refill() && r.refill() > 0) {}
    }
    REQUIRE(r.position() == 350);
    REQUIRE(r.holds_whole_region());

    REQUIRE(r.read(50, b.out) == AudioReader::ReadState::ok);   // 350..400
    REQUIRE(b.l[0] == 350.0f);
    // And now the wrap, inside the next block: the region's first sample, not
    // zeros.
    REQUIRE(r.read(50, b.out) == AudioReader::ReadState::ok);
    REQUIRE(b.l[0] == 200.0f);
    REQUIRE(b.l[49] == 249.0f);
    REQUIRE(r.loops_done() == 1);
}

TEST_CASE("the window is not dragged past a region it will wrap back to") {
    ReaderRegion rg;
    rg.in = 0;
    rg.loop_start = 200;
    rg.loop_end = 400;
    rg.play_count = 0;
    AudioReader r(src(2000), rg);
    r.set_ring_capacity(256);
    REQUIRE(r.prime());
    Buf b(50);
    for (int i = 0; i < 7; ++i) {
        r.read(50, b.out);
        while (r.needs_refill() && r.refill() > 0) {}
    }
    // The playhead is at 350 and the ring holds 256 frames, so left alone the
    // window would sit at [350, 606) -- material the wrap has to give back,
    // with the region's start already forgotten.
    REQUIRE(r.ring_first() <= 200);
    REQUIRE(r.ring_first() + static_cast<std::int64_t>(r.ring_fill()) >= 400);
    // And it stops asking for more, or it would be picked as the neediest
    // reader for ever and starve the readers that do need the disk.
    REQUIRE_FALSE(r.needs_refill());
}

TEST_CASE("devamping releases the window and lets the reader walk out") {
    ReaderRegion rg;
    rg.in = 100;
    rg.loop_start = 100;
    rg.loop_end = 200;
    rg.play_count = 0;
    AudioReader r(src(1000), rg);
    r.set_ring_capacity(256);
    REQUIRE(r.prime());
    Buf b(100);
    r.read(100, b.out);
    r.devamp();
    REQUIRE_FALSE(r.region_fits_ring());   // the clamp is gone with the vamp
    while (r.needs_refill() && r.refill() > 0) {}
    REQUIRE(r.read(100, b.out) == AudioReader::ReadState::ok);
    REQUIRE(b.l[0] == 200.0f);             // past the region, not back into it
}

TEST_CASE("a resident reader rejoins the prefetch when its turns run out") {
    // Measured as one dry block per cue, at the moment each finished its last
    // turn: residency is set once at prime and was never given back, so the
    // pool never refilled the reader, and the walk out of the region found a
    // window that stops exactly at the region's end.
    ReaderRegion rg;
    rg.in = 0;
    rg.loop_start = 0;
    rg.loop_end = 256;          // region == ring: no room past it
    rg.loop_count = 3;
    rg.play_count = 0;
    AudioReader r(src(2000), rg);
    r.set_ring_capacity(256);
    REQUIRE(r.prime());
    REQUIRE(r.resident());
    REQUIRE_FALSE(r.needs_refill());

    Buf b(256);
    // Two whole turns; the third is the last, and looping() gives up before it.
    for (int i = 0; i < 3; ++i) REQUIRE(r.read(256, b.out) == AudioReader::ReadState::ok);
    REQUIRE(r.needs_refill());
    while (r.needs_refill() && r.refill() > 0) {}

    // And the way out reads the file past the region rather than silence.
    REQUIRE(r.read(256, b.out) == AudioReader::ReadState::ok);
    REQUIRE(b.l[0] == 256.0f);
}

TEST_CASE("a region larger than the ring wraps without running dry") {
    // Measured in the product: a region that does not fit the ring is not
    // resident, its window only ever moves forward, and every wrap finds
    // nothing to read -- one dry block per turn, for ever. Enlarging the ring
    // only moves the boundary (11,5 MB per cue at the 30 s cap); what removes
    // the seam is keeping the head of the region aside, so the wrap is served
    // from RAM while the window seeks back to it.
    ReaderRegion rg;
    rg.in = 0;
    rg.loop_start = 0;
    rg.loop_end = 1000;         // four times the ring
    rg.play_count = 0;
    AudioReader r(src(5000), rg);
    r.set_ring_capacity(256);
    REQUIRE(r.prime());
    REQUIRE_FALSE(r.resident());
    REQUIRE_FALSE(r.region_fits_ring());

    Buf b(50);
    for (int i = 0; i < 20; ++i) {          // 1000 frames: up to the wrap
        REQUIRE(r.read(50, b.out) == AudioReader::ReadState::ok);
        while (r.needs_refill() && r.refill() > 0) {}
    }
    REQUIRE(r.position() == 1000);

    // The wrap itself, with the prefetch thread not yet back.
    REQUIRE(r.read(50, b.out) == AudioReader::ReadState::ok);
    REQUIRE(b.l[0] == 0.0f);
    REQUIRE(b.l[49] == 49.0f);
    REQUIRE(r.loops_done() == 1);

    // And it keeps going, across the join between what was held aside and what
    // the window brings back.
    for (int i = 1; i < 8; ++i) {
        while (r.needs_refill() && r.refill() > 0) {}
        REQUIRE(r.read(50, b.out) == AudioReader::ReadState::ok);
        REQUIRE(b.l[0] == static_cast<float>(i * 50));
    }
}

TEST_CASE("the slack of a streaming loop is not read off the end of its region") {
    // The same exclusion the file end already gets, for the same reason. Nearing
    // the loop end the window holds less and less ahead because the region ends
    // there, not because anything arrived late -- and what comes next is the
    // head, which is in RAM. Measured in the product before this: a 35 s region
    // that never ran dry reported 13,3 ms of worst slack, and the moment it
    // named was the last block before the seam.
    ReaderRegion rg;
    rg.in = 0;
    rg.loop_start = 0;
    rg.loop_end = 24000;
    rg.play_count = 0;
    AudioReader r(src(90000), rg);
    r.set_ring_capacity(4096);          // region is six rings: it streams
    REQUIRE(r.prime());
    REQUIRE_FALSE(r.resident());

    Buf b(256);
    for (int i = 0; i < 100; ++i) {     // past the wrap
        while (r.needs_refill() && r.refill() > 0) {}
        REQUIRE(r.read(256, b.out) == AudioReader::ReadState::ok);
    }
    REQUIRE(r.loops_done() == 1);
    REQUIRE(r.slack_measured());
    // The window is refilled between every read here, so nothing ever arrived
    // late. What is left is the head being consumed for the one read between
    // the wrap and the refill that follows it, and that is a real margin.
    INFO("worst slack " << r.min_slack() << " frames at read " << r.min_slack_read());
    REQUIRE(r.min_slack() >= 512);
}
