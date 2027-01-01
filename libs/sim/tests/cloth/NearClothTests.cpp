#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <numbers>
#include <numeric>
#include <optional>
#include <random>
#include <set>
#include <span>
#include <tuple>
#include <vector>

#include "Expect.h"
#include "twintailor/cloth/NearCloth.h"

using namespace twintailor;
using namespace twintailor::cloth;

namespace {

struct Sheet {
    std::vector<Vec3> positions;
    std::vector<std::array<uint32_t, 3>> triangles;
    std::vector<std::array<Vec2, 3>> cornersInPattern;
    double thickness = 0.1;
};

// A sheet of `across` by `along` squares of `size` cm, each cut in two, laid by `place`.
template <class Place>
Sheet sheet(int across,
            int along,
            double size,
            Place place) {
    Sheet made;
    for (int j = 0; j <= along; ++j) {
        for (int i = 0; i <= across; ++i) {
            made.positions.push_back(place(i * size, j * size));
        }
    }
    const auto at = [&](int i, int j) { return static_cast<uint32_t>(j * (across + 1) + i); };
    for (int j = 0; j < along; ++j) {
        for (int i = 0; i < across; ++i) {
            const auto inPattern = [&](int column, int row) { return Vec2{column * size, row * size}; };
            made.triangles.push_back({at(i, j), at(i + 1, j), at(i + 1, j + 1)});
            made.cornersInPattern.push_back({inPattern(i, j), inPattern(i + 1, j), inPattern(i + 1, j + 1)});
            made.triangles.push_back({at(i, j), at(i + 1, j + 1), at(i, j + 1)});
            made.cornersInPattern.push_back({inPattern(i, j), inPattern(i + 1, j + 1), inPattern(i, j + 1)});
        }
    }
    return made;
}

void shake(Sheet& sheetInOut,
           double by,
           uint32_t seed) {
    std::mt19937 chance(seed);
    std::uniform_real_distribution<double> within(-by, by);
    for (Vec3& each : sheetInOut.positions) {
        each = each + Vec3{within(chance), within(chance), within(chance)};
    }
}

std::vector<ClothSurface> surfacesOf(const std::vector<Sheet>& sheets) {
    std::vector<ClothSurface> made;
    for (const Sheet& each : sheets) {
        made.push_back({each.positions, each.triangles, {}, {&each.thickness, 1}, each.cornersInPattern});
    }
    return made;
}

// A pair by what it is of: its kind, its surfaces and its particles, the two of a side in order.
// Of an inner point and a triangle: three times the point's triangle and which point, and the other triangle.
using Named = std::tuple<int, uint32_t, uint32_t, std::array<uint32_t, 4>>;
Named nameOf(const NearPair& pair) {
    if (pair.kind == NearPair::Kind::PointAndTriangle) {
        return {2, pair.surfaceA, pair.surfaceB, {pair.featureA, pair.featureB, 0, 0}};
    }
    std::array<uint32_t, 4> particles{pair.particles[0], pair.particles[1], pair.particles[2], pair.particles[3]};
    if (pair.kind == NearPair::Kind::SideAndSide) {
        std::sort(particles.begin(), particles.begin() + 2);
        std::sort(particles.begin() + 2, particles.end());
    }
    return {static_cast<int>(pair.kind), pair.surfaceA, pair.surfaceB, particles};
}

double toSide(Vec3 place,
              Vec3 from,
              Vec3 to) {
    const Vec3 along = to - from;
    const double share = std::clamp(dot(place - from, along) / dot(along, along), 0.0, 1.0);
    return length(place - (from + along * share));
}

// From a place to a triangle: to its plane where the place is over the triangle, else to the nearest of its sides.
double toTriangle(Vec3 place,
                  Vec3 a,
                  Vec3 b,
                  Vec3 c) {
    const Vec3 normal = cross(b - a, c - a);
    const auto inside = [&](Vec3 from, Vec3 to) { return dot(cross(to - from, place - from), normal) >= 0.0; };
    if (inside(a, b) && inside(b, c) && inside(c, a)) {
        return std::abs(dot(place - a, normal)) / length(normal);
    }
    return std::min({toSide(place, a, b), toSide(place, b, c), toSide(place, c, a)});
}

// Where a triangle is nearest to a place: its plane where the place is over it, else the nearest place of its sides.
Vec3 nearestOf(Vec3 place,
               Vec3 a,
               Vec3 b,
               Vec3 c) {
    const Vec3 normal = cross(b - a, c - a);
    const auto inside = [&](Vec3 from, Vec3 to) { return dot(cross(to - from, place - from), normal) >= 0.0; };
    if (inside(a, b) && inside(b, c) && inside(c, a)) {
        return place - normal * (dot(place - a, normal) / dot(normal, normal));
    }
    Vec3 best = a;
    for (const auto& [from, to] : {std::pair{a, b}, std::pair{b, c}, std::pair{c, a}}) {
        const Vec3 along = to - from;
        const Vec3 here = from + along * std::clamp(dot(place - from, along) / dot(along, along), 0.0, 1.0);
        if (length(place - here) < length(place - best)) {
            best = here;
        }
    }
    return best;
}

// An inner point of a triangle: 2/3 of corner k and 1/6 of each other.
Vec3 innerPointOf(const Sheet& sheet,
                  uint32_t triangle,
                  uint32_t k) {
    const auto& corners = sheet.triangles[triangle];
    return (sheet.positions[corners[0]] + sheet.positions[corners[1]] + sheet.positions[corners[2]]) * (1.0 / 6.0) +
           sheet.positions[corners[k]] * 0.5;
}

// The sides that one triangle only has, by each of their two particles.
using OpenEdges = std::multimap<uint32_t, std::array<uint32_t, 2>>;

OpenEdges openEdgesOf(const Sheet& sheet) {
    std::map<std::array<uint32_t, 2>, int> triangles;
    for (const auto& t : sheet.triangles) {
        for (int k = 0; k < 3; ++k) {
            ++triangles[{std::min(t[k], t[(k + 1) % 3]), std::max(t[k], t[(k + 1) % 3])}];
        }
    }
    OpenEdges open;
    for (const auto& [side, count] : triangles) {
        if (count == 1) {
            open.emplace(side[0], side);
            open.emplace(side[1], side);
        }
    }
    return open;
}

// Whether a place of a triangle is on an open edge: one that has a corner of the triangle.
bool onOpenEdgeOf(const Sheet& sheet,
                  const OpenEdges& open,
                  uint32_t triangle,
                  Vec3 place) {
    for (const uint32_t corner : sheet.triangles[triangle]) {
        const auto [from, to] = open.equal_range(corner);
        for (auto side = from; side != to; ++side) {
            if (toSide(place, sheet.positions[side->second[0]], sheet.positions[side->second[1]]) < 1e-9) {
                return true;
            }
        }
    }
    return false;
}

// Every particle with every triangle, every inner point with every triangle and every side with every side, with no boxes
// and no tree. Two sides are a pair
// where they are nearest between the ends of both; the least of their energy along both is found by its two equations.
// Two open edges are one too where a particle of one is right at the other, between its ends.
std::set<Named> allPairs(const std::vector<Sheet>& sheets,
                         double beyondThickness) {
    std::set<Named> found;
    std::vector<std::vector<std::array<uint32_t, 2>>> sides(sheets.size());
    std::vector<std::set<std::array<uint32_t, 2>>> open(sheets.size());
    for (std::size_t s = 0; s < sheets.size(); ++s) {
        std::set<std::array<uint32_t, 2>> known;
        for (const auto& t : sheets[s].triangles) {
            for (int k = 0; k < 3; ++k) {
                known.insert({std::min(t[k], t[(k + 1) % 3]), std::max(t[k], t[(k + 1) % 3])});
            }
        }
        sides[s].assign(known.begin(), known.end());
        for (const auto& [particle, side] : openEdgesOf(sheets[s])) {
            open[s].insert(side);
        }
    }
    for (uint32_t s = 0; s < sheets.size(); ++s) {
        for (uint32_t o = 0; o < sheets.size(); ++o) {
            const double seen = (sheets[s].thickness + sheets[o].thickness) / 2.0 + beyondThickness;
            for (uint32_t p = 0; p < sheets[s].positions.size(); ++p) {
                for (const auto& t : sheets[o].triangles) {
                    if (s == o && (t[0] == p || t[1] == p || t[2] == p)) {
                        continue;
                    }
                    if (toTriangle(sheets[s].positions[p], sheets[o].positions[t[0]], sheets[o].positions[t[1]],
                                   sheets[o].positions[t[2]]) < seen) {
                        found.insert({0, s, o, {p, t[0], t[1], t[2]}});
                    }
                }
            }
            for (uint32_t t = 0; t < sheets[s].triangles.size(); ++t) {
                for (uint32_t k = 0; k < 3; ++k) {
                    const Vec3 point = innerPointOf(sheets[s], t, k);
                    for (uint32_t u = 0; u < sheets[o].triangles.size(); ++u) {
                        const auto& [a, b, c] = sheets[o].triangles[u];
                        const bool share = s == o && std::ranges::any_of(sheets[s].triangles[t], [&](uint32_t corner) {
                                               return corner == a || corner == b || corner == c;
                                           });
                        if (share) {
                            continue;
                        }
                        const Vec3 nearest = nearestOf(point, sheets[o].positions[a], sheets[o].positions[b], sheets[o].positions[c]);
                        if (length(point - nearest) < seen) {
                            found.insert({2, s, o, {t * 3 + k, u, 0, 0}});
                        }
                    }
                }
            }
            if (o < s) {
                continue;
            }
            for (std::size_t i = 0; i < sides[s].size(); ++i) {
                for (std::size_t j = s == o ? i + 1 : 0; j < sides[o].size(); ++j) {
                    const auto& [a0, a1] = sides[s][i];
                    const auto& [b0, b1] = sides[o][j];
                    if (s == o && (a0 == b0 || a0 == b1 || a1 == b0 || a1 == b1)) {
                        continue;
                    }
                    const Vec3 u = sheets[s].positions[a1] - sheets[s].positions[a0];
                    const Vec3 v = sheets[o].positions[b1] - sheets[o].positions[b0];
                    const Vec3 w = sheets[s].positions[a0] - sheets[o].positions[b0];
                    const double uu = dot(u, u), vv = dot(v, v), uv = dot(u, v);
                    const double whole = uu * vv - uv * uv;
                    if (whole <= 1e-12 * uu * vv) {
                        continue;
                    }
                    const double first = (uv * dot(v, w) - vv * dot(u, w)) / whole;
                    const double second = (uu * dot(v, w) - uv * dot(u, w)) / whole;
                    const bool between = first > 0.0 && first < 1.0 && second > 0.0 && second < 1.0;
                    const auto isInside = [](double share) { return share > 1e-9 && share < 1.0 - 1e-9; };
                    const auto isAtEnd = [](double share) { return std::abs(share) <= 1e-9 || std::abs(share - 1.0) <= 1e-9; };
                    const bool edgesMeetAtAParticle = open[s].contains(sides[s][i]) && open[o].contains(sides[o][j]) &&
                                                      ((isInside(first) && isAtEnd(second)) || (isAtEnd(first) && isInside(second)));
                    if ((between || edgesMeetAtAParticle) && length(w + u * first - v * second) < seen) {
                        found.insert({1, s, o, {a0, a1, b0, b1}});
                    }
                }
            }
        }
    }
    return found;
}

// The search's pairs by name. A pair of two surfaces is named from the lower surface for sides, as allPairs does.
std::set<Named> searched(const std::vector<Sheet>& sheets,
                         double beyondThickness,
                         NearCloth& search) {
    const std::vector<ClothSurface> surfaces = surfacesOf(sheets);
    search.find(surfaces, beyondThickness);
    std::set<Named> found;
    for (NearPair pair : search.pairs()) {
        if (pair.kind == NearPair::Kind::SideAndSide && std::pair{pair.surfaceA, std::min(pair.particles[0], pair.particles[1])} >
                                                            std::pair{pair.surfaceB, std::min(pair.particles[2], pair.particles[3])}) {
            std::swap(pair.surfaceA, pair.surfaceB);
            std::swap(pair.particles[0], pair.particles[2]);
            std::swap(pair.particles[1], pair.particles[3]);
        }
        EXPECT(found.insert(nameOf(pair)).second, "no pair is found twice");
    }
    return found;
}

std::set<Named> inOrder(std::set<Named> pairs) {
    std::set<Named> made;
    for (auto [kind, a, b, particles] : pairs) {
        if (kind == 1 && std::pair{a, std::min(particles[0], particles[1])} > std::pair{b, std::min(particles[2], particles[3])}) {
            std::swap(a, b);
            std::swap(particles[0], particles[2]);
            std::swap(particles[1], particles[3]);
        }
        if (kind == 1) {
            std::sort(particles.begin(), particles.begin() + 2);
            std::sort(particles.begin() + 2, particles.end());
        }
        made.insert({kind, a, b, particles});
    }
    return made;
}

// A place of a sheet as the search does not work it out: on a triangle, by how much of each corner it is.
struct OnSheet {
    Vec3 at;
    std::vector<std::pair<uint32_t, Vec2>> inPattern;  // in each triangle it is of: where
};

// A place of a triangle in the pattern: by the areas of the three triangles it makes with the corners.
Vec2 inPatternOf(const Sheet& sheet,
                 uint32_t triangle,
                 Vec3 place) {
    const auto& [a, b, c] = sheet.triangles[triangle];
    const Vec3 pa = sheet.positions[a], pb = sheet.positions[b], pc = sheet.positions[c];
    const Vec3 normal = cross(pb - pa, pc - pa);
    const double whole = dot(normal, normal);
    const double ofA = dot(cross(pb - place, pc - place), normal) / whole;
    const double ofB = dot(cross(pc - place, pa - place), normal) / whole;
    const auto& corners = sheet.cornersInPattern[triangle];
    return corners[0] * ofA + corners[1] * ofB + corners[2] * (1.0 - ofA - ofB);
}

// The two places of a pair that are nearest to each other, each with where it is in the pattern of every triangle
// that has its particle, its side or is its triangle.
std::array<OnSheet, 2> placesOf(const Sheet& sheet,
                                const Named& pair) {
    const auto& [kind, surfaceA, surfaceB, particles] = pair;
    const auto has = [&](uint32_t triangle, uint32_t particle) {
        const auto& corners = sheet.triangles[triangle];
        return corners[0] == particle || corners[1] == particle || corners[2] == particle;
    };
    std::array<OnSheet, 2> made;
    if (kind == 2) {
        const uint32_t ofA = particles[0] / 3, ofB = particles[1];
        const auto& [a, b, c] = sheet.triangles[ofB];
        made[0].at = innerPointOf(sheet, ofA, particles[0] % 3);
        made[1].at = nearestOf(made[0].at, sheet.positions[a], sheet.positions[b], sheet.positions[c]);
        made[0].inPattern.emplace_back(ofA, inPatternOf(sheet, ofA, made[0].at));
        made[1].inPattern.emplace_back(ofB, inPatternOf(sheet, ofB, made[1].at));
        return made;
    }
    if (kind == 0) {
        made[0].at = sheet.positions[particles[0]];
        made[1].at = nearestOf(made[0].at, sheet.positions[particles[1]], sheet.positions[particles[2]], sheet.positions[particles[3]]);
    } else {
        const Vec3 u = sheet.positions[particles[1]] - sheet.positions[particles[0]];
        const Vec3 v = sheet.positions[particles[3]] - sheet.positions[particles[2]];
        const Vec3 w = sheet.positions[particles[0]] - sheet.positions[particles[2]];
        const double uu = dot(u, u), vv = dot(v, v), uv = dot(u, v);
        const double whole = uu * vv - uv * uv;
        made[0].at = sheet.positions[particles[0]] + u * ((uv * dot(v, w) - vv * dot(u, w)) / whole);
        made[1].at = sheet.positions[particles[2]] + v * ((uu * dot(v, w) - uv * dot(u, w)) / whole);
    }
    for (uint32_t t = 0; t < sheet.triangles.size(); ++t) {
        if (kind == 0 ? has(t, particles[0]) : has(t, particles[0]) && has(t, particles[1])) {
            made[0].inPattern.emplace_back(t, inPatternOf(sheet, t, made[0].at));
        }
        if (kind == 0 ? has(t, particles[1]) && has(t, particles[2]) && has(t, particles[3])
                      : has(t, particles[2]) && has(t, particles[3])) {
            made[1].inPattern.emplace_back(t, inPatternOf(sheet, t, made[1].at));
        }
    }
    return made;
}

// The sides of a sheet's triangles that no other triangle lies against in the pattern.
std::vector<std::array<Vec2, 2>> bordersOf(const Sheet& sheet) {
    std::map<std::array<uint32_t, 2>, std::vector<std::array<Vec2, 2>>> sides;
    for (uint32_t t = 0; t < sheet.triangles.size(); ++t) {
        for (int k = 0; k < 3; ++k) {
            uint32_t from = sheet.triangles[t][k], to = sheet.triangles[t][(k + 1) % 3];
            Vec2 at = sheet.cornersInPattern[t][k], atTo = sheet.cornersInPattern[t][(k + 1) % 3];
            if (from > to) {
                std::swap(from, to);
                std::swap(at, atTo);
            }
            sides[{from, to}].push_back({at, atTo});
        }
    }
    std::vector<std::array<Vec2, 2>> borders;
    for (const auto& [particles, places] : sides) {
        if (places.size() != 2 || places[0] != places[1]) {
            borders.insert(borders.end(), places.begin(), places.end());
        }
    }
    return borders;
}

// Whether the cloth lies open between the two of a pair of one sheet, by NearCloth::leastOfOpenCloth: from a place
// just inside one of the triangles of the one to a place just inside one of the other, the straight way in the
// pattern crosses no border, and the two are no nearer in space than 2/pi of that way.
bool liesOpen(const Sheet& sheet,
              const std::vector<std::array<Vec2, 2>>& borders,
              const Named& pair) {
    const std::array<OnSheet, 2> places = placesOf(sheet, pair);
    const auto justInside = [&](uint32_t triangle, Vec2 place) {
        const auto& corners = sheet.cornersInPattern[triangle];
        return place + ((corners[0] + corners[1] + corners[2]) * (1.0 / 3.0) - place) * 1e-6;
    };
    for (const auto& [triangleA, a] : places[0].inPattern) {
        for (const auto& [triangleB, b] : places[1].inPattern) {
            const Vec2 from = justInside(triangleA, a);
            const Vec2 to = justInside(triangleB, b);
            const bool crosses = std::ranges::any_of(borders, [&](const std::array<Vec2, 2>& border) {
                return cross(to - from, border[0] - from) * cross(to - from, border[1] - from) < 0.0 &&
                       cross(border[1] - border[0], from - border[0]) * cross(border[1] - border[0], to - border[0]) < 0.0;
            });
            if (!crosses && length(places[0].at - places[1].at) >= 2.0 / std::numbers::pi * length(a - b) * (1.0 - 1e-9)) {
                return true;
            }
        }
    }
    return false;
}

// Whether the two of a pair are cloth over cloth: the way from one to the other stands on both cloths, more than
// it runs along them. Nothing of the pattern is asked, and nothing of leastOfOpenCloth.
bool facesEachOther(const Sheet& sheet,
                    const Named& pair) {
    const std::array<OnSheet, 2> places = placesOf(sheet, pair);
    const Vec3 between = places[0].at - places[1].at;
    if (length(between) < 1e-9) {
        return true;
    }
    const auto standsOn = [&](const OnSheet& place) {
        return std::ranges::any_of(place.inPattern, [&](const std::pair<uint32_t, Vec2>& in) {
            const auto& [a, b, c] = sheet.triangles[in.first];
            const Vec3 normal = cross(sheet.positions[b] - sheet.positions[a], sheet.positions[c] - sheet.positions[a]);
            return std::abs(dot(normal, between)) > 0.8 * length(normal) * length(between);
        });
    };
    return standsOn(places[0]) && standsOn(places[1]);
}

struct Found {
    std::size_t pairs = 0;    // that the search found
    std::size_t leftOut = 0;  // that trying everything found and the search left out, each in open cloth
};

// The search finds no pair that trying everything does not find, and leaves out only pairs of one sheet between which
// the cloth lies open.
// A pair to protect by what it is of. Two sides of one sheet: the lower side first.
Named nameOf(const PairToProtect& pair) {
    std::array<uint32_t, 4> particles = pair.particles;
    if (pair.kind == PairToProtect::Kind::SideAndSide) {
        std::sort(particles.begin(), particles.begin() + 2);
        std::sort(particles.begin() + 2, particles.end());
        if (pair.surfaceA == pair.surfaceB && std::pair(particles[2], particles[3]) < std::pair(particles[0], particles[1])) {
            particles = {particles[2], particles[3], particles[0], particles[1]};
        }
    }
    return {static_cast<int>(pair.kind), pair.surfaceA, pair.surfaceB, particles};
}

// cm, between two sides where they are nearest: between the ends of both, or from an end of one to the other.
double betweenSides(Vec3 a0,
                    Vec3 a1,
                    Vec3 b0,
                    Vec3 b1) {
    double nearest = std::min({toSide(a0, b0, b1), toSide(a1, b0, b1), toSide(b0, a0, a1), toSide(b1, a0, a1)});
    // Where the two lines are nearest: across both. It counts where it is between the ends of both.
    const Vec3 alongA = a1 - a0, alongB = b1 - b0, across = cross(alongA, alongB);
    if (const double whole = dot(across, across); whole > 1e-12 * dot(alongA, alongA) * dot(alongB, alongB)) {
        const double ofA = dot(cross(b0 - a0, alongB), across) / whole, ofB = dot(cross(b0 - a0, alongA), across) / whole;
        if (ofA > 0.0 && ofA < 1.0 && ofB > 0.0 && ofB < 1.0) {
            nearest = std::min(nearest, std::abs(dot(b0 - a0, across)) / std::sqrt(whole));
        }
    }
    return nearest;
}

// Every particle with every triangle and every side with every side that share no particle, with no boxes and no tree,
// and no rule of what presses: how far apart each two are that are within what is seen.
std::map<Named, double> allToProtect(const std::vector<Sheet>& sheets,
                                     double beyondThickness) {
    std::map<Named, double> found;
    std::vector<std::vector<std::array<uint32_t, 2>>> sides(sheets.size());
    for (std::size_t s = 0; s < sheets.size(); ++s) {
        std::set<std::array<uint32_t, 2>> known;
        for (const auto& t : sheets[s].triangles) {
            for (int k = 0; k < 3; ++k) {
                known.insert({std::min(t[k], t[(k + 1) % 3]), std::max(t[k], t[(k + 1) % 3])});
            }
        }
        sides[s].assign(known.begin(), known.end());
    }
    for (uint32_t s = 0; s < sheets.size(); ++s) {
        for (uint32_t o = 0; o < sheets.size(); ++o) {
            const double seen = (sheets[s].thickness + sheets[o].thickness) / 2.0 + beyondThickness;
            for (uint32_t p = 0; p < sheets[s].positions.size(); ++p) {
                for (const auto& t : sheets[o].triangles) {
                    if (s == o && (t[0] == p || t[1] == p || t[2] == p)) {
                        continue;
                    }
                    const double apart =
                        toTriangle(sheets[s].positions[p], sheets[o].positions[t[0]], sheets[o].positions[t[1]], sheets[o].positions[t[2]]);
                    if (apart < seen) {
                        found[{0, s, o, {p, t[0], t[1], t[2]}}] = apart;
                    }
                }
            }
            for (std::size_t i = 0; o >= s && i < sides[s].size(); ++i) {
                for (std::size_t j = s == o ? i + 1 : 0; j < sides[o].size(); ++j) {
                    const auto [a0, a1] = sides[s][i];
                    const auto [b0, b1] = sides[o][j];
                    if (s == o && (a0 == b0 || a0 == b1 || a1 == b0 || a1 == b1)) {
                        continue;
                    }
                    const double apart =
                        betweenSides(sheets[s].positions[a0], sheets[s].positions[a1], sheets[o].positions[b0], sheets[o].positions[b1]);
                    if (apart < seen) {
                        found[{1, s, o, {a0, a1, b0, b1}}] = apart;
                    }
                }
            }
        }
    }
    return found;
}

// The pairs to protect of a search are all that trying everything gives, each once, with the same distance. A pair that
// is just as far as is seen may be in one and not in the other: that is rounding.
void expectAllToProtect(const std::vector<Sheet>& sheets,
                        double beyondThickness,
                        const NearCloth& search,
                        const char* what) {
    const std::map<Named, double> all = allToProtect(sheets, beyondThickness);
    std::map<Named, double> fast;
    std::size_t twice = 0, otherwise = 0, missed = 0, more = 0;
    const auto atTheRim = [&](const Named& pair, double apart) {
        const double seen = (sheets[std::get<1>(pair)].thickness + sheets[std::get<2>(pair)].thickness) / 2.0 + beyondThickness;
        return std::abs(apart - seen) < 1e-9;
    };
    for (const PairToProtect& pair : search.pairsToProtect()) {
        twice += fast.emplace(nameOf(pair), pair.distance).second ? 0 : 1;
    }
    for (const auto& [pair, apart] : all) {
        const auto same = fast.find(pair);
        missed += same == fast.end() && !atTheRim(pair, apart) ? 1 : 0;
        otherwise += same != fast.end() && std::abs(same->second - apart) > 1e-9 ? 1 : 0;
    }
    for (const auto& [pair, apart] : fast) {
        more += !all.contains(pair) && !atTheRim(pair, apart) ? 1 : 0;
    }
    INFO(what << ": to protect, the search finds " << fast.size() << ", trying everything finds " << all.size());
    EXPECT(missed == 0, "no pair to protect is missed");
    EXPECT(more == 0, "none is found that is none");
    EXPECT(twice == 0, "none is found twice");
    EXPECT(otherwise == 0, "each is as far apart as trying everything finds");
}

// Whether two sides are where their triangles are nearest to each other's place, or that place is straight over a triangle:
// not where another side or corner of a triangle is nearer. Nothing where that is too close to tell, or where an open edge
// lies across cloth, which presses wherever it is.
std::optional<bool> areNearest(const std::vector<Sheet>& sheets,
                               const NearPair& pair) {
    constexpr double rounding = 1e-7;
    const std::array<uint32_t, 2> surfaces{pair.surfaceA, pair.surfaceB};
    std::array<std::array<uint32_t, 2>, 2> sides{{{pair.particles[0], pair.particles[1]}, {pair.particles[2], pair.particles[3]}}};
    std::array<Vec3, 2> places;
    std::array<int, 2> trianglesOf{};
    for (std::size_t k = 0; k < 2; ++k) {
        const std::vector<Vec3>& positions = sheets[surfaces[k]].positions;
        places[k] = positions[sides[k][0]] * pair.shares[2 * k] + positions[sides[k][1]] * pair.shares[2 * k + 1];
    }
    const double apart = length(places[0] - places[1]);
    bool all = true;
    for (std::size_t k = 0; k < 2; ++k) {
        const Sheet& sheet = sheets[surfaces[k]];
        const Vec3 place = places[1 - k];
        for (const auto& t : sheet.triangles) {
            if (std::ranges::count(t, sides[k][0]) == 0 || std::ranges::count(t, sides[k][1]) == 0) {
                continue;
            }
            ++trianglesOf[k];
            if (surfaces[0] == surfaces[1] && (std::ranges::count(t, sides[1 - k][0]) > 0 || std::ranges::count(t, sides[1 - k][1]) > 0)) {
                continue;
            }
            const Vec3 a = sheet.positions[t[0]], b = sheet.positions[t[1]], c = sheet.positions[t[2]];
            const Vec3 normal = normalized(cross(b - a, c - a));
            const Vec3 to = place - nearestOf(place, a, b, c);
            const double besideTheFace = length(cross(normal, to));
            if (length(to) < apart - rounding && besideTheFace > rounding) {
                all = false;
            } else if (length(to) < apart && besideTheFace > 0.0) {
                return std::nullopt;
            }
        }
    }
    return (trianglesOf[0] == 1) == (trianglesOf[1] == 1) ? std::optional(all) : std::nullopt;
}

Found expectTheSame(const std::vector<Sheet>& sheets,
                    double beyondThickness,
                    const char* what) {
    NearCloth search;
    const std::set<Named> fast = searched(sheets, beyondThickness, search);
    const std::set<Named> all = inOrder(allPairs(sheets, beyondThickness));
    expectAllToProtect(sheets, beyondThickness, search, what);
    INFO(what << ": the search finds " << fast.size() << ", trying everything finds " << all.size());
    std::vector<Named> missed;
    std::ranges::set_difference(all, fast, std::back_inserter(missed));
    std::vector<Named> more;
    std::ranges::set_difference(fast, all, std::back_inserter(more));
    std::vector<std::vector<std::array<Vec2, 2>>> borders;
    for (const Sheet& each : sheets) {
        borders.push_back(bordersOf(each));
    }
    const auto inOpenCloth = [&](const Named& pair) {
        return std::get<1>(pair) == std::get<2>(pair) && liesOpen(sheets[std::get<1>(pair)], borders[std::get<1>(pair)], pair);
    };
    EXPECT(std::ranges::all_of(missed, inOpenCloth), "no pair is missed but in cloth that lies open");
    EXPECT(std::ranges::none_of(missed, [&](const Named& pair) { return facesEachOther(sheets[std::get<1>(pair)], pair); }),
           "and no pair that is missed is cloth over cloth");
    EXPECT(more.empty(), "no pair is found that is none");
    std::vector<OpenEdges> open;
    for (const Sheet& each : sheets) {
        open.push_back(openEdgesOf(each));
    }
    for (const NearPair& pair : search.pairs()) {
        if (pair.kind == NearPair::Kind::SideAndSide) {
            const std::optional<bool> nearest = areNearest(sheets, pair);
            EXPECT((!nearest || *nearest == pair.pressesApart),
                   "two sides press where no other side or corner of their triangles is nearer");
            continue;
        }
        const Sheet& ofB = sheets[pair.surfaceB];
        const std::size_t first = pair.particlesOfA();
        const Vec3 nearest = ofB.positions[pair.particles[first]] * pair.shares[first] +
                             ofB.positions[pair.particles[first + 1]] * pair.shares[first + 1] +
                             ofB.positions[pair.particles[first + 2]] * pair.shares[first + 2];
        EXPECT((pair.pressesApart == !onOpenEdgeOf(ofB, open[pair.surfaceB], pair.featureB, nearest)),
               "a particle or an inner point presses, but not on an open edge");
    }
    EXPECT(!all.empty(), "the case has pairs");
    return {fast.size(), missed.size()};
}

const auto flatAt = [](double height) { return [=](double x, double y) { return Vec3{x, height, y}; }; };

}  // namespace

