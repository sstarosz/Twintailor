#include "twintailor/cloth/NearSkin.h"

#include <algorithm>
#include <cmath>
#include <optional>

#include "twintailor/sim/Body.h"
#include "twintailor/sim/Skin.h"

namespace twintailor::cloth {

namespace {

// A triangle over a corner of the skin that it can rest on. O(1), and O(edges of the corner) where the corner is under it.
std::optional<OverSkin> overCorner(const std::array<Vec3, 3>& triangle,
                                   const sim::Skin& skin,
                                   uint32_t corner) {
    const Vec3 normal = normalized(cross(triangle[1] - triangle[0], triangle[2] - triangle[0]));
    const Vec3 at = skin.at(corner);
    std::array<double, 3> shares{};
    for (std::size_t k = 0; k < 3; ++k) {
        shares[k] = dot(normal, cross(triangle[(k + 1) % 3] - at, triangle[(k + 2) % 3] - at));
    }
    const double whole = shares[0] + shares[1] + shares[2];
    if (std::ranges::min(shares) < 0.0 || whole <= 0.0) {
        return std::nullopt;
    }
    for (const Vec3 outward : {normal, normal * -1.0}) {
        if (skin.carriesOnCorner(corner, outward)) {
            return OverSkin{.kind = OverSkin::Kind::TriangleOverCorner,
                            .shares = {shares[0] / whole, shares[1] / whole, shares[2] / whole},
                            .outward = outward,
                            .onSkin = at,
                            .height = dot(outward, triangle[0] - at)};
        }
    }
    return std::nullopt;
}

// A side of a triangle across an edge of the skin that it can rest on. O(1).
std::optional<OverSkin> overEdge(Vec3 from,
                                 Vec3 to,
                                 const sim::Skin& skin,
                                 const sim::Skin::Triangle& onSkin,
                                 std::size_t itsSide) {
    constexpr double alongEachOther = 1e-6;  // the sine squared
    const Vec3 side = to - from;
    const Vec3 edgeFrom = skin.at(onSkin.corners[itsSide]);
    const Vec3 along = skin.at(onSkin.corners[(itsSide + 1) % 3]) - edgeFrom;
    const Vec3 across = cross(side, along);
    const double squared = dot(across, across);
    if (squared <= alongEachOther * dot(side, side) * dot(along, along)) {
        return std::nullopt;
    }
    const Vec3 apart = edgeFrom - from;
    const double ofSide = dot(cross(apart, along), across) / squared;
    const double ofEdge = dot(cross(apart, side), across) / squared;
    if (ofSide < 0.0 || ofSide > 1.0 || ofEdge < 0.0 || ofEdge > 1.0) {
        return std::nullopt;
    }
    const Vec3 normal = across * (1.0 / std::sqrt(squared));
    for (const Vec3 outward : {normal, normal * -1.0}) {
        if (skin.carriesOnSide(onSkin, itsSide, outward)) {
            return OverSkin{.kind = OverSkin::Kind::SideOverEdge,
                            .shares = {1.0 - ofSide, ofSide, 0.0},
                            .outward = outward,
                            .onSkin = edgeFrom + along * ofEdge,
                            .height = dot(outward, from - edgeFrom)};
        }
    }
    return std::nullopt;
}

// A skin edge far along the cloth, or the far side of a thin body, lies under it too by its height alone. Skin comes through on the
// side that the particles are on, no deeper than their triangle is large. Where they hang down both sides of an upright sheet, what
// they face cancels out, and says nothing. O(1).
bool comesThrough(const OverSkin& over,
                  Vec3 particlesFace,
                  double triangleReaches) {
    constexpr double leastAlike = 0.2;  // the cosine
    constexpr double saysNothing = 0.5;
    return over.height > -2.0 * triangleReaches && dot(over.outward, particlesFace) > leastAlike * (length(particlesFace) - saysNothing);
}

}  // namespace

std::span<const OverSkin> NearSkin::find(const ClothSurface& cloth,
                                         std::span<const std::uint8_t> sidesByTriangle,
                                         const sim::DistanceField& body,
                                         double seenFrom,
                                         const Pose& stands,
                                         const Pose& arrives) {
    m_found.clear();
    // All is looked at as the body has it: seen from there the skin stands still.
    const Pose toBody = stands.back();
    const Pose toBodyThen = arrives.back();
    const sim::Skin& skin = body.skin();
    for (uint32_t t = 0; t < cloth.triangles.size(); ++t) {
        const std::array<uint32_t, 3>& corners = cloth.triangles[t];
        std::array<Vec3, 3> at{};
        std::array<Vec3, 3> moves{};
        double farthestMove = 0.0;
        for (std::size_t k = 0; k < 3; ++k) {
            const Vec3 position = cloth.positions[corners[k]];
            at[k] = toBody(position);
            moves[k] = toBodyThen(position + cloth.movesUntilNextSearch[corners[k]]) - at[k];
            farthestMove = std::max(farthestMove, length(moves[k]));
        }
        const Vec3 middle = (at[0] + at[1] + at[2]) * (1.0 / 3.0);
        const double around = std::max({length(at[0] - middle), length(at[1] - middle), length(at[2] - middle)});
        if (std::min(body.contact(middle).distance, body.band()) > seenFrom + farthestMove + around + body.coarseness()) {
            continue;
        }
        const Vec3 normal = normalized(cross(at[1] - at[0], at[2] - at[0]));
        Bounds3 box{at[0], at[0]};
        double low = dot(normal, at[0]);
        double high = low;
        for (std::size_t k = 0; k < 3; ++k) {
            box.include(at[k]);
            box.include(at[k] + moves[k]);
            low = std::min(low, dot(normal, at[k] + moves[k]));
            high = std::max(high, dot(normal, at[k] + moves[k]));
        }
        const Vec3 wider{seenFrom, seenFrom, seenFrom};
        box = {box.min - wider, box.max + wider};
        // `gone` of the way, the cloth lies over the skin like this.
        const auto keep = [&](std::optional<OverSkin> over, double gone, uint32_t feature, const std::array<std::size_t, 3>& its) {
            if (!over) {
                return;
            }
            Vec3 particlesFace{};
            double sinks = 0.0;
            for (std::size_t k = 0; k < 3; ++k) {
                over->particles[k] = corners[its[k]];
                sinks -= over->shares[k] * dot(over->outward, moves[its[k]]) * (1.0 - gone);
                if (over->height < 0.0 && over->shares[k] > 0.0) {
                    particlesFace = particlesFace + body.nearestSkin(at[its[k]]).outward * over->shares[k];
                }
            }
            if (over->height - std::max(0.0, sinks) <= seenFrom && (over->height >= 0.0 || comesThrough(*over, particlesFace, around))) {
                over->feature = feature;
                over->outward = stands.turn(over->outward);
                over->onSkin = stands(over->onSkin);
                m_found.push_back(*over);
            }
        };
        // Cloth that is farther off is looked at where it arrives: what it lies over now may be far from what it comes to.
        const auto goneTo = [&](Vec3 fromSkin, Vec3 across, Vec3 move) {
            const double height = dot(across, fromSkin);
            const double nearer = height > 0.0 ? -dot(across, move) : dot(across, move);
            const double far = std::abs(height) - seenFrom * length(across);
            return far > 0.0 && nearer > 0.0 ? std::min(1.0, far / nearer) : 0.0;
        };
        const auto then = [&](std::size_t k, double gone) { return at[k] + moves[k] * gone; };
        const Vec3 moveOfAll = (moves[0] + moves[1] + moves[2]) * (1.0 / 3.0);
        skin.eachNear(box, {normal, low - seenFrom, high + seenFrom}, [&](const sim::Skin::Triangle& onSkin) {
            for (std::size_t i = 0; i < 3; ++i) {
                const Vec3 corner = skin.at(onSkin.corners[i]);
                if (onSkin.cornersItIsFirstOf >> i & 1U) {
                    const double gone = goneTo(at[0] - corner, normal, moveOfAll);
                    keep(overCorner({then(0, gone), then(1, gone), then(2, gone)}, skin, onSkin.corners[i]), gone, t, {0, 1, 2});
                }
                for (std::size_t k = 0; k < 3 && onSkin.across[i] != sim::Skin::Triangle::notBentOut; ++k) {
                    if (sidesByTriangle[t] >> k & 1U) {
                        const std::size_t next = (k + 1) % 3;
                        const Vec3 across = cross(at[next] - at[k], skin.at(onSkin.corners[(i + 1) % 3]) - corner);
                        const double gone = goneTo(at[k] - corner, across, (moves[k] + moves[next]) * 0.5);
                        keep(overEdge(then(k, gone), then(next, gone), skin, onSkin, i), gone, static_cast<uint32_t>(3 * t + k),
                             {k, next, (k + 2) % 3});
                    }
                }
            }
        });
    }
    return m_found;
}

}  // namespace twintailor::cloth
