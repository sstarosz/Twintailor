#include "twintailor/cloth/Protection.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace twintailor::cloth {

namespace {

// From the nearest place of a pair's B to that of its A.
Vec3 fromBToAOf(const PairToProtect& pair,
                std::span<const Vec3> ofA,
                std::span<const Vec3> ofB) {
    const std::array<uint32_t, 4>& k = pair.particles;
    if (pair.kind == PairToProtect::Kind::ParticleAndTriangle) {
        const std::array<double, 3> shares = nearestOnTriangle(ofA[k[0]], ofB[k[1]], ofB[k[2]], ofB[k[3]]);
        return ofA[k[0]] - (ofB[k[1]] * shares[0] + ofB[k[2]] * shares[1] + ofB[k[3]] * shares[2]);
    }
    // Two sides: where they are nearest, at their ends too. (Ericson, Real-Time Collision Detection, 5.1.9.)
    const Vec3 alongA = ofA[k[1]] - ofA[k[0]], alongB = ofB[k[3]] - ofB[k[2]], apart = ofA[k[0]] - ofB[k[2]];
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
    return (ofA[k[0]] + alongA * first) - (ofB[k[2]] + alongB * second);
}

// Across the face of the triangle of a pair, or across both of its sides: nothing where its sides run the same way.
Vec3 acrossOf(const PairToProtect& pair,
              std::span<const Vec3> ofA,
              std::span<const Vec3> ofB) {
    const std::array<uint32_t, 4>& k = pair.particles;
    return pair.kind == PairToProtect::Kind::SideAndSide ? cross(ofA[k[1]] - ofA[k[0]], ofB[k[3]] - ofB[k[2]])
                                                         : cross(ofB[k[2]] - ofB[k[1]], ofB[k[3]] - ofB[k[1]]);
}

}  // namespace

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

