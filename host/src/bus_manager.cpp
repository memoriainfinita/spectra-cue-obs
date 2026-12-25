// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/bus_manager.h>

#include <spectra/engine.h>

namespace spectra::host {

namespace {
const char* mon_name(MonitoringType t) {
    switch (t) {
    case MonitoringType::monitor_only: return "monitor_only";
    case MonitoringType::monitor_and_output: return "monitor_and_output";
    case MonitoringType::none: default: return "none";
    }
}
MonitoringType mon_parse(const std::string& s, MonitoringType fallback) {
    if (s == "none") return MonitoringType::none;
    if (s == "monitor_only") return MonitoringType::monitor_only;
    if (s == "monitor_and_output") return MonitoringType::monitor_and_output;
    return fallback;
}
}  // namespace

BusManager::BusManager(ObsBackend& obs, ChannelPool& pool, spectra::EventBus& bus,
                       MonitoringType default_monitoring)
    : obs_(obs), pool_(pool), bus_(bus), default_monitoring_(default_monitoring) {
    subscription_ = bus_.subscribe([this](const spectra::Event& e) {
        if (e.type != spectra::EventType::show_loaded &&
            e.type != spectra::EventType::show_edited)
            return;
        if (!poster_) return;
        poster_([this](spectra::Engine& eng) { reconcile(eng.show()); });
    });
}

BusManager::~BusManager() {
    bus_.unsubscribe(subscription_);
    for (auto& [id, lb] : live_) teardown(lb);
    live_.clear();
}

void BusManager::teardown(LiveBus& lb) {
    if (lb.channel >= 0) {
        obs_.set_output_channel(lb.channel, SourceHandle{});
        pool_.release(lb.channel);
    }
    if (lb.handle) obs_.destroy_bus(lb.handle);
}

void BusManager::apply_routing(SourceHandle h, const nlohmann::json& routing) {
    std::uint32_t tracks = 0x3F;
    MonitoringType mon = default_monitoring_;
    if (routing.is_object()) {
        tracks = routing.value("tracks", tracks);
        mon = mon_parse(routing.value("monitoring", std::string()), mon);
    }
    obs_.set_audio_mixers(h, tracks);
    obs_.set_monitoring(h, mon);
}

void BusManager::set_default_monitoring(MonitoringType m) {
    default_monitoring_ = m;
    for (auto& [id, lb] : live_) {
        if (!lb.handle) continue;
        applying_ = true;
        apply_routing(lb.handle, lb.applied_routing);
        applying_ = false;
    }
}

void BusManager::suspend(spectra::Show& show) {
    if (live_.empty()) return;   // no show open: resume() must not create any
    sync_native_to_show(show);
    for (auto& [id, lb] : live_) teardown(lb);
    live_.clear();
    suspended_ = true;
}

void BusManager::resume(const spectra::Show& show) {
    if (!suspended_) return;
    suspended_ = false;
    reconcile(show);
}

void BusManager::reconcile(const spectra::Show& show) {
    if (suspended_) return;
    // Destroy source-buses whose bus left the show (remove_bus, undo of add).
    for (auto it = live_.begin(); it != live_.end();) {
        bool present = false;
        for (const spectra::Bus& b : show.buses)
            if (b.id == it->first) { present = true; break; }
        if (present) { ++it; continue; }
        teardown(it->second);
        it = live_.erase(it);
    }
    // Create missing ones; refresh routing on the rest when it changed.
    for (const spectra::Bus& b : show.buses) {
        auto it = live_.find(b.id);
        if (it != live_.end()) {
            if (it->second.handle && it->second.applied_routing != b.routing) {
                applying_ = true;
                apply_routing(it->second.handle, b.routing);
                applying_ = false;
                it->second.applied_routing = b.routing;
            }
            if (it->second.handle && it->second.applied_name != b.name) {
                // Rename must reach the mixer entry (the source name is set at create).
                obs_.set_source_name(it->second.handle, "Spectra Bus: " + b.name);
                it->second.applied_name = b.name;
            }
            continue;
        }
        auto ch = pool_.acquire();
        if (!ch) {
            warn_("bus '" + b.name + "': channel pool exhausted, bus has no source");
            continue;
        }
        std::string bus_id = b.id;
        applying_ = true;
        SourceHandle h = obs_.create_bus(
            "Spectra Bus: " + b.name,
            [this, bus_id](float v, bool m) { on_native_level(bus_id, v, m); });
        if (!h) {
            applying_ = false;
            pool_.release(*ch);
            warn_("bus '" + b.name + "': source creation failed");
            continue;
        }
        obs_.set_bus_volume(h, static_cast<float>(b.volume));
        obs_.set_bus_mute(h, b.mute);
        obs_.set_bus_balance(h, static_cast<float>(b.balance));
        apply_routing(h, b.routing);
        obs_.set_output_channel(*ch, h);
        applying_ = false;
        live_[b.id] = LiveBus{h, *ch, b.routing, b.name};
    }
}

nlohmann::json BusManager::live_levels() {
    nlohmann::json out = nlohmann::json::object();
    for (auto& [id, lb] : live_) {
        if (!lb.handle) continue;
        out[id] = {{"volume", obs_.bus_volume(lb.handle)},
                   {"mute", obs_.bus_mute(lb.handle)},
                   {"balance", obs_.bus_balance(lb.handle)}};
    }
    return out;
}

void BusManager::on_native_level(const std::string& bus_id, float volume, bool mute) {
    if (applying_ || !poster_) return;   // load/restore writes are not user edits
    poster_([this, bus_id, volume, mute](spectra::Engine& eng) {
        spectra::Event e;
        e.type = spectra::EventType::bus_level;
        e.bus_id = bus_id;
        e.volume = volume;
        e.mute = mute;
        e.time = eng.timeline().now();
        bus_.emit(e);
        eng.mark_external_dirty();   // fader moves persist at save, not undo
    });
}

SourceHandle BusManager::resolve(const std::string& bus_id) {
    auto it = live_.find(bus_id);
    if (it != live_.end() && it->second.handle) return it->second.handle;
    if (bus_id != spectra::kMainBusId)
        warn_("bus '" + bus_id + "' not found, falling back to main");
    auto main = live_.find(spectra::kMainBusId);
    return main != live_.end() ? main->second.handle : SourceHandle{};
}

bool BusManager::set_level(const std::string& bus_id, std::optional<double> volume,
                           std::optional<bool> mute, std::optional<double> balance) {
    auto it = live_.find(bus_id);
    if (it == live_.end() || !it->second.handle) return false;
    if (volume) obs_.set_bus_volume(it->second.handle, static_cast<float>(*volume));
    if (mute) obs_.set_bus_mute(it->second.handle, *mute);
    if (balance) {
        obs_.set_bus_balance(it->second.handle, static_cast<float>(*balance));
        // No native signal mirrors balance (it is ours, not an OBS control),
        // so mark the dirty flag here; it persists at save like the fader.
        if (poster_) poster_([](spectra::Engine& eng) { eng.mark_external_dirty(); });
    }
    return true;
}

void BusManager::sync_native_to_show(spectra::Show& show) {
    for (spectra::Bus& b : show.buses) {
        auto it = live_.find(b.id);
        if (it == live_.end() || !it->second.handle) continue;
        SourceHandle h = it->second.handle;
        b.volume = obs_.bus_volume(h);
        b.mute = obs_.bus_mute(h);
        b.balance = obs_.bus_balance(h);
        b.routing["tracks"] = obs_.audio_mixers(h);
        b.routing["monitoring"] = mon_name(obs_.monitoring(h));
        it->second.applied_routing = b.routing;   // read-back is already applied
    }
}

}  // namespace spectra::host
