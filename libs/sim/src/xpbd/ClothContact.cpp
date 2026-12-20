#include "ClothContact.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

#include "../Spread.h"
#include "Touching.h"

namespace twintailor::sim::xpbd {

namespace {

constexpr double nearlyTouching = 0.2;  // cm: pairs this much further apart than touching may touch before the next measuring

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


// Of each particle, those sewn to it: to[first[i]] up to to[first[i + 1]].
struct SewnTogether {
    std::vector<uint32_t> first, to;
};
SewnTogether sewnTogether(std::size_t count, std::span<const Thread> threads) {
    std::vector<uint32_t> group(count);
    std::ranges::iota(group, uint32_t{0});
    const auto groupOf = [&](uint32_t particle) {
        while (group[particle] != particle) particle = group[particle] = group[group[particle]];
        return particle;
    };
    for (const Thread& thread : threads)
        if (thread.holds) group[groupOf(thread.a)] = groupOf(thread.b);
    std::vector<uint32_t> byGroup(count);
    std::ranges::iota(byGroup, uint32_t{0});
    for (uint32_t i = 0; i < count; ++i) group[i] = groupOf(i);
    std::ranges::sort(byGroup, {}, [&](uint32_t i) { return group[i]; });
    SewnTogether sewn{.first = std::vector<uint32_t>(count + 1, 0), .to = {}};
    for (std::size_t from = 0, to = 0; from < count; from = to) {
        while (to < count && group[byGroup[to]] == group[byGroup[from]]) ++to;
        for (std::size_t n = from; n < to; ++n) sewn.first[byGroup[n] + 1] = static_cast<uint32_t>(to - from - 1);
    }
    std::partial_sum(sewn.first.begin(), sewn.first.end(), sewn.first.begin());
    sewn.to.resize(sewn.first.back());
    for (std::size_t from = 0, to = 0; from < count; from = to) {
        while (to < count && group[byGroup[to]] == group[byGroup[from]]) ++to;
        for (std::size_t n = from; n < to; ++n) {
            uint32_t next = sewn.first[byGroup[n]];
            for (std::size_t m = from; m < to; ++m)
                if (m != n) sewn.to[next++] = byGroup[m];
        }
    }
    return sewn;
}

// How far any particle has moved, not counting what all of them moved together: that brings none nearer to another.
double furthestMoved(std::span<const Vec3> from, std::span<const Vec3> at) {
    if (from.size() != at.size() || at.empty()) return std::numeric_limits<double>::infinity();
    Vec3 together{};
    for (std::size_t i = 0; i < at.size(); ++i) together = together + (at[i] - from[i]);
    together = together * (1.0 / static_cast<double>(at.size()));
    double furthest = 0.0;
    for (std::size_t i = 0; i < at.size(); ++i) {
        const Vec3 gone = at[i] - from[i] - together;
        furthest = std::max(furthest, dot(gone, gone));
    }
    return std::sqrt(furthest);
}

bool isUnder(const Hand* hand, std::span<const uint32_t> who) {
    return hand && std::ranges::any_of(who, [&](uint32_t particle) { return hand->under[particle] != 0; });
}

constexpr std::array<uint32_t, 2> sideOf(uint32_t a, uint32_t b) { return {std::min(a, b), std::max(a, b)}; }

} // namespace

ClothContact::ClothContact(const ClothMesh& mesh, const FlatCloth& cut, double touching) : touching_(touching), tangled_(cut.size(), 0), roomFrom_(cut.size()) {
    for (std::size_t p = 0; p < mesh.panels.size(); ++p)
        if (cut.has(p))
            for (const std::array<uint32_t, 3>& t : mesh.panels[p].triangles) faces_.push_back({cut.firstOf[p] + t[0], cut.firstOf[p] + t[1], cut.firstOf[p] + t[2]});
    for (const std::array<uint32_t, 3>& face : faces_)
        for (std::size_t k = 0; k < 3; ++k) sides_.push_back(sideOf(face[k], face[(k + 1) % 3]));
    std::ranges::sort(sides_);
    sides_.erase(std::ranges::unique(sides_).begin(), sides_.end());
    sideFaces_.assign(sides_.size(), {none, none});
    for (uint32_t f = 0; f < faces_.size(); ++f)
        for (std::size_t k = 0; k < 3; ++k) {
            const auto place = std::ranges::lower_bound(sides_, sideOf(faces_[f][k], faces_[f][(k + 1) % 3])) - sides_.begin();
            std::array<uint32_t, 2>& of = sideFaces_[static_cast<std::size_t>(place)];
            (of[0] == none ? of[0] : of[1]) = f;
        }
    double all = 0.0;
    for (const std::array<uint32_t, 2>& side : sides_) all += length(cut.flat[side[1]] - cut.flat[side[0]]);
    typicalSide_ = sides_.empty() ? 0.0 : all / static_cast<double>(sides_.size());
}

void ClothContact::search(double beyond, std::span<const Vec3> at, const FlatCloth& cut, std::span<const char> leftOut, std::span<const Thread> threads) {
    constexpr double lookedBeyond = 0.5;  // cm further than touching, at least
    constexpr double nextDoor = 1.2;      // of a typical side: particles of a panel nearer than that in its pattern are neighbours in the mesh
    constexpr double asNearAsFlat = 0.8;  // of how far apart two parts of a panel are in its pattern: they may come that near
    unlistedBeyond_ = searchedWithin_ - 2.0 * furthestMoved(searchedAt_, at);
    if (unlistedBeyond_ >= touching_ + nearlyTouching) return;
    near_.clear();
    nearSides_.clear();
    nearFaces_.clear();
    nearTouching_.clear();
    std::vector<char> passedBy(at.size());
    for (std::size_t i = 0; i < at.size(); ++i) passedBy[i] = leftOut[cut.panelOf[i]];
    std::vector<Vec3> flat;  // the pattern, to measure in
    flat.reserve(at.size());
    for (const Vec2& spot : cut.flat) flat.push_back({spot.x, spot.y, 0.0});
    const SewnTogether sewn = sewnTogether(at.size(), threads);
    searchedWithin_ = touching_ + lookedBeyond + beyond;
    // A particle's neighbours in its panel, and those of what it is sewn to, are most of what is near it: the mesh
    // holds them apart, and they are passed by.
    for (const Touch& touch : touchesWithin(at, faces_, sides_, {cut.flat, cut.panelOf, nextDoor * typicalSide_, sewn.first, sewn.to}, passedBy, searchedWithin_)) {
        const bool onePanel = std::ranges::all_of(touch.who, [&](uint32_t particle) { return cut.panelOf[particle] == cut.panelOf[touch.who[0]]; });
        near_.push_back(touch.who);
        nearSides_.push_back(touch.sides ? 1 : 0);
        nearTouching_.push_back(onePanel ? std::min(touching_, asNearAsFlat * nearestOf(touch, flat).apart) : touching_);
        if (!touch.sides) {
            nearFaces_.push_back({none, none, none, none});
            continue;
        }
        const std::array<uint32_t, 2>&first = sideFaces_[touch.which[0]], &second = sideFaces_[touch.which[1]];
        nearFaces_.push_back({first[0], first[1], second[0], second[1]});
    }
    searchedAt_.assign(at.begin(), at.end());
    unlistedBeyond_ = searchedWithin_;
    untangledAt_.clear();
}

const std::array<uint32_t, 2>& ClothContact::facesOf(uint32_t a, uint32_t b) const {
    return sideFaces_[static_cast<std::size_t>(std::ranges::lower_bound(sides_, sideOf(a, b)) - sides_.begin())];
}

std::optional<Vec3> ClothContact::goesThrough(uint32_t a, uint32_t b, uint32_t face, std::span<const Vec3> at) const {
    const std::array<uint32_t, 3>& t = faces_[face];
    if (a == t[0] || a == t[1] || a == t[2] || b == t[0] || b == t[1] || b == t[2]) return std::nullopt;
    const Vec3 p0 = at[t[0]], p1 = at[t[1]], p2 = at[t[2]];
    const Vec3 facing = cross(p1 - p0, p2 - p0);
    const double above = dot(at[a] - p0, facing), under = dot(at[b] - p0, facing);
    if (above * under >= 0.0) return std::nullopt;
    const Vec3 point = at[a] + (at[b] - at[a]) * (above / (above - under));
    if (dot(cross(p1 - p0, point - p0), facing) < 0.0 || dot(cross(p2 - p1, point - p1), facing) < 0.0 || dot(cross(p0 - p2, point - p2), facing) < 0.0) return std::nullopt;
    return point;
}

std::vector<ClothContact::Through> ClothContact::findThrough(std::span<const Vec3> at) const {
    std::vector<std::vector<Through>> inStretch(stretchesOf(near_.size()));
    inStretches(near_.size(), [&](std::size_t from, std::size_t to, std::size_t stretch) {
        const auto look = [&](uint32_t a, uint32_t b, uint32_t face) {
            if (face != none && goesThrough(a, b, face, at)) inStretch[stretch].push_back({std::min(a, b), std::max(a, b), face});
        };
        for (std::size_t n = from; n < to; ++n) {
            if (nearSides_[n] == 0) continue;
            const std::array<uint32_t, 4>&who = near_[n], &faces = nearFaces_[n];
            look(who[0], who[1], faces[2]), look(who[0], who[1], faces[3]);
            look(who[2], who[3], faces[0]), look(who[2], who[3], faces[1]);
        }
    });
    std::vector<Through> through;
    for (const std::vector<Through>& found : inStretch) through.insert(through.end(), found.begin(), found.end());
    std::ranges::sort(through);
    through.erase(std::ranges::unique(through).begin(), through.end());
    return through;
}

// Cloth goes through cloth only where it moved: once some particle has gone half its room since untangle() last looked.
bool ClothContact::movedIntoCloth(std::span<const Vec3> at) const {
    if (untangledAt_.size() != at.size() || room_.size() != at.size()) return true;
    for (std::size_t i = 0; i < at.size(); ++i) {
        const Vec3 gone = at[i] - untangledAt_[i];
        if (tangled_[i] != 0 || !std::isfinite(room_[i]) || 4.0 * dot(gone, gone) > room_[i] * room_[i]) return true;
    }
    return false;
}

// The line along which the two pieces of cloth cross leaves the point where the side goes through the triangle into
// each triangle the side is a side of: moving the point that way shortens it. The side moves the point along the
// pierced triangle as it moves itself.
Vec3 ClothContact::wayOut(const Through& one, std::span<const Vec3> at) const {
    const std::array<uint32_t, 3>& t = faces_[one.face];
    const Vec3 point = *goesThrough(one.a, one.b, one.face, at);
    const Vec3 facing = normalized(cross(at[t[1]] - at[t[0]], at[t[2]] - at[t[0]]));
    const Vec3 along = at[one.b] - at[one.a];
    const double across = dot(along, facing);
    Vec3 shorter{};
    for (const uint32_t other : facesOf(one.a, one.b)) {
        if (other == none) continue;
        const std::array<uint32_t, 3>& o = faces_[other];
        Vec3 line = cross(facing, cross(at[o[1]] - at[o[0]], at[o[2]] - at[o[0]]));
        const double flat = length(line);
        if (flat < 1e-12) continue;
        line = line * (1.0 / flat);
        const uint32_t far = o[0] != one.a && o[0] != one.b ? o[0] : o[1] != one.a && o[1] != one.b ? o[1] : o[2];
        if (dot(line, at[far] - point) < 0.0) line = line * -1.0;
        shorter = shorter + line;
        if (std::abs(across) > 1e-3 * length(along)) shorter = shorter - facing * (dot(along, line) / across);
    }
    const double much = length(shorter);
    return much < 1e-9 ? Vec3{} : shorter * (1.0 / much);
}

// Wherever a side of one triangle goes through another triangle, the side is moved one way and the triangle the other,
// the way that makes the line along which the two pieces of cloth cross shorter. That line ends where it has no length
// left: the cloth is out.
void ClothContact::untangle(bool sewing, const Hand* hand, std::span<const double> lightness, std::span<Vec3> at) {
    constexpr double lessEager = 0.998;  // from one time to the next
    constexpr double outAtATime = 0.03;  // of a typical side
    if (!sewing && !movedIntoCloth(at)) return;
    std::ranges::fill(tangled_, char{0});
    const std::vector<Through> through = findThrough(at);
    // Cloth that does not come out (a seam holds it through other cloth, pulled tight) is moved less and less, and left
    // alone in the end: moved against what holds it, it would never rest.
    eagerness_ = sewing || through.empty() ? 1.0 : eagerness_ * lessEager;
    std::vector<Vec3> out(through.empty() ? 0 : at.size());
    for (const Through& one : through) {
        const std::array<uint32_t, 3>& t = faces_[one.face];
        const std::array<uint32_t, 5> who{one.a, one.b, t[0], t[1], t[2]};
        if (isUnder(hand, who)) continue;
        for (const uint32_t particle : who) tangled_[particle] = 1;
        const Vec3 way = wayOut(one, at);
        out[one.a] = out[one.a] + way;
        out[one.b] = out[one.b] + way;
        for (const uint32_t corner : t) out[corner] = out[corner] - way;
    }
    const double most = outAtATime * typicalSide_ * eagerness_;
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (lightness[i] == 0.0) continue;
        const double asked = length(out[i]);
        if (asked > 1e-9) at[i] = at[i] + out[i] * (most / std::max(asked, 1.0));
    }
    untangledAt_.assign(at.begin(), at.end());
}

