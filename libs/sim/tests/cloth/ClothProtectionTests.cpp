#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <numeric>
#include <random>
#include <span>
#include <utility>
#include <vector>

#include "Expect.h"
#include "Sheets.h"
#include "twintailor/cloth/NearCloth.h"
#include "twintailor/cloth/Protection.h"
#include "twintailor/core/Math.h"

using namespace twintailor;
using namespace twintailor::cloth;
using namespace twintailor::cloth::tests;

namespace {

// The check that the tests of protection trust: it has no code of the solver. Every particle goes straight from where it
// was to where it is, all in the same time.
struct Moved {
    std::vector<Vec3> from, to;
    std::vector<std::array<uint32_t, 3>> triangles;
    // Of each particle: the one it becomes on this way, where some are sewn together on it. None: each stays itself.
    std::vector<uint32_t> becomes{};
};

// What the check found. A crossing is a particle that is on the other side of the cloth after it met it, or two sides
// that went through each other. The rest is not one: it is told apart so that a test can say what it expects.
struct Met {
    std::size_t crossings = 0;
    std::size_t touches = 0;      // met and stayed on its side, ended on the cloth, or passed exactly over an open edge
    std::size_t separations = 0;  // began on the cloth and left it
    std::size_t inOnePlane = 0;   // went along in the plane of the other the whole way, and into it
    auto operator<=>(const Met&) const = default;
};

// The times in 0..1 at which a cubic that is `at` four even times (0, 1/3, 2/3, 1) is nothing, each once, also where it
// only touches nothing. None if it is nothing all the way: `allTheWayOut` says so.
std::vector<double> timesOfNothing(const std::array<double, 4>& at,
                                   bool& allTheWayOut) {
    const double largest = std::max({std::abs(at[0]), std::abs(at[1]), std::abs(at[2]), std::abs(at[3])});
    allTheWayOut = largest == 0.0;
    if (allTheWayOut) {
        return {};
    }
    // Through the four values: a + b t + c t² + d t³.
    const double a = at[0];
    const double b = (-11.0 * at[0] + 18.0 * at[1] - 9.0 * at[2] + 2.0 * at[3]) / 2.0;
    const double c = (18.0 * at[0] - 45.0 * at[1] + 36.0 * at[2] - 9.0 * at[3]) / 2.0;
    const double d = (-9.0 * at[0] + 27.0 * at[1] - 27.0 * at[2] + 9.0 * at[3]) / 2.0;
    const double nothing = 1e-12 * largest;
    const auto valueAt = [&](double t) {
        const double value = a + t * (b + t * (c + t * d));
        return std::abs(value) <= nothing ? 0.0 : value;
    };
    // Between the times at which it turns it goes one way: there a change of sign is one time, found by halving.
    std::vector<double> ends{0.0};
    if (const double under = 4.0 * c * c - 12.0 * b * d; d != 0.0 && under >= 0.0) {
        for (const double sign : {-1.0, 1.0}) {
            if (const double t = (-2.0 * c + sign * std::sqrt(under)) / (6.0 * d); t > 0.0 && t < 1.0) {
                ends.push_back(t);
            }
        }
    } else if (d == 0.0 && c != 0.0) {
        if (const double t = -b / (2.0 * c); t > 0.0 && t < 1.0) {
            ends.push_back(t);
        }
    }
    ends.push_back(1.0);
    std::ranges::sort(ends);
    std::vector<double> times;
    const auto add = [&](double t) {
        if (times.empty() || t - times.back() > 1e-12) {
            times.push_back(t);
        }
    };
    for (std::size_t i = 0; i + 1 < ends.size(); ++i) {
        double low = ends[i], high = ends[i + 1];
        const double atLow = valueAt(low), atHigh = valueAt(high);
        if (atLow == 0.0) {
            add(low);
        }
        if (atLow * atHigh < 0.0) {
            for (int halving = 0; halving < 80; ++halving) {
                const double middle = (low + high) / 2.0;
                (atLow * valueAt(middle) > 0.0 ? low : high) = middle;
            }
            add(high);
        }
        if (atHigh == 0.0 && i + 2 == ends.size()) {
            add(1.0);
        }
    }
    return times;
}

// The place of a triangle that is nearest to `p`.
Vec3 nearestOn(Vec3 p,
               Vec3 a,
               Vec3 b,
               Vec3 c) {
    const Vec3 ab = b - a, ac = c - a, ap = p - a;
    const double d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0.0 && d2 <= 0.0) {
        return a;
    }
    const Vec3 bp = p - b;
    const double d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0.0 && d4 <= d3) {
        return b;
    }
    if (const double vc = d1 * d4 - d3 * d2; vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) {
        return a + ab * (d1 / (d1 - d3));
    }
    const Vec3 cp = p - c;
    const double d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0.0 && d5 <= d6) {
        return c;
    }
    if (const double vb = d5 * d2 - d1 * d6; vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) {
        return a + ac * (d2 / (d2 - d6));
    }
    if (const double va = d3 * d6 - d5 * d4; va <= 0.0 && d4 - d3 >= 0.0 && d5 - d6 >= 0.0) {
        return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
    }
    const double va = d3 * d6 - d5 * d4, vb = d5 * d2 - d1 * d6, vc = d1 * d4 - d3 * d2;
    return a + ab * (vb / (va + vb + vc)) + ac * (vc / (va + vb + vc));
}

// What goes through what on the straight way of `moved`, of all particles, triangles and sides that share no particle.
// A particle that meets several triangles at once, at a side or a corner they share, has met the cloth once.
// O(particles x triangles + sides²).
Met whatMet(const Moved& moved) {
    const auto at = [&](uint32_t k, double t) { return moved.from[k] + (moved.to[k] - moved.from[k]) * t; };
    constexpr std::array<double, 4> even{0.0, 1.0 / 3.0, 2.0 / 3.0, 1.0};
    constexpr double within = 1e-9;
    constexpr int looks = 64;  // at a way that stays in one plane
    const auto one = [&](uint32_t k) { return moved.becomes.empty() ? k : moved.becomes[k]; };
    // The box that something is in all the way. Two whose boxes do not meet do not meet.
    struct Box {
        Vec3 low, high;
        bool meets(const Box& other) const {
            return low.x <= other.high.x && other.low.x <= high.x && low.y <= other.high.y && other.low.y <= high.y &&
                   low.z <= other.high.z && other.low.z <= high.z;
        }
    };
    const auto boxOf = [&](std::span<const uint32_t> particles) {
        Box box{moved.from[particles[0]], moved.from[particles[0]]};
        for (const uint32_t k : particles) {
            for (const Vec3 place : {moved.from[k], moved.to[k]}) {
                box.low = {std::min(box.low.x, place.x), std::min(box.low.y, place.y), std::min(box.low.z, place.z)};
                box.high = {std::max(box.high.x, place.x), std::max(box.high.y, place.y), std::max(box.high.z, place.z)};
            }
        }
        const Vec3 around{1e-6, 1e-6, 1e-6};
        return Box{box.low - around, box.high + around};
    };
    std::vector<Box> boxOfTriangle;
    for (const std::array<uint32_t, 3>& corners : moved.triangles) {
        boxOfTriangle.push_back(boxOf(corners));
    }
    using Side = std::array<uint32_t, 2>;
    const auto sideOf = [](uint32_t a, uint32_t b) { return Side{std::min(a, b), std::max(a, b)}; };
    // The triangles of each side, and the triangles turned so that neighbours face the same way.
    std::vector<std::pair<Side, uint32_t>> trianglesOfSides;
    for (uint32_t t = 0; t < moved.triangles.size(); ++t) {
        for (std::size_t i = 0; i < 3; ++i) {
            trianglesOfSides.push_back({sideOf(moved.triangles[t][i], moved.triangles[t][(i + 1) % 3]), t});
        }
    }
    std::ranges::sort(trianglesOfSides);
    const auto trianglesOf = [&](Side side) {
        return std::ranges::equal_range(trianglesOfSides, side, {}, &std::pair<Side, uint32_t>::first);
    };
    const auto goesAlong = [&](uint32_t t, Side side) {  // whether the triangle has the side from its lower particle to its higher
        for (std::size_t i = 0; i < 3; ++i) {
            if (moved.triangles[t][i] == side[0] && moved.triangles[t][(i + 1) % 3] == side[1]) {
                return true;
            }
        }
        return false;
    };
    std::vector<int> faces(moved.triangles.size(), 0);  // 1 as it is written, -1 the other way
    for (uint32_t first = 0; first < faces.size(); ++first) {
        if (faces[first] != 0) {
            continue;
        }
        faces[first] = 1;
        std::vector<uint32_t> toDo{first};
        while (!toDo.empty()) {
            const uint32_t t = toDo.back();
            toDo.pop_back();
            for (std::size_t i = 0; i < 3; ++i) {
                const Side side = sideOf(moved.triangles[t][i], moved.triangles[t][(i + 1) % 3]);
                for (const auto& [same, other] : trianglesOf(side)) {
                    if (faces[other] == 0) {
                        faces[other] = goesAlong(t, side) != goesAlong(other, side) ? faces[t] : -faces[t];
                        toDo.push_back(other);
                    }
                }
            }
        }
    }
    std::vector<std::uint8_t> onOpenEdge(moved.from.size(), 0);
    for (const auto& [side, t] : trianglesOfSides) {
        if (std::ranges::distance(trianglesOf(side)) == 1) {
            onOpenEdge[side[0]] = onOpenEdge[side[1]] = 1;
        }
    }
    Met met;
    struct Hit {
        double time = 0.0;
        uint32_t triangle = 0;
        bool onOpenEdge = false;
    };
    std::vector<Hit> hits;
    for (uint32_t p = 0; p < moved.from.size(); ++p) {
        hits.clear();
        const Box box = boxOf({&p, 1});
        for (uint32_t t = 0; t < moved.triangles.size(); ++t) {
            const auto [a, b, c] = moved.triangles[t];
            if (one(p) == one(a) || one(p) == one(b) || one(p) == one(c) || !box.meets(boxOfTriangle[t])) {
                continue;
            }
            // Where the particle is in the triangle's plane: on it if all three shares are 0 or more.
            const auto sharesAt = [&](double time) {
                const Vec3 ab = at(b, time) - at(a, time), ac = at(c, time) - at(a, time), ap = at(p, time) - at(a, time);
                const Vec3 normal = cross(ab, ac);
                const double whole = dot(normal, normal);
                const double u = dot(cross(ap, ac), normal) / whole, v = dot(cross(ab, ap), normal) / whole;
                return std::array<double, 3>{whole > 0.0 ? 1.0 - u - v : -1.0, u, v};
            };
            const auto onIt = [&](const std::array<double, 3>& shares) {
                return std::ranges::all_of(shares, [&](double share) { return share >= -within; });
            };
            std::array<double, 4> flat{};
            for (std::size_t i = 0; i < 4; ++i) {
                flat[i] = dot(at(p, even[i]) - at(a, even[i]), cross(at(b, even[i]) - at(a, even[i]), at(c, even[i]) - at(a, even[i])));
            }
            bool allTheWay = false;
            const std::vector<double> times = timesOfNothing(flat, allTheWay);
            if (allTheWay) {
                bool into = false;
                for (int look = 0; look <= looks; ++look) {
                    into = into || onIt(sharesAt(static_cast<double>(look) / looks));
                }
                met.inOnePlane += into ? 1 : 0;
                continue;
            }
            for (const double time : times) {
                const std::array<double, 3> shares = sharesAt(time);
                if (!onIt(shares)) {
                    continue;
                }
                // On an open edge: on a side that no other triangle has, or at a corner that is on one.
                bool open = false;
                for (std::size_t i = 0; i < 3; ++i) {
                    const uint32_t from = moved.triangles[t][(i + 1) % 3], to = moved.triangles[t][(i + 2) % 3];
                    if (shares[i] <= within) {  // on the side across corner i
                        open = open || std::ranges::distance(trianglesOf(sideOf(from, to))) == 1;
                    }
                    if (shares[i] >= 1.0 - within) {
                        open = open || onOpenEdge[moved.triangles[t][i]] != 0;
                    }
                }
                hits.push_back({time, t, open});
            }
        }
        std::ranges::sort(hits, {}, &Hit::time);
        // On which side of the triangles it met at once the particle is at another time: by the nearest of them.
        const auto sideAt = [&](std::span<const Hit> together, double time) {
            double nearest = std::numeric_limits<double>::infinity(), side = 0.0;
            for (const Hit& hit : together) {
                const auto [a, b, c] = moved.triangles[hit.triangle];
                const Vec3 on = nearestOn(at(p, time), at(a, time), at(b, time), at(c, time));
                const Vec3 off = at(p, time) - on;
                const double over = dot(off, cross(at(b, time) - at(a, time), at(c, time) - at(a, time))) * faces[hit.triangle];
                if (const double far = dot(off, off);
                    far < nearest - within || (far < nearest + within && std::abs(over) > std::abs(side))) {
                    nearest = std::min(nearest, far);
                    side = over;
                }
            }
            return side > 0.0 ? 1 : side < 0.0 ? -1 : 0;
        };
        for (std::size_t first = 0; first < hits.size();) {
            std::size_t last = first + 1;
            while (last < hits.size() && hits[last].time - hits[last - 1].time <= within) {
                ++last;
            }
            const std::span<const Hit> together(hits.data() + first, last - first);
            const double time = hits[first].time;
            const double before = (time + (first > 0 ? hits[first - 1].time : 0.0)) / 2.0;
            const double after = (hits[last - 1].time + (last < hits.size() ? hits[last].time : 1.0)) / 2.0;
            const int was = time <= within ? 0 : sideAt(together, before);
            const int is = hits[last - 1].time >= 1.0 - within ? 0 : sideAt(together, after);
            if (std::ranges::any_of(together, &Hit::onOpenEdge) || is == 0 || was == is) {
                ++met.touches;
            } else if (was == 0) {
                ++met.separations;
            } else {
                ++met.crossings;
            }
            first = last;
        }
    }
    // Two sides go through each other where they meet inside both. Where an end of one is on the other, a particle is
    // on a triangle, which is counted above.
    std::vector<Side> sides;
    for (const auto& [side, t] : trianglesOfSides) {
        if (sides.empty() || sides.back() != side) {
            sides.push_back(side);
        }
    }
    std::vector<Box> boxOfSide;
    for (const Side& side : sides) {
        boxOfSide.push_back(boxOf(side));
    }
    for (std::size_t i = 0; i < sides.size(); ++i) {
        for (std::size_t j = i + 1; j < sides.size(); ++j) {
            const auto [a, b] = sides[i];
            const auto [c, d] = sides[j];
            if (!boxOfSide[i].meets(boxOfSide[j]) || one(a) == one(c) || one(a) == one(d) || one(b) == one(c) || one(b) == one(d)) {
                continue;
            }
            // Where the two lines meet in their plane, as shares of each: a + s ab = c + r cd. Inside both or not.
            const auto insideBothAt = [&](double time) {
                const Vec3 ab = at(b, time) - at(a, time), cd = at(d, time) - at(c, time), ac = at(c, time) - at(a, time);
                const Vec3 normal = cross(ab, cd);
                const double whole = dot(normal, normal);
                const double s = dot(cross(ac, cd), normal) / whole, r = dot(cross(ac, ab), normal) / whole;
                return whole > within * dot(ab, ab) * dot(cd, cd) && s > within && s < 1.0 - within && r > within && r < 1.0 - within;
            };
            const auto flatAt = [&](double time) {
                return dot(at(c, time) - at(a, time), cross(at(b, time) - at(a, time), at(d, time) - at(c, time)));
            };
            const std::array<double, 4> flat{flatAt(even[0]), flatAt(even[1]), flatAt(even[2]), flatAt(even[3])};
            bool allTheWay = false;
            const std::vector<double> times = timesOfNothing(flat, allTheWay);
            if (allTheWay) {
                bool into = false;
                for (int look = 0; look <= looks; ++look) {
                    into = into || insideBothAt(static_cast<double>(look) / looks);
                }
                met.inOnePlane += into ? 1 : 0;
                continue;
            }
            for (std::size_t k = 0; k < times.size(); ++k) {
                if (!insideBothAt(times[k])) {
                    continue;
                }
                const double was = times[k] <= within ? 0.0 : flatAt((times[k] + (k > 0 ? times[k - 1] : 0.0)) / 2.0);
                const double is = times[k] >= 1.0 - within ? 0.0 : flatAt((times[k] + (k + 1 < times.size() ? times[k + 1] : 1.0)) / 2.0);
                if (is == 0.0 || was * is > 0.0) {
                    ++met.touches;
                } else if (was == 0.0) {
                    ++met.separations;
                } else {
                    ++met.crossings;
                }
            }
        }
    }
    return met;
}

