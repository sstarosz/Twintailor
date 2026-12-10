#include "Touching.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numeric>

#include "Spread.h"

namespace twintailor::sim {

namespace {

// The nearest point of a triangle to a point, as shares of its corners.
std::array<double, 3> nearestOnTriangle(Vec3 p, Vec3 a, Vec3 b, Vec3 c) {
    const Vec3 ab = b - a, ac = c - a, ap = p - a;
    const double d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0.0 && d2 <= 0.0) return {1.0, 0.0, 0.0};
    const Vec3 bp = p - b;
    const double d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0.0 && d4 <= d3) return {0.0, 1.0, 0.0};
    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) {
        const double v = d1 - d3 != 0.0 ? d1 / (d1 - d3) : 0.0;
        return {1.0 - v, v, 0.0};
    }
    const Vec3 cp = p - c;
    const double d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0.0 && d5 <= d6) return {0.0, 0.0, 1.0};
    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) {
        const double w = d2 - d6 != 0.0 ? d2 / (d2 - d6) : 0.0;
        return {1.0 - w, 0.0, w};
    }
    const double va = d3 * d6 - d5 * d4;
    if (va <= 0.0 && d4 - d3 >= 0.0 && d5 - d6 >= 0.0) {
        const double sum = (d4 - d3) + (d5 - d6);
        const double w = sum != 0.0 ? (d4 - d3) / sum : 0.0;
        return {0.0, 1.0 - w, w};
    }
    const double sum = va + vb + vc;
    if (sum == 0.0) return {1.0, 0.0, 0.0};  // no triangle: a point or a line
    return {va / sum, vb / sum, vc / sum};
}

// How far along each of two sides their nearest points are, from 0 to 1.
std::array<double, 2> nearestOnSides(Vec3 p1, Vec3 q1, Vec3 p2, Vec3 q2) {
    const Vec3 d1 = q1 - p1, d2 = q2 - p2, r = p1 - p2;
    const double a = dot(d1, d1), e = dot(d2, d2), f = dot(d2, r);
    constexpr double none = 1e-18;
    if (a <= none && e <= none) return {0.0, 0.0};
    if (a <= none) return {0.0, std::clamp(f / e, 0.0, 1.0)};
    const double c = dot(d1, r);
    if (e <= none) return {std::clamp(-c / a, 0.0, 1.0), 0.0};
    const double b = dot(d1, d2), denom = a * e - b * b;
    double s = denom > none * a * e ? std::clamp((b * f - c * e) / denom, 0.0, 1.0) : 0.0;  // side by side: any place will do
    double t = (b * s + f) / e;
    if (t < 0.0) t = 0.0, s = std::clamp(-c / a, 0.0, 1.0);
    else if (t > 1.0) t = 1.0, s = std::clamp((b - c) / a, 0.0, 1.0);
    return {s, t};
}

