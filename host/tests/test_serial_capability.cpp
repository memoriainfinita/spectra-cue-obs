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

// Two paths the capability accepts on the system the tests run on.
#ifdef _WIN32
static const std::string kPort = "COM3", kOtherPort = "COM4";
#else
static const std::string kPort = "/dev/cu.a", kOtherPort = "/dev/cu.b";
#endif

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

    REQUIRE(cap.call(serial_call("open", {{"path", kPort}})).ok);
    REQUIRE(st.opens.size() == 1);
    REQUIRE(st.opens[0].path == kPort);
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

    REQUIRE(cap.call(serial_call("open", {{"path", kPort},
                                          {"baud", 115200},
                                          {"data_bits", 7},
                                          {"parity", "even"},
                                          {"stop_bits", 2},
                                          {"flow", "hardware"}})).ok);
    REQUIRE(st.opens[0].path == kPort);
    REQUIRE(st.opens[0].cfg.baud == 115200);
    REQUIRE(st.opens[0].cfg.data_bits == 7);
    REQUIRE(st.opens[0].cfg.parity == "even");
    REQUIRE(st.opens[0].cfg.stop_bits == 2);
    REQUIRE(st.opens[0].cfg.flow == "hardware");
}

TEST_CASE("a path that is not a serial port is refused before it reaches the OS") {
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

TEST_CASE("a COM port path is normalised on the way in") {
    std::string out;
    REQUIRE(valid_com_path("com7", out));
    REQUIRE(out == "COM7");
    for (const char* bad : {"PhysicalDrive0", "COM", "COM3x", "", "..\\PhysicalDrive0"})
        REQUIRE_FALSE(valid_com_path(bad, out));
}

TEST_CASE("a macOS port path is a callout device and nothing else") {
    std::string out;
    REQUIRE(valid_cu_path("/dev/cu.usbserial-A10K", out));
    REQUIRE(out == "/dev/cu.usbserial-A10K");   // case kept
    for (const char* bad : {"", "COM3", "/dev/cu.", "/dev/tty.usbserial", "/dev/disk0",
                            "/dev/cu./../disk0", "cu.usbserial", "/dev/cu.a b", "/dev/cu.a\n"})
        REQUIRE_FALSE(valid_cu_path(bad, out));
    REQUIRE_FALSE(valid_cu_path("/dev/cu." + std::string(300, 'a'), out));
}

TEST_CASE("port parameters outside their sets are refused") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});

    REQUIRE(cap.call(serial_call("open", {{"path", kPort}, {"baud", 0}})).error ==
            std::string(kErrBadArgs));
    REQUIRE(cap.call(serial_call("open", {{"path", kPort}, {"data_bits", 9}})).error ==
            std::string(kErrBadArgs));
    REQUIRE(cap.call(serial_call("open", {{"path", kPort}, {"parity", "mark"}})).error ==
            std::string(kErrBadArgs));
    REQUIRE(cap.call(serial_call("open", {{"path", kPort}, {"stop_bits", 3}})).error ==
            std::string(kErrBadArgs));
    REQUIRE(cap.call(serial_call("open", {{"path", kPort}, {"flow", "xon"}})).error ==
            std::string(kErrBadArgs));
    REQUIRE(cap.call(serial_call("open", {{"path", kPort}}, "")).error ==
            std::string(kErrBadArgs));
    REQUIRE(st.opens.empty());
}

TEST_CASE("a second owner of the same port is told busy instead of racing the driver") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(serial_call("open", {{"path", kPort}}, "p#1", "cli1")).ok);

    // A different panel, and a different plugin, are both the normal case: the
    // port is exclusive to the machine, not to the owner.
    auto other = serial_call("open", {{"path", kPort}}, "q#1", "cli2");
    other.plugin = "q";
    REQUIRE(cap.call(other).error == std::string(kErrBusy));
    REQUIRE(st.opens.size() == 1);
}

