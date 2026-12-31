#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

#include "twintailor/cloth/SimulationWorld.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/sim/Mesh.h"

using namespace twintailor;
using namespace twintailor::cloth;

namespace {

constexpr double side = 20.0_cm;

struct Sheet {
    double height = 0.0_cm;
    double thickness = 0.1_cm;
    Vec3 velocity{};
    Mobility mobility = Mobility::Dynamic;
    double weight = 200.0;  // g/m²
    double side = 20.0_cm;
    Vec2 moved{};  // cm, along x and z
    double particleDistance = 2.0_cm;
    bool upright = false;  // stands on an edge of it, along x, from `height` up
};

enum class Laid : std::uint8_t {
    Aside,    // each a little beside the last, so that no particle lies exactly over a particle or a side
    Exactly,  // each particle over the same particle of the sheet below
};

// Square sheets of 20 cm that lie flat, one for each of `sheets`, each a cloth of its own.
struct Sheets {
    ClothRestShape restShape;
    Environment environment;
    ClothMotion start{.panels = {}, .seconds = 1.0_s};
    std::vector<std::vector<double>> areas;  // cm², of each particle of each sheet: a third of each triangle it is a corner of
    SimulationWorld world;

    explicit Sheets(const std::vector<Sheet>& sheets,
                    Laid laid = Laid::Aside) {
        Document document;
        for (const Sheet& sheet : sheets) {
            const PanelId panel = document.add(Panel{.name = "sheet",
                                                     .particleDistance = sheet.particleDistance,
                                                     .fabric = document.add(Fabric{.thickness = sheet.thickness, .weight = sheet.weight})});
            document.add(panel, Rect{.width = Expr(sheet.side), .height = Expr(sheet.side)});
        }
        ClothMesh mesh = sim::meshOf(document, evaluate(document));
        for (std::size_t i = 0; i < sheets.size(); ++i) {
            PanelMesh& panel = mesh.panels[i];
            PanelMotion& motion = start.panels.emplace_back(PanelMotion{.id = panel.panel, .positions = {}, .velocities = {}});
            const Vec2 low = {std::ranges::min(panel.points, {}, &Vec2::x).x, std::ranges::min(panel.points, {}, &Vec2::y).y};
            const double aside = laid == Laid::Aside ? 1.0_cm : 0.0_cm;
            for (const Vec2 point : panel.points) {
                const Vec2 moved = sheets[i].moved;
                const double x = point.x - low.x + moved.x, y = point.y - low.y;
                if (sheets[i].upright) {
                    motion.positions.push_back({x, sheets[i].height + y, moved.y});
                } else {
                    motion.positions.push_back({x + aside * 0.31 * static_cast<double>(i % 3), sheets[i].height,
                                                y + moved.y + aside * 0.17 * static_cast<double>(i % 2)});
                }
            }
            motion.velocities.assign(motion.positions.size(), sheets[i].velocity);
            std::vector<double>& ofSheet = areas.emplace_back(panel.points.size(), 0.0);
            for (const auto& [a, b, c] : panel.triangles) {
                const Vec2 ab = panel.points[b] - panel.points[a], ac = panel.points[c] - panel.points[a];
                const double third = std::abs(ab.x * ac.y - ab.y * ac.x) / 6.0;
                ofSheet[a] += third, ofSheet[b] += third, ofSheet[c] += third;
            }
            restShape.panels.push_back({.id = panel.panel,
                                        .mesh = std::make_shared<const PanelMesh>(std::move(panel)),
                                        .arrangement = {},
                                        .wearOrder = 0,
                                        .mobility = sheets[i].mobility});
        }
    }

