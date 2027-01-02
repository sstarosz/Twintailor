#pragma once
// Cloth that is through other cloth or through itself: where, and which way brings the two past each other soonest.

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

#include "twintailor/cloth/NearCloth.h"
#include "twintailor/core/Math.h"

namespace twintailor::cloth {

// Two places that lie behind each other along the way their cloths come apart by, with A still on the wrong side: A passes
// B as it goes along fromBToA.
struct PlacesToPass {
    NearPair pair;      // distance under 0: as far as A has to go
    uint32_t line = 0;  // the crossing they belong to
};

// The line along which two pieces of cloth go through each other, and how they come apart.
struct CrossingLine {
    Vec3 way;             // that its first side goes against the other, 1 long
    double length = 0.0;  // cm
    std::size_t places = 0;
    double takes = 0.0;  // cm⁴: the cloth that has to pass, times the square of how far
    // The sides its cloth was on are known: it went through the other while it was simulated. They are kept, however much
    // cloth has to pass. Of cloth that was laid through other cloth nobody knows, and the sides are told by where more is.
    bool sidesAreKnown = false;
    // How it gets on. Cloth that is held on both sides does not come apart: it is let be after a while, so that it lies still.
    double tookLeast = std::numeric_limits<double>::infinity();  // cm⁴
    double secondsInVain = 0.0;                                  // since it took clearly less than ever before
    bool isLetBe = false;
    bool liesStill = false;  // since it is let be
};

// After "Type-Free Global Intersection Analysis with Linear Displacement Fields" (He and others, 2026), with no list of kinds of
// crossings: for each line it is asked along which straight way the cloth of the one side leaves the other after the least. Seen along that
// way the two sides lie over each other; what is over on the one side of the line is under on the other. The part that is
// on the wrong side is followed from the line outwards, from triangle to the next, until the line or an edge of the cloth
// ends it. So nothing is searched in space, and no cloth is met that only happens to lie on the way.
// Where cloth was beside the other just before it went through, it goes back to where it was. That is known of the places at
// the line alone, for as long as the line is there: no cloth has an order that it keeps, and what slides round an open edge or
// is folded anew is beside the other another way from then on.
class CrossedCloth {
public:
    // `near` has the triangles that may meet (NearCloth::find, of the same surfaces). A line that was there in the last call
    // keeps its way, unless another is much shorter by now, and how it gets on. A new one goes back to where its cloth was
    // (ClothSurface::positionsBefore).
    // O(near.trianglesThatMeet() + for each line and way the cloth on the wrong side); and O(triangles) for a surface whose
    // triangles are others than in the last call. Asks for memory only when more is through each other than ever before.
    void find(std::span<const ClothSurface> surfaces,
              const NearCloth& near);
    void forget();
    // Call it once, after the last find of a step. A line that took clearly less than before gets on. One that did not for
    // `within` seconds is let be. It is tried again when its cloth lay still since and moves again: then what held it may be gone.
    // O(marked particles).
    void stepEnded(std::span<const ClothSurface> surfaces,
                   double seconds,
                   double within);
    // What held the cloth may be gone: all lines are tried again. O(lines).
    void tryAgain();
    // The particles of a surface have other numbers: newNumber says which, of each old one. Call it before the next find.
    // O(marked particles).
    void rename(uint32_t surface,
                std::span<const uint32_t> newNumber);

