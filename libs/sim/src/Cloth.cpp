#include "twintailor/sim/Cloth.h"

#include <algorithm>
#include <array>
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
#include <utility>
#include <vector>

#include <emmintrin.h>

#include "Arranging.h"
#include "Spread.h"
#include "Touching.h"
#include "twintailor/sim/Body.h"

namespace twintailor::sim {

namespace {

constexpr std::uint32_t none = 0xFFFFFFFFU;   // as a panel's first particle: it has none
constexpr double stepSeconds = 1.0 / 60.0;  // how far Cloth::step moves time on
// How many sub-steps a step is cut into, for cloth with particles defaultParticleDistance apart; finer cloth
// takes more, in proportion (Cloth::substeps), up to the most.
constexpr int subSteps = 30;
constexpr int mostSubSteps = 960;
// g/s2 for each % a fabric stretches (Fabric::stretchWarp): the pull it is measured with, over the part longer it
// gets. On the bias the threads only turn, and cloth is four times as easy to shear as to stretch so.
constexpr double stretchPull = 98.07 * 1000.0 * 100.0, biasPull = 98.07 * 1000.0 * 5.0 / 4.0;
constexpr double closedWithin = 0.2;        // cm: a stitch this short is closed

// How far from a crease's line, in particle distances, particles on its two sides are left to the crease: it alone
// keeps them apart, by its angle and the gap its layers need. Kept apart by their distance as well, the two pushed
// the cloth to and fro for good, and a pleat pressed by creases never came to rest. So are two particles that each
// lie on a crease turned the same way: the edges of two folds, which meet side by side as a knife pleat's fold
// meets the next pleat's, and which a particle distance between them would push open. Folds turned the other way
// (the two of one pleat) lie a layer apart and are kept apart as all other cloth.
constexpr double besideACrease = 1.25;

// Whether two places of a flat panel lie on the two sides of a crease, each within `reach` of its line.
bool acrossACrease(const std::vector<CreaseLine>& creases, Vec2 one, Vec2 other, double reach) {
    return std::ranges::any_of(creases, [&](const CreaseLine& line) {
        const Vec2 along = line.end - line.start;
        if (dot(along, along) < 1e-12) return false;
        return cross(along, one - line.start) * cross(along, other - line.start) < 0.0 && distanceToSegment(one, line.start, line.end) <= reach &&
               distanceToSegment(other, line.start, line.end) <= reach;
    });
}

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
    Vec2 along{};         // the way the line runs on the flat panel
    double length = 0.0;
    double sharp = 0.0;   // cm: the radius of a fold pressed sharp, its two layers a layer apart
    double radius = 0.0;  // cm: its radius where nothing presses it
    bool sewnAtStart = false, sewnAtEnd = false;

    // Its radius `far` cm along the line.
    double radiusAt(double far) const {
        double grown = 1.0;
        if (sewnAtStart) grown = std::min(grown, far / (roundGrowsOver * radius));
        if (sewnAtEnd) grown = std::min(grown, (length - far) / (roundGrowsOver * radius));
        return sharp + (radius - sharp) * std::clamp(grown, 0.0, 1.0);
    }
    struct Turned {
        double turn = 0.0;  // radians, as a hinge's
        double off = 0.0;   // cm from the line to the middle of the side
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
            const double across = cross(along, from), far = dot(along, from);
            reached = reached || (std::abs(across) < band / 2.0 && far > -1e-6 && far < length + 1e-6);
            // Round the circle within the band, straight on beyond it; towards the front for a turn that is positive.
            const double onIt = std::clamp(across, -band / 2.0, band / 2.0), angle = onIt / round, beyond = across - onIt;
            rolled[k] = {far, round * std::sin(angle) + beyond * std::cos(angle), std::copysign(round * (1.0 - std::cos(angle)) + beyond * std::sin(angle), whole)};
        }
        if (!reached) return std::nullopt;
        const Vec3 edge = rolled[1] - rolled[0];
        const Vec3 left = cross(edge, rolled[2] - rolled[0]), right = cross(rolled[0] - rolled[1], rolled[3] - rolled[1]);
        if (length3(edge) < 1e-12 || length3(left) < 1e-12 || length3(right) < 1e-12) return std::nullopt;
        const Vec3 leftFacing = normalized(left), rightFacing = normalized(right);
        const double turn = std::atan2(dot(cross(rightFacing, leftFacing), edge) / length3(edge), dot(rightFacing, leftFacing));
        if (std::abs(turn) < hardlyTurned) return std::nullopt;
        return Turned{turn, std::abs(cross(along, middle - line->start))};
    }
    static double length3(Vec3 v) { return twintailor::length(v); }
};

// The creases of a panel whose folds are round.
// `sewn` says for each of the panel's particles whether a stitch holds it.
std::vector<RoundFold> roundFoldsOf(const PanelMesh& panel, const std::vector<char>& sewn) {
    std::vector<RoundFold> folds;
    for (const CreaseLine& line : panel.creases) {
        const double length = twintailor::length(line.end - line.start);
        const double radius = panel.roundOf(line), sharp = panel.layerGap / 2.0;
        if (length < 1e-9 || radius <= 0.0) continue;
        // Whether the line ends on an edge that is sewn: the particle of the line nearest that end is on an
        // edge with a particle a stitch holds. A pleat is sewn so at its edge, its inner folds with it.
        const auto crease = static_cast<uint32_t>(&line - panel.creases.data());
        const auto sewnAt = [&](Vec2 end) {
            uint32_t nearest = none;
            for (const sim::Hinge& hinge : panel.hinges)
                for (const uint32_t k : {hinge.a, hinge.b})
                    if (hinge.crease == crease && k < panel.points.size() && (nearest == none || twintailor::length(panel.points[k] - end) < twintailor::length(panel.points[nearest] - end))) nearest = k;
            if (nearest == none || sewn.empty()) return false;
            for (const EdgeParticles& edge : panel.edges)
                if (std::ranges::contains(edge.points, nearest) && std::ranges::any_of(edge.points, [&](uint32_t k) { return k < sewn.size() && sewn[k] != 0; })) return true;
            return false;
        };
        folds.push_back({&line, (line.end - line.start) * (1.0 / length), length, sharp, radius, sewnAt(line.start), sewnAt(line.end)});
    }
    return folds;
}

constexpr double touchingBeyond = 0.1;  // cm: cloth pushes cloth away from this much further than it is thick
// How far apart layers of cloth `thickness` thick lie on each other: as far as cloth keeps from cloth
// (Cloth::keepTrianglesApart). A stitch through layers holds them that far apart too.
constexpr double layersApart(double thickness) { return thickness + touchingBeyond; }

// Finds, for a spot on a panel, the triangle of a mesh it lies in, and how
// its three corners share it (weights adding up to one). Off the mesh, it is
// the nearest triangle, and the weights carry on beyond it.
class Locator {
public:
    explicit Locator(const PanelMesh& mesh) : mesh_(mesh) {
        if (mesh.points.empty() || mesh.triangles.empty()) return;
        box_ = *bounds(mesh.points);
        // About two triangles to a cell.
        const Vec2 size = box_.max - box_.min;
        const double area = std::max(size.x * size.y, 1e-9);
        cell_ = std::max(std::sqrt(area / static_cast<double>(mesh.triangles.size())) * 1.5, 1e-6);
        columns_ = std::clamp(static_cast<int>(size.x / cell_) + 1, 1, 2000);
        rows_ = std::clamp(static_cast<int>(size.y / cell_) + 1, 1, 2000);
        cells_.resize(static_cast<std::size_t>(columns_) * rows_);
        for (std::size_t t = 0; t < mesh.triangles.size(); ++t) {
            const auto& corners = mesh.triangles[t];
            Bounds around{mesh.points[corners[0]], mesh.points[corners[0]]};
            for (const uint32_t c : corners) around.include(mesh.points[c]);
            for (int row = rowOf(around.min.y); row <= rowOf(around.max.y); ++row)
                for (int column = columnOf(around.min.x); column <= columnOf(around.max.x); ++column)
                    cells_[static_cast<std::size_t>(row) * columns_ + column].push_back(static_cast<uint32_t>(t));
        }
    }

    // A spot as the corners of a triangle share it.
    struct Found {
        std::array<uint32_t, 3> corners{};
        std::array<double, 3> weight{1.0, 0.0, 0.0};
        bool inside = false;  // in a triangle of the mesh, not beyond the nearest
        // A value at the spot, from the values at the mesh's points.
        constexpr Vec3 blend(const Vec3* values) const { return values[corners[0]] * weight[0] + values[corners[1]] * weight[1] + values[corners[2]] * weight[2]; }
    };
    Found find(Vec2 spot) const {
        if (cells_.empty()) return {};
        if (spot.x >= box_.min.x && spot.x <= box_.max.x && spot.y >= box_.min.y && spot.y <= box_.max.y)
            for (const uint32_t t : cells_[static_cast<std::size_t>(rowOf(spot.y)) * columns_ + columnOf(spot.x)]) {
                const std::array<double, 3> weight = weights(t, spot);
                if (weight[0] >= -1e-9 && weight[1] >= -1e-9 && weight[2] >= -1e-9) return {mesh_.triangles[t], weight, true};
            }
        // Off the mesh (or in a hole): the triangle that comes nearest.
        double nearest = 1e300;
        uint32_t closest = 0;
        for (std::size_t t = 0; t < mesh_.triangles.size(); ++t) {
            const auto& c = mesh_.triangles[t];
            const double away = std::min({distanceToSegment(spot, mesh_.points[c[0]], mesh_.points[c[1]]), distanceToSegment(spot, mesh_.points[c[1]], mesh_.points[c[2]]),
                                          distanceToSegment(spot, mesh_.points[c[2]], mesh_.points[c[0]])});
            if (away < nearest) {
                nearest = away;
                closest = static_cast<uint32_t>(t);
            }
        }
        return {mesh_.triangles[closest], weights(closest, spot)};
    }

private:
    int columnOf(double x) const { return std::clamp(static_cast<int>((x - box_.min.x) / cell_), 0, columns_ - 1); }
    int rowOf(double y) const { return std::clamp(static_cast<int>((y - box_.min.y) / cell_), 0, rows_ - 1); }
    // How the corners of a triangle share a point; all to the first for one with no area.
    std::array<double, 3> weights(uint32_t t, Vec2 p) const {
        const auto& c = mesh_.triangles[t];
        const Vec2 a = mesh_.points[c[0]], b = mesh_.points[c[1]], d = mesh_.points[c[2]];
        const double whole = cross(b - a, d - a);
        if (std::abs(whole) < 1e-14) return {1.0, 0.0, 0.0};
        const double second = cross(p - a, d - a) / whole, third = cross(b - a, p - a) / whole;
        return {1.0 - second - third, second, third};
    }
    const PanelMesh& mesh_;
    Bounds box_;
    double cell_ = 1.0;
    int columns_ = 0, rows_ = 0;
    std::vector<std::vector<uint32_t>> cells_;
};

} // namespace