    void begin() {
        Scene scene{std::make_shared<const ClothRestShape>(restShape), environment};
        const auto from = std::make_shared<const ClothSnapshot>(scene.restShape, start);
        world.restore(std::move(scene), from);
    }
    Diagnostics step(int times,
                     const SolverSettings& settings = {}) {
        Diagnostics last;
        for (int i = 0; i < times; ++i) {
            last = world.step(settings);
        }
        return last;
    }
    std::vector<Vec3> at(std::size_t sheet) const { return world.snapshot()->motion.panels[sheet].positions; }
    double heightOf(std::size_t sheet) const {
        double sum = 0.0;
        const std::vector<Vec3> positions = at(sheet);
        for (const Vec3 each : positions) {
            sum += each.y;
        }
        return sum / static_cast<double>(positions.size());
    }
    // Of all sheets together, for sheets of one fabric: cm² of cloth times cm/s.
    // cm/s, the mean over the area of one sheet.
    Vec3 velocityOf(std::size_t sheet) const {
        const std::shared_ptr<const ClothSnapshot> now = world.snapshot();
        Vec3 sum;
        double area = 0.0;
        for (std::size_t k = 0; k < areas[sheet].size(); ++k) {
            sum = sum + now->motion.panels[sheet].velocities[k] * areas[sheet][k];
            area += areas[sheet][k];
        }
        return sum * (1.0 / area);
    }
    Vec3 momentum() const {
        Vec3 sum;
        const Shared<ClothSnapshot> now = world.snapshot();
        for (std::size_t sheet = 0; sheet < areas.size(); ++sheet) {
            for (std::size_t k = 0; k < areas[sheet].size(); ++k) {
                sum = sum + now->motion.panels[sheet].velocities[k] * areas[sheet][k];
            }
        }
        return sum;
    }
};

constexpr double weightOfASheet = 200.0 * 1e-4 * side * side * 981.0;  // dyn

// So many sheets of 1 mm in a pile on the floor.
Sheets pileOf(int sheets,
              Laid laid = Laid::Aside) {
    std::vector<Sheet> pile;
    const cloth::Ground ground;
    for (int i = 0; i < sheets; ++i) {
        pile.push_back({.height = ground.height + ground.clearance + 0.1_cm * i});
    }
    Sheets made(pile, laid);
    made.begin();
    return made;
}

}  // namespace

TEST_CASE("Sheets in a pile keep their thickness between them and come to rest",
          "[contact]") {
    for (const int sheets : {2, 5}) {
        Sheets pile = pileOf(sheets);
        const Diagnostics last = pile.step(120);
        CAPTURE(sheets, last.contactsPressing, last.partsWithPressureUnsettled, last.largestMove);
        for (int i = 1; i < sheets; ++i) {
            CAPTURE(i);
            CHECK(std::abs(pile.heightOf(i) - pile.heightOf(i - 1) - 0.1_cm) < 0.005_cm);
        }
    }
}

TEST_CASE("A pile comes to rest",
          "[contact]") {
    for (const int sheets : {2, 5}) {
        Sheets pile = pileOf(sheets);
        const Diagnostics last = pile.step(180);
        CAPTURE(sheets, last.contactsPressing, last.partsWithPressureUnsettled);
        CHECK(last.largestMove < 1e-4_cm);
    }
}

TEST_CASE("Two fabrics of different thickness keep half of each between them, whichever is on top",
          "[contact]") {
    const cloth::Ground ground;
    for (const bool thickIsOnTop : {false, true}) {
        const double lower = thickIsOnTop ? 0.02_cm : 0.3_cm, upper = thickIsOnTop ? 0.3_cm : 0.02_cm;
        Sheets two({{.height = ground.clearance, .thickness = lower}, {.height = ground.clearance + 0.16_cm, .thickness = upper}});
        two.begin();
        two.step(120);
        CAPTURE(thickIsOnTop);
        CHECK(std::abs(two.heightOf(1) - two.heightOf(0) - 0.16_cm) < 0.005_cm);
    }
}

TEST_CASE("Each sheet of a pile carries all the sheets above it",
          "[contact]") {
    // Between the sheets of a pile of n: (n - 1) + (n - 2) + ... + 1 times what a sheet weighs.
    for (const int sheets : {2, 3, 5}) {
        Sheets pile = pileOf(sheets);
        const Diagnostics last = pile.step(120);
        const double carried = sheets * (sheets - 1) / 2.0 * weightOfASheet;
        CAPTURE(sheets, last.clothPressesOnCloth, carried);
        CHECK(std::abs(last.clothPressesOnCloth - carried) < 0.02 * carried);
    }
}

TEST_CASE("Two sheets that meet in empty space keep what they had of speed together",
          "[contact]") {
    Sheets two({{.height = 100.0_cm, .velocity = {0, 30.0, 0}}, {.height = 100.3_cm, .velocity = {0, -10.0, 0}}});
    two.environment.ground.enabled = false;
    two.environment.gravity = {};
    two.environment.air.density = 0.0;
    two.begin();
    const Vec3 before = two.momentum();
    two.step(60);
    const Vec3 after = two.momentum();
    CHECK(length(after - before) < 1e-4 * length(before));  // as near as the solve of the lengths goes
    CHECK(two.heightOf(1) - two.heightOf(0) > 0.1_cm - 0.01_cm);  // the lower one did not go through the upper
}

