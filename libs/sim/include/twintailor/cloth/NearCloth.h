#pragma once
// Cloth that is near other cloth or near itself: found, and nothing done with it.

#include <array>
#include <cstdint>
#include <limits>
#include <numbers>
#include <optional>
#include <span>
#include <tuple>
#include <vector>

#include "twintailor/core/Math.h"

namespace twintailor::cloth {

class CrossedCloth;

struct ClothSurface {
    std::span<const Vec3> positions;                                  // of its particles
    std::span<const std::array<uint32_t, 3>> triangles;               // by their particles
    std::span<const uint32_t> pieceOfTriangle;                        // none: all are of piece 0
    std::span<const double> thicknessOfPiece;                         // cm, of each piece's fabric
    std::span<const std::array<Vec2, 3>> cornersOfTriangleInPattern;  // in its piece's flat pattern, which does not lie over itself
    std::span<const Vec3> movesUntilNextSearch{};                     // of its particles, as far as is foreseen; none: it stays where it is
    // Of its particles, over 0 where something presses on one: it may be held back, and move less than is foreseen or
    // not at all. None: nothing presses on any.
    std::span<const float> pressedOn{};
    // Where its particles were the last time it was known what goes through what. None: it was not known before.
    std::span<const Vec3> positionsBefore{};
};

// The ways cloth meets cloth: a particle comes near a triangle, a side of a triangle near a side of another, or an inner
// point of a triangle near a triangle. A is the particle, the first side or the triangle of the inner point, B the
// triangle or the second side.
//
// What presses cloths apart are the pairs with pressesApart. The cloth of a triangle presses with its area, which three
// inner points stand for, and with its particles, which hold where it is bent, on the cloth that lies under them: not
// where the nearest point of the other triangle is on an open edge of its mesh, for there is no cloth beside it, and a
// push from there leans and drives the two apart. Sides press as they are. The other pairs say where cloth is, and
// that no triangle farther off is to press in their place.
struct NearPair {
    enum class Kind : std::uint8_t { ParticleAndTriangle, SideAndSide, PointAndTriangle };
    static constexpr std::size_t mostParticles = 6;
    Kind kind = Kind::ParticleAndTriangle;
    bool pressesApart = false;
    bool onAnOpenEdge = false;  // one of the two is, and the other is not
    uint32_t surfaceA = 0, surfaceB = 0;
    // A's particles and then B's: particlesOfA() of them and particlesOfB().
    std::array<uint32_t, mostParticles> particles{};
    // How much of each of those particles A's point and B's nearest point are: those of A add up to 1, and those of B.
    std::array<double, mostParticles> shares{};
    // What A and B are: a particle, a side as three times its triangle and which of its sides, an inner point as three
    // times its triangle and which of its points, or a triangle. The same from step to step until a seam shuts.
    uint32_t featureA = 0, featureB = 0;
    // 1 long, between the two points; B's normal where they are in one place. Of two sides, where one is over the
    // inside of a triangle of the other, that face's normal (NearCloth::faceUnder). Where one is on an open edge and the
    // other is not, the way the other faces there (NearCloth::facing).
    Vec3 fromBToA{};
    double distance = 0.0;   // cm, between the two points along fromBToA
    double thickness = 0.0;  // cm, that the two fabrics need between them: half of each

    std::size_t particlesOfA() const { return kind == Kind::ParticleAndTriangle ? 1 : kind == Kind::SideAndSide ? 2 : 3; }
    std::size_t particlesOfB() const { return kind == Kind::SideAndSide ? 2 : 3; }
};

// Two places of cloth that may not go through each other: a particle and a triangle, or two sides, that share no
// particle. What the pressure between cloths leaves out is here too: pairs on open edges, sides that are nearest at an
// end or run the same way, pairs that say the same as another, and those in cloth that lies open.
struct PairToProtect {
    enum class Kind : std::uint8_t { ParticleAndTriangle, SideAndSide };
    Kind kind = Kind::ParticleAndTriangle;
    uint32_t surfaceA = 0, surfaceB = 0;
    std::array<uint32_t, 4> particles{};  // A's particle and B's three, or A's two and B's two
    double distance = 0.0;                // cm, between the nearest places of the two as the search found them
    double thickness = 0.0;               // cm, that the two fabrics need between them: half of each
};

// Where a triangle is nearest to a place: how much of each corner that point is. O(1).
std::array<double, 3> nearestOnTriangle(Vec3 place,
                                        Vec3 a,
                                        Vec3 b,
                                        Vec3 c);

// Where the straight way from `from` to `to` goes through a triangle, or through a side or a corner of it: after which share
// of it. O(1).
std::optional<double> shareOfWayThrough(Vec3 from,
                                        Vec3 to,
                                        const std::array<Vec3, 3>& corners);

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
    // Cloth that turns back on itself needs a half circle for it. So two places of a piece that face each other across
    // a fold are nearer in space than 2/pi of their straight way in the pattern, and two that are not are not in each
    // other's way: the cloth between them lies open.
    static constexpr double leastOfOpenCloth = 2.0 / std::numbers::pi;

