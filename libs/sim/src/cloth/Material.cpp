#include "twintailor/cloth/Material.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <map>
#include <numbers>
#include <optional>
#include <span>
#include <utility>

namespace twintailor::cloth {

StretchStiffness stretchStiffnessOf(const PanelMesh& fabric) {
    constexpr double dynOfAGramForce = 980.665;
    constexpr double pullAlongThreads = 100.0;  // gf on each cm of width, for which a fabric's stretch is given
    constexpr double pullOnBias = 5.0;
    constexpr double infinite = std::numeric_limits<double>::infinity();
    // Strain for each gf on a cm of width.
    const double warpGives = fabric.stretchWarp / 100.0 / pullAlongThreads;
    const double weftGives = fabric.stretchWeft / 100.0 / pullAlongThreads;
    const double biasGives = fabric.stretchBias / 100.0 / pullOnBias;
    // On the bias a pull is half along each thread, which makes the strip longer by a quarter of what each gives, and
    // shears the cloth by half of itself, of which half again is length.
    const double byShear = biasGives - (warpGives + weftGives) / 4.0;
    return {.warp = warpGives > 0.0 ? dynOfAGramForce / warpGives : infinite,
            .weft = weftGives > 0.0 ? dynOfAGramForce / weftGives : infinite,
            .shear = byShear > 0.0 ? dynOfAGramForce / (4.0 * byShear) : infinite};
}

std::vector<TriangleAtRest> trianglesAtRest(const PanelMesh& mesh) {
    const double grain = mesh.grain * std::numbers::pi / 180.0;
    const Vec2 warp{-std::sin(grain), std::cos(grain)};
    const Vec2 weft{std::cos(grain), std::sin(grain)};
    std::vector<TriangleAtRest> made(mesh.triangles.size());
    for (std::size_t t = 0; t < mesh.triangles.size(); ++t) {
        const auto& [a, b, c] = mesh.triangles[t];
        const Vec2 ab = mesh.points[b] - mesh.points[a];
        const Vec2 ac = mesh.points[c] - mesh.points[a];
        const double twice = cross(ab, ac);
        if (twice == 0.0) {
            continue;
        }
        // A thread `d` of the flat pattern is ab * (d x ac) / twice + ac * (ab x d) / twice.
        made[t] = {.warpB = cross(warp, ac) / twice,
                   .warpC = cross(ab, warp) / twice,
                   .weftB = cross(weft, ac) / twice,
                   .weftC = cross(ab, weft) / twice,
                   .area = std::abs(twice) / 2.0};
    }
    return made;
}

double dampingTimeOf(const PanelMesh& fabric) { return fabric.damping / 100.0 / (2.0 * std::numbers::pi); }

BendStiffness bendStiffnessOf(const PanelMesh& fabric) {
    constexpr double dynCmOfAMicroNewtonMetre = 10.0;
    const double warp = fabric.stiffnessWarp * dynCmOfAMicroNewtonMetre;
    const double weft = fabric.stiffnessWeft * dynCmOfAMicroNewtonMetre;
    return {.warp = warp, .weft = weft, .twist = std::sqrt(warp * weft)};
}

namespace {

// Up to three by three, row by row.
using Small = std::array<double, 9>;

// Of the upper left n by n of a symmetric matrix. Nothing where it has none.
std::optional<Small> inverseOf(const Small& m,
                               int n) {
    Small made{};
    if (n == 1) {
        if (m[0] == 0.0) {
            return std::nullopt;
        }
        made[0] = 1.0 / m[0];
        return made;
    }
    if (n == 2) {
        const double det = m[0] * m[4] - m[1] * m[3];
        if (det == 0.0) {
            return std::nullopt;
        }
        made[0] = m[4] / det, made[1] = -m[1] / det, made[3] = -m[3] / det, made[4] = m[0] / det;
        return made;
    }
    const double det = m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]);
    if (det == 0.0) {
        return std::nullopt;
    }
    made = {(m[4] * m[8] - m[5] * m[7]) / det, (m[2] * m[7] - m[1] * m[8]) / det, (m[1] * m[5] - m[2] * m[4]) / det,
            (m[5] * m[6] - m[3] * m[8]) / det, (m[0] * m[8] - m[2] * m[6]) / det, (m[2] * m[3] - m[0] * m[5]) / det,
            (m[3] * m[7] - m[4] * m[6]) / det, (m[1] * m[6] - m[0] * m[7]) / det, (m[0] * m[4] - m[1] * m[3]) / det};
    return made;
}

