#include "twintailor/cloth/Protection.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace twintailor::cloth {

namespace {

// The places of the particles of a pair: those of A first, one for a particle and two for a side.
struct Places {
    std::array<Vec3, 4> at;
    std::size_t ofA = 1;
};

// The two places of a pair that are nearest to each other: how much of each particle is in them, those of B under 0.
std::array<double, 4> nearestPlaces(const Places& places) {
    const std::array<Vec3, 4>& at = places.at;
    if (places.ofA == 1) {
        const std::array<double, 3> shares = nearestOnTriangle(at[0], at[1], at[2], at[3]);
        return {1.0, -shares[0], -shares[1], -shares[2]};
    }
    // Two sides: where they are nearest, at their ends too. (Ericson, Real-Time Collision Detection, 5.1.9.)
    const Vec3 alongA = at[1] - at[0], alongB = at[3] - at[2], apart = at[0] - at[2];
    const double aa = dot(alongA, alongA), bb = dot(alongB, alongB), ab = dot(alongA, alongB);
    const double ofApart = dot(alongA, apart), ofApartB = dot(alongB, apart);
    const double whole = aa * bb - ab * ab;
    // Sides that run the same way are nearest in many places: from the first end of A.
    double first = whole > 1e-12 * aa * bb ? std::clamp((ab * ofApartB - ofApart * bb) / whole, 0.0, 1.0) : 0.0;
    double second = bb > 0.0 ? (ab * first + ofApartB) / bb : 0.0;
    if (second < 0.0 || second > 1.0) {
        second = std::clamp(second, 0.0, 1.0);
        first = aa > 0.0 ? std::clamp((ab * second - ofApart) / aa, 0.0, 1.0) : 0.0;
    }
    return {1.0 - first, first, second - 1.0, -second};
}

Vec3 between(const Places& places,
             const std::array<double, 4>& shares) {
    return places.at[0] * shares[0] + places.at[1] * shares[1] + places.at[2] * shares[2] + places.at[3] * shares[3];
}

// From the nearest place of B to that of A.
Vec3 fromBToA(const Places& places) { return between(places, nearestPlaces(places)); }

// Across the face of the triangle, or across both sides: nothing where the sides run the same way.
Vec3 across(const Places& places) {
    const std::array<Vec3, 4>& at = places.at;
    return places.ofA == 2 ? cross(at[1] - at[0], at[3] - at[2]) : cross(at[2] - at[1], at[3] - at[1]);
}

// How far the lowest of A is over the highest of B, along a way of length 1. Over 0: a plane across the way has all of
// A on one side and all of B on the other.
double apartAlong(const Places& places,
                  Vec3 way) {
    double lowestOfA = 1e300, highestOfB = -1e300;
    for (std::size_t i = 0; i < places.at.size(); ++i) {
        const double height = dot(places.at[i], way);
        (i < places.ofA ? lowestOfA : highestOfB) = i < places.ofA ? std::min(lowestOfA, height) : std::max(highestOfB, height);
    }
    return lowestOfA - highestOfB;
}

// The corner of A that is lowest along a way, and that of B that is highest, as places (nearestPlaces).
std::array<double, 4> farthestThrough(const Places& places,
                                      Vec3 way) {
    std::size_t lowestOfA = 0, highestOfB = places.ofA;
    for (std::size_t i = 0; i < places.at.size(); ++i) {
        std::size_t& farthest = i < places.ofA ? lowestOfA : highestOfB;
        const double further = dot(places.at[i] - places.at[farthest], way);
        farthest = (i < places.ofA ? -further : further) > 0.0 ? i : farthest;
    }
    std::array<double, 4> shares{};
    shares[lowestOfA] = 1.0, shares[highestOfB] = -1.0;
    return shares;
}

// Whether the two of a pair stay apart as each particle goes straight from where it begins to where it ends: there is a
// way along which a plane has them on its two sides as they begin, and by `safe` as they end. Between the two, how far
// apart they are along that way is never less than the lesser of both: the lowest of several that go evenly, less the
// highest of several, bends only downwards.
bool staysApart(const Places& begins,
                const Places& ends,
                double safe) {
    for (int which = 0; which < 4; ++which) {
        Vec3 way = which == 0 ? fromBToA(begins) : which == 1 ? fromBToA(ends) : which == 2 ? across(ends) : across(begins);
        const double size = length(way);
        if (!(size > 0.0)) {
            continue;
        }
        way = way * (1.0 / size);
        double asTheyBegin = apartAlong(begins, way);
        if (asTheyBegin < 0.0) {
            way = way * -1.0;
            asTheyBegin = apartAlong(begins, way);
        }
        if (asTheyBegin > 0.0 && apartAlong(ends, way) >= safe) {
            return true;
        }
    }
    return false;
}

// A plane across a way that keeps the two of a pair apart however much of its way each particle goes: A stays over one
// height and B under another, which are apart by what is safe at least.
struct Kept {
    Vec3 fromBToA;
    double aStaysOver = 0.0, bStaysUnder = 0.0;  // cm along the way
    double left = 0.0;                           // of the way of the particle that it shortens most, 0 to 1
};

// How much of its way a particle may go that begins at a height and rises by so much, where it is to stay over a height
// (A) or under one (B).
double leftOf(double begins,
              double rises,
              double staysOver) {
    return begins + rises < staysOver ? std::max((begins - staysOver) / -rises, 0.0) : 1.0;
}

Kept keptAlong(const Places& begins,
               const std::array<Vec3, 4>& goes,
               Vec3 along,
               double safe,
               double shareOfRoomTaken) {
    const double size = length(along);
    if (!(size > 0.0)) {
        return {};
    }
    Kept kept{.fromBToA = along * (1.0 / size)};
    double apart = apartAlong(begins, kept.fromBToA);
    if (apart < 0.0) {
        kept.fromBToA = kept.fromBToA * -1.0;
        apart = apartAlong(begins, kept.fromBToA);
    }
    if (!(apart > 0.0)) {
        return {};  // it does not have them on its two sides
    }
    double lowestOfA = 1e300, highestOfB = -1e300;
    for (std::size_t i = 0; i < begins.at.size(); ++i) {
        const double height = dot(begins.at[i], kept.fromBToA);
        (i < begins.ofA ? lowestOfA : highestOfB) = i < begins.ofA ? std::min(lowestOfA, height) : std::max(highestOfB, height);
    }
    double aComesDown = 0.0, bComesUp = 0.0;
    for (std::size_t i = 0; i < begins.at.size(); ++i) {
        const double ends = dot(begins.at[i] + goes[i], kept.fromBToA);
        (i < begins.ofA ? aComesDown : bComesUp) = i < begins.ofA ? std::max(aComesDown, lowestOfA - ends) : std::max(bComesUp, ends - highestOfB);
    }
    const double safeRoom = std::max(apart - safe, 0.0);
    kept.left = 1.0;
    if (aComesDown + bComesUp <= safeRoom) {
        kept.aStaysOver = lowestOfA - aComesDown;
        kept.bStaysUnder = highestOfB + bComesUp;
        return kept;
    }
    // Each side gets of the room as it comes nearer.
    const double room = shareOfRoomTaken * safeRoom;
    kept.aStaysOver = lowestOfA - room * aComesDown / (aComesDown + bComesUp);
    kept.bStaysUnder = highestOfB + room * bComesUp / (aComesDown + bComesUp);
    for (std::size_t i = 0; i < begins.at.size(); ++i) {
        const double height = dot(begins.at[i], kept.fromBToA), rises = dot(goes[i], kept.fromBToA);
        kept.left = std::min(kept.left, i < begins.ofA ? leftOf(height, rises, kept.aStaysOver) : leftOf(-height, -rises, -kept.bStaysUnder));
    }
    return kept;
}

// The plane that shortens the ways of a pair least. First the one across the line between its nearest places. Where
// that shortens a way, more are tried: across the face or both sides; across what is left of that line without the way
// the two go against each other; and, for two sides that run the same way and have no plane across both, along a side
// and along the way they go. Cloth that goes along cloth is beside it before it is over it, and is not held then.
Kept keptWithLeastShortened(const Places& begins,
                            const std::array<Vec3, 4>& goes,
                            double safe,
                            double shareOfRoomTaken) {
    const Vec3 nearest = fromBToA(begins);
    Kept kept = keptAlong(begins, goes, nearest, safe, shareOfRoomTaken);
    if (kept.left >= 1.0) {
        return kept;
    }
    Vec3 aGoes{}, bGoes{};
    for (std::size_t i = 0; i < goes.size(); ++i) {
        Vec3& sum = i < begins.ofA ? aGoes : bGoes;
        sum = sum + goes[i] * (1.0 / static_cast<double>(i < begins.ofA ? begins.ofA : 4 - begins.ofA));
    }
    const Vec3 against = aGoes - bGoes;
    const double speed = dot(against, against);
    const bool ofSides = begins.ofA == 2;
    for (const Vec3 along : {across(begins), speed > 0.0 ? nearest - against * (dot(nearest, against) / speed) : Vec3{},
                             ofSides ? cross(begins.at[1] - begins.at[0], against) : Vec3{},
                             ofSides ? cross(begins.at[3] - begins.at[2], against) : Vec3{}}) {
        if (const Kept other = keptAlong(begins, goes, along, safe, shareOfRoomTaken); other.left > kept.left) {
            kept = other;
        }
    }
    return kept;
}

}  // namespace

