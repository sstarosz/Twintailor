#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

#include "twintailor/cloth/NearCloth.h"
#include "twintailor/core/Math.h"

namespace twintailor::cloth {

// What a particle may not go through, where the particle is: it stays where dot(normal, its position) is `level` or
// more. The floor is one plane for all particles. The avatar's skin gives each particle near it the plane that lies on
// the skin where the particle is nearest to it (Divide and Truncate, with planes: the avatar goes its way whatever the cloth does,
// so all the room between it and the cloth is the cloth's). With nothing near, the level is far away.
struct Plane {
    Vec3 normal{0, 1, 0};  // 1 long, to the side the particle stays on
    double level = -std::numeric_limits<double>::infinity();
    // Between two surfaces that face each other from near, as an arm does that lies on the side, or the floor under a heel:
    // then the other is a plane too, across the room from this one, and the particle stays where the same is `most` or less.
    double most = std::numeric_limits<double>::infinity();
    double friction = 0.0;  // of the surface it is the plane of
    double frictionAcross = 0.0;
    static constexpr uint32_t ofTheFloor = 0xffffffff;
    uint32_t collider = ofTheFloor;  // whose skin it is on: in Environment::colliders
    uint32_t colliderAcross = ofTheFloor;
    bool isThere() const { return level > -std::numeric_limits<double>::infinity(); }
    bool betweenSkins() const { return most < std::numeric_limits<double>::infinity(); }
    // The one across the room, as a plane by itself.
    Plane across() const {
        return {.normal = normal * -1.0,
                .level = -most,
                .most = -level,
                .friction = frictionAcross,
                .frictionAcross = friction,
                .collider = colliderAcross,
                .colliderAcross = collider};
    }
};

// A surface with the way its particles are to go from where they are.
struct SurfaceThatMoves {
    std::span<const Vec3> positions;
    std::span<Vec3> movesInOut;  // cm
    // cm, how far each particle is from where it was when the pairs were found; none: all are where they were.
    std::span<const double> farFromSearched;
    // 1/g, one over what each particle weighs: as easily it is pushed (Protection). 0, or none of them: it is not.
    std::span<const double> inverseMasses{};
    std::span<const Plane> planes{};  // of each particle: no push takes it through its own; none: there are none
};

struct ParticleShortened {
    uint32_t surface = 0, particle = 0;
};

struct MovesShortened {
    std::size_t particlesPushed = 0;    // by other cloth, before any way was shortened
    std::size_t particlesTogether = 0;  // that the pushes left coming through each other, and that go as one body in part
    std::size_t pairsThatHold = 0;      // that left a particle less way than it was to go
    std::size_t particlesShortened = 0;
    double largestCut = 0.0;         // cm, the most that was taken from the way of a particle
    double cutOfAll = 0.0;           // cm, taken from all of them together
    std::size_t pairsThatTouch = 0;  // with no distance between them: no way is known in which to keep them apart
    std::size_t pairsLookedAt = 0;   // that were not too far apart to meet, by how far they were when they were found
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

// Keeps cloth from going through cloth, so that no two places of `pairs` come nearer than is safe, however fast they go.
// The pairs must be all that can meet on these ways, and no two of them may be through each other already. Safe is the
// smaller of `neverNearerThan` and a tenth of what the fabrics of a pair need between them. A pair that begins nearer
// than is safe is not pushed farther apart, and comes no nearer.
//
// First the two of a pair that would meet push each other, along the line between their nearest places, as two things do
// that hit and do not spring back: what one gets the other loses, by what each weighs, so together they keep their
// momentum. Each push goes on and off until all pairs have what they need, up to `mostRounds` times (Gauss-Seidel).
//
// Where that is not enough the ways of the particles are shortened, with no force and nothing given back: that always
// holds. (Chen, Hsu, Ayman, Macklin: Divide and Truncate, 2026, its planes.)
//
// A pair that stays apart on the ways as they are shortens nothing: so cloth that the pressure stops as far apart as its
// fabrics need is left alone, however fast it came and however it ripples. It is asked again when another pair shortens
// a way of it, up to `mostRounds` times.
//
// A pair that does not gets a plane between its two: each particle of one is at a height over it, those of the other
// under it. Each side gets of `shareOfRoomTaken` of the room between them, under 1, as it comes nearer, and a particle
// that would pass the height of its side has its whole way shortened, by the most that any of its pairs asks. From
// then on that pair stays apart however much more its particles are shortened.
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
    // Whose way is another, pushed or shortened, in the last call: by surface and particle.
    const std::vector<ParticleShortened>& particlesShortened() const { return m_shortened; }

private:
    void findWhatAllGo(std::span<const PairToProtect> pairs,
                       std::span<const SurfaceThatMoves> surfaces);

