#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <limits>
#include <numbers>
#include <ranges>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Helpers.h"
#include "Limb.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/sim/Body.h"
#include "twintailor/sim/Cloth.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::testing;

TEST_CASE(
    "sheets arranged in one place start a layer apart, and fall in a heap without going through each other; sheets side by side stay where they are") {
    // Upright and in one plane they lay in each other, which no crossing shows, and went through each other as they fell.
    for (const double distance : {1.5, 1.9, 2.0, 2.3}) {
        Document doc;
        for (int sheet = 0; sheet < 3; ++sheet) {
            const PanelId panel = doc.add(Panel{.name = "sheet"});
            doc.add(panel, Rect{.width = sheet == 0 ? 20_cm : 18_cm, .height = 30_cm});
            doc.arrange(panel, Arrangement{.placed = true, .at = {0, 15, 40}});
        }
        const PanelId beside = doc.add(Panel{.name = "beside"});
        doc.add(beside, Rect{.width = 20_cm, .height = 30_cm});
        doc.arrange(beside, Arrangement{.placed = true, .at = {20, 15, 40}});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = distance});
        const Placement start = arranged(doc, mesh);
        Cloth cloth(mesh, start);
        const double layer = mesh.panels[0].layerGap;
        for (std::size_t p = 0; p < 4; ++p) {
            const double further = p < 3 ? static_cast<double>(p) * layer : 0.0;
            double most = 0.0;
            for (std::size_t i = 0; i < start[p].size(); ++i) {
                most = std::max(most, length(cloth.positions()[p][i] - start[p][i] - Vec3{0, 0, further}));
            }
            INFO("panel " << p << " at " << distance << " cm: " << most << " cm from where it should start");
            EXPECT(most < 1e-9, "each lies a layer further out than the one before, and the one beside them has not moved");
        }
        run(cloth, Body{}, 3.0);
        const std::size_t through = crossings(mesh, cloth.positions());
        std::printf("      three sheets arranged in one place, %.1f cm between particles: %zu crossings after they fell\n", distance,
                    through);
        REQUIRE(cloth.sound());
        EXPECT(through == 0, "none went through another");
    }
}

TEST_CASE("a corner of a hung sheet that is through the sheet behind it comes back out, in fine cloth too") {
    // Moved less as soon as one time left no fewer crossings, it crept, and was still through the other after four seconds.
    for (const double distance : {1.0, 1.05, 1.12, 1.16}) {
        Document doc;
        const PanelId behind = doc.add(Panel{.name = "behind"});
        const PanelId front = doc.add(Panel{.name = "front"});
        const OpRef<Rect> its = doc.add(behind, Rect{.width = 24_cm, .height = 24_cm});
        const OpRef<Rect> ours = doc.add(front, Rect{.width = 24_cm, .height = 24_cm});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = distance});
        Placement start(2);
        for (const Vec2 at : mesh.panels[0].points) {
            start[0].push_back({at.x - 12.0, at.y + 88.0, 0.0});
        }
        // The front one is bent back along a line across its lower corner. No particle lies right in front of another.
        for (const Vec2 at : mesh.panels[1].points) {
            const Vec3 flat{at.x - 11.63, at.y + 88.23, 0.8};
            const Vec3 out = normalized(Vec3{1, -1, 0});
            const double past = std::max(0.0, dot(flat - Vec3{12, 98, 0.8}, out));
            start[1].push_back(flat + out * (past * (std::cos(0.7) - 1.0)) - Vec3{0, 0, past * std::sin(0.7)});
        }
        REQUIRE(crossings(mesh, start) > 30);
        Cloth cloth(mesh, start);
        for (const uint32_t point : mesh.panels[0].along(its.top())->points) {
            cloth.pin(0, point);
        }
        for (const uint32_t point : mesh.panels[1].along(ours.top())->points) {
            cloth.pin(1, point);
        }
        run(cloth, Body{}, 1.0);
        const std::size_t through = crossings(mesh, cloth.positions());
        std::printf("      a corner through a sheet, %.2f cm between particles: %zu crossings after a second\n", distance, through);
        REQUIRE(cloth.sound());
        EXPECT(through == 0, "the corner is out");
    }
}

TEST_CASE("a rolled up sheet with an arm through its wall does not go through its own turns while it comes off the arm",
          "[slow]") {
    // One and a half turns, a centimetre apart. The arm fills the lower half of the roll and goes through its wall along it.
    const Body arm = bodyFrom(tests::limb({-40, 100, 0}, {40, 100, 0}, 5, 5, 48));
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    doc.add(panel, Rect{.width = 30_cm, .height = 50_cm});
    int tangled = 0;
    constexpr int trials = 12;
    for (int trial = 0; trial < trials; ++trial) {
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1.4 + trial / 11.0});
        double left = mesh.panels[0].points[0].x;
        double low = mesh.panels[0].points[0].y;
        for (const Vec2& point : mesh.panels[0].points) {
            left = std::min(left, point.x), low = std::min(low, point.y);
        }
        Placement start(1);
        for (const Vec2& point : mesh.panels[0].points) {
            const double up = point.y - low;
            const double turned = up / 5.0;
            const double round = 4.0 + 0.03 * up;
            start[0].push_back({point.x - left - 15.0, 105.0 + 0.1 * (trial - 6) + round * std::cos(turned),
                                0.2 * (trial % 5) + round * std::sin(turned)});
        }
        Cloth cloth(mesh, start);
        run(cloth, arm, 3.0);
        REQUIRE(cloth.sound());
        const std::size_t through = crossings(mesh, cloth.positions());
        std::printf("      %.2f cm between particles: through itself at %zu places\n", 1.4 + trial / 11.0, through);
        tangled += through > 20 ? 1 : 0;
    }
    EXPECT(tangled <= 1, "nearly none of the 12 is crumpled through itself");
}

TEST_CASE("cloth does not pass through cloth") {
    // Two sheets lying flat, one 10 cm above the other, dropped onto the floor; the upper one is smaller and off-centre.
    Document doc;
    const PanelId lower = doc.add(Panel{.name = "lower"});
    doc.add(lower, Rect{.width = 40_cm, .height = 40_cm});
    const PanelId upper = doc.add(Panel{.name = "upper"});
    doc.add(upper, Rect{.width = 25_cm, .height = 25_cm});
    doc.arrange(lower, Arrangement{.placed = true, .at = {0, 20, 0}, .tilt = 90});
    doc.arrange(upper, Arrangement{.placed = true, .at = {3.3, 30, 2.7}, .tilt = 90, .roll = 20});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const auto settle = [&](bool collides) {
        Behaviour behaviour;
        behaviour.collidesWithItself = collides;
        Cloth cloth(mesh, arranged(doc, mesh), behaviour);
        run(cloth, Body{}, 3.0);
        return cloth;
    };
    const Cloth with = settle(true);
    const Cloth without = settle(false);
    const auto closest = [&](const Cloth& cloth) {
        double nearest = 1e9;
        for (const Vec3& a : cloth.positions()[1]) {
            for (const Vec3& b : cloth.positions()[0]) {
                nearest = std::min(nearest, length(a - b));
            }
        }
        return nearest;
    };
    const auto meanHeight = [](const Cloth& cloth, std::size_t panel) {
        double sum = 0.0;
        for (const Vec3& p : cloth.positions()[panel]) {
            sum += p.y;
        }
        return sum / static_cast<double>(cloth.positions()[panel].size());
    };
    std::printf(
        "      two sheets: closest particles %.2f cm apart (%.2f without), upper rests %.2f cm above the lower, fastest %.2f cm/s, %zu crossings\n",
        closest(with), closest(without), meanHeight(with, 1) - meanHeight(with, 0), with.fastest(), crossings(mesh, with.positions()));
    EXPECT((with.sound() && with.fastest() < 2.0), "both sheets come to rest");
    EXPECT((crossings(mesh, with.positions()) == 0), "no cloth of one goes through the other");
    EXPECT((closest(with) > Fabric{}.thickness), "no particle of one is closer than the cloth's thickness to the other");
    EXPECT((meanHeight(with, 1) - meanHeight(with, 0) > Fabric{}.thickness), "the upper sheet lies on the lower one");
    EXPECT((closest(without) < 0.5), "switched off, the sheets end up in the same place");
    EXPECT((worstStretch(mesh, with.positions()) < 0.03), "and neither is stretched");
}