double distanceBetween(PairToProtect::Kind kind,
                       const std::array<Vec3, 4>& at) {
    return length(fromBToA({.at = at, .ofA = kind == PairToProtect::Kind::ParticleAndTriangle ? std::size_t{1} : std::size_t{2}}));
}

bool goFreely(PairToProtect::Kind kind,
              const std::array<Vec3, 4>& begins,
              const std::array<Vec3, 4>& ends,
              double apart) {
    // One plane between the two need not do for the whole way: so the way is halved, and each piece has its own.
    constexpr int mostPieces = 8;
    const std::size_t ofA = kind == PairToProtect::Kind::ParticleAndTriangle ? 1 : 2;
    for (int pieces = 1; pieces <= mostPieces; pieces *= 2) {
        Places from{.at = begins, .ofA = ofA};
        bool free = true;
        for (int piece = 1; free && piece <= pieces; ++piece) {
            Places to{.at = ends, .ofA = ofA};
            for (std::size_t i = 0; i < to.at.size() && piece < pieces; ++i) {
                to.at[i] = begins[i] + (ends[i] - begins[i]) * (static_cast<double>(piece) / pieces);
            }
            free = staysApart(from, to, apart);
            from = to;
        }
        if (free) {
            return true;
        }
    }
    return false;
}

