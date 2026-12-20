#include "Touching.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <utility>

#include <immintrin.h>

#include "../Spread.h"

namespace twintailor::sim::xpbd {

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

struct Box {
    Vec3 low, high;
};
constexpr Vec3 lowest(Vec3 a, Vec3 b) { return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; }
constexpr Vec3 highest(Vec3 a, Vec3 b) { return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; }

// What lies in each cell of a grid over all the things. A thing no larger than a cell lies in the cell of its lowest
// corner only, and a search looks one cell further that way; a larger one lies in every cell it reaches into, and
// a search meets it more than once. The cells of a row lie one after another in memory, and
// each thing in them beside its box in half precision, a little larger: a search reads a few rows from one end to the
// other, and looks further only at those that can be near.
class Cells {
public:
    void fill(double cell, std::span<const Box> boxes, std::span<const char> skipped) {
        Box all{{1e300, 1e300, 1e300}, {-1e300, -1e300, -1e300}};
        std::size_t things = 0;
        for (std::size_t i = 0; i < boxes.size(); ++i)
            if (!skipped[i] && isSomewhere(boxes[i])) {
                all = {lowest(all.low, boxes[i].low), highest(all.high, boxes[i].high)};
                ++things;
            }
        first_.assign(1, 0);
        across_ = {0, 0, 0};
        if (things == 0) return;
        inOrder_ = 1.0 / cell;
        // The grid is gone through as a whole each time it is filled: it has about a cell for each
        // thing, however far apart the cloth lies.
        const Vec3 size = all.high - all.low;
        const double most = static_cast<double>(things) + 64.0;
        while ((size.x / cell + 1.0) * (size.y / cell + 1.0) * (size.z / cell + 1.0) > most) cell *= 1.1;
        perCm_ = 1.0 / cell;
        start_ = all.low;
        for (std::size_t k = 0; k < 3; ++k) across_[k] = static_cast<std::int64_t>(along(size, k) * perCm_) + 1;
        lying_.clear();
        for (std::size_t i = 0; i < boxes.size(); ++i) {
            if (skipped[i] || !isSomewhere(boxes[i])) continue;
            const Vec3 extent = boxes[i].high - boxes[i].low;
            const bool small = std::max({extent.x, extent.y, extent.z}) * perCm_ <= 1.0;
            eachRow(boxes[i].low, small ? boxes[i].low : boxes[i].high, 0, [&](std::size_t from, std::size_t to) {
                for (std::size_t c = from; c < to; ++c) lying_.push_back({static_cast<uint32_t>(c), static_cast<uint32_t>(i)});
            });
        }
        first_.assign(static_cast<std::size_t>(across_[0] * across_[1] * across_[2]) + 1, 0);
        for (const Lying& one : lying_) ++first_[one.cell + 1];
        std::partial_sum(first_.begin(), first_.end(), first_.begin());
        things_.resize(lying_.size());
        next_.assign(first_.begin(), first_.end() - 1);
        for (const Lying& one : lying_) things_[next_[one.cell]++] = {under(boxes[one.what].low), one.what, over(boxes[one.what].high), 0};
    }
    // Everything in the cells that a box reaches into whose own box reaches into it too, or nearly.
    template <class Each> void around(Vec3 low, Vec3 high, const Each& each) const {
        if (first_.size() < 2 || !isSomewhere({low, high})) return;
        const std::array<float, 3> less = under(low), more = over(high);
        const __m128 lows = _mm_setr_ps(less[0], less[1], less[2], 0.0F), highs = _mm_setr_ps(more[0], more[1], more[2], 0.0F);
        eachRow(low, high, 1, [&](std::size_t from, std::size_t to) {
            for (const Thing *thing = things_.data() + first_[from], *end = things_.data() + first_[to]; thing != end; ++thing) {
                const __m128 meets = _mm_and_ps(_mm_cmple_ps(_mm_loadu_ps(thing->low.data()), highs), _mm_cmpge_ps(_mm_loadu_ps(thing->high.data()), lows));
                if ((_mm_movemask_ps(meets) & 7) == 7) each(thing->what);
            }
        });
    }