TEST_CASE("The search for cloth near cloth finds what trying everything finds",
          "[cloth][near]") {
    SECTION("two sheets on each other, particle over particle and side along side") {
        expectTheSame({sheet(6, 6, 2.0, flatAt(0.0)), sheet(6, 6, 2.0, flatAt(0.1))}, 0.5, "aligned");
    }
    SECTION("two sheets on each other, moved and turned against each other") {
        for (uint32_t seed = 1; seed <= 20; ++seed) {
            std::vector<Sheet> sheets{sheet(7, 5, 1.7, flatAt(0.0)), sheet(5, 8, 1.3, [](double x, double y) {
                                          return Vec3{0.4 + x * 0.9 - y * 0.3, 0.12, 0.7 + x * 0.3 + y * 0.9};
                                      })};
            shake(sheets[0], 0.05, seed);
            shake(sheets[1], 0.05, seed + 100);
            expectTheSame(sheets, 0.5, "turned");
        }
    }
    SECTION("a sheet folded over itself") {
        for (uint32_t seed = 1; seed <= 20; ++seed) {
            std::vector<Sheet> sheets{
                sheet(12, 5, 1.0, [](double x, double y) { return x < 6.0 ? Vec3{x, 0.0, y} : Vec3{12.0 - x, 0.15, y}; })};
            shake(sheets[0], 0.03, seed);
            expectTheSame(sheets, 0.5, "folded");
        }
    }
    SECTION("fine thick cloth, where the triangles beside a particle are within its thickness") {
        Sheet thick = sheet(8, 8, 0.4, flatAt(0.0));
        thick.thickness = 1.0;
        shake(thick, 0.05, 3);
        expectTheSame({thick}, 0.5, "thick");
    }
    SECTION("fine thick cloth, crumpled more and more: parts of it lie open, parts nearly, parts not") {
        std::size_t leftOut = 0;
        std::size_t found = 0;
        for (const double by : {0.04, 0.08, 0.12, 0.16, 0.2, 0.3}) {
            for (uint32_t seed = 1; seed <= 12; ++seed) {
                Sheet thick = sheet(12, 12, 0.4, flatAt(0.0));
                thick.thickness = 1.0;
                shake(thick, by, seed);
                const Found here = expectTheSame({thick}, 0.5, "crumpled");
                leftOut += here.leftOut;
                found += here.pairs;
            }
        }
        EXPECT((leftOut > 0 && found > 0), "some of it is left out and some is found");
    }
    SECTION("a thick fabric on a thin one, five in a pile, and one far away") {
        std::vector<Sheet> sheets;
        for (int i = 0; i < 5; ++i) {
            sheets.push_back(sheet(5, 5, 2.0, [=](double x, double y) { return Vec3{x + 0.3 * i, 0.2 * i, y + 0.2 * (i % 2)}; }));
            sheets.back().thickness = i % 2 ? 0.3 : 0.02;
            shake(sheets.back(), 0.02, 7 + i);
        }
        sheets.push_back(sheet(5, 5, 2.0, flatAt(40.0)));
        expectTheSame(sheets, 0.5, "pile");
    }
    SECTION("a panel with a cut in it, one side of the cut over the other") {
        // The particles along the middle, but for both ends, are there twice: once for each side of the cut.
        for (uint32_t seed = 1; seed <= 5; ++seed) {
            Sheet cut = sheet(10, 8, 0.5, flatAt(0.0));
            cut.thickness = 0.2;
            std::map<uint32_t, uint32_t> ofTheRightSide;
            for (int j = 2; j <= 6; ++j) {
                const auto atTheCut = static_cast<uint32_t>(j * 11 + 5);
                ofTheRightSide[atTheCut] = static_cast<uint32_t>(cut.positions.size());
                cut.positions.push_back(cut.positions[atTheCut]);
            }
            for (std::size_t t = 0; t < cut.triangles.size(); ++t) {
                if (cut.cornersInPattern[t][0].x + cut.cornersInPattern[t][1].x + cut.cornersInPattern[t][2].x > 3.0 * 2.5) {
                    for (uint32_t& corner : cut.triangles[t]) {
                        corner = ofTheRightSide.contains(corner) ? ofTheRightSide[corner] : corner;
                    }
                }
            }
            // The right side slides 0.6 cm over the left one, most in the middle of the cut.
            for (std::size_t p = 0; p < cut.positions.size(); ++p) {
                Vec3& at = cut.positions[p];
                const bool ofTheRight = p >= 99 || at.x > 2.5;
                const double open = std::max(0.0, 1.0 - std::abs(at.z - 2.0) / 1.5);
                if (ofTheRight && at.x < 3.6) {
                    at = at + Vec3{-0.6, 0.2, 0.0} * open;
                }
            }
            shake(cut, 0.01, seed);
            const Found found = expectTheSame({cut}, 0.5, "cut");
            EXPECT((found.pairs > 0), "the two sides of the cut are found over each other");
        }
    }
    SECTION("a panel with a tuck sewn shut: a strip of its pattern is not in the cloth") {
        // The right half is 2 cm farther to the right in the pattern than on the cloth.
        Sheet tucked = sheet(12, 6, 0.4, flatAt(0.0));
        tucked.thickness = 0.5;
        for (auto& corners : tucked.cornersInPattern) {
            if (corners[0].x + corners[1].x + corners[2].x > 3.0 * 2.4) {
                for (Vec2& corner : corners) {
                    corner.x += 2.0;
                }
            }
        }
        const Found found = expectTheSame({tucked}, 0.5, "tucked");
        EXPECT((found.pairs > 0), "the cloth of the two sides of the tuck is found beside each other");
        EXPECT((found.leftOut > 0), "and the open cloth of each side is left out");
    }
    SECTION("a strip bent round in its plane until its ends lie beside each other") {
        for (uint32_t seed = 1; seed <= 5; ++seed) {
            Sheet strip = sheet(60, 2, 0.5, [](double x, double y) {
                const double turned = x / 30.0 * 2.0 * std::numbers::pi * 0.985;
                const double radius = 30.0 / (2.0 * std::numbers::pi) + y;
                return Vec3{radius * std::cos(turned), 0.0, radius * std::sin(turned)};
            });
            shake(strip, 0.01, seed);
            const Found found = expectTheSame({strip}, 0.5, "bent in its plane");
            EXPECT((found.pairs > 0), "its two ends are found beside each other");
        }
    }
    SECTION("a tube: a panel sewn to itself along two of its edges") {
        // 24 squares round and 6 along; the last column's particles are the first column's, and are themselves of no
        // triangle: they are put far away.
        Sheet tube = sheet(24, 6, 0.5, [](double x, double y) {
            const double turned = x / 12.0 * 2.0 * std::numbers::pi;
            return Vec3{12.0 / (2.0 * std::numbers::pi) * std::cos(turned), y, 12.0 / (2.0 * std::numbers::pi) * std::sin(turned)};
        });
        tube.thickness = 0.4;
        for (auto& corners : tube.triangles) {
            for (uint32_t& corner : corners) {
                corner = corner % 25 == 24 ? corner - 24 : corner;
            }
        }
        shake(tube, 0.01, 4);
        for (std::size_t p = 24; p < tube.positions.size(); p += 25) {
            tube.positions[p].y += 1000.0;
        }
        const Found found = expectTheSame({tube}, 0.5, "tube");
        EXPECT((found.pairs > 0), "the cloth of the two sides of the seam is found beside each other");
    }
    SECTION("a strip rolled up, its turns nearer and nearer to each other") {
        for (const double between : {1.0, 0.5, 0.3, 0.22}) {
            const double grows = between / (2.0 * std::numbers::pi);
            Sheet rolled = sheet(160, 3, 0.25, [=](double x, double y) {
                const double turned = std::sqrt(2.0 * x / grows + (1.0 / grows) * (1.0 / grows));
                return Vec3{grows * turned * std::cos(turned), y, grows * turned * std::sin(turned)};
            });
            rolled.thickness = 0.2;
            shake(rolled, 0.005, 2);
            const Found found = expectTheSame({rolled}, 0.5, "rolled up");
            EXPECT((found.pairs > 1000), "each turn is found against the next");
        }
    }
    SECTION("a cylinder that is nearly closed: its two edges come near each other") {
        // Open by 1 cm the edges do not see each other: what is found then is the bent cloth's own neighbours.
        std::size_t ofNeighbours = 0;
        for (const double open : {1.0, 0.3, 0.05}) {
            Sheet round = sheet(48, 6, 0.25, [=](double x, double y) {
                const double turned = x / (12.0 + open) * 2.0 * std::numbers::pi;
                const double radius = (12.0 + open) / (2.0 * std::numbers::pi);
                return Vec3{radius * std::cos(turned), y, radius * std::sin(turned)};
            });
            round.thickness = 0.2;
            shake(round, 0.005, 3);
            const Found found = expectTheSame({round}, 0.5, "nearly closed");
            if (open > 0.7) {
                ofNeighbours = found.pairs;
            } else {
                EXPECT((found.pairs > ofNeighbours + 50), "the two edges are found beside each other");
            }
        }
    }
    SECTION("a panel cut as a U, one leg laid over the other") {
        // 12 by 12 squares without those of columns 4 to 7 above row 2; the particles that are left alone are far away.
        Sheet legs = sheet(12, 12, 0.5, flatAt(0.0));
        legs.thickness = 0.2;
        for (std::size_t t = legs.triangles.size(); t-- > 0;) {
            const auto& [a, b, c] = legs.cornersInPattern[t];
            const Vec2 middle = (a + b + c) * (1.0 / 3.0);
            if (middle.x > 2.0 && middle.x < 4.0 && middle.y > 1.5) {
                legs.triangles.erase(legs.triangles.begin() + static_cast<std::ptrdiff_t>(t));
                legs.cornersInPattern.erase(legs.cornersInPattern.begin() + static_cast<std::ptrdiff_t>(t));
            }
        }
        for (Vec3& at : legs.positions) {
            if (at.x > 2.0 && at.x < 4.0 && at.z > 1.5) {
                at.y += 1000.0;
            } else if (at.x >= 4.0 && at.z > 1.5) {
                // The right leg swings over the left one, the more the farther up the leg.
                const double share = (at.z - 1.5) / 4.5;
                at = at + Vec3{-3.0 * share, 0.2 * std::min(1.0, 4.0 * share), 0.0};
            }
        }
        shake(legs, 0.005, 4);
        const Found found = expectTheSame({legs}, 0.5, "U");
        EXPECT((found.pairs > 100), "the legs are found over each other");
    }
    SECTION("a hem folded back tightly") {
        for (const double thickness : {0.05, 0.1, 0.3}) {
            // 1 cm of the strip is turned back round half a circle, and lies a thickness over the rest.
            const double radius = thickness / 2.0, round = std::numbers::pi * radius;
            Sheet hem = sheet(8, 24, 0.25, [=](double x, double y) {
                if (y < 4.0) {
                    return Vec3{x, 0.0, y};
                }
                if (y < 4.0 + round) {
                    const double turned = (y - 4.0) / radius;
                    return Vec3{x, radius * (1.0 - std::cos(turned)), 4.0 + radius * std::sin(turned)};
                }
                return Vec3{x, thickness, 4.0 - (y - 4.0 - round)};
            });
            hem.thickness = thickness;
            shake(hem, 0.003, 5);
            const Found found = expectTheSame({hem}, 0.5, "hem");
            EXPECT((found.pairs > 200), "the hem is found on the cloth under it");
        }
    }
    SECTION("flat cloth that goes over into a fold") {
        for (uint32_t seed = 1; seed <= 5; ++seed) {
            // Flat for 10 cm, round half a circle of 3 mm, and back over itself, coming down from 6 mm to 2 mm.
            Sheet folding = sheet(60, 5, 0.4, [](double x, double y) {
                constexpr double radius = 0.3;
                const double round = std::numbers::pi * radius;
                if (x < 10.0) {
                    return Vec3{x, 0.0, y};
                }
                if (x < 10.0 + round) {
                    const double turned = (x - 10.0) / radius;
                    return Vec3{10.0 + radius * std::sin(turned), radius * (1.0 - std::cos(turned)), y};
                }
                const double back = x - 10.0 - round;
                return Vec3{10.0 - back, 0.6 - 0.4 * back / (14.0 - round), y};
            });
            folding.thickness = 0.6;
            shake(folding, 0.005, seed);
            const Found found = expectTheSame({folding}, 0.5, "flat into a fold");
            EXPECT((found.pairs > 500), "the cloth that comes back is found over the flat cloth");
            EXPECT((found.leftOut > 0), "and the flat cloth's own neighbours are left out");
        }
    }
    SECTION("sheets that cross") {
        for (uint32_t seed = 1; seed <= 10; ++seed) {
            std::vector<Sheet> sheets{sheet(6, 6, 1.5, flatAt(0.0)),
                                      sheet(6, 6, 1.5, [](double x, double y) { return Vec3{x, (x - 4.3) * 0.5, y + 0.3}; })};
            shake(sheets[0], 0.04, seed);
            expectTheSame(sheets, 0.5, "crossing");
        }
    }
}