void Protection::findWhatAllGo(std::span<const PairToProtect> pairs,
                               std::span<const SurfaceThatMoves> surfaces) {
    m_groupOf.resize(surfaces.size());
    for (uint32_t s = 0; s < surfaces.size(); ++s) {
        m_groupOf[s] = s;
    }
    const auto groupOf = [&](uint32_t surface) {
        while (m_groupOf[surface] != surface) {
            surface = m_groupOf[surface] = m_groupOf[m_groupOf[surface]];
        }
        return surface;
    };
    for (const PairToProtect& pair : pairs) {
        if (const uint32_t one = groupOf(pair.surfaceA), other = groupOf(pair.surfaceB); one != other) {
            m_groupOf[std::max(one, other)] = std::min(one, other);
        }
    }
    // The way of a group: where its particles go on average, and as far that way as the one that goes least. So no
    // particle is taken farther than it was to go, and one that stands still, or is held, has the others stand.
    m_sumOfGroup.assign(surfaces.size(), Vec3{});
    for (uint32_t s = 0; s < surfaces.size(); ++s) {
        Vec3& sum = m_sumOfGroup[groupOf(s)];
        for (const Vec3& move : surfaces[s].movesInOut) {
            sum = sum + move;
        }
    }
    m_leastOfGroup.assign(surfaces.size(), 1e300);
    for (uint32_t s = 0; s < surfaces.size(); ++s) {
        const uint32_t group = groupOf(s);
        const double size = length(m_sumOfGroup[group]);
        for (const Vec3& move : surfaces[s].movesInOut) {
            m_leastOfGroup[group] = std::min(m_leastOfGroup[group], size > 0.0 ? dot(move, m_sumOfGroup[group]) / size : 0.0);
        }
    }
    m_allGo.resize(surfaces.size());
    for (uint32_t s = 0; s < surfaces.size(); ++s) {
        const uint32_t group = groupOf(s);
        const double size = length(m_sumOfGroup[group]), least = m_leastOfGroup[group];
        m_allGo[s] = size > 0.0 && least > 0.0 && least < 1e300 ? m_sumOfGroup[group] * (least / size) : Vec3{};
    }
}

