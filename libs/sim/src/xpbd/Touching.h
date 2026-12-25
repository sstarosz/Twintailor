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

#include <algorithm>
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
    std::span<const std::array<uint32_t, 2>> creased{};  // the sides that lie on a pressed crease: neighbours of one layer on either side of one, as where it ends, are passed by
    // Of each triangle, which layer it is in once its sheet is folded: from one crease to the next. Two layers may meet
    // beside the crease between them, so they are neighbours there only where they have a particle in common. Empty: no creases.
    std::span<const uint32_t> layer{};
};

// The triangles, or the sides, that each particle is a corner of, in their order.
struct AtParticles {
    std::vector<uint32_t> first, all;
    std::span<const uint32_t> at(std::size_t particle) const { return std::span(all).subspan(first[particle], first[particle + 1] - first[particle]); }
    static AtParticles of(std::size_t particles, std::span<const std::array<uint32_t, 3>> triangles);
    static AtParticles of(std::size_t particles, std::span<const std::array<uint32_t, 2>> sides);
};

// The search for what is near what in one cloth. What the mesh itself holds apart (the two have a particle in common,
// or particles that are neighbours in the pattern, but see `foldedNeighbours`) is passed by, and so is what has a particle
// that is `leftOut`, and a pair whose particles are all `frozen`: neither of the two moves.
// That does not change as the cloth moves, so it is worked out once.
class Nearby {
public:
    Nearby() = default;
    Nearby(std::vector<std::array<uint32_t, 3>> faces, std::vector<std::array<uint32_t, 2>> sides, const InPattern& pattern, std::span<const char> leftOut, std::span<const char> frozen = {});
    void useListsOf(Nearby& before);  // the memory of a search that is no longer needed
    // Every pair nearer than `reach`: particles with triangles, particle by particle, then sides with sides, side by side,
    // each with what is near it from one end of space to the other. Pushed apart in the order of the mesh, garments worn
    // over one another ended up through each other more often. The list is good until the next search.
    std::span<const Touch> within(std::span<const Vec3> at, double reach);
    // The same in its three parts, one after the other, each to be timed by itself. `further`: of each particle, how much
    // further away than `reach` what it may touch is looked for, for one that moves fast; none if it is empty.
    void enclose(std::span<const Vec3> at, std::span<const double> further = {});
    void find(std::span<const Vec3> at, double reach) { find(at, reach, reach, 0.0); }
    void putInOrder();
    std::span<const Touch> all() const { return touches_; }  // what the latest search found
    // Whether the two are sewn to each other, or one to a neighbour of the other in its pattern.
    bool besideBySeam(uint32_t a, uint32_t b) const { return !bySeam_.empty() && std::ranges::binary_search(bySeam_[a], b); }
    std::span<const uint32_t> besideBySeam(uint32_t a) const { return bySeam_.empty() ? std::span<const uint32_t>{} : bySeam_[a]; }
    bool isBesideASeam(uint32_t a) const { return !bySeam_.empty() && !bySeam_[a].empty(); }

