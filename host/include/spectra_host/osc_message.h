// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <optional>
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

// Read the leading OSC-string (address) from a datagram. Nothing if it is empty
// or does not start with '/'. Args are not decoded here (v1 dispatch matches on
// address); the decoder can be extended when a continuous OSC action needs them.
std::optional<std::string> decode_address(const std::vector<std::byte>& datagram);

}  // namespace osc_message
}  // namespace spectra::host
