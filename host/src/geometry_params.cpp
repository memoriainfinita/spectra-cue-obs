// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/geometry_params.h>

#include <string>

namespace spectra::host {

static Anchor anchor_parse(const std::string& s) {
    if (s == "top_left") return Anchor::top_left;
    if (s == "top_center") return Anchor::top_center;
    if (s == "top_right") return Anchor::top_right;
    if (s == "center_left") return Anchor::center_left;
    if (s == "center") return Anchor::center;
    if (s == "center_right") return Anchor::center_right;
    if (s == "bottom_left") return Anchor::bottom_left;
    if (s == "bottom_center") return Anchor::bottom_center;
    if (s == "bottom_right") return Anchor::bottom_right;
    return Anchor::center;
}

static FillMode fill_parse(const std::string& s) {
    if (s == "fill") return FillMode::fill;
    if (s == "stretch") return FillMode::stretch;
    return FillMode::fit;
}

GeometryParams geometry_params_from_cue(const spectra::Cue& cue) {
    GeometryParams g;
    const auto& j = cue.params;
    g.x = j.value("x", 0.0);
    g.y = j.value("y", 0.0);
    g.scale = j.value("scale", 1.0);
    g.rotation = j.value("rotation", 0.0);
    g.opacity = j.value("opacity", 1.0);
    g.anchor = anchor_parse(j.value("anchor", std::string()));
    g.fill = fill_parse(j.value("fill", std::string()));
    if (auto it = j.find("corners"); it != j.end() && it->is_array() && it->size() == 4) {
        auto pt = [&](std::size_t i, CornerPin::Pt fallback) {
            const auto& p = (*it)[i];
            if (p.is_array() && p.size() == 2)
                return CornerPin::Pt{p[0].get<double>(), p[1].get<double>()};
            return fallback;
        };
        g.corners.tl = pt(0, {0.0, 0.0});
        g.corners.tr = pt(1, {1.0, 0.0});
        g.corners.br = pt(2, {1.0, 1.0});
        g.corners.bl = pt(3, {0.0, 1.0});
    }
    return g;
}

}  // namespace spectra::host
