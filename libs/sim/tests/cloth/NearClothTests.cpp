#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <random>
#include <set>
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
    std::vector<Vec2> middlesInPattern;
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
            made.triangles.push_back({at(i, j), at(i + 1, j), at(i + 1, j + 1)});
            made.middlesInPattern.push_back(Vec2{i + 2.0 / 3.0, j + 1.0 / 3.0} * size);
            made.triangles.push_back({at(i, j), at(i + 1, j + 1), at(i, j + 1)});
            made.middlesInPattern.push_back(Vec2{i + 1.0 / 3.0, j + 2.0 / 3.0} * size);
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
        made.push_back({each.positions, each.triangles, {}, {&each.thickness, 1}, each.middlesInPattern});
    }
    return made;
}

// A pair by what it is of: its kind, its surfaces and its particles, the two of a side in order.
using Named = std::tuple<int, uint32_t, uint32_t, std::array<uint32_t, 4>>;
Named nameOf(const NearPair& pair) {
    std::array<uint32_t, 4> particles = pair.particles;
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

// Every particle with every triangle and every side with every side, with no boxes and no tree. Two sides are a pair
// where they are nearest between the ends of both; the least of their energy along both is found by its two equations.
std::set<Named> allPairs(const std::vector<Sheet>& sheets,
                         double beyondThickness) {
    std::set<Named> found;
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
                    if (toTriangle(sheets[s].positions[p], sheets[o].positions[t[0]], sheets[o].positions[t[1]], sheets[o].positions[t[2]]) <
                        seen) {
                        found.insert({0, s, o, {p, t[0], t[1], t[2]}});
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
                    if (first > 0.0 && first < 1.0 && second > 0.0 && second < 1.0 && length(w + u * first - v * second) < seen) {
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
        if (pair.kind == NearPair::Kind::SideAndSide &&
            std::pair{pair.surfaceA, std::min(pair.particles[0], pair.particles[1])} >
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

void expectTheSame(const std::vector<Sheet>& sheets,
                   double beyondThickness,
                   const char* what) {
    NearCloth search;
    const std::set<Named> fast = searched(sheets, beyondThickness, search);
    const std::set<Named> all = inOrder(allPairs(sheets, beyondThickness));
    INFO(what << ": the search finds " << fast.size() << ", trying everything finds " << all.size());
    std::vector<Named> missed;
    std::ranges::set_difference(all, fast, std::back_inserter(missed));
    std::vector<Named> more;
    std::ranges::set_difference(fast, all, std::back_inserter(more));
    EXPECT(missed.empty(), "no pair is missed");
    EXPECT(more.empty(), "no pair is found that is none");
    EXPECT(!all.empty(), "the case has pairs");
}

const auto flatAt = [](double height) { return [=](double x, double y) { return Vec3{x, height, y}; }; };

}  // namespace

TEST_CASE("The search for cloth near cloth finds what trying everything finds", "[cloth][near]") {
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
            std::vector<Sheet> sheets{sheet(12, 5, 1.0, [](double x, double y) {
                return x < 6.0 ? Vec3{x, 0.0, y} : Vec3{12.0 - x, 0.15, y};
            })};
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
    SECTION("sheets that cross") {
        for (uint32_t seed = 1; seed <= 10; ++seed) {
            std::vector<Sheet> sheets{sheet(6, 6, 1.5, flatAt(0.0)), sheet(6, 6, 1.5, [](double x, double y) {
                                          return Vec3{x, (x - 4.3) * 0.5, y + 0.3};
                                      })};
            shake(sheets[0], 0.04, seed);
            expectTheSame(sheets, 0.5, "crossing");
        }
    }
}

TEST_CASE("Cloth that is far from all cloth has no pair", "[cloth][near]") {
    NearCloth search;
    const std::vector<Sheet> sheets{sheet(10, 10, 2.0, flatAt(0.0)), sheet(10, 10, 2.0, flatAt(30.0))};
    search.find(surfacesOf(sheets), 0.5);
    EXPECT(search.pairs().empty(), "none is found");
    const std::size_t ofBoth = search.measured();
    search.find(surfacesOf({sheets[0]}), 0.5);
    EXPECT((ofBoth == 2 * search.measured()), "and none of one sheet is measured with any of the other: the boxes hold them apart");
}

TEST_CASE("The search tells how near, which way and how much of each particle", "[cloth][near]") {
    NearCloth search;
    std::vector<Sheet> sheets{sheet(1, 1, 2.0, flatAt(0.0)), sheet(1, 1, 2.0, [](double x, double y) {
                                  return Vec3{x + 0.5, 0.25, y + 0.25};
                              })};
    sheets[1].thickness = 0.3;
    search.find(surfacesOf(sheets), 0.5);
    bool seen = false;
    for (const NearPair& pair : search.pairs()) {
        EXPECT_NEAR(pair.thickness, 0.2, "half of each fabric's thickness");
        const bool ofSides = pair.kind == NearPair::Kind::SideAndSide;
        EXPECT_NEAR(pair.shares[0] + (ofSides ? pair.shares[1] : 0.0), 1.0, "the shares of A's particles add up to 1");
        EXPECT_NEAR(pair.shares[ofSides ? 2 : 1] + pair.shares[ofSides ? 3 : 2] + (ofSides ? 0.0 : pair.shares[3]), 1.0, "and those of B's");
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

TEST_CASE("The search gives the same pairs in the same order each time", "[cloth][near]") {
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
