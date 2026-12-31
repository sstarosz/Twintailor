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
    const double warp = warpGives > 0.0 ? dynOfAGramForce / warpGives : infinite;
    const double weft = weftGives > 0.0 ? dynOfAGramForce / weftGives : infinite;
    // A fabric may be given less stretch on the bias than its threads alone make there, which no cloth has. It is as hard
    // to shear as its softer threads are to stretch, and no harder: far harder, and the solve of the lengths throws it apart.
    const double shear = byShear > 0.0 ? dynOfAGramForce / (4.0 * byShear) : infinite;
    return {.warp = warp, .weft = weft, .shear = std::min({shear, warp, weft})};
}

namespace {

struct ThreadsOfPattern {
    Vec2 warp, weft;
};

ThreadsOfPattern threadsOfPattern(const PanelMesh& mesh) {
    const double grain = mesh.grain * std::numbers::pi / 180.0;
    return {{-std::sin(grain), std::cos(grain)}, {std::cos(grain), std::sin(grain)}};
}

}  // namespace

std::vector<TriangleAtRest> trianglesAtRest(const PanelMesh& mesh) {
    const auto [warp, weft] = threadsOfPattern(mesh);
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

// How far the cloth is lifted at a place, `to` from where the lift is none, for each of the three: the cloth lifted to
// 1/2 * (curve of the warp * w² + of the weft * f² + 2 * twist * w * f) at (w, f).
BendResponse liftedAt(Vec2 to,
                      Vec2 warp,
                      Vec2 weft) {
    const double w = dot(to, warp);
    const double f = dot(to, weft);
    return {0.5 * w * w, 0.5 * f * f, w * f};
}

// How far the triangle on one side of a side turns about it: its far corner lifted by its height over the side turns it
// by 1; the side's ends the other way, by how near the corner's foot on the side is to each. `along` is the side and `to`
// the far corner, both from the side's start.
BendResponse turnOfTriangle(Vec2 along,
                            Vec2 to,
                            Vec2 warp,
                            Vec2 weft) {
    const double length2 = dot(along, along);
    const double foot = dot(to, along) / length2;
    const double height = std::abs(cross(along, to)) / std::sqrt(length2);
    const BendResponse atEnd = liftedAt(along, warp, weft);
    BendResponse made = liftedAt(to, warp, weft);
    for (std::size_t which = 0; which < 3; ++which) {
        made[which] = (made[which] - foot * atEnd[which]) / height;
    }
    return made;
}

// Of a side with cloth that is free to turn on both of its sides.
BendResponse responseOf(const SideAtRest& side,
                        const PanelMesh& mesh,
                        Vec2 warp,
                        Vec2 weft) {
    const Vec2 a = mesh.points[side.a];
    const Vec2 along = mesh.points[side.b] - a;
    BendResponse made = turnOfTriangle(along, mesh.points[side.left] - a, warp, weft);
    const BendResponse right = turnOfTriangle(along, mesh.points[side.right] - a, warp, weft);
    for (std::size_t which = 0; which < 3; ++which) {
        made[which] += right[which];
    }
    return made;
}

// Of a side with a wall on one of its sides, which turns nothing: the cloth leaves the side level and straight, and only
// how it curves away from it lifts the far corner of the triangle that is free, as far as that stands from the side.
BendResponse responseBesideAWall(Vec2 along,
                                 Vec2 to,
                                 Vec2 warp,
                                 Vec2 weft) {
    const double length2 = dot(along, along);
    const double height = std::abs(cross(along, to)) / std::sqrt(length2);
    BendResponse made = liftedAt(to - along * (dot(to, along) / length2), warp, weft);
    for (double& each : made) {
        each /= height;
    }
    return made;
}

// How hard the fabric is to bend round a line that runs square to `across`: the moment on each cm of the line for a curve of 1 / cm.
double stiffnessAcross(const BendStiffness& fabric,
                       Vec2 across,
                       Vec2 warp,
                       Vec2 weft) {
    const double w = dot(across, warp) * dot(across, warp);
    const double f = dot(across, weft) * dot(across, weft);
    return fabric.warp * w * w + fabric.weft * f * f + 2.0 * fabric.twist * w * f;
}

// An outline triangle's side, and its far corner from the side's start.
struct SideOfOutline {
    Vec2 along, to;
};

SideOfOutline sideOf(const OutlineTriangle& at) {
    const std::array<uint32_t, 3>& corners = at.mesh->triangles[at.triangle];
    const Vec2 a = at.mesh->points[corners[at.side]];
    return {at.mesh->points[corners[(at.side + 1) % 3]] - a, at.mesh->points[corners[(at.side + 2) % 3]] - a};
}

}  // namespace

