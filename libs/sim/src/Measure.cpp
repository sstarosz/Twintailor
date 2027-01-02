#include "twintailor/sim/Measure.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <numbers>
#include <optional>
#include <queue>
#include <span>
#include <unordered_map>

#include "twintailor/core/Avatar.h"
#include "twintailor/core/Measurement.h"
#include "twintailor/core/Units.h"

namespace twintailor::sim {

namespace {

constexpr double smoothing = 2.0_cm;  // the surface's direction at a spot is taken from this far around

bool there(const BodySurface& body,
           std::uint32_t triangle) {
    return triangle < body.triangles.size() &&
           std::ranges::all_of(body.triangles[triangle], [&](std::uint32_t i) { return i < body.points.size(); });
}

// Which way the surface faces around a place: the faces near it, weighted by their area.
Vec3 outwardAt(const BodySurface& body,
               Vec3 at,
               Vec3 face) {
    Vec3 sum = face;
    for (const auto& [a, b, c] : body.triangles) {
        const Vec3 p = body.points[a];
        if (std::abs(p.x - at.x) > smoothing || std::abs(p.y - at.y) > smoothing || std::abs(p.z - at.z) > smoothing) {
            continue;
        }
        const Vec3 area = cross(body.points[b] - p, body.points[c] - p);
        if (dot(area, face) > 0.0) {
            sum = sum + area;  // not the far side of something thin
        }
    }
    return normalized(sum);
}

// A crossing of the cutting plane, to know it again from the triangle beside it.
struct Place {
    long long x, y, z;
    friend bool operator==(const Place&,
                           const Place&) = default;
};
struct PlaceHash {
    std::size_t operator()(const Place& p) const {
        const auto mix = [](std::size_t seed, long long v) { return seed * 1099511628211ULL ^ static_cast<std::size_t>(v); };
        return mix(mix(mix(14695981039346656037ULL, p.x), p.y), p.z);
    }
};

// The loop the surface makes where the plane through `at` that faces along `across` cuts it: the one
// that passes `at`, drawn tight round its outside.
Tape cutThrough(const BodySurface& body,
                Vec3 at,
                Vec3 across) {
    std::vector<double> side(body.points.size());
    std::ranges::transform(body.points, side.begin(), [&](Vec3 p) { return dot(p - at, across); });

    // The pieces of the cut, one in each triangle the plane goes through, joined where they meet.
    std::unordered_map<Place, std::size_t, PlaceHash> known;
    std::vector<Vec3> ends;
    std::vector<std::size_t> joined;
    const auto root = [&](std::size_t i) {
        while (joined[i] != i) {
            i = joined[i] = joined[joined[i]];
        }
        return i;
    };
    const auto end = [&](Vec3 p) {
        constexpr double fine = 1e5;  // two crossings closer than this share of a cm are one
        const auto [found, added] =
            known.try_emplace(Place{std::llround(p.x * fine), std::llround(p.y * fine), std::llround(p.z * fine)}, ends.size());
        if (added) {
            ends.push_back(p);
            joined.push_back(found->second);
        }
        return found->second;
    };
    std::optional<std::size_t> here;  // an end of the piece nearest `at`
    double nearest = 0.0;
    for (const auto& triangle : body.triangles) {
        if (triangle[0] >= side.size() || triangle[1] >= side.size() || triangle[2] >= side.size()) {
            continue;
        }
        const bool a = side[triangle[0]] >= 0.0;
        const bool b = side[triangle[1]] >= 0.0;
        const bool c = side[triangle[2]] >= 0.0;
        if (a == b && b == c) {
            continue;
        }
        std::array<Vec3, 2> crossing{};
        std::size_t found = 0;
        for (std::size_t i = 0; i < 3 && found < 2; ++i) {
            std::uint32_t from = triangle[i];
            std::uint32_t to = triangle[(i + 1) % 3];
            if ((side[from] >= 0.0) == (side[to] >= 0.0)) {
                continue;
            }
            if (side[from] < 0.0) {
                std::swap(from, to);  // the same way round from either triangle
            }
            crossing[found++] = body.points[from] + (body.points[to] - body.points[from]) * (side[from] / (side[from] - side[to]));
        }
        const std::size_t first = end(crossing[0]);
        const std::size_t second = end(crossing[1]);
        joined[root(first)] = root(second);
        const Vec3 along = crossing[1] - crossing[0];
        const double squared = dot(along, along);
        const double t = squared > 0.0 ? std::clamp(dot(at - crossing[0], along) / squared, 0.0, 1.0) : 0.0;
        if (const double off = length(at - crossing[0] - along * t); !here || off < nearest) {
            here = first, nearest = off;
        }
    }
    Tape tape;
    if (!here) {
        return tape;
    }

    // The outside of the loop that passes the spot, in the plane's own two directions.
    const Vec3 helper = std::abs(across.y) < 0.9 ? Vec3{0.0, 1.0, 0.0} : Vec3{1.0, 0.0, 0.0};
    const Vec3 u = normalized(cross(helper, across));
    const Vec3 w = cross(across, u);
    struct Flat {
        double x, y;
        Vec3 at;
    };
    std::vector<Flat> loop;
    const std::size_t whole = root(*here);
    for (std::size_t i = 0; i < ends.size(); ++i) {
        if (root(i) == whole) {
            loop.push_back({dot(ends[i] - at, u), dot(ends[i] - at, w), ends[i]});
        }
    }
    std::ranges::sort(loop, [](const Flat& a, const Flat& b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    const auto turnsRight = [](const Flat& o, const Flat& a, const Flat& b) {
        return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x) <= 0.0;
    };
    std::vector<Flat> hull;
    for (int pass = 0; pass < 2; ++pass) {  // below from left to right, then above from right to left
        const std::size_t base = hull.size();
        for (const Flat& p : loop) {
            while (hull.size() >= base + 2 && turnsRight(hull[hull.size() - 2], hull.back(), p)) {
                hull.pop_back();
            }
            hull.push_back(p);
        }
        hull.pop_back();  // where the next pass begins
        std::ranges::reverse(loop);
    }
    tape.round.reserve(hull.size());
    for (const Flat& p : hull) {
        tape.round.push_back(p.at);
    }
    for (std::size_t i = 0; i < tape.round.size(); ++i) {
        tape.length += length(tape.round[(i + 1) % tape.round.size()] - tape.round[i]);
    }
    return tape;
}

}  // namespace

std::optional<Vec3> placeOf(const BodySurface& body,
                            const SurfaceSpot& spot) {
    if (!there(body, spot.triangle)) {
        return std::nullopt;
    }
    const auto [a, b, c] = body.triangles[spot.triangle];
    const Vec3 first = body.points[a];
    return first + (body.points[b] - first) * spot.u + (body.points[c] - first) * spot.v;
}

std::optional<Tape> tapeRound(const BodySurface& body,
                              const SurfaceSpot& spot,
                              TapeLie lie) {
    const std::optional<Vec3> at = placeOf(body, spot);
    if (!at) {
        return std::nullopt;
    }
    if (lie == TapeLie::Level) {
        Tape level = cutThrough(body, *at, {0.0, 1.0, 0.0});
        if (level.round.size() < 3) {
            return std::nullopt;
        }
        return level;
    }
    const auto [a, b, c] = body.triangles[spot.triangle];
    const Vec3 face = normalized(cross(body.points[b] - body.points[a], body.points[c] - body.points[a]));
    const Vec3 outward = outwardAt(body, *at, face);
    // Every plane that holds that direction faces along some way in the surface: the one with the
    // shortest tape is tried every few degrees, and then finer around the best.
    const Vec3 helper = std::abs(outward.y) < 0.9 ? Vec3{0.0, 1.0, 0.0} : Vec3{1.0, 0.0, 0.0};
    const Vec3 one = normalized(cross(helper, outward));
    const Vec3 other = cross(outward, one);
    std::optional<Tape> best;
    double bestTurn = 0.0;
    const auto tryAt = [&](double degrees) {
        const double turn = degrees * std::numbers::pi / 180.0;
        Tape tape = cutThrough(body, *at, one * std::cos(turn) + other * std::sin(turn));
        if (tape.round.size() >= 3 && (!best || tape.length < best->length)) {
            best = std::move(tape), bestTurn = degrees;
        }
    };
    constexpr int step = 6;  // degrees
    for (int degrees = 0; degrees < 180; degrees += step) {
        tryAt(degrees);
    }
    const double around = bestTurn;
    for (int off = -step + 1; off < step; ++off) {
        if (off != 0) {
            tryAt(around + off);
        }
    }
    return best;
}

std::optional<Tape> tapeThrough(const BodySurface& body,
                                const std::vector<SurfaceSpot>& spots,
                                TapeLie lie) {
    if (lie == TapeLie::Along) {
        return tapeAlong(body, spots);
    }
    if (spots.size() != 1) {
        return std::nullopt;
    }
    return tapeRound(body, spots.front(), lie);
}

//----------------------------------------------------------------------------
// How far it is along a body's skin between spots: the way a tape pulled taut over
// the surface lies. Found in two steps: a search over points on the triangles'
// edges (every edge is cut in a few), which finds the right way round the body
// to within a few per cent, and then each point is slid along its edge until the
// path is as short as it can be within the triangles it crosses.

namespace {

constexpr int fewestParts = 3;           // each edge is cut into this many pieces for the search at least,
constexpr double longestPiece = 1.5_cm;  // and into more if it is long: no piece is longer than this
constexpr int mostParts = 200;
constexpr std::size_t mostNodes = 4'000'000;  // a search that has looked at this many points gives up
constexpr int mostSweeps = 400;               // times every point is slid along its edge
constexpr double settled = 1e-7_cm;           // sliding has stopped when no point moves more than this
constexpr std::uint32_t nowhere = 0xFFFFFFFFU;

double apart(Vec3 a,
             Vec3 b) {
    return length(a - b);
}

// The triangles that meet at each point of the body.
class Around {
public:
    explicit Around(const BodySurface& body) : m_body(body), m_first(body.points.size() + 1, 0) {
        const auto usable = [&](const std::array<std::uint32_t, 3>& t) {
            return std::ranges::all_of(t, [&](std::uint32_t i) { return i < body.points.size(); });
        };
        for (const auto& t : body.triangles) {
            if (usable(t)) {
                for (const std::uint32_t i : t) {
                    ++m_first[i + 1];
                }
            }
        }
        for (std::size_t i = 0; i < body.points.size(); ++i) {
            m_first[i + 1] += m_first[i];
        }
        m_around.resize(m_first.back());
        std::vector<std::uint32_t> next(m_first.begin(), m_first.end() - 1);
        for (std::uint32_t t = 0; t < body.triangles.size(); ++t) {
            if (usable(body.triangles[t])) {
                for (const std::uint32_t i : body.triangles[t]) {
                    m_around[next[i]++] = t;
                }
            }
        }
    }
    // The triangles of a point.
    std::span<const std::uint32_t> of(std::uint32_t point) const {
        return {m_around.data() + m_first[point], m_around.data() + m_first[point + 1]};
    }
    // The triangles that have both points: the one or two beside an edge.
    template <class Each>
    void beside(std::uint32_t a,
                std::uint32_t b,
                const Each& each) const {
        for (const std::uint32_t t : of(a)) {
            if (std::ranges::contains(m_body.triangles[t], b)) {
                each(t);
            }
        }
    }

private:
    const BodySurface& m_body;
    std::vector<std::uint32_t> m_first, m_around;
};

// A point of the search: a corner of the body, or the k-th cut of the edge between two (a below b).
struct Key {
    std::uint32_t a = 0, b = 0;
    std::uint8_t k = 0;
    friend bool operator==(const Key&,
                           const Key&) = default;
    bool corner() const { return a == b; }
};
struct KeyHash {
    std::size_t operator()(const Key& key) const {
        return (static_cast<std::size_t>(key.a) * 0x9E3779B97F4A7C15ULL) ^ (static_cast<std::size_t>(key.b) * 0xC2B2AE3D27D4EB4FULL) ^
               key.k;
    }
};

// How many pieces the edge between two points is cut into.
int partsOf(const BodySurface& body,
            std::uint32_t a,
            std::uint32_t b) {
    return std::clamp(static_cast<int>(std::ceil(apart(body.points[a], body.points[b]) / longestPiece)), fewestParts, mostParts);
}

Key cornerOf(std::uint32_t point) { return {point, point, 0}; }
Key cutOf(const BodySurface& body,
          std::uint32_t one,
          std::uint32_t other,
          int k) {
    return one < other ? Key{one, other, static_cast<std::uint8_t>(k)}
                       : Key{other, one, static_cast<std::uint8_t>(partsOf(body, one, other) - k)};
}

Vec3 placeOfKey(const BodySurface& body,
                const Key& key) {
    if (key.corner()) {
        return body.points[key.a];
    }
    return body.points[key.a] + (body.points[key.b] - body.points[key.a]) * (static_cast<double>(key.k) / partsOf(body, key.a, key.b));
}

// Every point of the search on a triangle's outline.
template <class Each>
void outlineOf(const BodySurface& body,
               const std::array<std::uint32_t, 3>& triangle,
               const Each& each) {
    for (std::size_t i = 0; i < 3; ++i) {
        each(cornerOf(triangle[i]));
        const std::uint32_t one = triangle[i];
        const std::uint32_t other = triangle[(i + 1) % 3];
        const int parts = partsOf(body, one, other);
        for (int k = 1; k < parts; ++k) {
            each(cutOf(body, one, other, k));
        }
    }
}

bool onOutline(const Key& key,
               const std::array<std::uint32_t, 3>& triangle) {
    const auto has = [&](std::uint32_t point) { return std::ranges::contains(triangle, point); };
    return has(key.a) && has(key.b);
}

// The shortest way along the skin from `start` in one triangle to `goal` in another, as the points it
// goes through; none if the two are not joined by the surface, or the search is too long.
std::optional<std::vector<Vec3>> shortestWay(const BodySurface& body,
                                             const Around& around,
                                             std::uint32_t startTriangle,
                                             Vec3 start,
                                             std::uint32_t goalTriangle,
                                             Vec3 goal) {
    if (startTriangle == goalTriangle) {
        return std::vector<Vec3>{start, goal};
    }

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
    constexpr std::uint32_t startNode = 0;
    constexpr std::uint32_t goalNode = 1;

    using Entry = std::pair<double, std::uint32_t>;  // the way so far plus the way left as the crow flies, and the node
    std::priority_queue<Entry, std::vector<Entry>, std::greater<>> open;
    const auto reach = [&](std::uint32_t to, std::uint32_t via, double length) {
        if (reached[via] + length >= reached[to]) {
            return;
        }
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
        if (now == goalNode) {
            break;
        }
        if (cost - (apart(at[now], goal)) > reached[now] + 1e-9) {
            continue;  // a longer way to a point already reached
        }
        if (keys.size() > mostNodes) {
            return std::nullopt;
        }
        const Key key = keys[now];
        if (onOutline(key, goalCorners)) {
            reach(goalNode, now, apart(at[now], goal));
        }
        const auto spread = [&](std::uint32_t triangle) {
            outlineOf(body, body.triangles[triangle], [&](const Key& other) {
                if (other == key) {
                    return;
                }
                const std::uint32_t to = node(other);
                reach(to, now, apart(at[now], at[to]));
            });
        };
        if (key.corner()) {
            for (const std::uint32_t triangle : around.of(key.a)) {
                spread(triangle);
            }
        } else {
            around.beside(key.a, key.b, spread);
        }
    }
    if (reached[goalNode] == std::numeric_limits<double>::infinity()) {
        return std::nullopt;
    }

    std::vector<std::uint32_t> way;
    for (std::uint32_t n = goalNode; n != nowhere; n = from[n]) {
        way.push_back(n);
    }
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
            const std::optional<std::pair<Vec3, Vec3>>& along = edge[i];
            if (!along) {
                continue;
            }
            const auto& [one, other] = *along;
            const auto cost = [&](double t) {
                const Vec3 p = one + (other - one) * t;
                return apart(points[i - 1], p) + apart(p, points[i + 1]);
            };
            double low = 0.0;
            double high = 1.0;
            for (int step = 0; step < 40; ++step) {
                const double a = low + (high - low) / 3.0;
                const double b = high - (high - low) / 3.0;
                if (cost(a) < cost(b)) {
                    high = b;
                } else {
                    low = a;
                }
            }
            const Vec3 slid = one + (other - one) * ((low + high) / 2.0);
            moved = std::max(moved, apart(slid, points[i]));
            points[i] = slid;
        }
        if (moved < settled) {
            break;
        }
    }
    return points;
}

}  // namespace

std::optional<Tape> tapeAlong(const BodySurface& body,
                              const std::vector<SurfaceSpot>& spots) {
    if (spots.size() < 2) {
        return std::nullopt;
    }
    std::vector<Vec3> places;
    for (const SurfaceSpot& spot : spots) {
        const std::optional<Vec3> at = placeOf(body, spot);
        if (!at) {
            return std::nullopt;
        }
        places.push_back(*at);
    }
    const Around around(body);
    Tape tape;
    tape.closed = false;
    for (std::size_t i = 0; i + 1 < spots.size(); ++i) {
        const std::optional<std::vector<Vec3>> way =
            shortestWay(body, around, spots[i].triangle, places[i], spots[i + 1].triangle, places[i + 1]);
        if (!way) {
            return std::nullopt;
        }
        for (std::size_t p = 0; p < way->size(); ++p) {
            if (i > 0 && p == 0) {
                continue;  // the spot the last piece ended at
            }
            if (!tape.round.empty()) {
                tape.length += apart(tape.round.back(), (*way)[p]);
            }
            tape.round.push_back((*way)[p]);
        }
    }
    return tape;
}

}  // namespace twintailor::sim
