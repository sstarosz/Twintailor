#include "twintailor/sim/Measure.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <unordered_map>

namespace twintailor::sim {

namespace {

constexpr double smoothing = 2.0;  // cm: the surface's direction at a spot is taken from this far around

bool there(const BodySurface& body, std::uint32_t triangle) {
    return triangle < body.triangles.size() && std::ranges::all_of(body.triangles[triangle], [&](std::uint32_t i) { return i < body.points.size(); });
}

// Which way the surface faces around a place: the faces near it, weighted by their area.
Vec3 outwardAt(const BodySurface& body, Vec3 at, Vec3 face) {
    Vec3 sum = face;
    for (const auto& [a, b, c] : body.triangles) {
        const Vec3 p = body.points[a];
        if (std::abs(p.x - at.x) > smoothing || std::abs(p.y - at.y) > smoothing || std::abs(p.z - at.z) > smoothing) continue;
        const Vec3 area = cross(body.points[b] - p, body.points[c] - p);
        if (dot(area, face) > 0.0) sum = sum + area;  // not the far side of something thin
    }
    return normalized(sum);
}

// A crossing of the cutting plane, to know it again from the triangle beside it.
struct Place {
    long long x, y, z;
    friend bool operator==(const Place&, const Place&) = default;
};
struct PlaceHash {
    std::size_t operator()(const Place& p) const {
        const auto mix = [](std::size_t seed, long long v) { return seed * 1099511628211ULL ^ static_cast<std::size_t>(v); };
        return mix(mix(mix(14695981039346656037ULL, p.x), p.y), p.z);
    }
};

// The loop the surface makes where the plane through `at` that faces along `across` cuts it: the one
// that passes `at`, drawn tight round its outside.
Tape cutThrough(const BodySurface& body, Vec3 at, Vec3 across) {
    std::vector<double> side(body.points.size());
    std::ranges::transform(body.points, side.begin(), [&](Vec3 p) { return dot(p - at, across); });

    // The pieces of the cut, one in each triangle the plane goes through, joined where they meet.
    std::unordered_map<Place, std::size_t, PlaceHash> known;
    std::vector<Vec3> ends;
    std::vector<std::size_t> joined;
    const auto root = [&](std::size_t i) {
        while (joined[i] != i) i = joined[i] = joined[joined[i]];
        return i;
    };
    const auto end = [&](Vec3 p) {
        constexpr double fine = 1e5;  // two crossings closer than this share of a cm are one
        const auto [found, added] = known.try_emplace(Place{std::llround(p.x * fine), std::llround(p.y * fine), std::llround(p.z * fine)}, ends.size());
        if (added) {
            ends.push_back(p);
            joined.push_back(found->second);
        }
        return found->second;
    };
    std::optional<std::size_t> here;  // an end of the piece nearest `at`
    double nearest = 0.0;
    for (const auto& triangle : body.triangles) {
        if (triangle[0] >= side.size() || triangle[1] >= side.size() || triangle[2] >= side.size()) continue;
        const bool a = side[triangle[0]] >= 0.0, b = side[triangle[1]] >= 0.0, c = side[triangle[2]] >= 0.0;
        if (a == b && b == c) continue;
        std::array<Vec3, 2> crossing{};
        std::size_t found = 0;
        for (std::size_t i = 0; i < 3 && found < 2; ++i) {
            std::uint32_t from = triangle[i], to = triangle[(i + 1) % 3];
            if ((side[from] >= 0.0) == (side[to] >= 0.0)) continue;
            if (side[from] < 0.0) std::swap(from, to);  // the same way round from either triangle
            crossing[found++] = body.points[from] + (body.points[to] - body.points[from]) * (side[from] / (side[from] - side[to]));
        }
        const std::size_t first = end(crossing[0]), second = end(crossing[1]);
        joined[root(first)] = root(second);
        const Vec3 along = crossing[1] - crossing[0];
        const double squared = dot(along, along);
        const double t = squared > 0.0 ? std::clamp(dot(at - crossing[0], along) / squared, 0.0, 1.0) : 0.0;
        if (const double off = length(at - crossing[0] - along * t); !here || off < nearest) here = first, nearest = off;
    }
    Tape tape;
    if (!here) return tape;

    // The outside of the loop that passes the spot, in the plane's own two directions.
    const Vec3 helper = std::abs(across.y) < 0.9 ? Vec3{0.0, 1.0, 0.0} : Vec3{1.0, 0.0, 0.0};
    const Vec3 u = normalized(cross(helper, across)), w = cross(across, u);
    struct Flat {
        double x, y;
        Vec3 at;
    };
    std::vector<Flat> loop;
    const std::size_t whole = root(*here);
    for (std::size_t i = 0; i < ends.size(); ++i)
        if (root(i) == whole) loop.push_back({dot(ends[i] - at, u), dot(ends[i] - at, w), ends[i]});
    std::ranges::sort(loop, [](const Flat& a, const Flat& b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    const auto turnsRight = [](const Flat& o, const Flat& a, const Flat& b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x) <= 0.0; };
    std::vector<Flat> hull;
    for (int pass = 0; pass < 2; ++pass) {  // below from left to right, then above from right to left
        const std::size_t base = hull.size();
        for (const Flat& p : loop) {
            while (hull.size() >= base + 2 && turnsRight(hull[hull.size() - 2], hull.back(), p)) hull.pop_back();
            hull.push_back(p);
        }
        hull.pop_back();  // where the next pass begins
        std::ranges::reverse(loop);
    }
    tape.round.reserve(hull.size());
    for (const Flat& p : hull) tape.round.push_back(p.at);
    for (std::size_t i = 0; i < tape.round.size(); ++i) tape.length += length(tape.round[(i + 1) % tape.round.size()] - tape.round[i]);
    return tape;
}

} // namespace

std::optional<Vec3> placeOf(const BodySurface& body, const SurfaceSpot& spot) {
    if (!there(body, spot.triangle)) return std::nullopt;
    const auto [a, b, c] = body.triangles[spot.triangle];
    const Vec3 first = body.points[a];
    return first + (body.points[b] - first) * spot.u + (body.points[c] - first) * spot.v;
}

std::optional<Tape> tapeRound(const BodySurface& body, const SurfaceSpot& spot, TapeLie lie) {
    const std::optional<Vec3> at = placeOf(body, spot);
    if (!at) return std::nullopt;
    if (lie == TapeLie::Level) {
        Tape level = cutThrough(body, *at, {0.0, 1.0, 0.0});
        if (level.round.size() < 3) return std::nullopt;
        return level;
    }
    const auto [a, b, c] = body.triangles[spot.triangle];
    const Vec3 face = normalized(cross(body.points[b] - body.points[a], body.points[c] - body.points[a]));
    const Vec3 outward = outwardAt(body, *at, face);
    // Every plane that holds that direction faces along some way in the surface: the one with the
    // shortest tape is tried every few degrees, and then finer around the best.
    const Vec3 helper = std::abs(outward.y) < 0.9 ? Vec3{0.0, 1.0, 0.0} : Vec3{1.0, 0.0, 0.0};
    const Vec3 one = normalized(cross(helper, outward)), other = cross(outward, one);
    std::optional<Tape> best;
    double bestTurn = 0.0;
    const auto tryAt = [&](double degrees) {
        const double turn = degrees * std::numbers::pi / 180.0;
        Tape tape = cutThrough(body, *at, one * std::cos(turn) + other * std::sin(turn));
        if (tape.round.size() >= 3 && (!best || tape.length < best->length)) best = std::move(tape), bestTurn = degrees;
    };
    constexpr int step = 6;  // degrees
    for (int degrees = 0; degrees < 180; degrees += step) tryAt(degrees);
    const double around = bestTurn;
    for (int off = -step + 1; off < step; ++off)
        if (off != 0) tryAt(around + off);
    return best;
}

std::optional<Tape> tapeThrough(const BodySurface& body, const std::vector<SurfaceSpot>& spots, TapeLie lie) {
    if (lie == TapeLie::Along) return tapeAlong(body, spots);
    if (spots.size() != 1) return std::nullopt;
    return tapeRound(body, spots.front(), lie);
}

} // namespace twintailor::sim
