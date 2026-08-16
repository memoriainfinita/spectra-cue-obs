// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstddef>
#include <cstdint>

// Anchor plus accumulated FRAMES at the nominal rate.
//
// Not blocks: the device does not ask for 1024 frames. In shared mode
// writable_frames() is buffer_frames - GetCurrentPadding() and changes on every
// event; in exclusive it is the whole buffer, which comes from the device
// period and is 160 frames on this machine. Stamping from a block count would
// produce a separation that grows with every short block and reads exactly like
// crystal drift -- which is the one figure B1 produces.
//
// Computed in one 64-bit multiply and divide, never accumulated per step:
// accumulating the rounding of each block is another false drift.
inline std::uint64_t stamp_for(std::uint64_t anchor, std::uint64_t frames, int rate) {
    return anchor + frames * 1000000000ULL / static_cast<std::uint64_t>(rate);
}

// Where a produced block goes. The device and OBS are two of these, and the
// point of the round is that they get the same block.
struct BlockSink {
    virtual ~BlockSink() = default;
    virtual void take(const float* samples, std::size_t frames, std::uint64_t ts) = 0;
};

struct BlockSource {
    virtual ~BlockSource() = default;
    virtual void fill(float* out, std::size_t frames) = 0;
};

// Reads one block, stamps it, and hands the SAME samples to both sinks.
//
// The measurement only means something if it is literally the same block: two
// reads of the same reader would diverge at the first seam, and the trace would
// then be comparing two different signals.
inline std::uint64_t produce_one_block(BlockSource& src, float* block, std::size_t frames,
                                       std::uint64_t anchor, std::uint64_t& frames_done,
                                       int rate, BlockSink* device, BlockSink* obs) {
    const std::uint64_t ts = stamp_for(anchor, frames_done, rate);
    src.fill(block, frames);
    if (device) device->take(block, frames, ts);
    if (obs) obs->take(block, frames, ts);
    frames_done += frames;
    return ts;
}
