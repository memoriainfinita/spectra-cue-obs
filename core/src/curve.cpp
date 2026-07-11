// SPDX-License-Identifier: GPL-3.0
#include <spectra/curve.h>

#include <algorithm>

namespace spectra {

double curve_value(const Curve& c, double t) {
    t = std::clamp(t, 0.0, 1.0);
    switch (c.shape) {
    case Curve::Shape::linear:
        return t;
    case Curve::Shape::ease_in:
        return t * t;
    case Curve::Shape::ease_out:
        return 1.0 - (1.0 - t) * (1.0 - t);
    case Curve::Shape::s_curve:
        return t * t * (3.0 - 2.0 * t);  // smoothstep
    case Curve::Shape::custom: {
        if (c.points.empty()) return t;
        if (t <= c.points.front().first) return c.points.front().second;
        for (size_t i = 1; i < c.points.size(); ++i) {
            if (t <= c.points[i].first) {
                auto [t0, v0] = c.points[i - 1];
                auto [t1, v1] = c.points[i];
                if (t1 == t0) return v1;
                double f = (t - t0) / (t1 - t0);
                return v0 + f * (v1 - v0);
            }
        }
        return c.points.back().second;
    }
    }
    return t;
}

nlohmann::json curve_to_json(const Curve& c) {
    static const char* names[] = {"linear", "ease_in", "ease_out", "s_curve", "custom"};
    nlohmann::json j;
    j["shape"] = names[static_cast<int>(c.shape)];
    j["points"] = nlohmann::json::array();
    for (auto& [t, v] : c.points) j["points"].push_back({t, v});
    return j;
}

Curve curve_from_json(const nlohmann::json& j) {
    Curve c;
    // A plain string is shorthand for {"shape": ...}: generic param editors
    // (inspector enum) commit the shape name alone.
    std::string shape = j.is_string() ? j.get<std::string>()
                                      : j.value("shape", "linear");
    if (shape == "ease_in") c.shape = Curve::Shape::ease_in;
    else if (shape == "ease_out") c.shape = Curve::Shape::ease_out;
    else if (shape == "s_curve") c.shape = Curve::Shape::s_curve;
    else if (shape == "custom") c.shape = Curve::Shape::custom;
    if (j.is_object())
        for (auto& p : j.value("points", nlohmann::json::array()))
            c.points.emplace_back(p.at(0).get<double>(), p.at(1).get<double>());
    return c;
}

}  // namespace spectra