TEST_CASE("What may not go through each other is a pair where nothing presses too",
          "[cloth][near]") {
    const auto triangleAt = [](double height, double aside) {
        return Sheet{.positions = {{aside, height, 0}, {aside + 2, height, 0}, {aside, height, 2}},
                     .triangles = {{0, 1, 2}},
                     .cornersInPattern = {{Vec2{0, 0}, Vec2{2, 0}, Vec2{0, 2}}}};
    };
    const auto count = [](const NearCloth& search, PairToProtect::Kind kind) {
        return std::ranges::count(search.pairsToProtect(), kind, &PairToProtect::kind);
    };
    SECTION("two triangles over each other: all their sides run the same way or are nearest at an end") {
        const std::vector<Sheet> sheets{triangleAt(0.0, 0.0), triangleAt(0.3, 0.0)};
        NearCloth search;
        const std::vector<ClothSurface> surfaces = surfacesOf(sheets);
        search.find(surfaces, 0.5);
        EXPECT((std::ranges::none_of(search.pairs(), [](const NearPair& pair) { return pair.kind == NearPair::Kind::SideAndSide; })),
               "no two sides press on each other");
        EXPECT((count(search, PairToProtect::Kind::SideAndSide) == 9), "but each side is kept from each side of the other");
        EXPECT((count(search, PairToProtect::Kind::ParticleAndTriangle) == 6), "and each particle from the other triangle");
        EXPECT(
            (std::ranges::all_of(search.pairsToProtect(), [](const PairToProtect& pair) { return std::abs(pair.distance - 0.3) < 1e-12; })),
            "each as far as the triangles are apart");
        expectAllToProtect(sheets, 0.5, search, "over each other");
    }
    SECTION("a triangle beside another, at the height of it: the pairs are of its open edges") {
        const std::vector<Sheet> sheets{triangleAt(0.0, 0.0), triangleAt(0.0, 2.2)};
        NearCloth search;
        const std::vector<ClothSurface> surfaces = surfacesOf(sheets);
        search.find(surfaces, 0.5);
        EXPECT((std::ranges::none_of(search.pairs(), [](const NearPair& pair) { return pair.pressesApart; })), "nothing presses");
        EXPECT(!search.pairsToProtect().empty(), "but they are kept from each other");
        expectAllToProtect(sheets, 0.5, search, "beside each other");
    }
    SECTION("the end of a side over the middle of a side") {
        std::vector<Sheet> sheets{triangleAt(0.0, 0.0), triangleAt(0.2, 0.0)};
        sheets[1].positions = {{1, 0.2, -3}, {1, 0.2, 0}, {4, 0.9, -3}};  // its second corner is over the first side of the other
        NearCloth search;
        const std::vector<ClothSurface> surfaces = surfacesOf(sheets);
        search.find(surfaces, 0.5);
        expectAllToProtect(sheets, 0.5, search, "end over a side");
        EXPECT((count(search, PairToProtect::Kind::SideAndSide) >= 2),
               "the two sides that end there are each a pair with the side under them");
    }
}

