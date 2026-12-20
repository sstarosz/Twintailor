#include <catch2/catch_test_macros.hpp>

#include "../../src/xpbd/Lengths.h"
#include "Expect.h"

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::xpbd;

namespace {

constexpr double h = 1.0 / 1800.0;

// A square of 2 cm of two triangles, its fabric giving `stretch` % to the pull it is measured with.
PanelMesh square(double stretch) {
    PanelMesh mesh;
    mesh.points = {{0, 0}, {2, 0}, {2, 2}, {0, 2}};
    mesh.triangles = {{0, 1, 2}, {0, 2, 3}};
    mesh.stretchWarp = mesh.stretchWeft = mesh.stretchBias = stretch;
    return mesh;
}

Lengths lengthsOf(const PanelMesh& mesh, std::span<const double> lightness) {
    Lengths lengths(0.0);
    lengths.add(0, mesh, 0, sidesOf(mesh.triangles).all);
    lengths.shareOut(lightness, h);
    return lengths;
}

std::vector<Vec3> pulledWide() { return {{0, 0, 0}, {2.4, 0, 0}, {2.4, 2, 0}, {0, 2, 0}}; }

} // namespace

TEST_CASE("a link comes back to its length, the lighter end moving further and a pinned one not at all")
{
    std::vector<Vec3> at{{0, 0, 0}, {4, 0, 0}};
    Link link{.a = 0, .b = 1, .rest = 1.0};
    const std::vector<double> lightness{1.0, 2.0};
    shareOut(link, 0.0, lightness, h);
    solve(std::span(&link, 1), at);
    EXPECT_NEAR(at[1].x - at[0].x, 1.0, "it is as long as it should be");
    EXPECT_NEAR(at[0].x, 1.0, "the heavier end took a third of the way");

    at = {{0, 0, 0}, {4, 0, 0}};
    const std::vector<double> pinned{0.0, 2.0};
    shareOut(link, 0.0, pinned, h);
    solve(std::span(&link, 1), at);
    EXPECT_NEAR(at[0].x, 0.0, "the pinned end stays");
    EXPECT_NEAR(at[1].x, 1.0, "the other goes all the way");
}

TEST_CASE("a square pulled wide comes back to its size, by its sides and by its fabric")
{
    const std::vector<double> lightness(4, 1.0);
    for (const bool byFabric : {false, true}) {
        const Lengths lengths = lengthsOf(square(0.001), lightness);
        std::vector<Vec3> at = pulledWide();
        for (int times = 0; times < 200; ++times) lengths.keep(0, byFabric, at);
        EXPECT((std::abs(length(at[1] - at[0]) - 2.0) < 0.01), "as wide as it was cut");
        EXPECT((std::abs(length(at[3] - at[0]) - 2.0) < 0.01), "and as high");
    }
}

TEST_CASE("four corners that are pinned stay where they are, whatever the fabric asks for")
{
    const std::vector<double> pinned(4, 0.0);
    const Lengths lengths = lengthsOf(square(5.0), pinned);
    std::vector<Vec3> at = pulledWide();
    lengths.keep(0, true, at);
    lengths.keep(0, false, at);
    EXPECT((at == pulledWide()), "nothing moved");
}