void Protection::makeRoom(std::size_t pairs,
                          std::size_t particles) {
    m_planeIsSet.reserve(pairs);
    m_pushing.reserve(pairs);
    m_pushes.reserve(pairs);
    m_shortened.reserve(particles);
}

// However its way is shortened, a particle ends no farther from where it was searched than it is now and its way is long.
void Protection::findReach(std::span<const SurfaceThatMoves> surfaces) {
    m_reach.resize(surfaces.size());
    for (std::size_t s = 0; s < surfaces.size(); ++s) {
        m_reach[s].resize(surfaces[s].positions.size());
        for (std::size_t k = 0; k < m_reach[s].size(); ++k) {
            m_reach[s][k] = length(surfaces[s].movesInOut[k]) + (surfaces[s].farFromSearched.empty() ? 0.0 : surfaces[s].farFromSearched[k]);
        }
    }
}

// The nearest places of two primitives come no nearer than their particles go.
bool Protection::canMeet(const PairToProtect& pair,
                         double neverNearerThan) const {
    const std::size_t ofA = pair.kind == PairToProtect::Kind::ParticleAndTriangle ? 1 : 2;
    double reachOfA = 0.0, reachOfB = 0.0;
    for (std::size_t i = 0; i < pair.particles.size(); ++i) {
        (i < ofA ? reachOfA : reachOfB) = std::max(i < ofA ? reachOfA : reachOfB, m_reach[i < ofA ? pair.surfaceA : pair.surfaceB][pair.particles[i]]);
    }
    return pair.distance - reachOfA - reachOfB < std::min(neverNearerThan, 0.1 * pair.thickness);
}