// A triangle that lies flat at height 0, and one particle.
Moved particleAndTriangle(Vec3 from,
                          Vec3 to) {
    return {.from = {{0, 0, 0}, {4, 0, 0}, {0, 0, 4}, from}, .to = {{0, 0, 0}, {4, 0, 0}, {0, 0, 4}, to}, .triangles = {{0, 1, 2}}};
}

// A side along x at height 0 and one along z, each with a third particle far off to make a triangle.
Moved sideAndSide(Vec3 from,
                  Vec3 to) {
    const Vec3 far{0, -50, 0}, farToo{0, 80, 0};
    Moved moved{.from = {{-2, 0, 0}, {2, 0, 0}, far, from + Vec3{0, 0, -2}, from + Vec3{0, 0, 2}, from + farToo},
                .to = {{-2, 0, 0}, {2, 0, 0}, far, to + Vec3{0, 0, -2}, to + Vec3{0, 0, 2}, to + farToo},
                .triangles = {{0, 1, 2}, {3, 4, 5}}};
    return moved;
}

// A square of two triangles that lies flat at height 0, and one particle.
Moved particleAndSquare(Vec3 from,
                        Vec3 to) {
    return {.from = {{0, 0, 0}, {4, 0, 0}, {0, 0, 4}, {4, 0, 4}, from},
            .to = {{0, 0, 0}, {4, 0, 0}, {0, 0, 4}, {4, 0, 4}, to},
            .triangles = {{0, 1, 2}, {1, 3, 2}}};
}

// Two triangles with the side from (0, 0, 0) to (0, 0, 4) between them, their far corners `height` up: a roof for less
// than 0, a valley for more. And one particle.
Moved particleAndFold(double height,
                      Vec3 from,
                      Vec3 to) {
    return {.from = {{0, 0, 0}, {0, 0, 4}, {-3, height, 2}, {3, height, 2}, from},
            .to = {{0, 0, 0}, {0, 0, 4}, {-3, height, 2}, {3, height, 2}, to},
            .triangles = {{0, 1, 2}, {1, 0, 3}}};
}

// Cloth that flies with nothing but protection between it: no weight, no lengths, no pressure. Each piece goes on at its
// speed whatever stopped it the part before, so what holds it apart is protection alone.
struct Piece {
    std::vector<Vec3> positions{};
    std::vector<std::array<uint32_t, 3>> triangles{};
    Vec3 velocity{};  // cm/s
    double thickness = 0.1;
    int stopsAfterParts = 1 << 30;
};

// A square sheet of `squares` by `squares` of 2 cm, flat at a height, its first corner at `corner`.
Piece sheetAt(Vec3 corner,
              Vec3 velocity,
              int squares = 3) {
    Piece made{.velocity = velocity};
    for (int j = 0; j <= squares; ++j) {
        for (int i = 0; i <= squares; ++i) {
            made.positions.push_back(corner + Vec3{2.0 * i, 0, 2.0 * j});
        }
    }
    const auto at = [&](int i, int j) { return static_cast<uint32_t>(j * (squares + 1) + i); };
    for (int j = 0; j < squares; ++j) {
        for (int i = 0; i < squares; ++i) {
            made.triangles.push_back({at(i, j), at(i + 1, j), at(i + 1, j + 1)});
            made.triangles.push_back({at(i, j), at(i + 1, j + 1), at(i, j + 1)});
        }
    }
    return made;
}

enum class Guard : std::uint8_t { Protected, Unprotected };

struct Flown {
    Met met;                    // by the check of the tests, over every part
    double nearest = 1e9;       // cm, the least that any two places to protect were apart, at the end of any part
    MovesShortened shortened;   // added up over the parts; largestCut the largest of any
    std::vector<Piece> pieces;  // where they are at the end
};

// The pieces fly for so many parts of 1/240 s. Before each part the search runs anew, from where they are.
Flown fly(std::vector<Piece> pieces,
          int parts,
          Guard guard = Guard::Protected,
          double seenBeyondThickness = 0.5) {
    constexpr double part = 1.0 / 240.0;
    Flown flown;
    NearCloth search;
    Protection protection;
    std::vector<std::vector<Vec3>> moves(pieces.size());
    std::vector<std::vector<std::array<Vec2, 3>>> inPattern(pieces.size());
    for (std::size_t s = 0; s < pieces.size(); ++s) {
        for (const auto& [a, b, c] : pieces[s].triangles) {
            const auto flat = [&](uint32_t k) { return Vec2{pieces[s].positions[k].x, pieces[s].positions[k].z}; };
            inPattern[s].push_back({flat(a), flat(b), flat(c)});
        }
    }
    const auto find = [&] {
        std::vector<ClothSurface> surfaces;
        for (std::size_t s = 0; s < pieces.size(); ++s) {
            surfaces.push_back({pieces[s].positions, pieces[s].triangles, {}, {&pieces[s].thickness, 1}, inPattern[s], moves[s]});
        }
        search.find(surfaces, seenBeyondThickness);
    };
    for (int p = 0; p < parts; ++p) {
        std::vector<SurfaceThatMoves> surfaces;
        for (std::size_t s = 0; s < pieces.size(); ++s) {
            moves[s].assign(pieces[s].positions.size(), p < pieces[s].stopsAfterParts ? pieces[s].velocity * part : Vec3{});
            surfaces.push_back({pieces[s].positions, moves[s], {}});
        }
        find();
        if (guard == Guard::Protected) {
            const MovesShortened here = protection.shorten(search.pairsToProtect(), surfaces, 0.01, 0.9, 8);
            flown.shortened.pairsThatHold += here.pairsThatHold;
            flown.shortened.particlesPushed += here.particlesPushed;
            flown.shortened.particlesShortened += here.particlesShortened;
            flown.shortened.cutOfAll += here.cutOfAll;
            flown.shortened.largestCut = std::max(flown.shortened.largestCut, here.largestCut);
            flown.shortened.pairsThatTouch += here.pairsThatTouch;
            flown.shortened.pairsLookedAt += here.pairsLookedAt;
        }
        Moved moved;
        for (std::size_t s = 0; s < pieces.size(); ++s) {
            const auto first = static_cast<uint32_t>(moved.from.size());
            for (std::size_t k = 0; k < pieces[s].positions.size(); ++k) {
                moved.from.push_back(pieces[s].positions[k]);
                pieces[s].positions[k] = pieces[s].positions[k] + moves[s][k];
                moved.to.push_back(pieces[s].positions[k]);
            }
            for (const auto& [a, b, c] : pieces[s].triangles) {
                moved.triangles.push_back({first + a, first + b, first + c});
            }
        }
        const Met here = whatMet(moved);
        flown.met.crossings += here.crossings;
        flown.met.touches += here.touches;
        flown.met.separations += here.separations;
        flown.met.inOnePlane += here.inOnePlane;
        for (std::vector<Vec3>& each : moves) {
            std::ranges::fill(each, Vec3{});
        }
        find();
        for (const PairToProtect& pair : search.pairsToProtect()) {
            flown.nearest = std::min(flown.nearest, pair.distance);
        }
    }
    flown.pieces = std::move(pieces);
    return flown;
}

constexpr Met nothingMet{};

// Every place the cloth was put at, one after the other: as it began, and after each time a step moved it.
struct Path {
    struct Place {
        SimulationWorld::Moved by = SimulationWorld::Moved::ByAPart;
        std::vector<Vec3> positions;      // of the points of all panels, one panel after the other
        std::vector<uint32_t> isOneWith;  // of each point: the lowest that it is sewn to, or itself
    };
    std::vector<std::array<uint32_t, 3>> triangles;  // by their points
    std::vector<Place> places;
};

struct Found {
    Met met;     // on the ways of the parts
    Met asSewn;  // on the ways of particles that became one
    std::size_t ways = 0;
};

// What the check finds on each way from one place to the next, each taken as straight: so it was gone.
Found whatMetOn(const Path& path) {
    Found found;
    for (std::size_t i = 1; i < path.places.size(); ++i) {
        const Path::Place& place = path.places[i];
        const bool sewn = place.by == SimulationWorld::Moved::ByBecomingOne;
        Moved moved{.from = path.places[i - 1].positions, .to = place.positions, .triangles = path.triangles};
        if (sewn) {
            moved.becomes = place.isOneWith;
        } else {
            for (std::array<uint32_t, 3>& corners : moved.triangles) {
                for (uint32_t& corner : corners) {
                    corner = place.isOneWith[corner];
                }
            }
        }
        const Met here = whatMet(moved);
        Met& sum = sewn ? found.asSewn : found.met;
        sum.crossings += here.crossings;
        sum.touches += here.touches;
        sum.separations += here.separations;
        sum.inOnePlane += here.inOnePlane;
        ++found.ways;
    }
    return found;
}

