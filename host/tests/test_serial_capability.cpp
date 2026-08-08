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

TEST_CASE("opening hands the seam the path and the defaults a plugin omitted") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}})).ok);
    REQUIRE(st.opens.size() == 1);
    REQUIRE(st.opens[0].path == "COM3");
    REQUIRE(st.opens[0].cfg.baud == 9600);
    REQUIRE(st.opens[0].cfg.data_bits == 8);
    REQUIRE(st.opens[0].cfg.parity == "none");
    REQUIRE(st.opens[0].cfg.stop_bits == 1);
    REQUIRE(st.opens[0].cfg.flow == "none");
}

TEST_CASE("every port parameter reaches the seam as given") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(serial_call("open", {{"path", "com7"},
                                          {"baud", 115200},
                                          {"data_bits", 7},
                                          {"parity", "even"},
                                          {"stop_bits", 2},
                                          {"flow", "hardware"}})).ok);
    REQUIRE(st.opens[0].path == "COM7");   // normalised on the way in
    REQUIRE(st.opens[0].cfg.baud == 115200);
    REQUIRE(st.opens[0].cfg.data_bits == 7);
    REQUIRE(st.opens[0].cfg.parity == "even");
    REQUIRE(st.opens[0].cfg.stop_bits == 2);
    REQUIRE(st.opens[0].cfg.flow == "hardware");
}

TEST_CASE("a path that is not a COM port is refused before it reaches the OS") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    // The \\.\ namespace holds more than serial ports, and a capability called
    // serial has no business reaching a raw disk through a typo.
    for (const char* bad : {"PhysicalDrive0", "COM", "COM3x", "", "..\\PhysicalDrive0"})
        REQUIRE(cap.call(serial_call("open", {{"path", bad}})).error ==
                std::string(kErrBadArgs));
    REQUIRE(st.opens.empty());
}

TEST_CASE("port parameters outside their sets are refused") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}, {"baud", 0}})).error ==
            std::string(kErrBadArgs));
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}, {"data_bits", 9}})).error ==
            std::string(kErrBadArgs));
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}, {"parity", "mark"}})).error ==
            std::string(kErrBadArgs));
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}, {"stop_bits", 3}})).error ==
            std::string(kErrBadArgs));
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}, {"flow", "xon"}})).error ==
            std::string(kErrBadArgs));
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}}, "")).error ==
            std::string(kErrBadArgs));
    REQUIRE(st.opens.empty());
}

TEST_CASE("a second owner of the same port is told busy instead of racing the driver") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}}, "p#1", "cli1")).ok);

    // A different panel, and a different plugin, are both the normal case: the
    // port is exclusive to the machine, not to the owner.
    auto other = serial_call("open", {{"path", "COM3"}}, "q#1", "cli2");
    other.plugin = "q";
    REQUIRE(cap.call(other).error == std::string(kErrBusy));
    REQUIRE(st.opens.size() == 1);
}

TEST_CASE("the same port spelled in another case is still the same port") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}}, "p#1", "cli1")).ok);

    // Windows does not care about the case and neither can the exclusivity
    // check, or two plugins end up holding one device.
    auto other = serial_call("open", {{"path", "com3"}}, "q#1", "cli2");
    other.plugin = "q";
    REQUIRE(cap.call(other).error == std::string(kErrBusy));
}

TEST_CASE("a ref that is already open cannot be reopened") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}}, "p#1")).ok);
    REQUIRE(cap.call(serial_call("open", {{"path", "COM4"}}, "p#1")).error ==
            std::string(kErrBadArgs));
}

TEST_CASE("the port is registered before it is opened so an instant failure is not lost") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    std::vector<nlohmann::json> pushed;
    SerialCapability cap(&factory, [&pushed](const std::string&, const nlohmann::json& p) {
        pushed.push_back(p);
    });
    REQUIRE(cap.call(serial_call("open", {{"path", "COM3"}})).ok);

    // Firing from inside open() is what a port that fails instantly does. If
    // registration happened afterwards the event would land in a table that does
    // not know this ref yet and be dropped as "not alive".
    st.fire(0, SerialEvent{SerialEvent::Kind::closed, {}, "denied"});
    REQUIRE(pushed.size() == 1);
}
