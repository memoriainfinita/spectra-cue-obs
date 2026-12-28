// SPDX-License-Identifier: GPL-3.0
#include "bridge_server.h"

#include <spectra/show_io.h>
#include <spectra_host/bridge_commands.h>
#include <spectra_host/bridge_routes.h>
#include <spectra_host/bridge_snapshot.h>
#include <spectra_host/media_import.h>

#include <cstdlib>
#include <thread>
#include <filesystem>

#include <obs-module.h>
#include <obs-frontend-api.h>
#include <plugin-support.h>   // obs_log

#include <algorithm>

#include <QAbstractSocket>   // QAbstractSocket::IPv4Protocol
#include <QFileDialog>
#include <QFile>
#include <QHostAddress>
#include <QMetaObject>
#include <QNetworkInterface>
#include <QRandomGenerator>
#include <QUdpSocket>
#include <QWidget>

namespace spectra::host {

namespace {
std::string random_token() {
    // QRandomGenerator::system() is cryptographically secure per Qt docs.
    std::string t;
    t.reserve(32);
    const char* hex = "0123456789abcdef";
    for (int i = 0; i < 32; ++i)
        t.push_back(hex[QRandomGenerator::system()->bounded(16)]);
    return t;
}

// One host dialog at a time. Qt spins a nested event loop inside a modal, so the
// bridge goes on serving while one is up (measured: it kept
// answering for the 36.9 s a message box was on screen). Without
// this, a second dialog command stacks a second modal on the first and the
// dismissal order is whatever the person happens to click. Scope-bound, so an
// early return -- cancelled, unsaved, copy_failed -- cannot leave it set.
struct DialogGuard {
    bool& flag;
    explicit DialogGuard(bool& f) : flag(f) { flag = true; }
    ~DialogGuard() { flag = false; }
};
}  // namespace

BridgeServer::BridgeServer(spectra::EngineThread& engine, spectra::EventBus& bus,
                           spectra::CueTypeRegistry& registry, SessionState* session,
                           BusManager* buses, ObsBackend& obs, OscSender* osc, MidiSender* midi,
                           HttpSender* http, QObject* parent)
    : QObject(parent), engine_(engine), bus_(bus), registry_(registry),
      session_(session), buses_(buses), obs_(obs), osc_(osc), midi_(midi), http_(http),
      token_(random_token()) {}

BridgeServer::~BridgeServer() { shutdown(); }

void BridgeServer::shutdown() {
    if (bus_subscription_) { bus_.unsubscribe(bus_subscription_); bus_subscription_ = 0; }
    for (auto& c : sse_clients_)
        if (c.sock) c.sock->close();
    sse_clients_.clear();
    if (server_) server_->close();
}

bool BridgeServer::start(std::uint16_t desired_port) {
    server_ = new QTcpServer(this);
    QObject::connect(server_, &QTcpServer::newConnection, this,
                     &BridgeServer::on_new_connection);
    if (!server_->listen(QHostAddress::AnyIPv4, desired_port)) {
        obs_log(LOG_WARNING,
                "spectra: network port %u in use, using an ephemeral port; "
                "change network_port in settings.json", desired_port);
        if (!server_->listen(QHostAddress::AnyIPv4, 0)) return false;
    }

    // Enumerate the machine's usable IPv4 addresses (any-thread Qt call) for the
    // Host allowlist and the shown URLs. Computed once at start: an address
    // the machine gets later is not in either until OBS restarts.
    std::vector<NicAddr> nics;
    for (const QNetworkInterface& iface : QNetworkInterface::allInterfaces()) {
        const bool up = iface.flags().testFlag(QNetworkInterface::IsUp) &&
                        iface.flags().testFlag(QNetworkInterface::IsRunning);
        for (const QNetworkAddressEntry& e : iface.addressEntries()) {
            const QHostAddress a = e.ip();
            nics.push_back(NicAddr{
                a.toString().toStdString(),
                a.protocol() == QAbstractSocket::IPv4Protocol,
                a.isLoopback(),
                up});
        }
    }
    lan_hosts_ = usable_ipv4(nics);
    // Which of them another device on the network would actually reach. A UDP
    // connect sends nothing: it only makes the OS pick the route, and the local
    // address it picks is the answer. Enumeration order is not: on this machine
    // it starts with the VPN address, with the LAN one third.
    std::string preferred;
    {
        QUdpSocket probe;
        probe.connectToHost(QHostAddress("192.0.2.1"), 53);   // TEST-NET-1: never routed anywhere
        if (probe.localAddress().protocol() == QAbstractSocket::IPv4Protocol)
            preferred = probe.localAddress().toString().toStdString();
        probe.close();
    }
    lan_urls_ = make_lan_urls(order_by_preferred(lan_hosts_, preferred), port());
    for (const auto& u : lan_urls_)
        obs_log(LOG_INFO, "spectra: panel on %s", u.c_str());

    // Client presence: a panel's stream dropping is usually its EventSource
    // reconnecting, so resources are freed on a grace period, not on the edge.
    uptime_.start();
    presence_timer_ = new QTimer(this);
    QObject::connect(presence_timer_, &QTimer::timeout, this, [this] {
        for (const auto& cid : presence_.expired(std::chrono::milliseconds{uptime_.elapsed()}))
            caps_.release(cid, "");
    });
    presence_timer_->start(5000);   // resolution, not deadline: the grace is 15 s

    // Batching timer for plugin events. Single-shot and armed on demand: an
    // idle panel must not cost a wakeup every 20 ms for the life of the session.
    plugin_flush_timer_ = new QTimer(this);
    plugin_flush_timer_->setSingleShot(true);
    plugin_flush_timer_->setInterval(kPluginFlushMs);
    QObject::connect(plugin_flush_timer_, &QTimer::timeout, this,
                     &BridgeServer::flush_plugin_events);

    // EventBus fires on the engine thread (engine_thread.h): hop to the Qt
    // thread before touching any socket. Queued invoke on `this` does that.
    bus_subscription_ = bus_.subscribe([this](const spectra::Event& e) {
        QMetaObject::invokeMethod(this, [this, e] { deliver_event(e); },
                                  Qt::QueuedConnection);
    });
    return true;
}

void BridgeServer::on_new_connection() {
    while (QTcpSocket* sock = server_->nextPendingConnection()) {
        buffers_.emplace(sock, HttpRequestBuffer{});
        QObject::connect(sock, &QTcpSocket::readyRead, this,
                         [this, sock] { on_ready_read(sock); });
        QObject::connect(sock, &QTcpSocket::disconnected, this, [this, sock] {
            buffers_.erase(sock);
            // NOT a release: the panel's EventSource reconnects by itself, and
            // freeing a plugin's listeners on a one-second blip would leave it
            // silent with nothing to reopen them. The grace timer decides.
            const std::string cid = client_id_of(sock);
            if (!cid.empty())
                presence_.stream_closed(cid, std::chrono::milliseconds{uptime_.elapsed()});
            sse_clients_.erase(std::remove_if(sse_clients_.begin(), sse_clients_.end(),
                                              [sock](const SseClient& c) { return c.sock == sock; }),
                               sse_clients_.end());
            sock->deleteLater();
        });
    }
}

void BridgeServer::on_ready_read(QTcpSocket* sock) {
    auto it = buffers_.find(sock);
    if (it == buffers_.end()) return;
    QByteArray chunk = sock->readAll();
    auto st = it->second.feed(std::string_view(chunk.constData(),
                                               static_cast<std::size_t>(chunk.size())));
    using S = HttpRequestBuffer::Status;
    if (st == S::need_more) return;
    if (st == S::too_large) {
        // Not a 400: that would tell a plugin its fs.write was malformed when it
        // is merely over the 1 MB buffer ceiling (bridge_http.h). postCmd parses
        // the body whatever the status, so the panel sees a capability error.
        sock->write(QByteArray::fromStdString(
            http_response(413, "application/json", "{\"ok\":false,\"error\":\"too_large\"}")));
        sock->disconnectFromHost();
        return;
    }
    if (st == S::bad) {
        sock->write(QByteArray::fromStdString(
            http_response(400, "application/json", "{\"ok\":false,\"error\":\"bad request\"}")));
        sock->disconnectFromHost();
        return;
    }
    handle(sock, it->second.take());
}

void BridgeServer::handle(QTcpSocket* sock, const HttpRequest& req) {
    switch (route_request(req, token_, lan_hosts_)) {
    case Route::ui_static:
        serve_static(sock, req);
        return;
    case Route::forbidden:
        sock->write(QByteArray::fromStdString(
            http_response(403, "application/json", "{\"ok\":false,\"error\":\"forbidden\"}")));
        sock->disconnectFromHost();
        return;
    case Route::not_found:
        sock->write(QByteArray::fromStdString(
            http_response(404, "application/json", "{\"ok\":false,\"error\":\"not found\"}")));
        sock->disconnectFromHost();
        return;
    case Route::api_events: {
        sock->write(QByteArray::fromStdString(sse_open_preamble()));
        sock->flush();
        buffers_.erase(sock);   // stream socket: no further requests parsed on it
        std::string cid;
        if (auto it = req.query.find("client"); it != req.query.end() && client_id_valid(it->second))
            cid = it->second;
        sse_clients_.push_back(SseClient{QPointer<QTcpSocket>(sock), cid});
        if (!cid.empty()) presence_.stream_opened(cid);
        return;   // held open; cleaned up via disconnected/QPointer
    }
    case Route::api_descriptors:
        sock->write(QByteArray::fromStdString(http_response(
            200, "application/json", descriptors_json(registry_).dump())));
        sock->disconnectFromHost();
        return;
    case Route::api_obs_env:
        // Enumeration is any-thread (ref-counted in libobs); serve inline.
        sock->write(QByteArray::fromStdString(http_response(
            200, "application/json", obs_environment_json(obs_).dump())));
        sock->disconnectFromHost();
        return;
    case Route::api_midi_ports: {
        nlohmann::json ports = nlohmann::json::array();
        if (midi_ports_) for (const auto& n : midi_ports_()) ports.push_back(n);
        sock->write(QByteArray::fromStdString(http_response(
            200, "application/json", nlohmann::json{{"ports", ports}}.dump())));
        sock->disconnectFromHost();
        return;
    }
    case Route::api_host_status: {
        nlohmann::json st = host_status_ ? host_status_() : nlohmann::json::object();
        sock->write(QByteArray::fromStdString(http_response(
            200, "application/json", st.dump())));
        sock->disconnectFromHost();
        return;
    }
    case Route::api_plugins: {
        // Disk scan on the Qt thread: a handful of folders, on request, never
        // per tick. Same treatment serve_static already gets.
        nlohmann::json list = plugins_ ? plugins_() : nlohmann::json::array();
        sock->write(QByteArray::fromStdString(http_response(
            200, "application/json", list.dump())));
        sock->disconnectFromHost();
        return;
    }
    case Route::plugin_asset:
        serve_plugin_asset(sock, req);
        return;
    case Route::api_media:
        begin_serve_media(QPointer<QTcpSocket>(sock), req);
        return;
    case Route::api_peaks:
        begin_serve_peaks(QPointer<QTcpSocket>(sock), req);
        return;
    case Route::api_snapshot: {
        QPointer<QTcpSocket> guard(sock);
        engine_.post([this, guard](spectra::Engine& e) {
            nlohmann::json snap = snapshot_json(e, session_, buses_);   // engine thread
            QMetaObject::invokeMethod(this, [guard, snap = std::move(snap)] {
                if (!guard) return;                    // client left meanwhile
                guard->write(QByteArray::fromStdString(
                    http_response(200, "application/json", snap.dump())));
                guard->disconnectFromHost();
            }, Qt::QueuedConnection);
        });
        return;
    }
    case Route::api_cmd: {
        nlohmann::json body = nlohmann::json::parse(req.body, nullptr, false);
        if (body.is_discarded() || !body.is_object()) {
            sock->write(QByteArray::fromStdString(http_response(
                400, "application/json", "{\"ok\":false,\"error\":\"bad json\"}")));
            sock->disconnectFromHost();
            return;
        }
        const std::string cmd = body.value("cmd", std::string());
        if (command_needs_loopback(cmd) && !sock->peerAddress().isLoopback()) {
            sock->write(QByteArray::fromStdString(http_response(
                403, "application/json", "{\"ok\":false,\"error\":\"local only\"}")));
            sock->disconnectFromHost();
            return;
        }
        if (cmd == "plugin_call" &&
            plugin_capability_needs_loopback(body.value("capability", std::string())) &&
            !sock->peerAddress().isLoopback()) {
            sock->write(QByteArray::fromStdString(http_response(
                403, "application/json", "{\"ok\":false,\"error\":\"local only\"}")));
            sock->disconnectFromHost();
            return;
        }
        if (cmd == "plugin_call") {
            CapabilityCall call;
            call.client = body.value("client", std::string());
            call.plugin = body.value("plugin", std::string());
            call.capability = body.value("capability", std::string());
            call.method = body.value("method", std::string());
            call.ref = body.value("ref", std::string());
            if (body.contains("args") && body["args"].is_object()) call.args = body["args"];
            // Starts the grace clock for a client whose stream is not up yet:
            // plugins are activated before connectEvents (app.js), so a resource
            // can exist before any socket does, and it still has to be freeable.
            if (client_id_valid(call.client))
                presence_.seen(call.client, std::chrono::milliseconds{uptime_.elapsed()});
            CapabilityResult r = caps_.dispatch(call);
            // Answered by hand, not through respond(): CommandResult carries only
            // {ok, error} and a capability has a result to hand back.
            nlohmann::json out{{"ok", r.ok}};
            if (r.ok) out["result"] = r.result;
            else out["error"] = r.error;
            sock->write(QByteArray::fromStdString(
                http_response(200, "application/json", dump_for_wire(out))));
            sock->disconnectFromHost();
            return;
        }
        if (cmd == "enable_plugin" || cmd == "disable_plugin" || cmd == "reload_plugin") {
            const std::string id = body.value("id", std::string());
            bool ok = plugin_enabler_ && plugin_enabler_(cmd, id);
            // Machine-wide: enabled_plugins is not per client, so every panel's
            // resources for this plugin go. reload closes them too -- the fresh
            // instance opens its own.
            if (ok && (cmd == "disable_plugin" || cmd == "reload_plugin"))
                caps_.release("", id);
            // Every panel has to hear this, not just the one that asked: the
            // enabled list belongs to the machine, so a second panel would keep
            // running a plugin that is already off. The payload carries no list
            // on purpose -- /api/plugins is the single source and would drift.
            if (ok) broadcast_json("{\"type\":\"plugins_changed\"}");
            respond(QPointer<QTcpSocket>(sock), {ok, ok ? std::string() : "unknown_plugin"});
            return;
        }
        if (cmd == "set_network_port") {
            int p = body.value("port", 0);
            bool ok = p >= 1 && p <= 65535 && port_writer_ && port_writer_(p);
            respond(QPointer<QTcpSocket>(sock), {ok, ok ? std::string() : "invalid_port"});
            return;
        }
        if (cmd == "set_osc_input_port") {
            int p = body.value("port", 0);
            bool ok = p >= 1 && p <= 65535 && osc_port_writer_ && osc_port_writer_(p);
            respond(QPointer<QTcpSocket>(sock), {ok, ok ? std::string() : "invalid_port"});
            return;
        }
        if (cmd == "set_app_settings") {
            const std::string why = settings_writer_ ? settings_writer_(body) : "unavailable";
            respond(QPointer<QTcpSocket>(sock), {why.empty(), why});
            return;
        }
        if (cmd == "open_show") { begin_open_show(QPointer<QTcpSocket>(sock), body); return; }
        if (cmd == "save_show") { begin_save_show(QPointer<QTcpSocket>(sock), body); return; }
        if (cmd == "pick_file") { begin_pick_file(QPointer<QTcpSocket>(sock), body); return; }
        if (cmd == "import_media") { begin_import_media(QPointer<QTcpSocket>(sock), body); return; }
        QPointer<QTcpSocket> guard(sock);
        engine_.post([this, guard, body](spectra::Engine& e) {
            BridgeContext ctx{e, buses_, session_, osc_, midi_, http_};
            CommandResult r = apply_command(ctx, body);   // engine thread
            QMetaObject::invokeMethod(this, [this, guard, r] { respond(guard, r); },
                                      Qt::QueuedConnection);
        });
        return;
    }
    }
}

void BridgeServer::serve_static(QTcpSocket* sock, const HttpRequest& req) {
    char* ui_dir = obs_module_file("ui");
    std::filesystem::path root = ui_dir ? ui_dir : "";
    if (ui_dir) bfree(ui_dir);
    auto file = resolve_static(root, req.path);
    if (!file) {
        sock->write(QByteArray::fromStdString(http_response(404, "text/plain", "not found")));
        sock->disconnectFromHost();
        return;
    }
    QFile f(QString::fromStdString(file->string()));
    if (!f.open(QIODevice::ReadOnly)) {
        sock->write(QByteArray::fromStdString(http_response(404, "text/plain", "not found")));
        sock->disconnectFromHost();
        return;
    }
    std::string body = f.readAll().toStdString();
    std::string extra;
    if (file->filename() == "index.html") {
        body = inject_token(std::move(body), token_);
        body = inject_lan_urls(std::move(body), lan_urls_);
        body = inject_locale(std::move(body), obs_get_locale());
        // The token is minted per bridge, i.e. per OBS start, and lives inside
        // this file. Served from cache after a restart, the reload that is meant
        // to recover the tab hands back the same dead token.
        extra = "Cache-Control: no-store\r\n";
    }
    sock->write(QByteArray::fromStdString(http_response(200, mime_for(*file), body, extra)));
    sock->disconnectFromHost();
}

void BridgeServer::serve_plugin_asset(QTcpSocket* sock, const HttpRequest& req) {
    // Root resolved per call, like serve_static does with the ui dir.
    char* pdir = obs_module_config_path("plugins");
    std::filesystem::path root = pdir ? pdir : "";
    if (pdir) bfree(pdir);
    auto file = resolve_plugin_asset(root, req.path);
    if (!file) {
        sock->write(QByteArray::fromStdString(http_response(404, "text/plain", "not found")));
        sock->disconnectFromHost();
        return;
    }
    QFile f(QString::fromStdString(file->string()));
    if (!f.open(QIODevice::ReadOnly)) {
        sock->write(QByteArray::fromStdString(http_response(404, "text/plain", "not found")));
        sock->disconnectFromHost();
        return;
    }
    // No token or LAN-url injection here: that is index.html's business only.
    sock->write(QByteArray::fromStdString(
        http_response(200, mime_for(*file), f.readAll().toStdString())));
    sock->disconnectFromHost();
}

void BridgeServer::begin_serve_media(QPointer<QTcpSocket> sock, const HttpRequest& req) {
    auto it = req.query.find("cue");
    std::string cue_id = it != req.query.end() ? it->second : std::string();
    // The show lives on the engine thread (same hop as api_snapshot). Read the
    // target there, then serve the file back on the Qt thread.
    engine_.post([this, sock, cue_id](spectra::Engine& e) {
        std::string target;
        if (const spectra::Cue* c = e.show().find_cue(cue_id)) target = c->target;
        QMetaObject::invokeMethod(this, [this, sock, target] {
            if (!sock) return;                       // client left
            if (target.empty()) {
                sock->write(QByteArray::fromStdString(
                    http_response(404, "text/plain", "not found")));
                sock->disconnectFromHost();
                return;
            }
            serve_media(sock, std::filesystem::path(target));
        }, Qt::QueuedConnection);
    });
}

void BridgeServer::begin_serve_peaks(QPointer<QTcpSocket> sock, const HttpRequest& req) {
    auto it = req.query.find("cue");
    const std::string cue_id = it != req.query.end() ? it->second : std::string();
    const auto num = [&req](const char* key, long long fallback) -> long long {
        auto it = req.query.find(key);
        if (it == req.query.end()) return fallback;
        return std::strtoll(it->second.c_str(), nullptr, 10);
    };
    std::size_t bins = 800;
    const long long want_bins = num("bins", 800);
    if (want_bins > 0 && want_bins <= 20000) bins = static_cast<std::size_t>(want_bins);
    // A zoomed view asks for one span at one width; the default is the whole
    // file, which is what the first draw wants.
    const long long from = num("from", 0);
    const long long to = num("to", -1);
    const int channel = static_cast<int>(num("ch", -1));
    // Same hop as the media route: the show is the engine thread's.
    engine_.post([this, sock, cue_id, bins, from, to, channel](spectra::Engine& e) {
        std::string target;
        if (const spectra::Cue* c = e.show().find_cue(cue_id)) target = c->target;
        if (target.empty() || !peaks_) {
            QMetaObject::invokeMethod(this, [sock] {
                if (!sock) return;
                sock->write(QByteArray::fromStdString(
                    http_response(404, "text/plain", "not found")));
                sock->disconnectFromHost();
            }, Qt::QueuedConnection);
            return;
        }
        // Decoding a whole file takes as long as it takes, and the Qt thread is
        // where every other request is answered. It does not happen there.
        std::thread([this, sock, target, bins, from, to, channel] {
            nlohmann::json body = peaks_(target, bins, from, to, channel);
            QMetaObject::invokeMethod(this, [sock, body = std::move(body)] {
                if (!sock) return;
                sock->write(QByteArray::fromStdString(
                    http_response(200, "application/json", body.dump())));
                sock->disconnectFromHost();
            }, Qt::QueuedConnection);
        }).detach();
    });
}

void BridgeServer::serve_media(QPointer<QTcpSocket> sock, const std::filesystem::path& path) {
    if (!sock) return;
    QFile f(QString::fromStdString(path.string()));
    if (!f.open(QIODevice::ReadOnly)) {
        sock->write(QByteArray::fromStdString(http_response(404, "text/plain", "not found")));
        sock->disconnectFromHost();
        return;
    }
    std::string body = f.readAll().toStdString();   // binary bytes in std::string
    sock->write(QByteArray::fromStdString(http_response(200, mime_for(path), body)));
    sock->disconnectFromHost();
}

void BridgeServer::respond(QPointer<QTcpSocket> sock, const CommandResult& r) {
    if (!r.ok)
        obs_log(LOG_WARNING, "spectra: cmd failed: %s", r.error.c_str());
    if (!sock) return;
    sock->write(QByteArray::fromStdString(
        http_response(200, "application/json", result_json(r).dump())));
    sock->disconnectFromHost();
}

void BridgeServer::begin_open_show(QPointer<QTcpSocket> sock, const nlohmann::json& body) {
    // Dialog on the Qt main thread (we are already on it), then load on the
    // engine thread, then answer back on the Qt thread.
    std::string path = body.value("path", std::string());
    bool force = body.value("force", false);
    QWidget* main = static_cast<QWidget*>(obs_frontend_get_main_window());
    if (path.empty()) {
        if (dialog_open_) { respond(sock, {false, "dialog_busy"}); return; }
        QString sel;
        { DialogGuard g{dialog_open_};
          sel = QFileDialog::getOpenFileName(main, "Open show", QString(),
                                             "Spectra shows (*.spectra)"); }
        if (sel.isEmpty()) { respond(sock, {false, "cancelled"}); return; }
        path = sel.toStdString();
    }
    if (open_show_needs_autosave_answer(body, spectra::has_newer_autosave(path))) {
        // Recovery, asked of whoever sent the command and not of
        // whoever happens to be at the machine: the caller re-sends with
        // from_autosave. The resolved path travels back so that answer needs no
        // second file dialog -- the one above, if it ran, already picked it.
        CommandResult ask{false, "autosave_newer"};
        ask.data = {{"path", path}};
        respond(sock, ask);
        return;
    }
    bool from_autosave = body.value("from_autosave", false);
    engine_.post([this, sock, path, force, from_autosave](spectra::Engine& e) {
        BridgeContext ctx{e, buses_, session_, osc_, midi_, http_};
        std::vector<spectra::RelinkEntry> relinked;
        CommandResult r = open_show_on_engine(ctx, path, force, from_autosave, &relinked);
        for (const auto& rl : relinked)
            obs_log(LOG_INFO, "spectra: relinked cue %s: %s -> %s", rl.cue_id.c_str(),
                    rl.old_target.c_str(), rl.new_target.c_str());
        QMetaObject::invokeMethod(this, [this, sock, r] { respond(sock, r); },
                                  Qt::QueuedConnection);
    });
}

void BridgeServer::begin_save_show(QPointer<QTcpSocket> sock, const nlohmann::json& body) {
    bool save_as = body.value("save_as", false);
    std::optional<std::filesystem::path> path;
    if (body.contains("path")) path = std::filesystem::path(body["path"].get<std::string>());
    if (save_as && !path) {
        if (dialog_open_) { respond(sock, {false, "dialog_busy"}); return; }
        QWidget* main = static_cast<QWidget*>(obs_frontend_get_main_window());
        QString sel;
        { DialogGuard g{dialog_open_};
          sel = QFileDialog::getSaveFileName(main, "Save show", QString(),
                                             "Spectra shows (*.spectra)"); }
        if (sel.isEmpty()) { respond(sock, {false, "cancelled"}); return; }
        // Each show owns a folder (holding the .spectra and media/); wrap the
        // picked name in a folder of its own name and create it.
        std::filesystem::path bundled = show_bundle_path(sel.toStdString());
        std::error_code ec;
        std::filesystem::create_directories(bundled.parent_path(), ec);
        path = bundled;
    }
    engine_.post([this, sock, path](spectra::Engine& e) {
        BridgeContext ctx{e, buses_, session_, osc_, midi_, http_};
        CommandResult r = save_show_on_engine(ctx, path);
        // `need_path` travels back instead of turning into a Save As dialog the
        // caller never asked for: a plain save_show is a non-interactive command
        // and must answer as one. The panel re-sends with save_as.
        QMetaObject::invokeMethod(this, [this, sock, r] { respond(sock, r); },
                                  Qt::QueuedConnection);
    });
}

void BridgeServer::begin_pick_file(QPointer<QTcpSocket> sock, const nlohmann::json& body) {
    std::string filters = body.value("filters", std::string());
    QString qf = filters.empty() ? "All files (*.*)"
                                 : QString::fromStdString("Files (" + filters + ")");
    if (dialog_open_) { respond(sock, {false, "dialog_busy"}); return; }
    QWidget* main = static_cast<QWidget*>(obs_frontend_get_main_window());
    QString sel;
    { DialogGuard g{dialog_open_};
      sel = QFileDialog::getOpenFileName(main, "Choose file", QString(), qf); }
    if (sel.isEmpty()) { respond(sock, {false, "cancelled"}); return; }
    CommandResult r{true, {}};
    r.data = {{"path", sel.toStdString()}};
    respond(sock, r);
}

void BridgeServer::begin_import_media(QPointer<QTcpSocket> sock, const nlohmann::json& body) {
    std::string show_path = body.value("show_path", std::string());
    if (show_path.empty()) { respond(sock, {false, "unsaved"}); return; }
    std::string filters = body.value("filters", std::string());
    QString qf = filters.empty() ? "All files (*.*)"
                                 : QString::fromStdString("Files (" + filters + ")");
    if (dialog_open_) { respond(sock, {false, "dialog_busy"}); return; }
    QWidget* main = static_cast<QWidget*>(obs_frontend_get_main_window());
    QString sel;
    { DialogGuard g{dialog_open_};
      sel = QFileDialog::getOpenFileName(main, "Import media", QString(), qf); }
    if (sel.isEmpty()) { respond(sock, {false, "cancelled"}); return; }

    std::filesystem::path show_dir = std::filesystem::path(show_path).parent_path();
    ImportResult res = import_into_show(sel.toStdString(), show_dir);
    if (!res.ok) { respond(sock, {false, "copy_failed"}); return; }

    CommandResult r{true, {}};
    r.data = {{"target", res.target.string()},
              {"name", res.name},
              {"copied", res.copied}};
    respond(sock, r);
}

void BridgeServer::deliver_event(const spectra::Event& e) {
    if (!throttle_.allow(e)) return;
    if (sse_clients_.empty()) { ++next_event_id_; return; }  // no client: drop
    write_frame(sse_frame(e, next_event_id_++));
}

void BridgeServer::broadcast_json(const std::string& data) {
    if (sse_clients_.empty()) { ++next_event_id_; return; }
    write_frame(sse_frame_json(data, next_event_id_++));
}

void BridgeServer::write_frame(const std::string& frame) {
    QByteArray bytes = QByteArray::fromStdString(frame);
    bool any_dead = false;
    for (auto& c : sse_clients_) {
        if (c.sock && c.sock->state() == QAbstractSocket::ConnectedState) {
            c.sock->write(bytes);
            c.sock->flush();
        } else {
            any_dead = true;
        }
    }
    if (any_dead)
        sse_clients_.erase(std::remove_if(sse_clients_.begin(), sse_clients_.end(),
                                          [](const SseClient& c) {
                                              return !c.sock ||
                                                     c.sock->state() != QAbstractSocket::ConnectedState;
                                          }),
                           sse_clients_.end());
}

void BridgeServer::push_plugin_event(const std::string& client_id, const nlohmann::json& payload) {
    if (client_id.empty()) return;
    plugin_events_.push(client_id, payload);
    // One hop per burst, not per event. exchange() means a thousand datagrams
    // arriving inside a single tick post exactly one invoke between them.
    if (plugin_flush_armed_.exchange(true)) return;
    QMetaObject::invokeMethod(this, [this] {
        if (plugin_flush_timer_) plugin_flush_timer_->start();
        else flush_plugin_events();
    }, Qt::QueuedConnection);
}

// Qt thread only: called by the flush timer.
void BridgeServer::flush_plugin_events() {
    plugin_flush_armed_.store(false);
    for (const auto& batch : plugin_events_.drain()) {
        std::string frames;
        for (const auto& ev : batch.events)
            frames += sse_frame_json(dump_for_wire(ev), next_event_id_++);
        // One write and one flush for the whole batch: the per-event pair was
        // the cost that made a high-rate listener expensive on this thread.
        write_to(batch.client, frames);
    }
    // Anything that arrived while draining rearms us; without this a burst that
    // straddles the tick would sit until the next push woke the timer.
    //
    // The timer is checked BEFORE the exchange on purpose: with the operands the
    // other way round, a null timer would leave the flag latched at true and
    // every later push would short-circuit, so nothing would ever be delivered
    // again.
    if (plugin_flush_timer_ && !plugin_events_.empty() && !plugin_flush_armed_.exchange(true))
        plugin_flush_timer_->start();
}

// An id nobody is listening on consumes an event id and writes nothing: the
// counter is shared by every stream, and skipping it would desync the numbering
// between panels.
void BridgeServer::write_to(const std::string& client_id, const std::string& frame) {
    QByteArray bytes = QByteArray::fromStdString(frame);
    for (auto& c : sse_clients_) {
        if (c.client_id != client_id) continue;
        if (c.sock && c.sock->state() == QAbstractSocket::ConnectedState) {
            c.sock->write(bytes);
            c.sock->flush();
        }
    }
}

std::string BridgeServer::client_id_of(QTcpSocket* sock) const {
    for (const auto& c : sse_clients_)
        if (c.sock == sock) return c.client_id;
    return {};
}

}  // namespace spectra::host
