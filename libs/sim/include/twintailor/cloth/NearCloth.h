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
    std::span<const Vec2> middleOfTriangleInPattern;     // in its piece's flat pattern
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
    // What a search is made of, for finding what is slow.
    enum class Stage : std::uint8_t {
        Boxes,      // a box round each triangle
        Tree,       // the boxes of the tree, round the triangles as they are now
        Meeting,    // the triangles whose boxes meet
        Measuring,  // their particles, triangles and sides: how near
    };
    static constexpr std::size_t stages = 4;

    // Every pair that is nearer than its thickness and `beyondThickness` more, of all the surfaces together. A particle
    // with a triangle it is a corner of, and two sides that share a particle, are no pair.
    // O(triangles) for the boxes, and what the pairs take; O(triangles x log triangles) once for cloth it has not seen
    // or whose triangles are others, as after a seam shut. Asks for memory only then, and while the pairs get more.
    void find(std::span<const ClothSurface> surfaces,
              double beyondThickness);

    const std::vector<NearPair>& pairs() const { return m_pairs; }
    // Pairs that the boxes let through and that were measured.
    std::size_t measured() const { return m_measured; }
    std::size_t trianglesMet() const { return m_met.size(); }  // pairs of triangles whose boxes met
    const std::array<double, stages>& milliseconds() const { return m_milliseconds; }  // of the last search, by Stage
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
        uint32_t left = 0, right = 0;   // nodes, both after it; 0 for a leaf
    };
    // A triangle with what measuring it needs, side by side in memory.
    struct Item {
        uint32_t surface = 0, triangle = 0;
        std::array<uint32_t, 3> corners{};
        std::array<Vec3, 3> at{};
        Vec3 low, high;  // its box, no wider than it is
        double thickness = 0.0;
        std::uint8_t particlesItIsFirstOf = 0, sidesItIsFirstOf = 0;  // a bit for each
    };
    // What of a surface does not change while its triangles stay the same. A particle and a side are measured for one
    // of the triangles they are of only, the lowest.
    struct Known {
        std::vector<std::array<uint32_t, 3>> triangles;
        std::vector<uint32_t> firstTriangleOfParticle;
        std::vector<std::uint8_t> particlesItIsFirstOf, sidesItIsFirstOf;  // of each triangle: a bit for each corner, and side
    };

    std::vector<NearPair> m_pairs;
    std::size_t m_measured = 0;
    std::vector<std::vector<float>> m_rooms;
    std::vector<Known> m_known;
    std::vector<Item> m_items;
    std::vector<Box> m_boxes;      // of each item, wider by half of what it sees
    // A tree over the triangles of each piece of each surface, halved by where they lie in the piece's pattern: it is
    // the same whatever the cloth has done, and so is the order of the pairs. Only its boxes are fitted in a search.
    std::vector<uint32_t> m_order;
    std::vector<Node> m_nodes;
    std::vector<uint32_t> m_roots;
    std::vector<Vec2> m_inPattern;  // of each item, while the trees are made
    std::vector<std::array<uint32_t, 2>> m_toDo;  // pairs of nodes
    std::vector<std::array<uint32_t, 2>> m_met;   // pairs of items, the lower first
    std::array<double, stages> m_milliseconds{};

    bool know(std::span<const ClothSurface> surfaces);
    uint32_t build(uint32_t first,
                   uint32_t count);
    void measure(const Item& one,
                 const Item& other,
                 double beyondThickness);
    void keep(NearPair pair,
              Vec3 nearestOfA,
              Vec3 nearestOfB,
              const Item& b,
              double thickness);
};

}  // namespace twintailor::cloth