// #307
TEST_CASE("layers of cloth that touch rest further apart in a thicker fabric, by as much as it is thicker",
          "[slow]") {
    // A sheet dropped onto another lying on the floor, in a fabric 0.2 mm thick and in one 8 mm thick.
    const auto settle = [](double thickness) {
        Document doc;
        doc.set(
            FabricId{},
            Fabric{.thickness = thickness, .stiffnessWarp = 500.0 * thickness * thickness, .stiffnessWeft = 500.0 * thickness * thickness});
        const PanelId lower = doc.add(Panel{.name = "lower"});
        doc.add(lower, Rect{.width = 40_cm, .height = 40_cm});
        const PanelId upper = doc.add(Panel{.name = "upper"});
        doc.add(upper, Rect{.width = 25_cm, .height = 25_cm});
        doc.arrange(lower, Arrangement{.placed = true, .at = {0, 20, 0}, .tilt = 90});
        doc.arrange(upper, Arrangement{.placed = true, .at = {3.3, 30, 2.7}, .tilt = 90, .roll = 20});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
        Cloth cloth(mesh, arranged(doc, mesh));
        run(cloth, Body{}, 3.0);
        // The height most of a sheet lies at, its middle one: part of the upper sheet may hang over the lower one's
        // edge. The particles of the two lie beside each other, not over each other, so their distance would
        // say more of the mesh than of the fabric.
        const auto height = [&](std::size_t panel) {
            std::vector<double> heights;
            for (const Vec3& p : cloth.positions()[panel]) {
                heights.push_back(p.y);
            }
            std::ranges::sort(heights);
            return heights[heights.size() / 2];
        };
        struct Rested {
            double apart;
            bool still;
        };
        return Rested{height(1) - height(0), cloth.sound() && cloth.fastest() < 2.0};
    };
    const auto thin = settle(0.02);
    const auto thick = settle(0.8);
    std::printf("      upper sheet on the lower: %.2f cm from it in a fabric of 0.2 mm, %.2f cm in one of 8 mm\n", thin.apart, thick.apart);
    EXPECT((thin.still && thick.still), "both come to rest");
    EXPECT((std::abs(thick.apart - thin.apart - 0.78) < 0.15),
           "the thick one rests further from the cloth under it by as much as it is thicker");
}

TEST_CASE("a sheet dropped onto another rests on it as far away as the fabric is thick, whatever the particles' distance",
          "[slow]") {
    // A sheet dropped onto another lying on the floor, in a fabric 1 mm thick and in one 5 mm thick, of particles 1.5 cm and 3 cm apart.
    struct Rested {
        double above;  // how far the upper sheet lies above the lower, in the middle of it
        double fastest;
        std::size_t crossings;
    };
    const auto settle = [](double thickness, double particles) {
        Document doc;
        doc.set(
            FabricId{},
            Fabric{.thickness = thickness, .stiffnessWarp = 500.0 * thickness * thickness, .stiffnessWeft = 500.0 * thickness * thickness});
        const PanelId lower = doc.add(Panel{.name = "lower"});
        doc.add(lower, Rect{.width = 40_cm, .height = 40_cm});
        const PanelId upper = doc.add(Panel{.name = "upper"});
        doc.add(upper, Rect{.width = 20_cm, .height = 20_cm});
        doc.arrange(lower, Arrangement{.placed = true, .at = {0, 2, 0}, .tilt = 90});
        doc.arrange(upper, Arrangement{.placed = true, .at = {3.3, 8, 2.7}, .tilt = 90, .roll = 20});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particles});
        Cloth cloth(mesh, arranged(doc, mesh));
        run(cloth, Body{}, 3.0);
        // The height most of a sheet lies at, its middle one: part of the upper sheet may hang over the lower one's edge.
        const auto height = [&](std::size_t panel) {
            std::vector<double> heights;
            for (const Vec3& p : cloth.positions()[panel]) {
                heights.push_back(p.y);
            }
            std::ranges::sort(heights);
            return heights[heights.size() / 2];
        };
        return Rested{height(1) - height(0), cloth.fastest(), crossings(mesh, cloth.positions())};
    };
    for (const double thickness : {0.1, 0.5}) {
        for (const double particles : {1.5, 3.0}) {
            const Rested rested = settle(thickness, particles);
            std::printf(
                "      fabric %.0f mm, particles %.1f cm: the upper sheet rests %.2f cm above the lower, fastest %.2f cm/s, %zu crossings\n",
                10 * thickness, particles, rested.above, rested.fastest, rested.crossings);
            EXPECT((rested.fastest < 1.0), "both sheets come to rest");
            EXPECT((rested.crossings == 0), "no cloth passes through cloth");
            EXPECT((std::abs(rested.above - apartWhenTouching(thickness, thickness)) < 0.02),
                   "the upper sheet lies on the lower one as far from it as the fabric is thick, and half a millimetre more");
        }
    }
}

TEST_CASE("each two layers rest as far apart as those two are thick, whatever else is in the scene") {
    // Three piles on the floor: thin on thin, thick on thin, thick on thick.
    constexpr double thin = 0.05;
    constexpr double thick = 0.4;
    Document doc;
    doc.set(FabricId{}, Fabric{.thickness = thin});
    const FabricId heavy = doc.add(Fabric{.thickness = thick, .stiffnessWarp = 60.0, .stiffnessWeft = 60.0});
    const auto pile = [&](double x, bool lowerThick, bool upperThick) {
        const auto sheet = [&](Expr side, bool isThick, Vec3 at, double roll) {
            const PanelId panel = isThick ? doc.add(Panel{.name = "sheet", .fabric = heavy}) : doc.add(Panel{.name = "sheet"});
            doc.add(panel, Rect{.width = side, .height = side});
            doc.arrange(panel, Arrangement{.placed = true, .at = at, .tilt = 90, .roll = roll});
        };
        sheet(30_cm, lowerThick, {x, 1, 0}, 0);
        sheet(16_cm, upperThick, {x + 1.3, 3, 0.7}, 20);
    };
    pile(0, false, false), pile(60, false, true), pile(120, true, true);
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    run(cloth, Body{}, 2.0);
    const auto height = [&](std::size_t panel) {
        std::vector<double> heights;
        for (const Vec3& p : cloth.positions()[panel]) {
            heights.push_back(p.y);
        }
        std::ranges::sort(heights);
        return heights[heights.size() / 2];
    };
    const std::array<double, 3> apart{height(1) - height(0), height(3) - height(2), height(5) - height(4)};
    std::printf("      0.5 mm on 0.5 mm: %.2f mm; 4 mm on 0.5 mm: %.2f mm; 4 mm on 4 mm: %.2f mm\n", 10 * apart[0], 10 * apart[1],
                10 * apart[2]);
    EXPECT((cloth.fastest() < 1.0 && crossings(mesh, cloth.positions()) == 0), "all come to rest, none through another");
    EXPECT((std::abs(apart[0] - apartWhenTouching(thin, thin)) < 0.02),
           "two thin layers lie as near as they are thin, though thicker cloth is there");
    EXPECT((std::abs(apart[1] - apartWhenTouching(thin, thick)) < 0.02), "a thick one on a thin one lies half of each away");
    EXPECT((std::abs(apart[2] - apartWhenTouching(thick, thick)) < 0.02), "two thick ones lie as far as they are thick");
}

TEST_CASE(
    "cloth slides down sloping cloth as far as its weight and its friction say, and lies still where the slope is less steep than its friction") {
    for (const double slope : {17.0, 22.0, 40.0}) {  // at 40 it reaches 3 m a second
        constexpr double friction = 0.35;
        Document doc;
        const FabricId fabric = doc.add(Fabric{.name = "sheet", .friction = friction});
        const PanelId under = doc.add(Panel{.name = "under", .fabric = fabric});
        doc.add(under, Rect{.width = 24_cm, .height = 300_cm});
        const PanelId over = doc.add(Panel{.name = "over", .fabric = fabric});
        doc.add(over, Rect{.width = 14_cm, .height = 14_cm});
        doc.arrange(under, Arrangement{.placed = true, .at = {0, 100, 0}, .tilt = 90.0 - slope});
        doc.arrange(over, Arrangement{.placed = true, .at = {0, 100, 0}, .tilt = 90.0 - slope});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
        Placement start = arranged(doc, mesh);
        // The way out of the slope, upwards.
        const std::array<uint32_t, 3> corners = mesh.panels[0].triangles.front();
        Vec3 out = normalized(cross(start[0][corners[1]] - start[0][corners[0]], start[0][corners[2]] - start[0][corners[0]]));
        if (out.y < 0.0) {
            out = out * -1.0;
        }
        for (Vec3& at : start[1]) {
            at = at + out * 0.2;
        }
        Cloth cloth(mesh, start);
        for (uint32_t point = 0; point < start[0].size(); ++point) {
            cloth.pin(0, point);
        }
        run(cloth, Body{}, 1.0);
        const double angle = slope * std::numbers::pi / 180.0;
        const double slid = length(cloth.positions()[1].front() - start[1].front());
        const double drag = Behaviour{}.airDrag;
        const double pull = std::max(0.0, 981.0 * (std::sin(angle) - friction * std::cos(angle)));
        const double right = pull / (drag * drag) * (drag - 1.0 + std::exp(-drag));  // a second, held back by the air
        std::printf("      %.0f degrees down, friction %.2f: slid %.1f cm in a second, %.1f is right\n", slope, friction, slid, right);
        EXPECT((std::abs(slid - right) < 1.0 + 0.1 * right), "as far as its weight pulls it past its friction");
    }
}