    // Every pair that is nearer than its thickness and `beyondThickness` more, of all the surfaces together, or comes
    // so near on the way that is foreseen for its particles: cloth that falls on cloth is a pair before it arrives, and
    // two cloths that fly on side by side are none. Cloth that something presses on may stop on that way, so what
    // follows it is a pair with it too. A particle with a triangle it is a corner of, and two sides that
    // share a particle, are no pair.
    // A part of a piece is left out whole, with the pairs in it, where the cloth lies open between any two places of
    // it: their straight way in the pattern stays in the piece, and they are no nearer in space than leastOfOpenCloth
    // of it. Of two places that touch, only those less than pi/2 thicknesses from each other in the pattern can be
    // left out so.
    // O(triangles) for the boxes, and what the pairs take; O(triangles x log triangles) once for cloth it has not seen
    // or whose triangles are others, as after a seam shut. Asks for memory only then, and while the pairs get more.
    void find(std::span<const ClothSurface> surfaces,
              double beyondThickness);

    const std::vector<NearPair>& pairs() const { return m_pairs; }
    // Every pair that is as near as those of pairs(), by the true distance between the two. O(1).
    const std::vector<PairToProtect>& pairsToProtect() const { return m_pairsToProtect; }
    // All triangles that may go through each other by the next search: those whose boxes met, each two once, in cloth that
    // lies open too.
    struct TriangleOf {
        uint32_t surface = 0, triangle = 0;
    };
    // Of each triangle of a surface, a bit for each of its sides: each side of the mesh has its bit at one triangle only.
    std::span<const std::uint8_t> sidesByTriangle(std::size_t surface) const { return m_known[surface].sidesItIsFirstOf; }
    std::size_t trianglesThatMeet() const { return m_met.size(); }
    std::array<TriangleOf, 2> meeting(std::size_t which) const {
        const Item &one = m_items[m_met[which].one], &other = m_items[m_met[which].other];
        return {{{one.surface, one.triangle}, {other.surface, other.triangle}}};
    }
    // Takes out of both lists the pairs that are to pass each other. O(pairs).
    void leaveOutWhatPasses(const CrossedCloth& crossed);
    // Pairs that the boxes let through and that were measured.
    std::size_t measured() const { return m_measured; }
    std::size_t trianglesMet() const { return m_metOutsideOpenCloth; }                 // pairs of triangles whose boxes met
    std::size_t trianglesInOpenCloth() const { return m_inOpenCloth; }                 // in the parts that were left out
    const std::array<double, stages>& milliseconds() const { return m_milliseconds; }  // of the last search, by Stage
    // Of each particle of a surface, in cm: the room between it and the nearest cloth of any of its pairs, less the
    // thickness. Under 0 where they are nearer than the thickness.
    std::span<const float> roomOfParticles(std::size_t surface) const { return m_rooms[surface]; }
    // Of each particle of a surface: the way its cloth faces there, 1 long.
    std::span<const Vec3> facing(std::size_t surface) const { return m_facing[surface]; }

    struct TriangleBetween {
        uint32_t surface = 0, triangle = 0;
        double shareOfWay = 0.0;
        double thickness = 0.0;  // cm, of its fabric
    };
    // The triangles that the straight way between two places goes through, where the last search found them: those of one
    // surface after the other, and of each from the first place to the second. They are there until the next call.
    // O(log triangles) for a short way.
    std::span<const TriangleBetween> trianglesBetween(Vec3 from,
                                                      Vec3 to);

private:
    struct Box {
        Vec3 low, high;
    };
    // Where the two ways of the pattern point on the cloth, and how long 1 cm of each is there.
    struct Laid {
        Vec3 alongU, alongV;
    };
    struct Node {
        Box box;
        uint32_t first = 0, count = 0;  // its triangles in m_order: all that are below it
        uint32_t left = 0, right = 0;   // nodes, both after it; 0 for a leaf
        // Whether the straight way in the pattern between any two of its places stays in the piece, and then the
        // triangles in m_beside that such a way can cross and that are not its own.
        bool waysStayInPiece = false;
        uint32_t firstBeside = 0, besideCount = 0;
        Laid laid{};  // of its triangles, added up
    };
    // A side of a triangle that no triangle of its piece lies against in the pattern.
    struct Border {
        Vec2 from, to;
        double inside = 0.0;  // over 0 where the piece is to the left of it, under 0 where to the right
        double slack = 0.0;   // what rounding can make of a place on its line
    };
    // A triangle with what measuring it needs, side by side in memory.
    struct Item {
        uint32_t surface = 0, triangle = 0;
        std::array<uint32_t, 3> corners{};
        std::array<Vec3, 3> at{};
        Vec3 low, high;  // its box, no wider than it is
        double thickness = 0.0;
        Vec3 moves;                                                   // until the next search, its corners on average
        double cornersMoveApart = 0.0;                                // the most a corner moves otherwise than that
        bool mayStay = false;                                         // something presses on a corner of it
        std::uint8_t particlesItIsFirstOf = 0, sidesItIsFirstOf = 0;  // a bit for each
        std::uint8_t cornersAtEdge = 0, sidesAtEdge = 0;              // a bit for each that is on an open edge of the mesh
        std::uint8_t sidesWithCornerAcross = 0;                       // a bit for each
        std::array<Vec3, 3> cornerAcrossAt{};  // of each such side: where the third corner of the triangle beyond it is
    };
    // A side by its two particles.
    struct SideOf {
        uint32_t surface = 0, from = 0, to = 0;
    };
    // What of a surface does not change while its triangles stay the same. A particle and a side are measured for one
    // of the triangles they are of only, the lowest.
    struct Known {
        std::vector<std::array<uint32_t, 3>> triangles;
        std::vector<std::array<Vec2, 3>> cornersInPattern;
        std::vector<uint32_t> firstTriangleOfParticle;
        std::vector<std::uint8_t> particlesItIsFirstOf, sidesItIsFirstOf;  // of each triangle: a bit for each corner, and side
        std::vector<std::uint8_t> sidesAtBorder;                           // of each triangle: a bit for each side
        // Of each triangle, a bit for each corner and side on an open edge of the mesh: a side that one triangle only
        // has. A side along which two pieces are sewn is a border of each piece and no open edge.
        std::vector<std::uint8_t> cornersAtEdge, sidesAtEdge;
        // Of each side of each triangle that one other triangle has too: that one's third corner.
        std::vector<std::array<uint32_t, 3>> cornerAcross;
        std::vector<std::array<double, 4>> fromPattern;  // of each triangle: what makes Laid of two of its sides
    };