#ifdef _WIN32
TEST_CASE("the same port spelled in another case is still the same port") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(serial_call("open", {{"path", kPort}}, "p#1", "cli1")).ok);

    // Windows does not care about the case and neither can the exclusivity
    // check, or two plugins end up holding one device.
    auto other = serial_call("open", {{"path", "com3"}}, "q#1", "cli2");
    other.plugin = "q";
    REQUIRE(cap.call(other).error == std::string(kErrBusy));
}
#endif

TEST_CASE("a ref that is already open cannot be reopened") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(serial_call("open", {{"path", kPort}}, "p#1")).ok);
    REQUIRE(cap.call(serial_call("open", {{"path", kOtherPort}}, "p#1")).error ==
            std::string(kErrBadArgs));
}

TEST_CASE("the port is registered before it is opened so an instant failure is not lost") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    std::vector<nlohmann::json> pushed;
    SerialCapability cap(&factory, [&pushed](const std::string&, const nlohmann::json& p) {
        pushed.push_back(p);
    });
    REQUIRE(cap.call(serial_call("open", {{"path", kPort}})).ok);

    // Firing from inside open() is what a port that fails instantly does. If
    // registration happened afterwards the event would land in a table that does
    // not know this ref yet and be dropped as "not alive".
    st.fire(0, SerialEvent{SerialEvent::Kind::closed, {}, "denied"});
    REQUIRE(pushed.size() == 1);
}

TEST_CASE("the three things a port does all arrive on the ref that opened it") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    std::vector<nlohmann::json> pushed;
    SerialCapability cap(&factory, [&pushed](const std::string&, const nlohmann::json& p) {
        pushed.push_back(p);
    });
    REQUIRE(cap.call(serial_call("open", {{"path", kPort}})).ok);

    st.fire(0, SerialEvent{SerialEvent::Kind::open, {}, ""});
    st.fire(0, SerialEvent{SerialEvent::Kind::data, {65, 66}, ""});
    st.fire(0, SerialEvent{SerialEvent::Kind::closed, {}, "denied"});

    REQUIRE(pushed.size() == 3);
    REQUIRE(pushed[0]["capability"] == "serial");
    REQUIRE(pushed[0]["ref"] == "p#1");
    REQUIRE(pushed[0]["plugin"] == "p");
    REQUIRE(pushed[0]["payload"]["event"] == "open");
    REQUIRE(pushed[1]["payload"]["event"] == "data");
    REQUIRE(pushed[1]["payload"]["data"] == nlohmann::json::array({65, 66}));
    REQUIRE(pushed[2]["payload"]["event"] == "closed");
    REQUIRE(pushed[2]["payload"]["error"] == "denied");
}

TEST_CASE("a panel leaving drops its ports and silences them") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    int pushes = 0;
    SerialCapability cap(&factory,
                         [&pushes](const std::string&, const nlohmann::json&) { ++pushes; });
    REQUIRE(cap.call(serial_call("open", {{"path", kPort}}, "p#1", "cli1")).ok);

    cap.release("cli1", "");
    st.fire(0, SerialEvent{SerialEvent::Kind::data, {1}, ""});
    REQUIRE(pushes == 0);
}

TEST_CASE("disabling a plugin closes its ports on every panel at once") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    int pushes = 0;
    SerialCapability cap(&factory,
                         [&pushes](const std::string&, const nlohmann::json&) { ++pushes; });
    REQUIRE(cap.call(serial_call("open", {{"path", kPort}}, "p#1", "cli1")).ok);
    REQUIRE(cap.call(serial_call("open", {{"path", kOtherPort}}, "p#2", "cli2")).ok);

    // The empty client axis is what reload_plugin and disable_plugin use.
    cap.release("", "p");
    st.fire(0, SerialEvent{SerialEvent::Kind::data, {1}, ""});
    st.fire(1, SerialEvent{SerialEvent::Kind::data, {2}, ""});
    REQUIRE(pushes == 0);
}

