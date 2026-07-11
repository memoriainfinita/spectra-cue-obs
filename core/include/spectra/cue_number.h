// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace spectra {

// Decimal orderable cue number ("1", "1.5", "2.75").
// Stored normalized: integer part + fraction digits without trailing zeros,
// so 2.10 == 2.1 and comparison is numeric.
class CueNumber {
public:
    CueNumber() = default;
    static std::optional<CueNumber> parse(const std::string& text);
    std::string str() const;

    // Strictly-between number for inserting cues; nullopt when a >= b.
    static std::optional<CueNumber> between(const CueNumber& a, const CueNumber& b);

    bool operator==(const CueNumber& o) const { return integer_ == o.integer_ && fraction_ == o.fraction_; }
    bool operator!=(const CueNumber& o) const { return !(*this == o); }
    bool operator<(const CueNumber& o) const;
    bool operator>(const CueNumber& o) const { return o < *this; }
    bool operator<=(const CueNumber& o) const { return !(o < *this); }
    bool operator>=(const CueNumber& o) const { return !(*this < o); }

private:
    std::int64_t integer_{0};
    std::string fraction_;  // decimal digits, no trailing zeros
};

std::vector<CueNumber> renumber(std::size_t count, std::int64_t start, std::int64_t step);

// Digit run for child k (1-based) of n siblings in hierarchical renumbering.
// Width grows with n; suffixes never end in '0' (decimal normalization strips
// trailing zeros, which would merge branches when nesting deeper).
std::string child_suffix(std::size_t k, std::size_t n);

}  // namespace spectra
