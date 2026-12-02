// How far it is along a body's skin between spots: the way a tape pulled taut over
// the surface lies. Found in two steps: a search over points on the triangles'
// edges (every edge is cut in a few), which finds the right way round the body
// to within a few per cent, and then each point is slid along its edge until the
// path is as short as it can be within the triangles it crosses.

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <optional>
#include <queue>
#include <span>
#include <unordered_map>

#include "twintailor/sim/Measure.h"

namespace twintailor::sim {

namespace {

constexpr int fewestParts = 3;                    // each edge is cut into this many pieces for the search at least,
constexpr double longestPiece = 1.5;              // cm, and into more if it is long: no piece is longer than this
constexpr int mostParts = 200;
constexpr std::size_t mostNodes = 4'000'000;      // a search that has looked at this many points gives up
constexpr int mostSweeps = 400;                   // times every point is slid along its edge
constexpr double settled = 1e-7;                  // cm: sliding has stopped when no point moves more than this
constexpr std::uint32_t nowhere = 0xFFFFFFFFU;

double apart(Vec3 a, Vec3 b) { return length(a - b); }

// The triangles that meet at each point of the body.
class Around {
public:
    explicit Around(const BodySurface& body) : body_(body), first_(body.points.size() + 1, 0) {
        const auto usable = [&](const std::array<std::uint32_t, 3>& t) { return std::ranges::all_of(t, [&](std::uint32_t i) { return i < body.points.size(); }); };
        for (const auto& t : body.triangles)
            if (usable(t))
                for (const std::uint32_t i : t) ++first_[i + 1];
        for (std::size_t i = 0; i < body.points.size(); ++i) first_[i + 1] += first_[i];
        around_.resize(first_.back());
        std::vector<std::uint32_t> next(first_.begin(), first_.end() - 1);
        for (std::uint32_t t = 0; t < body.triangles.size(); ++t)
            if (usable(body.triangles[t]))
                for (const std::uint32_t i : body.triangles[t]) around_[next[i]++] = t;
    }
    // The triangles of a point.
    std::span<const std::uint32_t> of(std::uint32_t point) const { return {around_.data() + first_[point], around_.data() + first_[point + 1]}; }
    // The triangles that have both points: the one or two beside an edge.
    template <class Each>
    void beside(std::uint32_t a, std::uint32_t b, const Each& each) const {
        for (const std::uint32_t t : of(a))
            if (std::ranges::contains(body_.triangles[t], b)) each(t);
    }

private:
    const BodySurface& body_;
    std::vector<std::uint32_t> first_, around_;
};

// A point of the search: a corner of the body, or the k-th cut of the edge between two (a below b).
struct Key {
    std::uint32_t a = 0, b = 0;
    std::uint8_t k = 0;
    friend bool operator==(const Key&, const Key&) = default;
    bool corner() const { return a == b; }
};
struct KeyHash {
    std::size_t operator()(const Key& key) const {
        return (static_cast<std::size_t>(key.a) * 0x9E3779B97F4A7C15ULL) ^ (static_cast<std::size_t>(key.b) * 0xC2B2AE3D27D4EB4FULL) ^ key.k;
    }
};

// How many pieces the edge between two points is cut into.
int partsOf(const BodySurface& body, std::uint32_t a, std::uint32_t b) {
    return std::clamp(static_cast<int>(std::ceil(apart(body.points[a], body.points[b]) / longestPiece)), fewestParts, mostParts);
}

Key cornerOf(std::uint32_t point) { return {point, point, 0}; }
Key cutOf(const BodySurface& body, std::uint32_t one, std::uint32_t other, int k) {
    return one < other ? Key{one, other, static_cast<std::uint8_t>(k)} : Key{other, one, static_cast<std::uint8_t>(partsOf(body, one, other) - k)};
}

Vec3 placeOfKey(const BodySurface& body, const Key& key) {
    if (key.corner()) return body.points[key.a];
    return body.points[key.a] + (body.points[key.b] - body.points[key.a]) * (static_cast<double>(key.k) / partsOf(body, key.a, key.b));
}

// Every point of the search on a triangle's outline.
template <class Each>
void outlineOf(const BodySurface& body, const std::array<std::uint32_t, 3>& triangle, const Each& each) {
    for (std::size_t i = 0; i < 3; ++i) {
        each(cornerOf(triangle[i]));
        const std::uint32_t one = triangle[i], other = triangle[(i + 1) % 3];
        const int parts = partsOf(body, one, other);
        for (int k = 1; k < parts; ++k) each(cutOf(body, one, other, k));
    }
}

bool onOutline(const Key& key, const std::array<std::uint32_t, 3>& triangle) {
    const auto has = [&](std::uint32_t point) { return std::ranges::contains(triangle, point); };
    return has(key.a) && has(key.b);
}

// The shortest way along the skin from `start` in one triangle to `goal` in another, as the points it
// goes through; none if the two are not joined by the surface, or the search is too long.
std::optional<std::vector<Vec3>> shortestWay(const BodySurface& body, const Around& around, std::uint32_t startTriangle, Vec3 start, std::uint32_t goalTriangle, Vec3 goal) {
    if (startTriangle == goalTriangle) return std::vector<Vec3>{start, goal};

    std::unordered_map<Key, std::uint32_t, KeyHash> known;
    std::vector<Key> keys;
    std::vector<Vec3> at;
    std::vector<double> reached;
    std::vector<std::uint32_t> from;
    const auto node = [&](const Key& key) {
        const auto [found, added] = known.try_emplace(key, static_cast<std::uint32_t>(keys.size()));
        if (added) {
            keys.push_back(key);
            at.push_back(placeOfKey(body, key));
            reached.push_back(std::numeric_limits<double>::infinity());
            from.push_back(nowhere);
        }
        return found->second;
    };
    // The start and the goal are nodes of their own, the first two.
    keys.assign(2, Key{nowhere, nowhere, 0});
    at = {start, goal};
    reached = {0.0, std::numeric_limits<double>::infinity()};
    from.assign(2, nowhere);
    constexpr std::uint32_t startNode = 0, goalNode = 1;

    using Entry = std::pair<double, std::uint32_t>;  // the way so far plus the way left as the crow flies, and the node
    std::priority_queue<Entry, std::vector<Entry>, std::greater<>> open;
    const auto reach = [&](std::uint32_t to, std::uint32_t via, double length) {
        if (reached[via] + length >= reached[to]) return;
        reached[to] = reached[via] + length;
        from[to] = via;
        open.emplace(reached[to] + (to == goalNode ? 0.0 : apart(at[to], goal)), to);
    };
    outlineOf(body, body.triangles[startTriangle], [&](const Key& key) {
        const std::uint32_t to = node(key);
        reach(to, startNode, apart(start, at[to]));
    });

    const std::array<std::uint32_t, 3>& goalCorners = body.triangles[goalTriangle];
    while (!open.empty()) {
        const auto [cost, now] = open.top();
        open.pop();
        if (now == goalNode) break;
        if (cost - (apart(at[now], goal)) > reached[now] + 1e-9) continue;  // a longer way to a point already reached
        if (keys.size() > mostNodes) return std::nullopt;
        const Key key = keys[now];
        if (onOutline(key, goalCorners)) reach(goalNode, now, apart(at[now], goal));
        const auto spread = [&](std::uint32_t triangle) {
            outlineOf(body, body.triangles[triangle], [&](const Key& other) {
                if (other == key) return;
                const std::uint32_t to = node(other);
                reach(to, now, apart(at[now], at[to]));
            });
        };
        if (key.corner()) {
            for (const std::uint32_t triangle : around.of(key.a)) spread(triangle);
        } else {
            around.beside(key.a, key.b, spread);
        }
    }
    if (reached[goalNode] == std::numeric_limits<double>::infinity()) return std::nullopt;

    std::vector<std::uint32_t> way;
    for (std::uint32_t n = goalNode; n != nowhere; n = from[n]) way.push_back(n);
    std::ranges::reverse(way);

    // Each point of the way that lies on an edge is slid along it, to where the way through it is shortest. The
    // pieces on either side stay within the triangles that share the edge, so the way stays on the surface.
    std::vector<Vec3> points;
    std::vector<std::optional<std::pair<Vec3, Vec3>>> edge;  // for each point, the edge it slides along
    for (const std::uint32_t n : way) {
        points.push_back(at[n]);
        const Key& key = keys[n];
        edge.push_back(n >= 2 && !key.corner() ? std::optional(std::pair{body.points[key.a], body.points[key.b]}) : std::nullopt);
    }
    for (int sweep = 0; sweep < mostSweeps; ++sweep) {
        double moved = 0.0;
        for (std::size_t i = 1; i + 1 < points.size(); ++i) {
            if (!edge[i]) continue;
            const auto& [one, other] = *edge[i];
            const auto cost = [&](double t) {
                const Vec3 p = one + (other - one) * t;
                return apart(points[i - 1], p) + apart(p, points[i + 1]);
            };
            double low = 0.0, high = 1.0;
            for (int step = 0; step < 40; ++step) {
                const double a = low + (high - low) / 3.0, b = high - (high - low) / 3.0;
                if (cost(a) < cost(b)) high = b;
                else low = a;
            }
            const Vec3 slid = one + (other - one) * ((low + high) / 2.0);
            moved = std::max(moved, apart(slid, points[i]));
            points[i] = slid;
        }
        if (moved < settled) break;
    }
    return points;
}

} // namespace

std::optional<Tape> tapeAlong(const BodySurface& body, const std::vector<SurfaceSpot>& spots) {
    if (spots.size() < 2) return std::nullopt;
    std::vector<Vec3> places;
    for (const SurfaceSpot& spot : spots) {
        const std::optional<Vec3> at = placeOf(body, spot);
        if (!at) return std::nullopt;
        places.push_back(*at);
    }
    const Around around(body);
    Tape tape;
    tape.closed = false;
    for (std::size_t i = 0; i + 1 < spots.size(); ++i) {
        const std::optional<std::vector<Vec3>> way = shortestWay(body, around, spots[i].triangle, places[i], spots[i + 1].triangle, places[i + 1]);
        if (!way) return std::nullopt;
        for (std::size_t p = 0; p < way->size(); ++p) {
            if (i > 0 && p == 0) continue;  // the spot the last piece ended at
            if (!tape.round.empty()) tape.length += apart(tape.round.back(), (*way)[p]);
            tape.round.push_back((*way)[p]);
        }
    }
    return tape;
}

} // namespace twintailor::sim
