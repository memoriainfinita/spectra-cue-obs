// SPDX-License-Identifier: GPL-3.0
#include "bridge_server.h"

#include <spectra_host/bridge_commands.h>
#include <spectra_host/bridge_routes.h>
#include <spectra_host/bridge_snapshot.h>

#include <obs-module.h>
#include <obs-frontend-api.h>
#include <plugin-support.h>   // obs_log

#include <algorithm>

#include <QFileDialog>
#include <QFile>
#include <QMetaObject>
#include <QRandomGenerator>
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
}  // namespace

BridgeServer::BridgeServer(spectra::EngineThread& engine, spectra::EventBus& bus,
                           QObject* parent)
    : QObject(parent), engine_(engine), bus_(bus), token_(random_token()) {}

BridgeServer::~BridgeServer() { shutdown(); }

void BridgeServer::shutdown() {
    if (bus_subscription_) { bus_.unsubscribe(bus_subscription_); bus_subscription_ = 0; }
    for (auto& c : sse_clients_)
        if (c) c->close();
    sse_clients_.clear();
    if (server_) server_->close();
}

bool BridgeServer::start() {
    server_ = new QTcpServer(this);
    QObject::connect(server_, &QTcpServer::newConnection, this,
                     &BridgeServer::on_new_connection);
    if (!server_->listen(QHostAddress::LocalHost, 0)) return false;

    // EventBus fires on the engine thread (events.h:61-64): hop to the Qt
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
    if (st == S::too_large || st == S::bad) {
        sock->write(QByteArray::fromStdString(
            http_response(400, "application/json", "{\"ok\":false,\"error\":\"bad request\"}")));
        sock->disconnectFromHost();
        return;
    }
    handle(sock, it->second.take());
}

void BridgeServer::handle(QTcpSocket* sock, const HttpRequest& req) {
    switch (route_request(req, token_)) {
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
        sock->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
                    "Cache-Control: no-cache\r\nConnection: keep-alive\r\n\r\n");
        sock->flush();
        buffers_.erase(sock);   // stream socket: no further requests parsed on it
        sse_clients_.push_back(sock);
        return;   // held open; cleaned up via disconnected/QPointer
    }
    case Route::api_snapshot: {
        QPointer<QTcpSocket> guard(sock);
        engine_.post([this, guard](spectra::Engine& e) {
            nlohmann::json snap = snapshot_json(e);   // engine thread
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
        if (body.value("cmd", std::string()) == "open_show") {
            begin_open_show(QPointer<QTcpSocket>(sock), body);
            return;
        }
        QPointer<QTcpSocket> guard(sock);
        engine_.post([this, guard, body](spectra::Engine& e) {
            CommandResult r = apply_command(e, body);   // engine thread
            QMetaObject::invokeMethod(this, [guard, r] {
                if (!r.ok)   // spec: malformed/unknown -> {"ok":false} + log
                    obs_log(LOG_WARNING, "spectra: cmd failed: %s", r.error.c_str());
                if (!guard) return;
                guard->write(QByteArray::fromStdString(
                    http_response(200, "application/json", result_json(r).dump())));
                guard->disconnectFromHost();
            }, Qt::QueuedConnection);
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
    if (file->filename() == "index.html") body = inject_token(std::move(body), token_);
    sock->write(QByteArray::fromStdString(http_response(200, mime_for(*file), body)));
    sock->disconnectFromHost();
}

void BridgeServer::begin_open_show(QPointer<QTcpSocket> sock, const nlohmann::json& body) {
    // Dialog on the Qt main thread (we are already on it), then load on the
    // engine thread, then answer back on the Qt thread (spec: cruce de hilos).
    std::string path = body.value("path", std::string());
    if (path.empty()) {
        QWidget* main = static_cast<QWidget*>(obs_frontend_get_main_window());
        QString sel = QFileDialog::getOpenFileName(main, "Open show", QString(),
                                                   "Spectra shows (*.spectra)");
        if (sel.isEmpty()) {
            if (sock)
                sock->write(QByteArray::fromStdString(http_response(
                    200, "application/json",
                    result_json({false, "cancelled"}).dump())));
            if (sock) sock->disconnectFromHost();
            return;
        }
        path = sel.toStdString();
    }
    engine_.post([this, sock, path](spectra::Engine& e) {
        CommandResult r = open_show_on_engine(e, path);
        QMetaObject::invokeMethod(this, [sock, r] {
            if (!sock) return;
            sock->write(QByteArray::fromStdString(
                http_response(200, "application/json", result_json(r).dump())));
            sock->disconnectFromHost();
        }, Qt::QueuedConnection);
    });
}

void BridgeServer::deliver_event(const spectra::Event& e) {
    if (!throttle_.allow(e)) return;
    if (sse_clients_.empty()) { ++next_event_id_; return; }  // no client: drop (spec)
    std::string frame = sse_frame(e, next_event_id_++);
    QByteArray bytes = QByteArray::fromStdString(frame);
    bool any_dead = false;
    for (auto& c : sse_clients_) {
        if (c && c->state() == QAbstractSocket::ConnectedState) {
            c->write(bytes);
            c->flush();
        } else {
            any_dead = true;
        }
    }
    if (any_dead)
        sse_clients_.erase(std::remove_if(sse_clients_.begin(), sse_clients_.end(),
                                          [](const QPointer<QTcpSocket>& c) {
                                              return !c || c->state() != QAbstractSocket::ConnectedState;
                                          }),
                           sse_clients_.end());
}

}  // namespace spectra::host
