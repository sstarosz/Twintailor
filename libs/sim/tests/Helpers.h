#pragma once
// What several of the simulation tests measure.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include "twintailor/core/Avatar.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Find.h"
#include "twintailor/sim/Body.h"
#include "twintailor/sim/Cloth.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"

namespace twintailor::sim::testing {

// The document's outlines with one corner moved by `by` after the layers ran: an outline that crosses itself,
// which no layer may make, for what meshing and the cloth do with one.
inline Result crossed(const Document& doc, PanelId panel, const CornerRef& corner, Vec2 by) {
    Result shapes = evaluate(doc);
    for (PanelResult& result : shapes.panels)
        if (result.panel == panel)
            if (Vertex* vertex = findBy(result.pattern.vertices, corner, &Vertex::name)) vertex->position = vertex->position + by;
    return shapes;
}

// Every side of every triangle is used by one triangle (outline) or two (inside).
inline bool watertight(const PanelMesh& mesh) {
    std::multiset<std::pair<uint32_t, uint32_t>> sides;
    for (const auto& t : mesh.triangles)
        for (int i = 0; i < 3; ++i) sides.insert(std::minmax(t[i], t[(i + 1) % 3]));
    for (const auto& side : sides)
        if (sides.count(side) > 2) return false;
    return true;
}

inline double longestSide(const PanelMesh& mesh) {
    double longest = 0.0;
    for (const auto& t : mesh.triangles)
        for (int i = 0; i < 3; ++i) {
            const Vec2 a = mesh.points[t[i]], b = mesh.points[t[(i + 1) % 3]];
            longest = std::max(longest, std::hypot(b.x - a.x, b.y - a.y));
        }
    return longest;
}

// How much the most stretched triangle side has grown, as a part of its flat length.
inline double worstStretch(const ClothMesh& mesh, const Placement& now) {
    double worst = 0.0;
    for (std::size_t p = 0; p < mesh.panels.size(); ++p)
        for (const auto& t : mesh.panels[p].triangles)
            for (int i = 0; i < 3; ++i) {
                const Vec2 a = mesh.panels[p].points[t[i]], b = mesh.panels[p].points[t[(i + 1) % 3]];
                const double flat = std::hypot(b.x - a.x, b.y - a.y);
                worst = std::max(worst, length(now[p][t[(i + 1) % 3]] - now[p][t[i]]) / flat - 1.0);
            }
    return worst;
}

// A triangle of a panel of the mesh.
struct TriangleOf {
    std::size_t panel = 0;
    std::size_t triangle = 0;
};

// Which stitches make their two particles one place of the cloth.
enum class OnePlace {
    AnyStitch,   // also one that holds a layer under another, as a skirt's top under its waistband
    EdgeToEdge,  // only where the two edges meet
};

// The pairs of the cloth's triangles that pass through each other, a side of one through the other: none when no
// cloth has gone through cloth. Triangles that share a corner, or have corners sewn together, are passed over:
// they meet there.
inline std::vector<std::pair<TriangleOf, TriangleOf>> crossingPairs(const ClothMesh& mesh, const Placement& now, OnePlace sewn = OnePlace::AnyStitch) {
    // Each corner as one place of the cloth: points sewn together are one.
    std::map<std::pair<std::size_t, uint32_t>, std::pair<std::size_t, uint32_t>> joined;
    const auto placeOf = [&](std::pair<std::size_t, uint32_t> point) {
        for (auto found = joined.find(point); found != joined.end() && found->second != point; found = joined.find(point)) point = found->second;
        return point;
    };
    for (const Stitch& stitch : mesh.stitches) {
        if (sewn == OnePlace::EdgeToEdge && (stitch.under != 0.0 || stitch.lap != 0.0)) continue;
        const auto a = placeOf({stitch.panelA, stitch.pointA}), b = placeOf({stitch.panelB, stitch.pointB});
        if (a != b) joined[a] = b;
    }
    struct Triangle {
        std::array<Vec3, 3> at;
        std::array<std::pair<std::size_t, uint32_t>, 3> place;
        TriangleOf of;
    };
    std::vector<Triangle> all;
    double cell = 0.0;
    for (std::size_t p = 0; p < mesh.panels.size(); ++p)
        for (std::size_t n = 0; n < mesh.panels[p].triangles.size(); ++n) {
            const auto& t = mesh.panels[p].triangles[n];
            Triangle triangle;
            triangle.of = {p, n};
            for (int k = 0; k < 3; ++k) triangle.at[k] = now[p][t[k]], triangle.place[k] = placeOf({p, t[k]});
            for (int k = 0; k < 3; ++k) cell = std::max(cell, length(triangle.at[(k + 1) % 3] - triangle.at[k]));
            all.push_back(triangle);
        }
    if (all.empty() || cell <= 0.0) return {};
    const auto through = [](Vec3 p, Vec3 q, const Triangle& t) {
        const Vec3 a = t.at[0], ab = t.at[1] - a, ac = t.at[2] - a, normal = cross(ab, ac);
        const double dp = dot(p - a, normal), dq = dot(q - a, normal);
        if (dp * dq >= 0.0) return false;
        const Vec3 x = p + (q - p) * (dp / (dp - dq)) - a;
        const double abab = dot(ab, ab), abac = dot(ab, ac), acac = dot(ac, ac), whole = abab * acac - abac * abac;
        if (whole < 1e-18) return false;
        const double v = (acac * dot(ab, x) - abac * dot(ac, x)) / whole, w = (abab * dot(ac, x) - abac * dot(ab, x)) / whole;
        return v > 1e-9 && w > 1e-9 && v + w < 1.0 - 1e-9;
    };
    std::map<std::array<std::int64_t, 3>, std::vector<std::size_t>> cells;
    const auto cellOf = [cell](double v) { return static_cast<std::int64_t>(std::floor(v / cell)); };
    for (std::size_t i = 0; i < all.size(); ++i) {
        const auto& at = all[i].at;
        for (std::int64_t x = cellOf(std::min({at[0].x, at[1].x, at[2].x})); x <= cellOf(std::max({at[0].x, at[1].x, at[2].x})); ++x)
            for (std::int64_t y = cellOf(std::min({at[0].y, at[1].y, at[2].y})); y <= cellOf(std::max({at[0].y, at[1].y, at[2].y})); ++y)
                for (std::int64_t z = cellOf(std::min({at[0].z, at[1].z, at[2].z})); z <= cellOf(std::max({at[0].z, at[1].z, at[2].z})); ++z) cells[{x, y, z}].push_back(i);
    }
    std::set<std::pair<std::size_t, std::size_t>> crossing;
    for (const auto& [where, in] : cells)
        for (std::size_t m = 0; m < in.size(); ++m)
            for (std::size_t n = m + 1; n < in.size(); ++n) {
                const Triangle &s = all[in[m]], &t = all[in[n]];
                const auto shared = std::ranges::count_if(s.place, [&](const auto& place) { return std::ranges::contains(t.place, place); });
                if (shared != 0 || crossing.contains(std::minmax(in[m], in[n]))) continue;
                bool crosses = false;
                for (int k = 0; k < 3 && !crosses; ++k)
                    crosses = through(s.at[k], s.at[(k + 1) % 3], t) || through(t.at[k], t.at[(k + 1) % 3], s);
                if (crosses) crossing.insert(std::minmax(in[m], in[n]));
            }
    std::vector<std::pair<TriangleOf, TriangleOf>> pairs;
    for (const auto& [one, other] : crossing) pairs.emplace_back(all[one].of, all[other].of);
    return pairs;
}

// How many there are.
inline std::size_t crossings(const ClothMesh& mesh, const Placement& now) { return crossingPairs(mesh, now).size(); }

// How many of the cloth's triangles the body's skin shows through, or that dip under it: the skin's own triangles are
// looked at as one more panel.
inline std::size_t skinThrough(ClothMesh mesh, Placement now, const BodySurface& skin) {
    const std::size_t body = mesh.panels.size();
    mesh.panels.emplace_back().triangles = skin.triangles;
    now.push_back(skin.points);
    std::set<std::pair<std::size_t, std::size_t>> through;
    for (const auto& [one, other] : crossingPairs(mesh, now)) {
        if ((one.panel == body) == (other.panel == body)) continue;
        const TriangleOf& cloth = one.panel == body ? other : one;
        through.emplace(cloth.panel, cloth.triangle);
    }
    return through.size();
}

inline void run(Cloth& cloth, const Body& body, double seconds) {
    for (int i = 0; i < static_cast<int>(seconds * 60.0); ++i) cloth.step(body);
}

} // namespace twintailor::sim::testing
