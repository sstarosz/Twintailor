#pragma once
// The threads of open seams that have other cloth between their two ends: how they lie over it, and press on it.

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "twintailor/cloth/NearCloth.h"
#include "twintailor/core/Math.h"

namespace twintailor::cloth {

struct ThreadEnds {
    uint32_t surface = 0;
    uint32_t from = 0, to = 0;  // its particles
    double thickness = 0.0;     // cm, of the fabric there
};

// A place on a side of other cloth that a thread is bent over.
struct ThreadCrest {
    uint32_t surface = 0;
    std::array<uint32_t, 2> particles{};
    double shareOfSecond = 0.0;  // where between the two: 0 at the first, 1 at the second
    double thickness = 0.0;      // cm, what its fabric and that of the thread's ends need between them
};

struct ThreadOverCloth {
    static constexpr std::size_t mostCrests = 8;  // of more, those that bend it most
    uint32_t thread = 0;
    uint32_t crests = 0;
    std::array<ThreadCrest, mostCrests> crest{};  // from the thread's first end to its second
    Vec3 outward{};                               // 1 long, across the straight way: to the side of the cloth that it lies on
};

// A fold of other cloth can stand between the two edges of a seam. The thread then does not go straight from end to end: it
// lies over the fold, as short as it can, and is straight from each crest it touches to the next. Drawn in straight through
// the fold it would pinch it between the edges instead, and the harder it pulls the less could the fold slip out.
// The edges that it draws over a crest have to pass above it: so it lies over the cloth by the thickness of both.
class ThreadsOverCloth {
public:
    // `nearInOut` has the triangles of the surfaces where they are (NearCloth::find). A thread takes no notice of its own
    // surface. O(threads x log triangles), and for a thread with cloth between its ends O(that cloth x log), and O(triangles)
    // of a surface whose triangles are others than when a thread lay over it last. Asks for memory only then, and when more
    // cloth is under threads than ever before.
    void find(std::span<const ClothSurface> surfaces,
              NearCloth& nearInOut,
              std::span<const ThreadEnds> threads);

    std::span<const ThreadOverCloth> bent() const { return m_bent; }

private:
    struct Connected {
        std::vector<std::array<uint32_t, 3>> triangles;
        std::vector<uint32_t> firstAround, around;  // of each particle: the triangles it is a corner of
        std::vector<double> far;                    // cm, of each particle: over the cloth from where the search began
        std::vector<uint32_t> before;               // and the particle before it on that way
        bool isKnown = false;                       // in this call
    };
    struct Reached {
        double far = 0.0;
        uint32_t particle = 0;
        auto operator<=>(const Reached&) const = default;
    };
    // Cloth under a thread, seen from aside: how far along its straight way it is, and how high over it.
    struct Under {
        ThreadCrest at{};
        double along = 0.0, high = 0.0;  // cm
    };

    std::vector<Connected> m_connected;
    std::vector<Reached> m_reached;  // a heap
    std::vector<uint32_t> m_touched;
    std::vector<Under> m_under;
    std::vector<Under> m_lies;  // the thread's ends, and between them the crests it touches
    std::vector<ThreadOverCloth> m_bent;

    Connected& connected(std::span<const ClothSurface> surfaces,
                         uint32_t surface);
    double followCloth(std::span<const ClothSurface> surfaces,
                       uint32_t surface,
                       uint32_t fromTriangle,
                       uint32_t toTriangle);
    bool cutAcross(std::span<const ClothSurface> surfaces,
                   uint32_t surface,
                   uint32_t fromTriangle,
                   uint32_t toTriangle,
                   Vec3 from,
                   Vec3 sideways,
                   double longest);
    void layOver(double straight);
};

}  // namespace twintailor::cloth
