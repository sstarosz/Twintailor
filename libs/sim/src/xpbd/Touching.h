#pragma once
// Which parts of a cloth's triangles are near each other, and where each pair is nearest, for the library's
// own use. Two triangles are nearest at a corner of one and the face of the other, or at a side of each, so
// those are the pairs: a particle with a triangle, and a side with a side.
//
//   Nearby nearby(faces, sides, {flat, panelOf, 2.0}, leftOut);
//   std::span<const Touch> near = nearby.within(at, 0.5);
//   const Nearest nearest = nearestOf(near[0], at);   // nearest.apart: how far apart the two are
//
// Lengths are cm.

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "twintailor/core/Math.h"

namespace twintailor::sim::xpbd {

// A particle and a triangle (who[0], and who[1..3]), or two sides (who[0..1] and who[2..3]).
struct Touch {
    std::array<uint32_t, 4> who{};
    bool sides = false;
    bool neighbours = false;          // found by Nearby: near in the pattern of their sheet too, which is folded between them
    std::array<uint32_t, 2> which{};  // found by Nearby: the places of the two in its lists of particles, triangles and sides
    double apart = 0.0;               // and how far apart the two were then
    std::uint64_t cell = 0;           // and the place in space where they met, for the order of the list
    friend bool operator==(const Touch& a, const Touch& b) { return a.who == b.who && a.sides == b.sides; }
};

// For how many pairs of each particle there is room from the start: cloth folded up has some eight. The list grows with more.
constexpr std::size_t pairsOfEach = 16;

// Where the two of a Touch are nearest: the sum of each particle's place times its share is the step from
// the second's nearest point to the first's, and `apart` is how long that step is. The first's shares add
// up to one, the second's to minus one.
struct Nearest {
    std::array<double, 4> share{};
    double apart = 0.0;
};
Nearest nearestOf(const Touch& touch, std::span<const Vec3> at);

// Where a particle is in the flat pattern of its sheet, and which sheet that is.
struct InPattern {
    std::span<const Vec2> flat;
    std::span<const uint32_t> sheet;
    double neighbours = 0.0;  // particles of one sheet nearer than this in its pattern are neighbours in the mesh
    // Of each particle, those sewn to it, sewnTo[sewnFirst[i]] to sewnTo[sewnFirst[i + 1]]: they are as good
    // as the same particle, so their neighbours are its neighbours too. Empty: nothing is sewn.
    std::span<const uint32_t> sewnFirst, sewnTo;
    bool foldedNeighbours = false;  // neighbours of one sheet are looked at where it is folded between them, and passed by only where it lies flat
    std::span<const std::array<uint32_t, 2>> creased{};  // the sides that lie on a pressed crease: neighbours on either side of one are passed by
};

// The search for what is near what in one cloth. What the mesh itself holds apart (the two have a particle in common,
// or particles that are neighbours in the pattern, but see `foldedNeighbours`) is passed by, and so is what has a particle
// that is `leftOut`, and a pair whose particles are all `frozen`: neither of the two moves.
// That does not change as the cloth moves, so it is worked out once.
class Nearby {
public:
    Nearby() = default;
    Nearby(std::vector<std::array<uint32_t, 3>> faces, std::vector<std::array<uint32_t, 2>> sides, const InPattern& pattern, std::span<const char> leftOut, std::span<const char> frozen = {});
    // Every pair nearer than `reach`: particles with triangles, particle by particle, then sides with sides, side by side,
    // each with what is near it from one end of space to the other. Pushed apart in the order of the mesh, garments worn
    // over one another ended up through each other more often. The list is good until the next search.
    std::span<const Touch> within(std::span<const Vec3> at, double reach);
    // The same in its three parts, one after the other, each to be timed by itself.
    void enclose(std::span<const Vec3> at);
    void find(std::span<const Vec3> at, double reach);
    void putInOrder();
    std::span<const Touch> all() const { return touches_; }  // what the latest search found

private:
    struct Eight {
        std::array<std::array<float, 8>, 3> low, high;
        uint32_t met(const std::array<float, 3>& from, const std::array<float, 3>& to) const;
    };
    struct Groups {
        std::vector<uint32_t> things;  // eight to a group; `none` after the last
        std::vector<Eight> boxes;      // the groups of things, then the groups of those, and so on
        std::vector<uint32_t> levels;  // where each of those begins, and where the last ends
        void gather(std::span<const Vec3> middles);
        template <class BoxOf> void enclose(const BoxOf& boxOf);
        template <class Each> void eachMet(const std::array<float, 3>& from, const std::array<float, 3>& to, uint32_t first, const Each& each) const;
        std::size_t size() const { return things.size() / 8; }
    };
    // Of a group, which of the eight are passed by, a bit for each.
    struct Passed {
        uint32_t group = 0, which = 0;
    };
    struct PassedBy {
        std::vector<uint32_t> first;  // of each place in the groups that ask
        std::vector<Passed> passed;
    };
    // Of each particle its neighbour triangles, or of each side its neighbour sides, that come after it.
    struct Neighbour {
        uint32_t which = 0;
        float flat = 0.0F;  // between their middles laid flat: the square of the way, twice as long for sides and three times for a triangle
    };
    struct Neighbours {
        std::vector<uint32_t> first;
        std::vector<Neighbour> all;
    };
    template <class Each> void eachPair(const Groups& asking, const Groups& asked, const PassedBy& passedBy, float reach, const Each& each);

    std::vector<std::array<uint32_t, 3>> faces_;
    std::vector<std::array<uint32_t, 2>> sides_;
    std::vector<char> leftOut_;
    std::vector<char> frozen_;  // empty when none is
    Groups byParticle_, byFace_, bySide_;
    PassedBy facesPassedBy_, sidesPassedBy_;
    Neighbours neighbourFaces_, neighbourSides_;
    std::vector<Vec3> middleOfFace_, middleOfSide_;  // times their corners
    std::vector<std::vector<Touch>> found_;  // by each stretch of the search
    std::vector<Touch> touches_;
    std::vector<std::size_t> next_;  // of each particle, then of each side, where its pairs begin in the list
};

} // namespace twintailor::sim::xpbd