// The path of the sheets in so many steps, and what the solver says of them.
struct Stepped {
    Path path;
    Met met, asSewn;           // as Found
    MovesShortened shortened;  // added up over the steps; largestCut the largest of any
    int parts = 0;             // of all steps
    Diagnostics last;
};
Stepped stepAndCheck(Sheets& sheets,
                     int steps,
                     const SolverSettings& settings = {}) {
    Stepped stepped;
    std::vector<uint32_t> firstOf;
    uint32_t points = 0;
    for (const PanelRestShape& panel : sheets.restShape.panels) {
        firstOf.push_back(points);
        points += static_cast<uint32_t>(panel.mesh->points.size());
        for (const auto& [a, b, c] : panel.mesh->triangles) {
            stepped.path.triangles.push_back({firstOf.back() + a, firstOf.back() + b, firstOf.back() + c});
        }
    }
    const auto look = [&](SimulationWorld::Moved by) {
        Path::Place& place = stepped.path.places.emplace_back(Path::Place{.by = by, .positions = {}, .isOneWith = {}});
        for (std::size_t s = 0; s < firstOf.size(); ++s) {
            place.positions.append_range(sheets.at(s));
        }
        place.isOneWith.resize(points);
        std::ranges::iota(place.isOneWith, 0U);
        for (const Stitch& stitch : sheets.restShape.stitches) {
            const uint32_t a = firstOf[stitch.panelA] + stitch.pointA, b = firstOf[stitch.panelB] + stitch.pointB;
            if (place.positions[a] == place.positions[b]) {
                place.isOneWith[std::max(a, b)] = std::min(a, b);
            }
        }
        for (uint32_t& each : place.isOneWith) {
            each = place.isOneWith[each];
        }
    };
    look(SimulationWorld::Moved::ByAPart);
    sheets.world.watch(look);
    for (int i = 0; i < steps; ++i) {
        stepped.last = sheets.world.step(settings);
        stepped.parts += stepped.last.smallSteps;
        stepped.shortened.pairsThatHold += stepped.last.shortened.pairsThatHold;
        stepped.shortened.particlesPushed += stepped.last.shortened.particlesPushed;
        stepped.shortened.particlesShortened += stepped.last.shortened.particlesShortened;
        stepped.shortened.cutOfAll += stepped.last.shortened.cutOfAll;
        stepped.shortened.pairsThatTouch += stepped.last.shortened.pairsThatTouch;
        stepped.shortened.pairsLookedAt += stepped.last.shortened.pairsLookedAt;
        stepped.shortened.largestCut = std::max(stepped.shortened.largestCut, stepped.last.shortened.largestCut);
    }
    sheets.world.watch({});
    const Found found = whatMetOn(stepped.path);
    stepped.met = found.met, stepped.asSewn = found.asSewn;
    return stepped;
}

}  // namespace

TEST_CASE("Cloth that flies at cloth with nothing else to stop it does not go through it",
          "[protection]") {
    // 300 cm/s is 1.25 cm in a part: more than ten times what the fabrics need between them.
    const Piece large{.positions = {{0, 0, 0}, {6, 0, 0}, {0, 0, 6}}, .triangles = {{0, 1, 2}}};
    SECTION("a corner at a triangle") {
        const Piece corner{.positions = {{1.5, 1, 1.5}, {2.5, 2, 1.5}, {1.5, 2, 2.5}}, .triangles = {{0, 1, 2}}, .velocity = {0, -300, 0}};
        EXPECT((fly({large, corner}, 8, Guard::Unprotected).met.crossings > 0), "with no protection it goes through");
        const Flown flown = fly({large, corner}, 40);
        EXPECT((flown.met == nothingMet), "with protection nothing goes through, touches or lies in one plane");
        EXPECT((flown.nearest > 0.009 && flown.nearest < 0.02), "it comes as near as is safe, and stays there");
        EXPECT((std::ranges::all_of(flown.pieces[1].positions, [](Vec3 at) { return at.y > 0.009; })), "all of it is still above");
    }
    SECTION("a side at a side") {
        const Piece below{.positions = {{-3, 0, 0}, {3, 0, 0}, {0, -4, 0}}, .triangles = {{0, 1, 2}}};
        const Piece above{.positions = {{0.4, 1, -3}, {0.4, 1, 3}, {0.4, 5, 0}}, .triangles = {{0, 1, 2}}, .velocity = {0, -300, 0}};
        EXPECT((fly({below, above}, 8, Guard::Unprotected).met.crossings > 0), "with no protection it goes through");
        const Flown flown = fly({below, above}, 40);
        EXPECT((flown.met == nothingMet), "with protection nothing goes through");
        EXPECT((flown.nearest > 0.009 && flown.nearest < 0.02), "it comes as near as is safe, and stays there");
    }
    SECTION("two sheets at each other, both flying") {
        const std::vector<Piece> sheets{sheetAt({0, 0, 0}, {0, 150, 0}), sheetAt({0.7, 1, 0.3}, {0, -150, 0})};
        EXPECT((fly(sheets, 8, Guard::Unprotected).met.crossings > 0), "with no protection they go through");
        const Flown flown = fly(sheets, 40);
        EXPECT((flown.met == nothingMet), "with protection nothing goes through");
        EXPECT((flown.nearest > 0.009 && flown.nearest < 0.02), "they come as near as is safe");
        const double meet = (flown.pieces[0].positions[0].y + flown.pieces[1].positions[0].y) / 2.0;
        EXPECT((std::abs(meet - 0.5) < 0.01), "and meet in the middle: each was held as much as the other");
        EXPECT((flown.shortened.particlesShortened > 0 && flown.shortened.pairsThatHold > 0), "which is counted");
    }
    SECTION("the thinnest fabric: a tenth of a millimetre") {
        std::vector<Piece> sheets{sheetAt({0, 0, 0}, {0, 150, 0}), sheetAt({0.7, 1, 0.3}, {0, -150, 0})};
        sheets[0].thickness = sheets[1].thickness = 0.01;
        const Flown flown = fly(sheets, 40);
        EXPECT((flown.met == nothingMet), "nothing goes through");
        EXPECT((flown.nearest > 0.0009 && flown.nearest < 0.002), "they come as near as a tenth of their thickness");
    }
}

TEST_CASE("Two that are said to go freely never meet, however they turn together as they go",
          "[protection]") {
    // Four that go straight can only meet when they are in one plane, and that is where a cubic in the time is nothing.
    std::mt19937 chance(11);
    std::uniform_real_distribution<double> within(-1.0, 1.0);
    const auto by = [&](double upTo) { return Vec3{within(chance), within(chance), within(chance)} * upTo; };
    constexpr double apart = 0.01;
    int free = 0, freeInTurn = 0, neverNear = 0;
    for (int which = 0; which < 20000; ++which) {
        CAPTURE(which);
        const auto kind = which % 2 == 0 ? PairToProtect::Kind::ParticleAndTriangle : PairToProtect::Kind::SideAndSide;
        const Vec3 turns = by(which % 4 < 2 ? 2.0 : 0.2), goes = by(1.0);
        std::array<Vec3, 4> begins, ends;
        for (std::size_t i = 0; i < begins.size(); ++i) {
            begins[i] = by(1.0);
            ends[i] = begins[i] + goes + cross(turns, begins[i]) + by(0.3);
        }
        const auto at = [&](double time) {
            std::array<Vec3, 4> places;
            for (std::size_t i = 0; i < places.size(); ++i) {
                places[i] = begins[i] + (ends[i] - begins[i]) * time;
            }
            return places;
        };
        std::array<double, 4> volumes;
        for (std::size_t i = 0; i < volumes.size(); ++i) {
            const std::array<Vec3, 4> places = at(static_cast<double>(i) / 3.0);
            volumes[i] = dot(places[1] - places[0], cross(places[2] - places[0], places[3] - places[0]));
        }
        bool allTheWay = false;
        double nearest = std::min(distanceBetween(kind, begins), distanceBetween(kind, ends));
        for (const double time : timesOfNothing(volumes, allTheWay)) {
            nearest = std::min(nearest, distanceBetween(kind, at(time)));
        }
        REQUIRE_FALSE(allTheWay);
        const bool saidToBeFree = goFreely(kind, begins, ends, apart);
        if (saidToBeFree) {
            REQUIRE(nearest > 1e-9);
            REQUIRE(distanceBetween(kind, ends) > apart - 1e-9);
        }
        free += saidToBeFree ? 1 : 0;
        freeInTurn += saidToBeFree && length(turns) > 1.0 ? 1 : 0;
        neverNear += nearest > 0.1 ? 1 : 0;
    }
    CHECK(freeInTurn > 1000);
    CHECK(free > 0.95 * neverNear);
}

TEST_CASE("Protection takes nothing from cloth that does not come nearer",
          "[protection]") {
    SECTION("a sheet that slides over another, as near as their fabrics need") {
        const Flown flown = fly({sheetAt({0, 0, 0}, {}), sheetAt({-3, 0.1, 0.5}, {200, 0, 0})}, 40);
        EXPECT((flown.shortened.particlesShortened == 0), "no way is shortened");
        EXPECT((std::abs(flown.pieces[1].positions[0].x - (-3 + 200.0 * 40 / 240)) < 1e-12), "it is where its speed takes it");
    }
    SECTION("two sheets that fly together, faster than the room between them a part") {
        const Flown flown = fly({sheetAt({0, 0, 0}, {0, 300, 0}), sheetAt({0.7, 0.1, 0.3}, {0, 300, 0})}, 40);
        EXPECT((flown.shortened.particlesShortened == 0), "no way is shortened");
        EXPECT((std::abs(flown.pieces[0].positions[0].y - 50.0) < 1e-9), "the one behind is where its speed takes it");
    }
    SECTION("and the one ahead stops at once") {
        std::vector<Piece> sheets{sheetAt({0, 0, 0}, {0, 300, 0}), sheetAt({0.7, 0.1, 0.3}, {0, 300, 0})};
        sheets[1].stopsAfterParts = 10;
        const Flown flown = fly(sheets, 40);
        EXPECT((flown.met == nothingMet), "the one behind does not go through it");
        EXPECT((std::abs(flown.pieces[1].positions[0].y - (0.1 + 300.0 * 10 / 240)) < 1e-9),
               "and does not push it on: it stays where it stopped");
        EXPECT((flown.nearest > 0.009 && flown.nearest < 0.02), "it comes as near to it as is safe");
    }
    SECTION("a sheet that is overtaken by a faster one") {
        const Flown flown = fly({sheetAt({0, 0, 0}, {0, 400, 0}), sheetAt({0.7, 1, 0.3}, {0, 300, 0})}, 40);
        EXPECT((flown.met == nothingMet), "the faster does not go through it");
        EXPECT((std::abs(flown.pieces[1].positions[0].y - (1 + 300.0 * 40 / 240)) < 1e-9), "the slower is where its speed takes it");
        EXPECT((flown.pieces[0].positions[0].y > flown.pieces[1].positions[0].y - 0.02), "and the faster is close behind it");
    }
    SECTION("two sheets that part") {
        const Flown flown = fly({sheetAt({0, 0, 0}, {0, -300, 0}), sheetAt({0.7, 0.02, 0.3}, {0, 300, 0})}, 10);
        EXPECT((flown.shortened.particlesShortened == 0), "no way is shortened");
    }
}

TEST_CASE("Cloth that comes at a slant comes no nearer than is safe either",
          "[protection]") {
    // A sheet of 6 cm comes down at a slant on one of 24 cm that stands, with nothing but Protection to stop it.
    for (const int parts : {2, 3, 4, 10, 40}) {
        CAPTURE(parts);
        const Flown flown = fly({sheetAt({0, 0, 0}, {}, 12), sheetAt({1, 0.3, 1}, {100, -100, 0})}, parts);
        EXPECT((flown.met == nothingMet), "nothing goes through");
        EXPECT((flown.nearest > 0.01 - 1e-9), "and no two places are nearer than is safe");
    }
}

TEST_CASE("Cloth that begins nearer than is safe is not pushed, and comes no nearer",
          "[protection]") {
    // Half of what is safe apart, and not through each other.
    SECTION("at each other") {
        const Flown flown = fly({sheetAt({0, 0, 0}, {}), sheetAt({0.7, 0.005, 0.3}, {0, -100, 0})}, 20);
        EXPECT((flown.met == nothingMet), "nothing goes through");
        EXPECT((std::abs(flown.pieces[1].positions[0].y - 0.005) < 1e-12), "the one that comes stays where it was");
        EXPECT((flown.pieces[0].positions[0].y == 0.0), "and the other is not moved");
    }
    SECTION("apart") {
        const Flown flown = fly({sheetAt({0, 0, 0}, {}), sheetAt({0.7, 0.005, 0.3}, {30, 100, 0})}, 20);
        EXPECT((flown.shortened.particlesShortened == 0), "it leaves freely, sideways too");
    }
}