    // Two places that push each other.
    struct Push {
        uint32_t pair = 0;
        std::array<Vec3, 4> growsBy{};  // cm for each cm that a particle goes: how far apart they are
        double apartAsTheyBegin = 0.0;  // cm
        double least = 0.0;             // cm, how far apart the two are to end
        double ease = 0.0;              // 1/g, of both together
        double push = 0.0;              // g cm
    };
    // A particle that is pushed and has a plane (SurfaceThatMoves::planes): where it may be along the plane's normal, and how
    // far the plane has it from where the pushes alone take it.
    struct OnPlane {
        double lowest = 0.0, highest = 0.0, lifted = 0.0;  // cm
    };
    std::size_t pushApart(std::span<const PairToProtect> pairs,
                          std::span<const SurfaceThatMoves> surfaces,
                          double neverNearerThan,
                          double shareOfRoomTaken,
                          int mostRounds);
    std::size_t goTogether(std::span<const PairToProtect> pairs,
                           std::span<const SurfaceThatMoves> surfaces,
                           double neverNearerThan,
                           int mostRounds);
    void findReach(std::span<const SurfaceThatMoves> surfaces);
    bool canMeet(const PairToProtect& pair,
                 double neverNearerThan) const;

    struct Together {
        uint32_t with = 0;  // another of its body with a lower number, or itself; UINT32_MAX: it is in none
        uint32_t surface = 0;
        Vec3 wayAsPushed{};
        double ofItsOwn = 1.0;  // of the first of a body: the share of its own way that each of it goes
    };

    std::vector<Together> m_together;                 // of each particle, of one surface after the other
    std::vector<uint32_t> m_firstOfSurface;           // in m_together
    std::vector<std::array<uint32_t, 2>> m_ofBodies;  // the first of a body and one of it
    std::vector<Push> m_pushes;
    std::vector<std::uint8_t> m_pushing;                // of each pair: 1 if it is in m_pushes
    std::vector<std::vector<std::uint8_t>> m_isPushed;  // of each particle of each surface
    std::vector<std::vector<OnPlane>> m_onPlane;        // of each particle of each surface that has planes, once it is pushed
    std::vector<uint32_t> m_groupOf;                    // of each surface: a surface of its group with a lower number, or itself
    std::vector<Vec3> m_allGo;                          // of each surface: cm, the way that every particle of its group goes at least
    std::vector<Vec3> m_sumOfGroup;                     // of the ways of its particles, at the lowest surface of the group
    std::vector<double> m_leastOfGroup;                 // cm, the least that a particle of it goes along that sum
    std::vector<ParticleShortened> m_shortened;
    std::vector<std::uint8_t> m_planeIsSet;      // of each pair: 1 once its plane holds its particles, or it cannot meet
    std::vector<std::vector<double>> m_reach;    // of each particle: cm, how far from where it was searched it can come
    std::vector<std::vector<double>> m_wayLeft;  // of each particle of each surface: how much of its way, 0 to 1
};

}  // namespace twintailor::cloth