TEST_CASE("Cloth that is far from all cloth has no pair",
          "[cloth][near]") {
    NearCloth search;
    // Shaken so much that they do not lie open: each is looked at.
    std::vector<Sheet> sheets{sheet(10, 10, 2.0, flatAt(0.0)), sheet(10, 10, 2.0, flatAt(30.0))};
    shake(sheets[0], 0.8, 5);
    sheets[1].positions = sheets[0].positions;
    for (Vec3& each : sheets[1].positions) {
        each.y += 30.0;
    }
    search.find(surfacesOf(sheets), 0.5);
    const std::size_t ofBoth = search.measured();
    search.find(surfacesOf({sheets[0]}), 0.5);
    EXPECT((search.measured() > 0), "a crumpled sheet is measured against itself");
    EXPECT((ofBoth == 2 * search.measured()), "and none of one sheet is measured with any of the other: the boxes hold them apart");
}

TEST_CASE("Cloth that is on its way to cloth is a pair before it arrives",
          "[cloth][near]") {
    NearCloth search;
    const std::vector<Sheet> sheets{sheet(4, 4, 2.0, flatAt(0.0)), sheet(4, 4, 2.0, flatAt(3.0))};
    std::vector<ClothSurface> surfaces = surfacesOf(sheets);
    search.find(surfaces, 0.5);
    EXPECT((search.pairs().empty()), "3 cm apart, they are no pair while they stay");
    const std::vector<Vec3> down(sheets[1].positions.size(), Vec3{0, -2.5, 0});
    surfaces[1].movesUntilNextSearch = down;
    search.find(surfaces, 0.5);
    EXPECT((!search.pairs().empty()), "the upper one comes down 2.5 cm: they are pairs");
    EXPECT((search.pairs().front().distance > 2.9), "with the distance they have now");
    surfaces[0].movesUntilNextSearch = down;
    search.find(surfaces, 0.5);
    EXPECT((search.pairs().empty()), "both go down alike: no pair");
    const std::vector<float> pressed(sheets[0].positions.size(), 1.0F);
    surfaces[0].pressedOn = pressed;
    search.find(surfaces, 0.5);
    EXPECT((!search.pairs().empty()), "something presses on the lower one, which may stop it: pairs again");
    const std::vector<Vec3> along(sheets[1].positions.size(), Vec3{2.5, 0, 0});
    surfaces[0].pressedOn = {};
    surfaces[0].movesUntilNextSearch = {};
    surfaces[1].movesUntilNextSearch = along;
    search.find(surfaces, 0.5);
    EXPECT((search.pairs().empty()), "what passes 3 cm above is no pair");
}

