#pragma once

#include <cstdint>

namespace twintailor {

// What a number measures, so that it is shown and typed with its unit:
// 96 cm, 25°, 66.7 % (a fraction: 0.667), or a plain number.
enum class Unit : uint8_t { Length, Angle, Fraction, None };

// A length is kept in cm. Degrees and radians are both kept as they are: one is not turned into the other.
inline namespace literals {

constexpr double operator""_cm(long double v) { return static_cast<double>(v); }
constexpr double operator""_cm(unsigned long long v) { return static_cast<double>(v); }
constexpr double operator""_mm(long double v) { return static_cast<double>(v) / 10.0; }
constexpr double operator""_mm(unsigned long long v) { return static_cast<double>(v) / 10.0; }
constexpr double operator""_deg(long double v) { return static_cast<double>(v); }
constexpr double operator""_deg(unsigned long long v) { return static_cast<double>(v); }
constexpr double operator""_rad(long double v) { return static_cast<double>(v); }
constexpr double operator""_s(long double v) { return static_cast<double>(v); }
constexpr double operator""_cm_per_s(long double v) { return static_cast<double>(v); }
constexpr double operator""_cm_per_s2(long double v) { return static_cast<double>(v); }
constexpr double operator""_rad_per_s(long double v) { return static_cast<double>(v); }
constexpr double operator""_g_per_cm3(long double v) { return static_cast<double>(v); }

}  // namespace literals
}  // namespace twintailor
