#include "Solver.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <numeric>
#include <numbers>
#include <optional>
#include <queue>
#include <ranges>
#include <tuple>
#include <utility>
#include <vector>

#include <emmintrin.h>

#include "Locator.h"
#include "Spread.h"
#include "Touching.h"
#include "twintailor/sim/Environment.h"
#include "twintailor/core/Units.h"

namespace twintailor::sim::xpbd {

namespace {
constexpr std::uint32_t none = 0xFFFFFFFFU;  // as a panel's first particle: it has none
constexpr double stepSeconds = 1.0 / 60.0;   // how far Solver::step moves time on
// How many sub-steps a step is cut into, for cloth with particles defaultParticleDistance apart; finer cloth
// takes more, in proportion (Solver::substeps), up to the most.
constexpr int subSteps = 30;
constexpr int mostSubSteps = 960;
// g/s2 for each % a fabric stretches (Fabric::stretchWarp): the pull it is measured with, over the part longer it
// gets. On the bias the threads only turn, and cloth is four times as easy to shear as to stretch so.
constexpr double stretchPull = 98.07 * 1000.0 * 100.0, biasPull = 98.07 * 1000.0 * 5.0 / 4.0;
constexpr double unstretchedLengthCompliance = 1e-7;
constexpr double sharpFoldCompliance = 5e-3;  // of the default fabric; a stiffer one has less (Solver::bendsBetween)
constexpr double closedWithin = 0.2_cm;       // a stitch this short is closed
constexpr double nearlyShutWithin =
    2.0_cm;  // with every stitch this short, no cloth is on its way through other cloth or round the body any more
constexpr double skinPlaces = 0.7_cm;   // a triangle is kept off the skin at places no further apart than this
constexpr uint32_t mostSkinPlaces = 6;  // but at no more than this along a side

// Whether each of a point's numbers is one.
bool somewhere(const Vec3& point) { return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z); }

// Over how many of its radii a round fold grows to its roundness from an end that is sewn: the seam presses
// the cloth flat there.
constexpr double roundGrowsOver = 8.0;
// Radians: a side that a round fold turns less than this is plain cloth.
constexpr double hardlyTurned = 0.02;

// A crease whose fold is round (PanelMesh::roundOf): the cloth turns about its line with a radius, over a band as wide as the turn
// is long on that circle, and not along the one line of particles. Each side of two triangles in the band
// turns its share: as far as its four particles are turned when the flat panel is rolled round the circle.
struct RoundFold {
    const CreaseLine* line = nullptr;
    Vec2 along{};  // the way the line runs on the flat panel
    double length = 0.0;
    double sharp = 0.0_cm;   // the radius of a fold pressed sharp, its two layers a layer apart
    double radius = 0.0_cm;  // its radius where nothing presses it
    bool sewnAtStart = false, sewnAtEnd = false;

    // Its radius `far` cm along the line.
    double radiusAt(double far) const {
        double grown = 1.0;
        if (sewnAtStart) {
            grown = std::min(grown, far / (roundGrowsOver * radius));
        }
        if (sewnAtEnd) {
            grown = std::min(grown, (length - far) / (roundGrowsOver * radius));
        }
        return sharp + (radius - sharp) * std::clamp(grown, 0.0, 1.0);
    }
    struct Turned {
        double turn = 0.0_rad;  // as a hinge's
        double off = 0.0_cm;    // from the line to the middle of the side
    };
    // How far the side from `flat[0]` to `flat[1]` is turned, with the far corner `flat[2]` on its left and
    // `flat[3]` on its right; nothing where the fold does not reach it.
    std::optional<Turned> turned(const std::array<Vec2, 4>& flat) const {
        const Vec2 middle = (flat[0] + flat[1]) * 0.5;
        const double whole = line->angleAt(middle) * std::numbers::pi / 180.0;
        const double round = radiusAt(dot(along, middle - line->start));
        const double band = std::abs(whole) * round;
        bool reached = false;
        std::array<Vec3, 4> rolled{};
        for (std::size_t k = 0; k < 4; ++k) {
            const Vec2 from = flat[k] - line->start;
            const double across = cross(along, from);
            const double far = dot(along, from);
            reached = reached || (std::abs(across) < band / 2.0 && far > -1e-6 && far < length + 1e-6);
            // Round the circle within the band, straight on beyond it; towards the front for a turn that is positive.
            const double onIt = std::clamp(across, -band / 2.0, band / 2.0);
            const double angle = onIt / round;
            const double beyond = across - onIt;
            rolled[k] = {far, round * std::sin(angle) + beyond * std::cos(angle),
                         std::copysign(round * (1.0 - std::cos(angle)) + beyond * std::sin(angle), whole)};
        }
        if (!reached) {
            return std::nullopt;
        }
        const Vec3 edge = rolled[1] - rolled[0];
        const Vec3 left = cross(edge, rolled[2] - rolled[0]);
        const Vec3 right = cross(rolled[0] - rolled[1], rolled[3] - rolled[1]);
        if (length3(edge) < 1e-12 || length3(left) < 1e-12 || length3(right) < 1e-12) {
            return std::nullopt;
        }
        const Vec3 leftFacing = normalized(left);
        const Vec3 rightFacing = normalized(right);
        const double turn = std::atan2(dot(cross(rightFacing, leftFacing), edge) / length3(edge), dot(rightFacing, leftFacing));
        if (std::abs(turn) < hardlyTurned) {
            return std::nullopt;
        }
        return Turned{turn, std::abs(cross(along, middle - line->start))};
    }
    static double length3(Vec3 v) { return twintailor::length(v); }
};

// The creases of a panel whose folds are round.
// `sewn` says for each of the panel's particles whether a stitch holds it.
std::vector<RoundFold> roundFoldsOf(const PanelMesh& panel,
                                    const std::vector<char>& sewn) {
    std::vector<RoundFold> folds;
    for (const CreaseLine& line : panel.creases) {
        const double length = twintailor::length(line.end - line.start);
        const double radius = panel.roundOf(line);
        const double sharp = panel.layerGap / 2.0;
        if (length < 1e-9 || radius <= 0.0) {
            continue;
        }
        // Whether the line ends on an edge that is sewn: the particle of the line nearest that end is on an
        // edge with a particle a stitch holds. A pleat is sewn so at its edge, its inner folds with it.
        const auto crease = static_cast<uint32_t>(&line - panel.creases.data());
        const auto sewnAt = [&](Vec2 end) {
            uint32_t nearest = none;
            for (const twintailor::Hinge& hinge : panel.hinges) {
                for (const uint32_t k : {hinge.a, hinge.b}) {
                    if (hinge.crease == crease && k < panel.points.size() &&
                        (nearest == none || twintailor::length(panel.points[k] - end) < twintailor::length(panel.points[nearest] - end))) {
                        nearest = k;
                    }
                }
            }
            if (nearest == none || sewn.empty()) {
                return false;
            }
            for (const EdgeParticles& edge : panel.edges) {
                if (std::ranges::contains(edge.points, nearest) &&
                    std::ranges::any_of(edge.points, [&](uint32_t k) { return k < sewn.size() && sewn[k] != 0; })) {
                    return true;
                }
            }
            return false;
        };
        folds.push_back({&line, (line.end - line.start) * (1.0 / length), length, sharp, radius, sewnAt(line.start), sewnAt(line.end)});
    }
    return folds;
}

// Cuts a panel's pattern across its longer way into strips of about as many particles each, and says which each
// particle is in. What holds cloth together (`joined`: particles that one thing holds) is then within a strip, or on
// the border of two, and what is on one border has no particle in common with what is on another: strips can be
// worked on side by side, and after them the borders. A panel too narrow for that has fewer strips, or one.
std::vector<uint32_t> stripsOf(const std::vector<Vec2>& points,
                               const std::vector<std::array<uint32_t, 4>>& joined,
                               std::size_t inAStrip) {
    const auto [left, right] = std::ranges::minmax(points | std::views::transform(&Vec2::x));
    const auto [bottom, top] = std::ranges::minmax(points | std::views::transform(&Vec2::y));
    std::vector<uint32_t> along(points.size());
    std::vector<uint32_t> strip(points.size(), 0);
    std::ranges::iota(along, uint32_t{0});
    std::ranges::stable_sort(along, {}, [&](uint32_t i) { return right - left > top - bottom ? points[i].x : points[i].y; });
    for (std::size_t strips = points.size() / inAStrip; strips > 1; --strips) {
        for (std::size_t n = 0; n < along.size(); ++n) {
            strip[along[n]] = static_cast<uint32_t>(n * strips / along.size());
        }
        std::vector<uint32_t> border(points.size(), none);
        const auto apart = [&](const std::array<uint32_t, 4>& who) {
            const auto [first, last] = std::ranges::minmax(who | std::views::transform([&](uint32_t i) { return strip[i]; }));
            if (first == last) {
                return true;
            }
            return last == first + 1 &&
                   std::ranges::all_of(who, [&](uint32_t i) { return std::exchange(border[i], first) == none || border[i] == first; });
        };
        // Each particle is on one border at most: looked at twice, as the first look marks them.
        if (std::ranges::all_of(joined, apart) && std::ranges::all_of(joined, [&](const std::array<uint32_t, 4>& who) {
                const uint32_t first = std::ranges::min(who | std::views::transform([&](uint32_t i) { return strip[i]; }));
                return std::ranges::all_of(who, [&](uint32_t i) { return strip[i] == first; }) ||
                       std::ranges::all_of(who, [&](uint32_t i) { return border[i] == first; });
            })) {
            return strip;
        }
    }
    std::ranges::fill(strip, 0);
    return strip;
}

}  // namespace

namespace {

// Which way the seam of a stitch runs at its first particle, in the flat panel: towards the nearest other particle there
// that the seam sews in the same way.
std::optional<Vec2> alongTheSeam(const ClothMesh& mesh,
                                 const Stitch& stitch) {
    const std::vector<Vec2>& flat = mesh.panels[stitch.panelA].points;
    std::optional<Vec2> nearest;
    for (const Stitch& other : mesh.stitches) {
        if (other.seam != stitch.seam || other.panelA != stitch.panelA || other.lap != stitch.lap) {
            continue;
        }
        const Vec2 way = flat[other.pointA] - flat[stitch.pointA];
        if (length(way) > 1e-9 && (!nearest || length(way) < length(*nearest))) {
            nearest = way;
        }
    }
    if (nearest) {
        nearest = *nearest * (1.0 / length(*nearest));
    }
    return nearest;
}

}  // namespace

Solver::Solver(const ClothMesh& mesh,
               const Drape& given,
               const std::atomic<bool>* stop)
    : m_time(given.time) {
    const Placement& start = given.at;
    m_firstOf.assign(mesh.panels.size(), none);
    m_positions.resize(mesh.panels.size());
    std::vector<std::array<uint32_t, 3>> faces;  // every triangle, by its particles
    for (const PanelMesh& panel : mesh.panels) {
        const double grain = panel.grain * std::numbers::pi / 180.0;
        m_stiffness.push_back({stiffnessOf((panel.stiffnessWarp + panel.stiffnessWeft) / 2.0),
                               stiffnessOf((panel.stiffnessWarp - panel.stiffnessWeft) / 2.0),
                               {-std::sin(grain), std::cos(grain)}});
        m_slowness.push_back(panel.damping / 100.0 / (2.0 * std::numbers::pi));  // a loss factor at one swing a second
    }
    // Each side of a triangle that no other shares, by its two particles: from, to and the triangle's far corner.
    std::map<std::pair<uint32_t, uint32_t>, std::array<uint32_t, 3>> outline;
    // Degrees. Beyond the crease's own triangles nothing turns the cloth: pressed further than this its two sides are so near
    // each other there that they meet. They were seen to from 172 degrees on, with particles 2 cm apart.
    constexpr double nearlyShut = 170.0;
    // A fold turns as far as it is asked, but no further than its two layers can lie on each other: shut, they
    // lie a layer apart and the fold between them, so each of its two triangles leans as far as its own far
    // corner stands from the line. A fold open wider than that leans nothing.
    const auto turnOf = [](double degrees, std::array<double, 2> stands, double gap) {
        const double leans = std::atan2(gap / 2.0, std::max(stands[0], 1e-9)) + std::atan2(gap / 2.0, std::max(stands[1], 1e-9));
        return std::copysign(std::min(std::abs(radians(degrees)), std::numbers::pi - leans), degrees);
    };
    // How many particles a strip has, about: a small part of the whole cloth, as borders cost time too, and no fewer than
    // pay for handing them to a core. Not by how many cores there are: the cloth falls the same on every computer.
    std::size_t allParticles = 0;
    for (const PanelMesh& panel : mesh.panels) {
        allParticles += panel.points.size();
    }
    const std::size_t inAStrip = std::max<std::size_t>(300, allParticles / 8);
    // The particles a stitch holds, panel by panel.
    std::vector<std::vector<char>> sewn(mesh.panels.size());
    for (const Stitch& stitch : mesh.stitches) {
        for (const auto& [panel, point] : {std::pair{stitch.panelA, stitch.pointA}, std::pair{stitch.panelB, stitch.pointB}}) {
            if (panel >= mesh.panels.size() || point >= mesh.panels[panel].points.size()) {
                continue;
            }
            if (sewn[panel].empty()) {
                sewn[panel].assign(mesh.panels[panel].points.size(), 0);
            }
            sewn[panel][point] = 1;
        }
    }
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        const PanelMesh& panel = mesh.panels[p];
        if (p >= start.size() || start[p].size() != panel.points.size() || panel.triangles.empty()) {
            continue;
        }
        const std::vector<RoundFold> roundFolds = roundFoldsOf(panel, sewn[p]);
        const auto first = static_cast<uint32_t>(m_cloth.at.size());
        m_firstOf[p] = first;
        m_cloth.at.insert(m_cloth.at.end(), start[p].begin(), start[p].end());
        m_cloth.panelOf.insert(m_cloth.panelOf.end(), panel.points.size(), static_cast<uint32_t>(p));
        m_cloth.friction.insert(m_cloth.friction.end(), panel.points.size(), panel.friction);
        m_cloth.thickness.insert(m_cloth.thickness.end(), panel.points.size(), panel.thickness);
        m_cloth.flat.insert(m_cloth.flat.end(), panel.points.begin(), panel.points.end());
        m_positions[p] = start[p];

        // A particle weighs a third of each triangle it is a corner of.
        std::vector<double> mass(panel.points.size(), 0.0);
        // Each side of a triangle keeps its flat length. A side shared by two
        // triangles also resists bending, unless it is a crease: their far
        // corners are kept apart, and they are kept in one plane.
        const auto link = [&](std::vector<Link>& links, uint32_t a, uint32_t b) {
            links.push_back({first + a, first + b, length(panel.points[b] - panel.points[a])});
        };
        const bool stretches = std::max({panel.stretchWarp, panel.stretchWeft, panel.stretchBias}) > 0.0;
        const std::array<std::size_t, 4> firsts{m_edges.size(), m_folds.size(), m_bends.size(), m_hinges.size()};
        std::vector<std::array<uint32_t, 4>> joined;  // the particles of each triangle, and of each two beside each other
        std::map<std::pair<uint32_t, uint32_t>, uint32_t> farCorner;
        // A crease's side, by its two particles: its angle and hold; and the triangle first seen along it.
        std::map<std::pair<uint32_t, uint32_t>, const twintailor::Hinge*> creased;
        for (const twintailor::Hinge& hinge : panel.hinges) {
            creased.emplace(std::minmax(hinge.a, hinge.b), &hinge);
        }
        std::map<std::pair<uint32_t, uint32_t>, std::array<uint32_t, 3>> firstAlong;
        for (const std::array<uint32_t, 3>& t : panel.triangles) {
            if (stop && *stop) {
                return;
            }
            const Vec2 a = panel.points[t[0]];
            const Vec2 b = panel.points[t[1]];
            const Vec2 c = panel.points[t[2]];
            const double area = std::abs(cross(b - a, c - a)) / 2.0;
            faces.push_back({first + t[0], first + t[1], first + t[2]});
            joined.push_back({t[0], t[1], t[2], t[2]});
            for (const uint32_t corner : t) {
                mass[corner] += area * (panel.weight / 10000.0) / 3.0;  // g/m2 to g/cm2
            }
            for (int i = 0; i < 3; ++i) {
                const uint32_t from = t[i];
                const uint32_t to = t[(i + 1) % 3];
                const uint32_t far = t[(i + 2) % 3];
                const auto side = std::minmax(from, to);
                const auto seen = farCorner.find(side);
                if (seen == farCorner.end()) {
                    farCorner.emplace(side, far);
                    outline.insert_or_assign(std::minmax(first + from, first + to),
                                             std::array<uint32_t, 3>{first + from, first + to, first + far});
                    if (creased.contains(side)) {
                        firstAlong[side] = {from, to, far};
                    }
                    link(m_edges, from, to);
                } else {
                    joined.push_back({from, to, seen->second, far});
                    // A round fold turns every side it reaches, the one nearest its line the most.
                    const std::array<uint32_t, 4> round{to, from, seen->second, far};
                    const RoundFold* nearest = nullptr;
                    RoundFold::Turned turnedBy{};
                    for (const RoundFold& fold : roundFolds) {
                        if (const auto turned = fold.turned(
                                {panel.points[round[0]], panel.points[round[1]], panel.points[round[2]], panel.points[round[3]]});
                            turned && (!nearest || turned->off < turnedBy.off)) {
                            nearest = &fold, turnedBy = *turned;
                        }
                    }
                    const auto crease = creased.find(side);
                    if (nearest && nearest->line->holdAt((panel.points[from] + panel.points[to]) * 0.5) > 0.0) {
                        m_hinges.push_back({first + round[0], first + round[1], first + round[2], first + round[3], turnedBy.turn,
                                            nearest->line->holdAt((panel.points[from] + panel.points[to]) * 0.5), 0.0, none, none,
                                            crease == creased.end()});
                    } else if (crease != creased.end() &&
                               panel.creases[crease->second->crease].holdAt((panel.points[from] + panel.points[to]) * 0.5) > 0.0) {
                        const std::array<uint32_t, 3>& along = firstAlong[side];  // the first triangle's side, its far corner on the left
                        const CreaseLine& line = panel.creases[crease->second->crease];
                        // Folded, the two layers lie a layer apart and the crease between them: its two triangles lean
                        // a little short of the full turn, as far as the far corners stand from the line.
                        const Vec2 sideFrom = panel.points[along[0]];
                        const Vec2 sideTo = panel.points[along[1]];
                        const double sideLength = std::max(length(sideTo - sideFrom), 1e-9);
                        const std::array<double, 2> stands{std::abs(cross(sideTo - sideFrom, panel.points[along[2]] - sideFrom)) /
                                                               sideLength,
                                                           std::abs(cross(sideTo - sideFrom, panel.points[far] - sideFrom)) / sideLength};
                        const double turned = line.angleAt((sideFrom + sideTo) * 0.5);  // as far as the crease is open there
                        const double turn = turnOf(turned, stands, panel.layerGap);
                        m_hinges.push_back({.a = first + along[0],
                                            .b = first + along[1],
                                            .left = first + along[2],
                                            .right = first + far,
                                            .turn = turn,
                                            .hold = line.holdAt((sideFrom + sideTo) * 0.5),
                                            .shut = std::abs(turned) >= nearlyShut || std::abs(turn) < std::abs(radians(turned))});
                    } else {
                        link(m_folds, seen->second, far);
                        const Vec2 atFrom = panel.points[from];
                        const Vec2 atTo = panel.points[to];
                        m_bends.push_back(bendOf({first + from, first + to, first + seen->second, first + far},
                                                 {atFrom, atTo, panel.points[seen->second]}, {atFrom, atTo, panel.points[far]}));
                    }
                    seen->second = none;  // a side of two triangles is not on the outline
                    outline.erase(std::minmax(first + from, first + to));
                }
            }
        }
        // Its pieces: the strips, then the borders between them. Each thing that holds the cloth goes to the one it is in.
        const std::vector<uint32_t> strip = stripsOf(panel.points, joined, inAStrip);
        const uint32_t strips = std::ranges::max(strip) + 1;
        const auto pieceOf = [&](const auto& particles) {
            const auto [lowest, highest] =
                std::ranges::minmax(particles | std::views::transform([&](uint32_t i) { return strip[i - first]; }));
            return lowest == highest ? lowest : strips + lowest;
        };
        std::vector<std::vector<Weave>> ofPiece(2 * std::size_t{strips} - 1);
        if (stretches) {
            const double grain = panel.grain * std::numbers::pi / 180.0;
            const Vec2 warp{-std::sin(grain), std::cos(grain)};
            const Vec2 weft{std::cos(grain), std::sin(grain)};
            for (const std::array<uint32_t, 3>& t : panel.triangles) {
                const Vec2 a = panel.points[t[0]];
                const Vec2 b = panel.points[t[1]];
                const Vec2 c = panel.points[t[2]];
                const double twice = cross(b - a, c - a);
                const double area = std::abs(twice) / 2.0;
                if (std::abs(twice) <= 1e-9) {
                    continue;
                }
                // With the four begun last that has room and none of its particles.
                const std::array<uint32_t, 3> who{first + t[0], first + t[1], first + t[2]};
                std::vector<Weave>& weaves = ofPiece[pieceOf(who)];
                const auto takes = [&](const Weave& weave) {
                    return weave.used < Weave::lanes &&
                           std::ranges::none_of(
                               weave.particles,
                               [&](const auto& corner) {
                                   return std::ranges::any_of(corner.begin(), corner.begin() + static_cast<std::ptrdiff_t>(weave.used),
                                                              [&](uint32_t particle) { return std::ranges::contains(who, particle); });
                               });
                };
                const auto recent = weaves.end() - std::min<std::ptrdiff_t>(std::ssize(weaves), 32);
                auto weave = std::find_if(recent, weaves.end(), takes);
                if (weave == weaves.end()) {
                    weave = weaves.emplace(weaves.end());
                }
                for (std::size_t lane = weave->used++; lane < Weave::lanes; ++lane) {
                    for (std::size_t k = 0; k < 3; ++k) {
                        weave->particles[k][lane] = who[k];
                    }
                    weave->warp[0][lane] = static_cast<float>(cross(a - c, warp) / twice),
                    weave->warp[1][lane] = static_cast<float>(cross(b - a, warp) / twice);
                    weave->weft[0][lane] = static_cast<float>(cross(a - c, weft) / twice),
                    weave->weft[1][lane] = static_cast<float>(cross(b - a, weft) / twice);
                    weave->warpGives[lane] = static_cast<float>(panel.stretchWarp / (stretchPull * area));
                    weave->weftGives[lane] = static_cast<float>(panel.stretchWeft / (stretchPull * area));
                    weave->biasGives[lane] = static_cast<float>(panel.stretchBias / (biasPull * area));
                }
            }
        }
        if (stop && *stop) {
            return;
        }
        const auto inPieces = [&](auto& things, std::size_t from, const auto& piece) {
            std::ranges::stable_sort(things.begin() + static_cast<std::ptrdiff_t>(from), things.end(), {}, piece);
        };
        const auto ofLink = [&](const Link& one) { return pieceOf(std::array{one.a, one.b}); };
        const auto ofBend = [&](const Bend& one) { return pieceOf(one.particles); };
        const auto ofHinge = [&](const Hinge& one) { return pieceOf(std::array{one.a, one.b, one.left, one.right}); };
        inPieces(m_edges, firsts[0], ofLink), inPieces(m_folds, firsts[1], ofLink), inPieces(m_bends, firsts[2], ofBend),
            inPieces(m_hinges, firsts[3], ofHinge);
        if (stop && *stop) {
            return;
        }
        std::vector<std::vector<uint32_t>> particles(ofPiece.size());
        for (uint32_t i = 0; i < strip.size(); ++i) {
            particles[strip[i]].push_back(first + i);
        }
        for (const std::array<uint32_t, 4>& who : joined) {
            if (const uint32_t piece = pieceOf(who | std::views::transform([&](uint32_t i) { return first + i; })); piece >= strips) {
                for (const uint32_t i : who) {
                    particles[piece].push_back(first + i);
                }
            }
        }
        std::array<std::size_t, 4> ends = firsts;
        const auto end = [&](const auto& things, std::size_t& at, uint32_t piece, const auto& of) {
            while (at < things.size() && of(things[at]) == piece) {
                ++at;
            }
            return at;
        };
        for (uint32_t n = 0; n < ofPiece.size(); ++n) {
            std::ranges::sort(particles[n]);
            particles[n].erase(std::ranges::unique(particles[n]).begin(), particles[n].end());
            m_weaves.insert(m_weaves.end(), ofPiece[n].begin(), ofPiece[n].end());
            (n < strips ? m_strips : m_borders).push_back(static_cast<uint32_t>(m_pieces.size()));
            m_pieces.push_back({.panel = static_cast<uint32_t>(p),
                                .particles = std::move(particles[n]),
                                .stretches = stretches,
                                .ends = {end(m_edges, ends[0], n, ofLink), m_weaves.size(), end(m_folds, ends[1], n, ofLink),
                                         end(m_bends, ends[2], n, ofBend), end(m_hinges, ends[3], n, ofHinge)}});
        }
        m_overSkin.resize(m_pieces.size());
        if (stop && *stop) {
            return;
        }
        for (const std::array<uint32_t, 3>& t : panel.triangles) {
            const std::array<uint32_t, 3> who{first + t[0], first + t[1], first + t[2]};
            const double longest =
                std::max({length(panel.points[t[1]] - panel.points[t[0]]), length(panel.points[t[2]] - panel.points[t[1]]),
                          length(panel.points[t[0]] - panel.points[t[2]])});
            m_overSkin[m_pieces.size() - ofPiece.size() + pieceOf(who)].push_back(
                {.who = who,
                 .places = std::clamp(static_cast<uint32_t>(std::ceil(longest / skinPlaces)), 1U, mostSkinPlaces),
                 .longest = longest});
        }
        for (const double m : mass) {
            m_cloth.lightness.push_back(m > 0.0 ? 1.0 / m : 0.0);
        }
    }
    if (stop && *stop) {
        return;
    }
    show();
    m_cloth.before = m_cloth.at;
    m_cloth.speed.assign(m_cloth.at.size(), Vec3{});
    for (std::size_t p = 0; p < mesh.panels.size() && p < given.speed.size(); ++p) {
        if (m_firstOf[p] != none && given.speed[p].size() == m_positions[p].size()) {
            std::ranges::copy(given.speed[p], m_cloth.speed.begin() + m_firstOf[p]);
        }
    }
    m_cloth.own = m_cloth.lightness;
    m_out.assign(mesh.panels.size(), 0);
    m_skinFoundAt.assign(m_cloth.at.size(), Vec3{}), m_skinIsFound.assign(mesh.panels.size(), 0), m_movedOn.assign(m_cloth.at.size(), 0),
        m_skinAt.assign(m_cloth.at.size(), {});
    m_frozen.assign(mesh.panels.size(), 0);
    sewAgain();
    m_cloth.draped.assign(m_cloth.at.size(), 0);
    m_cloth.heldUp.assign(mesh.panels.size(), 0);
    m_put = given.put;
    m_put.resize(mesh.panels.size(), Put::Arranged);
    for (const uint32_t panel : given.draped) {
        drape(panel);
    }
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        if (m_firstOf[p] != none) {
            m_thickness = std::max(m_thickness, mesh.panels[p].thickness);
        }
    }
    for (const Stitch& stitch : mesh.stitches) {
        if (stitch.panelA >= m_firstOf.size() || stitch.panelB >= m_firstOf.size()) {
            continue;
        }
        if (m_firstOf[stitch.panelA] == none || m_firstOf[stitch.panelB] == none) {
            continue;
        }
        const uint32_t a = m_firstOf[stitch.panelA] + stitch.pointA;
        const uint32_t b = m_firstOf[stitch.panelB] + stitch.pointB;
        Thread thread{a, b, 0.0, stitch.seam};
        thread.on = {a, a, a};
        if (stitch.under != 0.0) {
            thread.under = stitch.under;
            thread.apart = std::abs(stitch.under);
            const PanelMesh& flat = mesh.panels[stitch.panelA];
            thread.firstFace = static_cast<uint32_t>(m_throughFaces.size());
            Vec2 in{};
            for (const std::array<uint32_t, 3>& t : flat.triangles) {
                if (std::ranges::contains(t, stitch.pointA)) {
                    m_throughFaces.push_back(
                        {m_firstOf[stitch.panelA] + t[0], m_firstOf[stitch.panelA] + t[1], m_firstOf[stitch.panelA] + t[2]});
                    in = in + (flat.points[t[0]] + flat.points[t[1]] + flat.points[t[2]]) * (1.0 / 3.0) - flat.points[stitch.pointA];
                }
            }
            thread.faces = static_cast<uint32_t>(m_throughFaces.size()) - thread.firstFace;
            // Sewn in from the edge: to the place `lap` in from a, in the triangle that holds it. Straight in from the
            // seam: at its end, where another seam begins, a place slanting in would pull that seam open.
            if (const std::optional<Vec2> along = alongTheSeam(mesh, stitch); stitch.lap > 0.0 && along) {
                in = in - *along * dot(in, *along);
            }
            if (stitch.lap > 0.0 && length(in) > 1e-9) {
                if (const Locator::Found place = Locator(flat).find(flat.points[stitch.pointA] + in * (stitch.lap / length(in)));
                    place.inside) {
                    for (std::size_t k = 0; k < 3; ++k) {
                        thread.on[k] = m_firstOf[stitch.panelA] + place.corners[k];
                    }
                    thread.share = place.weight;
                }
            }
        }
        m_threads.push_back(thread);
    }
    findFront();
    for (Thread& thread : m_threads) {
        thread.left = gapOf(thread);
    }
    measureFromEdge();
    m_joinedWith.reserve(m_cloth.at.size());
    m_joinedPairs.reserve(2 * m_threads.size()), m_joined.reserve(2 * m_threads.size()), m_joinedEnds.reserve(m_threads.size()),
        m_joinedAt.reserve(m_threads.size());
    m_led.assign(m_cloth.at.size(), {});
    m_ledNow.reserve(m_cloth.at.size());
    m_comesOut.assign(m_cloth.at.size(), 0);
    // What keepLayersInOrder looks at: the particles beside the second particle of each stitch through
    // layers with the triangles round its first, two triangles from it, and the sides at the one with the
    // sides at the other.
    {
        std::vector<std::array<uint32_t, 3>> triangles;
        for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
            if (m_firstOf[p] != none) {
                for (const std::array<uint32_t, 3>& t : mesh.panels[p].triangles) {
                    triangles.push_back({m_firstOf[p] + t[0], m_firstOf[p] + t[1], m_firstOf[p] + t[2]});
                }
            }
        }
        std::vector<std::vector<uint32_t>> facesAt(m_cloth.at.size());
        for (uint32_t f = 0; f < triangles.size(); ++f) {
            for (const uint32_t corner : triangles[f]) {
                facesAt[corner].push_back(f);
            }
        }
        // Not past a crease: the cloth beyond it is turned, and is another layer.
        std::vector<char> creased(m_cloth.at.size(), 0);
        for (const Hinge& hinge : m_hinges) {
            if (!hinge.beside) {
                creased[hinge.a] = creased[hinge.b] = 1;
            }
        }
        const auto round = [&](uint32_t particle) {
            std::vector<uint32_t> found = facesAt[particle];
            for (std::size_t n = 0, first = found.size(); n < first; ++n) {
                for (const uint32_t corner : triangles[found[n]]) {
                    for (const uint32_t f : facesAt[corner]) {
                        if (!creased[corner] && !std::ranges::contains(found, f)) {
                            found.push_back(f);
                        }
                    }
                }
            }
            return found;
        };
        for (uint32_t n = 0; n < m_threads.size(); ++n) {
            const Thread& thread = m_threads[n];
            if (thread.under == 0.0) {
                continue;
            }
            std::vector<uint32_t> beside;
            for (const uint32_t f : facesAt[thread.b]) {
                for (const uint32_t corner : triangles[f]) {
                    if (corner != thread.b && !std::ranges::contains(beside, corner)) {
                        beside.push_back(corner);
                    }
                }
            }
            const std::vector<uint32_t> over = round(thread.a);
            for (const uint32_t f : over) {
                for (const uint32_t particle : beside) {
                    if (!std::ranges::contains(triangles[f], particle)) {
                        m_layered.push_back({particle, triangles[f], n});
                    }
                }
            }
            // The sides at the second particle, with the sides round the first.
            for (const uint32_t under : facesAt[thread.b]) {
                for (std::size_t i = 0; i < 3; ++i) {
                    const std::array<uint32_t, 2> low{std::min(triangles[under][i], triangles[under][(i + 1) % 3]),
                                                      std::max(triangles[under][i], triangles[under][(i + 1) % 3])};
                    for (const uint32_t f : facesAt[thread.a]) {
                        for (std::size_t k = 0; k < 3; ++k) {
                            const std::array<uint32_t, 2> high{std::min(triangles[f][k], triangles[f][(k + 1) % 3]),
                                                               std::max(triangles[f][k], triangles[f][(k + 1) % 3])};
                            if (low[0] != high[0] && low[0] != high[1] && low[1] != high[0] && low[1] != high[1]) {
                                m_layeredSides.push_back({low, high, n});
                            }
                        }
                    }
                }
            }
        }
        const auto sameSides = [](const LayeredSides& one) { return std::pair{one.under, one.over}; };
        std::ranges::stable_sort(m_layeredSides, {}, sameSides);
        m_layeredSides.erase(std::ranges::unique(m_layeredSides, {}, sameSides).begin(), m_layeredSides.end());
        // One stitch says it for a particle and a triangle: the stitches beside it say the same.
        const auto same = [](const Layered& one) { return std::pair{one.particle, one.face}; };
        std::ranges::stable_sort(m_layered, {}, same);
        m_layered.erase(std::ranges::unique(m_layered, {}, same).begin(), m_layered.end());
        m_putInOrder.reserve(m_layered.size() + m_layeredSides.size());
    }
    if (stop && *stop) {
        return;
    }
    // A seam that folds the cloth: where two neighbours on one side's outline are sewn to two neighbours on
    // the other's, the triangle on each side of the seam is turned as a crease's two are. Where its fold fades
    // out (CreaseLine::fadesBelow) the two triangles' far corners are kept apart instead, as much as it has
    // faded: opened to nothing, the cloth resists folding across the seam as it does inside a panel.
    struct Folded {
        uint32_t to;  // the particle sewn to
        double fold, hold;
    };
    std::map<uint32_t, std::vector<Folded>> sewnTo;
    std::vector<std::pair<uint32_t, uint32_t>> lieOnEachOther;  // the particles a stitch lays one on the other, the lower first
    for (const Stitch& stitch : mesh.stitches) {
        if (stitch.panelA >= m_firstOf.size() || stitch.panelB >= m_firstOf.size() || m_firstOf[stitch.panelA] == none ||
            m_firstOf[stitch.panelB] == none) {
            continue;
        }
        const uint32_t one = m_firstOf[stitch.panelA] + stitch.pointA;
        const uint32_t other = m_firstOf[stitch.panelB] + stitch.pointB;
        if (stitch.under == 0.0) {
            lieOnEachOther.emplace_back(std::min(one, other), std::max(one, other));
        }
        // Start to start the two fronts face opposite ways: the seam folds towards the front of its first side,
        // whose triangle the hinge is read from.
        if (stitch.under != 0.0) {
            continue;
        }
        sewnTo[one].push_back({other, stitch.fold, stitch.hold});
    }
    std::ranges::sort(lieOnEachOther);
    const auto standsFrom = [&](const std::array<uint32_t, 3>& side) {
        const Vec2 from = m_cloth.flat[side[0]];
        const Vec2 to = m_cloth.flat[side[1]];
        return std::abs(cross(to - from, m_cloth.flat[side[2]] - from)) / std::max(length(to - from), 1e-9);
    };
    // Where no fold is asked, the cloth bends across the seam as it does beside it. These come after those of the folds
    // that fade out, which m_seamFolds has a link for.
    std::vector<Bend> plain;
    std::vector<SeamFoldEnds> plainEnds;
    m_hasToTurn.assign(mesh.panels.size(), 0);
    m_narrow.assign(mesh.panels.size(), 0);
    std::vector<double> around(mesh.panels.size(), 0.0);
    for (const auto& [ends, side] : outline) {
        around[m_cloth.panelOf[side[0]]] += length(m_cloth.flat[side[1]] - m_cloth.flat[side[0]]);
    }
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        constexpr double isNarrow = 8.0_cm;  // the width of a long strip with as much cloth for the length of its outline
        const std::vector<Vec2>& flat = mesh.panels[p].points;
        double twice = 0.0;
        for (const std::array<uint32_t, 3>& t : mesh.panels[p].triangles) {
            twice += std::abs(cross(flat[t[1]] - flat[t[0]], flat[t[2]] - flat[t[0]]));
        }
        m_narrow[p] = twice < isNarrow * around[p] ? 1 : 0;
    }
    m_sewnToNarrow.assign(mesh.panels.size(), 0);
    for (const Stitch& stitch : mesh.stitches) {
        if (stitch.panelA >= m_narrow.size() || stitch.panelB >= m_narrow.size() || stitch.panelA == stitch.panelB) {
            continue;
        }
        if (m_narrow[stitch.panelB] != 0) {
            m_sewnToNarrow[stitch.panelA] = 1;
        }
        if (m_narrow[stitch.panelA] != 0) {
            m_sewnToNarrow[stitch.panelB] = 1;
        }
    }
    for (const auto& [ends, side] : outline) {
        const auto from = sewnTo.find(side[0]);
        const auto to = sewnTo.find(side[1]);
        if (from == sewnTo.end() || to == sewnTo.end()) {
            continue;
        }
        for (const auto& [sewnFrom, fold, hold] : from->second) {
            for (const Folded& sewnEnd : to->second) {
                const auto other = outline.find(std::minmax(sewnFrom, sewnEnd.to));
                if (other == outline.end()) {
                    continue;
                }
                // A little longer is eased in, and lies in no folds.
                constexpr double gathers = 1.25;  // times as long as what it is sewn to
                const double here = length(m_cloth.flat[side[1]] - m_cloth.flat[side[0]]);
                const double there = length(m_cloth.flat[sewnEnd.to] - m_cloth.flat[sewnFrom]);
                if (here > gathers * there || fold != 0.0) {
                    m_hasToTurn[m_cloth.panelOf[side[0]]] = 1;
                }
                if (there > gathers * here || fold != 0.0) {
                    m_hasToTurn[m_cloth.panelOf[sewnFrom]] = 1;
                }
                const auto bend = [&] {
                    return bendOf({side[0], side[1], side[2], other->second[2]},
                                  {m_cloth.flat[side[0]], m_cloth.flat[side[1]], m_cloth.flat[side[2]]},
                                  {m_cloth.flat[sewnFrom], m_cloth.flat[sewnEnd.to], m_cloth.flat[other->second[2]]});
                };
                if (fold == 0.0 && hold > 0.0) {
                    plain.push_back(bend());
                    plainEnds.push_back({{side[0], sewnFrom, side[1], sewnEnd.to}, 1.0});
                    continue;
                }
                if (const double faded = 1.0 - std::min(std::abs(fold) / CreaseLine::fadesBelow, 1.0); faded > 0.0) {
                    // As far apart as the two far corners are with both triangles flat, the seam's side between them.
                    const auto alongOf = [&](const std::array<uint32_t, 3>& of, uint32_t joint) {
                        const uint32_t tip = of[0] == joint ? of[1] : of[0];
                        return dot(m_cloth.flat[of[2]] - m_cloth.flat[joint], m_cloth.flat[tip] - m_cloth.flat[joint]) /
                               std::max(length(m_cloth.flat[tip] - m_cloth.flat[joint]), 1e-9);
                    };
                    const double along = alongOf(side, side[0]) - alongOf(other->second, sewnFrom);
                    const double across = standsFrom(side) + standsFrom(other->second);
                    m_seamFolds.push_back({side[2], other->second[2], std::sqrt(along * along + across * across)});
                    m_seamBends.push_back(bend());
                    m_seamFoldEnds.push_back({{side[0], sewnFrom, side[1], sewnEnd.to}, faded});
                }
                if (fold == 0.0 || hold <= 0.0) {
                    continue;
                }
                const std::array<double, 2> stands{standsFrom(side), standsFrom(other->second)};
                // Its two far corners stitched to each other lie on each other: there the fold leans nothing.
                const bool stitchedShut = std::ranges::binary_search(
                    lieOnEachOther, std::pair{std::min(side[2], other->second[2]), std::max(side[2], other->second[2])});
                m_hinges.push_back({side[0], side[1], side[2], other->second[2],
                                    turnOf(fold, stands, stitchedShut ? 0.0 : mesh.panels[m_cloth.panelOf[side[0]]].layerGap), hold, 0.0,
                                    sewnFrom, sewnEnd.to});
            }
        }
    }
    m_seamBends.insert(m_seamBends.end(), plain.begin(), plain.end());
    m_seamFoldEnds.insert(m_seamFoldEnds.end(), plainEnds.begin(), plainEnds.end());

    if (stop && *stop) {
        return;
    }
    std::vector<std::array<uint32_t, 2>> creased;
    std::vector<std::array<uint32_t, 2>> shortOfShut;
    for (const Hinge& hinge : m_hinges) {
        if (hinge.sewnA != none || hinge.beside) {
            continue;
        }
        creased.push_back({std::min(hinge.a, hinge.b), std::max(hinge.a, hinge.b)});
        if (!hinge.shut) {
            shortOfShut.push_back(creased.back());
        }
    }
    m_contact.know(m_cloth, std::move(faces), std::move(creased), std::move(shortOfShut));
    if (stop && *stop) {
        return;
    }
    readyContact(stop);
    if (stop && *stop) {
        return;
    }
    layClear(given.goesOnFrom);
    std::vector<char> atEdge(m_cloth.at.size(), 0);
    for (const auto& [side, triangle] : outline) {
        atEdge[triangle[0]] = atEdge[triangle[1]] = 1;
    }
    layApart(atEdge);
    findGarments();
    checkTheSeams(closedWithin);
    // Finer cloth takes more sub-steps, so that it holds its lengths as well as cloth at the default distance: as many
    // as the finest panel needs, from the first step to the last. With fewer once worn, cloth gives more all at once.
    double finest = defaultParticleDistance;
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        if (m_firstOf[p] != none) {
            finest = std::min(finest, mesh.panels[p].particleDistance);
        }
    }
    m_substeps = std::clamp(static_cast<int>(std::ceil(subSteps * defaultParticleDistance / finest - 1e-9)), subSteps, mostSubSteps);
}

void Solver::readyContact(const std::atomic<bool>* stop) {
    std::vector<char> passedBy(m_cloth.at.size(), 0);
    std::vector<char> frozen(m_cloth.at.size(), 0);
    for (std::size_t i = 0; i < passedBy.size(); ++i) {
        passedBy[i] = m_out[m_cloth.panelOf[i]], frozen[i] = m_frozen[m_cloth.panelOf[i]];
    }
    std::vector<std::array<uint32_t, 2>> sewn;
    for (const Thread& thread : m_threads) {
        if (!m_out[m_cloth.panelOf[thread.a]] && !m_out[m_cloth.panelOf[thread.b]]) {
            sewn.push_back({thread.a, thread.b});
        }
    }
    m_contact.lookAmong(m_cloth, sewn, passedBy, frozen, stop);
}

// New cloth past a hem goes on as the drape does there. Of two layers that hang against each other, as beside a seam, one can so
// start through the other, where they lie closer at the hem than above it. There both go on the same way: as far apart as at the hem.
void Solver::layClear(const std::vector<std::vector<std::optional<Vec3>>>& goesOnFrom) {
    struct New {
        Vec3 from, way;  // where the drape ends, and which way it goes on from there
        double far = 0.0;
        Vec3 all{};  // the ways of those it goes through, added up
    };
    std::vector<New> grown(m_cloth.at.size());
    bool any = false;
    for (std::size_t p = 0; p < goesOnFrom.size(); ++p) {
        for (uint32_t i = 0; m_firstOf[p] != none && i < goesOnFrom[p].size(); ++i) {
            if (const std::optional<Vec3>& from = goesOnFrom[p][i]) {
                const Vec3 by = m_cloth.at[m_firstOf[p] + i] - *from;
                if (length(by) < 1e-6) {
                    continue;
                }
                grown[m_firstOf[p] + i] = {.from = *from, .way = normalized(by), .far = length(by)};
                any = true;
            }
        }
    }
    if (!any) {
        return;
    }
    constexpr double sideAcross = 2.0_cm;  // a side that goes through the middle of a triangle is that near its sides
    constexpr int rounds = 8;
    constexpr int sharedFor = 16;  // times that each takes the mean of the ways round it: so many triangles further it is still felt
    const auto takeWays = [&] {
        for (const Thread& thread : m_threads) {
            grown[thread.a].all = grown[thread.b].all = grown[thread.a].all + grown[thread.b].all;
        }
        for (New& one : grown) {
            if (one.far > 0.0 && length(one.all) > 1e-9) {
                one.way = normalized(one.all);
            }
            one.all = {};
        }
    };
    for (int round = 0; round < rounds; ++round) {
        m_contact.enclose(m_cloth);
        m_contact.find(m_cloth, sideAcross, sideAcross);  // all of them
        m_contact.list(m_cloth, sideAcross);
        m_contact.findCrossings(m_cloth);
        if (m_contact.goThrough().empty()) {
            break;
        }
        for (const auto& one : m_contact.goThrough()) {
            const std::array<uint32_t, 3>& t = m_contact.faces()[one.face];
            Vec3 all{};
            for (const uint32_t i : {one.a, one.b, t[0], t[1], t[2]}) {
                all = all + grown[i].way;
            }
            for (const uint32_t i : {one.a, one.b, t[0], t[1], t[2]}) {
                grown[i].all = grown[i].all + all;
            }
        }
        takeWays();
        // The cloth beside them goes nearly the same way: left where it was, what lies between was stretched to nine times its length.
        for (int time = 0; time < sharedFor; ++time) {
            for (const std::array<uint32_t, 3>& t : m_contact.faces()) {
                const Vec3 all = grown[t[0]].way + grown[t[1]].way + grown[t[2]].way;
                for (const uint32_t i : t) {
                    grown[i].all = grown[i].all + all;
                }
            }
            takeWays();
        }
        for (std::size_t i = 0; i < grown.size(); ++i) {
            if (grown[i].far > 0.0) {
                m_cloth.at[i] = grown[i].from + grown[i].way * grown[i].far;
            }
        }
    }
    readyContact();
    show();
}

// Two panels arranged in one place, as a sleeve and its mirror image may be, lie in each other, and no crossing shows it: whichever
// way they bend then, they go through each other. The later of the two starts a layer further out from the body.
void Solver::layApart(std::span<const char> atEdge) {
    if (std::ranges::count(m_put, Put::Arranged) == 0) {
        return;
    }
    constexpr double inOnePlace = 0.25;  // of how far apart two layers rest
    constexpr double alongEachOther = 0.999;
    const auto mayMove = [&](uint32_t panel) { return m_put[panel] == Put::Arranged; };
    double furthest = 0.0;
    for (const double thickness : m_cloth.thickness) {
        furthest = std::max(furthest, apartWhenTouching(thickness, thickness));
    }
    // Most cloth has no two panels that could be in one place: it is not searched, which takes as long as a step in fine cloth.
    std::vector<Bounds3> around;
    bool mayBe = false;
    for (std::size_t p = 0; p < m_firstOf.size(); ++p) {
        const std::optional<Bounds3> its =
            m_firstOf[p] == none ? std::nullopt : bounds(std::span<const Vec3>(m_cloth.at).subspan(m_firstOf[p], m_positions[p].size()));
        if (!its) {
            continue;
        }
        mayBe = mayBe || std::ranges::any_of(around, [&](const Bounds3& other) {
                    const auto meet = [&](double Vec3::* way) {
                        return its->min.*way <= other.max.*way + furthest && other.min.*way <= its->max.*way + furthest;
                    };
                    return meet(&Vec3::x) && meet(&Vec3::y) && meet(&Vec3::z);
                });
        around.push_back(*its);
    }
    if (!mayBe) {
        return;
    }
    std::vector<Vec3> facing(m_cloth.at.size());
    for (std::size_t round = 1; round < m_firstOf.size(); ++round) {
        std::ranges::fill(facing, Vec3{});
        for (const std::array<uint32_t, 3>& t : m_contact.faces()) {
            const Vec3 across = cross(m_cloth.at[t[1]] - m_cloth.at[t[0]], m_cloth.at[t[2]] - m_cloth.at[t[0]]);
            for (const uint32_t i : t) {
                facing[i] = facing[i] + across;
            }
        }
        for (Vec3& way : facing) {
            way = normalized(way);
        }
        m_contact.enclose(m_cloth);
        m_contact.find(m_cloth, furthest, furthest);
        m_contact.list(m_cloth, furthest);
        std::vector<double> further(m_firstOf.size(), 0.0);  // of each panel, in cm
        for (const Touch& touch : m_contact.pairs()) {
            const uint32_t one = touch.who[0];
            const uint32_t other = touch.who[1];
            const uint32_t panel = m_cloth.panelOf[one];
            const uint32_t under = m_cloth.panelOf[other];
            // Cloth that only meets at an edge, as two halves laid side by side, is not in one place.
            if (touch.sides || panel == under || atEdge[one] != 0) {
                continue;
            }
            const double apart = apartWhenTouching(m_cloth.thickness[one], m_cloth.thickness[other]);
            if (nearestOf(touch, m_cloth.at).apart > inOnePlace * apart || std::abs(dot(facing[one], facing[other])) < alongEachOther) {
                continue;
            }
            const uint32_t later = std::max(panel, under);
            const uint32_t moves = mayMove(later) ? later : std::min(panel, under);
            if (mayMove(moves)) {
                further[moves] = std::max(further[moves], apart);
            }
        }
        if (std::ranges::none_of(further, [](double by) { return by > 0.0; })) {
            break;
        }
        for (std::size_t p = 0; p < further.size(); ++p) {
            if (further[p] <= 0.0) {
                continue;
            }
            const std::span<Vec3> at = std::span(m_cloth.at).subspan(m_firstOf[p], m_positions[p].size());
            const Vec3* const way = facing.data() + m_firstOf[p];
            double outward = 0.0;
            for (std::size_t i = 0; i < at.size(); ++i) {
                outward += way[i].x * at[i].x + way[i].z * at[i].z;
            }
            for (std::size_t i = 0; i < at.size(); ++i) {
                at[i] = at[i] + way[i] * std::copysign(further[p], outward);
            }
        }
    }
    readyContact();
    show();
}

void Solver::show() {
    for (std::size_t p = 0; p < m_firstOf.size(); ++p) {
        if (m_firstOf[p] != none) {
            std::copy_n(m_cloth.at.begin() + m_firstOf[p], m_positions[p].size(), m_positions[p].begin());
        }
    }
}

void Solver::leaveOut(const std::vector<uint32_t>& panels,
                      const std::vector<uint32_t>& frozenPanels,
                      const std::atomic<bool>* stop) {
    std::vector<char> out(m_out.size(), 0);
    std::vector<char> frozen(m_out.size(), 0);
    for (const uint32_t panel : panels) {
        if (panel < out.size()) {
            out[panel] = 1;
        }
    }
    for (const uint32_t panel : frozenPanels) {
        if (panel < out.size() && !out[panel]) {
            frozen[panel] = 1;
        }
    }
    if (out == m_out && frozen == m_frozen) {
        return;
    }
    const double closed = closedAfterAChange();
    std::vector<char> stood(m_out.size(), 0);
    for (uint32_t panel = 0; panel < stood.size(); ++panel) {
        stood[panel] = standsStill(panel) ? 1 : 0;
    }
    m_out = std::move(out);
    m_frozen = std::move(frozen);
    if (m_cloth.held && standsStill(m_cloth.panelOf[m_cloth.held->particle])) {
        letGo();
    }
    m_cloth.still.resize(m_out.size());
    for (uint32_t panel = 0; panel < m_cloth.still.size(); ++panel) {
        m_cloth.still[panel] = standsStill(panel) ? 1 : 0;
    }
    for (std::size_t i = 0; i < m_cloth.at.size(); ++i) {
        const uint32_t panel = m_cloth.panelOf[i];
        if (standsStill(panel) == (stood[panel] != 0)) {
            continue;
        }
        m_cloth.lightness[i] = standsStill(panel) ? 0.0 : m_cloth.own[i];
        m_cloth.speed[i] = {};
        m_cloth.before[i] = m_cloth.at[i];
    }
    // What never hung is put on now, and is sewn however near its edges are laid: it may lie through what hangs already.
    const auto isPutOn = [&](uint32_t panel) {
        return stood[panel] != 0 && !standsStill(panel) && m_firstOf[panel] != none && !isDraped(panel);
    };
    bool joined = false;
    for (Thread& thread : m_threads) {
        const uint32_t a = m_cloth.panelOf[thread.a];
        const uint32_t b = m_cloth.panelOf[thread.b];
        const bool holds = m_out[a] == 0 && m_out[b] == 0 && (m_frozen[a] == 0 || m_frozen[b] == 0);
        if (holds && !thread.holds) {  // it holds again: drawn closed from where its two sides are, if they are apart
            thread.left = gapOf(thread) > closed || isPutOn(a) || isPutOn(b) ? gapOf(thread) : 0.0;
            joined = joined || thread.left > 0.0;
        }
        thread.holds = holds;
    }
    readyContact(stop);
    if (stop && *stop) {
        return;
    }
    findGarments();
    if (std::ranges::any_of(std::views::iota(uint32_t{0}, static_cast<uint32_t>(m_out.size())), isPutOn)) {
        sewAgain();  // at least for a step, which finds what it is worn over
    } else if (joined) {
        sewAgain(), checkTheSeams(closedWithin);
    }
    if (!sewing()) {
        markDraped();
    }
    measureOpenSeams();  // a seam that holds nothing is not open any more
}

namespace {

constexpr double underTheHand = 4.0_cm;  // along the cloth: this much round the held particle is led through other cloth

}  // namespace

std::optional<uint32_t> Solver::particleAt(uint32_t panel,
                                           uint32_t point) const {
    if (panel >= m_firstOf.size() || m_firstOf[panel] == none || point >= m_positions[panel].size()) {
        return std::nullopt;
    }
    return m_firstOf[panel] + point;
}

void Solver::hold(uint32_t panel,
                  uint32_t point,
                  Vec3 to) {
    const std::optional<uint32_t> particle = particleAt(panel, point);
    if (!particle || standsStill(panel) || !somewhere(to)) {
        return;
    }
    if (m_cloth.held && m_cloth.held->particle == *particle) {
        m_cloth.held->to = to;
        return;
    }
    letGo();
    m_cloth.held = Particles::Held{*particle, m_cloth.lightness[*particle], to};
    m_cloth.worn.clear();  // a hand may lead cloth to either side of other cloth
    m_orderKnown = true;
    m_cloth.lightness[*particle] = 0.0;  // the hand moves it; the cloth does not
    // The cloth under the hand: what is within the hand's reach of the particle along the cloth, and
    // across its seams.
    std::vector<double> along(m_cloth.at.size(), std::numeric_limits<double>::infinity());
    along[*particle] = 0.0;
    for (bool nearer = true; nearer;) {
        nearer = false;
        const auto reach = [&](uint32_t a, uint32_t b, double far) {
            if (along[a] + far < along[b] && along[a] + far <= underTheHand) {
                along[b] = along[a] + far, nearer = true;
            }
            if (along[b] + far < along[a] && along[b] + far <= underTheHand) {
                along[a] = along[b] + far, nearer = true;
            }
        };
        for (const Link& edge : m_edges) {
            reach(edge.a, edge.b, edge.rest);
        }
        for (const Thread& thread : m_threads) {
            if (thread.holds) {
                reach(thread.a, thread.b, 0.0);
            }
        }
    }
    m_cloth.led.assign(m_cloth.at.size(), 0);
    for (std::size_t i = 0; i < m_cloth.at.size(); ++i) {
        if (along[i] <= underTheHand) {
            m_cloth.led[i] = 1;
        }
    }
}

void Solver::letGo() {
    if (!m_cloth.held) {
        return;
    }
    m_cloth.lightness[m_cloth.held->particle] = m_cloth.held->lightness;
    m_cloth.held.reset();
    m_cloth.led.clear();
    m_contact.tryAgain();  // what the hand left through other cloth is moved out at full strength
}

void Solver::pin(uint32_t panel,
                 uint32_t point) {
    const std::optional<uint32_t> particle = particleAt(panel, point);
    if (!particle) {
        return;
    }
    if (m_cloth.held && m_cloth.held->particle == *particle) {
        letGo();
    }
    m_cloth.own[*particle] = m_cloth.lightness[*particle] = 0.0;
}

std::vector<uint32_t> Solver::draped() const {
    std::vector<uint32_t> panels;
    for (std::size_t p = 0; p < m_firstOf.size(); ++p) {
        if (m_firstOf[p] != none && m_cloth.draped[m_firstOf[p]] != 0) {
            panels.push_back(static_cast<uint32_t>(p));
        }
    }
    return panels;
}

bool Solver::isDraped(std::size_t panel) const { return m_firstOf[panel] != none && m_cloth.draped[m_firstOf[panel]] != 0; }

std::span<const Vec3> Solver::speeds(std::size_t panel) const {
    if (m_firstOf[panel] == none) {
        return {};
    }
    return std::span(m_cloth.speed).subspan(m_firstOf[panel], m_positions[panel].size());
}

void Solver::searched(std::vector<std::vector<SearchedFrom>>& at,
                      double& within) const {
    const bool ahead = !m_searchFirstAt.empty();  // of the next step's
    const std::vector<Vec3>& all = ahead ? m_searchFirstAt : m_contact.searchedAt();
    const std::vector<double>& further = ahead ? m_searchFirstFurther : m_contact.searchedFurther();
    within = ahead ? m_searchFirstWithin : m_contact.searchedWithin();
    if (all.size() != m_cloth.at.size() || further.size() != all.size()) {
        at.clear();
        return;
    }
    at.resize(m_positions.size());
    for (std::size_t p = 0; p < at.size(); ++p) {
        at[p].resize(m_firstOf[p] == none ? 0 : m_positions[p].size());
        for (std::size_t i = 0; i < at[p].size(); ++i) {
            at[p][i] = {.at = all[m_firstOf[p] + i], .further = further[m_firstOf[p] + i]};
        }
    }
}

void Solver::searchFirst(const std::vector<std::vector<SearchedFrom>>& at,
                         double within) {
    m_searchFirstAt.clear();
    if (at.size() != m_positions.size() || within <= 0.0) {
        return;
    }
    for (std::size_t p = 0; p < at.size(); ++p) {
        if (m_firstOf[p] != none && at[p].size() != m_positions[p].size()) {
            return;
        }
    }
    m_searchFirstAt.resize(m_cloth.at.size());
    m_searchFirstFurther.resize(m_cloth.at.size());
    for (std::size_t p = 0; p < at.size(); ++p) {
        for (std::size_t i = 0; m_firstOf[p] != none && i < at[p].size(); ++i) {
            m_searchFirstAt[m_firstOf[p] + i] = at[p][i].at, m_searchFirstFurther[m_firstOf[p] + i] = at[p][i].further;
        }
    }
    m_searchFirstWithin = within;
}

void Solver::wentOn(std::vector<std::vector<StoppedParticle>>& stopped,
                    std::vector<std::optional<uint32_t>>& goesWith) const {
    stopped.resize(m_positions.size()), goesWith.resize(m_positions.size());
    for (std::size_t p = 0; p < m_positions.size(); ++p) {
        stopped[p].clear(), goesWith[p] = m_contact.goesWith(p);
    }
    m_contact.eachStopped(
        [&](uint32_t i, Vec3 asked) { stopped[m_cloth.panelOf[i]].push_back({i - m_firstOf[m_cloth.panelOf[i]], asked}); });
}

void Solver::goOnAsItWent(const std::vector<std::vector<StoppedParticle>>& stopped,
                          const std::vector<std::optional<uint32_t>>& goesWith) {
    if (stopped.size() != m_positions.size() || goesWith.size() != m_positions.size()) {
        return;
    }
    std::vector<StoppedParticle> all;
    for (std::size_t p = 0; p < stopped.size(); ++p) {
        for (const auto& [i, asked] : stopped[p]) {
            if (m_firstOf[p] != none && i < m_positions[p].size()) {
                all.push_back({m_firstOf[p] + i, asked});
            }
        }
    }
    m_contact.goOnAsItWent(all, goesWith);
}

void Solver::skinFound(std::vector<std::vector<Vec3>>& at) const {
    at.resize(m_positions.size());
    for (std::size_t p = 0; p < m_positions.size(); ++p) {
        at[p].clear();
        if (m_skinIsFound[p] != 0) {
            at[p].assign(m_skinFoundAt.begin() + m_firstOf[p], m_skinFoundAt.begin() + m_firstOf[p] + std::ssize(m_positions[p]));
        }
    }
}

void Solver::findSkinFirst(const std::vector<std::vector<Vec3>>& at) {
    for (std::size_t p = 0; p < at.size() && p < m_positions.size(); ++p) {
        if (m_firstOf[p] != none && !at[p].empty() && at[p].size() == m_positions[p].size()) {
            std::ranges::copy(at[p], m_skinFoundAt.begin() + m_firstOf[p]), m_skinIsFound[p] = 1;
        }
    }
}

void Solver::drape(uint32_t panel) {
    if (panel < m_firstOf.size() && m_firstOf[panel] != none) {
        std::ranges::fill_n(m_cloth.draped.begin() + m_firstOf[panel], std::ssize(m_positions[panel]), std::uint8_t{1});
    }
}

bool Solver::sound() const { return std::ranges::all_of(m_cloth.at, somewhere); }

//----------------------------------------------------------------------------
// Solver::step, a sixtieth of a second of the cloth's motion: the particles
// move freely and are then put right, sub-step by sub-step.

namespace {

constexpr double outOfReach = std::numeric_limits<double>::infinity();  // a body too far to be met this step
constexpr double seamPull = 1000.0_cm_per_s2;                           // how fast a garment's seam that is furthest open gathers speed
constexpr double leadSpeed = 300.0_cm_per_s;                            // how fast a held particle follows the hand
constexpr double topSpeed = 600.0_cm_per_s;                             // nothing moves faster than this
constexpr double restingWithin = 0.05_cm;             // resting cloth comes no further than this inside its distance from the body
constexpr double partOfDistanceFromBody = 1.0 / 3.0;  // of how far particles keep from the skin: so near the cloth between them may come
constexpr double planeGoodFor = 0.2_cm;               // how far a triangle moves before the planes under it are found again
constexpr double planeGoodForAtMost = 2.0_cm;  // the most it is; far from the body its distance is not known, only that it is some cm
constexpr double facesAlike = 1.5;             // of 3: how far the way out at a place agrees with those at its triangle's corners
constexpr double pulledLong = 1.5;             // times its length in the pattern: a side this long goes through the body, not round it
constexpr double ledWhenPulled =
    1.2;  // times as long as in the pattern: a side this long through the body leads one of its ends through it
constexpr double deepInside =
    1.0_cm;  // what lies this deep in the body is caught there, however short its sides are: in a thin arm no side is pulled long
constexpr double ledAtATime = 0.05_cm;  // in each pass
constexpr double comesOutBy =
    0.006_cm;  // in each pass of 30 sub-steps: cloth put inside the body comes out of it, at some 20 cm a second. Twice as fast it leaps
constexpr double nearlyBeside = 1.0_cm;  // what is led is there once it is no further than this behind what leads it
constexpr int ledAtOnce =
    100;  // times that planes are looked for: led longer than this, it is led by the wrong one, and by another next time
constexpr int ledForAtMost =
    900;  // times in all, 1.5 seconds: what is not through then stays, as a cuff on a thumb does, and comes to rest
constexpr double roundEnough = 0.05_cm;      // a place that could come no nearer than this to its plane has none
constexpr double tooDeep = 0.6_cm;           // the way out from deeper inside the body is not known
constexpr int mostWaysOut = 32;              // tries to bring a particle from deep inside the body out of it
constexpr double mostTurnPerPass = 0.1_rad;  // how far a crease turns its two sides in one correction, so that a fold closes over a few
// Cloth curved along its warp is bent at sides that run every way, most at those across it. So that it then has its warp's
// stiffness, a Bend leans to the warp's or the weft's `leansMore` times as far as the two are apart, and as far as that
// from 30 degrees off either on: only those between are in between.
constexpr double leansMore = 1.3, leansSooner = 2.0;
// A Bend's energy is half of this times its stiffness over its area, times the square of its sum. On even triangles, cloth
// bent round a cylinder then has the energy its fabric's stiffness gives it.
constexpr double bendsAs = 9.0 / 8.0;

// A point put at least `distance` out of the body: straight out, and again where one way out leads only part of
// the way.
void putOutside(const DistanceField& field,
                Vec3& at,
                double distance) {
    for (int tries = 0; tries < mostWaysOut; ++tries) {
        const Contact contact = field.contact(at);
        if (contact.distance >= distance - restingWithin) {
            return;
        }
        at = at + contact.outward * (distance - contact.distance);
    }
}

}  // namespace

double Solver::stiffnessBetween(uint32_t a,
                                uint32_t b) const {
    const Stiffness& one = m_stiffness[m_cloth.panelOf[a]];
    const Stiffness& other = m_stiffness[m_cloth.panelOf[b]];
    if (m_cloth.panelOf[a] != m_cloth.panelOf[b]) {
        return one.middle == other.middle ? one.middle : 2.0 * one.middle * other.middle / (one.middle + other.middle);
    }
    if (one.lean == 0.0) {
        return one.middle;
    }
    const Vec2 way = m_cloth.flat[b] - m_cloth.flat[a];
    const double along = dot(way, one.warp);
    const double across = cross(way, one.warp);
    const double turned = std::clamp(leansSooner * (along * along - across * across) / std::max(dot(way, way), 1e-18), -1.0,
                                     1.0);  // 1 along the warp, -1 along the weft
    return std::max(one.middle + leansMore * one.lean * turned, (one.middle - std::abs(one.lean)) / 4.0);
}

double Solver::bendsBetween(uint32_t a,
                            uint32_t b) const {
    return sharpFoldCompliance / (stiffnessBetween(a, b) / stiffnessOf(Fabric{}.stiffnessWarp));
}

// How a correction to a link is shared between its two ends: by their
// lightness, less a little for a compliant link, which gives instead. Worked
// out once per step, so that the many solves in it need no division.
void Solver::share(std::vector<Link>& links,
                   double stepSquared,
                   const auto& complianceOf) const {
    for (Link& link : links) {
        const double compliance = complianceOf(link);
        const double wa = m_cloth.lightness[link.a];
        const double wb = m_cloth.lightness[link.b];
        const double whole = wa + wb + compliance / stepSquared;
        link.shareA = wa + wb > 0.0 ? wa / whole : 0.0;
        link.shareB = wa + wb > 0.0 ? wb / whole : 0.0;
    }
}

// The curve of each of the four particles is made of the cotangents of the angles at the side's ends (the
// quadratic bending of Bergou et al. 2006). The other triangle's are scaled to the first's length of side:
// two sides a seam eases into each other differ, and flat cloth must still read as flat.
Solver::Bend Solver::bendOf(const std::array<uint32_t, 4>& particles,
                            const std::array<Vec2, 3>& left,
                            const std::array<Vec2, 3>& right) {
    const auto cotangent = [](Vec2 u, Vec2 v) { return dot(u, v) / std::max(std::abs(cross(u, v)), 1e-9); };
    const auto angles = [&](const std::array<Vec2, 3>& of) {
        return std::pair{cotangent(of[1] - of[0], of[2] - of[0]), cotangent(of[0] - of[1], of[2] - of[1])};  // at its start, at its end
    };
    const auto area = [](const std::array<Vec2, 3>& of) { return std::abs(cross(of[1] - of[0], of[2] - of[0])) / 2.0; };
    const double scale = length(left[1] - left[0]) / std::max(length(right[1] - right[0]), 1e-9);
    const auto [c01, c03] = angles(left);
    const auto [rightStart, rightEnd] = angles(right);
    const double c02 = rightStart * scale;
    const double c04 = rightEnd * scale;
    return {particles, {c03 + c04, c01 + c02, -c01 - c03, -c02 - c04}, {}, area(left) + area(right) * scale * scale};
}

// A triangle held still at all three corners cannot bend: only the other one's half of the cloth does.
double Solver::bendingArea(const Bend& bend) const {
    const auto held = [&](std::size_t k) { return m_cloth.lightness[bend.particles[k]] == 0.0; };
    return held(0) && held(1) && (held(2) || held(3)) ? bend.area / 2.0 : bend.area;
}

// A constraint that the sum is nothing, which gives by one over what its square is multiplied by (XPBD's compliance).
void Solver::share(std::vector<Bend>& bends,
                   double stepSquared) const {
    for (Bend& bend : bends) {
        double whole =
            bendingArea(bend) / (bendsAs * std::max(stiffnessBetween(bend.particles[2], bend.particles[3]), 1e-12) * stepSquared);
        for (std::size_t k = 0; k < 4; ++k) {
            whole += m_cloth.lightness[bend.particles[k]] * bend.curve[k] * bend.curve[k];
        }
        for (std::size_t k = 0; k < 4; ++k) {
            bend.share[k] = whole > 0.0 ? m_cloth.lightness[bend.particles[k]] * bend.curve[k] / whole : 0.0;
        }
    }
}

// Gone through from eight places of the cloth in turn: bends side by side share particles, and one after the other
// each would wait for the last to be worked out.
void Solver::findSlowed(double h) {
    constexpr std::size_t places = 8;
    // The hands that hold a piece up for sewing let it bend, but not flap: jerked along by their seams alone, a waistband and the
    // loose shirt under it tipped the band over, which was then caught folded under the skirt it is sewn to.
    constexpr double inHands = 1.0_s;
    m_slowed.resize(m_pieces.size());
    for (std::size_t piece = 0; piece < m_pieces.size(); ++piece) {
        const double slowness = std::max(m_slowness[m_pieces[piece].panel], isHeldStill(m_pieces[piece].panel) ? inHands : 0.0);
        const std::span<const Bend> bends =
            std::span<const Bend>(m_bends).subspan(startOf(piece).bends, m_pieces[piece].ends.bends - startOf(piece).bends);
        const std::size_t run = (bends.size() + places - 1) / places;
        m_slowed[piece].clear(), m_slowed[piece].reserve(bends.size());
        for (std::size_t n = 0; n < run * places; ++n) {
            const std::size_t which = n / places + n % places * run;
            if (which >= bends.size()) {
                continue;
            }
            const Bend& bend = bends[which];
            double moved = 0.0;
            for (std::size_t k = 0; k < 4; ++k) {
                moved += m_cloth.lightness[bend.particles[k]] * bend.curve[k] * bend.curve[k];
            }
            if (slowness <= 0.0 || moved <= 0.0) {
                continue;
            }
            const double part =
                1.0 / (moved + bendingArea(bend) /
                                   (bendsAs * std::max(stiffnessBetween(bend.particles[2], bend.particles[3]), 1e-12) * h * slowness));
            Slowed& slowed = m_slowed[piece].emplace_back(Slowed{.particles = bend.particles});
            for (std::size_t k = 0; k < 4; ++k) {
                slowed.curve[k] = static_cast<float>(bend.curve[k]);
                slowed.share[k] = static_cast<float>(part * m_cloth.lightness[bend.particles[k]] * bend.curve[k]);
            }
        }
    }
}

// It acts on the speed left at the end of a sub-step, which is nothing in cloth at rest, so that how far the
// cloth sags is its stiffness's alone. Inside the corrections what gravity has just added would be slowed too.
// Only a bend that grows or goes is slowed: one that turns as a whole keeps its speed, so that a fold standing
// on the floor still falls over.
void Solver::slowBending(std::size_t piece) {
    // Cloth being sewn keeps its speed once it is let go: slowed, its seams would close later.
    if (m_slowed[piece].empty() || (isSewn(piece) && !isHeldStill(m_pieces[piece].panel))) {
        return;
    }
    const std::span<const uint32_t> of = m_pieces[piece].particles;
    const auto rowOf = [](const Vec3& v) { return Row{static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z), 0.0F}; };
    for (const uint32_t i : of) {
        m_placeRows[i] = rowOf(m_cloth.at[i]), m_speedRows[i] = rowOf(m_cloth.speed[i]);
    }
    Row* const speeds = m_speedRows.data();
    const Row* const places = m_placeRows.data();
    const __m128 least = _mm_set1_ps(1e-18F);
    struct Wide {  // __m128 in a type of its own: as a template argument GCC warns that its alignment is dropped
        __m128 lanes;
    };
    const auto dotted = [](__m128 a, __m128 b) {  // in all four
        const __m128 each = _mm_mul_ps(a, b);
        const __m128 pairs = _mm_add_ps(each, _mm_shuffle_ps(each, each, _MM_SHUFFLE(2, 3, 0, 1)));
        return _mm_add_ps(pairs, _mm_shuffle_ps(pairs, pairs, _MM_SHUFFLE(1, 0, 3, 2)));
    };
    for (const Slowed& bend : m_slowed[piece]) {
        const __m128 curve = _mm_loadu_ps(bend.curve.data());
        const __m128 share = _mm_loadu_ps(bend.share.data());
        const std::array<Wide, 4> curves{Wide{_mm_shuffle_ps(curve, curve, 0x00)}, Wide{_mm_shuffle_ps(curve, curve, 0x55)},
                                         Wide{_mm_shuffle_ps(curve, curve, 0xAA)}, Wide{_mm_shuffle_ps(curve, curve, 0xFF)}};
        const std::array<Wide, 4> shares{Wide{_mm_shuffle_ps(share, share, 0x00)}, Wide{_mm_shuffle_ps(share, share, 0x55)},
                                         Wide{_mm_shuffle_ps(share, share, 0xAA)}, Wide{_mm_shuffle_ps(share, share, 0xFF)}};
        std::array<Wide, 4> speed{};
        __m128 rate = _mm_setzero_ps();
        __m128 off = _mm_setzero_ps();
        for (std::size_t k = 0; k < 4; ++k) {
            speed[k].lanes = _mm_loadu_ps(speeds[bend.particles[k]].data());
            rate = _mm_add_ps(rate, _mm_mul_ps(speed[k].lanes, curves[k].lanes));
            off = _mm_add_ps(off, _mm_mul_ps(_mm_loadu_ps(places[bend.particles[k]].data()), curves[k].lanes));
        }
        const __m128 taken = _mm_mul_ps(off, _mm_div_ps(dotted(rate, off), _mm_add_ps(dotted(off, off), least)));
        for (std::size_t k = 0; k < 4; ++k) {
            _mm_storeu_ps(speeds[bend.particles[k]].data(), _mm_sub_ps(speed[k].lanes, _mm_mul_ps(taken, shares[k].lanes)));
        }
    }
    for (const uint32_t i : of) {
        m_cloth.speed[i] = {m_speedRows[i][0], m_speedRows[i][1], m_speedRows[i][2]};
    }
}

void Solver::solve(std::span<const Bend> bends) {
    Vec3* const at = m_cloth.at.data();
    for (const Bend& bend : bends) {
        const std::array<uint32_t, 4> who = bend.particles;  // read once: the writes below cannot change it
        const Vec3 off = at[who[0]] * bend.curve[0] + at[who[1]] * bend.curve[1] + at[who[2]] * bend.curve[2] + at[who[3]] * bend.curve[3];
        for (std::size_t k = 0; k < 4; ++k) {
            at[who[k]] = at[who[k]] - off * bend.share[k];
        }
    }
}

// Each triangle is put right twice in a sub-step, and gives each time: twice as compliant, it gives as much
// as its fabric does.
void Solver::share(std::vector<Weave>& weaves,
                   double stepSquared) const {
    const double twice = 2.0 / stepSquared;
    for (Weave& weave : weaves) {
        for (std::size_t lane = 0; lane < Weave::lanes; ++lane) {
            const std::array<double, 3> warp{-weave.warp[0][lane] - weave.warp[1][lane], weave.warp[0][lane], weave.warp[1][lane]};
            const std::array<double, 3> weft{-weave.weft[0][lane] - weave.weft[1][lane], weave.weft[0][lane], weave.weft[1][lane]};
            double alongWarp = weave.warpGives[lane] * twice;
            double alongWeft = weave.weftGives[lane] * twice;
            double warpMoves = 0.0;
            double weftMoves = 0.0;
            double sheared = 0.0;
            std::array<double, 3> light{};
            for (std::size_t k = 0; k < 3; ++k) {
                light[k] = m_cloth.lightness[weave.particles[k][lane]];
                alongWarp += light[k] * warp[k] * warp[k];
                alongWeft += light[k] * weft[k] * weft[k];
                warpMoves += light[k] * warp[k] * warp[k], weftMoves += light[k] * weft[k] * weft[k];
                sheared += 2.0 * light[k] * warp[k] * weft[k];
            }
            // Pinned at all its corners, a triangle moves none of them, whatever it is divided by.
            for (std::size_t k = 0; k < 3; ++k) {
                weave.light[k][lane] = static_cast<float>(light[k]);
                weave.warpShare[k][lane] = alongWarp > 0.0 ? static_cast<float>(light[k] * warp[k] / alongWarp) : 0.0F;
                weave.weftShare[k][lane] = alongWeft > 0.0 ? static_cast<float>(light[k] * weft[k] / alongWeft) : 0.0F;
            }
            weave.gives[lane] = static_cast<float>(std::max(weave.biasGives[lane] * twice, 1e-6));  // never nothing: it is divided by
            weave.warpMoves[lane] = static_cast<float>(warpMoves), weave.weftMoves[lane] = static_cast<float>(weftMoves);
            weave.sheared[lane] = static_cast<float>(sheared);
        }
    }
}

namespace {

// Four vectors at once.
struct Vec3x4 {
    __m128 x, y, z;
};
Vec3x4 operator+(const Vec3x4& a,
                 const Vec3x4& b) {
    return {_mm_add_ps(a.x, b.x), _mm_add_ps(a.y, b.y), _mm_add_ps(a.z, b.z)};
}
Vec3x4 operator-(const Vec3x4& a,
                 const Vec3x4& b) {
    return {_mm_sub_ps(a.x, b.x), _mm_sub_ps(a.y, b.y), _mm_sub_ps(a.z, b.z)};
}
Vec3x4 operator*(const Vec3x4& a,
                 __m128 by) {
    return {_mm_mul_ps(a.x, by), _mm_mul_ps(a.y, by), _mm_mul_ps(a.z, by)};
}
__m128 dot(const Vec3x4& a,
           const Vec3x4& b) {
    return _mm_add_ps(_mm_add_ps(_mm_mul_ps(a.x, b.x), _mm_mul_ps(a.y, b.y)), _mm_mul_ps(a.z, b.z));
}

}  // namespace

// The sides are read in full precision and worked on in half of it: what they are put right by is small.
void Solver::solve(std::span<const Weave> weaves) {
    Vec3* const at = m_cloth.at.data();
    const auto four = [](const Weave::Four& values) { return _mm_loadu_ps(values.data()); };
    const __m128 one = _mm_set1_ps(1.0F);
    for (const Weave& weave : weaves) {
        const auto side = [&](std::size_t corner) {
            std::array<Weave::Four, 3> from{};
            for (std::size_t lane = 0; lane < Weave::lanes; ++lane) {
                const Vec3 way = at[weave.particles[corner][lane]] - at[weave.particles[0][lane]];
                from[0][lane] = static_cast<float>(way.x), from[1][lane] = static_cast<float>(way.y),
                from[2][lane] = static_cast<float>(way.z);
            }
            return Vec3x4{four(from[0]), four(from[1]), four(from[2])};
        };
        Vec3x4 toB = side(1);
        Vec3x4 toC = side(2);
        std::array<Vec3x4, 3> off{};
        {
            const Vec3x4 warp = toB * four(weave.warp[0]) + toC * four(weave.warp[1]);
            // 1 - 1 / length, near enough to stay within -1 and 1 however short or long it is.
            const __m128 squared = dot(warp, warp);
            const Vec3x4 over = warp * _mm_div_ps(_mm_sub_ps(squared, one), _mm_add_ps(squared, one));
            for (std::size_t k = 0; k < 3; ++k) {
                off[k] = over * four(weave.warpShare[k]);
            }
            toB = toB - (off[1] - off[0]), toC = toC - (off[2] - off[0]);
        }
        {
            const Vec3x4 weft = toB * four(weave.weft[0]) + toC * four(weave.weft[1]);
            const __m128 squared = dot(weft, weft);
            const Vec3x4 over = weft * _mm_div_ps(_mm_sub_ps(squared, one), _mm_add_ps(squared, one));
            std::array<Vec3x4, 3> more{};
            for (std::size_t k = 0; k < 3; ++k) {
                more[k] = over * four(weave.weftShare[k]), off[k] = off[k] + more[k];
            }
            toB = toB - (more[1] - more[0]), toC = toC - (more[2] - more[0]);
        }
        const Vec3x4 warp = toB * four(weave.warp[0]) + toC * four(weave.warp[1]);
        const Vec3x4 weft = toB * four(weave.weft[0]) + toC * four(weave.weft[1]);
        const __m128 shear = dot(warp, weft);
        // Far askew the sum comes near nothing, or under it, and the cloth would fly apart.
        // The longer the threads, the further the same push turns them: without their lengths, cloth stretched to twice its
        // length was sheared back too far, and further each time, until its places were no numbers.
        const __m128 square = _mm_add_ps(four(weave.gives), _mm_add_ps(_mm_mul_ps(dot(weft, weft), four(weave.warpMoves)),
                                                                       _mm_mul_ps(dot(warp, warp), four(weave.weftMoves))));
        const __m128 by = _mm_div_ps(
            shear, _mm_max_ps(_mm_add_ps(square, _mm_mul_ps(four(weave.sheared), shear)), _mm_mul_ps(square, _mm_set1_ps(0.5F))));
        const Vec3x4 alongWarp = warp * by;
        const Vec3x4 alongWeft = weft * by;
        const Vec3x4 atB = (alongWeft * four(weave.warp[0]) + alongWarp * four(weave.weft[0]));
        const Vec3x4 atC = (alongWeft * four(weave.warp[1]) + alongWarp * four(weave.weft[1]));
        off[0] = off[0] - (atB + atC) * four(weave.light[0]);
        off[1] = off[1] + atB * four(weave.light[1]);
        off[2] = off[2] + atC * four(weave.light[2]);
        for (std::size_t k = 0; k < 3; ++k) {
            std::array<Weave::Four, 3> moved{};
            _mm_storeu_ps(moved[0].data(), off[k].x), _mm_storeu_ps(moved[1].data(), off[k].y), _mm_storeu_ps(moved[2].data(), off[k].z);
            for (std::size_t lane = 0; lane < weave.used; ++lane) {
                Vec3& particle = at[weave.particles[k][lane]];
                particle = particle - Vec3{moved[0][lane], moved[1][lane], moved[2][lane]};
            }
        }
    }
}

void Solver::keepShape(std::size_t piece) {
    const Ends from = startOf(piece);
    const Ends to = m_pieces[piece].ends;
    if (m_pieces[piece].stretches && (!isSewn(piece) || m_cloth.draped[m_firstOf[m_pieces[piece].panel]] != 0)) {
        solve(std::span(m_weaves).subspan(from.weaves, to.weaves - from.weaves));
        return;
    }
    solve(std::span(m_edges).subspan(from.edges, to.edges - from.edges));
}

// Moves the two ends of every link so that it is its rest length again.
void Solver::solve(std::span<const Link> links) {
    Vec3* const at = m_cloth.at.data();
    for (const Link& link : links) {
        const Link l = link;  // read once: the writes below cannot change it
        const Vec3 a = at[l.a];
        const Vec3 b = at[l.b];
        const double dx = b.x - a.x;
        const double dy = b.y - a.y;
        const double dz = b.z - a.z;
        const double squared = dx * dx + dy * dy + dz * dz;
        if (squared < 1e-18) {
            continue;
        }
        const double over = 1.0 - l.rest / std::sqrt(squared);  // the part of the link that is too much
        const double toA = over * l.shareA;
        const double toB = over * l.shareB;
        at[l.a] = {a.x + dx * toA, a.y + dy * toA, a.z + dz * toA};
        at[l.b] = {b.x - dx * toB, b.y - dy * toB, b.z - dz * toB};
    }
}

// Resists bending across a seam where the seam's fold has faded out, as far as the seam's two stitches there
// are shut: wholly within `joinedWithin`, less and less up to twice that.
void Solver::solveSeamFolds() {
    for (std::size_t k = 0; k < m_seamBends.size(); ++k) {
        const Bend& bend = m_seamBends[k];
        const std::array<uint32_t, 4>& ends = m_seamFoldEnds[k].sewn;
        if (m_out[m_cloth.panelOf[bend.particles[2]]] || m_out[m_cloth.panelOf[bend.particles[3]]]) {
            continue;
        }
        const double open = std::max(length(m_cloth.at[ends[0]] - m_cloth.at[ends[1]]), length(m_cloth.at[ends[2]] - m_cloth.at[ends[3]]));
        const double shut = std::clamp(2.0 - open / joinedWithin, 0.0, 1.0);
        if (shut <= 0.0) {
            continue;
        }
        Vec3 off{};
        for (std::size_t n = 0; n < 4; ++n) {
            off = off + m_cloth.at[bend.particles[n]] * bend.curve[n];
        }
        for (std::size_t n = 0; n < 4; ++n) {
            m_cloth.at[bend.particles[n]] = m_cloth.at[bend.particles[n]] - off * (bend.share[n] * shut * m_seamFoldEnds[k].faded);
        }
        if (k >= m_seamFolds.size()) {
            continue;
        }
        const Link& link = m_seamFolds[k];
        const Vec3 between = m_cloth.at[link.b] - m_cloth.at[link.a];
        const double apart = length(between);
        if (apart < 1e-9) {
            continue;
        }
        const double over = (1.0 - link.rest / apart) * shut * m_seamFoldEnds[k].faded;
        m_cloth.at[link.a] = m_cloth.at[link.a] + between * (over * link.shareA);
        m_cloth.at[link.b] = m_cloth.at[link.b] - between * (over * link.shareB);
    }
}

// Turns the two triangles on either side of every crease towards the angle it asks for, as a
// hinge: the dihedral angle between them, positive when the front sides come together, is worked
// out from where the four particles are, and the four are moved along its gradient, the lighter
// further, by as much as the hinge's hold lets them give.
void Solver::solve(std::span<const Hinge> hinges) {
    for (const Hinge& hinge : hinges) {
        // A seam's fold turns the cloth as far as its two stitches there are shut: wholly within `joinedWithin`,
        // less and less up to twice that, so that it does not come and go as a stitch gives a little.
        double shut = 1.0;
        if (hinge.sewnA != none) {
            if (m_out[m_cloth.panelOf[hinge.left]] || m_out[m_cloth.panelOf[hinge.right]]) {
                continue;
            }
            const double open =
                std::max(length(m_cloth.at[hinge.a] - m_cloth.at[hinge.sewnA]), length(m_cloth.at[hinge.b] - m_cloth.at[hinge.sewnB]));
            shut = std::clamp(2.0 - open / joinedWithin, 0.0, 1.0);
            if (shut <= 0.0) {
                continue;
            }
        }
        const Vec3 p1 = m_cloth.at[hinge.a];
        const Vec3 p2 = m_cloth.at[hinge.b];
        const Vec3 p3 = m_cloth.at[hinge.left];
        const Vec3 p4 = m_cloth.at[hinge.right];
        const Vec3 edge = p2 - p1;
        const double along = length(edge);
        if (along < 1e-9) {
            continue;
        }
        const Vec3 left = cross(edge, p3 - p1);
        const Vec3 right = cross(p1 - p2, p4 - p2);  // each triangle's normal, as long as twice its area
        const double leftSquared = dot(left, left);
        const double rightSquared = dot(right, right);
        if (leftSquared < 1e-12 || rightSquared < 1e-12) {
            continue;
        }
        const Vec3 leftFacing = left * (1.0 / std::sqrt(leftSquared));
        const Vec3 rightFacing = right * (1.0 / std::sqrt(rightSquared));
        double turned = std::atan2(dot(cross(rightFacing, leftFacing), edge) / along, dot(rightFacing, leftFacing));
        // Which way round to the target: from flat the short way is the way the crease turns, even for a half turn.
        if (hinge.turn > 0.0 && turned < -std::numbers::pi / 2.0) {
            turned += 2.0 * std::numbers::pi;
        }
        if (hinge.turn < 0.0 && turned > std::numbers::pi / 2.0) {
            turned -= 2.0 * std::numbers::pi;
        }
        const double wrong = std::clamp(turned - hinge.turn, -mostTurnPerPass, mostTurnPerPass) * shut;
        // How each particle moves the angle: the far corners by one over their height over the side, along their
        // triangle's normal; the ends of the side by what keeps the sum of forces and of turns nothing.
        const Vec3 g3 = left * (along / leftSquared);
        const Vec3 g4 = right * (along / rightSquared);
        const double u3 = dot(p3 - p1, edge) / (along * along);
        const double u4 = dot(p4 - p1, edge) / (along * along);
        const std::array<Vec3, 4> push{g3 * (u3 - 1.0) + g4 * (u4 - 1.0), g3 * -u3 + g4 * -u4, g3, g4};
        const std::array<uint32_t, 4> who{hinge.a, hinge.b, hinge.left, hinge.right};
        // The particles sewn to the side's two go with them, as one: the seam's threads have nothing to draw
        // back, and the fold turns the cloth round nothing, as the four alone would.
        const auto together = [&](uint32_t one, uint32_t sewn) {
            const double light = m_cloth.lightness[one];
            if (sewn == none || light <= 0.0) {
                return light;
            }
            const double other = m_cloth.lightness[sewn];
            return other > 0.0 ? light * other / (light + other) : 0.0;
        };
        const std::array<double, 4> light{together(hinge.a, hinge.sewnA), together(hinge.b, hinge.sewnB), m_cloth.lightness[hinge.left],
                                          m_cloth.lightness[hinge.right]};
        double whole = hinge.give;
        for (std::size_t k = 0; k < 4; ++k) {
            whole += light[k] * dot(push[k], push[k]);
        }
        if (whole <= hinge.give || whole < 1e-12) {
            continue;
        }
        double by = -wrong / whole;
        // A crease turns its sides no faster with more sub-steps a step: by no more than mostTurnPerPass in
        // the time of one of the 30 sub-steps of cloth at the default distance. A hinge that gives is held
        // back by that already; one held all the way, which does not give, is held back here.
        const double turns = std::abs(wrong * ((whole - hinge.give) / whole));
        const double most = mostTurnPerPass * subSteps / m_substeps;
        if (turns > most) {
            by *= most / turns;
        }
        // Nor does any of the four go further than the outer corner of a side that turns so far. Where all but one stand still
        // and lie at another angle, that one hardly turns the crease however far it goes: thrown a quarter of its side each
        // time, and drawn back by its lengths, it shook the whole pleat for good.
        double furthest = 0.0;
        for (std::size_t k = 0; k < 4; ++k) {
            furthest = std::max(furthest, light[k] * light[k] * dot(push[k], push[k]));
        }
        const double reach = std::min(turns, most) / along;
        const double reachSquared = reach * reach * std::max(leftSquared, rightSquared);
        if (furthest * by * by > reachSquared) {
            by = std::copysign(std::sqrt(reachSquared / furthest), by);
        }
        for (std::size_t k = 0; k < 4; ++k) {
            m_cloth.at[who[k]] = m_cloth.at[who[k]] + push[k] * (by * light[k]);
        }
        if (hinge.sewnA != none) {
            m_cloth.at[hinge.sewnA] = m_cloth.at[hinge.sewnA] + push[0] * (by * light[0]);
            m_cloth.at[hinge.sewnB] = m_cloth.at[hinge.sewnB] + push[1] * (by * light[1]);
        }
    }
}

// A panel put under the floor goes up, as a whole and at rest, to stand on it.
// Seams it was lifted away from are drawn closed again.
void Solver::liftPlacedPanels(const Ground& ground) {
    const double floor = ground.stopsAt();
    bool lifted = false;
    for (std::size_t p = 0; p < m_firstOf.size(); ++p) {
        if (m_put[p] == Put::No || m_firstOf[p] == none || standsStill(static_cast<uint32_t>(p))) {
            continue;
        }
        const std::size_t first = m_firstOf[p];
        const std::size_t end = first + m_positions[p].size();
        double lowest = std::numeric_limits<double>::infinity();
        bool free = true;  // none of it is pinned or held
        for (std::size_t i = first; i < end; ++i) {
            lowest = std::min(lowest, m_cloth.at[i].y);
            free = free && m_cloth.lightness[i] > 0.0;
        }
        if (!free || lowest >= floor) {
            continue;
        }
        const double up = floor + clothDistanceFrom(ground) - lowest;
        for (std::size_t i = first; i < end; ++i) {
            m_cloth.at[i].y += up;
            m_cloth.speed[i] = {};
        }
        lifted = true;
    }
    if (!lifted) {
        return;
    }
    for (Thread& thread : m_threads) {
        const double gap = gapOf(thread);
        if (!thread.holds || gap <= std::max(thread.left, closedWithin)) {
            continue;
        }
        thread.left = gap;
        sewAgain();
    }
}

//----------------------------------------------------------------------------
// Cloth against cloth. Two triangles are nearest at a corner of
// one and the face of the other, or at a side of each: those pairs are pushed
// apart when they are nearer than the cloth is thick. And what the lengths, the
// stitches and the hand ask for moves no particle further than part of the way
// to the nearest cloth before that is measured again, so that cloth which is
// not through cloth does not go through it.

namespace {

constexpr int roomEvery = 3;                // sub-steps between two measurings of how near the cloth is
constexpr double facesOneWay = 0.05;        // two pieces of cloth that face the same way at least so much can lie over each other
constexpr double nearlyTouching = 0.25_cm;  // pairs this much further apart than touching may touch before the next measuring
constexpr std::size_t givesUp =
    346;  // times in a row that some cloth was still through cloth, up to a second: then it forgets which goes over cloth that stands still
constexpr double lookedBeyond = 0.55_cm;    // how much further than touching the search for cloth nearby looks, at least
constexpr double apartWhileSewn = 0.05_cm;  // how much further apart cloth keeps while seams are drawn shut, and it is fast
constexpr double asNearAsFlat = 0.8;        // of how far apart two parts of a panel are in its pattern: they may come that near
constexpr double movesLittle = 0.07_cm;     // the search lists what matters to cloth that moves no more than this until the next one
constexpr double nextDoor = 1.2;  // of a typical side: particles of a panel nearer than that in its pattern are neighbours in the mesh
constexpr double oneSeamFrom =
    10.0_cm;  // how far a seam joins two panels to a third for it to draw them together as a lining and its skirt, and not where they only meet, at a side seam or in a pleat
constexpr double wedgeEnds =
    2.2;  // of a typical side: from the far corner of a crease's triangle to that of the other, laid flat, where they are large
constexpr uint32_t patient =
    3 * givesUp;  // times that moving two panels apart may leave no fewer crossings before they are moved less: 3 seconds
constexpr uint32_t patientIfSewn = 30;  // the same while some of what goes through each other is of one garment
constexpr double lessEager = 0.99;  // how much less cloth that stays through cloth is moved, from one time that did not help to the next
constexpr double eagerInHand =
    0.998;  // the same while a hand holds cloth: swinging, it goes through itself and out again, and needs the help
constexpr double eagerAgain = 1.0002;  // and how much more once none is through any: that is forgotten far more slowly
constexpr double outAtATime = 0.03;    // of a typical side: how far cloth that goes through cloth is moved out each time
constexpr double justOut = 0.01;       // of a typical side: how far past the border it is moved, so that it is out
constexpr double partOfTheWay = 0.45;  // of the way to the nearest cloth: two that come towards each other still do not meet
constexpr double wallUsed = 0.9;       // of its share of the way to a wall: two that come towards each other still do not meet
constexpr double goodForTimes =
    3.0;  // a search looks as far round cloth as it goes, beside the rest, until its room is measured so many times more
constexpr double moreThanItWent =
    2.0;  // what went past what the search was good for is looked round so many times as far as it went past that
constexpr double stillFurther = 0.9;  // of how much further it was looked round, at the next search
constexpr double likeItsSpeed = 4.0;  // times as far as its speed says: what went further than that is thrown to and fro
constexpr double notFolded = 2.0;  // times how near two parts of one panel are: nearer than that in its pattern, no fold lies between them
constexpr int passesForWalls =
    8;  // at most: what one stops may stop another, and that the next; and as many again in which none makes room
constexpr double nearInPattern = 2.0;  // times how near two may touch: parts of one panel nearer in its pattern have no wall

}  // namespace

// How far each particle may go until this is asked again: part of the way to the nearest cloth. That is the
// nearest of the pairs the search listed, or, if none of them is nearer, what the search did not list: it
// was further than the search looked, and is nearer now by no more than the two have moved since. Once that
// is nearly touching, the search is made again, `reach` far.
namespace {

// Work on the things 0 ... count - 1, a stretch of them at a time, spread over the cores: work(from, to,
// stretch) for each stretch. What a stretch finds it keeps to itself or writes at its own things, so that
// the outcome is the same however many cores there are. Few things are worked on here, at once.
template <class Work>
void inStretches(std::size_t count,
                 const Work& work,
                 std::size_t enough = 2048) {
    const std::size_t stretches = std::min<std::size_t>(2 * threadsToUse(), count / enough + 1);
    if (stretches <= 1) {
        work(std::size_t{0}, count, std::size_t{0});
        return;
    }
    spread(
        stretches, [&](std::size_t stretch) { work(count * stretch / stretches, count * (stretch + 1) / stretches, stretch); },
        WhenBusy::WorkAlone);
}
// Of what is kept in lists, one for each stretch: each(stretch), spread over the cores unless there is little in them. A few
// things are done sooner than the other cores have joined in and been waited for.
template <class T, class Each>
void eachList(const std::vector<std::vector<T>>& lists,
              const Each& each) {
    constexpr std::size_t few = 512;
    std::size_t things = 0;
    for (const std::vector<T>& list : lists) {
        things += list.size();
    }
    if (things < few) {
        for (std::size_t stretch = 0; stretch < lists.size(); ++stretch) {
            each(stretch);
        }
    } else {
        spread(lists.size(), each, WhenBusy::WorkAlone);
    }
}
// Whole sums over the cloth, each by one core: one(0) ... one(sums - 1). Of little cloth they are added up here sooner than the
// other cores have joined in and been waited for.
template <class One>
void sumsOf(std::size_t particles,
            std::size_t sums,
            const One& one) {
    constexpr std::size_t little = 8192;
    if (particles < little) {
        for (std::size_t which = 0; which < sums; ++which) {
            one(which);
        }
    } else {
        spread(sums, one, WhenBusy::WorkAlone);
    }
}
// As many lists as inStretches() has stretches for so many things.
std::size_t stretchesOf(std::size_t count) { return std::min<std::size_t>(2 * threadsToUse(), count / 2048 + 1); }
// The lists emptied, with their memory kept, and enough of them for all the stretches. Each has `room` for so many from the start;
// they grow with more.
template <class T>
void emptied(std::vector<std::vector<T>>& lists,
             std::size_t room) {
    lists.resize(std::max(lists.size(), 2 * threadsToUse()));
    for (std::vector<T>& list : lists) {
        list.clear(), list.reserve(room);
    }
}
// Folded cloth has some two things near each particle, not evenly spread over the lists, and crumpled cloth more.
std::size_t roomForPairs(std::size_t particles) { return std::max<std::size_t>(1024, 8 * particles / (2 * threadsToUse())); }

// All that the lists hold, one after another; there is room from the start for the `most` that they can hold.
template <class T>
void putTogether(const std::vector<std::vector<T>>& lists,
                 std::vector<T>& all,
                 std::size_t most) {
    all.clear();
    all.reserve(most);
    for (const std::vector<T>& list : lists) {
        all.insert(all.end(), list.begin(), list.end());
    }
}

// From the second of a pair to the first, each at its place.
Vec3 between(const std::vector<Vec3>& at,
             const std::array<uint32_t, 4>& who,
             const std::array<double, 4>& share) {
    return at[who[0]] * share[0] + at[who[1]] * share[1] + at[who[2]] * share[2] + at[who[3]] * share[3];
}

}  // namespace

// Pushes apart the pairs that are nearer than they may come, the lighter particles further, each by its share
// of the place where the pair is nearest. Where they are pushed apart they also hold each other back
// sideways, by friction. The particle a hand holds gives way as if it were free: a hand does not press
// cloth through cloth. How far each particle is pushed is kept, to be taken out of its speed (Solver::step).

constexpr double leastMoved =
    1e-4_cm;  // moved out less than this, cloth is left as it is; else what stays through cloth is looked through at every step for good
constexpr double knownPart = 3.0;    // times: how much further cloth is moved out where it is known which part goes back
constexpr double lessEach = 0.99;    // how much less a part is moved, from one time to the next, while there is not less of it than ever
constexpr double moreAgain = 1.002;  // and how much more again while none is on the wrong side
constexpr double leftAlone = 0.1;    // of its way out: moved less than this, a part is left to what is guessed

void WrongParts::know(const Particles& cloth,
                      std::span<const std::array<uint32_t, 3>> faces,
                      std::span<const std::array<uint32_t, 2>> sides,
                      const std::vector<std::array<uint32_t, 2>>& sewn) {
    const std::size_t count = cloth.at.size();
    m_pointOf.resize(count);
    std::ranges::iota(m_pointOf, uint32_t{0});
    const auto pointOf = [&](uint32_t i) {
        while (m_pointOf[i] != i) {
            i = m_pointOf[i] = m_pointOf[m_pointOf[i]];
        }
        return i;
    };
    for (const auto& [a, b] : sewn) {
        m_pointOf[pointOf(a)] = pointOf(b);
    }
    for (uint32_t i = 0; i < count; ++i) {
        m_pointOf[i] = pointOf(i);
    }
    std::vector<std::array<uint32_t, 2>> between;
    std::vector<std::array<uint32_t, 2>> open;
    for (const auto& [a, b] : sides) {
        if (m_pointOf[a] != m_pointOf[b]) {
            between.push_back({std::min(m_pointOf[a], m_pointOf[b]), std::max(m_pointOf[a], m_pointOf[b])});
        }
    }
    std::vector<std::pair<std::array<uint32_t, 2>, uint32_t>> byPoints;
    for (uint32_t side = 0; side < sides.size(); ++side) {
        const uint32_t a = m_pointOf[sides[side][0]];
        const uint32_t b = m_pointOf[sides[side][1]];
        byPoints.push_back({{std::min(a, b), std::max(a, b)}, side});
    }
    std::ranges::sort(byPoints);
    m_sidePoints.resize(sides.size());
    for (std::size_t n = 0; n < byPoints.size(); ++n) {
        m_sidePoints[byPoints[n].second] =
            n > 0 && byPoints[n].first == byPoints[n - 1].first ? m_sidePoints[byPoints[n - 1].second] : byPoints[n].second;
    }
    std::ranges::sort(between);
    between.erase(std::ranges::unique(between).begin(), between.end());
    m_nextTo = AtParticles::of(count, between);
    for (uint32_t point = 0; point < count; ++point) {
        for (uint32_t n = m_nextTo.first[point]; n < m_nextTo.first[point + 1]; ++n) {
            const std::array<uint32_t, 2>& side = between[m_nextTo.all[n]];
            m_nextTo.all[n] = side[0] == point ? side[1] : side[0];
        }
    }
    m_around.assign(count, 0.0);
    for (const std::array<uint32_t, 3>& t : faces) {
        const Vec2 u = cloth.flat[t[1]] - cloth.flat[t[0]];
        const Vec2 v = cloth.flat[t[2]] - cloth.flat[t[0]];
        for (const uint32_t i : t) {
            m_around[m_pointOf[i]] += std::abs(u.x * v.y - u.y * v.x) / 6.0;
        }
        for (std::size_t k = 0; k < 3; ++k) {
            open.push_back({std::min(m_pointOf[t[k]], m_pointOf[t[(k + 1) % 3]]), std::max(m_pointOf[t[k]], m_pointOf[t[(k + 1) % 3]])});
        }
    }
    std::ranges::sort(open);
    m_openSides.clear();
    for (std::size_t from = 0, to = 0; from < open.size(); from = to) {
        while (to < open.size() && open[to] == open[from]) {
            ++to;
        }
        if (to == from + 1) {
            m_openSides.push_back(open[from]);
        }
    }
    m_panels = count == 0 ? 0 : *std::ranges::max_element(cloth.panelOf) + 1;
    m_held.assign(count, 0), m_apart.assign(count, 0), m_group.assign(count, m_none), m_after.assign(count, m_none),
        m_atCut.assign(count, 0), m_atEnd.assign(count, 0), m_before.assign(count, m_none);
    m_atEdge.assign(count, 0);
    for (const auto& [a, b] : m_openSides) {
        m_atEdge[a] = m_atEdge[b] = 1;
    }
    m_piece.assign(count, m_none);
    for (uint32_t first = 0; first < count; ++first) {
        if (m_piece[first] != m_none) {
            continue;
        }
        m_way.assign(1, first), m_piece[first] = first;
        for (std::size_t n = 0; n < m_way.size(); ++n) {
            for (const uint32_t next : m_nextTo.at(m_way[n])) {
                if (m_piece[next] == m_none) {
                    m_piece[next] = first, m_way.push_back(next);
                }
            }
        }
    }
    tryAgain();
}

void WrongParts::tryAgain() {
    m_ways.clear(), m_passedBy = m_inVain = m_linesTogether = 0, m_eager.assign(m_panels, 1.0),
                    m_leastIn.assign(m_panels, std::numeric_limits<double>::infinity());
}

uint32_t WrongParts::rootOf(uint32_t line) {
    while (m_line[line] != line) {
        line = m_line[line] = m_line[m_line[line]];
    }
    return line;
}

uint32_t WrongParts::groupOf(uint32_t point) {
    uint32_t group = m_group[point];
    if (group == m_none) {
        return m_none;
    }
    while (m_groups[group].into != group) {
        group = m_groups[group].into = m_groups[m_groups[group].into].into;
    }
    return m_group[point] = group;
}

bool WrongParts::isCut(uint32_t one,
                       uint32_t other) const {
    return m_atCut[one] != 0 && m_atCut[other] != 0 &&
           std::ranges::binary_search(m_cut, std::array{std::min(one, other), std::max(one, other)});
}

void WrongParts::own(uint32_t point) {
    if (m_group[point] != m_none || m_atEnd[point] != 0) {
        return;
    }
    const auto group = static_cast<uint32_t>(m_groups.size());
    m_group[point] = group, m_after[point] = m_none, m_touched.push_back(point);
    ++m_apart[m_piece[point]];
    m_groups.push_back(
        {.into = group, .next = point, .last = point, .piece = m_piece[point], .area = m_around[point], .holds = m_held[point] != 0});
}

void WrongParts::join(uint32_t one,
                      uint32_t other) {
    Group& into = m_groups[one];
    Group& from = m_groups[other];
    from.into = one;
    --m_apart[from.piece];
    into.area += from.area, into.holds = into.holds || from.holds;
    if (from.next == m_none) {
        return;
    }
    (into.next == m_none ? into.next : m_after[into.last]) = from.next;
    into.last = from.last;
}

// The first of those that its group has still to look round: what lies beside it joins the group, but for what is cut off.
void WrongParts::lookRound(uint32_t point) {
    const uint32_t mine = groupOf(point);
    m_groups[mine].next = std::exchange(m_after[point], m_none);
    for (const uint32_t other : m_nextTo.at(point)) {
        if (m_atEnd[other] != 0 || isCut(point, other)) {
            continue;
        }
        const uint32_t theirs = groupOf(other);
        if (theirs == mine) {
            continue;
        }
        if (theirs != m_none) {
            join(mine, theirs);
            continue;
        }
        Group& group = m_groups[mine];
        m_group[other] = mine, m_after[other] = m_none, m_touched.push_back(other);
        (group.next == m_none ? group.next : m_after[group.last]) = other;
        group.last = other;
        group.area += m_around[other], group.holds = group.holds || m_held[other] != 0;
    }
}

void WrongParts::cutAlong(std::span<const Through> through,
                          std::span<const uint32_t> line) {
    m_groups.clear(), m_cut.clear(), m_ends.clear(), m_touched.clear();
    for (const uint32_t k : line) {
        const uint32_t a = m_pointOf[through[k].a];
        const uint32_t b = m_pointOf[through[k].b];
        m_cut.push_back({std::min(a, b), std::max(a, b)});
        m_atCut[a] = m_atCut[b] = 1;
    }
    std::ranges::sort(m_cut);
    m_cut.erase(std::ranges::unique(m_cut).begin(), m_cut.end());
}

// Where the edge of one piece goes through a triangle of the other, the line ends inside that triangle, and cuts the other
// only so far. The cut goes on from there the shortest way to the edge of that piece, if that is no longer than the line is.
void WrongParts::goOnToTheEdge(std::span<const std::array<uint32_t, 3>> faces,
                               std::span<const Through> through,
                               std::span<const uint32_t> line) {
    const auto isOpen = [&](uint32_t a, uint32_t b) {
        return std::ranges::binary_search(m_openSides, std::array{std::min(a, b), std::max(a, b)});
    };
    const auto end = [&](uint32_t point) {
        if (m_atEnd[point] == 0) {
            m_atEnd[point] = 1, m_ends.push_back(point);
        }
    };
    const std::size_t longest = std::max<std::size_t>(1, line.size() / 2);
    for (const uint32_t k : line) {
        if (!isOpen(m_pointOf[through[k].a], m_pointOf[through[k].b])) {
            continue;
        }
        const std::array<uint32_t, 3>& t = faces[through[k].face];
        m_way.clear();
        for (const uint32_t i : t) {
            m_way.push_back(m_pointOf[i]), m_before[m_pointOf[i]] = m_pointOf[i];
        }
        uint32_t there = m_none;
        std::size_t from = 0;
        for (std::size_t far = 0; far <= longest && there == m_none; ++far) {
            const std::size_t to = m_way.size();
            for (std::size_t n = from; n < to && there == m_none; ++n) {
                if (m_atEdge[m_way[n]] != 0) {
                    there = m_way[n];
                }
            }
            if (there != m_none || far == longest) {
                break;
            }
            for (std::size_t n = from; n < to; ++n) {
                for (const uint32_t next : m_nextTo.at(m_way[n])) {
                    if (m_before[next] == m_none && !isCut(m_way[n], next)) {
                        m_before[next] = m_way[n], m_way.push_back(next);
                    }
                }
            }
            from = to;
        }
        if (there != m_none) {
            for (const uint32_t i : t) {
                end(m_pointOf[i]);
            }
            for (uint32_t i = there; m_before[i] != i; i = m_before[i]) {
                end(i);
            }
        }
        for (const uint32_t i : m_way) {
            m_before[i] = m_none;
        }
    }
}

void WrongParts::begin(std::span<const std::array<uint32_t, 3>> faces,
                       std::span<const Through> through,
                       std::span<const uint32_t> line) {
    for (const uint32_t k : line) {
        own(m_pointOf[through[k].a]), own(m_pointOf[through[k].b]);
        for (const uint32_t i : faces[through[k].face]) {
            own(m_pointOf[i]);
        }
    }
    for (const uint32_t end : m_ends) {
        for (const uint32_t i : m_nextTo.at(end)) {
            own(i);
        }
    }
    // Along the line first: then few groups are left.
    m_way.assign(m_touched.begin(), m_touched.end());
    for (const uint32_t point : m_way) {
        if (m_groups[groupOf(point)].next == point) {
            lookRound(point);
        }
    }
}

// The smallest piece that the line cuts off, that nothing holds, and that is not the cloth on both sides of a place where cloth
// goes through. The least of them grows by one point at a time: the first that is whole is the smallest.
bool WrongParts::findSmallest(std::span<const std::array<uint32_t, 3>> faces,
                              std::span<const Through> through,
                              std::span<const uint32_t> line) {
    begin(faces, through, line);
    m_way.clear();
    for (uint32_t g = 0; g < m_groups.size(); ++g) {
        if (m_groups[g].into == g) {
            m_way.push_back(g);
        }
    }
    while (true) {
        uint32_t least = m_none;
        std::erase_if(m_way, [&](uint32_t g) { return m_groups[g].into != g; });
        for (const uint32_t g : m_way) {
            if (!m_groups[g].holds && !m_groups[g].over && (least == m_none || m_groups[g].area < m_groups[least].area)) {
                least = g;
            }
        }
        if (least == m_none) {
            return false;
        }
        // Nothing is cut off where all of the piece of cloth has met again round the ends of the line.
        if (m_apart[m_groups[least].piece] == 1) {
            m_groups[least].over = true;
            continue;
        }
        if (m_groups[least].next != m_none) {
            lookRound(m_groups[least].next);
            continue;
        }
        bool isCutOff = false;
        bool isBoth = false;
        for (const uint32_t k : line) {
            const bool a = groupOf(m_pointOf[through[k].a]) == least;
            const bool b = groupOf(m_pointOf[through[k].b]) == least;
            const std::array<uint32_t, 3>& t = faces[through[k].face];
            const auto in = std::ranges::count_if(t, [&](uint32_t i) { return groupOf(m_pointOf[i]) == least; });
            if (a != b) {
                isCutOff = true, isBoth = isBoth || in > 0;
            } else if (!a && in > 0 && in < 3) {
                isCutOff = true;
            }
        }
        if (isCutOff && !isBoth) {
            return m_groups[least].back = true;
        }
        m_groups[least].over = true;
    }
}

// Of all the pieces that several lines cut together, those on either side of a line are on different sides of the other
// cloth. So they fall into two kinds, and the kind that is smaller in all goes back.
bool WrongParts::findSmallerKind(std::span<const std::array<uint32_t, 3>> faces,
                                 std::span<const Through> through,
                                 std::span<const uint32_t> line) {
    begin(faces, through, line);
    // All of them grow by turns, so that those that are not cut off from each other soon meet. A piece of cloth that has met
    // again as a whole is not cut: no more of it is looked at.
    const auto grows = [&](uint32_t g) { return m_groups[g].into == g && m_groups[g].next != m_none && m_apart[m_groups[g].piece] > 1; };
    m_way.clear();
    for (uint32_t g = 0; g < m_groups.size(); ++g) {
        if (grows(g)) {
            m_way.push_back(g);
        }
    }
    while (!m_way.empty()) {
        for (const uint32_t g : m_way) {
            if (grows(g)) {
                lookRound(m_groups[g].next);
            }
        }
        std::erase_if(m_way, [&](uint32_t g) { return !grows(g); });
    }
    m_beside.clear();
    for (const uint32_t k : line) {
        const uint32_t a = groupOf(m_pointOf[through[k].a]);
        const uint32_t b = groupOf(m_pointOf[through[k].b]);
        const std::array<uint32_t, 3>& t = faces[through[k].face];
        std::array<uint32_t, 3> its{};
        for (std::size_t n = 0; n < 3; ++n) {
            its[n] = groupOf(m_pointOf[t[n]]);
        }
        if (std::ranges::contains(its, m_none) || a == m_none || b == m_none) {
            continue;
        }
        if (a != b) {
            m_beside.push_back({a, b}), m_beside.push_back({b, a});
            for (const uint32_t i : its) {
                if (i == a || i == b) {
                    m_groups[a].over = m_groups[b].over = true;
                }
            }
        }
        for (std::size_t n = 0; n < 3; ++n) {
            if (const uint32_t one = its[n], other = its[(n + 1) % 3]; one != other) {
                m_beside.push_back({one, other}), m_beside.push_back({other, one});
            }
        }
    }
    std::ranges::sort(m_beside);
    m_beside.erase(std::ranges::unique(m_beside).begin(), m_beside.end());
    bool found = false;
    for (uint32_t first = 0; first < m_groups.size(); ++first) {
        if (m_groups[first].into != first || m_groups[first].kind != 0) {
            continue;
        }
        m_way.assign(1, first), m_groups[first].kind = 1;
        std::array<double, 2> areas{};
        std::array<bool, 2> holds{};
        bool sure = true;
        for (std::size_t n = 0; n < m_way.size(); ++n) {
            const Group& group = m_groups[m_way[n]];
            areas[group.kind - 1U] += group.area, holds[group.kind - 1U] = holds[group.kind - 1U] || group.holds,
                                                                     sure = sure && !group.over;
            for (auto at = std::ranges::lower_bound(m_beside, std::array{m_way[n], uint32_t{0}});
                 at != m_beside.end() && (*at)[0] == m_way[n]; ++at) {
                Group& other = m_groups[(*at)[1]];
                if (other.kind == 0) {
                    other.kind = static_cast<uint8_t>(3 - group.kind), m_way.push_back((*at)[1]);
                } else if (other.kind == group.kind) {
                    sure = false;
                }
            }
        }
        if (!sure || m_way.size() < 2 || (holds[0] && holds[1])) {
            continue;
        }
        const uint8_t back = holds[0] ? 2 : holds[1] ? 1 : areas[0] < areas[1] ? 1 : 2;
        for (const uint32_t g : m_way) {
            if (m_groups[g].kind == back) {
                m_groups[g].back = found = true;
            }
        }
    }
    return found;
}

// What is found to go back is a part, and each place where cloth goes through cloth is told which way it goes there.
void WrongParts::keep(const Particles& cloth,
                      std::span<const std::array<uint32_t, 3>> faces,
                      std::span<const Through> through,
                      std::span<const uint32_t> line) {
    for (int turn = 0; turn < 3; ++turn) {
        for (const uint32_t end : m_ends) {
            if (m_group[end] != m_none || m_held[end] != 0) {
                continue;
            }
            for (const uint32_t i : m_nextTo.at(end)) {
                if (m_group[i] == m_none || isCut(end, i)) {
                    continue;
                }
                m_group[end] = groupOf(i), m_touched.push_back(end);
                m_groups[m_group[end]].area += m_around[end];
                break;
            }
        }
    }
    const auto isIn = [&](uint32_t particle) {
        const uint32_t group = groupOf(m_pointOf[particle]);
        return group != m_none && m_groups[group].back;
    };
    uint32_t panel = m_none;
    for (const uint32_t k : line) {
        for (const uint32_t i :
             {through[k].a, through[k].b, faces[through[k].face][0], faces[through[k].face][1], faces[through[k].face][2]}) {
            if (isIn(i)) {
                panel = std::min(panel, cloth.panelOf[i]);
            }
        }
    }
    if (panel == m_none) {
        return;
    }
    for (const Group& group : m_groups) {
        if (group.back) {
            m_wrongIn[panel] += group.area;
        }
    }
    if (m_eager[panel] < leftAlone) {
        return;
    }
    for (const uint32_t k : line) {
        const auto& [a, b, face] = through[k];
        const std::array<uint32_t, 3>& t = faces[face];
        if (isIn(a) != isIn(b)) {
            m_ways[k] = {Goes::SideThroughFace, isIn(a) ? b : a, m_eager[panel]};
        } else if (!isIn(a)) {
            uint32_t in = m_none;
            uint32_t outside = m_none;
            for (const uint32_t i : t) {
                (isIn(i) ? in : outside) = i;
            }
            if (in == m_none || outside == m_none) {
                continue;
            }
            m_ways[k] = {Goes::FacePastSide, outside, m_eager[panel]};
        }
    }
}

void WrongParts::forgetTheCut() {
    for (const Group& group : m_groups) {
        m_apart[group.piece] = 0;
    }
    for (const uint32_t i : m_touched) {
        m_group[i] = m_none;
    }
    for (const uint32_t i : m_ends) {
        m_atEnd[i] = 0;
    }
    for (const auto& [a, b] : m_cut) {
        m_atCut[a] = m_atCut[b] = 0;
    }
}

// It is not begun anew at once: cloth that is pressed through again each time it is out would be moved for good.
void WrongParts::comesClear(std::size_t panel,
                            int times) {
    if (m_eager[panel] == 1.0) {
        return;
    }
    m_eager[panel] = std::min(1.0, m_eager[panel] * std::pow(moreAgain, times));
    if (m_eager[panel] == 1.0) {
        m_leastIn[panel] = std::numeric_limits<double>::infinity();
    }
}

void WrongParts::nothingIsThrough() {
    m_ways.clear(), m_passedBy = m_inVain = m_linesTogether = 0;
    for (std::size_t panel = 0; panel < m_panels; ++panel) {
        comesClear(panel, 1);
    }
}

void WrongParts::find(const Particles& cloth,
                      std::span<const std::array<uint32_t, 3>> faces,
                      std::span<const std::array<uint32_t, 2>> sides,
                      std::span<const std::array<uint32_t, 2>> sideFaces,
                      std::span<const Through> through) {
    m_ways.assign(through.size(), {});
    // Where nothing was found to go back for a tenth of a second, the cloth mostly stays as it is for good: from then on it
    // is looked at once a step, and after each time in vain half as often, down to about once a second.
    static_assert(inAStep == subSteps / roomEvery);
    if (++m_passedBy < (m_inVain < longInVain ? 1 : inAStep << (m_inVain - longInVain))) {
        return;
    }
    const int times = std::exchange(m_passedBy, 0);
    m_wrongIn.assign(m_panels, 0.0);
    std::ranges::fill(m_held, 0);
    for (std::size_t i = 0; i < m_pointOf.size(); ++i) {
        if (cloth.lightness[i] == 0.0) {
            m_held[m_pointOf[i]] = 1;
        }
    }
    // Two places are of one line where the same two triangles make both, or a closed seam lies between.
    m_line.resize(through.size());
    std::ranges::iota(m_line, uint32_t{0});
    m_met.clear();
    for (uint32_t k = 0; k < through.size(); ++k) {
        const auto& [a, b, face] = through[k];
        const auto side =
            static_cast<std::size_t>(std::ranges::lower_bound(sides, std::array{std::min(a, b), std::max(a, b)}) - sides.begin());
        for (const uint32_t f : sideFaces[side]) {
            if (f != m_none) {
                m_met.emplace_back(uint64_t{std::min(f, face)} << 32U | std::max(f, face), k);
            }
        }
        // Of a closed seam's two sides one goes through the triangle where the other does.
        m_met.emplace_back(uint64_t{1} << 63U | uint64_t{m_sidePoints[side]} << 32U | face, k);
    }
    std::ranges::sort(m_met);
    for (std::size_t n = 1; n < m_met.size(); ++n) {
        if (m_met[n].first == m_met[n - 1].first) {
            m_line[rootOf(m_met[n].second)] = rootOf(m_met[n - 1].second);
        }
    }
    m_inLines.resize(through.size());
    std::ranges::iota(m_inLines, uint32_t{0});
    for (uint32_t k = 0; k < m_line.size(); ++k) {
        m_line[k] = rootOf(k);
    }
    std::ranges::sort(m_inLines, {}, [&](uint32_t k) { return std::pair{m_line[k], k}; });
    const auto eachLine = [&](const auto& look) {
        std::size_t kept = 0;
        for (std::size_t from = 0, to = 0; from < m_inLines.size(); from = to) {
            while (to < m_inLines.size() && m_line[m_inLines[to]] == m_line[m_inLines[from]]) {
                ++to;
            }
            const std::span<const uint32_t> line = std::span(m_inLines).subspan(from, to - from);
            const Through& first = through[line[0]];
            if (cloth.wornOver(first.a, faces[first.face][0]) != 0) {
                continue;  // of two garments it is known which is worn over which
            }
            cutAlong(through, line);
            const bool found = look(line);
            if (found) {
                keep(cloth, faces, through, line);
            }
            forgetTheCut();
            // What has no part yet is asked again.
            if (!found) {
                for (std::size_t n = from; n < to; ++n) {
                    m_inLines[kept++] = m_inLines[n];
                }
            }
        }
        m_inLines.resize(kept);
    };
    eachLine([&](std::span<const uint32_t> line) { return findSmallest(faces, through, line); });
    // Then all the lines between the same two pieces of cloth together: a belt is cut in two only by two of them. For that much
    // cloth is looked at: after a time in vain it is done once a step.
    m_linesTogether -= std::min(times, m_linesTogether);
    if (!m_inLines.empty() && m_linesTogether == 0) {
        m_line.swap(m_alone);
        m_line.resize(through.size());
        const auto pieces = [&](uint32_t k) {
            const uint32_t one = m_piece[m_pointOf[through[k].a]];
            const uint32_t other = m_piece[m_pointOf[faces[through[k].face][0]]];
            return std::array{std::min(one, other), std::max(one, other)};
        };
        std::ranges::sort(m_inLines, {}, [&](uint32_t k) { return std::tuple{pieces(k), k}; });
        for (std::size_t n = 0; n < m_inLines.size(); ++n) {
            m_line[m_inLines[n]] = n > 0 && pieces(m_inLines[n]) == pieces(m_inLines[n - 1]) ? m_line[m_inLines[n - 1]] : m_inLines[n];
        }
        bool found = false;
        eachLine([&](std::span<const uint32_t> line) {
            const bool one = findSmallerKind(faces, through, line);
            found = found || one;
            return one;
        });
        m_linesTogether = found ? 0 : inAStep;
        m_line.swap(m_alone);
        std::ranges::sort(m_inLines, {}, [&](uint32_t k) { return std::pair{m_line[k], k}; });
    }
    eachLine([&](std::span<const uint32_t> line) {
        goOnToTheEdge(faces, through, line);
        return !m_ends.empty() && findSmallest(faces, through, line);
    });
    for (std::size_t panel = 0; panel < m_panels; ++panel) {
        if (m_wrongIn[panel] == 0.0) {
            comesClear(panel, times);
        } else if (m_wrongIn[panel] < m_leastIn[panel]) {
            m_leastIn[panel] = m_wrongIn[panel];
        } else {
            m_eager[panel] *= std::pow(lessEach, times);
        }
    }
    m_inVain = std::ranges::all_of(m_ways, [](const Way& way) { return way.what == Goes::Unknown; })
                   ? std::min(m_inVain + 1, longInVain + rarest)
                   : 0;
}

void SelfContact::know(const Particles& cloth,
                       std::vector<std::array<uint32_t, 3>> faces,
                       std::vector<std::array<uint32_t, 2>> creased,
                       std::vector<std::array<uint32_t, 2>> shortOfShut) {
    m_faces = std::move(faces);
    m_farAhead.assign(cloth.at.size(), 0.0);  // it goes nowhere yet and has gone nowhere, and may be searched as it is laid
    m_moved.assign(cloth.at.size(), 0.0);
    for (const std::array<uint32_t, 3>& face : m_faces) {
        for (std::size_t k = 0; k < 3; ++k) {
            m_sides.push_back({std::min(face[k], face[(k + 1) % 3]), std::max(face[k], face[(k + 1) % 3])});
        }
    }
    std::ranges::sort(m_sides);
    m_sides.erase(std::ranges::unique(m_sides).begin(), m_sides.end());
    m_sideFaces.assign(m_sides.size(), {none, none});
    for (uint32_t f = 0; f < m_faces.size(); ++f) {
        for (std::size_t k = 0; k < 3; ++k) {
            const std::array<uint32_t, 2> side{std::min(m_faces[f][k], m_faces[f][(k + 1) % 3]),
                                               std::max(m_faces[f][k], m_faces[f][(k + 1) % 3])};
            std::array<uint32_t, 2>& of = m_sideFaces[static_cast<std::size_t>(std::ranges::lower_bound(m_sides, side) - m_sides.begin())];
            (of[0] == none ? of[0] : of[1]) = f;
        }
    }
    // Triangles beside each other with no crease between them are in one layer.
    m_layer.resize(m_faces.size());
    std::ranges::iota(m_layer, uint32_t{0});
    const auto layerOf = [&](uint32_t face) {
        while (m_layer[face] != face) {
            face = m_layer[face] = m_layer[m_layer[face]];
        }
        return face;
    };
    std::ranges::sort(creased);
    for (std::size_t side = 0; side < m_sides.size(); ++side) {
        if (m_sideFaces[side][1] != none && !std::ranges::binary_search(creased, m_sides[side])) {
            m_layer[layerOf(m_sideFaces[side][0])] = layerOf(m_sideFaces[side][1]);
        }
    }
    for (uint32_t face = 0; face < m_layer.size(); ++face) {
        m_layer[face] = layerOf(face);
    }
    m_hasCrease.assign(cloth.heldUp.size(), 0), m_drawsItselfOut.assign(cloth.heldUp.size(), 0);
    for (const std::array<uint32_t, 2>& side : creased) {
        m_hasCrease[cloth.panelOf[side[0]]] = 1;
    }
    m_shortOfShut = std::move(shortOfShut);
    double all = 0.0;
    for (const std::array<uint32_t, 2>& side : m_sides) {
        all += length(cloth.flat[side[1]] - cloth.flat[side[0]]);
    }
    m_facesAt = AtParticles::of(cloth.flat.size(), m_faces);
    m_flatAt.reserve(cloth.flat.size());
    for (const Vec2& spot : cloth.flat) {
        m_flatAt.push_back({spot.x, spot.y, 0.0});
    }
    m_typicalSide = m_sides.empty() ? 0.0 : all / static_cast<double>(m_sides.size());
    // Room for cloth as it is once folded up, asked for now and not while it moves.
    const std::size_t count = cloth.flat.size();
    m_asked.reserve(count);
    m_through.reserve(count), m_wayOut.reserve(count), m_fromAnother.reserve(count), m_untangledAt.reserve(count), m_tangled.reserve(count);
    m_push.reserve(count), m_pushAlone.reserve(count), m_isMoved.reserve(count);
    m_part.reserve(count), m_facing.reserve(m_faces.size()), m_acrossFace.reserve(m_faces.size()), m_lookAtSide.reserve(m_sides.size()),
        m_goneSquared.reserve(count);
    m_together.reserve(8 * count), m_pushed.reserve(8 * count), m_pushedAt.reserve(8 * count), m_pushedInOrder.reserve(8 * count),
        m_ofTangle.reserve(count), m_tangles.reserve(count);
}

namespace {

// Groups are kept as, of each one, another of its group before it, or itself: the first of the group.
uint32_t firstOf(std::vector<uint32_t>& of,
                 uint32_t one) {
    while (of[one] != one) {
        one = of[one] = of[of[one]];
    }
    return one;
}

}  // namespace

void SelfContact::lookAmong(const Particles& cloth,
                            const std::vector<std::array<uint32_t, 2>>& sewn,
                            const std::vector<char>& passedBy,
                            const std::vector<char>& frozen,
                            const std::atomic<bool>* stop) {
    const std::size_t count = cloth.at.size();
    m_searchedAt.clear();  // what is near what is searched for again
    m_wrongParts.know(cloth, m_faces, m_sides, sewn);
    // Of each particle, those sewn to it. Sewn cloth takes part like
    // any other, against all but what it is sewn to: the two are as good as one particle.
    std::vector<uint32_t> group(count);
    std::ranges::iota(group, uint32_t{0});
    const auto groupOf = [&](uint32_t particle) {
        while (group[particle] != particle) {
            particle = group[particle] = group[group[particle]];
        }
        return particle;
    };
    for (const auto& [a, b] : sewn) {
        group[groupOf(a)] = groupOf(b);
    }
    m_sewnPanels.clear();
    for (const auto& [a, b] : sewn) {
        if (cloth.panelOf[a] != cloth.panelOf[b]) {
            m_sewnPanels.push_back({cloth.panelOf[a], cloth.panelOf[b]});
        }
    }
    std::ranges::sort(m_sewnPanels);
    m_sewnPanels.erase(std::ranges::unique(m_sewnPanels).begin(), m_sewnPanels.end());
    m_garmentOf.resize(cloth.heldUp.size());
    std::ranges::iota(m_garmentOf, uint32_t{0});
    for (const std::array<uint32_t, 2>& two : m_sewnPanels) {
        m_garmentOf[firstOf(m_garmentOf, two[0])] = firstOf(m_garmentOf, two[1]);
    }
    for (uint32_t panel = 0; panel < m_garmentOf.size(); ++panel) {
        m_garmentOf[panel] = firstOf(m_garmentOf, panel);
    }
    std::vector<uint32_t> byGroup(count);
    std::ranges::iota(byGroup, uint32_t{0});
    for (uint32_t i = 0; i < count; ++i) {
        group[i] = groupOf(i);
    }
    m_pointOf = group;
    std::ranges::sort(byGroup, {}, [&](uint32_t i) { return group[i]; });
    m_panels = count == 0 ? 0 : *std::ranges::max_element(cloth.panelOf) + 1;
    m_inOneSeam.assign(m_panels * m_panels, InOneSeam::No);
    m_seamsBegin = true;
    std::vector<uint32_t> sewnFirst(count + 1, 0);
    std::vector<uint32_t> sewnTo;
    for (std::size_t from = 0, to = 0; from < count; from = to) {
        while (to < count && group[byGroup[to]] == group[byGroup[from]]) {
            ++to;
        }
        for (std::size_t n = from; n < to; ++n) {
            sewnFirst[byGroup[n] + 1] = static_cast<uint32_t>(to - from - 1);
        }
    }
    std::partial_sum(sewnFirst.begin(), sewnFirst.end(), sewnFirst.begin());
    sewnTo.resize(sewnFirst.back());
    for (std::size_t from = 0, to = 0; from < count; from = to) {
        while (to < count && group[byGroup[to]] == group[byGroup[from]]) {
            ++to;
        }
        for (std::size_t n = from; n < to; ++n) {
            uint32_t next = sewnFirst[byGroup[n]];
            for (std::size_t m = from; m < to; ++m) {
                if (m != n) {
                    sewnTo[next++] = byGroup[m];
                }
            }
        }
    }
    // How far, along the sides of each panel, each other one is sewn to it together with a third.
    std::vector<double> alongWithAThird(m_panels * m_panels, 0.0);
    std::vector<uint32_t> others;
    for (const std::array<uint32_t, 2>& side : m_sides) {
        const auto sewnAt = [&](uint32_t particle) {
            return std::span(sewnTo).subspan(sewnFirst[particle], sewnFirst[particle + 1] - sewnFirst[particle]);
        };
        const uint32_t its = cloth.panelOf[side[0]];
        others.clear();
        for (const uint32_t i : sewnAt(side[0])) {
            const uint32_t panel = cloth.panelOf[i];
            if (panel != its && std::ranges::find(others, panel) == others.end() &&
                std::ranges::any_of(sewnAt(side[1]), [&](uint32_t j) { return cloth.panelOf[j] == panel; })) {
                others.push_back(panel);
            }
        }
        if (others.size() < 2) {
            continue;
        }
        for (const uint32_t other : others) {
            alongWithAThird[its * m_panels + other] += length(cloth.flat[side[1]] - cloth.flat[side[0]]);
        }
    }
    for (uint32_t one = 0; one < m_panels; ++one) {
        for (uint32_t other = 0; other < m_panels; ++other) {
            if (std::min(alongWithAThird[one * m_panels + other], alongWithAThird[other * m_panels + one]) >= oneSeamFrom) {
                m_inOneSeam[one * m_panels + other] = InOneSeam::Clear;
            }
        }
    }
    // A particle's neighbours in its panel are most of what is near it, and are passed by while the cloth lies flat between
    // them: in a heap it folds, and one goes through the other. Those of what it is sewn to are always passed by, as
    // no pattern says how near the two may come. Nor are those across the end of a crease that stops inside its panel, unless it is
    // pressed shut: that lays the cloth beyond its triangles on itself. But a panel stitched to itself away from its edges, as a
    // pleat is, lies in layers there: what is beside the stitch in the one is kept off the other.
    std::vector<char> atEdge(count, 0);
    for (std::size_t side = 0; side < m_sides.size(); ++side) {
        if (m_sideFaces[side][1] == none) {
            atEdge[m_sides[side][0]] = atEdge[m_sides[side][1]] = 1;
        }
    }
    Nearby made(m_faces, m_sides,
                InPattern{cloth.flat, cloth.panelOf, nextDoor * m_typicalSide, sewnFirst, sewnTo, true, m_shortOfShut, m_layer, atEdge},
                passedBy, frozen, stop);
    if (stop && *stop) {
        return;
    }
    if (m_nearby) {
        made.useListsOf(*m_nearby);
    }
    m_nearby = std::move(made);
}

void SelfContact::goOnAsItWent(const std::vector<StoppedParticle>& stopped,
                               std::span<const std::optional<uint32_t>> goesWith) {
    m_stoppedIn.assign(1, stopped);
    m_noWalls.assign(goesWith.size(), 0);
    m_groupOf.resize(goesWith.size());
    for (uint32_t panel = 0; panel < goesWith.size(); ++panel) {
        m_noWalls[panel] = goesWith[panel] ? 1 : 0, m_groupOf[panel] = goesWith[panel].value_or(panel);
    }
}

bool SelfContact::isOld(const Particles& cloth,
                        double touching,
                        double seconds) {
    const std::size_t count = cloth.at.size();
    // Cloth goes on as fast as it goes: what it could meet on its way is looked for ahead of it. Kept near where it is, it
    // would fall and slide no faster than its room lets it, however hard it is pulled. That is what cloth held up for its
    // seams does: they pull harder than anything real, and what starts through other cloth needs the time to come out.
    m_ahead.resize(count);
    m_farAhead.resize(count);
    m_moved.assign(count, 0.0);
    m_mostMoved = 0.0;
    const bool searched = m_searchedAt.size() == count;
    // What all of the particles moved together is not counted: that brings none nearer to another.
    Vec3 together{};
    for (std::size_t i = 0; searched && i < count; ++i) {
        together = together + (cloth.at[i] - m_searchedAt[i]);
    }
    together = together * (1.0 / static_cast<double>(std::max<std::size_t>(count, 1)));
    inStretches(count, [&](std::size_t from, std::size_t to, std::size_t) {
        for (std::size_t i = from; i < to; ++i) {
            m_ahead[i] = cloth.lightnessOf(i) == 0.0 || cloth.heldUp[cloth.panelOf[i]] != 0 ? Vec3{} : cloth.speed[i] * seconds;
            m_farAhead[i] = length(m_ahead[i]);
            if (searched) {
                m_moved[i] = length(cloth.at[i] - m_searchedAt[i] - together);
            }
        }
    });
    if (std::ranges::any_of(m_stoppedIn, [](const auto& stopped) { return !stopped.empty(); })) {
        goOnWithCloth(cloth, seconds);
    }
    m_seconds = seconds;
    goOnTogether(cloth, m_noWalls, std::numeric_limits<double>::infinity());
    m_goodFor = std::numeric_limits<double>::infinity();
    if (!searched) {
        return true;
    }
    for (const double moved : m_moved) {
        m_mostMoved = std::max(m_mostMoved, moved);
    }
    // Two that the search did not list may come to touch before it is looked at again: each of them has gone, and goes on,
    // further than its half of what the search looked beyond that.
    m_goodFor = (m_searchedWithin - touching - nearlyTouching) / 2.0;
    for (std::size_t i = 0; i < count; ++i) {
        if (m_moved[i] + m_farAhead[i] > m_goodFor + m_further[i]) {
            return true;
        }
    }
    return false;
}

// What its room stopped goes the way it was asked to, as fast as the cloth beside it goes that way. By the speed it has left
// it would seem to stand, get no room along its way, and stay behind while the cloth round it is drawn on. Where the cloth
// beside it stands, so does it: let go as far as anything there moves, its own trembling would keep it trembling for good.
void SelfContact::goOnWithCloth(const Particles& cloth,
                                double seconds) {
    eachList(m_stoppedIn, [&](std::size_t stretch) {
        for (const auto& [i, asked] : m_stoppedIn[stretch]) {
            const double far = length(asked);
            if (far <= 0.0 || cloth.lightnessOf(i) == 0.0 || cloth.heldUp[cloth.panelOf[i]] != 0) {
                continue;
            }
            Vec3 speeds{};  // of the other corners of its triangles, added up
            double many = 0.0;
            for (const uint32_t face : facesAt(i)) {
                const std::array<uint32_t, 3>& t = m_faces[face];
                const std::size_t k = t[0] == i ? 0 : t[1] == i ? 1 : 2;
                speeds = speeds + cloth.speed[t[(k + 1) % 3]] + cloth.speed[t[(k + 2) % 3]], many += 2.0;
            }
            const Vec3 way = asked * (1.0 / far);
            const double goes = std::min(far, dot(speeds, way) * seconds / std::max(many, 1.0));
            if (goes > m_farAhead[i]) {
                m_ahead[i] = way * goes, m_farAhead[i] = goes;
            }
        }
    });
}

// Panels that go through cloth have no walls, only a ball round each particle. All that were together at that when room was
// last measured carry their balls along the same way, as fast as they go in all, so that they fall and are drawn as other
// cloth is, and against each other move no further than the balls let them.
// Not further than any of them was looked round for, by `more`; else they stay where they are, for now.
void SelfContact::goOnTogether(const Particles& cloth,
                               std::span<const char> which,
                               double more) {
    if (std::ranges::find(which, 1) == which.end()) {
        return;
    }
    m_groups.assign(which.size(), Group{});
    for (std::size_t i = 0; i < cloth.at.size(); ++i) {
        const uint32_t panel = cloth.panelOf[i];
        if (which[panel] == 0) {
            continue;
        }
        Group& group = m_groups[m_groupOf[panel]];
        group.least = std::min(group.least, m_farAhead[i]);
        const double lightness = cloth.lightnessOf(i);
        if (lightness == 0.0 || cloth.heldUp[panel] != 0) {
            group.stands = true;
        } else {
            group.moving = group.moving + cloth.speed[i] * (1.0 / lightness), group.heavy += 1.0 / lightness;
        }
    }
    for (Group& group : m_groups) {
        group.moving = group.stands || group.heavy <= 0.0 ? Vec3{} : group.moving * (m_seconds / group.heavy);
        if (length(group.moving) > group.least + more) {
            group.moving = {};
        }
    }
    for (std::size_t i = 0; i < cloth.at.size(); ++i) {
        const uint32_t panel = cloth.panelOf[i];
        if (which[panel] != 0) {
            m_ahead[i] = m_groups[m_groupOf[panel]].moving, m_farAhead[i] = length(m_ahead[i]);
        }
    }
}

// What moves fast is looked round further, so that the search is good for as long: as far as it may go until its room is
// measured again, and then as far as it goes beside the rest, however it is held. Cloth held up for its seams gets no room
// along its way, but is drawn to them as fast as any. Cloth that falls together stays as near each other as it is.
// Speed does not tell of a particle that is thrown to and fro, wedged between a seam and the body: it stands where it turns.
// So what went further than it was looked round for is looked round for more than that, and less and less at each search after
// that. A few such particles in a garment had all of its cloth searched several times a step.
void SelfContact::enclose(const Particles& cloth,
                          std::span<const double> further) {
    const std::size_t count = cloth.at.size();
    Vec3 together{};
    for (const Vec3& speed : cloth.speed) {
        together = together + speed;
    }
    together = together * (1.0 / static_cast<double>(std::max<std::size_t>(count, 1)));
    m_further.resize(count);
    if (further.size() == count) {
        std::ranges::copy(further, m_further.begin());
    } else {
        inStretches(count, [&](std::size_t from, std::size_t to, std::size_t) {
            for (std::size_t i = from; i < to; ++i) {
                const double byItsSpeed = m_farAhead[i] + goodForTimes * m_seconds * length(cloth.speed[i] - together);
                const double itWent = std::max(stillFurther * m_further[i], moreThanItWent * (m_moved[i] + m_farAhead[i] - m_goodFor));
                m_further[i] = itWent > likeItsSpeed * byItsSpeed ? itWent : byItsSpeed;
            }
        });
    }
    if (m_nearby) {
        m_nearby->enclose(cloth.at, m_further);
    }
}

void SelfContact::find(const Particles& cloth,
                       double reach,
                       double touching) {
    const double mayTouch = touching + nearlyTouching;
    // The search is made again before anything has moved further than that (isOld()).
    m_movesListed = std::min(movesLittle, (reach - mayTouch) / 2.0);
    if (!m_nearby) {
        return;
    }
    // Of cloth with sides as long as the search looks far there are few pairs, and to ask for some later costs more than to list
    // all. So it does for sides somewhat shorter where much of the cloth is fast: it went further than that since the last search.
    constexpr double somewhatShorter = 0.6;
    constexpr double much = 0.2;
    constexpr double far = 0.15;
    const auto wentFar = static_cast<double>(std::ranges::count_if(m_moved, [&](double moved) { return moved > far; }));
    const bool isFast = wentFar > much * static_cast<double>(m_moved.size());
    if (m_movesListed < movesLittle || m_typicalSide > (isFast ? somewhatShorter * reach : reach)) {
        m_nearby->find(cloth.at, reach);
    } else {
        m_nearby->find(cloth.at, reach, mayTouch + 2.0 * m_movesListed, 2.0 * m_movesListed + 1e-6);
    }
}

void SelfContact::list(const Particles& cloth,
                       double reach) {
    m_nearestAt.assign(cloth.at.size(), std::numeric_limits<double>::infinity());
    m_besideLayer.assign(cloth.at.size(), 0);
    // In a panel that lies flat no corners of two that are near are further apart than the two and their sides are.
    constexpr double acrossTwo = 4.0;  // times the typical side: two sides of a triangle, or as many of one pulled long
    m_nearOf.resize(cloth.heldUp.size());
    std::ranges::iota(m_nearOf, uint32_t{0});
    for (const std::array<uint32_t, 2>& two : m_sewnPanels) {
        m_nearOf[firstOf(m_nearOf, two[0])] = firstOf(m_nearOf, two[1]);
    }
    if (m_nearby) {
        m_nearby->putInOrder();
    }
    const std::span<const Touch> listed = pairs();
    m_folded.ready(2 * threadsToUse(), 4 * cloth.at.size());
    inStretches(listed.size(), [&](std::size_t from, std::size_t to, std::size_t stretch) {
        Finds<uint32_t>::Into folded(m_folded, stretch);
        for (std::size_t n = from; n < to; ++n) {
            const Touch& touch = listed[n];
            // Neighbours limit how far a particle may go only once they may touch (measureRoom): a fold's two sides are near
            // each other all the time, and would hold each other back.
            if (touch.neighbours) {
                if (touch.sides) {
                    folded.push_back(static_cast<uint32_t>(n));
                }
                continue;
            }
            for (const uint32_t particle : touch.who) {
                const std::atomic_ref nearest(m_nearestAt[particle]);
                for (double was = nearest.load(std::memory_order_relaxed);
                     touch.apart < was && !nearest.compare_exchange_weak(was, touch.apart, std::memory_order_relaxed);) {
                }
            }
        }
    });
    const auto join = [&](uint32_t one, uint32_t other) { m_nearOf[firstOf(m_nearOf, other)] = firstOf(m_nearOf, one); };
    emptied(m_nearPanels, 1024);
    inStretches(listed.size(), [&](std::size_t from, std::size_t to, std::size_t stretch) {
        std::vector<std::array<uint32_t, 2>>& found = m_nearPanels[stretch];
        for (const Touch& touch : listed.subspan(from, to - from)) {
            const std::array<uint32_t, 2> two{cloth.panelOf[touch.who[0]], cloth.panelOf[touch.who[3]]};
            if (two[0] == two[1] &&
                !(length(cloth.flat[touch.who[0]] - cloth.flat[touch.who[3]]) > touch.apart + acrossTwo * m_typicalSide)) {
                continue;
            }
            if (two[0] != two[1] && (found.empty() || found.back() != two)) {
                found.push_back(two);
            }
            const Beside how = m_garmentOf[two[0]] == m_garmentOf[two[1]] ? Beside::ItsGarment : Beside::Another;
            for (const uint32_t particle :
                 touch.who) {  // written only where it says something new: each write takes the memory from the other cores
                if (const std::atomic_ref beside(m_besideLayer[particle]);
                    (beside.load(std::memory_order_relaxed) & static_cast<std::uint8_t>(how)) == 0) {
                    beside.fetch_or(static_cast<std::uint8_t>(how), std::memory_order_relaxed);
                }
            }
        }
    });
    for (const std::array<uint32_t, 2>& two : std::views::join(m_nearPanels)) {
        join(two[0], two[1]);
    }
    if (m_nearby && !m_nearby->listsAll()) {
        for (uint32_t panel = 0; panel < m_nearOf.size(); ++panel) {
            m_nearOf[panel] = firstOf(m_nearOf, panel);
        }
        if (std::ranges::any_of(m_nearOf, [&](uint32_t group) { return group != m_nearOf[0]; })) {
            m_joinedOf.resize(cloth.at.size());
            for (std::size_t i = 0; i < cloth.at.size(); ++i) {
                m_joinedOf[i] = m_nearOf[cloth.panelOf[i]];
            }
            const Finds<std::array<uint32_t, 2>>& found = m_nearby->joined(cloth.at, m_joinedOf);
            for (std::size_t run = 0; run < found.size(); ++run) {
                for (const auto& [one, other] : found[run]) {
                    join(one, other);
                }
            }
        }
    }
    for (uint32_t panel = 0; panel < m_nearOf.size(); ++panel) {
        m_nearOf[panel] = firstOf(m_nearOf, panel);
    }
    m_searchedAt = cloth.at;
    m_moved.assign(cloth.at.size(), 0.0);
    m_mostMoved = 0.0;
    m_searchedWithin = reach;
    m_untangledAt.clear();  // the pairs it lists anew are looked through
}

double SelfContact::atLeastApart(const Touch& touch) const {
    const double one = m_moved[touch.who[0]];
    const double between = m_moved[touch.who[1]];
    const double other = std::max(m_moved[touch.who[2]], m_moved[touch.who[3]]);
    return touch.apart - (touch.sides ? std::max(one, between) + other : one + std::max(between, other));
}

// Cloth that goes through cloth is moved back out, a little each time: wherever a side of one triangle goes
// through another triangle, the side is moved one way and the triangle the other, the way that makes the
// line along which the two pieces of cloth cross shorter. That line ends where it has no length left: the
// cloth is out. Which pieces cross is looked for among the sides the search found near each other.
const std::array<uint32_t, 2>& SelfContact::facesOf(uint32_t a,
                                                    uint32_t b) const {
    const std::array<uint32_t, 2> side{std::min(a, b), std::max(a, b)};
    return m_sideFaces[static_cast<std::size_t>(std::ranges::lower_bound(m_sides, side) - m_sides.begin())];
}
// Where the side goes through the triangle, if it does.
std::optional<Vec3> SelfContact::goesThrough(const Particles& cloth,
                                             uint32_t a,
                                             uint32_t b,
                                             uint32_t face) const {
    const std::array<uint32_t, 3>& t = m_faces[face];
    // Most sides are on one side of the triangle, which is asked first.
    const Vec3 p0 = cloth.at[t[0]];
    const Vec3 facing = m_facing[face];
    const double above = dot(cloth.at[a] - p0, facing);
    const double under = dot(cloth.at[b] - p0, facing);
    if (above * under >= 0.0) {
        return std::nullopt;
    }
    // A side that begins at a corner of the triangle meets it there and nowhere else. Two particles sewn to each other are one
    // such point: they are in one place but for the last digits, which would say by chance that the one goes through the other.
    if (std::ranges::any_of(t, [&](uint32_t corner) { return m_pointOf[corner] == m_pointOf[a] || m_pointOf[corner] == m_pointOf[b]; })) {
        return std::nullopt;
    }
    const Vec3 p1 = cloth.at[t[1]];
    const Vec3 p2 = cloth.at[t[2]];
    const Vec3 point = cloth.at[a] + (cloth.at[b] - cloth.at[a]) * (above / (above - under));
    if (dot(cross(p1 - p0, point - p0), facing) < 0.0 || dot(cross(p2 - p1, point - p1), facing) < 0.0 ||
        dot(cross(p0 - p2, point - p2), facing) < 0.0) {
        return std::nullopt;
    }
    return point;
}
void SelfContact::findCrossings(const Particles& cloth) {
    const std::size_t count = cloth.at.size();
    // Cloth goes through cloth only where it moved: it looks at a particle again once it has gone half its
    // room since it last looked at it, or once the search listed pairs anew, and every time while cloth goes through
    // cloth there or its seams are drawn shut. Cloth at rest is seldom looked through.
    const bool everywhere = m_untangledAt.size() != count || m_room.size() != count || m_tangled.size() != count;
    bool lookThrough = everywhere;
    m_lookAt.assign(count, 1);
    if (!everywhere) {
        const auto twice = [&](std::size_t i) { return 4.0 * dot(cloth.at[i] - m_untangledAt[i], cloth.at[i] - m_untangledAt[i]); };
        workOutRoom([&](std::size_t i) {
            return m_tangled[i] == 0 && !cloth.isSewn(i) && std::isfinite(m_room[i]) && twice(i) > m_room[i] * m_room[i];
        });
        inStretches(count, [&](std::size_t from, std::size_t to, std::size_t) {
            for (std::size_t i = from; i < to; ++i) {
                m_lookAt[i] = m_tangled[i] != 0 || cloth.isSewn(i) || !std::isfinite(m_room[i]) || twice(i) > m_room[i] * m_room[i] ? 1 : 0;
            }
        });
        lookThrough = std::ranges::contains(m_lookAt, char{1});
    }
    m_lookedThrough = lookThrough;
    if (!lookThrough) {
        return;
    }
    m_tangled.assign(count, 0);
    m_through.clear();
    const bool began = std::exchange(m_seamsBegin, false);
    if (!m_nearby) {
        return;
    }
    m_facing.resize(m_faces.size());
    inStretches(m_faces.size(), [&](std::size_t from, std::size_t to, std::size_t) {
        for (std::size_t f = from; f < to; ++f) {
            m_facing[f] = cross(cloth.at[m_faces[f][1]] - cloth.at[m_faces[f][0]], cloth.at[m_faces[f][2]] - cloth.at[m_faces[f][0]]);
        }
    });
    // A side is looked at with the triangles it is a side of, so if any of their particles is.
    m_lookAtSide.assign(m_sides.size(), everywhere ? 1 : 0);
    if (!everywhere) {
        inStretches(m_sides.size(), [&](std::size_t from, std::size_t to, std::size_t) {
            for (std::size_t side = from; side < to; ++side) {
                for (const uint32_t face : m_sideFaces[side]) {
                    if (face != none && (m_lookAt[m_faces[face][0]] || m_lookAt[m_faces[face][1]] || m_lookAt[m_faces[face][2]])) {
                        m_lookAtSide[side] = 1;
                    }
                }
            }
        });
    }
    const std::span<const Touch> near = pairs();
    const std::size_t parts = 2 * threadsToUse();
    m_throughIn.ready(parts, m_sides.size());
    // Where a side of one goes through a triangle of the other is looked for at the triangles they are sides of.
    const auto lookAtPair = [&](const Touch& pair, Finds<Through>::Into& found) {
        if (m_lookAtSide[pair.which[0]] == 0 && m_lookAtSide[pair.which[1]] == 0) {
            return;
        }
        const std::array<uint32_t, 4>& who = pair.who;
        for (const uint32_t face : m_sideFaces[pair.which[1]]) {
            if (face != none && goesThrough(cloth, who[0], who[1], face)) {
                found.push_back({who[0], who[1], face});
            }
        }
        for (const uint32_t face : m_sideFaces[pair.which[0]]) {
            if (face != none && goesThrough(cloth, who[2], who[3], face)) {
                found.push_back({who[2], who[3], face});
            }
        }
    };
    if (m_nearby->listsAll()) {
        const auto firstSides =
            static_cast<std::size_t>(std::ranges::partition_point(near, [](const Touch& touch) { return !touch.sides; }) - near.begin());
        // Shared out as if all the pairs were looked at: most of the work is in these.
        const std::span<const Touch> sides = near.subspan(firstSides);
        inStretches(near.size(), [&](std::size_t from, std::size_t to, std::size_t stretch) {
            Finds<Through>::Into found(m_throughIn, stretch);
            const auto placeOf = [&](std::size_t n) { return sides.size() * n / std::max<std::size_t>(near.size(), 1); };
            for (const Touch& pair : sides.subspan(placeOf(from), placeOf(to) - placeOf(from))) {
                lookAtPair(pair, found);
            }
        });
    } else {
        // With the fewer pairs that are listed for cloth that moves little, only the folded neighbours are all among them.
        spread(
            std::min(parts, m_folded.size()),
            [&](std::size_t part) {
                Finds<Through>::Into found(m_throughIn, part);
                for (std::size_t run = part; run < m_folded.size(); run += parts) {
                    for (const uint32_t n : m_folded[run]) {
                        lookAtPair(near[n], found);
                    }
                }
            },
            WhenBusy::WorkAlone);
        // Each side with each triangle it may go through by now. They count where the search has the side and one of the triangle's
        // as a pair, and one of these two is looked at.
        const Finds<Nearby::Pierce>& still = m_nearby->mayPierce();
        const Finds<Nearby::Pierce>& moved = m_nearby->movedMayPierce(m_moved, m_movesListed);
        const std::size_t lists = still.size() + moved.size();
        spread(
            parts,
            [&](std::size_t part) {
                Finds<Through>::Into found(m_throughIn, part);
                for (std::size_t list = part; list < lists; list += parts) {
                    for (const auto& [side, face] : list < still.size() ? still[list] : moved[list - still.size()]) {
                        const std::array<uint32_t, 3>& around = m_nearby->sidesOf(face);
                        const auto isLookedAt = [&](uint32_t other) {
                            return other != none && (m_lookAtSide[side] != 0 || m_lookAtSide[other] != 0);
                        };
                        if (std::ranges::none_of(around, isLookedAt)) {
                            continue;
                        }
                        const auto [a, b] = m_sides[side];
                        if (!goesThrough(cloth, a, b, face)) {
                            continue;
                        }
                        if (std::ranges::any_of(
                                around, [&](uint32_t other) { return isLookedAt(other) && m_nearby->isPair(m_searchedAt, side, other); })) {
                            found.push_back({a, b, face});
                        }
                    }
                }
            },
            WhenBusy::WorkAlone);
    }
    for (std::size_t run = 0; run < m_throughIn.size(); ++run) {
        m_through.insert(m_through.end(), m_throughIn[run].begin(), m_throughIn[run].end());
    }
    const auto key = [](const Through& one) { return std::array<uint32_t, 3>{one.a, one.b, one.face}; };
    std::ranges::sort(m_through, {}, key);
    m_through.erase(std::ranges::unique(m_through, {}, key).begin(), m_through.end());
    if (!began) {
        return;
    }
    for (const Through& one : m_through) {
        const uint32_t its = cloth.panelOf[one.a];
        const uint32_t theirs = cloth.panelOf[m_faces[one.face][0]];
        if (m_inOneSeam[its * m_panels + theirs] != InOneSeam::No) {
            m_inOneSeam[its * m_panels + theirs] = m_inOneSeam[theirs * m_panels + its] = InOneSeam::Crossed;
        }
    }
}

void SelfContact::sewAnew() {
    std::ranges::replace(m_inOneSeam, InOneSeam::Crossed, InOneSeam::Clear);
    m_seamsBegin = true;
}

void SelfContact::moveOut(Particles& cloth,
                          const DistanceField* body,
                          double offBody) {
    if (!std::exchange(m_lookedThrough, false)) {
        return;
    }
    m_untangledAt.resize(cloth.at.size());
    for (std::size_t i = 0; i < cloth.at.size(); ++i) {
        if (m_lookAt[i] != 0) {
            m_untangledAt[i] = cloth.at[i];
        }
    }
    if (m_through.empty()) {
        for (Tried& of : m_tried) {
            of.eagerness = std::min(1.0, of.eagerness * eagerAgain), of.fewest = 0;
        }
        m_ofTangle.clear(), m_wrongParts.nothingIsThrough();
        std::ranges::fill(m_drawsItselfOut, 0);
        m_inVain = 0, cloth.pushedInVain = false;
        return;
    }
    // The way out is guessed from each crossing alone: it leads cloth out, but it also holds cloth that lies crumpled through
    // other cloth as it is, and moved against what holds it, a seam or cloth pressed on it, that would never rest. So cloth is
    // moved less each time that does not leave fewer crossings than ever, also when it is pressed through again each time it
    // is out, and left alone in the end. While seams are drawn shut and after a hand lets go all this is forgotten.
    // Two panels are given longer: sheets that lie through each other are moved for a second or two before the next crossing is
    // gone, and left alone sooner they crumple through each other more and more. Of one garment they are given less: a seam may
    // hold the one in the other, and moved against it they would shake. A panel crumpled through itself is given none: that is
    // what the push holds as it is.
    if (std::ranges::any_of(cloth.beingSewn, [](uint8_t one) { return one != 0; })) {
        tryAgain();
    } else {
        ++m_inVain, m_wrongParts.find(cloth, m_faces, m_sides, m_sideFaces, m_through);
    }
    cloth.pushedInVain = m_inVain > givesUp;
    const auto apart = [&](const Through& one) { return cloth.panelOf[one.a] != cloth.panelOf[m_faces[one.face][0]]; };
    std::array<uint32_t, 2> guessed{};
    bool ofOneGarment = false;
    for (const Through& one : m_through) {
        if (cloth.wornOver(one.a, m_faces[one.face][0]) != 0) {
            continue;
        }
        ++guessed[static_cast<std::size_t>(apart(one))];
        ofOneGarment =
            ofOneGarment || (apart(one) && m_garmentOf[cloth.panelOf[one.a]] == m_garmentOf[cloth.panelOf[m_faces[one.face][0]]]);
    }
    for (const bool two : {false, true}) {
        Tried& of = m_tried[static_cast<std::size_t>(two)];
        if (guessed[static_cast<std::size_t>(two)] < of.fewest) {
            of.fewest = guessed[static_cast<std::size_t>(two)], of.inVain = 0;
        } else if (guessed[static_cast<std::size_t>(two)] > 0 && ++of.inVain > (!two ? 0 : ofOneGarment ? patientIfSewn : patient)) {
            of.eagerness *= cloth.held ? eagerInHand : lessEager;
        }
    }
    m_fromAnother.assign(cloth.at.size(), 0);
    m_goesFar.assign(cloth.at.size(), 0.0);
    constexpr char comesOut = 2;  // on the wrong side, where both garments can give
    m_wayOut.assign(cloth.at.size(), {});
    for (const Through& one : m_through) {
        const std::array<uint32_t, 3>& t = m_faces[one.face];
        // What a hand leads through other cloth is not moved back out while it is held.
        if (!cloth.led.empty() && (cloth.led[one.a] || cloth.led[one.b] || cloth.led[t[0]] || cloth.led[t[1]] || cloth.led[t[2]])) {
            continue;
        }
        if (apart(one)) {
            for (const uint32_t particle : {one.a, one.b, t[0], t[1], t[2]}) {
                m_fromAnother[particle] = 1;
            }
        }
        const Vec3 facing = normalized(cross(cloth.at[t[1]] - cloth.at[t[0]], cloth.at[t[2]] - cloth.at[t[0]]));
        const int way = cloth.wornOver(one.a, t[0]);
        // Known, but against cloth that stands still: what holds the other there, as a pin, may hold it for good.
        const bool bothGive = cloth.lightness[one.a] + cloth.lightness[one.b] > 0.0 &&
                              cloth.lightness[t[0]] + cloth.lightness[t[1]] + cloth.lightness[t[2]] > 0.0;
        if (way != 0) {
            // Of two garments it is known which is outside: there is one way out, and what else they touch keeps them still.
            for (const uint32_t particle : {one.a, one.b, t[0], t[1], t[2]}) {
                cloth.wrongSide[particle] = std::max<char>(cloth.wrongSide[particle], bothGive ? comesOut : 1);
            }
            const Vec3 out = facing * cloth.facesOut[cloth.panelOf[t[0]]];
            // Facing each other, as a sleeve and the side beside it, each is in front of the other: that says nothing.
            if (dot(normalized(cloth.out[one.a] + cloth.out[one.b]), out) > facesOneWay) {
                const Vec3 by = out * way;
                m_wayOut[one.a] = m_wayOut[one.a] + by, m_wayOut[one.b] = m_wayOut[one.b] + by;
                for (const uint32_t corner : t) {
                    m_wayOut[corner] = m_wayOut[corner] - by;
                }
                continue;
            }
        } else {
            for (const uint32_t particle : {one.a, one.b, t[0], t[1], t[2]}) {
                m_tangled[particle] = 1;
            }
        }
        const Vec3 point = *goesThrough(cloth, one.a, one.b, one.face);
        if (const std::span<const WrongParts::Way> ways = m_wrongParts.ways();
            !ways.empty() && ways[static_cast<std::size_t>(&one - m_through.data())].what != WrongParts::Goes::Unknown) {
            const auto [what, towards, eager] = ways[static_cast<std::size_t>(&one - m_through.data())];
            Vec3 across = facing;
            if (what == WrongParts::Goes::FacePastSide) {
                across = {};
                for (const uint32_t f : facesOf(one.a, one.b)) {
                    if (f != none) {
                        across = across + cross(cloth.at[m_faces[f][1]] - cloth.at[m_faces[f][0]],
                                                cloth.at[m_faces[f][2]] - cloth.at[m_faces[f][0]]);
                    }
                }
                across = normalized(across);
            }
            const Vec3 by = across * ((dot(cloth.at[towards] - point, across) > 0.0 ? 2.0 : -2.0) *
                                      (what == WrongParts::Goes::FacePastSide ? -1.0 : 1.0));
            for (const uint32_t i : {one.a, one.b}) {
                m_wayOut[i] = m_wayOut[i] + by, m_goesFar[i] = std::max(m_goesFar[i], eager);
            }
            for (const uint32_t i : t) {
                m_wayOut[i] = m_wayOut[i] - by, m_goesFar[i] = std::max(m_goesFar[i], eager);
            }
            continue;
        }
        const Vec3 along = cloth.at[one.b] - cloth.at[one.a];
        const double across = dot(along, facing);
        // The crossing line leaves this point into each triangle the side is a side of: moving the point
        // that way shortens it. The side moves the point along the pierced triangle as it moves itself.
        Vec3 shorter{};
        for (const uint32_t other : facesOf(one.a, one.b)) {
            if (other == none) {
                continue;
            }
            const std::array<uint32_t, 3>& o = m_faces[other];
            Vec3 line = cross(facing, cross(cloth.at[o[1]] - cloth.at[o[0]], cloth.at[o[2]] - cloth.at[o[0]]));
            const double flat = length(line);
            if (flat < 1e-12) {
                continue;
            }
            line = line * (1.0 / flat);
            const uint32_t far = o[0] != one.a && o[0] != one.b ? o[0] : o[1] != one.a && o[1] != one.b ? o[1] : o[2];
            if (dot(line, cloth.at[far] - point) < 0.0) {
                line = line * -1.0;
            }
            shorter = shorter + line;
            if (std::abs(across) > 1e-3 * length(along)) {
                shorter = shorter - facing * (dot(along, line) / across);
            }
        }
        const double much = length(shorter);
        if (much < 1e-9) {
            continue;
        }
        // No further than out: where the side's nearer end is back at the plane, or the point at the triangle's border.
        double out = std::min(std::abs(dot(cloth.at[one.a] - point, facing)), std::abs(dot(cloth.at[one.b] - point, facing)));
        for (std::size_t k = 0; k < 3; ++k) {
            const Vec3 border = cloth.at[t[(k + 1) % 3]] - cloth.at[t[k]];
            out = std::min(out, length(cross(border, point - cloth.at[t[k]])) / std::max(length(border), 1e-9));
        }
        shorter =
            shorter *
            (std::min(1.0, (out / m_typicalSide + justOut) /
                               (outAtATime * (way != 0 && bothGive ? 1.0 : m_tried[static_cast<std::size_t>(apart(one))].eagerness))) /
             much);
        m_wayOut[one.a] = m_wayOut[one.a] + shorter;
        m_wayOut[one.b] = m_wayOut[one.b] + shorter;
        for (const uint32_t corner : t) {
            m_wayOut[corner] = m_wayOut[corner] - shorter;
        }
    }
    m_push.assign(cloth.at.size(), {});
    for (std::size_t i = 0; i < cloth.at.size(); ++i) {
        if (cloth.lightness[i] == 0.0) {
            continue;
        }
        const double asked = length(m_wayOut[i]);
        if (asked <= 1e-9) {
            continue;
        }
        const double most = outAtATime * m_typicalSide * m_tried[static_cast<std::size_t>(m_fromAnother[i] != 0)].eagerness;
        // Between two garments the way out is known, not guessed from the crossing alone: that cloth is moved further each
        // time, and does not tire where both can give: what holds it there is only cloth drawn tight, as a jacket's is over a
        // shoulder.
        constexpr double whereKnown = 6.0;
        const char wrong = cloth.wrongSide.empty() ? char{0} : cloth.wrongSide[i];
        const double far = m_goesFar[i] > 0.0  ? knownPart * outAtATime * m_typicalSide * m_goesFar[i]
                           : wrong == 0        ? most
                           : wrong == comesOut ? whereKnown * outAtATime * m_typicalSide
                                               : whereKnown * most;
        const double by = far * std::min(asked, 1.0);
        if (by >= leastMoved) {
            m_push[i] = m_wayOut[i] * (by / asked);
        }
    }
    moveLayersTogether(cloth);
    for (std::size_t i = 0; i < cloth.at.size(); ++i) {
        if (dot(m_push[i], m_push[i]) == 0.0) {
            continue;
        }
        // Not into the body, which would push it out again, and through the cloth it was just moved out of.
        if (body) {
            const Contact there = body->contact(cloth.at[i] + m_push[i]);
            m_push[i] =
                m_push[i] + there.outward * std::clamp(offBody - there.distance, 0.0, std::max(0.0, -dot(m_push[i], there.outward)));
        }
        cloth.at[i] = cloth.at[i] + m_push[i];
        m_moved[i] += length(m_push[i]);
    }
    findTangles(cloth);
}

// Cloth is moved out a few millimetres at once, each particle its own way. By that the two sides of a folded seam, and other
// layers of one garment that lie nearer than they are moved, went through each other. They are moved out together there.
void SelfContact::moveLayersTogether(const Particles& cloth) {
    const auto isMoved = [&](uint32_t i) { return dot(m_push[i], m_push[i]) > 0.0; };
    m_isMoved.assign(m_push.size(), 0);
    bool any = false;
    for (uint32_t i = 0; i < m_push.size(); ++i) {
        if (isMoved(i)) {
            m_isMoved[i] = 1, any = true;
        }
    }
    if (!any) {
        return;
    }
    // What lies right beside a seam is in no pair with what is across it. Where the seam is folded the two go by the mean.
    if (m_nearby) {
        const double folded = m_typicalSide;  // nearer than that across the seam; flat, they lie two sides apart
        m_pushAlone = m_push;
        const auto goByTheMean = [&](uint32_t i) {
            if (cloth.lightness[i] <= 0.0 || m_tangled[i] != 0) {
                return;  // the two sides through each other go apart
            }
            Vec3 all = m_pushAlone[i];
            std::size_t many = 1;
            for (const uint32_t other : m_nearby->besideBySeam(i)) {
                if (other != i && length(cloth.at[i] - cloth.at[other]) < folded) {
                    all = all + m_pushAlone[other], ++many;
                }
            }
            if (many > 1) {
                m_push[i] = all * (1.0 / static_cast<double>(many));
            }
        };
        // Few are moved: only those, and what is beside them across a seam, which has them beside it too.
        for (uint32_t i = 0; i < m_push.size(); ++i) {
            if (dot(m_pushAlone[i], m_pushAlone[i]) == 0.0) {
                continue;
            }
            goByTheMean(i);
            for (const uint32_t other : m_nearby->besideBySeam(i)) {
                goByTheMean(other);
            }
        }
        for (uint32_t i = 0; i < m_push.size(); ++i) {
            m_isMoved[i] = isMoved(i) ? 1 : 0;
        }
    }
    const std::span<const Touch> near = pairs();
    emptied(m_movedLayers, roomForPairs(m_push.size()) / 2);
    inStretches(near.size(), [&](std::size_t from, std::size_t to, std::size_t stretch) {
        for (const Touch& touch : near.subspan(from, to - from)) {
            const std::array<uint32_t, 4>& who = touch.who;
            if ((m_isMoved[who[0]] | m_isMoved[who[1]] | m_isMoved[who[2]] | m_isMoved[who[3]]) == 0) {
                continue;
            }
            const uint32_t its = cloth.panelOf[who[0]];
            const uint32_t theirs = cloth.panelOf[who[3]];
            if (m_garmentOf[its] != m_garmentOf[theirs]) {
                continue;
            }
            if (m_tangled[who[0]] != 0 && m_tangled[who[3]] != 0) {
                continue;  // through each other already
            }
            const Nearest nearest = nearestOf(touch, cloth.at);
            constexpr double folded = 2.0;  // times as near as in the pattern: else the cloth itself keeps the two apart
            if (nearest.apart < 1e-6 || (its == theirs && nearestOf(touch, m_flatAt).apart < folded * nearest.apart)) {
                continue;
            }
            double whole = 0.0;
            for (std::size_t k = 0; k < 4; ++k) {
                if (cloth.lightness[who[k]] > 0.0) {
                    whole += nearest.share[k] * nearest.share[k];
                }
            }
            if (whole > 0.0) {
                m_movedLayers[stretch].push_back({.who = who,
                                                  .share = nearest.share,
                                                  .way = between(cloth.at, who, nearest.share) * (1.0 / nearest.apart),
                                                  .apart = nearest.apart,
                                                  .whole = whole});
            }
        }
    });
    constexpr int passes = 3;
    constexpr double ofTheWay = 0.5;  // how much of what is between two layers they may come nearer
    for (int pass = 0; pass < passes; ++pass) {
        for (const MovedLayers& two : std::views::join(m_movedLayers)) {
            const double tooFar = -dot(between(m_push, two.who, two.share), two.way) - ofTheWay * two.apart;
            if (tooFar <= 0.0) {
                continue;
            }
            for (std::size_t k = 0; k < 4; ++k) {
                if (cloth.lightness[two.who[k]] > 0.0) {
                    m_push[two.who[k]] = m_push[two.who[k]] + two.way * (tooFar * two.share[k] / two.whole);
                }
            }
        }
    }
}

SelfContact::Across SelfContact::acrossOf(const Particles& cloth,
                                          std::size_t face) const {
    const std::array<uint32_t, 3>& t = m_faces[face];
    const Vec3 across = cross(cloth.at[t[1]] - cloth.at[t[0]], cloth.at[t[2]] - cloth.at[t[0]]);
    return {across, length(across)};
}

// Any plane with one of the two on each side keeps them apart. Across the way between where they are nearest is the
// middle one; but cloth that slides along other cloth is nearest, a little ahead of it, to a triangle it will lie over and
// not meet, and that plane would stop it. Where the two go on to that plane, the one along the cloth is taken if it lets them.
SelfContact::Wall SelfContact::wallBetween(const Particles& cloth,
                                           const Touch& touch,
                                           const Nearest& nearest) const {
    const std::array<uint32_t, 4>& who = touch.who;
    const std::size_t second = touch.sides ? 2 : 1;
    // How far the nearest of each of the two are along `way`, and how much of what is between them the two use up by going on as they do.
    const auto nearestAlong = [&](Vec3 way) {
        double lowest = std::numeric_limits<double>::infinity();
        double highest = -lowest;
        for (std::size_t k = 0; k < second; ++k) {
            lowest = std::min(lowest, dot(cloth.at[who[k]], way));
        }
        for (std::size_t k = second; k < 4; ++k) {
            highest = std::max(highest, dot(cloth.at[who[k]], way));
        }
        return std::array{lowest, highest};
    };
    const auto usedAlong = [&](Vec3 way) {
        double down = 0.0;
        double up = 0.0;
        for (std::size_t k = 0; k < second; ++k) {
            down = std::max(down, -dot(m_ahead[who[k]], way));
        }
        for (std::size_t k = second; k < 4; ++k) {
            up = std::max(up, dot(m_ahead[who[k]], way));
        }
        return down + up;
    };
    Wall wall{.who = who,
              .way = between(cloth.at, who, nearest.share) * (1.0 / nearest.apart),
              .apart = nearest.apart,
              .beyond = {},
              .sides = touch.sides};
    double used = usedAlong(wall.way) / wall.apart;
    if (used > partOfTheWay) {
        const auto tryAlong = [&](uint32_t face) {
            if (face == none) {
                return;
            }
            const auto [across, size] = m_acrossFace.empty() ? acrossOf(cloth, face) : m_acrossFace[face];
            if (size < 1e-12) {
                return;
            }
            const Vec3 way = across * ((dot(across, wall.way) < 0.0 ? -1.0 : 1.0) / size);
            const auto [lowest, highest] = nearestAlong(way);
            const double apart = lowest - highest;
            if (apart <= 1e-6) {
                return;
            }
            const double uses = usedAlong(way);
            if (uses < used * apart) {
                used = uses / apart, wall.way = way, wall.apart = apart;
            }
        };
        if (touch.sides) {
            for (const uint32_t side : touch.which) {
                for (const uint32_t face : m_sideFaces[side]) {
                    tryAlong(face);
                }
            }
        } else {
            tryAlong(touch.which[1]);
        }
    }
    const auto [lowest, highest] = nearestAlong(wall.way);
    for (std::size_t k = 0; k < 4; ++k) {
        const double at = dot(cloth.at[who[k]], wall.way);
        wall.beyond[k] = std::max(0.0, k < second ? at - lowest : highest - at);
    }
    return wall;
}

void SelfContact::measureRoom(const Particles& cloth,
                              double touching) {
    const std::size_t count = cloth.at.size();
    const double mayTouch = touching + nearlyTouching;
    constexpr double still = 1e-6_cm;  // in a sub-step: what is left of the way to the hand's place is the last digits
    const bool handRests = cloth.held && dot(cloth.held->each, cloth.held->each) < still * still;
    const std::span<const Touch> near = pairs();
    const std::span<const Touch> far =
        m_nearby ? m_nearby->farPairs(m_searchedAt, m_moved, m_farAhead, mayTouch) : std::span<const Touch>{};
    // What the search did not list is no nearer than this to each of the two together.
    m_room.resize(count);
    m_roomFoundWith.resize(count);
    m_atLeastRoom.assign(count, 0);
    double furthest = 0.0;
    for (const double ahead : m_farAhead) {
        furthest = std::max(furthest, ahead);
    }
    const auto roomOf = [&](std::size_t i) {
        // How hard stretched cloth squeezes hangs on its room, so what the search looked further for gives room to the side only
        // while the particle is as fast: at rest it slipped once the next search looked less far. What lies right beside a seam
        // is in no pair, and nothing else keeps it from the cloth across the seam: it gets no more than it surely has.
        const bool unseen = m_nearby && m_nearby->isBesideASeam(static_cast<uint32_t>(i)) && cloth.heldUp[cloth.panelOf[i]] == 0;
        m_room[i] = unseen ? mayTouch : m_searchedWithin + 2.0 * std::min(m_further[i] - m_moved[i] - m_farAhead[i], m_farAhead[i]);
        // Cloth that goes through cloth is not held by it while its seams are drawn shut: a seam brings it round the other
        // cloth, and held, it would stay behind, stretched. Cloth it does not go through still holds it.
        if (m_tangled[i] != 0 && cloth.isSewn(i)) {
            m_room[i] = std::numeric_limits<double>::infinity();
        } else if (m_tangled[i] == 0 && (cloth.led.empty() || cloth.led[i] == 0)) {
            // Of one that is in no listed pair it is only known that it has this room at least; see workOutRoom().
            const double listed =
                m_nearby && !m_nearby->listsAll() ? m_nearby->close() + m_further[i] : std::numeric_limits<double>::infinity();
            m_roomFoundWith[i] = {.most = std::max(mayTouch, m_room[i]), .moved = m_moved[i], .ahead = m_farAhead[i]};
            m_room[i] = std::max(mayTouch, std::min(m_nearestAt[i], listed) - m_moved[i] - m_mostMoved - m_farAhead[i] - furthest);
            m_atLeastRoom[i] = listed < m_nearestAt[i] && m_room[i] < m_roomFoundWith[i].most ? 1 : 0;
            m_room[i] = std::min(m_room[i], m_roomFoundWith[i].most);
        }
    };
    inStretches(count, [&](std::size_t from, std::size_t to, std::size_t) {
        for (std::size_t i = from; i < to; ++i) {
            roomOf(i);
        }
    });
    m_leastRoom = mayTouch, m_movedAtRoom = m_mostMoved, m_aheadAtRoom = furthest;
    // How much nearer the two of a pair can come by going on as they do, if they are stopped together.
    const auto nearerBothGoing = [&](const Touch& touch) {
        const std::size_t second = touch.sides ? 2 : 1;
        double most = 0.0;
        for (std::size_t k = 0; k < second; ++k) {
            for (std::size_t m = second; m < 4; ++m) {
                const Vec3 between = m_ahead[touch.who[k]] - m_ahead[touch.who[m]];
                most = std::max(most, dot(between, between));
            }
        }
        return std::sqrt(most);
    };
    // Two came nearer by no more than both have moved since the search: only pairs that may meet before the next
    // measuring by that are measured again, on all the cores, and then gone through in their order.
    m_tangledPanel.assign(cloth.heldUp.size(), 0);
    for (std::size_t i = 0; i < count; ++i) {
        if (m_tangled[i] != 0) {
            m_tangledPanel[cloth.panelOf[i]] = 1;
        }
    }
    // Of many pairs several ask for the same triangle. Of few, most triangles are asked for by none.
    m_acrossFace.resize(near.size() > m_faces.size() ? m_faces.size() : 0);
    inStretches(m_acrossFace.size(), [&](std::size_t from, std::size_t to, std::size_t) {
        for (std::size_t f = from; f < to; ++f) {
            m_acrossFace[f] = acrossOf(cloth, f);
        }
    });
    emptied(m_togetherIn, roomForPairs(count));
    emptied(m_touchingIn, roomForPairs(count));
    emptied(m_wallsIn, roomForPairs(count));
    emptied(m_goTogetherIn, 1024);
    m_noWalls.assign(cloth.heldUp.size(), 0);
    m_differ.assign(cloth.heldUp.size(), 0);
    m_nearestNoSide.assign(count, std::numeric_limits<double>::infinity());
    // The two of a pair with no way between them have no more room than what is between them, and go on together. Several cores
    // write at the same places: the least and "yes" are the same in whichever order they come.
    const auto hasNoSide = [&](const Touch& touch, double apart, double towards, std::vector<std::array<uint32_t, 2>>& goTogether) {
        for (const uint32_t particle : touch.who) {
            const std::atomic_ref least(m_nearestNoSide[particle]);
            for (double was = least.load(std::memory_order_relaxed);
                 apart < was && !least.compare_exchange_weak(was, apart, std::memory_order_relaxed);) {
            }
        }
        const auto mark = [](char& of) {
            if (const std::atomic_ref it(of); it.load(std::memory_order_relaxed) == 0) {
                it.store(1, std::memory_order_relaxed);
            }
        };
        // The first particle is of the one cloth and the last of the other, whichever way the two meet.
        const uint32_t first = cloth.panelOf[touch.who[0]];
        const uint32_t other = cloth.panelOf[touch.who[3]];
        mark(m_noWalls[first]), mark(m_noWalls[other]);
        if (towards > 0.0) {
            mark(m_differ[first]), mark(m_differ[other]);
        }
        if (first != other && (goTogether.empty() || goTogether.back() != std::array{first, other})) {
            goTogether.push_back({first, other});
        }
    };
    inStretches(
        near.size(),
        [&](std::size_t from, std::size_t to, std::size_t stretch) {
            // Taken in hand while they grow: the lists lie side by side in memory, and the cores would wait for each other at each entry.
            std::vector<Together> together = std::move(m_togetherIn[stretch]);
            std::vector<Touching> touchings = std::move(m_touchingIn[stretch]);
            std::vector<Wall> walls = std::move(m_wallsIn[stretch]);
            std::vector<std::array<uint32_t, 2>> goTogether = std::move(m_goTogetherIn[stretch]);
            const auto look = [&](const Touch& touch) {
                const std::array<uint32_t, 4>& who = touch.who;
                const bool sides = touch.sides;
                const double atLeast = atLeastApart(touch);
                if (atLeast >= mayTouch + 2.0 * furthest) {
                    return;
                }
                const double oneGoes = sides ? std::max(m_farAhead[who[0]], m_farAhead[who[1]]) : m_farAhead[who[0]];
                const double otherGoes = sides ? std::max(m_farAhead[who[2]], m_farAhead[who[3]])
                                               : std::max({m_farAhead[who[1]], m_farAhead[who[2]], m_farAhead[who[3]]});
                if (atLeast >= mayTouch + oneGoes + otherGoes) {
                    return;
                }
                // Whichever of them is stopped on its way; of one panel, lying in it as in its pattern, they are stopped together.
                const double towards = nearerBothGoing(touch);
                const double nearer = std::max({towards, oneGoes, otherGoes});
                if (atLeast >= mayTouch + nearer) {
                    return;
                }
                // Cloth that goes through cloth is neither kept from it nor pushed off it: which way is out is not
                // known from how near the two are. It is moved out as untangle() finds. But two pieces that a seam draws to a third
                // and that lay clear of each other when it began: let loose at a few places they would go on through each other there.
                const uint32_t its = cloth.panelOf[who[0]];
                const uint32_t theirs = cloth.panelOf[who[3]];
                const bool drawnToOne = its != theirs && cloth.isSewn(who[0]) && m_inOneSeam[its * m_panels + theirs] == InOneSeam::Clear;
                if (!drawnToOne && (m_tangled[who[0]] || (sides && m_tangled[who[1]])) &&
                    (m_tangled[who[2]] || m_tangled[who[3]] || (!sides && m_tangled[who[1]]))) {
                    return;
                }
                // Of two garments worn over each other the one on the wrong side is brought back through the other.
                const int way = cloth.wornOver(who[0], who[3]);
                if (way != 0 && (cloth.wrongSide[who[0]] || (sides && cloth.wrongSide[who[1]])) &&
                    (cloth.wrongSide[who[2]] || cloth.wrongSide[who[3]] || (!sides && cloth.wrongSide[who[1]]))) {
                    return;
                }
                // Nor is the cloth under a hand: it is led through other cloth. Through its own piece only while the hand goes: the
                // rest of the piece swings on past a hand that stops, and would swing through what the hand holds.
                if (!cloth.led.empty() && (!handRests || cloth.panelOf[who[0]] != cloth.panelOf[who[3]]) &&
                    (cloth.led[who[0]] || cloth.led[who[1]] || cloth.led[who[2]] || cloth.led[who[3]])) {
                    return;
                }
                const Nearest nearest = nearestOf(touch, cloth.at);
                if (nearest.apart >= mayTouch + nearer) {
                    return;
                }
                if (way != 0) {
                    Vec3 one{};
                    Vec3 other{};
                    for (std::size_t k = 0; k < 4; ++k) {
                        Vec3& out = k == 0 || (sides && k == 1) ? one : other;
                        out = out + cloth.out[who[k]] * std::abs(nearest.share[k]);
                    }
                    const Vec3 apart = between(cloth.at, who, nearest.share);
                    const Vec3 out = normalized(one + other);
                    if (dot(one, other) > facesOneWay && dot(apart, out) * way < 0.0) {
                        // Where one lies flat behind the other it is pushed back through; at an edge it slides round.
                        constexpr double liesFlat = 0.3;
                        constexpr double straightBehind = 0.5;
                        if (nearest.apart < mayTouch && dot(normalized(one), normalized(other)) > liesFlat &&
                            std::abs(dot(apart, out)) >= straightBehind * nearest.apart) {
                            touchings.push_back(
                                {who, nearest.share, apartWhenTouching(cloth.thickness[who[0]], cloth.thickness[who[3]]), out * way});
                        }
                        return;
                    }
                }
                const double least = apartWhenTouching(cloth.thickness[who[0]], cloth.thickness[who[3]]) +
                                     (cloth.isSewn(who[0]) || cloth.isSewn(who[3]) ? apartWhileSewn : 0.0);
                // Parts of one panel are not asked to be further apart than they are in its flat pattern.
                const bool onePanel = cloth.panelOf[who[0]] == cloth.panelOf[who[1]] && cloth.panelOf[who[0]] == cloth.panelOf[who[2]] &&
                                      cloth.panelOf[who[0]] == cloth.panelOf[who[3]];
                const double inPattern = onePanel ? nearestOf(touch, m_flatAt).apart : std::numeric_limits<double>::infinity();
                const bool asInPattern = inPattern < std::max(nearInPattern * mayTouch, notFolded * nearest.apart);
                if (asInPattern && nearest.apart >= mayTouch + towards) {
                    return;
                }
                // Neighbours in the pattern that the search lists all the same lie on either side of a crease (InPattern::layer).
                bool besideCrease = false;
                for (std::size_t k = 0; onePanel && !touch.neighbours && k < (sides ? 2U : 1U); ++k) {
                    for (std::size_t m = sides ? 2U : 1U; m < 4; ++m) {
                        besideCrease = besideCrease || length(cloth.flat[who[k]] - cloth.flat[who[m]]) < nextDoor * m_typicalSide;
                    }
                }
                // Folded shut they lie a wedge apart, and so do neighbours at any other fold: as wide as a layer where the fold's
                // triangles end and nothing at its line (turnOf). Asked for more, the fold and this would push them to and fro for good.
                const double inWedge = besideCrease || touch.neighbours
                                           ? std::min(1.0, length(between(m_flatAt, who, nearest.share)) / (wedgeEnds * m_typicalSide))
                                           : 1.0;
                const double itsLeast = std::min(least * inWedge, asNearAsFlat * inPattern);
                if (nearest.apart < itsLeast + nearlyTouching) {
                    const bool inside =
                        nearest.apart > 1e-6 && std::ranges::none_of(nearest.share, [](double share) { return std::abs(share) < 1e-6; });
                    touchings.push_back(
                        {who, nearest.share, itsLeast,
                         inside ? std::optional(between(cloth.at, who, nearest.share) * (1.0 / nearest.apart)) : std::nullopt,
                         besideCrease});
                }
                // A pair with no way between them gets no wall: touching (not yet apart), of a panel that goes through cloth
                // (which side is which is not known), of a garment and one that stands still, on the wrong side of each other (the
                // wall would keep it there; where both can give each draws the other along, and without the wall they jump to and
                // fro), or near in one panel's pattern (the way between them runs along the cloth, and a wall would keep the cloth
                // from bending). They go on together, and less against each other.
                const auto isOnWrongSide = [&](uint32_t i) { return cloth.wrongSide[i] != 0; };
                const auto standsStill = [&](std::span<const uint32_t> all) {
                    return std::ranges::all_of(all, [&](uint32_t i) { return cloth.lightness[i] <= 0.0; });
                };
                const std::size_t ones = sides ? 2 : 1;  // of the four, the first are of the one, the others of the other
                const bool oneStandsStill =
                    way != 0 && (standsStill(std::span(who).first(ones)) || standsStill(std::span(who).subspan(ones)));
                if (nearest.apart < 1e-6 || (oneStandsStill && std::ranges::any_of(who, isOnWrongSide)) ||
                    std::ranges::any_of(who, [&](uint32_t i) { return m_tangledPanel[cloth.panelOf[i]] != 0; })) {
                    if (nearest.apart < mayTouch + towards) {
                        hasNoSide(touch, nearest.apart, towards, goTogether);
                    }
                } else if (asInPattern) {
                    together.push_back({who, nearest.apart, sides});
                } else {
                    walls.push_back(wallBetween(cloth, touch, nearest));
                }
            };
            // Those that are not listed come in at their places in the order.
            const auto placeOf = [&](std::size_t n) { return std::ranges::lower_bound(far, near[n], Nearby::isBefore); };
            auto next = from == 0 ? far.begin() : placeOf(from);
            const auto last = to == near.size() ? far.end() : placeOf(to);  // all of them where none is listed
            for (std::size_t n = from; n < to; ++n) {
                for (; next != last && Nearby::isBefore(*next, near[n]); ++next) {
                    look(*next);
                }
                look(near[n]);
            }
            for (; next != last; ++next) {
                look(*next);
            }
            m_togetherIn[stretch] = std::move(together), m_touchingIn[stretch] = std::move(touchings),
            m_wallsIn[stretch] = std::move(walls), m_goTogetherIn[stretch] = std::move(goTogether);
        },
        256);  // a pair takes a hundred times as long to measure as a particle to go through
    m_together.clear();
    m_groupOf.resize(m_tangledPanel.size());
    std::ranges::iota(m_groupOf, uint32_t{0});
    for (const auto& found : m_togetherIn) {
        m_together.insert(m_together.end(), found.begin(), found.end());
    }
    for (const auto& [first, other] : std::views::join(m_goTogetherIn)) {
        m_groupOf[firstOf(m_groupOf, other)] = firstOf(m_groupOf, first);
    }
    // Those that did not go the same way yet do from here on.
    for (uint32_t panel = 0; panel < m_noWalls.size(); ++panel) {
        if (m_differ[panel] != 0) {
            m_differ[firstOf(m_groupOf, panel)] = 1;
        }
    }
    for (uint32_t panel = 0; panel < m_noWalls.size(); ++panel) {
        m_groupOf[panel] = firstOf(m_groupOf, panel);
    }
    for (uint32_t panel = 0; panel < m_noWalls.size(); ++panel) {
        m_differ[panel] = m_noWalls[panel] != 0 && m_differ[m_groupOf[panel]] != 0 ? 1 : 0;
    }
    goOnTogether(cloth, m_differ, nearlyTouching);
    std::size_t touchings = 0;
    for (const std::vector<Touching>& found : m_touchingIn) {
        touchings += found.size();
    }
    if (m_pushed.capacity() < touchings) {
        m_pushed.reserve(2 * touchings);
    }
    m_pushed.assign(touchings, 0.0);
    m_pushedAt.clear(), m_pushedAt.reserve(m_pushed.capacity()), m_pushedInOrder.reserve(m_pushed.capacity());
    for (std::size_t i = 0; i < count; ++i) {
        if (m_nearestNoSide[i] <= m_room[i]) {
            m_room[i] = m_nearestNoSide[i], m_atLeastRoom[i] = 0;
        } else {
            m_roomFoundWith[i].most = std::min(m_roomFoundWith[i].most, m_nearestNoSide[i]);
        }
        m_room[i] *= partOfTheWay;
    }
    m_roomFrom = cloth.at;
}

template <class Wanted>
void SelfContact::workOutRoom(const Wanted& wanted) {
    m_asked.clear(), m_asked.reserve(m_room.size());
    for (uint32_t i = 0; i < m_room.size(); ++i) {
        if (m_atLeastRoom[i] != 0 && wanted(i)) {
            m_asked.push_back(i);
        }
    }
    if (m_asked.empty()) {
        return;
    }
    constexpr std::size_t atOnce = 16;
    spread((m_asked.size() + atOnce - 1) / atOnce,
           [&](std::size_t piece) {
               for (std::size_t n = piece * atOnce; n < std::min(m_asked.size(), (piece + 1) * atOnce); ++n) {
                   const uint32_t i = m_asked[n];
                   const RoomFrom& with = m_roomFoundWith[i];
                   m_atLeastRoom[i] = 0;
                   m_nearestAt[i] = m_nearby->nearestTo(i, m_searchedAt);
                   m_room[i] = std::min(with.most,
                                        std::max(m_leastRoom, m_nearestAt[i] - with.moved - m_movedAtRoom - with.ahead - m_aheadAtRoom)) *
                               partOfTheWay;
               }
           },
           WhenBusy::WorkAlone);
}

void SelfContact::pushApart(Particles& cloth) {
    std::size_t place = 0;
    for (const Touching& one : std::views::join(m_touchingIn)) {
        const std::size_t here = place++;
        const std::array<uint32_t, 4>& who = one.who;
        const std::array<double, 4>& share = one.share;
        const double touching = one.least;
        // How far apart the two are along the way they were apart, and not how far these places are from each other:
        // slid past each other they lie as near as before, and pushed from place to place they would be pressed harder
        // the faster they slide.
        const Vec3 way = between(cloth.at, who, share);
        const double apart = one.away ? dot(way, *one.away) : length(way);
        if (apart >= touching || (!one.away && apart < 1e-9)) {
            continue;
        }
        const Vec3 away = one.away ? *one.away : way * (1.0 / apart);
        // A hand does not press cloth through cloth: what it holds gives way to other cloth. But its own piece hangs from it,
        // and does not push it off the hand.
        const bool ofOnePiece = cloth.panelOf[who[0]] == cloth.panelOf[who[3]];
        const auto lightnessOf = [&](uint32_t particle) { return ofOnePiece ? cloth.lightness[particle] : cloth.lightnessOf(particle); };
        const std::array<double, 4> light{lightnessOf(who[0]), lightnessOf(who[1]), lightnessOf(who[2]), lightnessOf(who[3])};
        double whole = 0.0;
        double most = 0.0;
        for (std::size_t k = 0; k < 4; ++k) {
            whole += light[k] * share[k] * share[k], most = std::max(most, light[k] * std::abs(share[k]));
        }
        if (whole <= 0.0) {
            continue;
        }
        // Cloth that is free on one side at least never goes more than twice as far as the two are too near. A corner beside
        // places that stand still, which has next to no share of the push, would go hundreds of times as far, and part them
        // by next to nothing: from half a share down it goes less the less share it has.
        whole = std::max(whole, most * most / (4.0 * whole));
        const double depth = touching - apart;
        if (m_pushed[here] == 0.0) {
            m_pushedAt.push_back({here, &one});
        }
        m_pushed[here] += depth;
        // How the two have slid past each other in this sub-step, across the way they are pushed.
        Vec3 slid{};
        for (std::size_t k = 0; k < 4; ++k) {
            slid = slid + (cloth.at[who[k]] - cloth.before[who[k]]) * share[k];
        }
        slid = slid - away * dot(slid, away);
        const double far = length(slid);
        // The first particle is of the one cloth and the last of the other, whichever way the two meet.
        const double friction = one.besideCrease ? 0.0 : (cloth.friction[who[0]] + cloth.friction[who[3]]) / 2.0;
        const Vec3 push = away * depth - (far > 1e-12 ? slid * (std::min(far, friction * depth) / far) : Vec3{});
        for (std::size_t k = 0; k < 4; ++k) {
            cloth.at[who[k]] = cloth.at[who[k]] + push * (light[k] * share[k] / whole);
            cloth.pushedApart[who[k]] = cloth.pushedApart[who[k]] + away * (depth * light[k] * share[k] / whole);
        }
    }
}

// Two that were pushed apart keep none of that push as speed away from each other (an inelastic contact): where a stitch
// or a fold holds them together, they would else push each other to and fro for good, and the cloth would never rest.
// What one loses the other gets, so that cloth which falls or is carried goes on doing so.
void SelfContact::takeBounce(Particles& cloth,
                             double h) {
    // Each time cloth was pushed apart it was gone through in order: there are two such runs to put into one another.
    m_pushedInOrder.resize(m_pushedAt.size());
    const auto second = std::ranges::is_sorted_until(m_pushedAt, {}, &Pushed::place);
    std::ranges::merge(std::ranges::subrange(m_pushedAt.begin(), second), std::ranges::subrange(second, m_pushedAt.end()),
                       m_pushedInOrder.begin(), {}, &Pushed::place, &Pushed::place);
    for (const auto& [place, which] : m_pushedInOrder) {
        const Touching& one = *which;
        const double push = std::exchange(m_pushed[place], 0.0) / h;
        if (std::ranges::all_of(one.who, [&](uint32_t i) { return cloth.isSewn(i); })) {
            continue;
        }
        // Nor from a pressed fold that is through itself: its layers slide past each other by it (findTangles).
        const uint32_t panel = cloth.panelOf[one.who[0]];
        if (m_drawsItselfOut[panel] != 0 && panel == cloth.panelOf[one.who[3]]) {
            continue;
        }
        const Vec3 way = one.away ? *one.away : between(cloth.at, one.who, one.share);
        const double along = dot(between(cloth.speed, one.who, one.share), way);
        if (along <= 0.0) {
            continue;
        }
        const double far = length(way);
        const double outward = along / far;
        double whole = 0.0;
        double most = 0.0;
        for (std::size_t k = 0; k < 4; ++k) {
            const double light = cloth.lightness[one.who[k]] * std::abs(one.share[k]);
            whole += light * std::abs(one.share[k]), most = std::max(most, light);
        }
        if (far < 1e-9 || whole <= 0.0) {
            continue;
        }
        whole = std::max(whole, most * most / (4.0 * whole));  // as they were pushed (pushApart)
        const Vec3 taken = way * (std::min(outward, push) / (far * whole));
        for (std::size_t k = 0; k < 4; ++k) {  // cloth being sewn keeps its speed: slowed, its seams would leave it behind
            if (!cloth.isSewn(one.who[k])) {
                cloth.speed[one.who[k]] = cloth.speed[one.who[k]] - taken * (cloth.lightness[one.who[k]] * one.share[k]);
            }
        }
    }
    m_pushedAt.clear();
}

void SelfContact::HardToTurn::add(Vec3 from,
                                  double mass) {
    const double all = dot(from, from);
    x = x + (Vec3{all, 0.0, 0.0} - from * from.x) * mass, y = y + (Vec3{0.0, all, 0.0} - from * from.y) * mass,
    z = z + (Vec3{0.0, 0.0, all} - from * from.z) * mass;
}

Vec3 SelfContact::HardToTurn::turnedBy(Vec3 turn) const {
    const double solves = dot(x, cross(y, z));
    const double size = x.x + y.y + z.z;
    if (solves <= 1e-9 * size * size * size) {
        return {};  // all in one line: it does not turn
    }
    return (cross(y, z) * turn.x + cross(z, x) * turn.y + cross(x, y) * turn.z) * (1.0 / solves);
}

// Which cloth is of a tangle, and which panels hang together, by their seams or because they go through each other. This
// stays as it is until cloth is looked through again.
void SelfContact::findTangles(const Particles& cloth) {
    m_ofTangle.clear();
    m_drawsItselfOut.assign(cloth.heldUp.size(), 0);
    for (const Through& one : m_through) {
        if (const uint32_t panel = cloth.panelOf[one.a]; m_hasCrease[panel] != 0 && panel == cloth.panelOf[m_faces[one.face][0]]) {
            m_drawsItselfOut[panel] = 1;
        }
    }
    if (m_through.empty() || std::ranges::find(m_tangled, 1) == m_tangled.end()) {
        return;
    }
    m_tangleOf.resize(cloth.at.size());
    std::ranges::iota(m_tangleOf, uint32_t{0});
    // Cloth being sewn keeps its speed. So does a panel with creases that goes through itself: a pressed fold draws itself out
    // by it. One without, crumpled under other cloth, would be driven further through itself.
    const auto isOfOne = [&](uint32_t i) {
        return m_tangled[i] != 0 && !cloth.isSewn(i) && (m_fromAnother[i] != 0 || m_drawsItselfOut[cloth.panelOf[i]] == 0);
    };
    for (const Through& one : m_through) {
        if (!isOfOne(one.a)) {
            continue;  // or a hand leads it through
        }
        for (const uint32_t i : {one.b, m_faces[one.face][0], m_faces[one.face][1], m_faces[one.face][2]}) {
            if (isOfOne(i)) {
                m_tangleOf[firstOf(m_tangleOf, i)] = firstOf(m_tangleOf, one.a);
            }
        }
    }
    m_numberOf.assign(cloth.at.size(), none);
    uint32_t count = 0;
    for (uint32_t i = 0; i < m_tangleOf.size(); ++i) {
        if (!isOfOne(i)) {
            continue;
        }
        uint32_t& number = m_numberOf[firstOf(m_tangleOf, i)];
        if (number == none) {
            number = count++;
        }
        m_ofTangle.push_back({i, number});
    }
    m_tangles.resize(count);

    m_wholeOf.resize(cloth.heldUp.size());
    std::ranges::iota(m_wholeOf, uint32_t{0});
    for (const std::array<uint32_t, 2>& two : m_sewnPanels) {
        m_wholeOf[firstOf(m_wholeOf, two[0])] = firstOf(m_wholeOf, two[1]);
    }
    for (const Through& one : m_through) {
        const uint32_t other = m_faces[one.face][0];
        if (!cloth.isSewn(one.a) && !cloth.isSewn(other)) {
            m_wholeOf[firstOf(m_wholeOf, cloth.panelOf[one.a])] = firstOf(m_wholeOf, cloth.panelOf[other]);
        }
    }
    for (uint32_t panel = 0; panel < m_wholeOf.size(); ++panel) {
        m_wholeOf[panel] = firstOf(m_wholeOf, panel);
    }
}

// How each whole that has a tangle moves, if it is loose.
void SelfContact::measureWholes(const Particles& cloth) {
    m_wholes.assign(m_wholeOf.size(), Whole{});
    for (const OfTangle& one : m_ofTangle) {
        m_wholes[m_wholeOf[cloth.panelOf[one.particle]]].tangled = true;
    }
    const auto holds = [&](uint32_t i) {
        return cloth.lightness[i] == 0.0 ? !cloth.held || cloth.held->particle != i : cloth.pressed[i] > 0.0;
    };
    // What held one the last time mostly still does, and is asked first.
    m_heldBy.resize(m_wholes.size(), 0);
    for (uint32_t whole = 0; whole < m_wholes.size(); ++whole) {
        if (const uint32_t i = m_heldBy[whole]; m_wholes[whole].tangled && m_wholeOf[cloth.panelOf[i]] == whole) {
            m_wholes[whole].held = holds(i);
        }
    }
    auto left = std::ranges::count_if(m_wholes, &Whole::isLoose);
    for (uint32_t i = 0; i < cloth.at.size() && left > 0; ++i) {
        Whole& whole = m_wholes[m_wholeOf[cloth.panelOf[i]]];
        if (!whole.isLoose()) {  // on to the next panel
            i = static_cast<uint32_t>(std::upper_bound(cloth.panelOf.begin() + i, cloth.panelOf.end(), cloth.panelOf[i]) -
                                      cloth.panelOf.begin()) -
                1;
            continue;
        }
        whole.held = holds(i);
        if (whole.held) {
            --left, m_heldBy[m_wholeOf[cloth.panelOf[i]]] = i;
        }
    }
    if (left == 0) {
        return;
    }
    const auto each = [&](auto&& what) {
        for (std::size_t i = 0; i < cloth.at.size(); ++i) {
            if (Whole& whole = m_wholes[m_wholeOf[cloth.panelOf[i]]]; whole.isLoose() && cloth.lightness[i] > 0.0) {
                what(i, whole, 1.0 / cloth.lightness[i]);
            }
        }
    };
    each([&](std::size_t i, Whole& whole, double mass) {
        whole.middle = whole.middle + cloth.at[i] * mass, whole.moving = whole.moving + cloth.speed[i] * mass, whole.heavy += mass;
    });
    for (Whole& whole : m_wholes) {
        if (whole.heavy > 0.0) {
            whole.middle = whole.middle * (1.0 / whole.heavy), whole.moving = whole.moving * (1.0 / whole.heavy);
        }
    }
    each([&](std::size_t i, Whole& whole, double mass) {
        const Vec3 from = cloth.at[i] - whole.middle;
        whole.hard.add(from, mass);
        whole.turn = whole.turn + cross(from, cloth.speed[i] - whole.moving) * mass;
    });
    for (Whole& whole : m_wholes) {
        if (whole.isLoose()) {
            whole.turn = whole.hard.turnedBy(whole.turn);
        }
    }
}

// Cloth that goes through cloth is pushed about by what holds it there, and keeps none of that as speed: each tangle, all
// that goes through each other in one place, moves and turns as one piece, as fast as its particles do together. So it
// falls and is carried with the cloth it is part of. But what holds it only takes speed from it: of what lies between the
// speed it had and the one it was pushed to, and so of its turn, it gets the slowest, seen from the cloth that hangs together
// with it. Given the speed of its pushes, layers that go through each other by a hair beside a fold threw each other to and
// fro for good. Loose cloth gets back, as one piece, what its tangles lost, so that it falls, flies and turns on; cloth that
// hangs from a pin or lies on the body or the floor has lost it to them. A tangle with a particle that stands still stands still.
void SelfContact::moveTanglesAsOne(Particles& cloth) {
    if (m_ofTangle.empty()) {
        return;
    }
    std::ranges::fill(m_tangles, Tangle{});
    for (const OfTangle& one : m_ofTangle) {
        const uint32_t i = one.particle;
        Tangle& it = m_tangles[one.tangle];
        it.panel = cloth.panelOf[i];
        if (cloth.lightness[i] == 0.0) {
            it.stands = it.stands || m_tangled[i] != 0;
            continue;
        }
        const double mass = 1.0 / cloth.lightness[i];
        it.middle = it.middle + cloth.at[i] * mass, it.moving = it.moving + cloth.speed[i] * mass, it.free = it.free + cloth.free[i] * mass,
        it.heavy += mass;
    }
    for (Tangle& it : m_tangles) {
        if (it.heavy > 0.0) {
            it.middle = it.middle * (1.0 / it.heavy), it.moving = it.moving * (1.0 / it.heavy), it.free = it.free * (1.0 / it.heavy);
        }
    }
    for (const OfTangle& one : m_ofTangle) {
        const uint32_t i = one.particle;
        Tangle& it = m_tangles[one.tangle];
        if (it.stands || cloth.lightness[i] == 0.0) {
            continue;
        }
        const double mass = 1.0 / cloth.lightness[i];
        const Vec3 from = cloth.at[i] - it.middle;
        it.turn = it.turn + cross(from, cloth.speed[i] - it.moving) * mass,
        it.freeTurn = it.freeTurn + cross(from, cloth.free[i] - it.free) * mass;
        it.hard.add(from, mass);
    }
    measureWholes(cloth);
    // The slowest of what lies between the two, seen from what goes as fast as `from`.
    const auto slowest = [](Vec3 free, Vec3 pushedTo, Vec3 from) {
        const Vec3 changed = pushedTo - free;
        const double much = dot(changed, changed);
        return much > 0.0 ? free + changed * std::clamp(-dot(free - from, changed) / much, 0.0, 1.0) : pushedTo;
    };
    for (Tangle& it : m_tangles) {
        if (it.heavy <= 0.0) {
            continue;
        }
        Whole& whole = m_wholes[m_wholeOf[it.panel]];
        const Vec3 pushedTo = it.moving;
        const Vec3 turnedTo = it.turn;
        const Vec3 around = whole.isLoose() ? it.middle - whole.middle : Vec3{};
        it.moving = slowest(it.free, pushedTo, whole.moving + cross(whole.turn, around));
        it.turn = slowest(it.hard.turnedBy(it.freeTurn), it.hard.turnedBy(turnedTo), whole.turn);
        if (!whole.isLoose()) {
            continue;
        }
        const Vec3 lost = (pushedTo - it.moving) * it.heavy;
        whole.back = whole.back + lost * (1.0 / whole.heavy),
        whole.turnBack = whole.turnBack + cross(around, lost) + turnedTo - it.hard.turnIn(it.turn);
    }
    for (const OfTangle& one : m_ofTangle) {
        const uint32_t i = one.particle;
        const Tangle& it = m_tangles[one.tangle];
        if (cloth.lightness[i] > 0.0) {
            cloth.speed[i] = it.stands ? Vec3{} : it.moving + cross(it.turn, cloth.at[i] - it.middle);
        }
    }
    if (std::ranges::none_of(m_wholes, &Whole::isLoose)) {
        return;
    }
    for (Whole& whole : m_wholes) {
        if (whole.isLoose()) {
            whole.turnBack = whole.hard.turnedBy(whole.turnBack);
        }
    }
    for (std::size_t i = 0; i < cloth.at.size(); ++i) {
        const Whole& whole = m_wholes[m_wholeOf[cloth.panelOf[i]]];
        if (whole.isLoose() && cloth.lightness[i] > 0.0) {
            cloth.speed[i] = cloth.speed[i] + whole.back + cross(whole.turnBack, cloth.at[i] - whole.middle);
        }
    }
}

// Each particle goes along its way only as far as its room, and only up to the walls it would reach.
void SelfContact::keepInRoom(Particles& cloth,
                             std::span<const uint32_t> joined,
                             std::span<const uint32_t> ends) {
    const std::size_t count = cloth.at.size();
    m_gone.resize(count);
    m_goneSquared.resize(count);
    // How far aside of the way it goes on each has gone.
    const auto asideOf = [&](std::size_t i, Vec3 gone) {
        const double along = m_farAhead[i] > 0.0 ? std::clamp(dot(gone, m_ahead[i]) / (m_farAhead[i] * m_farAhead[i]), 0.0, 1.0) : 0.0;
        return length(gone - m_ahead[i] * along);
    };
    workOutRoom([&](std::size_t i) {
        const Vec3 gone = cloth.at[i] - m_roomFrom[i];
        return dot(gone, gone) > m_room[i] * m_room[i] && asideOf(i, gone) > m_room[i];
    });
    emptied(m_stoppedIn, count / stretchesOf(count) + 1);
    inStretches(count, [&](std::size_t from, std::size_t to, std::size_t stretch) {
        for (std::size_t i = from; i < to; ++i) {
            m_gone[i] = cloth.at[i] - m_roomFrom[i];
            const double room = m_room[i];
            m_goneSquared[i] = dot(m_gone[i], m_gone[i]);
            if (m_goneSquared[i] <= room * room) {
                continue;
            }
            // Round the way it goes on, from its start to its end, it has its room to every side. What goes beyond is put back
            // there the shortest way, so that it goes on along its way: pulled back to its start, cloth that falls fast would be
            // stopped in the air by leaving its way by a hair.
            const double along =
                m_farAhead[i] > 0.0 ? std::clamp(dot(m_gone[i], m_ahead[i]) / (m_farAhead[i] * m_farAhead[i]), 0.0, 1.0) : 0.0;
            const Vec3 on = m_ahead[i] * along;
            const Vec3 aside = m_gone[i] - on;
            const double far = length(aside);
            if (far <= room) {
                continue;
            }
            m_stoppedIn[stretch].push_back({static_cast<uint32_t>(i), m_gone[i]});
            m_gone[i] = on + aside * (room / far);
            m_goneSquared[i] = dot(m_gone[i], m_gone[i]);
            cloth.at[i] = m_roomFrom[i] + m_gone[i];
        }
    });
    // Particles sewn into one point go only as far as the one that is stopped first. Each stopped by itself, and joined again
    // after, they would pull each other to and fro and never rest.
    const auto goAsOne = [&] {
        for (std::size_t n = 0, from = 0; n < ends.size(); from = ends[n++]) {
            const std::span<const uint32_t> point = joined.subspan(from, ends[n] - from);
            double least = 1.0;
            for (const uint32_t i : point) {
                least = std::min(least, m_part[i]);
            }
            for (const uint32_t i : point) {
                m_part[i] = least;
            }
        }
    };
    // Put back to different places, they go where the one goes that went least.
    for (std::size_t n = 0, from = 0; n < ends.size(); from = ends[n++]) {
        const std::span<const uint32_t> point = joined.subspan(from, ends[n] - from);
        const Vec3 least = m_gone[*std::ranges::min_element(point, {}, [&](uint32_t i) { return dot(m_gone[i], m_gone[i]); })];
        for (const uint32_t i : point) {
            m_gone[i] = least, m_goneSquared[i] = dot(least, least), cloth.at[i] = m_roomFrom[i] + least;
        }
    }
    // However much of its way each goes, most pairs do not use up what is between them: they stop nothing and are left aside.
    // Where each going all its way uses up nothing, as when two fall together, nothing is stopped at all.
    std::atomic<bool> anyStops = false;
    emptied(m_mayStopTogether, roomForPairs(count));
    inStretches(m_together.size(), [&](std::size_t from, std::size_t to, std::size_t stretch) {
        for (std::size_t n = from; n < to; ++n) {
            const Together& one = m_together[n];
            const std::size_t second = one.sides ? 2 : 1;
            double first = 0.0;
            double other = 0.0;
            for (std::size_t k = 0; k < 4; ++k) {
                (k < second ? first : other) = std::max(k < second ? first : other, m_goneSquared[one.who[k]]);
            }
            constexpr double surely = 0.99;  // the last digits are left to the look at it below
            if (std::sqrt(first) + std::sqrt(other) <= surely * wallUsed * one.apart) {
                continue;
            }
            m_mayStopTogether[stretch].push_back(static_cast<uint32_t>(n));
            double apart = 0.0;
            for (std::size_t k = 0; k < second; ++k) {
                for (std::size_t m = second; m < 4; ++m) {
                    const Vec3 now = m_gone[one.who[k]] - m_gone[one.who[m]];
                    apart = std::max(apart, dot(now, now));
                }
            }
            if (std::sqrt(apart) > surely * wallUsed * one.apart) {
                anyStops.store(true, std::memory_order_relaxed);
            }
        }
    });
    m_mayStopWall.resize(m_wallsIn.size());
    eachList(m_wallsIn, [&](std::size_t stretch) {
        m_mayStopWall[stretch].clear(), m_mayStopWall[stretch].reserve(m_wallsIn[stretch].capacity());
        for (const Wall& wall : m_wallsIn[stretch]) {
            // Most go too little to use up what is between them whichever way they go, which needs no look at the way.
            const double one = wall.sides ? std::max(m_goneSquared[wall.who[0]], m_goneSquared[wall.who[1]]) : m_goneSquared[wall.who[0]];
            const double two =
                std::max({wall.sides ? 0.0 : m_goneSquared[wall.who[1]], m_goneSquared[wall.who[2]], m_goneSquared[wall.who[3]]});
            constexpr double surely = 0.99;  // the last digits are left to the look at it below
            // The square of a sum is no more than twice the sum of the squares: that settles most without a root.
            const double lets = surely * wallUsed * wall.apart;
            if (2.0 * (one + two) <= lets * lets || std::sqrt(one) + std::sqrt(two) <= lets) {
                continue;
            }
            const std::size_t second = wall.sides ? 2 : 1;
            constexpr double least = -std::numeric_limits<double>::infinity();
            std::array<double, 2> most{least, least};
            std::array<double, 2> goes{least, least};
            for (std::size_t k = 0; k < 4; ++k) {
                const double along = dot(m_gone[wall.who[k]], wall.way);
                const double towards = k < second ? -along : along;
                double& side = most[k < second ? 0 : 1];
                double& now = goes[k < second ? 0 : 1];
                side = std::max(side, std::max(towards, 0.0) - wall.beyond[k]);
                now = std::max(now, towards - wall.beyond[k]);
            }
            if (most[0] + most[1] <= wallUsed * wall.apart) {
                continue;
            }
            m_mayStopWall[stretch].push_back(&wall);
            if (goes[0] + goes[1] > wallUsed * wall.apart) {
                anyStops.store(true, std::memory_order_relaxed);
            }
        }
    });
    // The two of a wall share what is between them as far as each would go. One that goes away makes room for one that comes
    // after it, so that cloth goes on together. What is stopped makes less: it is asked again until none is in the way.
    // One that is still in the way after that gets the room it has whatever the other does, which leaves nothing to ask.
    if (!anyStops) {
        return;
    }
    m_part.assign(count, 1.0);
    for (int pass = 0; pass < 2 * passesForWalls; ++pass) {
        const bool byItself = pass >= passesForWalls;
        bool stopped = false;
        const auto goOnly = [&](uint32_t particle, double part) {
            if (part < m_part[particle] - 1e-12) {
                m_part[particle] = part, stopped = true;
            }
        };
        for (const uint32_t n : std::views::join(m_mayStopTogether)) {
            const Together& one = m_together[n];
            const double most = wallUsed * one.apart;
            const std::size_t second = one.sides ? 2 : 1;
            double further = 0.0;
            double ofAll = 0.0;
            for (std::size_t k = 0; k < second; ++k) {
                for (std::size_t m = second; m < 4; ++m) {
                    const Vec3& first = m_gone[one.who[k]];
                    const Vec3& other = m_gone[one.who[m]];
                    const Vec3 now = first * m_part[one.who[k]] - other * m_part[one.who[m]];
                    further = std::max(further, dot(now, now)), ofAll = std::max(ofAll, dot(first - other, first - other));
                }
            }
            if (further <= most * most) {
                continue;
            }
            // Half of it each may go by itself, and half they may come apart on a way they go together.
            double part = 0.0;
            if (!byItself) {
                part = std::min({m_part[one.who[0]], m_part[one.who[1]], m_part[one.who[2]], m_part[one.who[3]]});
                if (ofAll > 0.0) {
                    part = std::min(part, most / (2.0 * std::sqrt(ofAll)));
                }
            }
            for (const uint32_t particle : one.who) {
                const double far = length(m_gone[particle]);
                if (far * m_part[particle] > most / 2.0) {
                    goOnly(particle, std::max(part, most / (2.0 * far)));
                }
            }
        }
        for (const Wall* const one : std::views::join(m_mayStopWall)) {
            const Wall& wall = *one;
            const std::size_t second = wall.sides ? 2 : 1;
            std::array<double, 4> towards{};
            // How far each of the two would go towards the other, and how far it still may, past the nearest one of its side.
            std::array<double, 2> wish{0.0, 0.0};
            std::array<double, 2> goes{-std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()};
            for (std::size_t k = 0; k < 4; ++k) {
                const std::size_t of = k < second ? 0 : 1;
                const double along = dot(m_gone[wall.who[k]], wall.way);
                towards[k] = of == 0 ? -along : along;
                wish[of] = std::max(wish[of], towards[k] - wall.beyond[k]);
                goes[of] = std::max(goes[of], towards[k] * m_part[wall.who[k]] - wall.beyond[k]);
            }
            const double room = wallUsed * wall.apart;
            if (goes[0] + goes[1] <= room + 1e-9) {
                continue;
            }
            for (std::size_t k = 0; k < 4; ++k) {
                const std::size_t of = k < second ? 0 : 1;
                const std::size_t other = 1 - of;
                // What the other does not take of its share is this one's.
                const double left =
                    room - std::min(byItself ? std::max(goes[other], 0.0) : goes[other], room * wish[other] / (wish[0] + wish[1]));
                if (towards[k] * m_part[wall.who[k]] > left + wall.beyond[k] + 1e-9) {
                    goOnly(wall.who[k], (left + wall.beyond[k]) / towards[k]);
                }
            }
        }
        if (!stopped) {
            break;
        }
        goAsOne();
    }
    inStretches(count, [&](std::size_t from, std::size_t to, std::size_t) {
        for (std::size_t i = from; i < to; ++i) {
            if (m_part[i] < 1.0) {
                cloth.at[i] = m_roomFrom[i] + m_gone[i] * m_part[i];
            }
        }
    });
}

// What cloth does to itself changes neither how it moves as a whole nor how it turns. But a particle is kept in its room as if
// something outside held it, two rub a little apart, a seam's point is pushed as far as one of its sides, and any correction
// turns cloth a little: it is made where the particles are by then, and counts as speed from where they were. So loose cloth,
// the panels that are near each other or sewn together, gets back as one piece what it lost of the speed and the turn it began
// the sub-step with, and loses what it got. Cloth that hangs from a pin or a hand, or lies on the body
// or the floor, has given it to them.
void SelfContact::keepGoing(Particles& cloth,
                            double keep) {
    m_loose.assign(cloth.heldUp.size(), Loose{});
    auto left = static_cast<std::size_t>(std::ranges::count_if(std::views::iota(std::size_t{0}, m_nearOf.size()),
                                                               [&](std::size_t panel) { return m_nearOf[panel] == panel; }));
    for (std::size_t i = 0; i < cloth.at.size() && left > 0; ++i) {
        if (cloth.lightness[i] == 0.0 || cloth.pressed[i] > 0.0) {
            if (Loose& of = m_loose[m_nearOf[cloth.panelOf[i]]]; !std::exchange(of.held, true)) {
                --left;
            }
        }
    }
    if (left == 0) {
        return;
    }
    // Each sum is added up in the order of the particles, or its last digits would hang on how many cores there are. So a core
    // takes a whole sum, and not a part of the cloth. It is kept apart while it grows: next to each other in memory, the sums
    // would be handed to and fro between the cores.
    const auto addUp = [&](auto Loose::* sum, auto&& add) {
        for (std::size_t i = 0; i < cloth.at.size();) {
            Loose& of = m_loose[m_nearOf[cloth.panelOf[i]]];
            auto now = of.*sum;
            const std::size_t first = i;
            for (; i < cloth.at.size() && cloth.panelOf[i] == cloth.panelOf[first]; ++i) {
                if (!of.held) {
                    add(now, i, of, 1.0 / cloth.lightness[i]);
                }
            }
            of.*sum = now;
        }
    };
    sumsOf(cloth.at.size(), 3, [&](std::size_t which) {
        if (which == 0) {
            addUp(&Loose::from, [&](Vec3& from, std::size_t i, const Loose&, double mass) { from = from + cloth.before[i] * mass; });
        } else if (which == 1) {
            addUp(&Loose::middle, [&](Vec3& middle, std::size_t i, const Loose&, double mass) { middle = middle + cloth.at[i] * mass; });
        } else {
            addUp(&Loose::moving, [&](Vec3& moving, std::size_t i, const Loose&, double mass) {
                moving = moving + (cloth.free[i] * keep - cloth.speed[i]) * mass;
            });
            addUp(&Loose::heavy, [](double& heavy, std::size_t, const Loose&, double mass) { heavy += mass; });
        }
    });
    for (Loose& of : m_loose) {
        if (of.heavy > 0.0) {
            of.from = of.from * (1.0 / of.heavy), of.middle = of.middle * (1.0 / of.heavy), of.moving = of.moving * (1.0 / of.heavy);
        }
    }
    sumsOf(cloth.at.size(), 2, [&](std::size_t which) {
        if (which == 0) {
            addUp(&Loose::turn, [&](Vec3& turn, std::size_t i, const Loose& of, double mass) {
                turn =
                    turn + (cross(cloth.before[i] - of.from, cloth.free[i] * keep) - cross(cloth.at[i] - of.middle, cloth.speed[i])) * mass;
            });
        } else {
            addUp(&Loose::hard,
                  [&](HardToTurn& hard, std::size_t i, const Loose& of, double mass) { hard.add(cloth.at[i] - of.middle, mass); });
        }
    });
    for (Loose& of : m_loose) {
        if (of.heavy > 0.0) {
            of.turn = of.hard.turnedBy(of.turn);
        }
    }
    // Of cloth pulled many times its length, what goes at the top speed would be thrown by that.
    const auto isTooFast = [&](std::size_t i) {
        return cloth.heldUp[cloth.panelOf[i]] == 0 && dot(cloth.speed[i], cloth.speed[i]) > topSpeed * topSpeed;
    };
    std::atomic<bool> anyTooFast = false;
    inStretches(cloth.at.size(), [&](std::size_t from, std::size_t to, std::size_t) {
        bool any = false;
        for (std::size_t i = from; i < to; ++i) {
            const Loose& of = m_loose[m_nearOf[cloth.panelOf[i]]];
            if (of.held) {
                continue;
            }
            cloth.speed[i] = cloth.speed[i] + of.moving + cross(of.turn, cloth.at[i] - of.middle);
            any = any || isTooFast(i);
        }
        if (any) {
            anyTooFast.store(true, std::memory_order_relaxed);
        }
    });
    if (!anyTooFast) {
        return;
    }
    // It goes no faster, and what it loses all of its cloth gets back once more.
    const auto speedsOf = [&](Vec3 Loose::* sum) {
        for (Loose& of : m_loose) {
            of.*sum = {};
        }
        addUp(sum, [&](Vec3& all, std::size_t i, const Loose& of, double mass) { all = all + cloth.speed[i] * (mass / of.heavy); });
    };
    speedsOf(&Loose::from);
    for (std::size_t i = 0; i < cloth.at.size(); ++i) {
        const Loose& of = m_loose[m_nearOf[cloth.panelOf[i]]];
        if (of.held || !isTooFast(i)) {
            continue;
        }
        const Vec3 own = cloth.speed[i] - of.from;
        const double most = topSpeed - length(of.from);
        const double fast = length(own);
        if (most > 0.0 && fast > most) {
            cloth.speed[i] = of.from + own * (most / fast);
        }
    }
    speedsOf(&Loose::middle);
    for (std::size_t i = 0; i < cloth.at.size(); ++i) {
        if (const Loose& of = m_loose[m_nearOf[cloth.panelOf[i]]]; !of.held) {
            cloth.speed[i] = cloth.speed[i] + of.from - of.middle;
        }
    }
}

// Cloth that was put inside the body comes out of it a little in each pass, so that its lengths, the cloth on it and its
// friction follow. It gains no speed from that, and nothing takes it further in.
void Solver::bringOut(uint32_t i,
                      Vec3 outward,
                      double by) {
    const double in = std::max(0.0, dot(m_cloth.before[i] - m_cloth.at[i], outward));
    m_cloth.at[i] = m_cloth.at[i] + outward * (in + by), m_cloth.before[i] = m_cloth.before[i] + outward * by;
    m_contact.takeAlong(i, outward * (in + by));
}

// Where those that lead lie, before restOnBody() is spread over the cores: read there, a leader that lies in another strip
// would have been moved already or not, as the cores happen to run, and the same cloth would fall otherwise each time.
void Solver::lookAtLeaders() {
    for (const uint32_t i : m_ledNow) {
        if (m_led[i].by != none) {
            m_led[i].to = m_cloth.at[m_led[i].by];
        }
    }
}

// Nothing may be inside the body or under the floor: cloth there is put outside, the nearest way out.
void Solver::restOnBody(std::span<const uint32_t> of,
                        const DistanceField* field,
                        double nearing,
                        double standing) {
    // What is pushed out is also held back sideways, by friction, after the sub-step's corrections (Solver::step).
    for (const uint32_t i : of) {
        if (m_cloth.lightness[i] == 0.0) {
            continue;
        }
        const bool bodyInReach = field != nullptr && m_clearance[i] < outOfReach;
        if (!bodyInReach && m_cloth.at[i].y >= standing) {
            continue;  // nothing within reach
        }
        if (field && m_led[i].by != none) {
            const Vec3 on = m_led[i].out * std::clamp(dot(m_led[i].to - m_cloth.at[i], m_led[i].out), 0.0, ledAtATime);
            m_cloth.at[i] = m_cloth.at[i] + on, m_cloth.before[i] = m_cloth.before[i] + on;  // and gains no speed from it
            m_contact.takeAlong(i, on);
            continue;
        }
        const auto pushOut = [&](Vec3 outward, double depth, bool roomFollows) {
            m_cloth.at[i] = m_cloth.at[i] + outward * depth;
            // Out of the body its room goes with it: held to where it was, it would be pulled back in pass after
            // pass, and cloth stretched over the body would be held there, strained, until it jumped free. Not
            // off the floor, where cloth lies flat: there the room keeps cloth from slipping through cloth.
            if (roomFollows) {
                m_contact.takeAlong(i, outward * depth);
            }
            // Cloth inside the body is not resting on it: it is pushed out, and not held, so that it can get out.
            if (depth > m_distanceFromBody) {
                return;
            }
            m_cloth.pushedOut[i] = m_cloth.pushedOut[i] + outward * depth;
            m_cloth.pressed[i] += depth;
        };
        if (bodyInReach) {
            // Still clear of the body: since the step began it has not
            // moved far enough to touch it, so nothing asked here could
            // push it out. Most of a garment is clear most of the time.
            const Vec3 moved = m_cloth.at[i] - m_cloth.from[i];
            const double least = m_offSkin[i];
            const double room = m_clearance[i] - least;
            const bool clear = room > 0.0 && nearing * nearing * dot(moved, moved) < room * room;
            if (!clear) {
                const Contact contact = field->contact(m_cloth.at[i]);
                if (contact.distance >= least) {
                    m_comesOut[i] = 0;
                }
                if (m_comesOut[i] != 0) {
                    bringOut(i, contact.outward, std::min(least - contact.distance, comesOutBy * subSteps / m_substeps));
                    continue;
                }
                if (contact.distance < least) {
                    pushOut(contact.outward, least - contact.distance, true);
                }
            }
        }
        if (m_cloth.at[i].y < standing) {
            pushOut({0.0, 1.0, 0.0}, standing - m_cloth.at[i].y, false);
        }
    }
}

// Between its particles a triangle is flat and the skin is round: a narrow round, as a shoulder's or a breast's, would come
// through it while all three are outside. Each place of it that is near the skin gets a plane there, found again within a
// step only once the triangle has moved.
void Solver::findSkin(std::size_t piece,
                      const DistanceField& field) {
    std::vector<OverSkin>& all = m_overSkin[piece];
    const double least = m_distanceFromBody * partOfDistanceFromBody;
    if (std::ranges::none_of(all, [&](const OverSkin& one) { return isFoundAgain(one); })) {
        return;
    }
    std::vector<Plane>& planes = m_nearSkinNext[piece];
    planes.clear();
    auto was = m_nearSkin[piece].begin();
    for (OverSkin& one : all) {
        const auto from = std::exchange(was, was + one.planes);
        const std::size_t first = planes.size();
        if (!isFoundAgain(one)) {
            planes.insert(planes.end(), from, was);
        } else {
            const std::array<Vec3, 3> at{m_skinFoundAt[one.who[0]], m_skinFoundAt[one.who[1]], m_skinFoundAt[one.who[2]]};
            const Vec3 middle = (at[0] + at[1] + at[2]) * (1.0 / 3.0);
            const double round = std::sqrt(
                std::max({dot(at[0] - middle, at[0] - middle), dot(at[1] - middle, at[1] - middle), dot(at[2] - middle, at[2] - middle)}));
            const double clear = field.contact(middle).distance - round - least;
            one.goodFor = std::clamp(clear / 2.0, planeGoodFor, planeGoodForAtMost);
            // The way out at a corner: skin that faces another way is another part of the body, an arm beside the side.
            Vec3 outAtCorners{};
            bool through = false;
            std::array<double, 3> cornersAt{};
            if (clear < 2.0 * planeGoodFor) {
                for (std::size_t k = 0; k < 3; ++k) {
                    // Asked once for all the triangles round it, most of what is asked.
                    SkinAt& corner = m_skinAt[one.who[k]];
                    if (!corner.isKnown) {
                        corner = {.nearest = field.contact(at[k]), .onRounds = field.contactOnRounds(at[k]), .isKnown = true};
                    }
                    outAtCorners = outAtCorners + corner.nearest.outward, cornersAt[k] = corner.nearest.distance;
                }
            }
            if (clear < 2.0 * planeGoodFor) {
                for (uint32_t i = 0; i <= one.places; ++i) {
                    for (uint32_t j = 0; i + j <= one.places; ++j) {
                        const uint32_t k = one.places - i - j;
                        const std::array<double, 3> share{static_cast<double>(i) / one.places, static_cast<double>(j) / one.places,
                                                          static_cast<double>(k) / one.places};
                        const Vec3 place = at[0] * share[0] + at[1] * share[1] + at[2] * share[2];
                        const Contact contact = i == one.places   ? m_skinAt[one.who[0]].onRounds
                                                : j == one.places ? m_skinAt[one.who[1]].onRounds
                                                : k == one.places ? m_skinAt[one.who[2]].onRounds
                                                                  : field.contactOnRounds(place);
                        if (contact.distance > least + 1.5 * planeGoodFor) {
                            continue;
                        }
                        const bool elsewhere = dot(contact.outward, outAtCorners) < facesAlike;
                        through = through || contact.distance < -tooDeep || (elsewhere && contact.distance < 0.0);
                        // The corners keep their distance from the skin: only where it is rounder than so much between
                        // them can the cloth there come too near.
                        const double rounder =
                            share[0] * cornersAt[0] + share[1] * cornersAt[1] + share[2] * cornersAt[2] - contact.distance;
                        if (elsewhere || (m_distanceFromBody - rounder > least + roundEnough)) {
                            continue;
                        }
                        planes.push_back(
                            {.who = one.who,
                             .share = {static_cast<float>(share[0]), static_cast<float>(share[1]), static_cast<float>(share[2])},
                             .out = {static_cast<float>(contact.outward.x), static_cast<float>(contact.outward.y),
                                     static_cast<float>(contact.outward.z)},
                             .least = static_cast<float>(dot(contact.outward, place) - contact.distance + least)});
                    }
                }
            }
            // Cloth that goes right through the body, as it was arranged or carried there, is let out by its lengths.
            one.through = through;
            if (through) {
                planes.resize(first);
            }
            one.planes = static_cast<uint32_t>(planes.size() - first);
        }
    }
    m_nearSkin[piece].swap(planes);
}

// How far each particle is from the nearest free edge of its garment, along the cloth.
void Solver::measureFromEdge() {
    m_fromEdge.assign(m_cloth.at.size(), std::numeric_limits<double>::infinity());
    std::vector<std::vector<std::pair<uint32_t, double>>> beside(m_cloth.at.size());
    for (const Link& edge : m_edges) {
        beside[edge.a].emplace_back(edge.b, edge.rest), beside[edge.b].emplace_back(edge.a, edge.rest);
    }
    std::vector<char> sewn(m_cloth.at.size(), 0);
    for (const Thread& thread : m_threads) {
        beside[thread.a].emplace_back(thread.b, 0.0), beside[thread.b].emplace_back(thread.a, 0.0);
        sewn[thread.a] = sewn[thread.b] = 1;
    }
    std::vector<std::pair<uint32_t, uint32_t>> sides;
    for (const std::vector<OverSkin>& of : m_overSkin) {
        for (const OverSkin& one : of) {
            for (std::size_t k = 0; k < 3; ++k) {
                sides.emplace_back(std::minmax(one.who[k], one.who[(k + 1) % 3]));
            }
        }
    }
    std::ranges::sort(sides);
    std::priority_queue<std::pair<double, uint32_t>, std::vector<std::pair<double, uint32_t>>, std::greater<>> next;
    for (std::size_t n = 0; n < sides.size(); ++n) {
        const auto [a, b] = sides[n];
        const bool ofOne = (n == 0 || sides[n - 1] != sides[n]) && (n + 1 == sides.size() || sides[n + 1] != sides[n]);
        if (!ofOne || (sewn[a] != 0 && sewn[b] != 0)) {
            continue;
        }
        for (const uint32_t i : {a, b}) {
            m_fromEdge[i] = 0.0, next.emplace(0.0, i);
        }
    }
    while (!next.empty()) {
        const auto [far, i] = next.top();
        next.pop();
        if (far > m_fromEdge[i]) {
            continue;
        }
        for (const auto& [other, rest] : beside[i]) {
            if (far + rest < m_fromEdge[other]) {
                m_fromEdge[other] = far + rest, next.emplace(far + rest, other);
            }
        }
    }
}

// Cloth that starts with an arm right through it has a strap on the arm's far side, between the arm and an edge of the
// cloth. Its lengths pull it straight at the arm, and the arm's skin puts it back: it would stay so for ever, several times
// its length. The end of such a side that is nearer to an edge is led through the arm, to where the other end lies, and so
// each after the one before it, also a short side with an end deep inside: that end is held there by those that are not led yet.
// One that stands still is not led, and leads.
void Solver::lead(uint32_t a,
                  uint32_t b,
                  double longest) {
    const bool first =
        m_cloth.lightness[b] == 0.0 || (m_cloth.lightness[a] > 0.0 && std::pair{m_fromEdge[a], a} < std::pair{m_fromEdge[b], b});
    const uint32_t led = first ? a : b;
    const uint32_t by = first ? b : a;
    if (length(m_cloth.at[a] - m_cloth.at[b]) < ledWhenPulled * longest && !isDeepInside(led) && !isDeepInside(by)) {
        return;
    }
    Led& one = m_led[led];
    if (one.by != none || one.times > ledForAtMost || m_cloth.lightness[led] == 0.0) {
        return;
    }
    if (m_led[by].by != none) {
        one.by = by, one.out = m_led[by].out;
        return;
    }
    const Contact contact = m_skin->contact(m_cloth.at[by]);
    if (contact.distance > 0.0 && contact.distance < nearlyBeside) {
        one.by = by, one.out = contact.outward;
    }
}

// Not of cloth that was put inside: that comes out the nearest way.
bool Solver::isDeepInside(uint32_t i) const { return m_comesOut[i] == 0 && m_skin->contact(m_cloth.at[i]).distance < -deepInside; }

// A triangle pulled long through the body, as from an armpit's one side to its other, or that reaches deep into it, has a corner caught there. Planes
// under the triangles beside it would hold that corner where it is: they let go until the cloth's lengths brought it out.
void Solver::findCaught() {
    constexpr std::uint8_t pulled = 2;
    constexpr std::uint8_t pulledByItsSeam = 3;  // by a triangle that is pulled long, or by a seam with the body between its sides
    m_caught.assign(m_cloth.at.size(), 0);
    for (std::vector<OverSkin>& of : m_overSkin) {
        for (OverSkin& one : of) {
            const Vec3 a = m_cloth.at[one.who[0]];
            const Vec3 b = m_cloth.at[one.who[1]];
            const Vec3 c = m_cloth.at[one.who[2]];
            // Until it is out: held again as soon as it is shorter, it would go to and fro, a cuff on a hand for ever.
            const auto isCaught = [&] {
                return std::max({length(b - a), length(c - b), length(a - c)}) >= pulledLong * one.longest ||
                       std::ranges::any_of(one.who, [&](uint32_t i) { return isDeepInside(i); });
            };
            one.letGo = one.through && (one.letGo || isCaught());
            if (!one.letGo) {
                continue;
            }
            for (std::size_t k = 0; k < 3; ++k) {
                m_caught[one.who[k]] = pulled, lead(one.who[k], one.who[(k + 1) % 3], one.longest);
            }
        }
    }
    for (std::size_t i = 0; i < m_comesOut.size(); ++i) {
        m_caught[i] = std::max(m_caught[i], m_comesOut[i]);
    }
    m_ledNow.clear();
    for (uint32_t i = 0; i < m_led.size(); ++i) {
        Led& one = m_led[i];
        if (one.by == none) {
            continue;
        }
        m_ledNow.push_back(i);
        m_caught[i] = std::max(m_caught[i], std::uint8_t{1});
        const bool there = m_skin->contact(m_cloth.at[i]).distance > m_distanceFromBody / 2.0 &&
                           dot(m_cloth.at[i] - m_cloth.at[one.by], one.out) > -nearlyBeside;
        ++one.times;
        if (there || ++one.now > ledAtOnce || one.times > ledForAtMost) {
            one.by = none, one.now = 0;
        }
    }
    // And a stitch whose sides have not met: held off the skin, they never would. If it hangs open with the body between its two
    // sides once its garment is drawn in, it pulls them through as cloth that is pulled long is pulled. Not at the very moment it
    // is drawn in: most still find their way round then, and a sleeve's seam was pulled through the shoulder to the wrong side.
    constexpr double hangsOpenAfter = 0.04;  // s
    const auto hangsOpen = [&](const Thread& thread) {
        const double since = m_drawnInAt[m_cloth.panelOf[thread.a]];
        return since >= 0.0 && m_time - since >= hangsOpenAfter;
    };
    for (const Thread& thread : m_threads) {
        if (!thread.holds || gapOf(thread) <= joinedWithin) {
            continue;
        }
        const Vec3 one = m_cloth.at[thread.b];
        const Vec3 other = sewnTo(thread);
        const std::uint8_t how =
            hangsOpen(thread) && m_skin->contact((one + other) * 0.5).distance < 0.0 ? pulledByItsSeam : std::uint8_t{1};
        for (const uint32_t i : {thread.a, thread.b}) {
            m_caught[i] = std::max(m_caught[i], how);
        }
    }
    // Cloth that is pulled long has to get past the middle of an arm at once, or the skin puts it back: held to its room, it
    // stayed on the far side, twice as long as it was cut. Beside another layer it is held all the same, and so is cloth that
    // is only led or brought out: let go, a rolled sheet went through its own turns, and a cuff to and fro through a sleeve.
    for (std::size_t i = 0; i < m_caught.size(); ++i) {
        if (m_caught[i] >= pulled) {
            m_contact.letGoOf(i, m_caught[i] == pulledByItsSeam);
        }
    }
    // A point of a seam is let go as a whole: held by its other side, it would stay caught.
    for (std::size_t n = 0, from = 0; n < m_joinedEnds.size(); from = m_joinedEnds[n++]) {
        const std::span<const uint32_t> point = std::span(m_joined).subspan(from, m_joinedEnds[n] - from);
        if (std::ranges::any_of(point, [&](uint32_t i) { return m_caught[i] != 0; })) {
            for (const uint32_t i : point) {
                m_caught[i] = 1;
            }
        }
    }
}

void Solver::keepOffSkin(std::size_t piece,
                         Lift lift) {
    for (const Plane& plane : m_nearSkin[piece]) {
        if ((m_caught[plane.who[0]] | m_caught[plane.who[1]] | m_caught[plane.who[2]]) != 0) {
            continue;
        }
        const Vec3 out{plane.out[0], plane.out[1], plane.out[2]};
        double along = -plane.least;
        for (std::size_t k = 0; k < 3; ++k) {
            along += plane.share[k] * dot(m_cloth.at[plane.who[k]], out);
        }
        if (along >= 0.0) {
            continue;
        }
        double light = 0.0;
        double most = 0.0;
        for (std::size_t k = 0; k < 3; ++k) {
            const double each = m_cloth.lightness[plane.who[k]] * plane.share[k];
            light += each * plane.share[k], most = std::max(most, each);
        }
        if (light <= 0.0) {
            continue;
        }
        light = std::max(light, most * most / (4.0 * light));  // beside a corner that stands still
        for (std::size_t k = 0; k < 3; ++k) {
            const uint32_t i = plane.who[k];
            const double by = -along * m_cloth.lightness[i] * plane.share[k] / light;
            m_cloth.at[i] = m_cloth.at[i] + out * by;
            if (lift == Lift::ForNow) {
                m_lifted[i] = m_lifted[i] + out * by;
                continue;
            }
            m_cloth.pushedOut[i] = m_cloth.pushedOut[i] + out * by;
            m_cloth.pressed[i] += by;
        }
    }
}

// Not while the pieces are still on their way to each other: held off the skin between its particles then, a seam ends
// caught in an armpit.
bool Solver::keepsOffSkin(std::size_t piece) const { return areSeamsNearlyShut(m_pieces[piece].panel); }

void Solver::findPlanes(const Now& now) {
    // To a tenth of a millimetre: near enough beside planeGoodFor, and short in a file.
    const auto near = [](Vec3 at) {
        return Vec3{std::round(at.x * 100.0) / 100.0, std::round(at.y * 100.0) / 100.0, std::round(at.z * 100.0) / 100.0};
    };
    const auto isLookedFor = [&](std::size_t piece) { return keepsOffSkin(piece) && m_skinIsFound[m_pieces[piece].panel] != 0; };
    for (std::size_t panel = 0; panel < m_skinIsFound.size(); ++panel) {
        if (m_firstOf[panel] == none) {
            continue;
        }
        if (m_out[panel] != 0 && m_skinIsFound[panel] != 0) {  // found anew once the panel takes part again
            m_skinIsFound[panel] = 0;
            for (std::size_t piece = 0; piece < m_pieces.size(); ++piece) {
                if (m_pieces[piece].panel != panel) {
                    continue;
                }
                m_nearSkin[piece].clear();
                for (OverSkin& one : m_overSkin[piece]) {
                    one.goodFor = -1.0, one.planes = 0;
                }
            }
        }
        if (m_out[panel] == 0 && m_skinIsFound[panel] == 0 && areSeamsNearlyShut(static_cast<uint32_t>(panel))) {
            for (std::size_t i = m_firstOf[panel]; i < m_firstOf[panel] + m_positions[panel].size(); ++i) {
                m_skinFoundAt[i] = near(m_cloth.at[i]), m_skinAt[i].isKnown = false;
            }
            m_skinIsFound[panel] = 1;
        }
    }
    for (const std::vector<uint32_t>* some : {&m_strips, &m_borders}) {
        onEach(*some, [&](std::size_t piece, PartTimes&) {
            if (!isLookedFor(piece)) {
                return;
            }
            if (std::ranges::any_of(m_overSkin[piece], [](const OverSkin& one) { return one.goodFor < 0.0; })) {
                findSkin(piece, *now.field);  // where the cloth was
            }
            for (const OverSkin& one : m_overSkin[piece]) {
                if (std::ranges::any_of(one.who, [&](uint32_t i) {
                        const Vec3 went = m_cloth.at[i] - m_skinFoundAt[i];
                        return dot(went, went) > one.goodFor * one.goodFor;
                    })) {
                    for (const uint32_t i : one.who) {
                        m_movedOn[i] = 1;
                    }
                }
            }
        });
    }
    if (std::ranges::contains(m_movedOn, std::uint8_t{1})) {
        for (std::size_t i = 0; i < m_movedOn.size(); ++i) {
            if (m_movedOn[i] != 0) {
                m_skinFoundAt[i] = near(m_cloth.at[i]), m_skinAt[i].isKnown = false;
            }
        }
        for (const std::vector<uint32_t>* some : {&m_strips, &m_borders}) {
            onEach(*some, [&](std::size_t piece, PartTimes&) {
                if (isLookedFor(piece)) {
                    findSkin(piece, *now.field);
                }
            });
        }
        std::ranges::fill(m_movedOn, std::uint8_t{0});
    }
    findCaught();
}

// A seam draws a shirt under the skin at a shoulder, and the body pushes it out again last of all (step). A jacket laid on it
// while it was in there had it pushed through itself then, in every sub-step, and never rested. So where garments are worn over
// each other, cloth is laid on cloth where the body will have it. It is put back after that: pushed out twice, cloth pinned
// under the skin is pulled long. Not while seams are drawn shut: a tight sleeve sewn over another would find no way round it.
bool Solver::liftOffSkin() {
    if (m_cloth.worn.empty() || sewing()) {
        return false;
    }
    for (const std::vector<uint32_t>* some : {&m_strips, &m_borders}) {
        onEach(*some, [&](std::size_t piece, PartTimes&) {
            if (keepsOffSkin(piece)) {
                keepOffSkin(piece, Lift::ForNow);
            }
        });
    }
    return true;
}

void Solver::putBack() {
    for (const std::vector<uint32_t>* some : {&m_strips, &m_borders}) {
        onEach(*some, [&](std::size_t piece, PartTimes&) {
            if (!keepsOffSkin(piece)) {
                return;
            }
            for (const Plane& plane : m_nearSkin[piece]) {
                for (const uint32_t i : plane.who) {
                    m_cloth.at[i] = m_cloth.at[i] - std::exchange(m_lifted[i], Vec3{});
                }
            }
        });
    }
}

void Solver::keepToPlanes() {
    for (const std::vector<uint32_t>* some : {&m_strips, &m_borders}) {
        onEach(*some, [&](std::size_t piece, PartTimes&) {
            if (keepsOffSkin(piece)) {
                keepOffSkin(piece, Lift::ForGood);
            }
        });
    }
    // Each side of a seam lies on planes of its own, and is held back by them as the one point it is.
    for (std::size_t n = 0, from = 0; n < m_joinedEnds.size(); from = m_joinedEnds[n++]) {
        const std::span<const uint32_t> point = std::span(m_joined).subspan(from, m_joinedEnds[n] - from);
        Vec3 pushed{};
        double pressed = 0.0;
        for (const uint32_t i : point) {
            pushed = pushed + m_cloth.pushedOut[i], pressed += m_cloth.pressed[i];
        }
        const double part = 1.0 / static_cast<double>(point.size());
        for (const uint32_t i : point) {
            m_cloth.pushedOut[i] = pushed * part, m_cloth.pressed[i] = pressed * part;
        }
    }
}

// Cloth beside a stitch through layers stays on the side of the other cloth that the stitch holds it on: a
// layer sewn under the cloth that shows does not show through it beside the stitch. A particle of the one
// is kept on its side of a triangle of the other, and a side of the one on its side of a side of the other:
// two layers a millimetre apart, of triangles that do not match, cross at their sides while every particle
// is on its side.
void Solver::keepLayersInOrder(bool lookAtAll) {
    // A pair in its order is looked at through the step only if it could get out of order during it: it is
    // within `sure` of that, or as much nearer as the two come towards each other in two steps at the speed
    // they have. The others, most of them in cloth at rest, cost one look a step.
    constexpr double sure = 0.03_cm;
    constexpr double twoSteps = 2.0 * stepSeconds;
    m_putInOrder.clear();
    if (m_layered.empty() && m_layeredSides.empty()) {
        return;
    }
    // How much each stitch says of the order just now: nothing if it is open, or on a fold, where the cloth has no one way
    // (findFront) and no side to stay on, and more the flatter the cloth is there. Switched on and off at a limit, what it
    // says moved the cloth past the limit and back, and a stitched-down pleat beside a waistband went to and fro for good.
    m_says.assign(m_threads.size(), 0.0);
    for (std::size_t n = 0; n < m_threads.size(); ++n) {
        const Thread& thread = m_threads[n];
        if (thread.under != 0.0 && thread.holds && gapOf(thread) <= joinedWithin) {
            m_says[n] = std::clamp((length(thread.front) - 0.9) / 0.1, 0.0, 1.0);
        }
    }
    // Less and less from a quarter of the way to the border on, where the one does not lie over the other any more. Pushed
    // whole up to there and not at all past it, layers that other cloth keeps out of order were thrown to and fro for good.
    const auto within = [](double in) { return std::min(1.0, 4.0 * in); };
    constexpr double partBack = 0.75;  // of the way back into order at a time: all of it at once, the cloth does not rest
    constexpr double apartAtLeast =
        0.05_cm;  // two layers in their order are left alone from this far apart, or half of what the stitch holds them apart
    const auto apartOf = [&](const Thread& thread) { return std::min(std::abs(thread.under) / 2.0, apartAtLeast); };
    constexpr double nearly = 0.3_cm;  // and of a side: this near to lying over each other out of order, a pair is looked at every time
    const auto setApart = [&](const std::array<uint32_t, 4>& who, const std::array<double, 4>& share, Vec3 way, double push) {
        double all = 0.0;
        for (std::size_t k = 0; k < 4; ++k) {
            all += share[k] * share[k] * m_cloth.lightness[who[k]];
        }
        if (all <= 0.0) {
            return;
        }
        for (std::size_t k = 0; k < 4; ++k) {
            m_cloth.at[who[k]] = m_cloth.at[who[k]] + way * (push * share[k] * m_cloth.lightness[who[k]] / all);
        }
        m_putInOrder.push_back({who, share, way, push, all});
    };
    // Whether the two sides lie over each other, or nearly; out of order, they are moved apart if `moves` says so.
    const auto sides = [&](const LayeredSides& one, bool moves) {
        if (m_says[one.thread] <= 0.0) {
            return false;
        }
        const Thread& thread = m_threads[one.thread];
        // Towards the front of the cloth at the stitch for a layer held under it, towards its back for one held over.
        const Vec3 up = thread.front * ((thread.under > 0.0 ? 1.0 : -1.0) / length(thread.front));
        // Where one side lies over the other, seen along that way: within both, or it does not.
        const auto flat = [&](Vec3 v) { return v - up * dot(v, up); };
        const Vec3 u0 = m_cloth.at[one.under[0]];
        const Vec3 o0 = m_cloth.at[one.over[0]];
        const Vec3 wholeU = m_cloth.at[one.under[1]] - u0;
        const Vec3 wholeO = m_cloth.at[one.over[1]] - o0;
        const Vec3 u = flat(wholeU);
        const Vec3 o = flat(wholeO);
        const Vec3 between = flat(u0 - o0);
        const double uu = dot(u, u);
        const double oo = dot(o, o);
        const double uo = dot(u, o);
        const double ub = dot(u, between);
        const double ob = dot(o, between);
        const double det = uu * oo - uo * uo;
        if (det <= 1e-9 * uu * oo) {
            return false;  // side by side, or one of them has no length seen that way
        }
        const double s = (uo * ob - oo * ub) / det;
        const double t = (uu * ob - uo * ub) / det;
        if (s <= -nearly || s >= 1.0 + nearly || t <= -nearly || t >= 1.0 + nearly) {
            return false;
        }
        const double short_ = apartOf(thread) - dot(o0 + wholeO * t - u0 - wholeU * s, up);
        const double notTooFar =
            std::min(1.0, (4.0 * std::abs(thread.under) + 0.5 - short_) / 0.3);  // further than that it is no layer of this stitch
        if (notTooFar <= 0.0) {
            return false;
        }
        if (lookAtAll && short_ <= -sure) {
            const double nearing = dot(m_cloth.speed[one.under[0]] * (1.0 - s) + m_cloth.speed[one.under[1]] * s -
                                           m_cloth.speed[one.over[0]] * (1.0 - t) - m_cloth.speed[one.over[1]] * t,
                                       up);
            if (short_ <= -std::min(nearly, sure + twoSteps * std::max(nearing, 0.0))) {
                return false;
            }
        }
        if (!moves || short_ <= 0.0 || s <= 0.0 || s >= 1.0 || t <= 0.0 || t >= 1.0) {
            return true;
        }
        // Where two that are nearly side by side cross, as the two rows of a stitched-down pleat are, a hair decides: a turn by one
        // degree moves it by a quarter of a side. Pushed whole there, the edge of the pleat trembled for good.
        constexpr double crossing = 0.09;  // square of the sine of the angle between them from which on it is sure where: 17 degrees
        const double howSure = std::min(1.0, det / (crossing * uu * oo));
        const double push = partBack * short_ * within(std::min({s, 1.0 - s, t, 1.0 - t})) * m_says[one.thread] * notTooFar * howSure;
        setApart({one.under[0], one.under[1], one.over[0], one.over[1]}, {s - 1.0, -s, 1.0 - t, t}, up, push);
        return true;
    };
    // The same of a particle and a triangle.
    const auto particle = [&](const Layered& one, bool moves) {
        if (m_says[one.thread] <= 0.0) {
            return false;
        }
        const Thread& thread = m_threads[one.thread];
        const Vec3 p0 = m_cloth.at[one.face[0]];
        const Vec3 p1 = m_cloth.at[one.face[1]];
        const Vec3 p2 = m_cloth.at[one.face[2]];
        const Vec3 front = cross(p1 - p0, p2 - p0);
        const double size = length(front);
        if (size < 1e-12) {
            return false;
        }
        const Vec3 facing = front * (1.0 / size);
        // A triangle turned away from the cloth at the stitch is not the cloth the stitch holds the layer under.
        const double sameWay = std::min(1.0, (dot(facing, thread.front) - 0.7) / 0.1);
        if (sameWay <= 0.0) {
            return false;
        }
        const Vec3 from = m_cloth.at[one.particle] - p0;
        // Behind the cloth for a stitch that holds its particle under it, in front for one that holds it over.
        const double side = thread.under > 0.0 ? -1.0 : 1.0;
        const double short_ = apartOf(thread) - side * dot(from, facing);
        if (lookAtAll && short_ <= -nearly) {
            return false;
        }
        // Where the particle is over the triangle: outside it, the triangle says nothing of the cloth there.
        const Vec3 on = from - facing * dot(from, facing);
        const double b1 = dot(cross(on, p2 - p0), facing) / size;
        const double b2 = dot(cross(p1 - p0, on), facing) / size;
        const double b0 = 1.0 - b1 - b2;
        if (b0 < -nearly || b1 < -nearly || b2 < -nearly) {
            return false;
        }
        if (lookAtAll && short_ <= -sure) {
            const double nearing = -side * dot(m_cloth.speed[one.particle] - m_cloth.speed[one.face[0]] * b0 -
                                                   m_cloth.speed[one.face[1]] * b1 - m_cloth.speed[one.face[2]] * b2,
                                               facing);
            if (short_ <= -(sure + twoSteps * std::max(nearing, 0.0))) {
                return false;
            }
        }
        if (!moves || short_ <= 0.0 || b0 < 0.0 || b1 < 0.0 || b2 < 0.0) {
            return true;
        }
        const double push = partBack * short_ * within(std::min({b0, b1, b2})) * m_says[one.thread] * sameWay;
        setApart({one.particle, one.face[0], one.face[1], one.face[2]}, {side, -side * b0, -side * b1, -side * b2}, facing, push);
        return true;
    };
    if (lookAtAll) {
        // A garment has tens of thousands of pairs and a few hundred that are near: those are found on all the cores,
        // where nothing is moved, and only they are then moved, one after another.
        const auto near = [this](const auto& pairs, const auto& look, std::vector<uint32_t>& now) {
            emptied(m_nearIn, std::max<std::size_t>(2048, std::bit_ceil(pairs.size() / stretchesOf(pairs.size()) + 1)));
            inStretches(pairs.size(), [&](std::size_t from, std::size_t to, std::size_t stretch) {
                for (std::size_t n = from; n < to; ++n) {
                    if (look(pairs[n], false)) {
                        m_nearIn[stretch].push_back(static_cast<uint32_t>(n));
                    }
                }
            });
            putTogether(m_nearIn, now, pairs.size());
            std::erase_if(now, [&](uint32_t n) { return !look(pairs[n], true); });
        };
        near(m_layeredSides, sides, m_layeredSidesNow);
        near(m_layered, particle, m_layeredNow);
        return;
    }
    for (const uint32_t n : m_layeredSidesNow) {
        sides(m_layeredSides[n], true);
    }
    for (const uint32_t n : m_layeredNow) {
        particle(m_layered[n], true);
    }
}

// Two layers put back in their order a millimetre at once would fly on by that: the edge of a pleat below its last stitch was
// thrown, fell back out of order and was thrown again, for good. So what is left of it as speed at the end of the sub-step is
// taken away. What only answered to the pull of folds and lengths has left none: layers that lean on their order rest so.
void Solver::takeSpeedOfOrder(double seconds) {
    for (const PutInOrder& one : m_putInOrder) {
        double parting = 0.0;
        for (std::size_t k = 0; k < 4; ++k) {
            parting += one.share[k] * dot(m_cloth.speed[one.who[k]], one.way);
        }
        const double lost = std::clamp(parting, 0.0, one.by / seconds);
        if (lost == 0.0) {
            continue;
        }
        for (std::size_t k = 0; k < 4; ++k) {
            m_cloth.speed[one.who[k]] =
                m_cloth.speed[one.who[k]] - one.way * (lost * one.share[k] * m_cloth.lightness[one.who[k]] / one.all);
        }
    }
}

// Of each panel, the garment it is of: the first of the panels that seams join it to.
void Solver::findGarments() {
    m_garmentOf.resize(m_firstOf.size());
    std::ranges::iota(m_garmentOf, uint32_t{0});
    const auto first = [&](uint32_t panel) {
        while (m_garmentOf[panel] != panel) {
            panel = m_garmentOf[panel] = m_garmentOf[m_garmentOf[panel]];
        }
        return panel;
    };
    // Also by a seam between two frozen panels, which holds nothing: a frozen garment is still one.
    for (const Thread& thread : m_threads) {
        if (const uint32_t a = m_cloth.panelOf[thread.a], b = m_cloth.panelOf[thread.b]; !m_out[a] && !m_out[b]) {
            m_garmentOf[first(a)] = first(b);
        }
    }
    for (uint32_t panel = 0; panel < m_garmentOf.size(); ++panel) {
        m_garmentOf[panel] = first(panel);
    }
}

void Solver::listWhatTurns() {
    m_turns.clear();
    if (!sewing()) {
        return;
    }
    // A garment with cloth that is draped already is held by the body's friction there, and is left as it is.
    m_garments.assign(m_firstOf.size(), {});
    for (std::size_t i = 0; i < m_cloth.at.size(); ++i) {
        if (m_cloth.draped[i] && !m_out[m_cloth.panelOf[i]]) {
            m_garments[m_garmentOf[m_cloth.panelOf[i]]].draped = true;
        }
    }
    for (uint32_t i = 0; i < m_cloth.at.size(); ++i) {
        const uint32_t garment = m_garmentOf[m_cloth.panelOf[i]];
        if (m_cloth.lightness[i] != 0.0 && !m_out[m_cloth.panelOf[i]] && m_cloth.isSewn(i) && !m_garments[garment].draped) {
            m_turns.push_back({i, garment, 1.0 / m_cloth.lightness[i]});
        }
    }
}

// While seams are drawn shut the body's friction does not hold the cloth, and a garment that the closing
// seams set turning round the body would go on turning until they are shut: a skirt ends with its side seam
// towards the back. Cloth that is being sewn keeps no turn as a whole round its upright axis: each garment,
// the panels its seams join, about the upright line through its middle.
void Solver::keepFromTurning() {
    // Of the turn, taken away each of the 30 sub-steps of cloth at the default distance: a quarter of it is gone in
    // a step. More disturbs how other garments are sewn (at 5% a seam of the trousers ends on the wrong side of a
    // leg), and so does all of it at once, at the end of a step. Finer cloth, with more sub-steps, loses less in
    // each, and as much in a step.
    constexpr double partOfTheTurn = 0.01;
    const double part =
        m_substeps == subSteps ? partOfTheTurn : 1.0 - std::pow(1.0 - partOfTheTurn, static_cast<double>(subSteps) / m_substeps);
    std::ranges::fill(m_garments, Garment{});
    // As in SelfContact::keepGoing() a core takes a whole sum, in the order of the particles, and keeps it apart while it grows.
    const auto addUp = [&](auto Garment::* sum, auto&& add) {
        for (std::size_t n = 0; n < m_turns.size();) {
            const uint32_t garment = m_turns[n].garment;
            const Garment& of = m_garments[garment];
            auto now = of.*sum;
            for (; n < m_turns.size() && m_turns[n].garment == garment; ++n) {
                add(now, m_turns[n], of);
            }
            m_garments[garment].*sum = now;
        }
    };
    sumsOf(m_turns.size(), 2, [&](std::size_t which) {
        if (which == 0) {
            addUp(&Garment::middle,
                  [&](Vec3& middle, const Turns& it, const Garment&) { middle = middle + m_cloth.at[it.particle] * it.mass; });
        } else {
            addUp(&Garment::moving,
                  [&](Vec3& moving, const Turns& it, const Garment&) { moving = moving + m_cloth.speed[it.particle] * it.mass; });
            addUp(&Garment::heavy, [](double& heavy, const Turns& it, const Garment&) { heavy += it.mass; });
        }
    });
    for (Garment& one : m_garments) {
        if (one.heavy > 0.0) {
            one.middle = one.middle * (1.0 / one.heavy), one.moving = one.moving * (1.0 / one.heavy);
        }
    }
    sumsOf(m_turns.size(), 2, [&](std::size_t which) {
        const auto aside = [&](const Turns& it, const Garment& of) { return m_cloth.at[it.particle] - of.middle; };
        if (which == 0) {
            addUp(&Garment::turn, [&](double& turn, const Turns& it, const Garment& of) {
                const Vec3 speed = m_cloth.speed[it.particle];
                const Vec3 from = aside(it, of);
                turn += it.mass * (from.z * (speed.x - of.moving.x) - from.x * (speed.z - of.moving.z));
            });
        } else {
            addUp(&Garment::spread, [&](double& wide, const Turns& it, const Garment& of) {
                const Vec3 from = aside(it, of);
                wide += it.mass * (from.x * from.x + from.z * from.z);
            });
        }
    });
    for (Garment& one : m_garments) {
        one.round = one.spread < 1e-9 ? 0.0 : part * one.turn / one.spread;
    }
    inStretches(m_turns.size(), [&](std::size_t from, std::size_t to, std::size_t) {
        for (const Turns& it : std::span(m_turns).subspan(from, to - from)) {
            const Garment& one = m_garments[it.garment];
            Vec3& speed = m_cloth.speed[it.particle];
            speed.x -= one.round * (m_cloth.at[it.particle].z - one.middle.z),
                speed.z += one.round * (m_cloth.at[it.particle].x - one.middle.x);
        }
    });
}

//----------------------------------------------------------------------------
// Garments worn over each other. Which side of a cloth is out is known, so cloth of an inner garment that lies outside
// an outer one, or the other way round, is on its wrong side however it came there, and there is one way back.

namespace {

constexpr double looksThrough = 4.0_cm;  // how deep on the wrong side of other cloth a particle is still found
constexpr double looksInside =
    3.9_cm;  // how near the cloth of an inner garment it is asked whether a particle is inside it; less than looksThrough
constexpr double isInside = 0.6;  // of all round: what the cloth round a point inside it fills; at the edge of an opening it is a half
constexpr double looksForOrder = 12.0_cm;  // how far apart two garments may be laid for one to be over the other
constexpr double surelyBehind = 1.5_cm;    // where it is less deep, cloth that faces more to the side is looked at too
constexpr double facesAsMuch = 0.5;        // two pieces of cloth that face the same way as much as this lie over each other
constexpr double sureOfOrder = 0.8;        // of what lies over each other of two garments: so much says which is over
constexpr double besideFrom =
    0.4;  // of as many as lie over each other: with more that face each other, two garments lie beside each other, and none is worn over the other
constexpr double enoughForOrder =
    0.05;                            // of the particles of the smaller of two garments: with fewer over each other, none is over the other
constexpr double besideStill = 0.2;  // of a triangle: a particle that slid no further beside it is still brought back over it
constexpr double backAtATime = 0.15_cm;  // in roomEvery of 30 sub-steps

uint64_t placeOf(long long x,
                 long long y,
                 long long z) {
    return static_cast<uint64_t>((x + 0x80000) & 0xFFFFF) << 40U | static_cast<uint64_t>((y + 0x80000) & 0xFFFFF) << 20U |
           static_cast<uint64_t>((z + 0x80000) & 0xFFFFF);
}
long long cellAt(double at,
                 double cell) {
    return static_cast<long long>(std::floor(std::clamp(at / cell, -5e5, 5e5)));
}

// Where a point lies over a triangle, as shares of its corners, and how far off it along `out`.
struct OverFace {
    std::array<double, 3> share{};
    double off = 0.0;
};
std::optional<OverFace> overFace(Vec3 point,
                                 const std::array<Vec3, 3>& t,
                                 Vec3 out,
                                 double beside) {
    const Vec3 facing = cross(t[1] - t[0], t[2] - t[0]);
    const double twice = dot(facing, facing);
    if (twice < 1e-18) {
        return std::nullopt;
    }
    const Vec3 from = point - t[0];
    const double b = dot(cross(from, t[2] - t[0]), facing) / twice;
    const double c = dot(cross(t[1] - t[0], from), facing) / twice;
    const double a = 1.0 - b - c;
    if (a < -beside || b < -beside || c < -beside) {
        return std::nullopt;
    }
    return OverFace{{a, b, c}, dot(from, out)};
}

}  // namespace

void Solver::findWaysOut() {
    const std::span<const std::array<uint32_t, 3>> faces = m_contact.faces();
    m_waysOut.resize(faces.size());
    inStretches(faces.size(), [&](std::size_t from, std::size_t to, std::size_t) {
        for (std::size_t f = from; f < to; ++f) {
            const std::array<uint32_t, 3>& t = faces[f];
            m_waysOut[f] =
                cross(m_cloth.at[t[1]] - m_cloth.at[t[0]], m_cloth.at[t[2]] - m_cloth.at[t[0]]) * m_cloth.facesOut[m_cloth.panelOf[t[0]]];
        }
    });
    m_cloth.out.resize(m_cloth.at.size());
    inStretches(m_cloth.at.size(), [&](std::size_t from, std::size_t to, std::size_t) {
        for (std::size_t i = from; i < to; ++i) {
            Vec3 out{};
            for (const uint32_t face : m_contact.facesAt(i)) {
                out = out + m_waysOut[face];
            }
            m_cloth.out[i] = out;
        }
    });
    // The two sides of a shut seam are one cloth, and face one way there.
    for (const Thread& thread : m_threads) {
        if (thread.holds && thread.under == 0.0 && gapOf(thread) <= closedWithin) {
            m_cloth.out[thread.a] = m_cloth.out[thread.b] = m_cloth.out[thread.a] + m_cloth.out[thread.b];
        }
    }
    inStretches(m_cloth.at.size(), [&](std::size_t from, std::size_t to, std::size_t) {
        for (std::size_t i = from; i < to; ++i) {
            m_cloth.out[i] = normalized(m_cloth.out[i]);
        }
    });
}

// Inside is where the solid angle the garment's triangles fill, seen from the point (the winding number), is most of all round.
bool Solver::isInsideOf(Vec3 at,
                        uint32_t garment) const {
    constexpr double seenAsOne = 2.0;  // of a patch's reach: from further off it is seen as one
    constexpr double sureBy = 0.1;     // patches seen as one are out by less than that
    double all = 0.0;
    const auto asOne = [&](const Patch& patch) {
        const Vec3 to = patch.middle - at;
        const double squared = dot(to, to);
        if (squared <= seenAsOne * seenAsOne * patch.reach * patch.reach) {
            return false;
        }
        all += dot(patch.facing, to) / (4.0 * squared * std::sqrt(squared));
        return true;
    };
    const auto add = [&](const Patch& patch) {
        if (asOne(patch)) {
            return;
        }
        for (uint32_t n = patch.first; n < patch.last; ++n) {
            const uint32_t face = m_facesByPlace[n].second;
            const std::array<uint32_t, 3>& t = m_contact.faces()[face];
            const Vec3 a = m_cloth.at[t[0]] - at;
            const Vec3 b = m_cloth.at[t[1]] - at;
            const Vec3 c = m_cloth.at[t[2]] - at;
            const double la = length(a);
            const double lb = length(b);
            const double lc = length(c);
            const double high = dot(a, cross(b, c));
            const double wide = la * lb * lc + dot(a, b) * lc + dot(b, c) * la + dot(c, a) * lb;
            // Half the solid angle is the angle of (wide, high). A small one by its series, which is right to a millionth.
            const double slope = high / wide;
            const double angle = wide > 0.0 && std::abs(slope) < 0.1 ? slope * (1.0 - slope * slope * (1.0 / 3.0 - slope * slope / 5.0))
                                                                     : std::atan2(high, wide);
            all += m_cloth.facesOut[m_cloth.panelOf[t[0]]] * angle;
        }
    };
    const auto partOfAllRound = [&] { return all / (2.0 * std::numbers::pi); };
    for (const Patch& whole : m_wholes) {
        if (whole.garment != garment || asOne(whole)) {
            continue;
        }
        for (uint32_t which = whole.first; which < whole.last; ++which) {
            add(m_patches[m_patchesOfWholes[which]]);
        }
    }
    if (std::abs(partOfAllRound() - isInside) > sureBy) {
        return partOfAllRound() > isInside;
    }
    all = 0.0;
    for (const Patch& patch : m_patches) {
        if (patch.garment == garment) {
            add(patch);
        }
    }
    return partOfAllRound() > isInside;
}

std::optional<Solver::OffFace> Solver::offFace(const WrongSide& one) const {
    const std::array<uint32_t, 3>& t = m_contact.faces()[one.face];
    const std::array<Vec3, 3> at{m_cloth.at[t[0]], m_cloth.at[t[1]], m_cloth.at[t[2]]};
    if (one.inside) {
        const std::array<double, 4> share = nearestOf({.who = {one.particle, t[0], t[1], t[2]}}, m_cloth.at).share;
        const Vec3 from = m_cloth.at[one.particle] + at[0] * share[1] + at[1] * share[2] + at[2] * share[3];
        return OffFace{{-share[1], -share[2], -share[3]}, *one.inside, dot(from, *one.inside)};
    }
    const Vec3 back = normalized(cross(at[1] - at[0], at[2] - at[0])) * (m_cloth.facesOut[m_cloth.panelOf[t[0]]] * one.way);
    const std::optional<OverFace> on = overFace(m_cloth.at[one.particle], at, back, besideStill);
    if (!on) {
        return std::nullopt;
    }
    return OffFace{on->share, back, on->off};
}

void Solver::sortFaces(double cell) {
    const std::span<const std::array<uint32_t, 3>> faces = m_contact.faces();
    m_cell = cell;
    m_facesByPlace.clear();
    m_outOfFace.resize(faces.size());
    for (uint32_t f = 0; f < faces.size(); ++f) {
        const std::array<uint32_t, 3>& t = faces[f];
        const uint32_t panel = m_cloth.panelOf[t[0]];
        const Vec3 a = m_cloth.at[t[0]];
        const Vec3 b = m_cloth.at[t[1]];
        const Vec3 c = m_cloth.at[t[2]];
        const Vec3 out = cross(b - a, c - a) * m_cloth.facesOut[panel];
        m_outOfFace[f] = normalized(out);
        const Vec3 middle = (a + b + c) * (1.0 / 3.0);
        if (m_out[panel] == 0 && somewhere(middle)) {
            m_facesByPlace.emplace_back(placeOf(cellAt(middle.x, cell), cellAt(middle.y, cell), cellAt(middle.z, cell)), f);
        }
    }
    std::ranges::sort(m_facesByPlace, {}, [&](const auto& one) {
        return std::tuple{one.first, m_garmentOf[m_cloth.panelOf[faces[one.second][0]]], one.second};
    });
    m_patches.clear();
    for (uint32_t n = 0; n < m_facesByPlace.size(); ++n) {
        const std::array<uint32_t, 3>& t = faces[m_facesByPlace[n].second];
        const uint32_t garment = m_garmentOf[m_cloth.panelOf[t[0]]];
        if (n == 0 || m_facesByPlace[n - 1].first != m_facesByPlace[n].first || m_patches.back().garment != garment) {
            m_patches.push_back({.place = m_facesByPlace[n].first, .garment = garment, .first = n, .middle = {}, .facing = {}});
        }
        Patch& patch = m_patches.back();
        patch.last = n + 1;
        patch.middle = patch.middle + (m_cloth.at[t[0]] + m_cloth.at[t[1]] + m_cloth.at[t[2]]) * (1.0 / 3.0);
        patch.facing = patch.facing + cross(m_cloth.at[t[1]] - m_cloth.at[t[0]], m_cloth.at[t[2]] - m_cloth.at[t[0]]) *
                                          m_cloth.facesOut[m_cloth.panelOf[t[0]]];
    }
    for (Patch& patch : m_patches) {
        patch.middle = patch.middle * (1.0 / (patch.last - patch.first));
        for (uint32_t n = patch.first; n < patch.last; ++n) {
            for (const uint32_t corner : faces[m_facesByPlace[n].second]) {
                patch.reach = std::max(patch.reach, length(m_cloth.at[corner] - patch.middle));
            }
        }
    }
    // Patches near each other are again seen as one from afar.
    constexpr double cellsOfWhole = 3.0;
    m_byWhole.clear();
    for (uint32_t n = 0; n < m_patches.size(); ++n) {
        const Vec3 at = m_patches[n].middle * (1.0 / (cellsOfWhole * cell));
        m_byWhole.emplace_back(placeOf(cellAt(at.x, 1.0), cellAt(at.y, 1.0), cellAt(at.z, 1.0)), n);
    }
    std::ranges::sort(m_byWhole, {}, [&](const auto& one) { return std::tuple{m_patches[one.second].garment, one.first, one.second}; });
    m_wholes.clear();
    m_patchesOfWholes.clear();
    for (const auto& [place, n] : m_byWhole) {
        const Patch& patch = m_patches[n];
        const auto which = static_cast<uint32_t>(m_patchesOfWholes.size());
        if (m_wholes.empty() || m_wholes.back().place != place || m_wholes.back().garment != patch.garment) {
            m_wholes.push_back({.place = place, .garment = patch.garment, .first = which, .middle = {}, .facing = {}});
        }
        Patch& whole = m_wholes.back();
        m_patchesOfWholes.push_back(n);
        whole.last = which + 1;
        whole.middle = whole.middle + patch.middle;
        whole.facing = whole.facing + patch.facing;
    }
    for (Patch& whole : m_wholes) {
        whole.middle = whole.middle * (1.0 / (whole.last - whole.first));
        for (uint32_t which = whole.first; which < whole.last; ++which) {
            const Patch& patch = m_patches[m_patchesOfWholes[which]];
            whole.reach = std::max(whole.reach, length(patch.middle - whole.middle) + patch.reach);
        }
    }
}

// Those that may be within `within` of the place, a cell of sortFaces() at most, of a garment that wanted() takes.
template <class Wanted, class Each>
void Solver::facesNear(Vec3 at,
                       const double& within,
                       const Wanted& wanted,
                       const Each& each) const {
    const long long x = cellAt(at.x, m_cell);
    const long long y = cellAt(at.y, m_cell);
    const long long z = cellAt(at.z, m_cell);
    for (long long i = x - 1; i <= x + 1; ++i) {
        for (long long j = y - 1; j <= y + 1; ++j) {
            const uint64_t last = placeOf(i, j, z + 1);
            for (auto patch = std::ranges::lower_bound(m_patches, placeOf(i, j, z - 1), {}, &Patch::place);
                 patch != m_patches.end() && patch->place <= last; ++patch) {
                const Vec3 to = patch->middle - at;
                if (const double reach = patch->reach + within; dot(to, to) > reach * reach || !wanted(patch->garment)) {
                    continue;
                }
                for (uint32_t n = patch->first; n < patch->last; ++n) {
                    each(m_facesByPlace[n].second);
                }
            }
        }
    }
}

// Panels sewn together are a garment. The one laid outside another, where the two lie over each other, is worn over it; laid
// partly through it, the one put on later is.
void Solver::findWhatIsWornOver() {
    const std::size_t panels = m_firstOf.size();
    const std::span<const std::array<uint32_t, 3>> faces = m_contact.faces();
    std::vector<int> worn(panels * panels, 0);  // of each two garments
    m_cloth.facesOut.assign(panels, 1.0);
    if (m_skin) {
        std::vector<double> out(panels, 0.0);
        std::vector<double> looked(panels, 0.0);
        std::vector<std::optional<double>> outward(faces.size());
        inStretches(faces.size(), [&](std::size_t from, std::size_t to, std::size_t) {
            for (std::size_t f = from; f < to; ++f) {
                const Vec3 a = m_cloth.at[faces[f][0]];
                const Vec3 b = m_cloth.at[faces[f][1]];
                const Vec3 c = m_cloth.at[faces[f][2]];
                const Contact contact = m_skin->contact((a + b + c) * (1.0 / 3.0));
                if (contact.distance <= 1e6) {
                    outward[f] = dot(normalized(cross(b - a, c - a)), contact.outward);
                }
            }
        });
        for (std::size_t f = 0; f < faces.size(); ++f) {
            if (const std::optional<double>& one = outward[f]) {
                out[m_cloth.panelOf[faces[f][0]]] += *one, looked[m_cloth.panelOf[faces[f][0]]] += 1.0;
            }
        }
        for (std::size_t p = 0; p < panels; ++p) {
            if (out[p] < -0.3 * looked[p]) {
                m_cloth.facesOut[p] = -1.0;
            }
        }
    }
    findWaysOut();
    // Patches so small that most are nearly flat: a particle lies over a triangle of one only where it lies over the patch, or
    // beside it by as much as its triangles lean from each other.
    constexpr double smallPatch = 2.0_cm;
    sortFaces(smallPatch);
    struct Lean {
        Vec3 out;
        double
            sine = 1.0,
            least =
                -1.0;  // of how far a triangle leans from `out` at most; and a particle whose way out is less along `out` faces another way than all of them
    };
    std::vector<Lean> leans(m_patches.size());
    inStretches(m_patches.size(), [&](std::size_t from, std::size_t to, std::size_t) {
        for (std::size_t p = from; p < to; ++p) {
            const Patch& patch = m_patches[p];
            Lean& lean = leans[p];
            lean.out = normalized(patch.facing);
            double cosine = 1.0;
            for (uint32_t n = patch.first; n < patch.last; ++n) {
                cosine = std::min(cosine, dot(lean.out, m_outOfFace[m_facesByPlace[n].second]));
            }
            if (!(cosine > 0.0)) {
                continue;
            }
            lean.sine = std::sqrt(std::max(0.0, 1.0 - cosine * cosine));
            lean.least = facesAsMuch * cosine - std::sqrt(1.0 - facesAsMuch * facesAsMuch) * lean.sine;
        }
    });
    struct NearestOf {
        uint32_t garment = 0;
        bool facesBack = false;  // it faces the other way than the particle's cloth
        double off = 0.0;
        std::pair<uint64_t, uint32_t> place;  // of two as near the first by its place, in cells of looksForOrder
    };
    const auto inCells = [](Vec3 at) {
        return std::array{cellAt(at.x, looksForOrder), cellAt(at.y, looksForOrder), cellAt(at.z, looksForOrder)};
    };
    constexpr std::size_t atOnce = 256;
    std::vector<std::vector<std::pair<uint32_t, uint32_t>>> overIn(m_cloth.at.size() / atOnce +
                                                                   1);                // of two garments, the first is over the second
    std::vector<std::vector<std::pair<uint32_t, uint32_t>>> besideIn(overIn.size());  // and of two whose near sides face each other
    spread(overIn.size(), [&](std::size_t piece) {
        std::vector<NearestOf> nearest;
        for (std::size_t i = piece * atOnce; i < std::min(m_cloth.at.size(), (piece + 1) * atOnce); ++i) {
            if (m_out[m_cloth.panelOf[i]] != 0) {
                continue;
            }
            const uint32_t mine = m_garmentOf[m_cloth.panelOf[i]];
            const Vec3 at = m_cloth.at[i];
            const Vec3 out = m_cloth.out[i];
            const std::array<long long, 3> cell = inCells(at);
            nearest.clear();
            const auto look = [&](const Patch& patch, NearestOf*& was) {
                for (uint32_t n = patch.first; n < patch.last; ++n) {
                    const uint32_t f = m_facesByPlace[n].second;
                    const std::array<uint32_t, 3>& t = faces[f];
                    const double same = dot(m_outOfFace[f], out);
                    if (std::abs(same) < facesAsMuch) {
                        continue;
                    }
                    const double far = std::abs(dot(at - m_cloth.at[t[0]], m_outOfFace[f]));
                    if (far > (was ? std::abs(was->off) : looksForOrder)) {
                        continue;
                    }
                    const std::optional<OverFace> on =
                        overFace(at, {m_cloth.at[t[0]], m_cloth.at[t[1]], m_cloth.at[t[2]]}, m_outOfFace[f], 0.05);
                    if (!on) {
                        continue;
                    }
                    const std::array<long long, 3> there = inCells((m_cloth.at[t[0]] + m_cloth.at[t[1]] + m_cloth.at[t[2]]) * (1.0 / 3.0));
                    if (std::abs(there[0] - cell[0]) > 1 || std::abs(there[1] - cell[1]) > 1 || std::abs(there[2] - cell[2]) > 1) {
                        continue;
                    }
                    const std::pair place{placeOf(there[0], there[1], there[2]), f};
                    if (!was) {
                        was = &nearest.emplace_back(patch.garment, same < 0.0, on->off, place);
                    } else if (std::abs(on->off) < std::abs(was->off) || (std::abs(on->off) == std::abs(was->off) && place < was->place)) {
                        was->off = on->off, was->place = place, was->facesBack = same < 0.0;
                    }
                }
            };
            for (const Patch& whole : m_wholes) {
                if (whole.garment == mine) {
                    continue;
                }
                // A particle beside a triangle by up to a twentieth of it still counts as over it.
                constexpr double beside = 1.3;
                const Vec3 toWhole = whole.middle - at;
                if (const double reach = beside * whole.reach + looksForOrder + 1e-6; dot(toWhole, toWhole) > reach * reach) {
                    continue;
                }
                const auto known = std::ranges::find(nearest, whole.garment, &NearestOf::garment);
                NearestOf* was = known == nearest.end() ? nullptr : &*known;
                for (uint32_t which = whole.first; which < whole.last; ++which) {
                    const uint32_t p = m_patchesOfWholes[which];
                    const Patch& patch = m_patches[p];
                    if (std::abs(dot(leans[p].out, out)) < leans[p].least - 1e-9) {
                        continue;
                    }
                    const double within = was ? std::abs(was->off) : looksForOrder;
                    const Vec3 to = at - patch.middle;
                    const double over = dot(to, leans[p].out);
                    const double squared = dot(to, to);
                    const double reach = beside * patch.reach + 1e-6;
                    if (squared > (reach + within) * (reach + within)) {
                        continue;
                    }
                    if (const double sideways = reach + within * leans[p].sine; squared - over * over > sideways * sideways) {
                        continue;
                    }
                    look(patch, was);
                }
            }
            for (const NearestOf& one : nearest) {
                (one.facesBack ? besideIn : overIn)[piece].push_back(one.off > 0.0 ? std::pair{mine, one.garment}
                                                                                   : std::pair{one.garment, mine});
            }
        }
    });
    std::vector<double> over(panels * panels, 0.0);  // of each two garments: how many particles of the first lie outside the second
    for (const auto& found : overIn) {
        for (const auto& [one, other] : found) {
            over[one * panels + other] += 1.0;
        }
    }
    std::vector<double> beside(panels * panels, 0.0);
    for (const auto& found : besideIn) {
        for (const auto& [one, other] : found) {
            beside[one * panels + other] += 1.0, beside[other * panels + one] += 1.0;
        }
    }
    std::vector<double> sizes(panels, 0.0);
    std::vector<char> draped(panels, 0);
    for (uint32_t i = 0; i < m_cloth.at.size(); ++i) {
        const uint32_t garment = m_garmentOf[m_cloth.panelOf[i]];
        sizes[garment] += 1.0;
        if (m_cloth.draped[i] != 0 && m_out[m_cloth.panelOf[i]] == 0) {
            draped[garment] = 1;
        }
    }
    for (std::size_t one = 0; one < panels; ++one) {
        for (std::size_t other = one + 1; other < panels; ++other) {
            const double above = over[one * panels + other];
            const double under = over[other * panels + one];
            const double all = above + under;
            if (all <= 0.0 || beside[one * panels + other] > besideFrom * all) {
                continue;
            }
            const bool enough = all >= enoughForOrder * std::min(sizes[one], sizes[other]);
            int way = enough && above >= sureOfOrder * all ? 1 : enough && under >= sureOfOrder * all ? -1 : 0;
            if (way == 0) {
                way = draped[other] - draped[one];
            }
            worn[one * panels + other] = way, worn[other * panels + one] = -way;
        }
    }
    m_cloth.worn.clear();
    if (std::ranges::all_of(worn, [](int way) { return way == 0; })) {
        return;
    }
    for (const uint32_t one : m_garmentOf) {
        for (const uint32_t other : m_garmentOf) {
            m_cloth.worn.push_back(static_cast<signed char>(worn[one * panels + other]));
        }
    }
}

void Solver::findWrongSides() {
    m_wrongSides.clear();
    m_cloth.wrongSide.assign(m_cloth.at.size(), 0);
    if (m_cloth.worn.empty()) {
        return;
    }
    findWaysOut();
    sortFaces(looksThrough);
    const std::size_t panels = m_firstOf.size();
    const std::span<const std::array<uint32_t, 3>> faces = m_contact.faces();
    m_nearestUnder.resize(m_cloth.at.size(), none);
    // Small pieces: how much there is to look at differs much from particle to particle.
    constexpr std::size_t atOnce = 128;
    const std::size_t pieces = (m_cloth.at.size() + atOnce - 1) / atOnce;
    m_wrongIn.resize(pieces);
    for (std::vector<WrongSide>& found : m_wrongIn) {
        found.reserve(atOnce);
    }
    spread(
        pieces,
        [&](std::size_t piece) {
            std::vector<WrongSide>& found = m_wrongIn[piece];
            found.clear();
            for (std::size_t n = piece * atOnce; n < std::min(m_cloth.at.size(), (piece + 1) * atOnce); ++n) {
                const auto i = static_cast<uint32_t>(n);
                if (m_out[m_cloth.panelOf[i]] != 0) {
                    continue;
                }
                WrongSide deepest;
                double depth = 0.0;
                const auto behind = [&](uint32_t f) {
                    const std::array<uint32_t, 3>& t = faces[f];
                    const int way = m_cloth.wornOver(i, t[0]);
                    const double off = dot(m_cloth.at[i] - m_cloth.at[t[0]], m_outOfFace[f]) * way;
                    if (off >= depth || off < -looksThrough ||
                        dot(m_outOfFace[f], m_cloth.out[i]) < std::clamp(-off / surelyBehind, 0.1, 1.0) * facesAsMuch) {
                        return;
                    }
                    if (overFace(m_cloth.at[i], {m_cloth.at[t[0]], m_cloth.at[t[1]], m_cloth.at[t[2]]}, m_outOfFace[f], 0.05)) {
                        depth = off, deepest = {i, f, static_cast<double>(way), std::nullopt};
                    }
                };
                // A garment worn over this one: which side of it the particle is on is told by the faces it lies behind.
                const auto over = [&](uint32_t garment) { return m_cloth.worn[m_cloth.panelOf[i] * panels + garment] < 0; };
                facesNear(m_cloth.at[i], looksThrough + 0.5, over, behind);
                // One worn under it: whether the particle is inside is known for sure, and the nearest cloth of it is the way out.
                const auto under = [&](uint32_t garment) { return m_cloth.worn[m_cloth.panelOf[i] * panels + garment] > 0; };
                double nearest = looksInside;
                Nearest on;
                uint32_t face = none;
                bool guessed = false;
                const auto look = [&](uint32_t f) {
                    const std::array<uint32_t, 3>& t = faces[f];
                    if (std::abs(dot(m_cloth.at[i] - m_cloth.at[t[0]], m_outOfFace[f])) > nearest) {
                        return;
                    }
                    const Nearest there = nearestOf({.who = {i, t[0], t[1], t[2]}}, m_cloth.at);
                    if (there.apart < nearest || (guessed && there.apart == nearest)) {
                        nearest = there.apart, on = there, face = f, guessed = false;
                    }
                };
                // Most often it is the one of the step before, or beside it: looked at first, few others can be nearer. Of two as
                // near it is the first in the order of their places, whichever was looked at first.
                if (const uint32_t was = m_nearestUnder[i];
                    was < faces.size() && m_cloth.wornOver(i, faces[was][0]) > 0 && m_out[m_cloth.panelOf[faces[was][0]]] == 0) {
                    look(was), guessed = face != none;
                }
                facesNear(m_cloth.at[i], nearest, under, look);
                m_nearestUnder[i] = face;
                if (face != none) {
                    const std::array<uint32_t, 3>& t = faces[face];
                    if (nearest > 1e-6 && isInsideOf(m_cloth.at[i], m_garmentOf[m_cloth.panelOf[t[0]]])) {
                        depth = -nearest, deepest = {i, face, 1.0, between(m_cloth.at, {i, t[0], t[1], t[2]}, on.share) * (-1.0 / nearest)};
                    }
                } else {
                    facesNear(m_cloth.at[i], looksThrough + 0.5, under, behind);  // cloth of it so far off is told by its faces too
                }
                if (depth < 0.0) {
                    found.push_back(deepest);
                }
            }
        },
        WhenBusy::WorkAlone);
    putTogether(m_wrongIn, m_wrongSides, m_cloth.at.size());
}

void Solver::markWrongSides() {
    if (m_cloth.worn.empty()) {
        return;
    }
    findWaysOut();
    std::ranges::fill(m_cloth.wrongSide, 0);
    for (const WrongSide& one : m_wrongSides) {
        const std::array<uint32_t, 3>& t = m_contact.faces()[one.face];
        if (const std::optional<OffFace> on = offFace(one); on && on->off < 0.0) {
            for (const uint32_t i : {one.particle, t[0], t[1], t[2]}) {
                m_cloth.wrongSide[i] = 1;
            }
        }
    }
}

// The outer garment is moved and the inner one stays: what is under it is held by the body, and pushed in as well, it would
// come out of the outer one elsewhere.
void Solver::putOnRightSides() {
    const double most = backAtATime * subSteps / m_substeps / (2 * roomEvery);
    // It is put back, and gets no speed from that.
    const auto put = [&](uint32_t particle, Vec3 by) {
        m_cloth.at[particle] = m_cloth.at[particle] + by, m_cloth.before[particle] = m_cloth.before[particle] + by;
    };
    for (const WrongSide& one : m_wrongSides) {
        const std::array<uint32_t, 3>& t = m_contact.faces()[one.face];
        const std::optional<OffFace> found = offFace(one);
        if (!found) {
            continue;
        }
        const OffFace on = *found;
        const double missing = std::min(most, apartWhenTouching(m_cloth.thickness[one.particle], m_cloth.thickness[t[0]]) - on.off);
        if (missing <= 0.0) {
            continue;
        }
        if (one.way > 0.0) {
            if (m_cloth.lightness[one.particle] > 0.0) {
                put(one.particle, on.back * missing);
            }
            continue;
        }
        double whole = 0.0;
        for (std::size_t k = 0; k < 3; ++k) {
            whole += m_cloth.lightness[t[k]] * on.share[k] * on.share[k];
        }
        if (whole <= 0.0) {
            continue;
        }
        for (std::size_t k = 0; k < 3; ++k) {
            put(t[k], on.back * (-missing * m_cloth.lightness[t[k]] * on.share[k] / whole));
        }
    }
}

// How far a particle there, nearer to the skin than m_distanceFromBody, keeps off it: in a gap between two parts of the body too
// narrow for that on both sides, half of the gap. Asked for more, one would push it to the other and back for ever.
double Solver::offSkinAt(const DistanceField& field,
                         Vec3 at) const {
    const Contact here = field.contact(at);
    const Contact there = field.contact(at + here.outward * (m_distanceFromBody - here.distance));
    if (there.distance >= m_distanceFromBody || dot(there.outward, here.outward) >= 0.0) {
        return m_distanceFromBody;
    }
    return std::max(0.0, (m_distanceFromBody + there.distance) / 2.0);
}

Solver::Now Solver::startStep(const Environment& environment) {
    const Body& body = environment.body;
    m_distanceFromBody = clothDistanceFrom(body);
    m_lastStep = StepTimes{.particles = m_cloth.at.size(), .substeps = m_substeps};
    m_offCloth.assign(m_cloth.at.size(), 0.0F);
    m_outOfBody.assign(m_cloth.at.size(), 0.0F);
    m_lapFrom = std::chrono::steady_clock::now();
    const double h = stepSeconds / m_substeps;
    const double standing =
        environment.ground.stopsAt() + clothDistanceFrom(environment.ground);  // how high a particle is that rests on the floor
    liftPlacedPanels(environment.ground);

    // What each particle could reach during this step: only that is looked at
    // in the sub-steps. How far a particle can get follows from how fast the
    // cloth is moving now, with room for what gravity and the seams can add.
    // The speed the particles have, which is that of the last sub-step. A particle that two things push to
    // and fro between sub-steps has speed and goes nowhere: fastest() is over the whole step.
    double fastestNow = 0.0;
    for (const Vec3& v : m_cloth.speed) {
        fastestNow = std::max(fastestNow, dot(v, v));
    }
    fastestNow = std::sqrt(fastestNow);
    const double reach =
        m_distanceFromBody + 0.2 + 1.5 * stepSeconds * (fastestNow + (environment.gravity + (sewing() ? seamPull : 0.0)) * stepSeconds);
    // A body that was not there at the step before can have cloth inside it, as cloth that was put there. One that takes
    // another's place has moved, and pushes.
    const bool isShown = !m_clearance.empty() && !m_skin && body.field;
    m_clearance.assign(m_cloth.at.size(), outOfReach);
    m_offSkin.assign(m_cloth.at.size(), m_distanceFromBody);
    if (m_skin != body.field) {
        if (m_skin) {
            std::ranges::fill(m_skinIsFound, std::uint8_t{0});  // cloth made anew keeps where it was found: it goes on on the same body
        }
        for (std::vector<OverSkin>& of : m_overSkin) {
            for (OverSkin& one : of) {
                one.goodFor = -1.0, one.planes = 0;
            }
        }
        for (SkinAt& one : m_skinAt) {
            one.isKnown = false;
        }
        m_skin = body.field;
        m_nearSkin.resize(m_overSkin.size()), m_nearSkinNext.resize(m_overSkin.size());
        m_lifted.assign(m_cloth.at.size(), {});
        for (std::size_t piece = 0; piece < m_overSkin.size(); ++piece) {
            std::size_t most = 0;  // a plane at every place of every triangle
            for (const OverSkin& one : m_overSkin[piece]) {
                most += (one.places + 1) * (one.places + 2) / 2;
            }
            for (std::vector<Plane>* planes : {&m_nearSkin[piece], &m_nearSkinNext[piece]}) {
                planes->clear(), planes->reserve(most);
            }
        }
    }
    // How much nearer the body can come, at most, for each cm a particle
    // moves: what the grid of its distances allows.
    const DistanceField* const field = body.field.get();
    const double nearing = field ? std::max(1.0, std::numbers::sqrt3 * field->steepest()) : 1.0;
    share(m_edges, h * h, [](const Link&) { return unstretchedLengthCompliance; });
    share(m_weaves, h * h);
    // What was carried into the body, or is under the floor, was put there. It
    // is put outside now, before speed is measured, so that it gains none.
    for (std::size_t i = 0; i < m_cloth.at.size(); ++i) {
        if (m_cloth.lightness[i] == 0.0) {
            continue;
        }
        if (field) {
            const Put put = m_put[m_cloth.panelOf[i]];
            double away = field->contact(m_cloth.at[i]).distance;
            if (away < m_distanceFromBody - restingWithin && put == Put::Carried) {
                putOutside(*field, m_cloth.at[i], m_distanceFromBody);
                away = field->contact(m_cloth.at[i]).distance;
            }
            if (away < reach) {
                m_clearance[i] = away;
            }
            if (put != Put::No || isShown) {
                m_comesOut[i] = away < m_distanceFromBody - restingWithin ? 1 : 0, m_led[i] = {};
            }
            m_offSkin[i] = away < m_distanceFromBody ? offSkinAt(*field, m_cloth.at[i]) : m_distanceFromBody;
        }
        if (m_cloth.at[i].y < standing - restingWithin) {
            m_cloth.at[i].y = standing;
        }
    }
    for (std::size_t p = 0; p < m_put.size(); ++p) {
        if (!standsStill(static_cast<uint32_t>(p))) {
            m_put[p] = Put::No;  // one that stands still stays as it was put, until it moves
        }
    }
    m_cloth.from = m_cloth.at;
    if (m_cloth.held) {
        // Evenly through the step: there in its first few sub-steps, and waiting for the rest, it would jerk the cloth along
        // at its top speed sixty times a second, however slowly the hand goes.
        const Vec3 left = m_cloth.held->to - m_cloth.at[m_cloth.held->particle];
        const double far = length(left);
        const double most = leadSpeed * stepSeconds;
        m_cloth.held->each = left * ((far > most ? most / far : 1.0) / m_substeps);
        m_cloth.speed[m_cloth.held->particle] = m_cloth.held->each * (1.0 / h);
    }
    const double touching = apartWhenTouching(m_thickness, m_thickness);
    const double untilNext = roomEvery * h;
    const Now now{.h = h,
                  .untilNext = untilNext,
                  .field = field,
                  .nearing = nearing,
                  .standing = standing,
                  .touching = touching,
                  .reach = touching + lookedBeyond,
                  .gravity = environment.gravity,
                  .airDrag = environment.airDrag};
    const bool sewingBegins = sewing() && m_pulledFor == 0.0;
    if (sewingBegins) {
        m_garmentShut.assign(m_garmentOf.size(), 0);
        m_shutAfter.assign(m_garmentOf.size(), 0.0);
        for (const Thread& thread : m_threads) {
            double& shut = m_shutAfter[m_garmentOf[m_cloth.panelOf[thread.a]]];
            if (thread.holds) {
                shut = std::max(shut, std::sqrt(2.0 * thread.left / seamPull));
            }
        }
    }
    const auto foldCompliance = [&](const Link& fold) { return bendsBetween(fold.a, fold.b); };
    share(m_folds, h * h, foldCompliance);
    share(m_seamFolds, h * h, foldCompliance);
    share(m_bends, h * h);
    share(m_seamBends, h * h);
    for (Hinge& hinge : m_hinges) {
        hinge.give = bendsBetween(hinge.left, hinge.right) / (4.0 * h * h) * (1.0 - hinge.hold) / std::max(hinge.hold, 1e-3);
    }
    m_placeRows.resize(m_cloth.at.size());
    m_speedRows.resize(m_cloth.at.size());
    m_cloth.free.resize(m_cloth.at.size());
    m_cloth.pushedApart.resize(m_cloth.at.size());
    m_cloth.pushedOut.resize(m_cloth.at.size());
    m_cloth.pressed.resize(m_cloth.at.size());
    listWhatTurns();
    // Cloth that goes on from a drape need not be sewn again: which of its garments is worn over which is told by the drape.
    if (sewingBegins || !m_orderKnown) {
        findWhatIsWornOver();
    }
    m_orderKnown = true;
    if (sewing()) {
        findShutGarments();
    }
    findCovered();
    findSlowed(h);
    // Pieces held up for their seams are pushed out of the body at once, not by and by as loose cloth: coming out while the
    // seams close, pleats folded through each other twice as often.
    if (sewing()) {
        for (std::size_t i = 0; i < m_comesOut.size(); ++i) {
            if (m_comesOut[i] != 0 && isHeldUp(m_cloth.panelOf[i])) {
                m_comesOut[i] = 0;
            }
        }
    }
    findJoined();
    findWrongSides();
    lap(StepPart::Start);
    return now;
}

// What the body and the floor pushed out is held back sideways by friction, as far as it was pushed in
// all, times its friction: the pushes of both passes are in it, so no more. Pressed from two sides, between an arm and the body, the pushes cancel out: then
// all its movement is held back.
void Solver::holdBack(std::span<const uint32_t> of) {
    for (const uint32_t i : of) {
        const double depth = m_cloth.pressed[i];
        if (depth < 1e-12) {
            continue;
        }
        m_outOfBody[i] += static_cast<float>(depth);
        const Vec3 pushed = m_cloth.pushedOut[i];
        const Vec3 moved = m_cloth.at[i] - m_cloth.before[i];
        const double way = length(pushed);
        const Vec3 sideways = way > 0.5 * depth ? moved - pushed * (dot(moved, pushed) / (way * way)) : moved;
        const double slid = length(sideways);
        if (slid > 1e-12) {
            m_cloth.at[i] = m_cloth.at[i] - sideways * (std::min(slid, m_cloth.friction[i] * depth) / slid);
        }
    }
}

// A garment whose seams have met is whole, also while another is sewn: drawn in again, they would open, and that one's cloth
// would go through the gap.
void Solver::findShutGarments() {
    m_shutNow.assign(m_garmentOf.size(), 1);
    for (const Thread& thread : m_threads) {
        if (thread.holds && (thread.left > 0.0 || gapOf(thread) > nearlyShutWithin)) {
            m_shutNow[m_garmentOf[m_cloth.panelOf[thread.a]]] = 0;
        }
    }
    for (std::size_t one = 0; one < m_shutNow.size(); ++one) {
        if (m_shutNow[one] != 0) {
            m_garmentShut[one] = 1;
        }
    }
}

// Pieces sewn to each other are held up, as by hands, until the threads between them are drawn in: let go before,
// they fall 20 cm and more, and a shirt is no longer at the shoulders when it is sewn.
bool Solver::isHeldUp(uint32_t panel) const {
    return m_cloth.beingSewn[panel] != 0 && !isDraped(panel) && m_pulledFor < m_shutAfter[m_garmentOf[panel]];
}

// Which panels lie under a garment that is being sewn and has a narrow piece, as a skirt its waistband.
void Solver::findCovered() {
    const std::size_t panels = m_firstOf.size();
    m_covered.assign(panels, 0);
    if (m_cloth.worn.empty() || !sewing()) {
        return;
    }
    for (std::size_t panel = 0; panel < panels; ++panel) {
        for (std::size_t other = 0; other < panels && m_covered[panel] == 0; ++other) {
            if (m_narrow[other] != 0 && m_cloth.beingSewn[other] != 0 && m_cloth.worn[panel * panels + other] < 0) {
                m_covered[panel] = 1;
            }
        }
    }
}

// Only a narrow piece, which its seam can tip over whole, what is sewn to it and could pull it over, and what is sewn under it
// and could push it over: slowed as well, a jacket's body and sleeve folded through each other at the armhole.
// But a piece that its seam gathers or folds has to turn, and fast: slowed, the walls of a box went through each other on their way.
bool Solver::isHeldStill(uint32_t panel) const {
    return (m_narrow[panel] != 0 || m_sewnToNarrow[panel] != 0 || m_covered[panel] != 0) && m_hasToTurn[panel] == 0 && isHeldUp(panel);
}

bool Solver::isAnySlowed() const {
    for (uint32_t panel = 0; panel < m_cloth.beingSewn.size(); ++panel) {
        if (m_cloth.beingSewn[panel] == 0 || isHeldStill(panel)) {
            return true;
        }
    }
    return false;
}

void Solver::moveFreely(std::size_t piece,
                        const Now& now) {
    const double falls = isHeldUp(m_pieces[piece].panel) ? 0.0 : now.gravity * now.h;
    // Nor does it fly on by itself: a waistband drawn down to its skirt went past the edge, which turned it over.
    constexpr double stillAfter = 0.1_s;
    const double keeps = isHeldStill(m_pieces[piece].panel) ? std::exp(-now.h / stillAfter) : 1.0;
    for (const uint32_t i : m_pieces[piece].particles) {
        m_cloth.pushedApart[i] = {};
        m_cloth.pushedOut[i] = {};
        m_cloth.pressed[i] = 0.0;
        m_cloth.before[i] = m_cloth.at[i];
        // The hand: the held particle goes to where it is led.
        if (m_cloth.held && m_cloth.held->particle == i) {
            m_cloth.at[i] = m_cloth.at[i] + m_cloth.held->each;
        }
        if (m_cloth.lightness[i] == 0.0) {
            continue;
        }
        m_cloth.speed[i] = m_cloth.speed[i] * keeps;
        m_cloth.speed[i].y -= falls;
        m_cloth.free[i] = m_cloth.speed[i];
        m_cloth.at[i] = m_cloth.at[i] + m_cloth.speed[i] * now.h;
    }
}

void Solver::keepFlat(std::size_t piece) {
    const Ends from = startOf(piece);
    const Ends to = m_pieces[piece].ends;
    solve(std::span<const Bend>(m_bends).subspan(from.bends, to.bends - from.bends));
}

void Solver::keepFolds(std::size_t piece) {
    const Ends from = startOf(piece);
    const Ends to = m_pieces[piece].ends;
    solve(std::span<const Link>(m_folds).subspan(from.folds, to.folds - from.folds));
    if (m_seamFolds.empty()) {
        solve(std::span<const Hinge>(m_hinges).subspan(from.hinges, to.hinges - from.hinges));
    }
}

void Solver::keepFoldsOfSeams() {
    solveSeamFolds();
    const std::size_t panelHinges = m_pieces.empty() ? 0 : m_pieces.back().ends.hinges;  // those of seams come after
    solve(std::span<const Hinge>(m_hinges).subspan(m_seamFolds.empty() ? panelHinges : 0));
}

void Solver::pullStitches(Pull how,
                          const Now& now) {
    // The seams are drawn in as by a steady pull: from rest, faster and faster, all those of a garment shut at the same moment.
    const bool drawIn = how == Pull::DrawIn && sewing();
    const double before = m_pulledFor;
    if (drawIn) {
        m_pulledFor += now.h;
    }
    for (Thread& thread : m_threads) {
        if (!thread.holds || thread.joined) {
            continue;
        }
        // Once cloth was kept from cloth, a garment being sewn has only those pulled whose sides have met: one still open
        // would pull cloth through the cloth it is on its way round.
        if (how == Pull::HoldWhatMet && m_cloth.isSewn(thread.a) &&
            (!areSeamsNearlyShut(m_cloth.panelOf[thread.a]) || gapOf(thread) > joinedWithin)) {
            continue;
        }
        // A stitch is a thread being drawn in: it may be no longer than the thread has left, and the layers
        // between, and it carries weight like any thread.
        if (drawIn) {
            const double shut = m_shutAfter[m_garmentOf[m_cloth.panelOf[thread.a]]];
            thread.left *= m_pulledFor < shut ? (shut * shut - m_pulledFor * m_pulledFor) / (shut * shut - before * before) : 0.0;
        }
        const double held = thread.left + thread.apart;
        const double wb = m_cloth.lightness[thread.b];
        if (thread.under == 0.0) {
            const double wa = m_cloth.lightness[thread.a];
            if (wa + wb <= 0.0) {
                continue;
            }
            const Vec3 apart = m_cloth.at[thread.b] - m_cloth.at[thread.a];
            const double gap = length(apart);
            if (gap < 1e-9 || gap <= held) {
                continue;
            }
            const Vec3 along = apart * ((gap - held) / gap / (wa + wb));
            m_cloth.at[thread.a] = m_cloth.at[thread.a] + along * wa;
            m_cloth.at[thread.b] = m_cloth.at[thread.b] - along * wb;
            continue;
        }
        // Through layers, to a place on the cloth: the corners of the triangle it is in are pulled as much
        // as they share it, and b as much the other way, so that the stitch pushes the cloth nowhere as
        // a whole. b is drawn no further than the layers between are thick.
        double whole = wb;
        for (std::size_t k = 0; k < 3; ++k) {
            whole += m_cloth.lightness[thread.on[k]] * thread.share[k] * thread.share[k];
        }
        if (whole <= 0.0) {
            continue;
        }
        const auto pull = [&](Vec3 by) {
            for (std::size_t k = 0; k < 3; ++k) {
                m_cloth.at[thread.on[k]] = m_cloth.at[thread.on[k]] + by * (m_cloth.lightness[thread.on[k]] * thread.share[k] / whole);
            }
            m_cloth.at[thread.b] = m_cloth.at[thread.b] - by * (wb / whole);
        };
        // Sewn in from an edge (Stitch::lap), drawn in, it lies straight across the cloth, as long as the
        // layers between are thick: held only as far, the edge sewn under slips out from under the other
        // and a hole shows at every fold. A stitch-down is not held so: its fold pulled aside against the
        // cloth it lies on turns knife pleats, all laid one way, round the waist.
        const double facing = length(thread.front);
        if ((thread.share[0] != 1.0 || thread.under > 0.0) && thread.left == 0.0 && facing > 1e-9) {
            const Vec3 across = thread.front * (1.0 / facing);
            const double meant = thread.under > 0.0 ? -thread.apart : thread.apart;
            pull((m_cloth.at[thread.b] - sewnTo(thread) - across * meant) * facing);  // less on a fold, where the cloth faces no one way
        }
        const Vec3 apart = m_cloth.at[thread.b] - sewnTo(thread);
        const double gap = length(apart);
        if (gap < 1e-9 || gap <= held) {
            continue;
        }
        pull(apart * ((gap - held) / gap));
    }
    joinPlaces();
}

// A stitch edge to edge that has met is a stitch no more: its two particles are one point, and where several seams meet
// so are all of theirs. It keeps them until a side is carried off or left out.
void Solver::findJoined() {
    bool changed = false;
    for (Thread& thread : m_threads) {
        const bool joined = thread.holds && thread.under == 0.0 && thread.left == 0.0 && gapOf(thread) <= joinedWithin &&
                            (areSeamsNearlyShut(m_cloth.panelOf[thread.a]) ||
                             (m_garmentShut.size() == m_garmentOf.size() && m_garmentShut[m_garmentOf[m_cloth.panelOf[thread.a]]] != 0));
        changed = changed || joined != thread.joined;
        thread.joined = joined;
    }
    if (!changed) {
        return;
    }
    m_joinedWith.resize(m_cloth.at.size());
    std::ranges::iota(m_joinedWith, uint32_t{0});
    const auto first = [&](uint32_t i) {
        while (m_joinedWith[i] != i) {
            i = m_joinedWith[i] = m_joinedWith[m_joinedWith[i]];
        }
        return i;
    };
    for (const Thread& thread : m_threads) {
        if (!thread.joined) {
            continue;
        }
        const auto [lower, higher] = std::minmax({first(thread.a), first(thread.b)});
        m_joinedWith[higher] = lower;
    }
    m_joinedPairs.clear();
    for (const Thread& thread : m_threads) {
        if (thread.joined) {
            for (const uint32_t i : {thread.a, thread.b}) {
                m_joinedPairs.emplace_back(first(i), i);
            }
        }
    }
    std::ranges::sort(m_joinedPairs);
    m_joinedPairs.erase(std::ranges::unique(m_joinedPairs).begin(), m_joinedPairs.end());
    m_joined.clear(), m_joinedEnds.clear();
    for (std::size_t n = 0; n < m_joinedPairs.size(); ++n) {
        m_joined.push_back(m_joinedPairs[n].second);
        if (n + 1 == m_joinedPairs.size() || m_joinedPairs[n + 1].first != m_joinedPairs[n].first) {
            m_joinedEnds.push_back(static_cast<uint32_t>(m_joined.size()));
        }
    }
    m_joinedAt.resize(m_joinedEnds.size());
}

namespace {

// What the particles of one point have of a thing, the heavier the more. One that stands still, pinned or held, has it all.
void makeOne(std::span<const uint32_t> joined,
             std::span<const uint32_t> ends,
             std::span<const double> lightness,
             std::vector<Vec3>& of) {
    for (std::size_t n = 0, from = 0; n < ends.size(); from = ends[n++]) {
        const std::span<const uint32_t> point = joined.subspan(from, ends[n] - from);
        const bool still = std::ranges::any_of(point, [&](uint32_t i) { return lightness[i] == 0.0; });
        Vec3 sum{};
        double whole = 0.0;
        for (const uint32_t i : point) {
            const double weight = !still ? 1.0 / lightness[i] : lightness[i] == 0.0 ? 1.0 : 0.0;
            sum = sum + of[i] * weight, whole += weight;
        }
        for (const uint32_t i : point) {
            if (lightness[i] > 0.0) {
                of[i] = sum * (1.0 / whole);  // two that both stand still keep their places
            }
        }
    }
}

}  // namespace

void Solver::joinPlaces() { makeOne(m_joined, m_joinedEnds, m_cloth.lightness, m_cloth.at); }

// Cloth pushed off cloth: what pushes one side of a seam pushes the whole point as far, where joinPlaces would leave the half.
// Of what pushes both the same way the point takes one. Not while seams close: cloth on its way is pushed hard, and pushed
// twice as far garments ended up through each other more often and were sewn later.
void Solver::pushApart() {
    if (std::ranges::none_of(m_cloth.beingSewn, [](uint8_t one) { return one == 0; })) {
        m_contact.pushApart(m_cloth);
        return;
    }
    joinPlaces();
    for (std::size_t n = 0; n < m_joinedEnds.size(); ++n) {
        m_joinedAt[n] = m_cloth.at[m_joined[m_joinedEnds[n] - 1]];
    }
    m_contact.pushApart(m_cloth);
    for (std::size_t n = 0, from = 0; n < m_joinedEnds.size(); from = m_joinedEnds[n++]) {
        const std::span<const uint32_t> point = std::span(m_joined).subspan(from, m_joinedEnds[n] - from);
        if (std::ranges::any_of(point, [&](uint32_t i) { return m_cloth.lightness[i] == 0.0 || m_cloth.isSewn(i); })) {
            continue;
        }
        Vec3 all{};
        for (const uint32_t i : point) {
            const Vec3 one = m_cloth.at[i] - m_joinedAt[n];
            const double far = dot(one, one);
            if (far > 0.0) {
                all = all + one * std::max(0.0, 1.0 - dot(one, all) / far);
            }
        }
        for (const uint32_t i : point) {
            m_cloth.at[i] = m_joinedAt[n] + all;
        }
    }
}
void Solver::joinSpeeds() { makeOne(m_joined, m_joinedEnds, m_cloth.lightness, m_cloth.speed); }

void Solver::takeSpeed(std::size_t piece,
                       const Now& now) {
    const double keep = std::max(0.0, 1.0 - now.airDrag * now.h);
    for (const uint32_t i : m_pieces[piece].particles) {
        if (m_cloth.lightness[i] == 0.0) {
            // The hand's speed is its own, and the cloth has it when it is let go.
            m_cloth.speed[i] = m_cloth.held && m_cloth.held->particle == i ? m_cloth.held->each * (1.0 / now.h) : Vec3{};
            continue;
        }
        m_cloth.speed[i] = (m_cloth.at[i] - m_cloth.before[i]) * (keep / now.h);
        m_offCloth[i] += static_cast<float>(length(m_cloth.pushedApart[i]));
        const double fast = length(m_cloth.speed[i]);
        if (fast > topSpeed) {
            m_cloth.speed[i] = m_cloth.speed[i] * (topSpeed / fast);
        }
    }
}

// Not while seams are drawn shut, nor between two garments whose order is known, nor where moving it out has long been in vain:
// it is moved less and less there, and is held.
void Solver::findNearThrough(bool anew) {
    const auto same = [](const Through& a, const Through& b) { return a.a == b.a && a.b == b.b && a.face == b.face; };
    if (!anew && std::ranges::equal(m_contact.goThrough(), m_nearThroughOf, same)) {
        return;
    }
    m_nearThroughOf.assign(m_contact.goThrough().begin(), m_contact.goThrough().end());
    for (const uint32_t i : m_nearThrough) {
        m_isNearThrough[i] = 0;
    }
    m_nearThrough.clear();
    if (m_contact.knowsNoPart()) {
        return;
    }
    m_isNearThrough.resize(m_cloth.at.size(), 0);
    m_nearWith.resize(m_cloth.at.size()), m_speedOfAll.resize(m_cloth.at.size());
    // Each place by itself, so that cloth elsewhere has no say in it.
    const auto add = [&](uint32_t i, uint32_t with) {
        if (std::exchange(m_isNearThrough[i], char{1}) == 0) {
            m_nearThrough.push_back(i), m_nearWith[i] = i;
        }
        m_nearWith[firstOf(m_nearWith, i)] = firstOf(m_nearWith, with);
    };
    for (const Through& one : m_contact.goThrough()) {
        const std::array<uint32_t, 3>& t = m_contact.faces()[one.face];
        if (m_cloth.panelOf[one.a] == m_cloth.panelOf[t[0]] || m_cloth.isSewn(one.a) || m_cloth.isSewn(t[0]) ||
            m_cloth.wornOver(one.a, t[0]) != 0) {
            continue;
        }
        for (const uint32_t i : {one.a, one.b, t[0], t[1], t[2]}) {
            add(i, one.a);
        }
    }
    constexpr int rings = 2;  // of triangles round it: so far the cloth is stretched by moving it out
    std::size_t from = 0;
    for (int ring = 0; ring < rings; ++ring) {
        for (const std::size_t to = m_nearThrough.size(); from < to; ++from) {
            for (const uint32_t face : m_contact.facesAt(m_nearThrough[from])) {
                for (const uint32_t i : m_contact.faces()[face]) {
                    add(i, m_nearThrough[from]);
                }
            }
        }
    }
    for (const uint32_t i : m_nearThrough) {
        m_nearWith[i] = firstOf(m_nearWith, i);
    }
    m_speedNearThrough.resize(m_nearThrough.size());
}

void Solver::findSpeedOfPlaces() {
    for (const uint32_t i : m_nearThrough) {
        m_speedOfAll[i] = {};
    }
    for (const uint32_t i : m_nearThrough) {
        if (m_cloth.lightness[i] != 0.0) {
            SpeedOfAll& all = m_speedOfAll[m_nearWith[i]];
            all.push = all.push + m_cloth.speed[i] * (1.0 / m_cloth.lightness[i]), all.weight += 1.0 / m_cloth.lightness[i];
        }
    }
    for (const uint32_t i : m_nearThrough) {
        if (SpeedOfAll& all = m_speedOfAll[i]; all.weight > 0.0) {
            all.push = all.push * (1.0 / all.weight);
        }
    }
}

void Solver::noteSpeedNearThrough() {
    findSpeedOfPlaces();
    for (std::size_t n = 0; n < m_nearThrough.size(); ++n) {
        m_speedNearThrough[n] = length(m_cloth.speed[m_nearThrough[n]] - m_speedOfAll[m_nearWith[m_nearThrough[n]]].push);
    }
}

// Cloth is moved out by being set down elsewhere, which stretches the cloth round it. That stretch is no force of the cloth:
// drawing itself together again it may bring the cloth back, but not throw it. So a particle there gets no faster than it was,
// beside what falling gives it. That is measured from the speed all cloth there has together, which it keeps: what one of them
// loses all of them get back, else what goes through cloth would fall slower.
void Solver::gainNoSpeedNearThrough(const Now& now) {
    findSpeedOfPlaces();
    for (std::size_t n = 0; n < m_nearThrough.size(); ++n) {
        const uint32_t i = m_nearThrough[n];
        if (m_cloth.lightness[i] == 0.0) {
            continue;
        }
        const Vec3 together = m_speedOfAll[m_nearWith[i]].push;
        const Vec3 own = m_cloth.speed[i] - together;
        const double fast = length(own);
        const double most = m_speedNearThrough[n] + now.gravity * now.h;
        if (fast <= most) {
            continue;
        }
        m_cloth.speed[i] = together + own * (most / fast);
        m_speedOfAll[m_nearWith[i]].lost = m_speedOfAll[m_nearWith[i]].lost + own * ((1.0 - most / fast) / m_cloth.lightness[i]);
    }
    for (const uint32_t i : m_nearThrough) {
        if (const SpeedOfAll& all = m_speedOfAll[m_nearWith[i]]; m_cloth.lightness[i] != 0.0) {
            m_cloth.speed[i] = m_cloth.speed[i] + all.lost * (1.0 / all.weight);
        }
    }
}

void Solver::step(const Environment& environment,
                  const std::atomic<bool>* stop) {
    const CoresAwake awake;  // through all the parts of the step
    const Now now = startStep(environment);
    // A watch of its own for each panel's part of the work.
    struct Laps {
        PartTimes& times;
        std::chrono::steady_clock::time_point from = std::chrono::steady_clock::now();
        void lap(StepPart part) {
            const std::chrono::steady_clock::time_point at = std::chrono::steady_clock::now();
            times[static_cast<std::size_t>(part)] += std::chrono::duration<double, std::milli>(at - std::exchange(from, at)).count();
        }
    };
    const auto holdTogether = [&](std::size_t piece, Laps& laps) {
        // Then put right what that broke, twice over: lengths, folds and stitches first, then the body and
        // the floor, which always win. Bending before all: it can squeeze triangles, and the lengths put
        // that right in both passes.
        keepFlat(piece);
        laps.lap(StepPart::Bends);
        keepShape(piece);
        laps.lap(StepPart::Edges);
        keepFolds(piece);
        laps.lap(StepPart::Folds);
    };
    const bool looksForSkin = now.field != nullptr;
    for (int sub = 0; sub < m_substeps; ++sub) {
        if (stop && *stop) {
            return;
        }
        if (sub % roomEvery == 0) {
            markWrongSides();
            for (uint32_t panel = 0; panel < m_cloth.heldUp.size(); ++panel) {
                m_cloth.heldUp[panel] = isHeldUp(panel) ? 1 : 0;
            }
            if (!m_searchFirstAt.empty()) {
                m_contact.isOld(m_cloth, now.touching, now.untilNext);  // how far each goes, which the search looks ahead for
                std::swap(m_cloth.at, m_searchFirstAt);
                m_contact.enclose(m_cloth, m_searchFirstFurther);
                m_contact.find(m_cloth, m_searchFirstWithin, now.touching);
                m_contact.list(m_cloth, m_searchFirstWithin);
                std::swap(m_cloth.at, m_searchFirstAt);
                m_searchFirstAt.clear();
            }
            const bool old = m_contact.isOld(m_cloth, now.touching, now.untilNext);
            if (old) {
                m_contact.enclose(m_cloth);
            }
            lap(StepPart::Boxes);
            if (old) {
                m_contact.find(m_cloth, now.reach, now.touching);
                lap(StepPart::Search);
                m_contact.list(m_cloth, now.reach);
                lap(StepPart::Order);
            }
            m_contact.findCrossings(m_cloth);
            lap(StepPart::Crossings);
            m_contact.moveOut(m_cloth, now.field, m_distanceFromBody);
            findNearThrough(sub == 0);
            lap(StepPart::MoveOut);
            m_contact.measureRoom(m_cloth, now.touching);
            lap(StepPart::Room);
        }
        // Before the pass that pushes the cloth off the body; between two such, a plane is good enough.
        if (looksForSkin && sub % roomEvery == 0) {
            findPlanes(now);
        }
        lap(StepPart::Body);
        noteSpeedNearThrough();
        onEach(m_strips, [&](std::size_t piece, PartTimes& times) {
            Laps laps{.times = times};
            moveFreely(piece, now);
            laps.lap(StepPart::Move);
            holdTogether(piece, laps);
        });
        onEach(m_borders, [&](std::size_t piece, PartTimes& times) {
            Laps laps{.times = times};
            holdTogether(piece, laps);
        });
        keepFoldsOfSeams();
        lap(StepPart::Folds);
        findFront();
        lap(StepPart::Front);
        for (int pass = 0; pass < 2; ++pass) {
            pullStitches(pass == 0 ? Pull::DrawIn : Pull::Hold, now);
            lap(StepPart::Stitches);
            // Layers sewn through each other are put in their order before cloth is kept from cloth.
            if (pass == 0) {
                keepLayersInOrder(sub == 0);
            }
            lap(StepPart::Layers);
            // What the lengths, folds and stitches asked for is not followed through cloth, and then cloth is
            // pushed off cloth, which is never the way through.
            joinPlaces();
            m_contact.keepInRoom(m_cloth, m_joined, m_joinedEnds);
            lap(StepPart::StayInRoom);
            const bool lifted = looksForSkin && liftOffSkin();
            lap(StepPart::Body);
            pushApart();
            putOnRightSides();
            lap(StepPart::PushApart);
            if (lifted) {
                putBack();
            }
            // After cloth is kept from cloth, so that it cannot put cloth back under the skin.
            if (looksForSkin) {
                keepToPlanes();
            }
            lap(StepPart::Body);
            // That opens a seam pulled hard over other cloth, and one where several layers meet, as at a collar.
            pullStitches(Pull::HoldWhatMet, now);
            lap(StepPart::Stitches);
            if (pass == 1) {
                break;  // the body and the floor come with what ends the sub-step
            }
            lookAtLeaders();
            onEach(m_strips, [&](std::size_t piece, PartTimes& times) {
                Laps laps{.times = times};
                restOnBody(m_pieces[piece].particles, now.field, now.nearing, now.standing);
                laps.lap(StepPart::Body);
                keepShape(piece);
                laps.lap(StepPart::Edges);
            });
            onEach(m_borders, [&](std::size_t piece, PartTimes& times) {
                Laps laps{.times = times};
                laps.lap(StepPart::Body);
                keepShape(piece);
                laps.lap(StepPart::Edges);
            });
        }
        lookAtLeaders();
        onEach(m_strips, [&](std::size_t piece, PartTimes& times) {
            Laps laps{.times = times};
            const std::span<const uint32_t> of = m_pieces[piece].particles;
            restOnBody(of, now.field, now.nearing, now.standing);
            // What the body and the floor pushed out is held back once, after everything else:
            // between the corrections it would undo what the stitches and lengths asked for, they would redo it,
            // and the two together pushed a garment round the body, stitched-down pleats round the waist.
            holdBack(of);
            laps.lap(StepPart::Friction);
            takeSpeed(piece, now);
            laps.lap(StepPart::Speed);
        });
        takeSpeedOfOrder(now.h);
        m_contact.takeBounce(m_cloth, now.h), m_contact.moveTanglesAsOne(m_cloth),
            m_contact.keepGoing(m_cloth, std::max(0.0, 1.0 - now.airDrag * now.h));
        lap(StepPart::Speed);
        if (isAnySlowed()) {
            for (const std::vector<uint32_t>* some : {&m_strips, &m_borders}) {
                onEach(*some, [&](std::size_t piece, PartTimes& times) {
                    Laps laps{.times = times};
                    slowBending(piece);
                    laps.lap(StepPart::SlowBending);
                });
            }
        }
        // Last, so that a seam's two sides end every sub-step at the very same place.
        gainNoSpeedNearThrough(now);
        joinPlaces();
        joinSpeeds();
        lap(StepPart::Stitches);
        if (sewing()) {
            keepFromTurning();
        }
        lap(StepPart::Turning);
    }
    m_time += stepSeconds;
    double furthest = 0.0;
    for (std::size_t i = 0; i < m_cloth.at.size(); ++i) {
        furthest = std::max(furthest, dot(m_cloth.at[i] - m_cloth.from[i], m_cloth.at[i] - m_cloth.from[i]));
    }
    m_fastest = std::sqrt(furthest) / stepSeconds;
    measureOpenSeams();
    checkTheSeams(closedWithin);
    show();
    lap(StepPart::Seams);
    m_lastStep.pairsLookedAt = m_contact.pairs().size();
    for (std::size_t i = 0; i < m_cloth.at.size(); ++i) {
        m_lastStep.tangled += m_contact.tangled(i) ? 1 : 0;
    }
}

std::vector<std::vector<float>> Solver::watched(Watched what) const {
    if (what == Watched::Nothing) {
        return {};
    }
    std::vector<float> values(m_cloth.at.size(), 0.0F);
    switch (what) {
    case Watched::PairsLookedAt:
        for (const Touch& touch : m_contact.pairs()) {
            for (const uint32_t particle : touch.who) {
                values[particle] += 1.0F;
            }
        }
        break;
    case Watched::Stretch:
        for (const Link& edge : m_edges) {
            if (edge.rest <= 0.0) {
                continue;
            }
            const auto stretch = static_cast<float>(length(m_cloth.at[edge.b] - m_cloth.at[edge.a]) / edge.rest - 1.0);
            values[edge.a] = std::max(values[edge.a], stretch);
            values[edge.b] = std::max(values[edge.b], stretch);
        }
        break;
    case Watched::Tangled:
        for (std::size_t i = 0; i < values.size(); ++i) {
            values[i] = m_contact.tangled(i) ? 1.0F : 0.0F;
        }
        break;
    case Watched::PushedOffCloth:
        std::ranges::copy(m_offCloth, values.begin());  // empty before the first step
        break;
    case Watched::PushedOutOfBody: std::ranges::copy(m_outOfBody, values.begin()); break;
    case Watched::Nothing: break;
    }
    std::vector<std::vector<float>> ofPanels(m_positions.size());
    for (std::size_t p = 0; p < m_positions.size(); ++p) {
        ofPanels[p].assign(m_positions[p].size(), 0.0F);
        if (m_firstOf[p] != none) {
            std::copy_n(values.begin() + m_firstOf[p], m_positions[p].size(), ofPanels[p].begin());
        }
    }
    return ofPanels;
}

void Solver::lap(StepPart part) {
    const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
    m_lastStep.milliseconds[static_cast<std::size_t>(part)] += std::chrono::duration<double, std::milli>(now - m_lapFrom).count();
    m_lapFrom = now;
}

void Solver::lapTogether() {
    const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
    const double took = std::chrono::duration<double, std::milli>(now - m_lapFrom).count();
    PartTimes all{};
    double whole = 0.0;
    for (const PartTimes& times : m_partTimes) {
        for (std::size_t k = 0; k < stepParts; ++k) {
            all[k] += times[k], whole += times[k];
        }
    }
    if (whole <= 0.0) {
        return;  // the lap() after it counts it
    }
    m_lapFrom = now;
    for (std::size_t k = 0; k < stepParts; ++k) {
        m_lastStep.milliseconds[k] += took * all[k] / whole;
    }
}

//----------------------------------------------------------------------------
// The seams of a cloth: how far apart they are, when sewing is over and which
// of them stayed open.

namespace {

constexpr double givingUpAfter = 3.0_s;  // this long after the last thread is drawn in, a stitch that will not close is left as it is

}  // namespace

Vec3 Solver::sewnTo(const Thread& thread) const {
    if (thread.share[0] == 1.0) {
        return m_cloth.at[thread.a];
    }
    return m_cloth.at[thread.on[0]] * thread.share[0] + m_cloth.at[thread.on[1]] * thread.share[1] +
           m_cloth.at[thread.on[2]] * thread.share[2];
}

double Solver::gapOf(const Thread& thread) const { return std::max(0.0, length(m_cloth.at[thread.b] - sewnTo(thread)) - thread.apart); }

// The way the cloth faces at the first particle of a stitch through layers. On a fold the cloth has no one
// way: its triangles face opposite ways, and there it is shorter, down to nothing once they face as much one
// way as the other, so that a place that is nearly a fold does not jump between the two.
void Solver::findFront() {
    for (Thread& thread : m_threads) {
        if (thread.under == 0.0) {
            continue;
        }
        Vec3 sum{};
        double around = 0.0;
        for (uint32_t f = thread.firstFace; f < thread.firstFace + thread.faces; ++f) {
            const std::array<uint32_t, 3>& t = m_throughFaces[f];
            const Vec3 face = cross(m_cloth.at[t[1]] - m_cloth.at[t[0]], m_cloth.at[t[2]] - m_cloth.at[t[0]]);
            sum = sum + face, around += length(face);
        }
        const double size = length(sum);
        const double oneWay = around > 1e-12 ? std::clamp((size / around - 0.4) / 0.4, 0.0, 1.0) : 0.0;
        thread.front = oneWay > 0.0 ? sum * (oneWay / size) : Vec3{};
    }
}

// Each garment is sewn by itself: once its own seams are closed, or given up on, it is cloth like any other, whatever is
// still being sewn elsewhere. Cloth without a seam is so from the first step.
void Solver::checkTheSeams(double within) {
    if (!sewing()) {
        return;
    }
    m_seamsOf.assign(m_firstOf.size(), {});
    for (const Thread& thread : m_threads) {
        if (!thread.holds) {
            continue;
        }
        SeamsOf& of = m_seamsOf[m_garmentOf[m_cloth.panelOf[thread.a]]];
        of.any = true;
        of.drawnIn = of.drawnIn && thread.left == 0.0;
        of.widest = std::max(of.widest, gapOf(thread));
    }
    bool gaveUp = false;
    for (std::size_t panel = 0; panel < m_cloth.beingSewn.size(); ++panel) {
        const SeamsOf& of = m_seamsOf[m_garmentOf[panel]];
        if (m_cloth.beingSewn[panel] == 0 || !of.drawnIn) {
            continue;
        }
        if (m_drawnInAt[panel] < 0.0) {
            m_drawnInAt[panel] = m_time;
        }
        if (of.widest <= nearlyShutWithin) {
            m_nearlyShut[panel] = 1;
        }
        const bool closed = of.widest <= within;
        if (!closed && m_time - m_drawnInAt[panel] < givingUpAfter) {
            continue;
        }
        m_cloth.beingSewn[panel] = 0;
        if (of.any) {
            drape(static_cast<uint32_t>(panel));
        }
        gaveUp = gaveUp || !closed;
    }
    if (!sewing()) {
        markDraped();
    }
    if (gaveUp) {
        listOpenSeams();
    }
}

void Solver::sewAgain() {
    m_cloth.beingSewn.assign(m_firstOf.size(), 1);
    m_nearlyShut.assign(m_firstOf.size(), 0);
    m_drawnInAt.assign(m_firstOf.size(), -1.0);
    m_pulledFor = 0.0;
    m_orderKnown = false;
    m_open.clear();
    m_contact.sewAnew();
}

// How open sewing left the stitches, after cloth that had its seams sewn, and a little more, for a stitch carried to
// particles a little apart: those of seams that would not close aside. Sewing ends with stitches a little open where
// the cloth round them holds them so; drawn in again after every change, they would sew the whole garment again, and
// held up as cloth being sewn is, it would spring up the body.
double Solver::closedAfterAChange() const {
    if (sewing()) {
        return closedWithin;
    }
    double widest = 0.0;
    for (const Thread& thread : m_threads) {
        if (thread.holds && std::ranges::find(m_open, thread.seam, &OpenSeam::seam) == m_open.end()) {
            widest = std::max(widest, gapOf(thread));
        }
    }
    return std::max(joinedWithin, widest + closedWithin);
}

void Solver::keepClosedSeams(double within) {
    for (Thread& thread : m_threads) {
        if (gapOf(thread) <= within) {
            thread.left = 0.0;
        }
    }
    checkTheSeams(std::max(within, closedWithin));
}

void Solver::countAsSewn() {
    for (Thread& thread : m_threads) {
        thread.left = 0.0;
    }
    std::ranges::fill(m_cloth.beingSewn, uint8_t{0});
    listOpenSeams();  // sewn as far as it got: what is open was given up on
}

void Solver::neverHung(uint32_t panel) {
    if (m_firstOf[panel] != none) {
        std::ranges::fill_n(m_cloth.draped.begin() + m_firstOf[panel], std::ssize(m_positions[panel]), std::uint8_t{0});
    }
}

void Solver::carry(std::size_t panel,
                   const Motion& motion) {
    m_put[panel] = Put::Carried;
    if (m_firstOf[panel] == none) {
        return;
    }
    for (std::size_t i = m_firstOf[panel]; i < m_firstOf[panel] + m_positions[panel].size(); ++i) {
        m_cloth.at[i] = motion(m_cloth.at[i]);
        m_cloth.before[i] = motion(m_cloth.before[i]);
        m_cloth.speed[i] = motion.turned(m_cloth.speed[i]);
        if (i < m_cloth.from.size()) {
            m_cloth.from[i] = motion(m_cloth.from[i]);
        }
    }
}

void Solver::drawSeamsInAgain(double within) {
    show();
    for (Thread& thread : m_threads) {
        thread.left = gapOf(thread);
    }
    sewAgain();
    keepClosedSeams(within);
}

void Solver::markDraped() {
    for (std::size_t i = 0; i < m_cloth.at.size(); ++i) {
        if (!standsStill(m_cloth.panelOf[i])) {
            m_cloth.draped[i] = 1;
        }
    }
}

void Solver::listOpenSeams() {
    m_open.clear();
    for (const Thread& thread : m_threads) {
        if (!thread.holds || m_cloth.isSewn(thread.a) || gapOf(thread) <= joinedWithin) {
            continue;
        }
        if (std::ranges::find(m_open, thread.seam, &OpenSeam::seam) == m_open.end()) {
            m_open.push_back({thread.seam});
        }
    }
    measureOpenSeams();
}

// Run after every step: with no seam open, as is usual, it costs nothing.
void Solver::measureOpenSeams() {
    for (OpenSeam& open : m_open) {
        open.widest = 0.0;
        for (const Thread& thread : m_threads) {
            if (thread.holds && thread.seam == open.seam) {
                open.widest = std::max(open.widest, gapOf(thread));
            }
        }
    }
    std::erase_if(m_open, [](const OpenSeam& open) { return open.widest <= joinedWithin; });
}

}  // namespace twintailor::sim::xpbd
