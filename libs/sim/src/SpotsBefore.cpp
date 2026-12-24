#include "SpotsBefore.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>

#include "twintailor/sim/Mesh.h"

namespace twintailor::sim {
namespace {

class Way {
public:
    explicit Way(std::vector<Vec2> points) : points_(std::move(points)), far_(points_.size(), 0.0) {
        for (std::size_t i = 1; i < points_.size(); ++i) far_[i] = far_[i - 1] + length(points_[i] - points_[i - 1]);
    }
    double to(std::size_t point) const { return far_[point]; }
    double whole() const { return far_.back(); }
    Vec2 at(double far) const {
        const auto after = std::ranges::upper_bound(far_.begin() + 1, far_.end() - 1, far) - far_.begin();
        const auto to = static_cast<std::size_t>(after);
        const double step = far_[to] - far_[to - 1];
        return step > 0.0 ? points_[to - 1] + (points_[to] - points_[to - 1]) * ((far - far_[to - 1]) / step) : points_[to];
    }
    double nearest(Vec2 spot) const {
        double best = 0.0, apart = distanceToSegment(spot, points_[0], points_[1]);
        for (std::size_t i = 1; i < points_.size(); ++i) {
            const Vec2 a = points_[i - 1], along = points_[i] - a;
            const double away = distanceToSegment(spot, a, points_[i]);
            if (i > 1 && away >= apart) continue;
            apart = away;
            const double square = dot(along, along);
            best = far_[i - 1] + (square > 0.0 ? std::clamp(dot(spot - a, along) / square, 0.0, 1.0) * std::sqrt(square) : 0.0);
        }
        return best;
    }

private:
    std::vector<Vec2> points_;
    std::vector<double> far_;
};

std::vector<Vec2> placesOf(const PanelMesh& mesh, std::span<const uint32_t> points) {
    std::vector<Vec2> places;
    for (const uint32_t i : points) places.push_back(mesh.points[i]);
    return places;
}

std::vector<uint32_t> pointsOf(const PanelMesh& mesh, std::size_t crease) {
    std::vector<uint32_t> points;
    for (const Hinge& hinge : mesh.hinges)
        if (hinge.crease == crease) points.insert(points.end(), {hinge.a, hinge.b});
    const Vec2 start = mesh.creases[crease].start, along = mesh.creases[crease].end - start;
    const auto far = [&](uint32_t i) { return std::pair{dot(mesh.points[i] - start, along), i}; };
    std::ranges::sort(points, {}, far);
    points.erase(std::ranges::unique(points).begin(), points.end());
    return points;
}

using Moved = std::vector<std::optional<Vec2>>;

// The same place of a line, now and before: how far along it.
struct Known {
    double now, before;
};

void follow(const PanelMesh& now, std::span<const uint32_t> line, const PanelMesh& was, std::span<const uint32_t> lineBefore, std::vector<Known> held, Vec2 shift, Moved& moved) {
    if (line.size() < 2 || lineBefore.size() < 2) return;
    const Way way(placesOf(now, line)), before(placesOf(was, lineBefore));
    std::vector<Known> known = std::move(held);
    for (std::size_t k = 0; k < line.size(); ++k)
        if (const std::optional<Vec2>& by = moved[line[k]]; by && !std::ranges::contains(known, way.to(k), &Known::now))
            known.push_back({way.to(k), before.nearest(now.points[line[k]] + shift + *by)});
    std::ranges::sort(known, {}, &Known::now);
    if (known.empty()) {
        const double start = length(now.points[line.front()] + shift - was.points[lineBefore.front()]);
        const double end = length(now.points[line.back()] + shift - was.points[lineBefore.back()]);
        known.push_back(start <= end ? Known{0.0, 0.0} : Known{way.whole(), before.whole()});
    }
    std::size_t next = 0;
    for (std::size_t k = 0; k < line.size(); ++k) {
        const double far = way.to(k);
        while (next < known.size() && known[next].now < far) ++next;
        double then = 0.0;
        if (next == 0) then = known.front().before + far - known.front().now;
        else if (next == known.size()) then = known.back().before + far - known.back().now;
        else then = std::lerp(known[next - 1].before, known[next].before, (far - known[next - 1].now) / (known[next].now - known[next - 1].now));
        if (!moved[line[k]]) moved[line[k]] = before.at(then) - now.points[line[k]] - shift;
    }
}

// Pieces of one edge of a panel, one after the other: a point, a dart or a cut divides an edge.
struct Pieces {
    std::vector<uint32_t> points;
    struct Corner {
        CornerRef name;
        std::size_t at;  // which of the points
    };
    std::vector<Corner> corners;

