#pragma once

#include <cstdint>

namespace twintailor {

// What a number measures, so that it is shown and typed with its unit:
// 96 cm, 25°, 66.7 % (a fraction: 0.667), or a plain number.
enum class Unit : uint8_t { Length, Angle, Fraction, None };

inline namespace literals {

constexpr double operator""_cm(long double v) { return static_cast<double>(v); }
constexpr double operator""_cm(unsigned long long v) { return static_cast<double>(v); }
constexpr double operator""_mm(long double v) { return static_cast<double>(v) / 10.0; }
constexpr double operator""_mm(unsigned long long v) { return static_cast<double>(v) / 10.0; }
constexpr double operator""_deg(long double v) { return static_cast<double>(v); }
constexpr double operator""_deg(unsigned long long v) { return static_cast<double>(v); }

}  // namespace literals
}  // namespace twintailor