    bool any() const { return !m_lines.empty(); }
    std::span<const CrossingLine> lines() const { return m_lines; }
    std::span<const PlacesToPass> places() const { return m_places; }
    // Whether two places are to pass each other: they are of the two sides of one line, of the cloth that has to pass or right at
    // the line.
    // O(1) for cloth that is through nothing.
    bool pass(uint32_t surfaceA,
              std::span<const uint32_t> particlesOfA,
              uint32_t surfaceB,
              std::span<const uint32_t> particlesOfB) const;

private:
    static constexpr uint32_t none = 0xffffffff;
    struct Connected {
        std::vector<std::array<uint32_t, 3>> triangles;
        std::vector<uint32_t> firstAround, around;  // of each particle: the triangles it is a corner of
        std::vector<double> areas;                  // cm², of each particle, in the pattern
    };
    struct Two {
        std::array<uint32_t, 2> surfaces{}, triangles{};
    };
    // Two triangles that go through each other, among those of their line.
    struct Cut {
        Two two;
        uint32_t with = 0;      // another cut of its line, or itself
        bool isTurned = false;  // its first triangle is on the side of the second of `with`
        Vec3 middle;            // of where the sides of the one go through the other
        double length = 0.0;
        uint32_t line = 0;
    };
    // A side of a triangle that goes through a triangle.
    struct Through {
        std::array<uint32_t, 5> what{};  // surface and two particles of the side, surface and triangle
        uint32_t cut = 0;
        bool sideIsOfFirst = false;
        auto operator<=>(const Through&) const = default;
    };
    struct Mark {
        uint32_t line = 0;
        std::uint8_t side = 0;
        uint32_t next = none;
    };
    struct Seen {
        std::array<uint32_t, 4> what{};
        uint32_t when = 0;
    };
    struct Way {
        Vec3 way;
        double takes = 0.0;
        bool sidesAreKnown = false;
    };
    // The cloth that is on the wrong side, if a line comes apart along a way.
    struct ToPass {
        double line = 0.0;     // cm, its length
        double deepest = 0.0;  // cm
        double area = 0.0;     // cm², of both sides
        bool isAll = true;     // false: not all was followed, and it is more than this
        // With the cloth beside the line that is drawn along as far as the two go.
        double onTheWrongSide() const { return area + deepest * line; }
        double takes() const { return deepest * deepest * onTheWrongSide(); }
    };

    // More than that is not asked for.
    struct AtMost {
        double onTheWrongSide = std::numeric_limits<double>::infinity();
        double takes = std::numeric_limits<double>::infinity();
        std::size_t trianglesSeen = std::numeric_limits<std::size_t>::max();
    };

    std::vector<Connected> m_connected;
    std::vector<Cut> m_cuts;
    std::vector<Through> m_throughs;
    std::vector<uint32_t> m_cutsByLine, m_firstCutOfLine;
    std::vector<CrossingLine> m_lines, m_linesBefore;
    std::vector<Way> m_ways;  // of each line
    std::vector<uint32_t> m_order;
    std::vector<std::uint8_t> m_comesAlong;  // of each line: 1 where the way of another brings it apart
    std::vector<PlacesToPass> m_places;
    std::vector<std::vector<uint32_t>> m_firstMark;  // of each particle of each surface
    std::vector<Mark> m_marks;
    std::vector<std::array<uint32_t, 2>> m_marked;    // surface and particle of each mark
    std::vector<std::array<uint32_t, 2>> m_cameFrom;  // a line of the last call and one of this, that have particles in common
    std::vector<double> m_takesOfAll;                 // of each line of the last call: what all that came from it take
    std::vector<double> m_speeds;                     // cm/s, of each line: of its fastest particle
    std::vector<Two> m_toFollow;
    std::vector<Seen> m_seen;  // a table by what was seen, with a place for the next where one is taken
    std::size_t m_seenNow = 0;
    uint32_t m_when = 0;

    void connect(std::span<const ClothSurface> surfaces);
    void findCuts(std::span<const ClothSurface> surfaces,
                  const NearCloth& near);
    std::array<uint32_t, 2> lineOf(uint32_t cut) const;
    void joinCuts();
    void startToFollow();
    std::size_t placeOf(const std::array<uint32_t, 4>& what) const;
    bool wasSeen(const std::array<uint32_t, 4>& what) const;
    bool isNew(const std::array<uint32_t, 4>& what);
    Two sidesOf(const Cut& cut) const;
    // What has to pass for the line's first side to come past the other along a way. Its places are added to m_places.
    ToPass follow(std::span<const ClothSurface> surfaces,
                  uint32_t line,
                  Vec3 way,
                  const AtMost& atMost);
    Way shortestWay(std::span<const ClothSurface> surfaces,
                    uint32_t line,
                    Way before);
    Way wayBeforeOf(std::span<const ClothSurface> surfaces,
                    uint32_t line);
    Vec3 wayBack(std::span<const ClothSurface> surfaces,
                 uint32_t line) const;
    void goOnFromBefore();
    void linkMarks(uint32_t surface);
    void mark(uint32_t surface,
              uint32_t particle,
              Mark as);
};

}  // namespace twintailor::cloth