// The two sides of a seam pass each other just before they meet. Cloth that counts as tangled there is no longer kept from
// the sleeve inside it. At one particle distance the last digit decides whether the two get caught in each other, so many are
// asked, and one or two may be.
TEST_CASE("two sleeves drawn shut at once, one over the other, end one inside the other, at nearly any distance between particles",
          "[slow]") {
    constexpr double arm = 5.0;
    constexpr double shirtRound = arm + 1.3;
    Document doc;
    const Fabric shirting{.name = "shirt",
                          .thickness = 0.03,
                          .weight = 120.0,
                          .stiffnessWarp = 4.0,
                          .stiffnessWeft = 3.0,
                          .stretchWarp = 1.5,
                          .stretchWeft = 3.0,
                          .stretchBias = 4.0};
    const Fabric suiting{.name = "jacket",
                         .thickness = 0.1,
                         .weight = 210.0,
                         .stiffnessWarp = 10.6,
                         .stiffnessWeft = 7.6,
                         .stretchWarp = 2.0,
                         .stretchWeft = 3.0,
                         .stretchBias = 4.0};
    const double jacketRound = shirtRound + apartWhenTouching(shirting.thickness, suiting.thickness) + 0.1;
    const auto sleeve = [&](const Fabric& fabric, double round) {
        const PanelId panel = doc.add(Panel{.name = fabric.name, .fabric = doc.add(fabric)});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 2.0 * std::numbers::pi * round, .height = 24_cm});
        doc.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
    };
    sleeve(shirting, shirtRound), sleeve(suiting, jacketRound);
    constexpr int trials = 8;
    int clean = 0;
    int open = 0;
    for (int trial = 0; trial < trials; ++trial) {
        const double particles = 1.6 + 0.1 * trial;
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particles});
        // Bent round the arm, open underneath.
        Placement start = arranged(doc, mesh);
        for (std::size_t panel = 0; panel < 2; ++panel) {
            const double round = panel == 0 ? shirtRound : jacketRound;
            const double wide = round + (panel == 0 ? 1.0 : 2.0);
            for (std::size_t point = 0; point < start[panel].size(); ++point) {
                const Vec2 at = mesh.panels[panel].points[point];
                const double angle = (at.x - std::numbers::pi * round) / wide;
                start[panel][point] = {at.y - 12.0, 100.0 + wide * std::cos(angle), wide * std::sin(angle)};
            }
        }
        Cloth cloth(mesh, start);
        run(cloth, bodyFrom(tests::limb({-40, 100, 0}, {40, 100, 0}, arm, arm, 48)), 3.0);
        if (cloth.sewing()) {
            ++open;
        }
        if (crossings(mesh, cloth.positions()) == 0) {
            ++clean;
        }
    }
    std::printf("      a sleeve drawn shut over another: no cloth through cloth in %d of %d\n", clean, trials);
    EXPECT(open == 0, "both are shut");
    EXPECT(clean >= 6, "and no cloth goes through cloth");
}

TEST_CASE("cloth that goes through cloth falls with it: what holds the two together does not hold them up") {
    Document doc;
    for (const double tilt : {90.0, 0.0}) {
        const PanelId sheet = doc.add(Panel{.name = "sheet"});
        doc.add(sheet, Rect{.width = 14_cm, .height = 14_cm});
        doc.arrange(sheet, Arrangement{.placed = true, .at = {0, 400, tilt > 0.0 ? 0.7 : 0.0}, .tilt = tilt});
    }
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Placement start = arranged(doc, mesh);
    REQUIRE(crossings(mesh, start) > 0);
    Cloth cloth(mesh, start);
    const auto height = [](const Placement& now) {
        double all = 0.0;
        double count = 0.0;
        for (const std::vector<Vec3>& panel : now) {
            for (const Vec3& at : panel) {
                all += at.y, ++count;
            }
        }
        return all / count;
    };
    run(cloth, Body{}, 0.5);
    const double drag = Behaviour{}.airDrag;
    const double seconds = 0.5;
    const double right = 981.0 / drag * (seconds - (1.0 - std::exp(-drag * seconds)) / drag);
    const double fallen = height(start) - height(cloth.positions());
    std::printf("      two sheets through each other fell %.1f cm in %.2f s, %.1f is right\n", fallen, seconds, right);
    EXPECT((std::abs(fallen - right) < 0.05 * right), "as far as anything falls in that time");
}

// #248
TEST_CASE("a sheet that falls in a heap under a heavy one never goes through itself, whatever the particles' distance") {
    // Stood on its edge, the light sheet folds up as it sinks, in folds as sharp as its triangles allow.
    for (const double particles : {1.9, 2.17, 2.3, 2.45, 2.6}) {
        Document doc;
        const PanelId light = doc.add(Panel{.name = "light", .particleDistance = particles});
        doc.add(light, Rect{.width = 30_cm, .height = 40_cm});
        const PanelId heavy =
            doc.add(Panel{.name = "heavy",
                          .particleDistance = particles,
                          .fabric = doc.add(Fabric{.name = "heavy", .weight = 2000.0, .stiffnessWarp = 300.0, .stiffnessWeft = 300.0})});
        doc.add(heavy, Rect{.width = 36_cm, .height = 30_cm});
        const ClothMesh mesh = meshOf(doc, evaluate(doc));
        Placement start(2);
        for (const Vec2 at : mesh.panels[0].points) {
            start[0].push_back({at.x - 15.0, 0.5 + 0.98 * at.y, 1.5 * std::sin(0.35 * at.y) + 0.3 * std::sin(0.4 * (at.x - 15.0))});
        }
        for (const Vec2 at : mesh.panels[1].points) {
            start[1].push_back({at.x - 18.0, 45.0, at.y - 15.0});
        }
        Cloth cloth(mesh, start);
        std::size_t most = 0;
        for (int tenth = 0; tenth < 30; ++tenth) {
            run(cloth, Body{}, 0.1);
            most = std::max(most, crossings(mesh, cloth.positions()));
        }
        double highest = 0.0;
        for (const Vec3& at : cloth.positions()[1]) {
            highest = std::max(highest, at.y);
        }
        std::printf("      a heap, particles %.2f cm: at most %zu crossings, %.1f cm high, stretch %.1f%%\n", particles, most, highest,
                    100 * worstStretch(mesh, cloth.positions()));
        EXPECT((cloth.sound() && highest < 25.0), "the light sheet has sunk under the heavy one");
        EXPECT((most == 0), "no cloth goes through cloth, on the way or at the end");
    }
}

// #248
TEST_CASE("a sheet folded in two and pressed by a heavy one does not go through itself") {
    Document doc;
    const PanelId light = doc.add(Panel{.name = "light"});
    doc.add(light, Rect{.width = 30_cm, .height = 40_cm});
    const PanelId heavy = doc.add(Panel{
        .name = "heavy", .fabric = doc.add(Fabric{.name = "heavy", .weight = 2000.0, .stiffnessWarp = 300.0, .stiffnessWeft = 300.0})});
    doc.add(heavy, Rect{.width = 36_cm, .height = 30_cm});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Placement start(2);
    constexpr double round = 1.0;
    constexpr double bent = pi * round / 2.0;  // the fold, half a turn of a circle, and half of the cloth in it
    for (const Vec2 at : mesh.panels[0].points) {
        const double x = at.x - 15.0;
        const double past = at.y - 20.0;
        if (std::abs(past) < bent) {
            start[0].push_back({x, 0.4 + round + round * std::sin(past / round), round * std::cos(past / round)});
        } else {
            start[0].push_back({x, past < 0.0 ? 0.4 : 0.4 + 2.0 * round, bent - std::abs(past)});
        }
    }
    for (const Vec2 at : mesh.panels[1].points) {
        start[1].push_back({at.x - 18.0, 3.4, at.y - 24.0});
    }
    Cloth cloth(mesh, start);
    std::size_t most = 0;
    for (int tenth = 0; tenth < 30; ++tenth) {
        run(cloth, Body{}, 0.1);
        most = std::max(most, crossings(mesh, cloth.positions()));
    }
    EXPECT((most == 0), "no cloth goes through cloth, on the way or at the end");
    EXPECT((cloth.sound() && cloth.fastest() < 5.0), "and it lies still");
}

TEST_CASE("cloth that goes through cloth is moved back out of it") {
    // A sheet held still in the air by its edges, and a smaller one arranged aslant through it.
    Document doc;
    const PanelId lower = doc.add(Panel{.name = "lower"});
    const OpRef<Rect> rect = doc.add(lower, Rect{.width = 40_cm, .height = 40_cm});
    const PanelId upper = doc.add(Panel{.name = "upper"});
    doc.add(upper, Rect{.width = 20_cm, .height = 20_cm});
    doc.arrange(lower, Arrangement{.placed = true, .at = {0, 40, 0}, .tilt = 90});
    doc.arrange(upper, Arrangement{.placed = true, .at = {0, 41, 0}, .tilt = 60});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    for (const auto& edge : {rect.top(), rect.bottom(), rect.left(), rect.right()}) {
        for (const uint32_t point : mesh.panels[0].along(edge)->points) {
            cloth.pin(0, point);
        }
    }
    const std::size_t through = crossings(mesh, cloth.positions());
    run(cloth, Body{}, 5.0);  // it comes out below the other at 3 seconds, and falls to the floor
    std::printf("      arranged through a sheet: %zu crossings; after five seconds %zu, fastest %.2f cm/s\n", through,
                crossings(mesh, cloth.positions()), cloth.fastest());
    EXPECT((through > 0), "the smaller sheet goes through the other");
    EXPECT((crossings(mesh, cloth.positions()) == 0), "and it comes back out");
    EXPECT((cloth.fastest() < 5.0), "and settles");
}

