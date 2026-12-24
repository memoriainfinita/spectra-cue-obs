// SPDX-License-Identifier: GPL-3.0
#pragma once
// Core/host headers BEFORE Qt (Engine::emit vs Qt's emit macro; see plugin_main.cpp).
#include <spectra/engine_thread.h>
#include <spectra_host/bridge_commands.h>
#include <spectra_host/bridge_events.h>
#include <spectra_host/bridge_http.h>
#include <spectra_host/bus_manager.h>
#include <spectra_host/capability_registry.h>
#include <spectra_host/client_presence.h>
#include <spectra_host/lan_addresses.h>
#include <spectra_host/obs_backend.h>
#include <spectra_host/plugin_event_queue.h>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <vector>

#include <nlohmann/json.hpp>

#include <QObject>
#include <QPointer>
#include <QString>
#include <QElapsedTimer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

namespace spectra::host {

// Thin Qt transport for the bridge (spec: Capa de transporte). All protocol
// decisions live in bridge_* pure modules; this class only moves bytes and
// hops threads. Owned by the OBS main (Qt) thread.
//
// Lifetime contract: engine-posted lambdas capture `this`, so the object must
// outlive the EngineThread. Unload order: shutdown() -> engine teardown ->
// delete (queued invocations pending on a destroyed QObject are dropped by Qt).
class BridgeServer : public QObject {
    Q_OBJECT
public:
    BridgeServer(spectra::EngineThread& engine, spectra::EventBus& bus,
                 spectra::CueTypeRegistry& registry, SessionState* session,
                 BusManager* buses, ObsBackend& obs, OscSender* osc, MidiSender* midi,
                 HttpSender* http, QObject* parent = nullptr);
    ~BridgeServer() override;   // calls shutdown()

    bool start(std::uint16_t desired_port);   // listen on 0.0.0.0:port (fallback ephemeral)
    void shutdown();            // unsubscribe from the bus, close server + sockets; idempotent

    // Persists a new network port (settings.json); takes effect on next start.
    // Set by the plugin; the bridge itself owns no settings. Returns false if
    // unset or the write failed.
    void set_port_writer(std::function<bool(int)> w) { port_writer_ = std::move(w); }
    // Merges a set_app_settings body, applies it live where it can and persists
    // it. Returns an empty string or the reason it was refused.
    void set_settings_writer(std::function<std::string(const nlohmann::json&)> w) {
        settings_writer_ = std::move(w);
    }
    void set_osc_port_writer(std::function<bool(int)> w) { osc_port_writer_ = std::move(w); }
    void set_midi_ports_provider(std::function<std::vector<std::string>()> p) { midi_ports_ = std::move(p); }
    // What the host could not do, for a panel that connects afterwards. A
    // startup failure has nobody to toast at, so it has to be askable.
    void set_host_status_provider(std::function<nlohmann::json()> p) { host_status_ = std::move(p); }
    // Plugin list for GET /api/plugins, built by the module (it owns settings
    // and the app version). The bridge only serializes what it is handed.
    void set_plugins_provider(std::function<nlohmann::json()> p) { plugins_ = std::move(p); }
    // Given a file and a bin count, the drawn waveform. Supplied from outside so
    // the bridge needs no decoder of its own.
    using PeaksProvider = std::function<nlohmann::json(const std::string& file, std::size_t bins,
                                                       long long from, long long to, int channel)>;
    void set_peaks_provider(PeaksProvider p) { peaks_ = std::move(p); }
    // enable/disable/reload by id; the module mutates settings and persists.
    // Returns false when the id is unknown or the write failed.
    void set_plugin_enabler(std::function<bool(const std::string&, const std::string&)> e) {
        plugin_enabler_ = std::move(e);
    }
    // Writes one frame to a single client. Safe from any thread: it marshals to
    // the Qt thread itself, because the caller that would forget is the MIDI
    // tap, which arrives on the RtMidi thread.
    void push_plugin_event(const std::string& client_id, const nlohmann::json& payload);
    // Capabilities are registered by the module after construction: the bridge
    // owns no seams of its own, everything comes in injected (see the ctor).
    CapabilityRegistry& capabilities() { return caps_; }
    quint16 port() const { return server_ ? server_->serverPort() : 0; }
    QString url() const { return QStringLiteral("http://127.0.0.1:%1/").arg(port()); }

private:
    void on_new_connection();
    void on_ready_read(QTcpSocket* sock);
    void handle(QTcpSocket* sock, const HttpRequest& req);
    void serve_static(QTcpSocket* sock, const HttpRequest& req);
    void serve_plugin_asset(QTcpSocket* sock, const HttpRequest& req);
    void serve_media(QPointer<QTcpSocket> sock, const std::filesystem::path& path);
    void begin_serve_media(QPointer<QTcpSocket> sock, const HttpRequest& req);
    void begin_serve_peaks(QPointer<QTcpSocket> sock, const HttpRequest& req);
    void begin_open_show(QPointer<QTcpSocket> sock, const nlohmann::json& body);
    void begin_save_show(QPointer<QTcpSocket> sock, const nlohmann::json& body);
    void begin_pick_file(QPointer<QTcpSocket> sock, const nlohmann::json& body);
    void begin_import_media(QPointer<QTcpSocket> sock, const nlohmann::json& body);
    void respond(QPointer<QTcpSocket> sock, const CommandResult& r);
    void deliver_event(const spectra::Event& e);   // runs on the Qt thread
    // Writes one ready-made frame to every live SSE client, dropping the dead
    // ones. Qt thread only.
    void write_frame(const std::string& frame);
    // Same, given a payload that is not a core event. Shares next_event_id_
    // with deliver_event: two counters on one stream would hand the same id to
    // a client twice.
    void broadcast_json(const std::string& data);
    void write_to(const std::string& client_id, const std::string& frame);
    std::string client_id_of(QTcpSocket* sock) const;
    // Drains the plugin event queue into one write per client. Qt thread only.
    void flush_plugin_events();

