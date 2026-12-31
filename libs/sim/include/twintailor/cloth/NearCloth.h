#pragma once
// Cloth that is near other cloth or near itself: found, and nothing done with it.

#include <array>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

#include "twintailor/core/Math.h"

namespace twintailor::cloth {

struct ClothSurface {
    std::span<const Vec3> positions;                     // of its particles
    std::span<const std::array<uint32_t, 3>> triangles;  // by their particles
    std::span<const uint32_t> pieceOfTriangle;           // none: all are of piece 0
    std::span<const double> thicknessOfPiece;            // cm, of each piece's fabric
};

// The two ways cloth meets cloth: a particle comes near a triangle, or a side of a triangle near a side of another.
// A is the particle or the first side, B the triangle or the second side.
struct NearPair {
    enum class Kind : std::uint8_t { ParticleAndTriangle, SideAndSide };
    Kind kind = Kind::ParticleAndTriangle;
    uint32_t surfaceA = 0, surfaceB = 0;
    // A's particle and the three of B's triangle; or the two of A's side and the two of B's.
    std::array<uint32_t, 4> particles{};
    // How much of each of those particles A's nearest point and B's nearest point are: those of A add up to 1, and those
    // of B.
    std::array<double, 4> shares{};
    // What B is, and A where it is a side: the triangle, and for a side three times its triangle and which of its sides.
    // The same from step to step until a seam shuts, to know a pair again.
    uint32_t featureA = 0, featureB = 0;
    Vec3 fromBToA{};         // 1 long, between the two nearest points; B's normal where they are in one place
    double distance = 0.0;   // cm, between the two nearest points
    double thickness = 0.0;  // cm, that the two fabrics need between them: half of each
};

class NearCloth {
public:
    static constexpr float nothingNear = std::numeric_limits<float>::infinity();

    // Every pair that is nearer than its thickness and `beyondThickness` more, of all the surfaces together. A particle
    // with a triangle it is a corner of, and two sides that share a particle, are no pair.
    // O(triangles x log triangles) for the boxes, and what the pairs take. Asks for memory only while the cloth grows.
    void find(std::span<const ClothSurface> surfaces,
              double beyondThickness);

    const std::vector<NearPair>& pairs() const { return m_pairs; }
    // Pairs that the boxes let through and that were measured.
    std::size_t measured() const { return m_measured; }
    // Of each particle of a surface, in cm: the room between it and the nearest cloth of any of its pairs, less the
    // thickness. Under 0 where they are nearer than the thickness.
    std::span<const float> roomOfParticles(std::size_t surface) const { return m_rooms[surface]; }

private:
    struct Box {
        Vec3 low, high;
    };
    struct Node {
        Box box;
        uint32_t first = 0, count = 0;  // its triangles in m_order, for a leaf
        uint32_t left = 0, right = 0;   // nodes; 0 for a leaf
    };
    struct Item {
        uint32_t surface = 0, triangle = 0;
    };
    // What of a surface does not change while its triangles stay the same. A particle and a side are measured for one
    // of the triangles they are of only, the lowest.
    struct Known {
        std::vector<std::array<uint32_t, 3>> triangles;
        std::vector<uint32_t> firstTriangleOfParticle;
        std::vector<std::uint8_t> sidesItIsFirstOf;  // of each triangle: a bit for each side
    };

    std::vector<NearPair> m_pairs;
    std::size_t m_measured = 0;
    std::vector<std::vector<float>> m_rooms;
    std::vector<Known> m_known;
    std::vector<Item> m_items;
    std::vector<Box> m_boxes;      // of each item, wider by half of what it sees
    std::vector<Vec3> m_middles;   // of each item's box
    std::vector<uint32_t> m_order;
    std::vector<Node> m_nodes;
    std::vector<std::array<uint32_t, 2>> m_toDo;  // pairs of nodes

    void know(std::span<const ClothSurface> surfaces);
    uint32_t build(uint32_t first,
                   uint32_t count);
    void measure(std::span<const ClothSurface> surfaces,
                 uint32_t one,
                 uint32_t other,
                 double beyondThickness);
};

}  // namespace twintailor::cloth
