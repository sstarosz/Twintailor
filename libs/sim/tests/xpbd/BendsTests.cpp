#include <cmath>

#include <catch2/catch_test_macros.hpp>

#include "../../src/xpbd/Bends.h"
#include "Expect.h"

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::xpbd;

namespace {

constexpr double h = 1.0 / 1800.0;

PanelMesh square(double damping = 0.0) {
    PanelMesh mesh;
    mesh.points = {{0, 0}, {2, 0}, {2, 2}, {0, 2}};
    mesh.triangles = {{0, 1, 2}, {0, 2, 3}};
    mesh.damping = damping;
    return mesh;
}

Bends bendsOf(const PanelMesh& mesh, std::span<const double> lightness) {
    Bends bends(0.005);
    for (const SharedSide& side : sidesOf(mesh.triangles).shared) bends.add(0, mesh, Stiffness(mesh), 0, side);
    bends.shareOut(lightness, h);
    return bends;
}

// The square folded a little along its shared side, the corner 3 out of the plane of the others.
std::vector<Vec3> folded() { return {{0, 0, 0}, {2, 0, 0}, {2, 2, 0}, {0, 2, 0.5}}; }

double outOfPlane(const std::vector<Vec3>& at) { return std::abs(dot(normalized(cross(at[1] - at[0], at[2] - at[0])), at[3] - at[0])); }

} // namespace

TEST_CASE("cloth is stiffest along the direction its fabric is stiffest in, with the grain")
{
    PanelMesh mesh;
    mesh.stiffnessWarp = 40.0;
    mesh.stiffnessWeft = 10.0;
    const Stiffness upright(mesh);
    EXPECT((upright.along({0, 1}) > upright.along({1, 1}) && upright.along({1, 1}) > upright.along({1, 0})), "the warp runs up the panel");
    mesh.grain = 90.0;
    const Stiffness lying(mesh);
    EXPECT_NEAR(lying.along({1, 0}), upright.along({0, 1}), "turned by a quarter, it runs across");
    mesh.stiffnessWeft = 40.0;
    EXPECT_NEAR(Stiffness(mesh).along({1, 3}), 400.0, "a fabric as stiff both ways is as stiff any way");
}

TEST_CASE("two fabrics sewn together bend like the two in a row: nearer to the softer")
{
    PanelMesh soft, hard;
    soft.stiffnessWarp = soft.stiffnessWeft = 1.0;
    hard.stiffnessWarp = hard.stiffnessWeft = 3.0;
    EXPECT_NEAR(acrossSeam(Stiffness(soft), Stiffness(hard)), 15.0, "1 and 3 are 1.5 together");
    EXPECT_NEAR(acrossSeam(Stiffness(hard), Stiffness(hard)), 30.0, "two of one kind are as stiff as each");
}

TEST_CASE("a folded square is brought nearer to flat, and one that lies flat anywhere is left alone")
{
    PanelMesh mesh = square();
    mesh.stiffnessWarp = mesh.stiffnessWeft = 1e6;
    const std::vector<double> lightness(4, 1.0);
    const Bends bends = bendsOf(mesh, lightness);
    std::vector<Vec3> at = folded();
    for (int times = 0; times < 30; ++times) bends.flatten(0, at);
    EXPECT((outOfPlane(at) < 0.01), "it is flat");

    std::vector<Vec3> flat{{1, 1, 1}, {1, 3, 1}, {1, 3, 3}, {1, 1, 3}};
    const std::vector<Vec3> was = flat;
    bends.flatten(0, flat);
    double moved = 0.0;
    for (std::size_t i = 0; i < 4; ++i) moved = std::max(moved, length(flat[i] - was[i]));
    EXPECT((moved < 1e-9), "flat, turned and moved, nothing pulls at it");
}

TEST_CASE("damping slows cloth that bends, not cloth that moves as a whole, and none without it")
{
    const std::vector<double> lightness(4, 1.0);
    const std::vector<Vec3> at = folded();
    const auto slowed = [&](double damping, std::vector<Vec3> speed) {
        PanelMesh mesh = square(damping);
        mesh.stiffnessWarp = mesh.stiffnessWeft = 1e5;
        bendsOf(mesh, lightness).slow(0, {0, 4}, at, speed);
        return speed;
    };
    const std::vector<Vec3> bending{{0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 10}}, together(4, Vec3{0, 0, 10});
    EXPECT((slowed(100.0, bending)[3].z < 9.0), "the corner that bends the cloth loses speed");
    EXPECT((length(slowed(100.0, together)[3] - together[3]) < 1e-3), "a square that flies as a whole keeps it");
    EXPECT((slowed(0.0, bending) == bending), "fabric without damping keeps it all");
}