namespace {
// Two sheets hung by their upper edges, one `off` cm in front of the other and `beside` cm to its side. The lower part of the
// one in front leans back through the other, all of it from side to side.
struct ThroughAnother {
    Document doc;
    ClothMesh mesh;
    Placement at;
};
ThroughAnother lowerPartThrough(double beside,
                                double particles) {
    ThroughAnother made;
    const PanelId behind = made.doc.add(Panel{.name = "behind"});
    const PanelId front = made.doc.add(Panel{.name = "front"});
    made.doc.add(behind, Rect{.width = 24_cm, .height = 24_cm});
    made.doc.add(front, Rect{.width = 24_cm, .height = 24_cm});
    made.mesh = meshOf(made.doc, evaluate(made.doc), {.particleDistance = particles});
    made.at.resize(2);
    for (const Vec2 spot : made.mesh.panels[0].points) {
        made.at[0].push_back({spot.x, 100.0 + spot.y, 0.0});
    }
    for (const Vec2 spot : made.mesh.panels[1].points) {
        constexpr double hinge = 8.0;
        const double below = std::max(0.0, hinge - spot.y);
        made.at[1].push_back({spot.x + beside + 0.37, 100.23 + spot.y + below * (1.0 - std::cos(0.7)), 0.8 - below * std::sin(0.7)});
    }
    return made;
}
}  // namespace

TEST_CASE("the lower part of a sheet that hangs through another goes back in front of it, also where the two hang beside each other") {
    Body air;
    air.floor = noGround;
    for (const double beside : {0.0, 7.0}) {
        for (const double particles : {1.8, 2.0, 2.2}) {
            const ThroughAnother made = lowerPartThrough(beside, particles);
            Cloth cloth(made.mesh, made.at);
            for (uint32_t panel = 0; panel < 2; ++panel) {
                for (uint32_t i = 0; i < made.at[panel].size(); ++i) {
                    if (made.mesh.panels[panel].points[i].y > 24.0 - 0.01) {
                        cloth.pin(panel, i);
                    }
                }
            }
            const std::size_t through = crossings(made.mesh, cloth.positions());
            run(cloth, air, 1.0);
            double furthestBack = 1e9;
            for (const Vec3& spot : cloth.positions()[1]) {
                furthestBack = std::min(furthestBack, spot.z);
            }
            std::printf("      %.0f cm beside, %.1f cm particles: %zu crossings, after a second %zu, the front one at most %.1f cm back\n",
                        beside, particles, through, crossings(made.mesh, cloth.positions()), -furthestBack);
            EXPECT(through > 20, "it starts through the other");
            EXPECT((crossings(made.mesh, cloth.positions()) == 0), "nothing goes through any more");
            EXPECT(furthestBack > -1.0, "and it is in front");
        }
    }
}

TEST_CASE("a belt that a part of the tube under it has come over lies over all of the tube again: only two lines together cut it") {
    Document doc;
    const PanelId tube = doc.add(Panel{.name = "tube"});
    const PanelId belt = doc.add(Panel{.name = "belt"});
    const OpRef<Rect> round = doc.add(tube, Rect{.width = 40_cm, .height = 24_cm});
    const OpRef<Rect> strip = doc.add(belt, Rect{.width = 46_cm, .height = 5_cm});
    doc.add(Seam::between({tube, round.left()}, {tube, round.right()}));
    doc.add(Seam::between({belt, strip.left()}, {belt, strip.right()}));
    Body air;
    air.floor = noGround;
    for (const double particles : {1.8, 2.0, 2.2}) {
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particles});
        Placement at(2);
        const auto lay = [&](uint32_t panel, double width, double from, const auto& off) {
            for (const Vec2 spot : mesh.panels[panel].points) {
                const double angle = (spot.x / width - 0.5) * 2.0 * std::numbers::pi;
                at[panel].push_back({off(angle) * std::sin(angle), from + spot.y, off(angle) * std::cos(angle)});
            }
        };
        const double inner = 20.0 / std::numbers::pi;
        const double outer = 23.0 / std::numbers::pi;
        lay(0, 40.0, 100.0, [&](double) { return inner; });
        lay(1, 46.0, 107.5, [&](double angle) { return outer - 2.0 * std::clamp((1.0 - std::abs(angle)) / 0.4, 0.0, 1.0); });
        Cloth cloth(mesh, at);
        for (uint32_t i = 0; i < at[0].size(); ++i) {
            if (mesh.panels[0].points[i].y > 24.0 - 0.01) {
                cloth.pin(0, i);
            }
        }
        for (uint32_t i = 0; i < at[1].size(); ++i) {
            if (const double x = mesh.panels[1].points[i].x; x < 1.5 || x > 44.5) {
                cloth.pin(1, i);
            }
        }
        const std::size_t through = crossings(mesh, cloth.positions());
        run(cloth, air, 1.0);
        double inFront = 1e9;  // where the tube had come over the belt
        for (uint32_t i = 0; i < at[1].size(); ++i) {
            if (std::abs(mesh.panels[1].points[i].x - 23.0) < 3.0) {
                inFront = std::min(inFront, std::hypot(cloth.positions()[1][i].x, cloth.positions()[1][i].z));
            }
        }
        std::printf("      %.1f cm particles: %zu crossings, after a second %zu; the belt %.1f cm from the middle at least\n", particles,
                    through, crossings(mesh, cloth.positions()), inFront);
        EXPECT(through > 5, "the tube starts through the belt");
        EXPECT((crossings(mesh, cloth.positions()) == 0), "nothing goes through any more");
        EXPECT(inFront > inner - 0.1, "and the belt is outside there too");
    }
}

TEST_CASE("cloth caught on the wrong side goes on as it hung when it is made again from its places, as when its project is opened") {
    // A pressed pleat, held at both ends, whose layers change places halfway down: what was pushed back in vain is not pushed at
    // full strength again, and is looked for at the same moments. At these particle distances it still moves, by up to 0.8 cm
    // elsewhere when something of that is forgotten.
    Body air;
    air.floor = noGround;
    double apart = 0.0;
    double through = 0.0;
    const std::vector<double> distances{1.5708, 1.7479, 1.7792, 1.8417, 1.8833, 1.9771};
    for (const double particles : distances) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "pleat"});
        const OpRef<Rect> cloth = doc.add(panel, Rect{.width = 26_cm, .height = 24_cm});
        for (const auto& [x, angle] : {std::pair{10.0, -180.0}, std::pair{16.0, 180.0}}) {
            const auto line = doc.add(
                panel,
                LineBetween{.from = cloth.bottomLeft(), .fromOffset = {Expr(x), 0_cm}, .to = cloth.topLeft(), .toOffset = {Expr(x), 0_cm}});
            doc.add(panel, Crease{.line = line.line(), .angle = Expr(angle)});
        }
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particles});
        Placement at(1);
        for (const Vec2 spot : mesh.panels[0].points) {
            const double side = 0.5 * std::clamp((spot.y - 10.0) / 5.0, -1.0, 1.0);
            if (spot.x > 16.0) {
                at[0].push_back({spot.x - 12.0, 100.0 + spot.y, -2.0 * side});
            } else if (spot.x > 10.0) {
                at[0].push_back({20.0 - spot.x, 100.0 + spot.y, -side * (spot.x - 10.0) / 3.0});
            } else {
                at[0].push_back({spot.x, 100.0 + spot.y, 0.0});
            }
        }
        const auto pin = [&](Cloth& one) {
            for (uint32_t i = 0; i < at[0].size(); ++i) {
                if (const double y = mesh.panels[0].points[i].y; y < 0.01 || y > 24.0 - 0.01) {
                    one.pin(0, i);
                }
            }
        };
        Cloth hangs(mesh, at);
        pin(hangs);
        run(hangs, air, 4.0);
        through += static_cast<double>(crossings(mesh, hangs.positions())) / static_cast<double>(distances.size());
        Going going;
        hangs.going(going);
        Cloth again = Cloth::resumed(mesh, hangs.positions(), hangs.time(), true, going);
        pin(again);
        run(hangs, air, 2.0), run(again, air, 2.0);
        double most = 0.0;
        for (std::size_t i = 0; i < at[0].size(); ++i) {
            most = std::max(most, length(hangs.positions()[0][i] - again.positions()[0][i]));
        }
        apart += most / static_cast<double>(distances.size());
    }
    std::printf("      pleats caught at %.0f places by the mean: made again they end %.3f cm from where they would have\n", through, apart);
    EXPECT(through > 10.0, "they are caught");
    EXPECT(apart < 0.001, "and stay as they are");
}