// Returns how many particles go another way for it.
std::size_t Protection::pushApart(std::span<const PairToProtect> pairs,
                                  std::span<const SurfaceThatMoves> surfaces,
                                  double neverNearerThan,
                                  double shareOfRoomTaken,
                                  int mostRounds) {
    constexpr double settled = 1e-3;  // of what is safe: a push that moves its two places by less is the same still
    m_pushes.clear();
    m_pushing.assign(pairs.size(), 0);
    m_isPushed.resize(surfaces.size());
    for (std::size_t s = 0; s < surfaces.size(); ++s) {
        m_isPushed[s].assign(surfaces[s].positions.size(), 0);
    }
    std::size_t particlesPushed = 0;
    // Until its two places are as far apart as they need to be, or push no more. Whether that was still another push.
    const auto goesOn = [&](Push& push) {
        const PairToProtect& pair = pairs[push.pair];
        const std::size_t ofA = pair.kind == PairToProtect::Kind::ParticleAndTriangle ? 1 : 2;
        double apart = 0.0;
        for (std::size_t i = 0; i < pair.particles.size(); ++i) {
            const SurfaceThatMoves& surface = surfaces[i < ofA ? pair.surfaceA : pair.surfaceB];
            const uint32_t k = pair.particles[i];
            apart += push.shares[i] * dot(push.fromBToA, surface.positions[k] + surface.movesInOut[k]);
        }
        const double next = std::max(0.0, push.push + (push.least - apart) / push.ease);
        const double more = next - push.push;
        if (std::abs(more) * push.ease <= settled * std::min(neverNearerThan, 0.1 * pair.thickness)) {
            return false;
        }
        push.push = next;
        for (std::size_t i = 0; i < pair.particles.size(); ++i) {
            const uint32_t which = i < ofA ? pair.surfaceA : pair.surfaceB;
            const SurfaceThatMoves& surface = surfaces[which];
            const uint32_t k = pair.particles[i];
            if (surface.inverseMasses.empty() || surface.inverseMasses[k] * push.shares[i] == 0.0) {
                continue;
            }
            Vec3& way = surface.movesInOut[k];
            Vec3 by = push.fromBToA * (more * push.shares[i] * surface.inverseMasses[k]);
            if (!surface.planes.empty()) {
                const Plane& plane = surface.planes[k];
                const double rises = dot(plane.normal, by), height = dot(plane.normal, surface.positions[k] + way);
                const double least = std::min(plane.level, height);
                if (plane.squeezed) {
                    by = by - plane.normal * rises;
                } else if (height + rises < least) {
                    by = by + plane.normal * (least - height - rises);
                }
            }
            m_reach[which][k] += length(by);
            way = way + by;
            particlesPushed += m_isPushed[which][k] ? 0 : 1;
            m_isPushed[which][k] = 1;
        }
        return true;
    };
    for (int round = 0; round < mostRounds; ++round) {
        bool others = false;
        for (Push& push : m_pushes) {
            others = goesOn(push) || others;
        }
        for (uint32_t p = 0; p < pairs.size(); ++p) {
            const PairToProtect& pair = pairs[p];
            if (!canMeet(pair, neverNearerThan)) {
                continue;
            }
            Places begins{.at = {}, .ofA = pair.kind == PairToProtect::Kind::ParticleAndTriangle ? std::size_t{1} : std::size_t{2}};
            Places ends = begins;
            std::array<Vec3, 4> goes;
            std::array<double, 4> inverseMasses{};
            for (std::size_t i = 0; i < pair.particles.size(); ++i) {
                const SurfaceThatMoves& surface = surfaces[i < begins.ofA ? pair.surfaceA : pair.surfaceB];
                const uint32_t k = pair.particles[i];
                begins.at[i] = surface.positions[k];
                ends.at[i] = begins.at[i] + surface.movesInOut[k];
                goes[i] = surface.movesInOut[k] - m_allGo[pair.surfaceA];
                inverseMasses[i] = surface.inverseMasses.empty() ? 0.0 : surface.inverseMasses[k];
            }
            const double safe = std::min(neverNearerThan, 0.1 * pair.thickness);
            if (staysApart(begins, ends, safe)) {
                continue;
            }
            const Kept kept = keptWithLeastShortened(begins, goes, safe, shareOfRoomTaken);
            if (kept.left >= 1.0 || !(length(kept.fromBToA) > 0.0) || m_pushes.size() == m_pushes.capacity()) {
                continue;
            }
            // Where the two turned on their way, others of their places come through first: then the corners that do.
            Push push{.pair = p, .fromBToA = kept.fromBToA, .shares = m_pushing[p] ? farthestThrough(ends, kept.fromBToA) : nearestPlaces(begins)};
            for (std::size_t i = 0; i < push.shares.size(); ++i) {
                push.ease += push.shares[i] * push.shares[i] * inverseMasses[i];
            }
            if (!(push.ease > 0.0)) {
                continue;  // nothing pushes either
            }
            const double apart = m_pushing[p] ? apartAlong(begins, push.fromBToA) : dot(push.fromBToA, between(begins, push.shares));
            push.least = apart - shareOfRoomTaken * std::max(apart - safe, 0.0);
            m_pushing[p] = 1;
            m_pushes.push_back(push);
            others = goesOn(m_pushes.back()) || others;
        }
        if (!others) {
            break;
        }
    }
    return particlesPushed;
}

