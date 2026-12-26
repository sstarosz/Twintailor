#include "Touching.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <iterator>
#include <limits>
#include <numeric>
#include <utility>

#include <emmintrin.h>

#include "Spread.h"

namespace twintailor::sim::xpbd {

namespace {

// Whether the way from `a` to `b` goes over the one from `c` to `d`.
bool crosses(Vec2 a, Vec2 b, Vec2 c, Vec2 d) {
    const auto side = [](Vec2 from, Vec2 to, Vec2 of) { return (to.x - from.x) * (of.y - from.y) - (to.y - from.y) * (of.x - from.x); };
    return side(c, d, a) * side(c, d, b) <= 0.0 && side(a, b, c) * side(a, b, d) <= 0.0;
}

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

// Whether the two are surely `far` apart or more: they are along the way from the middle of one to the middle of the other.
// Most of what the boxes let through is, and nearestOf() costs several times as much.
constexpr double rounding = 1e-6;  // cm

bool surelyApart(const Touch& touch, std::span<const Vec3> at, double far) {
    const Vec3 a = at[touch.who[0]], b = at[touch.who[1]], c = at[touch.who[2]], d = at[touch.who[3]];
    constexpr double third = 1.0 / 3.0, andRounding = 1.0 + 1e-9;
    double gap = 0.0, squared = 0.0;
    if (touch.sides) {
        const Vec3 way = (a + b - c - d) * 0.5;
        squared = dot(way, way);
        gap = std::min(dot(a, way), dot(b, way)) - std::max(dot(c, way), dot(d, way));
    } else {
        const Vec3 way = a - (b + c + d) * third;
        squared = dot(way, way);
        gap = dot(a, way) - std::max({dot(b, way), dot(c, way), dot(d, way)});
    }
    return gap > 0.0 && gap * gap > far * far * squared * andRounding;
}

struct Box {
    Vec3 low, high;
};
constexpr Vec3 lowest(Vec3 a, Vec3 b) { return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; }
constexpr Vec3 highest(Vec3 a, Vec3 b) { return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; }

// The nearest number of half precision, and one further: never above, or below, the number itself.
float under(double x) { return static_cast<float>(x) - std::abs(static_cast<float>(x)) * 2e-7F - 1e-30F; }
float over(double x) { return static_cast<float>(x) + std::abs(static_cast<float>(x)) * 2e-7F + 1e-30F; }

constexpr uint32_t none = 0xffffffff;

// Calls work(from, to, stretch) for stretches of the things 0 ... count - 1, spread over the cores.
// Short ones: where cloth is crumpled one thing has many times as much near it as another, and the cores that got the
// others would wait.
std::size_t stretchesOf(std::size_t count) { return std::min<std::size_t>(12 * threadsToUse(), count / 8 + 1); }
template <class Work> void inStretches(std::size_t count, const Work& work) {
    const std::size_t stretches = stretchesOf(count);
    spread(stretches, [&](std::size_t which) { work(count * which / stretches, count * (which + 1) / stretches, which); }, WhenBusy::WorkAlone);
}

template <class Things> AtParticles cornersOf(std::size_t particles, const Things& things) {
    AtParticles made;
    made.first.assign(particles + 1, 0);
    for (const auto& corners : things)
        for (const uint32_t i : corners) ++made.first[i + 1];
    std::partial_sum(made.first.begin(), made.first.end(), made.first.begin());
    made.all.resize(made.first.back());
    std::vector<uint32_t> next(made.first.begin(), made.first.end() - 1);
    for (uint32_t which = 0; which < things.size(); ++which)
        for (const uint32_t i : things[which]) made.all[next[i]++] = which;
    return made;
}

} // namespace

AtParticles AtParticles::of(std::size_t particles, std::span<const std::array<uint32_t, 3>> triangles) { return cornersOf(particles, triangles); }
AtParticles AtParticles::of(std::size_t particles, std::span<const std::array<uint32_t, 2>> sides) { return cornersOf(particles, sides); }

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

// Which of the eight a box reaches into, a bit for each.
inline uint32_t Nearby::Eight::met(const std::array<float, 3>& from, const std::array<float, 3>& to) const {
    __m128 one = _mm_castsi128_ps(_mm_set1_epi32(-1)), other = one;
    for (std::size_t k = 0; k < 3; ++k) {
        const __m128 least = _mm_set1_ps(from[k]), most = _mm_set1_ps(to[k]);
        one = _mm_and_ps(one, _mm_and_ps(_mm_cmple_ps(_mm_loadu_ps(low[k].data()), most), _mm_cmpge_ps(_mm_loadu_ps(high[k].data()), least)));
        other = _mm_and_ps(other, _mm_and_ps(_mm_cmple_ps(_mm_loadu_ps(low[k].data() + 4), most), _mm_cmpge_ps(_mm_loadu_ps(high[k].data() + 4), least)));
    }
    return static_cast<uint32_t>(_mm_movemask_ps(one) | (_mm_movemask_ps(other) << 4));
}

// Boxes round things, in groups of eight that are compared at once; round each group a box too, those again in
// groups of eight, and so on up to one group. Which things are in a group is settled once, by where they lie in the
// pattern: cloth that is together there stays together however it hangs, and only the boxes are new in each search.
void Nearby::Groups::gather(std::span<const Vec3> middles) {
    things.resize(middles.size());
    std::ranges::iota(things, uint32_t{0});
    const auto part = [&](const auto& again, std::size_t from, std::size_t to) -> void {
        if (to - from <= 8) return;
        Box all{middles[things[from]], middles[things[from]]};
        for (std::size_t i = from; i < to; ++i) all = {lowest(all.low, middles[things[i]]), highest(all.high, middles[things[i]])};
        const Vec3 size = all.high - all.low;
        std::size_t whole = 8;  // full groups on the left, of whatever size makes up this one
        while (whole * 8 < to - from) whole *= 8;
        const std::size_t half = from + std::max<std::size_t>((to - from) / 2 / whole, 1) * whole;
        double Vec3::*const along = size.z >= size.x && size.z >= size.y ? &Vec3::z : size.x >= size.y ? &Vec3::x : &Vec3::y;
        const auto at = [&](std::size_t i) { return things.begin() + static_cast<std::ptrdiff_t>(i); };
        std::ranges::nth_element(at(from), at(half), at(to), {}, [&](uint32_t thing) { return std::pair{middles[thing].*along, thing}; });
        again(again, from, half);
        again(again, half, to);
    };
    part(part, 0, things.size());
    levels.assign(1, 0);
    std::size_t groups = (things.size() + 7) / 8;
    things.resize(groups * 8, none);
    while (true) {
        levels.push_back(levels.back() + static_cast<uint32_t>(groups));
        if (groups <= 1) break;
        groups = (groups + 7) / 8;
    }
    boxes.resize(levels.back());
    placeOf.resize(middles.size());
    for (uint32_t place = 0; place < things.size(); ++place)
        if (things[place] != none) placeOf[things[place]] = place;
}

template <class BoxOf> void Nearby::Groups::enclose(const BoxOf& boxOf) {
    constexpr float far = std::numeric_limits<float>::infinity();
    constexpr Eight nothing{{{{far, far, far, far, far, far, far, far}, {far, far, far, far, far, far, far, far}, {far, far, far, far, far, far, far, far}}},
                            {{{-far, -far, -far, -far, -far, -far, -far, -far}, {-far, -far, -far, -far, -far, -far, -far, -far}, {-far, -far, -far, -far, -far, -far, -far, -far}}}};
    inStretches(size(), [&](std::size_t from, std::size_t to, std::size_t) {
        for (std::size_t group = from; group < to; ++group) {
            boxes[group] = nothing;
            for (std::size_t i = 0; i < 8; ++i) {
                const uint32_t thing = things[8 * group + i];
                if (thing == none) break;
                const Box box = boxOf(thing);
                if (!std::isfinite(dot(box.low, box.low)) || !std::isfinite(dot(box.high, box.high))) continue;
                boxes[group].low[0][i] = under(box.low.x), boxes[group].low[1][i] = under(box.low.y), boxes[group].low[2][i] = under(box.low.z);
                boxes[group].high[0][i] = over(box.high.x), boxes[group].high[1][i] = over(box.high.y), boxes[group].high[2][i] = over(box.high.z);
            }
        }
    });
    for (std::size_t level = 1; level + 1 < levels.size(); ++level)
        for (uint32_t group = levels[level]; group < levels[level + 1]; ++group) {
            boxes[group] = nothing;
            const uint32_t first = levels[level - 1] + 8 * (group - levels[level]);
            for (uint32_t i = 0; i < 8 && first + i < levels[level]; ++i)
                for (std::size_t k = 0; k < 3; ++k) {
                    boxes[group].low[k][i] = std::ranges::min(boxes[first + i].low[k]);
                    boxes[group].high[k][i] = std::ranges::max(boxes[first + i].high[k]);
                }
        }
}

// Every group from `first` on that a box reaches into, in their order.
template <class Each> void Nearby::Groups::eachMet(const std::array<float, 3>& from, const std::array<float, 3>& to, uint32_t first, const Each& each) const {
    const auto down = [&](const auto& again, std::size_t level, uint32_t group) -> void {
        if (level == 0) return each(group);
        for (uint32_t met = boxes[levels[level] + group].met(from, to); met != 0; met &= met - 1) {
            const uint32_t under = 8 * group + static_cast<uint32_t>(std::countr_zero(met));
            if (((under + 1) << (3 * (level - 1))) > first) again(again, level - 1, under);
        }
    };
    if (!boxes.empty()) down(down, levels.size() - 2, 0);
}

Nearby::Nearby(std::vector<std::array<uint32_t, 3>> faces, std::vector<std::array<uint32_t, 2>> sides, const InPattern& pattern, std::span<const char> leftOut, std::span<const char> frozen,
               const std::atomic<bool>* stop)
    : faces_(std::move(faces)), sides_(std::move(sides)), leftOut_(leftOut.begin(), leftOut.end()) {
    if (std::ranges::contains(frozen, char{1})) frozen_.assign(frozen.begin(), frozen.end());
    const std::size_t count = pattern.flat.size();
    touches_.reserve(pairsOfEach * count);
    const auto spot = [&](uint32_t i) { return Vec3{pattern.flat[i].x, pattern.flat[i].y, 1e4 * pattern.sheet[i]}; };  // sheet by sheet
    const auto middles = [&](const auto& things) {
        std::vector<Vec3> made;
        made.reserve(things.size());
        for (const auto& corners : things) {
            Vec3 all{};
            for (const uint32_t i : corners) all = all + spot(i);
            made.push_back(all * (1.0 / static_cast<double>(corners.size())));
        }
        return made;
    };
    std::vector<std::array<uint32_t, 1>> particles(count);
    for (uint32_t i = 0; i < count; ++i) particles[i] = {i};
    byParticle_.gather(middles(particles));
    byFace_.gather(middles(faces_));
    bySide_.gather(middles(sides_));

    if (stop && *stop) return;
    // The particles next to each in the mesh: those near it in its sheet's pattern, and those of what it is sewn to.
    std::vector<std::vector<uint32_t>> nextTo(count), sewnNear(count);  // and the particle itself with what is next to it by a seam
    std::vector<uint32_t> across(count);
    std::ranges::iota(across, uint32_t{0});
    std::ranges::sort(across, {}, [&](uint32_t i) { return std::pair{pattern.sheet[i], pattern.flat[i].x}; });
    for (std::size_t n = 0; n < count; ++n) {
        const uint32_t a = across[n];
        if (stop && *stop) return;
        nextTo[a].push_back(a), sewnNear[a].push_back(a);
        for (std::size_t m = n + 1; m < count; ++m) {
            const uint32_t b = across[m];
            const Vec2 apart = pattern.flat[b] - pattern.flat[a];
            if (pattern.sheet[a] != pattern.sheet[b] || apart.x >= pattern.neighbours) break;
            if (dot(apart, apart) >= pattern.neighbours * pattern.neighbours) continue;
            nextTo[a].push_back(b);
            nextTo[b].push_back(a);
        }
    }
    const auto sewnTo = [&](uint32_t i) { return pattern.sewnTo.subspan(pattern.sewnFirst[i], pattern.sewnFirst[i + 1] - pattern.sewnFirst[i]); };
    if (!pattern.sewnFirst.empty()) {
        const auto areLayers = [&](uint32_t a, uint32_t b) { return !pattern.atEdge.empty() && pattern.sheet[a] == pattern.sheet[b] && (pattern.atEdge[a] == 0 || pattern.atEdge[b] == 0); };
        bySeam_.resize(count);
        for (uint32_t i = 0; i < count; ++i) {
            for (const uint32_t other : sewnTo(i)) {
                bySeam_[i].push_back(other);
                if (!areLayers(i, other)) bySeam_[i].insert(bySeam_[i].end(), nextTo[other].begin(), nextTo[other].end());
            }
            for (const uint32_t other : nextTo[i])
                for (const uint32_t sewn : sewnTo(other))
                    if (!areLayers(other, sewn)) bySeam_[i].push_back(sewn);
            std::ranges::sort(bySeam_[i]);
            bySeam_[i].erase(std::ranges::unique(bySeam_[i]).begin(), bySeam_[i].end());
        }
        for (uint32_t i = 0; i < count; ++i) sewnNear[i].insert(sewnNear[i].end(), bySeam_[i].begin(), bySeam_[i].end());
    }
    // The layers each particle is in.
    std::vector<std::vector<uint32_t>> layersAt(pattern.layer.empty() ? 0 : count);
    for (std::size_t f = 0; f < pattern.layer.size(); ++f)
        for (const uint32_t i : faces_[f])
            if (!std::ranges::contains(layersAt[i], pattern.layer[f])) layersAt[i].push_back(pattern.layer[f]);
    const auto inOneLayer = [&](const auto& one, const auto& other) {
        if (layersAt.empty()) return true;
        return std::ranges::any_of(layersAt[one[0]], [&](uint32_t layer) {
            const auto in = [&](uint32_t i) { return std::ranges::contains(layersAt[i], layer); };
            return std::ranges::all_of(one, in) && std::ranges::all_of(other, in);
        });
    };
    const auto passBy = [&](const Groups& asking, const auto& askingCorners, const Groups& asked, const auto& askedCorners) {
        std::vector<std::vector<uint32_t>> places(count);  // of each particle, where what it is a corner of stands in `asked`
        for (uint32_t place = 0; place < asked.things.size(); ++place)
            if (asked.things[place] != none)
                for (const uint32_t i : askedCorners[asked.things[place]]) places[i].push_back(place);
        std::vector<std::vector<Passed>> made(asking.things.size());
        inStretches(asking.things.size(), [&](std::size_t from, std::size_t to, std::size_t) {
            std::vector<uint32_t> near;
            for (std::size_t n = from; n < to; ++n) {
                if (stop && *stop) return;
                if (asking.things[n] == none) continue;
                near.clear();
                for (const uint32_t corner : askingCorners[asking.things[n]])
                    for (const uint32_t other : sewnNear[corner]) near.insert(near.end(), places[other].begin(), places[other].end());
                for (const uint32_t corner : askingCorners[asking.things[n]])
                    for (const uint32_t other : nextTo[corner])
                        for (const uint32_t place : places[other])
                            if (inOneLayer(askingCorners[asking.things[n]], askedCorners[asked.things[place]])) near.push_back(place);
                std::ranges::sort(near);
                for (const uint32_t place : near) {
                    if (made[n].empty() || made[n].back().group != place / 8) made[n].push_back({place / 8, 0});
                    made[n].back().which |= 1U << (place % 8);
                }
            }
        });
        return PassedBy::of(made);
    };
    facesPassedBy_ = passBy(byParticle_, particles, byFace_, faces_);
    particlesPassedBy_ = passBy(byFace_, faces_, byParticle_, particles);
    sidesPassedBy_ = passBy(bySide_, sides_, bySide_, sides_);
    if (stop && *stop) return;
    findSidesOfFaces(stop);
    facesAt_ = AtParticles::of(count, faces_);
    sidesAt_ = AtParticles::of(count, sides_);

    if (stop && *stop) return;
    const auto laidFlat = [&](const auto& corners) {
        Vec2 all{};
        for (const uint32_t i : corners) all = all + pattern.flat[i];
        return all;
    };
    // Of each particle, the sides of seams it is near: twice their number, and one more on their other side.
    std::vector<std::vector<uint32_t>> seamsNear(count);
    for (uint32_t k = 0; k < pattern.seams.size(); ++k) {
        const SewnSides& seam = pattern.seams[k];
        const auto frame = [&](const std::array<uint32_t, 2>& ends, uint32_t far) {
            const Vec2 along = normalized(pattern.flat[ends[1]] - pattern.flat[ends[0]]), left{-along.y, along.x};
            return std::pair{along, dot(pattern.flat[far] - pattern.flat[ends[0]], left) > 0.0 ? left : left * -1.0};
        };
        const auto [along, in] = frame(seam.ends, seam.far);
        const auto [otherAlong, otherIn] = frame(seam.otherEnds, seam.otherFar);
        const auto turned = [&](Vec2 by) { return along * dot(by, otherAlong) - in * dot(by, otherIn); };
        const Vec2 from = (pattern.flat[seam.otherEnds[0]] + pattern.flat[seam.otherEnds[1]]) * 0.5, to = (pattern.flat[seam.ends[0]] + pattern.flat[seam.ends[1]]) * 0.5;
        beyond_.push_back({turned({1.0, 0.0}), turned({0.0, 1.0}), to - turned(from)});
        for (const auto& [ends, which] : {std::pair{seam.ends, 2 * k}, {seam.otherEnds, 2 * k + 1}})
            for (const uint32_t end : ends)
                for (const uint32_t i : nextTo[end])
                    if (!std::ranges::contains(seamsNear[i], which)) seamsNear[i].push_back(which);
    }
    const auto neighboursOf = [&](const auto& asking, const auto& asked, bool itself) {
        std::vector<std::vector<uint32_t>> cornerOf(count);  // of each particle
        for (uint32_t k = 0; k < asked.size(); ++k)
            for (const uint32_t i : asked[k]) cornerOf[i].push_back(k);
        std::vector<std::vector<Neighbour>> made(asking.size());
        inStretches(asking.size(), [&](std::size_t from, std::size_t to, std::size_t) {
            std::vector<uint32_t> near, passed, left, seams;
            std::vector<std::array<Vec2, 2>> creases;  // near what asks
            const auto gather = [&](const std::vector<std::vector<uint32_t>>& next, std::size_t n, std::vector<uint32_t>& into) {
                into.clear();
                for (const uint32_t corner : asking[n])
                    for (const uint32_t other : next[corner]) into.insert(into.end(), cornerOf[other].begin(), cornerOf[other].end());
                std::ranges::sort(into);
                into.erase(std::ranges::unique(into).begin(), into.end());
            };
            for (std::size_t n = from; n < to; ++n) {
                if (stop && *stop) return;
                gather(nextTo, n, near), gather(sewnNear, n, passed);
                left.clear();
                seams.clear();
                for (const uint32_t corner : asking[n]) seams.insert(seams.end(), seamsNear[corner].begin(), seamsNear[corner].end());
                if (!seams.empty())
                    for (const uint32_t other : passed) {
                        if (itself && other <= n) continue;
                        if (std::ranges::any_of(asked[other], [&](uint32_t i) { return std::ranges::any_of(asking[n], [&](uint32_t corner) { return i == corner || std::ranges::contains(sewnTo(corner), i); }); })) continue;
                        Neighbour nearest{other, Touch::noSeam, std::numeric_limits<float>::infinity()};
                        for (const uint32_t which : seams) {
                            if (std::ranges::none_of(asked[other], [&](uint32_t i) { return std::ranges::contains(seamsNear[i], which ^ 1U); })) continue;
                            const auto middleOf = [&](const auto& corners, bool beyond) {
                                Vec2 all{};
                                for (const uint32_t i : corners) all = all + (beyond ? beyond_[which / 2].at(pattern.flat[i]) : pattern.flat[i]);
                                return all * (static_cast<double>(asked.front().size()) / static_cast<double>(corners.size()));
                            };
                            const Vec2 way = middleOf(asked[other], which % 2 == 0) - middleOf(asking[n], which % 2 == 1);
                            if (const auto flat = static_cast<float>(dot(way, way)); flat < nearest.flat) nearest = {other, which, flat};
                        }
                        if (nearest.seam != Touch::noSeam) made[n].push_back(nearest);
                    }
                std::ranges::set_difference(near, passed, std::back_inserter(left));
                const Vec2 middle = laidFlat(asking[n]) * (static_cast<double>(asked.front().size()) / static_cast<double>(asking[n].size()));
                const double corners = static_cast<double>(asked.front().size()), reach = 4.0 * pattern.neighbours;
                const Vec2 here = middle * (1.0 / corners);
                creases.clear();
                for (const auto& [a, b] : pattern.creased)
                    if (const Vec2 off = pattern.flat[a] - here; pattern.sheet[a] == pattern.sheet[asking[n].front()] && dot(off, off) < reach * reach) creases.push_back({pattern.flat[a], pattern.flat[b]});
                for (const uint32_t other : left) {
                    if ((itself && other <= n) || !inOneLayer(asking[n], asked[other])) continue;  // beside a crease the search lists it like any other cloth
                    const Vec2 there = laidFlat(asked[other]), way = there - middle;
                    if (std::ranges::none_of(creases, [&](const std::array<Vec2, 2>& crease) { return crosses(here, there * (1.0 / corners), crease[0], crease[1]); }))
                        made[n].push_back({other, Touch::noSeam, static_cast<float>(dot(way, way))});
                }
            }
        });
        Neighbours all;
        for (const std::vector<Neighbour>& one : made) {
            all.first.push_back(static_cast<uint32_t>(all.all.size()));
            all.all.insert(all.all.end(), one.begin(), one.end());
        }
        all.first.push_back(static_cast<uint32_t>(all.all.size()));
        return all;
    };
    if (!pattern.foldedNeighbours || faces_.empty() || sides_.empty()) return;
    neighbourFaces_ = neighboursOf(particles, faces_, false);
    neighbourSides_ = neighboursOf(sides_, sides_, true);
}

std::array<Vec3, 4> Nearby::laidFlat(const Touch& touch, std::span<const Vec3> flat) const {
    std::array<Vec3, 4> laid{};
    for (std::size_t k = 0; k < 4; ++k) {
        laid[k] = flat[touch.who[k]];
        const bool second = k >= (touch.sides ? 2U : 1U);
        if (touch.seam == Touch::noSeam || second != (touch.seam % 2 == 0)) continue;
        const Vec2 at = beyond_[touch.seam / 2].at({laid[k].x, laid[k].y});
        laid[k] = {at.x, at.y, 0.0};
    }
    return laid;
}

// The triangles that a side can go through without a pair of sides to tell of it are passed by.
void Nearby::findSidesOfFaces(const std::atomic<bool>* stop) {
    std::vector<uint32_t> inOrder(sides_.size());
    std::ranges::iota(inOrder, uint32_t{0});
    const auto ends = [&](uint32_t side) { return std::pair{std::min(sides_[side][0], sides_[side][1]), std::max(sides_[side][0], sides_[side][1])}; };
    std::ranges::sort(inOrder, {}, ends);
    std::vector<std::vector<uint32_t>> facesOf(sides_.size());
    sidesOfFace_.assign(faces_.size(), {none, none, none});
    for (uint32_t f = 0; f < faces_.size(); ++f)
        for (std::size_t k = 0; k < 3; ++k) {
            const uint32_t a = faces_[f][k], b = faces_[f][(k + 1) % 3];
            const std::pair wanted{std::min(a, b), std::max(a, b)};
            const auto found = std::ranges::lower_bound(inOrder, wanted, {}, ends);
            if (found == inOrder.end() || ends(*found) != wanted) continue;
            sidesOfFace_[f][k] = *found;
            facesOf[*found].push_back(f);
        }
    std::vector<std::vector<Passed>> made(bySide_.things.size());
    inStretches(made.size(), [&](std::size_t from, std::size_t to, std::size_t) {
        std::vector<uint32_t> places;
        for (std::size_t n = from; n < to; ++n) {
            if (stop && *stop) return;
            places.clear();
            for (uint32_t p = sidesPassedBy_.first[n]; p < sidesPassedBy_.first[n + 1]; ++p)
                for (uint32_t which = sidesPassedBy_.passed[p].which; which != 0; which &= which - 1)
                    for (const uint32_t face : facesOf[bySide_.things[8 * sidesPassedBy_.passed[p].group + static_cast<uint32_t>(std::countr_zero(which))]]) places.push_back(byFace_.placeOf[face]);
            std::ranges::sort(places);
            for (std::size_t i = 0; i + 2 < places.size(); ++i) {
                if (places[i] != places[i + 2]) continue;
                if (made[n].empty() || made[n].back().group != places[i] / 8) made[n].push_back({places[i] / 8, 0});
                made[n].back().which |= 1U << (places[i] % 8);
            }
        }
    });
    facesPassedBySide_ = PassedBy::of(made);
}

void Nearby::useListsOf(Nearby& before) {
    std::swap(found_, before.found_), std::swap(touches_, before.touches_), std::swap(next_, before.next_), std::swap(blockEnds_, before.blockEnds_);
    std::swap(middleOfFace_, before.middleOfFace_), std::swap(middleOfSide_, before.middleOfSide_);
    std::swap(piercing_, before.piercing_), std::swap(movedPiercing_, before.movedPiercing_), std::swap(far_, before.far_), std::swap(farTouches_, before.farTouches_);
    piercing_.ready(0, 0);
    touches_.clear();
}

Nearby::PassedBy Nearby::PassedBy::of(const std::vector<std::vector<Passed>>& made) {
    PassedBy all;
    for (const std::vector<Passed>& one : made) {
        all.first.push_back(static_cast<uint32_t>(all.passed.size()));
        all.passed.insert(all.passed.end(), one.begin(), one.end());
    }
    all.first.push_back(static_cast<uint32_t>(all.passed.size()));
    return all;
}

// Each thing of `asking` with the things of `asked` whose boxes are within reach, but those it passes by. With
// itself, each pair once.
template <class Found, class Each> void Nearby::eachPair(const Groups& asking, const Groups& asked, const PassedBy& passedBy, float reach, Finds<Found>& into, const Each& each) {
    const bool itself = &asking == &asked;
    inStretches(asking.size(), [&](std::size_t from, std::size_t to, std::size_t stretch) {
        typename Finds<Found>::Into found(into, stretch);
        for (auto group = static_cast<uint32_t>(from); group < to; ++group) {
            const Eight& eight = asking.boxes[group];
            struct Asking {
                uint32_t place = 0;
                const Passed* passed = nullptr;
                std::array<float, 3> low{}, high{};
            };
            std::array<Asking, 8> ones;
            std::size_t many = 0;
            constexpr float far = std::numeric_limits<float>::infinity();
            std::array<float, 3> low{far, far, far}, high{-far, -far, -far};
            for (uint32_t i = 0; i < 8; ++i) {
                if (!(eight.low[0][i] <= eight.high[0][i])) continue;
                Asking& one = ones[many++];
                one.place = 8 * group + i;
                one.passed = passedBy.passed.data() + passedBy.first[one.place];
                for (std::size_t k = 0; k < 3; ++k) {
                    one.low[k] = under(static_cast<double>(eight.low[k][i]) - reach), one.high[k] = over(static_cast<double>(eight.high[k][i]) + reach);
                    low[k] = std::min(low[k], one.low[k]), high[k] = std::max(high[k], one.high[k]);
                }
            }
            if (many == 0) continue;
            asked.eachMet(low, high, itself ? group : 0, [&](uint32_t other) {
                for (std::size_t n = 0; n < many; ++n) {
                    Asking& one = ones[n];
                    uint32_t met = asked.boxes[other].met(one.low, one.high);
                    if (itself && other == group) met &= ~((2U << (one.place % 8)) - 1U);
                    if (met == 0) continue;
                    const Passed* const last = passedBy.passed.data() + passedBy.first[one.place + 1];
                    while (one.passed != last && one.passed->group < other) ++one.passed;
                    if (one.passed != last && one.passed->group == other) met &= ~one.passed->which;
                    for (; met != 0; met &= met - 1) each(asking.things[one.place], asked.things[8 * other + static_cast<uint32_t>(std::countr_zero(met))], found);
                }
            });
        }
    });
}

std::span<const Touch> Nearby::within(std::span<const Vec3> at, double reach) {
    enclose(at);
    find(at, reach);
    putInOrder();
    return touches_;
}

void Nearby::enclose(std::span<const Vec3> at, std::span<const double> further) {
    further_.assign(further.begin(), further.end());
    further_.resize(leftOut_.size(), 0.0);
    constexpr double nowhere = std::numeric_limits<double>::quiet_NaN();
    const auto boxRound = [&](const auto& corners) {
        Box box{at[corners[0]], at[corners[0]]};
        double furthest = 0.0;  // of its corners, for all of it: two whose boxes do not meet are then surely as far apart
        for (const uint32_t i : corners) {
            if (leftOut_[i] != 0) return Box{{nowhere, nowhere, nowhere}, {nowhere, nowhere, nowhere}};
            box = {lowest(box.low, at[i]), highest(box.high, at[i])};
            furthest = std::max(furthest, further_[i]);
        }
        const Vec3 round{furthest, furthest, furthest};
        return Box{box.low - round, box.high + round};
    };
    byParticle_.enclose([&](uint32_t i) { return boxRound(std::array{i}); });
    byFace_.enclose([&](uint32_t f) { return boxRound(faces_[f]); });
    bySide_.enclose([&](uint32_t s) { return boxRound(sides_[s]); });
}

bool Nearby::stillFor(const Touch& touch) const {
    return !frozen_.empty() && std::ranges::all_of(touch.who, [&](uint32_t i) { return frozen_[i] != 0; });
}

double Nearby::furtherBoth(const Touch& touch) const {
    const std::array<uint32_t, 4>& who = touch.who;
    const double ofFirst = touch.sides ? std::max(further_[who[0]], further_[who[1]]) : further_[who[0]];
    const double ofSecond = std::max({touch.sides ? 0.0 : further_[who[1]], further_[who[2]], further_[who[3]]});
    return ofFirst + ofSecond;
}

// Nearer than `reach` and as much further as each is looked for; and the boxes round their corners, each as wide as that corner is
// looked for, are within `reach`. That second rule leaves out a few that are near a slow corner of something with a fast one.
bool Nearby::isOfSearch(const Touch& touch, std::span<const Vec3> at) const {
    if (!(touch.apart < reach_ + furtherBoth(touch))) return false;
    if (touch.apart < reach_ - rounding) return true;
    const auto boxOf = [&](std::span<const uint32_t> corners) {
        std::array<std::array<float, 3>, 2> box{};
        Vec3 low = at[corners[0]], high = low;
        for (const uint32_t i : corners) {
            const Vec3 round{further_[i], further_[i], further_[i]};
            low = lowest(low, at[i] - round), high = highest(high, at[i] + round);
        }
        box[0] = {under(low.x), under(low.y), under(low.z)}, box[1] = {over(high.x), over(high.y), over(high.z)};
        return box;
    };
    const std::span<const uint32_t> who = touch.who;
    const std::size_t second = touch.sides ? 2 : 1;
    std::array<std::array<float, 3>, 2> asks = boxOf(who.first(second)), other = boxOf(who.subspan(second));
    if (touch.sides && bySide_.placeOf[touch.which[0]] > bySide_.placeOf[touch.which[1]]) std::swap(asks, other);
    const float reach = over(reach_);
    for (std::size_t k = 0; k < 3; ++k)
        if (under(static_cast<double>(asks[0][k]) - reach) > other[1][k] || other[0][k] > over(static_cast<double>(asks[1][k]) + reach)) return false;
    return true;
}

void Nearby::setCell(Touch& touch, std::span<const Vec3> at) const {
    const std::array<uint32_t, 4>& who = touch.who;
    const Vec3 one = (touch.sides ? lowest(at[who[0]], at[who[1]]) : at[who[0]]) - Vec3{reach_, reach_, reach_};
    const Vec3 other = touch.sides ? lowest(at[who[2]], at[who[3]]) : lowest(lowest(at[who[1]], at[who[2]]), at[who[3]]);
    const Vec3 corner = highest(one, other) * perCm_;
    constexpr double middle = 1 << 20;  // 21 bits for each of the three
    for (const double along : {corner.x, corner.y, corner.z})
        touch.cell = touch.cell << 21 | static_cast<std::uint64_t>(std::clamp(std::floor(along) + middle, 0.0, 2.0 * middle - 1.0));
}

void Nearby::find(std::span<const Vec3> at, double reach, double close, double piercing) {
    reach_ = reach, close_ = close;
    const std::size_t most = neighbourSides_.first.empty() ? std::max(byParticle_.size(), bySide_.size()) : std::max(leftOut_.size(), sides_.size());
    found_.ready(stretchesOf(most), pairsOfEach * leftOut_.size());
    piercing_.ready(stretchesOf(most), close < reach ? pairsOfEach * leftOut_.size() : 0);
    if (faces_.empty() || sides_.empty() || reach <= 0.0) return;
    double all = 0.0;
    for (const std::array<uint32_t, 2>& side : sides_) all += length(at[side[1]] - at[side[0]]);
    perCm_ = 1.0 / std::max(reach, all / static_cast<double>(sides_.size()));
    const float around = over(close);
    const auto take = [&](Touch touch, double within, Finds<Touch>::Into& found) {
        const double further = furtherBoth(touch);
        if (surelyApart(touch, at, within + further) || stillFor(touch)) return;
        touch.apart = nearestOf(touch, at).apart;
        if (!(touch.apart < within + further) || !isOfSearch(touch, at)) return;
        setCell(touch, at);
        found.push_back(touch);
    };
    eachPair(byParticle_, byFace_, facesPassedBy_, around, found_, [&](uint32_t p, uint32_t f, Finds<Touch>::Into& found) { take(cornerAndFace(p, f), close, found); });
    eachPair(bySide_, bySide_, sidesPassedBy_, around, found_, [&](uint32_t a, uint32_t b, Finds<Touch>::Into& found) { take(twoSides(a, b), close, found); });
    if (piercing > 0.0) eachPair(bySide_, byFace_, facesPassedBySide_, over(piercing), piercing_, [&](uint32_t side, uint32_t face, Finds<Pierce>::Into& found) {
        if (!surelyBeside(side, face, at, piercing)) found.push_back({side, face});
    });

    // Neighbours nearly as far apart as in the pattern have no fold between them, and are in no danger of each other.
    constexpr double nearly = 0.8;
    const auto middles = [&](const auto& things, std::vector<Vec3>& made) {
        made.resize(things.size());
        inStretches(things.size(), [&](std::size_t from, std::size_t to, std::size_t) {
            for (std::size_t n = from; n < to; ++n) {
                made[n] = {};
                for (const uint32_t i : things[n]) made[n] = made[n] + at[i];
            }
        });
    };
    if (neighbourFaces_.first.empty()) return;
    middles(faces_, middleOfFace_), middles(sides_, middleOfSide_);
    const auto folded = [&](const Neighbours& neighbours, const std::vector<Vec3>& others, const auto& middleOf, const auto& touchOf) {
        const std::size_t count = neighbours.first.size() - 1;
        inStretches(count, [&](std::size_t from, std::size_t to, std::size_t stretch) {
            Finds<Touch>::Into found(found_, stretch);
            for (std::size_t n = from; n < to; ++n) {
                const Vec3 middle = middleOf(n);
                for (uint32_t k = neighbours.first[n]; k < neighbours.first[n + 1]; ++k) {
                    const auto [other, seam, flat] = neighbours.all[k];
                    if (const Vec3 way = others[other] - middle; dot(way, way) >= nearly * nearly * static_cast<double>(flat)) continue;
                    Touch touch = touchOf(static_cast<uint32_t>(n), other);
                    touch.neighbours = true, touch.seam = seam;
                    if (std::ranges::none_of(touch.who, [&](uint32_t i) { return leftOut_[i] != 0; })) take(touch, reach, found);
                }
            }
        });
    };
    folded(neighbourFaces_, middleOfFace_, [&](std::size_t p) { return at[p] * 3.0; }, [&](uint32_t p, uint32_t f) { return cornerAndFace(p, f); });
    folded(neighbourSides_, middleOfSide_, [&](std::size_t s) { return middleOfSide_[s]; }, [&](uint32_t s, uint32_t o) { return twoSides(s, o); });
}

// Whether the whole side is on one side of the triangle's plane, further off than `far`.
bool Nearby::surelyBeside(uint32_t side, uint32_t face, std::span<const Vec3> at, double far) const {
    const auto& [a, b, c] = faces_[face];
    const Vec3 facing = cross(at[b] - at[a], at[c] - at[a]);
    const double one = dot(at[sides_[side][0]] - at[a], facing), other = dot(at[sides_[side][1]] - at[a], facing), least = std::min(std::abs(one), std::abs(other));
    return one * other > 0.0 && least * least > far * far * dot(facing, facing);
}

bool Nearby::isBefore(const Touch& a, const Touch& b) {
    if (a.sides != b.sides) return b.sides;
    if (a.which[0] != b.which[0]) return a.which[0] < b.which[0];
    return a.cell != b.cell ? a.cell < b.cell : a.which[1] < b.which[1];
}

// By the first of each pair, then those of each first among themselves: laid out by blocks of firsts, and each block put in order.
void Nearby::putInOrder() {
    const std::size_t particles = leftOut_.size(), firsts = particles + sides_.size();
    constexpr std::size_t inABlock = 256;
    const std::size_t blocks = firsts / inABlock + 1;
    const auto blockOf = [&](const Touch& touch) { return (touch.which[0] + (touch.sides ? particles : 0)) / inABlock; };
    const std::size_t parts = std::min(found_.size(), 2 * threadsToUse());
    const auto eachOf = [&](std::size_t part, const auto& each) {
        for (std::size_t run = part; run < found_.size(); run += parts)
            for (const Touch& touch : found_[run]) each(touch, next_[part * blocks + blockOf(touch)]);
    };
    next_.assign(parts * blocks, 0);
    spread(parts, [&](std::size_t part) { eachOf(part, [](const Touch&, uint32_t& next) { ++next; }); }, WhenBusy::WorkAlone);
    blockEnds_.resize(blocks);
    uint32_t many = 0;
    for (std::size_t block = 0; block < blocks; ++block) {
        for (std::size_t part = 0; part < parts; ++part) many += std::exchange(next_[part * blocks + block], many);
        blockEnds_[block] = many;
    }
    if (touches_.capacity() < many) touches_.clear(), touches_.reserve(2 * std::size_t{many});
    touches_.resize(many);
    spread(parts, [&](std::size_t part) { eachOf(part, [&](const Touch& touch, uint32_t& next) { touches_[next++] = touch; }); }, WhenBusy::WorkAlone);
    inStretches(blocks, [&](std::size_t from, std::size_t to, std::size_t) {
        for (std::size_t block = from; block < to; ++block) {
            const std::size_t begin = block == 0 ? 0 : blockEnds_[block - 1];
            const std::span<Touch> pairs = std::span(touches_).subspan(begin, blockEnds_[block] - begin);
            // Each goes to its first's place in the block, and the one that stood there on to its own.
            const auto firstOf = [&](const Touch& touch) { return touch.which[0] + (touch.sides ? particles : 0) - block * inABlock; };
            std::array<uint32_t, inABlock + 1> starts{};
            for (const Touch& touch : pairs) ++starts[firstOf(touch) + 1];
            std::partial_sum(starts.begin(), starts.end(), starts.begin());
            std::array<uint32_t, inABlock + 1> next = starts;
            for (std::size_t first = 0; first < inABlock; ++first) {
                while (next[first] < starts[first + 1]) {
                    Touch& here = pairs[next[first]];
                    const std::size_t its = firstOf(here);
                    if (its == first) ++next[first];
                    else std::swap(here, pairs[next[its]++]);
                }
                if (const std::span<Touch> its = pairs.subspan(starts[first], starts[first + 1] - starts[first]); its.size() > 1) std::ranges::sort(its, isBefore);
            }
        }
    });
}

template <class Each>
void Nearby::eachNear(const Groups& asking, uint32_t place, const Groups& asked, const PassedBy* passedBy, const double& within, const Each& each) {
    const Eight& eight = asking.boxes[place / 8];
    const uint32_t i = place % 8;
    if (!(eight.low[0][i] <= eight.high[0][i])) return;
    const Passed *passed = passedBy ? passedBy->passed.data() + passedBy->first[place] : nullptr, *const last = passedBy ? passedBy->passed.data() + passedBy->first[place + 1] : nullptr;
    std::array<float, 3> low{}, high{};
    double boxFor = -1.0;
    const auto box = [&] {
        if (boxFor == within) return;
        boxFor = within;
        const float reach = over(within);
        for (std::size_t k = 0; k < 3; ++k) low[k] = under(static_cast<double>(eight.low[k][i]) - reach), high[k] = over(static_cast<double>(eight.high[k][i]) + reach);
    };
    box();
    asked.eachMet(low, high, 0, [&](uint32_t other) {
        box();
        uint32_t met = asked.boxes[other].met(low, high);
        if (met == 0) return;
        while (passed != last && passed->group < other) ++passed;
        if (passed != last && passed->group == other) met &= ~passed->which;
        for (; met != 0; met &= met - 1) each(asked.things[8 * other + static_cast<uint32_t>(std::countr_zero(met))]);
    });
}

namespace {

// How far the one of its corners that moved most has moved.
template <class Corners> double mostOf(const Corners& corners, std::span<const double> moved) {
    double most = 0.0;
    for (const uint32_t i : corners) most = std::max(most, moved[i]);
    return most;
}


} // namespace

// Two that go through each other now were no further apart at the search than both have moved since: no more than twice as far as
// the one of them that moved further.
const Finds<Nearby::Pierce>& Nearby::movedMayPierce(std::span<const double> moved, double than) {
    const std::size_t sides = sides_.size(), count = sides + faces_.size();
    movedPiercing_.ready(stretchesOf(count), 8 * leftOut_.size());
    inStretches(count, [&](std::size_t from, std::size_t to, std::size_t stretch) {
        Finds<Pierce>::Into found(movedPiercing_, stretch);
        for (std::size_t n = from; n < to; ++n) {
            const bool isSide = n < sides;
            const auto one = static_cast<uint32_t>(isSide ? n : n - sides);
            const double far = isSide ? mostOf(sides_[one], moved) : mostOf(faces_[one], moved);
            if (far <= than) continue;
            const double within = 2.0 * far + rounding;
            if (isSide) eachNear(bySide_, bySide_.placeOf[one], byFace_, &facesPassedBySide_, within, [&](uint32_t face) { found.push_back({one, face}); });
            else eachNear(byFace_, byFace_.placeOf[one], bySide_, nullptr, within, [&](uint32_t side) { found.push_back({side, one}); });
        }
    });
    return movedPiercing_;
}

bool Nearby::isPair(std::span<const Vec3> at, uint32_t side, uint32_t other) const {
    if (side == none || other == none) return false;
    const uint32_t place = bySide_.placeOf[side], there = bySide_.placeOf[other];
    for (uint32_t p = sidesPassedBy_.first[place]; p < sidesPassedBy_.first[place + 1]; ++p)
        if (sidesPassedBy_.passed[p].group == there / 8 && (sidesPassedBy_.passed[p].which >> (there % 8) & 1U) != 0) return false;
    Touch touch = twoSides(side, other);
    touch.apart = nearestOf(touch, at).apart;
    return !stillFor(touch) && isOfSearch(touch, at);
}

// A pair that was `apart` at the search and may be nearer than `near` by the next measuring has moved since and goes on, the two
// together, by the difference: the one of them that goes more past what it was looked for further by half of it at least. That
// one asks for it, so that each pair is found once.
std::span<const Touch> Nearby::farPairs(std::span<const Vec3> at, std::span<const double> moved, std::span<const double> ahead, double near) {
    farTouches_.clear();
    if (listsAll()) return farTouches_;
    const double than = (close_ - near) / 2.0 - rounding;
    const std::size_t particles = leftOut_.size(), faces = faces_.size(), count = particles + faces + sides_.size();
    far_.ready(stretchesOf(count), 8 * leftOut_.size());
    inStretches(count, [&](std::size_t from, std::size_t to, std::size_t stretch) {
        Finds<Touch>::Into found(far_, stretch);
        for (std::size_t n = from; n < to; ++n) {
            const int kind = n < particles ? 0 : n < particles + faces ? 1 : 2;
            const auto one = static_cast<uint32_t>(kind == 0 ? n : kind == 1 ? n - particles : n - particles - faces);
            const auto goes = [&](const auto& corners) { return mostOf(corners, moved) + mostOf(corners, ahead) - mostOf(corners, further_); };
            const double far = kind == 0 ? goes(std::array{one}) : kind == 1 ? goes(faces_[one]) : goes(sides_[one]);
            if (far <= than) continue;
            const double within = std::min(reach_, near + 2.0 * far + rounding);
            const auto take = [&](Touch touch, double others, bool first) {
                if (others > far || (others == far && !first)) return;  // that one finds it
                const double further = furtherBoth(touch);
                if (surelyApart(touch, at, within + further) || stillFor(touch)) return;
                touch.apart = nearestOf(touch, at).apart;
                if (touch.apart < close_ + further || touch.apart - (far + others + further) >= near + rounding || !isOfSearch(touch, at)) return;
                setCell(touch, at);
                found.push_back(touch);
            };
            if (kind == 0) eachNear(byParticle_, byParticle_.placeOf[one], byFace_, &facesPassedBy_, within, [&](uint32_t face) { take(cornerAndFace(one, face), goes(faces_[face]), true); });
            else if (kind == 1) eachNear(byFace_, byFace_.placeOf[one], byParticle_, &particlesPassedBy_, within, [&](uint32_t particle) { take(cornerAndFace(particle, one), goes(std::array{particle}), false); });
            else eachNear(bySide_, bySide_.placeOf[one], bySide_, &sidesPassedBy_, within, [&](uint32_t side) { take(twoSides(one, side), goes(sides_[side]), one < side); });
        }
    });
    std::size_t many = 0;
    for (std::size_t run = 0; run < far_.size(); ++run) many += far_[run].size();
    if (farTouches_.capacity() < many) farTouches_.reserve(std::max(8 * leftOut_.size(), 2 * many));
    for (std::size_t run = 0; run < far_.size(); ++run) farTouches_.insert(farTouches_.end(), far_[run].begin(), far_[run].end());
    std::ranges::sort(farTouches_, isBefore);
    return farTouches_;
}

const Finds<std::array<uint32_t, 2>>& Nearby::joined(std::span<const Vec3> at, std::span<const uint32_t> groupOf) {
    joined_.ready(stretchesOf(std::max(byParticle_.size(), bySide_.size())), 0);
    const auto take = [&](Touch touch, Finds<std::array<uint32_t, 2>>::Into& found) {
        const std::array<uint32_t, 2> two{groupOf[touch.who[0]], groupOf[touch.who[3]]};
        if (two[0] == two[1] || found.endsWith(two) || stillFor(touch)) return;
        touch.apart = nearestOf(touch, at).apart;
        if (isOfSearch(touch, at)) found.push_back(two);
    };
    const float around = over(reach_);
    eachPair(byParticle_, byFace_, facesPassedBy_, around, joined_, [&](uint32_t p, uint32_t f, Finds<std::array<uint32_t, 2>>::Into& found) { take(cornerAndFace(p, f), found); });
    eachPair(bySide_, bySide_, sidesPassedBy_, around, joined_, [&](uint32_t a, uint32_t b, Finds<std::array<uint32_t, 2>>::Into& found) { take(twoSides(a, b), found); });
    return joined_;
}

double Nearby::nearestTo(uint32_t particle, std::span<const Vec3> at) const {
    // Boxes that are not `within` of each other are further apart than that. Two may be past `reach`, as far as they are looked for.
    double within = reach_, apart = std::numeric_limits<double>::infinity();
    const auto take = [&](Touch touch) {
        if (surelyApart(touch, at, std::min(apart, reach_ + furtherBoth(touch))) || stillFor(touch)) return;
        touch.apart = nearestOf(touch, at).apart;
        if (touch.apart < apart && isOfSearch(touch, at)) apart = touch.apart, within = std::min(within, apart);
    };
    const auto look = [&] {
        eachNear(byParticle_, byParticle_.placeOf[particle], byFace_, &facesPassedBy_, within, [&](uint32_t face) { take(cornerAndFace(particle, face)); });
        for (const uint32_t face : facesAt_.at(particle))
            eachNear(byFace_, byFace_.placeOf[face], byParticle_, &particlesPassedBy_, within, [&](uint32_t other) { take(cornerAndFace(other, face)); });
        for (const uint32_t side : sidesAt_.at(particle))
            eachNear(bySide_, bySide_.placeOf[side], bySide_, &sidesPassedBy_, within, [&](uint32_t other) { take(twoSides(side, other)); });
    };
    // Most often there is cloth not much further off than the listed pairs, so a little further is looked first.
    const double alittle = std::min(reach_, close_ + 0.2);
    within = alittle;
    look();
    if (apart > alittle && alittle < reach_) within = std::min(reach_, apart), look();
    return apart;
}

} // namespace twintailor::sim::xpbd