// What lies in each cell of a grid: the things whose boxes reach into it, found by a hash of the cell.
// Two cells can share a slot of the table, and a thing lies in several cells, so a search meets a thing
// more than once.
struct Box {
    Vec3 low, high;
};
class Cells {
public:
    Cells(double cell, std::span<const Box> boxes, std::span<const char> skipped) : cell_(cell), mask_(std::bit_ceil(boxes.size() * 2 + 1) - 1) {
        first_.assign(mask_ + 2, 0);
        for (std::size_t i = 0; i < boxes.size(); ++i)
            if (!skipped[i]) over(boxes[i].low, boxes[i].high, [&](std::size_t slot) { ++first_[slot + 1]; });
        std::partial_sum(first_.begin(), first_.end(), first_.begin());
        what_.resize(first_.back());
        std::vector<uint32_t> next(first_.begin(), first_.end() - 1);
        for (std::size_t i = 0; i < boxes.size(); ++i)
            if (!skipped[i]) over(boxes[i].low, boxes[i].high, [&](std::size_t slot) { what_[next[slot]++] = static_cast<uint32_t>(i); });
    }
    // Everything in the cells that a box reaches into.
    template <class Each> void around(Vec3 low, Vec3 high, const Each& each) const {
        over(low, high, [&](std::size_t slot) {
            for (uint32_t n = first_[slot]; n < first_[slot + 1]; ++n) each(what_[n]);
        });
    }

private:
    std::int64_t along(double x) const { return static_cast<std::int64_t>(std::floor(x / cell_)); }
    template <class Each> void over(Vec3 low, Vec3 high, const Each& each) const {
        for (std::int64_t x = along(low.x); x <= along(high.x); ++x)
            for (std::int64_t y = along(low.y); y <= along(high.y); ++y)
                for (std::int64_t z = along(low.z); z <= along(high.z); ++z) {
                    std::uint64_t h = static_cast<std::uint64_t>(x) * 92837111ULL ^ static_cast<std::uint64_t>(y) * 689287499ULL ^ static_cast<std::uint64_t>(z) * 283923481ULL;
                    h ^= h >> 29;  // the high bits too, which a mask alone would not see
                    each(static_cast<std::size_t>(h & mask_));
                }
    }
    double cell_;
    std::size_t mask_;
    std::vector<uint32_t> first_, what_;
};

constexpr Vec3 lowest(Vec3 a, Vec3 b) { return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; }
constexpr Vec3 highest(Vec3 a, Vec3 b) { return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; }
// Whether two boxes are within `reach` of each other along every axis.
constexpr bool near(const Box& a, const Box& b, double reach) {
    return a.low.x - b.high.x < reach && b.low.x - a.high.x < reach && a.low.y - b.high.y < reach && b.low.y - a.high.y < reach && a.low.z - b.high.z < reach &&
           b.low.z - a.high.z < reach;
}

} // namespace

Nearest nearestOf(const Touch& touch, std::span<const Vec3> at) {
    const Vec3 a = at[touch.who[0]], b = at[touch.who[1]], c = at[touch.who[2]], d = at[touch.who[3]];
    Nearest nearest;
    if (touch.sides) {
        const std::array<double, 2> along = nearestOnSides(a, b, c, d);
        nearest.share = {1.0 - along[0], along[0], along[1] - 1.0, -along[1]};
    } else {
        const std::array<double, 3> on = nearestOnTriangle(a, b, c, d);
        nearest.share = {1.0, -on[0], -on[1], -on[2]};
    }
    nearest.apart = length(a * nearest.share[0] + b * nearest.share[1] + c * nearest.share[2] + d * nearest.share[3]);
    return nearest;
}