// Two sheets of 20 cm in empty space with no weight, the upper one thrown at the lower.
// Of all places of a path of two sheets: how many particles of the second are, seen from above, over a triangle of the
// first and lower than it.
int under(const Sheets& two,
          const Path& path) {
    const std::size_t ofLower = two.restShape.panels[0].mesh->points.size();
    int found = 0;
    for (const Path::Place& place : path.places) {
        for (const auto& [a, b, c] : path.triangles) {
            if (a >= ofLower) {
                continue;
            }
            const Vec3 from = place.positions[a], ab = place.positions[b] - from, ac = place.positions[c] - from;
            const double area = ab.x * ac.z - ab.z * ac.x;
            if (std::abs(area) < 1e-3) {
                continue;  // it stands on edge, seen from above
            }
            for (std::size_t k = ofLower; k < place.positions.size(); ++k) {
                const Vec3 to = place.positions[k] - from;
                const double ofB = (to.x * ac.z - to.z * ac.x) / area, ofC = (ab.x * to.z - ab.z * to.x) / area;
                found += ofB > 0.0 && ofC > 0.0 && ofB + ofC < 1.0 && to.y < ofB * ab.y + ofC * ac.y ? 1 : 0;
            }
        }
    }
    return found;
}

Sheets thrown(Vec3 velocity) {
    Sheets two({{.height = 50.0_cm}, {.height = 52.0_cm, .velocity = velocity}});
    two.environment.ground.enabled = false;
    two.environment.gravity = {};
    two.environment.air.density = 0.0;
    two.begin();
    return two;
}

TEST_CASE("In the step, cloth that its pressure keeps apart is left alone",
          "[protection]") {
    SECTION("a sheet thrown at a sheet at 1000 cm/s: 4 cm in a part, forty times what the fabrics need") {
        Sheets two = thrown({0, -1000.0, 0});
        const Vec3 before = two.momentum();
        const Stepped stepped = stepAndCheck(two, 10);
        EXPECT((stepped.met == nothingMet), "nothing goes through");
        const auto looked = std::ranges::count(stepped.path.places, SimulationWorld::Moved::ByAPart, &Path::Place::by) - 1;
        EXPECT((stepped.parts == 40 && looked == 40), "in any of the four parts of a step");
        EXPECT((stepped.shortened.particlesShortened == 0 && stepped.shortened.particlesPushed == 0), "no way is changed");
        EXPECT((length(two.momentum() - before) < 1e-6 * length(before)), "and together they keep the speed they had");
    }
    SECTION("a pile of five sheets at rest") {
        const cloth::Ground ground;
        std::vector<Sheet> pile;
        for (int i = 0; i < 5; ++i) {
            pile.push_back({.height = ground.height + ground.clearance + 0.1_cm * i});
        }
        Sheets sheets(pile);
        sheets.begin();
        int searches = 0;
        std::size_t shortened = 0, lookedAt = 0;
        for (int i = 0; i < 30; ++i) {
            const Diagnostics step = sheets.step(1);
            searches += step.searchesInParts;
            shortened += step.shortened.particlesShortened + step.shortened.particlesPushed;
            lookedAt += i > 0 ? step.shortened.pairsLookedAt : 0;
        }
        EXPECT((shortened == 0), "no way is shortened");
        EXPECT((lookedAt == 0), "no pair is near enough to where it could meet to be looked at");
        EXPECT((searches <= 1), "and cloth near cloth is looked for once a step: it lies as it is foreseen to lie");
    }
    SECTION("a sheet that slides over a frozen one") {
        Sheets two({{.height = 50.0_cm, .mobility = Mobility::Frozen, .side = 40.0_cm}, {.height = 50.1_cm, .velocity = {30.0, 0, 0}}});
        two.environment.ground.enabled = false;
        two.begin();
        std::size_t shortened = 0;
        for (int i = 0; i < 40; ++i) {
            const MovesShortened step = two.step(1).shortened;
            shortened += step.particlesShortened + step.particlesPushed;
        }
        EXPECT((shortened == 0), "no way is shortened");
    }
}

TEST_CASE("In the step, cloth whose pressure is far too weak still does not go through cloth",
          "[protection]") {
    // The pressure pushes back with a millionth of what it is set to: as good as nothing.
    SolverSettings settings;
    settings.clothPushesBack = 1e-6;
    for (const Vec3 velocity : {Vec3{0, -150.0, 0}, Vec3{0, -1000.0, 0}, Vec3{300.0, -300.0, 0}}) {
        CAPTURE(velocity.x, velocity.y);
        Sheets two = thrown(velocity);
        const Vec3 before = two.momentum();
        const Stepped stepped = stepAndCheck(two, 10, settings);
        EXPECT((stepped.met == nothingMet), "nothing goes through, touches or lies in one plane");
        EXPECT((stepped.shortened.particlesPushed > 0), "the sheets had to be pushed for it");
        // Thrown slantwise the upper sheet slides off to the side, and what hangs over the edge of the lower one goes down
        // past it, with nothing in its way: there it is the upper one where it lies over the lower one.
        if (velocity.x == 0.0) {
            EXPECT((two.heightOf(1) > two.heightOf(0)), "the upper sheet is still the upper one");
        }
        EXPECT((under(two, stepped.path) == 0), "no particle of the upper sheet that is over the lower one is under it");
        // All of it where the pushes are enough; what they leave is taken from the ways, and lost.
        const double kept = stepped.shortened.particlesShortened == 0 ? 0.001 : 0.25;
        EXPECT((length(two.momentum() - before) < kept * length(before)), "and what the one loses the other has");
    }
}

TEST_CASE("No push takes cloth farther than where cloth near it was looked for",
          "[protection]") {
    // Nothing is looked for again in a part, so each is held to what the search before the step saw.
    SolverSettings settings;
    settings.clothPushesBack = 1e-6;
    settings.mostSearchesInAPart = 0;
    for (const double weight : {200.0, 2000.0, 20000.0}) {
        for (const double speed : {300.0, 1000.0, 3000.0}) {
            CAPTURE(weight, speed);
            Sheets three({{.height = 50.0_cm, .moved = {0.3, 0.2}},
                          {.height = 50.3_cm, .weight = 20.0},
                          {.height = 50.9_cm, .velocity = {0, -speed, 0}, .weight = weight}});
            three.environment.ground.enabled = false;
            three.begin();
            const Stepped stepped = stepAndCheck(three, 6, settings);
            CHECK((stepped.met == nothingMet));
            CHECK(stepped.last.finite);
        }
    }
}

TEST_CASE("What cloth pushes at cloth so that it does not go through turns and moves nothing as a whole",
          "[protection]") {
    // Two sheets fly at each other, one three times as heavy, and one that turns as it comes.
    const std::vector<Piece> sheets{sheetAt({0, 0, 0}, {}), sheetAt({0.7, 0.4, 0.3}, {})};
    const std::array<double, 2> masses{3.0, 1.0};  // g, of each particle
    std::array<std::vector<Vec3>, 2> moves;
    std::array<std::vector<double>, 2> inverseMasses;
    std::array<std::vector<std::array<Vec2, 3>>, 2> inPattern;
    for (std::size_t s = 0; s < 2; ++s) {
        for (const Vec3 at : sheets[s].positions) {
            moves[s].push_back(s == 0 ? Vec3{0, 0.3, 0} : Vec3{0.2, -0.8 - 0.05 * at.x, 0.1});
            inverseMasses[s].push_back(1.0 / masses[s]);
        }
        for (const auto& [a, b, c] : sheets[s].triangles) {
            const auto flat = [&](uint32_t k) { return Vec2{sheets[s].positions[k].x, sheets[s].positions[k].z}; };
            inPattern[s].push_back({flat(a), flat(b), flat(c)});
        }
    }
    const auto momentum = [&] {
        std::array<Vec3, 2> both;  // and about the origin
        for (std::size_t s = 0; s < 2; ++s) {
            for (std::size_t k = 0; k < moves[s].size(); ++k) {
                both[0] = both[0] + moves[s][k] * masses[s];
                both[1] = both[1] + cross(sheets[s].positions[k], moves[s][k]) * masses[s];
            }
        }
        return both;
    };
    std::vector<ClothSurface> surfaces;
    std::vector<SurfaceThatMoves> moving;
    for (std::size_t s = 0; s < 2; ++s) {
        surfaces.push_back({sheets[s].positions, sheets[s].triangles, {}, {&sheets[s].thickness, 1}, inPattern[s], moves[s]});
        moving.push_back(
            {.positions = sheets[s].positions, .movesInOut = moves[s], .farFromSearched = {}, .inverseMasses = inverseMasses[s]});
    }
    NearCloth search;
    search.find(surfaces, 0.5);
    Protection protection;
    protection.makeRoom(search.pairsToProtect().size(), moves[0].size() + moves[1].size());
    const std::array<Vec3, 2> before = momentum();
    const MovesShortened did = protection.shorten(search.pairsToProtect(), moving, 0.01, 0.9, 200);
    const std::array<Vec3, 2> after = momentum();
    EXPECT((did.particlesPushed > 0 && did.particlesShortened == 0), "the pushes are enough");
    EXPECT((length(after[0] - before[0]) < 1e-9 * length(before[0])), "together they move as they did");
    EXPECT((length(after[1] - before[1]) < 0.05 * length(before[1])), "and turn nearly as they did");
}

// Two sheets with the ways they are to go and what their particles weigh.
struct TwoThatMeet {
    std::array<Piece, 2> sheets;
    std::array<std::vector<Vec3>, 2> moves;
    std::array<std::vector<double>, 2> inverseMasses;
};

struct Turned {
    MovesShortened did;
    double linear = 0.0, angular = 0.0;  // what the pushes changed of both together, of what there was of the two apart
    double energy = 0.0;                 // of their ways, of what it was
    std::size_t throughEachOther = 0;    // places where cloth went through cloth on its way
};

// The pairs in the order the search gives them, or another.
Turned keepApart(const TwoThatMeet& two,
                 unsigned order,
                 Protection& protection,
                 int mostRounds = 200) {
    std::array<std::vector<std::array<Vec2, 3>>, 2> inPattern;
    std::vector<ClothSurface> surfaces;
    std::vector<SurfaceThatMoves> moving;
    std::array<std::vector<Vec3>, 2> moves = two.moves;
    for (std::size_t s = 0; s < 2; ++s) {
        for (const auto& [a, b, c] : two.sheets[s].triangles) {
            const auto flat = [&](uint32_t k) { return Vec2{two.sheets[0].positions[k].x, two.sheets[0].positions[k].z}; };
            inPattern[s].push_back({flat(a), flat(b), flat(c)});
        }
        surfaces.push_back({two.sheets[s].positions, two.sheets[s].triangles, {}, {&two.sheets[s].thickness, 1}, inPattern[s], moves[s]});
        moving.push_back(
            {.positions = two.sheets[s].positions, .movesInOut = moves[s], .farFromSearched = {}, .inverseMasses = two.inverseMasses[s]});
    }
    NearCloth search;
    search.find(surfaces, 0.5);
    std::vector<PairToProtect> pairs(search.pairsToProtect().begin(), search.pairsToProtect().end());
    if (order > 0) {
        std::minstd_rand next(order);
        for (std::size_t i = pairs.size(); i > 1; --i) {
            std::swap(pairs[i - 1], pairs[next() % i]);
        }
    }
    const auto momentum = [&](std::size_t s) {
        std::array<Vec3, 2> sum;  // and about the origin
        for (std::size_t k = 0; k < moves[s].size(); ++k) {
            sum[0] = sum[0] + moves[s][k] * (1.0 / two.inverseMasses[s][k]);
            sum[1] = sum[1] + cross(two.sheets[s].positions[k], moves[s][k]) * (1.0 / two.inverseMasses[s][k]);
        }
        return sum;
    };
    const auto energy = [&] {
        double sum = 0.0;
        for (std::size_t s = 0; s < 2; ++s) {
            for (std::size_t k = 0; k < moves[s].size(); ++k) {
                sum += dot(moves[s][k], moves[s][k]) / two.inverseMasses[s][k];
            }
        }
        return sum;
    };
    const std::array before{momentum(0), momentum(1)};
    const double energyBefore = energy();
    Turned turned{.did = protection.shorten(pairs, moving, 0.01, 0.9, mostRounds)};
    turned.energy = energy() / energyBefore;
    const std::array after{momentum(0), momentum(1)};
    const auto changed = [&](std::size_t which) {
        return length(after[0][which] + after[1][which] - before[0][which] - before[1][which]) /
               (length(before[0][which]) + length(before[1][which]));
    };
    turned.linear = changed(0), turned.angular = changed(1);
    Moved moved;
    for (std::size_t s = 0; s < 2; ++s) {
        const auto first = static_cast<uint32_t>(moved.from.size());
        for (std::size_t k = 0; k < moves[s].size(); ++k) {
            moved.from.push_back(two.sheets[s].positions[k]);
            moved.to.push_back(two.sheets[s].positions[k] + moves[s][k]);
        }
        for (const auto& [a, b, c] : two.sheets[s].triangles) {
            moved.triangles.push_back({first + a, first + b, first + c});
        }
    }
    turned.throughEachOther = whatMet(moved).crossings;
    return turned;
}