TEST_CASE("Cloth that lies open is not looked at",
          "[cloth][near]") {
    // Fine and thick: every particle is within the thickness of the triangles beside it.
    Sheet thick = sheet(30, 30, 0.4, [](double x, double y) { return Vec3{x, 0.02 * x * x, y}; });
    thick.thickness = 1.0;
    NearCloth search;
    search.find(surfacesOf({thick}), 0.5);
    EXPECT(search.pairs().empty(), "no pair is found in a sheet that is bent a little");
    EXPECT((search.measured() == 0 && search.trianglesMet() == 0), "and nothing is measured");
    EXPECT((search.trianglesInOpenCloth() == thick.triangles.size()), "all of it lies open");
    const Found found = expectTheSame({thick}, 0.5, "open");
    EXPECT((found.leftOut > 1000), "trying everything finds the pairs of neighbours, and each is of open cloth");

    // The same sheet rolled up, 2 cm between its turns: the turns are found against each other.
    Sheet rolled = sheet(60, 6, 0.5, [](double x, double y) {
        const double turned = std::sqrt(2.0 * x / 0.32 + 9.0);
        return Vec3{0.32 * turned * std::cos(turned), y, 0.32 * turned * std::sin(turned)};
    });
    rolled.thickness = 1.6;
    search.find(surfacesOf({rolled}), 0.5);
    EXPECT((search.trianglesInOpenCloth() > 0 && search.trianglesInOpenCloth() < rolled.triangles.size()),
           "a rolled sheet lies open in parts");
    EXPECT((expectTheSame({rolled}, 0.5, "rolled").pairs > 0), "and one turn is found against the next");
}

