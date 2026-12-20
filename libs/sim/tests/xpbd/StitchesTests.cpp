#include <catch2/catch_test_macros.hpp>

#include "../../src/xpbd/Stitches.h"
#include "Expect.h"

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::xpbd;

namespace {

// Two triangles, one stitch from the first corner of one to that of the other.
struct Sewn {
    ClothMesh mesh;
    std::vector<Vec3> at;
    explicit Sewn(double apart) {
        PanelMesh sheet;
        sheet.points = {{0, 0}, {2, 0}, {0, 2}};
        sheet.triangles = {{0, 1, 2}};
        mesh.panels = {sheet, sheet};
        mesh.stitches = {{.panelA = 0, .pointA = 0, .panelB = 1, .pointB = 0}};
        at = {{0, 0, 0}, {2, 0, 0}, {0, 2, 0}, {0, 0, apart}, {2, 0, apart}, {0, 2, apart}};
    }
    FlatCloth cut() const { return FlatCloth(mesh, {{at.begin(), at.begin() + 3}, {at.begin() + 3, at.end()}}); }
    Stitches stitches() const { return Stitches(mesh, cut(), 0.03, 0.13, std::vector<char>(6, 0), at); }
};

const std::vector<double> alike(6, 1.0);

} // namespace

TEST_CASE("a stitch draws its two particles together as its thread is drawn in, each as light as the other as far")
{
    Sewn sewn(10.0);
    Stitches stitches = sewn.stitches();
    EXPECT(stitches.sewing(), "its sides are apart");
    stitches.pull(alike, sewn.at);
    EXPECT_NEAR(sewn.at[3].z - sewn.at[0].z, 10.0, "with all its thread it pulls nothing");
    stitches.drawIn(4.0);
    stitches.pull(alike, sewn.at);
    EXPECT_NEAR(sewn.at[0].z, 2.0, "the one moved half of what was drawn in");
    EXPECT_NEAR(sewn.at[3].z, 8.0, "and so did the other");
}

TEST_CASE("sewing ends when every stitch has closed")
{
    Sewn sewn(1.0);
    Stitches stitches = sewn.stitches();
    stitches.drawIn(1.0);
    stitches.pull(alike, sewn.at);
    EXPECT(stitches.checkSewing(sewn.at, 1.0), "it ends now");
    EXPECT(!stitches.sewing(), "and is over");
    EXPECT(!stitches.checkSewing(sewn.at, 2.0), "it ends once");
    EXPECT(stitches.openSeams().empty(), "nothing stayed open");
}

TEST_CASE("sewing gives up on a stitch that cannot close, and names its seam until it has closed")
{
    Sewn sewn(3.0);
    Stitches stitches = sewn.stitches();
    stitches.drawIn(3.0);
    EXPECT(!stitches.checkSewing(sewn.at, 1.0), "it waits for it");
    EXPECT(!stitches.checkSewing(sewn.at, 3.0), "a few seconds");
    EXPECT(stitches.checkSewing(sewn.at, 4.0), "and ends");
    REQUIRE(stitches.openSeams().size() == 1);
    EXPECT_NEAR(stitches.openSeams()[0].widest, 3.0, "it is 3 cm open");
    stitches.pull(alike, sewn.at);
    stitches.measureOpenSeams(sewn.at);
    EXPECT(stitches.openSeams().empty(), "closed later, it is not listed any more");
}

TEST_CASE("a stitch of a panel that is left out holds nothing; taken back it is drawn in again")
{
    Sewn sewn(1.0);
    Stitches stitches = sewn.stitches();
    stitches.countAsSewn(sewn.at);
    stitches.leaveOut(std::vector<char>{0, 1}, sewn.cut(), sewn.at);
    const std::vector<Vec3> was = sewn.at;
    stitches.pull(alike, sewn.at);
    EXPECT((sewn.at == was), "it pulls nothing");
    stitches.leaveOut(std::vector<char>{0, 0}, sewn.cut(), sewn.at);
    EXPECT(stitches.sewing(), "its seam is sewn again");
}
