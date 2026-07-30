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
    std::string cid = cue_id;
    // Marshal to the GUI thread where qnam_ lives.
    QMetaObject::invokeMethod(qnam_, [this, req, cid]() { fire(req, cid); },
                              Qt::QueuedConnection);
    return true;
}

void RealHttpSender::fire(const http_request::ResolvedRequest& req, const std::string& cue_id) {
    QNetworkRequest qreq{QUrl(QString::fromStdString(req.url))};
    for (const auto& h : req.headers)
        qreq.setRawHeader(qb(h.name), qb(h.value));
    QNetworkReply* reply = qnam_->sendCustomRequest(qreq, qb(req.method), qb(req.body));
    // qnam_ as context: if it is destroyed, the connection is dropped safely.
    QObject::connect(reply, &QNetworkReply::finished, qnam_,
                     [this, reply, cue_id, method = req.method, url = req.url]() {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError) {
            error_sink_(cue_id, "http " + method + " " + url + " -> " +
                                reply->errorString().toStdString());
        } else if (status < 200 || status >= 300) {
            error_sink_(cue_id, "http " + method + " " + url + " -> " + std::to_string(status));
        }
        reply->deleteLater();
    });
}

}  // namespace spectra::host
