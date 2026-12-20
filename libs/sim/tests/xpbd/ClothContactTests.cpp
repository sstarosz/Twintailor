#include <algorithm>
#include <cmath>

#include <catch2/catch_test_macros.hpp>

#include "../../src/xpbd/ClothContact.h"
#include "Expect.h"

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::xpbd;

namespace {

constexpr double touching = 0.13;

// Two triangles, the second over the middle of the first, `apart` cm above it.
struct TwoSheets {
    ClothMesh mesh;
    std::vector<Vec3> at;
    explicit TwoSheets(double apart) {
        PanelMesh sheet;
        sheet.points = {{0, 0}, {4, 0}, {0, 4}};
        sheet.triangles = {{0, 1, 2}};
        mesh.panels = {sheet, sheet};
        at = {{0, 0, 0}, {4, 0, 0}, {0, 4, 0}, {0.5, 0.5, apart}, {1.5, 0.5, apart}, {0.5, 1.5, apart}};
    }
    FlatCloth cut() const { return FlatCloth(mesh, {{at.begin(), at.begin() + 3}, {at.begin() + 3, at.end()}}); }
    double between() const { return at[3].z - at[0].z; }
};

const std::vector<double> alike(6, 1.0), slippery(6, 0.0);
const std::vector<char> allTakePart(2, 0);

// One measuring and one push.
std::vector<Vec3> keptApart(ClothContact& contact, TwoSheets& sheets, const Hand* hand = nullptr, const std::vector<char>& leftOut = allTakePart) {
    std::vector<Vec3> pushed(6);
    contact.search(0.0, sheets.at, sheets.cut(), leftOut, {});
    contact.untangle(false, hand, alike, sheets.at);
    contact.findRoom(false, hand, sheets.at);
    contact.pushApart(hand, alike, slippery, sheets.at, sheets.at, pushed);
    return pushed;
}

} // namespace

TEST_CASE("cloth nearer than it is thick is pushed off cloth, and cloth further away is not")
{
    TwoSheets near(0.05);
    ClothContact contact(near.mesh, near.cut(), touching);
    const std::vector<Vec3> pushed = keptApart(contact, near);
    EXPECT((near.between() > 0.1), "they are further apart");
    EXPECT((pushed[3].z > 0.0), "the one above was pushed up, and that is told");

    TwoSheets far(0.3);
    ClothContact other(far.mesh, far.cut(), touching);
    keptApart(other, far);
    EXPECT_NEAR(far.between(), 0.3, "further than thick, nothing moves");
}

TEST_CASE("no cloth moves further than part of the way to the nearest cloth")
{
    TwoSheets sheets(0.3);
    ClothContact contact(sheets.mesh, sheets.cut(), touching);
    keptApart(contact, sheets);
    for (std::size_t i = 3; i < 6; ++i) sheets.at[i].z = -5.0;
    contact.keepInRoom(sheets.at);
    EXPECT((sheets.between() > 0.0), "thrown through the other, it stops before it");
}

TEST_CASE("cloth of a panel that is left out, or under a hand, is passed by")
{
    TwoSheets sheets(0.05);
    ClothContact contact(sheets.mesh, sheets.cut(), touching);
    keptApart(contact, sheets, nullptr, {0, 1});
    EXPECT_NEAR(sheets.between(), 0.05, "one left out pushes nothing");

    const Hand hand{.particle = 3, .lightness = 1.0, .to = {}, .under = {0, 0, 0, 1, 1, 1}};
    ClothContact other(sheets.mesh, sheets.cut(), touching);
    keptApart(other, sheets, &hand);
    EXPECT_NEAR(sheets.between(), 0.05, "what a hand leads goes through");
}

TEST_CASE("cloth that goes through cloth is told of, and comes out")
{
    TwoSheets sheets(0.0);
    sheets.at[3] = {0.5, 0.5, -0.2}, sheets.at[4] = {1.5, 0.5, 0.4}, sheets.at[5] = {0.5, 1.5, 0.4};
    ClothContact contact(sheets.mesh, sheets.cut(), touching);
    keptApart(contact, sheets);
    EXPECT((contact.tangled()[3] != 0), "the corner that went through is marked");
    for (int times = 0; times < 100; ++times) {
        std::vector<Vec3> pushed(6);
        contact.search(0.0, sheets.at, sheets.cut(), allTakePart, {});
        contact.untangle(true, nullptr, alike, sheets.at);
    }
    EXPECT(std::ranges::none_of(contact.tangled(), [](char t) { return t != 0; }), "in the end nothing goes through");
}