TEST_CASE("two sheets through each other fall, and do not hang in the air") {
    Body air;
    air.floor = noGround;
    const ThroughAnother made = lowerPartThrough(0.0, 2.0);
    const auto falls = [&](const Placement& at) {
        Cloth cloth(made.mesh, at);
        run(cloth, air, 0.3);
        double way = 0.0;
        for (std::size_t i = 0; i < at[1].size(); ++i) {
            way += (at[1][i].y - cloth.positions()[1][i].y) / static_cast<double>(at[1].size());
        }
        return way;
    };
    Placement apart = made.at;
    for (Vec3& spot : apart[0]) {
        spot.z -= 30.0;
    }
    const double crossed = falls(made.at);
    const double alone = falls(apart);
    std::printf("      in 0.3 s one sheet falls %.1f cm, and through another %.1f cm\n", alone, crossed);
    EXPECT(alone > 30.0, "alone it falls");
    EXPECT(crossed > 0.6 * alone, "crossed it falls too: without its speed it fell 5 cm of 34");
}

TEST_CASE(
    "a sleeve sewn round an arm that wears another ends over it wherever it was laid, also one narrower than the one worn, whose seam stays shut meanwhile",
    "[slow]") {
    // The first hangs loose below the arm. The second is laid round the arm nearer than that, so it starts partly inside the first.
    constexpr double arm = 5.0;
    const Body body = bodyFrom(tests::limb({-40, 100, 0}, {40, 100, 0}, arm, arm, 48));
    for (const double round : {6.5, 5.6}) {
        Document doc;
        const auto sleeve = [&](const char* name, double radius) {
            const PanelId panel = doc.add(Panel{.name = name});
            const OpRef<Rect> rect = doc.add(panel, Rect{.width = 2.0 * std::numbers::pi * radius, .height = 24_cm});
            doc.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
        };
        sleeve("shirt", 6.3);
        sleeve("jacket", round);
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
        Placement start(2);
        const auto lay = [&](uint32_t panel, double off) {
            start[panel].clear();
            for (const Vec2 at : mesh.panels[panel].points) {
                const double angle = at.x / off;
                start[panel].push_back({at.y, 100.0 + off * std::cos(angle), off * std::sin(angle)});
            }
        };
        lay(0, 7.3), lay(1, 9.0);
        Cloth shirt(mesh, start);
        shirt.leaveOut({1});
        run(shirt, body, 2.0);
        for (const double clear : {3.0, 1.5}) {
            start = shirt.positions();
            lay(1, arm + clear);
            Cloth cloth = Cloth::resumed(mesh, start, shirt.time(), false, {0});
            const auto through = [&] {
                return std::ranges::count_if(crossingPairs(mesh, cloth.positions()),
                                             [](const auto& pair) { return pair.first.panel != pair.second.panel; });
            };
            const auto laid = through();
            std::array<double, 2> open{};  // of each sleeve, its widest stitch now
            double opened = 0.0;
            for (int step = 0; step < 180; ++step) {
                cloth.step(body);
                open = {};
                for (const Stitch& s : mesh.stitches) {
                    open[s.panelA] =
                        std::max(open[s.panelA], length(cloth.positions()[s.panelA][s.pointA] - cloth.positions()[s.panelB][s.pointB]));
                }
                opened = std::max(opened, open[0]);
            }
            const auto roundness = [&](std::size_t panel) {
                double sum = 0.0;
                for (const Vec3& at : cloth.positions()[panel]) {
                    sum += std::hypot(at.y - 100.0, at.z);
                }
                return sum / static_cast<double>(cloth.positions()[panel].size());
            };
            std::printf(
                "      %.1f cm round, laid %.1f cm off the arm: the sleeves go through each other at %td places, then at %td; the worn seam opened %.2f mm on the way\n",
                round, clear, laid, through(), 10.0 * opened);
            EXPECT((laid > 20), "the second sleeve starts partly inside the first");
            EXPECT((through() == 0), "no cloth of one goes through the other at the end");
            EXPECT((roundness(1) > roundness(0)), "the second is outside the first");
            EXPECT((open[1] < 0.01), "its seam is shut");
            EXPECT((opened < 0.01), "the seam that was shut stays shut while the other is sewn");
        }
    }
}

TEST_CASE(
    "a sleeve sewn round a worn one, that was laid partly inside it, comes clear of it within a second and a half, at nearly any distance between particles",
    "[slow]") {
    // Which of the two is outside is told by the drape, but what the outer one does to itself while it slips out is not.
    constexpr double arm = 5.0;
    constexpr double worn = 6.3;
    constexpr double over = 6.5;
    const Body body = bodyFrom(tests::limb({-40, 100, 0}, {40, 100, 0}, arm, arm, 48));
    int clean = 0;
    constexpr int trials = 12;
    for (int trial = 0; trial < trials; ++trial) {
        Document doc;
        const auto sleeve = [&](const char* name, double round, double tall, double thickness, double weight) {
            const PanelId panel =
                doc.add(Panel{.name = name, .fabric = doc.add(Fabric{.name = name, .thickness = thickness, .weight = weight})});
            const OpRef<Rect> rect = doc.add(panel, Rect{.width = 2.0 * std::numbers::pi * round, .height = tall});
            doc.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
        };
        sleeve("worn", worn, 28, 0.03, 120), sleeve("over", over, 24, 0.1, 210);
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1.7 + 0.06 * trial});
        Placement start = arranged(doc, mesh);
        for (std::size_t panel = 0; panel < 2; ++panel) {
            const double round = panel == 0 ? worn : over;
            const double laid = panel == 0 ? worn + 1.0 : arm + 1.5;
            const double half = panel == 0 ? 14.0 : 12.0;
            for (std::size_t point = 0; point < start[panel].size(); ++point) {
                const Vec2 at = mesh.panels[panel].points[point];
                const double angle = (at.x - std::numbers::pi * round) / laid;
                start[panel][point] = {at.y - half, 100.0 + laid * std::cos(angle), laid * std::sin(angle)};
            }
        }
        Cloth first(mesh, start);
        first.leaveOut({1});
        run(first, body, 2.0);
        Cloth cloth = Cloth::resumed(mesh, first.positions(), first.time(), false, {0});
        run(cloth, body, 1.5);
        REQUIRE(cloth.sound());
        clean += crossings(mesh, cloth.positions()) == 0 ? 1 : 0;
    }
    std::printf("      a sleeve sewn round a worn one: clear of it and of itself in %d of %d\n", clean, trials);
    EXPECT(clean >= 11, "the sleeve ends over the worn one, and not crumpled through itself or through it");
}

TEST_CASE("a sleeve sewn under a worn one that is hardly wider goes under it, and the worn one is not crumpled through itself by that",
          "[slow]") {
    constexpr double arm = 5.0;
    constexpr double under = 6.3;
    constexpr double worn = 6.5;
    constexpr double laid = 7.3;
    const Body body = bodyFrom(tests::limb({-40, 100, 0}, {40, 100, 0}, arm, arm, 48));
    std::size_t places = 0;
    constexpr int trials = 12;
    for (int trial = 0; trial < trials; ++trial) {
        Document doc;
        for (const double round : {under, worn}) {
            const PanelId panel = doc.add(Panel{.name = "sleeve"});
            const OpRef<Rect> rect = doc.add(panel, Rect{.width = 2.0 * std::numbers::pi * round, .height = 24_cm});
            doc.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
        }
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1.5 + 0.06 * trial});
        Placement start = arranged(doc, mesh);
        for (std::size_t panel = 0; panel < 2; ++panel) {
            for (std::size_t point = 0; point < start[panel].size(); ++point) {
                const Vec2 at = mesh.panels[panel].points[point];
                const double far = panel == 0 ? laid : worn;
                const double angle = at.x / far;
                start[panel][point] = {at.y, 100.0 + far * std::cos(angle), far * std::sin(angle)};
            }
        }
        Cloth cloth(mesh, start);
        cloth.leaveOut({0});
        run(cloth, body, 2.0);
        cloth.leaveOut({});
        run(cloth, body, 3.0);
        REQUIRE(cloth.sound());
        places += crossings(mesh, cloth.positions());
    }
    std::printf("      a sleeve sewn under a worn one: %zu places through cloth in all %d\n", places, trials);
    // Beside its seam the worn one folds. At one distance in some thirty it stays through itself there, at 30 places; where its
    // layers are not kept apart as it is moved, at two or three of these twelve.
    EXPECT(places <= 50, "the worn sleeve comes over the new one, and is not crumpled through itself");
}