Cloth::Cloth(const ClothMesh& mesh, const Placement& start, Behaviour behaviour) : behaviour_(behaviour) {
    firstOf_.assign(mesh.panels.size(), none);
    creasesOf_.resize(mesh.panels.size());
    kept_.resize(mesh.panels.size());
    positions_.resize(mesh.panels.size());
    for (const PanelMesh& panel : mesh.panels) {
        const double grain = panel.grain * std::numbers::pi / 180.0;
        stiffness_.push_back({stiffnessOf((panel.stiffnessWarp + panel.stiffnessWeft) / 2.0), stiffnessOf((panel.stiffnessWarp - panel.stiffnessWeft) / 2.0), {-std::sin(grain), std::cos(grain)}});
        slowness_.push_back(panel.damping / 100.0 / (2.0 * std::numbers::pi));  // a loss factor at one swing a second
    }
    // Each side of a triangle that no other shares, by its two particles: from, to and the triangle's far corner.
    std::map<std::pair<uint32_t, uint32_t>, std::array<uint32_t, 3>> outline;
    // How far short of its whole turn a fold leans: folded, the two layers lie a layer apart and the
    // fold between them, so each of its two triangles leans as far as its own far corner stands from the
    // line. In a mesh whose far corners stand differently on the two sides, each leans by its own.
    const auto turnOf = [](double degrees, std::array<double, 2> stands, double gap) {
        const double whole = std::abs(radians(degrees));
        const double leans = std::atan2(gap / 2.0 * std::sin(whole / 2.0), std::max(stands[0], 1e-9)) + std::atan2(gap / 2.0 * std::sin(whole / 2.0), std::max(stands[1], 1e-9));
        return std::copysign(std::max(whole - leans, 0.0), degrees);
    };
    // The particles a stitch holds, panel by panel.
    std::vector<std::vector<char>> sewn(mesh.panels.size());
    for (const Stitch& stitch : mesh.stitches)
        for (const auto& [panel, point] : {std::pair{stitch.panelA, stitch.pointA}, std::pair{stitch.panelB, stitch.pointB}}) {
            if (panel >= mesh.panels.size() || point >= mesh.panels[panel].points.size()) continue;
            if (sewn[panel].empty()) sewn[panel].assign(mesh.panels[panel].points.size(), 0);
            sewn[panel][point] = 1;
        }
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        const PanelMesh& panel = mesh.panels[p];
        if (p > 0) kept_[p] = kept_[p - 1];  // a panel with no cloth ends where the one before it does
        if (p >= start.size() || start[p].size() != panel.points.size() || panel.triangles.empty()) continue;
        const std::vector<RoundFold> roundFolds = roundFoldsOf(panel, sewn[p]);
        const auto first = static_cast<uint32_t>(at_.size());
        firstOf_[p] = first;
        at_.insert(at_.end(), start[p].begin(), start[p].end());
        panelOf_.insert(panelOf_.end(), panel.points.size(), static_cast<uint32_t>(p));
        friction_.insert(friction_.end(), panel.points.size(), panel.friction);
        flat_.insert(flat_.end(), panel.points.begin(), panel.points.end());
        positions_[p] = start[p];
        creasesOf_[p] = {panel.creases, besideACrease * panel.particleDistance};
        for (const Vec2 point : panel.points) {
            char on = 0;
            for (const CreaseLine& line : panel.creases)
                if (distanceToSegment(point, line.start, line.end) < 1e-6) on = line.angle > 0.0 ? 1 : 2;
            onACrease_.push_back(on);
        }

        // A particle weighs a third of each triangle it is a corner of.
        std::vector<double> mass(panel.points.size(), 0.0);
        // Each side of a triangle keeps its flat length. A side shared by two
        // triangles also resists bending, unless it is a crease: their far
        // corners are kept apart, and they are kept in one plane.
        const auto link = [&](std::vector<Link>& links, uint32_t a, uint32_t b) { links.push_back({first + a, first + b, length(panel.points[b] - panel.points[a])}); };
        const bool stretches = std::max({panel.stretchWarp, panel.stretchWeft, panel.stretchBias}) > 0.0;
        const std::ptrdiff_t firstWeave = std::ssize(weaves_);
        const double grain = panel.grain * std::numbers::pi / 180.0;
        const Vec2 warp{-std::sin(grain), std::cos(grain)}, weft{std::cos(grain), std::sin(grain)};
        std::map<std::pair<uint32_t, uint32_t>, uint32_t> farCorner;
        // A crease's side, by its two particles: its angle and hold; and the triangle first seen along it.
        std::map<std::pair<uint32_t, uint32_t>, const sim::Hinge*> creased;
        for (const sim::Hinge& hinge : panel.hinges) creased.emplace(std::minmax(hinge.a, hinge.b), &hinge);
        std::map<std::pair<uint32_t, uint32_t>, std::array<uint32_t, 3>> firstAlong;
        for (const std::array<uint32_t, 3>& t : panel.triangles) {
            const Vec2 a = panel.points[t[0]], b = panel.points[t[1]], c = panel.points[t[2]];
            const double area = std::abs(cross(b - a, c - a)) / 2.0;
            faces_.push_back({first + t[0], first + t[1], first + t[2]});
            if (const double twice = cross(b - a, c - a); stretches && std::abs(twice) > 1e-9) {
                // With the four begun last that has room and none of its particles.
                const std::array<uint32_t, 3>& who = faces_.back();
                const auto takes = [&](const Weave& weave) {
                    return weave.used < Weave::lanes && std::ranges::none_of(weave.particles, [&](const auto& corner) {
                        return std::ranges::any_of(corner.begin(), corner.begin() + static_cast<std::ptrdiff_t>(weave.used), [&](uint32_t particle) { return std::ranges::contains(who, particle); });
                    });
                };
                const auto recent = weaves_.end() - std::min<std::ptrdiff_t>(std::ssize(weaves_) - firstWeave, 32);
                auto weave = std::find_if(recent, weaves_.end(), takes);
                if (weave == weaves_.end()) weave = weaves_.emplace(weaves_.end());
                for (std::size_t lane = weave->used++; lane < Weave::lanes; ++lane) {
                    for (std::size_t k = 0; k < 3; ++k) weave->particles[k][lane] = who[k];
                    weave->warp[0][lane] = static_cast<float>(cross(a - c, warp) / twice), weave->warp[1][lane] = static_cast<float>(cross(b - a, warp) / twice);
                    weave->weft[0][lane] = static_cast<float>(cross(a - c, weft) / twice), weave->weft[1][lane] = static_cast<float>(cross(b - a, weft) / twice);
                    weave->warpGives[lane] = static_cast<float>(panel.stretchWarp / (stretchPull * area));
                    weave->weftGives[lane] = static_cast<float>(panel.stretchWeft / (stretchPull * area));
                    weave->biasGives[lane] = static_cast<float>(panel.stretchBias / (biasPull * area));
                }
            }
            for (const uint32_t corner : t) mass[corner] += area * (panel.weight / 10000.0) / 3.0;  // g/m2 to g/cm2
            for (int i = 0; i < 3; ++i) {
                const uint32_t from = t[i], to = t[(i + 1) % 3], far = t[(i + 2) % 3];
                const auto side = std::minmax(from, to);
                const auto seen = farCorner.find(side);
                if (seen == farCorner.end()) {
                    farCorner.emplace(side, far);
                    outline.insert_or_assign(std::minmax(first + from, first + to), std::array<uint32_t, 3>{first + from, first + to, first + far});
                    if (creased.contains(side)) firstAlong[side] = {from, to, far};
                    link(edges_, from, to);
                } else {
                    // A round fold turns every side it reaches, the one nearest its line the most.
                    const std::array<uint32_t, 4> round{to, from, seen->second, far};
                    const RoundFold* nearest = nullptr;
                    RoundFold::Turned turnedBy{};
                    for (const RoundFold& fold : roundFolds)
                        if (const auto turned = fold.turned({panel.points[round[0]], panel.points[round[1]], panel.points[round[2]], panel.points[round[3]]}); turned && (!nearest || turned->off < turnedBy.off))
                            nearest = &fold, turnedBy = *turned;
                    const auto crease = creased.find(side);
                    if (nearest && nearest->line->holdAt((panel.points[from] + panel.points[to]) * 0.5) > 0.0) {
                        hinges_.push_back({first + round[0], first + round[1], first + round[2], first + round[3], turnedBy.turn, nearest->line->holdAt((panel.points[from] + panel.points[to]) * 0.5), 0.0, none, none,
                                           crease == creased.end()});
                    } else if (crease != creased.end() && panel.creases[crease->second->crease].holdAt((panel.points[from] + panel.points[to]) * 0.5) > 0.0) {
                        const std::array<uint32_t, 3>& along = firstAlong[side];  // the first triangle's side, its far corner on the left
                        const CreaseLine& line = panel.creases[crease->second->crease];
                        // Folded, the two layers lie a layer apart and the crease between them: its two triangles lean
                        // a little short of the full turn, as far as the far corners stand from the line.
                        const Vec2 sideFrom = panel.points[along[0]], sideTo = panel.points[along[1]];
                        const double sideLength = std::max(length(sideTo - sideFrom), 1e-9);
                        const std::array<double, 2> stands{std::abs(cross(sideTo - sideFrom, panel.points[along[2]] - sideFrom)) / sideLength,
                                                           std::abs(cross(sideTo - sideFrom, panel.points[far] - sideFrom)) / sideLength};
                        const double turned = line.angleAt((sideFrom + sideTo) * 0.5);  // as far as the crease is open there
                        hinges_.push_back({first + along[0], first + along[1], first + along[2], first + far, turnOf(turned, stands, panel.layerGap), line.holdAt((sideFrom + sideTo) * 0.5)});
                    } else {
                        link(folds_, seen->second, far);
                        const Vec2 atFrom = panel.points[from], atTo = panel.points[to];
                        bends_.push_back(bendOf({first + from, first + to, first + seen->second, first + far}, {atFrom, atTo, panel.points[seen->second]}, {atFrom, atTo, panel.points[far]}));
                    }
                    seen->second = none;  // a side of two triangles is not on the outline
                    outline.erase(std::minmax(first + from, first + to));
                }
            }
        }
        kept_[p] = {edges_.size(), weaves_.size(), folds_.size(), bends_.size(), hinges_.size(), stretches};
        clothPanels_.push_back(static_cast<uint32_t>(p));
        for (const double m : mass) lightness_.push_back(m > 0.0 ? 1.0 / m : 0.0);
    }
    show();
    before_ = at_;
    speed_.assign(at_.size(), Vec3{});
    own_ = lightness_;
    out_.assign(mesh.panels.size(), 0);
    draped_.assign(at_.size(), 0);
    put_.assign(mesh.panels.size(), Put::Arranged);
    // Particles are kept six tenths of a typical triangle side apart: close
    // enough that neighbours in the mesh are left alone, far enough that one
    // layer's particles cannot slip between another's. That holds a cloth as
    // thick as a new document's; a thicker one is kept further apart by as much
    // as it is thicker, a thinner one nearer.
    for (std::size_t p = 0; p < mesh.panels.size(); ++p)
        if (firstOf_[p] != none) thickness_ = std::max(thickness_, mesh.panels[p].thickness);
    for (const Stitch& stitch : mesh.stitches) {
        if (stitch.panelA >= firstOf_.size() || stitch.panelB >= firstOf_.size()) continue;
        if (firstOf_[stitch.panelA] == none || firstOf_[stitch.panelB] == none) continue;
        const uint32_t a = firstOf_[stitch.panelA] + stitch.pointA, b = firstOf_[stitch.panelB] + stitch.pointB;
        Thread thread{a, b, 0.0, stitch.seam};
        thread.on = {a, a, a};
        if (stitch.under != 0.0) {
            thread.under = stitch.under;
            // The layers between lie as far apart as cloth keeps from cloth (keepTrianglesApart): held nearer,
            // the stitch and the cloth between would push each other to and fro for good.
            thread.apart = thickness_ > 0.0 ? std::abs(stitch.under) / thickness_ * layersApart(thickness_) : 0.0;
            const PanelMesh& flat = mesh.panels[stitch.panelA];
            thread.firstFace = static_cast<uint32_t>(throughFaces_.size());
            Vec2 in{};
            for (const std::array<uint32_t, 3>& t : flat.triangles)
                if (std::ranges::contains(t, stitch.pointA)) {
                    throughFaces_.push_back({firstOf_[stitch.panelA] + t[0], firstOf_[stitch.panelA] + t[1], firstOf_[stitch.panelA] + t[2]});
                    in = in + (flat.points[t[0]] + flat.points[t[1]] + flat.points[t[2]]) * (1.0 / 3.0) - flat.points[stitch.pointA];
                }
            thread.faces = static_cast<uint32_t>(throughFaces_.size()) - thread.firstFace;
            // Sewn in from the edge: to the place `lap` in from a, in the triangle that holds it.
            if (stitch.lap > 0.0 && length(in) > 1e-9)
                if (const Locator::Found place = Locator(flat).find(flat.points[stitch.pointA] + in * (stitch.lap / length(in))); place.inside) {
                    for (std::size_t k = 0; k < 3; ++k) thread.on[k] = firstOf_[stitch.panelA] + place.corners[k];
                    thread.share = place.weight;
                }
        }
        threads_.push_back(thread);
    }
    findFront();
    for (Thread& thread : threads_) thread.left = gapOf(thread);
    // What keepLayersInOrder looks at: the particles beside the second particle of each stitch through
    // layers with the triangles round its first, two triangles from it, and the sides at the one with the
    // sides at the other.
    {
        std::vector<std::array<uint32_t, 3>> triangles;
        for (std::size_t p = 0; p < mesh.panels.size(); ++p)
            if (firstOf_[p] != none)
                for (const std::array<uint32_t, 3>& t : mesh.panels[p].triangles) triangles.push_back({firstOf_[p] + t[0], firstOf_[p] + t[1], firstOf_[p] + t[2]});
        std::vector<std::vector<uint32_t>> facesAt(at_.size());
        for (uint32_t f = 0; f < triangles.size(); ++f)
            for (const uint32_t corner : triangles[f]) facesAt[corner].push_back(f);
        // Not past a crease: the cloth beyond it is turned, and is another layer.
        std::vector<char> creased(at_.size(), 0);
        for (const Hinge& hinge : hinges_)
            if (!hinge.beside) creased[hinge.a] = creased[hinge.b] = 1;
        const auto round = [&](uint32_t particle) {
            std::vector<uint32_t> faces = facesAt[particle];
            for (std::size_t n = 0, first = faces.size(); n < first; ++n)
                for (const uint32_t corner : triangles[faces[n]])
                    for (const uint32_t f : facesAt[corner])
                        if (!creased[corner] && !std::ranges::contains(faces, f)) faces.push_back(f);
            return faces;
        };
        for (uint32_t n = 0; n < threads_.size(); ++n) {
            const Thread& thread = threads_[n];
            if (thread.under == 0.0) continue;
            std::vector<uint32_t> beside;
            for (const uint32_t f : facesAt[thread.b])
                for (const uint32_t corner : triangles[f])
                    if (corner != thread.b && !std::ranges::contains(beside, corner)) beside.push_back(corner);
            const std::vector<uint32_t> over = round(thread.a);
            for (const uint32_t f : over)
                for (const uint32_t particle : beside)
                    if (!std::ranges::contains(triangles[f], particle)) layered_.push_back({particle, triangles[f], n});
            // The sides at the second particle, with the sides round the first.
            for (const uint32_t under : facesAt[thread.b])
                for (std::size_t i = 0; i < 3; ++i) {
                    const std::array<uint32_t, 2> low{std::min(triangles[under][i], triangles[under][(i + 1) % 3]), std::max(triangles[under][i], triangles[under][(i + 1) % 3])};
                    for (const uint32_t f : facesAt[thread.a])
                        for (std::size_t k = 0; k < 3; ++k) {
                            const std::array<uint32_t, 2> high{std::min(triangles[f][k], triangles[f][(k + 1) % 3]), std::max(triangles[f][k], triangles[f][(k + 1) % 3])};
                            if (low[0] != high[0] && low[0] != high[1] && low[1] != high[0] && low[1] != high[1]) layeredSides_.push_back({low, high, n});
                        }
                }
        }
        const auto sameSides = [](const LayeredSides& one) { return std::pair{one.under, one.over}; };
        std::ranges::stable_sort(layeredSides_, {}, sameSides);
        layeredSides_.erase(std::ranges::unique(layeredSides_, {}, sameSides).begin(), layeredSides_.end());
        // One stitch says it for a particle and a triangle: the stitches beside it say the same.
        const auto same = [](const Layered& one) { return std::pair{one.particle, one.face}; };
        std::ranges::stable_sort(layered_, {}, same);
        layered_.erase(std::ranges::unique(layered_, {}, same).begin(), layered_.end());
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
        if (stitch.panelA >= firstOf_.size() || stitch.panelB >= firstOf_.size() || firstOf_[stitch.panelA] == none || firstOf_[stitch.panelB] == none) continue;
        const uint32_t one = firstOf_[stitch.panelA] + stitch.pointA, other = firstOf_[stitch.panelB] + stitch.pointB;
        if (stitch.under == 0.0) lieOnEachOther.emplace_back(std::min(one, other), std::max(one, other));
        // Start to start the two fronts face opposite ways: the seam folds towards the front of its first side,
        // whose triangle the hinge is read from.
        // A seam with no fold has stitches that turn nothing and hold all: it folds as the cloth pleases.
        if ((stitch.fold == 0.0 && stitch.hold > 0.0) || stitch.under != 0.0) continue;
        sewnTo[one].push_back({other, stitch.fold, stitch.hold});
    }
    std::ranges::sort(lieOnEachOther);
    const auto standsFrom = [&](const std::array<uint32_t, 3>& side) {
        const Vec2 from = flat_[side[0]], to = flat_[side[1]];
        return std::abs(cross(to - from, flat_[side[2]] - from)) / std::max(length(to - from), 1e-9);
    };
    for (const auto& [ends, side] : outline) {
        const auto from = sewnTo.find(side[0]), to = sewnTo.find(side[1]);
        if (from == sewnTo.end() || to == sewnTo.end()) continue;
        for (const auto& [sewnFrom, fold, hold] : from->second)
            for (const Folded& sewnEnd : to->second) {
                const auto other = outline.find(std::minmax(sewnFrom, sewnEnd.to));
                if (other == outline.end()) continue;
                if (const double faded = 1.0 - std::min(std::abs(fold) / CreaseLine::fadesBelow, 1.0); faded > 0.0) {
                    // As far apart as the two far corners are with both triangles flat, the seam's side between them.
                    const auto alongOf = [&](const std::array<uint32_t, 3>& of, uint32_t start) {
                        const uint32_t end = of[0] == start ? of[1] : of[0];
                        return dot(flat_[of[2]] - flat_[start], flat_[end] - flat_[start]) / std::max(length(flat_[end] - flat_[start]), 1e-9);
                    };
                    const double along = alongOf(side, side[0]) - alongOf(other->second, sewnFrom), across = standsFrom(side) + standsFrom(other->second);
                    seamFolds_.push_back({side[2], other->second[2], std::sqrt(along * along + across * across)});
                    seamBends_.push_back(bendOf({side[0], side[1], side[2], other->second[2]}, {flat_[side[0]], flat_[side[1]], flat_[side[2]]},
                                                {flat_[sewnFrom], flat_[sewnEnd.to], flat_[other->second[2]]}));
                    seamFoldEnds_.push_back({{side[0], sewnFrom, side[1], sewnEnd.to}, faded});
                }
                if (fold == 0.0 || hold <= 0.0) continue;
                const std::array<double, 2> stands{standsFrom(side), standsFrom(other->second)};
                // Its two far corners stitched to each other lie on each other: there the fold leans nothing.
                const bool stitchedShut = std::ranges::binary_search(lieOnEachOther, std::pair{std::min(side[2], other->second[2]), std::max(side[2], other->second[2])});
                hinges_.push_back({side[0], side[1], side[2], other->second[2], turnOf(fold, stands, stitchedShut ? 0.0 : mesh.panels[panelOf_[side[0]]].layerGap), hold, 0.0, sewnFrom, sewnEnd.to});
            }
    }

    checkTheSeams();
    findAlone();
    // Finer cloth takes more sub-steps, so that it holds its lengths as well as cloth at the default distance.
    double finest = defaultParticleDistance;
    for (std::size_t p = 0; p < mesh.panels.size(); ++p)
        if (firstOf_[p] != none) finest = std::min(finest, mesh.panels[p].particleDistance);
    substeps_ = std::clamp(static_cast<int>(std::ceil(subSteps * defaultParticleDistance / finest - 1e-9)), subSteps, mostSubSteps);
    if (!edges_.empty()) {
        std::vector<double> lengths;
        lengths.reserve(edges_.size());
        for (const Link& edge : edges_) lengths.push_back(edge.rest);
        const auto median = lengths.begin() + std::ssize(lengths) / 2;
        std::ranges::nth_element(lengths, median);
        apart_ = 0.6 * *median + thickerThanHeld();
    }
}

void Cloth::show() {
    for (std::size_t p = 0; p < firstOf_.size(); ++p)
        if (firstOf_[p] != none) std::copy_n(at_.begin() + firstOf_[p], positions_[p].size(), positions_[p].begin());
}

void Cloth::leaveOut(const std::vector<uint32_t>& panels) {
    std::vector<char> out(out_.size(), 0);
    for (const uint32_t panel : panels)
        if (panel < out.size()) out[panel] = 1;
    if (out == out_) return;
    if (held_ && out[panelOf_[held_->particle]]) letGo();
    for (std::size_t i = 0; i < at_.size(); ++i) {
        const uint32_t panel = panelOf_[i];
        if (out[panel] == out_[panel]) continue;
        lightness_[i] = out[panel] ? 0.0 : own_[i];
        speed_[i] = {};
        before_[i] = at_[i];
    }
    out_ = std::move(out);
    searchedAt_.clear();  // what is near what is searched for again
    bool joined = false;
    for (Thread& thread : threads_) {
        const bool holds = !out_[panelOf_[thread.a]] && !out_[panelOf_[thread.b]];
        if (holds && !thread.holds) {  // taken back: drawn closed again from where its two sides are
            thread.left = gapOf(thread);
            joined = true;
        }
        thread.holds = holds;
    }
    if (joined) sewAgain();
    if (!sewing()) markDraped();
    measureOpenSeams();  // a seam of a panel left out holds nothing: it is not open any more
    findAlone();
}

