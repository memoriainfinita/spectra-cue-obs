// SPDX-License-Identifier: GPL-3.0
// Core and host headers FIRST: the core has a private Engine::emit method, and
// Qt defines `emit` as a keyword macro. Parsing the core headers before any Qt
// header (include guards keep them parsed once) avoids that macro collision.
#include <algorithm>
#include <chrono>
#include <ctime>
#include <fstream>
#include <future>
#include <memory>
#include <string>

#include <spectra/engine_thread.h>
#include <spectra_host/app_settings.h>
#include <spectra_host/plugin_registry.h>
#include <ffmpeg_audio_source.h>
#include <peaks_service.h>
#include <spectra_host/audio_cue.h>
#include <spectra_host/audio_playback.h>
#include <spectra_host/control_cue.h>
#include <spectra_host/event_logger.h>
#include <spectra_host/image_cue.h>
#include <spectra_host/obs_cue.h>
#include <spectra_host/osc_cue.h>
#include <spectra_host/video_cue.h>
#include <spectra_host/bridge_commands.h>
#include <spectra_host/bus_manager.h>
#include <spectra_host/channel_pool.h>
#include <spectra_host/trigger_dispatch.h>
#include "real_obs_backend.h"
#include "real_osc_sender.h"
#include "real_trigger_input.h"
#include "midi_setup.h"
#include "real_midi_sender.h"
#include <spectra_host/midi_cue.h>
#include "real_http_sender.h"
#include <spectra_host/http_cue.h>
#include <spectra_host/feedback.h>
#include <spectra_host/store_capability.h>
#include <spectra_host/obs_capability.h>
#include <spectra_host/midi_capability.h>
#include <spectra_host/http_capability.h>
#include <spectra_host/udp_capability.h>
#include "real_udp_socket.h"
#include <spectra_host/tcp_capability.h>
#include "real_tcp_connection.h"
#include <spectra_host/file_stamp.h>
#include <spectra_host/fs_capability.h>
#include <spectra_host/process_capability.h>
#include <spectra_host/declare_capability.h>
#include <spectra_host/serial_capability.h>
#include "real_child_process.h"
#include "real_serial_port.h"
#include "bridge_server.h"   // self-includes core first, then Qt

// OBS + Qt afterwards (Qt now activates its emit/signals keyword macros).
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <plugin-support.h>
#include <util/platform.h>

#include <QRunnable>
#include <QThreadPool>
#include <QPointer>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include "browser-panel.hpp"

using namespace spectra;
using namespace spectra::host;

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME, "en-US")

