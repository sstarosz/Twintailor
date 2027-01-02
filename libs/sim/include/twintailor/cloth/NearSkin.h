#pragma once
// Cloth that is near an edge or a corner of a body between its particles: found, and nothing done with it.

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "twintailor/cloth/NearCloth.h"
#include "twintailor/cloth/Scene.h"
#include "twintailor/core/Math.h"
#include "twintailor/core/Units.h"

namespace twintailor::sim {
class DistanceField;
}  // namespace twintailor::sim

namespace twintailor::cloth {

// A place of a triangle over a corner of the skin, or of a side of one over an edge of the skin.
struct OverSkin {
    enum class Kind : std::uint8_t { TriangleOverCorner, SideOverEdge };
    Kind kind = Kind::TriangleOverCorner;
    uint32_t feature = 0;  // the triangle, or three times it and which of its sides
    std::array<uint32_t, 3> particles{};
    std::array<double, 3> shares{};  // of each of them in that place; they add up to 1
    Vec3 outward{};                  // across both, 1 long
    Vec3 onSkin{};
    double height = 0.0_cm;  // of the place over the skin, along `outward`; under 0 where the skin comes through
};

class NearSkin {
public:
    // Each place that is lower over the skin than `seenFrom`, or comes so low on the way that is foreseen for its particles.
    // A plane holds each particle outside the skin (Plane), and between its particles cloth is straight: what it meets there is a
    // corner of the skin under a triangle, or an edge of it across a side. Of smooth skin these are as many as its triangles are
    // fine, but only those count that cloth, as it lies there, can rest on from outside: one or two for a triangle.
    // `sidesByTriangle` as NearCloth's. The body goes from where it `stands` to where it `arrives` while the particles go their
    // way; what is found is as it stands.
    // O(triangles), with one look into the distances for each, and O(log triangles of the skin) for one that is near it.
    std::span<const OverSkin> find(const ClothSurface& cloth,
                                   std::span<const std::uint8_t> sidesByTriangle,
                                   const sim::DistanceField& body,
                                   double seenFrom,
                                   const Pose& stands = {},
                                   const Pose& arrives = {});

private:
    std::vector<OverSkin> m_found;
};

}  // namespace twintailor::cloth