TEST_CASE("closing one port leaves the other panel's port alive") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    std::vector<std::string> clients;
    SerialCapability cap(&factory, [&clients](const std::string& c, const nlohmann::json&) {
        clients.push_back(c);
    });
    REQUIRE(cap.call(serial_call("open", {{"path", kPort}}, "p#1", "cli1")).ok);
    REQUIRE(cap.call(serial_call("open", {{"path", kOtherPort}}, "p#1", "cli2")).ok);

    cap.close_ref("cli1", "p", "p#1");
    st.fire(0, SerialEvent{SerialEvent::Kind::data, {1}, ""});
    st.fire(1, SerialEvent{SerialEvent::Kind::data, {2}, ""});
    REQUIRE(clients == std::vector<std::string>{"cli2"});
}

TEST_CASE("a closed port frees its path for the next owner") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(serial_call("open", {{"path", kPort}}, "p#1")).ok);
    cap.close_ref("cli1", "p", "p#1");
    REQUIRE(cap.call(serial_call("open", {{"path", kPort}}, "p#2")).ok);
}

TEST_CASE("a port that failed to open stops claiming its path") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(serial_call("open", {{"path", kPort}}, "p#1", "cli1")).ok);
    // The device was never taken and the port said so. The ref stays for its
    // owner to close; the device does not.
    st.fire(0, SerialEvent{SerialEvent::Kind::closed, {}, "busy"});

    auto other = serial_call("open", {{"path", kPort}}, "q#1", "cli2");
    other.plugin = "q";
    REQUIRE(cap.call(other).ok);
}

TEST_CASE("writing after the port announced itself reaches the seam") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    std::vector<nlohmann::json> events;
    SerialCapability cap(&factory, [&](const std::string&, const nlohmann::json& e) {
        events.push_back(e);
    });
    REQUIRE(cap.call(serial_call("open", {{"path", kPort}})).ok);
    st.fire(0, SerialEvent{SerialEvent::Kind::open, {}, ""});
    // The open announced itself through the same sink; what is counted below is
    // the write's answer alone.
    events.clear();

    REQUIRE(cap.call(serial_call("write", {{"ref", "p#1"}, {"data", {1, 2, 3}}}, "")).ok);
    REQUIRE(st.writes.size() == 1);
    REQUIRE(st.writes[0] == std::vector<unsigned char>{1, 2, 3});
    // The ok above only means the bytes were taken. What reached the wire is
    // the event, and it names how many.
    REQUIRE(events.size() == 1);
    REQUIRE(events[0]["capability"] == "serial");
    REQUIRE(events[0]["ref"] == "p#1");
    REQUIRE(events[0]["payload"]["written"] == 3);
}

TEST_CASE("a write still on the wire does not hold up the next call") {
    FakeSerialState st;
    st.defer_writes = true;
    FakeSerialPortFactory factory(&st);
    std::vector<nlohmann::json> events;
    SerialCapability cap(&factory, [&](const std::string&, const nlohmann::json& e) {
        events.push_back(e);
    });
    REQUIRE(cap.call(serial_call("open", {{"path", kPort}})).ok);
    st.fire(0, SerialEvent{SerialEvent::Kind::open, {}, ""});
    // The open announced itself through the same sink; what is counted below is
    // the write's answer alone.
    events.clear();

    // This is the shape of the freeze this replaced: a 2011 ms write held the
    // Qt thread and a request issued inside it took 1810 ms (s102, s103).
    REQUIRE(cap.call(serial_call("write", {{"ref", "p#1"}, {"data", {1, 2, 3}}}, "")).ok);
    REQUIRE(st.pending.size() == 1);
    REQUIRE(events.empty());

    REQUIRE(cap.call(serial_call("list", nlohmann::json::object(), "")).ok);

    st.complete(0, true);
    REQUIRE(events.size() == 1);
    REQUIRE(events[0]["payload"]["written"] == 3);
}

