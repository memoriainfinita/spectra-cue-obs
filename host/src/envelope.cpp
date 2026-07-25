// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/envelope.h>

namespace spectra::host {

static double clamp01(double v) { return v < 0.0 ? 0.0 : v > 1.0 ? 1.0 : v; }

double envelope_gain(const std::vector<EnvPoint>& p, spectra::Ms pos) {
    if (p.empty()) return 1.0;
    if (pos <= p.front().pos) return clamp01(p.front().level);
    if (pos >= p.back().pos) return clamp01(p.back().level);
    for (std::size_t i = 1; i < p.size(); ++i) {
        if (pos <= p[i].pos) {
            const EnvPoint& a = p[i - 1];
            const EnvPoint& b = p[i];
            long long span = (b.pos - a.pos).count();
            if (span <= 0) return clamp01(b.level);   // coincident -> later wins
            double t = static_cast<double>((pos - a.pos).count()) / static_cast<double>(span);
            return clamp01(a.level + (b.level - a.level) * t);
        }
    }
    return clamp01(p.back().level);
}

}  // namespace spectra::host