TEST_CASE(
    "a waistband sewn to a pleated skirt over a loose shirt stands up from its seam: it does not fold over on its way to the body and stay caught under the skirt",
    "[slow]") {
    const Body body = bodyFrom(tests::limb({0, 135, 0}, {0, 70, 0}, 3.0, 20.0, 48));
    Document doc;
    const FabricId thin = doc.add(Fabric{.name = "thin", .thickness = 0.03, .weight = 120.0, .stiffnessWarp = 4.0, .stiffnessWeft = 3.0});
    const FabricId wool = doc.add(Fabric{.name = "wool",
                                         .thickness = 0.06,
                                         .weight = 210.0,
                                         .stiffnessWarp = 10.6,
                                         .stiffnessWeft = 7.6,
                                         .stretchWarp = 2.0,
                                         .stretchWeft = 3.0,
                                         .stretchBias = 4.0,
                                         .damping = 20.0});
    // A front and a back of each, facing each other with the body between them.
    std::array<PanelId, 2> shirt;
    std::array<PanelId, 2> band;
    std::array<PanelId, 2> skirt;
    std::array<OpRef<Rect>, 2> shirtRect;
    std::array<OpRef<Rect>, 2> bandRect;
    std::array<OpRef<RingSector>, 2> ring;
    const auto place = [&](PanelId panel, std::size_t k, double high, double away, double wrap) {
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, high, k == 0 ? away : -away}, .turn = k == 0 ? 0.0 : 180.0, .wrap = wrap});
    };
    for (std::size_t k = 0; k < 2; ++k) {
        shirt[k] = doc.add(Panel{.name = "shirt", .fabric = thin});
        shirtRect[k] = doc.add(shirt[k], Rect{.width = 44_cm, .height = 50_cm});
        place(shirt[k], k, 108, 17, 150);
    }
    for (std::size_t k = 0; k < 2; ++k) {
        band[k] = doc.add(Panel{.name = "band", .fabric = wool, .grain = 90.0});
        bandRect[k] = doc.add(band[k], Rect{.width = 34_cm, .height = 4_cm});
        place(band[k], k, 102, 19, 60);
        skirt[k] = doc.add(Panel{.name = "skirt", .fabric = wool});
        ring[k] = doc.add(skirt[k], RingSector{.innerLength = 34_cm, .sweep = 55_deg, .depth = 30_cm});
        doc.add(skirt[k], Pleats{.edge = ring[k].inner(), .count = 6, .depth = 2_cm});
        place(skirt[k], k, 100, 22, 100);
    }
    for (std::size_t k = 0; k < 2; ++k) {
        const std::size_t other = 1 - k;
        doc.add(Seam::between({shirt[k], shirtRect[k].left()}, {shirt[other], shirtRect[other].right()}));
        doc.add(Seam::between({band[k], bandRect[k].left()}, {band[other], bandRect[other].right()}));
        doc.add(Seam::between({skirt[k], ring[k].endSide()}, {skirt[other], ring[other].startSide()}));
        doc.add(Seam{.a = {SeamStretch::whole({band[k], bandRect[k].bottom()})},
                     .b = {SeamStretch::whole({skirt[k], ring[k].inner()}, false)}});
    }
    // How the band comes to the body differs by chance with where it starts, so it is looked at from several places.
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1.8_cm});
    int folded = 0;
    int looked = 0;
    for (const double lift : {0.0, 0.3, 0.6, 0.9, 1.2, 1.5, 2.0, 2.5}) {
        Placement start = arranged(doc, mesh);
        for (const std::size_t panel : {std::size_t{2}, std::size_t{4}}) {
            for (Vec3& at : start[panel]) {
                at.y += lift;
            }
        }
        Cloth cloth(mesh, start);
        run(cloth, body, 0.5);  // later the loose shirt, which hangs from nothing, sags under the band and tips it
        REQUIRE(cloth.sound());
        // Along the band's upper edge: how far it stands above the edge that is sewn, straight under it in the pattern.
        for (const std::size_t panel : {std::size_t{2}, std::size_t{4}}) {
            const std::vector<Vec2>& flat = mesh.panels[panel].points;
            const std::vector<Vec3>& at = cloth.positions()[panel];
            const auto [low, high] = std::ranges::minmax(flat | std::views::transform(&Vec2::y));
            for (std::size_t i = 0; i < flat.size(); ++i) {
                if (flat[i].y < high - 0.01) {
                    continue;
                }
                std::size_t under = i;
                double aside = std::numeric_limits<double>::max();
                for (std::size_t j = 0; j < flat.size(); ++j) {
                    if (flat[j].y < low + 0.01 && std::abs(flat[j].x - flat[i].x) < aside) {
                        aside = std::abs(flat[j].x - flat[i].x), under = j;
                    }
                }
                ++looked, folded += at[i].y - at[under].y < 2.0 ? 1 : 0;
            }
        }
    }
    std::printf("      of its 4 cm the band stands less than 2 high at %d of %d places\n", folded, looked);
    EXPECT(looked > 100, "the upper edge was found");
    EXPECT(folded * 20 < looked, "the band stands up all the way round");
}

TEST_CASE("a tight band sewn shut over a loose tube stays over it, and is not drawn through it little by little",
          "[slow]") {
    constexpr double post = 9.0;
    constexpr double tube = 12.3;
    constexpr double tight = 8.835;
    constexpr double tall = 26.0;
    const Body body = bodyFrom(tests::limb({0, 70, 0}, {0, 130, 0}, post, post, 48));
    for (const double apart : {0.95, 1.1}) {
        Document doc;
        const auto round = [&](const char* name, double radius, double height, const Fabric& fabric) {
            const PanelId panel = doc.add(Panel{.name = name, .particleDistance = apart, .fabric = doc.add(fabric)});
            return std::pair{panel, doc.add(panel, Rect{.width = 2.0 * std::numbers::pi * radius, .height = height})};
        };
        const auto shirt = round("tube", tube, tall,
                                 Fabric{.name = "shirt",
                                        .thickness = 0.03,
                                        .weight = 120.0,
                                        .stiffnessWarp = 4.0,
                                        .stiffnessWeft = 3.0,
                                        .stretchWarp = 1.5,
                                        .stretchWeft = 3.0,
                                        .stretchBias = 4.0});
        const auto band = round("band", tight, 4.0, Fabric{});
        for (const auto& [panel, rect] : {shirt, band}) {
            doc.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
        }
        const ClothMesh mesh = meshOf(doc, evaluate(doc));
        Placement start(2);
        for (uint32_t panel = 0; panel < 2; ++panel) {
            for (const Vec2 at : mesh.panels[panel].points) {
                const double off = panel == 0 ? tube : tube + 1.0;
                const double angle = at.x / off;
                start[panel].push_back({off * std::sin(angle), 100.0 + at.y, off * std::cos(angle)});
            }
        }
        Cloth cloth(mesh, start);
        for (uint32_t i = 0; i < mesh.panels[0].points.size(); ++i) {
            if (mesh.panels[0].points[i].y > tall / 2.0 - 0.01) {
                cloth.pin(0, i);  // the tube hangs by its top
            }
        }
        run(cloth, body, 4.0);
        REQUIRE(cloth.sound());
        // Seen from the post, straight out from each particle of the band: whether there is cloth of the tube.
        const auto under = std::ranges::count_if(cloth.positions()[1], [&](Vec3 at) {
            const Vec3 out = normalized(Vec3{at.x, 0, at.z});
            return std::ranges::any_of(mesh.panels[0].triangles, [&](const auto& t) {
                const Vec3 a = cloth.positions()[0][t[0]] - at;
                const Vec3 b = cloth.positions()[0][t[1]] - at;
                const Vec3 c = cloth.positions()[0][t[2]] - at;
                const double ab = dot(out, cross(a, b));
                const double bc = dot(out, cross(b, c));
                const double ca = dot(out, cross(c, a));
                const bool met = (ab > 0 && bc > 0 && ca > 0) || (ab < 0 && bc < 0 && ca < 0);
                return met && dot(a * bc + b * ca + c * ab, out) / (ab + bc + ca) > 0.0;
            });
        });
        const auto all = std::ssize(cloth.positions()[1]);
        std::printf("      %.2f cm between particles: %td of the band's %td particles lie under the tube\n", apart, under, all);
        EXPECT((under * 4 < all), "the band lies over the tube, but for a fold here and there");
    }
}