// The same sheets for the same number. Beside each other for every other one: edge comes to edge. Each turns about a line of its own
// as it comes.
TwoThatMeet sheetsThatMeet(int which,
                           std::mt19937& chance) {
    std::uniform_real_distribution<double> within(-1.0, 1.0);
    TwoThatMeet two;
    const bool edges = which % 2 == 1;
    const double tilt = edges ? within(chance) : 0.05 * within(chance);
    const auto by = [&](double upTo) { return Vec3{upTo * within(chance), upTo * within(chance), upTo * within(chance)}; };
    for (std::size_t s = 0; s < 2; ++s) {
        two.sheets[s] = sheetAt(s == 0 ? Vec3{} : Vec3{edges ? 6.15 : 0.7, edges ? 0.0 : 0.4, 0.3}, {});
        if (which / 2 % 2 == 1) {  // cut across the other way
            for (std::size_t t = 0; t < two.sheets[s].triangles.size(); t += 2) {
                const auto [a, b, c] = two.sheets[s].triangles[t];
                const uint32_t d = two.sheets[s].triangles[t + 1][2];
                two.sheets[s].triangles[t] = {a, b, d}, two.sheets[s].triangles[t + 1] = {b, c, d};
            }
        }
        const Vec3 middle = two.sheets[s].positions[5], turns = by(0.1);
        const Vec3 goes = s == 0 ? by(0.05) : (edges ? Vec3{-0.7, 0, 0} : Vec3{0, -0.8, 0}) + by(0.2);
        const double weighs = s == 0 ? 1.0 : std::pow(10.0, within(chance));  // g, each of its particles
        for (Vec3& at : two.sheets[s].positions) {
            if (s == 1) {
                at.y += tilt * (at.x - two.sheets[1].positions[0].x);
            }
            two.moves[s].push_back(goes + cross(turns, at - middle));
            two.inverseMasses[s].push_back(1.0 / (weighs * (1.0 + 0.5 * within(chance))));
        }
    }
    return two;
}

TEST_CASE("However two free sheets meet, what keeps them from going through each other turns them no more than before",
          "[protection]") {
    std::mt19937 chance(7);
    Protection protection;
    std::size_t pushed = 0, onlyPushed = 0;
    double most = 0.0;
    for (int way = 0; way < 60; ++way) {
        const TwoThatMeet two = sheetsThatMeet(way, chance);
        for (unsigned order = 0; order < 8; ++order) {
            CAPTURE(way, order);
            const Turned turned = keepApart(two, order, protection);
            CHECK(turned.throughEachOther == 0);
            pushed += turned.did.particlesPushed > 0 ? 1 : 0;
            if (turned.did.particlesShortened == 0) {
                onlyPushed += turned.did.particlesPushed > 0 ? 1 : 0;
                CHECK(turned.linear < 1e-9);
                CHECK(turned.angular < 1e-9);
                most = std::max(most, turned.angular);
            }
        }
    }
    CAPTURE(pushed, onlyPushed, most);
    CHECK(pushed > 300);
    CHECK(onlyPushed > 250);
}

TEST_CASE("However two free sheets meet, what keeps them from going through each other gives them no speed",
          "[protection]") {
    // As things that hit and do not spring back: of the energy they had some is gone, and never is there more. So it is too
    // where the rounds end before all of them are apart. Close to each other, uneven, and with each particle on a way of its
    // own, a particle has many pushes that turn others: that is where a push that is not the same both ways adds up.
    std::mt19937 chance(7);
    std::uniform_real_distribution<double> within(-1.0, 1.0);
    const auto by = [&](double along, double across) {
        return Vec3{along * within(chance), across * within(chance), along * within(chance)};
    };
    Protection protection;
    for (int which = 0; which < 60; ++which) {
        TwoThatMeet two = sheetsThatMeet(which, chance);
        for (std::size_t s = 0; s < 2; ++s) {
            const bool over = s == 1 && which % 2 == 0;
            for (Vec3& at : two.sheets[s].positions) {
                at = at + by(0.5, 0.015) + Vec3{0, over ? -0.35 : 0.0, 0};
            }
            for (Vec3& way : two.moves[s]) {
                way = way + by(0.3, 0.3);
            }
        }
        for (const int mostRounds : {1, 2, 4, 8, 200}) {
            CAPTURE(which, mostRounds);
            const Turned turned = keepApart(two, 0, protection, mostRounds);
            CHECK(turned.throughEachOther == 0);
            CHECK(turned.energy < 1.0 + 1e-9);
        }
    }
}

TEST_CASE("What keeps cloth from going through cloth is the same whatever cloth was there before",
          "[protection]") {
    TwoThatMeet two{.sheets = {sheetAt({0, 0, 0}, {}), sheetAt({0.7, 0.4, 0.3}, {})}, .moves = {}, .inverseMasses = {}};
    for (std::size_t s = 0; s < 2; ++s) {
        for (const Vec3 at : two.sheets[s].positions) {
            two.moves[s].push_back(s == 0 ? Vec3{0, 0.3, 0} : Vec3{0.2, -0.8 - 0.05 * at.x, 0.1});
            two.inverseMasses[s].push_back(s == 0 ? 1.0 / 3.0 : 1.0);
        }
    }
    Protection fresh, madeForMore;
    madeForMore.makeRoom(100000, 10000);
    const Turned one = keepApart(two, 0, fresh), other = keepApart(two, 0, madeForMore), again = keepApart(two, 0, fresh);
    REQUIRE(one.did.particlesPushed > 0);
    for (const Turned& each : {other, again}) {
        CHECK(each.did.particlesPushed == one.did.particlesPushed);
        CHECK(each.did.particlesShortened == one.did.particlesShortened);
        CHECK(each.linear == one.linear);
        CHECK(each.angular == one.angular);
    }
}

TEST_CASE("Cloth that was held back before it reached other cloth does not press on it",
          "[protection]") {
    // A pinned sheet, a smaller frozen one 3 mm over its middle, and a third that is thrown down at both. The pressure is as
    // good as nothing, so the solve takes the third through both, and has it press on the pinned one. It is kept over the
    // smaller one: there it never comes near the pinned one, and what the solve found there is no longer so.
    SolverSettings settings;
    settings.clothPushesBack = 1e-6;
    Sheets three({{.height = 50.0_cm},
                  {.height = 50.3_cm, .mobility = Mobility::Frozen, .side = 14.0_cm, .moved = {3.0_cm, 3.0_cm}},
                  {.height = 51.0_cm, .velocity = {0, -300.0, 0}}});
    three.environment.ground.enabled = false;
    three.environment.gravity = {};
    three.environment.air.density = 0.0;
    three.begin();
    for (uint32_t k = 0; k < three.at(0).size(); ++k) {
        three.world.pin({three.restShape.panels[0].id, k});
    }
    bool pressedElsewhere = false;
    std::size_t letGo = 0, heldFarFrom = 0;
    for (int step = 0; step < 4; ++step) {
        CAPTURE(step);
        letGo += three.step(1, settings).pressuresLetGo;
        const Shared<ClothSnapshot> now = three.world.snapshot();
        const PanelMotion &pinned = now->motion.panels[0], &thrown = now->motion.panels[2];
        for (std::size_t k = 0; k < pinned.positions.size(); ++k) {
            const Vec3 at = pinned.positions[k];
            // Of the third sheet, as far around as a triangle of each sheet reaches from this particle.
            double lowest = 1e9;
            for (const Vec3 each : thrown.positions) {
                lowest = std::hypot(each.x - at.x, each.z - at.z) < 5.7_cm ? std::min(lowest, each.y) : lowest;
            }
            if (lowest > at.y + 0.2_cm) {
                CAPTURE(k, lowest - at.y);
                CHECK(pinned.pressedOn[k] == 0.0F);
                ++heldFarFrom;
            }
            pressedElsewhere = pressedElsewhere || pinned.pressedOn[k] > 0.0F;
        }
    }
    EXPECT((heldFarFrom > 0 && letGo > 0), "and there is such cloth, which the solver counts");
    EXPECT((pressedElsewhere), "beside the smaller sheet it does press on it");
}

TEST_CASE("In the step, cloth that stops where it was not foreseen to is not gone through",
          "[protection]") {
    // Three sheets fall at one speed, 10 or 20 cm a step: one near the floor, two together 5 cm above it. Nothing is
    // foreseen to meet, and the two are no group with the one. The one stops on the floor at once, and the two arrive
    // in the same step.
    const cloth::Ground ground;
    const double floor = ground.height + ground.clearance;
    for (const double speed : {600.0, 1200.0}) {
        CAPTURE(speed);
        Sheets three({{.height = floor + 3.0_cm, .velocity = {0, -speed, 0}},
                      {.height = floor + 8.0_cm, .velocity = {0, -speed, 0}},
                      {.height = floor + 8.1_cm, .velocity = {0, -speed, 0}}});
        three.environment.gravity = {};
        three.environment.air.density = 0.0;
        three.begin();
        int searches = 0;
        Met met;
        for (int i = 0; i < 5; ++i) {
            const Stepped step = stepAndCheck(three, 1);
            searches += step.last.searchesInParts;
            met.crossings += step.met.crossings;
            met.inOnePlane += step.met.inOnePlane;
        }
        EXPECT((met.crossings == 0 && met.inOnePlane == 0), "nothing goes through");
        EXPECT((searches > 0), "cloth near cloth was looked for again in the step");
        EXPECT((three.heightOf(0) < three.heightOf(1) && three.heightOf(1) < three.heightOf(2)),
               "the sheets are in the order they fell in");
    }
}

namespace {

constexpr uint32_t rowOfSheet = 13;  // particles

uint32_t at(uint32_t row,
            uint32_t column) {
    return row * rowOfSheet + column;
}

// Six stitches one beside the other, which draw two columns of a sheet together.
struct Tuck {
    uint32_t left = 4, wide = 4, row = 3;
};

Sheet flatSheet(Vec2 moved = {}) {
    return {.height = 50.0_cm, .side = 12.0_cm, .moved = moved, .particleDistance = 1.0_cm, .meshed = Meshed::InRows};
}

// A sheet of 12 cm, exactly flat, with nothing that pulls at it but the threads of the tuck. The others come after it.
Sheets flatWithATuck(const Tuck& tuck = {},
                     std::vector<Sheet> others = {}) {
    others.insert(others.begin(), flatSheet());
    Sheets sheets(others, Laid::Exactly);
    sheets.environment.ground.enabled = false;
    sheets.environment.gravity = {};
    for (uint32_t row = tuck.row; row < tuck.row + 6; ++row) {
        sheets.restShape.stitches.push_back(
            {.panelA = 0, .pointA = at(row, tuck.left), .panelB = 0, .pointB = at(row, tuck.left + tuck.wide), .seam = {}});
    }
    return sheets;
}

void crease(Sheets& sheets,
            const Tuck& tuck,
            uint32_t column,
            double angle) {
    PanelMesh creased = *sheets.restShape.panels[0].mesh;
    creased.creases.push_back({.start = creased.points[at(tuck.row, column)],
                               .end = creased.points[at(tuck.row + 5, column)],
                               .angle = angle,
                               .endAngle = angle});
    for (uint32_t row = tuck.row; row < tuck.row + 5; ++row) {
        creased.hinges.push_back({.a = at(row, column), .b = at(row + 1, column), .crease = 0});
    }
    sheets.restShape.panels[0].mesh = std::make_shared<const PanelMesh>(std::move(creased));
}

// cm, how far the cloth of the tuck stands out to the back of the two columns that are sewn, on average.
double standsOutToTheBack(const Sheets& sheets,
                          const Tuck& tuck = {},
                          Vec3 back = {0, 1, 0}) {
    const std::vector<Vec3> now = sheets.at(0);
    double by = 0.0;
    for (uint32_t row = tuck.row; row < tuck.row + 6; ++row) {
        const Vec3 sewn = (now[at(row, tuck.left)] + now[at(row, tuck.left + tuck.wide)]) * 0.5;
        for (uint32_t column = tuck.left + 1; column < tuck.left + tuck.wide; ++column) {
            by += dot(back, now[at(row, column)] - sewn);
        }
    }
    return by / (6.0 * (tuck.wide - 1));
}

}  // namespace

