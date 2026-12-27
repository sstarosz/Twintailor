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
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <type_traits>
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
    friend bool operator==(const Touch& a,
                           const Touch& b) {
        return a.who == b.who && a.sides == b.sides;
    }
};

// For how many pairs of each particle there is room from the start: garments worn over one another have some 20 to 40. The list grows with more.
constexpr std::size_t pairsOfEach = 48;

// Where the two of a Touch are nearest: the sum of each particle's place times its share is the step from
// the second's nearest point to the first's, and `apart` is how long that step is. The first's shares add
// up to one, the second's to minus one.
struct Nearest {
    std::array<double, 4> share{};
    double apart = 0.0;
};
Nearest nearestOf(const Touch& touch,
                  std::span<const Vec3> at);

// Where a particle is in the flat pattern of its sheet, and which sheet that is.
struct InPattern {
    std::span<const Vec2> flat;
    std::span<const uint32_t> sheet;
    double neighbours = 0.0;  // particles of one sheet nearer than this in its pattern are neighbours in the mesh
    // Of each particle, those sewn to it, sewnTo[sewnFirst[i]] to sewnTo[sewnFirst[i + 1]]: they are as good
    // as the same particle, so their neighbours are its neighbours too. Empty: nothing is sewn.
    std::span<const uint32_t> sewnFirst, sewnTo;
    bool foldedNeighbours =
        false;  // neighbours of one sheet are looked at where it is folded between them, and passed by only where it lies flat
    // The sides on creases pressed short of shut. Neighbours of one layer on either side of one, as where it ends, are passed by.
    std::span<const std::array<uint32_t, 2>> creased{};
    // Of each triangle, which layer it is in once its sheet is folded: from one crease to the next. Two layers may meet
    // beside the crease between them, so they are neighbours there only where they have a particle in common. Empty: no creases.
    std::span<const uint32_t> layer{};
    // Of each particle, whether it is at the edge of its sheet. Two of one sheet that are sewn together, one of them not at the
    // edge, are where a layer of it is stitched to another: then only they are one, and not what is next to them. Empty: all are.
    std::span<const char> atEdge{};
};

// The triangles, or the sides, that each particle is a corner of, in their order.
struct AtParticles {
    std::vector<uint32_t> first, all;
    std::span<const uint32_t> at(std::size_t particle) const {
        return std::span(all).subspan(first[particle], first[particle + 1] - first[particle]);
    }
    static AtParticles of(std::size_t particles,
                          std::span<const std::array<uint32_t, 3>> triangles);
    static AtParticles of(std::size_t particles,
                          std::span<const std::array<uint32_t, 2>> sides);
};

// For a std::vector whose memory is not cleared when it is made longer: most of a Finds is never used.
template <class T>
struct Uncleared : std::allocator<T> {
    Uncleared() = default;
    template <class Other>
    explicit(false) Uncleared(const Uncleared<Other>& /*other*/) {}
    template <class Other>
    struct rebind {
        using other = Uncleared<Other>;
    };
    void construct(T* /*one*/) {}
};