// The nearest cloth is the nearest of the pairs listed or, if none of them is nearer, what is not listed.
void ClothContact::findRoom(bool sewing, const Hand* hand, std::span<const Vec3> at) {
    constexpr double partOfTheWay = 0.45;  // to the nearest cloth: two that come towards each other still do not meet
    apart_.resize(near_.size());
    nearest_.resize(near_.size());
    // Measured on all the cores, then gone through in the pairs' order.
    inStretches(near_.size(), [&](std::size_t from, std::size_t to, std::size_t) {
        for (std::size_t n = from; n < to; ++n) {
            const std::array<uint32_t, 4>& who = near_[n];
            const bool sides = nearSides_[n] != 0;
            apart_[n] = -1.0;
            if (isUnder(hand, who)) continue;
            // Cloth that goes through cloth is neither kept from it nor pushed off it: which way is out is not known
            // from how near the two are.
            if ((tangled_[who[0]] || (sides && tangled_[who[1]])) && (tangled_[who[2]] || tangled_[who[3]] || (!sides && tangled_[who[1]]))) continue;
            const Nearest nearest = nearestOf(Touch{who, sides}, at);
            apart_[n] = nearest.apart;
            nearest_[n] = nearest.share;
        }
    });
    room_.assign(at.size(), unlistedBeyond_);
    couldTouch_.clear();
    for (std::size_t n = 0; n < near_.size(); ++n) {
        const double apart = apart_[n];
        if (apart < 0.0) continue;
        for (const uint32_t particle : near_[n]) room_[particle] = std::min(room_[particle], apart);
        if (apart < nearTouching_[n] + nearlyTouching) couldTouch_.push_back({near_[n], nearest_[n], nearTouching_[n]});
    }
    // While seams are drawn shut cloth is not held back: a seam brings its cloth past other cloth, and what could not
    // follow would stay behind, stretched.
    for (double& room : room_) room = sewing ? std::numeric_limits<double>::infinity() : room * partOfTheWay;
    roomFrom_.assign(at.begin(), at.end());
}