    spectra::EngineThread& engine_;
    spectra::EventBus& bus_;
    spectra::CueTypeRegistry& registry_;
    SessionState* session_;
    BusManager* buses_;
    ObsBackend& obs_;
    OscSender* osc_{nullptr};
    MidiSender* midi_{nullptr};
    HttpSender* http_{nullptr};
    std::function<std::vector<std::string>()> midi_ports_;
    std::function<nlohmann::json()> host_status_;
    std::function<nlohmann::json()> plugins_;
    PeaksProvider peaks_;
    std::function<bool(const std::string&, const std::string&)> plugin_enabler_;
    QTcpServer* server_{nullptr};
    std::string token_;
    std::vector<std::string> lan_hosts_;
    std::vector<std::string> lan_urls_;
    std::function<bool(int)> port_writer_;
    std::function<bool(int)> osc_port_writer_;
    std::function<std::string(const nlohmann::json&)> settings_writer_;
    std::map<QTcpSocket*, HttpRequestBuffer> buffers_;
    // The panel's id travels with its stream socket: it is what tags every
    // native resource that panel opens, and the socket dying is the signal that
    // the panel may be gone.
    struct SseClient {
        QPointer<QTcpSocket> sock;
        std::string client_id;   // empty when the panel sent none
    };
    std::vector<SseClient> sse_clients_;
    CapabilityRegistry caps_;
    // 15 s: long enough for an EventSource retry (it backs off from ~3 s), short
    // enough that a closed panel's port is free before anyone reopens it.
    ClientPresence presence_{std::chrono::milliseconds{15000}};
    QTimer* presence_timer_{nullptr};
    QElapsedTimer uptime_;   // monotonic; a wall-clock jump would reap clients early
    ProgressThrottle throttle_;
    // Plugin events are batched: see plugin_event_queue.h for why. The timer is
    // single-shot and rearmed only while there is something waiting, so an idle
    // panel costs no wakeups at all.
    static constexpr int kPluginFlushMs = 20;
    PluginEventQueue plugin_events_;
    QTimer* plugin_flush_timer_{nullptr};
    std::atomic<bool> plugin_flush_armed_{false};
    // Set while a native file dialog is on screen; see DialogGuard in the .cpp.
    // Qt thread only, like every begin_* that touches it.
    bool dialog_open_{false};
    std::uint64_t next_event_id_{0};
    std::uint64_t bus_subscription_{0};
};

}  // namespace spectra::host
