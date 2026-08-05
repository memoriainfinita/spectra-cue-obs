// SPDX-License-Identifier: GPL-3.0
#include "real_http_sender.h"

#include <QByteArray>
#include <QMetaObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QString>
#include <QUrl>

#include <spectra_host/http_request.h>

namespace spectra::host {

static QByteArray qb(const std::string& s) {
    return QByteArray(s.data(), static_cast<qsizetype>(s.size()));
}

RealHttpSender::RealHttpSender(
    std::function<void(const std::string&, const std::string&)> error_sink)
    : qnam_(new QNetworkAccessManager()), error_sink_(std::move(error_sink)) {}

RealHttpSender::~RealHttpSender() { delete qnam_; }  // GUI thread; cancels pending replies

void RealHttpSender::set_destinations(const std::vector<spectra::HttpDestination>& dests) {
    map_.clear();
    for (const auto& d : dests) map_[d.id] = d;
}

bool RealHttpSender::send(const std::string& dest_id, const http_request::HttpCall& call,
                          const std::string& cue_id) {
    auto it = map_.find(dest_id);
    if (it == map_.end()) return false;
    http_request::ResolvedRequest req = http_request::resolve(it->second, call);
    // The cue's error rule, unchanged and kept in one place: a transport failure
    // AND any non-2xx status are both failures of a cue, because a cue has
    // nobody to hand a status to. The capability path deliberately does not
    // share this rule; it forwards the status.
    const std::string method = req.method;
    const std::string url = req.url;
    std::string cid = cue_id;
    HttpDone done = [this, cid, method, url](const HttpReply& reply) {
        if (!reply.error.empty())
            error_sink_(cid, "http " + method + " " + url + " -> " + reply.error);
        else if (reply.status < 200 || reply.status >= 300)
            error_sink_(cid, "http " + method + " " + url + " -> " + std::to_string(reply.status));
    };
    // Marshal to the GUI thread where qnam_ lives.
    QMetaObject::invokeMethod(qnam_, [this, req, done]() { fire(req, done); },
                              Qt::QueuedConnection);
    return true;
}

// Already on the GUI thread: the bridge serves plugin_call there, which is where
// qnam_ lives, so this needs no marshal (unlike send(), which comes in from the
// engine).
void RealHttpSender::send_raw(const http_request::ResolvedRequest& req, HttpDone done) {
    fire(req, std::move(done));
}

void RealHttpSender::fire(const http_request::ResolvedRequest& req, HttpDone done) {
    QNetworkRequest qreq{QUrl(QString::fromStdString(req.url))};
    for (const auto& h : req.headers)
        qreq.setRawHeader(qb(h.name), qb(h.value));
    QNetworkReply* reply = qnam_->sendCustomRequest(qreq, qb(req.method), qb(req.body));
    // qnam_ as context: if it is destroyed, the connection is dropped safely.
    QObject::connect(reply, &QNetworkReply::finished, qnam_, [reply, done]() {
        HttpReply out;
        out.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError)
            out.error = reply->errorString().toStdString();
        else
            out.body = reply->readAll().toStdString();
        if (done) done(out);
        reply->deleteLater();
    });
}

}  // namespace spectra::host
