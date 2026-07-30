// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/http_cue.h>

#include <set>

namespace spectra::host {

using nlohmann::json;

namespace {
const std::set<std::string>& methods() {
    static const std::set<std::string> m{"GET", "POST", "PUT", "PATCH", "DELETE"};
    return m;
}

class HttpCueInstance : public spectra::CueInstance {
public:
    HttpCueInstance(HttpSender& sender, std::string cue_id, json params,
                    spectra::CueTypeCallbacks cb)
        : sender_(sender), cue_id_(std::move(cue_id)),
          params_(std::move(params)), cb_(std::move(cb)) {}

    bool start() override {
        const std::string dest = params_.value("destination", "");
        http_request::HttpCall call;
        call.method = params_.value("method", "GET");
        call.path = params_.value("path", "");
        call.body = params_.value("body", "");
        for (const auto& h : params_.value("headers", json::array()))
            call.headers.push_back({h.value("name", ""), h.value("value", "")});
        if (!sender_.send(dest, call, cue_id_) && cb_.on_error)
            cb_.on_error("http: unknown destination '" + dest + "'");
        if (cb_.on_finished) cb_.on_finished();
        return true;
    }
    void stop() override {}
    void pause() override {}
    void resume() override {}
    void fade_to(const std::string&, double, const spectra::Curve&, spectra::Ms) override {}
    std::optional<spectra::Ms> duration() const override { return spectra::Ms{0}; }

private:
    HttpSender& sender_;
    std::string cue_id_;
    json params_;
    spectra::CueTypeCallbacks cb_;
};
}  // namespace

spectra::PropertyDescriptor HttpCueType::descriptor() const {
    spectra::PropertyDescriptor d;
    d.properties = {
        {"destination", "Destination", "http_destination", nlohmann::json::object()},
        {"method", "Method", "enum",
         {{"values", {"GET", "POST", "PUT", "PATCH", "DELETE"}}}},
        {"path", "Path", "string", nlohmann::json::object()},
        {"headers", "Headers", "http_headers", nlohmann::json::object()},
        {"body", "Body", "text", nlohmann::json::object()},
    };
    return d;
}

nlohmann::json HttpCueType::default_params() const {
    return {{"method", "GET"}, {"path", "/"},
            {"headers", nlohmann::json::array()}, {"body", ""}};
}

bool HttpCueType::validate(const spectra::Cue& cue) const {
    if (!cue.params.is_object()) return false;
    const std::string dest = cue.params.value("destination", "");
    const std::string method = cue.params.value("method", "");
    if (dest.empty()) return false;
    if (methods().find(method) == methods().end()) return false;
    if (cue.params.contains("headers")) {
        const auto& hs = cue.params["headers"];
        if (!hs.is_array()) return false;
        for (const auto& h : hs)
            if (!h.is_object() || !h.contains("name")) return false;
    }
    return true;
}

std::unique_ptr<spectra::CueInstance> HttpCueType::create_instance(
    const spectra::Cue& cue, spectra::CueTypeCallbacks callbacks) {
    return std::make_unique<HttpCueInstance>(sender_, cue.id, cue.params,
                                             std::move(callbacks));
}

}  // namespace spectra::host