void ClothContact::keepInRoom(std::span<Vec3> at) const {
    for (std::size_t i = 0; i < at.size(); ++i) {
        const Vec3 gone = at[i] - roomFrom_[i];
        const double squared = dot(gone, gone);
        if (squared > room_[i] * room_[i]) at[i] = roomFrom_[i] + gone * (room_[i] / std::sqrt(squared));
    }
}

void ClothContact::pushApart(const Hand* hand, std::span<const double> lightness, std::span<const double> friction, std::span<const Vec3> before, std::span<Vec3> at, std::span<Vec3> pushed) const {
    // The particle a hand holds gives way as if it were free: a hand does not press cloth through cloth.
    const auto lightnessOf = [&](uint32_t particle) { return hand && hand->particle == particle ? hand->lightness : lightness[particle]; };
    for (const Touching& one : couldTouch_) {
        const std::array<uint32_t, 4>& who = one.who;
        const std::array<double, 4>& share = one.share;
        const Vec3 between = at[who[0]] * share[0] + at[who[1]] * share[1] + at[who[2]] * share[2] + at[who[3]] * share[3];
        const double squared = dot(between, between);
        if (squared >= one.least * one.least || squared < 1e-18) continue;
        const std::array<double, 4> light{lightnessOf(who[0]), lightnessOf(who[1]), lightnessOf(who[2]), lightnessOf(who[3])};
        double whole = 0.0;
        for (std::size_t k = 0; k < 4; ++k) whole += light[k] * share[k] * share[k];
        if (whole <= 0.0) continue;
        const double apart = std::sqrt(squared);
        const Vec3 away = between * (1.0 / apart);
        const double depth = one.least - apart;
        // How the two have slid past each other in this sub-step, across the way they are pushed.
        Vec3 slid{};
        for (std::size_t k = 0; k < 4; ++k) slid = slid + (at[who[k]] - before[who[k]]) * share[k];
        slid = slid - away * dot(slid, away);
        const double far = length(slid);
        // The first particle is of the one cloth and the last of the other, whichever way the two meet.
        const double rubs = (friction[who[0]] + friction[who[3]]) / 2.0;
        const Vec3 push = away * depth - (far > 1e-12 ? slid * (std::min(far, rubs * depth) / far) : Vec3{});
        for (std::size_t k = 0; k < 4; ++k) {
            at[who[k]] = at[who[k]] + push * (light[k] * share[k] / whole);
            pushed[who[k]] = pushed[who[k]] + away * (depth * light[k] * share[k] / whole);
        }
    }
}

} // namespace twintailor::sim::xpbd