    // The search for cloth that moves little until the next one. Of the pairs nearer than `reach` it lists those nearer than
    // `close`, and asks for the others only where they matter: farPairs(), nearestTo(). Folded neighbours are few, and all listed. And it finds which side of a
    // triangle is less than about `piercing` from which triangle: only those can go through each other before one of them has
    // moved half as far. The places it is asked with after that are those of the search, not the ones of now.
    void find(std::span<const Vec3> at, double reach, double close, double piercing);
    struct Pierce {
        uint32_t side = 0, face = 0;
    };
    std::span<const std::vector<Pierce>> mayPierce() const { return piercing_; }  // by the stretches of the search
    // Those that may go through each other because one of the two has moved further than `than` since.
    std::span<const std::vector<Pierce>> movedMayPierce(std::span<const double> moved, double than);
    const std::array<uint32_t, 3>& sidesOf(uint32_t face) const { return sidesOfFace_[face]; }
    bool isPair(std::span<const Vec3> at, uint32_t side, uint32_t other) const;  // whether two sides are a pair of the search, listed or not
    // The pairs that are not listed and may be nearer than `near` now, as far as each particle has moved since; in the order of the list.
    std::span<const Touch> farPairs(std::span<const Vec3> at, std::span<const double> moved, std::span<const double> ahead, double near);
    // Of two groups of panels that no listed pair joins, whether a pair that is not listed does: join(one, other) for each two found.
    std::span<const std::vector<std::array<uint32_t, 2>>> joined(std::span<const Vec3> at, std::span<const uint32_t> groupOf);
    double close() const { return close_; }  // the pairs nearer than this are all listed
    bool listsAll() const { return close_ >= reach_; }
    static bool isBefore(const Touch& a, const Touch& b);  // in the order of the list
    // How far apart the nearest of the pairs that the particle is in was, listed or not; infinite where there is none.
    double nearestTo(uint32_t particle, std::span<const Vec3> at) const;

private:
    struct Eight {
        std::array<std::array<float, 8>, 3> low, high;
        uint32_t met(const std::array<float, 3>& from, const std::array<float, 3>& to) const;
    };
    struct Groups {
        std::vector<uint32_t> things;  // eight to a group; `none` after the last
        std::vector<Eight> boxes;      // the groups of things, then the groups of those, and so on
        std::vector<uint32_t> levels;  // where each of those begins, and where the last ends
        std::vector<uint32_t> placeOf;  // of each thing, where it stands in `things`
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
        static PassedBy of(const std::vector<std::vector<Passed>>& made);  // of each place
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
    void findSidesOfFaces();
    template <class Found, class Each> void eachPair(const Groups& asking, const Groups& asked, const PassedBy& passedBy, float reach, std::vector<std::vector<Found>>& into, const Each& each);
    // The things of `asked` that may be nearer than `within`, which may shrink on the way, to the one at `place` of `asking`.
    template <class Each> static void eachNear(const Groups& asking, uint32_t place, const Groups& asked, const PassedBy* passedBy, const double& within, const Each& each);
    bool stillFor(const Touch& touch) const;  // all of it is frozen
    bool surelyBeside(uint32_t side, uint32_t face, std::span<const Vec3> at, double far) const;
    double furtherBoth(const Touch& touch) const;  // how much further than `reach` the two are looked for
    bool isOfSearch(const Touch& touch, std::span<const Vec3> at) const;  // whether the search looks as far as the two are apart
    void setCell(Touch& touch, std::span<const Vec3> at) const;
    Touch cornerAndFace(uint32_t particle, uint32_t face) const { return {{particle, faces_[face][0], faces_[face][1], faces_[face][2]}, false, false, {particle, face}}; }
    Touch twoSides(uint32_t a, uint32_t b) const {
        const uint32_t s = a < b ? a : b, o = a < b ? b : a;
        return {{sides_[s][0], sides_[s][1], sides_[o][0], sides_[o][1]}, true, false, {s, o}};
    }

    std::vector<std::array<uint32_t, 3>> faces_;
    std::vector<std::array<uint32_t, 2>> sides_;
    std::vector<char> leftOut_;
    std::vector<std::vector<uint32_t>> bySeam_;  // of each particle, in order; empty where nothing is sewn
    std::vector<double> further_;  // of each particle, as enclose() was told
    std::vector<char> frozen_;  // empty when none is
    Groups byParticle_, byFace_, bySide_;
    PassedBy facesPassedBy_, sidesPassedBy_;  // by a particle, by a side
    PassedBy particlesPassedBy_;              // by a triangle: the same pairs as facesPassedBy_
    PassedBy facesPassedBySide_;              // by a side: the triangles all of whose sides it passes by
    std::vector<std::array<uint32_t, 3>> sidesOfFace_;
    Neighbours neighbourFaces_, neighbourSides_;
    std::vector<Vec3> middleOfFace_, middleOfSide_;  // times their corners
    double reach_ = 0.0, close_ = 0.0, perCm_ = 1.0;  // of the latest search
    std::vector<std::vector<Touch>> found_;  // by each stretch of the search
    std::vector<Touch> touches_;
    std::vector<uint32_t> blockEnds_;  // where each block of the list ends
    std::vector<uint32_t> next_;  // of each stretch of what was found and each block of the list, where the one's pairs begin in the other
    std::vector<std::vector<Pierce>> piercing_, movedPiercing_;  // by each stretch, of the search and of movedMayPierce()
    std::vector<std::vector<Touch>> far_;
    std::vector<std::vector<std::array<uint32_t, 2>>> joined_;
    std::vector<Touch> farTouches_;
    AtParticles facesAt_, sidesAt_;
};

} // namespace twintailor::sim::xpbd