namespace {
CueTypeRegistry g_registry;
EventBus g_bus;
RealObsBackend g_backend;
std::unique_ptr<ChannelPool> g_pool;
std::unique_ptr<BusManager> g_buses;
std::unique_ptr<RealOscSender> g_osc;
std::unique_ptr<RealMidiSender> g_midi;
std::unique_ptr<RealHttpSender> g_http;
std::unique_ptr<spectra::host::FeedbackDriver> g_feedback;
QTimer* g_midi_rescan = nullptr;
std::unique_ptr<EngineThread> g_engine;
AppSettings g_settings;
std::filesystem::path g_settings_path;
SessionState g_session;
QTimer* g_autosave_timer = nullptr;
QCef* g_cef = nullptr;
QPointer<QCefWidget> g_panel;   // owned by the dock, which OBS destroys
spectra::host::BridgeServer* g_bridge = nullptr;
// Owned by the bridge's capability registry; kept here because the MIDI input
// tap has to reach it and the registry hands out no lookups.
spectra::host::MidiCapability* g_midi_cap = nullptr;
// Stateless factories: they mint a socket per listener and own nothing
// themselves, so the registry's capabilities can outlive any single one.
spectra::host::RealUdpSocketFactory g_udp_factory;
spectra::host::RealTcpConnectionFactory g_tcp_factory;
spectra::host::RealChildProcessFactory g_process_factory;
spectra::host::RealSerialPortFactory g_serial_factory;
// Bindings plugins declared. Read on the engine thread (dispatch_trigger,
// FeedbackDriver) and mutated only through posts from the Qt thread, so it needs
// no lock. Outlives every panel: that is what a declaration is for.
spectra::host::DeclarationTable g_declarations;

// QThreadPool takes a QRunnable, not a std::function.
class FunctionRunnable : public QRunnable {
public:
    explicit FunctionRunnable(std::function<void()> fn) : fn_(std::move(fn)) {
        setAutoDelete(true);
    }
    void run() override { fn_(); }

private:
    std::function<void()> fn_;
};
std::unique_ptr<spectra::host::RealTriggerInput> g_triggers;
std::unique_ptr<spectra::host::EventLogger> g_logger;
obs_hotkey_id g_go_hotkey = OBS_INVALID_HOTKEY_ID;
obs_hotkey_id g_panic_hotkey = OBS_INVALID_HOTKEY_ID;
obs_hotkey_id g_pause_hotkey = OBS_INVALID_HOTKEY_ID;
obs_hotkey_id g_prev_hotkey = OBS_INVALID_HOTKEY_ID;
obs_hotkey_id g_next_hotkey = OBS_INVALID_HOTKEY_ID;

// Frontend hotkeys. Pure engine commands; pause state is read on
// the engine thread (no plugin-side bool to desync from the UI's commands).
void hotkey_go() {
    if (g_engine) g_engine->post([](Engine& e) { e.go(); });
}
void hotkey_panic() {
    if (g_engine) g_engine->post([](Engine& e) { e.panic(); });
}
void hotkey_pause_toggle() {
    if (!g_engine) return;
    g_engine->post([](Engine& e) {
        if (e.snapshot().transport_paused) e.resume_all(); else e.pause_all();
    });
}
}  // namespace

static void on_go_hotkey(void*, obs_hotkey_id, obs_hotkey_t*, bool pressed) {
    if (pressed) { obs_log(LOG_INFO, "spectra: GO (hotkey)"); hotkey_go(); }
}
static void on_panic_hotkey(void*, obs_hotkey_id, obs_hotkey_t*, bool pressed) {
    if (pressed) { obs_log(LOG_INFO, "spectra: PANIC (hotkey)"); hotkey_panic(); }
}
static void on_pause_hotkey(void*, obs_hotkey_id, obs_hotkey_t*, bool pressed) {
    if (pressed) {
        obs_log(LOG_INFO, "spectra: PAUSE toggle (hotkey)");
        hotkey_pause_toggle();
    }
}
static void on_prev_hotkey(void*, obs_hotkey_id, obs_hotkey_t*, bool pressed) {
    if (pressed && g_engine) g_engine->post([](Engine& e) { e.select_prev(); });
}
static void on_next_hotkey(void*, obs_hotkey_id, obs_hotkey_t*, bool pressed) {
    if (pressed && g_engine) g_engine->post([](Engine& e) { e.select_next(); });
}

static void shut_down();

// obs_shutdown() stops libobs' audio before it unloads the modules, so by the
// time obs_module_unload runs, a block handed over crashes inside libobs. The
// clock hands them over, and so does the media source behind every live video
// cue, so everything goes here: the last call that comes while audio is up, and
// one after which OBS no longer turns back.
static void on_frontend_event(enum obs_frontend_event event, void*) {
    if (event == OBS_FRONTEND_EVENT_EXIT) shut_down();
    if (!g_engine) return;
    if (event == OBS_FRONTEND_EVENT_SCENE_COLLECTION_CLEANUP) {
        // OBS counts the sources left as soon as this returns, so it waits for
        // the engine. The engine never waits on this thread (on_ui does not
        // block), and the limit is only there so that a fault is not a hang.
        auto done = std::make_shared<std::promise<void>>();
        auto released = done->get_future();
        g_engine->post([done](Engine& e) {
            e.cut_all();
            if (g_buses) g_buses->suspend(e.show());
            done->set_value();
        });
        if (released.wait_for(std::chrono::seconds(5)) != std::future_status::ready)
            obs_log(LOG_ERROR, "spectra: the buses were not released in time");
    } else if (event == OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED) {
        g_engine->post([](Engine& e) { if (g_buses) g_buses->resume(e.show()); });
    }
}

