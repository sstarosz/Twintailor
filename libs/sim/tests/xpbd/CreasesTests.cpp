#include <cmath>
#include <numbers>

#include <catch2/catch_test_macros.hpp>

#include "../../src/xpbd/Creases.h"
#include "../../src/xpbd/SubSteps.h"
#include "Expect.h"

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::xpbd;

namespace {

constexpr double h = stepSeconds / fewestSubSteps;

Creased creasedOf(const ClothMesh& mesh, const Placement& start) {
    std::vector<Sides> sides;
    std::vector<Stiffness> stiffness;
    for (const PanelMesh& panel : mesh.panels) sides.push_back(sidesOf(panel.triangles)), stiffness.emplace_back(panel);
    return creasesOf(mesh, FlatCloth(mesh, start), stiffness, sides, 0.005, h, fewestSubSteps);
}

// Two triangles that share the side from 0 to 1, and a crease of `angle` degrees along it.
PanelMesh creasedSheet(double angle) {
    PanelMesh mesh;
    mesh.points = {{0, 0}, {0, 4}, {-3, 2}, {3, 2}};
    mesh.triangles = {{0, 1, 2}, {1, 0, 3}};
    mesh.creases = {CreaseLine{.start = {0, 0}, .end = {0, 4}, .angle = angle, .endAngle = angle}};
    mesh.hinges = {{0, 1, 0}};
    return mesh;
}
std::vector<Vec3> flat(const PanelMesh& mesh, Vec3 from = {}) {
    std::vector<Vec3> at;
    for (const Vec2& point : mesh.points) at.push_back(from + Vec3{point.x, point.y, 0});
    return at;
}

// Degrees between the two triangles, which lie beside the side from `a` to `b`.
double turned(const std::vector<Vec3>& at, uint32_t a, uint32_t b, uint32_t left, uint32_t right) {
    const Vec3 one = normalized(cross(at[b] - at[a], at[left] - at[a])), other = normalized(cross(at[a] - at[b], at[right] - at[b]));
    return std::acos(std::clamp(dot(one, other), -1.0, 1.0)) * 180.0 / std::numbers::pi;
}

} // namespace

TEST_CASE("a crease turns the cloth beside it to its angle, towards the front or the back")
{
    for (const double angle : {90.0, -90.0}) {
        ClothMesh mesh;
        mesh.panels = {creasedSheet(angle)};
        std::vector<Vec3> at = flat(mesh.panels[0]);
        const Creased made = creasedOf(mesh, {at});
        EXPECT(made.plain[0].empty(), "its side is not bent as plain cloth is");
        const std::vector<double> lightness(4, 1.0);
        for (int times = 0; times < 200; ++times) made.creases.turn(0, lightness, at);
        EXPECT((std::abs(turned(at, 0, 1, 2, 3) - 90.0) < 0.5), "it stands at a right angle");
        EXPECT(((at[2].z - at[0].z) * angle > 0.0), "to the side its sign says");
    }
}

TEST_CASE("without a crease the side is plain, and nothing turns it")
{
    ClothMesh mesh;
    mesh.panels = {creasedSheet(90.0)};
    mesh.panels[0].hinges.clear();
    std::vector<Vec3> at = flat(mesh.panels[0]);
    const std::vector<Vec3> was = at;
    const Creased made = creasedOf(mesh, {at});
    EXPECT((made.plain[0].size() == 1), "it is left to bend as plain cloth");
    made.creases.turn(0, std::vector<double>(4, 1.0), at);
    EXPECT((at == was), "nothing moved");
}

TEST_CASE("a seam that folds turns the two panels it sews, but not one that is left out, nor one that is open")
{
    PanelMesh left, right;
    left.points = {{0, 0}, {0, 4}, {-3, 2}};
    left.triangles = {{0, 1, 2}};
    right.points = {{0, 4}, {0, 0}, {3, 2}};
    right.triangles = {{0, 1, 2}};
    ClothMesh mesh;
    mesh.panels = {left, right};
    for (const auto& [a, b] : {std::pair{0U, 1U}, std::pair{1U, 0U}}) mesh.stitches.push_back({.panelA = 0, .pointA = a, .panelB = 1, .pointB = b, .fold = 90.0});
    const auto foldedBy = [&](std::vector<char> leftOut, double apart) {
        std::vector<Vec3> at = flat(left);
        const std::vector<Vec3> other = flat(right, {apart, 0, 0});
        const Creased made = creasedOf(mesh, {at, other});
        at.insert(at.end(), other.begin(), other.end());
        const std::vector<double> lightness(6, 1.0);
        for (int times = 0; times < 200; ++times) made.creases.turnSeams(lightness, leftOut, at);
        return turned(at, 0, 1, 2, 5);
    };
    EXPECT((std::abs(foldedBy({0, 0}, 0.0) - 90.0) < 0.5), "shut, it folds to its angle");
    EXPECT((foldedBy({0, 1}, 0.0) < 1e-6), "with a panel left out it folds nothing");
    EXPECT((foldedBy({0, 0}, 2.0) < 1e-6), "nor while it is open");
}