TEST_CASE(
    "draped cloth taken up again knows which sleeve is worn over which: the end of the inner one, turned out over the outer, goes back in",
    "[slow]") {
    constexpr double arm = 5.0;
    const Body body = bodyFrom(tests::limb({-40, 100, 0}, {40, 100, 0}, arm, arm, 48));
    Document doc;
    const auto sleeve = [&](const char* name, double radius) {
        const PanelId panel = doc.add(Panel{.name = name});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 2.0 * std::numbers::pi * radius, .height = 24_cm});
        doc.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
    };
    sleeve("shirt", 6.3);
    sleeve("jacket", 6.5);
    for (const double apart : {1.8, 2.0, 2.2}) {
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = apart});
        Placement start(2);
        const auto lay = [&](uint32_t panel, double off) {
            for (const Vec2 at : mesh.panels[panel].points) {
                const double angle = at.x / off;
                start[panel].push_back({at.y, 100.0 + off * std::cos(angle), off * std::sin(angle)});
            }
        };
        lay(0, 7.3), lay(1, 9.0);
        Cloth worn(mesh, start);
        run(worn, body, 3.0);
        REQUIRE(!worn.sewing());
        const auto through = [&](const Placement& at) {
            return std::ranges::count_if(crossingPairs(mesh, at), [](const auto& pair) { return pair.first.panel != pair.second.panel; });
        };
        EXPECT((through(worn.positions()) == 0), "the one sleeve is worn over the other");
        // The last 4 cm of the inner sleeve, 2 cm further off the arm than it hangs.
        Placement at = worn.positions();
        double end = -1e9;
        for (const Vec3& spot : at[0]) {
            end = std::max(end, spot.x);
        }
        for (Vec3& spot : at[0]) {
            const double off = std::hypot(spot.y - 100.0, spot.z);
            const double further = 1.0 + std::clamp(spot.x - (end - 4.0), 0.0, 2.0) / off;
            spot.y = 100.0 + (spot.y - 100.0) * further, spot.z *= further;
        }
        Cloth cloth = Cloth::resumed(mesh, at, worn.time(), true);
        REQUIRE(!cloth.sewing());
        const auto turnedOut = through(at);
        run(cloth, body, 3.0);
        std::printf("      %.1f cm between particles: the sleeves go through each other at %td places, then at %td\n", apart, turnedOut,
                    through(cloth.positions()));
        EXPECT((turnedOut > 20), "the end of the inner sleeve is outside the outer");
        EXPECT((through(cloth.positions()) == 0), "it is back inside");
    }
}

TEST_CASE("a sleeve switched on over one that hangs already is worn over it, also when it is laid through it with its edges together",
          "[slow]") {
    // One piece is draped, and the next put on over it: at once, or after the project was closed and opened, or after the
    // pattern changed. Laid as wide as it is, the second has next to nothing to be sewn.
    enum class Before : uint8_t { Nothing, Opened, Changed };
    constexpr double arm = 5.0;
    constexpr double around = 6.5;
    const Body body = bodyFrom(tests::limb({-40, 100, 0}, {40, 100, 0}, arm, arm, 48));
    Document doc;
    const auto sleeve = [&](const char* name, double radius) {
        const PanelId panel = doc.add(Panel{.name = name});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 2.0 * std::numbers::pi * radius, .height = 24_cm});
        doc.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
    };
    sleeve("shirt", 6.3);
    sleeve("jacket", around);
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    for (const auto& [wider, before] : {std::pair{-0.04, Before::Nothing},
                                        {0.0, Before::Nothing},
                                        {0.04, Before::Nothing},
                                        {-0.04, Before::Opened},
                                        {0.04, Before::Opened},
                                        {-0.04, Before::Changed},
                                        {0.04, Before::Changed}}) {
        Placement start(2);
        const auto lay = [&](uint32_t panel, double off) {
            for (const Vec2 at : mesh.panels[panel].points) {
                const double angle = at.x / off;
                start[panel].push_back({at.y, 100.0 + off * std::cos(angle), off * std::sin(angle)});
            }
        };
        lay(0, 7.3), lay(1, around + wider);
        Cloth cloth(mesh, start);
        cloth.leaveOut({1});
        run(cloth, body, 2.0);
        if (before == Before::Opened) {
            cloth = Cloth::resumed(mesh, cloth.positions(), cloth.time(), true, cloth.draped());
            cloth.leaveOut({1});
        } else if (before == Before::Changed) {
            const ClothMesh again = mesh;  // of the changed pattern, here the same
            cloth = Cloth::continued(again, start, cloth, mesh);
            cloth.leaveOut({1});
        }
        EXPECT((!cloth.sewing() && cloth.draped() == std::vector<uint32_t>{0}), "only the first has hung");
        const auto through = [&] {
            return std::ranges::count_if(crossingPairs(mesh, cloth.positions()),
                                         [](const auto& pair) { return pair.first.panel != pair.second.panel; });
        };
        const auto laid = through();
        cloth.leaveOut({});
        run(cloth, body, 3.0);
        std::printf("      laid %.2f cm off the arm, %s: the sleeves go through each other at %td places, then at %td\n",
                    around + wider - arm,
                    before == Before::Nothing  ? "at once"
                    : before == Before::Opened ? "opened again"
                                               : "the pattern changed",
                    laid, through());
        EXPECT((laid > 20), "the second sleeve is laid through the first");
        EXPECT((cloth.sound() && !cloth.sewing() && through() == 0), "no cloth of one goes through the other at the end");
    }
    // A piece with no seam has nothing to be sewn, and has not hung for that.
    Document plain;
    for (const char* name : {"cloth", "shawl"}) {
        plain.add(plain.add(Panel{.name = name}), Rect{.width = 20_cm, .height = 20_cm});
    }
    const ClothMesh two = meshOf(plain, evaluate(plain));
    const Placement high{std::vector<Vec3>(two.panels[0].points.size(), {0, 50, 0}),
                         std::vector<Vec3>(two.panels[1].points.size(), {0, 60, 0})};
    EXPECT((Cloth::resumed(two, high, 1.0, true, std::vector<uint32_t>{}).draped().empty()),
           "told that none has hung, it is not taken to mean all");
    EXPECT((Cloth::resumed(two, high, 1.0, true).draped().size() == 2), "told nothing, all has");
    Cloth hangs = Cloth::resumed(two, high, 1.0, true, {0});
    hangs.leaveOut({1});
    const ClothMesh changed = two;
    EXPECT((hangs.draped() == std::vector<uint32_t>{0} && Cloth::continued(changed, high, hangs, two).draped() == std::vector<uint32_t>{0}),
           "the shawl has not, nor after a change of the pattern");
}

TEST_CASE("cloth pinned through a frozen sleeve worn over it comes to rest there: nothing can give, and it is not pushed for good",
          "[slow]") {
    constexpr double arm = 5.0;
    const Body body = bodyFrom(tests::limb({-40, 100, 0}, {40, 100, 0}, arm, arm, 48));
    Document doc;
    const auto sleeve = [&](const char* name, double radius) {
        const PanelId panel = doc.add(Panel{.name = name});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 2.0 * std::numbers::pi * radius, .height = 24_cm});
        doc.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
    };
    sleeve("shirt", 6.3);
    sleeve("jacket", 6.5);
    for (const double apart : {1.6, 1.8, 1.9}) {
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = apart});
        Placement start(2);
        const auto lay = [&](uint32_t panel, double off) {
            for (const Vec2 at : mesh.panels[panel].points) {
                const double angle = at.x / off;
                start[panel].push_back({at.y, 100.0 + off * std::cos(angle), off * std::sin(angle)});
            }
        };
        lay(0, 7.3), lay(1, 9.0);
        Cloth worn(mesh, start);
        run(worn, body, 3.0);
        REQUIRE(!worn.sewing());
        // Half a ring at the middle of the inner sleeve, 2 cm further off the arm than it hangs: outside the outer one.
        Placement at = worn.positions();
        double middle = 0.0;
        for (const Vec3& spot : at[0]) {
            middle += spot.x / static_cast<double>(at[0].size());
        }
        std::vector<uint32_t> pinned;
        for (uint32_t i = 0; i < at[0].size(); ++i) {
            Vec3& spot = at[0][i];
            if (std::abs(spot.x - middle) >= 1.2 || spot.y <= 100.0) {
                continue;
            }
            const double further = 1.0 + 2.0 / std::hypot(spot.y - 100.0, spot.z);
            spot.y = 100.0 + (spot.y - 100.0) * further, spot.z *= further;
            pinned.push_back(i);
        }
        REQUIRE(!pinned.empty());
        Cloth cloth = Cloth::resumed(mesh, at, worn.time(), true);
        cloth.leaveOut({}, {1});
        for (const uint32_t i : pinned) {
            cloth.pin(0, i);
        }
        run(cloth, body, 8.0);
        double fastest = 0.0;
        for (int step = 0; step < 60; ++step) {
            cloth.step(body);
            fastest = std::max(fastest, cloth.fastest());
        }
        std::printf("      %.2f cm between particles: the fastest moves at %.2f cm/s in the ninth second\n", apart, fastest);
        EXPECT((cloth.sound() && fastest < 15.0), "it does not shake: pushed without end it went at more than 100 cm/s");
    }
}

