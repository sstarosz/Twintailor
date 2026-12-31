#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "twintailor/cloth/NearCloth.h"
#include "twintailor/core/Math.h"

namespace twintailor::cloth {

// A surface with the way its particles are to go from where they are.
struct SurfaceThatMoves {
    std::span<const Vec3> positions;
    std::span<Vec3> movesInOut;  // cm
};

struct MovesShortened {
    std::size_t pairsThatHold = 0;       // that left a particle less way than it was to go
    std::size_t particlesShortened = 0;
    double largestCut = 0.0;             // cm, the most that was taken from the way of a particle
    double cutOfAll = 0.0;               // cm, taken from all of them together
    std::size_t pairsThatTouch = 0;      // with no distance between them: no way is known in which to keep them apart
};

// Keeps cloth from going through cloth, with no force: the ways of the particles are shortened so that no two places of
// `pairs` come nearer than is safe, however fast they go. (Chen, Hsu, Ayman, Macklin: Divide and Truncate, 2026, its
// planes.) The pairs must be all that can meet on these ways, and no two of them may be through each other already.
//
// Between the two nearest places of a pair lies what they may still come nearer: their distance less what is safe, the
// smaller of `neverNearerThan` and a tenth of the pair's thickness; of that `shareOfRoomTaken`, under 1. Each side gets
// of it as its particles go towards the other, and a particle that would go farther has its whole way shortened, by the
// most that any of its pairs asks. A pair whose two sides go apart, or along each other, shortens nothing.
//
// The plane of a pair is across the line between its two nearest places. Where that shortens a way, another plane that
// has the two on its two sides is taken if it leaves more, so that cloth may go along cloth.
//
// Surfaces that a pair joins are a group. What all particles of a group go alike is left to them, and only the rest of a
// way is shortened: cloth that flies together is not held by the room between it.
class Protection {
public:
    // O(pairs + particles). Asks for memory only while the surfaces get more particles.
    MovesShortened shorten(std::span<const PairToProtect> pairs,
                           std::span<const SurfaceThatMoves> surfaces,
                           double neverNearerThan,
                           double shareOfRoomTaken);

private:
    void findWhatAllGo(std::span<const PairToProtect> pairs,
                       std::span<const SurfaceThatMoves> surfaces);

    std::vector<uint32_t> m_groupOf;     // of each surface: a surface of its group with a lower number, or itself
    std::vector<Vec3> m_allGo;           // of each surface: cm, the way that every particle of its group goes at least
    std::vector<Vec3> m_sumOfGroup;      // of the ways of its particles, at the lowest surface of the group
    std::vector<double> m_leastOfGroup;  // cm, the least that a particle of it goes along that sum
    std::vector<std::vector<double>> m_wayLeft;  // of each particle of each surface: how much of its way, 0 to 1
};

}  // namespace twintailor::cloth