BendsAtRest bendsAtRest(const PanelMesh& mesh,
                        const std::vector<bool>& held) {
    const BendStiffness fabric = bendStiffnessOf(mesh);
    const auto [warp, weft] = threadsOfPattern(mesh);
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
    const auto isHeld = [&](uint32_t particle) { return particle < held.size() && held[particle]; };
    made.responses.reserve(made.sides.size());
    for (const SideAtRest& side : made.sides) {
        // A triangle whose three particles are held is a wall.
        const bool sideHeld = isHeld(side.a) && isHeld(side.b);
        const bool wallOnLeft = sideHeld && isHeld(side.left);
        const bool wallOnRight = sideHeld && isHeld(side.right);
        const Vec2 a = mesh.points[side.a];
        const auto besideAWall = [&](uint32_t farCornerOfFreeTriangle) {
            return responseBesideAWall(mesh.points[side.b] - a, mesh.points[farCornerOfFreeTriangle] - a, warp, weft);
        };
        made.responses.push_back(wallOnLeft && wallOnRight ? BendResponse{}
                                 : wallOnLeft              ? besideAWall(side.right)
                                 : wallOnRight             ? besideAWall(side.left)
                                                           : responseOf(side, mesh, warp, weft));
    }
    for (uint32_t t = 0; t < mesh.triangles.size(); ++t) {
        TriangleBendAtRest& triangle = made.triangles[t];
        const auto& [a, b, c] = mesh.triangles[t];
        const double area = std::abs(cross(mesh.points[b] - mesh.points[a], mesh.points[c] - mesh.points[a])) / 2.0;
        if (isHeld(a) && isHeld(b) && isHeld(c)) {
            continue;
        }
        std::array<const BendResponse*, 3> responses{};
        for (std::size_t i = 0; i < 3; ++i) {
            responses[i] = triangle.sides[i] == TriangleBendAtRest::noSide ? nullptr : &made.responses[triangle.sides[i]];
        }
        const TriangleBend bend = bendOfTriangle(fabric, area, responses);
        triangle.stiffness = bend.stiffness;
        made.thinTriangles += area > 0.0 && bend.sidesUsed < 3 && std::ranges::none_of(responses, [](auto* each) { return !each; }) ? 1 : 0;
    }
    return made;
}