bool obs_module_load(void) {
    register_bus_source();        // before any bus source can be created
    register_cornerpin_filter();  // corner-pin warp filter for visual cues
    obs_log(LOG_INFO, "spectra host loaded (version %s)", PLUGIN_VERSION);
    return true;
}

void obs_module_post_load(void) {
    // Never removed: OBS drops every callback itself before the modules unload.
    obs_frontend_add_event_callback(on_frontend_event, nullptr);
    // Settings from the config dir (absent -> write defaults, self-documenting).
    char* cfg = obs_module_config_path("settings.json");
    std::filesystem::path cfg_path = cfg ? cfg : "";
    if (cfg) bfree(cfg);
    g_settings_path = cfg_path;   // for runtime writes (set_network_port)
    if (!cfg_path.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(cfg_path.parent_path(), ec);
        std::ifstream in(cfg_path);
        if (in) {
            nlohmann::json j = nlohmann::json::parse(in, nullptr, false);
            if (!j.is_discarded()) g_settings = app_settings_from_json(j);
            else obs_log(LOG_WARNING, "spectra: settings.json invalid, using defaults");
        } else {
            std::ofstream out(cfg_path);
            out << app_settings_to_json(g_settings).dump(2);
            obs_log(LOG_INFO, "spectra: wrote default settings to %s",
                    cfg_path.string().c_str());
        }
    }
    // Plugins live beside settings.json and logs/, under the module config dir.
    {
        char* pdir = obs_module_config_path("plugins");
        if (pdir) {
            std::error_code ec;
            std::filesystem::create_directories(pdir, ec);
            bfree(pdir);
        }
    }

    g_pool = std::make_unique<ChannelPool>(g_settings.pool_lo, g_settings.pool_hi);
    g_buses = std::make_unique<BusManager>(g_backend, *g_pool, g_bus,
                                           g_settings.default_monitoring);
    g_buses->set_warn([](const std::string& w) {
        obs_log(LOG_WARNING, "spectra: %s", w.c_str());
    });
    // Every audio cue plays through the engine's own reader and clock.
    AudioCueType::PlaybackFactory audio_factory =
        [] () -> std::unique_ptr<Playback> {
        auto pb = std::make_unique<AudioPlayback>(
            g_backend.audio_clock(), g_backend.prefetch_pool(),
            [](const std::string& file) -> std::unique_ptr<AudioSource> {
                struct obs_audio_info oai;
                std::uint32_t rate = 48000;
                std::size_t chans = 2;
                if (obs_get_audio_info(&oai)) {
                    rate = oai.samples_per_sec;
                    chans = get_audio_channels(oai.speakers);
                }
                return FfmpegAudioSource::open(file, rate, chans);
            });
        // One line per contiguous stretch, with its length in blocks: a
        // sustained underrun is 47 blocks a second and would bury the log.
        pb->set_fault_reporter([](const UnderrunRun& r) {
            blog(LOG_WARNING, "spectra: audio ran dry for %llu blocks from block %llu",
                 static_cast<unsigned long long>(r.blocks),
                 static_cast<unsigned long long>(r.first_block));
        });
        pb->set_slack_reporter([](const AudioPlayback::SlackReport& s) {
            if (!s.measured) {
                blog(LOG_INFO, "spectra: prefetch slack n/a (the loop never "
                               "needed the disk)");
                return;
            }
            blog(LOG_INFO, "spectra: prefetch slack %.1f ms at its worst "
                           "(%llu frames, read %llu)",
                 s.rate ? 1000.0 * static_cast<double>(s.frames) / s.rate : 0.0,
                 static_cast<unsigned long long>(s.frames),
                 static_cast<unsigned long long>(s.at_read));
        });
        return pb;
    };
    g_registry.register_type(
        std::make_shared<AudioCueType>(g_backend, *g_buses, std::move(audio_factory)));
    g_registry.register_type(
        std::make_shared<VideoCueType>(g_backend, *g_pool, *g_buses));
    g_registry.register_type(std::make_shared<ImageCueType>(g_backend, *g_pool));
    g_registry.register_type(std::make_shared<ControlCueType>());
    g_registry.register_type(std::make_shared<ObsCueType>(g_backend));
    g_osc = std::make_unique<RealOscSender>();
    g_registry.register_type(std::make_shared<OscCueType>(*g_osc));
    g_midi = std::make_unique<RealMidiSender>();
    g_registry.register_type(std::make_shared<MidiCueType>(*g_midi));
    // HTTP output: an async failure posts a transient cue_error to the engine
    // thread (single-emitter invariant) so the panel shows a notice.
    g_http = std::make_unique<RealHttpSender>(
        [](const std::string& cue_id, const std::string& msg) {
            if (g_engine)
                g_engine->post([cue_id, msg](Engine& e) { e.report_error(cue_id, msg); });
        });
    g_registry.register_type(std::make_shared<HttpCueType>(*g_http));
    // EngineThread runs its own loop and ticks every ~5 ms; we only post().
    g_engine = std::make_unique<EngineThread>(g_registry, g_bus);
    // Where a burst of cue starts ends. Every voice registered during a pass is
    // published on one block, so the children of a timeline group -- and any
    // cues one GO fires -- reach the buses together instead of one after the
    // other, each whenever its own file open and prime finished.
    g_engine->set_after_pass([] { g_backend.audio_clock().release_pending(); });
    // An obs action that fails does so on the OBS UI thread, after the cue
    // instance is gone. Same route as the HTTP sender above: post to the engine
    // thread (single-emitter invariant), which emits cue_error. Until this, the
    // cue did nothing and the panel said nothing.
    g_backend.set_error_reporter([](const std::string& cue_id, const std::string& msg) {
        if (g_engine)
            g_engine->post([cue_id, msg](Engine& e) { e.report_error(cue_id, msg); });
    });
    // Feedback: subscribe to the bus; relevant events post a reevaluate to the
    // engine thread and light control-surface LEDs via the MIDI sender.
    g_feedback = std::make_unique<spectra::host::FeedbackDriver>(*g_engine, g_bus, *g_midi);
    g_feedback->set_declarations(&g_declarations);
    g_buses->set_poster([](std::function<void(Engine&)> fn) {
        if (g_engine) g_engine->post(std::move(fn));
    });
    {
        Ms fade = g_settings.panic_fade;
        g_engine->post([fade](Engine& e) { e.set_panic_fade(fade); });
    }

    // Own event log: one JSONL file per session under the config dir's logs/.
    {
        char* dir = obs_module_config_path("logs");
        std::filesystem::path logs_dir = dir ? dir : "";
        if (dir) bfree(dir);
        std::error_code ec;
        if (!logs_dir.empty()) std::filesystem::create_directories(logs_dir, ec);

        std::time_t now = std::time(nullptr);
        std::tm tm{};
#ifdef _WIN32
        localtime_s(&tm, &now);
#else
        localtime_r(&now, &tm);
#endif
        char stamp[32];
        std::strftime(stamp, sizeof(stamp), "spectra-%Y%m%d-%H%M%S.log", &tm);
        std::filesystem::path log_path = logs_dir.empty() ? "" : logs_dir / stamp;

        spectra::host::EventLogger::Poster poster =
            [](std::function<void(const spectra::Show&)> fn) {
                if (g_engine) g_engine->post([fn = std::move(fn)](spectra::Engine& e) {
                    fn(e.show());
                });
            };
        g_logger = std::make_unique<spectra::host::EventLogger>(g_bus, log_path, poster);
        if (g_logger->active())
            obs_log(LOG_INFO, "spectra: event log at %s", log_path.string().c_str());
        else
            obs_log(LOG_WARNING, "spectra: event log disabled (could not open file)");
    }

    // Reduced breadcrumb in the OBS log: only errors/broken.
    g_bus.subscribe([](const Event& e) {
        if (e.type == EventType::cue_error || e.type == EventType::cue_broken)
            obs_log(LOG_WARNING, "spectra: %s cue=%s %s", event_type_name(e.type),
                    e.cue_id.c_str(), e.message.c_str());
    });

    g_bridge = new spectra::host::BridgeServer(*g_engine, g_bus, g_registry,
                                               &g_session, g_buses.get(), g_backend,
                                               g_osc.get(), g_midi.get(), g_http.get());
    g_bridge->set_midi_ports_provider([]() -> std::vector<std::string> {
        std::vector<std::string> names;
        try {
            RtMidiOut probe;
            unsigned int n = probe.getPortCount();
            for (unsigned int i = 0; i < n; ++i) names.push_back(probe.getPortName(i));
        } catch (const RtMidiError&) {}
        return names;
    });
    // Plugins. Both lambdas run on the Qt thread, which is where routes and
    // transport commands are served, so enabled_plugins needs no lock.
    // The waveform comes off the same reader the cue will play, so a transient
    // sits at the same index in the drawing and in the delivery.
    g_bridge->set_peaks_provider([](const std::string& file, std::size_t bins, long long from,
                                   long long to, int channel) -> nlohmann::json {
        struct obs_audio_info oai;
        std::uint32_t rate = 48000;
        std::size_t chans = 2;
        if (obs_get_audio_info(&oai)) {
            rate = oai.samples_per_sec;
            chans = get_audio_channels(oai.speakers);
        }
        const std::string version = file_stamp(file);   // before opening it
        auto src = FfmpegAudioSource::open(file, rate, chans);
        if (!src) return nlohmann::json{{"error", "cannot open"}};
        const std::int64_t length = src->length();
        const std::int64_t last = to < 0 ? length : static_cast<std::int64_t>(to);
        auto peaks = compute_peaks_range(*src, from, last, bins, channel);
        nlohmann::json out;
        out["version"] = version;
        out["rate"] = rate;
        out["length"] = length;
        out["channels"] = static_cast<int>(src->channels());
        nlohmann::json arr = nlohmann::json::array();
        for (const PeakBin& b : peaks) arr.push_back(nlohmann::json::array({b.min, b.max}));
        out["bins"] = std::move(arr);
        return out;
    });

    g_bridge->set_plugins_provider([]() -> nlohmann::json {
        char* pdir = obs_module_config_path("plugins");
        std::filesystem::path root = pdir ? pdir : "";
        if (pdir) bfree(pdir);
        // The registry is built further down, after this lambda is installed --
        // which is fine, because the lambda runs per request, long after.
        std::vector<std::string> known;
        if (g_bridge) known = g_bridge->capabilities().names();
        return spectra::host::plugins_json(spectra::host::scan_plugins(
            root, g_settings.enabled_plugins, PLUGIN_VERSION, known));
    });
    g_bridge->set_plugin_enabler([](const std::string& cmd, const std::string& id) -> bool {
        if (id.empty() || g_settings_path.empty()) return false;
        auto& list = g_settings.enabled_plugins;
        auto it = std::find(list.begin(), list.end(), id);
        if (cmd == "enable_plugin" && it == list.end()) list.push_back(id);
        else if (cmd == "disable_plugin" && it != list.end()) list.erase(it);
        // reload_plugin leaves the enabled list alone: the panel re-imports.
        return spectra::host::write_app_settings(g_settings_path, g_settings);
    });
    // Capabilities. Registered here, not inside the bridge: the bridge owns no
    // seams of its own, every one of them is injected by this module.
    {
        char* pdir = obs_module_config_path("plugins");
        std::filesystem::path plugins_root = pdir ? pdir : "";
        if (pdir) bfree(pdir);
        auto sink = [](const std::string& client, const nlohmann::json& payload) {
            if (g_bridge) g_bridge->push_plugin_event(client, payload);
        };
        auto& caps = g_bridge->capabilities();
        caps.add("store", std::make_unique<spectra::host::StoreCapability>(plugins_root));
        caps.add("obs", std::make_unique<spectra::host::ObsCapability>(g_backend));
        auto midi_cap = std::make_unique<spectra::host::MidiCapability>(
            g_midi.get(),
            []() -> std::vector<std::string> {
                std::vector<std::string> names;
                try {
                    RtMidiOut probe;
                    unsigned int n = probe.getPortCount();
                    for (unsigned int i = 0; i < n; ++i) names.push_back(probe.getPortName(i));
                } catch (const RtMidiError&) {
                }
                return names;
            },
            [](std::function<void()> fn) {
                if (g_engine) g_engine->post([fn](spectra::Engine&) { fn(); });
            },
            sink);
        g_midi_cap = midi_cap.get();
        caps.add("midi", std::move(midi_cap));
        caps.add("http", std::make_unique<spectra::host::HttpCapability>(g_http.get(), sink));
        caps.add("udp", std::make_unique<spectra::host::UdpCapability>(&g_udp_factory, sink));
        caps.add("tcp", std::make_unique<spectra::host::TcpCapability>(&g_tcp_factory, sink));
        // Blocking work goes to the global pool, never to the thread that just
        // took the HTTP request: capability dispatch runs on the Qt thread.
        auto async = [](std::function<void()> job) {
            QThreadPool::globalInstance()->start(new FunctionRunnable(std::move(job)));
        };
        caps.add("fs", std::make_unique<spectra::host::FsCapability>(async, sink));
        caps.add("process",
                 std::make_unique<spectra::host::ProcessCapability>(&g_process_factory, sink));
        // Constructed here, on the Qt thread, which is what lets RealSerialPort
        // marshal its reader thread's events back with a queued invokeMethod.
        caps.add("serial",
                 std::make_unique<spectra::host::SerialCapability>(&g_serial_factory, sink));
        // Not given the sink: a declaration produces no events. It is given the
        // engine post instead, because the table it writes is read on that
        // thread and validation must not follow it there.
        caps.add("declare", std::make_unique<spectra::host::DeclareCapability>(
                                &g_declarations, [](std::function<void()> fn) {
                                    if (g_engine) g_engine->post([fn](spectra::Engine&) { fn(); });
                                }));
    }
    g_bridge->set_port_writer([](int port) -> bool {
        if (port < 1 || port > 65535 || g_settings_path.empty()) return false;
        g_settings.network_port = port;
        return spectra::host::write_app_settings(g_settings_path, g_settings);
    });
    if (g_bridge->start(static_cast<std::uint16_t>(g_settings.network_port)))
        obs_log(LOG_INFO, "spectra: bridge on %s", g_bridge->url().toUtf8().constData());
    else
        obs_log(LOG_ERROR, "spectra: bridge failed to start");

    g_go_hotkey = obs_hotkey_register_frontend("spectra_go", obs_module_text("Hotkey.Go"), on_go_hotkey, nullptr);
    g_panic_hotkey =
        obs_hotkey_register_frontend("spectra_panic", obs_module_text("Hotkey.Panic"), on_panic_hotkey, nullptr);
    g_pause_hotkey =
        obs_hotkey_register_frontend("spectra_pause", obs_module_text("Hotkey.Pause"), on_pause_hotkey, nullptr);
    g_prev_hotkey = obs_hotkey_register_frontend("spectra_select_prev", obs_module_text("Hotkey.Prev"),
                                                 on_prev_hotkey, nullptr);
    g_next_hotkey = obs_hotkey_register_frontend("spectra_select_next", obs_module_text("Hotkey.Next"),
                                                 on_next_hotkey, nullptr);

    // Control input: MIDI/OSC listener. Messages post to the engine, where they
    // match against show().triggers and dispatch (dispatch_trigger).
    g_triggers = std::make_unique<spectra::host::RealTriggerInput>(g_settings.osc_input_port);
    g_triggers->set_handler([](const spectra::host::InboundMessage& m) {
        if (!g_engine) return;
        g_engine->post([m](spectra::Engine& e) {
            spectra::host::BridgeContext ctx{e,           g_buses.get(), &g_session,
                                             g_osc.get(), nullptr,       nullptr,
                                             &g_declarations};
            spectra::host::dispatch_trigger(ctx, m);
        });
    });
    // Raw MIDI for plugins, alongside the trigger path and not instead of it.
    g_triggers->set_raw_midi_tap([](const std::string& port, const std::vector<std::byte>& bytes) {
        // RtMidi thread. on_raw_midi reads its listener list under a mutex and
        // hands off to push_plugin_event, which does the hop to Qt.
        if (g_midi_cap) g_midi_cap->on_raw_midi(port, bytes);
    });
    g_triggers->start();
    // Asked for, not pushed: the OSC port is bound during startup, when there is
    // no panel connected to hear a toast, and the input stays down for the rest
    // of the session. A panel that opens an hour later still needs to be told.
    g_bridge->set_host_status_provider([]() -> nlohmann::json {
        nlohmann::json osc = {{"active", false}, {"port", g_settings.osc_input_port}};
        if (g_triggers) {
            osc["active"] = g_triggers->osc_active();
            osc["port"] = g_triggers->osc_port();
        }
        return {{"osc_input", osc}, {"settings", editable_settings_json(g_settings)}};
    });
    // Applied at once, unlike the two ports, which are bound at startup.
    g_bridge->set_settings_writer([](const nlohmann::json& patch) -> std::string {
        if (g_settings_path.empty()) return "no settings file";
        AppSettings next = g_settings;
        if (std::string why = apply_settings_patch(next, patch); !why.empty()) return why;
        if (!write_app_settings(g_settings_path, next)) return "could not write settings.json";
        g_settings = next;
        if (g_autosave_timer)
            g_autosave_timer->setInterval(static_cast<int>(g_settings.autosave_interval.count()));
        if (g_engine)
            g_engine->post([fade = g_settings.panic_fade,
                            mon = g_settings.default_monitoring](Engine& e) {
                e.set_panic_fade(fade);
                if (g_buses) g_buses->set_default_monitoring(mon);
            });
        return {};
    });
    g_bridge->set_osc_port_writer([](int port) -> bool {
        if (port < 1 || port > 65535 || g_settings_path.empty()) return false;
        g_settings.osc_input_port = port;
        return spectra::host::write_app_settings(g_settings_path, g_settings);
    });

    // Output-port hotplug: rescan on a timer; on change, resync feedback LEDs so
    // a controller connected mid-show lights up.
    g_midi_rescan = new QTimer();
    g_midi_rescan->setInterval(1500);
    QObject::connect(g_midi_rescan, &QTimer::timeout, [] {
        if (g_midi && g_midi->rescan() && g_feedback) g_feedback->resync();
    });
    g_midi_rescan->start();

    // CEF dock, pointed at the bridge URL.
    g_cef = obs_browser_init_panel();
    if (g_cef && g_bridge && g_bridge->port() != 0) {
        g_cef->init_browser();
        g_cef->wait_for_browser_init();
        QWidget* container = new QWidget();
        QVBoxLayout* layout = new QVBoxLayout(container);
        layout->setContentsMargins(0, 0, 0, 0);
        g_panel = g_cef->create_widget(container, g_bridge->url().toStdString(), nullptr);
        layout->addWidget(g_panel);
        obs_frontend_add_dock_by_id("spectra_dock", obs_module_text("Dock.Title"), container);
    }

    // Autosave on the Qt thread; the tick body runs on the engine thread.
    g_autosave_timer = new QTimer();
    g_autosave_timer->setInterval(static_cast<int>(g_settings.autosave_interval.count()));
    QObject::connect(g_autosave_timer, &QTimer::timeout, [] {
        if (!g_engine) return;
        g_engine->post([](Engine& e) {
            BridgeContext ctx{e, g_buses.get(), &g_session};
            autosave_on_engine(ctx);
        });
    });
    g_autosave_timer->start();
}