// What the stretches of a search find, all at once, in one piece of memory that they share: each takes a run of places when the last
// one it took is full. Crumpled cloth has many times as much near it in one stretch as in the next: with a list for each, one after
// another ran full while the cloth moved. In which run a find is, is chance: whoever reads them puts them in an order.
template <class T>
class Finds {
public:
    Finds() = default;
    Finds(Finds&&) noexcept = default;
    Finds& operator=(Finds&&) noexcept = default;
    Finds(const Finds& other)
        : m_memory(other.m_memory.size()),
          m_many(other.m_many),
          m_taken(other.m_taken),
          m_noRoom(other.m_noRoom) {
        for (std::size_t run = 0; run < std::min(m_taken, m_many.size()); ++run) {
            std::ranges::copy(other[run], m_memory.data() + run * inARun);
        }
    }
    Finds& operator=(const Finds& other) {
        if (this != &other) {
            *this = Finds(other);
        }
        return *this;
    }
    ~Finds() = default;
    // Emptied, for so many stretches. It asks for memory only when nearly as much was found before as there is room for.
    void ready(std::size_t stretches,
               std::size_t least) {
        std::size_t found = 0;
        for (std::size_t run = 0; run < size(); ++run) {
            found += (*this)[run].size();
        }
        if (const std::size_t part = found / 16; m_memory.size() < std::max(least, found + part) + stretches * inARun) {
            const std::size_t runs = std::max(least, 2 * found) / inARun + stretches + 1;
            m_many.clear(), m_memory.clear();  // so that it is not copied
            m_memory.resize(runs * inARun);
            m_many.resize(runs);
        }
        m_taken = 0;
        m_noRoom.resize(std::max(m_noRoom.size(), stretches));
        for (std::vector<T>& finds : m_noRoom) {
            finds.clear();
        }
    }
    // Where one stretch puts what it finds.
    class Into {
    public:
        Into(Finds& all,
             std::size_t stretch)
            : m_all(all),
              m_noRoom(all.m_noRoom[stretch]) {}
        ~Into() { endRun(); }
        Into(const Into&) = delete;
        Into& operator=(const Into&) = delete;
        void push_back(const T& one) {
            if (m_at == m_end) {
                endRun();
                m_run = std::atomic_ref(m_all.m_taken).fetch_add(1, std::memory_order_relaxed);
                if (m_run < m_all.m_many.size()) {
                    m_first = m_at = m_all.m_memory.data() + m_run * inARun, m_end = m_at + inARun;
                }
            }
            if (m_at != m_end) {
                *m_at++ = one;
            } else {
                m_noRoom.push_back(one);
            }
        }
        // Whether this is what it put there last; it may not know right after a run was full.
        bool endsWith(const T& one) const { return m_at != m_first && *(m_at - 1) == one; }

    private:
        void endRun() {
            if (m_at != nullptr) {
                m_all.m_many[m_run] = static_cast<uint32_t>(m_at - (m_all.m_memory.data() + m_run * inARun));
            }
            m_first = m_at = m_end = nullptr;
        }
        Finds& m_all;
        std::vector<T>& m_noRoom;
        std::size_t m_run = 0;
        T *m_first = nullptr, *m_at = nullptr, *m_end = nullptr;
    };
    // The runs taken, and after them, of each stretch, what there was no run left for.
    std::size_t size() const { return std::min(m_taken, m_many.size()) + m_noRoom.size(); }
    std::span<const T> operator[](std::size_t run) const {
        const std::size_t runs = std::min(m_taken, m_many.size());
        return run < runs ? std::span(m_memory).subspan(run * inARun, m_many[run]) : std::span(m_noRoom[run - runs]);
    }

private:
    static_assert(std::is_trivially_copyable_v<T> && std::is_trivially_destructible_v<T>);
    static constexpr std::size_t inARun = 256;
    std::vector<T, Uncleared<T>> m_memory;
    std::vector<uint32_t> m_many;  // of each run: how many are in it
    std::size_t m_taken = 0;       // so many runs were asked for, the last ones maybe in vain
    std::vector<std::vector<T>> m_noRoom;
};