MovesShortened Protection::shorten(std::span<const PairToProtect> pairs,
                                   std::span<const SurfaceThatMoves> surfaces,
                                   double neverNearerThan,
                                   double shareOfRoomTaken,
                                   int mostRounds) {
    m_wayLeft.resize(surfaces.size());
    for (std::size_t s = 0; s < surfaces.size(); ++s) {
        m_wayLeft[s].assign(surfaces[s].positions.size(), 1.0);
    }
    m_shortened.clear();
    m_planeIsSet.assign(pairs.size(), 0);
    findReach(surfaces);
    findWhatAllGo(pairs, surfaces);
    MovesShortened shortened{.particlesPushed = pushApart(pairs, surfaces, neverNearerThan, shareOfRoomTaken, mostRounds)};
    if (shortened.particlesPushed > 0) {
        findWhatAllGo(pairs, surfaces);
    }
    for (std::size_t p = 0; p < pairs.size(); ++p) {
        m_planeIsSet[p] = canMeet(pairs[p], neverNearerThan) ? 0 : 1;
        shortened.pairsLookedAt += m_planeIsSet[p] ? 0 : 1;
    }
    for (int round = 0; round < mostRounds; ++round) {
        bool anyShortened = false;
        for (std::size_t p = 0; p < pairs.size(); ++p) {
            if (m_planeIsSet[p]) {
                continue;
            }
            const PairToProtect& pair = pairs[p];
            const SurfaceThatMoves& a = surfaces[pair.surfaceA];
            const SurfaceThatMoves& b = surfaces[pair.surfaceB];
            const Vec3 allGo = m_allGo[pair.surfaceA];  // of B too: a pair is of one group
            Places begins{.at = {}, .ofA = pair.kind == PairToProtect::Kind::ParticleAndTriangle ? std::size_t{1} : std::size_t{2}};
            Places ends = begins;
            std::array<Vec3, 4> goes;  // otherwise than all of its group
            for (std::size_t i = 0; i < pair.particles.size(); ++i) {
                const SurfaceThatMoves& surface = i < begins.ofA ? a : b;
                const uint32_t particle = pair.particles[i];
                begins.at[i] = surface.positions[particle];
                goes[i] = surface.movesInOut[particle] - allGo;
                ends.at[i] = begins.at[i] + goes[i] * m_wayLeft[i < begins.ofA ? pair.surfaceA : pair.surfaceB][particle];
            }
            const double safe = std::min(neverNearerThan, 0.1 * pair.thickness);
            // As the ways are now the pair stays apart: it shortens nothing, and is looked at again if a way of it is
            // shortened by another. In the last round that is not waited for.
            if (round + 1 < mostRounds && staysApart(begins, ends, safe)) {
                continue;
            }
            m_planeIsSet[p] = 1;
            const Kept kept = keptWithLeastShortened(begins, goes, safe, shareOfRoomTaken);
            if (!(length(kept.fromBToA) > 0.0)) {
                ++shortened.pairsThatTouch;  // no plane has them on its two sides
                continue;
            }
            bool holds = false;
            for (std::size_t i = 0; i < pair.particles.size(); ++i) {
                const double height = dot(begins.at[i], kept.fromBToA), rises = dot(goes[i], kept.fromBToA);
                const double left = i < begins.ofA ? leftOf(height, rises, kept.aStaysOver) : leftOf(-height, -rises, -kept.bStaysUnder);
                double& wayLeft = m_wayLeft[i < begins.ofA ? pair.surfaceA : pair.surfaceB][pair.particles[i]];
                if (left < wayLeft) {
                    wayLeft = left;
                    holds = true;
                }
            }
            shortened.pairsThatHold += holds ? 1 : 0;
            anyShortened = anyShortened || holds;
        }
        if (!anyShortened) {
            break;
        }
    }
    for (std::size_t s = 0; s < surfaces.size(); ++s) {
        for (std::size_t k = 0; k < m_wayLeft[s].size(); ++k) {
            const double wayLeft = m_wayLeft[s][k];
            if (wayLeft < 1.0 || m_isPushed[s][k] != 0) {
                m_shortened.push_back({static_cast<uint32_t>(s), static_cast<uint32_t>(k)});
            }
            if (wayLeft < 1.0) {
                Vec3& move = surfaces[s].movesInOut[k];
                const Vec3 ofItsOwn = move - m_allGo[s];
                const double cut = length(ofItsOwn) * (1.0 - wayLeft);
                move = m_allGo[s] + ofItsOwn * wayLeft;
                ++shortened.particlesShortened;
                shortened.largestCut = std::max(shortened.largestCut, cut);
                shortened.cutOfAll += cut;
            }
        }
    }
    return shortened;
}

}  // namespace twintailor::cloth
