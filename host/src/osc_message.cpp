// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/osc_message.h>

#include <cstring>

namespace spectra::host::osc_message {

namespace {
void put_bytes(std::vector<std::byte>& out, const void* p, std::size_t n) {
    const auto* b = static_cast<const std::byte*>(p);
    out.insert(out.end(), b, b + n);
}
void pad4(std::vector<std::byte>& out) {
    while (out.size() % 4 != 0) out.push_back(std::byte{0});
}
void put_string(std::vector<std::byte>& out, const std::string& s) {
    put_bytes(out, s.data(), s.size());
    out.push_back(std::byte{0});   // terminator
    pad4(out);
}
void put_i32_be(std::vector<std::byte>& out, std::int32_t v) {
    std::uint32_t u = static_cast<std::uint32_t>(v);
    out.push_back(std::byte{static_cast<unsigned char>((u >> 24) & 0xFF)});
    out.push_back(std::byte{static_cast<unsigned char>((u >> 16) & 0xFF)});
    out.push_back(std::byte{static_cast<unsigned char>((u >> 8) & 0xFF)});
    out.push_back(std::byte{static_cast<unsigned char>(u & 0xFF)});
}
void put_f32_be(std::vector<std::byte>& out, float f) {
    std::uint32_t u;
    std::memcpy(&u, &f, 4);
    put_i32_be(out, static_cast<std::int32_t>(u));
}
}  // namespace

OscArgs parse_args(const nlohmann::json& args_json) {
    OscArgs args;
    if (!args_json.is_array()) return args;
    for (const auto& j : args_json) {
        if (!j.is_object() || !j.contains("type")) continue;
        std::string t = j.value("type", std::string());
        if (t.empty()) continue;
        OscArg a;
        a.type = t[0];
        switch (a.type) {
            case 'i': a.i = j.value("value", 0); break;
            case 'f': a.f = j.value("value", 0.0); break;   // integral JSON -> float
            case 's': a.s = j.value("value", std::string()); break;
            case 'T': case 'F': break;                      // no value
            default: continue;                              // unknown type dropped
        }
        args.push_back(std::move(a));
    }
    return args;
}

std::vector<std::byte> encode(const std::string& address, const OscArgs& args) {
    std::vector<std::byte> out;
    put_string(out, address);

    std::string tag = ",";
    for (const auto& a : args) tag.push_back(a.type);
    put_string(out, tag);

    for (const auto& a : args) {
        switch (a.type) {
            case 'i': put_i32_be(out, a.i); break;
            case 'f': put_f32_be(out, a.f); break;
            case 's': put_string(out, a.s); break;
            case 'T': case 'F': break;   // tag-only
            default: break;
        }
    }
    return out;
}

std::optional<std::string> decode_address(const std::vector<std::byte>& datagram) {
    std::string s;
    for (std::byte b : datagram) {
        char c = static_cast<char>(std::to_integer<unsigned char>(b));
        if (c == '\0') break;
        s.push_back(c);
    }
    if (s.empty() || s[0] != '/') return std::nullopt;
    return s;
}

}  // namespace spectra::host::osc_message
