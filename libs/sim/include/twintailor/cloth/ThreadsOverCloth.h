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
};

// A particle that a thread is bent over.
struct ThreadBend {
    uint32_t thread = 0;
    uint32_t surface = 0, particle = 0;
    uint32_t besideIt = 0;      // a particle with a side to it
    double shareOfWay = 0.0;    // from the thread's first end straight to its second: where the particle is beside that way
    Vec3 outward{};             // 1 long, across that way: to the side of the cloth that the thread lies on
    double sharesOfPull = 0.0;  // how hard the thread presses on it, against outward: that many times its own pull
};

// A fold of other cloth can stand between the two edges of a seam. The thread then does not go straight from end to end: it
// lies over the fold, as short as it can, and is straight from each crest it touches to the next. Pulled by T it presses on
// a crest by T times the sum of the two ways to its neighbours, each 1 long: the fold is pressed down as the edges come
// together. Of its pull only the part along the straight way is left to draw the edges together. Drawn in straight through
// the fold it would pinch it between the edges instead, and the harder it pulls the less could the fold slip out.
// What a thread draws a crest along by, towards one of its ends, is left out.
class ThreadsOverCloth {
public:
    // `near` has the triangles of the surfaces where they are (NearCloth::find). A thread takes no notice of its own surface.
    // O(threads x log triangles), and for a thread with cloth between its ends O(that cloth x log), and O(triangles) of a
    // surface whose triangles are others than when a thread lay over it last. Asks for memory only then, and when more
    // cloth is under threads than ever before.
    void find(std::span<const ClothSurface> surfaces,
              NearCloth& nearInOut,
              std::span<const ThreadEnds> threads);

    std::span<const ThreadBend> bends() const { return m_bends; }  // of one thread after the other
    std::size_t threadsBent() const { return m_threadsBent; }
    // How much of the pull of a thread draws its ends straight together: 1 for one with nothing between them.
    double pullsStraight(std::size_t thread) const { return m_pullsStraight[thread]; }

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
        uint32_t surface = 0, particle = 0;
        double along = 0.0, high = 0.0;  // cm
    };

    std::vector<Connected> m_connected;
    std::vector<Reached> m_reached;  // a heap
    std::vector<uint32_t> m_touched;
    std::vector<Under> m_under;
    std::vector<Under> m_lies;  // the thread's ends, and between them the crests it touches
    std::vector<ThreadBend> m_bends;
    std::size_t m_threadsBent = 0;
    std::vector<double> m_pullsStraight;

    Connected& connected(std::span<const ClothSurface> surfaces,
                         uint32_t surface);
    void followCloth(std::span<const ClothSurface> surfaces,
                     uint32_t surface,
                     uint32_t fromTriangle,
                     uint32_t toTriangle);
    void layOver(double straight);
};

}  // namespace twintailor::cloth
