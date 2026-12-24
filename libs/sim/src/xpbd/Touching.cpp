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

// Which of the eight a box reaches into, a bit for each.
uint32_t Nearby::Eight::met(const std::array<float, 3>& from, const std::array<float, 3>& to) const {
    __m128 one = _mm_castsi128_ps(_mm_set1_epi32(-1)), other = one;
    for (std::size_t k = 0; k < 3; ++k) {
        const __m128 least = _mm_set1_ps(from[k]), most = _mm_set1_ps(to[k]);
        one = _mm_and_ps(one, _mm_and_ps(_mm_cmple_ps(_mm_loadu_ps(low[k].data()), most), _mm_cmpge_ps(_mm_loadu_ps(high[k].data()), least)));
        other = _mm_and_ps(other, _mm_and_ps(_mm_cmple_ps(_mm_loadu_ps(low[k].data() + 4), most), _mm_cmpge_ps(_mm_loadu_ps(high[k].data() + 4), least)));
    }
    return static_cast<uint32_t>(_mm_movemask_ps(one) | (_mm_movemask_ps(other) << 4));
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

Nearby::Nearby(std::vector<std::array<uint32_t, 3>> faces, std::vector<std::array<uint32_t, 2>> sides, const InPattern& pattern, std::span<const char> leftOut, std::span<const char> frozen)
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

    // The particles next to each in the mesh: those near it in its sheet's pattern, and those of what it is sewn to.
    std::vector<std::vector<uint32_t>> nextTo(count), sewnNear(count);  // and of those what is a particle itself or comes by a seam
    std::vector<uint32_t> across(count);
    std::ranges::iota(across, uint32_t{0});
    std::ranges::sort(across, {}, [&](uint32_t i) { return std::pair{pattern.sheet[i], pattern.flat[i].x}; });
    for (std::size_t n = 0; n < count; ++n) {
        const uint32_t a = across[n];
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
    if (!pattern.sewnFirst.empty()) {
        const auto sewnTo = [&](uint32_t i) { return pattern.sewnTo.subspan(pattern.sewnFirst[i], pattern.sewnFirst[i + 1] - pattern.sewnFirst[i]); };
        for (uint32_t i = 0; i < count; ++i) {
            for (const uint32_t other : sewnTo(i)) sewnNear[i].insert(sewnNear[i].end(), nextTo[other].begin(), nextTo[other].end());
            for (const uint32_t other : nextTo[i]) {
                const std::span<const uint32_t> sewn = sewnTo(other);
                sewnNear[i].insert(sewnNear[i].end(), sewn.begin(), sewn.end());
            }
        }
        for (uint32_t i = 0; i < count; ++i) nextTo[i].insert(nextTo[i].end(), sewnNear[i].begin(), sewnNear[i].end());
    }
    const auto passBy = [&](const Groups& asking, const auto& askingCorners, const Groups& asked, const auto& askedCorners) {
        std::vector<std::vector<uint32_t>> places(count);  // of each particle, where what it is a corner of stands in `asked`
        for (uint32_t place = 0; place < asked.things.size(); ++place)
            if (asked.things[place] != none)
                for (const uint32_t i : askedCorners[asked.things[place]]) places[i].push_back(place);
        std::vector<std::vector<Passed>> made(asking.things.size());
        inStretches(asking.things.size(), [&](std::size_t from, std::size_t to, std::size_t) {
            std::vector<uint32_t> near;
            for (std::size_t n = from; n < to; ++n) {
                if (asking.things[n] == none) continue;
                near.clear();
                for (const uint32_t corner : askingCorners[asking.things[n]])
                    for (const uint32_t other : nextTo[corner]) near.insert(near.end(), places[other].begin(), places[other].end());
                std::ranges::sort(near);
                for (const uint32_t place : near) {
                    if (made[n].empty() || made[n].back().group != place / 8) made[n].push_back({place / 8, 0});
                    made[n].back().which |= 1U << (place % 8);
                }
            }
        });
        PassedBy all;
        for (const std::vector<Passed>& one : made) {
            all.first.push_back(static_cast<uint32_t>(all.passed.size()));
            all.passed.insert(all.passed.end(), one.begin(), one.end());
        }
        all.first.push_back(static_cast<uint32_t>(all.passed.size()));
        return all;
    };
    facesPassedBy_ = passBy(byParticle_, particles, byFace_, faces_);
    sidesPassedBy_ = passBy(bySide_, sides_, bySide_, sides_);

    const auto laidFlat = [&](const auto& corners) {
        Vec2 all{};
        for (const uint32_t i : corners) all = all + pattern.flat[i];
        return all;
    };
    const auto neighboursOf = [&](const auto& asking, const auto& asked, bool itself) {
        std::vector<std::vector<uint32_t>> cornerOf(count);  // of each particle
        for (uint32_t k = 0; k < asked.size(); ++k)
            for (const uint32_t i : asked[k]) cornerOf[i].push_back(k);
        std::vector<std::vector<Neighbour>> made(asking.size());
        inStretches(asking.size(), [&](std::size_t from, std::size_t to, std::size_t) {
            std::vector<uint32_t> near, passed, left;
            std::vector<std::array<Vec2, 2>> creases;  // near what asks
            const auto gather = [&](const std::vector<std::vector<uint32_t>>& next, std::size_t n, std::vector<uint32_t>& into) {
                into.clear();
                for (const uint32_t corner : asking[n])
                    for (const uint32_t other : next[corner]) into.insert(into.end(), cornerOf[other].begin(), cornerOf[other].end());
                std::ranges::sort(into);
                into.erase(std::ranges::unique(into).begin(), into.end());
            };
            for (std::size_t n = from; n < to; ++n) {
                gather(nextTo, n, near), gather(sewnNear, n, passed);
                left.clear();
                std::ranges::set_difference(near, passed, std::back_inserter(left));
                const Vec2 middle = laidFlat(asking[n]) * (static_cast<double>(asked.front().size()) / static_cast<double>(asking[n].size()));
                const double corners = static_cast<double>(asked.front().size()), reach = 4.0 * pattern.neighbours;
                const Vec2 here = middle * (1.0 / corners);
                creases.clear();
                for (const auto& [a, b] : pattern.creased)
                    if (const Vec2 off = pattern.flat[a] - here; pattern.sheet[a] == pattern.sheet[asking[n].front()] && dot(off, off) < reach * reach) creases.push_back({pattern.flat[a], pattern.flat[b]});
                for (const uint32_t other : left) {
                    if (itself && other <= n) continue;
                    const Vec2 there = laidFlat(asked[other]), way = there - middle;
                    if (std::ranges::none_of(creases, [&](const std::array<Vec2, 2>& crease) { return crosses(here, there * (1.0 / corners), crease[0], crease[1]); }))
                        made[n].push_back({other, static_cast<float>(dot(way, way))});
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

// Each thing of `asking` with the things of `asked` whose boxes are within reach, but those it passes by. With
// itself, each pair once.
template <class Each> void Nearby::eachPair(const Groups& asking, const Groups& asked, const PassedBy& passedBy, float reach, const Each& each) {
    const bool itself = &asking == &asked;
    found_.resize(std::max(found_.size(), stretchesOf(asking.size())));
    for (std::vector<Touch>& found : found_)
        if (found.capacity() == 0) found.reserve(pairsOfEach * leftOut_.size() / found_.size() + 1);
    inStretches(asking.size(), [&](std::size_t from, std::size_t to, std::size_t stretch) {
        std::vector<Touch>& found = found_[stretch];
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

void Nearby::enclose(std::span<const Vec3> at) {
    constexpr double nowhere = std::numeric_limits<double>::quiet_NaN();
    const auto boxRound = [&](const auto& corners) {
        Box box{at[corners[0]], at[corners[0]]};
        for (const uint32_t i : corners) {
            if (leftOut_[i] != 0) return Box{{nowhere, nowhere, nowhere}, {nowhere, nowhere, nowhere}};
            box = {lowest(box.low, at[i]), highest(box.high, at[i])};
        }
        return box;
    };
    byParticle_.enclose([&](uint32_t i) { return boxRound(std::array{i}); });
    byFace_.enclose([&](uint32_t f) { return boxRound(faces_[f]); });
    bySide_.enclose([&](uint32_t s) { return boxRound(sides_[s]); });
}

void Nearby::find(std::span<const Vec3> at, double reach) {
    for (std::vector<Touch>& found : found_) found.clear();
    if (faces_.empty() || sides_.empty() || reach <= 0.0) return;
    const float further = over(reach);
    double all = 0.0;
    for (const std::array<uint32_t, 2>& side : sides_) all += length(at[side[1]] - at[side[0]]);
    const double perCm = 1.0 / std::max(reach, all / static_cast<double>(sides_.size()));
    const auto take = [&](Touch touch, std::vector<Touch>& found) {
        if (!frozen_.empty() && std::ranges::all_of(touch.who, [&](uint32_t i) { return frozen_[i] != 0; })) return;
        touch.apart = nearestOf(touch, at).apart;
        if (!(touch.apart < reach)) return;
        const std::array<uint32_t, 4>& who = touch.who;
        const Vec3 one = (touch.sides ? lowest(at[who[0]], at[who[1]]) : at[who[0]]) - Vec3{reach, reach, reach};
        const Vec3 other = touch.sides ? lowest(at[who[2]], at[who[3]]) : lowest(lowest(at[who[1]], at[who[2]]), at[who[3]]);
        const Vec3 corner = highest(one, other) * perCm;
        constexpr double middle = 1 << 20;  // 21 bits for each of the three
        for (const double along : {corner.x, corner.y, corner.z})
            touch.cell = touch.cell << 21 | static_cast<std::uint64_t>(std::clamp(std::floor(along) + middle, 0.0, 2.0 * middle - 1.0));
        found.push_back(touch);
    };
    eachPair(byParticle_, byFace_, facesPassedBy_, further, [&](uint32_t p, uint32_t f, std::vector<Touch>& found) {
        take({{p, faces_[f][0], faces_[f][1], faces_[f][2]}, false, false, {p, f}}, found);
    });
    eachPair(bySide_, bySide_, sidesPassedBy_, further, [&](uint32_t a, uint32_t b, std::vector<Touch>& found) {
        const auto [s, o] = std::minmax(a, b);
        take({{sides_[s][0], sides_[s][1], sides_[o][0], sides_[o][1]}, true, false, {s, o}}, found);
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
        found_.resize(std::max(found_.size(), stretchesOf(count)));
        inStretches(count, [&](std::size_t from, std::size_t to, std::size_t stretch) {
            for (std::size_t n = from; n < to; ++n) {
                const Vec3 middle = middleOf(n);
                for (uint32_t k = neighbours.first[n]; k < neighbours.first[n + 1]; ++k) {
                    const auto [other, flat] = neighbours.all[k];
                    if (const Vec3 way = others[other] - middle; dot(way, way) >= nearly * nearly * static_cast<double>(flat)) continue;
                    const Touch touch = touchOf(static_cast<uint32_t>(n), other);
                    if (std::ranges::none_of(touch.who, [&](uint32_t i) { return leftOut_[i] != 0; })) take(touch, found_[stretch]);
                }
            }
        });
    };
    folded(neighbourFaces_, middleOfFace_, [&](std::size_t p) { return at[p] * 3.0; }, [&](uint32_t p, uint32_t f) { return Touch{{p, faces_[f][0], faces_[f][1], faces_[f][2]}, false, true, {p, f}}; });
    folded(neighbourSides_, middleOfSide_, [&](std::size_t s) { return middleOfSide_[s]; }, [&](uint32_t s, uint32_t o) { return Touch{{sides_[s][0], sides_[s][1], sides_[o][0], sides_[o][1]}, true, true, {s, o}}; });
}

// By the first of each pair, then those of each first among themselves.
void Nearby::putInOrder() {
    const std::size_t particles = leftOut_.size(), firsts = particles + sides_.size();
    const auto firstOf = [&](const Touch& touch) { return touch.which[0] + (touch.sides ? particles : 0); };
    next_.assign(firsts + 1, 0);
    for (const std::vector<Touch>& found : found_)
        for (const Touch& touch : found) ++next_[firstOf(touch) + 1];
    std::partial_sum(next_.begin(), next_.end(), next_.begin());
    touches_.resize(next_.back());
    for (const std::vector<Touch>& found : found_)
        for (const Touch& touch : found) touches_[next_[firstOf(touch)]++] = touch;  // ends as where the next one's begin
    inStretches(firsts, [&](std::size_t from, std::size_t to, std::size_t) {
        for (std::size_t first = from; first < to; ++first) {
            const std::size_t begin = first == 0 ? 0 : next_[first - 1];
            if (next_[first] - begin > 1)
                std::ranges::sort(std::span(touches_).subspan(begin, next_[first] - begin), {}, [](const Touch& touch) { return std::pair{touch.cell, touch.which[1]}; });
        }
    });
}

} // namespace twintailor::sim::xpbd