TEST_CASE("a tube sewn above one that lies on an arm is not worn over it: it comes to lie on it, and neither goes through the other",
          "[slow]") {
    // Neither is round the arm. The upper one's lower side faces the other's upper side; only its far side faces the same way.
    const Body body = bodyFrom(tests::limb({-40, 100, 0}, {40, 100, 0}, 5, 5, 48));
    Document doc;
    for (const double radius : {6.3, 6.5}) {
        const PanelId panel = doc.add(Panel{.name = "tube"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 2.0 * std::numbers::pi * radius, .height = 24_cm});
        doc.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
    }
    for (const double apart : {1.7, 1.8, 1.9, 2.0, 2.1}) {
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = apart});
        Placement start(2);
        for (const uint32_t panel : {0U, 1U}) {
            for (const Vec2 at : mesh.panels[panel].points) {
                const double radius = panel == 0 ? 7.3 : 6.6;
                const double angle = at.x / radius;
                start[panel].push_back({at.y - 12.0, 113.0 + radius * std::cos(angle), radius * std::sin(angle)});
            }
        }
        Cloth cloth(mesh, start);
        cloth.leaveOut({1});
        run(cloth, body, 3.0);
        cloth.leaveOut({});
        REQUIRE(crossings(mesh, cloth.positions()) == 0);
        run(cloth, body, 4.0);
        const std::size_t through = crossings(mesh, cloth.positions());
        std::printf("      %.1f cm between particles: %zu places through cloth after 4 s\n", apart, through);
        CHECK((cloth.sound() && !cloth.sewing() && through <= 2));
    }
}

TEST_CASE("a sleeve sewn askew round a frozen one, laid partly through it, comes out of it after its seam has met",
          "[slow]") {
    constexpr double arm = 5.0;
    const Body body = bodyFrom(tests::limb({-40, 100, 0}, {40, 100, 0}, arm, arm, 48));
    Document doc;
    for (const double radius : {6.3, 6.5}) {
        const PanelId panel = doc.add(Panel{.name = "sleeve"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 2.0 * std::numbers::pi * radius, .height = 24_cm});
        doc.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
    }
    for (const double apart : {1.4, 1.5, 1.6, 1.7, 1.8, 1.9, 2.0, 2.1}) {
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = apart});
        Placement start(2);
        const auto lay = [&](uint32_t panel, double off, double askew) {
            start[panel].clear();
            for (const Vec2 at : mesh.panels[panel].points) {
                const double angle = at.x / off;
                start[panel].push_back(
                    {at.y, 100.0 + off * std::cos(angle) + askew * (at.y - 12.0) / 12.0, off * std::sin(angle) + askew / 2.0});
            }
        };
        lay(0, 7.3, 0.0), lay(1, 9.0, 0.0);
        Cloth first(mesh, start);
        first.leaveOut({1});
        run(first, body, 0.8);
        start = first.positions();
        lay(1, 6.5, 2.0);
        Cloth cloth = Cloth::resumed(mesh, start, first.time(), false, {0});
        cloth.leaveOut({}, {0});
        const auto through = [&] {
            return std::ranges::count_if(crossingPairs(mesh, cloth.positions()),
                                         [](const auto& pair) { return pair.first.panel != pair.second.panel; });
        };
        const auto laid = through();
        REQUIRE(laid > 0);
        run(cloth, body, 2.0);
        std::printf("a sleeve sewn askew round a frozen one, particles %.1f cm apart: through it at %td places as laid, at %td after 2 s\n",
                    apart, laid, through());
        CHECK(!cloth.sewing());
        CHECK(through() == 0);
    }
}

TEST_CASE("a sleeve sewn askew round a frozen one, laid partly through it, is out of it soon after its seam has met",
          "[slow]") {
    constexpr double arm = 5.0;
    const Body body = bodyFrom(tests::limb({-40, 100, 0}, {40, 100, 0}, arm, arm, 48));
    Document doc;
    for (const double radius : {6.3, 6.5}) {
        const PanelId panel = doc.add(Panel{.name = "sleeve"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 2.0 * std::numbers::pi * radius, .height = 24_cm});
        doc.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
    }
    for (const double apart : {1.8, 1.85, 2.0, 2.05, 2.1, 2.2}) {
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = apart});
        Placement start(2);
        const auto lay = [&](uint32_t panel, double off, double askew) {
            start[panel].clear();
            for (const Vec2 at : mesh.panels[panel].points) {
                const double angle = at.x / off;
                start[panel].push_back(
                    {at.y, 100.0 + off * std::cos(angle) + askew * (at.y - 12.0) / 12.0, off * std::sin(angle) + askew / 2.0});
            }
        };
        lay(0, 7.3, 0.0), lay(1, 9.0, 0.0);
        Cloth first(mesh, start);
        first.leaveOut({1});
        run(first, body, 0.8);
        start = first.positions();
        lay(1, 6.5, 2.0);
        Cloth cloth = Cloth::resumed(mesh, start, first.time(), false, {0});
        cloth.leaveOut({}, {0});
        REQUIRE(crossings(mesh, cloth.positions()) > 0);
        run(cloth, body, 0.3);
        std::printf("      particles %.2f cm apart: through the frozen sleeve at %zu places after 0.3 s\n", apart,
                    crossings(mesh, cloth.positions()));
        CHECK(!cloth.sewing());
        CHECK(crossings(mesh, cloth.positions()) == 0);
    }
}

TEST_CASE(
    "a frozen sleeve of two halves is still one garment: another sewn round the arm ends over it, or under it if it was laid under it, and the frozen one does not move",
    "[slow]") {
    constexpr double arm = 5.0;
    const Body body = bodyFrom(tests::limb({-40, 100, 0}, {40, 100, 0}, arm, arm, 48));
    // The first is draped alone, or not, and frozen. The second is laid partly through it, and is then the outer one, or
    // nearly all inside it.
    struct Case {
        double first, second;  // cm: how far round each is, over 2 pi
        double laid, aside;    // cm: how far round and how far aside of the arm's middle the second is laid
        bool over;
    };
    for (const Case one : {Case{6.3, 6.5, 6.5, 0.0, true}, Case{6.3, 6.5, 8.0, 0.0, true}, Case{7.0, 5.7, 5.8, 1.4, false}}) {
        Document doc;
        const auto sleeve = [&](double radius) {
            std::array<PanelId, 2> halves;
            std::array<OpRef<Rect>, 2> rects;
            for (std::size_t k = 0; k < 2; ++k) {
                halves[k] = doc.add(Panel{.name = "half"});
                rects[k] = doc.add(halves[k], Rect{.width = std::numbers::pi * radius, .height = 24_cm});
            }
            for (std::size_t k = 0; k < 2; ++k) {
                doc.add(Seam::between({halves[k], rects[k].right()}, {halves[1 - k], rects[1 - k].left()}));
            }
        };
        sleeve(one.first), sleeve(one.second);
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
        Placement start(4);
        const auto lay = [&](std::size_t panel, double wide, double off, double aside) {
            start[panel].clear();
            for (const Vec2 at : mesh.panels[panel].points) {
                const double angle = at.x / wide + (panel % 2 == 0 ? 0.0 : std::numbers::pi);
                start[panel].push_back({at.y, 100.0 + off * std::cos(angle), aside + off * std::sin(angle)});
            }
        };
        for (const std::size_t half : {0U, 1U}) {
            lay(half, one.first, one.first, 0.0), lay(half + 2, one.second, one.laid, one.aside);
        }
        Cloth first(mesh, start);
        first.leaveOut({2, 3});
        if (one.over) {
            run(first, body, 2.0);
        }
        const Placement draped = first.positions();
        for (const std::size_t half : {0U, 1U}) {
            start[half] = draped[half];
        }
        Cloth cloth = Cloth::resumed(mesh, start, first.time(), false, {0, 1});
        cloth.leaveOut({}, {0, 1});
        const auto through = [&] {
            return std::ranges::count_if(crossingPairs(mesh, cloth.positions()),
                                         [](const auto& pair) { return pair.first.panel / 2 != pair.second.panel / 2; });
        };
        const auto laid = through();
        run(cloth, body, 3.0);
        double open = 0.0;
        for (const Stitch& s : mesh.stitches) {
            if (s.panelA >= 2) {
                open = std::max(open, length(cloth.positions()[s.panelA][s.pointA] - cloth.positions()[s.panelB][s.pointB]));
            }
        }
        std::array<double, 2> roundness{};
        for (std::size_t p = 0; p < 4; ++p) {
            for (const Vec3& at : cloth.positions()[p]) {
                roundness[p / 2] += std::hypot(at.y - 100.0, at.z) / static_cast<double>(2 * cloth.positions()[p].size());
            }
        }
        std::printf(
            "      laid %.1f cm from the middle, through the frozen one at %td places, then at %td; %.2f cm from the middle, the frozen one %.2f; open %.2f mm\n",
            one.laid, laid, through(), roundness[1], roundness[0], 10.0 * open);
        EXPECT((cloth.sound() && laid > 20), "the second starts partly through the first");
        EXPECT((cloth.positions()[0] == draped[0] && cloth.positions()[1] == draped[1]), "the frozen one has not moved");
        EXPECT((through() == 0), "no cloth of one goes through the other at the end");
        EXPECT((roundness[1] > roundness[0]) == one.over, "the second is on its side of it");
        EXPECT((!cloth.sewing() && open < 0.05), "and its seams are shut");
    }
}