TEST_CASE("A tuck in exactly flat cloth folds to the back and shuts, whichever way the cloth is turned in the world",
          "[protection][flat]") {
    const Vec3 axis = Vec3{1.0, 2.0, -0.5} * (1.0 / length(Vec3{1.0, 2.0, -0.5}));
    for (const double by : {0.0, 0.7, 2.0, 4.4}) {
        CAPTURE(by);
        const auto turned = [&](Vec3 each) {
            return each * std::cos(by) + cross(axis, each) * std::sin(by) + axis * (dot(axis, each) * (1.0 - std::cos(by)));
        };
        Sheets sheets = flatWithATuck();
        std::ranges::transform(sheets.start.panels[0].positions, sheets.start.panels[0].positions.begin(), turned);
        sheets.begin();
        EXPECT((sheets.world.step({}).foldsToBegin == 6), "the solver begins the fold");
        const Stepped stepped = stepAndCheck(sheets, 25);
        EXPECT((stepped.last.stitchesClosing == 0 && stepped.last.foldsToBegin == 0), "it is shut, and nothing bends it any more");
        EXPECT((stepped.met.crossings == 0 && stepped.asSewn.crossings == 0), "no cloth went through cloth");
        EXPECT((standsOutToTheBack(sheets, {}, turned({0, 1, 0})) > 0.5_cm), "it stands out to the back");
    }
}

TEST_CASE("A narrow tuck, a wide one and one at the edge of flat cloth fold and shut too",
          "[protection][flat]") {
    for (const Tuck& tuck : {Tuck{.left = 5, .wide = 2}, Tuck{.left = 2, .wide = 3, .row = 0}, Tuck{.left = 3, .wide = 6, .row = 7}}) {
        CAPTURE(tuck.left, tuck.wide, tuck.row);
        Sheets sheets = flatWithATuck(tuck);
        sheets.begin();
        const Stepped stepped = stepAndCheck(sheets, 25);
        EXPECT((stepped.last.stitchesClosing == 0), "it is shut");
        EXPECT((stepped.met.crossings == 0 && stepped.asSewn.crossings == 0), "no cloth went through cloth");
        EXPECT((standsOutToTheBack(sheets, tuck) > 0.2_cm), "it stands out to the back");
    }
}

TEST_CASE("A tuck in exactly flat cloth folds the way its crease goes, wherever in the tuck that is",
          "[protection][flat]") {
    for (const double angle : {60.0, -60.0}) {
        for (const uint32_t column : {5U, 6U}) {
            CAPTURE(angle, column);
            Sheets sheets = flatWithATuck();
            crease(sheets, {}, column, angle);
            sheets.begin();
            const Stepped stepped = stepAndCheck(sheets, 25);
            EXPECT((stepped.last.stitchesClosing == 0), "it is shut");
            EXPECT((stepped.met.crossings == 0 && stepped.asSewn.crossings == 0), "no cloth went through cloth");
            EXPECT((standsOutToTheBack(sheets) * angle / 60.0 > 0.2_cm), "with its fronts together it stands out to the back");
        }
    }
}

TEST_CASE("A small bulge turns no fold round: not against a crease, and not where there is none",
          "[protection][flat]") {
    struct Bulge {
        double crease, toTheBack;  // degrees, cm
        double foldsBy;            // 1 to the back, -1 to the front
    };
    // Where nothing else says which way, a bulge as high as the fabric is thick does.
    for (const Bulge& bulge : {Bulge{0.0, -0.03_cm, 1.0}, Bulge{0.0, 0.1_cm, 1.0}, Bulge{0.0, -0.1_cm, -1.0}, Bulge{60.0, -0.03_cm, 1.0},
                               Bulge{60.0, -0.3_cm, 1.0}, Bulge{-60.0, 0.3_cm, -1.0}}) {
        CAPTURE(bulge.crease, bulge.toTheBack);
        Sheets sheets = flatWithATuck();
        if (bulge.crease != 0.0) {
            crease(sheets, {}, 6, bulge.crease);
        }
        for (uint32_t row = 0; row < rowOfSheet; ++row) {
            for (uint32_t column = 5; column < 8; ++column) {
                sheets.start.panels[0].positions[at(row, column)].y += bulge.toTheBack * (column == 6 ? 1.0 : 0.7);
            }
        }
        sheets.begin();
        const Stepped stepped = stepAndCheck(sheets, 30);
        EXPECT((stepped.last.stitchesClosing == 0), "it is shut");
        EXPECT((stepped.met.crossings == 0 && stepped.asSewn.crossings == 0), "no cloth went through cloth");
        EXPECT((standsOutToTheBack(sheets) * bulge.foldsBy > 0.5_cm), "it stands out the way it should");
    }
}

namespace {

struct HangingTuck {
    double weight = 200.0;   // g/m²
    uint32_t wide = 6;       // cm
    double stiffness = 5.0;  // µN·m
};

// A sheet that hangs from its upper edge, exactly flat, with a tuck across it. Another start has every particle up to
// a hundred millionth of a centimetre elsewhere: how the cloth crumples before it folds is another each time.
Sheets hangingWithATuck(const HangingTuck& each,
                        unsigned start = 0,
                        Meshed meshed = Meshed::InRows) {
    Sheet hangs = flatSheet();
    hangs.meshed = meshed;
    hangs.lies = Lies::Upright;
    hangs.weight = each.weight;
    hangs.stiffness = each.stiffness;
    Sheets sheets({hangs}, Laid::Exactly);
    sheets.environment.ground.enabled = false;
    for (uint32_t column = 3; column < 9; ++column) {
        sheets.restShape.stitches.push_back(
            {.panelA = 0, .pointA = at(4, column), .panelB = 0, .pointB = at(4 + each.wide, column), .seam = {}});
    }
    if (start > 0) {
        std::minstd_rand next(start);
        const auto little = [&] { return 1e-8_cm * (2.0 * next() / std::minstd_rand::max() - 1.0); };
        for (Vec3& place : sheets.start.panels[0].positions) {
            place.x += little(), place.y += little(), place.z += little();
        }
    }
    sheets.begin();
    for (uint32_t column = 0; column < rowOfSheet; ++column) {
        sheets.world.pin({sheets.restShape.panels[0].id, at(12, column)});
    }
    return sheets;
}

}  // namespace

TEST_CASE("A tuck across flat cloth that hangs, and that its weight holds flat, folds and shuts",
          "[protection][flat]") {
    const HangingTuck each = GENERATE(HangingTuck{200.0, 4}, HangingTuck{50.0, 6}, HangingTuck{200.0, 6}, HangingTuck{600.0, 6},
                                      HangingTuck{1000.0, 4}, HangingTuck{1000.0, 6});
    CAPTURE(each.weight, each.wide);
    Sheets sheets = hangingWithATuck(each);
    const Stepped stepped = stepAndCheck(sheets, 60);
    EXPECT((stepped.last.stitchesClosing == 0), "it is shut");
    EXPECT((stepped.met.crossings == 0 && stepped.asSewn.crossings == 0), "no cloth went through cloth");
}

namespace {

// Of every triangle, beside how it was cut: its shortest side and its area.
std::pair<double, double> leastOf(const Sheets& sheets) {
    const PanelMesh& cut = *sheets.restShape.panels[0].mesh;
    const std::vector<Vec3> now = sheets.at(0);
    double side = 1.0, area = 1.0;
    for (const auto& [a, b, c] : cut.triangles) {
        for (const auto& [from, to] : {std::pair{a, b}, std::pair{b, c}, std::pair{c, a}}) {
            side = std::min(side, length(now[to] - now[from]) / length(cut.points[to] - cut.points[from]));
        }
        const Vec2 ab = cut.points[b] - cut.points[a], ac = cut.points[c] - cut.points[a];
        area = std::min(area, length(cross(now[b] - now[a], now[c] - now[a])) / std::abs(ab.x * ac.y - ab.y * ac.x));
    }
    return {side, area};
}

}  // namespace

// Limp cloth may shear until it locks (locksAt): a square's short diagonal is then 0.6 of its length, and its area 0.77.
TEST_CASE("The cloth of a tuck that has shut is not crushed",
          "[protection][flat]") {
    const double side = std::numbers::sqrt2 * std::sin((std::numbers::pi / 2.0 - locksAt) / 2.0);
    const double area = std::cos(locksAt);
    for (const auto& [each, leastSide, leastArea] :
         {std::tuple{HangingTuck{}, 0.98, 0.98}, std::tuple{HangingTuck{.stiffness = 0.01}, 0.9 * side, 0.9 * area},
          std::tuple{HangingTuck{.weight = 1000.0, .stiffness = 0.01}, 0.9 * side, 0.9 * area}}) {
        for (const unsigned start : {0U, 3U, 4U, 5U, 16U}) {
            CAPTURE(each.weight, each.stiffness, start);
            Sheets sheets = hangingWithATuck(each, start);
            CHECK(sheets.step(120).stitchesClosing == 0);
            const auto [shortest, least] = leastOf(sheets);
            CHECK(shortest > leastSide);
            CHECK(least > leastArea);
        }
    }
}

// The cloth folds in several places, and its own layers come to lie between the two edges: the threads are drawn in slowly then.
TEST_CASE("Very heavy or limp cloth that hangs comes free of its own folds, and its tuck shuts within two seconds",
          "[protection][flat]") {
    for (const HangingTuck& each :
         {HangingTuck{.weight = 2000.0}, HangingTuck{.stiffness = 0.01}, HangingTuck{.weight = 1000.0, .stiffness = 0.01}}) {
        for (const Meshed meshed : {Meshed::InRows, Meshed::InRowsCutAcross}) {
            for (const unsigned start : {1U, 2U}) {
                CAPTURE(each.weight, each.stiffness, meshed, start);
                Sheets sheets = hangingWithATuck(each, start, meshed);
                Stepped stepped;
                for (int second = 0; second < 2 && (second == 0 || stepped.last.stitchesClosing > 0); ++second) {
                    stepped = stepAndCheck(sheets, 60);
                    REQUIRE((stepped.met.crossings == 0 && stepped.asSewn.crossings == 0));
                }
                REQUIRE(stepped.last.stitchesClosing == 0);
            }
        }
    }
}

TEST_CASE("A wide tuck folds and shuts in cloth that is very heavy or limp and hangs",
          "[protection][flat]") {
    const HangingTuck each = GENERATE(HangingTuck{.weight = 2000.0}, HangingTuck{.stiffness = 0.01});
    Sheets sheets = hangingWithATuck(each);
    const Stepped stepped = stepAndCheck(sheets, 60);
    REQUIRE((stepped.met.crossings == 0 && stepped.asSewn.crossings == 0));
    REQUIRE(stepped.last.stitchesClosing == 0);
}

TEST_CASE("Flat cloth that is sewn to flat cloth, and needs no fold, stays as it is",
          "[protection][flat]") {
    std::vector<Vec3> without;
    for (const double asCut : {0.0, SolverSettings{}.foldAsCut}) {
        Sheets two({flatSheet(), flatSheet({0, 15.0_cm})}, Laid::Exactly);
        two.environment.ground.enabled = false;
        two.environment.gravity = {};
        for (uint32_t column = 0; column < rowOfSheet; ++column) {
            two.restShape.stitches.push_back({.panelA = 0, .pointA = at(12, column), .panelB = 1, .pointB = at(0, column), .seam = {}});
        }
        two.begin();
        SolverSettings settings;
        settings.foldAsCut = asCut;
        Diagnostics last;
        for (int step = 0; step < 15; ++step) {
            last = two.world.step(settings);
            CHECK(last.foldsToBegin == 0);
        }
        EXPECT((last.stitchesClosing == 0), "it is sewn");
        const std::vector<Vec3> now = two.at(0);
        EXPECT((std::ranges::all_of(now, [](Vec3 each) { return each.y == 50.0_cm; })), "it is exactly flat still");
        EXPECT((without.empty() || now == without), "and to the last digit where it is without the start of folds");
        without = now;
    }
}

TEST_CASE("A tuck in exactly flat cloth folds and shuts beside a seam that is sewn already",
          "[protection][flat]") {
    const Tuck tuck{.row = 6};
    Sheets two = flatWithATuck(tuck, {flatSheet({0, 12.0_cm})});
    for (uint32_t column = 0; column < rowOfSheet; ++column) {
        two.restShape.stitches.push_back({.panelA = 0, .pointA = at(12, column), .panelB = 1, .pointB = at(0, column), .seam = {}});
    }
    two.begin();
    const Stepped stepped = stepAndCheck(two, 25);
    EXPECT((stepped.last.stitchesClosing == 0), "it is shut");
    EXPECT((stepped.met.crossings == 0 && stepped.asSewn.crossings == 0), "no cloth went through cloth");
    EXPECT((standsOutToTheBack(two, tuck) > 0.5_cm), "it stands out to the back");
    for (uint32_t column = 0; column < rowOfSheet; ++column) {
        CHECK(two.at(0)[at(12, column)] == two.at(1)[at(0, column)]);
    }
}