namespace {

constexpr double underTheHand = 4.0;  // cm along the cloth: this much round the held particle is led through other cloth

} // namespace

std::optional<uint32_t> Cloth::particleAt(uint32_t panel, uint32_t point) const {
    if (panel >= firstOf_.size() || firstOf_[panel] == none || point >= positions_[panel].size()) return std::nullopt;
    return firstOf_[panel] + point;
}

void Cloth::hold(uint32_t panel, uint32_t point, Vec3 to) {
    const std::optional<uint32_t> particle = particleAt(panel, point);
    if (!particle || out_[panel] || !somewhere(to)) return;
    if (held_ && held_->particle == *particle) {
        held_->to = to;
        return;
    }
    letGo();
    held_ = Held{*particle, lightness_[*particle], to};
    lightness_[*particle] = 0.0;  // the hand moves it; the cloth does not
    // The cloth under the hand: what is within the hand's reach of the particle along the cloth, and
    // across its seams.
    std::vector<double> along(at_.size(), std::numeric_limits<double>::infinity());
    along[*particle] = 0.0;
    for (bool nearer = true; nearer;) {
        nearer = false;
        const auto reach = [&](uint32_t a, uint32_t b, double far) {
            if (along[a] + far < along[b] && along[a] + far <= underTheHand) along[b] = along[a] + far, nearer = true;
            if (along[b] + far < along[a] && along[b] + far <= underTheHand) along[a] = along[b] + far, nearer = true;
        };
        for (const Link& edge : edges_) reach(edge.a, edge.b, edge.rest);
        for (const Thread& thread : threads_)
            if (thread.holds) reach(thread.a, thread.b, 0.0);
    }
    led_.assign(at_.size(), 0);
    for (std::size_t i = 0; i < at_.size(); ++i)
        if (along[i] <= underTheHand) led_[i] = 1;
}

void Cloth::letGo() {
    if (!held_) return;
    lightness_[held_->particle] = held_->lightness;
    held_.reset();
    led_.clear();
    eagerness_ = 1.0;  // what the hand left through other cloth is moved out at full strength
}

void Cloth::pin(uint32_t panel, uint32_t point) {
    const std::optional<uint32_t> particle = particleAt(panel, point);
    if (!particle) return;
    if (held_ && held_->particle == *particle) letGo();
    own_[*particle] = lightness_[*particle] = 0.0;
}

std::vector<uint32_t> Cloth::draped() const {
    std::vector<uint32_t> panels;
    for (std::size_t p = 0; p < firstOf_.size(); ++p)
        if (firstOf_[p] != none && draped_[firstOf_[p]] != 0) panels.push_back(static_cast<uint32_t>(p));
    return panels;
}

void Cloth::drape(uint32_t panel) {
    if (panel < firstOf_.size() && firstOf_[panel] != none)
        std::ranges::fill_n(draped_.begin() + firstOf_[panel], std::ssize(positions_[panel]), std::uint8_t{1});
}

bool Cloth::sound() const {
    return std::ranges::all_of(at_, somewhere);
}

//----------------------------------------------------------------------------
// Cloth::step, a sixtieth of a second of the cloth's motion: the particles
// move freely and are then put right, sub-step by sub-step.

namespace {

constexpr double outOfReach = std::numeric_limits<double>::infinity();  // a body too far to be met this step
constexpr double gravity = 981.0;     // cm per second squared
constexpr double seamSpeed = 40.0;    // cm per second: how fast a stitch's thread is drawn in
constexpr double leadSpeed = 300.0;    // cm per second: how fast a held particle follows the hand
constexpr double heldWhileSewing = 0.03;  // how much of its weight cloth feels while its seams are closing
constexpr double topSpeed = 600.0;    // cm per second: nothing moves faster than this
constexpr double restingWithin = 0.05;  // cm: resting cloth comes no further than this inside its distance from the body
constexpr int mostWaysOut = 32;         // tries to bring a particle from deep inside the body out of it
constexpr double mostTurnPerPass = 0.1;  // radians: how far a crease turns its two sides in one correction, so that a fold closes over a few
// How much more a Bend's stiffness leans to the warp's or the weft's than its own way does: cloth curved along its
// warp is bent at sides that run every way, and those halfway would even the two out.
constexpr double leansMore = 2.3;
// How much of a Bend's correction is made at a time. All of it, and very stiff cloth over a thin bar creeps
// along it for good: past a gentle bend the shortest way to flat squeezes the triangles.
constexpr double bendPart = 0.6;

// A point put at least `distance` out of the body: straight out, and again where one way out leads only part of
// the way.
void putOutside(const DistanceField& field, Vec3& at, double distance) {
    for (int tries = 0; tries < mostWaysOut; ++tries) {
        const Contact contact = field.contact(at);
        if (contact.distance >= distance - restingWithin) return;
        at = at + contact.outward * (distance - contact.distance);
    }
}

} // namespace

double Cloth::stiffnessBetween(uint32_t a, uint32_t b) const {
    const Stiffness &one = stiffness_[panelOf_[a]], &other = stiffness_[panelOf_[b]];
    if (panelOf_[a] != panelOf_[b]) return one.middle == other.middle ? one.middle : 2.0 * one.middle * other.middle / (one.middle + other.middle);
    if (one.lean == 0.0) return one.middle;
    const Vec2 way = flat_[b] - flat_[a];
    const double along = dot(way, one.warp), across = cross(way, one.warp);
    const double turned = (along * along - across * across) / std::max(dot(way, way), 1e-18);  // 1 along the warp, -1 along the weft
    return std::max(one.middle + leansMore * one.lean * turned, (one.middle - std::abs(one.lean)) / 4.0);
}

// How a correction to a link is shared between its two ends: by their
// lightness, less a little for a compliant link, which gives instead. Worked
// out once per step, so that the many solves in it need no division.
// `bending`: the link gives as the cloth folds, else as it stretches.
void Cloth::share(std::vector<Link>& links, double stepSquared, bool bending) const {
    for (Link& link : links) {
        const double compliance = bending ? bendsBetween(link.a, link.b) : behaviour_.stretch;
        const double wa = lightness_[link.a], wb = lightness_[link.b];
        const double whole = wa + wb + compliance / stepSquared;
        link.shareA = wa + wb > 0.0 ? wa / whole : 0.0;
        link.shareB = wa + wb > 0.0 ? wb / whole : 0.0;
    }
}

// The curve of each of the four particles is made of the cotangents of the angles at the side's ends (the
// quadratic bending of Bergou et al. 2006). The other triangle's are scaled to the first's length of side:
// two sides a seam eases into each other differ, and flat cloth must still read as flat.
Cloth::Bend Cloth::bendOf(const std::array<uint32_t, 4>& particles, const std::array<Vec2, 3>& left, const std::array<Vec2, 3>& right) {
    const auto cotangent = [](Vec2 u, Vec2 v) { return dot(u, v) / std::max(std::abs(cross(u, v)), 1e-9); };
    const auto angles = [&](const std::array<Vec2, 3>& of) {
        return std::pair{cotangent(of[1] - of[0], of[2] - of[0]), cotangent(of[0] - of[1], of[2] - of[1])};  // at its start, at its end
    };
    const auto area = [](const std::array<Vec2, 3>& of) { return std::abs(cross(of[1] - of[0], of[2] - of[0])) / 2.0; };
    const double scale = length(left[1] - left[0]) / std::max(length(right[1] - right[0]), 1e-9);
    const auto [c01, c03] = angles(left);
    const auto [rightStart, rightEnd] = angles(right);
    const double c02 = rightStart * scale, c04 = rightEnd * scale;
    return {particles, {c03 + c04, c01 + c02, -c01 - c03, -c02 - c04}, {}, area(left) + area(right) * scale * scale};
}

// A Bend's energy is half of 3 times the stiffness over its area, times the square of the sum: a constraint
// that the sum is nothing, which gives by one over that (XPBD's compliance).
void Cloth::share(std::vector<Bend>& bends, double stepSquared) const {
    for (Bend& bend : bends) {
        double whole = bend.area / (3.0 * std::max(stiffnessBetween(bend.particles[2], bend.particles[3]), 1e-12) * stepSquared);
        for (std::size_t k = 0; k < 4; ++k) whole += lightness_[bend.particles[k]] * bend.curve[k] * bend.curve[k];
        for (std::size_t k = 0; k < 4; ++k) bend.share[k] = whole > 0.0 ? bendPart * lightness_[bend.particles[k]] * bend.curve[k] / whole : 0.0;
    }
}

// Gone through from eight places of the cloth in turn: bends side by side share particles, and one after the other
// each would wait for the last to be worked out.
void Cloth::findSlowed(double h) {
    constexpr std::size_t places = 8;
    const std::size_t run = (bends_.size() + places - 1) / places;
    slowed_.resize(firstOf_.size());
    for (std::vector<Slowed>& ofPanel : slowed_) ofPanel.clear();
    for (std::size_t n = 0; n < run * places; ++n) {
        const std::size_t which = n / places + n % places * run;
        if (which >= bends_.size()) continue;
        const Bend& bend = bends_[which];
        const double slowness = slowness_[panelOf_[bend.particles[0]]];  // both triangles are of one panel
        double moved = 0.0;
        for (std::size_t k = 0; k < 4; ++k) moved += lightness_[bend.particles[k]] * bend.curve[k] * bend.curve[k];
        if (slowness <= 0.0 || moved <= 0.0) continue;
        const double part = 1.0 / (moved + bend.area / (3.0 * std::max(stiffnessBetween(bend.particles[2], bend.particles[3]), 1e-12) * h * slowness));
        Slowed& slowed = slowed_[panelOf_[bend.particles[0]]].emplace_back(Slowed{.particles = bend.particles});
        for (std::size_t k = 0; k < 4; ++k) {
            slowed.curve[k] = static_cast<float>(bend.curve[k]);
            slowed.share[k] = static_cast<float>(part * lightness_[bend.particles[k]] * bend.curve[k]);
        }
    }
}

// It acts on the speed left at the end of a sub-step, which is nothing in cloth at rest, so that how far the
// cloth sags is its stiffness's alone. Inside the corrections what gravity has just added would be slowed too.
// Only a bend that grows or goes is slowed: one that turns as a whole keeps its speed, so that a fold standing
// on the floor still falls over.
void Cloth::slowBending(std::size_t panel) {
    if (slowed_[panel].empty()) return;
    const Particles of = particlesOf(panel);
    const auto rowOf = [](const Vec3& of) { return Row{static_cast<float>(of.x), static_cast<float>(of.y), static_cast<float>(of.z), 0.0F}; };
    for (std::size_t i = of.first; i < of.last; ++i) placeRows_[i] = rowOf(at_[i]), speedRows_[i] = rowOf(speed_[i]);
    Row* const speeds = speedRows_.data();
    const Row* const places = placeRows_.data();
    const __m128 least = _mm_set1_ps(1e-18F);
    const auto dotted = [](__m128 a, __m128 b) {  // in all four
        const __m128 each = _mm_mul_ps(a, b);
        const __m128 pairs = _mm_add_ps(each, _mm_shuffle_ps(each, each, _MM_SHUFFLE(2, 3, 0, 1)));
        return _mm_add_ps(pairs, _mm_shuffle_ps(pairs, pairs, _MM_SHUFFLE(1, 0, 3, 2)));
    };
    for (const Slowed& bend : slowed_[panel]) {
        const __m128 curve = _mm_loadu_ps(bend.curve.data()), share = _mm_loadu_ps(bend.share.data());
        const std::array<__m128, 4> curves{_mm_shuffle_ps(curve, curve, 0x00), _mm_shuffle_ps(curve, curve, 0x55), _mm_shuffle_ps(curve, curve, 0xAA), _mm_shuffle_ps(curve, curve, 0xFF)};
        const std::array<__m128, 4> shares{_mm_shuffle_ps(share, share, 0x00), _mm_shuffle_ps(share, share, 0x55), _mm_shuffle_ps(share, share, 0xAA), _mm_shuffle_ps(share, share, 0xFF)};
        std::array<__m128, 4> speed{};
        __m128 rate = _mm_setzero_ps(), off = _mm_setzero_ps();
        for (std::size_t k = 0; k < 4; ++k) {
            speed[k] = _mm_loadu_ps(speeds[bend.particles[k]].data());
            rate = _mm_add_ps(rate, _mm_mul_ps(speed[k], curves[k]));
            off = _mm_add_ps(off, _mm_mul_ps(_mm_loadu_ps(places[bend.particles[k]].data()), curves[k]));
        }
        const __m128 taken = _mm_mul_ps(off, _mm_div_ps(dotted(rate, off), _mm_add_ps(dotted(off, off), least)));
        for (std::size_t k = 0; k < 4; ++k) _mm_storeu_ps(speeds[bend.particles[k]].data(), _mm_sub_ps(speed[k], _mm_mul_ps(taken, shares[k])));
    }
    for (std::size_t i = of.first; i < of.last; ++i) speed_[i] = {speedRows_[i][0], speedRows_[i][1], speedRows_[i][2]};
}

void Cloth::solve(std::span<const Bend> bends) {
    Vec3* const at = at_.data();
    for (const Bend& bend : bends) {
        const std::array<uint32_t, 4> who = bend.particles;  // read once: the writes below cannot change it
        const Vec3 off = at[who[0]] * bend.curve[0] + at[who[1]] * bend.curve[1] + at[who[2]] * bend.curve[2] + at[who[3]] * bend.curve[3];
        for (std::size_t k = 0; k < 4; ++k) at[who[k]] = at[who[k]] - off * bend.share[k];
    }
}

// Each triangle is put right twice in a sub-step, and gives each time: twice as compliant, it gives as much
// as its fabric does.
void Cloth::share(std::vector<Weave>& weaves, double stepSquared) const {
    const double twice = 2.0 / stepSquared;
    for (Weave& weave : weaves)
        for (std::size_t lane = 0; lane < Weave::lanes; ++lane) {
            const std::array<double, 3> warp{-weave.warp[0][lane] - weave.warp[1][lane], weave.warp[0][lane], weave.warp[1][lane]};
            const std::array<double, 3> weft{-weave.weft[0][lane] - weave.weft[1][lane], weave.weft[0][lane], weave.weft[1][lane]};
            double alongWarp = weave.warpGives[lane] * twice, alongWeft = weave.weftGives[lane] * twice, square = weave.biasGives[lane] * twice, sheared = 0.0;
            std::array<double, 3> light{};
            for (std::size_t k = 0; k < 3; ++k) {
                light[k] = lightness_[weave.particles[k][lane]];
                alongWarp += light[k] * warp[k] * warp[k];
                alongWeft += light[k] * weft[k] * weft[k];
                square += light[k] * (warp[k] * warp[k] + weft[k] * weft[k]);
                sheared += 2.0 * light[k] * warp[k] * weft[k];
            }
            // Pinned at all its corners, a triangle moves none of them, whatever it is divided by.
            for (std::size_t k = 0; k < 3; ++k) {
                weave.light[k][lane] = static_cast<float>(light[k]);
                weave.warpShare[k][lane] = alongWarp > 0.0 ? static_cast<float>(light[k] * warp[k] / alongWarp) : 0.0F;
                weave.weftShare[k][lane] = alongWeft > 0.0 ? static_cast<float>(light[k] * weft[k] / alongWeft) : 0.0F;
            }
            weave.square[lane] = square > 0.0 ? static_cast<float>(square) : 1.0F;
            weave.sheared[lane] = static_cast<float>(sheared);
        }
}

namespace {

// Four vectors at once.
struct Vec3x4 {
    __m128 x, y, z;
};
Vec3x4 operator+(const Vec3x4& a, const Vec3x4& b) { return {_mm_add_ps(a.x, b.x), _mm_add_ps(a.y, b.y), _mm_add_ps(a.z, b.z)}; }
Vec3x4 operator-(const Vec3x4& a, const Vec3x4& b) { return {_mm_sub_ps(a.x, b.x), _mm_sub_ps(a.y, b.y), _mm_sub_ps(a.z, b.z)}; }
Vec3x4 operator*(const Vec3x4& a, __m128 by) { return {_mm_mul_ps(a.x, by), _mm_mul_ps(a.y, by), _mm_mul_ps(a.z, by)}; }
__m128 dot(const Vec3x4& a, const Vec3x4& b) { return _mm_add_ps(_mm_add_ps(_mm_mul_ps(a.x, b.x), _mm_mul_ps(a.y, b.y)), _mm_mul_ps(a.z, b.z)); }

} // namespace

