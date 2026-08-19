// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <spectra_host/bus_sink.h>

#include <vector>

namespace spectra::host {

class FakeBusSink : public BusSink {
public:
    struct Block {
        std::vector<float> left, right;
        std::uint64_t ts{0};
    };
    void emit_block(const float* const* data, std::size_t frames,
                    std::uint64_t timestamp_ns) override {
        Block b;
        b.left.assign(data[0], data[0] + frames);
        b.right.assign(data[1], data[1] + frames);
        b.ts = timestamp_ns;
        blocks.push_back(std::move(b));
    }
    std::vector<Block> blocks;
};

}   // namespace spectra::host