TEST_CASE("Two sheets that lie on each other and fly on together keep their speed and their distance",
          "[contact]") {
    Sheets two({{.height = 100.0_cm, .velocity = {0, 100.0, 0}}, {.height = 100.1_cm, .velocity = {0, 100.0, 0}}});
    two.environment.ground.enabled = false;
    two.environment.gravity = {};
    two.environment.air.density = 0.0;
    two.begin();
    const Diagnostics last = two.step(60);
    CHECK(std::abs(two.heightOf(1) - two.heightOf(0) - 0.1_cm) < 1e-6_cm);
    CHECK(std::abs(two.heightOf(0) - 200.0_cm) < 1e-6_cm);
    CHECK(last.clothPressesOnCloth < 1e-6 * weightOfASheet);  // they touch, and press on each other with nothing
}

TEST_CASE("Cloth that falls on frozen cloth does not move it, and lies on it",
          "[contact]") {
    Sheets two({{.height = 50.0_cm, .mobility = Mobility::Frozen}, {.height = 50.3_cm}});
    two.environment.ground.enabled = false;
    two.begin();
    const std::vector<Vec3> frozen = two.at(0);
    const Diagnostics last = two.step(120);
    CHECK(two.at(0) == frozen);
    CHECK(std::abs(two.heightOf(1) - 50.1_cm) < 0.005_cm);
    CHECK(std::abs(last.clothPressesOnCloth - weightOfASheet) < 0.02 * weightOfASheet);
}

TEST_CASE("The same pile comes out the same, every time",
          "[contact]") {
    Sheets one = pileOf(3), other = pileOf(3);
    one.step(60);
    other.step(60);
    for (std::size_t i = 0; i < 3; ++i) {
        CHECK(one.at(i) == other.at(i));
    }
}

TEST_CASE("A sheet that falls on a sheet stops on it, however fast it comes",
          "[contact]") {
    // From 30 cm it comes at 150 cm/s, which is 2.5 cm in a step: 25 times what the two fabrics need between them.
    for (const double falls : {1.5_cm, 3.0_cm, 30.0_cm}) {
        Sheets two({{.height = 50.0_cm, .mobility = Mobility::Frozen}, {.height = 50.1_cm + falls}});
        two.environment.ground.enabled = false;
        two.begin();
        const Diagnostics last = two.step(60);
        CAPTURE(falls, last.pairsTooNear);
        CHECK(std::abs(two.heightOf(1) - 50.1_cm) < 0.005_cm);
        CHECK(std::abs(last.clothPressesOnCloth - weightOfASheet) < 0.02 * weightOfASheet);
    }
}

TEST_CASE("Sheets that fall one after the other make a pile",
          "[contact]") {
    // Each lands on one that landed a step or two before it, and is still taken to fall.
    constexpr int sheets = 6;
    std::vector<Sheet> falling{{.height = 50.0_cm, .mobility = Mobility::Frozen}};
    for (int i = 1; i < sheets; ++i) {
        falling.push_back({.height = 50.0_cm + 1.6_cm * i});
    }
    Sheets pile(falling);
    pile.environment.ground.enabled = false;
    pile.begin();
    const Diagnostics last = pile.step(120);
    for (int i = 1; i < sheets; ++i) {
        CAPTURE(i);
        CHECK(std::abs(pile.heightOf(i) - pile.heightOf(i - 1) - 0.1_cm) < 0.005_cm);
    }
    const double carried = sheets * (sheets - 1) / 2.0 * weightOfASheet;
    CHECK(std::abs(last.clothPressesOnCloth - carried) < 0.02 * carried);
}

TEST_CASE("A pile at rest needs one solve in a small step, with the pressure it had",
          "[contact]") {
    const SolverSettings settings;
    Sheets pile = pileOf(5);
    pile.step(30);
    const Diagnostics last = pile.step(1);
    CHECK(last.contactsKnownAgain * 10 >= last.contactsPressing * 9);  // a few come and go at the border
    CHECK(last.lengthSolves == settings.smallSteps);
    CHECK(last.solvesForPressure == 0);
}

TEST_CASE("A pile of ten sheets does not begin to move by itself",
          "[contact]") {
    // With a contact for every triangle that a particle is as near to, it rested for a second and then slid.
    Sheets pile = pileOf(10);
    const Diagnostics last = pile.step(80);
    CAPTURE(last.solvesForPressure, last.contactsPressing);
    CHECK(last.partsWithPressureUnsettled == 0);
    CHECK(last.largestMove < 2e-3_cm);
}

