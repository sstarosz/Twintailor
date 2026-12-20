#include <catch2/catch_test_macros.hpp>

#include "../src/Locator.h"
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
    for (const Vec2& point : mesh.points) at.push_back({point.x, point.y, 2.0 * point.x + point.y});
    return at;
}

} // namespace

TEST_CASE("a spot on a mesh is found in the triangle it lies in, and takes a share of each corner's value")
{
    const PanelMesh mesh = square();
    const std::vector<Vec3> at = sloped(mesh);
    const Locator locator(mesh);
    for (const Vec2 spot : {Vec2{7, 2}, Vec2{2, 7}, Vec2{0, 0}, Vec2{10, 5}}) {
        const Locator::Found found = locator.find(spot);
        EXPECT(found.inside, "it is in the mesh");
        EXPECT((length(found.blend(at.data()) - Vec3{spot.x, spot.y, 2.0 * spot.x + spot.y}) < 1e-9), "and its value is between those of the corners");
    }
}

TEST_CASE("a spot off the mesh goes by the nearest triangle, carried on beyond its side")
{
    const PanelMesh mesh = square();
    const std::vector<Vec3> at = sloped(mesh);
    const Locator::Found found = Locator(mesh).find({12, 3});
    EXPECT(!found.inside, "it is not in the mesh");
    EXPECT((length(found.blend(at.data()) - Vec3{12, 3, 27}) < 1e-9), "the slope goes on");
}

TEST_CASE("in a mesh with no cloth no spot is found")
{
    const PanelMesh none;
    EXPECT(!Locator(none).find({1, 1}).inside, "there is nothing to lie in");
}