TEST_CASE("The search tells how near, which way and how much of each particle",
          "[cloth][near]") {
    NearCloth search;
    std::vector<Sheet> sheets{sheet(1, 1, 2.0, flatAt(0.0)),
                              sheet(1, 1, 2.0, [](double x, double y) { return Vec3{x + 0.5, 0.25, y + 0.25}; })};
    sheets[1].thickness = 0.3;
    search.find(surfacesOf(sheets), 0.5);
    bool seen = false;
    for (const NearPair& pair : search.pairs()) {
        EXPECT_NEAR(pair.thickness, 0.2, "half of each fabric's thickness");
        const bool ofSides = pair.kind == NearPair::Kind::SideAndSide;
        const auto sharesFrom = [&](std::size_t from, std::size_t count) {
            return std::accumulate(pair.shares.begin() + from, pair.shares.begin() + from + count, 0.0);
        };
        EXPECT_NEAR(sharesFrom(0, pair.particlesOfA()), 1.0, "the shares of A's particles add up to 1");
        EXPECT_NEAR(sharesFrom(pair.particlesOfA(), pair.particlesOfB()), 1.0, "and those of B's");
        if (pair.kind == NearPair::Kind::PointAndTriangle) {
            continue;  // an inner point is no particle
        }
        EXPECT((search.roomOfParticles(pair.surfaceA)[pair.particles[0]] <= static_cast<float>(pair.distance - pair.thickness) + 1e-6F),
               "a particle's room is that of its nearest pair");
        // The upper sheet's first corner is over (0.5, 0.25) of the lower one's first triangle (0,0) (2,0) (2,2).
        if (!ofSides && pair.surfaceA == 1 && pair.particles[0] == 0 && pair.featureB == 0) {
            seen = true;
            EXPECT_NEAR(pair.distance, 0.25, "it is 0.25 cm over the lower sheet");
            EXPECT_NEAR(pair.fromBToA.y, 1.0, "straight above it");
            EXPECT_NEAR(pair.shares[1], 0.75, "nearest to the triangle's first corner");
            EXPECT_NEAR(pair.shares[3], 0.125, "and least of its last");
        }
    }
    EXPECT(seen, "the corner over the lower triangle is found, with how much of each of its corners is under it");
}