    // Where a thing comes in the order a search lists what it finds: by the first cell that both reach into.
    std::array<double, 4> turnOf(Vec3 low, const Box& box, uint32_t what) const {
        std::array<double, 4> turn{0.0, 0.0, 0.0, static_cast<double>(what)};
        for (std::size_t k = 0; k < 3; ++k) turn[k] = std::floor(std::max(along(low, k), along(box.low, k)) * inOrder_);
        return turn;
    }

private:
    struct Lying {
        uint32_t cell, what;
    };
    // Two lots of four numbers, each read at once; the fourth of each is not compared.
    struct Thing {
        std::array<float, 3> low;
        uint32_t what;
        std::array<float, 3> high;
        uint32_t unused;
    };
    static double along(Vec3 v, std::size_t k) { return k == 0 ? v.x : k == 1 ? v.y : v.z; }
    static bool isSomewhere(const Box& box) { return std::isfinite(dot(box.low, box.low)) && std::isfinite(dot(box.high, box.high)); }
    // The nearest number of half precision, and one further: never above, or below, the number itself.
    static float under(double x) { return static_cast<float>(x) - std::abs(static_cast<float>(x)) * 2e-7F - 1e-30F; }
    static float over(double x) { return static_cast<float>(x) + std::abs(static_cast<float>(x)) * 2e-7F + 1e-30F; }
    static std::array<float, 3> under(Vec3 v) { return {under(v.x), under(v.y), under(v.z)}; }
    static std::array<float, 3> over(Vec3 v) { return {over(v.x), over(v.y), over(v.z)}; }
    // The cells a box reaches into, and so many before them, a row at a time: from one to before another.
    template <class Each> void eachRow(Vec3 low, Vec3 high, std::int64_t before, const Each& each) const {
        std::array<std::int64_t, 3> from{}, to{};
        for (std::size_t k = 0; k < 3; ++k) {
            // Counted from the grid's corner, so that cutting off what is behind the point rounds down.
            const double end = (along(high, k) - along(start_, k)) * perCm_, last = static_cast<double>(across_[k]);
            if (end < 0.0) return;
            from[k] = std::max<std::int64_t>(static_cast<std::int64_t>(std::clamp((along(low, k) - along(start_, k)) * perCm_, 0.0, last)) - before, 0);
            to[k] = std::min(static_cast<std::int64_t>(std::min(end, last)), across_[k] - 1);
        }
        for (std::int64_t x = from[0]; x <= to[0]; ++x)
            for (std::int64_t y = from[1]; y <= to[1]; ++y) {
                const std::int64_t row = (x * across_[1] + y) * across_[2];
                each(static_cast<std::size_t>(row + from[2]), static_cast<std::size_t>(row + to[2]) + 1);
            }
    }
    double perCm_ = 1.0, inOrder_ = 1.0;  // one over the size of a cell, and of those the order goes by
    Vec3 start_{};
    std::array<std::int64_t, 3> across_{};
    std::vector<uint32_t> first_, next_;
    std::vector<Lying> lying_;
    std::vector<Thing> things_;
};

// What a search needs besides what it is asked, kept for the next: cloth that falls is searched several times a step,
// and a search took megabytes anew each time.
struct Kept {
    // Of one stretch of the searches: of each thing the last search that met it, counted over all it has made.
    struct Stretch {
        std::vector<uint32_t> metBy;
        uint32_t searches = 0;
        std::vector<Touch> found;
    };
    std::vector<Stretch> stretches;
    std::vector<Box> boxes;
    std::vector<char> skipped;
    Cells cells;
    std::vector<Touch> touches;
};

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

const std::vector<Touch>& touchesWithin(std::span<const Vec3> at, std::span<const std::array<uint32_t, 3>> faces, std::span<const std::array<uint32_t, 2>> sides,
                                 const InPattern& pattern, std::span<const char> leftOut, double reach) {
    thread_local Kept kept;
    Kept& mine = kept;  // the same for the workers, who have one of their own
    std::vector<Touch>& touches = mine.touches;
    touches.clear();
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
        if (mine.stretches.size() < stretches) mine.stretches.resize(stretches);
        spread(stretches, [&](std::size_t which) {
            Kept::Stretch& stretch = mine.stretches[which];
            const std::size_t from = searches * which / stretches, to = searches * (which + 1) / stretches;
            if (stretch.metBy.size() < things || stretch.searches > std::numeric_limits<uint32_t>::max() - (to - from) - 1) {
                stretch.metBy.assign(std::max(things, stretch.metBy.size()), 0);
                stretch.searches = 0;
            }
            stretch.found.clear();
            for (std::size_t n = from; n < to; ++n) {
                const uint32_t now = ++stretch.searches;
                const auto metBefore = [&](uint32_t thing) { return std::exchange(stretch.metBy[thing], now) == now; };
                const std::size_t before = stretch.found.size();
                const Vec3 low = search(static_cast<uint32_t>(n), metBefore, stretch.found);
                if (stretch.found.size() - before > 1)
                    std::ranges::sort(stretch.found.begin() + static_cast<std::ptrdiff_t>(before), stretch.found.end(), {},
                                      [&](const Touch& touch) { return mine.cells.turnOf(low, mine.boxes[touch.which[1]], touch.which[1]); });
            }
        });
        for (std::size_t which = 0; which < stretches; ++which) touches.insert(touches.end(), mine.stretches[which].found.begin(), mine.stretches[which].found.end());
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
    std::vector<Box>& boxes = mine.boxes;
    std::vector<char>& skipped = mine.skipped;
    Cells& cells = mine.cells;
    boxes.resize(faces.size());
    skipped.resize(faces.size());
    for (std::size_t f = 0; f < faces.size(); ++f) {
        const std::array<uint32_t, 3>& t = faces[f];
        skipped[f] = leftOut[t[0]] != 0 || leftOut[t[1]] != 0 || leftOut[t[2]] != 0 ? 1 : 0;
        boxes[f] = {lowest(lowest(at[t[0]], at[t[1]]), at[t[2]]), highest(highest(at[t[0]], at[t[1]]), at[t[2]])};
    }
    cells.fill(cell, boxes, skipped);
    inStretches(at.size(), faces.size(), [&](uint32_t p, const auto& metBefore, std::vector<Touch>& found) {
        const Vec3 low = at[p] - further;
        if (leftOut[p]) return low;
        cells.around(low, at[p] + further, [&](uint32_t f) {
            if (metBefore(f)) return;
            const std::array<uint32_t, 3>& t = faces[f];
            if (neighbours(p, t[0]) || neighbours(p, t[1]) || neighbours(p, t[2])) return;
            const Touch touch{{p, t[0], t[1], t[2]}, false, {p, f}};
            if (nearestOf(touch, at).apart < reach) found.push_back(touch);
        });
        return low;
    });

    // A side with the sides near it, each pair once.
    boxes.resize(sides.size());
    skipped.resize(sides.size());
    for (std::size_t s = 0; s < sides.size(); ++s) {
        skipped[s] = leftOut[sides[s][0]] != 0 || leftOut[sides[s][1]] != 0 ? 1 : 0;
        boxes[s] = {lowest(at[sides[s][0]], at[sides[s][1]]), highest(at[sides[s][0]], at[sides[s][1]])};
    }
    cells.fill(cell, boxes, skipped);
    inStretches(sides.size(), sides.size(), [&](uint32_t s, const auto& metBefore, std::vector<Touch>& found) {
        const Vec3 low = boxes[s].low - further;
        if (skipped[s]) return low;
        const std::array<uint32_t, 2>& one = sides[s];
        cells.around(low, boxes[s].high + further, [&](uint32_t o) {
            if (o <= s || metBefore(o)) return;
            const std::array<uint32_t, 2>& other = sides[o];
            if (neighbours(one[0], other[0]) || neighbours(one[0], other[1]) || neighbours(one[1], other[0]) || neighbours(one[1], other[1]))
                return;
            const Touch touch{{one[0], one[1], other[0], other[1]}, true, {s, o}};
            if (nearestOf(touch, at).apart < reach) found.push_back(touch);
        });
        return low;
    });
    return touches;
}

} // namespace twintailor::sim::xpbd
