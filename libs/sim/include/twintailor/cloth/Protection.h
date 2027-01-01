#pragma once

#include <array>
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
    // cm, how far each particle is from where it was when the pairs were found; none: all are where they were.
    std::span<const double> farFromSearched;
};

struct ParticleShortened {
    uint32_t surface = 0, particle = 0;
};

struct MovesShortened {
    std::size_t pairsThatHold = 0;       // that left a particle less way than it was to go
    std::size_t particlesShortened = 0;
    double largestCut = 0.0;             // cm, the most that was taken from the way of a particle
    double cutOfAll = 0.0;               // cm, taken from all of them together
    std::size_t pairsThatTouch = 0;      // with no distance between them: no way is known in which to keep them apart
    std::size_t pairsLookedAt = 0;       // that were not too far apart to meet, by how far they were when they were found
};

// How far the two of a pair are from each other with their particles there. O(1).
double distanceBetween(PairToProtect::Kind kind,
                       const std::array<Vec3, 4>& at);

// Whether the two of a pair stay apart while each particle goes straight from where it begins to where it ends, and are
// `apart` from each other there. No is also the answer where that cannot be told. O(1).
bool goFreely(PairToProtect::Kind kind,
              const std::array<Vec3, 4>& begins,
              const std::array<Vec3, 4>& ends,
              double apart);

// Keeps cloth from going through cloth, with no force: the ways of the particles are shortened so that no two places of
// `pairs` come nearer than is safe, however fast they go. (Chen, Hsu, Ayman, Macklin: Divide and Truncate, 2026, its
// planes.) The pairs must be all that can meet on these ways, and no two of them may be through each other already.
// Safe is the smaller of `neverNearerThan` and a tenth of what the fabrics of a pair need between them.
//
// A pair that stays apart on the ways as they are shortens nothing: so cloth that the pressure stops as far apart as its
// fabrics need is left alone, however fast it came and however it ripples. It is asked again when another pair shortens
// a way of it, up to `mostRounds` times.
//
// A pair that does not gets a plane between its two: each particle of one is at a height over it, those of the other
// under it. Each side gets of `shareOfRoomTaken` of the room between them, under 1, as it comes nearer, and a particle
// that would pass the height of its side has its whole way shortened, by the most that any of its pairs asks. From
// then on that pair stays apart however much more its particles are shortened. A pair that begins nearer than is safe
// is not pushed, and comes no nearer.
//
// A pair that was farther apart when it was found than its particles have gone since, and go now, is not looked at.
//
// Surfaces that a pair joins are a group. What all particles of a group go alike is left to them, and only the rest of a
// way is shortened: cloth that flies together is not held by the room between it.
class Protection {
public:
    void makeRoom(std::size_t pairs,
                  std::size_t particles);
    // O(pairs + particles) a round. Asks for no memory for as many pairs and particles as there was room made for.
    MovesShortened shorten(std::span<const PairToProtect> pairs,
                           std::span<const SurfaceThatMoves> surfaces,
                           double neverNearerThan,
                           double shareOfRoomTaken,
                           int mostRounds);
    // Of the last call, by surface and particle.
    const std::vector<ParticleShortened>& particlesShortened() const { return m_shortened; }

private:
    void findWhatAllGo(std::span<const PairToProtect> pairs,
                       std::span<const SurfaceThatMoves> surfaces);

    std::vector<uint32_t> m_groupOf;     // of each surface: a surface of its group with a lower number, or itself
    std::vector<Vec3> m_allGo;           // of each surface: cm, the way that every particle of its group goes at least
    std::vector<Vec3> m_sumOfGroup;      // of the ways of its particles, at the lowest surface of the group
    std::vector<double> m_leastOfGroup;  // cm, the least that a particle of it goes along that sum
    std::vector<ParticleShortened> m_shortened;
    std::vector<std::uint8_t> m_planeIsSet;  // of each pair: 1 once its plane holds its particles, or it cannot meet
    std::vector<std::vector<double>> m_reach;  // of each particle: cm, how far from where it was searched it can come
    std::vector<std::vector<double>> m_wayLeft;  // of each particle of each surface: how much of its way, 0 to 1
};

}  // namespace twintailor::cloth