static void shut_down() {
    static bool done = false;
    if (done) return;
    done = true;
    // First, while the server the page talks to is still up. The dock would only
    // close it with the main window, just before obs-browser shuts CEF down.
    if (g_panel) g_panel->closeBrowser();
    g_backend.close_audio_engine();
    if (g_autosave_timer) { g_autosave_timer->stop(); delete g_autosave_timer; g_autosave_timer = nullptr; }
    if (g_midi_rescan) { g_midi_rescan->stop(); delete g_midi_rescan; g_midi_rescan = nullptr; }
    if (g_go_hotkey != OBS_INVALID_HOTKEY_ID) obs_hotkey_unregister(g_go_hotkey);
    if (g_panic_hotkey != OBS_INVALID_HOTKEY_ID) obs_hotkey_unregister(g_panic_hotkey);
    if (g_pause_hotkey != OBS_INVALID_HOTKEY_ID) obs_hotkey_unregister(g_pause_hotkey);
    if (g_prev_hotkey != OBS_INVALID_HOTKEY_ID) obs_hotkey_unregister(g_prev_hotkey);
    if (g_next_hotkey != OBS_INVALID_HOTKEY_ID) obs_hotkey_unregister(g_next_hotkey);
    // Order matters (spec: shutdown order + BridgeServer lifetime contract):
    // sockets and bus subscription down first, then the engine joins (a lambda
    // mid-run that captured the bridge/buses still finds them alive), then delete —
    // Qt drops queued invocations pending on a destroyed QObject.
    if (g_triggers) {
        // The tap points at a capability the registry destroys with the bridge,
        // below. Cleared first so a callback in flight cannot reach a dead one.
        g_triggers->set_raw_midi_tap(nullptr);
        g_triggers->stop();                      // stop posting triggers before the engine joins
    }
    // An fs job still on the pool holds a pointer to a capability the registry
    // is about to destroy. The capability's destructor drops its flights so a
    // racing job delivers nothing; this makes the race not happen at all.
    QThreadPool::globalInstance()->waitForDone();
    if (g_bridge) g_bridge->shutdown();          // sockets + bus subscription down
    if (g_logger) g_logger->shutdown();          // logger bus subscription down too
    g_feedback.reset();                          // unsubscribe from the bus before the engine joins
    if (g_engine) g_engine.reset();              // join; in-flight posts see live bridge/buses/logger
    g_triggers.reset();                          // destroy listener after the engine join
    if (g_bridge) { delete g_bridge; g_bridge = nullptr; }
    g_logger.reset();                            // join writer + close file, AFTER the engine join
    g_buses.reset();                             // destroys remaining source-buses
    g_osc.reset();                               // after the engine join (in-flight sends done)
    g_midi.reset();                              // after the engine join (in-flight sends done)
    spectra::host::midi_setup_stop();            // both MIDI scans are gone by now
    g_http.reset();                              // after the engine join; deletes QNAM (cancels replies)
    g_pool.reset();
}

void obs_module_unload(void) {
    shut_down();                                 // already done if OBS exited normally
    obs_log(LOG_INFO, "spectra host unloaded");
}