MovesShortened Protection::shorten(std::span<const PairToProtect> pairs,
                                   std::span<const SurfaceThatMoves> surfaces,
                                   double neverNearerThan,
                                   double shareOfRoomTaken) {
    m_wayLeft.resize(surfaces.size());
    for (std::size_t s = 0; s < surfaces.size(); ++s) {
        m_wayLeft[s].assign(surfaces[s].positions.size(), 1.0);
    }
    findWhatAllGo(pairs, surfaces);
    MovesShortened shortened;
    for (const PairToProtect& pair : pairs) {
        const SurfaceThatMoves& a = surfaces[pair.surfaceA];
        const SurfaceThatMoves& b = surfaces[pair.surfaceB];
        const Vec3 allGo = m_allGo[pair.surfaceA];  // of B too: a pair is of one group
        const auto goesOfA = [&](uint32_t particle) { return a.movesInOut[particle] - allGo; };
        const auto goesOfB = [&](uint32_t particle) { return b.movesInOut[particle] - allGo; };
        const Vec3 between = fromBToAOf(pair, a.positions, b.positions);
        const double nearest = length(between);
        if (!(nearest > 0.0)) {
            ++shortened.pairsThatTouch;
            continue;
        }
        const std::size_t ofA = pair.kind == PairToProtect::Kind::ParticleAndTriangle ? 1 : 2;
        const double safe = std::min(neverNearerThan, 0.1 * pair.thickness);
        // A plane across a way that has all of A on one side and all of B on the other keeps the two apart, whichever
        // it is. How far apart it has them, how far each side goes towards the other, by the particle of it that goes
        // farthest, and what of the ways that leaves.
        struct Way {
            Vec3 fromBToA;
            bool keepsApart = false;
            double room = 0.0, aGoes = 0.0, bGoes = 0.0;
            double left() const { return !keepsApart ? 0.0 : aGoes + bGoes > room ? room / (aGoes + bGoes) : 1.0; }
        };
        const auto wayAlong = [&](Vec3 along) {
            const double size = length(along);
            if (!(size > 0.0)) {
                return Way{};
            }
            Way way{.fromBToA = along * (1.0 / size)};
            double nearestOfA = 0.0, farthestOfB = 0.0;
            for (int turned = 0; turned < 2; ++turned) {
                nearestOfA = 1e300, farthestOfB = -1e300;
                for (std::size_t i = 0; i < pair.particles.size(); ++i) {
                    if (i < ofA) {
                        nearestOfA = std::min(nearestOfA, dot(a.positions[pair.particles[i]], way.fromBToA));
                    } else {
                        farthestOfB = std::max(farthestOfB, dot(b.positions[pair.particles[i]], way.fromBToA));
                    }
                }
                if (nearestOfA > farthestOfB || turned == 1) {
                    break;
                }
                way.fromBToA = way.fromBToA * -1.0;
            }
            way.keepsApart = nearestOfA > farthestOfB;
            way.room = shareOfRoomTaken * std::max(nearestOfA - farthestOfB - safe, 0.0);
            for (std::size_t i = 0; i < pair.particles.size(); ++i) {
                if (i < ofA) {
                    way.aGoes = std::max(way.aGoes, -dot(goesOfA(pair.particles[i]), way.fromBToA));
                } else {
                    way.bGoes = std::max(way.bGoes, dot(goesOfB(pair.particles[i]), way.fromBToA));
                }
            }
            return way;
        };
        // The plane of a pair is across the line between its nearest places. Where that shortens a way, two more are
        // tried: across the face or both sides, and across what is left of that line without the way the two go against
        // each other. Cloth that goes along cloth is beside it before it is over it, and neither holds it then.
        Way way = wayAlong(between);
        if (way.left() < 1.0) {
            Vec3 aGoes{}, bGoes{};
            for (std::size_t i = 0; i < pair.particles.size(); ++i) {
                Vec3& goes = i < ofA ? aGoes : bGoes;
                goes = goes + (i < ofA ? a : b).movesInOut[pair.particles[i]] * (1.0 / static_cast<double>(i < ofA ? ofA : 4 - ofA));
            }
            const Vec3 against = aGoes - bGoes;
            const double speed = dot(against, against);
            // Two sides that run the same way have no plane across both: one along a side and along the way they go.
            const bool ofSides = pair.kind == PairToProtect::Kind::SideAndSide;
            const Vec3 alongSideOfA = ofSides ? cross(a.positions[pair.particles[1]] - a.positions[pair.particles[0]], against) : Vec3{};
            const Vec3 alongSideOfB = ofSides ? cross(b.positions[pair.particles[3]] - b.positions[pair.particles[2]], against) : Vec3{};
            for (const Vec3 along : {acrossOf(pair, a.positions, b.positions), speed > 0.0 ? between - against * (dot(between, against) / speed) : Vec3{},
                                     alongSideOfA, alongSideOfB}) {
                if (const Way other = wayAlong(along); other.left() > way.left()) {
                    way = other;
                }
            }
        }
        if (way.left() >= 1.0) {
            continue;
        }
        const Vec3 fromBToA = way.fromBToA;
        const double room = way.room, aGoes = way.aGoes, bGoes = way.bGoes;
        bool holds = false;
        for (std::size_t i = 0; i < pair.particles.size(); ++i) {
            const bool isOfA = i < ofA;
            const uint32_t particle = pair.particles[i];
            const double goes = isOfA ? -dot(goesOfA(particle), fromBToA) : dot(goesOfB(particle), fromBToA);
            const double mayGo = room * (isOfA ? aGoes : bGoes) / (aGoes + bGoes);
            if (goes > mayGo) {
                double& wayLeft = m_wayLeft[isOfA ? pair.surfaceA : pair.surfaceB][particle];
                wayLeft = std::min(wayLeft, mayGo / goes);
                holds = true;
            }
        }
        shortened.pairsThatHold += holds ? 1 : 0;
    }
    for (std::size_t s = 0; s < surfaces.size(); ++s) {
        for (std::size_t k = 0; k < m_wayLeft[s].size(); ++k) {
            if (const double wayLeft = m_wayLeft[s][k]; wayLeft < 1.0) {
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