namespace {

// Two flat sheets that lie edge to edge, the last row of the first sewn to the first row of the second.
Sheets sewnEdgeToEdge() {
    Sheets two({flatSheet(), flatSheet({0, 12.0_cm})}, Laid::Exactly);
    two.environment.ground.enabled = false;
    two.environment.gravity = {};
    for (uint32_t column = 0; column < rowOfSheet; ++column) {
        two.restShape.stitches.push_back({.panelA = 0, .pointA = at(12, column), .panelB = 1, .pointB = at(0, column), .seam = {}});
    }
    return two;
}

// An edge of 12 cm of a flat sheet, sewn to one of `length` that lies 2 cm from it, in its plane, with as many particles.
// The first sheet has waves as high as `wave`.
Sheets gathered(double length,
                double wave) {
    Sheet shorter = flatSheet({(12.0_cm - length) / 2.0, 14.0_cm});
    shorter.side = length;
    shorter.particleDistance = length / 12.0;
    Sheets two({flatSheet(), shorter}, Laid::Exactly);
    two.environment.ground.enabled = false;
    two.environment.gravity = {};
    for (uint32_t column = 0; column < rowOfSheet; ++column) {
        two.restShape.stitches.push_back({.panelA = 0, .pointA = at(12, column), .panelB = 1, .pointB = at(0, column), .seam = {}});
    }
    for (Vec3& each : two.start.panels[0].positions) {
        each.y += wave * std::sin(1.3 * each.x + 0.7 * each.z);
    }
    return two;
}

double heightOfGathers(const Sheets& sheets) {
    const std::vector<Vec3> now = sheets.at(0);
    const auto [low, high] = std::ranges::minmax(now, {}, &Vec3::y);
    return high.y - low.y;
}

}  // namespace

TEST_CASE("A tuck in flat cloth folds and shuts across a seam that is sewn already",
          "[protection][flat]") {
    for (const uint32_t wide : {4U, 6U}) {
        CAPTURE(wide);
        Sheets two = sewnEdgeToEdge();
        for (uint32_t row = 9; row < 13; ++row) {
            two.restShape.stitches.push_back({.panelA = 0, .pointA = at(row, 4), .panelB = 0, .pointB = at(row, 4 + wide), .seam = {}});
        }
        for (uint32_t row = 1; row < 4; ++row) {
            two.restShape.stitches.push_back({.panelA = 1, .pointA = at(row, 4), .panelB = 1, .pointB = at(row, 4 + wide), .seam = {}});
        }
        two.begin();
        const Stepped stepped = stepAndCheck(two, 25);
        EXPECT((stepped.last.stitchesClosing == 0), "it is shut");
        EXPECT((stepped.met.crossings == 0 && stepped.asSewn.crossings == 0), "no cloth went through cloth");
        for (uint32_t column = 0; column < rowOfSheet; ++column) {
            CHECK(two.at(0)[at(12, column)] == two.at(1)[at(0, column)]);
        }
    }
}

// Two sheets sewn edge to edge, and a tuck with that seam along its fold.
struct SeamInTuck {
    const char* what;
    uint32_t before = 2, beyond = 2;  // cm, from the tuck's stitches to the seam, in the first sheet and in the second
    double fold = 0.0;                // degrees, of the seam
    double toTheBack = 0.0_cm;        // how far the cloth at the seam stands out as it begins
    bool frontsOpposite = false;      // the second lies on its front
    double apart = 0.0_cm;            // the two edges, as they begin
    double stiffness = 5.0;           // µN·m, of the second sheet; the first has 5
    double weight = 200.0;            // g/m²
    double particleDistance = 1.0_cm;
};

struct TuckOverSeam {
    Sheets sheets;
    uint32_t ofFirst = 0, ofSecond = 0, atSeam = 0;  // halfway along the tuck

    double seamStandsOut() const {
        const std::vector<Vec3> first = sheets.at(0);
        return first[atSeam].y - (first[ofFirst].y + sheets.at(1)[ofSecond].y) / 2.0;
    }
};

TuckOverSeam tuckOverSeam(const SeamInTuck& each) {
    Sheet one = flatSheet(), other = flatSheet({0, 12.0_cm + each.apart});
    other.stiffness = each.stiffness;
    for (Sheet* const sheet : {&one, &other}) {
        sheet->weight = each.weight;
        sheet->particleDistance = each.particleDistance;
    }
    const auto perCm = static_cast<uint32_t>(std::lround(1.0_cm / each.particleDistance));
    const uint32_t last = 12 * perCm, inARow = last + 1;
    TuckOverSeam made{.sheets = Sheets({one, other}, Laid::Exactly)};
    Sheets& sheets = made.sheets;
    sheets.environment.ground.enabled = false;
    sheets.environment.gravity = {};
    const auto inSecond = [&](uint32_t rowsFromSeam, uint32_t column) {
        return (each.frontsOpposite ? last - rowsFromSeam : rowsFromSeam) * inARow + column;
    };
    if (each.frontsOpposite) {
        std::vector<Vec3>& second = sheets.start.panels[1].positions;
        for (uint32_t row = 0; row < inARow / 2; ++row) {
            std::swap_ranges(second.begin() + row * inARow, second.begin() + (row + 1) * inARow, second.begin() + (last - row) * inARow);
        }
    }
    for (uint32_t column = 0; column < inARow; ++column) {
        sheets.restShape.stitches.push_back(
            {.panelA = 0, .pointA = last * inARow + column, .panelB = 1, .pointB = inSecond(0, column), .seam = {}, .fold = each.fold});
    }
    for (uint32_t column = 3 * perCm; column <= 8 * perCm; ++column) {
        sheets.restShape.stitches.push_back({.panelA = 0,
                                             .pointA = (last - each.before * perCm) * inARow + column,
                                             .panelB = 1,
                                             .pointB = inSecond(each.beyond * perCm, column),
                                             .seam = {}});
    }
    for (std::size_t sheet = 0; sheet < 2; ++sheet) {
        for (Vec3& at : sheets.start.panels[sheet].positions) {
            at.y += each.toTheBack * std::max(0.0, 1.0 - std::abs(at.z - 12.0_cm) / 3.0_cm);
        }
    }
    made.atSeam = last * inARow + 5 * perCm;
    made.ofFirst = made.atSeam - each.before * perCm * inARow;
    made.ofSecond = inSecond(each.beyond * perCm, 5 * perCm);
    return made;
}

TEST_CASE("A tuck in flat cloth folds and shuts where a seam runs along its fold",
          "[protection][flat]") {
    const SeamInTuck each = GENERATE(
        SeamInTuck{.what = "in the middle"}, SeamInTuck{.what = "a wide one", .before = 3, .beyond = 3},
        SeamInTuck{.what = "beside the middle", .before = 1, .beyond = 3},
        SeamInTuck{.what = "a seam that folds to the back", .before = 3, .beyond = 3, .fold = 60.0, .toTheBack = -0.3_cm},
        SeamInTuck{.what = "a seam that folds to the front", .before = 3, .beyond = 3, .fold = -60.0, .toTheBack = 0.3_cm},
        SeamInTuck{.what = "fronts opposite, to the back", .fold = 60.0, .frontsOpposite = true},
        SeamInTuck{.what = "fronts opposite, to the front", .fold = -60.0, .frontsOpposite = true},
        SeamInTuck{.what = "a seam that is still open", .apart = 2.0_cm}, SeamInTuck{.what = "on stiffer cloth", .stiffness = 50.0},
        SeamInTuck{.what = "heavy", .before = 3, .beyond = 3, .weight = 1000.0},
        SeamInTuck{.what = "small triangles", .particleDistance = 0.5_cm});
    CAPTURE(each.what);
    TuckOverSeam tuck = tuckOverSeam(each);
    tuck.sheets.begin();
    const Stepped stepped = stepAndCheck(tuck.sheets, each.weight > 200.0 ? 50 : 35);
    EXPECT((stepped.last.stitchesClosing == 0), "it is shut, and so is the seam");
    EXPECT((stepped.met.crossings == 0 && stepped.asSewn.crossings == 0), "no cloth went through cloth");
    EXPECT((tuck.seamStandsOut() * (each.fold < 0.0 ? -1.0 : 1.0) > 0.5_cm), "it stands out the way its seam folds, else to the back");
}

TEST_CASE("A tuck over a seam that is still open stands out as far as over one that is shut",
          "[protection][flat]") {
    const auto standsOut = [](double apart) {
        TuckOverSeam tuck = tuckOverSeam({.what = "", .apart = apart});
        tuck.sheets.begin();
        tuck.sheets.step(35);
        return tuck.seamStandsOut();
    };
    CHECK(std::abs(standsOut(2.0_cm) - standsOut(0.0_cm)) < 0.1_cm);
}

// As the front and the back of a garment: from the one edge of a seam to the other there is cloth through the other seam.
TEST_CASE("Two seams between the same two pieces shut, also where both begin far open",
          "[protection][flat]") {
    Sheet above = flatSheet();
    above.height += 6.0_cm;
    Sheets sheets({flatSheet(), above}, Laid::Exactly);
    sheets.environment.ground.enabled = false;
    sheets.environment.gravity = {};
    constexpr uint32_t last = 12, inARow = last + 1;
    for (const uint32_t column : {0U, last}) {
        for (uint32_t row = 0; row <= last; ++row) {
            const uint32_t point = row * inARow + column;
            sheets.restShape.stitches.push_back({.panelA = 0, .pointA = point, .panelB = 1, .pointB = point, .seam = {}});
        }
    }
    sheets.begin();
    const Diagnostics last60 = sheets.step(60);
    CHECK(last60.stitchesShut == sheets.restShape.stitches.size());
}

// All of the fold is in the soft cloth, which folds in several places.
TEST_CASE("A tuck folds and shuts where a seam joins limp cloth to cloth a hundred times as stiff",
          "[protection][flat]") {
    const auto [before, beyond] = GENERATE(std::pair{2U, 2U}, std::pair{3U, 1U}, std::pair{3U, 3U});
    CAPTURE(before, beyond);
    TuckOverSeam tuck = tuckOverSeam({.what = "", .before = before, .beyond = beyond, .stiffness = 500.0});
    tuck.sheets.begin();
    REQUIRE(stepAndCheck(tuck.sheets, 40).last.stitchesClosing == 0);
}

// From folded one way to folded the other, in a 240th of a second: the shorter way round would be through itself.
TEST_CASE("Cloth that is thrown from one fold into the other over flat is folded as it lies",
          "[protection]") {
    constexpr double folded = 2.0_rad, flaps = 1.0_cm;
    const double upwards = GENERATE(1.0, -1.0), inAPart = GENERATE(0.5, 0.9, 1.0, 1.1);
    CAPTURE(upwards, inAPart);
    Sheets sheet({{.height = 50.0_cm, .side = 2.0 * flaps, .particleDistance = flaps, .meshed = Meshed::InRows}});
    sheet.environment.ground.enabled = false;
    PanelMotion& motion = sheet.start.panels.front();
    const double middle = motion.positions[1].x;
    for (std::size_t k = 0; k < motion.positions.size(); ++k) {
        const double off = motion.positions[k].x - middle;
        const double lifted = upwards * std::abs(off);
        motion.positions[k] = {middle + off * std::cos(folded / 2.0), 50.0_cm + lifted * std::sin(folded / 2.0), motion.positions[k].z};
        motion.velocities[k] = {0, -2.0 * inAPart * lifted * std::sin(folded / 2.0) * 240.0, 0};
    }
    sheet.begin();
    for (int step = 0; step < 30; ++step) {
        sheet.step(1);
        const std::vector<double> turns = sheet.world.snapshot()->motion.panels.front().turns;
        CAPTURE(step);
        REQUIRE(std::abs(*std::ranges::max_element(turns, {}, [](double turn) { return std::abs(turn); })) < std::numbers::pi + 0.5_rad);
    }
}

// The soft cloth, which is shorter, comes to lie between the two edges if the stiff cloth does not leave the way first.
TEST_CASE("A tuck folds and shuts where most of its fold is in cloth a hundred times as stiff as the rest",
          "[protection][flat]") {
    const uint32_t before = GENERATE(1U, 2U);
    CAPTURE(before);
    TuckOverSeam tuck = tuckOverSeam({.what = "", .before = before, .beyond = 3, .stiffness = 500.0});
    tuck.sheets.begin();
    const Stepped stepped = stepAndCheck(tuck.sheets, 60);
    CHECK(stepped.last.stitchesClosing == 0);
    CHECK((stepped.met.crossings == 0 && stepped.asSewn.crossings == 0));
}

TEST_CASE("Two sheets that lie on each other are sewn at two edges as they lie: their cloth is folded at a seam already",
          "[protection][flat]") {
    Sheet over = flatSheet();
    over.height += 1.0_cm;
    Sheets two({flatSheet(), over}, Laid::Exactly);
    two.environment.ground.enabled = false;
    two.environment.gravity = {};
    std::vector<Vec3>& upper = two.start.panels[1].positions;  // its back to the other's back
    for (uint32_t row = 0; row < rowOfSheet; ++row) {
        std::reverse(upper.begin() + row * rowOfSheet, upper.begin() + (row + 1) * rowOfSheet);
    }
    const std::array<SeamId, 2> seams{SeamId{1}, SeamId{2}};
    for (const std::size_t edge : {0, 1}) {
        for (uint32_t row = 0; row < rowOfSheet; ++row) {
            two.restShape.stitches.push_back({.panelA = 0,
                                              .pointA = at(row, edge == 0 ? 0 : 12),
                                              .panelB = 1,
                                              .pointB = at(row, edge == 0 ? 12 : 0),
                                              .seam = seams[edge]});
        }
    }
    two.begin();
    for (int step = 0; step < 20; ++step) {
        CAPTURE(step);
        const Stepped stepped = stepAndCheck(two, 1);
        REQUIRE(stepped.last.foldsToBegin == 0);
        REQUIRE(stepped.met.crossings == 0);
    }
    REQUIRE(two.world.step({}).stitchesClosing == 0);
}

