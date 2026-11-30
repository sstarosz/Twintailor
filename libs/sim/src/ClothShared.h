#pragma once
// What the cloth's own sources share.
//
//   if (firstOf_[panel] == none) continue;   // the panel has no cloth

#include <cstdint>

namespace twintailor::sim {

inline constexpr std::uint32_t none = 0xFFFFFFFFU;   // as a panel's first particle: it has none
inline constexpr double stepSeconds = 1.0 / 60.0;  // how far Cloth::step moves time on
inline constexpr double floorHeight = 0.0;         // where the floor is, up from y = 0
inline constexpr double closedWithin = 0.2;        // cm: a stitch this short is closed

} // namespace twintailor::sim