TriangleBend bendOfTriangle(const BendStiffness& fabric,
                            double area,
                            const std::array<const BendResponse*, 3>& responses) {
    TriangleBend made;
    if (area <= 0.0 || fabric.warp <= 0.0 || fabric.weft <= 0.0) {
        return made;
    }
    // What the cloth holds for each cm² is 1/2 * (warp * its curve² + weft * its curve² + 2 * twist * its twist²).
    const std::array<double, 3> eases{1.0 / fabric.warp, 1.0 / fabric.weft, 1.0 / (2.0 * fabric.twist)};
    // How large the inverse of a triangle's responses may be for its size; an even triangle has 1.2.
    constexpr double thinnest = 8.0;
    // Some of the triangle's sides.
    struct Which {
        std::array<std::size_t, 3> sides{};
        int count = 0;

        Which without(int left) const {
            Which less;
            for (int i = 0; i < count; ++i) {
                if (i != left) {
                    less.sides[less.count++] = sides[i];
                }
            }
            return less;
        }
    };
    // Of the sides in `which`: responses * weights * responses transposed, inverted. With the cloth's eases as
    // weights that is what the triangle holds for each cm²; with none, how well the turns tell its curvature.
    const auto holds = [&](const Which& which, const std::array<double, 3>& weights) {
        Small m{};
        for (int i = 0; i < which.count; ++i) {
            for (int j = 0; j < which.count; ++j) {
                const BendResponse& ri = *responses[which.sides[i]];
                const BendResponse& rj = *responses[which.sides[j]];
                m[i * 3 + j] = ri[0] * weights[0] * rj[0] + ri[1] * weights[1] * rj[1] + ri[2] * weights[2] * rj[2];
            }
        }
        return inverseOf(m, which.count);
    };
    // Sides that do not tell the curvature at all have no inverse, or by rounding one that is no size: both are
    // told as too thin for any limit.
    const auto told = [&](const Which& which) {
        const std::optional<Small> inverse = holds(which, {1.0, 1.0, 1.0});
        const double size2 = inverse ? ((*inverse)[0] + (*inverse)[4] + (*inverse)[8]) * area : 0.0;
        return size2 > 0.0 ? std::sqrt(size2) : std::numeric_limits<double>::infinity();
    };
    Which which;
    for (std::size_t i = 0; i < 3; ++i) {
        if (responses[i]) {
            which.sides[which.count++] = i;
        }
    }
    // Too thin to tell: the side whose turn says least is left out, as often as it takes.
    while (which.count > 1 && told(which) > thinnest) {
        int leastTold = 0;
        double best = std::numeric_limits<double>::infinity();
        for (int leave = 0; leave < which.count; ++leave) {
            if (const double size = told(which.without(leave)); size < best) {
                best = size, leastTold = leave;
            }
        }
        which = which.without(leastTold);
    }
    made.sidesUsed = which.count;
    const std::optional<Small> each = which.count == 0 ? std::nullopt : holds(which, eases);
    if (!each) {
        return made;
    }
    constexpr std::array<std::array<int, 3>, 3> place{{{0, 1, 2}, {1, 3, 4}, {2, 4, 5}}};
    for (int i = 0; i < which.count; ++i) {
        for (int j = i; j < which.count; ++j) {
            made.stiffness[place[which.sides[i]][which.sides[j]]] = area * (*each)[i * 3 + j];
        }
    }
    return made;
}

BendResponse responseAtSeam(const OutlineTriangle& one,
                            const OutlineTriangle& other,
                            SidesRun run) {
    const auto [warp, weft] = threadsOfPattern(*one.mesh);
    const auto [otherWarp, otherWeft] = threadsOfPattern(*other.mesh);
    const SideOfOutline side = sideOf(one);
    const SideOfOutline otherSide = sideOf(other);
    const auto squareTo = [](Vec2 along) { return Vec2{-along.y, along.x} * (1.0 / length(along)); };
    const double stiffness = stiffnessAcross(bendStiffnessOf(*one.mesh), squareTo(side.along), warp, weft);
    const double otherStiffness = stiffnessAcross(bendStiffnessOf(*other.mesh), squareTo(otherSide.along), otherWarp, otherWeft);
    const double curvesMore = otherStiffness > 0.0 ? stiffness / otherStiffness : 0.0;
    // The other triangle laid flat beside this one, its side at its own length where one of the two is gathered.
    const double length2 = dot(otherSide.along, otherSide.along);
    const double footFromItsStart = dot(otherSide.to, otherSide.along) / length2;
    const double foot = run == SidesRun::AgainstEachOther ? 1.0 - footFromItsStart : footFromItsStart;
    const double height = cross(otherSide.along, otherSide.to) / std::sqrt(length2);
    const Vec2 laid = side.along * foot - squareTo(side.along) * height;
    BendResponse made = turnOfTriangle(side.along, side.to, warp, weft);
    const BendResponse across = turnOfTriangle(side.along, laid, warp, weft);
    for (std::size_t which = 0; which < 3; ++which) {
        made[which] += curvesMore * across[which];
    }
    return made;
}

BendResponse responseAtSeamBesideAWall(const OutlineTriangle& one) {
    const auto [warp, weft] = threadsOfPattern(*one.mesh);
    const SideOfOutline side = sideOf(one);
    return responseBesideAWall(side.along, side.to, warp, weft);
}

}  // namespace twintailor::cloth
