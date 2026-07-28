// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace spectra::host {

// One typed OSC argument. `type` is the OSC type-tag char: 'i','f','s','T','F'.
// T/F carry no value.
struct OscArg {
    char type{'i'};
    std::int32_t i{0};
    float f{0.0f};
    std::string s;
};
using OscArgs = std::vector<OscArg>;

namespace osc_message {

// Map the panel's [{type,value},...] param form to typed args. An 'f' whose JSON
// value is integral is still taken as float32 (the type-tag decides, not JSON).
OscArgs parse_args(const nlohmann::json& args_json);

// Encode an OSC 1.0 message: padded address, ',' type-tag string, then payloads.
std::vector<std::byte> encode(const std::string& address, const OscArgs& args);

}  // namespace osc_message
}  // namespace spectra::host