// The sides are read in full precision and worked on in half of it: what they are put right by is small.
void Cloth::solve(std::span<const Weave> weaves) {
    Vec3* const at = at_.data();
    const auto four = [](const Weave::Four& values) { return _mm_loadu_ps(values.data()); };
    const __m128 one = _mm_set1_ps(1.0F);
    for (const Weave& weave : weaves) {
        const auto side = [&](std::size_t corner) {
            std::array<Weave::Four, 3> from{};
            for (std::size_t lane = 0; lane < Weave::lanes; ++lane) {
                const Vec3 way = at[weave.particles[corner][lane]] - at[weave.particles[0][lane]];
                from[0][lane] = static_cast<float>(way.x), from[1][lane] = static_cast<float>(way.y), from[2][lane] = static_cast<float>(way.z);
            }
            return Vec3x4{four(from[0]), four(from[1]), four(from[2])};
        };
        Vec3x4 toB = side(1), toC = side(2);
        std::array<Vec3x4, 3> off{};
        {
            const Vec3x4 warp = toB * four(weave.warp[0]) + toC * four(weave.warp[1]);
            // 1 - 1 / length, near enough to stay within -1 and 1 however short or long it is.
            const __m128 squared = dot(warp, warp);
            const Vec3x4 over = warp * _mm_div_ps(_mm_sub_ps(squared, one), _mm_add_ps(squared, one));
            for (std::size_t k = 0; k < 3; ++k) off[k] = over * four(weave.warpShare[k]);
            toB = toB - (off[1] - off[0]), toC = toC - (off[2] - off[0]);
        }
        {
            const Vec3x4 weft = toB * four(weave.weft[0]) + toC * four(weave.weft[1]);
            const __m128 squared = dot(weft, weft);
            const Vec3x4 over = weft * _mm_div_ps(_mm_sub_ps(squared, one), _mm_add_ps(squared, one));
            std::array<Vec3x4, 3> more{};
            for (std::size_t k = 0; k < 3; ++k) more[k] = over * four(weave.weftShare[k]), off[k] = off[k] + more[k];
            toB = toB - (more[1] - more[0]), toC = toC - (more[2] - more[0]);
        }
        const Vec3x4 warp = toB * four(weave.warp[0]) + toC * four(weave.warp[1]), weft = toB * four(weave.weft[0]) + toC * four(weave.weft[1]);
        const __m128 shear = dot(warp, weft);
        // Far askew the sum comes near nothing, or under it, and the cloth would fly apart.
        const __m128 square = four(weave.square);
        const __m128 by = _mm_div_ps(shear, _mm_max_ps(_mm_add_ps(square, _mm_mul_ps(four(weave.sheared), shear)), _mm_mul_ps(square, _mm_set1_ps(0.5F))));
        const Vec3x4 alongWarp = warp * by, alongWeft = weft * by;
        const Vec3x4 atB = (alongWeft * four(weave.warp[0]) + alongWarp * four(weave.weft[0])), atC = (alongWeft * four(weave.warp[1]) + alongWarp * four(weave.weft[1]));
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

void Cloth::keepShape(std::size_t panel) {
    const Kept from = keptBefore(panel), to = kept_[panel];
    if (to.stretches && (!sewing() || draped_[firstOf_[panel]] != 0)) solve(std::span(weaves_).subspan(from.weaves, to.weaves - from.weaves));
    else solve(std::span(edges_).subspan(from.edges, to.edges - from.edges));
}

template <class Work>
void Cloth::onEachPanel(const Work& work) {
    constexpr std::size_t few = 512;  // particles: their work is done sooner than other threads join it
    partTimes_.assign(clothPanels_.size(), PartTimes{});
    const auto one = [&](std::size_t n) { work(std::size_t{clothPanels_[n]}, partTimes_[n]); };
    if (at_.size() < few)
        for (std::size_t n = 0; n < clothPanels_.size(); ++n) one(n);
    else spread(clothPanels_.size(), one, WhenBusy::WorkAlone);
    lapTogether();
}

// Moves the two ends of every link so that it is its rest length again.
void Cloth::solve(std::span<const Link> links) {
    Vec3* const at = at_.data();
    for (const Link& link : links) {
        const Link l = link;  // read once: the writes below cannot change it
        const Vec3 a = at[l.a], b = at[l.b];
        const double dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
        const double squared = dx * dx + dy * dy + dz * dz;
        if (squared < 1e-18) continue;
        const double over = 1.0 - l.rest / std::sqrt(squared);  // the part of the link that is too much
        const double toA = over * l.shareA, toB = over * l.shareB;
        at[l.a] = {a.x + dx * toA, a.y + dy * toA, a.z + dz * toA};
        at[l.b] = {b.x - dx * toB, b.y - dy * toB, b.z - dz * toB};
    }
}

// Resists bending across a seam where the seam's fold has faded out, as far as the seam's two stitches there
// are shut: wholly within `joinedWithin`, less and less up to twice that.
void Cloth::solveSeamFolds() {
    for (std::size_t k = 0; k < seamFolds_.size(); ++k) {
        const Link& link = seamFolds_[k];
        const std::array<uint32_t, 4>& ends = seamFoldEnds_[k].sewn;
        if (out_[panelOf_[link.a]] || out_[panelOf_[link.b]]) continue;
        const double open = std::max(length(at_[ends[0]] - at_[ends[1]]), length(at_[ends[2]] - at_[ends[3]]));
        const double shut = std::clamp(2.0 - open / joinedWithin, 0.0, 1.0);
        if (shut <= 0.0) continue;
        const Bend& bend = seamBends_[k];
        Vec3 off{};
        for (std::size_t n = 0; n < 4; ++n) off = off + at_[bend.particles[n]] * bend.curve[n];
        for (std::size_t n = 0; n < 4; ++n) at_[bend.particles[n]] = at_[bend.particles[n]] - off * (bend.share[n] * shut * seamFoldEnds_[k].faded);
        const Vec3 between = at_[link.b] - at_[link.a];
        const double apart = length(between);
        if (apart < 1e-9) continue;
        const double over = (1.0 - link.rest / apart) * shut * seamFoldEnds_[k].faded;
        at_[link.a] = at_[link.a] + between * (over * link.shareA);
        at_[link.b] = at_[link.b] - between * (over * link.shareB);
    }
}

// Turns the two triangles on either side of every crease towards the angle it asks for, as a
// hinge: the dihedral angle between them, positive when the front sides come together, is worked
// out from where the four particles are, and the four are moved along its gradient, the lighter
// further, by as much as the hinge's hold lets them give.
void Cloth::solve(std::span<const Hinge> hinges) {
    for (const Hinge& hinge : hinges) {
        // A seam's fold turns the cloth as far as its two stitches there are shut: wholly within `joinedWithin`,
        // less and less up to twice that, so that it does not come and go as a stitch gives a little.
        double shut = 1.0;
        if (hinge.sewnA != none) {
            if (out_[panelOf_[hinge.left]] || out_[panelOf_[hinge.right]]) continue;
            const double open = std::max(length(at_[hinge.a] - at_[hinge.sewnA]), length(at_[hinge.b] - at_[hinge.sewnB]));
            shut = std::clamp(2.0 - open / joinedWithin, 0.0, 1.0);
            if (shut <= 0.0) continue;
        }
        const Vec3 p1 = at_[hinge.a], p2 = at_[hinge.b], p3 = at_[hinge.left], p4 = at_[hinge.right];
        const Vec3 edge = p2 - p1;
        const double along = length(edge);
        if (along < 1e-9) continue;
        const Vec3 left = cross(edge, p3 - p1), right = cross(p1 - p2, p4 - p2);  // each triangle's normal, as long as twice its area
        const double leftSquared = dot(left, left), rightSquared = dot(right, right);
        if (leftSquared < 1e-12 || rightSquared < 1e-12) continue;
        const Vec3 leftFacing = left * (1.0 / std::sqrt(leftSquared)), rightFacing = right * (1.0 / std::sqrt(rightSquared));
        double turned = std::atan2(dot(cross(rightFacing, leftFacing), edge) / along, dot(rightFacing, leftFacing));
        // Which way round to the target: from flat the short way is the way the crease turns, even for a half turn.
        if (hinge.turn > 0.0 && turned < -std::numbers::pi / 2.0) turned += 2.0 * std::numbers::pi;
        if (hinge.turn < 0.0 && turned > std::numbers::pi / 2.0) turned -= 2.0 * std::numbers::pi;
        const double wrong = std::clamp(turned - hinge.turn, -mostTurnPerPass, mostTurnPerPass) * shut;
        // How each particle moves the angle: the far corners by one over their height over the side, along their
        // triangle's normal; the ends of the side by what keeps the sum of forces and of turns nothing.
        const Vec3 g3 = left * (along / leftSquared), g4 = right * (along / rightSquared);
        const double u3 = dot(p3 - p1, edge) / (along * along), u4 = dot(p4 - p1, edge) / (along * along);
        const std::array<Vec3, 4> push{g3 * (u3 - 1.0) + g4 * (u4 - 1.0), g3 * -u3 + g4 * -u4, g3, g4};
        const std::array<uint32_t, 4> who{hinge.a, hinge.b, hinge.left, hinge.right};
        // The particles sewn to the side's two go with them, as one: the seam's threads have nothing to draw
        // back, and the fold turns the cloth round nothing, as the four alone would.
        const auto together = [&](uint32_t one, uint32_t sewn) {
            const double light = lightness_[one];
            if (sewn == none || light <= 0.0) return light;
            const double other = lightness_[sewn];
            return other > 0.0 ? light * other / (light + other) : 0.0;
        };
        const std::array<double, 4> light{together(hinge.a, hinge.sewnA), together(hinge.b, hinge.sewnB), lightness_[hinge.left], lightness_[hinge.right]};
        double whole = hinge.give;
        for (std::size_t k = 0; k < 4; ++k) whole += light[k] * dot(push[k], push[k]);
        if (whole <= hinge.give || whole < 1e-12) continue;
        double by = -wrong / whole;
        // A crease turns its sides no faster with more sub-steps a step: by no more than mostTurnPerPass in
        // the time of one of the 30 sub-steps of cloth at the default distance. A hinge that gives is held
        // back by that already; one held all the way, which does not give, is held back here.
        const double turns = std::abs(wrong * ((whole - hinge.give) / whole)), most = mostTurnPerPass * subSteps / substeps_;
        if (turns > most) by *= most / turns;
        for (std::size_t k = 0; k < 4; ++k) at_[who[k]] = at_[who[k]] + push[k] * (by * light[k]);
        if (hinge.sewnA != none) {
            at_[hinge.sewnA] = at_[hinge.sewnA] + push[0] * (by * light[0]);
            at_[hinge.sewnB] = at_[hinge.sewnB] + push[1] * (by * light[1]);
        }
    }
}

// A panel put under the floor goes up, as a whole and at rest, to stand on it.
// Seams it was lifted away from are drawn closed again.
void Cloth::liftPlacedPanels(double floor) {
    bool lifted = false;
    for (std::size_t p = 0; p < firstOf_.size(); ++p) {
        if (put_[p] == Put::No || firstOf_[p] == none || out_[p] != 0) continue;
        const std::size_t first = firstOf_[p], end = first + positions_[p].size();
        double lowest = std::numeric_limits<double>::infinity();
        bool free = true;  // none of it is pinned or held
        for (std::size_t i = first; i < end; ++i) {
            lowest = std::min(lowest, at_[i].y);
            free = free && lightness_[i] > 0.0;
        }
        if (!free || lowest >= floor) continue;
        const double up = floor + fromBody() - lowest;
        for (std::size_t i = first; i < end; ++i) {
            at_[i].y += up;
            speed_[i] = {};
        }
        lifted = true;
    }
    if (!lifted) return;
    for (Thread& thread : threads_) {
        const double gap = gapOf(thread);
        if (!thread.holds || gap <= std::max(thread.left, closedWithin)) continue;
        thread.left = gap;
        sewAgain();
    }
}

//----------------------------------------------------------------------------
// Cloth against cloth by triangles. Two triangles are nearest at a corner of
// one and the face of the other, or at a side of each: those pairs are pushed
// apart when they are nearer than the cloth is thick. And what the lengths, the
// stitches and the hand ask for moves no particle further than part of the way
// to the nearest cloth before that is measured again, so that cloth which is
// not through cloth does not go through it.

namespace {

constexpr int roomEvery = 3;            // sub-steps between two measurings of how near the cloth is
constexpr double nearlyTouching = 0.2;  // cm: pairs this much further apart than touching may touch before the next measuring
constexpr double lookedBeyond = 0.5;    // cm: how much further than touching the search for cloth nearby looks, at least
constexpr double asNearAsFlat = 0.8;    // of how far apart two parts of a panel are in its pattern: they may come that near
constexpr double nextDoor = 1.2;        // of a typical side: particles of a panel nearer than that in its pattern are neighbours in the mesh
constexpr double lessEager = 0.998;     // how much less cloth that stays through cloth is moved, from one time to the next
constexpr double outAtATime = 0.03;     // of a typical side: how far cloth that goes through cloth is moved out each time
constexpr double partOfTheWay = 0.45;   // of the way to the nearest cloth: two that come towards each other still do not meet

} // namespace

// How far each particle may go until this is asked again: part of the way to the nearest cloth. That is the
// nearest of the pairs the search listed, or, if none of them is nearer, what the search did not list: it
// was further than the search looked, and is nearer now by no more than the two have moved since. Once that
// is nearly touching, the search is made again, `reach` far.
namespace {

// Work on the things 0 ... count - 1, a stretch of them at a time, spread over the cores: work(from, to,
// stretch) for each stretch. What a stretch finds it keeps to itself or writes at its own things, so that
// the outcome is the same however many cores there are. Few things are worked on here, at once.
template <class Work>
void inStretches(std::size_t count, const Work& work) {
    const std::size_t stretches = std::min<std::size_t>(2 * threadsToUse(), count / 2048 + 1);
    if (stretches <= 1) {
        work(std::size_t{0}, count, std::size_t{0});
        return;
    }
    spread(stretches, [&](std::size_t stretch) { work(count * stretch / stretches, count * (stretch + 1) / stretches, stretch); });
}
// As many lists as inStretches() has stretches for so many things.
std::size_t stretchesOf(std::size_t count) { return std::min<std::size_t>(2 * threadsToUse(), count / 2048 + 1); }

} // namespace

void Cloth::findRoom(double touching, double reach) {
    const std::size_t count = at_.size();
    // How far the particles have moved since the search, not counting what all of them moved together:
    // that brings none nearer to another.
    double moved = std::numeric_limits<double>::infinity();
    if (searchedAt_.size() == count && count > 0) {
        Vec3 together{};
        for (std::size_t i = 0; i < count; ++i) together = together + (at_[i] - searchedAt_[i]);
        together = together * (1.0 / static_cast<double>(count));
        moved = 0.0;
        for (std::size_t i = 0; i < count; ++i) {
            const Vec3 gone = at_[i] - searchedAt_[i] - together;
            moved = std::max(moved, dot(gone, gone));
        }
        moved = std::sqrt(moved);
    }
    if (!(searchedWithin_ - 2.0 * moved >= touching + nearlyTouching)) {
        near_.clear();
        nearSides_.clear();
        nearFaces_.clear();
        nearTouching_.clear();
        if (behaviour_.collidesWithItself) {
            if (sides_.empty()) {
                for (const std::array<uint32_t, 3>& face : faces_)
                    for (std::size_t k = 0; k < 3; ++k) sides_.push_back({std::min(face[k], face[(k + 1) % 3]), std::max(face[k], face[(k + 1) % 3])});
                std::ranges::sort(sides_);
                sides_.erase(std::ranges::unique(sides_).begin(), sides_.end());
                sideFaces_.assign(sides_.size(), {none, none});
                for (uint32_t f = 0; f < faces_.size(); ++f)
                    for (std::size_t k = 0; k < 3; ++k) {
                        const std::array<uint32_t, 2> side{std::min(faces_[f][k], faces_[f][(k + 1) % 3]), std::max(faces_[f][k], faces_[f][(k + 1) % 3])};
                        std::array<uint32_t, 2>& of = sideFaces_[static_cast<std::size_t>(std::ranges::lower_bound(sides_, side) - sides_.begin())];
                        (of[0] == none ? of[0] : of[1]) = f;
                    }
                double all = 0.0;
                for (const std::array<uint32_t, 2>& side : sides_) all += length(flat_[side[1]] - flat_[side[0]]);
                typicalSide_ = sides_.empty() ? 0.0 : all / static_cast<double>(sides_.size());
            }
            std::vector<Vec3> flat;  // the pattern of each panel, to measure in
            // Which particles are passed by, and of each particle those sewn to it. Sewn cloth takes part like
            // any other, against all but what it is sewn to: the two are as good as one particle.
            std::vector<char> passedBy(count, 0);
            std::vector<uint32_t> group(count);
            std::ranges::iota(group, uint32_t{0});
            const auto groupOf = [&](uint32_t particle) {
                while (group[particle] != particle) particle = group[particle] = group[group[particle]];
                return particle;
            };
            for (std::size_t i = 0; i < count; ++i) passedBy[i] = out_[panelOf_[i]];
            for (const Thread& thread : threads_)
                if (thread.holds) group[groupOf(thread.a)] = groupOf(thread.b);
            std::vector<uint32_t> byGroup(count);
            std::ranges::iota(byGroup, uint32_t{0});
            for (uint32_t i = 0; i < count; ++i) group[i] = groupOf(i);
            std::ranges::sort(byGroup, {}, [&](uint32_t i) { return group[i]; });
            std::vector<uint32_t> sewnFirst(count + 1, 0), sewnTo;
            for (std::size_t from = 0, to = 0; from < count; from = to) {
                while (to < count && group[byGroup[to]] == group[byGroup[from]]) ++to;
                for (std::size_t n = from; n < to; ++n) sewnFirst[byGroup[n] + 1] = static_cast<uint32_t>(to - from - 1);
            }
            std::partial_sum(sewnFirst.begin(), sewnFirst.end(), sewnFirst.begin());
            sewnTo.resize(sewnFirst.back());
            for (std::size_t from = 0, to = 0; from < count; from = to) {
                while (to < count && group[byGroup[to]] == group[byGroup[from]]) ++to;
                for (std::size_t n = from; n < to; ++n) {
                    uint32_t next = sewnFirst[byGroup[n]];
                    for (std::size_t m = from; m < to; ++m)
                        if (m != n) sewnTo[next++] = byGroup[m];
                }
            }
            // A particle's neighbours in its panel, and those of what it is sewn to, are most of what is near
            // it: the mesh holds them apart, and they are passed by.
            for (const Touch& touch : touchesWithin(at_, faces_, sides_, {flat_, panelOf_, nextDoor * typicalSide_, sewnFirst, sewnTo}, passedBy, reach)) {
                double least = touching;
                const std::array<uint32_t, 4>& who = touch.who;
                // Parts of one panel are not asked to be further apart than they are in its flat pattern.
                if (panelOf_[who[0]] == panelOf_[who[1]] && panelOf_[who[0]] == panelOf_[who[2]] && panelOf_[who[0]] == panelOf_[who[3]]) {
                    if (flat.empty()) {
                        flat.reserve(count);
                        for (const Vec2& spot : flat_) flat.push_back({spot.x, spot.y, 0.0});
                    }
                    least = std::min(touching, asNearAsFlat * nearestOf(touch, flat).apart);
                }
                near_.push_back(who);
                nearSides_.push_back(touch.sides ? 1 : 0);
                // The triangles of two sides: where a side of one goes through a triangle of the other is looked for there.
                if (touch.sides) {
                    const auto facesOf = [&](uint32_t a, uint32_t b) {
                        const std::array<uint32_t, 2> side{std::min(a, b), std::max(a, b)};
                        return sideFaces_[static_cast<std::size_t>(std::ranges::lower_bound(sides_, side) - sides_.begin())];
                    };
                    const std::array<uint32_t, 2> first = facesOf(who[0], who[1]), second = facesOf(who[2], who[3]);
                    nearFaces_.push_back({first[0], first[1], second[0], second[1]});
                } else {
                    nearFaces_.push_back({none, none, none, none});
                }
                nearTouching_.push_back(least);
            }
        }
        searchedAt_ = at_;
        searchedWithin_ = reach;
        moved = 0.0;
        untangledAt_.clear();  // the pairs it lists anew are looked through
    }
    // Cloth goes through cloth only where it moved: untangle() looks again once some particle has gone half its
    // room since it last looked, or once the search listed pairs anew, and every time while cloth goes through
    // cloth or seams are drawn shut. Cloth at rest is seldom looked through.
    bool lookThrough = sewing() || untangledAt_.size() != count || room_.size() != count || tangled_.size() != count;
    for (std::size_t i = 0; i < count && !lookThrough; ++i) {
        const Vec3 gone = at_[i] - untangledAt_[i];
        lookThrough = tangled_[i] != 0 || !std::isfinite(room_[i]) || 4.0 * dot(gone, gone) > room_[i] * room_[i];
    }
    room_.assign(count, behaviour_.collidesWithItself ? searchedWithin_ - 2.0 * moved : std::numeric_limits<double>::infinity());
    lap(StepPart::Search);
    if (lookThrough) {
        untangle();
        untangledAt_ = at_;
    }
    lap(StepPart::Untangle);
    touchWho_.clear();
    touchShare_.clear();
    touchTouching_.clear();
    // How far apart each pair is: measured on all the cores, then gone through in the pairs' order.
    nearApart_.resize(near_.size());
    nearShare_.resize(near_.size());
    inStretches(near_.size(), [&](std::size_t from, std::size_t to, std::size_t) {
        for (std::size_t n = from; n < to; ++n) {
            const std::array<uint32_t, 4>& who = near_[n];
            // Cloth that goes through cloth is neither kept from it nor pushed off it: which way is out is not
            // known from how near the two are. It is moved out as untangle() finds.
            const bool sides = nearSides_[n] != 0;
            nearApart_[n] = -1.0;
            // Nor is the cloth under a hand: it is led through other cloth.
            if (!led_.empty() && (led_[who[0]] || led_[who[1]] || led_[who[2]] || led_[who[3]])) continue;
            if ((tangled_[who[0]] || (sides && tangled_[who[1]])) && (tangled_[who[2]] || tangled_[who[3]] || (!sides && tangled_[who[1]]))) continue;
            const Nearest nearest = nearestOf(Touch{who, sides}, at_);
            nearApart_[n] = nearest.apart;
            nearShare_[n] = nearest.share;
        }
    });
    for (std::size_t n = 0; n < near_.size(); ++n) {
        const double apart = nearApart_[n];
        if (apart < 0.0) continue;
        for (const uint32_t particle : near_[n]) room_[particle] = std::min(room_[particle], apart);
        if (apart < nearTouching_[n] + nearlyTouching) {
            touchWho_.push_back(near_[n]);
            touchShare_.push_back(nearShare_[n]);
            touchTouching_.push_back(nearTouching_[n]);
        }
    }
    // While seams are drawn shut cloth is not held back: a seam brings its cloth past other cloth, and what
    // could not follow would stay behind, stretched. Cloth is still pushed off cloth then, and what goes
    // through is moved out.
    for (double& room : room_) room = sewing() ? std::numeric_limits<double>::infinity() : room * partOfTheWay;
    roomFrom_ = at_;
}

// Cloth that goes through cloth is moved back out, a little each time: wherever a side of one triangle goes
// through another triangle, the side is moved one way and the triangle the other, the way that makes the
// line along which the two pieces of cloth cross shorter. That line ends where it has no length left: the
// cloth is out. Which pieces cross is looked for among the sides the search found near each other.
void Cloth::untangle() {
    tangled_.assign(at_.size(), 0);
    if (!behaviour_.collidesWithItself || near_.empty()) return;
    struct Through {
        uint32_t a, b, face;  // the side a-b goes through the triangle
    };
    std::vector<std::vector<Through>> throughIn(stretchesOf(near_.size()));  // what each stretch of the pairs finds
    const auto facesOf = [&](uint32_t a, uint32_t b) -> const std::array<uint32_t, 2>& {
        const std::array<uint32_t, 2> side{std::min(a, b), std::max(a, b)};
        return sideFaces_[static_cast<std::size_t>(std::ranges::lower_bound(sides_, side) - sides_.begin())];
    };
    // Where the side goes through the triangle, if it does.
    const auto goesThrough = [&](uint32_t a, uint32_t b, uint32_t face) -> std::optional<Vec3> {
        const std::array<uint32_t, 3>& t = faces_[face];
        if (a == t[0] || a == t[1] || a == t[2] || b == t[0] || b == t[1] || b == t[2]) return std::nullopt;
        const Vec3 p0 = at_[t[0]], p1 = at_[t[1]], p2 = at_[t[2]];
        const Vec3 facing = cross(p1 - p0, p2 - p0);
        const double above = dot(at_[a] - p0, facing), under = dot(at_[b] - p0, facing);
        if (above * under >= 0.0) return std::nullopt;
        const Vec3 point = at_[a] + (at_[b] - at_[a]) * (above / (above - under));
        if (dot(cross(p1 - p0, point - p0), facing) < 0.0 || dot(cross(p2 - p1, point - p1), facing) < 0.0 || dot(cross(p0 - p2, point - p2), facing) < 0.0) return std::nullopt;
        return point;
    };
    inStretches(near_.size(), [&](std::size_t from, std::size_t to, std::size_t stretch) {
        std::vector<Through>& found = throughIn[stretch];
        for (std::size_t n = from; n < to; ++n) {
            if (nearSides_[n] == 0) continue;
            const std::array<uint32_t, 4>& who = near_[n];
            const std::array<uint32_t, 4>& faces = nearFaces_[n];
            for (const uint32_t face : {faces[2], faces[3]})
                if (face != none && goesThrough(who[0], who[1], face)) found.push_back({std::min(who[0], who[1]), std::max(who[0], who[1]), face});
            for (const uint32_t face : {faces[0], faces[1]})
                if (face != none && goesThrough(who[2], who[3], face)) found.push_back({std::min(who[2], who[3]), std::max(who[2], who[3]), face});
        }
    });
    std::vector<Through> through;
    for (const std::vector<Through>& found : throughIn) through.insert(through.end(), found.begin(), found.end());
    if (through.empty()) {
        eagerness_ = 1.0;
        return;
    }
    const auto key = [](const Through& one) { return std::array<uint32_t, 3>{one.a, one.b, one.face}; };
    std::ranges::sort(through, {}, key);
    through.erase(std::ranges::unique(through, {}, key).begin(), through.end());
    // Cloth that does not come out (a seam holds it through other cloth, pulled tight) is moved less and
    // less, and left alone in the end: moved against what holds it, it would never rest. While seams are
    // drawn shut, after a hand lets go and once nothing is tangled, it is moved at full strength again.
    if (sewing()) eagerness_ = 1.0;
    else eagerness_ *= lessEager;
    std::vector<Vec3> out(at_.size());
    for (const Through& one : through) {
        const std::array<uint32_t, 3>& t = faces_[one.face];
        // What a hand leads through other cloth is not moved back out while it is held.
        if (!led_.empty() && (led_[one.a] || led_[one.b] || led_[t[0]] || led_[t[1]] || led_[t[2]])) continue;
        for (const uint32_t particle : {one.a, one.b, t[0], t[1], t[2]}) tangled_[particle] = 1;
        const Vec3 point = *goesThrough(one.a, one.b, one.face);
        const Vec3 facing = normalized(cross(at_[t[1]] - at_[t[0]], at_[t[2]] - at_[t[0]]));
        const Vec3 along = at_[one.b] - at_[one.a];
        const double across = dot(along, facing);
        // The crossing line leaves this point into each triangle the side is a side of: moving the point
        // that way shortens it. The side moves the point along the pierced triangle as it moves itself.
        Vec3 shorter{};
        for (const uint32_t other : facesOf(one.a, one.b)) {
            if (other == none) continue;
            const std::array<uint32_t, 3>& o = faces_[other];
            Vec3 line = cross(facing, cross(at_[o[1]] - at_[o[0]], at_[o[2]] - at_[o[0]]));
            const double flat = length(line);
            if (flat < 1e-12) continue;
            line = line * (1.0 / flat);
            const uint32_t far = o[0] != one.a && o[0] != one.b ? o[0] : o[1] != one.a && o[1] != one.b ? o[1] : o[2];
            if (dot(line, at_[far] - point) < 0.0) line = line * -1.0;
            shorter = shorter + line;
            if (std::abs(across) > 1e-3 * length(along)) shorter = shorter - facing * (dot(along, line) / across);
        }
        const double much = length(shorter);
        if (much < 1e-9) continue;
        shorter = shorter * (1.0 / much);
        out[one.a] = out[one.a] + shorter;
        out[one.b] = out[one.b] + shorter;
        for (const uint32_t corner : t) out[corner] = out[corner] - shorter;
    }
    const double most = outAtATime * typicalSide_ * eagerness_;
    for (std::size_t i = 0; i < at_.size(); ++i) {
        if (lightness_[i] == 0.0) continue;
        const double asked = length(out[i]);
        if (asked > 1e-9) at_[i] = at_[i] + out[i] * (most / std::max(asked, 1.0));
    }
}

// Pushes apart the pairs that are nearer than they may come, the lighter particles further, each by its share
// of the place where the pair is nearest. Where they are pushed apart they also hold each other back
// sideways, by friction. The particle a hand holds gives way as if it were free: a hand does not press
// cloth through cloth. How far each particle is pushed is kept, to be taken out of its speed (Cloth::step).

void Cloth::keepTrianglesApart() {
    const auto lightnessOf = [&](uint32_t particle) { return held_ && held_->particle == particle ? held_->lightness : lightness_[particle]; };
    for (std::size_t n = 0; n < touchWho_.size(); ++n) {
        const std::array<uint32_t, 4>& who = touchWho_[n];
        const std::array<double, 4>& share = touchShare_[n];
        const double touching = touchTouching_[n];
        const Vec3 between = at_[who[0]] * share[0] + at_[who[1]] * share[1] + at_[who[2]] * share[2] + at_[who[3]] * share[3];
        const double squared = dot(between, between);
        if (squared >= touching * touching || squared < 1e-18) continue;
        const std::array<double, 4> light{lightnessOf(who[0]), lightnessOf(who[1]), lightnessOf(who[2]), lightnessOf(who[3])};
        double whole = 0.0;
        for (std::size_t k = 0; k < 4; ++k) whole += light[k] * share[k] * share[k];
        if (whole <= 0.0) continue;
        const double apart = std::sqrt(squared);
        const Vec3 away = between * (1.0 / apart);
        const double depth = touching - apart;
        // How the two have slid past each other in this sub-step, across the way they are pushed.
        Vec3 slid{};
        for (std::size_t k = 0; k < 4; ++k) slid = slid + (at_[who[k]] - before_[who[k]]) * share[k];
        slid = slid - away * dot(slid, away);
        const double far = length(slid);
        // The first particle is of the one cloth and the last of the other, whichever way the two meet.
        const double friction = (friction_[who[0]] + friction_[who[3]]) / 2.0;
        const Vec3 push = away * depth - (far > 1e-12 ? slid * (std::min(far, friction * depth) / far) : Vec3{});
        for (std::size_t k = 0; k < 4; ++k) {
            at_[who[k]] = at_[who[k]] + push * (light[k] * share[k] / whole);
            pushedApart_[who[k]] = pushedApart_[who[k]] + away * (depth * light[k] * share[k] / whole);
        }
    }
}

// No particle is further from where it was when room was found than its room.
void Cloth::keepInRoom() {
    for (std::size_t i = 0; i < at_.size(); ++i) {
        const Vec3 gone = at_[i] - roomFrom_[i];
        const double squared = dot(gone, gone);
        if (squared > room_[i] * room_[i]) at_[i] = roomFrom_[i] + gone * (room_[i] / std::sqrt(squared));
    }
}

// Nothing may be inside the body or under the floor: cloth there is put outside, the nearest way out.
void Cloth::restOnBody(Particles of, const DistanceField* field, double nearing, double standing) {
    // What is pushed out is also held back sideways, by friction, after the sub-step's corrections (Cloth::step).
    for (std::size_t i = of.first; i < of.last; ++i) {
        if (lightness_[i] == 0.0) continue;
        const bool bodyInReach = field && clearance_[i] < outOfReach;
        if (!bodyInReach && at_[i].y >= standing) continue;  // nothing within reach
        const auto pushOut = [&](Vec3 outward, double depth, bool roomFollows) {
            at_[i] = at_[i] + outward * depth;
            // Out of the body its room goes with it: held to where it was, it would be pulled back in pass after
            // pass, and cloth stretched over the body would be held there, strained, until it jumped free. Not
            // off the floor, where cloth lies flat: there the room keeps cloth from slipping through cloth.
            if (roomFollows && roomFrom_.size() == at_.size()) roomFrom_[i] = roomFrom_[i] + outward * depth;
            // Cloth inside the body is not resting on it: it is pushed out, and not held, so that it can get out.
            if (depth > fromBody()) return;
            pushedOut_[i] = pushedOut_[i] + outward * depth;
            pressed_[i] += depth;
        };
        if (bodyInReach) {
            // Still clear of the body: since the step began it has not
            // moved far enough to touch it, so nothing asked here could
            // push it out. Most of a garment is clear most of the time.
            const Vec3 moved = at_[i] - stepFrom_[i];
            const double room = clearance_[i] - fromBody();
            const bool clear = room > 0.0 && nearing * nearing * dot(moved, moved) < room * room;
            if (!clear) {
                const Contact contact = field->contact(at_[i]);
                if (contact.distance < fromBody()) pushOut(contact.outward, fromBody() - contact.distance, true);
            }
        }
        if (at_[i].y < standing) pushOut({0.0, 1.0, 0.0}, standing - at_[i].y, false);
    }
}

// Cloth beside a stitch through layers stays on the side of the other cloth that the stitch holds it on: a
// layer sewn under the cloth that shows does not show through it beside the stitch. A particle of the one
// is kept on its side of a triangle of the other, and a side of the one on its side of a side of the other:
// two layers a millimetre apart, of triangles that do not match, cross at their sides while every particle
// is on its side.
void Cloth::keepLayersInOrder(bool lookAtAll) {
    // A pair in its order is looked at through the step only if it could get out of order during it: it is
    // within `sure` of that, or as much nearer as the two come towards each other in two steps at the speed
    // they have. The others, most of them in cloth at rest, cost one look a step.
    constexpr double sure = 0.03;  // cm
    constexpr double twoSteps = 2.0 * stepSeconds;
    if (layered_.empty() && layeredSides_.empty()) return;
    // Which stitches say an order just now: those that are shut, and not on a fold, where the cloth has no one
    // way (findFront) and no side to stay on.
    std::vector<char> says(threads_.size(), 0);
    for (std::size_t n = 0; n < threads_.size(); ++n) {
        const Thread& thread = threads_[n];
        if (thread.under != 0.0 && thread.holds && gapOf(thread) <= joinedWithin && length(thread.front) >= 0.9) says[n] = 1;
    }
    constexpr double partBack = 0.75;  // of the way back into order at a time: all of it at once, the cloth does not rest
    const auto moved = [&](uint32_t particle, Vec3 by) { at_[particle] = at_[particle] + by; };
    constexpr double apartAtLeast = 0.05;  // cm: two layers in their order are left alone from this far apart, or half of what the stitch holds them apart
    const auto apartOf = [&](const Thread& thread) { return std::min(std::abs(thread.under) / 2.0, apartAtLeast); };
    constexpr double nearly = 0.3;  // cm, and of a side: this near to lying over each other out of order, a pair is looked at every time
    // Whether the two sides lie over each other, or nearly; out of order, they are moved apart.
    const auto sides = [&](const LayeredSides& one) {
        if (!says[one.thread]) return false;
        const Thread& thread = threads_[one.thread];
        // Towards the front of the cloth at the stitch for a layer held under it, towards its back for one held over.
        const Vec3 up = thread.front * ((thread.under > 0.0 ? 1.0 : -1.0) / length(thread.front));
        // Where one side lies over the other, seen along that way: within both, or it does not.
        const auto flat = [&](Vec3 v) { return v - up * dot(v, up); };
        const Vec3 u0 = at_[one.under[0]], o0 = at_[one.over[0]], wholeU = at_[one.under[1]] - u0, wholeO = at_[one.over[1]] - o0;
        const Vec3 u = flat(wholeU), o = flat(wholeO), between = flat(u0 - o0);
        const double uu = dot(u, u), oo = dot(o, o), uo = dot(u, o), ub = dot(u, between), ob = dot(o, between), det = uu * oo - uo * uo;
        if (det < 1e-9 * uu * oo) return false;
        const double s = (uo * ob - oo * ub) / det, t = (uu * ob - uo * ub) / det;
        if (s <= -nearly || s >= 1.0 + nearly || t <= -nearly || t >= 1.0 + nearly) return false;
        const double short_ = apartOf(thread) - dot(o0 + wholeO * t - u0 - wholeU * s, up);
        if (short_ > 4.0 * std::abs(thread.under) + 0.5) return false;
        if (lookAtAll && short_ <= -sure) {
            const double nearing = dot(speed_[one.under[0]] * (1.0 - s) + speed_[one.under[1]] * s - speed_[one.over[0]] * (1.0 - t) - speed_[one.over[1]] * t, up);
            if (short_ <= -std::min(nearly, sure + twoSteps * std::max(nearing, 0.0))) return false;
        }
        if (short_ <= 0.0 || s <= 0.0 || s >= 1.0 || t <= 0.0 || t >= 1.0) return true;
        const double push = partBack * short_;
        const std::array<double, 4> share{1.0 - s, s, 1.0 - t, t};
        const std::array<uint32_t, 4> who{one.under[0], one.under[1], one.over[0], one.over[1]};
        double all = 0.0;
        for (std::size_t k = 0; k < 4; ++k) all += share[k] * share[k] * lightness_[who[k]];
        if (all <= 0.0) return true;
        for (std::size_t k = 0; k < 4; ++k) moved(who[k], up * ((k < 2 ? -1.0 : 1.0) * push * share[k] * lightness_[who[k]] / all));
        return true;
    };
    // The same of a particle and a triangle.
    const auto particle = [&](const Layered& one) {
        if (!says[one.thread]) return false;
        const Thread& thread = threads_[one.thread];
        const Vec3 p0 = at_[one.face[0]], p1 = at_[one.face[1]], p2 = at_[one.face[2]];
        const Vec3 front = cross(p1 - p0, p2 - p0);
        const double size = length(front);
        if (size < 1e-12) return false;
        const Vec3 facing = front * (1.0 / size);
        // A triangle turned away from the cloth at the stitch is not the cloth the stitch holds the layer under.
        if (dot(facing, thread.front) < 0.7) return false;
        const Vec3 from = at_[one.particle] - p0;
        // Behind the cloth for a stitch that holds its particle under it, in front for one that holds it over.
        const double side = thread.under > 0.0 ? -1.0 : 1.0;
        const double short_ = apartOf(thread) - side * dot(from, facing);
        if (lookAtAll && short_ <= -nearly) return false;
        // Where the particle is over the triangle: outside it, the triangle says nothing of the cloth there.
        const Vec3 on = from - facing * dot(from, facing);
        const double b1 = dot(cross(on, p2 - p0), facing) / size, b2 = dot(cross(p1 - p0, on), facing) / size, b0 = 1.0 - b1 - b2;
        if (b0 < -nearly || b1 < -nearly || b2 < -nearly) return false;
        if (lookAtAll && short_ <= -sure) {
            const double nearing = -side * dot(speed_[one.particle] - speed_[one.face[0]] * b0 - speed_[one.face[1]] * b1 - speed_[one.face[2]] * b2, facing);
            if (short_ <= -(sure + twoSteps * std::max(nearing, 0.0))) return false;
        }
        if (short_ <= 0.0 || b0 < 0.0 || b1 < 0.0 || b2 < 0.0) return true;
        const double push = partBack * short_;
        const std::array<double, 3> share{b0, b1, b2};
        double all = lightness_[one.particle];
        for (std::size_t k = 0; k < 3; ++k) all += share[k] * share[k] * lightness_[one.face[k]];
        if (all <= 0.0) return true;
        moved(one.particle, facing * (side * push * lightness_[one.particle] / all));
        for (std::size_t k = 0; k < 3; ++k) moved(one.face[k], facing * (-side * push * share[k] * lightness_[one.face[k]] / all));
        return true;
    };
    if (lookAtAll) {
        layeredNow_.clear();
        layeredSidesNow_.clear();
        for (uint32_t n = 0; n < layeredSides_.size(); ++n)
            if (sides(layeredSides_[n])) layeredSidesNow_.push_back(n);
        for (uint32_t n = 0; n < layered_.size(); ++n)
            if (particle(layered_[n])) layeredNow_.push_back(n);
        return;
    }
    for (const uint32_t n : layeredSidesNow_) sides(layeredSides_[n]);
    for (const uint32_t n : layeredNow_) particle(layered_[n]);
}

// While seams are drawn shut the body's friction does not hold the cloth, and a garment that the closing
// seams set turning round the body would go on turning until they are shut: a skirt ends with its side seam
// towards the back. Cloth that is being sewn keeps no turn as a whole round its upright axis: each garment,
// the panels its seams join, about the upright line through its middle.
void Cloth::keepFromTurning() {
    // Of the turn, taken away each of the 30 sub-steps of cloth at the default distance: a quarter of it is gone in
    // a step. More disturbs how other garments are sewn (at 5% a seam of the trousers ends on the wrong side of a
    // leg). Finer cloth, with more sub-steps, loses less in each, and as much in a step.
    constexpr double partOfTheTurn = 0.01;
    const double part = substeps_ == subSteps ? partOfTheTurn : 1.0 - std::pow(1.0 - partOfTheTurn, static_cast<double>(subSteps) / substeps_);
    std::vector<uint32_t> garmentOf(firstOf_.size());  // of each panel, the first of the panels that seams join it to
    std::ranges::iota(garmentOf, uint32_t{0});
    const auto first = [&](uint32_t panel) {
        while (garmentOf[panel] != panel) panel = garmentOf[panel] = garmentOf[garmentOf[panel]];
        return panel;
    };
    for (const Thread& thread : threads_)
        if (thread.holds) garmentOf[first(panelOf_[thread.a])] = first(panelOf_[thread.b]);
    for (uint32_t panel = 0; panel < garmentOf.size(); ++panel) garmentOf[panel] = first(panel);
    struct Turning {
        Vec3 middle{}, moving{};
        double heavy = 0.0, turn = 0.0, spread = 0.0;
        bool draped = false;
    };
    std::vector<Turning> turning(firstOf_.size());
    // A garment with cloth that is draped already is held by the body's friction there, and is left as it is.
    for (std::size_t i = 0; i < at_.size(); ++i)
        if (draped_[i] && !out_[panelOf_[i]]) turning[garmentOf[panelOf_[i]]].draped = true;
    const auto taking = [&](std::size_t i) { return lightness_[i] != 0.0 && !out_[panelOf_[i]] && !turning[garmentOf[panelOf_[i]]].draped; };
    for (std::size_t i = 0; i < at_.size(); ++i) {
        if (!taking(i)) continue;
        Turning& one = turning[garmentOf[panelOf_[i]]];
        const double mass = 1.0 / lightness_[i];
        one.middle = one.middle + at_[i] * mass, one.moving = one.moving + speed_[i] * mass, one.heavy += mass;
    }
    for (Turning& one : turning)
        if (one.heavy > 0.0) one.middle = one.middle * (1.0 / one.heavy), one.moving = one.moving * (1.0 / one.heavy);
    for (std::size_t i = 0; i < at_.size(); ++i) {
        if (!taking(i)) continue;
        Turning& one = turning[garmentOf[panelOf_[i]]];
        const double mass = 1.0 / lightness_[i], x = at_[i].x - one.middle.x, z = at_[i].z - one.middle.z;
        one.turn += mass * (z * (speed_[i].x - one.moving.x) - x * (speed_[i].z - one.moving.z));
        one.spread += mass * (x * x + z * z);
    }
    for (std::size_t i = 0; i < at_.size(); ++i) {
        if (!taking(i)) continue;
        const Turning& one = turning[garmentOf[panelOf_[i]]];
        if (one.spread < 1e-9) continue;
        const double round = part * one.turn / one.spread;  // radians a second round the upright axis
        speed_[i].x -= round * (at_[i].z - one.middle.z), speed_[i].z += round * (at_[i].x - one.middle.x);
    }
}

void Cloth::step(const Body& body, Solver solver, Watched watch) {
    lastStep_ = StepTimes{.particles = at_.size(), .substeps = substeps_};
    watching_.assign(watch == Watched::Nothing ? 0 : at_.size(), 0.0F);
    lapFrom_ = std::chrono::steady_clock::now();
    const double h = stepSeconds / substeps_;
    const double standing = body.floor + fromBody();  // how high a particle is that rests on the floor
    liftPlacedPanels(body.floor);

    // What each particle could reach during this step: only that is looked at
    // in the sub-steps. How far a particle can get follows from how fast the
    // cloth is moving now, with room for what gravity and the seams can add.
    // The speed the particles have, which is that of the last sub-step. A particle that two things push to
    // and fro between sub-steps has speed and goes nowhere: fastest() is over the whole step.
    double fastestNow = 0.0;
    for (const Vec3& v : speed_) fastestNow = std::max(fastestNow, dot(v, v));
    fastestNow = std::sqrt(fastestNow);
    const double reach = fromBody() + 0.2 + 1.5 * stepSeconds * (fastestNow + gravity * stepSeconds + seamSpeed);
    clearance_.assign(at_.size(), outOfReach);
    // How much nearer the body can come, at most, for each cm a particle
    // moves: what the grid of its distances allows.
    const DistanceField* const field = body.field.get();
    const double nearing = field ? std::max(1.0, std::numbers::sqrt3 * field->steepest()) : 1.0;
    // What was carried into the body, or is under the floor, was put there. It
    // is put outside now, before speed is measured, so that it gains none.
    for (std::size_t i = 0; i < at_.size(); ++i) {
        if (lightness_[i] == 0.0) continue;
        if (field) {
            double away = field->contact(at_[i]).distance;
            if (away < fromBody() - restingWithin && put_[panelOf_[i]] == Put::Carried) {
                putOutside(*field, at_[i], fromBody());
                away = field->contact(at_[i]).distance;
            }
            if (away < reach) clearance_[i] = away;
        }
        if (at_[i].y < standing - restingWithin) at_[i].y = standing;
    }
    for (std::size_t p = 0; p < put_.size(); ++p)
        if (out_[p] == 0) put_[p] = Put::No;  // one left out stays as it was put, until it takes part
    stepFrom_ = at_;
    // While stitches are still being drawn closed the cloth is as good as
    // held in place: it barely feels its weight, so the pieces meet where
    // they were arranged instead of falling to the floor first.
    // Nor does the body's friction hold it back then: a seam pulling cloth
    // along the body would be held open by it. Draped cloth keeps both, so that
    // it stays where it is while a new seam closes. The two of each are picked
    // by Cloth::draped_: not draped, and draped.
    const std::array<double, 2> weight{gravity * (sewing() ? heldWhileSewing : 1.0), gravity};
    const std::array<double, 2> holds{sewing() ? 0.0 : 1.0, 1.0};
    const bool byTriangles = solver == Solver::Triangles;
    const double touching = layersApart(thickness_);  // how near cloth comes to cloth, by triangles
    share(edges_, h * h, false);
    share(weaves_, h * h);
    share(folds_, h * h, true);
    share(seamFolds_, h * h, true);
    share(bends_, h * h);
    findSlowed(h);
    share(seamBends_, h * h);
    for (Hinge& hinge : hinges_) hinge.give = bendsBetween(hinge.left, hinge.right) / (4.0 * h * h) * (1.0 - hinge.hold) / std::max(hinge.hold, 1e-3);
    placeRows_.resize(at_.size());
    speedRows_.resize(at_.size());
    const std::size_t panelHinges = kept_.empty() ? 0 : kept_.back().hinges;  // those of seams come after
    lap(StepPart::Start);
    if (!byTriangles) findClosePairs(fastestNow);
    // A watch of its own for each panel's part of the work.
    struct Laps {
        PartTimes& times;
        std::chrono::steady_clock::time_point from = std::chrono::steady_clock::now();
        void lap(StepPart part) {
            const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
            times[static_cast<std::size_t>(part)] += std::chrono::duration<double, std::milli>(now - std::exchange(from, now)).count();
        }
    };
    for (int sub = 0; sub < substeps_; ++sub) {
        // The search looks as far as the cloth can come nearer in a step, within reason.
        if (byTriangles && sub % roomEvery == 0) findRoom(touching, touching + lookedBeyond + std::min(2.4 * fastestNow * stepSeconds, 0.6));
        lap(StepPart::Search);
        if (byTriangles) pushedApart_.resize(at_.size());
        pushedOut_.resize(at_.size());
        pressed_.resize(at_.size());
        // What the body and the floor pushed out is held back sideways by friction, as far as it was pushed in
        // all, `times` over. Pressed from two sides, between an arm and the body, the pushes cancel out: then
        // all its movement is held back.
        const auto holdBack = [&](Particles of, double times) {
            for (std::size_t i = of.first; i < of.last; ++i) {
                const double depth = pressed_[i];
                if (depth < 1e-12) continue;
                if (watch == Watched::PushedOutOfBody) watching_[i] += static_cast<float>(depth);
                const Vec3 pushed = pushedOut_[i], moved = at_[i] - before_[i];
                const double way = length(pushed);
                const Vec3 sideways = way > 0.5 * depth ? moved - pushed * (dot(moved, pushed) / (way * way)) : moved;
                const double slid = length(sideways);
                if (slid > 1e-12) at_[i] = at_[i] - sideways * (std::min(slid, times * holds[draped_[i]] * friction_[i] * depth) / slid);
            }
        };
        const bool seamsFold = !seamFolds_.empty();
        onEachPanel([&](std::size_t panel, PartTimes& times) {
            Laps laps{.times = times};
            const Particles of = particlesOf(panel);
            // Move freely.
            for (std::size_t i = of.first; i < of.last; ++i) {
                if (byTriangles) pushedApart_[i] = {};
                pushedOut_[i] = {};
                pressed_[i] = 0.0;
                before_[i] = at_[i];
                if (lightness_[i] == 0.0) continue;
                speed_[i].y -= weight[draped_[i]] * h;
                at_[i] = at_[i] + speed_[i] * h;
            }
            // The hand: the held particle goes towards where it is led.
            if (held_ && panelOf_[held_->particle] == panel) {
                Vec3& at = at_[held_->particle];
                const Vec3 left = held_->to - at;
                const double far = length(left), most = leadSpeed * h;
                at = far > most ? at + left * (most / far) : held_->to;
            }
            laps.lap(StepPart::Move);
            // Then put right what that broke, twice over: lengths, folds and stitches first, then the body and
            // the floor, which always win. Bending before all: it can squeeze triangles, and the lengths put
            // that right in both passes.
            const Kept from = keptBefore(panel), to = kept_[panel];
            solve(std::span<const Bend>(bends_).subspan(from.bends, to.bends - from.bends));
            laps.lap(StepPart::Bends);
            keepShape(panel);
            laps.lap(StepPart::Edges);
            solve(std::span<const Link>(folds_).subspan(from.folds, to.folds - from.folds));
            if (!seamsFold) solve(std::span<const Hinge>(hinges_).subspan(from.hinges, to.hinges - from.hinges));
            laps.lap(StepPart::Folds);
        });
        solveSeamFolds();
        solve(std::span<const Hinge>(hinges_).subspan(seamsFold ? 0 : panelHinges));
        lap(StepPart::Folds);
        for (int pass = 0; pass < 2; ++pass) {
            if (pass == 0) findFront();
            for (Thread& thread : threads_) {
                if (!thread.holds) continue;
                // A stitch is a thread being drawn in: it may be no longer than
                // the thread has left, and the layers between, and it carries weight like any thread.
                if (pass == 0) thread.left = std::max(0.0, thread.left - seamSpeed * h);
                const double held = thread.left + thread.apart;
                const double wb = lightness_[thread.b];
                if (thread.under == 0.0) {
                    const double wa = lightness_[thread.a];
                    if (wa + wb <= 0.0) continue;
                    const Vec3 apart = at_[thread.b] - at_[thread.a];
                    const double gap = length(apart);
                    if (gap < 1e-9 || gap <= held) continue;
                    const Vec3 along = apart * ((gap - held) / gap / (wa + wb));
                    at_[thread.a] = at_[thread.a] + along * wa;
                    at_[thread.b] = at_[thread.b] - along * wb;
                    continue;
                }
                // Through layers, to a place on the cloth: the corners of the triangle it is in are pulled as much
                // as they share it, and b as much the other way, so that the stitch pushes the cloth nowhere as
                // a whole. b is drawn no further than the layers between are thick.
                double whole = wb;
                for (std::size_t k = 0; k < 3; ++k) whole += lightness_[thread.on[k]] * thread.share[k] * thread.share[k];
                if (whole <= 0.0) continue;
                const auto pull = [&](Vec3 by) {
                    for (std::size_t k = 0; k < 3; ++k) at_[thread.on[k]] = at_[thread.on[k]] + by * (lightness_[thread.on[k]] * thread.share[k] / whole);
                    at_[thread.b] = at_[thread.b] - by * (wb / whole);
                };
                // Sewn in from an edge (Stitch::lap), drawn in, it lies straight across the cloth, as long as the
                // layers between are thick: held only as far, the edge sewn under slips out from under the other
                // and a hole shows at every fold. A stitch-down is not held so: its fold pulled aside against the
                // cloth it lies on turns knife pleats, all laid one way, round the waist.
                const double facing = length(thread.front);
                if ((thread.share[0] != 1.0 || thread.under > 0.0) && thread.left == 0.0 && facing > 1e-9) {
                    const Vec3 across = thread.front * (1.0 / facing);
                    const double meant = thread.under > 0.0 ? -thread.apart : thread.apart;
                    pull((at_[thread.b] - sewnTo(thread) - across * meant) * facing);  // less on a fold, where the cloth faces no one way
                }
                const Vec3 apart = at_[thread.b] - sewnTo(thread);
                const double gap = length(apart);
                if (gap < 1e-9 || gap <= held) continue;
                pull(apart * ((gap - held) / gap));
            }
            // Layers sewn through each other are put in their order before cloth is kept from cloth.
            if (pass == 0) keepLayersInOrder(sub == 0);
            lap(StepPart::Stitches);
            // Cloth keeps clear of cloth. Most listed pairs are not touching: those cost one comparison.
            // By triangles: what the lengths, folds and stitches asked for is not followed through cloth, and
            // then cloth is pushed off cloth, which is never the way through.
            if (byTriangles) {
                keepInRoom();
                keepTrianglesApart();
            } else {
                Vec3* const at = at_.data();
                const double* const light = lightness_.data();
                const double apartSquared = apart_ * apart_;
                const char* const led = led_.empty() ? nullptr : led_.data();
                for (const Pair& pair : close_) {
                    if (led && (led[pair.a] || led[pair.b])) continue;  // the cloth under a hand is led through other cloth
                    Vec3& a = at[pair.a];
                    Vec3& b = at[pair.b];
                    const double dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
                    const double squared = dx * dx + dy * dy + dz * dz;
                    if (squared >= apartSquared || squared < 1e-18) continue;
                    const double gap = std::sqrt(squared);
                    const double wa = light[pair.a], wb = light[pair.b];
                    const double push = (apart_ - gap) / gap / (wa + wb);
                    a.x -= dx * push * wa, a.y -= dy * push * wa, a.z -= dz * push * wa;
                    b.x += dx * push * wb, b.y += dy * push * wb, b.z += dz * push * wb;
                }
            }
            lap(StepPart::ClothApart);
            if (pass == 1) break;  // the body and the floor come with what ends the sub-step
            onEachPanel([&](std::size_t panel, PartTimes& times) {
                Laps laps{.times = times};
                const Particles of = particlesOf(panel);
                restOnBody(of, field, nearing, standing);
                if (!byTriangles) {  // the old solver, kept to compare, holds back after each pass
                    holdBack(of, 1.0);
                    for (std::size_t i = of.first; i < of.last; ++i) pushedOut_[i] = {}, pressed_[i] = 0.0;
                }
                laps.lap(StepPart::Body);
                keepShape(panel);
                laps.lap(StepPart::Edges);
            });
        }
        const double keep = std::max(0.0, 1.0 - behaviour_.airDrag * h);
        onEachPanel([&](std::size_t panel, PartTimes& times) {
            Laps laps{.times = times};
            const Particles of = particlesOf(panel);
            restOnBody(of, field, nearing, standing);
            // By triangles what the body and the floor pushed out is held back once, after everything else:
            // between the corrections it would undo what the stitches and lengths asked for, they would redo it,
            // and the two together pushed a garment round the body, stitched-down pleats round the waist. It holds
            // back as much as it would after each of the two passes: cloth at rest on a leg stays.
            holdBack(of, byTriangles ? 2.0 : 1.0);
            laps.lap(StepPart::Body);
            // The speed is whatever movement is left.
            for (std::size_t i = of.first; i < of.last; ++i) {
                if (lightness_[i] == 0.0) {
                    speed_[i] = {};
                    continue;
                }
                speed_[i] = (at_[i] - before_[i]) * (keep / h);
                // Cloth pushed away from cloth keeps none of that push as speed away from it (an inelastic contact):
                // where a stitch or a fold holds it against other cloth, the two would else push each other to and
                // fro for good, and the cloth would never rest. While seams are drawn shut it keeps its speed, as
                // tangled cloth does: slowed, it would be left behind by its seam.
                if (watch == Watched::PushedOffCloth && byTriangles) watching_[i] += static_cast<float>(length(pushedApart_[i]));
                if (byTriangles && !sewing()) {
                    const Vec3 pushed = pushedApart_[i];
                    const double far = length(pushed);
                    if (far > 1e-12) {
                        const Vec3 way = pushed * (1.0 / far);
                        const double outward = dot(speed_[i], way);
                        if (outward > 0.0) speed_[i] = speed_[i] - way * std::min(outward, far * keep / h);
                    }
                }
                // Cloth that goes through cloth is pushed about by what holds it there: it keeps none of that as
                // speed. While seams are drawn shut it keeps its speed: slowed, it would be left behind by its seam.
                if (byTriangles && tangled_[i] && !sewing()) speed_[i] = {};
                const double fast = length(speed_[i]);
                if (fast > topSpeed) speed_[i] = speed_[i] * (topSpeed / fast);
            }
            if (!sewing()) slowBending(panel);  // cloth being sewn keeps its speed: slowed, its seams would close later
            laps.lap(StepPart::Speed);
        });
        if (sewing()) keepFromTurning();
        lap(StepPart::Speed);
    }
    time_ += stepSeconds;
    double furthest = 0.0;
    for (std::size_t i = 0; i < at_.size(); ++i) furthest = std::max(furthest, dot(at_[i] - stepFrom_[i], at_[i] - stepFrom_[i]));
    fastest_ = std::sqrt(furthest) / stepSeconds;
    measureOpenSeams();
    checkTheSeams();
    show();
    lap(StepPart::Seams);
    lastStep_.pairsLookedAt = byTriangles ? near_.size() : close_.size();
    lastStep_.tangled = static_cast<std::size_t>(std::ranges::count_if(tangled_, [](char t) { return t != 0; }));
    finishWatching(watch, byTriangles);
}

// What is watched that is not added up over the sub-steps is read now; then all of it is handed out panel by panel.
void Cloth::finishWatching(Watched watch, bool byTriangles) {
    if (watch == Watched::Nothing) {
        watched_.clear();
        return;
    }
    switch (watch) {
    case Watched::PairsLookedAt:
        if (byTriangles) {
            for (const std::array<uint32_t, 4>& who : near_)
                for (const uint32_t particle : who) watching_[particle] += 1.0F;
        } else {
            for (const Pair& pair : close_) watching_[pair.a] += 1.0F, watching_[pair.b] += 1.0F;
        }
        break;
    case Watched::Stretch:
        for (const Link& edge : edges_) {
            if (edge.rest <= 0.0) continue;
            const auto stretch = static_cast<float>(length(at_[edge.b] - at_[edge.a]) / edge.rest - 1.0);
            watching_[edge.a] = std::max(watching_[edge.a], stretch);
            watching_[edge.b] = std::max(watching_[edge.b], stretch);
        }
        break;
    case Watched::Tangled:
        for (std::size_t i = 0; i < tangled_.size() && i < watching_.size(); ++i) watching_[i] = tangled_[i] != 0 ? 1.0F : 0.0F;
        break;
    default: break;  // added up during the step
    }
    watched_.resize(positions_.size());
    for (std::size_t p = 0; p < positions_.size(); ++p) {
        watched_[p].assign(positions_[p].size(), 0.0F);
        if (firstOf_[p] != none) std::copy_n(watching_.begin() + firstOf_[p], positions_[p].size(), watched_[p].begin());
    }
}

std::string_view nameOf(Watched what) {
    switch (what) {
    case Watched::Nothing: return "Nothing";
    case Watched::PairsLookedAt: return "Pairs looked at";
    case Watched::PushedOffCloth: return "Pushed off cloth";
    case Watched::PushedOutOfBody: return "Pushed out of the body";
    case Watched::Stretch: return "Stretch";
    case Watched::Tangled: return "Tangled";
    }
    return "";
}

double topOf(Watched what, const std::vector<std::vector<float>>& values) {
    if (what == Watched::Stretch) return 0.1;
    if (what == Watched::Tangled) return 1.0;
    double most = 0.0;
    for (const std::vector<float>& panel : values)
        for (const float value : panel) most = std::max(most, static_cast<double>(value));
    return most;
}

void Cloth::lap(StepPart part) {
    const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
    lastStep_.milliseconds[static_cast<std::size_t>(part)] += std::chrono::duration<double, std::milli>(now - lapFrom_).count();
    lapFrom_ = now;
}

void Cloth::lapTogether() {
    const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
    const double took = std::chrono::duration<double, std::milli>(now - lapFrom_).count();
    lapFrom_ = now;
    PartTimes all{};
    double whole = 0.0;
    for (const PartTimes& times : partTimes_)
        for (std::size_t k = 0; k < stepParts; ++k) all[k] += times[k], whole += times[k];
    if (whole <= 0.0) return;
    for (std::size_t k = 0; k < stepParts; ++k) lastStep_.milliseconds[k] += took * all[k] / whole;
}

double StepTimes::whole() const { return std::ranges::fold_left(milliseconds, 0.0, std::plus<>()); }

std::string_view nameOf(StepPart part) {
    switch (part) {
    case StepPart::Start: return "Start";
    case StepPart::Search: return "Search cloth near cloth";
    case StepPart::Untangle: return "Untangle";
    case StepPart::Move: return "Move";
    case StepPart::Bends: return "Bends";
    case StepPart::Edges: return "Edges";
    case StepPart::Folds: return "Folds";
    case StepPart::Stitches: return "Stitches";
    case StepPart::ClothApart: return "Cloth off cloth";
    case StepPart::Body: return "Body and floor";
    case StepPart::Speed: return "Speed";
    case StepPart::Seams: return "Seams and hand-out";
    }
    return "";
}

//----------------------------------------------------------------------------
// Cloth against cloth: which pairs of particles could touch during a step.
// The step keeps them apart.

namespace {

constexpr double neighbourly = 2.1;  // particles closer than this many collision distances (as for a new document's fabric) in the flat pattern do not collide

} // namespace

void Cloth::findAlone() {
    alone_.assign(at_.size(), 0);
    for (const Thread& thread : threads_)
        if (thread.holds) alone_[thread.a] = alone_[thread.b] = 1;
    for (std::size_t i = 0; i < at_.size(); ++i)
        if (out_[panelOf_[i]]) alone_[i] = 1;
}

// Lists the pairs of particles that could come within `apart_` of each other
// during a step, using a grid of cells to look only nearby.
void Cloth::findClosePairs(double fastestNow) {
    close_.clear();
    if (!behaviour_.collidesWithItself || apart_ <= 0.0 || at_.empty()) return;
    // Two particles approach at most twice the fastest speed; beyond a few cm of slack the search would cost too much.
    const double range = apart_ + std::min(2.0 * fastestNow * stepSeconds, 2.0 * apart_);
    const double cell = range;

    // Particles sorted by cell: the classic counting sort into a hashed table.
    // Its size is a power of two, so that a slot is found with a mask rather
    // than a division (27 of them for every particle), and it is kept from
    // step to step.
    const std::size_t table = std::bit_ceil(at_.size() * 2 + 1);
    const auto slot = [mask = table - 1](std::int64_t x, std::int64_t y, std::int64_t z) {
        std::uint64_t h = static_cast<std::uint64_t>(x) * 92837111ULL ^ static_cast<std::uint64_t>(y) * 689287499ULL ^ static_cast<std::uint64_t>(z) * 283923481ULL;
        h ^= h >> 29;  // the high bits too, which a mask alone would not see
        return static_cast<std::size_t>(h & mask);
    };
    cellOf_.resize(at_.size());
    for (std::size_t i = 0; i < at_.size(); ++i)
        cellOf_[i] = {static_cast<std::int64_t>(std::floor(at_[i].x / cell)), static_cast<std::int64_t>(std::floor(at_[i].y / cell)),
                      static_cast<std::int64_t>(std::floor(at_[i].z / cell))};
    std::vector<uint32_t>& first = slotFirst_;
    first.assign(table + 1, 0);
    bySlot_.resize(at_.size());
    lookedBy_.assign(table, 0);
    for (const auto& [x, y, z] : cellOf_) ++first[slot(x, y, z)];
    for (std::size_t i = 1; i <= table; ++i) first[i] += first[i - 1];
    for (std::size_t i = at_.size(); i-- > 0;) bySlot_[--first[slot(cellOf_[i][0], cellOf_[i][1], cellOf_[i][2])]] = static_cast<uint32_t>(i);
    const std::vector<uint32_t>& sorted = bySlot_;
    const double neighbours = neighbourly * (apart_ - thickerThanHeld());

    for (uint32_t i = 0; i < at_.size(); ++i) {
        if (alone_[i]) continue;
        const auto [cx, cy, cz] = cellOf_[i];
        // Two of the 27 cells around can share a slot of the table: it is
        // looked through once, so that no pair is listed, and pushed apart, twice.
        const uint32_t mark = i + 1;
        for (std::int64_t x = cx - 1; x <= cx + 1; ++x)
            for (std::int64_t y = cy - 1; y <= cy + 1; ++y)
                for (std::int64_t z = cz - 1; z <= cz + 1; ++z) {
                    const std::size_t s = slot(x, y, z);
                    if (lookedBy_[s] == mark) continue;
                    lookedBy_[s] = mark;
                    for (uint32_t n = first[s]; n < first[s + 1]; ++n) {
                        const uint32_t j = sorted[n];
                        if (j <= i || alone_[j]) continue;
                        if (lightness_[i] == 0.0 && lightness_[j] == 0.0) continue;
                        const Vec3 between = at_[j] - at_[i];
                        if (dot(between, between) > range * range) continue;
                        // Particles this close in the flat pattern are neighbours, held
                        // apart by the mesh itself: an edge joins them, or nearly.
                        if (panelOf_[i] == panelOf_[j]) {
                            const Vec2 flat = flat_[j] - flat_[i];
                            if (dot(flat, flat) < neighbours * neighbours) continue;
                            if (onACrease_[i] && onACrease_[i] == onACrease_[j]) continue;
                            const Creases& creases = creasesOf_[panelOf_[i]];
                            if (!creases.lines.empty() && acrossACrease(creases.lines, flat_[i], flat_[j], creases.reach)) continue;
                        }
                        close_.push_back({i, j});
                    }
                }
    }
    // A slot can also hold a cell further away: its particles are out of range and left out.
}

//----------------------------------------------------------------------------
// The seams of a cloth: how far apart they are, when sewing is over and which
// of them stayed open.

namespace {

constexpr double givingUpAfter = 3.0;  // seconds after the last thread is drawn in, a stitch that will not close is left as it is

} // namespace

Vec3 Cloth::sewnTo(const Thread& thread) const {
    if (thread.share[0] == 1.0) return at_[thread.a];
    return at_[thread.on[0]] * thread.share[0] + at_[thread.on[1]] * thread.share[1] + at_[thread.on[2]] * thread.share[2];
}

double Cloth::gapOf(const Thread& thread) const { return std::max(0.0, length(at_[thread.b] - sewnTo(thread)) - thread.apart); }

// The way the cloth faces at the first particle of a stitch through layers. On a fold the cloth has no one
// way: its triangles face opposite ways, and there it is shorter, down to nothing once they face as much one
// way as the other, so that a place that is nearly a fold does not jump between the two.
void Cloth::findFront() {
    for (Thread& thread : threads_) {
        if (thread.under == 0.0) continue;
        Vec3 sum{};
        double around = 0.0;
        for (uint32_t f = thread.firstFace; f < thread.firstFace + thread.faces; ++f) {
            const std::array<uint32_t, 3>& t = throughFaces_[f];
            const Vec3 face = cross(at_[t[1]] - at_[t[0]], at_[t[2]] - at_[t[0]]);
            sum = sum + face, around += length(face);
        }
        const double size = length(sum);
        const double oneWay = around > 1e-12 ? std::clamp((size / around - 0.4) / 0.4, 0.0, 1.0) : 0.0;
        thread.front = oneWay > 0.0 ? sum * (oneWay / size) : Vec3{};
    }
}

void Cloth::checkTheSeams() {
    if (seamsClosed_) return;
    if (std::ranges::any_of(threads_, [](const Thread& t) { return t.holds && t.left > 0.0; })) return;
    if (drawnInAt_ < 0.0) drawnInAt_ = time_;
    const bool allClosed = std::ranges::all_of(threads_, [&](const Thread& t) { return !t.holds || gapOf(t) <= closedWithin; });
    seamsClosed_ = allClosed || time_ - drawnInAt_ >= givingUpAfter;
    if (!seamsClosed_) return;
    markDraped();
    if (!allClosed) listOpenSeams();
}

void Cloth::sewAgain() {
    seamsClosed_ = false;
    drawnInAt_ = -1.0;
    open_.clear();
}

// How open sewing left the stitches, after cloth that had its seams sewn, and a little more, for a stitch carried to
// particles a little apart: those of seams that would not close aside. Sewing ends with stitches a little open where
// the cloth round them holds them so; drawn in again after every change, they would sew the whole garment again, and
// held up as cloth being sewn is, it would spring up the body.
double Cloth::closedAfterAChange() const {
    if (sewing()) return closedWithin;
    double widest = 0.0;
    for (const Thread& thread : threads_)
        if (thread.holds && std::ranges::find(open_, thread.seam, &OpenSeam::seam) == open_.end()) widest = std::max(widest, gapOf(thread));
    return std::max(joinedWithin, widest + closedWithin);
}

void Cloth::keepClosedSeams(double within) {
    bool allClosed = true;
    for (Thread& thread : threads_) {
        if (gapOf(thread) <= within) thread.left = 0.0;
        else if (thread.holds) allClosed = false;
    }
    if (within > closedWithin && allClosed) {
        seamsClosed_ = true;
        markDraped();
        return;
    }
    checkTheSeams();
}

void Cloth::markDraped() {
    for (std::size_t i = 0; i < at_.size(); ++i)
        if (out_[panelOf_[i]] == 0) draped_[i] = 1;
}

void Cloth::listOpenSeams() {
    open_.clear();
    for (const Thread& thread : threads_) {
        if (!thread.holds || gapOf(thread) <= joinedWithin) continue;
        if (std::ranges::find(open_, thread.seam, &OpenSeam::seam) == open_.end()) open_.push_back({thread.seam});
    }
    measureOpenSeams();
}

// Run after every step: with no seam open, as is usual, it costs nothing.
void Cloth::measureOpenSeams() {
    for (OpenSeam& open : open_) {
        open.widest = 0.0;
        for (const Thread& thread : threads_)
            if (thread.holds && thread.seam == open.seam) open.widest = std::max(open.widest, gapOf(thread));
    }
    std::erase_if(open_, [](const OpenSeam& open) { return open.widest <= joinedWithin; });
}

//----------------------------------------------------------------------------
// A cloth made from an earlier one: carried over to a pattern that has
// changed, or brought back as it was.



Cloth Cloth::resumed(const ClothMesh& mesh, const Placement& positions, double time, bool sewn, const std::vector<uint32_t>& draped) {
    Cloth cloth(mesh, positions);
    cloth.time_ = time;
    std::ranges::fill(cloth.put_, Put::Carried);
    if (sewn) {
        for (Thread& thread : cloth.threads_) thread.left = 0.0;
        cloth.seamsClosed_ = true;
        cloth.markDraped();
        cloth.listOpenSeams();  // sewn as far as it got: what is open was given up on
    } else {
        for (const uint32_t panel : draped) cloth.drape(panel);
        if (cloth.drawnInAt_ >= 0.0) cloth.drawnInAt_ = time;  // the threads were drawn in just now, not at time zero
    }
    return cloth;
}

Cloth Cloth::carried(const ClothMesh& mesh, const std::vector<Moved>& moved) const {
    Cloth cloth = *this;
    cloth.letGo();  // a hand holds it again where the simulation says
    for (const Moved& m : moved) {
        const auto found = std::ranges::find(mesh.panels, m.panel, &PanelMesh::panel);
        if (found == mesh.panels.end()) continue;
        const auto p = static_cast<std::size_t>(found - mesh.panels.begin());
        cloth.put_[p] = Put::Carried;
        for (Waiting& kept : cloth.waiting_)
            if (kept.mesh.panel == m.panel)
                for (Vec3& at : kept.at) at = m.motion(at);
        if (cloth.firstOf_[p] == none) continue;
        const std::size_t first = cloth.firstOf_[p], end = first + found->points.size();
        for (std::size_t i = first; i < end; ++i) {
            cloth.at_[i] = m.motion(cloth.at_[i]);
            cloth.before_[i] = m.motion(cloth.before_[i]);
            cloth.speed_[i] = m.motion.turned(cloth.speed_[i]);
            if (i < cloth.stepFrom_.size()) cloth.stepFrom_[i] = m.motion(cloth.stepFrom_[i]);
        }
    }
    cloth.show();
    // The seams are drawn in anew, as continued() draws them: a stitch whose two sides are together is closed.
    for (Thread& thread : cloth.threads_) thread.left = cloth.gapOf(thread);
    cloth.sewAgain();
    cloth.keepClosedSeams(closedAfterAChange());
    return cloth;
}

Cloth Cloth::continued(const ClothMesh& mesh, const Placement& arrangedNow, const Cloth& before, const ClothMesh& beforeMesh,
                       const std::vector<Moved>& moved) {
    // The same mesh, its panels only carried through space and none bent by a new wrap: what holds the cloth
    // together is as it was, so only the carried panels' particles move, as a whole, drape and all. Making it
    // all again would take as long as starting the cloth, on every step of a drag.
    const bool onlyCarried = &mesh == &beforeMesh && before.firstOf_.size() == mesh.panels.size() &&
                             std::ranges::none_of(moved, [](const Moved& m) { return m.motion.before.wrap != m.motion.after.wrap; });
    if (onlyCarried) return before.carried(mesh, moved);

    // Where every particle starts, and how fast it is moving.
    Placement start = arrangedNow;
    start.resize(mesh.panels.size());
    std::vector<std::vector<Vec3>> speed(mesh.panels.size());
    std::vector<Waiting> waiting;
    std::vector<uint32_t> draped;  // the panels whose cloth is draped
    std::vector<Put> put(mesh.panels.size(), Put::Arranged);
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        const PanelMesh& panel = mesh.panels[p];
        speed[p].assign(panel.points.size(), Vec3{});
        const auto motion = std::ranges::find(moved, panel.panel, &Moved::panel);
        // The same panel's cloth: in the cloth so far, or else what has waited
        // since it last had some, or else none.
        const PanelMesh* was = nullptr;
        const Vec3* wasAt = nullptr;
        const Vec3* wasSpeed = nullptr;  // none: it has waited, at rest
        bool wasDraped = false;
        bool wasJustNow = false;  // in the cloth so far, not waiting
        const auto earlier = std::ranges::find(beforeMesh.panels, panel.panel, &PanelMesh::panel);
        const auto old = static_cast<std::size_t>(earlier - beforeMesh.panels.begin());
        if (old < beforeMesh.panels.size() && old < before.firstOf_.size() && before.firstOf_[old] != none) {
            was = &*earlier;
            wasAt = before.at_.data() + before.firstOf_[old];
            wasSpeed = before.speed_.data() + before.firstOf_[old];
            wasDraped = before.draped_[before.firstOf_[old]] != 0;
            wasJustNow = true;
            put[p] = motion == moved.end() ? before.put_[old] : Put::Carried;
        } else {
            const auto kept = std::ranges::find(before.waiting_, panel.panel, [](const Waiting& w) { return w.mesh.panel; });
            if (kept != before.waiting_.end()) {
                was = &kept->mesh;
                wasAt = kept->at.data();
                wasDraped = kept->draped;
                put[p] = Put::Carried;
            }
        }
        // The other pieces of its whole in the cloth so far: a spot it did not have, or has only in cloth that
        // waited, is where the piece that had it hangs now, as when a cut is switched off or on again. The
        // pieces lie in the whole's flat coordinates, as the panel does.
        struct Piece {
            const PanelMesh* mesh;
            const Vec3* at;
            const Vec3* speed;
            bool draped = false;
            std::optional<Locator> locator{};  // made when first asked
        };
        std::vector<Piece> pieces;
        if (motion == moved.end())
            for (std::size_t q = 0; q < beforeMesh.panels.size() && q < before.firstOf_.size(); ++q) {
                const PanelMesh& other = beforeMesh.panels[q];
                if (other.panel == panel.panel || other.whole != panel.whole || before.firstOf_[q] == none) continue;
                pieces.push_back({&other, before.at_.data() + before.firstOf_[q], before.speed_.data() + before.firstOf_[q], before.draped_[before.firstOf_[q]] != 0});
            }
        if (!was && pieces.empty()) continue;  // new cloth, where it is arranged
        if (!was) {
            put[p] = Put::Carried;
            wasDraped = std::ranges::any_of(pieces, &Piece::draped);
        }
        if (panel.triangles.empty()) {  // no cloth for now: what it had waits
            if (!was) continue;
            Waiting& kept = waiting.emplace_back(*was, std::vector<Vec3>(wasAt, wasAt + was->points.size()), wasDraped);
            if (motion != moved.end())
                for (Vec3& at : kept.at) at = motion->motion(at);
            continue;
        }
        if (start[p].size() != panel.points.size()) continue;
        if (wasDraped) draped.push_back(static_cast<uint32_t>(p));
        std::optional<Locator> locator;
        if (was) locator.emplace(*was);
        // Spots are matched relative to the anchor, which moves with the
        // panel's sewn edges: a longer skirt keeps its waist and grows at the hem.
        const Vec2 shift = was ? was->anchor - panel.anchor : Vec2{};
        // A new wrap bends the panel itself, which no motion through space does:
        // each particle goes where the new arrangement puts its spot, plus how
        // far it hung from where the old arrangement put it.
        std::vector<Vec3> arrangedBefore;
        if (motion != moved.end() && motion->motion.before.wrap != motion->motion.after.wrap) arrangedBefore = arrangedPanel(motion->motion.before, *was);
        for (std::size_t i = 0; i < panel.points.size(); ++i) {
            const Vec2 spot = panel.points[i] + shift;
            Locator::Found found;
            const Vec3* fromAt = wasAt;
            const Vec3* fromSpeed = wasSpeed;
            if (locator) found = locator->find(spot);
            if (!locator || !found.inside || !wasJustNow) {
                // In the piece that has it; with no cloth of its own, beyond the last piece's if none has it.
                for (std::size_t k = 0; k < pieces.size(); ++k) {
                    Piece& piece = pieces[k];
                    if (!piece.locator) piece.locator.emplace(*piece.mesh);
                    const Locator::Found there = piece.locator->find(spot);
                    if (!there.inside && (locator || k + 1 < pieces.size())) continue;
                    found = there;
                    fromAt = piece.at;
                    fromSpeed = piece.speed;
                    break;
                }
            }
            start[p][i] = found.blend(fromAt);
            if (fromSpeed) speed[p][i] = found.blend(fromSpeed);
            if (motion == moved.end()) continue;
            if (arrangedBefore.empty()) {
                start[p][i] = motion->motion(start[p][i]);
            } else {
                start[p][i] = arrangedNow[p][i] + motion->motion.turned(start[p][i] - found.blend(arrangedBefore.data()));
            }
            speed[p][i] = motion->motion.turned(speed[p][i]);
        }
    }
    Cloth cloth(mesh, start, before.behaviour_);
    for (std::size_t p = 0; p < mesh.panels.size(); ++p)
        if (cloth.firstOf_[p] != none) std::ranges::copy(speed[p], cloth.speed_.begin() + cloth.firstOf_[p]);
    cloth.time_ = before.time_;
    cloth.waiting_ = std::move(waiting);
    for (const uint32_t panel : draped) cloth.drape(panel);
    cloth.put_ = std::move(put);
    cloth.keepClosedSeams(before.closedAfterAChange());
    return cloth;
}

} // namespace twintailor::sim