    void add(const EdgeParticles& edge) {
        const bool goesOn = !points.empty() && points.back() == edge.points.front();
        if (!goesOn) corners.push_back({edge.start, points.size()});
        points.insert(points.end(), edge.points.begin() + (goesOn ? 1 : 0), edge.points.end());
        corners.push_back({edge.end, points.size() - 1});
    }
};

// Whether a line bends at a point inside it, and does not only pass it.
bool turnsAt(const PanelMesh& mesh, std::span<const uint32_t> line, std::size_t at) {
    constexpr double straight = 0.996;  // the cosine of 5 degrees
    const Vec2 here = mesh.points[line[at]];
    return dot(normalized(here - mesh.points[line[at - 1]]), normalized(mesh.points[line[at + 1]] - here)) < straight;
}

// Laplace's equation on the mesh, with the weights of its triangles' angles (cotangents), by conjugate gradients.
std::vector<Vec2> spreadOver(const PanelMesh& mesh, const Moved& known) {
    const std::size_t count = mesh.points.size();
    struct Side {
        uint32_t a, b;
        double pull;
    };
    std::vector<Side> sides;
    for (const std::array<uint32_t, 3>& t : mesh.triangles)
        for (std::size_t k = 0; k < 3; ++k) {
            const uint32_t a = t[k], b = t[(k + 1) % 3], c = t[(k + 2) % 3];
            const Vec2 toA = mesh.points[a] - mesh.points[c], toB = mesh.points[b] - mesh.points[c];
            const double area = std::abs(cross(toA, toB));
            sides.push_back({a, b, area > 1e-12 ? dot(toA, toB) / area : 0.0});
        }
    std::vector<double> all(count, 0.0);
    for (const Side& side : sides) all[side.a] += side.pull, all[side.b] += side.pull;
    std::vector<Vec2> moved(count), left(count), way(count), pulled(count);
    for (std::size_t i = 0; i < count; ++i) moved[i] = known[i].value_or(Vec2{});
    const auto pullOf = [&](const std::vector<Vec2>& of) {
        std::ranges::fill(pulled, Vec2{});
        for (const Side& side : sides) {
            const Vec2 pull = (of[side.a] - of[side.b]) * side.pull;
            pulled[side.a] = pulled[side.a] + pull, pulled[side.b] = pulled[side.b] - pull;
        }
        for (std::size_t i = 0; i < count; ++i)
            if (known[i] || all[i] <= 0.0) pulled[i] = {};
    };
    pullOf(moved);
    double rest = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        left[i] = pulled[i] * -1.0;
        way[i] = all[i] > 0.0 ? left[i] * (1.0 / all[i]) : Vec2{};
        rest += dot(left[i], way[i]);
    }
    const double enough = rest * 1e-8;
    for (std::size_t round = 0; round < 1000 && rest > enough; ++round) {
        pullOf(way);
        double along = 0.0;
        for (std::size_t i = 0; i < count; ++i) along += dot(way[i], pulled[i]);
        if (along <= 0.0) break;
        const double step = rest / along;
        double now = 0.0;
        for (std::size_t i = 0; i < count; ++i) {
            moved[i] = moved[i] + way[i] * step;
            left[i] = left[i] - pulled[i] * step;
            if (all[i] > 0.0) now += dot(left[i], left[i]) / all[i];
        }
        for (std::size_t i = 0; i < count; ++i) way[i] = (all[i] > 0.0 ? left[i] * (1.0 / all[i]) : Vec2{}) + way[i] * (now / rest);
        rest = now;
    }
    return moved;
}

} // namespace

std::vector<Vec2> spotsBefore(const PanelMesh& now, const std::vector<bool>& sewn, const PanelMesh& was) {
    const Vec2 shift = was.anchor - now.anchor;
    Moved moved(now.points.size());
    if (now.creases.size() == was.creases.size())
        for (std::size_t c = 0; c < now.creases.size(); ++c) {
            const std::vector<uint32_t> line = pointsOf(now, c), before = pointsOf(was, c);
            if (line.size() < 2 || before.size() < 2) continue;
            std::vector<Known> held;
            if (sewn[line.front()]) held.push_back({0.0, 0.0});
            if (sewn[line.back()]) held.push_back({Way(placesOf(now, line)).whole(), Way(placesOf(was, before)).whole()});
            follow(now, line, was, before, std::move(held), shift, moved);
        }
    // Only an edge sewn at both its ends is spread evenly: one that ends at a hem grows at the hem.
    std::vector<int> meets(now.points.size(), 0);
    const auto isSewn = [&](const EdgeParticles& edge) { return edge.points.size() > 1 && std::ranges::all_of(edge.points, [&](uint32_t i) { return sewn[i]; }); };
    for (const EdgeParticles& edge : now.edges)
        if (isSewn(edge)) ++meets[edge.points.front()], ++meets[edge.points.back()];
    // Where an edge is divided now and was not, or the other way round, its pieces take their places along all of what
    // it was, and a corner that a cut or a point has just made holds nothing: it is a place on the edge.
    for (std::size_t from = 0; from < now.edges.size();) {
        const std::size_t first = from++;
        if (!isSewn(now.edges[first])) continue;
        const EdgeRef& whole = now.edges[first].whole;
        Pieces line, before;
        line.add(now.edges[first]);
        while (from < now.edges.size() && now.edges[from].whole == whole && now.edges[from].points.front() == line.points.back() && isSewn(now.edges[from])) line.add(now.edges[from++]);
        for (const EdgeParticles& edge : was.edges)
            if (edge.whole == whole && edge.points.size() > 1) before.add(edge);
        if (before.points.empty()) continue;
        const Way way(placesOf(now, line.points)), wayBefore(placesOf(was, before.points));
        std::vector<Known> held;
        for (std::size_t c = 0; c < line.corners.size(); ++c) {
            const Pieces::Corner& corner = line.corners[c];
            const auto old = std::ranges::find(before.corners, corner.name, &Pieces::Corner::name);
            if (meets[line.points[corner.at]] < 2 || old == before.corners.end()) continue;
            if (c > 0 && c + 1 < line.corners.size() && !turnsAt(now, line.points, corner.at)) continue;
            held.push_back({way.to(corner.at), wayBefore.to(old->at)});
        }
        follow(now, line.points, was, before.points, std::move(held), shift, moved);
    }
    std::vector<Vec2> spots = now.points;
    for (Vec2& spot : spots) spot = spot + shift;
    if (std::ranges::none_of(moved, [](const std::optional<Vec2>& by) { return by && length(*by) > 1e-9; })) return spots;
    const std::vector<Vec2> by = spreadOver(now, moved);
    for (std::size_t i = 0; i < spots.size(); ++i) spots[i] = spots[i] + by[i];
    return spots;
}

} // namespace twintailor::sim