TEST_CASE("writes reach the wire in the order they were handed over") {
    FakeSerialState st;
    st.defer_writes = true;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(serial_call("open", {{"path", kPort}})).ok);
    st.fire(0, SerialEvent{SerialEvent::Kind::open, {}, ""});

    REQUIRE(cap.call(serial_call("write", {{"ref", "p#1"}, {"data", {1}}}, "")).ok);
    REQUIRE(cap.call(serial_call("write", {{"ref", "p#1"}, {"data", {2}}}, "")).ok);
    REQUIRE(st.pending.size() == 2);
    REQUIRE(st.pending[0].data == std::vector<unsigned char>{1});
    REQUIRE(st.pending[1].data == std::vector<unsigned char>{2});
}

TEST_CASE("writing before the open event says closed rather than pretending") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(serial_call("open", {{"path", kPort}})).ok);

    // The ref exists; the port is not usable yet. A plugin waits for "open".
    auto r = cap.call(serial_call("write", {{"ref", "p#1"}, {"data", {1}}}, ""));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrClosed));
    REQUIRE(st.writes.empty());
}

TEST_CASE("writing to a ref nobody opened says not_found") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    auto r = cap.call(serial_call("write", {{"ref", "p#9"}, {"data", {1}}}, ""));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrNotFound));
}

TEST_CASE("a device that stopped accepting bytes says timeout and not closed") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    std::vector<nlohmann::json> events;
    SerialCapability cap(&factory, [&](const std::string&, const nlohmann::json& e) {
        events.push_back(e);
    });
    REQUIRE(cap.call(serial_call("open", {{"path", kPort}})).ok);
    st.fire(0, SerialEvent{SerialEvent::Kind::open, {}, ""});
    // The open announced itself through the same sink; what is counted below is
    // the write's answer alone.
    events.clear();
    st.write_error = "timeout";

    // The two are different repairs: timeout means part of the bytes are on the
    // wire and the stream needs resyncing; closed means the port is gone. It
    // arrives on the ref, not as the answer to the call: nothing is known about
    // the wire at the moment the call returns.
    REQUIRE(cap.call(serial_call("write", {{"ref", "p#1"}, {"data", {1}}}, "")).ok);
    REQUIRE(events.size() == 1);
    REQUIRE(events[0]["payload"]["error"] == std::string(kErrTimeout));
    REQUIRE(st.writes.empty());
}

TEST_CASE("a port that went away while open says closed on the next write") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(serial_call("open", {{"path", kPort}})).ok);
    st.fire(0, SerialEvent{SerialEvent::Kind::open, {}, ""});
    // A USB adapter unplugged mid-show: the entry stays until the plugin closes,
    // so the answer is closed rather than not_found.
    st.fire(0, SerialEvent{SerialEvent::Kind::closed, {}, "denied"});

    auto r = cap.call(serial_call("write", {{"ref", "p#1"}, {"data", {1}}}, ""));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrClosed));
}

TEST_CASE("a write above the documented ceiling is refused whole") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(serial_call("open", {{"path", kPort}})).ok);
    st.fire(0, SerialEvent{SerialEvent::Kind::open, {}, ""});

    nlohmann::json big = nlohmann::json::array();
    for (int i = 0; i < 65537; ++i) big.push_back(0);
    auto r = cap.call(serial_call("write", {{"ref", "p#1"}, {"data", big}}, ""));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrTooLarge));
    REQUIRE(st.writes.empty());
}

TEST_CASE("serial write refuses data that is not a byte array") {
    FakeSerialState st;
    FakeSerialPortFactory factory(&st);
    SerialCapability cap(&factory, [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(serial_call("open", {{"path", kPort}})).ok);
    st.fire(0, SerialEvent{SerialEvent::Kind::open, {}, ""});

    REQUIRE(cap.call(serial_call("write", {{"ref", "p#1"}, {"data", "hi"}}, "")).error ==
            std::string(kErrBadArgs));
    REQUIRE(cap.call(serial_call("write", {{"ref", "p#1"}, {"data", {300}}}, "")).error ==
            std::string(kErrBadArgs));
}