// A side's turn for a curve of the warp of 1 / cm, of the weft, and for a twist of 1 / cm, while all are small.
using Response = std::array<double, 3>;

// How far the cloth is lifted at a place, `to` from where the lift is none, for each of the three: the cloth lifted to
// 1/2 * (curve of the warp * w² + of the weft * f² + 2 * twist * w * f) at (w, f).
Response liftedAt(Vec2 to,
                  Vec2 warp,
                  Vec2 weft) {
    const double w = dot(to, warp);
    const double f = dot(to, weft);
    return {0.5 * w * w, 0.5 * f * f, w * f};
}

// Of a side with cloth that is free to turn on both of its sides. A far corner lifted by its height over the side turns
// its triangle by 1; the side's ends the other way, by how near the corner's foot on the side is to each.
Response responseOf(const SideAtRest& side,
                    const PanelMesh& mesh,
                    Vec2 warp,
                    Vec2 weft) {
    const Vec2 a = mesh.points[side.a];
    const Vec2 along = mesh.points[side.b] - a;
    const double length2 = dot(along, along);
    const Response atB = liftedAt(along, warp, weft);
    Response made{};
    for (const uint32_t far : {side.left, side.right}) {
        const Vec2 to = mesh.points[far] - a;
        const double foot = dot(to, along) / length2;
        const double height = std::abs(cross(along, to)) / std::sqrt(length2);
        const Response atFar = liftedAt(to, warp, weft);
        for (std::size_t which = 0; which < 3; ++which) {
            made[which] += (atFar[which] - foot * atB[which]) / height;
        }
    }
    return made;
}

// Of a side with a wall on one of its sides, which turns nothing: the cloth leaves the side level and straight, and only
// how it curves away from it lifts the far corner of the triangle that is free, as far as that stands from the side.
Response responseBesideAWall(const SideAtRest& side,
                             uint32_t farCornerOfFreeTriangle,
                             const PanelMesh& mesh,
                             Vec2 warp,
                             Vec2 weft) {
    const Vec2 along = mesh.points[side.b] - mesh.points[side.a];
    const double length2 = dot(along, along);
    const Vec2 to = mesh.points[farCornerOfFreeTriangle] - mesh.points[side.a];
    const double height = std::abs(cross(along, to)) / std::sqrt(length2);
    Response made = liftedAt(to - along * (dot(to, along) / length2), warp, weft);
    for (double& each : made) {
        each /= height;
    }
    return made;
}

}  // namespace

