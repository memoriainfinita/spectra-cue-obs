// SPDX-License-Identifier: GPL-3.0
#include <spectra/cue_number.h>

#include <algorithm>
#include <cctype>

namespace spectra {

std::optional<CueNumber> CueNumber::parse(const std::string& text) {
    if (text.empty()) return std::nullopt;
    auto dot = text.find('.');
    std::string int_part = text.substr(0, dot);
    std::string frac_part = dot == std::string::npos ? "" : text.substr(dot + 1);
    if (int_part.empty()) return std::nullopt;
    if (dot != std::string::npos && frac_part.empty()) return std::nullopt;
    auto all_digits = [](const std::string& s) {
        return std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isdigit(c); });
    };
    if (!all_digits(int_part) || !all_digits(frac_part)) return std::nullopt;

    CueNumber n;
    try {
        n.integer_ = std::stoll(int_part);
    } catch (...) {
        return std::nullopt;
    }
    while (!frac_part.empty() && frac_part.back() == '0') frac_part.pop_back();
    n.fraction_ = frac_part;
    return n;
}

std::string CueNumber::str() const {
    std::string s = std::to_string(integer_);
    if (!fraction_.empty()) s += "." + fraction_;
    return s;
}

bool CueNumber::operator<(const CueNumber& o) const {
    if (integer_ != o.integer_) return integer_ < o.integer_;
    // Pad fractions to equal width, compare as digit strings.
    std::string a = fraction_, b = o.fraction_;
    size_t w = std::max(a.size(), b.size());
    a.resize(w, '0');
    b.resize(w, '0');
    return a < b;
}

std::optional<CueNumber> CueNumber::between(const CueNumber& a, const CueNumber& b) {
    if (!(a < b)) return std::nullopt;
    // Whole number strictly between the integer parts, if there is one.
    if (b.integer_ - a.integer_ >= 2) {
        CueNumber m;
        m.integer_ = a.integer_ + 1;
        return m;
    }
    // Work on the fraction as an integer over 10^w.
    std::string fa = a.fraction_, fb = b.fraction_;
    size_t w = std::max(fa.size(), fb.size());
    fa.resize(w, '0');
    fb.resize(w, '0');
    long long va = w == 0 ? 0 : std::stoll(fa);
    long long vb;
    long long scale = 1;
    for (size_t i = 0; i < w; ++i) scale *= 10;
    if (b.integer_ > a.integer_) {
        vb = scale;  // b acts as a.integer_ + 1.0
    } else {
        vb = w == 0 ? 0 : std::stoll(fb);
    }
    if (vb - va < 2) {  // no room: add one digit of precision
        va *= 10;
        vb *= 10;
        scale *= 10;
        ++w;
    }
    long long mid = va + (vb - va) / 2;
    std::string digits = std::to_string(mid);
    if (digits.size() < w) digits.insert(0, w - digits.size(), '0');
    CueNumber m;
    m.integer_ = a.integer_;
    m.fraction_ = digits;
    while (!m.fraction_.empty() && m.fraction_.back() == '0') m.fraction_.pop_back();
    return m;
}

std::vector<CueNumber> renumber(std::size_t count, std::int64_t start, std::int64_t step) {
    std::vector<CueNumber> out;
    out.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        auto n = CueNumber::parse(std::to_string(start + static_cast<std::int64_t>(i) * step));
        out.push_back(*n);
    }
    return out;
}

std::string child_suffix(std::size_t k, std::size_t n) {
    // Suffixes count 1..9, 11..19, 21..: the last digit cycles 1-9 so no
    // suffix ends in '0'. Capacity per width w is 9 * 10^(w-1).
    std::size_t value = (k - 1) / 9 * 10 + (k - 1) % 9 + 1;
    std::size_t width = 1, capacity = 9;
    while (capacity < n) { ++width; capacity *= 10; }
    std::string s = std::to_string(value);
    return std::string(width > s.size() ? width - s.size() : 0, '0') + s;
}

}  // namespace spectra