TEST_CASE("A long edge is gathered onto a shorter one",
          "[protection][flat]") {
    for (const double length : {9.0_cm, 6.0_cm}) {
        for (const double wave : {0.0_cm, 0.01_cm}) {
            CAPTURE(length, wave);
            Sheets two = gathered(length, wave);
            two.begin();
            const Stepped stepped = stepAndCheck(two, 20);
            EXPECT((stepped.last.stitchesClosing == 0), "it is sewn");
            EXPECT((stepped.met.crossings == 0 && stepped.asSewn.crossings == 0), "no cloth went through cloth");
            if (wave > 0.0) {
                EXPECT((heightOfGathers(two) > 1.0_cm), "it stands out of the plane; how long its edges are is asked in SeamTests");
            }
        }
    }
}

TEST_CASE("A long edge of exactly flat cloth stands in gathers on a shorter one",
          "[protection][flat]") {
    for (const double length : {10.0_cm, 9.0_cm, 8.0_cm}) {
        CAPTURE(length);
        Sheets two = gathered(length, 0.0_cm);
        two.begin();
        REQUIRE(stepAndCheck(two, 20).last.stitchesClosing == 0);
        REQUIRE(heightOfGathers(two) > 1.0_cm);
    }
}

TEST_CASE("A tuck with other cloth in the way of its fold goes through none of it",
          "[protection][flat]") {
    const auto frozen = [](double height) {
        return Sheet{.height = height, .mobility = Mobility::Frozen, .side = 24.0_cm, .moved = {-6.0_cm, -6.0_cm}};
    };
    SECTION("behind it: it moves away from that, and shuts") {
        Sheets sheets = flatWithATuck({}, {frozen(50.12_cm)});
        sheets.begin();
        const Stepped stepped = stepAndCheck(sheets, 25);
        EXPECT((stepped.last.stitchesClosing == 0), "it is shut");
        EXPECT((stepped.met.crossings == 0 && stepped.asSewn.crossings == 0), "no cloth went through cloth");
    }
    SECTION("on both sides, with no room between them for a fold: it stays open, and the solver says why") {
        Sheets sheets = flatWithATuck({}, {frozen(50.105_cm), frozen(49.895_cm)});
        sheets.begin();
        const Stepped stepped = stepAndCheck(sheets, 60);
        EXPECT((stepped.last.finite && stepped.met.crossings == 0 && stepped.asSewn.crossings == 0), "no cloth went through cloth");
        EXPECT((stepped.last.stitchesClosing == 6 && stepped.last.foldsToBegin == 6), "all its cloth is still to fold");
        EXPECT((stepped.last.shortened.particlesShortened == 0), "and it lies calm");
    }
}

TEST_CASE("The check of the tests looks at every place a step puts the cloth at",
          "[protection]") {
    SECTION("cloth that goes through cloth and comes back in the same step") {
        // A particle over a triangle, under it after a part, and where it was again after the next.
        const Moved down = particleAndTriangle({1, 1, 1}, {1, -1, 1});
        const std::vector<uint32_t> itself{0, 1, 2, 3};
        const Path path{.triangles = down.triangles,
                        .places = {{.positions = down.from, .isOneWith = itself},
                                   {.positions = down.to, .isOneWith = itself},
                                   {.positions = down.from, .isOneWith = itself}}};
        EXPECT((whatMetOn(path).met == Met{.crossings = 2}), "it is through, and through again");
        const Path endsOnly{.triangles = path.triangles, .places = {path.places.front(), path.places.back()}};
        EXPECT((whatMetOn(endsOnly).met == nothingMet), "which where the step begins and ends does not tell");
    }
    SECTION("two particles that become one, with a third sheet between them and without") {
        // Two triangles that lie beside each other with a gap, and one that stands in the gap and lies in the way.
        for (const double off : {0.0, 10.0}) {
            CAPTURE(off);
            Path path{.triangles = {{0, 1, 2}, {3, 4, 5}, {6, 7, 8}},
                      .places = {{.positions = {{-0.1, 0, 0},
                                                {-3, 0, -1},
                                                {-3, 0, 1},
                                                {0.1, 0, 0},
                                                {3, 0, -1},
                                                {3, 0, 1},
                                                {0.05, -1, off - 1},
                                                {0.05, 2, off},
                                                {0.05, -1, off + 1}},
                                  .isOneWith = {0, 1, 2, 3, 4, 5, 6, 7, 8}}}};
            Path::Place sewn = path.places.front();
            sewn.by = SimulationWorld::Moved::ByBecomingOne;
            sewn.positions[0] = sewn.positions[3] = {};
            sewn.isOneWith[3] = 0;
            path.places.push_back(sewn);
            const Found found = whatMetOn(path);
            EXPECT((found.met == nothingMet), "no part of a step moved it");
            EXPECT(((found.asSewn.crossings > 0) == (off == 0.0)), "sewing did, through the third where it is in the way");
            EXPECT((off == 0.0 || found.asSewn == nothingMet), "and the two that become one do not meet each other");
        }
    }
    SECTION("a seam that shuts, in the step") {
        // Two sheets in one plane, 1 cm between their edges, sewn along them.
        Sheets two({{.height = 50.0_cm}, {.height = 50.0_cm, .moved = {21.0_cm, 0}}}, Laid::Exactly);
        two.environment.ground.enabled = false;
        const PanelMesh &left = *two.restShape.panels[0].mesh, &right = *two.restShape.panels[1].mesh;
        for (uint32_t a = 0; a < left.points.size(); ++a) {
            for (uint32_t b = 0; b < right.points.size(); ++b) {
                const Vec3 apart = two.start.panels[1].positions[b] - two.start.panels[0].positions[a];
                if (length(apart - Vec3{1.0_cm, 0, 0}) < 1e-6) {
                    two.restShape.stitches.push_back(Stitch{0, a, 1, b, {}});
                }
            }
        }
        REQUIRE(two.restShape.stitches.size() == 11);
        two.begin();
        const Stepped stepped = stepAndCheck(two, 12);
        EXPECT((stepped.last.stitchesShut == two.restShape.stitches.size()), "the seam is shut");
        const bool looked = std::ranges::contains(stepped.path.places, SimulationWorld::Moved::ByBecomingOne, &Path::Place::by);
        EXPECT((looked), "which was looked at");
        EXPECT((stepped.met.crossings == 0 && stepped.asSewn.crossings == 0), "and nothing went through");
    }
}

TEST_CASE("The check of the tests tells what goes through from what touches and what leaves",
          "[protection]") {
    const Met nothing{}, through{.crossings = 1}, touched{.touches = 1}, left{.separations = 1};
    SECTION("a particle through a triangle, and past it, and not as far as it") {
        CHECK(whatMet(particleAndTriangle({1, 1, 1}, {1, -1, 1})) == through);
        CHECK(whatMet(particleAndTriangle({1, 1, 1}, {1.5, -3, 0.5})) == through);
        CHECK(whatMet(particleAndTriangle({3, 1, 3}, {3, -1, 3})) == nothing);  // beside the long side
        CHECK(whatMet(particleAndTriangle({1, 1, 1}, {1, 0.01, 1})) == nothing);
        CHECK(whatMet(particleAndTriangle({1, 1, 1}, {9, 1, 1})) == nothing);  // along it
    }
    SECTION("a particle that begins on a triangle and leaves it, and one that ends on it") {
        CHECK(whatMet(particleAndTriangle({1, 0, 1}, {1, 1, 1})) == left);
        CHECK(whatMet(particleAndTriangle({1, 0, 1}, {1, -1, 1})) == left);
        CHECK(whatMet(particleAndTriangle({1, 1, 1}, {1, 0, 1})) == touched);
    }
    SECTION("a particle through the side that two triangles share is through once") {
        CHECK(whatMet(particleAndSquare({2, 1, 2}, {2, -1, 2})) == through);
        CHECK(whatMet(particleAndSquare({2.01, 1, 2}, {2.01, -1, 2})) == through);
        CHECK(whatMet(particleAndSquare({1, 1, 3}, {3, -1, 1})) == through);  // slanting, through the same side
    }
    SECTION("a particle through a corner that four triangles share is through once") {
        Moved fan{.from = {{0, 0, 0}, {2, 0, 0}, {0, 0, 2}, {-2, 0, 0}, {0, 0, -2}, {0, 1, 0}},
                  .to = {{0, 0, 0}, {2, 0, 0}, {0, 0, 2}, {-2, 0, 0}, {0, 0, -2}, {0, -1, 0}},
                  .triangles = {{0, 1, 2}, {0, 2, 3}, {0, 3, 4}, {0, 4, 1}}};
        CHECK(whatMet(fan) == through);
    }
    SECTION("a particle over the ridge of a roof touches it; down through the ridge it is through") {
        CHECK(whatMet(particleAndFold(-2, {-1, 0, 2}, {1, 0, 2})) == touched);
        CHECK(whatMet(particleAndFold(-2, {0, 1, 2}, {0, -1, 2})) == through);
        CHECK(whatMet(particleAndFold(2, {0, 1, 2}, {0, -1, 2})) == through);  // into the bottom of a valley and out below
    }
    SECTION("a particle exactly over an open edge or an open corner touches it") {
        CHECK(whatMet(particleAndTriangle({2, 1, 0}, {2, -1, 0})) == touched);
        CHECK(whatMet(particleAndTriangle({4, 1, 0}, {4, -1, 0})) == touched);
    }
    SECTION("a particle that goes along in the plane of a triangle and into it") {
        CHECK(whatMet(particleAndTriangle({-1, 0, 1}, {1, 0, 1})) == Met{.inOnePlane = 1});
        CHECK(whatMet(particleAndTriangle({-3, 0, 1}, {-1, 0, 1})) == nothing);
    }
    SECTION("a particle and a triangle that go the same way, and one that is overtaken") {
        Moved together = particleAndTriangle({1, 1, 1}, {1, 301, 1});
        for (std::size_t k = 0; k < 3; ++k) {
            together.to[k] = together.from[k] + Vec3{0, 300, 0};
        }
        CHECK(whatMet(together) == nothing);
        together.to[3] = {1, 200, 1};
        CHECK(whatMet(together) == through);
    }
    SECTION("a triangle that turns through a particle") {
        Moved turns = particleAndTriangle({1, 0.5, 1}, {1, 0.5, 1});
        turns.to[1] = {4, 3, 0};  // two corners lift, the triangle sweeps up through the particle
        turns.to[2] = {0, 3, 4};
        CHECK(whatMet(turns) == through);
    }
    SECTION("a triangle with no area meets nothing") {
        Moved line = particleAndTriangle({1, 1, 0}, {1, -1, 0});
        line.from[2] = line.to[2] = {2, 0, 0};
        CHECK(whatMet(line) == nothing);
    }
    SECTION("a side through a side, and past its end, and not as far as it") {
        CHECK(whatMet(sideAndSide({0, 1, 0}, {0, -1, 0})) == through);
        CHECK(whatMet(sideAndSide({3, 1, 0}, {3, -1, 0})) == nothing);
        CHECK(whatMet(sideAndSide({0, 1, 0}, {0, 0.01, 0})) == nothing);
        CHECK(whatMet(sideAndSide({0, 1, 0}, {1, 1, 5})) == nothing);
    }
    SECTION("the end of a side that comes down on a side goes on in the plane of the other triangle") {
        CHECK(whatMet(sideAndSide({2, 1, 0}, {2, -1, 0})) == Met{.inOnePlane = 1});
    }
    SECTION("two sides that lie the same way and meet all along are in one plane, and are not counted as through") {
        Moved alike = sideAndSide({0, 1, 0}, {0, -1, 0});
        for (std::vector<Vec3>* each : {&alike.from, &alike.to}) {
            const double height = (*each)[3].y;
            (*each)[3] = {-1, height, 0};
            (*each)[4] = {1, height, 0};
            (*each)[5] = {0, height + 80, 3};
        }
        CHECK(whatMet(alike) == Met{.inOnePlane = 2});
    }
    SECTION("a side that begins on a side and leaves it, and one that ends on it") {
        CHECK(whatMet(sideAndSide({0, 0, 0}, {0, 1, 0})) == left);
        CHECK(whatMet(sideAndSide({0, 1, 0}, {0, 0, 0})) == touched);
    }
}
