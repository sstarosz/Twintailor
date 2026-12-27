#include "SpotsBefore.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <ranges>
#include <span>
#include <utility>

#include "Arranging.h"
#include "Locator.h"
#include "twintailor/sim/Mesh.h"

namespace twintailor::sim {
namespace {

class Way {
public:
    explicit Way(std::vector<Vec2> points) : m_points(std::move(points)), m_far(m_points.size(), 0.0) {
        for (std::size_t i = 1; i < m_points.size(); ++i) {
            m_far[i] = m_far[i - 1] + length(m_points[i] - m_points[i - 1]);
        }
    }
    double to(std::size_t point) const { return m_far[point]; }
    double whole() const { return m_far.back(); }
    Vec2 at(double far) const {
        const auto after = std::ranges::upper_bound(m_far.begin() + 1, m_far.end() - 1, far) - m_far.begin();
        const auto to = static_cast<std::size_t>(after);
        const double step = m_far[to] - m_far[to - 1];
        return step > 0.0 ? m_points[to - 1] + (m_points[to] - m_points[to - 1]) * ((far - m_far[to - 1]) / step) : m_points[to];
    }
    double nearest(Vec2 spot) const {
        double best = 0.0;
        double apart = distanceToSegment(spot, m_points[0], m_points[1]);
        for (std::size_t i = 1; i < m_points.size(); ++i) {
            const Vec2 a = m_points[i - 1];
            const Vec2 along = m_points[i] - a;
            const double away = distanceToSegment(spot, a, m_points[i]);
            if (i > 1 && away >= apart) {
                continue;
            }
            apart = away;
            const double square = dot(along, along);
            best = m_far[i - 1] + (square > 0.0 ? std::clamp(dot(spot - a, along) / square, 0.0, 1.0) * std::sqrt(square) : 0.0);
        }
        return best;
    }

private:
    std::vector<Vec2> m_points;
    std::vector<double> m_far;
};

std::vector<Vec2> placesOf(const PanelMesh& mesh,
                           std::span<const uint32_t> points) {
    std::vector<Vec2> places;
    for (const uint32_t i : points) {
        places.push_back(mesh.points[i]);
    }
    return places;
}

std::vector<uint32_t> pointsOf(const PanelMesh& mesh,
                               std::size_t crease) {
    std::vector<uint32_t> points;
    for (const Hinge& hinge : mesh.hinges) {
        if (hinge.crease == crease) {
            points.insert(points.end(), {hinge.a, hinge.b});
        }
    }
    const Vec2 start = mesh.creases[crease].start;
    const Vec2 along = mesh.creases[crease].end - start;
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

void follow(const PanelMesh& now,
            std::span<const uint32_t> line,
            const PanelMesh& was,
            std::span<const uint32_t> lineBefore,
            std::vector<Known> held,
            Vec2 shift,
            Moved& moved,
            std::optional<Known> otherwise = std::nullopt) {
    if (line.size() < 2 || lineBefore.size() < 2) {
        return;
    }
    const Way way(placesOf(now, line));
    const Way before(placesOf(was, lineBefore));
    std::vector<Known> known = std::move(held);
    for (std::size_t k = 0; k < line.size(); ++k) {
        if (const std::optional<Vec2>& by = moved[line[k]]; by && !std::ranges::contains(known, way.to(k), &Known::now)) {
            known.push_back({way.to(k), before.nearest(now.points[line[k]] + shift + *by)});
        }
    }
    std::ranges::sort(known, {}, &Known::now);
    if (known.empty() && otherwise) {
        known.push_back(*otherwise);
    }
    if (known.empty()) {
        const double start = length(now.points[line.front()] + shift - was.points[lineBefore.front()]);
        const double end = length(now.points[line.back()] + shift - was.points[lineBefore.back()]);
        known.push_back(start <= end ? Known{0.0, 0.0} : Known{way.whole(), before.whole()});
    }
    std::size_t next = 0;
    for (std::size_t k = 0; k < line.size(); ++k) {
        const double far = way.to(k);
        while (next < known.size() && known[next].now < far) {
            ++next;
        }
        double then = 0.0;
        if (next == 0) {
            then = known.front().before + far - known.front().now;
        } else if (next == known.size()) {
            then = known.back().before + far - known.back().now;
        } else {
            then = std::lerp(known[next - 1].before, known[next].before,
                             (far - known[next - 1].now) / (known[next].now - known[next - 1].now));
        }
        if (!moved[line[k]]) {
            moved[line[k]] = before.at(then) - now.points[line[k]] - shift;
        }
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
        if (!goesOn) {
            corners.push_back({edge.start, points.size()});
        }
        points.insert(points.end(), edge.points.begin() + (goesOn ? 1 : 0), edge.points.end());
        corners.push_back({edge.end, points.size() - 1});
    }
};

// Whether a line bends at a point inside it, and does not only pass it.
bool turnsAt(const PanelMesh& mesh,
             std::span<const uint32_t> line,
             std::size_t at) {
    constexpr double straight = 0.996;  // the cosine of 5 degrees
    const Vec2 here = mesh.points[line[at]];
    return dot(normalized(here - mesh.points[line[at - 1]]), normalized(mesh.points[line[at + 1]] - here)) < straight;
}

// Laplace's equation on the mesh, with the weights of its triangles' angles (cotangents), by conjugate gradients.
std::vector<Vec2> spreadOver(const PanelMesh& mesh,
                             const Moved& known) {
    const std::size_t count = mesh.points.size();
    struct Side {
        uint32_t a, b;
        double pull;
    };
    std::vector<Side> sides;
    for (const std::array<uint32_t, 3>& t : mesh.triangles) {
        for (std::size_t k = 0; k < 3; ++k) {
            const uint32_t a = t[k];
            const uint32_t b = t[(k + 1) % 3];
            const uint32_t c = t[(k + 2) % 3];
            const Vec2 toA = mesh.points[a] - mesh.points[c];
            const Vec2 toB = mesh.points[b] - mesh.points[c];
            const double area = std::abs(cross(toA, toB));
            sides.push_back({a, b, area > 1e-12 ? dot(toA, toB) / area : 0.0});
        }
    }
    std::vector<double> all(count, 0.0);
    for (const Side& side : sides) {
        all[side.a] += side.pull, all[side.b] += side.pull;
    }
    std::vector<Vec2> moved(count);
    std::vector<Vec2> left(count);
    std::vector<Vec2> way(count);
    std::vector<Vec2> pulled(count);
    for (std::size_t i = 0; i < count; ++i) {
        moved[i] = known[i].value_or(Vec2{});
    }
    const auto pullOf = [&](const std::vector<Vec2>& of) {
        std::ranges::fill(pulled, Vec2{});
        for (const Side& side : sides) {
            const Vec2 pull = (of[side.a] - of[side.b]) * side.pull;
            pulled[side.a] = pulled[side.a] + pull, pulled[side.b] = pulled[side.b] - pull;
        }
        for (std::size_t i = 0; i < count; ++i) {
            if (known[i] || all[i] <= 0.0) {
                pulled[i] = {};
            }
        }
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
        for (std::size_t i = 0; i < count; ++i) {
            along += dot(way[i], pulled[i]);
        }
        if (along <= 0.0) {
            break;
        }
        const double step = rest / along;
        double now = 0.0;
        for (std::size_t i = 0; i < count; ++i) {
            moved[i] = moved[i] + way[i] * step;
            left[i] = left[i] - pulled[i] * step;
            if (all[i] > 0.0) {
                now += dot(left[i], left[i]) / all[i];
            }
        }
        for (std::size_t i = 0; i < count; ++i) {
            way[i] = (all[i] > 0.0 ? left[i] * (1.0 / all[i]) : Vec2{}) + way[i] * (now / rest);
        }
        rest = now;
    }
    return moved;
}

std::size_t pleatFolds(const PanelMesh& mesh) {
    return static_cast<std::size_t>(std::ranges::count_if(mesh.creases, &CreaseLine::laidShut));
}

// Whether both have the same edges, whatever divides them: a mirror and a cut bring pleats, or take them, with the
// cloth they are in.
bool sameEdges(const PanelMesh& a,
               const PanelMesh& b) {
    const auto in = [](const PanelMesh& one, const PanelMesh& other) {
        return std::ranges::all_of(
            one.edges, [&](const EdgeParticles& edge) { return std::ranges::contains(other.edges, edge.whole, &EdgeParticles::whole); });
    };
    return in(a, b) && in(b, a);
}

// The panel with its pleats laid shut.
Folded shut(const PanelMesh& mesh) {
    PanelMesh pleated = mesh;
    std::erase_if(pleated.creases, [](const CreaseLine& crease) { return !crease.laidShut; });
    if (pleated.creases.empty()) {
        return {mesh.points, std::vector<double>(mesh.points.size())};
    }
    for (CreaseLine& crease : pleated.creases) {
        crease.angle = crease.endAngle = std::copysign(180.0, crease.angle != 0.0 ? crease.angle : crease.endAngle);
    }
    return foldedAlong(pleated, pleated.creases, fanOf(pleated), true);
}

// The triangles of a panel laid shut whose front is towards its front: the faces of its pleats, and not the
// layers turned over between them.
std::vector<std::array<uint32_t, 3>> facingFront(const PanelMesh& shut) {
    std::vector<std::array<uint32_t, 3>> facing;
    for (const std::array<uint32_t, 3>& t : shut.triangles) {
        if (cross(shut.points[t[1]] - shut.points[t[0]], shut.points[t[2]] - shut.points[t[0]]) > 1e-9) {
            facing.push_back(t);
        }
    }
    return facing;
}

// How far to move what is in `now`'s coordinates to have it in `was`'s: as the corners of sewn edges that both have
// lie, or else as the anchors do.
Vec2 shiftBetween(const PanelMesh& now,
                  const std::vector<bool>& sewn,
                  const PanelMesh& was) {
    Vec2 sum{};
    int counted = 0;
    for (const EdgeParticles& edge : now.edges) {
        for (const EdgeParticles& old : was.edges) {
            if (edge.start == old.start && sewn[edge.points.front()]) {
                sum = sum + was.points[old.points.front()] - now.points[edge.points.front()], ++counted;
            }
        }
    }
    return counted > 0 ? sum * (1.0 / counted) : was.anchor - now.anchor;
}

// Whether a line of points turns back on itself, as an edge does whose pleats are laid shut.
bool foldsBack(const PanelMesh& mesh,
               std::span<const uint32_t> line) {
    for (std::size_t k = 2; k < line.size(); ++k) {
        if (dot(mesh.points[line[k]] - mesh.points[line[k - 1]], mesh.points[line[k - 1]] - mesh.points[line[k - 2]]) < 0.0) {
            return true;
        }
    }
    return false;
}

// The line without what of it goes back: along the faces of the pleats that fold it.
std::vector<Vec2> goingOn(const std::vector<Vec2>& line) {
    const Vec2 across = line.back() - line.front();
    std::vector<Vec2> on{line.front()};
    for (const Vec2 point : line) {
        if (dot(point - on.back(), across) > 0.0) {
            on.push_back(point);
        }
    }
    if (on.size() < 2) {
        on.push_back(line.back());
    }
    return on;
}

// `flat` is `laid` before its pleats were laid shut, or itself where they are as they were.
std::vector<Vec2> spotsKeepingSeams(const PanelMesh& laid,
                                    const PanelMesh& flat,
                                    const std::vector<bool>& sewn,
                                    const PanelMesh& was,
                                    Vec2 shift) {
    const bool laidShut = &laid != &flat;
    Moved moved(laid.points.size());
    if (!laidShut && laid.creases.size() == was.creases.size()) {
        for (std::size_t c = 0; c < laid.creases.size(); ++c) {
            const std::vector<uint32_t> line = pointsOf(laid, c);
            const std::vector<uint32_t> before = pointsOf(was, c);
            if (line.size() < 2 || before.size() < 2) {
                continue;
            }
            std::vector<Known> held;
            if (sewn[line.front()]) {
                held.push_back({0.0, 0.0});
            }
            if (sewn[line.back()]) {
                held.push_back({Way(placesOf(laid, line)).whole(), Way(placesOf(was, before)).whole()});
            }
            follow(laid, line, was, before, std::move(held), shift, moved);
        }
    }
    // Only an edge sewn at both its ends is spread evenly: one that ends at a hem grows at the hem.
    std::vector<int> meets(laid.points.size(), 0);
    const auto isSewn = [&](const EdgeParticles& edge) {
        return edge.points.size() > 1 && std::ranges::all_of(edge.points, [&](uint32_t i) { return sewn[i]; });
    };
    for (const EdgeParticles& edge : laid.edges) {
        if (isSewn(edge)) {
            ++meets[edge.points.front()], ++meets[edge.points.back()];
        }
    }
    // Where an edge is divided now and was not, or the other way round, its pieces take their places along all of what
    // it was, and a corner that a cut or a point has just made holds nothing: it is a place on the edge.
    for (std::size_t from = 0; from < laid.edges.size();) {
        const std::size_t first = from++;
        if (!isSewn(laid.edges[first])) {
            continue;
        }
        const EdgeRef& whole = laid.edges[first].whole;
        Pieces line;
        Pieces before;
        line.add(laid.edges[first]);
        while (from < laid.edges.size() && laid.edges[from].whole == whole && laid.edges[from].points.front() == line.points.back() &&
               isSewn(laid.edges[from])) {
            line.add(laid.edges[from++]);
        }
        for (const EdgeParticles& edge : was.edges) {
            if (edge.whole == whole && edge.points.size() > 1) {
                before.add(edge);
            }
        }
        if (before.points.empty()) {
            continue;
        }
        // An edge that pleats fold is spread from one end to the other too, its folds with it, and stays where the
        // pleats lay it when an end is free.
        if (laidShut && (foldsBack(laid, line.points) || foldsBack(was, before.points))) {
            const Vec2 start = laid.points[line.points.front()];
            const Vec2 across = laid.points[line.points.back()] - start;
            const bool held = meets[line.points.front()] > 1 && meets[line.points.back()] > 1 &&
                              line.corners.front().name == before.corners.front().name &&
                              line.corners.back().name == before.corners.back().name && dot(across, across) > 0.0;
            const Way wayBefore(goingOn(placesOf(was, before.points)));
            for (const uint32_t i : line.points) {
                const double share = held ? std::clamp(dot(laid.points[i] - start, across) / dot(across, across), 0.0, 1.0) : 0.0;
                moved[i] = held ? wayBefore.at(share * wayBefore.whole()) - laid.points[i] - shift : Vec2{};
            }
            continue;
        }
        const Way way(placesOf(laid, line.points));
        const Way wayBefore(placesOf(was, before.points));
        std::vector<Known> held;
        std::optional<Known> nearest;  // the corner that moved least, for a line that holds none
        double apart = 0.0;
        for (std::size_t c = 0; c < line.corners.size(); ++c) {
            const Pieces::Corner& corner = line.corners[c];
            const auto old = std::ranges::find(before.corners, corner.name, &Pieces::Corner::name);
            if (old == before.corners.end()) {
                continue;
            }
            const double off = length(laid.points[line.points[corner.at]] + shift - was.points[before.points[old->at]]);
            if (!nearest || off < apart) {
                nearest = Known{way.to(corner.at), wayBefore.to(old->at)}, apart = off;
            }
            if (meets[line.points[corner.at]] < 2) {
                continue;
            }
            if (c > 0 && c + 1 < line.corners.size() && !turnsAt(laid, line.points, corner.at)) {
                continue;
            }
            held.push_back({way.to(corner.at), wayBefore.to(old->at)});
        }
        if (!nearest) {
            nearest = Known{0.0, wayBefore.nearest(laid.points[line.points.front()] + shift)};
        }
        follow(laid, line.points, was, before.points, std::move(held), shift, moved, nearest);
    }
    std::vector<Vec2> spots = laid.points;
    for (Vec2& spot : spots) {
        spot = spot + shift;
    }
    if (std::ranges::none_of(moved, [](const std::optional<Vec2>& by) { return by && length(*by) > 1e-9; })) {
        return spots;
    }
    const std::vector<Vec2> by = spreadOver(flat, moved);
    for (std::size_t i = 0; i < spots.size(); ++i) {
        spots[i] = spots[i] + by[i];
    }
    return spots;
}

}  // namespace

std::vector<Spot> spotsBefore(const PanelMesh& now,
                              const std::vector<bool>& sewn,
                              const PanelMesh& was) {
    std::vector<Spot> spots;
    spots.reserve(now.points.size());
    if (pleatFolds(now) == pleatFolds(was) || !sameEdges(now, was)) {
        for (const Vec2 at : spotsKeepingSeams(now, now, sewn, was, was.anchor - now.anchor)) {
            spots.push_back({at});
        }
        return spots;
    }
    const Folded folded = shut(now);
    const Folded foldedBefore = shut(was);
    PanelMesh laid = now;
    PanelMesh laidBefore = was;
    laid.points = folded.at;
    laidBefore.points = foldedBefore.at;
    const std::vector<Vec2> faces = spotsKeepingSeams(laid, now, sewn, laidBefore, shiftBetween(laid, sewn, laidBefore));
    laidBefore.triangles = facingFront(laidBefore);
    const Locator front(laidBefore);
    for (std::size_t i = 0; i < faces.size(); ++i) {
        // Past the outline it goes straight on.
        Locator::Found on = front.highest(faces[i], foldedBefore.height);
        if (!on.inside) {
            on = front.beyond(front.find(faces[i]), faces[i]).outline;
        }
        spots.push_back({on.blend(was.points.data()) + faces[i] - on.blend(laidBefore.points.data()),
                         folded.height[i] - on.blend(foldedBefore.height.data())});
    }
    return spots;
}

}  // namespace twintailor::sim
