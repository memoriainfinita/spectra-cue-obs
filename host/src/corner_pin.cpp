// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/corner_pin.h>

#include <cmath>

namespace spectra::host {

namespace {
// Heckbert 1989: unit square (0,0)(1,0)(1,1)(0,1) -> quad tl,tr,br,bl. Row-major.
std::array<double, 9> square_to_quad(const CornerPin& c) {
    double x0 = c.tl.x, y0 = c.tl.y, x1 = c.tr.x, y1 = c.tr.y,
           x2 = c.br.x, y2 = c.br.y, x3 = c.bl.x, y3 = c.bl.y;
    double dx1 = x1 - x2, dx2 = x3 - x2, dx3 = x0 - x1 + x2 - x3;
    double dy1 = y1 - y2, dy2 = y3 - y2, dy3 = y0 - y1 + y2 - y3;
    double den = dx1 * dy2 - dx2 * dy1;
    double a, b, cc, d, e, f, g, h;
    if (std::abs(dx3) < 1e-12 && std::abs(dy3) < 1e-12) {
        a = x1 - x0; b = x2 - x1; cc = x0;
        d = y1 - y0; e = y2 - y1; f = y0; g = 0.0; h = 0.0;
    } else if (std::abs(den) < 1e-12) {
        return {1, 0, 0, 0, 1, 0, 0, 0, 1};  // degenerate -> identity
    } else {
        g = (dx3 * dy2 - dx2 * dy3) / den;
        h = (dx1 * dy3 - dx3 * dy1) / den;
        a = x1 - x0 + g * x1; b = x3 - x0 + h * x3; cc = x0;
        d = y1 - y0 + g * y1; e = y3 - y0 + h * y3; f = y0;
    }
    return {a, b, cc, d, e, f, g, h, 1.0};
}

std::array<double, 9> invert3(const std::array<double, 9>& m) {
    double det = m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) +
                 m[2] * (m[3] * m[7] - m[4] * m[6]);
    if (std::abs(det) < 1e-12) return {1, 0, 0, 0, 1, 0, 0, 0, 1};
    double s = 1.0 / det;
    return {(m[4] * m[8] - m[5] * m[7]) * s, (m[2] * m[7] - m[1] * m[8]) * s,
            (m[1] * m[5] - m[2] * m[4]) * s, (m[5] * m[6] - m[3] * m[8]) * s,
            (m[0] * m[8] - m[2] * m[6]) * s, (m[2] * m[3] - m[0] * m[5]) * s,
            (m[3] * m[7] - m[4] * m[6]) * s, (m[1] * m[6] - m[0] * m[7]) * s,
            (m[0] * m[4] - m[1] * m[3]) * s};
}
}  // namespace

std::array<float, 9> corner_pin_sample_matrix(const CornerPin& c) {
    auto inv = invert3(square_to_quad(c));
    std::array<float, 9> out{};
    for (int i = 0; i < 9; ++i) out[i] = static_cast<float>(inv[i]);
    return out;
}

bool corner_pin_is_identity(const CornerPin& c) {
    auto eq = [](double a, double b) { return std::abs(a - b) < 1e-9; };
    return eq(c.tl.x, 0) && eq(c.tl.y, 0) && eq(c.tr.x, 1) && eq(c.tr.y, 0) &&
           eq(c.br.x, 1) && eq(c.br.y, 1) && eq(c.bl.x, 0) && eq(c.bl.y, 1);
}

}  // namespace spectra::host