TEST_CASE("Sheets that lie on each other are not driven sideways",
          "[contact]") {
    // Level sheets carry each other straight up, however they lie over each other and however they are meshed. A push
    // that leans grows with the way it drove, so it shows in the speed long before it is seen.
    struct Lying {
        const char* how;
        int sheets;
        Laid laid;
        Sheet top;
    };
    const cloth::Ground ground;
    const double on = ground.height + ground.clearance;
    for (const Lying& lying : {Lying{"exactly over each other", 2, Laid::Exactly, {}},
                               Lying{"five exactly over each other", 5, Laid::Exactly, {}},
                               Lying{"a thousandth of a mm aside", 2, Laid::Exactly, {.moved = {0.0001, 0}}},
                               Lying{"half a particle distance aside", 2, Laid::Exactly, {.moved = {1.0, 0}}},
                               Lying{"meshed otherwise", 2, Laid::Exactly, {.particleDistance = 1.7}}}) {
        std::vector<Sheet> sheets(lying.sheets);
        sheets.back() = lying.top;
        for (int i = 0; i < lying.sheets; ++i) {
            sheets[i].height = on + 0.1_cm * i;
        }
        Sheets pile(sheets, lying.laid);
        pile.begin();
        const std::size_t top = sheets.size() - 1;
        double fastest = 0.0;
        for (int i = 0; i < 60; ++i) {
            pile.step(1);
            const Vec3 speed = pile.velocityOf(top);
            fastest = std::max(fastest, std::hypot(speed.x, speed.z));
        }
        CAPTURE(lying.how, fastest);
        CHECK(fastest < 0.002_cm_per_s);
        CHECK(std::abs(pile.heightOf(top) - pile.heightOf(top - 1) - 0.1_cm) < 0.005_cm);
    }
}

// Without friction nothing holds a sheet back that slides over another: it keeps its speed. It loses about 0.6 cm/s of
// it in a second, which is not right yet.
TEST_CASE("A sheet that slides over a larger one is not held back",
          "[contact][!mayfail]") {
    Sheets two({{.height = 50.0_cm, .mobility = Mobility::Frozen, .side = 30.0},
                {.height = 50.1_cm, .velocity = {5.0, 0, 0}, .moved = {2.0, 5.0}}});
    two.environment.ground.enabled = false;
    two.environment.air.density = 0.0;
    two.begin();
    two.step(60);
    CHECK(std::abs(two.velocityOf(1).x - 5.0_cm_per_s) < 0.05_cm_per_s);
}

TEST_CASE("A sheet that lies on another for less than half of it falls off",
          "[contact]") {
    Sheets two({{.height = 50.0_cm, .mobility = Mobility::Frozen}, {.height = 50.1_cm, .moved = {12.0, 0}}});
    two.environment.ground.enabled = false;
    two.begin();
    two.step(60);
    CHECK(two.heightOf(1) < 0.0_cm);
}

TEST_CASE("The edge of a sheet that stands on a sheet is held by it",
          "[contact]") {
    // Between the particles of the one below, where only its corners and its sides can hold it.
    Sheets two({{.height = 50.0_cm, .mobility = Mobility::Frozen, .side = 30.0},
                {.height = 50.6_cm, .moved = {4.7, 14.3}, .upright = true}});
    two.environment.ground.enabled = false;
    two.begin();
    for (int i = 0; i < 30; ++i) {
        two.step(1);
        const std::vector<Vec3> positions = two.at(1);
        CAPTURE(i);
        CHECK(std::ranges::min(positions, {}, &Vec3::y).y > 50.08_cm);
    }
}

TEST_CASE("Cloth that is taken off cloth leaves no pressure behind",
          "[contact]") {
    Sheets two({{.height = 50.0_cm, .mobility = Mobility::Frozen}, {.height = 50.1_cm}});
    two.environment.ground.enabled = false;
    two.begin();
    CHECK(two.step(30).contactsPressing > 0);
    // Lifted so hard that it is off the other within a small step, and still near it after the step.
    two.world.setWeightAndAir({0, 3.0 * 981.0, 0}, two.environment.air);
    const Diagnostics lifted = two.step(1);
    CHECK(lifted.pairsNear > 0);
    CHECK(lifted.contactsPressing == 0);
    CHECK(lifted.clothPressesOnCloth == 0.0);
}