    std::vector<NearPair> m_pairs;
    std::size_t m_measured = 0;
    std::vector<std::vector<float>> m_rooms;
    std::vector<std::vector<Vec3>> m_facing;  // of each particle of each surface: the normal of its triangles together, 1 long
    std::vector<Known> m_known;
    std::vector<Item> m_items;
    std::vector<Box> m_boxes;  // of each item with its way until the next search, wider by half of what it sees
    // A tree over the triangles of each piece of each surface, halved by where they lie in the piece's pattern: it is
    // the same whatever the cloth has done, and so is the order of the pairs. Only its boxes are fitted in a search.
    std::vector<uint32_t> m_order;
    std::vector<Node> m_nodes;
    std::vector<uint32_t> m_roots;
    std::vector<uint32_t> m_beside;
    std::vector<Laid> m_laid;  // of each item
    std::size_t m_inOpenCloth = 0;
    // Of each item, while the trees are made.
    std::vector<Vec2> m_inPattern;
    std::vector<std::array<Vec2, 3>> m_cornersInPattern;
    std::vector<uint32_t> m_placeInOrder;
    // For findWaysThatStay: of the branch it is at and of those above it, one after the other.
    struct Stretch {
        std::size_t first = 0, end = 0;
    };
    std::vector<uint32_t> m_metOnWays;  // items
    std::vector<Border> m_borders;
    // For know: of each side of each triangle its two particles, the triangle and which side; and of each particle.
    using SideOfTriangle = std::tuple<uint32_t, uint32_t, uint32_t, std::uint8_t>;
    std::vector<SideOfTriangle> m_sides;
    std::vector<std::uint8_t> m_particleAtEdge;
    // Pairs of nodes, and of items with the lower first. In cloth that lies open they are only for pairsToProtect().
    struct Two {
        uint32_t one = 0, other = 0;
        bool inOpenCloth = false;
    };
    std::vector<Two> m_toDo;
    std::vector<Two> m_met;
    std::size_t m_metOutsideOpenCloth = 0;
    std::vector<PairToProtect> m_pairsToProtect;
    std::vector<uint32_t> m_nodesToDo;
    std::vector<TriangleBetween> m_between;
    std::array<double, stages> m_milliseconds{};

    bool know(std::span<const ClothSurface> surfaces);
    uint32_t build(uint32_t first,
                   uint32_t count);
    void findWaysThatStay(uint32_t node,
                          Stretch metAbove,
                          Stretch bordersAbove,
                          bool stayAbove);
    bool liesOpen(const Node& node) const;
    void measure(const Item& one,
                 const Item& other,
                 double beyondThickness);
    static double seenBy(const Item& one,
                         const Item& other,
                         double beyondThickness);
    void measureToProtect(const Item& one,
                          const Item& other,
                          double beyondThickness);
    std::optional<Vec3> faceUnder(const Item& triangle,
                                  uint32_t side,
                                  double nearest,
                                  Vec3 toPlace,
                                  const SideOf& placeIsOn) const;
    std::optional<Vec3> facing(const Item& triangle,
                               const std::array<double, 3>& shares,
                               Vec3 towards) const;
    static bool onOpenEdge(const Item& triangle,
                           const std::array<double, 3>& shares);
    void measureInnerPoints(const Item& one,
                            const Item& other,
                            double seen,
                            double thickness);
    void keep(NearPair pair,
              Vec3 nearestOfA,
              Vec3 nearestOfB,
              const Item& b,
              double thickness,
              const Vec3* fromBToA = nullptr);
};

}  // namespace twintailor::cloth
