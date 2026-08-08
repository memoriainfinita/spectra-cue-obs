// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/serial_capability.h>

#include "fake_serial_port.h"

using namespace spectra::host;

namespace {
CapabilityCall serial_call(const std::string& method, nlohmann::json args,
                           const std::string& ref = "p#1",
                           const std::string& client = "cli1") {
    CapabilityCall c;
    c.client = client;
    c.plugin = "p";
    c.capability = "serial";
    c.method = method;
    c.ref = ref;
    c.args = std::move(args);
    return c;
}
}  // namespace

TEST_CASE("serial list comes from the seam because the capability cannot link Win32") {
    FakeSerialState st;
    st.ports = {{"COM3", "Test port (COM3)"}, {"COM7", "COM7"}};
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    auto r = cap.call(serial_call("list", nlohmann::json::object(), ""));
    REQUIRE(r.ok);
    REQUIRE(r.result["ports"].size() == 2);
    REQUIRE(r.result["ports"][0]["path"] == "COM3");
    REQUIRE(r.result["ports"][0]["name"] == "Test port (COM3)");
    REQUIRE(r.result["ports"][1]["name"] == "COM7");
}

TEST_CASE("serial refuses a method it does not have") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(serial_call("flush", nlohmann::json::object())).error ==
            std::string(kErrUnknownMethod));
}

TEST_CASE("serial does not implement close because the registry intercepts it") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    // CapabilityRegistry::dispatch routes "close" to close_ref before any
    // capability code runs, so handling it here would be dead code.
    REQUIRE(cap.call(serial_call("close", nlohmann::json::object())).error ==
            std::string(kErrUnknownMethod));
}
