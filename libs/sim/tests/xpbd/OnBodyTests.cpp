#include <catch2/catch_test_macros.hpp>

#include "../../src/xpbd/OnBody.h"
#include "Expect.h"
#include "twintailor/sim/Body.h"

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::xpbd;

namespace {

// One triangle over the floor.
struct OneSheet {
    ClothMesh mesh;
    std::vector<Vec3> at;
    explicit OneSheet(double height) {
        PanelMesh sheet;
        sheet.points = {{0, 0}, {1, 0}, {0, 1}};
        sheet.triangles = {{0, 1, 2}};
        mesh.panels = {sheet};
        at = {{0, height, 0}, {1, height, 0}, {0, height, 1}};
    }
    FlatCloth cut() const { return FlatCloth(mesh, {at}); }
};
const std::vector<double> alike(3, 1.0);

} // namespace

TEST_CASE("cloth pushed under the floor comes back to rest on it, and friction holds back how it slid")
{
    OneSheet sheet(0.3);
    const FlatCloth cut = sheet.cut();
    ClothContact cloth(sheet.mesh, cut, 0.13);
    OnBody onBody(0.3, 3);
    onBody.start(Body{}, 1.0, cut, std::vector<char>{0}, alike, sheet.at);
    const std::vector<Vec3> before = sheet.at;
    onBody.startSubStep({0, 3});
    for (Vec3& at : sheet.at) at = at + Vec3{1.0, -0.1, 0.0};
    onBody.rest({0, 3}, alike, before, sheet.at, cloth);
    EXPECT_NEAR(sheet.at[0].y, 0.3, "it is as high as cloth rests");
    EXPECT_NEAR(onBody.pressed(0), 0.1, "pushed out by what it was pressed in");
    onBody.holdBack({0, 3}, 2.0, std::vector<double>(3, 0.5), before, sheet.at);
    EXPECT_NEAR(sheet.at[0].x, 0.9, "held back by twice the friction times that");
}

TEST_CASE("a pinned particle stays under the floor, and cloth above it is not touched")
{
    OneSheet sheet(5.0);
    sheet.at[0].y = -1.0;
    const std::vector<double> lightness{0.0, 1.0, 1.0};
    const std::vector<Vec3> was = sheet.at;
    const FlatCloth cut = sheet.cut();
    ClothContact cloth(sheet.mesh, cut, 0.13);
    OnBody onBody(0.3, 3);
    onBody.start(Body{}, 1.0, cut, std::vector<char>{0}, lightness, sheet.at);
    onBody.startSubStep({0, 3});
    onBody.rest({0, 3}, lightness, was, sheet.at, cloth);
    EXPECT((sheet.at == was), "nothing moved");
}
