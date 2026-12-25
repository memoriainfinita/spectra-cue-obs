// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>
#include <spectra/events.h>
#include <spectra/show.h>
#include <spectra_host/channel_pool.h>
#include <spectra_host/obs_backend.h>

namespace spectra { class Engine; }

namespace spectra::host {

// Reconciles the show's bus list against live source-buses.
// Commands only see Show&, so on show_loaded/show_edited this diffs and
// creates/destroys source-buses, acquires/releases their pool channels and
// applies persisted state. Runs on the engine thread (EventBus listeners fire
// there; the native level callback re-enters through the poster).
class BusManager {
public:
    using Poster = std::function<void(std::function<void(spectra::Engine&)>)>;

    BusManager(ObsBackend& obs, ChannelPool& pool, spectra::EventBus& bus,
               MonitoringType default_monitoring);
    ~BusManager();
    BusManager(const BusManager&) = delete;
    BusManager& operator=(const BusManager&) = delete;

    void set_poster(Poster p) { poster_ = std::move(p); }
    void set_warn(std::function<void(const std::string&)> w) { warn_ = std::move(w); }

    // Re-applies routing to the live buses whose show routing names no monitoring.
    void set_default_monitoring(MonitoringType m);
    void reconcile(const spectra::Show& show);
    // The buses are public sources, so they belong to the OBS scene collection,
    // and OBS shuts itself down if one outlives a collection being cleared.
    // suspend() keeps their levels in the show and lets go of them; resume()
    // creates them again in the new collection. No live cue may be using one.
    void suspend(spectra::Show& show);
    void resume(const spectra::Show& show);
    // Bus handle for a cue about to start. Unknown id falls back to the main
    // bus with a warning; never breaks a cue by itself (spec §5).
    SourceHandle resolve(const std::string& bus_id);
    bool set_level(const std::string& bus_id, std::optional<double> volume,
                   std::optional<bool> mute,
                   std::optional<double> balance = std::nullopt);
    // Read native volume/mute/balance/tracks/monitoring back into the show (at save).
    void sync_native_to_show(spectra::Show& show);
    // Current native levels for the snapshot: {bus_id: {volume, mute, balance}}.
    nlohmann::json live_levels();

private:
    struct LiveBus {
        SourceHandle handle{};
        int channel{-1};
        nlohmann::json applied_routing;
        std::string applied_name;
    };

    void on_native_level(const std::string& bus_id, float volume, bool mute);
    void apply_routing(SourceHandle h, const nlohmann::json& routing);
    void teardown(LiveBus& lb);

    ObsBackend& obs_;
    ChannelPool& pool_;
    spectra::EventBus& bus_;
    MonitoringType default_monitoring_;   // for buses whose routing names none
    Poster poster_;
    std::function<void(const std::string&)> warn_ = [](const std::string&) {};
    std::map<std::string, LiveBus> live_;
    bool applying_{false};
    bool suspended_{false};
    std::uint64_t subscription_{0};
};

}  // namespace spectra::host