std::vector<Touch> touchesWithin(std::span<const Vec3> at, std::span<const std::array<uint32_t, 3>> faces, std::span<const std::array<uint32_t, 2>> sides,
                                 const InPattern& pattern, std::span<const char> leftOut, double reach) {
    std::vector<Touch> touches;
    if (faces.empty() || sides.empty() || reach <= 0.0) return touches;
    // Cells as large as a typical side, or as the reach if that is more: a part lies in a few cells.
    double all = 0.0;
    for (const std::array<uint32_t, 2>& side : sides) all += length(at[side[1]] - at[side[0]]);
    const double cell = std::max(reach, all / static_cast<double>(sides.size()));
    const Vec3 further{reach, reach, reach};
    // The searches are spread over the cores, a stretch of them at a time. Each stretch lists what it finds,
    // and the lists are joined in the stretches' order: the pairs come out in the same order however many
    // cores there are.
    const auto inStretches = [&](std::size_t searches, std::size_t things, const auto& search) {
        const std::size_t stretches = std::min<std::size_t>(2 * threadsToUse(), searches / 256 + 1);
        std::vector<std::vector<Touch>> found(stretches);
        spread(stretches, [&](std::size_t stretch) {
            std::vector<uint32_t> metBy(things, 0);  // of each thing, the last search that met it, plus one
            for (std::size_t n = searches * stretch / stretches; n < searches * (stretch + 1) / stretches; ++n) search(static_cast<uint32_t>(n), metBy, found[stretch]);
        });
        for (const std::vector<Touch>& some : found) touches.insert(touches.end(), some.begin(), some.end());
    };
    const auto nextDoor = [&](uint32_t a, uint32_t b) {
        if (a == b) return true;
        if (pattern.sheet[a] != pattern.sheet[b]) return false;
        const Vec2 apart = pattern.flat[a] - pattern.flat[b];
        return dot(apart, apart) < pattern.neighbours * pattern.neighbours;
    };
    const auto neighbours = [&](uint32_t a, uint32_t b) {
        if (nextDoor(a, b)) return true;
        if (pattern.sewnFirst.empty()) return false;
        for (uint32_t n = pattern.sewnFirst[a]; n < pattern.sewnFirst[a + 1]; ++n)
            if (nextDoor(pattern.sewnTo[n], b)) return true;
        for (uint32_t n = pattern.sewnFirst[b]; n < pattern.sewnFirst[b + 1]; ++n)
            if (nextDoor(a, pattern.sewnTo[n])) return true;
        return false;
    };

    // A particle with the triangles near it.
    std::vector<Box> boxes(faces.size());
    std::vector<char> skipped(faces.size());
    for (std::size_t f = 0; f < faces.size(); ++f) {
        const std::array<uint32_t, 3>& t = faces[f];
        skipped[f] = leftOut[t[0]] != 0 || leftOut[t[1]] != 0 || leftOut[t[2]] != 0 ? 1 : 0;
        boxes[f] = {lowest(lowest(at[t[0]], at[t[1]]), at[t[2]]), highest(highest(at[t[0]], at[t[1]]), at[t[2]])};
    }
    {
        const Cells cells(cell, boxes, skipped);
        inStretches(at.size(), faces.size(), [&](uint32_t p, std::vector<uint32_t>& metBy, std::vector<Touch>& found) {
            if (leftOut[p]) return;
            const Box here{at[p], at[p]};
            cells.around(at[p] - further, at[p] + further, [&](uint32_t f) {
                if (metBy[f] == p + 1) return;
                metBy[f] = p + 1;
                const std::array<uint32_t, 3>& t = faces[f];
                if (!near(here, boxes[f], reach) || neighbours(p, t[0]) || neighbours(p, t[1]) || neighbours(p, t[2])) return;
                const Touch touch{{p, t[0], t[1], t[2]}, false};
                if (nearestOf(touch, at).apart < reach) found.push_back(touch);
            });
        });
    }

    // A side with the sides near it, each pair once.
    boxes.resize(sides.size());
    skipped.resize(sides.size());
    for (std::size_t s = 0; s < sides.size(); ++s) {
        skipped[s] = leftOut[sides[s][0]] != 0 || leftOut[sides[s][1]] != 0 ? 1 : 0;
        boxes[s] = {lowest(at[sides[s][0]], at[sides[s][1]]), highest(at[sides[s][0]], at[sides[s][1]])};
    }
    const Cells cells(cell, boxes, skipped);
    inStretches(sides.size(), sides.size(), [&](uint32_t s, std::vector<uint32_t>& metBy, std::vector<Touch>& found) {
        if (skipped[s]) return;
        const std::array<uint32_t, 2>& one = sides[s];
        cells.around(boxes[s].low - further, boxes[s].high + further, [&](uint32_t o) {
            if (o <= s || metBy[o] == s + 1) return;
            metBy[o] = s + 1;
            const std::array<uint32_t, 2>& other = sides[o];
            if (!near(boxes[s], boxes[o], reach) || neighbours(one[0], other[0]) || neighbours(one[0], other[1]) || neighbours(one[1], other[0]) || neighbours(one[1], other[1]))
                return;
            const Touch touch{{one[0], one[1], other[0], other[1]}, true};
            if (nearestOf(touch, at).apart < reach) found.push_back(touch);
        });
    });
    return touches;
}

} // namespace twintailor::sim
