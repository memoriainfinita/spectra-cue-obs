// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/audio_cue.h>
#include <spectra_host/bus_manager.h>
#include <spectra_host/media_playback.h>
#include "fake_obs_backend.h"

#include <filesystem>
#include <fstream>
#include <memory>

using namespace spectra;
using namespace spectra::host;

TEST_CASE("audio cue uses whichever playback its factory returns") {
    // The cue must not know which playback it got: the factory decides, once,
    // at startup.
    FakeObsBackend obs;
    ChannelPool pool{50, 55};
    spectra::EventBus events;
    BusManager buses{obs, pool, events, MonitoringType::none};
    spectra::Show show;
    show.buses.push_back(spectra::Bus::main());
    buses.reconcile(show);

    auto path = std::filesystem::temp_directory_path() / "spectra-audio-factory.wav";
    std::ofstream(path.string(), std::ios::binary) << "RIFF";

    int built = 0;
    AudioCueType type(obs, buses, [&]() -> std::unique_ptr<Playback> {
        ++built;
        return std::make_unique<MediaPlayback>(obs);
    });
    Cue c = Cue::make("1", "audio");
    c.target = path.string();
    auto inst = type.create_instance(c, spectra::CueTypeCallbacks{});
    REQUIRE(inst != nullptr);
    REQUIRE(built == 1);
    REQUIRE(inst->start());
}