// The search for what is near what in one cloth. What the mesh itself holds apart (the two have a particle in common,
// or particles that are neighbours in the pattern, but see `foldedNeighbours`) is passed by, and so is what has a particle
// that is `leftOut`, and a pair whose particles are all `frozen`: neither of the two moves.
// That does not change as the cloth moves, so it is worked out once.
class Nearby {
public:
    Nearby() = default;
    Nearby(std::vector<std::array<uint32_t, 3>> faces,
           std::vector<std::array<uint32_t, 2>> sides,
           const InPattern& pattern,
           std::span<const char> leftOut,
           std::span<const char> frozen = {},
           const std::atomic<bool>* stop = nullptr);  // once `stop` is set it is soon made, and good for nothing
    void useListsOf(Nearby& before);                  // the memory of a search that is no longer needed
    // Every pair nearer than `reach`: particles with triangles, particle by particle, then sides with sides, side by side,
    // each with what is near it from one end of space to the other. Pushed apart in the order of the mesh, garments worn
    // over one another ended up through each other more often. The list is good until the next search.
    std::span<const Touch> within(std::span<const Vec3> at,
                                  double reach);
    // The same in its three parts, one after the other, each to be timed by itself. `further`: of each particle, how much
    // further away than `reach` what it may touch is looked for, for one that moves fast; none if it is empty.
    void enclose(std::span<const Vec3> at,
                 std::span<const double> further = {});
    void find(std::span<const Vec3> at,
              double reach) {
        find(at, reach, reach, 0.0);
    }
    void putInOrder();
    std::span<const Touch> all() const { return m_touches; }  // what the latest search found
    // Those sewn to it, or to a neighbour of it in its pattern, or next to one that is sewn to it.
    std::span<const uint32_t> besideBySeam(uint32_t a) const { return m_bySeam.empty() ? std::span<const uint32_t>{} : m_bySeam[a]; }
    bool isBesideASeam(uint32_t a) const { return !m_bySeam.empty() && !m_bySeam[a].empty(); }

    // The search for cloth that moves little until the next one. Of the pairs nearer than `reach` it lists those nearer than
    // `close`, and asks for the others only where they matter: farPairs(), nearestTo(). Folded neighbours are few, and all listed. And it finds which side of a
    // triangle is less than about `piercing` from which triangle: only those can go through each other before one of them has
    // moved half as far. The places it is asked with after that are those of the search, not the ones of now.
    void find(std::span<const Vec3> at,
              double reach,
              double close,
              double piercing);
    struct Pierce {
        uint32_t side = 0, face = 0;
    };
    const Finds<Pierce>& mayPierce() const { return m_piercing; }
    // Those that may go through each other because one of the two has moved further than `than` since.
    const Finds<Pierce>& movedMayPierce(std::span<const double> moved,
                                        double than);
    const std::array<uint32_t, 3>& sidesOf(uint32_t face) const { return m_sidesOfFace[face]; }
    bool isPair(std::span<const Vec3> at,
                uint32_t side,
                uint32_t other) const;  // whether two sides are a pair of the search, listed or not
    // The pairs that are not listed and may be nearer than `near` now, as far as each particle has moved since; in the order of the list.
    std::span<const Touch> farPairs(std::span<const Vec3> at,
                                    std::span<const double> moved,
                                    std::span<const double> ahead,
                                    double near);
    // Of two groups of panels that no listed pair joins, whether a pair that is not listed does: join(one, other) for each two found.
    const Finds<std::array<uint32_t, 2>>& joined(std::span<const Vec3> at,
                                                 std::span<const uint32_t> groupOf);
    double close() const { return m_close; }  // the pairs nearer than this are all listed
    bool listsAll() const { return m_close >= m_reach; }
    static bool isBefore(const Touch& a,
                         const Touch& b);  // in the order of the list
    // How far apart the nearest of the pairs that the particle is in was, listed or not; infinite where there is none.
    double nearestTo(uint32_t particle,
                     std::span<const Vec3> at) const;

private:
    struct Eight {
        std::array<std::array<float, 8>, 3> low, high;
        uint32_t met(const std::array<float, 3>& from,
                     const std::array<float, 3>& to) const;
    };
    struct Groups {
        std::vector<uint32_t> things;   // eight to a group; `none` after the last
        std::vector<Eight> boxes;       // the groups of things, then the groups of those, and so on
        std::vector<uint32_t> levels;   // where each of those begins, and where the last ends
        std::vector<uint32_t> placeOf;  // of each thing, where it stands in `things`
        void gather(std::span<const Vec3> middles);
        template <class BoxOf>
        void enclose(const BoxOf& boxOf);
        template <class Each>
        void eachMet(const std::array<float, 3>& from,
                     const std::array<float, 3>& to,
                     uint32_t first,
                     const Each& each) const;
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
        float flat =
            0.0F;  // between their middles laid flat: the square of the way, twice as long for sides and three times for a triangle
    };
    struct Neighbours {
        std::vector<uint32_t> first;
        std::vector<Neighbour> all;
    };
    void findSidesOfFaces(const std::atomic<bool>* stop);
    template <class Found,
              class Each>
    void eachPair(const Groups& asking,
                  const Groups& asked,
                  const PassedBy& passedBy,
                  float reach,
                  Finds<Found>& into,
                  const Each& each);
    // The things of `asked` that may be nearer than `within`, which may shrink on the way, to the one at `place` of `asking`.
    template <class Each>
    static void eachNear(const Groups& asking,
                         uint32_t place,
                         const Groups& asked,
                         const PassedBy* passedBy,
                         const double& within,
                         const Each& each);
    bool stillFor(const Touch& touch) const;  // all of it is frozen
    bool surelyBeside(uint32_t side,
                      uint32_t face,
                      std::span<const Vec3> at,
                      double far) const;
    double furtherBoth(const Touch& touch) const;  // how much further than `reach` the two are looked for
    bool isOfSearch(const Touch& touch,
                    std::span<const Vec3> at) const;  // whether the search looks as far as the two are apart
    void setCell(Touch& touch,
                 std::span<const Vec3> at) const;
    Touch cornerAndFace(uint32_t particle,
                        uint32_t face) const {
        return {{particle, m_faces[face][0], m_faces[face][1], m_faces[face][2]}, false, false, {particle, face}};
    }
    Touch twoSides(uint32_t a,
                   uint32_t b) const {
        const uint32_t s = a < b ? a : b, o = a < b ? b : a;
        return {{m_sides[s][0], m_sides[s][1], m_sides[o][0], m_sides[o][1]}, true, false, {s, o}};
    }