TEST_CASE("A side is as far from a side across from its own end as their two places are",
          "[cloth][near]") {
    // Two triangles that have one particle together, each shape by chance. A side from that particle touches the face of the
    // other triangle there, wherever the rest of it goes: that it does says nothing of how near the side across is.
    const std::vector<std::array<uint32_t, 3>> triangles{{0, 1, 2}, {0, 3, 4}};
    const std::vector<std::array<Vec2, 3>> inPattern{{Vec2{0, 0}, Vec2{1, 0}, Vec2{1, 1}}, {Vec2{0, 0}, Vec2{-1, 0}, Vec2{-1, -1}}};
    const double thickness = 0.1;
    std::mt19937 chance(1);
    std::uniform_real_distribution<double> within(-0.6, 0.6);
    int sides = 0;
    for (int shape = 0; shape < 500; ++shape) {
        std::vector<Vec3> positions(5);
        for (std::size_t k = 1; k < positions.size(); ++k) {
            positions[k] = {within(chance), within(chance), within(chance)};
        }
        NearCloth near;
        near.find(std::vector<ClothSurface>{{positions, triangles, {}, {&thickness, 1}, inPattern}}, 0.5);
        for (const NearPair& pair : near.pairs()) {
            if (pair.kind != NearPair::Kind::SideAndSide || std::ranges::count(std::span(pair.particles).first(4), 0U) == 0) {
                continue;
            }
            const auto placeOf = [&](std::size_t first) {
                return positions[pair.particles[first]] * pair.shares[first] +
                       positions[pair.particles[first + 1]] * pair.shares[first + 1];
            };
            const bool aHasTheEnd = pair.particles[0] == 0 || pair.particles[1] == 0;
            const Vec3 across = placeOf(aHasTheEnd ? 2 : 0);
            // The side across may itself stand over the face that the side from the end is an edge of.
            const uint32_t itsTriangle = pair.particles[aHasTheEnd ? 0 : 2] + pair.particles[aHasTheEnd ? 1 : 3] > 2 ? 1 : 0;
            const auto& [a, b, c] = triangles[itsTriangle];
            const double toFace = toTriangle(across, positions[a], positions[b], positions[c]);
            CAPTURE(shape, pair.distance, toFace);
            CHECK(std::min(std::abs(pair.distance - length(placeOf(0) - placeOf(2))), std::abs(pair.distance - toFace)) < 1e-9);
            ++sides;
        }
    }
    CHECK(sides > 20);
}

TEST_CASE("The search gives the same pairs in the same order each time",
          "[cloth][near]") {
    std::vector<Sheet> sheets{sheet(9, 9, 1.0, flatAt(0.0)), sheet(9, 9, 1.0, flatAt(0.12))};
    shake(sheets[1], 0.05, 11);
    NearCloth one;
    NearCloth other;
    one.find(surfacesOf(sheets), 0.5);
    other.find(surfacesOf(sheets), 0.5);
    other.find(surfacesOf(sheets), 0.5);
    REQUIRE(one.pairs().size() == other.pairs().size());
    bool same = true;
    for (std::size_t i = 0; i < one.pairs().size(); ++i) {
        same = same && one.pairs()[i].particles == other.pairs()[i].particles && one.pairs()[i].distance == other.pairs()[i].distance;
    }
    EXPECT(same, "a search and one that searched before agree, pair by pair");
}
