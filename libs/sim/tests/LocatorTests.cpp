#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "Locator.h"
#include "Expect.h"

using namespace twintailor;
using namespace twintailor::sim;

namespace {

// Two triangles that cover a square of 10 cm.
PanelMesh square() {
    PanelMesh mesh;
    mesh.points = {{0, 0}, {10, 0}, {10, 10}, {0, 10}};
    mesh.triangles = {{0, 1, 2}, {0, 2, 3}};
    return mesh;
}

// Where the mesh's flat points are in space: a slope.
std::vector<Vec3> sloped(const PanelMesh& mesh) {
    std::vector<Vec3> at;
    for (const Vec2& point : mesh.points) {
        at.push_back({point.x, point.y, 2.0 * point.x + point.y});
    }
    return at;
}

}  // namespace

TEST_CASE("a spot on a mesh is found in the triangle it lies in, and takes a share of each corner's value") {
    const PanelMesh mesh = square();
    const std::vector<Vec3> at = sloped(mesh);
    const Locator locator(mesh);
    for (const Vec2 spot : {Vec2{7, 2}, Vec2{2, 7}, Vec2{0, 0}, Vec2{10, 5}}) {
        const Locator::Found found = locator.find(spot);
        EXPECT(found.inside, "it is in the mesh");
        EXPECT((length(found.blend(at.data()) - Vec3{spot.x, spot.y, 2.0 * spot.x + spot.y}) < 1e-9),
               "and its value is between those of the corners");
    }
}

TEST_CASE("a spot on a mesh's own point has exactly that point's value") {
    PanelMesh mesh;
    mesh.points = {{0.1, 0.7}, {10.3, 0.9}, {9.7, 10.1}, {0.3, 9.9}, {5.3, 4.7}};
    mesh.triangles = {{0, 1, 4}, {1, 2, 4}, {2, 3, 4}, {3, 0, 4}};
    const std::vector<Vec3> at{{0.1, 100.3, 7.7}, {10.7, 99.1, 3.3}, {9.1, 110.9, 1.7}, {0.9, 109.3, 5.9}, {5.1, 104.9, 9.3}};
    const Locator locator(mesh);
    for (std::size_t i = 0; i < mesh.points.size(); ++i) {
        const Locator::Found found = locator.find(mesh.points[i]);
        EXPECT((std::ranges::count(found.weight, 1.0) == 1 && std::ranges::count(found.weight, 0.0) == 2),
               "no other point has a share, however small");
        EXPECT((found.blend(at.data()) == at[i]), "so the value is the same, not only near it");
    }
}

TEST_CASE("a spot off the mesh goes by the nearest triangle, carried on beyond its side") {
    const PanelMesh mesh = square();
    const std::vector<Vec3> at = sloped(mesh);
    const Locator::Found found = Locator(mesh).find({12, 3});
    EXPECT(!found.inside, "it is not in the mesh");
    EXPECT((length(found.blend(at.data()) - Vec3{12, 3, 27}) < 1e-9), "the slope goes on");
}

TEST_CASE("cloth beyond an outline goes on as it comes to it: a fold that runs to the hem runs on past it") {
    PanelMesh mesh;
    std::vector<Vec3> at;
    const auto fold = [](double x) { return std::sin(x); };
    for (uint32_t row = 0; row <= 10; ++row) {
        for (uint32_t column = 0; column <= 20; ++column) {
            const Vec2 flat{column * 0.5, row * 0.5};
            mesh.points.push_back(flat);
            at.push_back({flat.x, flat.y, fold(flat.x) * (5.0 - flat.y)});
            if (row == 10 || column == 20) {
                continue;
            }
            const uint32_t a = row * 21 + column;
            mesh.triangles.push_back({a, a + 1, a + 22});
            mesh.triangles.push_back({a, a + 22, a + 21});
        }
    }
    const Locator locator(mesh);
    double off = 0.0;
    for (double x = 0.25; x < 10.0; x += 0.25) {
        const Vec2 spot{x, -3.0};
        off = std::max(off, length(locator.beyond(locator.find(spot), spot).blend(at.data()) - Vec3{x, -3.0, fold(x) * 8.0}));
    }
    EXPECT((off < 0.4), "3 cm below the hem the folds are as deep as they have grown to by there");
}

TEST_CASE("in a mesh with no cloth no spot is found") {
    const PanelMesh none;
    EXPECT(!Locator(none).find({1, 1}).inside, "there is nothing to lie in");
}

TEST_CASE("where a folded mesh lies in layers, the highest one over a spot is found") {
    PanelMesh mesh = square();
    // A second square over the right half of the first, 2 cm up.
    mesh.points.insert(mesh.points.end(), {{5, 0}, {15, 0}, {15, 10}, {5, 10}});
    mesh.triangles.insert(mesh.triangles.begin() + 1, {{4, 5, 6}, {4, 6, 7}});
    const std::vector<double> height{0, 0, 0, 0, 2, 2, 2, 2};
    const Locator locator(mesh);
    EXPECT((std::abs(locator.highest({7, 4}, height).blend(height.data()) - 2.0) < 1e-9), "over the right half it is the upper one");
    EXPECT((locator.highest({2, 4}, height).inside && std::abs(locator.highest({2, 4}, height).blend(height.data())) < 1e-9),
           "over the left half there is only the lower one");
    EXPECT((!locator.highest({20, 4}, height).inside), "and beside both there is none");
}
