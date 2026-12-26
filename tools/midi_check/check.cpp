// SPDX-License-Identifier: GPL-3.0
// Checks the MIDI output against real CoreMIDI ports, with no device and no
// setting changed: a second process plays the devices, as virtual ports.
#include <CoreFoundation/CoreFoundation.h>
#include <CoreMIDI/CoreMIDI.h>
#include <unistd.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include "real_midi_sender.h"

using spectra::host::RealMidiSender;

namespace {

int fails = 0;
void check(const char* what, bool ok) {
    std::printf("%s %s\n", ok ? "OK  " : "FAIL", what);
    if (!ok) ++fails;
}

// --- the process that plays the devices: "+name", "-name" and "?name", which
// answers how many messages that port received since the last question.
std::map<std::string, std::atomic<int>> received;
void on_midi(const MIDIPacketList* list, void* ref, void*) {
    *static_cast<std::atomic<int>*>(ref) += static_cast<int>(list->numPackets);
}
int devices() {
    MIDIClientRef client{};
    MIDIClientCreate(CFSTR("spectra midi_check"), nullptr, nullptr, &client);
    std::map<std::string, MIDIEndpointRef> ports;
    char line[256];
    while (std::fgets(line, sizeof(line), stdin)) {
        line[std::strcspn(line, "\n")] = 0;
        const std::string name = line + 1;
        int answer = 0;
        if (line[0] == '+') {
            CFStringRef s = CFStringCreateWithCString(nullptr, name.c_str(), kCFStringEncodingUTF8);
            answer = MIDIDestinationCreate(client, s, on_midi, &received[name], &ports[name]);
            CFRelease(s);
        } else if (line[0] == '-') {
            answer = MIDIEndpointDispose(ports[name]);
        } else {
            answer = received[name].exchange(0);
        }
        std::printf("%d\n", answer);
        std::fflush(stdout);
    }
    return 0;
}

struct Devices {
    FILE* to{};
    FILE* from{};
    explicit Devices(const char* self) {
        int in[2], out[2];
        if (pipe(in) != 0 || pipe(out) != 0) std::exit(2);
        if (fork() == 0) {
            dup2(in[0], 0);
            dup2(out[1], 1);
            for (int fd : {in[0], in[1], out[0], out[1]}) close(fd);
            execl(self, self, "devices", nullptr);
            _exit(2);
        }
        close(in[0]);
        close(out[1]);
        to = fdopen(in[1], "w");
        from = fdopen(out[0], "r");
    }
    int ask(const std::string& what) {
        std::fprintf(to, "%s\n", what.c_str());
        std::fflush(to);
        char line[32];
        return std::fgets(line, sizeof(line), from) ? std::atoi(line) : -1;
    }
};

void settle(double seconds) { CFRunLoopRunInMode(kCFRunLoopDefaultMode, seconds, false); }

const std::vector<std::byte> kNote{std::byte{0x90}, std::byte{60}, std::byte{127}};

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "devices") return devices();
    Devices dev(argv[0]);
    RealMidiSender midi;
    midi.rescan();
    const auto arrives = [&](const char* id, const std::string& port) {
        const bool sent = midi.send(id, kNote);
        settle(0.2);
        return sent && dev.ask("?" + port) == 1;
    };
    midi.set_destinations({{"a", "A", "Check Bus 1"}});

    dev.ask("+Check Bus 2");
    settle(0.3);
    midi.rescan();
    check("bus 2 does not stand in for bus 1", !midi.send("a", kNote));
    dev.ask("+Check Bus 1");
    settle(0.3);
    check("a port that appears is noticed", midi.rescan());
    check("and receives", arrives("a", "Check Bus 1"));

    // Out and back in between two looks: the number of ports never changed.
    dev.ask("-Check Bus 1");
    dev.ask("+Check Bus 1");
    settle(0.3);
    check("a quick replug is noticed", midi.rescan());
    check("and it receives again", arrives("a", "Check Bus 1"));
    int again = 0;
    for (int i = 0; i < 5; ++i) {
        settle(0.1);
        again += midi.rescan();
    }
    check("with nothing plugged, nothing is reopened", again == 0);

    // The timer rescans on one thread while the engine sends on another. Built
    // with the thread sanitizer, which fails the run on its own.
    std::atomic<bool> done{false};
    std::thread engine([&] { while (!done) midi.send("a", kNote); });
    for (int i = 0; i < 10; ++i) {
        dev.ask(i % 2 ? "-Check Extra" : "+Check Extra");
        settle(0.05);
        midi.rescan();
    }
    done = true;
    engine.join();
    std::printf(fails ? "%d failed\n" : "all passed\n", fails);
    return fails ? 1 : 0;
}