BendsAtRest bendsAtRest(const PanelMesh& mesh,
                        const std::vector<bool>& held) {
    const BendStiffness fabric = bendStiffnessOf(mesh);
    const double grain = mesh.grain * std::numbers::pi / 180.0;
    const Vec2 warp{-std::sin(grain), std::cos(grain)};
    const Vec2 weft{std::cos(grain), std::sin(grain)};
    // A crease's angle, by the two particles of each stretch of it.
    std::map<std::pair<uint32_t, uint32_t>, double> creased;
    for (const Hinge& hinge : mesh.hinges) {
        const Vec2 middle = (mesh.points[hinge.a] + mesh.points[hinge.b]) * 0.5;
        creased[std::minmax(hinge.a, hinge.b)] = mesh.creases[hinge.crease].angleAt(middle) * std::numbers::pi / 180.0;
    }

    BendsAtRest made;
    made.triangles.resize(mesh.triangles.size());
    // Each side by its two particles, with the triangle that had it first and which of its sides it is.
    struct Half {
        uint32_t triangle = 0;
        int side = 0;
    };
    std::map<std::pair<uint32_t, uint32_t>, Half> open;
    for (uint32_t t = 0; t < mesh.triangles.size(); ++t) {
        const auto& triangle = mesh.triangles[t];
        for (int i = 0; i < 3; ++i) {
            const uint32_t from = triangle[i];
            const uint32_t to = triangle[(i + 1) % 3];
            const auto [other, first] = open.try_emplace(std::minmax(from, to), Half{t, i});
            if (first) {
                continue;
            }
            const auto& before = mesh.triangles[other->second.triangle];
            const auto crease = creased.find(std::minmax(from, to));
            made.triangles[t].sides[i] = made.triangles[other->second.triangle].sides[other->second.side] =
                static_cast<uint32_t>(made.sides.size());
            made.sides.push_back({.a = to,
                                  .b = from,
                                  .left = before[(other->second.side + 2) % 3],
                                  .right = triangle[(i + 2) % 3],
                                  .turn = crease == creased.end() ? 0.0 : crease->second});
        }
    }
    if (fabric.warp <= 0.0 || fabric.weft <= 0.0) {
        return made;  // no stiffness: nothing is held
    }

    const auto isHeld = [&](uint32_t particle) { return particle < held.size() && held[particle]; };
    std::vector<Response> responses;
    responses.reserve(made.sides.size());
    for (const SideAtRest& side : made.sides) {
        // A triangle whose three particles are held is a wall.
        const bool sideHeld = isHeld(side.a) && isHeld(side.b);
        const bool wallOnLeft = sideHeld && isHeld(side.left);
        const bool wallOnRight = sideHeld && isHeld(side.right);
        responses.push_back(wallOnLeft && wallOnRight ? Response{}
                            : wallOnLeft              ? responseBesideAWall(side, side.right, mesh, warp, weft)
                            : wallOnRight             ? responseBesideAWall(side, side.left, mesh, warp, weft)
                                                      : responseOf(side, mesh, warp, weft));
    }
    // What the cloth holds for each cm² is 1/2 * (warp * its curve² + weft * its curve² + 2 * twist * its twist²).
    const std::array<double, 3> eases{1.0 / fabric.warp, 1.0 / fabric.weft, 1.0 / (2.0 * fabric.twist)};
    // How large the inverse of a triangle's responses may be for its size; an even triangle has 1.2.
    constexpr double thinnest = 8.0;
    for (uint32_t t = 0; t < mesh.triangles.size(); ++t) {
        TriangleBendAtRest& triangle = made.triangles[t];
        const auto& [a, b, c] = mesh.triangles[t];
        const double area = std::abs(cross(mesh.points[b] - mesh.points[a], mesh.points[c] - mesh.points[a])) / 2.0;
        if (area == 0.0 || (isHeld(a) && isHeld(b) && isHeld(c))) {
            continue;
        }
        // Of the sides in `which`: responses * weights * responses transposed, inverted. With the cloth's eases as
        // weights that is what the triangle holds for each cm²; with none, how well the turns tell its curvature.
        const auto holds = [&](std::span<const int> which, const std::array<double, 3>& weights) {
            Small m{};
            const int n = static_cast<int>(which.size());
            for (int i = 0; i < n; ++i) {
                for (int j = 0; j < n; ++j) {
                    const Response& ri = responses[triangle.sides[which[i]]];
                    const Response& rj = responses[triangle.sides[which[j]]];
                    m[i * 3 + j] = ri[0] * weights[0] * rj[0] + ri[1] * weights[1] * rj[1] + ri[2] * weights[2] * rj[2];
                }
            }
            return inverseOf(m, n);
        };
        // Sides that do not tell the curvature at all have no inverse, or by rounding one that is no size: both are
        // told as too thin for any limit.
        const auto told = [&](std::span<const int> which) {
            const std::optional<Small> inverse = holds(which, {1.0, 1.0, 1.0});
            const double size2 = inverse ? ((*inverse)[0] + (*inverse)[4] + (*inverse)[8]) * area : 0.0;
            return size2 > 0.0 ? std::sqrt(size2) : std::numeric_limits<double>::infinity();
        };
        std::vector<int> which;
        for (int i = 0; i < 3; ++i) {
            if (triangle.sides[i] != TriangleBendAtRest::noSide) {
                which.push_back(i);
            }
        }
        const bool inside = which.size() == 3;
        // Too thin to tell: the side whose turn says least is left out, as often as it takes.
        while (which.size() > 1 && told(which) > thinnest) {
            std::size_t leastTold = 0;
            double best = std::numeric_limits<double>::infinity();
            for (std::size_t leave = 0; leave < which.size(); ++leave) {
                std::vector<int> without = which;
                without.erase(without.begin() + static_cast<std::ptrdiff_t>(leave));
                if (const double size = told(without); size < best) {
                    best = size, leastTold = leave;
                }
            }
            which.erase(which.begin() + static_cast<std::ptrdiff_t>(leastTold));
        }
        made.thinTriangles += inside && which.size() < 3 ? 1 : 0;
        const std::optional<Small> each = which.empty() ? std::nullopt : holds(which, eases);
        if (!each) {
            continue;
        }
        constexpr std::array<std::array<int, 3>, 3> place{{{0, 1, 2}, {1, 3, 4}, {2, 4, 5}}};
        for (std::size_t i = 0; i < which.size(); ++i) {
            for (std::size_t j = i; j < which.size(); ++j) {
                triangle.stiffness[place[which[i]][which[j]]] = area * (*each)[i * 3 + j];
            }
        }
    }
    return made;
}

}  // namespace twintailor::cloth