    std::vector<std::array<uint32_t, 3>> m_faces;
    std::vector<std::array<uint32_t, 2>> m_sides;
    std::vector<char> m_leftOut;
    std::vector<std::vector<uint32_t>> m_bySeam;  // of each particle, in order; empty where nothing is sewn
    std::vector<double> m_further;                // of each particle, as enclose() was told
    std::vector<char> m_frozen;                   // empty when none is
    Groups m_byParticle, m_byFace, m_bySide;
    PassedBy m_facesPassedBy, m_sidesPassedBy;  // by a particle, by a side
    PassedBy m_particlesPassedBy;               // by a triangle: the same pairs as m_facesPassedBy
    PassedBy m_facesPassedBySide;               // by a side: the triangles all of whose sides it passes by
    std::vector<std::array<uint32_t, 3>> m_sidesOfFace;
    Neighbours m_neighbourFaces, m_neighbourSides;
    std::vector<Vec3> m_middleOfFace, m_middleOfSide;    // times their corners
    double m_reach = 0.0, m_close = 0.0, m_perCm = 1.0;  // of the latest search
    Finds<Touch> m_found;
    std::vector<Touch> m_touches;
    std::vector<uint32_t> m_blockEnds;  // where each block of the list ends
    std::vector<uint32_t> m_next;  // of each part of what was found and each block of the list, where the one's pairs begin in the other
    Finds<Pierce> m_piercing, m_movedPiercing;  // of the search and of movedMayPierce()
    Finds<Touch> m_far;
    Finds<std::array<uint32_t, 2>> m_joined;
    std::vector<Touch> m_farTouches;
    AtParticles m_facesAt, m_sidesAt;
};

}  // namespace twintailor::sim::xpbd
